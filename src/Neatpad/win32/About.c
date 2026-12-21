// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		About.c
//
//	PURPOSE:	Help > About, as the GTK app's (libadwaita's AdwAboutDialog):
//				the app's icon, its name, the developer and the version as a
//				pill, then cards of rows: the website, and Credits and Legal,
//				each a page of its own with a back button.
//
//				It's a dialog with real controls, so Tab, Enter, Escape and
//				screen readers work as in any dialog: statics for the text, in
//				the palette's colours (WM_CTLCOLORSTATIC), and owner-drawn
//				buttons for the rows, drawn over cards the dialog paints. The
//				icon, the cards and the version's pill are painted. Without
//				the chrome it takes the system's colours, laid out the same.
//
#define STRICT

#include <windows.h>
#include <windowsx.h>
#include <tchar.h>
#include <commctrl.h>
#include <shellapi.h>
#include <dwmapi.h>
#include "../../TextView/TextView.h"
#include "Neatpad.h"
#include "resource.h"
#include "chrome/Chrome.h"

#pragma comment(lib, "version.lib")

#define SITE_URL _T("https://www.catch22.net/projects/neatpad")
#define DEVELOPER_URL _T("https://www.catch22.net/about")
#define LICENSE_URL _T("https://opensource.org/licenses/mit-license.php")

// the copyright, as the GTK app's: (c) 1999-2026, the sign and the dash as escapes
#define COPYRIGHT                                                                                                      \
    L"\x00a9"                                                                                                          \
    L" 1999"                                                                                                           \
    L"\x2013"                                                                                                          \
    L"2026 James Brown, Catch22 Solutions"

// the controls, each on one page or on all
enum
{
    IDC_A_NAME = 100,
    IDC_A_DEVELOPER,
    IDC_A_VERSION,
    IDC_A_WEBSITE,
    IDC_A_CREDITS,
    IDC_A_LEGAL,
    IDC_A_BACK,
    IDC_A_TITLE,
    IDC_A_HEADING,
    IDC_A_PERSON,
    IDC_A_COPYRIGHT,
    IDC_A_WARRANTY,
    IDC_A_LICENSE,
};

enum
{
    PAGE_MAIN,
    PAGE_CREDITS,
    PAGE_LEGAL
};

// what a row button does at its right: an arrow out, or a chevron on
enum
{
    ROW_LINK,
    ROW_PAGE
};

typedef struct
{
    int          id;
    int          page;
    const TCHAR *text;
} CONTROL;

static const CONTROL g_controls[] = {
    {IDC_A_NAME, PAGE_MAIN, _T("Neatpad")},
    {IDC_A_DEVELOPER, PAGE_MAIN, _T("James Brown")},
    {IDC_A_VERSION, PAGE_MAIN, _T("")},
    {IDC_A_WEBSITE, PAGE_MAIN, _T("&Website")},
    {IDC_A_CREDITS, PAGE_MAIN, _T("&Credits")},
    {IDC_A_LEGAL, PAGE_MAIN, _T("&Legal")},
    {IDC_A_BACK, -1, _T("Back")},
    {IDC_A_TITLE, -1, _T("")},
    {IDC_A_HEADING, PAGE_CREDITS, _T("Developers")},
    {IDC_A_PERSON, PAGE_CREDITS, _T("James Brown")},
    {IDC_A_COPYRIGHT, PAGE_LEGAL, COPYRIGHT},
    {IDC_A_WARRANTY, PAGE_LEGAL,
     _T("This application comes with absolutely no warranty. See the MIT License for details.")},
    {IDC_A_LICENSE, PAGE_LEGAL, _T("&MIT License")},
};

static int           g_nPage;
static int           g_nFrom; // the row that opened the page, focused again on the way back
static int           g_nCap;
static HFONT         g_hFont;
static HFONT         g_hTitle;
static HFONT         g_hHeading;
static HFONT         g_hIcons;
static HICON         g_hIcon;
static HWND          g_hwndHot; // the row under the pointer
static CHROMECOLOURS g_colours;
static HBRUSH        g_hbrBack;
static RECT          g_icon;
static RECT          g_pill;
static RECT          g_cards[3]; // the page's cards: up to two on the main page

static COLORREF Mix(COLORREF a, COLORREF b, int percent)
{
    return RGB(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * percent / 100,
               GetGValue(a) + (GetGValue(b) - GetGValue(a)) * percent / 100,
               GetBValue(a) + (GetBValue(b) - GetBValue(a)) * percent / 100);
}

