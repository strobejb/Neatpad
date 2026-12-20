// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	GotoFile.c
//
//	Go to File (Ctrl+P): the folder's files, found by part of their names, as
//	FileFinder matches them, as the GTK app's. A popup over the top of the
//	text, as VS Code's Quick Open: a box to type in, and the best matches
//	below it, the letters that matched in bold and the files .gitignore
//	lists last and dimmed. The folder is read afresh, in a thread, each time
//	it's shown. Up and Down choose, Enter or a click opens the file here,
//	after asking about unsaved changes, and Escape or a click elsewhere closes.
//
#define STRICT

#include <windows.h>
#include <tchar.h>
#include <commctrl.h>
#include "../../TextView/TextView.h"
#include "../../FileSearch/FileFinder.h"
#include "Neatpad.h"
#include "resource.h"
#include "chrome/Chrome.h"

// the palette's colours, with the chrome
#define GetSysColor ChromeSysColour
#define GetSysColorBrush ChromeSysColourBrush

#define GOTOFILE_CLASS _T("NeatpadGotoFile")
#define GOTOFILE_SHOWN 50      // the most matches listed
#define GOTOFILE_FILES 200000  // the most files read
#define GOTOFILE_ROWS 10       // the most rows seen at once
#define GOTOFILE_WIDTH 560     // in logical pixels, at most
#define GOTOFILE_PAD 8         // round the box, and the list's rows
#define GOTOFILE_BOX_HEIGHT 32 // the box to type in
#define GOTOFILE_TOP 8         // below the top of the text

// the reading thread is done: wParam is its READING, lParam the FileList
#define WM_GOTOFILE_READ (WM_APP + 1)

#define IDC_GOTOFILE_EDIT 1
#define IDC_GOTOFILE_LIST 2

// What a thread reads. The main thread frees it once the files arrive.
typedef struct
{
    char         folder[MAX_PATH * 3];
    int          hidden;
    volatile int stop;
} READING;

static HWND      g_hwndGotoFile;
static HWND      g_hwndEdit;
static HWND      g_hwndList;
static WNDPROC   g_OldEditProc;
static WNDPROC   g_OldListProc;
static HFONT     g_hFont;
static HFONT     g_hBoldFont;
static HFONT     g_hSmallFont;
static UINT      g_nFontDpi;
static int       g_nRowHeight;
static TCHAR     g_szFolder[MAX_PATH]; // the folder whose files these are
static FileList *g_pFiles;             // once they're read
static READING  *g_pReading;           // reading them now
static size_t    g_best[GOTOFILE_SHOWN];
static size_t    g_nBest;

static int Scale(int value)
{
    return MulDiv(value, GetDpiForWindow(g_hwndGotoFile ? g_hwndGotoFile : g_hwndMain), 96);
}

static COLORREF Blend(COLORREF a, COLORREF b, int amount)
{
    return RGB((GetRValue(a) * (100 - amount) + GetRValue(b) * amount) / 100,
               (GetGValue(a) * (100 - amount) + GetGValue(b) * amount) / 100,
               (GetBValue(a) * (100 - amount) + GetBValue(b) * amount) / 100);
}

//
//	The fonts: Windows' message font at the window's DPI, bold for the letters
//	that matched, and smaller for the folders
//
static void MakeFonts(void)
{
    NONCLIENTMETRICS ncm = {sizeof(ncm)};
    UINT             dpi = GetDpiForWindow(g_hwndMain);
    LOGFONT          lf;
    HDC              hdc;
    HFONT            old;
    TEXTMETRIC       tm;
    TEXTMETRIC       tmSmall;

    if (g_hFont && g_nFontDpi == dpi)
        return;

    if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, dpi))
        return;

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
    g_nFontDpi   = dpi;

    // a row: the name, the folder below it, and some room round them
    hdc = GetDC(0);
    old = SelectObject(hdc, g_hFont);
    GetTextMetrics(hdc, &tm);
    SelectObject(hdc, g_hSmallFont);
    GetTextMetrics(hdc, &tmSmall);
    SelectObject(hdc, old);
    ReleaseDC(0, hdc);

    g_nRowHeight = tm.tmHeight + tmSmall.tmHeight + MulDiv(10, dpi, 96);
}

