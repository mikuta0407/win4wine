# 仕組み

win4wine がどの部品でできていて、どうつながっているかの説明です。なぜそうしたかは [design.md](design.md) にあります。

## 全体の流れ

```text
ディスプレイマネージャ（LightDM）
 └─ session/supervisor.c ……………… セッションの起動と見張り
      ├─ bridge-wm/wm.c ……………… X11 のウィンドウマネージャー（WM）
      ├─ bridge-wm/tray.c ……………… Linux のトレイアイコンの仲介
      ├─ session/notify.c ……………… Linux の通知（libnotify）の仲介
      ├─ fcitx5 …………………………… 日本語入力
      ├─ proxy.exe（Wine の上）……… Linux のウィンドウの代理と、XP の枠
      └─ xp-explorer.exe（Wine の上）… XP のシェル（ISO から取り出した explorer.exe）
                    ↑ ↓  IPC ディレクトリのファイル（WM ⇄ proxy ⇄ tray・notify）
```

準備の段階では、次のものを作ります。

| 部品 | 役割 |
|---|---|
| `w4w extract` | ISO（または XP の Windows ディレクトリ）から、必要なファイルだけを `.local/assets` に取り出します。ネットワークは使いません。`setup.sh` は、Windows 7 と 2000 のものも含めて、ISO をコピーせず、w4w だけに見えるマウント名前空間に読み取り専用でマウントして渡します（w4w が終わればマウントも消えます）。マウントできないとき（コンテナなど）と NixOS では、ISO を渡し、w4w が `.local/tmp` に展開します。XP の SP3 でないメディアは、explorer.exe と shell32.dll のファイルの版で見分けて、何も書かずに止まります（`w4w media --check` も同じ）。XP の言語（日本語か英語）は `w4w media` が shell32.dll のリソースの言語から判断し、英語版では英語版にだけある字体も取り出します。ほかの言語の XP は英語版として扱います（試していません）。 |
| `wine/build.sh` | Wine 11.0 を取得し、`wine/patches/` を当ててビルドします（[patches.md](patches.md)）。 |
| `w4w create`、`w4w stage` | XP 用の Wine の prefix を作り、XP の DLL と COM の登録、レジストリの設定（registry profile）を入れます。設定は XP の言語に合わせます（日本語版は MS UI Gothic の字体の profile とコンソールの MS ゴシック、英語版はクラシックの Tahoma、MS Shell Dlg の Microsoft Sans Serif、コンソールの Terminal）。言語は `xp-shell.json` の `language` に記録します。 |
| `bridge-wm/build.sh` | ウィンドウマネージャー、supervisor などの Linux のプログラムと、proxy.exe などの Win32 の補助プログラムをビルドします（`.local/bridge`）。作ったときのソースの印を `win4wine-sources` に残し、`setup.sh` は同じなら作り直しません。リリースには `scripts/bridge-package.sh` がまとめたもの（Debian 13、amd64 と arm64）を付け、そのタグの `setup.sh` は、ライブラリがそろうことを `ldd` で確かめてそれを使います。 |
| `w4w extras` | XP のセッションの prefix に、[AshesTom さんのフォーク](https://github.com/AshesTom/win4wine)の XP Explorer から入れた追加（通知領域の XP のアイコン、画面のプロパティ、サウンド、Internet Explorer 6、Windows Media Player 9 など）を、そのフォークの prefix の作り方のコード（`w4w/internal/xpprefix`）で入れます。画面のプロパティの配色（New Schemes）は、XP が最初のログオンで作るものを `w4w xp-schemes` が ISO の HIVEDEF.INF と themeui.dll から作ります。変わったときは `VERSION` を上げ、setup.sh がもう一度入れます。 |
| `w4w shared` | 全シェルで共通の prefix（`.local/shared`）の、シェルの部分を入れ替えます。`use` は、前のシェルのひな形、次のシェルのひな形、今の中身の三つを比べ（レジストリは wineserver が動いていない間に .reg のファイルのまま）、ひな形どうしで違うところだけを変えます。利用者がシェルの部分で変えた値とファイルは `.win4wine/layers/<シェル>` に取っておき、そのシェルに戻ると戻します。途中で止まっても、`plan.json` から次の回が続きをします。要る空き容量は、変える前に確かめます。アプリが取った拡張子の関連付けは、そのアプリがある間、どのシェルにも引き継ぎます。利用者が `windows\Resources\Themes` に足したビジュアル スタイルは、足したシェルのものです（別のシェルの一覧にも出るため）。シェルを替えるときに `.win4wine/stash/<シェル>` へ移し、戻ると戻します。Windows 2000 のひな形の `Documents and Settings` は `users` に読み替えます。`later` と `prepare` は、前の版のシェルごとの prefix からアプリ、ファイル、設定を一度だけ取り込みます。足したビジュアル スタイルと壁紙（`windows\Resources`、`windows\Web`）も取り込みます。これらを除いていた版で取り込みの済んだ prefix からは、それだけを後から取り込みます。`.update-timestamp` は、シェルのファイルとしては扱わず、`use` のたびにひな形のものにします（共通の prefix の Wine の部分と、その上のシェルの登録は、ひな形から来るため。ここで `wineboot -u` はしません）。別の Wine や前のセッションが書いた時刻も替え、利用者の `disable` だけ残します。Wine がこの prefix を自分で更新したときに書いた登録（シェルの DLL のクラス、その名前、インターフェースの proxy）は、利用者の変更とはみなさず、ひな形のものに戻します（`registry.go` の `wineClass`）。supervisor は、ログインの初めに `.win4wine/session.lock` を取り、前のセッションが残した Wine を止めてから `use`、シェルの更新（`stage`）の後に `prepare` を呼びます。 |
| `w4w wine-install` | `.local/wine-install` を、動いているセッションから取り上げずに入れ替えます。使用中（そこの wineserver が動いている）なら、新しい Wine は `.local/wine-install.next` で待ち、次のログインの最初（`session/supervisor.c`）か次の `setup.sh` が入れ替えます。その間も `setup.sh` は、シェルごとのひな形（`.local/shells`。セッションはここでは動かない）を、待っている Wine で更新しておきます（ARM64 と `--wine-install` では次のログインが更新します）。ひな形の更新中は入れ替えません。XP の追加（`w4w extras`）はプレフィックスの Wine を止めるので、そのプレフィックスでセッションが動いているとき（ひな形が無いとき）は `setup.sh` が `.additions-pending` を置き、次の XP のログインが `scripts/xp-additions.sh` で入れます（記録は `additions.log`）。 |
| `w4w wine-hold` | セッションが使う prefix の `.update-timestamp` が今の Wine の `wine.inf` の時刻でないとき、`disable:w4w-update` にして、Wine が自分で prefix を更新しないようにします。Wine がセッションの中で更新すると、Wine Mono の導入を頼み（XP では「プログラムの追加と削除」が開きます）、シェルの登録を Wine のもので上書きします（ReactOS ではデスクトップとタスクバーが出なくなります）。更新は `stage`（更新の後でシェルを登録し直す）と `w4w shared`（ひな形の分を入れる）の仕事で、これはその後にまだ古いときの備えです。supervisor は `stage` と `shared prepare` の後、セッションの最初の Wine プログラム（proxy とシェル）の前に、古いときだけ呼びます（判定は `session/prefix-update.c`、`win4wine-wine` と共通）。次のログインの `stage` か `w4w shared` が更新します。 セッションの外から起動する `win4wine-wine` も、prefix が古いときはこれを呼びます |

## XP のシェルの動かし方

- XP の `explorer.exe` は `C:\xp\xp-explorer.exe` という名前で置き、Wine 自身の explorer（デスクトップの管理）とは別のプロセスにします。
- XP の shell32・browseui・shdocvw・shlwapi・comctl32 などは、AppDefaults で **xp-explorer.exe のプロセスにだけ** XP のもの（native）を
  使わせます。ほかの Wine のアプリは Wine の DLL のままです。
- Wine のパッチの多くは、環境変数 `WIN4WINE_EXTERNAL_SHELL` があるときだけ効きます（opt-in。[patches.md](patches.md)）。
- prefix は 64-bit（WoW64）で、XP の DLL は `syswow64` に置きます。XP のシェルのための COM の登録は 32-bit の側にだけ書きます。
- ReactOS のシェル（`C:\ros\ros-explorer.exe`）と Windows 7 のシェル（`C:\w7\w7-explorer.exe`、64bit）も同じ形で、専用のひな形から
  動かします（[reactos.md](reactos.md)、[windows7.md](windows7.md)）。session.json の `shell` で選び、supervisor はその prefix の
  `stage`（`w4w reactos`、`w4w win7`）を使います。Windows 7 のシェルでは `WIN4WINE_SHELL=win7` も設定し、proxy は
  Linux の窓に `WM_CLASS` ごとの AppUserModelID を付けます（Windows 7 のタスクバーはこれでボタンをまとめます）。スタートメニューに
  あるアプリなら、ジャンプリストの題とアイコン、固定したボタンのコマンドも付けます（`linux-apps.c` の `relaunch.tsv`）。
  Wayland のセッションでは labwc が WM の代わりに `classes.tsv`（窓ごとの app_id か `WM_CLASS`）を書きます。

## WM（`bridge-wm/wm.c`）

X11 のウィンドウマネージャーです。枠を自分では描かず（reparent しません）、次のことをします。

LunaticOS から入った libxcb の C の WM で、`bridge-wm/build.sh` が `.local/bridge/wm` にビルドします。以前は Python 版
（`wm.py`、python-xlib）があり、窓のドラッグの 1 歩ごとに Atom N550 の CPU を約 5 ms 使っていました。`wm.c` はその 5 分の 1 以下です。
2 つが同じ状態になっていたときの記録（`tests/wm_steps.txt`）と、`tests/wm_steps.py` で 1 歩ずつ比べます（[development.md](development.md)）。
`wm.c` がセッションの途中で終わると、supervisor は起動し直します。起動のときに、表示中の窓と、前の WM が最小化した窓
（WM_STATE が Iconic）を引き継ぎます。隠れている proxy の枠も管理に加え、窓が戻ると一緒に出します。前の WM が枠に合わせた
Linux の窓（`_NET_FRAME_EXTENTS` がある）は、置き直しません。1 分の間に 3 回終わったときは、セッションを終えます。

- Wine の X11 ドライバが付ける `_WIN4WINE_CLASS` と `_WIN4WINE_HWND`（パッチ `winex11-export-window-identity`）で、XP のデスクトップ（Progman）、タスクバー
  （Shell_TrayWnd）、スタートメニュー（DV2ControlHost）、proxy の枠、普通の Wine の窓、Linux の窓を見分けます。
- デスクトップを一番下、タスクバーとスタートメニューを上に置きます。一番上の階層の WorkerW はデスクトップとして扱いません。
  XP と Windows 7 の「デスクトップの表示」は、窓を最小化したうえでデスクトップのアイコンを WorkerW に移し、それを窓の上に
  上げるためです（実機で確認）。この WorkerW は画面全体を覆うので Wine は全画面にしますが、タスクバーより下に置きます。
  その上の Alt+F4 は、閉じるとアイコンも一緒に消えるので、デスクトップと同じく「コンピュータの電源を切る」を開きます。
  Win32 の最前面の窓（`_NET_WM_STATE_ABOVE`）と、それが持つ窓はタスクバーより上に置きます。最前面の窓同士は、プログラムが求めた順を
  保ちます（XP のロゴのスクリーンセーバーは、最前面の黒い窓の上に最前面のロゴの窓を置きます）。ロック画面の上には、スクリーンセーバーの窓を全部その順で置きます。
- 全画面（`_NET_WM_STATE_FULLSCREEN`）を扱います。求めた（またはその状態で現れた）Linux の窓は、枠なしで、全画面にする前に
  いたモニター（RandR のモニター。`xrandr --setmonitor` で作ったものも 1 つと数えます）を覆い、やめると元の四角に戻ります。その間も XP の枠は元の四角に残り（`geometry.tsv` で proxy にその四角を渡します）、タスクバーの
  ボタンも残ります。枠の移動、proxy の `geometry` コマンド、窓自身の要求ではその間は動かさず、最大化や元に戻すは戻り先の四角
  だけを変えます。Wine の全画面の窓の大きさは Wine が決めます。XP と同じく、有効な全画面の窓（Linux でも Wine でも）は、それが
  持つ窓と一緒にタスクバーを覆います。最前面の窓はその上に残ります。Windows 7 のスタートボタン（WM の管理しない窓）は、
  一番上ではなく持ち主のタスクバーのすぐ上に置くので、全画面の窓に一緒に覆われます（Windows と同じ）。
- デスクトップかタスクバーがキーボードを持っているときの Alt+F4 は、`shellkeys.tsv` の `alt-f4` で proxy に伝え、proxy が
  デスクトップ（Progman）に WM_CLOSE を送って「コンピュータの電源を切る」を開きます（XP と同じ）。
- キーボードの音量キー（XF86AudioRaiseVolume・LowerVolume・Mute）で、既定の出力の音量を変えます（PipeWire の `wpctl`、無ければ
  PulseAudio の `pactl`）。
- キーボードの明るさキー（XF86MonBrightnessUp・Down・Cycle）で、内蔵の画面の明るさを 5% ずつ変えます（`session/brightness.c`。
  logind の `SetBrightness` を使うので root は要りません）。最も暗くても 5% で、画面は消えません。バックライトの無い機械では何もしません。
- **Print Screen と Alt+Print Screen**: 画面全体、Alt 付きはアクティブな窓（Linux の窓は XP の枠ごと）をクリップボードに
  コピーします（Windows と同じ）。WM がキーをつかんで `screenshot`（`session/screenshot.c`）を起動し、キーはそのまま
  フォーカスのある窓へ渡します。`screenshot` は画像を `image/png` と `image/bmp`（Wine は CF_DIB にします）で出し、ほかの
  プログラムがクリップボードを取るまで持ちます。Wayland のセッションでは labwc の `rc.xml` が起動し、画面は
  コンポジターから（wlr-screencopy）取って、Xwayland の同じ名前のモニターの位置に並べます。
- タスクバーの位置から作業領域（`_NET_WORKAREA`）を作ります。
- クリックでウィンドウを有効にします。デスクトップとタスクバーをクリックすると、そこにキーボードを渡します。
  上げた窓が持つ窓（`WM_TRANSIENT_FOR`。モーダルのダイアログなど）は、Windows と同じくその上に保ちます。
  モーダルのダイアログの親をクリックすると、親を前に出し、ダイアログをアクティブのままにします（Wine の無効な窓は `_MOTIF_WM_HINTS` の
  「閉じる」の有無、Linux の窓は `_NET_WM_STATE_MODAL` で見分けます）。ダイアログが閉じると、持ち主がアクティブになります。
  スタートメニューやタスクバーから窓をクリックすると、その窓がアクティブのままになります。explorer がメニューを閉じるときに出す、
  タスクバーをアクティブにする依頼には、利用者が次の操作をするまで（最大 1 秒）従いません。
- Linux の窓の枠（proxy の窓）をその窓のすぐ下に置き、一緒に動かします（下の「Linux の窓の XP の枠」）。
- Alt+Tab、Windows キー、Ctrl+Esc を受け取り、XP のシェルに渡します（下の「キー操作」）。
- Wine の窓（proxy の枠を除く）を Composite で自動リダイレクトし、中身を X サーバーに覚えさせます（`session.json` の
  `composite`、既定は `true`）。窓を動かしたり閉じたりして下の Wine の窓が見えたとき、X サーバーがその中身をそのまま出すので、
  その窓のプロセスが描き直すまで黒く見えることがありません（Wine は自分の X の窓の背景を黒にしています）。Linux の窓は自分で
  素早く描き直し、Linux の窓と枠は大きさがよく変わる（リダイレクトした窓は大きさが変わるたびに画像を作り直す）ので、
  リダイレクトしません。ただし枠は、動いている間だけリダイレクトします（大きさが変わったら戻します）。ドラッグの 1 歩ごとに
  先に動いた Linux の窓が枠の進む側の縁を隠し、枠が動くときにその縁を写せず、Wine が描き直すまで（約 5 ms）黒く見えていた
  ためです（縁の太い Windows 7 で目立ちました）。影や透明などの効果はありません。

WM は周期的には起きません。X のイベント、IPC ディレクトリの inotify、シグナルで起き、内容が変わったファイルだけを書きます。
窓の位置や題名は X のイベントから覚えておき、X への問い合わせを減らしています。窓のドラッグでは 1 歩ごとに X のイベントが
来ますが、Wine の窓の移動ではファイルの見直しをせず、Linux の窓の位置だけが変わったときは `geometry.tsv` だけを書き直します。

Wine の窓には枠を付けず、代理も作りません。Wine の最大化の大きさは Wine 自身が決めます（パッチ `winex11-external-owner-maximize`）。

## proxy（`bridge-wm/proxy.c`）

Wine の上で動く Win32 のプロセスです。Linux の窓 1 つごとに、`Win4WineProxy` クラスの Win32 の窓（代理）を作ります。

- XP のタスクバーは、代理を普通の Win32 の窓として扱います（題名、最小化の状態、アイコン、shell hook の通知）。
- 代理の窓は `WS_OVERLAPPEDWINDOW` を持ち、Wine が XP（Luna）の枠を描きます。WM はこの窓を Linux の窓のすぐ下に重ねるので、
  Linux の窓に XP の枠が付いて見えます。Linux の窓が枠を要らないと決めているとき（`windows.tsv` の枠が 0）は、スタイルはそのままで
  非クライアント領域を無くし（`WM_NCCALCSIZE`）、枠を見せません。
- 枠のボタンやタスクバーでの操作（最小化、最大化、閉じる、移動）は、コマンドのファイルで WM に伝えます。
- shell hook（HSHELL_WINDOWCREATED など）は、Wine のパッチ `user32-shell-hook-subscriptions` が記録した登録先に proxy が送ります。
- 周期的には起きません。IPC ディレクトリの変更通知と、Win32 の WinEvent（前面化、最小化、窓の生成・破棄、題名の変更）で起きます。
- 起動直後に 1 度だけ、タスクバーに今の大きさの `WM_SIZE` を送り、XP のシェル自身の配置で子の大きさを整えさせます。
- Windows 7 のシェルだけ、別のスレッド（`bridge-wm/picture.c`）がアカウントの画像を共有します。Windows 7 は画像を
  `HKLM\Software\win4wine\SAM\<RID>` の `UserTile`（126x126、16 ビット）に持ち、XP のシェル、ログオン画面、Linux はファイル
  （prefix の User Account Pictures の `NAME.bmp`、`~/.face`、`/var/lib/win4wine/pictures/NAME`。48x48）を使います。
  起動時と、`SAM` キーの下が変わったとき（`RegNotifyChangeKeyValue`。周期的には調べません）に、Windows 7 で選んだものはファイルに、
  ほかで選んだものは `UserTile` に写します。最後に共有した中身は同じキーの `SharedPicture`（`UserTile` の値のハッシュと小さい画像）で、
  どちらで選んだかをこれで見分けます。管理者がほかのアカウントに付けた画像は、48x48 に縮めてアカウントの補助プログラム `account`
  （`picture`。XP の「ユーザー アカウント」と同じく管理者のパスワードを聞きます）がログオン画面と XP に渡し、その利用者の次のセッションで
  supervisor の `share_picture()` が受け取ります。断られたものは Windows 7 の中だけに残り、もう一度は聞きません。起動時にはパスワードを
  聞きません。XP がほかのアカウントに付けた画像は、起動時に `UserTile` に写します。

## IPC（WM・proxy・tray の間のファイル）

セッションごとに、本人だけが読める（0700）ディレクトリを `$XDG_RUNTIME_DIR` の下に作ります。ファイルは同じディレクトリで
一時ファイルを書いてから rename するので、読み手は書きかけのファイルを見ません。どれも内容が変わったときだけ書きます。
ファイルを使う理由と、ほかの方法との比較は [ipc-design.md](ipc-design.md)（英語）にあります。

| ファイル | 書く側 → 読む側 | 中身 |
|---|---|---|
| `windows.tsv` | WM → proxy | Linux の窓の一覧。1 行に `XID(16進) TAB 最小化(0/1) TAB 有効(0/1) TAB 枠(0/1) TAB 題名`。枠が 0 の窓には XP の枠を付けません（下の「Linux の窓の XP の枠」）。Wayland の labwc も同じ欄で書きます |
| `hung.tsv` | WM → proxy | ping に 1 秒答えていない Wine の窓。`XID TAB HWND TAB 閉じる途中か TAB 有効か`（下の「応答しないプログラム」）。閉じるよう頼まれた Linux の窓も、ping に対応していて答えなければ HWND を 0 として載せます |
| `ghosts.tsv` | proxy → WM | ゴーストの窓と、それが代わりをする窓。`ゴーストの HWND と窓の HWND`（16 進）。ゴーストを出す前に書きます |
| `owners.tsv` | WM → proxy | `windows.tsv` の持ち主のある（transient の）Linux の窓の持ち主。`XID TAB 持ち主の XID`。`windows.tsv` より先に書きます |
| `classes.tsv` | WM → proxy | Linux の窓のアプリ。`XID TAB WM_CLASS のクラス`（Wayland の labwc は app_id）。Windows 7 のタスクバーのボタンをまとめるのに使います。`windows.tsv` より先に書きます |
| `pids.tsv` | WM・labwc → proxy | Linux の窓のプロセス。`XID(16進) TAB PID(10進)`、分からないときは 0。X サーバーが知っている番号（X-Resource の `QueryClientIds`。Flatpak などサンドボックスの中のアプリでも外から見た番号）を使い、取れないときだけ、同じホストの `_NET_WM_PID` を使います。proxy は枠の窓のプロパティ `Win4WineUnixPid` に置き、タスク マネージャーの「プロセスの表示」がそのプロセスを選びます（無ければ何も選びません。proxy.exe は選ばせません）。`windows.tsv` より先に書きます Wayland のセッションでは labwc が同じ形式で書きます（Wayland のクライアントは接続の相手の番号） |
| `geometry.tsv` | WM → proxy | `XID x y 幅 高さ 最大化(0/1) 作業領域x 作業領域y 作業領域幅 作業領域高さ`（Linux の窓の中身の位置） |
| `frames.tsv` | proxy → WM | `HWND XID 左 右 上 下 最大化 最小化 枠の幅x 枠の幅y`（枠の余白の大きさ） |
| `PID-番号.cmd` | proxy → WM | `activate`・`minimize`・`close`・`maximize`・`restore` と XID、または `geometry XID x y 幅 高さ`、`switch XID`、`kill XID PID`（「プログラムの終了」の「すぐに終了」。Linux の窓のプロセスに SIGKILL を送ります。その窓のプロセスを調べ直し、PID と同じときだけ。Wine の窓、PID 1、WM 自身とその親には送りません）。WM はプロセスごとに番号の順に読みます |
| `switch.tsv` | WM → proxy | Alt+Tab の状態。`番号 Tab の回数 状態`（状態は o=表示中、c=確定、x=取り消し） |
| `shellkeys.tsv` | WM → proxy | Linux の窓の上で押された Windows キーと Ctrl+Esc、デスクトップとタスクバーの上の Alt+F4。1 回に 1 行を足し、proxy はまだ読んでいない行を順に読みます。`windows VK...`（Shift を押していれば VK に 100 を足す）、`ctrl-escape` または `alt-f4` |
| `icon-XID.argb` | WM → proxy | Linux の窓のアイコン（下の「アイコン」） |
| `tray.tsv`、`tray-ID.argb`、`menu-ID.tsv`、`tray-ids.tsv` | tray → proxy | トレイアイコンと、通知を対応させるアプリの PID・Id・IconName（下の「トレイアイコン」） |
| `*.tray` | proxy → tray | トレイアイコンのクリックとメニューの選択 |
| `notify.tsv`、`notify-ID.argb`、`notify-ID-image.argb`、`notify-ID.actions` | notify → proxy | Linux の通知（下の「通知」） |
| `*.notify` | proxy → notify | 通知のクリック、操作の選択、バルーンの終わり |
| `proxy.lock` | proxy | proxy が動いている間、先頭 1 バイトを LockFile で押さえます。WM は F_GETLK で proxy の生存を確かめます |
| `supervisor.pid` | supervisor → tray | そのセッションの supervisor の PID。終わったセッションの tray が watcher を持ったままなら、次のセッションの tray が名前を引き継ぎます（下の「トレイアイコン」） |

## Linux の窓の XP の枠

1. WM が `windows.tsv` に Linux の窓を書くと、proxy が代理の窓を作ります。
2. proxy は、代理の窓の枠の余白（公開 API の GetWindowRect・GetClientRect で測った値）を `frames.tsv` に書きます。
3. WM は `_WIN4WINE_HWND` と `frames.tsv` の HWND で、枠の X の窓と Linux の窓を組にし、枠を Linux の窓のすぐ下に重ねます。
   余白は `_NET_FRAME_EXTENTS` にも出します。
4. 枠のタイトルバーや角を動かすと、Win32 の普通の処理（Wine の移動のループ）で枠が動きます。WM は、枠の移動の要求を受けた
   その処理の中で、余白から求めた位置と大きさに Linux の窓も動かします（Linux の窓を先に動かすので、枠の中の空いた部分は
   見えません）。proxy はループの間は `geometry` コマンドを書かず、終わったときに 1 度だけ書きます。WM がまだ合わせられない
   とき（ドラッグの初めに最大化していた窓）の分です。WM が既に合わせた位置の、遅れて届いたコマンドは使いません。
   Linux の窓が自分で動いたとき（タッチでの GTK のヘッダーバーのドラッグなど）も、WM がその要求を受けた処理の中で枠を動かします。
   自分では動かず、WM に頼むプログラム（Firefox や、マウスでドラッグする GTK の自前のタイトル バー。`_NET_WM_MOVERESIZE`）の窓は、ボタンを離すまで WM が動かすか、大きさを変えます。
   Windows のプログラムの窓は、これを使いません（パッチ `winex11-external-own-move-loop`）。
   Wine は X の窓の新しい位置を、ほかの WM が動かしたときと同じく受け取ります。そのあと WM が `geometry.tsv` を書き、
   proxy が枠の位置を確かめます。

- 初めて枠を付けるとき、位置の指定が無い窓は XP と同じ重ね配置の次の位置に置きます（枠の無い窓は、最後の枠と同じ幅だけ
  ずらします）。位置の指定がある窓も、タイトルバーが
  作業領域の外に出ないように直します。
- 最大化では、proxy が `ShowWindow(SW_MAXIMIZE)` で代理を本当に最大化し、WM が Linux の窓を「作業領域から枠の余白を
  除いた大きさ」にします（XP と同じく、外側の枠は画面の外に出ます）。
- 最小化では枠と窓を一緒に隠します。最小化と復元が続いたときは、最後の操作が残ります。WM が隠した窓の枠を proxy が Win32 で
  最小化すると、Wine がそれを少し遅れて WM に知らせるので、WM は自分がしたことの知らせを新しい操作とは数えません。proxy も、
  winex11 が `WM_STATE` から作った `SC_MINIMIZE`・`SC_RESTORE` は WM に送り返しません。
- XP・Windows 2000 のセッションでは、最小化・最大化・元に戻すときに、Wine の窓と同じタイトルバーのアニメーション（`DrawAnimatedRects`）を
  付けます。
- 枠は、Linux の窓が X のキーボードを持っている間（`windows.tsv` の「有効」）だけ、アクティブの見た目にします。proxy は
  `WM_NCACTIVATE` で枠の見た目を直接切り替えます。Windows と同じく Wine は、最後の入力を受けていないプロセスの
  SetForegroundWindow を断り、入力は Linux の窓に届くので、代理は Win32 の前面にはなれないことが多いためです。
  Luna の枠も、XP と同じく前面の窓ではなく `WM_NCACTIVATE` の状態で描きます（パッチ `uxtheme-external-window-frames`）。
- transient（ダイアログ）の Linux の窓には、XP の持ち主のある窓と同じく、持ち主の枠が持つ枠を付けます（LunaticOS から）。
  タスクバーのボタンと Alt+Tab の項目は無く、ボタンは閉じるだけです。proxy は持ち主の枠の後に作ります（`owners.tsv`）。
  持ち主に枠が無いものには普通の枠を付けます。重ね配置はせず、現れた位置に置きます。作業領域より大きいもの（小さい画面での GTK の
  ファイルを選ぶダイアログ）は作業領域に収まるように縮め、位置を指定しないもの（GTK 4）は親の窓の中央に置きます。
- アプリが `_MOTIF_WM_HINTS` で枠を要らないと決めた窓（GTK のヘッダーバーのように自分で装飾を描く窓や、枠の無いゲーム）には、
  XP の枠を付けません。proxy の枠は窓と同じ大きさになり、タスクバーのボタン、Alt+Tab の項目、Win+D はそのまま働きます。
  WM は `Gtk/DecorationLayout` を変えないので、アプリは自分のボタンをそのまま描きます。

## 応答しないプログラム（`bridge-wm/hung.c`）

LunaticOS から取り込んだ仕組みです。Wine のスレッドは、自分の窓を自分で描き、動かし、上げ、有効にします。そのスレッドが固まると
窓はそのまま残り、それを待つものも止まっていました。XP のタスクバーは `SwitchToThisWindow` で窓を切り替え、これが窓のスレッドを
待っていました。proxy も Win32 の前面の決まりを通すために前面のスレッドと入力を共有していたので、有効にする処理が待っていました。
窓のドラッグ中やメニューを開いたまま固まったスレッドは X のマウスのつかみも持ったままなので、ほかのどこにもクリックが
届きませんでした。パッチ `user32-hung-windows` で `SwitchToThisWindow` は待たずに頼むようになり、proxy はどのスレッドとも入力を共有しません。

固まった窓には、XP と同じく**ゴースト**が付きます。`Ghost` クラスの窓が、枠、最後の画像（窓の中身を覚えている X サーバーから）、
題名の「（応答なし）」付きで、その窓の場所に出ます。動かす、最小化する、閉じることができます。閉じると XP の**「プログラムの終了」**の
ダイアログで確かめます。ダイアログのテンプレートと文字は XP の `winsrv.dll`（`C:\xp\tray`。取り出しのグループ `tray`）のものです。
「すぐに終了」でプログラムのプロセスを終わらせます。プログラムがまた応答すると、窓はゴーストの場所に戻り、ゴーストは消えます。
シェルと proxy の窓は終わらせず、XP の「システムによってロックされています」のメッセージを出します（終わらせると supervisor が
Wine を起動し直し、すべてのプログラムが終わるためです）。ほかのシェルのセッションには `C:\xp\tray\winsrv.dll` が無いので、
Windows 2000 と ReactOS では同じ配置のダイアログを、Windows 7 では 7 と同じ形のタスク ダイアログ（「プログラムを終了します」と
「プログラムの応答を待ちます」）を、`hung.c` の日本語か英語の文字で出します。

- **Linux の窓**: 枠は proxy の窓なので、いつも答えます。「タスクの終了」とタスクバーのボタンの「閉じる」は、枠の閉じるボタンと
  同じく窓に閉じるよう頼みます。WM は頼むときに、ping に対応している Linux の窓にも ping し、1 秒答えなければ `hung.tsv` に
  HWND 0 で載せます。載った窓と、5 秒たっても残っている窓に「プログラムの終了」を出し（載っていれば「応答していません」、
  そうでなければ応答を待っているという文面）、「すぐに終了」で WM にそのプロセスを終わらせます（`kill XID PID`。PID は枠の
  プロパティ `Win4WineUnixPid`）。プロセスが分からない窓は、シェルの窓と同じメッセージで断ります。proxy.exe は終わらせません。
  Wayland のセッション（labwc）も、閉じるよう頼んだ Linux の窓に ping し（Wayland のクライアントは `xdg_wm_base` の ping）、同じ形で `hung.tsv` に載せます。`kill` は同じ条件で扱います。
- **気づき方**: WM は、Wine の窓を有効にするとき（クリック、Alt+Tab、タスクバー）と閉じるように頼むときに ping します
  （`_NET_WM_PING`。Wine はスレッドのメッセージ ループから答えます）。1 秒たっても答えない窓は、答えるまで `hung.tsv` に載せます。
  WM が起きるのはその 1 秒の間だけです。proxy の応答しない窓のためのスレッドは、それから `IsHungAppWindow`（5 秒間メッセージを
  見ていない。タスク マネージャーと同じ判定）を 0.5 秒ごとに、固まっていなければ最長 30 秒聞きます。すべてのプログラムが答えて
  いる間は何も見に行きません。ドラッグ中とメニューを開いた窓は、`EVENT_SYSTEM_MOVESIZESTART` と `EVENT_SYSTEM_MENUSTART`
  （パッチ `win32u-menu-start-end-events`）から、そのループが終わるまで 1 秒ごとに見ます。
- **入れ替え**: proxy はゴーストを出す前に `ghosts.tsv` を書きます。WM はゴーストを窓のすぐ上に出し、窓と、それが持つ窓と、
  そのスレッドが WM を通さずに出すもの（メニュー。見えなくなった窓はつかみを失います）を隠し、窓がキーボードを持っていれば
  ゴーストに渡します。Wine はスレッドごとに X の接続を持つので、同じ resource base の窓が同じスレッドの窓です。タスクバーの
  ボタンは同じ場所に残り（`HSHELL_WINDOWREPLACING`、続いて `HSHELL_WINDOWREPLACED`）、Alt+Tab には窓の代わりにゴーストが出ます。
- **終わり**: ping に答えると WM が終わりにし、窓をゴーストの場所に戻します（ゴーストが最小化されていれば窓を最小化します）。
  proxy はそれからゴーストを消します。プログラムが終われば、窓と一緒にゴーストも消えます。
- **Wayland**: labwc（`src/win4wine.c` の `check_pings`、`begin_ghost`、`end_ghost`）が同じことをします。隠す窓は、マップしたまま
  描かずに、X の重なり順で一番下に置きます。
- **ゴーストの無い「プログラムの終了」**: タイトル バーの無い窓（全画面のゲーム）にはゴーストを付けませんが、固まった後の Alt+F4、
  タスクバーのボタンの「閉じる」、タスク マネージャーの「タスクの終了」（`EndTask`、パッチ `user32-hung-windows`）でダイアログを出します。
  応答しても `EndTask` から 5 秒たって閉じないプログラムには、XP の「応答を待っています」のダイアログを出します。
- ゴーストのアイコンは、WM が Linux の窓と同じく書く、窓の X のアイコンです（ほかのプロセスは、窓に聞かずに Win32 のアイコンを
  得られないためです）。

## アイコン

- Linux の窓のアイコンは `_NET_WM_ICON`（無ければ `WM_HINTS` の pixmap）から読み、`icon-XID.argb` に書きます。
  形式は `W4I1`、幅と高さ（32bit、little endian）、straight ARGB の画素の並びです。proxy はこれで HICON を作ります。
- XP のタスクバーは、ほかのプロセスの窓のアイコンを `WM_GETICON` と `GetClassLongPtr` で読みます。Wine はプロセスをまたぐ
  読み出しを許さないので、パッチ `win32u-external-foreign-icons` が opt-in のときだけ、アイコンの画素を wineserver に登録して読めるようにします。

## キー操作

- **Alt+Tab**: WM が Alt を押している間キーボードをつかみ、`switch.tsv` を書きます。proxy が XP の切り替えの窓を描き、
  確定すると `switch XID` を送り、WM がその窓を有効にします。proxy が動いていなければ、WM が順に切り替えます。
  窓の形はシェルごとに違い（`WIN4WINE_SWITCHER`）、XP（既定）、ReactOS、Windows 7 の形があります。Windows 7 の形は
  テーマ（aero.msstyles）の `AltTab` クラスの部品で描き、項目に「デスクトップ」が入ります（選ぶとすべての窓を最小化します）。
  項目の並びは最後に有効にした順です（LunaticOS から）。Windows では有効にした窓が上がるので Z order がその順になりますが、
  ここでは Linux の窓の枠を有効にしても Win32 の Z order が変わらないので、proxy が順を覚えます。選んだ窓は proxy 自身が
  Win32 の前面にします（前面のスレッドと入力を共有して頼みます）。XP と同じく、持ち主でつながる窓は、最初に見える 1 つの項目に
  まとめます。モーダルのダイアログを開いたアプリは一覧に出て、選ぶとダイアログが有効になります。持ち主が隠れたダイアログ
  （ファイルのプロパティ、ファイル名を指定して実行）は、タスクバーのボタンが無くても一覧に出ます。ツール ウィンドウと、
  見える持ち主の横のダイアログは、自分の項目を持ちません。
- **Windows キーと Ctrl+Esc**: Wine の窓にフォーカスがあるときは、そのまま Wine に渡します（パッチ `win32u-external-task-list-keys` でスタートメニューが
  開き、Win+R などのホットキーも Wine が処理します）。Linux の窓にフォーカスがあるときは、WM が Windows キーを離すまでの
  キーを受け取って `shellkeys.tsv` に書き、proxy が `SendInput` で Wine に入れます。
- **Ctrl+Alt+Del と Ctrl+Shift+Esc**: WM が両方をつかみ、`shellkeys.tsv` に `task-manager` を書きます。proxy が
  タスク マネージャー（`taskmgr.exe`）を起動し、もう開いていれば前に出します。XP・Windows 7・Windows 2000 では
  利用者のメディアの本物（Windows 7 は 64bit のもの）、ReactOS では Wine のものです。どれもプロセスの一覧に Linux のプロセスが
  並び、そこから終了できます（パッチ `ntdll-external-linux-processes`、`taskmgr-linux-processes-and-layout`、`ntdll-external-windows-task-manager`）。Wayland のセッションでは labwc の `rc.xml` の
  キーの割り当てが同じ行を書きます。最小化で有効な窓が無くなったときは、WM がデスクトップにフォーカスを渡し、キーボードが
  どこにも届かない状態を残しません（LunaticOS から）。
- **窓の寄せ（`window_snap`。既定でオン）**: proxy が Win+←/→/↑/↓、Win+Shift+矢印、Win+Home を
  `RegisterHotKey` で受け取り、前面の窓（Linux の窓に
  フォーカスがあればその枠）を作業領域の左右の半分に寄せたり、最大化・元に戻す・最小化したりします。寄せる前の位置は proxy が
  覚えていて、Win+↓ や反対側の Win+矢印で戻します。X11 のセッションでは、Wine の移動のループが送る EVENT_SYSTEM_MOVESIZESTART/END
  （パッチ `win32u-external-window-snap`）でタイトルバーのドラッグを知り、ポインタが画面の左右の端・上端にあれば XP のドラッグの枠と同じ網掛けで行き先を
  示し、離したときに寄せます。寄せた窓には `Win4WineSnapRestore` を付け、ドラッグで引き剥がすと Wine が元の大きさに戻します。
  最大化した窓もタイトルバーをドラッグすると、Wine が元の大きさに戻して動かし続けます（`WIN4WINE_WINDOW_SNAP=1` のとき）。
  Wayland のセッションでは、元の大きさの窓のドラッグは labwc が行うので、`wayland/session.sh` が labwc の snapping を有効にした
  `rc.xml` を IPC のディレクトリに作って使います。どの窓を寄せたかは labwc だけが覚えます。proxy は Win+矢印を `snap HWND 側` と
  `unsnap HWND` のコマンドで labwc に頼み、寄せた窓を `tiled.tsv` で知ります。ドラッグ中の行き先は labwc が `snapping.tsv` に書き、
  proxy が X11 と同じ網掛けの枠で示します。縦の最大化（Win+Shift+↑、上下の枠のドラッグ）、隣のモニターへの移動、
  ほかの窓の最小化（Win+Home、タイトルバーのドラッグ中に 1 秒以内に 3 回折り返すシェイク）は proxy が `SetWindowPos` などで行い、
  縦に伸ばした窓にも `Win4WineSnapRestore` を付けて、タイトルバーのドラッグで元の高さに戻します。

## トレイアイコン（`bridge-wm/tray.c`）

C（GIO、GdkPixbuf、libxcb）で書いた常駐のプログラムで、`.local/bridge/tray` にビルドされます。以前は同じ動きの
Python 版（`tray.py`）でした。`tests/tray_host.py` が、自前の StatusNotifierItem と XEmbed のアイコンで確かめます。


- **StatusNotifierItem**: セッションバスで `org.kde.StatusNotifierWatcher` を所有し、登録されたアイコンを `tray.tsv` と
  `tray-ID.argb` に書きます。libappindicator のアプリはオブジェクトのパス（`/org/ayatana/NotificationItem/...`）で登録するので、
  その場合は送り主の一意な名前とパスを使います。右クリックのメニューは `com.canonical.dbusmenu` から読んで `menu-ID.tsv` に書きます。
  通知をそのアプリのトレイアイコンに付けるため、アプリのプロセス（`GetConnectionUnixProcessID`）と、SNI の `Id`・`IconName` を
  `tray-ids.tsv` にも書きます。
  ほかに watcher がいれば、それが終わったセッションの win4wine の tray（`proxy.lock` を誰も押さえず、`supervisor.pid` の
  プロセスもいない）なら名前を引き継ぎ、登録されていた項目を登録し直します。デスクトップの watcher や、まだ動いている
  win4wine のセッションの tray なら何もしません。`tests/tray_takeover.py` が確かめます。tray 自身も、`proxy.lock` を押さえる
  proxy も `supervisor.pid` の supervisor もいないまま 30 秒たつと終了し、終わったセッションの watcher を残しません。
- **XEmbed**: ほかに X のトレイが無ければ `_NET_SYSTEM_TRAY_S0` を所有し、アイコンの窓を画面に出さない枠に入れて、
  Composite で画像を読みます。クリックは XTest で本物の押下を入れます。
- proxy は `Shell_NotifyIconW` で XP の通知領域にアイコンを出します。XP の Explorer が読める形式で届くのは、パッチ `shell32-external-notify-icon` によります。

## 通知（`session/notify.c`）

セッションバスで `org.freedesktop.Notifications`（libnotify）を所有する常駐のプログラムで、`.local/bridge/notify` に
ビルドされます。Linux のアプリの通知を、シェルの通知領域のバルーンで出します。`tests/notifications.py` が確かめます。

- **通知**: `Notify` のアプリ名、題、本文、アイコン、操作、緊急度、timeout を `notify.tsv` と `notify-ID.argb`、
  `notify-ID-image.argb`、`notify-ID.actions` に書きます。本文の markup は文字にし、タブと改行は 1 つの空白にします。
  アイコンはアプリのもの（`app_icon`、`desktop-entry`）と通知の画像（`image-data`・`image-path`）に分け、32x32 の W4I1 にします。
  `desktop-entry` と送り主の PID も書きます。`replaces_id` は同じ ID のまま新しい番号にします。
- **バルーン**: proxy は通知を 1 つずつ出します。送り主の PID（無ければ `desktop-entry`、`Id`、`IconName`、ツールチップ）が
  一致するトレイアイコンがあれば、そのアプリのアイコンにバルーンを付けます。無ければ通知領域に一時的なアイコンを作り、
  アプリのアイコンをそのアイコンにします。緊急度はバルーンのアイコン（情報・なし・エラー）にし、ほかに通知が来たら前の
  バルーンが終わってから出します。Windows 7 では `NIIF_USER|NIIF_LARGE_ICON` と `hBalloonIcon` で、通知の画像を
  バルーンの大きいアイコンにします。右クリックで操作のメニュー（一時的なアイコンのとき）、左クリックで `default` の操作（無ければ閉じるだけ）です。
  メニューを開いている間は timeout を止めます。緊急度が critical の通知は自動では閉じません。バルーンが終わるとアイコンだけを残し、
  ほかの通知が来たら先に出して、その後でもう一度出します。
- **終わり**: timeout は 1〜30 秒のバルーンにします。timeout の 0 は閉じるまで通知を残し（バルーンは 30 秒）、
  バルーンのクリックと終わりは `*.notify` で返し、`ActionInvoked` と `NotificationClosed`（理由 1 は timeout、
  2 はクリックか閉じた、3 は `CloseNotification`）をセッションバスに流します。
- ほかに通知の daemon がいるデスクトップ（`xp.sh run` の外側など）では、何もしません。トレイの仲介と同じです。
  `proxy.lock` を押さえる proxy も `supervisor.pid` の supervisor もいないまま 30 秒たつと終了し、終わったセッションの
  通知の名前を残しません。

## セッション（`session/supervisor.c`）

- 起動の順: XP のログオン画面 → WM → tray → notify → fcitx5 → prefix の更新（`w4w stage`）→ proxy → XP のシェル。
  fcitx5 の前に、Ubuntu のログイン（im-config）が起動した IBus を止めます。fcitx5 が後で止めますが、それまで CPU を取り合い、
  fcitx5 は IBus が XIM の名前を手放すのを待ちます。
  デスクトップが出てから、急がないもの（Linux のアプリのスタートメニュー、ネットワーク ドライブの見張り、共有、
  マイ ネットワーク）を数秒ずつずらして起動します（以前の Python のプログラムは、Atom では 1 つ 1〜2 秒かかりました）。
- supervisor も、セッションの間ずっと動いている見張りも C のプログラムです（`session/*.c`、`bridge-wm/build.sh` が
  `.local/bridge` にビルドします）。supervisor は数 MB で、終わった子プロセスはすぐに回収します。Linux の通知（`notify.c`）、
  USB メモリ（`removable.c`）、マイ ネットワーク（`network-places.c`）、ネットワーク ドライブ
  （`netdrive-watch.c`）、Linux のアプリ（`linux-apps-watch.c`）、polkit のエージェント（`polkit-agent.c`）、
  logind のロックとスリープ（`logind-watch.c`）で、どれも数 MB です。いつでもすぐ出せるように待っているロック画面も
  C です（`greeter/xp-lock.c`。ログオン画面と同じ `greeter/welcome.c` で描きます）。ログオン画面、ロック画面、
  管理者のパスワードの画面、カーソルのテーマを作る道具も C です（`greeter/*.c`）。prefix の更新（`w4w stage` など
  シェルごとのもの）は Go の `w4w` で、セッションの中で動く Python はありません。
- シェルを通さない終了と再起動（電源ボタン、`reboot`、システムの更新）では、systemd が Wine のプロセスを一度に終わらせます。
  その前に、`logind-watch --shutdown` が logind に待ってもらい（最大 4 秒）、`session/end-programs.c` が Windows のプログラム全部に
  `WM_QUERYENDSESSION` と `WM_ENDSESSION` を同時に送って、付箋などに保存させます。保存を尋ねるプログラムがあっても、終了は止まりません。
- ログオフでは、logind のそのログイン セッションのほかのプロセス（スタートアップから起動した Linux のプログラムなど）も
  終わらせます（`session/logoff.c`。セッション自身の supervisor のときだけ）。
- 全画面のゲームが画面のモードを変えてタスクバーが一時的に消えても、10 秒までは待ちます（シェルを再起動しません）。
- タスクバーが出たら起動できたとみなします。XP のシェルや proxy が落ちたら、Wine を止めてやり直します。
  120 秒に 3 回失敗すると、XP の DLL を使わない別の prefix で、Wine 標準の explorer と xterm を起動します（復旧用）。
  このときは `WIN4WINE_EXTERNAL_SHELL` と `WIN4WINE_SHELL` を外し、パッチの変更が効かない素の Wine にします。
  Windows 7 で、セッションのロケールに合う表示言語（MUI）が prefix に無いとき（日本語のメディアの prefix で `en_US.UTF-8` など）は、
  起動の前にログに書き、復旧用の xterm の先頭に、理由と使えるロケールを出します。
- シェルからのログオフ・終了では、まず Wine の `wineboot` が、窓を出しているアプリに終わってよいかを尋ねます（パッチ `user32-wineboot-external-ask-before-session-end`）。
  保存の確認で「キャンセル」を選ぶと、セッションはそのまま続きます。全部が応じると要求をファイルに書き、supervisor がログオフの画面を出してセッションを終えます。
  終了・再起動では `session.json` の `shutdown_command`・`reboot_command` を実行します。
- 環境: Wine と Linux のアプリの `PATH` の先頭にセッションの Wine を置きます。日本語入力の変数（`XMODIFIERS` など）、
  字体の設定（`linux_font` の fontconfig）、DPI の設定（下の「DPI」）、カーソルのテーマも入れます。
  Wine のプログラムの変数（prefix、`WIN4WINE_EXTERNAL_SHELL` などの opt-in、`WINEDLLOVERRIDES`、ロケール）は
  `session/shells.c` が組み立て、supervisor と `win4wine-wine`（`session/wine.c`、`~/.local/bin` に入れます。すべてのユーザー用のインストールでは `/usr/local/bin` にも）が使います。
  `win4wine-wine` は、
  セッションの外から起動した Windows のプログラムもセッションと同じ見た目と動きにします（opt-in が無いと Wine の標準の
  見た目になります）。セッションの中では、環境を変えずに、そのシェルの `session.json` の
  Wine をフルパスで起動します。端末の profile が `PATH` を作り直すディストリビューション（Solus）では、`PATH` の先頭が別の Wine になるためです。
  シェルの Wine が別のインストール（`/opt/win4wine` かチェックアウト）の
  ものなら、そのインストールの `win4wine-wine` に渡します。
  `WIN4WINE_FOLDER_SHELL` はシェルの explorer の名前で、Wine の `explorer.exe`（`explorer C:\パス` など）が開くフォルダを
  シェルの窓に渡します（`explorer-external-folder-shell`。XP、ReactOS、Windows 7 のどのシェルでも）。`control` と `control printers` もシェルの
  コントロール パネルと「プリンタと FAX」を開きます（`control-external-shell-folders`。XP と ReactOS）。
- 周期的には起きません（起動中のタスクバーを待つ間だけ 1 秒ごとに確かめます）。ログは `~/.local/state/win4wine/` に書き、
  起動のたびに前回の分を `*.log.1` にします。Wine のログは既定ではエラーだけです（`WINEDEBUG=+timestamp,fixme-all`。
  セッションのすべての Windows のプログラムが受け継ぎます）。調べるときは `session.json` の `"debug"` で Wine のチャンネルを
  選びます（例: `"+timestamp,+seh,+loaddll"`）。

## Linux のアプリのスタートメニュー（`session/linux-apps.c`）

- XDG の `applications` の desktop entry を読み、表示するアプリごとに、prefix の共通の Programs にショートカットを置きます。
  名前には ` (Linux)` を付け、分類（Categories）から XP のフォルダ（アクセサリ、インターネットなど）に入れます。
- ショートカットの先は `linux-launch.exe`（`session/linux-launch.c`）で、`/usr/bin/env` 経由で Linux のプログラムを起動します。
  アイコンはアイコンテーマから .ico を作ります。
- 作ったものは `C:\xp\linux-apps\state.json` に記録し、消えたアプリの分だけを片付けます。セッション中は
  `session/linux-apps-watch.c` が inotify で見張り、パッケージの導入・削除のたびに `linux-apps.c` を起動し直します。

## win4wine の設定（`session/setup-window.c`、`w4w setup-tool`）

- 窓（`win4wine-settings.exe`）は `linux-apps.c` が `C:\xp\linux-apps` とスタートメニューに置きます。隣の `setup-tool`（シェルスクリプト）を通して
  `w4w setup-tool`（`w4w/internal/setuptool`）に尋ねます。やり取りは `linuxhelper.h` の依頼ファイルです。
- 更新とシェルの追加は、窓から切り離したジョブ（`setup-tool job`）が、導入済みのシェルごとに `scripts/setup.sh` を実行して行います。
  状態は `.local/setup-tool/` の `job.json`、`job.log`、動いている間の印は `job.lock` のロックです。
- root の操作は `win4wine-setup-root broker`（`session/setup-root.c`）を pkexec で一度だけ起動し、`setup.sh` の `sudo` をその
  クライアントに差し替えてソケットで渡します。パスワードは一度で済みます。
- シェルの切り替えは、AccountsService（無ければ `~/.dmrc`）のセッションと、`win4wine-setup-root login-screen` によるログイン画面の変更です。
  LightDM は設定を起動時にしか読まないので、`greeter-session` は固定の `win4wine-greeter` にし、その desktop ファイルの中身を替えます。
  v0.20 までは `greeter-session` がシェルごとの名前（`xp-greeter` など）でした。その頃に起動したままの LightDM のために、
  インストール済みのシェルごとの desktop ファイルにも同じ中身を書きます。
  ログイン画面は、始めるセッションを `/etc/win4wine/login-session` で知ります。
  依頼の `display=x11|wayland` は画面の方式です。無ければ、今のセッションと同じ方式にします（そのシェルに Wayland のセッションがあるとき）。
  窓は、`status` の答えの `current`、`display`（今の方式）、`wayland`（Wayland のセッションがあるシェル。シェルごとに 1 行）で選べるものを決めます。
  切り替え先のシェルのログイン画面が入っていない（シェルごとの desktop ファイルが無い）ときは、`login-session` だけを書いて終了コード 3 で終わり、
  `setup-tool` は答えの `notice` で、窓はメッセージで知らせます。ファイルのコピーは、パスワードなしのこの操作ではしません。
- 更新とシェルの追加は、win4wine の LightDM の設定（`95-xp-greeter.conf`）があれば `setup.sh` に `--greeter-keep` を渡します。
  導入済みのシェルすべてのログイン画面のファイルが入り、表示する画面と既定のセッションは変わりません（`greeter/install.sh --keep`）。
- すべてのユーザー用の XP（`/opt/win4wine`）では、`.local/session.json` の `checkout` が自分のものなら、そのチェックアウトを更新します。ほかのユーザーには答えの `managed` で、誰が更新するかを表示します。
  ほかのシェルのセッション中で `/opt` へコピーできなかったときは、`setup.sh` が `.local/setup-tool/all-users-waits` を残し、窓がもう一度の更新を求めます。
- `supervisor.c` は、デスクトップが出て 60 秒後と、その後 1 時間ごとに `setup-tool daily` を起動します（問い合わせは 1 日 1 回）。
  ログオフのときに `job.lock` が使われていれば、ログオフの画面に「更新しています」と出して待ちます。

## Windows の設定画面で Linux を設定する（`session/settings.c`）

- シェルの設定は、できるだけ Windows 自身の設定画面で行います。XP のシェルでは、利用者の XP のメディアから
  取り出した本物のコントロール パネルの項目を使い（`w4w extract` の `settings`、`w4w extras`）、
  その変更を Wine が Linux に渡します。Windows の API で受けるので、ReactOS と Windows 7 のシェルの設定画面にも効きます。
- 日付と時刻（XP の timedate.cpl）: 時刻（`SetLocalTime` など）とタイムゾーン（`SetTimeZoneInformation`、
  `SetDynamicTimeZoneInformation`）の変更を、Wine（パッチ `dlls-date-time-to-linux`）が `WIN4WINE_SETTINGS` の `session/settings.c` に渡し、
  systemd-timedated が変えます。管理者のパスワードは polkit がセッションのエージェント（XP の見た目の画面）で聞きます。
  Windows のタイムゾーンの名前から Linux の名前へは、Unicode CLDR の表（`session/windows-zones.h`）で変えます。
  動いている Windows のプログラムも、`/etc/localtime` の変化に気づいて新しいタイムゾーンで時刻を出します。
- タイムゾーンの一覧の名前は、Wine の英語の名前を prefix の言語の名前に書き換えます（`prefix/tz-names.c`）。
  XP の画面は、今のタイムゾーンをその名前で探すためです。地図の地域（MapID）は利用者の XP の HIVESFT.INF から入れ、
  XP に無いタイムゾーンには、UTC との差が同じ XP のタイムゾーンのものを使います。
- マウスとキーボード（XP の main.cpl。「ハードウェア」タブのために XP の devmgr.dll も）: ポインタの速さ、
  「ポインタの精度を高める」、左右のボタンの入れ替え、キーのリピートの待ち時間と間隔を、Wine（パッチ `dlls-mouse-keyboard-to-linux`）が設定の補助に
  渡します（変わった値だけ。キーのリピートは 2 つ一緒に）。X では libinput のプロパティ（xinput）と xset、Wayland では labwc の rc.xml を書き換えて SIGHUP します。
  Linux のアプリにも同じく効きます。ログオンのときは、prefix のレジストリの値を同じように当てます。
  X で後からつないだデバイスには、セッション（`session/supervisor.c`、XInput 2 の HierarchyChanged）が、最後に当てた値
  （`$XDG_RUNTIME_DIR/win4wine-input-UID.last`）を `settings input-again` で当て直します。Wayland では labwc が rc.xml から当てます。
  「スクロール」タブ（スクロールの向きと、タップでのクリック）は win4wine が足したものです。`linuxscroll.dll`（`xp-explorer/helpers/linuxscroll.c`。Windows 7 は
  64 ビットの `linuxscroll64.dll`）を `Controls Folder\Mouse\shellex\PropertySheetHandlers` に登録し、シェル自身の main.cpl が
  ページを読み込みます（XP は `w4w extras`、ほかは `session/shell-verbs.c`。ReactOS はパッチ `shell32-reactos-applets-com` も要ります）。
  値は `HKCU\Software\win4wine\Input` の `NaturalScrollTouchpad` と `NaturalScrollMouse`（DWORD）で、変えたものだけを書きます。
  値の無い種類には触らないので、xorg.conf.d などの設定が残ります。`settings scroll` が、X では `libinput Natural Scrolling Enabled`、
  Wayland では rc.xml の `touchpad` と `non-touch` のカテゴリに書きます。labwc は 1 つのデバイスに 1 つのカテゴリしか使わないので、
  速さと左右の入れ替えも同じカテゴリに写します。タップのできるデバイスをタッチパッドとみなします。
  「タップでクリックする」は同じキーの `TapToClick`（DWORD）で、X では `libinput Tapping Enabled`、Wayland では rc.xml の `touchpad` の `tap` に
  書きます。値が無いときは有効です（labwc の既定は有効。libinput の既定は無効なので、X ではログオンのときと `input-again` で有効にします）。
  X で synaptics ドライバーを使うタッチパッドは、libinput のプロパティが無いので対象外です。
  X では、「マウス」を開くときに `linuxscroll.dll` が、Linux の側の今の速さ、精度、左右の入れ替えも `settings scroll-status` で読み、
  Windows の値をそれに合わせます（レジストリには書きません）。デバイスごとに違う値は合わせません。XP と
  Windows 7 のつまみは 11 段階なので、間の値は近い段階で表し、libinput の値はそのままにします。
  「ポインタ」タブのデザインは XP の ACCESSOR.INF の「マウス ポインタ」の部品（配色とカーソルのファイル）で、選ぶと
  起動中のプログラムのポインタもすぐ変わります（パッチ `user32-win7-pointer-scheme`。Windows 7 と Windows 2000 も同じ。ReactOS は ReactOS の
  ただ 1 つの配色「ReactOS Default」で、「参照」で選んだカーソルが同じく効きます）。
  「ハードウェア」タブには Linux のマウスとキーボード（`/proc/bus/input/devices`）が、Windows と同じハードウェア ID の
  デバイスとして出ます（パッチ `setupapi-input-devices`。PS/2 なら「PS/2 互換マウス」、USB なら「HID 準拠マウス」）。ドライバの名前や日付は
  シェル自身の msmouse.inf・keyboard.inf・input.inf から読みます（prefix は `C:\windows\inf\win4wine` に置き、Wine 自身の
  ドライバの検索には入れません）。クラスのアイコンはシェル自身の setupapi.dll のもの（XP は `C:\xp\res`、ReactOS は
  `C:\reactos\res`、Windows 7 は `C:\w7\res`）です。ReactOS と Windows 7 のシェルでも同じです。実機との違い: デバイスは
  無効にできず（「無効」は灰色）、「ドライバの更新」と「ロール バック」で替えられるドライバはありません。「削除」は XP と
  ReactOS では消しても Linux のデバイスから作り直され、Windows 7 ではクラス インストーラーが断ります。「デジタル署名者」は
  「デジタル署名されていません」、「ドライバの詳細」は「ドライバ ファイルが必要でないか…」と出て、「リソース」は出ません。
  Windows 7 では Wine のセッションが昇格済みの扱いなので、「設定の変更」のボタンは無く、更新と削除のボタンが初めから押せます。
- 電源オプション（XP の powercfg.cpl と batmeter.dll）: 電源設定は XP と同じくレジストリに置き（パッチ `dlls-power-options-to-linux`。最初の電源設定は
  利用者の HIVEDEF.INF と HIVESFT.INF から入れます）、選んだ電源設定の「モニタの電源を切る」と「システム スタンバイ」を
  セッション（`session/screen.c`）が idle-watch に渡します。モニタは X の DPMS が消し、スタンバイは `systemctl suspend`
  （休止状態は `hibernate`）で、logind がその前に画面をロックさせます。電池で動いているときは「バッテリ使用」の値を使います
  （電源設定を変えたときと、充電器を抜き差ししたとき〔カーネルの uevent〕に判断します）。電源設定が無ければ、`session.json` の `dpms` のままでスタンバイにしません。
  スタンバイと休止状態は、Linux ができるとき（`/sys/power/state`、休止状態はスワップも）だけ画面に出ます。
  XP の「コンピュータの電源を切る」のスタンバイも logind に頼みます。
- サウンドとオーディオ デバイス（XP の mmsys.cpl と mmdriver.inf）とボリューム コントロール（XP の sndvol32.exe）:
  Wine は PulseAudio（PipeWire の pipewire-pulse でも）で音を出し、デバイスの音量（`IAudioEndpointVolume`）を PulseAudio の
  シンクとソースの音量・ミュートにします（パッチ `dlls-sound-volume-to-linux`）。XP と ReactOS のシェルでは、winmm のミキサーのマスターもその音量で、
  ほかで変えたときは画面のつまみも動きます。「タスクバーに音量アイコンを配置する」は、XP と同じく `SystemTray_Main` の窓
  （xptray.exe）への知らせと `systray.exe 4`（`xp-explorer/helpers/systray.c`）でアイコンを出し入れし、HKCU の
  `Applets\SysTray` の `Services` に残します。音量アイコンのダブルクリックと「オーディオ プロパティの調整」は、XP の
  ボリューム コントロールとサウンドとオーディオ デバイスを開きます（電源アイコンの「電源プロパティの調整」も XP の電源オプション）。
- 画面のプロパティ（XP の desk.cpl と themeui.dll）は、デスクトップ、コントロール パネル、「ファイル名を指定して実行」の
  `desk.cpl` のどれから開いても `C:\windows\rundll32.exe` で動き、隣の XP の Common Controls 6 を使います（.cpl の
  「開く」の登録は `w4w extras`。system32 の rundll32 では XP の Common Controls 5 になり、XP には無い Windows 95 風の
  「設定」のページが増えました）。プロパティ シートの枠は、呼び出し側のコンテキストによらず Common Controls 6 のものです（パッチ `comctl32-propsheet-frame-own-context`）。
- 画面のプロパティの「設定」: 解像度は Wine が XRandR でそのまま変え、XP と同じく
  「この設定を保存しますか?」で戻せます。残した解像度（`CDS_UPDATEREGISTRY`）は、Wine（パッチ `dlls-screen-resolution-to-linux`）が設定の補助に知らせ、
  補助が X の出力のモード・リフレッシュレート・位置をセッションの状態のディレクトリの `displays.json` に記録します。
  次のログオンでは、ようこそ画面の前にセッションがそれを `xrandr` で当て直します（XP が保存したモードで起動するのと同じです）。
  その前にセッションは出力をプローブします。ログオンで X サーバーがリセットされると、出力の EDID のプロパティはプローブまで無く、
  プローブしない Wine はモニターを EDID の無いもの（Default_Monitor）として数えていました。
  記録には出力の向き（`xrandr --rotate`）も入ります。Windows 7 の「画面の解像度」の「向き」は Wine が CRTC の回転として当て
  （パッチ `win32u-external-turned-monitors`）、XP、Windows 2000、ReactOS の画面のプロパティには向きが無いので、Linux 側で回した向きをログオフのときに記録します
  （`settings display-logoff`。モードは残した解像度のまま）。今つながっていない出力の記録は、次につながるときのために残します。
  つながっていない出力や、そのモードが無くなった出力はそのままです。記録の無い出力（初めてつないだモニター）は、X サーバーが
  ほかの出力と同じモードで複製しています。記録のモードを当てて大きさが違ってしまうときは、右に並べて拡張します（一部だけが
  重なる状態は Windows にはありません）。画面を小さくしてから戻しても、XP のデスクトップが
  画面いっぱいに戻るよう、モードが変わったらそれまでの作業領域を捨てます（Windows と同じ）。
  セッション中のモニターの抜き差し（X11）は、supervisor が RandR の通知で受けて、1 秒落ち着いてから
  `settings display-hotplug` を呼びます。つないだモニターは点けて、抜く前の配置、`displays.json` の記録、ほかのモニターの右、の順で
  最初に当てはまる場所に置きます（X サーバーは知らせるだけで、点けません）。抜いたモニターは消し、残りを左上に詰め、主モニターが
  無くなれば残ったものを主モニターにします。最後の 1 台は消しません。抜く前の配置は IPC の `displays-before.json` にあります。
  抜いたモニターの上の窓は、Windows と同じく残ったモニターへ移ります（Wine の窓はパッチ `win32u-external-unplugged-monitor-windows`、Linux の窓は bridge-wm）。
  Linux の窓の最大化と最初の配置は、その窓のあるモニターの作業領域に合わせます。最大化した窓の枠の外側は、隣のモニターには
  見せません（パッチ `win32u-external-maximized-on-one-monitor`。Vista 以降の Windows と同じ）。
  `xrandr` や Linux の画面の設定、モニタの抜き差しで変わったときも、Windows と同じくすべての窓に知らせ（パッチ `win32u-external-display-change-broadcast`）、
  シェルのタスクバーとデスクトップがついていきます。そのモードは保存された設定にもなり、ゲームが画面を戻すときもそこへ戻ります
  （パッチ `win32u-external-host-modes-saved`）。モニターが 2 台以上なら、Windows と同じくモニターごとにその大きさに合わせた
  壁紙を描き（並べて表示はモニターをまたいで続きます）、出力を並べ替えても窓はそれぞれのモニターに残ります（パッチ `dlls-external-multi-monitor-desktop`）。
  bridge-wm はモニターごとの作業領域を `_GTK_WORKAREAS_D0` に出し、タスクバーは自分のモニターの作業領域だけを狭めます
  （`_NET_WORKAREA` は画面全体で 1 つなので、主モニターのタスクバーの高さが隣の低いモニターの下も削っていました）。
  「詳細設定」の DPI は、XP と同じく HKLM（ハードウェア プロファイル）の `LogPixels` に入り、次のログオンから効きます
  （「今すぐ再起動しますか?」の「はい」は Linux を再起動します。ログオフし直すだけでも効きます）。一覧は
  `C:\windows\inf\font.inf` の `[Font Sizes]` から作られるので、`w4w extras` が XP の font.inf と layout.inf
  （`w4w extract` が取り出します）を置きます。XP と Windows 2000 のシェルでは、Wine も Windows と同じく HKLM の値を
  先に読みます（パッチ `win32u-external-xp-dpi`）。「大きいフォント」にすると、font.inf が前の値を消して（`setupapi-addreg-view-flags`）、その大きさのビットマップ
  フォント（8514*.fon など。取り出しで Fonts に入っています）とシステムのフォントを設定し、ファイルが既にあれば Windows と
  同じく「既存のファイルを使いますか?」と聞きます（`setupapi-win2k-disk-prompts`）。それより前の取り出しには、ファイルを持たない win4wine 自身の
  font.inf を置き、利用者ごとの値（HKCU）だけを消します。`w4w display --dpi` は HKCU と HKLM の両方に書きます。ウィンドウの寸法は
  Windows と同じく設定したときの DPI の twip で持つので、DPI を変えた後のタイトル バーやメニューの高さ、フォント、
  ストック フォントは、96 と 120 DPI で XP と Windows 2000 の実機と同じになります。
- システムのプロパティ（XP の sysdm.cpl と、「コンピュータ名」タブの netid.dll。Windows 7 の同じタブも、windows7.md）: 「変更」で決めたコンピュータ名は、Wine（パッチ `dlls-computer-name-to-linux`）の `SetComputerNameExW` が設定の補助に渡し、systemd-hostnamed が Linux のホスト名にします（管理者のパスワードは polkit が聞きます）。XP と同じく、新しい名前は再起動（ログオフし直す）までタブに「変更は再起動後に有効」と出ます。Linux が受け付けない名前（`_` など）は「コンピューター名が正しくありません」になります。新しい名前を引けるよう、`scripts/setup.sh` は libnss-myhostname を入れます（無いと sudo が「unable to resolve host」と言います）。「コンピュータの説明」は Linux の pretty host name（`/etc/machine-info`）です。ワークグループは XP と同じく WORKGROUP から始まり、変えると prefix のレジストリに残ります。タブと「変更」が XP と同じく使えるよう、Wine は Workstation サービスを動かし、TCP/IP をアダプタに結び付けた形にします。
- XP のネットワーク接続（XP の netshell.dll と netcfgx.dll。SP3 の 802.1X と無線の DLL も）: XP の本物の「ネットワーク接続」フォルダを開きます（「ファイル名を指定して実行」の `ncpa.cpl` からも）。接続の一覧は、セッションで Wine の setupapi（パッチ `setupapi-reactos-network-adapters`、`setupapi-win7-network-components`、`setupapi-xp-network-adapters`）が Linux の Ethernet と無線のインターフェイスから作るネットワーク アダプタのデバイスで、名前は XP と同じ「ローカル エリア接続」に番号です。接続を数えて状態を答えるのは、XP では「Network Connections」サービスにある Wine の netman.dll で、prefix はそのクラスをプロセスの中に登録します（パッチ `combase-local-server-in-process`、`netman-win7-connections`、`netman-xp-connections`）。netman は XP のサービスと同じ知らせ（XP で測った順番）をフォルダと通知領域に送るので、ケーブルの抜き差し、アドレスの変化、名前の変更、「無効にする」「有効にする」がその場で映ります。「無効にする」「有効にする」は Linux のインターフェイスをNetworkManager で切断・接続します（設定の補助の `settings device`）。「状態」の画面は継続時間、速度、送受信のバイト数をndis.sys から読みます（パッチ `ndis-xp-connection-statistics`、`nsiproxy-link-speed`）。「プロパティ」は XP のコンポーネント（`w4w xp-network` が XP のネットワークの INF から作ります）と XP の「インターネット プロトコル (TCP/IP) のプロパティ」で、TCP/IP の設定は Windows と同じく`Tcpip\Parameters\Interfaces\{GUID}` から NetworkManager のプロファイルに渡ります（IP アドレスの自動取得か手動のアドレス・サブネット マスク・デフォルト ゲートウェイ、DNS サーバー、この接続の DNS サフィックス、メトリック）。XP の TCP/IP は、TCP/IP のドライバ（Tcpip サービス）が動いていないときや DNS Client サービス（Dnscache）が無いときは、新しいアドレスを「再起動する必要があります」で済ませるので、Wine は何もしない TCP/IP のドライバ（パッチ `tcpip-driver`）と DNS Client サービス（パッチ `dnsrslvr-dns-client-service`）を、今ある winedevice と svchost の中で動かし、DHCP への知らせに成功を返します（パッチ `dhcpcsvc-notify-config-change`）。管理者のパスワードは、システムの決まりのとおり polkit が聞きます。「接続時に通知領域にインジケータを表示する」と「接続が限られているか利用不可能な場合に通知する」は接続のキーに残り、通知領域の接続のアイコンと「状態」の画面は XP の explorer が読む netshell.dll のもの（`ShellServiceObjectDelayLoad`）です。ファイルは `w4w extract` の tray と connections のまとまり（wzcsapi.dll は SP3.CAB の中）、登録は `w4w extras` です。「修復」は XP と同じ順で、DHCP のリースの取り直し（NetworkManager でデバイスを接続し直す。パッチ `dhcpcsvc-repair-renew`）、ARP キャッシュの消去（root の補助 `win4wine-network`（`session/network-root.c`）を polkit が管理者のパスワードの後に動かします。`account-setup`（`session/account-setup.c`）が入れます。パッチ `iphlpapi-flush-ip-net-table`）、NetBT の消去（Wine は NetBIOS の名前を持たないので、することはありません。パッチ `ndis-netbt-devices`）をします。「新しい接続を作成する」（ダイヤルアップ、VPN、PPPoE のリモート アクセスの接続）はLinux につながるものが無いので、XP 自身のポリシー（`NC_NewConnectionWizard`）で出しません。通知領域の補助の「ネットワーク接続を開く」とスタート メニューもこのフォルダを開きます（ファイルが無い古い取り出しでは、前のとおり補助の窓と `xp-explorer/helpers/netprops.c` のプロパティを出します）。
- 日付と時刻の「インターネット時刻」（XP、ReactOS、Windows 7）: Wine（パッチ `w32time-linux-ntp-service`）の Windows Time サービス（W32Time。
  w32time.dll）が Linux の NTP クライアントの代わりをします。ログオンのたびに、設定の補助（`settings ntp-status`）で
  systemd-timedated が同期しているか、systemd-timesyncd のサーバー、前回の同期と同期の間隔を読み、レジストリ（`W32Time\Parameters`
  の `Type` と `NtpServer`、`DateTime\Servers` で選ばれているサーバー）に写すので、タブには Linux のサーバーと前回・次回の
  同期が出ます。「自動的に同期する」のオン・オフは Linux の NTP のオン・オフになり（`settings ntp`。管理者のパスワードは
  polkit が聞きます）、「今すぐ更新」は systemd-timesyncd を再起動して同期させます（`settings ntp-sync`）。XP と
  Windows 7 の画面はサービスに知らせ（設定の変更、オフでサービスを止め、オンで始める）、ReactOS の画面はレジストリに書くだけなので、
  サービスはレジストリも見張ります。その間に Linux 側で変えたときは、次の起動で Linux の設定が勝ちます。別のサーバーを選んでも
  Linux には渡さず、Linux のサーバーに戻ります（systemd-timesyncd のサーバーは設定ファイルにしかありません）。
  同期がオンのまま「日付と時刻の変更」で時刻を変えると、Linux（systemd-timedated）は同期が時刻を戻してしまうので断ります。
  そこで設定の補助（`settings time`）は先に Linux の同期を切ってから時刻を設定し（時刻が設定できなかったときは同期を戻します）、
  Wine（パッチ `ntdll-time-set-turns-sync-off`）がサービスの `Type` を NoSync にするので、「インターネット時刻」は次に開いたときから同期がオフと出ます。
  polkit は同期のオフと時刻の設定で 2 回パスワードを聞きます（別の操作のため）。
- 電源オプション（Windows 7 の powercfg.cpl の詳細設定）: 電源プランは Windows 7 と同じくレジストリの `Control\Power` に
  あり（パッチ `powrprof-power-plans`）、`session/screen.c` は Windows 7 のセッションでは XP の電源設定の代わりに使用中のプランの
  「ディスプレイの電源を切る」を DPMS に、「スリープ」（無ければ「休止状態」）を logind のスリープ・休止状態にします
  （電源と電池のどちらの値かは XP と同じく今の電源で決めます）。prefix の system.reg を見張るので、変えると 30 秒ほどで効きます。
  idle-watch はスクリーン セーバーの待ち時間も XP と同じく見ます。
- ReactOS のシェル: ReactOS の ISO（GPL）の設定画面を使います（`w4w extract-reactos` の `settings`。日付と時刻、
  マウスとキーボード、電源オプション、サウンドとオーディオ デバイスとボリューム コントロール、画面、システム）。上の Wine の変更が
  そのまま効きます。管理者のパスワードの画面は ReactOS の見た目です（`greeter/permission-classic.c`。ReactOS の
  credui.dll の絵と Tahoma）。電源設定の初めの値は ReactOS の registry.inf から prefix の言語で入れます（ReactOS に訳の
  無い名前は英語です。`w4w reactos`）。ReactOS のボリューム コントロールは「オプション」の「プロパティ」で選ぶまで
  何も出さないので、XP と同じくマスターの音量を出すようにしておきます。タスクバーの音量と電源のアイコンは ReactOS の
  stobject.dll で（パッチ `dlls-reactos-tray-icons`）、クリックで音量のつまみ、ダブルクリックでボリューム コントロールと電源オプションが開き、
  サウンドの「タスクバーに音量アイコンを配置する」で出し入れできます。ReactOS のシステムのプロパティは、コンピュータ名を
  `NV Hostname` から、説明をレジストリの `srvcomment` から読み書きするので、Wine（パッチ `dlls-reactos-computer-name-to-linux`）はその値を Linux の
  ホスト名と pretty host name に合わせます。画面の「設定」の解像度は、ReactOS と同じく今と同じリフレッシュレートの
  モードだけが出ます。
- ReactOS のシェルのネットワーク接続（ReactOS の netshell.dll、netcfgx.dll、ncpa.cpl）: Wine にはネットワーク アダプタの
  デバイスが無いので、ReactOS のセッションでは Wine の setupapi（パッチ `setupapi-reactos-network-adapters`）が、アダプタのクラスを数えるときに、Linux の
  Ethernet と無線のインターフェイスのデバイスと接続のキーを、Windows のクラス インストーラと同じ形でレジストリに書きます
  （設定の補助の `settings adapters` が、インターフェイスの番号、名前、udev の型名、NetworkManager のプロファイルと
  その IPv4 の設定を出します）。接続の名前は ReactOS と同じ「Network Connection」に番号です。状態の画面（速度と
  送受信のバイト数）も ReactOS のものです。TCP/IP の設定は Windows と同じく
  `Tcpip\Parameters\Interfaces\{GUID}` に置き、ReactOS の「インターネット プロトコル (TCP/IP) のプロパティ」が書き換えると、
  Wine がそれを見て（1 秒待ってから）そのプロファイルに `settings ipv4-set` で渡します（自動取得か手動のアドレス・マスク・
  ゲートウェイ、DNS サーバー、この接続の DNS サフィックス、メトリック）。自動取得かどうかは GetAdaptersInfo がこの設定から
  答えます（パッチ `iphlpapi-dhcp-enabled-from-tcpip-parameters`）。prefix（`w4w reactos`）は、ReactOS の explorer に ReactOS の netcfgx.dll を使わせ、
  TCP/IP の画面のクラスと TCP/IP の項目（名前は nettcpip.inf から）、ReactOS の導入が書く `SearchList`（無いと ReactOS の
  TCP/IP の画面が保存で落ちます）を入れます。コントロール パネルの「Network Connections」から開きます。
- まだ Linux につないでいないもの: ReactOS のネットワーク接続の「無効にする」「修復」「構成」、プロファイルの無いインターフェイス（変更は渡しません）、つないだ後に増えたインターフェイスの TCP/IP の項目のチェック、「インターネット時刻」で選んだサーバー、電源オプションの「電源ボタンを押したとき」と
  「スタンバイから回復するときにパスワードの入力を求める」（スタンバイから戻るとセッションの `lock_on_suspend` のとおりロックします）、
  「休止状態」の「スタンバイの後で休止状態にする」時間、Wayland のセッションの電源設定（Wayland では idle-watch が動きません）、
  サウンドの「録音」と「MIDI」の既定のデバイスの選択、「スピーカーの設定」、ボリューム コントロールのバランス（Linux の音量の
  左右の比はそのまま残します）、Wayland のセッションの解像度（Wine はモードを真似るだけで出力は変わらず、記録もしません。
  `session.json` の `outputs` で決めます）、画面の「詳細設定」の「アダプタ」と「モニタ」のタブ（リフレッシュレートの選択）、システムのプロパティのワークグループ（Samba の`workgroup` には渡しません）、「ハードウェア プロファイル」（レジストリが壊れていると出ます）、「ドライバの署名」と「Windows Update」（何も開きません）、「デバイス マネージャ」（XP の mmc.exe がありません）、「起動と回復」（boot.ini が無いので、XP の画面は灰色のままです）、ネットワーク接続のプロパティの項目のチェック、「インストール」、「削除」、「構成」、XP のネットワーク接続の「ホーム/小規模オフィスのネットワークをセットアップする」「Windows ファイアウォールの設定を変更する」「ネットワークのトラブルシューティング」（XP の hnetwiz.dll、firewall.cpl、ヘルプとサポート センターがありません）、TCP/IP の「代替の構成」「WINS」「オプション」と、DNS のすべての接続に効く設定（サフィックスの検索、DNS への登録）、ワイヤレスの接続の「ワイヤレス ネットワーク」タブ、IPv6、Wayland のセッションのホスト名（同じく変わりますが、まだ確かめていません）。

## LunaticOS から入った機能

[LunaticOS](https://github.com/chrisnew/LunaticOS) で作られ、取り込んだものです。パッチの説明やコメントにある「the bench」は
LunaticOS の開発用の Docker の環境、「the EeePC」は LunaticOS の作者が測った実機（Atom N550）のことです。

### USB メモリとディスク イメージ

- `session/removable.c` が D-Bus で UDisks2 の変化を見て、USB メモリとメモリーカードを UDisks2 でマウントします
  （`/media/利用者/ラベル`。Linux のプログラムからも見えます）。Wine の mountmgr.sys は UDisks2 に従い、`wine/patches/storage` のパッチ（`mountmgr-udisks2-signals-only` から `mountmgr-free-removed-letters` までの 6 本）で
  1 つのドライブ文字の「リムーバブル ディスク」にし、取り出しでアンマウントと電源の切断をし、外したドライブの文字を空けます。
- XP のシェルでは、接続の音とバルーン、「ハードウェアの安全な取り外し」を `xptray.exe` が、自動再生を `autoplay.exe` が
  XP のファイルの文字とテンプレートで出します（XP では Shell Hardware Detection サービスがしていたこと）。
  Windows 2000 のシェルでは `autoplay.exe --watch` が常駐し、届いた CD とディスク イメージの AutoRun だけを実行します
  （Windows 2000 にはダイアログがありません）。
  「ハードウェアの安全な取り外し」は USB メモリとディスク イメージだけを出し（コンピュータ自身の CD ドライブは出しません。`mountmgr-disc-image-bus-type`）、
  取り外しの前に、そのドライブを表示しているフォルダの窓を閉じます（XP と同じ。窓の変更通知がフォルダを開いたままにし、
  アンマウントできませんでした）。
  LUKS で暗号化した USB メモリは `xptray.exe --unlock`（msgina の「コンピュータのロックの解除」のテンプレート）でパスワードを聞き、
  パスワードはパイプと D-Bus だけを通って UDisks2 の Unlock に渡ります。
- .iso の「マウント」は `linux-launch.exe --mount-iso` が `iso-mount`（`session/iso-mount.c`）を起動し、UDisks2 でループデバイスに
  読み取り専用でつなぎます。mountmgr.sys が CD ドライブにし、`mountmgr-eject-disc-images` で「取り出し」がアンマウントになります（ReactOS のシェルの
  「取り出し」はドライブ `\\.\E:` を開くので、`ntdll-mountmgr-drive-device-eject` でその名前も mountmgr.sys のデバイスに届きます）。

### ネットワーク

- .desktop ファイルの「開く」は `linux-launch.exe --desktop` が、隣の `desktop-entry`（`linux-apps --open` を呼ぶスクリプト）で起動します。
  実行の許可が付いておらず、アプリの置き場所（XDG の `applications`）にも無いファイルは、実行する内容を見せて確かめてから起動します
  （Web から来たファイルは何でも実行できるため）。`Type=Link` は `xdg-open` で開きます。
- 「ファイル名を指定して実行」の Linux のコマンド: `linuxrun.dll`（`xp-explorer/helpers/linuxrun.c`。Windows 7 は `linuxrun64.dll`）を
  `ShellExecuteHooks` に登録します（XP は `w4w extras`、ほかは `session/shell-verbs.c`。Windows 7 では、ポリシー `EnableShellExecuteHooks` も要ります）。
  同じクラスが XP のテンプレートにもあり、シェルを替えると登録が消えることがあるので、`w4w shared` は切り替えのたびに登録済みの印（`shell-verbs.json`）を消し、次のセッションが登録し直します。
  Windows に無い名前だけを `linux-launch.exe --run` に渡し、隣の `run-command`（`linux-apps --run` を呼ぶスクリプト）が探して起動します。
  `linux-launch.exe` が 3 で終わると「無かった」で、シェルがいつものエラーを出します。シェル以外のプロセスでは何もしません。
- 端末が xterm のとき: xterm の初期設定のフォントには日本語が無いので、セッションは `XAPPLRESDIR` で `session/app-defaults` の既定値（`Monospace:lang=en`）を渡します。
  `~/.Xresources` の設定のほうが優先されます。`XAPPLRESDIR`・`XUSERFILESEARCHPATH` か `~/XTerm`・`~/UXTerm` があるときは渡しません。
- マイ ネットワーク: `session/network-places.c` が Avahi の mDNS/DNS-SD と UPnP の SSDP を見て、変化があると
  `.local/bridge/network-shortcuts --write`（`session/network-shortcuts.c`）を起動し、Web ページ、プリンタ、SSH、共有のあるコンピュータのショートカットを置かせます
  （常駐するのは C の方だけです）。ネットワークから来る名前とアドレスは信用せず、プライベートのアドレスだけを使います。
- ネットワーク ドライブ: Wine の mpr.dll（`ntdll-network-drives-no-stat`、`mpr-persistent-connections`、`mpr-external-connect-dialogs`、`credui-credential-control`、`mpr-network-browsing`）が、ネットワーク プロバイダー `linuxnp.dll`
  （`xp-explorer/helpers/linuxnp.c`）に接続を渡し、`smb-connect`（`session/smb-connect.c`）が gvfs で SMB の共有をマウントします
  （`dosdevices/unc` へのリンク）。パスワードは利用者の実行時ディレクトリのファイルで受け渡し、読んだらすぐ消します。
  `session/netdrive-watch.c` は、相手のコンピュータが応答しない間、そのドライブのリンクを外します（`ntdll-network-drives-no-stat` と合わせて、
  ほかのドライブが待たされないようにします）。
- 共有: XP の「共有」タブ（ntshrui.dll）は netapi32（`netapi32-local-shares`、`hnetcfg-no-firewall-services`、`advapi32-effective-rights`）を通して `linuxshare.dll` に共有を頼み、
  `smb-share`（`session/smb-share.c`）が Samba の usershare を作ります。Samba は共有があるときだけ動かします。

### アクセス権とユーザー アカウント

- Wine は DACL を拡張属性 `user.wine.dacl` に残します（`server-external-stored-dacl`）。XP のセッションでは `advapi32-inheritance-source` から `advapi32-external-inherit-walk` までの 8 本（`wine/patches/network`、`series` の順）で、XP のアクセス権を Linux の
  POSIX ACL とモードに反映し、Linux の権限から XP の DACL を作ります（試験用に、`tests/lib/posix_acl.py` と `tests/lib/wine_dacl.py` が
  同じ形式を Python で読み書きします）。ホームフォルダはほかの人に開きません（`server-external-home-closed`）。
- XP の「ユーザー アカウント」（netplwiz.dll）は netapi32（`ntdll-run-encoding`、`netapi32-local-accounts`、`advapi32-local-account-names`、`control-external-userpasswords2`）を通して `linuxaccounts.dll` にアカウントを頼み、
  `account`（`session/account.c`）が polkit（`pkexec`）で root の補助プログラム（`session/account-root.c` の `win4wine-account` のコピー）を動かして、
  Linux と Samba のアカウントを変えます。Windows 7 の「ユーザー アカウント」（usercpl.dll）も同じプロバイダーの 64bit 版
  （`C:\w7\bin`）を使い、Wine の `oleaut32-expand-typelib-path`、`netapi32-win7-user-accounts` から `winbio-no-units` までの 7 本（`wine/patches/win7-control-panel`。一覧、パスワードの確認と変更、shacct.dll の SAM、昇格のモニカー、削除）を通ります
  （windows7.md）。
- コントロール パネルの「ユーザー アカウント」は、利用者の XP から取り出した nusrmgr.cpl（HTML アプリケーション）です。XP の
  mshta.exe が Internet Explorer 6 のエンジンで開きます（システム フォルダの `mshta.exe` は、それを起動する
  `xp-explorer/helpers/mshta.c`）。ページのスクリプトが使う Shell.Users、Shell.User、Shell.LocalMachine は、XP の shgina.dll の
  代わりに `useraccounts.dll`（`xp-explorer/helpers/useraccounts.c`）が Linux のユーザーで答えます。nusrmgr.cpl には手を加えません。`w4w extras`
  （`w4w/internal/extras/useraccounts.go`）は、ここにないもの（保存したネットワーク パスワード、パスワード リセット ディスク、
  パスワードのヒント、暗号化したファイルの警告）を、Internet Explorer のユーザー スタイル シートの設定
  （`Internet Explorer\Styles`、`C:\xp\useraccounts.css`）で隠します。Guest は、`useraccounts.dll` が有効かどうかを答えないので出ません。
  nusrmgr.cpl を取り出していないときは、自前の小さなもの（`xp-explorer/helpers/linuxusers.c`）が開きます。
- 新しいアカウントは Linux にログオンできます（シェルは `/bin/bash`。以前の版が作ったものは `nologin` で共有専用のまま）。
  パスワードなしで作ったものは、`useradd` が作ったままのロックされた状態で、パスワードを付けるまでログオンできません。
  「パスワードを削除する」は `NERR_PasswordTooShort` で断り、XP のページがパスワードのポリシーのメッセージを出します。
  root の補助プログラムは、ロックされたままのアカウントを `/etc/win4wine/no-password-yet` に書き、ログオン画面は失敗のときに
  「まだパスワードがありません」と出します（`/etc/shadow` のほうが新しければ、一覧を使いません）。
  `scripts/setup.sh --retain-xp-insecure-behaviors`（`account-setup` が `/etc/win4wine/retain-xp-insecure-behaviors` を作り、root の補助プログラムが
  それを見ます）では XP と同じく、PAM が許せば（pam_unix の `nullok`）パスワードなしでログオンします。どちらも Samba の共有は開けません。
  「ファイルの削除」はホームフォルダごと消し、「ファイルの保持」はホームフォルダをその場所に残します（デスクトップには写しません）。
  残したフォルダは root のもの（0700）にします。Linux は同じ uid を次のアカウントに使うからです。同じ名前のアカウントを
  また作ると、ホームフォルダは `NAME.000` です。
- Win+L は、LightDM が XP のログオン画面を出すときだけ、ロックしてからログオン画面へ行きます（ユーザーの簡易切り替え）。
  ほかのログオン画面では、画面をロックするだけです。
- ユーザーの簡易切り替えのオン・オフは `/etc/win4wine/greeter.json` の `fast_user_switching`（`classic_logon` が `true` でもオフ）で、
  XP の「ユーザー アカウント」が書きます。supervisor の `set_logon_type()` が XP のセッションと、このファイルがあれば Windows 7 の
  セッションで、`NoDisconnect`、`AllowMultipleTSSessions`、`HideFastUserSwitching` をレジストリに書きます。Windows 7 のロック画面
  （`greeter/shell-lock.c`）も同じファイルを読み、オフならボタンを出しません。Windows 7 には次のログオンから効きます（windows7.md）。
- 管理者のパスワード: セッションの polkit のエージェント（`session/polkit-agent.c`）が、画面を灰色にした XP の見た目の
  ダイアログ（`greeter/permission.c`）で聞きます（ReactOS のシェルでは ReactOS の見た目、Windows 7 のシェルでは画面を暗くした
  ユーザー アカウント制御の見た目。`greeter/permission-w7.c`、windows7.md）。パスワードは polkit-agent-helper-1 と PAM だけが見ます。
  Wayland でも同じです。labwc がダイアログの窓にキーボードを渡すので、Wayland のアプリを使っていても、打った文字はそちらに届きません。

### プリンタ

- Wine の winspool（`wine/patches/printing`）が CUPS に従います。プリンタの変化の通知、プロパティのページ、印刷ジョブの一覧、
  一時停止と取り消し、既定のプリンタ、削除を CUPS に伝えます。XP のシェルでは、XP の printui.dll と compstui.dll を
  「プリンタと FAX」に使います（両方そろっているときだけ）。

### スクリーンセーバーとロック画面（X11）

- `session/screen.c` が、`session/idle-watch.c`（X の SYNC の IDLETIME）の知らせと、prefix の `user.reg` の設定
  （XP の画面のプロパティ、Windows 7 のスクリーン セーバーの設定）から、スクリーンセーバー（.scr を `/s` で）とロック画面を起動します。XP のロック画面
  （`greeter/xp-lock.c`）は 1 つを隠したまま待たせておき、ロックのときにすぐ出します。Windows 7 と ReactOS のロック画面
  （`greeter/shell-lock.c`。同じやり取り）はロックのときに起動し、ロックしていない間はメモリーを使いません。Windows 7 のものは
  Win+L の画面（利用者のタイル、「ロックしています」、パスワード、「ユーザーの切り替え」。ログオン画面の `greeter/w7logon.c` で
  描き、実機で測った位置。簡易切り替えがオフならボタンはありません）で、「ユーザーの切り替え」は LightDM のログオン画面をセッションの横に出します（`dm-tool switch-to-greeter`）。
  スタート メニューのシャットダウンの横のメニューにも「ユーザーの切り替え」があり（`ntdll-winsta-win7-switch-user`。Windows 7 の shlwapi が見る
  suite mask と、prefix の複数セッションのライセンスの値）、`WinStationDisconnect` が `lock-request` に `switch` と書き、
  セッションはロックしてから同じくログオン画面を出します。ログオン画面で同じ利用者が入り直すと、LightDM が logind の
  `UnlockSession` を呼び、`logind-watch` がそれを伝えてロック画面を閉じます（パスワードを 2 度聞きません。どのシェルでも）。
  ReactOS のものは msgina の「コンピュータはロック中です」と、Ctrl+Alt+Del の後の「コンピュータをアンロックする」
  （`greeter/rosdialog.c`）です。パスワードはどれも PAM（`/etc/pam.d/win4wine-lock`。`greeter/install.sh` が入れます）が確かめます。
- Win+L と `LockWorkStation`（`user32-lock-work-station-request`）はファイル `lock-request` でロックを頼みます。WM はロック画面の窓（`_WIN4WINE_LOCK`）を
  いつも一番上に置きます（画面を覆うスクリーンセーバーだけはその上）。`session/logind-watch.c` は、スリープの前と
  `loginctl lock-session` でロックします。

### フォルダの窓とそのほか

- Linux の列: `linuxcols.dll`（XP の列ハンドラー）が NtQueryInformationByName（`ntdll-query-information-by-name`）でパーミッション、所有者、グループ、
  Linux のパスを出します。同じ DLL の「Linux の端末で開く」は `linux-launch.exe --terminal` を起動します。
- ReactOS と Windows 7 のシェルでは、`session/shell-verbs.c` が .iso の「マウント」、.desktop の「開く」、「Linux の端末で開く」を登録します
  （`C:\xp\linux-apps` の `linux-launch.exe` を使います）。Windows 7 の端末は静的な動詞で、フォルダの窓の背景だけです。
  フォルダそのものに付けると、既定の動詞の無いクラスでダブルクリックがそれになるためです。ReactOS（0.4.16）は背景の静的な
  動詞を実行しないので、XP と同じ `linuxcols.dll` のメニュー ハンドラーを `C:\xp\linux-apps` に置き、フォルダ、ドライブ、
  背景に出します。
- サウンド: XP と Windows 7 のセッションでは、supervisor が `playsound.exe`（`session/playsound.c`）でサウンド スキームの音を
  鳴らします。起動してから最初のログオン（カーネルの boot id を状態のフォルダの `boot-id` と比べます）は起動音（XP は
  `SystemStart`、Windows 7 は `imageres.dll` の起動音）、2 回目からは `WindowsLogon`、ログオフは `WindowsLogoff`、
  シャットダウンと再起動は `SystemExit` です（XP は毎回の起動音が `SystemStart`、ログオフも `SystemExit` で、`WindowsLogoff` と `WindowsLogon` はユーザーの切り替えとその復帰にだけ鳴り、ロックと解除は無音です）。メッセージ ボックスと MessageBeep は Wine の `message-beep-sound-scheme` がスキームの音
  （`SystemHand` など）にします。ReactOS の prefix にはスキームが無いので、ReactOS は X のベルのままです。
- XP の部品: XP のセッションでは、`w4w extract` が利用者の CD から次のものも取り出し、`w4w extras` と
  `w4w xp-components` が入れます（LunaticOS から）。Jet 4.0 と ADO（データベースを使う XP の時代のプログラムのため）、
  アクセサリとゲーム（電卓、ペイント、WordPad、外字エディタ、メモ帳とコマンド プロンプト、タスク マネージャ、ブリーフケース、ソリティアなど）と「新規作成」の項目、DirectMusic の GM の音色
  （`gm.dls`）。MIDI は Wine の `winmm-drivers32-midi` が Drivers32 から読み込む `swsynth.dll`（`xp-explorer/helpers/swsynth.c`）がこの音色で
  鳴らします。Internet Explorer 6 の HTML のエンジンは iexplore.exe、wmplayer.exe のほか、rundll32.exe と XP の explorer でも使い、
  XP のウィザード（ネットワーク プレースの追加、写真の印刷）が開きます（ほかのプログラムでは mshtml を無効のままにします）。
  XP の shell32 が「最近使ったファイル」を記録するよう、`Start_TrackDocs` と shdocvw の MruLongList を登録します。
  CD に無い部品の入り口（ネットワーク セットアップ ウィザード、ワイヤレス ネットワークのセットアップ、「このファイルを電子メールで
  送信する」、写真の印刷のウィザードが無いとき）は、`xp-explorer/helpers/notimpl.c` の代わりの DLL が「この機能はまだ実装されて
  いません」と答えます。Web への発行とオンラインの写真の注文はポリシーで隠します。
- XP の検索: `w4w extras` が XP の自己登録の情報から検索のクラスとフォルダーを登録し、検索コンパニオン（srchasst。犬の Rover など）、
  その絵を動かす Microsoft エージェント（msagent）、画面を読む msxml3.dll、ファイルの中身を読む query.dll とフィルター
  （nlhtml.dll、offfilt.dll、mimefilt.dll）を入れます。msxml3.dll と query.dll は xp-explorer.exe だけが XP のものを使います。
  これらを取り出していない prefix では、コンパニオンなしのクラシックな検索ペインになり、含まれる文字列での検索はできません。
  含まれる文字列での検索は XP と同じく、フィルターの登録がある種類のファイルだけが対象です（拡張子のないファイルなどは
  見つかりません）。「インターネットを検索する」の先の Microsoft のサービスは終了しています。
- 部品の説明（ダイアログの「?」、F1、右クリックの「ヘルプ」）: `w4w extract` と `w4w extract-win2k` がメディアのヘルプファイル（`*.hlp`、2〜4 MB）を
  取り出し、prefix の `windows\help` に置きます。表示は Wine の winhlp32 です（パッチ `user32-winhlp32-context-popups`）。
  これより前に取り出した環境では、`setup.sh --media` でメディアを渡すと足せます。無い場合と、ヘルプファイルのない ReactOS では何も出ません
- Windows 7 と ReactOS の同じ部品: Windows 7 のセッションでは、`w4w extract-win7` が同じくメディアから Windows 7 自身の
  アクセサリとゲーム、Jet 4.0 と DAO と 32bit の ADO、`gm.dls` を取り出し、`w4w win7` の `apps` と `midi` が入れます
  （[windows7.md](windows7.md)）。MIDI は同じ `swsynth.dll` の 64bit と 32bit を Drivers32 のそれぞれの側に登録します。
  Windows 7 のプログラムは Windows 7 の Common Controls 6 を使います（Wine の `ntdll-win7-system-properties-comctl32`）。ReactOS のセッションでは、ReactOS 自身の
  アクセサリとゲーム（電卓、ペイント、WordPad、ソリティアなど）を `C:\reactos\apps` に入れます。Microsoft のメディアから取る部品
  （Jet、`gm.dls`、Internet Explorer 6、Windows Media Player）は ReactOS には無いので入りません（[reactos.md](reactos.md)）。
- タイム ゾーン: 日付と時刻のプロパティで選んだタイム ゾーンが今の Linux のものと同じ時刻になるときは（`Etc/UTC` と `UTC` など）、
  `session/settings.c` は Linux の設定を変えません（LunaticOS から）。
- キーボードの配列: XP と Windows 7 のセッションでは、proxy のスレッドが入力言語のレジストリのキーを見て `session/keyboard.c` を起動します（以前の `keyboard-watch.exe` の代わり。メモリーが 14 MB ほど減りました）。

### シェルごとの対応

| 機能 | XP | ReactOS・Windows 7 |
|---|---|---|
| USB メモリとディスク イメージのマウント、ドライブ文字、取り出し | ○ | ○（Wine の mountmgr.sys。暗号化した USB メモリ、接続の音とバルーン、自動再生は XP だけ） |
| ログオン・ログオフ・終了とメッセージ ボックスのサウンド | ○ | Windows 7 は ○（Windows 7 の起動音とスキーム）、ReactOS は ×（X のベル） |
| .iso の「マウント」、.desktop の「開く」、「Linux の端末で開く」 | ○ | ○（`session/shell-verbs.c`。Windows 7 の端末はフォルダの窓の背景だけ） |
| 「ファイル名を指定して実行」から Linux のコマンド | ○ | ○（`session/shell-verbs.c`） |
| プリンタ（CUPS） | ○ | ○（Wine の winspool。画面は各シェルのもの） |
| ネットワーク ドライブ、マイ ネットワーク、共有、アクセス権の連動 | ○ | ×（XP の DLL と、XP の prefix に入れるプロバイダーを使います。Windows 2000 はネットワーク ドライブ、マイ ネットワーク、共有が ○） |
| ユーザー アカウント（Linux のアカウント） | ○ | Windows 7 は ○（Windows 7 の「ユーザー アカウント」）、ReactOS は × |
| スクリーンセーバー、ロック画面 | ○（X11） | ○（X11。各シェルの見た目のロック画面とスクリーンセーバー） |
| 管理者のパスワードの画面 | ○（X11） | ○（X11。ReactOS と Windows 7 の見た目） |
| Linux の列、ファイルの種類の XP のアイコンと名前 | ○ | × |

## ログイン画面（`greeter/`）

- `xp-greeter`（`greeter/xp-greeter.c`）は LightDM の greeter です。利用者の XP の logonui.exe・msgina.dll・winlogon.exe などから、
  画像と文字列を PE の資源として読みます（コードは動かしません）。画面は `greeter/welcome.c` が cairo と Pango で描きます。
- 利用者が選んだ画像は、誰でも書ける `/var/lib/win4wine/pictures` の `NAME`（48x48、24 ビットのビットマップ）です。Windows 7 で
  選んだ画像は、126x126 のものを `.large-NAME` にも置きます。Windows 7 のログオン画面とロック画面は、それを縮めると `NAME` と
  同じバイト列になる（`greeter/account-picture.h`）ときだけ使うので、あとで XP や管理者が `NAME` を書けばそちらが出ます。どちらも
  本人の持つ通常のファイルだけを読みます（シンボリック リンクはたどりません）。アカウントを削除すると両方消えます。
- 必要なファイルが無ければ、LightDM に接続する前に通常の greeter（lightdm-gtk-greeter）に切り替えます。
- ログオン中とログオフ中の XP の画面は、セッションの中で `xp-splash`（`greeter/xp-splash.c`）が出します。シェルが起動するまでは、
  XP と同じく、ログオン画面の最後の絵（「ようこそ」と利用者の画像・名前・winlogon の状態の文）を続けて出します。greeter を入れていなければ、このチェックアウトの `.local/assets` から描きます。
  Windows 7 は `w7-splash`、Windows 2000 は `w2k-splash`、ReactOS は `ros-splash` で、プレフィックスの元のファイルから描きます。
- XP のカーソルは `greeter/cursors.c`（`.local/bridge/cursor-theme`）が利用者の user32.dll から X のカーソルテーマ（`win4wine-xp`）として作ります。
  セッションは Linux のアプリに `XCURSOR_THEME` で渡し、GTK には XSETTINGS（`session/xsettings.c`。`Gtk/CursorThemeName`）でも
  渡します。GTK は利用者の `~/.config/gtk-3.0/settings.ini` のカーソルテーマ（KDE Plasma などが書きます）を `XCURSOR_THEME` より
  優先しますが、XSETTINGS はそれより優先します。ほかの XSETTINGS のマネージャがあればそれに任せます。ReactOS と Windows 7 のシェルも同じです。

## DPI

- DPI は XP と同じく prefix の `HKCU\Control Panel\Desktop\LogPixels` で決めます（`w4w display --dpi`）。
- XP のシェルと Wine のアプリは、その DPI で自分で描きます（パッチ `win32u-external-xp-dpi` で system DPI aware にします）。
- XP と Windows 2000 のシェルでは、「画面のプロパティ」で選んだ HKLM の `LogPixels` を先に使います（Windows と同じ。
  supervisor の `dpi_prefix` も同じ順で読みます）。
- supervisor は同じ値を Linux のアプリに渡します（`session/dpi.c`）。`Xft.dpi`、fontconfig の dpi、`XCURSOR_SIZE`、
  Qt 5 の拡大（`QT_ENABLE_HIGHDPI_SCALING`。Qt 6 は自分で拡大します）です。192 以上では、GTK の部品の倍率を XSETTINGS
  （`Gdk/WindowScalingFactor`）で渡します。環境変数の `GDK_SCALE` では、Chromium が `Xft.dpi` と掛け合わせて 4 倍の大きさになるためです
  （ほかの XSETTINGS のマネージャがあるときだけ `GDK_SCALE` を使います）。X11 の GTK の倍率は整数だけなので、125% や 150% では文字だけが大きくなります。
- Wayland では、`session.json` の `"outputs"` に `scale` の無い出力の倍率を、同じ DPI に合わせます（144 なら 1.5。`position` を書いた配置があれば、隙間ができないように変えません）。GTK や Chromium などの
  Wayland のアプリは、出力の倍率で大きさを決めるためです。
- 題名やメニューのフォントは、ログオンのときに XP と Windows 2000 の themeui.dll が、前の DPI（`WindowMetrics` の `AppliedDPI`）との比で直します。
  この値が無いと直さないので、`w4w create` と `w4w stage` が 96 を入れます。
- XP のようこそ画面のアカウントは、上下の帯の間に入らない数になるとスクロールします（Luna のスクロール バー、ホイール、
  矢印キー。800x600、15 人の実機で測りました）。入らない名前は「...」で切ります。
- ログオン画面の休止状態は、logind ができると答えたときに出ます。XP は実機と同じく「コンピュータの電源を切る」で
  Shift を押している間「スタンバイ」が「休止状態」になり（スタンバイができなければ最初から）、H キーでも選べます。
- 同じ所（X のリソース）で、xterm に Ctrl+Shift+C（コピー）と Ctrl+Shift+V・Shift+Insert（貼り付け）を足します。xterm は X の PRIMARY しか
  使わず、Windows のプログラムとやり取りできなかったためです。利用者が自分で決めた `XTerm*VT100.translations` があれば、そちらが優先されます。
- ようこそ画面の DPI は `/etc/win4wine/greeter.json` の `dpi` で決めます（XP でもマシン全体の設定です）。

## フォントのスムージング（ClearType）

- XP の「画面のフォントの縁を滑らかにする」の「標準」と「ClearType」を、prefix の `HKCU\Control Panel\Desktop` の
  `FontSmoothing` と `FontSmoothingType`（1 か 2）で決めます（`w4w display --font-smoothing`）。既定は XP と同じく「標準」です。
- ClearType では、XP のシェルと Wine のアプリの文字をパッチ `win32u-external-cleartype` が XP と同じ方式で描きます。
  MS UI Gothic などの埋め込みビットマップのある大きさ（22 ピクセルまで）は、XP と同じく ClearType になりません。
- supervisor は Linux のアプリにも RGB のサブピクセルで描くように伝えます（`session/dpi.c`。`Xft.rgba`、fontconfig の `rgba`）。
  Wayland のアプリ（GTK など）は自分の設定（GNOME の `font-rgba-order` など）に従います。
- 設定を変えると、その後に起動したプログラムから効きます。「標準」にしたときも、ClearType でログオンしたセッションの fontconfig
  （サブピクセルの並び）より prefix の設定を優先します（パッチ `win32u-shell-standard-smoothing`）。動いているシェルと Linux のアプリは次のログオンからです。
- ようこそ画面は変わりません。

## Wayland のセッション（`wayland/`）

- `wayland/session.sh` が IPC のディレクトリを作り（`WIN4WINE_IPC`）、パッチを当てた labwc を起動して、その中で supervisor を
  動かします（labwc の `-S`。supervisor が終わると labwc も終わります）。
- labwc が WM の役を持ち、IPC のファイルと proxy.exe は X11 のセッションと同じです。supervisor は WM を起動せず、`wlr-randr` で
  出力の倍率と位置を設定し、主モニターの名前を IPC の `primary` に書きます。
- Wine と XP のシェルは Xwayland の X11 のクライアントのままです。labwc は Xwayland に出力を実際の画素で見せるので、
  DPI で描いた XP のシェルは倍率 1.5 の出力でも 1 画素ずつ表示されます。Wayland のアプリは出力ごとの倍率で描きます。
- 詳しくは [wayland.md](wayland.md) にあります。
