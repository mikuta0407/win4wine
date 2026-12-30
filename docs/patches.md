# Wine のパッチ

`wine/patches/` には、未改変の Wine 11.0（`wine/upstream.env` の commit）に上から順に当てる 655 本のパッチがあります。
当てるのは `wine/build.sh` で、実際の適用は `w4w patch-state` が行います（途中まで当たったソースにも、足りない分だけを当てます）。

番号の付け直しや、以前の番号との対応表は [history/patch-history.md](history/patch-history.md) にあります。
古い記録に出てくるパッチ番号は、書いた時点の番号なので、そちらで読み替えてください。

## opt-in（`WIN4WINE_EXTERNAL_SHELL`）

XP のシェルのための変更は、環境変数 `WIN4WINE_EXTERNAL_SHELL` があるプロセスでだけ効きます。セッション（`session/supervisor.c`）と
prefix の補助ツールがこの変数を設定します。同じ Wine で普通の Windows のアプリを動かしても、挙動は変わりません。

- 判定は 0019 が加える `include/wine/win4wine.h` の `win4wine_external_shell()` に 1 つにまとめています。
  ntdll は Rtl の関数で、wow64.dll（0023）は ntdll の関数で同じ変数を読みます。
- opt-in なしで効くのは、文書化された Win32 の挙動の修正（0001〜0018、0084、0085、0086、0091、0149〜0151、0222〜0224）、普通のアプリの見た目と動作を変えない 0025・0026、
  Windows 7 のシェルが呼ぶ API と Wine の修正（0094〜0112）の多くと、版 4 のスタイルでだけ効くテーマの修正（0114〜0120）です。
- 0024 は `WIN4WINE_SESSION_REQUEST` があるときだけ効きます。
- 0090 は、さらに `WIN4WINE_FOLDER_SHELL` があるときだけ効きます（ReactOS のシェルのセッションだけが設定します）。
- ReactOS のシェルのセッションは `WIN4WINE_SHELL=reactos` も設定します。0067 はそのとき、XP のための部品の差し替えをしません。
- 「XP のセッション」と書いたものは、`WIN4WINE_EXTERNAL_SHELL` があって `WIN4WINE_SHELL` が無いとき（XP のシェルのセッション）だけ効きます。ReactOS と Windows 7 のシェルには影響しません。
- Windows 7 のシェルのセッションと見た目（0121〜0138）の多くは、`WIN4WINE_EXTERNAL_SHELL` があって `WIN4WINE_SHELL=win7` のときだけ効きます（どこまでかは表の opt-in の欄にあります。0121 は wineserver が起動したときの環境で判断します）。シェルの種類の判定は、0019 のヘッダーの `win4wine_shell()` 一つにまとめています。
  0123 はそのとき 0079 と 0080 の XP のための置き換えをしません。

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
| 0016 | user32: SetSysColorsTemp（そのプロセスだけの一時的なシステムの色とブラシ。GetSysColor・GetSysColorBrush がそれを返す）。XP の画面のプロパティが配色の見本を描くのに使う（AshesTom）。win32u が描くもの（DrawCaptionTemp など）にも届くのは 0391 | なし |
| 0017 | winmm: PlaySound のサウンドのパスの環境変数を展開する（XP のサウンドの設定は `%SystemRoot%\media\...`）。XP の起動・ログオフ・エラーなどの音が鳴る（AshesTom）。パスの無いファイル名（Windows 2000 のサウンドの設定は `chord.wav`）は、ほかで見つからなければ Windows ディレクトリの Media から開く（Windows と同じ） | なし |
| 0018 | kernelbase: GetGeoInfo の GEO_FRIENDLYNAME と GEO_OFFICIALNAME に国の英語名を返す。XP の「地域と言語のオプション」が開く（AshesTom） | なし |

### 外部シェルの基盤（0019〜0024）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0019 | include: opt-in と、セッションのシェルの種類（XP・Windows 7・ReactOS・Windows 2000）の判定を加える | — |
| 0020 | explorer: シェルのウィンドウと endpoint を外部のシェルに任せる | あり |
| 0021 | kernelbase: explorer.exe の名前を、名前を変えた XP のシェルに解決する。Windows 7 のシェルには自分の名前を explorer.exe と答える（スタートメニューのよく使うプログラムの一覧は explorer.exe でしか出ない） | あり |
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
| 0033 | winex11: CS_DROPSHADOW の窓の下に XP の影を描く（画面を読めない Xwayland では、透明度つきの黒い窓で描く）。窓の領域（window region）を持つポップアップ（通知領域のバルーンなど）は、その形に合わせた 1 つの影の窓にする（バルーンの影が吹き出しの先の下に離れて出ていた。LunaticOS） | あり |
| 0034 | shell32: 通知領域のアイコンを XP の形式で送る | あり |
| 0035 | winex11: XIC を作る前に指定された変換位置を覚え、on-the-spot の入力でもキャレットの行の下端を入力メソッドに渡す（候補の窓を入力欄の下に出す）。Xlib は on-the-spot の XIC の位置を作るときには受け取らないので、作った直後に設定し直す（以前はメモ帳などの最初の候補の窓が窓の左下に出ていた） | あり |
| 0036 | imm32: 消えた IME の UI の窓を作り直す（XP の「ファイル名を指定して実行」の 2 回目から、変換中の文字が出なかった） | あり |
| 0037 | win32u: X が見えるようにした窓の部分を、すぐ画面に出す（ドラッグした窓の下の窓が、次のメッセージまで黒いままだった） | あり |
| 0038 | win32u: 窓のドラッグを EVENT_SYSTEM_MOVESIZESTART/END と `Win4WineSizeMove` で知らせ、寄せた窓を引き剥がすと元の大きさに戻す。`WIN4WINE_WINDOW_SNAP=1` では最大化した窓もドラッグで元の大きさに戻す（proxy の窓の寄せ。`window_snap` のときだけ使われます） | あり |
| 0039 | winex11: メモリー DC を作るたびに X に送り出さない（GC を作る要求は、それを使う要求と一緒に出ます。テーマの描画はメモリー DC をいくつも作るので、そのたびに X サーバーを起こしていた） | あり |
| 0040 | winex11: X のフォーカスを失ったとき、マウスのキャプチャを持つ窓に、ポインターの位置での外側のクリックを渡す（Windows は前面のアプリの外のクリックをキャプチャの窓に渡し、コンボ ボックスの一覧が閉じる）。アプリ自身のタスクバーのボタンを押すと、開いた一覧が閉じなかった | あり |
| 0041 | riched20: IME の変換中の文字を、選択の色ではなく Windows と同じ下線で表示する（未変換は波線、変換中の文節は太線、ほかの文節は細線。カーソルは変換中の文節の後ろ。Windows 7 の検索欄と画素で同じ） | あり |
| 0042 | winex11: 外部シェルのデスクトップの窓（シェルの窓）は、フォーカスを受けても X で一番上にしない。窓を閉じたときに XP のタスクバーが隠れて、デスクトップが閉じて開き直したように見えていた（AshesTom） | あり |
| 0043 | win32u: XP と Windows 7 のセッションの入力言語を HKCU\Keyboard Layout\Preload（と Substitutes）から読む（GetKeyboardLayoutList、既定の配列、ほかの言語への ActivateKeyboardLayout）。XP と Windows 7 の「テキスト サービスと入力言語」で入力言語を変えられ、セッションがそれを保つ（キーは session/keyboard.c が同じ値から XKB を設定）。LoadKeyboardLayout は名前どおりの配列を返し、SPI_SETDEFAULTINPUTLANG と UnloadKeyboardLayout は成功する（前は入力言語を変えるたびに「既定の入力言語は変更されませんでした」、削除で「使用中のため削除されませんでした」と出ていた）。Preload の最初の値は無いときだけ書く（Wine 全体）。Windows 2000 の「地域のオプション」（入力ロケール）も同じ値を使う | あり（XP、Windows 7 と Windows 2000 のセッション） |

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
| 0051 | win32u: ほかのプロセスの窓の SetWindowPlacement（窓のスレッドに送って設定させる）。XP と Windows 7 の「デスクトップの表示」（タスクバー、右端のボタン、クイック起動、Win+D）が、最小化した窓を 2 回目に元に戻す。呼んだ側のプロセスが前面なら、戻した窓を前面にする（Windows では呼んだ側が前面の権利で戻す。Wayland のセッションでスタート ボタンが前面に残っていた）（実機で確認）。フォアグラウンドを持っていたプロセスは、SetWindowPlacement が続く間（2 秒）フォアグラウンドを渡す権利を保ち、自分の窓を最小化から戻すときもその窓をフォアグラウンドにする。Show Desktop の 2 回目は下から順に窓を戻してそれぞれアクティブにするが、最初に戻った別プロセスの窓がフォアグラウンドを取ると、残りはアクティブにならずに戻り、重なり順が入れ替わっていた | あり |
| 0052 | user32, win32u: XP と Windows 2000 の最小化・最大化・元に戻すときのタイトルバーのアニメーション（DrawAnimatedRects の IDANI_CAPTION、タスク バンドとの間を 200 ms で動く）。SPI_GETANIMATION と SPI_SETANIMATION は WindowMetrics\MinAnimate を読み書きする（Windows と同じく既定はオン。Wine 全体）（AshesTom） | あり（XP と Windows 2000 のセッション） |

### 文字と GDI の画素（0053〜0064）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0053 | win32u: 白黒の文字の送り幅を測った値にする | あり |
| 0054 | user32: DrawText の中央揃え、折り返し、下線を XP に合わせる | あり |
| 0055 | win32u: クリップ中の HALFTONE の座標の対応を保つ | あり |
| 0056 | win32u: TransparentBlt の拡大縮小を XP に合わせる。XP・Windows 7・Windows 2000 のシェルでは、DIB の StretchBlt・AlphaBlend・DrawIconEx も、各画素の中心の下の元の画素を取る（3 台の実機で測った 8 通り。前は 16 から 20 で 0 1 1 2 となり、120 DPI のタイトル バーの 16x16 のアイコンが崩れていた） | あり |
| 0057 | user32: クラシックの caption の記号の大きさと位置を XP に合わせる | あり |
| 0058 | user32: アイコンのアルファの乗算を XP に合わせる | あり |
| 0059 | conhost: 2 バイトの文字に 2 升を使う | あり |
| 0060 | win32u: まだ描かれていない最上位の窓から下の画面を見せる | あり |
| 0061 | win32u: system DPI で描き、アイコンの大きさを XP に合わせる。XP のシェルでは WindowMetrics のフォントを system DPI のピクセルで持つ（XP と同じ。DPI を変えると XP の themeui.dll が直すので、96 DPI で持つと二重に広がり、120 DPI で題名のフォントが -20 になっていた）。`tests/window-metrics-dpi.c`。Windows 2000 と XP のシェルでは、Windows と同じく：DPI はコンピュータのもの（font.inf が書く Hardware Profiles の LogPixels）を先に読む、ウィンドウの寸法は設定したときの DPI の twip で持つ（18 ピクセルは 96 DPI で -270、23 ピクセルは 120 DPI で -276）、Windows 2000 のフォントも system DPI のピクセル、小さいアイコンはキャプションのボタンの幅（高さのほうが低ければ高さ）から。120 DPI のストック フォントは 120 DPI のビットマップ フォント（8514*.fon・j8514*.fon など。DPI を変えると FONTS.FON などの値を 96 DPI のファイルに書き戻していた）で、幅も広げる（System・Terminal・FixedSys は 22x10）。日本語のストック フォントの LOGFONT も実機と同じ（「画面のプロパティ」のフォント サイズを変えて再起動した後の nm.exe と sf.exe が、Windows 2000 と XP の実機と 96・120 DPI で一致） | あり |
| 0062 | win32u: XP の ClearType（`FontSmoothingType` が 2）を、XP と同じく描いて測る。fontconfig と X の設定より prefix の設定を優先する、埋め込みビットマップのある大きさ（MS UI Gothic の 22 ピクセルまで）は標準と同じに描く、ほかは横を 6 倍にして白黒で描き、サブピクセルごとに 6 つのサンプルを数える（7 段階。ガンマ 2.2）、字幅は標準と同じ白黒の字幅（ClearType にしても行の長さが変わらない） | あり |
| 0063 | win32u: XP と Windows 2000 のセッションで、埋め込みビットマップのある大きさ（MS UI Gothic 9pt など）の文字の黒い部分（ABC 幅）をビットマップの点から求める（送り幅はアウトラインのまま）。XP と同じ ABC 幅になり、エディットの余白も XP と同じになる（Windows 2000 も同じ測り方。yuyukkuri さんの PR #14 の 0178） | あり（XP と Windows 2000 のセッション） |
| 0064 | win32u: XP のセッションの擬似太字（太字の無いフォント）を XP と同じく右に 1 画素太くする（コントロール パネルの「作業する分野を選びます」、スタートメニューの利用者名、ようこそ画面）（AshesTom） | あり（XP のセッション） |

### コントロール（0065〜0068）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0065 | user32: クラシックの押しボタンの理想の大きさを測る | あり |
| 0066 | user32, comctl32: スタートボタンを XP と同じく描き、大きさを決める。通知領域の山形のボタン（シェブロン）も、テーマ付きのボタンの背景を WM_CTLCOLORBTN のブラシで塗りつぶさない（丸い Luna の画像の周りに灰色の四角が出ていた）（シェブロンは LunaticOS） | あり |
| 0067 | user32, comctl32: XP のシェルのコントロールを Wine のテーマ付きの実装で作る | あり |
| 0068 | comctl32: テーマ付きのチェックボックスとグループボックスの文字の位置を XP に合わせる | あり |

### uxtheme（0069〜0087）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0069 | uxtheme, user32: テーマ付きのウィンドウの枠を描く | あり |
| 0070 | uxtheme: caption の形で窓の形を決める | あり |
| 0071 | uxtheme, user32: Luna の枠を必要な部分だけ描き直す | あり |
| 0072 | user32, uxtheme: caption のヘルプボタンを出して追う | あり |
| 0073 | uxtheme: テーマ画像の拡大縮小、配置、選び方を XP に合わせる（拡大縮小は部品を 32 bpp に 1 回写し、画素を拾う）。XP のセッションでは、余白の間に元の画像の行が無い部品を余白より大きく描くとき、XP と同じく余白を比率で広げる（シルバーの最大化したタイトル バーが、120 DPI や大きいフォントで帯のように透けていた。tslmy さんの PR #46、#43）。縮めるとき、境目にかかった画素は XP と同じく右の列（行は上の行）を取る（ダイアログの 3 px の枠が 1 列違っていた） | あり |
| 0074 | uxtheme: テーマ画像のアルファの乗算を XP に合わせる | あり |
| 0075 | uxtheme: SetWindowTheme で窓ごとのテーマの変更番号を送る | あり |
| 0076 | uxtheme: 日本語の XP の Luna の字体の設定（prefix にあるもの）を使う | あり |
| 0077 | uxtheme: 地域版の msstyles の文字列表にある値を使う | あり |
| 0078 | uxtheme: スタートメニューの利用者名の連続した影を描く | あり |
| 0079 | uxtheme: タスクバーの子のテーマ付きの背景を描く。通知領域の子孫には、通知領域の背景の下にタスクバーの背景も描く（通知領域の左端 9 画素は透けていて、シェブロンを押した後に古い画素が残っていた。LunaticOS） | あり |
| 0080 | uxtheme: 通知領域の時計をテーマで描く | あり |
| 0081 | uxtheme: タスクバーの ReBar のつまみと末尾の余白を描く | あり |
| 0082 | uxtheme: テーマを当てたときのメニューバーの高さを XP と同じ 19（96 DPI）から始める（Luna はクラシックより 1 高い。英語版の Tahoma では 18 のままだった） | あり |
| 0083 | uxtheme, user32: Luna の枠とテーマの部品を、少ない転送で描く。8・24 bpp のテーマ画像を 32 bpp で持つ、0073 で拡大縮小した色キー付きの部品を窓の DC には AlphaBlend 1 回で描く、大きさだけ変わったときに枠を二度描かない、Luna の caption の下にクラシックの caption を描かない（窓の大きさを変えるときに、枠を描く回数がおよそ 2 倍に。画素は変わりません） | あり |
| 0084 | uxtheme: DrawThemeParentBackground で、親の背景を子の窓の位置に描く（範囲は切り抜きにだけ使う。XP と同じ。フォルダの窓のツールバーで、状態の変わったボタンだけを描き直すと、無効になった「移動」「コピー」の背景が黒くなった） | なし |
| 0085 | uxtheme: ClassicGetSystemMetrics、ClassicSystemParametersInfoA/W、ClassicAdjustWindowRectEx、GetThemeSysSize96、GetThemeSysFont96（XP の画面のプロパティの themeui.dll が序数で使う）（AshesTom） | なし |
| 0086 | uxtheme: OpenThemeDataFromFile（動いていないテーマのファイルのクラス）、SetSystemVisualStyle、DrawNCPreview（画面のプロパティの見本。XP と同じ位置と大きさで、引数で選ばれた窓だけを描く（「テーマ」タブはアクティブな窓だけ）。枠とタイトルは渡された寸法とフォント、窓にはスクロール バー、本文と OK は 8 pt。文字は呼んだ themeui.dll の言語で、タイトルはスタイルのタイトルの文字色）、GetThemeParseErrorInfo。XP の画面のプロパティでスタイルを選んで見て、適用できる。XP のセッションでは Wine 自身の Light のスタイルを一覧に出さない（AshesTom） | なし |
| 0087 | uxtheme, user32: 外部シェルで、テーマを変えたときにほかのプロセスもテーマを読み直す（ThemeManager のレジストリの変更を見て、WM_THEMECHANGED で枠を描き直す）。XP の画面のプロパティで適用したスタイルが、タスクバーやフォルダの窓にもすぐ反映される。新しいスタイルを読んだのが WM_THEMECHANGED の後なら、そのプロセスの窓にもう一度送る（クラシックから戻したときのスタートボタンの幅）（AshesTom） | あり |

### Wayland のセッション（0088〜0089）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0088 | winex11: rootless の X サーバー（Xwayland）では、画面の読み取りを各窓の中身から作る（ログオフの灰色の画面） | あり |
| 0089 | win32u: 別のスレッドが前面にした窓を、受け取ったスレッドがその後に自分の窓を前面にしていたら活性化しない（送った時刻を付ける）。Wayland のセッションで、タスクバーのクリックに続けて出したジャンプリストや XP のスタートメニューが、遅れて届いたタスクバーの活性化ですぐ非活性になっていた。別のスレッドへのこのメッセージ（WM_WINE_SETACTIVEWINDOW）と、自分のスレッドのフォアグラウンドの変更の時刻を、変更の前に取る。古い窓を非アクティブにしてから時刻を取っていたので、その間にクリックで開いたスタート メニューより新しく見え、タスクバーがまたアクティブになってメニューが閉じた（Wayland のセッションで Alt+F4 の直後のスタート）。同じスレッドの別の窓にフォアグラウンドが移ったときは、古い窓を非アクティブにするメッセージを無視する（新しい窓のアクティブ化が古い窓を非アクティブにする）。Linux の窓の枠はすべてプロキシの 1 つのスレッドにあり、タスクバーが枠から枠へフォアグラウンドを移すと、スレッドが先に新しい枠を自分でアクティブにした後で遅れて届いた非アクティブ化がそれを打ち消し、アクティブな窓が無くなった（WM は Linux の窓にフォーカスを渡さず、戻した窓にキーボードが届かず、Ctrl+Esc でスタート メニューが開かなかった）。アクティブな窓の無いスレッドの SetFocus は、隠れたトップレベルの窓をフォアグラウンドにしない（そのスレッドの中でアクティブにするだけ。Windows と同じ）。ReactOS のトレイのスレッドが起動時に隠れたダイアログ「General」にフォーカスを置き、デスクトップからフォアグラウンドを取って、最初のクリックまで Windows キーと Ctrl+Esc が効かなかった | あり |

labwc と wlroots のパッチは `wayland/patches/` にあります（[wayland.md](wayland.md)）。書式は Wine のパッチと同じです。

### ReactOS のシェル（0090〜0093）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0090 | explorer: `explorer.exe` で開くフォルダの窓を、外部のシェルの explorer に渡す（`WIN4WINE_FOLDER_SHELL` があるときだけ） | あり |
| 0091 | uxtheme: テーマの余白（MARGINS）の負の値を正しく読む（ReactOS のテーマのスタートボタン。XP の Luna に負の余白は無い） | なし |
| 0092 | user32: SwitchToThisWindow で窓を前面にもする（ReactOS のタスクバー。Wayland のセッションで戻した窓が有効にならなかった） | あり |
| 0093 | user32: ダイアログの部品のリソースの番号を、ReactOS と同じ「#番号」の名前で渡す（ReactOS の Static がバナーとアイコンを読めるように。`WIN4WINE_SHELL=reactos` のときだけ） | あり |

### Windows 7 のシェルが呼ぶ API と Wine の修正（0094〜0113）

Windows 7 の explorer と shell32 などが使う、Wine に無かった関数や Windows と違った挙動の修正です。ほとんどは opt-in なしで効きます。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0094 | dlls: Windows 7 の explorer と shell32 などが import する関数を足す（ntdll の WinSqm*・ShipAssert・RtlSetEnvironmentVar、user32 の CalculatePopupWindowPosition など、kernel32 の CheckElevation など、kernelbase の LoadStringByReference、winsta の WinStationIsSessionRemoteable、64 ビットの oleaut32 の NDR64 の名前、rpcrt4 の NdrStubCall3、gdi32 の CreateBitmapFromDxSurface）。足すだけで、Wine にあった関数の挙動は変わらない（NdrStubCall2 は本体を NdrStubCall3 と共有する）。NdrStubCall3 は DCE の構文で呼び出す（NDR64 は未対応。stub だと、デスクトップのごみ箱をダブルクリックしたときにシェルが落ちた）。PaintMonitor はそのモニターに合わせた壁紙を描く（モニターが 2 つのとき、2 つ目が黒かった）。CreateBitmapFromDxSurface は失敗を返す（DirectX の共有の surface は無い。スタブだと、フォルダの窓をクリックした後でスタートボタンを押すと explorerframe が呼んでシェルが落ちた） | なし |
| 0095 | user32, samlib: Windows 7 のスタートメニューが開くようにする。user32 に RegisterMessagePumpHook・UnregisterMessagePumpHook を足す（フックに user32 の関数の表を渡し、フックが返す関数を使う。ReactOS と同じくスレッドごとに数え、登録したスレッドの GetMessage・PeekMessage・WaitMessage・GetQueueStatus・MsgWaitForMultipleObjectsEx だけがフックを通る。DirectUser はその中で後回しの配置や描画をする。無いと検索欄の部分の作成が失敗してスタートメニュー全体が壊され、フックを通さないとフォルダの窓のアイコンが入力が来るまで出なかった）。samlib の SamConnect は失敗を返し（SAM は無い）、SamCloseHandle と SamFreeMemory は成功を返す | なし |
| 0096 | apphelp: AllowPermLayer（互換モードの層を使ってよいか。ネットワークのパスとリモートのドライブでは FALSE。ReactOS と同じ）。Windows 7 のスタートメニューからプログラムを起動すると呼ばれ、stub ではシェルが落ちた | なし |
| 0097 | ieframe, dsrole, samcli, ntshrui: Windows 7 のフォルダの窓のために。ieframe に ordinal 158・159（SHRestricted2A/W。Windows 7 の shdocvw が転送する）。新しい組み込みの dsrole.dll と samcli.dll（netapi32 への転送）と ntshrui.dll（共有しているフォルダは無い、と答える）。Windows 7 の shell32 と linkinfo が遅延読み込みする | なし |
| 0098 | advapi32: SaferiIsExecutableFileType を足す（Windows 7 の ShellExecute が呼ぶ。無くてファイルを開くとプロセスが終わった） | なし |
| 0099 | xmllite: 16 KB を超える UTF-16 の入力を読む。UTF-16 のときだけ、変換した生のバッファを空けておらず、3 回目の読み込みで同じ 8 KB をもう一度写していた（Windows 7 の DirectUI が UTF-16 で渡すフォルダの窓の UIFILE が途中で壊れ、Win+E の窓が出る前に閉じた）。Wine の xmllite の reader のテスト（2145 件）は通る | なし |
| 0100 | xmllite: XmlReaderProperty_RandomAccess を受け付ける。Windows 7 の shell32 がライブラリ（*.library-ms）を読めず、アイコンが一般のものになり、フォルダーも空だった | なし |
| 0101 | combase: DLL の代理プロセス（dllhost）を、クラスが登録されている側のビット数で起動する。64bit のプログラムは、64bit 側に登録されたクラスでも常に SysWOW64 の 32bit の dllhost を起動していた（Windows 7 のサムネイルのキャッシュのサーバーが読み込めなかった） | なし |
| 0102 | ntdll: MUI ファイルからリソースを探す。RT_MUI を持つ（言語に依存しない）モジュールのリソースを、`<フォルダ>\<UI の言語>\<ファイル名>.mui`（無ければ en-US）から先に探し、無ければモジュールから（Windows と同じ。Windows 7 の input.dll は英語のダイアログも自分に持つ）。マニフェストは除く（MUI に無く、プロセスの開始中に探される）。データファイルとして読み込んだものも同じ（32bit のプロセスが sysnative から読んだ 64bit の DLL も、その横の MUI ファイルを使う）。Windows 7 のシェルの DLL を、リソースを書き込まずにメディアのまま使うため。モジュールが解放されて別の DLL が同じアドレスに読み込まれたときは探し直す（「デバイスとプリンター」が 3 回に 1 回ほど「Device Center」の名前と簡素な表示になっていた。取り込みの確認で直したもの） | なし（MUI のあるモジュールだけ） |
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
| 0113 | magnification、user32: Windows 7 の拡大鏡（Magnify.exe）。Magnification API の「Magnifier」の窓が、元の範囲を画面の DC から読み、変換の倍率で引き伸ばして描く（MagSetWindowSource のたびと 30 ms ごと。ポインターと色の反転も）。画面の端に沿ってドッキングした拡大鏡は、元の範囲を自分の窓の外へずらす。ジョブの外で起動した Magnify.exe は Win+U で簡単操作センター経由の起動に回って終わるので、自分のジョブに入れる。user32 の ShowSystemCursor と序数 2001 は成功を返すだけ（Wine にはポインターを全体で隠す仕組みと入力の変換が無い）。全画面とレンズはデスクトップ コンポジションが要るので使えない（PR #44） | Magnify.exe と Magnification API の窓 |

### Windows Vista と 7 のテーマ（版 4 のスタイル）（0114〜0120）

