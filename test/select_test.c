// select_test.go, carried over from the Rust's tests/select_test.rs.
#include "composer_test.h"

static const tcell_mod shift = TCELL_MOD_SHIFT;
static const tcell_mod ctrl_shift = (tcell_mod)((uint32_t)TCELL_MOD_SHIFT | (uint32_t)TCELL_MOD_CTRL);

TEST(shift_arrows_select) {
    struct composer_box *b = box_of(40, 5, "hello world");
    press(b, TCELL_KEY_LEFT, shift);
    press(b, TCELL_KEY_LEFT, shift);
    COMPOSER_EXPECT_SELECTION(b, "ld");
    press(b, TCELL_KEY_RIGHT, shift);
    COMPOSER_EXPECT_SELECTION(b, "d");
    press(b, TCELL_KEY_RIGHT, shift);
    COMPOSER_EXPECT_SELECTION(b, "");
    press(b, TCELL_KEY_LEFT, ctrl_shift);
    COMPOSER_EXPECT_SELECTION(b, "world");
    press(b, TCELL_KEY_LEFT, ctrl_shift);
    COMPOSER_EXPECT_SELECTION(b, "hello world");
    composer_drop(b);
}

TEST(shift_home_and_end_select_to_the_rows_ends) {
    struct composer_box *b = box_of(40, 5, "one\ntwo three");
    composer_set_position(b, 1, 3);
    press(b, TCELL_KEY_HOME, shift);
    COMPOSER_EXPECT_SELECTION(b, "two");
    press(b, TCELL_KEY_END, shift);
    COMPOSER_EXPECT_SELECTION(b, " three");
    press(b, TCELL_KEY_HOME, ctrl_shift);
    COMPOSER_EXPECT_SELECTION(b, "one\ntwo");
    composer_set_position(b, 0, 1);
    press(b, TCELL_KEY_END, ctrl_shift);
    COMPOSER_EXPECT_SELECTION(b, "ne\ntwo three");
    composer_drop(b);
}

TEST(ctrl_home_and_end_alone_stay_the_apps) {
    struct composer_box *b = box_of(40, 5, "one");
    EXPECT_EQ(press(b, TCELL_KEY_HOME, TCELL_MOD_CTRL), COMPOSER_UNHANDLED);
    EXPECT_EQ(press(b, TCELL_KEY_END, TCELL_MOD_CTRL), COMPOSER_UNHANDLED);
    composer_drop(b);
}

TEST(shift_up_and_down_select_rows_and_past_the_ends) {
    struct composer_box *b = box_of(40, 5, "abc\ndef\nghi");
    composer_set_position(b, 1, 1);
    press(b, TCELL_KEY_DOWN, shift);
    COMPOSER_EXPECT_SELECTION(b, "ef\ng");
    press(b, TCELL_KEY_DOWN, shift);
    COMPOSER_EXPECT_SELECTION(b, "ef\nghi");
    composer_set_position(b, 1, 1);
    press(b, TCELL_KEY_UP, shift);
    COMPOSER_EXPECT_SELECTION(b, "bc\nd");
    EXPECT_EQ(press(b, TCELL_KEY_UP, shift), COMPOSER_HANDLED); // Shift+Up on the first row
    COMPOSER_EXPECT_SELECTION(b, "abc\nd");
    // Ctrl+Shift+Down moves the end to the next line of the message's start.
    press(b, TCELL_KEY_DOWN, ctrl_shift);
    COMPOSER_EXPECT_SELECTION(b, "d");
    composer_drop(b);
}

TEST(a_plain_move_ends_the_selection) {
    struct composer_box *b = box_of(40, 5, "hello world");
    composer_set_position(b, 0, 6);
    press(b, TCELL_KEY_RIGHT, shift);
    press(b, TCELL_KEY_RIGHT, shift);
    press(b, TCELL_KEY_LEFT, TCELL_MOD_NONE);
    COMPOSER_EXPECT_SELECTION(b, "");
    EXPECT_EQ(pos_of(b), 6); // Left: the selection's start
    press(b, TCELL_KEY_LEFT, shift);
    press(b, TCELL_KEY_RIGHT, TCELL_MOD_NONE);
    EXPECT_EQ(pos_of(b), 6); // Right: the selection's end
    press(b, TCELL_KEY_END, shift);
    press(b, TCELL_KEY_HOME, TCELL_MOD_NONE);
    COMPOSER_EXPECT_SELECTION(b, "");
    composer_drop(b);
}

TEST(typing_replaces_the_selection_as_one_change) {
    struct composer_box *b = box_of(40, 5, "hello world");
    press(b, TCELL_KEY_LEFT, ctrl_shift);
    typed(b, "there");
    COMPOSER_EXPECT_VALUE(b, "hello there");
    EXPECT(composer_undo(b));
    COMPOSER_EXPECT_VALUE(b, "hello world");
    composer_drop(b);
}

