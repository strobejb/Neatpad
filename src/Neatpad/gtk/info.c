// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		info.c
//
//	PURPOSE:	The document's information: a dialog from the header bar's (i)
//				button, with the file, its language, line endings and encoding,
//				its size, lines and characters, and the index link
//
#include "editor.h"

// The line endings a document can be given, as the line endings menu's
static const struct
{
    const char *id;
    const char *label;
    guint       format;
} line_endings[] = {
    {"crlf", "Windows (CRLF)", TXL_CRLF},
    {"lf", "Unix (LF)", TXL_LF},
    {"cr", "Mac (CR)", TXL_CR},
};

// A row of a group's card: its name, and its value at the right
static void info_row(GtkWidget *group, const char *name, GtkWidget *value)
{
    GtkWidget *row = adw_action_row_new();

    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), name);
    gtk_widget_set_valign(value, GTK_ALIGN_CENTER);
    adw_action_row_add_suffix(ADW_ACTION_ROW(row), value);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(group), row);
}

static GtkLabel *value_label(void)
{
    GtkWidget *label = gtk_label_new("");

    gtk_label_set_xalign(GTK_LABEL(label), 1);
    gtk_label_set_selectable(GTK_LABEL(label), TRUE);
    gtk_widget_set_focusable(label, FALSE);
    gtk_widget_add_css_class(label, "dim-label");
    return GTK_LABEL(label);
}

// A combo row of names
static GtkWidget *combo_row(const char *title, GtkStringList *list)
{
    GtkWidget *row = adw_combo_row_new();

    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
    adw_combo_row_set_model(ADW_COMBO_ROW(row), G_LIST_MODEL(list));
    g_object_unref(list);
    return row;
}

//
//	The language: Plain Text, then the languages there are definitions for. A
//	language a user's definition added since is added to the end.
//
static void show_language(Editor *editor)
{
    AdwComboRow   *row    = ADW_COMBO_ROW(editor->info_language);
    GtkStringList *list   = GTK_STRING_LIST(adw_combo_row_get_model(row));
    const char    *wanted = editor->language ? editor->language : "Plain Text";
    guint          count  = g_list_model_get_n_items(G_LIST_MODEL(list));
    guint          i;

    for (i = 0; i < count; i++)
    {
        if (g_str_equal(gtk_string_list_get_string(list, i), wanted))
            break;
    }

    if (i == count)
        gtk_string_list_append(list, wanted);

    adw_combo_row_set_selected(row, i);
}

// A language picked from the list: Plain Text is none
static void on_language_picked(AdwComboRow *row, GParamSpec *spec, gpointer data)
{
    Editor     *editor = data;
    GObject    *item   = adw_combo_row_get_selected_item(row);
    const char *name   = item ? gtk_string_object_get_string(GTK_STRING_OBJECT(item)) : 0;

    (void)spec;

    if (!name || editor->info_updating)
        return;

    if (g_str_equal(name, "Plain Text"))
        name = 0;

    // not as the list's shown the document's own
    if (g_strcmp0(name, editor->language) != 0)
        pick_language(editor, name);
}

static GtkWidget *language_row(Editor *editor)
{
    GtkWidget     *row       = adw_combo_row_new();
    GtkStringList *list      = gtk_string_list_new(0);
    char         **languages = syntax_languages();

    gtk_string_list_append(list, "Plain Text");

    for (char **language = languages; *language; language++)
        gtk_string_list_append(list, *language);

    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), "Language");
    adw_combo_row_set_model(ADW_COMBO_ROW(row), G_LIST_MODEL(list));
    adw_combo_row_set_enable_search(ADW_COMBO_ROW(row), TRUE);
    g_signal_connect(row, "notify::selected", G_CALLBACK(on_language_picked), editor);

    g_strfreev(languages);
    g_object_unref(list);
    return row;
}

// The heading, clicked: the file's path copied
static void on_copy_path(GtkButton *button, gpointer data)
{
    Editor *editor = data;
    char   *path   = editor->file ? g_file_get_path(editor->file) : 0;

    (void)button;

    if (path)
    {
        gdk_clipboard_set_text(gtk_widget_get_clipboard(GTK_WIDGET(editor->window)), path);
        adw_toast_overlay_add_toast(editor->info_toasts, adw_toast_new("Path copied"));
    }

    g_free(path);
}

