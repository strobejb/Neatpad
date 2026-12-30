// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		NeatpadTextView.cpp
//
//	PURPOSE:	The TextView editor as a GTK widget: input goes to the engine,
//				and the engine paints, through TextViewGtk
//
#include "NeatpadTextView.h"
#include "GtkCanvas.h"
#include "TextViewGtk.h"
#include "../TextViewInternal.h"
#include "../../TextDocument/TextRegex.h"

#include <string.h>

// The modifier the widget's shortcuts take: Command on macOS, which comes as
// Meta (GTK's <Primary> is Control there too); Control elsewhere
#ifdef __APPLE__
static const GdkModifierType PRIMARY_MASK = GDK_META_MASK;
#define PRIMARY "<Meta>"
#else
static const GdkModifierType PRIMARY_MASK = GDK_CONTROL_MASK;
#define PRIMARY "<Primary>"
#endif

struct _NeatpadTextView
{
    GtkWidget parent_instance;

    TextViewGtk  *host;
    GtkWidget    *menu; // the context menu
    GtkIMContext *im;

    // What the input method is composing, before it commits it: drawn over
    // the text at the caret, with its own cursor (a character offset)
    char          *preedit;
    PangoAttrList *preeditAttrs;
    int            preeditCursor;
    GdkRectangle   imCursor; // where the input method was last told the caret is

    // GtkScrollable: the adjustments a GtkScrolledWindow gives, which the
    // engine sets and follows: bytes down (where the top line starts), and
    // characters across
    GtkAdjustment      *vadjust;
    GtkAdjustment      *hadjust;
    GtkScrollablePolicy vpolicy;
    GtkScrollablePolicy hpolicy;

    bool   buttonDown;
    double wheel; // smooth scrolling, until it adds up to a notch
};

G_DEFINE_FINAL_TYPE_WITH_CODE(NeatpadTextView, neatpad_text_view, GTK_TYPE_WIDGET,
                              G_IMPLEMENT_INTERFACE(GTK_TYPE_SCROLLABLE, 0))

enum
{
    PROP_0,
    PROP_HADJUSTMENT,
    PROP_VADJUSTMENT,
    PROP_HSCROLL_POLICY,
    PROP_VSCROLL_POLICY
};

// In the order of the engine's TVNOTIFY_* codes
enum
{
    SIGNAL_CURSOR_CHANGED,
    SIGNAL_SELECTION_CHANGED,
    SIGNAL_EDIT_MODE_CHANGED,
    SIGNAL_CHANGED,
    SIGNAL_INDEX_CHANGED,
    SIGNAL_COUNT
};

static guint signals[SIGNAL_COUNT];

void NeatpadTextViewNotify(GtkWidget *widget, unsigned code)
{
    if (code < SIGNAL_COUNT)
        g_signal_emit(widget, signals[code], 0);
}

TextViewGtk *NeatpadTextViewHost(GtkWidget *widget)
{
    return NEATPAD_TEXT_VIEW(widget)->host;
}

static TextView *view_of(NeatpadTextView *self)
{
    return self->host->View();
}

static void set_modifiers(NeatpadTextView *self, GtkEventController *controller)
{
    self->host->SetModifiers(gtk_event_controller_get_current_event_state(controller));
}

//
//	Keys the engine handles itself, as Win32's virtual keys: the rest are
//	text, which the input method commits
//
static uint32_t engine_key(guint keyval)
{
    switch (keyval)
    {
    case GDK_KEY_Left:
    case GDK_KEY_KP_Left:
        return TVK_LEFT;

    case GDK_KEY_Right:
    case GDK_KEY_KP_Right:
        return TVK_RIGHT;

    case GDK_KEY_Up:
    case GDK_KEY_KP_Up:
        return TVK_UP;

    case GDK_KEY_Down:
    case GDK_KEY_KP_Down:
        return TVK_DOWN;

    case GDK_KEY_Home:
    case GDK_KEY_KP_Home:
        return TVK_HOME;

    case GDK_KEY_End:
    case GDK_KEY_KP_End:
        return TVK_END;

    case GDK_KEY_Page_Up:
    case GDK_KEY_KP_Page_Up:
        return TVK_PRIOR;

    case GDK_KEY_Page_Down:
    case GDK_KEY_KP_Page_Down:
        return TVK_NEXT;

    case GDK_KEY_Insert:
    case GDK_KEY_KP_Insert:
        return TVK_INSERT;

    case GDK_KEY_Delete:
    case GDK_KEY_KP_Delete:
        return TVK_DELETE;

    case GDK_KEY_BackSpace:
        return TVK_BACK;

    default:
        return 0;
    }
}

static void show_menu_at_caret(NeatpadTextView *self);

#ifdef __APPLE__
// A selection made by a move, if there's none, then deleted: Option+Backspace
// deletes the word before the caret, Command+Backspace the line before it
static void delete_by_move(NeatpadTextView *self, uint32_t key, GdkModifierType mods)
{
    TextView *view = view_of(self);

    if (view->SelectionSize() == 0)
    {
        self->host->SetModifiers((GdkModifierType)(mods | GDK_SHIFT_MASK));
        view->OnKeyDown(key, 0);
    }

    self->host->SetModifiers((GdkModifierType)0);
    view->OnKeyDown(TVK_BACK, 0);
}

//
//	The Mac's own keys for moving and deleting, as the engine's: Option moves
//	and deletes by word, Command to the line's ends (with Up and Down the
//	document's), and Control+A and Control+E, as Cocoa's text, go to the line's
//	ends. Shift selects as it does on the engine's keys.
//
static gboolean mac_key(NeatpadTextView *self, guint keyval, GdkModifierType state)
{
    TextView        *view   = view_of(self);
    GdkModifierType  shift  = (GdkModifierType)(state & GDK_SHIFT_MASK);
    GdkModifierType  word   = (GdkModifierType)(shift | GDK_CONTROL_MASK);
    bool             option = (state & GDK_ALT_MASK) && !(state & (GDK_META_MASK | GDK_CONTROL_MASK));
    bool             cmd    = (state & GDK_META_MASK) && !(state & (GDK_ALT_MASK | GDK_CONTROL_MASK));
    bool             ctrl   = (state & GDK_CONTROL_MASK) && !(state & (GDK_ALT_MASK | GDK_META_MASK));
    uint32_t         key    = engine_key(keyval);
    GdkModifierType  mods;

    if (option && (key == TVK_LEFT || key == TVK_RIGHT))
    {
        mods = word;
    }
    else if (cmd && (key == TVK_LEFT || key == TVK_RIGHT))
    {
        key  = key == TVK_LEFT ? TVK_HOME : TVK_END;
        mods = shift;
    }
    else if (cmd && (key == TVK_UP || key == TVK_DOWN))
    {
        key  = key == TVK_UP ? TVK_HOME : TVK_END;
        mods = word;
    }
    else if (ctrl && (gdk_keyval_to_lower(keyval) == GDK_KEY_a || gdk_keyval_to_lower(keyval) == GDK_KEY_e))
    {
        key  = gdk_keyval_to_lower(keyval) == GDK_KEY_a ? TVK_HOME : TVK_END;
        mods = shift;
    }
    else if (option && key == TVK_BACK)
    {
        delete_by_move(self, TVK_LEFT, GDK_CONTROL_MASK);
        return TRUE;
    }
    else if (option && key == TVK_DELETE)
    {
        delete_by_move(self, TVK_RIGHT, GDK_CONTROL_MASK);
        return TRUE;
    }
    else if (cmd && key == TVK_BACK)
    {
        delete_by_move(self, TVK_HOME, (GdkModifierType)0);
        return TRUE;
    }
    else
    {
        return FALSE;
    }

    self->host->SetModifiers(mods);
    view->OnKeyDown(key, 0);
    return TRUE;
}
#endif

