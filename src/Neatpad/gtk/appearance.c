// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		appearance.c
//
//	PURPOSE:	How the text looks: the light or dark style, the palette, the
//				folder panel's colours, the application's CSS, and GNOME's
//				monospace font
//
#include "editor.h"

// GNOME's monospace font, as the settings portal or GNOME's own settings give
// it: 0 where neither does
char      *desktop_font;
GSettings *desktop;

// The style setting, as libadwaita's colour scheme
void apply_style(void)
{
    AdwColorScheme scheme = ADW_COLOR_SCHEME_DEFAULT;

    if (g_str_equal(settings.style, "light"))
        scheme = ADW_COLOR_SCHEME_FORCE_LIGHT;
    else if (g_str_equal(settings.style, "dark"))
        scheme = ADW_COLOR_SCHEME_FORCE_DARK;

    adw_style_manager_set_color_scheme(adw_style_manager_get_default(), scheme);
}

// The folder panel: its background the window's, as the header bar and status
// bar are (the toolbar view's bars are flat), unless the palette gives a
// sidebar colour; its icons the palette's sidebar-icon colour, or the line
// numbers', and its text halfway from the line numbers' colour, made brighter
// (on a dark background) or deeper (on a light one), to the text's, unless the
// palette gives a sidebar-text colour; the icons of the folders the window's
// file is in the palette's sidebar-icon-active colour, or the text's. And
// the window round the text, if the palette gives window and window-text. The
// palette is every window's, so one style serves them all.
static void style_folder_panel(Editor *editor)
{
    static GtkCssProvider *css;
    GdkRGBA                background;
    GdkRGBA                foreground;
    GdkRGBA                numbers;
    GdkRGBA                given;
    char                  *fore;
    char                  *icons;
    char                  *active;
    char                  *panel;
    char                  *text;
    char                  *rules;
    GString               *chrome = g_string_new(0);
    gboolean               dark;

    if (!css)
    {
        css = gtk_css_provider_new();
        gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css),
                                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }

    neatpad_text_view_get_colour(editor->view, TXC_BACKGROUND, &background);
    neatpad_text_view_get_colour(editor->view, TXC_FOREGROUND, &foreground);
    neatpad_text_view_get_colour(editor->view, TXC_LINENUMBERTEXT, &numbers);
    fore = gdk_rgba_to_string(&foreground);

    if (neatpad_text_view_get_window_colour(editor->view, "sidebar-icon", &given))
        icons = gdk_rgba_to_string(&given);
    else
        icons = gdk_rgba_to_string(&numbers);

    // brighter on a dark background, deeper on a light one: lightness only
    dark = 0.2126 * background.red + 0.7152 * background.green + 0.0722 * background.blue < 0.5;

    if (neatpad_text_view_get_window_colour(editor->view, "sidebar", &given))
        panel = gdk_rgba_to_string(&given);
    else
        panel = g_strdup("@window_bg_color");

    if (neatpad_text_view_get_window_colour(editor->view, "sidebar-text", &given))
        text = gdk_rgba_to_string(&given);
    else
    {
        char *shown = gdk_rgba_to_string(&numbers);

        text = g_strdup_printf("mix(shade(%s, %s), %s, 0.5)", shown, dark ? "1.35" : "0.7", fore);
        g_free(shown);
    }

    if (neatpad_text_view_get_window_colour(editor->view, "sidebar-icon-active", &given))
        active = gdk_rgba_to_string(&given);
    else
        active = g_strdup(text);

    // the window round the text, where the palette gives its colours: the
    // header bar and the bars below the text, by libadwaita's own colours (1.6
    // on), which the folder panel's background follows unless it has its own
    if (neatpad_text_view_get_window_colour(editor->view, "window", &given))
    {
        char *colour = gdk_rgba_to_string(&given);

        g_string_append_printf(chrome, "--window-bg-color: %s; --headerbar-bg-color: %s;"
                               " --headerbar-backdrop-color: %s;", colour, colour, colour);
        g_free(colour);
    }

    if (neatpad_text_view_get_window_colour(editor->view, "window-text", &given))
    {
        char *colour = gdk_rgba_to_string(&given);

        g_string_append_printf(chrome, "--window-fg-color: %s; --headerbar-fg-color: %s;", colour, colour);
        g_free(colour);
    }

    rules = g_strdup_printf("window.neatpad-window { %s }"
                            ".neatpad-folder { background-color: %s; color: %s; }"
                            ".neatpad-folder listview image { color: %s; }"
                            ".neatpad-folder listview .on-path image { color: %s; }",
                            chrome->str, panel, text, icons, active);
    g_string_free(chrome, TRUE);

    gtk_css_provider_load_from_string(css, rules);

    g_free(rules);
    g_free(active);
    g_free(text);
    g_free(panel);
    g_free(icons);
    g_free(fore);
}

