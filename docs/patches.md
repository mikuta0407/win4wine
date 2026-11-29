# Wine のパッチ

`wine/patches/` には、未改変の Wine 11.0（`wine/upstream.env` の commit）に上から順に当てる 172 本のパッチがあります。
当てるのは `wine/build.sh` で、実際の適用は `wine/patch-state.py` が行います（途中まで当たったソースにも、足りない分だけを当てます）。
Windows 2000 専用のパッチは `series.win2k` にあります。セットアップで Windows 2000 を選んだときだけ、
共通の `series` に追加し、専用の Wine を `.local/wine-install-win2k` にビルドします。

番号の付け直しや、以前の番号との対応表は [history/patch-history.md](history/patch-history.md) にあります。
古い記録に出てくるパッチ番号は、書いた時点の番号なので、そちらで読み替えてください。

## opt-in（`WIN4WINE_EXTERNAL_SHELL`）

XP のシェルのための変更は、環境変数 `WIN4WINE_EXTERNAL_SHELL` があるプロセスでだけ効きます。セッション（`session/supervisor.py`）と
prefix の補助ツールがこの変数を設定します。同じ Wine で普通の Windows のアプリを動かしても、挙動は変わりません。

- 判定は 0019 が加える `include/wine/win4wine.h` の `win4wine_external_shell()` に 1 つにまとめています。
  ntdll は Rtl の関数で、wow64.dll（0023）は ntdll の関数で同じ変数を読みます。
- opt-in なしで効くのは、文書化された Win32 の挙動の修正（0001〜0018、0084、0085、0086、0091、0144〜0146）、普通のアプリの見た目と動作を変えない 0025・0026、
  Windows 7 のシェルが呼ぶ API と Wine の修正（0094〜0112）の多くと、版 4 のスタイルでだけ効くテーマの修正（0113〜0119）です。
- 0024 は `WIN4WINE_SESSION_REQUEST` があるときだけ効きます。
- 0090 は、さらに `WIN4WINE_FOLDER_SHELL` があるときだけ効きます（ReactOS のシェルのセッションだけが設定します）。
- ReactOS のシェルのセッションは `WIN4WINE_SHELL=reactos` も設定します。0067 はそのとき、XP のための部品の差し替えをしません。
- 「XP のセッション」と書いたものは、`WIN4WINE_EXTERNAL_SHELL` があって `WIN4WINE_SHELL` が無いとき（XP のシェルのセッション）だけ効きます。ReactOS と Windows 7 のシェルには影響しません。
- Windows 7 のシェルのセッションと見た目（0120〜0137）の多くは、`WIN4WINE_EXTERNAL_SHELL` があって `WIN4WINE_SHELL=win7` のときだけ効きます（どこまでかは表の opt-in の欄にあります。0120 は wineserver が起動したときの環境で判断します）。シェルの種類の判定は、0019 のヘッダーの `win4wine_shell()` 一つにまとめています。
  0122 はそのとき 0079 と 0080 の XP のための置き換えをしません。

## 一覧

下の表の「opt-in」が「あり」のものは、上の環境変数があるときだけ効きます。

### Wine 一般の修正（0001〜0011）

文書化された挙動に合わせる修正で、すべての Wine のアプリに効きます。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0001 | uxtheme: GetThemeSysColor の色番号をテーマの色に対応させる | なし |
| 0002 | uxtheme: GetThemeFont で DC を省略できるようにする | なし |
| 0003 | uxtheme: テーマの字体をシステムに文字の高さ（画素）で適用する | なし |
| 0004 | uxtheme: 空白で区切ったテーマの字体の属性を読む | なし |
| 0005 | uxtheme: 片側だけ無効にしたスクロールバーの矢印を無効の形で描く | なし |
| 0006 | uxtheme: SetWindowTheme で空の文字列を受け付ける | なし |
| 0007 | uxtheme: 共有のテーマ画像の読み込みと転送を 1 スレッドずつにする | なし |
| 0008 | win32u: caption の右クリックを離した位置を WM_NCHITTEST で判定する | なし |
| 0009 | win32u: TrackMouseEvent の追跡で、カーソルの下の窓をすべての窓から探す（上に重なった別の窓へ移ると WM_MOUSELEAVE。以前はデスクトップのアイコン一覧の上のタスクバーにカーソルがあっても追跡が終わらず、Windows 7 のシェルが待機中も毎秒 25〜175 回起きていた） | なし |
| 0010 | wineboot: スタートアップ フォルダの隠しかつ system のファイル（フォルダの名前のための desktop.ini）を起動しない。Wine は隠しファイルごと列挙して desktop.ini をメモ帳で開き、prefix の更新（`wineboot -u`）の後で wineserver が終わらず、Windows 7 のシェルのセッションの準備が時間切れになっていた | なし |
| 0011 | ntdll: FILE_BASIC_INFORMATION の FileAttributes が 0 のときは属性を変えない（文書どおり。SetFileTime などがこう呼ぶ）。Wine は 0 を書き込み、時刻を設定しただけで隠し・system・読み取り専用の属性が消えた。Windows 7 のシェルは known folder の属性を付けた後に時刻を設定するので、Links の印が消えて desktop.ini が読まれなくなっていた | なし |

### XP の部品が呼ぶ API（0012〜0018）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0012 | services: XP の explorer が待つ SCM の準備完了のイベントを出す | なし |
| 0013 | setupapi: ドッキングステーションが無いと答える | なし |
| 0014 | wuaueng: 終了時の更新の確認に「更新なし」と答える | なし |
| 0015 | user32: DestroyReasons を加える | なし |
| 0016 | user32: SetSysColorsTemp（そのプロセスだけの一時的なシステムの色とブラシ。GetSysColor・GetSysColorBrush がそれを返す）。XP の画面のプロパティが配色の見本を描くのに使う（AshesTom） | なし |
| 0017 | winmm: PlaySound のサウンドのパスの環境変数を展開する（XP のサウンドの設定は `%SystemRoot%\media\...`）。XP の起動・ログオフ・エラーなどの音が鳴る（AshesTom） | なし |
| 0018 | kernelbase: GetGeoInfo の GEO_FRIENDLYNAME と GEO_OFFICIALNAME に国の英語名を返す。XP の「地域と言語のオプション」が開く（AshesTom） | なし |

### 外部シェルの基盤（0019〜0024）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0019 | include: opt-in と、セッションのシェルの種類（XP・Windows 7・ReactOS・Windows 2000）の判定を加える | — |
| 0020 | explorer: シェルのウィンドウと endpoint を外部のシェルに任せる | あり |
| 0021 | kernelbase: explorer.exe の名前を、名前を変えた XP のシェルに解決する | あり |
| 0022 | ntdll: comctl32 を実行ファイルの隣から読ませる | あり |
| 0023 | wow64: XP のシェルに WOW64 で動いていることを知らせない | あり（XP の explorer だけ） |
| 0024 | user32: ログオフ・終了の要求をセッションに知らせる | `WIN4WINE_SESSION_REQUEST` |

### bridge（WM と proxy）との連携、X11 の表示、日本語入力（0025〜0043）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0025 | winex11: X の窓に Win32 のクラスと HWND を付ける（WM が読む） | なし |
| 0026 | user32: shell hook の登録を proxy のために記録する | なし |
| 0027 | win32u: 別のプロセスの標準のシステムメニューをタスクバーに返す | あり |
| 0028 | server, win32u: 別のプロセスのウィンドウのアイコンをタスクバーが読めるようにする | あり |
| 0029 | win32u: Ctrl+Esc と Windows キーでスタートメニューを開く。Windows キーだけか、ほかのキーと一緒かは、サーバーのキーの反転ビットで見分ける（Win+R の R の離しを別のスレッドが後で処理すると、開いたダイアログが有効にならなかった） | あり |
| 0030 | winex11, win32u: 画面モードの変更なしに作業領域を更新する。作業領域が変わったら、最大化した窓をその大きさに合わせ直す（Windows と同じ。Windows 7 のタスクバーを小さいアイコンと大きいアイコンで切り替えたとき、最大化した窓の下がタスクバーに隠れていた） | あり |
| 0031 | winex11: 最大化の大きさを窓の持ち主が決める | あり |
| 0032 | winex11: 自分で描かないポップアップの下の画面を残す | あり |
| 0033 | winex11: CS_DROPSHADOW の窓の下に XP の影を描く（画面を読めない Xwayland では、透明度つきの黒い窓で描く） | あり |
| 0034 | shell32: 通知領域のアイコンを XP の形式で送る | あり |
| 0035 | winex11: XIC を作る前に指定された変換位置を覚え、on-the-spot の入力でもキャレットの行の下端を入力メソッドに渡す（候補の窓を入力欄の下に出す）。Xlib は on-the-spot の XIC の位置を作るときには受け取らないので、作った直後に設定し直す（以前はメモ帳などの最初の候補の窓が窓の左下に出ていた） | あり |
| 0036 | imm32: 消えた IME の UI の窓を作り直す（XP の「ファイル名を指定して実行」の 2 回目から、変換中の文字が出なかった） | あり |
| 0037 | win32u: X が見えるようにした窓の部分を、すぐ画面に出す（ドラッグした窓の下の窓が、次のメッセージまで黒いままだった） | あり |
| 0038 | win32u: 窓のドラッグを EVENT_SYSTEM_MOVESIZESTART/END と `Win4WineSizeMove` で知らせ、寄せた窓を引き剥がすと元の大きさに戻す。`WIN4WINE_WINDOW_SNAP=1` では最大化した窓もドラッグで元の大きさに戻す（proxy の窓の寄せ。`window_snap` のときだけ使われます） | あり |
| 0039 | winex11: メモリー DC を作るたびに X に送り出さない（GC を作る要求は、それを使う要求と一緒に出ます。テーマの描画はメモリー DC をいくつも作るので、そのたびに X サーバーを起こしていた） | あり |
| 0040 | winex11: X のフォーカスを失ったとき、マウスのキャプチャを持つ窓に、ポインターの位置での外側のクリックを渡す（Windows は前面のアプリの外のクリックをキャプチャの窓に渡し、コンボ ボックスの一覧が閉じる）。アプリ自身のタスクバーのボタンを押すと、開いた一覧が閉じなかった | あり |
| 0041 | riched20: IME の変換中の文字を、選択の色ではなく Windows と同じ下線で表示する（未変換は波線、変換中の文節は太線、ほかの文節は細線。カーソルは変換中の文節の後ろ。Windows 7 の検索欄と画素で同じ） | あり |
| 0042 | winex11: 外部シェルのデスクトップの窓（シェルの窓）は、フォーカスを受けても X で一番上にしない。窓を閉じたときに XP のタスクバーが隠れて、デスクトップが閉じて開き直したように見えていた（AshesTom） | あり |
| 0043 | win32u: XP のセッションの入力言語を HKCU\Keyboard Layout\Preload（と Substitutes）から読む（GetKeyboardLayoutList、既定の配列、ほかの言語への ActivateKeyboardLayout）。XP の「テキスト サービスと入力言語」で入力言語を変えられ、セッションがそれを保つ（キーは session/keyboard.py が同じ値から XKB を設定）。Preload の最初の値は無いときだけ書く（Wine 全体） | あり（XP のセッション） |

