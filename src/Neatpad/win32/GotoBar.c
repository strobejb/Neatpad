// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	GotoBar.c
//
//	Go to Line, a bar where the search bar shows, as the GTK app's: a line
//	number, from 1, gone to with Enter or Go. A line in the indexed part of
//	the file - all of it, for files up to 4 MB - is there at once. One further
//	into a large file can't be gone to until indexing gets there: the bar says
//	so, and its button indexes the file. Escape closes it, back to the text.
//
#define _CRT_SECURE_NO_DEPRECATE
#define STRICT

#include <windows.h>
#include <tchar.h>
#include <stdlib.h>
#include <commctrl.h>
#include <uxtheme.h>
#include "../../TextView/TextView.h"
#include "Neatpad.h"
#include "resource.h"
#include "chrome/Chrome.h"

// the palette's colours, with the chrome
#define GetSysColor ChromeSysColour
#define GetSysColorBrush ChromeSysColourBrush

// the room round the controls, in logical pixels
#define GOTOBAR_PADX 8        // at the bar's right end
#define GOTOBAR_LABEL_PADX 12 // either side of the label
#define GOTOBAR_GAP 8         // between the box and Go
#define GOTOBAR_STATUS_GAP 12 // before the status
#define GOTOBAR_EDIT_PADX 8
#define GOTOBAR_ICON_SIZE 32
#define GOTOBAR_ICON_CLOSE 3 // in the search bar's icons

// While the bar is open it checks on indexing this often
#define GOTO_TIMER 1
#define GOTO_TIMER_MS 250

// A line past the end of the file: the box's border, as GNOME's error colour
#define GOTOBAR_ERROR RGB(0xE0, 0x1B, 0x24)

static HWND       g_hwndGotoBar;
static HWND       g_hwndCloseTB;
static HIMAGELIST g_hGotoImageList;
static WNDPROC    g_OldGotoEditProc;
static int        g_nGotoBarHeight;
static int        g_nControlHeight;
static int        g_nCloseWidth;
static BOOL       g_fPastEnd; // the line typed is past the end of the file

static void GotoLine(void);

static int CornerRadius(void)
{
    return max(4, g_nControlHeight / 6);
}

static COLORREF Blend(COLORREF a, COLORREF b, int amount)
{
    return RGB((GetRValue(a) * (100 - amount) + GetRValue(b) * amount) / 100,
               (GetGValue(a) * (100 - amount) + GetGValue(b) * amount) / 100,
               (GetBValue(a) * (100 - amount) + GetBValue(b) * amount) / 100);
}

//
//	The line typed, counted from 1: 0 for none
//
static unsigned __int64 TypedLine(void)
{
    TCHAR text[32];

    GetDlgItemText(g_hwndGotoBar, IDC_GOTO_LINE, text, 32);
    return _tcstoui64(text, 0, 10);
}

//
//	Change a control's text only when it differs, so the timer doesn't flicker it
//
static void SetText(int nCtrlId, TCHAR *text)
{
    TCHAR current[100];

    GetDlgItemText(g_hwndGotoBar, nCtrlId, current, 100);

    if (lstrcmp(current, text) != 0)
        SetDlgItemText(g_hwndGotoBar, nCtrlId, text);
}

static void SetPastEnd(BOOL fPastEnd)
{
    if (g_fPastEnd != fPastEnd)
    {
        g_fPastEnd = fPastEnd;
        InvalidateRect(GetDlgItem(g_hwndGotoBar, IDC_GOTO_LINE), 0, TRUE);
    }
}

