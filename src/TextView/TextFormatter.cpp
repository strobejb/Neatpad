// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		TextFormatter.cpp
//
//	PURPOSE:	Edits that reshape whole lines (TextFormatter.h), and the
//				view's side of them, TextView::Format, at the end
//
//	NOTES:		www.catch22.net
//

#include <algorithm>
#include <type_traits>
#include <vector>

#include "TextFormatter.h"
#include "TextViewInternal.h"

namespace
{
typedef TextFormatter::Text Text;

// A line: its text, and its line break apart, as it's kept as it was
struct Line
{
    Text text;
    Text lineBreak;
};

// ASCII text in the build's units
Text Units(const std::string &ascii)
{
    return Text(ascii.begin(), ascii.end());
}

// The text, a line at a time; the last line has no line break, perhaps
std::vector<Line> Split(const Text &text)
{
    std::vector<Line> lines;
    size_t            at = 0;

    while (at < text.size())
    {
        size_t end  = text.find_first_of(Units("\r\n"), at);
        Line   line;

        if (end == Text::npos)
            end = text.size();

        line.text = text.substr(at, end - at);
        at        = end;

        if (at < text.size() && text[at] == '\r')
            line.lineBreak += text[at++];

        if (at < text.size() && text[at] == '\n')
            line.lineBreak += text[at++];

        lines.push_back(line);
    }

    return lines;
}

// How much of a line is spaces and tabs at its start: all of it, if it's blank
size_t IndentLength(const Text &text)
{
    size_t indent = 0;

    while (indent < text.size() && (text[indent] == ' ' || text[indent] == '\t'))
        indent++;

    return indent;
}

bool IsBlank(const Text &text)
{
    return IndentLength(text) == text.size();
}

bool StartsWith(const Text &text, size_t at, const Text &prefix)
{
    return text.compare(at, prefix.size(), prefix) == 0;
}

bool EndsWith(const Text &text, const Text &suffix)
{
    return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// A line without the spaces and tabs at its end
size_t TrimmedEnd(const Text &text)
{
    size_t end = text.size();

    while (end > 0 && (text[end - 1] == ' ' || text[end - 1] == '\t'))
        end--;

    return end;
}

// A text unit as a number, whatever the build's units are
uint32_t Unit(tchar_t c)
{
    return (uint32_t)(std::make_unsigned<tchar_t>::type)c;
}

// Whether a text unit continues a character rather than starting one
bool Continues(tchar_t c)
{
    if (sizeof(tchar_t) == 1)
        return (Unit(c) & 0xC0) == 0x80;

    return Unit(c) >= 0xDC00 && Unit(c) <= 0xDFFF;
}

// How wide text is, in characters, a tab reaching the next tab stop
size_t Columns(const Text &text, size_t tabWidth)
{
    size_t column = 0;

    for (tchar_t c : text)
    {
        if (c == '\t')
            column = (column / tabWidth + 1) * tabWidth;
        else if (!Continues(c))
            column++;
    }

    return column;
}

// A line with its tabs as spaces, its text in the same columns
Text Expanded(const Text &text, size_t tabWidth)
{
    Text   result;
    size_t column = 0;

    for (tchar_t c : text)
    {
        if (c == '\t')
        {
            size_t next = (column / tabWidth + 1) * tabWidth;

            result.append(next - column, ' ');
            column = next;
            continue;
        }

        result += c;

        if (!Continues(c))
            column++;
    }

    return result;
}
}

TextFormatter::TextFormatter(const TextFormatOptions &options)
    : m_indent(options.insertSpaces ? Text(max_of(options.tabWidth, 1), ' ') : Units("\t")),
      m_lineBreak(Units(options.lineBreak)),
      m_tabWidth(max_of(options.tabWidth, 1)), m_line(Units(options.commentLine)),
      m_start(Units(options.commentStart)), m_end(Units(options.commentEnd))
{
    for (const std::string &separator : options.align)
        m_align.push_back(Units(separator));
}

TextFormatOptions TextFormatter::Options(const SyntaxDefinition *definition)
{
    TextFormatOptions options;

    if (definition)
    {
        options.commentLine  = definition->commentLine;
        options.commentStart = definition->commentStart;
        options.commentEnd   = definition->commentEnd;
        options.align        = definition->align;
    }

    return options;
}

bool TextFormatter::ToggleComment(const Text &text, Text *result, const Text &above, const Text &below) const
{
    std::vector<Line> lines     = Split(text);
    bool              block     = m_line.empty();
    bool              commented = true;
    bool              any       = false;
    size_t            indent    = Text::npos;

    if (block && (m_start.empty() || m_end.empty()))
        return false;

    // the least indent, and whether every line is commented already
    for (const Line &line : lines)
    {
        size_t at = IndentLength(line.text);

        if (IsBlank(line.text))
            continue;

        any    = true;
        indent = min_of(indent, at);

        if (block)
        {
            Text trimmed = line.text.substr(0, TrimmedEnd(line.text));

            commented = commented && StartsWith(trimmed, at, m_start) &&
                        EndsWith(trimmed, m_end) && trimmed.size() - at >= m_start.size() + m_end.size();
        }
        else
        {
            commented = commented && StartsWith(line.text, at, m_line);
        }
    }

    if (!any)
        return false;

    // in line with a comment above or below, where its indent starts every line
    if (!commented)
    {
        const Text &open = block ? m_start : m_line;

        for (const Text *nearby : {&above, &below})
        {
            size_t at    = IndentLength(*nearby);
            bool   fits  = !IsBlank(*nearby) && StartsWith(*nearby, at, open);
            Text   start = nearby->substr(0, at);

            for (const Line &line : lines)
                fits = fits && (IsBlank(line.text) || StartsWith(line.text, 0, start));

            if (fits)
            {
                indent = at;
                break;
            }
        }
    }

    result->clear();

    for (Line &line : lines)
    {
        size_t at = IndentLength(line.text);

        if (!IsBlank(line.text))
        {
            const Text &open = block ? m_start : m_line;

            if (commented)
            {
                // the marker off, and the space after it
                size_t length = open.size();

                if (at + length < line.text.size() && line.text[at + length] == ' ')
                    length++;

                line.text.erase(at, length);

                if (block)
                {
                    size_t end = TrimmedEnd(line.text);

                    line.text.erase(end - m_end.size());

                    if (!line.text.empty() && line.text.back() == ' ')
                        line.text.pop_back();
                }
            }
            else
            {
                // the marker on, at the least indent, and a space after it
                line.text.insert(indent, open + Units(" "));

                if (block)
                    line.text.insert(TrimmedEnd(line.text), Units(" ") + m_end);
            }
        }

        *result += line.text + line.lineBreak;
    }

    return true;
}

bool TextFormatter::Indent(const Text &text, Text *result) const
{
    std::vector<Line> lines = Split(text);
    bool              any   = false;

    result->clear();

    for (const Line &line : lines)
    {
        if (!IsBlank(line.text))
        {
            *result += m_indent;
            any = true;
        }

        *result += line.text + line.lineBreak;
    }

    return any;
}

bool TextFormatter::Outdent(const Text &text, Text *result) const
{
    std::vector<Line> lines = Split(text);
    bool              any   = false;

    result->clear();

    for (Line &line : lines)
    {
        size_t length = 0;

        if (!line.text.empty() && line.text[0] == '\t')
            length = 1;

        while (length < line.text.size() && length < (size_t)m_tabWidth && line.text[length] == ' ')
            length++;

        line.text.erase(0, length);
        any = any || length > 0;

        *result += line.text + line.lineBreak;
    }

    return any;
}

//
//	The lines' text in another order: each line's text moves, and the line
//	breaks stay where they were, so a last line without one stays without
//
static Text Reorder(const std::vector<Line> &lines, const std::vector<size_t> &order)
{
    Text result;

    for (size_t i = 0; i < lines.size(); i++)
        result += lines[order[i]].text + lines[i].lineBreak;

    return result;
}

bool TextFormatter::MoveUp(const Text &text, Text *result) const
{
    std::vector<Line>   lines = Split(text);
    std::vector<size_t> order;

    if (lines.size() < 2)
        return false;

    // the first line, the one above, goes below the rest
    for (size_t i = 1; i < lines.size(); i++)
        order.push_back(i);

    order.push_back(0);
    *result = Reorder(lines, order);
    return true;
}

bool TextFormatter::MoveDown(const Text &text, Text *result) const
{
    std::vector<Line>   lines = Split(text);
    std::vector<size_t> order;

    if (lines.size() < 2)
        return false;

    // the last line, the one below, goes above the rest
    order.push_back(lines.size() - 1);

    for (size_t i = 0; i + 1 < lines.size(); i++)
        order.push_back(i);

    *result = Reorder(lines, order);
    return true;
}

bool TextFormatter::TidyWhitespace(const Text &text, const TextConfig &config, Text *result) const
{
    std::vector<Line> lines = Split(text);
    size_t            tab   = (size_t)m_tabWidth;

    result->clear();

    for (Line &line : lines)
    {
        size_t indent = IndentLength(line.text);
        size_t width  = Columns(line.text.substr(0, indent), tab);

        // as the file has it: no tabs at all, or an indent of tabs and fewer
        // than a tab's width of spaces after them
        if (config.indent == TEXTCONFIG_SPACES)
            line.text = Expanded(line.text, tab);
        else if (config.indent == TEXTCONFIG_TABS)
            line.text.replace(0, indent, Text(width / tab, '\t') + Text(width % tab, ' '));

        if (config.trailing != TEXTCONFIG_KEEP)
            line.text.erase(TrimmedEnd(line.text));

        *result += line.text + line.lineBreak;
    }

    return true;
}

bool TextFormatter::Duplicate(const Text &text, Text *result) const
{
    if (text.empty())
        return false;

    // a last line without a line break gets one, before its copy
    if (text.back() != '\n' && text.back() != '\r')
        *result = text + m_lineBreak + text;
    else
        *result = text + text;

    return true;
}

//
//	Align, and what it takes a line apart with
//
namespace
{
// The part of a line before an offset, without the spaces and tabs at its end
size_t TrimmedEnd(const Text &text, size_t end)
{
    while (end > 0 && (text[end - 1] == ' ' || text[end - 1] == '\t'))
        end--;

    return end;
}

// How many round and square brackets text leaves open, given how many were
// open before it: never fewer than none
int Brackets(const Text &plain, size_t end, int open)
{
    for (size_t i = 0; i < end; i++)
    {
        if (plain[i] == '(' || plain[i] == '[')
            open++;
        else if ((plain[i] == ')' || plain[i] == ']') && open > 0)
            open--;
    }

    return open;
}

// A line with its strings and comments blanked out, as the kind of each unit
// says, so a separator, a bracket or a space in them isn't found
Text Blanked(const Text &text, const SyntaxKind *kinds)
{
    Text plain = text;

    for (size_t i = 0; i < plain.size(); i++)
    {
        if (kinds[i] == SyntaxKind::Comment || kinds[i] == SyntaxKind::String || kinds[i] == SyntaxKind::Escape)
            plain[i] = '_';
    }

    return plain;
}

// Where the comment at the end of a line starts, as the kind of each unit
// says: npos for none
size_t TrailingComment(const Text &text, const SyntaxKind *kinds)
{
    size_t end = TrimmedEnd(text);
    size_t at  = end;

    while (at > 0 && (kinds[at - 1] == SyntaxKind::Comment || text[at - 1] == ' ' || text[at - 1] == '\t'))
        at--;

    while (at < end && kinds[at] != SyntaxKind::Comment)
        at++;

    return at < end ? at : Text::npos;
}

// The first separator before end, outside brackets (a default argument's '='
// isn't one). A '=' that's part of ==, !=, <=, >=, +=, => and the like isn't
// one either, nor another doubled, as : is in ::. Its length goes in length.
size_t FindSeparator(const Text &plain, size_t end, const std::vector<Text> &separators, size_t *length)
{
    static const Text before = Units("=!<>+-*/%&|^:~?");
    int               open   = 0;

    for (size_t i = 0; i < end; i++)
    {
        for (const Text &separator : separators)
        {
            size_t n = separator.size();

            if (open > 0 || i + n > end || plain.compare(i, n, separator) != 0)
                continue;

            tchar_t prior = i > 0 ? plain[i - 1] : ' ';
            tchar_t next  = i + n < plain.size() ? plain[i + n] : ' ';
            bool    part;

            if (separator == Units("="))
                part = before.find(prior) != Text::npos || next == '=' || next == '>';
            else
                part = prior == separator[0] || next == separator[0];

            if (part)
                continue;

            *length = n;
            return i;
        }

        if (plain[i] == '(' || plain[i] == '[')
            open++;
        else if ((plain[i] == ')' || plain[i] == ']') && open > 0)
            open--;
    }

    return Text::npos;
}

// What Align needs of the language and the settings
struct Language
{
    std::vector<Text> separators;
    size_t            tabWidth;
};

// A line taken apart to be lined up, by its columns (TextFormatter::ALIGN_*):
// the name, with its punctuation; a function's parameters; the separator and
// what follows it; the comment
struct Parts
{
    Text   head;                                 // what comes before the name, or the separator without one
    Text   part[TextFormatter::ALIGN_COLUMNS];   // each column's text, or nothing
    size_t at[TextFormatter::ALIGN_COLUMNS];     // the column each starts at now (the name's letters)
    size_t offset[TextFormatter::ALIGN_COLUMNS]; // and where in the line: npos where there isn't one
    size_t hang;                                 // how much of the name is punctuation in front of its letters
    bool   spaced;                               // the parameters are apart from the name
    bool   aligns;                               // false for a blank line, a comment alone, or one in brackets
};

// A line taken apart, with the kind of each of its units. open is how many
// brackets the lines before left open, and what this one leaves. A line inside
// them goes on from the one before, so it stays as it is.
Parts TakeApart(const Text &text, const SyntaxKind *kinds, const Language &language, int *open)
{
    Parts  parts   = {};
    Text   plain   = Blanked(text, kinds);
    size_t indent  = IndentLength(text);
    size_t comment = TrailingComment(text, kinds);

    if (comment == Text::npos)
        comment = text.size();

    size_t length    = 0;
    size_t code      = TrimmedEnd(text, comment);
    size_t separator = FindSeparator(plain, code, language.separators, &length);
    Text   token     = separator == Text::npos ? Text() : text.substr(separator, length);
    bool   keeps     = !token.empty() && token.back() == ' '; // ": " keeps to the word before it
    size_t end       = code;

    if (separator != Text::npos && keeps)
        end = separator + TrimmedEnd(token);
    else if (separator != Text::npos)
        end = TrimmedEnd(text, separator);

    parts.aligns = code > indent && *open == 0;
    *open        = Brackets(plain, code, *open);

    for (size_t &offset : parts.offset)
        offset = Text::npos;

    if (!parts.aligns)
        return parts;

    if (comment < text.size())
    {
        parts.part[TextFormatter::ALIGN_COMMENT]   = text.substr(comment, TrimmedEnd(text) - comment);
        parts.at[TextFormatter::ALIGN_COMMENT]     = Columns(text.substr(0, comment), language.tabWidth);
        parts.offset[TextFormatter::ALIGN_COMMENT] = comment;
    }

    if (separator != Text::npos)
    {
        size_t after = separator + length;
        size_t value = after + IndentLength(text.substr(after, code - after));
        Text  &part  = parts.part[TextFormatter::ALIGN_EQUALS];

        // what follows a separator that keeps to the word before it lines up;
        // otherwise the separator does, a space between it and what follows
        if (keeps && value < code)
        {
            part                                      = text.substr(value, code - value);
            parts.at[TextFormatter::ALIGN_EQUALS]     = Columns(text.substr(0, value), language.tabWidth);
            parts.offset[TextFormatter::ALIGN_EQUALS] = value;
        }
        else if (!keeps)
        {
            part = token.substr(0, TrimmedEnd(token));

            if (value < code)
                part += Units(" ") + text.substr(value, code - value);

            parts.at[TextFormatter::ALIGN_EQUALS]     = Columns(text.substr(0, separator), language.tabWidth);
            parts.offset[TextFormatter::ALIGN_EQUALS] = separator;
        }
    }

    // the last word before the separator, or before a '(' ahead of it, after
    // another word: the name, if it has a letter. A function's parameters
    // follow it.
    size_t paren = plain.find('(');
    size_t named = paren < end ? TrimmedEnd(text, paren) : end;
    size_t word  = named;

    while (word > indent && plain[word - 1] != ' ' && plain[word - 1] != '\t')
        word--;

    size_t type    = TrimmedEnd(text, word);
    size_t letters = word;

    while (letters < named && !TextDocument::is_word_unit(Unit(text[letters])))
        letters++;

    if (type <= indent || letters == named)
    {
        parts.head = text.substr(0, end);
        return parts;
    }

    parts.head                              = text.substr(0, type);
    parts.part[TextFormatter::ALIGN_NAME]   = text.substr(word, named - word);
    parts.hang                              = letters - word;
    parts.at[TextFormatter::ALIGN_NAME]     = Columns(text.substr(0, letters), language.tabWidth);
    parts.offset[TextFormatter::ALIGN_NAME] = letters;

    if (named < end)
    {
        parts.part[TextFormatter::ALIGN_PARAMS]   = text.substr(paren, end - paren);
        parts.spaced                              = named < paren;
        parts.at[TextFormatter::ALIGN_PARAMS]     = Columns(text.substr(0, paren), language.tabWidth);
        parts.offset[TextFormatter::ALIGN_PARAMS] = paren;
    }

    return parts;
}

// The lines taken apart, with the kind of each unit of them
std::vector<Parts> TakeApart(const std::vector<Line> &lines, const std::vector<SyntaxKind> &kinds,
                             const Language &language)
{
    std::vector<Parts> parts;
    int                open = 0;
    size_t             at   = 0;

    for (const Line &line : lines)
    {
        parts.push_back(TakeApart(line.text, kinds.data() + at, language, &open));
        at += line.text.size() + line.lineBreak.size();
    }

    return parts;
}
}

//
//	Lining up is done a column at a time, left to right: the names, then the
//	'=' after the widest of what's before it, then the comments after the
//	widest code, padded with spaces. Each goes one space after the widest, or
//	where a line has it furthest along already, so a gap made wider on one
//	line widens the others to it. A column moved a tab stop takes the ones
//	after it along.
//
bool TextFormatter::Align(const Text &text, const std::vector<SyntaxKind> &kinds, Text *result, int column,
                          int shift) const
{
    Language           language = {m_align, (size_t)m_tabWidth};
    std::vector<Line>  lines    = Split(text);
    std::vector<Parts> parts;
    std::vector<Text>  built(lines.size());
    size_t             tab      = (size_t)m_tabWidth;
    int64_t            moved    = 0;
    bool               any      = false;

    if (kinds.size() != text.size())
        return false;

    parts = TakeApart(lines, kinds, language);

    for (size_t i = 0; i < parts.size(); i++)
    {
        built[i] = parts[i].head;
        any      = any || parts[i].aligns;
    }

    if (!any)
        return false;

    for (int k = 0; k < ALIGN_COLUMNS; k++)
    {
        size_t gap      = k == ALIGN_PARAMS ? 0 : 1; // a function's '(' can follow its name
        size_t needed   = 0;
        size_t furthest = 0;
        bool   has      = false;
        bool   spaced   = false;

        // one space after the widest of what comes before, or where a line has it
        for (size_t i = 0; i < parts.size(); i++)
        {
            if (parts[i].part[k].empty())
                continue;

            has      = true;
            spaced   = spaced || parts[i].spaced;
            needed   = max_of(needed, Columns(built[i], tab) + gap + (k == ALIGN_NAME ? parts[i].hang : 0));
            furthest = max_of(furthest, parts[i].at[k]);
        }

        if (!has)
            continue;

        // the parameters stay with their names until they're set apart
        bool   attached = k == ALIGN_PARAMS && !spaced;
        size_t at       = needed;

        if (!attached)
            at = max_of(needed, (size_t)max_of((int64_t)furthest + moved, (int64_t)0));

        size_t target = at;

        // a tab stop further, or back, but no closer than fits; parameters
        // back from as close as fits go back to their names
        if (k == column && shift > 0)
        {
            target   = (at / tab + 1) * tab;
            attached = false;
        }
        else if (k == column && shift < 0 && k == ALIGN_PARAMS && at == needed)
        {
            attached = true;
        }
        else if (k == column && shift < 0 && at > 0)
        {
            target = max_of(needed, (at - 1) / tab * tab);
        }

        moved += (int64_t)target - (int64_t)at;

        for (size_t i = 0; i < parts.size(); i++)
        {
            size_t hang = k == ALIGN_NAME ? parts[i].hang : 0;

            if (parts[i].part[k].empty())
                continue;

            if (!attached)
                built[i] += Text(target - hang - Columns(built[i], tab), ' ');

            built[i] += parts[i].part[k];
        }
    }

    result->clear();

    for (size_t i = 0; i < lines.size(); i++)
        *result += (parts[i].aligns ? built[i] : lines[i].text) + lines[i].lineBreak;

    return true;
}

std::vector<TextFormatter::AlignStops> TextFormatter::Stops(const Text &text,
                                                            const std::vector<SyntaxKind> &kinds) const
{
    Language                language = {m_align, (size_t)m_tabWidth};
    std::vector<AlignStops> stops;

    if (kinds.size() != text.size())
        return stops;

    for (const Parts &parts : TakeApart(Split(text), kinds, language))
    {
        AlignStops line;

        std::copy(std::begin(parts.offset), std::end(parts.offset), line.begin());
        stops.push_back(line);
    }

    return stops;
}

//
//	The view's side: the lines the selection is on (or the caret's) are read,
//	reshaped by a TVF_* action, and put back as one undo step, the new lines
//	selected, or the caret kept where it was in its line. Moving takes in the
//	line above or below as well, which the lines swap with.
//

// The most text an action reshapes at once
#define FORMAT_BYTE_LIMIT (16 << 20)

// The language's options, with the view's settings
TextFormatOptions TextView::FormatOptions()
{
    TextFormatOptions options = m_formatOptions;

    options.tabWidth     = m_nTabWidthChars;
    options.insertSpaces = CheckStyle(TXS_INSERTSPACES);
    options.lineBreak    = m_nCRLFMode == TXL_LF ? "\n" : m_nCRLFMode == TXL_CR ? "\r" : "\r\n";
    return options;
}

bool TextView::Format(uint32_t action)
{
    TextCoord           start, end, first, last;
    TextFormatter::Text result;
    bool                selected = GetSelection(&start, &end);
    bool                byLine   = action == TVF_MOVEUP || action == TVF_MOVEDOWN || action == TVF_DUPLICATE;
    size_w              caretLine, anchorLine, firstLine, lastLine;
    size_w              caretColumn  = m_cursorPos.column;
    size_w              anchorColumn = m_selAnchor.column;

    if (action == TVF_ALIGN || action == TVF_ALIGNLEFT || action == TVF_ALIGNRIGHT)
        return AlignLines(action);

    if (m_nEditMode == MODE_READONLY || !LineFromPos(m_cursorPos, &caretLine) || !LineFromPos(m_selAnchor, &anchorLine))
        return false;

    TextFormatter formatter(FormatOptions());

    if (!selected)
        start = end = m_cursorPos;

    // whole lines: a selection ending at a line's start leaves that line out
    if (selected && end.column == 0 && end.line_begin > start.line_begin)
        m_pTextDoc->coord_from_pos(TextPos(end.line_begin.byte_offset - 1), &end);

    if (!m_pTextDoc->coord_from_pos(start.line_begin, &first) || !m_pTextDoc->coord_from_pos(end.line_begin, &last) ||
        !LineFromPos(first, &firstLine) || !LineFromPos(last, &lastLine))
        return false;

    TextPos from = first.line_begin;
    TextPos to   = last.line_next;

    // the line above, or below, but not the empty one after a last line break
    if (action == TVF_MOVEUP)
    {
        TextCoord above;

        if (from.byte_offset == 0 || !m_pTextDoc->coord_from_pos(TextPos(from.byte_offset - 1), &above))
            return false;

        from = above.line_begin;
    }

    if (action == TVF_MOVEDOWN)
    {
        TextCoord below;

        if (!m_pTextDoc->coord_from_pos(to, &below) || below.line_begin != to || below.line_next == below.line_begin)
            return false;

        to = below.line_next;
    }

    if (to.byte_offset - from.byte_offset > FORMAT_BYTE_LIMIT)
        return false;

    std::vector<tchar_t> buffer((size_t)(to.byte_offset - from.byte_offset) * 3 + 1);
    TextReader           reader = m_pTextDoc->text_from_range(from, to);
    TextFormatter::Text  lines(buffer.data(), reader.read(buffer.data(), (uint32_t)buffer.size()));
    bool                 done   = false;

    switch (action)
    {
    case TVF_TOGGLECOMMENT:
        done = formatter.ToggleComment(lines, &result, NearbyLine(from, true), NearbyLine(to, false));
        break;

    case TVF_INDENT:
        done = formatter.Indent(lines, &result);
        break;

    case TVF_OUTDENT:
        done = formatter.Outdent(lines, &result);
        break;

    case TVF_MOVEUP:
        done = formatter.MoveUp(lines, &result);
        break;

    case TVF_MOVEDOWN:
        done = formatter.MoveDown(lines, &result);
        break;

    case TVF_DUPLICATE:
        done = formatter.Duplicate(lines, &result);
        break;

    case TVF_TIDYWHITESPACE:
        done = selected && formatter.TidyWhitespace(lines, m_textConfig, &result);
        break;
    }

    if (!done || result == lines)
        return false;

    TextChange change = ReplaceLines(from, to, result.data(), result.size());

    if (byLine)
    {
        // the selection, or the caret, with its lines: a line up or down, or
        // onto the copy
        int64_t shift = action == TVF_MOVEUP ? -1 : action == TVF_MOVEDOWN ? 1 : (int64_t)(lastLine - firstLine + 1);

        PlaceCaret(anchorLine + shift, anchorColumn, caretLine + shift, caretColumn);
        return true;
    }

    if (selected)
    {
        // the new lines selected, as a whole
        m_pTextDoc->coord_from_pos(change.at, &m_selAnchor);
        m_pTextDoc->coord_from_pos(TextPos(change.at.byte_offset + change.inserted), &m_cursorPos);
        PlaceCaret();
        return true;
    }

    // the caret where it was in its line: moved along with the text, if it's
    // at or after where the line changed
    size_w same = 0;

    while (same < lines.size() && same < result.size() && lines[same] == result[same])
        same++;

    if (caretColumn >= same)
    {
        int64_t moved = (int64_t)caretColumn + (int64_t)result.size() - (int64_t)lines.size();

        caretColumn = (size_w)std::max<int64_t>(moved, (int64_t)same);
    }

    PlaceCaret(caretLine, caretColumn, caretLine, caretColumn);
    return true;
}

//
//	Whether an action can do anything: Toggle Comment needs the language's
//	comment, Align its separators and a selection, and Tidy Whitespace a
//	selection
//
bool TextView::CanFormat(uint32_t action)
{
    TextCoord start, end;

    if (m_nEditMode == MODE_READONLY)
        return false;

    if (action == TVF_TOGGLECOMMENT)
        return !m_formatOptions.commentLine.empty() || !m_formatOptions.commentStart.empty();

    if (action == TVF_ALIGN || action == TVF_ALIGNLEFT || action == TVF_ALIGNRIGHT)
        return m_pSyntax && !m_formatOptions.align.empty() && GetSelection(&start, &end);

    if (action == TVF_TIDYWHITESPACE)
        return GetSelection(&start, &end);

    return true;
}

//
//	Align, and moving one of its columns a tab stop (TVF_ALIGN, TVF_ALIGNLEFT
//	and TVF_ALIGNRIGHT), on the lines the selection is on. The caret, on the
//	last of them, shows the column: Align takes it on to the next column in
//	that line, round to the first, and the others move the column it's on (or
//	the first), taking it along. The selection keeps its lines.
//
bool TextView::AlignLines(uint32_t action)
{
    TextCoord start, end, first, last;
    size_w    firstLine, lastLine, caretLine, caretColumn;

    if (!CanFormat(action) || !GetSelection(&start, &end) || !LineFromPos(m_cursorPos, &caretLine))
        return false;

    // whole lines: a selection ending at a line's start leaves that line out
    if (end.column == 0 && end.line_begin > start.line_begin)
        m_pTextDoc->coord_from_pos(TextPos(end.line_begin.byte_offset - 1), &end);

    if (!m_pTextDoc->coord_from_pos(start.line_begin, &first) || !m_pTextDoc->coord_from_pos(end.line_begin, &last) ||
        !LineFromPos(first, &firstLine) || !LineFromPos(last, &lastLine))
        return false;

    TextPos from = first.line_begin;
    TextPos to   = last.line_next;

    if (to.byte_offset - from.byte_offset > FORMAT_BYTE_LIMIT)
        return false;

    // where the caret is in the last line, if it's there
    caretColumn = caretLine == lastLine ? m_cursorPos.column : 0;

    std::vector<tchar_t>    buffer((size_t)(to.byte_offset - from.byte_offset) * 3 + 1);
    TextReader              reader = m_pTextDoc->text_from_range(from, to);
    TextFormatter::Text     lines(buffer.data(), reader.read(buffer.data(), (uint32_t)buffer.size()));
    TextFormatter::Text     result;
    TextFormatter           formatter(FormatOptions());
    std::vector<SyntaxKind> kinds;

    if (!SyntaxKinds(&first, lines.size(), &kinds))
        return false;

    std::vector<TextFormatter::AlignStops> stops  = formatter.Stops(lines, kinds);
    int                                    column = -1;

    if (stops.size() != (size_t)(lastLine - firstLine + 1))
        return false;

    for (int k = 0; k < TextFormatter::ALIGN_COLUMNS; k++)
    {
        size_t stop = stops.back()[k];

        if (stop == TextFormatter::Text::npos)
            continue;

        // Align: the first column after the caret
        if (action == TVF_ALIGN && stop > caretColumn && column < 0)
            column = k;

        // moving one: the last column at or before the caret
        if (action != TVF_ALIGN && stop <= caretColumn)
            column = k;
    }

    // or else the line's first
    for (int k = 0; k < TextFormatter::ALIGN_COLUMNS && column < 0; k++)
    {
        if (stops.back()[k] != TextFormatter::Text::npos)
            column = k;
    }

    if (action == TVF_ALIGN)
    {
        formatter.Align(lines, kinds, &result);
    }
    else
    {
        int shift = action == TVF_ALIGNRIGHT ? 1 : -1;

        formatter.Align(lines, kinds, &result, column < 0 ? TextFormatter::ALIGN_NAME : column, shift);
    }

    if (result.empty())
        return false;

    if (result != lines)
    {
        ReplaceLines(from, to, result.data(), result.size());

        if (!m_pTextDoc->coord_from_pos(from, &first) || !SyntaxKinds(&first, result.size(), &kinds))
            column = -1;
    }

    // the caret on the column, where it is now
    if (column >= 0)
    {
        stops = formatter.Stops(result, kinds);

        if (!stops.empty() && stops.back()[column] != TextFormatter::Text::npos)
            caretColumn = stops.back()[column];
    }

    PlaceCaret(firstLine, 0, lastLine, caretColumn);
    return true;
}

//
//	The line before a line's start, or the one starting at a line's end, as
//	its text: none at the document's ends
//
TextFormatter::Text TextView::NearbyLine(TextPos at, bool before)
{
    TextCoord            line;
    std::vector<tchar_t> text;

    if (before ? at.byte_offset == 0 : at.byte_offset >= m_pTextDoc->byte_length())
        return TextFormatter::Text();

    if (!m_pTextDoc->coord_from_pos(TextPos(before ? at.byte_offset - 1 : at.byte_offset), &line) ||
        line.line_next.byte_offset - line.line_begin.byte_offset > LINE_LAYOUT_LIMIT)
        return TextFormatter::Text();

    text.resize((size_t)(line.line_next - line.line_begin) * 3 + 1);
    return TextFormatter::Text(text.data(), m_pTextDoc->getline(line, text.data(), (uint32_t)text.size()));
}

//
//	Text in place of whole lines, as one undo step, for Format and for cutting
//	and pasting lines (TextViewClipboard.cpp). The caret is placed afterwards.
//
TextChange TextView::ReplaceLines(TextPos from, TextPos to, const tchar_t *text, size_t length)
{
    TextChange change;

    m_pTextDoc->undo_group_begin();

    if (length == 0)
        m_pTextDoc->erase_text(from, to, &change);
    else if (to.byte_offset > from.byte_offset)
        m_pTextDoc->replace_text(from, to, text, (uint32_t)length, &change);
    else
        m_pTextDoc->insert_text(from, text, (uint32_t)length, &change);

    m_pTextDoc->undo_group_end();
    m_pTextDoc->undo_group_break();

    AdjustCoordsForChange(&change);
    ResetLineCache();
    return change;
}

// The selection from a line and column to another, after ReplaceLines
void TextView::PlaceCaret(size_w anchorLine, size_w anchorColumn, size_w caretLine, size_w caretColumn)
{
    TextCoord line;

    if (LineStart(anchorLine, &line))
        m_pTextDoc->coord_from_line_pos(&line, anchorColumn, &m_selAnchor);

    if (LineStart(caretLine, &line))
        m_pTextDoc->coord_from_line_pos(&line, caretColumn, &m_cursorPos);

    PlaceCaret();
}

// The selection as m_selAnchor and m_cursorPos have it, after ReplaceLines
void TextView::PlaceCaret()
{
    m_nSelectionType = SEL_NORMAL;

    RefreshWindow();
    UpdateViewState(true);
    NotifyParent(TVNOTIFY_CHANGED);
}

//
//	Tab over several lines indents them, and Shift+Tab outdents the lines the
//	selection is on, or the caret's, as other editors do: true if it did,
//	or false for Tab to be typed as before
//
bool TextView::TabFormats()
{
    TextCoord start, end;
    bool      shift = (m_pHost->Modifiers() & TextViewHost::TVMOD_SHIFT) != 0;

    if (shift)
    {
        Format(TVF_OUTDENT);
        return true;
    }

    if (GetSelection(&start, &end) && start.line_begin != end.line_begin)
    {
        Format(TVF_INDENT);
        return true;
    }

    return false;
}