// libadwaita's pixels, at the text's size: its cap height is 9.7 of them
static int Adw(int px)
{
    return (g_nCap * px * 10 + 48) / 97;
}

// The palette's colours, or the system's without the chrome
static void Colours(CHROMECOLOURS *colours)
{
#if NEATPAD_CHROME
    if (ChromeEnabled())
    {
        ChromeColours(colours);
        return;
    }
#endif

    colours->back    = GetSysColor(COLOR_WINDOW);
    colours->text    = GetSysColor(COLOR_WINDOWTEXT);
    colours->subtext = GetSysColor(COLOR_GRAYTEXT);
    colours->dim     = GetSysColor(COLOR_GRAYTEXT);
    colours->line    = GetSysColor(COLOR_3DLIGHT);
    colours->hot     = Mix(colours->back, colours->text, 8);
    colours->pushed  = Mix(colours->back, colours->text, 16);
    colours->link    = GetSysColor(COLOR_HOTLIGHT);
    colours->dark    = FALSE;
}

// A card's colour: a shade of the background, as libadwaita's
static COLORREF CardColour(void)
{
    return Mix(g_colours.back, g_colours.text, g_colours.dark ? 6 : 3);
}

//
//	The version, from the version resource: ProductVersion, or the file's
//	version numbers
//
typedef struct
{
    WORD language;
    WORD codepage;
} TRANSLATION;

static BOOL QueryVersionString(void *info, WORD language, WORD codepage, TCHAR *name, TCHAR *buf, UINT cch)
{
    TCHAR  query[128];
    TCHAR *value;
    UINT   len;

    wsprintf(query, _T("\\StringFileInfo\\%04x%04x\\%s"), language, codepage, name);

    if (VerQueryValue(info, query, (LPVOID *)&value, &len) && value && value[0])
    {
        lstrcpyn(buf, value, cch);
        return TRUE;
    }

    return FALSE;
}

static void AppVersion(TCHAR *buf, UINT cch)
{
    TCHAR             filename[MAX_PATH];
    TRANSLATION      *translation;
    VS_FIXEDFILEINFO *fixed;
    DWORD             handle;
    DWORD             size;
    UINT              len;
    void             *info;

    buf[0] = 0;

    if (GetModuleFileName(0, filename, MAX_PATH) == 0 || (size = GetFileVersionInfoSize(filename, &handle)) == 0)
        return;

    if ((info = GlobalAlloc(GPTR, size)) == 0)
        return;

    if (GetFileVersionInfo(filename, 0, size, info))
    {
        if (VerQueryValue(info, _T("\\VarFileInfo\\Translation"), (LPVOID *)&translation, &len) &&
            len >= sizeof(TRANSLATION) &&
            QueryVersionString(info, translation[0].language, translation[0].codepage, _T("ProductVersion"), buf, cch))
        {
        }
        else if (QueryVersionString(info, 0x0809, 1200, _T("ProductVersion"), buf, cch) ||
                 QueryVersionString(info, 0x0409, 1200, _T("ProductVersion"), buf, cch))
        {
        }
        else if (VerQueryValue(info, _T("\\"), (LPVOID *)&fixed, &len) && len >= sizeof(VS_FIXEDFILEINFO))
        {
            wsprintf(buf, _T("%u.%u.%u"), HIWORD(fixed->dwFileVersionMS), LOWORD(fixed->dwFileVersionMS),
                     HIWORD(fixed->dwFileVersionLS));
        }
    }

    GlobalFree(info);
}

//
//	The fonts: the dialogs' font, a large heavy one for the name (libadwaita's
//	title-1), a bold one for headings, and the icon font for the rows' arrows
//
static HFONT IconFont(int height)
{
    TCHAR   face[LF_FACESIZE] = _T("");
    HFONT   hFont = CreateFont(-height, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                               _T("Segoe Fluent Icons"));
    HDC     hdc   = GetDC(0);
    HGDIOBJ old   = SelectObject(hdc, hFont);

    GetTextFace(hdc, LF_FACESIZE, face);
    SelectObject(hdc, old);
    ReleaseDC(0, hdc);

    if (lstrcmpi(face, _T("Segoe Fluent Icons")) != 0)
    {
        DeleteObject(hFont);
        hFont = CreateFont(-height, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                           _T("Segoe MDL2 Assets"));
    }

    return hFont;
}

