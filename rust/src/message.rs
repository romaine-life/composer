//! The box and its editing (Go: box.go).

use std::cell::RefCell;
use std::rc::Rc;

use regex::Regex;

use crate::layout::{Layout, before};
use crate::select::Place;

/// What a key did (Go: composer.Result).
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum Outcome {
    /// The key isn't the box's, so the app may use it.
    Unhandled,
    /// The box used the key, whether or not anything changed.
    Handled,
    /// Enter. The box keeps the text; the app sends `value` and resets it.
    Send,
}

/// How many changes Undo goes back through.
const UNDO_LIMIT: usize = 100;

/// What a tab becomes, as Bubble Tea's textarea made it.
const TAB_SPACES: &str = "    ";

/// One message being written (Go: composer.Box).
pub struct MessageBox {
    /// The message's lines, which wrap to rows on screen; set only by set_paras.
    pub(crate) paras: Vec<String>,
    /// Counts changes to paras, for the layout to know it is stale.
    pub(crate) text: u64,
    /// The cursor's paragraph.
    pub(crate) line: usize,
    /// The cursor's byte offset in it, always at a grapheme boundary.
    pub(crate) pos: usize,
    /// The column Up and Down aim for, or -1 to take the cursor's.
    pub(crate) goal: isize,

    /// The selection runs from anchor to the cursor while selecting; an anchor at
    /// the cursor selects nothing.
    pub(crate) anchor: Place,
    pub(crate) selecting: bool,

    /// Columns the box takes on screen.
    pub(crate) width: usize,
    /// Rows it grows to before it scrolls.
    pub(crate) max_rows: usize,
    /// The first row shown.
    pub(crate) top: usize,

    pub(crate) undo: Vec<Snapshot>,
    pub(crate) redo: Vec<Snapshot>,
    /// The last change was typed text, which more typing joins.
    pub(crate) typing: bool,
    pub(crate) last_typed: char,

    /// What an atom is (set_atoms), or None for none.
    pub(crate) atom: Option<Regex>,
    /// Counts set_atoms calls, for the layout to know the pattern changed (Go
    /// compares the pattern's pointer).
    pub(crate) atom_gen: u64,

    /// The message as last laid out (laid), or None before the first.
    pub(crate) layout: RefCell<Option<Rc<Layout>>>,
}

#[derive(Clone)]
pub(crate) struct Snapshot {
    paras: Vec<String>,
    line: usize,
    pos: usize,
}

impl MessageBox {
    /// An empty box that grows to `max_rows` rows and then scrolls (Go: New).
    pub fn new(max_rows: isize) -> MessageBox {
        MessageBox {
            paras: vec![String::new()],
            text: 0,
            line: 0,
            pos: 0,
            goal: -1,
            anchor: Place::default(),
            selecting: false,
            width: 2,
            max_rows: max_rows.max(1) as usize,
            top: 0,
            undo: Vec::new(),
            redo: Vec::new(),
            typing: false,
            last_typed: '\0',
            atom: None,
            atom_gen: 0,
            layout: RefCell::new(None),
        }
    }

    /// Sets the columns the box takes on screen. The text wraps one column short of
    /// it, so the cursor has room after a full row.
    pub fn set_width(&mut self, w: isize) {
        let w = w.max(2) as usize;
        if w == self.width {
            return;
        }
        self.width = w;
        self.goal = -1;
        self.reveal();
    }

    /// The columns the box takes on screen.
    pub fn width(&self) -> usize {
        self.width
    }

    /// Sets the rows the box grows to before it scrolls.
    pub fn set_max_rows(&mut self, n: isize) {
        self.max_rows = n.max(1) as usize;
        self.reveal();
    }

    /// The whole message, its lines joined by "\n".
    pub fn value(&self) -> String {
        self.paras.join("\n")
    }

    /// Nothing is typed.
    pub fn empty(&self) -> bool {
        self.paras.len() == 1 && self.paras[0].is_empty()
    }

