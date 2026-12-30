# NixOS

[日本語](../../docs/nixos.md) · **English**

On NixOS, a NixOS module installs win4wine instead of `scripts/setup.sh` (experimental). The module does the system's part; each user makes the shells' files and prefixes with `win4wine-setup`.

## Requirements

- NixOS 26.11, x86_64
- 20 GB of free space or more
- The ISO of the shell, for XP, 2000 and 7 ([INSTALL](INSTALL.en.md))

Wine is built on your machine (about 15 minutes on a PC with 12 threads).

## Installation

### 1. The system's configuration

Add win4wine to the `inputs` of your flake and import the module.

```nix
{
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-26.11";
  inputs.win4wine.url = "github:win4wine/win4wine";

  outputs = { nixpkgs, win4wine, ... }: {
    nixosConfigurations.my-pc = nixpkgs.lib.nixosSystem {
      system = "x86_64-linux";
      modules = [
        ./configuration.nix
        win4wine.nixosModules.default
        {
          programs.win4wine = {
            enable = true;
            shells = [ "xp" "reactos" ];
            wayland = true;
          };
        }
      ];
    };
  };
}
```

```sh
sudo nixos-rebuild switch --flake .#my-pc
```

| Option | Meaning | Default |
|---|---|---|
| `enable` | Use win4wine | `false` |
| `shells` | The shells on the login screen: `xp`, `win2k`, `win7`, `reactos` | `[ "xp" ]` |
| `wayland` | The Wayland sessions too | `false` |

Making win4wine follow your own `nixpkgs` (`inputs.nixpkgs.follows`) builds it with versions that were not tested.

### 2. The shells

Run this as the user who logs in, once for each shell, without `sudo`.

```sh
win4wine-setup --shell reactos
win4wine-setup --shell xp --media /path/to/xp.iso
```

The options are those of `setup.sh` (`win4wine-setup --help`), except `--greeter`.

### 3. Log in

Choose "XP Shell (Wine, X11)" or another one in the session list of the login screen.

For Japanese input, enable fcitx5 with mozc in NixOS's configuration.

```nix
i18n.inputMethod = {
  enable = true;
  type = "fcitx5";
  fcitx5.addons = [ pkgs.fcitx5-mozc pkgs.fcitx5-gtk ];
};
fonts.packages = [ pkgs.noto-fonts-cjk-sans ];
```

## Updating

```sh
nix flake update win4wine
sudo nixos-rebuild switch --flake .#my-pc
```

The next login uses the new version. If it says that this version needs more files, run `win4wine-setup` again with `--media`.

## Not available

| Feature | Instead |
|---|---|
| The Windows-style logon screens (`--greeter`) | NixOS's login screen |
| Updating and adding shells in "win4wine Settings" | The steps above |
| Changes in User Accounts | NixOS's configuration (`users.users`) |
| Sharing folders (Samba) | NixOS's configuration (`services.samba`) |
| "Repair" of a network connection | — |

## Files

| Place | Contents |
|---|---|
| `~/.local/share/win4wine/checkout` | A copy of the programs; its `.local/` has the files from the ISO, Wine and the prefixes |
| `~/.config/win4wine` | The settings ([setup](setup.en.md)) |

How it works is described in the [Japanese document](../../docs/nixos.md#仕組み).