static gboolean on_key_pressed(GtkEventControllerKey *controller, guint keyval, guint, GdkModifierType state,
                               gpointer data)
{
    NeatpadTextView *self = NEATPAD_TEXT_VIEW(data);
    TextView        *view = view_of(self);
    uint32_t         key  = engine_key(keyval);

    set_modifiers(self, GTK_EVENT_CONTROLLER(controller));

    if (keyval == GDK_KEY_Menu || (keyval == GDK_KEY_F10 && (state & GDK_SHIFT_MASK)))
    {
        show_menu_at_caret(self);
        return TRUE;
    }

#ifdef __APPLE__
    if (mac_key(self, keyval, state))
        return TRUE;
#endif

    if (key)
    {
        view->OnKeyDown(key, 0);
        return TRUE;
    }

    if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter)
    {
        view->OnChar('\r', 0);
        return TRUE;
    }

    // Shift+Tab too, which outdents, rather than moving the focus
    if ((keyval == GDK_KEY_Tab || keyval == GDK_KEY_ISO_Left_Tab) && (state & GDK_CONTROL_MASK) == 0)
    {
        view->OnChar('\t', 0);
        return TRUE;
    }

    // not with Alt too, which leaves Ctrl+Alt+A and the like to the app
    if ((state & PRIMARY_MASK) && !(state & GDK_ALT_MASK))
    {
        // the engine's Ctrl, for undo and redo, which on macOS is Command
        self->host->SetModifiers((GdkModifierType)((state & GDK_SHIFT_MASK) | GDK_CONTROL_MASK));

        switch (gdk_keyval_to_lower(keyval))
        {
        case GDK_KEY_a:
            neatpad_text_view_select_all(self);
            return TRUE;

        case GDK_KEY_c:
            neatpad_text_view_copy(self);
            return TRUE;

        case GDK_KEY_x:
            neatpad_text_view_cut(self);
            return TRUE;

        case GDK_KEY_v:
            neatpad_text_view_paste(self);
            return TRUE;

        // the engine undoes on Ctrl+Z and redoes on Ctrl+Y, as does Shift+Ctrl+Z
        case GDK_KEY_z:
            view->OnKeyDown(state & GDK_SHIFT_MASK ? 'Y' : 'Z', 0);
            return TRUE;

        case GDK_KEY_y:
            view->OnKeyDown('Y', 0);
            return TRUE;
        }
    }

    return FALSE;
}

// Text, as the input method gives it
static void on_commit(GtkIMContext *, const char *text, gpointer data)
{
    view_of(NEATPAD_TEXT_VIEW(data))->OnText(text, (uint32_t)strlen(text));
}

// What it's composing changed (or ended: an empty string)
static void on_preedit_changed(GtkIMContext *im, gpointer data)
{
    NeatpadTextView *self = NEATPAD_TEXT_VIEW(data);

    g_clear_pointer(&self->preedit, g_free);
    g_clear_pointer(&self->preeditAttrs, pango_attr_list_unref);
    gtk_im_context_get_preedit_string(im, &self->preedit, &self->preeditAttrs, &self->preeditCursor);
    gtk_widget_queue_draw(GTK_WIDGET(self));
}

// The text being composed, over the text at the caret on the text's
// background, underlined (as the input method's attributes say, or wholly),
// with a caret of its own
static void draw_preedit(NeatpadTextView *self, GtkSnapshot *snapshot, const GdkRectangle *caret)
{
    PangoLayout    *layout = pango_layout_new(self->host->Context());
    PangoAttrList  *attrs  = pango_attr_list_copy(self->preeditAttrs);
    PangoAttribute *under  = pango_attr_underline_new(PANGO_UNDERLINE_SINGLE);
    const char     *cursor = g_utf8_offset_to_pointer(self->preedit, self->preeditCursor);
    uint32_t        window;
    uint32_t        text;
    uint32_t        caretColour;
    PangoRectangle  logical;
    PangoRectangle  at;
    GdkRGBA         colour;
    float           y;

    if (!attrs)
        attrs = pango_attr_list_new();

    pango_attr_list_insert_before(attrs, under);
    pango_layout_set_font_description(layout, self->host->Font());
    pango_layout_set_text(layout, self->preedit, -1);
    pango_layout_set_attributes(layout, attrs);
    pango_layout_get_pixel_extents(layout, 0, &logical);
    pango_layout_index_to_pos(layout, (int)(cursor - self->preedit), &at);
    self->host->PaletteColours(&window, &text, &caretColour);

    y = (float)caret->y + (float)(caret->height - logical.height) / 2;

    colour = RgbaFromColour(window);
    gtk_snapshot_append_color(snapshot, &colour,
                              RectArg((float)caret->x, (float)caret->y, (float)logical.width + 1, (float)caret->height));

    gtk_snapshot_save(snapshot);
    gtk_snapshot_translate(snapshot, PointArg((float)caret->x, y));
    colour = RgbaFromColour(text);
    gtk_snapshot_append_layout(snapshot, layout, &colour);
    gtk_snapshot_restore(snapshot);

    colour = RgbaFromColour(caretColour);
    gtk_snapshot_append_color(snapshot, &colour,
                              RectArg((float)caret->x + (float)at.x / PANGO_SCALE, (float)caret->y, 1, (float)caret->height));

    pango_attr_list_unref(attrs);
    g_object_unref(layout);
}

