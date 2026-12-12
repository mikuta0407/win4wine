// Package exit ends a command as Python's SystemExit and uncaught
// exceptions end a script: a message on stderr and an exit status.
//
// A command's Main returns its status. Deep code that would raise
// SystemExit in Python may return an *Error (or panic with one); Run turns
// either into the message and status. Any other panic is an uncaught
// exception: its message on stderr, status 1.
package exit

import (
	"errors"
	"fmt"
	"io/fs"
	"os"
	"strings"
	"syscall"
)

// Error is SystemExit: Code with Msg on stderr (Msg may be empty).
type Error struct {
	Code int
	Msg  string
}

func (e *Error) Error() string { return e.Msg }

// Fail is SystemExit(message): status 1.
func Fail(format string, args ...any) *Error {
	return &Error{Code: 1, Msg: fmt.Sprintf(format, args...)}
}

// Code is SystemExit(code) or sys.exit(code) without a message.
func Code(code int) *Error { return &Error{Code: code} }

// Report prints ERR as Python would end with it and returns the status:
// an *Error's own; 1 for anything else.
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
	fmt.Fprintf(os.Stderr, "%s: %s\n", prog, OSError(err))
	return 1
}

// Run calls MAIN and turns a panic into Python's ending: an *Error's message
// and status, or any other value's message and status 1.
func Run(prog string, main func() int) (code int) {
	defer func() {
		if r := recover(); r != nil {
			switch v := r.(type) {
			case *Error:
				if v.Msg != "" {
					fmt.Fprintln(os.Stderr, v.Msg)
				}
				code = v.Code
			case error:
				fmt.Fprintf(os.Stderr, "%s: %s\n", prog, OSError(v))
				code = 1
			default:
				fmt.Fprintf(os.Stderr, "%s: %v\n", prog, v)
				code = 1
			}
		}
	}()
	return main()
}

// OSError formats an error as str() of Python's OSError where it is one:
// "[Errno 2] No such file or directory: 'PATH'".
func OSError(err error) string {
	var pe *fs.PathError
	var errno syscall.Errno
	if errors.As(err, &pe) && errors.As(pe.Err, &errno) {
		return fmt.Sprintf("[Errno %d] %s: %s", int(errno), Strerror(errno), quote(pe.Path))
	}
	var le *os.LinkError
	if errors.As(err, &le) && errors.As(le.Err, &errno) {
		return fmt.Sprintf("[Errno %d] %s: %s -> %s", int(errno), Strerror(errno), quote(le.Old), quote(le.New))
	}
	if errors.As(err, &errno) {
		return fmt.Sprintf("[Errno %d] %s", int(errno), Strerror(errno))
	}
	return err.Error()
}

// Strerror is the C library's text of an errno (Go's, capitalized).
func Strerror(errno syscall.Errno) string {
	s := errno.Error()
	if s == "" {
		return s
	}
	return strings.ToUpper(s[:1]) + s[1:]
}

func quote(s string) string {
	if strings.Contains(s, "'") && !strings.Contains(s, "\"") {
		return "\"" + s + "\""
	}
	return "'" + strings.ReplaceAll(s, "'", "\\'") + "'"
}
