// Package cli parses a command's arguments with the flag package, with the
// options before, between or after the other arguments. Wrong arguments end
// the command with status 2, and -h with 0.
package cli

import (
	"flag"
	"fmt"
	"slices"
	"strings"

	"win4wine/w4w/internal/exit"
)

// New makes the options of the command NAME, whose other arguments are
// ARGUMENTS in its usage.
func New(name, arguments, description string) *flag.FlagSet {
	fs := flag.NewFlagSet(name, flag.ContinueOnError)
	fs.Usage = func() {
		fmt.Fprintf(fs.Output(), "usage: %s [OPTION...] %s\n\n%s\n\n", name, arguments, strings.TrimSpace(description))
		fs.PrintDefaults()
	}
	return fs
}

// Command is the subcommand that ARGS start with, one of COMMANDS, and the
// rest of ARGS.
func Command(name, description string, args []string, commands ...string) (string, []string) {
	fs := New(name, strings.Join(commands, "|")+" ...", description)
	if len(args) > 0 && slices.Contains(commands, args[0]) {
		return args[0], args[1:]
	}
	Parse(fs, args, 0, -1) // -h
	Fail(fs, "no command, or an unknown one")
	return "", nil
}

// Choice is the option NAME, one of CHOICES or VALUE when not given.
func Choice(fs *flag.FlagSet, name, value, usage string, choices ...string) *string {
	fs.Func(name, usage+" ("+strings.Join(choices, ", ")+")", func(s string) error {
		if !slices.Contains(choices, s) {
			return fmt.Errorf("choose from %s", strings.Join(choices, ", "))
		}
		value = s
		return nil
	})
	return &value
}

// Parse sets the options and returns the other arguments: LEAST to MOST of
// them, or any number from LEAST when MOST is negative.
func Parse(fs *flag.FlagSet, args []string, least, most int) []string {
	var others []string
	for ended := false; !ended && len(args) > 0; {
		if err := fs.Parse(args); err == flag.ErrHelp {
			panic(exit.Code(0))
		} else if err != nil {
			panic(&exit.Error{Code: 2, Msg: err.Error()}) // again, below the usage
		}
		read := len(args) - fs.NArg()
		ended = read > 0 && args[read-1] == "--"
		args = fs.Args()
		if !ended && len(args) > 0 {
			others, args = append(others, args[0]), args[1:]
		}
	}
	others = append(others, args...)
	if len(others) < least || most >= 0 && len(others) > most {
		Fail(fs, "wrong number of arguments")
	}
	return others
}

// Fail ends the command for wrong arguments.
func Fail(fs *flag.FlagSet, message string) {
	fs.Usage()
	panic(&exit.Error{Code: 2, Msg: message})
}
