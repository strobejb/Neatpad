// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	TextView public interface - include this file
//	when you want a TextView edit control
//
#ifndef TEXTVIEW_INCLUDED
#define TEXTVIEW_INCLUDED

#include "../TextDocument/codepages.h"
#include "TextViewDefs.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef UNICODE
#pragma message("Warning: UNICODE is not defined\n")
#endif

//
//	TextView API declared here
//
BOOL	 InitTextView();
HWND	 CreateTextView(HWND hwndParent);
COLORREF RealizeColour(COLORREF col);

// Whether a search that's a regular expression (it starts with '/') is a valid one
BOOL	 TextView_RegexValid(const TCHAR *text, BOOL matchcase);

// The file a recovery store's state is for, without loading it: "" for an
// untitled document. FALSE if the state can't be read.
BOOL	 TextViewStateFilename(const TCHAR *directory, TCHAR *filename, int cchFilename);


//
//	TextView Window Messages defined here
//
#define TXM_BASE				(WM_USER)
#define TXM_OPENFILE			(TXM_BASE + 0)
#define TXM_CLEAR				(TXM_BASE + 1)
#define TXM_SETLINESPACING		(TXM_BASE + 2)
#define TXM_ADDFONT				(TXM_BASE + 3)
#define TXM_SETCOLOR			(TXM_BASE + 4)
#define TXM_GETCOLOR			(TXM_BASE + 5)
#define TXM_SETSTYLE			(TXM_BASE + 6)
#define TXM_GETSTYLE			(TXM_BASE + 7)
#define TXM_SETCARETWIDTH		(TXM_BASE + 8)
#define TXM_SETIMAGELIST		(TXM_BASE + 9)
#define TXM_SETLONGLINE			(TXM_BASE + 10)
#define TXM_SETLINEIMAGE		(TXM_BASE + 11)
#define TXM_GETFORMAT			(TXM_BASE + 12)
#define TXM_UNDO				(TXM_BASE + 13)
#define TXM_REDO				(TXM_BASE + 14)
#define TXM_CANUNDO				(TXM_BASE + 15)
#define TXM_CANREDO				(TXM_BASE + 16)
#define TXM_GETSELSIZE			(TXM_BASE + 17)
#define TXM_SETSELALL			(TXM_BASE + 18)
#define TXM_GETCURPOS			(TXM_BASE + 19)
#define TXM_GETCURLINE			(TXM_BASE + 20)
#define TXM_GETCURCOL			(TXM_BASE + 21)
#define TXM_SETEDITMODE			(TXM_BASE + 22)
#define TXM_GETEDITMODE			(TXM_BASE + 23)
#define TXM_SETCONTEXTMENU		(TXM_BASE + 24)
#define TXM_GETCURLINEKNOWN		(TXM_BASE + 25)
#define TXM_GETLINEFORMAT		(TXM_BASE + 26)
#define TXM_ADDFONTFALLBACK		(TXM_BASE + 27)
#define TXM_CLEARFONTFALLBACKS	(TXM_BASE + 28)
#define TXM_GETDOCSTATS			(TXM_BASE + 29)
#define TXM_GETCURSORINFO		(TXM_BASE + 30)
#define TXM_FINDTEXT			(TXM_BASE + 31)
#define TXM_SAVEFILE			(TXM_BASE + 32)
#define TXM_GETBOM				(TXM_BASE + 33)
#define TXM_INDEXFILE			(TXM_BASE + 34)
#define TXM_GETINDEXINFO		(TXM_BASE + 35)
#define TXM_GOTOLINE			(TXM_BASE + 36)
#define TXM_CANGOTOLINE			(TXM_BASE + 37)
#define TXM_CONVERTLINEBREAKS	(TXM_BASE + 38)
#define TXM_SETINMEMORYLIMIT	(TXM_BASE + 39)
#define TXM_TAILFILE			(TXM_BASE + 40)
#define TXM_UPDATETAIL			(TXM_BASE + 41)
#define TXM_REPLACETEXT			(TXM_BASE + 42)
#define TXM_SHOWMATCHES			(TXM_BASE + 43)
#define TXM_SAVESTATE (TXM_BASE + 44)
#define TXM_LOADSTATE (TXM_BASE + 45)
#define TXM_SETFILTERCONTEXT (TXM_BASE + 46)
#define TXM_SETTABWIDTH (TXM_BASE + 47)
#define TXM_SETSYNTAXRESOURCES (TXM_BASE + 48)
#define TXM_SETPALETTE (TXM_BASE + 49)
#define TXM_SETSYNTAXRESOURCE (TXM_BASE + 50)
#define TXM_SETSYNTAXDEFINITIONS (TXM_BASE + 51)
#define TXM_CHECKSYNTAX (TXM_BASE + 52)
#define TXM_GETSYNTAX (TXM_BASE + 53)
#define TXM_SETSYNTAX (TXM_BASE + 54)
#define TXM_GETSYNTAXNAME (TXM_BASE + 55)
#define TXM_GETWINDOWCOLOUR (TXM_BASE + 56)
#define TXM_JUMPTOBRACKET (TXM_BASE + 57)
#define TXM_FORMAT (TXM_BASE + 58)
#define TXM_CANFORMAT (TXM_BASE + 59)