//
//	The mouse: GTK keeps sending its motion to the widget while the button is
//	down, also outside it, so dragging a selection past the edge scrolls
//
static void on_pressed(GtkGestureClick *gesture, int presses, double x, double y, gpointer data)
{
    NeatpadTextView *self = NEATPAD_TEXT_VIEW(data);
    int              ex;
    int              ey;

    self->host->EnginePoint(x, y, &ex, &ey);
    gtk_widget_grab_focus(GTK_WIDGET(self));
    gtk_im_context_reset(self->im); // what was being composed is dropped, as the caret moves
    set_modifiers(self, GTK_EVENT_CONTROLLER(gesture));
    self->host->SetMousePosition(ex, ey);
    self->buttonDown = true;

    if (presses == 2)
        view_of(self)->OnLButtonDblClick(0, ex, ey);
    else
        view_of(self)->OnLButtonDown(0, ex, ey);
}

static void on_released(GtkGestureClick *gesture, int, double x, double y, gpointer data)
{
    NeatpadTextView *self = NEATPAD_TEXT_VIEW(data);
    int              ex;
    int              ey;

    self->host->EnginePoint(x, y, &ex, &ey);
    set_modifiers(self, GTK_EVENT_CONTROLLER(gesture));
    self->buttonDown = false;
    view_of(self)->OnLButtonUp(0, ex, ey);
}

static void on_motion(GtkEventControllerMotion *controller, double x, double y, gpointer data)
{
    NeatpadTextView *self = NEATPAD_TEXT_VIEW(data);
    int              ex;
    int              ey;

    self->host->EnginePoint(x, y, &ex, &ey);
    set_modifiers(self, GTK_EVENT_CONTROLLER(controller));
    self->host->SetMousePosition(ex, ey);
    view_of(self)->OnMouseMove(0, ex, ey);
}

// The wheel: a notch is 120, as on Win32. Smooth scrolling adds up to notches.
static gboolean on_scroll(GtkEventControllerScroll *controller, double, double dy, gpointer data)
{
    NeatpadTextView *self = NEATPAD_TEXT_VIEW(data);

    set_modifiers(self, GTK_EVENT_CONTROLLER(controller));
    self->wheel += dy;

    while (self->wheel >= 1 || self->wheel <= -1)
    {
        int notch = self->wheel > 0 ? 1 : -1;

        view_of(self)->OnMouseWheel(-notch * 120);
        self->wheel -= notch;
    }

    return TRUE;
}

//
//	The context menu, as Win32's: the clipboard, undo and redo, Format and
//	select all, each only when it would do something
//
static void show_menu(NeatpadTextView *self, const GdkRectangle *at)
{
    GtkWidget         *widget    = GTK_WIDGET(self);
    TextView          *view      = view_of(self);
    bool               selection = view->SelectionSize() > 0;
    GdkContentFormats *formats   = gdk_clipboard_get_formats(gtk_widget_get_clipboard(widget));

    gtk_widget_grab_focus(widget);

    gtk_widget_action_set_enabled(widget, "text.undo", view->CanUndo());
    gtk_widget_action_set_enabled(widget, "text.redo", view->CanRedo());
    gtk_widget_action_set_enabled(widget, "text.cut", selection);
    gtk_widget_action_set_enabled(widget, "text.copy", selection);
    gtk_widget_action_set_enabled(widget, "text.paste", gdk_content_formats_contain_gtype(formats, G_TYPE_STRING));
    gtk_widget_action_set_enabled(widget, "text.delete", selection);
    gtk_widget_action_set_enabled(widget, "text.toggle-comment", view->CanFormat(TVF_TOGGLECOMMENT));
    gtk_widget_action_set_enabled(widget, "text.align", view->CanFormat(TVF_ALIGN));
    gtk_widget_action_set_enabled(widget, "text.tidy-whitespace", view->CanFormat(TVF_TIDYWHITESPACE));

    gtk_popover_set_pointing_to(GTK_POPOVER(self->menu), at);
    gtk_popover_popup(GTK_POPOVER(self->menu));
}

static void on_menu_pressed(GtkGestureClick *, int, double x, double y, gpointer data)
{
    GdkRectangle at = {(int)x, (int)y, 1, 1};

    show_menu(NEATPAD_TEXT_VIEW(data), &at);
}

// Shift+F10 and the Menu key show it at the caret
static void show_menu_at_caret(NeatpadTextView *self)
{
    GdkRectangle at;

    self->host->CaretRect(&at);
    show_menu(self, &at);
}

static void on_menu_action(GtkWidget *widget, const char *action, GVariant *)
{
    NeatpadTextView *self = NEATPAD_TEXT_VIEW(widget);

    if (g_str_equal(action, "text.undo"))
        neatpad_text_view_undo(self);
    else if (g_str_equal(action, "text.redo"))
        neatpad_text_view_redo(self);
    else if (g_str_equal(action, "text.cut"))
        neatpad_text_view_cut(self);
    else if (g_str_equal(action, "text.copy"))
        neatpad_text_view_copy(self);
    else if (g_str_equal(action, "text.paste"))
        neatpad_text_view_paste(self);
    else if (g_str_equal(action, "text.delete") && view_of(self)->OnClear())
        NeatpadTextViewNotify(widget, TVNOTIFY_CHANGED);
    else if (g_str_equal(action, "text.select-all"))
        neatpad_text_view_select_all(self);
    else if (g_str_equal(action, "text.toggle-comment"))
        neatpad_text_view_format(self, TVF_TOGGLECOMMENT);
    else if (g_str_equal(action, "text.indent"))
        neatpad_text_view_format(self, TVF_INDENT);
    else if (g_str_equal(action, "text.outdent"))
        neatpad_text_view_format(self, TVF_OUTDENT);
    else if (g_str_equal(action, "text.align"))
        neatpad_text_view_format(self, TVF_ALIGN);
    else if (g_str_equal(action, "text.tidy-whitespace"))
        neatpad_text_view_format(self, TVF_TIDYWHITESPACE);
}

// Wider than libadwaita's menus (120px, shortcuts 12px from the text), as Win32's is
static const char menu_css[] = "popover.menu.neatpad-context > contents { min-width: 240px; }\n"
                               "popover.menu.neatpad-context accelerator:dir(ltr) { margin-left: 32px; }\n"
                               "popover.menu.neatpad-context accelerator:dir(rtl) { margin-right: 32px; }\n";

