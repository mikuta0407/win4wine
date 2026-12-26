# 導入手順

**日本語** · [English](.github/readme/INSTALL.en.md)

> [!WARNING]
> - Windows XP（と Windows 7、Windows 2000）の ISO はご自身で入手してください。利用は自己責任でお願いします（[README の注意](README.md#注意)）。
> - 実験的なプロジェクトです。確認しているのは、**新しくインストールした Debian 13・12、Ubuntu 24.04・26.04、Fedora 45、Arch Linux** に `scripts/setup.sh` で入れた場合だけです。
>   すでに使っている環境への導入は試していません。導入スクリプトはパッケージを入れ、LightDM の設定を変えることがあります
>   （下の「2. スクリプトがすること」）。仮想マシンや試験用のマシンで試すことをおすすめします。

## 必要なもの

- 次のいずれかのディストリビューションのマシン（実機または仮想マシン）。デスクトップ環境は不要です。
  主に確認しているのは **Debian 13（trixie）amd64** です。ほかのディストリビューションでも、すべてのシェルのインストール、ログイン、
  スタートメニューやアプリの起動を確認しています（2026-12、仮想マシン）。
  - Debian 13
  - Debian 12: 配布している Wine は glibc 2.38 以上が必要なので、`scripts/setup.sh` がここで Wine をビルドします（4 コアで 20 分ほど）。
    Wayland のセッションには、システムより新しい wayland・libdrm・libseat を labwc に組み込みます。QEMU の標準 VGA（bochs）では、
    6.1 のカーネルは Wayland のセッションを開けません（bookworm-backports の 6.12 で確認）。
  - Ubuntu 24.04・26.04
  - Fedora 45: パッケージは dnf で入れます。Silverblue などのイメージ型のシステムには入れられません。
  - Arch Linux とその派生（CachyOS など）: パッケージは pacman で入れます。

  Arch Linux と Fedora では、`--greeter` が無ければ今のディスプレイマネージャーのままにします。チェックアウトのパスに空白は使えません。
  ARM64 のマシンは、下の「ARM64 のマシン（Box64、実験的）」を見てください。
- **Windows XP Professional SP3（x86）の ISO**（または XP の Windows ディレクトリ）。**日本語版か英語版**です。
  どちらかは ISO から自動で判断します。
- ネットワーク（パッケージと Wine のソースの取得に使います）と、**40 GB ほどの空き**（Wine のソースとビルド）。
- sudo を使えるユーザー。
- **おすすめ: ホームフォルダを `ea_inode` 付きの ext4 に置くこと**。フォルダの Windows のアクセス権（DACL）は、この機能が無いと
  拡張属性に入りきらない（4 KB ほどまで）ことがあり、そのとき「共有」タブの「プライベート」や共有フォルダの権限の DACL が残りません。
  無ければ `scripts/setup.sh` が警告します。`sudo dumpe2fs -h /dev/デバイス | grep ea_inode`（デバイスは `findmnt -T ~` で分かります）で
  確認できます。ext4 を作るときは `mkfs.ext4 -O ea_inode`、既存のものに追加するときは、バックアップを取ったうえで、アンマウントした状態
  （ルートのファイルシステムならライブ環境から）で `sudo tune2fs -O ea_inode /dev/デバイス` と `sudo e2fsck -f /dev/デバイス` を
  実行します。無くても、DACL が短くなるだけで、ほかは動きます。

## 1. まとめて入れる

XP のシェルを使うユーザーで（root ではなく）実行してください。パッケージとシステムのファイルには sudo を使います。
`--branch` で入れるリリースのタグを選びます（`v0.20.0` は最新のリリース。一覧は
[Releases](https://github.com/mikuta0407/win4wine/releases)）。master は開発中で、動かないことがあります（`setup.sh` が警告します）。

```sh
git clone --branch v0.20.0 https://github.com/mikuta0407/win4wine.git ~/win4wine
cd ~/win4wine
scripts/setup.sh --media /path/to/WindowsXPSP3.iso --greeter
```

| オプション | 意味 |
|---|---|
| `--media PATH` | XP の ISO または Windows ディレクトリ。初めて入れるときは必須で、2 回目からは省けます（場所を覚えています）。`--shell win7` では Windows 7 SP1 x64 の ISO、`--shell win2k` では Windows 2000 SP4 の ISO |
| `--greeter` | ログイン画面を XP のようこそ画面にします（LightDM をディスプレイマネージャーにします） |
| `--no-greeter` | 今のログイン画面のままにします（既定）。XP のカーソルだけ入れます |
| `--theme luna\|classic` | 見た目です。`luna`（既定。XP の「Windows XP」のテーマ、XP 形式のスタートメニュー、壁紙 Bliss）か `classic`（XP の「Windows クラシック」のテーマ、クラシック形式のスタートメニュー、壁紙なし）。ReactOS のシェルでは `classic`（既定）、`lautus`、`lunar`、`mizu`。Windows 7 のシェルでは `basic`（既定。Windows 7 ベーシック）か `classic`（Windows 7 の「Windows クラシック」） |
| `--dpi N` | 画面の DPI（XP の「DPI 設定」）です。96（通常）、120（大きいサイズ）、または 19〜480 の任意の値。XP のシェル、セッションの Linux のアプリ、ようこそ画面に効きます |
| `--wayland` | Wayland のセッション「XP Shell (Wine, Wayland)」も入れます（labwc と wlroots をビルドします）。モニターごとの倍率、125%・150% などの倍率が使え、Wayland のアプリにも XP の枠が付きます。`--greeter` と一緒なら、ようこそ画面の既定のセッションになります。**X11 のセッション以上に実験的です**（確認した範囲が狭く、既知の制限があります。[docs/wayland.md](docs/wayland.md)） |
| `--wine-install DIR` | 別の Debian 13 マシンでビルドした Wine（その `.local/wine-install` をコピーしたもの）を使い、ここではビルドしません |
| `--build-wine` | リリースのタグからでも、ビルド済みの Wine を取得せずにここでビルドします |
| `--box64-libs DIR` | ARM64 で、Box64 に渡す x86-64 のライブラリ（下の「ARM64 のマシン」） |
| `--jobs N` | Wine のビルドの並列数です（既定は CPU の数） |
| `--no-shadowfb` | 仮想マシンで、X の描き方を変えません（下の「2. スクリプトがすること」の 8） |
| `--shell reactos` | XP のシェルの代わりに ReactOS のシェルを入れます（`--media` は不要です。下の「ReactOS のシェル」） |
| `--shell win7` | Windows 7 のシェル（実験的）を入れます。`--media` に Windows 7 の ISO を渡します（下の「Windows 7 のシェル」） |
| `--shell win2k` | Windows 2000 のシェルを入れます。`--media` に Windows 2000 の ISO を渡します（下の「Windows 2000 のシェル」） |
| `--lang ja\|en` | ReactOS のシェルの言語です（既定は今のロケールが日本語なら `ja`、ほかは `en`）。作った prefix はその言語のままなので、変えるときは `.local/shells/reactos` を移してから実行します |

途中で失敗しても、そのまま実行し直せば、済んだ段階は飛ばします。ビルドしたものはすべて、このチェックアウトの `.local/` に入ります。

## 2. スクリプトがすること

1. パッケージを入れます（Wine が使うライブラリ、Xorg、fcitx5 + Mozc など）。コンパイラやヘッダーなど、ビルドに要るもの
   （1.7 GB ほど）は、下の 2 か 3 をここでビルドするときだけ入れます。ディスプレイマネージャーが無ければ LightDM も入れます。
2. Wine を用意します（`.local/wine-install`）。リリースのタグを取得したときは、そのリリースに添付したビルド済みの Wine と
   w4w を取得し、リリースの SHA256SUMS で確認します。Wine は x86_64 用（ARM64 では Box64 で動かします。下の
   「ARM64 のマシン」）と i386 用（未テスト）です。master などでは、Wine 11.0 を
   取得してパッチを当ててビルドします（4 コアで 1 時間半ほど。ログは `.local/wine-build.log`）。ビルドの間は、段階、コンパイルしたファイルの数と割合、残りの目安の時間、出力の最後の数行だけを画面に出します。
3. bridge（ウィンドウマネージャー、トレイの仲介、代理ウィンドウなど。`.local/bridge`）を用意します。x86_64 のマシンでリリースの
   タグを取得したときは、これもリリースに添付したものを使います。master、ARM64、Debian 12 ではここでビルドします（gcc、
   MinGW、libxcb・GLib などのヘッダーを setup.sh が入れます）。ソースが前と同じなら、2 回目からは作り直しません。
   ビルドできないときは、ここで止まります。
4. ISO から必要なファイルだけを取り出します（`.local/assets`）。XP の言語（日本語か英語）もここで判断します。
5. XP の言語のロケール（`ja_JP.UTF-8` か `en_US.UTF-8`）を作ります。
6. XP のシェルのひな形（`.local/shells/xp`）と、全シェルで共通の Wine の prefix（`.local/shared`）を作ります。フォントなどはその XP に合わせます（下の「英語版の XP」）。
   以前のバージョンの `.local/prefix` があれば、入れたアプリとその設定を共通の prefix に取り込みます（下の「シェルとアプリ」）。
7. `~/.config/win4wine/session.json` を書き、セッション「XP Shell (Wine, X11)」を登録します。
8. 仮想マシンで、画面のメモリーから読み戻すのが遅い仮想グラフィックカード（QEMU の標準の VGA、Hyper-V、VirtualBox の
   VBoxVGA・VBoxSVGA）なら、X がまずメモリーの中に描くようにします（`/etc/X11/xorg.conf.d/20-win4wine-shadowfb.conf`、
   modesetting の ShadowFB）。ウィンドウを動かしたときの X の負担がおよそ半分以下になります。マシンの X のすべてのセッションに効きます。
   `--no-shadowfb` で省けます。virtio-gpu や VMware の仮想グラフィックカードでは何もしません。
9. `--greeter` のときは XP のようこそ画面を入れます。XP のシェルのロック画面が使う PAM の設定（`/etc/pam.d/win4wine-lock`）も入れます。
10. `--wayland` のときは labwc と wlroots にパッチを当ててビルドし（`.local/labwc-install`。ログは `.local/labwc-build.log`）、
   セッション「XP Shell (Wine, Wayland)」も登録します。

USB メモリ、ネットワークドライブと共有、ユーザーアカウント、プリンタのために、マシンの設定も次のように変えます
（LunaticOS から取り込んだ機能です）。

- **Samba（XP のシェル）**: パッケージを入れたときに `smbd` と `nmbd` を止め、起動時にも動かないようにします（セッションが、共有している
  フォルダがある間だけ動かします）。`.local/bridge/samba-setup`（`session/samba-setup.c`）が `/etc/samba/smb.conf` の `[homes]`・`[printers]`・`[print$]` を
  無効にし、共有にアクセスしてきたユーザーを、ログインできないシステムアカウント `win4wine-net` として扱う設定を追加します（アカウントが無ければ作ります。元のファイルは `smb.conf.win4wine-orig` に残ります）。このユーザーが
  `smbd` と `nmbd` を起動・停止できる polkit の規則（`/etc/polkit-1/rules.d/50-win4wine-samba.rules`）も置きます。
  共有に必要なグループ（Debian は `sambashare`、Fedora は `usershares`）にこのユーザーを入れます（次のログインから）。Fedora では SELinux の
  `samba_enable_home_dirs` を有効にします（ホームの中のフォルダを共有するため）。Arch Linux では `smb.conf` が無いので、共有は使えません。
- **ユーザーアカウント（XP と Windows 7 のシェル）**: XP と Windows 7 の「ユーザーアカウント」が Linux のアカウントを変えるための root の補助プログラム
  （`/usr/local/libexec/win4wine-account`）と、それを管理者のパスワードの後でだけ実行させる polkit のアクション
  （`/usr/share/polkit-1/actions/org.win4wine.account.policy`）を置きます（`session/account-setup.c` の `.local/bridge/account-setup`）。
  作ったアカウントは共有のためのもので、ログイン画面には出ません。
- **win4wine の設定（全シェル）**: 更新とシェルの追加を root で行う補助プログラム（`/usr/local/libexec/win4wine-setup-root`）と
  polkit のアクション（`/usr/share/polkit-1/actions/org.win4wine.setup.policy`）を置きます。更新とシェルの追加には管理者のパスワードが要ります。
  ログイン画面を導入済みのシェルのものに替える操作だけは、ログインしている利用者ならパスワードなしでできます。
- **プリンタ**: CUPS を有効にし、プリンタを管理するグループ（Debian は `lpadmin`、Arch Linux と Fedora は `sys`）にこのユーザーを入れます。
  プリンタが無ければ、PDF を作るプリンタ「PDF」を作って既定にします。プリンタは Linux の「プリンタの設定」
  （`system-config-printer`）で追加します。XP の「プリンタの追加」は、Windows のドライバーでは印刷できないので出しません。

## シェルとアプリ

どのシェルのセッションも、一つの prefix（`.local/shared`）で動きます。

| 全シェルで共通 | シェルごと |
|---|---|
| インストールしたアプリとその設定、ファイルの関連付け | シェル自身のファイルと付属のアプリ |
| デスクトップ、ドキュメント、スタート メニューに加わった項目 | 背景、配色、テーマ、マウス カーソル、エクスプローラの設定 |

- シェルを替えるには、スタートメニューの「すべてのプログラム」→「設定」→「win4wine の設定」の「シェル選択」を使います。
  win4wine のログイン画面を使っていれば、ログイン画面も選んだシェルのものになります。「シェルを追加」で、ISO を選んで別のシェルを入れることもできます。
  ログイン画面のセッションの一覧から選ぶこともできます。
- シェルを替えると、ログインのときにシェルの部分だけを入れ替えます。一度に使えるシェルは一つです。
  同じユーザーの別のセッションが動いているときと、入れ替えるディスクの空きが無いときは、理由を表示してログイン画面に戻ります。
- インストールしたアプリからは、どのシェルでも Windows 10 として認識されます。シェル付属のアプリからは、そのシェルの Windows のバージョンとして認識されます。
- 以前のバージョンの、シェルごとの prefix（`.local/prefix`、`.local/prefix-win7`、`.local/prefix-win2k`、`.local/prefix-reactos`）は、`setup.sh` を
  シェルごとに実行したときに取り込みます。取り込むのはアプリ、ファイル、設定（背景やエクスプローラの設定も）です。
  同じアプリやファイルがいくつかの prefix にあれば、先に取り込んだものが残ります。
- 元の prefix は消しません。アプリが動くことを確かめたら、消して構いません。
- 空き容量が足りないとき（取り込みには、最初のシェルでは 4 GB、次からは 2 GB と、元の prefix と同じ大きさが要ります）は、前の prefix を使い続けます。空けてから `setup.sh` を実行し直してください。

## 英語版の XP

英語版の XP SP3 の ISO を `--media` に渡すと、英語版の XP に合わせて入れます。オプションは同じです。

- ロケールは `en_US.UTF-8` です。日本語入力（fcitx5）は設定しません（`session.json` に `input_method` を書きません）。
- フォントは英語版の XP と同じです。Luna ではタイトルバーが Trebuchet MS、ほかは Tahoma 8 ポイント、スタートボタンと
  スタートメニューのユーザー名が Franklin Gothic Medium、クラシックでは Tahoma 8 ポイントです。Linux のアプリのフォントも Tahoma です。
- コマンドプロンプトは英語版の XP と同じ、ラスターフォントの Terminal（8×12）です。
- ようこそ画面は英語版の XP の文言とフォント（Arial、Tahoma、Franklin Gothic Medium）で描きます。
- フォントのファイルは ISO から取り出します（英語版の ISO にある Franklin Gothic、Arial の太字・斜体、Microsoft Sans Serif、Terminal）。
- 一つのマシンで日本語版と英語版を混ぜることは想定していません。ようこそ画面はマシンで一つなので、最後に `--greeter` で入れた方になります。
- 日本語版と英語版以外の XP は、英語版と同じ設定（ロケール `en_US.UTF-8` を含む）で入れます。一切試していないので、`setup.sh` は警告を出します（止まりはしません）。

日本語版から英語版へ（またはその逆に）切り替えるときは、取り出したファイルとシェルのひな形を別の場所に移してから、もう一方の ISO で
`setup.sh` を実行し直します。`setup.sh` は、それらが既にあれば作り直さないためです。ビルドした Wine はそのまま使います。
`session.json` のロケールと日本語入力の設定は `setup.sh` が書き換えます。ログオフし、Ctrl+Alt+F2 のテキストコンソール（または SSH）で:

```sh
cd ~/win4wine
mv .local/assets .local/assets-ja
mv .local/shells/xp .local/shells/xp-ja
scripts/setup.sh --media /path/to/English-XP.iso --greeter
```

うまく動いたら、`-ja` を付けたフォルダは消して構いません。

## ReactOS のシェル

XP の ISO が無いときは、ReactOS のシェル（クラシックの見た目）を入れられます。

```sh
scripts/setup.sh --shell reactos --lang ja
```

- ReactOS 0.4.16 のリリース（約 200 MB）を GitHub から取得し、SHA-256 を確認して、シェルのファイルだけを `.local/assets-reactos` に
  取り出します。取得した zip は `.local/dl` に残ります。
- シェルのひな形は `.local/shells/reactos`、設定は `~/.config/win4wine/reactos-session.json`、セッションは「**ReactOS Shell (Wine, X11)**」です。
  XP のシェルの設定とセッションには触れないので、両方を入れられます（Wine と bridge は共通です）。
- `--greeter` を付けると、ログイン画面が ReactOS のログオンの画面になります。
- `--theme` は `classic`（既定。Windows 2000 風のクラシック）か、ReactOS のテーマ `lautus`、`lunar`、`mizu` です。作った後でも
  `--theme` を付けて実行し直せば変わります。
- `--wayland` を付けると、Wayland のセッション「ReactOS Shell (Wine, Wayland)」も入れます（X11 のセッション以上に実験的です）。
- 詳しくは [docs/reactos.md](docs/reactos.md) にあります。

## Windows 7 のシェル（実験的）

Windows 7 SP1 x64 の ISO があれば、Windows 7 のシェル（Windows 7 ベーシックの見た目）を入れられます。

```sh
scripts/setup.sh --shell win7 --media /path/to/Windows7SP1x64.iso
```

- ISO の `sources/install.wim` から、シェルのファイルと、その言語の MUI ファイルだけを `.local/assets-win7` に取り出します
  （エディションは Professional を使います。無ければ最後のもの）。言語は ISO で決まります。
- シェルのひな形は `.local/shells/win7`、設定は `~/.config/win4wine/win7-session.json`、セッションは「**Windows 7 Shell (Wine, X11)**」です。
  XP や ReactOS のシェルと並べて入れられます（Wine と bridge は共通です）。
- Windows 7 の Aero のカーソルを入れます。`--greeter` を付けると、ログイン画面も Windows 7 のログオン画面になります。
- `--wayland` を付けると、Wayland のセッション「Windows 7 Shell (Wine, Wayland)」も入れます（X11 のセッション以上に実験的です。
  [docs/wayland.md](docs/wayland.md)）。
- `--theme classic` で、Windows 7 の「Windows クラシック」のテーマにします（既定は `basic`）。入れた後でも、`--theme` を付けて
  実行し直すか `.local/bin/w4w win7 theme .local/shared basic|classic`（Windows 7 のセッションで）で切り替えられます。`--dpi` も使えます。
- 確認したのは日本語版の Windows 7 Professional SP1 です。英語版は、日本語版のメディアの文字（MUI）を英語の言語パック（KB2483139）のものに入れ替えて確認しました（英語版のメディアそのものはまだ試していません）。言語はメディアから判断し、英語版では英語のロケール（`en_US.UTF-8`）で入れます。詳しくは [docs/windows7.md](docs/windows7.md) にあります。

## Windows 2000 のシェル

Windows 2000 Professional SP4 の ISO（SP4 を統合したもの）があれば、Windows 2000 のシェルを入れられます。

```sh
scripts/setup.sh --shell win2k --media /path/to/Windows2000SP4.iso
```

- ISO の `I386` から、シェルが使うファイルだけを `.local/assets-win2k` に取り出します。言語はメディアで決まります（日本語と英語）。
  非公式の拡張カーネルを統合したメディアは使えません（[docs/win2k.md](docs/win2k.md) の「メディア」）。
- シェルのひな形は `.local/shells/win2k`、設定は `~/.config/win4wine/win2k-session.json`、セッションは「**Windows 2000 Shell (Wine, X11)**」です。
  ほかのシェルと並べて入れられます（Wine と bridge は共通です）。
- Windows 2000 のカーソルを入れます。`--greeter` を付けると、ログイン画面も Windows 2000 のログオン画面になります。
- `--wayland` を付けると、Wayland のセッション「Windows 2000 Shell (Wine, Wayland)」も入れます（X11 のセッション以上に実験的です）。
  `--dpi` も使えます。`--theme` はありません（見た目は Windows 2000 の「デザイン」で変えます）。
- yuyukkuri さんの PR #14 を元にしています。できることと制限は [docs/win2k.md](docs/win2k.md) にあります。

## ARM64 のマシン（Box64、実験的）

ARM64 の Linux では、x86-64 用にビルドした Wine を [Box64](https://github.com/ptitSeb/box64) で動かします。
labwc（`wayland/build.sh`）と `w4w`（Go。`w4w/build.sh`）は、その ARM64 のマシンのものを使います。

- 確認したのは AYN Thor（Snapdragon 8 Gen 2）の Fedora 44 系の OS で、Box64 0.4.5、Wayland のセッション、ReactOS・
  英語版の XP・英語版の Windows 7 のシェルです（このリポジトリの 45d7286）。`setup.sh` は使わず、prefix は `prefix/create.py`・
  `prefix/reactos.py`・`prefix/win7.py`、セッションは自前の起動スクリプトから `session/supervisor.py` で動かしました。labwc は `wayland/build.sh` と同じバージョン、
  パッチ、オプションで ARM64 向けにビルドしました。
  ARM64 の Debian 13 での `setup.sh` は試していません。
- FEX では、同じ Wine で作った prefix に 32 ビットの DLL（`syswow64`）が揃わず、32 ビットのシェルが動きませんでした
  （[docs/history/investigations.md](docs/history/investigations.md) の「ARM64 の Box64 と FEX」）。

リリースのタグからなら、`setup.sh` がリリースの x86-64 の Wine を取得し、Box64 を通すディレクトリ（`.local/wine-box64`）を
作ってそれを使います（未テスト）。Box64 を入れ（下の 3.）、x86-64 のライブラリ（下の 2.）を `--box64-libs` で渡します。

```sh
scripts/setup.sh --shell reactos --box64-libs /path/to/debian/usr/lib/x86_64-linux-gnu
```

手作業で用意するときは、次のとおりです。

1. x86-64 の Debian 13 のマシン（またはそこで `scripts/debian.sh` の chroot）で Wine をビルドします（`./wine/build.sh`）。
   リリースの `win4wine-wine-…-linux-amd64.tar.xz` を展開したものでも構いません。
2. その `.local/wine-install` と、x86-64 の Debian 13 のファイルシステム（chroot なら `.local/debian`）を ARM64 のマシンにコピーします。
   Box64 が自分の ARM64 のものに置き換えないライブラリ（`libgcc_s.so.1` など）は、そこから読みます。
3. Box64 を入れます（[Box64 のビルドの手引き](https://github.com/ptitSeb/box64/blob/main/docs/COMPILE.md)）。
4. Box64 で Wine を動かすディレクトリを作ります。

   ```sh
   scripts/box64-wine.sh /path/to/wine-install .local/wine-box64 \
       --libs /path/to/debian/usr/lib/x86_64-linux-gnu
   ```

5. それを Wine として使います。`setup.sh` なら `--wine-install .local/wine-box64` です（ARM64 の Debian 13 では未確認）。
   手作業で入れるなら（[docs/development.md](docs/development.md) の「手作業での導入」）、`session.json` の `wine` と、prefix の
   ツールの `--wine` に `.local/wine-box64/bin/wine` を渡します。

- `.local/wine-box64/bin/wine` と `wineserver` は、Box64 で Wine の本体を動かす小さなスクリプトです（リンクにはできません。
  セッションはリンクの先をたどるので、x86-64 の Wine を直接動かして失敗します）。`lib/` と `share/` は Wine のものへのリンクです。
- Box64 ではシェルの起動が遅くなります。Thor では `session.json` の `readiness_timeout` を 90 にしました。

## 3. ログインする

ディスプレイマネージャーを再起動するか、マシンを再起動してください。

- `--greeter` のとき: XP のようこそ画面でユーザーを選び、パスワードを入れます。
- そうでないとき: ログイン画面でセッション「**XP Shell (Wine, X11)**」（`--wayland` のときは「**XP Shell (Wine, Wayland)**」も選べます）を選びます。
- ログイン画面はマシンで一つで、最後に `--greeter` で入れたシェルのものになります（XP、Windows 2000、Windows 7、ReactOS）。その画面からは
  そのシェルに入ります。前にほかのシェルを使っていたユーザーもです（X11 と Wayland は前に使った方）。ほかのシェルに入るには、そのシェルを
  `--greeter` を付けて入れ直す（ログイン画面だけが変わります）か、`greeter/install.sh --remove` で LightDM の普通の画面に戻して
  セッションを選びます。

## 使い方

| やりたいこと | 方法 |
|---|---|
| 日本語入力の切り替え | Ctrl+Space または 全角/半角。通知領域のアイコンのクリックでも切り替えられます |
| Linux のアプリを起動 | スタート → すべてのプログラム（名前に「(Linux)」が付いています） |
| Windows のアプリを入れる | 端末で `wine setup.exe`。セッションの `PATH` の先頭にはこの Wine が入っています |
| セッションの外（ssh、ほかのデスクトップ）から Windows のアプリを起動 | `win4wine-wine setup.exe`（`~/.local/bin`）。セッションと同じ prefix・Wine・設定で動き、見た目もセッションと同じになります。シェルを複数入れたときは、最後に使ったシェルになります（`--shell xp`・`reactos`・`win7`・`win2k` で選べます。セッションの間は、そのシェルだけです）。素の `wine` では `~/.wine` と Wine の標準の見た目になります |
| win4wine の更新、シェルの切り替えと追加 | スタート → すべてのプログラム → 設定 → win4wine の設定 |
| スタートメニュー | Windows キー、Ctrl+Esc |
| ファイル名を指定して実行 / エクスプローラー | Win+R / Win+E |
| ログオフ・終了 | スタート → ログオフ / 終了オプション |

## 設定（`~/.config/win4wine/session.json`）

| キー | 既定 | 意味 |
|---|---|---|
| `wine`, `prefix`, `template` | （setup.sh が書きます） | 使う Wine、共通の prefix、シェルのひな形の絶対パス。`template` が無ければ、`prefix` をそのシェルだけで使います |
| `locale` | `ja_JP.UTF-8`（英語版の XP では `en_US.UTF-8`） | セッションのロケール |
| `input_method` | `fcitx5`（英語版の XP では無し） | 入力メソッド。省くと起動しません |
| `linux_font` | `MS UI Gothic`（英語版の XP と、英語の ReactOS・Windows 7 のシェルでは `Tahoma`） | Linux のアプリのフォント。`null` で変えません |
| `linux_menu` | `true` | Linux のアプリをスタートメニューに入れます |
| `welcome_screen` | `true` | ログイン後とログオフ中に XP の画面（ほかのシェルではそれぞれの「ようこそ」「お待ちください」など）を出します |
| `cursor_theme` | `win4wine-xp` | カーソルのテーマ。`null` で使いません |
| `shutdown_command`, `reboot_command` | `systemctl --no-ask-password poweroff` / `reboot` | 終了オプションで実行するコマンド |
| `outputs` | （無し） | Wayland のセッションの、出力ごとの設定。例: `{"HDMI-A-1": {"scale": 1.5}, "DP-1": {"scale": 1, "position": "2560,0"}}`（`mode` も書けます。出力の名前は `wlr-randr` で見られます） |
| `shell` | `xp` | `reactos` で ReactOS のシェル（`reactos-session.json` に setup.sh が書きます）、`win7` で Windows 7 のシェル（`win7-session.json`）、`win2k` で Windows 2000 のシェル（`win2k-session.json`） |
| `primary` | 一番左の出力 | Wayland のセッションで Win32 の主モニターにする出力の名前。XP のデスクトップとタスクバーはここに出ます |
| `composite` | `true` | Wine のウィンドウの中身を X サーバーに覚えさせます（Composite の自動リダイレクト）。ウィンドウを動かしたり閉じたりしたとき、下の Wine のウィンドウが描き直すまで黒く見えることがなくなります。`false` で使いません |
| `removable` | `true` | USB メモリとメモリーカードを挿したときにマウントし、マイコンピュータに出します（`udisks2` が必要です。どのシェルでも）。XP のシェルでは、LUKS で暗号化したものはパスワードを求めます。`false` でマウントしません。`{"forget_autoplay": true}` で、自動再生の「常に選択した動作を実行する」の記憶をログオンのたびに消します |
| `network_places` | `true` | LAN の Web ページ、プリンタ、SSH のサーバー、コンピュータをマイネットワークに出します（XP のシェル。mDNS に `avahi-daemon` が必要です）。`false` で出しません。`{"show": ["web", "printer"], "limit": 10}` で種類（`web`、`printer`、`ssh`、`computer`）や数（既定は 30）を絞れます。`"grace"` は、いなくなった機器を残しておく秒数です（60） |
| `screen_saver` | `true` | 画面のプロパティで選んだ XP のスクリーンセーバーを、待ち時間の後に動かします（XP のシェル、X11） |
| `lock_screen` | `true` | Win+L、`LockWorkStation`、「パスワードによる保護」で、XP のようこそ画面の見た目のロック画面を出します（XP のシェル、X11。`setup.sh --greeter` が入れる `/etc/pam.d/win4wine-lock` が必要です） |
| `lock_on_suspend` | `true` | ロック画面があるとき、スリープの前と、logind に頼まれたとき（`loginctl lock-session`）にロックします |
| `permission_prompt` | `true` | Linux が管理者のパスワードを求めたとき（XP の「ユーザーアカウント」、`pkexec`、`systemctl` など polkit を使うもの）、デスクトップを暗くしてシェルの見た目のダイアログで確認します（どのシェルでも、X11 と Wayland。`polkitd` が必要です）。`false` では確認せずに拒否するので、「ユーザーアカウント」では何も変えられません |
| `huge_pages` | `true` | `false` で、セッションのプロセスに透過的 huge pages を使わせません。メモリーが少し減ります（LunaticOS の EeePC で 10 MB ほど）。X サーバーは対象外です |
| `dpms` | `0` | 操作が無いまま、モニターの電源を切るまでの秒数（X サーバーの省電力）。`0` で切りません。prefix に電源設定が無いときだけ使います（ふだんは XP の「電源オプション」がモニターの時間とスタンバイを決めます） |
| `window_snap` | `true` | ウィンドウを画面の半分に寄せられます（Windows 7 の Aero Snap。XP には無い機能です）。`false` で使いません。Win+←/→ で左右の半分、Win+↑ で最大化、Win+↓ で元に戻す・最小化、Win+Shift+↑ で縦の最大化、Win+Shift+←/→ で隣のモニターへ、Win+Home とシェイクでほかのウィンドウの最小化。タイトルバーを画面の左右の端へドラッグすると半分に、上端へドラッグすると最大化します。最大化したウィンドウは、タイトルバーをドラッグすると元の大きさに戻ります。次にログインしたときから効きます |
| `tear_free` | 自動 | 完成した画面をモニターの更新に合わせて出し、ウィンドウを動かしたときの横ずれ（ティアリング）を防ぎます（X11）。指定しないと、グラフィックスカードがあれば使い、仮想マシンでは使いません。`true` で常に使い、`false` で使いません |

## 見た目と文字の大きさを変える

XP と Windows 2000 では「画面のプロパティ」（デスクトップの右クリック → プロパティ）、Windows 7 では「個人設定」で、Windows と同じように
変えられます。

テーマ（見た目）、DPI（文字や画面の部品の大きさ）、フォントのスムージング（ClearType）は `setup.sh` でも変えられます。セッションの
Wine が動いている間は変えられないので、ログオフしてから次のようにします。

1. スタート → ログオフ で、ログイン画面に戻ります。
2. Ctrl+Alt+F2 でテキストコンソールに切り替えて同じユーザーでログインします（別のマシンから SSH で入っても構いません）。
3. 次のどれかを実行します。

   ```sh
   cd ~/win4wine
   scripts/setup.sh --media /path/to/WindowsXPSP3.iso --theme classic   # XP の「Windows クラシック」。戻すときは --theme luna
   scripts/setup.sh --media /path/to/WindowsXPSP3.iso --dpi 120          # 文字の大きさ。96 が標準（XP の「通常のサイズ」）
   scripts/setup.sh --media /path/to/WindowsXPSP3.iso --font-smoothing cleartype   # ClearType。戻すときは --font-smoothing standard
   scripts/setup.sh --shell reactos --theme lautus                      # ReactOS のシェル: classic、lautus、lunar、mizu
   ```

4. `exit` でテキストコンソールからログアウトし、Ctrl+Alt+F7 でログイン画面に戻って、ログインし直します。

- テーマを変えると、XP でテーマを選んだときと同じく壁紙も変わります（クラシックは壁紙なし、luna は Bliss）。
- 済んでいる段階は飛ばすので、2 回目からはすぐ終わります（Wine のパッチが変わっていれば、その分を作り直します）。
- DPI を上げると、XP と同じく文字と寸法が大きくなり、アイコンは 32×32 のままです。Linux のアプリも同じ DPI で文字が大きくなります
  （GTK は 192 以上で部品も 2 倍になります）。
- `--font-smoothing cleartype` は、XP の「画面のフォントの縁を滑らかにする」で「ClearType」を選んだのと同じです（既定は XP と同じ「標準」）。
  XP と同じく、MS UI Gothic の小さい文字（メニューなど、22 ピクセルまで）はビットマップのままで、Tahoma や Arial などの文字と大きい文字が
  ClearType になります。Linux のアプリの文字も、液晶の RGB の並びに合わせて描かれます（X11 のセッション）。

Wayland のセッションでは、Linux のアプリは出力ごとの倍率（`outputs` の `scale`）で描かれ、XP のシェルは DPI で描かれて、
どの出力でもぼけません。DPI は主に使う出力の倍率に合わせてください（倍率 1.5 なら 144）。詳しくは [docs/wayland.md](docs/wayland.md) にあります。

## スレッドの同期を速くする（ntsync、任意）

ゲームなど、スレッドの同期が多い Windows のアプリ向けです。普段の操作の速さは変わりません。Linux 6.14 以降のカーネルに
`ntsync` モジュールがあれば、読み込んで、ログインし直すだけです。無ければ今までどおり動きます。

```bash
sudo modprobe ntsync                                         # 今すぐ（ls /dev/ntsync で確かめる）
echo ntsync | sudo tee /etc/modules-load.d/ntsync.conf       # 次の起動からも
```

やめるときは `/etc/modules-load.d/ntsync.conf` を消して再起動します。

## 更新する

### 画面から

スタート → すべてのプログラム → 設定 → 「win4wine の設定」の「更新する」。導入済みのシェルをまとめて更新します。

- 更新の間も作業を続けられます。新しいものは次のログインから使います。更新の途中でログオフすると、終わるまで待ってからログオフします。
- 1 日に 1 回、GitHub に新しいリリースがあるか問い合わせ、あれば通知領域で知らせます。「1 日に 1 回、新しいバージョンを確認して知らせる」を外すと問い合わせません。
- リリースだけを対象にします。「開発中のバージョン（master）も対象にする」を選ぶと、master の最新に更新します（ビルドに時間がかかります）。
- checkout したファイルを書き換えているときや、自分のコミットがあるときは、更新せずにそう知らせます。
- スタートメニューに Linux のアプリを出さない設定（`"linux_menu": false`）では項目も出ません。
  `~/.local/bin/win4wine-wine 'C:\xp\linux-apps\win4wine-settings.exe'` で起動できます。
- この画面が無いバージョンからは、一度だけ下の手順で更新してください。そのあと一度再起動すると、ログイン画面の切り替えも使えます。

### 端末から

```sh
cd ~/win4wine
git fetch --tags
git checkout v0.20.0   # 入れたいリリースのタグ（Releases の一覧から）
scripts/setup.sh --media /path/to/WindowsXPSP3.iso --greeter   # 最初と同じオプションで。--media は 2 回目から省けます
```

タグを checkout すると、git は「detached HEAD」と知らせますが、そのままで構いません。master を `git clone` で入れた環境も、
同じ手順でリリースに移れます。開発中の master を試すときは `git checkout master && git pull` です。

済んでいる段階は省きます。新しく必要になったパッケージを入れ、Wine と bridge が変わっていれば、リリースのタグではそのリリースの
ものを取得し、master などでは変わった部分をビルドし直します。次にログインしたときから新しいものを使います。

セッションの中の端末から実行しても構いません。動いているセッションはログアウトするまで今の Wine のままで、新しい Wine は横
（`.local/wine-install.next`）で待ち、次のログインで入れ替わります。XP のプレフィックスの更新もそのときに行うので、更新後の最初の
ログインは「ようこそ」の画面がふだんより長く（1 分以上、遅いマシンでは数分）出ます。電源を切らずに待ってください（`setup.sh` も最後にそう知らせます）。ログアウトしてテキストコンソールから実行すれば、`setup.sh` の中で済みます。
テーマ、DPI、フォントのスムージングのオプションは、セッションが動いている間は何も変えません（Windows 7 のテーマは変わります）。

- **更新（checkout や pull）のあとは、ログアウトする前に必ず `scripts/setup.sh` を実行し直してください。** 0.18 からセッションと
  ログイン画面が C のプログラムになり、Python 版（`session/supervisor.py` など）は無くなりました。checkout や pull をしただけでは、
  ログイン画面の一覧のセッションが消えたファイルを指したままで、選ぶとすぐに終わります。`setup.sh` は、ほかのシェルの
  セッション（XP、ReactOS、Windows 7 のどれでも、この checkout から入れたもの）も C 版に書き換え、LightDM が使っている
  Python 版のログイン画面も、どのシェルのものでも C 版に置き換えます。シェルごとに実行し直す必要はありません。

- 2026-12 より前に入れた環境では、ウィンドウマネージャーが Python 版（`wm.py`）でした。上のように更新すると libxcb1-dev が入り、
  C 版（`wm.c`）がビルドされて、次のログインから C 版に変わります（ウィンドウのドラッグなどで CPU をずっと少なく使います）。
  Python 版は無くなりました。`session.json` に `"wm"` があっても使いません。トレイの仲介も C 版（`tray.c`）になり、
  そのヘッダー（libxcb の composite・damage・shape・xtest、GLib、GdkPixbuf）も入ります。
  セッションの間常駐するプログラム（USB メモリ、マイネットワーク、ネットワークドライブ、Linux のアプリ、polkit の
  エージェント、logind）と、待機しているロック画面も C 版になり、bridge のビルドでできます。Python 版より合わせて
  150 MB ほどメモリが減ります。
- 2026-12 の更新で、USB メモリ、ネットワークドライブと共有、ユーザーアカウント、プリンタ、スクリーンセーバーとロック画面が
  入りました。更新すると Samba、CUPS などのパッケージが入り、マシンの設定も変わります（上の「2. スクリプトがすること」）。
  ロック画面を使うには、`--greeter` を付けて実行してください。
- **アクセス権の注意（XP のシェル）**: この更新から、XP のセッションでファイルやフォルダのアクセス権（「共有」タブ、
  「このフォルダをプライベートにする」など）を変えると、Linux の権限（POSIX ACL とモード）も同じように変わります。
  逆に Linux で `chmod` などをすると、XP の表示もそれに従います。更新の前に、Wine が残した DACL を
  `.local/bin/w4w dacl-backup save ~/dacl-backup.json` で保存しておくと、`.local/bin/w4w dacl-backup restore ~/dacl-backup.json` で戻せます
  （Linux の権限そのものは `getfacl -R` で保存できます）。

## うまく動かないとき

- セッションのログは `~/.local/state/win4wine/` にあります（前回の分は `*.log.1`）。
- XP のシェルが続けて落ちると、Wine 標準の explorer と xterm に切り替わります。
- ウィンドウマネージャー（`wm.c`）が落ちると、セッションはそれを起動し直して続けます（表示中のウィンドウも、最小化していたウィンドウも
  引き継ぎます）。1 分の間に 3 回落ちたときは、セッションを終えます。ログは `wm.log` です。不具合として知らせて
  もらえると助かります。
- 2026-10-13 より前の `setup.sh` は、新しい prefix の見た目の設定（`Setting the theme failed`）で失敗することがありました。
  更新してから `scripts/setup.sh --media ISO --theme luna`（または `classic`）を実行し直してください。
- ようこそ画面が出ないときは `/var/log/lightdm/seat0-greeter.log` を見てください。必要なものが足りないと、通常の LightDM の画面に切り替わります。

## 元に戻す

```sh
greeter/install.sh --remove                     # ようこそ画面をやめる（LightDM の元の画面に戻ります）
sudo rm /usr/share/xsessions/xp-shell.desktop /usr/local/bin/xp-shell-session   # セッションの登録を消す
sudo rm /usr/share/wayland-sessions/xp-shell-wayland.desktop /usr/local/bin/xp-shell-wayland-session   # Wayland のセッションも
sudo rm /usr/share/xsessions/reactos-shell.desktop /usr/local/bin/reactos-shell-session   # ReactOS のシェルのセッションも
sudo rm /usr/share/wayland-sessions/reactos-shell-wayland.desktop /usr/local/bin/reactos-shell-wayland-session
sudo rm /usr/share/xsessions/windows7-shell.desktop /usr/local/bin/windows7-shell-session   # Windows 7 のシェルのセッションも
sudo rm /usr/share/wayland-sessions/windows7-shell-wayland.desktop /usr/local/bin/windows7-shell-wayland-session
sudo rm /usr/share/xsessions/win2k-shell.desktop /usr/local/bin/win2k-shell-session   # Windows 2000 のシェルのセッションも
sudo rm /usr/share/wayland-sessions/win2k-shell-wayland.desktop /usr/local/bin/win2k-shell-wayland-session
.local/bridge/linux-apps .local/shared --wine .local/wine-install/bin/wine --remove   # 作ったスタートメニューの項目を消す
sudo rm -f /etc/X11/xorg.conf.d/20-win4wine-shadowfb.conf   # 仮想マシンの X の設定を消す（次に X を起動したときから）
sudo .local/bridge/samba-setup --undo     # Samba の設定を元に戻す
sudo .local/bridge/account-setup --undo   # ユーザーアカウントと win4wine の設定の補助プログラム、polkit のアクションを消す
.local/bridge/shell-verbs .local/shared --wine .local/wine-install/bin/wine --remove   # ReactOS と Windows 7 のシェルの右クリックの項目を消す
```

ビルドしたもの、取り出したファイル、prefix は、このチェックアウトの `.local/` を消せば消えます。
スクリプトが入れたパッケージ（LightDM、Samba、CUPS を含みます）、ディスプレイマネージャーの切り替え、グループ（`sambashare`、
`lpadmin`）、CUPS の「PDF」プリンタは元に戻しません。

### GDM などに戻す

`--greeter` を付けると、ディスプレイマネージャーが LightDM に切り替わります。GNOME の GDM などに戻すには、次を実行して再起動します。
ログイン画面が出ないときは、Ctrl+Alt+F3 のテキストコンソールでログインして実行します。

```sh
# Debian、Ubuntu（一覧で gdm3 を選ぶ）
sudo dpkg-reconfigure gdm3
# Arch Linux
sudo systemctl enable --force gdm.service
```

KDE の SDDM なら、`gdm3` を `sddm`、`gdm.service` を `sddm.service` に読み替えます。