// Apply a base palette and an optional overlay: .palette files' UTF-8 text
typedef struct
{
    const char     *base;
    const char     *overlay; // or 0
    BOOL            dark;
    COLORREF        accent;
    const COLORREF *legacyColours; // optional TXC_MAX_COLOURS entries
} TEXTVIEWPALETTE;

#define TextView_SetPalette(hwndTV, palette) \
    ((BOOL)SendMessage((hwndTV), TXM_SETPALETTE, 0, (LPARAM)(const TEXTVIEWPALETTE *)(palette)))

// A TXC_* colour, as the text is painted in it
#define TextView_GetColor(hwndTV, nIdx) ((COLORREF)SendMessage((hwndTV), TXM_GETCOLOR, (WPARAM)(nIdx), 0))

// A colour the palette gives for the window round the text, by its key ("sidebar",
// "sidebar-text"): FALSE, and *pColour unchanged, if the palette doesn't give it
#define TextView_GetWindowColour(hwndTV, key, pColour) \
    ((BOOL)SendMessage((hwndTV), TXM_GETWINDOWCOLOUR, (WPARAM)(const char *)(key), (LPARAM)(COLORREF *)(pColour)))

// The caret to the bracket that pairs with the one beside it: FALSE if there's none
#define TextView_JumpToBracket(hwndTV) ((BOOL)SendMessage((hwndTV), TXM_JUMPTOBRACKET, 0, 0))

// The selected lines, or the caret's, reshaped by a TVF_* action, as one undo
// step: FALSE if there was nothing to do
#define TextView_Format(hwndTV, action) ((BOOL)SendMessage((hwndTV), TXM_FORMAT, (WPARAM)(UINT)(action), 0))

// Whether a TVF_* action can do anything: Toggle Comment needs the language's
// comment, and Align its separators and a selection
#define TextView_CanFormat(hwndTV, action) ((BOOL)SendMessage((hwndTV), TXM_CANFORMAT, (WPARAM)(UINT)(action), 0))

// Register UTF-8 .syntax files embedded as RCDATA in the application.
// The view selects the first matching definition when a document gets a name.
#define TextView_SetSyntaxResources(hwndTV, ids, count) \
    SendMessage((hwndTV), TXM_SETSYNTAXRESOURCES, (WPARAM)(UINT)(count), (LPARAM)(const UINT *)(ids))

// Apply one UTF-8 .syntax resource directly, including for documents without a filename.
#define TextView_SetSyntaxResource(hwndTV, id) \
    ((BOOL)SendMessage((hwndTV), TXM_SETSYNTAXRESOURCE, (WPARAM)(UINT)(id), 0))

// Register .syntax definitions as UTF-8 text, in the order they're tried, in place
// of any before. The view keeps copies. As TextView_SetSyntaxResources.
#define TextView_SetSyntaxDefinitions(hwndTV, texts, count) \
    SendMessage((hwndTV), TXM_SETSYNTAXDEFINITIONS, (WPARAM)(UINT)(count), (LPARAM)(const char *const *)(texts))

