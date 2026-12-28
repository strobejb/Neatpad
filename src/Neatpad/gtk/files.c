// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		files.c
//
//	PURPOSE:	Opening, saving and closing a window's document: Save As's
//				encodings and line endings, unsaved changes, and other programs'
//				changes to the file, reloaded or followed
//
#include <string.h>

#include "FileFinder.h"
#include "editor.h"

//
//	Other programs' changes to the file, as Win32 Neatpad notices them: the
//	file's size and time, compared with what they were when it was opened or
//	saved. A monitor says when to look, so Neatpad's own saves aren't news.
//	A followed file takes in what's appended, until it's rewritten shorter.
//
static void set_following(Editor *editor, gboolean following)
{
    GAction *action = g_action_map_lookup_action(G_ACTION_MAP(editor->window), "follow");

    editor->following = following;

    if (action)
        g_simple_action_set_state(G_SIMPLE_ACTION(action), g_variant_new_boolean(following));
}

// FALSE if the file can't be looked at just now, which isn't news either
static gboolean look_at_file(Editor *editor, gboolean *on_disk, goffset *size, gint64 *modified)
{
    gboolean   gone;
    GError    *error = 0;
    GFileInfo *info  = g_file_query_info(editor->file, G_FILE_ATTRIBUTE_STANDARD_SIZE "," G_FILE_ATTRIBUTE_TIME_MODIFIED
                                                          "," G_FILE_ATTRIBUTE_TIME_MODIFIED_USEC,
                                        G_FILE_QUERY_INFO_NONE, 0, &error);

    *on_disk  = info != 0;
    *size     = 0;
    *modified = 0;

    if (info)
    {
        *size     = g_file_info_get_size(info);
        *modified = (gint64)g_file_info_get_attribute_uint64(info, G_FILE_ATTRIBUTE_TIME_MODIFIED) * G_USEC_PER_SEC +
                    g_file_info_get_attribute_uint32(info, G_FILE_ATTRIBUTE_TIME_MODIFIED_USEC);
        g_object_unref(info);
        return TRUE;
    }

    gone = g_error_matches(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND);

    g_error_free(error);
    return gone;
}

static void check_file(Editor *editor)
{
    gboolean on_disk;
    goffset  size;
    gint64   modified;
    int      notice;

    if (!editor->file || !look_at_file(editor, &on_disk, &size, &modified))
        return;

    if (on_disk == editor->on_disk && (!on_disk || (size == editor->size && modified == editor->modified)))
        return;

    if (editor->following && on_disk && size >= editor->size && neatpad_text_view_update_tail(editor->view))
    {
        editor->size     = size;
        editor->modified = modified;
        return;
    }

    // a file that grew is offered to follow (which reads it again too), as
    // Win32's bar offers Tail, unless following would drop unsaved changes
    if (!on_disk)
        notice = NOTICE_DELETED;
    else if (editor->on_disk && size > editor->size && !neatpad_text_view_get_modified(editor->view))
        notice = NOTICE_GREW;
    else
        notice = NOTICE_CHANGED;

    editor->on_disk  = on_disk;
    editor->size     = size;
    editor->modified = modified;

    // the banner closed on a change before: this one is let be too
    if (editor->changes_let_be)
        return;

    set_following(editor, FALSE);
    show_notice(editor, notice);
}

static void on_file_changed(GFileMonitor *monitor, GFile *file, GFile *other, GFileMonitorEvent event,
                            gpointer data)
{
    (void)monitor;
    (void)file;
    (void)other;
    (void)event;
    check_file(data);
}

// Watch the window's file, as it is now
void watch_file(Editor *editor)
{
    GAction *follow = g_action_map_lookup_action(G_ACTION_MAP(editor->window), "follow");

    if (editor->monitor)
    {
        g_signal_handlers_disconnect_by_data(editor->monitor, editor);
        g_file_monitor_cancel(editor->monitor);
        g_clear_object(&editor->monitor);
    }

    editor->changes_let_be = FALSE;

    if (editor->file)
    {
        look_at_file(editor, &editor->on_disk, &editor->size, &editor->modified);
        editor->monitor = g_file_monitor_file(editor->file, G_FILE_MONITOR_WATCH_MOVES, 0, 0);

        if (editor->monitor)
        {
            g_file_monitor_set_rate_limit(editor->monitor, 250);
            g_signal_connect(editor->monitor, "changed", G_CALLBACK(on_file_changed), editor);
        }
    }

    // only a file on disk can be followed
    if (follow)
        g_simple_action_set_enabled(G_SIMPLE_ACTION(follow), editor->file != 0);
}