    /// Replaces the message, the cursor at its end, and starts a fresh undo history:
    /// a draft brought back or a sent message cleared isn't an edit to undo.
    pub fn set_value(&mut self, s: &str) {
        self.set_paras(clean(s).split('\n').map(String::from).collect());
        self.line = self.paras.len() - 1;
        self.pos = self.paras[self.line].len();
        self.goal = -1;
        self.selecting = false;
        self.undo.clear();
        self.redo.clear();
        self.typing = false;
        self.top = 0;
        self.reveal();
    }

    /// Empties the box.
    pub fn reset(&mut self) {
        self.set_value("");
    }

    /// Puts text in at the cursor as one change, as a paste or a picked command does,
    /// in place of the selection when there is one. Line breaks stay; a tab becomes
    /// spaces and other control characters are dropped, so nothing typed or pasted
    /// can reach the terminal as a command.
    pub fn insert(&mut self, s: &str) {
        let s = clean(s);
        if s.is_empty() {
            return;
        }
        if !self.replace_selection() {
            self.save(false, '\0');
        }
        self.insert_clean(&s);
    }

    /// Puts text in place of bytes `start` to `end` of a line of the message, as one
    /// change, with the cursor after it: as an app turns a word typed into what was
    /// picked for it. The range is kept within the line, and an atom it cuts into
    /// goes whole. An offset inside a character is taken back to its start (Go would
    /// cut the character's bytes; a Rust string can't hold the pieces).
    pub fn replace(&mut self, line: isize, start: isize, end: isize, s: &str) {
        let line = line.max(0).min(self.paras.len() as isize - 1) as usize;
        let p = &self.paras[line];
        let start = floor_char(p, start.max(0).min(p.len() as isize) as usize);
        let end = floor_char(p, end.max(start as isize).min(p.len() as isize) as usize);
        // Where the removal starts, an atom it cuts into taken whole, as remove does.
        let start = self.snap(&self.paras[line], start);
        self.selecting = false;
        self.save(false, '\0');
        self.remove(line, start, line, end);
        self.line = line;
        self.pos = start;
        let s = clean(s);
        if !s.is_empty() {
            self.insert_clean(&s);
        }
        self.moved();
    }

    /// The cursor's line of the message and the cursor's byte offset in it, for an
    /// app that inserts with regard to the words around the cursor.
    pub fn paragraph(&self) -> (&str, usize) {
        (&self.paras[self.line], self.pos)
    }

    /// The cursor's line of the message and its byte offset in that line.
    pub fn position(&self) -> (usize, usize) {
        (self.line, self.pos)
    }

    /// Puts the cursor at a line of the message and a byte offset in it, each kept
    /// within the message and the offset moved back to a character's start.
    pub fn set_position(&mut self, line: isize, offset: isize) {
        self.selecting = false;
        self.line = line.max(0).min(self.paras.len() as isize - 1) as usize;
        let p = &self.paras[self.line];
        let mut pos = offset.max(0).min(p.len() as isize) as usize;
        if pos < p.len() {
            pos = before(p, pos + 1);
        }
        self.pos = self.snap(&self.paras[self.line], pos);
        self.moved();
    }

    /// Puts the cursor at the end of the message, selecting nothing.
    pub fn move_to_end(&mut self) {
        self.selecting = false;
        self.message_end();
    }

    pub(crate) fn message_end(&mut self) {
        self.line = self.paras.len() - 1;
        self.pos = self.paras[self.line].len();
        self.moved();
    }

    /// Puts clean text in at the cursor.
    pub(crate) fn insert_clean(&mut self, s: &str) {
        let p = &self.paras[self.line];
        let (head, tail) = (p[..self.pos].to_string(), p[self.pos..].to_string());
        let mut lines: Vec<String> = s.split('\n').map(String::from).collect();
        let last = lines.len() - 1;
        self.pos = lines[last].len();
        if last == 0 {
            self.pos += head.len();
        }
        lines[0].insert_str(0, &head);
        lines[last].push_str(&tail);
        let mut paras = std::mem::take(&mut self.paras);
        paras.splice(self.line..self.line + 1, lines);
        self.set_paras(paras);
        self.line += last;
        self.changed();
    }

