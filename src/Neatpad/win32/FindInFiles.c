// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	FindInFiles.c
//
//	Find in Files (Ctrl+Shift+F), as the GTK app's: a bar like the search bar,
//	in its place below the text, that searches the folder's files on disk
//	(FileSearch), in a thread, as the text or the files to include are typed.
//	Below the text it has the files to include, as the search bar has Replace:
//	names as *.c, paths as src/*.c, folders as build/, and ! to leave out.
//	While it's open the folder panel shows the matches in the tree's place,
//	under their files, the files .gitignore lists last; closing it brings the
//	tree back, and hides the panel again if it was hidden. Enter and the
//	arrows go to the next or previous match, opening its file.
//
#define STRICT

#include <windows.h>
#include <tchar.h>
#include <commctrl.h>
#include <shlwapi.h>
#include <uxtheme.h>
#include "../../TextView/TextView.h"
#include "../../FileSearch/FileSearch.h"
#include "Neatpad.h"
#include "resource.h"
#include "chrome/Chrome.h"
#include "chrome/OverScroll.h"

// the palette's colours, with the chrome
#define GetSysColor ChromeSysColour
#define GetSysColorBrush ChromeSysColourBrush

#define FIF_MATCHES 2000  // the most matches found
#define FIF_TYPING_MS 300 // a search once typing pauses this long
#define FIF_JUMP_MS 250   // looking again for a line not indexed yet

// in logical pixels
#define FIF_PADX 8
#define FIF_GAP 4
#define FIF_ROW_GAP 4
#define FIF_TOOLBAR_GAP 8
#define FIF_EDIT_PADX 8
#define FIF_ICON_SIZE 32
#define FIF_ROW_PADX 8

// the search bar's icons
#define FIF_ICON_MENU 0
#define FIF_ICON_PREVIOUS 1
#define FIF_ICON_NEXT 2
#define FIF_ICON_CLOSE 3

#define TYPING_TIMER 1
#define JUMP_TIMER 2

// the search's thread is done: wParam is its SEARCHING, lParam the FileSearch
#define WM_FIF_FOUND (WM_APP + 2)

#define IDM_FIF_MATCHCASE 1
#define IDM_FIF_WHOLEWORD 2
#define IDM_FIF_REGEX     3

// The results list's rows: a match is its index; a file, and the heading
// over the files .gitignore lists, are flagged
#define ROW_FILE 0x40000000
#define ROW_HEADING 0x20000000
#define ROW_INDEX 0x0FFFFFFF

#define RESULTS_CLASS _T("NeatpadFindResults")
#define RESULTSBOX_CLASS _T("NeatpadFindResultsBox")

// What a search's thread has. The main thread frees it once the matches arrive.
typedef struct
{
    char         folder[MAX_PATH * 3];
    char         text[1024 * 3];
    char         patterns[1024 * 3];
    int          match;
    int          hidden;
    volatile int stop;
} SEARCHING;

// the bar
static HWND       g_hwndBar;
static HWND       g_hwndOptionsTB;
static HWND       g_hwndFindTB;
static HWND       g_hwndCloseTB;
static HIMAGELIST g_hImages;
static WNDPROC    g_OldEditProc;
static int        g_nBarHeight;
static int        g_nControlHeight;
static int        g_nButtonWidth;
static int        g_nEditWidth;

// the matches, in the folder panel
static HWND   g_hwndResults; // the summary, and the box below it
static HWND   g_hwndBox;     // holds the list, and cuts off its own scrollbar
static HWND   g_hwndList;
static HFONT  g_hFont;
static HFONT  g_hBoldFont;
static HFONT  g_hSmallFont;
static HBRUSH g_hbrBack;
static int    g_nRowHeight;
static int    g_nSummaryHeight;
static int    g_nPromptHeight; // the summary's, with the prompt below it
static TCHAR  g_szSummary[1200];
static TCHAR  g_szPrompt[MAX_PATH + 1100]; // below the summary, before a search
static TCHAR  g_szSearched[1100];          // how the search ran: its options and files, after the summary

// the search
static FileSearch *g_pFound;     // what was found
static SEARCHING  *g_pSearching; // the search going on
static TCHAR       g_szFolder[MAX_PATH];
static int        *g_pRowOf;        // each match's row in the list
static int         g_nCurrent = -1; // the match gone to
static BOOL        g_fJumping;      // to the current match, once the file's indexed that far
static BOOL        g_fStepping;     // Enter before the search was done: to the first match once it is
static BOOL        g_fHidPanel;     // the panel was hidden when the bar opened, and will be again

static void Search(void);
static void ToggleOption(UINT cmd);

static int Scale(int value)
{
    return MulDiv(value, GetDpiForWindow(g_hwndMain), 96);
}

static COLORREF Blend(COLORREF a, COLORREF b, int amount)
{
    return RGB((GetRValue(a) * (100 - amount) + GetRValue(b) * amount) / 100,
               (GetGValue(a) * (100 - amount) + GetGValue(b) * amount) / 100,
               (GetBValue(a) * (100 - amount) + GetBValue(b) * amount) / 100);
}

static int CornerRadius(void)
{
    return max(4, g_nControlHeight / 6);
}

static BOOL BarIsOpen(void)
{
    return g_hwndBar && IsWindowVisible(g_hwndBar);
}

//
//	Searching, in a thread: each time the text, the files or the options change
//
static DWORD WINAPI SearchThread(void *param)
{
    SEARCHING  *searching = param;
    FileSearch *found     = filesearch_run(searching->folder, searching->text, searching->patterns, searching->match,
                                           searching->hidden, &searching->stop, FIF_MATCHES);

    // the window's gone with Neatpad: nothing to give them to
    if (!PostMessage(g_hwndBar, WM_FIF_FOUND, (WPARAM)searching, (LPARAM)found))
    {
        if (found)
            filesearch_free(found);

        HeapFree(GetProcessHeap(), 0, searching);
    }

    return 0;
}

static void StopSearching(void)
{
    if (g_pSearching)
    {
        g_pSearching->stop = 1;
        g_pSearching       = 0;
    }
}

// Each match in the text shown highlighted, as the search bar shows them
static void ShowMatches(void)
{
    TCHAR        text[1024];
    TEXTVIEWFIND find = {0};

    GetDlgItemText(g_hwndBar, IDC_FIF_TEXT, text, ARRAYSIZE(text));

    find.text      = text;
    find.length    = lstrlen(text);
    find.matchcase = g_fSearchMatchCase;
    find.wholeword = g_fSearchWholeWord;
    find.regex     = g_fSearchRegex;

    TextView_ShowMatches(g_hwndTextView, find.length ? &find : 0, FALSE);
}

