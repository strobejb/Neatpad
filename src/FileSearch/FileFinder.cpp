// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		FileFinder.cpp
//
//	PURPOSE:	A folder's files, found by part of their names: see
//				FileFinder.h. The folder is read with std::filesystem, so the
//				same code serves Windows and Linux.
//
#include "FileFinder.h"
#include "Glob.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string.h>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace fs = std::filesystem;

struct FileList
{
    std::vector<std::string> paths;
    std::vector<char>        ignored; // for each path: .gitignore lists it
};

namespace
{
// The longest typed text that's matched: the rest is ignored
const size_t TYPED_MAX = 128;

std::string utf8_of(const fs::path &path)
{
#ifdef _WIN32
    // std::string in C++17, std::u8string in C++20
    auto text = path.generic_u8string();

    return std::string(text.begin(), text.end());
#else
    return path.generic_string();
#endif
}

fs::path path_of(const char *utf8)
{
#ifdef _WIN32
    return fs::u8path(utf8);
#else
    return fs::path(utf8);
#endif
}

// A folder's path, whole and without a separator at its end, for its
// parents to be found
fs::path folder_of(const char *utf8)
{
    std::error_code error;
    fs::path        path = fs::absolute(path_of(utf8), error).lexically_normal();

    if (!path.has_filename() && path.has_parent_path() && path.parent_path() != path)
        path = path.parent_path();

    return path;
}

bool is_hidden(const fs::directory_entry &entry)
{
    std::string name = utf8_of(entry.path().filename());

    if (!name.empty() && (name[0] == '.' || name.back() == '~'))
        return true;

#ifdef _WIN32
    DWORD attributes = GetFileAttributesW(entry.path().c_str());

    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_HIDDEN) != 0;
#else
    return false;
#endif
}

// One line of a .gitignore
struct IgnoreRule
{
    std::string base;     // the .gitignore's folder, from the repository's top, with a '/' after it
    int         owner;    // its depth in the folder read; -1 for the folder itself, or one above it
    std::string pattern;
    bool        negated;  // '!': not ignored after all
    bool        folder;   // a trailing '/': folders only
    bool        anchored; // a '/' before its end: a path from the .gitignore's folder
};

// A folder's .gitignore, added to the rules: blank lines and '#' comments
// left out
void read_ignore(const fs::path &folder, const std::string &base, int owner, std::vector<IgnoreRule> &rules)
{
    std::ifstream file(folder / ".gitignore", std::ios::binary);
    std::string   line;

    for (bool first = true; std::getline(file, line); first = false)
    {
        IgnoreRule rule = {};

        if (first && line.compare(0, 3, "\xef\xbb\xbf") == 0)
            line.erase(0, 3);

        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
            line.pop_back();

        if (line.empty() || line[0] == '#')
            continue;

        rule.base    = base;
        rule.owner   = owner;
        rule.negated = line[0] == '!';

        if (rule.negated)
            line.erase(0, 1);
        else if (line[0] == '\\')
            line.erase(0, 1);

        rule.folder = !line.empty() && line.back() == '/';

        if (rule.folder)
            line.pop_back();

        rule.anchored = line.find('/') != std::string::npos;

        if (!line.empty() && line[0] == '/')
            line.erase(0, 1);

        rule.pattern = line;

        if (!rule.pattern.empty())
            rules.push_back(rule);
    }
}

bool is_repository(const fs::path &folder)
{
    std::error_code error;

    return fs::exists(folder / ".git", error);
}