static void add_menu_css(GtkWidget *widget)
{
    static gboolean added = FALSE;
    GtkCssProvider *css;

    if (added)
        return;

    css = gtk_css_provider_new();
    gtk_css_provider_load_from_string(css, menu_css);
    gtk_style_context_add_provider_for_display(gtk_widget_get_display(widget), GTK_STYLE_PROVIDER(css),
                                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);
    added = TRUE;
}

static void append_with_accel(GMenu *menu, const char *label, const char *action, const char *accel)
{
    GMenuItem *item = g_menu_item_new(label, action);

    g_menu_item_set_attribute(item, "accel", "s", accel);
    g_menu_append_item(menu, item);
    g_object_unref(item);
}

static GtkWidget *context_menu(GtkWidget *widget)
{
    GMenu     *model  = g_menu_new();
    GMenu     *undo   = g_menu_new();
    GMenu     *edit   = g_menu_new();
    GMenu     *format = g_menu_new();
    GMenu     *lines  = g_menu_new();
    GMenu     *all    = g_menu_new();
    GMenu     *part[3];
    GMenuItem *item;
    GtkWidget *menu;

    // the menu shows each item's "accel"; Redo shows GNOME's, though Ctrl+Y works too
    item = g_menu_item_new("_Undo", "text.undo");
    g_menu_item_set_attribute(item, "accel", "s", PRIMARY "z");
    g_menu_append_item(undo, item);
    g_object_unref(item);

    item = g_menu_item_new("_Redo", "text.redo");
    g_menu_item_set_attribute(item, "accel", "s", "<Shift>" PRIMARY "z");
    g_menu_append_item(undo, item);
    g_object_unref(item);

    g_menu_append(edit, "Cu_t", "text.cut");
    g_menu_append(edit, "_Copy", "text.copy");
    g_menu_append(edit, "_Paste", "text.paste");
    g_menu_append(edit, "_Delete", "text.delete");
    g_menu_append(all, "Select _All", "text.select-all");

    // the app's shortcuts for them (win.format)
    // in three sections: commenting, indenting, and the rest
    for (GMenu *&section : part)
        section = g_menu_new();

    append_with_accel(part[0], "Toggle _Comment", "text.toggle-comment", PRIMARY "slash");
    append_with_accel(part[1], "_Indent", "text.indent", PRIMARY "bracketright");
    append_with_accel(part[1], "_Outdent", "text.outdent", PRIMARY "bracketleft");
    append_with_accel(part[2], "_Tidy Whitespace", "text.tidy-whitespace", PRIMARY "<Alt>w");
    append_with_accel(part[2], "_Align", "text.align", PRIMARY "<Alt>a");

    for (GMenu *section : part)
    {
        g_menu_append_section(lines, 0, G_MENU_MODEL(section));
        g_object_unref(section);
    }

    g_menu_append_submenu(format, "F_ormat", G_MENU_MODEL(lines));

    g_menu_append_section(model, 0, G_MENU_MODEL(edit));
    g_menu_append_section(model, 0, G_MENU_MODEL(undo));
    g_menu_append_section(model, 0, G_MENU_MODEL(format));
    g_menu_append_section(model, 0, G_MENU_MODEL(all));

    menu = gtk_popover_menu_new_from_model(G_MENU_MODEL(model));
    gtk_popover_set_has_arrow(GTK_POPOVER(menu), FALSE);
    gtk_widget_add_css_class(menu, "neatpad-context");
    add_menu_css(widget);
    gtk_widget_set_halign(menu, GTK_ALIGN_START);
    gtk_widget_set_parent(menu, widget);

    g_object_unref(all);
    g_object_unref(lines);
    g_object_unref(format);
    g_object_unref(edit);
    g_object_unref(undo);
    g_object_unref(model);
    return menu;
}

static void on_focus_enter(GtkEventControllerFocus *, gpointer data)
{
    NeatpadTextView *self = NEATPAD_TEXT_VIEW(data);

    gtk_im_context_focus_in(self->im);
    view_of(self)->OnSetFocus();
}

static void on_focus_leave(GtkEventControllerFocus *, gpointer data)
{
    NeatpadTextView *self = NEATPAD_TEXT_VIEW(data);

    gtk_im_context_focus_out(self->im);
    view_of(self)->OnKillFocus();
}

static void on_vscroll(GtkAdjustment *, gpointer data)
{
    NEATPAD_TEXT_VIEW(data)->host->Scrolled(true);
}

static void on_hscroll(GtkAdjustment *, gpointer data)
{
    NEATPAD_TEXT_VIEW(data)->host->Scrolled(false);
}

//
//	GtkScrollable. Without a scrolled window the view has adjustments of its
//	own, which nothing shows.
//
static void set_adjustment(NeatpadTextView *self, bool vertical, GtkAdjustment *adjustment)
{
    GtkAdjustment **slot = vertical ? &self->vadjust : &self->hadjust;

    if (adjustment && adjustment == *slot)
        return;

    if (*slot)
    {
        g_signal_handlers_disconnect_by_data(*slot, self);
        g_object_unref(*slot);
    }

    *slot = adjustment ? adjustment : gtk_adjustment_new(0, 0, 0, 0, 0, 0);
    g_object_ref_sink(*slot);
    g_signal_connect(*slot, "value-changed", G_CALLBACK(vertical ? on_vscroll : on_hscroll), self);

    self->host->AttachScrollbars(self->vadjust, self->hadjust);

    // the engine sets the new adjustment's range as it's sized
    gtk_widget_queue_allocate(GTK_WIDGET(self));
}

static void neatpad_text_view_set_property(GObject *object, guint id, const GValue *value, GParamSpec *spec)
{
    NeatpadTextView *self = NEATPAD_TEXT_VIEW(object);

    switch (id)
    {
    case PROP_HADJUSTMENT:
        set_adjustment(self, false, GTK_ADJUSTMENT(g_value_get_object(value)));
        break;

    case PROP_VADJUSTMENT:
        set_adjustment(self, true, GTK_ADJUSTMENT(g_value_get_object(value)));
        break;

    case PROP_HSCROLL_POLICY:
        self->hpolicy = (GtkScrollablePolicy)g_value_get_enum(value);
        break;

    case PROP_VSCROLL_POLICY:
        self->vpolicy = (GtkScrollablePolicy)g_value_get_enum(value);
        break;

    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, id, spec);
    }
}

static void neatpad_text_view_get_property(GObject *object, guint id, GValue *value, GParamSpec *spec)
{
    NeatpadTextView *self = NEATPAD_TEXT_VIEW(object);

    switch (id)
    {
    case PROP_HADJUSTMENT:
        g_value_set_object(value, self->hadjust);
        break;

    case PROP_VADJUSTMENT:
        g_value_set_object(value, self->vadjust);
        break;

    case PROP_HSCROLL_POLICY:
        g_value_set_enum(value, self->hpolicy);
        break;

    case PROP_VSCROLL_POLICY:
        g_value_set_enum(value, self->vpolicy);
        break;

    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, id, spec);
    }
}

