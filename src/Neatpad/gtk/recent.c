// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		recent.c
//
//	PURPOSE:	Recent files: GNOME's list, as the Open button's popover shows
//				them, with unsaved documents to restore or discard, and the
//				recent folders (settings.ini's, as Win32's) above them
//
#include "editor.h"

#define RECENT_MAX  10

//
//	Recent files: GNOME's list, those Neatpad opened or saved, newest first
//
void remember(GFile *file)
{
    char *uri = g_file_get_uri(file);

    gtk_recent_manager_add_item(gtk_recent_manager_get_default(), uri);
    g_free(uri);
}

static int newest_first(gconstpointer a, gconstpointer b)
{
    return g_date_time_compare(gtk_recent_info_get_modified((GtkRecentInfo *)b),
                               gtk_recent_info_get_modified((GtkRecentInfo *)a));
}

// Where a recent file is: its folder, home as ~
static char *recent_folder(GtkRecentInfo *info)
{
    GFile *file   = g_file_new_for_uri(gtk_recent_info_get_uri(info));
    char  *folder = display_folder(file);

    g_object_unref(file);
    return folder;
}

// The files Neatpad opened or saved that are still there, newest first:
// g_list_free_full them with gtk_recent_info_unref
GList *recent_files(void)
{
    GList *items = gtk_recent_manager_get_items(gtk_recent_manager_get_default());
    GList *files = 0;

    for (GList *i = items; i; i = i->next)
    {
        GtkRecentInfo *info = i->data;

        if (gtk_recent_info_has_application(info, g_get_application_name()) && gtk_recent_info_exists(info))
            files = g_list_prepend(files, gtk_recent_info_ref(info));
    }

    g_list_free_full(items, (GDestroyNotify)gtk_recent_info_unref);
    return g_list_sort(files, newest_first);
}

// Clear Recent Files, as Win32's Recent > Clear: the files leave GNOME's list,
// and the recent folders go
static void clear_recent(void)
{
    clear_recent_folders();

    GList *files = recent_files();

    for (GList *i = files; i; i = i->next)
        gtk_recent_manager_remove_item(gtk_recent_manager_get_default(), gtk_recent_info_get_uri(i->data), 0);

    g_list_free_full(files, (GDestroyNotify)gtk_recent_info_unref);
}

void on_recent_activated(GtkListBox *list, GtkListBoxRow *row, gpointer data)
{
    Editor     *editor = data;
    const char *uri    = g_object_get_data(G_OBJECT(row), "uri");
    const char *store  = g_object_get_data(G_OBJECT(row), "store");

    (void)list;

    if (g_object_get_data(G_OBJECT(row), "open-folder"))
    {
        gtk_popover_popdown(GTK_POPOVER(editor->recent_popover));
        gtk_widget_activate_action(GTK_WIDGET(editor->window), "win.open-folder", 0);
        return;
    }

    // a recent folder: in this window's panel
    if (g_object_get_data(G_OBJECT(row), "folder"))
    {
        GFile *folder = g_file_new_for_path(g_object_get_data(G_OBJECT(row), "folder"));

        gtk_popover_popdown(GTK_POPOVER(editor->recent_popover));
        open_folder(editor, folder);
        g_object_unref(folder);
        return;
    }

    if (g_object_get_data(G_OBJECT(row), "clear"))
    {
        gtk_popover_popdown(GTK_POPOVER(editor->recent_popover));
        clear_recent();
        return;
    }

    if (store)
    {
        gtk_popover_popdown(GTK_POPOVER(editor->recent_popover));
        g_free(editor->recent_store);
        editor->recent_store = g_strdup(store);
        unless_unsaved(editor, restore_recent_now);
        return;
    }

    if (!uri)
        return;

    gtk_popover_popdown(GTK_POPOVER(editor->recent_popover));
    gtk_widget_activate_action(GTK_WIDGET(editor->window), "win.open-recent", "s", uri);
}

// The row's close button: the file leaves the list, in every window
static void on_recent_remove(GtkButton *button, gpointer data)
{
    (void)data;

    gtk_recent_manager_remove_item(gtk_recent_manager_get_default(), g_object_get_data(G_OBJECT(button), "uri"), 0);
}

// An unsaved document's close button: its changes are thrown away
static void on_recent_discard(GtkButton *button, gpointer data)
{
    recovery_discard(g_object_get_data(G_OBJECT(button), "store"));
    update_recent(data);
}

