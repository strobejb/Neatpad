// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		InfoWindow.c
//
//	PURPOSE:	The document's information, from the (i) at the menu bar's
//				right, as the GTK app's (info.c): a popover under it, laid out
//				as GNOME's properties dialogs, in the palette's colours.
//
//				- At the top the file's name and folder: a click copies its
//				  path, and says so in the folder's place for a moment.
//				- Then a card of the language, the encoding and the line
//				  endings, each a menu: the status bar panes' own.
//				- Then a card of the size, the lines (counted so far, with the
//				  index link until they all are) and the characters.
//
//				Escape, a click outside it, or another window taking the
//				activation closes it. Tab and the arrows move between what
//				can be clicked, and Enter or Space clicks it. It reads the
//				document each time it paints, and repaints as the status bar
//				changes (InfoWindowRefresh).
//
//				It's drawn here rather than in chrome/: it's the feature
//				itself, not a common control's look, and without the chrome it
//				takes the system's colours.
//
#define STRICT

#include <windows.h>
#include <tchar.h>
#include <dwmapi.h>
#include "../../TextView/TextView.h"
#include "Neatpad.h"
#include "resource.h"
#include "chrome/Chrome.h"

#pragma comment(lib, "dwmapi.lib")

#define INFO_CLASS _T("NeatpadInfo")

// a click that copied the path says so this long
#define COPIED_TIMER 1
#define COPIED_MS 1500

// what can be clicked, and the rows that can't
enum
{
    ITEM_HEADING,
    ITEM_LANGUAGE,
    ITEM_ENCODING,
    ITEM_LINEFMT,
    ITEM_INDEX,
    ITEM_SIZE,
    ITEM_LINES,
    ITEM_CHARS,
    ITEM_COUNT,
    ITEM_NONE = -1
};

static HWND  g_hwndInfo;
static HWND  g_hwndOwner;
static RECT  g_items[ITEM_COUNT];
static RECT  g_cards[2];
static int   g_nHot     = ITEM_NONE;
static int   g_nPressed = ITEM_NONE;
static int   g_nFocus   = ITEM_NONE;
static BOOL  g_fFocusShown; // the keyboard's moved the focus, so it's ringed
static BOOL  g_fCopied;
static DWORD g_dwClosed; // when it last closed, so the (i) that closed it doesn't open it again

static HFONT g_hFont;
static HFONT g_hBold;
static HFONT g_hIcons;
static HFONT g_hSmallIcons;
static int   g_nCap;

static COLORREF Mix(COLORREF a, COLORREF b, int percent)
{
    return RGB(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * percent / 100,
               GetGValue(a) + (GetGValue(b) - GetGValue(a)) * percent / 100,
               GetBValue(a) + (GetBValue(b) - GetBValue(a)) * percent / 100);
}

// libadwaita's pixels, at this font's size: its cap height is 9.7 of them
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

