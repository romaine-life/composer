// layout_test.go, carried over from the Rust's tests/layout_test.rs.
#include "composer_test.h"

static void step_type(struct composer_box *b) { typed(b, "some words that wrap ⟦tmux.window⟧ here"); }
static void step_new_line(struct composer_box *b) { (void)composer_do(b, COMPOSER_NEW_LINE); }
static void step_type_again(struct composer_box *b) { typed(b, "second line"); }
static void step_backspace(struct composer_box *b) { press(b, TCELL_KEY_BACKSPACE2, TCELL_MOD_NONE); }
static void step_delete_word_back(struct composer_box *b) { press(b, TCELL_KEY_CTRL_W, TCELL_MOD_NONE); }
static void step_backspace_joins(struct composer_box *b) {
    composer_set_position(b, 1, 0);
    press(b, TCELL_KEY_BACKSPACE2, TCELL_MOD_NONE);
}
static void step_delete(struct composer_box *b) {
    composer_set_position(b, 0, 0);
    press(b, TCELL_KEY_DELETE, TCELL_MOD_NONE);
}
static void step_delete_word_forward(struct composer_box *b) { press(b, TCELL_KEY_DELETE, TCELL_MOD_CTRL); }
static void step_delete_to_end(struct composer_box *b) {
    composer_set_position(b, 0, 6);
    press(b, TCELL_KEY_CTRL_K, TCELL_MOD_NONE);
}
static void step_delete_to_start(struct composer_box *b) { press(b, TCELL_KEY_CTRL_U, TCELL_MOD_NONE); }
static void step_paste(struct composer_box *b) { composer_insert(b, STR("pasted ⟦a.b⟧ text\nover two lines that wrap")); }
static void step_replace(struct composer_box *b) { composer_replace(b, 0, 0, 3, STR("⟦tmux.pane⟧")); }
static void step_undo(struct composer_box *b) { (void)composer_undo(b); }
static void step_redo(struct composer_box *b) { (void)composer_redo(b); }
static void step_set_width(struct composer_box *b) {
    composer_set_position(b, 0, 0);
    composer_set_width(b, 7);
}
static void step_atoms_off(struct composer_box *b) { composer_clear_atoms(b); }
static void step_atoms_on(struct composer_box *b) { set_marked(b); }
static void step_set_value(struct composer_box *b) {
    composer_set_value(b, STR("a new ⟦draft.one⟧ brought back\nwith lines"));
}
static void step_width_again(struct composer_box *b) { composer_set_width(b, 30); }
static void step_reset(struct composer_box *b) { composer_reset(b); }
static void step_type_after_reset(struct composer_box *b) { typed(b, "x"); }

// A check that names the step it failed in.
#define LAYOUT_EXPECT(cond)                                                                                            \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            EXPECT(cond);                                                                                              \
            printf("    in the step %s\n", steps[s].name);                                                             \
        }                                                                                                              \
    } while (0)

static bool rows_equal(const struct composer_layout *a, const struct composer_layout *b) {
    if (a->rows_len != b->rows_len || a->atoms_len != b->atoms_len) {
        return false;
    }
    for (size_t i = 0; i < a->rows_len; i++) {
        if (a->rows[i].para != b->rows[i].para || a->rows[i].start != b->rows[i].start ||
            a->rows[i].end != b->rows[i].end) {
            return false;
        }
    }
    for (size_t i = 0; i < a->atoms_len; i++) {
        if (a->atoms[i].len != b->atoms[i].len) {
            return false;
        }
        for (size_t k = 0; k < a->atoms[i].len; k++) {
            if (a->atoms[i].items[k].start != b->atoms[i].items[k].start ||
                a->atoms[i].items[k].end != b->atoms[i].items[k].end) {
                return false;
            }
        }
    }
    return true;
}

