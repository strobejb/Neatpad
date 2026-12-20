// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		OverScroll.c
//
//	PURPOSE:	Overlay scrollbars (OverScroll.h). Each bar is a small child
//				window at the right or bottom edge of the window it scrolls,
//				above the content: the window gets WS_CLIPCHILDREN, so neither
//				its painting nor ScrollWindowEx touches the bar.
//
//				A bar is hidden while nothing scrolls. As the content scrolls,
//				a thin thumb shows, and fades once scrolling stops; with the
//				pointer near the edge, the bar widens and shows its track. It
//				sends the window WM_VSCROLL and WM_HSCROLL, as its own bars do.
//
//				An attached control keeps its own bars, which its parent cuts
//				off. Its scroll info is read after each of its messages, and
//				it's scrolled a line at a time to where the thumb is dragged,
//				as a common control reads a thumb's place from its own bar.
//
#define STRICT

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <limits.h>
#include "OverScroll.h"
#include "OverScrollDefs.h"

#pragma comment(lib, "comctl32.lib")

#define BAR_CLASS L"OverScrollBar"
#define PROP_NAME L"OverScroll"

// the bar window's timers
#define IDT_IDLE 1
#define IDT_FADE 2
#define IDT_REPEAT 3

// what a bar shows
enum
{
    BAR_HIDDEN,
    BAR_THIN, // the thumb only, as the content scrolls
    BAR_WIDE  // the track and a wider thumb, with the pointer near
};

typedef struct OSBWND OSBWND;

typedef struct
{
    OSBWND    *win;
    HWND       hwnd;             // the bar's window
    int        nBar;             // SB_HORZ or SB_VERT
    SCROLLINFO si;               // as the window set it, or as read from the control
    BOOL       fShown;           // ShowScrollBar
    BOOL       fEnabled;         // EnableScrollBar
    BOOL       fDisableNoScroll; // shown, empty, with nothing to scroll
    int        state;
    int        fade; // steps of the thumb's colour toward the track's
    BOOL       fHot; // the pointer over the thumb
    BOOL       fDragging;
    int        dragGrab; // where on the thumb it was grabbed
    int        paging;   // SB_PAGEUP or SB_PAGEDOWN while the button is held, or 0
    int        pageAt;   // where the button is held
    int        nIdle;    // widths, in logical pixels
    int        nHover;
} OSBAR;

struct OSBWND
{
    HWND         hwnd;     // the window scrolled: the host, or the control
    HWND         owner;    // the bars' parent: the host, or the control's parent
    BOOL         attached; // a control, mirrored
    UINT         style;
    OVERSBCOLORS colours;
    OSBAR        bars[2]; // by SB_HORZ, SB_VERT
};

static BOOL g_fRegistered;

static LRESULT CALLBACK BarProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
static void             Collapse(OSBAR *bar);
static LRESULT CALLBACK HostProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data);
static LRESULT CALLBACK OwnerProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data);

//
//	The arithmetic, without a window
//

static int MaxPos(const SCROLLINFO *si)
{
    return si->nMax - (si->nPage > 0 ? (int)si->nPage - 1 : 0);
}

BOOL WINAPI OverSB_CanScroll(const SCROLLINFO *si)
{
    return MaxPos(si) > si->nMin;
}

int WINAPI OverSB_ClampPos(const SCROLLINFO *si, int nPos)
{
    return max(si->nMin, min(nPos, MaxPos(si)));
}

void WINAPI OverSB_ThumbExtent(const SCROLLINFO *si, int nPos, int length, int minThumb, int *start, int *size)
{
    double range = (double)si->nMax - si->nMin + 1;
    double span  = (double)MaxPos(si) - si->nMin;
    int    thumb = si->nPage > 0 && range > 0 ? (int)(length * (si->nPage / range)) : minThumb;

    thumb = min(max(thumb, minThumb), length);
    *size = max(thumb, 0);

    // the room the thumb moves in, shared out over the positions
    if (span > 0 && length > *size)
        *start = (int)((length - *size) * ((OverSB_ClampPos(si, nPos) - si->nMin) / span) + 0.5);
    else
        *start = 0;
}

int WINAPI OverSB_PosFromThumb(const SCROLLINFO *si, int length, int minThumb, int start)
{
    double span = (double)MaxPos(si) - si->nMin;
    int    thumbStart;
    int    size;

    OverSB_ThumbExtent(si, si->nMin, length, minThumb, &thumbStart, &size);

    if (span <= 0 || length <= size)
        return si->nMin;

    start = max(0, min(start, length - size));
    return si->nMin + (int)(start * (span / (length - size)) + 0.5);
}

int WINAPI OverSB_PageFromPoint(const SCROLLINFO *si, int length, int minThumb, int at)
{
    int start;
    int size;

    OverSB_ThumbExtent(si, si->nPos, length, minThumb, &start, &size);

    if (at < start)
        return SB_PAGEUP;

    if (at >= start + size)
        return SB_PAGEDOWN;

    return -1;
}

//
//	A window's bars
//

static OSBWND *FindWindowBars(HWND hwnd)
{
    return hwnd ? (OSBWND *)GetProp(hwnd, PROP_NAME) : 0;
}

