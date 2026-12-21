// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		ChromeStyleSwitcher.c
//
//	PURPOSE:	View > Style's three styles as GNOME's style switcher: one row
//				of round swatches (follow the system, light, dark) in place of
//				three radio items, the current one ringed in the accent colour.
//
//				- Neatpad names the three commands, in order, and says which is
//				  current each time its menus open (ChromeStyleSwitcher). The
//				  first time, the second and third items are removed; the one
//				  left is the row, its text for screen readers. Its command is
//				  the circle a click or Enter would choose.
//
//				- ChromeMenuItems.c measures and draws the row with the other
//				  items, and says when its menu opens and closes.
//
//				- While that menu is open, and only then, a message filter on
//				  the menu's loop sees the pointer and the keys: it rings the
//				  circle under the pointer, gives the row that circle's command
//				  for a click, eats a click between circles, and moves between
//				  them with Left and Right while the row is highlighted (past
//				  the ends, the keys go on to the menu as usual).
//
//				Without it, or without the chrome, the three items stay.
//
#define STRICT

#include <windows.h>
#include <tchar.h>
#include "Chrome.h"

#if NEATPAD_CHROME && CHROME_MENUITEMS && CHROME_STYLESWITCHER

#define MN_GETHMENU 0x01E1

// the supersampling the circles are drawn at, for smooth edges
#define SCALE 4

static HMENU g_hSwitcherMenu; // the menu the row is in, and where
static int   g_nSwitcherPos;
static UINT  g_nFirst;   // the first style's command
static int   g_nCurrent; // the current style, 0 to 2
static BOOL  g_fEnabled;
static int   g_nHot = -1; // the circle under the pointer, or chosen by the keys
static HHOOK g_hFilter;

static COLORREF Mix(COLORREF a, COLORREF b, int percent)
{
    return RGB(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * percent / 100,
               GetGValue(a) + (GetGValue(b) - GetGValue(a)) * percent / 100,
               GetBValue(a) + (GetBValue(b) - GetBValue(a)) * percent / 100);
}

// The item with one of the commands, in hMenu or a menu inside it
static BOOL FindItem(HMENU hMenu, HMENU *found, int *pos)
{
    int count = GetMenuItemCount(hMenu);
    int i;

    for (i = 0; i < count; i++)
    {
        UINT  id  = GetMenuItemID(hMenu, i);
        HMENU sub = GetSubMenu(hMenu, i);

        if (id >= g_nFirst && id <= g_nFirst + 2)
        {
            *found = hMenu;
            *pos   = i;
            return TRUE;
        }

        if (sub && FindItem(sub, found, pos))
            return TRUE;
    }

    return FALSE;
}

// The row's command: the circle a click or Enter chooses
static void SetCommand(void)
{
    MENUITEMINFO mii = {sizeof(mii)};

    mii.fMask = MIIM_ID;
    mii.wID   = g_nFirst + (g_nHot >= 0 ? g_nHot : g_nCurrent);
    SetMenuItemInfo(g_hSwitcherMenu, g_nSwitcherPos, TRUE, &mii);
}

BOOL ChromeStyleSwitcher(HMENU hMenu, UINT first, int current, BOOL enabled)
{
    MENUITEMINFO mii = {sizeof(mii)};

    if (!ChromeEnabled())
        return FALSE;

    g_nFirst = first;

    // the first time: one row in place of the three items
    if (g_hSwitcherMenu == 0)
    {
        if (!FindItem(hMenu, &g_hSwitcherMenu, &g_nSwitcherPos))
            return FALSE;

        DeleteMenu(g_hSwitcherMenu, first + 2, MF_BYCOMMAND);
        DeleteMenu(g_hSwitcherMenu, first + 1, MF_BYCOMMAND);
        FindItem(g_hSwitcherMenu, &g_hSwitcherMenu, &g_nSwitcherPos);

        mii.fMask      = MIIM_STRING;
        mii.dwTypeData = _T("Style: Follow System, Light, Dark");
        SetMenuItemInfo(g_hSwitcherMenu, g_nSwitcherPos, TRUE, &mii);
    }

    g_nCurrent = current;
    g_fEnabled = enabled;
    g_nHot     = -1;

    mii.fMask  = MIIM_STATE;
    mii.fState = enabled ? MFS_ENABLED : MFS_GRAYED;
    SetMenuItemInfo(g_hSwitcherMenu, g_nSwitcherPos, TRUE, &mii);
    SetCommand();
    return TRUE;
}

BOOL ChromeStyleSwitcherIs(HMENU hMenu, int pos)
{
    return g_hSwitcherMenu && hMenu == g_hSwitcherMenu && pos == g_nSwitcherPos;
}

