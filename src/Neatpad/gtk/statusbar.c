// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		statusbar.c
//
//	PURPOSE:	The status bar, as Win32 Neatpad's: the caret, the document's
//				size, the index, the zoom, the line endings and the encoding
//
#include "editor.h"

//
//	The status bar, as Win32 Neatpad's: the caret's line and column, counted
//	from 1; the document's size, or the selection's; indexing; the zoom; the
//	line endings; and the encoding
//
static const char *line_format_name(guint format)
{
    switch (format)
    {
    case TXL_LF:
        return "UNIX (LF)";

    case TXL_CR:
        return "Mac (CR)";

    case TXL_CRLF:
        return "Windows (CRLF)";

    case TXL_ALL:
        return "ALL";

    default:
        return "?";
    }
}

// 1,234 KB to a decimal place, or bytes, as Win32's FormatByteSize
void format_byte_size(char *text, size_t length, guint64 bytes)
{
    static const struct
    {
        guint64     unit;
        const char *suffix;
    } units[] = {{1024ULL * 1024 * 1024, "GB"}, {1024 * 1024, "MB"}, {1024, "KB"}};

    for (size_t i = 0; i < G_N_ELEMENTS(units); i++)
    {
        guint64 whole = bytes / units[i].unit;
        guint64 tenth = ((bytes % units[i].unit) * 10 + units[i].unit / 2) / units[i].unit;

        if (whole == 0)
            continue;

        if (tenth == 10)
        {
            whole++;
            tenth = 0;
        }

        g_snprintf(text, length, "%" G_GUINT64_FORMAT ".%" G_GUINT64_FORMAT " %s", whole, tenth, units[i].suffix);
        return;
    }

    g_snprintf(text, length, "%" G_GUINT64_FORMAT " bytes", bytes);
}

// A count with the locale's thousands separator: 1,234,567
void format_count(char *text, size_t length, guint64 count)
{
    snprintf(text, length, "%'" G_GUINT64_FORMAT, count);
}

static void update_doc_stats(Editor *editor)
{
    NeatpadDocStats stats;
    guint           format = neatpad_text_view_get_line_format(editor->view);
    char            text[128];
    char            size[32];
    char            count[32];
    char            selected[32];

    if (!neatpad_text_view_get_doc_stats(editor->view, &stats))
    {
        gtk_label_set_text(editor->doc_stats, "");
        gtk_label_set_text(editor->line_format, line_format_name(format));
        return;
    }

    // edits and further line counting can turn up line endings of another kind
    g_snprintf(text, sizeof(text), "%s%s", line_format_name(format),
               (stats.line_endings_seen & ~format) ? ", mixed" : "");
    gtk_label_set_text(editor->line_format, text);

    // with a selection, how much of the document it covers; characters once
    // the file's counted, bytes until then
    if (stats.selected_bytes != 0 && stats.chars_known)
    {
        format_count(selected, sizeof(selected), stats.selected_chars);
        format_count(count, sizeof(count), stats.chars);
        g_snprintf(text, sizeof(text), "Selected %s of %s %s", selected, count,
                   stats.chars == 1 ? "character" : "characters");
    }
    else if (stats.selected_bytes != 0)
    {
        format_count(selected, sizeof(selected), stats.selected_bytes);
        g_snprintf(text, sizeof(text), "Selected %s %s", selected, stats.selected_bytes == 1 ? "byte" : "bytes");
    }
    else if (stats.chars_known)
    {
        format_byte_size(size, sizeof(size), stats.bytes);
        format_count(count, sizeof(count), stats.chars);
        g_snprintf(text, sizeof(text), "%s (%s %s)", size, count, stats.chars == 1 ? "character" : "characters");
    }
    else
    {
        format_byte_size(text, sizeof(text), stats.bytes);
    }

    gtk_label_set_text(editor->doc_stats, text);
}

