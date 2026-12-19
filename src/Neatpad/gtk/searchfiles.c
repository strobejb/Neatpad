// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		searchfiles.c
//
//	PURPOSE:	Find in Files (Ctrl+Shift+F): a bar like the find bar, in its
//				place below the text, that searches the folder's files
//				(FileSearch). While it's open the folder panel shows the
//				matches in the tree's place; closing it brings the tree back.
//				Enter and the arrows go to the next or previous match, opening
//				its file.
//
#include <string.h>

#include "FileSearch.h"
#include "editor.h"

#define ENTRY_WIDTH 280
#define MATCHES_MAX 2000 // the most matches found

struct FindInFiles
{
    Editor          *editor;
    GtkSearchBar    *bar;
    GtkEditable     *entry;
    GtkEditable     *patterns;  // the files to search: "*.c, !build/"
    guint            typing;    // a search once the patterns' typing pauses
    GtkToggleButton *match_case;
    GtkWidget       *results;   // in the folder panel while the bar's open: a summary above the matches
    GtkLabel        *summary;
    GtkListBox      *list;
    GPtrArray       *rows;      // each match's row
    FileSearch      *found;
    char            *folder;    // the folder found in
    int              current;   // the match gone to, or -1
    gboolean         jumping;   // to the current match, once the file's indexed that far
    gboolean         stepping;  // Enter, before the search was done: on to the first match once it is
    gboolean         hid_panel; // the panel was hidden when the bar opened, and will be again
    GCancellable    *cancel;    // the search going on
    volatile int    *stop;
};

// What the search's thread has, which it owns
typedef struct
{
    char        *folder;
    char        *text;
    char        *patterns;
    gboolean     match_case;
    gboolean     hidden;
    volatile int stop;
} Searching;

//
//	Searching, in a thread: each time the text or Match Case changes
//
static void searching_free(gpointer data)
{
    Searching *searching = data;

    g_free(searching->folder);
    g_free(searching->text);
    g_free(searching->patterns);
    g_free(searching);
}

static void search_files(GTask *task, gpointer source, gpointer data, GCancellable *cancel)
{
    Searching *searching = data;

    (void)source;
    (void)cancel;

    g_task_return_pointer(task,
                          filesearch_run(searching->folder, searching->text, searching->patterns, searching->match_case,
                                         searching->hidden, &searching->stop, MATCHES_MAX),
                          (GDestroyNotify)filesearch_free);
}

static void stop_searching(FindInFiles *files)
{
    if (files->cancel)
    {
        *files->stop = 1;
        g_cancellable_cancel(files->cancel);
        g_clear_object(&files->cancel);
    }
}

// Each match in the text shown highlighted, as the find bar shows them
static void show_matches(FindInFiles *files)
{
    neatpad_text_view_show_matches(files->editor->view, gtk_editable_get_text(files->entry),
                                   gtk_toggle_button_get_active(files->match_case), FALSE);
}

static GtkWidget *file_row(const char *path)
{
    GtkWidget  *row    = gtk_list_box_row_new();
    GtkWidget  *box    = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    const char *slash  = strrchr(path, '/');
    GtkWidget  *name   = gtk_label_new(slash ? slash + 1 : path);
    char       *where  = slash ? g_strndup(path, slash - path) : g_strdup("");
    GtkWidget  *folder = gtk_label_new(where);

    gtk_widget_add_css_class(name, "heading");
    gtk_widget_add_css_class(folder, "dim-label");
    gtk_widget_add_css_class(folder, "caption");
    gtk_label_set_ellipsize(GTK_LABEL(name), PANGO_ELLIPSIZE_END);
    gtk_label_set_ellipsize(GTK_LABEL(folder), PANGO_ELLIPSIZE_START);
    gtk_label_set_xalign(GTK_LABEL(folder), 0);
    gtk_widget_set_hexpand(folder, TRUE);
    gtk_box_append(GTK_BOX(box), name);
    gtk_box_append(GTK_BOX(box), folder);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), FALSE);
    gtk_list_box_row_set_selectable(GTK_LIST_BOX_ROW(row), FALSE);
    gtk_widget_set_tooltip_text(row, path);
    gtk_widget_add_css_class(row, "file-row");

    g_free(where);
    return row;
}

