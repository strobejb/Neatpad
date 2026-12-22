// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		neatpad.c
//
//	PURPOSE:	Neatpad for GNOME: the application. A window for each file it's
//				given (window.c), its keys and actions, and starting again where
//				it left off
//
#include "editor.h"

#ifdef GDK_WINDOWING_MACOS
#include <gdk/macos/gdkmacos.h>
#endif

// Neatpad has started: later starts are a new window
static gboolean started;

#ifdef GDK_WINDOWING_MACOS
//
//	macOS: a menu or popover is a window of its own, and once it has closed
//	GTK doesn't set the cursor again for what's under the pointer, so the
//	arrow stays (GTK 4.24). The widget there has its cursor changed and back,
//	which GTK applies.
//
static gboolean restore_cursor(gpointer data)
{
    GtkWidget  *root    = data;
    GtkNative  *native  = GTK_NATIVE(root);
    GdkSurface *surface = gtk_native_get_surface(native);
    GdkDevice  *pointer = gdk_seat_get_pointer(gdk_display_get_default_seat(gtk_widget_get_display(root)));
    double      x;
    double      y;
    double      left;
    double      top;
    GtkWidget  *widget;
    GdkCursor  *cursor;
    GdkCursor  *other;

    if (surface && pointer && gdk_surface_get_device_position(surface, pointer, &x, &y, 0))
    {
        gtk_native_get_surface_transform(native, &left, &top);
        widget = gtk_widget_pick(root, x - left, y - top, GTK_PICK_DEFAULT);

        if (widget)
        {
            cursor = gtk_widget_get_cursor(widget);
            other  = gdk_cursor_new_from_name(cursor ? "default" : "text", 0);

            if (cursor)
                g_object_ref(cursor);

            gtk_widget_set_cursor(widget, other);
            gtk_widget_set_cursor(widget, cursor);
            g_clear_object(&other);
            g_clear_object(&cursor);
        }
    }

    g_object_unref(root);
    return G_SOURCE_REMOVE;
}

// Any popover closing, menus too: once its window has gone
static gboolean on_popover_closed(GSignalInvocationHint *hint, guint count, const GValue *values, gpointer data)
{
    GtkWidget *popover = g_value_get_object(&values[0]);
    GtkRoot   *root    = gtk_widget_get_root(popover);

    (void)hint;
    (void)count;
    (void)data;

    if (root)
        g_timeout_add(50, restore_cursor, g_object_ref(root));

    return TRUE;
}
#endif

//
//	The application: a window for each file it's given, or an empty one
//
static void action_about(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    static const char *const developers[] = {"James Brown https://www.catch22.net/about", 0};

    GtkApplication *app = data;
    AdwDialog      *about;

    (void)action;
    (void)parameter;

    about = adw_about_dialog_new();
    adw_about_dialog_set_application_name(ADW_ABOUT_DIALOG(about), "Neatpad");
    adw_about_dialog_set_application_icon(ADW_ABOUT_DIALOG(about), APP_ID);
    adw_about_dialog_set_developer_name(ADW_ABOUT_DIALOG(about), "James Brown");
    adw_about_dialog_set_version(ADW_ABOUT_DIALOG(about), NEATPAD_VERSION);
    adw_about_dialog_set_copyright(ADW_ABOUT_DIALOG(about), "\u00a9 1999\u20132026 James Brown, Catch22 Solutions");
    adw_about_dialog_set_website(ADW_ABOUT_DIALOG(about), "https://www.catch22.net/projects/neatpad");
    adw_about_dialog_set_license_type(ADW_ABOUT_DIALOG(about), GTK_LICENSE_MIT_X11);

    // Credits: the developers, each with a link
    adw_about_dialog_set_developers(ADW_ABOUT_DIALOG(about), (const char **)developers);
    adw_dialog_present(about, GTK_WIDGET(gtk_application_get_active_window(app)));
}

//
//	Preferences, applied to every window as they change
//
static void action_preferences(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    (void)action;
    (void)parameter;
    preferences_show(gtk_application_get_active_window(GTK_APPLICATION(data)), apply_settings_everywhere);
}

