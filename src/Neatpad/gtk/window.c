// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		window.c
//
//	PURPOSE:	A window: the header bar and its menu, the text, the banner, the
//				folder panel beside the text (sidebar.c) and the window's actions
//
#include "editor.h"

Editor *editor_of(gpointer window)
{
    return g_object_get_data(G_OBJECT(window), "editor");
}

static void editor_free(gpointer data)
{
    Editor *editor = data;

    if (editor->recovery)
        recovery_free(editor->recovery);

    if (editor->find_files)
        find_files_free(editor->find_files);

    if (editor->sidebar)
        sidebar_free(editor->sidebar);

    // the document's information closes with the window
    if (editor->info)
    {
        g_signal_handlers_disconnect_by_data(editor->info, editor);
        gtk_window_destroy(GTK_WINDOW(editor->info));
    }

    if (editor->monitor)
    {
        g_signal_handlers_disconnect_by_data(editor->monitor, editor);
        g_file_monitor_cancel(editor->monitor);
        g_clear_object(&editor->monitor);
    }

    g_clear_handle_id(&editor->index_idle, g_source_remove);
    g_clear_handle_id(&editor->width_idle, g_source_remove);
    g_clear_object(&editor->file);
    g_free(editor->recent_uri);
    g_free(editor->recent_store);
    g_free(editor->language);
    g_free(editor);
}

void toast(Editor *editor, const char *message)
{
    adw_toast_overlay_add_toast(editor->toasts, adw_toast_new(message));
}

void show_notice(Editor *editor, int notice)
{
    const char *title  = "";
    const char *button = 0;

    switch (notice)
    {
    case NOTICE_RECOVERED:
        title  = "Unsaved changes have been recovered";
        button = "_Revert to Saved";
        break;

    case NOTICE_RECOVERED_UNTITLED:
        title  = "An unsaved document has been recovered";
        button = "_Discard Document";
        break;

    case NOTICE_RESTORED:
        title  = "Previous session restored";
        button = "_Revert to Saved";
        break;

    case NOTICE_RESTORED_UNTITLED:
        title  = "Previous session restored";
        button = "_Discard Document";
        break;

    case NOTICE_RECOVERY_FAILED:
        title = "Unable to save recovery data. Please save your work.";
        break;

    case NOTICE_CHANGED:
        title  = "This file has been changed by another program";
        button = "_Reload";
        break;

    case NOTICE_GREW:
        title  = "Another program is adding to this file";
        button = "_Follow";
        break;

    case NOTICE_DELETED:
        title = "This file has been deleted or moved by another program";
        break;

    case NOTICE_FOLLOWING:
        title  = "Following the end of this file as it grows";
        button = "_Stop";
        break;
    }

    editor->notice = notice;
    adw_banner_set_title(editor->banner, title);
    adw_banner_set_button_label(editor->banner, button);
    adw_banner_set_revealed(editor->banner, notice != NOTICE_NONE);
}

// The document was saved, reverted or replaced: what the banner said is past
void hide_notice(Editor *editor)
{
    if (editor->notice != NOTICE_NONE)
        show_notice(editor, NOTICE_NONE);
}

