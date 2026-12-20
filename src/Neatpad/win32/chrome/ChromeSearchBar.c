// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		ChromeSearchBar.c
//
//	PURPOSE:	The search bar and the Go to Line bar in the palette's
//				colours. SearchBar.c and GotoBar.c paint most of them
//				themselves, in the system's colours: they take them
//				from ChromeSysColour, which gives the palette's in their
//				place. What Windows paints is done here, in a subclass of
//				each bar: its background and the line along its top, the
//				boxes' text, the toolbars' buttons, and the icons, drawn
//				again in the text's colour. The push buttons (Replace, Go)
//				are Windows' dark ones on a dark palette.
//
#define STRICT

#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <tchar.h>
#include "../../../TextView/TextView.h"
#include "../Neatpad.h"
#include "../resource.h"
#include "Chrome.h"

#if NEATPAD_CHROME && CHROME_SEARCHBAR

#define CHROME_BARS 3

static HWND          g_hwndChromeBars[CHROME_BARS];
static BOOL          g_fSearchBarChrome; // the bars are in the palette's colours
static CHROMECOLOURS g_searchColours;
static COLORREF      g_rgbField;  // the boxes' background
static COLORREF      g_rgbShadow; // their borders, and the mode switch's
static HBRUSH        g_hbrBack;
static HBRUSH        g_hbrField;
static HBRUSH        g_hbrSys[COLOR_MENUBAR + 1];

// colour a, percent of the way to colour b
static COLORREF Mix(COLORREF a, COLORREF b, int percent)
{
    return RGB(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * percent / 100,
               GetGValue(a) + (GetGValue(b) - GetGValue(a)) * percent / 100,
               GetBValue(a) + (GetBValue(b) - GetBValue(a)) * percent / 100);
}

//
//	The system's colours SearchBar.c paints with, as the palette has them
//
COLORREF ChromeSysColour(int index)
{
    if (!g_fSearchBarChrome)
        return GetSysColor(index);

    switch (index)
    {
    case COLOR_BTNFACE:
    case COLOR_3DHILIGHT:
        return g_searchColours.back;

    case COLOR_3DSHADOW:
        return g_rgbShadow;

    case COLOR_WINDOW:
        return g_rgbField;

    case COLOR_WINDOWTEXT:
    case COLOR_BTNTEXT:
        return g_searchColours.text;

    case COLOR_GRAYTEXT:
        return g_searchColours.dim;

    case COLOR_HIGHLIGHT:
        return g_searchColours.link;
    }

    return GetSysColor(index);
}

COLORREF ChromeLabelColour(void)
{
    return g_fSearchBarChrome ? g_searchColours.subtext : GetSysColor(COLOR_BTNTEXT);
}

HBRUSH ChromeSysColourBrush(int index)
{
    if (!g_fSearchBarChrome || index < 0 || index > COLOR_MENUBAR)
        return GetSysColorBrush(index);

    if (g_hbrSys[index] == 0)
        g_hbrSys[index] = CreateSolidBrush(ChromeSysColour(index));

    return g_hbrSys[index];
}

static void DeleteBrushes(void)
{
    int i;

    for (i = 0; i <= COLOR_MENUBAR; i++)
    {
        if (g_hbrSys[i])
            DeleteObject(g_hbrSys[i]);

        g_hbrSys[i] = 0;
    }

    if (g_hbrBack)
        DeleteObject(g_hbrBack);

    if (g_hbrField)
        DeleteObject(g_hbrField);

    g_hbrBack  = 0;
    g_hbrField = 0;
}

//
//	The icons, drawn again in the text's colour: they're two greys on
//	magenta, the darker in the text's colour and the lighter a little
//	quieter, as they are on a light background
//
static void ApplyIcons(HWND hwnd)
{
    HWND       hwndTB = FindWindowEx(hwnd, 0, TOOLBARCLASSNAME, 0);
    HIMAGELIST images = hwndTB ? (HIMAGELIST)SendMessage(hwndTB, TB_GETIMAGELIST, 0, 0) : 0;
    HBITMAP    bitmap;
    DIBSECTION dib;
    COLORREF   strong = g_searchColours.text;
    COLORREF   quiet  = Mix(g_searchColours.text, g_searchColours.back, 22);
    int        x;
    int        y;

    if (images == 0)
        return;

    bitmap = (HBITMAP)LoadImage(g_hResourceModule, MAKEINTRESOURCE(IDB_SEARCHBAR_BUTTONS), IMAGE_BITMAP, 0, 0,
                                LR_CREATEDIBSECTION);

    if (bitmap == 0)
        return;

    if (GetObject(bitmap, sizeof(dib), &dib) != sizeof(dib) || dib.dsBm.bmBitsPixel != 24 || dib.dsBm.bmBits == 0)
    {
        DeleteObject(bitmap);
        return;
    }

    GdiFlush();

    for (y = 0; y < dib.dsBm.bmHeight; y++)
    {
        BYTE *pixel = (BYTE *)dib.dsBm.bmBits + y * dib.dsBm.bmWidthBytes;

        for (x = 0; x < dib.dsBm.bmWidth; x++, pixel += 3)
        {
            COLORREF colour;

            // blue, green, red: magenta is where there's no icon
            if (pixel[0] == 255 && pixel[1] == 0 && pixel[2] == 255)
                continue;

            colour   = pixel[0] + pixel[1] + pixel[2] < 3 * 28 ? strong : quiet;
            pixel[0] = GetBValue(colour);
            pixel[1] = GetGValue(colour);
            pixel[2] = GetRValue(colour);
        }
    }

    ImageList_RemoveAll(images);
    ImageList_AddMasked(images, bitmap, RGB(255, 0, 255));
    DeleteObject(bitmap);
}