TEST(edits_take_the_selection) {
    static const struct {
        tcell_key k;
        tcell_mod m;
    } keys[] = {
        {TCELL_KEY_BACKSPACE2, TCELL_MOD_NONE}, // Backspace
        {TCELL_KEY_DELETE, TCELL_MOD_NONE},     // Delete
        {TCELL_KEY_CTRL_W, TCELL_MOD_CTRL},     // Ctrl+W
        {TCELL_KEY_CTRL_K, TCELL_MOD_CTRL},     // Ctrl+K
        {TCELL_KEY_CTRL_U, TCELL_MOD_CTRL},     // Ctrl+U
    };
    // Each key, then an empty insert, which changes nothing.
    for (size_t i = 0; i <= sizeof keys / sizeof keys[0]; i++) {
        struct composer_box *b = box_of(40, 5, "one two three");
        composer_set_position(b, 0, 4);
        for (int k = 0; k < 3; k++) {
            press(b, TCELL_KEY_RIGHT, shift);
        }
        if (i < sizeof keys / sizeof keys[0]) {
            press(b, keys[i].k, keys[i].m);
            COMPOSER_EXPECT_VALUE(b, "one  three");
        } else {
            composer_insert(b, STR(""));
            COMPOSER_EXPECT_VALUE(b, "one two three");
        }
        composer_drop(b);
    }
}

TEST(a_paste_replaces_the_selection) {
    struct composer_box *b = box_of(40, 5, "one\ntwo\nthree");
    composer_set_position(b, 0, 1);
    press(b, TCELL_KEY_DOWN, shift);
    composer_insert(b, STR("X\nY"));
    COMPOSER_EXPECT_VALUE(b, "oX\nYwo\nthree");
    EXPECT(composer_undo(b));
    COMPOSER_EXPECT_VALUE(b, "one\ntwo\nthree");
    composer_drop(b);
}

TEST(new_line_replaces_the_selection) {
    struct composer_box *b = box_of(40, 5, "ab");
    press(b, TCELL_KEY_LEFT, shift);
    press(b, TCELL_KEY_ENTER, shift);
    COMPOSER_EXPECT_VALUE(b, "a\n");
    composer_drop(b);
}

TEST(cut_takes_the_selection_and_gives_it_back) {
    struct composer_box *b = box_of(40, 5, "one two");
    press(b, TCELL_KEY_LEFT, ctrl_shift);
    struct buf cut;
    buf_init(&cut, alloc_heap());
    composer_cut(b, &cut);
    EXPECT_STR_EQ(text_of(&cut), STR("two"));
    COMPOSER_EXPECT_VALUE(b, "one ");
    buf_clear(&cut);
    composer_cut(b, &cut);
    EXPECT_EQ(cut.len, 0); // a cut with nothing selected gives nothing
    buf_drop(&cut);
    EXPECT(composer_undo(b));
    COMPOSER_EXPECT_VALUE(b, "one two");
    composer_drop(b);
}

TEST(select_all) {
    struct composer_box *b = box_of(40, 5, "one\ntwo");
    composer_set_position(b, 0, 1);
    composer_select_all(b);
    COMPOSER_EXPECT_SELECTION(b, "one\ntwo");
    composer_clear_selection(b);
    COMPOSER_EXPECT_SELECTION(b, "");
    composer_drop(b);
}

TEST(setting_the_message_or_undoing_ends_the_selection) {
    struct composer_box *b = box_of(40, 5, "one");
    typed(b, "x");
    composer_select_all(b);
    EXPECT(composer_undo(b));
    COMPOSER_EXPECT_SELECTION(b, "");
    composer_select_all(b);
    composer_set_value(b, STR("new"));
    COMPOSER_EXPECT_SELECTION(b, "");
    composer_select_all(b);
    composer_move_to_end(b);
    COMPOSER_EXPECT_SELECTION(b, "");
    composer_select_all(b);
    composer_replace(b, 0, 0, 1, STR("N"));
    COMPOSER_EXPECT_SELECTION(b, "");
    composer_drop(b);
}

TEST(dragging_selects_from_the_click) {
    struct composer_box *b = box_of(10, 5, "abcdefgh ijklmno");
    composer_click(b, 2, 0);
    composer_drag(b, 5, 0);
    COMPOSER_EXPECT_SELECTION(b, "cde");
    composer_drag(b, 3, 1);
    COMPOSER_EXPECT_SELECTION(b, "cdefgh ijk");
    composer_drag(b, 0, 0);
    COMPOSER_EXPECT_SELECTION(b, "ab");
    composer_click(b, 4, 0);
    COMPOSER_EXPECT_SELECTION(b, "");
    composer_drop(b);
}

