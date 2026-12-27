# Wayland のセッション

ログイン画面で選べる 2 つ目のセッション「XP Shell (Wine, Wayland)」（ReactOS のシェルでは「ReactOS Shell (Wine, Wayland)」、
Windows 7 のシェルでは「Windows 7 Shell (Wine, Wayland)」）の説明です。X11 のウィンドウマネージャー（bridge-wm）の
代わりに、パッチを当てた labwc（wlroots の compositor）が同じ役を持ちます。X11 のセッションはそのまま残り、動きも変わりません。

**X11 のセッション以上に実験的な機能です。** 作ったばかりで、確かめた範囲は X11 のセッションより狭く、下の「X11 のセッションとの違い・残っていること」の制限があります。どの compositor を選んだか、その比較と最初の試作の結果は [history/wayland-study.md](history/wayland-study.md) にあります。

## 何ができるようになるか

- **モニターごとの倍率**: 100% のモニターと 150% のモニターを同時に使えます。X11 では DPI が画面全体で 1 つでした。
- **分数の倍率での Linux のアプリ**: GTK、Qt、Chromium、Firefox などが 125% や 150% をそのまま描けます。
- **XP のシェルはぼけません**: XP のシェルと Wine のアプリは、Xwayland の X11 のクライアントのまま、DPI（LogPixels）で
  描いたものを出力の 1 画素ずつに表示します。compositor が拡大することはありません。

XP にはモニターごとの DPI が無いので、XP のシェルの DPI は 1 つです。主に使う出力の倍率に合わせてください（倍率 1.5 なら 144）。

## 使い方

- `scripts/setup.sh --shell xp --media ISO --wayland` で、labwc と wlroots をビルドし（`wayland/build.sh`、`.local/labwc-install`）、
  セッションを登録します（`session/install.sh --wayland`）。`--shell reactos` や `--shell win7` と一緒なら、そのシェルの
  Wayland のセッションを登録します。`--greeter` と一緒なら、ログオン画面の既定のセッションも Wayland になります。
- 出力の倍率と位置は `session.json` の `"outputs"`、Win32 の主モニターは `"primary"`（出力の名前）で決めます。
  例: `"outputs": {"HDMI-A-1": {"scale": 1.5}, "DP-1": {"scale": 1, "position": "2560,0"}}, "primary": "HDMI-A-1"`。
  `mode`（`wlr-randr --mode` の値）と `transform`（向き。`90` で縦など、`wlr-randr --transform` の値）も書けます。出力の名前は `wlr-randr` で見られます。
  XP の「画面のプロパティ」で変えた解像度や Windows 7 の「画面の解像度」で変えた向きは、Wayland では Wine の中で真似るだけで、出力は変わらず次のログオンにも残りません
  （X11 のセッションでは出力を変えて残します。[architecture.md](architecture.md)）。

## 部品

| 場所 | 中身 |
|---|---|
| `wayland/upstream.env`, `wayland/build.sh` | labwc 0.8.3 に wlroots 0.18.2 と libsfdo を subproject として静的に組み込んでビルドします（システムの wlroots は使いません） |
| `wayland/patches/wlroots/0001` | scene の surface を 1/倍率 の大きさで、また一部だけを切り取って表示します。その倍率の出力では 1 画素ずつ描きます |
| `wayland/patches/wlroots/0002` | XWM が `_NET_WM_STATE_ABOVE`（Win32 の最前面の窓）を落とさずに保ち、変化を知らせます |
| `wayland/patches/wlroots/0003` | scene の surface を形（X の窓の SHAPE）の中だけ描き、入力もその中だけで受けます。倍率が整数でない出力でも、X の窓を出力の画素の正しい位置に描きます |
| `wayland/patches/wlroots/0004` | XWM が `_NET_ACTIVE_WINDOW` に、活性化した窓をいつも書きます（その窓のクライアントが先に X のフォーカスを移していたときも） |
| `wayland/patches/wlroots/0007` | XWM が、窓をマップする前に `_NET_WM_STATE` を読みます。前は、クライアントが窓を作ってすぐに書いた状態を見落とし、マップのときに空で上書きすることがありました（XP のログオフの暗い画面が最前面でなくなり、タスクバーだけ暗くならない） |
| `wayland/patches/labwc/0001` | `xwayland-scale.c`（Xwayland を出力の画素で動かす）と `win4wine.c`（bridge-wm の役） |
| `wayland/labwc/` | labwc の設定（Alt+F4 だけのキー、空のメニュー、XP の Luna に近い色の枠） |
| `wayland/session.sh` | IPC の場所（`WIN4WINE_IPC`）を決めて labwc を起動し、その中で supervisor を動かします。supervisor が終わるとセッションも終わります |
| `session/supervisor.c` | labwc の中では bridge-wm を起動せず、`wlr-randr` で出力を設定し、主モニターの名前を IPC の `primary` に書きます。Wine には `WIN4WINE_COMPOSITED` を渡します（下の「Windows 7 のシェル」） |
| Wine `winex11-external-drop-shadow`, `winex11-external-rootless-screen` | Xwayland ではルートの窓から画面を読めないので、XP の影は透明度つきの黒い窓で描き（`winex11-external-drop-shadow`）、ログオフの灰色の画面は各窓の中身から作ります（`winex11-external-rootless-screen`） |

