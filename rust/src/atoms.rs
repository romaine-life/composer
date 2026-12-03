//! Atoms: stretches of the message kept whole (Go: atoms.go).

use regex::Regex;

use crate::layout::{after, before};
use crate::message::MessageBox;

/// An atom's byte range in its paragraph.
pub(crate) type Span = (usize, usize);

impl MessageBox {
    /// Makes each stretch of the message that `pattern` matches one unit, an atom:
    /// the cursor steps over it whole and never stops inside it, Backspace and
    /// Delete take it whole, a deletion that would cut into it takes all of it, it
    /// wraps to a row of its own rather than split (unless it is wider than a row),
    /// and `draw` and `view` show it in `Styles::atom`. The text stays the message's
    /// own, so `value`, `set_value`, `insert`, undo and a draft carry atoms as text:
    /// whatever matches the pattern is one, however it got there. None makes none.
    ///
    /// The pattern is the app's: at-claude marks the objects picked from its menu
    /// (ATC-191). It should match nothing that typing next to an atom extends, such
    /// as a delimited form. It is Rust's regex, whose `\w`, `\d`, `\s` and `\b` are
    /// Unicode-aware where Go's are ASCII: write `(?-u:\w)` for Go's.
    pub fn set_atoms(&mut self, pattern: Option<Regex>) {
        self.atom = pattern;
        self.atom_gen += 1;
        self.pos = self.snap(&self.paras[self.line], self.pos);
        self.reveal();
    }

    /// Where the atoms are in a paragraph: byte ranges, in order.
    pub(crate) fn atoms_in(&self, p: &str) -> Vec<Span> {
        match &self.atom {
            None => Vec::new(),
            Some(re) => re.find_iter(p).map(|m| (m.start(), m.end())).collect(),
        }
    }

    /// Moves offset i in p back to the start of the atom it falls inside.
    pub(crate) fn snap(&self, p: &str, i: usize) -> usize {
        within(&self.atoms_in(p), i).map_or(i, |(s, _)| s)
    }

    /// Moves offset i in p on to the end of the atom it falls inside.
    pub(crate) fn snap_end(&self, p: &str, i: usize) -> usize {
        within(&self.atoms_in(p), i).map_or(i, |(_, e)| e)
    }

    /// The place a step left of offset i in p reaches: a grapheme back, or the start
    /// of the atom that ends at i.
    pub(crate) fn back(&self, p: &str, i: usize) -> usize {
        self.snap(p, before(p, i))
    }

    /// The place a step right of offset i in p reaches: a grapheme on, or the end of
    /// the atom that starts at i.
    pub(crate) fn forward(&self, p: &str, i: usize) -> usize {
        self.snap_end(p, after(p, i))
    }
}

/// The atom in p that offset i falls strictly inside, if any.
fn within(atoms: &[Span], i: usize) -> Option<Span> {
    atoms.iter().copied().find(|&(s, e)| s < i && i < e)
}

/// The character at offset i is part of an atom.
pub(crate) fn in_atom(atoms: &[Span], i: usize) -> bool {
    atoms.iter().any(|&(s, e)| s <= i && i < e)
}
