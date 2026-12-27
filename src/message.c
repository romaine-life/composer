// The box and its editing (Go: box.go).
#include "base/utf8.h"
#include "internal.h"

#include <string.h>

// ---- Paragraphs and snapshots ----

// A buf holding a copy of s.
static struct buf message_buf_of(struct allocator *a, str s) {
    struct buf out;
    buf_init(&out, a);
    buf_put(&out, s);
    return out;
}

static void message_paras_drop(struct buf *paras, size_t len, size_t cap, struct allocator *a) {
    for (size_t i = 0; i < len; i++) {
        buf_drop(&paras[i]);
    }
    ALLOC_DROP(a, paras, cap);
}

static void message_snapshot_drop(struct allocator *a, struct composer_snapshot *s) {
    message_paras_drop(s->paras, s->paras_len, s->paras_len, a);
    *s = (struct composer_snapshot){};
}

static void message_history_clear(struct allocator *a, struct composer_history *h) {
    for (size_t i = 0; i < h->len; i++) {
        message_snapshot_drop(a, &h->items[i]);
    }
    h->len = 0;
}

static void message_history_drop(struct allocator *a, struct composer_history *h) {
    message_history_clear(a, h);
    ALLOC_DROP(a, h->items, h->cap);
    *h = (struct composer_history){};
}

static void message_history_push(struct allocator *a, struct composer_history *h, struct composer_snapshot s) {
    if (h->len == h->cap) {
        size_t cap = h->cap == 0 ? 8 : h->cap * 2;
        h->items = h->cap == 0 ? ALLOC(a, struct composer_snapshot, cap) : ALLOC_RESIZE(a, h->items, h->cap, cap);
        h->cap = cap;
    }
    h->items[h->len++] = s;
}

static struct composer_snapshot message_snapshot(const struct composer_box *b) {
    struct composer_snapshot s = {
        .paras = ALLOC(b->a, struct buf, b->paras_len),
        .paras_len = b->paras_len,
        .line = b->line,
        .pos = b->pos,
    };
    for (size_t i = 0; i < b->paras_len; i++) {
        s.paras[i] = message_buf_of(b->a, buf_str(&b->paras[i]));
    }
    return s;
}

str composer_para(const struct composer_box *b, size_t i) {
    if (i >= b->paras_len) {
        fault("composer: line %zu of a message of %zu", i, b->paras_len);
    }
    str p = buf_str(&b->paras[i]);
    return p.len == 0 ? (str){"", 0} : p;
}

void composer_splice(struct composer_box *b, size_t from, size_t to, struct buf *lines, size_t count) {
    if (from > to || to > b->paras_len) {
        fault("composer: lines %zu to %zu of a message of %zu", from, to, b->paras_len);
    }
    for (size_t i = from; i < to; i++) {
        buf_drop(&b->paras[i]);
    }
    size_t len = b->paras_len - (to - from) + count;
    if (len > b->paras_cap) {
        size_t cap = b->paras_cap * 2 > len ? b->paras_cap * 2 : len;
        b->paras = ALLOC_RESIZE(b->a, b->paras, b->paras_cap, cap);
        b->paras_cap = cap;
    }
    size_t tail = b->paras_len - to;
    if (tail > 0 && count != to - from) {
        memmove(&b->paras[from + count], &b->paras[to], tail * sizeof b->paras[0]);
    }
    for (size_t i = 0; i < count; i++) {
        b->paras[from + i] = lines[i];
    }
    b->paras_len = len;
    b->text++;
}

// Restores the message from a snapshot, taking its paragraphs.
static void message_restore(struct composer_box *b, struct composer_snapshot s) {
    message_paras_drop(b->paras, b->paras_len, b->paras_cap, b->a);
    b->paras = s.paras;
    b->paras_len = s.paras_len;
    b->paras_cap = s.paras_len;
    b->text++;
    b->line = s.line;
    b->pos = s.pos;
    b->typing = false;
    b->selecting = false;
    composer_changed(b);
}

// ---- The box ----

struct composer_box *composer_new(struct allocator *a, ptrdiff_t max_rows) {
    struct composer_box *b = ALLOC(a, struct composer_box, 1);
    *b = (struct composer_box){
        .a = a,
        .paras = ALLOC(a, struct buf, 1),
        .paras_len = 1,
        .paras_cap = 1,
        .goal = -1,
        .width = 2,
        .max_rows = max_rows < 1 ? 1 : (size_t)max_rows,
    };
    buf_init(&b->paras[0], a);
    return b;
}

