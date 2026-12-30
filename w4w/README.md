# w4w

One Go binary for win4wine's tools. They were Python scripts once: each
subcommand took the place of one, with the same arguments and the same
results (stdout, exit status, files and registry contents, byte for byte),
and the scripts are gone. `w4w` with no argument lists the subcommands.

    w4w/build.sh          builds CHECKOUT/.local/bin/w4w
    w4w/build.sh --path   the same, quietly, and prints the binary's path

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
    (past the end), since the Python code never slices with negative bounds.
- Before each commit:

      gofmt -l .                       # prints nothing
      go vet ./... && go test ./...
      GOOS=linux GOARCH=386 go vet ./... && GOARCH=386 go build ./...
      GOOS=linux GOARCH=arm64 go vet ./... && GOARCH=arm64 go build ./...

  and run the tests at least once with a 386 binary (`GOARCH=386 go test
  ./...` runs on an amd64 host). A 386 binary outside CHECKOUT/.local/bin
  needs `W4W_ROOT=CHECKOUT`.
- Keep the behavior: what a command prints, its exit status and the files
  and registry it writes were verified byte for byte against the Python
  scripts it replaced. A change to them is a change of behavior: check it on
  real inputs (same files with cmp, the .reg text or `wine reg export` of
  the prefixes). On an error w4w prints one line, `w4w CMD: message`.
- No Microsoft data in the repository, test fixtures included: tests that
  need real files read the user's local media under .local/ (or a folder an
  environment variable names) and skip without it. testkit.VersionPE makes
  a PE file with a version resource in a given language, without data.

## Layout

    main.go                     the subcommand table (name, about, Main)
    internal/<name>/            one package per command or shared part
    internal/testkit/           for the tests: a stand-in wine, a PE file
    testdata/deccmp/            cp932/cp1252/UTF-8 decoding, for the codecs
    testdata/pixcmp/            pixbuf's pictures, to compare with GdkPixbuf

A command package has `func Main(args []string) int`; main.go runs it as
`exit.Run("w4w "+name, ...)`, which turns a panic into Python's ending (see
exit below). Packages other commands use (xpreg, registry, samefile, media,
hive, manifests, ...) export the functions they call.

## Shared helpers

### winerun: running programs and Wine

