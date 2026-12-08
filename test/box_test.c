// box_test.go, carried over from the Rust's tests/box_test.rs.
#include "composer_test.h"

TEST(enter_sends_and_keeps_the_text) {
    struct composer_box *b = composer_new(alloc_heap(), 5);
    typed(b, "hi");
    EXPECT_EQ(press(b, TCELL_KEY_ENTER, TCELL_MOD_NONE), COMPOSER_SEND);
    COMPOSER_EXPECT_VALUE(b, "hi");
    composer_drop(b);
}

TEST(new_line_keys) {
    static const struct {
        tcell_key k;
        tcell_mod m;
    } keys[] = {
        {TCELL_KEY_ENTER, TCELL_MOD_SHIFT}, // Shift+Enter
        {TCELL_KEY_ENTER, TCELL_MOD_ALT},   // Alt+Enter
        {TCELL_KEY_CTRL_J, TCELL_MOD_CTRL}, // Ctrl+J
    };
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
        struct composer_box *b = composer_new(alloc_heap(), 5);
        typed(b, "a");
        EXPECT_EQ(press(b, keys[i].k, keys[i].m), COMPOSER_HANDLED);
        typed(b, "b");
        COMPOSER_EXPECT_VALUE(b, "a\nb");
        composer_drop(b);
    }
}

TEST(insert_keeps_line_breaks_and_drops_controls) {
    struct composer_box *b = composer_new(alloc_heap(), 5);
    // The paste ends with U+202E, the right-to-left override, written as its bytes so the source
    // itself holds no bidirectional control.
    static const char paste[] = {'o', 'n', 'e', '\r', '\n', 't', 'w', 'o', '\r', 't', 'h', 'r', 'e', 'e',
                                 '\t', 'f', 'o', 'u', 'r', '\x1f', '[', '3', '1', 'm', '\x07', '\xe2', '\x80', '\xae'};
    composer_insert(b, (str){paste, sizeof paste});
    COMPOSER_EXPECT_VALUE(b, "one\ntwo\nthree    four[31m");
    EXPECT(composer_undo(b));
    EXPECT(composer_empty(b)); // a paste is one change
    composer_drop(b);
}

TEST(insert_goes_in_at_the_cursor) {
    struct composer_box *b = box_of(40, 5, "ad");
    press(b, TCELL_KEY_LEFT, TCELL_MOD_NONE);
    composer_insert(b, STR("b\nc"));
    COMPOSER_EXPECT_VALUE(b, "ab\ncd");
    COMPOSER_EXPECT_PARAGRAPH(b, "cd", 1);
    composer_drop(b);
}

TEST(wraps_at_words_and_splits_only_long_words) {
    // Width 8 leaves 7 columns for text and one for the cursor.
    struct composer_box *b = box_of(8, 10, "the quick brown fox\nabcdefghijklmnop");
    struct buf rows;
    buf_init(&rows, alloc_heap());
    shown_rows(b, &rows);
    EXPECT_STR_EQ(text_of(&rows), STR("the |quick |brown |fox|abcdefg|hijklmn|op"));
    buf_drop(&rows);
    composer_drop(b);
}

TEST(spaces_stay_at_the_end_of_their_row) {
    struct composer_box *b = box_of(6, 10, "abcde     fg");
    struct buf rows;
    buf_init(&rows, alloc_heap());
    shown_rows(b, &rows);
    EXPECT_STR_EQ(text_of(&rows), STR("abcde     |fg"));
    buf_drop(&rows);
    composer_drop(b);
}

TEST(graphemes_are_never_split) {
    // A thumbs-up with a skin tone is two code points, one character, two columns.
    struct composer_box *b = box_of(4, 10, "a👍🏽b");
    struct buf rows;
    buf_init(&rows, alloc_heap());
    shown_rows(b, &rows);
    EXPECT_STR_EQ(text_of(&rows), STR("a👍🏽|b"));
    buf_drop(&rows);
    press(b, TCELL_KEY_LEFT, TCELL_MOD_NONE);
    press(b, TCELL_KEY_LEFT, TCELL_MOD_NONE);
    EXPECT_EQ(pos_of(b), 1); // Left twice from the end lands before the emoji
    press(b, TCELL_KEY_DELETE, TCELL_MOD_NONE);
    COMPOSER_EXPECT_VALUE(b, "ab"); // Delete took all of the emoji
    composer_drop(b);
}

