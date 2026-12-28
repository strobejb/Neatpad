// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		TextPalette.h
//
//	PURPOSE:	The text's colours, read from .palette files (palettes/README.md):
//				palettes are laid one over another, the first underneath, and
//				resolved for the style (light or dark) and the accent colour.
//
#ifndef TEXTPALETTE_INCLUDED
#define TEXTPALETTE_INCLUDED

#include <map>
#include <stdint.h>
#include <string>
#include <vector>

#include "Syntax.h"
#include "TextViewDefs.h"

// A palette resolved: every colour as 0x00BBGGRR, and each kind of text's style
struct TextPalette
{
    uint32_t    colours[TXC_MAX_COLOURS]; // by TXC_* index
    uint32_t    caret;
    uint32_t    bracket;    // behind matching brackets
    uint32_t    whitespace; // the marks for spaces and tabs selected
    uint32_t    mismatched; // and for those out of place (whitespace-mismatch)
    SyntaxStyle syntax[SYNTAX_KINDS];

    // Colours for the window round the text, by key, only where a palette
    // gives them: window and window-text (the header bar and the bars below
    // the text), and sidebar, sidebar-text, sidebar-icon and sidebar-icon-active
    // (the folders the window's file is in), the folder panel's
    std::map<std::string, uint32_t> window;
};

// A palette's name, from its [palette] section: "" if it has none
std::string PaletteName(const std::string &text);

// The palettes' colours, the first underneath the rest, for the style (dark or
// not) and the accent colour (0x00BBGGRR)
void ResolvePalette(const std::vector<std::string> &palettes, bool dark, uint32_t accent, TextPalette *palette);

// A resolved palette's colour for a key (palettes/README.md), and for a syntax
// style whether it's bold or italic: false for a key it hasn't
bool PaletteKeyColour(const TextPalette &palette, const std::string &key, uint32_t *colour, bool *bold,
                      bool *italic);

#endif