void composer_drop(struct composer_box *b) {
    if (b == nullptr) {
        return;
    }
    struct allocator *a = b->a;
    message_paras_drop(b->paras, b->paras_len, b->paras_cap, a);
    message_history_drop(a, &b->undo);
    message_history_drop(a, &b->redo);
    composer_pattern_drop(a, b->atom);
    composer_layout_forget(b);
    ALLOC_DROP(a, b, 1);
}

void composer_set_width(struct composer_box *b, ptrdiff_t w) {
    size_t width = w < 2 ? 2 : (size_t)w;
    if (width == b->width) {
        return;
    }
    b->width = width;
    b->goal = -1;
    composer_reveal(b);
}

size_t composer_width(const struct composer_box *b) {
    return b->width;
}

void composer_set_max_rows(struct composer_box *b, ptrdiff_t n) {
    b->max_rows = n < 1 ? 1 : (size_t)n;
    composer_reveal(b);
}

void composer_value(const struct composer_box *b, struct buf *out) {
    for (size_t i = 0; i < b->paras_len; i++) {
        if (i > 0) {
            buf_put_byte(out, '\n');
        }
        buf_put(out, buf_str(&b->paras[i]));
    }
}

bool composer_empty(const struct composer_box *b) {
    return b->paras_len == 1 && b->paras[0].len == 0;
}

// The clean text's lines, each a buf of its own: count of them, grabbed from a.
static struct buf *message_lines(struct allocator *a, str s, size_t *count) {
    size_t n = 1;
    for (size_t i = 0; i < s.len; i++) {
        n += s.ptr[i] == '\n';
    }
    struct buf *lines = ALLOC(a, struct buf, n);
    size_t start = 0, k = 0;
    for (size_t i = 0; i <= s.len; i++) {
        if (i == s.len || s.ptr[i] == '\n') {
            lines[k++] = message_buf_of(a, composer_sub(s, start, i));
            start = i + 1;
        }
    }
    *count = n;
    return lines;
}

void composer_set_value(struct composer_box *b, str s) {
    struct buf clean;
    buf_init(&clean, b->a);
    composer_clean(s, &clean);
    size_t count = 0;
    struct buf *lines = message_lines(b->a, buf_str(&clean), &count);
    buf_drop(&clean);
    composer_splice(b, 0, b->paras_len, lines, count);
    ALLOC_DROP(b->a, lines, count);
    b->line = b->paras_len - 1;
    b->pos = b->paras[b->line].len;
    b->goal = -1;
    b->selecting = false;
    message_history_clear(b->a, &b->undo);
    message_history_clear(b->a, &b->redo);
    b->typing = false;
    b->top = 0;
    composer_reveal(b);
}

void composer_reset(struct composer_box *b) {
    composer_set_value(b, STR(""));
}

void composer_insert(struct composer_box *b, str s) {
    struct buf clean;
    buf_init(&clean, b->a);
    composer_clean(s, &clean);
    if (clean.len > 0) {
        if (!composer_replace_selection(b)) {
            composer_save(b, false, 0);
        }
        composer_insert_clean(b, buf_str(&clean));
    }
    buf_drop(&clean);
}

// v kept within lo and hi.
static size_t message_clamp(ptrdiff_t v, size_t lo, size_t hi) {
    if (v < 0 || (size_t)v < lo) {
        return lo;
    }
    return (size_t)v > hi ? hi : (size_t)v;
}

void composer_replace(struct composer_box *b, ptrdiff_t line, ptrdiff_t start, ptrdiff_t end, str s) {
    // s is cleaned into a copy first: it may be the box's own text (composer_paragraph's line),
    // which the removal frees.
    struct buf clean;
    buf_init(&clean, b->a);
    composer_clean(s, &clean);
    size_t l = message_clamp(line, 0, b->paras_len - 1);
    str p = composer_para(b, l);
    size_t from = composer_floor_char(p, message_clamp(start, 0, p.len));
    size_t to = composer_floor_char(p, message_clamp(end, from, p.len));
    // Where the removal starts, an atom it cuts into taken whole, as composer_remove does.
    from = composer_snap(b, p, from);
    b->selecting = false;
    composer_save(b, false, 0);
    composer_remove(b, l, from, l, to);
    b->line = l;
    b->pos = from;
    if (clean.len > 0) {
        composer_insert_clean(b, buf_str(&clean));
    }
    buf_drop(&clean);
    composer_moved(b);
}

str composer_paragraph(const struct composer_box *b, size_t *pos) {
    *pos = b->pos;
    return composer_para(b, b->line);
}