//
//	The widget: the text area. A GtkScrolledWindow round it has the scrollbars.
//
static void neatpad_text_view_measure(GtkWidget *, GtkOrientation orientation, int, int *minimum, int *natural,
                                      int *minimum_baseline, int *natural_baseline)
{
    *minimum          = 64;
    *natural          = orientation == GTK_ORIENTATION_HORIZONTAL ? 640 : 480;
    *minimum_baseline = -1;
    *natural_baseline = -1;
}

// The engine sets the adjustments' ranges for its size
static void neatpad_text_view_size_allocate(GtkWidget *widget, int width, int height, int)
{
    NeatpadTextView *self = NEATPAD_TEXT_VIEW(widget);

    self->host->Resize(width, height);
    gtk_popover_present(GTK_POPOVER(self->menu));
}

// The text, then what the input method is composing at the caret; and the
// input method is told where the caret is, for its candidates, as it moves
static void neatpad_text_view_snapshot(GtkWidget *widget, GtkSnapshot *snapshot)
{
    NeatpadTextView *self = NEATPAD_TEXT_VIEW(widget);
    GdkRectangle     caret;

    self->host->Snapshot(snapshot);
    self->host->CaretRect(&caret);

    if (caret.x != self->imCursor.x || caret.y != self->imCursor.y || caret.height != self->imCursor.height)
    {
        self->imCursor = caret;
        gtk_im_context_set_cursor_location(self->im, &caret);
    }

    if (self->preedit && self->preedit[0])
        draw_preedit(self, snapshot, &caret);
}

static void neatpad_text_view_dispose(GObject *object)
{
    NeatpadTextView *self = NEATPAD_TEXT_VIEW(object);

    delete self->host;
    self->host = 0;

    g_clear_pointer(&self->menu, gtk_widget_unparent);

    for (GtkAdjustment **adjustment : {&self->vadjust, &self->hadjust})
    {
        if (*adjustment)
            g_signal_handlers_disconnect_by_data(*adjustment, self);

        g_clear_object(adjustment);
    }

    if (self->im)
        gtk_im_context_set_client_widget(self->im, 0);

    g_clear_object(&self->im);
    g_clear_pointer(&self->preedit, g_free);
    g_clear_pointer(&self->preeditAttrs, pango_attr_list_unref);

    G_OBJECT_CLASS(neatpad_text_view_parent_class)->dispose(object);
}

// The built-in palettes, compiled in and registered as the class is made
extern "C" void neatpad_palettes_register_resource(void);

static void neatpad_text_view_class_init(NeatpadTextViewClass *klass)
{
    neatpad_palettes_register_resource();

    GObjectClass   *object_class = G_OBJECT_CLASS(klass);
    GtkWidgetClass *widget_class = GTK_WIDGET_CLASS(klass);

    object_class->dispose       = neatpad_text_view_dispose;
    object_class->set_property  = neatpad_text_view_set_property;
    object_class->get_property  = neatpad_text_view_get_property;
    widget_class->measure       = neatpad_text_view_measure;
    widget_class->size_allocate = neatpad_text_view_size_allocate;
    widget_class->snapshot      = neatpad_text_view_snapshot;

    const char *names[SIGNAL_COUNT] = {"cursor-changed", "selection-changed", "edit-mode-changed", "changed",
                                       "index-changed"};

    for (int i = 0; i < SIGNAL_COUNT; i++)
        signals[i] = g_signal_new(names[i], G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0, 0, 0, 0, G_TYPE_NONE, 0);

    gtk_widget_class_set_css_name(widget_class, "neatpadtextview");

    g_object_class_override_property(object_class, PROP_HADJUSTMENT, "hadjustment");
    g_object_class_override_property(object_class, PROP_VADJUSTMENT, "vadjustment");
    g_object_class_override_property(object_class, PROP_HSCROLL_POLICY, "hscroll-policy");
    g_object_class_override_property(object_class, PROP_VSCROLL_POLICY, "vscroll-policy");

    const char *actions[] = {"text.undo",      "text.redo",           "text.cut",    "text.copy",    "text.paste",
                             "text.delete",    "text.select-all",     "text.indent", "text.outdent", "text.align",
                             "text.toggle-comment", "text.tidy-whitespace"};

    for (const char *action : actions)
        gtk_widget_class_install_action(widget_class, action, 0, on_menu_action);
}

static void neatpad_text_view_init(NeatpadTextView *self)
{
    GtkWidget          *widget = GTK_WIDGET(self);
    GtkEventController *key    = gtk_event_controller_key_new();
    GtkEventController *motion = gtk_event_controller_motion_new();
    GtkEventController *scroll = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_VERTICAL);
    GtkEventController *focus  = gtk_event_controller_focus_new();
    GtkGesture         *click  = gtk_gesture_click_new();
    GtkGesture         *right  = gtk_gesture_click_new();

    gtk_widget_set_focusable(widget, TRUE);
    gtk_widget_set_cursor_from_name(widget, "text");

    self->buttonDown = false;
    self->wheel      = 0;
    self->host       = new TextViewGtk(widget);

    // files under 16 MB are read into memory and closed, as Win32 Neatpad's
    // InMemoryLimit does: others can write them, which nothing stops here
    view_of(self)->FileDoc()->set_in_memory_limit(16 * 1024 * 1024);

    self->vadjust = 0;
    self->hadjust = 0;
    self->vpolicy = GTK_SCROLL_MINIMUM;
    self->hpolicy = GTK_SCROLL_MINIMUM;
    set_adjustment(self, true, 0);
    set_adjustment(self, false, 0);
    neatpad_text_view_set_scheme(self, FALSE, 0);

    self->im = gtk_im_multicontext_new();
    gtk_im_context_set_client_widget(self->im, widget);
    g_signal_connect(self->im, "commit", G_CALLBACK(on_commit), self);
    g_signal_connect(self->im, "preedit-changed", G_CALLBACK(on_preedit_changed), self);
    self->preedit       = 0;
    self->preeditAttrs  = 0;
    self->preeditCursor = 0;
    self->imCursor      = {-1, -1, 0, 0};

    gtk_event_controller_key_set_im_context(GTK_EVENT_CONTROLLER_KEY(key), self->im);
    g_signal_connect(key, "key-pressed", G_CALLBACK(on_key_pressed), self);
    gtk_widget_add_controller(widget, key);

    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_PRIMARY);
    g_signal_connect(click, "pressed", G_CALLBACK(on_pressed), self);
    g_signal_connect(click, "released", G_CALLBACK(on_released), self);
    gtk_widget_add_controller(widget, GTK_EVENT_CONTROLLER(click));

    self->menu = context_menu(widget);
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(right), GDK_BUTTON_SECONDARY);
    g_signal_connect(right, "pressed", G_CALLBACK(on_menu_pressed), self);
    gtk_widget_add_controller(widget, GTK_EVENT_CONTROLLER(right));

    g_signal_connect(motion, "motion", G_CALLBACK(on_motion), self);
    gtk_widget_add_controller(widget, motion);

    g_signal_connect(scroll, "scroll", G_CALLBACK(on_scroll), self);
    gtk_widget_add_controller(widget, scroll);

    g_signal_connect(focus, "enter", G_CALLBACK(on_focus_enter), self);
    g_signal_connect(focus, "leave", G_CALLBACK(on_focus_leave), self);
    gtk_widget_add_controller(widget, focus);
}

