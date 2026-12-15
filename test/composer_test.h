// The helpers composer's tests share, carried over from the Rust's tests/mod.rs. The tests read the
// box's insides through src/internal.h, as the Rust's tests read the crate's private fields.
#ifndef COMPOSER_TEST_H
#define COMPOSER_TEST_H

#include <test_harness.h>

#include <string.h>

#include "base.h"
#include "composer.h"
#include "tcell.h"

#include "../src/internal.h"

// atoms_test.go's pattern.
#define COMPOSER_MARKED "⟦[^⟦⟧\\s]+⟧"

// A buf's text, "" when it holds nothing.
static inline str text_of(const struct buf *v) {
    return v->len == 0 ? (str){"", 0} : buf_str(v);
}

// The box's whole message is want.
#define COMPOSER_EXPECT_VALUE(b, want)                                                                                 \
    do {                                                                                                               \
        struct buf composer_value_;                                                                                    \
        buf_init(&composer_value_, alloc_heap());                                                                      \
        composer_value((b), &composer_value_);                                                                         \
        EXPECT_STR_EQ(text_of(&composer_value_), str_from(want));                                                      \
        buf_drop(&composer_value_);                                                                                    \
    } while (0)

// The selection is want, and the box says it is selecting exactly when want isn't empty.
#define COMPOSER_EXPECT_SELECTION(b, want)                                                                             \
    do {                                                                                                               \
        struct buf composer_selection_;                                                                                \
        buf_init(&composer_selection_, alloc_heap());                                                                  \
        composer_selection((b), &composer_selection_);                                                                 \
        EXPECT_STR_EQ(text_of(&composer_selection_), str_from(want));                                                  \
        EXPECT_EQ(composer_selecting(b), strlen(want) != 0);                                                           \
        buf_drop(&composer_selection_);                                                                                \
    } while (0)

// The cursor is at byte pos of line line.
#define COMPOSER_EXPECT_POSITION(b, want_line, want_pos)                                                               \
    do {                                                                                                               \
        size_t composer_line_, composer_pos_;                                                                          \
        composer_position((b), &composer_line_, &composer_pos_);                                                       \
        EXPECT_EQ(composer_line_, (size_t)(want_line));                                                                \
        EXPECT_EQ(composer_pos_, (size_t)(want_pos));                                                                  \
    } while (0)

// The cursor's line of the message is want, the cursor at byte pos of it.
#define COMPOSER_EXPECT_PARAGRAPH(b, want, want_pos)                                                                   \
    do {                                                                                                               \
        size_t composer_pos_;                                                                                          \
        str composer_para_ = composer_paragraph((b), &composer_pos_);                                                  \
        EXPECT_STR_EQ(composer_para_, str_from(want));                                                                 \
        EXPECT_EQ(composer_pos_, (size_t)(want_pos));                                                                  \
    } while (0)

// The cursor's offset in its line.
static inline size_t pos_of(const struct composer_box *b) {
    size_t line, pos;
    composer_position(b, &line, &pos);
    return pos;
}

// A string's length in bytes, as an offset the box takes.
static inline ptrdiff_t len_of(const char *s) {
    return (ptrdiff_t)strlen(s);
}

static inline void typed(struct composer_box *b, const char *s) {
    str t = str_from(s);
    for (size_t i = 0; i < t.len;) {
        char32_t r;
        i += composer_decode(t, i, &r);
        EXPECT_EQ(composer_key(b, TCELL_KEY_RUNE, r, TCELL_MOD_NONE), COMPOSER_HANDLED);
    }
}

static inline enum composer_outcome press(struct composer_box *b, tcell_key k, tcell_mod m) {
    return composer_key(b, k, 0, m);
}

static inline struct composer_box *box_of(ptrdiff_t width, ptrdiff_t rows, const char *text) {
    struct composer_box *b = composer_new(alloc_heap(), rows);
    composer_set_width(b, width);
    composer_set_value(b, str_from(text));
    return b;
}

static inline void set_marked(struct composer_box *b) {
    struct error err;
    if (composer_set_atoms(b, STR(COMPOSER_MARKED), &err) != status_ok) {
        fault("the atom pattern: %s", err.text);
    }
}

static inline struct composer_box *atom_box(ptrdiff_t width, const char *text) {
    struct composer_box *b = box_of(width, 5, text);
    set_marked(b);
    return b;
}

