// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		primary.h
//
//	PURPOSE:	The modifier shortcuts and Ctrl+click take: Command on macOS,
//				as GTK's <Primary> is there, and Control too, as a PC
//				keyboard's Ctrl may come as either; Control elsewhere
//
#ifndef PRIMARY_INCLUDED
#define PRIMARY_INCLUDED

#include <gdk/gdk.h>

#ifdef __APPLE__
#define PRIMARY_MASK         (GDK_META_MASK | GDK_CONTROL_MASK)
#define PRIMARY_TRIGGER(key) "<Primary>" key "|<Control>" key
#else
#define PRIMARY_MASK         GDK_CONTROL_MASK
#define PRIMARY_TRIGGER(key) "<Primary>" key
#endif

#endif
