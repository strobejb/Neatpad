// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	TextView's definitions that don't depend on the platform: edit modes,
//	styles, colours and find results. TextView.h (Win32's API) includes this,
//	and so does the engine. It's C, for the C applications that use them.
//
#ifndef TEXTVIEW_DEFS_INCLUDED
#define TEXTVIEW_DEFS_INCLUDED

//
//	TextView edit modes
//
#define MODE_READONLY	0
#define MODE_INSERT		1
#define MODE_OVERWRITE	2

#define TV_MAX_FILTER_CONTEXT 100
#define TV_MAX_TAB_WIDTH 32

#define TVFR_NOTFOUND			0
#define TVFR_FOUND				1
#define TVFR_FOUNDWRAPPED		2

//
//	TextView Window Styles defined here
//	(set using TXM_SETSTYLE)
//
#define TXS_SELMARGIN			1
#define TXS_LINENUMBERS			2
#define TXS_TREECTRL			4
#define TXS_LONGLINES			8
#define TXS_HIGHLIGHTCURLINE	16
#define TXS_SHOWLINEENDINGS		32		// show every line ending, not just those that don't match the line format
#define TXS_INSERTSPACES 64             // typing Tab inserts spaces to the next tab stop, where the file has no rule
#define TXS_AUTOINDENT 128              // Enter continues the current line's leading whitespace
#define TXS_CHANGEMARKERS 256           // show change outlines and deletion triangles in the selection margin
#define TXS_HIGHLIGHTCHANGES 512        // colour inserted and replaced text
#define TXS_MATCHBRACKETS 1024          // the bracket at the caret and its pair in the bracket colour, bold
#define TXS_MISMATCHEDWHITESPACE 2048   // indentation unlike the file's, and whitespace at line ends, marked
#define TXS_SELECTEDWHITESPACE 4096     // a dot for each space and an arrow for each tab in the selection
#define TXS_DISCOVERSETTINGS 8192       // a file's .editorconfig, or its own indentation, says how it's laid out

// What TextView::Format does to the selected lines (TXM_FORMAT, neatpad_text_view_format)
#define TVF_TOGGLECOMMENT 1             // comment them out, or back in
#define TVF_INDENT 2                    // indent them by a tab, or a tab's width of spaces
#define TVF_OUTDENT 3                   // take an indent off them
#define TVF_MOVEUP 4                    // swap them with the line above
#define TVF_MOVEDOWN 5                  // swap them with the line below
#define TVF_DUPLICATE 6                 // a copy of them below them, which the caret goes to
#define TVF_ALIGN 7                     // line their names, '=' and comments up, the caret on to the next of those
#define TVF_ALIGNLEFT 8                 // the column the caret is on a tab stop back, lined up
#define TVF_ALIGNRIGHT 9                // the column the caret is on a tab stop further, lined up
#define TVF_TIDYWHITESPACE 10           // indents as the file's, and no whitespace at line ends (selection only)

//
//	TextView colours
//
#define TXC_FOREGROUND			0			// normal foreground colour
#define TXC_BACKGROUND			1			// normal background colour
#define TXC_HIGHLIGHTTEXT		2			// normal text highlight colour
#define TXC_HIGHLIGHT			3			// normal background highlight colour
#define TXC_HIGHLIGHTTEXT2		4			// inactive text highlight colour
#define TXC_HIGHLIGHT2			5			// inactive background highlight colour
#define TXC_SELMARGIN1			6			// selection margin colour#1
#define TXC_SELMARGIN2			7			// selection margin colour#2
#define TXC_LINENUMBERTEXT		8			// line number text
#define TXC_LINENUMBER			9			// line number background
#define TXC_LONGLINETEXT		10			// long-line text
#define TXC_LONGLINE			11			// long-line background
#define TXC_CURRENTLINETEXT		12			// active line text
#define TXC_CURRENTLINE			13			// active line background
#define TXC_SEARCHMATCHTEXT		14			// search match text, as TextView_ShowMatches shows them
#define TXC_SEARCHMATCH			15			// search match background
#define TXC_CHANGEDTEXT          16          // inserted/replaced text and deletion markers
#define TXC_CHANGEDLINE          17          // changed-line indicator outline
#define TXC_CHANGEDLINEBG        18          // changed-line indicator fill
#define TXC_MAX_COLOURS          19          // keep this updated!

#define SYSCOL(COLOR_IDX)					   ( 0x80000000 |                     COLOR_IDX  )
#define MIXED_SYSCOL(COLOR_IDX1, COLOR_IDX2)   ( 0xC0000000 | (COLOR_IDX2 << 8) | COLOR_IDX1 )
#define MIXED_SYSCOL2(COLOR_IDX1, COLOR_IDX2)  ( 0xE0000000 | (COLOR_IDX2 << 8) | COLOR_IDX1 )

#define SYSCOLIDX(COLREF)   ( 0x00FFFFFF & COLREF )

//
//	The system colours the view uses, for SYSCOL: Win32's COLOR_* indices. On
//	another platform the host gives each its theme's nearest colour.
//
#define TVSC_WINDOW				5
#define TVSC_WINDOWTEXT			8
#define TVSC_HIGHLIGHT			13
#define TVSC_HIGHLIGHTTEXT		14
#define TVSC_3DFACE				15
#define TVSC_3DSHADOW			16
#define TVSC_3DHIGHLIGHT		20
#define TVSC_3DDKSHADOW			21

// A colour, 0x00BBGGRR, as Win32's RGB makes it
#define TV_RGB(r, g, b)		( (uint32_t)(r) | ((uint32_t)(g) << 8) | ((uint32_t)(b) << 16) )

#endif