// Each window asks about its own unsaved changes as it closes
static void action_quit(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    GList *windows = gtk_application_get_windows(GTK_APPLICATION(data));

    (void)action;
    (void)parameter;

    for (GList *w = windows; w; w = w->next)
        gtk_window_close(GTK_WINDOW(w->data));
}

static const GActionEntry app_actions[] = {
    {"style", 0, "s", "'follow'", action_style, {0}},
    {"show-line-endings", 0, "s", "'mismatched'", action_show_line_endings, {0}},
    {"preferences", action_preferences, 0, 0, 0, {0}},
    {"about", action_about, 0, 0, 0, {0}},
    {"quit", action_quit, 0, 0, 0, {0}},
};

static void on_startup(GApplication *app, gpointer data)
{
    static const struct
    {
        const char *action;
        const char *keys[4];
    } accels[] = {
        {"win.new", {"<Ctrl>n", 0}},
        {"win.new-window", {"<Ctrl><Shift>n", 0}},
        {"win.open", {"<Ctrl>o", 0}},
        {"win.open-folder", {"<Ctrl><Shift>o", 0}},
        {"win.show-folder", {"F9", 0}},
        {"win.show-in-files", {"<Ctrl><Alt>r", 0}},
        {"win.go-to-file", {"<Ctrl>p", 0}},
        {"win.find-in-files", {"<Ctrl><Shift>f", 0}},
        {"win.open-previous", {"<Ctrl><Shift>r", 0}},
        {"win.save", {"<Ctrl>s", 0}},
        {"win.save-as", {"<Ctrl><Shift>s", 0}},
        {"win.find", {"<Ctrl>f", 0}},
        {"win.replace", {"<Ctrl>h", 0}},
        {"win.find-next", {"F3", 0}},
        {"win.find-previous", {"<Ctrl><Shift>g", "<Shift>F3", 0}},
        {"win.go-to-line", {"<Ctrl>g", "<Ctrl>i", 0}},
        {"win.match-case", {"<Alt>c", 0}},
        {"win.whole-word", {"<Alt>w", 0}},
        {"win.close", {"<Ctrl>w", 0}},
        {"app.preferences", {"<Ctrl>comma", 0}},
        {"win.zoom-in", {"<Ctrl>plus", "<Ctrl>equal", "<Ctrl>KP_Add", 0}},
        {"win.zoom-out", {"<Ctrl>minus", "<Ctrl>KP_Subtract", 0}},
        {"win.zoom-reset", {"<Ctrl>0", "<Ctrl>KP_0", 0}},
        {"app.quit", {"<Ctrl>q", 0}},
    };

    GtkCssProvider *css = gtk_css_provider_new();

    (void)data;

    g_action_map_add_action_entries(G_ACTION_MAP(app), app_actions, G_N_ELEMENTS(app_actions), app);

    // the saved style, and the app's CSS: the style switcher and hairlines
    load_settings();
    watch_desktop_font();
    g_action_group_change_action_state(G_ACTION_GROUP(app), "style", g_variant_new_string(settings.style));
    g_simple_action_set_state(G_SIMPLE_ACTION(g_action_map_lookup_action(G_ACTION_MAP(app), "show-line-endings")),
                              g_variant_new_string(settings.show_line_endings ? "always" : "mismatched"));
    apply_style();

    gtk_css_provider_load_from_string(css, app_css);
    gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css),
                                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);

#ifdef GDK_WINDOWING_MACOS
    // on macOS, tighter than GNOME's sizes, over the app's own
    if (GDK_IS_MACOS_DISPLAY(gdk_display_get_default()))
    {
        GtkCssProvider *macos = gtk_css_provider_new();

        gtk_css_provider_load_from_resource(macos, "/net/catch22/Neatpad/macos.css");
        gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(macos),
                                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
        g_object_unref(macos);

        g_type_class_ref(GTK_TYPE_POPOVER);
        g_signal_add_emission_hook(g_signal_lookup("closed", GTK_TYPE_POPOVER), 0, on_popover_closed, 0, 0);
    }
