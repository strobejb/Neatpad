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
//
#define STRICT

#include <windows.h>
#include <commctrl.h>
#include <tchar.h>
#include "Chrome.h"

#if NEATPAD_CHROME && CHROME_STATUSBAR

static HWND          g_hwndChromeStatus;
static CHROMECOLOURS g_statusColours;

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

#else

void ChromeStatusBarInit(HWND hwndStatusbar)
{
}

void ChromeStatusBarApply(const CHROMECOLOURS *colours)
{
}

#endif