//
//	The row, as GTK's: 40px circles 18px apart, 6px above and below, a 2px
//	ring 2px out round the current one
//
void ChromeStyleSwitcherMeasure(int (*adw)(int), UINT *width, UINT *height)
{
    *width  = adw(6) + adw(12) + adw(40) * 3 + adw(18) * 2 + adw(12) + adw(6);
    *height = adw(6) + adw(40) + adw(6);
}

// The circle i's box, in the row's rect
static RECT CircleRect(const RECT *row, int i, int (*adw)(int))
{
    int  size = adw(40);
    int  cx   = (row->left + row->right) / 2 + (i - 1) * (size + adw(18));
    int  cy   = (row->top + row->bottom) / 2;
    RECT rect = {cx - size / 2, cy - size / 2, cx - size / 2 + size, cy - size / 2 + size};

    return rect;
}

static void Circle(HDC hdc, const RECT *r, COLORREF fill, COLORREF border, int pen)
{
    HPEN    hPen = CreatePen(PS_SOLID, pen, border);
    HGDIOBJ oldPen, oldBrush;

    SetDCBrushColor(hdc, fill);
    oldPen   = SelectObject(hdc, hPen);
    oldBrush = SelectObject(hdc, GetStockObject(DC_BRUSH));
    Ellipse(hdc, r->left, r->top, r->right, r->bottom);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(hPen);
}

static void Ring(HDC hdc, const RECT *r, int out, int width, COLORREF colour)
{
    HPEN    hPen = CreatePen(PS_SOLID, width, colour);
    HGDIOBJ oldPen, oldBrush;
    int     inset = -(out + width / 2);

    oldPen   = SelectObject(hdc, hPen);
    oldBrush = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Ellipse(hdc, r->left + inset, r->top + inset, r->right - inset, r->bottom - inset);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(hPen);
}

void ChromeStyleSwitcherDraw(HDC hdc, const RECT *row, const CHROMECOLOURS *colours, int (*adw)(int))
{
    static const COLORREF light = RGB(0xff, 0xff, 0xff);
    static const COLORREF dark  = RGB(0x1d, 0x1d, 0x20);

    int        w  = row->right - row->left;
    int        h  = row->bottom - row->top;
    BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), w * SCALE, -h * SCALE, 1, 32, BI_RGB}};
    void      *bits;
    HDC        mem  = CreateCompatibleDC(hdc);
    HBITMAP    hbm  = CreateDIBSection(hdc, &bi, DIB_RGB_COLORS, &bits, 0, 0);
    HGDIOBJ    old  = SelectObject(mem, hbm);
    RECT       area = {0, 0, w * SCALE, h * SCALE};
    RECT       box  = {0, 0, w, h};
    int        i;

    // greyed out: everything halfway to the menu's background
#define INK(c) (g_fEnabled ? (c) : Mix(colours->back, (c), 45))

    // GTK's border is 15% black, which a dark menu can't show: there, 20% white
#define EDGE(c) INK(colours->dark ? Mix((c), RGB(0xff, 0xff, 0xff), 20) : Mix((c), 0, 15))

    SetDCBrushColor(mem, colours->back);
    FillRect(mem, &area, GetStockObject(DC_BRUSH));

    for (i = 0; i < 3; i++)
    {
        RECT r = CircleRect(&box, i, adw);
        HRGN half;

        r.left   *= SCALE;
        r.top    *= SCALE;
        r.right  *= SCALE;
        r.bottom *= SCALE;

        if (i == 2)
        {
            Circle(mem, &r, INK(dark), EDGE(dark), SCALE);
        }
        else
        {
            Circle(mem, &r, INK(light), EDGE(light), SCALE);

            // following the system: dark below the diagonal, as GTK's
            if (i == 0)
            {
                POINT tri[3] = {{r.right, r.top}, {r.right, r.bottom}, {r.left, r.bottom}};

                half = CreatePolygonRgn(tri, 3, WINDING);
                SelectClipRgn(mem, half);
                Circle(mem, &r, INK(dark), EDGE(dark), SCALE);
                SelectClipRgn(mem, 0);
                DeleteObject(half);
            }
        }

        if (i == g_nCurrent && g_fEnabled)
            Ring(mem, &r, adw(2) * SCALE, adw(2) * SCALE, colours->link);
        else if (i == g_nHot && g_fEnabled)
            Ring(mem, &r, adw(2) * SCALE, adw(2) * SCALE, Mix(colours->back, colours->text, 30));
    }

#undef INK
#undef EDGE

    SetStretchBltMode(hdc, HALFTONE);
    SetBrushOrgEx(hdc, 0, 0, 0);
    StretchBlt(hdc, row->left, row->top, w, h, mem, 0, 0, w * SCALE, h * SCALE, SRCCOPY);

    SelectObject(mem, old);
    DeleteObject(hbm);
    DeleteDC(mem);
}

//
//	While the row's menu is open: the pointer and the keys over it
//
static int (*g_adw)(int);