gboolean load(Editor *editor, GFile *file)
{
    char    *path = g_file_get_path(file);
    gboolean ok   = path && neatpad_text_view_open_file(editor->view, path);

    if (ok)
    {
        // the document it replaced has gone, and its store with it
        recovery_reset(editor->recovery);
        hide_notice(editor);
        set_following(editor, FALSE);
        g_set_object(&editor->file, file);
        watch_file(editor);
        editor->language_picked = FALSE;
        choose_syntax(editor);
        remember(file);
    }
    else
    {
        toast(editor, "Could not open the file");
    }

    g_free(path);
    update_title(editor);
    update_status(editor);
    return ok;
}

// A store's unsaved changes, in place of the window's document
static gboolean restore_store(Editor *editor, const char *store)
{
    char    *filename;
    gboolean session;

    if (!recovery_restore(editor->recovery, store, &filename, &session))
        return FALSE;

    set_following(editor, FALSE);
    g_clear_object(&editor->file);

    if (filename && *filename)
        editor->file = g_file_new_for_path(filename);

    watch_file(editor);
    editor->language_picked = FALSE;
    choose_syntax(editor);
    update_title(editor);
    update_status(editor);

    if (session)
        show_notice(editor, editor->file ? NOTICE_RESTORED : NOTICE_RESTORED_UNTITLED);
    else
        show_notice(editor, editor->file ? NOTICE_RECOVERED : NOTICE_RECOVERED_UNTITLED);

    g_free(filename);
    return TRUE;
}

// A file opened, with its unsaved changes if any were kept
gboolean open_file(Editor *editor, GFile *file)
{
    char *path  = g_file_get_path(file);
    char *store = path ? recovery_store_for(path) : 0;

    if (!load(editor, file))
    {
        // the file's gone, but its changes can still be restored
        if (store)
            restore_store(editor, store);
    }
    else if (store && !restore_store(editor, store))
    {
        // the changes were made to the file as it was, and it's changed
        // since: it stays as saved, and the changes, which can't be used,
        // go, so as not to be tried again
        if (recovery_discard(store))
            toast(editor, "Could not restore the unsaved changes: the saved file is shown");
    }

    g_free(store);
    g_free(path);
    return editor->file != 0;
}

// A store's unsaved changes, or if they can't be restored, the file they're
// for as it's saved. FALSE if there's neither.
gboolean restore_or_open(Editor *editor, const char *store)
{
    char    *filename;
    gboolean opened = FALSE;

    if (restore_store(editor, store))
        return TRUE;

    filename = neatpad_text_view_state_filename(store);

    if (filename && *filename && g_file_test(filename, G_FILE_TEST_EXISTS))
    {
        GFile *file = g_file_new_for_path(filename);

        opened = open_file(editor, file);
        g_object_unref(file);
    }

    g_free(filename);
    return opened;
}

Pending *pending_new(Editor *editor, EditorThen then)
{
    Pending *pending = g_new0(Pending, 1);

    pending->window = g_object_ref(editor->window);
    pending->then   = then;
    return pending;
}

void pending_free(Pending *pending)
{
    g_object_unref(pending->window);
    g_clear_object(&pending->file);
    g_free(pending);
}

//
//	Save to a file, in an NCP_* encoding, with a byte-order mark or not, and
//	line_break 0 to keep the line endings, or TXL_* to make them all one. The
//	store keeps what it needs from the file before it's saved over. Saved
//	another way, the document is opened again, as the file now is, and its
//	store starts afresh, as Win32's does.
//
static void save_to(Editor *editor, GFile *file, guint encoding, gboolean bom, guint line_break, EditorThen then)
{
    char    *path      = g_file_get_path(file);
    gboolean converted = encoding != neatpad_text_view_get_format(editor->view) || line_break != 0;
    gboolean ok;

    if (!converted)
        recovery_before_save(editor->recovery);

    ok = path && neatpad_text_view_save_file(editor->view, path, encoding, bom, line_break);
    g_free(path);

    if (!ok)
    {
        toast(editor, "Could not save the file");
        return;
    }

    if (converted)
    {
        recovery_reset(editor->recovery);
        set_following(editor, FALSE);
    }
    else
    {
        recovery_saved(editor->recovery);
    }

    hide_notice(editor);
    g_set_object(&editor->file, file);
    watch_file(editor);
    choose_syntax(editor);
    remember(file);
    update_title(editor);
    update_status(editor);

    if (then)
        then(editor);
}

