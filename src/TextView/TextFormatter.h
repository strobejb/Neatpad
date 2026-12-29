// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		TextFormatter.h
//
//	PURPOSE:	Edits that reshape whole lines: commenting them out,
//				indenting and outdenting them, moving and duplicating them,
//				lining them up with each other, and tidying their whitespace.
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

#include "../TextConfig/TextConfig.h"
#include "../TextDocument/TextDocument.h"
#include "Syntax.h"

// What the edits need to know of the language and the settings
struct TextFormatOptions
{
    std::string              commentLine;           // a line comment's marker, as "//" (ASCII)
    std::string              commentStart;          // or a block comment's, as "/*" and "*/"
    std::string              commentEnd;
    std::vector<std::string> align;                 // Align's separators (ASCII), as "=": none, no Align
    int                      tabWidth     = 4;      // an indent's width, in spaces
    bool                     insertSpaces = false;  // an indent is spaces, not a tab
    std::string              lineBreak    = "\n";   // the document's, for Duplicate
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

    // The whitespace as the file has it (TextConfig.h), as the view marks what
    // isn't: no tabs anywhere, as spaces to the same columns, or each indent
    // tabs and fewer than a tab's width of spaces after them; and none at the
    // lines' ends unless the file keeps it. Indents the file has no rule for
    // stay as they are.
    bool TidyWhitespace(const Text &lines, const TextConfig &config, Text *result) const;

    //
    //	The lines lined up with each other, by up to four columns in them:
    //	- the name: the last word before the separator, or before the comment
    //	  or the line's end, or before a '(' ahead of those, after a word or
    //	  more, its punctuation such as '*' hanging in front of it;
    //	- a function's parameters, from that '(': each stays after its name
    //	  until one is apart from it, or the column is moved further;
    //	- the separator: the first of the language's (TextFormatOptions::align)
    //	  outside brackets; one with a space after it, as ": ", keeps to the
    //	  word before it, and what follows it lines up instead;
    //	- a comment at the end of the line.
    //	kinds has the kind of each unit of the lines, from the syntax colouring,
    //	which says what's a comment or a string. Each column goes one space
    //	after the widest before it, or further where a line has it further
    //	already. Lines line up only by what they have. Blank lines, lines of
    //	only a comment and lines inside brackets a line before left open stay
    //	as they are. A column given moves a tab stop further (shift 1) or back
    //	(-1), no closer than fits (parameters back from there go back to their
    //	names), taking the columns after it along. False if
    //	there's no line to line up.
    //
    enum
    {
        ALIGN_NAME,
        ALIGN_PARAMS,
        ALIGN_EQUALS,
        ALIGN_COMMENT,
        ALIGN_COLUMNS
    };

    bool Align(const Text &lines, const std::vector<SyntaxKind> &kinds, Text *result, int column = -1,
               int shift = 0) const;

    // Where each line's columns start, as offsets in it, as Align sees them:
    // npos for one a line hasn't, or all of them for a line it leaves as it is
    typedef std::array<size_t, ALIGN_COLUMNS> AlignStops;

    std::vector<AlignStops> Stops(const Text &lines, const std::vector<SyntaxKind> &kinds) const;

  private:
    Text m_indent;
    Text m_lineBreak;
    int  m_tabWidth;
    Text m_line;
    Text m_start;
    Text m_end;

    std::vector<Text> m_align;
};

#endif
