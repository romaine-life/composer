//! Keys and the moves and deletions they make (Go: keys.go).

use tcell_types::{Key, ModMask};

use crate::commands::{NEW_LINE, NEXT_PARAGRAPH, PREVIOUS_PARAGRAPH, REDO, UNDO};
use crate::layout::{after, before};
use crate::message::{MessageBox, Outcome, kept};

impl MessageBox {
    /// Takes a key as tcell reports it. Enter sends. Shift+Enter, Alt+Enter and
    /// Ctrl+J start a new line; Windows Terminal, as at-terminal sets it up, sends
    /// Shift+Enter as Alt+Enter. Keys the box doesn't use (Esc, Tab, PgUp, Ctrl+C, Up
    /// on the first row, and so on) come back Unhandled for the app.
    pub fn key(&mut self, k: Key, r: char, m: ModMask) -> Outcome {
        let word = m.has(ModMask::CTRL | ModMask::ALT);
        let shift = m.has(ModMask::SHIFT);
        match k {
            Key::RUNE => return self.rune_key(r, m),
            Key::ENTER => {
                if m.has(ModMask::SHIFT | ModMask::ALT) {
                    return self.run(NEW_LINE);
                }
                return Outcome::Send;
            }
            Key::CTRL_J => return self.run(NEW_LINE),
            Key::BACKSPACE | Key::BACKSPACE2 => {
                if m.has(ModMask::ALT) || (k == Key::BACKSPACE2 && m.has(ModMask::CTRL)) {
                    self.delete_word_back();
                } else {
                    self.delete_back();
                }
            }
            Key::CTRL_W => self.delete_word_back(),
            Key::DELETE => {
                if word {
                    self.delete_word_forward();
                } else {
                    self.delete_forward();
                }
            }
            Key::CTRL_D => self.delete_forward(),
            Key::CTRL_K => self.delete_to_end(),
            Key::CTRL_U => self.delete_to_start(),
            Key::LEFT => {
                if shift && word {
                    self.extend(Self::word_left);
                } else if shift {
                    self.extend(Self::left);
                } else if self.collapse(false) {
                } else if word {
                    self.word_left();
                } else {
                    self.left();
                }
            }
            Key::RIGHT => {
                if shift && word {
                    self.extend(Self::word_right);
                } else if shift {
                    self.extend(Self::right);
                } else if self.collapse(true) {
                } else if word {
                    self.word_right();
                } else {
                    self.right();
                }
            }
            Key::UP | Key::DOWN => {
                let d: isize = if k == Key::UP { -1 } else { 1 };
                let ctrl = m.has(ModMask::CTRL);
                if shift && ctrl && d < 0 {
                    self.extend(Self::previous_paragraph);
                } else if shift && ctrl {
                    self.extend(Self::next_paragraph);
                } else if shift {
                    self.extend_vertical(d);
                } else if ctrl && d < 0 {
                    self.selecting = false;
                    return self.run(PREVIOUS_PARAGRAPH);
                } else if ctrl {
                    self.selecting = false;
                    return self.run(NEXT_PARAGRAPH);
                } else {
                    self.selecting = false;
                    return self.vertical(d);
                }
            }
            Key::HOME | Key::CTRL_A => {
                let ctrl = m.has(ModMask::CTRL);
                if k == Key::HOME && ctrl && shift {
                    self.extend(Self::message_start);
                } else if k == Key::HOME && ctrl {
                    return Outcome::Unhandled;
                } else if k == Key::HOME && shift {
                    self.extend(Self::row_start);
                } else {
                    self.selecting = false;
                    self.row_start();
                }
            }
            Key::END | Key::CTRL_E => {
                let ctrl = m.has(ModMask::CTRL);
                if k == Key::END && ctrl && shift {
                    self.extend(Self::message_end);
                } else if k == Key::END && ctrl {
                    return Outcome::Unhandled;
                } else if k == Key::END && shift {
                    self.extend(Self::row_end);
                } else {
                    self.selecting = false;
                    self.row_end();
                }
            }
            Key::CTRL_Z => return self.run(UNDO),
            Key::CTRL_Y => return self.run(REDO),
            _ => return Outcome::Unhandled,
        }
        Outcome::Handled
    }