static OSBAR *FindBar(HWND hwnd, int nBar)
{
    OSBWND *win = FindWindowBars(hwnd);

    return win && (nBar == SB_HORZ || nBar == SB_VERT) ? &win->bars[nBar] : 0;
}

static int Scaled(OSBAR *bar, int px)
{
    UINT dpi = GetDpiForWindow(bar->win->owner);

    return MulDiv(px, dpi ? dpi : 96, 96);
}

// Windows' "Always show scrollbars" (Accessibility, Visual effects). Child
// windows aren't told as settings change, so it's read again each second at most.
static BOOL AlwaysShown(OSBWND *win)
{
    static DWORD read;
    static BOOL  always;
    DWORD        now = GetTickCount();

    if (win->style & OSBS_ALWAYSSHOW)
        return TRUE;

    if (read == 0 || now - read > 1000)
    {
        DWORD dynamic = 1;
        DWORD size    = sizeof(dynamic);

        RegGetValue(HKEY_CURRENT_USER, L"Control Panel\\Accessibility", L"DynamicScrollbars", RRF_RT_REG_DWORD, 0,
                    &dynamic, &size);
        always = dynamic == 0;
        read   = now | 1;
    }

    return always;
}

// Whether a bar has anything to show: its window let it be shown, and there's
// something to scroll (or it's kept shown without)
static BOOL Active(OSBAR *bar)
{
    return bar->fShown && (OverSB_CanScroll(&bar->si) || bar->fDisableNoScroll);
}

static COLORREF Mix(COLORREF a, COLORREF b, int num, int den)
{
    return RGB(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * num / den,
               GetGValue(a) + (GetGValue(b) - GetGValue(a)) * num / den,
               GetBValue(a) + (GetBValue(b) - GetBValue(a)) * num / den);
}

static void DefaultColours(OVERSBCOLORS *colours)
{
    COLORREF back = GetSysColor(COLOR_WINDOW);
    COLORREF text = GetSysColor(COLOR_WINDOWTEXT);

    colours->crTrack        = back;
    colours->crThumb        = Mix(back, text, 40, 100);
    colours->crThumbHot     = Mix(back, text, 60, 100);
    colours->crThumbPressed = Mix(back, text, 75, 100);
}

// The bar's rectangle in its parent, as wide as it shows now
static void BarRect(OSBAR *bar, RECT *rect)
{
    OSBAR *other  = &bar->win->bars[!bar->nBar];
    int    width  = Scaled(bar, bar->state == BAR_WIDE ? bar->nHover : bar->nIdle + 2);
    int    corner = Active(other) ? Scaled(other, other->nHover) : 0;
    RECT   client;

    GetClientRect(bar->win->owner, &client);

    if (bar->nBar == SB_VERT)
        SetRect(rect, client.right - width, 0, client.right, client.bottom - corner);
    else
        SetRect(rect, 0, client.bottom - width, client.right - corner, client.bottom);
}

// The gap at each end of the bar that the thumb stops short of, as it does of
// the window's edge
static int EndInset(OSBAR *bar)
{
    return Scaled(bar, OVERSB_END_INSET);
}

// The thumb's track: the bar less its end gaps. Positions along it (Thumb's,
// AlongBar's) start after the first gap.
static int BarLength(OSBAR *bar)
{
    RECT rect;

    GetClientRect(bar->hwnd, &rect);
    return max((bar->nBar == SB_VERT ? rect.bottom : rect.right) - 2 * EndInset(bar), 0);
}

static void Thumb(OSBAR *bar, int *start, int *size)
{
    int pos = bar->fDragging ? bar->si.nTrackPos : bar->si.nPos;

    OverSB_ThumbExtent(&bar->si, pos, BarLength(bar), Scaled(bar, OVERSB_MIN_THUMB), start, size);
}

static void ThumbRect(OSBAR *bar, RECT *rect)
{
    RECT client;
    int  start;
    int  size;
    int  inset = Scaled(bar, 1) + (bar->state == BAR_WIDE ? Scaled(bar, 1) : 0);

    GetClientRect(bar->hwnd, &client);
    Thumb(bar, &start, &size);
    start += EndInset(bar);

    if (bar->nBar == SB_VERT)
        SetRect(rect, inset, start, client.right - inset, start + size);
    else
        SetRect(rect, start, inset, start + size, client.bottom - inset);
}

static void PlaceBar(OSBAR *bar)
{
    RECT rect;

    BarRect(bar, &rect);
    SetWindowPos(bar->hwnd, HWND_TOP, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top,
                 SWP_NOACTIVATE);
    InvalidateRect(bar->hwnd, 0, FALSE);
}

static void Hide(OSBAR *bar)
{
    KillTimer(bar->hwnd, IDT_IDLE);
    KillTimer(bar->hwnd, IDT_FADE);
    bar->state = BAR_HIDDEN;
    bar->fade  = 0;
    ShowWindow(bar->hwnd, SW_HIDE);
}

