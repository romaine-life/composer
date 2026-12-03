package composer

import (
	"testing"

	"github.com/gdamore/tcell/v2"
)

// Each of these left the cursor inside an atom, and then a selection from there
// deleted with Ctrl+D panicked: the deletion took the atom whole, from its start, but
// the cursor went back to the selection's old start, past the end of the shorter line,
// and the next Cursor sliced out of range (CMP-1).

// Undo puts back a cursor saved before the pattern made an atom around it.
func TestUndoThenDeletingASelectionFromInsideAnAtom(t *testing.T) {
	b := boxOf(40, 5, "⟦tmux.window⟧ x")
	b.SetPosition(0, len("⟦tm")) // No atoms yet, so the cursor may be here.
	typed(t, b, "y")
	b.SetAtoms(marked)
	b.Undo()
	assertNotInAtom(t, b)
	press(b, tcell.KeyEnd, tcell.ModShift)
	press(b, tcell.KeyCtrlD, tcell.ModCtrl)
	if b.Value() != "" {
		t.Fatalf("value %q, want the atom and the rest gone", b.Value())
	}
	b.Cursor()
}

// Typing the opening bracket makes an atom around the cursor.
func TestTypingThatMakesAnAtomAroundTheCursor(t *testing.T) {
	b := atomBox(40, "tmux.window⟧ x")
	b.SetPosition(0, 0)
	typed(t, b, "⟦")
	assertNotInAtom(t, b)
	press(b, tcell.KeyEnd, tcell.ModShift)
	press(b, tcell.KeyCtrlD, tcell.ModCtrl)
	b.Cursor()
}

// Joining two lines makes an atom across the join, around the cursor.
func TestJoiningLinesThatMakesAnAtomAroundTheCursor(t *testing.T) {
	b := atomBox(40, "⟦tmux\n.window⟧ x")
	b.SetPosition(1, 0)
	press(b, tcell.KeyBackspace2, 0)
	assertNotInAtom(t, b)
	press(b, tcell.KeyEnd, tcell.ModShift)
	press(b, tcell.KeyCtrlD, tcell.ModCtrl)
	b.Cursor()
}

func assertNotInAtom(t *testing.T, b *Box) {
	t.Helper()
	p, at := b.Paragraph()
	if s, e, ok := within(b.atomsIn(p), at); ok {
		t.Errorf("cursor at %d, inside the atom %q", at, p[s:e])
	}
}

// A selection made before the pattern is set can start inside an atom: SetAtoms
// moves the cursor out of one, not the selection's other end. Deleting it took the
// atom from its start and put the cursor back at the old start, past the line's end.
func TestDeletingASelectionAnchoredInsideAnAtom(t *testing.T) {
	b := boxOf(40, 5, "⟦tmux.window⟧ x")
	b.SetPosition(0, len("⟦tm"))
	press(b, tcell.KeyEnd, tcell.ModShift)
	b.SetAtoms(marked)
	press(b, tcell.KeyCtrlD, tcell.ModCtrl)
	if b.Value() != "" {
		t.Fatalf("value %q, want the atom and the rest gone", b.Value())
	}
	if line, at := b.Position(); line != 0 || at != 0 {
		t.Fatalf("cursor at %d,%d, want 0,0", line, at)
	}
	b.Cursor()
}
