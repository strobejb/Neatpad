// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		ChromeMenuItems.c
//
//	PURPOSE:	The popup menus' items as GNOME's popover menus have them, in
//				the palette's colours: taller, with a rounded fill under the
//				pointer, the shortcut at the right and dimmed, check marks and
//				submenu chevrons from the icon font, and separators as a
//				hairline. Every popup menu the window's thread shows is drawn
//				so, the menu bar's, the context menus and the bars' menus, with
//				nothing to do where they're made:
//
//				- A hook on the thread's sent messages sees each popup menu's
//				  window sized (MN_SIZEWINDOW), before its items are measured,
//				  even with TPM_NONOTIFY. Its items are made owner-drawn there,
//				  keeping their text, so screen readers and the access keys
//				  still have it; each one's itemData is a record of its own.
//				  A menu with an item that's drawn or has a picture already is
//				  left as it is.
//
//				- The hook sees the first WM_MEASUREITEM for one of them go to
//				  the window that owns the menu, and subclasses that window
//				  before the message gets there: its subclass measures and
//				  draws the items, and finds them by their access keys
//				  (WM_MENUCHAR), and passes everything else on.
//
#define STRICT

#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <tchar.h>
#include "Chrome.h"

#if NEATPAD_CHROME && CHROME_MENUITEMS

#define MN_GETHMENU 0x01E1
#define MN_SIZEWINDOW 0x01E2

// the records for the items made owner-drawn, used again in turn: a menu's
// items are given theirs each time it's shown, which are in use while it is
#define ITEM_RECORDS 1024
#define ITEM_TEXT 128

typedef struct
{
    TCHAR text[ITEM_TEXT]; // the label, and the shortcut after a tab
    UINT  type;            // MFT_SEPARATOR, MFT_RADIOCHECK
    BOOL  submenu;
    BOOL  chevrons; // its menu has a submenu, so a column for their chevrons
    BOOL  checks;   // its menu has an item checked, a radio item or an icon, so a column for them
    WCHAR icon;     // a glyph in that column, from ChromeMenuItemIcon
    BOOL  switcher; // View > Style's switcher, drawn by ChromeStyleSwitcher.c
    BOOL  first;    // the menu's first item, with the menu's padding above it
    BOOL  last;     // and its last, with the padding below
} ITEMRECORD;

// the items given icons: their menus and ids, and the glyphs
#define ITEM_ICONS 16

typedef struct
{
    HMENU menu;
    UINT  id;
    WCHAR glyph;
} ITEMICON;

static ITEMICON      g_icons[ITEM_ICONS];
static ITEMRECORD    g_records[ITEM_RECORDS];
static int           g_nNextRecord;
static HHOOK         g_hMenuHook;
static BOOL          g_fConverting;
static CHROMECOLOURS g_itemColours;
static HBRUSH        g_hbrMenuBack;

// the menu's font and the icon font's, for a DPI
static HFONT g_hItemFont;
static HFONT g_hGlyphFont;
static BOOL  g_fFluent; // the icon font is Segoe's, not Marlett
static UINT  g_nItemDpi;
static int   g_nCap; // the font's capital letters' height, in px

// colour a, percent of the way to colour b
static COLORREF Mix(COLORREF a, COLORREF b, int percent)
{
    return RGB(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * percent / 100,
               GetGValue(a) + (GetGValue(b) - GetGValue(a)) * percent / 100,
               GetBValue(a) + (GetBValue(b) - GetBValue(a)) * percent / 100);
}

//
//	libadwaita's px, for its text's 9.7px capital letters (11pt Adwaita Sans),
//	in proportion to the menu font's, as the folder panel's rows are
//
static int Adw(int px)
{
    return (g_nCap * px * 10 + 48) / 97;
}

static BOOL IsRecord(ULONG_PTR data)
{
    return data >= (ULONG_PTR)&g_records[0] && data < (ULONG_PTR)&g_records[ITEM_RECORDS] &&
           (data - (ULONG_PTR)&g_records[0]) % sizeof(ITEMRECORD) == 0;
}

