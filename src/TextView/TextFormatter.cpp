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
    : m_indent(options.insertSpaces ? Text(std::max(options.tabWidth, 1), ' ') : Units("\t")),
      m_lineBreak(Units(options.lineBreak)),
      m_tabWidth(std::max(options.tabWidth, 1)), m_line(Units(options.commentLine)),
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

TextFormatter::Indentation TextFormatter::DetectIndentation(const Text &text)
{
    int tabs   = 0;
    int spaces = 0;

    for (const Line &line : Split(text))
    {
        if (IsBlank(line.text))
            continue;

        if (line.text[0] == '\t')
            tabs++;
        else if (StartsWith(line.text, 0, Units("  ")))
            spaces++;
    }

    if (tabs == spaces)
        return Indentation::None;

    return tabs > spaces ? Indentation::Tabs : Indentation::Spaces;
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
        indent = std::min(indent, at);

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
//	The view's side: the lines the selection is on (or the caret's) are read,
//	reshaped by a TVF_* action, and put back as one undo step, the new lines
//	selected, or the caret kept where it was in its line. Moving takes in the
//	line above or below as well, which the lines swap with.
//

// The most text an action reshapes at once
#define FORMAT_BYTE_LIMIT (16 << 20)

bool TextView::Format(uint32_t action)
{
    TextCoord           start, end, first, last;
    TextFormatOptions   options  = m_formatOptions;
    TextFormatter::Text result;
    bool                selected = GetSelection(&start, &end);
    bool                byLine   = action == TVF_MOVEUP || action == TVF_MOVEDOWN || action == TVF_DUPLICATE;
    size_w              caretLine, anchorLine, firstLine, lastLine;
    size_w              caretColumn  = m_cursorPos.column;
    size_w              anchorColumn = m_selAnchor.column;

    if (m_nEditMode == MODE_READONLY || !LineFromPos(m_cursorPos, &caretLine) || !LineFromPos(m_selAnchor, &anchorLine))
        return false;

    options.tabWidth     = m_nTabWidthChars;
    options.insertSpaces = CheckStyle(TXS_INSERTSPACES);
    options.lineBreak    = m_nCRLFMode == TXL_LF ? "\n" : m_nCRLFMode == TXL_CR ? "\r" : "\r\n";

    TextFormatter formatter(options);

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