//
//	The folder's files, read in a thread
//
static DWORD WINAPI ReadThread(void *param)
{
    READING  *reading = param;
    FileList *files   = filelist_read(reading->folder, reading->hidden, &reading->stop, GOTOFILE_FILES);

    // the window's gone with Neatpad: nothing to give them to
    if (!PostMessage(g_hwndGotoFile, WM_GOTOFILE_READ, (WPARAM)reading, (LPARAM)files))
    {
        if (files)
            filelist_free(files);

        HeapFree(GetProcessHeap(), 0, reading);
    }

    return 0;
}

static void StartReading(void)
{
    READING *reading = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(READING));
    HANDLE   thread;

    if (reading == 0 || !Utf8FromPath(g_szFolder, reading->folder, sizeof(reading->folder)))
    {
        if (reading)
            HeapFree(GetProcessHeap(), 0, reading);

        return;
    }

    reading->hidden = g_fSidebarHidden;

    // a reading still going is no longer wanted
    if (g_pReading)
        g_pReading->stop = 1;

    g_pReading = reading;
    thread     = CreateThread(0, 0, ReadThread, reading, 0, 0);

    if (thread)
        CloseHandle(thread);
    else
        g_pReading = 0;
}

//
//	The best matches for what's typed, the best chosen, and the popup as
//	high as they need
//
static void ListMatches(void)
{
    char   typed[1024];
    TCHAR  text[340];
    RECT   rect;
    int    rows;
    size_t i;

    GetWindowText(g_hwndEdit, text, ARRAYSIZE(text));

    if (!Utf8FromText(text, typed, sizeof(typed)))
        typed[0] = 0;

    g_nBest = g_pFiles ? filelist_match(g_pFiles, typed, g_best, GOTOFILE_SHOWN) : 0;

    SendMessage(g_hwndList, WM_SETREDRAW, FALSE, 0);
    SendMessage(g_hwndList, LB_RESETCONTENT, 0, 0);

    for (i = 0; i < g_nBest; i++)
        SendMessage(g_hwndList, LB_ADDSTRING, 0, (LPARAM)i);

    SendMessage(g_hwndList, LB_SETCURSEL, 0, 0);
    SendMessage(g_hwndList, WM_SETREDRAW, TRUE, 0);

    // one row at least, to say why there's nothing
    rows = (int)min(max(g_nBest, 1), GOTOFILE_ROWS);
    GetWindowRect(g_hwndGotoFile, &rect);
    SetWindowPos(g_hwndGotoFile, 0, 0, 0, rect.right - rect.left,
                 Scale(GOTOFILE_PAD * 2 + GOTOFILE_BOX_HEIGHT) + rows * g_nRowHeight + Scale(GOTOFILE_PAD) + 2,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(g_hwndList, 0, TRUE);
    InvalidateRect(g_hwndGotoFile, 0, TRUE);
}

//
//	Close the popup, and give the main window its look back
//
static void CloseGotoFile(BOOL focusText)
{
    if (g_pReading)
    {
        g_pReading->stop = 1;
        g_pReading       = 0;
    }

    if (!IsWindowVisible(g_hwndGotoFile))
        return;

    ShowWindow(g_hwndGotoFile, SW_HIDE);

    if (focusText)
        SetFocus(g_hwndTextView);
}

static void OpenSelected(void)
{
    int    index = (int)SendMessage(g_hwndList, LB_GETCURSEL, 0, 0);
    TCHAR  relative[MAX_PATH];
    TCHAR  path[MAX_PATH];
    TCHAR *c;

    if (index < 0 || (size_t)index >= g_nBest || g_pFiles == 0)
        return;

    if (!PathFromUtf8(filelist_path(g_pFiles, g_best[index]), relative, MAX_PATH))
        return;

    for (c = relative; *c; c++)
    {
        if (*c == '/')
            *c = '\\';
    }

    if (lstrlen(g_szFolder) + 1 + lstrlen(relative) >= MAX_PATH)
        return;

    lstrcpy(path, g_szFolder);

    if (path[0] && path[lstrlen(path) - 1] != '\\')
        lstrcat(path, _T("\\"));

    lstrcat(path, relative);

    CloseGotoFile(TRUE);

    if (QuerySaveChanges(g_hwndMain) && NeatpadOpenFile(g_hwndMain, path))
        SetFocus(g_hwndTextView);
}

//
//	A row: the file's name, the letters that matched in bold, and its folder
//	below it, dimmer; a file .gitignore lists dimmer still
//
static void DrawRun(HDC hdc, const char *utf8, size_t length, int *x, int y)
{
    char  run[MAX_PATH * 3];
    TCHAR text[MAX_PATH];
    SIZE  size;

    length = min(length, sizeof(run) - 1);
    memcpy(run, utf8, length);
    run[length] = 0;

    if (!TextFromUtf8(run, text, MAX_PATH))
        return;

    TextOut(hdc, *x, y, text, lstrlen(text));
    GetTextExtentPoint32(hdc, text, lstrlen(text), &size);
    *x += size.cx;
}

static void DrawRow(DRAWITEMSTRUCT *dis)
{
    HDC            hdc  = dis->hDC;
    RECT           rect = dis->rcItem;
    COLORREF       back = GetSysColor(COLOR_BTNFACE);
    COLORREF       text = GetSysColor(COLOR_WINDOWTEXT);
    COLORREF       dim  = GetSysColor(COLOR_GRAYTEXT);
    const char    *path;
    const char    *slash;
    const char    *name;
    unsigned char *matched;
    char           typed[1024];
    TCHAR          typedText[340];
    TCHAR          folder[MAX_PATH];
    TCHAR         *c;
    size_t         length;
    int            x;
    int            y;
    int            radius = Scale(6);
    BOOL           ignored;

    SetDCBrushColor(hdc, back);
    FillRect(hdc, &rect, GetStockObject(DC_BRUSH));

    if (dis->itemID == (UINT)-1 || dis->itemData >= g_nBest || g_pFiles == 0)
        return;

    path    = filelist_path(g_pFiles, g_best[dis->itemData]);
    ignored = filelist_ignored(g_pFiles, g_best[dis->itemData]);
    slash   = strrchr(path, '/');
    name    = slash ? slash + 1 : path;
    length  = strlen(path);

    // the chosen row, as the folder panel's
    if (dis->itemState & ODS_SELECTED)
    {
        RECT fill = rect;

        InflateRect(&fill, -Scale(GOTOFILE_PAD) / 2, -1);
        SelectObject(hdc, GetStockObject(DC_PEN));
        SelectObject(hdc, GetStockObject(DC_BRUSH));
        SetDCPenColor(hdc, Blend(back, text, 12));
        SetDCBrushColor(hdc, Blend(back, text, 12));
        RoundRect(hdc, fill.left, fill.top, fill.right, fill.bottom, radius * 2, radius * 2);
    }

    if (ignored)
    {
        text = Blend(text, back, 45);
        dim  = Blend(dim, back, 35);
    }

    GetWindowText(g_hwndEdit, typedText, ARRAYSIZE(typedText));

    if (!Utf8FromText(typedText, typed, sizeof(typed)))
        typed[0] = 0;

    matched = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, length + 1);

    if (matched)
        filelist_score(typed, path, matched);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, text);

    // the name, in runs of matched and unmatched letters
    x = rect.left + Scale(GOTOFILE_PAD) + Scale(6);
    y = rect.top + Scale(5);

    while (*name)
    {
        BOOL        bold = matched && matched[name - path] != 0;
        const char *end  = name;

        while (*end && (matched && matched[end - path] != 0) == bold)
            end++;

        // whole characters only: a run ends where a character starts
        while (*end && (*end & 0xC0) == 0x80)
            end++;

        SelectObject(hdc, bold ? g_hBoldFont : g_hFont);
        DrawRun(hdc, name, end - name, &x, y);
        name = end;
    }

    // the folder, as Windows writes paths
    if (slash && slash > path)
    {
        RECT       line = rect;
        TEXTMETRIC tm;
        char       where[MAX_PATH * 3];
        size_t     n = min((size_t)(slash - path), sizeof(where) - 1);

        memcpy(where, path, n);
        where[n] = 0;

        if (TextFromUtf8(where, folder, MAX_PATH))
        {
            for (c = folder; *c; c++)
            {
                if (*c == '/')
                    *c = '\\';
            }

            SelectObject(hdc, g_hFont);
            GetTextMetrics(hdc, &tm);
            SelectObject(hdc, g_hSmallFont);
            SetTextColor(hdc, dim);
            line.left  = rect.left + Scale(GOTOFILE_PAD) + Scale(6);
            line.right = rect.right - Scale(GOTOFILE_PAD);
            line.top   = y + tm.tmHeight + Scale(1);
            DrawText(hdc, folder, -1, &line, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_PATH_ELLIPSIS);
        }
    }

    if (matched)
        HeapFree(GetProcessHeap(), 0, matched);
}

