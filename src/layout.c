// Wrapping the message into rows, and where the cursor is in them (Go: layout.go).
#include "base/utf8.h"
#include "internal.h"

#include "uniseg.h"

size_t composer_text_width(const struct composer_box *b) {
    return b->width > 2 ? b->width - 1 : 1;
}

static void layout_row_push(struct allocator *a, struct composer_layout *l, struct composer_row r) {
    if (l->rows_len == l->rows_cap) {
        size_t cap = l->rows_cap == 0 ? 8 : l->rows_cap * 2;
        l->rows = l->rows_cap == 0 ? ALLOC(a, struct composer_row, cap) : ALLOC_RESIZE(a, l->rows, l->rows_cap, cap);
        l->rows_cap = cap;
    }
    l->rows[l->rows_len++] = r;
}

static void layout_drop(struct allocator *a, struct composer_layout *l) {
    for (size_t i = 0; i < l->atoms_len; i++) {
        composer_spans_drop(a, &l->atoms[i]);
    }
    ALLOC_DROP(a, l->atoms, l->atoms_len);
    for (size_t i = 0; i < l->rows_len; i++) {
        composer_cells_drop(a, &l->cells[i]);
    }
    ALLOC_DROP(a, l->cells, l->rows_len);
    ALLOC_DROP(a, l->placed, l->rows_len);
    ALLOC_DROP(a, l->rows, l->rows_cap);
    ALLOC_DROP(a, l, 1);
}

void composer_layout_forget(struct composer_box *b) {
    if (b->layout != nullptr) {
        layout_drop(b->a, b->layout);
        b->layout = nullptr;
    }
}

// Breaks a paragraph into rows no wider than w columns, at the places Unicode allows a line break
// (after a word's trailing spaces), and inside a word only when the word alone is wider than a row.
// Spaces never start a row: they stay at the end of the one they follow, past its edge if they
// must, as a word processor keeps them. A grapheme (an emoji with its skin tone, a letter with its
// accents) is never split, nor an atom unless it alone is wider than a row. The rows go on the end
// of l's, as paragraph para's.
static void layout_wrap(struct allocator *a, struct composer_layout *l, size_t para, str p, size_t w,
                        const struct composer_spans *atoms) {
    size_t start = 0, col = 0;
    // The last break opportunity in this row, and its column.
    bool brk_set = false;
    size_t brk = 0, brk_col = 0;
    int64_t state = -1;
    str rest = p;
    size_t off = 0;
    size_t at = 0; // The first atom not yet behind off: off only grows.
    while (rest.len > 0) {
        struct uniseg_step st = uniseg_step(rest, state);
        size_t gw = composer_step_width(st.cluster, st.boundaries);
        char32_t r = composer_first_char(st.cluster);
        while (col + gw > w && !utf8_is_space(r) && off > start) {
            if (brk_set && brk > start) {
                layout_row_push(a, l, (struct composer_row){para, start, brk});
                start = brk;
                col -= brk_col;
            } else {
                layout_row_push(a, l, (struct composer_row){para, start, off});
                start = off;
                col = 0;
            }
            brk_set = false;
        }
        col += gw;
        off += st.cluster.len;
        while (at < atoms->len && atoms->items[at].end <= off) {
            at++;
        }
        bool inside = at < atoms->len && atoms->items[at].start < off;
        if (!inside && composer_can_break(st.boundaries)) {
            brk_set = true;
            brk = off;
            brk_col = col;
        }
        rest = st.rest;
        state = st.state;
    }
    layout_row_push(a, l, (struct composer_row){para, start, p.len});
}

