# GTK applications

`gtk/` draws GTK 2 and GTK 3 applications as win4wine's Wine draws Windows' controls: with the classic look, or with the
shell's theme. It is the GTK side of the Qt style ([qt.md](qt.md)) and follows the same settings, files and icons.

- **Themes** are read at run time from the theme file (`.msstyles`) chosen in the shell: Luna on XP, Aero from Vista to
  Windows 8.1, Windows 10's, and other files of these formats. No theme means the classic look.
- **Settings** come from the prefix's registry (`user.reg`): colors, sizes, fonts, font smoothing, DPI, menu delay,
  double-click time, caret, underlined access keys. A change in the shell reaches running applications once wineserver
  has saved the registry, which takes up to about 30 seconds.
- **Icons** (folders, drives, message boxes, tool bars, file types) come from the disc's `user32.dll`, `shell32.dll`,
  `imageres.dll` and `comctl32.dll`, as an icon theme in `$XDG_RUNTIME_DIR/win4wine-icons-…`. What Windows has no picture
  for comes from the icon theme that was set before.
- **Text** has Windows' line heights and no kerning, so that rows and buttons are as high as in Windows.
- Buttons in dialogs are in Windows' order (OK before Cancel), and message boxes have their icon at the left.

Nothing of Microsoft's is in this repository or in what is built from it.

## GTK 2

`libwin4wine.so` is an ordinary theme engine. The session sets `GTK_PATH` and `GTK2_RC_FILES` to `.local/bridge/gtk2`.

## GTK 3

GTK 3 has only CSS themes since 3.14, which cannot draw what a theme file holds. `gtk/gtk3-engine.patch` adds theme
engines to it: with `GTK3_THEME_ENGINE=FILE.so`, that module supplies the theme's CSS (sizes, colors, fonts) and is
offered each box before GTK draws it. The interface is described in the patch's `gtk/gtkthemeengine.h`; nothing in it is
about win4wine. Without that variable, the library behaves as GTK's own.

In a menu, icons and check marks share the left column, as in a Windows menu; the text starts in the same place whether an
item has one or not.

With an engine under X11, windows keep the window manager's title bar. An application's own title bar (a header bar)
becomes a tool bar below it.

`gtk/build.sh` builds this library once, from GTK's source, into `.local/bridge/gtk3`; the system's stays as it is. Only
win4wine's sessions use the new one, through `LD_LIBRARY_PATH`. They don't when the system has a newer GTK 3, as after an
update; then the session's log says so, and `gtk/build.sh` builds that version.

## File dialogs

GTK applications open and save files with the shell's own dialogs: Explorer's since Vista, the older ones before. GTK has no
place for a plugin here, so its library is patched: `gtk/gtk3-file-dialog.patch` is in the GTK 3 library above, and
`gtk/gtk2-file-dialog.patch` in a GTK 2 one, which `gtk/build.sh` builds from GTK 2.24.33's source into
`.local/bridge/gtk2`. Both are the patches of gtk-qt-file-dialog, a separate project that shows Qt's dialog, unchanged. They
start the program in `GTK_QT_FILE_DIALOG_PROGRAM`; the session sets that to `.local/bridge/file-dialog`, the one that Qt
applications use ([qt.md](qt.md#file-dialogs)).

- Options that an application adds below the file list appear in a small window after the dialog.
- GTK shows its own dialog when the application put buttons or widgets of its own into it, and when anything fails.
- Applications with a file list in a window of their own (GIMP) keep it, and so do GTK 4 applications.

`"file_dialogs": false` in the session's settings turns this off, for Qt too.

## Building and turning it on

`bridge-wm/build.sh` (and so `scripts/setup.sh`) runs `gtk/build.sh`. It needs:

| System | GTK 2 applications | GTK 3 applications |
| --- | --- | --- |
| Arch Linux | `gtk2` (AUR); for the file dialogs `autoconf automake libtool gtk-doc` | `gtk3 meson ninja wayland-protocols` (`scripts/setup.sh` installs the last three) |
| Debian, Ubuntu | `libgtk2.0-dev`; for the file dialogs `autoconf automake libtool gtk-doc-tools` | `libgtk-3-dev meson ninja-build wayland-protocols libxml2-utils gettext` |
| Fedora | `gtk2-devel`; for the file dialogs `autoconf automake libtool gtk-doc` | `gtk3-devel meson ninja-build wayland-protocols-devel libxml2 gettext` |

A GTK without headers is skipped, and its applications keep their own look.

This is on in every shell; `"gtk_style": false` in the session's settings (`~/.config/win4wine/win2k-session.json` and so
on) turns it off. One application without it: `GTK_THEME=Adwaita application` (GTK 3), `GTK2_RC_FILES= application` (GTK 2).

GTK 4 applications, those that draw themselves (Firefox, Electron) and those with a theme of their own (GIMP 3) keep
their own look.

## On another desktop

```sh
export GTK_PATH=$PWD/.local/bridge/gtk2 GTK2_RC_FILES=$PWD/.local/bridge/gtk2/gtkrc
export LD_LIBRARY_PATH=$PWD/.local/bridge/gtk3 GTK3_THEME_ENGINE=$PWD/.local/bridge/gtk3/libwin4wine-gtk3.so
export WINEPREFIX=$PWD/.local/prefix-win7   # the look of this prefix, or:
export WIN4WINE_GTK_THEME='/path/to/luna.msstyles;Metallic'
```

`WIN4WINE_GTK_THEME` is `FILE[;COLOR[;SIZE]]` or `classic`, as `WIN4WINE_QT_THEME` (which counts without it).

## Files

| File | |
| --- | --- |
| `look.c` | the settings, fonts and icons |
| `module.c`, `theme.c` | the resources of Windows' files; the theme files |
| `draw.c` | each control, classic and themed |
| `text.c` | Windows' line heights |
| `gtk2.c`, `gtkrc` | GTK 2's engine |
| `gtk3.c`, `gtk3-engine.patch` | GTK 3's engine, and the patch that lets GTK 3 have one |
| `gtk2-file-dialog.patch`, `gtk3-file-dialog.patch` | the file dialogs |

`WIN4WINE_GTK_DEBUG=1` prints GTK 3's boxes as they are drawn, `WIN4WINE_GTK_DEBUG=css` the CSS.

## Comparing with the real controls

`tests/gtk-style-gallery.c` shows the controls of `tests/qt-style-items.h`, as the Qt style's gallery and the Win32
reference do ([qt.md](qt.md#comparing-with-the-real-controls)).

```sh
gtk/build.sh --gallery
# With the variables above, on a 640x480 Xvfb:
.local/gtk-build/gallery3 gallery.png       # and gallery2; menu, file, message, main, tabs or focus shows other parts
tests/qt_style.py reference.png gallery.png --diff diff.png
```

Differences that remain: Wine's list boxes have lower rows than GTK's lists, check boxes in some themes sit one pixel
lower, and vertical spin buttons, switches and popovers have no model in Windows.
