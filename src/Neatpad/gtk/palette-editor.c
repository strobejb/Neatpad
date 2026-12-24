// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		palette-editor.c
//
//	PURPOSE:	The palette editor: a panel at the window's right, from
//				Preferences' palette row. It edits the palette chosen, as its
//				.palette file says it (src/TextView/palettes/README.md), and the
//				text shows it as it's edited.
//
//				A switch at the top picks what's edited: both styles (the
//				[palette] and [syntax] sections), light or dark (their own
//				sections). A palette with only one style's colours has it for
//				both, so light and dark each edit the one it has. Each entry's
//				row shows where its colour comes from: a style's section, both
//				styles', or neither (Override off: the colour is Adwaita's).
//
//				Moving the caret in the text selects what the character at it
//				is coloured by, and the eyedropper what's under a click (the
//				line numbers or the margin too).
//
//				Save writes the palette to the user's folder, where it takes a
//				built-in one's place; Restore Built-in removes it again.
//
#include <glib/gstdio.h>
#include <math.h>
#include <string.h>

#include "editor.h"

#ifdef GDK_WINDOWING_MACOS
#include <gdk/macos/gdkmacos.h>

// macos.m: AppKit's colour sampler, which calls picked with the colour, or
// with ok FALSE if it was cancelled
typedef void (*MacosColourPicked)(gboolean ok, double red, double green, double blue);
void macos_pick_colour(MacosColourPicked picked);
#endif

enum
{
    STYLE_BOTH,
    STYLE_LIGHT,
    STYLE_DARK
};

// What can be edited: each colour, and each kind of syntax, by its key
typedef struct
{
    const char *key;
    const char *label;
    const char *group;
    const char *against; // what it's read on (or under), for its contrast
} Entry;

static const Entry ENTRIES[] = {
    {"text", "Text", "Text", "background"},
    {"background", "Background", "Text", "text"},
    {"caret", "Caret", "Text", "background"},
    {"selection", "Selection", "Text", "selection-text"},
    {"selection-text", "Selection Text", "Text", "selection"},
    {"margin", "Margin", "Margin", "line-number-text"},
    {"line-number-text", "Line Numbers", "Margin", "margin"},
    {"changed-line", "Change Indicator", "Margin", "margin"},
    {"current-line", "Current Line", "Highlighting", "text"},
    {"match", "Search Match", "Highlighting", "match-text"},
    {"long-line", "Long Line", "Highlighting", "text"},
    {"changed-text", "Changed Text", "Highlighting", "background"},
    {"sidebar", "Folder Panel", "Folder Panel", "sidebar-text"},
    {"sidebar-text", "Folder Panel Text", "Folder Panel", "sidebar"},
    {"sidebar-icon", "Folder Panel Icons", "Folder Panel", "sidebar"},
    {"sidebar-icon-active", "Folder Panel Active Icons", "Folder Panel", "sidebar"},
    {"window", "Window", "Window", "window-text"},
    {"window-text", "Window Text", "Window", "window"},
    {"comment", "Comment", "Syntax", "background"},
    {"keyword", "Keyword", "Syntax", "background"},
    {"type", "Type", "Syntax", "background"},
    {"function", "Function", "Syntax", "background"},
    {"constant", "Constant", "Syntax", "background"},
    {"number", "Number", "Syntax", "background"},
    {"string", "String", "Syntax", "background"},
    {"escape", "Escape", "Syntax", "background"},
    {"preprocessor", "Preprocessor", "Syntax", "background"},
    {"punctuation", "Punctuation", "Syntax", "background"},
    {"error", "Error", "Syntax", "background"},
    {"warning", "Warning", "Syntax", "background"},
    {"info", "Info", "Syntax", "background"},
    {"debug", "Debug", "Syntax", "background"},
    {"heading", "Heading", "Syntax", "background"},
    {"strong", "Strong", "Syntax", "background"},
    {"emphasis", "Emphasis", "Syntax", "background"},
    {"code", "Code", "Syntax", "background"},
    {"link", "Link", "Syntax", "background"},
};

#define ENTRY_COUNT ((int)G_N_ELEMENTS(ENTRIES))

struct PaletteEditor
{
    Editor   *editor;
    GKeyFile *file;       // the palette as it's being edited
    char     *id;         // its file's name, without .palette
    char     *saved_name; // its name as it was opened or saved
    int       style;      // what's edited: STYLE_*
    int       selected;   // the entry, by its index in ENTRIES
    gboolean  modified;
    gboolean  updating;   // the controls being set, not changed
    double    hue;        // the selected colour, 0 to 1 each
    double    saturation;
    double    value;

    GtkWidget *panel;
    GtkWidget *name;
    GtkWidget *styles[3];
    GtkWidget *list;
    GtkWidget *rows[ENTRY_COUNT];
    GtkWidget *override;
    GtkWidget *bold;
    GtkWidget *italic;
    GtkWidget *colour;
    GtkWidget *pick;   // an element, from the text
    GtkWidget *sample; // a colour, from anywhere on the screen
    GtkWidget *plane;
    GtkWidget *hue_bar;
    GtkWidget *contrast;
    GtkWidget *restore;
    GtkWidget *revert;
    GtkWidget *save;
    double     drag_x; // where a drag in the plane or the hue bar began
    double     drag_y;
    gboolean   typing; // the colour typed, which stays as it's typed
    gboolean   caret_seen;
    guint64    caret_line; // where the caret was, as the entry was chosen for it
    guint64    caret_column;
};

static gboolean is_syntax(const Entry *entry)
{
    return g_str_equal(entry->group, "Syntax");
}

//
//	Which sections an entry's colour is in
//

// The style a palette is shown in for a style wanted: the other, if it has
// only the other's colours, as the engine resolves it
static const char *style_shown(PaletteEditor *pe, gboolean dark)
{
    const char *want  = dark ? "dark" : "light";
    const char *other = dark ? "light" : "dark";

    return !g_key_file_has_group(pe->file, want) && g_key_file_has_group(pe->file, other) ? other : want;
}

// Whether the text shows the palette dark: the dark style's, or for both
// styles, the desktop's
static gboolean showing_dark(PaletteEditor *pe)
{
    if (pe->style == STYLE_BOTH)
        return adw_style_manager_get_dark(adw_style_manager_get_default());

    return pe->style == STYLE_DARK;
}

// The section for both styles, or a style's: g_free it
static char *section_of(const Entry *entry, const char *style)
{
    if (!style)
        return g_strdup(is_syntax(entry) ? "syntax" : "palette");

    return is_syntax(entry) ? g_strconcat(style, "-syntax", NULL) : g_strdup(style);
}

// Where an edit goes: g_free it
static char *target_section(PaletteEditor *pe, const Entry *entry)
{
    if (pe->style == STYLE_BOTH)
        return section_of(entry, 0);

    return section_of(entry, style_shown(pe, pe->style == STYLE_DARK));
}

// Where the colour shown comes from: its style, both styles, or 0 for neither
static const char *source_of(PaletteEditor *pe, const Entry *entry)
{
    const char *style  = style_shown(pe, showing_dark(pe));
    char       *own    = section_of(entry, style);
    char       *shared = section_of(entry, 0);
    const char *source = 0;

    if (g_key_file_has_key(pe->file, own, entry->key, 0))
        source = style;
    else if (g_key_file_has_key(pe->file, shared, entry->key, 0))
        source = "both";

    g_free(shared);
    g_free(own);
    return source;
}

