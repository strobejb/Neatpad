// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		syntax.c
//
//	PURPOSE:	Syntax colouring: the definition for a file's name, built in or
//				the user's own
//
#include "editor.h"

static int by_file_name(gconstpointer a, gconstpointer b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

// The user's own syntax definitions, in name order: their text, and their
// file names. A definition with a mistake is left out, with a warning.
static void load_user_syntax(GPtrArray *texts, GHashTable *names)
{
    char       *folder = g_build_filename(g_get_user_config_dir(), "catch22", "neatpad", "syntax", NULL);
    GDir       *dir    = g_dir_open(folder, 0, NULL);
    GPtrArray  *found  = g_ptr_array_new_with_free_func(g_free);
    const char *entry;

    while (dir && (entry = g_dir_read_name(dir)) != NULL)
    {
        if (g_str_has_suffix(entry, ".syntax"))
            g_ptr_array_add(found, g_strdup(entry));
    }

    g_ptr_array_sort(found, by_file_name);

    for (guint i = 0; i < found->len; i++)
    {
        const char *name  = g_ptr_array_index(found, i);
        char       *path  = g_build_filename(folder, name, NULL);
        char       *text  = NULL;
        char       *error = NULL;

        if (g_file_get_contents(path, &text, NULL, NULL))
            error = neatpad_text_view_check_syntax(text);

        if (text && !error)
        {
            g_ptr_array_add(texts, text);
            g_hash_table_add(names, g_strdup(name));
        }
        else
        {
            if (error)
                g_warning("%s:%s", path, error);

            g_free(text);
        }

        g_free(error);
        g_free(path);
    }

    if (dir)
        g_dir_close(dir);

    g_ptr_array_unref(found);
    g_free(folder);
}

// A definition's language line's name, such as "C": 0 if it has none
static char *language_of(const char *definition)
{
    char **lines = g_strsplit(definition, "\n", -1);
    char  *name  = 0;

    for (char **line = lines; *line && !name; line++)
    {
        if (g_str_has_prefix(*line, "language") && g_ascii_isspace((*line)[8]))
        {
            name = g_strstrip(g_strdup(*line + 8));

            // a name with spaces is quoted: "HTML and XML"
            if (name[0] == '"' && strlen(name) > 1 && g_str_has_suffix(name, "\""))
            {
                memmove(name, name + 1, strlen(name) - 2);
                name[strlen(name) - 2] = 0;
            }
        }
    }

    g_strfreev(lines);
    return name;
}

//
//	The syntax definitions, in the order they're tried: the user's own, in
//	~/.config/catch22/neatpad/syntax, then the built-in ones (src/TextView/syntax,
//	compiled in), but those a user's file of the same name replaces. The user's
//	are read each time, so an edit to one applies to the next file opened.
//	texts holds the user's, which definitions refers to.
//
static void load_definitions(GPtrArray *texts, GPtrArray *definitions)
{
    static GPtrArray *builtins; // their text: GResource data stays put, and ends with a NUL
    static GPtrArray *builtinNames;
    GHashTable       *names = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);

    // the built-in ones, loaded once
    if (!builtins)
    {
        char **resources = g_resources_enumerate_children("/net/catch22/Neatpad/syntax", 0, NULL);

        builtins     = g_ptr_array_new();
        builtinNames = g_ptr_array_new_with_free_func(g_free);

        for (char **name = resources; name && *name; name++)
        {
            char   *resource = g_strconcat("/net/catch22/Neatpad/syntax/", *name, NULL);
            GBytes *bytes    = g_resources_lookup_data(resource, 0, NULL);

            if (bytes)
            {
                g_ptr_array_add(builtins, (gpointer)g_bytes_get_data(bytes, NULL));
                g_ptr_array_add(builtinNames, g_strdup(*name));
            }

            g_free(resource);
        }

        g_strfreev(resources);
    }

    load_user_syntax(texts, names);

    for (guint i = 0; i < texts->len; i++)
        g_ptr_array_add(definitions, g_ptr_array_index(texts, i));

    for (guint i = 0; i < builtins->len; i++)
    {
        if (!g_hash_table_contains(names, g_ptr_array_index(builtinNames, i)))
            g_ptr_array_add(definitions, g_ptr_array_index(builtins, i));
    }

    g_hash_table_unref(names);
}

// Colour the document as the language named, by its definition, or by none:
// FALSE if no definition is for it
static gboolean use_language(Editor *editor, const char *language)
{
    GPtrArray *texts       = g_ptr_array_new_with_free_func(g_free);
    GPtrArray *definitions = g_ptr_array_new();
    gboolean   found       = FALSE;

    load_definitions(texts, definitions);

    for (guint i = 0; i < definitions->len && language && !found; i++)
    {
        const char *definition = g_ptr_array_index(definitions, i);
        char       *name       = language_of(definition);

        found = g_strcmp0(name, language) == 0 && neatpad_text_view_set_syntax(editor->view, definition);
        g_free(name);
    }

    if (!found)
        neatpad_text_view_set_syntax(editor->view, 0);

    gtk_widget_queue_draw(GTK_WIDGET(editor->view));
    g_ptr_array_unref(definitions);
    g_ptr_array_unref(texts);
    return found;
}

// Colour the document by the first syntax definition its file's name matches,
// if any. A language the user picked stays, unless the name is one a
// definition is for: it's forgotten as another document replaces this one.
void choose_syntax(Editor *editor)
{
    GPtrArray *texts       = g_ptr_array_new_with_free_func(g_free);
    GPtrArray *definitions = g_ptr_array_new();
    char      *path        = editor->file ? g_file_get_path(editor->file) : NULL;
    int        chosen;

    load_definitions(texts, definitions);
    chosen = neatpad_text_view_choose_syntax(editor->view, (const char *const *)definitions->pdata,
                                             (int)definitions->len, path);

    if (chosen >= 0 || !editor->language_picked)
    {
        g_free(editor->language);
        editor->language        = chosen >= 0 ? language_of(g_ptr_array_index(definitions, chosen)) : 0;
        editor->language_picked = FALSE;
    }
    else if (!use_language(editor, editor->language))
    {
        g_clear_pointer(&editor->language, g_free);
        editor->language_picked = FALSE;
    }

    g_ptr_array_unref(definitions);
    g_ptr_array_unref(texts);
    g_free(path);
}

// The languages there are definitions for, in name order (g_strfreev it)
char **syntax_languages(void)
{
    GPtrArray *texts       = g_ptr_array_new_with_free_func(g_free);
    GPtrArray *definitions = g_ptr_array_new();
    GPtrArray *languages   = g_ptr_array_new();

    load_definitions(texts, definitions);

    for (guint i = 0; i < definitions->len; i++)
    {
        char *name = language_of(g_ptr_array_index(definitions, i));

        if (name && !g_ptr_array_find_with_equal_func(languages, name, g_str_equal, 0))
            g_ptr_array_add(languages, name);
        else
            g_free(name);
    }

    g_ptr_array_sort_values(languages, (GCompareFunc)g_utf8_collate);
    g_ptr_array_add(languages, 0);
    g_ptr_array_unref(definitions);
    g_ptr_array_unref(texts);
    return (char **)g_ptr_array_free(languages, FALSE);
}

// The user picks the language: 0 for none, plain text
void pick_language(Editor *editor, const char *language)
{
    g_free(editor->language);
    editor->language        = use_language(editor, language) ? g_strdup(language) : 0;
    editor->language_picked = TRUE;
}