msstyles の形式 4 を読み、版 4 のスタイルの部品を描きます。XP と ReactOS のテーマ（形式 3）では挙動は変わりません。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0114 | uxtheme: Windows Vista と 7 のテーマ（msstyles の形式 4。VMAP、CMAP、VARIANT のバイナリのプロパティ、MUI の文字列表、PNG の画像）を読む。値は形式 3 の ini と同じテキストにして、今のクラス・パーツ・ステートに入れる（Windows 7 Basic の aero.msstyles）。クラスは BCMAP の基底のクラスから足りない値を取る（Tooltip は TooltipStyle から。無いと DirectUI がフォルダの窓を作るのを止めた）。画像（PNG）の色はアルファを掛けた後の値なので、もう一度は掛けない。形式 3（XP、ReactOS）の読み方は変わらない | なし |
| 0115 | uxtheme: SetWindowThemeAttribute（WTA_NONCLIENT）の WTNCA_NODRAWCAPTION と WTNCA_NODRAWICON を覚え、外部のシェルのテーマの枠（0069）がタイトルの文字とアイコンを省く（Windows 7 のフォルダの窓はタイトルバーに何も出さない）。今までは stub だった | なし |
| 0116 | uxtheme: DrawThemeParentBackgroundEx を足す（Windows 7 の comctl32 が呼ぶ） | なし |
| 0117 | win32u, uxtheme: パッド枠（PaddedBorderWidth）を SM_CXFRAME に足し、版 4 のスタイルのキャプション幅とボタンを閉じるボタンの縦横比にする（Windows 7 の枠 8 px、ボタン 31x17） | Windows 7 のスタイル（PaddedBorderWidth があるとき） |
| 0118 | win32u, user32, uxtheme: Windows 7 のテーマ付きメニュー。版 4 のスタイルの Menu クラスで、メニュー バーの背景、押された項目とマウスの下の項目（有効な窓だけ。無効な窓の文字は灰色）、ポップアップの枠・背景・ガター・選んだ項目・チェック・サブメニューの矢印・区切り線を描く（uxtheme の Win4WineMenuTheme を user32 のコールバックで呼ぶ）。項目の高さや文字・ショートカットの位置は Windows 7 SP1 の実機で測った規則。キーボードの手掛かりが切なら、アクセス キーの下線はキーボードでメニューを使う間だけ出す（DrawText の DT_HIDEPREFIX も実装） | Windows 7 のスタイル（ポップアップ メニューの部品があるとき） |
| 0119 | uxtheme: DrawThemeTextEx の DTT_CALLBACK（呼び出し側の関数で描く）と DTT_COMPOSITED（アルファのある面に不透明に描く）。Windows 7 のスタートメニューの検索欄の「プログラムとファイルの検索」が出ていなかった | なし |
| 0120 | uxtheme: Windows 7 の最小パーツサイズ（TS_MIN = 内容余白の合計）。フォルダーウィンドウのアドレスバーと検索欄が 47 px と高すぎた | v4 のスタイル（Windows 7）のときだけ |

### Windows 7 のシェルのセッション（0121〜0129）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0121 | server: ファイルとフォルダに付けた DACL を拡張属性 `user.wine.dacl` に残し、セキュリティを読むときにそれを返す（所有者とグループは今までどおり Unix の所有者から）。Windows 7 の shell32 はごみ箱のフォルダの DACL を自分の付けたものと比べ、違うと「ごみ箱が壊れています」と出す。XP のセッションでも残す（XP のごみ箱も同じように比べる）。どの大きさの DACL も読み、壊れたものは無視する（XP のセッションと大きな DACL は LunaticOS）。Windows 2000 の shell32 も XP と同じく比べる | あり（`WIN4WINE_SHELL=win7`、`win2k` と XP のセッション） |
| 0122 | ntdll: ディレクトリの読み取り専用の属性を、Unix のモードは変えずに拡張属性 `user.DOSATTRIB` に残す（Samba と同じ形）。Windows 7 は Links・Favorites・Desktop を読み取り専用にし（known folder の Attributes。最初のセッションで KF_FLAG_INIT のときに付ける）、シェルは読み取り専用か system のフォルダでだけ desktop.ini を読む。Wine はこの属性を捨て、prefix が付けた system の属性まで消えて、お気に入りの「最近表示した場所」が「RecentPlaces」になっていた | あり（`WIN4WINE_SHELL=win7`） |
| 0123 | uxtheme: Windows 7 のタスクバーが自分で通知領域と時計を描く。`WIN4WINE_SHELL=win7` では 0079（DrawThemeParentBackground で通知領域の背景だけを描く）と 0080（時計の差し替え）をしない（Windows 7 の通知領域の背景は半透明で、黒くなり、時刻が二重になった）。BeginBufferedPaint の BP_PAINTPARAMS（BPPF_ERASE、prcExclude、pBlendFunction での AlphaBlend）、BufferedPaintClear、BufferedPaintSetAlpha を文書どおりに | 一部あり（`WIN4WINE_SHELL=win7`） |
| 0124 | win32u, winex11, comctl32: Windows 7 のスタートボタン（タスクバーが持ち主のレイヤードウィンドウ）とスタートメニューのユーザーの写真を描く。半透明の画素を持ち主の窓が出している画素（その surface の写し）と合成し、持ち主の外やまだ描かれていない所ではアルファが 128 未満の画素を抜いてほかは乗算を戻す（元の画像を覚えておき、持ち主が新しく描いたら合成し直す）（合成のマネージャーが無いと縁が黒いギザギザになった）。ホバーで窓が伸びるときは、新しい画像を描いてから大きさを変え、その後で送り出す。窓は WM の管理にせず、大きさを変えたら画像の前に X と同期する（伸びた所が一瞬黒くなった）。0066 のスタートボタンのクラスは、レイヤードの窓には描かない。Wayland のセッション（`WIN4WINE_COMPOSITED`）では合成せず、compositor に任せる | あり（`WIN4WINE_SHELL=win7`） |
| 0125 | shell32: 通知領域のアイコンを Windows 7 のタスクバーの形式で送る（1484 バイト: 0034 の XP の形、32bit のバルーンのアイコン、呼び出したプロセスのモジュールのパス。Windows 7 の shell32 とおとりのタスクバーの窓で測った）。XP の形は拒まれていた | あり（`WIN4WINE_SHELL=win7`） |
| 0126 | dwmapi, combase, ole32: Windows キーとフォルダの窓のために。x64 で DwmpActivateLivePreview（ordinal 113）を S_OK に（合成が無いのでプレビューは無い。stub ではシェルが Windows キーで落ちた）。DwmpRegisterThumbnail（124）は E_NOTIMPL（タスクバーのボタンのクリックで落ちていた）。`WIN4WINE_SHELL=win7` で、フリースレッドのマーシャラーが同じプロセス内では QueryInterface で得られないインターフェースもそのまま渡し、取り出すときもそのまま返す（「ファイル システムのエラー」になっていた）。x64 の ole32 に HWND などの _User*64（NDR64 の名前）を通常の関数として。Windows 7 のシェルのプロセス（w7-explorer.exe）では DwmIsCompositionEnabled を FALSE に（Windows 7 ベーシックと同じ。タスクバーのボタンを指したときの窓の一覧が BasicMenuMode の見た目になる。TRUE だと Aero のガラスの画像で黒かった） | 一部あり（`WIN4WINE_SHELL=win7`） |
| 0127 | ntdll: Windows 7 のシェルのセッションで、Windows 7 の DLL に Windows 7 の comctl32 を渡す。シェル（`w7-explorer.exe`）は横の `C:\w7\comctl32.dll`、ほかのプログラムでは、Wine のものでない DLL が自分のマニフェストの文脈で求めたときに `C:\w7\comctl32.dll`（32bit は `C:\w7\wow64\comctl32.dll`）。プログラム自身は Wine の Common Controls 6 のまま | あり（`WIN4WINE_SHELL=win7`） |
| 0128 | user32: DrawText の DT_PREFIXONLY（下線だけを描く）。Windows 7 の comctl32 のリストビューは項目名を描いたあと下線のためにこれで呼ぶので、スタートメニューの「コントロール パネル」などが二度描きで太く見えていた | あり |
| 0129 | combase・explorer・shell32: `explorer C:\パス` や `start C:\パス` など Wine 側のプログラムから開いたフォルダーを Windows 7 の explorer で開く（LocalServer32 の REG_EXPAND_SZ 展開、/factory サーバーの待機、DelegateExecute の動詞にファイルを渡す）。ライブラリが開いていた | 一部あり（REG_EXPAND_SZ の展開は常に。Windows と同じ） |

### Windows 7 の見た目（0130〜0139）

Windows 7 SP1 の実機（参照用の VM）と画素で比べて合わせたものです。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0130 | winex11: Windows 7 のシェルでは、ドロップ シャドウの色を切り捨てでなく四捨五入する（実機の影と画素ごとに同じ） | `WIN4WINE_SHELL=win7` |
| 0131 | comctl32, user32: Windows 7 の comctl32 6 の細部。エディットの枠（EP_EDITBORDER_*、ホバーとフォーカス）、ドロップダウン リスト（CBS_DROPDOWNLIST）はボタンの形（CP_READONLY）と矢印だけ、ステータス バーの高さは既定のフォントから（24 px）、タブ（文字の位置、最後のタブの幅、クリックでフォーカスを取らない）、プログレス バー（半透明のバーの上に塗り）、トラック バー（つまみ 19 px と幅、チャンネル、目盛り）、グループ ボックス・チェック・ラジオ・リスト ボックス・ステータスの文字の位置、DrawFocusRect の市松模様の位相（いずれも Windows 7 SP1 の実機で測定） | `WIN4WINE_SHELL=win7`（タブのフォーカスは外部シェル全体） |
| 0132 | comctl32: Windows 7 の詳細表示のリスト ビューとヘッダー。行の高さ（フォント + 4）、アイコンと文字の位置、ヘッダーの最小の高さ（テーマの項目の高さ）、最後の項目より右（HP_HEADERITEMRIGHT）、Explorer テーマの選択行とマウスの下の行（LVP_LISTITEM）と列の線（LVP_COLUMNDETAIL）（Windows 7 SP1 の実機で測定） | `WIN4WINE_SHELL=win7` |
| 0133 | user32: Windows 7 のシステム アイコン（IDI_APPLICATION〜IDI_SHIELD）を、prefix がデータとして置く Windows 7 の user32.dll（`C:\w7\res\user32-w7.dll`）から読む。アイコンの縮小は Windows 7 と同じ間引き | `WIN4WINE_SHELL=win7` |
| 0134 | user32, comctl32: Windows 7 のメッセージ ボックス（白地と下のボタン帯、アイコン・文字・右寄せのボタンの配置）、既定のボタンの脈動とプログレス バーの光（どちらも 2 秒周期、Windows 7 SP1 の実機で測定） | `WIN4WINE_SHELL=win7` |
| 0135 | win32u: Windows 7 の ClearType。XP と同じ 7 段階の標本化で、ガンマをかけずに混ぜる（白地の黒文字が 0, 43, 85, 128, 170, 212, 255 だけになる。実機で確認） | `WIN4WINE_SHELL=win7` |
| 0136 | win32u: Windows 7 のリンク先フォント（Tahoma の中の日本語など）の大きさと字形。基のフォントの em から決め、em 11・13 は 12・15（実機で測定）。埋め込みビットマップのある大きさはそのビットマップで描く | `WIN4WINE_SHELL=win7` |
| 0137 | riched20: Windows 7 の検索欄（スタートメニュー、フォルダーウィンドウ。windowless の RichEdit）の文字。ホストが後から知らせる既定の書式（メイリオ 9pt）を使い（外部シェル全体）、複雑な文字（アラビア文字など）の無い段落を GDI で測って描き、フォントを DEFAULT_CHARSET で作る（英字はそのフォント、日本語はフォントのリンク。実機と同じ字形と位置）。日本語が四角や重なりになっていた | 一部あり（`WIN4WINE_SHELL=win7`） |
| 0138 | comdlg32: Windows 7 のシェルのセッションの項目ダイアログ（IFileDialog）を Windows 7 の形に。上の段（戻る・進む、パンくずのアドレス、更新、検索）を新しい部品（navbar7.c）がテーマの部品と explorerframe.dll の画像・文字列で描く。640x478、メッセージ用のフォント、詳細・プレビュー ペインなし、サイズ グリップ、フォルダーの選択では「フォルダー:」「フォルダーの選択」。検索はフォルダー内の名前での絞り込み（Windows 7 は索引を検索する） | あり（`WIN4WINE_SHELL=win7`） |
| 0139 | user32: Windows 7 では、DT_SINGLELINE の DrawText が改行文字（CR・LF）を描かず、幅にも数えない（Windows 7 SP1 の実機で測った。`tests/text-line-feed.c`）。ワードパッドとペイントのリボンはラベルの 2 行目を「\n」だけで描き、「貼り付け」「画像」の下とグループ名の後ろに四角が出ていた | `WIN4WINE_SHELL=win7` |

### Windows 7 の「Windows クラシック」（0140〜0142）

Windows 7 のシェルを「Windows クラシック」のテーマで実機と同じに描くものです。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0140 | win32u, comctl32: Windows 7 のクラシックのスタートボタン。explorer は層状の Button に WM_PRINTCLIENT を送って 32 bpp の DIB に絵をもらい、アルファなしの UpdateLayeredWindowIndirect で出す。層状のスタートボタンは WM_PRINTCLIENT では描き（WM_PAINT は 0124 のまま描かない）、トレイの窓をアルファなしで更新したときは不透明にしてからタスクバーと重ねる（GDI のアルファ 0 で透明・黒になっていた）。クラシックのボタンの文字を 1 px 上げ、フォーカスの枠を文字の左端から、内側 3 px に描く（実機と画素で比べた） | Windows 7 のシェル（不透明にするのはアルファなしのトレイの窓） |
| 0141 | win32u: Windows 7 のシェルでは Marlett を ClearType でもどの品質でも滑らかにしない。実機では同じファイルを別の名前にすると ClearType になり、gasp ではなく名前で決まっている（marlct.exe、ctfont.exe）。前はクラシックのスタートメニューの矢印に ClearType の色が付いていた | Windows 7 のシェル |
| 0142 | comctl32: Windows 7 のテーマの無いプッシュボタンと分割ボタン。BCM_GETIDEALSIZE は文字と 1 px の余白に横 5 px、縦 7 px を足し、分割ボタンは cx があっても分割の部分を足す（BS_DEFSPLITBUTTON はさらに 2 px。実機の ideal.exe）。分割の部分は記号より 1 px 広く、Marlett の矢印はその幅の高さ、文字はプッシュの部分の枠全体の中央。スタートメニューのシャットダウンのボタンが 5 px 狭く、矢印と文字が 1 px ずれていた | Windows 7 のシェルのテーマの無いボタン |

### XP と ReactOS のシェルの細部（0143〜0158）

XP と ReactOS のシェルのための変更のうち、Windows 7 のシェルのために加えた仕組みを使うものです（0118 のテーマ付きのメニュー、0120 の TS_MIN、
0127 の comctl32 の切り替え、0131 と 0132 のコントロールの判定、0133 のシステム アイコンの読み込み、0134 のメッセージ ボックスの配置）。
0149〜0155 は AshesTom さんのフォーク（XP の画面のプロパティ、Internet Explorer 6 など）から入れたもので、Windows 7 のための
パッチが変えた所（apphelp の関数の表、uxtheme の関数の表とタイトルバー、comctl32 の切り替え）に触れるので、ここに置いています。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0143 | win32u: XP のメニュー バー。項目はバーの上端から（19 px）、最後の行は COLOR_MENU（Luna では白）。無効になった窓（メッセージ ボックスの持ち主など）のメニュー バーは灰色。ビジュアル スタイルが有効な間は、フラット メニューでなくてもバーを COLOR_MENUBAR で塗る（XP と同じ。クラシックの後に「現在のマイ テーマ」を当てると、バーがメニューの色のままだった） | あり（XP のセッション） |
| 0144 | comctl32: XP の Common Controls 6（xpcmp.exe で実機と比較）。プログレス バーのブロック、ステータス バーの高さ（24 px）と文字位置、ヘッダーの高さ（作成時の値を保つ）と残りの部分（部品 0）、リスト ビュー・リスト ボックスの文字位置、グループ ボックス、チェック・ラジオの見出し、ドロップダウンのボタン、トラック バーの溝、タブ | あり（XP のセッション） |
| 0145 | uxtheme: XP のテーマでも TS_MIN を内容の余白から、アイコンの無いキャプションの文字を 2 px 内側に。最大化した窓のタイトル バーの画像を、XP と同じく画面の外の枠の内側に描き、題名を MAXCAPTION と CAPTION の文字の余白の差だけ動かす（シルバーでは 6 px 右）。タイトル バーを画像の高さで頭打ちにしない（大きいフォントでボタンが 4 px 上にずれていた） | あり（XP のセッション） |
| 0146 | user32: XP のシステム アイコン（IDI_APPLICATION など）を XP の user32.dll（prefix がデータとして `C:\xp\res\user32-xp.dll` に置く）から読み、縮小は画素を拾う。Windows 2000 のシェルでも同じく画素を拾って縮める（IDI_APPLICATION のクラスの小さいアイコン。前は滑らかに縮められ、タイトル バーとタスク バーのボタンで実機と 38 画素違っていた） | あり（XP のセッション、縮小は Windows 2000 のシェルも） |
| 0147 | user32: XP のメッセージ ボックスの配置（画素で決めてダイアログ単位に丸める。実機の 30 通りと一致）と、DrawFocusRect の市松模様（DC の文字色と背景色との XOR）。Windows 7 のシェルでも、市松模様を DC の文字の色（(0, 0) と同じ色の画素）と背景の色（ほかの画素）で XOR する（実機の focuscol.exe。クラシックのスタートボタンの点線が黒でなくボタンの面の反転になっていた）。Windows 2000 のシェルも Windows 7 と同じ模様で描く（前は Wine の点線のペンで、押したスタート ボタンの点が 1 ピクセルずれていた）。Windows 2000 のメッセージ ボックスも XP と同じ配置（実機の mbx.exe で全部一致） | あり（XP と Windows 2000 のセッション、フォーカスの枠は Windows 7 のシェルも） |
| 0148 | ntdll: ReactOS のシェル（ros-explorer.exe）が横の `C:\ros\comctl32.dll`（ReactOS の Common Controls 6）を使う（0127 と同じ仕組み）。ほかのプログラムは Wine のアセンブリのまま（以前は置き換えていて、32bit のアプリのボタンなどが作られなかった） | あり（`WIN4WINE_SHELL=reactos`） |
| 0149 | apphelp, advapi32: ApphelpCheckExe（どのプログラムも許す）、SaferGetLevelInformation（どのレベルも完全に信頼）、SaferRecordEventLogEntry。XP の shell32 がプログラムやコントロール パネルの項目を起動する前に呼ぶ（AshesTom） | なし |
| 0150 | uxtheme: XP と同じ序数で名前付きの関数を公開する（GetCurrentThemeName が 42、DrawThemeBackground が 6 など。XP の画面のプロパティの「デザイン」のページが序数で探す）（AshesTom） | なし |
| 0151 | uxtheme: IsThemeActiveByPolicy（序数 73。グループ ポリシーの SetVisualStyle があるか）。XP の画面のプロパティで「ウィンドウとボタン」を選べる（AshesTom） | なし |
| 0152 | uxtheme, win32u: タイトルバーのアイコンは小さいアイコンを先に使う（XP と同じく、そのプログラムの 16x16 の絵。大きいアイコンを縮めない）。大きいアイコンから作る小さいアイコンはリソースの 16x16 から（LR_COPYFROMRESOURCE。Wine 全体）（AshesTom） | 一部あり |
| 0153 | user32: 画面のプロパティ（rundll32 の desk.cpl と themeui.dll）のように、XP の comctl32 を実行ファイルの横から読んだプロセスでも、外部シェルのテーマ付きのボタンなどを使う（AshesTom） | あり |
| 0154 | ntdll: XP のセッションで、実行ファイルの横に XP の comctl32.dll（native。システムのディレクトリは除く）があるときは comctl32 の SxS のリダイレクトを使わず、その XP の Common Controls 6 だけを使う（画面のプロパティのボタンがクラシックになっていた。ReactOS のシェルは 0148）。Windows のディレクトリでは rundll32.exe だけを対象にする（64bit のメモ帳とレジストリ エディタが Wine の comctl32 5.81 を読み、編集欄や一覧が無かった。LunaticOS）（AshesTom） | あり（XP のセッション） |
| 0155 | user32: XP のセッションで、XP の comctl32 を横に置いたプロセスは、コモン コントロールのクラス名を版つきにしない（Internet Explorer 6 のメニュー バー、ツール バー、アドレス バー、ステータス バーが作られなかった）。対象は 0154 と同じ（AshesTom、Windows のディレクトリの扱いは LunaticOS） | あり（XP のセッション） |
| 0156 | user32: PrivateExtractIconsW で 2 つの大きさ（32 と 16、48 と 16）を一度に取るとき、それぞれの大きさのアイコンをその大きさに選んだ画像から作る（16x16 が 32x32・48x48 の縮小になり、縁のアルファが無かった。XP のクイック起動とシステムのイメージ リストのアイコン。実機と 0 画素差。Wine 全体） | なし |
| 0157 | wineboot: 外部シェルのログオンで、Run の引用符の無いコマンド（Winamp のエージェントなど）を XP の explorer と同じく PathProcessCommand の形で解き、`C:\Program Files` の窓が開く代わりにプログラムを起動する（LunaticOS 0202） | あり |
| 0158 | ntdll: XP と Windows 2000 のセッションで、新規作成 » ブリーフケースが作るフォルダーを、XP と同じく読み取り専用の印（desktop.ini の CLSID が効く）にして、ブリーフケースのアイコンと表示にする（LunaticOS 0215） | XP と Windows 2000 のシェル |

### Wine 一般の修正（その 2）（0159〜0227）

