// Keys and the moves and deletions they make (Go: keys.go).
#include "internal.h"

static bool keys_has(tcell_mod m, tcell_mod o) {
    return (m & o) != 0;
}

void composer_left(struct composer_box *b) {
    if (b->pos > 0) {
        b->pos = composer_back(b, composer_para(b, b->line), b->pos);
    } else if (b->line > 0) {
        b->line--;
        b->pos = b->paras[b->line].len;
    }
    composer_moved(b);
}

void composer_right(struct composer_box *b) {
    if (b->pos < b->paras[b->line].len) {
        b->pos = composer_forward(b, composer_para(b, b->line), b->pos);
    } else if (b->line < b->paras_len - 1) {
        b->line++;
        b->pos = 0;
    }
    composer_moved(b);
}

void composer_word_left(struct composer_box *b) {
    if (b->pos == 0) {
        composer_left(b);
        return;
    }
    str p = composer_para(b, b->line);
    b->pos = composer_snap(b, p, composer_word_start(p, b->pos));
    composer_moved(b);
}

void composer_word_right(struct composer_box *b) {
    if (b->pos == b->paras[b->line].len) {
        composer_right(b);
        return;
    }
    str p = composer_para(b, b->line);
    b->pos = composer_snap_end(b, p, composer_word_end(p, b->pos));
    composer_moved(b);
}

static void keys_delete_back(struct composer_box *b) {
    if (composer_replace_selection(b)) {
        return;
    }
    if (b->pos > 0) {
        composer_save(b, false, 0);
        size_t from = composer_before(composer_para(b, b->line), b->pos);
        composer_remove(b, b->line, from, b->line, b->pos);
    } else if (b->line > 0) {
        composer_save(b, false, 0);
        size_t end = b->paras[b->line - 1].len;
        composer_remove(b, b->line - 1, end, b->line, 0);
    }
}

static void keys_delete_forward(struct composer_box *b) {
    if (composer_replace_selection(b)) {
        return;
    }
    if (b->pos < b->paras[b->line].len) {
        composer_save(b, false, 0);
        size_t to = composer_after(composer_para(b, b->line), b->pos);
        composer_remove(b, b->line, b->pos, b->line, to);
    } else if (b->line < b->paras_len - 1) {
        composer_save(b, false, 0);
        composer_remove(b, b->line, b->pos, b->line + 1, 0);
    }
}

static void keys_delete_word_back(struct composer_box *b) {
    if (composer_replace_selection(b)) {
        return;
    }
    if (b->pos == 0) {
        keys_delete_back(b);
        return;
    }
    composer_save(b, false, 0);
    size_t from = composer_word_start(composer_para(b, b->line), b->pos);
    composer_remove(b, b->line, from, b->line, b->pos);
}

static void keys_delete_word_forward(struct composer_box *b) {
    if (composer_replace_selection(b)) {
        return;
    }
    if (b->pos == b->paras[b->line].len) {
        keys_delete_forward(b);
        return;
    }
    composer_save(b, false, 0);
    size_t to = composer_word_end(composer_para(b, b->line), b->pos);
    composer_remove(b, b->line, b->pos, b->line, to);
}

// Deletes to the end of the cursor's line of the message, or at its end joins the next line to it.
static void keys_delete_to_end(struct composer_box *b) {
    if (composer_replace_selection(b)) {
        return;
    }
    if (b->pos == b->paras[b->line].len) {
        keys_delete_forward(b);
        return;
    }
    composer_save(b, false, 0);
    composer_remove(b, b->line, b->pos, b->line, b->paras[b->line].len);
}

// Deletes from the start of the cursor's line of the message to it.
static void keys_delete_to_start(struct composer_box *b) {
    if (composer_replace_selection(b)) {
        return;
    }
    if (b->pos == 0) {
        return;
    }
    composer_save(b, false, 0);
    composer_remove(b, b->line, 0, b->line, b->pos);
}

// Moves the selection's end a row up or down; past the first or last row, to the message's start
// or end, as a text field's Shift+Up does.
static void keys_extend_vertical(struct composer_box *b, ptrdiff_t d) {
    composer_extend(b);
    if (composer_vertical(b, d) == COMPOSER_UNHANDLED) {
        if (d < 0) {
            composer_message_start(b);
        } else {
            composer_message_end(b);
        }
    }
}