//
//	Above the matches: how many, and how the search ran, so that no
//	matches with whole words on says why: "No matches - whole words, match
//	case - in *.c", with middle dots. Its window text too, for a screen reader.
//
static void SetSummary(const TCHAR *text)
{
    RECT rect;

    if (text[0] && g_szSearched[0])
        wsprintf(g_szSummary, _T("%s%s"), text, g_szSearched);
    else
        lstrcpyn(g_szSummary, text, ARRAYSIZE(g_szSummary));

    g_szPrompt[0] = 0;
    SetWindowText(g_hwndResults, g_szSummary);
    GetClientRect(g_hwndResults, &rect);
    SendMessage(g_hwndResults, WM_SIZE, 0, MAKELPARAM(rect.right, rect.bottom));
    InvalidateRect(g_hwndResults, 0, TRUE);
}

// Before a search: a heading, and what to do, in place of a blank panel
static void ShowPrompt(void)
{
    RECT rect;

    lstrcpy(g_szSummary, _T("Find results"));
    wsprintf(g_szPrompt, _T("Type to search in %s%s"), PathFindFileName(g_szSidebarFolder), g_szSearched);
    SetWindowText(g_hwndResults, g_szSummary);
    GetClientRect(g_hwndResults, &rect);
    SendMessage(g_hwndResults, WM_SIZE, 0, MAKELPARAM(rect.right, rect.bottom));
    InvalidateRect(g_hwndResults, 0, TRUE);
}

// The search's options and files, as SetSummary adds them
static void SetSearched(const TCHAR *patterns)
{
    g_szSearched[0] = 0;

    if (g_fSearchWholeWord || g_fSearchMatchCase)
    {
        lstrcat(g_szSearched, _T(" \x00B7 "));
        lstrcat(g_szSearched, g_fSearchWholeWord ? _T("whole words") : _T(""));
        lstrcat(g_szSearched, g_fSearchWholeWord && g_fSearchMatchCase ? _T(", ") : _T(""));
        lstrcat(g_szSearched, g_fSearchMatchCase ? _T("match case") : _T(""));
    }

    if (patterns[0])
    {
        lstrcat(g_szSearched, _T(" \x00B7 in "));
        lstrcat(g_szSearched, patterns);
    }
}

//
//	The matches found, under their files, and how many there are; those in
//	files .gitignore lists last, under a heading of their own, dimmed
//
static void ListMatches(void)
{
    size_t      count   = g_pFound ? filesearch_count(g_pFound) : 0;
    const char *last    = 0;
    BOOL        ignored = FALSE;
    TCHAR       matches[32];
    TCHAR       files[32];
    size_t      i;

    SendMessage(g_hwndList, WM_SETREDRAW, FALSE, 0);
    SendMessage(g_hwndList, LB_RESETCONTENT, 0, 0);

    if (g_pRowOf)
        HeapFree(GetProcessHeap(), 0, g_pRowOf);

    g_pRowOf = count ? HeapAlloc(GetProcessHeap(), 0, count * sizeof(int)) : 0;

    for (i = 0; g_pRowOf && i < count; i++)
    {
        const FileSearchMatch *match = filesearch_match(g_pFound, i);

        if (match->ignored && !ignored)
            SendMessage(g_hwndList, LB_ADDSTRING, 0, ROW_HEADING);

        if (last == 0 || strcmp(last, match->path) != 0)
            SendMessage(g_hwndList, LB_ADDSTRING, 0, ROW_FILE | i);

        ignored     = match->ignored;
        g_pRowOf[i] = (int)SendMessage(g_hwndList, LB_ADDSTRING, 0, i);
        last        = match->path;
    }

    SendMessage(g_hwndList, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_hwndList, 0, TRUE);

    if (g_pFound == 0)
    {
        SetSummary(_T(""));
    }
    else if (count == 0)
    {
        SetSummary(_T("No matches"));
    }
    else
    {
        TCHAR summary[100];

        FormatCount(matches, ARRAYSIZE(matches), count);
        FormatCount(files, ARRAYSIZE(files), filesearch_files(g_pFound));
        wsprintf(summary, _T("%s%s match%s in %s file%s"), filesearch_truncated(g_pFound) ? _T("Over ") : _T(""),
                 matches, count == 1 ? _T("") : _T("es"), files, filesearch_files(g_pFound) == 1 ? _T("") : _T("s"));
        SetSummary(summary);
    }
}

static void Search(void)
{
    SEARCHING *searching;
    HANDLE     thread;
    TCHAR      text[1024];
    TCHAR      patterns[1024];

    KillTimer(g_hwndBar, TYPING_TIMER);
    KillTimer(g_hwndBar, JUMP_TIMER);
    StopSearching();
    ShowMatches();

    if (g_pFound)
        filesearch_free(g_pFound);

    g_pFound   = 0;
    g_nCurrent = -1;
    g_fJumping = FALSE;
    ListMatches();

    GetDlgItemText(g_hwndBar, IDC_FIF_TEXT, text, ARRAYSIZE(text));
    GetDlgItemText(g_hwndBar, IDC_FIF_PATTERNS, patterns, ARRAYSIZE(patterns));

    SetSearched(patterns);

    if (text[0] == 0 || g_szSidebarFolder[0] == 0)
    {
        ShowPrompt();
        return;
    }

    searching = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(SEARCHING));

    if (searching == 0)
        return;

    lstrcpyn(g_szFolder, g_szSidebarFolder, MAX_PATH);

    if (!Utf8FromPath(g_szFolder, searching->folder, sizeof(searching->folder)) ||
        !Utf8FromText(text, searching->text, sizeof(searching->text)) ||
        !Utf8FromText(patterns, searching->patterns, sizeof(searching->patterns)))
    {
        HeapFree(GetProcessHeap(), 0, searching);
        return;
    }

    searching->match =
        (g_fSearchMatchCase ? FILESEARCH_MATCH_CASE : 0) | (g_fSearchWholeWord ? FILESEARCH_WHOLE_WORD : 0) |
        (g_fSearchRegex ? FILESEARCH_REGEX : 0);
    searching->hidden = g_fSidebarHidden;
    g_pSearching      = searching;
    thread            = CreateThread(0, 0, SearchThread, searching, 0, 0);

    if (thread == 0)
    {
        g_pSearching = 0;
        HeapFree(GetProcessHeap(), 0, searching);
        return;
    }

    CloseHandle(thread);
    SetSummary(_T("Searching\x2026"));
}

