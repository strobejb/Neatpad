// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		OverScroll.h
//
//	PURPOSE:	Overlay scrollbars for Win32 windows: thin bars over the content,
//				shown while it scrolls and widened as the pointer nears them,
//				in any colours. The API is the Win32 scrollbar API, prefixed
//				OverSB_, as coolscroll's was CoolSB_: on a window without
//				overlay bars each call is the Win32 one.
//
//				A window you own calls InitializeOverSB, and is made without
//				WS_VSCROLL and WS_HSCROLL. A common control that sets its own
//				scroll info (a TreeView) is given OverSB_AttachControl instead.
//
#ifndef OVERSCROLL_INCLUDED
#define OVERSCROLL_INCLUDED

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

// OverSB_SetStyle: the bar hides when idle (the default), or stays shown, at its
// hover width, as it also does while Windows' "Always show scrollbars" is on
#define OSBS_AUTOHIDE 0
#define OSBS_ALWAYSSHOW 1

// The bar's colours: the track (usually the window's background) and the thumb,
// as it is, with the pointer over it, and dragged
typedef struct
{
    COLORREF crTrack;
    COLORREF crThumb;
    COLORREF crThumbHot;
    COLORREF crThumbPressed;
} OVERSBCOLORS;

// NM_CUSTOMDRAW, sent to the window the bars are over (the control's parent, for
// an attached control), with idFrom SB_HORZ or SB_VERT: CDDS_PREPAINT for the
// bar, then CDDS_ITEMPREPAINT with dwItemSpec OSBP_THUMB if it asks
#define OSBP_THUMB 1

BOOL WINAPI InitializeOverSB(HWND hwnd);
BOOL WINAPI UninitializeOverSB(HWND hwnd);

// The control's parent must hold only it: the control is sized so its own bars
// fall outside the parent, which cuts them off
BOOL WINAPI OverSB_AttachControl(HWND hwnd);

int WINAPI  OverSB_SetScrollInfo(HWND hwnd, int nBar, LPCSCROLLINFO lpsi, BOOL fRedraw);
BOOL WINAPI OverSB_GetScrollInfo(HWND hwnd, int nBar, LPSCROLLINFO lpsi);
int WINAPI  OverSB_SetScrollPos(HWND hwnd, int nBar, int nPos, BOOL fRedraw);
int WINAPI  OverSB_GetScrollPos(HWND hwnd, int nBar);
BOOL WINAPI OverSB_SetScrollRange(HWND hwnd, int nBar, int nMinPos, int nMaxPos, BOOL fRedraw);
BOOL WINAPI OverSB_GetScrollRange(HWND hwnd, int nBar, LPINT lpMinPos, LPINT lpMaxPos);
BOOL WINAPI OverSB_ShowScrollBar(HWND hwnd, int wBar, BOOL bShow);
BOOL WINAPI OverSB_EnableScrollBar(HWND hwnd, UINT wSBflags, UINT wArrows);
BOOL WINAPI OverSB_GetScrollBarInfo(HWND hwnd, LONG idObject, PSCROLLBARINFO psbi);

BOOL WINAPI OverSB_SetColors(HWND hwnd, const OVERSBCOLORS *colors);
BOOL WINAPI OverSB_SetSize(HWND hwnd, int nBar, int nIdle, int nHover);
BOOL WINAPI OverSB_SetStyle(HWND hwnd, UINT uStyle);

//
//	The arithmetic along a bar, without a window: positions run from nMin to
//	nMax less the page, as Win32's do, and length is the bar's in pixels
//

// Whether there's more than a page to scroll
BOOL WINAPI OverSB_CanScroll(const SCROLLINFO *si);

// A position kept within the range, as SetScrollInfo keeps it
int WINAPI OverSB_ClampPos(const SCROLLINFO *si, int nPos);

// Where the thumb starts, and its size, for a position
void WINAPI OverSB_ThumbExtent(const SCROLLINFO *si, int nPos, int length, int minThumb, int *start, int *size);

// The position a thumb starting there shows, as it's dragged
int WINAPI OverSB_PosFromThumb(const SCROLLINFO *si, int length, int minThumb, int start);

// What a click at a point on the bar does: SB_PAGEUP or SB_PAGEDOWN, or -1 on the thumb
int WINAPI OverSB_PageFromPoint(const SCROLLINFO *si, int length, int minThumb, int at);

#ifdef __cplusplus
}
#endif

#endif