## Xwayland を出力の画素で動かす（`xwayland-scale.c`）

- Xwayland には自前の xdg-output を見せ、各出力を画素の大きさで横に並べます（「X の空間」）。主モニターを先頭（X の 0,0）に
  置き、Xwayland の RandR の primary にもします。Win32 の 0,0 が主モニターの左上になり、XP のデスクトップのアイコンと壁紙は
  主モニターに出ます。
- X の窓は、載っている出力の倍率で 1/倍率 に縮めて置きます（X の 1 画素が出力の 1 画素）。倍率の違う出力にまたがる窓は、
  出力ごとに切り取った部分を並べます。
- 窓の位置と大きさの要求、size hints、作業領域（`_NET_WORKAREA` と出力ごとの `_GTK_WORKAREAS_D0`）、押したまま窓の外に
  出たポインターの位置を、X の空間とレイアウトの座標の間で変換します。

## bridge-wm の役（`win4wine.c`）

`WIN4WINE_IPC` があるときだけ動きます。

- proxy.exe との IPC は bridge-wm と同じです（`windows.tsv`、`geometry.tsv`、`frames.tsv`、`*.cmd`、`switch.tsv`、
  `shellkeys.tsv`、`icon-*.argb`。[architecture.md](architecture.md) の「IPC」）。IPC のファイルは inotify で読み、窓の変化は
  labwc の中から受けて、まとめて次の idle で書きます。
- Linux の窓（Wayland の窓と、Wine 以外の X11 の窓）に XP の枠を付けます。枠は窓のすぐ下に重ね、移動・大きさの変更・最大化・
  最小化・閉じる・ドラッグを窓に結び付けます。最大化の大きさは、枠の分を除いた作業領域です。アイコンは、Wayland の窓は
  アプリの desktop エントリーから、X11 の窓は `_NET_WM_ICON` から取ります。
- 自分でタイトルバーを描く窓（GTK4・libadwaita のヘッダーバーなど。xdg-decoration と KDE の server-decoration で
  クライアント側の装飾を求めるか、装飾について何も言わない窓と、X11 の `_MOTIF_WM_HINTS`）には、X11 のセッションと同じく
  枠を付けません。タスクバーのボタンは残ります。GTK は Wayland ではボタンの並びを GSettings から取り、その既定は「閉じる」
  だけなので、`wayland/session.sh` がこのセッションの間だけ、既定を最小化・最大化・閉じるにします
  （`GSETTINGS_SCHEMA_DIR`。利用者が設定した並びはそのまま使います）。
- Wine の窓の種類（`_WIN4WINE_CLASS`、`_WIN4WINE_HWND`）は labwc 自身の X の接続で読みます。XP のデスクトップは一番下、
  タスクバー・スタートメニュー・最前面の窓（とその所有する窓）は上に置き、X の重なり順も合わせます（Xwayland はポインターの
  下の窓を X の重なり順で決めるためです）。X に並べ直しを頼むのは、順番が違う窓だけです（wlroots のパッチ 0006）。
- Alt+Tab は XP の切り替え窓に、Windows キーと Ctrl+Esc は Linux の窓の上でも XP のシェルに送ります。タスクバーの分は
  作業領域から除きます。
- Print Screen と Alt+Print Screen は `rc.xml` のキーの割り当てで `screenshot` を起動します（X11 と同じくクリップボードへ）。
- 音量キーと画面の明るさキーも `rc.xml` で割り当てています（働きは X11 と同じ）。
  画面はコンポジターから（wlr-screencopy）取るので、Wayland の窓も写ります。Alt 付きは `_NET_ACTIVE_WINDOW` の窓です。
  キーそのものは labwc が使い、Wine には届きません（X11 の WM は Wine にも渡します）。