//
//	The toolbars' buttons but the mode switch, which SearchBar.c draws: the
//	bar's background, and a rounded fill under the pointer or pressed
//
static void RoundedFill(HDC hdc, const RECT *rect, COLORREF colour, int radius)
{
    HGDIOBJ oldPen   = SelectObject(hdc, GetStockObject(DC_PEN));
    HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(DC_BRUSH));

    SetDCPenColor(hdc, colour);
    SetDCBrushColor(hdc, colour);
    RoundRect(hdc, rect->left, rect->top, rect->right, rect->bottom, radius * 2, radius * 2);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
}

// An icon's shape in one colour: its mask, through a brush of the colour
static void DrawIconIn(HDC hdc, HIMAGELIST images, int index, int x, int y, int cx, int cy, COLORREF colour)
{
    HDC      mem   = CreateCompatibleDC(hdc);
    HBITMAP  mask  = CreateBitmap(cx, cy, 1, 1, 0);
    HBRUSH   brush = CreateSolidBrush(colour);
    HGDIOBJ  oldBitmap;
    HGDIOBJ  oldBrush;
    COLORREF oldBack;
    COLORREF oldText;

    oldBitmap = SelectObject(mem, mask);
    PatBlt(mem, 0, 0, cx, cy, WHITENESS);
    ImageList_Draw(images, index, mem, 0, 0, ILD_MASK);

    // the mask's black is the icon: the brush there, and what's behind elsewhere
    oldBack  = SetBkColor(hdc, RGB(255, 255, 255));
    oldText  = SetTextColor(hdc, RGB(0, 0, 0));
    oldBrush = SelectObject(hdc, brush);
    BitBlt(hdc, x, y, cx, cy, mem, 0, 0, 0x00B8074A);
    SelectObject(hdc, oldBrush);
    SetTextColor(hdc, oldText);
    SetBkColor(hdc, oldBack);

    SelectObject(mem, oldBitmap);
    DeleteObject(brush);
    DeleteObject(mask);
    DeleteDC(mem);
}