// With nothing to list, why
static void PaintEmptyList(HWND hwnd, HDC hdc)
{
    RECT rect;

    if (g_nBest > 0)
        return;

    GetClientRect(hwnd, &rect);
    rect.left += Scale(GOTOFILE_PAD) + Scale(6);
    SelectObject(hdc, g_hFont);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, GetSysColor(COLOR_GRAYTEXT));
    DrawText(hdc, g_pFiles ? _T("No files match") : _T("Reading the folder\x2026"), -1, &rect,
             DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

static void MoveSelection(int by)
{
    int count = (int)SendMessage(g_hwndList, LB_GETCOUNT, 0, 0);
    int index = (int)SendMessage(g_hwndList, LB_GETCURSEL, 0, 0) + by;

    if (count == 0)
        return;

    index = max(0, min(index, count - 1));
    SendMessage(g_hwndList, LB_SETCURSEL, index, 0);
}

// The box keeps the keys: Up and Down choose a match while the typing goes on
static LRESULT CALLBACK EditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_GETDLGCODE:
        return DLGC_WANTALLKEYS | CallWindowProc(g_OldEditProc, hwnd, msg, wParam, lParam);

    case WM_KEYDOWN:
        switch (wParam)
        {
        case VK_DOWN:
            MoveSelection(1);
            return 0;

        case VK_UP:
            MoveSelection(-1);
            return 0;

        case VK_NEXT:
            MoveSelection(GOTOFILE_ROWS);
            return 0;

        case VK_PRIOR:
            MoveSelection(-GOTOFILE_ROWS);
            return 0;

        case VK_RETURN:
            OpenSelected();
            return 0;

        case VK_ESCAPE:
            CloseGotoFile(TRUE);
            return 0;
        }

        break;

    case WM_CHAR:
        if (wParam == VK_RETURN || wParam == VK_ESCAPE || wParam == '\n')
            return 0;

        break;

    case WM_MOUSEWHEEL:
        return SendMessage(g_hwndList, msg, wParam, lParam);
    }

    return CallWindowProc(g_OldEditProc, hwnd, msg, wParam, lParam);
}