//
//	Show what can be done with the typed line: go to it, index the file to
//	find it, or wait while indexing gets there
//
static void UpdateGotoBar(void)
{
    unsigned __int64 line   = TypedLine();
    TEXT_RESULT      result = line ? TextView_CanGotoLine(g_hwndTextView, line - 1) : TDR_FAILED;
    TVNINDEXINFO     info   = {0};
    TCHAR            count[32];
    TCHAR            text[100];
    BOOL             pastEnd;

    TextView_GetIndexInfo(g_hwndTextView, &info);
    FormatCount(count, 32, info.nLineCount ? info.nLineCount : 1);

    // a line past the index: offer to index the file
    if (result == TDR_PENDING_INDEX && !info.fIndexing)
    {
        SetText(IDOK, _T("Index File"));
        SetText(IDC_GOTO_STATUS, _T("That line hasn't been indexed yet"));
        EnableWindow(GetDlgItem(g_hwndGotoBar, IDOK), TRUE);
        SetPastEnd(FALSE);
        return;
    }

    text[0] = 0;
    pastEnd = result == TDR_FAILED && line > 0 && info.nPercent == 100;

    if (result == TDR_PENDING_INDEX)
        wsprintf(text, _T("Indexing %u%%\x2026"), info.nPercent);
    else if (pastEnd)
        wsprintf(text, _T("The file has %s lines"), count);

    SetText(IDOK, _T("Go"));
    SetText(IDC_GOTO_STATUS, text);
    EnableWindow(GetDlgItem(g_hwndGotoBar, IDOK), result == TDR_OK);
    SetPastEnd(pastEnd);
}

//
//	Go to the typed line, and close the bar; or start indexing to find it
//
static void GotoLine(void)
{
    unsigned __int64 line   = TypedLine();
    TEXT_RESULT      result = line ? TextView_CanGotoLine(g_hwndTextView, line - 1) : TDR_FAILED;
    TVNINDEXINFO     info   = {0};

    TextView_GetIndexInfo(g_hwndTextView, &info);

    if (result == TDR_PENDING_INDEX && !info.fIndexing)
        TextView_IndexFile(g_hwndTextView, TRUE);
    else if (result == TDR_OK && TextView_GotoLine(g_hwndTextView, line - 1) == TDR_OK)
        HideGotoBar();

    if (g_hwndGotoBar && IsWindowVisible(g_hwndGotoBar))
        UpdateGotoBar();
}

//
//	The box, as the search bar's: rounded, with "Line number" while it's empty
//
static void SetEditPadding(HWND hwndEdit)
{
    RECT       rect;
    HDC        hdc;
    HFONT      hOldFont;
    TEXTMETRIC tm;
    int        y;

    GetClientRect(hwndEdit, &rect);
    hdc      = GetDC(hwndEdit);
    hOldFont = SelectObject(hdc, (HFONT)SendMessage(hwndEdit, WM_GETFONT, 0, 0));
    GetTextMetrics(hdc, &tm);
    SelectObject(hdc, hOldFont);
    ReleaseDC(hwndEdit, hdc);

    y = max(0, (rect.bottom - rect.top - tm.tmHeight) / 2);

    rect.left   += GOTOBAR_EDIT_PADX;
    rect.right  -= GOTOBAR_EDIT_PADX;
    rect.top     = y;
    rect.bottom  = y + tm.tmHeight + 1;

    SendMessage(hwndEdit, EM_SETRECTNP, 0, (LPARAM)&rect);
    InvalidateRect(hwndEdit, 0, TRUE);
}

static void PaintEdit(HWND hwndEdit, HDC hdc)
{
    RECT     rect;
    HFONT    hOldFont;
    HRGN     corners;
    HRGN     rounded;
    COLORREF border;
    int      radius = CornerRadius();
    int      saved  = SaveDC(hdc);

    if (g_fPastEnd)
        border = GOTOBAR_ERROR;
    else if (GetFocus() == hwndEdit)
        border = GetSysColor(COLOR_HIGHLIGHT);
    else
        border = Blend(GetSysColor(COLOR_WINDOW), GetSysColor(COLOR_3DSHADOW), 65);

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
        hOldFont = SelectObject(hdc, (HFONT)SendMessage(hwndEdit, WM_GETFONT, 0, 0));
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, GetSysColor(COLOR_GRAYTEXT));
        DrawText(hdc, _T("Line number"), -1, &rect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, hOldFont);
    }

    GetClientRect(hwndEdit, &rect);
    SelectObject(hdc, GetStockObject(NULL_BRUSH));
    SelectObject(hdc, GetStockObject(DC_PEN));
    SetDCPenColor(hdc, border);
    RoundRect(hdc, rect.left, rect.top, rect.right, rect.bottom, radius * 2, radius * 2);
    RestoreDC(hdc, saved);
}