// A link to start indexing, its progress as a link to stop it, or nothing
// once the whole file is indexed
static void update_index(Editor *editor)
{
    guint    percent;
    gboolean indexing;
    char     markup[64] = "";

    neatpad_text_view_get_index_info(editor->view, &percent, &indexing, 0);

    if (indexing)
        g_snprintf(markup, sizeof(markup), "<a href=\"index\">Indexing %u%%</a>", percent);
    else if (percent < 100)
        g_strlcpy(markup, "<a href=\"index\">Index file</a>", sizeof(markup));

    gtk_label_set_markup(editor->index, markup);
    gtk_widget_set_visible(GTK_WIDGET(editor->index), *markup != 0);
}

void update_status(Editor *editor)
{
    guint64  line;
    guint64  column;
    gboolean known;
    char     text[96];

    neatpad_text_view_get_cursor(editor->view, &line, &column, &known);

    if (known)
        g_snprintf(text, sizeof(text), "Ln %" G_GUINT64_FORMAT ", Col %" G_GUINT64_FORMAT, line + 1, column + 1);
    else
        g_snprintf(text, sizeof(text), "Ln ---, Col %" G_GUINT64_FORMAT, column + 1);

    gtk_label_set_text(editor->position, text);
    update_doc_stats(editor);
    update_index(editor);

    g_snprintf(text, sizeof(text), "%d%%", editor->zoom);
    gtk_label_set_text(editor->zoom_pane, text);
    gtk_widget_set_visible(GTK_WIDGET(editor->zoom_pane), editor->zoom != 100);
    gtk_button_set_label(GTK_BUTTON(editor->zoom_reset), text);
    gtk_label_set_text(editor->encoding, neatpad_text_view_get_encoding(editor->view));
    update_encoding_state(editor);
    update_info(editor);
}

static gboolean toggle_indexing(gpointer data)
{
    Editor  *editor = data;
    gboolean indexing;

    editor->index_idle = 0;
    neatpad_text_view_get_index_info(editor->view, 0, &indexing, 0);
    neatpad_text_view_index_file(editor->view, !indexing);
    update_status(editor);
    return G_SOURCE_REMOVE;
}

//
//	The status bar's and the information's index links. A label calls this
//	from its click gesture. Changing its links replaces
//	its controllers, which mustn't happen while they're running, so the link
//	is followed once the click is done.
//
gboolean on_index_link(GtkLabel *label, const char *uri, gpointer data)
{
    Editor *editor = data;

    (void)label;
    (void)uri;

    if (editor->index_idle == 0)
        editor->index_idle = g_idle_add(toggle_indexing, editor);

    return TRUE;
}

// Line endings made one kind, in the selection or the whole document, as
// Win32's View > Line Endings: "normalize" (the document's own), "crlf", "lf"
// or "cr". A very large document is too slow to convert in place.
#define CONVERT_IN_PLACE_LIMIT (64 * 1024 * 1024)

void action_convert_line_endings(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    Editor         *editor = data;
    const char     *to     = g_variant_get_string(parameter, 0);
    guint           format = g_str_equal(to, "crlf") ? TXL_CRLF
                             : g_str_equal(to, "lf") ? TXL_LF
                             : g_str_equal(to, "cr") ? TXL_CR
                                                     : 0;
    NeatpadDocStats stats;

    (void)action;

    if (!neatpad_text_view_get_doc_stats(editor->view, &stats))
        return;

    if ((stats.selected_bytes ? stats.selected_bytes : stats.bytes) > CONVERT_IN_PLACE_LIMIT)
        toast(editor, "This file is too large to convert its line endings here");
    else if (!neatpad_text_view_convert_line_endings(editor->view, format))
        toast(editor, "This file is read-only");
}

//
//	Zoom, as Win32 Neatpad's: the font in 10% steps, from 10% to 500%
//
#define ZOOM_STEP 10

#define ZOOM_MIN  10

#define ZOOM_MAX  500

static void set_zoom(Editor *editor, int zoom)
{
    zoom = CLAMP(zoom, ZOOM_MIN, ZOOM_MAX);

    if (zoom != editor->zoom)
    {
        editor->zoom = zoom;
        apply_settings(editor);
        update_status(editor);
    }
}