//
//	The fonts, for the window's DPI: the menu's own, and the icons'
//
static void MakeFonts(HWND hwnd)
{
    NONCLIENTMETRICS ncm   = {sizeof(ncm)};
    UINT             dpi   = GetDpiForWindow(hwnd);
    LOGFONT          glyph = {0};
    GLYPHMETRICS     gm    = {0};
    MAT2             one   = {{0, 1}, {0, 0}, {0, 0}, {0, 1}};
    TEXTMETRIC       tm    = {0};
    TCHAR            face[LF_FACESIZE];
    HDC              hdc;
    HGDIOBJ          hOld;

    if (g_hItemFont && g_nItemDpi == dpi)
        return;

    if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, dpi))
        return;

    if (g_hItemFont)
        DeleteObject(g_hItemFont);

    if (g_hGlyphFont)
        DeleteObject(g_hGlyphFont);

    g_hItemFont = CreateFontIndirect(&ncm.lfMenuFont);
    g_nItemDpi  = dpi;

    // the capital letters' height, as drawn
    hdc  = GetDC(hwnd);
    hOld = SelectObject(hdc, g_hItemFont);
    GetTextMetrics(hdc, &tm);

    if (GetGlyphOutline(hdc, 'H', GGO_METRICS, &gm, 0, 0, &one) != GDI_ERROR && gm.gmBlackBoxY > 0)
        g_nCap = gm.gmBlackBoxY;
    else
        g_nCap = (tm.tmHeight - tm.tmInternalLeading) * 7 / 10;

    // the icons the text's em high: Windows 11's icon font, Windows 10's, or
    // Marlett, which every Windows has
    glyph.lfHeight  = -(tm.tmHeight - tm.tmInternalLeading);
    glyph.lfCharSet = DEFAULT_CHARSET;
    glyph.lfQuality = CLEARTYPE_QUALITY;

    lstrcpy(glyph.lfFaceName, _T("Segoe Fluent Icons"));
    g_hGlyphFont = CreateFontIndirect(&glyph);
    SelectObject(hdc, g_hGlyphFont);
    GetTextFace(hdc, LF_FACESIZE, face);

    if (lstrcmpi(face, glyph.lfFaceName) != 0)
    {
        DeleteObject(g_hGlyphFont);
        lstrcpy(glyph.lfFaceName, _T("Segoe MDL2 Assets"));
        g_hGlyphFont = CreateFontIndirect(&glyph);
        SelectObject(hdc, g_hGlyphFont);
        GetTextFace(hdc, LF_FACESIZE, face);
    }

    g_fFluent = lstrcmpi(face, glyph.lfFaceName) == 0;

    if (!g_fFluent)
    {
        DeleteObject(g_hGlyphFont);
        glyph.lfCharSet = SYMBOL_CHARSET;
        lstrcpy(glyph.lfFaceName, _T("Marlett"));
        g_hGlyphFont = CreateFontIndirect(&glyph);
    }

    SelectObject(hdc, hOld);
    ReleaseDC(hwnd, hdc);
}

void ChromeMenuItemIcon(HMENU hMenu, UINT id, WCHAR glyph)
{
    int i;
    int free = -1;

    for (i = 0; i < ITEM_ICONS; i++)
    {
        if (g_icons[i].menu == hMenu && g_icons[i].id == id)
        {
            g_icons[i].glyph = glyph;
            return;
        }

        if (free == -1 && g_icons[i].glyph == 0)
            free = i;
    }

    if (glyph && free != -1)
    {
        g_icons[free].menu  = hMenu;
        g_icons[free].id    = id;
        g_icons[free].glyph = glyph;
    }
}

static WCHAR ItemIcon(HMENU hMenu, UINT id)
{
    int i;

    for (i = 0; i < ITEM_ICONS; i++)
    {
        if (g_icons[i].glyph && g_icons[i].menu == hMenu && g_icons[i].id == id)
            return g_icons[i].glyph;
    }

    return 0;
}

