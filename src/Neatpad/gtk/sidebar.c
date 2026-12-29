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
#include "primary.h"
#include "sidebar.h"

// What the tree needs to know of each file
#define ATTRIBUTES                                                                                                     \
    G_FILE_ATTRIBUTE_STANDARD_NAME "," G_FILE_ATTRIBUTE_STANDARD_DISPLAY_NAME                                          \
    "," G_FILE_ATTRIBUTE_STANDARD_SYMBOLIC_ICON "," G_FILE_ATTRIBUTE_STANDARD_TYPE                                     \
    "," G_FILE_ATTRIBUTE_STANDARD_IS_HIDDEN "," G_FILE_ATTRIBUTE_STANDARD_IS_BACKUP

// How long after a click on a row the list's activation can be that click's,
// or its double click's: in microseconds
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
    gint64              clicked;  // when a row was last clicked,
    GtkTreeListRow     *clicked_row; // which (not a reference: only compared)
    int                 presses;     // and how many presses of a click had been dealt with
    guint               reselect; // an idle source, to highlight the window's file
    GtkWidget          *menu;     // a row's context menu
    GMenuModel         *file_menu;
    GMenuModel         *folder_menu;
    GFile              *target;   // the row the context menu is for, and its row
    GtkTreeListRow     *target_row;
    GtkWidget          *tree_view; // the tree's scrolled window
    GtkWidget          *results;   // shown in the tree's place, or 0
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

// A file's symbolic icon, from the icon theme, as its type gives it. Only
// symbolic ones, which take the text's colour: a type the theme has none for
// (XML, in Adwaita) is a plain page, not another theme's coloured icon.
static void set_symbolic_icon(GtkImage *image, GFileInfo *info)
{
    GIcon             *given = g_file_info_get_symbolic_icon(info);
    GPtrArray         *names = g_ptr_array_new();
    const char *const *all   = G_IS_THEMED_ICON(given) ? g_themed_icon_get_names(G_THEMED_ICON(given)) : 0;
    GIcon             *icon;

    for (size_t i = 0; all && all[i]; i++)
    {
        if (g_str_has_suffix(all[i], "-symbolic"))
            g_ptr_array_add(names, (gpointer)all[i]);
    }

    // GNOME's own, last: where the content type's icons aren't GNOME's (macOS),
    // a folder's isn't a file's
    g_ptr_array_add(names, is_folder(info) ? "folder-symbolic" : "text-x-generic-symbolic");
    icon = g_themed_icon_new_from_names((char **)names->pdata, (int)names->len);
    gtk_image_set_from_gicon(image, icon);

    g_object_unref(icon);
    g_ptr_array_free(names, TRUE);
}

//
//	Each row: an expander for a folder, its icon and its name. An open folder
//	shows an open folder's icon, and the folders the window's file is in are
//	marked (on-path), for the panel's style to colour
//
static void show_icon(Sidebar *sidebar, GtkTreeExpander *expander)
{
    GtkTreeListRow *row  = gtk_tree_expander_get_list_row(expander);
    GtkWidget      *box  = gtk_tree_expander_get_child(expander);
    GtkWidget      *icon = gtk_widget_get_first_child(box);
    GFileInfo      *info;
    gboolean        on_path;

    if (!row)
        return;

    info    = gtk_tree_list_row_get_item(row);
    on_path = is_folder(info) && sidebar->current && g_file_has_prefix(sidebar->current, file_of(info));

    if (is_folder(info) && gtk_tree_list_row_get_expanded(row))
        gtk_image_set_from_icon_name(GTK_IMAGE(icon), "folder-open-symbolic");
    else
        set_symbolic_icon(GTK_IMAGE(icon), info);

    if (on_path)
        gtk_widget_add_css_class(box, "on-path");
    else
        gtk_widget_remove_css_class(box, "on-path");

    g_object_unref(info);
}