void apply_settings(Editor *editor)
{
    // the selection margin is always there: it's the space left of the text,
    // and the change indicators are drawn in it
    guint styles = TXS_SELMARGIN | (settings.line_numbers ? TXS_LINENUMBERS : 0) |
                   (settings.change_markers ? TXS_CHANGEMARKERS : 0) |
                   (settings.current_line ? TXS_HIGHLIGHTCURLINE : 0) |
                   (settings.highlight_changes ? TXS_HIGHLIGHTCHANGES : 0) | (settings.long_lines ? TXS_LONGLINES : 0) |
                   (settings.show_line_endings ? TXS_SHOWLINEENDINGS : 0) |
                   (settings.insert_spaces ? TXS_INSERTSPACES : 0) | (settings.auto_indent ? TXS_AUTOINDENT : 0);

    const char *system = settings.system_font ? desktop_font : 0;

    PangoFontDescription *font = pango_font_description_from_string(system && *system ? system : settings.font);
    char                 *zoomed;

    // zoomed, as the window's zoom says
    if (pango_font_description_get_size(font) > 0 && editor->zoom != 100)
        pango_font_description_set_size(font, pango_font_description_get_size(font) * editor->zoom / 100);

    zoomed = pango_font_description_to_string(font);
    neatpad_text_view_set_font(editor->view, zoomed);
    gtk_widget_set_visible(editor->status_bar, settings.status_bar);

    g_free(zoomed);
    pango_font_description_free(font);
    neatpad_text_view_set_tab_width(editor->view, (guint)settings.tab_width);
    neatpad_text_view_set_long_line(editor->view, (guint)settings.long_line_column);
    neatpad_text_view_set_filter_context(editor->view, (guint)settings.filter_context);
    neatpad_text_view_set_line_spacing(editor->view, (guint)settings.line_spacing / 2,
                                       (guint)(settings.line_spacing + 1) / 2);
    neatpad_text_view_set_style(editor->view,
                                TXS_LINENUMBERS | TXS_SELMARGIN | TXS_HIGHLIGHTCURLINE | TXS_HIGHLIGHTCHANGES |
                                    TXS_CHANGEMARKERS | TXS_LONGLINES | TXS_SHOWLINEENDINGS | TXS_INSERTSPACES |
                                    TXS_AUTOINDENT,
                                styles);
}

// The settings, and the palette, in every window: after one has changed
void apply_settings_everywhere(void)
{
    GList *windows = gtk_application_get_windows(GTK_APPLICATION(g_application_get_default()));

    for (GList *w = windows; w; w = w->next)
    {
        if (editor_of(w->data))
        {
            apply_settings(editor_of(w->data));
            apply_scheme(editor_of(w->data));
        }
    }
}

//
//	The title: the file's name, marked when it has unsaved changes, and its
//	folder below
//
// Where a file is, as Text Editor shows it: home as ~
char *display_path(GFile *file)
{
    char       *path = g_file_get_path(file);
    const char *home = g_get_home_dir();
    size_t      size = strlen(home);
    char       *shown;

    if (!path)
        shown = g_file_get_parse_name(file);
    else if (g_str_has_prefix(path, home) && (path[size] == '/' || path[size] == 0) && size > 1)
        shown = g_strconcat("~", path + size, NULL);
    else
        shown = g_strdup(path);

    g_free(path);
    return shown;
}

// A file's folder, as display_path shows it
char *display_folder(GFile *file)
{
    GFile *parent = g_file_get_parent(file);
    char  *folder = parent ? display_path(parent) : g_strdup("");

    g_clear_object(&parent);
    return folder;
}

// One of the window's own actions, to enable or disable
static GSimpleAction *window_action(Editor *editor, const char *name)
{
    return G_SIMPLE_ACTION(g_action_map_lookup_action(G_ACTION_MAP(editor->window), name));
}

void update_title(Editor *editor)
{
    gboolean modified = neatpad_text_view_get_modified(editor->view);
    char    *name     = editor->file ? g_file_get_basename(editor->file) : g_strdup("Untitled");
    char    *title    = g_strdup_printf("%s%s", modified ? "\xe2\x80\xa2 " : "", name);
    char    *folder   = editor->file ? display_folder(editor->file) : g_strdup("");

    g_simple_action_set_enabled(window_action(editor, "discard"), modified);
    adw_window_title_set_title(editor->title, title);
    adw_window_title_set_subtitle(editor->title, folder);
    gtk_window_set_title(editor->window, title);

    if (editor->sidebar)
        sidebar_show_file(editor->sidebar, editor->file);

    g_free(folder);
    g_free(title);
    g_free(name);
}

static void on_changed(NeatpadTextView *view, gpointer data)
{
    Editor *editor = data;

    (void)view;
    update_title(editor);
    update_status(editor);
    recovery_changed(editor->recovery);
}

// What recovery asks of the window
static char *recovery_filename(gpointer data)
{
    Editor *editor = data;

    return editor->file ? g_file_get_path(editor->file) : 0;
}

static void recovery_failed(gpointer data)
{
    show_notice(data, NOTICE_RECOVERY_FAILED);
}

