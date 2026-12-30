# Wine with wine/patches, as wine/build.sh makes it (WIN4WINE_RELEASE=1)
{
  lib, stdenv, fetchFromGitHub, pkgsCross, bison, flex, gettext, git, perl, pkg-config,
  libx11, libxext, libxrender, libxrandr, libxi, libxcursor, libxinerama, libxcomposite, libxfixes, libxxf86vm,
  freetype, fontconfig, gnutls, libGL, vulkan-loader, alsa-lib, libpulseaudio, dbus, udev, cups, libunwind,
  gst_all_1,
}:
let
  upstream = import ./upstream.nix { inherit lib; file = ../wine/upstream.env; };
  patches = ../wine/patches;
  range = first: last: map toString (lib.range first last);
  disabled =
    map (v: "--disable-d3dx9_${v}") (range 24 43)
    ++ map (v: "--disable-d3dx10_${v}") (range 33 43)
    ++ map (v: "--disable-d3dcompiler_${v}") (range 33 42 ++ [ "46" "47" ]);
in
stdenv.mkDerivation (final: {
  pname = "win4wine-wine";
  version = lib.removePrefix "wine-" upstream.WINE_TAG;
  src = fetchFromGitHub {
    owner = "wine-mirror";
    repo = "wine";
    rev = upstream.WINE_COMMIT;
    hash = "sha256-3jJ2paulqgMLyLR8g5bxwJuuusAMZSrnw+X+nFhYt+c=";
  };
  strictDeps = true;
  nativeBuildInputs = [
    bison flex gettext git perl pkg-config
    pkgsCross.mingw-msvcrt-i686.buildPackages.gcc
    pkgsCross.mingw-msvcrt-x86_64.buildPackages.gcc
  ];
  buildInputs = [
    libx11 libxext libxrender libxrandr libxi libxcursor libxinerama libxcomposite libxfixes libxxf86vm
    freetype fontconfig gnutls libGL vulkan-loader alsa-lib libpulseaudio dbus udev cups libunwind
  ] ++ (with gst_all_1; [ gstreamer gst-plugins-base ]);
  patchPhase = ''
    runHook prePatch
    ${import ./apply-patches.nix { inherit patches; source = "."; }}
    patchShebangs tools
    runHook postPatch
  '';
  configureFlags = [
    "--enable-archs=i386,x86_64" "--without-wayland" "--disable-tests" "CFLAGS=-O2" "CROSSCFLAGS=-O2"
  ] ++ disabled;
  postConfigure = ''
    for needed in 'define SONAME_LIBCUPS:include/config.h' 'define SONAME_LIBXCOMPOSITE:include/config.h' \
        'PULSE_LIBS = .*-lpulse:Makefile' 'GSTREAMER_LIBS = .*-lgstreamer:Makefile'; do
      grep -q "''${needed%:*}" "''${needed##*:}" || { echo "configure did not find: ''${needed%:*}" >&2; exit 1; }
    done
  '';
  # Wine opens most libraries with dlopen
  env.NIX_LDFLAGS = toString (
    map (x: "-rpath ${lib.getLib x}/lib") final.buildInputs
    ++ [ "-rpath ${lib.getLib libpulseaudio}/lib/pulseaudio" ]
  );
  dontPatchELF = true;
  # Wine's own way to strip: its PE modules keep the "Wine builtin DLL" signature.
  dontStrip = true;
  installFlags = [ "INSTALL_PROGRAM_FLAGS=-s" ];
  hardeningDisable = [ "bindnow" "stackclashprotection" "format" ];
  enableParallelBuilding = true;
  postInstall = ''
    for arch in i386 x86_64; do
      cp -p $out/lib/wine/$arch-windows/comctl32_v6.dll $out/lib/wine/$arch-windows/win4wine-controls.dll
    done
    echo release > $out/win4wine-build
  '';
  meta.platforms = [ "x86_64-linux" ];
})