static void MakeFonts(void)
{
    NONCLIENTMETRICS ncm = {sizeof(ncm)};
    LOGFONT          lf;
    TEXTMETRIC       tm;
    GLYPHMETRICS     gm;
    MAT2             one = {{0, 1}, {0, 0}, {0, 0}, {0, 1}};
    HDC              hdc;
    HGDIOBJ          old;

    SystemParametersInfo(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    lf      = ncm.lfMessageFont;
    g_hFont = CreateFontIndirect(&lf);

    hdc = GetDC(0);
    old = SelectObject(hdc, g_hFont);
    GetTextMetrics(hdc, &tm);

    if (GetGlyphOutline(hdc, 'H', GGO_METRICS, &gm, 0, 0, &one) != GDI_ERROR && gm.gmBlackBoxY > 0)
        g_nCap = gm.gmBlackBoxY;
    else
        g_nCap = (tm.tmHeight - tm.tmInternalLeading) * 7 / 10;

    SelectObject(hdc, old);
    ReleaseDC(0, hdc);

    // title-1: 26.7px heavy, over the text's 14.7px
    lf.lfHeight = MulDiv(ncm.lfMessageFont.lfHeight, 267, 147);
    lf.lfWeight = FW_EXTRABOLD;
    g_hTitle    = CreateFontIndirect(&lf);

    lf.lfHeight = ncm.lfMessageFont.lfHeight;
    lf.lfWeight = FW_BOLD;
    g_hHeading  = CreateFontIndirect(&lf);
    g_hIcons    = IconFont(Adw(16));
}

static void FreeResources(void)
{
    DeleteObject(g_hFont);
    DeleteObject(g_hTitle);
    DeleteObject(g_hHeading);
    DeleteObject(g_hIcons);
    DeleteObject(g_hbrBack);
    DestroyIcon(g_hIcon);
    g_hFont = g_hTitle = g_hHeading = g_hIcons = 0;
    g_hbrBack                                  = 0;
    g_hIcon                                    = 0;
}

static int FontHeight(HFONT hFont)
{
    TEXTMETRIC tm;
    HDC        hdc = GetDC(0);
    HGDIOBJ    old = SelectObject(hdc, hFont);

    GetTextMetrics(hdc, &tm);
    SelectObject(hdc, old);
    ReleaseDC(0, hdc);
    return tm.tmHeight;
}

static SIZE TextSize(HFONT hFont, const TCHAR *text)
{
    SIZE    size = {0};
    HDC     hdc  = GetDC(0);
    HGDIOBJ old  = SelectObject(hdc, hFont);

    GetTextExtentPoint32(hdc, text, lstrlen(text), &size);
    SelectObject(hdc, old);
    ReleaseDC(0, hdc);
    return size;
}

//
//	The layout, as libadwaita's: 360px wide, 12px round the cards, rows 50px
//	high, the main page's height for every page
//
static void Place(HWND hwnd, int id, int x, int y, int cx, int cy)
{
    SetWindowPos(GetDlgItem(hwnd, id), 0, x, y, cx, cy, SWP_NOZORDER | SWP_NOACTIVATE);
}

static SIZE Layout(HWND hwnd)
{
    int   width = Adw(360);
    int   pad   = Adw(12);
    int   row   = Adw(50);
    int   inner = width - pad * 2;
    int   y     = Adw(30);
    int   text  = FontHeight(g_hFont);
    TCHAR version[64];
    SIZE  pill;
    SIZE  size;

    // the main page: the icon, the name, the developer, the version's pill
    SetRect(&g_icon, (width - Adw(128)) / 2, y, (width + Adw(128)) / 2, y + Adw(128));
    y = g_icon.bottom + Adw(18);
    Place(hwnd, IDC_A_NAME, pad, y, inner, FontHeight(g_hTitle));
    y += FontHeight(g_hTitle) + Adw(6);
    Place(hwnd, IDC_A_DEVELOPER, pad, y, inner, text);
    y += text + Adw(12);

    GetDlgItemText(hwnd, IDC_A_VERSION, version, 64);
    pill = TextSize(g_hFont, version);
    SetRect(&g_pill, (width - pill.cx) / 2 - Adw(12), y, (width + pill.cx) / 2 + Adw(12), y + text + Adw(12));
    Place(hwnd, IDC_A_VERSION, g_pill.left + Adw(12), y + Adw(6), pill.cx, text);
    y = g_pill.bottom + Adw(30);

    SetRect(&g_cards[0], pad, y, width - pad, y + row);
    Place(hwnd, IDC_A_WEBSITE, pad, y, inner, row);
    y = g_cards[0].bottom + Adw(18);

    SetRect(&g_cards[1], pad, y, width - pad, y + row * 2);
    Place(hwnd, IDC_A_CREDITS, pad, y, inner, row);
    Place(hwnd, IDC_A_LEGAL, pad, y + row, inner, row);

    size.cx = width;
    size.cy = g_cards[1].bottom + Adw(24);

    // the pages': the back button and the title in a header row
    Place(hwnd, IDC_A_BACK, Adw(6), Adw(6), Adw(34), Adw(34));
    Place(hwnd, IDC_A_TITLE, Adw(46), Adw(6), width - Adw(92), Adw(34));
    y = Adw(52);

    // Credits: a group heading, and a row for each developer
    Place(hwnd, IDC_A_HEADING, pad + Adw(2), y, inner, text);
    SetRect(&g_cards[2], pad, y + text + Adw(12), width - pad, y + text + Adw(12) + row);
    Place(hwnd, IDC_A_PERSON, pad, g_cards[2].top, inner, row);

    // Legal: the copyright, the warranty, and the licence's row
    Place(hwnd, IDC_A_COPYRIGHT, pad, y, inner, text);
    Place(hwnd, IDC_A_WARRANTY, pad, y + text + Adw(12), inner, text * 3);
    Place(hwnd, IDC_A_LICENSE, pad, y + text * 4 + Adw(30), inner, row);

    return size;
}

// The page shown, its controls only: the first row, or the back button, focused
static void ShowPage(HWND hwnd, int page)
{
    int i;

    g_nPage = page;

    for (i = 0; i < ARRAYSIZE(g_controls); i++)
    {
        int  id   = g_controls[i].id;
        BOOL show = g_controls[i].page == page || (g_controls[i].page < 0 && page != PAGE_MAIN);

        ShowWindow(GetDlgItem(hwnd, id), show ? SW_SHOW : SW_HIDE);
    }

    SetDlgItemText(hwnd, IDC_A_TITLE, page == PAGE_CREDITS ? _T("Credits") : page == PAGE_LEGAL ? _T("Legal") : _T(""));

    // the licence's row is the second card on the Legal page
    if (page == PAGE_LEGAL)
    {
        RECT rect;

        GetWindowRect(GetDlgItem(hwnd, IDC_A_LICENSE), &rect);
        MapWindowPoints(0, hwnd, (POINT *)&rect, 2);
        g_cards[2] = rect;
    }
    else if (page == PAGE_CREDITS)
    {
        RECT rect;

        GetWindowRect(GetDlgItem(hwnd, IDC_A_PERSON), &rect);
        MapWindowPoints(0, hwnd, (POINT *)&rect, 2);
        g_cards[2] = rect;
    }

    SendMessage(hwnd, WM_NEXTDLGCTL, (WPARAM)GetDlgItem(hwnd, page == PAGE_MAIN ? IDC_A_WEBSITE : IDC_A_BACK), TRUE);
    InvalidateRect(hwnd, 0, TRUE);
}

//
//	Painting: the icon, the pill and the cards, under the controls
//
static void RoundFill(HDC hdc, const RECT *rect, int radius, COLORREF fill, COLORREF border)
{
    HPEN    hPen     = CreatePen(PS_INSIDEFRAME, 1, border);
    HGDIOBJ oldPen   = SelectObject(hdc, fill == border ? GetStockObject(NULL_PEN) : hPen);
    HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(DC_BRUSH));

    SetDCBrushColor(hdc, fill);
    RoundRect(hdc, rect->left, rect->top, rect->right + (fill == border), rect->bottom + (fill == border), radius,
              radius);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(hPen);
}

