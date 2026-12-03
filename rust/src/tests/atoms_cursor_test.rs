//! atoms_cursor_test.go, carried over: each of these left the cursor, or a selection's
//! start, inside an atom, and deleting a selection from there with Ctrl+D panicked
//! (CMP-1).

use tcell_types::{Key, ModMask};

use super::*;

fn assert_not_in_atom(b: &MessageBox) {
    let (p, at) = b.paragraph();
    for (s, e) in b.atoms_in(p) {
        assert!(
            !(s < at && at < e),
            "cursor at {at}, inside the atom {:?}",
            &p[s..e]
        );
    }
}

/// Undo puts back a cursor saved before the pattern made an atom around it.
#[test]
fn undo_then_deleting_a_selection_from_inside_an_atom() {
    let mut b = box_of(40, 5, "⟦tmux.window⟧ x");
    b.set_position(0, "⟦tm".len() as isize); // No atoms yet, so the cursor may be here.
    typed(&mut b, "y");
    b.set_atoms(Some(marked()));
    b.undo();
    assert_not_in_atom(&b);
    press(&mut b, Key::END, ModMask::SHIFT);
    press(&mut b, Key::CTRL_D, ModMask::CTRL);
    assert_eq!(b.value(), "", "want the atom and the rest gone");
    b.cursor();
}

/// Typing the opening bracket makes an atom around the cursor.
#[test]
fn typing_that_makes_an_atom_around_the_cursor() {
    let mut b = atom_box(40, "tmux.window⟧ x");
    b.set_position(0, 0);
    typed(&mut b, "⟦");
    assert_not_in_atom(&b);
    press(&mut b, Key::END, ModMask::SHIFT);
    press(&mut b, Key::CTRL_D, ModMask::CTRL);
    b.cursor();
}

/// Joining two lines makes an atom across the join, around the cursor.
#[test]
fn joining_lines_that_makes_an_atom_around_the_cursor() {
    let mut b = atom_box(40, "⟦tmux\n.window⟧ x");
    b.set_position(1, 0);
    press(&mut b, Key::BACKSPACE2, NONE);
    assert_not_in_atom(&b);
    press(&mut b, Key::END, ModMask::SHIFT);
    press(&mut b, Key::CTRL_D, ModMask::CTRL);
    b.cursor();
}

/// A selection made before the pattern is set can start inside an atom: set_atoms
/// moves the cursor out of one, not the selection's other end.
#[test]
fn deleting_a_selection_anchored_inside_an_atom() {
    let mut b = box_of(40, 5, "⟦tmux.window⟧ x");
    b.set_position(0, "⟦tm".len() as isize);
    press(&mut b, Key::END, ModMask::SHIFT);
    b.set_atoms(Some(marked()));
    press(&mut b, Key::CTRL_D, ModMask::CTRL);
    assert_eq!(b.value(), "", "want the atom and the rest gone");
    assert_eq!(b.position(), (0, 0));
    b.cursor();
}
