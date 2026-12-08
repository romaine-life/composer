// Drawing the box on a screen or as text, and the mouse's place in it (Go: draw.go).
#include "internal.h"

#include "uniseg.h"

void composer_cells_push(struct allocator *a, struct composer_cells *cs, struct composer_cell c) {
    if (cs->len == cs->cap) {
        size_t cap = cs->cap == 0 ? 16 : cs->cap * 2;
        cs->items = cs->cap == 0 ? ALLOC(a, struct composer_cell, cap) : ALLOC_RESIZE(a, cs->items, cs->cap, cap);
        cs->cap = cap;
    }
    cs->items[cs->len++] = c;
}

void composer_cells_drop(struct allocator *a, struct composer_cells *cs) {
    ALLOC_DROP(a, cs->items, cs->cap);
    *cs = (struct composer_cells){};
}

// s's graphemes placed from column 0, up to w columns, put on the end of out.
static void draw_cells(struct allocator *a, str s, size_t w, struct tcell_style style, struct composer_cells *out) {
    size_t col = 0, off = 0;
    int64_t state = -1;
    while (s.len > 0) {
        struct uniseg_step st = uniseg_step(s, state);
        size_t gw = (size_t)(st.boundaries >> UNISEG_SHIFT_WIDTH);
        s = st.rest;
        state = st.state;
        size_t at = off;
        off += st.cluster.len;
        if (gw == 0) {
            continue;
        }
        if (col + gw > w) {
            break;
        }
        composer_cells_push(a, out,
                            (struct composer_cell){.text = st.cluster, .col = col, .width = gw, .style = style, .off = at});
        col += gw;
    }
}

// Row i of layout l as cells, unstyled, placed once and kept with the layout.
static const struct composer_cells *draw_placed(struct composer_box *b, struct composer_layout *l, size_t i) {
    if (!l->placed[i]) {
        struct composer_row r = l->rows[i];
        str text = composer_sub(composer_para(b, r.para), r.start, r.end);
        draw_cells(b->a, text, b->width, TCELL_STYLE_DEFAULT, &l->cells[i]);
        for (size_t k = 0; k < l->cells[i].len; k++) {
            struct composer_cell *c = &l->cells[i].items[k];
            c->atom = composer_in_atom(&l->atoms[r.para], r.start + c->off);
        }
        l->placed[i] = true;
    }
    return &l->cells[i];
}

void composer_shown(struct composer_box *b, const struct composer_styles *st, struct composer_shown *out) {
    size_t h = composer_height(b);
    out->rows = ALLOC_ZEROED(b->a, struct composer_cells, h);
    out->len = h;
    if (composer_empty(b)) {
        draw_cells(b->a, st->placeholder_text.len == 0 ? (str){"", 0} : st->placeholder_text, b->width,
                   st->placeholder, &out->rows[0]);
        return;
    }
    struct tcell_style atom = tcell_style_eq(st->atom, TCELL_STYLE_DEFAULT) ? st->text : st->atom;
    struct tcell_style sel =
        tcell_style_eq(st->selection, TCELL_STYLE_DEFAULT) ? tcell_style_reverse(st->text, true) : st->selection;
    struct composer_layout *l = composer_laid(b);
    for (size_t i = 0; i < h; i++) {
        size_t at = b->top + i;
        struct composer_row r = l->rows[at];
        const struct composer_cells *placed = draw_placed(b, l, at);
        struct composer_cells *row = &out->rows[i];
        size_t end = 0;
        for (size_t k = 0; k < placed->len; k++) {
            struct composer_cell c = placed->items[k];
            if (composer_selected_at(b, r.para, r.start + c.off)) {
                c.style = sel;
            } else if (c.atom) {
                c.style = atom;
            } else {
                c.style = st->text;
            }
            end = c.col + c.width;
            composer_cells_push(b->a, row, c);
        }
        // A selection that runs on past a line of the message shows its line break as a cell, so a
        // selected empty line shows too.
        if (composer_last_row(l, at) && end < b->width && composer_selected_at(b, r.para, r.end)) {
            composer_cells_push(b->a, row,
                                (struct composer_cell){
                                    .text = STR(" "), .col = end, .width = 1, .style = sel, .off = r.end - r.start});
        }
    }
}

void composer_shown_drop(struct allocator *a, struct composer_shown *s) {
    for (size_t i = 0; i < s->len; i++) {
        composer_cells_drop(a, &s->rows[i]);
    }
    ALLOC_DROP(a, s->rows, s->len);
    *s = (struct composer_shown){};
}