// The accent colour where libadwaita has one (1.6): gdk_rgba_free it
static GdkRGBA *accent_colour(void)
{
#if ADW_CHECK_VERSION(1, 6, 0)
    return adw_style_manager_get_accent_color_rgba(adw_style_manager_get_default());
#else
    return 0;
#endif
}

// The text's colours are the palette's, which follow the style: light or dark,
// and the accent colour. While the palette editor is open, they're its.
void apply_scheme(Editor *editor)
{
    GdkRGBA *accent;

    if (editor->palette_editor)
    {
        palette_editor_refresh(editor);
        return;
    }

    accent = accent_colour();
    palette_apply(settings.palette, editor->view, adw_style_manager_get_dark(adw_style_manager_get_default()), accent);
    style_folder_panel(editor);

    if (accent)
        gdk_rgba_free(accent);
}

void preview_palette(Editor *editor, const char *text, gboolean dark)
{
    GdkRGBA *accent = accent_colour();

    neatpad_text_view_set_palette(editor->view, text, dark, accent);
    style_folder_panel(editor);

    if (accent)
        gdk_rgba_free(accent);
}

void on_style_changed(GObject *manager, GParamSpec *spec, gpointer window)
{
    (void)manager;
    (void)spec;
    apply_scheme(editor_of(window));
}

