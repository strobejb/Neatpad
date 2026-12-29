// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		Shortcuts.c
//
//	PURPOSE:	Help > Keyboard Shortcuts (Ctrl+?), as the GTK app's
//				(shortcuts-dialog.ui): its sections in its order, each a heading
//				over a card of rows, the action at the left and its keys at the
//				right as keycaps. Only what the Win32 app has is listed, in its
//				own keys: the accelerators (resource.rc), the text view's own
//				keys and the search bar's.
//
//				The rows are static controls, each named for its action and its
//				keys ("Undo: Ctrl+Z"), so a screen reader reads them, and drawn
//				here (SS_OWNERDRAW). They're in a view that scrolls, with an
//				overlay bar, when they're taller than most of the screen: the
//				wheel, the arrows, Page Up and Down, Home and End.
//
//				The view looks as Preferences' (Preferences.c) does, and scrolls
//				as it does: the rows are on a page that the view moves up and
//				down.
//
#define STRICT

#include <windows.h>
#include <tchar.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include "../../TextView/TextView.h"
#include "Neatpad.h"
#include "resource.h"
#include "chrome/Chrome.h"
#include "chrome/OverScroll.h"

#define VIEW_CLASS _T("NeatpadShortcutsView")
#define PAGE_CLASS _T("NeatpadShortcutsPage")

// The shortcuts: a section's title (with no keys), then its rows. Keys are
// joined with +, and a row's other keys follow a |.
typedef struct
{
    const TCHAR *title;
    const TCHAR *keys;
} SHORTCUT;

static const SHORTCUT g_shortcuts[] = {
    {_T("General"), 0},
    {_T("New Document"), _T("Ctrl+N")},
    {_T("New Window"), _T("Ctrl+Shift+N")},
    {_T("Close"), _T("Ctrl+W")},
    {_T("Preferences"), _T("Ctrl+,")},
    {_T("Keyboard Shortcuts"), _T("Ctrl+?")},
    {_T("Quit"), _T("Ctrl+Q")},

    {_T("Files"), 0},
    {_T("Open"), _T("Ctrl+O")},
    {_T("Open Previous File"), _T("Ctrl+Shift+R")},
    {_T("Go to File"), _T("Ctrl+P")},
    {_T("Find in Files"), _T("Ctrl+Shift+F")},
    {_T("Open Folder"), _T("Ctrl+Shift+O")},
    {_T("Folder Panel"), _T("F9")},
    {_T("Show in Explorer"), _T("Ctrl+Alt+R")},
    {_T("Save"), _T("Ctrl+S")},
    {_T("Save As"), _T("Ctrl+Shift+S")},

    {_T("Editing"), 0},
    {_T("Undo"), _T("Ctrl+Z")},
    {_T("Redo"), _T("Ctrl+Y|Ctrl+Shift+Z")},
    {_T("Cut"), _T("Ctrl+X")},
    {_T("Copy"), _T("Ctrl+C")},
    {_T("Paste"), _T("Ctrl+V")},
    {_T("Select All"), _T("Ctrl+A")},
    {_T("Insert or Overwrite"), _T("Insert")},
    {_T("Toggle Comment"), _T("Ctrl+/")},
    {_T("Indent Lines"), _T("Ctrl+]|Tab")},
    {_T("Outdent Lines"), _T("Ctrl+[|Shift+Tab")},
    {_T("Tidy Whitespace"), _T("Ctrl+Alt+W")},
    {_T("Align Lines"), _T("Ctrl+Alt+A")},
    {_T("Move Aligned Column Left"), _T("Ctrl+Alt+[")},
    {_T("Move Aligned Column Right"), _T("Ctrl+Alt+]")},
    {_T("Move Lines Up"), _T("Alt+Up")},
    {_T("Move Lines Down"), _T("Alt+Down")},
    {_T("Duplicate Lines"), _T("Ctrl+Shift+D")},

    {_T("Find"), 0},
    {_T("Find"), _T("Ctrl+F")},
    {_T("Find Next"), _T("F3")},
    {_T("Find Previous"), _T("Shift+F3|Ctrl+Shift+G")},
    {_T("Match Case"), _T("Alt+C")},
    {_T("Match Whole Word"), _T("Alt+W")},
    {_T("Regular Expressions"), _T("Alt+R")},
    {_T("Replace"), _T("Ctrl+H")},
    {_T("Go to Line"), _T("Ctrl+G|Ctrl+I")},
    {_T("Go to Matching Bracket"), _T("Ctrl+B")},

    {_T("View"), 0},
    {_T("Zoom In"), _T("Ctrl++")},
    {_T("Zoom Out"), _T("Ctrl+-")},
    {_T("Reset Zoom"), _T("Ctrl+0")},
};

