// Package argparse parses command lines as Python's argparse does (3.13+):
// optionals and positionals in any order, nargs None/?/*/+/N, store,
// store_true and append actions, choices, defaults, abbreviated long
// options, "--", subparsers, and its error messages ("usage: ..." and
// "PROG: error: ..." on stderr, status 2). -h/--help prints a help text
// that follows argparse's layout (not byte for byte).
//
// Parse returns a Namespace or an *exit.Error to return from Main
// (status 2 on errors, 0 after --help).
package argparse

import (
	"fmt"
	"os"
	"regexp"
	"strconv"
	"strings"

	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/pystr"
)

// Actions.
const (
	Store     = "store"
	StoreTrue = "store_true"
	Append    = "append"
	Help      = "help"
	parsers   = "parsers"
)

// TypeError is argparse.ArgumentTypeError: its message is shown as it is.
type TypeError struct{ Msg string }

func (e *TypeError) Error() string { return e.Msg }

// Arg describes one argument, as add_argument's keywords.
type Arg struct {
	Dest     string                    // default: from the name
	Action   string                    // default Store
	Nargs    string                    // "", "?", "*", "+" or a number
	Choices  []string                  // allowed values
	Default  any                       // string, bool, []string or nil
	Type     func(string) (any, error) // converts a value (default: the string)
	TypeName string                    // name in "invalid NAME value" (default the dest)
	Metavar  string                    // name in usage and help
	Help     string                    // help text
	Required bool                      // for optionals
	names    []string                  // option strings, or the positional's name
	parser   map[string]*Parser        // subparsers
	order    []string                  // subparser names in order
	helps    map[string]string         // subparser help
	sub      *Parser                   // parent of subparsers (for Prog)
}

func (a *Arg) optional() bool { return len(a.names) > 0 && strings.HasPrefix(a.names[0], "-") }

// Parser is an ArgumentParser.
type Parser struct {
	Prog        string
	Description string
	actions     []*Arg
	options     map[string]*Arg
	positionals []*Arg
}

// New makes a parser with -h/--help.
func New(prog, description string) *Parser {
	p := &Parser{Prog: prog, Description: description, options: map[string]*Arg{}}
	p.Add([]string{"-h", "--help"}, Arg{Action: Help, Help: "show this help message and exit"})
	return p
}

// Add is add_argument(*NAMES, **arg).
func (p *Parser) Add(names []string, arg Arg) *Arg {
	a := arg
	a.names = names
	if a.Action == "" {
		a.Action = Store
	}
	if a.Dest == "" {
		if a.optional() {
			long := names[0]
			for _, n := range names {
				if strings.HasPrefix(n, "--") {
					long = n
					break
				}
			}
			a.Dest = strings.ReplaceAll(strings.TrimLeft(long, "-"), "-", "_")
		} else {
			a.Dest = names[0]
		}
	}
	if a.Action == StoreTrue && a.Default == nil {
		a.Default = false
	}
	if a.Action == StoreTrue || a.Action == Help {
		a.Nargs = "0"
	}
	if !a.optional() && (a.Nargs == "" || a.Nargs == "+") {
		a.Required = true
	}
	p.actions = append(p.actions, &a)
	if a.optional() {
		for _, n := range names {
			p.options[n] = &a
		}
	} else {
		p.positionals = append(p.positionals, &a)
	}
	return &a
}

// Positional is Add([]string{name}, arg).
func (p *Parser) Positional(name string, arg Arg) *Arg { return p.Add([]string{name}, arg) }

// Option is Add(names, arg) for an optional.
func (p *Parser) Option(arg Arg, names ...string) *Arg { return p.Add(names, arg) }

// Subparsers is add_subparsers(dest=DEST, required=REQUIRED).
func (p *Parser) Subparsers(dest string, required bool) *Arg {
	a := p.Add([]string{dest}, Arg{Dest: dest, Action: parsers, Nargs: "A...", Required: required})
	a.Required = required
	a.parser = map[string]*Parser{}
	a.helps = map[string]string{}
	a.sub = p
	return a
}

