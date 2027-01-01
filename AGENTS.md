# Instructions for AI agents

win4wine runs the real Windows shells (XP, 2000, 7) and ReactOS's on Linux, on a patched Wine.

## Never

If a task seems to need one of these, stop and tell the user.

- **Never decompile or disassemble Microsoft binaries**: no `objdump -d`, Ghidra, IDA, radare2, or a debugger's disassembly of their code.
  Reading PE headers, imports, exports and resources is fine.
- **Never use leaked Windows source code**: do not search for it, open it, quote it or link to it. Do not write from memory
  code that you believe comes from it. Windows 3.1 work is on hold (see CONTRIBUTING.md).
- **Never modify Windows binaries**, in the repository, in a prefix or at run time. Change Wine or our own programs instead.
- **Never commit Microsoft files** or anything extracted from them. They belong only in `localres/` and `.local/`, which Git ignores.
  Do not bypass the pre-commit hook (`--no-verify`, `git add -f`).

To learn how Windows behaves, use public documentation, public APIs, traces (`WINEDEBUG=+relay`), Wine's source,
and probe programs in `tests/` that run on both Wine and real Windows. Name the evidence in the patch.

## Where things are

| Path | Contents |
|---|---|
| `wine/patches/` | patches for Wine 11.0; `series` is the order |
| `bridge-wm/` | X11 window manager, Win32 proxy, tray (C) |
| `session/` | session supervisor and helpers (C) |
| `greeter/` | logon and lock screens (C) |
| `wayland/` | patched labwc and wlroots |
| `w4w/` | the `w4w` tool: extraction, prefixes, settings (Go) |
| `scripts/setup.sh` | the installer |
| `flake.nix`, `nix/` | packages and module for NixOS |
| `tests/` | integration tests and probes |

Most documents are in Japanese. Start with [docs/README.md](docs/README.md); [docs/design.md](docs/design.md) gives the reasons
for the main decisions, and [docs/history/investigations.md](docs/history/investigations.md) what was already tried.

## Working

- `git config core.hooksPath .githooks` once per clone.
- Go: in `w4w/`, run `gofmt -l .`, `go vet ./...`, `go test ./...`, and `go vet ./...` with `GOARCH=386` and `GOARCH=arm64`. It is for Linux: elsewhere, set `GOOS=linux` to vet.
- Wine patches: follow [docs/patches.md](docs/patches.md) ("書式" and "パッチを足すとき"). Add the file, a line at the end of `series` and a row in the table;
  `go test ./internal/patchstate` checks that they agree. Do not rename or reorder other patches.
- Behavior that only the shells need is limited with `win4wine_external_shell()`. Ordinary Wine applications must not change.
- `scripts/setup.sh` installs packages and changes the login screen and other system settings. Do not run it, or tests that change accounts or
  permissions, on the user's machine without asking; use a virtual machine or a container.
- Add only what the change needs. Update the documents that mention the parts you changed, internals included.
- Tests that need no Wine: `tests/run.sh` (after `bridge-wm/build.sh` and `w4w/build.sh`).
- Builds and tests: [docs/development.md](docs/development.md).

## Pull requests

The rules for contributors are in [CONTRIBUTING.md](CONTRIBUTING.md). They apply to you too.

- One topic, from `master`. Use the template. Short text: what changes for users, why, what was tested, what was not.
- Report only tests that you really ran. Say which shell, architecture and session (X11 or Wayland).
- Say that AI was used, and for what.
- A person must read and understand the change before it is sent.