//
//	The style switcher: follow the system, light or dark, as round swatches,
//	as GNOME Text Editor has them. Each is a radio button on app.style.
//
const char app_css[] = ".style-switcher { margin: 6px 0; }"
                                ".style-switcher button { min-width: 40px; min-height: 40px; padding: 0;"
                                "  border-radius: 9999px; border: 1px solid alpha(black, 0.15); box-shadow: none; }"
                                ".style-switcher button.follow {"
                                "  background: linear-gradient(-45deg, #1d1d20 49.99%, #ffffff 50%); }"
                                ".style-switcher button.light { background: #ffffff; }"
                                ".style-switcher button.dark { background: #1d1d20; }"
                                ".style-switcher button:checked {"
                                "  outline: 2px solid @accent_bg_color; outline-offset: 2px; }"
                                // hairlines above and below the text and the folder panel, and
                                // above the status bar when a bar is open above it, all the same
                                // colour: the toolbar view's flat bars draw none
                                ".neatpad-text, .neatpad-folder, .palette-editor {"
                                "  border-top: 1px solid alpha(@window_fg_color, 0.15);"
                                "  border-bottom: 1px solid alpha(@window_fg_color, 0.15); }"
                                ".palette-editor { padding: 12px; }"
                                // the folder panel's name, in a slim row
                                ".neatpad-folder-header { padding: 2px 4px 2px 12px; }"
                                // its menu: there while the pointer is over the row, or it's open
                                // or focused
                                ".neatpad-folder-header menubutton > button { opacity: 0; }"
                                ".neatpad-folder-header:hover menubutton > button,"
                                ".neatpad-folder-header menubutton > button:checked,"
                                ".neatpad-folder-header menubutton > button:focus-visible { opacity: 1; }"
                                ".neatpad-folder listview { background: none; color: inherit; }"
                                // rows, the highlight too, end short of the overlay scrollbar
                                ".neatpad-folder .navigation-sidebar > row { margin-right: 12px; }"
                                // icons centred on the text's capitals, not its descenders
                                ".neatpad-folder listview image { margin-top: -1px; margin-bottom: 1px; }"
                                // Find in Files' matches, in the tree's place
                                ".neatpad-folder .neatpad-results list { background: none; color: inherit; }"
                                ".neatpad-results .summary { padding: 6px 12px; }"
                                ".neatpad-results .file-row { margin-top: 6px; }"
                                ".neatpad-results .ignored-heading { margin-top: 12px; }"
                                ".neatpad-results .ignored, .neatpad-goto .ignored { opacity: 0.6; }"
                                // a row's menu button: there while the pointer is over it, or
                                // it's the window's file (touch has no hover). It's no taller
                                // than the text, and over it only it is highlighted, not the
                                // row as well (menu-hover).
                                ".neatpad-folder .row-menu { min-height: 0; min-width: 0; padding: 1px 4px;"
                                "  margin: 0 -4px 0 0; opacity: 0; }"
                                ".neatpad-folder row:hover .row-menu, .neatpad-folder row:selected .row-menu {"
                                "  opacity: 1; }"
                                ".neatpad-folder listview > row.menu-hover:hover { background-color: transparent; }"
                                ".neatpad-folder listview > row.menu-hover:selected:hover {"
                                "  background-color: alpha(currentColor, 0.1); }"
                                ".neatpad-status.below-bar { border-top: 1px solid alpha(@window_fg_color, 0.15); }"
                                // the folder panel's button, as small as the text beside it, so
                                // the bar is no taller with it
                                ".neatpad-status .folder-toggle { min-height: 0; min-width: 0; padding: 2px 4px;"
                                "  margin: -3px -6px -3px -6px; }"
                                // the line endings' and the encoding's menus: buttons only
                                // as the pointer is over them, in the panes' font, not bold
                                ".neatpad-status .pane-menu > button { min-height: 0; min-width: 0; padding: 2px 6px;"
                                "  margin: -3px -6px; font-weight: normal; }"
                                // its icon dimmed as the panes' text is (dim-label's opacity)
                                ".neatpad-status .folder-toggle > image { opacity: 0.55; }"
                                ".zoom-row > button:not(.circular) { min-width: 64px; }"
                                ".recent-files { min-width: 300px; }"
                                // the document's information: the folder under the name isn't
                                // bold, as the button's label would be
                                ".info-heading .dim-label { font-weight: normal; }"
                                // the search options' button, while one is on
                                ".search-options.options-on > button { color: @accent_color; }"
                                // a search that's a regular expression: its .* icon
                                "entry.regex > image:first-child { color: @accent_color; }"
                                // the encodings' separators, as a menu's between its sections
                                ".info-encodings popover listview > header { padding: 0; min-height: 0; }"
                                ".info-encodings popover listview > header > separator { margin: 6px 0; }"
                                // the banner in the warning colour, as Text Editor's info bar,
                                // paler in the background, as libadwaita's banner is
                                ".neatpad-banner > box {"
                                "  background-color: mix(@window_bg_color, @warning_bg_color, 0.3);"
                                "  padding: 4px 6px 4px 12px; }"
                                ".neatpad-banner > box:backdrop {"
                                "  background-color: mix(@window_bg_color, @warning_bg_color, 0.15); }";

