# ReactOS のシェル

XP の ISO が無くても試せるように、[ReactOS](https://reactos.org/) の `explorer.exe` とその周りの DLL を、XP のシェルの代わりに
動かすセッションです。見た目は ReactOS の「クラシック」（Windows 2000 の「Windows スタンダード」の配色）です。
XP のシェルと同じ Wine、同じ bridge（ウィンドウマネージャー、代理ウィンドウ、トレイ）、同じ supervisor で動きます。

```sh
scripts/setup.sh --shell reactos --lang ja    # 英語なら --lang en
```

ログイン画面でセッション「**ReactOS Shell (Wine, X11)**」を選びます。XP のシェルも入れてあれば、両方のセッションが並びます。

## 使う ReactOS のファイル

`w4w extract-reactos` が、ReactOS の公式のリリース（GitHub の `0.4.16-release` の `ReactOS-0.4.16-i386.zip`）を取得し、
SHA-256 を確かめて、ISO から次のものだけを `.local/assets-reactos` に取り出します。取得した zip は `.local/dl` に残ります。
`--zip` で手元の zip も使えます。
取り出すファイルが増えたときは、`setup.sh` が残した zip から自動で取り出し直します（zip が無ければもう一度取得します）。

| ファイル | 使い方 |
|---|---|
| `explorer.exe` | `C:\ros\ros-explorer.exe` として置くシェル |
| `shell32`、`browseui`、`shdocvw`、`shlwapi`、`comctl32`（5 と 6）、`zipfldr` | ros-explorer.exe だけが使う DLL |
| `msgina` | 「シャットダウン」と「ログオフ」のダイアログ |
| `tahoma`、`tahomabd`、`Marlett`、`DroidSansFallback` | ReactOS の自由なフォント（日本語の字は DroidSansFallback。.NET の WPF はこのフォントを探さないので、WPF のプログラムの日本語は□になる） |
| `user32.dll` | カーソルだけを読み、X のカーソルテーマ `win4wine-reactos` を作ります |
| `Nebula.bmp` | ReactOS の既定の壁紙 |
| `ntoskrnl.exe` | 起動画面の絵（`--boot-screen`、`boot/boot-art.c`）。`boot/ntoskrnl.exe` に置きます |
| `lautus`、`lunar`、`mizu` の `.msstyles` | 任意のテーマ（既定はクラシック） |
| `calc`、`charmap`、`mspaint`、`wordpad`、`sndrec32`、`magnify`、`osk`、`sol`、`spider`、`winmine`、`cards.dll`、`inf/shortcuts.inf` | ReactOS 自身のアクセサリとゲーム。`C:\reactos\apps` に置き（Wine の WordPad はシステムのディレクトリにあるので別にします）、スタート メニューの項目を ReactOS のセットアップと同じく `shortcuts.inf` の名前で 1 回だけ作ります。フォルダは Linux のアプリと同じ（「アクセサリ」「ゲーム」） |

32bit 版（i386）を使います。XP のシェルと同じ WoW64 の 32bit の経路で動き、64bit の ReactOS は毎晩のビルドしかないためです。

### ライセンス

ReactOS は全体として GPL-2.0-or-later です。使う DLL のソースは大半が LGPL-2.1-or-later（Wine に由来するものを含みます）で、
一部のファイルが GPL-2.0 です。フォントはそれぞれのライセンス（Bitstream Vera 系、GPL とフォントの例外、Apache-2.0）です。
win4wine は ReactOS のファイルを同梱せず、公式のリリースから取得して使うだけです。取り出したファイルを配るときは、
GPL と LGPL に従い、対応するソース（`manifest.json` の `source`、ReactOS の `0.4.16-release` のタグ）を示してください。

## prefix（`w4w reactos`）

`.local/prefix-reactos` は WoW64 の prefix で、XP の prefix と同じ考え方で作ります。

- ReactOS の DLL は `syswow64` に置きます（shell32 などは KnownDlls なので、exe の隣は探されません）。prefix 全体では
  Wine の DLL のまま（DllOverrides の `builtin`）にし、`ros-explorer.exe` だけに AppDefaults で `native` を使わせます。
  Common Controls 6 は `C:\ros\comctl32.dll` に置き、ros-explorer.exe だけがそれを使います（Wine のパッチ `ntdll-external-reactos-comctl32`。Windows 7 の
  `ntdll-external-win7-comctl32` と同じ仕組み）。`winsxs` の Wine のアセンブリはそのままで、ほかのプログラムは Wine の Common Controls 6 を使います
  （以前は Wine のファイルを置き換えていたため、ほかの 32bit のアプリでボタンやエディットが作られませんでした）。
- ReactOS の explorer は、`HKLM\...\Winlogon` の `Shell` に自分のファイル名があるときだけシェルになります。`ros-explorer.exe` にします。
- COM の登録などは、ReactOS の shell32、browseui、shdocvw 自身の `DllRegisterServer` に書かせます（32bit の view）。
- フォルダの「開く」と「エクスプローラ」は ros-explorer.exe で開きます（ReactOS の hivecls.inf と同じ形）。
- ファイルの種類の名前は、ReactOS の shell32 にあるものはそこから読ませ、prefix に入れていないプログラム（ReactOS のメモ帳、画像ビューア、
  レジストリ エディタ）にあるものはレジストリに直接書きます。読めない名前があると、一覧は 1 行を描くたびにそのファイルを開き直します。
- 日本語では、Tahoma などの UI のフォントに DroidSansFallback を FontLink でつなぎます。Wine はロケールの違う起動で
  FontLink を作り直すので、prefix はそのロケールで作り、セッションの前の `stage` で入れ直します。
  FontLink の届かない所（フォルダの窓のアドレス欄など）と Linux のアプリのために、`setup.sh` は日本語のとき `fonts-noto-cjk` も入れます。
- 日本語では、スタートメニューの「スタートアップ」と「管理ツール」のフォルダを ReactOS と同じ日本語の名前にします（Wine は英語の名前で作ります）。
  Wine は User Shell Folders の場所を使うので、名前を変えたフォルダをそのまま使います。
- ReactOS の shell32 が desktop.ini を置くフォルダ（Music、Pictures、Favorites、スタートメニューなど）は、ReactOS と同じアイコンで出ます。
  ReactOS は読み取り専用の印を付けますが、Wine はフォルダのその印を残さないので、代わりにシステム属性を付けます。
- 見た目（作るときだけ）: テーマを切り（クラシック）、ReactOS の既定の配色（`win32ss/gdi/ntgdi/stockobj.c`）と寸法と
  フォント（`boot/bootdata/hivedef.inf`）、壁紙 Nebula（塗りつぶし）、スタートメニューの「ログオフ」。
  Wine の名前空間の「Internet」と「/」はデスクトップに出しません。「ヘルプとサポート」は出しません（Wine にヘルプが無いため）。
- 「ファイル名を指定して実行」とアドレス欄の入力候補（`CLSID_ACListISF`、browseui）は、自前の `C:\ros\roscomplete.dll`
  （`xp-explorer/helpers/roscomplete.c`）を通します。ReactOS 0.4.16 は、候補を読むスレッドの途中で一覧を作り直すので、入力中に
  シェルが落ちることがありました。この DLL は browseui のオブジェクトへの呼び出しを 1 つずつ通します。
- ReactOS 0.4.16 の shell32.dll の 2 か所を直します（`w4w reactos` の `fixes`。リリースのファイルと SHA-256 が
  一致するときだけ）。`CChangeNotifyServer::ShouldNotify` は「ドライブが増えた」（`SHCNE_DRIVEADD`）を全部の窓に送り、
  `CDefView::OnChangeNotify` はそれを自分の項目として足すため、ドライブが増えると開いているフォルダの窓に「E:\」の項目が
  出ていました。マスク `SHCNE_GLOBALEVENTS` からこのビットを外し、マイ コンピュータの窓とフォルダのツリーにだけ届けます。
  もう 1 つは日本語の文字列で、フォルダの一覧のファイル名の列の見出しが「作成者」になっていたのを「名前」にします
  （同じ文字列の表の続きを前に詰めます）。
  取り出したファイル（`w4w extract-reactos`）はそのままで、prefix の `C:\ros\native` の写しを直します。
- ファイルの種類: `.txt`、`.bat`、`.reg`、`.bmp`、`.png`、`.dll` など、Wine が登録しない拡張子を、ReactOS の `registry.inf` から
  登録します（prefix にある拡張子は変えません）。画像はペイントで開きます（ReactOS の画像ビューア shimgvw.dll は取り出しません）。
  フォルダの「開く」は ReactOS と同じくコマンドだけにし、Wine の `wine.inf` の `ddeexec` は消します（「Run」に入れた
  フォルダが開きませんでした）。
- `w4w reactos stage` は毎回のセッションの前に動き、Wine の更新で上書きされた DLL と登録を入れ直します。

## 起動と終了の画面

`scripts/setup.sh --shell reactos --boot-screen` で、ReactOS の起動画面と終了画面（Plymouth）を入れます。終了画面は
`ros-splash` の状態ダイアログ（"Shutting down..." の行）で、ログオン画面の言語で出ます。起動画面とログオン画面の間は、
同じダイアログに「ReactOS を起動しています...」の行が出ます（win4wine の ReactOS のログオン画面が必要です）
（[詳細](xp-classic-boot.md#boot-and-shutdown-screens)、英語）。

## セッション

session.json（`~/.config/win4wine/reactos-session.json`）の `"shell": "reactos"` で、supervisor は次のように動きます。

- `C:\ros\ros-explorer.exe` を起動し、`w4w reactos stage` を使います。XP のようこそ画面は出しません。
- `WIN4WINE_FOLDER_SHELL` を設定します。ReactOS のシェルはコントロール パネル、検索、Win+E、ショートカットの「リンク先を開く」を
  `explorer.exe` の起動で開きますが、この prefix の explorer.exe は Wine のデスクトップの管理です。パッチ `explorer-external-folder-shell` で、Wine の explorer は
  そうした起動を ros-explorer.exe に渡します。
- `WIN4WINE_SWITCHER=reactos` を設定し、proxy は Alt+Tab の窓を ReactOS の形（`appswitch.c`）で描きます。

bridge と XP 向けのパッチは、そのまま ReactOS のシェルにも効きます（タスクバーのボタン、Linux の窓の枠、Alt+Tab、
Windows キーと Ctrl+Esc、通知領域、ログオフとシャットダウン）。

クイック起動は、タスクバーの右クリック →「Toolbars」→「Quick Launch」で出ます。prefix がクイック起動のフォルダ
（`%APPDATA%\Microsoft\Internet Explorer\Quick Launch`）を作ります（無いと「Cannot create toolbar.」）。ただし ReactOS 0.4.16 の
explorer はツールバーの配置を保存しないので（ReactOS 自身の制限。ツールバーのフォルダも保存しません）、セッションごとに出し直します。

## テーマ（任意）

既定はクラシックですが、ReactOS の 3 つのテーマも選べます。`scripts/setup.sh --shell reactos --theme lautus`（`lunar`、`mizu`）、
または `.local/bin/w4w reactos theme PREFIX lautus`。テーマは Wine の uxtheme が描きます（`prefix/theme-settings.c` の
`msstyles` で当てます）。ReactOS のテーマのスタートボタンは負の余白を持つので、Wine のパッチ `uxtheme-negative-theme-margins` で余白の負の値を読めるようにしました。

## ログイン画面（任意）

`scripts/setup.sh --shell reactos --greeter` で、LightDM のログイン画面を ReactOS のもの（`greeter/reactos-greeter.c`）にします。
ReactOS の msgina.dll のダイアログ（「Ctrl-Alt-Delete キーを押してください」→「ログオン」、「シャットダウン」）を、テンプレートの
配置と文言（日本語と英語）、バナーの画像のまま、ReactOS の壁紙の上にクラシックの見た目で描きます（`greeter/rosdialog.c`）。
認証は LightDM と PAM が行います。

- 「ようこそ」では Ctrl+Alt+Delete で「ログオン」に進みます。`/etc/win4wine/reactos-greeter.json` の `"ctrl_alt_del": false` で、
  最初から「ログオン」を出します。
- 「ログオン」の利用者名は、この画面から前回ログオンした利用者です（Windows と同じ。LightDM の利用者の切り替えでは、切り替え先の利用者）。ログオン先はこのマシンの名前です。
- 「シャットダウン」では、シャットダウンと再起動（できるならスリープ）を選べます。
- 配置は 1024×768 の ReactOS 0.4.16 で測った位置と同じです（`tests/reactos_greeter.py`）。
- 長い利用者名とパスワードは、入力欄の中で左へ送ります。ロック画面（同じ `greeter/rosdialog.c` で描く「コンピュータはロック中です」と
  「コンピュータをアンロックする」）のコンピューター名と利用者名は、ダイアログの中で折り返し、欄に入りきらない分は「...」で切ります。
- ログオン後と終わるときは、「お待ちください...」のダイアログで帯が流れ、「個人の設定を適用しています...」「Logging off...」
  「設定を保存しています...」「シャットダウン中...」を出します（`greeter/ros-splash.c`）。文字は winlogon.exe、帯の動きは msgina と
  同じです。`--greeter` なしでも出ます（session.json の `welcome_screen` で止められます）。

## XP のシェルとの違い・制限

- 見た目は ReactOS に近づけましたが、XP のシェルのように画素単位では合わせていません。とくに字は、ReactOS が太字を
  標準の Tahoma から合成するのに対し、Wine は `tahomabd.ttf` を使うので、太字の幅が違います。
- 「ヘルプとサポート」とプリンターの設定は Wine にその部品が無いので使えません。ネットワーク接続は ReactOS のものが Linux の
  インターフェイスと NetworkManager につながります（[architecture.md](architecture.md)）。
- コントロール パネルの「フォルダ オプション」は `rundll32.exe shell32.dll,Options_RunDLL 0` を起動します。Wine の shell32 にはその入口が
  無いので、Wine の `rundll32-shell32-entry-points` が `C:\ros\ros-rundll32.exe`（`w4w reactos stage` が置く Wine の 32 ビットの rundll32 の複製。ReactOS の
  shell の DLL を使います）で動かし直し、ReactOS のダイアログが開きます。「表示」タブの「詳細設定」の一覧は、ReactOS の
  セットアップが書く項目（ISO の `registry.inf`）を `w4w reactos stage` が prefix に入れます。
- XP と Windows 7 の部品のうち、Microsoft のメディアから取るもの（Jet 4.0 と DAO、MIDI の音色 `gm.dls`、Internet Explorer 6 の
  ウィザード、Windows Media Player）は、ReactOS には同じものが無いので入りません。Wine 側の直し（ウィザードの題名、RichEdit、
  MSXML、UNC のゾーンなど）は ReactOS のシェルにも効きます。
- 自動再生と CD の AutoRun はありません（XP と Windows 2000 のシェルにはあります）。ReactOS 自身の動きを確かめてから合わせる、
  今後の候補です。
- フォルダの窓の「フォルダ」の一覧には、Wine の Unix のルート（`/`）も出ます（デスクトップには出しません）。
- Linux のアプリは、`.desktop` に作業ディレクトリ（`Path`）が無いと prefix の `C:\windows` から始まります（XP のシェルと同じ）。
- モニターが 2 台以上あると、デスクトップは主モニターだけを覆い、ほかのモニターは黒いままです。ReactOS の explorer が
  複数モニターに対応していないためです（`CDesktopBrowser.cpp` の `MULTIMONITOR_SUPPORT` が無効）。
- Wayland のセッション（`--wayland`、「ReactOS Shell (Wine, Wayland)」）は XP のシェルの Wayland のセッションと同じ labwc で動きます。
  XP のシェルと同じく、X11 のセッションより実験的です（[wayland.md](wayland.md)）。

試験は `tests/reactos_session.py`（[development.md](development.md)）です。
