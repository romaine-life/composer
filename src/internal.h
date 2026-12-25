// What composer's files share: the box itself, its layout, atoms and selection places, and the
// text helpers. The tests read it too, as the Rust's tests read the crate's private fields.
#ifndef COMPOSER_INTERNAL_H
#define COMPOSER_INTERNAL_H

#include "composer.h"

#include <stddef.h>
#include <stdint.h>
#include <uchar.h>

#include "base.h"
#include "tcell.h"

// How many changes Undo goes back through.
enum : size_t { composer_undo_limit = 100 };

// A place in the message: a line of it and a byte offset in that line.
struct composer_place {
    size_t line;
    size_t pos;
};

// An atom's byte range in its paragraph.
struct composer_span {
    size_t start;
    size_t end;
};

// A paragraph's atoms, in order.
struct composer_spans {
    struct composer_span *items;
    size_t len;
    size_t cap;
};

// One screen row of the message: bytes start to end of a paragraph.
struct composer_row {
    size_t para;
    size_t start;
    size_t end;
};

// One grapheme placed in a shown row.
struct composer_cell {
    str text; // the grapheme: part of the paragraph, the placeholder, or a constant
    size_t col;
    size_t width;
    struct tcell_style style;
    size_t off; // its byte offset in the text it was placed from
    bool atom;  // it is part of an atom
};

// A row's cells.
struct composer_cells {
    struct composer_cell *items;
    size_t len;
    size_t cap;
};

// The message laid out, its rows and the cells they are drawn in: what depends only on its text,
// the box's width and what an atom is. It is kept until one of those changes, since an app asks
// for the box's height and cursor many times a frame and wrapping a long message is the slow part.
// It is the box's: composer_laid gives it, and the next change to the text, the width or the atom
// pattern followed by composer_laid replaces it.
struct composer_layout {
    uint64_t text; // the text it was laid out from, as composer_splice counts
    size_t width;  // the box's width it was laid out at
    uint64_t atom; // the atom pattern it was laid out with, as composer_set_atoms counts
    struct composer_row *rows;
    size_t rows_len;
    size_t rows_cap;
    struct composer_spans *atoms; // each paragraph's atoms
    size_t atoms_len;
    struct composer_cells *cells; // each row's cells (composer_placed), filled as rows are first shown
    bool *placed;                 // which rows' cells are filled
};

// The message as it was before a change, for Undo.
struct composer_snapshot {
    struct buf *paras;
    size_t paras_len;
    size_t line;
    size_t pos;
};

// A list of snapshots, the most recent last.
struct composer_history {
    struct composer_snapshot *items;
    size_t len;
    size_t cap;
};

// An atom pattern, compiled (atoms.c).
struct composer_pattern;

struct composer_box {
    struct allocator *a;
    // The message's lines, which wrap to rows on screen; changed only through composer_splice and
    // composer_restore.
    struct buf *paras;
    size_t paras_len;
    size_t paras_cap;
    uint64_t text;   // counts changes to paras, for the layout to know it is stale
    size_t line;     // the cursor's paragraph
    size_t pos;      // the cursor's byte offset in it, always at a grapheme boundary
    ptrdiff_t goal;  // the column Up and Down aim for, or -1 to take the cursor's

    // The selection runs from anchor to the cursor while selecting; an anchor at the cursor
    // selects nothing.
    struct composer_place anchor;
    bool selecting;

    size_t width;    // columns the box takes on screen
    size_t max_rows; // rows it grows to before it scrolls
    size_t top;      // the first row shown

    struct composer_history undo;
    struct composer_history redo;
    bool typing;       // the last change was typed text, which more typing joins
    char32_t last_typed;

    struct composer_pattern *atom; // what an atom is (composer_set_atoms), or nullptr for none
    uint64_t atom_gen;             // counts composer_set_atoms calls, for the layout

    struct composer_layout *layout; // the message as last laid out, or nullptr before the first
};

