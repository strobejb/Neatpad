// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		sidebar.h
//
//	PURPOSE:	A folder's files, as a tree in a panel beside the text: a click
//				opens a file, and a folder opens or closes
//
#ifndef NEATPAD_SIDEBAR_INCLUDED
#define NEATPAD_SIDEBAR_INCLUDED

#include <adwaita.h>

G_BEGIN_DECLS

typedef struct Sidebar Sidebar;

// What the panel asks of its window
typedef struct
{
    // a file clicked: Ctrl+click for a new window; a folder only in a new window
    void (*open)(GFile *file, gboolean new_window, gpointer data);
    void (*close)(gpointer data);                                  // Close Folder
    gpointer data;
} SidebarClient;

Sidebar *sidebar_new(const SidebarClient *client);
void     sidebar_free(Sidebar *sidebar);

// The panel, for the window to hold: a row naming the folder, above the tree
GtkWidget *sidebar_widget(Sidebar *sidebar);

// The folder shown, or NULL for none
void   sidebar_set_folder(Sidebar *sidebar, GFile *folder);
GFile *sidebar_get_folder(Sidebar *sidebar);

// Another view in the tree's place, as Find in Files' results are while its
// bar is open; 0 for the tree again. The caller keeps a reference to it.
void sidebar_show_results(Sidebar *sidebar, GtkWidget *results);

// The window's file, highlighted where the tree shows it
void sidebar_show_file(Sidebar *sidebar, GFile *file);

G_END_DECLS

#endif