static LRESULT CALLBACK GotoEditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    LRESULT retval;
    HDC     hdc;
    int     saved;

    switch (msg)
    {
    case WM_PAINT:
        retval = CallWindowProc(g_OldGotoEditProc, hwnd, msg, wParam, lParam);
        hdc    = GetDC(hwnd);
        PaintEdit(hwnd, hdc);
        ReleaseDC(hwnd, hdc);
        return retval;

    case WM_PRINTCLIENT:
        saved  = SaveDC((HDC)wParam);
        retval = CallWindowProc(g_OldGotoEditProc, hwnd, msg, wParam, lParam);
        RestoreDC((HDC)wParam, saved);
        PaintEdit(hwnd, (HDC)wParam);
        return retval;

    case WM_SIZE:
        retval = CallWindowProc(g_OldGotoEditProc, hwnd, msg, wParam, lParam);
        SetEditPadding(hwnd);
        return retval;

    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE)
        {
            HideGotoBar();
            return 0;
        }

        if (wParam == VK_RETURN)
        {
            GotoLine();
            return 0;
        }

        break;

    // one line: no line breaks
    case WM_CHAR:
        if (wParam == VK_RETURN || wParam == _T('\n'))
            return 0;

        break;

    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        retval = CallWindowProc(g_OldGotoEditProc, hwnd, msg, wParam, lParam);
        InvalidateRect(hwnd, 0, TRUE);
        return retval;
    }

    return CallWindowProc(g_OldGotoEditProc, hwnd, msg, wParam, lParam);
}

