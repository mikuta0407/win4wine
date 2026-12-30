# Qt applications

`qt/` is a Qt Widgets style, `win4wine`, that draws Qt 5 and Qt 6 applications as win4wine's Wine draws Windows'
controls: with the classic look, or with the shell's theme. It is a plugin built once for each Qt.

- **Themes** are read at run time from the theme file (`.msstyles`) chosen in Display Properties: Luna in its three
  colors on XP, Windows 7's Aero (its controls as in Windows 7 Basic, since Wine does not draw glass), Wine's Light, and
  other files of the XP and Windows 7 formats. No theme means the classic look. Nothing of Microsoft's is in the plugin.

- **Settings** come from the prefix's registry (`user.reg`): colors, sizes, fonts, font smoothing, DPI, menu delay, wheel
  lines, double-click time, underlined access keys. A change in Display Properties reaches running applications once
  wineserver has saved the registry, which takes up to about 30 seconds.
- **Icons** of message boxes, folders and drives are read at run time from the disc's `user32.dll` and `shell32.dll` in
  `.local/assets-win2k`. The application's own icons stay as they are.
- **KDE applications** get the same colors through a generated color scheme file (`$XDG_RUNTIME_DIR/win4wine-qt.colors`),
  unless a color scheme was chosen in the application (its Settings menu).
- Only Qt's public API is used, so Qt updates within a major version do not need a rebuild. (The file dialogs below do.)

## Building and turning it on

`qt/build.sh` builds it into `.local/bridge/qt5` and `.local/bridge/qt6`; `bridge-wm/build.sh` (and so `scripts/setup.sh`)
runs it. It needs cmake and the headers of Qt; a Qt without headers is skipped.

The supervisor sets `QT_STYLE_OVERRIDE=win4wine` and `QT_PLUGIN_PATH` for the session, and replaces
`QT_QPA_PLATFORMTHEME` (qt5ct, qt6ct and others would bring their own style and colors) with `win4wine`, the file dialogs
below. This is on in
every shell; `"qt_style": false` in the session's settings (`~/.config/win4wine/win2k-session.json` and so on) turns it
off.

One application without it: `QT_STYLE_OVERRIDE=fusion application`.

Applications that draw themselves (style sheets, Qt Quick) keep their own look in those parts.

## File dialogs

Qt applications open and save files with the shell's own dialogs: Explorer's since Vista, the older ones before. The
application is unchanged; a second plugin, the platform theme `win4wine` (`qt/platform.cpp`), answers when Qt asks the
desktop for a file dialog. It leaves everything else to the theme that Qt would have used.

- The plugin asks `.local/bridge/file-dialog` (`session/file-dialog.c`), which turns paths and file types into Windows' and
  starts `file-dialog.exe` (`bridge-wm/file-dialog.c`) in the session's Wine. GTK applications use the same program
  ([gtk.md](gtk.md#file-dialogs)).
- The dialog belongs to the application's window: it stays above it, and closes with it.
- If anything fails, Qt shows its own dialog.
- Platform themes are not part of Qt's public API. `qt/build.sh` needs Qt's private headers for it
  (`qt6-base-private-dev` and `qtbase5-private-dev` on Debian, `qt6-qtbase-private-devel` and
  `qt5-qtbase-private-devel` on Fedora; on Arch Linux they come with Qt), and the plugin does nothing when the
  second number of Qt's version has changed: run `qt/build.sh` again after such an update.
- The folder dialog of 2000, XP and NT starts at the drive when the application asks for a folder that it cannot show, such
  as a hidden one.
- Applications that ask for Qt's own dialog (`DontUseNativeDialog`), and Flatpak and Snap applications, do not use it.

`"file_dialogs": false` in the session's settings turns this off, for GTK too.

## On another desktop

```sh
export QT_STYLE_OVERRIDE=win4wine QT_PLUGIN_PATH=$PWD/.local/bridge/qt6:$PWD/.local/bridge/qt5
export WINEPREFIX=$PWD/.local/prefix-win7   # the look of this prefix, or:
export WIN4WINE_QT_THEME='/path/to/luna.msstyles;Metallic'
```

`WIN4WINE_QT_THEME` is `FILE[;COLOR[;SIZE]]` with the names in the theme file (Luna's are `NormalColor`, `Homestead` and
`Metallic`), or `classic`. It goes before the prefix's theme and brings its own colors and fonts. Window frames are the
desktop's.

## Comparing with the real controls

`tests/qt-style-reference.c` (Win32) and `tests/qt-style-gallery.cpp` (Qt) show the same controls at the same places
(`tests/qt-style-items.h`).

```sh
i686-w64-mingw32-gcc -std=c11 -O2 -municode -mwindows tests/qt-style-reference.c -o reference.exe -lcomctl32 -lgdi32 -luser32
# With a theme, comctl32 6 is needed: add the object of
# i686-w64-mingw32-windres -I tests tests/qt-style-reference.rc reference-manifest.o
qt/build.sh --gallery
# On a 640x480 Xvfb, with the prefix's environment: wine reference.exe, then: import -window root reference.png
QT_QPA_PLATFORM=offscreen QT_STYLE_OVERRIDE=win4wine QT_PLUGIN_PATH=.local/bridge/qt6 \
    .local/qt-build/qt6/qt-style-gallery gallery.png
tests/qt_style.py reference.png gallery.png --diff diff.png
```

Differences that remain: Wine's edit control spaces some letters differently from its other controls, the up-down control
narrows its edit control, and check boxes and radio buttons taller than their text sit one pixel higher in Win32.