static void on_cursor_changed(NeatpadTextView *view, gpointer data)
{
    (void)view;
    update_status(data);
    palette_editor_follow_caret(data);
}

//
//	The banner's button. For recovered changes: back to the file as saved, or,
//	without a file, an empty document, either dropping the changes. For
//	another program's change, reload, or follow a file it's adding to; for a
//	followed file, stop following.
//
static void on_banner_clicked(AdwBanner *banner, gpointer data)
{
    Editor *editor = data;

    (void)banner;

    if (editor->notice == NOTICE_CHANGED)
        unless_discarding(editor, "Reload File?", "_Reload", reload_now);
    else if (editor->notice == NOTICE_GREW)
        unless_discarding(editor, "Follow File?", "_Follow", follow_now);
    else if (editor->notice == NOTICE_FOLLOWING)
        reload_now(editor);
    else
        discard_now(editor);
}

// The status bar has a line above it when the find or go-to bar is open
// above it; otherwise the text's line below it is enough
static void on_bar_visible(GObject *bar, GParamSpec *spec, gpointer data)
{
    Editor  *editor = data;
    gboolean below  = gtk_widget_get_visible(GTK_WIDGET(editor->search_bar)) ||
                     gtk_widget_get_visible(GTK_WIDGET(editor->goto_bar)) ||
                     gtk_widget_get_visible(GTK_WIDGET(editor->files_bar));

    (void)bar;
    (void)spec;

    if (below)
        gtk_widget_add_css_class(editor->status_bar, "below-bar");
    else
        gtk_widget_remove_css_class(editor->status_bar, "below-bar");
}

//
//	The window's actions, as its menu and keys name them: "win.save"
//
static void action_new_window(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    Editor *editor = data;

    (void)action;
    (void)parameter;
    gtk_window_present(editor_window_new(gtk_window_get_application(editor->window), 0));
}

static void action_close(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    Editor *editor = data;

    (void)action;
    (void)parameter;
    gtk_window_close(editor->window);
}

//
//	A folder's files, in a panel beside the text: none until Open Folder,
//	then shown and hidden with F9. Settings remember the last folder, to come
//	back as Neatpad starts (with Remember Last Folder), and the recent folders.
//
void set_folder(Editor *editor, GFile *folder, gboolean shown)
{
    char *path = folder ? g_file_get_path(folder) : 0;

    if (path)
        add_recent_folder(path);

    g_free(path);
    sidebar_set_folder(editor->sidebar, folder);
    gtk_widget_set_visible(editor->folder_button, folder != 0);
    g_simple_action_set_enabled(window_action(editor, "show-folder"), folder != 0);
    g_simple_action_set_enabled(window_action(editor, "go-to-file"), folder != 0);
    g_simple_action_set_enabled(window_action(editor, "find-in-files"), folder != 0);
    gtk_search_bar_set_search_mode(editor->files_bar, FALSE);
    gtk_widget_set_visible(sidebar_widget(editor->sidebar), folder && shown);
}

// Only a window that keeps its folder remembers it for the next start
static void remember_folder(Editor *editor, GFile *folder)
{
    char *path;

    if (!editor->keeps_folder)
        return;

    path = folder ? g_file_get_path(folder) : 0;

    g_free(settings.folder);
    settings.folder = g_strdup(path ? path : "");
    save_settings();
    g_free(path);
}

// The panel shown or hidden, by F9 or its button, as the next start shows it
static void on_folder_shown(GObject *panel, GParamSpec *spec, gpointer data)
{
    Editor  *editor = data;
    gboolean shown  = gtk_widget_get_visible(GTK_WIDGET(panel));

    (void)spec;

    g_simple_action_set_state(window_action(editor, "show-folder"), g_variant_new_boolean(shown));

    if (editor->keeps_folder && sidebar_get_folder(editor->sidebar) && settings.show_folder != shown)
    {
        settings.show_folder = shown;
        save_settings();
    }
}