static const char *source_icon(const char *source)
{
    if (!source)
        return 0;

    if (g_str_equal(source, "light"))
        return "weather-clear-symbolic";

    if (g_str_equal(source, "dark"))
        return "weather-clear-night-symbolic";

    return "neatpad-both-styles-symbolic";
}

//
//	Colours
//

static void hsv_to_rgb(double h, double s, double v, double *r, double *g, double *b)
{
    double f = h * 6 - floor(h * 6);
    double p = v * (1 - s);
    double q = v * (1 - f * s);
    double t = v * (1 - (1 - f) * s);
    int    i = (int)floor(h * 6) % 6;

    // red, green and blue in each sixth of the hues
    const double sixths[6][3] = {{v, t, p}, {q, v, p}, {p, v, t}, {p, q, v}, {t, p, v}, {v, p, q}};

    *r = sixths[i][0];
    *g = sixths[i][1];
    *b = sixths[i][2];
}

static void rgb_to_hsv(double r, double g, double b, double *h, double *s, double *v)
{
    double max   = MAX(r, MAX(g, b));
    double min   = MIN(r, MIN(g, b));
    double delta = max - min;

    *v = max;
    *s = max > 0 ? delta / max : 0;

    if (delta <= 0)
        return; // grey: the hue stays as it was

    if (max == r)
        *h = (g - b) / delta;
    else if (max == g)
        *h = 2 + (b - r) / delta;
    else
        *h = 4 + (r - g) / delta;

    *h /= 6;

    if (*h < 0)
        *h += 1;
}

static char *hex_of(const GdkRGBA *colour)
{
    return g_strdup_printf("#%02x%02x%02x", (int)(colour->red * 255 + 0.5), (int)(colour->green * 255 + 0.5),
                           (int)(colour->blue * 255 + 0.5));
}

// An entry's colour as the text shows it: FALSE if it has none (the folder
// panel's, unless the palette gives them)
static gboolean colour_of(PaletteEditor *pe, const char *key, GdkRGBA *colour, gboolean *bold, gboolean *italic)
{
    return neatpad_text_view_get_palette_colour(pe->editor->view, key, colour, bold, italic);
}

// WCAG 2's relative luminance
static double luminance(const GdkRGBA *c)
{
    double rgb[3] = {c->red, c->green, c->blue};

    for (int i = 0; i < 3; i++)
        rgb[i] = rgb[i] <= 0.04045 ? rgb[i] / 12.92 : pow((rgb[i] + 0.055) / 1.055, 2.4);

    return 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2];
}

// APCA's lightness contrast (0.0.98G), text on a background: its size
static double apca(const GdkRGBA *text, const GdkRGBA *background)
{
    const GdkRGBA *colours[2] = {text, background};
    double         y[2];
    double         contrast;

    for (int i = 0; i < 2; i++)
    {
        y[i] = 0.2126729 * pow(colours[i]->red, 2.4) + 0.7151522 * pow(colours[i]->green, 2.4) +
               0.0721750 * pow(colours[i]->blue, 2.4);

        if (y[i] < 0.022)
            y[i] += pow(0.022 - y[i], 1.414);
    }

    if (fabs(y[1] - y[0]) < 0.0005)
        return 0;

    if (y[1] > y[0])
    {
        contrast = (pow(y[1], 0.56) - pow(y[0], 0.57)) * 1.14;
        return contrast < 0.1 ? 0 : (contrast - 0.027) * 100;
    }

    contrast = (pow(y[1], 0.65) - pow(y[0], 0.62)) * 1.14;
    return contrast > -0.1 ? 0 : -(contrast + 0.027) * 100;
}

// The selected entry against what it's read on or under: WCAG 2's ratio and
// APCA's lightness contrast
static void show_contrast(PaletteEditor *pe)
{
    const Entry *entry = &ENTRIES[pe->selected];
    GdkRGBA      colour;
    GdkRGBA      against;
    const Entry *other = 0;
    char        *text;
    double       a;
    double       b;

    for (int i = 0; i < ENTRY_COUNT; i++)
    {
        if (g_str_equal(ENTRIES[i].key, entry->against))
            other = &ENTRIES[i];
    }

    if (!colour_of(pe, entry->key, &colour, 0, 0) || !colour_of(pe, entry->against, &against, 0, 0))
    {
        gtk_label_set_text(GTK_LABEL(pe->contrast), "");
        return;
    }

    a    = luminance(&colour);
    b    = luminance(&against);
    text = g_strdup_printf("Contrast %.1f:1 \u00b7 APCA Lc %.0f, with %s", (MAX(a, b) + 0.05) / (MIN(a, b) + 0.05),
                           apca(&colour, &against), other ? other->label : "its text");

    gtk_label_set_text(GTK_LABEL(pe->contrast), text);
    g_free(text);
}

//
//	Showing it
//

static void update_buttons(PaletteEditor *pe)
{
    char    *folder = palette_folder();
    char    *name   = g_strconcat(pe->id, ".palette", NULL);
    char    *path   = g_build_filename(folder, name, NULL);
    gboolean own    = g_file_test(path, G_FILE_TEST_EXISTS);

    gtk_widget_set_sensitive(pe->revert, pe->modified);
    gtk_widget_set_sensitive(pe->save, pe->modified);
    gtk_widget_set_visible(pe->restore, own && palette_is_builtin(pe->id));

    g_free(path);
    g_free(name);
    g_free(folder);
}

// Each row's swatch and where its colour comes from
static void show_rows(PaletteEditor *pe)
{
    for (int i = 0; i < ENTRY_COUNT; i++)
    {
        GtkWidget  *row    = pe->rows[i];
        GdkRGBA    *colour = g_object_get_data(G_OBJECT(row), "colour");
        GtkWidget  *icon   = g_object_get_data(G_OBJECT(row), "icon");
        const char *name   = source_icon(source_of(pe, &ENTRIES[i]));

        g_object_set_data(G_OBJECT(row), "has-colour",
                          GINT_TO_POINTER(colour_of(pe, ENTRIES[i].key, colour, 0, 0)));
        gtk_widget_queue_draw(g_object_get_data(G_OBJECT(row), "swatch"));
        gtk_image_set_from_icon_name(GTK_IMAGE(icon), name);
        gtk_widget_set_visible(icon, name != 0);
    }
}

// The selected entry's value as its section says it, without bold or
// italic, or its colour as the text shows it: g_free it
static char *value_shown(PaletteEditor *pe, const Entry *entry, GdkRGBA *colour)
{
    const char *source = source_of(pe, entry);
    char       *value  = 0;

    if (source)
    {
        char  *section = section_of(entry, g_str_equal(source, "both") ? 0 : source);
        char  *raw     = g_key_file_get_string(pe->file, section, entry->key, 0);
        char **words   = g_strsplit(raw ? raw : "", " ", -1);
        GString *kept  = g_string_new(0);

        for (char **word = words; *word; word++)
        {
            if (**word && !g_str_equal(*word, "bold") && !g_str_equal(*word, "italic"))
                g_string_append_printf(kept, "%s%s", kept->len ? " " : "", *word);
        }

        if (kept->len)
            value = g_string_free(kept, FALSE);
        else
            g_string_free(kept, TRUE);

        g_strfreev(words);
        g_free(raw);
        g_free(section);
    }

    return value ? value : hex_of(colour);
}