//
//	The line endings: the document's own, picked to convert them (in the
//	selection, or the whole document). Mixed ones can be made the document's
//	own, and all of them shown, or only those that differ.
//
static void on_line_endings_picked(AdwComboRow *row, GParamSpec *spec, gpointer data)
{
    Editor *editor = data;
    guint   picked = adw_combo_row_get_selected(row);

    (void)spec;

    if (editor->info_updating || picked >= G_N_ELEMENTS(line_endings))
        return;

    gtk_widget_activate_action(GTK_WIDGET(editor->window), "win.convert-line-endings", "s", line_endings[picked].id);
    update_info(editor);
}

static void on_normalize(AdwActionRow *row, gpointer data)
{
    Editor *editor = data;

    (void)row;
    gtk_widget_activate_action(GTK_WIDGET(editor->window), "win.convert-line-endings", "s", "normalize");
    update_info(editor);
}

static void on_show_all(GObject *row, GParamSpec *spec, gpointer data)
{
    Editor  *editor = data;
    gboolean all    = adw_switch_row_get_active(ADW_SWITCH_ROW(row));

    (void)spec;

    if (!editor->info_updating)
        g_action_group_change_action_state(G_ACTION_GROUP(g_application_get_default()), "show-line-endings",
                                           g_variant_new_string(all ? "always" : "mismatched"));
}

static GtkWidget *line_endings_row(Editor *editor)
{
    GtkStringList *list = gtk_string_list_new(0);
    GtkWidget     *row;

    for (size_t i = 0; i < G_N_ELEMENTS(line_endings); i++)
        gtk_string_list_append(list, line_endings[i].label);

    row = combo_row("Line Endings", list);
    g_signal_connect(row, "notify::selected", G_CALLBACK(on_line_endings_picked), editor);
    return row;
}

//
//	The encoding: the document's, picked to save it with another (Save As),
//	as the encoding menu's are, whose items these are
//
static void on_encoding_picked(AdwComboRow *row, GParamSpec *spec, gpointer data)
{
    Editor     *editor = data;
    GObject    *item   = adw_combo_row_get_selected_item(row);
    const char *id     = item ? g_object_get_data(item, "id") : 0;

    (void)spec;

    if (editor->info_updating || !id)
        return;

    // the document's own until it's saved with the one picked
    gtk_widget_activate_action(GTK_WIDGET(editor->window), "win.encoding", "s", id);
    update_info(editor);
}

#if ADW_CHECK_VERSION(1, 6, 0)
// The encodings' groups, a separator between each: ASCII, UTF-8, UTF-16, UTF-32
static int encoding_group(gpointer item)
{
    const char *id = g_object_get_data(item, "id");

    return g_str_has_prefix(id, "utf-8")    ? 1
           : g_str_has_prefix(id, "utf-16") ? 2
           : g_str_has_prefix(id, "utf-32") ? 3
                                            : 0;
}

static int by_encoding_group(gconstpointer a, gconstpointer b, gpointer data)
{
    (void)data;
    return encoding_group((gpointer)a) - encoding_group((gpointer)b);
}