//
//	A menu's items made owner-drawn, each with a record of its text, unless an
//	item is drawn by its owner already or has a picture. Its background is the
//	palette's, and it has no room for Windows' check marks: they're drawn here.
//	FALSE if it's left as it is.
//
static BOOL ConvertMenu(HMENU hMenu)
{
    MENUINFO mi       = {sizeof(mi)};
    int      count    = GetMenuItemCount(hMenu);
    BOOL     chevrons = FALSE;
    BOOL     checks   = FALSE;
    int      i;

    if (count <= 0)
        return FALSE;

    for (i = 0; i < count; i++)
    {
        MENUITEMINFO mii = {sizeof(mii)};

        mii.fMask = MIIM_FTYPE | MIIM_DATA | MIIM_BITMAP | MIIM_SUBMENU | MIIM_STATE | MIIM_ID;

        if (!GetMenuItemInfo(hMenu, i, TRUE, &mii))
            return FALSE;

        if ((mii.fType & MFT_BITMAP) || mii.hbmpItem || (mii.dwItemData && !IsRecord(mii.dwItemData)) ||
            ((mii.fType & MFT_OWNERDRAW) && !IsRecord(mii.dwItemData)))
            return FALSE;

        if (mii.hSubMenu)
            chevrons = TRUE;

        if ((mii.fState & MFS_CHECKED) || (mii.fType & MFT_RADIOCHECK) || ItemIcon(hMenu, mii.wID))
            checks = TRUE;
    }

    for (i = 0; i < count; i++)
    {
        MENUITEMINFO mii    = {sizeof(mii)};
        ITEMRECORD  *record = &g_records[g_nNextRecord];

        g_nNextRecord = (g_nNextRecord + 1) % ITEM_RECORDS;

        mii.fMask      = MIIM_FTYPE | MIIM_STRING | MIIM_SUBMENU | MIIM_ID;
        mii.dwTypeData = record->text;
        mii.cch        = ITEM_TEXT;

        if (!GetMenuItemInfo(hMenu, i, TRUE, &mii))
            continue;

        if (mii.fType & MFT_SEPARATOR)
            record->text[0] = 0;

        record->type     = mii.fType & (MFT_SEPARATOR | MFT_RADIOCHECK);
        record->submenu  = mii.hSubMenu != 0;
        record->chevrons = chevrons;
        record->checks   = checks;
        record->icon     = (mii.fType & MFT_SEPARATOR) || mii.hSubMenu ? 0 : ItemIcon(hMenu, mii.wID);
        record->first    = i == 0;
        record->last     = i == count - 1;
        record->switcher = FALSE;

#if CHROME_STYLESWITCHER
        record->switcher = ChromeStyleSwitcherIs(hMenu, i);
#endif

        // the text stays, for screen readers and the access keys
        mii.fMask       = MIIM_FTYPE | MIIM_DATA;
        mii.fType      |= MFT_OWNERDRAW;
        mii.dwItemData  = (ULONG_PTR)record;
        SetMenuItemInfo(hMenu, i, TRUE, &mii);
    }

    mi.fMask = MIM_STYLE;
    GetMenuInfo(hMenu, &mi);

    mi.fMask    = MIM_STYLE | MIM_BACKGROUND;
    mi.dwStyle |= MNS_NOCHECK;
    mi.hbrBack  = g_hbrMenuBack;
    SetMenuInfo(hMenu, &mi);
    return TRUE;
}

//
//	A menu's window, as Windows 11 has it for its own menus: owner-drawn items
//	lose its rounded corners, and the shadow with them (a square one of the
//	class's takes its place), unless the window asks for them. Its border is
//	the palette's dividing line. Older Windows ignores both.
//
static void RoundMenuWindow(HWND hwnd)
{
    DWORD    corners = 3; // DWMWCP_ROUNDSMALL, as Windows' own menus
    COLORREF border  = g_itemColours.line;

    DwmSetWindowAttribute(hwnd, 33, &corners, sizeof(corners)); // DWMWA_WINDOW_CORNER_PREFERENCE
    DwmSetWindowAttribute(hwnd, 34, &border, sizeof(border));   // DWMWA_BORDER_COLOR
}

//
//	An item's room, as libadwaita's: 30px high, 12px each side of its text,
//	and a separator 6px above and below its line. In a menu with a check
//	mark or a radio item, each has a column for them at its left, and in a
//	menu with submenus one for a chevron at its right, so they line up; the
//	shortcut is 24px past the label.
//
static int CheckColumn(const ITEMRECORD *record)
{
    return record->checks ? Adw(16) + Adw(8) : 0;
}

static int ChevronColumn(const ITEMRECORD *record)
{
    return record->chevrons ? Adw(8) + Adw(16) : 0;
}

// libadwaita's 6px round a menu's items: above the first and below the last
// here, as their sides have it already
static int MenuPadding(const ITEMRECORD *record)
{
    return (record->first ? Adw(6) : 0) + (record->last ? Adw(6) : 0);
}

