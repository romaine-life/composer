//! box_test.go, carried over.

use std::collections::HashMap;

use tcell_types::{Color, Key, ModMask, Style};

use super::*;
use crate::{COMMANDS, MessageBox, Outcome, Screen, Styles};

#[test]
fn enter_sends_and_keeps_the_text() {
    let mut b = MessageBox::new(5);
    typed(&mut b, "hi");
    assert_eq!(press(&mut b, Key::ENTER, NONE), Outcome::Send, "Enter");
    assert_eq!(b.value(), "hi");
}

#[test]
fn new_line_keys() {
    for (name, k, m) in [
        ("Shift+Enter", Key::ENTER, ModMask::SHIFT),
        ("Alt+Enter", Key::ENTER, ModMask::ALT),
        ("Ctrl+J", Key::CTRL_J, ModMask::CTRL),
    ] {
        let mut b = MessageBox::new(5);
        typed(&mut b, "a");
        assert_eq!(press(&mut b, k, m), Outcome::Handled, "{name}");
        typed(&mut b, "b");
        assert_eq!(b.value(), "a\nb", "{name}");
    }
}

#[test]
fn insert_keeps_line_breaks_and_drops_controls() {
    let mut b = MessageBox::new(5);
    b.insert("one\r\ntwo\rthree\tfour\x1b[31m\x07\u{202e}");
    assert_eq!(b.value(), "one\ntwo\nthree    four[31m");
    b.undo();
    assert!(
        b.empty(),
        "a paste is one change; after undo {:?}",
        b.value()
    );
}

#[test]
fn insert_goes_in_at_the_cursor() {
    let mut b = box_of(40, 5, "ad");
    press(&mut b, Key::LEFT, NONE);
    b.insert("b\nc");
    assert_eq!(b.value(), "ab\ncd");
    assert_eq!(b.paragraph(), ("cd", 1));
}

#[test]
fn wraps_at_words_and_splits_only_long_words() {
    // Width 8 leaves 7 columns for text and one for the cursor.
    let b = box_of(8, 10, "the quick brown fox\nabcdefghijklmnop");
    assert_eq!(
        shown_rows(&b),
        [
            "the ", "quick ", "brown ", "fox", "abcdefg", "hijklmn", "op"
        ]
    );
}

#[test]
fn spaces_stay_at_the_end_of_their_row() {
    let b = box_of(6, 10, "abcde     fg");
    assert_eq!(shown_rows(&b).join("|"), "abcde     |fg");
}

#[test]
fn graphemes_are_never_split() {
    // A thumbs-up with a skin tone is two code points, one character, two columns.
    let mut b = box_of(4, 10, "a👍🏽b");
    assert_eq!(shown_rows(&b).join("|"), "a👍🏽|b");
    press(&mut b, Key::LEFT, NONE);
    press(&mut b, Key::LEFT, NONE);
    assert_eq!(
        b.paragraph().1,
        1,
        "Left twice from the end lands before the emoji"
    );
    press(&mut b, Key::DELETE, NONE);
    assert_eq!(b.value(), "ab", "Delete took part of the emoji");
}

#[test]
fn up_and_down_keep_their_column() {
    let mut b = box_of(40, 10, "abcdefgh\nab\nabcdefgh");
    assert_eq!(press(&mut b, Key::UP, NONE), Outcome::Handled);
    assert_eq!(b.paragraph(), ("ab", 2), "after Up");
    press(&mut b, Key::UP, NONE);
    assert_eq!(
        b.paragraph(),
        ("abcdefgh", 8),
        "after Up again the column comes back"
    );
    assert_eq!(
        press(&mut b, Key::UP, NONE),
        Outcome::Unhandled,
        "Up on the first row"
    );
    press(&mut b, Key::END, ModMask::NONE);
    press(&mut b, Key::DOWN, NONE);
    press(&mut b, Key::DOWN, NONE);
    assert_eq!(
        press(&mut b, Key::DOWN, NONE),
        Outcome::Unhandled,
        "Down on the last row"
    );
}

#[test]
fn up_and_down_move_between_wrapped_rows() {
    let mut b = box_of(8, 10, "the quick brown");
    press(&mut b, Key::UP, NONE);
    assert_eq!(b.cursor(), (1, 5));
}

