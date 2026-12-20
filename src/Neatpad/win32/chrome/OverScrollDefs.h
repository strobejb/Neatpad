// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		OverScrollDefs.h
//
//	PURPOSE:	What OverScroll builds with: set a feature to 0 to leave it out,
//				and the sizes and times its bars use unless told otherwise
//
#ifndef OVERSCROLL_USERDEFS_INCLUDED
#define OVERSCROLL_USERDEFS_INCLUDED

// OverSB_AttachControl: overlay bars for a common control, mirroring its own
#define OVERSB_ATTACH 1

// NM_CUSTOMDRAW notifications, so the window can draw a bar itself
#define OVERSB_CUSTOMDRAW 1

// The bar's width in logical pixels, idle (scrolling) and hovered
#define OVERSB_IDLE_WIDTH 3
#define OVERSB_HOVER_WIDTH 10

// How near the edge, in logical pixels, the pointer wakes the bar
#define OVERSB_REACH 12

// The thumb's least length, in logical pixels
#define OVERSB_MIN_THUMB 24

// The gap the thumb keeps from each end of the bar, in logical pixels, as it
// keeps from the window's edge
#define OVERSB_END_INSET 2

// How long the bar stays after scrolling stops, and its fade: steps and their time
#define OVERSB_IDLE_MS 1500
#define OVERSB_FADE_STEPS 8
#define OVERSB_FADE_MS 30

// Paging while the button is held: the wait before it repeats, then each repeat
#define OVERSB_REPEAT_DELAY 400
#define OVERSB_REPEAT_MS 50

#endif