#define FIRST_ID 100

static HWND          g_hwndView; // what scrolls: the page in it, moved up and down
static HWND          g_hwndPage; // the rows, all of them
static int           g_nCap;
static int           g_nPos;    // how far the view's scrolled
static int           g_nHeight; // the rows' height, all of them
static HFONT         g_hFont;
static HFONT         g_hHeading;
static HBRUSH        g_hbrBack;
static CHROMECOLOURS g_colours;
static RECT          g_cards[16]; // in the content's coordinates
static int           g_nCards;
static RECT          g_places[ARRAYSIZE(g_shortcuts)];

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

static COLORREF CardColour(void)
{
    return Mix(g_colours.back, g_colours.text, g_colours.dark ? 6 : 3);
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

    lf.lfWeight = FW_BOLD;
    g_hHeading  = CreateFontIndirect(&lf);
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

//
//	The layout, as libadwaita's: a heading over each card, cards 12px from the
//	sides and 18px apart, rows 46px high. Returns the content's height.
//
static int Layout(int width)
{
    int pad  = Adw(12);
    int row  = Adw(46);
    int text = FontHeight(g_hHeading);
    int y    = Adw(6);
    int i;

    g_nCards = 0;

    for (i = 0; i < ARRAYSIZE(g_shortcuts); i++)
    {
        if (g_shortcuts[i].keys == 0)
        {
            if (g_nCards > 0)
                y += Adw(18);

            SetRect(&g_places[i], pad + Adw(2), y, width - pad, y + text);
            y += text + Adw(12);

            SetRect(&g_cards[g_nCards++], pad, y, width - pad, y);
        }
        else
        {
            SetRect(&g_places[i], pad, y, width - pad, y + row);
            y                            += row;
            g_cards[g_nCards - 1].bottom  = y;
        }
    }

    return y + Adw(18);
}

// The rows where the layout puts them, on the page
static void PlaceControls(void)
{
    int i;

    for (i = 0; i < ARRAYSIZE(g_shortcuts); i++)
    {
        RECT *r = &g_places[i];

        SetWindowPos(GetDlgItem(g_hwndPage, FIRST_ID + i), 0, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

//
//	Painting: the cards, under the rows
//
static void RoundCard(HDC hdc, const RECT *rect, int radius, COLORREF fill, COLORREF border)
{
    HPEN    hPen     = CreatePen(PS_INSIDEFRAME, 1, border);
    HGDIOBJ oldPen   = SelectObject(hdc, hPen);
    HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(DC_BRUSH));

    SetDCBrushColor(hdc, fill);
    RoundRect(hdc, rect->left, rect->top, rect->right, rect->bottom, radius, radius);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(hPen);
}

static void OnPaint(HWND hwnd)
{
    PAINTSTRUCT  ps;
    HDC          target = BeginPaint(hwnd, &ps);
    HDC          hdc;
    HPAINTBUFFER buffer = BeginBufferedPaint(target, &ps.rcPaint, BPBF_COMPATIBLEBITMAP, 0, &hdc);
    RECT         client;
    int          i;

    if (buffer == 0)
        hdc = target;

    GetClientRect(hwnd, &client);
    FillRect(hdc, &client, g_hbrBack);

    for (i = 0; i < g_nCards; i++)
    {
        RECT card = g_cards[i];

        RoundCard(hdc, &card, Adw(12) * 2, CardColour(), g_colours.line);
    }

    if (buffer)
        EndBufferedPaint(buffer, TRUE);

    EndPaint(hwnd, &ps);
}

// One keycap: the key's name in a small rounded box, as GNOME's shortcut labels
static int Keycap(HDC hdc, const TCHAR *key, int len, int right, int middle, BOOL measure)
{
    SIZE size;
    int  height = Adw(26);
    int  width;
    RECT rect;

    GetTextExtentPoint32(hdc, key, len, &size);
    width = max(height, size.cx + Adw(8) * 2);

    if (!measure)
    {
        SetRect(&rect, right - width, middle - height / 2, right, middle - height / 2 + height);
        RoundCard(hdc, &rect, Adw(6) * 2, Mix(CardColour(), g_colours.text, g_colours.dark ? 10 : 6),
                  Mix(CardColour(), g_colours.text, 18));
        DrawText(hdc, key, len, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    return width;
}

// A row's keys, right to left from its right edge: each key a keycap, each
// other way of typing it after a slash
static void DrawKeys(HDC hdc, const TCHAR *keys, int right, int middle)
{
    TCHAR  copy[64];
    TCHAR *ways[4];
    int    count = 0;
    int    w;

    lstrcpyn(copy, keys, 64);
    ways[count++] = copy;

    for (w = 0; copy[w]; w++)
    {
        if (copy[w] == '|' && count < 4)
        {
            copy[w]       = 0;
            ways[count++] = copy + w + 1;
        }
    }

    for (w = count - 1; w >= 0; w--)
    {
        TCHAR *key   = ways[w];
        int    parts = 0;
        int    start[8];
        int    len[8];
        int    i;

        // the keys of one way, split at each + but a key that is one (Ctrl++)
        for (i = 0; key[i] && parts < 8;)
        {
            int at = i;

            while (key[i] && !(key[i] == '+' && i > at))
                i++;

            start[parts] = at;
            len[parts++] = i - at;

            if (key[i] == '+')
                i++;
        }

        for (i = parts - 1; i >= 0; i--)
        {
            right -= Keycap(hdc, key + start[i], len[i], right, middle, FALSE);

            if (i > 0)
                right -= Adw(4);
        }

        if (w > 0)
        {
            RECT slash = {right - Adw(20), middle - Adw(13), right, middle + Adw(13)};

            SetTextColor(hdc, g_colours.subtext);
            DrawText(hdc, _T("/"), 1, &slash, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SetTextColor(hdc, g_colours.text);
            right = slash.left;
        }
    }
}

static void DrawRowOn(const DRAWITEMSTRUCT *dis)
{
    const SHORTCUT *shortcut = &g_shortcuts[dis->CtlID - FIRST_ID];
    HDC             hdc      = dis->hDC;
    RECT            item     = dis->rcItem;
    RECT            card;
    RECT            rect;
    HGDIOBJ         old;
    int             i;

    // the row's part of its card: rounded at the card's ends, a line above it
    // but the first
    for (i = 0; i < g_nCards; i++)
    {
        if (g_places[dis->CtlID - FIRST_ID].top >= g_cards[i].top &&
            g_places[dis->CtlID - FIRST_ID].bottom <= g_cards[i].bottom)
            break;
    }

    card = g_cards[i];
    OffsetRect(&card, -g_places[dis->CtlID - FIRST_ID].left, -g_places[dis->CtlID - FIRST_ID].top);

    FillRect(hdc, &item, g_hbrBack);
    RoundCard(hdc, &card, Adw(12) * 2, CardColour(), g_colours.line);

    if (card.top < item.top)
    {
        RECT line = {item.left, item.top, item.right, item.top + 1};

        SetDCBrushColor(hdc, g_colours.line);
        FillRect(hdc, &line, GetStockObject(DC_BRUSH));
    }

    old = SelectObject(hdc, g_hFont);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, g_colours.text);

    rect = item;
    InflateRect(&rect, -Adw(12), 0);
    DrawText(hdc, shortcut->title, -1, &rect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    DrawKeys(hdc, shortcut->keys, rect.right, (item.top + item.bottom) / 2);
    SelectObject(hdc, old);
}

// Drawn off screen, then shown in one step, so a row never shows its card
// before its text
static void DrawRow(const DRAWITEMSTRUCT *dis)
{
    DRAWITEMSTRUCT copy   = *dis;
    HPAINTBUFFER   buffer = BeginBufferedPaint(dis->hDC, &dis->rcItem, BPBF_COMPATIBLEBITMAP, 0, &copy.hDC);

    DrawRowOn(buffer ? &copy : dis);

    if (buffer)
        EndBufferedPaint(buffer, TRUE);
}

//
//	The page, and the view it scrolls in
//
static LRESULT CALLBACK PageProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    // the strip at the right is the view's, as the pointer goes: there it
    // nears the overlay bar, which then widens
    case WM_NCHITTEST:
    {
        POINT pt = {(short)LOWORD(lParam), (short)HIWORD(lParam)};
        RECT  client;

        ScreenToClient(hwnd, &pt);
        GetClientRect(hwnd, &client);

        if (pt.x >= client.right - Adw(24))
            return HTTRANSPARENT;

        break;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
        OnPaint(hwnd);
        return 0;

    case WM_DRAWITEM:
        DrawRow((DRAWITEMSTRUCT *)lParam);
        return TRUE;

    case WM_CTLCOLORSTATIC:
        SetBkMode((HDC)wParam, TRANSPARENT);
        SetTextColor((HDC)wParam, g_colours.subtext);
        return (LRESULT)g_hbrBack;

    case WM_LBUTTONDOWN:
        SetFocus(g_hwndView);
        return 0;
    }

    return DefWindowProc(hwnd, msg, wParam, lParam);
}

// The page moved: Windows moves what's drawn, and what comes into view is
// drawn at once, off screen first, so nothing flickers
static void ScrollTo(HWND hwnd, int pos)
{
    SCROLLINFO si = {sizeof(si), SIF_ALL};
    RECT       client;

    GetClientRect(hwnd, &client);
    pos = max(0, min(pos, g_nHeight - client.bottom));

    if (pos != g_nPos)
    {
        g_nPos = pos;
        SetWindowPos(g_hwndPage, 0, 0, -pos, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        RedrawWindow(g_hwndPage, 0, 0, RDW_UPDATENOW | RDW_ALLCHILDREN);
    }

    si.nMin  = 0;
    si.nMax  = g_nHeight - 1;
    si.nPage = client.bottom;
    si.nPos  = g_nPos;
    OverSB_SetScrollInfo(hwnd, SB_VERT, &si, TRUE);
}

static LRESULT CALLBACK ViewProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    RECT client;
    int  line = Adw(46);

    GetClientRect(hwnd, &client);

    switch (msg)
    {
    case WM_CREATE:
        InitializeOverSB(hwnd);
        return 0;

    case WM_ERASEBKGND:
        return 1;

    // the arrows here, not between controls; Tab and Escape to the dialog
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS;

    case WM_LBUTTONDOWN:
        SetFocus(hwnd);
        return 0;

    case WM_MOUSEWHEEL:
        ScrollTo(hwnd, g_nPos - GET_WHEEL_DELTA_WPARAM(wParam) * line * 3 / WHEEL_DELTA);
        return 0;

    case WM_KEYDOWN:
        switch (wParam)
        {
        case VK_UP:
            ScrollTo(hwnd, g_nPos - line);
            return 0;

        case VK_DOWN:
            ScrollTo(hwnd, g_nPos + line);
            return 0;

        case VK_PRIOR:
            ScrollTo(hwnd, g_nPos - client.bottom + line);
            return 0;

        case VK_NEXT:
        case VK_SPACE:
            ScrollTo(hwnd, g_nPos + client.bottom - line);
            return 0;

        case VK_HOME:
            ScrollTo(hwnd, 0);
            return 0;

        case VK_END:
            ScrollTo(hwnd, g_nHeight);
            return 0;
        }

        break;

    // the overlay bar: clicked on its track, or its thumb dragged
    case WM_VSCROLL:
    {
        SCROLLINFO si = {sizeof(si), SIF_ALL};

        OverSB_GetScrollInfo(hwnd, SB_VERT, &si);

        switch (LOWORD(wParam))
        {
        case SB_PAGEUP:
            ScrollTo(hwnd, g_nPos - client.bottom + line);
            break;

        case SB_PAGEDOWN:
            ScrollTo(hwnd, g_nPos + client.bottom - line);
            break;

        case SB_LINEUP:
            ScrollTo(hwnd, g_nPos - line);
            break;

        case SB_LINEDOWN:
            ScrollTo(hwnd, g_nPos + line);
            break;

        case SB_THUMBTRACK:
        case SB_THUMBPOSITION:
            ScrollTo(hwnd, si.nTrackPos);
            break;
        }

        return 0;
    }

    case WM_DESTROY:
        UninitializeOverSB(hwnd);
        return 0;
    }

    return DefWindowProc(hwnd, msg, wParam, lParam);
}

// The view, its rows made and laid out to width: returns the rows' height
static int MakeView(HWND hwndParent, int width)
{
    static BOOL  registered;
    OVERSBCOLORS bars;
    int          i;

    if (!registered)
    {
        WNDCLASSEX wc = {sizeof(wc)};

        wc.lpfnWndProc   = ViewProc;
        wc.hInstance     = GetModuleHandle(0);
        wc.hCursor       = LoadCursor(0, IDC_ARROW);
        wc.lpszClassName = VIEW_CLASS;
        RegisterClassEx(&wc);
        wc.lpfnWndProc   = PageProc;
        wc.lpszClassName = PAGE_CLASS;
        registered       = RegisterClassEx(&wc) != 0;
    }

    g_nPos    = 0;
    g_nHeight = Layout(width);
    g_hwndView =
        CreateWindowEx(0, VIEW_CLASS, _T("Keyboard Shortcuts"), WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPCHILDREN, 0,
                       0, width, 0, hwndParent, 0, GetModuleHandle(0), 0);
    g_hwndPage = CreateWindowEx(0, PAGE_CLASS, 0, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0,
                                width, g_nHeight, g_hwndView, 0, GetModuleHandle(0), 0);
    SetWindowPos(g_hwndPage, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

    // each row's name, for screen readers: its action, then its keys
    for (i = 0; i < ARRAYSIZE(g_shortcuts); i++)
    {
        TCHAR name[128];
        DWORD style = WS_CHILD | WS_VISIBLE | SS_NOPREFIX;
        HWND  hwnd;
        int   k;

        if (g_shortcuts[i].keys)
        {
            wsprintf(name, _T("%s: %s"), g_shortcuts[i].title, g_shortcuts[i].keys);

            for (k = 0; name[k]; k++)
            {
                if (name[k] == '|')
                    name[k] = ',';
            }

            style |= SS_OWNERDRAW;
        }
        else
        {
            lstrcpy(name, g_shortcuts[i].title);
        }

        hwnd = CreateWindow(_T("STATIC"), name, style, 0, 0, 0, 0, g_hwndPage, (HMENU)(INT_PTR)(FIRST_ID + i),
                            GetModuleHandle(0), 0);
        SendMessage(hwnd, WM_SETFONT, (WPARAM)(g_shortcuts[i].keys ? g_hFont : g_hHeading), 0);
    }

    PlaceControls();

    bars.crTrack        = g_colours.back;
    bars.crThumb        = g_colours.dim;
    bars.crThumbHot     = g_colours.text;
    bars.crThumbPressed = g_colours.text;
    OverSB_SetColors(g_hwndView, &bars);
    return g_nHeight;
}

//
//	The dialog round the view
//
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
    HWND        hwndOwner = GetWindow(hwnd, GW_OWNER);
    MONITORINFO mi        = {sizeof(mi)};
    RECT        owner;
    RECT        rect;
    int         width;
    int         height;

    Colours(&g_colours);
    g_hbrBack = CreateSolidBrush(g_colours.back);
    MakeFonts();
    SetWindowText(hwnd, _T("Keyboard Shortcuts"));
    ColourTitleBar(hwnd);

    // as tall as the rows, but no more than most of the screen
    GetWindowRect(hwndOwner ? hwndOwner : GetDesktopWindow(), &owner);
    GetMonitorInfo(MonitorFromRect(&owner, MONITOR_DEFAULTTONEAREST), &mi);

    width  = Adw(440);
    height = min(MakeView(hwnd, width), (mi.rcWork.bottom - mi.rcWork.top) * 8 / 10 - GetSystemMetrics(SM_CYCAPTION));
    SetWindowPos(g_hwndView, 0, 0, 0, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    ScrollTo(g_hwndView, 0);

    SetRect(&rect, 0, 0, width, height);
    AdjustWindowRectEx(&rect, GetWindowLong(hwnd, GWL_STYLE), FALSE, GetWindowLong(hwnd, GWL_EXSTYLE));
    width  = rect.right - rect.left;
    height = rect.bottom - rect.top;
    SetWindowPos(hwnd, 0, max(mi.rcWork.left, (owner.left + owner.right - width) / 2),
                 max(mi.rcWork.top, (owner.top + owner.bottom - height) / 2), width, height,
                 SWP_NOZORDER | SWP_NOACTIVATE);

    SetFocus(g_hwndView);
}

static INT_PTR CALLBACK ShortcutsProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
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

    case WM_COMMAND:
        if (LOWORD(wParam) == IDCANCEL || LOWORD(wParam) == IDOK)
            EndDialog(hwnd, 0);

        return TRUE;

    case WM_DESTROY:
        DeleteObject(g_hFont);
        DeleteObject(g_hHeading);
        DeleteObject(g_hbrBack);
        g_hFont = g_hHeading = 0;
        g_hbrBack            = 0;
        g_hwndView           = 0;
        g_hwndPage           = 0;
        return FALSE;
    }

    return FALSE;
}

//
//	Help > Keyboard Shortcuts: modal, as About is, from an empty template
//
void ShowShortcutsDlg(HWND hwndParent)
{
    static struct
    {
        DLGTEMPLATE dlg;
        WORD        menu, wndclass, title;
    } tmpl = {
        {DS_MODALFRAME | WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, WS_EX_CONTROLPARENT, 0, 0, 0, 0, 0},
        0,
        0,
        0};

    BufferedPaintInit();
    DialogBoxIndirectParam(GetModuleHandle(0), &tmpl.dlg, hwndParent, ShortcutsProc, 0);
    BufferedPaintUnInit();
}
