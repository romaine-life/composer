# composer

> A component of the [ix](https://forgejo.romaine.life/ix/ix) world, in C (ORD-129, ORD-171; the
> Rust it was ported from is in this repository's history up to `6fe8ab8`).

The message box shared by Nelson's terminal apps, gvoice-tui and claude-harness: one place
for the text, the cursor, wrapping and every editing key, so a change to how typing
works reaches both. Work package:
[APPS-67](https://openproject.home.romaine.life/wp/APPS-67).

It is a library with no terminal of its own, like fzt: an app passes it keys and
pastes, and draws it where it wants.

## Keys

| Key | Does |
| --- | --- |
| Enter | Returns `COMPOSER_SEND`; the app sends `composer_value` and resets the box |
| Shift+Enter, Alt+Enter, Ctrl+J | New line (at-terminal sends Shift+Enter as Alt+Enter) |
| Left, Right; Ctrl or Alt with them, Alt+B, Alt+F | A character; a word |
| Up, Down | A row, keeping the column; past the first or last row, `COMPOSER_UNHANDLED` |
| Ctrl+Up, Ctrl+Down | The start of this line of the message or the one before; the next |
| Home, End, Ctrl+A, Ctrl+E | The start or end of the row |
| Backspace, Delete, Ctrl+H, Ctrl+D (Shift held too) | A character |
| Ctrl+W, Alt+Backspace, Ctrl+Backspace; Alt+D, Ctrl+Delete | A word back; forward |
| Ctrl+U, Ctrl+K | To the start, or the end, of this line of the message |
| Ctrl+Z, Ctrl+Y | Undo, a typed word at a time; redo |
| Shift with Left, Right, Up, Down, Home or End; with Ctrl+Left, Ctrl+Right, Ctrl+Up, Ctrl+Down | Select as the cursor moves; Shift+Up on the first row selects to the message's start, Shift+Down on the last to its end |
| Ctrl+Shift+Home, Ctrl+Shift+End | Select to the message's start or end |

Every other key comes back `COMPOSER_UNHANDLED` for the app: Esc, Tab, PgUp and PgDn,
Ctrl+Home and Ctrl+End, Ctrl+C, other Alt keys. An app handles its own keys before
giving the rest to the box. `composer_commands` lists the box's commands with their keys,
for an app's command palette, and `composer_do` runs one.

## Selecting

A selection runs from where it started to the cursor. Typing, a paste, a new line,
Backspace, Delete and every deleting key replace or take it, as one change that undo
puts back. Left and Right without Shift end it at its start or end; any other move
ends it where the cursor goes. `composer_draw` shows it in the styles' `selection` (unset,
the message reversed), with the cursor at its edge.

The mouse is the app's to read: `composer_click` places the cursor and ends a selection,
`composer_drag` with the button held selects from the click to a cell (a cell above or below
the box scrolls it a row), and `composer_select_word` and `composer_select_line` are a double- and a
triple-click, the word (or run of spaces, or atom) and the line of the message under
it. The box has no clipboard: `composer_selection` is the selected text for the app to
copy, `composer_cut` takes it out as one change and gives it back, `composer_select_all` and
`composer_clear_selection` set it, and `composer_selecting` says there is one.

## Using it

One header, `composer.h`. Names carry the `composer_` prefix (`COMPOSER_` for constants). It
uses [ix/base](https://forgejo.romaine.life/ix/base),
[ix/tcell-types](https://forgejo.romaine.life/ix/tcell-types) and
[ix/uniseg](https://forgejo.romaine.life/ix/uniseg) and
[ix/pcre2-world](https://forgejo.romaine.life/ix/pcre2-world), and PCRE2 by its name on the world's
list (the `uses` file). PCRE2's memory comes from the box's allocator, through ix/pcre2-world.

```c
#include "composer.h"

struct composer_box *message = composer_new(alloc_heap(), 6); // grows to 6 rows, then scrolls
composer_set_width(message, w); // columns it takes; text wraps one short, for the cursor
switch (composer_key(message, ev.key, ev.ch, ev.mods)) {
case COMPOSER_SEND: {
    struct buf text;
    buf_init(&text, alloc_heap());
    composer_value(message, &text);
    send(buf_str(&text));
    buf_drop(&text);
    composer_reset(message);
    break;
}
case COMPOSER_UNHANDLED: /* the app's own key */ break;
case COMPOSER_HANDLED: break;
}
composer_insert(message, pasted); // a paste, or text a command puts in, as one change
composer_draw(message, &screen, x, y, &styles, true); // on a screen, its cursor shown
composer_drop(message);
```

`composer_height` is the rows it takes, `composer_top` the message's first row shown,
`composer_cursor` where its cursor is within them, `composer_click` places the cursor at a cell,
`composer_position` and `composer_set_position` give and set it as a line of the message and an
offset, `composer_paragraph` is the cursor's line, `composer_replace` puts text in place of part
of a line as one change, and `composer_set_value` and `composer_value` keep a draft. A screen for
`composer_draw` is a `struct composer_screen` of two callbacks, held first in the app's own
screen, as tcell's `Screen` was a trait.

`composer_set_atoms(box, pattern, &err)` makes each stretch of text the pattern matches an atom,
one unit: the cursor steps over it and never stops inside it, Backspace and Delete take it whole,
a deletion that would cut into it takes all of it, it wraps whole unless it is wider than a row,
and it is drawn in the styles' `atom`. Atoms are the message's text, so `composer_value`,
`composer_set_value`, a paste and undo carry them with nothing else to keep. claude-harness uses
them for the objects picked from its menu
([ATC-191](https://openproject.home.romaine.life/wp/ATC-191)). `composer_clear_atoms` takes them
off.

Text wraps at the places Unicode allows a line break, a word wider than a row is
split, spaces stay at the end of the row they follow, and a character made of
several code points (an emoji with its skin tone) is never split. What is typed or
pasted keeps its line breaks; a tab stays a tab, one character
to the cursor and drawn as four spaces, and other control characters
and the bidirectional controls that reorder text are dropped, so nothing in it
reaches the terminal as a command or changes how the text around it shows.

## Testing

The C suite (pipeline-templates `suites/c`) builds it with ix/builder and runs `test/*.c`, the
Rust's tests carried over one file each, under the sanitizers. By hand, in an
ix/ix checkout (its ix.md, §8.1):

```bash
bootstrap test ix/composer=<this checkout>
```

## Where the C differs from the Rust

- **The atom pattern is PCRE2's,** not Rust's regex: the box takes the pattern's text and compiles
  it (`composer_set_atoms`, which fails on a pattern PCRE2 refuses), where the Rust took a
  compiled `Regex`. It is matched as UTF-8 with Unicode properties (`PCRE2_UTF`, `PCRE2_UCP`), so
  `\w`, `\d`, `\s` and `\b` are Unicode-aware as the Rust's were; syntax only one of the two
  engines has (PCRE2's lookaround and backreferences) is a known difference. A search PCRE2 gives
  up on (its match limit) ends that line's atoms there, where Rust's regex has no such limit.
- **Text that isn't UTF-8** is kept with each byte that starts no valid sequence made U+FFFD, as
  uniseg reads it; the Rust's `&str` could hold only valid UTF-8.
- **Strings come back in a `struct buf` the caller passes** (`composer_value`, `composer_selection`,
  `composer_cut`), put on the end of what it holds.
- **No view as text.** The Rust's `view` wrote the box as a string styled with ANSI escapes, with
  a cell drawn in the styles' `cursor` for the cursor. In the C world only ix/tui writes escape
  codes (kb c-world-strangers-enforced), so the box draws only on a screen (`composer_draw`, whose
  cursor is the screen's own), and `Styles::cursor` goes with `view`. claude-harness, the one caller
  of `view` (its `composer_rows`), draws through `composer_draw` on ix/tui in its port (ORD-171).

## Licence

MIT (`LICENSE`).
