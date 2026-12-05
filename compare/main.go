// Records composer's Go over generated sessions, for the Rust crate's test
// (rust/tests/compare.rs) to replay: each session a box of a random width and height,
// with or without at-claude's atom pattern, and random styles, then a run of steps
// (every key the box handles and some it doesn't, with modifiers; pastes; replaces;
// cursor placing; resizes; clicks, drags, double- and triple-clicks; cut, select all,
// undo, redo, commands; drafts set and cleared), the text drawn from ASCII words,
// spaces, wide and combining characters, emoji with skin tones, ZWJ sequences, flags
// and keycaps, controls and bidirectional controls, and atoms. After every step it
// records what the box answers and the whole screen: every cell Draw leaves, with its
// style, the cursor it shows, and View's text.
//
//	go run . -n 500 -out cases.jsonl
//
// builds composer as its apps run it, with the uniseg composer pins (3a370411ca06),
// which the Rust crate's uniseg v0.1.1 ports; -diff a b counts the steps two
// recordings differ.
package main

import (
	"bufio"
	"encoding/json"
	"flag"
	"fmt"
	"math/rand/v2"
	"os"
	"regexp"
	"strings"

	"forgejo.romaine.life/ordos/composer"
	"github.com/gdamore/tcell/v2"
)

// The atom pattern at-claude sets (internal/objects).
var marked = regexp.MustCompile(`⟦[a-z0-9-]+(?:\.[a-z0-9-]+)+⟧`)

type Session struct {
	Seed    uint64       `json:"seed"`
	MaxRows int          `json:"max_rows"`
	Width   int          `json:"width"`
	Atoms   bool         `json:"atoms"`
	Styles  [5][3]uint64 `json:"styles"` // text, placeholder, cursor, atom, selection: fg, bg, attrs
	Place   string       `json:"placeholder"`
	X       int          `json:"x"`
	Y       int          `json:"y"`
	Steps   []Step       `json:"steps"`
}

type Step struct {
	Op    string `json:"op"`
	Key   int16  `json:"k,omitempty"`
	Rune  int32  `json:"r,omitempty"`
	Mod   int16  `json:"m,omitempty"`
	Text  string `json:"t,omitempty"`
	N     []int  `json:"n,omitempty"`
	Focus bool   `json:"f,omitempty"`
	Out   Out    `json:"out"`
}

type Out struct {
	Res       string   `json:"res"`
	Value     string   `json:"value"`
	Line      int      `json:"line"`
	Pos       int      `json:"pos"`
	Top       int      `json:"top"`
	Height    int      `json:"height"`
	Rows      int      `json:"rows"`
	CRow      int      `json:"crow"`
	CCol      int      `json:"ccol"`
	Selecting bool     `json:"selecting"`
	Selection string   `json:"selection"`
	Empty     bool     `json:"empty"`
	Width     int      `json:"width"`
	Screen    []string `json:"screen"`
	ShowX     int      `json:"show_x"`
	ShowY     int      `json:"show_y"`
	View      string   `json:"view"`
}

// screen records what Draw leaves in each cell, and the cursor it shows.
type screen struct {
	cells        map[[2]int]string
	showX, showY int
}

func (s *screen) SetContent(x, y int, primary rune, combining []rune, style tcell.Style) {
	fg, bg, attrs := style.Decompose()
	s.cells[[2]int{x, y}] = fmt.Sprintf("%s\x1f%d/%d/%d", string(primary)+string(combining), uint64(fg), uint64(bg), attrs)
}

func (s *screen) ShowCursor(x, y int) { s.showX, s.showY = x, y }

// The pieces text is made of.
var pieces = []string{
	"a", "b", "d", "f", "x", "the", "quick", "brown", "fox", "abcdefghijklmnopqrstuvwxyz", " ", " ", " ", "  ",
	".", ",", "-", "'", "漢字", "한", "ｶ", "Ａ", "é", "ạ̈", "👍", "👍🏽", "🏽", "👨‍👩‍👧",
	"🇯🇵", "🇺", "❤️", "☺", "1️⃣", "🏳️‍🌈", "​", "‍", "️", "±", "①", "…",
	"\t", "\x1b", "\x07", "\x7f", "\u0085", "\r\n", "\r", "\n", "\n", "‮", "⁦", " ", "　",
	"⟦tmux.window⟧", "⟦a-b.c-d.e⟧", "⟦bad⟧", "⟦", "⟧", "\U0001FAE9", "\U0001FA89", "\U00010D50", "ア゙",
}

func text(rng *rand.Rand, most int) string {
	var b strings.Builder
	for range rng.IntN(most + 1) {
		b.WriteString(pieces[rng.IntN(len(pieces))])
	}
	return b.String()
}

// A character to type: one piece's first character.
func char(rng *rand.Rand) rune {
	return []rune(pieces[rng.IntN(len(pieces))])[0]
}

