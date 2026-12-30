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

// a Mac's control height, rather than libadwaita's 34px: its entries, and what
// the app's own sizes are scaled by; macos-base.css sizes its other controls
// round it
#define MACOS_CONTROL 28
#endif

// Neatpad has started: later starts are a new window
static gboolean started;

#ifdef GDK_WINDOWING_MACOS
// macos.m
gboolean macos_pointer_entered(GdkSurface *surface);

// macOS: once a popover, menus too, has closed and its window gone, the
// window it was over has the pointer again, which GDK isn't told (macos.m):
// once the mouse button is up, if a click closed it
static gboolean pointer_back(gpointer data)
{
    GtkNative  *native  = data;
    GdkSurface *surface = gtk_native_get_surface(native);

    if (surface && !macos_pointer_entered(surface))
        return G_SOURCE_CONTINUE;

    g_object_unref(native);
    return G_SOURCE_REMOVE;
}

static gboolean on_popover_closed(GSignalInvocationHint *hint, guint count, const GValue *values, gpointer data)
{
    GtkWidget *popover = g_value_get_object(&values[0]);
    GtkRoot   *root    = gtk_widget_get_root(popover);

    (void)hint;
    (void)count;
    (void)data;

    if (root)
        g_timeout_add(50, pointer_back, g_object_ref(root));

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

#ifdef __APPLE__
//
//	Keyboard Shortcuts, in place of AdwApplication's: its dialog with the keys
//	written out as <Primary> made <Meta>, as the app's shortcuts are on macOS
//	(set_accels), so they show Command rather than Control
//
static void action_shortcuts(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    GBytes     *ui = g_resources_lookup_data("/net/catch22/Neatpad/shortcuts-dialog.ui", 0, 0);
    GString    *text;
    GtkBuilder *builder;
    gsize       size;

    (void)action;
    (void)parameter;

    if (!ui)
        return;

    text = g_string_new_len(g_bytes_get_data(ui, &size), (gssize)size);
    g_string_replace(text, "&lt;Primary&gt;", "&lt;Meta&gt;", 0);
    builder = gtk_builder_new_from_string(text->str, (gssize)text->len);

    adw_dialog_present(ADW_DIALOG(gtk_builder_get_object(builder, "shortcuts_dialog")),
                       GTK_WIDGET(gtk_application_get_active_window(GTK_APPLICATION(data))));

    g_object_unref(builder);
    g_string_free(text, TRUE);
    g_bytes_unref(ui);
}
#endif

// Each window asks about its own unsaved changes as it closes
static void action_quit(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    // a copy, as a window that closes leaves the application's list
    GList *windows = g_list_copy_deep(gtk_application_get_windows(GTK_APPLICATION(data)), (GCopyFunc)g_object_ref, 0);

    (void)action;
    (void)parameter;

    for (GList *w = windows; w; w = w->next)
        gtk_window_close(GTK_WINDOW(w->data));

    g_list_free_full(windows, g_object_unref);
}

static const GActionEntry app_actions[] = {
    {"style", 0, "s", "'follow'", action_style, {0}},
    {"show-line-endings", 0, "s", "'mismatched'", action_show_line_endings, {0}},
    {"preferences", action_preferences, 0, 0, 0, {0}},
    {"about", action_about, 0, 0, 0, {0}},
    {"quit", action_quit, 0, 0, 0, {0}},
#ifdef __APPLE__
    {"shortcuts", action_shortcuts, 0, 0, 0, {0}}, // replaces AdwApplication's, added before
#endif
};

//
//	An action's keys. GTK's <Primary> is Control on macOS too, where a Mac
//	app's shortcuts take Command, which comes as Meta (PRIMARY)
//
static void set_accels(GtkApplication *app, const char *action, const char *const *keys)
{
#ifdef __APPLE__
    GPtrArray *mac = g_ptr_array_new_with_free_func(g_free);

    for (int i = 0; keys[i]; i++)
    {
        GString *key = g_string_new(keys[i]);

        g_string_replace(key, "<Primary>", PRIMARY, 0);
        g_ptr_array_add(mac, g_string_free(key, FALSE));
    }

    g_ptr_array_add(mac, 0);
    gtk_application_set_accels_for_action(app, action, (const char *const *)mac->pdata);
    g_ptr_array_unref(mac);
#else
    gtk_application_set_accels_for_action(app, action, keys);
#endif
}

static void on_startup(GApplication *app, gpointer data)
{
    static const struct
    {
        const char *action;
        const char *keys[4];
    } accels[] = {
        {"win.new", {"<Primary>n", 0}},
        {"win.new-window", {"<Primary><Shift>n", 0}},
        {"win.open", {"<Primary>o", 0}},
        {"win.open-folder", {"<Primary><Shift>o", 0}},
        {"win.show-folder", {"F9", 0}},
        {"win.show-in-files", {"<Primary><Alt>r", 0}},
        {"win.go-to-file", {"<Primary>p", 0}},
        {"win.find-in-files", {"<Primary><Shift>f", 0}},
        {"win.open-previous", {"<Primary><Shift>r", 0}},
        {"win.save", {"<Primary>s", 0}},
        {"win.save-as", {"<Primary><Shift>s", 0}},
        {"win.find", {"<Primary>f", 0}},
#ifdef __APPLE__
        // Command+H is the Mac's Hide (GTK's, there): Replace is Command+Option+F
        {"win.replace", {"<Primary><Alt>f", 0}},
#else
        {"win.replace", {"<Primary>h", 0}},
#endif
        {"win.find-next", {"F3", 0}},
        {"win.find-previous", {"<Primary><Shift>g", "<Shift>F3", 0}},
        {"win.go-to-line", {"<Primary>g", "<Primary>i", 0}},
        {"win.matching-bracket", {"<Primary>b", 0}},
        {"win.format('toggle-comment')", {"<Primary>slash", 0}},
        {"win.format('indent')", {"<Primary>bracketright", 0}},
        {"win.format('outdent')", {"<Primary>bracketleft", 0}},
        {"win.format('tidy-whitespace')", {"<Primary><Alt>w", 0}},
        {"win.format('align')", {"<Primary><Alt>a", 0}},
        {"win.format('align-left')", {"<Primary><Alt>bracketleft", 0}},
        {"win.format('align-right')", {"<Primary><Alt>bracketright", 0}},
        {"win.format('move-up')", {"<Alt>Up", 0}},
        {"win.format('move-down')", {"<Alt>Down", 0}},
        {"win.format('duplicate')", {"<Primary><Shift>d", 0}},
        {"win.match-case", {"<Alt>c", 0}},
        {"win.whole-word", {"<Alt>w", 0}},
        {"win.regex", {"<Alt>r", 0}},
        {"win.close", {"<Primary>w", 0}},
        {"app.preferences", {"<Primary>comma", 0}},
        {"app.shortcuts", {"<Primary>question", 0}},
        {"win.zoom-in", {"<Primary>plus", "<Primary>equal", "<Primary>KP_Add", 0}},
        {"win.zoom-out", {"<Primary>minus", "<Primary>KP_Subtract", 0}},
        {"win.zoom-reset", {"<Primary>0", "<Primary>KP_0", 0}},
        {"app.quit", {"<Primary>q", 0}},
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

    // the app's own widgets' sizes, scaled to the platform's controls:
    // libadwaita's 34px, or a Mac's (MACOS_CONTROL)
    {
        GtkCssProvider *sizes   = gtk_css_provider_new();
        int             control = 34;
        char           *text;

#ifdef GDK_WINDOWING_MACOS
        if (GDK_IS_MACOS_DISPLAY(gdk_display_get_default()))
            control = MACOS_CONTROL;
#endif

        text = app_sizes_css(control);
        gtk_css_provider_load_from_string(sizes, text);
        gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(sizes),
                                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
        g_free(text);
        g_object_unref(sizes);
    }

#ifdef GDK_WINDOWING_MACOS
    // on macOS, tighter than GNOME's sizes: libadwaita's controls at a Mac's
    // sizes, under the app's own CSS, then the app's widgets, over it
    if (GDK_IS_MACOS_DISPLAY(gdk_display_get_default()))
    {
        GtkCssProvider *base  = gtk_css_provider_new();
        GtkCssProvider *macos = gtk_css_provider_new();

        GtkCssProvider *entries = gtk_css_provider_new();
        char           *rule    = g_strdup_printf("entry, spinbutton { min-height: %dpx; }", MACOS_CONTROL);

        gtk_css_provider_load_from_resource(base, "/net/catch22/Neatpad/macos-base.css");
        gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(base),
                                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION - 1);
        g_object_unref(base);

        // the entries, as high as the controls the app's sizes are scaled by
        gtk_css_provider_load_from_string(entries, rule);
        gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(entries),
                                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION - 1);
        g_free(rule);
        g_object_unref(entries);

        gtk_css_provider_load_from_resource(macos, "/net/catch22/Neatpad/macos.css");
        gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(macos),
                                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
        g_object_unref(macos);

        g_type_class_ref(GTK_TYPE_POPOVER);
        g_signal_add_emission_hook(g_signal_lookup("closed", GTK_TYPE_POPOVER), 0, on_popover_closed, 0, 0);
    }
#endif

    for (size_t i = 0; i < G_N_ELEMENTS(accels); i++)
        set_accels(GTK_APPLICATION(app), accels[i].action, accels[i].keys);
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
