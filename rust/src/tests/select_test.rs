//! select_test.go, carried over.

use tcell_types::{Color, Key, ModMask, Style};

use super::*;

type Edit = fn(&mut MessageBox);

#[test]
fn shift_arrows_select() {
    let mut b = box_of(40, 5, "hello world");
    press(&mut b, Key::LEFT, SHIFT);
    press(&mut b, Key::LEFT, SHIFT);
    want_selection(&b, "ld");
    press(&mut b, Key::RIGHT, SHIFT);
    want_selection(&b, "d");
    press(&mut b, Key::RIGHT, SHIFT);
    want_selection(&b, "");
    press(&mut b, Key::LEFT, SHIFT | ModMask::CTRL);
    want_selection(&b, "world");
    press(&mut b, Key::LEFT, SHIFT | ModMask::CTRL);
    want_selection(&b, "hello world");
}

#[test]
fn shift_home_and_end_select_to_the_rows_ends() {
    let mut b = box_of(40, 5, "one\ntwo three");
    b.set_position(1, 3);
    press(&mut b, Key::HOME, SHIFT);
    want_selection(&b, "two");
    press(&mut b, Key::END, SHIFT);
    want_selection(&b, " three");
    press(&mut b, Key::HOME, SHIFT | ModMask::CTRL);
    want_selection(&b, "one\ntwo");
    b.set_position(0, 1);
    press(&mut b, Key::END, SHIFT | ModMask::CTRL);
    want_selection(&b, "ne\ntwo three");
}

#[test]
fn ctrl_home_and_end_alone_stay_the_apps() {
    let mut b = box_of(40, 5, "one");
    assert_eq!(press(&mut b, Key::HOME, ModMask::CTRL), Outcome::Unhandled);
    assert_eq!(press(&mut b, Key::END, ModMask::CTRL), Outcome::Unhandled);
}

#[test]
fn shift_up_and_down_select_rows_and_past_the_ends() {
    let mut b = box_of(40, 5, "abc\ndef\nghi");
    b.set_position(1, 1);
    press(&mut b, Key::DOWN, SHIFT);
    want_selection(&b, "ef\ng");
    press(&mut b, Key::DOWN, SHIFT);
    want_selection(&b, "ef\nghi");
    b.set_position(1, 1);
    press(&mut b, Key::UP, SHIFT);
    want_selection(&b, "bc\nd");
    assert_eq!(
        press(&mut b, Key::UP, SHIFT),
        Outcome::Handled,
        "Shift+Up on the first row"
    );
    want_selection(&b, "abc\nd");
    // Ctrl+Shift+Down moves the end to the next line of the message's start.
    press(&mut b, Key::DOWN, SHIFT | ModMask::CTRL);
    want_selection(&b, "d");
}

#[test]
fn a_plain_move_ends_the_selection() {
    let mut b = box_of(40, 5, "hello world");
    b.set_position(0, 6);
    press(&mut b, Key::RIGHT, SHIFT);
    press(&mut b, Key::RIGHT, SHIFT);
    press(&mut b, Key::LEFT, NONE);
    want_selection(&b, "");
    assert_eq!(b.position().1, 6, "Left, want the selection's start");
    press(&mut b, Key::LEFT, SHIFT);
    press(&mut b, Key::RIGHT, NONE);
    assert_eq!(b.position().1, 6, "Right, want the selection's end");
    press(&mut b, Key::END, SHIFT);
    press(&mut b, Key::HOME, NONE);
    want_selection(&b, "");
}

#[test]
fn typing_replaces_the_selection_as_one_change() {
    let mut b = box_of(40, 5, "hello world");
    press(&mut b, Key::LEFT, SHIFT | ModMask::CTRL);
    typed(&mut b, "there");
    assert_eq!(b.value(), "hello there");
    b.undo();
    assert_eq!(b.value(), "hello world", "undo");
}

#[test]
fn edits_take_the_selection() {
    let edits: [(&str, Edit); 6] = [
        ("Backspace", |b| {
            press(b, Key::BACKSPACE2, NONE);
        }),
        ("Delete", |b| {
            press(b, Key::DELETE, NONE);
        }),
        ("Ctrl+W", |b| {
            press(b, Key::CTRL_W, ModMask::CTRL);
        }),
        ("Ctrl+K", |b| {
            press(b, Key::CTRL_K, ModMask::CTRL);
        }),
        ("Ctrl+U", |b| {
            press(b, Key::CTRL_U, ModMask::CTRL);
        }),
        ("Insert", |b| b.insert("")),
    ];
    for (name, edit) in edits {
        let mut b = box_of(40, 5, "one two three");
        b.set_position(0, 4);
        for _ in 0..3 {
            press(&mut b, Key::RIGHT, SHIFT);
        }
        edit(&mut b);
        // An empty insert changes nothing.
        let want = if name == "Insert" {
            "one two three"
        } else {
            "one  three"
        };
        assert_eq!(b.value(), want, "{name}");
    }
}