// ---- Text (text.c) ----

// s from byte from to byte to; to before from or past the end ends the process, as the Rust's
// slice does.
str composer_sub(str s, size_t from, size_t to);
// The scalar value starting at byte i of s, and its length in bytes: an invalid sequence is one
// byte of U+FFFD.
size_t composer_decode(str s, size_t i, char32_t *r);
// The first and last characters of s, U+FFFD when it is empty.
char32_t composer_first_char(str s);
char32_t composer_last_char(str s);
// r, a Unicode scalar value, as UTF-8 in out: its length.
size_t composer_encode(char32_t r, char out[static 4]);
// A grapheme's width, and whether a line may break after it, from uniseg_step's boundaries.
size_t composer_step_width(str cluster, int32_t boundaries);
// The columns a tab takes: it stays a tab in the message, and is drawn as so many spaces.
enum : size_t { COMPOSER_TAB_WIDTH = 4 };
bool composer_can_break(int32_t boundaries);
// A character may be in a message: not a control character, nor one of the bidirectional controls
// that would reorder how the text around it is shown.
bool composer_kept(char32_t r);
// Puts text made safe to keep and draw on the end of out: "\r\n" and "\r" become "\n", a tab
// becomes spaces, other control characters go, and invalid UTF-8 becomes U+FFFD.
void composer_clean(str s, struct buf *out);
// The start of the character offset i falls in.
size_t composer_floor_char(str s, size_t i);
// The grapheme boundary before offset i in s, and after it.
size_t composer_before(str s, size_t i);
size_t composer_after(str s, size_t i);

// ---- The box (message.c) ----

// Paragraph i.
str composer_para(const struct composer_box *b, size_t i);
// Replaces paragraphs from to to (not included) by count lines, whose bufs it takes. Every change
// to the text goes through it, so the layout knows the text is new.
void composer_splice(struct composer_box *b, size_t from, size_t to, struct buf *lines, size_t count);
// Puts clean text in at the cursor.
void composer_insert_clean(struct composer_box *b, str s);
// Records the message before a change, for Undo. Typed text joins the change before it, a word at
// a time: a typed space after a word starts a new one.
void composer_save(struct composer_box *b, bool typed, char32_t r);
// Follows an edit: the cursor is never left inside an atom, the column Up and Down aim for is the
// cursor's again, and the cursor stays in view (CMP-1).
void composer_changed(struct composer_box *b);
// Follows a cursor move that isn't Up or Down; it ends a run of typing.
void composer_moved(struct composer_box *b);
// Deletes from paragraph l1 offset p1 to paragraph l2 offset p2, the cursor left where the
// deletion started. An atom it would cut into goes whole.
void composer_remove(struct composer_box *b, size_t l1, size_t p1, size_t l2, size_t p2);
void composer_message_end(struct composer_box *b);

// ---- Layout (layout.c) ----

// The columns text wraps to: one short of the box, so the cursor has a cell after a full row.
size_t composer_text_width(const struct composer_box *b);
// The message laid out as it is now: the kept layout, or a new one when the text, the width or
// the atom pattern has changed since.
struct composer_layout *composer_laid(struct composer_box *b);
// Drops the kept layout, so the next composer_laid lays the message out from nothing.
void composer_layout_forget(struct composer_box *b);
// The index of the row the cursor is on. An offset at the end of a wrapped row is the start of the
// next one.
size_t composer_cursor_row(const struct composer_box *b, const struct composer_layout *l);
// The cursor's column within its row, no further right than the cell kept for it.
size_t composer_column(const struct composer_box *b, struct composer_row r);
// The offset in row i nearest column col without passing it.
size_t composer_at(const struct composer_box *b, const struct composer_layout *l, size_t i, ptrdiff_t col);
// Scrolls so the cursor's row is shown, and no further than the last row.
void composer_reveal(struct composer_box *b);
// Row i is the last of its paragraph.
bool composer_last_row(const struct composer_layout *l, size_t i);