// Ctrl+Alt+R: the window's file, selected in its folder in Files
static void on_shown_in_files(GObject *source, GAsyncResult *result, gpointer data)
{
    GError *error = 0;

    (void)data;

    if (!gtk_file_launcher_open_containing_folder_finish(GTK_FILE_LAUNCHER(source), result, &error) && error)
    {
        if (!g_error_matches(error, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED))
            g_warning("can't show the file in its folder: %s", error->message);

        g_error_free(error);
    }
}

static void action_show_in_files(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    Editor          *editor = data;
    GtkFileLauncher *launcher;

    (void)action;
    (void)parameter;

    if (!editor->file)
        return;

    launcher = gtk_file_launcher_new(editor->file);
    gtk_file_launcher_open_containing_folder(launcher, editor->window, 0, on_shown_in_files, 0);
    g_object_unref(launcher);
}

static void action_show_folder(GSimpleAction *action, GVariant *state, gpointer data)
{
    Editor *editor = data;

    g_simple_action_set_state(action, state);
    gtk_widget_set_visible(sidebar_widget(editor->sidebar), g_variant_get_boolean(state));
}

static gboolean save_folder_width(gpointer data)
{
    Editor *editor = data;

    editor->width_idle = 0;
    save_settings();
    return G_SOURCE_REMOVE;
}

// The panel's width, as its splitter is dragged: saved once the dragging stops
static void on_folder_width(GObject *paned, GParamSpec *spec, gpointer data)
{
    Editor *editor = data;
    int     width  = gtk_paned_get_position(GTK_PANED(paned));

    (void)spec;

    if (!gtk_widget_get_visible(sidebar_widget(editor->sidebar)) || width <= 0 || width == settings.folder_width)
        return;

    settings.folder_width = width;
    g_clear_handle_id(&editor->width_idle, g_source_remove);
    editor->width_idle = g_timeout_add(500, save_folder_width, editor);
}

// A folder opened in the panel: Open Folder, or a recent folder
void open_folder(Editor *editor, GFile *folder)
{
    set_folder(editor, folder, TRUE);
    remember_folder(editor, folder);
}

static void on_folder_chosen(GObject *source, GAsyncResult *result, gpointer data)
{
    Pending *pending = data;
    GFile   *folder  = gtk_file_dialog_select_folder_finish(GTK_FILE_DIALOG(source), result, 0);

    if (folder)
    {
        open_folder(editor_of(pending->window), folder);
        g_object_unref(folder);
    }

    pending_free(pending);
}

static void action_open_folder(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    Editor        *editor = data;
    GtkFileDialog *dialog = gtk_file_dialog_new();
    GFile         *folder = sidebar_get_folder(editor->sidebar);
    GFile         *parent = !folder && editor->file ? g_file_get_parent(editor->file) : 0;

    (void)action;
    (void)parameter;

    // where the folder shown is, or this window's file
    if (folder || parent)
        gtk_file_dialog_set_initial_folder(dialog, folder ? folder : parent);

    gtk_file_dialog_select_folder(dialog, editor->window, 0, on_folder_chosen, pending_new(editor, 0));
    g_clear_object(&parent);
    g_object_unref(dialog);
}

// A file clicked in the panel: here, once this document's changes are dealt
// with, or (Ctrl) in a window of its own, which shows the same folder
static void on_sidebar_open(GFile *file, gboolean new_window, gpointer data)
{
    Editor *editor = data;

    // a folder (Ctrl+click, or its menu): a new window, empty, with the panel
    // showing it
    if (new_window && g_file_query_file_type(file, G_FILE_QUERY_INFO_NONE, 0) == G_FILE_TYPE_DIRECTORY)
    {
        GtkWindow *window = editor_window_new(gtk_window_get_application(editor->window), 0);

        set_folder(editor_of(window), file, TRUE);
        gtk_window_present(window);
        return;
    }

    if (new_window)
    {
        GtkApplication *app    = gtk_window_get_application(editor->window);
        GtkWindow      *window = window_of(app, file);

        if (!window)
        {
            window = editor_window_new(app, file);
            set_folder(editor_of(window), sidebar_get_folder(editor->sidebar), TRUE);
        }

        gtk_window_present(window);
        return;
    }

    if (!editor->file || !g_file_equal(file, editor->file))
    {
        g_free(editor->recent_uri);
        editor->recent_uri = g_file_get_uri(file);
        unless_unsaved(editor, open_recent_now);
    }
}

