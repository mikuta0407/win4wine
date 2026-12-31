# w4w

One Go binary for win4wine's tools. They were Python scripts once: each
subcommand took the place of one, with the same options and the same results
(exit status, installed files and registry contents). `w4w` with no argument
lists the subcommands.

    w4w/build.sh          builds CHECKOUT/.local/bin/w4w
    w4w/build.sh --path   the same, quietly, and prints the binary's path
    w4w/build.sh --go     the Go it builds with: `go` of PATH, or a newer /usr/lib/go-1.N
                          where that one is older than go.mod asks (Ubuntu 24.04)

The packages' tests are Go tests (`go test ./...`, no Wine: the prefix code
runs a stand-in wine, internal/testkit). tests/ has the integration tests;
those of w4w run .local/bin/w4w (tests/lib/w4w.py builds it).

## Rules

- Go standard library only. Go 1.24 APIs only (go.mod says `go 1.24`), even
  when a newer toolchain is installed. Build with `GOTOOLCHAIN=local
  CGO_ENABLED=0` (build.sh does).
- It must build and run on linux amd64, 386 and arm64, from source with the
  user's own toolchain:
  - no `unsafe`, no assembly, no per-architecture files. Use the portable
    wrappers of the syscall package (syscall.Getxattr, syscall.Setxattr, ...)
    or a program (progress asks `stty` for the terminal). There is no
    `unsafe` anywhere in w4w; keep it that way.
  - `int` is 32 bits on 386. Use int64, uint32 or uint64 for values from
    binary formats (hive cells, PE headers and resources, ISO offsets, file
    sizes over 2 GB), for DWORD and QWORD registry values and for counts
    read from files. pe.Slice treats a negative bound as one that overflowed
    (past the end).
- Before each commit:

      gofmt -l .                       # prints nothing
      go vet ./... && go test ./...
      GOOS=linux GOARCH=386 go vet ./... && GOARCH=386 go build ./...
      GOOS=linux GOARCH=arm64 go vet ./... && GOARCH=arm64 go build ./...

  and run the tests at least once with a 386 binary (`GOARCH=386 go test
  ./...` runs on an amd64 host). A 386 binary outside CHECKOUT/.local/bin
  needs `W4W_ROOT=CHECKOUT`.
- Keep the behavior: the options, the exit statuses and the files and registry
  contents written. The wording of messages and the layout of JSON files may
  change. Check a change to the rest on real inputs (same files with cmp, the
  .reg text or `wine reg export` of the prefixes). On an error w4w prints one
  line, `w4w CMD: message`.
- No Microsoft data in the repository, test fixtures included: tests that
  need real files read the user's local media under .local/ (or a folder an
  environment variable names) and skip without it. testkit.VersionPE makes
  a PE file with a version resource in a given language, without data.

## Layout

    main.go                     the subcommand table (name, about, Main)
    internal/<name>/            one package per command or shared part
    internal/testkit/           for the tests: a stand-in wine, a PE file
    testdata/deccmp/            cp932/cp1252/UTF-8 decoding, for the codecs

A command package has `func Main(args []string) int`; main.go runs it as
`exit.Run("w4w "+name, ...)`, which turns a panic into a message and a status (see
exit below). Packages other commands use (xpreg, registry, samefile, media,
hive, manifests, ...) export the functions they call.

## Shared helpers

- winerun runs Wine and other programs: `Run`, `Output` (`Opts`: Env, Check,
  Timeout, ...), `Env`, `EnvOr`, `WindowsPath`, `LoginName`, and `Root()`, the
  checkout: `$W4W_ROOT`, else two folders above the binary.
- exit: `exit.Fail(format, ...)` is a message and status 1, `exit.Code(n)` a
  status. Return `exit.Report(prog, err)` from Main, or panic with either from
  deep code. Any other panic is its message on stderr and status 1, so code
  may panic where it cannot go on.
- cli: the flag package, with options before, between or after the other
  arguments (`New`, `Choice`, `Command`, `Parse`, `Fail`). Wrong arguments are
  status 2.
- files: file tests, copies (`Copy`, `Clone` with times and attributes,
  `CopyTree`), sorted listings (`List`, `Glob`), `Find` (without regard to
  case) and `Resolve`.
- jsonfile: reads and writes JSON files. Decode into a struct where the keys
  are known, into an `Object` where the others must be kept. Numbers in an
  `Object` are float64: use a struct with int64 for more than 53 bits.
- number: the numbers of INF files, manifests and .reg files.
- textenc: `Latin1`, `CP1252`, `CP932`, `GBK` (U+FFFD for bad data; the tables
  are the code page mappings, no Microsoft data), `Decode(data, name)`, UTF-8
  and UTF-16 (strict ones panic with a `*DecodeError`, the Replace ones do
  not), `WriteUTF16`, `Universal` (newlines) and `Lines`.
- omap: a map in the order of insertion, for anything that is printed or
  written in order. For lists that grow, store a pointer
  (`omap.Map[string, *[]string]`).
- xmltree: an XML document as a tree, names as "{namespace}local", UTF-16 too.
- pe (headers, sections, resources), hive (a reader of regf hives), xattr.
- samefile: whether a staged file is still its source's copy, remembered in the
  prefix; **call `samefile.Save()` before the command returns**.
- extract: what the four extractors share. They take TMPDIR for their temporary
  folders (Windows 7's install.wim is over 2 GB: keep it off a small tmpfs).
- shellprefix: what the shells' prefixes share: `Prefix` with `Run`, `Try`,
  `Call`, `Wait` and `Kill`, `Place` (through a temporary file of mode 0600,
  unless equal), `RegistryValues`, `RGlob`, `ReadText`, `WindowsC`.
- xputil: the same for the XP commands (create, stage, extras, migrate, pins),
  which call each other in-process.

## Pitfalls

- `textenc.Lines` ends a line at more than \n and \r (\v, \f, \x1c-\x1e, \x85,
  \u2028, \u2029), as INF files decoded as latin-1 need.
- media.ResourceIDs returns media.Named (-1) for a name. ResourcePayloads
  returns what it read so far together with an error.
- Root() depends on where the binary is; tests with a binary elsewhere set
  W4W_ROOT.
- `w4w hive-to-reg` stops (status 1, no output) on a SOFTWARE hive whose
  namespace keys lack a default or LocalizedString value, such as Windows 7's.
