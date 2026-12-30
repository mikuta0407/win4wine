{
  description = "The Windows XP, 2000, 7 and ReactOS shells as the Linux desktop, on Wine";
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-26.11";
  outputs = { self, nixpkgs }:
    let
      pkgs = nixpkgs.legacyPackages.x86_64-linux;
      packages = rec {
        w4w = pkgs.callPackage ./nix/w4w.nix { };
        wine = pkgs.callPackage ./nix/wine.nix { };
        bridge = pkgs.callPackage ./nix/bridge.nix { };
        labwc = pkgs.callPackage ./nix/labwc.nix { };
        win4wine = pkgs.callPackage ./nix/package.nix {
          inherit w4w wine bridge labwc;
          version = self.shortRev or self.dirtyShortRev or "source";
        };
        default = win4wine;
      };
    in
    {
      packages.x86_64-linux = packages;
      nixosModules.default = import ./nix/module.nix self;
      # Evaluated by .github/workflows/nix.yml
      nixosConfigurations.check = nixpkgs.lib.nixosSystem {
        system = "x86_64-linux";
        modules = [
          self.nixosModules.default
          {
            programs.win4wine = { enable = true; wayland = true; shells = [ "xp" "win2k" "win7" "reactos" ]; };
            boot.loader.grub.enable = false;
            fileSystems."/" = { device = "none"; fsType = "tmpfs"; };
            system.stateVersion = "26.11";
          }
        ];
      };
    };
}
