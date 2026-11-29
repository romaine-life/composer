package composer

import (
	"unicode"
	"unicode/utf8"

	"github.com/gdamore/tcell/v2"
)

// Key takes a key as tcell reports it. Enter sends. Shift+Enter, Alt+Enter and
// Ctrl+J start a new line; Windows Terminal, as at-terminal sets it up, sends
// Shift+Enter as Alt+Enter. Keys the box doesn't use (Esc, Tab, PgUp, Ctrl+C, Up
// on the first row, and so on) come back Unhandled for the app.
func (b *Box) Key(k tcell.Key, r rune, mod tcell.ModMask) Result {
	word := mod&(tcell.ModCtrl|tcell.ModAlt) != 0
	shift := mod&tcell.ModShift != 0
	switch k {
	case tcell.KeyRune:
		return b.runeKey(r, mod)
	case tcell.KeyEnter:
		if mod&(tcell.ModShift|tcell.ModAlt) != 0 {
			return b.do(NewLine)
		}
		return Send
	case tcell.KeyCtrlJ:
		return b.do(NewLine)
	case tcell.KeyBackspace, tcell.KeyBackspace2:
		if mod&tcell.ModAlt != 0 || (k == tcell.KeyBackspace2 && mod&tcell.ModCtrl != 0) {
			b.deleteWordBack()
		} else {
			b.deleteBack()
		}
	case tcell.KeyCtrlW:
		b.deleteWordBack()
	case tcell.KeyDelete:
		if word {
			b.deleteWordForward()
		} else {
			b.deleteForward()
		}
	case tcell.KeyCtrlD:
		b.deleteForward()
	case tcell.KeyCtrlK:
		b.deleteToEnd()
	case tcell.KeyCtrlU:
		b.deleteToStart()
	case tcell.KeyLeft:
		switch {
		case shift && word:
			b.extend(b.wordLeft)
		case shift:
			b.extend(b.left)
		case b.collapse(false):
		case word:
			b.wordLeft()
		default:
			b.left()
		}
	case tcell.KeyRight:
		switch {
		case shift && word:
			b.extend(b.wordRight)
		case shift:
			b.extend(b.right)
		case b.collapse(true):
		case word:
			b.wordRight()
		default:
			b.right()
		}
	case tcell.KeyUp, tcell.KeyDown:
		d := 1
		if k == tcell.KeyUp {
			d = -1
		}
		ctrl := mod&tcell.ModCtrl != 0
		switch {
		case shift && ctrl && d < 0:
			b.extend(b.previousParagraph)
		case shift && ctrl:
			b.extend(b.nextParagraph)
		case shift:
			b.extendVertical(d)
		case ctrl && d < 0:
			b.selecting = false
			return b.do(PreviousParagraph)
		case ctrl:
			b.selecting = false
			return b.do(NextParagraph)
		default:
			b.selecting = false
			return b.vertical(d)
		}
	case tcell.KeyHome, tcell.KeyCtrlA:
		switch {
		case k == tcell.KeyHome && mod&tcell.ModCtrl != 0 && shift:
			b.extend(b.messageStart)
		case k == tcell.KeyHome && mod&tcell.ModCtrl != 0:
			return Unhandled
		case k == tcell.KeyHome && shift:
			b.extend(b.rowStart)
		default:
			b.selecting = false
			b.rowStart()
		}
	case tcell.KeyEnd, tcell.KeyCtrlE:
		switch {
		case k == tcell.KeyEnd && mod&tcell.ModCtrl != 0 && shift:
			b.extend(b.messageEnd)
		case k == tcell.KeyEnd && mod&tcell.ModCtrl != 0:
			return Unhandled
		case k == tcell.KeyEnd && shift:
			b.extend(b.rowEnd)
		default:
			b.selecting = false
			b.rowEnd()
		}
	case tcell.KeyCtrlZ:
		return b.do(Undo)
	case tcell.KeyCtrlY:
		return b.do(Redo)
	default:
		return Unhandled
	}
	return Handled
}

// runeKey types a character, or with Alt runs the word keys a terminal sends for
// Alt+B, Alt+F and Alt+D.
func (b *Box) runeKey(r rune, mod tcell.ModMask) Result {
	if mod&tcell.ModAlt != 0 {
		switch r {
		case 'b', 'f':
			b.selecting = false
		}
		switch r {
		case 'b':
			b.wordLeft()
		case 'f':
			b.wordRight()
		case 'd':
			b.deleteWordForward()
		default:
			return Unhandled
		}
		return Handled
	}
	if mod&tcell.ModCtrl != 0 || !kept(r) {
		return Unhandled
	}
	if b.replaceSelection() {
		// What is typed in place of a selection is one change with it, and more
		// typing joins it.
		b.insert(string(r))
		b.typing, b.lastTyped = true, r
		return Handled
	}
	b.save(true, r)
	b.insert(string(r))
	return Handled
}

func (b *Box) left() {
	if b.pos > 0 {
		b.pos = b.back(b.paras[b.line], b.pos)
	} else if b.line > 0 {
		b.line--
		b.pos = len(b.paras[b.line])
	}
	b.moved()
}

func (b *Box) right() {
	if b.pos < len(b.paras[b.line]) {
		b.pos = b.forward(b.paras[b.line], b.pos)
	} else if b.line < len(b.paras)-1 {
		b.line++
		b.pos = 0
	}
	b.moved()
}

