// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		Glob.h
//
//	PURPOSE:	Wildcard patterns, for FileFinder's .gitignore and Find in
//				Files' patterns. Internal to FileSearch: C++ only.
//
#ifndef NEATPAD_GLOB_INCLUDED
#define NEATPAD_GLOB_INCLUDED

namespace glob_detail
{
inline char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}
}

// A pattern matching all of text. '?' is any one character but '/', '*' any
// characters, and '**' any characters and folders: "a/**/b" is "a/b" too.
// '*' stays within a folder unless across is set. Case is ignored if fold is.
inline bool glob(const char *pattern, const char *text, bool across, bool fold)
{
    using glob_detail::lower;

    for (;; pattern++, text++)
    {
        if (*pattern == '*')
        {
            bool        twice = pattern[1] == '*';
            const char *rest  = pattern + (twice ? 2 : 1);

            while (*rest == '*')
                rest++;

            // "**/": no folders at all
            if (twice && *rest == '/' && glob(rest + 1, text, across, fold))
                return true;

            for (const char *from = text;; from++)
            {
                if (glob(rest, from, across, fold))
                    return true;

                if (!*from || (*from == '/' && !twice && !across))
                    return false;
            }
        }

        if (!*pattern)
            return !*text;

        if (!*text)
            return false;

        if (*pattern == '?' ? *text == '/' : fold ? lower(*pattern) != lower(*text) : *pattern != *text)
            return false;
    }
}

#endif