// The .gitignores of the repository the folder is in, from its top down to
// the folder's own, as git applies them there. What the folder is from the
// top, with a '/' after it, or "" if it's the top or in no repository: then
// it's just its own.
std::string read_ignores_above(const fs::path &root, std::vector<IgnoreRule> &rules)
{
    std::vector<fs::path> folders = {root}; // up from the folder to the top
    std::string           base;

    while (!is_repository(folders.back()))
    {
        fs::path parent = folders.back().parent_path();

        if (parent.empty() || parent == folders.back())
        {
            read_ignore(root, "", -1, rules);
            return "";
        }

        folders.push_back(parent);
    }

    for (size_t i = folders.size(); i-- > 0;)
    {
        read_ignore(folders[i], base, -1, rules);

        if (i > 0)
            base += utf8_of(folders[i - 1].filename()) + "/";
    }

    return base;
}

// Whether the rules from first on ignore a path (a file or a folder), from
// the repository's top: the last rule that matches says. Case is ignored on
// Windows, as git does.
bool ignores(const std::vector<IgnoreRule> &rules, size_t first, const std::string &path, bool folder)
{
#ifdef _WIN32
    const bool fold = true;
#else
    const bool fold = false;
#endif

    bool ignored = false;

    for (size_t i = first; i < rules.size(); i++)
    {
        const IgnoreRule &rule = rules[i];

        if ((rule.folder && !folder) || path.compare(0, rule.base.size(), rule.base) != 0)
            continue;

        const char *from  = path.c_str() + rule.base.size();
        const char *slash = strrchr(from, '/');
        const char *name  = slash ? slash + 1 : from;

        if (glob(rule.pattern.c_str(), rule.anchored ? from : name, false, fold))
            ignored = !rule.negated;
    }

    return ignored;
}

char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

// A word starts after a separator, or where a capital follows a small letter
bool word_start(const char *path, size_t at)
{
    char before = at ? path[at - 1] : '/';
    char c      = path[at];

    return strchr("/\\._- ", before) != 0 || (c >= 'A' && c <= 'Z' && before >= 'a' && before <= 'z');
}

// The typed letters, in order, from start: where each matched, or false
bool match_from(const char *typed, const char *path, size_t start, size_t *at, size_t *count)
{
    size_t p = start;

    *count = 0;

    for (size_t t = 0; typed[t] && *count < TYPED_MAX; t++)
    {
        if (typed[t] == ' ')
            continue;

        while (path[p] && lower(path[p]) != lower(typed[t]))
            p++;

        if (!path[p])
            return false;

        at[(*count)++] = p++;
    }

    return true;
}

// The typed text together in the name, ignoring case: where it starts, or
// false. Letters found apart can miss it, as "bar" in "basic_area" first.
bool find_together(const char *typed, const char *path, size_t name, size_t *at, size_t *count)
{
    size_t length = strlen(typed);

    if (!length || length > TYPED_MAX || strchr(typed, ' '))
        return false;

    for (size_t p = name; path[p]; p++)
    {
        size_t t = 0;

        while (t < length && path[p + t] && lower(path[p + t]) == lower(typed[t]))
            t++;

        if (t == length)
        {
            for (*count = 0; *count < length; (*count)++)
                at[*count] = p + *count;

            return true;
        }
    }

    return false;
}
}