// A match's line, the match in bold, after its line number
static GtkWidget *match_row(const FileSearchMatch *match, int index)
{
    GtkWidget *row    = gtk_list_box_row_new();
    GtkWidget *box    = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    char      *number = g_strdup_printf("%zu", match->line + 1);
    GtkWidget *line   = gtk_label_new(number);
    GtkWidget *text   = gtk_label_new(0);
    char      *before = g_markup_escape_text(match->text, (gssize)match->start);
    char      *found  = g_markup_escape_text(match->text + match->start, (gssize)match->length);
    char      *after  = g_markup_escape_text(match->text + match->start + match->length, -1);
    char      *markup = g_strdup_printf("%s<b>%s</b>%s", before, found, after);

    gtk_widget_add_css_class(line, "dim-label");
    gtk_widget_add_css_class(line, "numeric");
    gtk_label_set_xalign(GTK_LABEL(line), 1);
    gtk_label_set_width_chars(GTK_LABEL(line), 4);
    gtk_label_set_markup(GTK_LABEL(text), markup);
    gtk_label_set_xalign(GTK_LABEL(text), 0);
    gtk_label_set_ellipsize(GTK_LABEL(text), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(text, TRUE);
    gtk_box_append(GTK_BOX(box), line);
    gtk_box_append(GTK_BOX(box), text);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
    g_object_set_data(G_OBJECT(row), "match", GINT_TO_POINTER(index));

    g_free(markup);
    g_free(after);
    g_free(found);
    g_free(before);
    g_free(number);
    return row;
}

// Above the files .gitignore lists, which come last
static GtkWidget *ignored_row(void)
{
    GtkWidget *row   = gtk_list_box_row_new();
    GtkWidget *label = gtk_label_new("Ignored by .gitignore");

    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_widget_add_css_class(label, "dim-label");
    gtk_widget_add_css_class(label, "caption-heading");
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), label);
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), FALSE);
    gtk_list_box_row_set_selectable(GTK_LIST_BOX_ROW(row), FALSE);
    gtk_widget_add_css_class(row, "ignored-heading");
    return row;
}

// The matches found, under their files, and how many there are; those in
// files .gitignore lists last, under a heading of their own, dimmed
static void list_matches(FindInFiles *files)
{
    size_t      count   = files->found ? filesearch_count(files->found) : 0;
    const char *last    = 0;
    gboolean    ignored = FALSE;
    char       *summary;

    gtk_list_box_remove_all(files->list);
    g_ptr_array_set_size(files->rows, 0);

    for (size_t i = 0; i < count; i++)
    {
        const FileSearchMatch *match = filesearch_match(files->found, i);
        GtkWidget             *row   = match_row(match, (int)i);

        if (match->ignored && !ignored)
            gtk_list_box_append(files->list, ignored_row());

        if (!last || strcmp(last, match->path) != 0)
        {
            GtkWidget *file = file_row(match->path);

            if (match->ignored)
                gtk_widget_add_css_class(file, "ignored");

            gtk_list_box_append(files->list, file);
        }

        if (match->ignored)
            gtk_widget_add_css_class(row, "ignored");

        ignored = match->ignored;
        gtk_list_box_append(files->list, row);
        g_ptr_array_add(files->rows, row);
        last = match->path;
    }

    if (!files->found)
        summary = g_strdup("");
    else if (count == 0)
        summary = g_strdup("No matches");
    else
        summary = g_strdup_printf("%s%zu match%s in %zu file%s", filesearch_truncated(files->found) ? "Over " : "",
                                  count, count == 1 ? "" : "es", filesearch_files(files->found),
                                  filesearch_files(files->found) == 1 ? "" : "s");

    gtk_label_set_text(files->summary, summary);
    g_free(summary);
}

