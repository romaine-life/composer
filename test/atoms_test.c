// atoms_test.go, carried over from the Rust's tests/atoms_test.rs.
#include "composer_test.h"

TEST(backspace_takes_an_atom_whole) {
    struct composer_box *b = atom_box(40, "a ⟦tmux.window⟧");
    press(b, TCELL_KEY_BACKSPACE2, TCELL_MOD_NONE);
    COMPOSER_EXPECT_VALUE(b, "a ");
    EXPECT(composer_undo(b));
    COMPOSER_EXPECT_VALUE(b, "a ⟦tmux.window⟧");
    composer_drop(b);
}

TEST(delete_takes_an_atom_whole) {
    struct composer_box *b = atom_box(40, "⟦tmux.window⟧ b");
    composer_set_position(b, 0, 0);
    press(b, TCELL_KEY_DELETE, TCELL_MOD_NONE);
    COMPOSER_EXPECT_VALUE(b, " b");
    composer_drop(b);
}

TEST(the_cursor_steps_over_an_atom) {
    struct composer_box *b = atom_box(40, "a⟦tmux.window⟧b");
    composer_set_position(b, 0, 1);
    press(b, TCELL_KEY_RIGHT, TCELL_MOD_NONE);
    EXPECT_EQ(pos_of(b), strlen("a⟦tmux.window⟧")); // right
    press(b, TCELL_KEY_LEFT, TCELL_MOD_NONE);
    EXPECT_EQ(pos_of(b), 1); // left
    composer_drop(b);
}

TEST(the_cursor_is_never_placed_inside_an_atom) {
    struct composer_box *b = atom_box(40, "a ⟦tmux.window⟧");
    composer_set_position(b, 0, 6);
    EXPECT_EQ(pos_of(b), 2); // set_position: the atom's start
    composer_click(b, 8, 0);
    EXPECT_EQ(pos_of(b), 2); // click: the atom's start
    typed(b, "x");
    COMPOSER_EXPECT_VALUE(b, "a x⟦tmux.window⟧"); // typed at the atom
    composer_drop(b);
}

TEST(a_word_deletion_takes_an_atom_whole) {
    struct composer_box *b = atom_box(40, "see ⟦claude-harness.side-panel⟧");
    press(b, TCELL_KEY_CTRL_W, TCELL_MOD_NONE);
    COMPOSER_EXPECT_VALUE(b, "see "); // Ctrl+W
    composer_drop(b);
    b = atom_box(40, "see ⟦claude-harness.side-panel⟧ now");
    composer_set_position(b, 0, len_of("see "));
    press(b, TCELL_KEY_CTRL_K, TCELL_MOD_NONE);
    COMPOSER_EXPECT_VALUE(b, "see "); // Ctrl+K
    composer_drop(b);
}

TEST(an_atom_wraps_whole) {
    // Without atoms the hyphen is a place to break.
    struct composer_box *b = atom_box(30, "abcdefghij ⟦claude-harness.side-panel⟧");
    EXPECT_EQ(composer_rows(b), 2);
    struct composer_shown shown;
    composer_shown(b, &(struct composer_styles){}, &shown);
    struct buf second;
    buf_init(&second, alloc_heap());
    row_text(&shown.rows[1], &second);
    EXPECT_STR_EQ(text_of(&second), STR("⟦claude-harness.side-panel⟧")); // the second row, the atom whole
    buf_drop(&second);
    composer_shown_drop(b->a, &shown);
    composer_drop(b);
}

TEST(an_atom_is_drawn_in_its_style) {
    struct composer_box *b = atom_box(40, "a ⟦x.y⟧ b");
    struct composer_styles st = {.atom = tcell_style_reverse(TCELL_STYLE_DEFAULT, true)};
    struct composer_shown shown;
    composer_shown(b, &st, &shown);
    for (size_t k = 0; k < shown.rows[0].len; k++) {
        struct composer_cell c = shown.rows[0].items[k];
        bool atom = c.off >= 2 && c.off < strlen("a ⟦x.y⟧");
        EXPECT_EQ(tcell_style_eq(c.style, st.atom), atom);
    }
    composer_shown_drop(b->a, &shown);
    composer_drop(b);
}

TEST(pasted_text_with_an_atom_keeps_it) {
    struct composer_box *b = atom_box(40, "");
    composer_insert(b, STR("look at ⟦tmux.pane⟧"));
    press(b, TCELL_KEY_BACKSPACE2, TCELL_MOD_NONE);
    COMPOSER_EXPECT_VALUE(b, "look at ");
    composer_drop(b);
}

TEST(without_atoms_nothing_changes) {
    struct composer_box *b = box_of(40, 5, "a ⟦tmux.window⟧");
    press(b, TCELL_KEY_BACKSPACE2, TCELL_MOD_NONE);
    COMPOSER_EXPECT_VALUE(b, "a ⟦tmux.window");
    composer_drop(b);
}

TEST(replace_turns_a_word_into_an_atom) {
    struct composer_box *b = atom_box(40, "the window is");
    composer_set_position(b, 0, len_of("the window"));
    composer_replace(b, 0, len_of("the "), len_of("the window"), STR("⟦tmux.window⟧"));
    COMPOSER_EXPECT_VALUE(b, "the ⟦tmux.window⟧ is");
    EXPECT_EQ(pos_of(b), strlen("the ⟦tmux.window⟧")); // the cursor after the atom
    EXPECT(composer_undo(b));
    COMPOSER_EXPECT_VALUE(b, "the window is"); // one undo
    composer_drop(b);
}

TEST(replace_starting_inside_an_atom_takes_it_whole) {
    struct composer_box *b = atom_box(40, "x ⟦tmux.window⟧ z");
    composer_replace(b, 0, len_of("x ⟦tmux"), len_of("x ⟦tmux.window⟧"), STR("y"));
    COMPOSER_EXPECT_VALUE(b, "x y z");
    EXPECT_EQ(pos_of(b), strlen("x y"));
    composer_drop(b);
}

// Not in the Go or the Rust, whose patterns were compiled by the app: a pattern PCRE2 refuses
// fails, and the box keeps the atoms it had.
TEST(a_pattern_that_does_not_compile_keeps_the_atoms) {
    struct composer_box *b = atom_box(40, "a ⟦x.y⟧");
    struct error err;
    EXPECT_EQ(composer_set_atoms(b, STR("("), &err), status_failed);
    EXPECT(error_text(&err).len > 0);
    str pattern;
    EXPECT(composer_atoms(b, &pattern));
    EXPECT_STR_EQ(pattern, STR(COMPOSER_MARKED));
    composer_clear_atoms(b);
    EXPECT(!composer_atoms(b, &pattern));
    composer_drop(b);
}