FileList *filelist_read(const char *folder, int hidden, volatile int *stop, size_t max)
{
    struct Repository
    {
        int    owner; // its folder's depth
        size_t first; // its rules: the outer repository's don't apply in it
        size_t base;  // the length of its folder's path: paths are from there
    };

    FileList                        *list = new FileList;
    fs::path                         root = folder_of(folder);
    std::vector<IgnoreRule>          rules;
    std::string                      top   = read_ignores_above(root, rules); // the folder, from its repository's top
    std::vector<Repository>          inner;                                   // repositories in the folder
    std::vector<char>                below; // for each depth: the folder there is ignored
    std::error_code                  error;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, error);

    for (; !error && it != fs::recursive_directory_iterator(); it.increment(error))
    {
        std::error_code kind;
        int             depth  = it.depth();
        bool            folder = it->is_directory(kind);

        if ((stop && *stop) || list->paths.size() >= max)
            break;

        if (!hidden && is_hidden(*it))
        {
            if (folder)
                it.disable_recursion_pending();

            continue;
        }

        // the folders left behind: their rules no longer apply
        while (!rules.empty() && rules.back().owner >= depth)
            rules.pop_back();

        while (!inner.empty() && inner.back().owner >= depth)
            inner.pop_back();

        std::string path    = utf8_of(it->path().lexically_relative(root));
        size_t      first   = inner.empty() ? 0 : inner.back().first;
        std::string from    = inner.empty() ? top + path : path.substr(inner.back().base);
        bool        ignored = (depth > 0 && below[(size_t)depth - 1]) || ignores(rules, first, from, folder) ||
                       (folder && it->path().filename() == ".git");

        // what's in an ignored folder is ignored too, as git can't list it.
        // A folder that isn't has its own .gitignore, or is a repository of
        // its own, which only its own rules apply in.
        if (folder)
        {
            below.resize((size_t)depth + 1);
            below[(size_t)depth] = ignored;

            if (!ignored && is_repository(it->path()))
            {
                inner.push_back({depth, rules.size(), path.size() + 1});
                read_ignore(it->path(), "", depth, rules);
            }
            else if (!ignored)
            {
                read_ignore(it->path(), from + "/", depth, rules);
            }
        }
        else if (it->is_regular_file(kind))
        {
            list->paths.push_back(path);
            list->ignored.push_back(ignored);
        }
    }

    return list;
}

void filelist_free(FileList *list)
{
    delete list;
}

size_t filelist_count(const FileList *list)
{
    return list->paths.size();
}

const char *filelist_path(const FileList *list, size_t index)
{
    return list->paths[index].c_str();
}

int filelist_ignored(const FileList *list, size_t index)
{
    return list->ignored[index];
}

int filelist_score(const char *typed, const char *path, unsigned char *matched)
{
    const char *slash = strrchr(path, '/');
    size_t      name  = slash ? (size_t)(slash - path) + 1 : 0;
    size_t      at[TYPED_MAX];
    size_t      count;
    bool        together = find_together(typed, path, name, at, &count);
    bool        in_name  = together || match_from(typed, path, name, at, &count);
    int         score    = together ? 30 : 0;

    // the letters in the file's own name if they can be, or else anywhere
    if (!in_name && !match_from(typed, path, 0, at, &count))
        return -1;

    for (size_t i = 0; i < count; i++)
    {
        score += 1;

        if (i > 0 && at[i] == at[i - 1] + 1)
            score += 5;

        if (word_start(path, at[i]))
            score += 3;
    }

    if (in_name && count)
        score += at[0] == name ? 30 : 20;

    if (matched)
    {
        memset(matched, 0, strlen(path));

        for (size_t i = 0; i < count; i++)
            matched[at[i]] = 1;
    }

    return score;
}

size_t filelist_match(const FileList *list, const char *typed, size_t *best, size_t max)
{
    struct Match
    {
        int    score;
        size_t index;
    };

    std::vector<Match> matches;

    for (size_t i = 0; i < list->paths.size(); i++)
    {
        int score = filelist_score(typed, list->paths[i].c_str(), 0);

        if (score >= 0)
            matches.push_back({score, i});
    }

    // ignored files last; the best first; then the shorter path, then in
    // name order
    auto better = [list](const Match &a, const Match &b) {
        const std::string &x = list->paths[a.index];
        const std::string &y = list->paths[b.index];

        if (list->ignored[a.index] != list->ignored[b.index])
            return list->ignored[b.index] != 0;

        if (a.score != b.score)
            return a.score > b.score;

        if (x.size() != y.size())
            return x.size() < y.size();

        return x < y;
    };

    size_t count = std::min(max, matches.size());

    std::partial_sort(matches.begin(), matches.begin() + (ptrdiff_t)count, matches.end(), better);

    for (size_t i = 0; i < count; i++)
        best[i] = matches[i].index;

    return count;
}