// Every row shown: the list view's children each hold one
static void show_icons(Sidebar *sidebar)
{
    GtkWidget *child;

    for (child = gtk_widget_get_first_child(GTK_WIDGET(sidebar->list)); child;
         child = gtk_widget_get_next_sibling(child))
    {
        GtkWidget *expander = gtk_widget_get_first_child(child);

        if (GTK_IS_TREE_EXPANDER(expander))
            show_icon(sidebar, GTK_TREE_EXPANDER(expander));
    }
}

static void on_expanded(GtkTreeListRow *row, GParamSpec *pspec, gpointer data)
{
    GtkTreeExpander *expander = data;

    (void)row;
    (void)pspec;
    show_icon(g_object_get_data(G_OBJECT(expander), "sidebar"), expander);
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
    show_icons(sidebar);
}

//
//	Clicks: a file opens, here or (Ctrl) in a window of its own, and a folder
//	opens or closes, or (Ctrl) is a new window's folder
//
static void activate_row(Sidebar *sidebar, GtkTreeListRow *row, gboolean new_window)
{
    GFileInfo *info = gtk_tree_list_row_get_item(row);

    if (gtk_tree_list_row_is_expandable(row) && !new_window)
        gtk_tree_list_row_set_expanded(row, !gtk_tree_list_row_get_expanded(row));
    else
        sidebar->client.open(file_of(info), new_window, sidebar->client.data);

    g_object_unref(info);
}

// Whether a click's press, the first (1) or a double click's second (2), is
// news: the row's own gesture and the list's activation both see a double
// click's second press, in either order, and only the first to see it acts
static gboolean is_new_press(Sidebar *sidebar, GtkTreeListRow *row, int presses)
{
    gint64 now = g_get_monotonic_time();

    // a first press is always a new click
    if (presses > 1 && now - sidebar->clicked < CLICK_TIME && row == sidebar->clicked_row
        && presses <= sidebar->presses)
        return FALSE;

    sidebar->clicked     = now;
    sidebar->clicked_row = row;
    sidebar->presses     = presses;
    return TRUE;
}

static void on_row_clicked(GtkGestureClick *gesture, int presses, double x, double y, gpointer data)
{
    GtkListItem    *item    = data;
    Sidebar        *sidebar = g_object_get_data(G_OBJECT(gesture), "sidebar");
    GtkTreeListRow *row     = gtk_list_item_get_item(item);
    GdkModifierType state   = gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(gesture));

    (void)x;
    (void)y;

    if (!row)
        return;

    // each click on a folder opens or closes it, a double click's second too;
    // a file opens on the first only
    if (presses != 1 && !(gtk_tree_list_row_is_expandable(row) && !(state & PRIMARY_MASK)))
        return;

    if (is_new_press(sidebar, row, presses))
        activate_row(sidebar, row, (state & PRIMARY_MASK) != 0);
}

// Enter, or a double click. On a folder, a double click's second press opens
// or closes it again, unless the row's gesture has; on a file, the first
// press has opened it.
static void on_activate(GtkListView *list, guint position, gpointer data)
{
    Sidebar        *sidebar = data;
    GtkTreeListRow *row     = g_list_model_get_item(G_LIST_MODEL(sidebar->selection), position);
    gboolean        clicked = g_get_monotonic_time() - sidebar->clicked < CLICK_TIME && row == sidebar->clicked_row;

    (void)list;

    if (!clicked || (gtk_tree_list_row_is_expandable(row) && is_new_press(sidebar, row, 2)))
        activate_row(sidebar, row, FALSE);

    g_object_unref(row);
}

