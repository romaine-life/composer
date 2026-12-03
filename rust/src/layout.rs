//! Wrapping the message into rows, and where the cursor is in them (Go: layout.go).

use std::cell::RefCell;
use std::rc::Rc;

use uniseg::{LINE_CAN_BREAK, MASK_LINE, SHIFT_WIDTH, step_string, string_width};

use crate::atoms::Span;
use crate::draw::Cell;
use crate::keys::first_char;
use crate::message::MessageBox;

/// One screen row of the message: bytes start to end of a paragraph.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) struct Row {
    pub para: usize,
    pub start: usize,
    pub end: usize,
}

/// The message laid out, its rows and the cells they are drawn in: what depends only
/// on its text, the box's width and what an atom is. It is kept until one of those
/// changes, since an app asks for the box's height and cursor many times a frame and
/// wrapping a long message is the slow part.
pub(crate) struct Layout {
    /// The text it was laid out from, as set_paras counts.
    text: u64,
    /// The box's width it was laid out at.
    width: usize,
    /// The atom pattern it was laid out with, as set_atoms counts.
    atom: u64,
    pub rows: Vec<Row>,
    /// Each paragraph's atoms (atoms_in).
    pub atoms: Vec<Vec<Span>>,
    /// Each row's cells (placed), filled as rows are first shown.
    pub cells: RefCell<Vec<Option<Rc<Vec<Cell>>>>>,
}

impl MessageBox {
    /// The columns text wraps to: one short of the box, so the cursor has a cell
    /// after a full row.
    pub(crate) fn text_width(&self) -> usize {
        self.width.saturating_sub(1).max(1)
    }

    /// Replaces the message's lines. Every change to the text goes through it, so the
    /// layout knows the text is new.
    pub(crate) fn set_paras(&mut self, paras: Vec<String>) {
        self.paras = paras;
        self.text += 1;
    }

    /// The message laid out as it is now: the kept layout, or a new one when the
    /// text, the width or the atom pattern has changed since.
    pub(crate) fn laid(&self) -> Rc<Layout> {
        if let Some(l) = &*self.layout.borrow()
            && l.text == self.text
            && l.width == self.width
            && l.atom == self.atom_gen
        {
            return l.clone();
        }
        let mut rows = Vec::new();
        let mut atoms = Vec::with_capacity(self.paras.len());
        for (i, p) in self.paras.iter().enumerate() {
            let a = self.atoms_in(p);
            for (start, end) in wrap(p, self.text_width(), &a) {
                rows.push(Row {
                    para: i,
                    start,
                    end,
                });
            }
            atoms.push(a);
        }
        let l = Rc::new(Layout {
            text: self.text,
            width: self.width,
            atom: self.atom_gen,
            cells: RefCell::new(vec![None; rows.len()]),
            rows,
            atoms,
        });
        *self.layout.borrow_mut() = Some(l.clone());
        l
    }

    /// The index of the row the cursor is on. An offset at the end of a wrapped row
    /// is the start of the next one.
    pub(crate) fn cursor_row(&self, rows: &[Row]) -> usize {
        for (i, r) in rows.iter().enumerate() {
            if r.para != self.line {
                continue;
            }
            let last = i + 1 == rows.len() || rows[i + 1].para != r.para;
            if self.pos >= r.start && (self.pos < r.end || last) {
                return i;
            }
        }
        0
    }

    /// The cursor's column within its row, no further right than the cell kept for
    /// it.
    pub(crate) fn column(&self, r: Row) -> usize {
        string_width(&self.paras[r.para][r.start..self.pos]).min(self.text_width())
    }

    /// The offset in row i nearest column col without passing it. Only a paragraph's
    /// last row can put the cursor at its end; elsewhere that is the next row's
    /// start.
    pub(crate) fn at(&self, rows: &[Row], i: usize, col: isize) -> usize {
        let r = rows[i];
        let p = &self.paras[r.para];
        let last = i + 1 == rows.len() || rows[i + 1].para != r.para;
        let mut best = r.start;
        let mut c: isize = 0;
        let (mut state, mut rest, mut off) = (-1, &p[r.start..r.end], r.start);
        while !rest.is_empty() {
            let (g, next, boundaries, st) = step_string(rest, state);
            c += (boundaries >> SHIFT_WIDTH) as isize;
            off += g.len();
            if c > col || (off == r.end && !last) {
                break;
            }
            best = off;
            rest = next;
            state = st;
        }
        self.snap(p, best)
    }