static void save_pending(Pending *pending)
{
    save_to(editor_of(pending->window), pending->file, pending->encoding, pending->bom, pending->line_break,
            pending->then);
}

static void on_ascii_response(AdwAlertDialog *dialog, const char *response, gpointer data)
{
    Pending *pending = data;

    (void)dialog;

    if (g_str_equal(response, "save"))
        save_pending(pending);

    pending_free(pending);
}

//
//	Save As's encodings and line endings, as Win32's Save As has them. A
//	choice can't be a check box shown for one encoding alone, so UTF-8's
//	byte-order mark is an encoding of its own; UTF-16 and UTF-32 always have
//	one. ASCII is read as Latin-1 off Windows, and saved so.
//
static const struct
{
    const char *id;
    const char *label;
    guint       encoding;
    gboolean    bom;
} g_encodings[] = {
    {"ascii", "ASCII (Latin-1)", NCP_ASCII, FALSE},
    {"utf-8", "UTF-8", NCP_UTF8, FALSE},
    {"utf-8-bom", "UTF-8 with BOM", NCP_UTF8, TRUE},
    {"utf-16le", "UTF-16 LE", NCP_UTF16, TRUE},
    {"utf-16be", "UTF-16 BE", NCP_UTF16BE, TRUE},
    {"utf-32le", "UTF-32 LE", NCP_UTF32, TRUE},
    {"utf-32be", "UTF-32 BE", NCP_UTF32BE, TRUE},
};

static const struct
{
    const char *id;
    const char *label;
    guint       line_break;
} g_line_breaks[] = {
    {"keep", "Keep Existing", 0},
    {"lf", "Unix (LF)", TXL_LF},
    {"crlf", "Windows (CRLF)", TXL_CRLF},
    {"cr", "Mac (CR)", TXL_CR},
};

G_GNUC_BEGIN_IGNORE_DEPRECATIONS

//
//	Save, but ask first when Unicode becomes ASCII, which can't keep every
//	character
//
static void save_converting(Editor *editor, Pending *pending)
{
    AdwDialog *dialog;

    if (pending->encoding != NCP_ASCII || neatpad_text_view_get_format(editor->view) == NCP_ASCII)
    {
        save_pending(pending);
        pending_free(pending);
        return;
    }

    dialog = adw_alert_dialog_new("Save as ASCII?",
                                  "Characters that Latin-1 can\xe2\x80\x99t hold will be saved as \xe2\x80\x9c?\xe2\x80\x9d.");
    adw_alert_dialog_add_responses(ADW_ALERT_DIALOG(dialog), "cancel", "_Cancel", "save", "_Save", NULL);
    adw_alert_dialog_set_response_appearance(ADW_ALERT_DIALOG(dialog), "save", ADW_RESPONSE_DESTRUCTIVE);
    adw_alert_dialog_set_close_response(ADW_ALERT_DIALOG(dialog), "cancel");
    g_signal_connect(dialog, "response", G_CALLBACK(on_ascii_response), pending);
    adw_dialog_present(dialog, GTK_WIDGET(editor->window));
}

//
//	The file and how to save it are chosen
//
static void on_save_as_response(GtkNativeDialog *native, int response, gpointer data)
{
    Pending        *pending  = data;
    GtkFileChooser *chooser  = GTK_FILE_CHOOSER(native);
    Editor         *editor   = editor_of(pending->window);
    const char     *encoding = gtk_file_chooser_get_choice(chooser, "encoding");
    const char     *ending   = gtk_file_chooser_get_choice(chooser, "line-endings");

    pending->file = response == GTK_RESPONSE_ACCEPT ? gtk_file_chooser_get_file(chooser) : 0;
    g_object_unref(native);

    if (!pending->file)
    {
        pending_free(pending);
        return;
    }

    pending->encoding = neatpad_text_view_get_format(editor->view);
    pending->bom      = neatpad_text_view_get_bom(editor->view);

    for (size_t i = 0; encoding && i < G_N_ELEMENTS(g_encodings); i++)
    {
        if (g_str_equal(encoding, g_encodings[i].id))
        {
            pending->encoding = g_encodings[i].encoding;
            pending->bom      = g_encodings[i].bom;
        }
    }

    for (size_t i = 0; ending && i < G_N_ELEMENTS(g_line_breaks); i++)
    {
        if (g_str_equal(ending, g_line_breaks[i].id))
            pending->line_break = g_line_breaks[i].line_break;
    }

    save_converting(editor, pending);
}