//
//	The fonts: the menus' font, a bold one larger for the name, and the icon
//	font (Windows 11's, or Windows 10's) for the document and the chevrons
//
static HFONT IconFont(int height)
{
    HFONT   hFont = CreateFont(-height, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                               _T("Segoe Fluent Icons"));
    TCHAR   face[LF_FACESIZE] = _T("");
    HDC     hdc               = GetDC(0);
    HGDIOBJ old               = SelectObject(hdc, hFont);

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
    TEXTMETRIC       tm;
    GLYPHMETRICS     gm;
    MAT2             one = {{0, 1}, {0, 0}, {0, 0}, {0, 1}};
    HDC              hdc;
    HGDIOBJ          old;

    if (g_hFont)
        return;

    SystemParametersInfo(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    g_hFont = CreateFontIndirect(&ncm.lfMenuFont);

    hdc = GetDC(0);
    old = SelectObject(hdc, g_hFont);
    GetTextMetrics(hdc, &tm);

    if (GetGlyphOutline(hdc, 'H', GGO_METRICS, &gm, 0, 0, &one) != GDI_ERROR && gm.gmBlackBoxY > 0)
        g_nCap = gm.gmBlackBoxY;
    else
        g_nCap = (tm.tmHeight - tm.tmInternalLeading) * 7 / 10;

    SelectObject(hdc, old);
    ReleaseDC(0, hdc);

    // the name, as libadwaita's title-3: 20px bold, over 14.7px text
    ncm.lfMenuFont.lfHeight = MulDiv(ncm.lfMenuFont.lfHeight, 20, 15);
    ncm.lfMenuFont.lfWeight = FW_BOLD;
    g_hBold                 = CreateFontIndirect(&ncm.lfMenuFont);
    g_hIcons                = IconFont(Adw(48));
    g_hSmallIcons           = IconFont(Adw(12));
}

static void FreeFonts(void)
{
    DeleteObject(g_hFont);
    DeleteObject(g_hBold);
    DeleteObject(g_hIcons);
    DeleteObject(g_hSmallIcons);
    g_hFont = g_hBold = g_hIcons = g_hSmallIcons = 0;
}

static int LineHeight(HFONT hFont)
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
//	Where everything is, and how big the window is: as GNOME's properties
//	dialogs, 12px round the cards, rows 50px high
//
static SIZE Layout(void)
{
    int  width = Adw(360);
    int  pad   = Adw(12);
    int  y     = Adw(12);
    int  row   = Adw(50);
    SIZE size;
    int  i;

    // the heading: the icon, the name and the folder
    SetRect(&g_items[ITEM_HEADING], pad, y, width - pad,
            y + Adw(12) + Adw(48) + Adw(6) + LineHeight(g_hBold) + Adw(4) + LineHeight(g_hFont) + Adw(12));
    y = g_items[ITEM_HEADING].bottom + Adw(12);

    // the format's card
    SetRect(&g_cards[0], pad, y, width - pad, y + row * 3);

    for (i = 0; i < 3; i++)
        SetRect(&g_items[ITEM_LANGUAGE + i], pad, y + row * i, width - pad, y + row * (i + 1));

    y = g_cards[0].bottom + Adw(18);

    // the counts' card; the index link is placed as it's painted
    SetRect(&g_cards[1], pad, y, width - pad, y + row * 3);

    for (i = 0; i < 3; i++)
        SetRect(&g_items[ITEM_SIZE + i], pad, y + row * i, width - pad, y + row * (i + 1));

    SetRectEmpty(&g_items[ITEM_INDEX]);

    size.cx = width;
    size.cy = g_cards[1].bottom + pad;
    return size;
}

// Whether an item can be clicked now: the heading once there's a file, the
// link while there's one
static BOOL Clickable(int item)
{
    switch (item)
    {
    case ITEM_HEADING:
        return g_szFileName[0] != 0;

    case ITEM_LANGUAGE:
    case ITEM_ENCODING:
    case ITEM_LINEFMT:
        return TRUE;

    case ITEM_INDEX:
        return !IsRectEmpty(&g_items[ITEM_INDEX]);

    default:
        return FALSE;
    }
}

static int HitTest(POINT pt)
{
    int i;

    for (i = 0; i < ITEM_COUNT; i++)
    {
        // the link's in the lines' row, so ahead of it
        if (Clickable(i) && PtInRect(&g_items[i], pt))
            return i;
    }

    return ITEM_NONE;
}

//
//	Painting
//
static void RoundFill(HDC hdc, const RECT *rect, int radius, COLORREF fill)
{
    HGDIOBJ oldPen   = SelectObject(hdc, GetStockObject(NULL_PEN));
    HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(DC_BRUSH));

    SetDCBrushColor(hdc, fill);
    RoundRect(hdc, rect->left, rect->top, rect->right + 1, rect->bottom + 1, radius, radius);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
}

static void RoundFrame(HDC hdc, const RECT *rect, int radius, int width, COLORREF colour)
{
    HPEN    hPen     = CreatePen(PS_INSIDEFRAME, width, colour);
    HGDIOBJ oldPen   = SelectObject(hdc, hPen);
    HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(NULL_BRUSH));

    RoundRect(hdc, rect->left, rect->top, rect->right, rect->bottom, radius, radius);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(hPen);
}

