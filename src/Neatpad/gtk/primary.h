// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		primary.h
//
//	PURPOSE:	The modifier shortcuts and Ctrl+click take: Command on macOS,
//				as a Mac app's are (a PC keyboard's Ctrl is for something like
//				Karabiner to make Command); Control elsewhere.
//
//				GTK's <Primary> is Control on macOS too, and Command comes as
//				Meta, so shortcuts there are written with PRIMARY: <Meta>
//
#ifndef PRIMARY_INCLUDED
#define PRIMARY_INCLUDED

#include <gdk/gdk.h>

#ifdef __APPLE__
#define PRIMARY_MASK GDK_META_MASK
#define PRIMARY      "<Meta>"
#define SHOW_HIDDEN  "<Meta><Shift>period" // as Finder's; Command+H is the Mac's Hide
#else
#define PRIMARY_MASK GDK_CONTROL_MASK
#define PRIMARY      "<Primary>"
#define SHOW_HIDDEN  "<Primary>h"
#endif

#endif