enum composer_outcome composer_vertical(struct composer_box *b, ptrdiff_t d) {
    struct composer_layout *l = composer_laid(b);
    ptrdiff_t i = (ptrdiff_t)composer_cursor_row(b, l);
    if (i + d < 0 || i + d >= (ptrdiff_t)l->rows_len) {
        return COMPOSER_UNHANDLED;
    }
    if (b->goal < 0) {
        b->goal = (ptrdiff_t)composer_column(b, l->rows[i]);
    }
    ptrdiff_t goal = b->goal;
    size_t j = (size_t)(i + d);
    b->line = l->rows[j].para;
    b->pos = composer_at(b, l, j, goal);
    b->typing = false;
    composer_reveal(b);
    b->goal = goal;
    return COMPOSER_HANDLED;
}

void composer_row_start(struct composer_box *b) {
    struct composer_layout *l = composer_laid(b);
    b->pos = l->rows[composer_cursor_row(b, l)].start;
    composer_moved(b);
}

void composer_row_end(struct composer_box *b) {
    struct composer_layout *l = composer_laid(b);
    size_t i = composer_cursor_row(b, l);
    b->pos = composer_at(b, l, i, (ptrdiff_t)b->width);
    if (composer_last_row(l, i)) {
        b->pos = l->rows[i].end;
    }
    composer_moved(b);
}

void composer_next_paragraph(struct composer_box *b) {
    if (b->line < b->paras_len - 1) {
        b->line++;
        b->pos = 0;
    } else {
        b->pos = b->paras[b->line].len;
    }
    composer_moved(b);
}

void composer_previous_paragraph(struct composer_box *b) {
    if (b->pos == 0 && b->line > 0) {
        b->line--;
    }
    b->pos = 0;
    composer_moved(b);
}

// Types a character, or with Alt runs the word keys a terminal sends for Alt+B, Alt+F and Alt+D.
static enum composer_outcome keys_rune(struct composer_box *b, char32_t r, tcell_mod m) {
    if (keys_has(m, TCELL_MOD_ALT)) {
        if (r == U'b') {
            b->selecting = false;
            composer_word_left(b);
        } else if (r == U'f') {
            b->selecting = false;
            composer_word_right(b);
        } else if (r == U'd') {
            keys_delete_word_forward(b);
        } else {
            return COMPOSER_UNHANDLED;
        }
        return COMPOSER_HANDLED;
    }
    // A char32_t that isn't a Unicode scalar value is no character to type.
    bool scalar = r <= 0x10ffff && !(r >= 0xd800 && r <= 0xdfff);
    if (keys_has(m, TCELL_MOD_CTRL) || !scalar || !composer_kept(r)) {
        return COMPOSER_UNHANDLED;
    }
    char bytes[4];
    size_t n = 0;
    if (r < 0x80) {
        bytes[n++] = (char)r;
    } else if (r < 0x800) {
        bytes[n++] = (char)(0xc0 | r >> 6);
        bytes[n++] = (char)(0x80 | (r & 0x3f));
    } else if (r < 0x10000) {
        bytes[n++] = (char)(0xe0 | r >> 12);
        bytes[n++] = (char)(0x80 | (r >> 6 & 0x3f));
        bytes[n++] = (char)(0x80 | (r & 0x3f));
    } else {
        bytes[n++] = (char)(0xf0 | r >> 18);
        bytes[n++] = (char)(0x80 | (r >> 12 & 0x3f));
        bytes[n++] = (char)(0x80 | (r >> 6 & 0x3f));
        bytes[n++] = (char)(0x80 | (r & 0x3f));
    }
    str s = {bytes, n};
    if (composer_replace_selection(b)) {
        // What is typed in place of a selection is one change with it, and more typing joins it.
        composer_insert_clean(b, s);
        b->typing = true;
        b->last_typed = r;
        return COMPOSER_HANDLED;
    }
    composer_save(b, true, r);
    composer_insert_clean(b, s);
    return COMPOSER_HANDLED;
}

// Left or Right: with Shift it selects, else it ends a selection, else it moves.
static void keys_sideways(struct composer_box *b, bool right, bool shift, bool word) {
    void (*move)(struct composer_box *) = right ? (word ? composer_word_right : composer_right)
                                                : (word ? composer_word_left : composer_left);
    if (shift) {
        composer_extend(b);
        move(b);
    } else if (!composer_collapse(b, right)) {
        move(b);
    }
}

// Home or End (and Ctrl+A, Ctrl+E): Ctrl+Shift selects to the message's start or end, Ctrl alone
// is the app's, Shift selects to the row's start or end, and alone it moves there.
static enum composer_outcome keys_home_end(struct composer_box *b, bool end, bool named, bool ctrl, bool shift) {
    if (named && ctrl && shift) {
        composer_extend(b);
        if (end) {
            composer_message_end(b);
        } else {
            composer_message_start(b);
        }
    } else if (named && ctrl) {
        return COMPOSER_UNHANDLED;
    } else if (named && shift) {
        composer_extend(b);
        if (end) {
            composer_row_end(b);
        } else {
            composer_row_start(b);
        }
    } else {
        b->selecting = false;
        if (end) {
            composer_row_end(b);
        } else {
            composer_row_start(b);
        }
    }
    return COMPOSER_HANDLED;
}