// Whether a UTF-8 .syntax definition reads: if not, szError (TV_MAX_SYNTAX_ERROR
// characters, or 0) says what's wrong, such as "12: unknown kind 'coment'"
#define TV_MAX_SYNTAX_ERROR 256
#define TextView_CheckSyntax(hwndTV, definition, szError) \
    ((BOOL)SendMessage((hwndTV), TXM_CHECKSYNTAX, (WPARAM)(TCHAR *)(szError), (LPARAM)(const char *)(definition)))

// The registered definition the document is coloured by, or -1 for plain text
#define TextView_GetSyntax(hwndTV) ((int)SendMessage((hwndTV), TXM_GETSYNTAX, 0, 0))

// Colour the document by a registered definition, whatever the file's name, or as
// plain text for -1. The choice stays until another document is opened, and over
// a save unless the new name is one a definition is for.
#define TextView_SetSyntax(hwndTV, index) ((BOOL)SendMessage((hwndTV), TXM_SETSYNTAX, (WPARAM)(int)(index), 0))

// A registered definition's language, such as "C", in szName (TV_MAX_LANGUAGE_NAME
// characters): FALSE past the last definition
#define TV_MAX_LANGUAGE_NAME 64
#define TextView_GetSyntaxName(hwndTV, index, szName) \
    ((BOOL)SendMessage((hwndTV), TXM_GETSYNTAXNAME, (WPARAM)(int)(index), (LPARAM)(TCHAR *)(szName)))

    typedef struct _TEXTVIEWRECOVERY
    {
        const TCHAR *directory;
        TCHAR        filename[MAX_PATH];  // input on save, output on successful restore
        BOOL         originalUnavailable; // failed restore: original changed or cannot be opened
        BOOL         preserveSources;     // save input: retain bases before replacing originals
    } TEXTVIEWRECOVERY;

#define TextView_SaveState(hwndTV, state)                                                                              \
    ((BOOL)SendMessage((hwndTV), TXM_SAVESTATE, 0, (LPARAM)(TEXTVIEWRECOVERY *)(state)))
#define TextView_LoadState(hwndTV, state)                                                                              \
    ((BOOL)SendMessage((hwndTV), TXM_LOADSTATE, 0, (LPARAM)(TEXTVIEWRECOVERY *)(state)))

//
//	TextView Notification Messages defined here - 
//	sent via the WM_NOTIFY message
//
#define TVN_BASE				(WM_USER)
#define TVN_CURSOR_CHANGE		(TVN_BASE + 0)
#define TVN_SELECTION_CHANGE	(TVN_BASE + 1)
#define TVN_EDITMODE_CHANGE		(TVN_BASE + 2)
#define TVN_CHANGED				(TVN_BASE + 3)
#define TVN_INDEX_CHANGE		(TVN_BASE + 4)

//
//	The caret position: sent with TVN_CURSOR_CHANGE, and filled by TXM_GETCURSORINFO.
//	The line number is an estimate past the counted part of a large file, and
//	in UTF-8 and UTF-32 the document offset is only known over the counted part.
//
typedef struct _TVNCURSORINFO
{
	NMHDR			 hdr;
	unsigned __int64 nLineNo;
	unsigned __int64 nColumnNo;			// UTF-16 units from the start of the line
	unsigned __int64 nOffset;			// UTF-16 units from the start of the document
	BOOL			 fLineNoKnown;
	BOOL			 fOffsetKnown;
} TVNCURSORINFO;

//
//	How far indexing has got: sent with TVN_INDEX_CHANGE, and filled by
//	TXM_GETINDEXINFO. Line numbers are exact over the indexed part of the
//	document, which starts at the top. Opening a file indexes its first 4 MB;
//	TXM_INDEXFILE indexes the rest in the background, when asked.
//
typedef struct _TVNINDEXINFO
{
	NMHDR			 hdr;
	UINT			 nPercent;			// of the document indexed: 100 once all of it is
	BOOL			 fIndexing;			// indexing is running
	unsigned __int64 nLineCount;		// exact once nPercent is 100, an estimate before
} TVNINDEXINFO;

