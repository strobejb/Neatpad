// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		TextRegex.h
//
//	PURPOSE:	Searching by regular expression: what's typed is one when
//				they're allowed and it starts with '/'. The rest, without a
//				closing '/', is an ECMAScript pattern (std::regex), matched
//				within a line at a time.
//
//	NOTES:		www.catch22.net
//

#ifndef TEXTREGEX_INCLUDED
#define TEXTREGEX_INCLUDED

#include <regex>
#include <string>
#include "TextDocument.h"

class TextRegex
{
public:
    // Whether what's typed is a regular expression: allowed, and starting with '/'
    static bool is_regex(const tchar_t *text, uint32_t length, bool allowed);

    // The compiled regular expression for what's typed, if it is one, or 0. The
    // last one asked for in each thread is kept, so asking again is cheap.
    static const TextRegex *get(const tchar_t *text, uint32_t length, bool allowed, bool matchcase, bool wholeword);

    // Whether it compiled, and if not why, in English (ASCII)
    bool        valid() const;
    const char *error() const;

    // The matches in one line's text, in order, none of them empty: found
    // returns false to stop. A pattern too complex to match finds no more.
    template <typename Found> void matches(const tchar_t *line, uint32_t length, Found found) const;

    // The first match in [from, to), or the last one going backwards
    bool find(TextDocument *doc, TextPos from, TextPos to, bool backwards, TextPos *begin, TextPos *end) const;

    // What replaces the match [begin, end): replace, with $1 to $99 its groups
    // and $& the match, as ECMAScript's replace has them
    std::basic_string<tchar_t> replacement(TextDocument *doc, TextPos begin, TextPos end, const tchar_t *replace,
                                           uint32_t replace_length) const;

private:
    TextRegex(const tchar_t *text, uint32_t length, bool matchcase, bool wholeword);

    bool whole(const tchar_t *line, uint32_t length, uint32_t begin, uint32_t end) const;
    bool line_text(TextDocument *doc, const TextCoord &line, std::basic_string<tchar_t> *text) const;

    std::basic_string<tchar_t> m_typed;
    bool                       m_matchcase;
    bool                       m_wholeword;
    bool                       m_valid;
    std::string                m_error;
    std::basic_regex<tchar_t>  m_regex;
};

template <typename Found> void TextRegex::matches(const tchar_t *line, uint32_t length, Found found) const
{
    typedef std::regex_iterator<const tchar_t *> iterator;

    if (!m_valid)
        return;

    try
    {
        for (iterator at(line, line + length, m_regex), done; at != done; ++at)
        {
            uint32_t begin = (uint32_t)at->position(0);
            uint32_t end   = begin + (uint32_t)at->length(0);

            if (begin != end && whole(line, length, begin, end) && !found(begin, end))
                return;
        }
    }
    catch (const std::regex_error &)
    {
    }
}

#endif
