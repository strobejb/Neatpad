// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		editor.h
//
//	PURPOSE:	What Neatpad's GNOME files share: a window's Editor, and each
//				file's functions the others call
//
#ifndef NEATPAD_EDITOR_INCLUDED
#define NEATPAD_EDITOR_INCLUDED

#include <adwaita.h>

#include "NeatpadTextView.h"
#include "palette.h"
#include "preferences.h"
#include "primary.h"
#include "recovery.h"
#include "sidebar.h"

G_BEGIN_DECLS

#define APP_ID      "net.catch22.Neatpad"

typedef struct FindInFiles   FindInFiles;
typedef struct PaletteEditor PaletteEditor;

// What a window holds: kept on the window as "editor"
typedef struct
{
    GtkWindow       *window;
    NeatpadTextView *view;
    AdwWindowTitle  *title;
    AdwToastOverlay *toasts;
    GtkWidget       *banner; // below the header bar (banner.c)
    GtkWidget       *banner_title;
    GtkWidget       *banner_buttons[2];
    int              notice;         // what the banner says: NOTICE_*
    gboolean         changes_let_be; // its close button let another program's changes be, until the file opens again
    GtkWidget       *recent_popover; // the Open button's recent files
    GtkListBox      *recent_list;
    char            *recent_uri;   // the recent file being opened
    char            *recent_store; // or the unsaved document
    GtkSearchBar    *search_bar;
    GtkSearchEntry  *search_entry;
    guint            match;      // the search options, the find bar's and Find in Files': NEATPAD_MATCH_*
    GtkWidget       *options[2]; // their buttons, one in each bar
    gboolean         filtering; // only the lines that match show, or every match is highlighted
    GtkWidget       *replace_row;
    GtkEntry        *replace_entry;
    GtkSearchBar    *goto_bar;
    GtkSearchBar    *files_bar;  // Find in Files' bar (searchfiles.c)
    FindInFiles     *find_files;
    GtkEntry        *goto_entry;
    GtkButton       *goto_button; // Go, or Index File for a line not indexed yet
    GtkLabel        *goto_status; // why the line can't be gone to yet, or at all
    GtkWidget       *status_bar;
    GtkLabel        *position; // the status bar's panes, as Win32 Neatpad's
    GtkLabel        *doc_stats;
    GtkLabel        *index;
    guint            index_idle; // the index link's click, acted on once the label is done with it
    GtkLabel        *zoom_pane;
    GtkWidget       *zoom_reset; // the main menu's zoom, between - and +
    GtkLabel        *line_format;
    GtkLabel        *encoding;
    GtkWidget       *info; // the document's information (info.c), while it's shown, and its rows
    GtkLabel        *info_name;
    GtkLabel        *info_folder;
    GtkWidget       *info_copy;        // the name and folder: copies the path
    GtkWidget       *info_language;    // combo rows
    GtkWidget       *info_line_format;
    GtkWidget       *info_encoding;
    GtkWidget       *info_normalize;   // shown while the line endings are mixed
    GtkWidget       *info_show_all;
    GtkLabel        *info_size;
    GtkLabel        *info_lines;
    GtkLabel        *info_index;
    GtkLabel        *info_chars;
    gboolean         info_updating;    // its rows being set, not picked
    AdwToastOverlay *info_toasts;
    char            *language;        // the syntax colouring's, or 0
    gboolean         language_picked; // by the user, not by the file's name
    int              zoom; // percent of the font's size
    double           zoom_rest; // a fine-grained wheel's turn, short of a notch
    GFile           *file; // 0 until opened or saved
    GFileMonitor    *monitor;   // watching it for other programs' changes
    gboolean         on_disk;   // the file as last seen: there, its size and time
    goffset          size;
    gint64           modified;
    gboolean         following; // read-only, taking in what's appended
    Recovery        *recovery;
    gboolean         closing;
    GtkWidget       *split;         // the folder panel beside the text: a GtkPaned
    Sidebar         *sidebar;
    GtkWidget       *folder_button; // shows and hides it, once there's a folder
    guint            width_idle;    // saves the panel's width, once it's dragged
    gboolean         keeps_folder;  // its folder is the next start's: a plain start's
                                    // window or a file's, not a new window's, as Win32's
    GtkWidget       *palette_split;  // the palette editor beside the text and the folder panel
    PaletteEditor   *palette_editor; // while it's open
} Editor;

