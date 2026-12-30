# NixOS

**日本語** · [English](../.github/readme/nixos.en.md)

NixOS では、`scripts/setup.sh` の代わりに NixOS モジュールで導入します（実験的）。システム側の設定はモジュールが行い、シェルのファイルとプレフィックスは、各ユーザーが `win4wine-setup` で作ります。

## 必要なもの

- NixOS 26.11、x86_64
- 空き容量 20 GB 以上
- XP、2000、7 を使う場合は、その ISO（[INSTALL.md](../INSTALL.md#必要なもの)）

Wine をその場でビルドします（12 スレッドの PC で約 15 分）。

## 導入

### 1. システムの構成

flake の `inputs` に win4wine を足し、モジュールを読み込みます。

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

| オプション | 内容 | 既定 |
|---|---|---|
| `enable` | win4wine を使う | `false` |
| `shells` | ログイン画面に出すシェル。`xp`、`win2k`、`win7`、`reactos` | `[ "xp" ]` |
| `wayland` | Wayland のセッションも出す | `false` |

`win4wine` の `nixpkgs` を自分のものに揃える（`inputs.nixpkgs.follows`）と、確認していない版でビルドすることになります。

### 2. シェルの作成

普段ログインするユーザーで、シェルごとに実行します。`sudo` は使いません。

```sh
win4wine-setup --shell reactos
win4wine-setup --shell xp --media /path/to/xp.iso
```

オプションは `setup.sh` と同じです（`win4wine-setup --help`）。ただし `--greeter` は使えません。

### 3. ログイン

ログイン画面のセッション一覧から「XP Shell (Wine, X11)」などを選びます。

日本語入力は、NixOS の構成で fcitx5 と mozc を有効にしてください。

```nix
i18n.inputMethod = {
  enable = true;
  type = "fcitx5";
  fcitx5.addons = [ pkgs.fcitx5-mozc pkgs.fcitx5-gtk ];
};
fonts.packages = [ pkgs.noto-fonts-cjk-sans ];
```

## アップデート

```sh
nix flake update win4wine
sudo nixos-rebuild switch --flake .#my-pc
```

次のログインで新しい版に切り替わります。「この版にはもっとファイルが必要」という表示が出たときは、`win4wine-setup` を `--media` 付きでもう一度実行してください。

## 使えない機能

| 機能 | 代わりの方法 |
|---|---|
| Windows 風のログイン画面（`--greeter`） | NixOS のログイン画面 |
| 「win4wine の設定」からの更新、シェルの追加 | 上の手順 |
| 「ユーザー アカウント」からの変更 | NixOS の構成（`users.users`） |
| フォルダーの共有（Samba） | NixOS の構成（`services.samba`） |
| ネットワーク接続の「修復」 | — |

## ファイルの場所

| 場所 | 内容 |
|---|---|
| `~/.local/share/win4wine/checkout` | プログラムのコピー。`.local/` に、ISO から取り出したファイル、Wine、プレフィックス |
| `~/.config/win4wine` | 設定ファイル（[setup.md](setup.md#設定ファイル)） |

## 仕組み

- `flake.nix` と `nix/` で、Wine（`nix/wine.nix`）、ブリッジ（`nix/bridge.nix`）、labwc（`nix/labwc.nix`）、`w4w` をビルドします。手順は `wine/build.sh`、`bridge-wm/build.sh`、`wayland/build.sh` と同じです。
- `win4wine-setup` とログインのたびに、`nix/sync.sh` が、それらをユーザーの `checkout` にコピーします（変わったときだけ）。Nix ストアを直接使わないのは、プログラムが自分の場所から隣のファイルを探すことと、Wine がプレフィックスの更新を `wine.inf` の時刻で判定することのためです（ストアのファイルはすべて同じ時刻です）。
- コピーが使うライブラリは、`checkout/.local/nix-root` が `nix-collect-garbage` から守ります。
- その `checkout` で、`scripts/setup.sh` が `.win4wine-nix` を見て、パッケージの導入や `sudo` を使う設定を飛ばします。
