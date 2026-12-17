// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		sidebar.c
//
//	PURPOSE:	A folder's files, as a tree: see sidebar.h. Each folder is a
//				GtkDirectoryList, read as it's opened and watched as it
//				changes, with folders first, in name order, and hidden files
//				left out unless Show Hidden Files (Ctrl+H in the panel) says.
//
#include <string.h>

#include "preferences.h"
#include "sidebar.h"

// What the tree needs to know of each file
#define ATTRIBUTES                                                                                                     \
    G_FILE_ATTRIBUTE_STANDARD_NAME "," G_FILE_ATTRIBUTE_STANDARD_DISPLAY_NAME                                          \
    "," G_FILE_ATTRIBUTE_STANDARD_SYMBOLIC_ICON "," G_FILE_ATTRIBUTE_STANDARD_TYPE                                     \
    "," G_FILE_ATTRIBUTE_STANDARD_IS_HIDDEN "," G_FILE_ATTRIBUTE_STANDARD_IS_BACKUP

// A click that opened a folder is also a double click's first half: the
// double click's activation is ignored for this long after it, in microseconds
#define CLICK_TIME 600000

struct Sidebar
{
    SidebarClient       client;
    GtkWidget          *widget;
    GtkLabel           *title;
    GtkListView        *list;
    GtkSingleSelection *selection;
    GtkTreeListModel   *tree;
    GtkFilter          *filter; // hidden files, shared by every folder's list
    GtkSorter          *sorter; // folders first, then by name
    GSimpleActionGroup *actions;
    GFile              *folder;
    GFile              *current; // the window's file
    gint64              clicked;  // when a row was last clicked
    guint               reselect; // an idle source, to highlight the window's file
};

static GFile *file_of(GFileInfo *info)
{
    return G_FILE(g_file_info_get_attribute_object(info, "standard::file"));
}

static gboolean is_folder(GFileInfo *info)
{
    return g_file_info_get_file_type(info) == G_FILE_TYPE_DIRECTORY;
}

//
//	The tree's model: each folder's files, filtered and sorted
//
static gboolean is_shown(gpointer item, gpointer data)
{
    GFileInfo *info = item;

    (void)data;

    if (settings.hidden_files)
        return TRUE;

    return !g_file_info_get_is_hidden(info) && !g_file_info_get_is_backup(info);
}

static int folders_first(gconstpointer a, gconstpointer b, gpointer data)
{
    GFileInfo *x = (GFileInfo *)a;
    GFileInfo *y = (GFileInfo *)b;
    char      *key_x;
    char      *key_y;
    int        order;

    (void)data;

    if (is_folder(x) != is_folder(y))
        return is_folder(x) ? -1 : 1;

    // as a file manager orders names: file2 before file10
    key_x = g_utf8_collate_key_for_filename(g_file_info_get_display_name(x), -1);
    key_y = g_utf8_collate_key_for_filename(g_file_info_get_display_name(y), -1);
    order = strcmp(key_x, key_y);

    g_free(key_x);
    g_free(key_y);
    return order < 0 ? -1 : order > 0 ? 1 : 0;
}

static GListModel *folder_model(Sidebar *sidebar, GFile *folder)
{
    GtkDirectoryList   *files    = gtk_directory_list_new(ATTRIBUTES, folder);
    GtkFilterListModel *filtered = gtk_filter_list_model_new(G_LIST_MODEL(files), g_object_ref(sidebar->filter));

    return G_LIST_MODEL(gtk_sort_list_model_new(G_LIST_MODEL(filtered), g_object_ref(sidebar->sorter)));
}

// A folder's row opens to show its files
static GListModel *child_model(gpointer item, gpointer data)
{
    GFileInfo *info = item;

    if (!is_folder(info))
        return 0;

    return folder_model(data, file_of(info));
}

//
//	The window's file: highlighted where the tree shows it
//
static void select_current(Sidebar *sidebar)
{
    GListModel *rows  = G_LIST_MODEL(sidebar->selection);
    guint       count = g_list_model_get_n_items(rows);

    for (guint i = 0; i < count && sidebar->current; i++)
    {
        GtkTreeListRow *row   = g_list_model_get_item(rows, i);
        GFileInfo      *info  = gtk_tree_list_row_get_item(row);
        gboolean        found = g_file_equal(file_of(info), sidebar->current);

        g_object_unref(info);
        g_object_unref(row);

        if (found)
        {
            gtk_single_selection_set_selected(sidebar->selection, i);
            return;
        }
    }

    gtk_single_selection_set_selected(sidebar->selection, GTK_INVALID_LIST_POSITION);
}

