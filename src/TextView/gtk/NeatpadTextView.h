// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	NeatpadTextView - the TextView editor as a GTK widget. Include this file
//	when you want one: its API is C, as GTK's is.
//
//	Signals, each with no arguments:
//
//		changed				the text was changed
//		cursor-changed		the caret moved: neatpad_text_view_get_cursor says where
//		selection-changed
//		edit-mode-changed	insert, overwrite or read-only (MODE_*)
//		index-changed		more of a large file was indexed
//
#ifndef NEATPAD_TEXT_VIEW_INCLUDED
#define NEATPAD_TEXT_VIEW_INCLUDED

#include <gtk/gtk.h>

#include "../TextViewDefs.h"
#include "../../TextDocument/codepages.h"

G_BEGIN_DECLS

#define NEATPAD_TYPE_TEXT_VIEW (neatpad_text_view_get_type())

G_DECLARE_FINAL_TYPE(NeatpadTextView, neatpad_text_view, NEATPAD, TEXT_VIEW, GtkWidget)

GtkWidget *neatpad_text_view_new(void);

// Open a file, in the encoding its byte-order mark says (or UTF-8, or ANSI)
gboolean neatpad_text_view_open_file(NeatpadTextView *view, const char *filename);

// Follow a file as another program appends to it: open it read-only, at its
// end. update_tail adds what's been appended since, keeping a caret at the
// end there; FALSE if the file has got shorter, and needs opening again.
gboolean neatpad_text_view_tail_file(NeatpadTextView *view, const char *filename);
gboolean neatpad_text_view_update_tail(NeatpadTextView *view);

// Start again with an empty, unnamed document
void neatpad_text_view_new_file(NeatpadTextView *view);

// Save to a file, in an NCP_* encoding, with a byte-order mark or not, and
// line_break 0 to keep the line endings or TXL_CRLF, TXL_LF or TXL_CR to make
// them all one. Saved another way than the document is, it's opened again, as
// the file now is: undo starts afresh.
gboolean neatpad_text_view_save_file(NeatpadTextView *view, const char *filename, guint encoding, gboolean bom,
                                     guint line_break);

// The NCP_* encoding the document was opened or saved in, and whether the file
// has a byte-order mark: to save it as it is
guint    neatpad_text_view_get_format(NeatpadTextView *view);
gboolean neatpad_text_view_get_bom(NeatpadTextView *view);

// Recovery: the document's unsaved state, kept in a folder of its own, and
// the file it's for (NULL or "" for none). preserve_sources keeps what the
// state refers to in the file, before a save replaces it.
gboolean neatpad_text_view_save_state(NeatpadTextView *view, const char *directory, const char *filename,
                                      gboolean preserve_sources);

// Restore state saved in a folder: the file it's for (g_free it), and whether
// a failure was because that file has changed or gone
gboolean neatpad_text_view_load_state(NeatpadTextView *view, const char *directory, char **filename,
                                      gboolean *original_unavailable);

// The file state saved in a folder is for, without restoring it: "" for none,
// NULL if there's no state there (g_free it)
char *neatpad_text_view_state_filename(const char *directory);

// Whether the text differs from the file it was opened from or saved to
gboolean neatpad_text_view_get_modified(NeatpadTextView *view);

// The document's encoding, to show: "UTF-8", "UTF-16 LE", ...
const char *neatpad_text_view_get_encoding(NeatpadTextView *view);

// The line endings new lines get, TXL_LF, TXL_CR or TXL_CRLF: the file's own
guint neatpad_text_view_get_line_format(NeatpadTextView *view);

// The document's size and the selection's: bytes, and characters (UTF-16
// units, as Windows counts them) once they're counted, and the TXL_* kinds of
// line ending found so far
typedef struct
{
    guint64  bytes;
    guint64  chars;
    guint64  selected_bytes;
    guint64  selected_chars;
    gboolean chars_known;
    guint    line_endings_seen;
} NeatpadDocStats;

gboolean neatpad_text_view_get_doc_stats(NeatpadTextView *view, NeatpadDocStats *stats);

// How far the file is indexed, as a percentage, and whether indexing is going
// on; and starting or stopping it
void neatpad_text_view_get_index_info(NeatpadTextView *view, guint *percent, gboolean *indexing, guint64 *lines);
void neatpad_text_view_index_file(NeatpadTextView *view, gboolean index);

// How find, replace and show_matches match: NEATPAD_MATCH_CASE (TRUE, so a
// gboolean for match case is one), NEATPAD_MATCH_WHOLE_WORD and
// NEATPAD_MATCH_REGEX (text starting with '/' is a regular expression), or 0
enum
{
    NEATPAD_MATCH_CASE       = 1,
    NEATPAD_MATCH_WHOLE_WORD = 2,
    NEATPAD_MATCH_REGEX      = 4
};

// Whether text is a regular expression, as match has them: and if so, NULL
// for error if it's a valid one, or why it isn't (the view's, till it asks again)
gboolean neatpad_text_view_check_regex(const char *text, guint match, const char **error);

// Find text from the caret, wrapping round the end, and select it
typedef enum
{
    NEATPAD_FIND_NOT_FOUND,
    NEATPAD_FIND_FOUND,
    NEATPAD_FIND_WRAPPED
} NeatpadFindResult;

NeatpadFindResult neatpad_text_view_find(NeatpadTextView *view, const char *text, gboolean backwards, guint match);

// Replace the selection if it's a match for text, or every match: how many
guint64 neatpad_text_view_replace(NeatpadTextView *view, const char *text, const char *replacement, guint match,
                                  gboolean all);

