// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		search.c
//
//	PURPOSE:	Find and replace, Highlight or Filter, and Go to Line: the bars
//				below the text
//
#include "editor.h"

#define ENTRY_WIDTH 280

//
//	Find and replace: Enter and the arrows find the next or previous match,
//	from the caret
//
static void find(Editor *editor, gboolean backwards)
{
    const char       *text = gtk_editable_get_text(GTK_EDITABLE(editor->search_entry));
    NeatpadFindResult result;

    if (*text == 0)
        return;

    result = neatpad_text_view_find(editor->view, text, backwards, editor->match);

    if (result == NEATPAD_FIND_NOT_FOUND)
        gtk_widget_add_css_class(GTK_WIDGET(editor->search_entry), "error");
    else
        gtk_widget_remove_css_class(GTK_WIDGET(editor->search_entry), "error");

    if (result == NEATPAD_FIND_WRAPPED)
        toast(editor, backwards ? "Wrapped round to the end" : "Wrapped round to the start");
}

// The selection, if it's a match, then on to the next
static void replace(Editor *editor)
{
    const char *text = gtk_editable_get_text(GTK_EDITABLE(editor->search_entry));

    if (*text == 0)
        return;

    neatpad_text_view_replace(editor->view, text, gtk_editable_get_text(GTK_EDITABLE(editor->replace_entry)),
                              editor->match, FALSE);
    find(editor, FALSE);
}

static void replace_all(Editor *editor)
{
    const char *text = gtk_editable_get_text(GTK_EDITABLE(editor->search_entry));
    guint64     count;
    char        message[64];

    if (*text == 0)
        return;

    count = neatpad_text_view_replace(editor->view, text, gtk_editable_get_text(GTK_EDITABLE(editor->replace_entry)),
                                      editor->match, TRUE);

    if (count == 0)
        gtk_widget_add_css_class(GTK_WIDGET(editor->search_entry), "error");

    g_snprintf(message, sizeof(message), "Replaced %" G_GUINT64_FORMAT " %s", count, count == 1 ? "match" : "matches");
    toast(editor, message);
}

static void on_search_activate(GtkSearchEntry *entry, gpointer data)
{
    (void)entry;
    find(data, FALSE);
}

static void on_search_next(GtkSearchEntry *entry, gpointer data)
{
    (void)entry;
    find(data, FALSE);
}

static void on_search_previous(GtkSearchEntry *entry, gpointer data)
{
    (void)entry;
    find(data, TRUE);
}

// Every match is highlighted as the text is typed, as on Win32: with Filter,
// only their lines show
static void show_matches(Editor *editor)
{
    neatpad_text_view_show_matches(editor->view, gtk_editable_get_text(GTK_EDITABLE(editor->search_entry)),
                                   editor->match,
                                   editor->filtering);
}

static void on_search_changed(GtkSearchEntry *entry, gpointer data)
{
    gtk_widget_remove_css_class(GTK_WIDGET(entry), "error");
    show_regex(data, GTK_WIDGET(entry));
    show_matches(data);
}

//
//	A search that's a regular expression (it starts with '/', while Regular
//	Expressions is on): the search entry's magnifier is .* in the accent
//	colour, and an invalid one is in the error style, its tooltip saying why
//
void show_regex(Editor *editor, GtkWidget *entry)
{
    GtkWidget  *icon  = gtk_widget_get_first_child(entry); // the search entry's magnifier
    const char *error = 0;
    gboolean    regex = neatpad_text_view_check_regex(gtk_editable_get_text(GTK_EDITABLE(entry)), editor->match,
                                                      &error);

    if (GTK_IS_IMAGE(icon))
        gtk_image_set_from_icon_name(GTK_IMAGE(icon), regex ? "neatpad-regex-symbolic" : "system-search-symbolic");

    if (regex)
        gtk_widget_add_css_class(entry, "regex");
    else
        gtk_widget_remove_css_class(entry, "regex");

    if (error)
        gtk_widget_add_css_class(entry, "error");
    else
        gtk_widget_remove_css_class(entry, "error");

    gtk_widget_set_tooltip_text(entry, error);
}