// The row's rect on the screen, and its menu's window
static BOOL RowRect(RECT *rect, HWND *hwnd)
{
    if (!GetMenuItemRect(0, g_hSwitcherMenu, g_nSwitcherPos, rect))
        return FALSE;

    {
        POINT centre = {(rect->left + rect->right) / 2, (rect->top + rect->bottom) / 2};

        *hwnd = WindowFromPoint(centre);
    }

    return TRUE;
}

static int HitCircle(const RECT *row, POINT pt)
{
    int i;

    for (i = 0; i < 3; i++)
    {
        RECT r      = CircleRect(row, i, g_adw);
        int  radius = (r.right - r.left) / 2 + g_adw(4);
        int  dx     = pt.x - (r.left + r.right) / 2;
        int  dy     = pt.y - (r.top + r.bottom) / 2;

        if (dx * dx + dy * dy <= radius * radius)
            return i;
    }

    return -1;
}

static void SetHot(int hot)
{
    RECT row;
    HWND hwnd;

    if (hot == g_nHot)
        return;

    g_nHot = hot;
    SetCommand();

    if (RowRect(&row, &hwnd) && hwnd)
    {
        MapWindowPoints(0, hwnd, (POINT *)&row, 2);
        InvalidateRect(hwnd, &row, FALSE);
    }
}

// The style's command, sent to the window the menu is for while the menu stays
// open: it repaints the open menus in the new colours
static void Apply(int style)
{
    g_nCurrent = style;
    g_nHot     = style;
    SetCommand();
    SendMessage(GetActiveWindow(), WM_COMMAND, g_nFirst + style, 0);
}

// Where the pointer is, on the screen: the message's own position, or else
// its lParam (on the screen for the non-client messages, else in the
// window's client area), whichever is over the row
static POINT MessagePoint(const MSG *msg, const RECT *row)
{
    POINT pt = {(short)LOWORD(msg->lParam), (short)HIWORD(msg->lParam)};

    if (PtInRect(row, msg->pt))
        return msg->pt;

    if (msg->message < WM_NCMOUSEMOVE || msg->message > WM_NCMBUTTONDBLCLK)
        ClientToScreen(msg->hwnd, &pt);

    return PtInRect(row, pt) ? pt : msg->pt;
}

static LRESULT CALLBACK FilterHook(int code, WPARAM wParam, LPARAM lParam)
{
    MSG *msg = (MSG *)lParam;
    RECT row;
    HWND hwnd;

    if (code == MSGF_MENU && g_fEnabled && RowRect(&row, &hwnd))
    {
        POINT pt = MessagePoint(msg, &row);

        switch (msg->message)
        {
        case WM_MOUSEMOVE:
        case WM_NCMOUSEMOVE:
            SetHot(PtInRect(&row, pt) ? HitCircle(&row, pt) : -1);
            break;

        // the row's clicks are its own, so the menu stays open: a click on
        // a circle applies its style at once, as GNOME's switcher does
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
        case WM_LBUTTONUP:
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
        case WM_NCLBUTTONUP:
            if (PtInRect(&row, pt))
            {
                int hit = HitCircle(&row, pt);

                if ((msg->message == WM_LBUTTONUP || msg->message == WM_NCLBUTTONUP) && hit >= 0)
                    Apply(hit);

                return TRUE;
            }
            break;

        // Enter applies too, and Escape closes the menu as usual
        case WM_KEYDOWN:
            if (msg->wParam == VK_RETURN && (GetMenuState(g_hSwitcherMenu, g_nSwitcherPos, MF_BYPOSITION) & MF_HILITE))
            {
                Apply(g_nHot >= 0 ? g_nHot : g_nCurrent);
                return TRUE;
            }

            // Left and Right while the row's highlighted, but not past the ends
            if ((msg->wParam == VK_LEFT || msg->wParam == VK_RIGHT) &&
                (GetMenuState(g_hSwitcherMenu, g_nSwitcherPos, MF_BYPOSITION) & MF_HILITE))
            {
                int from = g_nHot >= 0 ? g_nHot : g_nCurrent;
                int to   = from + (msg->wParam == VK_LEFT ? -1 : 1);

                if (to >= 0 && to <= 2)
                {
                    SetHot(to);
                    return TRUE;
                }
            }
            break;
        }
    }

    return CallNextHookEx(g_hFilter, code, wParam, lParam);
}

void ChromeStyleSwitcherOpened(HMENU hMenu, int (*adw)(int))
{
    if (hMenu != g_hSwitcherMenu || g_hFilter)
        return;

    g_adw     = adw;
    g_hFilter = SetWindowsHookEx(WH_MSGFILTER, FilterHook, 0, GetCurrentThreadId());
}

void ChromeStyleSwitcherClosed(HMENU hMenu)
{
    if (hMenu != g_hSwitcherMenu || g_hFilter == 0)
        return;

    UnhookWindowsHookEx(g_hFilter);
    g_hFilter = 0;
    g_nHot    = -1;
}

#endif