#[test]
fn a_paste_replaces_the_selection() {
    let mut b = box_of(40, 5, "one\ntwo\nthree");
    b.set_position(0, 1);
    press(&mut b, Key::DOWN, SHIFT);
    b.insert("X\nY");
    assert_eq!(b.value(), "oX\nYwo\nthree");
    b.undo();
    assert_eq!(b.value(), "one\ntwo\nthree", "undo");
}

#[test]
fn new_line_replaces_the_selection() {
    let mut b = box_of(40, 5, "ab");
    press(&mut b, Key::LEFT, SHIFT);
    press(&mut b, Key::ENTER, SHIFT);
    assert_eq!(b.value(), "a\n");
}

#[test]
fn cut_takes_the_selection_and_gives_it_back() {
    let mut b = box_of(40, 5, "one two");
    press(&mut b, Key::LEFT, SHIFT | ModMask::CTRL);
    assert_eq!(b.cut(), "two");
    assert_eq!(b.value(), "one ");
    assert_eq!(b.cut(), "", "cut with nothing selected gave text");
    b.undo();
    assert_eq!(b.value(), "one two", "undo");
}

#[test]
fn select_all() {
    let mut b = box_of(40, 5, "one\ntwo");
    b.set_position(0, 1);
    b.select_all();
    want_selection(&b, "one\ntwo");
    b.clear_selection();
    want_selection(&b, "");
}

#[test]
fn setting_the_message_or_undoing_ends_the_selection() {
    let mut b = box_of(40, 5, "one");
    typed(&mut b, "x");
    b.select_all();
    b.undo();
    want_selection(&b, "");
    b.select_all();
    b.set_value("new");
    want_selection(&b, "");
    b.select_all();
    b.move_to_end();
    want_selection(&b, "");
    b.select_all();
    b.replace(0, 0, 1, "N");
    want_selection(&b, "");
}

#[test]
fn dragging_selects_from_the_click() {
    let mut b = box_of(10, 5, "abcdefgh ijklmno");
    b.click(2, 0);
    b.drag(5, 0);
    want_selection(&b, "cde");
    b.drag(3, 1);
    want_selection(&b, "cdefgh ijk");
    b.drag(0, 0);
    want_selection(&b, "ab");
    b.click(4, 0);
    want_selection(&b, "");
}

#[test]
fn dragging_past_the_box_scrolls_it() {
    let mut b = box_of(10, 2, "a\nb\nc\nd");
    b.set_position(0, 0);
    b.click(0, 1);
    b.drag(0, 2);
    assert_eq!(b.top(), 1, "top after dragging below the box");
    want_selection(&b, "b\n");
}

#[test]
fn double_and_triple_click_select_a_word_and_a_line() {
    let mut b = box_of(40, 5, "one two  three\nnext");
    b.select_word(5, 0);
    want_selection(&b, "two");
    b.select_word(8, 0);
    want_selection(&b, "  ");
    b.select_word(30, 0);
    want_selection(&b, "three");
    b.select_line(2, 1);
    want_selection(&b, "next");
}

#[test]
fn double_click_takes_an_atom_whole() {
    let mut b = atom_box(40, "see ⟦tmux.window⟧ now");
    b.select_word(6, 0);
    want_selection(&b, "⟦tmux.window⟧");
}

#[test]
fn shift_selection_steps_over_an_atom() {
    let mut b = atom_box(40, "a ⟦tmux.window⟧");
    press(&mut b, Key::LEFT, SHIFT);
    want_selection(&b, "⟦tmux.window⟧");
}

#[test]
fn the_selection_is_drawn_and_hides_the_cursor_cell() {
    let st = Styles {
        cursor: Style::DEFAULT.reverse(true),
        selection: Style::DEFAULT.background(Color::NAVY),
        ..Default::default()
    };
    let mut b = box_of(10, 3, "abc");
    press(&mut b, Key::LEFT, SHIFT);
    let v = b.view(&st, true);
    assert!(
        v.starts_with("\x1b[0ma\x1b[0mb\x1b[0;44mc\x1b[0m"),
        "view {v:?}"
    );
    assert!(
        !v.contains("\x1b[0;7m"),
        "cursor cell drawn beside the selection: {v:?}"
    );
    // Unset, the selection is the message reversed.
    let v = b.view(&no_styles(), false);
    assert!(v.contains("\x1b[0;7mc"), "default selection style: {v:?}");
}

#[test]
fn a_selected_line_break_shows() {
    let st = Styles {
        selection: Style::DEFAULT.background(Color::NAVY),
        ..Default::default()
    };
    let mut b = box_of(10, 3, "a\n\nb");
    b.set_position(0, 1);
    press(&mut b, Key::DOWN, SHIFT);
    press(&mut b, Key::DOWN, SHIFT);
    let v = b.view(&st, false);
    let rows: Vec<&str> = v.split('\n').collect();
    assert!(
        rows[0].starts_with("\x1b[0ma\x1b[0;44m ") && rows[1].starts_with("\x1b[0;44m "),
        "rows {rows:?}"
    );
    // The end is in the last line, at Down's column: its b, and no break after it.
    assert!(
        rows[2].starts_with("\x1b[0;44mb\x1b[0m "),
        "last row {:?}",
        rows[2]
    );
}
