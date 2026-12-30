// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		TextViewSyntax.cpp
//
//	PURPOSE:	Syntax colouring: choosing a language's rules for a file, and
//				colouring each line as it's laid out, from the state the line
//				before it ended in.
//
#include "TextViewInternal.h"

namespace
{
// In a longer document every line starts afresh, rather than colouring the
// lines before it to find its state: a comment over many lines can be wrong,
// but an edit stays quick however large the file is. An edit forgets the
// states, and the lexer colours about 50 MB a second, so up to this size the
// lines down to the window take 20ms at most.
const size_w SYNTAX_STATE_LIMIT = 1024 * 1024;

// How many lines apart states are kept, colouring the lines before a line
const int SYNTAX_STATE_EVERY = 64;

char LowerAscii(char ch)
{
    return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch;
}

// Whether a name matches a pattern of * and ?, regardless of ASCII case
bool MatchesPattern(const char *pattern, const char *name)
{
    if (*pattern == 0)
        return *name == 0;

    if (*pattern == '*')
        return MatchesPattern(pattern + 1, name) || (*name && MatchesPattern(pattern, name + 1));

    if (*name == 0)
        return false;

    if (*pattern != '?' && LowerAscii(*pattern) != LowerAscii(*name))
        return false;

    return MatchesPattern(pattern + 1, name + 1);
}

// A path's file name, without its folder
const char *FileName(const char *path)
{
    const char *name = path;

    for (const char *ch = path; *ch; ch++)
    {
        if (*ch == '/' || *ch == '\\')
            name = ch + 1;
    }

    return name;
}
}

//
//	The first definition whose files match the file's name
//
int TextView::ChooseSyntax(const char *const *definitions, int count, const char *filename)
{
    const char *name = FileName(filename ? filename : "");

    for (int i = 0; i < count; i++)
    {
        SyntaxDefinition definition;

        if (!ParseSyntax(definitions[i], &definition, 0))
            continue;

        for (const std::string &pattern : definition.files)
        {
            if (MatchesPattern(pattern.c_str(), name))
            {
                UseSyntax(&definition);
                return i;
            }
        }
    }

    UseSyntax(0);
    return -1;
}

bool TextView::SetSyntax(const char *definition)
{
    SyntaxDefinition read;

    if (definition == 0)
    {
        UseSyntax(0);
        return true;
    }

    if (!ParseSyntax(definition, &read, 0))
        return false;

    UseSyntax(&read);
    return true;
}

void TextView::SetSyntaxStyle(SyntaxKind kind, uint32_t rgbColour, bool bold, bool italic)
{
    m_syntaxStyles[(int)kind] = {rgbColour, bold, italic};

    ResetLineCache();
    RefreshWindow();
}

void TextView::SetPalette(const TextPalette &palette)
{
    for (int i = 0; i < TXC_MAX_COLOURS; i++)
        m_rgbColourList[i] = palette.colours[i];

    for (int i = 0; i < SYNTAX_KINDS; i++)
        m_syntaxStyles[i] = palette.syntax[i];

    m_rgbBracket    = palette.bracket;
    m_rgbWhitespace = palette.whitespace;
    m_rgbMismatched = palette.mismatched;

    ResetLineCache();
    if (m_pSyntax)
        UpdateCaretCoord(&m_cursorPos, true, &m_nCaretPosX);

    RefreshWindow();
}

void TextView::UseSyntax(const SyntaxDefinition *definition)
{
    if (!definition && !m_pSyntax)
        return;

    m_pSyntax.reset(definition ? new SyntaxLexer(*definition) : 0);
    m_formatOptions = TextFormatter::Options(definition);

    ResetLineCache();
    UpdateCaretCoord(&m_cursorPos, true, &m_nCaretPosX);
    RefreshWindow();
}

//
//	Colour a line's text, over the base coat, by the kind of each unit: its
//	colour, and bold or italic
//
void TextView::SyntaxColour(TextCoord *line, tchar_t *szText, int nTextLen, TextRun *attr)
{
    std::vector<SyntaxKind> kinds(nTextLen);
    int                     state = SyntaxState(line);

    state = m_pSyntax->Line(state, szText, nTextLen, kinds.data());

    // the next line starts where this one ended
    m_syntaxStates[line->line_next.byte_offset] = state;

    for (int i = 0; i < nTextLen; i++)
    {
        const SyntaxStyle &style = m_syntaxStyles[(int)kinds[i]];

        if (kinds[i] == SyntaxKind::Plain)
            continue;

        attr[i].fg     = ResolveColour(style.colour);
        attr[i].bold   = style.bold;
        attr[i].italic = style.italic;
    }
}