#[test]
fn paragraph_keys() {
    let mut b = box_of(40, 10, "one\ntwo\nthree");
    press(&mut b, Key::UP, ModMask::CTRL);
    assert_eq!(b.paragraph(), ("three", 0), "Ctrl+Up");
    press(&mut b, Key::UP, ModMask::CTRL);
    assert_eq!(b.paragraph(), ("two", 0), "Ctrl+Up again");
    press(&mut b, Key::DOWN, ModMask::CTRL);
    press(&mut b, Key::DOWN, ModMask::CTRL);
    assert_eq!(
        b.paragraph(),
        ("three", 5),
        "Ctrl+Down from the last line goes to its end"
    );
}

#[test]
fn deleting_words_and_lines() {
    let mut b = box_of(40, 10, "one two  ");
    press(&mut b, Key::CTRL_W, ModMask::CTRL);
    assert_eq!(b.value(), "one ", "Ctrl+W");
    press(&mut b, Key::BACKSPACE2, ModMask::ALT);
    assert_eq!(b.value(), "", "Alt+Backspace");
    b.set_value("ab\ncd");
    press(&mut b, Key::CTRL_U, ModMask::CTRL);
    press(&mut b, Key::BACKSPACE2, NONE);
    assert_eq!(
        b.value(),
        "ab",
        "Backspace at a line's start joins it to the one before"
    );
    press(&mut b, Key::HOME, NONE);
    press(&mut b, Key::CTRL_K, ModMask::CTRL);
    assert!(b.empty(), "Ctrl+K: {:?}", b.value());
}

#[test]
fn shift_backspace_deletes() {
    let mut b = box_of(40, 10, "Ab");
    press(&mut b, Key::BACKSPACE2, ModMask::SHIFT);
    assert_eq!(b.value(), "A");
}

#[test]
fn undo_goes_back_a_word_at_a_time() {
    let mut b = MessageBox::new(5);
    typed(&mut b, "hello world");
    b.undo();
    assert_eq!(b.value(), "hello", "first undo");
    press(&mut b, Key::CTRL_Z, ModMask::CTRL);
    assert!(b.empty(), "second undo: {:?}", b.value());
    press(&mut b, Key::CTRL_Y, ModMask::CTRL);
    assert_eq!(b.value(), "hello", "redo");
    typed(&mut b, "!");
    assert!(!b.redo(), "an edit after undo leaves nothing to redo");
}

#[test]
fn set_value_is_not_an_edit() {
    let mut b = MessageBox::new(5);
    typed(&mut b, "draft");
    b.set_value("other");
    assert!(!b.undo(), "undo went back past a draft brought back");
}

#[test]
fn grows_to_max_rows_then_scrolls() {
    let mut b = box_of(20, 2, "1\n2\n3\n4");
    assert_eq!((b.rows(), b.height()), (4, 2));
    assert_eq!(b.cursor().0, 1, "cursor row, want the last shown");
    press(&mut b, Key::UP, NONE);
    press(&mut b, Key::UP, NONE);
    assert_eq!(b.cursor().0, 0, "cursor row after scrolling up");
    let v = b.view(&Styles::default(), false);
    assert!(
        v.contains('2') && !v.contains('4'),
        "view shows the wrong rows: {v:?}"
    );
    assert_eq!(MessageBox::new(3).height(), 1, "an empty box takes one row");
}

#[test]
fn keys_the_box_leaves_to_the_app() {
    let mut b = box_of(20, 5, "text");
    for (name, k, r, m) in [
        ("Esc", Key::ESCAPE, '\0', NONE),
        ("Tab", Key::TAB, '\0', NONE),
        ("PgUp", Key::PG_UP, '\0', NONE),
        ("Ctrl+C", Key::CTRL_C, '\0', ModMask::CTRL),
        ("Ctrl+Home", Key::HOME, '\0', ModMask::CTRL),
        ("Ctrl+End", Key::END, '\0', ModMask::CTRL),
        ("Alt+x", Key::RUNE, 'x', ModMask::ALT),
    ] {
        assert_eq!(b.key(k, r, m), Outcome::Unhandled, "{name}");
    }
    assert_eq!(b.value(), "text", "value changed");
}