//
//	The app's own widgets' sizes, tuned on GNOME (as Text Editor's) beside
//	libadwaita's 34px controls, as CSS for a platform whose controls are
//	`control` px high: GNOME's sizes scaled by its controls over GNOME's, so
//	the bars keep their proportions. macOS's controls are macos-base.css's.
//
char *app_sizes_css(int control)
{
    double scale  = control / 34.0;
    int    row    = (int)(38 * scale + 0.5); // the bars' controls and the banner: GNOME's 34 + 4
    int    pad    = (int)(5 * scale + 0.5);  // a button's padding above and below
    int    group  = 3;                       // a toggle group's padding: libadwaita's, everywhere
    int    status = (int)(10 * scale + 0.5);
    int    above  = (int)(5 * scale + 0.5);  // the find and go-to bars, above their controls
    int    below  = (int)(7 * scale + 0.5);  // and below

    return g_strdup_printf(
        // the status bar's padding, and the space between its panes
        ".neatpad-status { padding: %dpx %dpx; border-spacing: %dpx; }"
        // the find and go-to bars' padding round their controls
        ".neatpad-bar > revealer > box { padding: %dpx 12px %dpx 12px; }"
        // the find and go-to bars roomier than the platform's controls: the
        // entries, and the buttons and the highlight/filter group as tall as
        // them; not the close button, which is round
        ".neatpad-bar entry { min-height: %dpx; }"
        ".neatpad-bar button:not(.close) { min-height: %dpx; padding-top: %dpx; padding-bottom: %dpx; }"
        // icons square: buttons (the options' cog too) and toggles as wide as tall
        ".neatpad-bar button.image-button:not(.close) {"
        "  min-width: %dpx; padding-left: %dpx; padding-right: %dpx; }"
        ".neatpad-bar toggle-group > toggle { min-height: %dpx; min-width: %dpx; }"
        ".neatpad-banner > box { min-height: %dpx; }"
        // the recent files' rows, round their name and folder
        ".recent-files row { padding: %dpx %dpx %dpx %dpx; }",
        status, 2 * status, (int)(18 * scale + 0.5), above, below, row, row - 2 * pad, pad, pad, row - 2 * pad, pad,
        pad, row - 2 * group, row - 2 * group, row,
        (int)(4 * scale + 0.5), (int)(4 * scale + 0.5), (int)(4 * scale + 0.5), (int)(10 * scale + 0.5));
}

GtkWidget *style_switcher(void)
{
    static const struct
    {
        const char *name;
        const char *tooltip;
    } styles[] = {
        {"follow", "Follow System Style"},
        {"light", "Light Style"},
        {"dark", "Dark Style"},
    };

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 18);

    gtk_widget_set_halign(box, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(box, "style-switcher");

    for (size_t i = 0; i < G_N_ELEMENTS(styles); i++)
    {
        GtkWidget *button = gtk_toggle_button_new();
        char      *action = g_strdup_printf("app.style::%s", styles[i].name);

        gtk_widget_add_css_class(button, styles[i].name);
        gtk_widget_set_tooltip_text(button, styles[i].tooltip);
        gtk_actionable_set_detailed_action_name(GTK_ACTIONABLE(button), action);
        gtk_box_append(GTK_BOX(box), button);
        g_free(action);
    }

    return box;
}

//
//	GNOME's monospace font, which Use System Font follows as it changes. The
//	settings portal gives the desktop's, also in a sandbox, where GNOME's own
//	settings are the sandbox's; without a portal they're read directly.
//
#define PORTAL_NAME      "org.freedesktop.portal.Desktop"

#define PORTAL_PATH      "/org/freedesktop/portal/desktop"

#define PORTAL_SETTINGS  "org.freedesktop.portal.Settings"

#define DESKTOP_SCHEMA   "org.gnome.desktop.interface"

#define DESKTOP_FONT_KEY "monospace-font-name"

static void set_desktop_font(const char *font)
{
    if (g_strcmp0(font, desktop_font) == 0)
        return;

    g_free(desktop_font);
    desktop_font = g_strdup(font);
    apply_settings_everywhere();
}