TEST(up_and_down_keep_their_column) {
    struct composer_box *b = box_of(40, 10, "abcdefgh\nab\nabcdefgh");
    EXPECT_EQ(press(b, TCELL_KEY_UP, TCELL_MOD_NONE), COMPOSER_HANDLED);
    COMPOSER_EXPECT_PARAGRAPH(b, "ab", 2);
    press(b, TCELL_KEY_UP, TCELL_MOD_NONE);
    COMPOSER_EXPECT_PARAGRAPH(b, "abcdefgh", 8); // after Up again the column comes back
    EXPECT_EQ(press(b, TCELL_KEY_UP, TCELL_MOD_NONE), COMPOSER_UNHANDLED); // Up on the first row
    press(b, TCELL_KEY_END, TCELL_MOD_NONE);
    press(b, TCELL_KEY_DOWN, TCELL_MOD_NONE);
    press(b, TCELL_KEY_DOWN, TCELL_MOD_NONE);
    EXPECT_EQ(press(b, TCELL_KEY_DOWN, TCELL_MOD_NONE), COMPOSER_UNHANDLED); // Down on the last row
    composer_drop(b);
}

TEST(up_and_down_move_between_wrapped_rows) {
    struct composer_box *b = box_of(8, 10, "the quick brown");
    press(b, TCELL_KEY_UP, TCELL_MOD_NONE);
    ptrdiff_t row, col;
    composer_cursor(b, &row, &col);
    EXPECT_EQ(row, 1);
    EXPECT_EQ(col, 5);
    composer_drop(b);
}

TEST(paragraph_keys) {
    struct composer_box *b = box_of(40, 10, "one\ntwo\nthree");
    press(b, TCELL_KEY_UP, TCELL_MOD_CTRL);
    COMPOSER_EXPECT_PARAGRAPH(b, "three", 0); // Ctrl+Up
    press(b, TCELL_KEY_UP, TCELL_MOD_CTRL);
    COMPOSER_EXPECT_PARAGRAPH(b, "two", 0); // Ctrl+Up again
    press(b, TCELL_KEY_DOWN, TCELL_MOD_CTRL);
    press(b, TCELL_KEY_DOWN, TCELL_MOD_CTRL);
    COMPOSER_EXPECT_PARAGRAPH(b, "three", 5); // Ctrl+Down from the last line goes to its end
    composer_drop(b);
}

TEST(deleting_words_and_lines) {
    struct composer_box *b = box_of(40, 10, "one two  ");
    press(b, TCELL_KEY_CTRL_W, TCELL_MOD_CTRL);
    COMPOSER_EXPECT_VALUE(b, "one "); // Ctrl+W
    press(b, TCELL_KEY_BACKSPACE2, TCELL_MOD_ALT);
    COMPOSER_EXPECT_VALUE(b, ""); // Alt+Backspace
    composer_set_value(b, STR("ab\ncd"));
    press(b, TCELL_KEY_CTRL_U, TCELL_MOD_CTRL);
    press(b, TCELL_KEY_BACKSPACE2, TCELL_MOD_NONE);
    COMPOSER_EXPECT_VALUE(b, "ab"); // Backspace at a line's start joins it to the one before
    press(b, TCELL_KEY_HOME, TCELL_MOD_NONE);
    press(b, TCELL_KEY_CTRL_K, TCELL_MOD_CTRL);
    EXPECT(composer_empty(b)); // Ctrl+K
    composer_drop(b);
}

TEST(shift_backspace_deletes) {
    struct composer_box *b = box_of(40, 10, "Ab");
    press(b, TCELL_KEY_BACKSPACE2, TCELL_MOD_SHIFT);
    COMPOSER_EXPECT_VALUE(b, "A");
    composer_drop(b);
}

TEST(undo_goes_back_a_word_at_a_time) {
    struct composer_box *b = composer_new(alloc_heap(), 5);
    typed(b, "hello world");
    EXPECT(composer_undo(b));
    COMPOSER_EXPECT_VALUE(b, "hello"); // first undo
    press(b, TCELL_KEY_CTRL_Z, TCELL_MOD_CTRL);
    EXPECT(composer_empty(b)); // second undo
    press(b, TCELL_KEY_CTRL_Y, TCELL_MOD_CTRL);
    COMPOSER_EXPECT_VALUE(b, "hello"); // redo
    typed(b, "!");
    EXPECT(!composer_redo(b)); // an edit after undo leaves nothing to redo
    composer_drop(b);
}