void composer_position(const struct composer_box *b, size_t *line, size_t *pos) {
    *line = b->line;
    *pos = b->pos;
}

void composer_set_position(struct composer_box *b, ptrdiff_t line, ptrdiff_t offset) {
    b->selecting = false;
    b->line = message_clamp(line, 0, b->paras_len - 1);
    str p = composer_para(b, b->line);
    size_t pos = message_clamp(offset, 0, p.len);
    if (pos < p.len) {
        pos = composer_before(p, pos + 1);
    }
    b->pos = composer_snap(b, p, pos);
    composer_moved(b);
}

void composer_move_to_end(struct composer_box *b) {
    b->selecting = false;
    composer_message_end(b);
}

void composer_message_end(struct composer_box *b) {
    b->line = b->paras_len - 1;
    b->pos = b->paras[b->line].len;
    composer_moved(b);
}

void composer_insert_clean(struct composer_box *b, str s) {
    str p = composer_para(b, b->line);
    str head = composer_sub(p, 0, b->pos), tail = composer_sub(p, b->pos, p.len);
    size_t count = 0;
    struct buf *lines = message_lines(b->a, s, &count);
    size_t last = count - 1;
    size_t pos = lines[last].len;
    if (last == 0) {
        pos += head.len;
    }
    // The first line after head, and tail after the last, built anew so head and tail are read
    // before the paragraph they are in goes.
    struct buf first = message_buf_of(b->a, head);
    buf_put(&first, buf_str(&lines[0]));
    buf_drop(&lines[0]);
    lines[0] = first;
    buf_put(&lines[last], tail);
    composer_splice(b, b->line, b->line + 1, lines, count);
    ALLOC_DROP(b->a, lines, count);
    b->pos = pos;
    b->line += last;
    composer_changed(b);
}

void composer_save(struct composer_box *b, bool typed, char32_t r) {
    bool join = typed && b->typing && !(utf8_is_space(r) && !utf8_is_space(b->last_typed));
    b->typing = typed;
    b->last_typed = r;
    if (join) {
        return;
    }
    message_history_push(b->a, &b->undo, message_snapshot(b));
    if (b->undo.len > composer_undo_limit) {
        size_t extra = b->undo.len - composer_undo_limit;
        for (size_t i = 0; i < extra; i++) {
            message_snapshot_drop(b->a, &b->undo.items[i]);
        }
        memmove(&b->undo.items[0], &b->undo.items[extra], composer_undo_limit * sizeof b->undo.items[0]);
        b->undo.len = composer_undo_limit;
    }
    message_history_clear(b->a, &b->redo);
}

bool composer_undo(struct composer_box *b) {
    if (b->undo.len == 0) {
        return false;
    }
    struct composer_snapshot s = b->undo.items[--b->undo.len];
    message_history_push(b->a, &b->redo, message_snapshot(b));
    message_restore(b, s);
    return true;
}

bool composer_redo(struct composer_box *b) {
    if (b->redo.len == 0) {
        return false;
    }
    struct composer_snapshot s = b->redo.items[--b->redo.len];
    message_history_push(b->a, &b->undo, message_snapshot(b));
    message_restore(b, s);
    return true;
}

void composer_offer(struct composer_box *b, str s) {
    struct buf clean;
    buf_init(&clean, b->a);
    composer_clean(s, &clean);
    if (clean.len > 0) {
        struct composer_snapshot now = message_snapshot(b);
        composer_insert_clean(b, buf_str(&clean));
        message_history_push(b->a, &b->redo, message_snapshot(b));
        message_restore(b, now);
    }
    buf_drop(&clean);
}

void composer_changed(struct composer_box *b) {
    b->pos = composer_snap(b, composer_para(b, b->line), b->pos);
    b->goal = -1;
    composer_reveal(b);
}

void composer_moved(struct composer_box *b) {
    b->typing = false;
    b->goal = -1;
    composer_reveal(b);
}

void composer_remove(struct composer_box *b, size_t l1, size_t p1, size_t l2, size_t p2) {
    str first = composer_para(b, l1), last = composer_para(b, l2);
    p1 = composer_snap(b, first, p1);
    p2 = composer_snap_end(b, last, p2);
    if (l1 == l2 && p1 == p2) {
        return;
    }
    struct buf joined = message_buf_of(b->a, composer_sub(first, 0, p1));
    buf_put(&joined, composer_sub(last, p2, last.len));
    composer_splice(b, l1, l2 + 1, &joined, 1);
    b->line = l1;
    b->pos = p1;
    composer_changed(b);
}