static void step(FindInFiles *files, gboolean backwards);

static void on_searched(GObject *source, GAsyncResult *result, gpointer data)
{
    FileSearch  *found = g_task_propagate_pointer(G_TASK(result), 0);
    FindInFiles *files;

    (void)source;

    // searched again since, or closed
    if (!found)
        return;

    files = data;
    g_clear_object(&files->cancel);

    if (files->found)
        filesearch_free(files->found);

    files->found   = found;
    files->current = -1;
    list_matches(files);

    if (files->stepping)
        step(files, FALSE);
}

static void search(FindInFiles *files)
{
    const char *text   = gtk_editable_get_text(files->entry);
    GFile      *folder = sidebar_get_folder(files->editor->sidebar);
    Searching  *searching;
    GTask      *task;

    stop_searching(files);
    show_matches(files);

    if (files->found)
        filesearch_free(files->found);

    files->found   = 0;
    files->current = -1;
    list_matches(files);

    if (!*text || !folder)
        return;

    g_free(files->folder);
    files->folder = g_file_get_path(folder);
    gtk_label_set_text(files->summary, "Searching\xe2\x80\xa6");

    searching             = g_new0(Searching, 1);
    searching->folder     = g_strdup(files->folder);
    searching->text       = g_strdup(text);
    searching->patterns   = g_strdup(gtk_editable_get_text(files->patterns));
    searching->match_case = gtk_toggle_button_get_active(files->match_case);
    searching->hidden     = settings.hidden_files;
    files->stop           = &searching->stop;
    files->cancel         = g_cancellable_new();

    task = g_task_new(0, files->cancel, on_searched, files);
    g_task_set_task_data(task, searching, searching_free);
    g_task_run_in_thread(task, search_files);
    g_object_unref(task);
}

//
//	Going to a match: its file opened, if it isn't the window's, then its
//	line, and the match on it selected
//
static void jump(FindInFiles *files)
{
    Editor                *editor = files->editor;
    const FileSearchMatch *match  = filesearch_match(files->found, (size_t)files->current);
    const char            *text   = gtk_editable_get_text(files->entry);
    gboolean               cased  = gtk_toggle_button_get_active(files->match_case);

    files->jumping = FALSE;

    // a line past what's indexed yet: once it is (on_index_changed)
    if (!neatpad_text_view_goto_line(editor->view, match->line))
    {
        files->jumping = TRUE;
        neatpad_text_view_index_file(editor->view, TRUE);
        return;
    }

    for (size_t i = 0; i <= match->nth; i++)
        neatpad_text_view_find(editor->view, text, FALSE, cased);

    show_matches(files);
}

static GFile *file_of(FindInFiles *files, int index)
{
    char  *path = g_build_filename(files->folder, filesearch_match(files->found, (size_t)index)->path, NULL);
    GFile *file = g_file_new_for_path(path);

    g_free(path);
    return file;
}

static void open_and_jump(Editor *editor)
{
    FindInFiles *files = editor->find_files;
    GFile       *file  = files->found && files->current >= 0 ? file_of(files, files->current) : 0;

    open_recent_now(editor);

    if (file && editor->file && g_file_equal(file, editor->file))
        jump(files);

    g_clear_object(&file);
}

static void go_to_match(FindInFiles *files, int index)
{
    Editor        *editor = files->editor;
    GtkListBoxRow *row    = g_ptr_array_index(files->rows, index);
    GFile         *file   = file_of(files, index);

    files->current = index;
    gtk_list_box_select_row(files->list, row);
    gtk_viewport_scroll_to(GTK_VIEWPORT(gtk_widget_get_parent(GTK_WIDGET(files->list))), GTK_WIDGET(row), 0);

    if (editor->file && g_file_equal(file, editor->file))
    {
        jump(files);
    }
    else
    {
        g_free(editor->recent_uri);
        editor->recent_uri = g_file_get_uri(file);
        unless_unsaved(editor, open_and_jump);
    }

    g_object_unref(file);
}