//
//	Going to a match: its file opened, if it isn't the window's, then its
//	line, and the match on it selected
//
static void Jump(void)
{
    const FileSearchMatch *match;
    TEXTVIEWFIND           find = {0};
    TCHAR                  text[1024];
    TEXT_RESULT            result;
    size_t                 i;

    if (g_pFound == 0 || g_nCurrent < 0)
        return;

    match  = filesearch_match(g_pFound, (size_t)g_nCurrent);
    result = TextView_GotoLine(g_hwndTextView, match->line);

    // a line past what's indexed yet: once it is
    if (result == TDR_PENDING_INDEX)
    {
        TVNINDEXINFO info = {0};

        TextView_GetIndexInfo(g_hwndTextView, &info);

        if (!info.fIndexing)
            TextView_IndexFile(g_hwndTextView, TRUE);

        g_fJumping = TRUE;
        SetTimer(g_hwndBar, JUMP_TIMER, FIF_JUMP_MS, 0);
        return;
    }

    g_fJumping = FALSE;
    KillTimer(g_hwndBar, JUMP_TIMER);

    if (result != TDR_OK)
        return;

    GetDlgItemText(g_hwndBar, IDC_FIF_TEXT, text, ARRAYSIZE(text));

    find.text      = text;
    find.length    = lstrlen(text);
    find.matchcase = g_fSearchMatchCase;
    find.wholeword = g_fSearchWholeWord;
    find.regex     = g_fSearchRegex;

    for (i = 0; find.length && i <= match->nth; i++)
        TextView_FindText(g_hwndTextView, &find);

    ShowMatches();
}

static void GoToMatch(int index)
{
    const FileSearchMatch *match = filesearch_match(g_pFound, (size_t)index);
    HWND                   focus = GetFocus();
    TCHAR                  relative[MAX_PATH];
    TCHAR                  path[MAX_PATH];
    TCHAR                 *c;

    g_nCurrent = index;
    SendMessage(g_hwndList, LB_SETCURSEL, g_pRowOf[index], 0);
    InvalidateRect(g_hwndList, 0, FALSE);

    if (!PathFromUtf8(match->path, relative, MAX_PATH) || lstrlen(g_szFolder) + 1 + lstrlen(relative) >= MAX_PATH)
        return;

    for (c = relative; *c; c++)
    {
        if (*c == '/')
            *c = '\\';
    }

    lstrcpy(path, g_szFolder);

    if (path[0] && path[lstrlen(path) - 1] != '\\')
        lstrcat(path, _T("\\"));

    lstrcat(path, relative);

    if (lstrcmpi(path, g_szFileName) == 0)
        Jump();
    else if (QuerySaveChanges(g_hwndMain) && NeatpadOpenFile(g_hwndMain, path))
        Jump();

    if (focus && IsWindow(focus))
        SetFocus(focus);
}

// The next or previous match, round to the first or last
static void Step(BOOL backwards)
{
    int count = g_pFound ? (int)filesearch_count(g_pFound) : 0;

    // still searching: once it's done
    g_fStepping = g_pSearching != 0;

    if (count == 0 || g_pRowOf == 0)
        return;

    if (backwards)
        GoToMatch(g_nCurrent <= 0 ? count - 1 : g_nCurrent - 1);
    else
        GoToMatch(g_nCurrent + 1 >= count ? 0 : g_nCurrent + 1);
}

// Enter: searched now if the typing hasn't paused yet, and on to the next match
static void SearchNowAndStep(BOOL backwards)
{
    if (KillTimer(g_hwndBar, TYPING_TIMER))
        Search();

    Step(backwards);
}

//
//	The results: a row for each file, its name in bold and its folder
//	dimmer, and one for each match, its line number then its line, the
//	match in bold. The one gone to is highlighted, as the panel's selection.
//
static void DrawUtf8(HDC hdc, const char *utf8, size_t length, int *x, int y, RECT *clip)
{
    char  run[1024 * 3];
    TCHAR text[1024];
    SIZE  size;
    int   count;

    length = min(length, sizeof(run) - 1);
    memcpy(run, utf8, length);
    run[length] = 0;

    if (length == 0 || !TextFromUtf8(run, text, ARRAYSIZE(text)))
        return;

    count = lstrlen(text);
    ExtTextOut(hdc, *x, y, ETO_CLIPPED, clip, text, count, 0);
    GetTextExtentPoint32(hdc, text, count, &size);
    *x += size.cx;
}