- 活性化は Wine に合わせます。Wine の窓が消えたときに次に活性化する窓は Wine が選びます。Wine が活性化しないと印を付けた
  窓（`_NET_WM_USER_TIME` 0）と、最前面の全画面の窓（ログオフの灰色の画面）は、表示しても活性化しません。
  Wine の窓がキーボードを持つときは、X のフォーカスも直接渡します（Wine は前面でない窓への WM_TAKE_FOCUS を無視します）。
  wlroots が自分の X の接続で X のフォーカスを外したのが後に届いて、X のフォーカスがどの窓にも無くなったときは、渡し直します。
  Wine の窓がキーボードを持つ間に、同じ Wine のプロセスが管理外の窓（override-redirect）を出しても、キーボードは移しません。
  その中の X のフォーカスは Wine が自分で動かします（ReactOS のスタートメニューは、所有者のタスクバーのキーで動きます）。
  Linux の窓が活性のときは、その枠を `_NET_ACTIVE_WINDOW` に書いて XP の枠を活性の色にします。X のフォーカスは移しません
  （移すと fcitx5 が XIM で枠を入力先と取り違えます）。
- Xwayland には relative pointer を見せません。Xwayland はボタンをその装置から送り、その位置は絶対座標の移動（タブレット、
  仮想マシンのポインター）では動かないので、最初のクリックが別の場所に届いてしまいます。
- 窓が大きくなるときは、X の窓に frame callback を送ります。最大化で Linux の窓の下に隠れた枠には callback が届かず、
  Xwayland が新しい大きさを描かないままになるためです。
- X の窓の形（SHAPE の bounding）を、自前の X の接続で読んで、その中だけを描きます（wlroots 0003）。Xwayland は形の外も
  そのまま出すので、Wine の窓の領域（SetWindowRgn。XP と Windows 7 の枠の丸い角、Windows 7 のスタートメニューの使わない部分）が
  黒く出ていました。
- 位置を持たない Linux の窓（Wayland の窓はいつもそう）は、bridge-wm と同じく Windows の既定の窓の位置（右下へずらした
  次の位置）に置きます。枠の大きさが分かる前に最大化された窓は、分かったときに合わせ直します。
- 作業領域は、タスクバーの大きさや位置が変わるとそれに従います（Windows 7 の「小さいアイコンを使う」）。最大化した Linux の窓も
  それに合わせます。Wine の窓は labwc の並べ直しから外します。Wine が自分で置き、最大化した窓も Wine が合わせ直すためです
  （タスクバーを作業領域に収めようとして動かすと、作業領域がまた変わって止まらなくなりました）。
- モーダルなダイアログを持つ窓を選んだとき（クリック、タスクバーのボタン、Alt+Tab、枠からの活性化）は、そのダイアログにキーボードを渡します
  （X11 のウィンドウマネージャーと同じ）。スタートメニューをクリックした直後にタスクバーが遅れて出す活性化の依頼は、1 秒か、
  次のキーかボタンまで受けません。
- proxy の `activate` は、直前にキーボードを動かしたのが proxy 自身の前のコマンド（`minimize` など）なら、古い依頼として捨てません。
  最小化してすぐ戻した Linux の窓が、最小化のままや非活性のまま残ることがありました。
- Wine の管理外の窓（ツールチップなど）は、表示されてもキーボードを取りません（X11 のウィンドウマネージャーと同じ）。
  Windows 7 のスタートメニューを Esc で閉じた後、スタート ボタンのツールチップが Linux の窓からキーボードを取り、
  Windows キーが効かなくなっていました。
- 倍率が整数でない出力でも、X の窓は出力の画素の正しい位置に描きます（wlroots 0003）。レイアウトの座標は整数なので、
  位置を倍率で掛けて丸めると、X の位置によって 1 画素ずれていました。作業領域の、タスクバーが決める辺も、タスクバーの X の
  位置からそのまま決めます（レイアウトの座標を通すと、倍率 1.5 で 1 画素タスクバーに重なっていました）。
- `_NET_ACTIVE_WINDOW` は、活性化した窓をいつも指します（wlroots 0004）。Wine が自分で X のフォーカスを移した窓を後から
  活性化しても、XWM は「もうフォーカスがある」として何もせず、`_NET_ACTIVE_WINDOW` は前の窓のままでした。Wine はそれを
  前面の窓とみなして前の窓を活性化し直すので、Windows 7 のタスクバーで最初に開いたジャンプリストがすぐ非活性になり、
  黒いまま残っていました。