// Line endings in the selection, or the whole document, made one kind: TXL_CRLF,
// TXL_LF or TXL_CR, or 0 for the document's own (normalizing them). FALSE if
// the text is read-only.
gboolean neatpad_text_view_convert_line_endings(NeatpadTextView *view, guint format);

// The column TXS_LONGLINES highlights lines beyond
void neatpad_text_view_set_long_line(NeatpadTextView *view, guint column);

// Highlight every match of text (NULL or "" for none), as it's typed; filter
// shows only the lines that match, with context lines round them, read-only,
// found in the background. Saving and the document's details are still the
// whole document's.
void neatpad_text_view_show_matches(NeatpadTextView *view, const char *text, guint match, gboolean filter);

// Lines shown before and after each filtered match: 0 for matches only
void neatpad_text_view_set_filter_context(NeatpadTextView *view, guint lines);

// Extra pixels above and below each line
void neatpad_text_view_set_line_spacing(NeatpadTextView *view, guint above, guint below);

// Move the caret to the start of a line, from 0. FALSE if the document hasn't
// that line, or hasn't indexed as far yet.
gboolean neatpad_text_view_goto_line(NeatpadTextView *view, guint64 line);

// Whether goto_line can go to a line, from 0, as it stands: TDR_OK, TDR_PENDING_INDEX
// for one past the indexed part (index the file, then ask again), or TDR_FAILED
// for one the document hasn't
TEXT_RESULT neatpad_text_view_can_goto_line(NeatpadTextView *view, guint64 line);

// The font, as Pango describes one: "Monospace 11"
void neatpad_text_view_set_font(NeatpadTextView *view, const char *font);

// TXS_* styles: those in mask become those in styles
void neatpad_text_view_set_style(NeatpadTextView *view, guint mask, guint styles);

// Characters from one tab stop to the next
void neatpad_text_view_set_tab_width(NeatpadTextView *view, guint width);

// The colours, from palettes (src/TextView/palettes): the text of a .palette
// file laid over Adwaita's, or Adwaita's alone for NULL. dark chooses the
// style, and accent is the accent colour (Adwaita blue for NULL). The built-in
// palettes are resources, in NEATPAD_PALETTES.
#define NEATPAD_PALETTES "/net/catch22/Neatpad/palettes"

void neatpad_text_view_set_palette(NeatpadTextView *view, const char *palette, gboolean dark, const GdkRGBA *accent);

// Adwaita's colours alone
void neatpad_text_view_set_scheme(NeatpadTextView *view, gboolean dark, const GdkRGBA *accent);

// A TXC_* colour, as the palette set it: TXC_BACKGROUND, TXC_LINENUMBERTEXT...
void neatpad_text_view_get_colour(NeatpadTextView *view, guint index, GdkRGBA *colour);

// A colour for the window round the text, such as "sidebar": FALSE if the
// palette doesn't give it
gboolean neatpad_text_view_get_window_colour(NeatpadTextView *view, const char *key, GdkRGBA *colour);

// Any key's colour as the palette was resolved (palettes/README.md: "text",
// "keyword", "sidebar"...), and for a syntax style whether it's bold or italic
// (either can be NULL): FALSE for a key it hasn't
gboolean neatpad_text_view_get_palette_colour(NeatpadTextView *view, const char *key, GdkRGBA *colour,
                                             gboolean *bold, gboolean *italic);

// The palette's key for what's painted at x, y in the widget: "keyword",
// "line-number-text", "selection", "current-line"...
const char *neatpad_text_view_palette_key_at(NeatpadTextView *view, double x, double y);

// The same for the character at the caret: the one after it, or at the end of
// a line, the one before
const char *neatpad_text_view_palette_key_at_caret(NeatpadTextView *view);

// Colours the text by the first of the syntax definitions (src/TextView/syntax)
// whose file patterns match the file's name, or by none: returns which, or -1
int neatpad_text_view_choose_syntax(NeatpadTextView *view, const char *const *definitions, int count,
                                    const char *filename);

// Colours the text by a syntax definition, whatever the file's name, or by
// none (0): FALSE if it can't be read
gboolean neatpad_text_view_set_syntax(NeatpadTextView *view, const char *definition);

// What's wrong with a syntax definition, such as "12: unknown kind 'coment'",
// or NULL if it can be used (g_free it)
char *neatpad_text_view_check_syntax(const char *definition);

// The caret's line (from 0; an estimate past the indexed part of a large file)
// and its column, in characters from the line's start
void neatpad_text_view_get_cursor(NeatpadTextView *view, guint64 *line, guint64 *column, gboolean *line_known);

gboolean neatpad_text_view_undo(NeatpadTextView *view);
gboolean neatpad_text_view_redo(NeatpadTextView *view);
gboolean neatpad_text_view_can_undo(NeatpadTextView *view);
gboolean neatpad_text_view_can_redo(NeatpadTextView *view);

// The caret to the bracket that pairs with the one beside it: FALSE if there's none
gboolean neatpad_text_view_jump_to_bracket(NeatpadTextView *view);

// The selected lines, or the caret's, reshaped by a TVF_* action, as one undo
// step: FALSE if there was nothing to do
gboolean neatpad_text_view_format(NeatpadTextView *view, guint action);

void neatpad_text_view_cut(NeatpadTextView *view);
void neatpad_text_view_copy(NeatpadTextView *view);
void neatpad_text_view_paste(NeatpadTextView *view);
void neatpad_text_view_select_all(NeatpadTextView *view);

G_END_DECLS

#endif