//
//	A row's context menu, and the panel's own, which is the open folder's: the
//	same sections in the same order. A folder's new files and folders, then
//	where to open it (a file's first), then outside Neatpad: Files, and its
//	path. The panel's adds finding at its top and the panel's settings at its
//	end.
//
static void show_menu(Sidebar *sidebar, GtkListItem *item, GtkWidget *widget, double x, double y)
{
    GtkTreeListRow  *row = gtk_list_item_get_item(item);
    graphene_point_t at  = GRAPHENE_POINT_INIT((float)x, (float)y);
    GdkRectangle     point;
    GFileInfo       *info;

    if (!row || !gtk_widget_compute_point(widget, sidebar->widget, &at, &at))
        return;

    info = gtk_tree_list_row_get_item(row);
    g_set_object(&sidebar->target, file_of(info));
    g_set_object(&sidebar->target_row, row);
    gtk_popover_menu_set_menu_model(GTK_POPOVER_MENU(sidebar->menu),
                                    is_folder(info) ? sidebar->folder_menu : sidebar->file_menu);
    g_object_unref(info);

    point = (GdkRectangle){(int)at.x, (int)at.y, 1, 1};
    gtk_popover_set_pointing_to(GTK_POPOVER(sidebar->menu), &point);
    gtk_popover_popup(GTK_POPOVER(sidebar->menu));
}

// A right click, where it was
static void on_row_menu(GtkGestureClick *gesture, int presses, double x, double y, gpointer data)
{
    GtkWidget *box = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));

    (void)presses;
    show_menu(g_object_get_data(G_OBJECT(gesture), "sidebar"), data, box, x, y);
    gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_CLAIMED);
}

// The row's own menu button, shown as the pointer is over the row: below it
static void on_menu_button(GtkButton *button, gpointer data)
{
    GtkWidget *widget = GTK_WIDGET(button);

    show_menu(g_object_get_data(G_OBJECT(button), "sidebar"), data, widget, gtk_widget_get_width(widget) / 2.0,
              gtk_widget_get_height(widget));
}

// The pointer over the menu button: its row isn't highlighted as well (menu-hover)
static void on_menu_hover(GtkEventControllerMotion *motion, double x, double y, gpointer data)
{
    GtkWidget *button   = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(motion));
    GtkWidget *expander = gtk_widget_get_ancestor(button, GTK_TYPE_TREE_EXPANDER);
    GtkWidget *row      = expander ? gtk_widget_get_parent(expander) : 0;

    (void)x;
    (void)y;

    if (row && data)
        gtk_widget_add_css_class(row, "menu-hover");
    else if (row)
        gtk_widget_remove_css_class(row, "menu-hover");
}

static void on_menu_unhover(GtkEventControllerMotion *motion, gpointer data)
{
    on_menu_hover(motion, 0, 0, data);
}

// Shown with Ctrl+Alt+R, the window's (win.show-in-files), which does the same
// for the window's file
static void append_show_in_files(GMenu *menu, const char *label)
{
    GMenuItem *item = g_menu_item_new(label, "sidebar.show-in-files");

    g_menu_item_set_attribute(item, "accel", "s", "<Primary><Alt>r");
    g_menu_append_item(menu, item);
    g_object_unref(item);
}

static void append_section(GMenu *menu, GMenu *section)
{
    g_menu_append_section(menu, 0, G_MENU_MODEL(section));
    g_object_unref(section);
}

// New File and New Folder, in a folder
static GMenu *creating_section(void)
{
    GMenu *section = g_menu_new();

    g_menu_append(section, "New _File\xe2\x80\xa6", "sidebar.new-file");
    g_menu_append(section, "New F_older\xe2\x80\xa6", "sidebar.new-folder");
    return section;
}

// Files, and the path. Files has Ctrl+Alt+R in a row's menu: the window's
// file's, which is often the row's.
static GMenu *outside_section(gboolean folder, gboolean panel)
{
    GMenu *section = g_menu_new();

    if (panel)
        g_menu_append(section, "Open in Fi_les", "sidebar.show-in-files");
    else
        append_show_in_files(section, folder ? "Open in Fi_les" : "Show in Fi_les");

    g_menu_append(section, "_Copy Path", "sidebar.copy-path");
    return section;
}

