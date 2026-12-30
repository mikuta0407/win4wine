# The NixOS module (docs/nixos.md)
self:
{ config, lib, pkgs, ... }:
let
  cfg = config.programs.win4wine;
  package = self.packages.${pkgs.stdenv.hostPlatform.system}.win4wine;
  shells = {
    xp = { name = "xp-shell"; config = "session.json"; };
    win2k = { name = "win2k-shell"; config = "win2k-session.json"; };
    win7 = { name = "windows7-shell"; config = "win7-session.json"; };
    reactos = { name = "reactos-shell"; config = "reactos-session.json"; };
  };
  # The desktop files of session/, with the program in the store
  entry = shell: kind: suffix: option: ''
    mkdir -p $out/share/${kind}
    sed -e '/^TryExec=/d' -e 's|^Exec=.*|Exec=${cfg.package}/bin/win4wine-session ${shell.config}${option}|' \
      ${../session}/${shell.name}${suffix}.desktop > $out/share/${kind}/${shell.name}${suffix}.desktop
  '';
  chosen = map (key: shells.${key}) cfg.shells;
  sessions = pkgs.runCommand "win4wine-sessions" {
    passthru.providedSessions = map (s: s.name) chosen ++ lib.optionals cfg.wayland (map (s: "${s.name}-wayland") chosen);
  } (lib.concatStrings (map (s: entry s "xsessions" "" "") chosen
    ++ lib.optionals cfg.wayland (map (s: entry s "wayland-sessions" "-wayland" " --wayland") chosen)));
in
{
  options.programs.win4wine = {
    enable = lib.mkEnableOption "the sessions of win4wine, the Windows shells as the Linux desktop";
    package = lib.mkOption {
      type = lib.types.package;
      default = package;
      defaultText = lib.literalExpression "win4wine.packages.x86_64-linux.win4wine";
      description = "The win4wine package.";
    };
    shells = lib.mkOption {
      type = lib.types.listOf (lib.types.enum (lib.attrNames shells));
      default = [ "xp" ];
      example = [ "xp" "win7" ];
      description = "The shells in the list of the login screen. Each user sets them up with win4wine-setup.";
    };
    wayland = lib.mkEnableOption "the Wayland sessions too";
  };
  config = lib.mkIf cfg.enable {
    environment.systemPackages = [ cfg.package ];
    services.displayManager.sessionPackages = [ sessions ];
    services.xserver.enable = lib.mkDefault true;
    # The languages of the shells
    i18n.extraLocales = [ "en_US.UTF-8/UTF-8" "ja_JP.UTF-8/UTF-8" "de_DE.UTF-8/UTF-8" ];
    # The lock screens and the permission prompt check the password.
    security.pam.services.win4wine-lock = { };
    security.polkit.enable = true;
    # Wine draws with the graphics driver of the system.
    hardware.graphics.enable = lib.mkDefault true;
    # Discs, network drives and their passwords, printers, sound
    services.udisks2.enable = lib.mkDefault true;
    services.gvfs.enable = lib.mkDefault true;
    services.gnome.gnome-keyring.enable = lib.mkDefault true;
    services.printing.enable = lib.mkDefault true;
    services.printing.cups-pdf.enable = lib.mkDefault true;
    services.avahi.enable = lib.mkDefault true;
    services.avahi.nssmdns4 = lib.mkDefault true;
    services.pipewire = {
      enable = lib.mkDefault true;
      alsa.enable = lib.mkDefault true;
      pulse.enable = lib.mkDefault true;
    };
  };
}