LunaticOS の取り込みの後や Windows 2000 のシェルのために加えた、Windows の挙動に合わせる修正や足りない関数（外字を含む）で、どのシェルにも使うものです。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0159 | ntdll: Unix のプログラムを起動した後、実行ファイルのハンドルと現在のディレクトリの fd を閉じる。起動のたびに 1 つのハンドルと 2 つの fd が漏れていた（EeePC で 2 日後に xptray が 6224 個の fd を持っていた）（LunaticOS 0155） | なし |
| 0160 | dlls: 窓のプロパティが変わっていない間、GetProp をプロセスのキャッシュ（32 件）から答える。wineserver が窓の共有オブジェクトにプロパティの通し番号を持つ（サーバーのプロトコルが変わる）。サブクラス化したコントロールはメッセージのたびに GetProp を呼び、通知領域の 1 回の描き直しで 27 回のサーバー要求になっていた（LunaticOS 0156） | なし |
| 0161 | opengl32: immediate mode の呼び出し（glBegin〜glEnd の間の glVertex・glTexCoord・glColor など）をスレッドごとのバッファに溜め、まとめて 1 回の unix call で送る。WoW64 では呼び出しごとに 32bit と 64bit を行き来し、FSGSBASE の無い CPU では毎回システムコールになっていた（Half-Life Alpha で arch_prctl が毎秒 361,000 回から 10,000 回）。`WINE_OPENGL_BATCH=0` で無効（LunaticOS 0157） | なし |
| 0162 | ole32: OLE のクリップボードの隠し窓が、作ったスレッドと一緒に消えていたら作り直す。XP の explorer はフォルダの窓を閉じるときに OleFlushClipboard を呼ぶので、その後シェルのプロセスでコピーが効かず、貼り付けが灰色のままだった（LunaticOS 0161） | なし |
| 0163 | gdi32: Uniscribe のフォントのキャッシュの一覧を、スレッドが競合しても壊さない。解放したキャッシュが一覧に残り、ロックを持ったまま例外になって、文字を描くほかのスレッドが止まっていた（ディスク イメージの取り出しで複数のフォルダの窓が描き直すと explorer が固まった）（LunaticOS 0165） | なし |
| 0164 | server: 前面のスレッドが終わったら、カーソルのクリップを解く（set_foreground_input と同じ）。マウスをつかんだままプログラムが終わると、winex11 のクリップ用の見えない窓がデスクトップの上に残り、クリックが届かなくなっていた（LunaticOS 0166） | なし |
| 0165 | shcore: SHRegSetPathA・W で、パスの大きさをバイト数（終端を含む）で書く。文字数をバイト数として渡し、パスの半分しか書かれていなかった（XP の shimgvw.dll が登録する画像ファイルのアイコンが「shimgv」になり、.jpg・.png・.bmp・.gif が不明なファイルのアイコンだった）（LunaticOS 0167） | なし |
| 0166 | msi: MsiProvideComponentFromDescriptorA・W を実装する（stub だった）。MSI で入れたプログラム（Office XP など）の文書を explorer や「ファイル名を指定して実行」から開けなかった。足りないコンポーネントのその場のインストールはしない（LunaticOS 0191） | なし |
| 0167 | combase: AppID の無いクラスには DLL サロゲートを起動しない。もう一方のレジストリの view を見ないプロセス（0023 で WoW64 と知らされない XP の explorer）は、失敗を返しつつ dllhost.exe を起動して残していた（Atom N550 で 11〜16 MB と約 1 秒の CPU）（LunaticOS 0192） | なし |
| 0168 | combase: 64bit のプログラムが 32bit のサーバー（`CLSCTX_ACTIVATE_32_BIT_SERVER`、64bit の指定なし）を求めたら、32bit の側の登録のクラスを 32bit の代理（dllhost）で出す。Windows 7 のコントロール パネルの `IOpenControlPanel`（`DllSurrogate` の AppID を持ち、Windows でも SysWOW64 の dllhost で動く）がこれで作られ、「ディスプレイ」や「画面の解像度」に移れる。前は 64bit の側だけを探して「登録されていない」だった | すべて（64bit のプログラムが 32bit だけを求めるとき） |
| 0169 | win32u: メニューのループで EVENT_SYSTEM_MENUSTART と EVENT_SYSTEM_MENUEND を出す（文書どおり）。proxy がメニューを開いたまま固まったプログラムに気づけるようにする（その間はプログラムがマウスをつかんでいて、WM にクリックが届かない）（LunaticOS 0201） | なし |
| 0170 | ntdll: NtQueryInformationByName と FileStatLxInformation を足し、ファイルの Unix のモード・所有者・グループを答える（Windows 10 の API）。エクスプローラーの「Linux の列」が使う（LunaticOS 0160） | なし（無かったものを足すだけ） |
| 0171 | ntdll: RtlRunEncodeUnicodeString と RtlRunDecodeUnicodeString を実装する（stub で、アカウントの追加ウィザードが落ちていた）（LunaticOS 0180） | なし |
| 0172 | shcore: `IsOS` が版を製品の種類とスイートのマスクから答える。どの NT でも Datacenter・Server・Professional などすべてに TRUE を返し、XP のロゴのスクリーンセーバーが残り物の「Whistler Data Center」の絵を出していた（`tests/os-edition.c`）（LunaticOS 0204） | なし |
| 0173 | uxtheme: `GetThemeSysColor` などの `GetThemeSys*` が、ハンドルの属するテーマ ファイルの値を読む（Windows と同じ）。XP の画面のプロパティは、これから当てるビジュアル スタイルを `OpenThemeDataFromFile` で開いてその 31 色を読み、`SetSystemVisualStyle` の後に `SetSysColors` と Control Panel\Colors に書く。Wine は当たっているテーマの値を返していたので、「Windows クラシック」から「Windows XP」に戻すとクラシックの色が書かれ、Luna でもダイアログやメニューが灰色のままだった。XP のシェルでは、DPI が 96 以外のときも XP と同じ値にする: `GetThemeSysFont96`・`GetThemeSysSize96`（序数 19・18）は 96 DPI の値（前は普通の関数に回していて、120 DPI で「Windows XP」を当てると題名のフォントが -21 になっていた）、`GetThemeSysFont` はスタイルのポイントをまず 96 DPI のピクセルにしてから広げ、`GetThemeSysSize` は DPI に合わせて広げる。スタイルの [SysMetrics] に無い寸法は、セッションの値ではなく XP の決まった値（サイズ変更の枠 1、ボタンの幅 18、メニュー バーの高さ 19）。`tests/theme-sys96.c` | なし（DPI は XP のシェル） |
| 0174 | gdi32: ExtTextOutW の言語処理で、双方向の書式制御文字（LRM、RLM、埋め込み、分離）を描かない。Windows の LPK と同じ。Windows 7 の月のカレンダーが数字の前に入れる LRM が、Meiryo などの見える字形で出ていた | すべて |
| 0175 | comctl32: タスク ダイアログの題名を文字列リソースから取るとき、LoadStringW の数えた長さだけ写す（文字列表の文字列は null で終わらない）。Windows 7 の「日付と時刻」のエラーの題名に、続く文字列がつながって出ていた | すべて |
| 0176 | comctl32: list view のタイル表示（`LV_VIEW_TILE`）。大きいアイコンの右にラベルと、項目の列（`LVIF_COLUMNS`、`LVM_SETTILEINFO`）の副項目を灰色で `cLines` 行。`LVM_[GS]ETTILEVIEWINFO` の大きさ・行数・余白、Explorer テーマの選択と hot。位置は Windows 7 の「サウンド」で測ったとおり。前は `LVM_SETVIEW` が失敗し、「サウンド」の一覧が欠けたアイコンだけだった | すべて |
| 0177 | comctl32: 縦のトラックバーの `TBM_GETCHANNELRECT` を Windows と同じく横向きの座標（x と y を入れ替えたもの）で返す。Windows 7 の音量ミキサーはこれでメーターの大きさを決める。テストつき | すべて |
| 0178 | comctl32: Common Controls 6 のプロパティ シートは「OK」と「適用」のあと各ページに `PSN_LASTCHANCEAPPLY` を送る（Windows 7 で測ったとおり）。Windows 7 の電源オプションの詳細設定はそのときだけ値を書く。前は送らず、変えても残らなかった | すべて（Wine の comctl32 6） |
| 0179 | comctl32: `PSP_USEFUSIONCONTEXT` のプロパティ ページを、ページの活性化コンテキストで作る（前はプロセスのコンテキストで、rundll32 から開く Windows 7 の電源オプションの詳細設定の SysLink が無くシートがすぐ閉じた） | すべて（フラグを持つページ） |
| 0180 | comctl32: Common Controls 6 のプロパティ シートの枠を、6 自身のマニフェストの活性化コンテキストで作る（ページは呼び出し側のコンテキストのまま）。前は呼び出し側のコンテキストで作り、コンテキスト無しで PropertySheet を呼ぶ XP の desk.cpl では枠のタブが XP の comctl32 5 のものになり、XP の themeui が 6 のタブとして扱って落ちた | すべて（Common Controls 6。コンテキストに 6 が無い呼び出し側だけで変わる） |
| 0181 | user32: `AlignRects`。主の矩形を原点に動かし、ほかの矩形もいっしょに動かす。フラグ 1 が無ければ 8 ドットの格子に合わせ、フラグ 2 が無ければ主の矩形に重なる・離れる矩形をいちばん近い辺に付ける。いつも TRUE（Windows 7 で測ったとおり）。前は FALSE を返すスタブで、Windows 7 の「画面の解像度」で選んでも「適用」が有効にならなかった | すべて |
| 0182 | user32: `SetDisplayConfig` が渡された構成（`SDC_USE_SUPPLIED_DISPLAY_CONFIG`）の各パスのソースのモード（大きさ、位置、色数、向き、新しい大きさにあればパスのリフレッシュ レート）を `CDS_TEST` で確かめ、`SDC_APPLY` なら `CDS_NORESET`（`SDC_SAVE_TO_DATABASE` なら `CDS_UPDATEREGISTRY` も）で置いてまとめて変える。`SDC_*` の定数も足す。前は何もしないスタブで、Windows 7 の「画面の解像度」の「適用」が何も変えなかった | すべて |
| 0183 | ntdll: `RTL_REGISTRY_USER` を今のユーザーのキー（`\Registry\User\<SID>`）にする。Windows 7 の Display.dll は文字の大きさ（`LogPixels`）を `RtlWriteRegistryValue(RTL_REGISTRY_USER, ...)` で書く（Windows 7 では `HKCU\Control Panel\Desktop\LogPixels` に入る）。前は無いキー `\Registry\User\CurrentUser` を開いて失敗していた。テストつき | すべて |
| 0184 | combase: `HBITMAP_UserUnmarshal` がプロセス内の呼び出しのハンドルを、`HBITMAP_UserMarshal` が書いた 32bit の値として読む（前は 64bit で 8 バイト読んでバッファの外に出て、呼び出しが失敗した。Windows 7 の「システム」のページの評価の行が「取得しています」のままだった） | すべて |
| 0185 | wow64win: 32bit のプロセスの `SetWindowLongPtr` は、`GWLP_HINSTANCE` と `GWLP_WNDPROC` のほかは窓の追加のバイトに 4 バイト書く（32bit の Windows と同じ。前は 8 バイト書き、ダイアログの `DWLP_DLGPROC` が `DWLP_USER` を消して、XP のネットワーク接続のダイアログが落ちた） | WoW64 の 32bit のプロセス |
| 0186 | gdi32（Uniscribe）: 足りない文字を代わりのフォントで描くとき、その文字を文字列のベースラインにそろえる（TA_TOP と TA_BOTTOM でも）。前は文字列と同じ y に描き、edit コントロール（TA_TOP）では、日本語の XP のメモ帳の既定の FixedSys の横の日本語（MS ゴシック）が上にずれた | すべて（Uniscribe が代わりのフォントで描く文字だけ） |
| 0187 | dwmapi: 非公開の序数 106 `DwmpIsCompositionCapable` を実装（Windows 7 で測った通り、S_OK と FALSE）。前はスタブで、Windows 7 の個人設定がシェルのコントロール パネルを落としていた | すべてのプログラム |
| 0188 | shlwapi: 残りの `SHPropertyBag_` 関数（SDK に記載あり）を IPropertyBag の上に実装。前はスタブで、Windows 7 の「ウィンドウの色とデザイン」（themeui）が rundll32 を落としていた | すべてのプログラム |
| 0189 | uxtheme: 序数 69 `EnumThemeProperties` を実装（名前と構造体は Microsoft の公開シンボルから、出力は Windows 7 で測った値と一致）。前は Wine のビルドが序数 69 を GetThemeMetric に割り当て、themeui が uxtheme の中で落ちていた。GetThemeMetric は名前でのみ公開 | すべてのプログラム |
| 0190 | oleaut32: タイプ ライブラリの REG_EXPAND_SZ のパス（「%SystemRoot%\system32\shgina.dll」）を Windows と同じく展開する。前は展開せず読めなかった（エラー 3） | すべてのプログラム |
| 0191 | user32: アイコンの無いファイルのアイコンを、その MUI ファイル（UI の言語、無ければ en-US）から取り出す（Windows 7 の icardres.dll はアイコンが MUI にだけある。コントロール パネルの「Windows CardSpace」のアイコン） | すべてのプログラム（アイコンが無く MUI があるファイルだけ） |
| 0192 | win32u: GetFontFileInfo のパスと大きさを Windows と同じに（ドライブのファイルは DOS のパス、必要な大きさは NT のパスと終端の NUL まで。Windows 7 SP1 x64 で測定）。Windows 7 のフォント フォルダーの fms.dll はパスの長さをその大きさから取り、前は最後の 1 文字が欠けてフォントが見つからなかった | すべてのプログラム |
| 0193 | comctl32: チェック ボックスのあるツリー ビューで、チェックを変えたときに親へ NM_TVSTATEIMAGECHANGING、TVN_ITEMCHANGING/ITEMCHANGED を送る（Windows Vista 以降と同じ）。Windows 7 の「入力言語の追加」は、これが無いとチェックしても OK が押せなかった | すべてのプログラム |
| 0194 | ntdll: x86-64 で、16bit のプログラム（SimCity 2000 のセットアップ）が %gs を読み込んだ後も GS ベースを戻す。FSGSBASE の無い CPU（Atom N550）で落ちていた（LunaticOS 0206） | すべて（x86-64） |
| 0195 | comctl32: PSH_PROPTITLE のウィザードと題の無いページで、XP と同じくページの題を窓の題にする（「ショートカットの作成」が「Wizard」だった）（LunaticOS 0213） | すべて |
| 0196 | riched20: EM_SETCHARFORMAT の CFM_FACE が空の名前なら、XP の RichEdit と同じく Arial にする（WordPad の新しい文書の書式バー）（LunaticOS 0214） | すべて |
| 0197 | msxml3: load の引数に DOMDocument（IDispatch）を受け付ける（文書のとおり）。XP の「ネットワーク プレースの追加ウィザード」が転送のマニフェストを読む（LunaticOS 0217） | すべて |
| 0198 | msxml3: DTD が既定値を宣言する属性を、要素が持っていなくても要素の属性として返す（MSXML と同じ。libxml2 の `XML_COMPLETE_ATTRS`）。Windows 7 のワードパッドが設定の XML で `getQualifiedItem` が値の無い S_OK を返して落ちていた（`tests/msxml-dtd-defaults.c`） | すべて |
| 0199 | comctl32: Wizard97 のウィザードで、ようこそページの透かしの絵が次のページの横と下に残らないよう描き直す（LunaticOS 0218） | すべて |
| 0200 | urlmon: ZoneMap の UNCAsIntranet（既定で有効）のとき、UNC のファイルの URL をローカル イントラネットにする。マイ ネットワークで `\\laptop\Public` が「インターネット」ではなく「ローカル ネットワーク」に並ぶ（LunaticOS 0219） | すべて |
| 0201 | combase, rpcss: 別のプロセスからの呼び出しには、オブジェクトを最初にマーシャルしたときの文脈（同じプロセスの別のアパートメント）ではなく、別のプロセスの文脈で返す（Windows と同じ。HBITMAP がハンドルだけで渡り、Windows 7 の個人設定のテーマの絵が黒かった）。rpcss は DLL サロゲート（`REGCLS_SURROGATE`）の登録を一度で外さず、同時の起動はクラスごとの名前付きミューテックスで最初のサーバーを待つ（テーマごとに dllhost.exe が起動して残っていた） | すべて（別のプロセスに渡ったオブジェクトへの呼び出し、ローカル サーバーと代理の起動） |
| 0202 | comctl32: 最初に描く前に `LVM_SETITEMPOSITION` で置いた項目の位置を保つ（Windows 7 と同じ。参照機で、表示する前に置いた位置が描いた後も同じだった）。前は最初の描画で全部の項目を並べ直し、Windows 7 の「デスクトップ アイコンの設定」の 5 つのアイコンが 1 行に並んでいた | すべて（描く前に位置を決めるリスト ビュー） |
| 0203 | user32: ビットマップでない壁紙（JPEG など WIC が読む画像）も表示する（Vista 以降の Windows と同じ。記載あり）。Windows 7 の「デスクトップの背景」は選んだ画像を TranscodedWallpaper.jpg にして壁紙にし、デスクトップが単色のままで、選んだときのプレビューも出なかった | すべて（.bmp でない壁紙。ビットマップは前のとおり） |
| 0204 | uxtheme: 形式 4 のテーマ（Windows Vista と 7）の `GetThemeDocumentationProperty`。RMAP リソースの documentation クラスから、uxtheme.h が定める 4 つの名前（ThemeName、DisplayName、ToolTip、author）だけを答え、ほかは ERROR_UNKNOWN_PROPERTY（参照機の Windows 7 と同じ。`tests/theme-documentation.c`）。前は形式 4 に無い themes.ini を読もうとして落ち、Windows 7 の個人設定が Aero のテーマを当てると閉じていた | すべて（形式 4 のテーマ） |
| 0205 | kernelbase: `SHLoadIndirectString` のモジュールのパスの環境変数を展開する（「@%systemroot%\system32\main.cpl,-1020」）。Windows 7 の「マウスのプロパティ」がポインターの配色の名前をこれで読み、名前が空で「 (システム設定)」だけが並んでいた | すべてのプログラム（「%」のあるパスだけ。前は失敗していた） |
| 0206 | win32u: `SPI_GETSCREENSAVESECURE` と `SPI_SETSCREENSAVESECURE`（記載あり。`HKCU\Control Panel\Desktop` の `ScreenSaverIsSecure`）。Windows 7 の「スクリーン セーバーの設定」の「再開時にログオン画面に戻る」が読み書きし、前は失敗して変更が残らなかった | すべてのプログラム |
| 0207 | user32: 序数 2000（Windows 7 の user32 の名前の無いエクスポート。Windows 7 の shell32 がインポートする）。引数無しで TRUE を返す。参照機ではどのテーマでも、壁紙があっても無くても TRUE で、デスクトップのリスト ビューは透明のまま（`tests/desktop-listview.c`）。前は winebuild がこの序数を `LoadIconA` に振っていて 0 が返り、壁紙の無いテーマの後はデスクトップが単色のリスト ビューになり、壁紙のあるテーマにしても壁紙が出なかった（デスクトップのプロセスで shell32 のインポートを記録して見つけた） | すべてのプログラム（序数をインポートするのは Windows 7 の shell32 だけ） |
| 0208 | user32: アイコンのファイル名の環境変数を展開してから探す（`%SystemRoot%\system32\...`）。参照機の Windows 7 では `ExtractIconExW` と `PrivateExtractIconsW` がそのままの名前でアイコンを返す（`tests/expand-paths.c`）。Windows 2000 の「プログラムのアクセスと既定の設定」などのアイコンが一般のものになっていた | すべてのプログラム |
| 0209 | setupapi: AddReg と DelReg が `FLG_ADDREG_64BITKEY`（0x1000）と `FLG_ADDREG_32BITKEY`（0x4000）のレジストリのビューに書く（Windows と同じ）。32 ビットのプロセスが INF を処理すると、すべて Wow6432Node に入っていた。Windows 2000 の prefix がセットアップの INF から取る既定値（IniFileMapping など）が 64 ビットのビューにも入り、「画面のプロパティ」で選んだスクリーン セーバーが system.ini でなく利用者のレジストリに入り、セッションが起動する。DelReg の行は、ほかのフラグにかかわらず値を消す（Windows 2000 で測った。Wine は `FLG_ADDREG_DELREG_BIT` の無い行を飛ばし、Windows 2000 と XP の font.inf が前の LogPixels を消せず、DPI が変わらなかった） | すべてのプログラム（フラグの無い行は今までどおり） |
| 0210 | win32u: 1 つの文字セットを列挙するとき、フォントのシステム リンク（FontLink\SystemLink）がくれる文字セットでもそのフォントを返す（日本語の XP SP3 で測った Windows と同じ。Tahoma は日本語のコード ページを持たないが、SHIFTJIS_CHARSET を指定すると Tahoma の標準と太字が返る。DEFAULT_CHARSET では今までどおり自分の文字セットだけ）。Windows 2000 の「画面のプロパティ」が、既定の配色「Windows スタンダード」（日本語の Tahoma）を選ぶたびに「言語設定に不適切なフォント」と警告していた | すべてのプログラム（DEFAULT_CHARSET の列挙は今までどおり） |
| 0211 | user32: `LoadImage` の `LR_LOADTRANSPARENT` が、ランレングス圧縮（BI_RLE8、BI_RLE4）のビットマップの最初の画素を、最初のランの色（絶対モードならその最初の画素）として読む（Windows と同じ）。前はビットの最初のバイト（ランの長さ）を画素として読み、ほかのパレットの色を置き換えていた。Windows 2000 の「システムのプロパティ」の「全般」のコンピュータの絵（RLE4、背景はマゼンタ。`LR_LOADTRANSPARENT` と `LR_LOADMAP3DCOLORS` で読む）が、マゼンタの四角の上に出ていた | なし |
| 0212 | urlmon: 標準のゾーン（0〜4）の名前と説明を、Windows と同じくレジストリから返す。prefix がメディアの urlmon.dll の名前を入れる（Windows 2000・XP は REGINST、Windows 7 は urlmon.dll.mui）。前は Wine の訳（「マイ コンピューター」「制限済みサイト」）で、インターネット オプションの名前が XP・Windows 7 と違っていた | Windows 2000・XP・Windows 7 のシェル（ReactOS と素の Wine は Wine の訳） |
| 0213 | user32・comctl32: WM_SETFONT で、高さを項目の整数倍にするリスト ボックスを新しい項目の高さに合わせ直す（XP で測った動き）。前はシステム フォントの 18 px のままで、Windows 2000 の「日付と時刻」の空の AM/PM 欄が時刻の枠の下に白くはみ出していた | 常に（Windows と同じ動き） |
| 0214 | opengl32: glDrawBuffer を呼ばない単一バッファのコンテキストは前面バッファに描くとみなし、glFlush で画面に出す（Windows と同じ）。前は何も表示されず、Windows 2000 の「3D パイプ」が真っ黒だった（XP のものはダブル バッファで、影響なし） | 常に（Windows と同じ動き） |
| 0215 | win32u: ウィンドウのサイズ変更で、各段の四角形をポインタが枠をつかんだ所から求める（WM_SIZING が前の段に返した四角形からでなく。WM_MOVING は前の四角形を引き継ぐ。XP で測った動き）。また、作業領域の外にあるウィンドウ（タスク バーなど）はポインタを作業領域の外へも動かせる。前は行単位で高さを決めるタスク バーがゆっくりのドラッグで高くならず、低くはまったくならなかった（Windows 2000 と XP）。yuyukkuri さんの PR #14 の 0214 が見つけた問題 | 常に（Windows と同じ動き） |
| 0216 | win32u: GradientFill の長方形のグラデーションを、Windows と同じく 16.16 の固定小数点で切り捨てた刻みで進める（XP で 6 本・1271 ピクセルを測り、すべて一致）。前は正確な補間で、ところどころ 1 明るかった。PR #14 の 0180・0201 が見つけた問題 | 常に（Windows と同じ動き） |
| 0217 | user32: 同じ大きさ・同じ深さのアイコンの画像のうち、カラーでは色数（bColorCount）の多いほう、モノクロでは少ないほうを選ぶ（順番によらない。XP で 36 通り測って一致）。前は先にあるほうで、フリーセルの 8 色の画像が選ばれていた。PR #14 の 0176 が見つけた問題 | 常に（Windows と同じ動き） |
| 0218 | user32: アイコンを縮めるとき、元の画素の面積で重みを付けた平均にする（2:1 では XP と全画素一致）。前は BLACKONWHITE の伸縮で色がつぶれ、32×32 しかないフリーセルやマインスイーパの小さいアイコンが黒い影になっていた。yuyukkuri さんの PR #14（拡大は変えない） | 常に（Windows と同じ動き） |
| 0219 | win32u: クラシックのタイトル バーのグラデーションを、アイコンの後ろの単色をバーの高さの幅にし、ボタンの手前 2 ピクセルまで伸ばす（XP で SetWindowTheme で測り、PR #14 の 0177 の Windows 2000 の測定とも一致）。前は両端が 2 ピクセル左だった | 常に（Windows と同じ動き） |
| 0220 | gdi32、win32u、wow64win: EnableEUDC で、そのプロセスの ANSI コード ページに登録された外字のフォント（HKCU\EUDC、SystemDefaultEUDCFont）を読み込む。無効にして有効にすると、同じファイルでも読み直す（外字エディタで保存した形がそのプロセスに出る。PR #14 の 0203）。GetEUDCTimeStamp(ExW) を足す。前は EnableEUDC が FALSE を返すだけで、外字エディタが保存で「EnableEUDC() Error」になった（yuyukkuri さんの PR #14 の 0185） | 常に（登録された外字のフォントがあるときだけ働く） |
| 0221 | win32u: U+E000〜U+F8FF の文字を外字のフォントで描く（基のフォントのセルの高さに合わせ、外字の無い点は基のフォントのまま）。描画、幅、ABC 幅、文字列の幅が同じ置き換えを通る。初期化は pthread_once（PR #14 の 0190） | 常に（同上） |
| 0222 | comctl32: ツリー ビューの項目のカスタム描画（CDDS_ITEMPREPAINT）の後、文字の幅が測り直しのために消されていれば測り直す。Windows 2000 の素の SP4 の管理コンソール（MMC 1.2）はそこで項目のコールバックの文字を求め、Wine はそれで幅を消すので、文字が 4 ピクセルの枠に描かれ、コンピュータの管理とイベント ビューアのツリーに名前が出なかった | — |
| 0223 | win32u: DrawCaptionTemp の DC_INBUTTON と DC_ACTIVE（押されたボタン）を、DC の文字色と背景色によらず、ボタンの面とハイライトの色の市松で塗る。Windows 2000 のタスク バーはタブ コントロールのオーナー描画で、作業中のボタンをこれで描くが、DC にはタブ コントロールの面の色と黒が入っていて、Wine では無地の灰色になっていた（Windows 2000 SP4 の VM で、DC の色を 4 通りに変えても同じ市松になることを確かめた） | — |
| 0224 | kernelbase: CompareString の NORM_STOP_ON_NULL（0x10000000）で、それぞれの文字列を長さの中の最初の null で終える（XP SP3 と Windows 7 SP1 で測った Windows と同じ）。前はフラグを受け付けて無視し、null の後ろのバイトまで比べていた。XP と Windows 7 の shlwapi の StrIsIntlEqual がこのフラグで比べる（XP のスタートメニューは UserAssist の値の名前をこれで調べる） | なし（Windows と同じ動き） |
| 0225 | win32u, user32, uxtheme: スクロールバーの角のサイズ グリップ。サイズ変更できる窓の右下の角（子の窓は親のクライアントの角に届くとき）に、Windows と同じグリップを描き、当たり判定を HTBOTTOMRIGHT にする（子のグリップはトップレベルの窓の大きさを変える）。`WS_EX_LEFTSCROLLBAR` では左下に反転して描き、当たり判定は Windows 7 で HTBOTTOMLEFT、Windows 2000 と XP で HTHSCROLL（XP のスタイルは左にグリップを描かない）。DrawFrameControl のグリップも Windows と同じ形（4〜48 ピクセルで Windows 2000・XP・7 の実機と画素で一致）。前は角を 1 ピクセル狭く塗るだけで、グリップを押しても何も起きなかった | XP・Windows 7・Windows 2000 のセッション |
| 0226 | server: 連鎖の実行中に外したフックを、スレッドの終わりにもう一度数から引かない。スレッドのフックの数が負になって wineserver が assert で止まり、セッションの終わりにまだ書き出していないレジストリの変更が消えていた（「画面のプロパティ」でフォント サイズを変えて再起動すると元に戻っていた） | すべてのプログラム |
| 0227 | user32, uxtheme: ビジュアル スタイルが有効な間、プログラムに返すキャプション ボタンの幅をスタイルから決める。XP は SM_CXSIZE・SM_CXSMSIZE と NONCLIENTMETRICS の iCaptionWidth をスタイルのキャプションの高さと小さいボタンの幅に（XP の実機で、96 DPI で 25 と 17、120 DPI で 31 と 21）。Windows 7 は SM_CXSIZE と iCaptionWidth をキャプションの高さとスタイルの閉じるボタンの画像（28x17）の比で、SM_CXSMSIZE を小さいキャプションの高さと小さい閉じるボタンの画像で（Windows 7 ベーシックの実機で 35 と 20。設定した幅によらない）。「個人設定」でテーマを選ぶと幅が 21 になり、Windows 7 ベーシックのボタンが四角くなっていた。ツール ウィンドウも XP と Windows 7 の実機と同じく、小さいキャプションと枠と閉じるボタン（XP の Luna で 13x13、Windows 7 で 16x16）をスタイルで描き、角は四角、アイコンは描かない。閉じるボタンの当たり判定もその大きさに合わせ、残りのキャプションは HTCAPTION（前はクラシックのグラデーションのキャプションと枠で、XP では大きい閉じるボタンの絵が乗り、当たり判定は幅 25 px）。保存した値はそのままで、uxtheme の Classic* の関数はそれを返す | XP と Windows 7 のセッション |

### 外部シェルの窓、ゴースト、画面のロック（0228〜0246）