static GMenuModel *row_menu(gboolean folder)
{
    GMenu *menu = g_menu_new();
    GMenu *open = g_menu_new();

    if (folder)
        append_section(menu, creating_section());
    else
        g_menu_append(open, "_Open", "sidebar.open");

    g_menu_append(open, "Open in New _Window", "sidebar.open-new-window");
    append_section(menu, open);
    append_section(menu, outside_section(folder, FALSE));
    return G_MENU_MODEL(menu);
}

// The panel's menu is for the open folder: its commands' row is that
static void on_panel_menu(GtkMenuButton *button, GParamSpec *spec, gpointer data)
{
    Sidebar *sidebar = data;

    (void)spec;

    if (gtk_menu_button_get_active(button) && sidebar->folder)
    {
        g_set_object(&sidebar->target, sidebar->folder);
        g_clear_object(&sidebar->target_row);
    }
}

//
//	Each row: an expander for a folder, then a box of its icon, its name and its
//	menu button
//
static void on_setup(GtkSignalListItemFactory *factory, GtkListItem *item, gpointer data)
{
    GtkWidget          *expander = gtk_tree_expander_new();
    GtkWidget          *box      = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget          *label    = gtk_label_new(0);
    GtkWidget          *menu     = gtk_button_new_from_icon_name("view-more-symbolic");
    GtkGesture         *click    = gtk_gesture_click_new();
    GtkEventController *hover;

    (void)factory;

    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(label, TRUE);
    gtk_widget_set_hexpand(box, TRUE);
    gtk_widget_add_css_class(menu, "flat");
    gtk_widget_add_css_class(menu, "row-menu");
    gtk_widget_set_tooltip_text(menu, "Menu");
    g_object_set_data(G_OBJECT(menu), "sidebar", data);
    g_signal_connect(menu, "clicked", G_CALLBACK(on_menu_button), item);
    hover = gtk_event_controller_motion_new();
    g_signal_connect(hover, "enter", G_CALLBACK(on_menu_hover), GINT_TO_POINTER(1));
    g_signal_connect(hover, "leave", G_CALLBACK(on_menu_unhover), 0);
    gtk_widget_add_controller(menu, hover);
    gtk_box_append(GTK_BOX(box), gtk_image_new());
    gtk_box_append(GTK_BOX(box), label);
    gtk_box_append(GTK_BOX(box), menu);

    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_PRIMARY);
    g_object_set_data(G_OBJECT(click), "sidebar", data);
    g_signal_connect(click, "released", G_CALLBACK(on_row_clicked), item);
    gtk_widget_add_controller(box, GTK_EVENT_CONTROLLER(click));

    click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_SECONDARY);
    g_object_set_data(G_OBJECT(click), "sidebar", data);
    g_signal_connect(click, "pressed", G_CALLBACK(on_row_menu), item);
    gtk_widget_add_controller(box, GTK_EVENT_CONTROLLER(click));

    g_object_set_data(G_OBJECT(expander), "sidebar", data);
    gtk_tree_expander_set_indent_for_icon(GTK_TREE_EXPANDER(expander), TRUE);
    gtk_tree_expander_set_child(GTK_TREE_EXPANDER(expander), box);
    gtk_list_item_set_child(item, expander);
}

static void on_bind(GtkSignalListItemFactory *factory, GtkListItem *item, gpointer data)
{
    GtkWidget      *expander = gtk_list_item_get_child(item);
    GtkWidget      *box      = gtk_tree_expander_get_child(GTK_TREE_EXPANDER(expander));
    GtkWidget      *label    = gtk_widget_get_next_sibling(gtk_widget_get_first_child(box));
    GtkTreeListRow *row      = gtk_list_item_get_item(item);
    GFileInfo      *info     = gtk_tree_list_row_get_item(row);

    (void)factory;

    gtk_tree_expander_set_list_row(GTK_TREE_EXPANDER(expander), row);
    gtk_label_set_text(GTK_LABEL(label), g_file_info_get_display_name(info));
    show_icon(data, GTK_TREE_EXPANDER(expander));
    g_signal_connect(row, "notify::expanded", G_CALLBACK(on_expanded), expander);
    g_object_unref(info);
}