static void OnPaint(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC         hdc = BeginPaint(hwnd, &ps);

    if (g_nPage == PAGE_MAIN)
    {
        // the version as libadwaita's: the accent's text on a tint of it, a pill
        DrawIconEx(hdc, g_icon.left, g_icon.top, g_hIcon, g_icon.right - g_icon.left, g_icon.bottom - g_icon.top, 0, 0,
                   DI_NORMAL);
        RoundFill(hdc, &g_pill, g_pill.bottom - g_pill.top, Mix(g_colours.back, g_colours.link, 15),
                  Mix(g_colours.back, g_colours.link, 15));
    }

    EndPaint(hwnd, &ps);
}

//
//	A row: its part of its card (rounded at the card's ends), a line above it
//	but the first, the pointer's or the pressed fill, its text, and an arrow
//	out (a link) or a chevron (a page) at its right
//
static void DrawRow(HWND hwnd, const DRAWITEMSTRUCT *dis)
{
    HDC      hdc  = dis->hDC;
    RECT     item = dis->rcItem;
    RECT     card;
    RECT     rect;
    TCHAR    text[64];
    COLORREF fill = CardColour();
    UINT     id   = dis->CtlID;
    WCHAR    glyph;
    HGDIOBJ  old;
    int      i;

    // the card the row's on, in the row's coordinates
    for (i = 0; i < 3; i++)
    {
        RECT on;

        GetWindowRect(dis->hwndItem, &rect);
        MapWindowPoints(0, hwnd, (POINT *)&rect, 2);

        if (IntersectRect(&on, &g_cards[i], &rect))
            break;
    }

    card = g_cards[i < 3 ? i : 0];
    OffsetRect(&card, -rect.left, -rect.top);

    SetDCBrushColor(hdc, g_colours.back);
    FillRect(hdc, &item, GetStockObject(DC_BRUSH));

    if (id == IDC_A_BACK)
    {
        // the back button: a flat round button, as a header bar's
        if (dis->itemState & ODS_SELECTED)
            RoundFill(hdc, &item, Adw(8) * 2, g_colours.pushed, g_colours.pushed);
        else if (dis->hwndItem == g_hwndHot)
            RoundFill(hdc, &item, Adw(8) * 2, g_colours.hot, g_colours.hot);

        glyph = 0xE72B;
        old   = SelectObject(hdc, g_hIcons);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, g_colours.text);
        DrawTextW(hdc, &glyph, 1, &item, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(hdc, old);
    }
    else
    {
        RoundFill(hdc, &card, Adw(12) * 2, fill, g_colours.line);

        if (card.top < item.top)
        {
            RECT line = {item.left, item.top, item.right, item.top + 1};

            SetDCBrushColor(hdc, g_colours.line);
            FillRect(hdc, &line, GetStockObject(DC_BRUSH));
        }

        rect = item;
        InflateRect(&rect, -Adw(4), -Adw(4));

        if (dis->itemState & ODS_SELECTED)
            RoundFill(hdc, &rect, Adw(8) * 2, g_colours.pushed, g_colours.pushed);
        else if (dis->hwndItem == g_hwndHot)
            RoundFill(hdc, &rect, Adw(8) * 2, Mix(fill, g_colours.text, 8), Mix(fill, g_colours.text, 8));

        GetWindowText(dis->hwndItem, text, 64);
        rect = item;
        InflateRect(&rect, -Adw(12), 0);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, g_colours.text);
        old = SelectObject(hdc, g_hFont);
        DrawText(hdc, text, -1, &rect,
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | ((dis->itemState & ODS_NOACCEL) ? DT_HIDEPREFIX : 0));

        glyph = (id == IDC_A_CREDITS || id == IDC_A_LEGAL) ? 0xE76C : 0xE8A7;
        SelectObject(hdc, g_hIcons);
        DrawTextW(hdc, &glyph, 1, &rect, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        SelectObject(hdc, old);
    }

    // the keyboard's focus: a ring in the accent colour
    if ((dis->itemState & ODS_FOCUS) && !(dis->itemState & ODS_NOFOCUSRECT))
    {
        HPEN    hPen     = CreatePen(PS_INSIDEFRAME, Adw(2), g_colours.link);
        HGDIOBJ oldPen   = SelectObject(hdc, hPen);
        HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(NULL_BRUSH));

        rect = item;

        if (id != IDC_A_BACK)
            InflateRect(&rect, -Adw(2), -Adw(2));

        RoundRect(hdc, rect.left, rect.top, rect.right, rect.bottom, Adw(10) * 2, Adw(10) * 2);
        SelectObject(hdc, oldBrush);
        SelectObject(hdc, oldPen);
        DeleteObject(hPen);
    }
}