// The list has no scrollbar: the wheel scrolls it, and the keys in the box choose
static LRESULT CALLBACK ListProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    PAINTSTRUCT ps;
    LRESULT     result;
    int         top;

    switch (msg)
    {
    case WM_MOUSEWHEEL:
        top = (int)SendMessage(hwnd, LB_GETTOPINDEX, 0, 0) - GET_WHEEL_DELTA_WPARAM(wParam) / WHEEL_DELTA * 3;
        SendMessage(hwnd, LB_SETTOPINDEX, max(top, 0), 0);
        return 0;

    // a click opens the file it's on
    case WM_LBUTTONUP:
        result = CallWindowProc(g_OldListProc, hwnd, msg, wParam, lParam);
        OpenSelected();
        return result;

    case WM_PAINT:
        if (g_nBest == 0)
        {
            HDC  hdc = BeginPaint(hwnd, &ps);
            RECT rect;

            GetClientRect(hwnd, &rect);
            FillRect(hdc, &rect, GetSysColorBrush(COLOR_BTNFACE));
            PaintEmptyList(hwnd, hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }

        break;

    case WM_ERASEBKGND:
        return 1;
    }

    return CallWindowProc(g_OldListProc, hwnd, msg, wParam, lParam);
}

static void LayoutPopup(HWND hwnd)
{
    RECT       rect;
    int        pad = Scale(GOTOFILE_PAD);
    int        box = Scale(GOTOFILE_BOX_HEIGHT);
    int        textHeight;
    HDC        hdc;
    HFONT      old;
    TEXTMETRIC tm;

    GetClientRect(hwnd, &rect);

    hdc = GetDC(hwnd);
    old = SelectObject(hdc, g_hFont);
    GetTextMetrics(hdc, &tm);
    SelectObject(hdc, old);
    ReleaseDC(hwnd, hdc);
    textHeight = tm.tmHeight;

    // the box's text, inside the rounded field the popup paints
    MoveWindow(g_hwndEdit, pad + Scale(10), pad + (box - textHeight) / 2, rect.right - pad * 2 - Scale(20), textHeight,
               TRUE);
    MoveWindow(g_hwndList, 1, pad * 2 + box, rect.right - 2, max(0, rect.bottom - pad * 3 - box), TRUE);
}

