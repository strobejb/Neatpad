// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		ChromeStatusBar.c
//
//	PURPOSE:	The status bar in the palette's colours, as GNOME's: the
//				panels' background under a dividing line, and each pane's text
//				in the folder panel's text colour, with no borders between
//				them. It's still the common control, its panes set as before
//				(Toolbars.c): only its painting is replaced. A link pane is
//				still drawn by its parent (WM_DRAWITEM), in ChromeLinkColour.
//				The panes that act on a click (ChromeStatusBarClickable) have a
//				rounded fill under the pointer, and while pressed or their menu
//				is open, as the menu bar's items; otherwise they look the same.
//
#define STRICT

#include <windows.h>
#include <commctrl.h>
#include <tchar.h>
#include "Chrome.h"

#if NEATPAD_CHROME && CHROME_STATUSBAR

static HWND          g_hwndChromeStatus;
static CHROMECOLOURS g_statusColours;
static UINT          g_nClickable;    // the panes that act on a click, as bits
static int           g_nHot     = -1; // the pane under the pointer
static int           g_nPressed = -1; // the pane pressed, until its menu closes

// A pane's fill: under the pointer, or pressed
static void FillPane(HDC hdc, const RECT *pane, COLORREF colour)
{
    RECT    rect = *pane;
    int     dpi  = GetDeviceCaps(hdc, LOGPIXELSX);
    int     radius;
    HGDIOBJ oldPen;
    HGDIOBJ oldBrush;

    InflateRect(&rect, -MulDiv(1, dpi, 96), -MulDiv(3, dpi, 96));
    rect.top += 1; // below the dividing line
    radius    = MulDiv(5, dpi, 96);

    oldPen   = SelectObject(hdc, GetStockObject(DC_PEN));
    oldBrush = SelectObject(hdc, GetStockObject(DC_BRUSH));
    SetDCPenColor(hdc, colour);
    SetDCBrushColor(hdc, colour);
    RoundRect(hdc, rect.left, rect.top, rect.right, rect.bottom, radius * 2, radius * 2);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
}

// The clickable pane at a point in the status bar, or -1
static int PaneAt(HWND hwnd, int x, int y)
{
    int   parts = (int)SendMessage(hwnd, SB_GETPARTS, 0, 0);
    POINT pt    = {x, y};
    RECT  rect;
    int   i;

    for (i = 0; i < parts && i < 32; i++)
    {
        if ((g_nClickable & (1u << i)) && LOWORD(SendMessage(hwnd, SB_GETTEXTLENGTH, i, 0)) != 0 &&
            SendMessage(hwnd, SB_GETRECT, i, (LPARAM)&rect) && PtInRect(&rect, pt))
            return i;
    }

    return -1;
}

static void SetHot(HWND hwnd, int pane)
{
    if (pane != g_nHot)
    {
        g_nHot = pane;
        InvalidateRect(hwnd, 0, FALSE);
    }
}

static void Paint(HWND hwnd, HDC hdc)
{
    RECT   client;
    RECT   rect;
    HFONT  font = (HFONT)SendMessage(hwnd, WM_GETFONT, 0, 0);
    HANDLE oldFont;
    int    parts;
    int    inset = MulDiv(3, GetDeviceCaps(hdc, LOGPIXELSX), 96);
    int    i;

    GetClientRect(hwnd, &client);

    SetDCBrushColor(hdc, g_statusColours.back);
    FillRect(hdc, &client, GetStockObject(DC_BRUSH));

    // the line between it and the text above
    SetRect(&rect, 0, 0, client.right, 1);
    SetDCBrushColor(hdc, g_statusColours.line);
    FillRect(hdc, &rect, GetStockObject(DC_BRUSH));

    oldFont = SelectObject(hdc, font);
    SetBkMode(hdc, TRANSPARENT);
    parts = (int)SendMessage(hwnd, SB_GETPARTS, 0, 0);

    for (i = 0; i < parts; i++)
    {
        LRESULT length = SendMessage(hwnd, SB_GETTEXTLENGTH, i, 0);
        TCHAR   text[256];

        if (!SendMessage(hwnd, SB_GETRECT, i, (LPARAM)&rect))
            continue;

        if (i == g_nPressed)
            FillPane(hdc, &rect, g_statusColours.pushed);
        else if (i == g_nHot && g_nPressed < 0)
            FillPane(hdc, &rect, g_statusColours.hot);

        // a link pane: its parent draws it, as the control would ask it to
        if (HIWORD(length) & SBT_OWNERDRAW)
        {
            DRAWITEMSTRUCT dis = {0};

            dis.CtlType  = 0;
            dis.CtlID    = GetDlgCtrlID(hwnd);
            dis.itemID   = i;
            dis.hwndItem = hwnd;
            dis.hDC      = hdc;
            dis.rcItem   = rect;
            dis.itemData = (ULONG_PTR)SendMessage(hwnd, SB_GETTEXT, i, 0);

            SendMessage(GetParent(hwnd), WM_DRAWITEM, dis.CtlID, (LPARAM)&dis);
            SelectObject(hdc, font);
            continue;
        }

        if (LOWORD(length) == 0 || LOWORD(length) >= sizeof(text) / sizeof(text[0]))
            continue;

        SendMessage(hwnd, SB_GETTEXT, i, (LPARAM)text);
        rect.left += inset;
        SetTextColor(hdc, g_statusColours.subtext);
        DrawText(hdc, text, -1, &rect, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_END_ELLIPSIS);
    }

    SelectObject(hdc, oldFont);
}