// The selected entry in the controls below the list
static void show_selected(PaletteEditor *pe)
{
    const Entry *entry   = &ENTRIES[pe->selected];
    char        *section = target_section(pe, entry);
    GdkRGBA      colour  = {0, 0, 0, 1};
    gboolean     bold    = FALSE;
    gboolean     italic  = FALSE;
    gboolean     has     = colour_of(pe, entry->key, &colour, &bold, &italic);
    char        *value   = has ? value_shown(pe, entry, &colour) : g_strdup("");
    gboolean     own     = g_key_file_has_key(pe->file, section, entry->key, 0);

    pe->updating = TRUE;
    gtk_switch_set_active(GTK_SWITCH(pe->override), own);

    // what isn't overridden is shown, as beneath, but can't be changed till
    // it is; the crosshair still picks what to edit
    gtk_widget_set_sensitive(pe->colour, own);
    gtk_widget_set_sensitive(pe->sample, own);
    gtk_widget_set_sensitive(pe->bold, own);
    gtk_widget_set_sensitive(pe->italic, own);
    gtk_widget_set_sensitive(pe->plane, own);
    gtk_widget_set_sensitive(pe->hue_bar, own);
    gtk_widget_set_opacity(pe->plane, own ? 1 : 0.4);
    gtk_widget_set_opacity(pe->hue_bar, own ? 1 : 0.4);
    if (!pe->typing)
        gtk_editable_set_text(GTK_EDITABLE(pe->colour), value);

    gtk_widget_set_visible(pe->bold, is_syntax(entry));
    gtk_widget_set_visible(pe->italic, is_syntax(entry));
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(pe->bold), bold);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(pe->italic), italic);
    rgb_to_hsv(colour.red, colour.green, colour.blue, &pe->hue, &pe->saturation, &pe->value);
    gtk_widget_queue_draw(pe->plane);
    gtk_widget_queue_draw(pe->hue_bar);
    show_contrast(pe);
    pe->updating = FALSE;

    g_free(value);
    g_free(section);
}

// The text in the palette as it's edited, and everything that shows it
static void preview(PaletteEditor *pe)
{
    char *text = g_key_file_to_data(pe->file, 0, 0);

    preview_palette(pe->editor, text, showing_dark(pe));
    show_rows(pe);
    show_selected(pe);
    update_buttons(pe);
    g_free(text);
}

//
//	Editing it
//

static void changed(PaletteEditor *pe)
{
    pe->modified = TRUE;
    preview(pe);
}

// The selected entry's colour, as a value (#rrggbb, another key, accent 30%),
// in the section being edited, with bold and italic as they're shown
static void set_value(PaletteEditor *pe, const char *colour)
{
    const Entry *entry   = &ENTRIES[pe->selected];
    char        *section = target_section(pe, entry);
    GString     *value   = g_string_new(colour);

    if (is_syntax(entry) && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(pe->bold)))
        g_string_append(value, " bold");

    if (is_syntax(entry) && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(pe->italic)))
        g_string_append(value, " italic");

    g_key_file_set_string(pe->file, section, entry->key, value->str);

    // for both styles: the same in each, so neither keeps its own
    if (pe->style == STYLE_BOTH)
    {
        const char *styles[] = {"light", "dark"};

        for (int i = 0; i < 2; i++)
        {
            char *own = section_of(entry, styles[i]);

            g_key_file_remove_key(pe->file, own, entry->key, 0);
            g_free(own);
        }
    }

    g_string_free(value, TRUE);
    g_free(section);
    changed(pe);
}

// The colour the plane and the hue bar say
static void set_from_hsv(PaletteEditor *pe)
{
    GdkRGBA colour = {0, 0, 0, 1};
    double  r;
    double  g;
    double  b;
    char   *hex;
    double  hue        = pe->hue;
    double  saturation = pe->saturation;

    hsv_to_rgb(pe->hue, pe->saturation, pe->value, &r, &g, &b);
    colour.red   = (float)r;
    colour.green = (float)g;
    colour.blue  = (float)b;
    hex          = hex_of(&colour);
    set_value(pe, hex);

    // a grey or black has no hue or saturation of its own: keep the ones dragged
    pe->hue        = hue;
    pe->saturation = saturation;
    gtk_widget_queue_draw(pe->plane);
    gtk_widget_queue_draw(pe->hue_bar);
    g_free(hex);
}

// Whether a value can be a palette's colour: #rrggbb, accent or a colour's
// key, perhaps with a percentage
static gboolean is_colour(const char *text)
{
    char   **words = g_strsplit(text, " ", -1);
    guint    count = g_strv_length(words);
    gboolean valid = count == 1 || count == 2;
    char    *end;

    if (valid && words[0][0] == '#')
    {
        valid = strlen(words[0]) == 7;

        for (int i = 1; valid && i < 7; i++)
            valid = g_ascii_isxdigit(words[0][i]);
    }
    else if (valid && !g_str_equal(words[0], "accent"))
    {
        gboolean known = FALSE;

        for (int i = 0; i < ENTRY_COUNT && !is_syntax(&ENTRIES[i]); i++)
            known = known || g_str_equal(words[0], ENTRIES[i].key);

        valid = known;
    }

    if (valid && count == 2)
    {
        double percent = g_ascii_strtod(words[1], &end);

        valid = end != words[1] && g_str_equal(end, "%") && percent >= 0 && percent <= 100;
    }

    g_strfreev(words);
    return valid;
}

// A colour as it's typed, once it's one
static void on_colour_changed(GtkEditable *entry, gpointer data)
{
    PaletteEditor *pe   = data;
    char          *text = g_strstrip(g_strdup(gtk_editable_get_text(entry)));

    if (!pe->updating && is_colour(text))
    {
        pe->typing = TRUE;
        set_value(pe, text);
        pe->typing = FALSE;
    }

    g_free(text);
}

static void on_colour_activate(GtkEntry *entry, gpointer data)
{
    PaletteEditor *pe   = data;
    char          *text = g_strstrip(g_strdup(gtk_editable_get_text(GTK_EDITABLE(entry))));

    if (*text)
        set_value(pe, text);

    g_free(text);
}

static void on_override(GObject *button, GParamSpec *spec, gpointer data)
{
    PaletteEditor *pe    = data;
    const Entry   *entry = &ENTRIES[pe->selected];
    GdkRGBA        colour;

    (void)spec;

    if (pe->updating)
        return;

    // on: the colour as it's shown, now the palette's own; off: as beneath it
    if (gtk_switch_get_active(GTK_SWITCH(button)))
    {
        char *hex;

        if (!colour_of(pe, entry->key, &colour, 0, 0))
            colour = (GdkRGBA){0.5f, 0.5f, 0.5f, 1};

        hex = hex_of(&colour);
        set_value(pe, hex);
        g_free(hex);
    }
    else
    {
        char *section = target_section(pe, entry);

        g_key_file_remove_key(pe->file, section, entry->key, 0);
        g_free(section);
        changed(pe);
    }
}

static void on_font_style(GtkToggleButton *button, gpointer data)
{
    PaletteEditor *pe     = data;
    GdkRGBA        colour = {0, 0, 0, 1};
    char          *value;

    (void)button;

    if (pe->updating)
        return;

    colour_of(pe, ENTRIES[pe->selected].key, &colour, 0, 0);
    value = value_shown(pe, &ENTRIES[pe->selected], &colour);
    set_value(pe, value);
    g_free(value);
}

static void on_name_changed(GtkEditable *name, gpointer data)
{
    PaletteEditor *pe = data;

    if (pe->updating)
        return;

    g_key_file_set_string(pe->file, "palette", "name", gtk_editable_get_text(name));
    pe->modified = TRUE;
    update_buttons(pe);
}