static void on_sidebar_close(gpointer data)
{
    set_folder(data, 0, FALSE);
    remember_folder(data, 0);
}

static const GActionEntry window_actions[] = {
    {"new", action_new, 0, 0, 0, {0}},
    {"new-window", action_new_window, 0, 0, 0, {0}},
    {"open", action_open, 0, 0, 0, {0}},
    {"open-recent", action_open_recent, "s", 0, 0, {0}},
    {"open-previous", action_open_previous, 0, 0, 0, {0}},
    {"convert-line-endings", action_convert_line_endings, "s", 0, 0, {0}},
    {"save", action_save, 0, 0, 0, {0}},
    {"save-as", action_save_as, 0, 0, 0, {0}},
    {"discard", action_discard, 0, 0, 0, {0}},
    {"find", action_find, 0, 0, 0, {0}},
    {"replace", action_replace, 0, 0, 0, {0}},
    {"find-next", action_find_next, 0, 0, 0, {0}},
    {"find-previous", action_find_previous, 0, 0, 0, {0}},
    {"go-to-line", action_go_to_line, 0, 0, 0, {0}},
    {"close", action_close, 0, 0, 0, {0}},
    {"follow", 0, 0, "false", action_follow, {0}},
    {"zoom-in", action_zoom_in, 0, 0, 0, {0}},
    {"zoom-out", action_zoom_out, 0, 0, 0, {0}},
    {"zoom-reset", action_zoom_reset, 0, 0, 0, {0}},
    {"open-folder", action_open_folder, 0, 0, 0, {0}},
    {"show-folder", 0, 0, "false", action_show_folder, {0}},
    {"go-to-file", action_go_to_file, 0, 0, 0, {0}},
    {"find-in-files", action_find_in_files, 0, 0, 0, {0}},
    {"show-in-files", action_show_in_files, 0, 0, 0, {0}},
    {"encoding", 0, "s", "''", action_encoding, {0}},
    {"info", action_info, 0, 0, 0, {0}},
    {"edit-palette", action_edit_palette, 0, 0, 0, {0}},
    {"match-case", 0, 0, "false", action_match_option, {0}},
    {"whole-word", 0, 0, "false", action_match_option, {0}},
};

//
//	The window: a header bar, the view, the find and go-to-line bars, and the
//	status bar
//
static GMenuModel *primary_menu(void)
{
    GMenu     *menu    = g_menu_new();
    GMenu     *style   = g_menu_new();
    GMenu     *zooming = g_menu_new();
    GMenu     *window  = g_menu_new();
    GMenu     *file    = g_menu_new();
    GMenu     *search  = g_menu_new();
    GMenu     *general = g_menu_new();
    GMenuItem *styles  = g_menu_item_new(0, 0);
    GMenuItem *zoom    = g_menu_item_new(0, 0);

    // the style switcher and the zoom, widgets of their own (style_switcher,
    // zoom_row)
    g_menu_item_set_attribute(styles, "custom", "s", "style");
    g_menu_append_item(style, styles);
    g_object_unref(styles);
    g_menu_item_set_attribute(zoom, "custom", "s", "zoom");
    g_menu_append_item(zooming, zoom);
    g_object_unref(zoom);

    g_menu_append(window, "_New Window", "win.new-window");
    g_menu_append(file, "_Save", "win.save");
    g_menu_append(file, "Save _As\xe2\x80\xa6", "win.save-as");
    g_menu_append(file, "_Discard Changes\xe2\x80\xa6", "win.discard");
    g_menu_append(file, "_Follow File", "win.follow");
    g_menu_append(search, "_Find\xe2\x80\xa6", "win.find");
    g_menu_append(search, "_Replace\xe2\x80\xa6", "win.replace");
    g_menu_append(search, "_Go to Line\xe2\x80\xa6", "win.go-to-line");
    g_menu_append(search, "Find in F_iles\xe2\x80\xa6", "win.find-in-files");

    g_menu_append(general, "_Preferences", "app.preferences");
#if ADW_CHECK_VERSION(1, 8, 0)
    // AdwApplication's, from shortcuts-dialog.ui
    g_menu_append(general, "_Keyboard Shortcuts", "app.shortcuts");
#endif
    g_menu_append(general, "_About Neatpad", "app.about");

    g_menu_append_section(menu, 0, G_MENU_MODEL(style));
    g_menu_append_section(menu, 0, G_MENU_MODEL(zooming));
    g_menu_append_section(menu, 0, G_MENU_MODEL(window));
    g_menu_append_section(menu, 0, G_MENU_MODEL(file));
    g_menu_append_section(menu, 0, G_MENU_MODEL(search));
    g_menu_append_section(menu, 0, G_MENU_MODEL(general));

    g_object_unref(style);
    g_object_unref(zooming);
    g_object_unref(window);
    g_object_unref(file);
    g_object_unref(search);
    g_object_unref(general);
    return G_MENU_MODEL(menu);
}

