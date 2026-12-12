<p align="center">
  <img src="docs/images/screenshot.png" alt="win4wine: Debian 13 の上で動く Windows XP のシェルと、Linux と Windows のアプリ" width="800" />
</p>
<p align="center">
  <strong>Linux のデスクトップを、Windows XP のシェルで。</strong>
</p>
<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-LGPL--2.1--or--later-blue?style=flat" alt="License: LGPL-2.1-or-later"></a>
  <img src="https://img.shields.io/badge/Debian-13-A81D33?style=flat&logo=debian&logoColor=white" alt="Debian 13">
  <img src="https://img.shields.io/badge/Wine-11.0-8B0000?style=flat" alt="Wine 11.0">
  <img src="https://img.shields.io/badge/status-experimental-orange?style=flat" alt="Status: experimental">
</p>
<p align="center">
  <strong>日本語</strong> ·
  <a href=".github/readme/README.en.md">English</a>
</p>

> [!IMPORTANT]
> **個人の実験的なプロジェクトです。** 日常の作業環境として使えるほど完成してはいません。
> 動作を確かめているのは、**新しくインストールした Debian 13** に導入スクリプトで入れた場合だけです。
> すでに使っている環境（ほかのデスクトップ環境やディスプレイマネージャが入っているものなど）への導入は試していません。
> 試すときは、仮想マシンや試験用のマシンをおすすめします。

## これは何？

Windows XP の `explorer.exe` を、パッチを当てた Wine の上で **Linux のデスクトップシェル**として動かすプロジェクトです。
タスクバー、スタートメニュー、デスクトップ、フォルダウィンドウは XP 本物のものです。Linux のアプリも、XP の枠とタスクバーで扱えます。

Microsoft のファイルは同梱していません。お手元の XP の ISO から、必要なファイルだけを取り出して使います。