//
//	The search options, Match Case, Match Whole Word and Regular Expressions
//	(on at first): the find bar's and Find in Files', each bar's options button
//	a menu of them, shown in the accent colour while they aren't as at first
//
void action_match_option(GSimpleAction *action, GVariant *state, gpointer data)
{
    Editor     *editor = data;
    const char *name   = g_action_get_name(G_ACTION(action));
    guint       option = g_str_equal(name, "match-case")   ? NEATPAD_MATCH_CASE
                         : g_str_equal(name, "whole-word") ? NEATPAD_MATCH_WHOLE_WORD
                                                           : NEATPAD_MATCH_REGEX;

    g_simple_action_set_state(action, state);

    if (g_variant_get_boolean(state))
        editor->match |= option;
    else
        editor->match &= ~option;

    for (size_t i = 0; i < G_N_ELEMENTS(editor->options); i++)
    {
        if (editor->options[i] && editor->match != NEATPAD_MATCH_REGEX)
            gtk_widget_add_css_class(editor->options[i], "options-on");
        else if (editor->options[i])
            gtk_widget_remove_css_class(editor->options[i], "options-on");
    }

    // what's shown found again
    show_regex(editor, GTK_WIDGET(editor->search_entry));

    if (gtk_search_bar_get_search_mode(editor->search_bar))
        show_matches(editor);

    find_files_options_changed(editor->find_files);
}

GtkWidget *search_options(Editor *editor, int bar)
{
    GtkWidget *button = gtk_menu_button_new();
    GMenu     *menu   = g_menu_new();

    g_menu_append(menu, "Match _Case", "win.match-case");
    g_menu_append(menu, "Match _Whole Word", "win.whole-word");
    g_menu_append(menu, "_Regular Expressions", "win.regex");
    gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(button), G_MENU_MODEL(menu));
    gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(button), "emblem-system-symbolic");
    gtk_widget_set_tooltip_text(button, "Search Options");
    gtk_widget_add_css_class(button, "search-options");
    g_object_unref(menu);

    editor->options[bar] = button;
    return button;
}

//
//	How matches show, as Win32's search bar has it: Highlight every match, or
//	Filter to the lines that match. A toggle group where libadwaita has one
//	(1.7), as Win32's pill; two linked toggle buttons before.
//
static void set_filtering(Editor *editor, gboolean filtering)
{
    if (editor->filtering == filtering)
        return;

    editor->filtering = filtering;
    show_matches(editor);
}

#if ADW_CHECK_VERSION(1, 7, 0)
static void on_match_mode(GObject *group, GParamSpec *spec, gpointer data)
{
    (void)spec;
    set_filtering(data, g_strcmp0(adw_toggle_group_get_active_name(ADW_TOGGLE_GROUP(group)), "filter") == 0);
}

static GtkWidget *match_mode(Editor *editor)
{
    GtkWidget *group     = adw_toggle_group_new();
    AdwToggle *highlight = adw_toggle_new();
    AdwToggle *filter    = adw_toggle_new();

    adw_toggle_set_name(highlight, "highlight");
    adw_toggle_set_icon_name(highlight, "neatpad-highlight-symbolic");
    adw_toggle_set_tooltip(highlight, "Highlight Every Match");
    adw_toggle_set_name(filter, "filter");
    adw_toggle_set_icon_name(filter, "neatpad-filter-symbolic");
    adw_toggle_set_tooltip(filter, "Show Only the Lines That Match");

    adw_toggle_group_add(ADW_TOGGLE_GROUP(group), highlight);
    adw_toggle_group_add(ADW_TOGGLE_GROUP(group), filter);
    adw_toggle_group_set_active_name(ADW_TOGGLE_GROUP(group), "highlight");
    gtk_widget_set_valign(group, GTK_ALIGN_CENTER);
    g_signal_connect(group, "notify::active-name", G_CALLBACK(on_match_mode), editor);
    return group;
}
#else
static void on_filter_toggled(GtkToggleButton *button, gpointer data)
{
    set_filtering(data, gtk_toggle_button_get_active(button));
}