static void setup_separator(GtkSignalListItemFactory *factory, GObject *header, gpointer data)
{
    (void)factory;
    (void)data;
    gtk_list_header_set_child(GTK_LIST_HEADER(header), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
}

// none above the first group
static void bind_separator(GtkSignalListItemFactory *factory, GObject *header, gpointer data)
{
    (void)factory;
    (void)data;
    gtk_widget_set_visible(gtk_list_header_get_child(GTK_LIST_HEADER(header)),
                           gtk_list_header_get_start(GTK_LIST_HEADER(header)) != 0);
}
#endif

static GtkWidget *encoding_row(Editor *editor)
{
    GMenuModel    *menu      = encoding_menu();
    GMenuModel    *encodings = g_menu_model_get_item_link(menu, 0, G_MENU_LINK_SECTION);
    GtkStringList *list      = gtk_string_list_new(0);
    GtkWidget     *row;

    for (int i = 0; i < g_menu_model_get_n_items(encodings); i++)
    {
        char     *label  = 0;
        GVariant *target = g_menu_model_get_item_attribute_value(encodings, i, G_MENU_ATTRIBUTE_TARGET,
                                                                 G_VARIANT_TYPE_STRING);
        GObject  *item;

        // each item keeps its encoding's ID
        g_menu_model_get_item_attribute(encodings, i, G_MENU_ATTRIBUTE_LABEL, "s", &label);
        gtk_string_list_append(list, label);
        item = g_list_model_get_item(G_LIST_MODEL(list), (guint)i);
        g_object_set_data_full(item, "id", g_variant_dup_string(target, 0), g_free);

        g_object_unref(item);
        g_variant_unref(target);
        g_free(label);
    }

#if ADW_CHECK_VERSION(1, 6, 0)
    {
        GtkSortListModel   *sections = gtk_sort_list_model_new(G_LIST_MODEL(list), 0);
        GtkCustomSorter    *groups   = gtk_custom_sorter_new(by_encoding_group, 0, 0);
        GtkListItemFactory *headers  = gtk_signal_list_item_factory_new();

        // grouped as they're listed: a sort keeps the order within each
        gtk_sort_list_model_set_section_sorter(sections, GTK_SORTER(groups));
        g_object_unref(groups);
        g_signal_connect(headers, "setup", G_CALLBACK(setup_separator), 0);
        g_signal_connect(headers, "bind", G_CALLBACK(bind_separator), 0);
        row = adw_combo_row_new();
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), "Encoding");
        adw_combo_row_set_model(ADW_COMBO_ROW(row), G_LIST_MODEL(sections));
        adw_combo_row_set_header_factory(ADW_COMBO_ROW(row), headers);
        gtk_widget_add_css_class(row, "info-encodings");
        g_object_unref(sections);
        g_object_unref(headers);
    }
#else
    row = combo_row("Encoding", list);
#endif
    g_signal_connect(row, "notify::selected", G_CALLBACK(on_encoding_picked), editor);
    g_object_unref(encodings);
    g_object_unref(menu);
    return row;
}

// The document's encoding, as the encoding action's state says
static void show_encoding(Editor *editor)
{
    AdwComboRow *row   = ADW_COMBO_ROW(editor->info_encoding);
    GListModel  *list  = adw_combo_row_get_model(row);
    GVariant    *state = g_action_group_get_action_state(G_ACTION_GROUP(editor->window), "encoding");
    const char  *id    = state ? g_variant_get_string(state, 0) : "";

    for (guint i = 0; i < g_list_model_get_n_items(list); i++)
    {
        GObject *item = g_list_model_get_item(list, i);

        if (g_strcmp0(g_object_get_data(item, "id"), id) == 0)
            adw_combo_row_set_selected(row, i);

        g_object_unref(item);
    }

    if (state)
        g_variant_unref(state);
}