    /// Types a character, or with Alt runs the word keys a terminal sends for Alt+B,
    /// Alt+F and Alt+D.
    fn rune_key(&mut self, r: char, m: ModMask) -> Outcome {
        if m.has(ModMask::ALT) {
            if r == 'b' || r == 'f' {
                self.selecting = false;
            }
            match r {
                'b' => self.word_left(),
                'f' => self.word_right(),
                'd' => self.delete_word_forward(),
                _ => return Outcome::Unhandled,
            }
            return Outcome::Handled;
        }
        if m.has(ModMask::CTRL) || !kept(r) {
            return Outcome::Unhandled;
        }
        let mut buf = [0u8; 4];
        let s: &str = r.encode_utf8(&mut buf);
        if self.replace_selection() {
            // What is typed in place of a selection is one change with it, and more
            // typing joins it.
            self.insert_clean(s);
            self.typing = true;
            self.last_typed = r;
            return Outcome::Handled;
        }
        self.save(true, r);
        self.insert_clean(s);
        Outcome::Handled
    }

    pub(crate) fn left(&mut self) {
        if self.pos > 0 {
            self.pos = self.back(&self.paras[self.line], self.pos);
        } else if self.line > 0 {
            self.line -= 1;
            self.pos = self.paras[self.line].len();
        }
        self.moved();
    }

    pub(crate) fn right(&mut self) {
        if self.pos < self.paras[self.line].len() {
            self.pos = self.forward(&self.paras[self.line], self.pos);
        } else if self.line < self.paras.len() - 1 {
            self.line += 1;
            self.pos = 0;
        }
        self.moved();
    }

    pub(crate) fn word_left(&mut self) {
        if self.pos == 0 {
            self.left();
            return;
        }
        let p = &self.paras[self.line];
        self.pos = self.snap(p, word_start(p, self.pos));
        self.moved();
    }

    pub(crate) fn word_right(&mut self) {
        if self.pos == self.paras[self.line].len() {
            self.right();
            return;
        }
        let p = &self.paras[self.line];
        self.pos = self.snap_end(p, word_end(p, self.pos));
        self.moved();
    }

    fn delete_back(&mut self) {
        if self.replace_selection() {
            return;
        }
        if self.pos > 0 {
            self.save(false, '\0');
            let from = before(&self.paras[self.line], self.pos);
            self.remove(self.line, from, self.line, self.pos);
        } else if self.line > 0 {
            self.save(false, '\0');
            let end = self.paras[self.line - 1].len();
            self.remove(self.line - 1, end, self.line, 0);
        }
    }

    fn delete_forward(&mut self) {
        if self.replace_selection() {
            return;
        }
        if self.pos < self.paras[self.line].len() {
            self.save(false, '\0');
            let to = after(&self.paras[self.line], self.pos);
            self.remove(self.line, self.pos, self.line, to);
        } else if self.line < self.paras.len() - 1 {
            self.save(false, '\0');
            self.remove(self.line, self.pos, self.line + 1, 0);
        }
    }

    fn delete_word_back(&mut self) {
        if self.replace_selection() {
            return;
        }
        if self.pos == 0 {
            self.delete_back();
            return;
        }
        self.save(false, '\0');
        let from = word_start(&self.paras[self.line], self.pos);
        self.remove(self.line, from, self.line, self.pos);
    }

    fn delete_word_forward(&mut self) {
        if self.replace_selection() {
            return;
        }
        if self.pos == self.paras[self.line].len() {
            self.delete_forward();
            return;
        }
        self.save(false, '\0');
        let to = word_end(&self.paras[self.line], self.pos);
        self.remove(self.line, self.pos, self.line, to);
    }

