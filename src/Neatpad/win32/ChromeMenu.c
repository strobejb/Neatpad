// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		ChromeMenu.c
//
//	PURPOSE:	The menu bar in the palette's colours, and its menus dark on a
//				dark palette. Neither is documented, so each falls back to
//				Windows' own look where it isn't there:
//
//				- The menu bar is drawn by the window's frame, which asks the
//				  window first: WM_UAHDRAWMENU fills the bar, and
//				  WM_UAHDRAWMENUITEM draws each item, which
//				  WM_UAHMEASUREMENUITEM makes roomier, as GNOME's header bars
//				  are: the bar grows to fit them. Notepad++ and other dark
//				  Win32 programs draw it so. The frame still draws a light
//				  line under the bar: a hairline in the palette's colours is
//				  painted over it, after WM_NCPAINT.
//
//				- Popup menus follow uxtheme's app mode, set through its
//				  unnamed exports: SetPreferredAppMode (ordinal 135) and
//				  FlushMenuThemes (136), from Windows 10 1809 (build 17763).
//				  They're Windows' dark menus, not the palette's colours.
//
#define STRICT

#include <windows.h>
#include <commctrl.h>
#include <tchar.h>
#include "Chrome.h"

#if NEATPAD_CHROME && CHROME_MENU

#define WM_UAHDRAWMENU 0x0091
#define WM_UAHDRAWMENUITEM 0x0092
#define WM_UAHMEASUREMENUITEM 0x0094

// the room round each item's text on the bar, in logical pixels
#define MENU_PAD_X 2
#define MENU_PAD_Y 6

// what the frame gives with WM_UAHDRAWMENU and WM_UAHDRAWMENUITEM
typedef struct
{
    HMENU hmenu;
    HDC   hdc;
    DWORD dwFlags;
} UAHMENU;

typedef union
{
    struct
    {
        DWORD cx;
        DWORD cy;
    } rgsizeBar[2];

    struct
    {
        DWORD cx;
        DWORD cy;
    } rgsizePopup[4];
} UAHMENUITEMMETRICS;

typedef struct
{
    DWORD rgcx[4];
    DWORD fUpdateMaxWidths : 2;
} UAHMENUPOPUPMETRICS;

typedef struct
{
    int                 iPosition;
    UAHMENUITEMMETRICS  umim;
    UAHMENUPOPUPMETRICS umpm;
} UAHMENUITEM;

typedef struct
{
    DRAWITEMSTRUCT dis;
    UAHMENU        um;
    UAHMENUITEM    umi;
} UAHDRAWMENUITEM;

typedef struct
{
    MEASUREITEMSTRUCT mis;
    UAHMENU           um;
    UAHMENUITEM       umi;
} UAHMEASUREMENUITEM;

// uxtheme's app modes
enum
{
    APPMODE_DEFAULT,
    APPMODE_ALLOWDARK,
    APPMODE_FORCEDARK,
    APPMODE_FORCELIGHT
};

typedef int(WINAPI *SETPREFERREDAPPMODE)(int mode);
typedef void(WINAPI *FLUSHMENUTHEMES)(void);
typedef LONG(WINAPI *RTLGETVERSION)(OSVERSIONINFOW *info);

static HWND          g_hwndMenuMain;
static CHROMECOLOURS g_menuColours;
static HFONT         g_hMenuFont;
static UINT          g_nMenuFontDpi;

//
//	The menu bar
//

static HFONT MenuFont(HWND hwnd)
{
    NONCLIENTMETRICS ncm = {sizeof(ncm)};
    UINT             dpi = GetDpiForWindow(hwnd);

    if (g_hMenuFont && g_nMenuFontDpi == dpi)
        return g_hMenuFont;

    if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, dpi))
        return g_hMenuFont;

    if (g_hMenuFont)
        DeleteObject(g_hMenuFont);

    g_hMenuFont    = CreateFontIndirect(&ncm.lfMenuFont);
    g_nMenuFontDpi = dpi;
    return g_hMenuFont;
}