static void MeasureItem(HWND hwnd, MEASUREITEMSTRUCT *mis)
{
    ITEMRECORD *record = (ITEMRECORD *)mis->itemData;
    TCHAR      *tab;
    HDC         hdc;
    HGDIOBJ     hOld;
    RECT        rect = {0};
    int         width;

    MakeFonts(hwnd);

#if CHROME_STYLESWITCHER
    if (record->switcher)
    {
        ChromeStyleSwitcherMeasure(Adw, &mis->itemWidth, &mis->itemHeight);
        mis->itemHeight += MenuPadding(record);
        return;
    }
#endif

    if (record->type & MFT_SEPARATOR)
    {
        mis->itemWidth  = 0;
        mis->itemHeight = Adw(6) * 2 + 1 + MenuPadding(record);
        return;
    }

    hdc  = GetDC(hwnd);
    hOld = SelectObject(hdc, g_hItemFont);
    tab  = _tcschr(record->text, '\t');

    DrawText(hdc, record->text, tab ? (int)(tab - record->text) : -1, &rect, DT_SINGLELINE | DT_CALCRECT);
    width = rect.right;

    if (tab)
    {
        SetRectEmpty(&rect);
        DrawText(hdc, tab + 1, -1, &rect, DT_SINGLELINE | DT_CALCRECT | DT_NOPREFIX);
        width += Adw(24) + rect.right;
    }

    SelectObject(hdc, hOld);
    ReleaseDC(hwnd, hdc);

    mis->itemWidth  = Adw(6) + Adw(12) + CheckColumn(record) + width + ChevronColumn(record) + Adw(12) + Adw(6);
    mis->itemHeight = Adw(30) + MenuPadding(record);
}

