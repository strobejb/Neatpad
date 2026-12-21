// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		Preferences.c
//
//	PURPOSE:	View > Preferences (Ctrl+,), as the GTK app's preferences.c
//				(libadwaita's AdwPreferencesDialog): one page, in a view that
//				scrolls with an overlay bar when it's taller than most of the
//				screen. Keyboard Shortcuts is a window of its own (Shortcuts.c).
//
//				The page has GTK's groups in GTK's order, each a heading
//				over a card of rows, then a Windows group (Explorer's "Open with
//				Neatpad") and Restore Defaults. A row is a real control, the
//				whole row clicked as GTK's are: a check box drawn as a switch
//				(custom draw), an owner-drawn button for a choice, or a label, a
//				number to type and its - and + buttons. The rows are on a page
//				the view moves up and down as it scrolls. Each change applies at once and is saved, as GNOME's
//				do: there's no OK or Cancel, and Escape closes the window.
//
//				The colours are the palette's (Chrome.c), or the system's without
//				the chrome, and the window's drawn again as the palette changes.
//
#define STRICT

#include <windows.h>
#include <tchar.h>
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include "../../TextView/TextView.h"
#include "Neatpad.h"
#include "Palettes.h"
#include "resource.h"
#include "chrome/Chrome.h"
#include "chrome/OverScroll.h"

#pragma comment(lib, "comdlg32.lib")

#define VIEW_CLASS _T("NeatpadPreferencesView")
#define PAGE_CLASS _T("NeatpadPreferencesPage")

enum
{
    ROW_HEADING,  // a group's title, over its card
    ROW_SWITCH,   // a setting on or off
    ROW_SPIN,     // a number, typed or stepped
    ROW_FONT,     // the editor's font, picked with ChooseFont
    ROW_PALETTE,  // the palette, picked from a menu
    ROW_EXPLORER, // Explorer's "Open with Neatpad", on or off
    ROW_RESTORE   // Restore Defaults, below the cards
};

typedef struct
{
    int          kind;
    const TCHAR *title;
    const TCHAR *subtitle;
    LONG        *setting;
    int          min, max; // a number's range
    LONG        *enabled;  // the switch a number depends on
} ROW;

static const ROW g_rows[] = {
    {ROW_HEADING, _T("Appearance")},
    {ROW_PALETTE, _T("Palette")},
    {ROW_FONT, _T("Editor Font")},
    {ROW_SPIN, _T("Extra Line Spacing"), _T("Pixels between lines"), &g_nLineSpacing, 0, MAX_LINE_SPACING},
    {ROW_SWITCH, _T("Status Bar"), 0, (LONG *)&g_fShowStatusbar},

    {ROW_HEADING, _T("Margin")},
    {ROW_SWITCH, _T("Line Numbers"), 0, (LONG *)&g_fLineNumbers},
    {ROW_SWITCH, _T("Change Indicators"), _T("Mark changed and deleted lines"), (LONG *)&g_fChangeIndicators},

    {ROW_HEADING, _T("Highlighting")},
    {ROW_SWITCH, _T("Current Line"), 0, (LONG *)&g_nHLCurLine},
    {ROW_SWITCH, _T("Changed Text"), _T("Colour text typed since the file was opened"), (LONG *)&g_fHighlightChanges},
    {ROW_SWITCH, _T("Long Lines"), 0, (LONG *)&g_fLongLines},
    {ROW_SPIN, _T("Long Line Column"), 0, (LONG *)&g_nLongLineLimit, 1, 999, (LONG *)&g_fLongLines},

    {ROW_HEADING, _T("Indentation")},
    {ROW_SPIN, _T("Tab Width"), 0, &g_nTabWidth, 1, TV_MAX_TAB_WIDTH},
    {ROW_SWITCH, _T("Insert Spaces Instead of Tabs"), 0, (LONG *)&g_fInsertSpaces},
    {ROW_SWITCH, _T("Automatic Indentation"), 0, (LONG *)&g_fAutoIndent},

    {ROW_HEADING, _T("Filter")},
    {ROW_SPIN, _T("Context Lines"), _T("Lines shown before and after each match"), &g_nFilterContext, 0,
     TV_MAX_FILTER_CONTEXT},

    {ROW_HEADING, _T("Behavior")},
    {ROW_SWITCH, _T("Restore Session"), _T("Keep unsaved changes when a window closes, to come back as the file opens"),
     (LONG *)&g_fRestoreSession},
    {ROW_SWITCH, _T("Remember Last Folder"), _T("Show the folder last opened as Neatpad starts"),
     (LONG *)&g_fRememberFolder},

    {ROW_HEADING, _T("Windows")},
    {ROW_EXPLORER, _T("Open with Neatpad"), _T("In Explorer's menu for every file, for your account only")},

    {ROW_RESTORE, _T("&Restore Defaults")},
};

#define ROW_COUNT ARRAYSIZE(g_rows)

// Each row's controls: the row, and a number's box and its - and + buttons
enum
{
    PART_ROW,
    PART_EDIT,
    PART_LESS,
    PART_MORE,
    PART_COUNT
};

#define FIRST_ID 100
#define ROW_ID(i, part) (FIRST_ID + (i) * PART_COUNT + (part))

static HWND          g_hwndDlg;
static HWND          g_hwndView; // what scrolls: the page in it, moved up and down
static HWND          g_hwndPage; // the rows, all of them
static HWND          g_hwndHot;  // the control under the pointer
static int           g_nCap;
static int           g_nPos;    // how far the page is scrolled
static int           g_nHeight; // the page's height
static BOOL          g_fExplorer;
static BOOL          g_fSetting; // a number's text is being set, not typed
static HFONT         g_hFont;
static HFONT         g_hSubtitle;
static HFONT         g_hHeading;
static HFONT         g_hIcons;
static HBRUSH        g_hbrBack;
static HBRUSH        g_hbrCard;
static CHROMECOLOURS g_colours;
static RECT          g_places[ROW_COUNT]; // in the page's coordinates
static RECT          g_cards[16];
static int           g_nCards;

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

