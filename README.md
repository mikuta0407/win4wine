<p align="center">
  <img src="docs/images/screenshot.png" alt="win4wine: Debian 13 の上で動く Windows XP のシェルと、Linux と Windows のアプリ" width="800" />
</p>
<p align="center">
  <strong>Linux のデスクトップを、Windows のシェルで。</strong><br />
  Windows 1.01 ・ Windows 2.11 ・ Windows for Workgroups 3.11 ・ Windows NT 3.51 ・ Windows 95 ・ Windows NT 4.0 ・ Windows 98 ・ Windows Me ・ Windows 2000 ・ Windows XP ・ Windows Vista ・ Windows 7 ・ Windows 8 ・ Windows 8.1 ・ Windows 10 ・ ReactOS
</p>
<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-LGPL--2.1--or--later-blue?style=flat" alt="License: LGPL-2.1-or-later"></a>
  <img src="https://img.shields.io/badge/Debian-13-A81D33?style=flat&logo=debian&logoColor=white" alt="Debian 13">
  <img src="https://img.shields.io/badge/Wine-11.0-8B0000?style=flat" alt="Wine 11.0">
</p>
<p align="center">
  <strong>日本語</strong> ·
  <a href=".github/readme/README.en.md">English</a>
</p>

> [!IMPORTANT]
> 個人のプロジェクトです。動作を確認しているのは、**新しくインストールした Debian 13・12、Ubuntu 24.04・26.04、Fedora 45、Arch Linux** に導入スクリプトで入れた場合です。
> 試すときは、仮想マシンや試験用のマシンをおすすめします。

## これは何？

**Linux のデスクトップで、Windows のシェル** (タスクバー、スタートメニュー、デスクトップ、エクスプローラー)をそのまま使えるようにします。
本物の Windows の `explorer.exe` を、パッチを当てた Wine の上で動かしています。Linux のアプリも、Windows のアプリと同じように
タスクバーやスタートメニューから使えます。

対応しているシェルは次の 16 種類です。並べて入れて、ログイン画面で選べます。

| シェル | 用意するもの | 見た目 |
|---|---|---|
| Windows XP | Windows XP Professional SP3（x86）の ISO（x64 版の ISO も可、実験的） | Luna、クラシック |
| Windows 2000 | Windows 2000 Professional SP4 の ISO | クラシック |
| Windows NT 3.51 | Windows NT Workstation 3.51（x86、英語版）の ISO（実験的） | Windows 3.1 風 |
| Windows NT 4.0 | Windows NT Workstation 4.0（x86、英語版）の ISO（実験的） | クラシック |
| Windows Me | Windows Me（英語版）の ISO（実験的） | クラシック |
| Windows 98 | Windows 98 Second Edition（英語版）の ISO（実験的） | クラシック |
| Windows 95 | Windows 95 OSR 2.5（英語版）の ISO（実験的） | クラシック |
| Windows for Workgroups 3.11 | Windows for Workgroups 3.11（英語版）の ISO かフォルダー（実験的） | Windows 3.1 |
| Windows 2.11 | Windows/386 2.11（英語版）のディスクの 7z か zip（実験的） | Windows 2 |
| Windows 1.01 | Windows 1.01（英語版）のディスクの 7z か zip、またはイメージ（実験的） | Windows 1（並ぶ窓） |
| Windows Vista | Windows Vista SP2（x64）の ISO（実験的） | Aero、ベーシック、クラシック |
| Windows 7 | Windows 7 SP1（x64）の ISO | Aero、ベーシック、クラシック |
| Windows 8 | Windows 8（8.0、x64）の ISO（実験的。デスクトップだけ） | Windows 8 |
| Windows 8.1 | Windows 8.1（x64）の ISO（実験的。デスクトップだけ） | Windows 8.1 |
| Windows 10 | Windows 10 Enterprise 2015 LTSB（x64）の ISO（実験的） | Windows 10 |
| Windows 10 1507 | Windows 10 バージョン 1507 Home、Pro（x64）の ISO（実験的） | Windows 10 と付属のアプリの一部 |
| ReactOS | 不要（公式のリリースを自動で取得） | クラシック |