- タスクバーのクリックで labwc がタスクバーを活性化すると、ほかの Wine のプロセス（メモ帳など）もそれに従ってタスクバーを
  前面にし、シェルのスレッドに知らせます。シェルがジャンプリストやスタートメニューを出している間に届いたこの知らせで、
  タスクバーが活性化し直され、出したばかりのものが非活性になっていました（ジャンプリストは黒いまま、XP のスタートメニューは
  すぐ閉じる）。Wine の `win32u-external-stale-activation` で、知らせが送られた後にそのスレッドが自分の窓を前面にしていれば、知らせを無視します。
- Linux の窓のアプリ（Wayland の app_id、X11 の `WM_CLASS`）を、X11 の WM と同じく `classes.tsv` に書きます。Windows 7 の
  タスクバーは、これでアプリの窓を 1 つのボタンにまとめ、ジャンプリストの題をそのアプリの名前にします（以前は窓ごとに
  別のボタンでした）。
- Linux の窓のプロセスを、X11 の WM と同じく `pids.tsv` に書きます（タスク マネージャーの「プロセスの表示」）。番号は接続の
  相手として compositor や X サーバーが知っているもの（Wayland はクライアントの資格情報、X は X-Resource）で、アプリが
  自分で言う `_NET_WM_PID` は使いません。
- proxy の `kill ID PID`（タスク マネージャーの「タスクの終了」で、応答しない Linux の窓）は、X11 の WM と同じく、PID がその窓の
  プロセス（`pids.tsv` と同じ番号）のときだけ SIGKILL で終了します。Wine の窓、labwc、それを起動したセッション、X サーバーは終了しません。
- X の窓の形は、表示している窓のものだけを覚えます（隠れた窓や消えた窓の形の変化は覚えません。表示するときに読み直します）。
- 新しく表示された X の窓は、クライアントが描いてから見せます（表示の後の次の更新か、100 ms 後）。Xwayland が表示のときに送る最初の
  中身は真っ黒な背景なので、Windows 7 のフォルダーウィンドウやスタートメニューが、開くときに 1〜2 コマ黒く出ていました。
  見せるまでの間も描画の合図（frame done）は送り、Xwayland が次の中身を送れるようにします。Wine がまだ描いていないうちに
  次の更新が来ることがあり、スタートメニューでは今も時々 1 コマ黒く出ます。

## Windows 7 のシェル

- Windows 7 のスタート ボタンとスタートメニューの利用者の画像は、透明度を持つ窓です。X11 のセッションには合成が無いので、
  Wine がタスクバーやスタートメニューの絵と混ぜて描いています（Wine の `dlls-external-win7-start-button`）。Wayland のセッションでは compositor が
  その下にある本当の絵と混ぜるので、supervisor が Wine に `WIN4WINE_COMPOSITED` を渡し、Wine は混ぜずにそのまま渡します。
  スタート ボタンの縁は、参照用の実機（Windows 7）と 4 画素（最大 2 段階）しか違いません（X11 のセッションでは 199 画素）。
- タスクバーの設定（小さいアイコン、ボタンの結合）はその場で反映され、作業領域と最大化した窓も従います。

## 確かめたこと

入れ子の labwc（chroot、出力 2 つ、倍率 1 と 1.5、144 DPI）と、試験用の仮想マシンの実際の出力（DRM、1280×800、
倍率 1 の 96 DPI と倍率 1.5 の 144 DPI）で確かめています。

- XP のシェル: デスクトップ、タスクバー、スタートメニュー、メニューの影、ファイル名を指定して実行、マイ コンピュータ、
  ログオフのダイアログと灰色の画面。Wine の窓の最大化（作業領域に合います）、元に戻す、ドラッグ。倍率 1.5 でもぼけません。
- Linux の窓: foot（Wayland）、mousepad（GTK3、Wayland）、xterm（X11）に XP の枠とタスクバーのボタン、アイコンが付きます。
  枠のドラッグ（最初の 1 回から）、大きさの変更、最大化（枠ごと作業領域に収まります）、元に戻す、最小化、タスクバーからの
  復元、閉じる。枠の活性の色が窓の活性に従います。