static void MakeBrushes(void)
{
    Colours(&g_colours);
    g_hbrBack = CreateSolidBrush(g_colours.back);
    g_hbrCard = CreateSolidBrush(CardColour());
}

static void FreeBrushes(void)
{
    DeleteObject(g_hbrBack);
    DeleteObject(g_hbrCard);
    g_hbrBack = g_hbrCard = 0;
}

//
//	Fonts and sizes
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

    // a subtitle a little smaller, as libadwaita's
    lf.lfHeight = MulDiv(ncm.lfMessageFont.lfHeight, 9, 10);
    g_hSubtitle = CreateFontIndirect(&lf);

    lf.lfHeight = ncm.lfMessageFont.lfHeight;
    lf.lfWeight = FW_BOLD;
    g_hHeading  = CreateFontIndirect(&lf);
    g_hIcons    = IconFont(Adw(16));
}

static void FreeFonts(void)
{
    DeleteObject(g_hFont);
    DeleteObject(g_hSubtitle);
    DeleteObject(g_hHeading);
    DeleteObject(g_hIcons);
    g_hFont = g_hSubtitle = g_hHeading = g_hIcons = 0;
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

static int TextWidth(HFONT hFont, const TCHAR *text)
{
    RECT    rect = {0};
    HDC     hdc  = GetDC(0);
    HGDIOBJ old  = SelectObject(hdc, hFont);

    DrawText(hdc, text, -1, &rect, DT_CALCRECT | DT_SINGLELINE | DT_HIDEPREFIX);
    SelectObject(hdc, old);
    ReleaseDC(0, hdc);
    return rect.right;
}

//
//	The Editor page's layout, as libadwaita's: a heading over each card,
//	cards 24px from the sides and groups 24px apart, rows 50px high (64 with a
//	subtitle). Returns the page's height.
//
static int RowHeight(const ROW *row)
{
    return Adw(row->subtitle ? 64 : 50);
}

static int Layout(int width)
{
    int pad  = Adw(24);
    int text = FontHeight(g_hHeading);
    int y    = Adw(12);
    int i;

    g_nCards = 0;

    for (i = 0; i < ROW_COUNT; i++)
    {
        const ROW *row = &g_rows[i];

        if (row->kind == ROW_HEADING)
        {
            if (g_nCards > 0)
                y += Adw(24);

            SetRect(&g_places[i], pad + Adw(2), y, width - pad, y + text);
            y += text + Adw(12);

            SetRect(&g_cards[g_nCards++], pad, y, width - pad, y);
        }
        else if (row->kind == ROW_RESTORE)
        {
            int w = TextWidth(g_hFont, row->title) + Adw(32) * 2;

            y += Adw(24);
            SetRect(&g_places[i], (width - w) / 2, y, (width + w) / 2, y + Adw(34));
            y += Adw(34);
        }
        else
        {
            SetRect(&g_places[i], pad, y, width - pad, y + RowHeight(row));
            y                            += RowHeight(row);
            g_cards[g_nCards - 1].bottom  = y;
        }
    }

    return y + Adw(24);
}

// Where a part of a row goes, in the page's coordinates: a number's row is
// its label, then its box and buttons at the right
static RECT PartPlace(int i, int part)
{
    RECT place = g_places[i];
    int  mid   = (place.top + place.bottom) / 2;
    int  more  = place.right - Adw(12);
    int  less  = more - Adw(34) - Adw(6);
    int  edit  = less - Adw(34) - Adw(6);
    int  fh    = FontHeight(g_hFont);
    RECT rect;

    if (g_rows[i].kind != ROW_SPIN)
        return place;

    switch (part)
    {
    case PART_MORE:
        SetRect(&rect, more - Adw(34), mid - Adw(17), more, mid + Adw(17));
        break;

    case PART_LESS:
        SetRect(&rect, less - Adw(34), mid - Adw(17), less, mid + Adw(17));
        break;

    case PART_EDIT:
        SetRect(&rect, edit - Adw(48), mid - fh / 2, edit, mid - fh / 2 + fh);
        break;

    default:
        rect       = place;
        rect.right = edit - Adw(48) - Adw(12);
        break;
    }

    return rect;
}

// The controls where the layout puts them, on the page
static void PlaceControls(void)
{
    HDWP hdwp = BeginDeferWindowPos(ROW_COUNT * PART_COUNT);
    int  i, part;

    for (i = 0; i < ROW_COUNT; i++)
    {
        for (part = 0; part < PART_COUNT; part++)
        {
            HWND hwnd = GetDlgItem(g_hwndPage, ROW_ID(i, part));
            RECT r    = PartPlace(i, part);

            if (hwnd)
                hdwp = DeferWindowPos(hdwp, hwnd, 0, r.left, r.top, r.right - r.left, r.bottom - r.top,
                                      SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }

    EndDeferWindowPos(hdwp);
}

//
//	Painting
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

static void FocusRing(HDC hdc, const RECT *rect, int radius)
{
    HPEN    hPen     = CreatePen(PS_INSIDEFRAME, Adw(2), g_colours.link);
    HGDIOBJ oldPen   = SelectObject(hdc, hPen);
    HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(NULL_BRUSH));

    RoundRect(hdc, rect->left, rect->top, rect->right, rect->bottom, radius, radius);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(hPen);
}

//
//	A control's part of the page, in its own coordinates: the background, its
//	card (rounded at the card's ends) in the colour given, and the line above
//	each row but a card's first
//
static void PaintPart(HDC hdc, HWND hwndCtl, const RECT *item, COLORREF fill)
{
    RECT at;
    int  c, i;

    GetWindowRect(hwndCtl, &at);
    MapWindowPoints(0, g_hwndPage, (POINT *)&at, 2);
    FillRect(hdc, item, g_hbrBack);

    for (c = 0; c < g_nCards; c++)
    {
        RECT card = g_cards[c];

        if (at.top < card.top || at.bottom > card.bottom)
            continue;

        OffsetRect(&card, -at.left, -at.top);
        RoundFill(hdc, &card, Adw(12) * 2, fill, g_colours.line);

        for (i = 0; i < ROW_COUNT; i++)
        {
            if (g_places[i].top > g_cards[c].top && g_places[i].top < g_cards[c].bottom)
            {
                RECT line = {card.left, g_places[i].top - at.top, card.right, g_places[i].top - at.top + 1};

                SetDCBrushColor(hdc, g_colours.line);
                FillRect(hdc, &line, GetStockObject(DC_BRUSH));
            }
        }

        break;
    }
}

// The page: its cards, under the controls, and the ring round a number's box
// while it has the focus
static void OnPaint(HWND hwnd)
{
    PAINTSTRUCT  ps;
    HDC          target = BeginPaint(hwnd, &ps);
    HWND         focus  = GetFocus();
    HDC          hdc;
    HPAINTBUFFER buffer = BeginBufferedPaint(target, &ps.rcPaint, BPBF_COMPATIBLEBITMAP, 0, &hdc);
    RECT         client;
    int          c, i;

    if (buffer == 0)
        hdc = target;

    GetClientRect(hwnd, &client);
    FillRect(hdc, &client, g_hbrBack);

    for (c = 0; c < g_nCards; c++)
    {
        RECT card = g_cards[c];

        RoundFill(hdc, &card, Adw(12) * 2, CardColour(), g_colours.line);

        for (i = 0; i < ROW_COUNT; i++)
        {
            if (g_places[i].top > g_cards[c].top && g_places[i].top < g_cards[c].bottom)
            {
                RECT line = {card.left, g_places[i].top, card.right, g_places[i].top + 1};

                SetDCBrushColor(hdc, g_colours.line);
                FillRect(hdc, &line, GetStockObject(DC_BRUSH));
            }
        }
    }

    if (focus && GetParent(focus) == hwnd && (GetDlgCtrlID(focus) - FIRST_ID) % PART_COUNT == PART_EDIT)
    {
        RECT rect;

        GetWindowRect(focus, &rect);
        MapWindowPoints(0, hwnd, (POINT *)&rect, 2);
        InflateRect(&rect, Adw(6), Adw(6));
        FocusRing(hdc, &rect, Adw(8) * 2);
    }

    if (buffer)
        EndBufferedPaint(buffer, TRUE);

    EndPaint(hwnd, &ps);
}

// A switch, as libadwaita's: a pill, the accent's colour while it's on, its
// white knob at the right then. Drawn four times the size and shrunk, so its
// edges are smooth.
#define SCALE 4

static void DrawSwitch(HDC hdc, int right, int middle, BOOL on, BOOL enabled, COLORREF under)
{
    int        w    = Adw(46);
    int        h    = Adw(26);
    int        knob = h - Adw(6);
    BITMAPINFO bi   = {{sizeof(BITMAPINFOHEADER), w * SCALE, -h * SCALE, 1, 32, BI_RGB}};
    void      *bits;
    HDC        mem   = CreateCompatibleDC(hdc);
    HBITMAP    hbm   = CreateDIBSection(hdc, &bi, DIB_RGB_COLORS, &bits, 0, 0);
    HGDIOBJ    old   = SelectObject(mem, hbm);
    HGDIOBJ    pen   = SelectObject(mem, GetStockObject(NULL_PEN));
    HGDIOBJ    brush = SelectObject(mem, GetStockObject(DC_BRUSH));
    RECT       area  = {0, 0, w * SCALE, h * SCALE};
    COLORREF   track = on ? g_colours.link : Mix(under, g_colours.text, g_colours.dark ? 25 : 18);
    COLORREF   white = RGB(0xff, 0xff, 0xff);
    int        x     = on ? w - Adw(3) - knob : Adw(3);

    if (!enabled)
    {
        track = Mix(under, track, 50);
        white = Mix(under, white, 50);
    }

    SetDCBrushColor(mem, under);
    FillRect(mem, &area, GetStockObject(DC_BRUSH));

    SetDCBrushColor(mem, track);
    RoundRect(mem, 0, 0, w * SCALE + 1, h * SCALE + 1, h * SCALE, h * SCALE);

    SetDCBrushColor(mem, white);
    Ellipse(mem, x * SCALE, Adw(3) * SCALE, (x + knob) * SCALE + 1, (Adw(3) + knob) * SCALE + 1);

    SetStretchBltMode(hdc, HALFTONE);
    SetBrushOrgEx(hdc, 0, 0, 0);
    StretchBlt(hdc, right - w, middle - h / 2, w, h, mem, 0, 0, w * SCALE, h * SCALE, SRCCOPY);

    SelectObject(mem, brush);
    SelectObject(mem, pen);
    SelectObject(mem, old);
    DeleteObject(hbm);
    DeleteDC(mem);
}

// A row's title, and its subtitle under it, at the left of the rect given
static void DrawTitles(HDC hdc, const ROW *row, const RECT *rect, BOOL enabled)
{
    int     th  = FontHeight(g_hFont);
    int     sh  = row->subtitle ? FontHeight(g_hSubtitle) : 0;
    int     top = (rect->top + rect->bottom - th - sh) / 2;
    RECT    title;
    HGDIOBJ old;

    SetBkMode(hdc, TRANSPARENT);
    SetRect(&title, rect->left, top, rect->right, top + th);
    old = SelectObject(hdc, g_hFont);
    SetTextColor(hdc, enabled ? g_colours.text : g_colours.subtext);
    DrawText(hdc, row->title, -1, &title, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    if (row->subtitle)
    {
        SetRect(&title, rect->left, top + th, rect->right, top + th + sh);
        SelectObject(hdc, g_hSubtitle);
        SetTextColor(hdc, g_colours.subtext);
        DrawText(hdc, row->subtitle, -1, &title, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }

    SelectObject(hdc, old);
}

// The font's name as settings.ini has it: the family, Bold and Italic, the size
static void FontName(TCHAR *text)
{
    wsprintf(text, _T("%.31s%s%s %ld"), g_szFontName, g_fFontBold ? _T(" Bold") : _T(""),
             g_fFontItalic ? _T(" Italic") : _T(""), g_nFontSize);
}

// A choice's value at the row's right, before a glyph: the palette's name, or
// the font's in that font. Returns where it starts.
static int DrawValue(HDC hdc, int i, RECT rect)
{
    const PALETTEINFO *palette;
    TCHAR              text[LF_FACESIZE + 32];
    HFONT              hFont = 0;
    HGDIOBJ            old;
    WCHAR              glyph;
    RECT               value;

    if (g_rows[i].kind == ROW_PALETTE)
    {
        palette = PaletteFind(GetPalette());
        lstrcpyn(text, palette ? palette->name : _T("Custom"), ARRAYSIZE(text));
        glyph = 0xE70D; // a chevron down, as a combo row's
    }
    else
    {
        FontName(text);
        hFont = CreateFont(-MulDiv(FontHeight(g_hFont), 3, 4), 0, 0, 0, g_fFontBold ? FW_BOLD : FW_NORMAL,
                           g_fFontItalic, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, g_szFontName);
        glyph = 0xE76C; // a chevron right, as a row that opens something
    }

    old = SelectObject(hdc, g_hIcons);
    SetTextColor(hdc, g_colours.text);
    DrawTextW(hdc, &glyph, 1, &rect, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    rect.right -= Adw(16) + Adw(12);

    value = rect;
    SelectObject(hdc, hFont ? hFont : g_hFont);
    SetTextColor(hdc, g_colours.subtext);
    DrawText(hdc, text, -1, &value, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_CALCRECT);
    value.left   = max(rect.left + (rect.right - rect.left) / 3, rect.right - (value.right - value.left));
    value.top    = rect.top;
    value.bottom = rect.bottom;
    value.right  = rect.right;
    DrawText(hdc, text, -1, &value, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

    SelectObject(hdc, old);

    if (hFont)
        DeleteObject(hFont);

    return value.left;
}

static BOOL IsOn(int i)
{
    return g_rows[i].kind == ROW_EXPLORER ? g_fExplorer : *g_rows[i].setting != 0;
}

static BOOL IsEnabled(int i)
{
    return g_rows[i].enabled == 0 || *g_rows[i].enabled != 0;
}

//
//	A row's control: the row clicked as a whole, a number's label or its - and
//	+, or Restore Defaults
//
static void DrawPartOn(const DRAWITEMSTRUCT *dis)
{
    int        i       = (dis->CtlID - FIRST_ID) / PART_COUNT;
    int        part    = (dis->CtlID - FIRST_ID) % PART_COUNT;
    const ROW *row     = &g_rows[i];
    HDC        hdc     = dis->hDC;
    RECT       item    = dis->rcItem;
    BOOL       hot     = dis->hwndItem == g_hwndHot;
    BOOL       pressed = (dis->itemState & ODS_SELECTED) != 0;
    BOOL       focus   = (dis->itemState & ODS_FOCUS) && !(dis->itemState & ODS_NOFOCUSRECT);
    COLORREF   fill    = CardColour();
    RECT       rect;
    HGDIOBJ    old;

    SetBkMode(hdc, TRANSPARENT);

    if (row->kind == ROW_RESTORE)
    {
        // a destructive pill, as libadwaita's
        COLORREF red  = RGB(0xe0, 0x1b, 0x24);
        COLORREF pill = Mix(g_colours.back, red, pressed ? 28 : hot ? 20 : 12);

        FillRect(hdc, &item, g_hbrBack);
        RoundFill(hdc, &item, item.bottom - item.top, pill, pill);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, g_colours.dark ? RGB(0xff, 0x7b, 0x63) : RGB(0xc0, 0x1c, 0x28));
        old = SelectObject(hdc, g_hHeading);
        DrawText(hdc, row->title, -1, &item,
                 DT_CENTER | DT_VCENTER | DT_SINGLELINE | ((dis->itemState & ODS_NOACCEL) ? DT_HIDEPREFIX : 0));
        SelectObject(hdc, old);

        if (focus)
            FocusRing(hdc, &item, item.bottom - item.top);

        return;
    }

    if (part == PART_LESS || part == PART_MORE)
    {
        // a flat round button, as a spin row's
        BOOL  enabled = !(dis->itemState & ODS_DISABLED);
        WCHAR glyph   = part == PART_LESS ? 0xE738 : 0xE710;

        PaintPart(hdc, dis->hwndItem, &item, fill);

        if (enabled && (pressed || hot))
            RoundFill(hdc, &item, item.bottom - item.top, Mix(fill, g_colours.text, pressed ? 16 : 8),
                      Mix(fill, g_colours.text, pressed ? 16 : 8));

        old = SelectObject(hdc, g_hIcons);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, enabled ? g_colours.text : Mix(fill, g_colours.subtext, 50));
        DrawTextW(hdc, &glyph, 1, &item, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(hdc, old);
        return;
    }

    // an activatable row lights under the pointer, as GTK's
    if (row->kind != ROW_SPIN && (pressed || hot))
        fill = Mix(fill, g_colours.text, pressed ? 10 : 5);

    PaintPart(hdc, dis->hwndItem, &item, fill);

    rect = item;
    InflateRect(&rect, -Adw(12), 0);

    switch (row->kind)
    {
    case ROW_SWITCH:
    case ROW_EXPLORER:
        DrawSwitch(hdc, rect.right, (rect.top + rect.bottom) / 2, IsOn(i), TRUE, fill);
        rect.right -= Adw(46) + Adw(12);
        break;

    case ROW_FONT:
    case ROW_PALETTE:
        rect.right = DrawValue(hdc, i, rect) - Adw(12);
        break;
    }

    DrawTitles(hdc, row, &rect, row->kind != ROW_SPIN || IsWindowEnabled(dis->hwndItem));

    if (focus && row->kind != ROW_SPIN)
    {
        rect = item;
        InflateRect(&rect, -Adw(2), -Adw(2));
        FocusRing(hdc, &rect, Adw(10) * 2);
    }
}

// Drawn off screen, then shown in one step, so a row never shows its card
// before what's on it
static void DrawPart(const DRAWITEMSTRUCT *dis)
{
    DRAWITEMSTRUCT copy   = *dis;
    HPAINTBUFFER   buffer = BeginBufferedPaint(dis->hDC, &dis->rcItem, BPBF_COMPATIBLEBITMAP, 0, &copy.hDC);

    DrawPartOn(buffer ? &copy : dis);

    if (buffer)
        EndBufferedPaint(buffer, TRUE);
}

//
//	The page, scrolled
//
// The page moved: Windows moves what's drawn, and what comes into view is
// drawn at once, off screen first, so nothing flickers
static void ScrollTo(int pos)
{
    SCROLLINFO si = {sizeof(si), SIF_ALL};
    RECT       client;

    GetClientRect(g_hwndView, &client);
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
    OverSB_SetScrollInfo(g_hwndView, SB_VERT, &si, TRUE);
}

// The control with the focus scrolled into view, with its heading if it's
// the first in its card
static void ScrollIntoView(HWND hwnd)
{
    int  i = (GetDlgCtrlID(hwnd) - FIRST_ID) / PART_COUNT;
    RECT client;
    int  top, bottom;

    if (GetParent(hwnd) != g_hwndPage || i < 0 || i >= ROW_COUNT)
        return;

    GetClientRect(g_hwndView, &client);
    top    = g_places[i].top - Adw(12);
    bottom = g_places[i].bottom + Adw(12);

    if (i > 0 && g_rows[i - 1].kind == ROW_HEADING)
        top = g_places[i - 1].top - Adw(12);

    if (top < g_nPos)
        ScrollTo(top);
    else if (bottom > g_nPos + client.bottom)
        ScrollTo(bottom - client.bottom);
}

//
//	Changes: applied to the window at once, as GNOME's are, and saved
//
static void Apply(void)
{
    ApplyRegSettings();
    SaveRegSettings();
    SendMessage(g_hwndMain, WM_SIZE, 0, 0);
}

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

static void ColourBar(HWND hwnd)
{
    OVERSBCOLORS bars;

    bars.crTrack        = g_colours.back;
    bars.crThumb        = g_colours.dim;
    bars.crThumbHot     = g_colours.text;
    bars.crThumbPressed = g_colours.text;
    OverSB_SetColors(hwnd, &bars);
}

// The window in the palette's colours now
static void Recolour(void)
{
    FreeBrushes();
    MakeBrushes();
    ColourTitleBar(g_hwndDlg);
    ColourBar(g_hwndView);

    RedrawWindow(g_hwndDlg, 0, 0, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

// A number's box shows its setting
static void ShowNumber(int i)
{
    g_fSetting = TRUE;
    SetDlgItemInt(g_hwndPage, ROW_ID(i, PART_EDIT), (UINT)*g_rows[i].setting, FALSE);
    g_fSetting = FALSE;
}

// Every control as the settings are now: switches, numbers, what's enabled
static void ShowSettings(void)
{
    int i;

    for (i = 0; i < ROW_COUNT; i++)
    {
        HWND hwnd = GetDlgItem(g_hwndPage, ROW_ID(i, PART_ROW));

        if (g_rows[i].kind == ROW_SWITCH || g_rows[i].kind == ROW_EXPLORER)
            SendMessage(hwnd, BM_SETCHECK, IsOn(i) ? BST_CHECKED : BST_UNCHECKED, 0);

        if (g_rows[i].kind == ROW_SPIN)
        {
            BOOL enabled = IsEnabled(i);

            ShowNumber(i);
            EnableWindow(hwnd, enabled);
            EnableWindow(GetDlgItem(g_hwndPage, ROW_ID(i, PART_EDIT)), enabled);
            EnableWindow(GetDlgItem(g_hwndPage, ROW_ID(i, PART_LESS)), enabled && *g_rows[i].setting > g_rows[i].min);
            EnableWindow(GetDlgItem(g_hwndPage, ROW_ID(i, PART_MORE)), enabled && *g_rows[i].setting < g_rows[i].max);
        }
    }

    InvalidateRect(g_hwndPage, 0, TRUE);
}

// A number set, kept in its range
static void SetNumber(int i, LONG value)
{
    value = max(g_rows[i].min, min(value, g_rows[i].max));

    if (value != *g_rows[i].setting)
    {
        *g_rows[i].setting = value;
        Apply();
    }

    EnableWindow(GetDlgItem(g_hwndPage, ROW_ID(i, PART_LESS)), value > g_rows[i].min);
    EnableWindow(GetDlgItem(g_hwndPage, ROW_ID(i, PART_MORE)), value < g_rows[i].max);
}

// The palette, from a menu under the row, as a combo row's list
static void PickPalette(HWND hwndRow)
{
    HMENU        hMenu = CreatePopupMenu();
    int          count = LoadPalettes();
    const TCHAR *shown = GetPalette();
    const TCHAR *id    = 0;
    RECT         rect;
    int          cmd, i;

    for (i = 0; i < count; i++)
    {
        AppendMenu(hMenu, MF_STRING, i + 1, PaletteAt(i)->name);

        if (lstrcmpi(PaletteAt(i)->id, shown) == 0)
            CheckMenuRadioItem(hMenu, i + 1, i + 1, i + 1, MF_BYCOMMAND);
    }

    if (g_fHasCustomPalette)
    {
        AppendMenu(hMenu, MF_STRING, PALETTE_LIST_MAX + 1, _T("Custom"));

        if (lstrcmpi(PALETTE_CUSTOM, shown) == 0)
            CheckMenuRadioItem(hMenu, PALETTE_LIST_MAX + 1, PALETTE_LIST_MAX + 1, PALETTE_LIST_MAX + 1, MF_BYCOMMAND);
    }

    GetWindowRect(hwndRow, &rect);
    cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_TOPALIGN, rect.right - Adw(6), rect.bottom, 0,
                         g_hwndDlg, 0);
    DestroyMenu(hMenu);

    if (cmd == PALETTE_LIST_MAX + 1)
        id = PALETTE_CUSTOM;
    else if (cmd > 0 && PaletteAt(cmd - 1))
        id = PaletteAt(cmd - 1)->id;

    // only another: settings.ini keeps an id no palette has until then
    if (id && lstrcmpi(id, GetPalette()) != 0)
    {
        SetPalette(id);
        SendMessage(g_hwndMain, WM_SIZE, 0, 0);
        Recolour();
    }
}

// The font, fixed-width only, as the GTK app's font dialog shows them
static void PickFont(HWND hwndRow)
{
    LOGFONT    lf  = {0};
    CHOOSEFONT cf  = {sizeof(cf)};
    HDC        hdc = GetDC(0);

    lf.lfHeight  = -MulDiv(g_nFontSize, GetDeviceCaps(hdc, LOGPIXELSY), 72);
    lf.lfWeight  = g_fFontBold ? FW_BOLD : FW_NORMAL;
    lf.lfItalic  = (BYTE)g_fFontItalic;
    lf.lfCharSet = DEFAULT_CHARSET;
    lstrcpyn(lf.lfFaceName, g_szFontName, LF_FACESIZE);
    ReleaseDC(0, hdc);

    cf.hwndOwner = g_hwndDlg;
    cf.lpLogFont = &lf;
    cf.Flags     = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_FIXEDPITCHONLY | CF_NOVERTFONTS;

    if (ChooseFont(&cf))
    {
        lstrcpyn(g_szFontName, lf.lfFaceName, LF_FACESIZE);
        g_nFontSize   = max(1, cf.iPointSize / 10);
        g_fFontBold   = lf.lfWeight >= FW_SEMIBOLD;
        g_fFontItalic = lf.lfItalic != 0;
        Apply();
        InvalidateRect(hwndRow, 0, FALSE);
    }
}

// Restore Defaults, asked first, as the GTK app's
static void RestoreDefaults(void)
{
    if (MessageBox(g_hwndDlg, _T("Every preference goes back to its default."), _T("Restore Default Settings?"),
                   MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) != IDOK)
        return;

    RestoreDefaultSettings();
    SendMessage(g_hwndMain, WM_SIZE, 0, 0);
    ShowSettings();
    Recolour();
}

// A row's control clicked, or its number typed
static void OnCommand(int id, int code, HWND hwndCtl)
{
    int i    = (id - FIRST_ID) / PART_COUNT;
    int part = (id - FIRST_ID) % PART_COUNT;

    if (id < FIRST_ID || i >= ROW_COUNT)
        return;

    switch (part)
    {
    case PART_ROW:
        if (code != BN_CLICKED)
            break;

        switch (g_rows[i].kind)
        {
        case ROW_SWITCH:
            *g_rows[i].setting = !*g_rows[i].setting;
            Apply();
            ShowSettings();
            break;

        case ROW_EXPLORER:
            if (SetExplorerContextMenu(!g_fExplorer))
                g_fExplorer = !g_fExplorer;
            else
                MessageBox(g_hwndDlg, _T("Explorer's menu could not be changed."), APP_TITLE, MB_OK | MB_ICONERROR);

            ShowSettings();
            break;

        case ROW_FONT:
            PickFont(hwndCtl);
            break;

        case ROW_PALETTE:
            PickPalette(hwndCtl);
            break;

        case ROW_RESTORE:
            RestoreDefaults();
            break;
        }

        break;

    case PART_LESS:
    case PART_MORE:
        if (code == BN_CLICKED)
        {
            SetNumber(i, *g_rows[i].setting + (part == PART_MORE ? 1 : -1));
            ShowNumber(i);
        }

        break;

    case PART_EDIT:
        // typed: applied while it's a number in range, shown as it is once
        // the box loses the focus
        if (code == EN_CHANGE && !g_fSetting)
        {
            BOOL valid;
            UINT value = GetDlgItemInt(g_hwndPage, id, &valid, FALSE);

            if (valid && (int)value >= g_rows[i].min && (int)value <= g_rows[i].max)
                SetNumber(i, (LONG)value);
        }
        else if (code == EN_KILLFOCUS)
        {
            ShowNumber(i);
            InvalidateRect(g_hwndPage, 0, TRUE);
        }
        else if (code == EN_SETFOCUS)
        {
            InvalidateRect(g_hwndPage, 0, TRUE);
        }

        break;
    }
}

//
//	The controls' own keys and pointer
//
static LRESULT CALLBACK PartProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
    int part = (GetDlgCtrlID(hwnd) - FIRST_ID) % PART_COUNT;
    int i    = (GetDlgCtrlID(hwnd) - FIRST_ID) / PART_COUNT;

    switch (msg)
    {
    // the pointer lights a row, as GTK's rows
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

    case WM_SETFOCUS:
        ScrollIntoView(hwnd);
        break;

    // a drawn control draws all of itself, so it's never erased first
    case WM_ERASEBKGND:
        if (part != PART_EDIT)
            return 1;

        break;

    // Up and Down: the row above or below, or a number's step
    case WM_GETDLGCODE:
        return DefSubclassProc(hwnd, msg, wParam, lParam) | DLGC_WANTARROWS;

    case WM_KEYDOWN:
        if (part == PART_EDIT && (wParam == VK_UP || wParam == VK_DOWN))
        {
            SetNumber(i, *g_rows[i].setting + (wParam == VK_UP ? 1 : -1));
            ShowNumber(i);
            SendMessage(hwnd, EM_SETSEL, 0, -1);
            return 0;
        }
        else if (part != PART_EDIT && (wParam == VK_UP || wParam == VK_DOWN))
        {
            HWND next = GetNextDlgTabItem(g_hwndPage, hwnd, wParam == VK_UP);

            if (next)
                SetFocus(next);

            return 0;
        }

        break;

    case WM_NCDESTROY:
        if (g_hwndHot == hwnd)
            g_hwndHot = 0;

        RemoveWindowSubclass(hwnd, PartProc, id);
        break;
    }

    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

// A switch: a real check box, drawn as a switch when it's custom drawn
static LRESULT DrawSwitchRow(const NMCUSTOMDRAW *nm)
{
    DRAWITEMSTRUCT dis   = {ODT_BUTTON, (UINT)nm->hdr.idFrom, 0, ODA_DRAWENTIRE, 0, nm->hdr.hwndFrom, nm->hdc, nm->rc};
    LRESULT        state = SendMessage(nm->hdr.hwndFrom, BM_GETSTATE, 0, 0);
    LRESULT        cues  = SendMessage(nm->hdr.hwndFrom, WM_QUERYUISTATE, 0, 0);

    if (nm->dwDrawStage != CDDS_PREPAINT)
        return CDRF_DODEFAULT;

    if (state & BST_PUSHED)
        dis.itemState |= ODS_SELECTED;

    if (state & BST_FOCUS)
        dis.itemState |= ODS_FOCUS;

    if (cues & UISF_HIDEFOCUS)
        dis.itemState |= ODS_NOFOCUSRECT;

    if (cues & UISF_HIDEACCEL)
        dis.itemState |= ODS_NOACCEL;

    DrawPart(&dis);
    return CDRF_SKIPDEFAULT;
}

//
//	The page: the rows, on their cards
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
        DrawPart((DRAWITEMSTRUCT *)lParam);
        return TRUE;

    case WM_COMMAND:
        OnCommand(LOWORD(wParam), HIWORD(wParam), (HWND)lParam);
        return 0;

    case WM_NOTIFY:
        if (((NMHDR *)lParam)->code == NM_CUSTOMDRAW)
            return DrawSwitchRow((NMCUSTOMDRAW *)lParam);

        break;

    // what a button erases with, before it's drawn: the page's colour, not
    // the system's
    case WM_CTLCOLORBTN:
        return (LRESULT)g_hbrBack;

    // the headings, and a number's box: on its card, dim while it's disabled
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
        SetBkMode((HDC)wParam, TRANSPARENT);

        if ((GetDlgCtrlID((HWND)lParam) - FIRST_ID) % PART_COUNT == PART_EDIT)
        {
            SetTextColor((HDC)wParam, IsWindowEnabled((HWND)lParam) ? g_colours.text : g_colours.subtext);
            SetBkColor((HDC)wParam, CardColour());
            return (LRESULT)g_hbrCard;
        }

        SetTextColor((HDC)wParam, g_colours.text);
        return (LRESULT)g_hbrBack;

    case WM_LBUTTONDOWN:
        SetFocus(hwnd);
        return 0;
    }

    return DefWindowProc(hwnd, msg, wParam, lParam);
}

//
//	The view the page scrolls in, with its overlay bar
//
static LRESULT CALLBACK ViewProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    RECT client;
    int  line = Adw(50);

    GetClientRect(hwnd, &client);

    switch (msg)
    {
    case WM_CREATE:
        InitializeOverSB(hwnd);
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_MOUSEWHEEL:
        ScrollTo(g_nPos - GET_WHEEL_DELTA_WPARAM(wParam) * line * 3 / WHEEL_DELTA);
        return 0;

    // the overlay bar: clicked on its track, or its thumb dragged
    case WM_VSCROLL:
    {
        SCROLLINFO si = {sizeof(si), SIF_ALL};

        OverSB_GetScrollInfo(hwnd, SB_VERT, &si);

        switch (LOWORD(wParam))
        {
        case SB_PAGEUP:
            ScrollTo(g_nPos - client.bottom + line);
            break;

        case SB_PAGEDOWN:
            ScrollTo(g_nPos + client.bottom - line);
            break;

        case SB_LINEUP:
            ScrollTo(g_nPos - line);
            break;

        case SB_LINEDOWN:
            ScrollTo(g_nPos + line);
            break;

        case SB_THUMBTRACK:
        case SB_THUMBPOSITION:
            ScrollTo(si.nTrackPos);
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

static HWND MakePart(HWND hwndParent, const TCHAR *cls, const TCHAR *text, DWORD style, int id, HFONT hFont)
{
    HWND hwnd = CreateWindow(cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, hwndParent, (HMENU)(INT_PTR)id,
                             GetModuleHandle(0), 0);

    SendMessage(hwnd, WM_SETFONT, (WPARAM)hFont, 0);

    if (style & (BS_OWNERDRAW | BS_CHECKBOX | ES_NUMBER))
        SetWindowSubclass(hwnd, PartProc, 0, 0);

    return hwnd;
}

// The page and its controls, in the order Tab takes: a row's own, then a
// number's box (its label names it for screen readers); - and + aren't
// stops, as GTK's aren't
static void MakeView(int width, int height)
{
    static BOOL registered;
    int         i;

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

    g_nPos = 0;
    g_hwndView =
        CreateWindowEx(WS_EX_CONTROLPARENT, VIEW_CLASS, _T("Preferences"), WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0,
                       0, width, height, g_hwndDlg, 0, GetModuleHandle(0), 0);
    g_hwndPage =
        CreateWindowEx(WS_EX_CONTROLPARENT, PAGE_CLASS, 0, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0,
                       0, width, 0, g_hwndView, 0, GetModuleHandle(0), 0);

    for (i = 0; i < ROW_COUNT; i++)
    {
        const ROW *row = &g_rows[i];
        TCHAR      digits[8];

        switch (row->kind)
        {
        case ROW_HEADING:
            MakePart(g_hwndPage, _T("STATIC"), row->title, SS_NOPREFIX, ROW_ID(i, PART_ROW), g_hHeading);
            break;

        case ROW_SPIN:
            MakePart(g_hwndPage, _T("STATIC"), row->title, SS_OWNERDRAW, ROW_ID(i, PART_ROW), g_hFont);
            MakePart(g_hwndPage, _T("EDIT"), _T(""), WS_TABSTOP | ES_CENTER | ES_NUMBER | ES_AUTOHSCROLL,
                     ROW_ID(i, PART_EDIT), g_hFont);
            MakePart(g_hwndPage, _T("BUTTON"), _T("Decrease"), BS_OWNERDRAW, ROW_ID(i, PART_LESS), g_hFont);
            MakePart(g_hwndPage, _T("BUTTON"), _T("Increase"), BS_OWNERDRAW, ROW_ID(i, PART_MORE), g_hFont);
            wsprintf(digits, _T("%d"), row->max);
            SendDlgItemMessage(g_hwndPage, ROW_ID(i, PART_EDIT), EM_LIMITTEXT, lstrlen(digits), 0);
            break;

        default:
            MakePart(g_hwndPage, _T("BUTTON"), row->title, WS_TABSTOP | BS_OWNERDRAW, ROW_ID(i, PART_ROW), g_hFont);
            break;

        // a switch is a check box, drawn as a switch
        case ROW_SWITCH:
        case ROW_EXPLORER:
            MakePart(g_hwndPage, _T("BUTTON"), row->title, WS_TABSTOP | BS_CHECKBOX, ROW_ID(i, PART_ROW), g_hFont);
            break;
        }
    }

    g_nHeight = Layout(width);
    SetWindowPos(g_hwndPage, HWND_BOTTOM, 0, 0, width, g_nHeight, SWP_NOACTIVATE);
    PlaceControls();
    ColourBar(g_hwndView);
    ShowSettings();
    ScrollTo(0);
}

//
//	The window: the page, filling it
//
static void OnInitDialog(HWND hwnd)
{
    HWND        hwndOwner = GetWindow(hwnd, GW_OWNER);
    MONITORINFO mi        = {sizeof(mi)};
    RECT        owner;
    RECT        rect;
    int         width;
    int         height;

    g_hwndDlg   = hwnd;
    g_hwndHot   = 0;
    g_fExplorer = IsExplorerContextMenuEnabled();
    MakeBrushes();
    MakeFonts();
    SetWindowText(hwnd, _T("Preferences"));
    ColourTitleBar(hwnd);

    // as tall as the page, but no more than most of the screen
    GetWindowRect(hwndOwner ? hwndOwner : GetDesktopWindow(), &owner);
    GetMonitorInfo(MonitorFromRect(&owner, MONITOR_DEFAULTTONEAREST), &mi);

    width = Adw(600);
    MakeView(width, 0);
    height = min(g_nHeight, (mi.rcWork.bottom - mi.rcWork.top) * 8 / 10 - GetSystemMetrics(SM_CYCAPTION));

    SetRect(&rect, 0, 0, width, height);
    AdjustWindowRectEx(&rect, GetWindowLong(hwnd, GWL_STYLE), FALSE, GetWindowLong(hwnd, GWL_EXSTYLE));
    width  = rect.right - rect.left;
    height = rect.bottom - rect.top;
    SetWindowPos(hwnd, 0, max(mi.rcWork.left, (owner.left + owner.right - width) / 2),
                 max(mi.rcWork.top, (owner.top + owner.bottom - height) / 2), width, height,
                 SWP_NOZORDER | SWP_NOACTIVATE);

    // the page fills the window, whatever size the frame turned out
    GetClientRect(hwnd, &rect);
    SetWindowPos(g_hwndView, 0, 0, 0, rect.right, rect.bottom, SWP_NOZORDER | SWP_NOACTIVATE);
    ScrollTo(0);
    SetFocus(GetNextDlgTabItem(g_hwndPage, 0, FALSE));
}

static INT_PTR CALLBACK PreferencesProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_INITDIALOG:
        OnInitDialog(hwnd);
        return FALSE;

    // under the page: never seen, but never the system's white either
    case WM_ERASEBKGND:
    {
        RECT rect;

        GetClientRect(hwnd, &rect);
        FillRect((HDC)wParam, &rect, g_hbrBack);
        return TRUE;
    }

    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        // Enter: the control with the focus clicked, as Space clicks it, or a
        // number's box shown as it's kept
        case IDOK:
        {
            HWND  hwndFocus = GetFocus();
            TCHAR cls[16];

            GetClassName(hwndFocus, cls, 16);

            if (lstrcmpi(cls, _T("Button")) == 0)
                SendMessage(hwndFocus, BM_CLICK, 0, 0);
            else if (lstrcmpi(cls, _T("Edit")) == 0)
                ShowNumber((GetDlgCtrlID(hwndFocus) - FIRST_ID) / PART_COUNT);

            break;
        }

        // Escape, or the title bar's close
        case IDCANCEL:
            EndDialog(hwnd, 0);
            break;
        }

        return TRUE;

    case WM_DESTROY:
        DestroyWindow(g_hwndView);
        FreeFonts();
        FreeBrushes();
        g_hwndView = 0;
        g_hwndPage = 0;
        g_hwndDlg  = 0;
        return FALSE;
    }

    return FALSE;
}

//
//	View > Preferences: modal, as About is, from an empty template the
//	controls are made for
//
void ShowPreferences(HWND hwndParent)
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
    DialogBoxIndirectParam(GetModuleHandle(0), &tmpl.dlg, hwndParent, PreferencesProc, 0);
    BufferedPaintUnInit();
}