static GtkWidget *match_mode(Editor *editor)
{
    GtkWidget *box       = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    GtkWidget *highlight = gtk_toggle_button_new();
    GtkWidget *filter    = gtk_toggle_button_new();

    gtk_button_set_icon_name(GTK_BUTTON(highlight), "neatpad-highlight-symbolic");
    gtk_widget_set_tooltip_text(highlight, "Highlight Every Match");
    gtk_button_set_icon_name(GTK_BUTTON(filter), "neatpad-filter-symbolic");
    gtk_widget_set_tooltip_text(filter, "Show Only the Lines That Match");
    gtk_toggle_button_set_group(GTK_TOGGLE_BUTTON(filter), GTK_TOGGLE_BUTTON(highlight));
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(highlight), TRUE);

    gtk_widget_add_css_class(box, "linked");
    gtk_box_append(GTK_BOX(box), highlight);
    gtk_box_append(GTK_BOX(box), filter);
    g_signal_connect(filter, "toggled", G_CALLBACK(on_filter_toggled), editor);
    return box;
}
#endif

static void on_search_stop(GtkSearchEntry *entry, gpointer data)
{
    Editor *editor = data;

    (void)entry;
    gtk_search_bar_set_search_mode(editor->search_bar, FALSE);
    gtk_widget_grab_focus(GTK_WIDGET(editor->view));
}

static void on_find_next_clicked(GtkButton *button, gpointer data)
{
    (void)button;
    find(data, FALSE);
}

static void on_find_previous_clicked(GtkButton *button, gpointer data)
{
    (void)button;
    find(data, TRUE);
}

static void on_replace_activate(GtkEntry *entry, gpointer data)
{
    (void)entry;
    replace(data);
}

static void on_replace_clicked(GtkButton *button, gpointer data)
{
    (void)button;
    replace(data);
}

static void on_replace_all_clicked(GtkButton *button, gpointer data)
{
    (void)button;
    replace_all(data);
}

//
//	Go to line: a line number, from 1. A line past the indexed part of a large
//	file can't be gone to until indexing gets there, so the bar says so, and
//	its button indexes the file, as Win32's Go to Line does.
//
static TEXT_RESULT typed_line(Editor *editor, guint64 *line)
{
    const char *text = gtk_editable_get_text(GTK_EDITABLE(editor->goto_entry));

    *line = 0;

    if (!g_ascii_string_to_unsigned(text, 10, 1, G_MAXUINT64, line, 0))
        return TDR_FAILED;

    return neatpad_text_view_can_goto_line(editor->view, *line - 1);
}

static void update_goto(Editor *editor)
{
    guint64     line;
    TEXT_RESULT result;
    guint       percent;
    gboolean    indexing;
    guint64     lines;
    char        count[32];
    char        status[100] = "";
    gboolean    past_end;

    if (!gtk_search_bar_get_search_mode(editor->goto_bar))
        return;

    result = typed_line(editor, &line);
    neatpad_text_view_get_index_info(editor->view, &percent, &indexing, &lines);
    format_count(count, sizeof(count), lines ? lines : 1);

    // a line past the index: offer to index the file
    if (result == TDR_PENDING_INDEX && !indexing)
    {
        gtk_button_set_label(editor->goto_button, "Index File");
        gtk_label_set_text(editor->goto_status, "That line hasn't been indexed yet");
        gtk_widget_set_sensitive(GTK_WIDGET(editor->goto_button), TRUE);
        gtk_widget_remove_css_class(GTK_WIDGET(editor->goto_entry), "error");
        return;
    }

    past_end = result == TDR_FAILED && line > 0 && percent == 100;

    if (result == TDR_PENDING_INDEX)
        g_snprintf(status, sizeof(status), "Indexing %u%%\xe2\x80\xa6", percent);
    else if (past_end)
        g_snprintf(status, sizeof(status), "The file has %s lines", count);

    gtk_button_set_label(editor->goto_button, "Go");
    gtk_label_set_text(editor->goto_status, status);
    gtk_widget_set_sensitive(GTK_WIDGET(editor->goto_button), result == TDR_OK);

    if (past_end)
        gtk_widget_add_css_class(GTK_WIDGET(editor->goto_entry), "error");
    else
        gtk_widget_remove_css_class(GTK_WIDGET(editor->goto_entry), "error");
}

