package composer

import (
	"strings"
	"testing"

	"github.com/gdamore/tcell/v2"
)

const shift = tcell.ModShift

func wantSelection(t *testing.T, b *Box, want string) {
	t.Helper()
	if got := b.Selection(); got != want {
		t.Fatalf("selection %q, want %q", got, want)
	}
	if b.Selecting() != (want != "") {
		t.Fatalf("Selecting() %v with selection %q", b.Selecting(), want)
	}
}

func TestShiftArrowsSelect(t *testing.T) {
	b := boxOf(40, 5, "hello world")
	press(b, tcell.KeyLeft, shift)
	press(b, tcell.KeyLeft, shift)
	wantSelection(t, b, "ld")
	press(b, tcell.KeyRight, shift)
	wantSelection(t, b, "d")
	press(b, tcell.KeyRight, shift)
	wantSelection(t, b, "")
	press(b, tcell.KeyLeft, shift|tcell.ModCtrl)
	wantSelection(t, b, "world")
	press(b, tcell.KeyLeft, shift|tcell.ModCtrl)
	wantSelection(t, b, "hello world")
}

func TestShiftHomeAndEndSelectToTheRowsEnds(t *testing.T) {
	b := boxOf(40, 5, "one\ntwo three")
	b.SetPosition(1, 3)
	press(b, tcell.KeyHome, shift)
	wantSelection(t, b, "two")
	press(b, tcell.KeyEnd, shift)
	wantSelection(t, b, " three")
	press(b, tcell.KeyHome, shift|tcell.ModCtrl)
	wantSelection(t, b, "one\ntwo")
	b.SetPosition(0, 1)
	press(b, tcell.KeyEnd, shift|tcell.ModCtrl)
	wantSelection(t, b, "ne\ntwo three")
}

func TestCtrlHomeAndEndAloneStayTheApps(t *testing.T) {
	b := boxOf(40, 5, "one")
	if press(b, tcell.KeyHome, tcell.ModCtrl) != Unhandled || press(b, tcell.KeyEnd, tcell.ModCtrl) != Unhandled {
		t.Fatal("Ctrl+Home or Ctrl+End without Shift was the box's")
	}
}

func TestShiftUpAndDownSelectRowsAndPastTheEnds(t *testing.T) {
	b := boxOf(40, 5, "abc\ndef\nghi")
	b.SetPosition(1, 1)
	press(b, tcell.KeyDown, shift)
	wantSelection(t, b, "ef\ng")
	press(b, tcell.KeyDown, shift)
	wantSelection(t, b, "ef\nghi")
	b.SetPosition(1, 1)
	press(b, tcell.KeyUp, shift)
	wantSelection(t, b, "bc\nd")
	if got := press(b, tcell.KeyUp, shift); got != Handled {
		t.Fatalf("Shift+Up on the first row: %v", got)
	}
	wantSelection(t, b, "abc\nd")
	// Ctrl+Shift+Down moves the end to the next line of the message's start.
	press(b, tcell.KeyDown, shift|tcell.ModCtrl)
	wantSelection(t, b, "d")
}

func TestAPlainMoveEndsTheSelection(t *testing.T) {
	b := boxOf(40, 5, "hello world")
	b.SetPosition(0, 6)
	press(b, tcell.KeyRight, shift)
	press(b, tcell.KeyRight, shift)
	press(b, tcell.KeyLeft, 0)
	wantSelection(t, b, "")
	if _, at := b.Position(); at != 6 {
		t.Fatalf("Left put the cursor at %d, want the selection's start, 6", at)
	}
	press(b, tcell.KeyLeft, shift)
	press(b, tcell.KeyRight, 0)
	if _, at := b.Position(); at != 6 {
		t.Fatalf("Right put the cursor at %d, want the selection's end, 6", at)
	}
	press(b, tcell.KeyEnd, shift)
	press(b, tcell.KeyHome, 0)
	wantSelection(t, b, "")
}

func TestTypingReplacesTheSelectionAsOneChange(t *testing.T) {
	b := boxOf(40, 5, "hello world")
	press(b, tcell.KeyLeft, shift|tcell.ModCtrl)
	typed(t, b, "there")
	if b.Value() != "hello there" {
		t.Fatalf("value %q", b.Value())
	}
	b.Undo()
	if b.Value() != "hello world" {
		t.Fatalf("undo: %q", b.Value())
	}
}

func TestEditsTakeTheSelection(t *testing.T) {
	for name, edit := range map[string]func(b *Box){
		"Backspace": func(b *Box) { press(b, tcell.KeyBackspace2, 0) },
		"Delete":    func(b *Box) { press(b, tcell.KeyDelete, 0) },
		"Ctrl+W":    func(b *Box) { press(b, tcell.KeyCtrlW, tcell.ModCtrl) },
		"Ctrl+K":    func(b *Box) { press(b, tcell.KeyCtrlK, tcell.ModCtrl) },
		"Ctrl+U":    func(b *Box) { press(b, tcell.KeyCtrlU, tcell.ModCtrl) },
		"Insert":    func(b *Box) { b.Insert("") },
	} {
		b := boxOf(40, 5, "one two three")
		b.SetPosition(0, 4)
		for range 3 {
			press(b, tcell.KeyRight, shift)
		}
		edit(b)
		want := "one  three"
		if name == "Insert" {
			want = "one two three" // An empty insert changes nothing.
		}
		if b.Value() != want {
			t.Errorf("%s: value %q, want %q", name, b.Value(), want)
		}
	}
}