TEST(set_value_is_not_an_edit) {
    struct composer_box *b = composer_new(alloc_heap(), 5);
    typed(b, "draft");
    composer_set_value(b, STR("other"));
    EXPECT(!composer_undo(b)); // undo went back past a draft brought back
    composer_drop(b);
}

TEST(grows_to_max_rows_then_scrolls) {
    struct composer_box *b = box_of(20, 2, "1\n2\n3\n4");
    EXPECT_EQ(composer_rows(b), 4);
    EXPECT_EQ(composer_height(b), 2);
    ptrdiff_t row, col;
    composer_cursor(b, &row, &col);
    EXPECT_EQ(row, 1); // the last shown
    press(b, TCELL_KEY_UP, TCELL_MOD_NONE);
    press(b, TCELL_KEY_UP, TCELL_MOD_NONE);
    composer_cursor(b, &row, &col);
    EXPECT_EQ(row, 0); // after scrolling up
    struct composer_fake_screen s;
    fake_screen_init(&s);
    composer_draw(b, &s.screen, 0, 0, &(struct composer_styles){}, false);
    EXPECT(fake_shows(&s, "2") && !fake_shows(&s, "4"));
    composer_drop(b);
    struct composer_box *empty = composer_new(alloc_heap(), 3);
    EXPECT_EQ(composer_height(empty), 1); // an empty box takes one row
    composer_drop(empty);
}

TEST(keys_the_box_leaves_to_the_app) {
    struct composer_box *b = box_of(20, 5, "text");
    static const struct {
        char32_t r;
        tcell_key k;
        tcell_mod m;
    } keys[] = {
        {0, TCELL_KEY_ESCAPE, TCELL_MOD_NONE}, // Esc
        {0, TCELL_KEY_TAB, TCELL_MOD_NONE},    // Tab
        {0, TCELL_KEY_PG_UP, TCELL_MOD_NONE},  // PgUp
        {0, TCELL_KEY_CTRL_C, TCELL_MOD_CTRL}, // Ctrl+C
        {0, TCELL_KEY_HOME, TCELL_MOD_CTRL},   // Ctrl+Home
        {0, TCELL_KEY_END, TCELL_MOD_CTRL},    // Ctrl+End
        {U'x', TCELL_KEY_RUNE, TCELL_MOD_ALT}, // Alt+x
    };
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
        EXPECT_EQ(composer_key(b, keys[i].k, keys[i].r, keys[i].m), COMPOSER_UNHANDLED);
    }
    COMPOSER_EXPECT_VALUE(b, "text");
    composer_drop(b);
}

TEST(draw_shows_the_placeholder_pads_rows_and_puts_the_cursor) {
    struct composer_styles st = {
        .placeholder = tcell_style_dim(TCELL_STYLE_DEFAULT, true),
        .placeholder_text = STR("Message"),
    };
    struct composer_box *b = box_of(10, 3, "");
    struct composer_fake_screen s;
    fake_screen_init(&s);
    composer_draw(b, &s.screen, 0, 0, &st, true);
    // The placeholder, with the cursor on its first letter.
    EXPECT_CSTR_EQ(fake_cell(&s, 0, 0), "M");
    EXPECT_CSTR_EQ(fake_cell(&s, 1, 0), "e");
    EXPECT(tcell_style_eq(fake_style(&s, 1, 0), st.placeholder));
    EXPECT_EQ(s.cursor_x, 0);
    EXPECT_EQ(s.cursor_y, 0);
    composer_set_value(b, STR("hi"));
    fake_screen_init(&s);
    composer_draw(b, &s.screen, 0, 0, &st, true);
    EXPECT_CSTR_EQ(fake_cell(&s, 0, 0), "h");
    EXPECT_CSTR_EQ(fake_cell(&s, 1, 0), "i");
    for (ptrdiff_t x = 2; x < 10; x++) {
        EXPECT_CSTR_EQ(fake_cell(&s, x, 0), " "); // the row padded to the width
    }
    EXPECT(fake_cell(&s, 10, 0) == nullptr);
    EXPECT_EQ(s.cursor_x, 2);
    EXPECT_EQ(s.cursor_y, 0);
    composer_drop(b);
}