//
//	The API
//
GtkWidget *neatpad_text_view_new(void)
{
    return GTK_WIDGET(g_object_new(NEATPAD_TYPE_TEXT_VIEW, 0));
}

gboolean neatpad_text_view_open_file(NeatpadTextView *view, const char *filename)
{
    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), FALSE);

    return view_of(view)->OpenFile(filename, -1, false) != 0;
}

gboolean neatpad_text_view_tail_file(NeatpadTextView *view, const char *filename)
{
    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), FALSE);

    return view_of(view)->TailFile(filename) != 0;
}

gboolean neatpad_text_view_update_tail(NeatpadTextView *view)
{
    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), FALSE);

    return view_of(view)->UpdateTail();
}

void neatpad_text_view_new_file(NeatpadTextView *view)
{
    g_return_if_fail(NEATPAD_IS_TEXT_VIEW(view));

    view_of(view)->ClearFile();
    NeatpadTextViewNotify(GTK_WIDGET(view), TVNOTIFY_CHANGED);
}

gboolean neatpad_text_view_save_file(NeatpadTextView *view, const char *filename, guint encoding, gboolean bom,
                                     guint line_break)
{
    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), FALSE);

    if (!view_of(view)->SaveFile(filename, encoding, bom != FALSE, line_break))
        return FALSE;

    NeatpadTextViewNotify(GTK_WIDGET(view), TVNOTIFY_CHANGED);
    return TRUE;
}

guint neatpad_text_view_get_format(NeatpadTextView *view)
{
    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), NCP_UTF8);

    return (guint)view_of(view)->FileDoc()->getformat();
}

gboolean neatpad_text_view_get_bom(NeatpadTextView *view)
{
    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), FALSE);

    return view_of(view)->FileDoc()->has_bom();
}

gboolean neatpad_text_view_save_state(NeatpadTextView *view, const char *directory, const char *filename,
                                      gboolean preserve_sources)
{
    TextViewRecovery state = {};

    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), FALSE);

    state.directory       = directory;
    state.filename        = filename ? filename : "";
    state.preserveSources = preserve_sources != FALSE;

    return view_of(view)->SaveState(&state);
}

gboolean neatpad_text_view_load_state(NeatpadTextView *view, const char *directory, char **filename,
                                      gboolean *original_unavailable)
{
    TextViewRecovery state = {};
    bool             ok;

    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), FALSE);

    state.directory = directory;
    ok              = view_of(view)->LoadState(&state);

    if (filename)
        *filename = ok ? g_strdup(state.filename.c_str()) : 0;

    if (original_unavailable)
        *original_unavailable = state.originalUnavailable;

    if (ok)
        NeatpadTextViewNotify(GTK_WIDGET(view), TVNOTIFY_CHANGED);

    return ok;
}

char *neatpad_text_view_state_filename(const char *directory)
{
    std::string filename;

    g_return_val_if_fail(directory, 0);

    return TextView::StateFilename(directory, filename) ? g_strdup(filename.c_str()) : 0;
}

gboolean neatpad_text_view_get_modified(NeatpadTextView *view)
{
    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), FALSE);

    return view_of(view)->FileDoc()->modified();
}

const char *neatpad_text_view_get_encoding(NeatpadTextView *view)
{
    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), "");

    switch (view_of(view)->FileDoc()->getformat())
    {
    case NCP_ASCII:
        return "ASCII";

    case NCP_UTF8:
        return "UTF-8";

    case NCP_UTF16:
        return "UTF-16 LE";

    case NCP_UTF16BE:
        return "UTF-16 BE";

    case NCP_UTF32:
        return "UTF-32 LE";

    case NCP_UTF32BE:
        return "UTF-32 BE";
    }

    return "";
}

guint neatpad_text_view_get_line_format(NeatpadTextView *view)
{
    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), 0);

    return (guint)view_of(view)->LineFormat();
}

gboolean neatpad_text_view_get_doc_stats(NeatpadTextView *view, NeatpadDocStats *stats)
{
    TextViewDocStats engine = {};

    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), FALSE);

    if (!view_of(view)->GetDocStats(&engine))
        return FALSE;

    stats->bytes             = engine.byte_count;
    stats->chars             = engine.char_count;
    stats->selected_bytes    = engine.sel_byte_count;
    stats->selected_chars    = engine.sel_char_count;
    stats->chars_known       = engine.char_count_known;
    stats->line_endings_seen = engine.linebreaks_seen;
    return TRUE;
}

void neatpad_text_view_get_index_info(NeatpadTextView *view, guint *percent, gboolean *indexing, guint64 *lines)
{
    TextViewIndexInfo info = {};

    g_return_if_fail(NEATPAD_IS_TEXT_VIEW(view));

    view_of(view)->FillIndexInfo(&info);

    if (percent)
        *percent = info.nPercent;

    if (indexing)
        *indexing = info.fIndexing;

    if (lines)
        *lines = info.nLineCount;
}

void neatpad_text_view_index_file(NeatpadTextView *view, gboolean index)
{
    g_return_if_fail(NEATPAD_IS_TEXT_VIEW(view));

    view_of(view)->IndexFile(index != FALSE);
}

gboolean neatpad_text_view_check_regex(const char *text, guint match, const char **error)
{
    const TextRegex *pattern = TextRegex::get(text, text ? (uint32_t)strlen(text) : 0, (match & NEATPAD_MATCH_REGEX) != 0,
                                              (match & NEATPAD_MATCH_CASE) != 0,
                                              (match & NEATPAD_MATCH_WHOLE_WORD) != 0);

    if (error)
        *error = pattern && !pattern->valid() ? pattern->error() : 0;

    return pattern != 0;
}