// Show the bar thin or wide, until it's been idle a while (unless it stays)
static void ShowBar(OSBAR *bar, int state)
{
    BOOL always = AlwaysShown(bar->win);

    if (!Active(bar))
    {
        Hide(bar);
        return;
    }

    if (always)
        state = BAR_WIDE;

    KillTimer(bar->hwnd, IDT_FADE);
    bar->fade = 0;

    if (state != bar->state || !IsWindowVisible(bar->hwnd))
    {
        bar->state = state;
        PlaceBar(bar);
        ShowWindow(bar->hwnd, SW_SHOWNA);
    }

    InvalidateRect(bar->hwnd, 0, FALSE);

    if (always)
        KillTimer(bar->hwnd, IDT_IDLE);
    else
        SetTimer(bar->hwnd, IDT_IDLE, OVERSB_IDLE_MS, 0);
}

// The bars again, after the window's size, the other bar or the settings change
static void Refresh(OSBWND *win)
{
    int i;

    for (i = 0; i < 2; i++)
    {
        OSBAR *bar = &win->bars[i];

        if (!Active(bar))
            Hide(bar);
        else if (AlwaysShown(win))
            ShowBar(bar, BAR_WIDE);
        else if (bar->state != BAR_HIDDEN)
            PlaceBar(bar);
    }
}

// What SetScrollInfo does, for a bar: a new position shows the thin bar
static int SetInfo(OSBAR *bar, LPCSCROLLINFO si, BOOL fRedraw)
{
    int  oldPos    = bar->si.nPos;
    BOOL oldActive = Active(bar);

    if (si->fMask & SIF_RANGE)
    {
        bar->si.nMin = si->nMin;
        bar->si.nMax = max(si->nMax, si->nMin);
    }

    if (si->fMask & SIF_PAGE)
        bar->si.nPage = min(si->nPage, (UINT)(bar->si.nMax - bar->si.nMin + 1));

    if (si->fMask & SIF_POS)
        bar->si.nPos = si->nPos;

    if (si->fMask & (SIF_RANGE | SIF_PAGE | SIF_POS))
        bar->fDisableNoScroll = (si->fMask & SIF_DISABLENOSCROLL) != 0;

    bar->si.nPos = OverSB_ClampPos(&bar->si, bar->si.nPos);

    if (!bar->fDragging)
        bar->si.nTrackPos = bar->si.nPos;

    // the other bar stops short of the corner while this one shows
    if (Active(bar) != oldActive)
        Refresh(bar->win);

    if (!Active(bar))
        Hide(bar);
    else if (bar->si.nPos != oldPos && bar->state == BAR_HIDDEN)
        ShowBar(bar, BAR_THIN);
    else if (bar->si.nPos != oldPos)
        ShowBar(bar, bar->state);
    else if (fRedraw)
        InvalidateRect(bar->hwnd, 0, FALSE);

    return bar->si.nPos;
}

//
//	Scrolling the window
//