static gboolean reselect(gpointer data)
{
    Sidebar *sidebar = data;

    sidebar->reselect = 0;
    select_current(sidebar);
    return G_SOURCE_REMOVE;
}

// A folder's files have been read, or changed: the window's file may be among
// them. The list view hasn't caught up with the change yet, so the selection
// waits until it has.
static void on_rows_changed(GListModel *model, guint position, guint removed, guint added, gpointer data)
{
    Sidebar *sidebar = data;

    (void)model;
    (void)position;
    (void)removed;
    (void)added;

    if (!sidebar->reselect)
        sidebar->reselect = g_idle_add(reselect, sidebar);
}

void sidebar_show_file(Sidebar *sidebar, GFile *file)
{
    if (file && sidebar->current && g_file_equal(file, sidebar->current))
        return;

    g_clear_object(&sidebar->current);
    sidebar->current = file ? g_object_ref(file) : 0;
    select_current(sidebar);
}

//
//	Clicks: a file opens, here or (Ctrl) in a window of its own, and a folder
//	opens or closes
//
static void activate_row(Sidebar *sidebar, GtkTreeListRow *row, gboolean new_window)
{
    GFileInfo *info = gtk_tree_list_row_get_item(row);

    if (gtk_tree_list_row_is_expandable(row))
        gtk_tree_list_row_set_expanded(row, !gtk_tree_list_row_get_expanded(row));
    else
        sidebar->client.open(file_of(info), new_window, sidebar->client.data);

    g_object_unref(info);
}

static void on_row_clicked(GtkGestureClick *gesture, int presses, double x, double y, gpointer data)
{
    GtkListItem    *item    = data;
    Sidebar        *sidebar = g_object_get_data(G_OBJECT(gesture), "sidebar");
    GtkTreeListRow *row     = gtk_list_item_get_item(item);
    GdkModifierType state   = gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(gesture));

    (void)x;
    (void)y;

    if (presses != 1 || !row)
        return;

    sidebar->clicked = g_get_monotonic_time();
    activate_row(sidebar, row, (state & GDK_CONTROL_MASK) != 0);
}

// Enter, or a double click: a double click has been dealt with as its first click
static void on_activate(GtkListView *list, guint position, gpointer data)
{
    Sidebar        *sidebar = data;
    GtkTreeListRow *row     = g_list_model_get_item(G_LIST_MODEL(sidebar->selection), position);

    (void)list;

    if (g_get_monotonic_time() - sidebar->clicked > CLICK_TIME)
        activate_row(sidebar, row, FALSE);

    g_object_unref(row);
}

//
//	Each row: an expander for a folder, its icon and its name
//
static void on_setup(GtkSignalListItemFactory *factory, GtkListItem *item, gpointer data)
{
    GtkWidget  *expander = gtk_tree_expander_new();
    GtkWidget  *box      = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget  *label    = gtk_label_new(0);
    GtkGesture *click    = gtk_gesture_click_new();

    (void)factory;

    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(box, TRUE);
    gtk_box_append(GTK_BOX(box), gtk_image_new());
    gtk_box_append(GTK_BOX(box), label);

    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_PRIMARY);
    g_object_set_data(G_OBJECT(click), "sidebar", data);
    g_signal_connect(click, "released", G_CALLBACK(on_row_clicked), item);
    gtk_widget_add_controller(box, GTK_EVENT_CONTROLLER(click));

    gtk_tree_expander_set_indent_for_icon(GTK_TREE_EXPANDER(expander), TRUE);
    gtk_tree_expander_set_child(GTK_TREE_EXPANDER(expander), box);
    gtk_list_item_set_child(item, expander);
}