// The popup: a border, and the rounded field round the box
static void PaintPopup(HWND hwnd)
{
    PAINTSTRUCT ps;
    RECT        rect;
    HDC         hdc    = BeginPaint(hwnd, &ps);
    COLORREF    back   = GetSysColor(COLOR_BTNFACE);
    COLORREF    field  = GetSysColor(COLOR_WINDOW);
    COLORREF    border = Blend(back, GetSysColor(COLOR_3DSHADOW), 60);
    int         pad    = Scale(GOTOFILE_PAD);
    int         radius = Scale(6);

    GetClientRect(hwnd, &rect);
    SetDCBrushColor(hdc, back);
    FillRect(hdc, &rect, GetStockObject(DC_BRUSH));

    SelectObject(hdc, GetStockObject(DC_PEN));
    SelectObject(hdc, GetStockObject(NULL_BRUSH));
    SetDCPenColor(hdc, border);
    Rectangle(hdc, rect.left, rect.top, rect.right, rect.bottom);

    SelectObject(hdc, GetStockObject(DC_BRUSH));
    SetDCBrushColor(hdc, field);
    SetDCPenColor(hdc, GetSysColor(COLOR_HIGHLIGHT));
    RoundRect(hdc, pad, pad, rect.right - pad, pad + Scale(GOTOFILE_BOX_HEIGHT), radius * 2, radius * 2);

    EndPaint(hwnd, &ps);
}

static LRESULT CALLBACK GotoFileProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    READING *reading;

    switch (msg)
    {
    case WM_CREATE:
        g_hwndGotoFile = hwnd;
        g_hwndEdit     = CreateWindowEx(0, WC_EDIT, 0, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 0, 0, hwnd,
                                        (HMENU)IDC_GOTOFILE_EDIT, GetModuleHandle(0), 0);
        g_hwndList     = CreateWindowEx(0, WC_LISTBOX, 0,
                                        WS_CHILD | WS_VISIBLE | LBS_OWNERDRAWFIXED | LBS_NOINTEGRALHEIGHT | LBS_NOTIFY, 0,
                                        0, 0, 0, hwnd, (HMENU)IDC_GOTOFILE_LIST, GetModuleHandle(0), 0);
        g_OldEditProc  = (WNDPROC)SetWindowLongPtr(g_hwndEdit, GWLP_WNDPROC, (LONG_PTR)EditProc);
        g_OldListProc  = (WNDPROC)SetWindowLongPtr(g_hwndList, GWLP_WNDPROC, (LONG_PTR)ListProc);
        SendMessage(g_hwndEdit, EM_SETCUEBANNER, TRUE, (LPARAM)L"Go to File");
        return 0;

    case WM_SIZE:
        LayoutPopup(hwnd);
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
        PaintPopup(hwnd);
        return 0;

    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)wParam, GetSysColor(COLOR_WINDOWTEXT));
        SetBkColor((HDC)wParam, GetSysColor(COLOR_WINDOW));
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);

    case WM_MEASUREITEM:
        ((MEASUREITEMSTRUCT *)lParam)->itemHeight = g_nRowHeight;
        return TRUE;

    case WM_DRAWITEM:
        DrawRow((DRAWITEMSTRUCT *)lParam);
        return TRUE;

    case WM_COMMAND:
        if (LOWORD(wParam) == IDC_GOTOFILE_EDIT && HIWORD(wParam) == EN_CHANGE)
            ListMatches();

        return 0;

    case WM_GOTOFILE_READ:
        reading = (READING *)wParam;

        // the reading wanted: its files replace the ones shown
        if (reading == g_pReading && lParam)
        {
            if (g_pFiles)
                filelist_free(g_pFiles);

            g_pFiles   = (FileList *)lParam;
            g_pReading = 0;
            ListMatches();
        }
        else if (lParam)
        {
            filelist_free((FileList *)lParam);
        }

        if (reading == g_pReading)
            g_pReading = 0;

        HeapFree(GetProcessHeap(), 0, reading);
        return 0;

    // a click elsewhere closes it; the main window keeps its active look while it's open
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE)
        {
            CloseGotoFile(FALSE);

            if ((HWND)lParam != g_hwndMain)
                SendMessage(g_hwndMain, WM_NCACTIVATE, FALSE, 0);
        }
        else
        {
            SendMessage(g_hwndMain, WM_NCACTIVATE, TRUE, 0);
        }

        return 0;
    }

    return DefWindowProc(hwnd, msg, wParam, lParam);
}