// What the banner below the header bar says, as Win32 Neatpad's notification bar
enum
{
    NOTICE_NONE,
    NOTICE_RECOVERED,          // a file's unsaved changes, after a crash: Revert to Saved
    NOTICE_RECOVERED_UNTITLED, // an unsaved document: Discard Document
    NOTICE_RESTORED,           // a file's unsaved changes, kept as a session
    NOTICE_RESTORED_UNTITLED,
    NOTICE_RECOVERY_FAILED,    // recovery data can't be written
    NOTICE_CHANGED,            // another program changed the file: Reload
    NOTICE_GREW,               // or added to it, as to a log: Follow
    NOTICE_DELETED,            // or deleted or moved it
    NOTICE_FOLLOWING           // the file is followed as it grows: Stop
};

// What to do once a document's changes are saved or discarded
typedef void (*EditorThen)(Editor *editor);

//
//	Saving. Each takes what to do after it's saved, as saving before closing
//	or opening another file needs.
//
typedef struct
{
    GtkWindow *window;
    EditorThen then;

    // Save As: where, and how
    GFile   *file;
    guint    encoding;
    gboolean bom;
    guint    line_break;
} Pending;

// GNOME's monospace font, as the settings portal or GNOME's own settings give
// it: 0 where neither does (appearance.c)
extern char      *desktop_font;
extern GSettings *desktop;

// The application's own CSS (appearance.c)
extern const char app_css[];
char *app_sizes_css(int control);

// The banner below the header bar (banner.c)
GtkWidget *banner_new(Editor *editor);
void       show_notice(Editor *editor, int notice);
void       hide_notice(Editor *editor);

// The window, and what its parts share (window.c)
Editor    *editor_of(gpointer window);
void       toast(Editor *editor, const char *message);
void       apply_settings(Editor *editor);
void       apply_settings_everywhere(void);
char      *display_path(GFile *file);
char      *display_folder(GFile *file);
void       update_title(Editor *editor);
void       set_folder(Editor *editor, GFile *folder, gboolean shown);
void       open_folder(Editor *editor, GFile *folder); // shown, and remembered
GtkWindow *editor_window_new(GtkApplication *app, GFile *file);

// Opening, saving and closing (files.c)
void        watch_file(Editor *editor);
gboolean    load(Editor *editor, GFile *file);
gboolean    open_file(Editor *editor, GFile *file);
gboolean    restore_or_open(Editor *editor, const char *store);
Pending    *pending_new(Editor *editor, EditorThen then);
void        pending_free(Pending *pending);
void        action_encoding(GSimpleAction *action, GVariant *value, gpointer data);
void        update_encoding_state(Editor *editor);
void        unless_unsaved(Editor *editor, EditorThen then);
gboolean    on_close_request(GtkWindow *window, gpointer data);
void        open_recent_now(Editor *editor);
void        restore_recent_now(Editor *editor);
void        reload_now(Editor *editor);
void        discard_now(Editor *editor);
void        new_now(Editor *editor);
void        follow_now(Editor *editor);
void        unless_discarding(Editor *editor, const char *heading, const char *verb, EditorThen then);
void        action_new(GSimpleAction *action, GVariant *parameter, gpointer data);
void        action_open(GSimpleAction *action, GVariant *parameter, gpointer data);
void        action_save(GSimpleAction *action, GVariant *parameter, gpointer data);
void        action_save_as(GSimpleAction *action, GVariant *parameter, gpointer data);
void        action_discard(GSimpleAction *action, GVariant *parameter, gpointer data);
void        action_follow(GSimpleAction *action, GVariant *state, gpointer data);
GMenuModel *encoding_menu(void);
void        action_go_to_file(GSimpleAction *action, GVariant *parameter, gpointer data);