func TestAPasteReplacesTheSelection(t *testing.T) {
	b := boxOf(40, 5, "one\ntwo\nthree")
	b.SetPosition(0, 1)
	press(b, tcell.KeyDown, shift)
	b.Insert("X\nY")
	if b.Value() != "oX\nYwo\nthree" {
		t.Fatalf("value %q", b.Value())
	}
	b.Undo()
	if b.Value() != "one\ntwo\nthree" {
		t.Fatalf("undo: %q", b.Value())
	}
}

func TestNewLineReplacesTheSelection(t *testing.T) {
	b := boxOf(40, 5, "ab")
	press(b, tcell.KeyLeft, shift)
	press(b, tcell.KeyEnter, shift)
	if b.Value() != "a\n" {
		t.Fatalf("value %q", b.Value())
	}
}

func TestCutTakesTheSelectionAndGivesItBack(t *testing.T) {
	b := boxOf(40, 5, "one two")
	press(b, tcell.KeyLeft, shift|tcell.ModCtrl)
	if got := b.Cut(); got != "two" || b.Value() != "one " {
		t.Fatalf("cut %q, value %q", got, b.Value())
	}
	if b.Cut() != "" {
		t.Fatal("cut with nothing selected gave text")
	}
	b.Undo()
	if b.Value() != "one two" {
		t.Fatalf("undo: %q", b.Value())
	}
}

func TestSelectAll(t *testing.T) {
	b := boxOf(40, 5, "one\ntwo")
	b.SetPosition(0, 1)
	b.SelectAll()
	wantSelection(t, b, "one\ntwo")
	b.ClearSelection()
	wantSelection(t, b, "")
}

func TestSettingTheMessageOrUndoingEndsTheSelection(t *testing.T) {
	b := boxOf(40, 5, "one")
	typed(t, b, "x")
	b.SelectAll()
	b.Undo()
	wantSelection(t, b, "")
	b.SelectAll()
	b.SetValue("new")
	wantSelection(t, b, "")
	b.SelectAll()
	b.MoveToEnd()
	wantSelection(t, b, "")
	b.SelectAll()
	b.Replace(0, 0, 1, "N")
	wantSelection(t, b, "")
}

func TestDraggingSelectsFromTheClick(t *testing.T) {
	b := boxOf(10, 5, "abcdefgh ijklmno")
	b.Click(2, 0)
	b.Drag(5, 0)
	wantSelection(t, b, "cde")
	b.Drag(3, 1)
	wantSelection(t, b, "cdefgh ijk")
	b.Drag(0, 0)
	wantSelection(t, b, "ab")
	b.Click(4, 0)
	wantSelection(t, b, "")
}

func TestDraggingPastTheBoxScrollsIt(t *testing.T) {
	b := boxOf(10, 2, "a\nb\nc\nd")
	b.SetPosition(0, 0)
	b.Click(0, 1)
	b.Drag(0, 2)
	if b.Top() != 1 {
		t.Fatalf("top %d after dragging below the box, want 1", b.Top())
	}
	wantSelection(t, b, "b\n")
}

func TestDoubleAndTripleClickSelectAWordAndALine(t *testing.T) {
	b := boxOf(40, 5, "one two  three\nnext")
	b.SelectWord(5, 0)
	wantSelection(t, b, "two")
	b.SelectWord(8, 0)
	wantSelection(t, b, "  ")
	b.SelectWord(30, 0)
	wantSelection(t, b, "three")
	b.SelectLine(2, 1)
	wantSelection(t, b, "next")
}

func TestDoubleClickTakesAnAtomWhole(t *testing.T) {
	b := atomBox(40, "see ⟦tmux.window⟧ now")
	b.SelectWord(6, 0)
	wantSelection(t, b, "⟦tmux.window⟧")
}

func TestShiftSelectionStepsOverAnAtom(t *testing.T) {
	b := atomBox(40, "a ⟦tmux.window⟧")
	press(b, tcell.KeyLeft, shift)
	wantSelection(t, b, "⟦tmux.window⟧")
}

func TestTheSelectionIsDrawnAndHidesTheCursorCell(t *testing.T) {
	sel := tcell.StyleDefault.Background(tcell.ColorNavy)
	st := Styles{Cursor: tcell.StyleDefault.Reverse(true), Selection: sel}
	b := boxOf(10, 3, "abc")
	press(b, tcell.KeyLeft, shift)
	v := b.View(st, true)
	if !strings.HasPrefix(v, "\x1b[0ma\x1b[0mb\x1b[0;44mc\x1b[0m") {
		t.Fatalf("view %q", v)
	}
	if strings.Contains(v, "\x1b[0;7m") {
		t.Fatalf("cursor cell drawn beside the selection: %q", v)
	}
	// Unset, the selection is the message reversed.
	if v := b.View(Styles{}, false); !strings.Contains(v, "\x1b[0;7mc") {
		t.Fatalf("default selection style: %q", v)
	}
}

func TestASelectedLineBreakShows(t *testing.T) {
	sel := tcell.StyleDefault.Background(tcell.ColorNavy)
	b := boxOf(10, 3, "a\n\nb")
	b.SetPosition(0, 1)
	press(b, tcell.KeyDown, shift)
	press(b, tcell.KeyDown, shift)
	rows := strings.Split(b.View(Styles{Selection: sel}, false), "\n")
	if !strings.HasPrefix(rows[0], "\x1b[0ma\x1b[0;44m ") || !strings.HasPrefix(rows[1], "\x1b[0;44m ") {
		t.Fatalf("rows %q", rows)
	}
	// The end is in the last line, at Down's column: its b, and no break after it.
	if !strings.HasPrefix(rows[2], "\x1b[0;44mb\x1b[0m ") {
		t.Fatalf("last row %q", rows[2])
	}
}