#endif

    for (size_t i = 0; i < G_N_ELEMENTS(accels); i++)
        gtk_application_set_accels_for_action(GTK_APPLICATION(app), accels[i].action, accels[i].keys);
}

//
//	Starting: without files, the document last worked on; with them, those
//	files. Either way, a file's unsaved changes come back as it opens.
//
// The window a file is open in, or 0
GtkWindow *window_of(GtkApplication *app, GFile *file)
{
    for (GList *w = gtk_application_get_windows(app); w; w = w->next)
    {
        Editor *editor = editor_of(w->data);

        if (editor && editor->file && g_file_equal(editor->file, file))
            return GTK_WINDOW(w->data);
    }

    return 0;
}

// A file that's open already has its window brought forward
void present_file(GtkApplication *app, GFile *file)
{
    GtkWindow *window = window_of(app, file);

    gtk_window_present(window ? window : editor_window_new(app, file));
}

// The newest of the unsaved documents and the recent files, and the folder
// last opened
static void open_last(Editor *editor)
{
    GPtrArray     *stores = recovery_list();
    GList         *files  = recent_files();
    RecoveryStore *store  = stores->len ? stores->pdata[0] : 0;
    GtkRecentInfo *recent = files ? files->data : 0;

    if (store && recent && g_date_time_to_unix(gtk_recent_info_get_modified(recent)) > store->time)
        store = 0;

    if (!store || !restore_or_open(editor, store->store))
    {
        if (recent)
        {
            GFile *file = g_file_new_for_uri(gtk_recent_info_get_uri(recent));

            open_file(editor, file);
            g_object_unref(file);
        }
    }

    // and the folder beside it, with Remember Last Folder: this window's folder
    // is the next start's
    editor->keeps_folder = TRUE;

    if (settings.remember_folder && *settings.folder && g_file_test(settings.folder, G_FILE_TEST_IS_DIR))
    {
        GFile *folder = g_file_new_for_path(settings.folder);

        set_folder(editor, folder, settings.show_folder);
        g_object_unref(folder);
    }

    g_list_free_full(files, (GDestroyNotify)gtk_recent_info_unref);
    g_ptr_array_unref(stores);
}

static void on_activate(GApplication *app, gpointer data)
{
    GtkWindow *window = editor_window_new(GTK_APPLICATION(app), 0);

    (void)data;

    if (!started)
        open_last(editor_of(window));

    started = TRUE;
    gtk_window_present(window);
}

static void on_open(GApplication *app, GFile **files, int count, const char *hint, gpointer data)
{
    (void)hint;
    (void)data;

    started = TRUE;

    // a file's window keeps its folder for the next start, as a plain start's
    for (int i = 0; i < count; i++)
    {
        GtkWindow *window;

        present_file(GTK_APPLICATION(app), files[i]);
        window = window_of(GTK_APPLICATION(app), files[i]);

        if (window)
            editor_of(window)->keeps_folder = TRUE;
    }
}

static void on_shutdown(GApplication *app, gpointer data)
{
    (void)app;
    (void)data;

    g_clear_object(&desktop);
    g_clear_pointer(&desktop_font, g_free);
}

int main(int argc, char *argv[])
{
    AdwApplication *app;
    int             status;

    // the name recent files are recorded under
    g_set_application_name("Neatpad");

    // the icon scripts/install-dev-desktop.sh installs, named for the app
    gtk_window_set_default_icon_name(APP_ID);

    app = adw_application_new(APP_ID, G_APPLICATION_HANDLES_OPEN);
    g_signal_connect(app, "startup", G_CALLBACK(on_startup), 0);
    g_signal_connect(app, "activate", G_CALLBACK(on_activate), 0);
    g_signal_connect(app, "open", G_CALLBACK(on_open), 0);
    g_signal_connect(app, "shutdown", G_CALLBACK(on_shutdown), 0);

    status = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
    return status;
}
