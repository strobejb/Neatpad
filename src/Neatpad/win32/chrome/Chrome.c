// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		Chrome.c
//
//	PURPOSE:	The chrome's switch and its colours, from the palette as the
//				folder panel takes them, and the title bar: dark on a dark
//				palette, and on Windows 11 in the panels' own colours, both
//				through DWM's documented attributes.
//
#define STRICT

#include <windows.h>
#include <dwmapi.h>
#include <tchar.h>
#include "../../../TextView/TextView.h"
#include "../Neatpad.h"
#include "../IniFile.h"
#include "Chrome.h"

#pragma comment(lib, "dwmapi.lib")

#if NEATPAD_CHROME

// Windows 10 20H1 on, and Windows 11's (build 22000) colours
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#define DWMWA_CAPTION_COLOR 35
#define DWMWA_TEXT_COLOR 36
#endif

static HWND     g_hwndChromeMain;
static BOOL     g_fChrome;
static BOOL     g_fLinkSet;
static COLORREF g_rgbLink;

BOOL ChromeEnabled(void)
{
    return g_fChrome;
}

// colour a, percent of the way to colour b
static COLORREF Mix(COLORREF a, COLORREF b, int percent)
{
    return RGB(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * percent / 100,
               GetGValue(a) + (GetGValue(b) - GetGValue(a)) * percent / 100,
               GetBValue(a) + (GetBValue(b) - GetBValue(a)) * percent / 100);
}

//
//	The palette's colours, as the folder panel has them: its background the
//	palette's sidebar colour, or the text's; without a text view, the system's
//
void ChromeColours(CHROMECOLOURS *colours)
{
    COLORREF back    = GetSysColor(COLOR_WINDOW);
    COLORREF text    = GetSysColor(COLOR_WINDOWTEXT);
    COLORREF numbers = GetSysColor(COLOR_GRAYTEXT);
    COLORREF subtext;
    COLORREF given;

    if (g_hwndTextView)
    {
        back    = TextView_GetColor(g_hwndTextView, TXC_BACKGROUND);
        text    = TextView_GetColor(g_hwndTextView, TXC_FOREGROUND);
        numbers = TextView_GetColor(g_hwndTextView, TXC_LINENUMBERTEXT);
    }

    subtext = Mix(numbers, text, 50);

    if (g_hwndTextView && TextView_GetWindowColour(g_hwndTextView, "sidebar", &given))
        back = given;

    if (g_hwndTextView && TextView_GetWindowColour(g_hwndTextView, "sidebar-text", &given))
        subtext = given;

    colours->back    = back;
    colours->text    = text;
    colours->subtext = subtext;
    colours->dim     = numbers;
    colours->line    = Mix(back, numbers, 35);
    colours->hot     = Mix(back, text, 12);
    colours->pushed  = Mix(back, text, 20);
    colours->dark    = GetRValue(back) * 2126 + GetGValue(back) * 7152 + GetBValue(back) * 722 < 128 * 10000;

    // Adwaita's link colours, light and dark
    colours->link = colours->dark ? RGB(0x78, 0xAE, 0xED) : GetSysColor(COLOR_HOTLIGHT);
}

COLORREF ChromeLinkColour(void)
{
    return g_fLinkSet ? g_rgbLink : GetSysColor(COLOR_HOTLIGHT);
}

//
//	The title bar: dark, or not, as the palette is; and on Windows 11 the
//	panels' background, the text's colour and a border of the dividing lines'.
//	Older Windows refuses what it doesn't know, and keeps its own.
//
#if CHROME_TITLE
static void ApplyTitle(const CHROMECOLOURS *colours)
{
    BOOL     dark    = colours->dark;
    COLORREF caption = colours->back;
    COLORREF text    = colours->text;
    COLORREF border  = colours->line;

    DwmSetWindowAttribute(g_hwndChromeMain, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    DwmSetWindowAttribute(g_hwndChromeMain, DWMWA_CAPTION_COLOR, &caption, sizeof(caption));
    DwmSetWindowAttribute(g_hwndChromeMain, DWMWA_TEXT_COLOR, &text, sizeof(text));
    DwmSetWindowAttribute(g_hwndChromeMain, DWMWA_BORDER_COLOR, &border, sizeof(border));
}
#endif

void ChromeApplyPalette(void)
{
    CHROMECOLOURS colours;

    if (!g_fChrome)
        return;

    ChromeColours(&colours);

    g_rgbLink  = colours.link;
    g_fLinkSet = TRUE;

#if CHROME_TITLE
    ApplyTitle(&colours);
#endif

#if CHROME_STATUSBAR
    ChromeStatusBarApply(&colours);
#endif

#if CHROME_MENU
    ChromeMenuApply(&colours);
#endif

#if CHROME_MENUITEMS
    ChromeMenuItemsApply(&colours);
#endif

#if CHROME_SEARCHBAR
    ChromeSearchBarApply(&colours);
#endif
}

//
//	Turn the chrome on, unless settings.ini's chrome is false
//
void ChromeInit(HWND hwndMain, HWND hwndStatusbar)
{
    INIFILE *ini = SettingsOpen();
    BOOL     on  = IniGetBool(ini, L"editor", L"chrome", TRUE);

    SettingsClose(ini, FALSE);

    if (!on)
        return;

    g_hwndChromeMain = hwndMain;
    g_fChrome        = TRUE;

#if CHROME_STATUSBAR
    ChromeStatusBarInit(hwndStatusbar);
#endif

#if CHROME_MENU
    ChromeMenuInit(hwndMain);
#endif

#if CHROME_MENUITEMS
    ChromeMenuItemsInit();
#endif

    ChromeApplyPalette();
}

#endif