// What the dialog shows, as the document is now: only while it's open
void update_info(Editor *editor)
{
    NeatpadDocStats stats;
    guint           format = neatpad_text_view_get_line_format(editor->view);
    guint           percent;
    gboolean        indexing;
    guint64         lines;
    char           *name;
    char           *folder;
    char            text[128];
    char            size[32];
    char            count[32];
    char            markup[64] = "";

    if (!editor->info)
        return;

    if (!neatpad_text_view_get_doc_stats(editor->view, &stats))
        memset(&stats, 0, sizeof(stats));

    // what's set here isn't the user picking it
    editor->info_updating = TRUE;

    name   = editor->file ? g_file_get_basename(editor->file) : g_strdup("Untitled");
    folder = editor->file ? display_folder(editor->file) : g_strdup("Not saved");
    gtk_label_set_text(editor->info_name, name);
    gtk_label_set_text(editor->info_folder, folder);
    gtk_widget_set_sensitive(editor->info_copy, editor->file != 0);
    g_free(name);
    g_free(folder);

    show_language(editor);
    show_encoding(editor);

    for (guint i = 0; i < G_N_ELEMENTS(line_endings); i++)
    {
        if (line_endings[i].format == format)
            adw_combo_row_set_selected(ADW_COMBO_ROW(editor->info_line_format), i);
    }

    // edits and further line counting can turn up line endings of another kind
    adw_action_row_set_subtitle(ADW_ACTION_ROW(editor->info_line_format),
                                (stats.line_endings_seen & ~format) ? "Mixed" : "");
    gtk_widget_set_visible(editor->info_normalize, (stats.line_endings_seen & ~format) != 0);
    adw_switch_row_set_active(ADW_SWITCH_ROW(editor->info_show_all), settings.show_line_endings);

    editor->info_updating = FALSE;

    // the size in bytes too, once it's past a kilobyte
    format_byte_size(size, sizeof(size), stats.bytes);
    format_count(count, sizeof(count), stats.bytes);

    if (stats.bytes >= 1024)
        g_snprintf(text, sizeof(text), "%s (%s bytes)", size, count);
    else
        g_strlcpy(text, size, sizeof(text));

    gtk_label_set_text(editor->info_size, text);

    // lines, as far as they're counted, with the index link until they all are
    neatpad_text_view_get_index_info(editor->view, &percent, &indexing, &lines);
    format_count(count, sizeof(count), lines);

    if (percent < 100)
        g_snprintf(text, sizeof(text), "%s so far", count);
    else
        g_strlcpy(text, count, sizeof(text));

    gtk_label_set_text(editor->info_lines, text);

    if (indexing)
        g_snprintf(markup, sizeof(markup), "<a href=\"index\">Indexing %u%%</a>", percent);
    else if (percent < 100)
        g_strlcpy(markup, "<a href=\"index\">Index file</a>", sizeof(markup));

    gtk_label_set_markup(editor->info_index, markup);
    gtk_widget_set_visible(GTK_WIDGET(editor->info_index), *markup != 0);

    // characters (UTF-16 units, as the status bar counts them) once the file's
    // counted
    if (stats.chars_known)
        format_count(text, sizeof(text), stats.chars);
    else
        g_strlcpy(text, "Not counted yet", sizeof(text));

    gtk_label_set_text(editor->info_chars, text);
}

static void on_info_destroyed(GtkWidget *window, gpointer data)
{
    Editor *editor = data;

    (void)window;
    editor->info = 0;
}