static GtkWidget *header_bar(Editor *editor)
{
    GtkWidget  *header = adw_header_bar_new();
    GtkWidget  *open   = adw_split_button_new();
    GtkWidget  *menu   = gtk_menu_button_new();
    GMenuModel *model  = primary_menu();

    // Open, with the recent files below its arrow: each its name and folder,
    // and a button to remove it, as Text Editor's
    editor->recent_list    = GTK_LIST_BOX(gtk_list_box_new());
    editor->recent_popover = gtk_popover_new();
    gtk_list_box_set_selection_mode(editor->recent_list, GTK_SELECTION_NONE);
    gtk_widget_add_css_class(GTK_WIDGET(editor->recent_list), "navigation-sidebar");
    gtk_widget_add_css_class(GTK_WIDGET(editor->recent_list), "recent-files");
    g_signal_connect(editor->recent_list, "row-activated", G_CALLBACK(on_recent_activated), editor);
    g_signal_connect(editor->recent_popover, "show", G_CALLBACK(on_recent_shown), editor);
    gtk_popover_set_child(GTK_POPOVER(editor->recent_popover), GTK_WIDGET(editor->recent_list));
    adw_split_button_set_label(ADW_SPLIT_BUTTON(open), "_Open");
    adw_split_button_set_use_underline(ADW_SPLIT_BUTTON(open), TRUE);
    adw_split_button_set_popover(ADW_SPLIT_BUTTON(open), GTK_POPOVER(editor->recent_popover));
    adw_split_button_set_dropdown_tooltip(ADW_SPLIT_BUTTON(open), "Recent Files");
    gtk_actionable_set_action_name(GTK_ACTIONABLE(open), "win.open");

    gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(menu), "open-menu-symbolic");
    gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(menu), model);
    gtk_popover_menu_add_child(GTK_POPOVER_MENU(gtk_menu_button_get_popover(GTK_MENU_BUTTON(menu))), style_switcher(),
                               "style");
    gtk_popover_menu_add_child(GTK_POPOVER_MENU(gtk_menu_button_get_popover(GTK_MENU_BUTTON(menu))),
                               zoom_row(editor), "zoom");
    gtk_menu_button_set_primary(GTK_MENU_BUTTON(menu), TRUE);
    gtk_widget_set_tooltip_text(menu, "Main Menu");
    g_object_unref(model);

    editor->title = ADW_WINDOW_TITLE(adw_window_title_new("", ""));
    adw_header_bar_set_title_widget(ADW_HEADER_BAR(header), GTK_WIDGET(editor->title));

    adw_header_bar_pack_start(ADW_HEADER_BAR(header), open);
    adw_header_bar_pack_end(ADW_HEADER_BAR(header), menu);
    adw_header_bar_pack_end(ADW_HEADER_BAR(header), info_button());
    return header;
}

// GtkPaned supplies the resize cursor itself. Give its private handle the same
// named cursor with Neatpad's texture fallback for backends that lack it.
static void set_split_cursor(GtkPaned *paned)
{
    GtkWidget *start  = gtk_paned_get_start_child(paned);
    GtkWidget *end    = gtk_paned_get_end_child(paned);
    GdkCursor *cursor = neatpad_cursor_new("col-resize");

    for (GtkWidget *child = gtk_widget_get_first_child(GTK_WIDGET(paned)); child;
         child = gtk_widget_get_next_sibling(child))
    {
        if (child != start && child != end)
            gtk_widget_set_cursor(child, cursor);
    }

    g_clear_object(&cursor);
}

