//! Drawing the box on a screen or as text, and the mouse's place in it (Go: draw.go).

use std::collections::HashMap;
use std::rc::Rc;

use tcell_types::{AttrMask, Color, Style};
use uniseg::{SHIFT_WIDTH, step_string};

use crate::atoms::in_atom;
use crate::layout::Layout;
use crate::message::MessageBox;

/// How the box draws: the message, the placeholder shown while it is empty, and, in
/// `view`, the cell under the cursor.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct Styles {
    pub text: Style,
    pub placeholder: Style,
    pub cursor: Style,
    /// How an atom (`set_atoms`) is drawn; left unset, as the message is.
    pub atom: Style,
    /// How selected text is drawn; left unset, the message reversed.
    pub selection: Style,
    /// Placeholder text, shown while nothing is typed; "" shows none.
    pub placeholder_text: String,
}

/// What `draw` draws on, as tcell's Screen does.
pub trait Screen {
    fn set_content(&mut self, x: isize, y: isize, primary: char, combining: &[char], style: Style);
    fn show_cursor(&mut self, x: isize, y: isize);
}

/// One grapheme placed in a shown row.
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct Cell {
    pub text: String,
    pub col: usize,
    pub width: usize,
    pub style: Style,
    /// Its byte offset in the text it was placed from.
    pub off: usize,
    /// It is part of an atom.
    pub atom: bool,
}

impl MessageBox {
    /// The rows on screen, each its graphemes within the box's width.
    pub(crate) fn shown(&self, st: &Styles) -> Vec<Vec<Cell>> {
        let h = self.height();
        let mut out = vec![Vec::new(); h];
        if self.empty() {
            out[0] = cells(&st.placeholder_text, self.width, st.placeholder);
            return out;
        }
        let atom = if st.atom == Style::DEFAULT {
            st.text
        } else {
            st.atom
        };
        let sel = if st.selection == Style::DEFAULT {
            st.text.reverse(true)
        } else {
            st.selection
        };
        let l = self.laid();
        for (i, row) in out.iter_mut().enumerate() {
            let r = l.rows[self.top + i];
            *row = self.placed(&l, self.top + i).to_vec();
            let mut end = 0;
            for c in row.iter_mut() {
                c.style = if self.selected_at(r.para, r.start + c.off) {
                    sel
                } else if c.atom {
                    atom
                } else {
                    st.text
                };
                end = c.col + c.width;
            }
            // A selection that runs on past a line of the message shows its line
            // break as a cell, so a selected empty line shows too.
            let last = self.top + i + 1 == l.rows.len() || l.rows[self.top + i + 1].para != r.para;
            if last && end < self.width && self.selected_at(r.para, r.end) {
                row.push(Cell {
                    text: " ".into(),
                    col: end,
                    width: 1,
                    style: sel,
                    off: r.end - r.start,
                    atom: false,
                });
            }
        }
        out
    }

    /// Row i of layout l as cells, unstyled, placed once and kept with the layout.
    fn placed(&self, l: &Layout, i: usize) -> Rc<Vec<Cell>> {
        if let Some(cs) = &l.cells.borrow()[i] {
            return cs.clone();
        }
        let r = l.rows[i];
        let mut cs = cells(
            &self.paras[r.para][r.start..r.end],
            self.width,
            Style::DEFAULT,
        );
        for c in cs.iter_mut() {
            c.atom = in_atom(&l.atoms[r.para], r.start + c.off);
        }
        let cs = Rc::new(cs);
        l.cells.borrow_mut()[i] = Some(cs.clone());
        cs
    }

    /// Draws the box with its top left at x, y, `width` columns wide and `height` rows
    /// tall, and with `focused` puts the terminal's cursor where the box's is.
    pub fn draw(&self, s: &mut dyn Screen, x: isize, y: isize, st: &Styles, focused: bool) {
        for (i, cs) in self.shown(st).iter().enumerate() {
            let y = y + i as isize;
            for c in 0..self.width {
                s.set_content(x + c as isize, y, ' ', &[], st.text);
            }
            for c in cs {
                let r: Vec<char> = c.text.chars().collect();
                s.set_content(x + c.col as isize, y, r[0], &r[1..], c.style);
            }
        }
        if focused {
            let (row, col) = self.cursor();
            s.show_cursor(x + col, y + row);
        }
    }

