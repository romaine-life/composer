// Selecting text with Shift and the mouse (Go: select.go).
#include "base/utf8.h"
#include "internal.h"

// p comes before q.
static bool select_before(struct composer_place p, struct composer_place q) {
    return p.line < q.line || (p.line == q.line && p.pos < q.pos);
}

// Where the cursor is, as a place.
static struct composer_place select_cursor_place(const struct composer_box *b) {
    return (struct composer_place){b->line, b->pos};
}

bool composer_selected(const struct composer_box *b) {
    struct composer_place c = select_cursor_place(b);
    return b->selecting && (b->anchor.line != c.line || b->anchor.pos != c.pos);
}

// The selection's start and end, in the message's order.
static void select_span(const struct composer_box *b, struct composer_place *s, struct composer_place *e) {
    struct composer_place c = select_cursor_place(b);
    if (select_before(c, b->anchor)) {
        *s = c;
        *e = b->anchor;
    } else {
        *s = b->anchor;
        *e = c;
    }
}

bool composer_selecting(const struct composer_box *b) {
    return composer_selected(b);
}

void composer_selection(const struct composer_box *b, struct buf *out) {
    if (!composer_selected(b)) {
        return;
    }
    struct composer_place s, e;
    select_span(b, &s, &e);
    str first = composer_para(b, s.line);
    if (s.line == e.line) {
        buf_put(out, composer_sub(first, s.pos, e.pos));
        return;
    }
    buf_put(out, composer_sub(first, s.pos, first.len));
    for (size_t i = s.line + 1; i < e.line; i++) {
        buf_put_byte(out, '\n');
        buf_put(out, composer_para(b, i));
    }
    buf_put_byte(out, '\n');
    buf_put(out, composer_sub(composer_para(b, e.line), 0, e.pos));
}

void composer_clear_selection(struct composer_box *b) {
    b->selecting = false;
}

// Takes the selected text out, the cursor where it started, with no undo step of its own: the
// change it is part of saves one.
static void select_delete(struct composer_box *b) {
    struct composer_place s, e;
    select_span(b, &s, &e);
    b->selecting = false;
    // composer_remove leaves the cursor where the deletion started: at an atom's start when it cut
    // into one, which the selection's own start, an offset into the text before, may be past the
    // end of (CMP-1).
    composer_remove(b, s.line, s.pos, e.line, e.pos);
}

void composer_cut(struct composer_box *b, struct buf *out) {
    size_t had = out->len;
    composer_selection(b, out);
    if (out->len > had) {
        composer_save(b, false, 0);
        select_delete(b);
    }
}

void composer_select_all(struct composer_box *b) {
    b->anchor = (struct composer_place){0, 0};
    b->selecting = true;
    b->line = b->paras_len - 1;
    b->pos = b->paras[b->line].len;
    composer_moved(b);
}

bool composer_replace_selection(struct composer_box *b) {
    if (!composer_selected(b)) {
        b->selecting = false;
        return false;
    }
    composer_save(b, false, 0);
    select_delete(b);
    return true;
}

void composer_extend(struct composer_box *b) {
    if (!composer_selected(b)) {
        b->anchor = select_cursor_place(b);
    }
    b->selecting = true;
}

bool composer_collapse(struct composer_box *b, bool to_end) {
    if (!composer_selected(b)) {
        b->selecting = false;
        return false;
    }
    struct composer_place s, e;
    select_span(b, &s, &e);
    struct composer_place to = to_end ? e : s;
    b->selecting = false;
    b->line = to.line;
    b->pos = to.pos;
    composer_moved(b);
    return true;
}

void composer_message_start(struct composer_box *b) {
    b->line = 0;
    b->pos = 0;
    composer_moved(b);
}

void composer_drag(struct composer_box *b, ptrdiff_t x, ptrdiff_t y) {
    if (!b->selecting) {
        b->anchor = select_cursor_place(b);
        b->selecting = true;
    }
    composer_place(b, x, y);
}

static void select_range(struct composer_box *b, size_t line, size_t from, size_t to) {
    b->anchor = (struct composer_place){line, from};
    b->selecting = true;
    b->pos = to;
    composer_moved(b);
}

void composer_select_word(struct composer_box *b, ptrdiff_t x, ptrdiff_t y) {
    composer_click(b, x, y);
    str p = composer_para(b, b->line);
    size_t from = b->pos, to = b->pos;
    if (to == p.len && to > 0) {
        from = composer_before(p, to);
    }
    bool space = utf8_is_space(composer_first_char(composer_sub(p, from, p.len)));
    while (from > 0) {
        if (utf8_is_space(composer_last_char(composer_sub(p, 0, from))) != space) {
            break;
        }
        from = composer_before(p, from);
    }
    while (to < p.len) {
        if (utf8_is_space(composer_first_char(composer_sub(p, to, p.len))) != space) {
            break;
        }
        to = composer_after(p, to);
    }
    from = composer_snap(b, p, from);
    to = composer_snap_end(b, p, to);
    select_range(b, b->line, from, to);
}

void composer_select_line(struct composer_box *b, ptrdiff_t x, ptrdiff_t y) {
    composer_click(b, x, y);
    select_range(b, b->line, 0, b->paras[b->line].len);
}

bool composer_selected_at(const struct composer_box *b, size_t p, size_t i) {
    if (!composer_selected(b)) {
        return false;
    }
    struct composer_place s, e;
    select_span(b, &s, &e);
    struct composer_place at = {p, i};
    return !select_before(at, s) && select_before(at, e);
}
