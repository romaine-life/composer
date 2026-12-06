# composer

> A library of [ordos](https://forgejo.romaine.life/ordos/ordos): ordos is its first consumer,
> and what ordos needs decides a change here. Repositories outside ordos use it too, from
> `forgejo.romaine.life/ordos/composer`; what they need comes second.

The message box shared by Nelson's terminal apps, gvoice-tui and at-claude: one place
for the text, the cursor, wrapping and every editing key, so a change to how typing
works reaches both. Work package:
[APPS-67](https://openproject.home.romaine.life/wp/APPS-67).

It is a Rust library with no terminal of its own, like fzt: an app passes it keys and
pastes, and draws it where it wants.

## Keys

| Key | Does |
| --- | --- |
| Enter | Returns `Send`; the app sends `Value()` and resets the box |
| Shift+Enter, Alt+Enter, Ctrl+J | New line (at-terminal sends Shift+Enter as Alt+Enter) |
| Left, Right; Ctrl or Alt with them, Alt+B, Alt+F | A character; a word |
| Up, Down | A row, keeping the column; past the first or last row, `Unhandled` |
| Ctrl+Up, Ctrl+Down | The start of this line of the message or the one before; the next |
| Home, End, Ctrl+A, Ctrl+E | The start or end of the row |
| Backspace, Delete, Ctrl+H, Ctrl+D (Shift held too) | A character |
| Ctrl+W, Alt+Backspace, Ctrl+Backspace; Alt+D, Ctrl+Delete | A word back; forward |
| Ctrl+U, Ctrl+K | To the start, or the end, of this line of the message |
| Ctrl+Z, Ctrl+Y | Undo, a typed word at a time; redo |
| Shift with Left, Right, Up, Down, Home or End; with Ctrl+Left, Ctrl+Right, Ctrl+Up, Ctrl+Down | Select as the cursor moves; Shift+Up on the first row selects to the message's start, Shift+Down on the last to its end |
| Ctrl+Shift+Home, Ctrl+Shift+End | Select to the message's start or end |

Every other key comes back `Unhandled` for the app: Esc, Tab, PgUp and PgDn,
Ctrl+Home and Ctrl+End, Ctrl+C, other Alt keys. An app handles its own keys before
giving the rest to the box. `Commands` lists the box's commands with their keys, for
an app's command palette, and `Do` runs one.

## Selecting

A selection runs from where it started to the cursor. Typing, a paste, a new line,
Backspace, Delete and every deleting key replace or take it, as one change that undo
puts back. Left and Right without Shift end it at its start or end; any other move
ends it where the cursor goes. `Draw` and `View` show it in `Styles.Selection` (unset,
the message reversed), and `View` draws no cursor cell while it shows, since its edge
is the cursor.

The mouse is the app's to read: `Click` places the cursor and ends a selection,
`Drag` with the button held selects from the click to a cell (a cell above or below
the box scrolls it a row), and `SelectWord` and `SelectLine` are a double- and a
triple-click, the word (or run of spaces, or atom) and the line of the message under
it. The box has no clipboard: `Selection` is the selected text for the app to copy,
`Cut` takes it out as one change and gives it back, `SelectAll` and
`ClearSelection` set it, and `Selecting` says there is one.

## Using it

```toml
composer = { git = "https://forgejo.romaine.life/ordos/composer", tag = "<this repo's newest tag>" }
```

```rust
let mut message = composer::MessageBox::new(6); // grows to 6 rows, then scrolls
message.set_width(w); // columns it takes; text wraps one short, for the cursor
match message.key(key, ch, mods) {
    composer::Outcome::Send => send(message.value()),
    composer::Outcome::Unhandled => { /* the app's own key */ }
    composer::Outcome::Handled => {}
}
message.insert(&pasted); // a paste, or text a command puts in, as one change
message.draw(&mut screen, x, y, &styles, true); // on a screen, its cursor shown
let view = message.view(&styles, true); // or as text
```

`height` is the rows it takes, `top` the message's first row shown, `cursor` where
its cursor is within them, `click` places the cursor at a cell, `position` and
`set_position` give and set it as a line of the message and an offset, `paragraph` is
the cursor's line, `replace` puts text in place of part of a line as one change, and
`set_value` and `value` keep a draft.

`set_atoms(pattern)` makes each stretch of text the pattern matches an atom, one unit:
the cursor steps over it and never stops inside it, Backspace and Delete take it
whole, a deletion that would cut into it takes all of it, it wraps whole unless it is
wider than a row, and it is drawn in `Styles`'s `atom`. Atoms are the message's text, so
`value`, `set_value`, a paste and undo carry them with nothing else to keep. at-claude
uses them for the objects picked from its menu
([ATC-191](https://openproject.home.romaine.life/wp/ATC-191)).

Text wraps at the places Unicode allows a line break, a word wider than a row is
split, spaces stay at the end of the row they follow, and a character made of
several code points (an emoji with its skin tone) is never split. What is typed or
pasted keeps its line breaks; a tab becomes four spaces, and other control characters
and the bidirectional controls that reorder text are dropped, so nothing in it
reaches the terminal as a command or changes how the text around it shows.

## Testing

```bash
cargo test
```

The Go package's tests are carried over in `rust/src/tests/`.

## Shipping

A library: the `release-module` topic tags each merge that changes the code, and a user takes
the crate by that tag.

## The conversion from Go

`rust/` is composer converted from Go (ATT-95, part of ATT-52, the conversion of the house's
Go to Rust), one file per Go file, with the same behaviour. The Go package went with
[ORD-50](https://openproject.home.romaine.life/wp/ORD-50), once no Go program imported it;
v0.1.8 is the last tag with it. `MessageBox` is Go's `Box` (a Rust `Box` would hide
the standard one) and `Outcome` its `Result`; keys, modifiers and styles are tcell's,
from [tcell-types](https://forgejo.romaine.life/ordos/tcell-types); widths and line
breaks come from the [uniseg](https://forgejo.romaine.life/ordos/uniseg) crate.

Where it differs from the Go, by design: `replace` given an offset inside a character takes
it back to the character's start (Go cuts the character's bytes, which a Rust string can't
hold), and the atom pattern is Rust's regex, whose `\w`, `\d`, `\s` and `\b` are
Unicode-aware where Go's are ASCII (at-claude's pattern uses none of them).

`compare/` drives the Go package at v0.1.8 through generated sessions and records every
answer and the whole drawn screen after each step; `rust/tests/compare.rs` replays them
through the crate when `COMPOSER_COMPARE` names a recording:

```bash
cd compare && go run . -n 1000 -out /tmp/cases.jsonl
COMPOSER_COMPARE=/tmp/cases.jsonl cargo test --test compare -- --nocapture
```

`go.mod` there builds composer with the uniseg composer pins (3a370411ca06), what
at-claude and gvoice-tui ran, which the Rust crate's uniseg v0.1.1 ports; `go run . -diff
a b` counts the steps two recordings differ.