// Lays the box out before each change, so the kept layout is the old one, and checks it after
// against a box built new in the same state, which has nothing kept: a change that left the layout
// stale shows here.
TEST(the_layout_follows_every_change) {
    struct composer_box *b = composer_new(alloc_heap(), 4);
    composer_set_width(b, 12);
    set_marked(b);
    // Each step: its name, what it does, and whether it changes the text.
    static const struct {
        const char *name;
        void (*step)(struct composer_box *);
        bool edit;
    } steps[] = {
        {"type", step_type, true},
        {"new line", step_new_line, true},
        {"type again", step_type_again, true},
        {"backspace", step_backspace, true},
        {"delete word back", step_delete_word_back, true},
        {"backspace joins lines", step_backspace_joins, true},
        {"delete", step_delete, true},
        {"delete word forward", step_delete_word_forward, true},
        {"delete to end", step_delete_to_end, true},
        {"delete to start", step_delete_to_start, true},
        {"paste", step_paste, true},
        {"replace", step_replace, true},
        {"undo", step_undo, true},
        {"undo again", step_undo, true},
        {"redo", step_redo, true},
        {"set width", step_set_width, false},
        {"atoms off", step_atoms_off, false},
        {"atoms on", step_atoms_on, false},
        {"set value", step_set_value, true},
        {"width again", step_width_again, false},
        {"reset", step_reset, true},
        {"type after reset", step_type_after_reset, true},
    };
    struct composer_styles st = {.atom = tcell_style_bold(TCELL_STYLE_DEFAULT, true)};
    struct buf text, value;
    struct buf *bufs[] = {&text, &value};
    struct composer_fake_screen before, drawn, want_drawn;
    for (size_t i = 0; i < sizeof bufs / sizeof bufs[0]; i++) {
        buf_init(bufs[i], alloc_heap());
    }
    for (size_t s = 0; s < sizeof steps / sizeof steps[0]; s++) {
        for (size_t i = 0; i < sizeof bufs / sizeof bufs[0]; i++) {
            buf_clear(bufs[i]);
        }
        printf("  step: %s\n", steps[s].name);
        fake_screen_init(&before);
        composer_draw(b, &before.screen, 0, 0, &st, true); // Lays it out, so a stale layout would be kept.
        composer_value(b, &text);
        steps[s].step(b);
        composer_value(b, &value);
        // A step that changed nothing proves nothing.
        LAYOUT_EXPECT(!steps[s].edit || !str_eq(text_of(&value), text_of(&text)));

        struct composer_box *fresh = composer_new(alloc_heap(), (ptrdiff_t)b->max_rows);
        composer_set_width(fresh, (ptrdiff_t)b->width);
        str pattern;
        if (composer_atoms(b, &pattern)) {
            struct error err;
            if (composer_set_atoms(fresh, pattern, &err) != status_ok) {
                fault("the atom pattern: %s", err.text);
            }
        }
        composer_set_value(fresh, text_of(&value));
        size_t line, pos;
        composer_position(b, &line, &pos);
        composer_set_position(fresh, (ptrdiff_t)line, (ptrdiff_t)pos);
        fresh->top = b->top;
        composer_layout_forget(fresh); // Laid out from nothing kept.
        LAYOUT_EXPECT(rows_equal(composer_laid(b), composer_laid(fresh))); // laid out
        LAYOUT_EXPECT(composer_rows(b) == composer_rows(fresh));
        LAYOUT_EXPECT(composer_height(b) == composer_height(fresh));
        ptrdiff_t row, col, want_row, want_col;
        composer_cursor(b, &row, &col);
        composer_cursor(fresh, &want_row, &want_col);
        LAYOUT_EXPECT(row == want_row);
        LAYOUT_EXPECT(col == want_col);
        fake_screen_init(&drawn);
        fake_screen_init(&want_drawn);
        composer_draw(b, &drawn.screen, 0, 0, &st, true);
        composer_draw(fresh, &want_drawn.screen, 0, 0, &st, true);
        LAYOUT_EXPECT(fake_same(&drawn, &want_drawn));
        // A drawing that didn't change proves nothing.
        LAYOUT_EXPECT(!fake_same(&drawn, &before));
        composer_drop(fresh);
    }
    for (size_t i = 0; i < sizeof bufs / sizeof bufs[0]; i++) {
        buf_drop(bufs[i]);
    }
    composer_drop(b);
}
