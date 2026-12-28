// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		preferences.h
//
//	PURPOSE:	Settings, for every window, kept in
//				~/.config/catch22/neatpad/settings.ini, and the Preferences
//				dialog that changes them
//
#ifndef NEATPAD_PREFERENCES_INCLUDED
#define NEATPAD_PREFERENCES_INCLUDED

#include <adwaita.h>

G_BEGIN_DECLS

typedef struct
{
    char    *style;   // "follow", "light" or "dark"
    char    *palette; // the text's colours: a palette's id (palette.h)
    gboolean system_font;
    char    *font;
    gboolean restore_session;
    gboolean discover_settings; // a file's .editorconfig, or its own indentation, says how it's laid out
    gboolean status_bar;
    gboolean line_numbers;
    int      line_spacing;   // extra pixels between lines
    int      filter_context; // lines shown round each filtered match
    gboolean current_line;
    gboolean highlight_changes;
    gboolean match_brackets;
    gboolean mismatched_whitespace; // indentation unlike the file's, and at line ends
    gboolean selected_whitespace;   // a dot for each space and an arrow for each tab selected
    gboolean change_markers;    // outlines and deletion marks, in a margin of their own
    gboolean long_lines;        // lines beyond long_line_column highlighted
    int      long_line_column;
    gboolean show_line_endings; // every line ending, not just mismatched ones
    int      tab_width;
    gboolean insert_spaces;
    gboolean auto_indent;
    char    *folder;       // the folder last opened beside the text: "" for none
    gboolean show_folder;  // its panel shown
    int      folder_width; // its panel's width, in pixels
    gboolean hidden_files; // the panel shows hidden files
    gboolean remember_folder; // a plain start shows the folder last shown, as Win32's
    char   **recent_folders;  // the folders opened in the panel, newest first, as Win32's
} Settings;

// The recent folders kept, at most
#define RECENT_FOLDERS_MAX 5

extern Settings settings;

void load_settings(void);
void save_settings(void);

// A folder opened in the panel heads the recent folders; clearing forgets them
void add_recent_folder(const char *path);
void clear_recent_folders(void);

// Preferences, over parent: each row changes a setting and saves it, then
// calls changed, to apply the settings to every window. Restore Defaults puts
// back every setting it shows.
void preferences_show(GtkWindow *parent, void (*changed)(void));

G_END_DECLS

#endif
