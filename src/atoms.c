// Atoms: stretches of the message kept whole (Go: atoms.go). The pattern is PCRE2's (kb
// c-world-outside-code: PCRE2 is the world's regex), matched as UTF-8 with Unicode properties, so
// \w, \d, \s and \b are Unicode-aware as the Rust regex's were. PCRE2's memory for it (the compiled
// pattern, the match's room, its heap frames) comes from the box's allocator, through ix/pcre2-world
// (kb c-world-memory-model).
#include "internal.h"

#include <pcre2_world.h>

struct composer_pattern {
    struct buf text;                // the pattern as it was given
    pcre2_general_context *memory;  // PCRE2's allocation, over the box's allocator
    pcre2_code *code;               // compiled, once
    pcre2_match_data *match;        // the one match's room, for every search with it
};

void composer_pattern_drop(struct allocator *a, struct composer_pattern *p) {
    if (p == nullptr) {
        return;
    }
    buf_drop(&p->text);
    pcre2_match_data_free(p->match);
    pcre2_code_free(p->code);
    pcre2_general_context_free(p->memory);
    ALLOC_DROP(a, p, 1);
}

// After a pattern is set or taken off: the layout knows, the cursor leaves any atom it is now
// inside, and stays in view.
static void atoms_changed(struct composer_box *b) {
    b->atom_gen++;
    b->pos = composer_snap(b, composer_para(b, b->line), b->pos);
    composer_reveal(b);
}

STATUS enum status composer_set_atoms(struct composer_box *b, str pattern, struct error *err) {
    int code = 0;
    PCRE2_SIZE at = 0;
    pcre2_general_context *memory = pcre2_world_context(b->a);
    pcre2_compile_context *compiling = pcre2_compile_context_create(memory);
    if (compiling == nullptr) {
        fault("composer: no memory to compile the atom pattern");
    }
    pcre2_code *compiled = pcre2_compile((PCRE2_SPTR)(pattern.len == 0 ? "" : pattern.ptr), pattern.len,
                                         PCRE2_UTF | PCRE2_UCP | PCRE2_MATCH_INVALID_UTF, &code, &at, compiling);
    pcre2_compile_context_free(compiling);
    if (compiled == nullptr) {
        pcre2_general_context_free(memory);
        PCRE2_UCHAR message[256];
        if (pcre2_get_error_message(code, message, sizeof message) < 0) {
            message[0] = 0;
        }
        error_set(err, "the atom pattern doesn't compile at byte %zu: %s", (size_t)at, (const char *)message);
        return status_failed;
    }
    pcre2_match_data *match = pcre2_match_data_create_from_pattern(compiled, nullptr); // the pattern's memory
    if (match == nullptr) {
        fault("composer: no memory for the atom pattern's match");
    }
    struct composer_pattern *p = ALLOC(b->a, struct composer_pattern, 1);
    *p = (struct composer_pattern){.memory = memory, .code = compiled, .match = match};
    buf_init(&p->text, b->a);
    buf_put(&p->text, pattern);
    composer_pattern_drop(b->a, b->atom);
    b->atom = p;
    atoms_changed(b);
    return status_ok;
}

void composer_clear_atoms(struct composer_box *b) {
    composer_pattern_drop(b->a, b->atom);
    b->atom = nullptr;
    atoms_changed(b);
}

bool composer_atoms(const struct composer_box *b, str *pattern) {
    if (b->atom == nullptr) {
        *pattern = (str){"", 0};
        return false;
    }
    *pattern = buf_str(&b->atom->text);
    if (pattern->len == 0) {
        *pattern = (str){"", 0};
    }
    return true;
}

// Where a search for the next atom stands, as the Rust's find_iter kept it.
struct composer_atom_search {
    size_t at;       // where the next search starts
    size_t last_end; // where the last match ended
    bool any;        // a match was found
};

// The next atom in p, in order. Matches don't overlap, and an empty match right where the last
// one ended is passed over, as Rust's find_iter does. A search PCRE2 gives up on (its match limit)
// ends the atoms there.
static bool atoms_next(const struct composer_box *b, str p, struct composer_atom_search *s, struct composer_span *out) {
    if (b->atom == nullptr) {
        return false;
    }
    PCRE2_SPTR subject = (PCRE2_SPTR)(p.len == 0 ? "" : p.ptr);
    while (s->at <= p.len) {
        int rc = pcre2_match(b->atom->code, subject, p.len, s->at, 0, b->atom->match, nullptr);
        if (rc < 0) {
            return false;
        }
        PCRE2_SIZE *ovector = pcre2_get_ovector_pointer(b->atom->match);
        size_t start = ovector[0], end = ovector[1];
        if (start > end) {
            return false; // \K past the match's end: not a range
        }
        size_t step = 1;
        if (end < p.len) {
            char32_t r;
            step = composer_decode(p, end, &r);
        }
        if (start == end && s->any && start == s->last_end) {
            s->at = end + step;
            continue;
        }
        s->any = true;
        s->last_end = end;
        s->at = end > start ? end : end + step;
        *out = (struct composer_span){start, end};
        return true;
    }
    return false;
}

static void atoms_push(struct allocator *a, struct composer_spans *s, struct composer_span span) {
    if (s->len == s->cap) {
        size_t cap = s->cap == 0 ? 4 : s->cap * 2;
        s->items = s->cap == 0 ? ALLOC(a, struct composer_span, cap) : ALLOC_RESIZE(a, s->items, s->cap, cap);
        s->cap = cap;
    }
    s->items[s->len++] = span;
}

void composer_spans_drop(struct allocator *a, struct composer_spans *s) {
    ALLOC_DROP(a, s->items, s->cap);
    *s = (struct composer_spans){};
}

void composer_atoms_in(const struct composer_box *b, str p, struct composer_spans *out) {
    struct composer_atom_search s = {};
    struct composer_span span;
    while (atoms_next(b, p, &s, &span)) {
        atoms_push(b->a, out, span);
    }
}

// The atom in p that offset i falls strictly inside, if any.
static bool atoms_within(const struct composer_box *b, str p, size_t i, struct composer_span *out) {
    struct composer_atom_search s = {};
    struct composer_span span;
    while (atoms_next(b, p, &s, &span)) {
        if (span.start < i && i < span.end) {
            *out = span;
            return true;
        }
        if (span.start >= i) {
            return false; // the rest start later still
        }
    }
    return false;
}

size_t composer_snap(const struct composer_box *b, str p, size_t i) {
    struct composer_span span;
    return atoms_within(b, p, i, &span) ? span.start : i;
}

size_t composer_snap_end(const struct composer_box *b, str p, size_t i) {
    struct composer_span span;
    return atoms_within(b, p, i, &span) ? span.end : i;
}

size_t composer_back(const struct composer_box *b, str p, size_t i) {
    return composer_snap(b, p, composer_before(p, i));
}

size_t composer_forward(const struct composer_box *b, str p, size_t i) {
    return composer_snap_end(b, p, composer_after(p, i));
}

bool composer_in_atom(const struct composer_spans *atoms, size_t i) {
    for (size_t k = 0; k < atoms->len; k++) {
        if (atoms->items[k].start <= i && i < atoms->items[k].end) {
            return true;
        }
    }
    return false;
}