#if OVERSB_ATTACH
// A control, a line at a time to a position: it reads a thumb's place from its own bar
static void StepControl(OSBAR *bar, int nPos)
{
    HWND       hwnd = bar->win->hwnd;
    UINT       msg  = bar->nBar == SB_VERT ? WM_VSCROLL : WM_HSCROLL;
    SCROLLINFO si   = {sizeof(si), SIF_POS};
    int        last = INT_MIN;

    SendMessage(hwnd, WM_SETREDRAW, FALSE, 0);

    while (GetScrollInfo(hwnd, bar->nBar, &si) && si.nPos != nPos && si.nPos != last)
    {
        last = si.nPos;
        SendMessage(hwnd, msg, si.nPos < nPos ? SB_LINEDOWN : SB_LINEUP, 0);
    }

    SendMessage(hwnd, WM_SETREDRAW, TRUE, 0);
    RedrawWindow(hwnd, 0, 0, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}
#endif

static void Scroll(OSBAR *bar, int code, int nPos)
{
    HWND hwnd = bar->win->hwnd;
    UINT msg  = bar->nBar == SB_VERT ? WM_VSCROLL : WM_HSCROLL;

#if OVERSB_ATTACH
    if (bar->win->attached && (code == SB_THUMBTRACK || code == SB_THUMBPOSITION))
    {
        StepControl(bar, nPos);
        return;
    }
#endif

    // the window reads more than 16 bits of position with OverSB_GetScrollInfo
    SendMessage(hwnd, msg, MAKEWPARAM(code, (WORD)min(max(nPos, 0), 0xFFFF)), 0);
}

//
//	The bar's window
//

static void Paint(OSBAR *bar, HDC hdc)
{
    OVERSBCOLORS *colours = &bar->win->colours;
    RECT          client;
    RECT          thumb;
    COLORREF      fill;
    int           round;

    GetClientRect(bar->hwnd, &client);
    ThumbRect(bar, &thumb);

#if OVERSB_CUSTOMDRAW
    {
        NMCUSTOMDRAW nm = {0};
        LRESULT      result;

        nm.hdr.hwndFrom = bar->hwnd;
        nm.hdr.idFrom   = bar->nBar;
        nm.hdr.code     = NM_CUSTOMDRAW;
        nm.dwDrawStage  = CDDS_PREPAINT;
        nm.hdc          = hdc;
        nm.rc           = client;
        result          = SendMessage(bar->win->owner, WM_NOTIFY, bar->nBar, (LPARAM)&nm);

        if (result & CDRF_SKIPDEFAULT)
            return;

        SetDCBrushColor(hdc, colours->crTrack);
        FillRect(hdc, &client, GetStockObject(DC_BRUSH));

        if (result & CDRF_NOTIFYITEMDRAW)
        {
            nm.dwDrawStage = CDDS_ITEMPREPAINT;
            nm.dwItemSpec  = OSBP_THUMB;
            nm.rc          = thumb;
            nm.uItemState  = (bar->fHot ? CDIS_HOT : 0) | (bar->fDragging ? CDIS_SELECTED : 0);

            if (SendMessage(bar->win->owner, WM_NOTIFY, bar->nBar, (LPARAM)&nm) & CDRF_SKIPDEFAULT)
                return;
        }
    }
#else
    SetDCBrushColor(hdc, colours->crTrack);
    FillRect(hdc, &client, GetStockObject(DC_BRUSH));
#endif

    if (!bar->fEnabled || !OverSB_CanScroll(&bar->si))
        return;

    if (bar->fDragging)
        fill = colours->crThumbPressed;
    else if (bar->fHot)
        fill = colours->crThumbHot;
    else
        fill = colours->crThumb;

    // fading: toward the track's colour
    fill  = Mix(fill, colours->crTrack, bar->fade, OVERSB_FADE_STEPS);
    round = bar->nBar == SB_VERT ? thumb.right - thumb.left : thumb.bottom - thumb.top;

    SetDCBrushColor(hdc, fill);
    SelectObject(hdc, GetStockObject(DC_BRUSH));
    SelectObject(hdc, GetStockObject(NULL_PEN));
    RoundRect(hdc, thumb.left, thumb.top, thumb.right + 1, thumb.bottom + 1, round, round);
}

static void OnPaint(OSBAR *bar)
{
    PAINTSTRUCT ps;
    HDC         hdc = BeginPaint(bar->hwnd, &ps);
    RECT        client;
    HDC         memdc;
    HBITMAP     bitmap;
    HANDLE      old;

    GetClientRect(bar->hwnd, &client);
    memdc  = CreateCompatibleDC(hdc);
    bitmap = CreateCompatibleBitmap(hdc, max(client.right, 1), max(client.bottom, 1));
    old    = SelectObject(memdc, bitmap);

    Paint(bar, memdc);
    BitBlt(hdc, 0, 0, client.right, client.bottom, memdc, 0, 0, SRCCOPY);

    SelectObject(memdc, old);
    DeleteObject(bitmap);
    DeleteDC(memdc);
    EndPaint(bar->hwnd, &ps);
}

static int AlongBar(OSBAR *bar, LPARAM lParam)
{
    return (bar->nBar == SB_VERT ? GET_Y_LPARAM(lParam) : GET_X_LPARAM(lParam)) - EndInset(bar);
}

// Page toward the pointer while the button's held, until the thumb reaches it
static void Page(OSBAR *bar)
{
    int code = OverSB_PageFromPoint(&bar->si, BarLength(bar), Scaled(bar, OVERSB_MIN_THUMB), bar->pageAt);

    if (code != bar->paging)
        return;

    Scroll(bar, code, 0);
}

static void OnButtonDown(OSBAR *bar, WPARAM wParam, LPARAM lParam)
{
    int at = AlongBar(bar, lParam);
    int start;
    int size;

    if (!bar->fEnabled || !OverSB_CanScroll(&bar->si))
        return;

    Thumb(bar, &start, &size);
    SetCapture(bar->hwnd);

    // the thumb is dragged
    if (at >= start && at < start + size)
    {
        bar->fDragging    = TRUE;
        bar->dragGrab     = at - start;
        bar->si.nTrackPos = bar->si.nPos;
        InvalidateRect(bar->hwnd, 0, FALSE);
    }
    // Shift+click jumps there, the thumb's middle under the pointer
    else if (wParam & MK_SHIFT)
    {
        int pos = OverSB_PosFromThumb(&bar->si, BarLength(bar), Scaled(bar, OVERSB_MIN_THUMB), at - size / 2);

        Scroll(bar, SB_THUMBPOSITION, pos);
    }
    // a click pages, and again while the button's held
    else
    {
        bar->paging = at < start ? SB_PAGEUP : SB_PAGEDOWN;
        bar->pageAt = at;
        Scroll(bar, bar->paging, 0);
        SetTimer(bar->hwnd, IDT_REPEAT, OVERSB_REPEAT_DELAY, 0);
    }
}

static void OnMouseMove(OSBAR *bar, LPARAM lParam)
{
    TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, bar->hwnd};
    RECT            thumb;
    POINT           pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    BOOL            hot;

    TrackMouseEvent(&tme);

    if (bar->state != BAR_WIDE)
        ShowBar(bar, BAR_WIDE);
    else
        SetTimer(bar->hwnd, IDT_IDLE, OVERSB_IDLE_MS, 0);

    ThumbRect(bar, &thumb);
    hot = PtInRect(&thumb, pt);

    if (hot != bar->fHot)
    {
        bar->fHot = hot;
        InvalidateRect(bar->hwnd, 0, FALSE);
    }

    if (bar->fDragging)
    {
        int pos = OverSB_PosFromThumb(&bar->si, BarLength(bar), Scaled(bar, OVERSB_MIN_THUMB),
                                      AlongBar(bar, lParam) - bar->dragGrab);

        if (pos != bar->si.nTrackPos)
        {
            bar->si.nTrackPos = pos;
            InvalidateRect(bar->hwnd, 0, FALSE);
            Scroll(bar, SB_THUMBTRACK, pos);
        }
    }
    else if (bar->paging)
    {
        bar->pageAt = AlongBar(bar, lParam);
    }
}