外部シェルのセッションでの窓の表示と切り替え、応答しないプログラム、スクリーン セーバーと画面のロックです。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0228 | win32u: 表示したばかりのトップレベルの窓を、描き終わるまで（最長 300 ms）画面に出さない。XP のスタートメニューが白い四角のあとで描かれていた（Atom N550 で 44〜148 ms 白かった）。その間、表示中のポップアップの X の背景を黒にせず、下の画面を見せる（winex11）。Win+D で画面が一瞬（約 35 ms）黒くなっていた。ほかのトップレベルの窓にも X の背景を付けず、Win+D やタスクバーで元に戻した窓の位置が一瞬黒くならない（取り込みの確認で広げた）（LunaticOS 0152） | あり |
| 0229 | win32u: 壁紙や模様を設定したプロセスが、外部シェルのデスクトップ（Progman）に描き直しを頼む。画面のプロパティでテーマを変えても、次のログオンまでデスクトップの壁紙が変わらなかった。シェルの窓には WM_SETTINGCHANGE（SPI_SETDESKWALLPAPER）も送る（XP のデスクトップは、壁紙の無い状態からはこれを受けて初めて壁紙を描く）。同じ絵で位置（WallpaperStyle）だけを変えたときも、win32u の数え直しで PaintDesktop が読み直し、すぐ変わる（LunaticOS 0153） | あり |
| 0230 | user32: `%SystemRoot%\explorer.exe` のアイコンを XP の explorer（`C:\xp\xp-explorer.exe`）から読む。テーマを適用するとマイ コンピュータのアイコンが Wine の explorer の白紙のアイコンになっていた（LunaticOS 0154） | あり（XP のセッション） |
| 0231 | user32: 応答しないプログラムで XP のタスクバーが止まらないようにする。opt-in のとき、ほかのスレッドの窓への SwitchToThisWindow は待たずに頼み、200 ms 以内に WM_NULL に答えないスレッドは proxy（`Win4WineHungWindows`）に知らせる（Alt+Tab としての呼び出しでは前面の決まりによらず前面にする）。EndTask を実装する（stub で、タスクバーのボタンの「閉じる」で XP の explorer が落ちていた。opt-in のときは proxy が「プログラムの終了」を出す）。Wine のタスク マネージャーは EndTask で終わらせ、proxy のゴースト窓を項目にせず、アイコンを SMTO_ABORTIFHUNG で聞く（LunaticOS 0200） | SwitchToThisWindow はあり、EndTask は Wine 全体 |
| 0232 | winex11: XP と Windows 7 のセッションでは、スクリーンセーバーを使うかどうかと待ち時間を X サーバーではなくレジストリに置く。画面のプロパティの「スクリーン セーバー」タブ（Windows 7 ではスクリーン セーバーの設定）で選んだものが X の画面の消灯と混ざっていた。スクリーンセーバーはセッションが起動する（LunaticOS 0158） | あり（XP、Windows 7 と Windows 2000 のセッション） |
| 0233 | user32、win32u: LockWorkStation が、`WIN4WINE_LOCK_REQUEST` の指すファイルに書いてセッションに画面のロックを頼む（stub だった）。Win+L はシェルにもプログラムにも届けない（LunaticOS 0159） | あり（`WIN4WINE_LOCK_REQUEST` があるとき） |
| 0234 | user32, win32u: 窓の切り替えでクラシックの枠が一瞬見えないようにする。win32u がクラシックの枠を描き、user32 がその上にテーマの枠を描く（0069）間に、同じプロセスの別のスレッドが画面に出していた。`WM_NCPAINT`・`WM_NCACTIVATE`・`WM_SETTEXT`・`WM_SETICON` では、両方を描き終わるまで（最長 300 ms）出さない（`tests/nc-activate-flash.c`）（LunaticOS 0203） | あり |
| 0235 | win32u: XP のデスクトップを全画面のプログラムとして扱わず、カーソルを閉じ込めない。ログインのときに winex11 が見えないクリップ用の窓をデスクトップの上に出してポインタをつかみ、右クリックのメニューがそれを放した後もその窓が残って、デスクトップのクリックが届かなくなっていた。シェルの窓のスレッドの窓（Progman と Win+D の WorkerW）は対象外にする（LunaticOS 0205） | あり |
| 0236 | ntdll: XP と Windows 2000 のセッションで、ストリームのある名前（`Thumbs.db:encryptable`）を、ストリームの無いファイル システム（FAT）と同じく無効な名前として断る。Wine では `:` が名前に使えるので、XP の shell32 が縮小版を書くたびに、空の `Thumbs.db:encryptable` が Linux のフォルダにできていた（取り込みの確認で直したもの） | あり（XP と Windows 2000 のセッション） |
| 0237 | win32u: Wine の外で変わった画面のモード（`xrandr`、Linux の画面の設定、モニタの抜き差し）を、外部シェルでは Windows と同じくすべての窓に `WM_DISPLAYCHANGE` で知らせる（Wine はデスクトップの窓だけに知らせ、ReactOS のタスクバーが前の画面の幅と位置のまま残っていた）。プログラムが変えたときは 2 度知らせることになるが、シェルの窓は 1 度と同じに扱う | `WIN4WINE_EXTERNAL_SHELL` |
| 0238 | win32u: シェルのセッションで「標準」のスムージングを選んだときも、ClearType と同じく fontconfig と X の設定より prefix の設定を優先する（ClearType でログオンしたセッションの fontconfig はサブピクセルの並びを持ち続けるので、Windows 7 の ClearType テキスト チューナーで ClearType を切っても、後から起動したプログラムが ClearType のままだった）。prefix のフォントの縁の平滑化が切ってあれば（FontSmoothing 0。Windows 2000 の既定）、fontconfig が何を選んでいても、品質を指定しない文字を平滑化せずに描く（MS UI Gothic の埋め込みビットマップの大きさはそれを使う）。前は切ったときは fontconfig のままだったので、Windows 2000 のタスク バーや題名バーの文字が灰色の縁の付いた平滑化で描かれていた。ReactOS の prefix は切ってあるが、今までどおり fontconfig に任せる | XP、Windows 7、Windows 2000 のシェル（標準のスムージングか、切ったとき） |
| 0239 | winex11: 外部シェルのセッションで、別のプロセスの窓の子窓（スクリーン セーバーの設定のプレビュー。`.scr /p`）を、Wine が描く枠の分ずらして置く。前はプレビューがモニターの絵から枠の分だけ左上にずれていた | 外部シェルのセッション |
| 0240 | user32: シェルが自分のプロセスで描くデスクトップ（PaintDesktop）が、ほかのプロセスが設定した模様も使う（壁紙は前から読み直していた）。Windows 2000 の「画面のプロパティ」で選んだ模様が見本にしか出なかった。yuyukkuri さんの PR #14 の 0212 が見つけた問題 | 外部シェル |
| 0241 | winex11.drv: Win32 で最小化されている窓には _NET_ACTIVE_WINDOW を送らない。Win+D（SW_SHOWMINNOACTIVE）で最小化されたアクティブな窓を Wine が後でまたアクティブにすると、WM が EWMH どおり元に戻し、次の Win+D で全部が戻らなかった | 外部シェルのセッション |
| 0242 | server, winex11.drv: 起動中のプログラム（作られてから 30 秒以内で、まだフォアグラウンドを持ったことがないもの）は、作られた後にユーザーが別のプロセスでキーかボタンを押していたら、フォアグラウンドを取れない（Windows のフォアグラウンド ロック）。winex11 はそういう窓をアクティブにせずにマップする。起動直後にスタート ボタンを押すと、プログラムの最初の窓が X のフォーカスを取ってスタート メニューを閉じていた | 外部シェルのセッション |
| 0243 | win32u: アクティブな窓を最小化したら Z オーダーの次の窓をアクティブにする。タスクバーがフォアグラウンドを持っているとき（Wayland のセッションではボタンのクリックで compositor がタスクバーにフォーカスを渡す）は、一番上の窓の最小化でそうし、フォアグラウンドを内部の変更として渡す。最小化した窓がアクティブのまま残り（X11）、またはタスクバーに残って（Wayland）、どの窓にもキーボードが届かなかった | 外部シェルのセッション |
| 0244 | server: ホットキー（WM_HOTKEY）を受け取るスレッドに、そのキーの時刻のユーザー入力を与え、押下をそのプロセスのものとして記録する（Windows ではホットキーを受け取ったプロセスはフォアグラウンドを設定できる）。ReactOS の Show Desktop（Win+D）は最小化の後でデスクトップにフォアグラウンドを渡すが、タスクバーからプログラムをアクティブにした後は wineserver が拒否し、最小化したプログラムがフォアグラウンドに残ってどの X の窓にもフォーカスが無く、2 回目の Win+D がどこにも届かなかった | 外部シェルのセッション |
| 0245 | winex11.drv: ウィンドウマネージャが Wine のものでない窓（Linux の窓）をアクティブにしたとき、Win32 のフォアグラウンドをデスクトップ窓に渡さない。Windows 7 の X11 セッションで、プロキシが Linux の窓の枠をフォアグラウンドにした後に Wine がそれを取り上げ（フォアグラウンドがデスクトップ窓 #32769 でアクティブな窓が無い）、アクティブな Mousepad のタスクバーボタンを押しても最小化されなかった | 外部シェルのセッション |
| 0246 | win32u: 外部シェルのセッションで、定数の不透明度が 0 の層の窓（SetLayeredWindowAttributes の LWA_ALPHA）を空の形にする（何も描かず、クリックは下の窓へ）。セッションのウィンドウマネージャは _NET_WM_WINDOW_OPACITY を出さないので、拡大鏡が虫眼鏡に縮んだあともツール バーが残っていた。1〜254 は不透明のまま（PR #44） | 外部シェルのセッション |

### ドライブとリムーバブル メディア（0247〜0256）