typedef struct _TEXTVIEWSTATS
{
	unsigned __int64 byte_count;
	unsigned __int64 char_count;
	BOOL			 char_count_known;	// also covers sel_char_count
	unsigned __int64 sel_byte_count;	// 0 when nothing is selected
	unsigned __int64 sel_char_count;
	UINT			 linebreaks_seen;	// TXL_* kinds of line break found so far (a large file is counted lazily)
} TEXTVIEWDOCSTATS;

typedef struct _TEXTVIEWFIND
{
	TCHAR *text;
	UINT length;
	BOOL backwards;
	BOOL wrap;
	BOOL matchcase;
	TCHAR *replace;			// for TextView_Replace: what goes in place of a match
	UINT replacelength;
	BOOL wholeword;			// only matches with no word character either side (TextDocument::is_word_unit)
	BOOL regex;				// text starting with '/' is a regular expression (TextRegex.h)
} TEXTVIEWFIND;

//
//	End-of-line mode: the TXL_ line break kinds come from codepages.h,
//	shared with TextDocument
//

//
//	TextView Macros defined here
//
#define TEXTVIEW_CLASS _T("TextView32")

#define REALIZE_SYSCOL(col) (RealizeColour(col))

//
//	TextView Message Macros defined here
// Tab-stop width in columns (1..32, default 4); returns the previous width.
#define TextView_SetTabWidth(hwndTV, width) ((UINT)SendMessage((hwndTV), TXM_SETTABWIDTH, (WPARAM)(UINT)(width), 0))

// Lines before and after each filtered match (default 2, 0 for matches only).
// Clamps to TV_MAX_FILTER_CONTEXT; returns the previous count.
#define TextView_SetFilterContext(hwndTV, lines)                                                                       \
    ((UINT)SendMessage((hwndTV), TXM_SETFILTERCONTEXT, (WPARAM)(UINT)(lines), 0))

//
//	A file another program is writing opens read-only: TextView_GetEditMode says
//	MODE_READONLY.
#define TextView_OpenFile(hwndTV, szFile)	\
	SendMessage((hwndTV), TXM_OPENFILE, 0, (LPARAM)(TCHAR *)(szFile))

//	Open a file to follow as another program appends to it: read-only, with the
//	caret at the end. TextView_UpdateTail adds what has been appended since, and a
//	caret at the end stays there. It's FALSE once the file has got shorter: it's
//	been rewritten, and needs opening again.
#define TextView_TailFile(hwndTV, szFile)	\
	((BOOL)SendMessage((hwndTV), TXM_TAILFILE, 0, (LPARAM)(TCHAR *)(szFile)))

#define TextView_UpdateTail(hwndTV)	\
	((BOOL)SendMessage((hwndTV), TXM_UPDATETAIL, 0, 0))

//	Put find->replace in place of the match the selection holds - as
//	TextView_FindText leaves it - with the caret after it. fAll replaces every
//	match in the document instead, as one undo step. Returns how many it replaced.
#define TextView_Replace(hwndTV, find, fAll)	\
	((size_t)SendMessage((hwndTV), TXM_REPLACETEXT, (WPARAM)(fAll), (LPARAM)(TEXTVIEWFIND *)(find)))

//	Highlight every match of find->text (as find->matchcase and find->wholeword ask)
//	wherever the text is shown, in the TXC_SEARCHMATCH colours - or none, for 0.
//	fFilter shows matching lines with their configured context, read-only, found in the
//	background in a large document. Filtering stops with the caret on the line
//	it was on, in the whole document. Meanwhile, TextView_GetEditMode, saving
//	and the document's details are still the whole document's.
#define TextView_ShowMatches(hwndTV, find, fFilter)	\
	SendMessage((hwndTV), TXM_SHOWMATCHES, (WPARAM)(fFilter), (LPARAM)(TEXTVIEWFIND *)(find))

//	Save in nEncoding (NCP_*), with or without its byte-order mark, and with every
//	line break made nLineBreak (TXL_CR, TXL_LF or TXL_CRLF; 0 keeps them).
//	Converting reopens the file, which starts the undo history again.
#define TextView_SaveFile(hwndTV, szFile, nEncoding, fBom, nLineBreak)	\
	((BOOL)SendMessage((hwndTV), TXM_SAVEFILE, \
		MAKEWPARAM(MAKEWORD((nEncoding), (nLineBreak)), (fBom) ? 1 : 0), (LPARAM)(TCHAR *)(szFile)))