static void on_style_toggled(GtkToggleButton *button, gpointer data)
{
    PaletteEditor *pe = data;

    if (pe->updating || !gtk_toggle_button_get_active(button))
        return;

    for (int i = 0; i < 3; i++)
    {
        if (GTK_WIDGET(button) == pe->styles[i])
            pe->style = i;
    }

    preview(pe);
}

static void on_row_selected(GtkListBox *list, GtkListBoxRow *row, gpointer data)
{
    PaletteEditor *pe = data;

    (void)list;

    if (!row)
        return;

    pe->selected = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "entry"));
    show_selected(pe);
}

// The list scrolled as little as it takes to show a row
static void scroll_to(PaletteEditor *pe, GtkWidget *row)
{
    GtkWidget       *scroll = gtk_widget_get_ancestor(pe->list, GTK_TYPE_SCROLLED_WINDOW);
    GtkAdjustment   *adjust = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scroll));
    graphene_point_t top;
    double           height = gtk_widget_get_height(row);
    double           shown  = gtk_adjustment_get_page_size(adjust);
    double           at     = gtk_adjustment_get_value(adjust);

    if (!gtk_widget_compute_point(row, pe->list, &GRAPHENE_POINT_INIT(0, 0), &top))
        return;

    if (top.y < at)
        gtk_adjustment_set_value(adjust, top.y);
    else if (top.y + height > at + shown)
        gtk_adjustment_set_value(adjust, top.y + height - shown);
}

static void select_entry(PaletteEditor *pe, const char *key)
{
    for (int i = 0; i < ENTRY_COUNT; i++)
    {
        if (g_str_equal(ENTRIES[i].key, key))
        {
            GtkWidget *row = pe->rows[i];

            gtk_list_box_select_row(GTK_LIST_BOX(pe->list), GTK_LIST_BOX_ROW(row));
            scroll_to(pe, row);
        }
    }
}

//
//	The colour plane (saturation across, value down) and the hue bar
//

static void rounded(cairo_t *cr, double width, double height, double radius)
{
    cairo_new_sub_path(cr);
    cairo_arc(cr, width - radius, radius, radius, -G_PI / 2, 0);
    cairo_arc(cr, width - radius, height - radius, radius, 0, G_PI / 2);
    cairo_arc(cr, radius, height - radius, radius, G_PI / 2, G_PI);
    cairo_arc(cr, radius, radius, radius, G_PI, 3 * G_PI / 2);
    cairo_close_path(cr);
}

static void marker(cairo_t *cr, double x, double y)
{
    cairo_arc(cr, x, y, 6, 0, 2 * G_PI);
    cairo_set_source_rgba(cr, 0, 0, 0, 0.6);
    cairo_set_line_width(cr, 3);
    cairo_stroke_preserve(cr);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_set_line_width(cr, 1.5);
    cairo_stroke(cr);
}

static void draw_plane(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data)
{
    PaletteEditor   *pe = data;
    cairo_pattern_t *across;
    cairo_pattern_t *down;
    double           r;
    double           g;
    double           b;

    (void)area;

    hsv_to_rgb(pe->hue, 1, 1, &r, &g, &b);
    rounded(cr, width, height, 6);
    cairo_clip(cr);

    across = cairo_pattern_create_linear(0, 0, width, 0);
    cairo_pattern_add_color_stop_rgb(across, 0, 1, 1, 1);
    cairo_pattern_add_color_stop_rgb(across, 1, r, g, b);
    cairo_set_source(cr, across);
    cairo_paint(cr);

    down = cairo_pattern_create_linear(0, 0, 0, height);
    cairo_pattern_add_color_stop_rgba(down, 0, 0, 0, 0, 0);
    cairo_pattern_add_color_stop_rgba(down, 1, 0, 0, 0, 1);
    cairo_set_source(cr, down);
    cairo_paint(cr);

    cairo_pattern_destroy(down);
    cairo_pattern_destroy(across);
    cairo_reset_clip(cr);
    marker(cr, pe->saturation * width, (1 - pe->value) * height);
}

static void draw_hue(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data)
{
    PaletteEditor   *pe      = data;
    cairo_pattern_t *colours = cairo_pattern_create_linear(0, 0, width, 0);

    (void)area;

    for (int i = 0; i <= 6; i++)
    {
        double r;
        double g;
        double b;

        hsv_to_rgb(i / 6.0 >= 1 ? 0 : i / 6.0, 1, 1, &r, &g, &b);
        cairo_pattern_add_color_stop_rgb(colours, i / 6.0, r, g, b);
    }

    rounded(cr, width, height, height / 2.0);
    cairo_set_source(cr, colours);
    cairo_fill(cr);
    cairo_pattern_destroy(colours);
    marker(cr, pe->hue * width, height / 2.0);
}

static void move_in_plane(PaletteEditor *pe, double x, double y)
{
    pe->saturation = CLAMP(x / gtk_widget_get_width(pe->plane), 0, 1);
    pe->value      = 1 - CLAMP(y / gtk_widget_get_height(pe->plane), 0, 1);
    set_from_hsv(pe);
}

static void move_in_hue(PaletteEditor *pe, double x)
{
    pe->hue = CLAMP(x / gtk_widget_get_width(pe->hue_bar), 0, 0.999);
    set_from_hsv(pe);
}

static void on_drag_begin(GtkGestureDrag *gesture, double x, double y, gpointer data)
{
    PaletteEditor *pe     = data;
    GtkWidget     *widget = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));

    pe->drag_x = x;
    pe->drag_y = y;

    if (widget == pe->plane)
        move_in_plane(pe, x, y);
    else
        move_in_hue(pe, x);
}

static void on_drag_update(GtkGestureDrag *gesture, double dx, double dy, gpointer data)
{
    PaletteEditor *pe     = data;
    GtkWidget     *widget = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));

    if (widget == pe->plane)
        move_in_plane(pe, pe->drag_x + dx, pe->drag_y + dy);
    else
        move_in_hue(pe, pe->drag_x + dx);
}

static GtkWidget *drag_area(PaletteEditor *pe, GtkDrawingAreaDrawFunc draw, int height)
{
    GtkWidget  *area = gtk_drawing_area_new();
    GtkGesture *drag = gtk_gesture_drag_new();

    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(area), height);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(area), draw, pe, 0);
    g_signal_connect(drag, "drag-begin", G_CALLBACK(on_drag_begin), pe);
    g_signal_connect(drag, "drag-update", G_CALLBACK(on_drag_update), pe);
    gtk_widget_add_controller(area, GTK_EVENT_CONTROLLER(drag));
    gtk_widget_set_cursor_from_name(area, "crosshair");
    return area;
}

//
//	Picking from the text: a click on it selects what it's in the colour of
//

static void set_picking(Editor *editor, gboolean picking)
{
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(editor->palette_picker),
                                               picking ? GTK_PHASE_CAPTURE : GTK_PHASE_NONE);
    neatpad_text_view_set_cursor(editor->view, picking ? "crosshair" : 0);
}

// Picking stops once the click is over, so its release isn't the view's either
static gboolean stop_picking(gpointer data)
{
    Editor *editor = data;

    if (editor->palette_editor)
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(editor->palette_editor->pick), FALSE);

    return G_SOURCE_REMOVE;
}

