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

#include <algorithm>
#include <filesystem>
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
    FileList                        *list = new FileList;
    fs::path                         root = path_of(folder);
    std::error_code                  error;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, error);

    for (; !error && it != fs::recursive_directory_iterator(); it.increment(error))
    {
        std::error_code kind;

        if ((stop && *stop) || list->paths.size() >= max)
            break;

        if (!hidden && is_hidden(*it))
        {
            if (it->is_directory(kind))
                it.disable_recursion_pending();

            continue;
        }

        if (it->is_regular_file(kind))
            list->paths.push_back(utf8_of(it->path().lexically_relative(root)));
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

    // the best first; then the shorter path, then in name order
    auto better = [list](const Match &a, const Match &b) {
        const std::string &x = list->paths[a.index];
        const std::string &y = list->paths[b.index];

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