static void Text(HDC hdc, HFONT hFont, const TCHAR *text, RECT *rect, UINT flags, COLORREF colour)
{
    HGDIOBJ old = SelectObject(hdc, hFont);

    SetTextColor(hdc, colour);
    DrawText(hdc, text, -1, rect, flags | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(hdc, old);
}

static int TextWidth(HDC hdc, HFONT hFont, const TCHAR *text)
{
    SIZE    size = {0};
    HGDIOBJ old  = SelectObject(hdc, hFont);

    GetTextExtentPoint32(hdc, text, lstrlen(text), &size);
    SelectObject(hdc, old);
    return size.cx;
}

// The hover and the pressed fill, and the keyboard's ring, round an item
static void ItemState(HDC hdc, int item, const CHROMECOLOURS *colours)
{
    RECT rect = g_items[item];

    if (item != ITEM_INDEX)
        InflateRect(&rect, -Adw(4), -Adw(4));

    if (item == g_nPressed && item == g_nHot)
        RoundFill(hdc, &rect, Adw(8) * 2, colours->pushed);
    else if (item == g_nHot && item != ITEM_INDEX)
        RoundFill(hdc, &rect, Adw(8) * 2, colours->hot);

    if (item == g_nFocus && g_fFocusShown && GetFocus() == g_hwndInfo)
    {
        RECT ring = rect;

        InflateRect(&ring, Adw(2), Adw(2));
        RoundFrame(hdc, &ring, Adw(10) * 2, Adw(2), colours->link);
    }
}

// A row of a card: its name at the left, its value at the right, and a
// chevron after a menu's
static void Row(HDC hdc, int item, const TCHAR *name, const TCHAR *value, BOOL menu, const CHROMECOLOURS *colours)
{
    RECT rect = g_items[item];

    ItemState(hdc, item, colours);
    InflateRect(&rect, -Adw(12), 0);
    Text(hdc, g_hFont, name, &rect, DT_LEFT | DT_VCENTER, colours->text);

    if (menu)
    {
        RECT chevron = rect;

        chevron.left = chevron.right - Adw(12);
        Text(hdc, g_hSmallIcons, L"\xE70D", &chevron, DT_CENTER | DT_VCENTER, colours->text);
        rect.right = chevron.left - Adw(8);
    }

    Text(hdc, g_hFont, value, &rect, DT_RIGHT | DT_VCENTER | DT_END_ELLIPSIS, menu ? colours->text : colours->subtext);
}

static void Divider(HDC hdc, const RECT *card, int y, COLORREF colour)
{
    RECT line = {card->left, y, card->right, y + 1};

    SetDCBrushColor(hdc, colour);
    FillRect(hdc, &line, GetStockObject(DC_BRUSH));
}

static void Paint(HDC hdc, const RECT *client)
{
    CHROMECOLOURS    colours;
    TEXTVIEWDOCSTATS stats;
    TVNINDEXINFO     index = {0};
    TCHAR            text[MAX_PATH + 64];
    TCHAR            size[32];
    TCHAR            count[32];
    COLORREF         card;
    UINT             format = TextView_GetLineFormat(g_hwndTextView);
    RECT             rect;
    int              i;

    Colours(&colours);

    // libadwaita's cards: a shade of the background, with a line round them
    card = Mix(colours.back, colours.text, colours.dark ? 6 : 3);

    if (!TextView_GetDocStats(g_hwndTextView, &stats))
        ZeroMemory(&stats, sizeof(stats));

    SetDCBrushColor(hdc, colours.back);
    FillRect(hdc, client, GetStockObject(DC_BRUSH));
    SetBkMode(hdc, TRANSPARENT);

    // the heading: the document's icon, its name and its folder
    ItemState(hdc, ITEM_HEADING, &colours);
    rect         = g_items[ITEM_HEADING];
    rect.top    += Adw(12);
    rect.bottom  = rect.top + Adw(48);
    Text(hdc, g_hIcons, L"\xE8A5", &rect, DT_CENTER | DT_VCENTER, colours.dim);

    rect         = g_items[ITEM_HEADING];
    rect.left   += Adw(12);
    rect.right  -= Adw(12);
    rect.top    += Adw(12) + Adw(48) + Adw(6);
    rect.bottom  = rect.top + LineHeight(g_hBold);
    Text(hdc, g_hBold, g_szFileName[0] ? g_szFileTitle : _T("Untitled"), &rect, DT_CENTER | DT_END_ELLIPSIS,
         colours.text);

    rect.top    = rect.bottom + Adw(4);
    rect.bottom = rect.top + LineHeight(g_hFont);

    if (g_fCopied)
    {
        Text(hdc, g_hFont, _T("Path copied"), &rect, DT_CENTER, colours.subtext);
    }
    else if (g_szFileName[0])
    {
        TCHAR *slash;

        lstrcpyn(text, g_szFileName, MAX_PATH);
        slash = _tcsrchr(text, '\\');

        if (slash)
            *(slash == text + 2 ? slash + 1 : slash) = 0;

        Text(hdc, g_hFont, text, &rect, DT_CENTER | DT_PATH_ELLIPSIS, colours.subtext);
    }
    else
    {
        Text(hdc, g_hFont, _T("Not saved"), &rect, DT_CENTER, colours.subtext);
    }

    // the cards
    for (i = 0; i < 2; i++)
    {
        RoundFill(hdc, &g_cards[i], Adw(12) * 2, card);
        RoundFrame(hdc, &g_cards[i], Adw(12) * 2, 1, colours.line);
        Divider(hdc, &g_cards[i], g_cards[i].top + Adw(50), colours.line);
        Divider(hdc, &g_cards[i], g_cards[i].top + Adw(50) * 2, colours.line);
    }

    // the format
    CurrentLanguageName(text);
    Row(hdc, ITEM_LANGUAGE, _T("Language"), text, TRUE, &colours);

    lstrcpy(text, EncodingName(TextView_GetFormat(g_hwndTextView)));

    if (TextView_GetFormat(g_hwndTextView) == NCP_UTF8 && TextView_GetBom(g_hwndTextView))
        lstrcat(text, _T(" with BOM"));

    Row(hdc, ITEM_ENCODING, _T("Encoding"), text, TRUE, &colours);

    // edits and further line counting can turn up line endings of another kind
    wsprintf(text, (stats.linebreaks_seen & ~format) ? _T("%s, mixed") : _T("%s"), LineFormatName(format));
    Row(hdc, ITEM_LINEFMT, _T("Line Endings"), text, TRUE, &colours);

    // the counts: the size in bytes too, once it's past a kilobyte
    FormatByteSize(size, ARRAYSIZE(size), stats.byte_count);
    FormatCount(count, ARRAYSIZE(count), stats.byte_count);

    if (stats.byte_count >= 1024)
        wsprintf(text, _T("%s (%s bytes)"), size, count);
    else
        lstrcpy(text, size);

    Row(hdc, ITEM_SIZE, _T("Size"), text, FALSE, &colours);

    // lines, as far as they're counted, with the index link until they all are
    TextView_GetIndexInfo(g_hwndTextView, &index);
    FormatCount(count, ARRAYSIZE(count), index.nLineCount);
    wsprintf(text, index.nPercent < 100 ? _T("%s so far") : _T("%s"), count);
    Row(hdc, ITEM_LINES, _T("Lines"), text, FALSE, &colours);

    SetRectEmpty(&g_items[ITEM_INDEX]);

    if (index.fIndexing || index.nPercent < 100)
    {
        TCHAR link[32];
        int   right = g_items[ITEM_LINES].right - Adw(12) - TextWidth(hdc, g_hFont, text) - Adw(12);
        int   width;

        if (index.fIndexing)
            wsprintf(link, _T("Indexing %u%%"), index.nPercent);
        else
            lstrcpy(link, _T("Index file"));

        width = TextWidth(hdc, g_hFont, link);
        SetRect(&g_items[ITEM_INDEX], right - width - Adw(6), g_items[ITEM_LINES].top + Adw(12), right + Adw(6),
                g_items[ITEM_LINES].bottom - Adw(12));
        ItemState(hdc, ITEM_INDEX, &colours);
        rect = g_items[ITEM_INDEX];
        Text(hdc, g_hFont, link, &rect, DT_CENTER | DT_VCENTER, colours.link);

        // underlined under the pointer, as a link
        if (g_nHot == ITEM_INDEX)
        {
            RECT line = {rect.left + Adw(6), (rect.top + rect.bottom) / 2 + LineHeight(g_hFont) / 2 - 1,
                         rect.right - Adw(6), 0};

            line.bottom = line.top + 1;
            SetDCBrushColor(hdc, colours.link);
            FillRect(hdc, &line, GetStockObject(DC_BRUSH));
        }
    }

    // characters (UTF-16 units, as the status bar counts them) once they're counted
    if (stats.char_count_known)
        FormatCount(text, ARRAYSIZE(text), stats.char_count);
    else
        lstrcpy(text, _T("Not counted yet"));

    Row(hdc, ITEM_CHARS, _T("Characters"), text, FALSE, &colours);
}

static void OnPaint(HWND hwnd)
{
    PAINTSTRUCT ps;
    RECT        client;
    HDC         hdc = BeginPaint(hwnd, &ps);
    HDC         mem;
    HBITMAP     hbm;
    HGDIOBJ     old;

    GetClientRect(hwnd, &client);
    mem = CreateCompatibleDC(hdc);
    hbm = CreateCompatibleBitmap(hdc, client.right, client.bottom);
    old = SelectObject(mem, hbm);

    Paint(mem, &client);
    BitBlt(hdc, 0, 0, client.right, client.bottom, mem, 0, 0, SRCCOPY);

    SelectObject(mem, old);
    DeleteObject(hbm);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

//
//	An item clicked, or Enter on it
//
static void CopyPath(HWND hwnd)
{
    int     len = lstrlen(g_szFileName) + 1;
    HGLOBAL hMem;

    if (g_szFileName[0] == 0 || !OpenClipboard(hwnd))
        return;

    EmptyClipboard();
    hMem = GlobalAlloc(GMEM_MOVEABLE, len * sizeof(TCHAR));

    if (hMem)
    {
        lstrcpy(GlobalLock(hMem), g_szFileName);
        GlobalUnlock(hMem);

        if (!SetClipboardData(CF_UNICODETEXT, hMem))
            GlobalFree(hMem);
    }

    CloseClipboard();

    g_fCopied = TRUE;
    SetTimer(hwnd, COPIED_TIMER, COPIED_MS, 0);
    InvalidateRect(hwnd, 0, FALSE);
}

static void Activate(HWND hwnd, int item)
{
    static const int parts[] = {STATUS_PART_LANGUAGE, STATUS_PART_ENCODING, STATUS_PART_LINEFMT};
    RECT             below;

    switch (item)
    {
    case ITEM_HEADING:
        CopyPath(hwnd);
        break;

    // the status bar pane's menu, under the row's right end
    case ITEM_LANGUAGE:
    case ITEM_ENCODING:
    case ITEM_LINEFMT:
        below = g_items[item];
        MapWindowPoints(hwnd, 0, (POINT *)&below, 2);
        below.right -= Adw(4);
        StatusMenuAt(g_hwndOwner, parts[item - ITEM_LANGUAGE], &below);
        break;

    case ITEM_INDEX:
        SendMessage(g_hwndOwner, WM_COMMAND, IDM_EDIT_INDEXFILE, 0);
        break;
    }

    if (IsWindow(hwnd))
        InvalidateRect(hwnd, 0, FALSE);
}

// Tab and the arrows: the next item that can be clicked
static void MoveFocus(HWND hwnd, int step)
{
    int item = g_nFocus;
    int i;

    for (i = 0; i < ITEM_COUNT; i++)
    {
        item = (item + step + ITEM_COUNT) % ITEM_COUNT;

        if (Clickable(item))
            break;
    }

    g_nFocus      = item;
    g_fFocusShown = TRUE;
    InvalidateRect(hwnd, 0, FALSE);
}

static void SetHot(HWND hwnd, int item)
{
    if (item != g_nHot)
    {
        g_nHot = item;
        InvalidateRect(hwnd, 0, FALSE);
    }
}

static LRESULT CALLBACK InfoProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    POINT pt = {(short)LOWORD(lParam), (short)HIWORD(lParam)};

    switch (msg)
    {
    case WM_PAINT:
        OnPaint(hwnd);
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_MOUSEMOVE:
    {
        TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, hwnd};

        TrackMouseEvent(&tme);
        SetHot(hwnd, HitTest(pt));
        return 0;
    }

    case WM_MOUSELEAVE:
        SetHot(hwnd, ITEM_NONE);
        return 0;

    case WM_LBUTTONDOWN:
        g_nPressed = HitTest(pt);
        SetCapture(hwnd);
        InvalidateRect(hwnd, 0, FALSE);
        return 0;

    case WM_LBUTTONUP:
    {
        int pressed = g_nPressed;

        g_nPressed = ITEM_NONE;
        ReleaseCapture();

        if (pressed != ITEM_NONE && pressed == HitTest(pt))
        {
            g_nFocus      = pressed;
            g_fFocusShown = FALSE;
            Activate(hwnd, pressed);
        }
        else
        {
            InvalidateRect(hwnd, 0, FALSE);
        }

        return 0;
    }

    case WM_KEYDOWN:
        switch (wParam)
        {
        case VK_ESCAPE:
            DestroyWindow(hwnd);
            return 0;

        case VK_TAB:
            MoveFocus(hwnd, GetKeyState(VK_SHIFT) < 0 ? -1 : 1);
            return 0;

        case VK_DOWN:
        case VK_UP:
            MoveFocus(hwnd, wParam == VK_UP ? -1 : 1);
            return 0;

        case VK_RETURN:
        case VK_SPACE:
            if (g_nFocus != ITEM_NONE && Clickable(g_nFocus))
                Activate(hwnd, g_nFocus);

            return 0;
        }

        break;

    case WM_TIMER:
        KillTimer(hwnd, COPIED_TIMER);
        g_fCopied = FALSE;
        InvalidateRect(hwnd, 0, FALSE);
        return 0;

    // the document's window keeps its title bar active, as under a popover;
    // anything else taking the activation closes it
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE)
        {
            PostMessage(hwnd, WM_CLOSE, 0, 0);
        }
        else
        {
            SendMessage(g_hwndOwner, WM_NCACTIVATE, TRUE, 0);
            SetFocus(hwnd);
        }

        return 0;

    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        g_hwndInfo = 0;
        g_dwClosed = GetTickCount();
        FreeFonts();
        return 0;
    }

    return DefWindowProc(hwnd, msg, wParam, lParam);
}