//
//	The window (win.info), as GNOME's properties dialogs: the file's icon, name
//	and folder at the top (a button that copies the path), then cards of rows,
//	the format's and the counts'. It's a window of its own, beside the
//	document's and closed with it, so it isn't modal, as an AdwDialog is; and
//	not a popover, as GTK loses a popover's grab once a popup inside it (a
//	combo row's) has closed.
//
void action_info(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    Editor             *editor = data;
    GtkWidget          *window;
    GtkWidget          *toolbar;
    GtkWidget          *page;
    GtkWidget          *top;
    GtkWidget          *heading;
    GtkWidget          *copy;
    GtkWidget          *icon;
    GtkWidget          *format;
    GtkWidget          *counts;
    GtkWidget          *lines;
    GtkEventController *keys;

    (void)action;
    (void)parameter;

    // shown already: brought to the front
    if (editor->info)
    {
        gtk_window_present(GTK_WINDOW(editor->info));
        return;
    }

    window  = adw_window_new();
    toolbar = adw_toolbar_view_new();
    page    = adw_preferences_page_new();
    top     = adw_preferences_group_new();
    heading = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    copy    = gtk_button_new();
    icon    = gtk_image_new_from_icon_name("text-x-generic-symbolic");
    format  = adw_preferences_group_new();
    counts  = adw_preferences_group_new();
    lines   = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    keys    = gtk_shortcut_controller_new();

    gtk_widget_add_css_class(window, "neatpad-window");

    // the file's icon and name, and its folder below them
    editor->info_name   = GTK_LABEL(gtk_label_new(""));
    editor->info_folder = GTK_LABEL(gtk_label_new(""));
    gtk_image_set_pixel_size(GTK_IMAGE(icon), 48);
    gtk_widget_add_css_class(icon, "dim-label");
    gtk_widget_set_margin_bottom(icon, 6);
    gtk_widget_add_css_class(GTK_WIDGET(editor->info_name), "title-3");
    gtk_widget_add_css_class(GTK_WIDGET(editor->info_folder), "dim-label");
    gtk_label_set_max_width_chars(editor->info_name, 1);
    gtk_label_set_max_width_chars(editor->info_folder, 1);
    gtk_label_set_ellipsize(editor->info_name, PANGO_ELLIPSIZE_MIDDLE);
    gtk_label_set_ellipsize(editor->info_folder, PANGO_ELLIPSIZE_START);
    gtk_box_append(GTK_BOX(heading), icon);
    gtk_box_append(GTK_BOX(heading), GTK_WIDGET(editor->info_name));
    gtk_box_append(GTK_BOX(heading), GTK_WIDGET(editor->info_folder));
    gtk_button_set_child(GTK_BUTTON(copy), heading);
    gtk_widget_add_css_class(copy, "flat");
    gtk_widget_add_css_class(copy, "info-heading");
    gtk_widget_set_tooltip_text(copy, "Copy Path");
    g_signal_connect(copy, "clicked", G_CALLBACK(on_copy_path), editor);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(top), copy);
    editor->info_copy = copy;

    // the format: how the text is coloured, saved and ends its lines
    editor->info_language    = language_row(editor);
    editor->info_line_format = line_endings_row(editor);
    editor->info_normalize   = adw_action_row_new();
    editor->info_show_all    = adw_switch_row_new();
    editor->info_encoding    = encoding_row(editor);
    adw_combo_row_set_enable_search(ADW_COMBO_ROW(editor->info_language), TRUE);
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(editor->info_normalize), "Normalize Line Endings");
    adw_action_row_set_subtitle(ADW_ACTION_ROW(editor->info_normalize), "Make them all the document's own");
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(editor->info_normalize), TRUE);
    g_signal_connect(editor->info_normalize, "activated", G_CALLBACK(on_normalize), editor);
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(editor->info_show_all), "Show All Line Endings");
    adw_action_row_set_subtitle(ADW_ACTION_ROW(editor->info_show_all), "Otherwise only those that differ");
    g_signal_connect(editor->info_show_all, "notify::active", G_CALLBACK(on_show_all), editor);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(format), editor->info_language);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(format), editor->info_encoding);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(format), editor->info_line_format);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(format), editor->info_normalize);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(format), editor->info_show_all);

    // the counts; lines with the index link until they're all counted (the
    // link isn't selectable: it's a link)
    editor->info_size  = value_label();
    editor->info_lines = value_label();
    editor->info_chars = value_label();
    editor->info_index = GTK_LABEL(gtk_label_new(""));
    g_signal_connect(editor->info_index, "activate-link", G_CALLBACK(on_index_link), editor);
    gtk_box_append(GTK_BOX(lines), GTK_WIDGET(editor->info_index));
    gtk_box_append(GTK_BOX(lines), GTK_WIDGET(editor->info_lines));
    info_row(counts, "Size", GTK_WIDGET(editor->info_size));
    info_row(counts, "Lines", lines);
    info_row(counts, "Characters", GTK_WIDGET(editor->info_chars));

    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(top));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(format));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(counts));
    // the path copied says so here, where it was clicked
    editor->info_toasts = ADW_TOAST_OVERLAY(adw_toast_overlay_new());
    adw_toast_overlay_set_child(editor->info_toasts, page);
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(toolbar), adw_header_bar_new());
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(toolbar), GTK_WIDGET(editor->info_toasts));
    adw_window_set_content(ADW_WINDOW(window), toolbar);
    gtk_window_set_title(GTK_WINDOW(window), "Document Information");
    gtk_window_set_default_size(GTK_WINDOW(window), 420, 720);
    gtk_window_set_transient_for(GTK_WINDOW(window), editor->window);
    gtk_window_set_destroy_with_parent(GTK_WINDOW(window), TRUE);

    // Esc closes it, as a dialog
    gtk_shortcut_controller_add_shortcut(GTK_SHORTCUT_CONTROLLER(keys),
                                         gtk_shortcut_new(gtk_keyval_trigger_new(GDK_KEY_Escape, 0),
                                                          gtk_named_action_new("window.close")));
    gtk_widget_add_controller(window, keys);
    g_signal_connect(window, "destroy", G_CALLBACK(on_info_destroyed), editor);

    editor->info = window;
    update_info(editor);
    gtk_window_present(GTK_WINDOW(window));
}

// The header bar's (i) button
GtkWidget *info_button(void)
{
    GtkWidget *button = gtk_button_new_from_icon_name("help-about-symbolic");

    gtk_actionable_set_action_name(GTK_ACTIONABLE(button), "win.info");
    gtk_widget_set_tooltip_text(button, "Document Information");
    return button;
}