// AddParser adds a subcommand to subparsers made by Subparsers.
func (a *Arg) AddParser(name, help string) *Parser {
	sub := New(a.sub.Prog+" "+name, help)
	a.parser[name] = sub
	a.order = append(a.order, name)
	a.helps[name] = help
	a.Choices = append(a.Choices, name)
	return sub
}

// Namespace holds the parsed values by dest.
type Namespace map[string]any

// String is the value of DEST as a string ("" for None).
func (n Namespace) String(dest string) string {
	s, _ := n[dest].(string)
	return s
}

// Bool is the value of a store_true DEST.
func (n Namespace) Bool(dest string) bool {
	b, _ := n[dest].(bool)
	return b
}

// Strings is the value of a list DEST (nargs */+ or append).
func (n Namespace) Strings(dest string) []string {
	s, _ := n[dest].([]string)
	return s
}

// IsSet is whether DEST is not None.
func (n Namespace) IsSet(dest string) bool { return n[dest] != nil }

type parseError struct{ msg string }

func (e *parseError) Error() string { return e.msg }

func errorf(format string, args ...any) { panic(&parseError{fmt.Sprintf(format, args...)}) }

// Parse is parse_args(ARGS).
func (p *Parser) Parse(args []string) (ns Namespace, failure *exit.Error) {
	target := p
	defer func() {
		if r := recover(); r != nil {
			switch e := r.(type) {
			case *parseError:
				fmt.Fprint(os.Stderr, target.usage())
				fmt.Fprintf(os.Stderr, "%s: error: %s\n", target.Prog, e.msg)
				ns, failure = nil, exit.Code(2)
			case *helpExit:
				fmt.Print(e.parser.help())
				ns, failure = nil, exit.Code(0)
			case *subError:
				target = e.parser
				fmt.Fprint(os.Stderr, target.usage())
				fmt.Fprintf(os.Stderr, "%s: error: %s\n", target.Prog, e.msg)
				ns, failure = nil, exit.Code(2)
			default:
				panic(r)
			}
		}
	}()
	ns = Namespace{}
	extras := p.parseKnown(args, ns)
	if len(extras) > 0 {
		errorf("unrecognized arguments: %s", strings.Join(extras, " "))
	}
	return ns, nil
}

type helpExit struct{ parser *Parser }

type subError struct {
	parser *Parser
	msg    string
}

var negative = regexp.MustCompile(`^-\d+$|^-\d*\.\d+$`)

type optionTuple struct {
	action   *Arg
	option   string
	explicit *string
}

func (p *Parser) parseOptional(arg string) *optionTuple {
	if arg == "" || arg[0] != '-' {
		return nil
	}
	if a, ok := p.options[arg]; ok {
		return &optionTuple{a, arg, nil}
	}
	if len(arg) == 1 {
		return nil
	}
	if name, value, ok := strings.Cut(arg, "="); ok {
		if a, ok := p.options[name]; ok {
			return &optionTuple{a, name, &value}
		}
	}
	tuples := p.optionTuples(arg)
	if len(tuples) > 1 {
		var names []string
		for _, t := range tuples {
			names = append(names, t.option)
		}
		errorf("ambiguous option: %s could match %s", arg, strings.Join(names, ", "))
	}
	if len(tuples) == 1 {
		return &tuples[0]
	}
	if negative.MatchString(arg) {
		return nil
	}
	if strings.Contains(arg, " ") {
		return nil
	}
	return &optionTuple{nil, arg, nil}
}

func (p *Parser) optionTuples(arg string) []optionTuple {
	var out []optionTuple
	if strings.HasPrefix(arg, "--") {
		prefix, value, has := strings.Cut(arg, "=")
		for _, a := range p.actions {
			for _, name := range a.names {
				if a.optional() && strings.HasPrefix(name, prefix) {
					t := optionTuple{a, name, nil}
					if has {
						v := value
						t.explicit = &v
					}
					out = append(out, t)
				}
			}
		}
		return out
	}
	// A single dash: an option of one character with its value attached
	// (-wVALUE), or a long option given with one dash.
	short := arg[:2]
	for _, a := range p.actions {
		for _, name := range a.names {
			if !a.optional() {
				continue
			}
			if name == short && len(arg) > 2 {
				v := arg[2:]
				out = append(out, optionTuple{a, name, &v})
			} else if strings.HasPrefix(name, arg) {
				out = append(out, optionTuple{a, name, nil})
			}
		}
	}
	return out
}