// The button's up, or the capture's gone
static void EndMouse(OSBAR *bar)
{
    KillTimer(bar->hwnd, IDT_REPEAT);

    if (bar->fDragging)
    {
        bar->fDragging = FALSE;
        Scroll(bar, SB_THUMBPOSITION, bar->si.nTrackPos);
        bar->si.nTrackPos = bar->si.nPos;
        Scroll(bar, SB_ENDSCROLL, 0);
        InvalidateRect(bar->hwnd, 0, FALSE);
    }
    else if (bar->paging)
    {
        bar->paging = 0;
        Scroll(bar, SB_ENDSCROLL, 0);
    }
    else
    {
        Scroll(bar, SB_ENDSCROLL, 0);
    }

    Collapse(bar);
}

// Whether the pointer's near the bar's edge of the window, or on the bar
static BOOL PointerNear(OSBAR *bar)
{
    POINT pt;
    RECT  client;
    RECT  rect;
    int   reach = Scaled(bar, OVERSB_REACH);

    GetCursorPos(&pt);
    GetWindowRect(bar->hwnd, &rect);

    if (IsWindowVisible(bar->hwnd) && PtInRect(&rect, pt))
        return TRUE;

    if (WindowFromPoint(pt) != bar->win->hwnd && WindowFromPoint(pt) != bar->hwnd)
        return FALSE;

    ScreenToClient(bar->win->owner, &pt);
    GetClientRect(bar->win->owner, &client);

    if (!PtInRect(&client, pt))
        return FALSE;

    return bar->nBar == SB_VERT ? pt.x >= client.right - reach : pt.y >= client.bottom - reach;
}

// The pointer's gone from the bar and the edge: a wide bar goes back to the
// thin thumb, which fades once it's been idle
static void Collapse(OSBAR *bar)
{
    if (bar->state != BAR_WIDE || bar->fDragging || bar->paging || AlwaysShown(bar->win) || PointerNear(bar))
        return;

    bar->state = BAR_THIN;
    bar->fHot  = FALSE;
    PlaceBar(bar);
    SetTimer(bar->hwnd, IDT_IDLE, OVERSB_IDLE_MS, 0);
}

static void OnTimer(OSBAR *bar, UINT_PTR id)
{
    switch (id)
    {
    // idle: fade, unless the pointer's there or the thumb's held
    case IDT_IDLE:
        if (bar->fDragging || bar->paging || PointerNear(bar))
            return;

        KillTimer(bar->hwnd, IDT_IDLE);
        bar->fade = 0;
        SetTimer(bar->hwnd, IDT_FADE, OVERSB_FADE_MS, 0);
        return;

    case IDT_FADE:
        if (++bar->fade >= OVERSB_FADE_STEPS)
            Hide(bar);
        else
            InvalidateRect(bar->hwnd, 0, FALSE);

        return;

    case IDT_REPEAT:
        SetTimer(bar->hwnd, IDT_REPEAT, OVERSB_REPEAT_MS, 0);
        Page(bar);
        return;
    }
}

static LRESULT CALLBACK BarProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    OSBAR *bar = (OSBAR *)GetWindowLongPtr(hwnd, GWLP_USERDATA);

    if (msg == WM_NCCREATE)
    {
        SetWindowLongPtr(hwnd, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCT *)lParam)->lpCreateParams);
        return DefWindowProc(hwnd, msg, wParam, lParam);
    }

    if (bar == 0)
        return DefWindowProc(hwnd, msg, wParam, lParam);

    switch (msg)
    {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
        OnPaint(bar);
        return 0;

    case WM_PRINTCLIENT:
        Paint(bar, (HDC)wParam);
        return 0;

    case WM_MOUSEMOVE:
        OnMouseMove(bar, lParam);
        return 0;

    case WM_MOUSELEAVE:
        if (bar->fHot)
        {
            bar->fHot = FALSE;
            InvalidateRect(hwnd, 0, FALSE);
        }

        Collapse(bar);
        return 0;

    // an arrow, whatever the window under it shows: DefWindowProc would ask it first
    case WM_SETCURSOR:
        SetCursor(LoadCursor(0, IDC_ARROW));
        return TRUE;

    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        OnButtonDown(bar, wParam, lParam);
        return 0;

    case WM_LBUTTONUP:
        if (GetCapture() == hwnd)
            ReleaseCapture();

        return 0;

    case WM_CAPTURECHANGED:
        EndMouse(bar);
        return 0;

    // the wheel scrolls the window, wherever the pointer is
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
        return SendMessage(bar->win->hwnd, msg, wParam, lParam);

    case WM_TIMER:
        OnTimer(bar, wParam);
        return 0;

    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    }

    return DefWindowProc(hwnd, msg, wParam, lParam);
}