// Ctrl and the wheel: a step a notch, a fine-grained wheel's turns added up
gboolean on_zoom_scroll(GtkEventControllerScroll *controller, double dx, double dy, gpointer data)
{
    Editor *editor = data;
    int     steps;

    (void)dx;

    if (!(gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(controller)) & PRIMARY_MASK))
        return FALSE;

    editor->zoom_rest -= dy;
    steps = (int)editor->zoom_rest;
    editor->zoom_rest -= steps;

    if (steps)
        set_zoom(editor, editor->zoom + steps * ZOOM_STEP);

    return TRUE;
}

void action_zoom_in(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    Editor *editor = data;

    (void)action;
    (void)parameter;
    set_zoom(editor, editor->zoom + ZOOM_STEP);
}

void action_zoom_out(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    Editor *editor = data;

    (void)action;
    (void)parameter;
    set_zoom(editor, editor->zoom - ZOOM_STEP);
}

void action_zoom_reset(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    (void)action;
    (void)parameter;
    set_zoom(data, 100);
}

// Line endings: converted, or shown. The line endings pane's menu, and the
// main menu's.
GMenuModel *line_endings_menu(void)
{
    GMenu *menu    = g_menu_new();
    GMenu *convert = g_menu_new();
    GMenu *show    = g_menu_new();

    g_menu_append(convert, "_Normalize", "win.convert-line-endings::normalize");
    g_menu_append(convert, "Convert to _Windows (CRLF)", "win.convert-line-endings::crlf");
    g_menu_append(convert, "Convert to _Unix (LF)", "win.convert-line-endings::lf");
    g_menu_append(convert, "Convert to _Mac (CR)", "win.convert-line-endings::cr");
    g_menu_append(show, "_Always Show", "app.show-line-endings::always");
    g_menu_append(show, "Only _Mismatched", "app.show-line-endings::mismatched");
    g_menu_append_section(menu, 0, G_MENU_MODEL(convert));
    g_menu_append_section(menu, 0, G_MENU_MODEL(show));

    g_object_unref(convert);
    g_object_unref(show);
    return G_MENU_MODEL(menu);
}

// Zoom out, the zoom (to reset it) and zoom in, as Text Editor's menu has them
GtkWidget *zoom_row(Editor *editor)
{
    GtkWidget *box  = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *out  = gtk_button_new_from_icon_name("list-remove-symbolic");
    GtkWidget *in   = gtk_button_new_from_icon_name("list-add-symbolic");
    GtkWidget *zoom = gtk_button_new_with_label("100%");

    gtk_widget_set_halign(box, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(box, "zoom-row");
    gtk_widget_add_css_class(out, "flat");
    gtk_widget_add_css_class(out, "circular");
    gtk_widget_add_css_class(in, "flat");
    gtk_widget_add_css_class(in, "circular");
    gtk_widget_add_css_class(zoom, "flat");
    gtk_widget_set_tooltip_text(out, "Zoom Out");
    gtk_widget_set_tooltip_text(in, "Zoom In");
    gtk_widget_set_tooltip_text(zoom, "Reset Zoom");
    gtk_actionable_set_action_name(GTK_ACTIONABLE(out), "win.zoom-out");
    gtk_actionable_set_action_name(GTK_ACTIONABLE(in), "win.zoom-in");
    gtk_actionable_set_action_name(GTK_ACTIONABLE(zoom), "win.zoom-reset");

    gtk_box_append(GTK_BOX(box), out);
    gtk_box_append(GTK_BOX(box), zoom);
    gtk_box_append(GTK_BOX(box), in);

    editor->zoom_reset = zoom;
    return box;
}

// A status bar pane: dim text, as GNOME's status lines are
static GtkLabel *pane(GtkWidget *box)
{
    GtkWidget *label = gtk_label_new("");

    gtk_widget_add_css_class(label, "dim-label");
    gtk_box_append(GTK_BOX(box), label);
    return GTK_LABEL(label);
}

// A pane that's a menu's button: the line endings' and the encoding's
static GtkLabel *pane_menu(GtkWidget *box, GMenuModel *model, const char *tooltip)
{
    GtkWidget *label  = gtk_label_new("");
    GtkWidget *button = gtk_menu_button_new();

    gtk_widget_add_css_class(label, "dim-label");
    gtk_menu_button_set_child(GTK_MENU_BUTTON(button), label);
    gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(button), model);
    gtk_menu_button_set_direction(GTK_MENU_BUTTON(button), GTK_ARROW_UP);
    gtk_widget_set_tooltip_text(button, tooltip);
    gtk_widget_add_css_class(button, "flat");
    gtk_widget_add_css_class(button, "pane-menu");
    gtk_box_append(GTK_BOX(box), button);

    g_object_unref(model);
    return GTK_LABEL(label);
}