static void go_to_line(Editor *editor)
{
    guint64     line;
    TEXT_RESULT result = typed_line(editor, &line);
    gboolean    indexing;

    neatpad_text_view_get_index_info(editor->view, 0, &indexing, 0);

    if (result == TDR_PENDING_INDEX && !indexing)
        neatpad_text_view_index_file(editor->view, TRUE);
    else if (result == TDR_OK && neatpad_text_view_goto_line(editor->view, line - 1))
        gtk_search_bar_set_search_mode(editor->goto_bar, FALSE);

    update_goto(editor);
}

static void on_goto_activate(GtkEntry *entry, gpointer data)
{
    (void)entry;
    go_to_line(data);
}

static void on_goto_clicked(GtkButton *button, gpointer data)
{
    (void)button;
    go_to_line(data);
}

static void on_goto_changed(GtkEditable *entry, gpointer data)
{
    (void)entry;
    update_goto(data);
}

// Indexing has got further: the typed line may be there now
void on_goto_index_changed(NeatpadTextView *view, gpointer data)
{
    (void)view;
    update_goto(data);
}

// Escape closes the bar, back to the text
static gboolean on_goto_key(GtkEventControllerKey *controller, guint keyval, guint keycode, GdkModifierType state,
                            gpointer data)
{
    Editor *editor = data;

    (void)controller;
    (void)keycode;
    (void)state;

    if (keyval != GDK_KEY_Escape)
        return FALSE;

    gtk_search_bar_set_search_mode(editor->goto_bar, FALSE);
    gtk_widget_grab_focus(GTK_WIDGET(editor->view));
    return TRUE;
}

// The find bar, with or without its replace row; only one bar shows at a time
static void show_find(Editor *editor, gboolean replacing)
{
    gtk_search_bar_set_search_mode(editor->goto_bar, FALSE);
    gtk_search_bar_set_search_mode(editor->files_bar, FALSE);
    gtk_widget_set_visible(editor->replace_row, replacing);
    gtk_widget_set_visible(GTK_WIDGET(editor->search_bar), TRUE);
    gtk_search_bar_set_search_mode(editor->search_bar, TRUE);
    gtk_widget_grab_focus(GTK_WIDGET(editor->search_entry));
    gtk_editable_select_region(GTK_EDITABLE(editor->search_entry), 0, -1);
}

static void show_goto(Editor *editor)
{
    gtk_search_bar_set_search_mode(editor->search_bar, FALSE);
    gtk_search_bar_set_search_mode(editor->files_bar, FALSE);
    gtk_widget_set_visible(GTK_WIDGET(editor->goto_bar), TRUE);
    gtk_search_bar_set_search_mode(editor->goto_bar, TRUE);
    gtk_widget_grab_focus(GTK_WIDGET(editor->goto_entry));
    gtk_editable_select_region(GTK_EDITABLE(editor->goto_entry), 0, -1);
    update_goto(editor);
}

// A closed bar is hidden: even folded away, a search bar takes a little room
// below the text
static void on_search_mode(GObject *bar, GParamSpec *spec, gpointer data)
{
    (void)spec;
    (void)data;

    if (!gtk_search_bar_get_search_mode(GTK_SEARCH_BAR(bar)))
        gtk_widget_set_visible(GTK_WIDGET(bar), FALSE);
}

// Closing the find bar shows the whole document again, unhighlighted
static void on_find_mode(GObject *bar, GParamSpec *spec, gpointer data)
{
    Editor *editor = data;

    (void)spec;

    if (gtk_search_bar_get_search_mode(GTK_SEARCH_BAR(bar)))
        show_matches(editor);
    else
        neatpad_text_view_show_matches(editor->view, 0, FALSE, FALSE);
}

void action_find(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    (void)action;
    (void)parameter;
    show_find(data, FALSE);
}

void action_replace(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    (void)action;
    (void)parameter;
    show_find(data, TRUE);
}

void action_find_next(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    (void)action;
    (void)parameter;
    find(data, FALSE);
}

