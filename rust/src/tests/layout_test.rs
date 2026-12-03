//! layout_test.go, carried over.

use tcell_types::{Key, ModMask, Style};

use super::*;
use crate::NEW_LINE;

type Change = fn(&mut MessageBox);

/// Lays the box out before each change, so the kept layout is the old one, and checks
/// it after against a box built new in the same state, which has nothing kept: a
/// change that left the layout stale shows here.
#[test]
fn the_layout_follows_every_change() {
    let mut b = MessageBox::new(4);
    b.set_width(12);
    b.set_atoms(Some(marked()));
    // Each step: its name, what it does, and whether it changes the text.
    let steps: Vec<(&str, Change, bool)> = vec![
        (
            "type",
            |b| typed(b, "some words that wrap ⟦tmux.window⟧ here"),
            true,
        ),
        (
            "new line",
            |b| {
                b.do_command(NEW_LINE);
            },
            true,
        ),
        ("type again", |b| typed(b, "second line"), true),
        (
            "backspace",
            |b| {
                press(b, Key::BACKSPACE2, NONE);
            },
            true,
        ),
        (
            "delete word back",
            |b| {
                press(b, Key::CTRL_W, NONE);
            },
            true,
        ),
        (
            "backspace joins lines",
            |b| {
                b.set_position(1, 0);
                press(b, Key::BACKSPACE2, NONE);
            },
            true,
        ),
        (
            "delete",
            |b| {
                b.set_position(0, 0);
                press(b, Key::DELETE, NONE);
            },
            true,
        ),
        (
            "delete word forward",
            |b| {
                press(b, Key::DELETE, ModMask::CTRL);
            },
            true,
        ),
        (
            "delete to end",
            |b| {
                b.set_position(0, 6);
                press(b, Key::CTRL_K, NONE);
            },
            true,
        ),
        (
            "delete to start",
            |b| {
                press(b, Key::CTRL_U, NONE);
            },
            true,
        ),
        (
            "paste",
            |b| b.insert("pasted ⟦a.b⟧ text\nover two lines that wrap"),
            true,
        ),
        ("replace", |b| b.replace(0, 0, 3, "⟦tmux.pane⟧"), true),
        (
            "undo",
            |b| {
                b.undo();
            },
            true,
        ),
        (
            "undo again",
            |b| {
                b.undo();
            },
            true,
        ),
        (
            "redo",
            |b| {
                b.redo();
            },
            true,
        ),
        (
            "set width",
            |b| {
                b.set_position(0, 0);
                b.set_width(7);
            },
            false,
        ),
        ("atoms off", |b| b.set_atoms(None), false),
        ("atoms on", |b| b.set_atoms(Some(marked())), false),
        (
            "set value",
            |b| b.set_value("a new ⟦draft.one⟧ brought back\nwith lines"),
            true,
        ),
        ("width again", |b| b.set_width(30), false),
        ("reset", |b| b.reset(), true),
        ("type after reset", |b| typed(b, "x"), true),
    ];
    let st = Styles {
        atom: Style::DEFAULT.bold(true),
        ..Default::default()
    };
    for (name, step, edit) in steps {
        let before = b.view(&st, true); // Lays it out, so a stale layout would be kept.
        let text = b.value();
        step(&mut b);
        assert!(
            !edit || b.value() != text,
            "{name}: changed nothing, so it proves nothing"
        );
        let mut fresh = MessageBox::new(b.max_rows as isize);
        fresh.set_width(b.width as isize);
        fresh.set_atoms(b.atom.clone());
        fresh.set_value(&b.value());
        let (line, pos) = b.position();
        fresh.set_position(line as isize, pos as isize);
        fresh.top = b.top;
        *fresh.layout.borrow_mut() = None; // Laid out from nothing kept.
        let (got, want) = (b.laid(), fresh.laid());
        assert_eq!(
            (&got.rows, &got.atoms),
            (&want.rows, &want.atoms),
            "{name}: laid out"
        );
        assert_eq!(
            (b.rows(), b.height()),
            (fresh.rows(), fresh.height()),
            "{name}: rows, height"
        );
        assert_eq!(b.cursor(), fresh.cursor(), "{name}: cursor");
        let (view, want_view) = (b.view(&st, true), fresh.view(&st, true));
        assert_eq!(view, want_view, "{name}: view");
        assert_ne!(
            view, before,
            "{name}: the view didn't change, so it proves nothing"
        );
    }
}