var keys = []tcell.Key{
	tcell.KeyRune, tcell.KeyRune, tcell.KeyRune, tcell.KeyRune, tcell.KeyRune, tcell.KeyRune, tcell.KeyEnter,
	tcell.KeyCtrlJ, tcell.KeyBackspace, tcell.KeyBackspace2, tcell.KeyCtrlW, tcell.KeyDelete, tcell.KeyCtrlD,
	tcell.KeyCtrlK, tcell.KeyCtrlU, tcell.KeyLeft, tcell.KeyLeft, tcell.KeyRight, tcell.KeyRight, tcell.KeyUp,
	tcell.KeyDown, tcell.KeyHome, tcell.KeyCtrlA, tcell.KeyEnd, tcell.KeyCtrlE, tcell.KeyCtrlZ, tcell.KeyCtrlY,
	tcell.KeyEsc, tcell.KeyTab, tcell.KeyPgUp, tcell.KeyPgDn, tcell.KeyF1, tcell.KeyCtrlC, tcell.KeyInsert,
}

var names = []string{composer.NewLine, composer.NextParagraph, composer.PreviousParagraph, composer.Undo, composer.Redo, "nothing", ""}

var colors = []tcell.Color{tcell.ColorDefault, tcell.ColorRed, tcell.ColorWhite, tcell.Color236, tcell.ColorOrange,
	tcell.NewRGBColor(1, 2, 3), tcell.ColorReset, tcell.Color(1<<63 | 1<<32 | 5)}

func style(rng *rand.Rand) tcell.Style {
	if rng.IntN(3) == 0 {
		return tcell.StyleDefault
	}
	return tcell.StyleDefault.Foreground(colors[rng.IntN(len(colors))]).Background(colors[rng.IntN(len(colors))]).
		Attributes(tcell.AttrMask(rng.IntN(128)))
}

func record(b *composer.Box, st composer.Styles, x, y int, focus bool, res string) Out {
	line, pos := b.Position()
	crow, ccol := b.Cursor()
	s := &screen{cells: map[[2]int]string{}, showX: -99, showY: -99}
	b.Draw(s, x, y, st, true)
	var rows []string
	for r := range b.Height() {
		var cs []string
		for c := range b.Width() {
			cs = append(cs, s.cells[[2]int{x + c, y + r}])
			delete(s.cells, [2]int{x + c, y + r})
		}
		rows = append(rows, strings.Join(cs, "\x1e"))
	}
	if len(s.cells) > 0 {
		rows = append(rows, fmt.Sprintf("outside the box: %v", s.cells))
	}
	return Out{res, b.Value(), line, pos, b.Top(), b.Height(), b.Rows(), crow, ccol, b.Selecting(), b.Selection(),
		b.Empty(), b.Width(), rows, s.showX, s.showY, b.View(st, focus)}
}

func session(seed uint64, steps int) Session {
	rng := rand.New(rand.NewPCG(seed, 95))
	ss := Session{Seed: seed, MaxRows: rng.IntN(8) - 1, Width: rng.IntN(30) - 1, Atoms: rng.IntN(3) > 0,
		Place: text(rng, 3), X: rng.IntN(3), Y: rng.IntN(3)}
	var sts [5]tcell.Style
	for i := range sts {
		sts[i] = style(rng)
		fg, bg, a := sts[i].Decompose()
		ss.Styles[i] = [3]uint64{uint64(fg), uint64(bg), uint64(a)}
	}
	st := composer.Styles{Text: sts[0], Placeholder: sts[1], Cursor: sts[2], Atom: sts[3], Selection: sts[4], PlaceholderText: ss.Place}
	b := composer.New(ss.MaxRows)
	b.SetWidth(ss.Width)
	if ss.Atoms {
		b.SetAtoms(marked)
	}
	for range steps {
		var s Step
		// A step that panics (a bug in the Go) is recorded as "panic", and the session
		// ends there: the Rust must fail at the same step.
		if !run(func() { step(rng, b, st, ss, &s) }) {
			s.Out = Out{Res: "panic", Screen: []string{}}
			ss.Steps = append(ss.Steps, s)
			break
		}
		ss.Steps = append(ss.Steps, s)
	}
	return ss
}

// run runs f, saying whether it finished without a panic.
func run(f func()) (ok bool) {
	defer func() {
		if recover() != nil {
			ok = false
		}
	}()
	f()
	return true
}