void action_find_previous(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    (void)action;
    (void)parameter;
    find(data, TRUE);
}

void action_go_to_line(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    (void)action;
    (void)parameter;
    show_goto(data);
}

// Ctrl+B: to the bracket that pairs with the one at the caret
void action_matching_bracket(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    Editor *editor = data;

    (void)action;
    (void)parameter;
    neatpad_text_view_jump_to_bracket(editor->view);
}

static void on_find_close_clicked(GtkButton *button, gpointer data)
{
    Editor *editor = data;

    (void)button;
    gtk_search_bar_set_search_mode(editor->search_bar, FALSE);
    gtk_widget_grab_focus(GTK_WIDGET(editor->view));
}

GtkWidget *search_bar(Editor *editor)
{
    GtkWidget *bar         = gtk_search_bar_new();
    GtkWidget *rows        = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    GtkWidget *find_line   = gtk_center_box_new();
    GtkWidget *find_row    = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *close       = gtk_button_new_from_icon_name("window-close-symbolic");
    GtkWidget *replace_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *entry       = gtk_search_entry_new();
    GtkWidget *previous    = gtk_button_new_from_icon_name("go-up-symbolic");
    GtkWidget *next        = gtk_button_new_from_icon_name("go-down-symbolic");
    GtkWidget *matching    = search_options(editor, 0);
    GtkWidget *mode        = match_mode(editor);
    GtkWidget *replacement = gtk_entry_new();
    GtkWidget *one         = gtk_button_new_with_mnemonic("Re_place"); // Alt+R is Regular Expressions
    GtkWidget *all         = gtk_button_new_with_mnemonic("Replace _All");

    gtk_widget_add_css_class(bar, "neatpad-bar");
    gtk_widget_set_size_request(entry, ENTRY_WIDTH, -1);
    gtk_widget_set_size_request(replacement, ENTRY_WIDTH, -1);
    gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(entry), "Search");
    gtk_entry_set_placeholder_text(GTK_ENTRY(replacement), "Replace");
    gtk_entry_set_icon_from_icon_name(GTK_ENTRY(replacement), GTK_ENTRY_ICON_PRIMARY, "edit-find-replace-symbolic");
    gtk_widget_set_tooltip_text(previous, "Previous Match");
    gtk_widget_set_tooltip_text(next, "Next Match");

    gtk_box_append(GTK_BOX(find_row), entry);
    gtk_box_append(GTK_BOX(find_row), previous);
    gtk_box_append(GTK_BOX(find_row), next);
    gtk_box_append(GTK_BOX(find_row), matching);
    gtk_box_append(GTK_BOX(find_row), mode);

    gtk_box_append(GTK_BOX(replace_row), replacement);
    gtk_box_append(GTK_BOX(replace_row), one);
    gtk_box_append(GTK_BOX(replace_row), all);

    // the close button at the end of the find row, level with it, rather than
    // the search bar's own, which is centred on both rows
    gtk_widget_add_css_class(close, "flat");
    gtk_widget_add_css_class(close, "circular");
    gtk_widget_add_css_class(close, "close");
    gtk_widget_set_valign(close, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(close, "Close");
    gtk_center_box_set_center_widget(GTK_CENTER_BOX(find_line), find_row);
    gtk_center_box_set_end_widget(GTK_CENTER_BOX(find_line), close);

    // both rows as wide as the wider one, both centred, so the entries start
    // level whatever the platform's buttons measure
    {
        GtkSizeGroup *width = gtk_size_group_new(GTK_SIZE_GROUP_HORIZONTAL);

        gtk_size_group_add_widget(width, find_row);
        gtk_size_group_add_widget(width, replace_row);
        g_object_unref(width);
    }

    gtk_widget_set_halign(replace_row, GTK_ALIGN_CENTER);
    gtk_widget_set_hexpand(rows, TRUE);
    gtk_box_append(GTK_BOX(rows), find_line);
    gtk_box_append(GTK_BOX(rows), replace_row);

    gtk_search_bar_set_child(GTK_SEARCH_BAR(bar), rows);
    gtk_search_bar_connect_entry(GTK_SEARCH_BAR(bar), GTK_EDITABLE(entry));

    g_signal_connect(entry, "activate", G_CALLBACK(on_search_activate), editor);
    g_signal_connect(entry, "next-match", G_CALLBACK(on_search_next), editor);
    g_signal_connect(entry, "previous-match", G_CALLBACK(on_search_previous), editor);
    g_signal_connect(entry, "search-changed", G_CALLBACK(on_search_changed), editor);
    g_signal_connect(entry, "stop-search", G_CALLBACK(on_search_stop), editor);
    g_signal_connect(previous, "clicked", G_CALLBACK(on_find_previous_clicked), editor);
    g_signal_connect(next, "clicked", G_CALLBACK(on_find_next_clicked), editor);
    g_signal_connect(replacement, "activate", G_CALLBACK(on_replace_activate), editor);
    g_signal_connect(one, "clicked", G_CALLBACK(on_replace_clicked), editor);
    g_signal_connect(all, "clicked", G_CALLBACK(on_replace_all_clicked), editor);
    g_signal_connect(close, "clicked", G_CALLBACK(on_find_close_clicked), editor);

    gtk_widget_set_visible(bar, FALSE);
    g_signal_connect(bar, "notify::search-mode-enabled", G_CALLBACK(on_search_mode), 0);
    g_signal_connect(bar, "notify::search-mode-enabled", G_CALLBACK(on_find_mode), editor);

    editor->search_bar    = GTK_SEARCH_BAR(bar);
    editor->search_entry  = GTK_SEARCH_ENTRY(entry);
    editor->replace_row   = replace_row;
    editor->replace_entry = GTK_ENTRY(replacement);
    return bar;
}