// The string in a value, under the variants older portals wrap round it
static const char *portal_string(GVariant *value)
{
    while (value && g_variant_is_of_type(value, G_VARIANT_TYPE_VARIANT))
    {
        GVariant *inner = g_variant_get_variant(value);

        g_variant_unref(inner); // still held by value
        value = inner;
    }

    return value && g_variant_is_of_type(value, G_VARIANT_TYPE_STRING) ? g_variant_get_string(value, 0) : 0;
}

static void on_portal_setting(GDBusConnection *bus, const char *sender, const char *path, const char *iface,
                              const char *signal, GVariant *parameters, gpointer data)
{
    const char *ns;
    const char *key;
    GVariant   *value;

    (void)bus;
    (void)sender;
    (void)path;
    (void)iface;
    (void)signal;
    (void)data;

    g_variant_get(parameters, "(&s&sv)", &ns, &key, &value);

    if (g_str_equal(ns, DESKTOP_SCHEMA) && g_str_equal(key, DESKTOP_FONT_KEY) && portal_string(value))
        set_desktop_font(portal_string(value));

    g_variant_unref(value);
}

// The font from the portal, ReadOne's or, before version 2, Read's: false
// where there's no portal or it doesn't have it
static gboolean read_portal_font(GDBusConnection *bus)
{
    static const char *const methods[] = {"ReadOne", "Read"};

    for (size_t i = 0; i < G_N_ELEMENTS(methods); i++)
    {
        GVariant *reply = g_dbus_connection_call_sync(bus, PORTAL_NAME, PORTAL_PATH, PORTAL_SETTINGS, methods[i],
                                                      g_variant_new("(ss)", DESKTOP_SCHEMA, DESKTOP_FONT_KEY),
                                                      G_VARIANT_TYPE("(v)"), G_DBUS_CALL_FLAGS_NONE, 2000, 0, 0);
        GVariant *value;

        if (!reply)
            continue;

        g_variant_get(reply, "(v)", &value);

        if (portal_string(value))
        {
            g_free(desktop_font);
            desktop_font = g_strdup(portal_string(value));
        }

        g_variant_unref(value);
        g_variant_unref(reply);
        return desktop_font != 0;
    }

    return FALSE;
}

static void on_desktop_font(GSettings *changed, const char *key, gpointer data)
{
    char *font = g_settings_get_string(changed, key);

    (void)data;
    set_desktop_font(font);
    g_free(font);
}

void watch_desktop_font(void)
{
    GDBusConnection       *bus    = g_bus_get_sync(G_BUS_TYPE_SESSION, 0, 0);
    GSettingsSchemaSource *source = g_settings_schema_source_get_default();
    GSettingsSchema       *schema;

    if (bus && read_portal_font(bus))
    {
        g_dbus_connection_signal_subscribe(bus, PORTAL_NAME, PORTAL_SETTINGS, "SettingChanged", PORTAL_PATH, 0,
                                           G_DBUS_SIGNAL_FLAGS_NONE, on_portal_setting, 0, 0);
        g_object_unref(bus);
        return;
    }

    if (bus)
        g_object_unref(bus);

    schema = source ? g_settings_schema_source_lookup(source, DESKTOP_SCHEMA, TRUE) : 0;

    if (schema && g_settings_schema_has_key(schema, DESKTOP_FONT_KEY))
    {
        desktop      = g_settings_new(DESKTOP_SCHEMA);
        desktop_font = g_settings_get_string(desktop, DESKTOP_FONT_KEY);
        g_signal_connect(desktop, "changed::" DESKTOP_FONT_KEY, G_CALLBACK(on_desktop_font), 0);
    }

    if (schema)
        g_settings_schema_unref(schema);
}

// app.style: follow the system, light or dark
void action_style(GSimpleAction *action, GVariant *state, gpointer data)
{
    (void)data;

    g_simple_action_set_state(action, state);
    g_free(settings.style);
    settings.style = g_variant_dup_string(state, 0);
    apply_style();
    save_settings();
}