static void DrawRow(DRAWITEMSTRUCT *dis)
{
    HDC                    hdc  = dis->hDC;
    RECT                   rect = dis->rcItem;
    COLORREF               back;
    COLORREF               dim;
    COLORREF               text;
    const FileSearchMatch *match;
    TEXTMETRIC             tm;
    RECT                   clip;
    TCHAR                  number[32];
    int                    x;
    int                    y;
    int                    radius = Scale(6);
    int                    pad    = Scale(FIF_ROW_PADX);
    UINT_PTR               data   = dis->itemData;

    SidebarColours(&back, &dim, &text);
    SetDCBrushColor(hdc, back);
    FillRect(hdc, &rect, GetStockObject(DC_BRUSH));

    if (dis->itemID == (UINT)-1 || g_pFound == 0)
        return;

    SetBkMode(hdc, TRANSPARENT);
    SelectObject(hdc, g_hFont);
    GetTextMetrics(hdc, &tm);
    y = rect.top + (rect.bottom - rect.top - tm.tmHeight) / 2;

    clip        = rect;
    clip.right -= pad;

    // over the files .gitignore lists
    if (data & ROW_HEADING)
    {
        RECT line = rect;

        line.left += pad;
        line.top   = rect.bottom - tm.tmHeight - Scale(2);
        SelectObject(hdc, g_hSmallFont);
        SetTextColor(hdc, dim);
        DrawText(hdc, _T("Ignored by .gitignore"), -1, &line, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
        return;
    }

    match = filesearch_match(g_pFound, data & ROW_INDEX);

    if (match->ignored)
    {
        text = Blend(text, back, 40);
        dim  = Blend(dim, back, 30);
    }

    // a file: its name, then its folder
    if (data & ROW_FILE)
    {
        const char *slash = strrchr(match->path, '/');
        const char *name  = slash ? slash + 1 : match->path;

        x = rect.left + pad;
        SelectObject(hdc, g_hBoldFont);
        SetTextColor(hdc, text);
        DrawUtf8(hdc, name, strlen(name), &x, y, &clip);

        if (slash && slash > match->path)
        {
            char   where[MAX_PATH * 3];
            TCHAR  folder[MAX_PATH];
            TCHAR *c;
            RECT   line = clip;
            size_t n    = min((size_t)(slash - match->path), sizeof(where) - 1);

            memcpy(where, match->path, n);
            where[n] = 0;

            if (TextFromUtf8(where, folder, MAX_PATH))
            {
                for (c = folder; *c; c++)
                {
                    if (*c == '/')
                        *c = '\\';
                }

                line.left = x + Scale(8);
                line.top  = y;
                SelectObject(hdc, g_hSmallFont);
                SetTextColor(hdc, dim);
                DrawText(hdc, folder, -1, &line, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_PATH_ELLIPSIS | DT_BOTTOM);
            }
        }

        return;
    }

    // the match gone to, as the panel's selection
    if ((int)(data & ROW_INDEX) == g_nCurrent)
    {
        RECT fill = rect;

        InflateRect(&fill, -Scale(4), -1);
        SelectObject(hdc, GetStockObject(DC_PEN));
        SelectObject(hdc, GetStockObject(DC_BRUSH));
        SetDCPenColor(hdc, Blend(back, text, 14));
        SetDCBrushColor(hdc, Blend(back, text, 14));
        RoundRect(hdc, fill.left, fill.top, fill.right, fill.bottom, radius * 2, radius * 2);
    }

    // its line number, right-aligned in room for four digits
    {
        RECT numbers = rect;
        SIZE size;

        GetTextExtentPoint32(hdc, _T("0000"), 4, &size);
        numbers.left  = rect.left + pad;
        numbers.right = numbers.left + size.cx;
        wsprintf(number, _T("%I64u"), (unsigned __int64)match->line + 1);
        SetTextColor(hdc, dim);
        DrawText(hdc, number, -1, &numbers, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        x = numbers.right + Scale(8);
    }

    // its line, the match in bold
    SetTextColor(hdc, text);
    DrawUtf8(hdc, match->text, match->start, &x, y, &clip);
    SelectObject(hdc, g_hBoldFont);
    DrawUtf8(hdc, match->text + match->start, match->length, &x, y, &clip);
    SelectObject(hdc, g_hFont);
    DrawUtf8(hdc, match->text + match->start + match->length, strlen(match->text + match->start + match->length), &x, y,
             &clip);
}

// The list's box: it holds only the list, so the overlay scrollbar can cut off the list's own
static LRESULT CALLBACK BoxProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    RECT rect;
    int  row;

    switch (msg)
    {
    case WM_MEASUREITEM:
        ((MEASUREITEMSTRUCT *)lParam)->itemHeight = g_nRowHeight;
        return TRUE;

    case WM_DRAWITEM:
        if (((DRAWITEMSTRUCT *)lParam)->itemAction != ODA_FOCUS)
            DrawRow((DRAWITEMSTRUCT *)lParam);

        return TRUE;

    case WM_CTLCOLORLISTBOX:
        return (LRESULT)g_hbrBack;

    // a match chosen with the mouse or the arrows: gone to
    case WM_COMMAND:
        if (HIWORD(wParam) == LBN_SELCHANGE)
        {
            row = (int)SendMessage(g_hwndList, LB_GETCURSEL, 0, 0);

            if (row >= 0)
            {
                LRESULT data = SendMessage(g_hwndList, LB_GETITEMDATA, row, 0);

                if ((data & (ROW_FILE | ROW_HEADING)) == 0 && (int)data != g_nCurrent)
                    GoToMatch((int)data);
            }
        }

        return 0;

    case WM_ERASEBKGND:
        GetClientRect(hwnd, &rect);
        FillRect((HDC)wParam, &rect, g_hbrBack);
        return 1;
    }

    return DefWindowProc(hwnd, msg, wParam, lParam);
}

// The results: how many matches, above the list of them
static LRESULT CALLBACK ResultsProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    PAINTSTRUCT ps;
    RECT        rect;
    COLORREF    back;
    COLORREF    dim;
    COLORREF    text;
    HDC         hdc;
    int         top;

    switch (msg)
    {
    case WM_SIZE:
        top = g_szPrompt[0] ? g_nPromptHeight : g_nSummaryHeight;
        MoveWindow(g_hwndBox, 0, top, LOWORD(lParam), max(0, HIWORD(lParam) - top), TRUE);
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
        hdc = BeginPaint(hwnd, &ps);
        SidebarColours(&back, &dim, &text);
        GetClientRect(hwnd, &rect);
        rect.bottom = g_szPrompt[0] ? g_nPromptHeight : g_nSummaryHeight;
        SetDCBrushColor(hdc, back);
        FillRect(hdc, &rect, GetStockObject(DC_BRUSH));
        rect.left  += Scale(FIF_ROW_PADX);
        rect.right -= Scale(FIF_ROW_PADX);
        SetBkMode(hdc, TRANSPARENT);

        // before a search: a heading in the text's colour, and the prompt below it
        if (g_szPrompt[0])
        {
            rect.top += Scale(8);
            SelectObject(hdc, g_hBoldFont);
            SetTextColor(hdc, text);
            DrawText(hdc, g_szSummary, -1, &rect, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
            rect.top    = rect.bottom - g_nSummaryHeight + Scale(2);
            rect.bottom = rect.top + g_nSummaryHeight - Scale(8);
            SelectObject(hdc, g_hSmallFont);
            SetTextColor(hdc, dim);
            DrawText(hdc, g_szPrompt, -1, &rect, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        }
        else
        {
            SelectObject(hdc, g_hSmallFont);
            SetTextColor(hdc, dim);
            DrawText(hdc, g_szSummary, -1, &rect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }

    return DefWindowProc(hwnd, msg, wParam, lParam);
}

//
//	The results' fonts, rows and colours: the panel's, at the window's DPI
//
void FindInFilesThemeChanged(void)
{
    NONCLIENTMETRICS ncm = {sizeof(ncm)};
    UINT             dpi = GetDpiForWindow(g_hwndMain);
    OVERSBCOLORS     bars;
    COLORREF         back;
    COLORREF         dim;
    COLORREF         text;
    LOGFONT          lf;
    TEXTMETRIC       tm;
    TEXTMETRIC       tmSmall;
    HDC              hdc;
    HFONT            old;
    RECT             rect;

    if (g_hwndList == 0)
        return;

    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, dpi))
    {
        if (g_hFont)
        {
            DeleteObject(g_hFont);
            DeleteObject(g_hBoldFont);
            DeleteObject(g_hSmallFont);
        }

        lf           = ncm.lfMessageFont;
        g_hFont      = CreateFontIndirect(&lf);
        lf.lfWeight  = FW_BOLD;
        g_hBoldFont  = CreateFontIndirect(&lf);
        lf.lfWeight  = FW_NORMAL;
        lf.lfHeight  = lf.lfHeight * 85 / 100;
        g_hSmallFont = CreateFontIndirect(&lf);
    }

    hdc = GetDC(0);
    old = SelectObject(hdc, g_hFont);
    GetTextMetrics(hdc, &tm);
    SelectObject(hdc, g_hSmallFont);
    GetTextMetrics(hdc, &tmSmall);
    SelectObject(hdc, old);
    ReleaseDC(0, hdc);

    // as the panel's rows
    g_nRowHeight     = max(tm.tmHeight, MulDiv(16, dpi, 96)) + MulDiv(8, dpi, 96);
    g_nSummaryHeight = tmSmall.tmHeight + MulDiv(12, dpi, 96);
    g_nPromptHeight  = tm.tmHeight + tmSmall.tmHeight + MulDiv(16, dpi, 96);
    SendMessage(g_hwndList, LB_SETITEMHEIGHT, 0, g_nRowHeight);

    SidebarColours(&back, &dim, &text);

    if (g_hbrBack)
        DeleteObject(g_hbrBack);

    g_hbrBack = CreateSolidBrush(back);

    bars.crTrack        = back;
    bars.crThumb        = dim;
    bars.crThumbHot     = text;
    bars.crThumbPressed = text;
    OverSB_SetColors(g_hwndList, &bars);

    GetClientRect(g_hwndResults, &rect);
    SendMessage(g_hwndResults, WM_SIZE, 0, MAKELPARAM(rect.right, rect.bottom));
    RedrawWindow(g_hwndResults, 0, 0, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

static void CreateResults(void)
{
    WNDCLASSEX wc = {sizeof(wc)};

    wc.lpfnWndProc   = ResultsProc;
    wc.hInstance     = GetModuleHandle(0);
    wc.hCursor       = LoadCursor(0, IDC_ARROW);
    wc.lpszClassName = RESULTS_CLASS;
    RegisterClassEx(&wc);

    wc.lpfnWndProc   = BoxProc;
    wc.lpszClassName = RESULTSBOX_CLASS;
    RegisterClassEx(&wc);

    g_hwndResults = CreateWindowEx(0, RESULTS_CLASS, 0, WS_CHILD | WS_CLIPCHILDREN, 0, 0, 0, 0, g_hwndMain, 0,
                                   GetModuleHandle(0), 0);
    g_hwndBox     = CreateWindowEx(0, RESULTSBOX_CLASS, 0, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, 0, 0,
                                   g_hwndResults, 0, GetModuleHandle(0), 0);
    g_hwndList    = CreateWindowEx(0, WC_LISTBOX, 0,
                                   WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | LBS_OWNERDRAWFIXED |
                                       LBS_NOINTEGRALHEIGHT | LBS_NOTIFY,
                                   0, 0, 0, 0, g_hwndBox, (HMENU)1, GetModuleHandle(0), 0);

    // an overlay scrollbar in place of its own, which the box cuts off
    OverSB_AttachControl(g_hwndList);
    FindInFilesThemeChanged();
}

//
//	The bar: the boxes, rounded as the search bar's, with what goes in them
//	while they're empty
//
static void SetEditPadding(HWND hwndEdit)
{
    RECT       rect;
    HDC        hdc;
    HFONT      old;
    TEXTMETRIC tm;
    int        y;

    GetClientRect(hwndEdit, &rect);
    hdc = GetDC(hwndEdit);
    old = SelectObject(hdc, (HFONT)SendMessage(hwndEdit, WM_GETFONT, 0, 0));
    GetTextMetrics(hdc, &tm);
    SelectObject(hdc, old);
    ReleaseDC(hwndEdit, hdc);

    y = max(0, (rect.bottom - rect.top - tm.tmHeight) / 2);

    rect.left   += FIF_EDIT_PADX;
    rect.right  -= FIF_EDIT_PADX;
    rect.top     = y;
    rect.bottom  = y + tm.tmHeight + 1;

    SendMessage(hwndEdit, EM_SETRECTNP, 0, (LPARAM)&rect);
    InvalidateRect(hwndEdit, 0, TRUE);
}

static void PaintEdit(HWND hwndEdit, HDC hdc)
{
    const TCHAR *hint =
        GetDlgCtrlID(hwndEdit) == IDC_FIF_PATTERNS ? _T("Files to include, e.g. *.c, !build/") : _T("Find in Files");
    RECT     rect;
    HFONT    old;
    HRGN     corners;
    HRGN     rounded;
    COLORREF border = GetFocus() == hwndEdit ? GetSysColor(COLOR_HIGHLIGHT)
                                             : Blend(GetSysColor(COLOR_WINDOW), GetSysColor(COLOR_3DSHADOW), 65);
    int      radius = CornerRadius();
    int      saved  = SaveDC(hdc);

    // the edit fills its rectangle: clear outside the rounded outline
    GetClientRect(hwndEdit, &rect);
    corners = CreateRectRgnIndirect(&rect);
    rounded = CreateRoundRectRgn(rect.left, rect.top, rect.right, rect.bottom, radius * 2, radius * 2);
    CombineRgn(corners, corners, rounded, RGN_DIFF);
    FillRgn(hdc, corners, GetSysColorBrush(COLOR_BTNFACE));
    DeleteObject(rounded);
    DeleteObject(corners);

    if (GetWindowTextLength(hwndEdit) == 0)
    {
        SendMessage(hwndEdit, EM_GETRECT, 0, (LPARAM)&rect);
        old = SelectObject(hdc, (HFONT)SendMessage(hwndEdit, WM_GETFONT, 0, 0));
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, GetSysColor(COLOR_GRAYTEXT));
        DrawText(hdc, hint, -1, &rect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(hdc, old);
    }

    GetClientRect(hwndEdit, &rect);
    SelectObject(hdc, GetStockObject(NULL_BRUSH));
    SelectObject(hdc, GetStockObject(DC_PEN));
    SetDCPenColor(hdc, border);
    RoundRect(hdc, rect.left, rect.top, rect.right, rect.bottom, radius * 2, radius * 2);
    RestoreDC(hdc, saved);
}

static LRESULT CALLBACK EditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    LRESULT retval;
    HDC     hdc;
    int     saved;

    switch (msg)
    {
    case WM_PAINT:
        retval = CallWindowProc(g_OldEditProc, hwnd, msg, wParam, lParam);
        hdc    = GetDC(hwnd);
        PaintEdit(hwnd, hdc);
        ReleaseDC(hwnd, hdc);
        return retval;

    case WM_PRINTCLIENT:
        saved  = SaveDC((HDC)wParam);
        retval = CallWindowProc(g_OldEditProc, hwnd, msg, wParam, lParam);
        RestoreDC((HDC)wParam, saved);
        PaintEdit(hwnd, (HDC)wParam);
        return retval;

    case WM_SIZE:
        retval = CallWindowProc(g_OldEditProc, hwnd, msg, wParam, lParam);
        SetEditPadding(hwnd);
        return retval;

    case WM_KEYDOWN:
        switch (wParam)
        {
        case VK_ESCAPE:
            HideFindInFiles();
            return 0;

        // Enter the next match, Shift+Enter the previous
        case VK_RETURN:
            SearchNowAndStep(GetKeyState(VK_SHIFT) < 0);
            return 0;

        case VK_DOWN:
            SearchNowAndStep(FALSE);
            return 0;

        case VK_UP:
            SearchNowAndStep(TRUE);
            return 0;
        }

        break;

    // one line: no line breaks
    case WM_CHAR:
        if (wParam == VK_RETURN || wParam == _T('\n'))
            return 0;

        break;

    // Alt+C, Alt+W and Alt+R, as GTK's: only while the bar has the focus, so
    // the menu bar keeps its Alt keys elsewhere
    case WM_SYSKEYDOWN:
        if (wParam == 'C' || wParam == 'W' || wParam == 'R')
        {
            ToggleOption(wParam == 'C' ? IDM_FIF_MATCHCASE : wParam == 'W' ? IDM_FIF_WHOLEWORD : IDM_FIF_REGEX);
            return 0;
        }

        break;

    case WM_SYSCHAR:
        if (_totlower((TCHAR)wParam) == 'c' || _totlower((TCHAR)wParam) == 'w')
            return 0;

        break;

    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        retval = CallWindowProc(g_OldEditProc, hwnd, msg, wParam, lParam);
        InvalidateRect(hwnd, 0, TRUE);
        return retval;
    }

    return CallWindowProc(g_OldEditProc, hwnd, msg, wParam, lParam);
}

static void InitEdit(HWND hwndEdit, HFONT font)
{
    g_OldEditProc = (WNDPROC)SetWindowLongPtr(hwndEdit, GWLP_WNDPROC, (LONG_PTR)EditProc);

    // the edit itself, without its themed frame
    SetWindowTheme(hwndEdit, L"", L"");
    SetWindowLongPtr(hwndEdit, GWL_STYLE, GetWindowLongPtr(hwndEdit, GWL_STYLE) & ~WS_BORDER);
    SetWindowLongPtr(hwndEdit, GWL_EXSTYLE, GetWindowLongPtr(hwndEdit, GWL_EXSTYLE) & ~WS_EX_CLIENTEDGE);
    SetWindowPos(hwndEdit, 0, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessage(hwndEdit, WM_SETFONT, (WPARAM)font, TRUE);
    SetEditPadding(hwndEdit);
}

// A toolbar of the search bar's icons, as the search bar's
static HWND CreateToolbar(HWND hwnd, UINT id, TBBUTTON *buttons, int count, int buttonWidth)
{
    TBBUTTONINFO info = {sizeof(info), TBIF_SIZE};
    HWND         hwndTB;
    int          i;

    hwndTB = CreateWindowEx(0, TOOLBARCLASSNAME, 0,
                            WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBSTYLE_FLAT | TBSTYLE_TOOLTIPS | CCS_NOPARENTALIGN |
                                CCS_NORESIZE | CCS_NODIVIDER,
                            0, 0, 0, 0, hwnd, (HMENU)(UINT_PTR)id, GetModuleHandle(0), 0);

    SendMessage(hwndTB, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    SendMessage(hwndTB, TB_SETIMAGELIST, 0, (LPARAM)g_hImages);
    SendMessage(hwndTB, TB_SETBITMAPSIZE, 0, MAKELPARAM(FIF_ICON_SIZE, FIF_ICON_SIZE));
    SendMessage(hwndTB, TB_SETBUTTONSIZE, 0, MAKELPARAM(buttonWidth, g_nControlHeight));
    SendMessage(hwndTB, TB_ADDBUTTONS, count, (LPARAM)buttons);
    SendMessage(hwndTB, TB_AUTOSIZE, 0, 0);
    SendMessage(hwndTB, TB_SETBUTTONSIZE, 0, MAKELPARAM(buttonWidth, g_nControlHeight));

    info.cx = (WORD)buttonWidth;

    for (i = 0; i < count; i++)
        SendMessage(hwndTB, TB_SETBUTTONINFO, buttons[i].idCommand, (LPARAM)&info);

    return hwndTB;
}

// The width a toolbar's buttons take: to the right of its last one
static int ToolbarWidth(HWND hwndTB)
{
    RECT rect = {0};

    SendMessage(hwndTB, TB_GETITEMRECT, SendMessage(hwndTB, TB_BUTTONCOUNT, 0, 0) - 1, (LPARAM)&rect);
    return rect.right;
}

//
//	The first row: the options, the text, Previous and Next, and the close
//	button at the right; the files to include below the text
//
static void LayoutControls(HWND hwnd)
{
    RECT rect;
    int  padx = Scale(FIF_PADX);
    int  gap  = Scale(FIF_GAP);
    int  x    = padx;
    int  y;
    int  y2;
    int  editWidth;
    int  findWidth;

    // not yet made
    if (g_hwndCloseTB == 0)
        return;

    GetClientRect(hwnd, &rect);
    y         = (rect.bottom - g_nControlHeight * 2 - Scale(FIF_ROW_GAP)) / 2;
    y2        = y + g_nControlHeight + Scale(FIF_ROW_GAP);
    findWidth = ToolbarWidth(g_hwndFindTB);

    MoveWindow(g_hwndOptionsTB, x, y, g_nButtonWidth, g_nControlHeight, TRUE);
    x += g_nButtonWidth + gap;

    editWidth = rect.right - x - Scale(FIF_TOOLBAR_GAP) - findWidth - padx * 2 - g_nButtonWidth;
    editWidth = max(40, min(g_nEditWidth, editWidth));

    MoveWindow(GetDlgItem(hwnd, IDC_FIF_TEXT), x, y, editWidth, g_nControlHeight, TRUE);
    MoveWindow(GetDlgItem(hwnd, IDC_FIF_PATTERNS), x, y2, editWidth, g_nControlHeight, TRUE);
    x += editWidth + Scale(FIF_TOOLBAR_GAP);

    MoveWindow(g_hwndFindTB, x, y, findWidth, g_nControlHeight, TRUE);
    MoveWindow(g_hwndCloseTB, rect.right - padx - g_nButtonWidth, y, g_nButtonWidth, g_nControlHeight, TRUE);

    RedrawWindow(hwnd, 0, 0, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

// The bar's background, a line along the top and a light one along the bottom, as the search bar's
static void PaintBar(HWND hwnd)
{
    PAINTSTRUCT ps;
    RECT        rect;
    HDC         hdc = BeginPaint(hwnd, &ps);

    GetClientRect(hwnd, &rect);
    FillRect(hdc, &rect, GetSysColorBrush(COLOR_BTNFACE));

    rect.bottom = rect.top + 1;
    FillRect(hdc, &rect, GetSysColorBrush(COLOR_3DSHADOW));

    GetClientRect(hwnd, &rect);
    rect.top = rect.bottom - 1;
    FillRect(hdc, &rect, GetSysColorBrush(COLOR_3DHILIGHT));

    EndPaint(hwnd, &ps);
}

// The options button shows when they aren't as at first: the search bar's too
static void ShowOptionsState(void)
{
    BOOL on = ChromeEnabled() && (g_fSearchMatchCase || g_fSearchWholeWord || !g_fSearchRegex);

    SendMessage(g_hwndOptionsTB, TB_SETSTATE, IDC_FIF_OPTIONS,
                MAKELONG(TBSTATE_ENABLED | (on ? TBSTATE_CHECKED : 0), 0));
}

// Match case, Match whole word or Regular expressions: from the options menu,
// or Alt+C, Alt+W and Alt+R
static void ToggleOption(UINT cmd)
{
    if (cmd == IDM_FIF_MATCHCASE)
        g_fSearchMatchCase = !g_fSearchMatchCase;
    else if (cmd == IDM_FIF_WHOLEWORD)
        g_fSearchWholeWord = !g_fSearchWholeWord;
    else
        g_fSearchRegex = !g_fSearchRegex;

    SaveRegSettings();
    ShowOptionsState();
    Search();
}

// Match case and Match whole word, the search bar's own
static void ShowOptionsMenu(HWND hwnd)
{
    HMENU menu = CreatePopupMenu();
    RECT  rect;
    UINT  cmd;

    if (menu == 0)
        return;

    AppendMenu(menu, MF_STRING | (g_fSearchMatchCase ? MF_CHECKED : 0), IDM_FIF_MATCHCASE, _T("Match &Case\tAlt+C"));
    AppendMenu(menu, MF_STRING | (g_fSearchWholeWord ? MF_CHECKED : 0), IDM_FIF_WHOLEWORD, _T("Match &Whole Word\tAlt+W"));
    AppendMenu(menu, MF_STRING | (g_fSearchRegex ? MF_CHECKED : 0), IDM_FIF_REGEX, _T("&Regular Expressions\tAlt+R"));

    GetWindowRect(g_hwndOptionsTB, &rect);
    cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, rect.left, rect.bottom, 0, hwnd, 0);
    DestroyMenu(menu);

    if (cmd == IDM_FIF_MATCHCASE || cmd == IDM_FIF_WHOLEWORD || cmd == IDM_FIF_REGEX)
        ToggleOption(cmd);
}

static INT_PTR CALLBACK BarProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    TBBUTTON   options[] = {{FIF_ICON_MENU, IDC_FIF_OPTIONS, TBSTATE_ENABLED, BTNS_BUTTON, {0}, 0, 0}};
    TBBUTTON   find[]    = {{FIF_ICON_PREVIOUS, IDC_FIF_PREVIOUS, TBSTATE_ENABLED, BTNS_BUTTON, {0}, 0, 0},
                            {FIF_ICON_NEXT, IDC_FIF_NEXT, TBSTATE_ENABLED, BTNS_BUTTON, {0}, 0, 0}};
    TBBUTTON   close[]   = {{FIF_ICON_CLOSE, IDCANCEL, TBSTATE_ENABLED, BTNS_BUTTON, {0}, 0, 0}};
    SEARCHING *searching;
    RECT       rect;
    HFONT      font;

    switch (msg)
    {
    case WM_INITDIALOG:
        EnableDialogTheme(hwnd);
        g_hwndBar = hwnd;

        GetWindowRect(GetDlgItem(hwnd, IDC_FIF_TEXT), &rect);
        g_nControlHeight = rect.bottom - rect.top;
        g_nEditWidth     = rect.right - rect.left;

        GetWindowRect(GetDlgItem(hwnd, IDC_FIF_OPTIONS), &rect);
        g_nButtonWidth = rect.right - rect.left;

        DestroyWindow(GetDlgItem(hwnd, IDC_FIF_OPTIONS));
        DestroyWindow(GetDlgItem(hwnd, IDC_FIF_PREVIOUS));
        DestroyWindow(GetDlgItem(hwnd, IDC_FIF_NEXT));
        DestroyWindow(GetDlgItem(hwnd, IDCANCEL));

        g_hImages = ImageList_LoadImage(g_hResourceModule, MAKEINTRESOURCE(IDB_SEARCHBAR_BUTTONS), FIF_ICON_SIZE, 0,
                                        RGB(255, 0, 255), IMAGE_BITMAP, LR_CREATEDIBSECTION | LR_LOADTRANSPARENT);

        g_hwndOptionsTB = CreateToolbar(hwnd, IDC_FIF_OPTIONS, options, 1, g_nButtonWidth);
        g_hwndFindTB    = CreateToolbar(hwnd, IDC_FIF_PREVIOUS, find, 2, g_nControlHeight);
        g_hwndCloseTB   = CreateToolbar(hwnd, IDCANCEL, close, 1, g_nButtonWidth);

        // the matches, for the folder panel
        CreateResults();

        font = StatusBarFont();

        if (font == 0)
            font = (HFONT)SendMessage(hwnd, WM_GETFONT, 0, 0);

        InitEdit(GetDlgItem(hwnd, IDC_FIF_TEXT), font);
        InitEdit(GetDlgItem(hwnd, IDC_FIF_PATTERNS), font);
        return TRUE;

    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        // a search once the typing pauses
        case IDC_FIF_TEXT:
        case IDC_FIF_PATTERNS:
            if (HIWORD(wParam) == EN_CHANGE)
                SetTimer(hwnd, TYPING_TIMER, FIF_TYPING_MS, 0);

            return TRUE;

        case IDC_FIF_OPTIONS:
            ShowOptionsMenu(hwnd);
            return TRUE;

        case IDC_FIF_PREVIOUS:
            SearchNowAndStep(TRUE);
            return TRUE;

        case IDC_FIF_NEXT:
            SearchNowAndStep(FALSE);
            return TRUE;

        case IDCANCEL:
            HideFindInFiles();
            return TRUE;
        }

        return FALSE;

    case WM_NOTIFY:
        if (((NMHDR *)lParam)->code == TBN_GETINFOTIP)
        {
            NMTBGETINFOTIP *tip = (NMTBGETINFOTIP *)lParam;

            switch (tip->iItem)
            {
            case IDC_FIF_OPTIONS:
                lstrcpyn(tip->pszText, _T("Search options"), tip->cchTextMax);
                return TRUE;

            case IDC_FIF_PREVIOUS:
                lstrcpyn(tip->pszText, _T("Previous match"), tip->cchTextMax);
                return TRUE;

            case IDC_FIF_NEXT:
                lstrcpyn(tip->pszText, _T("Next match"), tip->cchTextMax);
                return TRUE;

            case IDCANCEL:
                lstrcpyn(tip->pszText, _T("Close"), tip->cchTextMax);
                return TRUE;
            }
        }

        return FALSE;

    case WM_TIMER:
        if (wParam == TYPING_TIMER)
            Search();
        else if (wParam == JUMP_TIMER && g_fJumping)
            Jump();

        return TRUE;

    // a search done: its matches, if it's the one wanted
    case WM_FIF_FOUND:
        searching = (SEARCHING *)wParam;

        if (searching == g_pSearching)
        {
            g_pSearching = 0;

            if (g_pFound)
                filesearch_free(g_pFound);

            g_pFound   = (FileSearch *)lParam;
            g_nCurrent = -1;
            ListMatches();

            if (g_fStepping)
                Step(FALSE);
        }
        else if (lParam)
        {
            filesearch_free((FileSearch *)lParam);
        }

        HeapFree(GetProcessHeap(), 0, searching);
        return TRUE;

    case WM_ERASEBKGND:
        return TRUE;

    case WM_PAINT:
        PaintBar(hwnd);
        return TRUE;

    case WM_SIZE:
        LayoutControls(hwnd);
        return TRUE;
    }

    return FALSE;
}

//
//	Ctrl+Shift+F, Edit > Find in Files or the folder panel's menu: the bar,
//	in the search bar's place, and the matches in the panel's. Without a
//	folder open there's nothing to search, as in the GTK app.
//
void ShowFindInFiles(HWND hwndMain)
{
    HWND hwndEdit;
    RECT rect;

    if (g_szSidebarFolder[0] == 0)
        return;

    if (g_hwndBar == 0)
    {
        CreateDialog(g_hResourceModule, MAKEINTRESOURCE(IDD_FINDFILESBAR), hwndMain, BarProc);

        if (g_hwndBar == 0)
            return;

        GetWindowRect(g_hwndBar, &rect);
        g_nBarHeight = rect.bottom - rect.top;
        ChromeSearchBar(g_hwndBar);
    }

    // one bar at a time
    HideSearchBar();
    HideGotoBar();

    if (!BarIsOpen())
    {
        g_fHidPanel = !SidebarIsVisible();

        if (g_fHidPanel)
            SidebarCommand(hwndMain, IDM_VIEW_FOLDERPANEL);

        SidebarShowResults(g_hwndResults);
        ShowWindow(g_hwndBar, SW_SHOW);
        SendMessage(hwndMain, WM_SIZE, 0, 0);

        // the files may have changed since, and the options with the search bar
        ShowOptionsState();
        Search();
    }

    hwndEdit = GetDlgItem(g_hwndBar, IDC_FIF_TEXT);
    SetFocus(hwndEdit);
    SendMessage(hwndEdit, EM_SETSEL, 0, -1);
}

// Closed: the tree back in the panel, and the panel hidden again if it was
void HideFindInFiles(void)
{
    if (!BarIsOpen())
        return;

    KillTimer(g_hwndBar, TYPING_TIMER);
    KillTimer(g_hwndBar, JUMP_TIMER);
    StopSearching();
    g_fJumping  = FALSE;
    g_fStepping = FALSE;

    ShowWindow(g_hwndBar, SW_HIDE);
    SidebarShowResults(0);
    TextView_ShowMatches(g_hwndTextView, 0, FALSE);

    if (g_fHidPanel && SidebarIsVisible())
        SidebarCommand(GetParent(g_hwndBar), IDM_VIEW_FOLDERPANEL);

    g_fHidPanel = FALSE;
    SendMessage(GetParent(g_hwndBar), WM_SIZE, 0, 0);
    SetFocus(g_hwndTextView);
}

//
//	In the main window's WM_SIZE: the bar along the bottom of the room given,
//	returning the height it takes
//
int FindInFilesLayout(HDWP hdwp, int width, int bottom)
{
    if (!BarIsOpen())
        return 0;

    DeferWindowPos(hdwp, g_hwndBar, 0, 0, bottom - g_nBarHeight, width, g_nBarHeight, SWP_SHOWWINDOW);
    return g_nBarHeight;
}

// In the message loop: Tab and the dialog keys in the bar
BOOL FindInFilesMessage(MSG *msg)
{
    return BarIsOpen() && IsDialogMessage(g_hwndBar, msg);
}