func step(rng *rand.Rand, b *composer.Box, st composer.Styles, ss Session, s *Step) {
	{
		res := ""
		switch n := rng.IntN(100); {
		case n < 60:
			k := keys[rng.IntN(len(keys))]
			var r rune
			if k == tcell.KeyRune {
				r = char(rng)
			}
			var m tcell.ModMask
			if rng.IntN(2) == 0 {
				m = tcell.ModMask(rng.IntN(8))
			}
			*s = Step{Op: "key", Key: int16(k), Rune: r, Mod: int16(m)}
			res = fmt.Sprint(b.Key(k, r, m))
		case n < 67:
			*s = Step{Op: "insert", Text: text(rng, 6)}
			b.Insert(s.Text)
		case n < 70:
			*s = Step{Op: "set_value", Text: text(rng, 20)}
			b.SetValue(s.Text)
		case n < 72:
			line, _ := b.Position()
			l := line + rng.IntN(3) - 1
			paras := strings.Split(b.Value(), "\n")
			p := paras[min(max(0, l), len(paras)-1)]
			start, end := floor(p, rng.IntN(len(p)+3)-1), floor(p, rng.IntN(len(p)+3)-1)
			*s = Step{Op: "replace", N: []int{l, start, end}, Text: text(rng, 3)}
			b.Replace(l, start, end, s.Text)
		case n < 75:
			*s = Step{Op: "set_position", N: []int{rng.IntN(5) - 1, rng.IntN(40) - 2}}
			b.SetPosition(s.N[0], s.N[1])
		case n < 77:
			*s = Step{Op: "set_width", N: []int{rng.IntN(30) - 1}}
			b.SetWidth(s.N[0])
		case n < 78:
			*s = Step{Op: "set_max_rows", N: []int{rng.IntN(8) - 1}}
			b.SetMaxRows(s.N[0])
		case n < 86:
			ops := []string{"click", "drag", "drag", "select_word", "select_line"}
			*s = Step{Op: ops[rng.IntN(len(ops))], N: []int{rng.IntN(b.Width()+4) - 2, rng.IntN(b.Height()+4) - 2}}
			switch s.Op {
			case "click":
				b.Click(s.N[0], s.N[1])
			case "drag":
				b.Drag(s.N[0], s.N[1])
			case "select_word":
				b.SelectWord(s.N[0], s.N[1])
			default:
				b.SelectLine(s.N[0], s.N[1])
			}
		case n < 88:
			*s = Step{Op: "cut"}
			res = b.Cut()
		case n < 90:
			*s = Step{Op: "select_all"}
			b.SelectAll()
		case n < 91:
			*s = Step{Op: "clear_selection"}
			b.ClearSelection()
		case n < 93:
			*s = Step{Op: "undo"}
			res = fmt.Sprint(b.Undo())
		case n < 94:
			*s = Step{Op: "redo"}
			res = fmt.Sprint(b.Redo())
		case n < 96:
			*s = Step{Op: "do", Text: names[rng.IntN(len(names))]}
			res = fmt.Sprint(b.Do(s.Text))
		case n < 97:
			*s = Step{Op: "move_to_end"}
			b.MoveToEnd()
		case n < 98:
			*s = Step{Op: "reset"}
			b.Reset()
		default:
			on := rng.IntN(2) == 0
			*s = Step{Op: "set_atoms", N: []int{map[bool]int{false: 0, true: 1}[on]}}
			if on {
				b.SetAtoms(marked)
			} else {
				b.SetAtoms(nil)
			}
		}
		s.Focus = rng.IntN(4) > 0
		s.Out = record(b, st, ss.X, ss.Y, s.Focus, res)
	}
}

// floor moves an offset inside a character back to its start; Replace given one
// cuts the character in Go and can't in Rust (the crate's one stated difference).
func floor(p string, i int) int {
	for i > 0 && i < len(p) && (p[i]&0xc0) == 0x80 {
		i--
	}
	return i
}

func main() {
	n := flag.Int("n", 300, "sessions")
	steps := flag.Int("steps", 60, "steps a session")
	out := flag.String("out", "cases.jsonl", "file to write")
	diff := flag.Bool("diff", false, "count the steps two recordings (the arguments) differ")
	flag.Parse()
	if *diff {
		diffFiles(flag.Arg(0), flag.Arg(1))
		return
	}
	f, err := os.Create(*out)
	if err != nil {
		panic(err)
	}
	w := bufio.NewWriter(f)
	enc := json.NewEncoder(w)
	enc.SetEscapeHTML(false)
	for i := range *n {
		if err := enc.Encode(session(uint64(i), *steps)); err != nil {
			panic(err)
		}
	}
	if err := w.Flush(); err != nil {
		panic(err)
	}
	f.Close()
}

func read(path string) []Session {
	f, err := os.Open(path)
	if err != nil {
		panic(err)
	}
	defer f.Close()
	var out []Session
	dec := json.NewDecoder(f)
	for dec.More() {
		var s Session
		if err := dec.Decode(&s); err != nil {
			panic(err)
		}
		out = append(out, s)
	}
	return out
}

func diffFiles(a, b string) {
	sa, sb := read(a), read(b)
	steps, differ, sessions := 0, 0, 0
	shown := 0
	for i := range sa {
		first := true
		for j := range sa[i].Steps {
			steps++
			x, _ := json.Marshal(sa[i].Steps[j].Out)
			y, _ := json.Marshal(sb[i].Steps[j].Out)
			if string(x) != string(y) {
				differ++
				if first {
					sessions++
					first = false
					if shown < 8 {
						shown++
						fmt.Printf("session %d step %d (%s %q):\n  %s\n  %s\n", i, j, sa[i].Steps[j].Op, sa[i].Steps[j].Text, x, y)
					}
				}
			}
		}
	}
	fmt.Printf("%d steps, %d differ, in %d of %d sessions\n", steps, differ, sessions, len(sa))
}