Microsoft のファイルは同梱していません。お手元の ISO から、必要なファイルだけを取り出して使います。
どのシェルも日本語版と英語版のメディアに対応しています（Windows Vista、Windows 8、Windows 8.1、Windows 10 は英語版だけで確認しました。Windows Me 以前と NT 4.0 以前は英語版だけです）。

## スクリーンショット

<table>
  <tr>
    <td align="center" colspan="2">
      <img src="docs/images/screenshot-win2k.png" alt="Windows 2000 のシェルのスタートメニューと、Linux と Windows のアプリ" width="800" /><br />
      Windows 2000
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="docs/images/screenshot-settings-win2k.png" alt="Windows 2000 のコントロールパネルと画面のプロパティ、同じ解像度を示す Linux の端末" width="400" /><br />
      Windows 2000 のモニター設定
    </td>
    <td align="center" width="50%">
      <img src="docs/images/screenshot-win2k-logon.png" alt="Windows 2000 のログオン画面" width="400" /><br />
      Windows 2000 のログオン画面
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="docs/images/screenshot-classic.png" alt="クラシックのテーマの XP のシェルと Linux のアプリ" width="400" /><br />
      Windows XP（クラシック）
    </td>
    <td align="center" width="50%">
      <img src="docs/images/screenshot-settings-xp.png" alt="XP の日付と時刻と画面のプロパティ、同じ値を示す Linux の端末" width="400" /><br />
      Windows XP の時計とモニター設定
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="docs/images/screenshot-win7.png" alt="Windows 7 のシェルのスタートメニューと、Linux と Windows のアプリ" width="400" /><br />
      Windows 7
    </td>
    <td align="center" width="50%">
      <img src="docs/images/screenshot-win7-classic.png" alt="Windows クラシックのテーマの Windows 7 のシェルのコンピューターとスタートメニュー" width="400" /><br />
      Windows 7（クラシック）
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="docs/images/screenshot-win7-personalize.png" alt="Windows 7 の個人設定とスクリーン セーバーの設定" width="400" /><br />
      Windows 7 の個人設定
    </td>
    <td align="center" width="50%">
      <img src="docs/images/screenshot-win7-small.png" alt="小さいアイコンでラベル付きのタスクバーの Windows 7 のシェル" width="400" /><br />
      Windows 7 のタスクバー（小さいアイコン、結合しない）
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="docs/images/screenshot-settings-win7.png" alt="Windows 7 のコントロールパネル、ネットワークと共有センター、ユーザーアカウント" width="400" /><br />
      Windows 7 のネットワークとユーザーアカウント
    </td>
    <td align="center" width="50%">
      <img src="docs/images/screenshot-win7-logon.png" alt="Windows 7 のログオン画面で利用者を選ぶところ" width="400" /><br />
      Windows 7 のログオン画面
    </td>
  </tr>
  <tr>
    <td align="center" colspan="2">
      <img src="docs/images/screenshot-reactos.png" alt="ReactOS のシェルと Linux のアプリ" width="400" /><br />
      ReactOS
    </td>
  </tr>
</table>

## できること

**見た目**
- ログオン画面、ロック画面、スクリーンセーバーもそれぞれの Windows のもの（ログオン画面は任意）
- コントロールパネルの個人設定や画面のプロパティで、テーマや配色を変えられます

**Linux との統合**
- Linux のアプリが Windows のウィンドウデザインと統合され、タスクバー、Alt+Tab、スタートメニューから使えます
- Qt と GTK（2 と 3）のアプリのボタン、メニュー、一覧なども、シェルのテーマで描きます（[docs/qt.md](docs/qt.md)、[docs/gtk.md](docs/gtk.md)）
- トレイアイコンは通知領域に表示されます。ネットワーク、音量、バッテリーのアイコンも出ます
- コントロールパネルで Linux の設定が可能です（日付と時刻、画面、サウンド、マウス、キーボード、電源、ネットワーク、ユーザーアカウントなど）
- USB メモリの自動マウント、.iso のマウント、ネットワークドライブと共有フォルダ、プリンタ（CUPS）
- 日本語入力（fcitx5 + Mozc）、ウィンドウのスナップ、画面の拡大（DPI）

**Windows のアプリ**
- Wine 11.0（WoW64）で 32bit と 64bit のアプリが動き、ショートカットはスタートメニューに入ります