func nargsPattern(a *Arg) string {
	var pattern string
	switch a.Nargs {
	case "":
		pattern = "(-*A-*)"
	case "?":
		pattern = "(-*A?-*)"
	case "*":
		pattern = "(-*[A-]*)"
	case "+":
		pattern = "(-*A[A-]*)"
	case "A...":
		pattern = "(-*A[-AO]*)"
	default:
		n, _ := strconv.Atoi(a.Nargs)
		pattern = "(-*" + strings.Join(strings.Split(strings.Repeat("A", n), ""), "-*") + "-*)"
	}
	if a.optional() {
		pattern = strings.ReplaceAll(strings.ReplaceAll(pattern, "-*", ""), "-", "")
	}
	return pattern
}

func (p *Parser) name(a *Arg) string {
	if a.optional() {
		return strings.Join(a.names, "/")
	}
	if a.Metavar != "" {
		return a.Metavar
	}
	return a.Dest
}

func (p *Parser) matchArgument(a *Arg, pattern string) int {
	m := regexp.MustCompile("^" + nargsPattern(a)).FindStringSubmatch(pattern)
	if m == nil {
		var msg string
		switch a.Nargs {
		case "":
			msg = "expected one argument"
		case "?":
			msg = "expected at most one argument"
		case "+":
			msg = "expected at least one argument"
		default:
			n, _ := strconv.Atoi(a.Nargs)
			if n == 1 {
				msg = "expected 1 argument"
			} else {
				msg = fmt.Sprintf("expected %d arguments", n)
			}
		}
		errorf("argument %s: %s", p.name(a), msg)
	}
	return len(m[1])
}

func (p *Parser) matchPartial(actions []*Arg, pattern string) []int {
	for i := len(actions); i > 0; i-- {
		var b strings.Builder
		b.WriteString("^")
		for _, a := range actions[:i] {
			b.WriteString(nargsPattern(a))
		}
		re := regexp.MustCompile(b.String())
		m := re.FindStringSubmatchIndex(pattern)
		if m == nil {
			continue
		}
		var result []int
		for g := 1; g < len(m)/2; g++ {
			result = append(result, m[2*g+1]-m[2*g])
		}
		if m[1] < len(pattern) && pattern[m[1]] == 'O' {
			for len(result) > 0 && result[len(result)-1] == 0 {
				result = result[:len(result)-1]
			}
		}
		return result
	}
	return nil
}

