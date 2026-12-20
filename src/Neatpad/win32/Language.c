// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		Language.c
//
//	PURPOSE:	The status bar's language pane: the language the document is
//				coloured as, and a menu to pick another
//
#define STRICT

#include <windows.h>
#include <commctrl.h>
#include <tchar.h>
#include <stdlib.h>
#include "../../TextView/TextView.h"
#include "Neatpad.h"

extern HWND g_hwndTextView;
extern HWND g_hwndStatusbar;

#define PLAIN_TEXT _T("Plain Text")

// the menu's commands: plain text, then each definition by its index
#define IDM_LANGUAGE_PLAIN 1
#define IDM_LANGUAGE_FIRST 2

// the most languages the menu lists
#define MAX_LANGUAGES 512

typedef struct
{
    int   index;
    TCHAR name[TV_MAX_LANGUAGE_NAME];
} LANGUAGE;

static int CompareLanguages(const void *a, const void *b)
{
    return lstrcmpi(((const LANGUAGE *)a)->name, ((const LANGUAGE *)b)->name);
}

// The language the document is coloured as, in name (TV_MAX_LANGUAGE_NAME characters)
static void CurrentLanguage(TCHAR *name)
{
    int index = TextView_GetSyntax(g_hwndTextView);

    if (index < 0 || !TextView_GetSyntaxName(g_hwndTextView, index, name) || name[0] == 0)
        lstrcpy(name, PLAIN_TEXT);
}

//
//	The languages there are definitions for, in name order: a language's
//	first definition, as the one tried first. Returns how many there are.
//
static int ListLanguages(LANGUAGE *languages)
{
    TCHAR name[TV_MAX_LANGUAGE_NAME];
    int   count = 0;
    int   index;
    int   i;

    for (index = 0; count < MAX_LANGUAGES && TextView_GetSyntaxName(g_hwndTextView, index, name); index++)
    {
        BOOL listed = name[0] == 0;

        for (i = 0; i < count && !listed; i++)
            listed = lstrcmp(languages[i].name, name) == 0;

        if (!listed)
        {
            languages[count].index = index;
            lstrcpy(languages[count].name, name);
            count++;
        }
    }

    qsort(languages, count, sizeof(languages[0]), CompareLanguages);
    return count;
}

//
//	Show the document's language in the status bar
//
void UpdateLanguagePane(void)
{
    TCHAR name[TV_MAX_LANGUAGE_NAME];

    if (g_hwndStatusbar == 0 || g_hwndTextView == 0)
        return;

    CurrentLanguage(name);
    SetStatusBarText(g_hwndStatusbar, STATUS_PART_LANGUAGE, 0, _T(" %s"), name);
}

//
//	The language pane was clicked: a menu of the languages, above the pane, to
//	colour the document as another. The choice stays until another document is
//	opened, and over Save As unless the new name is one a definition is for.
//
void ShowLanguageMenu(HWND hwnd)
{
    static LANGUAGE languages[MAX_LANGUAGES];
    TCHAR           current[TV_MAX_LANGUAGE_NAME];
    HMENU           hMenu;
    RECT            rect;
    UINT            cmd;
    int             count;
    int             i;

    hMenu = CreatePopupMenu();

    if (hMenu == 0)
        return;

    CurrentLanguage(current);
    count = ListLanguages(languages);

    AppendMenu(hMenu, MF_STRING | (lstrcmp(current, PLAIN_TEXT) == 0 ? MF_CHECKED : 0), IDM_LANGUAGE_PLAIN,
               PLAIN_TEXT);
    AppendMenu(hMenu, MF_SEPARATOR, 0, 0);

    for (i = 0; i < count; i++)
    {
        UINT flags = MF_STRING | (lstrcmp(current, languages[i].name) == 0 ? MF_CHECKED : 0);

        AppendMenu(hMenu, flags, IDM_LANGUAGE_FIRST + i, languages[i].name);
    }

    SendMessage(g_hwndStatusbar, SB_GETRECT, STATUS_PART_LANGUAGE, (LPARAM)&rect);
    MapWindowPoints(g_hwndStatusbar, 0, (POINT *)&rect, 2);

    cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_BOTTOMALIGN | TPM_NONOTIFY, rect.right, rect.top,
                         0, hwnd, 0);
    DestroyMenu(hMenu);

    if (cmd == IDM_LANGUAGE_PLAIN)
        TextView_SetSyntax(g_hwndTextView, -1);
    else if (cmd >= IDM_LANGUAGE_FIRST && cmd < IDM_LANGUAGE_FIRST + (UINT)count)
        TextView_SetSyntax(g_hwndTextView, languages[cmd - IDM_LANGUAGE_FIRST].index);
    else
        return;

    UpdateLanguagePane();
}
