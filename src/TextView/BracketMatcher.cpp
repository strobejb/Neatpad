// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		BracketMatcher.cpp
//
//	PURPOSE:	Finding the bracket that pairs with the one at the caret, and
//				painting the pair (BracketMatcher.h), and the view's side of
//				it at the end: with TXS_MATCHBRACKETS the pair is found as the
//				caret moves, and the lines it's on laid out again, which paints
//				it; JumpToBracket (Ctrl+B) goes to the other one, shown or not
//
//	NOTES:		www.catch22.net
//

#include <algorithm>
#include <math.h>

#include "BracketMatcher.h"
#include "SyntaxLexer.h"
#include "TextViewInternal.h"

// How far to look for the other bracket, so a caret move never takes long
#define BRACKET_LINE_LIMIT 2000

// The most of a line looked at, as a line's layout is cut off too
#define BRACKET_UNIT_LIMIT 10000

// White and black, as 0x00BBGGRR
#define WHITE 0x00ffffffu
#define BLACK 0x00000000u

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

bool BracketPair::IsAt(TextPos line, uint32_t column) const
{
    for (const BracketPos &pos : at)
    {
        if (pos.valid && pos.line == line && pos.column == column)
            return true;
    }

    return false;
}

void BracketPair::Paint(TextPos line, int length, TextRun *runs, uint32_t colour) const
{
    for (const BracketPos &pos : at)
    {
        if (!pos.valid || pos.line != line || pos.column >= (uint32_t)length)
            continue;

        TextRun &run = runs[pos.column];

        run.bg   = colour;
        run.bold = 1;
        run.fg   = Contrast(WHITE, colour) >= Contrast(BLACK, colour) ? WHITE : BLACK;
    }
}

BracketMatcher::BracketMatcher(TextDocument *doc, SyntaxLexer *lexer, const LineState &state)
    : m_doc(doc), m_lexer(lexer), m_state(state)
{
}

//
//	A line's text, without its line break, and the kind of each unit (all
//	plain without a lexer), from the state it starts in; next is the state
//	it ends in
//
void BracketMatcher::ReadLine(const TextCoord &line, int state, std::vector<tchar_t> *text,
                              std::vector<SyntaxKind> *kinds, int *next) const
{
    size_w   bytes = line.line_next - line.line_begin;
    uint32_t size  = (uint32_t)std::min<size_w>(bytes * (TCHAR_UTF8 ? 3 : 1) + 1, BRACKET_UNIT_LIMIT);
    int      units;

    text->resize(size);
    units = (int)m_doc->getline(line, text->data(), size);

    while (units > 0 && ((*text)[units - 1] == '\n' || (*text)[units - 1] == '\r'))
        units--;

    text->resize(units);
    kinds->assign(units, SyntaxKind::Plain);

    if (m_lexer)
        *next = m_lexer->Line(state, text->data(), units, kinds->data());
}

BracketPair BracketMatcher::Find(const TextCoord &caret) const
{
    BracketPair             found;
    std::vector<tchar_t>    text;
    std::vector<SyntaxKind> kinds;
    TextCoord               line;
    int                     state = 0;
    int                     at    = -1;

    if (!m_doc->coord_from_pos(caret, &line))
        return found;

    ReadLine(line, m_lexer ? m_state(line) : 0, &text, &kinds, &state);

    // the bracket after the caret, or else the one before it
    for (int i : {(int)caret.column, (int)caret.column - 1})
    {
        if (at < 0 && i >= 0 && i < (int)text.size() && PairOf(text[i]) && !IsQuoted(kinds[i]))
            at = i;
    }

    if (at < 0)
        return found;

    tchar_t      bracket = text[at];
    tchar_t      pair    = PairOf(bracket);
    int          step    = IsOpening(bracket) ? 1 : -1;
    int          depth   = 0;
    int          i       = at;
    LineIterator lines   = m_doc->line_at(line.line_begin);

    // along the line, then the lines after it or before it
    for (int count = 1;; count++)
    {
        for (i += step; i >= 0 && i < (int)text.size(); i += step)
        {
            if (IsQuoted(kinds[i]))
                continue;

            if (text[i] == bracket)
            {
                depth++;
            }
            else if (text[i] == pair && depth-- == 0)
            {
                found.at[0] = {true, line.line_begin, (uint32_t)at};
                found.at[1] = {true, lines.line().line_begin, (uint32_t)i};
                return found;
            }
        }

        if (count == BRACKET_LINE_LIMIT || !(step > 0 ? lines.next() : lines.prev()))
            return found;

        // going forwards each line starts in the state the last one ended in
        ReadLine(lines.line(), step > 0 ? state : (m_lexer ? m_state(lines.line()) : 0), &text, &kinds, &state);
        i = step > 0 ? -1 : (int)text.size();
    }
}

//
//	The view's side
//

// A matcher for this view's document and language
BracketMatcher TextView::Brackets()
{
    return BracketMatcher(m_pTextDoc, m_pSyntax.get(), [this](const TextCoord &line) {
        return SyntaxState(&line);
    });
}

//
//	The caret moved, or the text changed: find the pair again, if it's shown,
//	and lay out again the lines the old pair and the new one are on
//
void TextView::UpdateBrackets()
{
    BracketPair found;

    if (CheckStyle(TXS_MATCHBRACKETS))
        found = Brackets().Find(m_cursorPos);

    for (const BracketPair *pair : {&m_brackets, &found})
    {
        for (const BracketPos &pos : pair->at)
        {
            TextCoord line;

            if (pos.valid && m_pTextDoc->coord_from_pos(pos.line, &line))
                InvalidateLine(&line, true);
        }
    }

    m_brackets = found;
}

//
//	The caret to the other bracket: before an opening one, after a closing
//	one, so jumping again comes back
//
bool TextView::JumpToBracket()
{
    BracketPair       pair = Brackets().Find(m_cursorPos);
    const BracketPos &from = pair.at[0];
    const BracketPos &to   = pair.at[1];
    TextCoord         line;
    TextCoord         coord;
    bool              closing = to.line > from.line || (to.line == from.line && to.column > from.column);

    if (!to.valid || !m_pTextDoc->coord_from_pos(to.line, &line) ||
        !m_pTextDoc->coord_from_line_pos(&line, to.column + (closing ? 1 : 0), &coord))
        return false;

    m_cursorPos      = coord;
    m_selAnchor      = coord;
    m_nSelectionType = SEL_NORMAL;

    UpdateViewState(true);
    RefreshWindow();
    return true;
}