static void on_unbind(GtkSignalListItemFactory *factory, GtkListItem *item, gpointer data)
{
    GtkWidget      *expander = gtk_list_item_get_child(item);
    GtkTreeListRow *row      = gtk_list_item_get_item(item);

    (void)factory;
    (void)data;

    // by its function too: the expander's own handler has the same data
    if (row)
        g_signal_handlers_disconnect_by_func(row, on_expanded, expander);

    if (gtk_widget_get_parent(expander))
        gtk_widget_remove_css_class(gtk_widget_get_parent(expander), "menu-hover");

    gtk_tree_expander_set_list_row(GTK_TREE_EXPANDER(expander), 0);
}

//
//	The panel's menu: Show Hidden Files, Open in Files and Close Folder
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

// The folder in the file manager: Files, on GNOME. data is set when it was a
// file, shown in its folder, which has a finish of its own.
static void on_launched(GObject *source, GAsyncResult *result, gpointer data)
{
    GtkFileLauncher *launcher = GTK_FILE_LAUNCHER(source);
    GError          *error    = 0;
    gboolean         done;

    if (data)
        done = gtk_file_launcher_open_containing_folder_finish(launcher, result, &error);
    else
        done = gtk_file_launcher_launch_finish(launcher, result, &error);

    if (!done && error)
    {
        if (!g_error_matches(error, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED))
            g_warning("can't open the folder: %s", error->message);

        g_error_free(error);
    }
}

// A folder is opened in Files; a file is shown in its folder there
static void show_in_files(Sidebar *sidebar, GFile *file, gboolean folder)
{
    GtkFileLauncher *launcher = gtk_file_launcher_new(file);
    GtkRoot         *root     = gtk_widget_get_root(sidebar->widget);
    GtkWindow       *window   = GTK_IS_WINDOW(root) ? GTK_WINDOW(root) : 0;

    if (folder)
        gtk_file_launcher_launch(launcher, window, 0, on_launched, 0);
    else
        gtk_file_launcher_open_containing_folder(launcher, window, 0, on_launched, GINT_TO_POINTER(1));

    g_object_unref(launcher);
}

//
//	The context menu's commands, for its row
//
static gboolean target_is_folder(Sidebar *sidebar)
{
    return !sidebar->target_row || gtk_tree_list_row_is_expandable(sidebar->target_row);
}

static void action_open(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    Sidebar *sidebar = data;

    (void)parameter;
    sidebar->client.open(sidebar->target, strcmp(g_action_get_name(G_ACTION(action)), "open-new-window") == 0,
                         sidebar->client.data);
}

static void action_show_in_files(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    Sidebar *sidebar = data;

    (void)action;
    (void)parameter;
    show_in_files(sidebar, sidebar->target, target_is_folder(sidebar));
}

static void action_copy_path(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    Sidebar *sidebar = data;
    char    *path    = g_file_get_parse_name(sidebar->target);

    (void)action;
    (void)parameter;

    gdk_clipboard_set_text(gtk_widget_get_clipboard(sidebar->widget), path);
    g_free(path);
}

// New File and New Folder ask for its name. The panel outlives the dialog,
// which only reaches the sidebar through it, while the sidebar is there.
typedef struct
{
    GtkWidget      *panel;
    GFile          *folder;
    GtkTreeListRow *row; // the folder's, to open it
    gboolean        new_folder;
    GtkEditable    *name;
} NewItem;

static gboolean valid_name(const char *name)
{
    return *name && !strchr(name, '/') && strcmp(name, ".") != 0 && strcmp(name, "..") != 0;
}

