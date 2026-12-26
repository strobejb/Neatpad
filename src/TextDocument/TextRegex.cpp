// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		TextRegex.cpp
//
//	PURPOSE:	Searching by regular expression (see TextRegex.h). The
//				document is searched a line at a time, each line's text in the
//				build's own units, so a match never spans a line break; a line
//				longer than REGEX_LINE_LIMIT units is searched in its first part.
//
//	NOTES:		www.catch22.net
//

#include <algorithm>
#include <memory>
#include <vector>
#include "TextRegex.h"

#define REGEX_LINE_LIMIT (1 << 20)

bool TextRegex::is_regex(const tchar_t *text, uint32_t length, bool allowed)
{
    return allowed && text && length > 0 && text[0] == '/';
}

const TextRegex *TextRegex::get(const tchar_t *text, uint32_t length, bool allowed, bool matchcase, bool wholeword)
{
    thread_local std::unique_ptr<TextRegex> last;

    if (!is_regex(text, length, allowed))
        return 0;

    if (!last || last->m_matchcase != matchcase || last->m_wholeword != wholeword ||
        last->m_typed.compare(0, std::basic_string<tchar_t>::npos, text, length) != 0)
    {
        last.reset(new TextRegex(text, length, matchcase, wholeword));
    }

    return last.get();
}

// The pattern is what follows the '/', without a closing one (unless it's escaped)
TextRegex::TextRegex(const tchar_t *text, uint32_t length, bool matchcase, bool wholeword)
    : m_typed(text, length), m_matchcase(matchcase), m_wholeword(wholeword), m_valid(false)
{
    std::basic_string<tchar_t> pattern(text + 1, length - 1);
    size_t                     size = pattern.size();

    if (size > 0 && pattern[size - 1] == '/' && !(size > 1 && pattern[size - 2] == '\\'))
        pattern.erase(size - 1);

    try
    {
        m_regex = std::basic_regex<tchar_t>(pattern, matchcase ? std::regex_constants::ECMAScript
                                                               : std::regex_constants::ECMAScript |
                                                                     std::regex_constants::icase);
        m_valid = true;
    }
    catch (const std::regex_error &error)
    {
        m_error = error.what();
    }
}

bool TextRegex::valid() const
{
    return m_valid;
}

const char *TextRegex::error() const
{
    return m_error.c_str();
}

// With whole words: no word character before a match that starts with one,
// nor after one that ends with one, as plain text's whole words
bool TextRegex::whole(const tchar_t *line, uint32_t length, uint32_t begin, uint32_t end) const
{
    if (!m_wholeword)
        return true;

    if (TextDocument::is_word_unit((uint32_t)line[begin]) && begin > 0 &&
        TextDocument::is_word_unit((uint32_t)line[begin - 1]))
        return false;

    return !(TextDocument::is_word_unit((uint32_t)line[end - 1]) && end < length &&
             TextDocument::is_word_unit((uint32_t)line[end]));
}

// A line's text, without its line break
bool TextRegex::line_text(TextDocument *doc, const TextCoord &line, std::basic_string<tchar_t> *text) const
{
    size_w   bytes = line.line_next.byte_offset - line.line_begin.byte_offset;
    uint32_t size  = (uint32_t)std::min(bytes * (TCHAR_UTF8 ? 3 : 1) + 1, (size_w)REGEX_LINE_LIMIT);
    uint32_t units;

    text->resize(size);
    units = doc->getline(line, &(*text)[0], size);

    while (units > 0 && ((*text)[units - 1] == '\n' || (*text)[units - 1] == '\r'))
        units--;

    text->resize(units);
    return true;
}

bool TextRegex::find(TextDocument *doc, TextPos from, TextPos to, bool backwards, TextPos *begin,
                     TextPos *end) const
{
    std::basic_string<tchar_t> text;
    LineIterator               lines = doc->line_at(backwards ? to : from);

    if (!m_valid)
        return false;

    try
    {
        for (;;)
        {
            const TextCoord &line  = lines.line();
            bool             found = false;

            if (backwards ? line.line_next <= from : line.line_begin >= to)
                break;

            line_text(doc, line, &text);

            // forwards the first match in range, backwards the last
            matches(text.data(), (uint32_t)text.size(), [&](uint32_t b, uint32_t e) {
                TextCoord matchBegin;
                TextCoord matchEnd;

                doc->coord_from_line_pos(&line, b, &matchBegin);
                doc->coord_from_line_pos(&line, e, &matchEnd);

                if (matchBegin < from)
                    return true;

                if (matchEnd > to)
                    return false;

                *begin = matchBegin;
                *end   = matchEnd;
                found  = true;
                return backwards;
            });

            if (found)
                return true;

            if (backwards ? !lines.prev() : !lines.next())
                break;
        }
    }
    catch (const std::regex_error &)
    {
        // too complex to match: as if there's no match
    }

    return false;
}

std::basic_string<tchar_t> TextRegex::replacement(TextDocument *doc, TextPos begin, TextPos end,
                                                  const tchar_t *replace, uint32_t replace_length) const
{
    typedef std::regex_iterator<const tchar_t *> iterator;

    std::basic_string<tchar_t> format(replace ? replace : (const tchar_t *)0, replace ? replace_length : 0);
    std::basic_string<tchar_t> text;
    TextCoord                  first;
    TextCoord                  last;

    if (!m_valid || !doc->coord_from_pos(begin, &first) || !doc->coord_from_pos(end, &last))
        return format;

    line_text(doc, first, &text);

    try
    {
        for (iterator at(text.data(), text.data() + text.size(), m_regex), done; at != done; ++at)
        {
            if ((size_w)at->position(0) == first.column && (size_w)(at->position(0) + at->length(0)) == last.column)
                return at->format(format);
        }
    }
    catch (const std::regex_error &)
    {
    }

    return format;
}
