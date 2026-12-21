// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		Palettes.h
//
//	PURPOSE:	The palettes to choose from, as the files have them: the
//				built-in ones (PALETTE resources, named by their file names) and
//				the user's own, from %APPDATA%\Catch22\neatpad\palettes
//
#ifndef PALETTES_INCLUDED
#define PALETTES_INCLUDED

#include <windows.h>
#include <tchar.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PALETTE_ID_MAX  64
#define PALETTE_LIST_MAX 63

// Adwaita: underneath every palette, and what's shown for an id there's no
// palette for
#define PALETTE_DEFAULT _T("adwaita")

// The colours saved in [colours], over Classic's: listed only where there are some
#define PALETTE_CUSTOM  _T("custom")

typedef struct
{
    TCHAR id[PALETTE_ID_MAX];   // its file name, without .palette
    TCHAR name[PALETTE_ID_MAX]; // [palette] name=
    BOOL  styles;               // it has [dark] colours, so follows the style
} PALETTEINFO;

// The palettes read again, Adwaita first, then by name: how many
int LoadPalettes(void);

// The palettes as last read, read if they haven't been
int                PaletteCount(void);
const PALETTEINFO *PaletteAt(int i);
const PALETTEINFO *PaletteFind(const TCHAR *id);

// The palette shown for an id: the id, or Adwaita if there's no such palette
// (the id is kept as it is, as settings.ini may have one from another Neatpad)
const TCHAR *PaletteShown(const TCHAR *id);

// Whether the light and dark styles apply: not to Custom, nor to a palette
// without [dark] colours
BOOL PaletteHasStyles(const TCHAR *id);

// A palette's UTF-8 text, the user's file before a built-in one, or 0: free() it
char *PaletteText(const TCHAR *id);

#ifdef __cplusplus
}
#endif

#endif
