# .local/bridge: the session's programs, as bridge-wm/build.sh makes them
{
  lib, stdenv, pkgsCross, pkg-config, wayland-scanner, gdk-pixbuf, glib, pango, cairo, pam, libxkbcommon, wayland,
  libx11, libxext, libxcursor, libxrandr, libxcb,
}:
stdenv.mkDerivation (final: {
  pname = "win4wine-bridge";
  version = "0";
  # What bridge-wm/build.sh reads ("sources" there), so that nothing else rebuilds it
  src = lib.fileset.toSource {
    root = ../.;
    fileset = lib.fileset.unions [
      ../bridge-wm ../session ../greeter ../boot ../prefix ../xp-explorer/helpers ../wayland/protocols ../resources
      ../tests/welcome-render.c ../tests/ros-render.c ../tests/w2k-render.c ../tests/w7-render.c
    ];
  };
  strictDeps = true;
  nativeBuildInputs = [ pkg-config wayland-scanner pkgsCross.mingw-msvcrt-i686.buildPackages.gcc pkgsCross.mingw-msvcrt-x86_64.buildPackages.gcc ];
  buildInputs = [ gdk-pixbuf glib pango cairo pam libxkbcommon wayland libx11 libxext libxcursor libxrandr libxcb ];
  postPatch = "patchShebangs bridge-wm/build.sh";
  dontConfigure = true;
  buildPhase = ''
    runHook preBuild
    JOBS=$NIX_BUILD_CORES bridge-wm/build.sh
    runHook postBuild
  '';
  installPhase = ''
    runHook preInstall
    rm -f .local/bridge/win4wine-sources
    mv .local/bridge $out
    runHook postInstall
  '';
  # libpam and libxkbcommon are opened with dlopen
  env.NIX_LDFLAGS = toString (map (x: "-rpath ${lib.getLib x}/lib") final.buildInputs);
  dontPatchELF = true;
  dontStrip = true;
  meta.platforms = [ "x86_64-linux" ];
})