struct composer_layout *composer_laid(struct composer_box *b) {
    struct composer_layout *kept = b->layout;
    if (kept != nullptr && kept->text == b->text && kept->width == b->width && kept->atom == b->atom_gen) {
        return kept;
    }
    composer_layout_forget(b);
    struct composer_layout *l = ALLOC(b->a, struct composer_layout, 1);
    *l = (struct composer_layout){
        .text = b->text,
        .width = b->width,
        .atom = b->atom_gen,
        .atoms = ALLOC_ZEROED(b->a, struct composer_spans, b->paras_len),
        .atoms_len = b->paras_len,
    };
    for (size_t i = 0; i < b->paras_len; i++) {
        str p = composer_para(b, i);
        composer_atoms_in(b, p, &l->atoms[i]);
        layout_wrap(b->a, l, i, p, composer_text_width(b), &l->atoms[i]);
    }
    l->cells = ALLOC_ZEROED(b->a, struct composer_cells, l->rows_len);
    l->placed = ALLOC_ZEROED(b->a, bool, l->rows_len);
    b->layout = l;
    return l;
}

bool composer_last_row(const struct composer_layout *l, size_t i) {
    return i + 1 == l->rows_len || l->rows[i + 1].para != l->rows[i].para;
}

size_t composer_cursor_row(const struct composer_box *b, const struct composer_layout *l) {
    for (size_t i = 0; i < l->rows_len; i++) {
        struct composer_row r = l->rows[i];
        if (r.para != b->line) {
            continue;
        }
        if (b->pos >= r.start && (b->pos < r.end || composer_last_row(l, i))) {
            return i;
        }
    }
    return 0;
}

size_t composer_column(const struct composer_box *b, struct composer_row r) {
    size_t w = 0;
    int64_t state = -1;
    str rest = composer_sub(composer_para(b, r.para), r.start, b->pos);
    while (rest.len > 0) {
        struct uniseg_step st = uniseg_step(rest, state);
        w += composer_step_width(st.cluster, st.boundaries);
        rest = st.rest;
        state = st.state;
    }
    size_t tw = composer_text_width(b);
    return w < tw ? w : tw;
}

size_t composer_at(const struct composer_box *b, const struct composer_layout *l, size_t i, ptrdiff_t col) {
    struct composer_row r = l->rows[i];
    str p = composer_para(b, r.para);
    bool last = composer_last_row(l, i);
    size_t best = r.start;
    ptrdiff_t c = 0;
    int64_t state = -1;
    str rest = composer_sub(p, r.start, r.end);
    size_t off = r.start;
    while (rest.len > 0) {
        struct uniseg_step st = uniseg_step(rest, state);
        c += (ptrdiff_t)composer_step_width(st.cluster, st.boundaries);
        off += st.cluster.len;
        if (c > col || (off == r.end && !last)) {
            break;
        }
        best = off;
        rest = st.rest;
        state = st.state;
    }
    return composer_snap(b, p, best);
}

size_t composer_rows(struct composer_box *b) {
    return composer_laid(b)->rows_len;
}

size_t composer_height(struct composer_box *b) {
    size_t n = composer_rows(b);
    return n < b->max_rows ? n : b->max_rows;
}

size_t composer_top(const struct composer_box *b) {
    return b->top;
}

void composer_cursor(struct composer_box *b, ptrdiff_t *row, ptrdiff_t *col) {
    struct composer_layout *l = composer_laid(b);
    size_t i = composer_cursor_row(b, l);
    *row = (ptrdiff_t)i - (ptrdiff_t)b->top;
    *col = (ptrdiff_t)composer_column(b, l->rows[i]);
}

void composer_reveal(struct composer_box *b) {
    struct composer_layout *l = composer_laid(b);
    ptrdiff_t n = (ptrdiff_t)l->rows_len;
    ptrdiff_t h = n < (ptrdiff_t)b->max_rows ? n : (ptrdiff_t)b->max_rows;
    ptrdiff_t i = (ptrdiff_t)composer_cursor_row(b, l);
    ptrdiff_t top = (ptrdiff_t)b->top < i ? (ptrdiff_t)b->top : i;
    top = top > i - h + 1 ? top : i - h + 1;
    top = top < n - h ? top : n - h;
    b->top = top > 0 ? (size_t)top : 0;
}