// A row's pointer: it lights the row, as GTK's rows
static LRESULT CALLBACK RowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
    switch (msg)
    {
    case WM_MOUSEMOVE:
        if (g_hwndHot != hwnd)
        {
            TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, hwnd};
            HWND            old = g_hwndHot;

            TrackMouseEvent(&tme);
            g_hwndHot = hwnd;
            InvalidateRect(hwnd, 0, FALSE);

            if (old)
                InvalidateRect(old, 0, FALSE);
        }
        break;

    case WM_MOUSELEAVE:
        if (g_hwndHot == hwnd)
        {
            g_hwndHot = 0;
            InvalidateRect(hwnd, 0, FALSE);
        }
        break;

    case WM_NCDESTROY:
        RemoveWindowSubclass(hwnd, RowProc, id);
        break;
    }

    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

//
//	The dialog: its controls made, sized and coloured
//
static void MakeControls(HWND hwnd)
{
    int i;

    for (i = 0; i < ARRAYSIZE(g_controls); i++)
    {
        int  id     = g_controls[i].id;
        BOOL button = id == IDC_A_WEBSITE || id == IDC_A_CREDITS || id == IDC_A_LEGAL || id == IDC_A_BACK ||
                      id == IDC_A_PERSON || id == IDC_A_LICENSE;
        DWORD style = WS_CHILD;
        HWND  hwndCtl;
        HFONT hFont = g_hFont;

        if (button)
        {
            style |= BS_OWNERDRAW | WS_TABSTOP;
        }
        else
        {
            style |= SS_NOPREFIX;
            style |= (id == IDC_A_HEADING) ? SS_LEFT : SS_CENTER;

            if (id == IDC_A_TITLE)
                style |= SS_CENTERIMAGE;
        }

        hwndCtl = CreateWindow(button ? _T("BUTTON") : _T("STATIC"), g_controls[i].text, style, 0, 0, 0, 0, hwnd,
                               (HMENU)(INT_PTR)id, GetModuleHandle(0), 0);

        if (id == IDC_A_NAME)
            hFont = g_hTitle;
        else if (id == IDC_A_TITLE || id == IDC_A_HEADING)
            hFont = g_hHeading;

        SendMessage(hwndCtl, WM_SETFONT, (WPARAM)hFont, 0);

        if (button)
            SetWindowSubclass(hwndCtl, RowProc, 0, 0);
    }
}

