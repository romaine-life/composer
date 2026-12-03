//! atoms_test.go, carried over.

use tcell_types::{Key, Style};

use super::*;

#[test]
fn backspace_takes_an_atom_whole() {
    let mut b = atom_box(40, "a ⟦tmux.window⟧");
    press(&mut b, Key::BACKSPACE2, NONE);
    assert_eq!(b.value(), "a ");
    b.undo();
    assert_eq!(b.value(), "a ⟦tmux.window⟧", "undo");
}

#[test]
fn delete_takes_an_atom_whole() {
    let mut b = atom_box(40, "⟦tmux.window⟧ b");
    b.set_position(0, 0);
    press(&mut b, Key::DELETE, NONE);
    assert_eq!(b.value(), " b");
}

#[test]
fn the_cursor_steps_over_an_atom() {
    let mut b = atom_box(40, "a⟦tmux.window⟧b");
    b.set_position(0, 1);
    press(&mut b, Key::RIGHT, NONE);
    assert_eq!(b.position().1, "a⟦tmux.window⟧".len(), "right");
    press(&mut b, Key::LEFT, NONE);
    assert_eq!(b.position().1, 1, "left");
}

#[test]
fn the_cursor_is_never_placed_inside_an_atom() {
    let mut b = atom_box(40, "a ⟦tmux.window⟧");
    b.set_position(0, 6);
    assert_eq!(b.position().1, 2, "set_position: want the atom's start");
    b.click(8, 0);
    assert_eq!(b.position().1, 2, "click: want the atom's start");
    typed(&mut b, "x");
    assert_eq!(b.value(), "a x⟦tmux.window⟧", "typed at the atom");
}

#[test]
fn a_word_deletion_takes_an_atom_whole() {
    let mut b = atom_box(40, "see ⟦at-claude.side-panel⟧");
    press(&mut b, Key::CTRL_W, NONE);
    assert_eq!(b.value(), "see ", "Ctrl+W");
    let mut b = atom_box(40, "see ⟦at-claude.side-panel⟧ now");
    b.set_position(0, "see ".len() as isize);
    press(&mut b, Key::CTRL_K, NONE);
    assert_eq!(b.value(), "see ", "Ctrl+K");
}

#[test]
fn an_atom_wraps_whole() {
    // Without atoms the hyphen is a place to break.
    let b = atom_box(30, "abcdefghij ⟦at-claude.side-panel⟧");
    assert_eq!(b.rows(), 2);
    let second: String = b.shown(&no_styles())[1]
        .iter()
        .map(|c| c.text.as_str())
        .collect();
    assert_eq!(
        second, "⟦at-claude.side-panel⟧",
        "second row, want the atom whole"
    );
}

#[test]
fn an_atom_is_drawn_in_its_style() {
    let b = atom_box(40, "a ⟦x.y⟧ b");
    let st = Styles {
        atom: Style::DEFAULT.reverse(true),
        ..Default::default()
    };
    for c in &b.shown(&st)[0] {
        let atom = c.off >= 2 && c.off < "a ⟦x.y⟧".len();
        assert_eq!(
            c.style == st.atom,
            atom,
            "cell {:?} at {} drawn {:?}",
            c.text,
            c.off,
            c.style
        );
    }
}

#[test]
fn pasted_text_with_an_atom_keeps_it() {
    let mut b = atom_box(40, "");
    b.insert("look at ⟦tmux.pane⟧");
    press(&mut b, Key::BACKSPACE2, NONE);
    assert_eq!(b.value(), "look at ");
}

#[test]
fn without_atoms_nothing_changes() {
    let mut b = box_of(40, 5, "a ⟦tmux.window⟧");
    press(&mut b, Key::BACKSPACE2, NONE);
    assert_eq!(b.value(), "a ⟦tmux.window");
}

#[test]
fn replace_turns_a_word_into_an_atom() {
    let mut b = atom_box(40, "the window is");
    b.set_position(0, "the window".len() as isize);
    b.replace(
        0,
        "the ".len() as isize,
        "the window".len() as isize,
        "⟦tmux.window⟧",
    );
    assert_eq!(b.value(), "the ⟦tmux.window⟧ is");
    assert_eq!(
        b.position().1,
        "the ⟦tmux.window⟧".len(),
        "cursor, want after the atom"
    );
    b.undo();
    assert_eq!(b.value(), "the window is", "one undo");
}

#[test]
fn replace_starting_inside_an_atom_takes_it_whole() {
    let mut b = atom_box(40, "x ⟦tmux.window⟧ z");
    b.replace(
        0,
        "x ⟦tmux".len() as isize,
        "x ⟦tmux.window⟧".len() as isize,
        "y",
    );
    assert_eq!(b.value(), "x y z");
    assert_eq!(b.position().1, "x y".len());
}