#define TextView_Clear(hwndTV)	\
	SendMessage((hwndTV), TXM_CLEAR, 0, 0)

#define TextView_SetLineSpacing(hwndTV, nAbove, nBelow) \
	SendMessage((hwndTV), TXM_SETLINESPACING, (int)(nAbove), (int)(nBelow))

#define TextView_AddFont(hwndTV, hFont) \
	SendMessage((hwndTV), TXM_ADDFONT, (WPARAM)(HFONT)(hFont), 0)

#define TextView_AddFontFallback(hwndTV, nSlot, hFont) \
	SendMessage((hwndTV), TXM_ADDFONTFALLBACK, (WPARAM)(nSlot), (LPARAM)(HFONT)(hFont))

#define TextView_ClearFontFallbacks(hwndTV, nSlot) \
	SendMessage((hwndTV), TXM_CLEARFONTFALLBACKS, (WPARAM)(nSlot), 0)

#define TextView_SetColor(hwndTV, nIdx, rgbColor) \
	SendMessage((hwndTV), TXM_SETCOLOR, (WPARAM)(nIdx), (LPARAM)(rgbColor))

#define TextView_SetStyle(hwndTV, uMask, uStyles) \
	SendMessage((hwndTV), TXM_SETSTYLE, (WPARAM)(uMask), (LPARAM)(uStyles))

#define TextView_SetStyleBool(hwndTV, uStyle, fBoolean) \
	SendMessage((hwndTV), TXM_SETSTYLE, (WPARAM)(uStyle), (LPARAM)(fBoolean ? uStyle : 0))
	
#define TextView_SetCaretWidth(hwndTV, nWidth) \
	SendMessage((hwndTV), TXM_SETCARETWIDTH, (WPARAM)(nWidth), 0)

#define TextView_SetImageList(hwndTV, hImgList) \
	SendMessage((hwndTV), TXM_SETIMAGELIST, (WPARAM)(HIMAGELIST)(hImgList), 0)

#define TextView_SetLongLine(hwndTV, nLength) \
	SendMessage((hwndTV), TXM_SETLONGLINE, (WPARAM)(0), (LPARAM)(nLength))

#define TextView_SetLineImage(hwndTV, nLineNo, nImageIdx) \
	SendMessage((hwndTV), TXM_SETLINEIMAGE, (WPARAM)(ULONG)(nLineNo), (LPARAM)(ULONG)nImageIdx)

#define TextView_GetFormat(hwndTV) \
	((UINT)SendMessage((hwndTV), TXM_GETFORMAT, 0, 0))

// whether the file has a byte-order mark: as opened, then as last saved
#define TextView_GetBom(hwndTV) \
	((BOOL)SendMessage((hwndTV), TXM_GETBOM, 0, 0))

#define TextView_GetLineFormat(hwndTV) \
	((UINT)SendMessage((hwndTV), TXM_GETLINEFORMAT, 0, 0))

//	Make every line break in the selection, or the whole document without one,
//	TXL_CRLF, TXL_LF or TXL_CR, as one undo step. The whole document takes that
//	line format too. Converting to TextView_GetLineFormat's own format
//	normalizes: stray line breaks come to match the rest.
#define TextView_ConvertLineBreaks(hwndTV, nLineBreak) \
	((BOOL)SendMessage((hwndTV), TXM_CONVERTLINEBREAKS, (WPARAM)(nLineBreak), 0))

// Files opened from now on that are shorter than nBytes are read into memory and
// closed, so others can write them. Longer ones are read from disk as they're
// needed, and nothing else can write them while they're open. 0, to start
// with, reads every file from disk.
#define TextView_SetInMemoryLimit(hwndTV, nBytes) \
	SendMessage((hwndTV), TXM_SETINMEMORYLIMIT, (WPARAM)(nBytes), 0)

#define TextView_Undo(hwndTV) \
	SendMessage((hwndTV), TXM_UNDO, 0, 0)

#define TextView_Redo(hwndTV) \
	SendMessage((hwndTV), TXM_REDO, 0, 0)