static LRESULT DrawToolbar(NMTBCUSTOMDRAW *draw)
{
    HWND       hwndTB = draw->nmcd.hdr.hwndFrom;
    HIMAGELIST images = (HIMAGELIST)SendMessage(hwndTB, TB_GETIMAGELIST, 0, 0);
    RECT       rect   = draw->nmcd.rc;
    TBBUTTON   button;
    int        index;
    int        cx;
    int        cy;

    if (draw->nmcd.dwDrawStage == CDDS_PREPAINT)
    {
        GetClientRect(hwndTB, &rect);
        FillRect(draw->nmcd.hdc, &rect, g_hbrBack);
        return CDRF_NOTIFYITEMDRAW;
    }

    if (draw->nmcd.dwDrawStage != CDDS_ITEMPREPAINT)
        return CDRF_DODEFAULT;

    index = (int)SendMessage(hwndTB, TB_COMMANDTOINDEX, draw->nmcd.dwItemSpec, 0);

    if (!SendMessage(hwndTB, TB_GETBUTTON, index, (LPARAM)&button) || !ImageList_GetIconSize(images, &cx, &cy))
        return CDRF_DODEFAULT;

    if (draw->nmcd.uItemState & CDIS_SELECTED)
        RoundedFill(draw->nmcd.hdc, &rect, g_searchColours.pushed, max(4, (rect.bottom - rect.top) / 6));
    else if (draw->nmcd.uItemState & CDIS_HOT)
        RoundedFill(draw->nmcd.hdc, &rect, g_searchColours.hot, max(4, (rect.bottom - rect.top) / 6));

    // an option on: the search options' icon in the accent colour, as GNOME's cog
    if (button.fsState & TBSTATE_CHECKED)
        DrawIconIn(draw->nmcd.hdc, images, button.iBitmap, (rect.left + rect.right - cx) / 2,
                   (rect.top + rect.bottom - cy) / 2, cx, cy, g_searchColours.link);
    else
        ImageList_Draw(images, button.iBitmap, draw->nmcd.hdc, (rect.left + rect.right - cx) / 2,
                       (rect.top + rect.bottom - cy) / 2, ILD_TRANSPARENT);

    if (GetFocus() == hwndTB && SendMessage(hwndTB, TB_GETHOTITEM, 0, 0) == index &&
        !(SendMessage(hwndTB, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS))
    {
        InflateRect(&rect, -3, -3);
        DrawFocusRect(draw->nmcd.hdc, &rect);
    }

    return CDRF_SKIPDEFAULT;
}

static BOOL HighContrast(void)
{
    HIGHCONTRAST contrast = {sizeof(contrast)};

    return SystemParametersInfo(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
           (contrast.dwFlags & HCF_HIGHCONTRASTON);
}

// The bar's background, and a hairline along the top, where it meets the text
static void PaintBar(HWND hwnd)
{
    PAINTSTRUCT ps;
    RECT        rect;
    HDC         hdc = BeginPaint(hwnd, &ps);

    GetClientRect(hwnd, &rect);
    FillRect(hdc, &rect, g_hbrBack);

    rect.bottom = rect.top + 1;
    SetDCBrushColor(hdc, g_searchColours.line);
    FillRect(hdc, &rect, GetStockObject(DC_BRUSH));

    EndPaint(hwnd, &ps);
}

static LRESULT CALLBACK SearchBarChromeProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                                            DWORD_PTR data)
{
    NMHDR *hdr;

    switch (msg)
    {
    case WM_PAINT:
        PaintBar(hwnd);
        return 0;

    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)wParam, g_searchColours.text);
        SetBkColor((HDC)wParam, g_rgbField);
        return (LRESULT)g_hbrField;

    // a bar's labels are its own: GotoBar.c's quieter status
    case WM_CTLCOLORBTN:
    case WM_CTLCOLORDLG:
        SetTextColor((HDC)wParam, g_searchColours.text);
        SetBkColor((HDC)wParam, g_searchColours.back);
        return (LRESULT)g_hbrBack;

    // the toolbars' buttons; SearchBar.c draws the mode switch's
    case WM_NOTIFY:
        hdr = (NMHDR *)lParam;

        if (hdr->code == NM_CUSTOMDRAW && hdr->idFrom != IDC_SEARCH_HIGHLIGHT && !HighContrast())
        {
            TCHAR name[64];

            GetClassName(hdr->hwndFrom, name, ARRAYSIZE(name));

            if (lstrcmpi(name, TOOLBARCLASSNAME) == 0)
                return DrawToolbar((NMTBCUSTOMDRAW *)lParam);
        }

        break;

    case WM_NCDESTROY:
    {
        int i;
        int left = 0;

        RemoveWindowSubclass(hwnd, SearchBarChromeProc, 0);

        for (i = 0; i < CHROME_BARS; i++)
        {
            if (g_hwndChromeBars[i] == hwnd)
                g_hwndChromeBars[i] = 0;

            left += g_hwndChromeBars[i] != 0;
        }

        // the last bar gone
        if (left == 0)
        {
            g_fSearchBarChrome = FALSE;
            DeleteBrushes();
        }

        break;
    }
    }

    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

// A bar's icons, and its push buttons: Windows' dark ones, or its own
static void ApplyBar(HWND hwnd, const CHROMECOLOURS *colours)
{
    HWND hwndButton = 0;

    ApplyIcons(hwnd);

    while ((hwndButton = FindWindowEx(hwnd, hwndButton, WC_BUTTON, 0)) != 0)
        SetWindowTheme(hwndButton, colours->dark ? L"DarkMode_Explorer" : 0, 0);

    RedrawWindow(hwnd, 0, 0, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

void ChromeSearchBarApply(const CHROMECOLOURS *colours)
{
    int i;
    int bars = 0;

    for (i = 0; i < CHROME_BARS; i++)
        bars += g_hwndChromeBars[i] != 0;

    if (bars == 0)
        return;

    DeleteBrushes();

    g_searchColours    = *colours;
    g_rgbField         = Mix(colours->back, colours->text, 6);
    g_rgbShadow        = colours->dim;
    g_hbrBack          = CreateSolidBrush(colours->back);
    g_hbrField         = CreateSolidBrush(g_rgbField);
    g_fSearchBarChrome = TRUE;

    for (i = 0; i < CHROME_BARS; i++)
    {
        if (g_hwndChromeBars[i])
            ApplyBar(g_hwndChromeBars[i], colours);
    }
}

void ChromeSearchBar(HWND hwndSearchBar)
{
    CHROMECOLOURS colours;
    int           i;

    if (!ChromeEnabled() || hwndSearchBar == 0)
        return;

    for (i = 0; i < CHROME_BARS && g_hwndChromeBars[i] != 0; i++)
        ;

    if (i == CHROME_BARS)
        return;

    g_hwndChromeBars[i] = hwndSearchBar;
    SetWindowSubclass(hwndSearchBar, SearchBarChromeProc, 0, 0);

    ChromeColours(&colours);
    ChromeSearchBarApply(&colours);
}

#elif NEATPAD_CHROME

COLORREF ChromeSysColour(int index)
{
    return GetSysColor(index);
}

HBRUSH ChromeSysColourBrush(int index)
{
    return GetSysColorBrush(index);
}

COLORREF ChromeLabelColour(void)
{
    return GetSysColor(COLOR_BTNTEXT);
}

void ChromeSearchBar(HWND hwndSearchBar)
{
}

void ChromeSearchBarApply(const CHROMECOLOURS *colours)
{
}

#endif
