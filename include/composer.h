// composer: the message box shared by Nelson's terminal apps, gvoice-tui and claude-harness: the
// text, the cursor, wrapping and every editing key, so a change to how typing works reaches both.
// It has no terminal of its own: an app passes it keys and pastes, asks what to show, and draws it
// where it wants, on a screen with composer_draw. It writes no escape codes: a terminal's are
// ix/tui's (kb c-world-strangers-enforced).
//
// Keys, modifiers and styles are tcell's, from ix/tcell-types; widths and line breaks come from
// ix/uniseg; an atom's pattern is PCRE2's (kb c-world-outside-code).
// A box is used from one thread at a time, its reading functions too: an atom search writes the
// pattern's match data.
//
//     struct composer_box *message = composer_new(alloc_heap(), 6); // grows to 6 rows, then scrolls
//     composer_set_width(message, w); // columns it takes; text wraps one short, for the cursor
//     switch (composer_key(message, ev.key, ev.ch, ev.mods)) {
//     case COMPOSER_SEND: ...       // send composer_value's text, then composer_reset
//     case COMPOSER_UNHANDLED: ...  // the app's own key
//     case COMPOSER_HANDLED: break;
//     }
//     composer_insert(message, pasted); // a paste, or text a command puts in, as one change
//     composer_draw(message, &screen, x, y, &styles, true); // on a screen, its cursor shown
//     composer_drop(message);
//
// Text is ix/base's str: bytes and their length, borrowed. What the box keeps is valid UTF-8: text
// given to it that isn't has each byte that starts no valid sequence made U+FFFD, as uniseg reads
// it. Offsets are bytes into a line of the message.
#ifndef COMPOSER_H
#define COMPOSER_H

#include <stddef.h>
#include <stdint.h>
#include <uchar.h>

#include "base.h"
#include "tcell.h"

// What a key did (Go: composer.Result).
enum composer_outcome : uint8_t {
    COMPOSER_UNHANDLED, // the key isn't the box's, so the app may use it
    COMPOSER_HANDLED,   // the box used the key, whether or not anything changed
    COMPOSER_SEND,      // Enter: the box keeps the text; the app sends composer_value and resets it
};

// One message being written (Go: composer.Box). Made by composer_new, dropped by composer_drop.
struct composer_box;

// An empty box that grows to max_rows rows and then scrolls (Go: New), its memory from a.
[[nodiscard]] struct composer_box *composer_new(struct allocator *a, ptrdiff_t max_rows);
// Gives back the box and everything it holds. A null box does nothing.
void composer_drop(struct composer_box *b);

// ---- The message (Go: box.go) ----

// Sets the columns the box takes on screen. The text wraps one column short of it, so the cursor
// has room after a full row.
void composer_set_width(struct composer_box *b, ptrdiff_t w);
// The columns the box takes on screen.
size_t composer_width(const struct composer_box *b);
// Sets the rows the box grows to before it scrolls.
void composer_set_max_rows(struct composer_box *b, ptrdiff_t n);

// The whole message, its lines joined by "\n", put on the end of out.
void composer_value(const struct composer_box *b, struct buf *out);
// Nothing is typed.
bool composer_empty(const struct composer_box *b);
// Replaces the message, the cursor at its end, and starts a fresh undo history: a draft brought
// back or a sent message cleared isn't an edit to undo.
void composer_set_value(struct composer_box *b, str s);
// Empties the box.
void composer_reset(struct composer_box *b);

// Puts text in at the cursor as one change, as a paste or a picked command does, in place of the
// selection when there is one. Line breaks and tabs stay, a tab drawn as four spaces; other control characters
// are dropped, so nothing typed or pasted can reach the terminal as a command.
void composer_insert(struct composer_box *b, str s);
// Puts text in place of bytes start to end of a line of the message, as one change, with the
// cursor after it: as an app turns a word typed into what was picked for it. The range is kept
// within the line, and an atom it cuts into goes whole. An offset inside a character is taken back
// to its start. s may be the box's own text, such as a slice of composer_paragraph's line.
void composer_replace(struct composer_box *b, ptrdiff_t line, ptrdiff_t start, ptrdiff_t end, str s);

// The cursor's line of the message, and in *pos the cursor's byte offset in it, for an app that
// inserts with regard to the words around the cursor. The line is the box's, until it next changes.
str composer_paragraph(const struct composer_box *b, size_t *pos);
// The cursor's line of the message and its byte offset in that line.
void composer_position(const struct composer_box *b, size_t *line, size_t *pos);
// Puts the cursor at a line of the message and a byte offset in it, each kept within the message
// and the offset moved back to a character's start.
void composer_set_position(struct composer_box *b, ptrdiff_t line, ptrdiff_t offset);
// Puts the cursor at the end of the message, selecting nothing.
void composer_move_to_end(struct composer_box *b);

// Takes back the last change. It says whether there was one.
bool composer_undo(struct composer_box *b);
// Puts back what composer_undo took. It says whether there was anything.
bool composer_redo(struct composer_box *b);
// Makes the message with text in at the cursor what composer_redo puts back next, before all that was undone; the message
// itself stays as it is. For text typed elsewhere in an app that may have been meant for the message.
void composer_offer(struct composer_box *b, str s);

// ---- Keys (Go: keys.go) ----

// Takes a key as tcell reports it: the key, the character typed with TCELL_KEY_RUNE, and the
// modifiers. Enter sends. Shift+Enter, Alt+Enter and Ctrl+J start a new line; Windows Terminal, as
// at-terminal sets it up, sends Shift+Enter as Alt+Enter. Keys the box doesn't use (Esc, Tab,
// PgUp, Ctrl+C, Up on the first row, and so on) come back COMPOSER_UNHANDLED for the app.
enum composer_outcome composer_key(struct composer_box *b, tcell_key k, char32_t r, tcell_mod m);