    /// How many rows the whole message wraps to.
    pub fn rows(&self) -> usize {
        self.laid().rows.len()
    }

    /// How many rows the box takes on screen: its rows, up to its maximum.
    pub fn height(&self) -> usize {
        self.rows().min(self.max_rows)
    }

    /// The row of the message shown first, 0 until the message outgrows the box and
    /// scrolls.
    pub fn top(&self) -> usize {
        self.top
    }

    /// Where the cursor is within the box as shown: its row from the box's top and
    /// its column.
    pub fn cursor(&self) -> (isize, isize) {
        let l = self.laid();
        let i = self.cursor_row(&l.rows);
        (
            i as isize - self.top as isize,
            self.column(l.rows[i]) as isize,
        )
    }

    /// Scrolls so the cursor's row is shown, and no further than the last row.
    pub(crate) fn reveal(&mut self) {
        let l = self.laid();
        let n = l.rows.len() as isize;
        let h = n.min(self.max_rows as isize);
        let i = self.cursor_row(&l.rows) as isize;
        let mut top = (self.top as isize).min(i);
        top = top.max(i - h + 1);
        top = top.min(n - h).max(0);
        self.top = top as usize;
    }
}

/// Breaks a paragraph into rows no wider than w columns, at the places Unicode allows
/// a line break (after a word's trailing spaces), and inside a word only when the
/// word alone is wider than a row. Spaces never start a row: they stay at the end of
/// the one they follow, past its edge if they must, as a word processor keeps them. A
/// grapheme (an emoji with its skin tone, a letter with its accents) is never split,
/// nor an atom (atoms, its byte ranges in p) unless it alone is wider than a row.
pub(crate) fn wrap(p: &str, w: usize, atoms: &[Span]) -> Vec<(usize, usize)> {
    let mut rows = Vec::new();
    let (mut start, mut col) = (0usize, 0usize);
    // The last break opportunity in this row, and its column.
    let (mut brk, mut brk_col): (Option<usize>, usize) = (None, 0);
    let (mut state, mut rest, mut off) = (-1, p, 0usize);
    let mut a = 0; // The first atom not yet behind off: off only grows.
    while !rest.is_empty() {
        let (g, next, boundaries, st) = step_string(rest, state);
        let gw = (boundaries >> SHIFT_WIDTH) as usize;
        let r = first_char(g);
        while col + gw > w && !r.is_whitespace() && off > start {
            match brk {
                Some(b) if b > start => {
                    rows.push((start, b));
                    start = b;
                    col -= brk_col;
                }
                _ => {
                    rows.push((start, off));
                    start = off;
                    col = 0;
                }
            }
            brk = None;
        }
        col += gw;
        off += g.len();
        while a < atoms.len() && atoms[a].1 <= off {
            a += 1;
        }
        let inside = a < atoms.len() && atoms[a].0 < off;
        if !inside && boundaries & MASK_LINE == LINE_CAN_BREAK {
            brk = Some(off);
            brk_col = col;
        }
        rest = next;
        state = st;
    }
    rows.push((start, p.len()));
    rows
}

/// The offsets in s where a grapheme starts, and s's length.
fn graphemes(s: &str) -> Vec<usize> {
    let mut offs = vec![0];
    let (mut state, mut rest, mut off) = (-1, s, 0);
    while !rest.is_empty() {
        let (g, next, _, st) = step_string(rest, state);
        off += g.len();
        offs.push(off);
        rest = next;
        state = st;
    }
    offs
}

/// The grapheme boundary before offset i in s.
pub(crate) fn before(s: &str, i: usize) -> usize {
    let offs = graphemes(s);
    let k = offs.partition_point(|&o| o < i);
    offs[k.saturating_sub(1)]
}

/// The grapheme boundary after offset i in s.
pub(crate) fn after(s: &str, i: usize) -> usize {
    let offs = graphemes(s);
    let k = offs.partition_point(|&o| o < i + 1);
    offs[k.min(offs.len() - 1)]
}
