// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		TextViewBrackets.cpp
//
//	PURPOSE:	Matching brackets (TXS_MATCHBRACKETS): as the caret moves, the
//				bracket beside it - ( ) [ ] { }, the one after it first - and
//				the one that pairs with it are found, and painted in the
//				palette's bracket colour, in bold. Brackets in strings and
//				comments, as the syntax colouring has them, don't count.
//				JumpToBracket (Ctrl+B) puts the caret at the other one, shown
//				or not.
//
//				Painting is ApplyTextAttributes' as before: HighlightBrackets
//				colours two characters' runs, and only the lines the pair is on
//				are laid out again as it changes.
//
//	NOTES:		www.catch22.net
//

#include <math.h>
#include <vector>
#include "TextViewInternal.h"

// How far to look for the other bracket, so a caret move never takes long
#define BRACKET_LINE_LIMIT 2000

#define WHITE TV_RGB(255, 255, 255)
#define BLACK TV_RGB(0, 0, 0)

namespace
{
// The bracket a unit is, and the one it pairs with: 0 if it isn't one
tchar_t PairOf(tchar_t unit)
{
    switch (unit)
    {
    case '(':
        return ')';
    case ')':
        return '(';
    case '[':
        return ']';
    case ']':
        return '[';
    case '{':
        return '}';
    case '}':
        return '{';
    default:
        return 0;
    }
}

bool IsOpening(tchar_t unit)
{
    return unit == '(' || unit == '[' || unit == '{';
}

// Text that brackets in don't count: strings and comments
bool IsQuoted(SyntaxKind kind)
{
    return kind == SyntaxKind::Comment || kind == SyntaxKind::String || kind == SyntaxKind::Escape;
}

// WCAG 2's contrast between two colours (0x00BBGGRR): 1 to 21
double Contrast(uint32_t a, uint32_t b)
{
    double y[2];

    for (int i = 0; i < 2; i++)
    {
        uint32_t colour = i == 0 ? a : b;
        double   rgb[3] = {(colour & 0xff) / 255.0, ((colour >> 8) & 0xff) / 255.0, ((colour >> 16) & 0xff) / 255.0};

        for (double &c : rgb)
            c = c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);

        y[i] = 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2];
    }

    return (fmax(y[0], y[1]) + 0.05) / (fmin(y[0], y[1]) + 0.05);
}
}

//
//	A line's text, without its line break, and the kind of each unit (all
//	plain without syntax colouring), from the state it starts in
//
void TextView::BracketLine(const TextCoord &line, int state, std::vector<tchar_t> *text,
                           std::vector<SyntaxKind> *kinds, int *next)
{
    uint32_t size  = (uint32_t)min_of((line.line_next - line.line_begin) * (TCHAR_UTF8 ? 3 : 1) + 1,
                                      (size_w)LINE_LAYOUT_LIMIT);
    int      units;

    text->resize(size);
    units = (int)m_pTextDoc->getline(line, text->data(), size);

    while (units > 0 && ((*text)[units - 1] == '\n' || (*text)[units - 1] == '\r'))
        units--;

    text->resize(units);
    kinds->assign(units, SyntaxKind::Plain);

    if (m_pSyntax)
        *next = m_pSyntax->Line(state, text->data(), units, kinds->data());
}

