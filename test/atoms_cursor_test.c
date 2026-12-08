// atoms_cursor_test.go, carried over from the Rust's tests/atoms_cursor_test.rs: each of these left
// the cursor, or a selection's start, inside an atom, and deleting a selection from there with
// Ctrl+D panicked (CMP-1).
#include "composer_test.h"

static void not_in_atom(struct composer_box *b) {
    size_t at;
    str p = composer_paragraph(b, &at);
    struct composer_spans atoms = {};
    composer_atoms_in(b, p, &atoms);
    for (size_t i = 0; i < atoms.len; i++) {
        EXPECT(!(atoms.items[i].start < at && at < atoms.items[i].end));
    }
    composer_spans_drop(b->a, &atoms);
}

static void cursor_reads(struct composer_box *b) {
    ptrdiff_t row, col;
    composer_cursor(b, &row, &col);
}

// Undo puts back a cursor saved before the pattern made an atom around it.
TEST(undo_then_deleting_a_selection_from_inside_an_atom) {
    struct composer_box *b = box_of(40, 5, "⟦tmux.window⟧ x");
    composer_set_position(b, 0, len_of("⟦tm")); // No atoms yet, so the cursor may be here.
    typed(b, "y");
    set_marked(b);
    EXPECT(composer_undo(b));
    not_in_atom(b);
    press(b, TCELL_KEY_END, TCELL_MOD_SHIFT);
    press(b, TCELL_KEY_CTRL_D, TCELL_MOD_CTRL);
    COMPOSER_EXPECT_VALUE(b, ""); // the atom and the rest gone
    cursor_reads(b);
    composer_drop(b);
}

// Typing the opening bracket makes an atom around the cursor.
TEST(typing_that_makes_an_atom_around_the_cursor) {
    struct composer_box *b = atom_box(40, "tmux.window⟧ x");
    composer_set_position(b, 0, 0);
    typed(b, "⟦");
    not_in_atom(b);
    press(b, TCELL_KEY_END, TCELL_MOD_SHIFT);
    press(b, TCELL_KEY_CTRL_D, TCELL_MOD_CTRL);
    cursor_reads(b);
    composer_drop(b);
}

// Joining two lines makes an atom across the join, around the cursor.
TEST(joining_lines_that_makes_an_atom_around_the_cursor) {
    struct composer_box *b = atom_box(40, "⟦tmux\n.window⟧ x");
    composer_set_position(b, 1, 0);
    press(b, TCELL_KEY_BACKSPACE2, TCELL_MOD_NONE);
    not_in_atom(b);
    press(b, TCELL_KEY_END, TCELL_MOD_SHIFT);
    press(b, TCELL_KEY_CTRL_D, TCELL_MOD_CTRL);
    cursor_reads(b);
    composer_drop(b);
}

// A selection made before the pattern is set can start inside an atom: composer_set_atoms moves
// the cursor out of one, not the selection's other end.
TEST(deleting_a_selection_anchored_inside_an_atom) {
    struct composer_box *b = box_of(40, 5, "⟦tmux.window⟧ x");
    composer_set_position(b, 0, len_of("⟦tm"));
    press(b, TCELL_KEY_END, TCELL_MOD_SHIFT);
    set_marked(b);
    press(b, TCELL_KEY_CTRL_D, TCELL_MOD_CTRL);
    COMPOSER_EXPECT_VALUE(b, ""); // the atom and the rest gone
    COMPOSER_EXPECT_POSITION(b, 0, 0);
    cursor_reads(b);
    composer_drop(b);
}
