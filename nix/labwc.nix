# The Wayland session's compositor, as wayland/build.sh makes it
{
  lib, stdenv, fetchFromGitHub, fetchFromGitLab, git, meson, ninja, pkg-config, wayland-scanner, gettext, glslang, hwdata,
  cairo, glib, libdisplay-info, libdrm, libgbm, libGL, libinput, libliftoff, libpng, librsvg, libxkbcommon, libxml2,
  pango, pixman, lcms2, seatd, udev, wayland, wayland-protocols, xwayland,
  libxcb, libxcb-errors, libxcb-render-util, libxcb-wm,
}:
let
  upstream = import ./upstream.nix { inherit lib; file = ../wayland/upstream.env; };
  freedesktop = owner: repo: rev: hash: fetchFromGitLab { domain = "gitlab.freedesktop.org"; inherit owner repo rev hash; };
  wlroots = freedesktop "wlroots" "wlroots" upstream.WLROOTS_COMMIT "sha256-vKvMWRPPJ4PRKWVjmKKCdNSiqsQm+uQBoBnBUFElLNA=";
  libsfdo = freedesktop "vyivel" "libsfdo" upstream.LIBSFDO_COMMIT "sha256-9jCfCIB07mmJ6aWQHvXaxYhEMNikUw/W1xrpmh6FKbo=";
in
stdenv.mkDerivation {
  pname = "win4wine-labwc";
  version = upstream.LABWC_TAG;
  src = fetchFromGitHub { owner = "labwc"; repo = "labwc"; rev = upstream.LABWC_COMMIT; hash = "sha256-iOSPvg737YCtKFHHZy56N+JYqcyfUIguSZ3QQ0keb/E="; };
  strictDeps = true;
  depsBuildBuild = [ pkg-config ];
  nativeBuildInputs = [ git meson ninja pkg-config wayland-scanner gettext glslang hwdata xwayland ];
  buildInputs = [
    cairo glib libdisplay-info libdrm libgbm libGL libinput libliftoff libpng librsvg libxkbcommon libxml2
    pango pixman lcms2 seatd udev wayland wayland-protocols xwayland libxcb libxcb-errors libxcb-render-util libxcb-wm
  ];
  postUnpack = ''
    cp -r ${wlroots} source/subprojects/wlroots
    chmod -R u+w source/subprojects/wlroots
    cp -r ${libsfdo} source/subprojects/libsfdo
    chmod -R u+w source/subprojects/libsfdo
  '';
  patchPhase = ''
    runHook prePatch
    ${import ./apply-patches.nix { patches = ../wayland/patches/labwc; source = "."; }}
    ${import ./apply-patches.nix { patches = ../wayland/patches/wlroots; source = "subprojects/wlroots"; }}
    patchShebangs .
    runHook postPatch
  '';
  mesonFlags = [
    "--force-fallback-for=wlroots-0.18,libsfdo-basedir,libsfdo-desktop,libsfdo-icon"
    "-Dxwayland=enabled" "-Dman-pages=disabled" "-Dwlroots:werror=false" "-Dwlroots:xwayland=enabled"
    "-Dwlroots:backends=drm,libinput,x11" "-Dwlroots:renderers=gles2"
  ];
  mesonAutoFeatures = "auto";
  meta.platforms = [ "x86_64-linux" ];
}