//
//	GtkFileDialog can't add choices, so Save As is a GtkFileChooserNative, as
//	GNOME Text Editor's is: through the portal, GNOME's file dialog shows them.
//	encoding is the g_encodings id to choose to start with, or 0 for the
//	document's own.
//
static void save_as_with(Editor *editor, EditorThen then, const char *encoding)
{
    GtkFileChooserNative *native;
    GtkFileChooser       *chooser;
    const char           *ids[G_N_ELEMENTS(g_encodings) + 1];
    const char           *labels[G_N_ELEMENTS(g_encodings) + 1];
    guint                 format = neatpad_text_view_get_format(editor->view);
    gboolean              bom    = neatpad_text_view_get_bom(editor->view);

    native  = gtk_file_chooser_native_new("Save As", editor->window, GTK_FILE_CHOOSER_ACTION_SAVE, "_Save", "_Cancel");
    chooser = GTK_FILE_CHOOSER(native);

    if (editor->file)
        gtk_file_chooser_set_file(chooser, editor->file, 0);
    else
        gtk_file_chooser_set_current_name(chooser, "Untitled.txt");

    // the encoding the document has now, chosen to start with
    for (size_t i = 0; i < G_N_ELEMENTS(g_encodings); i++)
    {
        ids[i]    = g_encodings[i].id;
        labels[i] = g_encodings[i].label;
    }

    ids[G_N_ELEMENTS(g_encodings)]    = 0;
    labels[G_N_ELEMENTS(g_encodings)] = 0;

    gtk_file_chooser_add_choice(chooser, "encoding", "Encoding", ids, labels);
    gtk_file_chooser_set_choice(chooser, "encoding", "utf-8");

    for (size_t i = 0; i < G_N_ELEMENTS(g_encodings); i++)
    {
        if (g_encodings[i].encoding == format && (format != NCP_UTF8 || g_encodings[i].bom == bom))
            gtk_file_chooser_set_choice(chooser, "encoding", g_encodings[i].id);
    }

    for (size_t i = 0; i < G_N_ELEMENTS(g_line_breaks); i++)
    {
        ids[i]    = g_line_breaks[i].id;
        labels[i] = g_line_breaks[i].label;
    }

    ids[G_N_ELEMENTS(g_line_breaks)]    = 0;
    labels[G_N_ELEMENTS(g_line_breaks)] = 0;

    gtk_file_chooser_add_choice(chooser, "line-endings", "Line Endings", ids, labels);
    gtk_file_chooser_set_choice(chooser, "line-endings", "keep");

    if (encoding)
        gtk_file_chooser_set_choice(chooser, "encoding", encoding);

    gtk_native_dialog_set_modal(GTK_NATIVE_DIALOG(native), TRUE);
    g_signal_connect(native, "response", G_CALLBACK(on_save_as_response), pending_new(editor, then));
    gtk_native_dialog_show(GTK_NATIVE_DIALOG(native));
}

static void save_as(Editor *editor, EditorThen then)
{
    save_as_with(editor, then, 0);
}

G_GNUC_END_IGNORE_DEPRECATIONS

//
//	Save with Encoding (the encoding pane's menu, and the main menu's): Save
//	As, with the encoding chosen
//
void action_encoding(GSimpleAction *action, GVariant *value, gpointer data)
{
    (void)action;
    save_as_with(data, 0, g_variant_get_string(value, 0));
}

// The encoding the document has, checked in the menu
void update_encoding_state(Editor *editor)
{
    GAction    *action = g_action_map_lookup_action(G_ACTION_MAP(editor->window), "encoding");
    guint       format = neatpad_text_view_get_format(editor->view);
    gboolean    bom    = neatpad_text_view_get_bom(editor->view);
    const char *id     = "";

    for (size_t i = 0; i < G_N_ELEMENTS(g_encodings); i++)
    {
        if (g_encodings[i].encoding == format && (format != NCP_UTF8 || g_encodings[i].bom == bom))
            id = g_encodings[i].id;
    }

    if (action)
        g_simple_action_set_state(G_SIMPLE_ACTION(action), g_variant_new_string(id));
}

// Save, as the file is now
static void save(Editor *editor, EditorThen then)
{
    if (editor->file)
        save_to(editor, editor->file, neatpad_text_view_get_format(editor->view),
                neatpad_text_view_get_bom(editor->view), 0, then);
    else
        save_as(editor, then);
}

//
//	Unsaved changes: ask whether to save them first, then carry on, unless
//	cancelled
//
static void on_unsaved_response(AdwAlertDialog *dialog, const char *response, gpointer data)
{
    Pending *pending = data;
    Editor  *editor  = editor_of(pending->window);

    (void)dialog;

    if (g_str_equal(response, "save"))
        save(editor, pending->then);
    else if (g_str_equal(response, "discard"))
        pending->then(editor);

    pending_free(pending);
}