mountmgr.sys が UDisks2 に従ってドライブを作り、取り出せるようにするものです。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0247 | mountmgr: D-Bus の PropertiesChanged を UDisks2 のものだけ受け取る。ほかのサービスのシグナルのたびに CPU を使っていた（LunaticOS 0162） | なし |
| 0248 | mountmgr: ボリュームの到着はマウントされたときに 1 回、取り外しも知らせる。UDisks2 の変化のたびに DBT_DEVICEARRIVAL を送り、ディスクの窓が何度も開いていた（LunaticOS 0163） | なし |
| 0249 | mountmgr: マウントしたディスク イメージ（ループデバイスの CD・DVD）を「取り出し」でアンマウントする（LunaticOS 0164） | なし |
| 0250 | mountmgr: USB メモリとメモリーカードを、1 つのドライブ文字の「リムーバブル ディスク」にする。パーティションの無いハイブリッドの USB メモリのディスク全体や、暗号化した USB メモリの外側にはドライブを作らない（LunaticOS 0168） | なし |
| 0251 | mountmgr: USB メモリの「取り出し」と「ハードウェアの安全な取り外し」で、アンマウントして電源を切る（暗号化したものは先にロックする）（LunaticOS 0169） | なし |
| 0252 | mountmgr: 外したドライブの文字を空ける。Wine を止めている間に抜いたものの残りも起動時に消す（LunaticOS 0170） | なし |
| 0253 | ntdll: つながらないネットワーク ドライブがあっても、そのドライブ以外の処理を待たせない。Unix のパスを Windows のパスにするたびに全ドライブを stat していた（LunaticOS 0174） | なし |
| 0254 | ntdll・mountmgr: ReactOS のシェルの「取り出し」で、マウントしたディスク イメージ（と USB メモリ）を取り出す。ReactOS は `\\.\E:` を開いて、ロック、`FSCTL_DISMOUNT_VOLUME`、取り出しの許可、`IOCTL_STORAGE_EJECT_MEDIA` を送るが、Wine はドライブの Unix のデバイス（ループ デバイスなど、root と disk のグループしか開けない）を開いてアクセス拒否になっていた。ユーザーが Unix のデバイスを開けないドライブは、DOS 名がリンクする mountmgr のデバイスを開き、mountmgr はディスク イメージと USB メモリへのディスマウントと取り出しの許可に応える（XP は mountmgr のボリュームを開くので前から動いていた。取り込みの確認で直したもの） | なし |
| 0255 | mountmgr: ディスク イメージ（ループ デバイスの CD ドライブ）の `STORAGE_DEVICE_DESCRIPTOR` の BusType を `BusTypeFileBackedVirtual` にする（Windows でマウントした ISO と同じ。`ntddstor.h` に `BusTypeVirtual` と `BusTypeFileBackedVirtual` を足す）。XP の「ハードウェアの安全な取り外し」が、コンピュータ自身の CD ドライブを「ディスク イメージ」として出していた（取り込みの確認で直したもの） | なし |
| 0256 | kernelbase: `GetDriveTypeW` がボリュームの GUID のパス（`\\?\Volume{...}\`）を受け付け、そのボリュームの種類を返す（最初のマウント ポイントに置き換える）。Windows 2000 の shell32 はドライブの種類をこのパスで聞き、DRIVE_UNKNOWN だとマイ コンピュータのドライブ名が化けていた。参照機の Windows 7 では `C:\` と同じ 3（`tests/expand-paths.c`） | すべてのプログラム |

### ネットワーク ドライブ、共有、アカウント、アクセス権（0257〜0275）

XP の「ネットワーク ドライブの割り当て」「共有」タブ、「ユーザー アカウント」を Linux（Samba とアカウント）につなぎ、ファイルのアクセス権を Linux の権限と合わせるものです。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0257 | mpr: 覚えたネットワーク ドライブを再接続し、UNC 名を答える。CONNECT_INTERACTIVE の接続もネットワーク プロバイダーに渡す（LunaticOS 0171） | なし |
| 0258 | mpr: 「ネットワーク ドライブの割り当て」と「切断」で、XP の mprui.dll のダイアログを出す（stub で何も起きなかった）。Windows 2000 の mprui.dll の接頭辞の無い名前も使う（LunaticOS 0172） | あり |
| 0259 | credui: CredUIInitControls が資格情報のコントロール（ユーザー名とパスワードの欄）を登録する。「別のユーザー名で接続」が開けなかった（LunaticOS 0173） | なし |
| 0260 | mpr: ネットワーク プロバイダーのコンピュータと共有フォルダを XP のシェルがたどれるようにする（WNetGetProviderTypeW など）。「ワークグループのコンピュータを表示する」が開けなかった（LunaticOS 0175） | なし |
| 0261 | netapi32: このコンピュータの共有の関数（NetShareAdd など）を、登録された共有プロバイダー（`linuxshare.dll`、Samba の usershare）に渡す。XP の「共有」タブでフォルダを共有できる（LunaticOS 0176） | あり（プロバイダーがあるとき） |
| 0262 | hnetcfg: Wine にはファイアウォールが無いので、どのサービスも有効と答える。「共有」タブの項目がすべて灰色だった（LunaticOS 0177） | なし |
| 0263 | advapi32: GetEffectiveRightsFromAclW を実装する（stub だった）。「ネットワーク ユーザーによるファイルの変更を許可する」の状態が分かるようにする（LunaticOS 0178） | なし |
| 0264 | netapi32: このコンピュータのアカウントの関数（NetUserAdd など）を、登録されたアカウント プロバイダー（`linuxaccounts.dll`、Linux のユーザー）に渡す。XP の「ユーザー アカウント」が使う（LunaticOS 0179） | あり（プロバイダーがあるとき） |
| 0265 | advapi32: プロバイダーのアカウントに LookupAccountSidW などで名前を付ける（LunaticOS 0181） | あり（プロバイダーがあるとき） |
| 0266 | control: `control userpasswords2` で XP の「ユーザー アカウント」を開く（LunaticOS 0182） | あり |
| 0267 | control: XP、ReactOS、Windows 2000 のシェルのセッションで、「ファイル名を指定して実行」の `control` と `control printers` が、シェルのコントロール パネルと「プリンタと FAX」を開く（`explorer.exe` にフォルダのパスを渡し、0090 でシェルの explorer に届く）。それぞれ Wine のコントロール パネルが開くか、何も開かなかった。Windows 7 の `control printers`（デバイスとプリンター）は変えない（取り込みの確認で直したもの）。XP のシェルでは `control desk.cpl` などのアプレットも、XP のシェルと同じく `C:\windows\rundll32.exe` と XP の shell32 で開く（前は Wine の 64bit の desk.cpl が開いた。LunaticOS 0210）。Windows 2000 のシェルでは `C:\win2k\win2k-rundll32.exe` と Windows 2000 の shell32 で開く | あり |
| 0268 | advapi32: GetInheritanceSourceW と FreeInheritedFromArray を足す。持ち主だけが開けるフォルダの「共有」タブが開けなかった（LunaticOS 0183） | なし |
| 0269 | server: XP のセッションで、自分のフォルダの DACL に Administrators も入れる。共有をやめたフォルダをもう一度共有できなかった（LunaticOS 0184） | あり（XP のセッション） |
| 0270 | server: XP のセッションで、ホームフォルダ（マイ ドキュメント）をほかの人に開く DACL を受け付けない（LunaticOS 0185） | あり（XP のセッション） |
| 0271 | advapi32: SetSecurityInfo で保護した DACL を保護したままにし、継承のエントリを重ねない（LunaticOS 0186） | なし |
| 0272 | server: XP のセッションで、XP のアクセス権（DACL）を Linux の POSIX ACL とモードに反映し、Linux 側の権限から XP の DACL を作る。「共有」タブの文言どおりのことが Linux のプログラムにも効く（LunaticOS 0187） | あり（XP のセッション） |
| 0273 | advapi32: TreeResetNamedSecurityInfoW を実装する（成功を返すだけの stub だった）。「このフォルダをプライベートにする」が中のファイルまで届く（LunaticOS 0188） | なし |
| 0274 | server: XP のセッションで、保存した DACL は Linux の権限と合っている間だけ見せる。`chmod` の後も古い DACL が見えていた（LunaticOS 0189） | あり（XP のセッション） |
| 0275 | advapi32: XP のセッションで、フォルダの新しい権限を中のファイルとフォルダにも反映する（LunaticOS 0190） | あり（XP のセッション） |

### 印刷（0276〜0283）

winspool を CUPS のキュー、ジョブ、設定に合わせるものです。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0276 | winspool: FindFirstPrinterChangeNotification などを実装し、CUPS のプリンタの追加・変更・削除に追いつく。「プリンタと FAX」が CUPS のプリンタを表示する。PPD の取得は 2 秒で諦める（LunaticOS 0193） | なし |
| 0277 | winspool: DevicePropertySheets と DocumentPropertySheets を足す。プリンタの「プロパティ」と「印刷設定」が開く（LunaticOS 0194） | なし |
| 0278 | wineps: プロパティ ページで OK を押したときの選択を残す（LunaticOS 0195） | なし |
| 0279 | winspool: EnumJobs で CUPS の印刷ジョブを返す。XP のキューの窓にジョブが出る（LunaticOS 0196） | なし |
| 0280 | winspool: XP からのプリンタの一時停止とジョブの取り消しを CUPS に伝える（LunaticOS 0197） | なし |
| 0281 | winspool: 「通常使うプリンタに設定」を CUPS の既定のプリンタにする（LunaticOS 0198） | あり |
| 0282 | winspool: XP でプリンタを削除すると CUPS のキューも削除する（LunaticOS 0199） | CUPS への要求はあり |
| 0283 | localspl: CUPS の印刷ジョブに、ASCII でない題名も全部渡す（変換先の大きさを len + 3 + 1 と渡していて、XP のテスト ページ「テスト ページ」が「テスト 」になっていた）。cups-pdf のファイル名は既定では PostScript の %%Title（wineps が ANSI のコード ページで書く）から付くので、`scripts/setup.sh` が PDF のプリンタの TitlePref を 1 にし、ジョブの題名から付けます（「テスト_ページ-job_23.pdf」。取り込みの確認で直したもの） | なし |

### シェルの設定を Linux へ（0284〜0293）

シェルの設定のダイアログでの変更を、`WIN4WINE_SETTINGS` の補助（session/settings.c）を通して Linux に反映するものと、Windows のサービスの代わりです。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0284 | ntdll・kernelbase・wineserver: XP の「日付と時刻」で、Linux の時計とタイムゾーンを変える。`SetLocalTime` などの時刻の変更（2 秒以上）とタイムゾーンの変更を、セッションの設定の補助（`session/settings.c`。systemd-timedated と polkit）に渡す。`SetDynamicTimeZoneInformation` も実装。動いている Wine も `/etc/localtime` の変化に気づく。XP と ReactOS のシェルでは、夏時間のないゾーンの夏時間の差を 0、夏時間の名前を標準時の名前にする（XP の実機と同じ。「東京 (夏時間)」と出ていた） | `WIN4WINE_SETTINGS`（XP の値は XP、ReactOS と Windows 2000 のシェル） |
| 0285 | ntdll: Linux が NTP で同期しているときに手で時刻を設定すると、設定の補助（`settings time`）が先に同期を切ってから設定し（終了コード 2）、NtSetSystemTime が W32Time の `Parameters\Type` を NoSync にする。「インターネット時刻」は次に開いたとき同期がオフと出る。前は systemd-timedated が断り、「変更を保存できませんでした」になっていた | `WIN4WINE_SETTINGS` |
| 0286 | user32・win32u: XP の「マウス」と「キーボード」で、Linux のポインタの速さ・加速・左右のボタンの入れ替えとキーのリピートを変える。`SystemParametersInfo` のこれらの値が変わると、5 つの値と順番の番号をセッションの設定の補助（`session/settings.c`）に渡す（X は xinput と xset、Wayland は labwc の rc.xml）。左右の入れ替えは X が行うので、Wine のキーの状態では入れ替えない。`SPI_SETMOUSESPEED` は Windows と同じく pvParam の速さを使う（uiParam が 0 のとき。XP の画面で速さが 0 になっていた） | `WIN4WINE_SETTINGS`（pvParam の速さはすべて） |
| 0287 | powrprof・ntdll: XP の「電源オプション」で電源設定を一覧・変更・保存・削除し、選んだ設定のとおりにモニタを消してスタンバイにする。電源設定を XP と同じくレジストリに読み書きする（`HKCU\Control Panel\PowerCfg` と `HKLM\...\Controls Folder\PowerCfg`。Wine はスタブで、空の画面になっていた）。`ValidatePowerPolicies` を足し、`IsPwrSuspendAllowed` は S1〜S3 のどれかで可とする。`SystemPowerCapabilities` は Linux のできること（`/sys/power/state` の mem と disk、スワップ、ふた、電池）を返し、`SetSuspendState`（XP の「コンピュータの電源を切る」のスタンバイ）はセッションの設定の補助で logind にスタンバイ・休止状態を頼む。モニタとスタンバイの時間はセッション（`session/screen.c`）が読む | `WIN4WINE_SETTINGS`（レジストリの読み書きは、電源設定があるときすべて） |
| 0288 | winepulse・mmdevapi・winmm: XP の「サウンドとオーディオ デバイス」と「ボリューム コントロール」で、Linux の音量とミュートを変え、ほかで変えた音量（キー、パネル、pavucontrol）にもついていく。音声ドライバに 2 つの呼び出し（音量とミュートの読み書き `endpoint_volume`、変化を待つ `wait_endpoint_change`）を足し、winepulse ではデバイスの PulseAudio・PipeWire のシンク・ソース（既定のデバイスは既定のもの）で行う（ほかのドライバは未実装のまま）。`IAudioEndpointVolume` はそれを使い、コールバックに変化を伝える（Wine は自分だけの値で、何も変えなかった）。XP と ReactOS のシェルでは、winmm のミキサーのマスターがその音量になり（XP と同じ。Wine はプロセスの音量）、1 チャンネルでソースのラインを持たず、`MM_MIXM_CONTROL_CHANGE` を送る。`MIXER_GETLINECONTROLSF_ONEBYID` はコントロールからラインを決める（ボリューム コントロールがコントロールを見つけられず、つまみが上に張り付いていた） | `WIN4WINE_SETTINGS`（ミキサーは XP、ReactOS と Windows 2000 のシェル） |
| 0289 | user32・win32u: XP の「画面のプロパティ」（設定）で選んで残した解像度を、次のログオンでも使う。`CDS_UPDATEREGISTRY` で残したモードを当てたとき（`CDS_NORESET` で入れてから NULL で当てたときも）、セッションの設定ヘルパー（`display`）が X サーバーの出力のモードを記録し、次のログオンで当て直す（Wine はレジストリのモードを揮発性のキーに置き、セッションが終わると消えていた）。プログラムが自分のために変えたモードは記録しない。外部シェルでは、`SPI_SETWORKAREA` で決めた作業領域を、主モニターの矩形が変わったら捨てる（Windows と同じ。画面を小さくして戻すと、XP のデスクトップが小さい作業領域の大きさのまま残り、壁紙の右と下が描き直されなかった） | `WIN4WINE_SETTINGS`（作業領域は `WIN4WINE_EXTERNAL_SHELL`） |
| 0290 | netapi32・dnsapi・kernelbase・advapi32・services・srvsvc・wineboot ほか: XP の「システムのプロパティ」（sysdm.cpl と、「コンピュータ名」タブの netid.dll）で、Linux のホスト名と説明を変える。コンピュータ名の変更（`SetComputerNameExW`）をセッションの設定ヘルパー（`hostname`。systemd-hostnamed と polkit）に渡し、Linux が受け付けない名前は `ERROR_INVALID_COMPUTERNAME`、断られたら `ERROR_ACCESS_DENIED` にする。「コンピュータの説明」（`NetServerGetInfo`・`NetServerSetInfo` の 101 のコメント）は Linux の pretty host name（`/etc/machine-info`、ヘルパーの `description`）。名前の確認（`I_NetNameValidate`、`NetValidateName`、`DnsNameCompareEx_W`、`DnsStatusString`。XP で測った答えのとおり。`DnsValidateName` は制御文字も不正な文字にする）、ワークグループ（`NetJoinDomain` がレジストリに残し、`LsaQueryInformationPolicy`・`NetGetJoinInformation`・`DsRoleGetPrimaryDomainInformation` がそれを返す。既定は XP と同じ WORKGROUP）を足す。「変更」が使えるよう、srvsvc が Workstation サービス（LanmanWorkstation）も動かし、wineboot が `Tcpip\Linkage` をアダプタごとに書く。services.exe は、共有プロセスのサービスを同じバイナリの動いているプロセス（svchost.exe）で始める（Wine はサービスごとに svchost.exe を起こしていた）。「詳細設定」の「起動と回復」と「ユーザー プロファイル」のために、`Rtl*BootStatusData`（bootstat.dat の無いときの答え）、`pSetupDoesUserHavePrivilege`、`DeleteProfile`（断る）、netid.dll のために msvcp60 の `char_traits::assign` を足す。ワークグループは Samba には渡さない | `WIN4WINE_SETTINGS`（Linux への変更だけ） |
| 0291 | kernelbase・srvsvc・services: ReactOS の「システムのプロパティ」で、Linux のホスト名と説明を見て変える。`SetComputerNameExW` は Windows と同じく次の起動の名前（`NV Hostname`、`NV Domain`）も書く（ReactOS の netid.dll はそれを読み、フル コンピュータ名が「.」だった）。セッションでは services.exe がサービスに `WIN4WINE_SETTINGS` を渡し、Server と Workstation のサービスのプロセスがレジストリの説明（`srvcomment`。ReactOS は `NetServerSetInfo` を使わずここに書く）を見張って、初めは Linux の説明にし、変わったら `NetServerSetInfo`（パッチ 0290）で Linux に渡す（断られたら Linux の説明に戻す） | NV の値はすべて、ほかは `WIN4WINE_SETTINGS` |
| 0292 | audiosrv: 「Windows Audio」サービス（AudioSrv）。動いていると報告するだけ（Wine の音声は各プロセスの中で動く）。Windows 7 の通知領域の音量アイコンはこのサービスが止まっていると × を付ける | すべて（wine.inf） |
| 0293 | w32time: Windows Time サービス（W32Time）と w32time.dll を足し、Linux の NTP クライアントの代わりにする。セッションでは起動のたびに Linux の設定（同期するか、サーバー、前回の同期）をレジストリに写し、「日付と時刻」の「インターネット時刻」（XP・ReactOS・Windows 7）でのオン・オフを Linux に渡す（`session/settings.c ntp`、polkit）。パスワードが入らず Linux が変わらなかったときは、止められてもサービスは動き続け、自動で起動する設定に戻る（Windows 7 の「日付と時刻」は同期を切るときサービスを無効にして止め、動いているかで同期を表示するため）。「今すぐ更新」は systemd-timesyncd を再起動する。状態の関数（MS-W32T の `W32TimeQueryStatus` ほか）と設定の関数は Windows 7 で測った戻り値どおり。別のサーバーは Linux に渡さない（Linux のサーバーに戻る） | すべての prefix（Linux への反映はセッションだけ） |

### ReactOS の設定（0294〜0295）

ReactOS のシェルの設定のアプレットのためのものです。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0294 | setupapi・winmm: ReactOS のシェルのタスクバーに ReactOS の音量と電源のアイコン（stobject.dll）を出す。stobject.dll が読み込めるよう `CM_Request_Device_Eject_ExA`・`ExW` を足す（スタブ）。ReactOS のシェルでは、ミキサーのマスターのミュートをコントロール 0、音量を 1 にする（ReactOS の音量アイコンはミュートのコントロールを探す前に戻り、コントロール 0 をミュートとして読むので、音量が 0 でない限りミュートの絵になっていた）。ReactOS のボリューム コントロールとサウンドは種類でコントロールを探す | エクスポートはすべて、番号は ReactOS のシェル |
| 0295 | uxtheme: ReactOS のシェルの時計は、パッチ 0080（XP の時計の窓のサブクラス）を使わず自分で描く。0080 は背景を通知領域への `WM_PRINTCLIENT` で描くが、ReactOS の通知領域はそれを扱わないので、1 分ごとの時刻が前の時刻に重なっていた | ReactOS のシェル |

### 音量とサウンド（0296〜0302）

通知領域の音量と、サウンドのダイアログ、サウンド スキームの音のためのものです。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0296 | mmdevapi: `EnumAudioEndpoints` のマスクを Windows 7 と同じく調べる（状態のビットも 28〜30 ビットも無いときだけ `E_INVALIDARG`、ほかのビットは無視）。Windows 7 の「サウンド」（mmsys.cpl）は 0x1000000f を渡す。テストつき | すべて |
| 0297 | mmdevapi: オーディオ エンドポイントに Windows 7 と同じアイコンのプロパティ（mmres.dll の形状ごとのアイコン）を持たせる。Windows 7 の音量ミキサーはアイコンの無い装置を出さず、通知領域の音量アイコンは「オーディオ出力デバイスがインストールされていません」になる | すべて |
| 0298 | mmdevapi, winepulse.drv: 装置の `IAudioMeterInformation`（ピーク メーター）。winepulse は出力先のモニター ソースからピークを読む。ほかのドライバーは未実装を返し、メーターは無音になる | すべて（メーターが動くのは PulseAudio のみ） |
| 0299 | mmdevapi: Windows 7 のセッションの 64bit のプログラムで、装置が Windows 7 の「サウンド」（mmsys.cpl）の求める文書の無いインターフェース `{ed899cbb-…}` を返す。5 番目と 9 番目のメソッドでデバイスの状態を渡し（Windows 7 で測った形）、ほかは呼び出し側のデータを変えずに成功する。無いと「オーディオ デバイスがインストールされていません」と出ていた。「準備完了」「既定のデバイス」、既定のデバイスの印、レベル メーターが出て、無いデバイスは出ない | Windows 7 のシェル（64bit） |
| 0300 | win32u・user32: MessageBeep が Windows と同じくサウンド スキームの音を鳴らす（MB_OK と 0xffffffff は「一般の警告音」`.Default`、MB_ICONHAND は `SystemHand`、MB_ICONQUESTION は `SystemQuestion`、MB_ICONEXCLAMATION は `SystemExclamation`、MB_ICONASTERISK は `SystemAsterisk`。音の無いイベントは鳴らさない）。user32 のコールバック（NtUserSoundEvent。WoW64 の変換つき）が winmm の PlaySoundW で鳴らし、失敗したときだけ X のベル。メッセージ ボックスは出たときにアイコンの音を鳴らす。前は X のベルだけで、メッセージ ボックスは鳴らなかった | XP、Windows 7 と Windows 2000 のシェル（ReactOS はスキームが無いのでベルのまま） |
| 0301 | winmm: Windows と同じく、Drivers32 の `midi` と `midi1`〜`midi9` の MIDI ドライバーを読み込み、マッパーより前に自分の番号を持たせる。XP のセッションはここに DirectMusic のシンセのドライバー（`swsynth.dll`、XP の gm.dls）を置き、MIDI がソフト シンセで鳴る（LunaticOS 0207） | すべて（値が無ければ変わらない） |
| 0302 | winmm: `waveOutMessage`・`waveInMessage` の `DRVM_MAPPER_PREFERRED_GET` が、先にデバイスを一覧してから既定のデバイスを答える（Windows はプロセスの最初の呼び出しでも既定のデバイスを返す）。前はプロセスで最初の winmm の呼び出しだと -1（デバイス無し）を返し、Windows 2000 の stobject.dll が続く `mixerGetID` に失敗して、通知領域の音量のアイコンを出さなかった | なし |

### ネットワーク接続（0303〜0328）

XP、ReactOS と Windows 7 の「ネットワーク接続」と TCP/IP の設定を、Linux のインターフェースにつなぐものです。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0303 | iphlpapi: GetAdaptersInfo の DhcpEnabled を、Windows と同じくアダプタの TCP/IP の設定（`Tcpip\Parameters\Interfaces\{GUID}` の `EnableDHCP`）から答える（値が無ければ前と同じく TRUE）。前はいつも TRUE で、ReactOS の TCP/IP の画面がいつも「自動的に取得する」だった | 値のある prefix（ReactOS のシェルの prefix）だけ変わる |
| 0304 | setupapi: ReactOS のシェルのセッションで、ネットワーク アダプタのクラス（すべてのクラス）を数えるとき、Linux の Ethernet と無線のインターフェイスを Windows のクラス インストーラと同じ形のデバイスにする（`Enum\Root\NET`、ドライバのキーの `NetCfgInstanceId`、接続の名前、TCP/IP の設定。設定の補助の `adapters` から）。TCP/IP の設定の変更を待ち、変わったアダプタの設定を NetworkManager のプロファイルに渡す（`ipv4-set`）。前は ReactOS のネットワーク接続が空だった | ReactOS のシェル、設定の補助のあるセッション |
| 0305 | setupapi: `pSetupLoadIndirectString`（`@inf,%str%;既定` は `DriverStore\<言語>\<inf>_loc` の訳から、`@module,-id` はモジュールの文字列から。戻り値とエラーは Windows 7 で測ったとおり）、デバイスのクラスのイメージ リストとアイコン（`IconPath` から）、`SetupDiGetDeviceInfoListClass` などを持つ。Windows 7 のセッションでは 0304 のアダプタのドライバのキーに Windows 7 と同じ値（`ComponentId`、インターフェイスの種類、バインド）を書き、アダプタが変わったらバインド（`Control\Network\Config`）を消して netcfgx.dll に作り直させる。読み直す前に待っている設定を NetworkManager に渡す。前は接続のプロパティにコンポーネントが無く、TCP/IP のプロパティが開かなかった | 新しい関数はすべて、アダプタのキーは ReactOS と Windows 7 のシェル、バインドは Windows 7 のシェル |
| 0306 | setupapi: XP のシェルのセッションでも 0304 のネットワーク アダプタのデバイスを書き、XP の netcfgx.dll が読むドライバのキーの値（`Linkage` の `Export`、上のバインドは TCP/IP だけ。Windows 2000 も同じ）を書く。接続の名前は XP の「ローカル エリア接続」。デバイスの `ConfigFlags` を残し、無効にした接続はプロファイルが有効になるまで無効のまま。設定の補助が一覧を出せなかったときはデバイスを消さない | XP、ReactOS、Windows 7 と Windows 2000 のシェル |
| 0307 | rasdlg: `RasUserGetManualDial`（手動ダイヤルしない。管理者と同じ）、`RasUserEnableManualDial`、`RasUserPrefsDlg` を持つ（Windows 7 のネットワーク接続の netshell.dll が import して、前は開くと止まった） | すべて（新しい関数だけ） |
| 0308 | combase: `InprocServer32` に `LocalServerInProcess` のあるクラスは、ローカル サーバーとして求められたときもプロセスの中に作る（Windows 7 のネットワーク接続はサービスの接続マネージャーを求め、prefix にそのサービスは無い） | その値のあるクラス（Windows 7 の prefix の netman.dll のクラス） |
| 0309 | netman: 接続マネージャーと LAN の接続マネージャーが、ネットワーク アダプタ（0305 の Linux のインターフェイス）の LAN 接続を数え、`INetConnection`（名前、状態、プロパティ）と `INetLanConnection`（デバイスの GUID）、LAN 接続の作成を持つ。netcon.idl にそのインターフェイス。前は netman.dll がクラスを持たず、Windows 7 のネットワーク接続が空だった | netman.dll を使うもの（Windows 7 のネットワーク接続） |
| 0310 | iphlpapi: Windows 7 の tcpipcfg.dll が使う `Internal*` の関数（ストア: 0 保存した設定、1 今の設定、2 両方。Windows 7 で測ったとおり）と `Initialize*Entry`、`ConvertIpv4MaskToLength` を持つ。保存した設定はアダプタのレジストリの TCP/IP の設定で、0305 が NetworkManager に渡す。前は TCP/IP のプロパティが開くと止まった | すべて（新しい関数だけ） |
| 0311 | dnsapi、dhcpcsvc、mswsock: TCP/IP のプロパティが「OK」で呼ぶ `DnsQueryConfigDword`、`DnsSetConfigDword`、`DnsResolverOp`、`DhcpHandlePnPEvent`、`MigrateWinsockConfiguration` が成功を返す（設定そのものはレジストリから 0310 で渡る） | すべて（新しい関数だけ） |
| 0312 | rpcrt4: `RpcMgmtInqServerPrincName(A/W)` が `RPC_S_BINDING_HAS_NO_AUTH` を返す（Windows 7 の接続の「状態」が NLA のサーバーに聞いて、前は止まった） | すべて（新しい関数だけ） |
| 0313 | netman: LAN 接続の「名前の変更」が名前を `Control\Network\{クラス}\{GUID}\Connection` の `Name` に書く（Windows と同じ場所。前は何もしなかった） | netman.dll の LAN 接続 |
| 0314 | rtutils: トレースの API の残り（`TraceDeregister*`、`TracePrintf*`、`TraceVprintfEx*`、`TracePutsEx*`）が成功を返し、rtutils のチャンネルに出す（XP の netshell.dll と 802.1X の DLL が import して、前は読み込めなかった） | すべて（新しい関数だけ） |
| 0315 | mprapi: `MprAdminServerConnect` が `RPC_S_UNKNOWN_IF` を返す（ルーティングとリモート アクセスのサービスが無いときの XP の値。XP で測った）。`MprAdminServerDisconnect`、`MprConfigServerDisconnect`、`MprConfigBufferFree` も持つ（XP の TCP/IP のプロパティが「OK」で呼ぶ） | すべて（新しい関数だけ） |
| 0316 | netman: XP のネットワーク接続のためのグループ ポリシーのクラス（`{BA126AD8-...}`、どの変更も許す）、XP の形の `INetLanConnection` の情報（通知領域のアイコンと接続が限られたときの通知のチェック。接続のキーに残す）、アイコンを出す接続の特性 0x10、接続マネージャーの接続ポイント（`INetConnectionNotifySink` に、状態、アドレス、名前、プロパティの変化を XP で測った順で知らせる。Windows 2000 のシェルではプロパティの変化を `NETCON_PROPERTIES` の形で渡す。リンクは `MediaConnectState` で見る）、「無効にする」「有効にする」（Linux のインターフェイスを設定の補助で切断・接続し、デバイスを無効の印にする） | netman.dll の LAN 接続（XP の形と特性は XP と Windows 2000 のシェルだけ） |
| 0317 | ndis.sys: XP の接続の「状態」が使う `IOCTL_NDIS_RESERVED7`（OID の一覧を受け取り、{OID, 大きさ, 値} を並べて返す。XP で測った形）で、カウンター、リンクの速度、メディアの状態、接続している秒数を返す。どちらの ioctl もインターフェイスの今の値を読む（nsiproxy.sys と同じプロセスなので、要求を保留して別のスレッドで答える） | ndis.sys |
| 0318 | nsiproxy.sys: インターフェイスのリンクの速度を `/sys/class/net/<名前>/speed` から読む（前は Linux では速度が無かった） | Linux |
| 0319 | ndis.sys: インターフェイスごとに NetBIOS over TCP/IP のデバイス（`\Device\NetBT_Tcpip_{GUID}`）を作り、XP の「修復」が送る名前のキャッシュの消去（0x210078）と名前の解放・再登録（0x2100cc）に成功を返す（Wine は NetBIOS の名前を持たないので、することは無い。前はデバイスが無く「NetBT の消去」で止まった） | ndis.sys |
| 0320 | iphlpapi: シェルのセッションで、`FlushIpNetTable` が設定の補助（`settings neigh-flush`）で Linux のインターフェイスの IPv4 の近隣を消す（root の補助を polkit が管理者のパスワードの後に動かす。断られたら `ERROR_ACCESS_DENIED`。前はスタブで、XP の「修復」が「ARP キャッシュの消去」で止まった） | シェルのセッションの `FlushIpNetTable` |
| 0321 | dhcpcsvc: `DhcpAcquireParameters(ByBroadcast)` がリースを取り直す（設定の補助の `device 名前 renew` で NetworkManager のデバイスを接続し直す）、`DhcpStaticRefreshParams` が成功を返す（Linux は DNS に名前を動的に登録しない。前は XP の「修復」がこれらのスタブを呼んでシェルが終わった） | dhcpcsvc.dll |
| 0322 | dhcpcsvc: `DhcpNotifyConfigChange(Ex)` と `DhcpFallbackRefreshParams` が成功を返す（XP の TCP/IP のプロパティが新しいアドレスを適用するときに DHCP に知らせる。アドレスは NetworkManager が自分で取る。前はスタブで、呼び出しが止まり XP が再起動を求めた） | dhcpcsvc.dll |
| 0323 | tcpip.sys: 何もしない TCP/IP のドライバを Tcpip サービス（自動開始、NDIS・nsiproxy と同じ winedevice）として入れる（Wine の TCP/IP はホストのもの。XP の TCP/IP のプロパティは、これが動いていないと新しいアドレスに再起動を求めた） | 全 prefix の Tcpip サービス |
| 0324 | dnsrslvr: DNS Client サービス（Dnscache。自動開始、W32Time などと同じ svchost）。動いて STOP・PARAMCHANGE を受けるだけ（名前はホストが引く。XP の TCP/IP のプロパティは、これが無いと新しいアドレスに再起動を求めた。XP SP3 で DNS Client を止めても再起動は求めないことを確かめた） | 全 prefix の Dnscache サービス |
| 0325 | netprofm: Windows 7 の非公開の Network List Manager（{A47979D2-...}、`_INetworkListManager`。クラス・インターフェイス・メソッド名は Microsoft の公開シンボルから、値は Windows 7 で測った）をプロセス内で持つ。Linux のインターフェイスからネットワークを作り（ゲートウェイの MAC と DNS サフィックスで識別、「ネットワーク」「識別されていないネットワーク」）、Windows と同じく NetworkList のプロファイルに残し、3 秒ごとに見てイベントを送り、変わったら開いているネットワークと共有センターを F5 と同じく更新させる。アイコン（pnidui.dll のベンチなど）とプロパティ バッグも同じ形。公開のネットワークにもプロパティ バッグを付け、`GetNetwork` は失敗時に NULL を返す。ネットワークと共有センターの地図とネットワーク、通知領域のネットワーク アイコンが出る | クラスの登録は Windows 7 のシェルのみ（公開側の修正は全シェル） |
| 0326 | netman: 接続ポイント コンテナ・接続ポイント・列挙子にも `IClientSecurity` を付ける（プロセス内なので何も変えない）。ネットワークのフライアウト（VAN.dll）の RasMM.dll がこれで止まっていた | Windows 7 のシェル（クラスの登録は Windows 7 のみ） |
| 0327 | ndis.sys: Windows 2000 の接続の「状態」が使う `IOCTL_NDIS_QUERY_SELECTED_STATS` に、0317 の `IOCTL_NDIS_RESERVED7` と同じ形（ntddndis.h の `NDIS_STATISTICS_VALUE` を並べたもの）で答える。聞く OID は XP と同じ 14 個（トレースで確かめた）。前は失敗して「状態」のウィンドウが出なかった | なし |
| 0328 | netcfgx: `NetClassInstaller`（すべての要求を SetupAPI の既定の処理に任せる `ERROR_DI_DO_DEFAULT`）と `NetPropPageProvider`（ページを足さない）。Windows 2000 の prefix はネットワークのクラスのインストーラにこの名前を書き（Windows と同じ）、64 ビットのプロセスが Linux のインターフェイスのデバイスのためにそれを呼ぶと、Wine のスタブで止まり、prefix の更新も止まっていた | なし |

### Windows 7 のコントロール パネル（0329〜0376）

Windows 7 のコントロール パネルとそのアプレット（日付と時刻、電源オプション、システム、画面、デバイス マネージャー、地域と言語、フォント、インターネット オプションなど）のためのものです。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0329 | comctl32・win32u: Windows 7 のシェルで、Windows キー（と Ctrl+Esc）が毎回スタートメニューを開き、開いていれば閉じる。タスクバーはスタート ボタンを押した状態にしてフォーカスを渡し、押した状態を「開いている」と見なす。Windows 7 ではボタンがフォーカスを失うと押した状態でなくなる（参照機でフックして確認）が、Wine のボタンは押したままで、次のキーが開いていないメニューを閉じていた（1 回おきに何も起きなかった。master でも同じ）。ボタンは WM_KILLFOCUS で押した状態を解き、開いたメニューが Windows キーを受けたときは前景を移さずにタスク リストを送る（取り込みの確認で直したもの）。どのシェルでも、Windows キーと Ctrl+Esc のタスク リスト（0029）がフォアグラウンドを渡す先を、シェル フックの窓のうち表示されているトップレベル（タスクバー）にする。ReactOS の通知領域（stobject）の隠れた窓 SystemTray_Main が先に登録されていて、それがフォアグラウンドになり、Esc でスタート メニューを閉じた後の Ctrl+Esc がクリックするまでどの窓にも届かなかった。Windows キーを単独で押したとみなすのは、押下から離しまでにデスクトップでほかのキーとボタンの出来事が無いときだけにする（サーバーが数えるデスクトップの keystate_serial を押下と一緒に覚える）。Win+D で別のプロセスの窓がアクティブになると離しはそちらに行き、押下だけが最初のプロセスに残って、後でそこに来た離しが（D を 2 回押してほかのキーの反転ビットが元に戻っていたので）単独の Windows キーに見え、スタート メニューが開いた。XP のスタート メニュー（DV2ControlHost）の中で離した Windows キーは、Windows 7 と同じくフォアグラウンドを取らずにタスク リストを送る。タスクバーにフォアグラウンドを渡すとメニューがまず閉じ、タスクバーがまた開いて、2 回目の Windows キーでメニューが閉じなかった | 外部シェルのセッション（ボタンの押した状態は `WIN4WINE_SHELL=win7`） |
| 0330 | cfgmgr32・combase・kernelbase・ntdll・ole32・rpcrt4・setupapi・winspool: Windows 7 の「デバイスとプリンター」。デバイスの木構造の根（`HTREE\ROOT\0`）と子・兄弟・親、根のプロパティ（コンピューターのコンテナー）、コンテナーの無いデバイスはコンピューターのコンテナー、デバイス ノードの状態、クラスのキーとプロパティ、プロパティ キーの一覧、private namespace（境界記述子）、CoSetProxyBlanket を受け入れる、CoDisconnectContext、CoCancelCall、WinSqmAddToStreamEx、NDR の相関式（FC_EXPR）、プリンターの変更通知の中身（全件の読み直し）、プリント サーバーのハンドルにサーバーの値（Architecture など）。参照機で根とデバイスのプロパティを確かめた（取り込みの確認で直したもの） | なし |
| 0331 | user32: `CalculatePopupWindowPosition` を Windows 7 で測った規則（作業領域、揃えた辺を保つ寄せ方、除外矩形の避け方、`TPM_WORKAREA`、不正なフラグ）にする。Windows 7 の音量フライアウトがタスクバーに重なっていた。テストつき（測った 1260 通りすべて一致） | すべて |
| 0332 | win32u, user32, server: Windows 7 のシェルでは、ダイアログ マネージャーが `WM_INITDIALOG` の後に最上位のダイアログへ `UIS_INITIALIZE` を送り、`DefWindowProc` は最後の入力がキーかマウスかでキーボードの手がかり（フォーカス枠、アクセス キーの下線）を出すか隠すかを決める。サーバーは最後の入力の種類を覚える | Windows 7 のシェル（サーバーの欄はすべて） |
| 0333 | comctl32: Windows 7 のシェルでは、トラックバーのフォーカス枠を `UISF_HIDEFOCUS` に従わせる（マウスで開いた音量フライアウトに点線の枠が出ていた） | Windows 7 のシェル |
| 0334 | kernelbase・kernel32: Windows 7 の「日付と時刻」（timedate.cpl）が使う暦の関数（`ConvertSystemTimeToCalDateTime`、`ConvertCalDateTimeToSystemTime`、`UpdateCalendarDayOfWeek`、`GetCalendarDateFormat(Ex)`、`IsTimeZoneRedirectionEnabled`）と、月のカレンダー（時計のフライアウト）が使う Vista の暦の関数（AdjustCalendarDate、GetCalendarDaysInMonth、GetCalendarWeekNumber など 9 個）。戻り値・引数の順・範囲・エラーは Windows 7 で測ったとおり。GetCalendarDateFormatEx と UpdateCalendarDayOfWeek は 1 年から。ja-JP の日付の書式（長い日付に曜日なし、短い日付 `yyyy/MM/dd`）、省略した月の名前（「1」）、元号の列挙と省略形を Windows 7 と同じにし、GetDateFormat の `gg` で元号が二度出ないようにする。無いと timedate.cpl が読み込めず、フライアウトにカレンダーが無かった。テスト付き | すべての prefix（書式は ja-JP） |
| 0335 | wkscli・logoncli: Windows 7 が netapi32 から分けた DLL を、netapi32 への転送で足す（samcli、srvcli と同じ）。Windows 7 の「日付と時刻」が遅延読み込みする `NetGetJoinInformation` と `DsGetDcNameW` が失敗していた | すべての prefix |
| 0336 | ntdll: Windows 7 のシェルでは、自分のマニフェストを持たない DLL が、読み込まれたときに有効なアクティベーション コンテキストを持つ（Windows 7 で測った動き）。「日付と時刻」のリンク（Common Controls 6 の SysLink）が作れなかった | Windows 7 のシェル |
| 0337 | comctl32: Windows 7 のシェルでは、プロパティ シートの各ページを、そのページ自身のテンプレートのフォント（Common Controls 6 は `DS_SETFONT`、5 は `DS_SHELLFONT`）の単位で大きさを決める（Windows 7 で測った規則）。シートより大きなフォントのページが切れていた | Windows 7 のシェル |
| 0338 | shell32: Windows 7 のシェルでは、`Control_RunDLL` がアプレットに送るメッセージの順を Windows 7 と同じにする（パラメータがあるときだけ `CPL_STARTWPARMSW`、0 なら `CPL_STARTWPARMSA`、どちらも開かなければ `CPL_DBLCLK`） | Windows 7 のシェル |
| 0339 | shcore・shlwapi: Windows 7 の shlwapi の序数 630（`SHRegGetBoolValueFromHKCUHKLM`。HKCU に値があればそれだけで決め、なければ HKLM、なければ既定値。"1"/"yes"/"true" と "0"/"no"/"false"）と 631（`SHRegSetValue`）を、Windows 7 で測った動きどおりに足す。「日付と時刻」が 630 で「インターネット時刻」タブを足すかを決めていて、別の関数につながってタブが出なかった | すべての prefix |
| 0340 | win32u, uxtheme: Windows 7 のシェルでは、ビジュアル スタイルが有効な間、Vista 以降向けのプログラム（サブシステムの版 6 以上）のキャプションのある最上位ウィンドウ（ダイアログ、メッセージ ボックス）の枠を、WS_THICKFRAME がなくてもサイズ変更枠の太さ（パディングを含めて 8 ピクセル、上は 30）にする。古いプログラムとクラシックでは、ダイアログの枠（3 ピクセル）のまま。Windows 7 で各スタイルの窓の外形・クライアント・AdjustWindowRectEx を、6.1 と 4.0 でリンクしたプローブで測ったとおり。広がった枠はサイズ変更しない（HTBORDER） | Windows 7 のシェル |
| 0341 | user32, uxtheme, win32u: Windows 7 のシェルでは、DefWindowProc が `WM_GETTITLEBARINFOEX` に答える。Windows 7 ベーシックではボタンの描いた位置（31x17）と状態（表示 0x8、無効 0x1、なし 0x8000）、タイトル バーはアイコンの右からでキャプションより 1 ピクセル低い。クラシックでは `GetTitleBarInfo` のタイトル バーと状態に、ボタンごとの SM_CXSIZE の枠を 1 ピクセル広げたもの。`GetTitleBarInfo` はシステム メニューが無いとき枠から始める。前は答えず（全部 0）。Windows 7 の実機と同じ（`tests/title-bar-info.c`） | Windows 7 のシェル |
| 0342 | uxtheme, win32u: XP と Windows 7 のシェルでスタイルが有効な間、枠の当たり判定を実機に合わせる。大きさを変えられる窓のキャプションでは、XP はスタイルの「サイズ変更の型紙」（CAPTIONSIZINGTEMPLATE。Luna は角の丸みに沿う）が掛かるところで、Windows 7 はツール ウィンドウは型紙、ほかの窓は型紙の余白の外で大きさを変え、隅かどうかは余白で決める。キャプションの下の左右の枠には隅が無く、下の枠の隅は 18 と 17 px。固定枠はキャプションの横の枠もキャプション。WS_BORDER の無い太い枠の隅は実際の枠の太さから数える。`GetTitleBarInfo` のタイトル バーは、アイコンを描くとき（WS_SYSMENU があり WS_EX_DLGMODALFRAME でない）だけキャプションの高さ −1 ずらす。前はクラシックの判定で、隅が左右の枠を 29 px 下まで、キャプションの最下行のアイコンの横が HTNOWHERE。XP と Windows 7 の実機の当たり判定の地図と 1 行ずつ同じ（`tests/frame-hit-test.c`） | XP と Windows 7 のシェル |
| 0343 | shell32: Windows 7 のシェルでは、コントロール パネルのアプレットを、アプレットのアイコンを持つ隠れた「RunDLL」ウィンドウの持ち物にし、#32770 の小さいアイコンにアプレットのアイコンを入れ（キャプションに出る）、その下の最上位ウィンドウに WS_EX_APPWINDOW を付ける（タスク バーに出る）。Windows 7 の「日付と時刻」を測ったとおり | Windows 7 のシェル |
| 0344 | powrprof: Windows 7 の電源オプションが使う電源プランの関数（`PowerEnumerate`、`PowerReadACValueIndex` などの読み書き、`PowerGetActiveScheme`・`PowerSetActiveScheme`、名前・説明・単位・範囲・選択肢、`PowerRestoreIndividualDefaultPowerScheme`）。値は Windows 7 と同じくレジストリの `Control\Power`（`PowerSettings` の既定値と `User\PowerSchemes` のプランの値）で、名前と単位は利用者の powrprof.dll.mui から読む。`PowerReadACValue`・`PowerReadDCValue` は、プランの番号が選ぶ「取りうる値」の `SettingValue` をその型で返す（プランのパーソナリティは既定のプランの GUID の REG_BINARY。電源オプションのページの「お気に入りのプラン」）。初めて変えるプランは先に `User\Default\PowerSchemes` に写し、「既定のプランの復元」はそこから戻す。前はほとんどがスタブで、詳細設定は空だった | すべて（Windows 7 の prefix だけがデータを持つ） |
| 0345 | shell32: Windows 7 のセッションで、引数の無い「電源オプション」（`control powercfg.cpl`）は、powercpl.dll のページが登録されていればコントロール パネルの窓のページを開き、無ければ `powercfg.cpl,,3`（詳細設定）として開く。前は Windows 7 のコントロール パネルの窓のページを開こうとして何も出なかった | Windows 7 のセッション |
| 0346 | netjoin: Windows 7 の netid.dll（システムのプロパティの「コンピューター名」タブ）が import する netjoin.dll と `NetpDomainJoinLicensingCheck`。Windows 7 Professional で測ったとおり、引数に関わらず 0 を返し、何も書かない。前は netjoin.dll が無く、タブが出なかった | すべて |
| 0347 | netapi32: `NetpwNameValidate`。名前の種類（1〜13）ごとの使えない文字、長さの上限、空の名前、点と空白だけの名前、フラグを Windows 7 で測ったとおりに判定する（正しければ 0、正しくなければ `ERROR_INVALID_NAME`、知らない種類やフラグは `ERROR_INVALID_PARAMETER`）。前はスタブで、Windows 7 の「コンピューター名/ドメイン名の変更」の OK で落ちていた | すべて |
| 0348 | ntdll: Windows 7 のセッションで、Windows 7 自身のプログラム（Wine のものでない .exe で、Windows のディレクトリ、`C:\w7`、Program Files の Windows NT と Microsoft Games にあるもの）も Windows 7 の Common Controls 6 を使う。システムのプロパティ（`SystemProperties*.exe`）のシートとページ（自分のマニフェストを持つ netid.dll が作るページ）を同じ Common Controls にし、prefix に入れた電卓、ペイント、WordPad、ゲームが動く。前はシートが Wine の、ページが Windows 7 の Common Controls で、Wine の PropertySheetW がページを写そうとして落ちていた。電卓は Wine の comctl32 に無い序数 392 を呼んで終わっていた | Windows 7 のセッション |
| 0349 | ntdll: comctl32 を builtin で読むプログラム（Windows 7 のセッションの Wine のプログラム。control.exe など）は、Windows 7 の DLL が Common Controls 6 を求めても Wine の Common Controls 6 のままにする（前は 0127 が Windows 7 のものに向けて Wine の版 5 が読まれ、Edit が無くてマウスの「ハードウェア」タブが空だった） | Windows 7 のシェル |
| 0350 | user32: Windows 7 のセッションで、`LoadImage` が 32bit のビットマップを大きさを変えて読むとき、`HALFTONE` でなく画素を繰り返して縮め、アルファを残す（Windows 7 で測ったとおり）。前はアルファが消え、Windows 7 のコントロール パネルの窓（shell32 の DirectUI）の絵が透明になって窓が空だった | Windows 7 のセッション |
| 0351 | slc: `SLIsWindowsGenuineLocal` と、`SLGetSLIDList`・`SLGetPKeyInformation`・`SLGetProductSkuInformation`（Wine のほかのライセンスの問い合わせと同じく `SL_E_RIGHT_NOT_GRANTED`）、`SLRegisterEvent`・`SLUnregisterEvent`（成功）。型は SDK の文書のとおり。Windows 7 の「システム」のページ（systemcpl.dll）が import する。前は無いか例外を出すスタブで、ページの窓が落ちていた | すべて |
| 0352 | control: Windows 7 のセッションで、`control system`（スタート メニューの「コンピューター」の「プロパティ」が起動する）が、Windows 7 の systemcpl.dll があれば Windows 7 と同じく「システム」のページ（`shell:::{BB06C0E4-D293-4f75-8A90-CB05B6477EEE}`）を explorer.exe で開く。前は `Control_RunDLL` に渡して何も開かなかった | Windows 7 のセッション |
| 0353 | rundll32: Windows 7 と ReactOS のセッションで、Wine の shell32 に無い入口（`Options_RunDLL`。コントロール パネルの「フォルダー オプション」、Windows 7 の「タスク バーと [スタート] メニュー」）を求められたら、同じコマンド ラインを、prefix が置く Wine の rundll32 の複製（シェル自身の DLL を使う名前）で動かし直す。Windows 7 は `C:\w7\w7-rundll32.exe`（64 ビット、`w4w win7 stage`）、ReactOS は `C:\ros\ros-rundll32.exe`（32 ビット、`w4w reactos stage`）。前は「入口が見つからない」で何も開かなかった。Wine の環境変数では、子プロセスが Windows 側の環境を Unix の環境に持たないので切り替えられない。Windows 2000 のセッションでは、shell32 の入口をすべて `C:\win2k\win2k-rundll32.exe`（32 ビット、`win2k.py`）で動かす（XP の rundll32 が XP の shell32 を使うのと同じ。Windows 2000 の「システム」は Wine の shell32 では落ちた） | Windows 7、ReactOS と Windows 2000 のセッション |
| 0354 | shell32: Windows 7 のセッションで、コントロール パネルの項目の `"file.cpl",名前` の名前は applet を選ぶだけで、applet に引数として渡さない（「詳細な電源オプション」が名前を引数として受け取り、Windows 7 のコントロール パネルの窓のページを開こうとして何も開かなかった。引数なしなので 0345 の詳細設定が開く） | Windows 7 のシェル |
| 0355 | setupapi: `pSetupIsBiDiLocalizedSystem(Ex)`（右から左に読む言語か）を持ち、FALSE を返す（Windows 7 のマウスとキーボードの「ハードウェア」タブの devmgr.dll が import して、前は起動で止まった） | すべて（新しい関数だけ） |
| 0356 | comctl32: Windows 7 のセッションで、`LVS_EX_DOUBLEBUFFER` のリスト ビューは消去が無くても描くときに背景を塗る（前は窓の前の中身を重ね、サウンドのレベル メーターが濃い色になった） | Windows 7 のシェル |
| 0357 | win32u, shell32: Windows 7 のセッションのコントロール パネルの項目（日付と時刻、マウスなど）を、実機と同じく既定の位置（39px 右・25px 下ずつずれ、作業領域の 1/4 を越えると戻る）に開く。前は画面の左上に開いた | Windows 7 のシェル |
| 0358 | setupapi, cfgmgr32, newdev, advapi32, shell32: マウスとキーボードの「ハードウェア」タブに Linux のマウスとキーボードを、Windows 7 で測ったハードウェア ID とプロパティのデバイスとして出す（シェルの msmouse.inf・keyboard.inf・input.inf と照らす）。デバイス マネージャーのページが使う関数（クラスとデバイスのプロパティ、ハードウェア プロファイル、クラス インストールのパラメーター、`SetupDiLoadDeviceIcon` など）を持つ。前は一覧が空で、プロパティは未実装の関数で止まった | デバイスは XP・ReactOS・Windows 7・Windows 2000 のシェル。関数はすべて |
| 0359 | user32, uxtheme, comctl32: Windows 7 では、親が WM_ERASEBKGND と WM_PRINTCLIENT の両方を DefWindowProc に任せたときだけ `DrawThemeParentBackground` が S_FALSE を返し、テーマ付きのチェック ボックスとラジオ ボタンはそのときだけ WM_CTLCOLORSTATIC のブラシで塗る（Windows 7 で測った）。前はいつも塗り、電源オプションのプランの行に灰色の帯が出た。DefWindowProc から uxtheme への新しいフックで判定する | Windows 7 のシェル |
| 0360 | shell32: Windows 7 では `Control_RunDLL` の「file.cpl,アプレット,パラメーター」を位置で読む（`desk.cpl,Advanced,@Advanced` の 3 番目は @ で始まってもアプレットに渡す。Windows 7 で測った）。前は @ をアプレット番号と読み、画面の解像度ページが開いていた | Windows 7 のシェル |
| 0361 | shell32: Windows 7 の themeui が使う「Display Control Panel HTML Extensions」クラス（{3FC0B520-...}、IBasePropPage と IObjectWithSite。メソッドの順は公開シンボルから）を追加。ページは出さない。前はクラスがなく、ウィンドウの色とデザインが開かなかった | Windows 7 のシェル |
| 0362 | shell32: Windows 7 では Open Control Panel オブジェクト（{06622D85-...}、`IOpenControlPanel`。SDK に記載あり）を持ち、名前（System.ApplicationName）の項目を「すべてのコントロール パネル項目」の下にシェルの窓で開く（desk.cpl の `,,2` → 個人設定）。`Control_RunDLL` は引数なしと 3・4 の desk.cpl をディスプレイの「画面の解像度」にする（Windows 7 で測った。desk.cpl そのものはウィンドウの色とデザインを開く） | Windows 7 のシェル |
| 0363 | control: Windows 7 のシェルでは `control /name 名前 [/page ページ]` を Open Control Panel オブジェクト（0362）で開く（Windows の記載どおり）。フライアウトの「ネットワークと共有センターを開く」が使う | Windows 7 のシェル |
| 0364 | kernelbase: Windows 7 の「地域と言語」（intl.cpl）が kernel32 に求める関数。ポリシーの確認（NlsCheckPolicy は `Software\Policies\Microsoft\Control Panel\International` の値を HKCU、HKLM の順に読む）、変更の通知（何もせず成功）、言語の属性（GetUILanguageInfo/RtlGetUILanguageInfo） | すべてのプログラム |
| 0365 | shcore, shlwapi: `SHCreateThreadWithHandle`（shlwapi の序数 615。記載あり）。`SHCreateThread` と同じで、作ったスレッドのハンドルを呼び出し元に渡す。Windows 7 の「ウィンドウの色とデザイン」（themeui）は、寸法・フォント・アイコンの間隔・フラットなメニューをこれで作ったスレッドから `SystemParametersInfoW` で設定する（参照機で themeui のインポートの記録で確かめた）。前は序数が無く、「適用」は「お待ちください」を出してレジストリの配色だけを書き、寸法が変わらなかった | すべてのプログラム |
| 0366 | dwmapi: 64bit の DwmpRestartComposition（序数 103）と DwmpSetAssessmentUsage（序数 120）を S_OK に（デスクトップ ウィンドウ マネージャーが無いので、することはない。引数は読まない）。Windows 7 の個人設定がテーマを当てるときに呼び、stub で閉じていた | 64bit のプログラム（Windows 7 の themeui.dll） |
| 0367 | shell32: Windows 7 の `IOpenControlPanel::Open`（0362）で、クラスに `Shell\Open\Command` のある項目（サウンド、マウス、キーボード、地域と言語、日付と時刻）はそのコマンドを、ページがあれば後ろに「 ,ページ」を付けて動かす（参照機の Windows 7 で調べた動き）。前はどれもコントロール パネルの窓で開き、個人設定の「サウンド」と「マウス ポインターの変更」が警告の印の窓になっていた | Windows 7 のシェル |
| 0368 | shell32: Windows 7 の「デスクトップ アイコンの設定」（個人設定の「デスクトップ アイコンの変更」。desk.cpl が 0361 のオブジェクトに `IShellPropSheetExt` を求めて足すページ）。テンプレートと文字列は Windows 7 の shell32.dll.mui から。表示の切り替え（`HideDesktopIcons\NewStartPanel` と `ClassicStartMenu`）、アイコンの変更と既定値に戻す（HKCU の `Explorer\CLSID\{CLSID}\DefaultIcon`、ごみ箱は Full・Empty）、テーマによる変更の許可を参照機と同じ値で書き、デスクトップを F5 で更新する | Windows 7 のシェル |
| 0369 | shell32: Windows 7 のシェルの `PickIconDlg`（記載あり）で、Windows 7 の「アイコンの変更」（shell32.dll.mui のダイアログ 1060）を出す。ファイルのアイコンの一覧（今のものを選ぶ。負の番号はリソースの ID）、参照（フィルターは文字列 9020）、アイコンの無いファイルの知らせ（8721）。「既定値に戻す」は出さない（参照機の「デスクトップ アイコンの設定」から開いたときと同じ）。前は stub で何も出なかった | Windows 7 のシェル（ほかは stub のまま） |
| 0370 | win32u, uxtheme: Windows 7 のシェルでは、ウィンドウの寸法を Windows 7 と同じ形で返す。サブシステムの版が 6 以上のプログラムには `SPI_GETNONCLIENTMETRICS` の全体の構造体で枠とパディングの枠を分けて（Windows 7 ベーシックで 1 と 4）、古いプログラムには合計を枠に（参照機で 6.1 と 5.2 のプローブで確かめた）。`SPI_SET*` で設定したフォントは、名前の後ろのバイトも含めてそのまま返す。個人設定はテーマの設定する値とこれらをバイトごとに比べ、Windows 7 ベーシックとハイ コントラストのテーマが、当てた直後に開き直すと（再ログインの後も）「未保存のテーマ」になっていた。uxtheme の保存した寸法の戻しは両方の形を受ける。`GetSystemMetrics` も同じく、6 以上のプログラムには SM_CXFRAME をパディングを除いて（ベーシックで 4）、SM_CXPADDEDBORDER をパディング（4）で返す（古いプログラムは 8 と 0。枠の太さはどちらも 8 のまま）。前はすべてのプログラムに 8 と 0。実機と同じ（`tests/frame-metrics.c`） | Windows 7 のシェル |
| 0371 | comctl32: Windows 7 のシェルでは、コモン コントロール 6 のプロパティ シートのコールバックに、押したボタンを `PSCB_BUTTONPRESSED`（3。記載あり）で知らせる。OK と適用は表のページが `PSN_KILLACTIVE` を受け入れた後、`PSN_APPLY` の前、キャンセルのボタンは `PSN_QUERYCANCEL` の後、`PSN_RESET` の前（参照機でメッセージのフックと `tests/sheet-button-pressed.c` で確かめた順）。Windows 7 の「スクリーン セーバーの設定」はここで設定を書き、前は OK と適用を押しても何も保存されなかった。prsht.h に `PSCB_BUTTONPRESSED` を足す | Windows 7 のシェル |
| 0372 | user32, win32u: Windows 7 のシェルでは、「ウィンドウの色とデザイン」のプレビューを Windows 7 と同じに描く。`DrawMenuBarTemp` はプログラムから呼ばれると毎回項目を並べ直し、クラシックのメニュー バーをメニュー バーの色で描き、渡された四角を書き換えない（Wine の非クライアント領域の描画は前のまま）。`DrawCaptionTempW` は窓もアイコンも無いときアイコンを描かず、場所も空けない。`LoadImageW` はシステムのアイコンとカーソルを `LR_SHARED` 無しでは読まない（記載あり。エラー 1813）。どれも参照機で `tests/preview-temp.c` で確かめた。前はタイトル バーを高くするとメニュー バーがアクティブな窓のタイトル バーに重なり、メニューはテーマの灰色の項目で、タイトル バーに既定のアイコンが出ていた | Windows 7 のシェル |
| 0373 | win32u: Windows 7 のシェルでは、`SPI_SETNONCLIENTMETRICS` で寸法が変わると、開いているすべての窓（ほかのプロセスのものも）の枠を合わせ直す。位置とクライアント領域の大きさはそのままで、窓が大きさを変える（参照機の Windows 7 と同じ。`SPIF_SENDCHANGE` が無くても、`WM_SETTINGCHANGE` を DefWindowProc に渡さない窓も。`tests/ncm-frames.c`）。窓のスレッドは `WM_WINE_NCMETRICS` を受けて、覚えている寸法とメニューのフォントを読み直す。前は開いていた窓が前の枠のままで、起動し直すまで変わらなかった。小さいアイコン（`SM_CXSMICON`）は、XP と違って Windows 7 ではメニューのボタンが大きくなっても 16 のまま（参照機で確かめた）で、Windows 7 のシェルでは XP の決め方を使わない | Windows 7 のシェル |
| 0374 | win32u: Windows 7 と Windows 2000 のシェルでは、`SetSysColors` で変わったシステムの色を、ほかのプロセスも読み直す（すべてのトップレベルの窓のスレッドが `WM_WINE_SYSCOLORS` で読み直してから `WM_SYSCOLORCHANGE` を受ける。変わった色のブラシとペンは消さずに新しくする）。個人設定はテーマの色を別のプロセス（explorer /factory）から設定し、前は Windows クラシックにしてもデスクトップがログオン時の色（Windows 7 のテーマの黒）のまま、ログオンし直すまで変わらなかった | Windows 7、XP、ReactOS、Windows 2000 のシェル |
| 0375 | win32u, winex11: Windows 7 のシェルでは、ほかのプロセスの窓に入れた子の窓（スクリーン セーバーの設定のプレビューで、`/p` で起動したスクリーン セーバーの窓）が描いたものを画面に出し、親が描き直しても残す。子の窓は親のトップレベルの X の窓に直接描くので、その DC を放すときにドライバーの描画を送り出し（`X11DRV_ReleaseDC`。0039 から GC を作るときには送らない）、子のプロセスは `WM_WINE_SURFACEREGION` でトップレベルに知らせて、トップレベルはそれからほかのプロセスの子の窓の場所を自分のサーフェスのクリップから除く（ピクセル形式のある子と同じ）。参照機では `WS_CLIPCHILDREN` の親が WM_PAINT でも GetDC でも子を塗りつぶさない（`tests/foreign-child.c`）。前は「ブランク」（1 度だけ黒く塗る）のプレビューに、ダイアログがプレビューの窓に描くデスクトップの絵が出ていた | Windows 7 と Windows 2000 のシェル |
| 0376 | user32, win32u: Windows 7 のシェルでは、システムのカーソル（`LoadCursor(NULL, IDC_ARROW)` など）を `HKCU\Control Panel\Cursors` の配色のファイル（.cur と .ani）から読む（プロセスごとに 1 回）。Aero のファイルと空の値は今までどおり user32 のカーソル（セッションの X のカーソルのテーマ）。「マウスのプロパティ」やテーマで選んだ配色が保存されるだけで出ていなかった。配色が変わると起動中のプログラムにもすぐ反映する: `SPI_SETCURSORS` を成功にして、フラグによらず `WM_SETTINGCHANGE`（SPI_SETCURSORS）を送る（マウスのダイアログは `SPIF_SENDCHANGE` だけを渡す）。user32 はプロセスの共有のシステム カーソルを配色のファイルでも自前のものでも 1 つのハンドルで持ち、通知を受けると値の変わったカーソルを読み、新しい絵をそのハンドルに入れ替える（`NtUserCallTwoParam_ReplaceCursor`。ドライバーは X のカーソルを作り直す）。参照機と同じく `LoadCursor(NULL, IDC_ARROW)` は前と同じハンドルで新しい絵になる（アニメーションのカーソルも。`tests/scheme-cursors.c`）。 | Windows 7、XP、ReactOS、Windows 2000 のシェル |

### Windows 7 のユーザー アカウント（0377〜0385）

Windows 7 の「ユーザー アカウント」とユーザーの切り替えを、Linux のアカウントにつなぐものです。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0377 | ntdll, wineboot, winsta: Windows 7 のスタート メニューの「ユーザーの切り替え」。ワークステーションの版に VER_SUITE_SINGLEUSERTS、共有データに VER_SUITE_TERMINAL とコンソールのセッション 1 を持たせ（実機で測った値）、`WinStationDisconnect` で画面をロックしてログオン画面に切り替える | Windows 7 のシェル（`WinStationDisconnect` は外部シェルのセッション） |
| 0378 | netapi32: Windows 7 のシェルでは、`NetQueryDisplayInformation` のレベル 1（名前順）をアカウント プロバイダー（0264）から返し、`NetUserChangePassword` は古いパスワードをプロバイダーの `AccountProviderLogonUser`（セッションの利用者の PAM）で確かめてレベル 1003 で新しいものにする。`NetUserModalsGet` のレベル 0 は Windows の既定（最小の長さ 0、最長 42 日、履歴なし）を返す。Windows 7 の「ユーザー アカウント」の「別のアカウントの管理」とパスワードの変更が使う | 一覧とパスワードの変更は Windows 7 のシェル（プロバイダーがあるとき）、レベル 0 はすべてのプログラム |
| 0379 | advapi32: Windows 7 のシェルでは、ローカルのアカウントの `LogonUserW` をアカウント プロバイダーで確かめる（空のパスワードは `ERROR_ACCOUNT_RESTRICTION`、違えば `ERROR_LOGON_FAILURE`）。「ユーザー アカウント」は空のパスワードを試して、パスワードがあるかを見る。前はスタブで常に成功し、どのアカウントもパスワードなしと出た | Windows 7 のシェル（プロバイダーがあるとき） |
| 0380 | ole32: Windows 7 のシェルでは、昇格のモニカー「Elevation:Administrator!new:{CLSID}」（CoCreateInstanceAsAdmin、記載あり）でクラスをプロセス内に作る。シェル以外のプロセスは、マニフェストで昇格を求めたプログラムと同じくローダーの方法でトークンを昇格したものにする（「ユーザー アカウント制御の設定」がそれを確かめる）。管理者のパスワードは Linux 側（polkit）が聞く。前は MK_E_SYNTAX で、盾の付いたリンクが何もしなかった | Windows 7 のシェル |
| 0381 | samlib: Windows 7 のシェルでプロバイダーがあるとき、shacct.dll が使う SAM（接続、ドメイン、名前と RID の対応、クラス 21・28・29 の問い合わせとクラス 28 の設定。構造体は phnt の ntsam.h）を、LookupAccountName/Sid と NetUserGetInfo の上に持つ。パスワードのヒントと画像は `HKLM\Software\win4wine\SAM\<RID>` に置く。使わない関数は中止せず STATUS_NOT_IMPLEMENTED | Windows 7 のシェル（プロバイダーがあるとき） |
| 0382 | userenv: Windows 7 のシェルでは `DeleteProfileW` を成功にする（ホームは消さない。アカウントの削除もホームを残す）。「ユーザー アカウント」はアカウントの前にプロファイルを消し、失敗するとそこで止まっていた | Windows 7 のシェル |
| 0383 | winsta: Windows 7 のシェルでは、セッションの利用者の「Console」のセッション 1 つを `WinStationEnumerateW` と `WinStationQueryInformationW`（WinStationInformation。構造体は phnt の winsta.h）で返す。`WinStationFreeMemory` を実装。「ユーザー アカウント」がアカウントの削除の前にログオン中かを見る | セッションは Windows 7 のシェル、FreeMemory はすべてのプログラム |
| 0384 | winbio: 生体認証の装置の無いコンピューター（装置・プロバイダーは 0 個、セッションは WINBIO_E_INVALID_UNIT、資格情報は無し）。「ユーザー アカウント」がアカウントの削除の前に指紋の資格情報を消そうとして、スタブでシェルが落ちていた | すべてのプログラム |
| 0385 | vaultcli: 資格情報コンテナーのサービスの無いクライアント（コンテナーは見つからない、ERROR_NOT_FOUND）。Windows 7 の vaultcli.dll はサービスが無いと落ち、「資格情報マネージャー」を開くとシェルが終わっていた | すべてのプログラム |

### Windows 2000 のシェル（0386〜0397）

Windows 2000 の explorer とその DLL（yuyukkuri さんの PR #14 から引き継いだもの）のためのものです。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0386 | user32: Windows 2000 のシェルでは、システムのアイコンを Windows 2000 の user32.dll（データとして `C:\win2k\res\user32-win2k.dll`）から読み、モジュール無しの番号 100〜105 もそのアイコンにする（explorer はスタート ボタンの旗を `LoadImageW(NULL, 105)` で読む） | Windows 2000 のシェル |
| 0387 | shell32: Windows 2000 のシェルでは、`_SHRegisterFolders` が既定の英語のパスでなく登録されたフォルダを作る。日本語の prefix で空の「Programs」がスタート メニューの項目として出ていた | Windows 2000 のシェル |
| 0388 | shell32, wineboot: Windows 2000 のシェルでは、Windows 2000 のプロファイルの配置にする。`%ALLUSERSPROFILE%`・`%PUBLIC%`・`%ProgramData%` は Documents and Settings\All Users、User Shell Folders に無いフォルダ（管理ツール）は Shell Folders から読み、セッションの環境は ALLUSERSPROFILE と HOMEPATH `\` を持ち LOCALAPPDATA を持たない。スタート メニューに All Users の項目と管理ツールが出る | Windows 2000 のシェル |
| 0389 | win32u: Windows 2000 のシェルでは、`EnumDisplaySettingsExW` の一覧のモードに深さ・大きさ・表示のフラグ・リフレッシュ レート（不明なら 1）だけを持たせる。Windows 2000 の「画面のプロパティ」の「設定」がこれで開く | Windows 2000 のシェル |
| 0390 | kernelbase: Windows 2000 のシェルでは、`ProcessIdToSessionId` がコンソールのセッション（Wine では 1）を 0 と答える（Vista より前はコンソールが 0）。Windows 2000 の「電源オプション」は CPL_INIT でセッション 0 でなければ止まり、コントロール パネルに出なかった。これで電源設定を一覧し、0287 の powrprof で保存し、セッションが XP と同じく Linux のモニターの電源とスタンバイに反映する（原因は PR #14 が見つけたもの） | Windows 2000 のシェル |
| 0391 | win32u, user32: SetSysColorsTemp の色（0016）を win32u にも渡し、そのプロセスで win32u が描くもの（DrawCaptionTemp、DrawEdge など）も、戻されるまでその色と、その色のブラシとペンで描く（Windows と同じ）。Windows 2000 の「画面のプロパティ」の「デザイン」の見本のタイトル バーが、選んだ配色でなく使用中の色のままだった | SetSysColorsTemp を呼ぶプログラム（画面のプロパティ） |
| 0392 | setupapi: Windows 2000 のシェルでは、Linux のインターフェイスの接続の名前を Windows 2000 の netshell.dll の「ローカル エリア接続」（文字列 16022。無線も同じ）にし、Windows と同じく 2 つ目から番号を付ける。XP と Windows 7 の文字列（1811、1813）は Windows 2000 の netshell.dll に無く、英語の名前になっていた | Windows 2000 のシェル |
| 0393 | ntdll: Windows 2000 のシェルでは、w2k-explorer.exe が色深度を指定せずに作るイメージ リスト（`ImageList_Create`）を 24 ビットにする。Windows 2000 の comctl32 では 4 ビットになり、今の Linux のプログラムの通知領域のアイコン（入力メソッドのキーボードなど）が黒い四角になっていた。yuyukkuri さんの PR #14 から | Windows 2000 のシェル |
| 0394 | win32u: Windows 2000 のシェルでは、メニュー バーの項目をバーの上端から並べ（余りの 1 行は下。XP と同じ）、バーの文字を DT_VCENTER より 1 ピクセル上に描く。yuyukkuri さんの PR #14（Windows 2000 で測った） | Windows 2000 のシェル |
| 0395 | win32u: Win4WineIcon・Win4WineIconSm の窓のプロパティで、窓のアイコン（WM_SETICON）を所有者がサーバーに置き、別のプロセスの窓の題名の描画（DrawCaptionTemp の DC_ICON）がそれを使う。Windows 2000 のタスク バーは各ボタンを DrawCaptionTemp（DC_NOSENDMSG）で描き、WM_GETICON を送らないので、WM_SETICON だけでアイコンを付ける Linux のアプリ（プロキシの窓）のボタンが Windows のロゴになっていた。描くアイコンは 0028 の他のプロセスのアイコン。トップレベルの窓のアイコンが変わると、Windows と同じく RegisterShellHookWindow の窓（0026）に HSHELL_REDRAW を送り、ボタンが描き直される（表示の後で WM_SETICON する Wine のプログラム） | 外部シェルのセッション |
| 0396 | comctl32: Windows 2000 のスタート ボタン（Win4WineStartButton）のビットマップを XP クラシックより 2 ピクセル右に描き、枠の内側で切る。押したときはビットマップを 1 ピクセル右下に動かし、フォーカスの四角形を縁から 3 ピクセル内側に描く（実機と同じ） | Windows 2000 のシェル |
| 0397 | setupapi: Windows 2000 と XP の「画面のプロパティ」のフォント サイズ（font.inf）が、Windows と同じく聞く。キューのファイルがすべてあれば、`SetupScanFileQueue` が `SPQ_SCAN_INFORM_USER` でシェルの setupapi.dll のメッセージ（0xEA68）で今のファイルを使うか聞く。既定のコールバックは、元にファイルが無いと `SetupPromptForDisk` で聞く（持ち主が隠れていれば飛ばす。wineboot は rundll32 の隠れた窓で wine.inf を入れる）。前は同じフォルダを答え続け、フォントが無いと「画面のプロパティ」が固まっていた | Windows 2000 と XP のセッション（スキャンの確認はシェルの setupapi.dll を名指す prefix） |
| 0398 | user32: XP Professional x64 の 32bit の comctl32（6.0.3790。Server 2003 と同じ）を横に置いたプロセスで、コモン コントロールのクラスをその comctl32 の `RegisterClassNameW` で登録させる（Windows の user32 と同じ）。XP SP3 の comctl32 は全部のクラスを自分で登録するので 0155 は何も頼まず、XP x64 の explorer は通知領域のツールチップを作れずに終わっていた | XP のセッション（0155 と同じ範囲。SP3 の comctl32 はこの関数を持たず、変わらない） |

### Windows Vista のシェル（0399〜0405）

Vista のシェルは `WIN4WINE_SHELL=win7` で動き、Windows 7 のシェルのパッチがすべて効きます（区別は
`WIN4WINE_SHELL_VERSION=vista`）。次の表は、Vista のために加えたものです。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0399 | userenv: Windows Vista の shell32 が番号で使う 204（Public のフォルダー）と 205（ProgramData）を加える。値は HKLM の ProfileList から読み、無ければ Windows の既定の場所 | 番号を取り込むプログラム（Vista のシェル） |
| 0400 | bthprops.cpl: `BluetoothAuthenticationAgent` を加える。前は例外を出すスタブで、Vista の通知領域（stobject）が呼ぶと explorer が終わっていた。Bluetooth のアイコンは出ない | この関数を呼ぶプログラム |
| 0401 | ieframe: Vista の shdocvw が転送する番号 141、142、160、165、167 を加える。Vista の shell32 と browseui がフォルダーのウィンドウで使う | 番号を取り込むプログラム |
| 0402 | uxtheme: フォーマット 4 のテーマの BCMAP で継承元が無い（-1）クラスは、同じ名前のクラスからも継承せず、テーマ全体の値だけを受け継ぐ。Vista のタスクバーのボタンとスタート ボタンの文字が正しくなる | BCMAP のあるテーマ（Vista と Windows 7） |
| 0403 | shlwapi: `PathUnExpandEnvStringsForUserA/W`（465、466）を実装する。トークンは見ず、今の利用者の環境を使う | 番号を取り込むプログラム |
| 0404 | control: 引数なしの control.exe が、Windows 7 と Vista のセッションではシェルのコントロール パネルのホームを開く | `WIN4WINE_SHELL=win7`（Windows 7 と Vista） |
| 0405 | slwga、ndfapi: 新しい DLL。Vista の「システム」（`SLIsGenuineLocal` は slc に聞く）と「ネットワークと共有センター」（診断のサービスは動いていないと答える）が開く | この DLL を読むプログラム |

### Aero（0406〜0409）

Windows 7 と Windows Vista のシェルの Aero の見た目です。セッションがコンポジター（`bridge-wm/glass.c`）を動かし、
動いたら `WIN4WINE_COMPOSITION=1` を置きます（設定の `"aero"`、既定は `true`。X11 だけ。ガラスのありなしは 0447 で、利用者のテーマに従います）。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0406 | winex11、include: 窓のガラスの範囲を受け取り、窓を ARGB にして、ガラスの中だけ画素のアルファを残す。範囲、色、枠の内側と状態をプロパティ `_WIN4WINE_GLASS` でコンポジターに伝える。OpenGL の面を持つ窓はガラスにせず、ベーシックの枠のまま | `WIN4WINE_COMPOSITION=1` |
| 0407 | dwmapi: `DwmIsCompositionEnabled`、`DwmExtendFrameIntoClientArea`、`DwmEnableBlurBehindWindow`、色の問い合わせが働く。シェルが呼ぶ番号 104、105、107、131 を加える（色を変える番号は成功を返すだけ） | `WIN4WINE_COMPOSITION=1`（番号の追加は常に） |
| 0408 | uxtheme: タイトルのボタンを、利用者のテーマの `DWMWindow` クラスの絵（`STREAM` リソースの一部）で描く。ガラスと枠の縁と光はコンポジターが同じ絵で描く。`Composited` のクラスと `DTT_COMPOSITED` の文字をアルファと光彩つきで描く。`TMT_NOETCHEDEFFECT` をどの部品でも見つけ、無効なツールバーのボタンを二重に描かない | `WIN4WINE_COMPOSITION=1`（`STREAM` の絵と `TMT_NOETCHEDEFFECT` はフォーマット 4 のテーマで常に） |
| 0409 | win32u: エディット コントロールの描いたものを不透明にする（ガラスの上の検索ボックスの文字とカーソル）。マスクを使う転送（0x00B8074A）で、マスクの白がアルファを消さないようにする（フォルダーの「戻る」「進む」）。通知領域の合成はコンポジターに任せる | `WIN4WINE_COMPOSITION=1` |

### Windows 8 のデスクトップ（0410〜0415）

Windows 8 のシェルも `WIN4WINE_SHELL=win7` で動き、区別は `WIN4WINE_SHELL_VERSION=8` です。合成（0406〜0409）はいつも使います。
スタート画面は Microsoft のものでなく、win4wine の `xp-explorer/helpers/startscreen.c` です（twinui.dll の immersive shell は
DirectComposition、Windows ランタイム、Windows のサービスが要るので、prefix が読み込ませません）。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0410 | dlls: Windows 8 の explorer と shell32 が取り込む関数を加える（アプリ コンテナーとパッケージ、WNF、ALPC、ID プロバイダー、番号だけの関数など）。パッケージの関数は「普通のプロセス」と答え、誰も公開していない WNF の状態は Windows と同じく「成功、データなし」、サービスの要るものは失敗を返す。コントロール パネル、システム、ユーザー アカウントの呼ぶものも含む | 常に |
| 0411 | winex11, dwmapi, include: Windows 8 の平らな枠の色と四角い角をコンポジターに伝える。タスク バーの色（`SetWindowCompositionAttribute` の accent）を、ぼかしとは別に持つ。`DWMWA_CAPTION_BUTTON_BOUNDS` に答える。不透明度のあるレイヤード ウィンドウでもガラスのアルファを残す（タスク バーの縮小表示の枠が黒かった。Windows 7 と Vista の Aero も） | `WIN4WINE_COMPOSITION=1`（平らな見た目は `WIN4WINE_SHELL_VERSION=8`） |
| 0412 | uxtheme, user32: Windows 8 のテーマのボタンと中央の題名。スタート画面の色を返す名前のない関数（Windows 8 の uxtheme.dll を `uxcolors.dll` として使う）。リボン（UIRibbon.dll）がタイトル バーに置くクイック アクセス ツール バーとタブの見出しを、Windows の uxtheme と同じ約束（プロパティ 0xa91c のオブジェクト）で並べ、描き、マウスを渡す。前はリボンの上に白い帯が空いていた | `WIN4WINE_COMPOSITION=1`（リボンは 64bit のプログラムだけ） |
| 0413 | user32: ウィンドウのバンドの関数。デスクトップができたら、スタート画面が送るはずの 2 つのメッセージ（0x574、0x5ba）をタスク バーに送る。無いとデスクトップとタスク バーが空のままで、Win+E、Win+D、Win+R と「デスクトップの表示」も効かない。壁紙が変わったことをデスクトップに知らせる（0x34） | `WIN4WINE_SHELL_VERSION=8`（関数の追加は常に） |
| 0414 | win32u: スレッドがフォアグラウンドになる前からそのアクティブな窓だったものに、`WM_NCACTIVATE` を送る。「ファイル名を指定して実行」などから開いたプログラムの枠が、キーボードを持っているのに灰色のままだった | 外部シェルのセッション |
| 0415 | ntdll, server: `FSCTL_REQUEST_OPLOCK`。Windows 8 のシェルは写真の縮小表示を作る前にファイルの oplock を取り、取れないと作らない（表示されるには 0417 と 0421 も要る）。要求を保留にし、ほかのプログラムが共有モードに合わない開き方をしたら完了させる（持ち主がファイルを閉じ、開くほうは 1 秒まで待つ） | `WIN4WINE_SHELL_VERSION=8` |

### Windows 8.1 のデスクトップ（0416〜0421）

Windows 8.1 のシェルは Windows 8 と同じ仕組みで動き（`WIN4WINE_SHELL_VERSION=8`）、0406〜0415 も使います。0417 と 0421 は
Windows 8 の縮小表示にも要ります。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0416 | dlls: Windows 8.1 の explorer と shell32 が取り込む関数を加える（0410 の続き。combase と dwmapi の番号だけの関数、WNF、リソース、ライセンスのイベントなど）。`GetRoleText` は負の役割で oleacc の文字列（「スタート」ボタンの名前）を返す | 常に |
| 0417 | combase: `DllSurrogate` の無い AppID のクラスを dllhost.exe で動かそうとしない（来ないサーバーを 30 秒待ち、タスク バーが固まった）。独自のマーシャラーに `InprocHandler32` だけのクラスも使う（shcore の共有メモリーのストリーム。縮小表示を作るプロセスに写真が渡らなかった） | 常に |
| 0418 | rpcrt4: 読み取り専用のメモリーにある完成したプロキシの表に書き込まない | 常に |
| 0419 | dcomp: スタート ボタンの絵。Windows では twinui.dll のクラスが DirectComposition で描くものを、同じインターフェイスのクラスがボタンに直接描く。左クリックで win4wine のスタート画面、右クリックでツールのメニューを開く | クラスを登録した prefix（`w4w win81`）だけ |
| 0420 | ntdll: カーネルのライセンス方針の問い合わせ（`SystemPolicyInformation`）は今までどおり失敗させ、16 個のスレッドが聞いた後は新しいスレッドへの最初の返事を 2 秒遅らせる。Windows 8.1 のエクスプローラーが失敗のたびにスレッドを作り直し、CPU を使い切っていた。ライセンスの確認は回避しない | 常に |
| 0421 | windowscodecs: BMP のヘッダーを Windows と同じにする（`biSizeImage` は 0、アルファのある絵も指定が無ければ `BITMAPINFOHEADER`）。Windows 8 と 8.1 の縮小表示のキャッシュは `biSizeImage` が 0 でないビットマップを受け付けず、写真がどれも種類のアイコンになっていた | 常に |

### Windows NT 4.0 のシェル（0422〜0426）

Windows NT 4.0 のシェルは Windows 2000 のシェルとして動き（`WIN4WINE_SHELL=win2k`）、そのパッチも使います。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0422 | explorer: COM のサービスが始まったことを示すイベント `ScmCreatedEvent` をデスクトップと一緒に作る。Windows NT 4.0 の shell32 はこれを 60 秒待つ | 常に |
| 0423 | gdi32: `SetFontEnumeration`。「コンソール」のアプレットが呼ぶ | 常に |
| 0424 | user32: Windows NT 4.0 の `EnumDisplayDevices`（引数が 3 つで 1 から数える）を、バージョン 4.0 のモジュールから呼ばれたときだけ受ける。「画面のプロパティ」の「設定」が使う | Windows NT 4.0 のプロセスの、4.0 のモジュールだけ（32bit） |
| 0425 | mpr: ファイル マネージャが呼ぶ関数（`WNetConnectionDialog2`、`WNetGetConnection2W` など） | 常に |
| 0426 | winhlp32: ヘルプ ファイルを `C:\windows\help` でも探す | 常に |

### Windows NT 3.51 のシェル（0427〜0431）

Windows NT 3.51 のシェルも Windows 2000 のシェルとして動きます（`WIN4WINE_SHELL_VERSION=nt351`）。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0427 | win32u: 窓の枠、タイトル、最小化したアイコン、メニューを Windows 3.1 の形で描く。形は `include/wine/nt351.h` | Windows NT 3.51 のセッションだけ |
| 0428 | user32: ボタン、コンボ ボックス、スクロール バーを同じ形で描く。Windows 4.0 より前のプログラムのダイアログは白 | Windows NT 3.51 のセッションだけ |
| 0429 | user32: システムのアイコンを `winsrv.dll` の番号（32512〜）でも探す | 利用者のアイコンのファイルがあるセッション |
| 0430 | user32: 終わりかけのプロセスのメッセージ ボックスを出さない。checked ビルドの netui2.dll が、ファイル マネージャの終了時に出していた | Windows NT 3.51 のセッションの、4.0 より前のプログラムだけ |
| 0431 | winspool: `WaitForPrinterChange`。プリント マネージャが呼ぶ | 常に |

### Windows 10 のデスクトップ（0432〜0440）

Windows 10 のシェルは Windows 8.1 と同じ仕組みで動き（`WIN4WINE_SHELL_VERSION=8`）、0406〜0421 も使います。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0432 | dlls: Windows 10 のシェルが取り込む関数と API セットを加える（番号だけのものも）。パッケージは無いと答え、`__dllonexit3`、`RpcBindingCreateW`、`SHCoCreateInstance` などは働く | 常に |
| 0433 | user32: `RegisterPowerSettingNotification` の最初の通知（画面はオン）を送る。タスク バーの時計がこれを待ち、空のままだった | 常に（画面の 3 つの設定だけ） |
| 0434 | combase: agile reference をロックの外で解く。タスク バーの始まりで 2 つのスレッドが互いを待って止まった | 常に |
| 0435 | server: 名前が空のキーの作成は、今あるキーを開くだけにし、変更の通知を出さない。エクスプローラーが通知のたびにこれを行い、終わりなく回っていた | 常に |
| 0436 | kernelbase: 遅延読み込みの DLL や関数が無いとき、Windows と同じく失敗するだけの関数を表から渡す。表に無いものは今までどおり例外。リボンの付いた窓が開かなかった | 常に（`DelayLoadFailureHook` を使う DLL） |
| 0437 | win32u: メニューが背景のブラシを持ち続ける。プログラムが `SetMenuInfo` の後でブラシを消すと、背景が描かれなかった | 常に |
| 0438 | uxtheme: Windows 10 の色の関数（番号だけ。利用者の uxtheme.dll を `uxcolors.dll` として使う）と `DrawTextWithGlow`。絵の数より大きい状態は最初の絵で描く（前は最後の絵で、使えないメニュー項目が灰色の箱になった） | 色は `uxcolors.dll` のある prefix、絵は常に |
| 0439 | uxtheme, winex11: Windows 10 の窓の枠。白いタイトル バー、左寄せの題名、幅 46 のボタン。横と下の枠は見えない（`GLASS_CLEAR`。`glass` が省いて影を付ける） | `WIN4WINE_COMPOSITION=1` と Windows 10 のテーマ |
| 0440 | dcomp: スタート ボタンと検索ボックスのクリックを win4wine のスタート画面に送るフック `StartButtonHook` | スタート画面がフックを付けたとき（64bit だけ） |

### Windows 2000 の細部（その 2）（0441〜0445）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0441 | win32u, user32: メニューの切り替え効果（スクロールとフェード）と `AnimateWindow`。「画面のプロパティ」の「効果」の設定に従う | Windows 2000 のシェル |
| 0442 | win32u: ウィンドウ メニューに「Wine について」を出さない | あり（外部シェル） |
| 0443 | win32u: 配色を変えたとき、開いている窓の枠と題名のフォントも変える（0373 を Windows 2000 でも）。Linux の窓の題名が前のフォントのままだった | Windows 2000 のシェル |
| 0444 | win32u: 有効な窓のタスク バーのボタンを押すと最小化する。ボタンを離した処理の間だけ、エクスプローラーに前面の窓をタスク バーと答える | Windows 2000 のシェルのタスク ボタン |
| 0445 | conhost: コンソールをラスタ フォント（OEM の Terminal、8x12）で始め、プロパティの一覧にも出す | Windows 2000 のシェルの、1 バイト文字のコード ページ |

### Windows NT 3.51 の細部（0446）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0446 | user32: Windows NT 3.51 の `EnumDisplayDevices`（関数を渡し、画面の名前で呼んでもらう 2 引数の形）。「ディスプレイ」の OK が落ちていた | 3.51 のセッションの、版 3.51 の 32bit モジュール |

### Windows 7 の Aero の切り替えとプレビュー（0447〜0451）

VMware の Windows 7 SP1 x64 の画面、レジストリ、メモリ ダンプ（explorer.exe、dwm.exe）と比べて直したものです。

| パッチ | 内容 | 有効になる条件 |
| --- | --- | --- |
| 0447 | dwmapi, winex11, uxtheme, explorer, include: デスクトップの合成を、「個人設定」のテーマ（Aero、ベーシック、クラシック）に合わせてその場で入れたり切ったりする（`HKCU\Software\Microsoft\Windows\DWM` の `Composition`、dwmapi の 103）。視覚スタイルが無いときは合成も無い。テーマの色（131）をガラスとタスク バーに付ける。タスク バーのボタンの縮小表示（124 と `DwmUpdateThumbnailProperties`）に、ウィンドウの今の絵を `glass` が描く。すべての窓の後ろにあるデスクトップの窓（WorkerW）を WM に知らせる（`_WIN4WINE_BEHIND`） | `WIN4WINE_COMPOSITION`（コンポジターのあるセッション）。Windows 8 からは合成は常にある |
| 0448 | user32: 32bit のビットマップに描いた壁紙を不透明にする（テーマを変えると、デスクトップの色が白っぽくなっていた） | 同上 |
| 0449 | win32u: ほかのプロセスの最小化した窓の `GetWindowPlacement` が、元の位置と大きさを返す（-32000 が返っていた）。最小化した窓の縮小表示の大きさに要る | 常に |
| 0450 | conhost: ラスター フォント（0445）を Windows 7 のシェルでも。窓のアイコンを、開いたプログラムのものにする | フォントは `WIN4WINE_SHELL=win7`、アイコンは外部シェル |
| 0451 | uxtheme: ガラスの上に自分のフォントで描く文字（検索ボックスの「プログラムとファイルの検索」）の縁を、色の付かない灰色にする | ガラスの上の文字 |

### Windows Vista から 10 の見た目（その 2）（0452〜0468）

VMware の Windows Vista SP2、7 SP1、8、8.1 Update、10 LTSB 2015（どれも x64）の画面、レジストリ、呼び出しと比べて直したもの（0452〜0517）です。
「Vista〜10」は、`WIN4WINE_SHELL=win7` で動く 5 つのシェルです。測定に使ったプログラムは `tests/` にあります。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0452 | gdiplus: 経路のグラデーションのブレンドと焦点（コピーのダイアログの光る帯が、四角の格子になっていた） | 常に |
| 0453 | server: `AttachThreadInput` で前面の窓が変わらない（フォルダーの窓が、ほかの窓の後ろに回ることがあった） | 常に |
| 0454 | win32u: フォントのキャッシュから読む書体の名前を、保存した長さで切る。2 つ目からのプログラムで、フォントが見つからないことがあった | 常に |
| 0455 | win32u: シェルのディスクのフォントを、ホストの新しい版より先に使う。`Fonts` キーにも書く | 外部シェル |
| 0456 | win32u: 文字の幅（`hdmx` の表）、マスの中の位置、ClearType のコントラスト 1200。Vista 以降は、画素の字形（埋め込みビットマップ）を東アジアの書体だけで使う | `WIN4WINE_SHELL=win7`（Vista〜10） |
| 0457 | win32u: `MS Shell Dlg` の大きさを、元のビットマップ フォントの大きさに合わせる | `WIN4WINE_SHELL=win7`（Vista〜10） |
| 0458 | win32u: 太字の書体が無いときの太字の幅 | `WIN4WINE_SHELL=win7`（Vista〜10） |
| 0459 | win32u: 最大化した窓の位置と `SM_CXMAXIMIZED` など | `WIN4WINE_SHELL=win7`（Vista〜10） |
| 0460 | uxtheme、dwmapi、winex11、user32: Vista、8、8.1、10 のガラスの枠、題名、ボタン、最大化したときの色。窓の外にはみ出す枠を画像でコンポジターに渡す（`_WIN4WINE_GLASS_EDGE`） | コンポジターのあるセッション |
| 0461 | user32: メッセージ ボックスの配置（286 通りで 5 つの版と同じ） | `WIN4WINE_SHELL=win7`（Vista〜10） |
| 0462 | user32: `DrawText` の行の折り返し | `WIN4WINE_SHELL=win7`（Vista〜10） |
| 0463 | kernelbase: 英語（米国）の長い日付を、版ごとの書式で | 外部シェル |
| 0464 | ntdll: `RtlGetProductInfo` が `EditionID` の版を返す | 常に |
| 0465 | kernelbase: `CopyFileEx` と `CopyFile2` の進み具合、取り消し、止める指示 | 常に |
| 0466 | kernelbase: Windows 8.1 のプログラムに、8.1 の版を返す | 常に |
| 0467 | user32: `explorer.exe` を指すアイコンを、動いているシェルのファイルから取る | 外部シェル |
| 0468 | dcomp: Windows 10 の検索ボックスで、入力できるスタート メニューを開く | Windows 10 のシェル |

### Windows Vista から 10 のネットワーク、音量、サービス（0469〜0476）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0469 | ntdll: WNF（通知の状態）を、揮発するレジストリのキーに置き、プロセスをまたいで知らせる | 常に |
| 0470 | wlanapi: Linux がつないでいる無線 LAN の名前と強さ（nl80211 から読むだけ） | 常に |
| 0471 | netprofm: ネットワークの一覧の知らせ、性質、サービス。Windows 8 以降の接続マネージャーの窓口 | 常に |
| 0472 | netman と `wine.inf`: サービスと、トレイのアイコンへの知らせ。Vista のネットワークの窓が開く | 常に |
| 0473 | wtsapi32: `WTSSessionInfo` と `WTSSessionInfoEx` | 常に |
| 0474 | sechost: `SubscribeServiceChangeNotifications` | 常に |
| 0475 | mmdevapi: Vista のデバイスのアイコンの場所と、音量ミキサーが使うセッションの窓口 | アイコンは Vista |
| 0476 | xmllite: 少しずつ読めるストリーム | 常に |

### Windows Vista から 10 のダイアログ、コントロール、メニュー（0477〜0486）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0477 | comctl32: Aero ウィザード（`PSH_AEROWIZARD`） | `WIN4WINE_SHELL=win7`（Vista〜10） |
| 0478 | comctl32_v6: リンクの色を `COLOR_HOTLIGHT` に | `WIN4WINE_SHELL=win7`（Vista〜10） |
| 0479 | uxtheme: ガラスの上の文字の濃さ（ClearType の 3 色の平均） | ガラスの上の文字 |
| 0480 | user32、comctl32_v6、win32u: 入力欄の余白を、どの書体でも字の張り出しから決める | 常に |
| 0481 | urlmon: ファイルを開くときのゾーンの動作（1806〜180F）と `ProcessUrlAction` の結果 | 常に |
| 0482 | win32u、uxtheme: ポップアップ メニューの大きさ、間隔、絵。持ち主が描く項目や段のあるメニューは、テーマなしで描く | `WIN4WINE_SHELL=win7`（Vista〜10） |
| 0483 | user32、comctl32: キーボードを使うまで、下線とフォーカスの枠を隠す | 外部シェル |
| 0484 | comctl32_v6: リスト ボックスの枠 | `WIN4WINE_SHELL=win7`（Vista〜10） |
| 0485 | comctl32_v6: 既定のボタンの見た目。明滅は Vista と 7 だけ | `WIN4WINE_SHELL=win7`（Vista〜10） |
| 0486 | `wine.inf`: 新規作成メニューの「フォルダー」を、Wine の更新で消さない | 常に |

### Windows Vista から 10 のシェルの部品が使う仕組み（0487〜0517）

| 番号 | 内容 | opt-in |
|---|---|---|
| 0487 | osbaseln、dfscli、dsparse の DLL と、セキュリティのタブなどが呼ぶ関数（ドメインに入っていないコンピューターの答え） | 常に |
| 0488 | kernelbase: `w7-explorer.exe` のパスを `explorer.exe` として返す。フォルダーの窓が、ピン留めのボタンにまとまる | 外部シェル |
| 0489 | comctl32_v6、uxtheme: ボタンの背景を塗る順 | `WIN4WINE_SHELL=win7`（Vista〜10） |
| 0490 | user32: 窓の手続きを、窓を作ったときの活性化コンテキストで呼ぶ | `WIN4WINE_SHELL=win7`（Vista〜10） |
| 0491 | user32: `WM_INITDIALOG` が渡す窓 | `WIN4WINE_SHELL=win7`（Vista〜10） |
| 0492 | kernelbase、advapi32、ntdll: ファイルのセキュリティ情報のうち、求めたものだけを返す | 常に |
| 0493 | comctl32_v6、user32、uxtheme: ボタンの理想の大きさと文字の位置 | `WIN4WINE_SHELL=win7`（Vista〜10） |
| 0494 | rpcss: 落ちたプロセスのクラスを忘れる（ファイルのプロパティが、開かないままになっていた） | 常に |
| 0495 | ntdll: `WindowsShell.Manifest` のコンテキストで、Windows の Common Controls 6 を使う | 外部シェル |
| 0496 | ntdll、wow64: `ProcessWindowInformation` | 常に |
| 0497 | user32、comctl32: Windows の Common Controls 6 が作るボタンや一覧に、Wine の版 6 を使う | `WIN4WINE_SHELL=win7`（Vista〜10） |
| 0498 | twinapi.appcore: 窓とプロセスのサービス（序数 1〜12） | 常に |
| 0499 | win32u、server: `EndDeferWindowPos` が、すべての窓を動かしてから知らせる | 常に |
| 0500 | comctl32_v6: コンボ ボックスの枠、矢印、ヒントと、Windows の ComboBoxEx が読むデータ | `WIN4WINE_SHELL=win7`（Vista〜10） |
| 0501 | user32、comctl32_v6: コンボ ボックスとリスト ボックスの `WM_MEASUREITEM` | 常に |
| 0502 | ntdll: `NtQuerySecurityAttributesToken` | 常に |
| 0503 | comctl32_v6: `CCM_GETVERSION`、`CCM_SETVERSION`、`CCM_SETWINDOWTHEME` | Common Controls 6 |
| 0504 | comctl32: ツール バーの配置 | `WIN4WINE_SHELL=win7`（Vista〜10） |
| 0505 | ntdll、user32: `ProcessInitializing`。読み込み中のテーマのない値（色のダイアログの矢印） | 値は `WIN4WINE_SHELL=win7`（Vista〜10） |
| 0506 | kernelbase: アドレスの種類と `UrlFixupW` | 常に |
| 0507 | ieframe: インターネット フォルダー。フォルダーの窓や「ファイル名を指定して実行」に入れた URL が開く | 常に |
| 0508 | kernelbase、kernel32: `WerpNotifyUseStringResource` | 常に |
| 0509 | user32: 序数 2536 の引数。Windows 10 で、ほかのプログラムから開いたプロパティが落ちていた | 常に |
| 0510 | user32: `GetPointerFrameInfo` など | 常に |
| 0511 | magnification、user32、winex11: 拡大鏡の全画面とレンズ（0113 は固定だけ） | コンポジターのあるセッション |
| 0512 | uiautomationcore: 自分のスレッドの部品を待つ間、COM の呼び出しを受ける | 常に |
| 0513 | combase、ole32: `CoRegisterActivationFilter` | 常に |
| 0514 | kernel32: アプリの回復の関数の登録 | 常に |
| 0515 | advapi32: `DuplicateEncryptionInfoFile` | 常に |
| 0516 | gdi32: 何も描かない制御文字 | Windows Vista 以降の prefix |
| 0517 | server、win32u: 32bit と 64bit のプログラムの間のフック。Windows 8 のエクスプローラーが、32bit のプログラムのファイル ダイアログで落ちていた | 常に |

### Vista、7、10 の動き（0518〜0528）

どれも、Windows Vista SP2 か Windows 10 LTSB 2015（x64）の画面、呼び出し、メモリ ダンプと比べたものです。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0518 | infosoft: 単語の区切りの参照数（Vista のスタート メニューの検索で、エクスプローラーが落ちていた） | 常に |
| 0519 | ntdll: 時間切れになった `RegisterWaitForSingleObject` の待ちを、もう一度始める（Vista の検索） | 常に |
| 0520 | mmdevapi: Vista の「サウンド」がデバイスに求める窓口（「再生デバイス」が落ちていた） | `WIN4WINE_SHELL=win7`（Vista〜10）、64bit |
| 0521 | winex11: 入力メソッドを開くのと閉じるのを、一度に 1 つのスレッドだけにする | 常に（X11） |
| 0522 | comctl32_v6、win32u: 塗りのないテーマの入力欄（Vista の検索ボックス）。余白、ヒントの書体と色、ガラスの上の文字 | `WIN4WINE_SHELL=win7`（Vista〜10） |
| 0523 | comctl32: すべてのページが `DS_SHELLFONT` のプロパティ シートを Tahoma で描く | Common Controls 6 と外部シェル |
| 0524 | kernelbase、user32: ほかのプログラムが変えた日付と時刻の書式を読み直す（24 時間制の時計）。文字列のある `WM_SETTINGCHANGE` をほかのプロセスにも送る | 書式は外部シェル、送るのは常に |
| 0525 | win32u: 閉じた窓や隠した窓の次に、その前に使っていた窓を前面にする | 外部シェル |
| 0526 | server、win32u: 窓を隠したときの `WM_MOUSEMOVE` と、マウスがほかの窓に移ったときの `WM_MOUSELEAVE`（Vista のスタート ボタンが光ったまま、タスク バーのプレビューが出たままになっていた） | メニューの扱いだけ外部シェル |
| 0527 | dcomp: Windows 10 の時計、音量、ネットワークのパネルを、win4wine のスタート画面のプログラムに出させる（`xp-explorer/helpers/flyouts10.c`） | Windows 10 の prefix |
| 0528 | win32u: ウィンドウ メニューの記号（閉じる、最大化など）を、テーマの絵で描く（選ぶと青い箱になっていた）。タスク バーから開くメニューの既定の項目 | 版 4 のテーマ。既定の項目は `WIN4WINE_SHELL=win7`（Vista〜10） |

### タスク マネージャーと Linux のプログラム、Vista の細部（0529〜0536）

Windows 2000 から 10 までのタスク マネージャーで、Linux のプログラムを見て、終わらせるためのもの（0529〜0532）と、Vista の画面の細部です。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0529 | ntdll: `taskmgr.exe` に Linux のプロセスも見せる（番号は 10000000＋Linux の番号、ハンドルは pidfd）。待機プロセス、サイクル数、入出力の待ちを空き時間に数える | プロセスは外部シェルの `taskmgr.exe` だけ。時間は常に |
| 0530 | user32: Linux の窓の本当のプロセスと、応答しているかを答える（「アプリケーション」の「タスクの終了」） | プロセスは `taskmgr.exe`、応答は Linux の窓 |
| 0531 | winsta、utildll、kernel32: プロセスのユーザー名、「ユーザー」、「全ユーザーのプロセスを表示する」 | 常に。Windows 2000 の項目は `WIN4WINE_SHELL=win2k` の `taskmgr.exe` |
| 0532 | kernelbase、pcwum、ntdll、iphlpapi、advapi32、sechost、apphelp、faultrep: Windows 8 からのタスク マネージャーが使う関数（CPU の使用率は本当の値、ディスクとネットワークは 0） | 常に |
| 0533 | comctl32_v6: GDI で塗った背景の上の入力欄（0522 で、Vista のアドレス バーの文字の色がおかしくなっていた） | 0522 と同じ |
| 0534 | win32u: 最前面の窓が持つ最前面の窓を `HWND_TOP` で一番上に置く（タスク バーのツール チップが最大化した窓の下に隠れていた）。窓を隠す前に、マウスの本当の位置をサーバーに教える | 順番は常に、マウスは外部シェル |
| 0535 | winex11: メニューとツール チップの影を、win4wine のコンポジターにも混ぜさせる | win4wine のコンポジター |
| 0536 | uxtheme、winex11: ガラスの上の題名のボタンを押している間の絵と、ボタンのまわりの光（描くのは `bridge-wm/glass.c`） | Vista と 7 の Aero |

### Windows Me、98、95、3.11、2.11、1.01 のシェル（0537〜0556）

16 ビットのコードは、エミュレーターなしで、Wine の krnl386 と user.exe16 が CPU の互換モードで動かします。
「外部シェル」の種類は `WIN4WINE_SHELL=win2k` と `WIN4WINE_SHELL_VERSION`（`me`、`98`、`95`、`wfw311`、`win211`、`win101`）で分けます。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0537 | include: 上の 6 つのシェルの判定 | （判定だけ） |
| 0538 | ntdll: Me、98、95 の comctl32、shell32、linkinfo、comdlg32 の共有セクションを、プロセスごとに分ける（中身がポインターや 16 ビット側の番地なので） | `me`、`98`、`95` |
| 0539 | ntdll、wow64cpu、wow64: 64 ビットの上の 16 ビットのコードのデータ セグメント（シグナルやシステム コールの後で失われていた）と、2 バイト境界のスタックの引数 | 常に |
| 0540 | krnl386: 9x の DLL の flat thunk（引数のビット、書き戻し）、解放したセレクター、16 ビットのタスクが終わった後の 32 ビットのプロセス | 常に |
| 0541 | krnl386: Windows 1〜3.1 のプログラム。文字列関数の戻り値、メモリの一覧、DOS の大文字の名前とドライブごとのフォルダー、引数つきの EXEC、古いリンカーのヘッダー、番地 0 が使えないときの低位メモリ | 常に（古いプログラムの分は、その版で） |
| 0542 | user.exe16: Windows 95 が加えた関数（メニューの項目、`DrawTextEx`、キーボード配列、複数のモニターなど）と、版と所有者の文字列 | 16 ビットのプログラム |
| 0543 | user.exe16: 既定の位置、`WM_QUERYDRAGICON`、テンプレートの番号の絵、空の入力欄、すぐに描く `MoveWindow`、全体の `WH_SHELL` フック | 16 ビットのプログラム |
| 0544 | user.exe16: メモリとしてのアイコン（プログラム マネージャのグループ）、Windows 1 と 2 の形のアイコンと絵、ヘルプのプログラムへの伝言 | 16 ビットのプログラム |
| 0545 | shell.dll16: 窓の出入りを知らせるフックと、3.11 のバージョン情報 | 後者は `wfw311` |
| 0546 | gdi.exe16、gdi32: 色 -1 は白、16 ビットのハンドルの `GetObject`、2.11 と 1.01 のディスプレイの値 | 値は `win211`、`win101` |
| 0547 | user32、shell32: 95〜Me のエクスプローラーに、ほかのプログラムからフォルダーを開かせる | `me`、`98`、`95` |
| 0548 | user32、hhctrl、hh、itss: ヘルプを CD のビューアーで開く | `me`、`98`、`95`（itss は常に） |
| 0549 | user32: NT 3.51 以前のポインター、16 ビットのプログラムのクラス、入力欄のバッファー、「(なし)」の模様 | ポインターは NT 3.51 以前。ほかは常に |
| 0550 | powrprof、winspool、kernel32: 9x の ANSI の文字列、プリンターの設定、フォルダーのアイコン | そのプロセスに見せる版で |
| 0551 | cmd、conhost: MS-DOS プロンプトの始めの行、題名、アイコン | 6 つの版ごと |
| 0552 | win32u: 古い版を見せたプログラムのフォント、表示領域、今のリフレッシュ レート | そのプロセスに見せる版で |
| 0553 | win32u、user32: 3.11 の枠、アイコン、メニュー（NT 3.51 との違い） | `wfw311` |
| 0554 | win32u、user32、winex11、uxtheme: 2.11 と 1.01 の見た目（8 色と網かけ、寸法、枠、ボタン、スクロール バー、メニュー、メッセージ ボックス） | `win211`、`win101` |
| 0555 | win32u、winex11: キーでの移動とサイズ変更（始めてすぐ終わっていた）、アクティブなアイコンへのキー、アイコンから別の大きさに戻す | キーは常に。ほかは外部シェル |
| 0556 | win32u、user.exe16、krnl386: Windows 1.01 の並ぶ窓（`tile.c`） | `win101` |

### Windows 8 の没入型シェル（0557〜0574）

Windows 8.0 のスタート画面とチャームは、エクスプローラーの中で動く Microsoft の `twinui.dll` が描きます。そのために要るものです。
配置と登録は `w4w/internal/win7/immersive.go`、ウィンドウの重なりとガラスは `bridge-wm/glass.c`、Winlogon の役は `bridge-wm/proxy.c` です。

| 番号 | 内容 | opt-in |
|---|---|---|
| 0557 | ntdll: 名前に点のある内蔵モジュール（`windows.ui.dll` など）の更新が、既存の prefix に届かなかった | 常に |
| 0558 | ntdll: 電源の調整役のポート（`\PdcPort`）と、メモリの情報クラス | 常に |
| 0559 | ntdll: `WINEDEBUG=+etw` で、Windows のモジュールのイベントを表示する | デバッグ用 |
| 0560 | kernelbase、ntdll: プログラムの属するパッケージ（環境変数 2 つで渡す） | 変数のあるプログラム |
| 0561 | combase: レジストリにある Windows ランタイムのクラスとサーバー、拡張のカタログ、アパートメントの終わりの通知、`HMONITOR` の受け渡し | 常に |
| 0562 | combase: 自分を外す `IInitializeSpy` | 常に |
| 0563 | ole32: Windows ランタイムの基本のインターフェイスのプロキシと、受け渡しのできないインターフェイスも入る GIT | 常に |
| 0564 | twinapi.appcore: アプリの状態の問い合わせ（何も凍結しない） | 常に |
| 0565 | secur32、netapi32: スタート画面のユーザー名 | 常に |
| 0566 | advapi32、winsta: 電源メニューのシャットダウンと再起動 | 常に |
| 0567 | xmllite、wintypes、d3d11、apisetschema: 空白で始まる XML などの小さなもの | 常に |
| 0568 | dwrite: 透明な面に描くグレースケールの文字 | 常に |
| 0569 | win32u、winex11: DirectComposition の絵だけを見せる窓（`WS_EX_NOREDIRECTIONBITMAP`） | その窓。一部は外部シェル |
| 0570 | win32u: Windows 8 がタスク バーに知らせる窓の出来事、`UOI_IO` | 6.2 以降を名乗るタスク バー |
| 0571 | user32、dwmapi、winex11、server: 窓の層（band）と、見せない窓（cloak）、デスクトップの縮小図 | 常に |
| 0572 | uxtheme: Windows 8 のテーマのアニメーションと、スタートの色 | その資源のあるテーマ |
| 0573 | dcomp: DirectComposition（ビジュアル、面、変形、切り抜き、アニメーション、背景の模様） | 常に |
| 0574 | directmanipulation: スクロールとズーム（ホイールとキー。タッチはない） | 常に |

### Linux のプログラムとのドラッグ アンド ドロップ（0575〜0576）

| 番号 | 内容 | 有効になる条件 |
| --- | --- | --- |
| 0575 | winex11: ほかのプログラムに渡すファイル名。`/` などをエンコードせず（GLib が断る）、`dosdevices/z:` を通さない本当のパスにする | 常に |
| 0576 | ole32、winex11: Windows のプログラムから Linux のプログラムへのドラッグ。`DoDragDrop` がポインタの下の窓をドライバーに尋ね、Wine の窓（`_WINE_XDND`）でなければ winex11 が XDND の送り手になる | 常に（X11） |

### ファイルダイアログ（0577）

| 番号 | 内容 | 有効になる条件 |
| --- | --- | --- |
| 0577 | comdlg32: 「開く」と「名前を付けて保存」の左の帯の絵。アルファのない古いアイコンの背景が黒くなっていた | 常に |

### Windows 8 のアプリ（0578〜0592）

「PC 設定」と「リーダー」を、Microsoft のプログラムのまま動かすためのパッチです。アプリのコンテナー（サンドボックス）は名乗るだけで、アプリから何かを隠すことはしません。

| 番号 | 内容 | 有効になる条件 |
|---|---|---|
| 0578 | dwrite: 大きな変形で描く小さな文字（XAML の PDF）、1 文字だけのカーニング | 常に |
| 0579 | d2d1: WIC のビットマップに描き始めるとき、元の内容を残す | 常に |
| 0580 | d3d11、dxgi: keyed mutex 付きの共有テクスチャ（同じプロセスの中だけ）、`ClearView`、`OfferResources` など | 常に |
| 0581 | dcomp: ビジュアルの内容としてのスワップチェーン | DirectComposition を使うプログラム |
| 0582 | rpcrt4: 構造体の中のインターフェイス。Windows と同じく、本体は構造体の後に送る | 常に |
| 0583 | combase: グローバル インターフェイス テーブルの中のプロキシ、`CoGetStdMarshalEx`、`CoGetCallerTID`、呼び出し元のプロセス | 常に |
| 0584 | combase、ntdll: アプリのコンテナーの SID。アプリが起動した COM サーバーには渡さない | パッケージから起動したアプリ |
| 0585 | ole32: Windows ランタイムの基本インターフェイスのプロキシ（0563）の登録 | 常に |
| 0586 | kernelbase、kernel32: アプリの設定とフォルダー（`ApplicationData` の下の関数）、`SHCoCreateInstance` | 呼び出すプログラム |
| 0587 | wintypes: `PropertyValue` と `PropertySet` のクラス名、インターフェイス、変更の通知 | 常に |
| 0588 | windowscodecs: `CreateImageEncoder`（Direct2D の絵を保存する） | 常に |
| 0589 | win32u、user32: ポインターとしてのマウス（`EnableMouseInPointer`）。タッチとペンはない | 頼んだプログラム |
| 0590 | win32u、winex11: バンドの順に並ぶ窓。ウィンドウ マネージャーには `_WIN4WINE_BAND` で伝える | バンドのある窓（Windows 8 のシェルだけ） |
| 0591 | server: キーを押したとき、その前に起きたことをキーの状態に入れる（スタート画面で最初の文字が消えていた）。プロトコルは変わらない | 常に |
| 0592 | urlmon、uiautomationcore、combase、user32: アプリのライブラリが呼ぶ小さな関数（`ms-appx:` と `ms-appdata:` のアドレスなど） | 呼び出すプログラム |

### Windows 8.1 のシェルとアプリ（0593〜0604）

Windows 8.1 のスタート画面、画面を分ける表示、アプリの切り替え、検索と、「電卓」「アラーム」「サウンド レコーダー」を、Microsoft のプログラムのまま動かすためのパッチです。

| 番号 | 内容 | 有効になる条件 |
|---|---|---|
| 0593 | combase、ole32、msvcrt: アプリの窓のアパートメント、オブジェクトを自分のアパートメントで解放する、ハンドラー、クラスの表（作成が 3 倍速い） | 常に（アパートメントの種類はアプリだけ） |
| 0594 | ntdll、kernelbase、kernel32: パッケージの名前、アプリの一時停止と終了、バックグラウンドのイベント、`ReplaceFile` の属性、FLS のロック | 常に |
| 0595 | dcomp、dxgi、directmanipulation: 8.1 の XAML が描く面と図形、スクロール | DirectComposition を使うプログラム |
| 0596 | dwmapi、winex11: 隠れた窓のサムネイル、起動画面、クローク | コンポジターのあるセッション |
| 0597 | win32u、user32、server: アプリの前後と前面、シェルへの知らせ。DirectComposition の窓が `WM_PAINT` を失わない。プロトコルは変わらない | 外部シェル（`WM_PAINT` は常に） |
| 0598 | iertutil: `Windows.Foundation.Uri` の各部分（[wine-uwp](https://github.com/designgears/wine-uwp) から、LGPL-2.1） | 使うプログラム |
| 0599 | wintypes、threadpoolwinrt、windows.ui、geolocation: `UISettings`、`ThreadPoolTimer`、数の変換、`AsyncCausalityTracer` | 使うプログラム |
| 0600 | mmdevapi、msauddecmft、winegstreamer、windows.media.mediacontrol: アプリでの録音と再生 | 使うプログラム |
| 0601 | dwrite、uxtheme、gdi32: 左から右への上書き、題名の色、画面の倍率 | 常に |
| 0602 | 新しい小さな DLL（deviceaccess、timebrokerclient、systemeventsbrokerclient、efsutil、wsclient）と、8.1 のシェルが呼ぶ小さな関数。ライセンスの確認には答えない | 呼び出すプログラム |
| 0603 | wineboot: ログオン前のプレフィックスの更新では Run キーとスタートアップのプログラムを起動しない。`WIN4WINE_HIDE_UPDATE` があれば更新中の箱も出さない | win4wine のシェル |
| 0604 | shell32: Windows が登録した既知のフォルダーの説明（`FolderDescriptions`）を、プレフィックスの更新で書き換えない（Vista のスタート メニューの検索が落ちていた） | `WIN4WINE_SHELL=win7` |

### 窓の移動と、Windows 10 のアプリの土台（0605〜0610）

| 番号 | 内容 | 範囲 |
| --- | --- | --- |
| 0605 | win32u: タイトル バーが画面の上に出たまま動かせなくなるのを防ぐ。Aero Shake を Windows 7 の `uxtheme.dll` と同じ規則で見分け、WM に知らせる | タイトル バーは全プログラム、Shake は win4wine のシェル |
| 0606 | ntdll、server: ALPC のポート（wine-uwp by designgears から、LGPL-2.1）。svchost と sechost の、サービスが使う関数。要求はプロトコルの末尾に足し、版は変えない | ALPC を使うプログラム |
| 0607 | dcomp、directmanipulation: Windows 10 の XAML が使うインターフェイス、逆再生や一時停止のできるアニメーション | DirectComposition を使うプログラム |
| 0608 | dwrite: 両端揃え（`GetJustificationOpportunities` など）と、Windows 10 が使う関数。アラビア文字のカシーダはない | 自分で両端揃えをするプログラム |
| 0609 | wintypes: `ApiInformation` が `system32\WinMetadata` を調べて答える | Windows のメタデータがあるプレフィックス |
| 0610 | combase、kernelbase、user32、apisetschema: Windows 10 のアプリの DLL がインポートする関数 | 呼ぶプログラム |

### 上流の修正と、Aero の窓の動き（0611〜0623）

0611〜0617 は [mikuta0407/win4wine](https://github.com/mikuta0407/win4wine) の Wine のパッチを、このリポジトリのパッチの後に当たるように直して
まとめたものです。元のパッチの名前は各パッチの `Origin:` にあります。wineserver のプロトコルを変えるもの、大きな速度の最適化、
こちらに同じ働きのものがあるもの（タスク マネージャーの Linux のプロセス、wlanapi、pcwum など）は入れていません。

| 番号 | 内容 | 範囲 |
| --- | --- | --- |
| 0611 | ntdll、kernelbase、server、mountmgr: ドライブの種類とファイル システムなど | 常に |
| 0612 | user32、win32u、winex11: 複数のモニター、回転、抜き差し、メニュー | 常に、一部は win4wine のシェル |
| 0613 | conhost、rundll32: 本物の `console.dll` のプロパティ、メニュー、文字の大きさ、貼り付け、検索 | コンソール |
| 0614 | shell32、comctl32: 「ファイル名を指定して実行」から Linux のコマンド、`.desktop` のファイル | win4wine のシェル |
| 0615 | uxtheme、dwmapi: 枠の細部 | テーマ |
| 0616 | gdi32、win32u、dwrite: U+FFFF より上の文字、フォント、画像 | 常に |
| 0617 | 音、印刷、ole32 | 常に |
| 0618 | win32u、gdiplus、shell32: アルファのあるメニューの絵、斜めの `PlgBlt`、GDI+ の高品質の縮小（Windows 7 の gdiplus の出力から測ったもの）、番号のないアイコン | 常に |
| 0619 | user32、win32u、winex11、dwmapi: 窓が開く、閉じる、最小化する、戻ることと、タスク バーのボタンの位置をコンポジターに知らせる（`_WIN4WINE_TRANSITION`）。`GetWindowMinimizeRect` | Aero のあるセッション |
| 0620 | uxtheme、dwmapi、winex11: `DWMNCRP_ENABLED` の窓は、枠の無いスタイルでも Aero の枠（色、縁、丸い角、影）を持つ。DWM のサムネイルははじめから見える。Vista と Windows 7 の Alt+Tab の窓（`AltTab.dll`） | Aero のあるセッション |
| 0621 | win32u: 最小化や終了のあとにアクティブにする窓を探すとき、クローク（`Win4WineCloaked`）した窓を飛ばす。Windows 8 で最後の窓を閉じると、スタートの背景がデスクトップを隠していた | opt-in のセッション |
| 0622 | dwmapi、explorer、winex11: Aero プレビュー（`DwmpActivateLivePreview`、`DWMWA_DISALLOW_PEEK`、`DWMWA_EXCLUDED_FROM_PEEK`）、Win+Tab のフリップ 3D（`DwmpStartOrStopFlip3D`、`programs/explorer/flip3d.c`）、Aero スナップのガラスの予告。描くのはコンポジター（`bridge-wm/glass.c`） | Aero のあるセッション |
| 0623 | shell32: Windows Vista のシェルでは、名前で開くコントロール パネルの項目をその最初のカテゴリの下で開く（Windows 7 の「すべてのコントロール パネル項目」の 0 は Vista では「追加のオプション」）。クラスの無い .cpl の項目（`Microsoft.Mouse`、`Microsoft.Keyboard`、`Microsoft.DateAndTime` など）も `control /name` で開く。英語のプロパティ シートのタイトルは Windows と同じ「Mouse Properties」 |

### Windows 10 のスタート メニューと「設定」（0624〜0640）

Microsoft のスタート、アクション センター、「設定」、`sihost.exe` をそのまま動かすための Wine 側の仕組みです。配置と登録は
`w4w/internal/win7/immersive10.go`、取り出しは `w4w/internal/extractwin7/immersive10.go`、サービスとシェルのホストを始めるのは
`xp-explorer/helpers/w10-host.c` です。

| 番号 | 内容 | 範囲 |
| --- | --- | --- |
| 0624 | ntdll、server、svchost: CoreMessaging の使う ALPC（待てるポート、待たない接続、返事の要るメッセージとその解放） | ALPC を使うプログラム |
| 0625 | ntdll、server、kernelbase: 条件付きの ACE（条件は評価しない。拒否は効き、許可は何も与えない）、`RtlReportException` | 常に |
| 0626 | ntdll: MUI のファイルの一覧をロックしたままローダーを待たない（始まりで止まるプログラムがあった） | 常に |
| 0627 | rpcrt4、rpcss: `RpcServerInqCallAttributes`、オブジェクト ID のあるエンドポイント | RPC のサーバー |
| 0628 | combase、ole32: サービスにある Windows Runtime のクラス、サーバーのセキュリティ、`IForegroundTransfer`、切れたプロキシ、送られたメッセージの処理中の呼び出しの拒否（Windows と同じ） | COM を使うプログラム |
| 0629 | sechost: 条件付きの ACE の文字列、`LsaLookup*` のポリシーの関数、ID プロバイダー | 常に |
| 0630 | usermgrcli、rmclient、usermgr、van: Windows 10 のユーザーとリソースのマネージャーのクライアント。van は win4wine のネットワークのパネルを開く | Windows 10 のシェル |
| 0631 | kernelbase、twinapi.appcore ほか: アプリの寿命（`Psm*2`、`BiTerminateApplicationHostForUser`）とパッケージ、`SystemTimeToTzSpecificLocalTimeEx` | アプリ |
| 0632 | wintypes: `DataReader`、`DataWriter`、`ValueSet`、プロパティ セットの直列化、プロセスを越えるバッファー | 呼ぶプログラム |
| 0633 | shcore、iertutil、dwmapi ほか: Windows 10 のシェルが呼ぶ関数 | 呼ぶプログラム |
| 0634 | user32、win32u、server、winex11: シェルが管理する窓、アプリの枠の窓、`AllowSetForegroundWindow`（要求はプロトコルの末尾に足し、版は変えない） | Windows 10 のシェル、前面の権利は常に |
| 0635 | dcomp: Windows 10 のデバイス、一つの窓に二つのターゲット | DirectComposition を使うプログラム |
| 0636 | directmanipulation: 窓ごとにアクティブ化を数える（音量のパネルを閉じると落ちていた） | 常に |
| 0637 | netprofm: ネットワークの一覧の寿命 | 常に |
| 0638 | ntdll: スレッド プールの待機時間、通知の名前を作る・消す（ボイス レコーダーの録音と再生） | 常に |
| 0639 | avrt: `AvCreateTaskIndex` など | 常に |
| 0640 | deviceaccess: アプリのマニフェストにないデバイスは、たずねずに断る | 常に |
| 0641 | uxtheme: ガラスの枠の一部だけを描き直すとき（題名の変更、現れた縁）も、ガラスのまま描く | `WIN4WINE_COMPOSITION=1` |
| 0642 | ntdll: API セットの拡張（`ext-`）は、ホストの DLL があるときだけ「ある」と答える（Windows 8.1 のアプリが起動直後に終わっていた） | 常に |
| 0643 | netutils: コンピューターの名前を調べる・整える（「サービス」がほかのコンピューターを開くと落ちていた） | 常に |
| 0644 | sechost: 「Linux」という名前のコンピューターのサービスは systemd のもの | 外部シェルのセッション |
| 0645 | mmdevapi、winepulse: 装置はサウンド サーバーの本物だけ、既定の装置の選択、音を出している Linux のプログラム | 外部シェルのセッション |
| 0646 | winmm: ミキサーに音を出しているプログラムを出す、既定の装置を選ぶ（XP より前と NT の画面） | 外部シェルのセッション |
| 0647 | uxtheme: 背景と同じ絵を指すグリフを二重に描かない（音量ミキサーの装置名の横の矢印） | 版 4 のテーマ |
| 0648 | winex11: Wine の窓の移動をセッションの WM に渡さない（`_NET_WM_MOVERESIZE`） | 外部シェルのセッション |
| 0649 | shell32: `BHID_EnumItems` でフォルダーの項目を数える、`SHCreateItemWithParent`（サウンドの「テスト」が鳴らなかった） | 常に |
| 0650 | win32u、user32、winex11: 複数のディスプレイを Windows のコントロール パネルから並べ替える（出力ごとに決まった番号、メイン ディスプレイ、拡張、複製、切断、`SetDisplayConfig` と `QueryDisplayConfig`）。窓は Windows 7 と同じく自分のモニターについていく | 外部シェルのセッション |
| 0651 | winex11: 2 台目のモニターのタスクバー（`Shell_SecondaryTrayWnd`）を WM に任せる、ガラスのあるレイヤード ウィンドウの透明度（`DisplaySwitch.exe`） | 前半は Windows 7 系のシェル、後半は合成中のガラス |
| 0652 | comctl32: 隠れたタブ（状態 0x0004。Vista の「画面の設定」の空の「設定」タブ） | 常に |
| 0653 | ieproxy: `IUriRuntimeClass` などのプロキシ（Windows 10 のデスクトップの「ディスプレイ設定」「個人用設定」） | 常に |
| 0654 | dwmapi、shell32: Windows Vista の「ウィンドウの色とデザイン」に「透明感を有効にする」と選んだ色の印、「テーマの設定」に見本の窓が出る（dwmapi の 107 番、Background Thumbnail Generator、IActiveDesktop の壁紙） |
| 0655 | win32u: コンポジタ（`WIN4WINE_COMPOSITION`）の下では、重ねた窓の薄い画素を落とさない（Vista のスタートボタンの縁）。最小化のアニメーションの行き先は、タスクバーが答えなければ前の場所 |

## 並び順の考え方

まとまりは「opt-in の要らない修正 → XP の部品が呼ぶ API → 外部シェルの基盤 → bridge との連携 → ウィンドウ → 文字と画素 →
コントロール → uxtheme → Wayland のセッション → ReactOS のシェル → Windows 7 のシェル（API と Wine の修正 → 版 4 のテーマ →
セッション → 見た目 → Windows クラシック）→ Windows 7 のための仕組みを使う XP と ReactOS の細部」の順です。その後に、シェルを Linux の機能につなぐもの
（Wine 一般の修正（その 2）→ 外部シェルの窓 → ドライブ → ネットワーク ドライブと共有 → 印刷 → 設定を Linux へ → ReactOS の設定 →
音量 → ネットワーク接続 → Windows 7 のコントロール パネル → Windows 7 のユーザー アカウント → Windows 2000 のシェル → Windows Vista のシェル → Aero → Windows 8 のデスクトップ → Windows 8.1 のデスクトップ → Windows NT 4.0 のシェル → Windows NT 3.51 のシェル → Windows 10 のデスクトップ → Windows 2000 の細部（その 2）→ …… → タスク マネージャー → Windows Me 以前のシェル）を置いています。
同じまとまりの中では、後のパッチが前のパッチのコードを使う順にしてあります
（例: 0070〜0072 は 0069 の枠の描画を前提にしています）。新しいパッチもまとまりに合う位置に入れ、末尾に溜めません。
LunaticOS から取り込んだものは、表の最後の括弧に向こうの番号を書いています。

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
- 未改変の Wine 11.0 に、`.local/bin/w4w patch-state <ソース> wine/patches --apply` で全部当たることを確かめます。
- WoW64 のビルドでは PE のモジュールが i386 と x86_64 の両方になります。プロセスの間で受け渡す構造体は、handle の幅と
  大きさを固定してください（0034）。Unix 側の浮動小数点の結果は、32bit と 64bit で同じ丸めになるようにしてください（0033）。
- 新しいファイルを加えたときや、並びを整理した後は、新しいソースとビルドディレクトリで configure からビルドして確かめます。
  使い回したビルドディレクトリでは、Makefile の一覧の漏れや古いオブジェクトに気づけません。