**そのほか**
- Wayland のセッション（パッチを当てた labwc）。モニターごとの倍率が使えます（[docs/wayland.md](docs/wayland.md)）

それぞれの詳しいことは [docs/](docs/README.md) にあります。

## 導入

### 用意するもの

- Debian 13・12、Ubuntu 24.04・26.04、Fedora 45、Arch Linux のいずれか（主に確認しているのは Debian 13。ほかのディストリビューションでも、各シェルのインストール、ログイン、スタートメニューやアプリの起動まで確認）
- 使うシェル用の ISO（[上の表](#これは何)のもの。ReactOS を利用する場合は不要）

### 入れ方

ログインして使うユーザーで、次の順に進めます。

**1. 取得する**（`v0.20.0` は最新のリリースです）

```sh
git clone --branch v0.20.0 https://github.com/mikuta0407/win4wine.git ~/win4wine
cd ~/win4wine
```

**2. 導入スクリプトを実行する**（シェルごとに次のどれか。ISO のパスはお手元のものに）

| シェル | コマンド |
|---|---|
| Windows XP | `scripts/setup.sh --media /path/to/xp.iso --greeter` |
| Windows 2000 | `scripts/setup.sh --shell win2k --media /path/to/win2k.iso --greeter` |
| Windows NT 3.51 | `scripts/setup.sh --shell nt351 --media /path/to/nt351.iso` |
| Windows NT 4.0 | `scripts/setup.sh --shell nt4 --media /path/to/nt4.iso` |
| Windows Me | `scripts/setup.sh --shell winme --media /path/to/me.iso` |
| Windows 98 | `scripts/setup.sh --shell win98 --media /path/to/win98.iso` |
| Windows 95 | `scripts/setup.sh --shell win95 --media /path/to/win95.iso` |
| Windows for Workgroups 3.11 | `scripts/setup.sh --shell wfw311 --media /path/to/wfw311.iso` |
| Windows 2.11 | `scripts/setup.sh --shell win211 --media /path/to/win211.7z` |
| Windows 1.01 | `scripts/setup.sh --shell win101 --media /path/to/win101.7z` |
| Windows Vista | `scripts/setup.sh --shell vista --media /path/to/vista.iso --greeter` |
| Windows 7 | `scripts/setup.sh --shell win7 --media /path/to/win7.iso --greeter` |
| Windows 8 | `scripts/setup.sh --shell win8 --media /path/to/win8.iso` |
| Windows 8.1 | `scripts/setup.sh --shell win81 --media /path/to/win81.iso` |
| Windows 10 | `scripts/setup.sh --shell win10 --media /path/to/win10.iso` |
| Windows 10 1507 | `scripts/setup.sh --shell win1507 --media /path/to/win1507.iso` |
| ReactOS | `scripts/setup.sh --shell reactos --greeter` |

`--greeter` はログオン画面もそのシェルのものにします（Windows XP、2000、Vista、7 と ReactOS だけです。付けなければ、今のログイン画面のまま）。
リリースのタグからなら、Wine はビルド済みのものを取得します（master からインストールする場合は Wine をビルドするので、その分のストレージと時間が必要になります）。

**3. 再起動する**

ログイン画面でセッション（「Windows 2000 Shell (Wine, X11)」など）を選んで入ります。

### もっと詳しく

- オプション、テーマや文字の大きさの変更: [INSTALL.md](INSTALL.md)
- 更新のしかた: [INSTALL.md の「更新する」](INSTALL.md#更新する)
- 元に戻す、GDM などに戻す: [INSTALL.md の「元に戻す」](INSTALL.md#元に戻す)
- リリースは [Releases](https://github.com/mikuta0407/win4wine/releases) のタグ（`vX.Y.Z`）です。master は開発中で、動かないことがあります。

## 注意

> [!WARNING]
> - **Windows の ISO はご自身で入手してください。** このリポジトリにも導入スクリプトにも、Microsoft のファイルを取得する処理はありません。
>   ISO と取り出したファイルの扱いは、Microsoft の使用許諾に従ってください。
> - **利用は自己責任でお願いします。** データの損失や不具合について、作者は責任を負いません。
> - Microsoft とも Wine プロジェクトとも関係のない、非公式のプロジェクトです。
> - 確認しているのは日本語版と英語版のメディアだけです。ほかの言語のメディアは英語版と同じ設定で入れます（`setup.sh` は警告を出して続けます）。

## 仕組み

```text
LightDM ─ ログオン画面 (greeter/)
   └─ シェルのセッション (session/supervisor.c)
        ├─ Wine 11.0 + 655 本のパッチ (wine/patches/)
        │    └─ explorer.exe, shell32.dll, …（ISO から取り出したもの。ReactOS のシェルでは ReactOS のもの）
        ├─ bridge-wm: X11 のウィンドウマネージャー + Win32 の代理ウィンドウ (bridge-wm/)
        │    （Wayland のセッションでは、ウィンドウマネージャーの代わりにパッチを当てた labwc。wayland/）
        └─ fcitx5 + Mozc, トレイの仲介 (bridge-wm/tray.c)
```

仕組みや設計の詳しい説明は [docs/](docs/README.md) にまとめています。

## 似たプロジェクト

- [loss32](https://loss32.org/): Wine の上の Win32 のソフトウェアだけでデスクトップを作る Linux ディストリビューションの計画です。
  ReactOS の部品も使います。win4wine が 本物の Windows のシェルを Debian の上で動かすのに対し、loss32 は自由なソフトウェアだけで作ります。

## 守っていること

- Windows 由来のバイナリには手を加えません。違いは Wine とその周辺で吸収します。
- Microsoft のバイナリを逆アセンブルしません。挙動は公開 API と、実際の Windows の上で動かす自作のプローブで調べています。
- Microsoft のファイル、取り出したもの、Wine の prefix は、Git 管理外の `localres/` と `.local/` にだけ置きます。

## 貢献してくださった方

- [AshesTom](https://github.com/AshesTom) さん（[フォーク](https://github.com/AshesTom/win4wine)）: XP の画面のプロパティ、
  サウンド、キーボードの配列、通知領域の XP のアイコン、スタートメニューの左の列、Internet Explorer 6 と Windows Media Player 9、
  起動中のようこそ画面、タイトルバーのアニメーションと小さいアイコン、Arch Linux への対応、`xp.sh` など。
- [tslmy](https://github.com/tslmy) さん: ARM64 のマシンで Box64 を通して Wine を動かす `scripts/box64-wine.sh`、Windows 7 のごみ箱が開くようにした修正（Wine 0094 の NdrStubCall3）。
- [youp211](https://github.com/youp211)（Mason Bramer）さん: 英語版の Windows 7 のメディアで見つけた、Windows 7 のシェルとログオン画面などの 14 件の修正。
- [yuyukkuri](https://github.com/yuyukkuri) さん: Windows 2000 のシェル（PR #14。取り出し、prefix、Wine のパッチ、ログオン画面などの元になりました）。
- [JAAYapps](https://github.com/JAAYapps) さん: Windows 7 の拡大鏡（PR #44。Wine 0113 と 0246）。
- [chrisnew](https://github.com/chrisnew)（Christian R.）さん（[LunaticOS](https://github.com/chrisnew/LunaticOS)）: C 版の WM（`bridge-wm/wm.c`）、応答しないプログラムのゴーストウィンドウと「プログラムの終了」、Linux のダイアログの枠、全画面、Alt+Tab の並び、Wine の修正（[docs/patches.md](docs/patches.md) で「LunaticOS」と書いたもの）、USB メモリとディスクイメージ、ネットワークドライブと共有、ユーザーアカウントとアクセス権、プリンタ、スクリーンセーバーとロック画面ほか。

## ライセンス

[LGPL-2.1-or-later](LICENSE)（Wine と同じ）です。対象はこのリポジトリのコードとパッチだけです。
ただし `wayland/patches/labwc/` は labwc と同じ GPL-2.0-only、`wayland/patches/wlroots/` は wlroots と同じ MIT です。
Windows XP、Windows Vista、Windows 7、Windows 8、Windows 8.1、Windows 10、Windows 2000 とそれより前の Windows のファイルと、スクリーンショットに写っているそれらの画面の著作権は Microsoft にあります。
ReactOS のシェルで使う ReactOS のファイルは、ReactOS のライセンス（GPL-2.0-or-later、DLL の多くは LGPL-2.1-or-later）に従います。