void composer_draw(struct composer_box *b, struct composer_screen *s, ptrdiff_t x, ptrdiff_t y,
                   const struct composer_styles *st, bool focused) {
    struct composer_shown shown;
    composer_shown(b, st, &shown);
    for (size_t i = 0; i < shown.len; i++) {
        ptrdiff_t row = y + (ptrdiff_t)i;
        for (size_t c = 0; c < b->width; c++) {
            s->set_content(s, x + (ptrdiff_t)c, row, U' ', nullptr, 0, st->text);
        }
        for (size_t k = 0; k < shown.rows[i].len; k++) {
            struct composer_cell c = shown.rows[i].items[k];
            // The grapheme's characters: the first, then those combined with it.
            char32_t *chars = ALLOC(b->a, char32_t, c.text.len);
            size_t n = 0;
            for (size_t at = 0; at < c.text.len;) {
                at += composer_decode(c.text, at, &chars[n++]);
            }
            s->set_content(s, x + (ptrdiff_t)c.col, row, chars[0], n > 1 ? &chars[1] : nullptr, n - 1, c.style);
            ALLOC_DROP(b->a, chars, c.text.len);
        }
    }
    composer_shown_drop(b->a, &shown);
    if (focused) {
        ptrdiff_t row, col;
        composer_cursor(b, &row, &col);
        s->show_cursor(s, x + col, y + row);
    }
}

// The SGR codes for a colour, base 30 for the foreground and 40 for the background, each after a
// ';'; none for the terminal's default.
static void draw_color(tcell_color c, int64_t base, struct buf *out) {
    if (c == TCELL_COLOR_DEFAULT || !tcell_color_valid(c)) {
        return;
    }
    if (tcell_color_is_rgb(c)) {
        int32_t r, g, b;
        tcell_color_rgb(c, &r, &g, &b);
        buf_format(out, ";%lld;2;%d;%d;%d", (long long)(base + 8), (int)r, (int)g, (int)b);
        return;
    }
    int64_t n = (int64_t)(c - TCELL_COLOR_VALID);
    if (n < 8) {
        buf_format(out, ";%lld", (long long)(base + n));
    } else if (n < 16) {
        buf_format(out, ";%lld", (long long)(base + 60 + n - 8));
    } else {
        buf_format(out, ";%lld;5;%lld", (long long)(base + 8), (long long)n);
    }
}

// The ANSI escape that starts drawing in style.
static void draw_sgr(struct tcell_style style, struct buf *out) {
    tcell_color fg, bg;
    tcell_attr attrs;
    tcell_style_decompose(style, &fg, &bg, &attrs);
    static const struct {
        tcell_attr mask;
        char code;
    } codes[] = {
        {TCELL_ATTR_BOLD, '1'},    {TCELL_ATTR_DIM, '2'},     {TCELL_ATTR_ITALIC, '3'},
        {TCELL_ATTR_UNDERLINE, '4'}, {TCELL_ATTR_BLINK, '5'}, {TCELL_ATTR_REVERSE, '7'},
        {TCELL_ATTR_STRIKE_THROUGH, '9'},
    };
    buf_put(out, STR("\x1b[0"));
    for (size_t i = 0; i < sizeof codes / sizeof codes[0]; i++) {
        if ((attrs & codes[i].mask) != 0) {
            buf_put_byte(out, ';');
            buf_put_byte(out, codes[i].code);
        }
    }
    draw_color(fg, 30, out);
    draw_color(bg, 40, out);
    buf_put_byte(out, 'm');
}

static void draw_spaces(struct buf *out, ptrdiff_t n) {
    for (ptrdiff_t i = 0; i < n; i++) {
        buf_put_byte(out, ' ');
    }
}

void composer_view(struct composer_box *b, const struct composer_styles *st, bool focused, struct buf *out) {
    ptrdiff_t crow = -1, ccol = -1;
    // While text is selected its edge is the cursor, so no cell of its own is drawn for it beside
    // the selection.
    if (focused && !composer_selected(b)) {
        composer_cursor(b, &crow, &ccol);
    }
    struct composer_shown shown;
    composer_shown(b, st, &shown);
    for (size_t r = 0; r < shown.len; r++) {
        ptrdiff_t i = (ptrdiff_t)r;
        if (i > 0) {
            buf_put_byte(out, '\n');
        }
        ptrdiff_t col = 0;
        for (size_t k = 0; k < shown.rows[r].len; k++) {
            struct composer_cell c = shown.rows[r].items[k];
            struct tcell_style style = c.style;
            if (i == crow && (ptrdiff_t)c.col == ccol) {
                style = st->cursor;
            }
            draw_sgr(style, out);
            buf_put(out, c.text);
            col = (ptrdiff_t)(c.col + c.width);
        }
        if (i == crow && ccol >= col) {
            draw_sgr(st->text, out);
            draw_spaces(out, ccol - col);
            draw_sgr(st->cursor, out);
            buf_put_byte(out, ' ');
            col = ccol + 1;
        }
        draw_sgr(st->text, out);
        draw_spaces(out, (ptrdiff_t)b->width - col);
        buf_put(out, STR("\x1b[0m"));
    }
    composer_shown_drop(b->a, &shown);
}

void composer_click(struct composer_box *b, ptrdiff_t x, ptrdiff_t y) {
    b->selecting = false;
    composer_place(b, x, y);
}

void composer_place(struct composer_box *b, ptrdiff_t x, ptrdiff_t y) {
    struct composer_layout *l = composer_laid(b);
    ptrdiff_t i = (ptrdiff_t)b->top + y;
    ptrdiff_t last = (ptrdiff_t)l->rows_len - 1;
    i = i < 0 ? 0 : (i > last ? last : i);
    b->line = l->rows[i].para;
    b->pos = composer_at(b, l, (size_t)i, x < 0 ? 0 : x);
    composer_moved(b);
}