XP の ISO が無い方は、XP のシェルの代わりに **[ReactOS](https://reactos.org/) のシェル**（Windows 2000 風のクラシックの見た目）でも
試せます。ReactOS は自由なソフトウェアなので、導入スクリプトが公式のリリースから取得します（[docs/reactos.md](docs/reactos.md)）。

Windows 7 の ISO があれば、**Windows 7 のシェル**（Windows 7 ベーシックの見た目）でも試せます。まだ実験的な試作です（[docs/windows7.md](docs/windows7.md)）。

## できること

- **XP のシェル**: Luna（またはクラシック）のタスクバー、スタートメニュー、デスクトップ、マイ コンピュータ、フォルダウィンドウ。
- **Linux アプリとの統合**: Linux のウィンドウに XP の枠が付き、タスクバー、Alt+Tab、最小化・最大化が XP と同じように動きます。
  Linux のアプリは「すべてのプログラム」に並びます。
- **通知領域**: Linux のトレイアイコン（StatusNotifierItem と XEmbed）が XP の通知領域に出ます。
  XP 自身のネットワーク・バッテリー・音量のアイコンと、そのフライアウト（音量、電源メーター、ワイヤレス ネットワーク接続の状態）も
  出ます。NetworkManager と PipeWire / PulseAudio の状態から作ります（[AshesTom さんのフォーク](https://github.com/AshesTom/win4wine)の XP Explorer から）。
  ワイヤレス ネットワークの一覧から、初めてのネットワークにも XP のネットワーク キーの画面で接続できます。メニューや画面の文字は ISO の XP のファイルから読みます。
- **XP Explorer からの追加**: フォルダの左のタスク ペイン、画面のプロパティ（Windows XP とクラシックのテーマ、スタイルと配色。
  配色は ISO の HIVEDEF.INF と themeui.dll から作ります）、画像の縮小版とプレビュー、XP のサウンド（起動、ログオン、ログオフも）、
  ネットワーク接続、Internet Explorer 6、Windows Media Player 9、スタートメニューの左の列（インターネット、電子メール、
  よく使うプログラム）。どれもお手元の ISO のファイルで動きます（`w4w extras`）。
- **USB メモリとディスク イメージ**: USB メモリやメモリーカードを挿すと自動でマウントされ、「リムーバブル ディスク」として
  ドライブ文字が付きます。XP の「取り出し」と「ハードウェアの安全な取り外し」、接続の音とバルーン、自動再生、暗号化（LUKS）した
  USB メモリのパスワードの画面も XP のものです。.iso ファイルは右クリックの「マウント」で CD ドライブになります
  （マウントとドライブ文字はどのシェルでも使えます。XP 以外のシェルでは、暗号化した USB メモリは開けません）。
- **ネットワーク**: 「マイ ネットワーク」に LAN の機器（mDNS）が並びます。「ネットワーク ドライブの割り当て」で SMB の
  共有フォルダをドライブにでき（gvfs）、ワークグループのコンピュータもたどれます。フォルダの「共有」タブから Samba で
  フォルダを共有できます（XP のシェル）。
- **ユーザー アカウントとアクセス権（XP のシェル）**: XP の「ユーザー アカウント」で、共有用の Linux のアカウントを作ったり
  変えたりできます（Windows 7 のシェルでは Windows 7 の「ユーザー アカウント」で）。管理者の権限が要るときは XP 風（Windows 7 では
  Windows 7 風）のパスワードの画面が出ます（polkit）。XP のアクセス権は Linux の
  POSIX ACL と連動し、「このフォルダをプライベートにする」は Linux のプログラムにも効きます（[INSTALL.md](INSTALL.md) の注意も）。
- **プリンタ**: CUPS のプリンタが「プリンタと FAX」に並び、プロパティ、印刷キュー、一時停止、通常使うプリンタ、削除が
  CUPS に伝わります。PDF を作るプリンタも用意します。プリンタの追加は Linux の「プリンタの設定」で行います。
  CUPS とのやり取りは Wine の中なので、どのシェルでも使えます。
- **スクリーンセーバーとロック画面（X11）**: XP、ReactOS、Windows 7 のスクリーンセーバーが選べます。Win+L や、ふたを閉じたときに、
  シェルの見た目のロック画面が出ます（XP のようこそ画面、Windows 7 の Win+L の画面、ReactOS の「コンピュータはロック中です」）。
- **フォルダの窓の追加**: 詳細表示に Linux のパーミッション、所有者、グループ、パスの列が出ます（XP のシェル）。
  右クリックの「Linux の端末で開く」（ReactOS と Windows 7 のシェルではフォルダの窓の背景の右クリック）、ファイルの種類ごとの
  XP のアイコン、「通知のカスタマイズ」の一覧もあります。
- **キーボードの配列**: 最初は Linux のシステムの配列（`localectl`）です。コントロール パネルの「地域と言語のオプション」→
  「言語」→「詳細」（XP 自身のもの）、Windows 7 では「地域と言語」→「キーボードと言語」→「キーボードの変更」（Windows 7
  自身のもの）で入力言語を足したり既定を変えたりすると、セッションの配列（Wayland では labwc、X11 では setxkbmap）が
  すぐに従います。2 つ以上なら Windows と同じ左 Alt+Shift で切り替わります（`session/keyboard.c`）。日本語の入力（Mozc）は
  配列にかかわらずそのまま使えます。
- **Windows の設定画面で Linux を設定（3 つのシェル）**: XP、ReactOS、Windows 7 それぞれ自身の「日付と時刻」（インターネット時刻を含む）、
  「画面」の解像度と DPI、「サウンド」、「マウス」と「キーボード」、「電源オプション」、「システムのプロパティ」のコンピューター名、
  ネットワーク接続の TCP/IP（NetworkManager）が、Linux の設定を変えます。XP と Windows 7 の「ユーザー アカウント」は Linux の
  アカウントを出します。管理者のパスワードは、シェルの見た目の画面で聞きます（polkit）。つないでいないものは
  [architecture.md](docs/architecture.md) に書いてあります。
- **日本語入力**: fcitx5 + Mozc です。Ctrl+Space（または全角/半角）で切り替えます。GTK、Qt、Wine のアプリで使えます。
- **日本語版と英語版の XP**: どちらの ISO でも動きます（ドイツ語版の ISO も認識します）。言語は ISO から自動で判断し、字体（英語版は Tahoma など）、
  ロケール、ようこそ画面をその XP に合わせます（英語版では日本語入力は設定しません）。
- **Windows のアプリ**: WoW64 の Wine 11.0 で、32bit と 64bit のアプリが動きます。端末で `wine setup.exe` と打つと、
  インストーラーが作るショートカットは XP のスタートメニューに入ります。
- **XP のようこそ画面**: LightDM の greeter として、XP のようこそ画面とログオフの画面を出せます（任意）。
  シェルが起動するまでは XP と同じ大きな「ようこそ」の画面を出します。
- **XP のキー操作**: Windows キー、Ctrl+Esc、Win+R、Win+E が使えます。
- **クイック起動**: タスクバーの右クリック →「ツール バー」→「クイック起動」で出せます（XP と ReactOS。Windows 7 は実機と同じく
  「新規ツール バー」でクイック起動のフォルダを選びます）。スタートメニューから Linux のアプリのショートカットも置けます。
  「デスクトップの表示」も実機と同じく、もう一度押すと窓が元に戻ります。
- **画面の拡大（DPI）**: XP と同じ「DPI 設定」で、文字や部品を大きくできます（96・120・144 など）。
- **落ちても戻れる**: XP のシェルが繰り返し落ちると、Wine 標準の explorer と xterm に切り替わります。
- **Wayland のセッション（任意・X11 のセッション以上に実験的）**: X11 のウィンドウマネージャーの代わりに、パッチを当てた labwc で
  動かすセッションです（XP、ReactOS、Windows 7 のシェル）。モニターごとの倍率や 125%・150% などの倍率が使え、シェルはぼけずに描かれます。
  Wayland のアプリにもシェルの枠が付きます。作ったばかりで、確かめた範囲は X11 のセッションより狭く、既知の制限もあります（[docs/wayland.md](docs/wayland.md)）。
  ふだん試すなら X11 のセッションをおすすめします。
- **ReactOS のシェル（任意）**: XP の ISO の代わりに ReactOS 0.4.16 の explorer で動かすセッションです。日本語と英語に対応します。
  XP のシェルと並べて入れられます。
- **Windows 7 のシェル（任意・実験的）**: Windows 7 SP1 x64 の explorer で動かすセッションです（Windows 7 ベーシックか Windows クラシックの見た目。
  Aero のガラスはまだありません）。スタートメニュー、タスクバー、通知領域、フォルダの窓が動き、Linux のアプリもアプリごとに
  タスクバーにまとまります。確かめたのは日本語版と、その文字を英語の言語パックのものに入れ替えた英語版です。
- **Windows 2000 のシェル（任意）**: Windows 2000 Professional SP4 の explorer で動かすセッションです。スタートメニュー、
  タスク バー、フォルダの窓（フォルダ・お気に入り・履歴のバー）、コントロール パネル（画面、日付と時刻、ネットワーク、ユーザー、
  電源など。Linux の設定を変えます）、ログオン画面とロック画面が動きます。日本語版と英語版のメディアに対応します
  （[docs/win2k.md](docs/win2k.md)）。

<table>
  <tr>
    <td align="center" width="50%">
      <img src="docs/images/screenshot-classic.png" alt="クラシックのテーマの XP のシェルと Linux のアプリ" width="400" /><br />
      XP のクラシック（<code>--theme classic</code>）
    </td>
    <td align="center" width="50%">
      <img src="docs/images/screenshot-reactos.png" alt="ReactOS のシェルと Linux のアプリ" width="400" /><br />
      ReactOS のシェル（<code>--shell reactos</code>。XP の ISO は要りません）
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="docs/images/screenshot-win7.png" alt="Windows 7 のシェルのスタートメニューと、Linux と Windows のアプリ" width="400" /><br />
      Windows 7 のシェル（<code>--shell win7</code>。実験的）
    </td>
    <td align="center" width="50%">
      <img src="docs/images/screenshot-win7-small.png" alt="小さいアイコンでラベル付きのタスクバーの Windows 7 のシェル" width="400" /><br />
      タスクバーの「小さいアイコンを使う」と「結合しない」（すぐに切り替わります）
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="docs/images/screenshot-win7-classic.png" alt="Windows クラシックのテーマの Windows 7 のシェルのコンピューターとスタートメニュー" width="400" /><br />
      Windows 7 の Windows クラシック（<code>--theme classic</code>）
    </td>
    <td align="center" width="50%">
      <img src="docs/images/screenshot-win7-personalize.png" alt="Windows 7 の個人設定とスクリーン セーバーの設定" width="400" /><br />
      Windows 7 の個人設定（テーマ、ウィンドウの色、サウンド、スクリーン セーバー）
    </td>
  </tr>
  <tr>
    <td align="center" colspan="2">
      <img src="docs/images/screenshot-win7-logon.png" alt="Windows 7 のログオン画面で利用者を選ぶところ" width="400" /><br />
      Windows 7 のログオン画面（<code>--greeter</code>）
    </td>
  </tr>
  <tr>
    <td align="center" colspan="2">
      <img src="docs/images/screenshot-win2k.png" alt="Windows 2000 のシェルのスタートメニューと、Linux と Windows のアプリ" width="800" /><br />
      Windows 2000 のシェル（<code>--shell win2k</code>。実験的）
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="docs/images/screenshot-settings-win2k.png" alt="Windows 2000 のコントロール パネルと画面のプロパティ、同じ解像度を示す Linux の端末" width="400" /><br />
      Windows 2000 の画面のプロパティが Linux の解像度を変える
    </td>
    <td align="center" width="50%">
      <img src="docs/images/screenshot-win2k-logon.png" alt="Windows 2000 のログオン画面" width="400" /><br />
      Windows 2000 のログオン画面（<code>--greeter</code>）
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="docs/images/screenshot-settings-xp.png" alt="XP の日付と時刻と画面のプロパティ、同じ値を示す Linux の端末" width="400" /><br />
      XP の設定画面が Linux の時刻と解像度を変える
    </td>
    <td align="center" width="50%">
      <img src="docs/images/screenshot-settings-win7.png" alt="Windows 7 のコントロール パネル、ネットワークと共有センター、ユーザー アカウント" width="400" /><br />
      Windows 7 のコントロール パネル（ネットワークと Linux のアカウント）
    </td>
  </tr>
</table>

## 試してみる

1. Windows XP Professional SP3（x86）の ISO（日本語版か英語版）を**ご自身で**用意してください。
2. 新しくインストールした Debian 13 に、ログインして使う利用者として入り、次を実行します（`v0.18.0` は最新のリリースです）。

```sh
git clone --branch v0.18.0 https://github.com/mikuta0407/win4wine.git ~/win4wine
cd ~/win4wine
scripts/setup.sh --media /path/to/WindowsXPSP3.iso --greeter
```

3. 再起動すると、XP のようこそ画面からそのまま XP のシェルに入ります。

XP の ISO が無いときは、ReactOS のシェルで試せます（ISO は要りません）。

```sh
scripts/setup.sh --shell reactos --lang ja   # 英語なら --lang en
```

ログイン画面でセッション「ReactOS Shell (Wine, X11)」を選びます。

Windows 7 のシェル（実験的）は、Windows 7 SP1 x64 の ISO から作ります。

```sh
scripts/setup.sh --shell win7 --media /path/to/Windows7SP1x64.iso
```

ログイン画面でセッション「Windows 7 Shell (Wine, X11)」を選びます。

Windows 2000 のシェルは、Windows 2000 Professional SP4 の ISO から作ります。

```sh
scripts/setup.sh --shell win2k --media /path/to/Windows2000SP4.iso
```

ログイン画面でセッション「Windows 2000 Shell (Wine, X11)」を選びます。

リリースは [Releases](https://github.com/mikuta0407/win4wine/releases) のタグ（`vX.Y.Z`）です。master は開発中で、
動かないことがあります。別のリリースを入れるときや更新するときは、[INSTALL.md の「更新する」](INSTALL.md#更新する)の手順でタグを選びます。

詳しい手順とオプションは 🔗 [導入手順（INSTALL.md）](INSTALL.md) にあります。Wine をソースからビルドするので、4 コアで 1 時間半ほどかかります。
テーマ（XP のクラシックなど）と文字の大きさは、後から変えられます（[見た目と文字の大きさを変える](INSTALL.md#見た目と文字の大きさを変える)）。

## 注意

> [!WARNING]
> - **Windows XP（と Windows 7、Windows 2000）の ISO はご自身で入手してください。** このリポジトリにも導入スクリプトにも、Microsoft のファイルを
>   取得する処理はありません。ISO と取り出したファイルの扱いは、Microsoft の使用許諾に従ってください。
> - **利用は自己責任でお願いします。** データの損失や不具合について、作者は責任を負いません。
> - Microsoft とも Wine プロジェクトとも関係のない、非公式のプロジェクトです。
> - 確かめているのは日本語版と英語版の XP SP3（x86）だけです。ほかの言語の XP も英語版と同じ設定で入れるので動くかもしれませんが、
>   一切試していません（`setup.sh` は警告を出して続けます）。

## 仕組み

```text
LightDM ─ XP のようこそ画面 (greeter/)
   └─ XP Shell セッション (session/supervisor.c)
        ├─ Wine 11.0 + 381 本のパッチ (wine/patches/)
        │    └─ XP の explorer.exe, shell32.dll, …（ISO から取り出したもの。ReactOS や Windows 7 のシェルではそれらのもの）
        ├─ bridge-wm: X11 のウィンドウマネージャー + Win32 の代理ウィンドウ (bridge-wm/)
        │    （Wayland のセッションでは、ウィンドウマネージャーの代わりにパッチを当てた labwc。wayland/）
        └─ fcitx5 + Mozc, トレイの仲介 (bridge-wm/tray.c)
```

仕組みや設計の詳しい説明は [docs/](docs/README.md) にまとめています。

## 似たプロジェクト

- [loss32](https://loss32.org/): Wine の上の Win32 のソフトウェアだけでデスクトップを作る Linux ディストリビューションの計画です。
  ReactOS の部品も使います。win4wine が XP 本物のシェルを Debian の上で動かすのに対し、loss32 は自由なソフトウェアだけで作ります。

## 守っていること

- Windows 由来のバイナリには手を加えません。違いは Wine とその周辺で吸収します。
- Microsoft のバイナリを逆アセンブルしません。挙動は公開 API と、実際の XP の上で動かす自作のプローブで調べています。
- Microsoft のファイル、取り出したもの、Wine の prefix は、Git 管理外の `localres/` と `.local/` にだけ置きます。

## 貢献してくださった方

- [AshesTom](https://github.com/AshesTom) さん（[フォーク](https://github.com/AshesTom/win4wine)）: XP の画面のプロパティ、
  サウンド、キーボードの配列、通知領域の XP のアイコン、スタートメニューの左の列、Internet Explorer 6 と Windows Media Player 9、
  起動中のようこそ画面、タイトルバーのアニメーションと小さいアイコン、Arch Linux への対応、`xp.sh` など。
- [tslmy](https://github.com/tslmy) さん: ARM64 のマシンで Box64 を通して Wine を動かす `scripts/box64-wine.sh`、Windows 7 のごみ箱が開くようにした修正（Wine 0094 の NdrStubCall3）。
- [youp211](https://github.com/youp211)（Mason Bramer）さん: 英語版の Windows 7 のメディアで見つけた、Windows 7 のシェルとログオン画面などの 14 件の修正。
- [yuyukkuri](https://github.com/yuyukkuri) さん: Windows 2000 のシェル（PR #14。取り出し、prefix、Wine のパッチ、ログオン画面などの元になりました）。
- [chrisnew](https://github.com/chrisnew)（Christian R.）さん（[LunaticOS](https://github.com/chrisnew/LunaticOS)）: C 版の WM（`bridge-wm/wm.c`）、応答しないプログラムのゴーストの窓と「プログラムの終了」、Linux のダイアログの枠、全画面、Alt+Tab の並び、Wine の修正（[docs/patches.md](docs/patches.md) で「LunaticOS」と書いたもの）、USB メモリとディスク イメージ、ネットワーク ドライブと共有、ユーザー アカウントとアクセス権、プリンタ、スクリーンセーバーとロック画面ほか。

## ライセンス

[LGPL-2.1-or-later](LICENSE)（Wine と同じ）です。対象はこのリポジトリのコードとパッチだけです。
ただし `wayland/patches/labwc/` は labwc と同じ GPL-2.0-only、`wayland/patches/wlroots/` は wlroots と同じ MIT です。
Windows XP、Windows 7、Windows 2000 のファイルと、スクリーンショットに写っているそれらの画面の著作権は Microsoft にあります。
ReactOS のシェルで使う ReactOS のファイルは、ReactOS のライセンス（GPL-2.0-or-later、DLL の多くは LGPL-2.1-or-later）に従います。