// The click is taken on the way down to the view, which never sees it: the
// caret stays where it is
static void on_picked(GtkGestureClick *gesture, int presses, double x, double y, gpointer data)
{
    Editor          *editor = data;
    GtkWidget       *from   = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));
    graphene_point_t at;

    (void)presses;

    gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_CLAIMED);

    if (!editor->palette_editor ||
        !gtk_widget_compute_point(from, GTK_WIDGET(editor->view), &GRAPHENE_POINT_INIT((float)x, (float)y), &at))
        return;

    select_entry(editor->palette_editor, neatpad_text_view_palette_key_at(editor->view, at.x, at.y));
    g_idle_add(stop_picking, editor);
}

// Only as the caret moves: a palette change lays the text out again, which
// says the caret moved when it hasn't
void palette_editor_follow_caret(Editor *editor)
{
    PaletteEditor *pe = editor->palette_editor;
    guint64        line;
    guint64        column;
    gboolean       known;

    if (!pe)
        return;

    neatpad_text_view_get_cursor(editor->view, &line, &column, &known);

    if (pe->caret_seen && line == pe->caret_line && column == pe->caret_column)
        return;

    pe->caret_seen   = TRUE;
    pe->caret_line   = line;
    pe->caret_column = column;
    select_entry(pe, neatpad_text_view_palette_key_at_caret(editor->view));
}

static void on_pick_toggled(GtkToggleButton *button, gpointer data)
{
    PaletteEditor *pe = data;

    set_picking(pe->editor, gtk_toggle_button_get_active(button));
}

//
//	Opening, saving and closing it
//

// The palette, as the user's file or Neatpad's has it
static void open_palette(PaletteEditor *pe, const char *id)
{
    char *text = palette_load(id);
    char *name;

    if (pe->file)
        g_key_file_free(pe->file);

    pe->file = g_key_file_new();

    if (text)
        g_key_file_load_from_data(pe->file, text, (gsize)-1, G_KEY_FILE_KEEP_COMMENTS, 0);

    name = g_key_file_get_string(pe->file, "palette", "name", 0);

    if (id != pe->id)
    {
        g_free(pe->id);
        pe->id = g_strdup(id);
    }

    g_free(pe->saved_name);
    pe->saved_name = name ? name : g_strdup(id);
    pe->modified   = FALSE;
    pe->updating   = TRUE;
    gtk_editable_set_text(GTK_EDITABLE(pe->name), pe->saved_name);
    pe->updating = FALSE;
    g_free(text);
}

// A file name for a palette's name: its letters and digits, lower case, words
// joined with -
static char *id_for(const char *name)
{
    GString *id   = g_string_new(0);
    gboolean join = FALSE;

    for (const char *ch = name; *ch; ch++)
    {
        if (g_ascii_isalnum(*ch))
        {
            if (join && id->len)
                g_string_append_c(id, '-');

            g_string_append_c(id, g_ascii_tolower(*ch));
            join = FALSE;
        }
        else
        {
            join = TRUE;
        }
    }

    return g_string_free(id, FALSE);
}

// In the user's folder, where it takes a built-in palette's place, and chosen.
// Renamed, it's saved as a palette of its own.
static void on_save(GtkButton *button, gpointer data)
{
    PaletteEditor *pe     = data;
    const char    *name   = gtk_editable_get_text(GTK_EDITABLE(pe->name));
    char          *id     = g_strcmp0(name, pe->saved_name) == 0 ? g_strdup(pe->id) : id_for(name);
    char          *folder = palette_folder();
    char          *file;
    char          *path;
    GError        *error = 0;

    (void)button;

    if (!*id)
    {
        g_free(id);
        id = g_strdup(pe->id);
    }

    file = g_strconcat(id, ".palette", NULL);
    path = g_build_filename(folder, file, NULL);
    g_mkdir_with_parents(folder, 0700);

    if (!g_key_file_save_to_file(pe->file, path, &error))
    {
        adw_toast_overlay_add_toast(pe->editor->toasts, adw_toast_new_format("Could not save the palette: %s",
                                                                             error->message));
        g_error_free(error);
    }
    else
    {
        g_free(pe->id);
        g_free(pe->saved_name);
        pe->id         = g_strdup(id);
        pe->saved_name = g_strdup(name);
        pe->modified   = FALSE;
        g_free(settings.palette);
        settings.palette = g_strdup(id);
        save_settings();
        apply_settings_everywhere();
        update_buttons(pe);
    }

    g_free(path);
    g_free(file);
    g_free(folder);
    g_free(id);
}

static void on_revert(GtkButton *button, gpointer data)
{
    PaletteEditor *pe = data;

    (void)button;
    open_palette(pe, pe->id);
    preview(pe);
}

//
//	Another palette to edit, from the list under the name's arrow. The text
//	shows it as it's edited; what Preferences chose stays till it's saved.
//	Unsaved changes are asked about first.
//
static void on_discard_response(AdwAlertDialog *dialog, const char *response, gpointer data)
{
    PaletteEditor *pe = data;

    if (g_str_equal(response, "discard") && pe->editor->palette_editor == pe)
    {
        open_palette(pe, g_object_get_data(G_OBJECT(dialog), "id"));
        preview(pe);
    }
}

static void on_palette_chosen(GtkListBox *list, GtkListBoxRow *row, gpointer data)
{
    PaletteEditor *pe = data;
    const char    *id = g_object_get_data(G_OBJECT(row), "id");
    AdwDialog     *dialog;
    char          *body;

    gtk_popover_popdown(GTK_POPOVER(gtk_widget_get_ancestor(GTK_WIDGET(list), GTK_TYPE_POPOVER)));

    if (g_strcmp0(id, pe->id) == 0)
        return;

    if (!pe->modified)
    {
        open_palette(pe, id);
        preview(pe);
        return;
    }

    body   = g_strdup_printf("The changes to \xe2\x80\x9c%s\xe2\x80\x9d haven\xe2\x80\x99t been saved.", pe->saved_name);
    dialog = adw_alert_dialog_new("Discard Changes?", body);
    adw_alert_dialog_add_responses(ADW_ALERT_DIALOG(dialog), "cancel", "_Cancel", "discard", "_Discard", NULL);
    adw_alert_dialog_set_response_appearance(ADW_ALERT_DIALOG(dialog), "discard", ADW_RESPONSE_DESTRUCTIVE);
    adw_alert_dialog_set_close_response(ADW_ALERT_DIALOG(dialog), "cancel");
    g_object_set_data_full(G_OBJECT(dialog), "id", g_strdup(id), g_free);
    g_signal_connect(dialog, "response", G_CALLBACK(on_discard_response), pe);
    adw_dialog_present(dialog, GTK_WIDGET(pe->editor->window));
    g_free(body);
}

// The palettes, as Preferences lists them, the one edited checked: listed
// afresh each time, as saving adds them
static void fill_palettes(GtkWidget *popover, gpointer data)
{
    PaletteEditor *pe       = data;
    GtkListBox    *list     = g_object_get_data(G_OBJECT(popover), "list");
    GPtrArray     *palettes = palette_list();

    gtk_list_box_remove_all(list);

    for (guint i = 0; i < palettes->len; i++)
    {
        PaletteInfo *info  = palettes->pdata[i];
        GtkWidget   *row   = gtk_list_box_row_new();
        GtkWidget   *box   = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
        GtkWidget   *label = gtk_label_new(info->name);
        GtkWidget   *check = gtk_image_new_from_icon_name("object-select-symbolic");

        gtk_label_set_xalign(GTK_LABEL(label), 0);
        gtk_widget_set_hexpand(label, TRUE);
        gtk_widget_set_opacity(check, g_strcmp0(info->id, pe->id) == 0 ? 1 : 0);
        gtk_box_append(GTK_BOX(box), label);
        gtk_box_append(GTK_BOX(box), check);
        gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
        g_object_set_data_full(G_OBJECT(row), "id", g_strdup(info->id), g_free);
        gtk_list_box_append(list, row);
    }

    g_ptr_array_unref(palettes);
}

