// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		TextFormatter.h
//
//	PURPOSE:	Edits that reshape whole lines: commenting them out,
//				indenting and outdenting them, moving and duplicating them, and
//				lining them up with each other.
//				Each takes the lines' text, line breaks and all, and gives the
//				text to put in their place: it knows nothing of the document or
//				the view, which reads the lines, replaces them as one undo step
//				and puts the selection back (TextView::Format, at the end of TextFormatter.cpp).
//
#ifndef TEXTFORMATTER_INCLUDED
#define TEXTFORMATTER_INCLUDED

#include <array>
#include <string>
#include <vector>

#include "../TextDocument/TextDocument.h"
#include "Syntax.h"

// What the edits need to know of the language and the settings
struct TextFormatOptions
{
    std::string commentLine;  // a line comment's marker, as "//" (ASCII)
    std::string commentStart; // or a block comment's, as "/*" and "*/"
    std::string commentEnd;
    int         tabWidth     = 4;     // an indent's width, in spaces
    bool        insertSpaces = false; // an indent is spaces, not a tab
    std::string lineBreak    = "\n";   // the document's, for Duplicate
};

class TextFormatter
{
  public:
    typedef std::basic_string<tchar_t> Text;

    explicit TextFormatter(const TextFormatOptions &options);

    // The options a language gives: none for plain text (0)
    static TextFormatOptions Options(const SyntaxDefinition *definition);

    //
    //	Comments the lines out, each at the least indent of them, or takes the
    //	comments off if every line but blank ones has one. Blank lines are left
    //	as they are. A comment on the line above (or else below) lines them up
    //	with it, where its indent starts every line. False, with result
    //	unchanged, where there's nothing to do: all the lines blank, or no
    //	comment for the language.
    //
    bool ToggleComment(const Text &lines, Text *result, const Text &above = Text(),
                       const Text &below = Text()) const;

    // An indent - a tab, or tabWidth spaces - at the start of each line but
    // blank ones; false if they're all blank
    bool Indent(const Text &lines, Text *result) const;

    // An indent off the start of each line: a tab, or up to tabWidth spaces;
    // false if no line has one
    bool Outdent(const Text &lines, Text *result) const;

    // The lines' text in another order, their line breaks where they were: the
    // first line below the others, or the last above them. False for one line.
    bool MoveUp(const Text &lines, Text *result) const;
    bool MoveDown(const Text &lines, Text *result) const;

    // The lines and a copy after them
    bool Duplicate(const Text &lines, Text *result) const;

    //
    //	The lines lined up with each other, by up to three columns in them:
    //	- the name: the last word before the '=', or before the comment or the
    //	  line's end, or before a '(' ahead of those, after a word or more, its
    //	  punctuation such as '*' hanging in front of it;
    //	- the first '=' outside brackets;
    //	- a comment at the end of the line.
    //	Each goes one space after the widest before it, or further where a line
    //	has it further already. Lines line up only by what they have. Blank
    //	lines, lines of only a comment and lines inside brackets a line before
    //	left open stay as they are, and a '=' or a comment's marker in quotes
    //	isn't one. A column given moves a tab stop further (shift 1) or back
    //	(-1), no closer than fits, taking the columns after it along. False if
    //	there's no line to line up.
    //
    enum
    {
        ALIGN_NAME,
        ALIGN_EQUALS,
        ALIGN_COMMENT,
        ALIGN_COLUMNS
    };

    bool Align(const Text &lines, Text *result, int column = -1, int shift = 0) const;

    // Where each line's columns start, as offsets in it, as Align sees them:
    // npos for one a line hasn't, or all of them for a line it leaves as it is
    typedef std::array<size_t, ALIGN_COLUMNS> AlignStops;

    std::vector<AlignStops> Stops(const Text &lines) const;

  private:
    Text m_indent;
    Text m_lineBreak;
    int  m_tabWidth;
    Text m_line;
    Text m_start;
    Text m_end;
};

#endif