### ウィンドウの配置、UI 状態、メニュー、WM_PRINT、壁紙（0044〜0052）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0044 | win32u: 位置を指定しない窓を XP と同じく重ねて置く | あり |
| 0045 | win32u: キーボードの手がかり（下線やフォーカスの枠）の UI 状態を持つ | あり |
| 0046 | win32u: ポップアップメニューを XP と同じく並べて描く | あり |
| 0047 | user32: WM_PRINT の画像に子孫の窓も描く | あり |
| 0048 | user32: ReBar の既定の配置を明示する | あり |
| 0049 | user32: 拡大の壁紙を描く（ReactOS のシェルの「合わせる」「塗りつぶす」も） | あり |
| 0050 | win32u: 「クリック後にメニュー項目をフェードアウトする」を無効と答える（窓の不透明度を出せないので、選んだ項目がログオフの灰色の画面に残った） | あり |
| 0051 | win32u: ほかのプロセスの窓の SetWindowPlacement（窓のスレッドに送って設定させる）。XP と Windows 7 の「デスクトップの表示」（タスクバー、右端のボタン、クイック起動、Win+D）が、最小化した窓を 2 回目に元に戻す。呼んだ側のプロセスが前面なら、戻した窓を前面にする（Windows では呼んだ側が前面の権利で戻す。Wayland のセッションでスタート ボタンが前面に残っていた）（実機で確認） | あり |
| 0052 | user32, win32u: XP の最小化・最大化・元に戻すときのタイトルバーのアニメーション（DrawAnimatedRects の IDANI_CAPTION、タスク バンドとの間を 200 ms で動く）。SPI_GETANIMATION と SPI_SETANIMATION は WindowMetrics\MinAnimate を読み書きする（Windows と同じく既定はオン。Wine 全体）（AshesTom） | あり（XP のセッション） |

### 文字と GDI の画素（0053〜0064）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0053 | win32u: 白黒の文字の送り幅を測った値にする | あり |
| 0054 | user32: DrawText の中央揃え、折り返し、下線を XP に合わせる | あり |
| 0055 | win32u: クリップ中の HALFTONE の座標の対応を保つ | あり |
| 0056 | win32u: TransparentBlt の拡大縮小を XP に合わせる | あり |
| 0057 | user32: クラシックの caption の記号の大きさと位置を XP に合わせる | あり |
| 0058 | user32: アイコンのアルファの乗算を XP に合わせる | あり |
| 0059 | conhost: 2 バイトの文字に 2 升を使う | あり |
| 0060 | win32u: まだ描かれていない最上位の窓から下の画面を見せる | あり |
| 0061 | win32u: system DPI で描き、アイコンの大きさを XP に合わせる | あり |
| 0062 | win32u: XP の ClearType（`FontSmoothingType` が 2）を、XP と同じく描いて測る。fontconfig と X の設定より prefix の設定を優先する、埋め込みビットマップのある大きさ（MS UI Gothic の 22 ピクセルまで）は標準と同じに描く、ほかは横を 6 倍にして白黒で描き、サブピクセルごとに 6 つのサンプルを数える（7 段階。ガンマ 2.2）、字幅は標準と同じ白黒の字幅（ClearType にしても行の長さが変わらない） | あり |
| 0063 | win32u: XP のセッションで、埋め込みビットマップのある大きさ（MS UI Gothic 9pt など）の文字の黒い部分（ABC 幅）をビットマップの点から求める（送り幅はアウトラインのまま）。XP と同じ ABC 幅になり、エディットの余白も XP と同じになる | あり（XP のセッション） |
| 0064 | win32u: XP のセッションの擬似太字（太字の無いフォント）を XP と同じく右に 1 画素太くする（コントロール パネルの「作業する分野を選びます」、スタートメニューの利用者名、ようこそ画面）（AshesTom） | あり（XP のセッション） |

### コントロール（0065〜0068）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0065 | user32: クラシックの押しボタンの理想の大きさを測る | あり |
| 0066 | user32, comctl32: スタートボタンを XP と同じく描き、大きさを決める | あり |
| 0067 | user32, comctl32: XP のシェルのコントロールを Wine のテーマ付きの実装で作る | あり |
| 0068 | comctl32: テーマ付きのチェックボックスとグループボックスの文字の位置を XP に合わせる | あり |

### uxtheme（0069〜0087）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0069 | uxtheme, user32: テーマ付きのウィンドウの枠を描く | あり |
| 0070 | uxtheme: caption の形で窓の形を決める | あり |
| 0071 | uxtheme, user32: Luna の枠を必要な部分だけ描き直す | あり |
| 0072 | user32, uxtheme: caption のヘルプボタンを出して追う | あり |
| 0073 | uxtheme: テーマ画像の拡大縮小、配置、選び方を XP に合わせる（拡大縮小は部品を 32 bpp に 1 回写し、画素を拾う） | あり |
| 0074 | uxtheme: テーマ画像のアルファの乗算を XP に合わせる | あり |
| 0075 | uxtheme: SetWindowTheme で窓ごとのテーマの変更番号を送る | あり |
| 0076 | uxtheme: 日本語の XP の Luna の字体の設定（prefix にあるもの）を使う | あり |
| 0077 | uxtheme: 地域版の msstyles の文字列表にある値を使う | あり |
| 0078 | uxtheme: スタートメニューの利用者名の連続した影を描く | あり |
| 0079 | uxtheme: タスクバーの子のテーマ付きの背景を描く | あり |
| 0080 | uxtheme: 通知領域の時計をテーマで描く | あり |
| 0081 | uxtheme: タスクバーの ReBar のつまみと末尾の余白を描く | あり |
| 0082 | uxtheme: テーマを当てたときのメニューバーの高さを XP と同じ 19（96 DPI）から始める（Luna はクラシックより 1 高い。英語版の Tahoma では 18 のままだった） | あり |
| 0083 | uxtheme, user32: Luna の枠とテーマの部品を、少ない転送で描く。8・24 bpp のテーマ画像を 32 bpp で持つ、0073 で拡大縮小した色キー付きの部品を窓の DC には AlphaBlend 1 回で描く、大きさだけ変わったときに枠を二度描かない、Luna の caption の下にクラシックの caption を描かない（窓の大きさを変えるときに、枠を描く回数がおよそ 2 倍に。画素は変わりません） | あり |
| 0084 | uxtheme: DrawThemeParentBackground で、親の背景を子の窓の位置に描く（範囲は切り抜きにだけ使う。XP と同じ。フォルダの窓のツールバーで、状態の変わったボタンだけを描き直すと、無効になった「移動」「コピー」の背景が黒くなった） | なし |
| 0085 | uxtheme: ClassicGetSystemMetrics、ClassicSystemParametersInfoA/W、ClassicAdjustWindowRectEx、GetThemeSysSize96、GetThemeSysFont96（XP の画面のプロパティの themeui.dll が序数で使う）（AshesTom） | なし |
| 0086 | uxtheme: OpenThemeDataFromFile（動いていないテーマのファイルのクラス）、SetSystemVisualStyle、DrawNCPreview（画面のプロパティの見本。文字は呼んだ themeui.dll の言語で、タイトルはスタイルのタイトルの文字色）、GetThemeParseErrorInfo。XP の画面のプロパティでスタイルを選んで見て、適用できる。XP のセッションでは Wine 自身の Light のスタイルを一覧に出さない（AshesTom） | なし |
| 0087 | uxtheme, user32: 外部シェルで、テーマを変えたときにほかのプロセスもテーマを読み直す（ThemeManager のレジストリの変更を見て、WM_THEMECHANGED で枠を描き直す）。XP の画面のプロパティで適用したスタイルが、タスクバーやフォルダの窓にもすぐ反映される。新しいスタイルを読んだのが WM_THEMECHANGED の後なら、そのプロセスの窓にもう一度送る（クラシックから戻したときのスタートボタンの幅）（AshesTom） | あり |

### Wayland のセッション（0088〜0089）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0088 | winex11: rootless の X サーバー（Xwayland）では、画面の読み取りを各窓の中身から作る（ログオフの灰色の画面） | あり |
| 0089 | win32u: 別のスレッドが前面にした窓を、受け取ったスレッドがその後に自分の窓を前面にしていたら活性化しない（送った時刻を付ける）。Wayland のセッションで、タスクバーのクリックに続けて出したジャンプリストや XP のスタートメニューが、遅れて届いたタスクバーの活性化ですぐ非活性になっていた | あり |

labwc と wlroots のパッチは `wayland/patches/` にあります（[wayland.md](wayland.md)）。書式は Wine のパッチと同じです。

### ReactOS のシェル（0090〜0093）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0090 | explorer: `explorer.exe` で開くフォルダの窓を、外部のシェルの explorer に渡す（`WIN4WINE_FOLDER_SHELL` があるときだけ） | あり |
| 0091 | uxtheme: テーマの余白（MARGINS）の負の値を正しく読む（ReactOS のテーマのスタートボタン。XP の Luna に負の余白は無い） | なし |
| 0092 | user32: SwitchToThisWindow で窓を前面にもする（ReactOS のタスクバー。Wayland のセッションで戻した窓が有効にならなかった） | あり |
| 0093 | user32: ダイアログの部品のリソースの番号を、ReactOS と同じ「#番号」の名前で渡す（ReactOS の Static がバナーとアイコンを読めるように。`WIN4WINE_SHELL=reactos` のときだけ） | あり |

### Windows 7 のシェルが呼ぶ API と Wine の修正（0094〜0112）