static GtkWidget *palette_menu(PaletteEditor *pe)
{
    GtkWidget *button  = gtk_menu_button_new();
    GtkWidget *popover = gtk_popover_new();
    GtkWidget *scroll  = gtk_scrolled_window_new();
    GtkWidget *list    = gtk_list_box_new();

    gtk_widget_add_css_class(list, "navigation-sidebar");
    g_signal_connect(list, "row-activated", G_CALLBACK(on_palette_chosen), pe);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), list);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroll), TRUE);
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroll), 320);
    gtk_widget_set_size_request(scroll, 200, -1);
    gtk_popover_set_child(GTK_POPOVER(popover), scroll);
    g_object_set_data(G_OBJECT(popover), "list", list);
    g_signal_connect(popover, "show", G_CALLBACK(fill_palettes), pe);
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(button), popover);
    gtk_widget_set_tooltip_text(button, "Edit Another Palette");
    return button;
}

// The user's file goes, and the built-in palette is back
static void on_restore(GtkButton *button, gpointer data)
{
    PaletteEditor *pe     = data;
    char          *folder = palette_folder();
    char          *name   = g_strconcat(pe->id, ".palette", NULL);
    char          *path   = g_build_filename(folder, name, NULL);

    (void)button;

    g_remove(path);
    open_palette(pe, pe->id);
    apply_settings_everywhere();

    g_free(path);
    g_free(name);
    g_free(folder);
}

static void close_editor(Editor *editor)
{
    if (!editor->palette_editor)
        return;

    set_picking(editor, FALSE);
    gtk_paned_set_end_child(GTK_PANED(editor->palette_split), 0); // frees it (on_destroy)
    apply_scheme(editor);
    gtk_widget_grab_focus(GTK_WIDGET(editor->view));
}

static void on_close(GtkButton *button, gpointer data)
{
    (void)button;
    close_editor(((PaletteEditor *)data)->editor);
}

static gboolean on_escape(GtkWidget *widget, GVariant *args, gpointer data)
{
    (void)widget;
    (void)args;
    close_editor(((PaletteEditor *)data)->editor);
    return TRUE;
}

//
//	A colour from anywhere on the screen, with the desktop's own picker: an
//	app can't read the screen's pixels itself on Wayland. GNOME's comes
//	through the desktop portal, macOS's is AppKit's colour sampler (macos.m).
//	The editor may close while it's picking, so the colour goes to the one
//	still waiting for it, if it's there.
//
static PaletteEditor *sampling;

static void picked_colour(double red, double green, double blue)
{
    GdkRGBA colour = {(float)red, (float)green, (float)blue, 1};
    char   *hex;

    if (!sampling)
        return;

    hex = hex_of(&colour);
    set_value(sampling, hex);
    g_free(hex);
    sampling = 0;
}

#ifdef GDK_WINDOWING_MACOS
static void on_macos_picked(gboolean ok, double red, double green, double blue)
{
    if (ok)
        picked_colour(red, green, blue);

    sampling = 0;
}
#endif

static guint portal_response;

// The portal's answer: 0 is a colour, (ddd) in sRGB
static void on_portal_response(GDBusConnection *bus, const char *sender, const char *path, const char *interface,
                               const char *signal, GVariant *parameters, gpointer data)
{
    guint32   response;
    GVariant *results;
    double    red;
    double    green;
    double    blue;

    (void)sender;
    (void)path;
    (void)interface;
    (void)signal;
    (void)data;

    g_dbus_connection_signal_unsubscribe(bus, portal_response);
    portal_response = 0;
    g_variant_get(parameters, "(u@a{sv})", &response, &results);

    if (response == 0 && g_variant_lookup(results, "color", "(ddd)", &red, &green, &blue))
        picked_colour(red, green, blue);

    sampling = 0;
    g_variant_unref(results);
}

static void on_pick_called(GObject *bus, GAsyncResult *result, gpointer data)
{
    GError   *error = 0;
    GVariant *reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(bus), result, &error);

    (void)data;

    if (reply)
    {
        g_variant_unref(reply);
        return;
    }

    if (sampling)
        gtk_label_set_text(GTK_LABEL(sampling->contrast), error->message);

    g_dbus_connection_signal_unsubscribe(G_DBUS_CONNECTION(bus), portal_response);
    portal_response = 0;
    sampling        = 0;
    g_error_free(error);
}

// The portal answers by a request object whose path it names from our bus
// name and a token, so the answer is listened for before it's asked
static void pick_from_portal(GDBusConnection *bus)
{
    char           *token  = g_strdup_printf("neatpad%u", g_random_int());
    char           *sender = g_strdup(g_dbus_connection_get_unique_name(bus) + 1);
    char           *path;
    GVariantBuilder options;

    g_strdelimit(sender, ".", '_');
    path = g_strdup_printf("/org/freedesktop/portal/desktop/request/%s/%s", sender, token);

    if (portal_response)
        g_dbus_connection_signal_unsubscribe(bus, portal_response);

    portal_response = g_dbus_connection_signal_subscribe(bus, "org.freedesktop.portal.Desktop",
                                                         "org.freedesktop.portal.Request", "Response", path, 0,
                                                         G_DBUS_SIGNAL_FLAGS_NONE, on_portal_response, 0, 0);
    g_variant_builder_init(&options, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&options, "{sv}", "handle_token", g_variant_new_string(token));
    g_dbus_connection_call(bus, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                           "org.freedesktop.portal.Screenshot", "PickColor", g_variant_new("(sa{sv})", "", &options),
                           G_VARIANT_TYPE("(o)"), G_DBUS_CALL_FLAGS_NONE, -1, 0, on_pick_called, 0);
    g_free(path);
    g_free(sender);
    g_free(token);
}

static void on_sample(GtkButton *button, gpointer data)
{
    GDBusConnection *bus = g_application_get_dbus_connection(g_application_get_default());

    (void)button;

    sampling = data;

#ifdef GDK_WINDOWING_MACOS
    if (GDK_IS_MACOS_DISPLAY(gdk_display_get_default()))
    {
        macos_pick_colour(on_macos_picked);
        return;
    }
#endif

    if (bus)
        pick_from_portal(bus);
}

// The portal's picker is version 2 of its Screenshot interface: the button
// shows once it's known to be there
static void on_portal_version(GObject *bus, GAsyncResult *result, gpointer data)
{
    GtkWidget *button = data;
    GVariant  *reply  = g_dbus_connection_call_finish(G_DBUS_CONNECTION(bus), result, 0);
    GVariant  *version;

    if (reply)
    {
        g_variant_get(reply, "(v)", &version);
        gtk_widget_set_visible(button, g_variant_get_uint32(version) >= 2);
        g_variant_unref(version);
        g_variant_unref(reply);
    }

    g_object_unref(button);
}

static void show_sample_button(GtkWidget *button)
{
    GDBusConnection *bus = g_application_get_dbus_connection(g_application_get_default());

#ifdef GDK_WINDOWING_MACOS
    if (GDK_IS_MACOS_DISPLAY(gdk_display_get_default()))
    {
        gtk_widget_set_visible(button, TRUE);
        return;
    }
#endif

    if (bus)
        g_dbus_connection_call(bus, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                               "org.freedesktop.DBus.Properties", "Get",
                               g_variant_new("(ss)", "org.freedesktop.portal.Screenshot", "version"),
                               G_VARIANT_TYPE("(v)"), G_DBUS_CALL_FLAGS_NONE, 2000, 0, on_portal_version,
                               g_object_ref(button));
}