static void on_bind(GtkSignalListItemFactory *factory, GtkListItem *item, gpointer data)
{
    GtkWidget      *expander = gtk_list_item_get_child(item);
    GtkWidget      *box      = gtk_tree_expander_get_child(GTK_TREE_EXPANDER(expander));
    GtkWidget      *icon     = gtk_widget_get_first_child(box);
    GtkWidget      *label    = gtk_widget_get_last_child(box);
    GtkTreeListRow *row      = gtk_list_item_get_item(item);
    GFileInfo      *info     = gtk_tree_list_row_get_item(row);

    (void)factory;
    (void)data;

    gtk_tree_expander_set_list_row(GTK_TREE_EXPANDER(expander), row);
    gtk_image_set_from_gicon(GTK_IMAGE(icon), g_file_info_get_symbolic_icon(info));
    gtk_label_set_text(GTK_LABEL(label), g_file_info_get_display_name(info));
    g_object_unref(info);
}

static void on_unbind(GtkSignalListItemFactory *factory, GtkListItem *item, gpointer data)
{
    (void)factory;
    (void)data;
    gtk_tree_expander_set_list_row(GTK_TREE_EXPANDER(gtk_list_item_get_child(item)), 0);
}

//
//	The panel's menu: Show Hidden Files and Close Folder
//
static void action_hidden(GSimpleAction *action, GVariant *state, gpointer data)
{
    Sidebar *sidebar = data;

    g_simple_action_set_state(action, state);
    settings.hidden_files = g_variant_get_boolean(state);
    save_settings();
    gtk_filter_changed(sidebar->filter, GTK_FILTER_CHANGE_DIFFERENT);
}

static void action_close(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    Sidebar *sidebar = data;

    (void)action;
    (void)parameter;
    sidebar->client.close(sidebar->client.data);
}

// The folder in the file manager: Files, on GNOME
static void on_launched(GObject *source, GAsyncResult *result, gpointer data)
{
    GError *error = 0;

    (void)data;

    if (!gtk_file_launcher_launch_finish(GTK_FILE_LAUNCHER(source), result, &error))
    {
        if (!g_error_matches(error, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED))
            g_warning("can't open the folder: %s", error->message);

        g_error_free(error);
    }
}

static void action_open_in_files(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    Sidebar         *sidebar  = data;
    GtkFileLauncher *launcher = gtk_file_launcher_new(sidebar->folder);
    GtkRoot         *window   = gtk_widget_get_root(sidebar->widget);

    (void)action;
    (void)parameter;

    gtk_file_launcher_launch(launcher, GTK_IS_WINDOW(window) ? GTK_WINDOW(window) : 0, 0, on_launched, 0);
    g_object_unref(launcher);
}

static const GActionEntry actions[] = {
    {"hidden", 0, 0, "false", action_hidden, {0}},
    {"open-in-files", action_open_in_files, 0, 0, 0, {0}},
    {"close", action_close, 0, 0, 0, {0}},
};

// The folder's name, and its menu, in a slim row above the tree
static GtkWidget *header(Sidebar *sidebar)
{
    GtkWidget *bar   = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    GtkWidget *menu  = gtk_menu_button_new();
    GMenu     *model = g_menu_new();

    g_menu_append(model, "Show _Hidden Files", "sidebar.hidden");
    g_menu_append(model, "_Open in Files", "sidebar.open-in-files");
    g_menu_append(model, "_Close Folder", "sidebar.close");
    gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(menu), "view-more-symbolic");
    gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(menu), G_MENU_MODEL(model));
    gtk_widget_set_tooltip_text(menu, "Folder Menu");
    gtk_widget_add_css_class(menu, "flat");
    g_object_unref(model);

    sidebar->title = GTK_LABEL(gtk_label_new(0));
    gtk_label_set_xalign(sidebar->title, 0);
    gtk_label_set_ellipsize(sidebar->title, PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(GTK_WIDGET(sidebar->title), TRUE);
    gtk_widget_add_css_class(GTK_WIDGET(sidebar->title), "heading");

    gtk_widget_add_css_class(bar, "neatpad-folder-header");
    gtk_box_append(GTK_BOX(bar), GTK_WIDGET(sidebar->title));
    gtk_box_append(GTK_BOX(bar), menu);
    return bar;
}