    /// Records the message before a change, for Undo. Typed text joins the change
    /// before it, a word at a time: a typed space after a word starts a new one.
    pub(crate) fn save(&mut self, typed: bool, r: char) {
        let join = typed && self.typing && !(r.is_whitespace() && !self.last_typed.is_whitespace());
        self.typing = typed;
        self.last_typed = r;
        if join {
            return;
        }
        self.undo.push(self.snapshot());
        if self.undo.len() > UNDO_LIMIT {
            let extra = self.undo.len() - UNDO_LIMIT;
            self.undo.drain(..extra);
        }
        self.redo.clear();
    }

    fn snapshot(&self) -> Snapshot {
        Snapshot {
            paras: self.paras.clone(),
            line: self.line,
            pos: self.pos,
        }
    }

    fn restore(&mut self, s: Snapshot) {
        self.set_paras(s.paras);
        self.line = s.line;
        self.pos = s.pos;
        self.typing = false;
        self.selecting = false;
        self.changed();
    }

    /// Takes back the last change. It says whether there was one.
    pub fn undo(&mut self) -> bool {
        let Some(s) = self.undo.pop() else {
            return false;
        };
        self.redo.push(self.snapshot());
        self.restore(s);
        true
    }

    /// Puts back what Undo took. It says whether there was anything.
    pub fn redo(&mut self) -> bool {
        let Some(s) = self.redo.pop() else {
            return false;
        };
        self.undo.push(self.snapshot());
        self.restore(s);
        true
    }

    /// Follows an edit: the cursor is never left inside an atom (an edit can make one
    /// around it: typing its opening bracket, joining two lines, an undo to a cursor
    /// saved before the pattern was set), the column Up and Down aim for is the
    /// cursor's again, and the cursor stays in view (CMP-1).
    pub(crate) fn changed(&mut self) {
        self.pos = self.snap(&self.paras[self.line], self.pos);
        self.goal = -1;
        self.reveal();
    }

    /// Follows a cursor move that isn't Up or Down; it ends a run of typing.
    pub(crate) fn moved(&mut self) {
        self.typing = false;
        self.goal = -1;
        self.reveal();
    }

    /// Deletes from paragraph l1 offset p1 to paragraph l2 offset p2, the cursor left
    /// where the deletion started. An atom it would cut into goes whole.
    pub(crate) fn remove(&mut self, l1: usize, p1: usize, l2: usize, p2: usize) {
        let p1 = self.snap(&self.paras[l1], p1);
        let p2 = self.snap_end(&self.paras[l2], p2);
        if l1 == l2 && p1 == p2 {
            return;
        }
        let joined = format!("{}{}", &self.paras[l1][..p1], &self.paras[l2][p2..]);
        let mut paras = std::mem::take(&mut self.paras);
        paras.splice(l1..l2 + 1, [joined]);
        self.set_paras(paras);
        self.line = l1;
        self.pos = p1;
        self.changed();
    }
}

/// Makes text safe to keep and draw: "\r\n" and "\r" become "\n", a tab becomes
/// spaces, and other control characters go.
pub(crate) fn clean(s: &str) -> String {
    let s = s
        .replace("\r\n", "\n")
        .replace('\r', "\n")
        .replace('\t', TAB_SPACES);
    s.chars().filter(|&r| r == '\n' || kept(r)).collect()
}

/// A character may be in a message: not a control character, nor one of the
/// bidirectional controls that would reorder how the text around it is shown.
pub(crate) fn kept(r: char) -> bool {
    !r.is_control()
        && !('\u{202a}'..='\u{202e}').contains(&r)
        && !('\u{2066}'..='\u{2069}').contains(&r)
}

/// The start of the character offset i falls in.
fn floor_char(s: &str, mut i: usize) -> usize {
    while !s.is_char_boundary(i) {
        i -= 1;
    }
    i
}
