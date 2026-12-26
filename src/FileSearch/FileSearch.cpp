// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		FileSearch.cpp
//
//	PURPOSE:	Find in Files: see FileSearch.h. The folder's files are
//				FileFinder's; each is read whole and searched a line at a time.
//
#include "FileSearch.h"
#include "FileFinder.h"
#include "Glob.h"

#include <algorithm>
#include <ctype.h>
#include <filesystem>
#include <fstream>
#include <regex>
#include <string.h>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace
{
// Files longer than this aren't searched
const uintmax_t FILE_MAX = 32 * 1024 * 1024;

// A NUL in this much of a file's start makes it binary
const size_t BINARY_CHECK = 8000;

// A line shown longer than this is cut down round its match, in bytes
const size_t SHOWN_MAX    = 200;
const size_t SHOWN_BEFORE = 60;

struct Match
{
    size_t      path; // index into the paths
    size_t      line;
    size_t      nth;
    std::string text;
    size_t      start;
    size_t      length;
};
}

struct FileSearch
{
    std::vector<std::string>     paths;
    std::vector<char>            ignored; // for each path
    std::vector<Match>           found;
    std::vector<FileSearchMatch> matches;
    size_t                       files     = 0;
    bool                         truncated = false;
};

namespace
{
fs::path path_of(const char *utf8)
{
#ifdef _WIN32
    return fs::u8path(utf8);
#else
    return fs::path(utf8);
#endif
}

char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

void append_utf8(std::string &text, unsigned long c)
{
    if (c < 0x80)
    {
        text += (char)c;
    }
    else if (c < 0x800)
    {
        text += (char)(0xc0 | (c >> 6));
        text += (char)(0x80 | (c & 0x3f));
    }
    else if (c < 0x10000)
    {
        text += (char)(0xe0 | (c >> 12));
        text += (char)(0x80 | ((c >> 6) & 0x3f));
        text += (char)(0x80 | (c & 0x3f));
    }
    else
    {
        text += (char)(0xf0 | (c >> 18));
        text += (char)(0x80 | ((c >> 12) & 0x3f));
        text += (char)(0x80 | ((c >> 6) & 0x3f));
        text += (char)(0x80 | (c & 0x3f));
    }
}

// UTF-16 after its byte-order mark, as UTF-8; an unpaired surrogate is U+FFFD
std::string utf8_of_utf16(const std::string &bytes, bool big_endian)
{
    std::string text;

    auto unit = [&](size_t at) {
        unsigned char a = (unsigned char)bytes[at];
        unsigned char b = (unsigned char)bytes[at + 1];

        return big_endian ? (unsigned long)(a << 8 | b) : (unsigned long)(b << 8 | a);
    };

    for (size_t at = 2; at + 1 < bytes.size(); at += 2)
    {
        unsigned long c = unit(at);

        if (c >= 0xd800 && c < 0xdc00 && at + 3 < bytes.size() && unit(at + 2) >= 0xdc00 && unit(at + 2) < 0xe000)
        {
            c = 0x10000 + ((c - 0xd800) << 10) + (unit(at + 2) - 0xdc00);
            at += 2;
        }
        else if (c >= 0xd800 && c < 0xe000)
        {
            c = 0xfffd;
        }

        append_utf8(text, c);
    }

    return text;
}

// The start of a file has a NUL: binary, unless it's UTF-16 with a byte-order
// mark, whose ASCII has them
bool bad_start(const std::string &start)
{
    bool utf16 = start.size() >= 2 && (((unsigned char)start[0] == 0xff && (unsigned char)start[1] == 0xfe) ||
                                       ((unsigned char)start[0] == 0xfe && (unsigned char)start[1] == 0xff));

    return !utf16 && memchr(start.data(), 0, start.size()) != 0;
}

// A file's text as UTF-8, or false if it's too long, binary or can't be read
bool read_text(const fs::path &path, std::string &text)
{
    std::error_code error;
    uintmax_t       size = fs::file_size(path, error);
    std::ifstream   file;

    if (error || size > FILE_MAX)
        return false;

    // a binary file is passed over before the rest of it is read
    file.open(path, std::ios::binary);
    text.resize(BINARY_CHECK);
    file.read(&text[0], (std::streamsize)text.size());
    text.resize((size_t)file.gcount());

    if (bad_start(text))
        return false;

    text.append(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());

    if (file.bad())
        return false;

    if (text.size() >= 2 && (unsigned char)text[0] == 0xff && (unsigned char)text[1] == 0xfe)
        text = utf8_of_utf16(text, false);
    else if (text.size() >= 2 && (unsigned char)text[0] == 0xfe && (unsigned char)text[1] == 0xff)
        text = utf8_of_utf16(text, true);
    else if (text.size() >= 3 && text.compare(0, 3, "\xef\xbb\xbf") == 0)
        text.erase(0, 3);

    return memchr(text.data(), 0, std::min(text.size(), BINARY_CHECK)) == 0;
}

// Not part way through a UTF-8 character
size_t character_start(const std::string &line, size_t at)
{
    while (at > 0 && at < line.size() && ((unsigned char)line[at] & 0xc0) == 0x80)
        at--;

    return at;
}

// The line as it's shown: without its indent, and cut down round the match
// if it's long, with an ellipsis where it's cut
void shown_line(const std::string &line, size_t start, size_t length, Match &match)
{
    size_t indent = line.find_first_not_of(" \t");
    size_t from   = std::min(indent, start);
    size_t to     = line.size();
    bool   cut    = false;

    if (to - from > SHOWN_MAX && start - from > SHOWN_BEFORE)
    {
        from = character_start(line, start - SHOWN_BEFORE);
        cut  = true;
    }

    if (to - from > SHOWN_MAX)
        to = std::min(line.size(), character_start(line, std::max(from + SHOWN_MAX, start + length)));

    match.text   = cut ? "\xe2\x80\xa6" : "";
    match.start  = start - from + match.text.size();
    match.length = length;
    match.text  += line.substr(from, to - from);

    if (to < line.size())
        match.text += "\xe2\x80\xa6";
}

// One pattern, without its '!', against a path: see filesearch_wanted
bool pattern_matches(std::string pattern, const std::string &path)
{
    size_t name = path.rfind('/');
    bool   top  = !pattern.empty() && pattern[0] == '/';

    if (top)
        pattern.erase(0, 1);

    if (!pattern.empty() && pattern.back() == '/')
    {
        pattern.pop_back();

        // a folder's name alone: that folder anywhere
        if (!top && pattern.find('/') == std::string::npos)
        {
            for (size_t start = 0, end; (end = path.find('/', start)) != std::string::npos; start = end + 1)
            {
                if (glob(pattern.c_str(), path.substr(start, end - start).c_str(), true, true))
                    return true;
            }

            return false;
        }

        pattern += "/*";
    }

    if (top || pattern.find('/') != std::string::npos)
        return glob(pattern.c_str(), path.c_str(), true, true);

    return glob(pattern.c_str(), path.c_str() + (name == std::string::npos ? 0 : name + 1), true, true);
}

// A word character, as TextDocument::is_word_unit has it for UTF-8
bool is_word(char c)
{
    unsigned char unit = (unsigned char)c;

    return unit >= 0x80 || unit == '_' || isalnum(unit);
}

// Whether a match from at to at + length in a line is a whole word
bool whole_word(const std::string &line, size_t at, size_t length, const std::string &typed)
{
    if (is_word(typed.front()) && at > 0 && is_word(line[at - 1]))
        return false;

    return !(is_word(typed.back()) && at + length < line.size() && is_word(line[at + length]));
}

// A regular expression typed as the editor's find has it: what follows the
// '/', without a closing one (unless it's escaped). False if it isn't valid.
bool compile_regex(const std::string &typed, bool match_case, std::regex *regex)
{
    std::string pattern = typed.substr(1);
    size_t      size    = pattern.size();

    if (size > 0 && pattern[size - 1] == '/' && !(size > 1 && pattern[size - 2] == '\\'))
        pattern.erase(size - 1);

    try
    {
        *regex = std::regex(pattern, match_case ? std::regex::ECMAScript : std::regex::ECMAScript | std::regex::icase);
        return true;
    }
    catch (const std::regex_error &)
    {
        return false;
    }
}

// A regular expression's matches in a line, none of them empty: each one's start and length
std::vector<std::pair<size_t, size_t>> regex_matches(const std::string &line, const std::regex &regex,
                                                     bool whole_words)
{
    std::vector<std::pair<size_t, size_t>> found;

    try
    {
        for (std::sregex_iterator at(line.begin(), line.end(), regex), done; at != done; ++at)
        {
            size_t start  = (size_t)at->position(0);
            size_t length = (size_t)at->length(0);

            if (length != 0 && (!whole_words || whole_word(line, start, length, at->str(0))))
                found.push_back({start, length});
        }
    }
    catch (const std::regex_error &)
    {
        // too complex to match: no more
    }

    return found;
}

// The matches in one file's text, of typed or of regex; false once there are max of them
bool search_text(FileSearch *search, size_t path, const std::string &text, const std::string &typed, bool match_case,
                 bool whole_words, size_t max, const std::regex *regex = 0)
{
    auto same = [match_case](char a, char b) {
        return match_case ? a == b : lower(a) == lower(b);
    };

    size_t line_start = 0;
    bool   found      = false;

    for (size_t number = 0; line_start <= text.size(); number++)
    {
        size_t      line_end = text.find('\n', line_start);
        std::string line     = text.substr(line_start, line_end == std::string::npos ? std::string::npos
                                                                                     : line_end - line_start);
        size_t      nth      = 0;

        if (!line.empty() && line.back() == '\r')
            line.pop_back();

        if (regex)
        {
            for (const auto &found_at : regex_matches(line, *regex, whole_words))
            {
                Match match;

                if (search->found.size() >= max)
                {
                    search->truncated = true;
                    return false;
                }

                match.path = path;
                match.line = number;
                match.nth  = nth++;
                shown_line(line, found_at.first, found_at.second, match);
                search->found.push_back(match);
                found = true;
            }
        }

        for (auto at = line.begin(); !regex;)
        {
            at = std::search(at, line.end(), typed.begin(), typed.end(), same);

            if (at == line.end())
                break;

            // part of a word: the next match may start inside it
            if (whole_words && !whole_word(line, (size_t)(at - line.begin()), typed.size(), typed))
            {
                ++at;
                continue;
            }

            if (search->found.size() >= max)
            {
                search->truncated = true;
                return false;
            }

            Match match;

            match.path = path;
            match.line = number;
            match.nth  = nth++;
            shown_line(line, (size_t)(at - line.begin()), typed.size(), match);
            search->found.push_back(match);
            found = true;
            at += (std::ptrdiff_t)typed.size();
        }

        if (line_end == std::string::npos)
            break;

        line_start = line_end + 1;
    }

    if (found)
        search->files++;

    return true;
}
}