NeatpadFindResult neatpad_text_view_find(NeatpadTextView *view, const char *text, gboolean backwards, guint match)
{
    TextViewFind find = {};

    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), NEATPAD_FIND_NOT_FOUND);

    find.text      = text;
    find.length    = (uint32_t)strlen(text);
    find.backwards = backwards != FALSE;
    find.wrap      = true;
    find.matchcase = (match & NEATPAD_MATCH_CASE) != 0;
    find.wholeword = (match & NEATPAD_MATCH_WHOLE_WORD) != 0;
    find.regex     = (match & NEATPAD_MATCH_REGEX) != 0;

    switch (view_of(view)->FindText(&find))
    {
    case TVFR_FOUND:
        return NEATPAD_FIND_FOUND;

    case TVFR_FOUNDWRAPPED:
        return NEATPAD_FIND_WRAPPED;

    default:
        return NEATPAD_FIND_NOT_FOUND;
    }
}

guint64 neatpad_text_view_replace(NeatpadTextView *view, const char *text, const char *replacement, guint match,
                                  gboolean all)
{
    TextViewFind find = {};

    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), 0);

    find.text          = text;
    find.length        = (uint32_t)strlen(text);
    find.matchcase     = (match & NEATPAD_MATCH_CASE) != 0;
    find.wholeword     = (match & NEATPAD_MATCH_WHOLE_WORD) != 0;
    find.regex         = (match & NEATPAD_MATCH_REGEX) != 0;
    find.replace       = replacement;
    find.replacelength = (uint32_t)strlen(replacement);

    return view_of(view)->ReplaceText(&find, all != FALSE);
}

gboolean neatpad_text_view_convert_line_endings(NeatpadTextView *view, guint format)
{
    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), FALSE);

    if (format == 0)
        format = (guint)view_of(view)->LineFormat();

    return view_of(view)->ConvertLineBreaks(format);
}

void neatpad_text_view_set_long_line(NeatpadTextView *view, guint column)
{
    g_return_if_fail(NEATPAD_IS_TEXT_VIEW(view));

    view_of(view)->SetLongLine((int)column);
    gtk_widget_queue_draw(GTK_WIDGET(view));
}

void neatpad_text_view_show_matches(NeatpadTextView *view, const char *text, guint match, gboolean filter)
{
    TextViewFind find = {};

    g_return_if_fail(NEATPAD_IS_TEXT_VIEW(view));

    find.text      = text;
    find.length    = text ? (uint32_t)strlen(text) : 0;
    find.matchcase = (match & NEATPAD_MATCH_CASE) != 0;
    find.wholeword = (match & NEATPAD_MATCH_WHOLE_WORD) != 0;
    find.regex     = (match & NEATPAD_MATCH_REGEX) != 0;

    view_of(view)->ShowMatches(find.length ? &find : 0, filter != FALSE);
    gtk_widget_queue_draw(GTK_WIDGET(view));
}

void neatpad_text_view_set_filter_context(NeatpadTextView *view, guint lines)
{
    g_return_if_fail(NEATPAD_IS_TEXT_VIEW(view));

    view_of(view)->SetFilterContext(lines);
}

void neatpad_text_view_set_line_spacing(NeatpadTextView *view, guint above, guint below)
{
    g_return_if_fail(NEATPAD_IS_TEXT_VIEW(view));

    view_of(view)->SetLineSpacing((int)above, (int)below);
    gtk_widget_queue_draw(GTK_WIDGET(view));
}

gboolean neatpad_text_view_goto_line(NeatpadTextView *view, guint64 line)
{
    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), FALSE);

    if (view_of(view)->GotoLine(line, true) != TDR_OK)
        return FALSE;

    gtk_widget_grab_focus(GTK_WIDGET(view));
    return TRUE;
}

TEXT_RESULT neatpad_text_view_can_goto_line(NeatpadTextView *view, guint64 line)
{
    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), TDR_FAILED);

    return view_of(view)->GotoLine(line, false);
}

void neatpad_text_view_set_font(NeatpadTextView *view, const char *font)
{
    g_return_if_fail(NEATPAD_IS_TEXT_VIEW(view));

    view->host->SetFont(font);
}

void neatpad_text_view_set_tab_width(NeatpadTextView *view, guint width)
{
    g_return_if_fail(NEATPAD_IS_TEXT_VIEW(view));

    view_of(view)->SetTabWidth(width);
}

// A built-in palette's text (palettes.gresource.xml)
static std::string builtin_palette(const char *name)
{
    char       *path = g_strconcat(NEATPAD_PALETTES "/", name, ".palette", NULL);
    GBytes     *bytes;
    std::string text;

    bytes = g_resources_lookup_data(path, G_RESOURCE_LOOKUP_FLAGS_NONE, 0);

    if (bytes)
    {
        text.assign((const char *)g_bytes_get_data(bytes, 0), g_bytes_get_size(bytes));
        g_bytes_unref(bytes);
    }

    g_free(path);
    return text;
}

//
//	A palette over Adwaita's, for the style and the accent colour. The text's
//	colours, its background and the caret are the padding's too.
//
void neatpad_text_view_set_palette(NeatpadTextView *view, const char *palette, gboolean dark, const GdkRGBA *accent)
{
    std::vector<std::string> palettes = {builtin_palette("adwaita")};
    TextPalette              resolved;
    uint32_t                 colour;

    g_return_if_fail(NEATPAD_IS_TEXT_VIEW(view));

    if (palette)
        palettes.push_back(palette);

    colour = accent ? TV_RGB((int)(accent->red * 255 + 0.5), (int)(accent->green * 255 + 0.5),
                             (int)(accent->blue * 255 + 0.5))
                    : TV_RGB(0x35, 0x84, 0xe4);

    ResolvePalette(palettes, dark, colour, &resolved);
    view_of(view)->SetPalette(resolved);
    view->host->SetPalette(resolved.colours[TXC_BACKGROUND], resolved.colours[TXC_FOREGROUND], resolved.caret);
    view->host->windowColours = resolved.window;
    view->host->palette       = resolved;
}

void neatpad_text_view_set_scheme(NeatpadTextView *view, gboolean dark, const GdkRGBA *accent)
{
    neatpad_text_view_set_palette(view, 0, dark, accent);
}

static GdkRGBA rgba_of(uint32_t colour)
{
    GdkRGBA rgba = {(colour & 0xff) / 255.0f, ((colour >> 8) & 0xff) / 255.0f, ((colour >> 16) & 0xff) / 255.0f, 1};

    return rgba;
}