void unless_unsaved(Editor *editor, EditorThen then)
{
    AdwDialog *dialog;
    char      *name;

    if (!neatpad_text_view_get_modified(editor->view))
    {
        then(editor);
        return;
    }

    name   = editor->file ? g_file_get_basename(editor->file) : g_strdup("Untitled");
    dialog = adw_alert_dialog_new("Save Changes?", 0);

    adw_alert_dialog_format_body(ADW_ALERT_DIALOG(dialog), "\xe2\x80\x9c%s\xe2\x80\x9d has unsaved changes.", name);
    adw_alert_dialog_add_responses(ADW_ALERT_DIALOG(dialog), "cancel", "_Cancel", "discard", "_Discard", "save",
                                   "_Save", NULL);
    adw_alert_dialog_set_response_appearance(ADW_ALERT_DIALOG(dialog), "discard", ADW_RESPONSE_DESTRUCTIVE);
    adw_alert_dialog_set_response_appearance(ADW_ALERT_DIALOG(dialog), "save", ADW_RESPONSE_SUGGESTED);
    adw_alert_dialog_set_default_response(ADW_ALERT_DIALOG(dialog), "save");
    adw_alert_dialog_set_close_response(ADW_ALERT_DIALOG(dialog), "cancel");

    g_signal_connect(dialog, "response", G_CALLBACK(on_unsaved_response), pending_new(editor, then));
    adw_dialog_present(dialog, GTK_WIDGET(editor->window));
    g_free(name);
}

//
//	Closing. With Restore Session, unsaved changes are kept, to come back as
//	the file opens again. Without it, or if they can't be kept, the changes
//	are saved or discarded.
//
static void close_now(Editor *editor)
{
    editor->closing = TRUE;
    gtk_window_close(editor->window);
}

static gboolean closed(Editor *editor)
{
    recovery_free(editor->recovery);
    editor->recovery = 0;
    return FALSE;
}

gboolean on_close_request(GtkWindow *window, gpointer data)
{
    Editor *editor = data;

    (void)window;

    if (editor->closing || !neatpad_text_view_get_modified(editor->view))
        return closed(editor);

    if (settings.restore_session && recovery_keep_session(editor->recovery))
        return closed(editor);

    unless_unsaved(editor, close_now);
    return TRUE;
}

//
//	Opening: a file chosen, or a recent one
//
static void on_open_chosen(GObject *source, GAsyncResult *result, gpointer data)
{
    Pending *pending = data;
    GFile   *file    = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), result, 0);

    if (file)
    {
        open_file(editor_of(pending->window), file);
        g_object_unref(file);
    }

    pending_free(pending);
}

static void choose_file_to_open(Editor *editor)
{
    GtkFileDialog *dialog = gtk_file_dialog_new();

    gtk_file_dialog_open(dialog, editor->window, 0, on_open_chosen, pending_new(editor, 0));
    g_object_unref(dialog);
}

void open_recent_now(Editor *editor)
{
    GFile *file = g_file_new_for_uri(editor->recent_uri);

    open_file(editor, file);
    g_object_unref(file);
}

void restore_recent_now(Editor *editor)
{
    if (!restore_or_open(editor, editor->recent_store))
        toast(editor, "Could not restore the unsaved changes");
}

//
//	Reloading or following the file drops unsaved changes: ask first
//
void reload_now(Editor *editor)
{
    GFile *file = g_object_ref(editor->file);

    load(editor, file);
    g_object_unref(file);
}

// The document's unsaved changes dropped: the file as saved, or, without a
// file, an empty document. Its recovery store goes too.
void discard_now(Editor *editor)
{
    if (editor->file && !g_file_query_exists(editor->file, 0))
    {
        toast(editor, "The saved file is unavailable. Your changes are still open.");
    }
    else if (editor->file)
    {
        reload_now(editor);
    }
    else
    {
        new_now(editor);
    }
}

// An empty, untitled document in the window's place
void new_now(Editor *editor)
{
    neatpad_text_view_new_file(editor->view);
    recovery_reset(editor->recovery);
    set_following(editor, FALSE);
    g_clear_object(&editor->file);
    watch_file(editor);
    editor->language_picked = FALSE;
    choose_syntax(editor);
    hide_notice(editor);
    update_title(editor);
    update_status(editor);
}