// Recent files (recent.c)
void   remember(GFile *file);
GList *recent_files(void);
void   on_recent_activated(GtkListBox *list, GtkListBoxRow *row, gpointer data);
void   update_recent(Editor *editor);
void   on_recent_changed(GtkRecentManager *manager, gpointer window);
void   on_recent_shown(GtkWidget *popover, gpointer data);
void   action_open_recent(GSimpleAction *action, GVariant *parameter, gpointer data);
void   action_open_previous(GSimpleAction *action, GVariant *parameter, gpointer data);

// Syntax colouring (syntax.c)
void   choose_syntax(Editor *editor);
char **syntax_languages(void);
void   pick_language(Editor *editor, const char *language);

// Find, replace and go to line (search.c)
void       on_goto_index_changed(NeatpadTextView *view, gpointer data);
void       action_find(GSimpleAction *action, GVariant *parameter, gpointer data);
void       action_replace(GSimpleAction *action, GVariant *parameter, gpointer data);
void       action_find_next(GSimpleAction *action, GVariant *parameter, gpointer data);
void       action_find_previous(GSimpleAction *action, GVariant *parameter, gpointer data);
void       action_go_to_line(GSimpleAction *action, GVariant *parameter, gpointer data);
void       action_matching_bracket(GSimpleAction *action, GVariant *parameter, gpointer data);
GtkWidget *search_bar(Editor *editor);
GtkWidget *search_options(Editor *editor, int bar);
void       show_regex(Editor *editor, GtkWidget *entry);
void       action_match_option(GSimpleAction *action, GVariant *state, gpointer data);
GtkWidget *goto_bar(Editor *editor);

// Reshaping the selected lines: Toggle Comment (format.c)
void action_format(GSimpleAction *action, GVariant *parameter, gpointer data);

// Find in Files (searchfiles.c)
GtkWidget *files_bar(Editor *editor);
void       find_files_free(FindInFiles *files);
void       action_find_in_files(GSimpleAction *action, GVariant *parameter, gpointer data);
void       find_files_options_changed(FindInFiles *files);

// The status bar and the zoom (statusbar.c)
void        format_byte_size(char *text, size_t length, guint64 bytes);
void        format_count(char *text, size_t length, guint64 count);
gboolean    on_index_link(GtkLabel *label, const char *uri, gpointer data);
void        update_status(Editor *editor);
void        action_convert_line_endings(GSimpleAction *action, GVariant *parameter, gpointer data);
gboolean    on_zoom_scroll(GtkEventControllerScroll *controller, double dx, double dy, gpointer data);
void        action_zoom_in(GSimpleAction *action, GVariant *parameter, gpointer data);
void        action_zoom_out(GSimpleAction *action, GVariant *parameter, gpointer data);
void        action_zoom_reset(GSimpleAction *action, GVariant *parameter, gpointer data);
GMenuModel *line_endings_menu(void);
GtkWidget  *zoom_row(Editor *editor);
GtkWidget  *status_bar(Editor *editor);
void        action_show_line_endings(GSimpleAction *action, GVariant *state, gpointer data);

// The document's information (info.c)
void       update_info(Editor *editor);
void       action_info(GSimpleAction *action, GVariant *parameter, gpointer data);
GtkWidget *info_button(void);

// The palette editor (palette-editor.c): a panel at the window's right, the
// text in its colours while it's open
void palette_editor_show(Editor *editor);
void palette_editor_refresh(Editor *editor);
void palette_editor_follow_caret(Editor *editor);
void action_edit_palette(GSimpleAction *action, GVariant *parameter, gpointer data);

// The style, the palette and the fonts (appearance.c)
void       apply_style(void);
void       apply_scheme(Editor *editor);
// The text in a palette's colours, from its text, which needn't be saved: the
// palette editor's, in the style it's editing
void       preview_palette(Editor *editor, const char *text, gboolean dark);
void       on_style_changed(GObject *manager, GParamSpec *spec, gpointer window);
GtkWidget *style_switcher(void);
void       watch_desktop_font(void);
void       action_style(GSimpleAction *action, GVariant *state, gpointer data);

// The application (neatpad.c)
GtkWindow *window_of(GtkApplication *app, GFile *file);
void       present_file(GtkApplication *app, GFile *file);

G_END_DECLS

#endif
