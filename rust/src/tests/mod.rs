//! composer's Go tests, carried over one file each, with the helpers they share.

mod atoms_cursor_test;
mod atoms_test;
mod box_test;
mod layout_test;
mod select_test;

use regex::Regex;
use tcell_types::{Key, ModMask};

use crate::{MessageBox, Outcome, Styles};

pub(crate) const NONE: ModMask = ModMask::NONE;
pub(crate) const SHIFT: ModMask = ModMask::SHIFT;

pub(crate) fn typed(b: &mut MessageBox, s: &str) {
    for r in s.chars() {
        assert_eq!(b.key(Key::RUNE, r, NONE), Outcome::Handled, "typing {r:?}");
    }
}

pub(crate) fn press(b: &mut MessageBox, k: Key, m: ModMask) -> Outcome {
    b.key(k, '\0', m)
}

pub(crate) fn box_of(width: isize, rows: isize, text: &str) -> MessageBox {
    let mut b = MessageBox::new(rows);
    b.set_width(width);
    b.set_value(text);
    b
}

pub(crate) fn shown_rows(b: &MessageBox) -> Vec<String> {
    b.laid()
        .rows
        .iter()
        .map(|r| b.paras[r.para][r.start..r.end].to_string())
        .collect()
}

/// atoms_test.go's pattern.
pub(crate) fn marked() -> Regex {
    Regex::new(r"⟦[^⟦⟧\s]+⟧").unwrap()
}

pub(crate) fn atom_box(width: isize, text: &str) -> MessageBox {
    let mut b = box_of(width, 5, text);
    b.set_atoms(Some(marked()));
    b
}

pub(crate) fn want_selection(b: &MessageBox, want: &str) {
    assert_eq!(b.selection(), want, "selection");
    assert_eq!(
        b.selecting(),
        !want.is_empty(),
        "selecting() with selection {want:?}"
    );
}

pub(crate) fn no_styles() -> Styles {
    Styles::default()
}