void follow_now(Editor *editor)
{
    char *path = g_file_get_path(editor->file);

    if (path && neatpad_text_view_tail_file(editor->view, path))
    {
        recovery_reset(editor->recovery);
        set_following(editor, TRUE);
        watch_file(editor);
        choose_syntax(editor);
        show_notice(editor, NOTICE_FOLLOWING);
    }
    else
    {
        set_following(editor, FALSE);
        toast(editor, "Could not open the file");
    }

    g_free(path);
    update_title(editor);
    update_status(editor);
}

static void on_discard_response(AdwAlertDialog *dialog, const char *response, gpointer data)
{
    Pending *pending = data;

    (void)dialog;

    if (g_str_equal(response, "discard"))
        pending->then(editor_of(pending->window));

    pending_free(pending);
}

void unless_discarding(Editor *editor, const char *heading, const char *verb, EditorThen then)
{
    AdwDialog *dialog;

    if (!neatpad_text_view_get_modified(editor->view))
    {
        then(editor);
        return;
    }

    dialog = adw_alert_dialog_new(heading, "Unsaved changes will be lost.");
    adw_alert_dialog_add_responses(ADW_ALERT_DIALOG(dialog), "cancel", "_Cancel", "discard", verb, NULL);
    adw_alert_dialog_set_response_appearance(ADW_ALERT_DIALOG(dialog), "discard", ADW_RESPONSE_DESTRUCTIVE);
    adw_alert_dialog_set_close_response(ADW_ALERT_DIALOG(dialog), "cancel");
    g_signal_connect(dialog, "response", G_CALLBACK(on_discard_response), pending_new(editor, then));
    adw_dialog_present(dialog, GTK_WIDGET(editor->window));
}

// New (Ctrl+N): an empty document in the window, once its own is saved or
// discarded, as Win32 Neatpad's File > New
void action_new(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    (void)action;
    (void)parameter;
    unless_unsaved(data, new_now);
}

void action_open(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    (void)action;
    (void)parameter;
    unless_unsaved(data, choose_file_to_open);
}

void action_save(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    (void)action;
    (void)parameter;
    save(data, 0);
}

void action_save_as(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    (void)action;
    (void)parameter;
    save_as(data, 0);
}

// Discard Changes: back to the file as saved, after asking
void action_discard(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    (void)action;
    (void)parameter;
    unless_discarding(data, "Discard Changes?", "_Discard", discard_now);
}

// win.follow, a check item: follow the file's end, or stop
void action_follow(GSimpleAction *action, GVariant *state, gpointer data)
{
    Editor *editor = data;

    (void)action;

    if (!editor->file)
        return;

    if (g_variant_get_boolean(state))
        unless_discarding(editor, "Follow File?", "_Follow", follow_now);
    else
        reload_now(editor);
}

// Save with Encoding: Save As's encodings, the document's checked. The
// encoding pane's menu, and the main menu's.
GMenuModel *encoding_menu(void)
{
    GMenu *menu      = g_menu_new();
    GMenu *encodings = g_menu_new();

    for (size_t i = 0; i < G_N_ELEMENTS(g_encodings); i++)
    {
        GMenuItem *item = g_menu_item_new(g_encodings[i].label, 0);

        g_menu_item_set_action_and_target(item, "win.encoding", "s", g_encodings[i].id);
        g_menu_append_item(encodings, item);
        g_object_unref(item);
    }

    g_menu_append_section(menu, "Save with Encoding", G_MENU_MODEL(encodings));
    g_object_unref(encodings);
    return G_MENU_MODEL(menu);
}

//
//	Go to File (Ctrl+P): the folder's files, found by part of their names, as
//	FileFinder matches them. The folder is read afresh, in a thread, each time
//	it's shown; Enter, or a click, opens the file here.
//
#define GO_TO_FILE_SHOWN 50     // the most matches listed
#define GO_TO_FILE_FILES 200000 // the most files read

typedef struct
{
    Editor       *editor;
    AdwDialog    *dialog;
    GtkEditable  *entry;
    GtkListBox   *list;
    char         *folder;
    FileList     *files;  // once they're read
    GCancellable *cancel; // reading them
    volatile int *stop;   // likewise, for FileFinder: the reading's own
} GoToFile;

// What the thread reads, which it owns
typedef struct
{
    char        *folder;
    gboolean     hidden;
    volatile int stop;
} Reading;

static void reading_free(gpointer data)
{
    Reading *reading = data;

    g_free(reading->folder);
    g_free(reading);
}

static void read_files(GTask *task, gpointer source, gpointer data, GCancellable *cancel)
{
    Reading *reading = data;

    (void)source;
    (void)cancel;

    g_task_return_pointer(task, filelist_read(reading->folder, reading->hidden, &reading->stop, GO_TO_FILE_FILES),
                          (GDestroyNotify)filelist_free);
}