// The title bar in the palette's colours, as the main window's (Windows 11)
static void ColourTitleBar(HWND hwnd)
{
#if NEATPAD_CHROME
    if (ChromeEnabled())
    {
        BOOL     dark    = g_colours.dark;
        COLORREF caption = g_colours.back;
        COLORREF text    = g_colours.text;
        COLORREF border  = g_colours.line;

        DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));       // DWMWA_USE_IMMERSIVE_DARK_MODE
        DwmSetWindowAttribute(hwnd, 35, &caption, sizeof(caption)); // DWMWA_CAPTION_COLOR
        DwmSetWindowAttribute(hwnd, 36, &text, sizeof(text));       // DWMWA_TEXT_COLOR
        DwmSetWindowAttribute(hwnd, 34, &border, sizeof(border));   // DWMWA_BORDER_COLOR
    }
#endif
}

static void OnInitDialog(HWND hwnd)
{
    TCHAR version[64];
    SIZE  size;
    RECT  rect;
    RECT  owner;
    HWND  hwndOwner = GetWindow(hwnd, GW_OWNER);

    Colours(&g_colours);
    g_hbrBack = CreateSolidBrush(g_colours.back);
    g_nPage   = PAGE_MAIN;
    g_hwndHot = 0;

    MakeFonts();
    MakeControls(hwnd);
    g_hIcon = (HICON)LoadImage(GetModuleHandle(0), MAKEINTRESOURCE(IDI_ICON1), IMAGE_ICON, Adw(128), Adw(128), 0);

    AppVersion(version, 64);
    SetDlgItemText(hwnd, IDC_A_VERSION, version);
    SetWindowText(hwnd, _T("About Neatpad"));
    ColourTitleBar(hwnd);

    // the dialog's size for the main page, centred on the window
    size = Layout(hwnd);
    SetRect(&rect, 0, 0, size.cx, size.cy);
    AdjustWindowRectEx(&rect, GetWindowLong(hwnd, GWL_STYLE), FALSE, GetWindowLong(hwnd, GWL_EXSTYLE));
    GetWindowRect(hwndOwner ? hwndOwner : GetDesktopWindow(), &owner);
    SetWindowPos(hwnd, 0, (owner.left + owner.right - (rect.right - rect.left)) / 2,
                 (owner.top + owner.bottom - (rect.bottom - rect.top)) / 2, rect.right - rect.left,
                 rect.bottom - rect.top, SWP_NOZORDER | SWP_NOACTIVATE);

    ShowPage(hwnd, PAGE_MAIN);
}

