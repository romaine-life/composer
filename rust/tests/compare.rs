//! The crate against composer's Go, step for step and screen for screen: replays the
//! sessions compare/main.go recorded (each a box, its styles and a run of steps) and
//! checks every answer, every cell Draw leaves with its style, the cursor it shows and
//! View's text against Go's. It runs when COMPOSER_COMPARE names a recording:
//!
//!     cd compare && go run . -n 1000 -out <file>
//!     COMPOSER_COMPARE=<file> cargo test --test compare -- --nocapture

use std::collections::HashMap;

use composer::{MessageBox, Outcome, Screen, Styles};
use regex::Regex;
use serde::Deserialize;
use tcell_types::{AttrMask, Color, Key, ModMask, Style};

#[derive(Deserialize)]
struct Session {
    seed: u64,
    max_rows: isize,
    width: isize,
    atoms: bool,
    styles: [[u64; 3]; 5],
    placeholder: String,
    x: isize,
    y: isize,
    steps: Vec<Step>,
}

#[derive(Deserialize)]
struct Step {
    op: String,
    #[serde(default)]
    k: i16,
    #[serde(default)]
    r: u32,
    #[serde(default)]
    m: i16,
    #[serde(default)]
    t: String,
    #[serde(default)]
    n: Vec<isize>,
    #[serde(default)]
    f: bool,
    out: Out,
}

#[derive(Deserialize, Debug, Default, PartialEq)]
struct Out {
    res: String,
    value: String,
    line: usize,
    pos: usize,
    top: usize,
    height: usize,
    rows: usize,
    crow: isize,
    ccol: isize,
    selecting: bool,
    selection: String,
    empty: bool,
    width: usize,
    screen: Vec<String>,
    show_x: isize,
    show_y: isize,
    view: String,
}

/// Records what draw leaves in each cell, as the Go recorder's screen does.
struct Recorder {
    cells: HashMap<(isize, isize), String>,
    show: (isize, isize),
}

impl Screen for Recorder {
    fn set_content(&mut self, x: isize, y: isize, primary: char, combining: &[char], style: Style) {
        let (fg, bg, attrs) = style.decompose();
        let text: String = std::iter::once(primary)
            .chain(combining.iter().copied())
            .collect();
        self.cells
            .insert((x, y), format!("{text}\x1f{}/{}/{}", fg.0, bg.0, attrs.0));
    }

    fn show_cursor(&mut self, x: isize, y: isize) {
        self.show = (x, y);
    }
}

fn record(b: &MessageBox, st: &Styles, x: isize, y: isize, focus: bool, res: String) -> Out {
    let (line, pos) = b.position();
    let (crow, ccol) = b.cursor();
    let mut s = Recorder {
        cells: HashMap::new(),
        show: (-99, -99),
    };
    b.draw(&mut s, x, y, st, true);
    let mut rows = Vec::new();
    for r in 0..b.height() as isize {
        let mut cs = Vec::new();
        for c in 0..b.width() as isize {
            cs.push(s.cells.remove(&(x + c, y + r)).unwrap_or_default());
        }
        rows.push(cs.join("\x1e"));
    }
    if !s.cells.is_empty() {
        rows.push(format!("outside the box: {:?}", s.cells));
    }
    Out {
        res,
        value: b.value(),
        line,
        pos,
        top: b.top(),
        height: b.height(),
        rows: b.rows(),
        crow,
        ccol,
        selecting: b.selecting(),
        selection: b.selection(),
        empty: b.empty(),
        width: b.width(),
        screen: rows,
        show_x: s.show.0,
        show_y: s.show.1,
        view: b.view(st, focus),
    }
}

fn outcome(o: Outcome) -> String {
    match o {
        Outcome::Unhandled => "0",
        Outcome::Handled => "1",
        Outcome::Send => "2",
    }
    .into()
}