#[test]
fn view_pads_rows_and_draws_the_cursor() {
    let st = Styles {
        cursor: Style::DEFAULT.reverse(true),
        placeholder: Style::DEFAULT.dim(true),
        placeholder_text: "Message".into(),
        ..Default::default()
    };
    let mut b = box_of(10, 3, "");
    let v = b.view(&st, true);
    assert!(
        v.contains("\x1b[0;7mM\x1b[0;2me"),
        "placeholder with the cursor on its first letter: {v:?}"
    );
    b.set_value("hi");
    let v = b.view(&st, true);
    assert!(
        v.starts_with("\x1b[0mh\x1b[0mi\x1b[0m\x1b[0;7m \x1b[0m       \x1b[0m"),
        "view {v:?}"
    );
    assert_eq!(
        stripped(&v).matches(' ').count(),
        8,
        "row not padded to the width: {:?}",
        stripped(&v)
    );
}

#[test]
fn view_uses_colors() {
    let b = box_of(10, 3, "x");
    let st = Styles {
        text: Style::DEFAULT
            .foreground(Color::palette(240))
            .background(Color::NAVY),
        ..Default::default()
    };
    let v = b.view(&st, false);
    assert!(v.contains("\x1b[0;38;5;240;44mx"), "view {v:?}");
}

fn stripped(s: &str) -> String {
    let mut out = String::new();
    let mut s = s;
    while let Some(c) = s.chars().next() {
        if c == '\x1b' {
            s = &s[s.find('m').unwrap() + 1..];
            continue;
        }
        out.push(c);
        s = &s[c.len_utf8()..];
    }
    out
}

#[derive(Default)]
struct FakeScreen {
    cells: HashMap<(isize, isize), String>,
    cursor: (isize, isize),
}

impl Screen for FakeScreen {
    fn set_content(&mut self, x: isize, y: isize, primary: char, combining: &[char], _: Style) {
        let s: String = std::iter::once(primary)
            .chain(combining.iter().copied())
            .collect();
        self.cells.insert((x, y), s);
    }

    fn show_cursor(&mut self, x: isize, y: isize) {
        self.cursor = (x, y);
    }
}

#[test]
fn draw_places_text_and_the_cursor() {
    let b = box_of(5, 3, "ab👍🏽");
    let mut s = FakeScreen::default();
    b.draw(&mut s, 2, 7, &Styles::default(), true);
    assert_eq!(s.cells[&(2, 7)], "a");
    assert_eq!(s.cells[&(4, 7)], "👍🏽");
    assert_eq!(s.cells[&(6, 7)], " ");
    assert_eq!(s.cursor, (6, 7));
}

#[test]
fn click_places_the_cursor() {
    let mut b = box_of(20, 5, "one\ntwo words");
    b.click(5, 1);
    assert_eq!(b.paragraph(), ("two words", 5), "click");
    b.click(50, 0);
    assert_eq!(b.paragraph(), ("one", 3), "click past the end");
}

#[test]
fn commands_run_by_name() {
    let mut b = box_of(20, 5, "a");
    for c in COMMANDS {
        assert!(b.do_command(c.name), "{} isn't run by do_command", c.name);
        assert!(
            !c.description.is_empty() && !c.keys.is_empty(),
            "{} lacks a description or keys",
            c.name
        );
    }
    assert!(!b.do_command("nothing"), "ran an unknown command");
}

#[test]
fn position_and_top() {
    let mut b = box_of(20, 2, "a👍🏽b\nc\nd");
    assert_eq!((b.position(), b.top()), ((2, 1), 1));
    b.set_position(0, 3); // Inside the emoji: back to its start.
    assert_eq!((b.position(), b.top()), ((0, 1), 0));
    b.set_position(9, 9);
    assert_eq!(b.position(), (2, 1));
}

#[test]
fn setting_the_same_width_keeps_the_column_up_and_down_aim_for() {
    let mut b = box_of(40, 10, "abcdefgh\nab\nabcdefgh");
    press(&mut b, Key::UP, NONE);
    b.set_width(40);
    press(&mut b, Key::UP, NONE);
    assert_eq!(b.paragraph().1, 8, "column lost");
}