static void on_name_changed(GtkEditable *name, gpointer data)
{
    adw_alert_dialog_set_response_enabled(data, "create", valid_name(gtk_editable_get_text(name)));
}

static void create_item(NewItem *item)
{
    const char        *name    = gtk_editable_get_text(item->name);
    Sidebar           *sidebar = g_object_get_data(G_OBJECT(item->panel), "sidebar");
    GError            *error   = 0;
    GFile             *file    = g_file_get_child_for_display_name(item->folder, name, &error);
    GFileOutputStream *stream  = 0;
    AdwDialog         *alert;

    if (file && item->new_folder)
        g_file_make_directory(file, 0, &error);
    else if (file)
        stream = g_file_create(file, G_FILE_CREATE_NONE, 0, &error);

    if (error)
    {
        alert = adw_alert_dialog_new(0, error->message);
        adw_alert_dialog_format_heading(ADW_ALERT_DIALOG(alert), "Can\xe2\x80\x99t Create \xe2\x80\x9c%s\xe2\x80\x9d",
                                        name);
        adw_alert_dialog_add_response(ADW_ALERT_DIALOG(alert), "close", "_Close");
        adw_dialog_present(alert, item->panel);
        g_error_free(error);
    }
    else
    {
        if (item->row)
            gtk_tree_list_row_set_expanded(item->row, TRUE);

        if (sidebar && !item->new_folder)
            sidebar->client.open(file, FALSE, sidebar->client.data);
    }

    g_clear_object(&stream);
    g_clear_object(&file);
}

static void on_name_response(AdwAlertDialog *dialog, const char *response, gpointer data)
{
    NewItem *item = data;

    (void)dialog;

    if (strcmp(response, "create") == 0)
        create_item(item);

    g_object_unref(item->panel);
    g_object_unref(item->folder);
    g_clear_object(&item->row);
    g_free(item);
}

static void action_new(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    Sidebar   *sidebar = data;
    NewItem   *item    = g_new0(NewItem, 1);
    GtkWidget *name    = gtk_entry_new();
    AdwDialog *dialog;

    (void)parameter;

    item->panel      = g_object_ref(sidebar->widget);
    item->folder     = g_object_ref(sidebar->target);
    item->row        = sidebar->target_row ? g_object_ref(sidebar->target_row) : 0;
    item->new_folder = strcmp(g_action_get_name(G_ACTION(action)), "new-folder") == 0;
    item->name       = GTK_EDITABLE(name);

    dialog = adw_alert_dialog_new(item->new_folder ? "New Folder" : "New File", 0);
    adw_alert_dialog_add_responses(ADW_ALERT_DIALOG(dialog), "cancel", "_Cancel", "create", "C_reate", NULL);
    adw_alert_dialog_set_response_appearance(ADW_ALERT_DIALOG(dialog), "create", ADW_RESPONSE_SUGGESTED);
    adw_alert_dialog_set_response_enabled(ADW_ALERT_DIALOG(dialog), "create", FALSE);
    adw_alert_dialog_set_default_response(ADW_ALERT_DIALOG(dialog), "create");
    adw_alert_dialog_set_close_response(ADW_ALERT_DIALOG(dialog), "cancel");
    adw_alert_dialog_set_extra_child(ADW_ALERT_DIALOG(dialog), name);
    gtk_entry_set_activates_default(GTK_ENTRY(name), TRUE);
    g_signal_connect(name, "changed", G_CALLBACK(on_name_changed), dialog);
    g_signal_connect(dialog, "response", G_CALLBACK(on_name_response), item);
    adw_dialog_present(dialog, sidebar->widget);
}

static const GActionEntry actions[] = {
    {"hidden", 0, 0, "false", action_hidden, {0}},
    {"close", action_close, 0, 0, 0, {0}},
    {"open", action_open, 0, 0, 0, {0}},
    {"open-new-window", action_open, 0, 0, 0, {0}},
    {"show-in-files", action_show_in_files, 0, 0, 0, {0}},
    {"copy-path", action_copy_path, 0, 0, 0, {0}},
    {"new-file", action_new, 0, 0, 0, {0}},
    {"new-folder", action_new, 0, 0, 0, {0}},
};

