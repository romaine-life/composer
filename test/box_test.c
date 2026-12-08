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
    composer_insert(b, STR("one\r\ntwo\rthree\tfour\x1b[31m\x07‮"));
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
    struct buf v;
    buf_init(&v, alloc_heap());
    composer_view(b, &(struct composer_styles){}, false, &v);
    str view = text_of(&v);
    EXPECT(str_find(view, STR("2")) < view.len && str_find(view, STR("4")) == view.len);
    buf_drop(&v);
    composer_drop(b);
    struct composer_box *empty = composer_new(alloc_heap(), 3);
    EXPECT_EQ(composer_height(empty), 1); // an empty box takes one row
    composer_drop(empty);
}

TEST(keys_the_box_leaves_to_the_app) {
    struct composer_box *b = box_of(20, 5, "text");
    static const struct {
        tcell_key k;
        char32_t r;
        tcell_mod m;
    } keys[] = {
        {TCELL_KEY_ESCAPE, 0, TCELL_MOD_NONE}, // Esc
        {TCELL_KEY_TAB, 0, TCELL_MOD_NONE},    // Tab
        {TCELL_KEY_PG_UP, 0, TCELL_MOD_NONE},  // PgUp
        {TCELL_KEY_CTRL_C, 0, TCELL_MOD_CTRL}, // Ctrl+C
        {TCELL_KEY_HOME, 0, TCELL_MOD_CTRL},   // Ctrl+Home
        {TCELL_KEY_END, 0, TCELL_MOD_CTRL},    // Ctrl+End
        {TCELL_KEY_RUNE, U'x', TCELL_MOD_ALT}, // Alt+x
    };
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
        EXPECT_EQ(composer_key(b, keys[i].k, keys[i].r, keys[i].m), COMPOSER_UNHANDLED);
    }
    COMPOSER_EXPECT_VALUE(b, "text");
    composer_drop(b);
}

// The view's text without its escapes.
static void stripped(str s, struct buf *out) {
    for (size_t i = 0; i < s.len; i++) {
        if (s.ptr[i] == '\x1b') {
            while (i < s.len && s.ptr[i] != 'm') {
                i++;
            }
            continue;
        }
        buf_put_byte(out, s.ptr[i]);
    }
}

TEST(view_pads_rows_and_draws_the_cursor) {
    struct composer_styles st = {
        .cursor = tcell_style_reverse(TCELL_STYLE_DEFAULT, true),
        .placeholder = tcell_style_dim(TCELL_STYLE_DEFAULT, true),
        .placeholder_text = STR("Message"),
    };
    struct composer_box *b = box_of(10, 3, "");
    struct buf v;
    buf_init(&v, alloc_heap());
    composer_view(b, &st, true, &v);
    // The placeholder with the cursor on its first letter.
    EXPECT(str_find(text_of(&v), STR("\x1b[0;7mM\x1b[0;2me")) < v.len);
    composer_set_value(b, STR("hi"));
    buf_clear(&v);
    composer_view(b, &st, true, &v);
    EXPECT(str_starts_with(text_of(&v), STR("\x1b[0mh\x1b[0mi\x1b[0m\x1b[0;7m \x1b[0m       \x1b[0m")));
    struct buf plain;
    buf_init(&plain, alloc_heap());
    stripped(text_of(&v), &plain);
    size_t spaces = 0;
    for (size_t i = 0; i < plain.len; i++) {
        spaces += plain.ptr[i] == ' ';
    }
    EXPECT_EQ(spaces, 8); // the row padded to the width
    buf_drop(&plain);
    buf_drop(&v);
    composer_drop(b);
}

TEST(view_uses_colors) {
    struct composer_box *b = box_of(10, 3, "x");
    struct composer_styles st = {
        .text = tcell_style_background(tcell_style_foreground(TCELL_STYLE_DEFAULT, tcell_palette_color(240)),
                                       TCELL_COLOR_NAVY),
    };
    struct buf v;
    buf_init(&v, alloc_heap());
    composer_view(b, &st, false, &v);
    EXPECT(str_find(text_of(&v), STR("\x1b[0;38;5;240;44mx")) < v.len);
    buf_drop(&v);
    composer_drop(b);
}

// A screen that keeps each cell's text and where the cursor was put.
struct composer_fake_screen {
    struct composer_screen screen;
    struct {
        ptrdiff_t x, y;
        char text[32];
    } cells[64];
    size_t len;
    ptrdiff_t cursor_x, cursor_y;
};

static void fake_put(char *text, size_t *n, char32_t r) {
    if (r < 0x80) {
        text[(*n)++] = (char)r;
    } else if (r < 0x800) {
        text[(*n)++] = (char)(0xc0 | r >> 6);
        text[(*n)++] = (char)(0x80 | (r & 0x3f));
    } else if (r < 0x10000) {
        text[(*n)++] = (char)(0xe0 | r >> 12);
        text[(*n)++] = (char)(0x80 | (r >> 6 & 0x3f));
        text[(*n)++] = (char)(0x80 | (r & 0x3f));
    } else {
        text[(*n)++] = (char)(0xf0 | r >> 18);
        text[(*n)++] = (char)(0x80 | (r >> 12 & 0x3f));
        text[(*n)++] = (char)(0x80 | (r >> 6 & 0x3f));
        text[(*n)++] = (char)(0x80 | (r & 0x3f));
    }
}

static void fake_set_content(struct composer_screen *self, ptrdiff_t x, ptrdiff_t y, char32_t primary,
                             const char32_t *combining, size_t combining_count, struct tcell_style style) {
    (void)style;
    struct composer_fake_screen *s = (struct composer_fake_screen *)self;
    size_t at = s->len;
    for (size_t i = 0; i < s->len; i++) {
        if (s->cells[i].x == x && s->cells[i].y == y) {
            at = i;
        }
    }
    if (at == s->len) {
        if (s->len == sizeof s->cells / sizeof s->cells[0]) {
            fault("the fake screen is full");
        }
        s->len++;
    }
    s->cells[at].x = x;
    s->cells[at].y = y;
    size_t n = 0;
    fake_put(s->cells[at].text, &n, primary);
    for (size_t i = 0; i < combining_count && n + 4 < sizeof s->cells[at].text; i++) {
        fake_put(s->cells[at].text, &n, combining[i]);
    }
    s->cells[at].text[n] = 0;
}

static void fake_show_cursor(struct composer_screen *self, ptrdiff_t x, ptrdiff_t y) {
    struct composer_fake_screen *s = (struct composer_fake_screen *)self;
    s->cursor_x = x;
    s->cursor_y = y;
}

// The text drawn at x, y, or nullptr for none.
static const char *fake_cell(const struct composer_fake_screen *s, ptrdiff_t x, ptrdiff_t y) {
    for (size_t i = 0; i < s->len; i++) {
        if (s->cells[i].x == x && s->cells[i].y == y) {
            return s->cells[i].text;
        }
    }
    return nullptr;
}

TEST(draw_places_text_and_the_cursor) {
    struct composer_box *b = box_of(5, 3, "ab👍🏽");
    struct composer_fake_screen s = {.screen = {fake_set_content, fake_show_cursor}};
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