GtkWidget *goto_bar(Editor *editor)
{
    GtkWidget          *bar   = gtk_search_bar_new();
    GtkWidget          *box   = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget          *label = gtk_label_new_with_mnemonic("_Go to Line");
    GtkWidget          *entry = gtk_entry_new();
    GtkWidget          *go     = gtk_button_new_with_label("Go");
    GtkWidget          *status = gtk_label_new("");
    GtkEventController *keys   = gtk_event_controller_key_new();

    gtk_widget_add_css_class(bar, "neatpad-bar");
    gtk_widget_add_css_class(label, "heading");
    gtk_label_set_mnemonic_widget(GTK_LABEL(label), entry);
    gtk_editable_set_width_chars(GTK_EDITABLE(entry), 10);
    gtk_entry_set_placeholder_text(GTK_ENTRY(entry), "Line number");
    gtk_entry_set_input_purpose(GTK_ENTRY(entry), GTK_INPUT_PURPOSE_DIGITS);
    gtk_widget_add_css_class(go, "suggested-action");
    gtk_widget_add_css_class(status, "dim-label");
    gtk_widget_set_margin_start(status, 6);

    gtk_box_append(GTK_BOX(box), label);
    gtk_box_append(GTK_BOX(box), entry);
    gtk_box_append(GTK_BOX(box), go);
    gtk_box_append(GTK_BOX(box), status);
    gtk_search_bar_set_child(GTK_SEARCH_BAR(bar), box);
    gtk_search_bar_set_show_close_button(GTK_SEARCH_BAR(bar), TRUE);

    g_signal_connect(entry, "activate", G_CALLBACK(on_goto_activate), editor);
    g_signal_connect(entry, "changed", G_CALLBACK(on_goto_changed), editor);
    g_signal_connect(go, "clicked", G_CALLBACK(on_goto_clicked), editor);
    g_signal_connect(keys, "key-pressed", G_CALLBACK(on_goto_key), editor);
    gtk_widget_add_controller(bar, keys);

    gtk_widget_set_visible(bar, FALSE);
    g_signal_connect(bar, "notify::search-mode-enabled", G_CALLBACK(on_search_mode), 0);

    editor->goto_bar    = GTK_SEARCH_BAR(bar);
    editor->goto_entry  = GTK_ENTRY(entry);
    editor->goto_button = GTK_BUTTON(go);
    editor->goto_status = GTK_LABEL(status);
    return bar;
}
