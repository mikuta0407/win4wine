# 導入手順

**日本語** · [English](.github/readme/INSTALL.en.md)

> [!WARNING]
> - Windows XP（と Windows Vista、Windows 7、Windows 8、Windows 8.1、Windows 10、Windows 2000 とそれより前の Windows）の ISO はご自身で入手してください。利用は自己責任でお願いします（[README の注意](README.md#注意)）。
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
  どちらかは ISO から自動で判断します。**Windows XP Professional x64 Edition の ISO** も使えます（実験的。確かめたのは英語版 SP1）。
  中の 32bit のファイルで XP のシェルを動かします。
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
| `--media PATH` | XP の ISO または Windows ディレクトリ（必須）。`--shell win7` では Windows 7 SP1 x64 の ISO、`--shell vista` では Windows Vista SP2 x64 の ISO、`--shell win8` では Windows 8（8.0）x64 の ISO、`--shell win81` では Windows 8.1 x64 の ISO、`--shell win10` では Windows 10 Enterprise 2015 LTSB x64 の ISO、`--shell win1507` では Windows 10 バージョン 1507（Home、Pro）x64 の ISO、`--shell win2k` では Windows 2000 SP4 の ISO、`--shell nt4` では Windows NT Workstation 4.0 の ISO、`--shell nt351` では Windows NT Workstation 3.51 の ISO、`--shell winme`、`win98`、`win95` ではその Windows の ISO、`--shell wfw311` では Windows for Workgroups 3.11 の ISO かフォルダー、`--shell win211`、`win101` ではディスクのイメージの 7z、zip、フォルダー |
| `--greeter` | ログイン画面を XP のようこそ画面にします（LightDM をディスプレイマネージャーにします） |
| `--no-greeter` | 今のログイン画面のままにします（既定）。XP のカーソルだけ入れます |
| `--theme luna\|classic` | 見た目です。`luna`（既定。XP の「Windows XP」のテーマ、XP 形式のスタートメニュー、壁紙 Bliss）か `classic`（XP の「Windows クラシック」のテーマ、クラシック形式のスタートメニュー、壁紙なし）。ReactOS のシェルでは `classic`（既定）、`lautus`、`lunar`、`mizu`。Windows 7 と Windows Vista のシェルでは `basic`（既定。ベーシック）、`aero`（Aero のガラス）、`classic`（「Windows クラシック」） |
| `--dpi N` | 画面の DPI（XP の「DPI 設定」）です。96（通常）、120（大きいサイズ）、または 19〜480 の任意の値。XP のシェル、セッションの Linux のアプリ、ようこそ画面に効きます |
| `--wayland` | Wayland のセッション「XP Shell (Wine, Wayland)」も入れます（labwc と wlroots をビルドします）。モニターごとの倍率、125%・150% などの倍率が使え、Wayland のアプリにも XP の枠が付きます。`--greeter` と一緒なら、ようこそ画面の既定のセッションになります。**X11 のセッション以上に実験的です**（確認した範囲が狭く、既知の制限があります。[docs/wayland.md](docs/wayland.md)） |
| `--wine-install DIR` | 別の Debian 13 マシンでビルドした Wine（その `.local/wine-install` をコピーしたもの）を使い、ここではビルドしません |
| `--build-wine` | リリースのタグからでも、ビルド済みの Wine を取得せずにここでビルドします |
| `--box64-libs DIR` | ARM64 で、Box64 に渡す x86-64 のライブラリ（下の「ARM64 のマシン」） |
| `--jobs N` | Wine のビルドの並列数です（既定は CPU の数） |
| `--no-shadowfb` | 仮想マシンで、X の描き方を変えません（下の「2. スクリプトがすること」の 8） |
| `--shell reactos` | XP のシェルの代わりに ReactOS のシェルを入れます（`--media` は不要です。下の「ReactOS のシェル」） |
| `--shell win7` | Windows 7 のシェル（実験的）を入れます。`--media` に Windows 7 の ISO を渡します（下の「Windows 7 のシェル」） |
| `--shell vista` | Windows Vista のシェル（実験的）を入れます。`--media` に Windows Vista の ISO を渡します（下の「Windows Vista のシェル」） |
| `--shell win8` | Windows 8 のデスクトップ（実験的）を入れます。`--media` に Windows 8 の ISO を渡します（下の「Windows 8、8.1、10 のデスクトップ」） |
| `--shell win81` | Windows 8.1 のデスクトップ（実験的）を入れます。`--media` に Windows 8.1 の ISO を渡します（同じ節） |
| `--shell win10` | Windows 10 のデスクトップ（実験的）を入れます。`--media` に Windows 10 Enterprise 2015 LTSB の ISO を渡します（同じ節） |
| `--shell win1507` | Windows 10 バージョン 1507（Home、Pro）のデスクトップと、付属の電卓、アラーム、ボイス レコーダー（実験的）を入れます。`--media` にその ISO を渡します（同じ節） |
| `--shell win2k` | Windows 2000 のシェルを入れます。`--media` に Windows 2000 の ISO を渡します（下の「Windows 2000 のシェル」） |
| `--shell nt4` | Windows NT 4.0 のシェル（実験的）を入れます。`--media` に Windows NT Workstation 4.0 の ISO を渡します（下の「Windows NT 4.0 のシェル」） |
| `--shell nt351` | Windows NT 3.51 のシェル（実験的）を入れます。`--media` に Windows NT Workstation 3.51 の ISO を渡します（下の「Windows NT 3.51 のシェル」） |
| `--shell winme`、`win98`、`win95` | Windows Me、98、95 のシェル（実験的）を入れます（下の「Windows Me、98、95 のシェル」） |
| `--shell wfw311`、`win211`、`win101` | Windows for Workgroups 3.11、2.11、1.01 のシェル（実験的）を入れます（下の「Windows 3.11、2.11、1.01 のシェル」） |
| `--lang ja\|en` | ReactOS のシェルの言語です（既定は今のロケールが日本語なら `ja`、ほかは `en`）。作った prefix はその言語のままなので、変えるときは `.local/prefix-reactos` を移してから実行します |

途中で失敗しても、そのまま実行し直せば、済んだ段階は飛ばします。ビルドしたものはすべて、このチェックアウトの `.local/` に入ります。

## 2. スクリプトがすること

1. パッケージを入れます（Wine のビルドの依存、Xorg、fcitx5 + Mozc など）。ディスプレイマネージャーが無ければ LightDM も入れます。
2. Wine を用意します（`.local/wine-install`）。リリースのタグを取得したときは、そのリリースに添付したビルド済みの Wine と
   w4w を取得し、リリースの SHA256SUMS で確認します。Wine は x86_64 用（ARM64 では Box64 で動かします。下の
   「ARM64 のマシン」）と i386 用（未テスト）です。master などでは、Wine 11.0 を
   取得してパッチを当ててビルドします（4 コアで 1 時間半ほど。ログは `.local/wine-build.log`）。ビルドの間は、段階、コンパイルしたファイルの数と割合、残りの目安の時間、出力の最後の数行だけを画面に出します。
3. bridge（ウィンドウマネージャー、トレイの仲介、代理ウィンドウ）をビルドします。ウィンドウマネージャー（`bridge-wm/wm.c`）と
   トレイの仲介（`bridge-wm/tray.c`）には、gcc と libxcb・GLib・GdkPixbuf のヘッダーが必要です（setup.sh が入れます）。
   ビルドできないときは、ここで止まります。
4. ISO から必要なファイルだけを取り出します（`.local/assets`）。XP の言語（日本語か英語）もここで判断します。
5. XP の言語のロケール（`ja_JP.UTF-8` か `en_US.UTF-8`）を作ります。
6. XP 用の Wine の prefix を作ります（`.local/prefix`）。フォントなどはその XP に合わせます（下の「英語版の XP」）。
7. `~/.config/win4wine/session.json` を書き、セッション「XP Shell (Wine, X11)」を登録します。
8. 仮想マシンで、画面のメモリーから読み戻すのが遅い仮想グラフィックカード（QEMU の標準の VGA、Hyper-V、VirtualBox の
   VBoxVGA・VBoxSVGA）なら、X がまずメモリーの中に描くようにします（`/etc/X11/xorg.conf.d/20-win4wine-shadowfb.conf`、
   modesetting の ShadowFB）。ウィンドウを動かしたときの X の負担がおよそ半分以下になります。マシンの X のすべてのセッションに効きます。
   `--no-shadowfb` で省けます。virtio-gpu や VMware の仮想グラフィックカードでは何もしません。
9. `--greeter` のときは XP のようこそ画面を入れます。XP のシェルのロック画面が使う PAM の設定（`/etc/pam.d/win4wine-lock`）も入れます。
10. `--wayland` のときは labwc と wlroots にパッチを当ててビルドし（`.local/labwc-install`。ログは `.local/labwc-build.log`）、
   セッション「XP Shell (Wine, Wayland)」も登録します。
11. 最後に、作ってあるすべてのデスクトップの prefix を更新します（使用中のものは次のログオンで更新されます）。セッションの中の端末から実行してもかまいません。

USB メモリ、ネットワークドライブと共有、ユーザーアカウント、プリンタのために、マシンの設定も次のように変えます
（LunaticOS から取り込んだ機能です）。

- **Samba（XP のシェル）**: パッケージを入れたときに `smbd` と `nmbd` を止め、起動時にも動かないようにします（セッションが、共有している
  フォルダがある間だけ動かします）。`.local/bridge/samba-setup`（`session/samba-setup.c`）が `/etc/samba/smb.conf` の `[homes]`・`[printers]`・`[print$]` を
  無効にし、共有にアクセスしてきたユーザーを、ログインできないシステムアカウント `win4wine-net` として扱う設定を追加します（アカウントが無ければ作ります。元のファイルは `smb.conf.win4wine-orig` に残ります）。このユーザーが
  `smbd` と `nmbd` を起動・停止できる polkit の規則（`/etc/polkit-1/rules.d/50-win4wine-samba.rules`）も置きます。
  共有に必要なグループ（Debian は `sambashare`、Fedora は `usershares`）にこのユーザーを入れます（次のログインから）。Fedora では SELinux の
  `samba_enable_home_dirs` を有効にします（ホームの中のフォルダを共有するため）。Arch Linux では `smb.conf` が無いので、共有は使えません。
- **ユーザーアカウント（XP、Windows Vista、Windows 7 のシェル）**: XP と Windows 7 の「ユーザーアカウント」が Linux のアカウントを変えるための root の補助プログラム
  （`/usr/local/libexec/win4wine-account`）と、それを管理者のパスワードの後でだけ実行させる polkit のアクション
  （`/usr/share/polkit-1/actions/org.win4wine.account.policy`）を置きます（`session/account-setup.c` の `.local/bridge/account-setup`）。
  作ったアカウントは共有のためのもので、ログイン画面には出ません。
- **プリンタ**: CUPS を有効にし、プリンタを管理するグループ（Debian は `lpadmin`、Arch Linux と Fedora は `sys`）にこのユーザーを入れます。
  プリンタが無ければ、PDF を作るプリンタ「PDF」を作って既定にします。プリンタは Linux の「プリンタの設定」
  （`system-config-printer`）で追加します。XP の「プリンタの追加」は、Windows のドライバーでは印刷できないので出しません。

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

日本語版から英語版へ（またはその逆に）切り替えるときは、取り出したファイルと prefix を別の場所に移してから、もう一方の ISO で
`setup.sh` を実行し直します。`setup.sh` は、それらが既にあれば作り直さないためです。ビルドした Wine はそのまま使います。
`session.json` のロケールと日本語入力の設定は `setup.sh` が書き換えます。ログオフし、Ctrl+Alt+F2 のテキストコンソール（または SSH）で:

```sh
cd ~/win4wine
mv .local/assets .local/assets-ja
mv .local/prefix .local/prefix-ja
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
- prefix は `.local/prefix-reactos`、設定は `~/.config/win4wine/reactos-session.json`、セッションは「**ReactOS Shell (Wine, X11)**」です。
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
- prefix は `.local/prefix-win7`、設定は `~/.config/win4wine/win7-session.json`、セッションは「**Windows 7 Shell (Wine, X11)**」です。
  XP や ReactOS のシェルと並べて入れられます（Wine と bridge は共通です）。
- Windows 7 の Aero のカーソルを入れます。`--greeter` を付けると、ログイン画面も Windows 7 のログオン画面になります。
- `--wayland` を付けると、Wayland のセッション「Windows 7 Shell (Wine, Wayland)」も入れます（X11 のセッション以上に実験的です。
  [docs/wayland.md](docs/wayland.md)）。
- 既定は Aero の見た目（後ろがぼけて透けるウィンドウの枠、タスクバー、スタートメニューと、影）です。コントロール パネルの
  「個人設定」で、いつでも「Windows 7 ベーシック」、「Windows クラシック」や別の Aero のテーマに切り替えられます（すぐに変わります）。
  `--theme basic` か `--theme classic` を付けると、はじめからその見た目で入れます。`--dpi` も使えます。
- Aero のガラスは X11 のセッションだけで、Wayland のセッションはベーシックのままです。OpenGL や Direct3D で描くウィンドウの枠もベーシックです。
- 確認したのは日本語版の Windows 7 Professional SP1 です。英語版は、日本語版のメディアの文字（MUI）を英語の言語パック（KB2483139）のものに入れ替えて確認しました（英語版のメディアそのものはまだ試していません）。言語はメディアから判断し、英語版では英語のロケール（`en_US.UTF-8`）で入れます。詳しくは [docs/windows7.md](docs/windows7.md) にあります。

## Windows Vista のシェル（実験的）

Windows Vista SP2 x64 の ISO があれば、Windows Vista のシェル（Windows Vista の Aero の見た目）を入れられます。

```sh
scripts/setup.sh --shell vista --media /path/to/WindowsVistaSP2x64.iso
```

- 仕組みは Windows 7 のシェルと同じで、`--greeter`、`--wayland`、`--theme aero|basic|classic`、`--dpi` も同じに使えます。
- ファイルは `.local/assets-vista`、prefix は `.local/prefix-vista`、設定は `~/.config/win4wine/vista-session.json`、
  セッションは「**Windows Vista Shell (Wine, X11)**」です。ほかのシェルと並べて入れられます。
- 確認したのは英語版の Windows Vista Ultimate SP2 だけです。

## Windows 8、8.1、10 のデスクトップ（実験的）

Windows 8（8.0）、Windows 8.1、Windows 10 Enterprise 2015 LTSB の x64 の ISO があれば、そのデスクトップを入れられます。

```sh
scripts/setup.sh --shell win8 --media /path/to/Windows8x64.iso
scripts/setup.sh --shell win81 --media /path/to/Windows8.1x64.iso
scripts/setup.sh --shell win10 --media /path/to/Windows10LTSB2015x64.iso
scripts/setup.sh --shell win1507 --media /path/to/Win10_1507_x64.iso
```

- タスク バー、デスクトップ、リボンの付いたエクスプローラーは Windows 8 のもので、平らな枠と色も Windows 8 のテーマで描きます。
- **Windows 8.0 では、スタート画面、チャーム、検索、アプリの切り替えも Windows 8 のものです。** Microsoft のアプリのうち「PC 設定」
  （設定チャームの「PC 設定の変更」）と「リーダー」（PDF。「すべてのアプリ」と検索にあります）が動きます。ほかのアプリは入れません。
  アプリは Windows のサンドボックスなしで動きます。つまり、ほかのプログラムと同じだけのことができます。PDF のダブルクリックでは
  「リーダー」は開きません。
- **Windows 8.1 でも、これらは Windows 8.1 のものです。** スタート画面のタイル（ピン留め、大きさ）、画面を分けて二つのアプリを並べる
  表示、Win+Tab、Alt+Tab も同じです。動くアプリは「PC 設定」「電卓」「アラーム」「サウンド レコーダー」「リーダー」です。
  メールや天気など、HTML で書かれたアプリとストアは入れません。「サウンド レコーダー」が初めてマイクを使うときは、使ってよいか
  一度だけ聞きます（答えは「PC 設定」の「プライバシー」で変えられます）。アラームは、ログインしている間だけ鳴ります。
  検索は Bing に何も送りません（「Bing を使ってオンライン検索する」は切ってあります）。
- **Windows 10 では、スタート メニュー、タスク ビュー、アクション センター、時計、音量のパネル、「設定」アプリも Windows 10 のものです。**
  スタートにはタイルと「すべてのアプリ」があり、Linux のプログラムもフォルダーに分けて並びます。検索ボックスとネットワークの
  アイコンは win4wine のパネルを開きます（LTSB のディスクには Cortana が無く、Windows のネットワークの一覧は Windows の Wi-Fi の
  サービスを使うためです）。「設定」には空のままのページがあります。バージョン 1507 では「電卓」
  「アラーム & クロック」「ボイス レコーダー」も動き、アラームとタイマーの通知が出ます（ログイン中だけ）。ほかのストア アプリはありません。
- X11 のセッションだけです（`--wayland` は使えません）。`--theme` と `--greeter`（Windows 8 のログオン画面）もありません。
- ファイルは `.local/assets-win8`、prefix は `.local/prefix-win8`、設定は `~/.config/win4wine/win8-session.json`、
  セッションは「**Windows 8 Shell (Wine, X11)**」です。Windows 8.1 では、それぞれ `win81` の付いた名前と
  「**Windows 8.1 Shell (Wine, X11)**」になります。Windows 10 では
  `win10` と「**Windows 10 Shell (Wine, X11)**」、バージョン 1507 では `win1507` と「**Windows 10 1507 Shell (Wine, X11)**」です。ほかのシェルと（8、8.1、10 どうしも）並べて入れられます。
- 「個人設定」のページは開けず、エクスプローラーの「デスクトップの背景として設定」も効きません（元の背景に戻ります）。
  Windows 8 のシェルが Windows のライセンス認証を確かめ、Wine にはそれが無いためです。win4wine はこの確認を回避しません。
- **Windows 8.1 と 10 には壁紙がありません。** 同じ確認ができないと、これらのシェルは付属の壁紙も消します。背景は単色（青）で、
  色は `HKCU\Control Panel\Colors` の `Background` で変えられます。右下に「Windows 8.1 Pro」のようなエディション名も出ます。
- Windows 10 を取り出すときに、展開した `install.wim` のために 3 GB ほどの空きが要ります。スタート メニューが動く前に入れた
  Windows 10 には、`scripts/setup.sh --shell win10 --media ...` をもう一度実行すると入ります。
- 確認したのは英語版の Windows 8（9200）、Windows 8.1 with Update（9600）、Windows 10 Enterprise 2015 LTSB と
  Windows 10 Pro バージョン 1507（どちらも 10240）だけです。
  ほかの版の Windows 10 は試していません。

## Windows 2000 のシェル

Windows 2000 Professional SP4 の ISO（SP4 を統合したもの）があれば、Windows 2000 のシェルを入れられます。

```sh
scripts/setup.sh --shell win2k --media /path/to/Windows2000SP4.iso
```

- ISO の `I386` から、シェルが使うファイルだけを `.local/assets-win2k` に取り出します。言語はメディアで決まります（日本語と英語）。
  非公式の拡張カーネルを統合したメディアは使えません（[docs/win2k.md](docs/win2k.md) の「メディア」）。
- prefix は `.local/prefix-win2k`、設定は `~/.config/win4wine/win2k-session.json`、セッションは「**Windows 2000 Shell (Wine, X11)**」です。
  ほかのシェルと並べて入れられます（Wine と bridge は共通です）。
- Windows 2000 のカーソルを入れます。`--greeter` を付けると、ログイン画面も Windows 2000 のログオン画面になります。
- `--wayland` を付けると、Wayland のセッション「Windows 2000 Shell (Wine, Wayland)」も入れます（X11 のセッション以上に実験的です）。
  `--dpi` も使えます。`--theme` はありません（見た目は Windows 2000 の「デザイン」で変えます）。
- yuyukkuri さんの PR #14 を元にしています。できることと制限は [docs/win2k.md](docs/win2k.md) にあります。

## Windows NT 4.0 のシェル

Windows NT Workstation 4.0（x86、英語版）の CD の ISO があれば、Windows NT 4.0 のシェルを入れられます（実験的）。

```bash
scripts/setup.sh --shell nt4 --media /path/to/nt4.iso
```

- CD の `I386` から、シェルが使うファイルだけを `.local/assets-nt4` に取り出します。英語のメディアだけです。
- prefix は `.local/prefix-nt4`、設定は `~/.config/win4wine/nt4-session.json`、セッションは「**Windows NT 4.0 Shell (Wine, X11)**」です。
  ほかのシェルと並べて入れられます（Wine とブリッジは共通）。
- X11 のセッションだけで、`--greeter`、`--theme`、`--wayland` はありません。`--dpi` は使えます。
- できることと制限は [docs/nt4.md](docs/nt4.md) にあります。

## Windows NT 3.51 のシェル

Windows NT Workstation 3.51（x86、英語版）の CD の ISO があれば、プログラム マネージャのデスクトップを入れられます（実験的）。

```bash
scripts/setup.sh --shell nt351 --media /path/to/nt351.iso
```

- CD の `I386` から、シェルが使うファイルだけを `.local/assets-nt351` に取り出します。英語のメディアだけです。
- prefix は `.local/prefix-nt351`、設定は `~/.config/win4wine/nt351-session.json`、セッションは
  「**Windows NT 3.51 Shell (Wine, X11)**」です。ほかのシェルと並べて入れられます。
- X11 のセッションだけで、`--greeter`、`--theme`、`--wayland` はありません。`--dpi` は使えます。
- できることと制限は [docs/nt351.md](docs/nt351.md) にあります。

## Windows Me、98、95 のシェル

Windows Me、98 Second Edition、95（英語版）の CD の ISO があれば、そのシェルを入れられます（実験的）。

```bash
scripts/setup.sh --shell win98 --media /path/to/win98.iso
```

- CD のセットアップの INF に従って、シェルが使うファイルだけを `.local/assets-win98`（`winme`、`win95`）に取り出します。
- prefix は `.local/prefix-win98`、設定は `~/.config/win4wine/win98-session.json`、セッションは
  「**Windows 98 Shell (Wine, X11)**」です。ほかのシェルと並べて入れられます。
- X11 のセッションだけで、`--greeter`、`--theme`、`--wayland` はありません。`--dpi` は使えます。
- できることと制限は [docs/win9x.md](docs/win9x.md) にあります。

## Windows 3.11、2.11、1.01 のシェル

Windows for Workgroups 3.11、Windows/386 2.11、Windows 1.01（英語版）のディスクがあれば、プログラム マネージャや
MS-DOS Executive のデスクトップを入れられます（実験的）。

```bash
scripts/setup.sh --shell wfw311 --media /path/to/wfw311.iso
scripts/setup.sh --shell win211 --media /path/to/win211.7z
scripts/setup.sh --shell win101 --media /path/to/win101.img
```

- 3.11 は ISO か、全部のディスクの中身を入れたフォルダー、2.11 と 1.01 はディスクのイメージを入れた 7z、zip、フォルダーです。
  1.01 は、インストール済みのディスクのイメージ 1 つでもかまいません。
- prefix は `.local/prefix-NAME`、設定は `~/.config/win4wine/NAME-session.json` です（NAME は `wfw311`、`win211`、`win101`）。
- X11 のセッションだけで、`--greeter`、`--theme`、`--wayland` はありません。
- できることと制限は [docs/windows1-3.md](docs/windows1-3.md) にあります。

## ARM64 のマシン（Box64、実験的）

ARM64 の Linux では、x86-64 用にビルドした Wine を [Box64](https://github.com/ptitSeb/box64) で動かします。
labwc（`wayland/build.sh`）と `w4w`（Go。`w4w/build.sh`）は、その ARM64 のマシンのものを使います。

- 確認したのは AYN Thor（Snapdragon 8 Gen 2）の Fedora 44 系の OS で、Box64 0.4.5、Wayland のセッション、ReactOS・
  英語版の XP・英語版の Windows 7 のシェルです（このリポジトリの 45d7286）。`setup.sh` は使わず、prefix は `prefix/create.py`・
  `prefix/reactos.py`・`prefix/win7.py`、セッションは自前の起動スクリプトから `session/supervisor.py` で動かしました。labwc は `wayland/build.sh` と同じ版、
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
- ログイン画面はマシンで一つで、最後に `--greeter` で入れたシェルのものになります（XP、Windows 2000、Windows Vista、Windows 7、ReactOS）。その画面からは
  そのシェルに入ります。前にほかのシェルを使っていたユーザーもです（X11 と Wayland は前に使った方）。ほかのシェルに入るには、そのシェルを
  `--greeter` を付けて入れ直す（ログイン画面だけが変わります）か、`greeter/install.sh --remove` で LightDM の普通の画面に戻して
  セッションを選びます。

## 使い方

| やりたいこと | 方法 |
|---|---|
| 日本語入力の切り替え | Ctrl+Space または 全角/半角。通知領域のアイコンのクリックでも切り替えられます |
| Linux のアプリを起動 | スタート → すべてのプログラム（名前に「(Linux)」が付いています） |
| Windows のアプリを入れる | 端末で `wine setup.exe`。セッションの `PATH` の先頭にはこの Wine が入っています |
| セッションの外（ssh、ほかのデスクトップ）から Windows のアプリを起動 | `win4wine-wine setup.exe`（`~/.local/bin`）。セッションと同じ prefix・Wine・設定で動き、見た目もセッションと同じになります。シェルを複数入れたときは `--shell xp`・`reactos`・`win7`・`vista` で選びます。素の `wine` では `~/.wine` と Wine の標準の見た目になります |
| スタートメニュー | Windows キー、Ctrl+Esc |
| ファイル名を指定して実行 / エクスプローラー | Win+R / Win+E |
| ログオフ・終了 | スタート → ログオフ / 終了オプション |

## 設定（`~/.config/win4wine/session.json`）

| キー | 既定 | 意味 |
|---|---|---|
| `wine`, `prefix` | （setup.sh が書きます） | 使う Wine と prefix の絶対パス |
| `locale` | `ja_JP.UTF-8`（英語版の XP では `en_US.UTF-8`） | セッションのロケール |
| `input_method` | `fcitx5`（英語版の XP では無し） | 入力メソッド。省くと起動しません |
| `linux_font` | `MS UI Gothic`（英語版の XP と、英語の ReactOS・Windows 7 のシェルでは `Tahoma`） | Linux のアプリのフォント。`null` で変えません |
| `linux_menu` | `true` | Linux のアプリをスタートメニューに入れます |
| `welcome_screen` | `true` | ログイン後とログオフ中に XP の画面（Windows 7 のシェルでは「ようこそ」「ログオフしています」など）を出します |
| `cursor_theme` | `win4wine-xp` | カーソルのテーマ。`null` で使いません |
| `shutdown_command`, `reboot_command` | `systemctl --no-ask-password poweroff` / `reboot` | 終了オプションで実行するコマンド |
| `outputs` | （無し） | Wayland のセッションの、出力ごとの設定。例: `{"HDMI-A-1": {"scale": 1.5}, "DP-1": {"scale": 1, "position": "2560,0"}}`（`mode` も書けます。出力の名前は `wlr-randr` で見られます） |
| `shell` | `xp` | `reactos` で ReactOS のシェル（`reactos-session.json` に setup.sh が書きます）、`win7` で Windows 7 のシェル（`win7-session.json`）、`vista` で Windows Vista のシェル（`vista-session.json`）、`win8` で Windows 8 のデスクトップ（`win8-session.json`）、`win81` で Windows 8.1 のデスクトップ（`win81-session.json`）、`win10` で Windows 10 のデスクトップ（`win10-session.json`）、`win1507` でバージョン 1507 のデスクトップ（`win1507-session.json`）、`win2k` で Windows 2000 のシェル（`win2k-session.json`）、`nt4` で Windows NT 4.0 のシェル（`nt4-session.json`）、`nt351` で Windows NT 3.51 のシェル（`nt351-session.json`）、`winme`、`win98`、`win95`、`wfw311`、`win211`、`win101` でその Windows のシェル（`NAME-session.json`） |
| `primary` | 一番左の出力 | Wayland のセッションで Win32 の主モニターにする出力の名前。XP のデスクトップとタスクバーはここに出ます |
| `composite` | `true` | Wine のウィンドウの中身を X サーバーに覚えさせます（Composite の自動リダイレクト）。ウィンドウを動かしたり閉じたりしたとき、下の Wine のウィンドウが描き直すまで黒く見えることがなくなります。`false` で使いません |
| `aero` | `true` | `true` で、Windows Vista から 10 までのシェルのセッションで、コンポジター（`glass`）を動かします（X11）。Windows 7 と Vista では、ガラスを使うかは「個人設定」のテーマで決まります。`false` にすると、いつもガラスなしです。Windows 8、8.1、10 では枠の描画に要ります |
| `removable` | `true` | USB メモリとメモリーカードを挿したときにマウントし、マイコンピュータに出します（`udisks2` が必要です。どのシェルでも）。XP のシェルでは、LUKS で暗号化したものはパスワードを求めます。`false` でマウントしません。`{"forget_autoplay": true}` で、自動再生の「常に選択した動作を実行する」の記憶をログオンのたびに消します |
| `network_places` | `true` | LAN の Web ページ、プリンタ、SSH のサーバー、コンピュータをマイネットワークに出します（XP のシェル。mDNS に `avahi-daemon` が必要です）。`false` で出しません。`{"show": ["web", "printer"], "limit": 10}` で種類（`web`、`printer`、`ssh`、`computer`）や数（既定は 30）を絞れます。`"grace"` は、いなくなった機器を残しておく秒数です（60） |
| `screen_saver` | `true` | 画面のプロパティで選んだ XP のスクリーンセーバーを、待ち時間の後に動かします（XP のシェル、X11） |
| `lock_screen` | `true` | Win+L、`LockWorkStation`、「パスワードによる保護」で、XP のようこそ画面の見た目のロック画面を出します（XP のシェル、X11。`greeter/install.sh --lock` が入れる `/etc/pam.d/win4wine-lock` が必要です） |
| `lock_on_suspend` | `true` | ロック画面があるとき、スリープの前と、logind に頼まれたとき（`loginctl lock-session`）にロックします |
| `permission_prompt` | `true` | Linux が管理者のパスワードを求めたとき（XP の「ユーザーアカウント」、`pkexec`、`systemctl` など polkit を使うもの）、デスクトップを灰色にして XP の見た目のダイアログで確認します（XP のシェル、X11。`polkitd` が必要です）。`false` では確認せずに拒否するので、「ユーザーアカウント」では何も変えられません |
| `huge_pages` | `true` | `false` で、セッションのプロセスに透過的 huge pages を使わせません。メモリーが少し減ります（LunaticOS の EeePC で 10 MB ほど）。X サーバーは対象外です |
| `dpms` | `0` | 操作が無いまま、モニターの電源を切るまでの秒数（X サーバーの省電力）。`0` で切りません。prefix に電源設定が無いときだけ使います（ふだんは XP の「電源オプション」がモニターの時間とスタンバイを決めます） |
| `window_snap` | `true` | ウィンドウを画面の半分に寄せられます（Windows 7 の Aero Snap。XP には無い機能です）。`false` で使いません。Win+←/→ で左右の半分、Win+↑ で最大化、Win+↓ で元に戻す・最小化、Win+Shift+↑ で縦の最大化、Win+Shift+←/→ で隣のモニターへ、Windows 7 以降のデスクトップでは Win+Home とシェイクでほかのウィンドウの最小化。タイトルバーを画面の左右の端へドラッグすると半分に、上端へドラッグすると最大化します。最大化したウィンドウは、タイトルバーをドラッグすると元の大きさに戻ります。次にログインしたときから効きます |
| `tear_free` | `false` | `true` で、Aero でないデスクトップの窓の動きも画面のリフレッシュに合わせて描き、ちらつきと横の切れ目を無くします（グラフィック カードの描画が使えるときだけ。`bridge-wm/frames.c`） |

## 見た目と文字の大きさを変える

「画面のプロパティ」（デスクトップの右クリック → プロパティ）は、XP のシェルでも ReactOS のシェルでも開けません（その部品を
入れていないため。XP ではエラーになり、ReactOS では何も出ません）。テーマ（見た目）、DPI（文字や画面の部品の大きさ）、フォントのスムージング（ClearType）は `setup.sh` で変えます。セッションの Wine が動いている間は
変えられないので、ログオフしてから次のようにします。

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

## 更新する

```sh
cd ~/win4wine
git fetch --tags
git checkout v0.20.0   # 入れたいリリースのタグ（Releases の一覧から）
scripts/setup.sh --media /path/to/WindowsXPSP3.iso --greeter   # 最初と同じオプションで
```

タグを checkout すると、git は「detached HEAD」と知らせますが、そのままで構いません。master を `git clone` で入れた環境も、
同じ手順でリリースに移れます。開発中の master を試すときは `git checkout master && git pull` です。

済んでいる段階は省きます。新しく必要になったパッケージを入れ、パッチが変わっていれば Wine の変わった部分をビルドし直し、bridge を
ビルドし直します。次にログインしたときから新しいものを使います。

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
sudo rm /usr/share/xsessions/windowsvista-shell.desktop /usr/local/bin/windowsvista-shell-session   # Windows Vista のシェルのセッションも
sudo rm /usr/share/xsessions/windows8-shell.desktop /usr/local/bin/windows8-shell-session   # Windows 8 のセッションも
sudo rm /usr/share/xsessions/windows81-shell.desktop /usr/local/bin/windows81-shell-session   # Windows 8.1 のセッションも
sudo rm /usr/share/xsessions/windows10-shell.desktop /usr/local/bin/windows10-shell-session   # Windows 10 のセッションも
sudo rm /usr/share/xsessions/windows1507-shell.desktop /usr/local/bin/windows1507-shell-session   # Windows 10 1507 のセッションも
sudo rm /usr/share/wayland-sessions/windows7-shell-wayland.desktop /usr/local/bin/windows7-shell-wayland-session
sudo rm /usr/share/xsessions/win2k-shell.desktop /usr/local/bin/win2k-shell-session   # Windows 2000 のシェルのセッションも
sudo rm /usr/share/wayland-sessions/win2k-shell-wayland.desktop /usr/local/bin/win2k-shell-wayland-session
sudo rm /usr/share/xsessions/windowsnt4-shell.desktop /usr/local/bin/windowsnt4-shell-session   # Windows NT 4.0 のシェルのセッションも
sudo rm /usr/share/xsessions/windowsnt351-shell.desktop /usr/local/bin/windowsnt351-shell-session   # Windows NT 3.51 のシェルのセッションも
sudo rm /usr/share/xsessions/windowsme-shell.desktop /usr/local/bin/windowsme-shell-session   # Windows Me のシェルのセッションも
sudo rm /usr/share/xsessions/windows98-shell.desktop /usr/local/bin/windows98-shell-session   # Windows 98 のシェルのセッションも
sudo rm /usr/share/xsessions/windows95-shell.desktop /usr/local/bin/windows95-shell-session   # Windows 95 のシェルのセッションも
sudo rm /usr/share/xsessions/windows311-shell.desktop /usr/local/bin/windows311-shell-session   # Windows for Workgroups 3.11 のシェルのセッションも
sudo rm /usr/share/xsessions/windows211-shell.desktop /usr/local/bin/windows211-shell-session   # Windows 2.11 のシェルのセッションも
sudo rm /usr/share/xsessions/windows101-shell.desktop /usr/local/bin/windows101-shell-session   # Windows 1.01 のシェルのセッションも
.local/bridge/linux-apps .local/prefix --wine .local/wine-install/bin/wine --remove   # 作ったスタートメニューの項目を消す
sudo rm -f /etc/X11/xorg.conf.d/20-win4wine-shadowfb.conf   # 仮想マシンの X の設定を消す（次に X を起動したときから）
sudo .local/bridge/samba-setup --undo     # Samba の設定を元に戻す
sudo .local/bridge/account-setup --undo   # ユーザーアカウントの補助プログラムと polkit のアクションを消す
.local/bridge/shell-verbs .local/prefix-reactos --wine .local/wine-install/bin/wine --remove   # ReactOS のシェルの右クリックの項目を消す（Windows 7 は .local/prefix-win7）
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