// The bar's background, in the window's coordinates, as the frame's DC is
static void DrawBar(HWND hwnd, UAHMENU *menu)
{
    MENUBARINFO mbi = {sizeof(mbi)};
    RECT        window;
    RECT        bar;

    if (!GetMenuBarInfo(hwnd, OBJID_MENU, 0, &mbi))
        return;

    GetWindowRect(hwnd, &window);
    bar = mbi.rcBar;
    OffsetRect(&bar, -window.left, -window.top);

    SetDCBrushColor(menu->hdc, g_menuColours.back);
    FillRect(menu->hdc, &bar, GetStockObject(DC_BRUSH));
}

static void DrawItem(HWND hwnd, UAHDRAWMENUITEM *item)
{
    MENUITEMINFO mii = {sizeof(mii)};
    TCHAR        text[128];
    UINT         state = item->dis.itemState;
    UINT         flags = DT_CENTER | DT_SINGLELINE | DT_VCENTER;
    COLORREF     fill  = g_menuColours.back;
    COLORREF     ink   = g_menuColours.text;
    HANDLE       oldFont;

    mii.fMask      = MIIM_STRING;
    mii.dwTypeData = text;
    mii.cch        = sizeof(text) / sizeof(text[0]);

    if (!GetMenuItemInfo(item->um.hmenu, item->umi.iPosition, TRUE, &mii))
        text[0] = 0;

    if (state & (ODS_SELECTED | ODS_HOTLIGHT))
        fill = (state & ODS_SELECTED) ? g_menuColours.pushed : g_menuColours.hot;

    if (state & (ODS_GRAYED | ODS_DISABLED | ODS_INACTIVE))
        ink = g_menuColours.dim;

    // the access keys' underlines, only once Alt's pressed
    if (state & ODS_NOACCEL)
        flags |= DT_HIDEPREFIX;

    SetDCBrushColor(item->um.hdc, fill);
    FillRect(item->um.hdc, &item->dis.rcItem, GetStockObject(DC_BRUSH));

    oldFont = SelectObject(item->um.hdc, MenuFont(hwnd));
    SetBkMode(item->um.hdc, TRANSPARENT);
    SetTextColor(item->um.hdc, ink);
    DrawText(item->um.hdc, text, -1, &item->dis.rcItem, flags);
    SelectObject(item->um.hdc, oldFont);
}

// Over the light line the frame draws under the bar, the row above the client
// area: a hairline across the window, as the status bar's and the splitter's
static void DrawBarLine(HWND hwnd)
{
    MENUBARINFO mbi = {sizeof(mbi)};
    RECT        client;
    RECT        window;
    HDC         hdc;

    if (GetMenu(hwnd) == 0 || !GetMenuBarInfo(hwnd, OBJID_MENU, 0, &mbi))
        return;

    GetClientRect(hwnd, &client);
    MapWindowPoints(hwnd, 0, (POINT *)&client, 2);
    GetWindowRect(hwnd, &window);
    OffsetRect(&client, -window.left, -window.top);

    client.bottom = client.top;
    client.top    = client.top - 1;

    hdc = GetWindowDC(hwnd);
    SetDCBrushColor(hdc, g_menuColours.line);
    FillRect(hdc, &client, GetStockObject(DC_BRUSH));
    ReleaseDC(hwnd, hdc);
}