static void InitEdit(HWND hwndEdit, HFONT font)
{
    g_OldGotoEditProc = (WNDPROC)SetWindowLongPtr(hwndEdit, GWLP_WNDPROC, (LONG_PTR)GotoEditProc);

    // the edit itself, without its themed frame
    SetWindowTheme(hwndEdit, L"", L"");
    SetWindowLongPtr(hwndEdit, GWL_STYLE, GetWindowLongPtr(hwndEdit, GWL_STYLE) & ~WS_BORDER);
    SetWindowLongPtr(hwndEdit, GWL_EXSTYLE, GetWindowLongPtr(hwndEdit, GWL_EXSTYLE) & ~WS_EX_CLIENTEDGE);
    SetWindowPos(hwndEdit, 0, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessage(hwndEdit, WM_SETFONT, (WPARAM)font, TRUE);
    SetEditPadding(hwndEdit);
}

//
//	The close button, as the search bar's
//
static HWND CreateCloseButton(HWND hwnd)
{
    TBBUTTON button = {GOTOBAR_ICON_CLOSE, IDCANCEL, TBSTATE_ENABLED, BTNS_BUTTON, {0}, 0, 0};
    HWND     hwndTB;

    g_hGotoImageList = ImageList_LoadImage(g_hResourceModule, MAKEINTRESOURCE(IDB_SEARCHBAR_BUTTONS), GOTOBAR_ICON_SIZE,
                                           0, RGB(255, 0, 255), IMAGE_BITMAP, LR_CREATEDIBSECTION | LR_LOADTRANSPARENT);

    hwndTB = CreateWindowEx(0, TOOLBARCLASSNAME, 0,
                            WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBSTYLE_FLAT | TBSTYLE_TOOLTIPS | CCS_NOPARENTALIGN |
                                CCS_NORESIZE | CCS_NODIVIDER,
                            0, 0, 0, 0, hwnd, (HMENU)IDCANCEL, GetModuleHandle(0), 0);

    SendMessage(hwndTB, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    SendMessage(hwndTB, TB_SETIMAGELIST, 0, (LPARAM)g_hGotoImageList);
    SendMessage(hwndTB, TB_SETBITMAPSIZE, 0, MAKELPARAM(GOTOBAR_ICON_SIZE, GOTOBAR_ICON_SIZE));
    SendMessage(hwndTB, TB_SETBUTTONSIZE, 0, MAKELPARAM(g_nCloseWidth, g_nControlHeight));
    SendMessage(hwndTB, TB_ADDBUTTONS, 1, (LPARAM)&button);
    SendMessage(hwndTB, TB_AUTOSIZE, 0, 0);
    SendMessage(hwndTB, TB_SETBUTTONSIZE, 0, MAKELPARAM(g_nCloseWidth, g_nControlHeight));

    return hwndTB;
}

static int ControlWidth(HWND hwnd, int nCtrlId)
{
    RECT rect;

    GetWindowRect(GetDlgItem(hwnd, nCtrlId), &rect);
    return rect.right - rect.left;
}

// The label's width, as its text is
static int LabelWidth(HWND hwndLabel)
{
    TCHAR text[64];
    RECT  rect = {0};
    HDC   hdc  = GetDC(hwndLabel);
    HFONT old  = SelectObject(hdc, (HFONT)SendMessage(hwndLabel, WM_GETFONT, 0, 0));

    GetWindowText(hwndLabel, text, ARRAYSIZE(text));
    DrawText(hdc, text, -1, &rect, DT_CALCRECT | DT_SINGLELINE);
    SelectObject(hdc, old);
    ReleaseDC(hwndLabel, hdc);
    return rect.right;
}

//
//	Left to right: the label, the box, Go and what the bar has to say; the
//	close button at the right
//
static void LayoutControls(HWND hwnd)
{
    RECT rect;
    HWND hwndLabel = GetDlgItem(hwnd, IDC_GOTO_LABEL);
    UINT dpi       = GetDpiForWindow(hwnd);
    int  x         = MulDiv(GOTOBAR_LABEL_PADX, dpi, 96);
    int  y;
    int  width;
    int  closeLeft;

    // not yet made
    if (g_hwndCloseTB == 0)
        return;

    GetClientRect(hwnd, &rect);
    y         = (rect.bottom - g_nControlHeight) / 2;
    closeLeft = rect.right - MulDiv(GOTOBAR_PADX, dpi, 96) - g_nCloseWidth;

    width = LabelWidth(hwndLabel);
    MoveWindow(hwndLabel, x, y, width, g_nControlHeight, TRUE);
    x += width + MulDiv(GOTOBAR_LABEL_PADX, dpi, 96);

    width = ControlWidth(hwnd, IDC_GOTO_LINE);
    MoveWindow(GetDlgItem(hwnd, IDC_GOTO_LINE), x, y, width, g_nControlHeight, TRUE);
    x += width + MulDiv(GOTOBAR_GAP, dpi, 96);

    width = ControlWidth(hwnd, IDOK);
    MoveWindow(GetDlgItem(hwnd, IDOK), x, y, width, g_nControlHeight, TRUE);
    x += width + MulDiv(GOTOBAR_STATUS_GAP, dpi, 96);

    MoveWindow(GetDlgItem(hwnd, IDC_GOTO_STATUS), x, y, max(0, closeLeft - MulDiv(GOTOBAR_GAP, dpi, 96) - x),
               g_nControlHeight, TRUE);
    MoveWindow(g_hwndCloseTB, closeLeft, y, g_nCloseWidth, g_nControlHeight, TRUE);

    RedrawWindow(hwnd, 0, 0, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

// The bar's background, a line along the top and a light one along the bottom, as the search bar's
static void PaintGotoBar(HWND hwnd)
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

static INT_PTR CALLBACK GotoBarProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    RECT  rect;
    HFONT font;

    switch (msg)
    {
    case WM_INITDIALOG:
        EnableDialogTheme(hwnd);
        g_hwndGotoBar = hwnd;

        GetWindowRect(GetDlgItem(hwnd, IDC_GOTO_LINE), &rect);
        g_nControlHeight = rect.bottom - rect.top;

        GetWindowRect(GetDlgItem(hwnd, IDCANCEL), &rect);
        g_nCloseWidth = rect.right - rect.left;
        DestroyWindow(GetDlgItem(hwnd, IDCANCEL));
        g_hwndCloseTB = CreateCloseButton(hwnd);

        font = StatusBarFont();

        if (font == 0)
            font = (HFONT)SendMessage(hwnd, WM_GETFONT, 0, 0);

        InitEdit(GetDlgItem(hwnd, IDC_GOTO_LINE), font);
        SendDlgItemMessage(hwnd, IDC_GOTO_LABEL, WM_SETFONT, (WPARAM)font, TRUE);
        SendDlgItemMessage(hwnd, IDC_GOTO_STATUS, WM_SETFONT, (WPARAM)font, TRUE);
        SendDlgItemMessage(hwnd, IDOK, WM_SETFONT, (WPARAM)font, TRUE);
        return TRUE;

    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case IDC_GOTO_LINE:
            if (HIWORD(wParam) == EN_CHANGE)
                UpdateGotoBar();

            return TRUE;

        case IDOK:
            GotoLine();
            return TRUE;

        case IDCANCEL:
            HideGotoBar();
            return TRUE;
        }

        return FALSE;

    case WM_NOTIFY:
        if (((NMHDR *)lParam)->code == TBN_GETINFOTIP)
        {
            NMTBGETINFOTIP *tip = (NMTBGETINFOTIP *)lParam;

            lstrcpyn(tip->pszText, _T("Close"), tip->cchTextMax);
            return TRUE;
        }

        return FALSE;

    // the label quieter than the text, as the folder panel's, and the status quieter still
    case WM_CTLCOLORSTATIC:
        SetBkColor((HDC)wParam, GetSysColor(COLOR_BTNFACE));

        if (GetDlgCtrlID((HWND)lParam) == IDC_GOTO_STATUS)
            SetTextColor((HDC)wParam, GetSysColor(COLOR_GRAYTEXT));
        else
            SetTextColor((HDC)wParam, ChromeLabelColour());

        return (INT_PTR)GetSysColorBrush(COLOR_BTNFACE);

    case WM_TIMER:
        UpdateGotoBar();
        return TRUE;

    case WM_ERASEBKGND:
        return TRUE;

    case WM_PAINT:
        PaintGotoBar(hwnd);
        return TRUE;

    case WM_SIZE:
        LayoutControls(hwnd);
        return TRUE;

    case WM_DESTROY:
        KillTimer(hwnd, GOTO_TIMER);

        if (g_hGotoImageList)
            ImageList_Destroy(g_hGotoImageList);

        g_hGotoImageList = 0;
        g_hwndGotoBar    = 0;
        return TRUE;
    }

    return FALSE;
}

//
//	Ctrl+G, Ctrl+I, or Edit > Go to Line: show the bar, in the search bar's
//	place, with the line typed before selected - or hide it, if it's showing,
//	as Ctrl+F does the search bar
//
void ToggleGotoBar(HWND hwndParent)
{
    HWND hwndEdit;
    RECT rect;

    if (g_hwndGotoBar && IsWindowVisible(g_hwndGotoBar))
    {
        HideGotoBar();
        return;
    }

    if (g_hwndGotoBar == 0)
    {
        CreateDialog(g_hResourceModule, MAKEINTRESOURCE(IDD_GOTOBAR), hwndParent, GotoBarProc);

        if (g_hwndGotoBar == 0)
            return;

        GetWindowRect(g_hwndGotoBar, &rect);
        g_nGotoBarHeight = rect.bottom - rect.top;
        ChromeSearchBar(g_hwndGotoBar);
    }

    // one bar at a time
    HideSearchBar();
    HideFindInFiles();

    ShowWindow(g_hwndGotoBar, SW_SHOW);
    SendMessage(hwndParent, WM_SIZE, 0, 0);

    hwndEdit = GetDlgItem(g_hwndGotoBar, IDC_GOTO_LINE);
    SetFocus(hwndEdit);
    SendMessage(hwndEdit, EM_SETSEL, 0, -1);

    SetTimer(g_hwndGotoBar, GOTO_TIMER, GOTO_TIMER_MS, 0);
    UpdateGotoBar();
}

void HideGotoBar(void)
{
    if (g_hwndGotoBar && IsWindowVisible(g_hwndGotoBar))
    {
        KillTimer(g_hwndGotoBar, GOTO_TIMER);
        ShowWindow(g_hwndGotoBar, SW_HIDE);
        SendMessage(GetParent(g_hwndGotoBar), WM_SIZE, 0, 0);
        SetFocus(g_hwndTextView);
    }
}

//
//	In the main window's WM_SIZE: the bar along the bottom of the room given,
//	returning the height it takes
//
int GotoBarLayout(HDWP hdwp, int width, int bottom)
{
    if (g_hwndGotoBar == 0 || !IsWindowVisible(g_hwndGotoBar))
        return 0;

    DeferWindowPos(hdwp, g_hwndGotoBar, 0, 0, bottom - g_nGotoBarHeight, width, g_nGotoBarHeight, SWP_SHOWWINDOW);
    return g_nGotoBarHeight;
}

// In the message loop: Tab and the dialog keys in the bar
BOOL GotoBarMessage(MSG *msg)
{
    return g_hwndGotoBar && IsWindowVisible(g_hwndGotoBar) && IsDialogMessage(g_hwndGotoBar, msg);
}
