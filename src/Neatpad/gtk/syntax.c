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

// Colour the document by the first syntax definition its file's name matches,
// if any: the user's own, in ~/.config/catch22/neatpad/syntax, then the built-in
// ones (src/TextView/syntax, compiled in), but those a user's file of the same
// name replaces. The user's are read each time, so an edit to one applies to
// the next file opened.
void choose_syntax(Editor *editor)
{
    static GPtrArray *builtins; // their text: GResource data stays put, and ends with a NUL
    static GPtrArray *builtinNames;
    GPtrArray        *texts       = g_ptr_array_new_with_free_func(g_free);
    GHashTable       *names       = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    GPtrArray        *definitions = g_ptr_array_new();
    char             *path        = editor->file ? g_file_get_path(editor->file) : NULL;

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

    neatpad_text_view_choose_syntax(editor->view, (const char *const *)definitions->pdata, (int)definitions->len,
                                    path);

    g_ptr_array_unref(definitions);
    g_hash_table_unref(names);
    g_ptr_array_unref(texts);
    g_free(path);
}
