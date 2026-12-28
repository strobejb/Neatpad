// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		EditorConfig.cpp
//
//	PURPOSE:	What .editorconfig files say about a file (TextConfig.h):
//				indent_style, end_of_line and trim_trailing_whitespace
//
//	NOTES:		The files are read from the file's folder up, until one says
//				root = true; the nearest has the last word, as do later
//				sections in a file. Patterns are as editorconfig.org has
//				them: '*', '**', '?' and {a,b}, but not [abc] or {1..9},
//				which match nothing here.
//

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "../FileSearch/Glob.h"
#include "../TextDocument/codepages.h"
#include "TextConfig.h"

namespace fs = std::filesystem;

// Bytes of an .editorconfig read, at most
#define EDITORCONFIG_LIMIT (64 * 1024)

namespace
{
std::string Trim(const std::string &text)
{
    size_t start = text.find_first_not_of(" \t\r\n");
    size_t end   = text.find_last_not_of(" \t\r\n");

    return start == std::string::npos ? std::string() : text.substr(start, end - start + 1);
}

std::string Lower(std::string text)
{
    for (char &c : text)
        c = glob_detail::lower(c);

    return text;
}

// A path as UTF-8, with '/' between folders
std::string Utf8(const fs::path &path)
{
    auto text = path.generic_u8string();

    return std::string(text.begin(), text.end());
}

// A pattern's {a,b} choices spelled out, each pattern on its own
void Expand(const std::string &pattern, std::vector<std::string> *patterns)
{
    size_t open = pattern.find('{');
    size_t close;
    int    depth = 0;

    if (open == std::string::npos)
    {
        patterns->push_back(pattern);
        return;
    }

    // the matching '}', and the choices between, split at the commas outside any inner {}
    std::vector<std::string> choices(1);

    for (close = open + 1; close < pattern.size(); close++)
    {
        char c = pattern[close];

        if (c == '}' && depth == 0)
            break;

        if (c == ',' && depth == 0)
        {
            choices.emplace_back();
            continue;
        }

        depth += c == '{' ? 1 : c == '}' ? -1 : 0;
        choices.back() += c;
    }

    if (close == pattern.size())
    {
        patterns->push_back(pattern);
        return;
    }

    for (const std::string &choice : choices)
        Expand(pattern.substr(0, open) + choice + pattern.substr(close + 1), patterns);
}

//
//	Whether a section's pattern takes in a file, by its path from the
//	.editorconfig's folder. A pattern with no '/' is a name, in any folder
//	below; one with a '/' is a path from the .editorconfig's folder.
//
bool Matches(const std::string &section, const std::string &path)
{
    std::vector<std::string> patterns;

    Expand(section, &patterns);

    for (std::string pattern : patterns)
    {
        if (pattern.find('/') == std::string::npos)
            pattern = "**/" + pattern;
        else if (pattern[0] == '/')
            pattern.erase(0, 1);

#ifdef _WIN32
        if (glob(pattern.c_str(), path.c_str(), false, true))
#else
        if (glob(pattern.c_str(), path.c_str(), false, false))
#endif
            return true;
    }

    return false;
}

// What one .editorconfig says about a file, over what's said already: true if it's the root
bool ReadFile(const fs::path &file, const std::string &path, TextConfig *config)
{
    std::ifstream stream(file, std::ios::binary);
    std::string   line;
    std::string   section;
    bool          preamble = true;
    bool          matched  = false;
    bool          root     = false;
    size_t        read     = 0;

    while (std::getline(stream, line) && read < EDITORCONFIG_LIMIT)
    {
        read += line.size() + 1;
        line  = Trim(line);

        if (line.empty() || line[0] == '#' || line[0] == ';')
            continue;

        if (line[0] == '[' && line.back() == ']')
        {
            preamble = false;
            matched  = Matches(line.substr(1, line.size() - 2), path);
            continue;
        }

        size_t equals = line.find('=');

        if (equals == std::string::npos)
            continue;

        std::string key   = Lower(Trim(line.substr(0, equals)));
        std::string value = Lower(Trim(line.substr(equals + 1)));

        if (preamble)
        {
            root = root || (key == "root" && value == "true");
            continue;
        }

        if (!matched)
            continue;

        if (key == "indent_style")
        {
            config->indent = value == "tab"     ? TEXTCONFIG_TABS
                             : value == "space" ? TEXTCONFIG_SPACES
                                                : TEXTCONFIG_UNKNOWN;
        }
        else if (key == "end_of_line")
        {
            config->lineBreak = value == "lf" ? TXL_LF : value == "crlf" ? TXL_CRLF : value == "cr" ? TXL_CR : 0;
        }
        else if (key == "trim_trailing_whitespace")
        {
            config->trailing = value == "true"    ? TEXTCONFIG_TRIM
                               : value == "false" ? TEXTCONFIG_KEEP
                                                  : TEXTCONFIG_UNKNOWN;
        }
    }

    return root;
}
}

TextConfig ReadEditorConfig(const seqfilechar *filename)
{
    TextConfig            config = {};
    std::error_code       error;
    fs::path              path   = fs::absolute(fs::path(filename), error);
    std::vector<fs::path> folders;

    if (error)
        return config;

    // the folders with an .editorconfig, nearest first, up to the root one
    for (fs::path folder = path.parent_path();; folder = folder.parent_path())
    {
        fs::path   file = folder / ".editorconfig";
        TextConfig none = {};

        if (fs::is_regular_file(file, error))
        {
            folders.push_back(folder);

            if (ReadFile(file, "", &none))
                break;
        }

        if (folder == folder.parent_path())
            break;
    }

    // the furthest first, so the nearest has the last word
    for (auto folder = folders.rbegin(); folder != folders.rend(); ++folder)
        ReadFile(*folder / ".editorconfig", Utf8(path.lexically_relative(*folder)), &config);

    return config;
}