static LRESULT CALLBACK MenuProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
    LRESULT result;

    switch (msg)
    {
    case WM_UAHDRAWMENU:
        DrawBar(hwnd, (UAHMENU *)lParam);
        DrawBarLine(hwnd);
        return TRUE;

    case WM_UAHDRAWMENUITEM:
        DrawItem(hwnd, (UAHDRAWMENUITEM *)lParam);
        return TRUE;

    // the bar's items as Windows measures them, with room round them
    case WM_UAHMEASUREMENUITEM:
    {
        UAHMEASUREMENUITEM *item = (UAHMEASUREMENUITEM *)lParam;
        UINT                dpi  = GetDpiForWindow(hwnd);

        result = DefSubclassProc(hwnd, msg, wParam, lParam);

        if (item->um.hmenu == GetMenu(hwnd))
        {
            item->mis.itemWidth  += MulDiv(MENU_PAD_X * 2, dpi, 96);
            item->mis.itemHeight += MulDiv(MENU_PAD_Y * 2, dpi, 96);
        }

        return result;
    }

    case WM_NCPAINT:
    case WM_NCACTIVATE:
        result = DefSubclassProc(hwnd, msg, wParam, lParam);
        DrawBarLine(hwnd);
        return result;

    case WM_NCDESTROY:
        RemoveWindowSubclass(hwnd, MenuProc, 0);

        if (g_hMenuFont)
            DeleteObject(g_hMenuFont);

        g_hMenuFont    = 0;
        g_hwndMenuMain = 0;
        break;
    }

    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

//
//	The popup menus: Windows' dark ones on a dark palette, where it has them
//
static void ApplyPopups(BOOL dark)
{
    static BOOL                looked;
    static SETPREFERREDAPPMODE setPreferredAppMode;
    static FLUSHMENUTHEMES     flushMenuThemes;

    if (!looked)
    {
        RTLGETVERSION  rtlGetVersion = (RTLGETVERSION)GetProcAddress(GetModuleHandle(_T("ntdll.dll")), "RtlGetVersion");
        OSVERSIONINFOW version       = {sizeof(version)};
        HMODULE        uxtheme;

        looked = TRUE;

        // the ordinals are only these functions from 1809 on
        if (rtlGetVersion == 0 || rtlGetVersion(&version) != 0 || version.dwMajorVersion < 10 ||
            version.dwBuildNumber < 17763)
            return;

        uxtheme = LoadLibraryEx(_T("uxtheme.dll"), 0, LOAD_LIBRARY_SEARCH_SYSTEM32);

        if (uxtheme == 0)
            return;

        setPreferredAppMode = (SETPREFERREDAPPMODE)GetProcAddress(uxtheme, MAKEINTRESOURCEA(135));
        flushMenuThemes     = (FLUSHMENUTHEMES)GetProcAddress(uxtheme, MAKEINTRESOURCEA(136));
    }

    if (setPreferredAppMode == 0 || flushMenuThemes == 0)
        return;

    setPreferredAppMode(dark ? APPMODE_FORCEDARK : APPMODE_DEFAULT);
    flushMenuThemes();
}

// The bar's items measured again, now with their room: Windows measures an
// item only as it's made or changed, so each is changed to what it is
static void Remeasure(HWND hwnd)
{
    HMENU menu  = GetMenu(hwnd);
    int   count = menu ? GetMenuItemCount(menu) : 0;
    int   i;

    for (i = 0; i < count; i++)
    {
        MENUITEMINFO mii = {sizeof(mii)};
        TCHAR        text[128];

        mii.fMask      = MIIM_STRING;
        mii.dwTypeData = text;
        mii.cch        = sizeof(text) / sizeof(text[0]);

        if (GetMenuItemInfo(menu, i, TRUE, &mii))
            SetMenuItemInfo(menu, i, TRUE, &mii);
    }

    DrawMenuBar(hwnd);
}

void ChromeMenuInit(HWND hwndMain)
{
    g_hwndMenuMain = hwndMain;
    ChromeColours(&g_menuColours);
    SetWindowSubclass(hwndMain, MenuProc, 0, 0);
    Remeasure(hwndMain);
}

void ChromeMenuApply(const CHROMECOLOURS *colours)
{
    g_menuColours = *colours;
    ApplyPopups(colours->dark);

    if (g_hwndMenuMain)
        DrawMenuBar(g_hwndMenuMain);
}

#else

void ChromeMenuInit(HWND hwndMain)
{
}

void ChromeMenuApply(const CHROMECOLOURS *colours)
{
}

#endif