static void on_destroy(GtkWidget *panel, gpointer data)
{
    PaletteEditor *pe = data;

    (void)panel;

    if (sampling == pe)
        sampling = 0;

    if (pe->editor->palette_editor == pe)
        pe->editor->palette_editor = 0;

    g_key_file_free(pe->file);
    g_free(pe->id);
    g_free(pe->saved_name);
    g_free(pe);
}

//
//	The panel
//

static void draw_swatch(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data)
{
    GtkWidget *row    = data;
    GdkRGBA   *colour = g_object_get_data(G_OBJECT(row), "colour");

    (void)area;

    rounded(cr, width - 1, height - 1, 3);
    cairo_translate(cr, 0.5, 0.5);

    if (g_object_get_data(G_OBJECT(row), "has-colour"))
    {
        gdk_cairo_set_source_rgba(cr, colour);
        cairo_fill_preserve(cr);
    }

    cairo_set_source_rgba(cr, 0.5, 0.5, 0.5, 0.5);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
}

static GtkWidget *entry_row(int index)
{
    GtkWidget *row    = gtk_list_box_row_new();
    GtkWidget *box    = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *swatch = gtk_drawing_area_new();
    GtkWidget *label  = gtk_label_new(ENTRIES[index].label);
    GtkWidget *icon   = gtk_image_new();

    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(swatch), 16);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(swatch), 16);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(swatch), draw_swatch, row, 0);
    gtk_widget_set_valign(swatch, GTK_ALIGN_CENTER);
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_widget_set_hexpand(label, TRUE);
    gtk_widget_add_css_class(icon, "dim-label");

    gtk_box_append(GTK_BOX(box), swatch);
    gtk_box_append(GTK_BOX(box), label);
    gtk_box_append(GTK_BOX(box), icon);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);

    g_object_set_data(G_OBJECT(row), "entry", GINT_TO_POINTER(index));
    g_object_set_data_full(G_OBJECT(row), "colour", g_new0(GdkRGBA, 1), g_free);
    g_object_set_data(G_OBJECT(row), "swatch", swatch);
    g_object_set_data(G_OBJECT(row), "icon", icon);
    return row;
}

// A heading over each group of entries
static void group_header(GtkListBoxRow *row, GtkListBoxRow *before, gpointer data)
{
    const Entry *entry = &ENTRIES[GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "entry"))];
    GtkWidget   *label;

    (void)data;

    if (before && g_str_equal(ENTRIES[GPOINTER_TO_INT(g_object_get_data(G_OBJECT(before), "entry"))].group,
                              entry->group))
    {
        gtk_list_box_row_set_header(row, 0);
        return;
    }

    label = gtk_label_new(entry->group);
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_widget_add_css_class(label, "heading");
    gtk_widget_add_css_class(label, "dim-label");
    gtk_widget_set_margin_start(label, 12);
    gtk_widget_set_margin_top(label, before ? 12 : 6);
    gtk_widget_set_margin_bottom(label, 4);
    gtk_list_box_row_set_header(row, label);
}

static GtkWidget *style_button(PaletteEditor *pe, int style, const char *icon, const char *tooltip)
{
    GtkWidget *button = gtk_toggle_button_new();

    gtk_button_set_icon_name(GTK_BUTTON(button), icon);
    gtk_widget_set_tooltip_text(button, tooltip);

    if (style != STYLE_BOTH)
        gtk_toggle_button_set_group(GTK_TOGGLE_BUTTON(button), GTK_TOGGLE_BUTTON(pe->styles[STYLE_BOTH]));

    pe->styles[style] = button;
    g_signal_connect(button, "toggled", G_CALLBACK(on_style_toggled), pe);
    return button;
}