// A glyph of the icon font, centred in rect
static void DrawGlyph(HDC hdc, RECT *rect, WCHAR fluent, char marlett, COLORREF colour)
{
    HGDIOBJ hOld = SelectObject(hdc, g_hGlyphFont);

    SetTextColor(hdc, colour);

    if (g_fFluent)
        DrawTextW(hdc, &fluent, 1, rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    else
        DrawTextA(hdc, &marlett, 1, rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SelectObject(hdc, hOld);
}

//
//	An item, as libadwaita's: a rounded fill under the pointer, 6px in from
//	the menu's sides, the label in the text's colour, the shortcut at the
//	right at 55%, and half as bright when it can't be chosen
//
static void DrawItem(HWND hwnd, DRAWITEMSTRUCT *dis)
{
    ITEMRECORD *record = (ITEMRECORD *)dis->itemData;
    HDC         hdc    = dis->hDC;
    RECT        whole  = dis->rcItem;
    RECT        item   = dis->rcItem;
    RECT        rect;
    BOOL        disabled = (dis->itemState & (ODS_GRAYED | ODS_DISABLED)) != 0;
    COLORREF    ink      = disabled ? Mix(g_itemColours.back, g_itemColours.text, 50) : g_itemColours.text;
    UINT        flags    = DT_SINGLELINE | DT_VCENTER;
    TCHAR      *tab;
    HGDIOBJ     hOld;
    int         radius;

    MakeFonts(hwnd);

    SetDCBrushColor(hdc, g_itemColours.back);
    FillRect(hdc, &whole, GetStockObject(DC_BRUSH));

    // the item, inside the menu's padding
    if (record->first)
        item.top += Adw(6);

    if (record->last)
        item.bottom -= Adw(6);

    rect = item;

#if CHROME_STYLESWITCHER
    if (record->switcher)
    {
        ChromeStyleSwitcherDraw(hdc, &item, &g_itemColours, Adw);
        ExcludeClipRect(hdc, whole.left, whole.top, whole.right, whole.bottom);
        return;
    }
#endif

    if (record->type & MFT_SEPARATOR)
    {
        rect.top    = (item.top + item.bottom) / 2;
        rect.bottom = rect.top + 1;
        SetDCBrushColor(hdc, g_itemColours.line);
        FillRect(hdc, &rect, GetStockObject(DC_BRUSH));
        ExcludeClipRect(hdc, whole.left, whole.top, whole.right, whole.bottom);
        return;
    }

    if ((dis->itemState & ODS_SELECTED) && !disabled)
    {
        radius = Adw(6) * 2;
        SetDCBrushColor(hdc, g_itemColours.hot);
        hOld = SelectObject(hdc, GetStockObject(NULL_PEN));
        SelectObject(hdc, GetStockObject(DC_BRUSH));
        RoundRect(hdc, item.left + Adw(6), item.top, item.right - Adw(6) + 1, item.bottom + 1, radius, radius);
        SelectObject(hdc, hOld);
    }

    SetBkMode(hdc, TRANSPARENT);

    // the check mark, or the radio item's dot, or its icon, dimmed as the
    // shortcut (Marlett has no icons)
    rect.left  = item.left + Adw(6) + Adw(12);
    rect.right = rect.left + Adw(16);

    if (dis->itemState & ODS_CHECKED)
    {
        if (record->type & MFT_RADIOCHECK)
            DrawGlyph(hdc, &rect, 0xE915, 'h', ink);
        else
            DrawGlyph(hdc, &rect, 0xE73E, 'a', ink);
    }
    else if (record->icon && g_fFluent)
    {
        DrawGlyph(hdc, &rect, record->icon, 0, Mix(g_itemColours.back, ink, 55));
    }

    // the chevron for a submenu
    rect.right = item.right - Adw(6) - Adw(12);
    rect.left  = rect.right - Adw(16);

    if (record->submenu)
        DrawGlyph(hdc, &rect, 0xE974, '8', ink);

    // the label, and the shortcut right-aligned before the chevron's column
    rect.left  = item.left + Adw(6) + Adw(12) + CheckColumn(record);
    rect.right = item.right - Adw(6) - Adw(12) - ChevronColumn(record);
    tab        = _tcschr(record->text, '\t');

    if (dis->itemState & ODS_NOACCEL)
        flags |= DT_HIDEPREFIX;

    hOld = SelectObject(hdc, g_hItemFont);
    SetTextColor(hdc, ink);
    DrawText(hdc, record->text, tab ? (int)(tab - record->text) : -1, &rect, flags | DT_LEFT);

    if (tab)
    {
        SetTextColor(hdc, Mix(g_itemColours.back, ink, 55));
        DrawText(hdc, tab + 1, -1, &rect, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);
    }

    SelectObject(hdc, hOld);

    // Windows draws a submenu's arrow after this: not over the item
    ExcludeClipRect(hdc, whole.left, whole.top, whole.right, whole.bottom);
}

//
//	A key pressed in a menu: the item it's the access key of. Chosen, if it's
//	the only one; otherwise the next of them is highlighted.
//
static LRESULT MenuChar(TCHAR key, HMENU hMenu)
{
    int count   = GetMenuItemCount(hMenu);
    int current = -1;
    int first   = -1;
    int next    = -1;
    int matches = 0;
    int i;

    for (i = 0; i < count; i++)
    {
        MENUITEMINFO mii = {sizeof(mii)};
        TCHAR        text[ITEM_TEXT];
        TCHAR       *amp;

        mii.fMask      = MIIM_STRING | MIIM_STATE;
        mii.dwTypeData = text;
        mii.cch        = ITEM_TEXT;

        if (!GetMenuItemInfo(hMenu, i, TRUE, &mii) || mii.dwTypeData == 0)
            continue;

        if (mii.fState & MFS_HILITE)
            current = i;

        for (amp = _tcschr(text, '&'); amp && amp[1] == '&'; amp = _tcschr(amp + 2, '&'))
            ;

        if (amp == 0 || amp[1] == 0 || CharUpper((LPTSTR)(UINT_PTR)amp[1]) != CharUpper((LPTSTR)(UINT_PTR)key))
            continue;

        matches++;

        if (first == -1)
            first = i;

        if (next == -1 && current != -1 && i > current)
            next = i;
    }

    if (matches == 0)
        return MAKELRESULT(0, MNC_IGNORE);

    if (matches == 1)
        return MAKELRESULT(first, MNC_EXECUTE);

    return MAKELRESULT(next != -1 ? next : first, MNC_SELECT);
}

// Is the menu one of those made owner-drawn here
static BOOL IsConverted(HMENU hMenu)
{
    MENUITEMINFO mii = {sizeof(mii)};

    mii.fMask = MIIM_FTYPE | MIIM_DATA;

    return GetMenuItemInfo(hMenu, 0, TRUE, &mii) && (mii.fType & MFT_OWNERDRAW) && IsRecord(mii.dwItemData);
}

//
//	A window that owns one of the menus: its items measured and drawn here, the
//	rest of what it's sent passed on
//
static LRESULT CALLBACK OwnerProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
    (void)data;

    switch (msg)
    {
    case WM_MEASUREITEM:
    {
        MEASUREITEMSTRUCT *mis = (MEASUREITEMSTRUCT *)lParam;

        if (mis->CtlType == ODT_MENU && IsRecord(mis->itemData))
        {
            MeasureItem(hwnd, mis);
            return TRUE;
        }

        break;
    }

    case WM_DRAWITEM:
    {
        DRAWITEMSTRUCT *dis = (DRAWITEMSTRUCT *)lParam;

        if (dis->CtlType == ODT_MENU && IsRecord(dis->itemData))
        {
            DrawItem(hwnd, dis);
            return TRUE;
        }

        break;
    }

    case WM_MENUCHAR:
        if (HIWORD(wParam) != MF_SYSMENU && IsConverted((HMENU)lParam))
            return MenuChar((TCHAR)LOWORD(wParam), (HMENU)lParam);

        break;

    case WM_NCDESTROY:
        RemoveWindowSubclass(hwnd, OwnerProc, id);
        break;
    }

    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

//
//	The thread's sent messages: a popup menu's window sized, and an item of one
//	of them measured, as they go to their windows
//
static LRESULT CALLBACK MenuHook(int code, WPARAM wParam, LPARAM lParam)
{
    CWPSTRUCT *cwp = (CWPSTRUCT *)lParam;

    if (code == HC_ACTION)
    {
        // changing a menu that's shown sizes its window again
        if (cwp->message == MN_SIZEWINDOW && !g_fConverting)
        {
            HMENU hMenu = (HMENU)SendMessage(cwp->hwnd, MN_GETHMENU, 0, 0);

            if (hMenu)
            {
                g_fConverting = TRUE;

                if (ConvertMenu(hMenu))
                {
                    RoundMenuWindow(cwp->hwnd);
#if CHROME_STYLESWITCHER
                    ChromeStyleSwitcherOpened(hMenu, Adw);
#endif
                }

                g_fConverting = FALSE;
            }
        }
#if CHROME_STYLESWITCHER
        else if (cwp->message == WM_UNINITMENUPOPUP)
        {
            ChromeStyleSwitcherClosed((HMENU)cwp->wParam);
        }
#endif
        else if (cwp->message == WM_MEASUREITEM)
        {
            MEASUREITEMSTRUCT *mis = (MEASUREITEMSTRUCT *)cwp->lParam;

            if (mis->CtlType == ODT_MENU && IsRecord(mis->itemData))
                SetWindowSubclass(cwp->hwnd, OwnerProc, 0, 0);
        }
    }

    return CallNextHookEx(g_hMenuHook, code, wParam, lParam);
}

void ChromeMenuItemsInit(void)
{
    if (g_hMenuHook == 0)
        g_hMenuHook = SetWindowsHookEx(WH_CALLWNDPROC, MenuHook, 0, GetCurrentThreadId());
}

// A menu shown as the palette changes (from View > Style's switcher): the new
// brush, border and items
static BOOL CALLBACK RepaintMenu(HWND hwnd, LPARAM lParam)
{
    TCHAR szClass[16];
    HMENU hMenu;

    GetClassName(hwnd, szClass, 16);

    if (lstrcmp(szClass, _T("#32768")) == 0 && (hMenu = (HMENU)SendMessage(hwnd, MN_GETHMENU, 0, 0)) != 0)
    {
        MENUINFO mi = {sizeof(mi)};

        mi.fMask   = MIM_BACKGROUND;
        mi.hbrBack = g_hbrMenuBack;
        SetMenuInfo(hMenu, &mi);
        RoundMenuWindow(hwnd);
        RedrawWindow(hwnd, 0, 0, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_UPDATENOW);
    }

    return TRUE;
}

void ChromeMenuItemsApply(const CHROMECOLOURS *colours)
{
    HBRUSH hbrOld = g_hbrMenuBack;

    // the menus shown from now on are given the new brush, and those shown
    // now too, before the old one goes
    g_itemColours = *colours;
    g_hbrMenuBack = CreateSolidBrush(colours->back);
    EnumThreadWindows(GetCurrentThreadId(), RepaintMenu, 0);

    if (hbrOld)
        DeleteObject(hbrOld);
}

#endif