// Painted into a bitmap, then copied across, so it doesn't flicker
static void OnPaint(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC         hdc = BeginPaint(hwnd, &ps);
    RECT        client;
    HDC         memdc;
    HBITMAP     bitmap;
    HANDLE      old;

    GetClientRect(hwnd, &client);
    memdc  = CreateCompatibleDC(hdc);
    bitmap = CreateCompatibleBitmap(hdc, max(client.right, 1), max(client.bottom, 1));
    old    = SelectObject(memdc, bitmap);

    Paint(hwnd, memdc);
    BitBlt(hdc, 0, 0, client.right, client.bottom, memdc, 0, 0, SRCCOPY);

    SelectObject(memdc, old);
    DeleteObject(bitmap);
    DeleteDC(memdc);
    EndPaint(hwnd, &ps);
}

static LRESULT CALLBACK StatusProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
    switch (msg)
    {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
        OnPaint(hwnd);
        return 0;

    case WM_PRINTCLIENT:
        Paint(hwnd, (HDC)wParam);
        return 0;

    case WM_MOUSEMOVE:
    {
        TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, hwnd, 0};

        SetHot(hwnd, PaneAt(hwnd, (short)LOWORD(lParam), (short)HIWORD(lParam)));
        TrackMouseEvent(&tme);
        break;
    }

    case WM_MOUSELEAVE:
        SetHot(hwnd, -1);
        break;

    // pressed until the click's done: the control's NM_CLICK comes as the
    // button's released, and a pane's menu opens and closes within it
    case WM_LBUTTONDOWN:
        g_nPressed = PaneAt(hwnd, (short)LOWORD(lParam), (short)HIWORD(lParam));
        InvalidateRect(hwnd, 0, FALSE);
        break;

    case WM_LBUTTONUP:
    {
        LRESULT result;
        POINT   pt;

        UpdateWindow(hwnd);
        result     = DefSubclassProc(hwnd, msg, wParam, lParam);
        g_nPressed = -1;

        // the pointer may have left while a menu was open
        GetCursorPos(&pt);
        ScreenToClient(hwnd, &pt);
        g_nHot = -2;
        SetHot(hwnd, PaneAt(hwnd, pt.x, pt.y));
        return result;
    }

    case WM_NCDESTROY:
        RemoveWindowSubclass(hwnd, StatusProc, 0);
        g_hwndChromeStatus = 0;
        break;
    }

    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

void ChromeStatusBarInit(HWND hwndStatusbar)
{
    if (hwndStatusbar == 0)
        return;

    g_hwndChromeStatus = hwndStatusbar;
    ChromeColours(&g_statusColours);
    SetWindowSubclass(hwndStatusbar, StatusProc, 0, 0);
}

void ChromeStatusBarApply(const CHROMECOLOURS *colours)
{
    g_statusColours = *colours;

    if (g_hwndChromeStatus)
        InvalidateRect(g_hwndChromeStatus, 0, FALSE);
}

void ChromeStatusBarClickable(UINT parts)
{
    g_nClickable = parts;
}

#else

void ChromeStatusBarInit(HWND hwndStatusbar)
{
}

void ChromeStatusBarApply(const CHROMECOLOURS *colours)
{
}

void ChromeStatusBarClickable(UINT parts)
{
}

#endif