// A row: the name over where it is, and a button to remove it
static GtkWidget *list_row(const char *title, const char *where, const char *remove_tip)
{
    GtkWidget *row    = gtk_list_box_row_new();
    GtkWidget *box    = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *labels = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    GtkWidget *name   = gtk_label_new(title);
    GtkWidget *folder = gtk_label_new(where);
    GtkWidget *remove = gtk_button_new_from_icon_name("window-close-symbolic");

    gtk_label_set_xalign(GTK_LABEL(name), 0);
    gtk_label_set_ellipsize(GTK_LABEL(name), PANGO_ELLIPSIZE_END);
    gtk_label_set_xalign(GTK_LABEL(folder), 0);
    gtk_label_set_ellipsize(GTK_LABEL(folder), PANGO_ELLIPSIZE_MIDDLE);
    gtk_widget_add_css_class(folder, "dim-label");
    gtk_widget_add_css_class(folder, "caption");
    gtk_label_set_max_width_chars(GTK_LABEL(name), 40);
    gtk_label_set_max_width_chars(GTK_LABEL(folder), 40);
    gtk_widget_set_hexpand(labels, TRUE);
    gtk_box_append(GTK_BOX(labels), name);
    gtk_box_append(GTK_BOX(labels), folder);

    gtk_widget_add_css_class(remove, "flat");
    gtk_widget_add_css_class(remove, "circular");
    gtk_widget_set_valign(remove, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(remove, remove_tip);
    g_object_set_data(G_OBJECT(row), "remove", remove);

    gtk_box_append(GTK_BOX(box), labels);
    gtk_box_append(GTK_BOX(box), remove);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
    gtk_widget_set_tooltip_text(row, where);
    return row;
}

static GtkWidget *recent_row(GtkRecentInfo *info)
{
    char      *where  = recent_folder(info);
    GtkWidget *row    = list_row(gtk_recent_info_get_display_name(info), where, "Remove From Recent Files");
    GtkWidget *remove = g_object_get_data(G_OBJECT(row), "remove");
    char      *uri    = g_strdup(gtk_recent_info_get_uri(info));

    g_object_set_data_full(G_OBJECT(remove), "uri", g_strdup(uri), g_free);
    g_signal_connect(remove, "clicked", G_CALLBACK(on_recent_remove), 0);
    g_object_set_data_full(G_OBJECT(row), "uri", uri, g_free);

    g_free(where);
    return row;
}

// A document's unsaved changes, kept but not otherwise listed: untitled, or
// for a file not in the list
static GtkWidget *store_row(Editor *editor, RecoveryStore *store)
{
    GDateTime *time   = g_date_time_new_from_unix_local(store->time);
    char      *when   = g_date_time_format(time, "%e %b, %H:%M");
    char      *name   = store->filename ? g_path_get_basename(store->filename) : g_strdup("Untitled");
    char      *where  = g_strdup_printf("Unsaved changes, %s", g_strstrip(when));
    GtkWidget *row    = list_row(name, where, "Discard Unsaved Changes");
    GtkWidget *remove = g_object_get_data(G_OBJECT(row), "remove");

    g_object_set_data_full(G_OBJECT(remove), "store", g_strdup(store->store), g_free);
    g_signal_connect(remove, "clicked", G_CALLBACK(on_recent_discard), editor);
    g_object_set_data_full(G_OBJECT(row), "store", g_strdup(store->store), g_free);

    if (store->filename)
    {
        GFile *file  = g_file_new_for_path(store->filename);
        char  *shown = display_path(file);

        gtk_widget_set_tooltip_text(row, shown);
        g_free(shown);
        g_object_unref(file);
    }

    g_free(where);
    g_free(name);
    g_free(when);
    g_date_time_unref(time);
    return row;
}

// Open Folder, at the top of the recent files, with its shortcut at the
// right, as a menu shows one
static GtkWidget *open_folder_row(void)
{
    GtkWidget       *row      = gtk_list_box_row_new();
    GtkWidget       *box      = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget       *label    = gtk_label_new("Open Folder\xe2\x80\xa6");
    GtkApplication  *app      = GTK_APPLICATION(g_application_get_default());
    char           **accels   = gtk_application_get_accels_for_action(app, "win.open-folder");
    guint            key      = 0;
    GdkModifierType  modifier = 0;

    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_widget_set_hexpand(label, TRUE);
    gtk_box_append(GTK_BOX(box), gtk_image_new_from_icon_name("folder-open-symbolic"));
    gtk_box_append(GTK_BOX(box), label);

    if (accels[0] && gtk_accelerator_parse(accels[0], &key, &modifier))
    {
        char      *keys     = gtk_accelerator_get_label(key, modifier);
        GtkWidget *shortcut = gtk_label_new(keys);

        gtk_widget_add_css_class(shortcut, "dim-label");
        gtk_box_append(GTK_BOX(box), shortcut);
        g_free(keys);
    }

    g_strfreev(accels);
    gtk_widget_set_margin_top(box, 4);
    gtk_widget_set_margin_bottom(box, 4);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
    g_object_set_data(G_OBJECT(row), "open-folder", GINT_TO_POINTER(1));
    return row;
}

// A recent folder: its icon, its name over where it is, as Win32's Recent
// shows it with the folder panel's icon
static GtkWidget *folder_row(const char *path)
{
    GFile     *file  = g_file_new_for_path(path);
    char      *name  = g_filename_display_basename(path);
    char      *where = display_path(file);
    GtkWidget *row   = list_row(name, where, 0);
    GtkWidget *box   = gtk_list_box_row_get_child(GTK_LIST_BOX_ROW(row));

    gtk_box_prepend(GTK_BOX(box), gtk_image_new_from_icon_name("folder-symbolic"));
    gtk_widget_set_visible(g_object_get_data(G_OBJECT(row), "remove"), FALSE);
    g_object_set_data_full(G_OBJECT(row), "folder", g_strdup(path), g_free);

    g_free(where);
    g_free(name);
    g_object_unref(file);
    return row;
}

void update_recent(Editor *editor)
{
    GList     *items   = recent_files();
    GPtrArray *stores  = recovery_list();
    int        count   = 0;
    int        folders = 0;

    gtk_list_box_remove_all(editor->recent_list);
    gtk_list_box_append(editor->recent_list, open_folder_row());

    // the recent folders, under Open Folder, those still there
    for (char **f = settings.recent_folders; f && *f; f++)
    {
        if (g_file_test(*f, G_FILE_TEST_IS_DIR))
        {
            gtk_list_box_append(editor->recent_list, folder_row(*f));
            folders++;
        }
    }

    // unsaved documents first, those the files below don't bring back
    for (guint i = 0; i < stores->len; i++)
    {
        RecoveryStore *store  = stores->pdata[i];
        gboolean       listed = FALSE;
        int            shown  = 0;

        for (GList *f = items; f && shown < RECENT_MAX && store->filename && !listed; f = f->next, shown++)
        {
            char *path = g_filename_from_uri(gtk_recent_info_get_uri(f->data), 0, 0);

            listed = path && g_str_equal(path, store->filename);
            g_free(path);
        }

        if (!listed)
            gtk_list_box_append(editor->recent_list, store_row(editor, store));
    }

    for (GList *i = items; i && count < RECENT_MAX; i = i->next)
    {
        gtk_list_box_append(editor->recent_list, recent_row(i->data));
        count++;
    }

    if (count == 0 && folders == 0 && stores->len == 0)
    {
        GtkWidget *row   = gtk_list_box_row_new();
        GtkWidget *label = gtk_label_new("No Recent Files");

        gtk_widget_add_css_class(label, "dim-label");
        gtk_widget_set_margin_top(label, 6);
        gtk_widget_set_margin_bottom(label, 6);
        gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), label);
        gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), FALSE);
        gtk_list_box_append(editor->recent_list, row);
    }
    else if (count > 0 || folders > 0)
    {
        GtkWidget *row   = gtk_list_box_row_new();
        GtkWidget *label = gtk_label_new("Clear Recent Files");

        gtk_widget_set_margin_top(label, 4);
        gtk_widget_set_margin_bottom(label, 4);
        gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), label);
        g_object_set_data(G_OBJECT(row), "clear", GINT_TO_POINTER(1));
        gtk_widget_add_css_class(row, "recent-clear");
        gtk_list_box_append(editor->recent_list, row);
    }

    g_ptr_array_unref(stores);
    g_list_free_full(items, (GDestroyNotify)gtk_recent_info_unref);
}

void on_recent_changed(GtkRecentManager *manager, gpointer window)
{
    (void)manager;
    update_recent(editor_of(window));
}

// Unsaved documents come and go as other windows close: look again as it opens
void on_recent_shown(GtkWidget *popover, gpointer data)
{
    (void)popover;
    update_recent(data);
}

void action_open_recent(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    Editor *editor = data;

    (void)action;
    g_free(editor->recent_uri);
    editor->recent_uri = g_variant_dup_string(parameter, 0);
    unless_unsaved(editor, open_recent_now);
}

// The newest recent file other than this window's, as Win32's Ctrl+Shift+R:
// again, and it's back to the first
void action_open_previous(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    Editor *editor  = data;
    char   *current = editor->file ? g_file_get_uri(editor->file) : 0;
    GList  *files   = recent_files();

    (void)action;
    (void)parameter;

    for (GList *i = files; i; i = i->next)
    {
        const char *uri = gtk_recent_info_get_uri(i->data);

        if (!current || !g_str_equal(uri, current))
        {
            gtk_widget_activate_action(GTK_WIDGET(editor->window), "win.open-recent", "s", uri);
            break;
        }
    }

    g_list_free_full(files, (GDestroyNotify)gtk_recent_info_unref);
    g_free(current);
}