//
//	The bracket at the caret, the one after it first, and the one it pairs
//	with: none if either isn't there
//
void TextView::FindBrackets(BracketPos found[2])
{
    std::vector<tchar_t>    text;
    std::vector<SyntaxKind> kinds;
    TextCoord               line;
    int                     state = 0;
    int                     at    = -1;

    found[0] = {};
    found[1] = {};

    if (m_pTextDoc->coord_from_pos(m_cursorPos, &line))
    {
        BracketLine(line, m_pSyntax ? SyntaxState(&line) : 0, &text, &kinds, &state);

        // the bracket after the caret, or else the one before it
        for (int i : {(int)m_cursorPos.column, (int)m_cursorPos.column - 1})
        {
            if (at < 0 && i >= 0 && i < (int)text.size() && PairOf(text[i]) && !IsQuoted(kinds[i]))
                at = i;
        }
    }

    if (at >= 0)
    {
        tchar_t      bracket = text[at];
        tchar_t      pair    = PairOf(bracket);
        bool         forward = IsOpening(bracket);
        int          depth   = 0;
        int          i       = at;
        LineIterator lines   = m_pTextDoc->line_at(line.line_begin);

        found[0] = {true, line.line_begin, (uint32_t)at};

        // along the line, then the lines after it or before it
        for (int count = 0; count < BRACKET_LINE_LIMIT && !found[1].valid;)
        {
            for (i += forward ? 1 : -1; i >= 0 && i < (int)text.size(); i += forward ? 1 : -1)
            {
                if (IsQuoted(kinds[i]))
                    continue;

                if (text[i] == bracket)
                    depth++;

                else if (text[i] == pair && depth-- == 0)
                {
                    found[1] = {true, lines.line().line_begin, (uint32_t)i};
                    break;
                }
            }

            if (found[1].valid || ++count == BRACKET_LINE_LIMIT || !(forward ? lines.next() : lines.prev()))
                break;

            // going forwards each line starts in the state the last one ended in
            BracketLine(lines.line(), forward ? state : (m_pSyntax ? SyntaxState(&lines.line()) : 0), &text, &kinds,
                        &state);
            i = forward ? -1 : (int)text.size();
        }

        // no pair: nothing shown
        if (!found[1].valid)
            found[0].valid = false;
    }
}

//
//	The caret moved, or the text changed: find the pair again, if it's shown,
//	and lay out again the lines the old pair and the new one are on
//
void TextView::UpdateBrackets()
{
    BracketPos found[2] = {};

    if (CheckStyle(TXS_MATCHBRACKETS))
        FindBrackets(found);

    // the lines to lay out again: the old pair's and the new one's
    for (const BracketPos *pos : {&m_brackets[0], &m_brackets[1], &found[0], &found[1]})
    {
        TextCoord coord;

        if (pos->valid && m_pTextDoc->coord_from_pos(pos->line, &coord))
            InvalidateLine(&coord, true);
    }

    m_brackets[0] = found[0];
    m_brackets[1] = found[1];
}

//
//	Painting: the pair's units on this line in the bracket colour, bold, and
//	bright: white or black, whichever stands out more on it
//
void TextView::HighlightBrackets(const TextCoord *line, int nTextLen, TextRun *attr)
{
    for (const BracketPos &pos : m_brackets)
    {
        if (!pos.valid || pos.line != line->line_begin || pos.column >= (uint32_t)nTextLen)
            continue;

        TextRun &run = attr[pos.column];

        run.bg   = m_rgbBracket;
        run.bold = 1;
        run.fg   = Contrast(WHITE, run.bg) >= Contrast(BLACK, run.bg) ? WHITE : BLACK;
    }
}

// Whether a line's unit is one of the pair, for PaletteKeyAt
bool TextView::IsBracketAt(const TextCoord *line, int column)
{
    for (const BracketPos &pos : m_brackets)
    {
        if (pos.valid && pos.line == line->line_begin && pos.column == (uint32_t)column)
            return true;
    }

    return false;
}

//
//	The caret to the other bracket: before an opening one, after a closing
//	one, so jumping again comes back. It's found whether or not the pair is
//	shown: the caret's bracket, then the other one.
//
bool TextView::JumpToBracket()
{
    BracketPos found[2];

    FindBrackets(found);

    const BracketPos &from    = found[0];
    const BracketPos &to      = found[1];
    TextCoord         line;
    TextCoord         coord;
    bool              closing = to.line > from.line || (to.line == from.line && to.column > from.column);

    if (!from.valid || !to.valid || !m_pTextDoc->coord_from_pos(to.line, &line) ||
        !m_pTextDoc->coord_from_line_pos(&line, to.column + (closing ? 1 : 0), &coord))
        return false;

    m_cursorPos      = coord;
    m_selAnchor      = coord;
    m_nSelectionType = SEL_NORMAL;

    UpdateViewState(true);
    RefreshWindow();
    return true;
}