func (p *Parser) parseKnown(args []string, ns Namespace) []string {
	for _, a := range p.actions {
		if a.Action == Help {
			continue
		}
		if _, ok := ns[a.Dest]; !ok {
			ns[a.Dest] = a.Default
		}
	}
	tuples := map[int]*optionTuple{}
	var pattern strings.Builder
	for i, arg := range args {
		if arg == "--" {
			pattern.WriteByte('-')
			for range args[i+1:] {
				pattern.WriteByte('A')
			}
			break
		}
		if t := p.parseOptional(arg); t != nil {
			tuples[i] = t
			pattern.WriteByte('O')
		} else {
			pattern.WriteByte('A')
		}
	}
	patterns := pattern.String()
	seen := map[*Arg]bool{}
	var extras []string
	positionals := append([]*Arg(nil), p.positionals...)

	take := func(a *Arg, values []string, option string) {
		seen[a] = true
		p.takeAction(a, values, option, ns, &extras)
	}
	consumePositionals := func(start int) int {
		counts := p.matchPartial(positionals, patterns[start:])
		for i, count := range counts {
			a := positionals[i]
			values := append([]string(nil), args[start:start+count]...)
			if a.Nargs == "A..." {
				if patterns[start] == '-' {
					values = values[1:]
				}
			} else if strings.Contains(patterns[start:start+count], "-") {
				for k, v := range values {
					if v == "--" {
						values = append(values[:k], values[k+1:]...)
						break
					}
				}
			}
			start += count
			take(a, values, "")
		}
		positionals = positionals[len(counts):]
		return start
	}
	consumeOptional := func(start int) int {
		t := tuples[start]
		if t.action == nil {
			extras = append(extras, args[start])
			return start + 1
		}
		a := t.action
		if t.explicit != nil {
			count := p.matchArgument(a, "A")
			if count == 1 {
				take(a, []string{*t.explicit}, t.option)
				return start + 1
			}
			if count == 0 && t.option[1] != '-' && *t.explicit != "" {
				// -xyz: flags of one character together are not used here.
				errorf("argument %s: ignored explicit argument %s", p.name(a), pystr.Repr(*t.explicit))
			}
			errorf("argument %s: ignored explicit argument %s", p.name(a), pystr.Repr(*t.explicit))
		}
		begin := start + 1
		count := p.matchArgument(a, patterns[begin:])
		take(a, args[begin:begin+count], t.option)
		return begin + count
	}

	maxOption := -1
	for i := range tuples {
		if i > maxOption {
			maxOption = i
		}
	}
	start := 0
	for start <= maxOption {
		next := -1
		for i := range tuples {
			if i >= start && (next < 0 || i < next) {
				next = i
			}
		}
		if start != next {
			end := consumePositionals(start)
			if end > start {
				start = end
				continue
			}
			start = end
		}
		if _, ok := tuples[start]; !ok {
			extras = append(extras, args[start:next]...)
			start = next
		}
		start = consumeOptional(start)
	}
	stop := consumePositionals(start)
	extras = append(extras, args[stop:]...)

	var required []string
	for _, a := range p.actions {
		if !seen[a] && a.Required {
			if a.Action == parsers && a.Metavar == "" && a.Dest == "" {
				required = append(required, "{"+strings.Join(a.Choices, ",")+"}")
			} else {
				required = append(required, p.name(a))
			}
		}
	}
	if len(required) > 0 {
		errorf("the following arguments are required: %s", strings.Join(required, ", "))
	}
	// A string default goes through the type, as argparse does.
	for _, a := range p.actions {
		if !seen[a] && a.Type != nil {
			if s, ok := a.Default.(string); ok && ns[a.Dest] == a.Default {
				ns[a.Dest] = p.convert(a, s)
			}
		}
	}
	return extras
}

func (p *Parser) convert(a *Arg, s string) any {
	if a.Type == nil {
		return s
	}
	v, err := a.Type(s)
	if err != nil {
		if te, ok := err.(*TypeError); ok {
			errorf("argument %s: %s", p.name(a), te.Msg)
		}
		name := a.TypeName
		if name == "" {
			name = a.Dest
		}
		errorf("argument %s: invalid %s value: %s", p.name(a), name, pystr.Repr(s))
	}
	return v
}

func (p *Parser) check(a *Arg, value string) {
	if len(a.Choices) == 0 {
		return
	}
	for _, c := range a.Choices {
		if c == value {
			return
		}
	}
	errorf("argument %s: invalid choice: %s (choose from %s)", p.name(a), pystr.Repr(value), strings.Join(a.Choices, ", "))
}