#[test]
fn compare_with_go() {
    let Some(path) = std::env::var_os("COMPOSER_COMPARE") else {
        return;
    };
    let marked = Regex::new(r"⟦[a-z0-9-]+(?:\.[a-z0-9-]+)+⟧").unwrap();
    let text = std::fs::read_to_string(path).unwrap();
    let (mut sessions, mut steps, mut cells, mut panics) = (0, 0, 0, 0);
    std::panic::set_hook(Box::new(|_| {})); // A panic Go shares is an answer, not noise.
    let mut fails = Vec::new();
    for line in text.lines() {
        let ss: Session = serde_json::from_str(line).unwrap();
        sessions += 1;
        let style = |i: usize| {
            let [fg, bg, a] = ss.styles[i];
            Style::DEFAULT
                .foreground(Color(fg))
                .background(Color(bg))
                .attributes(AttrMask(a as u32))
        };
        let st = Styles {
            text: style(0),
            placeholder: style(1),
            cursor: style(2),
            atom: style(3),
            selection: style(4),
            placeholder_text: ss.placeholder.clone(),
        };
        let mut b = MessageBox::new(ss.max_rows);
        b.set_width(ss.width);
        if ss.atoms {
            b.set_atoms(Some(marked.clone()));
        }
        for (j, s) in ss.steps.iter().enumerate() {
            let n = &s.n;
            // A step that panics in Go (a bug there) must panic here too.
            let got = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
                let res = match s.op.as_str() {
                    "key" => outcome(b.key(Key(s.k), char::from_u32(s.r).unwrap(), ModMask(s.m))),
                    "insert" => {
                        b.insert(&s.t);
                        String::new()
                    }
                    "set_value" => {
                        b.set_value(&s.t);
                        String::new()
                    }
                    "replace" => {
                        b.replace(n[0], n[1], n[2], &s.t);
                        String::new()
                    }
                    "set_position" => {
                        b.set_position(n[0], n[1]);
                        String::new()
                    }
                    "set_width" => {
                        b.set_width(n[0]);
                        String::new()
                    }
                    "set_max_rows" => {
                        b.set_max_rows(n[0]);
                        String::new()
                    }
                    "click" => {
                        b.click(n[0], n[1]);
                        String::new()
                    }
                    "drag" => {
                        b.drag(n[0], n[1]);
                        String::new()
                    }
                    "select_word" => {
                        b.select_word(n[0], n[1]);
                        String::new()
                    }
                    "select_line" => {
                        b.select_line(n[0], n[1]);
                        String::new()
                    }
                    "cut" => b.cut(),
                    "select_all" => {
                        b.select_all();
                        String::new()
                    }
                    "clear_selection" => {
                        b.clear_selection();
                        String::new()
                    }
                    "undo" => b.undo().to_string(),
                    "redo" => b.redo().to_string(),
                    "do" => b.do_command(&s.t).to_string(),
                    "move_to_end" => {
                        b.move_to_end();
                        String::new()
                    }
                    "reset" => {
                        b.reset();
                        String::new()
                    }
                    "set_atoms" => {
                        b.set_atoms((n[0] == 1).then(|| marked.clone()));
                        String::new()
                    }
                    op => unreachable!("unknown step {op}"),
                };
                record(&b, &st, ss.x, ss.y, s.f, res)
            }))
            .unwrap_or_else(|_| Out {
                res: "panic".into(),
                ..Default::default()
            });
            panics += usize::from(got.res == "panic");
            steps += 1;
            cells += got.height * got.width;
            if got != s.out {
                fails.push(format!(
                    "session {} (seed {}) step {j} {} {:?} {:?}:\n  Go   {:?}\n  Rust {:?}",
                    sessions - 1,
                    ss.seed,
                    s.op,
                    s.t,
                    s.n,
                    s.out,
                    got
                ));
                break; // The rest of the session follows from a different state.
            }
        }
    }
    eprintln!(
        "compared with Go: {sessions} sessions, {steps} steps, {cells} cells, {panics} panics as in Go; {} sessions differ",
        fails.len()
    );
    assert!(
        fails.is_empty(),
        "{}",
        fails[..fails.len().min(5)].join("\n")
    );
}