gboolean neatpad_text_view_get_window_colour(NeatpadTextView *view, const char *key, GdkRGBA *colour)
{
    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), FALSE);

    auto found = view->host->windowColours.find(key);

    if (found == view->host->windowColours.end())
        return FALSE;

    *colour = rgba_of(found->second);
    return TRUE;
}

gboolean neatpad_text_view_get_palette_colour(NeatpadTextView *view, const char *key, GdkRGBA *colour,
                                             gboolean *bold, gboolean *italic)
{
    uint32_t value;
    bool     b;
    bool     i;

    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), FALSE);

    if (!PaletteKeyColour(view->host->palette, key, &value, &b, &i))
        return FALSE;

    *colour = rgba_of(value);

    if (bold)
        *bold = b;

    if (italic)
        *italic = i;

    return TRUE;
}

const char *neatpad_text_view_palette_key_at_caret(NeatpadTextView *view)
{
    GdkRectangle caret;
    const char  *key;
    double       y;

    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), "background");

    // the character after the caret, or at the end of a line, the one before
    view->host->CaretRect(&caret);
    y   = caret.y + caret.height / 2.0;
    key = neatpad_text_view_palette_key_at(view, caret.x + 1, y);

    if ((g_str_equal(key, "background") || g_str_equal(key, "current-line")) && caret.x > 1)
    {
        const char *before = neatpad_text_view_palette_key_at(view, caret.x - 2, y);

        if (!g_str_equal(before, "margin") && !g_str_equal(before, "line-number-text"))
            key = before;
    }

    return key;
}

const char *neatpad_text_view_palette_key_at(NeatpadTextView *view, double x, double y)
{
    int ex;
    int ey;

    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), "background");

    view->host->EnginePoint(x, y, &ex, &ey);
    return view_of(view)->PaletteKeyAt(ex, ey);
}

void neatpad_text_view_get_colour(NeatpadTextView *view, guint index, GdkRGBA *colour)
{
    g_return_if_fail(NEATPAD_IS_TEXT_VIEW(view));
    g_return_if_fail(index < TXC_MAX_COLOURS);

    *colour = rgba_of(view_of(view)->GetColour(index));
}

int neatpad_text_view_choose_syntax(NeatpadTextView *view, const char *const *definitions, int count,
                                    const char *filename)
{
    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), -1);

    return view_of(view)->ChooseSyntax(definitions, count, filename);
}

gboolean neatpad_text_view_set_syntax(NeatpadTextView *view, const char *definition)
{
    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), FALSE);

    return view_of(view)->SetSyntax(definition);
}

char *neatpad_text_view_check_syntax(const char *definition)
{
    SyntaxDefinition read;
    std::string      error;

    g_return_val_if_fail(definition, 0);

    return ParseSyntax(definition, &read, &error) ? 0 : g_strdup(error.c_str());
}

void neatpad_text_view_set_style(NeatpadTextView *view, guint mask, guint styles)
{
    g_return_if_fail(NEATPAD_IS_TEXT_VIEW(view));

    view_of(view)->SetStyle(mask, styles);
    gtk_widget_queue_draw(GTK_WIDGET(view));
}

void neatpad_text_view_get_cursor(NeatpadTextView *view, guint64 *line, guint64 *column, gboolean *line_known)
{
    TextViewCursorInfo info;

    g_return_if_fail(NEATPAD_IS_TEXT_VIEW(view));

    view_of(view)->FillCursorInfo(&info);

    if (line)
        *line = info.nLineNo;

    if (column)
        *column = view_of(view)->CursorCharColumn();

    if (line_known)
        *line_known = info.fLineNoKnown;
}

// Undo and redo, telling whoever listens that the text changed
static gboolean undone(NeatpadTextView *view, bool done)
{
    if (done)
        NeatpadTextViewNotify(GTK_WIDGET(view), TVNOTIFY_CHANGED);

    return done;
}

gboolean neatpad_text_view_undo(NeatpadTextView *view)
{
    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), FALSE);

    return undone(view, view_of(view)->Undo());
}

gboolean neatpad_text_view_redo(NeatpadTextView *view)
{
    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), FALSE);

    return undone(view, view_of(view)->Redo());
}

gboolean neatpad_text_view_jump_to_bracket(NeatpadTextView *view)
{
    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), FALSE);

    return view_of(view)->JumpToBracket();
}

gboolean neatpad_text_view_format(NeatpadTextView *view, guint action)
{
    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), FALSE);

    return view_of(view)->Format(action);
}

gboolean neatpad_text_view_can_undo(NeatpadTextView *view)
{
    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), FALSE);

    return view_of(view)->CanUndo();
}

gboolean neatpad_text_view_can_redo(NeatpadTextView *view)
{
    g_return_val_if_fail(NEATPAD_IS_TEXT_VIEW(view), FALSE);

    return view_of(view)->CanRedo();
}

void neatpad_text_view_cut(NeatpadTextView *view)
{
    g_return_if_fail(NEATPAD_IS_TEXT_VIEW(view));

    undone(view, view_of(view)->OnCut());
}

void neatpad_text_view_copy(NeatpadTextView *view)
{
    g_return_if_fail(NEATPAD_IS_TEXT_VIEW(view));

    view_of(view)->OnCopy();
}

// GTK reads the clipboard asynchronously: the text is pasted once it's here
static void on_clipboard_text(GObject *source, GAsyncResult *result, gpointer data)
{
    NeatpadTextView *view = NEATPAD_TEXT_VIEW(data);
    char            *text = gdk_clipboard_read_text_finish(GDK_CLIPBOARD(source), result, 0);

    if (text && view->host)
    {
        GdkContentFormats *formats = gdk_clipboard_get_formats(GDK_CLIPBOARD(source));

        view->host->Paste(text, gdk_content_formats_contain_mime_type(formats, NEATPAD_CLIPBOARD_LINES));
        NeatpadTextViewNotify(GTK_WIDGET(view), TVNOTIFY_CHANGED);
    }

    g_free(text);
    g_object_unref(view);
}

void neatpad_text_view_paste(NeatpadTextView *view)
{
    g_return_if_fail(NEATPAD_IS_TEXT_VIEW(view));

    gdk_clipboard_read_text_async(gtk_widget_get_clipboard(GTK_WIDGET(view)), 0, on_clipboard_text,
                                  g_object_ref(view));
}

void neatpad_text_view_select_all(NeatpadTextView *view)
{
    g_return_if_fail(NEATPAD_IS_TEXT_VIEW(view));

    view_of(view)->SelectAll();
}