#define TextView_CanUndo(hwndTV) \
	((BOOL)SendMessage((hwndTV), TXM_CANUNDO, 0, 0))

#define TextView_CanRedo(hwndTV) \
	((BOOL)SendMessage((hwndTV), TXM_CANREDO, 0, 0))

#define TextView_GetModify(hwndTV) \
	((BOOL)SendMessage((hwndTV), EM_GETMODIFY, 0, 0))

#define TextView_GetSelSize(hwndTV) \
	((UINT_PTR)SendMessage((hwndTV), TXM_GETSELSIZE, 0, 0))

#define TextView_SelectAll(hwndTV) \
	SendMessage((hwndTV), TXM_SETSELALL, 0, 0)

#define TextView_GetCurPos(hwndTV) \
	((UINT_PTR)SendMessage((hwndTV), TXM_GETCURPOS, 0, 0))

#define TextView_GetCurLine(hwndTV) \
	((UINT_PTR)SendMessage((hwndTV), TXM_GETCURLINE, 0, 0))

#define TextView_GetCurLineKnown(hwndTV) \
	SendMessage((hwndTV), TXM_GETCURLINEKNOWN, 0, 0)

#define TextView_GetCurCol(hwndTV) \
	((UINT_PTR)SendMessage((hwndTV), TXM_GETCURCOL, 0, 0))

#define TextView_SetEditMode(hwndTV, nEditMode) \
	((UINT)SendMessage((hwndTV), TXM_SETEDITMODE, (WPARAM)(nEditMode), 0))

#define TextView_GetEditMode(hwndTV) \
	((UINT)SendMessage((hwndTV), TXM_GETEDITMODE, 0, 0))

#define TextView_GetDocStats(hwndTV, stats) \
	((BOOL)SendMessage((hwndTV), TXM_GETDOCSTATS, 0, (LPARAM)(TEXTVIEWDOCSTATS *)(stats)))

#define TextView_GetCursorInfo(hwndTV, info) \
	((BOOL)SendMessage((hwndTV), TXM_GETCURSORINFO, 0, (LPARAM)(TVNCURSORINFO *)(info)))

// Start (fIndex TRUE) or stop indexing the rest of the document in the background
#define TextView_IndexFile(hwndTV, fIndex) \
	SendMessage((hwndTV), TXM_INDEXFILE, (WPARAM)(BOOL)(fIndex), 0)

#define TextView_GetIndexInfo(hwndTV, info) \
	((BOOL)SendMessage((hwndTV), TXM_GETINDEXINFO, 0, (LPARAM)(TVNINDEXINFO *)(info)))

//	Move the caret to the start of a line, counted from 0: TDR_OK, TDR_PENDING_INDEX
//	for a line past the indexed part of the document (index further, then try
//	again), or TDR_FAILED for one it doesn't have. TextView_CanGotoLine answers
//	the same without moving. The line number travels in both wParam and lParam.
#define TextView_GotoLine(hwndTV, nLineNo) \
	((TEXT_RESULT)SendMessage((hwndTV), TXM_GOTOLINE, \
		(WPARAM)(DWORD)(nLineNo), (LPARAM)(DWORD)((unsigned __int64)(nLineNo) >> 32)))

#define TextView_CanGotoLine(hwndTV, nLineNo) \
	((TEXT_RESULT)SendMessage((hwndTV), TXM_CANGOTOLINE, \
		(WPARAM)(DWORD)(nLineNo), (LPARAM)(DWORD)((unsigned __int64)(nLineNo) >> 32)))

#define TextView_FindText(hwndTV, find) \
	((UINT)SendMessage((hwndTV), TXM_FINDTEXT, 0, (LPARAM)(TEXTVIEWFIND *)(find)))

#define TextView_SetContextMenu(hwndTV, hPopupMenu) \
	SendMessage((hwndTV), TXM_SETCONTEXTMENU, (WPARAM)(hPopupMenu), 0)

#define TextView_SetFont(hwndTV, hFont) \
	SendMessage((hwndTV), WM_SETFONT, (WPARAM)(HFONT)(hFont), 0)

#ifdef __cplusplus
}
#endif

#endif