Windows 7 の explorer と shell32 などが使う、Wine に無かった関数や Windows と違った挙動の修正です。ほとんどは opt-in なしで効きます。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0094 | dlls: Windows 7 の explorer と shell32 などが import する関数を足す（ntdll の WinSqm*・ShipAssert・RtlSetEnvironmentVar、user32 の CalculatePopupWindowPosition など、kernel32 の CheckElevation など、kernelbase の LoadStringByReference、winsta の WinStationIsSessionRemoteable、64 ビットの oleaut32 の NDR64 の名前、rpcrt4 の NdrStubCall3、gdi32 の CreateBitmapFromDxSurface）。足すだけで、Wine にあった関数は変わらない。PaintMonitor はそのモニターに合わせた壁紙を描く（モニターが 2 つのとき、2 つ目が黒かった）。CreateBitmapFromDxSurface は失敗を返す（DirectX の共有の surface は無い。スタブだと、フォルダの窓をクリックした後でスタートボタンを押すと explorerframe が呼んでシェルが落ちた） | なし |
| 0095 | user32, samlib: Windows 7 のスタートメニューが開くようにする。user32 に RegisterMessagePumpHook・UnregisterMessagePumpHook を足す（フックに user32 の関数の表を渡し、フックが返す関数を使う。ReactOS と同じくスレッドごとに数え、登録したスレッドの GetMessage・PeekMessage・WaitMessage・GetQueueStatus・MsgWaitForMultipleObjectsEx だけがフックを通る。DirectUser はその中で後回しの配置や描画をする。無いと検索欄の部分の作成が失敗してスタートメニュー全体が壊され、フックを通さないとフォルダの窓のアイコンが入力が来るまで出なかった）。samlib の SamConnect は失敗を返し（SAM は無い）、SamCloseHandle と SamFreeMemory は成功を返す | なし |
| 0096 | apphelp: AllowPermLayer（互換モードの層を使ってよいか。ネットワークのパスとリモートのドライブでは FALSE。ReactOS と同じ）。Windows 7 のスタートメニューからプログラムを起動すると呼ばれ、stub ではシェルが落ちた | なし |
| 0097 | ieframe, dsrole, samcli, ntshrui: Windows 7 のフォルダの窓のために。ieframe に ordinal 158・159（SHRestricted2A/W。Windows 7 の shdocvw が転送する）。新しい組み込みの dsrole.dll と samcli.dll（netapi32 への転送）と ntshrui.dll（共有しているフォルダは無い、と答える）。Windows 7 の shell32 と linkinfo が遅延読み込みする | なし |
| 0098 | advapi32: SaferiIsExecutableFileType を足す（Windows 7 の ShellExecute が呼ぶ。無くてファイルを開くとプロセスが終わった） | なし |
| 0099 | xmllite: 16 KB を超える UTF-16 の入力を読む。UTF-16 のときだけ、変換した生のバッファを空けておらず、3 回目の読み込みで同じ 8 KB をもう一度写していた（Windows 7 の DirectUI が UTF-16 で渡すフォルダの窓の UIFILE が途中で壊れ、Win+E の窓が出る前に閉じた）。Wine の xmllite の reader のテスト（2145 件）は通る | なし |
| 0100 | xmllite: XmlReaderProperty_RandomAccess を受け付ける。Windows 7 の shell32 がライブラリ（*.library-ms）を読めず、アイコンが一般のものになり、フォルダーも空だった | なし |
| 0101 | combase: DLL の代理プロセス（dllhost）を、クラスが登録されている側のビット数で起動する。64bit のプログラムは、64bit 側に登録されたクラスでも常に SysWOW64 の 32bit の dllhost を起動していた（Windows 7 のサムネイルのキャッシュのサーバーが読み込めなかった） | なし |
| 0102 | ntdll: MUI ファイルからリソースを探す。RT_MUI を持つ（言語に依存しない）モジュールで見つからないリソースを、`<フォルダ>\<UI の言語>\<ファイル名>.mui`（無ければ en-US）から探す。データファイルとして読み込んだものも同じ（32bit のプロセスが sysnative から読んだ 64bit の DLL も、その横の MUI ファイルを使う）。Windows 7 のシェルの DLL を、リソースを書き込まずにメディアのまま使うため | なし |
| 0103 | server: HKCU\Software を 32bit と 64bit で共有する（Windows と同じ。Classes の下だけが分かれる）。64bit のソフト（Windows 7 の explorer）が HKCU\Software\Wow6432Node を作ると、32bit のプログラムから利用者の設定（Wine の X11 の設定、テーマ）が見えなくなっていた | なし |
| 0104 | comdlg32: ファイルを開く・保存するダイアログ（XP の形）で、ファイルの一覧に Wine のダイアログの字体を設定したあと描き直す。一覧が先に別の字体（アイコンの名前の字体）の行の高さで描かれ、高さの違う prefix（Windows 7 のメイリオ）では、クリックした行の下のファイルが選ばれていた | なし |
| 0105 | comdlg32: Vista の形のダイアログ（IFileDialog）で、既定の操作（ダブルクリック・Enter）が来たフォルダを開き、結果を絶対の ID リストから作る（SHCreateShellItemArrayFromIDLists）。Windows 7 の shell32 の中では（Windows 7 のシェルの「ファイル名を指定して実行」の「参照」）、フォルダに入れず、選んだファイルがデスクトップのものとして返っていた。入力した名前の環境変数を展開し（`%APPDATA%\...`）、ある項目の ID リストはパスから解析して作る（Windows 7 の shell32 は単純な ID リストをファイルのものにするので、フォルダの選択（タスクバーの「新規ツール バー」）が入力したフォルダを断っていた） | なし |
| 0106 | comdlg32: ファイルのダイアログ（古い形）で、作ったビューを UIActivate して表示する（Windows の shell32 のビューは隠れた状態で作られる。Windows 7 の shell32 で一覧が空だった） | なし |
| 0107 | shell32: ほかのシェルの登録だけが名指すものを省く。デスクトップの名前空間の拡張は、サーバーの DLL があり、shell32 の（またはサーバーの無い）ものはこの shell32 が作れるクラスのときだけ並べる（Windows 7 のライブラリやコントロール パネルが、開けない英語の名前で並んでいた）。デスクトップ、コンピューター、ドキュメント、ごみ箱は、LocalizedString が読めなければ shell32 自身の訳した名前にする | なし |
| 0108 | comctl32: ほかの comctl32 のイメージ リストを IImageList で描く（HIMAGELIST はリストの IUnknown。Windows 7 の shell32 のシステムのイメージ リストのアイコンが、Wine の部品に出なかった） | なし |
| 0109 | kernelbase: GetNumberFormat で、先頭の 0 なし（LeadingZero 0）・小数なしの 0 を「0」に、0 に見える負の数を符号なしに（Windows と同じ）。空のフォルダーの詳細ペインが「 個の項目」になっていた | なし |
| 0110 | windowscodecs: 拡大縮小の Fant（覆う範囲の面積で平均）。Windows 7 のシェルがアイコンを元の大きさ以外（詳細ペインなど）に縮めるときに使い、最近傍になっていた | なし |
| 0111 | win32u: SendNotifyMessage で HWND_BROADCAST に送る WM_SETTINGCHANGE と WM_DEVMODECHANGE は、文字列ごと受け取る側のスレッドへ写して送る（Windows 7 と同じ。1 つの窓あてや、SendMessageCallback・PostMessage のブロードキャストは今までどおり ERROR_MESSAGE_SYNC_ONLY）。Windows 7 のタスクバーのプロパティは、設定を書いたあと「TraySettings」をこれで知らせ、タスクバーが読み直す。拒まれていたので、小さいアイコンやボタンの結合がシェルを起動し直すまで変わらなかった | なし |
| 0112 | user32: DefDlgProc の DM_REPOSITION。トップレベルのダイアログを、そのモニターの作業領域に収める（右端は作業領域の右、下端は作業領域の下から 4 px 上まで、そのあと左端と上端は作業領域の内側。Windows 7 の実機で測定。ReactOS も同じ）。Windows 7 のタスクバーのプロパティのボタンがタスクバーの下に隠れていた | なし |

### Windows Vista と 7 のテーマ（版 4 のスタイル）（0113〜0119）

msstyles の形式 4 を読み、版 4 のスタイルの部品を描きます。XP と ReactOS のテーマ（形式 3）では挙動は変わりません。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0113 | uxtheme: Windows Vista と 7 のテーマ（msstyles の形式 4。VMAP、CMAP、VARIANT のバイナリのプロパティ、MUI の文字列表、PNG の画像）を読む。値は形式 3 の ini と同じテキストにして、今のクラス・パーツ・ステートに入れる（Windows 7 Basic の aero.msstyles）。クラスは BCMAP の基底のクラスから足りない値を取る（Tooltip は TooltipStyle から。無いと DirectUI がフォルダの窓を作るのを止めた）。画像（PNG）の色はアルファを掛けた後の値なので、もう一度は掛けない。形式 3（XP、ReactOS）の読み方は変わらない | なし |
| 0114 | uxtheme: SetWindowThemeAttribute（WTA_NONCLIENT）の WTNCA_NODRAWCAPTION と WTNCA_NODRAWICON を覚え、外部のシェルのテーマの枠（0069）がタイトルの文字とアイコンを省く（Windows 7 のフォルダの窓はタイトルバーに何も出さない）。今までは stub だった | なし |
| 0115 | uxtheme: DrawThemeParentBackgroundEx を足す（Windows 7 の comctl32 が呼ぶ） | なし |
| 0116 | win32u, uxtheme: パッド枠（PaddedBorderWidth）を SM_CXFRAME に足し、版 4 のスタイルのキャプション幅とボタンを閉じるボタンの縦横比にする（Windows 7 の枠 8 px、ボタン 31x17） | Windows 7 のスタイル（PaddedBorderWidth があるとき） |
| 0117 | win32u, user32, uxtheme: Windows 7 のテーマ付きメニュー。版 4 のスタイルの Menu クラスで、メニュー バーの背景、押された項目とマウスの下の項目（有効な窓だけ。無効な窓の文字は灰色）、ポップアップの枠・背景・ガター・選んだ項目・チェック・サブメニューの矢印・区切り線を描く（uxtheme の Win4WineMenuTheme を user32 のコールバックで呼ぶ）。項目の高さや文字・ショートカットの位置は Windows 7 SP1 の実機で測った規則。キーボードの手掛かりが切なら、アクセス キーの下線はキーボードでメニューを使う間だけ出す（DrawText の DT_HIDEPREFIX も実装） | Windows 7 のスタイル（ポップアップ メニューの部品があるとき） |
| 0118 | uxtheme: DrawThemeTextEx の DTT_CALLBACK（呼び出し側の関数で描く）と DTT_COMPOSITED（アルファのある面に不透明に描く）。Windows 7 のスタートメニューの検索欄の「プログラムとファイルの検索」が出ていなかった | なし |
| 0119 | uxtheme: Windows 7 の最小パーツサイズ（TS_MIN = 内容余白の合計）。フォルダーウィンドウのアドレスバーと検索欄が 47 px と高すぎた | v4 のスタイル（Windows 7）のときだけ |