func (p *Parser) takeAction(a *Arg, values []string, option string, ns Namespace, extras *[]string) {
	switch a.Action {
	case Help:
		panic(&helpExit{p})
	case StoreTrue:
		ns[a.Dest] = true
		return
	case parsers:
		name := values[0]
		p.check(a, name)
		ns[a.Dest] = name
		sub := a.parser[name]
		func() {
			defer func() {
				if r := recover(); r != nil {
					if e, ok := r.(*parseError); ok {
						panic(&subError{sub, e.msg})
					}
					panic(r)
				}
			}()
			subns := Namespace{}
			rest := sub.parseKnown(values[1:], subns)
			for k, v := range subns {
				ns[k] = v
			}
			*extras = append(*extras, rest...)
		}()
		return
	}
	var value any
	switch {
	case len(values) == 0 && a.Nargs == "?":
		value = a.Default
		if s, ok := value.(string); ok {
			value = p.convert(a, s)
			p.check(a, s)
		}
	case len(values) == 0 && a.Nargs == "*" && !a.optional():
		if a.Default != nil {
			value = a.Default
		} else {
			value = []string{}
		}
	case a.Nargs == "" || a.Nargs == "?":
		value = p.convert(a, values[0])
		p.check(a, values[0])
	default:
		list := make([]string, len(values))
		var converted []any
		for i, v := range values {
			c := p.convert(a, v)
			p.check(a, v)
			if s, ok := c.(string); ok {
				list[i] = s
			} else {
				converted = append(converted, c)
			}
		}
		if converted != nil {
			value = converted
		} else {
			value = list
		}
	}
	if a.Action == Append {
		old, _ := ns[a.Dest].([]string)
		s, _ := value.(string)
		ns[a.Dest] = append(append([]string(nil), old...), s)
		return
	}
	ns[a.Dest] = value
}

func (a *Arg) metavar() string {
	if a.Metavar != "" {
		return a.Metavar
	}
	if len(a.Choices) > 0 && a.Action != parsers {
		return "{" + strings.Join(a.Choices, ",") + "}"
	}
	if a.Action == parsers {
		return "{" + strings.Join(a.Choices, ",") + "}"
	}
	if a.optional() {
		return strings.ToUpper(a.Dest)
	}
	return a.Dest
}

func (a *Arg) format() string {
	m := a.metavar()
	switch a.Nargs {
	case "0":
		return ""
	case "":
		return m
	case "?":
		return "[" + m + "]"
	case "*":
		return "[" + m + " ...]"
	case "+":
		return m + " [" + m + " ...]"
	case "A...":
		return m + " ..."
	}
	n, _ := strconv.Atoi(a.Nargs)
	return strings.TrimSpace(strings.Repeat(m+" ", n))
}

func (p *Parser) usage() string {
	parts := []string{"usage:", p.Prog}
	for _, a := range p.actions {
		if !a.optional() {
			continue
		}
		s := a.names[0]
		if f := a.format(); f != "" {
			s += " " + f
		}
		if !a.Required {
			s = "[" + s + "]"
		}
		parts = append(parts, s)
	}
	for _, a := range p.positionals {
		parts = append(parts, a.format())
	}
	return strings.Join(parts, " ") + "\n"
}

func (p *Parser) help() string {
	var b strings.Builder
	b.WriteString(p.usage())
	if p.Description != "" {
		b.WriteString("\n" + strings.TrimRight(p.Description, "\n") + "\n")
	}
	if len(p.positionals) > 0 {
		b.WriteString("\npositional arguments:\n")
		for _, a := range p.positionals {
			line := "  " + a.metavar()
			if a.Help != "" {
				line = fmt.Sprintf("%-22s  %s", line, a.Help)
			}
			b.WriteString(line + "\n")
			if a.Action == parsers {
				for _, name := range a.order {
					line := "    " + name
					if h := a.helps[name]; h != "" {
						line = fmt.Sprintf("%-22s  %s", line, h)
					}
					b.WriteString(line + "\n")
				}
			}
		}
	}
	b.WriteString("\noptions:\n")
	for _, a := range p.actions {
		if !a.optional() {
			continue
		}
		var names []string
		for _, n := range a.names {
			if f := a.format(); f != "" {
				names = append(names, n+" "+f)
			} else {
				names = append(names, n)
			}
		}
		line := "  " + strings.Join(names, ", ")
		if a.Help != "" {
			if len(line) <= 22 {
				line = fmt.Sprintf("%-22s  %s", line, a.Help)
			} else {
				line += "\n" + strings.Repeat(" ", 24) + a.Help
			}
		}
		b.WriteString(line + "\n")
	}
	return b.String()
}

// Error prints the usage and "PROG: error: MSG" and returns status 2, as
// parser.error(MSG).
func (p *Parser) Error(msg string) *exit.Error {
	fmt.Fprint(os.Stderr, p.usage())
	fmt.Fprintf(os.Stderr, "%s: error: %s\n", p.Prog, msg)
	return exit.Code(2)
}