int filesearch_wanted(const char *patterns, const char *path)
{
    bool        included = false; // by a pattern to include
    bool        includes = false; // there are patterns to include
    std::string all      = patterns ? patterns : "";

    for (size_t start = 0; start < all.size();)
    {
        size_t      end     = all.find_first_of(", \t", start);
        std::string pattern = all.substr(start, end == std::string::npos ? std::string::npos : end - start);
        bool        exclude = !pattern.empty() && pattern[0] == '!';

        start = end == std::string::npos ? all.size() : end + 1;

        if (exclude)
            pattern.erase(0, 1);

        if (pattern.empty())
            continue;

        if (exclude && pattern_matches(pattern, path))
            return 0;

        if (!exclude)
        {
            includes = true;
            included = included || pattern_matches(pattern, path);
        }
    }

    return !includes || included;
}

FileSearch *filesearch_run(const char *folder, const char *text, const char *patterns, int match, int hidden,
                           volatile int *stop, size_t max)
{
    FileSearch *search = new FileSearch;
    FileList   *files  = *text ? filelist_read(folder, hidden, stop, (size_t)-1) : 0;
    fs::path    root   = path_of(folder);

    std::vector<std::pair<bool, std::string>> wanted; // ignored, path

    for (size_t i = 0; files && i < filelist_count(files); i++)
    {
        if (filesearch_wanted(patterns, filelist_path(files, i)))
            wanted.push_back({filelist_ignored(files, i) != 0, filelist_path(files, i)});
    }

    // in path order, the ignored files after the rest
    std::sort(wanted.begin(), wanted.end());

    for (auto &file : wanted)
    {
        search->ignored.push_back(file.first);
        search->paths.push_back(std::move(file.second));
    }

    // a regular expression, compiled once: an invalid one finds nothing
    std::regex  regex;
    bool        is_regex = (match & FILESEARCH_REGEX) != 0 && text[0] == '/';
    bool        valid    = !is_regex || compile_regex(text, (match & FILESEARCH_MATCH_CASE) != 0, &regex);

    for (size_t i = 0; valid && i < search->paths.size() && !(stop && *stop); i++)
    {
        std::string contents;

        if (read_text(root / path_of(search->paths[i].c_str()), contents) &&
            !search_text(search, i, contents, text, (match & FILESEARCH_MATCH_CASE) != 0,
                         (match & FILESEARCH_WHOLE_WORD) != 0, max, is_regex ? &regex : 0))
            break;
    }

    // the matches as the caller sees them, now the strings won't move
    for (const Match &match : search->found)
    {
        search->matches.push_back({search->paths[match.path].c_str(), match.line, match.nth, match.text.c_str(),
                                   match.start, match.length, search->ignored[match.path]});
    }

    if (files)
        filelist_free(files);

    return search;
}

void filesearch_free(FileSearch *search)
{
    delete search;
}

size_t filesearch_count(const FileSearch *search)
{
    return search->matches.size();
}

const FileSearchMatch *filesearch_match(const FileSearch *search, size_t index)
{
    return &search->matches[index];
}

size_t filesearch_files(const FileSearch *search)
{
    return search->files;
}

int filesearch_truncated(const FileSearch *search)
{
    return search->truncated;
}
