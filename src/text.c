// Text: slices, UTF-8, the characters a message keeps, and grapheme boundaries. Rust's str did
// these for the Rust; here a line of the message is a run of UTF-8 bytes the box keeps valid.
#include "internal.h"

#include "uniseg.h"

// What a tab becomes, as Bubble Tea's textarea made it.
#define TEXT_TAB_SPACES "    "

str composer_sub(str s, size_t from, size_t to) {
    if (from > to || to > s.len) {
        fault("composer: bytes %zu to %zu of a line %zu bytes long", from, to, s.len);
    }
    if (from == to) {
        return (str){"", 0};
    }
    return (str){&s.ptr[from], to - from};
}

// Byte i of s, as a number.
static uint32_t text_byte(str s, size_t i) {
    return (uint8_t)s.ptr[i];
}

size_t composer_decode(str s, size_t i, char32_t *r) {
    uint32_t c = text_byte(s, i);
    if (c < 0x80) {
        *r = c;
        return 1;
    }
    size_t n = 0;
    char32_t v = 0, min = 0;
    if (c >= 0xc2 && c <= 0xdf) {
        n = 2;
        v = c & 0x1fU;
        min = 0x80;
    } else if (c >= 0xe0 && c <= 0xef) {
        n = 3;
        v = c & 0x0fU;
        min = 0x800;
    } else if (c >= 0xf0 && c <= 0xf4) {
        n = 4;
        v = c & 0x07U;
        min = 0x10000;
    } else {
        *r = 0xfffd;
        return 1;
    }
    if (s.len - i < n) {
        *r = 0xfffd;
        return 1;
    }
    for (size_t k = 1; k < n; k++) {
        uint32_t t = text_byte(s, i + k);
        if ((t & 0xc0U) != 0x80) {
            *r = 0xfffd;
            return 1;
        }
        v = v << 6U | (t & 0x3fU);
    }
    if (v < min || v > 0x10ffff || (v >= 0xd800 && v <= 0xdfff)) {
        *r = 0xfffd;
        return 1;
    }
    *r = v;
    return n;
}

char32_t composer_first_char(str s) {
    if (s.len == 0) {
        return 0xfffd;
    }
    char32_t r;
    (void)composer_decode(s, 0, &r);
    return r;
}

char32_t composer_last_char(str s) {
    if (s.len == 0) {
        return 0xfffd;
    }
    size_t i = s.len - 1;
    while (i > 0 && s.len - i < 4 && (text_byte(s, i) & 0xc0U) == 0x80) {
        i--;
    }
    char32_t r;
    if (i + composer_decode(s, i, &r) != s.len) {
        return 0xfffd;
    }
    return r;
}

size_t composer_encode(char32_t r, char out[static 4]) {
    if (r < 0x80) {
        out[0] = (char)r;
        return 1;
    }
    if (r < 0x800) {
        out[0] = (char)(0xc0U | r >> 6U);
        out[1] = (char)(0x80U | (r & 0x3fU));
        return 2;
    }
    if (r < 0x10000) {
        out[0] = (char)(0xe0U | r >> 12U);
        out[1] = (char)(0x80U | (r >> 6U & 0x3fU));
        out[2] = (char)(0x80U | (r & 0x3fU));
        return 3;
    }
    out[0] = (char)(0xf0U | r >> 18U);
    out[1] = (char)(0x80U | (r >> 12U & 0x3fU));
    out[2] = (char)(0x80U | (r >> 6U & 0x3fU));
    out[3] = (char)(0x80U | (r & 0x3fU));
    return 4;
}

size_t composer_step_width(int32_t boundaries) {
    return (uint32_t)boundaries >> (uint32_t)UNISEG_SHIFT_WIDTH;
}

bool composer_can_break(int32_t boundaries) {
    return ((uint32_t)boundaries & (uint32_t)UNISEG_MASK_LINE) == (uint32_t)UNISEG_LINE_CAN_BREAK;
}

bool composer_is_space(char32_t r) {
    return (r >= 0x09 && r <= 0x0d) || r == 0x20 || r == 0x85 || r == 0xa0 || r == 0x1680 ||
           (r >= 0x2000 && r <= 0x200a) || r == 0x2028 || r == 0x2029 || r == 0x202f || r == 0x205f || r == 0x3000;
}

bool composer_kept(char32_t r) {
    bool control = r < 0x20 || (r >= 0x7f && r <= 0x9f);
    return !control && !(r >= 0x202a && r <= 0x202e) && !(r >= 0x2066 && r <= 0x2069);
}

void composer_clean(str s, struct buf *out) {
    buf_reserve(out, s.len);
    size_t i = 0;
    while (i < s.len) {
        char c = s.ptr[i];
        if (c == '\r') {
            buf_put_byte(out, '\n');
            i += (i + 1 < s.len && s.ptr[i + 1] == '\n') ? 2 : 1;
            continue;
        }
        if (c == '\t') {
            buf_put(out, STR(TEXT_TAB_SPACES));
            i++;
            continue;
        }
        char32_t r;
        size_t n = composer_decode(s, i, &r);
        if (r == '\n' || composer_kept(r)) {
            if (r == 0xfffd && n == 1) {
                buf_put(out, STR("\xef\xbf\xbd"));
            } else {
                buf_put(out, composer_sub(s, i, i + n));
            }
        }
        i += n;
    }
}

size_t composer_floor_char(str s, size_t i) {
    while (i > 0 && i < s.len && (text_byte(s, i) & 0xc0U) == 0x80) {
        i--;
    }
    return i;
}

// The Rust found these with the offsets where each grapheme starts, and s's length; the boundary
// before i is the last of them short of i, and the one after it the first past i, or s's length.

size_t composer_before(str s, size_t i) {
    size_t best = 0, off = 0;
    int64_t state = -1;
    str rest = s;
    while (rest.len > 0) {
        struct uniseg_step st = uniseg_step(rest, state);
        off += st.cluster.len;
        if (off >= i) {
            break;
        }
        best = off;
        rest = st.rest;
        state = st.state;
    }
    return best;
}

size_t composer_after(str s, size_t i) {
    size_t off = 0;
    int64_t state = -1;
    str rest = s;
    while (rest.len > 0) {
        struct uniseg_step st = uniseg_step(rest, state);
        off += st.cluster.len;
        if (off > i) {
            return off;
        }
        rest = st.rest;
        state = st.state;
    }
    return s.len;
}