// The folder's name, and its menu, in a slim row above the tree
static GtkWidget *header(Sidebar *sidebar)
{
    GtkWidget *bar     = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    GtkWidget *menu    = gtk_menu_button_new();
    GMenu     *model   = g_menu_new();
    GMenu     *finding = g_menu_new();
    GMenu     *panel   = g_menu_new();
    GMenuItem *item    = g_menu_item_new("Show _Hidden Files", "sidebar.hidden");

    // finding in the folder; then the folder's own sections, as a folder
    // row's; then the panel's: which folder, and what it shows
    g_menu_append(finding, "_Go to File\xe2\x80\xa6", "win.go-to-file");
    g_menu_append(finding, "Find in F_iles\xe2\x80\xa6", "win.find-in-files");

    // Ctrl+H is the panel's own key, not the application's, so it's given
    g_menu_item_set_attribute(item, "accel", "s", "<Primary>h");
    g_menu_append(panel, "Op_en Folder\xe2\x80\xa6", "win.open-folder");
    g_menu_append_item(panel, item);
    g_menu_append(panel, "Clo_se Folder", "sidebar.close");
    g_object_unref(item);

    append_section(model, finding);
    append_section(model, creating_section());
    append_section(model, outside_section(TRUE, TRUE));
    append_section(model, panel);
    gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(menu), "view-more-symbolic");
    gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(menu), G_MENU_MODEL(model));
    g_signal_connect(menu, "notify::active", G_CALLBACK(on_panel_menu), sidebar);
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
    GtkShortcutTrigger *trigger = gtk_shortcut_trigger_parse_string(PRIMARY_TRIGGER("h"));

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
    sidebar->tree_view = scroll;
    gtk_box_append(GTK_BOX(panel), header(sidebar));
    gtk_box_append(GTK_BOX(panel), scroll);
    gtk_widget_add_css_class(panel, "neatpad-folder");
    gtk_widget_set_size_request(panel, 120, -1);
    gtk_widget_insert_action_group(panel, "sidebar", G_ACTION_GROUP(sidebar->actions));
    gtk_widget_add_controller(panel, keys);

    // the rows' context menu, pointing where it was asked for
    sidebar->file_menu   = row_menu(FALSE);
    sidebar->folder_menu = row_menu(TRUE);
    sidebar->menu        = gtk_popover_menu_new_from_model(sidebar->file_menu);
    gtk_popover_set_has_arrow(GTK_POPOVER(sidebar->menu), FALSE);
    gtk_widget_set_halign(sidebar->menu, GTK_ALIGN_START);
    gtk_widget_set_parent(sidebar->menu, panel);

    g_object_set_data(G_OBJECT(panel), "sidebar", sidebar);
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
    g_clear_object(&sidebar->target);
    g_clear_object(&sidebar->target_row);
    g_clear_object(&sidebar->file_menu);
    g_clear_object(&sidebar->folder_menu);
    g_object_set_data(G_OBJECT(sidebar->widget), "sidebar", 0);
    gtk_widget_unparent(sidebar->menu);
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

void sidebar_show_results(Sidebar *sidebar, GtkWidget *results)
{
    if (sidebar->results)
        gtk_box_remove(GTK_BOX(sidebar->widget), sidebar->results);

    sidebar->results = results;

    if (results)
    {
        gtk_widget_set_vexpand(results, TRUE);
        gtk_box_insert_child_after(GTK_BOX(sidebar->widget), results, sidebar->tree_view);
    }

    gtk_widget_set_visible(sidebar->tree_view, results == 0);
}

GFile *sidebar_get_folder(Sidebar *sidebar)
{
    return sidebar->folder;
}