TEST(dragging_past_the_box_scrolls_it) {
    struct composer_box *b = box_of(10, 2, "a\nb\nc\nd");
    composer_set_position(b, 0, 0);
    composer_click(b, 0, 1);
    composer_drag(b, 0, 2);
    EXPECT_EQ(composer_top(b), 1); // after dragging below the box
    COMPOSER_EXPECT_SELECTION(b, "b\n");
    composer_drop(b);
}

TEST(double_and_triple_click_select_a_word_and_a_line) {
    struct composer_box *b = box_of(40, 5, "one two  three\nnext");
    composer_select_word(b, 5, 0);
    COMPOSER_EXPECT_SELECTION(b, "two");
    composer_select_word(b, 8, 0);
    COMPOSER_EXPECT_SELECTION(b, "  ");
    composer_select_word(b, 30, 0);
    COMPOSER_EXPECT_SELECTION(b, "three");
    composer_select_line(b, 2, 1);
    COMPOSER_EXPECT_SELECTION(b, "next");
    composer_drop(b);
}

TEST(double_click_takes_an_atom_whole) {
    struct composer_box *b = atom_box(40, "see ⟦tmux.window⟧ now");
    composer_select_word(b, 6, 0);
    COMPOSER_EXPECT_SELECTION(b, "⟦tmux.window⟧");
    composer_drop(b);
}

TEST(shift_selection_steps_over_an_atom) {
    struct composer_box *b = atom_box(40, "a ⟦tmux.window⟧");
    press(b, TCELL_KEY_LEFT, shift);
    COMPOSER_EXPECT_SELECTION(b, "⟦tmux.window⟧");
    composer_drop(b);
}

TEST(the_selection_is_drawn) {
    struct composer_styles st = {.selection = tcell_style_background(TCELL_STYLE_DEFAULT, TCELL_COLOR_NAVY)};
    struct composer_box *b = box_of(10, 3, "abc");
    press(b, TCELL_KEY_LEFT, shift);
    struct composer_fake_screen s;
    fake_screen_init(&s);
    composer_draw(b, &s.screen, 0, 0, &st, true);
    EXPECT(tcell_style_eq(fake_style(&s, 0, 0), TCELL_STYLE_DEFAULT));
    EXPECT(tcell_style_eq(fake_style(&s, 1, 0), TCELL_STYLE_DEFAULT));
    EXPECT_CSTR_EQ(fake_cell(&s, 2, 0), "c");
    EXPECT(tcell_style_eq(fake_style(&s, 2, 0), st.selection));
    EXPECT(tcell_style_eq(fake_style(&s, 3, 0), TCELL_STYLE_DEFAULT)); // nothing selected past it
    EXPECT_EQ(s.cursor_x, 2);                                          // the cursor at the selection's edge
    // Unset, the selection is the message reversed.
    fake_screen_init(&s);
    composer_draw(b, &s.screen, 0, 0, &(struct composer_styles){}, false);
    EXPECT(tcell_style_eq(fake_style(&s, 2, 0), tcell_style_reverse(TCELL_STYLE_DEFAULT, true)));
    composer_drop(b);
}

TEST(a_selected_line_break_shows) {
    struct composer_styles st = {.selection = tcell_style_background(TCELL_STYLE_DEFAULT, TCELL_COLOR_NAVY)};
    struct composer_box *b = box_of(10, 3, "a\n\nb");
    composer_set_position(b, 0, 1);
    press(b, TCELL_KEY_DOWN, shift);
    press(b, TCELL_KEY_DOWN, shift);
    struct composer_fake_screen s;
    fake_screen_init(&s);
    composer_draw(b, &s.screen, 0, 0, &st, false);
    EXPECT_CSTR_EQ(fake_cell(&s, 0, 0), "a");
    EXPECT(tcell_style_eq(fake_style(&s, 0, 0), TCELL_STYLE_DEFAULT));
    EXPECT(tcell_style_eq(fake_style(&s, 1, 0), st.selection)); // a's line break
    EXPECT(tcell_style_eq(fake_style(&s, 0, 1), st.selection)); // the empty line's
    // The end is in the last line, at Down's column: its b, and no break after it.
    EXPECT_CSTR_EQ(fake_cell(&s, 0, 2), "b");
    EXPECT(tcell_style_eq(fake_style(&s, 0, 2), st.selection));
    EXPECT(tcell_style_eq(fake_style(&s, 1, 2), TCELL_STYLE_DEFAULT));
    composer_drop(b);
}
