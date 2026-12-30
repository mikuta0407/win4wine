# win4wine-setup, win4wine-session and win4wine-wine: each user gets a copy of
# the checkout with these builds in it (nix/sync.sh)
{
  lib, runCommand, writeShellScript,
  avahi, cabextract, coreutils, cups, curl, desktop-file-utils, diffutils, file, findutils, gawk, git, glib, gnugrep,
  gnused, gnutar, gsettings-desktop-schemas, gst_all_1, gzip, iproute2, librsvg, networkmanager, nix, p7zip, procps,
  samba, setxkbmap, shared-mime-info, systemd, udisks, util-linux, wlr-randr, xdg-utils, xinput, xrandr, xset, xsetroot,
  xterm, xvfb-run, xwayland, xz,
  w4w, wine, bridge, labwc, version,
}:
let
  # (with bash's place in its scripts: NixOS has no /bin/bash)
  sources = runCommand "win4wine-scripts" { } ''
    cp -r ${lib.fileset.toSource {
      root = ../.;
      fileset = lib.fileset.unions [
        ../bridge-wm ../greeter ../prefix ../resources ../scripts ../session ../wayland ../wine ../xp-explorer
      ];
    }} $out
    chmod -R u+w $out
    patchShebangs $out
  '';
  path = lib.makeBinPath [
    avahi cabextract coreutils cups curl desktop-file-utils diffutils file findutils gawk git glib.bin gnugrep gnused
    gnutar gzip iproute2 networkmanager p7zip procps samba setxkbmap shared-mime-info systemd udisks util-linux wlr-randr
    xdg-utils xinput xrandr xset xsetroot xterm xvfb-run xwayland xz
  ];
  plugins = lib.makeSearchPathOutput "out" "lib/gstreamer-1.0" (with gst_all_1; [
    gstreamer gst-plugins-base gst-plugins-good gst-plugins-bad gst-plugins-ugly gst-libav
  ]);
  # /run/wrappers first: sudo and pkexec are only there
  environment = ''
    export PATH=/run/wrappers/bin:$PATH:${path}  # the user's own programs first
    export GST_PLUGIN_SYSTEM_PATH_1_0=${plugins}
    export GDK_PIXBUF_MODULE_FILE=${librsvg.out}/lib/gdk-pixbuf-2.0/2.10.0/loaders.cache
    export WIN4WINE_SCHEMAS=${gsettings-desktop-schemas}/share/gsettings-schemas/${gsettings-desktop-schemas.name}/glib-2.0/schemas
  '';
  program = name: text: writeShellScript name ''
    set -euo pipefail
    ${environment}
    package=$(dirname "$(dirname "$(readlink -f "$0")")")
    sources=${sources} version=${lib.escapeShellArg version}
    w4w=${w4w} bridge=${bridge} labwc=${labwc} wine=${wine} nix=${nix}
    ${builtins.readFile ./sync.sh}
    ${text}
  '';
in
runCommand "win4wine-${version}" { meta.platforms = [ "x86_64-linux" ]; meta.mainProgram = "win4wine-setup"; } ''
  install -Dm755 ${program "win4wine-setup" (builtins.readFile ./setup.sh)} $out/bin/win4wine-setup
  install -Dm755 ${program "win4wine-session" (builtins.readFile ./session.sh)} $out/bin/win4wine-session
  install -Dm755 ${program "win4wine-wine" ''exec "$tree/.local/bridge/win4wine-wine" "$@"''} $out/bin/win4wine-wine
''
