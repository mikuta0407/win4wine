# セットアップの詳細

**日本語** · [English](../.github/readme/setup.en.md)

[インストール手順](../INSTALL.md)の補足です。通常のインストールでは読む必要はありません。

- [マシンに加える変更](#マシンに加える変更)
- [`setup.sh` の処理の流れ](#setupsh-の処理の流れ)
- [その他のオプション](#その他のオプション)
- [設定ファイル](#設定ファイル)
- [ファイルのアクセス権（XP）](#ファイルのアクセス権xp)
- [XP の日本語版と英語版](#xp-の日本語版と英語版)
- [ntsync](#ntsync)
- [Docker](#docker)
- [ARM64 のマシン](#arm64-のマシン)

## マシンに加える変更

`setup.sh` は、パッケージの追加のほかに次の変更を行います。

| 対象 | 変更内容 |
|---|---|
| ログイン画面 | `--greeter` を付けると LightDM に切り替わります。ログイン画面が無い環境では、付けなくても LightDM をインストールします |
| セッション | `/usr/share/xsessions` などに各シェルのセッションを登録します |
| すべてのユーザー用のインストール（XP） | `--all-users` を付けると `/opt/win4wine` にコピーします（[下記](#すべてのユーザー用のインストールxp)） |
| Samba（XP） | 共有用に `/etc/samba/smb.conf` を変更します（下記） |
| ユーザーアカウント（XP、7） | Windows の画面から Linux のアカウントを変更するための補助プログラムを追加します |
| win4wine の設定 | アップデートとシェルの追加を行う補助プログラムを追加します |
| プリンタ | CUPS を有効にします。プリンタが無い場合は、PDF を作成するプリンタ「PDF」を追加します（cups-pdf が無い Solus を除く） |
| 仮想マシンの画面 | 一部の仮想グラフィックカードで、X の描画方法を変更します（下記） |
| 言語 | シェルの言語のロケール（`ja_JP.UTF-8` または `en_US.UTF-8`）を生成します |

### Samba

- `smbd` と `nmbd` の自動起動をオフにします（Samba を新しくインストールした場合）。共有フォルダがある間だけ、セッションが起動します。
- `smb.conf` の `[homes]`、`[printers]`、`[print$]` を無効にします。変更前のファイルは `smb.conf.win4wine-orig` に残ります。
- 共有へのアクセスには、ログインできない専用アカウント `win4wine-net` を使います。
- 自分のユーザーを、共有に必要なグループ（Debian 系は `sambashare`、Fedora は `usershares`）に追加します。
- `smbd` と `nmbd` を自分のユーザーで起動・停止できるようにします（`/etc/polkit-1/rules.d/50-win4wine-samba.rules`）。
- Fedora では、SELinux の `samba_enable_home_dirs` を有効にします。
- Arch Linux と Solus には `/etc/samba/smb.conf` が無いため、共有は使えません。

### 管理者用の補助プログラム

| ファイル | 用途 |
|---|---|
| `/usr/local/libexec/win4wine-account` | ユーザーアカウントの変更 |
| `/usr/local/libexec/win4wine-setup-root` | アップデート、シェルの追加、ログイン画面の切り替え |
| `/usr/share/polkit-1/actions/org.win4wine.*.policy` | 上の 2 つを実行するための認証の設定 |

どちらも管理者のパスワードが必要です。ただし、インストール済みのシェルのログイン画面に切り替える操作だけは、パスワードなしで行えます。

「ユーザーアカウント」で作成したアカウントは共有フォルダ用です。ログイン画面には表示されません。

### プリンタ

自分のユーザーを、プリンタを管理するグループ（Debian 系と Solus は `lpadmin`、Arch Linux と Fedora は `sys`）に追加します。

プリンタの追加には、Linux の「プリンタの設定」（`system-config-printer`）を使ってください。Windows のドライバーでは印刷できないため、XP の「プリンタの追加」は表示されません。

### 仮想マシンの画面

対象は、QEMU の標準 VGA、Hyper-V、VirtualBox の VBoxVGA・VBoxSVGA です。ウィンドウを動かすときの負荷を減らすため、X の ShadowFB を有効にします（`/etc/X11/xorg.conf.d/20-win4wine-shadowfb.conf`）。

このマシンのすべての X セッションに影響します。変更したくない場合は `--no-shadowfb` を付けてください。

## `setup.sh` の処理の流れ

1. 必要なパッケージをインストールします。
2. Wine を用意します（`.local/wine-install`）。
3. bridge（ウィンドウマネージャーなど、Linux とつなぐプログラム）を用意します（`.local/bridge`）。
4. ISO から必要なファイルを取り出します（`.local/assets*`）。
5. シェルのテンプレート（`.local/shells/<シェル>`）と、全シェル共通の Wine プレフィックス（`.local/shared`）を作ります。
6. 設定ファイルを書き、セッションを登録します。
7. 指定に応じて、ログイン画面と Wayland セッションを追加します。

作成したファイルは、システムに登録するものを除いて、すべて `~/win4wine/.local` に保存されます。

Wine と bridge は、次のように用意します。

| 環境 | Wine | bridge |
|---|---|---|
| リリース（x86_64） | ダウンロード | ダウンロード |
| リリース（Debian 12） | ビルド | ビルド |
| リリース（ARM64） | ダウンロード（x86-64 用） | ダウンロード |
| master | ビルド（4 コアで約 1 時間半） | ビルド |

- ダウンロードしたファイルは、リリースの SHA256SUMS で検証します。
- ビルドする場合は、コンパイラなど約 1.7 GB のパッケージも追加します。
- ビルドのログは `.local/wine-build.log` です。

### すべてのユーザー用のインストール（XP）

`--all-users` を付けると、XP の X11 セッションは、`~/win4wine/.local` で作ったものを `/opt/win4wine` にコピーして使います（所有者は root。`scripts/system-install.sh`）。ほかのシェルと Wayland のセッションは、これまでどおり `~/win4wine` から動きます。

- 次回からの `setup.sh` は、オプションを省略してもこの種類のインストールを保ちます。
- 各ユーザーは初回ログイン時に、自分用の小さなプレフィックスを `~/.local/share/win4wine/prefix` に持ちます。XP と Wine のファイルは `/opt/win4wine` へのリンクです。
- それまで `~/win4wine` の XP を使っていた場合、アプリは一度だけそこへコピーされます。その後、ほかのシェルと XP はアプリを共有しません。
- デスクトップ、マイ ドキュメント、マイ ピクチャ、マイ ミュージック、マイ ビデオ、ダウンロードは Linux のフォルダー、共有ドキュメントは `/srv/shared-documents` になります。コピーしたプレフィックスのこれらのフォルダーにあったファイルは、そこへ移動します。
- `/opt/win4wine` は最新の `/opt/win4wine-日時` へのリンクです。古いものは、使うセッションが無くなった後のインストールで削除されます。
- 更新とシェルの追加は、インストールしたユーザーが「win4wine の設定」（または `setup.sh`）で行います。毎日の更新の確認も、そのユーザーにだけ表示されます。ほかのユーザーの「win4wine の設定」には、誰が更新するかが表示されます。
- 更新のときにほかのシェルのセッションが動いていると、ログインし直してもう一度実行するよう表示されることがあります。
- `win4wine-wine` は、それぞれのシェルを、そのシェルのインストールで動かします。

#### 自分だけのインストールに戻す

1. XP からログアウトし、別のデスクトップの端末かテキストコンソールで次を実行します。

   ```sh
   cd ~/win4wine
   scripts/setup.sh --shell xp --this-user-only
   ```

   XP は `~/win4wine/.local/shared` のプレフィックスに戻ります。中身は `--all-users` の前のままです。その後にインストールしたアプリは、もう一度インストールしてください。

   XP の X11 セッションは、このコマンドを実行したユーザーのホームフォルダーから動くようになります。**ほかのユーザーは、XP の X11 セッションにログインできなくなります。**
2. ファイルは Linux のフォルダーに残ります。マイ ドキュメントはホームフォルダーに戻るので、`Documents` はその中に見えます。XP のデスクトップやマイ ピクチャなどに表示したいものは、次のようにコピーします。

   ```sh
   user=~/win4wine/.local/shared/drive_c/users/$USER
   cp -an ~/Desktop/. "$user/Desktop/"
   cp -an ~/Pictures/. "$user/Pictures/"
   cp -an /srv/shared-documents/. ~/win4wine/.local/shared/drive_c/users/Public/Documents/
   ```

   Linux のフォルダーには、XP での見た目を決める小さな `desktop.ini` が残ります。削除してかまいません。
3. すべてのユーザー用のインストールを誰も使わなくなったら、削除します。**各ユーザーがそこにインストールしたアプリ、その設定、C: ドライブのファイルも消えます。** Linux のフォルダーのファイルは残ります。

   ```sh
   sudo rm -rf /opt/win4wine /opt/win4wine-2*
   sudo rm -f /usr/local/bin/win4wine-wine
   rm -rf ~/.local/share/win4wine/prefix        # 各ユーザー
   ```

   ほかのユーザーは `~/.config/win4wine/session.json` も削除します。`/srv/shared-documents` には全員のファイルがあります。削除する前に中を確認してください。

### Windows のユーザーフォルダー

新しくインストールした環境では、Linux のホームが Windows のユーザーフォルダー（`%USERPROFILE%`、`C:\users\名前`）です。

| Windows 側 | 場所 |
|---|---|
| デスクトップ、ドキュメント、ピクチャ、ミュージック、ビデオ、ダウンロード | Linux の同じフォルダー（`~/.config/user-dirs.dirs` の場所。無ければ作ります） |
| `AppData`、お気に入りなど | ホームの外（プレフィックスの `C:\users\名前.WIN4WINE`） |

- `H:` ドライブはありません。`C:\users\名前` が同じフォルダーです。
- Windows のアプリにも、Linux のアプリの設定（`~/.gitconfig`、`~/.ssh` など）が見えます。
- プレフィックスを削除しても、ホームのファイルは消えません。
- フォルダーが、マウントしていないディスクへのリンクなどで使えないときは、そのフォルダーなしでログインします。ディスクが戻れば、また使えます。

以前からの環境は、更新しても変わりません。次に `setup.sh` を端末で実行したときに、切り替えるかを一度だけ尋ねます。後から切り替えるには、次を実行します。

```sh
scripts/setup.sh --shell xp --linux-home   # 使っているシェルを指定する。全シェルで共通
```

すべてのユーザー用のインストールでは、切り替わるのは `setup.sh` を実行した人の環境だけです。ほかの人は、それぞれ次を実行します。

```sh
/opt/win4wine/.local/bin/w4w shared home ~/.local/share/win4wine/prefix
```

セッションが動いているときは、次のログインで切り替わります。

- 以前のデスクトップやピクチャなどにだけあったファイルは、Linux の同じフォルダーへ移ります。同じ名前のファイルがあれば `名前 (2)` になります。
- 以前のユーザーフォルダーの直下のファイルとアプリの設定は、ホームへ移ります。ホームに同じ名前があるものは `C:\users\名前.WIN4WINE` に残ります。
- 「マイ ドキュメント」は、ホーム全体ではなく Linux の「ドキュメント」になります。
- `H:` ドライブはなくなります。アプリの設定やショートカットに `H:\` のパスがあれば、`C:\users\名前\` に直してください。
- **元に戻すコマンドはありません。** 大事な環境では、先に `.local/shared` をコピーしておいてください。

### 作成されるファイルとセッション

| シェル | テンプレート | 設定ファイル（`~/.config/win4wine/`） | セッション名 |
|---|---|---|---|
| Windows XP | `.local/shells/xp` | `session.json` | XP Shell |
| Windows 2000 | `.local/shells/win2k` | `win2k-session.json` | Windows 2000 Shell |
| Windows 7 | `.local/shells/win7` | `win7-session.json` | Windows 7 Shell |
| ReactOS | `.local/shells/reactos` | `reactos-session.json` | ReactOS Shell |

セッション名の後ろに「(Wine, X11)」または「(Wine, Wayland)」が付きます。

シェルごとに環境が分かれていたバージョンから統合するとき、1 MB 以上のファイルはコピーせず、元の環境と同じファイルを共有します（ハードリンク。Btrfs と XFS では reflink）。元の環境を削除しても、統合後の環境には影響しません。`~/win4wine/.local` とは別のディスクに元の環境がある場合はコピーするため、その分の空き容量が必要です。

シェルを切り替えると、次回ログイン時に、共通の Wine プレフィックスの中でシェルに関わる部分だけを入れ替えます。

## その他のオプション

| オプション | 説明 |
|---|---|
| `--wine-install DIR` | 別のマシンでビルドした Wine を使う |
| `--build-wine` | リリースでも Wine をビルドする |
| `--jobs N` | ビルドの並列数（既定は CPU の数） |
| `--no-shadowfb` | 仮想マシンの画面設定を変更しない |
| `--box64-libs DIR` | ARM64 で、ダウンロードするライブラリの代わりに使う x86-64 のライブラリの場所 |

## 設定ファイル

XP の設定ファイルは `~/.config/win4wine/session.json` です。ほかのシェルは[上の表](#作成されるファイルとセッション)のファイルです。変更は次回ログイン時に反映されます。

### 表示と入力

| キー | 既定 | 説明 |
|---|---|---|
| `locale` | シェルの言語 | ロケール（`ja_JP.UTF-8` など）。Windows 7 は、メディアの言語か、英語のメディアなら任意のロケールのときだけ起動します（合わないときは、ログと復旧用の端末に、使えるロケールが出ます） |
| `input_method` | 日本語は `fcitx5` | 日本語入力。項目を消すと起動しません |
| `linux_font` | 日本語は `MS UI Gothic`、英語は `Tahoma` | Linux アプリのフォント。`null` で変更しない |
| `cursor_theme` | `win4wine-xp` | カーソルのテーマ。`null` で変更しない |
| `welcome_screen` | `true` | ログイン中とログアウト中に「ようこそ」などの画面を表示する |
| `composite` | `true` | ウィンドウを動かした跡が黒くなるのを防ぐ |
| `tear_free` | 自動 | ティアリングを防ぐ（X11）。仮想マシンでは自動でオフ |
| `window_snap` | `true` | ウィンドウを画面の端に寄せて並べる（下記） |

### モニターと電源

| キー | 既定 | 説明 |
|---|---|---|
| `outputs` | なし | モニターごとの設定（Wayland。下記） |
| `primary` | 左端のモニター | デスクトップとタスクバーを表示するモニター（Wayland） |
| `dpms` | `0` | モニターの電源を切るまでの秒数。`0` で切らない。Windows 側の電源設定がある場合はそちらを優先 |
| `screen_saver` | `true` | XP のスクリーンセーバーを使う（X11） |
| `lock_screen` | `true` | XP のデザインのロック画面を使う（X11。`--greeter` が必要） |
| `lock_on_suspend` | `true` | スリープ前にロックする |
| `shutdown_command`、`reboot_command` | `systemctl` を使用 | シャットダウンと再起動で実行するコマンド |

### Linux との連携

| キー | 既定 | 説明 |
|---|---|---|
| `linux_menu` | `true` | スタートメニューに Linux アプリを表示する |
| `removable` | `true` | USB メモリとメモリーカードを自動でマウントする（`udisks2` が必要） |
| `network_places` | `true` | LAN の Web ページ、プリンタ、サーバーをマイネットワークに表示する（XP。`avahi-daemon` が必要） |
| `permission_prompt` | `true` | 管理者のパスワードの確認画面を表示する。`false` にすると、パスワードが必要な操作はすべて拒否されます |
| `huge_pages` | `true` | `false` でメモリの使用量を少し減らす |

### `setup.sh` が書き込む項目

| キー | 説明 |
|---|---|
| `shell` | シェルの種類。`xp`、`win2k`、`win7`、`reactos` |
| `wine`、`prefix`、`template` | Wine、共通のプレフィックス、シェルのテンプレートの絶対パス。`template` が無い場合は、`prefix` をそのシェル専用として使います |

### 細かい指定ができる項目

`true` の代わりに、次のように書けます。

```json
{
  "outputs": {"HDMI-A-1": {"scale": 1.5}, "DP-1": {"scale": 1, "position": "2560,0"}},
  "removable": {"forget_autoplay": true},
  "network_places": {"show": ["web", "printer"], "limit": 10, "grace": 60}
}
```

- `outputs`: `scale`（倍率。無ければシェルの DPI に合わせます。`position` を使うときは一緒に書いてください）、`position`（位置）、`mode`（解像度）。モニターの名前は `wlr-randr` で確認できます。
- `removable`: `forget_autoplay` を `true` にすると、自動再生の「常に選択した動作を実行する」をログインのたびにリセットします。
- `network_places`: `show` は表示する種類（`web`、`printer`、`ssh`、`computer`）、`limit` は最大数（既定は 30）、`grace` は見つからなくなった機器を残す秒数（既定は 60）です。

### ウィンドウのスナップ

Windows 7 と同じ操作を、すべてのシェルで使えます。

| 操作 | 動作 |
|---|---|
| Win+← / Win+→、画面の左右の端へドラッグ | 左右半分に表示 |
| Win+↑、画面の上端へドラッグ | 最大化 |
| Win+↓ | 元のサイズに戻す、最小化 |
| Win+Shift+↑ | 縦方向だけ最大化 |
| Win+Shift+← / Win+Shift+→ | 隣のモニターへ移動 |
| Win+Home、ウィンドウを振る | ほかのウィンドウを最小化 |

### 小さいアプリの引き伸ばし

画面の拡大率（DPI）を上げると、DPI に対応していない Windows アプリは引き伸ばして表示します。大きさはそろいますが、文字が少しぼけます。
ゲーム（DirectX や OpenGL を使うもの）は、全画面の表示が崩れないように引き伸ばしません。
ぼけるのが気になるアプリは、引き伸ばしを切れます。アプリを起動し直すと反映されます。

```sh
cd ~/win4wine
export WINEPREFIX=$PWD/.local/shared WINE=$PWD/.local/wine-install/bin/wine
.local/bin/w4w display --scaling off --program old.exe   # old.exe だけ引き伸ばさない
.local/bin/w4w display --scaling on --program game.exe   # ゲームなども引き伸ばす
.local/bin/w4w display --scaling auto --program old.exe  # 元に戻す
.local/bin/w4w display --scaling off                     # どのアプリも引き伸ばさない
```

### 「win4wine の設定」を直接起動する

「win4wine の設定」はスタートメニューの Linux アプリの一部です。`linux_menu` を `false` にした場合は、次のコマンドで起動できます。

```sh
~/.local/bin/win4wine-wine 'C:\xp\linux-apps\win4wine-settings.exe'
```

## ファイルのアクセス権（XP）

XP でファイルやフォルダのアクセス権を変更すると、Linux のアクセス権（POSIX ACL とモード）も変わります。「共有」タブや「このフォルダをプライベートにする」などが該当します。反対に、Linux の `chmod` などで変更した内容は、XP の表示にも反映されます。

Windows 側のアクセス権は、次のコマンドで保存・復元できます。

```sh
.local/bin/w4w dacl-backup save ~/dacl-backup.json
.local/bin/w4w dacl-backup restore ~/dacl-backup.json
```

### `ea_inode`

`setup.sh` が `ea_inode` についてのお知らせを表示することがあります。ext4 でこの機能が無効だと、長いアクセス権の情報を保存しきれない場合があります。影響するのは共有フォルダの細かいアクセス権だけで、ほかの機能は問題なく動きます。

有効にする手順です。**先にバックアップを取り、アンマウントした状態で実行してください**（ルートのファイルシステムの場合は、ライブ環境から）。

```sh
findmnt -T ~                                        # ホームフォルダのデバイスを調べる
sudo dumpe2fs -h /dev/デバイス | grep ea_inode      # 表示されれば有効
sudo tune2fs -O ea_inode /dev/デバイス
sudo e2fsck -f /dev/デバイス
```

## XP の日本語版と英語版

ISO の言語に合わせて、次の内容が変わります。

| 項目 | 日本語版 | 英語版 |
|---|---|---|
| ロケール | `ja_JP.UTF-8` | `en_US.UTF-8` |
| 日本語入力 | fcitx5 | なし |
| Linux アプリのフォント | MS UI Gothic | Tahoma |

- ほかの言語の XP は英語版と同じ設定になります。動作は確認していません。
- 1 台のマシンで両方の言語を使うことは想定していません。

言語を変えるときは、ログアウトしてテキストコンソールで次のように実行します。

```sh
cd ~/win4wine
mv .local/assets .local/assets-old
mv .local/shells/xp .local/shells/xp-old
scripts/setup.sh --shell xp --media /path/to/another-language-XP.iso --greeter
```

問題なく動いたら、`-old` の付いたフォルダは削除できます。ReactOS の場合は、`.local/shells/reactos` を移動してから `--lang` を付けて実行します。

## ntsync

スレッドの同期が多い Windows アプリ（ゲームなど）を高速化する Linux の機能です。普段の操作の速さは変わりません。Linux 6.14 以降で使えます。

```sh
sudo modprobe ntsync                                      # 今すぐ有効にする
echo ntsync | sudo tee /etc/modules-load.d/ntsync.conf    # 次回起動時からも有効にする
```

実行後、ログインし直すと有効になります。やめる場合は `/etc/modules-load.d/ntsync.conf` を削除して再起動します。

## Docker

> [!NOTE]
> 実験的な機能です。コンテナで動作を確認したのは ReactOS と XP のシェルだけです。

[Dockerfile](../Dockerfile) を使うと、Docker（23 以降）だけで win4wine をビルドできます。Wine の最初のビルドには時間がかかります（4 コアで 30 分）。2 回目からは、変わった部分だけをコンパイルします。

### ブラウザーで試す

```sh
docker build --platform linux/amd64 -t win4wine .
docker run --rm -it -p 127.0.0.1:6080:6080 -v win4wine:/home/user -e SHELL_LANG=ja win4wine
```

`Ready` と表示されたら <http://localhost:6080/vnc.html?autoconnect=1&resize=scale> を開きます。ReactOS のシェルが使えます。ほかのシェルは、ISO をマウントしてシェルの名前（`xp`、`win2k`、`win7`）を指定します。ISO はイメージに入りません。

```sh
docker run --rm -it -p 127.0.0.1:6080:6080 -v win4wine:/home/user \
    -v /path/to/xp.iso:/media.iso:ro win4wine xp
```

最初のセットアップでは、ISO の中身（Windows 7 では約 2.9 GB）をボリュームに一時的にコピーします。Linux では、ISO を先にマウントしてフォルダを渡すと、コピーしません。

```sh
sudo mount -o loop,ro /path/to/win7.iso /mnt
docker run --rm -it -p 127.0.0.1:6080:6080 -v win4wine:/home/user \
    -v /mnt:/media.iso:ro win4wine win7
```

| `docker run` のオプション | 説明 |
|---|---|
| `-v win4wine:/home/user` | アプリとファイルを保存するボリューム。すべてのシェルで共通です。同時に使えるコンテナは 1 つです |
| `-e GEOMETRY=1600x900` | 画面の大きさ（既定は 1280x800） |
| `-e SHELL_LANG=ja` | ReactOS の言語。最初のセットアップ時だけ有効で、2 回目からは同じ言語で起動します（既定は `en`） |
| `-e TZ=Asia/Tokyo` | 時計のタイムゾーン（既定は UTC） |
| `-e VNC_PASSWORD=...` | パスワード。ポートに接続できる人は誰でも操作できるため、`127.0.0.1` の外に公開する前に設定してください |
| `-p 127.0.0.1:5900:5900` | VNC ビューアーを使う場合 |

- ログオフするとコンテナが終了します。
- アップデートするときは、イメージをビルドし直します。コンテナの中では、「win4wine の設定」によるアップデートやシェルの追加はできません。新しいバージョンが ISO のファイルをさらに必要とするときは、メッセージが出るので、もう一度 ISO をマウントして起動します。
- 音、印刷、ファイル共有、画面のロック、Wayland セッションは使えません。

### 別のマシン用にビルドする

`out` に、`.local/` と同じ構成で `wine-install`、`bridge`、`bin/w4w` ができます。

```sh
docker build --target dist --output out .                          # このマシンの CPU 用
docker build --target dist --output out --platform linux/arm64 .   # ARM64 用
```

ARM64 用でも、Wine は Box64 で動かす x86-64 用のものです（次の節）。このマシンと違う CPU 用にビルドするには、Docker に QEMU が必要です。Docker Desktop には入っています。Linux では `docker run --privileged --rm tonistiigi/binfmt --install all` を実行してください。

## ARM64 のマシン

> [!NOTE]
> 実験的な機能です。

x86-64 用の Wine を [Box64](https://github.com/ptitSeb/box64) で動かします。次の環境で動作を確認しています。

| 環境 | Box64 | シェル |
|---|---|---|
| Debian 13（Apple M6 の Mac の仮想マシン）、`setup.sh` | 0.4.4 | X11 セッションの ReactOS（日本語）、日本語版の XP、日本語版の Windows 7。Wayland セッションの XP と Windows 7 |
| AYN Thor（Snapdragon 8 Gen 2）、Fedora 44 系の OS、手作業 | 0.4.5 | Wayland セッションの ReactOS、英語版の XP、英語版の Windows 7 |

FEX では 32 ビットのシェルが動きませんでした（[調査の記録](history/investigations.md)の「ARM64 の Box64 と FEX」）。

### リリースから

1. Box64 0.3.6 以降をインストールします。Debian 13 のパッケージ（0.3.4）は古く、Wine を動かせません。Debian では次のようにビルドします（[ほかの環境](https://github.com/ptitSeb/box64/blob/main/docs/COMPILE.md)）。

   ```sh
   sudo apt install curl git build-essential cmake python3
   git clone --depth 1 --branch v0.4.4 https://github.com/ptitSeb/box64.git
   cd box64
   curl -fsSL https://raw.githubusercontent.com/win4wine/win4wine/master/scripts/box64-xim.patch | git apply
   cmake -B build -D ARM_DYNAREC=ON -D CMAKE_BUILD_TYPE=RelWithDebInfo
   make -C build -j"$(nproc)"
   sudo make -C build install
   ```

   `box64-xim.patch` は、日本語入力で変換中の文字を入力欄に表示するための修正です。当てなくても、確定した文字は入力できます。

2. [INSTALL.md](../INSTALL.md) のとおりに `setup.sh` を実行します。Wine が必要とする x86-64 のライブラリ（Debian 13 の `libunwind8` と `libgcc-s1`）は、`setup.sh` が `.local/box64-libs` にダウンロードします。

### 自分でビルドした Wine を使う

1. x86-64 の Debian 13 で `./wine/build.sh` を実行します。
2. できた `.local/wine-install` を ARM64 のマシンにコピーします。
3. ライブラリをダウンロードし、Box64 で動かすためのフォルダを作ります。

   ```sh
   scripts/box64-libs.sh .local/box64-libs
   scripts/box64-wine.sh /path/to/wine-install .local/wine-box64 --libs .local/box64-libs
   ```

4. `setup.sh` に `--wine-install .local/wine-box64` を付けて実行します。手作業でセットアップする場合は、[development.md](development.md) の「手作業での導入」を見てください。

- `.local/wine-box64/bin/wine` を、Wine 本体へのリンクに置き換えないでください。x86-64 の Wine を直接実行しようとして失敗します。
- シェルの起動は 30 秒待ち、CPU を使っている間はさらに待ちます（合わせて 5 分まで）。それでも間に合わない場合は、設定ファイルに `"readiness_timeout": 90` のように最初の秒数を追加してください。