//
//	The state a line starts in: from the nearest line before it whose state is
//	known (or the first line), colouring the lines between, a state kept every
//	so often on the way
//
int TextView::SyntaxState(const TextCoord *line)
{
    std::vector<tchar_t> text(LINE_LAYOUT_LIMIT);
    size_w               from  = 0;
    int                  state = SyntaxLexer::FIRST;
    int                  count = 0;

    // the file's first line, where rules 'at file-start' match
    if (line->line_begin.byte_offset == m_pTextDoc->line_at(TextPos(0)).line().line_begin.byte_offset)
        return SyntaxLexer::FIRST;

    if (m_pSyntax->Stateless() || m_pTextDoc->byte_length() > SYNTAX_STATE_LIMIT)
        return SyntaxLexer::START;

    auto known = m_syntaxStates.upper_bound(line->line_begin.byte_offset);

    if (known != m_syntaxStates.begin())
    {
        --known;
        from  = known->first;
        state = known->second;
    }

    LineIterator lines = m_pTextDoc->line_at(TextPos(from));

    while (lines.line().line_begin.byte_offset < line->line_begin.byte_offset)
    {
        uint32_t length = lines.text(text.data(), (uint32_t)text.size());

        state = m_pSyntax->Line(state, text.data(), (int)length, 0);

        if (!lines.next())
            break;

        if (++count % SYNTAX_STATE_EVERY == 0)
            m_syntaxStates[lines.line().line_begin.byte_offset] = state;
    }

    return state;
}

//
//	The kind of each unit of the lines from a line on, as they're coloured,
//	for length units, line breaks included: false without a language, or for
//	a line too long to colour whole
//
bool TextView::SyntaxKinds(const TextCoord *line, size_t length, std::vector<SyntaxKind> *kinds)
{
    std::vector<tchar_t> text(LINE_LAYOUT_LIMIT);
    int                  state;

    if (!m_pSyntax)
        return false;

    state = SyntaxState(line);
    kinds->clear();

    LineIterator lines = m_pTextDoc->line_at(line->line_begin);

    while (kinds->size() < length)
    {
        uint32_t units = lines.text(text.data(), (uint32_t)text.size());
        size_t   at    = kinds->size();

        kinds->resize(at + units);
        state = m_pSyntax->Line(state, text.data(), (int)units, kinds->data() + at);

        if (!lines.next())
            break;
    }

    return kinds->size() == length;
}

//
//	The palette's key for what's painted at x, y, as the line's colours are
//	worked out to paint it: the selection over a match, over changed text,
//	over syntax colouring, over the text and its line's background
//
const char *TextView::PaletteKeyAt(int x, int y)
{
    TextCoord line;
    int       margin = LeftMarginWidth();

    if (y < 0 || !ViewportLineFromRow((uint32_t)(y / m_nLineHeight), &line))
        return "background";

    if (x < margin)
        return CheckStyle(TXS_LINENUMBERS) && x < m_nLinenoWidth ? "line-number-text" : "margin";

    TextLayout *layout = GetLayout(&line);
    bool        current = line.line_begin == m_cursorPos.line_begin && CheckStyle(TXS_HIGHLIGHTCURLINE);
    int         at      = 0;
    bool        trailing;

    x += m_nHScrollPos * m_nFontWidth - margin;

    if (layout == 0 || x >= layout->Width())
        return current ? "current-line" : "background";

    layout->XToOffset(x, &at, &trailing);

    // the line's text and colours, as GetLineCache lays it out
    uint32_t             length = (uint32_t)min_of((line.line_next - line.line_begin) * (TCHAR_UTF8 ? 3 : 1),
                                                   (size_w)LINE_LAYOUT_LIMIT);
    std::vector<tchar_t> text(length + 1);
    std::vector<TextRun> runs(length + 1);
    uint32_t             column = 0;
    uint32_t             start;
    uint32_t             end;
    int                  units = m_pTextDoc->getline(line, text.data(), length);
    int                  ending = units - CRLF_size(text.data(), units);

    units = ApplyTextAttributes(&line, column, text.data(), units, runs.data());

    // past the text, or on the line ending (shown as a space): the line's own colour
    if (at < 0 || at >= units || (at >= ending && !CheckStyle(TXS_SHOWLINEENDINGS)))
        return current ? "current-line" : "background";

    SelectionColumns(&line, (uint32_t)units, &start, &end);

    if ((uint32_t)at >= start && (uint32_t)at < end)
        return "selection";

    if (m_brackets.IsAt(line.line_begin, (uint32_t)at))
        return "bracket";

    if (runs[at].bg == GetColour(TXC_SEARCHMATCH) && runs[at].fg == GetColour(TXC_SEARCHMATCHTEXT))
        return "match";

    if (CheckStyle(TXS_HIGHLIGHTCHANGES) && runs[at].fg == GetColour(TXC_CHANGEDTEXT))
        return "changed-text";

    if (CheckStyle(TXS_MISMATCHEDWHITESPACE) && at < ending)
    {
        std::vector<bool> mismatched;

        MismatchedWhitespace(&line, text.data(), ending, &mismatched);

        if (mismatched[at])
            return "whitespace-mismatch";
    }

    if (m_pSyntax)
    {
        std::vector<SyntaxKind> kinds(units);

        m_pSyntax->Line(SyntaxState(&line), text.data(), units, kinds.data());

        if (kinds[at] != SyntaxKind::Plain)
            return SyntaxKindName(kinds[at]);
    }

    if (!current && runs[at].bg == GetColour(TXC_LONGLINE) && CheckStyle(TXS_LONGLINES))
        return "long-line-text";

    return "text";
}