    /// Deletes to the end of the cursor's line of the message, or at its end joins
    /// the next line to it.
    fn delete_to_end(&mut self) {
        if self.replace_selection() {
            return;
        }
        if self.pos == self.paras[self.line].len() {
            self.delete_forward();
            return;
        }
        self.save(false, '\0');
        let end = self.paras[self.line].len();
        self.remove(self.line, self.pos, self.line, end);
    }

    /// Deletes from the start of the cursor's line of the message to it.
    fn delete_to_start(&mut self) {
        if self.replace_selection() {
            return;
        }
        if self.pos == 0 {
            return;
        }
        self.save(false, '\0');
        self.remove(self.line, 0, self.line, self.pos);
    }

    /// Moves the selection's end a row up or down; past the first or last row, to
    /// the message's start or end, as a text field's Shift+Up does.
    fn extend_vertical(&mut self, d: isize) {
        self.extend(|b| {
            if b.vertical(d) == Outcome::Unhandled {
                if d < 0 {
                    b.message_start();
                } else {
                    b.message_end();
                }
            }
        });
    }

    /// Moves the cursor a row up or down, aiming for the column it started from
    /// however short the rows between. Past the first or last row it is Unhandled,
    /// for the app to scroll what is above the box.
    pub(crate) fn vertical(&mut self, d: isize) -> Outcome {
        let l = self.laid();
        let rows = &l.rows;
        let i = self.cursor_row(rows) as isize;
        if i + d < 0 || i + d >= rows.len() as isize {
            return Outcome::Unhandled;
        }
        if self.goal < 0 {
            self.goal = self.column(rows[i as usize]) as isize;
        }
        let goal = self.goal;
        let j = (i + d) as usize;
        self.line = rows[j].para;
        self.pos = self.at(rows, j, goal);
        self.typing = false;
        self.reveal();
        self.goal = goal;
        Outcome::Handled
    }

    pub(crate) fn row_start(&mut self) {
        let l = self.laid();
        self.pos = l.rows[self.cursor_row(&l.rows)].start;
        self.moved();
    }

    /// Moves to the end of the cursor's row; on a wrapped row, before its last
    /// character, since its end is where the next row starts.
    pub(crate) fn row_end(&mut self) {
        let l = self.laid();
        let rows = &l.rows;
        let i = self.cursor_row(rows);
        self.pos = self.at(rows, i, self.width as isize);
        if i + 1 == rows.len() || rows[i + 1].para != rows[i].para {
            self.pos = rows[i].end;
        }
        self.moved();
    }

    pub(crate) fn next_paragraph(&mut self) {
        if self.line < self.paras.len() - 1 {
            self.line += 1;
            self.pos = 0;
        } else {
            self.pos = self.paras[self.line].len();
        }
        self.moved();
    }

    pub(crate) fn previous_paragraph(&mut self) {
        if self.pos == 0 && self.line > 0 {
            self.line -= 1;
        }
        self.pos = 0;
        self.moved();
    }
}

/// The start of the word at or before offset i in s, past any spaces before i.
pub(crate) fn word_start(s: &str, mut i: usize) -> usize {
    while i > 0 {
        if !last_char(&s[..i]).is_whitespace() {
            break;
        }
        i = before(s, i);
    }
    while i > 0 {
        if last_char(&s[..i]).is_whitespace() {
            break;
        }
        i = before(s, i);
    }
    i
}

/// The end of the word at or after offset i in s, past any spaces after i.
pub(crate) fn word_end(s: &str, mut i: usize) -> usize {
    while i < s.len() {
        if !first_char(&s[i..]).is_whitespace() {
            break;
        }
        i = after(s, i);
    }
    while i < s.len() {
        if first_char(&s[i..]).is_whitespace() {
            break;
        }
        i = after(s, i);
    }
    i
}

pub(crate) fn first_char(s: &str) -> char {
    s.chars().next().unwrap_or('\u{fffd}')
}

pub(crate) fn last_char(s: &str) -> char {
    s.chars().next_back().unwrap_or('\u{fffd}')
}