//
//	Ctrl+P, File > Go to File, or the folder panel's menu. Without a folder
//	open there's nothing to find, as in the GTK app.
//
void ShowGotoFile(HWND hwndMain)
{
    WNDCLASSEX wc = {sizeof(wc)};
    RECT       view;
    int        width;

    if (g_szSidebarFolder[0] == 0)
        return;

    if (g_hwndGotoFile == 0)
    {
        wc.style         = CS_DROPSHADOW;
        wc.lpfnWndProc   = GotoFileProc;
        wc.hInstance     = GetModuleHandle(0);
        wc.hCursor       = LoadCursor(0, IDC_ARROW);
        wc.lpszClassName = GOTOFILE_CLASS;
        RegisterClassEx(&wc);

        CreateWindowEx(WS_EX_TOOLWINDOW, GOTOFILE_CLASS, _T("Go to File"), WS_POPUP | WS_CLIPCHILDREN, 0, 0, 0, 0,
                       hwndMain, 0, GetModuleHandle(0), 0);

        if (g_hwndGotoFile == 0)
            return;
    }

    MakeFonts();
    SendMessage(g_hwndEdit, WM_SETFONT, (WPARAM)g_hFont, FALSE);
    SendMessage(g_hwndList, LB_SETITEMHEIGHT, 0, g_nRowHeight);

    // another folder since: its files aren't these
    if (lstrcmpi(g_szFolder, g_szSidebarFolder) != 0)
    {
        if (g_pFiles)
            filelist_free(g_pFiles);

        g_pFiles = 0;
        lstrcpyn(g_szFolder, g_szSidebarFolder, MAX_PATH);
    }

    StartReading();

    // over the top of the text, in the middle
    GetWindowRect(g_hwndTextView, &view);
    width = min(Scale(GOTOFILE_WIDTH), view.right - view.left - Scale(32));
    width = max(width, Scale(200));

    SetWindowText(g_hwndEdit, _T(""));
    SetWindowPos(g_hwndGotoFile, HWND_TOP, view.left + (view.right - view.left - width) / 2,
                 view.top + Scale(GOTOFILE_TOP), width, 0, SWP_NOACTIVATE);
    ListMatches();
    ShowWindow(g_hwndGotoFile, SW_SHOW);
    SetFocus(g_hwndEdit);
}

// In the message loop: while the popup's open its keys are its own, not the
// main window's shortcuts, so Ctrl+V pastes in its box rather than the text
BOOL GotoFileMessage(MSG *msg)
{
    if (g_hwndGotoFile == 0 || !IsWindowVisible(g_hwndGotoFile))
        return FALSE;

    if (msg->hwnd != g_hwndGotoFile && !IsChild(g_hwndGotoFile, msg->hwnd))
        return FALSE;

    TranslateMessage(msg);
    DispatchMessage(msg);
    return TRUE;
}
