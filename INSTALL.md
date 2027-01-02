# インストール手順

**日本語** · [English](.github/readme/INSTALL.en.md)

> [!WARNING]
> - Windows の ISO はご自身で用意してください。利用は自己責任でお願いします（[README の注意](.github/readme/README.ja.md#注意)）。
> - パッケージの追加や、ログイン画面・Samba などの設定変更を行います。仮想マシンや検証用のマシンで試すことをおすすめします（[変更内容の一覧](docs/setup.md#マシンに加える変更)）。
> - 動作確認は、OS を新規インストールした直後の環境で行っています。

## 必要なもの

| 項目 | 内容 |
|---|---|
| OS | Debian 13（推奨）・12、Ubuntu 24.04・26.04、Fedora 45、Arch Linux（Solus は実験的に対応。NixOS も[実験的に対応](docs/nixos.md)、手順が異なります） |
| CPU | x86_64（ARM64 は[実験的に対応](docs/setup.md#arm64-のマシン)） |
| 空き容量 | リリースバージョン: 10 GB 以上<br>ソースからビルドする場合（master、Debian 12）: 40 GB 以上 |
| ユーザー | `sudo` を使える一般ユーザー |
| ISO | 使いたいシェルのもの（下の表） |

| シェル | 必要な ISO |
|---|---|
| Windows XP | Windows XP Professional SP3（32 ビット） |
| Windows 2000 | Windows 2000 Professional SP4 |
| Windows 7（実験的） | Windows 7 SP1（64 ビット） |
| ReactOS | 不要（自動でダウンロード） |

- ISO は日本語版と英語版に対応しています。言語は自動で判別します。
- XP の ISO が SP3 でないときは、セットアップが初めのうちにそう表示して止まります。
- デスクトップ環境（GNOME など）は不要です。
- Debian 12 では Wine のビルドが必要です（4 コアで約 20 分）。
- Fedora Silverblue などのイメージ型 OS には対応していません。

## インストール

普段ログインするユーザーで実行してください（root では実行しないでください）。

### 1. ダウンロード

```sh
git clone --branch v0.22.0 https://github.com/win4wine/win4wine.git ~/win4wine
cd ~/win4wine
```

`v0.22.0` は最新のリリースです。過去のバージョンは [Releases](https://github.com/win4wine/win4wine/releases) にあります。保存先のパスに空白は使えません。

### 2. セットアップ

使いたいシェルのコマンドを実行します。

| シェル | コマンド |
|---|---|
| Windows XP | `scripts/setup.sh --shell xp --media /path/to/xp.iso --greeter` |
| Windows 2000 | `scripts/setup.sh --shell win2k --media /path/to/win2k.iso --greeter` |
| Windows 7 | `scripts/setup.sh --shell win7 --media /path/to/win7.iso --greeter` |
| ReactOS | `scripts/setup.sh --shell reactos --greeter` |

- `--greeter` を付けると、ログイン画面もそのシェルのデザインになります。今のログイン画面を使い続ける場合は外してください。
- 複数のシェルを使う場合は、シェルごとに実行します。
- 自分だけが使えるようにインストールされます。`--all-users` を付けると、XP（X11）をこのコンピューターのすべてのユーザー用にインストールします（[詳細](docs/setup.md#すべてのユーザー用のインストールxp)）。
- 途中で失敗した場合は、同じコマンドをもう一度実行してください。完了した処理はスキップされます。

### 3. 再起動してログイン

- `--greeter` を付けた場合: ユーザーを選んでパスワードを入力します。
- 付けなかった場合: ログイン画面のセッション一覧から「XP Shell (Wine, X11)」などを選びます。

## 使い方

| やりたいこと | 操作 |
|---|---|
| Linux アプリの起動 | スタート → すべてのプログラム（名前に「(Linux)」が付きます） |
| Windows アプリのインストール | インストーラーをダブルクリック、または端末で `wine setup.exe` |
| 日本語入力の切り替え | 半角/全角、または Ctrl+Space |
| シェルの切り替え・追加、アップデート | スタート → すべてのプログラム → 設定 → win4wine の設定 |
| 別のデスクトップや SSH から Windows アプリを起動 | `win4wine-wine setup.exe` |

### シェル間で共通のもの

インストールしたアプリやデータは、すべてのシェルで共通です。

| 全シェル共通 | シェルごとに別 |
|---|---|
| インストールしたアプリとその設定 | Windows 付属のアプリ |
| デスクトップ、ドキュメント | 壁紙、配色、テーマ、マウスカーソル |
| スタートメニューに追加した項目、ファイルの関連付け | エクスプローラの設定 |

### シェルの切り替え

「win4wine の設定」の「シェル選択」で切り替えます。Wayland のセッションも入れたシェルでは、「画面の方式」で X11 と Wayland を選べます（使用中のシェルのまま方式だけを変えることもできます）。`--greeter` を使っている場合は、ログイン画面のデザインも一緒に切り替わります。
`--greeter` なしで入れたシェルのログイン画面は、「win4wine の設定」での更新のときに入ります。それまでは、切り替えてもログイン画面は前のままです（切り替えのときに表示されます）。

同時に使えるシェルは 1 つです。別のシェルにログインするときは、先にログアウトしてください。

## アップデート

### 画面から

スタート → すべてのプログラム → 設定 → 「win4wine の設定」→「更新する」

- インストール済みのシェルがまとめてアップデートされます。
- **Windows の ISO は、前回と同じ場所に置いたままにしてください。** 新しいバージョンが ISO のファイルを追加で使うことがあります。見つからない場合は、何も変更せずに、ISO を置く場所を表示して止まります。
- 作業を続けたままアップデートできます。次回ログイン時に反映されます。終わるまでは、動作が少し重くなることがあります。
- すべてのユーザー用にインストールした XP では、インストールしたユーザーだけがアップデートできます。
- 「win4wine の設定」が無いバージョンからは、下の「端末から」の手順でアップデートしてください。

### 端末から

```sh
cd ~/win4wine
git fetch --tags
git checkout v0.22.0   # アップデート先のバージョン
scripts/setup.sh --shell xp --greeter   # オプションは初回と同じ。ISO の場所が変わっていなければ --media は省略可
```

- 複数のシェルを使っている場合は、`setup.sh` をシェルごとに実行します。
- **`git checkout` の後は、ログアウトする前に必ず `setup.sh` を実行してください。** 実行しないと、次回ログインできないことがあります。
- 「detached HEAD」と表示されますが、問題ありません。

> [!IMPORTANT]
> アップデート後の初回ログインは、いつもより時間がかかることがあります。電源を切らずにお待ちください。

### シェルごとに環境が分かれていたバージョンから

以前のバージョンでは、アプリやデータがシェルごとに分かれていました。`setup.sh` を実行すると、共通の環境に統合されます。

- **順番**: `setup.sh` を実行したシェルから順に統合します。同じアプリやファイルがある場合は、先に統合したものが残ります。
- **空き容量**: 最初のシェルは約 5 GB、2 つ目以降は約 3 GB 必要です。インストール済みのアプリやデータの大きさには左右されません。足りない場合は統合されず、元の環境のまま動作します。容量を空けてから、もう一度 `setup.sh` を実行してください。
- **元の環境**: 自動では削除されません。問題なく動くことを確認したら、次のフォルダを削除してください。

| シェル | 元の環境 |
|---|---|
| Windows XP | `~/win4wine/.local/prefix` |
| Windows 7 | `~/win4wine/.local/prefix-win7` |
| Windows 2000 | `~/win4wine/.local/prefix-win2k` |
| ReactOS | `~/win4wine/.local/prefix-reactos` |

## 見た目と文字の大きさを変える

| シェル | 変更する場所 |
|---|---|
| Windows XP、Windows 2000 | デスクトップを右クリック → プロパティ |
| Windows 7 | デスクトップを右クリック → 個人設定 |
| ReactOS | `setup.sh` のオプション |

`setup.sh` で変更する場合は、ログアウトして Ctrl+Alt+F2 でテキストコンソールにログインし、次のように実行します。終わったら Ctrl+Alt+F7 でログイン画面に戻ります。

```sh
cd ~/win4wine
scripts/setup.sh --shell xp --theme classic            # XP を「Windows クラシック」にする（戻すときは luna）
scripts/setup.sh --shell xp --dpi 120                  # 文字を大きくする（標準は 96）
scripts/setup.sh --shell xp --font-smoothing cleartype # ClearType を使う（戻すときは standard）
scripts/setup.sh --shell reactos --theme lautus        # ReactOS のテーマを変える
```

## `setup.sh` のオプション

| オプション | 説明 |
|---|---|
| `--shell NAME` | シェルの種類。`xp`、`win2k`、`win7`、`reactos`（省略すると `xp`） |
| `--media PATH` | ISO のパス。2 回目以降は省略可 |
| `--greeter` / `--no-greeter` | ログイン画面を変更する / 変更しない（既定） |
| `--wayland` | Wayland セッションも追加する（実験的。[詳細](docs/wayland.md)） |
| `--theme NAME` | テーマ<br>XP: `luna`（既定）、`classic`<br>Windows 7: `basic`（既定）、`classic`<br>ReactOS: `classic`（既定）、`lautus`、`lunar`、`mizu` |
| `--dpi N` | 画面の DPI。96（標準）、120 など、19〜480 |
| `--font-smoothing NAME` | フォントのスムージング（XP のみ）。`standard`（既定）、`cleartype` |
| `--classic-logon` / `--no-classic-logon` | ようこそ画面の代わりにクラシック ログオンを使う / ようこそ画面に戻す（XP のみ。[詳細](docs/xp-classic-boot.md)、英語） |
| `--boot-screen` / `--no-boot-screen` | XP、Windows 7、Windows 2000 の起動・終了画面（Plymouth）を入れる / 元に戻す（入れるのは XP、Windows 7、Windows 2000 のシェル。initramfs を作り直します）。入れた後は「win4wine の設定」で選んだシェルの画面になります（[詳細](docs/xp-classic-boot.md#boot-and-shutdown-screens)、英語）。2000 を先に導入していた場合は、一度 `--media` が必要です。7 を先に導入していた場合は、起動画面のためにもう一度 ISO が要ります（前回の場所に無ければ `--media`） |
| `--all-users` | XP の X11 セッションをすべてのユーザー用にインストールする（[詳細](docs/setup.md#すべてのユーザー用のインストールxp)）。次回からは省略しても同じです |
| `--this-user-only` | `--all-users` から自分だけのインストールに戻す |
| `--lang ja\|en` | ReactOS の言語（省略すると OS の言語に合わせます） |

ビルド関連など、残りのオプションは [docs/setup.md](docs/setup.md#その他のオプション) にあります。

## うまく動かないとき

| 症状 | 確認すること |
|---|---|
| セッションの調子が悪い | ログ: `~/.local/state/win4wine/`（前回分は `*.log.1`） |
| ログイン画面が表示されない、普通の LightDM の画面になる | ログ: `/var/log/lightdm/seat0-greeter.log` |
| ログインしてもすぐログイン画面に戻る | 初回と同じオプションで `scripts/setup.sh` をもう一度実行する |
| 見慣れない簡素なデスクトップと端末が表示される | シェルが続けてクラッシュしたときの代替画面です。ログを確認してください |

解決しない場合は、ログを添えて [Issue](https://github.com/win4wine/win4wine/issues) でお知らせください。

## アンインストール

1. ログアウトし、Ctrl+Alt+F2 のテキストコンソールでログインします。
2. 次のコマンドを実行します。

   ```sh
   cd ~/win4wine
   # 起動画面を元に戻す（--boot-screen を使った場合）
   boot/install.sh --remove
   # ログイン画面を元に戻す
   greeter/install.sh --remove
   # セッションの登録を削除する
   sudo rm -f /usr/share/xsessions/{xp,win2k,windows7,reactos}-shell.desktop
   sudo rm -f /usr/share/wayland-sessions/{xp,win2k,windows7,reactos}-shell-wayland.desktop
   sudo rm -f /usr/local/bin/{xp,win2k,windows7,reactos}-shell{,-wayland}-session
   # Samba、管理者用の補助プログラム、仮想マシン用の画面設定を元に戻す
   sudo .local/bridge/samba-setup --undo
   sudo .local/bridge/account-setup --undo
   sudo rm -f /etc/X11/xorg.conf.d/20-win4wine-shadowfb.conf
   # ログイン画面の画像を削除する
   sudo rm -rf /var/lib/win4wine/pictures
   # すべてのユーザー用のインストールを削除する
   sudo rm -rf /opt/win4wine /opt/win4wine-2*
   sudo rm -f /usr/local/bin/win4wine-wine
   ```

3. `~/win4wine` を削除します。**インストールした Windows アプリとその設定、Windows 側だけに保存したファイルも消えます。** 必要なデータは先に移してください。すべてのユーザー用にインストールした場合、これらは各ユーザーの `~/.local/share/win4wine` にあります。これも削除します。

次のものは残ります。不要なら手動で戻してください。

- 追加されたパッケージ（LightDM、Samba、CUPS など）
- ユーザーが追加されたグループ（`sambashare`、`lpadmin` など）と、プリンタ「PDF」
- 設定とログ（`~/.config/win4wine`、`~/.local/state/win4wine`）
- すべてのユーザー用のインストールの共有ドキュメント（`/srv/shared-documents`）と、その中の全員のファイル

### GDM などに戻す

`--greeter` を使うと、ログイン画面のプログラムが LightDM に変わります。GNOME の GDM に戻すには、次を実行して再起動します。

```sh
sudo dpkg-reconfigure gdm3                  # Debian、Ubuntu（一覧で gdm3 を選ぶ）
sudo systemctl enable --force gdm.service   # Arch Linux
```

KDE の SDDM の場合は、`gdm3` を `sddm`、`gdm.service` を `sddm.service` に読み替えてください。

## さらに詳しく

| 内容 | ドキュメント |
|---|---|
| マシンに加える変更、設定ファイル、英語版の XP、Docker、ARM64、ntsync | [docs/setup.md](docs/setup.md) |
| 各シェルの対応状況と制限 | [Windows 2000](docs/win2k.md)、[Windows 7](docs/windows7.md)、[ReactOS](docs/reactos.md) |
| Wayland セッション | [docs/wayland.md](docs/wayland.md) |
| ソースからのビルドと開発 | [docs/development.md](docs/development.md) |
