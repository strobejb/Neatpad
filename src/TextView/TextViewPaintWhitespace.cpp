// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		TextViewPaintWhitespace.cpp
//
//	PURPOSE:	Spaces and tabs shown, a dot for a space and an arrow for a
//				tab, drawn over a line once its text is: those out of place
//				(TXS_MISMATCHEDWHITESPACE), and those selected
//				(TXS_SELECTEDWHITESPACE)
//
//	NOTES:		www.catch22.net
//

#include <vector>

#include "TextViewInternal.h"

// Bytes of the document read to find how it's indented
#define INDENT_SAMPLE (64 * 1024)

namespace
{
// A colour a part of the way over another
uint32_t Blend(uint32_t colour, uint32_t under, int percent)
{
    uint32_t blended = 0;

    for (int shift = 0; shift < 24; shift += 8)
    {
        int top    = (colour >> shift) & 0xff;
        int bottom = (under >> shift) & 0xff;

        blended |= (uint32_t)((top * percent + bottom * (100 - percent)) / 100) << shift;
    }

    return blended;
}

bool IsWhite(tchar_t ch)
{
    return ch == ' ' || ch == '\t';
}
}

//
//	Whether the document indents with tabs: as most of its first lines do,
//	or, where they don't say, as typing Tab would
//
bool TextView::IndentsWithTabs()
{
    if (!m_fIndentFound)
    {
        size_w               length = min_of(m_pTextDoc->byte_length(), (size_w)INDENT_SAMPLE);
        std::vector<tchar_t> sample((size_t)length * (TCHAR_UTF8 ? 3 : 1) + 1);
        TextReader           reader = m_pTextDoc->text_from_range(TextPos(0), TextPos(length));
        uint32_t             units  = reader.read(sample.data(), (uint32_t)sample.size());

        m_indentation  = TextFormatter::DetectIndentation(TextFormatter::Text(sample.data(), units));
        m_fIndentFound = true;
    }

    if (m_indentation == TextFormatter::Indentation::None)
        return !CheckStyle(TXS_INSERTSPACES);

    return m_indentation == TextFormatter::Indentation::Tabs;
}

//
//	Which of a line's units are whitespace out of place: in a document
//	indented with spaces, every tab; in one indented with tabs, spaces before
//	a tab in the indent, or a tab's width of them after; and whitespace at the
//	line's end, but on the caret's line, where it's being typed
//
void TextView::MismatchedWhitespace(TextCoord *line, const tchar_t *text, int units, std::vector<bool> *mismatched)
{
    bool tabs     = IndentsWithTabs();
    bool caret    = line->line_begin == m_cursorPos.line_begin;
    int  indent   = 0;
    int  trailing = units;
    int  lastTab  = -1;

    mismatched->assign(units, false);

    while (indent < units && IsWhite(text[indent]))
    {
        if (text[indent] == '\t')
            lastTab = indent;

        indent++;
    }

    while (trailing > 0 && IsWhite(text[trailing - 1]))
        trailing--;

    for (int i = 0; i < units; i++)
    {
        if (!IsWhite(text[i]))
            continue;

        if (i >= trailing)
            (*mismatched)[i] = !caret;
        else if (!tabs)
            (*mismatched)[i] = text[i] == '\t';
        else if (i < indent && text[i] == ' ')
            (*mismatched)[i] = i < lastTab || indent - (lastTab + 1) >= m_nTabWidthChars;
    }
}

//
//	The marks for a line's spaces and tabs, where its layout put them. The
//	text is read again: the layout keeps only where each unit is. Its line
//	ending, shown as a space when it matches, isn't marked. Whitespace out of
//	place has a tint behind it too, as a dot alone is small; selected
//	whitespace is halfway between the selection's text and its background.
//
void TextView::PaintWhitespace(TextCanvas &canvas, TextCoord *coord, TextLayout *layout, int xpos, int ypos)
{
    bool     mismatches = CheckStyle(TXS_MISMATCHEDWHITESPACE);
    uint32_t selStart   = 0;
    uint32_t selEnd     = 0;

    if (CheckStyle(TXS_SELECTEDWHITESPACE))
        SelectionColumns(coord, layout->Length(), &selStart, &selEnd);

    if (!mismatches && selStart >= selEnd)
        return;

    uint32_t             selection = m_pHost->IsActive() ? GetColour(TXC_HIGHLIGHT) : GetColour(TXC_HIGHLIGHT2);
    uint32_t             selected  = Blend(m_rgbWhitespace, selection, 50);
    TextRect             client;
    uint32_t             length = (uint32_t)min_of((coord->line_next - coord->line_begin) * (TCHAR_UTF8 ? 3 : 1),
                                                   (size_w)LINE_LAYOUT_LIMIT);
    std::vector<tchar_t> text(length + 1);
    std::vector<bool>    mismatched;
    int                  height = m_nLineHeight - m_nHeightAbove - m_nHeightBelow;
    int                  middle = ypos + m_nHeightAbove + height / 2;
    int                  dot    = max_of(1, height / 8);
    int                  thick  = max_of(1, height / 16);
    int                  head   = max_of(2, height / 6);
    int                  units  = (int)m_pTextDoc->getline(*coord, text.data(), length);

    ClientRect(&client);
    units = min_of(units - CRLF_size(text.data(), units), layout->Length());

    if (mismatches)
        MismatchedWhitespace(coord, text.data(), units, &mismatched);
    else
        mismatched.assign(units, false);

    for (int i = 0; i < units; i++)
    {
        bool inside = (uint32_t)i >= selStart && (uint32_t)i < selEnd;

        if (!IsWhite(text[i]) || (!mismatched[i] && !inside))
            continue;

        int      left   = xpos + layout->OffsetToX(i, false);
        int      right  = xpos + layout->OffsetToX(i, true);
        uint32_t colour = mismatched[i] ? m_rgbMismatched : selected;

        // the rest is off the view's right
        if (left >= client.right)
            break;

        if (mismatched[i] && !inside)
            canvas.FillRect(left, ypos, right - left, m_nLineHeight, Blend(m_rgbMismatched, LineColour(coord), 20));

        if (text[i] == ' ')
        {
            canvas.FillRect(left + (right - left - dot) / 2, middle - dot / 2, dot, dot, colour);
            continue;
        }

        // a tab: an arrow a character and a half wide at its start, or as wide as it is
        int start = left + dot;
        int tip   = min_of(right, left + m_nFontWidth * 3 / 2) - dot - thick;

        if (tip - start < head)
            start = max_of(left, tip - head);

        canvas.FillRect(start, middle, tip - start + thick, thick, colour);

        for (int step = 1; step <= head && tip - step >= start; step++)
        {
            canvas.FillRect(tip - step, middle - step, thick, thick, colour);
            canvas.FillRect(tip - step, middle + step, thick, thick, colour);
        }
    }
}

//
//	The caret onto another line: whitespace at the end of the line it left is
//	out of place now, and at the end of this one it isn't, so both are drawn
//	again
//
void TextView::UpdateWhitespace()
{
    TextCoord line;

    if (m_whitespaceLine == m_cursorPos.line_begin)
        return;

    if (CheckStyle(TXS_MISMATCHEDWHITESPACE))
    {
        if (m_pTextDoc->coord_from_pos(m_whitespaceLine, &line))
            InvalidateLine(&line, false);

        InvalidateLine(&m_cursorPos, false);
    }

    m_whitespaceLine = m_cursorPos.line_begin;
}