//
//	The window the bars are over
//

// An attached control's own scroll info, read after each of its messages
#if OVERSB_ATTACH
static void Mirror(OSBWND *win)
{
    LONG_PTR style = GetWindowLongPtr(win->hwnd, GWL_STYLE);
    int      i;

    for (i = 0; i < 2; i++)
    {
        OSBAR     *bar = &win->bars[i];
        SCROLLINFO si  = {sizeof(si), SIF_RANGE | SIF_PAGE | SIF_POS};

        if (!(style & (i == SB_VERT ? WS_VSCROLL : WS_HSCROLL)) || !GetScrollInfo(win->hwnd, i, &si))
            si.nMin = si.nMax = si.nPage = si.nPos = 0;

        if (si.nMin != bar->si.nMin || si.nMax != bar->si.nMax || si.nPage != bar->si.nPage || si.nPos != bar->si.nPos)
            SetInfo(bar, &si, TRUE);
    }
}

// The control, sized so its own bars fall outside its parent
static void FitControl(OSBWND *win)
{
    LONG_PTR style = GetWindowLongPtr(win->hwnd, GWL_STYLE);
    UINT     dpi   = GetDpiForWindow(win->hwnd);
    RECT     client;
    int      width;
    int      height;

    GetClientRect(win->owner, &client);
    width  = client.right + ((style & WS_VSCROLL) ? GetSystemMetricsForDpi(SM_CXVSCROLL, dpi) : 0);
    height = client.bottom + ((style & WS_HSCROLL) ? GetSystemMetricsForDpi(SM_CYHSCROLL, dpi) : 0);

    SetWindowPos(win->hwnd, HWND_BOTTOM, 0, 0, width, height, SWP_NOACTIVATE);
}
#endif

// The pointer near an edge widens that bar, and away from it narrows it again
static void Approach(OSBWND *win)
{
    int i;

    for (i = 0; i < 2; i++)
    {
        OSBAR *bar = &win->bars[i];

        if (!Active(bar))
            continue;

        if (PointerNear(bar))
        {
            if (bar->state != BAR_WIDE)
                ShowBar(bar, BAR_WIDE);
        }
        else
        {
            Collapse(bar);
        }
    }
}

static void Destroy(OSBWND *win)
{
    int i;

    RemoveWindowSubclass(win->hwnd, HostProc, 0);

    if (win->owner != win->hwnd)
        RemoveWindowSubclass(win->owner, OwnerProc, (UINT_PTR)win);

    for (i = 0; i < 2; i++)
    {
        if (IsWindow(win->bars[i].hwnd))
            DestroyWindow(win->bars[i].hwnd);
    }

    RemoveProp(win->hwnd, PROP_NAME);
    HeapFree(GetProcessHeap(), 0, win);
}

// The scrolled window's messages: the host's own, or the control's
static LRESULT CALLBACK HostProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
    OSBWND *win = (OSBWND *)data;
    LRESULT result;

    if (msg == WM_NCDESTROY)
    {
        result = DefSubclassProc(hwnd, msg, wParam, lParam);
        Destroy(win);
        return result;
    }

    result = DefSubclassProc(hwnd, msg, wParam, lParam);

    switch (msg)
    {
    case WM_SIZE:
        if (win->owner == hwnd)
            Refresh(win);

        break;

    // the pointer leaving the window (often straight past the bar, at its edge) is told too
    case WM_MOUSEMOVE:
    {
        TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, hwnd};

        TrackMouseEvent(&tme);
        Approach(win);
        break;
    }

    case WM_MOUSELEAVE:
        Approach(win);
        break;

    case WM_SETTINGCHANGE:
    case WM_DPICHANGED_AFTERPARENT:
        Refresh(win);
        break;
    }

#if OVERSB_ATTACH
    // a control's bars come and go, and its scroll info changes, as it pleases
    if (win->attached && msg != WM_DESTROY)
    {
        static const LONG_PTR bars = WS_VSCROLL | WS_HSCROLL;
        LONG_PTR              now  = GetWindowLongPtr(hwnd, GWL_STYLE) & bars;

        if (now != (LONG_PTR)GetProp(hwnd, L"OverScrollBars"))
        {
            SetProp(hwnd, L"OverScrollBars", (HANDLE)now);
            FitControl(win);
        }

        Mirror(win);
    }
#endif

    return result;
}

// An attached control's parent: the control fills it, and the bars sit at its edges
static LRESULT CALLBACK OwnerProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
    OSBWND *win = (OSBWND *)id;

    if (msg == WM_SIZE)
    {
#if OVERSB_ATTACH
        FitControl(win);
#endif
        Refresh(win);
    }

    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