// Up or Down, d -1 or 1.
static enum composer_outcome keys_up_down(struct composer_box *b, ptrdiff_t d, bool ctrl, bool shift) {
    if (shift && ctrl) {
        composer_extend(b);
        if (d < 0) {
            composer_previous_paragraph(b);
        } else {
            composer_next_paragraph(b);
        }
        return COMPOSER_HANDLED;
    }
    if (shift) {
        keys_extend_vertical(b, d);
        return COMPOSER_HANDLED;
    }
    b->selecting = false;
    if (ctrl) {
        return composer_run(b, d < 0 ? COMPOSER_PREVIOUS_PARAGRAPH : COMPOSER_NEXT_PARAGRAPH);
    }
    return composer_vertical(b, d);
}

enum composer_outcome composer_key(struct composer_box *b, tcell_key k, char32_t r, tcell_mod m) {
    bool word = keys_has(m, TCELL_MOD_CTRL | TCELL_MOD_ALT);
    bool shift = keys_has(m, TCELL_MOD_SHIFT);
    bool ctrl = keys_has(m, TCELL_MOD_CTRL);
    switch (k) {
    case TCELL_KEY_RUNE:
        return keys_rune(b, r, m);
    case TCELL_KEY_ENTER:
        if (keys_has(m, TCELL_MOD_SHIFT | TCELL_MOD_ALT)) {
            return composer_run(b, COMPOSER_NEW_LINE);
        }
        return COMPOSER_SEND;
    case TCELL_KEY_CTRL_J:
        return composer_run(b, COMPOSER_NEW_LINE);
    case TCELL_KEY_BACKSPACE:
    case TCELL_KEY_BACKSPACE2:
        if (keys_has(m, TCELL_MOD_ALT) || (k == TCELL_KEY_BACKSPACE2 && ctrl)) {
            keys_delete_word_back(b);
        } else {
            keys_delete_back(b);
        }
        break;
    case TCELL_KEY_CTRL_W:
        keys_delete_word_back(b);
        break;
    case TCELL_KEY_DELETE:
        if (word) {
            keys_delete_word_forward(b);
        } else {
            keys_delete_forward(b);
        }
        break;
    case TCELL_KEY_CTRL_D:
        keys_delete_forward(b);
        break;
    case TCELL_KEY_CTRL_K:
        keys_delete_to_end(b);
        break;
    case TCELL_KEY_CTRL_U:
        keys_delete_to_start(b);
        break;
    case TCELL_KEY_LEFT:
    case TCELL_KEY_RIGHT:
        keys_sideways(b, k == TCELL_KEY_RIGHT, shift, word);
        break;
    case TCELL_KEY_UP:
    case TCELL_KEY_DOWN:
        return keys_up_down(b, k == TCELL_KEY_UP ? -1 : 1, ctrl, shift);
    case TCELL_KEY_HOME:
    case TCELL_KEY_CTRL_A:
        return keys_home_end(b, false, k == TCELL_KEY_HOME, ctrl, shift);
    case TCELL_KEY_END:
    case TCELL_KEY_CTRL_E:
        return keys_home_end(b, true, k == TCELL_KEY_END, ctrl, shift);
    case TCELL_KEY_CTRL_Z:
        return composer_run(b, COMPOSER_UNDO);
    case TCELL_KEY_CTRL_Y:
        return composer_run(b, COMPOSER_REDO);
    default:
        return COMPOSER_UNHANDLED;
    }
    return COMPOSER_HANDLED;
}

size_t composer_word_start(str s, size_t i) {
    while (i > 0) {
        if (!composer_is_space(composer_last_char(composer_sub(s, 0, i)))) {
            break;
        }
        i = composer_before(s, i);
    }
    while (i > 0) {
        if (composer_is_space(composer_last_char(composer_sub(s, 0, i)))) {
            break;
        }
        i = composer_before(s, i);
    }
    return i;
}

size_t composer_word_end(str s, size_t i) {
    while (i < s.len) {
        if (!composer_is_space(composer_first_char(composer_sub(s, i, s.len)))) {
            break;
        }
        i = composer_after(s, i);
    }
    while (i < s.len) {
        if (composer_is_space(composer_first_char(composer_sub(s, i, s.len)))) {
            break;
        }
        i = composer_after(s, i);
    }
    return i;
}