TEST(draw_uses_the_styles) {
    struct composer_box *b = box_of(10, 3, "x");
    struct composer_styles st = {
        .text = tcell_style_background(tcell_style_foreground(TCELL_STYLE_DEFAULT, tcell_palette_color(240)),
                                       TCELL_COLOR_NAVY),
    };
    struct composer_fake_screen s;
    fake_screen_init(&s);
    composer_draw(b, &s.screen, 0, 0, &st, false);
    EXPECT_CSTR_EQ(fake_cell(&s, 0, 0), "x");
    EXPECT(tcell_style_eq(fake_style(&s, 0, 0), st.text));
    EXPECT(tcell_style_eq(fake_style(&s, 5, 0), st.text)); // the padding too
    EXPECT_EQ(s.cursor_x, -1);                             // not focused: no cursor
    composer_drop(b);
}

TEST(draw_places_text_and_the_cursor) {
    struct composer_box *b = box_of(5, 3, "ab👍🏽");
    struct composer_fake_screen s;
    fake_screen_init(&s);
    composer_draw(b, &s.screen, 2, 7, &(struct composer_styles){}, true);
    EXPECT_CSTR_EQ(fake_cell(&s, 2, 7), "a");
    EXPECT_CSTR_EQ(fake_cell(&s, 4, 7), "👍🏽");
    EXPECT_CSTR_EQ(fake_cell(&s, 6, 7), " ");
    EXPECT_EQ(s.cursor_x, 6);
    EXPECT_EQ(s.cursor_y, 7);
    composer_drop(b);
}

TEST(click_places_the_cursor) {
    struct composer_box *b = box_of(20, 5, "one\ntwo words");
    composer_click(b, 5, 1);
    COMPOSER_EXPECT_PARAGRAPH(b, "two words", 5);
    composer_click(b, 50, 0);
    COMPOSER_EXPECT_PARAGRAPH(b, "one", 3); // a click past the end
    composer_drop(b);
}

TEST(commands_run_by_name) {
    struct composer_box *b = box_of(20, 5, "a");
    for (size_t i = 0; i < composer_commands_count; i++) {
        const struct composer_command *c = &composer_commands[i];
        EXPECT(composer_do(b, c->name));
        EXPECT(c->description.len > 0 && c->keys.len > 0);
    }
    EXPECT(!composer_do(b, STR("nothing"))); // an unknown command
    composer_drop(b);
}

TEST(position_and_top) {
    struct composer_box *b = box_of(20, 2, "a👍🏽b\nc\nd");
    COMPOSER_EXPECT_POSITION(b, 2, 1);
    EXPECT_EQ(composer_top(b), 1);
    composer_set_position(b, 0, 3); // Inside the emoji: back to its start.
    COMPOSER_EXPECT_POSITION(b, 0, 1);
    EXPECT_EQ(composer_top(b), 0);
    composer_set_position(b, 9, 9);
    COMPOSER_EXPECT_POSITION(b, 2, 1);
    composer_drop(b);
}

TEST(setting_the_same_width_keeps_the_column_up_and_down_aim_for) {
    struct composer_box *b = box_of(40, 10, "abcdefgh\nab\nabcdefgh");
    press(b, TCELL_KEY_UP, TCELL_MOD_NONE);
    composer_set_width(b, 40);
    press(b, TCELL_KEY_UP, TCELL_MOD_NONE);
    EXPECT_EQ(pos_of(b), 8); // the column kept
    composer_drop(b);
}

// Not in the Go or the Rust, which could hold only valid UTF-8: bytes that aren't are kept as
// U+FFFD, a byte each, as uniseg reads them.
TEST(invalid_utf8_becomes_replacement_characters) {
    struct composer_box *b = composer_new(alloc_heap(), 5);
    composer_insert(b, (str){"a\xff\xc3", 3});
    COMPOSER_EXPECT_VALUE(b, "a\xef\xbf\xbd\xef\xbf\xbd");
    composer_drop(b);
}

// The text put in may be the box's own: the line composer_paragraph gives, which the replace frees.
TEST(replacing_with_the_box_s_own_text) {
    struct composer_box *b = box_of(40, 5, "one two three");
    size_t pos;
    str p = composer_paragraph(b, &pos);
    composer_replace(b, 0, 0, 3, str_slice(p, 4, 3));
    COMPOSER_EXPECT_VALUE(b, "two two three");
    composer_drop(b);
}