//
//	Files dropped on the window, from Files or the desktop: the first opens
//	here, as Win32's does, once unsaved changes are saved or discarded. The
//	rest open as the command line's do, each in its own window.
//
static gboolean on_drop(GtkDropTarget *target, const GValue *value, double x, double y, gpointer data)
{
    Editor *editor = data;
    GSList *files  = g_value_get_boxed(value);

    (void)target;
    (void)x;
    (void)y;

    if (!files)
        return FALSE;

    for (GSList *f = files->next; f; f = f->next)
        present_file(gtk_window_get_application(editor->window), f->data);

    g_free(editor->recent_uri);
    editor->recent_uri = g_file_get_uri(files->data);
    unless_unsaved(editor, open_recent_now);
    return TRUE;
}

GtkWindow *editor_window_new(GtkApplication *app, GFile *file)
{
    SidebarClient       folder     = {on_sidebar_open, on_sidebar_close, 0};
    Editor             *editor     = g_new0(Editor, 1);
    GtkEventController *zoom_wheel = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_VERTICAL);
    GtkWidget     *window  = adw_application_window_new(app);
    RecoveryClient client;
    GtkWidget *toolbar = adw_toolbar_view_new();
    GtkWidget *scroll  = gtk_scrolled_window_new();
    GtkWidget *view    = neatpad_text_view_new();
    GtkDropTarget *drop;

    editor->window = GTK_WINDOW(window);
    gtk_widget_add_css_class(window, "neatpad-window");
    editor->view   = NEATPAD_TEXT_VIEW(view);
    editor->zoom   = 100;
    editor->toasts = ADW_TOAST_OVERLAY(adw_toast_overlay_new());
    g_object_set_data_full(G_OBJECT(window), "editor", editor, editor_free);

    client.view      = editor->view;
    client.filename  = recovery_filename;
    client.failed    = recovery_failed;
    client.data      = editor;
    editor->recovery = recovery_new(&client);

    g_action_map_add_action_entries(G_ACTION_MAP(window), window_actions, G_N_ELEMENTS(window_actions), editor);
    g_simple_action_set_enabled(window_action(editor, "show-folder"), FALSE);
    g_simple_action_set_enabled(window_action(editor, "go-to-file"), FALSE);
    g_simple_action_set_enabled(window_action(editor, "find-in-files"), FALSE);

    // GNOME's scrollbars: overlaid, unless Accessibility says always show them.
    // Ctrl and the wheel zoom, before the view scrolls.
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), view);
    gtk_widget_add_css_class(scroll, "neatpad-text");
    gtk_event_controller_set_propagation_phase(zoom_wheel, GTK_PHASE_CAPTURE);
    g_signal_connect(zoom_wheel, "scroll", G_CALLBACK(on_zoom_scroll), editor);
    gtk_widget_add_controller(scroll, zoom_wheel);
    adw_toast_overlay_set_child(editor->toasts, scroll);

    // files dropped anywhere on the window open
    drop = gtk_drop_target_new(GDK_TYPE_FILE_LIST, GDK_ACTION_COPY);
    g_signal_connect(drop, "drop", G_CALLBACK(on_drop), editor);
    gtk_widget_add_controller(window, GTK_EVENT_CONTROLLER(drop));

    // the banner is below the header bar; the find and go-to-line bars are
    // below the text, above the status bar
    editor->banner = ADW_BANNER(adw_banner_new(""));
    adw_banner_set_use_markup(editor->banner, FALSE);
    gtk_widget_add_css_class(GTK_WIDGET(editor->banner), "neatpad-banner");
    g_signal_connect(editor->banner, "button-clicked", G_CALLBACK(on_banner_clicked), editor);

    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(toolbar), header_bar(editor));
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(toolbar), GTK_WIDGET(editor->banner));
    adw_toolbar_view_add_bottom_bar(ADW_TOOLBAR_VIEW(toolbar), search_bar(editor));
    adw_toolbar_view_add_bottom_bar(ADW_TOOLBAR_VIEW(toolbar), goto_bar(editor));
    adw_toolbar_view_add_bottom_bar(ADW_TOOLBAR_VIEW(toolbar), files_bar(editor));
    editor->status_bar = status_bar(editor);
    adw_toolbar_view_add_bottom_bar(ADW_TOOLBAR_VIEW(toolbar), editor->status_bar);
    g_signal_connect(editor->search_bar, "notify::visible", G_CALLBACK(on_bar_visible), editor);
    g_signal_connect(editor->goto_bar, "notify::visible", G_CALLBACK(on_bar_visible), editor);
    g_signal_connect(editor->files_bar, "notify::visible", G_CALLBACK(on_bar_visible), editor);

    // the folder panel beside the text, below the header bar and above the
    // bars at the bottom, hidden until there's a folder; a splitter sizes it,
    // and the text takes what the window gains or loses
    folder.data     = editor;
    editor->sidebar = sidebar_new(&folder);
    editor->split   = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_set_visible(sidebar_widget(editor->sidebar), FALSE);
    gtk_paned_set_start_child(GTK_PANED(editor->split), sidebar_widget(editor->sidebar));
    gtk_paned_set_end_child(GTK_PANED(editor->split), GTK_WIDGET(editor->toasts));
    gtk_paned_set_resize_start_child(GTK_PANED(editor->split), FALSE);
    gtk_paned_set_shrink_start_child(GTK_PANED(editor->split), FALSE);
    gtk_paned_set_shrink_end_child(GTK_PANED(editor->split), FALSE);
    gtk_paned_set_position(GTK_PANED(editor->split), settings.folder_width);
    set_split_cursor(GTK_PANED(editor->split));
    g_signal_connect(sidebar_widget(editor->sidebar), "notify::visible", G_CALLBACK(on_folder_shown), editor);
    g_signal_connect(editor->split, "notify::position", G_CALLBACK(on_folder_width), editor);

    // the palette editor at the right, while it's open, its width its own
    editor->palette_split = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_paned_set_start_child(GTK_PANED(editor->palette_split), editor->split);
    gtk_paned_set_resize_end_child(GTK_PANED(editor->palette_split), FALSE);
    gtk_paned_set_shrink_start_child(GTK_PANED(editor->palette_split), FALSE);
    gtk_paned_set_shrink_end_child(GTK_PANED(editor->palette_split), FALSE);
    set_split_cursor(GTK_PANED(editor->palette_split));
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(toolbar), editor->palette_split);
    adw_application_window_set_content(ADW_APPLICATION_WINDOW(window), toolbar);

    gtk_window_set_default_size(GTK_WINDOW(window), 900, 650);

    g_signal_connect(view, "changed", G_CALLBACK(on_changed), editor);
    g_signal_connect(view, "cursor-changed", G_CALLBACK(on_cursor_changed), editor);
    g_signal_connect(view, "selection-changed", G_CALLBACK(on_cursor_changed), editor);
    g_signal_connect(view, "index-changed", G_CALLBACK(on_cursor_changed), editor);
    g_signal_connect(view, "index-changed", G_CALLBACK(on_goto_index_changed), editor);
    g_signal_connect(window, "close-request", G_CALLBACK(on_close_request), editor);
    g_signal_connect_object(gtk_recent_manager_get_default(), "changed", G_CALLBACK(on_recent_changed), window, 0);
    g_signal_connect_object(adw_style_manager_get_default(), "notify::dark", G_CALLBACK(on_style_changed), window, 0);
#if ADW_CHECK_VERSION(1, 6, 0)
    g_signal_connect_object(adw_style_manager_get_default(), "notify::accent-color-rgba",
                            G_CALLBACK(on_style_changed), window, 0);
#endif

    apply_settings(editor);
    apply_scheme(editor);

    if (file)
        open_file(editor, file);
    else
        watch_file(editor);

    update_recent(editor);
    update_title(editor);
    update_status(editor);
    gtk_widget_grab_focus(view);
    return GTK_WINDOW(window);
}
