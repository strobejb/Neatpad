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
}

TextFormatter::TextFormatter(const TextFormatOptions &options)
    : m_indent(options.insertSpaces ? Text(max_of(options.tabWidth, 1), ' ') : Units("\t")),
      m_lineBreak(Units(options.lineBreak)),
      m_tabWidth(max_of(options.tabWidth, 1)), m_line(Units(options.commentLine)),
      m_start(Units(options.commentStart)), m_end(Units(options.commentEnd))
{
}

TextFormatOptions TextFormatter::Options(const SyntaxDefinition *definition)
{
    TextFormatOptions options;

    if (definition)
    {
        options.commentLine  = definition->commentLine;
        options.commentStart = definition->commentStart;
        options.commentEnd   = definition->commentEnd;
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

// A line with what's in quotes, "..." or '...', blanked out, so a '=' or a
// comment's marker in them isn't found; it's as long as the line
Text Unquoted(const Text &text)
{
    Text    plain = text;
    tchar_t quote = 0;

    for (size_t i = 0; i < plain.size(); i++)
    {
        if (quote == 0)
        {
            if (plain[i] == '"' || plain[i] == '\'')
                quote = plain[i];
        }
        else if (plain[i] == '\\' && i + 1 < plain.size())
        {
            plain[i]     = '_';
            plain[i + 1] = '_';
            i++;
        }
        else if (plain[i] == quote)
        {
            quote = 0;
        }
        else
        {
            plain[i] = '_';
        }
    }

    return plain;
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

// The first '=' before end that sets something: not in brackets, as a default
// argument is, nor part of ==, !=, <=, >=, +=, => and the like
size_t FindEquals(const Text &plain, size_t end)
{
    static const Text before = Units("=!<>+-*/%&|^:~");

    for (size_t i = 0; i < end; i++)
    {
        if (plain[i] != '=' || Brackets(plain, i, 0) > 0)
            continue;

        if (i > 0 && before.find(plain[i - 1]) != Text::npos)
            continue;

        if (i + 1 < end && (plain[i + 1] == '=' || plain[i + 1] == '>'))
            continue;

        return i;
    }

    return Text::npos;
}

// A line taken apart to be lined up, by its columns (TextFormatter::ALIGN_*)
struct Parts
{
    Text   head;        // what comes before the name, or before the '=' if there's no name
    Text   part[3];     // the name, with its punctuation; the '=' and what follows it; the comment
    size_t hang;        // how much of the name is punctuation in front of its letters
    size_t at[3];       // the columns the name's letters, the '=' and the comment start at now
    size_t offset[3];   // and where they are in the line: npos where there isn't one
    bool   aligns;      // false for a blank line, one of only a comment, or one inside brackets
};

// A line taken apart; open is how many brackets the lines before left open,
// and what this one leaves. A line inside them goes on from the one before, so
// it stays as it is.
Parts TakeApart(const Text &text, const Text &marker, size_t tabWidth, int *open)
{
    Parts  parts   = {};
    Text   plain   = Unquoted(text);
    size_t indent  = IndentLength(text);
    size_t comment = marker.empty() ? Text::npos : plain.find(marker);

    if (comment == Text::npos)
        comment = text.size();

    size_t code   = TrimmedEnd(text, comment);
    size_t equals = FindEquals(plain, code);
    size_t end    = equals == Text::npos ? code : TrimmedEnd(text, equals);

    parts.aligns = code > indent && *open == 0;
    *open        = Brackets(plain, code, *open);

    for (size_t &offset : parts.offset)
        offset = Text::npos;

    if (!parts.aligns)
        return parts;

    if (comment < text.size())
    {
        parts.part[TextFormatter::ALIGN_COMMENT]   = text.substr(comment, TrimmedEnd(text) - comment);
        parts.at[TextFormatter::ALIGN_COMMENT]     = Columns(text.substr(0, comment), tabWidth);
        parts.offset[TextFormatter::ALIGN_COMMENT] = comment;
    }

    if (equals != Text::npos)
    {
        size_t value = equals + 1 + IndentLength(text.substr(equals + 1, code - equals - 1));

        parts.part[TextFormatter::ALIGN_EQUALS] = Units("=");

        if (value < code)
            parts.part[TextFormatter::ALIGN_EQUALS] += Units(" ") + text.substr(value, code - value);

        parts.at[TextFormatter::ALIGN_EQUALS]     = Columns(text.substr(0, equals), tabWidth);
        parts.offset[TextFormatter::ALIGN_EQUALS] = equals;
    }

    // the last word before the '=', or before a '(' ahead of it, after another
    // word: the name, if it has a letter. A function's parameters follow it.
    size_t paren = plain.find('(');
    size_t named = paren < end ? TrimmedEnd(text, paren) : end;
    size_t word  = named;

    while (word > indent && text[word - 1] != ' ' && text[word - 1] != '\t')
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
    parts.part[TextFormatter::ALIGN_NAME]   = text.substr(word, end - word);
    parts.hang                              = letters - word;
    parts.at[TextFormatter::ALIGN_NAME]     = Columns(text.substr(0, letters), tabWidth);
    parts.offset[TextFormatter::ALIGN_NAME] = letters;
    return parts;
}

// The lines taken apart
std::vector<Parts> TakeApart(const std::vector<Line> &lines, const Text &marker, size_t tabWidth)
{
    std::vector<Parts> parts;
    int                open = 0;

    for (const Line &line : lines)
        parts.push_back(TakeApart(line.text, marker, tabWidth, &open));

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
bool TextFormatter::Align(const Text &text, Text *result, int column, int shift) const
{
    std::vector<Line>  lines  = Split(text);
    std::vector<Parts> parts  = TakeApart(lines, m_line.empty() ? m_start : m_line, m_tabWidth);
    std::vector<Text>  built(lines.size());
    size_t             tab    = (size_t)m_tabWidth;
    int64_t            moved  = 0;
    bool               any    = false;

    for (size_t i = 0; i < parts.size(); i++)
    {
        built[i] = parts[i].head;
        any      = any || parts[i].aligns;
    }

    if (!any)
        return false;

    for (int k = 0; k < ALIGN_COLUMNS; k++)
    {
        size_t needed   = 0;
        size_t furthest = 0;
        bool   has      = false;

        // one space after the widest of what comes before, or where a line has it
        for (size_t i = 0; i < parts.size(); i++)
        {
            if (parts[i].part[k].empty())
                continue;

            has      = true;
            needed   = max_of(needed, Columns(built[i], tab) + 1 + (k == ALIGN_NAME ? parts[i].hang : 0));
            furthest = max_of(furthest, parts[i].at[k]);
        }

        if (!has)
            continue;

        size_t at     = max_of(needed, (size_t)max_of((int64_t)furthest + moved, (int64_t)0));
        size_t target = at;

        // a tab stop further, or back, but no closer than fits
        if (k == column && shift > 0)
            target = (at / tab + 1) * tab;
        else if (k == column && shift < 0 && at > 0)
            target = max_of(needed, (at - 1) / tab * tab);

        moved += (int64_t)target - (int64_t)at;

        for (size_t i = 0; i < parts.size(); i++)
        {
            size_t hang = k == ALIGN_NAME ? parts[i].hang : 0;

            if (!parts[i].part[k].empty())
                built[i] += Text(target - hang - Columns(built[i], tab), ' ') + parts[i].part[k];
        }
    }

    result->clear();

    for (size_t i = 0; i < lines.size(); i++)
        *result += (parts[i].aligns ? built[i] : lines[i].text) + lines[i].lineBreak;

    return true;
}

std::vector<TextFormatter::AlignStops> TextFormatter::Stops(const Text &text) const
{
    std::vector<AlignStops> stops;

    for (const Parts &parts : TakeApart(Split(text), m_line.empty() ? m_start : m_line, m_tabWidth))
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
//	Align, and moving one of its columns a tab stop (TVF_ALIGN, TVF_ALIGNLEFT
//	and TVF_ALIGNRIGHT), on the lines the selection is on, or else the lines
//	round the caret's, up to a blank line. The caret shows the column, on its
//	own line or the selection's last: Align takes it on to the next column in
//	that line, round to the first, and the others move the column it's on (or
//	the first), taking it along.
//
static bool IsBlankLine(const TextFormatter::Text &text)
{
    return text.find_first_not_of(TextFormatter::Text(TSTR(" \t\r\n"))) == TextFormatter::Text::npos;
}

bool TextView::AlignLines(uint32_t action)
{
    TextCoord start, end, first, last;
    bool      selected = GetSelection(&start, &end);
    size_w    firstLine, lastLine, caretLine, row, caretColumn;

    if (m_nEditMode == MODE_READONLY || !LineFromPos(m_cursorPos, &caretLine))
        return false;

    if (!selected)
        start = end = m_cursorPos;

    // whole lines: a selection ending at a line's start leaves that line out
    if (selected && end.column == 0 && end.line_begin > start.line_begin)
        m_pTextDoc->coord_from_pos(TextPos(end.line_begin.byte_offset - 1), &end);

    if (!m_pTextDoc->coord_from_pos(start.line_begin, &first) || !m_pTextDoc->coord_from_pos(end.line_begin, &last))
        return false;

    // the lines round the caret's, up to a blank line
    while (!selected && !IsBlankLine(NearbyLine(first.line_begin, true)) &&
           last.line_next.byte_offset - first.line_begin.byte_offset < FORMAT_BYTE_LIMIT)
    {
        m_pTextDoc->coord_from_pos(TextPos(first.line_begin.byte_offset - 1), &first);
    }

    while (!selected && !IsBlankLine(NearbyLine(last.line_next, false)) &&
           last.line_next.byte_offset - first.line_begin.byte_offset < FORMAT_BYTE_LIMIT)
    {
        m_pTextDoc->coord_from_pos(last.line_next, &last);
    }

    TextPos from = first.line_begin;
    TextPos to   = last.line_next;

    if (!LineFromPos(first, &firstLine) || !LineFromPos(last, &lastLine) ||
        to.byte_offset - from.byte_offset > FORMAT_BYTE_LIMIT)
        return false;

    // the line that shows the column, and where the caret is in it
    row         = selected ? lastLine : caretLine;
    caretColumn = caretLine == row ? m_cursorPos.column : 0;

    std::vector<tchar_t> buffer((size_t)(to.byte_offset - from.byte_offset) * 3 + 1);
    TextReader           reader = m_pTextDoc->text_from_range(from, to);
    TextFormatter::Text  lines(buffer.data(), reader.read(buffer.data(), (uint32_t)buffer.size()));
    TextFormatter::Text  result;
    TextFormatter        formatter(FormatOptions());

    if (IsBlankLine(lines))
        return false;

    TextFormatter::AlignStops stops  = formatter.Stops(lines)[(size_t)(row - firstLine)];
    int                       column = -1;

    for (int k = 0; k < TextFormatter::ALIGN_COLUMNS; k++)
    {
        if (stops[k] == TextFormatter::Text::npos)
            continue;

        // Align: the first column after the caret; the others: the last at or before it
        if (action == TVF_ALIGN ? stops[k] > caretColumn && column < 0 : stops[k] <= caretColumn)
            column = k;
    }

    // or else the line's first
    for (int k = 0; k < TextFormatter::ALIGN_COLUMNS && column < 0; k++)
    {
        if (stops[k] != TextFormatter::Text::npos)
            column = k;
    }

    if (action == TVF_ALIGN)
        formatter.Align(lines, &result);
    else
    {
        int shift = action == TVF_ALIGNRIGHT ? 1 : -1;

        formatter.Align(lines, &result, column < 0 ? TextFormatter::ALIGN_NAME : column, shift);
    }

    if (result.empty())
        return false;

    if (result != lines)
        ReplaceLines(from, to, result.data(), result.size());

    // the caret on the column, where it is now; the selection's lines kept
    if (column >= 0)
        caretColumn = formatter.Stops(result)[(size_t)(row - firstLine)][column];

    PlaceCaret(selected ? firstLine : row, selected ? 0 : caretColumn, row, caretColumn);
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
