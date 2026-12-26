// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		BracketMatcher.h
//
//	PURPOSE:	Matching brackets: the bracket at the caret - ( ) [ ] { }, the
//				one after it first - and the one it pairs with. Brackets in
//				strings and comments, as a syntax definition colours them, don't
//				count. It knows the document and the lexer, not the view: the
//				view keeps the pair it shows (BracketPair), paints it, and asks
//				again as the caret moves.
//
#ifndef BRACKETMATCHER_INCLUDED
#define BRACKETMATCHER_INCLUDED

#include <functional>
#include <vector>

#include "../TextDocument/TextDocument.h"
#include "Syntax.h"
#include "TextLayout.h"

class SyntaxLexer;

// A bracket: its line's start, and the unit it is in the line
struct BracketPos
{
    bool     valid = false;
    TextPos  line;
    uint32_t column = 0;
};

//
//	A pair of brackets: the caret's, then the one it pairs with. Neither is
//	valid without the other.
//
struct BracketPair
{
    BracketPos at[2];

    // Whether a line's unit is one of them
    bool IsAt(TextPos line, uint32_t column) const;

    // A line's runs, the pair's units on it bold in colour, in white or black
    // text, whichever stands out more
    void Paint(TextPos line, int length, TextRun *runs, uint32_t colour) const;
};

class BracketMatcher
{
  public:
    // The syntax state a line starts in, as the view keeps them
    typedef std::function<int(const TextCoord &line)> LineState;

    // lexer can be 0, for plain text, where every bracket counts
    BracketMatcher(TextDocument *doc, SyntaxLexer *lexer, const LineState &state);

    // The bracket at the caret and its pair: none if either isn't there, or
    // the pair is more than BRACKET_LINE_LIMIT lines away
    BracketPair Find(const TextCoord &caret) const;

  private:
    void ReadLine(const TextCoord &line, int state, std::vector<tchar_t> *text, std::vector<SyntaxKind> *kinds,
                  int *next) const;

    TextDocument *m_doc;
    SyntaxLexer  *m_lexer;
    LineState     m_state;
};

#endif