// A path's file name, its matched letters in bold
static char *name_markup(const char *path, const char *typed)
{
    size_t         length  = strlen(path);
    unsigned char *matched = g_malloc0(length + 1);
    const char    *slash   = strrchr(path, '/');
    const char    *name    = slash ? slash + 1 : path;
    GString       *markup  = g_string_new(0);

    filelist_score(typed, path, matched);

    for (const char *c = name; *c; c = g_utf8_next_char(c))
    {
        const char *next = g_utf8_next_char(c);
        char       *text = g_markup_escape_text(c, next - c);

        g_string_append(markup, matched[c - path] ? "<b>" : "");
        g_string_append(markup, text);
        g_string_append(markup, matched[c - path] ? "</b>" : "");
        g_free(text);
    }

    g_free(matched);
    return g_string_free(markup, FALSE);
}

static GtkWidget *file_row(const char *path, const char *typed)
{
    GtkWidget  *row    = gtk_list_box_row_new();
    GtkWidget  *box    = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    GtkWidget  *name   = gtk_label_new(0);
    const char *slash  = strrchr(path, '/');
    char       *where  = slash ? g_strndup(path, slash - path) : g_strdup("");
    GtkWidget  *folder = gtk_label_new(where);
    char       *markup = name_markup(path, typed);

    gtk_label_set_markup(GTK_LABEL(name), markup);
    gtk_label_set_xalign(GTK_LABEL(name), 0);
    gtk_label_set_ellipsize(GTK_LABEL(name), PANGO_ELLIPSIZE_END);
    gtk_label_set_xalign(GTK_LABEL(folder), 0);
    gtk_label_set_ellipsize(GTK_LABEL(folder), PANGO_ELLIPSIZE_MIDDLE);
    gtk_widget_add_css_class(folder, "dim-label");
    gtk_widget_add_css_class(folder, "caption");
    gtk_widget_set_visible(folder, *where != 0);
    gtk_box_append(GTK_BOX(box), name);
    gtk_box_append(GTK_BOX(box), folder);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
    g_object_set_data_full(G_OBJECT(row), "path", g_strdup(path), g_free);

    g_free(markup);
    g_free(where);
    return row;
}

// The best matches for what's typed, the best chosen
static void list_matches(GoToFile *go)
{
    const char *typed = gtk_editable_get_text(go->entry);
    size_t      best[GO_TO_FILE_SHOWN];
    size_t      count = go->files ? filelist_match(go->files, typed, best, GO_TO_FILE_SHOWN) : 0;

    gtk_list_box_remove_all(go->list);

    // the files .gitignore lists are last, dimmed
    for (size_t i = 0; i < count; i++)
    {
        GtkWidget *row = file_row(filelist_path(go->files, best[i]), typed);

        if (filelist_ignored(go->files, best[i]))
            gtk_widget_add_css_class(row, "ignored");

        gtk_list_box_append(go->list, row);
    }

    gtk_list_box_select_row(go->list, gtk_list_box_get_row_at_index(go->list, 0));
}

static void on_files_read(GObject *source, GAsyncResult *result, gpointer data)
{
    FileList *files = g_task_propagate_pointer(G_TASK(result), 0);
    GoToFile *go;

    (void)source;

    // closed since: nothing to show them in
    if (!files)
        return;

    go = data;
    g_clear_object(&go->cancel);
    go->stop  = 0;
    go->files = files;
    list_matches(go);
}

static void open_row(GoToFile *go, GtkListBoxRow *row)
{
    Editor *editor = go->editor;
    char   *path;
    GFile  *file;

    if (!row)
        return;

    path = g_build_filename(go->folder, g_object_get_data(G_OBJECT(row), "path"), NULL);
    file = g_file_new_for_path(path);
    adw_dialog_close(go->dialog);

    g_free(editor->recent_uri);
    editor->recent_uri = g_file_get_uri(file);
    unless_unsaved(editor, open_recent_now);

    g_object_unref(file);
    g_free(path);
}

static void on_go_row_activated(GtkListBox *list, GtkListBoxRow *row, gpointer data)
{
    (void)list;
    open_row(data, row);
}

static void on_go_activate(GtkSearchEntry *entry, gpointer data)
{
    GoToFile *go = data;

    (void)entry;
    open_row(go, gtk_list_box_get_selected_row(go->list));
}

// Escape: the entry has it before the dialog
static void on_go_stop(GtkSearchEntry *entry, gpointer data)
{
    GoToFile *go = data;

    (void)entry;
    adw_dialog_close(go->dialog);
}

