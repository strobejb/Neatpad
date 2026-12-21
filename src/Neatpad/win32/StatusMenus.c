// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	StatusMenus.c
//
//	The status bar's panes, clicked, as GNOME's status bar has them: the line
//	endings' menu (convert them, or how they're shown), the encoding's (Save
//	As with another encoding), the language's (Language.c), and the zoom's,
//	which resets it. Each menu opens above its pane.
//
#define STRICT

#include <windows.h>
#include <tchar.h>
#include <commctrl.h>
#include "../../TextView/TextView.h"
#include "Neatpad.h"
#include "resource.h"

#define IDM_ENCODING_FIRST 1

extern HWND g_hwndStatusbar;

// where the next menu opens instead of above its pane: below this, its
// right edge at this's (StatusMenuAt, for the document's information)
static const RECT *g_below;

// The encodings, as the GTK app's Save with Encoding lists them
static const struct
{
    const TCHAR *label;
    UINT         encoding;
    BOOL         bom;
} g_encodings[] = {
    {_T("ASCII (Latin-1)"), NCP_ASCII, FALSE}, {_T("UTF-8"), NCP_UTF8, FALSE},
    {_T("UTF-8 with BOM"), NCP_UTF8, TRUE},    {_T("UTF-16 LE"), NCP_UTF16, TRUE},
    {_T("UTF-16 BE"), NCP_UTF16BE, TRUE},      {_T("UTF-32 LE"), NCP_UTF32, TRUE},
    {_T("UTF-32 BE"), NCP_UTF32BE, TRUE},
};

// An encoding's group in the menu: ASCII, UTF-8, UTF-16 or UTF-32
static int Group(UINT encoding)
{
    switch (encoding)
    {
    case NCP_UTF8:
        return 1;

    case NCP_UTF16:
    case NCP_UTF16BE:
        return 2;

    case NCP_UTF32:
    case NCP_UTF32BE:
        return 3;

    default:
        return 0;
    }
}

// A menu above a pane, its right edge at the pane's: the command chosen, or 0
UINT TrackPaneMenu(HWND hwnd, HMENU menu, int part)
{
    RECT rect;

    if (g_below)
    {
        return TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_TOPALIGN | TPM_NONOTIFY, g_below->right,
                              g_below->bottom, 0, hwnd, 0);
    }

    SendMessage(g_hwndStatusbar, SB_GETRECT, part, (LPARAM)&rect);
    MapWindowPoints(g_hwndStatusbar, 0, (POINT *)&rect, 2);

    return TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_BOTTOMALIGN | TPM_NONOTIFY, rect.right, rect.top,
                          0, hwnd, 0);
}

//
//	Line endings: View > Line Endings' items, as the GTK pane's menu has them
//
static void ShowLineEndingsMenu(HWND hwnd)
{
    HMENU menu = CreatePopupMenu();
    UINT  cmd;

    if (menu == 0)
        return;

    AppendMenu(menu, MF_STRING, ID_LINEENDINGS_NORMALISE, _T("&Normalize"));
    AppendMenu(menu, MF_STRING, ID_LINEENDINGS_CONVERTTOWINDOWS, _T("Convert to &Windows (CRLF)"));
    AppendMenu(menu, MF_STRING, ID_LINEENDINGS_CONVERTTOLINUX, _T("Convert to &Unix (LF)"));
    AppendMenu(menu, MF_STRING, ID_LINEENDINGS_CONVERTTOMAC, _T("Convert to &Mac (CR)"));
    AppendMenu(menu, MF_SEPARATOR, 0, 0);
    AppendMenu(menu, MF_STRING, ID_LINEENDINGS_ALWAYSSHOW, _T("&Always Show"));
    AppendMenu(menu, MF_STRING, ID_LINEENDINGS_HIGHLIGHTMALFORMED, _T("Only &Mismatched"));
    CheckMenuRadioItem(menu, ID_LINEENDINGS_ALWAYSSHOW, ID_LINEENDINGS_HIGHLIGHTMALFORMED,
                       g_fShowLineEndings ? ID_LINEENDINGS_ALWAYSSHOW : ID_LINEENDINGS_HIGHLIGHTMALFORMED,
                       MF_BYCOMMAND);

    cmd = TrackPaneMenu(hwnd, menu, STATUS_PART_LINEFMT);
    DestroyMenu(menu);

    // the main menu's commands
    if (cmd)
        SendMessage(hwnd, WM_COMMAND, cmd, 0);
}

//
//	The encoding: Save As with the one chosen, the document's own checked
//
static void ShowEncodingMenu(HWND hwnd)
{
    HMENU       menu   = CreatePopupMenu();
    UINT        format = TextView_GetFormat(g_hwndTextView);
    BOOL        bom    = TextView_GetBom(g_hwndTextView);
    SAVEOPTIONS options;
    UINT        cmd;
    int         i;

    if (menu == 0)
        return;

    // a heading, as the GTK menu's section has
    AppendMenu(menu, MF_STRING | MF_GRAYED, 0, _T("Save with Encoding"));
    AppendMenu(menu, MF_SEPARATOR, 0, 0);

    for (i = 0; i < ARRAYSIZE(g_encodings); i++)
    {
        BOOL current = g_encodings[i].encoding == format && (format != NCP_UTF8 || g_encodings[i].bom == bom);

        // a separator between the groups, as GNOME's: ASCII, UTF-8, UTF-16, UTF-32
        if (i > 0 && Group(g_encodings[i].encoding) != Group(g_encodings[i - 1].encoding))
            AppendMenu(menu, MF_SEPARATOR, 0, 0);

        AppendMenu(menu, MF_STRING | (current ? MF_CHECKED : 0), IDM_ENCODING_FIRST + i, g_encodings[i].label);
    }

    cmd = TrackPaneMenu(hwnd, menu, STATUS_PART_ENCODING);
    DestroyMenu(menu);

    if (cmd < IDM_ENCODING_FIRST || cmd >= IDM_ENCODING_FIRST + ARRAYSIZE(g_encodings))
        return;

    options.nEncoding  = g_encodings[cmd - IDM_ENCODING_FIRST].encoding;
    options.fBom       = g_encodings[cmd - IDM_ENCODING_FIRST].bom;
    options.nLineBreak = 0;
    NeatpadSaveFileAsWith(hwnd, &options);
}

//
//	A pane's menu, below a rect on the screen rather than above the pane
//
void StatusMenuAt(HWND hwnd, int part, const RECT *below)
{
    g_below = below;
    StatusBarClick(hwnd, part);
    g_below = 0;
}

//
//	A pane clicked (NM_CLICK): its menu, or what it does
//
void StatusBarClick(HWND hwnd, int part)
{
    switch (part)
    {
    case STATUS_PART_LINEFMT:
        ShowLineEndingsMenu(hwnd);
        break;

    case STATUS_PART_ENCODING:
        ShowEncodingMenu(hwnd);
        break;

    case STATUS_PART_LANGUAGE:
        ShowLanguageMenu(hwnd);
        break;

    // back to 100%, as GNOME's
    case STATUS_PART_ZOOM:
        SendMessage(hwnd, WM_COMMAND, ID_ZOOM_RESTOREDEFAULTZOOM, 0);
        break;
    }
}
