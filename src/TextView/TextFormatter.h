// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		TextFormatter.h
//
//	PURPOSE:	Edits that reshape whole lines: commenting them out,
//				indenting and outdenting them, moving and duplicating them.
//				Each takes the lines' text, line breaks and all, and gives the
//				text to put in their place: it knows nothing of the document or
//				the view, which reads the lines, replaces them as one undo step
//				and puts the selection back (TextView::Format, at the end of TextFormatter.cpp).
//
#ifndef TEXTFORMATTER_INCLUDED
#define TEXTFORMATTER_INCLUDED

#include <string>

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

    // What a text's lines are indented with, mostly: None where no line is,
    // or as many with tabs as with spaces
    enum class Indentation
    {
        None,
        Tabs,
        Spaces
    };

    explicit TextFormatter(const TextFormatOptions &options);

    // The options a language gives: none for plain text (0)
    static TextFormatOptions Options(const SyntaxDefinition *definition);

    //
    //	How the lines are indented, by how many start with a tab and how many
    //	with two spaces or more: one space is a block comment's " * ", say,
    //	not an indent. Blank lines don't count.
    //
    static Indentation DetectIndentation(const Text &lines);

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

  private:
    Text m_indent;
    Text m_lineBreak;
    int  m_tabWidth;
    Text m_line;
    Text m_start;
    Text m_end;
};

#endif