static BOOL Register(void)
{
    WNDCLASSEX wc = {sizeof(wc)};

    if (g_fRegistered)
        return TRUE;

    wc.style         = CS_DBLCLKS;
    wc.lpfnWndProc   = BarProc;
    wc.hInstance     = GetModuleHandle(0);
    wc.hCursor       = LoadCursor(0, IDC_ARROW);
    wc.lpszClassName = BAR_CLASS;

    g_fRegistered = RegisterClassEx(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    return g_fRegistered;
}

static OSBWND *Create(HWND hwnd, HWND owner, BOOL attached)
{
    OSBWND *win;
    int     i;

    if (!IsWindow(hwnd) || FindWindowBars(hwnd) || !Register())
        return 0;

    win = (OSBWND *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(OSBWND));

    if (win == 0)
        return 0;

    win->hwnd     = hwnd;
    win->owner    = owner;
    win->attached = attached;
    DefaultColours(&win->colours);

    for (i = 0; i < 2; i++)
    {
        OSBAR *bar = &win->bars[i];

        bar->win       = win;
        bar->nBar      = i;
        bar->si.cbSize = sizeof(bar->si);
        bar->fShown    = TRUE;
        bar->fEnabled  = TRUE;
        bar->nIdle     = OVERSB_IDLE_WIDTH;
        bar->nHover    = OVERSB_HOVER_WIDTH;
        bar->hwnd =
            CreateWindowEx(0, BAR_CLASS, 0, WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 0, 0, owner, 0, GetModuleHandle(0), bar);

        if (bar->hwnd == 0)
        {
            Destroy(win);
            return 0;
        }
    }

    SetProp(hwnd, PROP_NAME, win);
    SetWindowSubclass(hwnd, HostProc, 0, (DWORD_PTR)win);
    return win;
}

BOOL WINAPI InitializeOverSB(HWND hwnd)
{
    LONG_PTR style = GetWindowLongPtr(hwnd, GWL_STYLE);

    // its own bars go, and its painting leaves the overlay alone
    SetWindowLongPtr(hwnd, GWL_STYLE, (style & ~(WS_VSCROLL | WS_HSCROLL)) | WS_CLIPCHILDREN);

    if (style & (WS_VSCROLL | WS_HSCROLL))
        SetWindowPos(hwnd, 0, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);

    return Create(hwnd, hwnd, FALSE) != 0;
}

BOOL WINAPI OverSB_AttachControl(HWND hwnd)
{
#if OVERSB_ATTACH
    HWND    parent = GetParent(hwnd);
    OSBWND *win;

    if (parent == 0)
        return FALSE;

    // the control mustn't paint over the bars, nor its parent over the control
    SetWindowLongPtr(hwnd, GWL_STYLE, GetWindowLongPtr(hwnd, GWL_STYLE) | WS_CLIPSIBLINGS);
    SetWindowLongPtr(parent, GWL_STYLE, GetWindowLongPtr(parent, GWL_STYLE) | WS_CLIPCHILDREN);

    win = Create(hwnd, parent, TRUE);

    if (win == 0)
        return FALSE;

    SetWindowSubclass(parent, OwnerProc, (UINT_PTR)win, 0);
    SetProp(hwnd, L"OverScrollBars", (HANDLE)(GetWindowLongPtr(hwnd, GWL_STYLE) & (WS_VSCROLL | WS_HSCROLL)));
    FitControl(win);
    Mirror(win);
    return TRUE;
#else
    return FALSE;
#endif
}

BOOL WINAPI UninitializeOverSB(HWND hwnd)
{
    OSBWND *win = FindWindowBars(hwnd);

    if (win == 0)
        return FALSE;

    RemoveProp(hwnd, L"OverScrollBars");
    Destroy(win);
    return TRUE;
}

//
//	The Win32 scrollbar API
//

int WINAPI OverSB_SetScrollInfo(HWND hwnd, int nBar, LPCSCROLLINFO lpsi, BOOL fRedraw)
{
    OSBAR *bar = FindBar(hwnd, nBar);

    if (bar == 0 || bar->win->attached)
        return SetScrollInfo(hwnd, nBar, lpsi, fRedraw);

    return SetInfo(bar, lpsi, fRedraw);
}

BOOL WINAPI OverSB_GetScrollInfo(HWND hwnd, int nBar, LPSCROLLINFO lpsi)
{
    OSBAR *bar = FindBar(hwnd, nBar);

    if (bar == 0 || (bar->win->attached && !bar->fDragging))
        return GetScrollInfo(hwnd, nBar, lpsi);

    if (lpsi->fMask & SIF_RANGE)
    {
        lpsi->nMin = bar->si.nMin;
        lpsi->nMax = bar->si.nMax;
    }

    if (lpsi->fMask & SIF_PAGE)
        lpsi->nPage = bar->si.nPage;

    if (lpsi->fMask & SIF_POS)
        lpsi->nPos = bar->si.nPos;

    if (lpsi->fMask & SIF_TRACKPOS)
        lpsi->nTrackPos = bar->fDragging ? bar->si.nTrackPos : bar->si.nPos;

    return TRUE;
}

int WINAPI OverSB_SetScrollPos(HWND hwnd, int nBar, int nPos, BOOL fRedraw)
{
    SCROLLINFO si  = {sizeof(si), SIF_POS};
    OSBAR     *bar = FindBar(hwnd, nBar);
    int        old;

    if (bar == 0 || bar->win->attached)
        return SetScrollPos(hwnd, nBar, nPos, fRedraw);

    old     = bar->si.nPos;
    si.nPos = nPos;
    SetInfo(bar, &si, fRedraw);
    return old;
}

int WINAPI OverSB_GetScrollPos(HWND hwnd, int nBar)
{
    OSBAR *bar = FindBar(hwnd, nBar);

    if (bar == 0 || bar->win->attached)
        return GetScrollPos(hwnd, nBar);

    return bar->si.nPos;
}

BOOL WINAPI OverSB_SetScrollRange(HWND hwnd, int nBar, int nMinPos, int nMaxPos, BOOL fRedraw)
{
    SCROLLINFO si  = {sizeof(si), SIF_RANGE};
    OSBAR     *bar = FindBar(hwnd, nBar);

    if (bar == 0 || bar->win->attached)
        return SetScrollRange(hwnd, nBar, nMinPos, nMaxPos, fRedraw);

    si.nMin = nMinPos;
    si.nMax = nMaxPos;
    SetInfo(bar, &si, fRedraw);
    return TRUE;
}

BOOL WINAPI OverSB_GetScrollRange(HWND hwnd, int nBar, LPINT lpMinPos, LPINT lpMaxPos)
{
    OSBAR *bar = FindBar(hwnd, nBar);

    if (bar == 0 || bar->win->attached)
        return GetScrollRange(hwnd, nBar, lpMinPos, lpMaxPos);

    *lpMinPos = bar->si.nMin;
    *lpMaxPos = bar->si.nMax;
    return TRUE;
}

BOOL WINAPI OverSB_ShowScrollBar(HWND hwnd, int wBar, BOOL bShow)
{
    OSBWND *win = FindWindowBars(hwnd);
    int     i;

    if (win == 0)
        return ShowScrollBar(hwnd, wBar, bShow);

    for (i = 0; i < 2; i++)
    {
        if (wBar == i || wBar == SB_BOTH)
            win->bars[i].fShown = bShow != FALSE;
    }

    Refresh(win);
    return TRUE;
}

BOOL WINAPI OverSB_EnableScrollBar(HWND hwnd, UINT wSBflags, UINT wArrows)
{
    OSBWND *win = FindWindowBars(hwnd);
    int     i;

    if (win == 0)
        return EnableScrollBar(hwnd, wSBflags, wArrows);

    // no arrows: a bar is enabled, or not
    for (i = 0; i < 2; i++)
    {
        if (wSBflags == (UINT)i || wSBflags == SB_BOTH)
        {
            win->bars[i].fEnabled = wArrows != ESB_DISABLE_BOTH;
            InvalidateRect(win->bars[i].hwnd, 0, FALSE);
        }
    }

    return TRUE;
}

BOOL WINAPI OverSB_GetScrollBarInfo(HWND hwnd, LONG idObject, PSCROLLBARINFO psbi)
{
    OSBWND *win = FindWindowBars(hwnd);
    OSBAR  *bar;
    RECT    rect;
    int     start;
    int     size;

    if (win == 0 || (idObject != OBJID_VSCROLL && idObject != OBJID_HSCROLL))
        return GetScrollBarInfo(hwnd, idObject, psbi);

    bar = &win->bars[idObject == OBJID_VSCROLL ? SB_VERT : SB_HORZ];
    BarRect(bar, &rect);
    MapWindowPoints(win->owner, 0, (POINT *)&rect, 2);
    Thumb(bar, &start, &size);

    ZeroMemory(psbi->rgstate, sizeof(psbi->rgstate));
    psbi->rcScrollBar   = rect;
    psbi->dxyLineButton = 0;
    psbi->xyThumbTop    = start + EndInset(bar);
    psbi->xyThumbBottom = start + EndInset(bar) + size;

    if (!IsWindowVisible(bar->hwnd))
        psbi->rgstate[0] |= STATE_SYSTEM_INVISIBLE;

    if (!bar->fEnabled || !OverSB_CanScroll(&bar->si))
        psbi->rgstate[0] |= STATE_SYSTEM_UNAVAILABLE;

    if (bar->fDragging)
        psbi->rgstate[3] |= STATE_SYSTEM_PRESSED;

    return TRUE;
}

BOOL WINAPI OverSB_SetColors(HWND hwnd, const OVERSBCOLORS *colors)
{
    OSBWND *win = FindWindowBars(hwnd);

    if (win == 0)
        return FALSE;

    if (colors)
        win->colours = *colors;
    else
        DefaultColours(&win->colours);

    InvalidateRect(win->bars[0].hwnd, 0, FALSE);
    InvalidateRect(win->bars[1].hwnd, 0, FALSE);
    return TRUE;
}

BOOL WINAPI OverSB_SetSize(HWND hwnd, int nBar, int nIdle, int nHover)
{
    OSBWND *win = FindWindowBars(hwnd);
    int     i;

    if (win == 0 || nIdle < 1 || nHover < nIdle)
        return FALSE;

    for (i = 0; i < 2; i++)
    {
        if (nBar == i || nBar == SB_BOTH)
        {
            win->bars[i].nIdle  = nIdle;
            win->bars[i].nHover = nHover;
        }
    }

    Refresh(win);
    return TRUE;
}

BOOL WINAPI OverSB_SetStyle(HWND hwnd, UINT uStyle)
{
    OSBWND *win = FindWindowBars(hwnd);

    if (win == 0)
        return FALSE;

    win->style = uStyle;
    Refresh(win);
    return TRUE;
}