Sidebar *sidebar_new(const SidebarClient *client)
{
    Sidebar            *sidebar = g_new0(Sidebar, 1);
    GtkListItemFactory *factory = gtk_signal_list_item_factory_new();
    GtkWidget          *panel   = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget          *scroll  = gtk_scrolled_window_new();
    GtkEventController *keys    = gtk_shortcut_controller_new();
    GtkShortcutTrigger *trigger = gtk_shortcut_trigger_parse_string("<Control>h");

    sidebar->client = *client;
    sidebar->filter = GTK_FILTER(gtk_custom_filter_new(is_shown, sidebar, 0));
    sidebar->sorter = GTK_SORTER(gtk_custom_sorter_new(folders_first, sidebar, 0));

    // the tree: an empty one until there's a folder
    sidebar->selection = gtk_single_selection_new(0);
    gtk_single_selection_set_autoselect(sidebar->selection, FALSE);
    gtk_single_selection_set_can_unselect(sidebar->selection, TRUE);

    g_signal_connect(factory, "setup", G_CALLBACK(on_setup), sidebar);
    g_signal_connect(factory, "bind", G_CALLBACK(on_bind), sidebar);
    g_signal_connect(factory, "unbind", G_CALLBACK(on_unbind), sidebar);
    sidebar->list = GTK_LIST_VIEW(gtk_list_view_new(GTK_SELECTION_MODEL(g_object_ref(sidebar->selection)), factory));
    gtk_widget_add_css_class(GTK_WIDGET(sidebar->list), "navigation-sidebar");
    g_signal_connect(sidebar->list, "activate", G_CALLBACK(on_activate), sidebar);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), GTK_WIDGET(sidebar->list));
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);

    // its menu, and Ctrl+H in the panel, which is Replace elsewhere
    sidebar->actions = g_simple_action_group_new();
    g_action_map_add_action_entries(G_ACTION_MAP(sidebar->actions), actions, G_N_ELEMENTS(actions), sidebar);
    g_simple_action_set_state(G_SIMPLE_ACTION(g_action_map_lookup_action(G_ACTION_MAP(sidebar->actions), "hidden")),
                              g_variant_new_boolean(settings.hidden_files));
    gtk_shortcut_controller_add_shortcut(GTK_SHORTCUT_CONTROLLER(keys),
                                         gtk_shortcut_new(trigger, gtk_named_action_new("sidebar.hidden")));

    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_box_append(GTK_BOX(panel), header(sidebar));
    gtk_box_append(GTK_BOX(panel), scroll);
    gtk_widget_add_css_class(panel, "neatpad-folder");
    gtk_widget_set_size_request(panel, 120, -1);
    gtk_widget_insert_action_group(panel, "sidebar", G_ACTION_GROUP(sidebar->actions));
    gtk_widget_add_controller(panel, keys);

    sidebar->widget = g_object_ref_sink(panel);
    return sidebar;
}

void sidebar_free(Sidebar *sidebar)
{
    g_clear_handle_id(&sidebar->reselect, g_source_remove);

    if (sidebar->tree)
        g_signal_handlers_disconnect_by_data(sidebar->tree, sidebar);

    g_clear_object(&sidebar->tree);
    g_clear_object(&sidebar->selection);
    g_clear_object(&sidebar->filter);
    g_clear_object(&sidebar->sorter);
    g_clear_object(&sidebar->actions);
    g_clear_object(&sidebar->folder);
    g_clear_object(&sidebar->current);
    g_clear_object(&sidebar->widget);
    g_free(sidebar);
}

GtkWidget *sidebar_widget(Sidebar *sidebar)
{
    return sidebar->widget;
}

void sidebar_set_folder(Sidebar *sidebar, GFile *folder)
{
    char *name = folder ? g_file_get_basename(folder) : 0;
    char *path = folder ? g_file_get_parse_name(folder) : 0;

    if (sidebar->tree)
        g_signal_handlers_disconnect_by_data(sidebar->tree, sidebar);

    g_clear_object(&sidebar->tree);
    g_clear_object(&sidebar->folder);

    if (folder)
    {
        sidebar->folder = g_object_ref(folder);
        sidebar->tree   = gtk_tree_list_model_new(folder_model(sidebar, folder), FALSE, FALSE, child_model, sidebar,
                                                  0);
        g_signal_connect(sidebar->tree, "items-changed", G_CALLBACK(on_rows_changed), sidebar);
    }

    gtk_single_selection_set_model(sidebar->selection, sidebar->tree ? G_LIST_MODEL(sidebar->tree) : 0);
    gtk_label_set_text(sidebar->title, name ? name : "");
    gtk_widget_set_tooltip_text(GTK_WIDGET(sidebar->title), path);
    select_current(sidebar);

    g_free(path);
    g_free(name);
}

GFile *sidebar_get_folder(Sidebar *sidebar)
{
    return sidebar->folder;
}