### Windows 7 のシェルのセッション（0120〜0128）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0120 | server: ファイルとフォルダに付けた DACL を拡張属性 `user.wine.dacl` に残し、セキュリティを読むときにそれを返す（所有者とグループは今までどおり Unix の所有者から）。Windows 7 の shell32 はごみ箱のフォルダの DACL を自分の付けたものと比べ、違うと「ごみ箱が壊れています」と出す。Windows 2000 の shell32 5.0 も同じ検証を行い（`RECYCLER\<SID>` を6本の ACE の明示 SD で作り、GetFileSecurityW の読み戻しとバイト比較）、違うと「壊れているか、または形式が無効です。ごみ箱を空にしますか？」（文字列 8968）を出すため、対象を win2k セッションにも広げた（2026-11-16 実測：読み戻し DACL が本物とバイト一致し、ダイアログが消えた） | あり（`WIN4WINE_SHELL=win7` または `win2k`） |
| 0121 | ntdll: ディレクトリの読み取り専用の属性を、Unix のモードは変えずに拡張属性 `user.DOSATTRIB` に残す（Samba と同じ形）。Windows 7 は Links・Favorites・Desktop を読み取り専用にし（known folder の Attributes。最初のセッションで KF_FLAG_INIT のときに付ける）、シェルは読み取り専用か system のフォルダでだけ desktop.ini を読む。Wine はこの属性を捨て、prefix が付けた system の属性まで消えて、お気に入りの「最近表示した場所」が「RecentPlaces」になっていた | あり（`WIN4WINE_SHELL=win7`） |
| 0122 | uxtheme: Windows 7 のタスクバーが自分で通知領域と時計を描く。`WIN4WINE_SHELL=win7` では 0079（DrawThemeParentBackground で通知領域の背景だけを描く）と 0080（時計の差し替え）をしない（Windows 7 の通知領域の背景は半透明で、黒くなり、時刻が二重になった）。BeginBufferedPaint の BP_PAINTPARAMS（BPPF_ERASE、prcExclude、pBlendFunction での AlphaBlend）、BufferedPaintClear、BufferedPaintSetAlpha を文書どおりに | 一部あり（`WIN4WINE_SHELL=win7`） |
| 0123 | win32u, winex11, comctl32: Windows 7 のスタートボタン（タスクバーが持ち主のレイヤードウィンドウ）とスタートメニューのユーザーの写真を描く。半透明の画素を持ち主の窓が出している画素（その surface の写し）と合成し、持ち主の外やまだ描かれていない所ではアルファが 128 未満の画素を抜いてほかは乗算を戻す（元の画像を覚えておき、持ち主が新しく描いたら合成し直す）（合成のマネージャーが無いと縁が黒いギザギザになった）。ホバーで窓が伸びるときは、新しい画像を描いてから大きさを変え、その後で送り出す。窓は WM の管理にせず、大きさを変えたら画像の前に X と同期する（伸びた所が一瞬黒くなった）。0066 のスタートボタンのクラスは、レイヤードの窓には描かない。Wayland のセッション（`WIN4WINE_COMPOSITED`）では合成せず、compositor に任せる | あり（`WIN4WINE_SHELL=win7`） |
| 0124 | shell32: 通知領域のアイコンを Windows 7 のタスクバーの形式で送る（1484 バイト: 0034 の XP の形、32bit のバルーンのアイコン、呼び出したプロセスのモジュールのパス。Windows 7 の shell32 とおとりのタスクバーの窓で測った）。XP の形は拒まれていた | あり（`WIN4WINE_SHELL=win7`） |
| 0125 | dwmapi, combase, ole32: Windows キーとフォルダの窓のために。x64 で DwmpActivateLivePreview（ordinal 113）を S_OK に（合成が無いのでプレビューは無い。stub ではシェルが Windows キーで落ちた）。DwmpRegisterThumbnail（124）は E_NOTIMPL（タスクバーのボタンのクリックで落ちていた）。`WIN4WINE_SHELL=win7` で、フリースレッドのマーシャラーが同じプロセス内では QueryInterface で得られないインターフェースもそのまま渡し、取り出すときもそのまま返す（「ファイル システムのエラー」になっていた）。x64 の ole32 に HWND などの _User*64（NDR64 の名前）を通常の関数として。Windows 7 のシェルのプロセス（w7-explorer.exe）では DwmIsCompositionEnabled を FALSE に（Windows 7 ベーシックと同じ。タスクバーのボタンを指したときの窓の一覧が BasicMenuMode の見た目になる。TRUE だと Aero のガラスの画像で黒かった） | 一部あり（`WIN4WINE_SHELL=win7`） |
| 0126 | ntdll: Windows 7 のシェルのセッションで、Windows 7 の DLL に Windows 7 の comctl32 を渡す。シェル（`w7-explorer.exe`）は横の `C:\w7\comctl32.dll`、ほかのプログラムでは、Wine のものでない DLL が自分のマニフェストの文脈で求めたときに `C:\w7\comctl32.dll`（32bit は `C:\w7\wow64\comctl32.dll`）。プログラム自身は Wine の Common Controls 6 のまま | あり（`WIN4WINE_SHELL=win7`） |
| 0127 | user32: DrawText の DT_PREFIXONLY（下線だけを描く）。Windows 7 の comctl32 のリストビューは項目名を描いたあと下線のためにこれで呼ぶので、スタートメニューの「コントロール パネル」などが二度描きで太く見えていた | あり |
| 0128 | combase・explorer・shell32: `explorer C:\パス` や `start C:\パス` など Wine 側のプログラムから開いたフォルダーを Windows 7 の explorer で開く（LocalServer32 の REG_EXPAND_SZ 展開、/factory サーバーの待機、DelegateExecute の動詞にファイルを渡す）。ライブラリが開いていた | 一部あり（REG_EXPAND_SZ の展開は常に。Windows と同じ） |

### Windows 7 の見た目（0129〜0137）

Windows 7 SP1 の実機（参照用の VM）と画素で比べて合わせたものです。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0129 | winex11: Windows 7 のシェルでは、ドロップ シャドウの色を切り捨てでなく四捨五入する（実機の影と画素ごとに同じ） | `WIN4WINE_SHELL=win7` |
| 0130 | comctl32, user32: Windows 7 の comctl32 6 の細部。エディットの枠（EP_EDITBORDER_*、ホバーとフォーカス）、ドロップダウン リスト（CBS_DROPDOWNLIST）はボタンの形（CP_READONLY）と矢印だけ、ステータス バーの高さは既定のフォントから（24 px）、タブ（文字の位置、最後のタブの幅、クリックでフォーカスを取らない）、プログレス バー（半透明のバーの上に塗り）、トラック バー（つまみ 19 px と幅、チャンネル、目盛り）、グループ ボックス・チェック・ラジオ・リスト ボックス・ステータスの文字の位置、DrawFocusRect の市松模様の位相（いずれも Windows 7 SP1 の実機で測定） | `WIN4WINE_SHELL=win7`（タブのフォーカスは外部シェル全体） |
| 0131 | comctl32: Windows 7 の詳細表示のリスト ビューとヘッダー。行の高さ（フォント + 4）、アイコンと文字の位置、ヘッダーの最小の高さ（テーマの項目の高さ）、最後の項目より右（HP_HEADERITEMRIGHT）、Explorer テーマの選択行とマウスの下の行（LVP_LISTITEM）と列の線（LVP_COLUMNDETAIL）（Windows 7 SP1 の実機で測定） | `WIN4WINE_SHELL=win7` |
| 0132 | user32: Windows 7 のシステム アイコン（IDI_APPLICATION〜IDI_SHIELD）を、prefix がデータとして置く Windows 7 の user32.dll（`C:\w7\res\user32-w7.dll`）から読む。アイコンの縮小は Windows 7 と同じ間引き | `WIN4WINE_SHELL=win7` |
| 0133 | user32, comctl32: Windows 7 のメッセージ ボックス（白地と下のボタン帯、アイコン・文字・右寄せのボタンの配置）、既定のボタンの脈動とプログレス バーの光（どちらも 2 秒周期、Windows 7 SP1 の実機で測定） | `WIN4WINE_SHELL=win7` |
| 0134 | win32u: Windows 7 の ClearType。XP と同じ 7 段階の標本化で、ガンマをかけずに混ぜる（白地の黒文字が 0, 43, 85, 128, 170, 212, 255 だけになる。実機で確認） | `WIN4WINE_SHELL=win7` |
| 0135 | win32u: Windows 7 のリンク先フォント（Tahoma の中の日本語など）の大きさと字形。基のフォントの em から決め、em 11・13 は 12・15（実機で測定）。埋め込みビットマップのある大きさはそのビットマップで描く | `WIN4WINE_SHELL=win7` |
| 0136 | riched20: Windows 7 の検索欄（スタートメニュー、フォルダーウィンドウ。windowless の RichEdit）の文字。ホストが後から知らせる既定の書式（メイリオ 9pt）を使い（外部シェル全体）、複雑な文字（アラビア文字など）の無い段落を GDI で測って描き、フォントを DEFAULT_CHARSET で作る（英字はそのフォント、日本語はフォントのリンク。実機と同じ字形と位置）。日本語が四角や重なりになっていた | 一部あり（`WIN4WINE_SHELL=win7`） |
| 0137 | comdlg32: Windows 7 のシェルのセッションの項目ダイアログ（IFileDialog）を Windows 7 の形に。上の段（戻る・進む、パンくずのアドレス、更新、検索）を新しい部品（navbar7.c）がテーマの部品と explorerframe.dll の画像・文字列で描く。640x478、メッセージ用のフォント、詳細・プレビュー ペインなし、サイズ グリップ、フォルダーの選択では「フォルダー:」「フォルダーの選択」。検索はフォルダー内の名前での絞り込み（Windows 7 は索引を検索する） | あり（`WIN4WINE_SHELL=win7`） |

### XP と ReactOS のシェルの細部（0138〜0151）

