// Package exit ends a command: a message on stderr and an exit status.
//
// A command's Main returns its status. Deep code may return an *Error or
// panic with one; Run turns either into the message and status. Any other
// panic is its message on stderr and status 1.
package exit

import (
	"errors"
	"fmt"
	"os"
)

// Error is a status, with Msg on stderr unless it is empty.
type Error struct {
	Code int
	Msg  string
}

func (e *Error) Error() string { return e.Msg }

// Fail is a message and status 1.
func Fail(format string, args ...any) *Error {
	return &Error{Code: 1, Msg: fmt.Sprintf(format, args...)}
}

// Code is a status without a message.
func Code(code int) *Error { return &Error{Code: code} }

// Report prints ERR and returns the status: an *Error's own; 1 for anything
// else.
func Report(prog string, err error) int {
	if err == nil {
		return 0
	}
	var e *Error
	if errors.As(err, &e) {
		if e.Msg != "" {
			fmt.Fprintln(os.Stderr, e.Msg)
		}
		return e.Code
	}
	fmt.Fprintf(os.Stderr, "%s: %s\n", prog, err)
	return 1
}

// Run calls MAIN and turns a panic into the message and status.
func Run(prog string, main func() int) (code int) {
	defer func() {
		if r := recover(); r != nil {
			err, ok := r.(error)
			if !ok {
				err = fmt.Errorf("%v", r)
			}
			code = Report(prog, err)
		}
	}()
	return main()
}
