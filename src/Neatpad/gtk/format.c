// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		format.c
//
//	PURPOSE:	The format action (win.format), which reshapes the selected
//				lines by a TVF_* action, named: win.format('toggle-comment'),
//				'indent' or 'outdent'. Tab and Shift+Tab indent and outdent in
//				the view itself.
//				A new one needs only its name here, its accelerator in
//				neatpad.c and its row in the shortcuts dialog.
//
#include "editor.h"

// The actions, by name
static const struct
{
    const char *name;
    guint       action;
} formats[] = {
    {"toggle-comment", TVF_TOGGLECOMMENT},
    {"indent", TVF_INDENT},
    {"outdent", TVF_OUTDENT},
};

void action_format(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    Editor     *editor = data;
    const char *name   = g_variant_get_string(parameter, 0);

    (void)action;

    for (gsize i = 0; i < G_N_ELEMENTS(formats); i++)
    {
        if (g_str_equal(name, formats[i].name))
            neatpad_text_view_format(editor->view, formats[i].action);
    }
}
