// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		banner.c
//
//	PURPOSE:	The banner below the header bar, as Win32 Neatpad's
//				notification bar: what it says, a button or two, and a close
//				button. libadwaita's AdwBanner has room for one button only.
//
#include "editor.h"

// What a button does, as its notice has it
typedef void (*BannerAction)(Editor *editor);

static void reload(Editor *editor)
{
    unless_discarding(editor, "Reload File?", "_Reload", reload_now);
}

static void follow(Editor *editor)
{
    unless_discarding(editor, "Follow File?", "_Follow", follow_now);
}

// What each notice says, and its buttons: up to two
static const struct
{
    int          notice;
    const char  *title;
    const char  *labels[2];
    BannerAction actions[2];
} NOTICES[] = {
    {NOTICE_RECOVERED, "Unsaved changes have been recovered", {"_Revert to Saved"}, {discard_now}},
    {NOTICE_RECOVERED_UNTITLED, "An unsaved document has been recovered", {"_Discard Document"}, {discard_now}},
    {NOTICE_RESTORED, "Previous session restored", {"_Revert to Saved"}, {discard_now}},
    {NOTICE_RESTORED_UNTITLED, "Previous session restored", {"_Discard Document"}, {discard_now}},
    {NOTICE_RECOVERY_FAILED, "Unable to save recovery data. Please save your work."},
    {NOTICE_CHANGED, "This file has been changed by another program", {"_Reload"}, {reload}},
    {NOTICE_GREW, "Another program is adding to this file", {"_Reload", "_Follow"}, {reload, follow}},
    {NOTICE_DELETED, "This file has been deleted or moved by another program"},
    {NOTICE_FOLLOWING, "Following the end of this file as it grows", {"_Stop"}, {reload_now}},
};

static int notice_index(int notice)
{
    for (int i = 0; i < (int)G_N_ELEMENTS(NOTICES); i++)
    {
        if (NOTICES[i].notice == notice)
            return i;
    }

    return -1;
}

static void on_button_clicked(GtkButton *button, gpointer data)
{
    Editor *editor = data;
    int     which  = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "which"));
    int     i      = notice_index(editor->notice);

    if (i >= 0 && NOTICES[i].actions[which])
        NOTICES[i].actions[which](editor);
}

//
//	Closing the banner: stops following the file, as Stop does; a change
//	another program made is let be, and so are its changes after it, until
//	the file is opened again, so a program writing a log doesn't bring it back
//
static void on_close_clicked(GtkButton *button, gpointer data)
{
    Editor *editor = data;

    (void)button;

    if (editor->notice == NOTICE_FOLLOWING)
    {
        reload_now(editor);
        return;
    }

    if (editor->notice == NOTICE_CHANGED || editor->notice == NOTICE_GREW || editor->notice == NOTICE_DELETED)
        editor->changes_let_be = TRUE;

    hide_notice(editor);
}

GtkWidget *banner_new(Editor *editor)
{
    GtkWidget *revealer = gtk_revealer_new();
    GtkWidget *box      = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *close    = gtk_button_new_from_icon_name("window-close-symbolic");

    editor->banner       = revealer;
    editor->banner_title = gtk_label_new("");
    gtk_widget_add_css_class(revealer, "neatpad-banner");
    gtk_revealer_set_transition_type(GTK_REVEALER(revealer), GTK_REVEALER_TRANSITION_TYPE_SLIDE_DOWN);
    gtk_revealer_set_child(GTK_REVEALER(revealer), box);

    // the title in the middle, wrapping, then the buttons and close at the end
    gtk_label_set_wrap(GTK_LABEL(editor->banner_title), TRUE);
    gtk_label_set_justify(GTK_LABEL(editor->banner_title), GTK_JUSTIFY_CENTER);
    gtk_widget_set_hexpand(editor->banner_title, TRUE);
    gtk_box_append(GTK_BOX(box), editor->banner_title);

    for (int i = 0; i < 2; i++)
    {
        editor->banner_buttons[i] = gtk_button_new_with_mnemonic("");
        gtk_widget_set_valign(editor->banner_buttons[i], GTK_ALIGN_CENTER);
        g_object_set_data(G_OBJECT(editor->banner_buttons[i]), "which", GINT_TO_POINTER(i));
        g_signal_connect(editor->banner_buttons[i], "clicked", G_CALLBACK(on_button_clicked), editor);
        gtk_box_append(GTK_BOX(box), editor->banner_buttons[i]);
    }

    gtk_widget_add_css_class(close, "flat");
    gtk_widget_add_css_class(close, "circular");
    gtk_widget_set_valign(close, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(close, "Close");
    g_signal_connect(close, "clicked", G_CALLBACK(on_close_clicked), editor);
    gtk_box_append(GTK_BOX(box), close);
    return revealer;
}

void show_notice(Editor *editor, int notice)
{
    int i = notice_index(notice);

    editor->notice = i >= 0 ? notice : NOTICE_NONE;

    for (int b = 0; b < 2; b++)
    {
        const char *label = i >= 0 ? NOTICES[i].labels[b] : 0;

        gtk_widget_set_visible(editor->banner_buttons[b], label != 0);
        gtk_button_set_label(GTK_BUTTON(editor->banner_buttons[b]), label ? label : "");
    }

    if (i >= 0)
        gtk_label_set_text(GTK_LABEL(editor->banner_title), NOTICES[i].title);

    gtk_revealer_set_reveal_child(GTK_REVEALER(editor->banner), i >= 0);
}

// The document was saved, reverted or replaced: what the banner said is past
void hide_notice(Editor *editor)
{
    if (editor->notice != NOTICE_NONE)
        show_notice(editor, NOTICE_NONE);
}