// ---- Commands (Go: commands.go) ----

// The box's commands, by the name an app's command palette lists them under.
#define COMPOSER_NEW_LINE STR("new-line")
#define COMPOSER_NEXT_PARAGRAPH STR("next-paragraph")
#define COMPOSER_PREVIOUS_PARAGRAPH STR("previous-paragraph")
#define COMPOSER_UNDO STR("undo")
#define COMPOSER_REDO STR("redo")

// One of the box's commands as an app's palette lists it.
struct composer_command {
    str name;
    str description;
    str keys; // the keys that run it, as the palette names them
};

// Every command the box has, for an app's palette to list as they are and run with composer_do,
// so both apps name the same keys for the same thing.
extern const struct composer_command composer_commands[];
extern const size_t composer_commands_count;

// Runs one of the box's commands by name. It says whether the name is one (Go: Do).
bool composer_do(struct composer_box *b, str name);

// ---- Atoms (Go: atoms.go) ----

// Makes each stretch of the message that pattern matches one unit, an atom: the cursor steps over
// it whole and never stops inside it, Backspace and Delete take it whole, a deletion that would
// cut into it takes all of it, it wraps to a row of its own rather than split (unless it is wider
// than a row), and composer_draw shows it in the styles' atom. The text stays the
// message's own, so composer_value, composer_set_value, composer_insert, undo and a draft carry
// atoms as text: whatever matches the pattern is one, however it got there.
//
// The pattern is the app's: claude-harness marks the objects picked from its menu (ATC-191). It
// should match nothing that typing next to an atom extends, such as a delimited form. It is
// PCRE2's, matched as UTF-8 with Unicode properties, so \w, \d, \s and \b are Unicode-aware as the
// Rust regex's were. A pattern PCRE2 can't compile fails with err set, and the box keeps what it
// had.
STATUS enum status composer_set_atoms(struct composer_box *b, str pattern, struct error *err);
// No atoms: what composer_set_atoms set is taken off.
void composer_clear_atoms(struct composer_box *b);
// Whether atoms are set, and with them their pattern in *pattern, the box's until it next changes.
bool composer_atoms(const struct composer_box *b, str *pattern);

// ---- Layout (Go: layout.go) ----

// How many rows the whole message wraps to.
size_t composer_rows(struct composer_box *b);
// How many rows the box takes on screen: its rows, up to its maximum.
size_t composer_height(struct composer_box *b);
// The row of the message shown first, 0 until the message outgrows the box and scrolls.
size_t composer_top(const struct composer_box *b);
// Where the cursor is within the box as shown: its row from the box's top and its column.
void composer_cursor(struct composer_box *b, ptrdiff_t *row, ptrdiff_t *col);

// ---- Selecting (Go: select.go) ----

// Some of the message is selected.
bool composer_selecting(const struct composer_box *b);
// The selected text, its lines joined by "\n", put on the end of out: nothing when nothing is
// selected.
void composer_selection(const struct composer_box *b, struct buf *out);
// Leaves the cursor where it is and selects nothing.
void composer_clear_selection(struct composer_box *b);
// Takes the selected text out of the message as one change and puts it on the end of out, for an
// app to put on the clipboard; nothing when nothing is selected.
void composer_cut(struct composer_box *b, struct buf *out);
// Selects the whole message, the cursor at its end.
void composer_select_all(struct composer_box *b);
// Moves the selection's end to a cell of the box as shown, as the mouse does with its button held
// after composer_click: the selection runs from where it was clicked. A cell above or below the
// box scrolls it a row.
void composer_drag(struct composer_box *b, ptrdiff_t x, ptrdiff_t y);
// Selects the word at a cell of the box as shown, as a double-click does; on a space, the run of
// spaces. An atom goes whole.
void composer_select_word(struct composer_box *b, ptrdiff_t x, ptrdiff_t y);
// Selects the line of the message at a cell of the box as shown, all of its rows, as a
// triple-click does.
void composer_select_line(struct composer_box *b, ptrdiff_t x, ptrdiff_t y);

// ---- Drawing (Go: draw.go) ----

// How the box draws: the message and the placeholder shown while it is empty; the cursor is the
// screen's own. The zero value is the default: every style tcell's default and no placeholder
// text.
struct composer_styles {
    struct tcell_style text;
    struct tcell_style placeholder;
    struct tcell_style atom;      // how an atom is drawn; left unset, as the message is
    struct tcell_style selection; // how selected text is drawn; left unset, the message reversed
    str placeholder_text;         // shown while nothing is typed; "" shows none; borrowed
};

// What composer_draw draws on, as tcell's Screen does. An app's screen holds one as its first
// member and casts back from it.
struct composer_screen {
    // One cell: its first character, the characters combined with it, and its style.
    void (*set_content)(struct composer_screen *self, ptrdiff_t x, ptrdiff_t y, char32_t primary,
                        const char32_t *combining, size_t combining_count, struct tcell_style style);
    void (*show_cursor)(struct composer_screen *self, ptrdiff_t x, ptrdiff_t y);
};

// Draws the box with its top left at x, y, composer_width columns wide and composer_height rows
// tall, and with focused puts the terminal's cursor where the box's is.
void composer_draw(struct composer_box *b, struct composer_screen *s, ptrdiff_t x, ptrdiff_t y,
                   const struct composer_styles *st, bool focused);
// Puts the cursor at a cell of the box as shown, x and y from its top left, selecting nothing;
// composer_drag from there selects.
void composer_click(struct composer_box *b, ptrdiff_t x, ptrdiff_t y);

#endif