static void on_go_changed(GtkSearchEntry *entry, gpointer data)
{
    (void)entry;
    list_matches(data);
}

// Up and Down choose a match while the typing goes on
static gboolean on_go_key(GtkEventControllerKey *keys, guint keyval, guint keycode, GdkModifierType state,
                          gpointer data)
{
    GoToFile      *go       = data;
    GtkListBoxRow *selected = gtk_list_box_get_selected_row(go->list);
    int            index    = selected ? gtk_list_box_row_get_index(selected) : -1;
    GtkListBoxRow *row;

    (void)keys;
    (void)keycode;
    (void)state;

    if (keyval == GDK_KEY_Down || keyval == GDK_KEY_KP_Down)
        index++;
    else if (keyval == GDK_KEY_Up || keyval == GDK_KEY_KP_Up)
        index--;
    else
        return FALSE;

    row = gtk_list_box_get_row_at_index(go->list, index);

    if (row)
    {
        gtk_list_box_select_row(go->list, row);
        gtk_viewport_scroll_to(GTK_VIEWPORT(gtk_widget_get_parent(GTK_WIDGET(go->list))), GTK_WIDGET(row), 0);
    }

    return TRUE;
}

static void on_go_closed(AdwDialog *dialog, gpointer data)
{
    GoToFile *go = data;

    (void)dialog;

    if (go->cancel)
    {
        *go->stop = 1;
        g_cancellable_cancel(go->cancel);
        g_object_unref(go->cancel);
    }

    if (go->files)
        filelist_free(go->files);

    g_free(go->folder);
    g_free(go);
}

void action_go_to_file(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    Editor             *editor  = data;
    GFile              *folder  = sidebar_get_folder(editor->sidebar);
    GoToFile           *go      = g_new0(GoToFile, 1);
    Reading            *reading = g_new0(Reading, 1);
    GtkWidget          *entry   = gtk_search_entry_new();
    GtkWidget          *list    = gtk_list_box_new();
    GtkWidget          *scroll  = gtk_scrolled_window_new();
    GtkWidget          *header  = adw_header_bar_new();
    GtkWidget          *toolbar = adw_toolbar_view_new();
    GtkEventController *keys    = gtk_event_controller_key_new();
    GTask              *task;

    (void)action;
    (void)parameter;

    if (!folder)
        return;

    go->editor = editor;
    go->folder = g_file_get_path(folder);
    go->entry  = GTK_EDITABLE(entry);
    go->list   = GTK_LIST_BOX(list);
    go->dialog = adw_dialog_new();

    // the entry in the header bar, the matches below it
    gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(entry), "Go to File");
    gtk_widget_set_hexpand(entry, TRUE);
    g_signal_connect(entry, "search-changed", G_CALLBACK(on_go_changed), go);
    g_signal_connect(entry, "activate", G_CALLBACK(on_go_activate), go);
    g_signal_connect(entry, "stop-search", G_CALLBACK(on_go_stop), go);
    g_signal_connect(keys, "key-pressed", G_CALLBACK(on_go_key), go);
    gtk_widget_add_controller(entry, keys);
    adw_header_bar_set_title_widget(ADW_HEADER_BAR(header), entry);
    adw_header_bar_set_show_end_title_buttons(ADW_HEADER_BAR(header), FALSE);

    gtk_widget_add_css_class(list, "navigation-sidebar");
    gtk_widget_add_css_class(list, "neatpad-goto");
    g_signal_connect(list, "row-activated", G_CALLBACK(on_go_row_activated), go);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), list);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);

    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(toolbar), header);
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(toolbar), scroll);
    adw_dialog_set_child(go->dialog, toolbar);
    adw_dialog_set_title(go->dialog, "Go to File");
    adw_dialog_set_content_width(go->dialog, 520);
    adw_dialog_set_content_height(go->dialog, 440);
    adw_dialog_set_focus(go->dialog, entry);
    g_signal_connect(go->dialog, "closed", G_CALLBACK(on_go_closed), go);

    // the folder's files, read in a thread
    reading->folder = g_strdup(go->folder);
    reading->hidden = settings.hidden_files;
    go->stop        = &reading->stop;
    go->cancel      = g_cancellable_new();
    task            = g_task_new(0, go->cancel, on_files_read, go);
    g_task_set_task_data(task, reading, reading_free);
    g_task_run_in_thread(task, read_files);
    g_object_unref(task);

    adw_dialog_present(go->dialog, GTK_WIDGET(editor->window));
}
