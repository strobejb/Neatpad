// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		primary.h
//
//	PURPOSE:	The modifier shortcuts and Ctrl+click take: Command on macOS,
//				as GTK's <Primary> is there and as a Mac app's are (a PC
//				keyboard's Ctrl is for something like Karabiner to make
//				Command); Control elsewhere
//
#ifndef PRIMARY_INCLUDED
#define PRIMARY_INCLUDED

#include <gdk/gdk.h>

#ifdef __APPLE__
#define PRIMARY_MASK GDK_META_MASK
#else
#define PRIMARY_MASK GDK_CONTROL_MASK
#endif

#endif