    /// The box as text for a view built of strings (Bubble Tea's): `height` rows,
    /// each `width` columns, styled with ANSI escapes, selected text in
    /// `Styles::selection`, and with `focused` the cell under the cursor drawn in
    /// `Styles::cursor` while nothing is selected.
    pub fn view(&self, st: &Styles, focused: bool) -> String {
        let (mut crow, mut ccol): (isize, isize) = (-1, -1);
        // While text is selected its edge is the cursor, so no cell of its own is
        // drawn for it beside the selection.
        if focused && !self.selected() {
            (crow, ccol) = self.cursor();
        }
        let mut out = String::new();
        let mut escapes: HashMap<Style, String> = HashMap::new(); // Each style's escape, made once.
        let mut escape = |style: Style| escapes.entry(style).or_insert_with(|| sgr(style)).clone();
        for (i, cs) in self.shown(st).iter().enumerate() {
            let i = i as isize;
            if i > 0 {
                out.push('\n');
            }
            let mut col: isize = 0;
            for c in cs {
                let mut style = c.style;
                if i == crow && c.col as isize == ccol {
                    style = st.cursor;
                }
                out.push_str(&escape(style));
                out.push_str(&c.text);
                col = (c.col + c.width) as isize;
            }
            if i == crow && ccol >= col {
                out.push_str(&escape(st.text));
                out.push_str(&" ".repeat((ccol - col) as usize));
                out.push_str(&escape(st.cursor));
                out.push(' ');
                col = ccol + 1;
            }
            out.push_str(&escape(st.text));
            out.push_str(&" ".repeat((self.width as isize - col).max(0) as usize));
            out.push_str("\x1b[0m");
        }
        out
    }

    /// Puts the cursor at a cell of the box as shown, x and y from its top left,
    /// selecting nothing; `drag` from there selects.
    pub fn click(&mut self, x: isize, y: isize) {
        self.selecting = false;
        self.place(x, y);
    }

    /// Puts the cursor at a cell of the box as shown.
    pub(crate) fn place(&mut self, x: isize, y: isize) {
        let l = self.laid();
        let i = (self.top as isize + y)
            .max(0)
            .min(l.rows.len() as isize - 1) as usize;
        self.line = l.rows[i].para;
        self.pos = self.at(&l.rows, i, x.max(0));
        self.moved();
    }
}

/// s's graphemes placed from column 0, up to w columns.
fn cells(s: &str, w: usize, style: Style) -> Vec<Cell> {
    let mut out = Vec::new();
    let (mut col, mut off, mut state, mut s) = (0, 0, -1, s);
    while !s.is_empty() {
        let (g, rest, boundaries, st) = step_string(s, state);
        let gw = (boundaries >> SHIFT_WIDTH) as usize;
        s = rest;
        state = st;
        let at = off;
        off += g.len();
        if gw == 0 {
            continue;
        }
        if col + gw > w {
            break;
        }
        out.push(Cell {
            text: g.to_string(),
            col,
            width: gw,
            style,
            off: at,
            atom: false,
        });
        col += gw;
    }
    out
}

/// The ANSI escape that starts drawing in style.
fn sgr(style: Style) -> String {
    let (fg, bg, attrs) = style.decompose();
    let mut codes = vec!["0".to_string()];
    for (mask, code) in [
        (AttrMask::BOLD, "1"),
        (AttrMask::DIM, "2"),
        (AttrMask::ITALIC, "3"),
        (AttrMask::UNDERLINE, "4"),
        (AttrMask::BLINK, "5"),
        (AttrMask::REVERSE, "7"),
        (AttrMask::STRIKE_THROUGH, "9"),
    ] {
        if attrs.has(mask) {
            codes.push(code.into());
        }
    }
    codes.extend(color(fg, 30));
    codes.extend(color(bg, 40));
    format!("\x1b[{}m", codes.join(";"))
}

/// The SGR codes for a colour, base 30 for the foreground and 40 for the background;
/// none for the terminal's default.
fn color(c: Color, base: i64) -> Vec<String> {
    if c == Color::DEFAULT || !c.valid() {
        return Vec::new();
    }
    if c.is_rgb() {
        let (r, g, b) = c.rgb_components();
        return vec![
            (base + 8).to_string(),
            "2".into(),
            r.to_string(),
            g.to_string(),
            b.to_string(),
        ];
    }
    let n = c.0.wrapping_sub(Color::VALID.0) as i64;
    if n < 8 {
        return vec![(base + n).to_string()];
    }
    if n < 16 {
        return vec![(base + 60 + n - 8).to_string()];
    }
    vec![(base + 8).to_string(), "5".into(), n.to_string()]
}