- キー: Alt+Tab（XP の切り替え窓）、Win+R、Win+E、Ctrl+Esc を Linux の窓の上で。
- 日本語入力: foot（text-input-v3、fcitx5 + Mozc）と、Wine の「ファイル名を指定して実行」（XIM）で変換して確定できます。
- 出力 2 つ: XP のデスクトップは主モニターに出て、Wine の窓は両方の出力に出せます。主モニターは `"primary"` で選べます。
  上下に並べた出力（携帯機の 2 画面など）でも、ログオンの直後からデスクトップと最大化した窓の大きさが合います（仮想マシンの
  出力 2 つで、XP、Windows 7、ReactOS のシェル）。`"position"` で上下に並べた配置（`"0,0"` と `"0,800"`）も、そのとおりに
  なります。Win32 からは X の空間のとおり横に並んだモニターに見え、XP の 2 台目にも壁紙が出ます。
- セッションの終わり: XP のログオフで labwc が終わり、ログイン画面に戻ります。
- X11 のセッション: 同じ仮想マシンで X11 のセッションに戻し、今までどおり動くことを確かめています。
- Windows 7 のシェル（2026-10-17）: 入れ子の labwc（出力 1 つ、倍率 1 と 1.5）で、同じ操作をした X11 のセッションと
  画面を比べています。デスクトップ、スタートメニュー、メモ帳（通常と最大化）、Mousepad（Wayland）
  の Windows 7 の枠と最大化、Alt+Tab、デスクトップとタスクバーの右クリックのメニュー、ジャンプ リスト、ファイル名を指定して実行、
  タスク バーのプロパティ、Win+E のフォルダの窓、タスクバーの設定（小さいアイコン・結合）で、違いは時計、カーソル、Mousepad の
  文字（GTK の Wayland と X11 の描き方の違い）と、X11 のセッションの方が実機と違う所（スタート ボタンと利用者の画像の縁）だけです。
  倍率 1.5（144 DPI）でも同じです。XP と ReactOS のシェルでは、変更前の labwc と比べ、違いは丸い角と Linux の窓の置き方だけです。
  試験用の仮想マシンの実際の出力（DRM、1280×800）でも、`setup.sh --shell win7 --wayland --greeter` から、ログオン画面、
  スタートメニュー、メモ帳と Mousepad（Wayland）、日本語入力（Mousepad は text-input-v3、メモ帳は XIM）、Win+E、Alt+Tab、
  タスクバーの右クリックのプロパティでの小さいアイコン、ログオフでログオン画面に戻ることを確かめています。
- 自動の試験: `tests/wayland_compositor.py`（Wine を使わず、Wine の窓の印を付けた X の窓で compositor の規則を確かめます。
  タスクバーの大きさに従う作業領域、既定の窓の位置、X の窓の形と倍率 1.5 での画素の位置（出力の画素を読みます）、
  管理外の窓がキーボードを取らないことも含みます）。
  XP のシェルと proxy を使う確かめ（X11 の `tests/native_frames.py` などに当たるもの）は、まだ手で行っています。

## X11 のセッションとの違い・残っていること

- スクリーンセーバーとロック画面はありません（X のクライアントは、Wayland で操作の無い時間を知ることも、画面をロックすることもできません）。
- ログオフ・終了と、管理者のパスワードを聞くときの暗い画面: Wayland のアプリの窓は X の窓ではないので写りません（その下にある Wine の窓やデスクトップが
  写ります）。
- 主モニター以外の出力: XP と ReactOS のデスクトップの窓は広がりますが、壁紙は主モニターにだけ描かれ、ほかは背景色になります
  （Windows 7 のシェルは、実機と同じく出力ごとに壁紙を描きます）。
- X の空間では主モニターが先頭なので、主モニターの左にある出力へ Wine の窓をドラッグする途中は、隣の出力にはみ出した部分が
  元の出力の倍率で（小さく）描かれます。移し終えれば、その出力の倍率で描かれます。
- 倍率が整数でない出力では、X の窓は正しい画素に描きますが、ポインターの位置は窓に対して 1 画素未満ずれることがあります
  （レイアウトの座標が整数のためです）。
- GTK のアプリの文字の間隔は、X11 のセッションと少し違います（GTK 自身の Wayland と X11 の描き方の違いです）。
- Linux のアプリのダイアログ（親のある窓）には XP の枠が付かず、labwc の枠（XP の Luna に近い色。
  `wayland/labwc/themerc-override`）になります（X11 のセッションでは枠が付きません）。
- labwc のパッチは 1 つの大きなパッチ（`wayland/patches/labwc/0001`）です。Wine のパッチのように目的ごとには分けていません。