static GtkWidget *panel_new(PaletteEditor *pe)
{
    GtkWidget          *panel    = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    GtkWidget          *top      = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget          *naming   = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    GtkWidget          *styles   = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    GtkWidget          *close    = gtk_button_new_from_icon_name("window-close-symbolic");
    GtkWidget          *scroll   = gtk_scrolled_window_new();
    GtkWidget          *fonts    = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    GtkWidget          *value    = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget          *buttons  = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget          *split    = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
    GtkWidget          *controls = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    GtkEventController *keys     = gtk_shortcut_controller_new();

    // its padding is CSS's (app_css), so the hairlines above and below it
    // reach its edges, as the text's do
    gtk_widget_add_css_class(panel, "palette-editor");
    gtk_widget_set_size_request(panel, 344, -1);

    // the name, picking an element from the text, and what's edited
    pe->pick = gtk_toggle_button_new();
    gtk_button_set_icon_name(GTK_BUTTON(pe->pick), "find-location-symbolic");
    gtk_widget_set_tooltip_text(pe->pick, "Pick an Element from the Text");
    g_signal_connect(pe->pick, "toggled", G_CALLBACK(on_pick_toggled), pe);
    pe->name = gtk_entry_new();
    gtk_widget_set_hexpand(pe->name, TRUE);
    gtk_widget_set_hexpand(naming, TRUE);
    gtk_widget_add_css_class(naming, "linked");
    gtk_widget_set_tooltip_text(pe->name, "Palette Name: saved under a new name, it's a new palette");
    g_signal_connect(pe->name, "changed", G_CALLBACK(on_name_changed), pe);
    gtk_widget_add_css_class(styles, "linked");
    gtk_box_append(GTK_BOX(styles), style_button(pe, STYLE_BOTH, "neatpad-both-styles-symbolic", "Both Styles"));
    gtk_box_append(GTK_BOX(styles), style_button(pe, STYLE_LIGHT, "weather-clear-symbolic", "Light Style"));
    gtk_box_append(GTK_BOX(styles), style_button(pe, STYLE_DARK, "weather-clear-night-symbolic", "Dark Style"));
    gtk_box_append(GTK_BOX(naming), pe->name);
    gtk_box_append(GTK_BOX(naming), palette_menu(pe));
    gtk_box_append(GTK_BOX(top), naming);
    gtk_box_append(GTK_BOX(top), pe->pick);
    gtk_box_append(GTK_BOX(top), styles);

    // the entries
    pe->list = gtk_list_box_new();
    gtk_widget_add_css_class(pe->list, "navigation-sidebar");
    gtk_list_box_set_header_func(GTK_LIST_BOX(pe->list), group_header, 0, 0);

    for (int i = 0; i < ENTRY_COUNT; i++)
    {
        pe->rows[i] = entry_row(i);
        gtk_list_box_append(GTK_LIST_BOX(pe->list), pe->rows[i]);
    }

    g_signal_connect(pe->list, "row-selected", G_CALLBACK(on_row_selected), pe);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), pe->list);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_has_frame(GTK_SCROLLED_WINDOW(scroll), TRUE);

    // a colour from the screen, the colour as the palette says it, for
    // syntax bold and italic, and whether the section edited sets it
    pe->sample = gtk_button_new_from_icon_name("color-select-symbolic");
    gtk_widget_set_tooltip_text(pe->sample, "Pick a Colour from the Screen");
    gtk_widget_set_visible(pe->sample, FALSE);
    g_signal_connect(pe->sample, "clicked", G_CALLBACK(on_sample), pe);
    show_sample_button(pe->sample);
    pe->colour = gtk_entry_new();
    gtk_widget_set_hexpand(pe->colour, TRUE);
    gtk_widget_set_tooltip_text(pe->colour, "#rrggbb, another colour's key, or accent, with a percentage over "
                                            "the background: text 50%");
    g_signal_connect(pe->colour, "activate", G_CALLBACK(on_colour_activate), pe);
    g_signal_connect(pe->colour, "changed", G_CALLBACK(on_colour_changed), pe);
    pe->override = gtk_switch_new();
    gtk_widget_set_valign(pe->override, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(pe->override, "Override: whether this palette sets it, or takes it from beneath");
    g_signal_connect(pe->override, "notify::active", G_CALLBACK(on_override), pe);
    pe->bold   = gtk_toggle_button_new();
    pe->italic = gtk_toggle_button_new();
    gtk_button_set_icon_name(GTK_BUTTON(pe->bold), "format-text-bold-symbolic");
    gtk_button_set_icon_name(GTK_BUTTON(pe->italic), "format-text-italic-symbolic");
    gtk_widget_set_tooltip_text(pe->bold, "Bold");
    gtk_widget_set_tooltip_text(pe->italic, "Italic");
    g_signal_connect(pe->bold, "toggled", G_CALLBACK(on_font_style), pe);
    g_signal_connect(pe->italic, "toggled", G_CALLBACK(on_font_style), pe);
    gtk_widget_add_css_class(fonts, "linked");
    gtk_box_append(GTK_BOX(fonts), pe->bold);
    gtk_box_append(GTK_BOX(fonts), pe->italic);
    gtk_box_append(GTK_BOX(value), pe->sample);
    gtk_box_append(GTK_BOX(value), pe->colour);
    gtk_box_append(GTK_BOX(value), fonts);
    gtk_box_append(GTK_BOX(value), pe->override);

    pe->plane    = drag_area(pe, draw_plane, 150);
    pe->hue_bar  = drag_area(pe, draw_hue, 14);
    pe->contrast = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(pe->contrast), 0);
    gtk_label_set_wrap(GTK_LABEL(pe->contrast), TRUE);
    gtk_widget_add_css_class(pe->contrast, "dim-label");
    gtk_widget_add_css_class(pe->contrast, "caption");

    // saving, and close
    pe->restore = gtk_button_new_from_icon_name("user-trash-symbolic");
    pe->revert  = gtk_button_new_with_mnemonic("_Revert");
    pe->save    = gtk_button_new_with_mnemonic("_Save");
    gtk_widget_add_css_class(pe->restore, "flat");
    gtk_widget_set_tooltip_text(pe->restore, "Restore Built-in: delete your saved copy, for Neatpad's own");
    gtk_widget_add_css_class(pe->save, "suggested-action");
    g_signal_connect(pe->restore, "clicked", G_CALLBACK(on_restore), pe);
    g_signal_connect(pe->revert, "clicked", G_CALLBACK(on_revert), pe);
    g_signal_connect(pe->save, "clicked", G_CALLBACK(on_save), pe);
    gtk_box_append(GTK_BOX(buttons), pe->restore);
    gtk_box_append(GTK_BOX(buttons), pe->revert);
    gtk_box_append(GTK_BOX(buttons), pe->save);
    gtk_widget_add_css_class(close, "flat");
    gtk_widget_set_hexpand(close, TRUE);
    gtk_widget_set_halign(close, GTK_ALIGN_END);
    gtk_widget_set_tooltip_text(close, "Close");
    g_signal_connect(close, "clicked", G_CALLBACK(on_close), pe);
    gtk_box_append(GTK_BOX(buttons), close);

    // the list above a splitter, the colour below it: dragged up, the
    // colour's square grows
    gtk_widget_set_margin_top(controls, 10);
    gtk_widget_set_vexpand(pe->plane, TRUE);
    gtk_box_append(GTK_BOX(controls), value);
    gtk_box_append(GTK_BOX(controls), pe->plane);
    gtk_box_append(GTK_BOX(controls), pe->hue_bar);
    gtk_box_append(GTK_BOX(controls), pe->contrast);
    gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(scroll), 120);
    gtk_paned_set_start_child(GTK_PANED(split), scroll);
    gtk_paned_set_end_child(GTK_PANED(split), controls);
    gtk_paned_set_resize_end_child(GTK_PANED(split), FALSE);
    gtk_paned_set_shrink_start_child(GTK_PANED(split), FALSE);
    gtk_paned_set_shrink_end_child(GTK_PANED(split), FALSE);
    gtk_paned_set_position(GTK_PANED(split), 240);
    gtk_widget_set_vexpand(split, TRUE);

    gtk_box_append(GTK_BOX(panel), top);
    gtk_box_append(GTK_BOX(panel), split);
    gtk_box_append(GTK_BOX(panel), buttons);

    gtk_shortcut_controller_add_shortcut(
        GTK_SHORTCUT_CONTROLLER(keys),
        gtk_shortcut_new(gtk_keyval_trigger_new(GDK_KEY_Escape, 0), gtk_callback_action_new(on_escape, pe, 0)));
    gtk_widget_add_controller(panel, keys);
    g_signal_connect(panel, "destroy", G_CALLBACK(on_destroy), pe);
    return panel;
}

// The style or the palette changed: the light or dark style is the one now
// shown (both styles stay both), and another palette is the one edited
void palette_editor_refresh(Editor *editor)
{
    PaletteEditor *pe = editor->palette_editor;
    int            style;

    if (!pe)
        return;

    style = adw_style_manager_get_dark(adw_style_manager_get_default()) ? STYLE_DARK : STYLE_LIGHT;

    if (settings.palette && g_strcmp0(settings.palette, pe->id) != 0)
        open_palette(pe, settings.palette);

    if (pe->style != STYLE_BOTH && pe->style != style)
    {
        pe->style    = style;
        pe->updating = TRUE;
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(pe->styles[style]), TRUE);
        pe->updating = FALSE;
    }

    preview(pe);
}

void palette_editor_show(Editor *editor)
{
    PaletteEditor *pe;

    if (editor->palette_editor)
        return;

    // a click on the text, while picking, is taken before the view sees it
    if (!editor->palette_picker)
    {
        editor->palette_picker = gtk_gesture_click_new();
        g_signal_connect(editor->palette_picker, "pressed", G_CALLBACK(on_picked), editor);
        gtk_widget_add_controller(gtk_widget_get_parent(GTK_WIDGET(editor->view)),
                                  GTK_EVENT_CONTROLLER(editor->palette_picker));
        set_picking(editor, FALSE);
    }

    pe                     = g_new0(PaletteEditor, 1);
    pe->editor             = editor;
    pe->panel              = panel_new(pe);
    editor->palette_editor = pe;

    open_palette(pe, settings.palette ? settings.palette : PALETTE_DEFAULT);

    // the style the window shows, so what's edited is what's seen
    pe->style = adw_style_manager_get_dark(adw_style_manager_get_default()) ? STYLE_DARK : STYLE_LIGHT;
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(pe->styles[pe->style]), TRUE);
    gtk_paned_set_end_child(GTK_PANED(editor->palette_split), pe->panel);
    gtk_paned_set_position(GTK_PANED(editor->palette_split), G_MAXINT);
    preview(pe);
    palette_editor_follow_caret(editor);
}

void action_edit_palette(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    (void)action;
    (void)parameter;
    palette_editor_show(data);
}