XP と ReactOS のシェルのための変更のうち、Windows 7 のシェルのために加えた仕組みを使うものです（0117 のテーマ付きのメニュー、0119 の TS_MIN、
0126 の comctl32 の切り替え、0130 と 0131 のコントロールの判定、0132 のシステム アイコンの読み込み、0133 のメッセージ ボックスの配置）。
0144〜0150 は AshesTom さんのフォーク（XP の画面のプロパティ、Internet Explorer 6 など）から入れたもので、Windows 7 のための
パッチが変えた所（apphelp の関数の表、uxtheme の関数の表とタイトルバー、comctl32 の切り替え）に触れるので、ここに置いています。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0138 | win32u: XP のメニュー バー。項目はバーの上端から（19 px）、最後の行は COLOR_MENU（Luna では白）。無効になった窓（メッセージ ボックスの持ち主など）のメニュー バーは灰色 | あり（XP のセッション） |
| 0139 | comctl32: XP の Common Controls 6（xpcmp.exe で実機と比較）。プログレス バーのブロック、ステータス バーの高さ（24 px）と文字位置、ヘッダーの高さ（作成時の値を保つ）と残りの部分（部品 0）、リスト ビュー・リスト ボックスの文字位置、グループ ボックス、チェック・ラジオの見出し、ドロップダウンのボタン、トラック バーの溝、タブ | あり（XP のセッション） |
| 0140 | uxtheme: XP のテーマでも TS_MIN を内容の余白から、アイコンの無いキャプションの文字を 2 px 内側に | あり（XP のセッション） |
| 0141 | user32: XP のシステム アイコン（IDI_APPLICATION など）を XP の user32.dll（prefix がデータとして `C:\xp\res\user32-xp.dll` に置く）から読み、縮小は画素を拾う | あり（XP のセッション） |
| 0142 | user32: XP のメッセージ ボックスの配置（画素で決めてダイアログ単位に丸める。実機の 30 通りと一致）と、DrawFocusRect の市松模様（DC の文字色と背景色との XOR） | あり（XP のセッション） |
| 0143 | ntdll: ReactOS のシェル（ros-explorer.exe）が横の `C:\ros\comctl32.dll`（ReactOS の Common Controls 6）を使う（0126 と同じ仕組み）。ほかのプログラムは Wine のアセンブリのまま（以前は置き換えていて、32bit のアプリのボタンなどが作られなかった） | あり（`WIN4WINE_SHELL=reactos`） |
| 0144 | apphelp, advapi32: ApphelpCheckExe（どのプログラムも許す）、SaferGetLevelInformation（どのレベルも完全に信頼）、SaferRecordEventLogEntry。XP の shell32 がプログラムやコントロール パネルの項目を起動する前に呼ぶ（AshesTom） | なし |
| 0145 | uxtheme: XP と同じ序数で名前付きの関数を公開する（GetCurrentThemeName が 42、DrawThemeBackground が 6 など。XP の画面のプロパティの「デザイン」のページが序数で探す）（AshesTom） | なし |
| 0146 | uxtheme: IsThemeActiveByPolicy（序数 73。グループ ポリシーの SetVisualStyle があるか）。XP の画面のプロパティで「ウィンドウとボタン」を選べる（AshesTom） | なし |
| 0147 | uxtheme, win32u: タイトルバーのアイコンは小さいアイコンを先に使う（XP と同じく、そのプログラムの 16x16 の絵。大きいアイコンを縮めない）。大きいアイコンから作る小さいアイコンはリソースの 16x16 から（LR_COPYFROMRESOURCE。Wine 全体）（AshesTom） | 一部あり |
| 0148 | user32: 画面のプロパティ（rundll32 の desk.cpl と themeui.dll）のように、XP の comctl32 を実行ファイルの横から読んだプロセスでも、外部シェルのテーマ付きのボタンなどを使う（AshesTom） | あり |
| 0149 | ntdll: XP のセッションで、実行ファイルの横に XP の comctl32.dll（native。システムのディレクトリは除く）があるときは comctl32 の SxS のリダイレクトを使わず、その XP の Common Controls 6 だけを使う（画面のプロパティのボタンがクラシックになっていた。ReactOS のシェルは 0143）（AshesTom） | あり（XP のセッション） |
| 0150 | user32: XP のセッションで、XP の comctl32 を横に置いたプロセスは、コモン コントロールのクラス名を版つきにしない（Internet Explorer 6 のメニュー バー、ツール バー、アドレス バー、ステータス バーが作られなかった）（AshesTom） | あり（XP のセッション） |
| 0151 | user32: PrivateExtractIconsW で 2 つの大きさ（32 と 16、48 と 16）を一度に取るとき、それぞれの大きさのアイコンをその大きさに選んだ画像から作る（16x16 が 32x32・48x48 の縮小になり、縁のアルファが無かった。XP のクイック起動とシステムのイメージ リストのアイコン。実機と 0 画素差。Wine 全体） | なし |

### Windows 2000 のシェル（0151a〜）