// ---- Atoms (atoms.c) ----

// Where the atoms are in a paragraph: byte ranges, in order, put on the end of out (which owns its
// items, from the box's allocator).
void composer_atoms_in(const struct composer_box *b, str p, struct composer_spans *out);
void composer_spans_drop(struct allocator *a, struct composer_spans *s);
// Moves offset i in p back to the start of the atom it falls inside.
size_t composer_snap(const struct composer_box *b, str p, size_t i);
// Moves offset i in p on to the end of the atom it falls inside.
size_t composer_snap_end(const struct composer_box *b, str p, size_t i);
// The place a step left of offset i in p reaches: a grapheme back, or the start of the atom that
// ends at i.
size_t composer_back(const struct composer_box *b, str p, size_t i);
// The place a step right of offset i in p reaches: a grapheme on, or the end of the atom that
// starts at i.
size_t composer_forward(const struct composer_box *b, str p, size_t i);
// The character at offset i is part of an atom.
bool composer_in_atom(const struct composer_spans *atoms, size_t i);
// Gives back a compiled pattern.
void composer_pattern_drop(struct allocator *a, struct composer_pattern *p);

// ---- Selecting (select.c) ----

// Some text is selected: from the anchor to the cursor, which is the selection's moving end.
bool composer_selected(const struct composer_box *b);
// An edit's first step: with text selected it saves the message for undo and takes the selection
// out, saying so, so the edit replaces it rather than happening beside it.
bool composer_replace_selection(struct composer_box *b);
// A cursor move with Shift held starts here: the selection grows or shrinks from where it was
// anchored, starting at the cursor when nothing was selected. The move follows.
void composer_extend(struct composer_box *b);
// Ends a selection as a plain Left or Right does: the cursor goes to the selection's start or
// end. It says whether there was one to end.
bool composer_collapse(struct composer_box *b, bool to_end);
// Puts the cursor at the message's start.
void composer_message_start(struct composer_box *b);
// The character at offset i of paragraph p is selected.
bool composer_selected_at(const struct composer_box *b, size_t p, size_t i);

// ---- Keys and commands (keys.c, commands.c) ----

void composer_left(struct composer_box *b);
void composer_right(struct composer_box *b);
void composer_word_left(struct composer_box *b);
void composer_word_right(struct composer_box *b);
// Moves the cursor a row up or down, aiming for the column it started from however short the rows
// between. Past the first or last row it is unhandled, for the app to scroll what is above the box.
enum composer_outcome composer_vertical(struct composer_box *b, ptrdiff_t d);
void composer_row_start(struct composer_box *b);
// Moves to the end of the cursor's row; on a wrapped row, before its last character, since its end
// is where the next row starts.
void composer_row_end(struct composer_box *b);
void composer_next_paragraph(struct composer_box *b);
void composer_previous_paragraph(struct composer_box *b);
// The start of the word at or before offset i in s, past any spaces before i.
size_t composer_word_start(str s, size_t i);
// The end of the word at or after offset i in s, past any spaces after i.
size_t composer_word_end(str s, size_t i);
enum composer_outcome composer_run(struct composer_box *b, str name);

// ---- Drawing (draw.c) ----

// The rows on screen, each its graphemes within the box's width.
struct composer_shown {
    struct composer_cells *rows;
    size_t len;
};
void composer_shown(struct composer_box *b, const struct composer_styles *st, struct composer_shown *out);
void composer_shown_drop(struct allocator *a, struct composer_shown *s);
// Puts the cursor at a cell of the box as shown.
void composer_place(struct composer_box *b, ptrdiff_t x, ptrdiff_t y);
// Appends a cell to a row, growing it from a.
void composer_cells_push(struct allocator *a, struct composer_cells *cs, struct composer_cell c);
void composer_cells_drop(struct allocator *a, struct composer_cells *cs);

#endif