//
//	The (i) clicked: the popover under it, or closed if it's open
//
void ShowInfoWindow(HWND hwndMain)
{
    static BOOL registered;
    HMENU       hMenu  = GetMenu(hwndMain);
    RECT        anchor = {0};
    RECT        work;
    MONITORINFO mi = {sizeof(mi)};
    SIZE        size;
    int         x, y;
    int         i;

    if (g_hwndInfo)
    {
        DestroyWindow(g_hwndInfo);
        return;
    }

    // the click on the (i) that took the activation from it, and closed it
    if (GetTickCount() - g_dwClosed < 300)
        return;

    if (!registered)
    {
        WNDCLASSEX wc = {sizeof(wc)};

        wc.style         = CS_DROPSHADOW;
        wc.lpfnWndProc   = InfoProc;
        wc.hInstance     = GetModuleHandle(0);
        wc.hCursor       = LoadCursor(0, IDC_ARROW);
        wc.lpszClassName = INFO_CLASS;
        registered       = RegisterClassEx(&wc) != 0;
    }

    MakeFonts();
    size = Layout();

    // under the (i), its right edge at the button's; or at the window's top right
    for (i = 0; i < GetMenuItemCount(hMenu); i++)
    {
        if (GetMenuItemID(hMenu, i) == IDM_DOCINFO)
            GetMenuItemRect(hwndMain, hMenu, i, &anchor);
    }

    if (IsRectEmpty(&anchor))
    {
        GetClientRect(hwndMain, &anchor);
        MapWindowPoints(hwndMain, 0, (POINT *)&anchor, 2);
        anchor.bottom = anchor.top;
    }

    GetMonitorInfo(MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST), &mi);
    work = mi.rcWork;
    x    = max(work.left, min(anchor.right - size.cx, work.right - size.cx));
    y    = max(work.top, min(anchor.bottom + Adw(4), work.bottom - size.cy));

    g_hwndOwner   = hwndMain;
    g_nHot        = ITEM_NONE;
    g_nPressed    = ITEM_NONE;
    g_nFocus      = ITEM_NONE;
    g_fFocusShown = FALSE;
    g_fCopied     = FALSE;
    g_hwndInfo    = CreateWindowEx(WS_EX_TOOLWINDOW, INFO_CLASS, _T("Document Information"), WS_POPUP, x, y, size.cx,
                                   size.cy, hwndMain, 0, GetModuleHandle(0), 0);

    if (g_hwndInfo == 0)
    {
        FreeFonts();
        return;
    }

    // rounded, as Windows 11's menus, with a border of the dividing lines' colour
    {
        CHROMECOLOURS colours;
        DWORD         corners = 2; // DWMWCP_ROUND
        COLORREF      border;

        Colours(&colours);
        border = colours.line;
        DwmSetWindowAttribute(g_hwndInfo, 33, &corners, sizeof(corners)); // DWMWA_WINDOW_CORNER_PREFERENCE
        DwmSetWindowAttribute(g_hwndInfo, 34, &border, sizeof(border));   // DWMWA_BORDER_COLOR
    }

    ShowWindow(g_hwndInfo, SW_SHOW);
}

// The document, or how it's shown, changed: shown again, if it's open
void InfoWindowRefresh(void)
{
    if (g_hwndInfo)
        InvalidateRect(g_hwndInfo, 0, FALSE);
}