// wordStart is the start of the word at or before offset i in s, past any spaces
// before i.
func wordStart(s string, i int) int {
	for i > 0 {
		r, _ := utf8.DecodeLastRuneInString(s[:i])
		if !unicode.IsSpace(r) {
			break
		}
		i = before(s, i)
	}
	for i > 0 {
		r, _ := utf8.DecodeLastRuneInString(s[:i])
		if unicode.IsSpace(r) {
			break
		}
		i = before(s, i)
	}
	return i
}

// wordEnd is the end of the word at or after offset i in s, past any spaces after i.
func wordEnd(s string, i int) int {
	for i < len(s) {
		r, _ := utf8.DecodeRuneInString(s[i:])
		if !unicode.IsSpace(r) {
			break
		}
		i = after(s, i)
	}
	for i < len(s) {
		r, _ := utf8.DecodeRuneInString(s[i:])
		if unicode.IsSpace(r) {
			break
		}
		i = after(s, i)
	}
	return i
}

func (b *Box) wordLeft() {
	if b.pos == 0 {
		b.left()
		return
	}
	b.pos = b.snap(b.paras[b.line], wordStart(b.paras[b.line], b.pos))
	b.moved()
}

func (b *Box) wordRight() {
	if b.pos == len(b.paras[b.line]) {
		b.right()
		return
	}
	b.pos = b.snapEnd(b.paras[b.line], wordEnd(b.paras[b.line], b.pos))
	b.moved()
}

func (b *Box) deleteBack() {
	if b.replaceSelection() {
		return
	}
	switch {
	case b.pos > 0:
		b.save(false, 0)
		b.remove(b.line, before(b.paras[b.line], b.pos), b.line, b.pos)
	case b.line > 0:
		b.save(false, 0)
		b.remove(b.line-1, len(b.paras[b.line-1]), b.line, 0)
	}
}

func (b *Box) deleteForward() {
	if b.replaceSelection() {
		return
	}
	switch {
	case b.pos < len(b.paras[b.line]):
		b.save(false, 0)
		b.remove(b.line, b.pos, b.line, after(b.paras[b.line], b.pos))
	case b.line < len(b.paras)-1:
		b.save(false, 0)
		b.remove(b.line, b.pos, b.line+1, 0)
	}
}

func (b *Box) deleteWordBack() {
	if b.replaceSelection() {
		return
	}
	if b.pos == 0 {
		b.deleteBack()
		return
	}
	b.save(false, 0)
	b.remove(b.line, wordStart(b.paras[b.line], b.pos), b.line, b.pos)
}

func (b *Box) deleteWordForward() {
	if b.replaceSelection() {
		return
	}
	if b.pos == len(b.paras[b.line]) {
		b.deleteForward()
		return
	}
	b.save(false, 0)
	b.remove(b.line, b.pos, b.line, wordEnd(b.paras[b.line], b.pos))
}

// deleteToEnd deletes to the end of the cursor's line of the message, or at its end
// joins the next line to it.
func (b *Box) deleteToEnd() {
	if b.replaceSelection() {
		return
	}
	if b.pos == len(b.paras[b.line]) {
		b.deleteForward()
		return
	}
	b.save(false, 0)
	b.remove(b.line, b.pos, b.line, len(b.paras[b.line]))
}

// deleteToStart deletes from the start of the cursor's line of the message to it.
func (b *Box) deleteToStart() {
	if b.replaceSelection() {
		return
	}
	if b.pos == 0 {
		return
	}
	b.save(false, 0)
	b.remove(b.line, 0, b.line, b.pos)
}

// extendVertical moves the selection's end a row up or down; past the first or
// last row, to the message's start or end, as a text field's Shift+Up does.
func (b *Box) extendVertical(d int) {
	b.extend(func() {
		if b.vertical(d) == Unhandled {
			if d < 0 {
				b.messageStart()
			} else {
				b.messageEnd()
			}
		}
	})
}

// vertical moves the cursor a row up or down, aiming for the column it started
// from however short the rows between. Past the first or last row it is Unhandled,
// for the app to scroll what is above the box.
func (b *Box) vertical(d int) Result {
	rows := b.rows()
	i := b.cursorRow(rows)
	if i+d < 0 || i+d >= len(rows) {
		return Unhandled
	}
	if b.goal < 0 {
		b.goal = b.column(rows[i])
	}
	goal := b.goal
	b.line = rows[i+d].para
	b.pos = b.at(rows, i+d, goal)
	b.typing = false
	b.reveal()
	b.goal = goal
	return Handled
}

func (b *Box) rowStart() {
	rows := b.rows()
	b.pos = rows[b.cursorRow(rows)].start
	b.moved()
}

// rowEnd moves to the end of the cursor's row; on a wrapped row, before its last
// character, since its end is where the next row starts.
func (b *Box) rowEnd() {
	rows := b.rows()
	i := b.cursorRow(rows)
	b.pos = b.at(rows, i, b.width)
	if i+1 == len(rows) || rows[i+1].para != rows[i].para {
		b.pos = rows[i].end
	}
	b.moved()
}

func (b *Box) nextParagraph() {
	if b.line < len(b.paras)-1 {
		b.line++
		b.pos = 0
	} else {
		b.pos = len(b.paras[b.line])
	}
	b.moved()
}

func (b *Box) previousParagraph() {
	if b.pos == 0 && b.line > 0 {
		b.line--
	}
	b.pos = 0
	b.moved()
}