Windows 2000 のシェル（本物の explorer.exe とその周りの DLL）を動かすための変更です。
この表は Windows 2000 専用ビルドの `series.win2k` に対応します。表の opt-in 欄は、そのビルド内での適用条件を示します。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0151a | include/server: Windows 2000 のシェル種別と DACL を保存する対象を設定する | Windows 2000 セッション |
| 0152 | kernelbase: GetDriveTypeW がボリューム GUID パス（`\\?\Volume{...}\`）を root に受け付ける（マウント ポイントに解決してから判定する）。Windows 2000 の shell32 はドライブの種類を GUID パスで問い合わせ、DRIVE_UNKNOWN が返ると表示名が未初期化のバッファから作られて文字化けした。GUID パスでない root の挙動は不変。証拠は `tests/volume-probe.c` | なし |
| 0153 | win32u: アルファ付きアイコンを 32bpp DIB セクションへ無拡大で描くとき、合成済み（premultiplied）でなく straight な画素のまま保持する。本物の comctl32 5 はアイコンをイメージ リストのスロット（DIB）へ描いて蓄えるので、蓄積時点で色が α で縮むと縁にマット色のフリンジが出る。表示面への描画と拡大描画は不変。証拠は `tests/icon-alpha-probe.c`（蓄積画素が修正前 (36,0,0,36)、修正後 (255,0,0,36)） | なし |
| 0154 | user32: Windows 2000 のセッション（0019 の WIN4WINE_SHELL_WIN2K）で、システム アイコンを prefix が `C:\win2k\res\user32-win2k.dll` に置く本物の user32.dll から読む。IDI_* の名前に加え、本物の explorer がスタート ボタンの旗に使う生の番号（100〜105）でも答える。これが無いとスタート ボタンが Wine のワイン グラスになる。証拠は `tests/icon-flag-probe.c` | あり（win2k のセッション） |
| 0159 | server: トークンへ刻むセッション ID を、エミュレートする Windows の版数に従わせる（Vista 未満はコンソール セッション = 0、Vista 以降は 1）。解決は ntdll の version_init と同源（ユーザ ハイブの Software\Wine の "Version" 名）で、無い場合は NT レジストリ版数→従来定数 1 の順に落とす。本物の powercfg.cpl は SessionId=0 でないと初期化せず、電源オプションがパネルに出なかった。実測：win2k prefix で ProcessIdToSessionId が 0 を返し、パネルが 20 項目に到達 | なし |
| 0161 | netapi32: 列挙系スタブが成功を返すときの出力パラメータ契約を守る。NetLocalGroupEnum と NetLocalGroupGetMembers は *bufptr（無ければ NULL）と件数を必ず書き、NetUserGetLocalGroups は成功時に *entriesread も書く。本物の netplwiz.dll は bufptr を無条件に NetApiBufferFree するため、スタブが書かないと未初期化ポインタ（実測 0x8040）が RtlFreeHeap へ渡り落ちていた。あわせて NetUserEnum のレベル 1（USER_INFO_1）を既存のレベル 0/20 と同じ形で実装。実測：「ユーザーとパスワード」が落ちずに開く（Wine にはローカル アカウント DB が無いため一覧は空のまま） | なし |
| 0163 | shell32: Control_DoLaunch が CPL_STARTWPARMSW へ渡すパラメータ文字列が、コマンドにパラメータが無い場合に NULL になっていたのを空文字列に直す。本物のシェルは常に有効な文字列を渡し、本物のアプレット（joy.cpl、sticpl.cpl）は先頭の WCHAR を無条件に読むため NULL で落ちていた。実測：スキャナとカメラが落ちずに開くようになった（ゲーム コントローラも同経路のクラッシュは解消） | なし |
| 0173 | shell32: シェル フォルダの登録時に、レジストリに登録されたフォルダを作成する。_SHRegisterFolders は値が存在する場合でも CSIDL テーブルの既定ディレクトリ（英語名）を作成しており、日本語版のプログラム フォルダのようなローカライズ名を持つ prefix では、登録パスのたびに空の "Programs" フォルダがスタート メニューの両ルートに生え、本物のシェルがそれを最上段のカスケード項目として余分に表示していた。SHGFP_TYPE_CURRENT に変え、登録された名前のフォルダを作成する。値が無い場合は従来どおり既定値を書き込み作成する。実測：両ビューにローカライズ値を植えた prefix で、シェル起動時の英語フォルダ再生成が止まり、スタート メニュー最上段が本物の2項目だけになった | なし |
| 0174 | user32: アイコン ファイルのパスに含まれる環境変数を展開する。ICO_ExtractIconExW が未展開のパスを SearchPathW に渡していたため、"%SystemRoot%\system32\..." の形で保存されたアイコン位置（ショートカットのアイコン位置や登録済みアイコン文字列の常形）がすべて検索失敗になり、汎用アイコンに落ちていた。本物のシェルは保存文字列をそのまま PrivateExtractIconsW に渡す（ファイル トレースで確認）ので、展開は user32 側の仕事である。本物のゲストの ExtractIconExW は未展開文字列でアイコンを返すことを実測し、追随した。実測：スタート メニューの「プログラムのアクセスと既定の設定」（sp3res.dll,-1505）のアイコンが本物の歯車アイコンで表示される | なし |
| 0175 | user32: アイコンを縮小する際に色を面積平均する。create_icon_frame は要求サイズの画像がリソースに無い場合、色面を StretchDIBits の既定モード（BLACKONWHITE）で縮小しており、消える行と列が AND 合成されて色が黒く潰れていた（32x32 の画像しか持たないフリーセル／マインスイーパの小アイコンが黒いシルエットになった）。本物のゲストで実測すると、色面は覆う元ピクセルの面積平均（整数比では厳密なボックス平均、除算は切り捨て）であり、手動の StretchDIBits 既定モードはゲストでも移植側と同じ潰れた結果になるため、差は GDI の伸縮ではなくアイコン生成段にある。マスク面は AND 規則のままで一致する（見かけの差 5/256 は平均色がプローブの透明マーカーと衝突したもの）。変換は元画像を 1:1 で 32bpp 化してから面積加重平均し、失敗時は従来経路へ落ちる。実測：移植側の 16x16 フリーセル アイコンが本物の ExtractIconEx 結果と画素一致し、ゲーム サブメニューが本物と画素単位で一致 | なし |
| 0176 | user32: 同サイズのアイコン画像の選択を色数基準にする。CURSORICON_FindBestIcon は表示深度に最も近いビット深度の画像を選んでいたため、パレットだけが違う同サイズ変種（フリーセルのグループ 601 には 8 色の id2 と 16 色の id3 がある）では両者とも 32bpp 表示から等距離で先勝ちとなり、削減パレット版が選ばれてグレーが実値の 3/4 で描かれていた。本物の Windows 2000 の LookupIconIdFromDirectoryEx を合成ディレクトリ 14 ケースで実測すると、サイズ適合の中で bColorCount（0 は 256 以上）最大の画像が選ばれ、同点は先勝ち、ビット深度は関与しない（bColorCount が両方 0 なら 4bpp が 8bpp に、8bpp が 32bpp に順序だけで勝つ）。ゲッタが色数を併せて返すようにし、色パスの順位付けを色数にした。カーソル選択は不変。実測：合成 14 ケースと本物のフリーセル グループで本物と一致し、フリーセル／マインスイーパの小アイコンが本物と画素一致 | なし |
| 0177 | win32u: キャプション グラデーションの両側に 2 ピクセルの余白を置く。draw_caption_bar はグラデーションの端をアイコンの右端とキャプション ボタンの左端に置いていたが、本物の Windows 2000 では単色区間がアイコンの 2 ピクセル先まで伸び、ボタン側の単色区間もボタン範囲より 2 ピクセル遅れて始まる。幅の大きく異なる 2 つの窓（マインスイーパとソリティア）で実測し、開始・終了色、傾き、窓形状が同一のまま境界だけが両側とも正確に 2 ピクセル右にあることを確認。両境界を 2 ピクセルずらす。0180 の補間モデルと合わせて、移植側のグラデーションの台地部と終端が参照系と一致 | なし |
| 0178 | win32u: 埋め込みビットマップを持つサイズのグリフ計測で、黒箱と原点はビットマップから、前進幅はアウトラインから取る。本物の Windows 2000 の計測法（MS UI Gothic -11：U+30FC は 6x2・原点 (1,6)、セル送りはアウトラインの 9）で、Wine の freetype バックエンドには XP シェル向けに同じ分割の実装があったがゲートに WIN2K が無かった。ゲートへ WIN4WINE_SHELL_WIN2K を追加。実測：参照文字列の描画が画素一致になった | なし |
| 0179 | win32u: 等幅フォントの前進幅をグリフ単位にし、ビットマップ計測の黒箱を行方向にもインクへ切り詰める。変更 A：平均半角幅を丸めて 2 倍する等幅規則は Windows 2000 には無く、全角のセル送りは自グリフの設計前進を 1 回丸めたもの（MS Gothic -11 で U+30DE = 11 = ppem そのもの。規則では 12 になる）。WIN2K シェルでは 2 倍化を切る。半角もグリフ単位（'A' = 6 = round(5.5)）。変更 B：0178 の黒箱切り詰めは列方向だけだったが、本物は両軸ともインク箱（U+30DE のストライクは 10x10、インクは行 1..8・列 1..8 で GGO_METRICS は 8x8・原点 (1,8)）。行方向も切り詰める | なし |
| 0180 | win32u: グラデーション補間を四捨五入した固定ステップの DDA にする。GradientFill の水平・垂直補間は厳密な線形補間だったが、本物の Windows 2000（マインスイーパのキャプション、92 ピクセル区間 (10,36,106)→(166,202,240)）では len/4・len/2・3len/4 の位置で厳密補間が 1 階調明るすぎた（R 49/88/127 対 本物 48/87/126）。本物のサンプルから各チャンネルのステップ範囲を解くと四捨五入したステップになり（緑のステップは 462 で確定し、切り捨ての 461 は排除される）、step = round((v1-v0)/len)（0.5 は絶対値方向）、value = (v0 + pos*step) >> 8 で 92 列中 88 列が一致し、残り 4 列はグラデーション メッシュの対角付近で ±1 階調。初期版は切り捨てステップで 26 列が 1 階調暗くなったが、モデルを参照系ではなく式に照らして検証したため見落とした（訂正済み）。gradient_rgb_8888 と gradient_rgb_24 に適用。ディザ付き 555/8 経路と三角形（重心）経路は未実測のため不変 | なし |
| 0181 | win32u: GGO_BITMAP のグリフをストライクのセルではなくインク箱で返す。本物の Windows 2000（MS Gothic 11ppem）では U+30DE が 32 バイト（8x8・原点 (1,8)、セルは 10x10・(0,9)）、U+30FC が 4 バイト（7x1・(1,5)）、U+0041 が 28 バイト（4x7・(0,8)）を返すところ、Wine は全てセル全体（40 バイト・10x10・(0,9)）を返していた。インク箱を計算する共通ヘルパ trim_metrics_to_ink() を置き（0178/0179 の GGO_METRICS 側もこれを使うよう統一）、GGO_BITMAP でも寸法を切り詰め、get_mono_glyph_bitmap がストライク ビットマップを切り詰め後の箱へビット シフト付きで切り出す。太字合成フォントは対象外（ぼかし側が広がった箱を前提とする）。切り詰めが無い場合は従来とバイト同一。実測：GGO_BITMAP の結果が参照系と一致 | なし |
| 0182 | win32u: メニュー バーの配置と文字位置を Windows 2000 の形にする。実測（マインスイーパのメニュー バーとプローブ窓）：(1) バーの項目はメニュー領域の上端から始まり、余り行（SM_CYMENU - SM_CYMENUSIZE = 19 - 18）は下側にある。Wine のクラシック配置は余り行を上側に予約するため、GetMenuItemRect・押下時の沈み込み・ポップアップの接続点が全て 1 ピクセル低かった。(2) バーの文字は 18 ピクセルの項目矩形内で DT_VCENTER より 1 ピクセル高い（12 ピクセルのメニュー フォントでグリフ開始は item_top + 2、VCENTER では + 3）。素の DrawTextW DT_VCENTER は矩形高 16..24 の全てで本物と画素一致するため、差はメニュー描画自体にある。ポップアップ側の文字は現状で一致しており不変。WIN2K シェルで項目矩形を領域上端に置き、バーの文字を 1 ピクセル上げて描く。実測：メニュー バンドが画素一致し、ポップアップ接続位置も本物の y に一致 | なし |
| 0183 | win32u: 外部シェルの FontSmoothing 上書きを、全ての平滑化値で有効化する。本物の Windows 2000 では FontSmoothing=0 の太字 MS UI Gothic は二値のスミア（2 色）だが、Wine は 16 階調のグレーで描いていた。font_SelectFont がフェイスの aa_flags（fontconfig 由来の GGO_GRAY4）に落ち、通常ウェイトは GASP の拒否で救われていたが、太字・斜体の合成は antialias_fakes 有効時にその拒否を素通りする。セッション設定を fontconfig に優先させる win4wine の上書きは init_font_options の ClearType 分岐でしか武装しておらず、平滑化オフでは発火しなかった。外部シェルでは全値で武装する（ガンマ較正は平滑化オフで従来どおり）。実測：太字キャプション帯が二値（2 色・グレー 0）になり参照系と画素一致 | なし |
| 0185 | gdi32: EUDC を実装する（EnableEUDC / GetEUDCTimeStamp）。Wine には EUDC の機構が一切無く、gdi32 の EnableEUDC は FALSE を返すスタブ、win32u の NtGdiEnableEudc / NtGdiGetEudcTimeStampEx はスタブ、タイムスタンプ輸出はコメントアウトだった。本物の eudcedit.exe は保存経路で EnableEUDC の戻り値を見ており、失敗するとエラー ダイアログで保存が中断する（実測）。win32u にプロセス単位の EUDC 状態を持たせ、無効→有効の遷移で HKCU EUDC キー（プロセスの ANSI コードページの SystemDefaultEUDCFont）から登録フォントを読み込み（AddFontResource と同じ経路）、無効化→有効化のサイクルで再読み込みする（エディタが保存済みフォントを取り込む方法）。タイムスタンプは読み込み回数を数え GetEUDCTimeStamp の変更検出に使う。gdi32 は EnableEUDC を転送し GetEUDCTimeStamp / GetEUDCTimeStampExW を新設、wow64win に thunk 2 件、win32syscalls.h は tools/make_specfiles で再生成。NtGdiEudcLoadUnloadLink はスタブのまま。エディタの起動自体に要るレジストリ データ（Nls\Codepage の EUDCCodeRange と HKCU EUDC、本物実測）は製品側の植え込み（VERSION 37）で、このパッチは機構のみ。実測：クリーンな製品 prefix で編集→保存（EUDC.TTE と EUDC.EUF が Fonts に生成）→再起動→読み戻しまで完走。通常テキスト描画への字形差し替えは 0190 | なし |
| 0186 | mountmgr: FileFsDeviceInformation を実装する。Wine のハードディスク ドライバは FileFsVolumeInformation 等には答えるが、このクラスは既定分岐で STATUS_NOT_SUPPORTED を返していた。Windows 2000 のデフラグ コントロール（dfrgui.dll）は列挙する全ボリュームへこの照会を行い、失敗したボリュームを黙って落とすため、デフラグ画面のボリューム一覧が空だった（実測：全ボリュームで 0xC00000BB）。ボリューム自身の種別から答える：Characteristics は FILE_DEVICE_IS_MOUNTED を起点に、固定・リムーバブルは FILE_DEVICE_DISK、光学は FILE_DEVICE_CD_ROM＋リムーバブル メディア＋読み取り専用、フロッピーはフロッピー特性、ネットワークはリモート特性、ISO9660/UDF は読み取り専用（FileFsAttributeInformation が既に報告するものと一致）。CD-ROM とフロッピーには FILE_DEVICE_SECURE_OPEN も付ける。本物の実測値（固定 0x7/0x20、CD-ROM 0x2/0x123、フロッピー 0x7/0x125）と一致し、デフラグ画面にボリュームが並ぶようになった。分析・最適化の実行自体は未検証 | なし |
| 0189 | win32u: 既定キーボード レイアウトをユーザーの Preload 一覧から合成する。NtUserGetKeyboardLayout はレイアウト未設定のスレッドへ get_locale_kbd_layout() のフォールバックを使い、Wine は (locale, locale) と合成していた。Windows のセッション既定は Keyboard Layout\Preload の先頭エントリで、HKL への合成は LoadKeyboardLayout の KLID 合成と同じ規則：高ワードにデバイス ID を持つ KLID（IME や別名レイアウト、例 MS-IME 2000 の E0010411）はその ID を HKL の高ワードに保持し、Keyboard Layouts 表のエントリが「Layout Id」を持つ場合は 0xf000｜(id & 0xfff) になる。Preload が IME レイアウトを指す日本語セッションでも移植側は HKL 04110411 を返し続け、ImmGetIMEFileName が空になり、現レイアウトの解決をゲートにする internat.exe のトレイ アイコン登録が一度も Shell_NotifyIcon を呼ばなかった（シェルの +relay 全量で実測）。get_locale_kbd_layout() が HKCU の Preload「1」を読み上記規則で合成し、使えるエントリが無い場合のみ従来のフォールバックに戻る。文書化された Windows の挙動のため無条件（高ワードの無い通常の Preload では合成結果は従来と同一）。実測：本物の Keyboard Layouts 表を製品が植えた状態で GetKeyboardLayout(0) = E0010411、ImmGetIMEFileName = imejp.ime と本物に一致し、IME ペン アイコンが本物と画素一致でトレイに出る | なし |
| 0190 | win32u: 通常テキスト描画へ EUDC 字形を差し替える。0185 は EnableEUDC で登録フォントを読み込むが、Wine のテキスト経路にはグリフ単位のフォールバックが無く、通常描画に外字は一切出なかった。本物の Windows 2000 での実測（MS UI Gothic、描画済み字形 U+E030 を 1 つ持つ登録済み既定 EUDC フォント）：(1) EnableEUDC を呼ばないプロセスでも差し替わる（セッション既定は有効、FALSE でプロセス単位に外せる）。(2) 差し替え後の前進はセル高換算 round(adv × H / (winAscent + winDescent))（2048 × 24 / 1448 = 34）。子フォントへの正の lfHeight 指定が Wine の freetype ローダではちょうどこの要求になる。(3) 前進も輪郭も無いコードポイント（エディタ形式の未登録点）はテキスト経路では差し替えず基準フォントが処理する（生の GGO 照会には EUDC の 0 寸法が見える）。(4) ラスタライザはインクをフォントの上昇/下降帯に制限する（採取フォントの唯一の字形は帯の上にあり、前進だけが効いて何も描かれない）。実装は、全ての文字ベース経路（描画・幅・ABC・TextExtent）が通る単一の合流点 get_glyph_index_linked に差し込み、差し替えと寸法を常に対にした。U+E000–F8FF について「EUDC」フェイスから作った子フォント（基準フォントのセル高で実現、印付きで通常の子ループからは除外）を先に引き、前進が無く寸法が名目 1x1 以下の候補は棄てる。アウトライン側では差し替え字形のインクを子の上昇/下降帯で切り取る。既定有効の初期化はフォント ロックを取らない syscall 入口での遅延初期化。GetGlyphIndices は Wine ではリンクしない既存仕様のまま不変。実測：本物ゲストと A/B し、未登録点のフォールバック、U+E030 の前進と無描画が一致。帯域内に字形を持つ合成フォントでは両側とも描画（本物 black 3/9、移植 3/8、グリフ原点 y 一致）。分類済み残差：前進が一部の高さで本物より 1 小さい（+lfHeight 実現が整数 ppem に丸めるため。本物は分数スケール）、帯域外字形の GGO 生バッファ表現差（本物は未クリップのラスタに名目 1x1 寸法、移植は 0/0x0。テキスト描画の見え方は一致） | なし |
| 0191 | win32u: フォントに無い文字へ既定文字の字形を代入する。本物 Windows 2000 での実測（MS UI Gothic／MS Gothic／MS PGothic／MS Mincho、h31probe 群）：2K 時代のフォントは全て OS/2 v1 で usDefaultChar フィールド自体が無く、本物は日本語フォントでは tmDefaultChar＝0xFF65（CP932 の既定文字＝半角カナ中点）、西欧・シンボル フォントでは 0x1F を返す。欠落文字については GetGlyphIndices（マーク無し）が U+FF65 のグリフ番号を返し、GGO・テキスト配置ともその字形を使う（MS UI Gothic -24 で前進 11・abc 4,3,4・3x3 の点、描画画素まで本物と一致）。Wine は glyph 0 を丸ごと使い、全角幅＋.notdef の箱になっていた（H31）。freetype の既定グリフ取得と TEXTMETRIC で usDefaultChar が無く JIS コードページ（ulCodePageRange1 bit 17）を主張するフォントの既定文字を U+FF65 とし、get_glyph_index_linked はリンク鎖のどこにも無い文字へ基準フォントの既定グリフを代入する（既定グリフが 0 のフォント＝実測した西欧フォント全てでは無変化）。分類済み残差：変換可能で字形だけ無い DBCS 文字（U+E000）のテキスト配置は本物が U+30FB の寸法を使う点（移植は U+FF65 で統一、前進差は UI Gothic で 1px・MS Gothic で半セル）、ビットマップ字形の GGO 寸法報告の 1px 級の差（描画画素は一致） | なし |
| 0193 | shell32: 外部シェル時は共通プロファイル変数の展開を Windows 2000 の形にする。本物実測：ProfileList は ProfilesDirectory＝%SystemDrive%\Documents and Settings、AllUsersProfile＝All Users、DefaultUserProfile＝Default User を持ち、Public／ProgramData 値自体が存在しない。Wine の _SHExpandEnvironmentStrings は %ALLUSERSPROFILE%／%PUBLIC% を ProfileList の "Public" 値（不在なら C:\users\Public を植え込んで）から、%ProgramData% を "ProgramData" 値（不在なら植え込み）から展開するため、Vista 配置が前提になっていた。外部シェル時は両者とも ProfilesDirectory＋AllUsersProfile（既定 "All Users"）へ展開し、Public／ProgramData 値の読み取り・植え込み自体を行わない（植え込まれた ProgramData 値は ntdll の環境構築が ALLUSERSPROFILE より優先してしまうため、セッション環境の汚染源にもなっていた）。H32（プロファイル配置）のパッチ側 | なし |
| 0194 | shell32: 外部シェル時は Shell Folders だけに在る値を引けるようにする。本物ではユーザー／共通の「管理ツール」が User Shell Folders に無く Shell Folders にだけ在り、本物 shell32 はそれを解決する（本物ゲストで SHGetFolderPath(CSIDL_COMMON_ADMINTOOLS) が All Users 配下の絶対パスで成功することを実測）。Wine の _SHGetUserShellFolderPath は User Shell Folders しか読まず、失敗すると植え込んだ Shell Folders 側の値まで見ない。外部シェル時に限り、User Shell Folders で引けない場合 Shell Folders キーへフォールバックする（REG_EXPAND_SZ は展開する）。H32 のパッチ側 | なし |
| 0195 | wineboot: 外部シェル時のセッション環境（Volatile Environment）を本物に合わせる。本物ゲストの cmd の `set` 実測：ALLUSERSPROFILE＝C:\Documents and Settings\All Users が在り、HOMEPATH はローカル プロファイルで裸の「\」、LOCALAPPDATA 変数は存在しない（Vista 以降の追加）。Wine は ALLUSERSPROFILE を設定せず、HOMEPATH にドライブ以下のプロファイル パスを入れ、LOCALAPPDATA を書いていた。外部シェル時は ALLUSERSPROFILE を共通 AppData の親（All Users プロファイル ルート）から設定し、HOMEPATH＝「\」とし、LOCALAPPDATA を書かない。H32 のパッチ側 | 本物のプロセス環境では TEMP／TMP が 8.3 形（C:\DOCUME~1\…）で現れるが、移植はレジストリの展開形（ロング形）のまま（cmd の `set` 表示だけの差。実フォルダは一致） |
| 0196 | ntdll/wow64: 外部シェル時に NtPowerInformation の SystemPowerPolicyAc／Dc を実装し、WoW64 サンクが同レベルと Verify 系を転送する。本物 powrprof の GetCurrentPowerPolicies はこの呼び出しから現在のポリシーを組み立てるため、未実装だと電源オプションのスキームが「不明」になりタイムアウト欄が空になる。合成規則は本物ゲストのレジストリ blob とカーネル出力のフィールド単位照合で確定（リビジョン・電源／スリープ／蓋アクション＝ユーザー グローバル、アイドル系・各タイムアウト＝現行ユーザー スキーム、スリープ上下限・スロットル＝マシン スキーム、WinLogonFlags＝定数 1、放電ポリシーは EventCode にレベル番号を合成）。併せて SystemPowerCapabilities のセミスタブを本物実測（S1 なし・S3/S4/S5 あり・休止ファイルなし・スロットルなし・RtcWake＝休止・名前付きフィールド外はゼロ埋め）に合わせる。H33 のパッチ側 | 本物ゲストとの Ac 出力の差分は 232 バイト中 16 バイトで、全て平台の実行時状態由来（MinSleep／ReducedLatencySleep の S1→S3 引き上げ、放電ポリシー 0 の MinSystemState の休止→S3 と Flags 下位バイト、OptimizeForPower、MinThrottle、予約領域の未初期化値）であり保存ポリシーではないため再現しない |
| 0197 | shcore: IsOS のエディション判定を製品タイプとスイートマスクから決める。従来の Wine 実装は OSVERSIONINFOEX の wProductType／wSuiteMask を一切見ず、Windows 2000 サーバー系のチェックが NT 5.0／5.1 の全システムで真、汎用サーバー系が NT の全システムで真になり、ワークステーションでも Server／Advanced Server／Datacenter が同時に成立していた。本物（SHLWAPI 序数 437 が転送）では Professional で真になるのは OS_NT、OS_NT4ORGREATER、OS_WIN2000ORGREATER（両綴り）、OS_WIN2000PRO のみ（プローブで 0〜25 を全数実測）。WIN2000* 系は 5.0 限定で製品タイプを鍵とし、Advanced／Datacenter の段階は VER_SUITE_ENTERPRISE／VER_SUITE_DATACENTER、Terminal は VER_SUITE_TERMINAL から取る。OS_PROFESSIONAL／OS_HOME は 5.1 ワークステーションの VER_SUITE_PERSONAL 分割、汎用サーバー系は 5.0 を除外、OS_FASTUSERSWITCHING は XP ワークステーション限定（従来は無条件に真）。可視症状は本物 logon.scr のエディション バナーで、移植側は Datacenter Server、本物は Professional を表示していた（H35） | OS_DOMAINMEMBER は参加状態であって版数事実ではないため従来の FIXME のまま（未実測） |
| 0199 | shell32/wineboot: 共通フォルダの展開とセッション環境を Win2k に限定する | Windows 2000 セッション |
| 0200 | ntdll: 電源ポリシーの照会・更新で権限と入力の検証を行う | Windows 2000 セッション |
| 0201 | win32u: GradientFill の補間（0180）の結果をクランプする。0180 の丸め蓄積は int のまま BYTE へキャストしており、長い行では 0→65535 で 312→56 のような折り返し、逆方向は負方向の折り返しが起きる。本物実測の「ステップは四捨五入」モデルは変えず、>>8 の前に [0, 0xffff] へ飽和させる。gradprobe2 でキャプション行の 1/4 点が本物と一致（48/87/126）し、折り返しケースが単調になることを確認。 | 小さい dv が長い行でステップ 0 になり平坦になる観察は、本物実測モデル（蓄積の四捨五入）自体の性質として残す |
| 0203 | win32u: EUDC の再有効化でフォント ファイルを再読み込みする。0185 の eudc_load_font は登録パスが同じだと読み込みを省いていたが、外字エディタの保存手順は「無効化→同じパスを書き換え→再有効化」であり、その再読み込みが起きなかった。本物ゲスト実測（eudcprobe8）：EnableEUDC(FALSE) で代替が止まりファイルのマッピングが解けて書き換え可能になり、EnableEUDC(TRUE) で新しいファイルの字形が描画される。パスの同一性で省かず、旧リソースを外して読み直し、タイムスタンプも数える。移植側でも同じ手順で MOD 字形（GGO サイズ 16、本物と一致）が現れることを確認。 | 既存の実現済みフォント（HFONT）が旧字形を保持する点は本物でもセッション単位の読み込みとして観測された範囲であり、新規実現が新しい字形を取ることが本修正の範囲 |
| 0204 | win32u: SPI_SETMOUSESPEED の値を pvParam から取る。速度（1..20）は pvParam で渡り uiParam は 0 でなければならないが、ディスパッチは val（uiParam）を uint エントリのセッタへ渡していたため、設定は常に MouseSensitivity "0" を書いて成功を返していた。移植側実測（spiprobe、2026-11-17）：SET 14 が TRUE を返しても GET は 0 のままでレジストリも "0"。本物マウス アプレットの適用が常に 0 になる原因（H61）。同ファイルの set_dword_entry が既に使う PtrToUlong(ptr) の流儀に合わせる | なし（本物 Windows の仕様どおりの値の受け渡し） |
| 0205 | user32: LR_LOADTRANSPARENT の「最初の画素」を RLE ストリームから復号する。BITMAP_Load は画素データの先頭バイトを最初の画素として DIB_FixColorsToLoadflags へ渡していたが、RLE では先頭バイトはランの長さであり、置換されるのはラン長が偶然指すパレット エントリだった。本物 sysdm.cpl のコンピュータ画像は 4bpp BI_RLE4 で、最初のランはパレット 13（マゼンタ）×118 画素。本物実測（transpprobe3、2026-11-17）：LR_LOADTRANSPARENT で 13 が COLOR_WINDOW に、LR_LOADMAP3DCOLORS 併用で COLOR_3DFACE に置換され、画像はダイアログ面色に乗る。移植側は全フラグ組合せで 7（118>>4）が置換されマゼンタが残った（transpprobe4、リソース／通常ロード／ファイルの全経路で raw 画素まで確認）。何も描かないエスケープ（行末・デルタ）を読み飛ばして最初の画素を取り出し、既存の詰め方で渡す。非圧縮ビットマップの先頭バイト挙動は不変（H63） | RLE ビットマップ一般に効く修正で、対象は sysdm 以外の RLE 資産にも及ぶ。行末エスケープから始まる病的ストリームの本物挙動は未測定 |
| 0206 | setupapi: クラス画像リスト一式（SetupDiGetClassImageList／ExA／ExW／GetClassImageIndex／DestroyClassImageList）を実装する。本物実測（classprobe、参照ゲスト）：リストは Control\Class の列挙順にクラス毎 16x16 画像 1 枚（参照導入では 37 クラス＝index 0..36）＋末尾に状態画像 3 枚（setupapi.dll アイコングループ 500/501/502）で計 40 枚。アイコンの出所は各クラスの Icon 値：負数はアイコンファイル（IconPath があればそのファイル、無ければ setupapi.dll）のリソース ID、非負数は Installer32 のモジュールのアイコン（リソース ID を先に、無ければインデックス。MEDIA の 3004 は mmsys.cpl の実リソース、モデムの 0 は mdminst.dll のインデックス 0 として裏取り）。読めないクラスも位置は占め代替画像になる。GetClassImageIndex は未登録 GUID に対して Unknown クラス（{4D36E97E…}）の位置を返す。GUID→index 表は Reserved に保持し Destroy で解放。遠隔マシン名は拒否 | アイコン資産は 0207 で本物化した（以下参照）。FloppyDisk の Icon=102 は syssetup.dll のグループ102、Ports の Icon=-23（setupapi.dll の −23）と Q6（astra-bitmap1201、裏取り済み）で確定。Icon 値なしのクラスは位置 13 MultiFunction |
| 0207 | setupapi: 利用者の Windows 2000 メディアから取り出した setupapi.dll をデータとして読み、デバイスクラスと状態のアイコンに使います。win2k prefix の C:\win2k\res\setupapi-win2k.dll に配置し、システム側の Wine SetupAPI は置き換えません。明示的な IconPath があるクラスではそれを優先します | Windows 2000 シェルのみ。抽出時にアイコン画像をソースへ埋め込みません。RT_BITMAP 1201 由来の画像や、32×32 画像の縮小規則は H64 の残課題です |
| 0208 | ntdll: 夏時間の日付を持たないゾーンについて、稼働中のタイムゾーン情報の daylight 側を折り畳む。find_reg_tz_info は一致した登録項目をそのまま返していたが、本物 Windows 2000 が東京ゾーンについて保持する TimeZoneInformation は、項目の TZI 塊が DaylightBias −60 を持つにもかかわらず DaylightBias=0 で DaylightName は標準名と同一である（参照ゲストで実測、2026-11-18）。本物 timedate.cpl は返り値の id が TIME_ZONE_ID_STANDARD のときだけ標準名を表示し、それ以外（DST 無しの UNKNOWN を含む）では夏時間名を表示するため、移植側ではタブ1のフッタが「東京 (夏時間)」になっていた。StandardDate・DaylightDate の月が共に 0 の項目に限り DaylightBias を 0 にし標準名を夏時間名へ複写する。DST の日付を持つゾーンは不変（H67） | 更地 prefix（v64）で検証：GetTimeZoneInformation のプローブが本物と同一（id=0、Bias −540、StandardBias 0、DaylightBias 0、標準名＝夏時間名）。本物 timedate.cpl のタブ1フッタは「現在のタイム ゾーン： 東京 (標準時)」、タブ2は本物東京項目「(GMT+09:00) 大阪、札幌、東京」を選択し世界地図も描画される（項目自体は VERSION 60 で植えた本物 Time Zones 木による）。残差：本物の Set 経路が稼働情報をどう保存するかは未追跡で、対象は読み取り側の合成のみ |
| 0209 | comctl32: Wizard97 のページ切り替えで背景とバナーを再描画する | Windows 2000 専用ビルド |
| 0210 | setupapi: クラスのインストール パラメーターを解除できるようにする | Windows 2000 専用ビルド |
| 0211 | ntdll: 電源の設定画面から電源設定を検証できるようにする | Windows 2000 セッション |
| 0212 | デスクトップ: 壁紙やパターンの変更時に背景を更新する | Windows 2000 セッション |
| 0213 | ntdll: 通知領域に 24 ビットのイメージ リストを使う | Windows 2000 セッション |
| 0214 | win32u: タスクバーを段単位でリサイズする際にポインターの移動量を保持する | Windows 2000 セッション |
| 0215 | win32u: タスクボタンに実行ファイルのアイコンを使う | Windows 2000 セッション |
| 0216 | ntdll: クイック起動のアイコンで縁の透過を維持する | Windows 2000 セッション |
| 0217 | shell32: 入力方式の状態を共有するセッションで fcitx の表示を使う | Windows 2000 セッション |
| 0218 | loader/server: 専用 Wine のプロセス起動を外部シェルのセッションに限定する | Windows 2000 セッション |
| 0219 | win32u: 画面設定に Windows 2000 が扱える表示モードを返す | Windows 2000 セッション |

## 並び順の考え方

まとまりは「opt-in の要らない修正 → XP の部品が呼ぶ API → 外部シェルの基盤 → bridge との連携 → ウィンドウ → 文字と画素 →
コントロール → uxtheme → Wayland のセッション → ReactOS のシェル → Windows 7 のシェル（API と Wine の修正 → 版 4 のテーマ →
セッション → 見た目）→ Windows 7 のための仕組みを使う XP と ReactOS の細部 → Windows 2000 のシェル」の順です。同じまとまりの中では、後のパッチが前のパッチのコードを使う順にしてあります
（例: 0070〜0072 は 0069 の枠の描画を前提にしています）。新しいパッチもまとまりに合う位置に入れ、末尾に溜めません。

## 書式

- ファイル名は `NNNN-<DLL>-[external-][win7-]<内容>.patch` です。`external` は opt-in のときだけ効くもの、`win7` は Windows 7 の
  シェルのためのもの（`external-win7` は `WIN4WINE_SHELL=win7` のときだけ効くもの）に付けます。いくつもの DLL にまたがるものは `dlls` にします。
- 先頭は `From:` と `Subject: [PATCH] <DLL>: <内容>` です。本文は英語で、次の項目のうち必要なものを書きます。
  - `Purpose:` 目的
  - `XP behavior:` / `Windows behavior:` 実際の XP や Windows 7（参照用の VM で、公開 API と画面）で測った挙動
  - `Wine before:` 変更前の Wine の挙動と、その原因
  - `Change:` 変更の内容
  - `Evidence:` 根拠になる試験（`tests/`）や測定
  - `Scope:` 効く範囲（opt-in の有無、対象のウィンドウやクラス）
  - `Old patches:` 最初の整理（2026-10-10）より前の番号
- 本文の後に `---` と diffstat、`git diff` の形の差分を置きます。

## パッチを足すとき

- まとまりに合う位置に入れ、番号を振り直します。既存のパッチを直す変更は、そのパッチに含めます。
- XP のシェルのための挙動は `win4wine_external_shell()` で限ります。文書化された Win32 の挙動の修正で、普通の Wine の
  アプリにも正しいものは、opt-in にしません（0001〜0015 と同じ扱い）。
- 未改変の Wine 11.0 に、`python3 wine/patch-state.py <ソース> wine/patches --apply --profile win2k` で
  共通パッチと Win2k 用パッチが順に当たることを確かめます。Win2k 専用ビルドのローダーと
  wineserver は、Win2k セッションの opt-in がある場合にだけ Wine プロセスを起動します（0218）。
- WoW64 のビルドでは PE のモジュールが i386 と x86_64 の両方になります。プロセスの間で受け渡す構造体は、handle の幅と
  大きさを固定してください（0034）。Unix 側の浮動小数点の結果は、32bit と 64bit で同じ丸めになるようにしてください（0033）。
- 新しいファイルを加えたときや、並びを整理した後は、新しいソースとビルドディレクトリで configure からビルドして確かめます。
  使い回したビルドディレクトリでは、Makefile の一覧の漏れや古いオブジェクトに気づけません。