static INT_PTR CALLBACK AboutProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_INITDIALOG:
        OnInitDialog(hwnd);
        return FALSE;

    case WM_ERASEBKGND:
    {
        RECT rect;

        GetClientRect(hwnd, &rect);
        FillRect((HDC)wParam, &rect, g_hbrBack);
        return TRUE;
    }

    case WM_PAINT:
        OnPaint(hwnd);
        return TRUE;

    // the text in the palette's colours: the developer, the heading and the
    // copyright dim, the version the accent's
    case WM_CTLCOLORSTATIC:
    {
        HDC hdc = (HDC)wParam;
        int id  = GetDlgCtrlID((HWND)lParam);

        SetBkMode(hdc, TRANSPARENT);

        if (id == IDC_A_VERSION)
        {
            SetTextColor(hdc, g_colours.link);
            SetBkColor(hdc, Mix(g_colours.back, g_colours.link, 15));
            SetBkMode(hdc, OPAQUE);
            SetDCBrushColor(hdc, Mix(g_colours.back, g_colours.link, 15));
            return (INT_PTR)GetStockObject(DC_BRUSH);
        }

        SetTextColor(hdc, (id == IDC_A_DEVELOPER || id == IDC_A_HEADING) ? g_colours.subtext : g_colours.text);
        return (INT_PTR)g_hbrBack;
    }

    case WM_DRAWITEM:
        DrawRow(hwnd, (DRAWITEMSTRUCT *)lParam);
        return TRUE;

    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case IDC_A_WEBSITE:
            ShellExecute(hwnd, _T("open"), SITE_URL, 0, 0, SW_SHOWNORMAL);
            break;

        case IDC_A_PERSON:
            ShellExecute(hwnd, _T("open"), DEVELOPER_URL, 0, 0, SW_SHOWNORMAL);
            break;

        case IDC_A_LICENSE:
            ShellExecute(hwnd, _T("open"), LICENSE_URL, 0, 0, SW_SHOWNORMAL);
            break;

        case IDC_A_CREDITS:
        case IDC_A_LEGAL:
            g_nFrom = LOWORD(wParam);
            ShowPage(hwnd, LOWORD(wParam) == IDC_A_CREDITS ? PAGE_CREDITS : PAGE_LEGAL);
            break;

        case IDC_A_BACK:
            ShowPage(hwnd, PAGE_MAIN);
            SendMessage(hwnd, WM_NEXTDLGCTL, (WPARAM)GetDlgItem(hwnd, g_nFrom), TRUE);
            break;

        // Enter: the row with the focus, as Space clicks it
        case IDOK:
        {
            HWND hwndFocus = GetFocus();

            if (hwndFocus && GetParent(hwndFocus) == hwnd && GetDlgCtrlID(hwndFocus) != IDOK)
                SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(hwndFocus), BN_CLICKED), (LPARAM)hwndFocus);

            break;
        }

        // Escape, or the title bar's close
        case IDCANCEL:
            EndDialog(hwnd, 0);
            break;
        }

        return TRUE;

    case WM_DESTROY:
        FreeResources();
        return FALSE;
    }

    return FALSE;
}

//
//	Help > About: modal, as before, with an empty template the controls are
//	made for
//
void ShowAboutDlg(HWND hwndParent)
{
    static struct
    {
        DLGTEMPLATE dlg;
        WORD        menu, wndclass, title;
    } tmpl = {{DS_MODALFRAME | WS_POPUP | WS_CAPTION | WS_SYSMENU, WS_EX_CONTROLPARENT, 0, 0, 0, 0, 0}, 0, 0, 0};

    DialogBoxIndirectParam(GetModuleHandle(0), &tmpl.dlg, hwndParent, AboutProc, 0);
}