// The next or previous match, round to the first or last
static void step(FindInFiles *files, gboolean backwards)
{
    int count = files->found ? (int)filesearch_count(files->found) : 0;

    // still searching: once it's done
    files->stepping = files->cancel != 0;

    if (count == 0)
        return;

    if (backwards)
        go_to_match(files, files->current <= 0 ? count - 1 : files->current - 1);
    else
        go_to_match(files, files->current + 1 >= count ? 0 : files->current + 1);
}

static void on_index_changed(NeatpadTextView *view, gpointer data)
{
    FindInFiles *files = data;

    (void)view;

    if (files->jumping && files->found && files->current >= 0)
        jump(files);
}

//
//	The bar
//
static void on_changed(GtkSearchEntry *entry, gpointer data)
{
    (void)entry;
    search(data);
}

static gboolean search_patterns(gpointer data)
{
    FindInFiles *files = data;

    files->typing = 0;
    search(files);
    return G_SOURCE_REMOVE;
}

// The patterns changed: a search once the typing pauses, as the search
// entry's own does
static void on_patterns_changed(GtkEditable *patterns, gpointer data)
{
    FindInFiles *files = data;

    (void)patterns;
    g_clear_handle_id(&files->typing, g_source_remove);
    files->typing = g_timeout_add(300, search_patterns, files);
}

// Enter in the patterns: searched now, and on to the first match
static void on_patterns_activate(GtkEntry *patterns, gpointer data)
{
    FindInFiles *files = data;

    (void)patterns;

    if (files->typing)
    {
        g_clear_handle_id(&files->typing, g_source_remove);
        search(files);
    }

    step(files, FALSE);
}

static void on_match_case(GtkToggleButton *button, gpointer data)
{
    (void)button;
    search(data);
}

static void on_next(GtkSearchEntry *entry, gpointer data)
{
    (void)entry;
    step(data, FALSE);
}

static void on_previous(GtkSearchEntry *entry, gpointer data)
{
    (void)entry;
    step(data, TRUE);
}

static void on_next_clicked(GtkButton *button, gpointer data)
{
    (void)button;
    step(data, FALSE);
}

static void on_previous_clicked(GtkButton *button, gpointer data)
{
    (void)button;
    step(data, TRUE);
}

static void on_row_activated(GtkListBox *list, GtkListBoxRow *row, gpointer data)
{
    (void)list;
    go_to_match(data, GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "match")));
}

static void close_bar(FindInFiles *files)
{
    gtk_search_bar_set_search_mode(files->bar, FALSE);
    gtk_widget_grab_focus(GTK_WIDGET(files->editor->view));
}

static void on_stop(GtkSearchEntry *entry, gpointer data)
{
    (void)entry;
    close_bar(data);
}

static void on_close_clicked(GtkButton *button, gpointer data)
{
    (void)button;
    close_bar(data);
}

// Closed: the tree back in the panel, and the panel hidden again if it was
static void on_mode(GObject *bar, GParamSpec *spec, gpointer data)
{
    FindInFiles *files  = data;
    Editor      *editor = files->editor;

    (void)spec;

    if (gtk_search_bar_get_search_mode(GTK_SEARCH_BAR(bar)))
        return;

    gtk_widget_set_visible(GTK_WIDGET(bar), FALSE);
    stop_searching(files);
    g_clear_handle_id(&files->typing, g_source_remove);
    files->jumping  = FALSE;
    files->stepping = FALSE;
    sidebar_show_results(editor->sidebar, 0);
    neatpad_text_view_show_matches(editor->view, 0, FALSE, FALSE);

    if (files->hid_panel)
        gtk_widget_set_visible(sidebar_widget(editor->sidebar), FALSE);

    files->hid_panel = FALSE;
}