// The panes in Win32 Neatpad's order: the caret and the document's size on
// the left, the rest on the right
// The zoom pane, clicked: back to 100%
static void on_zoom_pane_clicked(GtkGestureClick *gesture, int presses, double x, double y, gpointer data)
{
    Editor *editor = data;

    (void)gesture;
    (void)presses;
    (void)x;
    (void)y;
    gtk_widget_activate_action(GTK_WIDGET(editor->window), "win.zoom-reset", 0);
}

GtkWidget *status_bar(Editor *editor)
{
    GtkWidget  *box   = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0); // spaced by CSS (app_sizes_css)
    GtkGesture *click = gtk_gesture_click_new();

    gtk_widget_add_css_class(box, "neatpad-status");

    // the folder panel's button, first, below the panel; hidden until there's
    // a folder
    editor->folder_button = gtk_toggle_button_new();
    gtk_button_set_icon_name(GTK_BUTTON(editor->folder_button), "sidebar-show-symbolic");
    gtk_actionable_set_action_name(GTK_ACTIONABLE(editor->folder_button), "win.show-folder");
    gtk_widget_set_tooltip_text(editor->folder_button, "Show Folder (F9)");
    gtk_widget_add_css_class(editor->folder_button, "flat");
    gtk_widget_add_css_class(editor->folder_button, "folder-toggle");
    gtk_widget_set_visible(editor->folder_button, FALSE);
    gtk_box_append(GTK_BOX(box), editor->folder_button);

    editor->position  = pane(box);
    editor->doc_stats = pane(box);
    gtk_widget_set_hexpand(GTK_WIDGET(editor->doc_stats), TRUE);
    gtk_label_set_xalign(editor->doc_stats, 0);

    // the index link isn't dimmed: it's a link
    editor->index = pane(box);
    gtk_widget_remove_css_class(GTK_WIDGET(editor->index), "dim-label");
    g_signal_connect(editor->index, "activate-link", G_CALLBACK(on_index_link), editor);

    // the zoom shows only while it isn't 100%, as a browser's does
    editor->zoom_pane   = pane(box);
    editor->line_format = pane_menu(box, line_endings_menu(), "Line Endings");
    editor->encoding    = pane_menu(box, encoding_menu(), "Encoding");

    gtk_widget_set_tooltip_text(GTK_WIDGET(editor->zoom_pane), "Reset Zoom");
    gtk_widget_set_cursor_from_name(GTK_WIDGET(editor->zoom_pane), "pointer");
    gtk_widget_add_controller(GTK_WIDGET(editor->zoom_pane), GTK_EVENT_CONTROLLER(click));
    g_signal_connect(click, "released", G_CALLBACK(on_zoom_pane_clicked), editor);
    return box;
}

// app.show-line-endings: "always", or "mismatched" (those that aren't the
// document's own)
void action_show_line_endings(GSimpleAction *action, GVariant *state, gpointer data)
{
    (void)data;

    g_simple_action_set_state(action, state);
    settings.show_line_endings = g_str_equal(g_variant_get_string(state, 0), "always");
    save_settings();
    apply_settings_everywhere();
}