// The message's rows as laid out, each its text, joined by "|", put in out.
static inline void shown_rows(struct composer_box *b, struct buf *out) {
    struct composer_layout *l = composer_laid(b);
    for (size_t i = 0; i < l->rows_len; i++) {
        struct composer_row r = l->rows[i];
        if (i > 0) {
            buf_put_byte(out, '|');
        }
        buf_put(out, composer_sub(composer_para(b, r.para), r.start, r.end));
    }
}

// A shown row's text: its cells' graphemes, in order, put in out.
static inline void row_text(const struct composer_cells *row, struct buf *out) {
    for (size_t k = 0; k < row->len; k++) {
        buf_put(out, row->items[k].text);
    }
}

// A screen that keeps each cell drawn, its text and style, and where the cursor was put (-1, -1
// when it wasn't).
struct composer_fake_cell {
    ptrdiff_t x, y;
    char text[32];
    struct tcell_style style;
};

struct composer_fake_screen {
    struct composer_screen screen;
    struct composer_fake_cell cells[256];
    size_t len;
    ptrdiff_t cursor_x, cursor_y;
};

static inline void fake_set_content(struct composer_screen *self, ptrdiff_t x, ptrdiff_t y, char32_t primary,
                                    const char32_t *combining, size_t combining_count, struct tcell_style style) {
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
    s->cells[at].style = style;
    size_t n = 0;
    char bytes[4];
    for (size_t i = 0; i <= combining_count; i++) {
        size_t len = composer_encode(i == 0 ? primary : combining[i - 1], bytes);
        if (n + len >= sizeof s->cells[at].text) {
            break;
        }
        memcpy(&s->cells[at].text[n], bytes, len);
        n += len;
    }
    s->cells[at].text[n] = 0;
}

static inline void fake_show_cursor(struct composer_screen *self, ptrdiff_t x, ptrdiff_t y) {
    struct composer_fake_screen *s = (struct composer_fake_screen *)self;
    s->cursor_x = x;
    s->cursor_y = y;
}

// An empty screen, with no cursor shown.
static inline void fake_screen_init(struct composer_fake_screen *s) {
    s->screen = (struct composer_screen){fake_set_content, fake_show_cursor};
    s->len = 0;
    s->cursor_x = -1;
    s->cursor_y = -1;
}

static inline const struct composer_fake_cell *fake_at(const struct composer_fake_screen *s, ptrdiff_t x,
                                                      ptrdiff_t y) {
    for (size_t i = 0; i < s->len; i++) {
        if (s->cells[i].x == x && s->cells[i].y == y) {
            return &s->cells[i];
        }
    }
    return nullptr;
}

// The text drawn at x, y, or nullptr for none.
static inline const char *fake_cell(const struct composer_fake_screen *s, ptrdiff_t x, ptrdiff_t y) {
    const struct composer_fake_cell *c = fake_at(s, x, y);
    return c == nullptr ? nullptr : c->text;
}

// The style drawn at x, y; tcell's default where nothing was drawn (fake_cell says which).
static inline struct tcell_style fake_style(const struct composer_fake_screen *s, ptrdiff_t x, ptrdiff_t y) {
    const struct composer_fake_cell *c = fake_at(s, x, y);
    return c == nullptr ? TCELL_STYLE_DEFAULT : c->style;
}

// Whether some cell shows text.
static inline bool fake_shows(const struct composer_fake_screen *s, const char *text) {
    for (size_t i = 0; i < s->len; i++) {
        if (strcmp(s->cells[i].text, text) == 0) {
            return true;
        }
    }
    return false;
}

// Whether two screens were drawn the same: the same cells, in the same order and styles, and the
// cursor in the same place.
static inline bool fake_same(const struct composer_fake_screen *a, const struct composer_fake_screen *b) {
    if (a->len != b->len || a->cursor_x != b->cursor_x || a->cursor_y != b->cursor_y) {
        return false;
    }
    for (size_t i = 0; i < a->len; i++) {
        const struct composer_fake_cell *p = &a->cells[i], *q = &b->cells[i];
        if (p->x != q->x || p->y != q->y || strcmp(p->text, q->text) != 0 || !tcell_style_eq(p->style, q->style)) {
            return false;
        }
    }
    return true;
}

#endif