- `Root()`: the checkout (Python's `Path(__file__).resolve().parents[1]`):
  `$W4W_ROOT`, else two folders above the binary (CHECKOUT/.local/bin/w4w).
  Helpers under .local/ and repository files are found from it.
- `Run(Opts, cmd...) (status, error)` and `Output(Opts, cmd...) (stdout,
  status, error)` are subprocess.run. `Opts{Env, Check, Timeout, Quiet,
  Stdin, Stdout, Stderr, Dir, NoStdin}`. Check gives a `*CalledProcessError`
  for a nonzero status (its message is Python's), Timeout a
  `*TimeoutError`. A status killed by a signal is negative, as in Python.
- `Env(base, "K=V"...)` is `dict(os.environ, K=V)` (base nil: os.Environ());
  `Unset(env, names...)`, `Getenv(env, name)`.
- `Wine{Path, Env}`: `Run(args...)` (check=True, inherited stdio),
  `RunOpts`, `Server()` (`Path(wine).with_name('wineserver')`),
  `ResolvedServer()`, `ServerWait(check, timeout)` (`wineserver -w`),
  `ServerKill`, `Regedit(text, programs...)` (writes the .reg text as UTF-16
  to a temp file and runs `regedit /S`, C:\windows\syswow64\regedit.exe by
  default).
- `WindowsPath(p)` ("Z:" + backslashes), `RegFile`, `RegQuote`, `HexBytes`.
- `LoginName()`: pwd.getpwuid(os.getuid()).pw_name.

### exit: SystemExit and uncaught exceptions

- `exit.Fail(format, ...)` is `SystemExit(message)` (status 1),
  `exit.Code(n)` is `sys.exit(n)`. Return `exit.Report(prog, err)` from Main,
  or panic with the `*exit.Error` from deep code.
- Any other panic is an uncaught exception: its message on stderr, status 1.
  So code that would raise in Python may simply panic (a decode error, a
  KeyError), as long as no Python caller catches it.
- `exit.OSError(err)` formats an error as `str(OSError)`:
  `[Errno 2] No such file or directory: 'path'`. `exit.Strerror(errno)`.

### argparse

`argparse.New(prog, description)` (-h/--help added), then
`Option(Arg{...}, "--name", "-n")`, `Positional("name", Arg{...})` or
`Add(names, Arg)`, `Subparsers(dest, required).AddParser(name, help)`;
`Parse(args)` gives a Namespace (`String`, `Bool`, `Strings`, `IsSet`) or an
`*exit.Error` (usage and message on stderr, status 2, as Python). Arg has
Action (Store, StoreTrue, Append, Help), Nargs, Choices, Default, Type (a
converter returning `argparse.TypeError{Msg}` for argparse.ArgumentTypeError),
TypeName, Metavar, Help, Required. Abbreviated long options, `--opt=value`
and Python 3.13's matching rules work as in Python.

### Python's text semantics

- pystr: `SplitLines` (str.splitlines: also \v \f \x1c-\x1e \x85 \u2028
  \u2029, which matters for latin-1 decoded INFs), `Strip`/`LStrip`/
  `RStrip`/`StripChars`/`Fields` (Unicode whitespace as str.isspace, which
  includes \x1c-\x1f, \x85 and \xa0), `SplitN` (str.split with maxsplit),
  `Lower` (str.lower, U+0130 and final sigma included), `EqualFold`,
  `Slice(s, n)` (s[:n] in code points, negative n too), `Repr` (repr() of a
  str), `Sorted` (sorted() of strs: code point order).
- textenc: `Latin1`, `CP1252`, `CP932` (bytes.decode(..., 'replace');
  tables generated from Python's own codecs: the code page mappings, no
  Microsoft data), `Decode(data, name)`, `UTF8Replace`, `ReadUTF8Replace`,
  `UTF16`/`UTF16LE` (strict: panic with a `*DecodeError` where Python
  raises), `UTF16Replace`/`UTF16LEReplace`, `UTF16Bytes` (BOM + LE, as
  encode('utf-16')), `UTF16LEBytes`, `WriteUTF16(path, text)` (write_text(text,
  encoding='utf-16'); no newline translation on Linux), `Universal`
  (universal newlines of read_text()).
- pyint: `Parse(text, base)`/`ParseBig` are int(text, base): whitespace,
  sign, underscores, 0x/0o/0b with base 0, Unicode decimal digits; errors
  carry Python's ValueError message. `Must` panics with it.
- pyjson: `Object` (a dict: insertion order), `Dumps`, `DumpsIndent`,
  `DumpsOpts(v, Options{Indent, SortKeys, Unicode})` as json.dumps
  (ensure_ascii unless Unicode, which is ensure_ascii=False; ", " and ": ",
  indent=0 newlines, Python's float repr, NaN/Infinity);
  `Loads`/`Load`/`LoadObject` as json.loads (numbers stay json.Number,
  NaN/Infinity accepted, lone surrogates kept); `Quote`, `DecodeString`.
  Names that are not UTF-8 round-trip as \udc80-\udcff (surrogateescape).
- omap: `omap.New[K, V]()`, an ordered map (Set, Get, Has, SetDefault,
  Delete, Keys, Len, All). For `d.setdefault(k, []).append(x)` store a
  pointer (`omap.Map[string, *[]string]`) so the value can be changed in
  place.
- pypath: pathlib's `Join` (an absolute part starts over), `Clean`, `Name`,
  `Suffix`, `Parent`, `Parts`, `Resolve` (strict=False), `ResolveStrict`.
- pywalk: `Walk(top, fn(dir, *dirs, files))` is os.walk of Python 3.14:
  directory order as the file system gives it (not sorted), symbolic links
  to folders listed in dirs but not entered, and `*dirs` can be changed to
  prune, as `dirnames[:] = ...`.

### Formats

- pe: `Parse(data)` (headers, sections, resource RVA), `Offset(rva)` (the
  first section holding it), `LastOffset(rva)` (the last; one Python loop
  did that), `Entries(at)` (resource directory entries, named then IDs),
  `U16`/`U32`, `Slice` (Python's slice clamping).
- etree: `Parse`/`ParseBytes` as xml.etree.ElementTree: tags as
  "{namespace}local", `Get`, `Iter(tag)`, `FindAll`, `Find`, Text, Tail;
  UTF-16 and BOMs, attribute-value whitespace normalized as expat does.
- hive: a reader of regf hives (Open, Key, Subkeys, Values, Export,
  ValueLine).
- xattr: `Get`, `List`, `Set`, `Remove`, with follow true or false
  (os.getxattr(..., follow_symlinks=...)).
- samefile: whether a staged file is still its source's copy, remembered
  in the prefix; **call `samefile.Save()` before the command returns**
  (Python saved it at exit with atexit).

### The extractors

The extract package has what the extractors share: `Files(top)`
(sorted() of rglob's files: pathlib orders paths by their parts, not as
strings), `IterDir` (iterdir's unsorted order), `Run` (check=True,
stdout to /dev/null), `CopyFile`, `Entry` and `Manifest` (manifest.json),
`SetupSources` (TXTSETUP.SIF), `Compressed` (NAME.EX_) and `IsX86`.
They take TMPDIR for their temporary folders, as Python's tempfile does
(Windows 7's install.wim is over 2 GB: keep TMPDIR off a small tmpfs).

`w4w extract-vista` is extract-win7 with Windows Vista's names for what
differs (extractwin7/vista.go), and `w4w vista` is `w4w win7` with Vista's
marker, vista-shell.json, and settings (win7/vista.go). `w4w extract-win8`
and `w4w win8` are the same for Windows 8 (extractwin7/win8.go, win7/win8.go),
and `w4w extract-win81` and `w4w win81` for Windows 8.1 (extractwin7/win81.go,
win7/win8.go). Its media has the component manifests compressed: extract-win81
runs prefix/expand-manifests.c under Wine (`--wine`) to expand them.
`w4w extract-win10` and `w4w win10` are 8.1's for Windows 10 Enterprise 2015
LTSB (extractwin7/win10.go, win7/win8.go); its marker is
win10-shell.json. `w4w extract-win1507` and `w4w win1507` are the same for the
usual editions of version 1507, whose Store apps (Calculator, Alarms, Voice
Recorder) come along; the marker is win1507-shell.json.

`w4w extract-nt4` (extractnt4) takes Windows NT 4.0's shell from a Windows NT
Workstation 4.0 CD by its layout.inf and txtsetup.sif, and turns the hives'
and INFs' settings into .reg files. `w4w nt4` (win2k/nt4.go) makes a prefix
whose shell has Windows 2000's places (C:\win2k), so that the session treats
it as Windows 2000's with WIN4WINE_SHELL_VERSION=nt4; its marker is
nt4-shell.json. `w4w extract-nt351` and `w4w nt351` do the same for Windows NT
3.51 (WIN4WINE_SHELL_VERSION=nt351, nt351-shell.json), whose shell is Program
Manager on the desktop of xp-explorer/helpers/nt351shell.c.

`w4w extract-winme`, `extract-win98` and `extract-win95` (extract9x) read the
CD's Setup INFs and take what they install; `w4w winme`, `win98` and `win95`
(win2k/win9x.go) are `w4w nt4` for them (WIN4WINE_SHELL_VERSION=me, 98, 95).
`w4w extract-wfw311` (extractwfw) with `w4w wfw311` (win2k/wfw311.go) and
`w4w extract-win211` and `extract-win101` (extractwin2) with `w4w win211` and
`win101` (win2k/win2.go) are `w4w nt351` for the 16-bit Windows. internal/media
reads their containers: ne.go (16-bit executables), kwaj.go (KWAJ and SZDD),
oldwin.go (Windows 1's and 2's fonts, icons, pointers and packed system).

### The shell prefixes (win7, reactos)

shellprefix has what `w4w win7` and `w4w reactos` share:
`Prefix{Path, Wine, Lang, Env}` with `Run`/`Try`/`Call` (wine with output
to /dev/null, check and timeout as their run(); errors panic), `Wait`,
`Kill`, `WineRoot`; `ResolveWine` (shutil.which + resolve(strict=True)),
`Env` (the prefix's environment), `Place` (copy through a 0600 temporary
file unless equal: filecmp.cmp), `CopyFile`/`CopyTree` (shutil's),
`RegistryValues` (registry_values()), `Glob`/`RGlob` (sorted pathlib
globs), `IterDir` (unsorted, for first-match lookups by case), `ReadText`
(strict UTF-8, universal newlines) and `WindowsC`.

### The XP prefix commands

create, stage, extras, migrate, xp-prefix and pins call each other
in-process where the Python modules imported each other (stage.Prepare,
stage.Stage, extras.State/Stage, create.Create, pins.Run with an
environment). What they share beyond the packages above:

- pyshutil: shutil's copyfile, copy, copy2, copystat (with xattrs) and
  copytree, unlink(missing_ok=True), pathlib's `glob('*')` (unsorted) and
  `rglob` (3.14's order), is_file/is_dir/exists/is_symlink.
- xputil: read_text/write_text, `Run`/`RunQuiet`/`Capture` as
  subprocess.run (raising panics), `Regedit` (a named .reg file in a new
  temporary folder, as the scripts' TemporaryDirectory blocks), `Which`.
- pixbuf: xp-prefix's wallpaper as GdkPixbuf made it: a JPEG decoder that
  gives libjpeg-turbo's pixels (islow IDCT, fancy upsampling), gdk-pixbuf's
  bilinear scaling and its BMP writer. The host's gdk-pixbuf may load JPEG
  through glycin instead, whose pixels differ; classic gdk-pixbuf (Debian)
  uses libjpeg-turbo.
- tempfile.NamedTemporaryFile makes files with mode 0600, and the staged
  DLLs keep it: use os.CreateTemp, not a file of your own mode.

## Pitfalls

- Python's str methods differ from Go's strings package: split()/strip()
  use Unicode whitespace, splitlines() breaks on more than \n and \r,
  lower() is not strings.ToLower in every case, `\d`/`\s`/`\w` in Python's
  re are Unicode. Use pystr and write the character classes out (see
  progress's nonSpace).
- Python decodes strictly unless told otherwise: bytes.decode() or
  read_text() on bad data raises and the script stops with status 1. Use
  the strict decoders, and the Replace ones only where Python passes
  errors='replace'.
- media.ResourceIDs returns media.Named (-1) for a name (None in Python).
  ResourcePayloads returns what it read so far together with the error, as
  the Python generator had yielded those before raising.
- dict order: Python keeps insertion order. Use omap or pyjson.Object, never
  a Go map, for anything that is printed or written in order.
- os.walk order is the file system's, not sorted: use pywalk.
- Root() depends on where the binary is; tests with a binary elsewhere set
  W4W_ROOT.
- python3-hivex, which the Python hive-to-reg used, raises on a key that
  lacks a value it is asked for, so that script stopped (status 1, no
  output) on a SOFTWARE hive whose namespace keys lack a default or
  LocalizedString value, such as Windows 7's. `w4w hive-to-reg` does the
  same on purpose.
- Python's int() of floats truncates and `//`/`%` floor: negative numbers
  give other results than Go's / and % (see progress's clock).
