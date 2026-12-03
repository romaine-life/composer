//! Selecting text with Shift and the mouse (Go: select.go).

use crate::keys::{first_char, last_char};
use crate::layout::{after, before};
use crate::message::MessageBox;

/// A place in the message: a line of it and a byte offset in that line.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub(crate) struct Place {
    pub line: usize,
    pub pos: usize,
}

impl Place {
    fn before(self, q: Place) -> bool {
        self.line < q.line || (self.line == q.line && self.pos < q.pos)
    }
}

impl MessageBox {
    /// Where the cursor is, as a place.
    fn cursor_place(&self) -> Place {
        Place {
            line: self.line,
            pos: self.pos,
        }
    }

    /// Some text is selected: from the anchor to the cursor, which is the
    /// selection's moving end.
    pub(crate) fn selected(&self) -> bool {
        self.selecting && self.anchor != self.cursor_place()
    }

    /// The selection's start and end, in the message's order.
    fn span(&self) -> (Place, Place) {
        let c = self.cursor_place();
        if c.before(self.anchor) {
            (c, self.anchor)
        } else {
            (self.anchor, c)
        }
    }

    /// Some of the message is selected.
    pub fn selecting(&self) -> bool {
        self.selected()
    }

    /// The selected text, its lines joined by "\n", or "" when nothing is selected.
    pub fn selection(&self) -> String {
        if !self.selected() {
            return String::new();
        }
        let (s, e) = self.span();
        if s.line == e.line {
            return self.paras[s.line][s.pos..e.pos].to_string();
        }
        let mut parts = vec![&self.paras[s.line][s.pos..]];
        parts.extend(self.paras[s.line + 1..e.line].iter().map(String::as_str));
        parts.push(&self.paras[e.line][..e.pos]);
        parts.join("\n")
    }

    /// Leaves the cursor where it is and selects nothing.
    pub fn clear_selection(&mut self) {
        self.selecting = false;
    }

    /// Takes the selected text out of the message as one change and gives it back,
    /// for an app to put on the clipboard; "" when nothing is selected.
    pub fn cut(&mut self) -> String {
        let s = self.selection();
        if !s.is_empty() {
            self.save(false, '\0');
            self.delete_selection();
        }
        s
    }

    /// Selects the whole message, the cursor at its end.
    pub fn select_all(&mut self) {
        self.anchor = Place::default();
        self.selecting = true;
        self.line = self.paras.len() - 1;
        self.pos = self.paras[self.line].len();
        self.moved();
    }

    /// Takes the selected text out, the cursor where it started, with no undo step of
    /// its own: the change it is part of saves one.
    fn delete_selection(&mut self) {
        let (s, e) = self.span();
        self.selecting = false;
        // remove leaves the cursor where the deletion started: at an atom's start when
        // it cut into one, which the selection's own start, an offset into the text
        // before, may be past the end of (CMP-1).
        self.remove(s.line, s.pos, e.line, e.pos);
    }

    /// An edit's first step: with text selected it saves the message for undo and
    /// takes the selection out, saying so, so the edit replaces it rather than
    /// happening beside it.
    pub(crate) fn replace_selection(&mut self) -> bool {
        if !self.selected() {
            self.selecting = false;
            return false;
        }
        self.save(false, '\0');
        self.delete_selection();
        true
    }

    /// Runs a cursor move with Shift held: the selection grows or shrinks from where
    /// it was anchored, starting at the cursor when nothing was selected.
    pub(crate) fn extend(&mut self, mv: impl FnOnce(&mut Self)) {
        if !self.selected() {
            self.anchor = self.cursor_place();
        }
        self.selecting = true;
        mv(self);
    }

    /// Ends a selection as a plain Left or Right does: the cursor goes to the
    /// selection's start or end. It says whether there was one to end.
    pub(crate) fn collapse(&mut self, to_end: bool) -> bool {
        if !self.selected() {
            self.selecting = false;
            return false;
        }
        let (s, e) = self.span();
        let to = if to_end { e } else { s };
        self.selecting = false;
        self.line = to.line;
        self.pos = to.pos;
        self.moved();
        true
    }

    /// Puts the cursor at the message's start.
    pub(crate) fn message_start(&mut self) {
        self.line = 0;
        self.pos = 0;
        self.moved();
    }

    /// Moves the selection's end to a cell of the box as shown, as the mouse does
    /// with its button held after `click`: the selection runs from where it was
    /// clicked. A cell above or below the box scrolls it a row.
    pub fn drag(&mut self, x: isize, y: isize) {
        if !self.selecting {
            self.anchor = self.cursor_place();
            self.selecting = true;
        }
        self.place(x, y);
    }

    /// Selects the word at a cell of the box as shown, as a double-click does; on a
    /// space, the run of spaces. An atom goes whole.
    pub fn select_word(&mut self, x: isize, y: isize) {
        self.click(x, y);
        let p = self.paras[self.line].clone();
        let (mut from, mut to) = (self.pos, self.pos);
        if to == p.len() && to > 0 {
            from = before(&p, to);
        }
        let space = first_char(&p[from..]).is_whitespace();
        let same = |r: char| r.is_whitespace() == space;
        while from > 0 {
            if !same(last_char(&p[..from])) {
                break;
            }
            from = before(&p, from);
        }
        while to < p.len() {
            if !same(first_char(&p[to..])) {
                break;
            }
            to = after(&p, to);
        }
        let (from, to) = (self.snap(&p, from), self.snap_end(&p, to));
        self.select_range(self.line, from, to);
    }

    /// Selects the line of the message at a cell of the box as shown, all of its
    /// rows, as a triple-click does.
    pub fn select_line(&mut self, x: isize, y: isize) {
        self.click(x, y);
        self.select_range(self.line, 0, self.paras[self.line].len());
    }

    fn select_range(&mut self, line: usize, from: usize, to: usize) {
        self.anchor = Place { line, pos: from };
        self.selecting = true;
        self.pos = to;
        self.moved();
    }

    /// The character at offset i of paragraph p is selected.
    pub(crate) fn selected_at(&self, p: usize, i: usize) -> bool {
        if !self.selected() {
            return false;
        }
        let (s, e) = self.span();
        let at = Place { line: p, pos: i };
        !at.before(s) && at.before(e)
    }
}
