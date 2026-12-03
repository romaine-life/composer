package composer

import (
	"strings"
	"unicode"
	"unicode/utf8"
)

// place is a place in the message: a line of it and a byte offset in that line.
type place struct {
	line, pos int
}

func (p place) before(q place) bool {
	return p.line < q.line || (p.line == q.line && p.pos < q.pos)
}

// cursor is where the cursor is, as a place.
func (b *Box) cursor() place {
	return place{b.line, b.pos}
}

// selected says some text is selected: from the anchor to the cursor, which is
// the selection's moving end.
func (b *Box) selected() bool {
	return b.selecting && b.anchor != b.cursor()
}

// span is the selection's start and end, in the message's order.
func (b *Box) span() (place, place) {
	c := b.cursor()
	if c.before(b.anchor) {
		return c, b.anchor
	}
	return b.anchor, c
}

// Selecting says some of the message is selected.
func (b *Box) Selecting() bool {
	return b.selected()
}

// Selection is the selected text, its lines joined by "\n", or "" when nothing is
// selected.
func (b *Box) Selection() string {
	if !b.selected() {
		return ""
	}
	s, e := b.span()
	if s.line == e.line {
		return b.paras[s.line][s.pos:e.pos]
	}
	parts := []string{b.paras[s.line][s.pos:]}
	parts = append(parts, b.paras[s.line+1:e.line]...)
	return strings.Join(append(parts, b.paras[e.line][:e.pos]), "\n")
}

// ClearSelection leaves the cursor where it is and selects nothing.
func (b *Box) ClearSelection() {
	b.selecting = false
}

// Cut takes the selected text out of the message as one change and gives it back,
// for an app to put on the clipboard; "" when nothing is selected.
func (b *Box) Cut() string {
	s := b.Selection()
	if s != "" {
		b.save(false, 0)
		b.deleteSelection()
	}
	return s
}

// SelectAll selects the whole message, the cursor at its end.
func (b *Box) SelectAll() {
	b.anchor = place{}
	b.selecting = true
	b.line = len(b.paras) - 1
	b.pos = len(b.paras[b.line])
	b.moved()
}

// deleteSelection takes the selected text out, the cursor where it started, with
// no undo step of its own: the change it is part of saves one.
func (b *Box) deleteSelection() {
	s, e := b.span()
	b.selecting = false
	// remove leaves the cursor where the deletion started: at an atom's start when it
	// cut into one, which the selection's own start, an offset into the text before,
	// may be past the end of.
	b.remove(s.line, s.pos, e.line, e.pos)
}

// replaceSelection is an edit's first step: with text selected it saves the
// message for undo and takes the selection out, saying so, so the edit replaces
// it rather than happening beside it.
func (b *Box) replaceSelection() bool {
	if !b.selected() {
		b.selecting = false
		return false
	}
	b.save(false, 0)
	b.deleteSelection()
	return true
}

// extend runs a cursor move with Shift held: the selection grows or shrinks from
// where it was anchored, starting at the cursor when nothing was selected.
func (b *Box) extend(move func()) {
	if !b.selected() {
		b.anchor = b.cursor()
	}
	b.selecting = true
	move()
}

// collapse ends a selection as a plain Left or Right does: the cursor goes to the
// selection's start or end. It says whether there was one to end.
func (b *Box) collapse(toEnd bool) bool {
	if !b.selected() {
		b.selecting = false
		return false
	}
	s, e := b.span()
	to := s
	if toEnd {
		to = e
	}
	b.selecting = false
	b.line, b.pos = to.line, to.pos
	b.moved()
	return true
}

// messageStart puts the cursor at the message's start.
func (b *Box) messageStart() {
	b.line, b.pos = 0, 0
	b.moved()
}

// Drag moves the selection's end to a cell of the box as shown, as the mouse does
// with its button held after Click: the selection runs from where it was clicked.
// A cell above or below the box scrolls it a row.
func (b *Box) Drag(x, y int) {
	if !b.selecting {
		b.anchor = b.cursor()
		b.selecting = true
	}
	b.place(x, y)
}

// SelectWord selects the word at a cell of the box as shown, as a double-click
// does; on a space, the run of spaces. An atom goes whole.
func (b *Box) SelectWord(x, y int) {
	b.Click(x, y)
	p := b.paras[b.line]
	from, to := b.pos, b.pos
	if to == len(p) && to > 0 {
		from = before(p, to)
	}
	r, _ := utf8.DecodeRuneInString(p[from:])
	space := unicode.IsSpace(r)
	same := func(r rune) bool { return unicode.IsSpace(r) == space }
	for from > 0 {
		r, _ := utf8.DecodeLastRuneInString(p[:from])
		if !same(r) {
			break
		}
		from = before(p, from)
	}
	for to < len(p) {
		r, _ := utf8.DecodeRuneInString(p[to:])
		if !same(r) {
			break
		}
		to = after(p, to)
	}
	b.selectRange(b.line, b.snap(p, from), b.snapEnd(p, to))
}

// SelectLine selects the line of the message at a cell of the box as shown, all
// of its rows, as a triple-click does.
func (b *Box) SelectLine(x, y int) {
	b.Click(x, y)
	b.selectRange(b.line, 0, len(b.paras[b.line]))
}

func (b *Box) selectRange(line, from, to int) {
	b.anchor = place{line, from}
	b.selecting = true
	b.pos = to
	b.moved()
}

// selectedAt says the character at offset i of paragraph p is selected.
func (b *Box) selectedAt(p, i int) bool {
	if !b.selected() {
		return false
	}
	s, e := b.span()
	at := place{p, i}
	return !at.before(s) && at.before(e)
}