void action_find_in_files(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    Editor      *editor = data;
    FindInFiles *files  = editor->find_files;
    GtkWidget   *panel  = sidebar_widget(editor->sidebar);

    (void)action;
    (void)parameter;

    if (!sidebar_get_folder(editor->sidebar))
        return;

    gtk_search_bar_set_search_mode(editor->search_bar, FALSE);
    gtk_search_bar_set_search_mode(editor->goto_bar, FALSE);

    if (!gtk_search_bar_get_search_mode(files->bar))
    {
        files->hid_panel = !gtk_widget_get_visible(panel);
        gtk_widget_set_visible(panel, TRUE);
        sidebar_show_results(editor->sidebar, files->results);
        gtk_widget_set_visible(GTK_WIDGET(files->bar), TRUE);
        gtk_search_bar_set_search_mode(files->bar, TRUE);

        // the files may have changed since
        search(files);
    }

    gtk_widget_grab_focus(GTK_WIDGET(files->entry));
    gtk_editable_select_region(files->entry, 0, -1);
}

GtkWidget *files_bar(Editor *editor)
{
    FindInFiles  *files    = g_new0(FindInFiles, 1);
    GtkWidget    *bar      = gtk_search_bar_new();
    GtkWidget    *rows     = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    GtkWidget    *line     = gtk_center_box_new();
    GtkWidget    *row      = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget    *close    = gtk_button_new_from_icon_name("window-close-symbolic");
    GtkWidget    *closing  = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget    *entry    = gtk_search_entry_new();
    GtkWidget    *patterns = gtk_entry_new();
    GtkWidget    *previous = gtk_button_new_from_icon_name("go-up-symbolic");
    GtkWidget    *next     = gtk_button_new_from_icon_name("go-down-symbolic");
    GtkWidget    *matching = gtk_toggle_button_new_with_label("Aa");
    GtkWidget    *results  = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget    *summary  = gtk_label_new("");
    GtkWidget    *scroll   = gtk_scrolled_window_new();
    GtkWidget    *list     = gtk_list_box_new();
    GtkSizeGroup *level    = gtk_size_group_new(GTK_SIZE_GROUP_VERTICAL);

    // as the find bar: the entry, the arrows and Match Case, the close button
    // at the end
    gtk_widget_add_css_class(bar, "neatpad-bar");
    gtk_widget_set_size_request(entry, ENTRY_WIDTH, -1);
    gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(entry), "Find in Files");
    gtk_search_entry_set_search_delay(GTK_SEARCH_ENTRY(entry), 300); // a search when typing pauses, as the patterns
    gtk_widget_set_tooltip_text(previous, "Previous Match");
    gtk_widget_set_tooltip_text(next, "Next Match");
    gtk_widget_set_tooltip_text(matching, "Match Case");
    gtk_box_append(GTK_BOX(row), entry);
    gtk_box_append(GTK_BOX(row), previous);
    gtk_box_append(GTK_BOX(row), next);
    gtk_box_append(GTK_BOX(row), matching);

    gtk_widget_add_css_class(close, "flat");
    gtk_widget_add_css_class(close, "circular");
    gtk_widget_add_css_class(close, "close");
    gtk_widget_set_valign(close, GTK_ALIGN_CENTER);
    gtk_widget_set_vexpand(close, TRUE);
    gtk_widget_set_tooltip_text(close, "Close");

    // below the entry, level with it at the left: the files to search, with
    // the find bar's Filter funnel
    gtk_widget_set_size_request(patterns, ENTRY_WIDTH, -1);
    gtk_widget_set_halign(patterns, GTK_ALIGN_START);
    gtk_entry_set_placeholder_text(GTK_ENTRY(patterns), "Files to include, e.g. *.c, !build/");
    gtk_entry_set_icon_from_icon_name(GTK_ENTRY(patterns), GTK_ENTRY_ICON_PRIMARY, "neatpad-filter-symbolic");
    gtk_widget_set_tooltip_text(patterns, "Names as *.c, paths as src/*.c, folders as build/, and ! to leave out");

    // both rows centred together, and the close button level with the first:
    // in a box as tall as it, at the top
    gtk_size_group_add_widget(level, row);
    gtk_size_group_add_widget(level, closing);
    gtk_widget_set_valign(closing, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(closing), close);
    gtk_box_append(GTK_BOX(rows), row);
    gtk_box_append(GTK_BOX(rows), patterns);
    gtk_center_box_set_center_widget(GTK_CENTER_BOX(line), rows);
    gtk_center_box_set_end_widget(GTK_CENTER_BOX(line), closing);
    g_object_unref(level);
    gtk_widget_set_hexpand(line, TRUE);
    gtk_search_bar_set_child(GTK_SEARCH_BAR(bar), line);
    gtk_search_bar_connect_entry(GTK_SEARCH_BAR(bar), GTK_EDITABLE(entry));
    gtk_widget_set_visible(bar, FALSE);

    // the matches, for the folder panel
    gtk_label_set_xalign(GTK_LABEL(summary), 0);
    gtk_widget_add_css_class(summary, "dim-label");
    gtk_widget_add_css_class(summary, "summary");
    gtk_widget_add_css_class(list, "navigation-sidebar");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), list);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_box_append(GTK_BOX(results), summary);
    gtk_box_append(GTK_BOX(results), scroll);
    gtk_widget_add_css_class(results, "neatpad-results");

    files->editor     = editor;
    files->bar        = GTK_SEARCH_BAR(bar);
    files->entry      = GTK_EDITABLE(entry);
    files->patterns   = GTK_EDITABLE(patterns);
    files->match_case = GTK_TOGGLE_BUTTON(matching);
    files->results    = g_object_ref_sink(results);
    files->summary    = GTK_LABEL(summary);
    files->list       = GTK_LIST_BOX(list);
    files->rows       = g_ptr_array_new();
    files->current    = -1;

    g_signal_connect(entry, "activate", G_CALLBACK(on_next), files);
    g_signal_connect(entry, "next-match", G_CALLBACK(on_next), files);
    g_signal_connect(entry, "previous-match", G_CALLBACK(on_previous), files);
    g_signal_connect(entry, "search-changed", G_CALLBACK(on_changed), files);
    g_signal_connect(entry, "stop-search", G_CALLBACK(on_stop), files);
    g_signal_connect(previous, "clicked", G_CALLBACK(on_previous_clicked), files);
    g_signal_connect(next, "clicked", G_CALLBACK(on_next_clicked), files);
    g_signal_connect(patterns, "changed", G_CALLBACK(on_patterns_changed), files);
    g_signal_connect(patterns, "activate", G_CALLBACK(on_patterns_activate), files);
    g_signal_connect(matching, "toggled", G_CALLBACK(on_match_case), files);
    g_signal_connect(close, "clicked", G_CALLBACK(on_close_clicked), files);
    g_signal_connect(list, "row-activated", G_CALLBACK(on_row_activated), files);
    g_signal_connect(bar, "notify::search-mode-enabled", G_CALLBACK(on_mode), files);
    g_signal_connect(editor->view, "index-changed", G_CALLBACK(on_index_changed), files);

    editor->files_bar  = GTK_SEARCH_BAR(bar);
    editor->find_files = files;
    return bar;
}

void find_files_free(FindInFiles *files)
{
    g_clear_handle_id(&files->typing, g_source_remove);
    stop_searching(files);

    if (files->found)
        filesearch_free(files->found);

    g_ptr_array_unref(files->rows);
    g_object_unref(files->results);
    g_free(files->folder);
    g_free(files);
}
