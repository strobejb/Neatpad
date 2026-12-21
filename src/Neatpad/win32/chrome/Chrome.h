// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		Chrome.h
//
//	PURPOSE:	The window's chrome in the palette's colours, round the text:
//				the title bar (Chrome.c), the status bar (ChromeStatusBar.c),
//				the menu bar and menus (ChromeMenu.c), the popup menus' items
//				(ChromeMenuItems.c), the search and Go
//				to Line bars (ChromeSearchBar.c) and the folder panel's tree
//				(ChromeSidebar.c). Neatpad opts in with
//				ChromeInit and ChromeApplyPalette, each bar with ChromeSearchBar and
//				its system colours taken from ChromeSysColour.
//
//				Off, nothing is subclassed and the windows look as Windows
//				draws them: build without NEATPAD_CHROME (or a part's own
//				switch below), or set the registry value Chrome to 0.
//
#ifndef NEATPAD_CHROME_INCLUDED
#define NEATPAD_CHROME_INCLUDED

#include <windows.h>
#include <commctrl.h>

// The whole chrome, and each part of it
#ifndef NEATPAD_CHROME
#define NEATPAD_CHROME 1
#endif

#define CHROME_TITLE 1
#define CHROME_STATUSBAR 1
#define CHROME_MENU 1
#define CHROME_MENUITEMS 1
#define CHROME_SEARCHBAR 1
#define CHROME_SIDEBAR 1

// The palette's colours for the chrome
typedef struct
{
    COLORREF back;    // the panels' background: the palette's sidebar colour, or the text's
    COLORREF text;    // the text's colour
    COLORREF subtext; // quieter text, as the folder panel's
    COLORREF dim;     // the line numbers' colour
    COLORREF line;    // a dividing line
    COLORREF hot;     // under the pointer
    COLORREF pushed;  // pressed, or a menu open
    COLORREF link;    // a link's text
    BOOL     dark;    // a dark background
} CHROMECOLOURS;

#if NEATPAD_CHROME

// In WM_CREATE, once the status bar's made
void ChromeInit(HWND hwndMain, HWND hwndStatusbar);

// As the palette changes, or the system's colours
void ChromeApplyPalette(void);

// The colour of a status bar link: COLOR_HOTLIGHT, without the chrome
COLORREF ChromeLinkColour(void);

// Once a bar's made: the search bar, or Go to Line's
void ChromeSearchBar(HWND hwndSearchBar);

// The bars' GetSysColor and GetSysColorBrush: the palette's colours in
// place of the system's, or the system's own without the chrome
COLORREF ChromeSysColour(int index);
HBRUSH   ChromeSysColourBrush(int index);

// A bar's label: the folder panel's text colour, or COLOR_BTNTEXT without the chrome
COLORREF ChromeLabelColour(void);

// The status bar's panes that open a menu or act on a click, as bits (1 << part):
// a rounded fill under the pointer, and while pressed, as GNOME's
void ChromeStatusBarClickable(UINT parts);

#if CHROME_MENUITEMS
// A popup menu item's icon, a glyph of the icon font in its check column (as
// SidebarIcons' 0xE8B7, a folder), each time its menu shows; 0 for none
void ChromeMenuItemIcon(HMENU hMenu, UINT id, WCHAR glyph);
#else
#define ChromeMenuItemIcon(hMenu, id, glyph)
#endif

#else

#define ChromeMenuItemIcon(hMenu, id, glyph)
#define ChromeInit(hwndMain, hwndStatusbar)
#define ChromeApplyPalette()
#define ChromeLinkColour() GetSysColor(COLOR_HOTLIGHT)
#define ChromeSearchBar(hwndSearchBar)
#define ChromeSysColour(index) GetSysColor(index)
#define ChromeSysColourBrush(index) GetSysColorBrush(index)
#define ChromeLabelColour() GetSysColor(COLOR_BTNTEXT)
#define ChromeStatusBarClickable(parts)

#endif

// The folder panel's tree (ChromeSidebar.c), as GNOME's. Without the chrome
// it's Explorer's tree, and these do nothing.
typedef void (*CHROMESIDEBARMENU)(HTREEITEM item, POINT pt, UINT align);

#if NEATPAD_CHROME && CHROME_SIDEBAR

// Once the tree's made: menu shows a row's menu, at pt (screen coordinates)
void ChromeSidebar(HWND hwndTree, CHROMESIDEBARMENU menu);

// Its layout for the panel's icons, size px, and its font and colours: FALSE
// if it's to lay itself out (no chrome, or no icons)
BOOL ChromeSidebarLayout(HIMAGELIST hIcons, int size, HFONT hFont, COLORREF panel, COLORREF text);

// Its notifications: what NM_CUSTOMDRAW returns, and TRUE for
// TVN_ITEMEXPANDING to keep the open folder open
LRESULT ChromeSidebarNotify(NMHDR *nmhdr);

// A row's menu is open (item), or closed (0)
void ChromeSidebarMenuRow(HTREEITEM item);

// The panel's gone
void ChromeSidebarDestroy(void);

#else

#define ChromeSidebar(hwndTree, menu)
#define ChromeSidebarLayout(hIcons, size, hFont, panel, text) FALSE
#define ChromeSidebarNotify(nmhdr) CDRF_DODEFAULT
#define ChromeSidebarMenuRow(item)
#define ChromeSidebarDestroy()

#endif

//
//	Shared by the chrome's files
//

BOOL ChromeEnabled(void);
void ChromeColours(CHROMECOLOURS *colours);

void ChromeStatusBarInit(HWND hwndStatusbar);
void ChromeStatusBarApply(const CHROMECOLOURS *colours);

void ChromeMenuInit(HWND hwndMain);
void ChromeMenuApply(const CHROMECOLOURS *colours);

void ChromeMenuItemsInit(void);
void ChromeMenuItemsApply(const CHROMECOLOURS *colours);

void ChromeSearchBarApply(const CHROMECOLOURS *colours);

#endif
