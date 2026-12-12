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

Windows の `explorer.exe` を、パッチを当てた Wine の上で **Linux のデスクトップシェル**として動かすプロジェクトです。
タスクバー、スタートメニュー、デスクトップ、フォルダの窓は Windows 本物のもので、Linux のアプリもそこから使えます。

使えるシェルは **Windows XP**、**Windows 2000**、**Windows 7** と、**[ReactOS](https://reactos.org/)** です。
Microsoft のファイルは同梱していません。お手元の ISO から、必要なファイルだけを取り出して使います。
ReactOS は自由なソフトウェアなので ISO は要らず、導入スクリプトが公式のリリースから取得します。

<table>
  <tr>
    <td align="center" colspan="2">
      <img src="docs/images/screenshot-win2k.png" alt="Windows 2000 のシェルのスタートメニューと、Linux と Windows のアプリ" width="800" /><br />
      Windows 2000
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="docs/images/screenshot-settings-win2k.png" alt="Windows 2000 のコントロール パネルと画面のプロパティ、同じ解像度を示す Linux の端末" width="400" /><br />
      Windows 2000 のモニタ設定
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
      Windows XP の時計とモニタ設定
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
      <img src="docs/images/screenshot-settings-win7.png" alt="Windows 7 のコントロール パネル、ネットワークと共有センター、ユーザー アカウント" width="400" /><br />
      Windows 7 のネットワークとユーザー アカウント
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

**シェル**
- XP（Luna・クラシック）、2000、7（ベーシック・クラシック）、ReactOS のシェル。並べて入れて、ログイン画面で選べます
- 日本語版と英語版のメディアに対応
- ログオン画面、ロック画面、スクリーンセーバーもそれぞれの Windows のもの（ログオン画面は任意）

**Linux との統合**
- Linux のアプリにシェルの枠が付き、タスクバー、Alt+Tab、スタートメニューから使えます
- トレイアイコンは通知領域に。ネットワーク、音量、バッテリーのアイコンも出ます
- コントロール パネルで Linux を設定（日付と時刻、画面、サウンド、マウス、キーボード、電源、ネットワーク、ユーザー アカウントなど）
- USB メモリの自動マウント、.iso のマウント、ネットワーク ドライブと共有フォルダ、プリンタ（CUPS）
- 日本語入力（fcitx5 + Mozc）、ウィンドウのスナップ、画面の拡大（DPI）

**Windows のアプリ**
- Wine 11.0（WoW64）で 32bit と 64bit のアプリが動き、ショートカットはスタートメニューに入ります

**そのほか**
- Wayland のセッション（パッチを当てた labwc）。モニターごとの倍率が使えます（[docs/wayland.md](docs/wayland.md)）

それぞれの詳しいことは [docs/](docs/README.md) にあります。

## 導入

### 用意するもの

- 新しくインストールした Debian 13
- 使うシェルの ISO（ReactOS は不要）
  - Windows XP Professional SP3（x86）
  - Windows 2000 Professional SP4
  - Windows 7 SP1（x64）

### 入れ方

ログインして使う利用者で、次を実行します（`v0.18.0` は最新のリリースです）。

```sh
git clone --branch v0.18.0 https://github.com/mikuta0407/win4wine.git ~/win4wine
cd ~/win4wine
scripts/setup.sh --media /path/to/WindowsXP.iso --greeter
```

最後の行は、シェルによって次のように変えます。

| シェル | コマンド |
|---|---|
| Windows XP | `scripts/setup.sh --media XP の ISO` |
| Windows 2000 | `scripts/setup.sh --shell win2k --media 2000 の ISO` |
| Windows 7 | `scripts/setup.sh --shell win7 --media 7 の ISO` |
| ReactOS | `scripts/setup.sh --shell reactos` |

- `--greeter` を付けると、ログイン画面もそのシェルのものになります。
- Wine をソースからビルドするので、4 コアで 1 時間半ほどかかります。
- 終わったら再起動し、ログイン画面でセッション（「XP Shell (Wine, X11)」など）を選びます。

### もっと詳しく

- オプション、テーマや文字の大きさの変更: [INSTALL.md](INSTALL.md)
- 更新のしかた: [INSTALL.md の「更新する」](INSTALL.md#更新する)
- リリースは [Releases](https://github.com/mikuta0407/win4wine/releases) のタグ（`vX.Y.Z`）です。master は開発中で、動かないことがあります。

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
