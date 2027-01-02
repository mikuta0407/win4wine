# Wine のパッチ

`wine/patches/` には、未改変の Wine 11.0（`wine/upstream.env` の commit）に当てるパッチがあります。パッチは分野ごとのフォルダーに置き、
当てる順番は `wine/patches/series` だけが持ちます（1 行が `フォルダー/名前.patch` で、上から順に当てます）。
当てるのは `wine/build.sh` で、実際の適用は `w4w patch-state` が行います（途中まで当たったソースにも、足りない分だけを当てます）。

パッチは名前（ファイル名から `.patch` を除いたもの。例: `uxtheme-theme-sys-color-index`）で指します。名前はフォルダーが違っても重ならず、
変えません。2026-12-27 までは 4 桁の番号を付けていました。番号と名前の対応表と、それより前の番号の付け直しは
[history/patch-history.md](history/patch-history.md) にあります。古い記録に出てくるパッチ番号は、そちらで読み替えてください。

## opt-in（`WIN4WINE_EXTERNAL_SHELL`）

XP のシェルのための変更は、環境変数 `WIN4WINE_EXTERNAL_SHELL` があるプロセスでだけ効きます。セッション（`session/supervisor.c`）と
prefix の補助ツールがこの変数を設定します。同じ Wine で普通の Windows のアプリを動かしても、挙動は変わりません。
パッチごとの範囲は、下の表の opt-in の欄にあります。

- 判定は `include-external-shell-check` が加える `include/wine/win4wine.h` の `win4wine_external_shell()` に 1 つにまとめています。
  ntdll は Rtl の関数で、wow64.dll（`wow64-external-xp-shell-native`）は ntdll の関数で同じ変数を読みます。
- opt-in なしで効くのは、文書化された Win32 の挙動の修正（`wine-fixes` のほとんど、`shell-base` の XP の部品が呼ぶ API（`services-xp-scm-readiness` など 7 本）、
  `uxtheme-parent-background-origin`、`uxtheme-classic-metrics-exports`、`uxtheme-display-properties-styles`、`uxtheme-negative-theme-margins`、
  `apphelp-advapi32-run-checks`、`uxtheme-export-ordinals`、`uxtheme-is-theme-active-by-policy`）、普通のアプリの見た目と動作を変えない
  `winex11-export-window-identity`・`user32-shell-hook-subscriptions`、`win7-shell` のうち Windows 7 のシェルが呼ぶ API と Wine の修正の多くと、
  版 4 のスタイルでだけ効くテーマの修正（`theme` の `uxtheme-msstyles-format-4` から `uxtheme-min-part-size` までの 7 本）です。
- `user32-external-session-request` と `user32-wineboot-external-ask-before-session-end` は `WIN4WINE_SESSION_REQUEST` があるときだけ効きます。
- `explorer-external-folder-shell` は、さらに `WIN4WINE_FOLDER_SHELL` があるときだけ効きます（フォルダーの窓をシェル自身の explorer に任せるセッションが設定します）。
- ReactOS のシェルのセッションは `WIN4WINE_SHELL=reactos` も設定します。`comctl32-external-themed-shell-controls` はそのとき、XP のための部品の差し替えをしません。
- 「XP のセッション」と書いたものは、`WIN4WINE_EXTERNAL_SHELL` があって `WIN4WINE_SHELL` が無いとき（XP のシェルのセッション）だけ効きます。ReactOS と Windows 7 のシェルには影響しません。
- `win7-shell` のうち Windows 7 のシェルのセッションと見た目のパッチの多くは、`WIN4WINE_EXTERNAL_SHELL` があって `WIN4WINE_SHELL=win7` のときだけ効きます
  （`server-external-stored-dacl` は wineserver が起動したときの環境で判断します）。シェルの種類の判定は、`include-external-shell-check` のヘッダーの `win4wine_shell()` 一つにまとめています。
  `uxtheme-external-win7-taskbar` はそのとき `uxtheme-external-taskbar-background` と `uxtheme-external-clock` の XP のための置き換えをしません。

## 一覧

見出しはフォルダーの名前です。表の中は `series` の順（当てる順）で、後のパッチが前のパッチのコードを使います。
フォルダーは分野を表すだけで、順番には関わりません。違うフォルダーのパッチが同じファイルを変えることもあります。
下の表の「opt-in」が「あり」のものは、上の環境変数があるときだけ効きます。
LunaticOS から取り込んだものは、内容の最後の括弧に向こうの番号を書いています。

### `wine-fixes`: Wine 一般の修正

文書化された Windows の挙動に合わせる修正と、Wine に足りなかった関数です。どのシェルにも、普通の Wine のアプリにも効きます。
LunaticOS から取り込んだもの、Windows 2000 のシェルのために足したもの（外字を含む）もここにあります。

| 名前 | 内容 | opt-in |
|---|---|---|
| `uxtheme-theme-sys-color-index` | uxtheme: GetThemeSysColor の色番号をテーマの色に対応させる | なし |
| `uxtheme-optional-font-dc` | uxtheme: GetThemeFont で DC を省略できるようにする | なし |
| `uxtheme-applied-system-font-size` | uxtheme: テーマの字体をシステムに文字の高さ（画素）で適用する | なし |
| `uxtheme-font-attribute-tokens` | uxtheme: 空白で区切ったテーマの字体の属性を読む | なし |
| `uxtheme-disabled-scrollbar-arrows` | uxtheme: 片側だけ無効にしたスクロールバーの矢印を無効の形で描く | なし |
| `uxtheme-empty-window-theme` | uxtheme: SetWindowTheme で空の文字列を受け付ける | なし |
| `uxtheme-shared-theme-images` | uxtheme: 共有のテーマ画像の読み込みと転送を 1 スレッドずつにする | なし |
| `win32u-nc-right-click-hit-test` | win32u: caption の右クリックを離した位置を WM_NCHITTEST で判定する | なし |
| `win32u-mouse-leave-over-other-windows` | win32u: TrackMouseEvent の追跡で、カーソルの下の窓をすべての窓から探す（上に重なった別の窓へ移ると WM_MOUSELEAVE。以前はデスクトップのアイコン一覧の上のタスクバーにカーソルがあっても追跡が終わらず、Windows 7 のシェルが待機中も毎秒 25〜175 回起きていた） | なし |
| `wineboot-skip-protected-startup-items` | wineboot: スタートアップ フォルダの隠しかつ system のファイル（フォルダの名前のための desktop.ini）を起動しない。Wine は隠しファイルごと列挙して desktop.ini をメモ帳で開き、prefix の更新（`wineboot -u`）の後で wineserver が終わらず、Windows 7 のシェルのセッションの準備が時間切れになっていた | なし |
| `ntdll-basic-information-zero-attributes` | ntdll: FILE_BASIC_INFORMATION の FileAttributes が 0 のときは属性を変えない（文書どおり。SetFileTime などがこう呼ぶ）。Wine は 0 を書き込み、時刻を設定しただけで隠し・system・読み取り専用の属性が消えた。Windows 7 のシェルは known folder の属性を付けた後に時刻を設定するので、Links の印が消えて desktop.ini が読まれなくなっていた | なし |
| `ntdll-unix-process-handles` | ntdll: Unix のプログラムを起動した後、実行ファイルのハンドルと現在のディレクトリの fd を閉じる。起動のたびに 1 つのハンドルと 2 つの fd が漏れていた（EeePC で 2 日後に xptray が 6224 個の fd を持っていた）（LunaticOS 0155） | なし |
| `dlls-window-property-cache` | dlls: 窓のプロパティが変わっていない間、GetProp をプロセスのキャッシュ（32 件）から答える。wineserver が窓の共有オブジェクトにプロパティの通し番号を持つ（サーバーのプロトコルが変わる）。サブクラス化したコントロールはメッセージのたびに GetProp を呼び、通知領域の 1 回の描き直しで 27 回のサーバー要求になっていた（LunaticOS 0156） | なし |
| `opengl32-batch-immediate-mode` | opengl32: immediate mode の呼び出し（glBegin〜glEnd の間の glVertex・glTexCoord・glColor など）をスレッドごとのバッファに溜め、まとめて 1 回の unix call で送る。WoW64 では呼び出しごとに 32bit と 64bit を行き来し、FSGSBASE の無い CPU では毎回システムコールになっていた（Half-Life Alpha で arch_prctl が毎秒 361,000 回から 10,000 回）。`WINE_OPENGL_BATCH=0` で無効（LunaticOS 0157） | なし |
| `ole32-clipboard-window-thread-exit` | ole32: OLE のクリップボードの隠し窓が、作ったスレッドと一緒に消えていたら作り直す。XP の explorer はフォルダの窓を閉じるときに OleFlushClipboard を呼ぶので、その後シェルのプロセスでコピーが効かず、貼り付けが灰色のままだった（LunaticOS 0161） | なし |
| `gdi32-uniscribe-script-cache-race` | gdi32: Uniscribe のフォントのキャッシュの一覧を、スレッドが競合しても壊さない。解放したキャッシュが一覧に残り、ロックを持ったまま例外になって、文字を描くほかのスレッドが止まっていた（ディスク イメージの取り出しで複数のフォルダの窓が描き直すと explorer が固まった）（LunaticOS 0165） | なし |
| `server-release-clip-on-thread-exit` | server: 前面のスレッドが終わったら、カーソルのクリップを解く（set_foreground_input と同じ）。マウスをつかんだままプログラムが終わると、winex11 のクリップ用の見えない窓がデスクトップの上に残り、クリックが届かなくなっていた（LunaticOS 0166） | なし |
| `shcore-reg-set-path-size` | shcore: SHRegSetPathA・W で、パスの大きさをバイト数（終端を含む）で書く。文字数をバイト数として渡し、パスの半分しか書かれていなかった（XP の shimgvw.dll が登録する画像ファイルのアイコンが「shimgv」になり、.jpg・.png・.bmp・.gif が不明なファイルのアイコンだった）（LunaticOS 0167） | なし |
| `msi-component-from-descriptor` | msi: MsiProvideComponentFromDescriptorA・W を実装する（stub だった）。MSI で入れたプログラム（Office XP など）の文書を explorer や「ファイル名を指定して実行」から開けなかった。足りないコンポーネントのその場のインストールはしない（LunaticOS 0191） | なし |
| `combase-surrogate-needs-appid` | combase: AppID の無いクラスには DLL サロゲートを起動しない。もう一方のレジストリの view を見ないプロセス（`wow64-external-xp-shell-native` で WoW64 と知らされない XP の explorer）は、失敗を返しつつ dllhost.exe を起動して残していた（Atom N550 で 11〜16 MB と約 1 秒の CPU）（LunaticOS 0192） | なし |
| `combase-32-bit-surrogate-from-64-bit` | combase: 64bit のプログラムが 32bit のサーバー（`CLSCTX_ACTIVATE_32_BIT_SERVER`、64bit の指定なし）を求めたら、32bit の側の登録のクラスを 32bit の代理（dllhost）で出す。Windows 7 のコントロール パネルの `IOpenControlPanel`（`DllSurrogate` の AppID を持ち、Windows でも SysWOW64 の dllhost で動く）がこれで作られ、「ディスプレイ」や「画面の解像度」に移れる。前は 64bit の側だけを探して「登録されていない」だった | すべて（64bit のプログラムが 32bit だけを求めるとき） |
| `win32u-menu-start-end-events` | win32u: メニューのループで EVENT_SYSTEM_MENUSTART と EVENT_SYSTEM_MENUEND を出す（文書どおり）。proxy がメニューを開いたまま固まったプログラムに気づけるようにする（その間はプログラムがマウスをつかんでいて、WM にクリックが届かない）（LunaticOS 0201） | なし |
| `ntdll-query-information-by-name` | ntdll: NtQueryInformationByName と FileStatLxInformation を足し、ファイルの Unix のモード・所有者・グループを答える（Windows 10 の API）。エクスプローラーの「Linux の列」が使う（LunaticOS 0160） | なし（無かったものを足すだけ） |
| `ntdll-run-encoding` | ntdll: RtlRunEncodeUnicodeString と RtlRunDecodeUnicodeString を実装する（stub で、アカウントの追加ウィザードが落ちていた）（LunaticOS 0180） | なし |
| `shcore-isos-editions` | shcore: `IsOS` が版を製品の種類とスイートのマスクから答える。どの NT でも Datacenter・Server・Professional などすべてに TRUE を返し、XP のロゴのスクリーンセーバーが残り物の「Whistler Data Center」の絵を出していた（`tests/os-edition.c`）（LunaticOS 0204） | なし |
| `uxtheme-theme-sys-metrics-of-handle` | uxtheme: `GetThemeSysColor` などの `GetThemeSys*` が、ハンドルの属するテーマ ファイルの値を読む（Windows と同じ）。XP の画面のプロパティは、これから当てるビジュアル スタイルを `OpenThemeDataFromFile` で開いてその 31 色を読み、`SetSystemVisualStyle` の後に `SetSysColors` と Control Panel\Colors に書く。Wine は当たっているテーマの値を返していたので、「Windows クラシック」から「Windows XP」に戻すとクラシックの色が書かれ、Luna でもダイアログやメニューが灰色のままだった。XP のシェルでは、DPI が 96 以外のときも XP と同じ値にする: `GetThemeSysFont96`・`GetThemeSysSize96`（序数 19・18）は 96 DPI の値（前は普通の関数に回していて、120 DPI で「Windows XP」を当てると題名のフォントが -21 になっていた）、`GetThemeSysFont` はスタイルのポイントをまず 96 DPI のピクセルにしてから広げ、`GetThemeSysSize` は DPI に合わせて広げる。スタイルの [SysMetrics] に無い寸法は、セッションの値ではなく XP の決まった値（サイズ変更の枠 1、ボタンの幅 18、メニュー バーの高さ 19）。`tests/theme-sys96.c` | なし（DPI は XP のシェル） |
| `gdi32-bidi-format-controls` | gdi32: ExtTextOutW の言語処理で、双方向の書式制御文字（LRM、RLM、埋め込み、分離）を描かない。Windows の LPK と同じ。Windows 7 の月のカレンダーが数字の前に入れる LRM が、Meiryo などの見える字形で出ていた | すべて |
| `comctl32-taskdialog-resource-title` | comctl32: タスク ダイアログの題名を文字列リソースから取るとき、LoadStringW の数えた長さだけ写す（文字列表の文字列は null で終わらない）。Windows 7 の「日付と時刻」のエラーの題名に、続く文字列がつながって出ていた | すべて |
| `comctl32-listview-tile-view` | comctl32: list view のタイル表示（`LV_VIEW_TILE`）。大きいアイコンの右にラベルと、項目の列（`LVIF_COLUMNS`、`LVM_SETTILEINFO`）の副項目を灰色で `cLines` 行。`LVM_[GS]ETTILEVIEWINFO` の大きさ・行数・余白、Explorer テーマの選択と hot。位置は Windows 7 の「サウンド」で測ったとおり。前は `LVM_SETVIEW` が失敗し、「サウンド」の一覧が欠けたアイコンだけだった。項目を足すたびに全体の配置をやり直さない（ヘッダーとスクロールバーは変わるときだけ設定し、幅は足した項目だけを測る。詳細表示の 1000 項目が 940 → 140 ms、並べて表示の 300 項目が 490 → 37 ms、`uxtheme-external-open-theme-without-server` と合わせて。`tests/list-add-items.c`） | すべて（Wine の comctl32 を使うプログラム） |
| `comctl32-vertical-trackbar-channel` | comctl32: 縦のトラックバーの `TBM_GETCHANNELRECT` を Windows と同じく横向きの座標（x と y を入れ替えたもの）で返す。Windows 7 の音量ミキサーはこれでメーターの大きさを決める。テストつき | すべて |
| `comctl32-propsheet-lastchanceapply` | comctl32: Common Controls 6 のプロパティ シートは「OK」と「適用」のあと各ページに `PSN_LASTCHANCEAPPLY` を送る（Windows 7 で測ったとおり）。Windows 7 の電源オプションの詳細設定はそのときだけ値を書く。前は送らず、変えても残らなかった | すべて（Wine の comctl32 6） |
| `comctl32-propsheet-fusion-context` | comctl32: `PSP_USEFUSIONCONTEXT` のプロパティ ページを、ページの活性化コンテキストで作る（前はプロセスのコンテキストで、rundll32 から開く Windows 7 の電源オプションの詳細設定の SysLink が無くシートがすぐ閉じた） | すべて（フラグを持つページ） |
| `comctl32-propsheet-frame-own-context` | comctl32: Common Controls 6 のプロパティ シートの枠を、6 自身のマニフェストの活性化コンテキストで作る（ページは呼び出し側のコンテキストのまま）。前は呼び出し側のコンテキストで作り、コンテキスト無しで PropertySheet を呼ぶ XP の desk.cpl では枠のタブが XP の comctl32 5 のものになり、XP の themeui が 6 のタブとして扱って落ちた | すべて（Common Controls 6。コンテキストに 6 が無い呼び出し側だけで変わる） |
| `user32-align-rects` | user32: `AlignRects`。主の矩形を原点に動かし、ほかの矩形もいっしょに動かす。フラグ 1 が無ければ 8 ドットの格子に合わせ、フラグ 2 が無ければ主の矩形に重なる・離れる矩形をいちばん近い辺に付ける。いつも TRUE（Windows 7 で測ったとおり）。前は FALSE を返すスタブで、Windows 7 の「画面の解像度」で選んでも「適用」が有効にならなかった | すべて |
| `user32-set-display-config` | user32: `SetDisplayConfig` が渡された構成（`SDC_USE_SUPPLIED_DISPLAY_CONFIG`）の各パスのソースのモード（大きさ、位置、色数、向き、新しい大きさにあればパスのリフレッシュ レート）を `CDS_TEST` で確かめ、`SDC_APPLY` なら `CDS_NORESET`（`SDC_SAVE_TO_DATABASE` なら `CDS_UPDATEREGISTRY` も）で置いてまとめて変える。`SDC_*` の定数も足す。前は何もしないスタブで、Windows 7 の「画面の解像度」の「適用」が何も変えなかった | すべて |
| `ntdll-rtl-registry-user` | ntdll: `RTL_REGISTRY_USER` を今のユーザーのキー（`\Registry\User\<SID>`）にする。Windows 7 の Display.dll は文字の大きさ（`LogPixels`）を `RtlWriteRegistryValue(RTL_REGISTRY_USER, ...)` で書く（Windows 7 では `HKCU\Control Panel\Desktop\LogPixels` に入る）。前は無いキー `\Registry\User\CurrentUser` を開いて失敗していた。テストつき | すべて |
| `combase-hbitmap-inproc-unmarshal` | combase: `HBITMAP_UserUnmarshal` がプロセス内の呼び出しのハンドルを、`HBITMAP_UserMarshal` が書いた 32bit の値として読む（前は 64bit で 8 バイト読んでバッファの外に出て、呼び出しが失敗した。Windows 7 の「システム」のページの評価の行が「取得しています」のままだった） | すべて |
| `wow64win-set-window-long-ptr` | wow64win: 32bit のプロセスの `SetWindowLongPtr` は、`GWLP_HINSTANCE` と `GWLP_WNDPROC` のほかは窓の追加のバイトに 4 バイト書く（32bit の Windows と同じ。前は 8 バイト書き、ダイアログの `DWLP_DLGPROC` が `DWLP_USER` を消して、XP のネットワーク接続のダイアログが落ちた） | WoW64 の 32bit のプロセス |
| `gdi32-uniscribe-fallback-baseline` | gdi32（Uniscribe）: 足りない文字を代わりのフォントで描くとき、その文字を文字列のベースラインにそろえる（TA_TOP と TA_BOTTOM でも）。前は文字列と同じ y に描き、edit コントロール（TA_TOP）では、日本語の XP のメモ帳の既定の FixedSys の横の日本語（MS ゴシック）が上にずれた | すべて（Uniscribe が代わりのフォントで描く文字だけ） |
| `dwmapi-composition-capable` | dwmapi: 非公開の序数 106 `DwmpIsCompositionCapable` を実装（Windows 7 で測った通り、S_OK と FALSE）。前はスタブで、Windows 7 の個人設定がシェルのコントロール パネルを落としていた | すべてのプログラム |
| `shlwapi-property-bag` | shlwapi: 残りの `SHPropertyBag_` 関数（SDK に記載あり）を IPropertyBag の上に実装。前はスタブで、Windows 7 の「ウィンドウの色とデザイン」（themeui）が rundll32 を落としていた | すべてのプログラム |
| `uxtheme-enum-theme-properties` | uxtheme: 序数 69 `EnumThemeProperties` を実装（名前と構造体は Microsoft の公開シンボルから、出力は Windows 7 で測った値と一致）。前は Wine のビルドが序数 69 を GetThemeMetric に割り当て、themeui が uxtheme の中で落ちていた。GetThemeMetric は名前でのみ公開。使用中ではない Windows 7 のテーマを開くと（設定の画面の見本など）、XP のテーマとして読んで落ちるのも直す（`tests/theme-file-class.c`） | すべてのプログラム |
| `oleaut32-expand-typelib-path` | oleaut32: タイプ ライブラリの REG_EXPAND_SZ のパス（「%SystemRoot%\system32\shgina.dll」）を Windows と同じく展開する。前は展開せず読めなかった（エラー 3） | すべてのプログラム |
| `user32-mui-icons` | user32: アイコンの無いファイルのアイコンを、その MUI ファイル（UI の言語、無ければ en-US）から取り出す（Windows 7 の icardres.dll はアイコンが MUI にだけある。コントロール パネルの「Windows CardSpace」のアイコン） | すべてのプログラム（アイコンが無く MUI があるファイルだけ） |
| `win32u-font-file-info` | win32u: GetFontFileInfo のパスと大きさを Windows と同じに（ドライブのファイルは DOS のパス、必要な大きさは NT のパスと終端の NUL まで。Windows 7 SP1 x64 で測定）。Windows 7 のフォント フォルダーの fms.dll はパスの長さをその大きさから取り、前は最後の 1 文字が欠けてフォントが見つからなかった | すべてのプログラム |
| `comctl32-treeview-checkbox-notify` | comctl32: チェック ボックスのあるツリー ビューで、チェックを変えたときに親へ NM_TVSTATEIMAGECHANGING、TVN_ITEMCHANGING/ITEMCHANGED を送る（Windows Vista 以降と同じ）。Windows 7 の「入力言語の追加」は、これが無いとチェックしても OK が押せなかった | すべてのプログラム |
| `ntdll-gsbase-restored` | ntdll: x86-64 で、16bit のプログラム（SimCity 2000 のセットアップ）が %gs を読み込んだ後も GS ベースを戻す。FSGSBASE の無い CPU（Atom N550）で落ちていた（LunaticOS 0206） | すべて（x86-64） |
| `comctl32-wizard-proptitle` | comctl32: PSH_PROPTITLE のウィザードと題の無いページで、XP と同じくページの題を窓の題にする（「ショートカットの作成」が「Wizard」だった）（LunaticOS 0213） | すべて |
| `riched20-empty-face-name` | riched20: EM_SETCHARFORMAT の CFM_FACE が空の名前なら、XP の RichEdit と同じく Arial にする（WordPad の新しい文書の書式バー）（LunaticOS 0214） | すべて |
| `riched20-line-spacing` | riched20: 段落の行間（`\sl`）を行の高さに反映する。「最小」「固定」は余りを文字の上に、倍数は下に付ける（XP の RichEdit で測定） | すべて |
| `riched20-cjk-line-breaks` | riched20: 日本語・中国語の文章を文字の間で折り返す。行頭・行末の禁則も XP の RichEdit と同じ | すべて |
| `user32-winhlp32-context-popups` | user32・comctl32・shlwapi・winhlp32: ダイアログの「?」・F1・右クリックの「ヘルプ」で、部品の説明を吹き出しで出す（WinHelp の HELP_WM_HELP と HELP_CONTEXTMENU、winhlp32 の PopupContext・PopupId・PopupHash）。日本語のヘルプファイルの文字化けも直す。ヘルプファイルが無ければ何も出さない | すべて |
| `msxml3-load-dispatch` | msxml3: load の引数に DOMDocument（IDispatch）を受け付ける（文書のとおり）。XP の「ネットワーク プレースの追加ウィザード」が転送のマニフェストを読む（LunaticOS 0217） | すべて |
| `msxml3-dtd-default-attributes` | msxml3: DTD が既定値を宣言する属性を、要素が持っていなくても要素の属性として返す（MSXML と同じ。libxml2 の `XML_COMPLETE_ATTRS`）。Windows 7 のワードパッドが設定の XML で `getQualifiedItem` が値の無い S_OK を返して落ちていた（`tests/msxml-dtd-defaults.c`） | すべて |
| `comctl32-wizard-watermark-repaint` | comctl32: Wizard97 のウィザードで、ようこそページの透かしの絵が次のページの横と下に残らないよう描き直す（LunaticOS 0218） | すべて |
| `urlmon-unc-intranet` | urlmon: ZoneMap の UNCAsIntranet（既定で有効）のとき、UNC のファイルの URL をローカル イントラネットにする。マイ ネットワークで `\\laptop\Public` が「インターネット」ではなく「ローカル ネットワーク」に並ぶ（LunaticOS 0219） | すべて |
| `combase-rpcss-cross-process-calls-one-surrogate` | combase, rpcss: 別のプロセスからの呼び出しには、オブジェクトを最初にマーシャルしたときの文脈（同じプロセスの別のアパートメント）ではなく、別のプロセスの文脈で返す（Windows と同じ。HBITMAP がハンドルだけで渡り、Windows 7 の個人設定のテーマの絵が黒かった）。rpcss は DLL サロゲート（`REGCLS_SURROGATE`）の登録を一度で外さず、同時の起動はクラスごとの名前付きミューテックスで最初のサーバーを待つ（テーマごとに dllhost.exe が起動して残っていた） | すべて（別のプロセスに渡ったオブジェクトへの呼び出し、ローカル サーバーと代理の起動） |
| `comctl32-listview-early-positions` | comctl32: 最初に描く前に `LVM_SETITEMPOSITION` で置いた項目の位置を保つ（Windows 7 と同じ。参照機で、表示する前に置いた位置が描いた後も同じだった）。前は最初の描画で全部の項目を並べ直し、Windows 7 の「デスクトップ アイコンの設定」の 5 つのアイコンが 1 行に並んでいた | すべて（描く前に位置を決めるリスト ビュー） |
| `user32-wallpaper-pictures` | user32: ビットマップでない壁紙（JPEG など WIC が読む画像）も表示する（Vista 以降の Windows と同じ。記載あり）。Windows 7 の「デスクトップの背景」は選んだ画像を TranscodedWallpaper.jpg にして壁紙にし、デスクトップが単色のままで、選んだときのプレビューも出なかった | すべて（.bmp でない壁紙。ビットマップは前のとおり） |
| `uxtheme-v4-documentation` | uxtheme: 形式 4 のテーマ（Windows Vista と 7）の `GetThemeDocumentationProperty`。RMAP リソースの documentation クラスから、uxtheme.h が定める 4 つの名前（ThemeName、DisplayName、ToolTip、author）だけを答え、ほかは ERROR_UNKNOWN_PROPERTY（参照機の Windows 7 と同じ。`tests/theme-documentation.c`）。前は形式 4 に無い themes.ini を読もうとして落ち、Windows 7 の個人設定が Aero のテーマを当てると閉じていた | すべて（形式 4 のテーマ） |
| `kernelbase-indirect-string-environment` | kernelbase: `SHLoadIndirectString` のモジュールのパスの環境変数を展開する（「@%systemroot%\system32\main.cpl,-1020」）。Windows 7 の「マウスのプロパティ」がポインターの配色の名前をこれで読み、名前が空で「 (システム設定)」だけが並んでいた | すべてのプログラム（「%」のあるパスだけ。前は失敗していた） |
| `win32u-screen-saver-secure` | win32u: `SPI_GETSCREENSAVESECURE` と `SPI_SETSCREENSAVESECURE`（記載あり。`HKCU\Control Panel\Desktop` の `ScreenSaverIsSecure`）。Windows 7 の「スクリーン セーバーの設定」の「再開時にログオン画面に戻る」が読み書きし、前は失敗して変更が残らなかった | すべてのプログラム |
| `user32-ordinal-2000` | user32: 序数 2000（Windows 7 の user32 の名前の無いエクスポート。Windows 7 の shell32 がインポートする）。引数無しで TRUE を返す。参照機ではどのテーマでも、壁紙があっても無くても TRUE で、デスクトップのリスト ビューは透明のまま（`tests/desktop-listview.c`）。前は winebuild がこの序数を `LoadIconA` に振っていて 0 が返り、壁紙の無いテーマの後はデスクトップが単色のリスト ビューになり、壁紙のあるテーマにしても壁紙が出なかった（デスクトップのプロセスで shell32 のインポートを記録して見つけた） | すべてのプログラム（序数をインポートするのは Windows 7 の shell32 だけ） |
| `user32-expand-icon-file-names` | user32: アイコンのファイル名の環境変数を展開してから探す（`%SystemRoot%\system32\...`）。参照機の Windows 7 では `ExtractIconExW` と `PrivateExtractIconsW` がそのままの名前でアイコンを返す（`tests/expand-paths.c`）。Windows 2000 の「プログラムのアクセスと既定の設定」などのアイコンが一般のものになっていた | すべてのプログラム |
| `setupapi-addreg-view-flags` | setupapi: AddReg と DelReg が `FLG_ADDREG_64BITKEY`（0x1000）と `FLG_ADDREG_32BITKEY`（0x4000）のレジストリのビューに書く（Windows と同じ）。32 ビットのプロセスが INF を処理すると、すべて Wow6432Node に入っていた。Windows 2000 の prefix がセットアップの INF から取る既定値（IniFileMapping など）が 64 ビットのビューにも入り、「画面のプロパティ」で選んだスクリーン セーバーが system.ini でなく利用者のレジストリに入り、セッションが起動する。DelReg の行は、ほかのフラグにかかわらず値を消す（Windows 2000 で測った。Wine は `FLG_ADDREG_DELREG_BIT` の無い行を飛ばし、Windows 2000 と XP の font.inf が前の LogPixels を消せず、DPI が変わらなかった） | すべてのプログラム（フラグの無い行は今までどおり） |
| `win32u-enumerate-linked-charsets` | win32u: 1 つの文字セットを列挙するとき、フォントのシステム リンク（FontLink\SystemLink）がくれる文字セットでもそのフォントを返す（日本語の XP SP3 で測った Windows と同じ。Tahoma は日本語のコード ページを持たないが、SHIFTJIS_CHARSET を指定すると Tahoma の標準と太字が返る。DEFAULT_CHARSET では今までどおり自分の文字セットだけ）。Windows 2000 の「画面のプロパティ」が、既定の配色「Windows スタンダード」（日本語の Tahoma）を選ぶたびに「言語設定に不適切なフォント」と警告していた | すべてのプログラム（DEFAULT_CHARSET の列挙は今までどおり） |
| `user32-loadtransparent-rle` | user32: `LoadImage` の `LR_LOADTRANSPARENT` が、ランレングス圧縮（BI_RLE8、BI_RLE4）のビットマップの最初の画素を、最初のランの色（絶対モードならその最初の画素）として読む（Windows と同じ）。前はビットの最初のバイト（ランの長さ）を画素として読み、ほかのパレットの色を置き換えていた。Windows 2000 の「システムのプロパティ」の「全般」のコンピュータの絵（RLE4、背景はマゼンタ。`LR_LOADTRANSPARENT` と `LR_LOADMAP3DCOLORS` で読む）が、マゼンタの四角の上に出ていた | なし |
| `urlmon-shell-zone-names` | urlmon: 標準のゾーン（0〜4）の名前と説明を、Windows と同じくレジストリから返す。prefix がメディアの urlmon.dll の名前を入れる（Windows 2000・XP は REGINST、Windows 7 は urlmon.dll.mui）。前は Wine の訳（「マイ コンピューター」「制限済みサイト」）で、インターネット オプションの名前が XP・Windows 7 と違っていた | Windows 2000・XP・Windows 7 のシェル（ReactOS と素の Wine は Wine の訳） |
| `user32-listbox-setfont-integral-height` | user32・comctl32: WM_SETFONT で、高さを項目の整数倍にするリスト ボックスを新しい項目の高さに合わせ直す（XP で測った動き）。前はシステム フォントの 18 px のままで、Windows 2000 の「日付と時刻」の空の AM/PM 欄が時刻の枠の下に白くはみ出していた | 常に（Windows と同じ動き） |
| `opengl32-single-buffered-front-present` | opengl32: glDrawBuffer を呼ばない単一バッファのコンテキストは前面バッファに描くとみなし、glFlush で画面に出す（Windows と同じ）。前は何も表示されず、Windows 2000 の「3D パイプ」が真っ黒だった（XP のものはダブル バッファで、影響なし） | 常に（Windows と同じ動き） |
| `win32u-sizing-from-pointer` | win32u: ウィンドウのサイズ変更で、各段の四角形をポインタが枠をつかんだ所から求める（WM_SIZING が前の段に返した四角形からでなく。WM_MOVING は前の四角形を引き継ぐ。XP で測った動き）。また、作業領域の外にあるウィンドウ（タスク バーなど）はポインタを作業領域の外へも動かせる。前は行単位で高さを決めるタスク バーがゆっくりのドラッグで高くならず、低くはまったくならなかった（Windows 2000 と XP）。yuyukkuri さんの PR #14 の 0214 が見つけた問題 | 常に（Windows と同じ動き） |
| `win32u-gradient-fixed-step` | win32u: GradientFill の長方形のグラデーションを、Windows と同じく 16.16 の固定小数点で切り捨てた刻みで進める（XP で 6 本・1271 ピクセルを測り、すべて一致）。前は正確な補間で、ところどころ 1 明るかった。PR #14 の 0180・0201 が見つけた問題 | 常に（Windows と同じ動き） |
| `user32-icon-color-count` | user32: 同じ大きさ・同じ深さのアイコンの画像のうち、カラーでは色数（bColorCount）の多いほう、モノクロでは少ないほうを選ぶ（順番によらない。XP で 36 通り測って一致）。前は先にあるほうで、フリーセルの 8 色の画像が選ばれていた。PR #14 の 0176 が見つけた問題 | 常に（Windows と同じ動き） |
| `user32-icon-shrink-average` | user32: アイコンを縮めるとき、元の画素の面積で重みを付けた平均にする（2:1 では XP と全画素一致）。前は BLACKONWHITE の伸縮で色がつぶれ、32×32 しかないフリーセルやマインスイーパの小さいアイコンが黒い影になっていた。yuyukkuri さんの PR #14（拡大は変えない） | 常に（Windows と同じ動き） |
| `win32u-caption-gradient-edges` | win32u: クラシックのタイトル バーのグラデーションを、アイコンの後ろの単色をバーの高さの幅にし、ボタンの手前 2 ピクセルまで伸ばす（XP で SetWindowTheme で測り、PR #14 の 0177 の Windows 2000 の測定とも一致）。前は両端が 2 ピクセル左だった | 常に（Windows と同じ動き） |
| `gdi32-eudc` | gdi32、win32u、wow64win: EnableEUDC で、そのプロセスの ANSI コード ページに登録された外字のフォント（HKCU\EUDC、SystemDefaultEUDCFont）を読み込む。無効にして有効にすると、同じファイルでも読み直す（外字エディタで保存した形がそのプロセスに出る。PR #14 の 0203）。GetEUDCTimeStamp(ExW) を足す。前は EnableEUDC が FALSE を返すだけで、外字エディタが保存で「EnableEUDC() Error」になった（yuyukkuri さんの PR #14 の 0185） | 常に（登録された外字のフォントがあるときだけ働く） |
| `win32u-eudc-glyph-substitution` | win32u: U+E000〜U+F8FF の文字を外字のフォントで描く（基のフォントのセルの高さに合わせ、外字の無い点は基のフォントのまま）。描画、幅、ABC 幅、文字列の幅が同じ置き換えを通る。初期化は pthread_once（PR #14 の 0190） | 常に（同上） |
| `comctl32-treeview-width-after-custom-draw` | comctl32: ツリー ビューの項目のカスタム描画（CDDS_ITEMPREPAINT）の後、文字の幅が測り直しのために消されていれば測り直す。Windows 2000 の素の SP4 の管理コンソール（MMC 1.2）はそこで項目のコールバックの文字を求め、Wine はそれで幅を消すので、文字が 4 ピクセルの枠に描かれ、コンピュータの管理とイベント ビューアのツリーに名前が出なかった | — |
| `win32u-drawcaptiontemp-pushed-dither` | win32u: DrawCaptionTemp の DC_INBUTTON と DC_ACTIVE（押されたボタン）を、DC の文字色と背景色によらず、ボタンの面とハイライトの色の市松で塗る。Windows 2000 のタスク バーはタブ コントロールのオーナー描画で、作業中のボタンをこれで描くが、DC にはタブ コントロールの面の色と黒が入っていて、Wine では無地の灰色になっていた（Windows 2000 SP4 の VM で、DC の色を 4 通りに変えても同じ市松になることを確かめた） | — |
| `kernelbase-compare-string-stop-on-null` | kernelbase: CompareString の NORM_STOP_ON_NULL（0x10000000）で、それぞれの文字列を長さの中の最初の null で終える（XP SP3 と Windows 7 SP1 で測った Windows と同じ）。前はフラグを受け付けて無視し、null の後ろのバイトまで比べていた。XP と Windows 7 の shlwapi の StrIsIntlEqual がこのフラグで比べる（XP のスタートメニューは UserAssist の値の名前をこれで調べる） | なし（Windows と同じ動き） |
| `win32u-scroll-corner-size-grip` | win32u, user32, uxtheme: スクロールバーの角のサイズ グリップ。サイズ変更できる窓の右下の角（子の窓は親のクライアントの角に届くとき）に、Windows と同じグリップを描き、当たり判定を HTBOTTOMRIGHT にする（子のグリップはトップレベルの窓の大きさを変える）。`WS_EX_LEFTSCROLLBAR` では左下に反転して描き、当たり判定は Windows 7 で HTBOTTOMLEFT、Windows 2000 と XP で HTHSCROLL（XP のスタイルは左にグリップを描かない）。DrawFrameControl のグリップも Windows と同じ形（4〜48 ピクセルで Windows 2000・XP・7 の実機と画素で一致）。前は角を 1 ピクセル狭く塗るだけで、グリップを押しても何も起きなかった | XP・Windows 7・Windows 2000 のセッション |
| `server-hook-counts-removed-hooks` | server: 連鎖の実行中に外したフックを、スレッドの終わりにもう一度数から引かない。スレッドのフックの数が負になって wineserver が assert で止まり、セッションの終わりにまだ書き出していないレジストリの変更が消えていた（「画面のプロパティ」でフォント サイズを変えて再起動すると元に戻っていた） | すべてのプログラム |
| `user32-themed-caption-button-widths` | user32, uxtheme: ビジュアル スタイルが有効な間、プログラムに返すキャプション ボタンの幅をスタイルから決める。XP は SM_CXSIZE・SM_CXSMSIZE と NONCLIENTMETRICS の iCaptionWidth をスタイルのキャプションの高さと小さいボタンの幅に（XP の実機で、96 DPI で 25 と 17、120 DPI で 31 と 21）。Windows 7 は SM_CXSIZE と iCaptionWidth をキャプションの高さとスタイルの閉じるボタンの画像（28x17）の比で、SM_CXSMSIZE を小さいキャプションの高さと小さい閉じるボタンの画像で（Windows 7 ベーシックの実機で 35 と 20。設定した幅によらない）。「個人設定」でテーマを選ぶと幅が 21 になり、Windows 7 ベーシックのボタンが四角くなっていた。ツール ウィンドウも XP と Windows 7 の実機と同じく、小さいキャプションと枠と閉じるボタン（XP の Luna で 13x13、Windows 7 で 16x16）をスタイルで描き、角は四角、アイコンは描かない。閉じるボタンの当たり判定もその大きさに合わせ、残りのキャプションは HTCAPTION（前はクラシックのグラデーションのキャプションと枠で、XP では大きい閉じるボタンの絵が乗り、当たり判定は幅 25 px）。保存した値はそのままで、uxtheme の Classic* の関数はそれを返す | XP と Windows 7 のセッション |
| `comdlg32-item-dialog-default-title` | comdlg32: `IFileDialog::SetTitle` に空の題名を渡されたら、既定の題名（「開く」「名前を付けて保存」「フォルダーの選択」）にする。.NET の Windows フォームは題名を決めないプログラムでも空の題名を渡すので、タイトルバーが空だった。題名を決めない保存のダイアログも「保存」ではなく「名前を付けて保存」 | なし |
| `oleacc-std-accessible-proxy` | oleacc: `CreateStdAccessibleProxyA/W`（窓のクラスの代わりに、渡されたクラスの標準のアクセシブル オブジェクトを作る）。前はスタブで、検索コンパニオンの吹き出しを描く srchctls.dll が呼ぶと XP Explorer が落ちた | なし |
| `browseui-autocomplete-class` | browseui: オートコンプリートのクラスを頼まれたら shell32 のものを渡す。XP Explorer の prefix は、このクラスを XP と同じく browseui.dll に登録する（XP の検索の入力欄が使う）。ほかのプログラムは今までどおり Wine のオートコンプリートになる | そのように登録した prefix |
| `ntdll-query-registry-table-end` | ntdll: `RtlQueryRegistryValues` の表を、名前が何でも、関数がなく SUBKEY・DIRECT のフラグもない項目で終える（XP で測った）。XP の query.dll は最後の項目の名前を入れないので、含まれる文字列での検索が例外で終わり、何も見つからなかった | なし |
| `win32u-registry-link-reopen` | win32u: 既にあるレジストリのリンクを付け替えるとき、リンク先ではなくリンクそのものを開く。前は主モニターを抜くと、残ったモニターの位置と大きさとして抜いたモニターのものを読み、タスクバーが元の位置に残った | なし |
| `winex11-unplugged-primary` | winex11: 抜かれたモニターの CRTC（消されるまで残る）を主モニターと見なさない。前はモニターの一覧を読めず、`WM_DISPLAYCHANGE` も届かなかった | なし |
| `winex11-wm-state-deleted` | winex11: 読む前に消された `WM_STATE` を、窓の状態と受け取らない。前は、Linux の窓をいくつも同時に元に戻すと、枠の無い窓がよく残った | なし |
| `kernelbase-replacefile-keep-attributes` | kernelbase: `ReplaceFile` で入れ替えたファイルに、元のファイルの属性を残す（Windows 7 SP1 で、隠し・システム・一時の組み合わせを測った。`tests/replace-attributes.c`）。前は新しいファイルの属性になり、Windows 7 のシェルが隠しの一時ファイルに書いて入れ替えるショートカット（「新規作成」の「ショートカット」）が見えなくなっていた | すべてのプログラム |
| `server-keep-window-dpi` | server: プログラムを起動するたびに画面全体が描き直されることがあるのを直す。ドライバーがデスクトップの大きさを DPI なしで設定すると、サーバーが DPI を 0 と覚え、次のプログラムには大きさが 0 に見えて、また設定し直していた。起きるかどうかはセッションの起動の順番による | なし |
| `win32u-track-mouse-leave-over-other-window` | win32u: TrackMouseEvent を頼まれたとき、カーソルが別の窓の上にあれば、すぐに WM_MOUSELEAVE を送る。`win32u-mouse-leave-over-other-windows` でカーソルの下の窓をすべての窓から探すようにした後、「追跡する窓の中にいない」の判定が当たらなくなっていた。Windows 7 のスタートボタンから素早く離れたときや、重いときにスタートメニューを閉じた後、ボタンが光ったままになっていた | なし |
| `quartz-vmr7-null-notify` | quartz: VMR-7 の既定のサーフェス アロケーターで `AdviseNotify(NULL)`（通知の解除）を受け付ける。XP の Windows Media Player 9 が動画を開く途中で呼び、NULL を読んでどの動画でも落ちていた | なし |
| `quartz-graph-built-by-other-thread` | quartz: スレッドを持たないグラフ（`CLSID_FilterGraphNoThread`）に、作ったのと別のスレッドからフィルターを足すとき、スレッドを持つグラフと同じ共有のスレッドでフィルターを作る。Windows 2000 の Windows Media Player はすぐ終わるスレッドでファイルを開くので、映像の窓が一緒に消え、白い四角だけが見えていた | なし |
| `quartz-late-cant-cue` | quartz: フィルターが一時停止の後になって「頭出しできない」（`VFW_S_CANT_CUE`）と答えたときも、グラフを始める。前は待つのをやめるだけで始めず、XP の Windows Media Player 9 で MP3 と WMV が「再生中」のまま 0 秒から進まなかった | なし |
| `ole32-single-writer-storage` | ole32, coml2: 書き手 1 つで読み手を許す直接モードの複合ファイル（`STGM_DIRECT_SWMR`）の作成と `IDirectWriterLock` を実装する。Windows 7 の付箋がこのファイルを作れず、起動してすぐ終わっていた（結果は Windows 7 と 2 プロセスのプローブで比べた） | なし |
| `kernel32-unregister-recovery-callback` | kernel32: `UnregisterApplicationRecoveryCallback` を実装する（S_OK を返すだけ。登録のほうも何もしない）。Windows 7 の付箋が、閉じるときに落ちていた | なし |
| `msdrm-window-protected` | msdrm: `DRMIsWindowProtected` を実装する（保護された窓は無いと答える）。Windows 7 の Snipping Tool が、切り取った直後に落ちていた | なし |
| `win32u-surrogate-pairs` | win32u, winex11, gdi32: サロゲート ペア（U+10000 以上の文字）を 1 文字として幅を計算し、描く。前は半分ずつフォントを引いて、必ず「□□」になっていた（ファイル名の「𠮷」、Windows 7 の電卓の「1/x」のキー）。フォントに無い文字は「□」1 つになる | なし |
| `kernelbase-get-file-mui-path` | kernelbase: `GetFileMUIPath`（ファイルの言語別ファイルの場所）を実装する。前はスタブ。Windows 7 の管理コンソールが、使う言語のコンソール（`ja-JP\services.msc`）を開くのに使う。87 通りの呼び出しで Windows 7 と同じ結果 | なし |
| `services-query-failure-actions` | sechost, services: サービスの「回復」の設定の問い合わせに「なし」と答える。前は失敗し、Windows 7 の「サービス」でプロパティが開かなかった。設定の保存と実行は、前と同じくしない | なし |
| `shell32-link-window` | shell32: 序数 258・259（`LinkWindow_RegisterClass`・`LinkWindow_UnregisterClass`）で、リンク付きの文字のコントロール「Link Window」を登録・解除する（comctl32 6 の SysLink を別名で使う）。前は登録せずに TRUE を返し、XP のスクリーン キーボードの最初の説明とバージョン情報が「ダイアログが作成できません」になっていた | なし |
| `comctl32-syslink-other-attributes` | comctl32: SysLink のリンクに `href` と `id` 以外の属性があっても、リンクとして扱う | なし |
| `win32u-drawcaptiontemp-return` | win32u: `DrawCaptionTemp` が、文字（DC_TEXT）が幅に収まるかどうかを返す（収まらなければ FALSE）。前は常に FALSE で、Windows 2000 のタスク バーがどのボタンも「題名が切れている」とみなしていた（Windows 2000 SP4 の VM と同じ値になることを `tests/drawcaptiontemp-return.c` で確かめた） | なし |
| `advapi32-installapplication` | advapi32: `InstallApplication`（グループ ポリシーで配布されたソフトを入れる公開 API）が、配布が無いときの `CS_E_PACKAGE_NOTFOUND` を返す（Windows 7 で `tests/install-application.c` の値と同じ）。前は未実装で、Windows 7 の Explorer が、関連付けのないファイルを開くと落ちていた | すべて |
| `kernelbase-user-classes-root` | kernelbase: `HKEY_CLASSES_ROOT` に、利用者の `HKCU\Software\Classes` を `HKLM\Software\Classes` に重ねて見せる（文書どおり）。読み取りと一覧は利用者のものが先、値は利用者のキーがあればそこへ、新しいキーは `HKLM` へ書く。前は `HKLM` だけで、Windows 7 の「この種類のファイルを開くときは、選択したプログラムをいつも使う」が次から効かなかった。COM のクラスの検索は `combase-ole32-user-classes`（`tests/classes-root.c` の結果が Windows 7 と同じ） | すべて |
| `combase-ole32-user-classes` | combase・ole32: 利用者だけに登録された COM のクラス（`HKCU\Software\Classes`）も使う。前は `HKLM` だけを自分で開いていた。レジストリの関数に任せる（`kernelbase-user-classes-root`）。Windows Vista 以降は、昇格した管理者のプログラムには利用者の分を見せないが、ここでは区別しない | すべて |
| `comctl32-dsa-deleteitem` | comctl32: `DSA_DeleteItem` の戻り値を TRUE / FALSE にし、余りが増分を超えたときだけ、増分ずつ縮める。空になった配列のメモリは残る（`tests/dsa.c` の値が XP と同じ）。前は最後の項目を消すと大きさ 0 に縮め、その項目をまだ読む XP の shell32 が、関連付けのないファイルの「一覧からプログラムを選択する」で落ちていた | すべて |
| `shell32-shell-link-data-blocks` | shell32: ショートカット（.lnk）を保存しても、読んだ追加データのブロックとフラグを残す。相対パスをフラグなしで書いてファイルを壊す不具合も直す。`IShellLinkDataList` の追加・取得・削除・SetFlags を実装（XP SP3 と Windows 7 SP1 で測定。`tests/link-blocks.c`） | すべて |
| `quartz-reuse-spare-filters` | quartz: フィルターの自動接続で、あるピンにつながらなかったフィルターを捨てず、次のピンで使い回す（XP SP3 で測定。`tests/graph-callback.c`）。XP の Windows Media Player 9 は最初に作られた映像レンダラーを覚えるので、作り直すと Cinepak などの AVI が音声だけになっていた | すべて |
| `ddraw-surface-desc-without-draw-texture` | ddraw: `SetSurfaceDesc` で 8 ビットなど描画に使えない形式にしても失敗しない（作成のときと同じ扱い）。XP の Windows Media Player 9 の視覚エフェクトが真っ黒だった | すべて |
| `winegstreamer-avi-decoded-formats` | winegstreamer: GStreamer がデコードする AVI の映像（MPEG-4 v2・Xvid・H.264・Motion JPEG など）を、I420 のほかの形式でも提示する。Windows Media Player の映像レンダラーは I420 を受け取らず、音声だけになっていた。ファイルの中で無圧縮の映像は、Windows と同じく 1 つの形式だけ | すべて |
| `services-query-dependencies` | services・sechost: `QueryServiceConfig` が、サービスの依存関係を返す（いつも空だった） | すべて |
| `wbemprox-service-dependencies` | wbemprox: サービスの依存関係を WMI で答える（`Win32_DependentService`、`ASSOCIATORS OF` の `AssocClass`・`ResultClass`・`Role`）。`IWbemServices` を別のスレッドに渡せる。Windows 7 の「サービス」のプロパティの「依存関係」タブが使う | すべて |
| `kernelbase-PathIsValidChar-letters` | kernelbase: `PathIsValidCharA`・`PathIsValidCharW` が、英字（A〜Z、a〜z）にはどのクラスでも 1 を返す（Windows 8.1 で測った。`tests/path-valid-char.c`）。前はクラスの値そのもの（484 なら 484）を返し、クラス 0 では 0 だった。Windows 8.1 の shell32 はパスの文字ごとに 484 で呼び、1 を待つ | すべて |
| `server-dump-deleted-keys` | server: SIGHUP で書き出すオブジェクトの一覧に、開いたまま削除されたレジストリのキーがあっても落ちない。セッションを強制終了したとき（`loginctl terminate-session` など）に wineserver が落ちていた | なし |
| `comdlg32-documents-folder` | comdlg32: ファイルのダイアログは、作業フォルダーに選んだ種類のファイルが無ければ「マイ ドキュメント」で開く。前はどの種類でも（「すべてのファイル」でも）見ていたので、メモ帳の最初の「名前を付けて保存」がホームで開いた（LunaticOS L0052） | なし |
| `ntdll-battery-energy-units` | ntdll: 容量を Wh で報告する電池（sysfs の `energy_full`、`energy_now`、`power_now`。ThinkPad やレッツノートなど）の残量を読む。前は `charge_*` だけを読み、こうした電池は `GetSystemPowerStatus` でいつも 100 % だった | すべて |
| `kernelbase-GetOsSafeBootMode` | kernelbase: `GetOsSafeBootMode` を足す。通常の起動と同じく 0 を書いて TRUE を返す（Windows 8.1 で測った。`tests/safe-boot-mode.c`）。前は無く、Windows 8.1 の explorer が起動のときに呼んで止まっていた | すべて |
| `win32u-track-mouse-leave-transparent-child` | win32u: WM_NCHITTEST に HTTRANSPARENT を返す部分へマウスが移ったとき、子の窓に WM_MOUSELEAVE を送る。親の窓が TrackMouseEvent を頼んでも、子の追跡を黙って消さない。XP のタスクバーのボタンから空いた所を通って素早く離れると、ボタンが光ったままになり、その後も毎回残っていた | `tests/track-mouse-leave.c` |
| `win32u-caption-icon-and-pushed-colors` | win32u: 大きいアイコンだけを設定した窓の題名の帯に、そのアイコンの 16x16 の絵を使う（前は大きい絵を縮めていた。タスク マネージャーなど）。DrawCaptionTemp の押されたボタンは、面とハイライトの色を 1 ピクセルずつ交互に塗る（前は 2 つの色の OR で、暗い配色で違う色になった）。窓もアイコンも無ければアイコンを描かない。Windows 2000、XP、7 で測った | `tests/win2k-looks.c` |
| `user32-mdi-title-created-maximized` | user32: 最大化した状態で作られた MDI の子の窓の題も、親の窓の題に入れる（「プログラム - [文書]」）。Windows 2000、XP、7 と同じ | `tests/win2k-looks.c` |
| `comctl32-status-bar-move-repaint` | comctl32: 窓の大きさに合わせて動いたステータス バーの、元の場所を描き直す（前はタスク マネージャーなどで、窓を広げると跡が残った）。Windows 2000 と XP と同じ | `tests/menu-owner-draw.c` |
| `propsys-PSPropertyBag_ReadDWORD` | propsys: `PSPropertyBag_ReadDWORD` を足す。`IPropertyBag::Read` を VT_UI4 で 1 回呼び、文字列は 10 進か 0x の数として読んで下位 32 ビットを返し、ほかの型は `VariantChangeType` で VT_UI4 にする。失敗したら値は変えない（Windows 8.1 で測った。`tests/property-bag-read-dword.c`、`tests/property-bag-dword-types.c`）。前は無く、Windows 8.1 の shell32 がユーザーのフォルダーの中のフォルダーを開くときに呼んで止まっていた | すべて |
| `urlmon-filter-mime-type` | urlmon: MIME フィルターが知らせる出力の種類（`BINDSTATUS_FILTERREPORTMIMETYPE`。記載あり）を、入力の種類の代わりにプログラムへ伝える。XP でデスクトップのアイコンを隠すと、デスクトップは Desktop.htt のページになり、shell32 のフィルターが text/webviewhtml を text/html に変える。前は text/webviewhtml のまま伝わり、ページがデスクトップでなく別のウィンドウに開いた（`tests/mime-filter.c`） | すべて（別の種類を知らせるフィルターだけ） |
| `urlmon-filter-release` | urlmon: 読み込みが終わったら MIME フィルターを解放する。前はフィルターと読み込みのオブジェクトが互いを参照したまま残り、ファイルも開いたままだった。XP はアイコンを隠したデスクトップの壁紙を変えるとき、Desktop.htt を共有なしで開いて書き直すので、失敗して前の壁紙のままだった（`tests/mime-filter.c`） | すべて（MIME フィルターを通す読み込みだけ） |
| `urlmon-read-reference` | urlmon: 読み込みの途中で別のスレッドが Terminate を呼んでも、参照の数を合わせる。前は Read が持っていない参照を 1 つ解放し、使用中のオブジェクトが消えた。XP の「画面のプロパティ」で JPEG の壁紙を選ぶと、ときどき落ちた（`tests/read-terminate.c`） | すべて |
| `ole32-drag-scroll-effect` | ole32: ドラッグ中にドロップ先が返す `DROPEFFECT_SCROLL` を、許されない効果と一緒に消さない。実 XP SP3 で測った挙動と同じ。XP のデスクトップは「移動＋スクロール」を返し、ごみ箱は「リンク」だけを許すので、前はごみ箱だけデスクトップの上で動かせなかった（`tests/drop-effects.c`） | すべて（ドロップ先がスクロールを返すドラッグだけ） |
| `include-audio-property-keys` | include: 音声のプロパティ キー（`PKEY_Audio_*`）のうち 6 つの識別子の間違いを直す | なし |
| `dlls-media-player-exports` | mf・mfplat・uxtheme・crypt32・iphlpapi・ws2_32: Windows 7 の Windows Media Player 12 が使う、足りなかった関数（`CreateNamedPropertyStore`、`MFCreatePMPMediaSession`、`NotifyStableUnicastIpAddressTable` など）。保護されたコンテンツは再生しない | なし（無かったものを足すだけ） |
| `mf-media-property-handlers` | mf: 音楽と動画のファイル（ASF・MP3・MPEG-4・AVI・WAV）のプロパティ ハンドラー。タイトル、アーティスト、長さなどを、Windows 7 と同じクラスと型で返す（読むだけ。`tests/media-tags.c`）。Windows Media Player のライブラリと、Windows 7 のフォルダーの列に出る。MPEG-2 と ADTS は無い | なし |
| `wmvcore-metadata-editor` | wmvcore: `WMCreateEditor`（`IWMMetadataEditor2`、`IWMHeaderInfo3`）。ASF と MP3 の属性を読む（書けない）。前はスタブで、Windows Media Player 12 がファイルをライブラリに入れなかった | なし |
| `dlls-version-resource-of-mui-file` | kernelbase・ntdll: MUI ファイルのあるファイルのバージョン情報で、文字列は MUI から、数字はファイル自身から取る。`RT_VERSION` の `FindResource` は MUI を先に見ない（どちらも Windows 7 で測定。`tests/media-tags.c`） | なし |
| `jscript-add-scriptlet` | jscript: `IActiveScriptParse::AddScriptlet`。コードを関数にして、項目のイベントにつなぐ。Windows Media Player 12 のボタンと画面の切り替えがこれで動く | なし |
| `jscript-semicolon-before-else` | jscript: `if (a) {…}; else …` を受け付ける（Windows 7 で測定。`tests/jscript-semicolon-else.js`）。ES5 のモードでは前と同じくエラー | なし |
| `quartz-graph-services` | quartz: フィルター グラフの `IRegisterServiceProvider` と `IServiceProvider`。Windows Media Player 12 の動画に要る | なし |
| `evr-player-services` | evr: `MFCreateVideoPresenter2`、`MR_VIDEO_MIXER_SERVICE`、プレゼンターのイベントをグラフへ渡す、`EC_VIDEO_SIZE_CHANGED`、ほかのアパートメントからの利用、`SetVideoPosition` の大きさに合わせた描画（前は窓を渡したときの大きさのままで、ぼやけた）。Windows Media Player 12 の動画に要る | なし |
| `rpcss-forget-ended-servers` | rpcss: 終了したプロセスが登録していた COM のクラスを忘れる。前は、ローカル サーバーのプログラムを強制終了すると、次からの利用がサインアウトするまで全部失敗した（`0x800706ba`）。Windows Media Player 12 は、終了させると次のファイルを開けなかった（`tests/com-killed-server.c`） | なし |
| `combase-initialize-spy-reference` | combase: `IInitializeSpy` を呼ぶあいだ、参照を 1 つ持つ（Windows 7 で測ったとおり。`tests/initialize-spy.c`）。Windows 7 の propsys.dll はその中で自分の登録を外すので、解放したメモリを使っていた | なし |
| `mf-media-property-writing` | mf: `mf-media-property-handlers` の続き。タグの書き込み（MP3・ASF・MPEG-4。`tests/media-tags-write.c`）、MPEG-2（.mpg、.ts など）と ADTS（.aac）の読み取り、埋め込みの画像（`System.ThumbnailStream`）、FourCC、映像のビットレートなど残りのプロパティ。Windows 7 と違い、ID3v2.4 のタグは読んで 2.4 のまま書き、ASCII でない文字は UTF-16 で書く | なし |
| `win32u-popup-menu-position` | win32u: 位置の下に収まらないメニューは上に、右に収まらないメニューは左に開く（TPM_BOTTOMALIGN・TPM_RIGHTALIGN はその逆、中央揃えは画面内へずらす）。XP SP3 で測ったとおり。Wine は収まるまでずらしていた。XP のセッションではモニターの中に、ほかでは位置が作業領域の中なら作業領域に、外（タスクバーの上など）ならモニターに収める | なし |
| `win32u-alpha-blend-saturate` | win32u: AlphaBlend の各色を 255 で止める。アルファより明るい色（XP のイメージ リストのアイコンにある）を白の上に重ねると、桁があふれて隣の色に入り、黒い点になっていた | なし |
| `win32u-narrow-window-region` | win32u: 窓のリージョンの細い部分（1 行が 8 ピクセルの 1 組の中で始まって終わる所）を正しく出す。前はその行の右側が代わりに出て、バルーンの吹き出しの先が欠けていた（`tests/narrow-region.c`） | なし |

### `shell-base`: 外部シェルの基盤

`WIN4WINE_EXTERNAL_SHELL` の判定、XP の部品が呼ぶ API、外部シェルのセッションでの窓の表示と切り替え、応答しないプログラム、
スクリーン セーバーと画面のロック、セッションの環境変数、全シェルで共通の prefix のためのものです。

| 名前 | 内容 | opt-in |
|---|---|---|
| `services-xp-scm-readiness` | services: XP の explorer が待つ SCM の準備完了のイベントを出す | なし |
| `setupapi-no-dock-station` | setupapi: ドッキングステーションが無いと答える | なし |
| `wuaueng-shutdown-update-check` | wuaueng: 終了時の更新の確認に「更新なし」と答える | なし |
| `user32-destroy-reasons` | user32: DestroyReasons を加える | なし |
| `user32-sys-colors-temp` | user32: SetSysColorsTemp（そのプロセスだけの一時的なシステムの色とブラシ。GetSysColor・GetSysColorBrush がそれを返す）。XP の画面のプロパティが配色の見本を描くのに使う（AshesTom）。win32u が描くもの（DrawCaptionTemp など）にも届くのは `win32u-sys-colors-temp` | なし |
| `winmm-expand-sound-paths` | winmm: PlaySound のサウンドのパスの環境変数を展開する（XP のサウンドの設定は `%SystemRoot%\media\...`）。XP の起動・ログオフ・エラーなどの音が鳴る（AshesTom）。パスの無いファイル名（Windows 2000 のサウンドの設定は `chord.wav`）は、ほかで見つからなければ Windows ディレクトリの Media から開く（Windows と同じ） | なし |
| `kernelbase-geo-friendly-name` | kernelbase: GetGeoInfo の GEO_FRIENDLYNAME と GEO_OFFICIALNAME に国の英語名を返す。XP の「地域と言語のオプション」が開く（AshesTom） | なし |
| `include-external-shell-check` | include: opt-in と、セッションのシェルの種類（XP・Windows 7・ReactOS・Windows 2000）の判定を加える。環境変数はソース ファイルごとに 1 回だけ調べて覚える（前は枠を 1 回描くのに何千回も調べ、大きさの変更の時間の 3 分の 1 ほどを占めた） | — |
| `explorer-external-shell` | explorer: シェルのウィンドウと endpoint を外部のシェルに任せる | あり |
| `kernelbase-xp-shell-module-alias` | kernelbase: explorer.exe の名前を、名前を変えた XP のシェルに解決する。Windows 7 のシェルには自分の名前を explorer.exe と答える（スタートメニューのよく使うプログラムの一覧は explorer.exe でしか出ない） | あり |
| `ntdll-external-comctl32-search` | ntdll: comctl32 を実行ファイルの隣から読ませる | あり |
| `wow64-external-xp-shell-native` | wow64: XP のシェルに WOW64 で動いていることを知らせない | あり（XP の explorer だけ） |
| `user32-external-session-request` | user32: ログオフ・終了の要求をセッションに知らせる | `WIN4WINE_SESSION_REQUEST` |
| `win32u-external-hold-unpainted-surface` | win32u: 表示したばかりのトップレベルの窓を、描き終わるまで（最長 300 ms）画面に出さない。XP のスタートメニューが白い四角のあとで描かれていた（Atom N550 で 44〜148 ms 白かった）。その間、表示中のポップアップの X の背景を黒にせず、下の画面を見せる（winex11）。Win+D で画面が一瞬（約 35 ms）黒くなっていた。ほかのトップレベルの窓にも X の背景を付けず、Win+D やタスクバーで元に戻した窓の位置が一瞬黒くならない（取り込みの確認で広げた）（LunaticOS 0152） | あり |
| `win32u-external-shell-wallpaper-change` | win32u: 壁紙や模様を設定したプロセスが、外部シェルのデスクトップ（Progman）に描き直しを頼む。画面のプロパティでテーマを変えても、次のログオンまでデスクトップの壁紙が変わらなかった。シェルの窓には WM_SETTINGCHANGE（SPI_SETDESKWALLPAPER）も送る（XP のデスクトップは、壁紙の無い状態からはこれを受けて初めて壁紙を描く）。同じ絵で位置（WallpaperStyle）だけを変えたときも、win32u の数え直しで PaintDesktop が読み直し、すぐ変わる（LunaticOS 0153） | あり |
| `user32-external-xp-shell-icon-file` | user32: `%SystemRoot%\explorer.exe` のアイコンを XP の explorer（`C:\xp\xp-explorer.exe`）から読む。テーマを適用するとマイ コンピュータのアイコンが Wine の explorer の白紙のアイコンになっていた（LunaticOS 0154） | あり（XP のセッション） |
| `user32-hung-windows` | user32: 応答しないプログラムで XP のタスクバーが止まらないようにする。opt-in のとき、ほかのスレッドの窓への SwitchToThisWindow は待たずに頼み、200 ms 以内に WM_NULL に答えないスレッドは proxy（`Win4WineHungWindows`）に知らせる（Alt+Tab としての呼び出しでは前面の決まりによらず前面にする）。EndTask を実装する（stub で、タスクバーのボタンの「閉じる」で XP の explorer が落ちていた。opt-in のときは proxy が「プログラムの終了」を出す）。Wine のタスク マネージャーは EndTask で終わらせ、proxy のゴースト窓を項目にせず、アイコンを SMTO_ABORTIFHUNG で聞く（LunaticOS 0200） | SwitchToThisWindow はあり、EndTask は Wine 全体 |
| `winex11-external-screen-saver-setting` | winex11: XP と Windows 7 のセッションでは、スクリーンセーバーを使うかどうかと待ち時間を X サーバーではなくレジストリに置く。画面のプロパティの「スクリーン セーバー」タブ（Windows 7 ではスクリーン セーバーの設定）で選んだものが X の画面の消灯と混ざっていた。スクリーンセーバーはセッションが起動する（LunaticOS 0158） | あり（XP、Windows 7 と Windows 2000 のセッション） |
| `user32-lock-work-station-request` | user32、win32u: LockWorkStation が、`WIN4WINE_LOCK_REQUEST` の指すファイルに書いてセッションに画面のロックを頼む（stub だった）。Win+L はシェルにもプログラムにも届けない（LunaticOS 0159） | あり（`WIN4WINE_LOCK_REQUEST` があるとき） |
| `user32-external-whole-frames` | user32, win32u: 窓の切り替えでクラシックの枠が一瞬見えないようにする。win32u がクラシックの枠を描き、user32 がその上にテーマの枠を描く（`uxtheme-external-window-frames`）間に、同じプロセスの別のスレッドが画面に出していた。`WM_NCPAINT`・`WM_NCACTIVATE`・`WM_SETTEXT`・`WM_SETICON` では、両方を描き終わるまで（最長 300 ms）出さない（`tests/nc-activate-flash.c`）（LunaticOS 0203）。タイトルと小さいアイコンの変更では、Luna のタイトルバーだけを描く（前は枠を全部 2 回描いていた。`tests/caption-change.c`） | あり |
| `win32u-external-desktop-no-fullscreen-clip` | win32u: XP のデスクトップを全画面のプログラムとして扱わず、カーソルを閉じ込めない。ログインのときに winex11 が見えないクリップ用の窓をデスクトップの上に出してポインタをつかみ、右クリックのメニューがそれを放した後もその窓が残って、デスクトップのクリックが届かなくなっていた。シェルの窓のスレッドの窓（Progman と Win+D の WorkerW）は対象外にする（LunaticOS 0205） | あり |
| `ntdll-external-xp-no-stream-files` | ntdll: XP と Windows 2000 のセッションで、ストリームのある名前（`Thumbs.db:encryptable`）を、ストリームの無いファイル システム（FAT）と同じく無効な名前として断る。Wine では `:` が名前に使えるので、XP の shell32 が縮小版を書くたびに、空の `Thumbs.db:encryptable` が Linux のフォルダにできていた（取り込みの確認で直したもの） | あり（XP と Windows 2000 のセッション） |
| `win32u-external-display-change-broadcast` | win32u: Wine の外で変わった画面のモード（`xrandr`、Linux の画面の設定、モニタの抜き差し）を、外部シェルでは Windows と同じくすべての窓に `WM_DISPLAYCHANGE` で知らせる（Wine はデスクトップの窓だけに知らせ、ReactOS のタスクバーが前の画面の幅と位置のまま残っていた）。プログラムが変えたときは 2 度知らせることになるが、シェルの窓は 1 度と同じに扱う | `WIN4WINE_EXTERNAL_SHELL` |
| `win32u-shell-standard-smoothing` | win32u: シェルのセッションで「標準」のスムージングを選んだときも、ClearType と同じく fontconfig と X の設定より prefix の設定を優先する（ClearType でログオンしたセッションの fontconfig はサブピクセルの並びを持ち続けるので、Windows 7 の ClearType テキスト チューナーで ClearType を切っても、後から起動したプログラムが ClearType のままだった）。prefix のフォントの縁の平滑化が切ってあれば（FontSmoothing 0。Windows 2000 の既定）、fontconfig が何を選んでいても、品質を指定しない文字を平滑化せずに描く（MS UI Gothic の埋め込みビットマップの大きさはそれを使う）。前は切ったときは fontconfig のままだったので、Windows 2000 のタスク バーや題名バーの文字が灰色の縁の付いた平滑化で描かれていた。ReactOS の prefix は切ってあるが、今までどおり fontconfig に任せる | XP、Windows 7、Windows 2000 のシェル（標準のスムージングか、切ったとき） |
| `winex11-external-child-of-other-process` | winex11: 外部シェルのセッションで、別のプロセスの窓の子窓（スクリーン セーバーの設定のプレビュー。`.scr /p`）を、Wine が描く枠の分ずらして置く。前はプレビューがモニターの絵から枠の分だけ左上にずれていた | 外部シェルのセッション |
| `user32-shell-desktop-pattern` | user32: シェルが自分のプロセスで描くデスクトップ（PaintDesktop）が、ほかのプロセスが設定した模様も使う（壁紙は前から読み直していた）。Windows 2000 の「画面のプロパティ」で選んだ模様が見本にしか出なかった。yuyukkuri さんの PR #14 の 0212 が見つけた問題 | 外部シェル |
| `winex11-external-minimized-no-net-active` | winex11.drv: Win32 で最小化されている窓には _NET_ACTIVE_WINDOW を送らない。Win+D（SW_SHOWMINNOACTIVE）で最小化されたアクティブな窓を Wine が後でまたアクティブにすると、WM が EWMH どおり元に戻し、次の Win+D で全部が戻らなかった | 外部シェルのセッション |
| `server-external-starting-program-foreground-lock` | server, winex11.drv: 起動中のプログラム（作られてから 30 秒以内で、まだフォアグラウンドを持ったことがないもの）は、作られた後にユーザーが別のプロセスでキーかボタンを押していたら、フォアグラウンドを取れない（Windows のフォアグラウンド ロック）。winex11 はそういう窓をアクティブにせずにマップする。起動直後にスタート ボタンを押すと、プログラムの最初の窓が X のフォーカスを取ってスタート メニューを閉じていた | 外部シェルのセッション |
| `win32u-external-minimize-activates-next` | win32u: アクティブな窓を最小化したら Z オーダーの次の窓をアクティブにする。タスクバーがフォアグラウンドを持っているとき（Wayland のセッションではボタンのクリックで compositor がタスクバーにフォーカスを渡す）は、一番上の窓の最小化でそうし、フォアグラウンドを内部の変更として渡す。最小化した窓がアクティブのまま残り（X11）、またはタスクバーに残って（Wayland）、どの窓にもキーボードが届かなかった | 外部シェルのセッション |
| `server-external-hotkey-user-input` | server: ホットキー（WM_HOTKEY）を受け取るスレッドに、そのキーの時刻のユーザー入力を与え、押下をそのプロセスのものとして記録する（Windows ではホットキーを受け取ったプロセスはフォアグラウンドを設定できる）。ReactOS の Show Desktop（Win+D）は最小化の後でデスクトップにフォアグラウンドを渡すが、タスクバーからプログラムをアクティブにした後は wineserver が拒否し、最小化したプログラムがフォアグラウンドに残ってどの X の窓にもフォーカスが無く、2 回目の Win+D がどこにも届かなかった | 外部シェルのセッション |
| `winex11-external-foreign-active-window` | winex11.drv: ウィンドウマネージャが Wine のものでない窓（Linux の窓）をアクティブにしたとき、Win32 のフォアグラウンドをデスクトップ窓に渡さない。Windows 7 の X11 セッションで、プロキシが Linux の窓の枠をフォアグラウンドにした後に Wine がそれを取り上げ（フォアグラウンドがデスクトップ窓 #32769 でアクティブな窓が無い）、アクティブな Mousepad のタスクバーボタンを押しても最小化されなかった | 外部シェルのセッション |
| `winex11-external-pointer-leave` | winex11.drv: シェルのセッションで、ポインタが Wine の窓から Linux の窓へ出たら（LeaveNotify）、その位置へのマウスの移動を送る。X は他のクライアントの窓の上の動きを Wine に送らないので、カーソルは出た窓の上に残ったままで、XP のクイック起動のボタンのツールチップが xterm の上で開いたままだった（短く乗せただけでも、出た後で開いた）。Windows と同じく、出た窓は `WM_MOUSELEAVE` を受け、ツールチップは閉じる（#43） | シェルのセッション |
| `win32u-external-alpha-zero-layered` | win32u: 外部シェルのセッションで、定数の不透明度が 0 の層の窓（SetLayeredWindowAttributes の LWA_ALPHA）を空の形にする（何も描かず、クリックは下の窓へ）。セッションのウィンドウマネージャは _NET_WM_WINDOW_OPACITY を出さないので、拡大鏡が虫眼鏡に縮んだあともツール バーが残っていた。1〜254 は不透明のまま（PR #44） | 外部シェルのセッション |
| `ntdll-external-session-environment` | ntdll: シェルが環境変数を作り直しても（インストーラーが PATH を変えて `WM_SETTINGCHANGE "Environment"` を送ったとき）、セッションの変数（`WINE*`、`WIN4WINE_*`、supervisor が `WIN4WINE_SESSION_VARIABLES` に並べた Linux の変数、XP と 2000 のシェルが知らない `ProgramFiles(x86)` など）を残す。前は次のログオンまで、XP の通知領域のアイコンの背景が黒くなり、「ファイル名を指定して実行」からプログラムが起動しなかった。レジストリから消した変数は消える | あり |
| `ntdll-external-unix-dotnet-root` | ntdll: Linux の .NET のために設定した `DOTNET_ROOT`（`DOTNET_ROOT_X64` なども）を、Windows のプログラムには `WINE_HOST_DOTNET_ROOT` として渡す。前はそのまま渡り、Windows の .NET のアプリが Linux のフォルダーだけを探して、ランタイムが入っていないと表示した。Linux のアプリには元の値が渡り、Windows のパスを指定したときはそのまま渡る | 外部シェル |
| `win32u-external-activate-below-topmost` | win32u: 閉じた（最小化した）窓の次にアクティブにする窓を選ぶとき、タスクバーやデスクトップなどのツール ウィンドウより、普通の窓を先にする。前は、常に手前に表示されるタスク マネージャーを閉じるとタスクバーが選ばれ、どの窓もアクティブにならなかった（続けて Alt+F4 を押すと「コンピュータの電源を切る」が出た） | 外部シェル |
| `win32u-end-menu-of-minimized-window` | win32u: 窓を最小化したら、その窓（子の窓を含む）が開いたメニューを閉じる。メニューを開いたまま Win+D を押すと、メニューだけがデスクトップに残り、次のメニューも開けなかった。Windows 7 SP1 で、Win+D では閉じ、ほかの窓が開くだけ（Win+E）では閉じないことを確認 | 外部シェル |
| `ntdll-program-windows-version` | ntdll: 利用者のアプリに見せる Windows の版（`HKCU\Software\Wine` の `ProgramVersion`）を、シェルの版（`Version`）と分ける。`ShellPaths` のフォルダにあるプログラムはシェルの版、ほかと msiexec は `ProgramVersion`。アプリごとの設定（AppDefaults）が先。値は `w4w shared` が書き、無ければ何も変わらない | 外部シェル（共通の prefix のとき） |
| `win32u-external-layered-shadow` | win32u: 合成のない X11 では、`UpdateLayeredWindow` のウィンドウの半透明の影を描かない。前は黒い帯になっていた（Windows 7 の付箋、ペイントとワードパッドのリボンのメニュー）。全体が半透明の絵（ドラッグ中のアイコン）は今までどおり | 外部シェルの X11 のセッション（Wayland は影を合成する） |
| `win32u-winex11-external-active-window-on-top` | win32u・winex11: アクティブになった窓を、Win32 の Z オーダーでも一番上にする（自分のダイアログは除く。デスクトップの窓は対象外）。画面で窓を上げるのはウィンドウ マネージャーだけで、Win32 の順は古いままだった。winex11 が Expose・EnterNotify・LeaveNotify から順を推測して窓を動かすのをやめ、実際のマウスの移動とクリックだけで直す。Win+D で戻した窓の順が変わっていた | 外部シェル |
| `win32u-external-foreground-event` | win32u: スレッドのアクティブな窓のままだった窓が前面に戻ったときも、EVENT_SYSTEM_FOREGROUND を送る。セッションのプロキシがクリックを知らず、Win+D で古い順に戻すことがあった | 外部シェル |
| `server-external-last-press-foreground` | server: シェルのセッションで、最後のキーかボタンを受け取ったプロセスは、その後 10 秒間、前面の窓を変えられる（Windows の SetForegroundWindow の決まり）。もう開いているフォルダーを「ファイル名を指定して実行」やスタート メニューから開き直しても、前に出てこなかった。デスクトップの窓は除く（LunaticOS L0057） | あり |
| `user32-wineboot-external-ask-before-session-end` | user32、wineboot: ログオフ・終了・再起動の前に、画面を残したままアプリに `WM_QUERYENDSESSION` で尋ねる。保存の確認が前に出て（最小化した窓は戻す）、「キャンセル」でセッションが続く。全部のアプリが応じてから、要求をセッションに知らせる。応答しないプログラムには「待機中」を窓の題名つきで出す。シェルとセッション自身の道具には尋ねない。前はすぐにログオフの画面で覆い、保存していない文書が確認なしで失われた | `WIN4WINE_SESSION_REQUEST` |
| `wineboot-no-update-window` | wineboot: 環境変数 `WIN4WINE_NO_UPDATE_WINDOW` があると「Wine 設定を更新しています」の窓を出さない。更新後の最初のログインで「ようこそ」の上に出ていた。待ち受け画面のあるセッションが設定する | 環境変数があるとき |
| `dlls-external-layered-clicks` | win32u・server: 半透明のレイヤード ウィンドウの薄い画素も、そのウィンドウがクリックを受け取る（アルファが 0 でない画素。Windows と同じ）。コンポジターの無い X では `win32u-external-layered-shadow` が薄い画素を出さないので、クリックが所有者の窓に渡っていた。重なっているレイヤード ウィンドウを、所有者を隠すものとして数えない。Windows 7 の Windows Media Player で、動画の上の再生ボタンとシークがこれで効く | あり |

### `display`: bridge、X11、Wayland、複数モニター

bridge（WM と proxy）との連携、X11 での表示、日本語入力、Wayland のセッション、複数モニターのためのものです。

| 名前 | 内容 | opt-in |
|---|---|---|
| `winex11-export-window-identity` | winex11: X の窓に Win32 のクラスと HWND を付ける（WM が読む） | なし |
| `user32-shell-hook-subscriptions` | user32: shell hook の登録を proxy のために記録する | なし |
| `win32u-external-system-menu` | win32u: 別のプロセスの標準のシステムメニューをタスクバーに返す | あり |
| `win32u-external-foreign-icons` | server, win32u: 別のプロセスのウィンドウのアイコンをタスクバーが読めるようにする | あり |
| `win32u-external-task-list-keys` | win32u: Ctrl+Esc と Windows キーでスタートメニューを開く。Windows キーだけか、ほかのキーと一緒かは、サーバーのキーの反転ビットで見分ける（Win+R の R の離しを別のスレッドが後で処理すると、開いたダイアログが有効にならなかった） | あり |
| `winex11-external-workarea-refresh` | winex11, win32u: 画面モードの変更なしに作業領域を更新する。作業領域が変わったら、最大化した窓をその大きさに合わせ直す（Windows と同じ。Windows 7 のタスクバーを小さいアイコンと大きいアイコンで切り替えたとき、最大化した窓の下がタスクバーに隠れていた） | あり |
| `winex11-external-owner-maximize` | winex11: 最大化の大きさを窓の持ち主が決める | あり |
| `winex11-external-popup-underlay` | winex11: 自分で描かないポップアップの下の画面を残す | あり |
| `winex11-external-drop-shadow` | winex11: CS_DROPSHADOW の窓の下に XP の影を描く（画面を読めない Xwayland では、透明度つきの黒い窓で描く）。窓の領域（window region）を持つポップアップ（通知領域のバルーンなど）は、その形に合わせた 1 つの影の窓にする（バルーンの影が吹き出しの先の下に離れて出ていた。LunaticOS） | あり |
| `shell32-external-notify-icon` | shell32: 通知領域のアイコンを XP の形式で送る | あり |
| `winex11-external-xim-spot` | winex11: XIC を作る前に指定された変換位置を覚え、on-the-spot の入力でもキャレットの行の下端を入力メソッドに渡す（候補の窓を入力欄の下に出す）。Xlib は on-the-spot の XIC の位置を作るときには受け取らないので、作った直後に設定し直す（以前はメモ帳などの最初の候補の窓が窓の左下に出ていた） | あり |
| `imm32-external-stale-ime-ui-window` | imm32: 消えた IME の UI の窓を作り直す（XP の「ファイル名を指定して実行」の 2 回目から、変換中の文字が出なかった） | あり |
| `win32u-external-expose-flush` | win32u: X が見えるようにした窓の部分を、すぐ画面に出す（ドラッグした窓の下の窓が、次のメッセージまで黒いままだった） | あり |
| `win32u-external-window-snap` | win32u: 窓のドラッグを EVENT_SYSTEM_MOVESIZESTART/END と `Win4WineSizeMove` で知らせ、寄せた窓を引き剥がすと元の大きさに戻す。`WIN4WINE_WINDOW_SNAP=1` では最大化した窓もドラッグで元の大きさに戻す（proxy の窓の寄せ。`window_snap` のときだけ使われます） | あり |
| `winex11-external-gc-flush` | winex11: メモリー DC を作るたびに X に送り出さない（GC を作る要求は、それを使う要求と一緒に出ます。テーマの描画はメモリー DC をいくつも作るので、そのたびに X サーバーを起こしていた） | あり |
| `winex11-external-click-outside-capture` | winex11: X のフォーカスを失ったとき、マウスのキャプチャを持つ窓に、ポインターの位置での外側のクリックを渡す（Windows は前面のアプリの外のクリックをキャプチャの窓に渡し、コンボ ボックスの一覧が閉じる）。アプリ自身のタスクバーのボタンを押すと、開いた一覧が閉じなかった | あり |
| `riched20-external-ime-composition` | riched20: IME の変換中の文字を、選択の色ではなく Windows と同じ下線で表示する（未変換は波線、変換中の文節は太線、ほかの文節は細線。カーソルは変換中の文節の後ろ。Windows 7 の検索欄と画素で同じ） | あり |
| `riched20-external-repaint` | riched20: EM_SETRECT でコントロール全体を、縁付きで作られたコントロールの位置が変わるときは親の側の自分の場所も塗り直す。Windows 7 のワードパッドの大きさを変えると、紙の端とステータス バーの跡が残っていた。Windows 2000、XP、7 と同じ（`tests/richedit-repaint.c`） | あり |
| `winex11-external-keep-shell-window-down` | winex11: 外部シェルのデスクトップの窓（シェルの窓）は、フォーカスを受けても X で一番上にしない。窓を閉じたときに XP のタスクバーが隠れて、デスクトップが閉じて開き直したように見えていた（AshesTom） | あり |
| `win32u-external-input-languages` | win32u: XP と Windows 7 のセッションの入力言語を HKCU\Keyboard Layout\Preload（と Substitutes）から読む（GetKeyboardLayoutList、既定の配列、ほかの言語への ActivateKeyboardLayout）。XP と Windows 7 の「テキスト サービスと入力言語」で入力言語を変えられ、セッションがそれを保つ（キーは session/keyboard.c が同じ値から XKB を設定）。LoadKeyboardLayout は名前どおりの配列を返し、SPI_SETDEFAULTINPUTLANG と UnloadKeyboardLayout は成功する（前は入力言語を変えるたびに「既定の入力言語は変更されませんでした」、削除で「使用中のため削除されませんでした」と出ていた）。Preload の最初の値は無いときだけ書く（Wine 全体）。Windows 2000 の「地域のオプション」（入力ロケール）も同じ値を使う | あり（XP、Windows 7 と Windows 2000 のセッション） |
| `winex11-external-rootless-screen` | winex11: rootless の X サーバー（Xwayland）では、画面の読み取りを各窓の中身から作る（ログオフの灰色の画面） | あり |
| `win32u-external-stale-activation` | win32u: 別のスレッドが前面にした窓を、受け取ったスレッドがその後に自分の窓を前面にしていたら活性化しない（送った時刻を付ける）。Wayland のセッションで、タスクバーのクリックに続けて出したジャンプリストや XP のスタートメニューが、遅れて届いたタスクバーの活性化ですぐ非活性になっていた。別のスレッドへのこのメッセージ（WM_WINE_SETACTIVEWINDOW）と、自分のスレッドのフォアグラウンドの変更の時刻を、変更の前に取る。古い窓を非アクティブにしてから時刻を取っていたので、その間にクリックで開いたスタート メニューより新しく見え、タスクバーがまたアクティブになってメニューが閉じた（Wayland のセッションで Alt+F4 の直後のスタート）。同じスレッドの別の窓にフォアグラウンドが移ったときは、古い窓を非アクティブにするメッセージを無視する（新しい窓のアクティブ化が古い窓を非アクティブにする）。Linux の窓の枠はすべてプロキシの 1 つのスレッドにあり、タスクバーが枠から枠へフォアグラウンドを移すと、スレッドが先に新しい枠を自分でアクティブにした後で遅れて届いた非アクティブ化がそれを打ち消し、アクティブな窓が無くなった（WM は Linux の窓にフォーカスを渡さず、戻した窓にキーボードが届かず、Ctrl+Esc でスタート メニューが開かなかった）。アクティブな窓の無いスレッドの SetFocus は、隠れたトップレベルの窓をフォアグラウンドにしない（そのスレッドの中でアクティブにするだけ。Windows と同じ）。ReactOS のトレイのスレッドが起動時に隠れたダイアログ「General」にフォーカスを置き、デスクトップからフォアグラウンドを取って、最初のクリックまで Windows キーと Ctrl+Esc が効かなかった。こうして先に非アクティブの見た目でアクティブになった窓には、フォアグラウンドになったときに `WM_NCACTIVATE` を送り直す（ReactOS の「ファイル名を指定して実行」のタイトルバーが、開いた直後に灰色だった） | あり |
| `dlls-external-multi-monitor-desktop` | dlls: シェルのデスクトップと窓をモニター 2 台で。`PaintDesktop` はモニターごとにそのモニターの壁紙を描く（並べて表示は全体にまたがる。前は XP と Windows 2000 の 2 台目が白かった）。`PaintMonitor` はスクリーン座標で描く（主モニターの左に置くと Windows 7 の壁紙がずれた）。モニターのハンドルは配置から作り、配置が変わると変わる（Windows 7 のデスクトップが前の配置の壁紙を出していた）。winex11 は仮想スクリーンの角がルートで動くと窓を置き直す（タスクバーや窓が別のモニターに出ていた） | あり |
| `win32u-external-turned-monitors` | win32u: 回したモニター。Windows 7 の「画面の解像度」の「向き」は、回す前の大きさと新しい向き（縦なら 1024x768 と DMDO_90）で頼むので、モードが見つからないときは幅と高さを入れ替えて探す（前は「ディスプレイの設定を保存できません」）。縦にしたモニターは、全部の向きを返すモード一覧（EDS_ROTATEDMODE）と QueryDisplayConfig のソース・ターゲットで回す前の大きさにする（Windows と同じ。前はこのページで縦のモニターが横長の絵と「1280 × 800 (推奨)」になっていた）。画面が変わったら、シェルの窓を全体に描き直す（主モニターを縦にすると XP の壁紙が前の横向きのまま残っていた） | あり |
| `win32u-external-unplugged-monitor-windows` | win32u: モニターが無くなったら、その上にあった窓を残ったモニターの同じ位置へ移す（最大化した窓はその作業領域へ）。最小化した窓は、元に戻すときに移す。Linux の窓は bridge-wm が移す | 外部シェル |
| `win32u-external-maximized-on-one-monitor` | win32u: 最大化した窓の枠の外側を、その窓のあるモニターの端で切る（Vista 以降の Windows と同じ。本物の XP と 2000 では隣に見えていた）。前はモニターが 2 台のとき、隣のモニターに 8 ピクセルほど見えていた（Linux の窓の枠も） | 外部シェル、モニター 2 台以上 |
| `win32u-external-host-modes-saved` | win32u: Linux 側（`xrandr`、Linux の画面の設定、モニターの抜き差し）で変わったモードを、レジストリの保存された設定にも書く。Windows 2000 のタスクバーは保存されたモードへの変更にだけついていく（本物も同じ。ゲームなどの一時的な変更では動かない）ので、前は Linux 側で解像度を変えると元の位置に残った。画面を元に戻すゲーム（`ChangeDisplaySettings(NULL)`）も、前はセッションの始めの解像度に戻していた。プログラム自身の変更から 3 秒以内の知らせは数えない | 外部シェル |
| `winex11-win32u-flush-direct-drawing` | win32u, winex11: 窓のサーフェスを持たない窓（Direct3D、OpenGL、WPF など）に GDI で描いたものを、プログラムが待ちに入るときに X サーバーへ送る。送る前の描画が残り、タイトル バーが描きかけになっていた。`tests/direct-drawing.c` で確かめた（LunaticOS L0013） | なし |
| `winex11-external-drop-shadow-refresh` | winex11: 影の下の窓が描き直されたら、影のその部分も作り直す（同じプロセスの窓だけ。形のある窓では形の中の画素だけ）。スタート ボタンはメニューが開いた後に押された形で描かれるので、影の中に前の明るい緑が残っていた。ツールチップは写さず、影ができたときと、窓が隠れたときに、その下のタスク バーと最前面の窓を影に写し直す（スタート ボタンのツールチップが出ているときにメニューを開くと、タスク バーに白や黒の線が、「新しいプログラムがインストールされました」の吹き出しの下にツールチップの一部が残っていた。`tests/tooltip-shadow.c`） | あり |

### `window`: ウィンドウの配置と動き

ウィンドウの配置、UI 状態、メニュー、WM_PRINT、壁紙と、最大化、タスクバーのアニメーション、枠のドラッグで、描きかけの絵を見せずに
ポインターに付いていくためのものです。

| 名前 | 内容 | opt-in |
|---|---|---|
| `win32u-external-default-cascade` | win32u: 位置を指定しない窓を XP と同じく重ねて置く | あり |
| `win32u-external-ui-state` | win32u: キーボードの手がかり（下線やフォーカスの枠）の UI 状態を持つ | あり |
| `win32u-external-xp-popup-menus` | win32u: ポップアップメニューを XP と同じく並べて描く | あり |
| `user32-external-print-children` | user32: WM_PRINT の画像に子孫の窓も描く | あり |
| `user32-external-rebar-alignment` | user32: ReBar の既定の配置を明示する | あり |
| `user32-external-stretched-wallpaper` | user32: 拡大の壁紙を描く（ReactOS のシェルの「合わせる」「塗りつぶす」も） | あり |
| `win32u-external-no-selection-fade` | win32u: 「クリック後にメニュー項目をフェードアウトする」を無効と答える（窓の不透明度を出せないので、選んだ項目がログオフの灰色の画面に残った） | あり |
| `win32u-external-other-process-placement` | win32u: ほかのプロセスの窓の SetWindowPlacement（窓のスレッドに送って設定させる）。XP と Windows 7 の「デスクトップの表示」（タスクバー、右端のボタン、クイック起動、Win+D）が、最小化した窓を 2 回目に元に戻す。呼んだ側のプロセスが前面なら、戻した窓を前面にする（Windows では呼んだ側が前面の権利で戻す。Wayland のセッションでスタート ボタンが前面に残っていた）（実機で確認）。フォアグラウンドを持っていたプロセスは、SetWindowPlacement が続く間（2 秒）フォアグラウンドを渡す権利を保ち、自分の窓を最小化から戻すときもその窓をフォアグラウンドにする。Show Desktop の 2 回目は下から順に窓を戻してそれぞれアクティブにするが、最初に戻った別プロセスの窓がフォアグラウンドを取ると、残りはアクティブにならずに戻り、重なり順が入れ替わっていた | あり |
| `user32-external-xp-caption-animation` | user32, win32u: XP と Windows 2000 の最小化・最大化・元に戻すときのタイトルバーのアニメーション（DrawAnimatedRects の IDANI_CAPTION、タスク バンドとの間を 200 ms で動く）。SPI_GETANIMATION と SPI_SETANIMATION は WindowMetrics\MinAnimate を読み書きする（Windows と同じく既定はオン。Wine 全体）（AshesTom） | あり（XP と Windows 2000 のセッション） |
| `user32-external-caption-animation-frames` | user32・win32u: 最大化やタスクバーのアニメーションで、飛んでいくタイトルバーを 1 コマずつ画面に出す。前は描いても送られず、途中の幅で止まって見えた | 外部シェル |
| `winex11-external-keep-shared-memory` | winex11: 使い終わった描画用の共有メモリを 3 個・合計 20 MB・30 秒まで残して使い回す | 外部シェル |
| `winex11-external-owned-window-stays-active` | winex11: 窓を出した直後に、その窓を持ち主とする窓を出したとき、ウィンドウ マネージャーが持ち主をアクティブにした通知（`_NET_ACTIVE_WINDOW`）が遅れて届いても、まだ画面に出ていない方の窓を前面のままにする。XP のログオフの確認（暗くした画面の上のダイアログ）は、アクティブでなくなると閉じるので、X11 のセッションで 2 回目から出なかった | 外部シェル |
| `win32u-external-xp-system-menu-marks` | win32u: システム メニューの印（最小化・最大化・閉じるなど）の大きさと位置、文字の始まりを XP と同じ画素にする（文字が印にくっついていた）。文字は、チェックの幅と印の幅の広いほうの後から始まり、印のある行は 1 px 下。XP の実機（日本語、96 DPI）と、メニューの左 40 px が一致 | あり（クラシックのポップアップ メニュー） |
| `winex11-external-taskbar-drag` | winex11: タスク バー（Shell_TrayWnd）の移動とサイズの変更を、ウィンドウ マネージャー（_NET_WM_MOVERESIZE）に任せず Wine 自身が処理する。Wayland のセッションでは、固定を外した XP と 7 のタスク バーの空いた所をクリックすると、labwc が普通の窓として画面の下半分に寄せ、ログインし直すまで戻せなかった。バーを太くするドラッグと、ほかの端への移動も Wayland で動く | あり |
| `win32u-winex11-external-maximize-in-one-step` | win32u・winex11: 最大化・復元した窓は、描き終わってから位置・大きさと中身をまとめて画面に出す。前は真っ白や描きかけの窓全体を 4〜5 回送っていた。待つのは `win32u-external-hold-unpainted-surface` と同じ 300 ms まで | 外部シェル |
| `win32u-external-no-half-painted-window-at-setcursor` | win32u: カーソルを同じ形に設定し直しても、描く予定の残っている窓はまだ画面に出さない。ポインターの下で窓の大きさが変わると、描きかけの窓が一瞬見えていた（`tests/cursor-while-drawing.c`） | 外部シェル |
| `win32u-winex11-external-live-border-drag` | win32u・winex11: 枠をドラッグして大きさを変えるとき、前の絵を新しい大きさに合わせてすぐ出す（枠とタイトルバーのボタンは新しい端に、間は隣の画素を延ばす）。縮めるときは絵が画面に出てから窓を縮め、それまで古い端は隠す。背景は描くときに消し、100 ms 描いていなければその場で描く。前は伸びた部分が描かれるまで白く、XP のフォルダーのサイドバーとロゴがちらついた。X サーバーでは（Xwayland を除く）、画面に見せる大きさとプログラムに知らせる大きさを分ける。画面には、最後に描いた絵をポインターの位置に合わせた大きさで 12 ms ごとに出し（プログラムが描いている途中でも）、プログラムには、前の大きさの処理が終わって 40 ms 後か、メッセージが無いときに知らせる。大きさを変えるとマウスの捕捉を放すプログラム（XP のタスク マネージャ）でも、枠が最後までポインターに付いてくる | 外部シェル |
| `winex11-external-own-move-loop` | winex11: X11 のセッションでは、WM が `_NET_WM_MOVERESIZE` に応じるときも、Windows のプログラムの窓は Win32 の処理で動かし、大きさを変える（端への吸着と、枠と中身を一緒に動かす処理のため）。WM は、Firefox のように自分でタイトル バーを描く Linux のプログラムのために応じる（LunaticOS L0056） | あり |
| `win32u-user32-external-menu-details` | user32, win32u: クラシックのメニューを Windows と同じに描く。チェック、丸、サブメニューの矢印は Marlett の字。選べない項目は配色の影とハイライトの色（前は白と灰色で固定。暗い配色で浮いていた）。項目の位置、ショートカットの位置、最大化した MDI の子の窓のボタンの大きさも同じ。Windows 2000、XP、7（クラシック）で `tests/win2k-looks.c` で測った | あり（テーマがメニューを描くときを除く） |
| `comctl32-external-status-bar-details` | comctl32: ステータス バーのサイズ グリップを枠の内側に描き、文字を枠から 1 ピクセルにし、浮き出した区画の縁を細くする（Windows 2000、XP、7 の Common Controls 5 と同じ。`tests/win2k-looks.c`） | あり（テーマが描くときを除く） |
| `win32u-external-owner-draw-menu-width` | win32u: オーナードローの項目と普通の項目が混ざるメニューで、オーナードローの項目にもチェックとショートカットの分の幅を足す（前は 18 px 狭かった）。Windows 2000、XP、7 と同じ（7 のシェルではショートカットの分は足さない。`tests/menu-owner-draw.c`） | あり |
| `win32u-external-minimized-system-menu` | win32u: 最小化した窓のシステム メニューは「元のサイズに戻す」を既定（太字）にし、「移動」を選べなくする。Windows 2000、XP、7 と同じ（`tests/minimized-menu.c`） | あり |
| `win32u-external-shell-hook-system-menu` | win32u: タスクバーの頼みで窓のシステム メニューを開いたとき、シェルに HSHELL_SYSMENU を送る。Windows 2000 のタスクバーは、これが無いと 2 秒後に「応答なし」とみなして、別のメニューを重ねていた。Windows 2000、XP、7 と同じ（`tests/system-menu-hook.c`） | あり |
| `winex11-win32u-external-minimized-menu-keys` | winex11, win32u: 最小化した窓のタスクバーのメニューで、Esc や矢印キーを使えるようにする。メニューの間は前面の窓を変えず、キーを前面の窓に送る。最小化した窓にはフォーカスを渡さない（Windows と同じ） | あり |
| `user32-external-taskbar-restore-animation` | user32: タスクバーのボタンで窓を元に戻すときも、タイトルバーのアニメーションを出す（XP と同じく WM_SYSCOMMAND を送る） | あり（XP と Windows 2000） |

### `text-gdi`: 文字と GDI の画素

文字の描画と GDI の画素を、XP の実機に合わせるものです。

| 名前 | 内容 | opt-in |
|---|---|---|
| `win32u-external-mono-text-advance` | win32u: 白黒の文字の送り幅を測った値にする | あり |
| `user32-external-drawtext` | user32: DrawText の中央揃え、折り返し、下線を XP に合わせる | あり |
| `win32u-external-halftone-clip-mapping` | win32u: クリップ中の HALFTONE の座標の対応を保つ | あり |
| `win32u-external-transparent-blt-mapping` | win32u: TransparentBlt の拡大縮小を XP に合わせる。XP・Windows 7・Windows 2000 のシェルでは、DIB の StretchBlt・AlphaBlend・DrawIconEx も、各画素の中心の下の元の画素を取る（3 台の実機で測った 8 通り。前は 16 から 20 で 0 1 1 2 となり、120 DPI のタイトル バーの 16x16 のアイコンが崩れていた） | あり |
| `user32-external-classic-caption-glyphs` | user32: クラシックの caption の記号の大きさと位置を XP に合わせる | あり |
| `user32-external-icon-premultiply` | user32: アイコンのアルファの乗算を XP に合わせる | あり |
| `conhost-external-double-width-cells` | conhost: 2 バイトの文字に 2 升を使う | あり |
| `win32u-external-unpainted-window-screen` | win32u: まだ描かれていない最上位の窓から下の画面を見せる | あり |
| `win32u-external-xp-dpi` | win32u: system DPI で描き、アイコンの大きさを XP に合わせる。XP のシェルでは WindowMetrics のフォントを system DPI のピクセルで持つ（XP と同じ。DPI を変えると XP の themeui.dll が直すので、96 DPI で持つと二重に広がり、120 DPI で題名のフォントが -20 になっていた）。`tests/window-metrics-dpi.c`。Windows 2000 と XP のシェルでは、Windows と同じく：DPI はコンピュータのもの（font.inf が書く Hardware Profiles の LogPixels）を先に読む、ウィンドウの寸法は設定したときの DPI の twip で持つ（18 ピクセルは 96 DPI で -270、23 ピクセルは 120 DPI で -276）、Windows 2000 のフォントも system DPI のピクセル、小さいアイコンはキャプションのボタンの幅（高さのほうが低ければ高さ）から。120 DPI のストック フォントは 120 DPI のビットマップ フォント（8514*.fon・j8514*.fon など。DPI を変えると FONTS.FON などの値を 96 DPI のファイルに書き戻していた）で、幅も広げる（System・Terminal・FixedSys は 22x10）。日本語のストック フォントの LOGFONT も実機と同じ（「画面のプロパティ」のフォント サイズを変えて再起動した後の nm.exe と sf.exe が、Windows 2000 と XP の実機と 96・120 DPI で一致） | あり |
| `win32u-external-cleartype` | win32u: XP の ClearType（`FontSmoothingType` が 2）を、XP と同じく描いて測る。fontconfig と X の設定より prefix の設定を優先する、埋め込みビットマップのある大きさ（MS UI Gothic の 22 ピクセルまで）は標準と同じに描く、ほかは横を 6 倍にして白黒で描き、サブピクセルごとに 6 つのサンプルを数える（7 段階。ガンマ 2.2）、字幅は標準と同じ白黒の字幅（ClearType にしても行の長さが変わらない） | あり |
| `win32u-external-xp-bitmap-metrics` | win32u: XP と Windows 2000 のセッションで、埋め込みビットマップのある大きさ（MS UI Gothic 9pt など）の文字の黒い部分（ABC 幅）をビットマップの点から求める（送り幅はアウトラインのまま）。XP と同じ ABC 幅になり、エディットの余白も XP と同じになる（Windows 2000 も同じ測り方。yuyukkuri さんの PR #14 の 0178） | あり（XP と Windows 2000 のセッション） |
| `win32u-external-xp-simulated-bold` | win32u: XP のセッションの擬似太字（太字の無いフォント）を XP と同じく右に 1 画素太くする（コントロール パネルの「作業する分野を選びます」、スタートメニューの利用者名、ようこそ画面）（AshesTom） | あり（XP のセッション） |
| `gdi32-external-blank-controls` | gdi32: アウトライン フォントの CR・LF・TAB を、描かず、幅も 0 にする（TextOut、GetTextExtent など）。間隔（dx）を渡されたら、送りだけ残す。ビットマップ フォントと、ANSI 版の幅は元のまま（XP SP3 と Windows 7 SP1 で測定。`tests/control-chars.c`）。前は四角などのグリフを描いていた | 外部シェル |
| `win32u-external-stretch-dpi-unaware` | win32u, user32: 後から入れたプログラムのうち、DPI 対応を宣言していないもの（マニフェストの dpiAware、SetProcessDPIAware）を、Windows（Vista 以降）と同じく 96 DPI で描かせて引き伸ばす。`win32u-external-xp-dpi` はすべてを system DPI aware にしていて、自分で大きく描かないアプリが小さいままだった。シェルとその Windows に付属のもの（`ShellPaths`。`ntdll-program-windows-version`）と、DirectDraw・Direct3D・DirectInput・OpenGL・SDL などを使うゲーム（引き伸ばすと、144 DPI で 800x600 にした画面が 533x400 に見える）は前と同じ。プログラムごとに AppCompatFlags の HIGHDPIAWARE / DPIUNAWARE で変えられる（`w4w display --scaling`）。`tests/dpi-stretch.c` | あり |

### `controls`: コントロール

外部シェルのセッションでの、スタート ボタンとテーマ付きのコントロールです。

| 名前 | 内容 | opt-in |
|---|---|---|
| `user32-classic-button-ideal-size` | user32: クラシックの押しボタンの理想の大きさを測る | あり |
| `comctl32-external-start-button` | user32, comctl32: スタートボタンを XP と同じく描き、大きさを決める。通知領域の山形のボタン（シェブロン）も、テーマ付きのボタンの背景を WM_CTLCOLORBTN のブラシで塗りつぶさない（丸い Luna の画像の周りに灰色の四角が出ていた）（シェブロンは LunaticOS） | あり |
| `comctl32-external-themed-shell-controls` | user32, comctl32: XP のシェルのコントロールを Wine のテーマ付きの実装で作る | あり |
| `comctl32-external-label-offsets` | comctl32: テーマ付きのチェックボックスとグループボックスの文字の位置を XP に合わせる | あり |
| `comctl32-external-xp-static-face-colour` | comctl32: バージョン 6 のスタティック コントロールは、ビットマップの 3D 表面色（COLOR_3DFACE）と同じ色の画素を描かない（XP の実測値と同じ。アルファ付きのビットマップを除く）。システムのプロパティと、画面のプロパティのスクリーン セーバーで、モニターの絵の後ろに灰色の四角が出ていた。`tests/static-face-colour.c` | XP のシェル |

### `theme`: テーマ（uxtheme）

XP のテーマでの枠とタイトルバーの描画（uxtheme）と、Windows Vista と 7 のテーマです。後者は msstyles の形式 4 を読み、版 4 のスタイルの部品を描きます。
XP と ReactOS のテーマ（形式 3）では挙動は変わりません。

| 名前 | 内容 | opt-in |
|---|---|---|
| `uxtheme-external-window-frames` | uxtheme, user32: テーマ付きのウィンドウの枠を描く | あり |
| `uxtheme-external-region-returns` | uxtheme: プログラムが自分で付けた窓の形を外したら、テーマのタイトルバーの丸い角を付け直す。タイトルバーを隠す Windows Media Player 9 が一時的に出すとき、角が四角く残っていた | なし |
| `uxtheme-external-caption-region` | uxtheme: caption の形で窓の形を決める | あり |
| `uxtheme-external-partial-frame-repaint` | uxtheme, user32: Luna の枠を必要な部分だけ描き直す | あり |
| `uxtheme-external-caption-help-button` | user32, uxtheme: caption のヘルプボタンを出して追う | あり |
| `win32u-user32-external-classic-caption-help-button` | win32u・user32: クラシックの見た目のダイアログにも「?」ボタンを描き、押せるようにする | あり |
| `uxtheme-external-image-resize` | uxtheme: テーマ画像の拡大縮小、配置、選び方を XP に合わせる（拡大縮小は部品を 32 bpp に 1 回写し、画素を拾う）。XP のセッションでは、余白の間に元の画像の行が無い部品を余白より大きく描くとき、XP と同じく余白を比率で広げる（シルバーの最大化したタイトル バーが、120 DPI や大きいフォントで帯のように透けていた。tslmy さんの PR #46、#43）。縮めるとき、境目にかかった画素は XP と同じく右の列（行は上の行）を取る（ダイアログの 3 px の枠が 1 列違っていた） | あり |
| `uxtheme-external-premultiply` | uxtheme: テーマ画像のアルファの乗算を XP に合わせる | あり |
| `uxtheme-external-set-window-theme-change` | uxtheme: SetWindowTheme で窓ごとのテーマの変更番号を送る | あり |
| `uxtheme-external-font-profile` | uxtheme: 日本語の XP の Luna の字体の設定（prefix にあるもの）を使う | あり |
| `uxtheme-external-localized-theme-values` | uxtheme: 地域版の msstyles の文字列表にある値を使う | あり |
| `uxtheme-external-start-user-name-shadow` | uxtheme: スタートメニューの利用者名の連続した影を描く | あり |
| `uxtheme-external-taskbar-background` | uxtheme: タスクバーの子のテーマ付きの背景を描く。通知領域の子孫には、通知領域の背景の下にタスクバーの背景も描く（通知領域の左端 9 画素は透けていて、シェブロンを押した後に古い画素が残っていた。LunaticOS） | あり |
| `uxtheme-external-clock` | uxtheme: 通知領域の時計をテーマで描く | あり |
| `uxtheme-external-rebar-grippers` | uxtheme: タスクバーの ReBar のつまみと末尾の余白を描く | あり |
| `uxtheme-external-menu-bar-height` | uxtheme: テーマを当てたときのメニューバーの高さを XP と同じ 19（96 DPI）から始める（Luna はクラシックより 1 高い。英語版の Tahoma では 18 のままだった） | あり |
| `uxtheme-external-paint-speed` | uxtheme, user32: Luna の枠とテーマの部品を、少ない転送で描く。8・24 bpp のテーマ画像を 32 bpp で持つ、`uxtheme-external-image-resize` で拡大縮小した色キー付きの部品を窓の DC には AlphaBlend 1 回で描く、大きさだけ変わったときに枠を二度描かない、Luna の caption の下にクラシックの caption を描かない（窓の大きさを変えるときに、枠を描く回数がおよそ 2 倍に。画素は変わりません） | あり |
| `uxtheme-parent-background-origin` | uxtheme: DrawThemeParentBackground で、親の背景を子の窓の位置に描く（範囲は切り抜きにだけ使う。XP と同じ。フォルダの窓のツールバーで、状態の変わったボタンだけを描き直すと、無効になった「移動」「コピー」の背景が黒くなった） | なし |
| `uxtheme-classic-metrics-exports` | uxtheme: ClassicGetSystemMetrics、ClassicSystemParametersInfoA/W、ClassicAdjustWindowRectEx、GetThemeSysSize96、GetThemeSysFont96（XP の画面のプロパティの themeui.dll が序数で使う）（AshesTom） | なし |
| `uxtheme-display-properties-styles` | uxtheme: OpenThemeDataFromFile（動いていないテーマのファイルのクラス）、SetSystemVisualStyle、DrawNCPreview（画面のプロパティの見本。XP と同じ位置と大きさで、引数で選ばれた窓だけを描く（「テーマ」タブはアクティブな窓だけ）。枠とタイトルは渡された寸法とフォント、窓にはスクロール バー、本文と OK は 8 pt。文字は呼んだ themeui.dll の言語で、タイトルはスタイルのタイトルの文字色）、GetThemeParseErrorInfo。XP の画面のプロパティでスタイルを選んで見て、適用できる。XP のセッションでは Wine 自身の Light のスタイルを一覧に出さない（AshesTom） | なし |
| `uxtheme-external-theme-refresh` | uxtheme, user32: 外部シェルで、テーマを変えたときにほかのプロセスもテーマを読み直す（ThemeManager のレジストリの変更を見て、WM_THEMECHANGED で枠を描き直す）。XP の画面のプロパティで適用したスタイルが、タスクバーやフォルダの窓にもすぐ反映される。新しいスタイルを読んだのが WM_THEMECHANGED の後なら、そのプロセスの窓にもう一度送る（クラシックから戻したときのスタートボタンの幅）（AshesTom） | あり |
| `uxtheme-msstyles-format-4` | uxtheme: Windows Vista と 7 のテーマ（msstyles の形式 4。VMAP、CMAP、VARIANT のバイナリのプロパティ、MUI の文字列表、PNG の画像）を読む。値は形式 3 の ini と同じテキストにして、今のクラス・パーツ・ステートに入れる（Windows 7 Basic の aero.msstyles）。クラスは BCMAP の基底のクラスから足りない値を取る（Tooltip は TooltipStyle から。無いと DirectUI がフォルダの窓を作るのを止めた）。画像（PNG）の色はアルファを掛けた後の値なので、もう一度は掛けない。形式 3（XP、ReactOS）の読み方は変わらない。PNG のデコーダーは直接作る（レジストリの画像形式の一覧を画像ごとに読まない。主な部品を全部描く時間が 120 → 55 ms。`tests/theme-parts.c`） | なし |
| `uxtheme-window-theme-attribute` | uxtheme: SetWindowThemeAttribute（WTA_NONCLIENT）の WTNCA_NODRAWCAPTION と WTNCA_NODRAWICON を覚え、外部のシェルのテーマの枠（`uxtheme-external-window-frames`）がタイトルの文字とアイコンを省く（Windows 7 のフォルダの窓はタイトルバーに何も出さない）。今までは stub だった | なし |
| `uxtheme-drawthemeparentbackgroundex` | uxtheme: DrawThemeParentBackgroundEx を足す（Windows 7 の comctl32 が呼ぶ） | なし |
| `uxtheme-padded-border-caption-buttons` | win32u, uxtheme: パッド枠（PaddedBorderWidth）を SM_CXFRAME に足し、版 4 のスタイルのキャプション幅とボタンを閉じるボタンの縦横比にする（Windows 7 の枠 8 px、ボタン 31x17） | Windows 7 のスタイル（PaddedBorderWidth があるとき） |
| `win32u-themed-menus` | win32u, user32, uxtheme: Windows 7 のテーマ付きメニュー。版 4 のスタイルの Menu クラスで、メニュー バーの背景、押された項目とマウスの下の項目（有効な窓だけ。無効な窓の文字は灰色）、ポップアップの枠・背景・ガター・選んだ項目・チェック・サブメニューの矢印・区切り線を描く（uxtheme の Win4WineMenuTheme を user32 のコールバックで呼ぶ）。項目の高さや文字・ショートカットの位置は Windows 7 SP1 の実機で測った規則。キーボードの手掛かりが切なら、アクセス キーの下線はキーボードでメニューを使う間だけ出す（DrawText の DT_HIDEPREFIX も実装） | Windows 7 のスタイル（ポップアップ メニューの部品があるとき） |
| `uxtheme-drawthemetextex-callback` | uxtheme: DrawThemeTextEx の DTT_CALLBACK（呼び出し側の関数で描く）と DTT_COMPOSITED（アルファのある面に不透明に描く）。Windows 7 のスタートメニューの検索欄の「プログラムとファイルの検索」が出ていなかった | なし |
| `uxtheme-min-part-size` | uxtheme: Windows 7 の最小パーツサイズ（TS_MIN = 内容余白の合計）。フォルダーウィンドウのアドレスバーと検索欄が 47 px と高すぎた | v4 のスタイル（Windows 7）のときだけ |
| `uxtheme-drawthemetextex-colorprop` | uxtheme: `DrawThemeTextEx` の `DTT_COLORPROP`（文字の色をテーマのプロパティから取る。`DTT_TEXTCOLOR` より優先。`tests/theme-text-options.c`）。Windows Media Player 12 のアーティストの見出しが黒かった | なし |

### `xp-reactos`: XP と ReactOS のシェル

ReactOS のシェルとその設定のアプレットのためのものと、XP と ReactOS のシェルの細部です。細部の多くは、Windows 7 のシェルのために加えた仕組みを使います
（`win32u-themed-menus` のテーマ付きのメニュー、`uxtheme-min-part-size` の TS_MIN、`ntdll-external-win7-comctl32` の comctl32 の切り替え、
`comctl32-external-win7-control-details` と `comctl32-external-win7-listview` のコントロールの判定、`user32-external-win7-system-icons` のシステム アイコンの読み込み、
`user32-external-win7-message-boxes` のメッセージ ボックスの配置）。
`apphelp-advapi32-run-checks` から `user32-external-xp-plain-comctl32-classes` まで（`series` の順）の 7 本は AshesTom さんのフォーク（XP の画面のプロパティ、Internet Explorer 6 など）から入れたものです。

| 名前 | 内容 | opt-in |
|---|---|---|
| `explorer-external-folder-shell` | explorer: `explorer.exe` で開くフォルダの窓を、外部のシェルの explorer に渡す（`WIN4WINE_FOLDER_SHELL` があるときだけ） | あり |
| `uxtheme-negative-theme-margins` | uxtheme: テーマの余白（MARGINS）の負の値を正しく読む（ReactOS のテーマのスタートボタン。XP の Luna に負の余白は無い） | なし |
| `user32-external-switch-to-this-window` | user32: SwitchToThisWindow で窓を前面にもする（ReactOS のタスクバー。Wayland のセッションで戻した窓が有効にならなかった） | あり |
| `user32-external-reactos-dialog-resource-names` | user32: ダイアログの部品のリソースの番号を、ReactOS と同じ「#番号」の名前で渡す（ReactOS の Static がバナーとアイコンを読めるように。`WIN4WINE_SHELL=reactos` のときだけ） | あり |
| `win32u-external-xp-menu-bar` | win32u: XP のメニュー バー。項目はバーの上端から（19 px）、最後の行は COLOR_MENU（Luna では白）。無効になった窓（メッセージ ボックスの持ち主など）のメニュー バーは灰色。ビジュアル スタイルが有効な間は、フラット メニューでなくてもバーを COLOR_MENUBAR で塗る（XP と同じ。クラシックの後に「現在のマイ テーマ」を当てると、バーがメニューの色のままだった） | あり（XP のセッション） |
| `comctl32-external-xp-control-details` | comctl32: XP の Common Controls 6（xpcmp.exe で実機と比較）。プログレス バーのブロック、ステータス バーの高さ（24 px）と文字位置、ヘッダーの高さ（作成時の値を保つ）と残りの部分（部品 0）、リスト ビュー・リスト ボックスの文字位置、グループ ボックス、チェック・ラジオの見出し、ドロップダウンのボタン、トラック バーの溝、タブ。塗りの部品が無いスタイル（ReactOS の Mizu など）のプログレス バーは、どのシェルでもチャンクの部品で描く | あり（XP のセッション。塗りの部品はどのシェルでも） |
| `uxtheme-external-xp-details` | uxtheme: XP のテーマでも TS_MIN を内容の余白から、アイコンの無いキャプションの文字を 2 px 内側に。最大化した窓のタイトル バーの画像を、XP と同じく画面の外の枠の内側に描き、題名を MAXCAPTION と CAPTION の文字の余白の差だけ動かす（シルバーでは 6 px 右）。タイトル バーを画像の高さで頭打ちにしない（大きいフォントでボタンが 4 px 上にずれていた） | あり（XP のセッション） |
| `user32-external-xp-system-icons` | user32: XP のシステム アイコン（IDI_APPLICATION など）を XP の user32.dll（prefix がデータとして `C:\xp\res\user32-xp.dll` に置く）から読み、縮小は画素を拾う。Windows 2000 のシェルでも同じく画素を拾って縮める（IDI_APPLICATION のクラスの小さいアイコン。前は滑らかに縮められ、タイトル バーとタスク バーのボタンで実機と 38 画素違っていた） | あり（XP のセッション、縮小は Windows 2000 のシェルも） |
| `user32-external-xp-message-boxes` | user32: XP のメッセージ ボックスの配置（画素で決めてダイアログ単位に丸める。実機の 30 通りと一致）と、DrawFocusRect の市松模様（DC の文字色と背景色との XOR）。Windows 7 のシェルでも、市松模様を DC の文字の色（(0, 0) と同じ色の画素）と背景の色（ほかの画素）で XOR する（実機の focuscol.exe。クラシックのスタートボタンの点線が黒でなくボタンの面の反転になっていた）。Windows 2000 のシェルも Windows 7 と同じ模様で描く（前は Wine の点線のペンで、押したスタート ボタンの点が 1 ピクセルずれていた）。Windows 2000 のメッセージ ボックスも XP と同じ配置（実機の mbx.exe で全部一致） | あり（XP と Windows 2000 のセッション、フォーカスの枠は Windows 7 のシェルも） |
| `ntdll-external-reactos-comctl32` | ntdll: ReactOS のシェル（ros-explorer.exe）が横の `C:\ros\comctl32.dll`（ReactOS の Common Controls 6）を使う（`ntdll-external-win7-comctl32` と同じ仕組み）。ほかのプログラムは Wine のアセンブリのまま（以前は置き換えていて、32bit のアプリのボタンなどが作られなかった） | あり（`WIN4WINE_SHELL=reactos`） |
| `apphelp-advapi32-run-checks` | apphelp, advapi32: ApphelpCheckExe（どのプログラムも許す）、SaferGetLevelInformation（どのレベルも完全に信頼）、SaferRecordEventLogEntry。XP の shell32 がプログラムやコントロール パネルの項目を起動する前に呼ぶ（AshesTom） | なし |
| `uxtheme-export-ordinals` | uxtheme: XP と同じ序数で名前付きの関数を公開する（GetCurrentThemeName が 42、DrawThemeBackground が 6 など。XP の画面のプロパティの「デザイン」のページが序数で探す）（AshesTom） | なし |
| `uxtheme-is-theme-active-by-policy` | uxtheme: IsThemeActiveByPolicy（序数 73。グループ ポリシーの SetVisualStyle があるか）。XP の画面のプロパティで「ウィンドウとボタン」を選べる（AshesTom） | なし |
| `uxtheme-external-caption-small-icons` | uxtheme, win32u: タイトルバーのアイコンは小さいアイコンを先に使う（XP と同じく、そのプログラムの 16x16 の絵。大きいアイコンを縮めない）。大きいアイコンから作る小さいアイコンはリソースの 16x16 から（LR_COPYFROMRESOURCE。Wine 全体）（AshesTom） | 一部あり |
| `user32-external-xp-themed-controls-beside-comctl32` | user32: 画面のプロパティ（rundll32 の desk.cpl と themeui.dll）のように、XP の comctl32 を実行ファイルの横から読んだプロセスでも、外部シェルのテーマ付きのボタンなどを使う（AshesTom） | あり |
| `ntdll-external-xp-comctl32-beside-exe` | ntdll: XP のセッションで、実行ファイルの横に XP の comctl32.dll（native。システムのディレクトリは除く）があるときは comctl32 の SxS のリダイレクトを使わず、その XP の Common Controls 6 だけを使う（画面のプロパティのボタンがクラシックになっていた。ReactOS のシェルは `ntdll-external-reactos-comctl32`）。Windows のディレクトリでは rundll32.exe だけを対象にする（64bit のメモ帳とレジストリ エディタが Wine の comctl32 5.81 を読み、編集欄や一覧が無かった。LunaticOS）（AshesTom） | あり（XP のセッション） |
| `user32-external-xp-plain-comctl32-classes` | user32: XP のセッションで、XP の comctl32 を横に置いたプロセスは、コモン コントロールのクラス名を版つきにしない（Internet Explorer 6 のメニュー バー、ツール バー、アドレス バー、ステータス バーが作られなかった）。対象は `ntdll-external-xp-comctl32-beside-exe` と同じ（AshesTom、Windows のディレクトリの扱いは LunaticOS） | あり（XP のセッション） |
| `user32-two-size-icons-own-images` | user32: PrivateExtractIconsW で 2 つの大きさ（32 と 16、48 と 16）を一度に取るとき、それぞれの大きさのアイコンをその大きさに選んだ画像から作る（16x16 が 32x32・48x48 の縮小になり、縁のアルファが無かった。XP のクイック起動とシステムのイメージ リストのアイコン。実機と 0 画素差。Wine 全体） | なし |
| `wineboot-external-quote-run` | wineboot: 外部シェルのログオンで、Run の引用符の無いコマンド（Winamp のエージェントなど）を XP の explorer と同じく PathProcessCommand の形で解き、`C:\Program Files` の窓が開く代わりにプログラムを起動する（LunaticOS 0202） | あり |
| `ntdll-external-xp-readonly-folders` | ntdll: XP と Windows 2000 のセッションで、新規作成 » ブリーフケースが作るフォルダーを、XP と同じく読み取り専用の印（desktop.ini の CLSID が効く）にして、ブリーフケースのアイコンと表示にする（LunaticOS 0215） | XP と Windows 2000 のシェル |
| `dlls-reactos-tray-icons` | setupapi・winmm: ReactOS のシェルのタスクバーに ReactOS の音量と電源のアイコン（stobject.dll）を出す。stobject.dll が読み込めるよう `CM_Request_Device_Eject_ExA`・`ExW` を足す（スタブ）。ReactOS のシェルでは、ミキサーのマスターのミュートをコントロール 0、音量を 1 にする（ReactOS の音量アイコンはミュートのコントロールを探す前に戻り、コントロール 0 をミュートとして読むので、音量が 0 でない限りミュートの絵になっていた）。ReactOS のボリューム コントロールとサウンドは種類でコントロールを探す | エクスポートはすべて、番号は ReactOS のシェル |
| `uxtheme-reactos-clock` | uxtheme: ReactOS のシェルの時計は、パッチ `uxtheme-external-clock`（XP の時計の窓のサブクラス）を使わず自分で描く。`uxtheme-external-clock` は背景を通知領域への `WM_PRINTCLIENT` で描くが、ReactOS の通知領域はそれを扱わないので、1 分ごとの時刻が前の時刻に重なっていた | ReactOS のシェル |
| `shell32-reactos-applets-com` | shell32: ReactOS のシェルでも、`Control_RunDLL` が COM を初期化する。ReactOS の main.cpl は自分では初期化せず、シェル拡張が足すページ（「マウスのプロパティ」の「スクロール」）を作れなかった | ReactOS のシェル |

### `win7-shell`: Windows 7 のシェル

Windows 7 の explorer と shell32 などが使う、Wine に無かった関数や Windows と違った挙動の修正（ほとんどは opt-in なしで効きます）、
Windows 7 のシェルのセッション、見た目（Windows 7 SP1 の実機（参照用の VM）と画素で比べて合わせたもの）、「Windows クラシック」のテーマを実機と同じに描くものです。

| 名前 | 内容 | opt-in |
|---|---|---|
| `dlls-win7-shell-imports` | dlls: Windows 7 の explorer と shell32 などが import する関数を足す（ntdll の WinSqm*・ShipAssert・RtlSetEnvironmentVar、user32 の CalculatePopupWindowPosition など、kernel32 の CheckElevation など、kernelbase の LoadStringByReference、winsta の WinStationIsSessionRemoteable、64 ビットの oleaut32 の NDR64 の名前、rpcrt4 の NdrStubCall3、gdi32 の CreateBitmapFromDxSurface）。足すだけで、Wine にあった関数の挙動は変わらない（NdrStubCall2 は本体を NdrStubCall3 と共有する）。NdrStubCall3 は DCE の構文で呼び出す（NDR64 は未対応。stub だと、デスクトップのごみ箱をダブルクリックしたときにシェルが落ちた）。PaintMonitor はそのモニターに合わせた壁紙を描く（モニターが 2 つのとき、2 つ目が黒かった）。CreateBitmapFromDxSurface は失敗を返す（DirectX の共有の surface は無い。スタブだと、フォルダの窓をクリックした後でスタートボタンを押すと explorerframe が呼んでシェルが落ちた）。WerpNotifyUseStringResource は 32 ビットでも引数 1 つ（Windows 7 SP1 で測った。前はバルーンを出した 32 ビットのプログラムが落ちていた） | なし |
| `dlls-win7-start-menu` | user32, samlib: Windows 7 のスタートメニューが開くようにする。user32 に RegisterMessagePumpHook・UnregisterMessagePumpHook を足す（フックに user32 の関数の表を渡し、フックが返す関数を使う。ReactOS と同じくスレッドごとに数え、登録したスレッドの GetMessage・PeekMessage・WaitMessage・GetQueueStatus・MsgWaitForMultipleObjectsEx だけがフックを通る。DirectUser はその中で後回しの配置や描画をする。無いと検索欄の部分の作成が失敗してスタートメニュー全体が壊され、フックを通さないとフォルダの窓のアイコンが入力が来るまで出なかった）。samlib の SamConnect は失敗を返し（SAM は無い）、SamCloseHandle と SamFreeMemory は成功を返す | なし |
| `apphelp-allow-perm-layer` | apphelp: AllowPermLayer（互換モードの層を使ってよいか。ネットワークのパスとリモートのドライブでは FALSE。ReactOS と同じ）。Windows 7 のスタートメニューからプログラムを起動すると呼ばれ、stub ではシェルが落ちた | なし |
| `dlls-win7-folder-window-modules` | ieframe, dsrole, samcli, ntshrui: Windows 7 のフォルダの窓のために。ieframe に ordinal 158・159（SHRestricted2A/W。Windows 7 の shdocvw が転送する）。新しい組み込みの dsrole.dll と samcli.dll（netapi32 への転送）と ntshrui.dll（共有しているフォルダは無い、と答える）。Windows 7 の shell32 と linkinfo が遅延読み込みする。ieframe に「インターネット」のフォルダ（CLSID_Internet。Windows 7 の shell32 は URL をこのフォルダで解析して開く。Windows 7 のセッションだけ） | なし |
| `advapi32-saferiisexecutablefiletype` | advapi32: SaferiIsExecutableFileType を足す（Windows 7 の ShellExecute が呼ぶ。無くてファイルを開くとプロセスが終わった） | なし |
| `xmllite-utf16-input` | xmllite: 16 KB を超える UTF-16 の入力を読む。UTF-16 のときだけ、変換した生のバッファを空けておらず、3 回目の読み込みで同じ 8 KB をもう一度写していた（Windows 7 の DirectUI が UTF-16 で渡すフォルダの窓の UIFILE が途中で壊れ、Win+E の窓が出る前に閉じた）。Wine の xmllite の reader のテスト（2145 件）は通る | なし |
| `xmllite-random-access` | xmllite: XmlReaderProperty_RandomAccess を受け付ける。Windows 7 の shell32 がライブラリ（*.library-ms）を読めず、アイコンが一般のものになり、フォルダーも空だった | なし |
| `combase-surrogate-bitness` | combase: DLL の代理プロセス（dllhost）を、クラスが登録されている側のビット数で起動する。64bit のプログラムは、64bit 側に登録されたクラスでも常に SysWOW64 の 32bit の dllhost を起動していた（Windows 7 のサムネイルのキャッシュのサーバーが読み込めなかった） | なし |
| `ntdll-mui-files` | ntdll: MUI ファイルからリソースを探す。RT_MUI を持つ（言語に依存しない）モジュールのリソースを、`<フォルダ>\<UI の言語>\<ファイル名>.mui`（無ければ en-US）から先に探し、無ければモジュールから（Windows と同じ。Windows 7 の input.dll は英語のダイアログも自分に持つ）。マニフェストは除く（MUI に無く、プロセスの開始中に探される）。データファイルとして読み込んだものも同じ（32bit のプロセスが sysnative から読んだ 64bit の DLL も、その横の MUI ファイルを使う）。Windows 7 のシェルの DLL を、リソースを書き込まずにメディアのまま使うため。モジュールが解放されて別の DLL が同じアドレスに読み込まれたときは探し直す（「デバイスとプリンター」が 3 回に 1 回ほど「Device Center」の名前と簡素な表示になっていた。取り込みの確認で直したもの）。モジュールは PE ヘッダーで見分け、探すたびに wineserver にファイル名を聞かない（25 → 0.2 µs。Windows 7 のメモ帳の起動で 205 回あった）。外したときに MUI ファイルも閉じる（Windows と同じ。`tests/mui-file-of-module.c`） | なし（MUI のあるモジュールだけ） |
| `server-hkcu-software-shared` | server, kernelbase: HKCU\Software を 32bit と 64bit で共有する（Windows と同じ。Classes の下だけが分かれる）。64bit のソフト（Windows 7 の explorer）が HKCU\Software\Wow6432Node を作ると、32bit のプログラムから利用者の設定（Wine の X11 の設定、テーマ）が見えなくなっていた。何段かのキーを一度に作るときの kernelbase の処理も同じ（前は 32bit のプログラムが作った HKCU\Software\A\B を開き直せないことがあった） | なし |
| `comdlg32-view-font-redraw` | comdlg32: ファイルを開く・保存するダイアログ（XP の形）で、ファイルの一覧に Wine のダイアログの字体を設定したあと描き直す。一覧が先に別の字体（アイコンの名前の字体）の行の高さで描かれ、高さの違う prefix（Windows 7 のメイリオ）では、クリックした行の下のファイルが選ばれていた | なし |
| `comdlg32-item-dialog-windows-browser` | comdlg32: Vista の形のダイアログ（IFileDialog）で、既定の操作（ダブルクリック・Enter）が来たフォルダを開き、結果を絶対の ID リストから作る（SHCreateShellItemArrayFromIDLists）。Windows 7 の shell32 の中では（Windows 7 のシェルの「ファイル名を指定して実行」の「参照」）、フォルダに入れず、選んだファイルがデスクトップのものとして返っていた。入力した名前の環境変数を展開し（`%APPDATA%\...`）、ある項目の ID リストはパスから解析して作る（Windows 7 の shell32 は単純な ID リストをファイルのものにするので、フォルダの選択（タスクバーの「新規ツール バー」）が入力したフォルダを断っていた） | なし |
| `comdlg32-view-activate` | comdlg32: ファイルのダイアログ（古い形）で、作ったビューを UIActivate して表示する（Windows の shell32 のビューは隠れた状態で作られる。Windows 7 の shell32 で一覧が空だった） | なし |
| `shell32-other-shell-registrations` | shell32: ほかのシェルの登録だけが名指すものを省く。デスクトップの名前空間の拡張は、サーバーの DLL があり、shell32 の（またはサーバーの無い）ものはこの shell32 が作れるクラスのときだけ並べる（Windows 7 のライブラリやコントロール パネルが、開けない英語の名前で並んでいた）。デスクトップ、コンピューター、ドキュメント、ごみ箱は、LocalizedString が読めなければ shell32 自身の訳した名前にする | なし |
| `comctl32-foreign-imagelists` | comctl32: ほかの comctl32 のイメージ リストを IImageList で描く（HIMAGELIST はリストの IUnknown。Windows 7 の shell32 のシステムのイメージ リストのアイコンが、Wine の部品に出なかった） | なし |
| `kernelbase-number-format-zero` | kernelbase: GetNumberFormat で、先頭の 0 なし（LeadingZero 0）・小数なしの 0 を「0」に、0 に見える負の数を符号なしに（Windows と同じ）。空のフォルダーの詳細ペインが「 個の項目」になっていた | なし |
| `windowscodecs-fant-scaling` | windowscodecs: 拡大縮小の Fant（覆う範囲の面積で平均）。Windows 7 のシェルがアイコンを元の大きさ以外（詳細ペインなど）に縮めるときに使い、最近傍になっていた | なし |
| `win32u-broadcast-notify-strings` | win32u: SendNotifyMessage で HWND_BROADCAST に送る WM_SETTINGCHANGE と WM_DEVMODECHANGE は、文字列ごと受け取る側のスレッドへ写して送る（Windows 7 と同じ。1 つの窓あてや、SendMessageCallback・PostMessage のブロードキャストは今までどおり ERROR_MESSAGE_SYNC_ONLY）。Windows 7 のタスクバーのプロパティは、設定を書いたあと「TraySettings」をこれで知らせ、タスクバーが読み直す。拒まれていたので、小さいアイコンやボタンの結合がシェルを起動し直すまで変わらなかった | なし |
| `user32-dm-reposition` | user32: DefDlgProc の DM_REPOSITION。トップレベルのダイアログを、そのモニターの作業領域に収める（右端は作業領域の右、下端は作業領域の下から 4 px 上まで、そのあと左端と上端は作業領域の内側。Windows 7 の実機で測定。ReactOS も同じ）。Windows 7 のタスクバーのプロパティのボタンがタスクバーの下に隠れていた | なし |
| `dlls-win7-magnifier` | magnification、user32: Windows 7 の拡大鏡（Magnify.exe）。Magnification API の「Magnifier」の窓が、元の範囲を画面の DC から読み、変換の倍率で引き伸ばして描く（MagSetWindowSource のたびと 30 ms ごと。ポインターと色の反転も）。画面の端に沿ってドッキングした拡大鏡は、元の範囲を自分の窓の外へずらす。ジョブの外で起動した Magnify.exe は Win+U で簡単操作センター経由の起動に回って終わるので、自分のジョブに入れる。user32 の ShowSystemCursor と序数 2001 は成功を返すだけ（Wine にはポインターを全体で隠す仕組みと入力の変換が無い）。全画面とレンズはデスクトップ コンポジションが要るので使えない（PR #44） | Magnify.exe と Magnification API の窓 |
| `server-external-stored-dacl` | server: ファイルとフォルダに付けた DACL を拡張属性 `user.wine.dacl` に残し、セキュリティを読むときにそれを返す（所有者とグループは今までどおり Unix の所有者から）。Windows 7 の shell32 はごみ箱のフォルダの DACL を自分の付けたものと比べ、違うと「ごみ箱が壊れています」と出す。XP のセッションでも残す（XP のごみ箱も同じように比べる）。どの大きさの DACL も読み、壊れたものは無視する（XP のセッションと大きな DACL は LunaticOS）。Windows 2000 の shell32 も XP と同じく比べる | あり（`WIN4WINE_SHELL=win7`、`win2k` と XP のセッション） |
| `ntdll-external-win7-readonly-folders` | ntdll: ディレクトリの読み取り専用の属性を、Unix のモードは変えずに拡張属性 `user.DOSATTRIB` に残す（Samba と同じ形）。Windows 7 は Links・Favorites・Desktop を読み取り専用にし（known folder の Attributes。最初のセッションで KF_FLAG_INIT のときに付ける）、シェルは読み取り専用か system のフォルダでだけ desktop.ini を読む。Wine はこの属性を捨て、prefix が付けた system の属性まで消えて、お気に入りの「最近表示した場所」が「RecentPlaces」になっていた | あり（`WIN4WINE_SHELL=win7`） |
| `uxtheme-external-win7-taskbar` | uxtheme: Windows 7 のタスクバーが自分で通知領域と時計を描く。`WIN4WINE_SHELL=win7` では `uxtheme-external-taskbar-background`（DrawThemeParentBackground で通知領域の背景だけを描く）と `uxtheme-external-clock`（時計の差し替え）をしない（Windows 7 の通知領域の背景は半透明で、黒くなり、時刻が二重になった）。BeginBufferedPaint の BP_PAINTPARAMS（BPPF_ERASE、prcExclude、pBlendFunction での AlphaBlend）、BufferedPaintClear、BufferedPaintSetAlpha を文書どおりに | 一部あり（`WIN4WINE_SHELL=win7`） |
| `dlls-external-win7-start-button` | win32u, winex11, comctl32: Windows 7 のスタートボタン（タスクバーが持ち主のレイヤードウィンドウ）とスタートメニューのユーザーの写真を描く。半透明の画素を持ち主の窓が出している画素（その surface の写し）と合成し、持ち主の外やまだ描かれていない所ではアルファが 128 未満の画素を抜いてほかは乗算を戻す（元の画像を覚えておき、持ち主が新しく描いたら合成し直す）（合成のマネージャーが無いと縁が黒いギザギザになった）。ホバーで窓が伸びるときは、新しい画像を描いてから大きさを変え、その後で送り出す。窓は WM の管理にせず、大きさを変えたら画像の前に X と同期する（伸びた所が一瞬黒くなった）。`comctl32-external-start-button` のスタートボタンのクラスは、レイヤードの窓には描かない。Wayland のセッション（`WIN4WINE_COMPOSITED`）では合成せず、compositor に任せる | あり（`WIN4WINE_SHELL=win7`） |
| `shell32-external-win7-notify-icon` | shell32: 通知領域のアイコンを Windows 7 のタスクバーの形式で送る（1484 バイト: `shell32-external-notify-icon` の XP の形、32bit のバルーンのアイコン、呼び出したプロセスのモジュールのパス。Windows 7 の shell32 とおとりのタスクバーの窓で測った）。XP の形は拒まれていた | あり（`WIN4WINE_SHELL=win7`） |
| `dlls-external-win7-keys-folder-windows` | dwmapi, combase, ole32: Windows キーとフォルダの窓のために。x64 で DwmpActivateLivePreview（ordinal 113）を S_OK に（合成が無いのでプレビューは無い。stub ではシェルが Windows キーで落ちた）。DwmpRegisterThumbnail（124）は E_NOTIMPL（タスクバーのボタンのクリックで落ちていた）。`WIN4WINE_SHELL=win7` で、フリースレッドのマーシャラーが同じプロセス内では QueryInterface で得られないインターフェースもそのまま渡し、取り出すときもそのまま返す（「ファイル システムのエラー」になっていた）。x64 の ole32 に HWND などの _User*64（NDR64 の名前）を通常の関数として。Windows 7 のシェルのプロセス（w7-explorer.exe）では DwmIsCompositionEnabled を FALSE に（Windows 7 ベーシックと同じ。タスクバーのボタンを指したときの窓の一覧が BasicMenuMode の見た目になる。TRUE だと Aero のガラスの画像で黒かった） | 一部あり（`WIN4WINE_SHELL=win7`） |
| `ntdll-external-win7-comctl32` | ntdll: Windows 7 のシェルのセッションで、Windows 7 の DLL に Windows 7 の comctl32 を渡す。シェル（`w7-explorer.exe`）は横の `C:\w7\comctl32.dll`、ほかのプログラムでは、Wine のものでない DLL が自分のマニフェストの文脈で求めたときに `C:\w7\comctl32.dll`（32bit は `C:\w7\wow64\comctl32.dll`）。プログラム自身は Wine の Common Controls 6 のまま | あり（`WIN4WINE_SHELL=win7`） |
| `user32-external-dt-prefixonly` | user32: DrawText の DT_PREFIXONLY（下線だけを描く）。Windows 7 の comctl32 のリストビューは項目名を描いたあと下線のためにこれで呼ぶので、スタートメニューの「コントロール パネル」などが二度描きで太く見えていた | あり |
| `dlls-external-win7-open-folders` | combase・explorer・shell32: `explorer C:\パス` や `start C:\パス` など Wine 側のプログラムから開いたフォルダーを Windows 7 の explorer で開く（LocalServer32 の REG_EXPAND_SZ 展開、/factory サーバーの待機、DelegateExecute の動詞にファイルを渡す）。ライブラリが開いていた | 一部あり（REG_EXPAND_SZ の展開は常に。Windows と同じ） |
| `winex11-external-win7-shadow-rounding` | winex11: Windows 7 のシェルでは、ドロップ シャドウの色を切り捨てでなく四捨五入する（実機の影と画素ごとに同じ） | `WIN4WINE_SHELL=win7` |
| `comctl32-external-win7-control-details` | comctl32, user32: Windows 7 の comctl32 6 の細部。エディットの枠（EP_EDITBORDER_*、ホバーとフォーカス）、ドロップダウン リスト（CBS_DROPDOWNLIST）はボタンの形（CP_READONLY）と矢印だけ、ステータス バーの高さは既定のフォントから（24 px）、タブ（文字の位置、最後のタブの幅、クリックでフォーカスを取らない）、プログレス バー（半透明のバーの上に塗り）、トラック バー（つまみ 19 px と幅、チャンネル、目盛り）、グループ ボックス・チェック・ラジオ・リスト ボックス・ステータスの文字の位置、DrawFocusRect の市松模様の位相（いずれも Windows 7 SP1 の実機で測定） | `WIN4WINE_SHELL=win7`（タブのフォーカスは外部シェル全体） |
| `comctl32-external-win7-listview` | comctl32: Windows 7 の詳細表示のリスト ビューとヘッダー。行の高さ（フォント + 4）、アイコンと文字の位置、ヘッダーの最小の高さ（テーマの項目の高さ）、最後の項目より右（HP_HEADERITEMRIGHT）、Explorer テーマの選択行とマウスの下の行（LVP_LISTITEM）と列の線（LVP_COLUMNDETAIL）（Windows 7 SP1 の実機で測定） | `WIN4WINE_SHELL=win7` |
| `user32-external-win7-system-icons` | user32: Windows 7 のシステム アイコン（IDI_APPLICATION〜IDI_SHIELD）を、prefix がデータとして置く Windows 7 の user32.dll（`C:\w7\res\user32-w7.dll`）から読む。アイコンの縮小は Windows 7 と同じ間引き | `WIN4WINE_SHELL=win7` |
| `user32-external-win7-message-boxes` | user32, comctl32: Windows 7 のメッセージ ボックス（白地と下のボタン帯、アイコン・文字・右寄せのボタンの配置）、既定のボタンの脈動とプログレス バーの光（どちらも 2 秒周期、Windows 7 SP1 の実機で測定） | `WIN4WINE_SHELL=win7` |
| `win32u-external-win7-cleartype` | win32u: Windows 7 の ClearType。XP と同じ 7 段階の標本化で、ガンマをかけずに混ぜる（白地の黒文字が 0, 43, 85, 128, 170, 212, 255 だけになる。実機で確認） | `WIN4WINE_SHELL=win7` |
| `win32u-external-win7-linked-fonts` | win32u: Windows 7 のリンク先フォント（Tahoma の中の日本語など）の大きさと字形。基のフォントの em から決め、em 11・13 は 12・15（実機で測定）。埋め込みビットマップのある大きさはそのビットマップで描く | `WIN4WINE_SHELL=win7` |
| `riched20-external-win7-gdi-layout` | riched20: Windows 7 の検索欄（スタートメニュー、フォルダーウィンドウ。windowless の RichEdit）の文字。ホストが後から知らせる既定の書式（メイリオ 9pt）を使い（外部シェル全体）、複雑な文字（アラビア文字など）の無い段落を GDI で測って描き、フォントを DEFAULT_CHARSET で作る（英字はそのフォント、日本語はフォントのリンク。実機と同じ字形と位置）。日本語が四角や重なりになっていた | 一部あり（`WIN4WINE_SHELL=win7`） |
| `comdlg32-external-win7-item-dialog` | comdlg32: Windows 7 のシェルのセッションの項目ダイアログ（IFileDialog）を Windows 7 の形に。上の段（戻る・進む、パンくずのアドレス、更新、検索）を新しい部品（navbar7.c）がテーマの部品と explorerframe.dll の画像・文字列で描く。640x478、メッセージ用のフォント、詳細・プレビュー ペインなし、サイズ グリップ、フォルダーの選択では「フォルダー:」「フォルダーの選択」。検索はフォルダー内の名前での絞り込み（Windows 7 は索引を検索する） | あり（`WIN4WINE_SHELL=win7`） |
| `user32-win7-single-line-line-feed` | user32: Windows 7 では、DT_SINGLELINE の DrawText が改行文字（CR・LF）を描かず、幅にも数えない（Windows 7 SP1 の実機で測った。`tests/text-line-feed.c`）。ワードパッドとペイントのリボンはラベルの 2 行目を「\n」だけで描き、「貼り付け」「画像」の下とグループ名の後ろに四角が出ていた | `WIN4WINE_SHELL=win7` |
| `win32u-comctl32-win7-classic-start-button` | win32u, comctl32: Windows 7 のクラシックのスタートボタン。explorer は層状の Button に WM_PRINTCLIENT を送って 32 bpp の DIB に絵をもらい、アルファなしの UpdateLayeredWindowIndirect で出す。層状のスタートボタンは WM_PRINTCLIENT では描き（WM_PAINT は `dlls-external-win7-start-button` のまま描かない）、トレイの窓をアルファなしで更新したときは不透明にしてからタスクバーと重ねる（GDI のアルファ 0 で透明・黒になっていた）。クラシックのボタンの文字を 1 px 上げ、フォーカスの枠を文字の左端から、内側 3 px に描く（実機と画素で比べた） | Windows 7 のシェル（不透明にするのはアルファなしのトレイの窓） |
| `win32u-win7-marlett-mono` | win32u: Windows 7 のシェルでは Marlett を ClearType でもどの品質でも滑らかにしない。実機では同じファイルを別の名前にすると ClearType になり、gasp ではなく名前で決まっている（marlct.exe、ctfont.exe）。前はクラシックのスタートメニューの矢印に ClearType の色が付いていた | Windows 7 のシェル |
| `win32u-win7-start-menu-taskbar-click` | win32u: Windows 7 のスタート メニューを開いたまま、前面だった窓のタスクバーのボタンを押すと、その窓が前面に戻る。メニューはタスクバーがアクティブになる途中で自分を隠し、その間は次の窓をアクティブにしない（実機のタスクバーのスレッドをフックして確認）。前は隠れたときに窓がアクティブになり、ボタンがそれを最小化していた | Windows 7 のシェル |
| `comctl32-win7-classic-buttons` | comctl32: Windows 7 のテーマの無いプッシュボタンと分割ボタン。BCM_GETIDEALSIZE は文字と 1 px の余白に横 5 px、縦 7 px を足し、分割ボタンは cx があっても分割の部分を足す（BS_DEFSPLITBUTTON はさらに 2 px。実機の ideal.exe）。分割の部分は記号より 1 px 広く、Marlett の矢印はその幅の高さ、文字はプッシュの部分の枠全体の中央。スタートメニューのシャットダウンのボタンが 5 px 狭く、矢印と文字が 1 px ずれていた | Windows 7 のシェルのテーマの無いボタン |
| `user32-external-win7-control-class-version` | user32: Windows 7 の comctl32（`ntdll-external-win7-comctl32`）のクラスに、Wine のものと別の版の名前（`6.0.7601.2982!`）を付ける。前はどちらも同じ名前で、先に登録したほうだけが残り、リスト ビューを使うプログラムの「開く」の一覧が空だった（`tests/list-view-classes.c`） | Windows 7 のシェル |
| `rundll32-shell32-open-with` | rundll32: 関連付けのないファイルを開いたときの「このファイルを開けません」と「ファイルを開くプログラムの選択」（`OpenAs_RunDLL`）を、シェル自身の shell32 で出す（`rundll32-shell32-entry-points` と同じ仕組み）。前は Wine の shell32 の空の関数が呼ばれ、何も出なかった | Windows 7 と ReactOS のシェル |
| `ntdll-win7-windowsshell-manifest-context` | ntdll: Windows 7 の comctl32 が自分の部品を作るときの文脈（`C:\windows\WindowsShell.Manifest`）でも、Windows 7 の comctl32 を渡す。前は Explorer 以外で、Windows 7 のリスト ビューの見出しが Wine のものになり、「ファイルを開くプログラムの選択」が落ちていた | Windows 7 のシェル |
| `win32u-external-win7-icon-size-dpi` | win32u: Windows 7 のシェルでは、大きいアイコンの寸法（SM_CXICON）を DPI に合わせる（`win32u-external-xp-dpi` は XP と同じ 32 に固定していた）。125% でタスクバーが 48 ピクセルになり、時計に日付も出る（参照用の Windows 7 と同じ高さ） | Windows 7 のシェル |
| `win32u-external-win7-menu-bitmap-alpha` | win32u: メニューの項目のビットマップがアルファを持つとき（32bit の DIB セクション）、アルファで重ねて描き、選択中も反転しない。デスクトップのメニューの「画面の解像度」と「個人設定」のアイコンが、黒い下地で出て、マウスを乗せると色が反転していた | Windows 7 のシェル |
| `ntdll-comdlg32-win7-file-dialog-wine-controls` | ntdll, comdlg32: Wine の「開く」「名前を付けて保存」（`GetOpenFileName`）を comdlg32 自身の activation context で作り、Wine の DLL 自身の context では Windows 7 のプログラムの中でも comctl32 を Wine のものにする。ペイントは UIRibbon.dll の中からこのダイアログを呼ぶので、Windows 7 の ComboBoxEx32 が Wine の ComboBox を抱え、ファイル名の入力欄の幅が 0 になっていた（打った文字が見えない。場所の一覧も空） | あり（`WIN4WINE_SHELL=win7`） |
| `dwmapi-win7-programs-no-composition` | dwmapi: Windows 7 のシェルでは、Windows 8.1 以降への対応を宣言していないすべてのプログラムに、DwmIsCompositionEnabled が FALSE を返す（Windows 7 ベーシックと同じ。前は w7-explorer.exe だけ）。ペイントとワードパッドのリボンが、ガラスのタイトルバーの分だけ下がって空の帯を残していた | あり（`WIN4WINE_SHELL=win7`） |
| `uxtheme-win7-ribbon-title-bar` | uxtheme: ペイントとワードパッドのクイック アクセス ツール バーをタイトルバーに出す。UIRibbon.dll が窓のプロパティに置くオブジェクトに、枠を描くときの配置と描画、当たり判定、マウスを任せる（呼び出しは Windows 7 SP1 のペイントで記録した） | あり（`WIN4WINE_SHELL=win7`、64bit のプログラム） |
| `uxtheme-win7-ribbon-classic-title-bar` | uxtheme: 「Windows クラシック」でも、ペイントとワードパッドのクイック アクセス ツール バーをタイトルバーに出す。リボンがクラシックでだけ呼ぶ序数 85 番を実装した（呼び出しと矩形は Windows 7 SP1 のペイントで記録した） | あり（`WIN4WINE_SHELL=win7`、64bit のプログラム） |
| `user32-win7-ordinal-2002` | user32: Windows 7 の wisptis.exe が 1 回呼ぶ序数 2002 を足し、FALSE を返す（タブレットの無い Windows 7 と同じ）。無いと wisptis.exe が落ち、Snipping Tool が起動しなかった | なし |
| `wineboot-win7-session-info` | wineboot: Windows 7 の explorer.exe が「Run キーとスタートアップを実行した」と印を付けるキー（`Explorer\SessionInfo\セッション`）を、ログオンごとに空で作る。無いと explorer.exe は RunOnce のほかを何も起動しなかった | あり（`WIN4WINE_SHELL=win7`） |
| `comctl32-win7-shell-controls-in-programs` | comctl32: Common Controls 6 を使うプログラムの中でも、Windows 7 の DLL のダイアログに Wine の Static やボタンを渡す（win4wine-controls.dll が、読み込み済みの Wine の comctl32 と同じモジュールになるため登録を断っていた）。「バージョン情報」で、メモ帳は何も出さず、電卓は落ちていた | あり（`WIN4WINE_SHELL=win7`） |
| `kernelbase-win7-about-version` | kernelbase: shell32.dll から呼ばれた GetVersionExW は 6.1.7601 を返す。「バージョン情報」が 6.2（ビルド 9200）と出していた | あり（`WIN4WINE_SHELL=win7`） |
| `user32-win7-window-activation-context` | user32: ウィンドウの処理を、そのウィンドウを作ったときのアクティブ化コンテキスト（コモン コントロール 6 の指定）で実行する。Windows 7 の mmc.exe はメイン ウィンドウを作る間だけコンテキストを有効にするので、前は中のツリーや一覧が Wine のバージョン 5 になり、「新しいドキュメントを作成できません」で止まった | Windows 7 のシェル。.exe の中のマニフェストから作ったコンテキストだけ |
| `ntdll-win7-media-player-comctl32` | ntdll: Windows Media Player 12 にも Windows 7 の Common Controls 6 を渡す（`ntdll-win7-system-properties-comctl32` の一覧に、そのフォルダーを足す）。ライブラリの背景とグループの見出しが Windows 7 と同じになる | Windows 7 のシェル |
| `user32-win7-edit-base-class` | user32: `user32-external-win7-button-base-class` と同じことを Edit にも行う。Windows Media Player 12 の一覧で曲の情報を編集する欄が、作るときに落ちて開かなかった（`tests/button-base-class.c`） | Windows 7 のシェル |

### `win7-control-panel`: Windows 7 のコントロール パネルとユーザー アカウント

Windows 7 のコントロール パネルとそのアプレット（日付と時刻、電源オプション、システム、画面、デバイス マネージャー、地域と言語、フォント、インターネット オプションなど）のためのものと、
Windows 7 の「ユーザー アカウント」とユーザーの切り替えを、Linux のアカウントにつなぐものです。

| 名前 | 内容 | opt-in |
|---|---|---|
| `dlls-external-start-menu-keys` | comctl32・win32u: Windows 7 のシェルで、Windows キー（と Ctrl+Esc）が毎回スタートメニューを開き、開いていれば閉じる。タスクバーはスタート ボタンを押した状態にしてフォーカスを渡し、押した状態を「開いている」と見なす。Windows 7 ではボタンがフォーカスを失うと押した状態でなくなる（参照機でフックして確認）が、Wine のボタンは押したままで、次のキーが開いていないメニューを閉じていた（1 回おきに何も起きなかった。master でも同じ）。ボタンは WM_KILLFOCUS で押した状態を解き、開いたメニューが Windows キーを受けたときは前景を移さずにタスク リストを送る（取り込みの確認で直したもの）。どのシェルでも、Windows キーと Ctrl+Esc のタスク リスト（`win32u-external-task-list-keys`）がフォアグラウンドを渡す先を、シェル フックの窓のうち表示されているトップレベル（タスクバー）にする。ReactOS の通知領域（stobject）の隠れた窓 SystemTray_Main が先に登録されていて、それがフォアグラウンドになり、Esc でスタート メニューを閉じた後の Ctrl+Esc がクリックするまでどの窓にも届かなかった。Windows キーを単独で押したとみなすのは、押下から離しまでにデスクトップでほかのキーとボタンの出来事が無いときだけにする（サーバーが数えるデスクトップの keystate_serial を押下と一緒に覚える）。Win+D で別のプロセスの窓がアクティブになると離しはそちらに行き、押下だけが最初のプロセスに残って、後でそこに来た離しが（D を 2 回押してほかのキーの反転ビットが元に戻っていたので）単独の Windows キーに見え、スタート メニューが開いた。XP のスタート メニュー（DV2ControlHost）の中で離した Windows キーは、Windows 7 と同じくフォアグラウンドを取らずにタスク リストを送る。タスクバーにフォアグラウンドを渡すとメニューがまず閉じ、タスクバーがまた開いて、2 回目の Windows キーでメニューが閉じなかった | 外部シェルのセッション（ボタンの押した状態は `WIN4WINE_SHELL=win7`） |
| `dlls-win7-devices-and-printers` | cfgmgr32・combase・kernelbase・ntdll・ole32・rpcrt4・setupapi・winspool: Windows 7 の「デバイスとプリンター」。デバイスの木構造の根（`HTREE\ROOT\0`）と子・兄弟・親、根のプロパティ（コンピューターのコンテナー）、コンテナーの無いデバイスはコンピューターのコンテナー、デバイス ノードの状態、クラスのキーとプロパティ、プロパティ キーの一覧、private namespace（境界記述子）、CoSetProxyBlanket を受け入れる、CoDisconnectContext、CoCancelCall、WinSqmAddToStreamEx、NDR の相関式（FC_EXPR）、プリンターの変更通知の中身（全件の読み直し）、プリント サーバーのハンドルにサーバーの値（Architecture など）。参照機で根とデバイスのプロパティを確かめた（取り込みの確認で直したもの） | なし |
| `user32-win7-calculate-popup-position` | user32: `CalculatePopupWindowPosition` を Windows 7 で測った規則（作業領域、揃えた辺を保つ寄せ方、除外矩形の避け方、`TPM_WORKAREA`、不正なフラグ）にする。Windows 7 の音量フライアウトがタスクバーに重なっていた。テストつき（測った 1260 通りすべて一致） | すべて |
| `win32u-win7-dialog-keyboard-cues` | win32u, user32, server: Windows 7 のシェルでは、ダイアログ マネージャーが `WM_INITDIALOG` の後に最上位のダイアログへ `UIS_INITIALIZE` を送り、`DefWindowProc` は最後の入力がキーかマウスかでキーボードの手がかり（フォーカス枠、アクセス キーの下線）を出すか隠すかを決める。サーバーは最後の入力の種類を覚える | Windows 7 のシェル（サーバーの欄はすべて） |
| `comctl32-win7-trackbar-focus-cues` | comctl32: Windows 7 のシェルでは、トラックバーのフォーカス枠を `UISF_HIDEFOCUS` に従わせる（マウスで開いた音量フライアウトに点線の枠が出ていた） | Windows 7 のシェル |
| `kernelbase-calendar-date-functions` | kernelbase・kernel32: Windows 7 の「日付と時刻」（timedate.cpl）が使う暦の関数（`ConvertSystemTimeToCalDateTime`、`ConvertCalDateTimeToSystemTime`、`UpdateCalendarDayOfWeek`、`GetCalendarDateFormat(Ex)`、`IsTimeZoneRedirectionEnabled`）と、月のカレンダー（時計のフライアウト）が使う Vista の暦の関数（AdjustCalendarDate、GetCalendarDaysInMonth、GetCalendarWeekNumber など 9 個）。戻り値・引数の順・範囲・エラーは Windows 7 で測ったとおり。GetCalendarDateFormatEx と UpdateCalendarDayOfWeek は 1 年から。ja-JP の日付の書式（長い日付に曜日なし、短い日付 `yyyy/MM/dd`）、省略した月の名前（「1」）、元号の列挙と省略形を Windows 7 と同じにし、GetDateFormat の `gg` で元号が二度出ないようにする。無いと timedate.cpl が読み込めず、フライアウトにカレンダーが無かった。テスト付き | すべての prefix（書式は ja-JP） |
| `wkscli-logoncli-forwarders` | wkscli・logoncli: Windows 7 が netapi32 から分けた DLL を、netapi32 への転送で足す（samcli、srvcli と同じ）。Windows 7 の「日付と時刻」が遅延読み込みする `NetGetJoinInformation` と `DsGetDcNameW` が失敗していた | すべての prefix |
| `ntdll-win7-module-activation-context` | ntdll: Windows 7 のシェルでは、自分のマニフェストを持たない DLL が、読み込まれたときに有効なアクティベーション コンテキストを持つ（Windows 7 で測った動き）。「日付と時刻」のリンク（Common Controls 6 の SysLink）が作れなかった | Windows 7 のシェル |
| `comctl32-win7-propsheet-page-font` | comctl32: Windows 7 のシェルでは、プロパティ シートの各ページを、そのページ自身のテンプレートのフォント（Common Controls 6 は `DS_SETFONT`、5 は `DS_SHELLFONT`）の単位で大きさを決める（Windows 7 で測った規則）。シートより大きなフォントのページが切れていた | Windows 7 のシェル |
| `shell32-win7-cpl-messages` | shell32: Windows 7 のシェルでは、`Control_RunDLL` がアプレットに送るメッセージの順を Windows 7 と同じにする（パラメータがあるときだけ `CPL_STARTWPARMSW`、0 なら `CPL_STARTWPARMSA`、どちらも開かなければ `CPL_DBLCLK`） | Windows 7 のシェル |
| `shlwapi-win7-registry-ordinals` | shcore・shlwapi: Windows 7 の shlwapi の序数 630（`SHRegGetBoolValueFromHKCUHKLM`。HKCU に値があればそれだけで決め、なければ HKLM、なければ既定値。"1"/"yes"/"true" と "0"/"no"/"false"）と 631（`SHRegSetValue`）を、Windows 7 で測った動きどおりに足す。「日付と時刻」が 630 で「インターネット時刻」タブを足すかを決めていて、別の関数につながってタブが出なかった | すべての prefix |
| `win32u-win7-caption-frames` | win32u, uxtheme: Windows 7 のシェルでは、ビジュアル スタイルが有効な間、Vista 以降向けのプログラム（サブシステムの版 6 以上）のキャプションのある最上位ウィンドウ（ダイアログ、メッセージ ボックス）の枠を、WS_THICKFRAME がなくてもサイズ変更枠の太さ（パディングを含めて 8 ピクセル、上は 30）にする。古いプログラムとクラシックでは、ダイアログの枠（3 ピクセル）のまま。Windows 7 で各スタイルの窓の外形・クライアント・AdjustWindowRectEx を、6.1 と 4.0 でリンクしたプローブで測ったとおり。広がった枠はサイズ変更しない（HTBORDER） | Windows 7 のシェル |
| `user32-win7-title-bar-info` | user32, uxtheme, win32u: Windows 7 のシェルでは、DefWindowProc が `WM_GETTITLEBARINFOEX` に答える。Windows 7 ベーシックではボタンの描いた位置（31x17）と状態（表示 0x8、無効 0x1、なし 0x8000）、タイトル バーはアイコンの右からでキャプションより 1 ピクセル低い。クラシックでは `GetTitleBarInfo` のタイトル バーと状態に、ボタンごとの SM_CXSIZE の枠を 1 ピクセル広げたもの。`GetTitleBarInfo` はシステム メニューが無いとき枠から始める。前は答えず（全部 0）。Windows 7 の実機と同じ（`tests/title-bar-info.c`） | Windows 7 のシェル |
| `uxtheme-themed-frame-hit-test` | uxtheme, win32u: XP と Windows 7 のシェルでスタイルが有効な間、枠の当たり判定を実機に合わせる。大きさを変えられる窓のキャプションでは、XP はスタイルの「サイズ変更の型紙」（CAPTIONSIZINGTEMPLATE。Luna は角の丸みに沿う）が掛かるところで、Windows 7 はツール ウィンドウは型紙、ほかの窓は型紙の余白の外で大きさを変え、隅かどうかは余白で決める。キャプションの下の左右の枠には隅が無く、下の枠の隅は 18 と 17 px。固定枠はキャプションの横の枠もキャプション。WS_BORDER の無い太い枠の隅は実際の枠の太さから数える。`GetTitleBarInfo` のタイトル バーは、アイコンを描くとき（WS_SYSMENU があり WS_EX_DLGMODALFRAME でない）だけキャプションの高さ −1 ずらす。前はクラシックの判定で、隅が左右の枠を 29 px 下まで、キャプションの最下行のアイコンの横が HTNOWHERE。XP と Windows 7 の実機の当たり判定の地図と 1 行ずつ同じ（`tests/frame-hit-test.c`） | XP と Windows 7 のシェル |
| `shell32-win7-rundll-window` | shell32: Windows 7 のシェルでは、コントロール パネルのアプレットを、アプレットのアイコンを持つ隠れた「RunDLL」ウィンドウの持ち物にし、#32770 の小さいアイコンにアプレットのアイコンを入れ（キャプションに出る）、その下の最上位ウィンドウに WS_EX_APPWINDOW を付ける（タスク バーに出る）。Windows 7 の「日付と時刻」を測ったとおり | Windows 7 のシェル |
| `powrprof-power-plans` | powrprof: Windows 7 の電源オプションが使う電源プランの関数（`PowerEnumerate`、`PowerReadACValueIndex` などの読み書き、`PowerGetActiveScheme`・`PowerSetActiveScheme`、名前・説明・単位・範囲・選択肢、`PowerRestoreIndividualDefaultPowerScheme`）。値は Windows 7 と同じくレジストリの `Control\Power`（`PowerSettings` の既定値と `User\PowerSchemes` のプランの値）で、名前と単位は利用者の powrprof.dll.mui から読む。`PowerReadACValue`・`PowerReadDCValue` は、プランの番号が選ぶ「取りうる値」の `SettingValue` をその型で返す（プランのパーソナリティは既定のプランの GUID の REG_BINARY。電源オプションのページの「お気に入りのプラン」）。初めて変えるプランは先に `User\Default\PowerSchemes` に写し、「既定のプランの復元」はそこから戻す。前はほとんどがスタブで、詳細設定は空だった | すべて（Windows 7 の prefix だけがデータを持つ） |
| `shell32-win7-power-options` | shell32: Windows 7 のセッションで、引数の無い「電源オプション」（`control powercfg.cpl`）は、powercpl.dll のページが登録されていればコントロール パネルの窓のページを開き、無ければ `powercfg.cpl,,3`（詳細設定）として開く。前は Windows 7 のコントロール パネルの窓のページを開こうとして何も出なかった | Windows 7 のセッション |
| `netjoin-licensing-check` | netjoin: Windows 7 の netid.dll（システムのプロパティの「コンピューター名」タブ）が import する netjoin.dll と `NetpDomainJoinLicensingCheck`。Windows 7 Professional で測ったとおり、引数に関わらず 0 を返し、何も書かない。前は netjoin.dll が無く、タブが出なかった | すべて |
| `netapi32-name-validate` | netapi32: `NetpwNameValidate`。名前の種類（1〜13）ごとの使えない文字、長さの上限、空の名前、点と空白だけの名前、フラグを Windows 7 で測ったとおりに判定する（正しければ 0、正しくなければ `ERROR_INVALID_NAME`、知らない種類やフラグは `ERROR_INVALID_PARAMETER`）。前はスタブで、Windows 7 の「コンピューター名/ドメイン名の変更」の OK で落ちていた | すべて |
| `ntdll-win7-system-properties-comctl32` | ntdll: Windows 7 のセッションで、Windows 7 自身のプログラム（Wine のものでない .exe で、Windows のディレクトリ、`C:\w7`、Program Files の Windows NT と Microsoft Games にあるもの）も Windows 7 の Common Controls 6 を使う。`ntdll-external-win7-comctl32` の「Windows 7 の DLL」も同じ場所と Common Files の System にあるものに限る（.NET の Windows フォームは自分の DLL のマニフェストをプログラム全体に使うので、Windows 7 の Common Controls でボタンを作って落ちていた）。システムのプロパティ（`SystemProperties*.exe`）のシートとページ（自分のマニフェストを持つ netid.dll が作るページ）を同じ Common Controls にし、prefix に入れた電卓、ペイント、WordPad、ゲームが動く。前はシートが Wine の、ページが Windows 7 の Common Controls で、Wine の PropertySheetW がページを写そうとして落ちていた。電卓は Wine の comctl32 に無い序数 392 を呼んで終わっていた。`C:\windows\Temp` と `C:\windows\Installer` は除く（管理者として動くインストーラーがそこに自分の画面のプログラムを展開し、Windows 7 の Common Controls で落ちていた） | Windows 7 のセッション |
| `ntdll-win7-comctl32-builtin-programs` | ntdll: comctl32 を builtin で読むプログラム（Windows 7 のセッションの Wine のプログラム。control.exe など）は、Windows 7 の DLL が Common Controls 6 を求めても Wine の Common Controls 6 のままにする（前は `ntdll-external-win7-comctl32` が Windows 7 のものに向けて Wine の版 5 が読まれ、Edit が無くてマウスの「ハードウェア」タブが空だった） | Windows 7 のシェル |
| `user32-win7-stretch-keeps-alpha` | user32: Windows 7 のセッションで、`LoadImage` が 32bit のビットマップを大きさを変えて読むとき、`HALFTONE` でなく画素を繰り返して縮め、アルファを残す（Windows 7 で測ったとおり）。前はアルファが消え、Windows 7 のコントロール パネルの窓（shell32 の DirectUI）の絵が透明になって窓が空だった | Windows 7 のセッション |
| `slc-genuine-local` | slc: `SLIsWindowsGenuineLocal` と、`SLGetSLIDList`・`SLGetPKeyInformation`・`SLGetProductSkuInformation`（Wine のほかのライセンスの問い合わせと同じく `SL_E_RIGHT_NOT_GRANTED`）、`SLRegisterEvent`・`SLUnregisterEvent`（成功）。型は SDK の文書のとおり。Windows 7 の「システム」のページ（systemcpl.dll）が import する。前は無いか例外を出すスタブで、ページの窓が落ちていた | すべて |
| `control-win7-system-page` | control: Windows 7 のセッションで、`control system`（スタート メニューの「コンピューター」の「プロパティ」が起動する）が、Windows 7 の systemcpl.dll があれば Windows 7 と同じく「システム」のページ（`shell:::{BB06C0E4-D293-4f75-8A90-CB05B6477EEE}`）を explorer.exe で開く。前は `Control_RunDLL` に渡して何も開かなかった | Windows 7 のセッション |
| `rundll32-shell32-entry-points` | rundll32: Windows 7 と ReactOS のセッションで、Wine の shell32 に無い入口（`Options_RunDLL`。コントロール パネルの「フォルダー オプション」、Windows 7 の「タスク バーと [スタート] メニュー」）を求められたら、同じコマンド ラインを、prefix が置く Wine の rundll32 の複製（シェル自身の DLL を使う名前）で動かし直す。Windows 7 は `C:\w7\w7-rundll32.exe`（64 ビット、`w4w win7 stage`）、ReactOS は `C:\ros\ros-rundll32.exe`（32 ビット、`w4w reactos stage`）。前は「入口が見つからない」で何も開かなかった。Wine の環境変数では、子プロセスが Windows 側の環境を Unix の環境に持たないので切り替えられない。Windows 2000 のセッションでは、shell32 の入口をすべて `C:\win2k\win2k-rundll32.exe`（32 ビット、`w4w win2k stage`）で動かす（XP の rundll32 が XP の shell32 を使うのと同じ。Windows 2000 の「システム」は Wine の shell32 では落ちた） | Windows 7、ReactOS と Windows 2000 のセッション |
| `shell32-win7-applet-name` | shell32: Windows 7 のセッションで、コントロール パネルの項目の `"file.cpl",名前` の名前は applet を選ぶだけで、applet に引数として渡さない（「詳細な電源オプション」が名前を引数として受け取り、Windows 7 のコントロール パネルの窓のページを開こうとして何も開かなかった。引数なしなので `shell32-win7-power-options` の詳細設定が開く） | Windows 7 のシェル |
| `setupapi-bidi-localized` | setupapi: `pSetupIsBiDiLocalizedSystem(Ex)`（右から左に読む言語か）を持ち、FALSE を返す（Windows 7 のマウスとキーボードの「ハードウェア」タブの devmgr.dll が import して、前は起動で止まった） | すべて（新しい関数だけ） |
| `comctl32-win7-listview-double-buffer` | comctl32: Windows 7 のセッションで、`LVS_EX_DOUBLEBUFFER` のリスト ビューは消去が無くても描くときに背景を塗る（前は窓の前の中身を重ね、サウンドのレベル メーターが濃い色になった） | Windows 7 のシェル |
| `win32u-shell32-win7-applet-position` | win32u, shell32: Windows 7 のセッションのコントロール パネルの項目（日付と時刻、マウスなど）を、実機と同じく既定の位置（39px 右・25px 下ずつずれ、作業領域の 1/4 を越えると戻る）に開く。前は画面の左上に開いた | Windows 7 のシェル |
| `setupapi-input-devices` | setupapi, cfgmgr32, newdev, advapi32, shell32: マウスとキーボードの「ハードウェア」タブに Linux のマウスとキーボードを、Windows 7 で測ったハードウェア ID とプロパティのデバイスとして出す（シェルの msmouse.inf・keyboard.inf・input.inf と照らす）。デバイス マネージャーのページが使う関数（クラスとデバイスのプロパティ、ハードウェア プロファイル、クラス インストールのパラメーター、`SetupDiLoadDeviceIcon` など）を持つ。前は一覧が空で、プロパティは未実装の関数で止まった | デバイスは XP・ReactOS・Windows 7・Windows 2000 のシェル。関数はすべて |
| `dtpb-unhandled-parent` | user32, uxtheme, comctl32: Windows 7 では、親が WM_ERASEBKGND と WM_PRINTCLIENT の両方を DefWindowProc に任せたときだけ `DrawThemeParentBackground` が S_FALSE を返し、テーマ付きのチェック ボックスとラジオ ボタンはそのときだけ WM_CTLCOLORSTATIC のブラシで塗る（Windows 7 で測った）。前はいつも塗り、電源オプションのプランの行に灰色の帯が出た。DefWindowProc から uxtheme への新しいフックで判定する | Windows 7 のシェル |
| `shell32-win7-control-rundll-fields` | shell32: Windows 7 では `Control_RunDLL` の「file.cpl,アプレット,パラメーター」を位置で読む（`desk.cpl,Advanced,@Advanced` の 3 番目は @ で始まってもアプレットに渡す。.theme を開く `desk.cpl desk,@Themes /Action:OpenTheme /file:"%1"` のように .cpl の後が空白でもよい。Windows 7 で測った）。前は @ をアプレット番号と読み、画面の解像度ページが開いていた。.theme は何も開かなかった | Windows 7 のシェル |
| `shell32-display-html-extensions` | shell32: Windows 7 の themeui が使う「Display Control Panel HTML Extensions」クラス（{3FC0B520-...}、IBasePropPage と IObjectWithSite。メソッドの順は公開シンボルから）を追加。ページは出さない。前はクラスがなく、ウィンドウの色とデザインが開かなかった | Windows 7 のシェル |
| `shell32-win7-open-control-panel` | shell32: Windows 7 では Open Control Panel オブジェクト（{06622D85-...}、`IOpenControlPanel`。SDK に記載あり）を持ち、名前（System.ApplicationName）の項目を「すべてのコントロール パネル項目」の下にシェルの窓で開く（desk.cpl の `,,2` → 個人設定）。`Control_RunDLL` は引数なしと 3・4 の desk.cpl をディスプレイの「画面の解像度」にする（Windows 7 で測った。desk.cpl そのものはウィンドウの色とデザインを開く） | Windows 7 のシェル |
| `control-win7-name` | control: Windows 7 のシェルでは `control /name 名前 [/page ページ]` を Open Control Panel オブジェクト（`shell32-win7-open-control-panel`）で開く（Windows の記載どおり）。フライアウトの「ネットワークと共有センターを開く」が使う。`control /applet 番号 "ファイル" パラメーター`（`shell32-win7-cp-item-commands` だけが使う）はアプレットをこのプロセスで動かす | Windows 7 のシェル |
| `kernelbase-win7-intl-cpl` | kernelbase: Windows 7 の「地域と言語」（intl.cpl）が kernel32 に求める関数。ポリシーの確認（NlsCheckPolicy は `Software\Policies\Microsoft\Control Panel\International` の値を HKCU、HKLM の順に読む）、変更の通知（何もせず成功）、言語の属性（GetUILanguageInfo/RtlGetUILanguageInfo） | すべてのプログラム |
| `shcore-create-thread-with-handle` | shcore, shlwapi: `SHCreateThreadWithHandle`（shlwapi の序数 615。記載あり）。`SHCreateThread` と同じで、作ったスレッドのハンドルを呼び出し元に渡す。Windows 7 の「ウィンドウの色とデザイン」（themeui）は、寸法・フォント・アイコンの間隔・フラットなメニューをこれで作ったスレッドから `SystemParametersInfoW` で設定する（参照機で themeui のインポートの記録で確かめた）。前は序数が無く、「適用」は「お待ちください」を出してレジストリの配色だけを書き、寸法が変わらなかった | すべてのプログラム |
| `dwmapi-win7-theme-apply` | dwmapi: 64bit の DwmpRestartComposition（序数 103）と DwmpSetAssessmentUsage（序数 120）を S_OK に（デスクトップ ウィンドウ マネージャーが無いので、することはない。引数は読まない）。Windows 7 の個人設定がテーマを当てるときに呼び、stub で閉じていた | 64bit のプログラム（Windows 7 の themeui.dll） |
| `shell32-win7-cp-item-commands` | shell32: Windows 7 の `IOpenControlPanel::Open`（`shell32-win7-open-control-panel`）で、クラスに `Shell\Open\Command` のある項目（サウンド、マウス、キーボード、地域と言語、日付と時刻）はそのコマンドを、ページがあれば後ろに「 ,ページ」を付けて動かす（参照機の Windows 7 で調べた動き）。前はどれもコントロール パネルの窓で開き、個人設定の「サウンド」と「マウス ポインターの変更」が警告の印の窓になっていた。.theme・.themepack: ページが `?` で始まるもの（desk.cpl の `?Theme=パス`）と desk.cpl の `/Action:` は、`w4w win7 stage` が置く `C:\w7\w7-control.exe`（Wine の control.exe の複製で、Windows 7 の DLL を使う）で動かす。themeui が Windows 7 の shell32 にしかないクラスを作り、スライド ショーのテーマのときは rundll32 で落ちていた | Windows 7 のシェル |
| `shell32-win7-applet-wait-answers` | shell32: Windows 7 のアプレットを `w7-control.exe` で動かして待つ間も、メッセージに答える。答えない窓 1 つにつき 2 秒、テーマの適用が止まっていた（.theme を開くと 6 秒） | なし |
| `control-win7-theme-file-page` | control: .theme・.themepack を開くとき、先に個人設定を開いてから desk.cpl に渡し、適用が終わったら個人設定に `WM_THEMECHANGED` を送る。下の段（背景、色、サウンド）が前のテーマのままで、一覧も選んだテーマの所へ動かなかった | なし |
| `shell32-win7-desktop-icons` | shell32: Windows 7 の「デスクトップ アイコンの設定」（個人設定の「デスクトップ アイコンの変更」。desk.cpl が `shell32-display-html-extensions` のオブジェクトに `IShellPropSheetExt` を求めて足すページ）。テンプレートと文字列は Windows 7 の shell32.dll.mui から。表示の切り替え（`HideDesktopIcons\NewStartPanel` と `ClassicStartMenu`）、アイコンの変更と既定値に戻す（HKCU の `Explorer\CLSID\{CLSID}\DefaultIcon`、ごみ箱は Full・Empty）、テーマによる変更の許可を参照機と同じ値で書き、デスクトップを F5 で更新する | Windows 7 のシェル |
| `shell32-win7-pick-icon` | shell32: Windows 7 のシェルの `PickIconDlg`（記載あり）で、Windows 7 の「アイコンの変更」（shell32.dll.mui のダイアログ 1060）を出す。ファイルのアイコンの一覧（今のものを選ぶ。負の番号はリソースの ID）、参照（フィルターは文字列 9020）、アイコンの無いファイルの知らせ（8721）。「既定値に戻す」は出さない（参照機の「デスクトップ アイコンの設定」から開いたときと同じ）。前は stub で何も出なかった | Windows 7 のシェル（ほかは stub のまま） |
| `win32u-uxtheme-win7-metrics-as-given` | win32u, uxtheme: Windows 7 のシェルでは、ウィンドウの寸法を Windows 7 と同じ形で返す。サブシステムの版が 6 以上のプログラムには `SPI_GETNONCLIENTMETRICS` の全体の構造体で枠とパディングの枠を分けて（Windows 7 ベーシックで 1 と 4）、古いプログラムには合計を枠に（参照機で 6.1 と 5.2 のプローブで確かめた）。`SPI_SET*` で設定したフォントは、名前の後ろのバイトも含めてそのまま返す。個人設定はテーマの設定する値とこれらをバイトごとに比べ、Windows 7 ベーシックとハイ コントラストのテーマが、当てた直後に開き直すと（再ログインの後も）「未保存のテーマ」になっていた。uxtheme の保存した寸法の戻しは両方の形を受ける。`GetSystemMetrics` も同じく、6 以上のプログラムには SM_CXFRAME をパディングを除いて（ベーシックで 4）、SM_CXPADDEDBORDER をパディング（4）で返す（古いプログラムは 8 と 0。枠の太さはどちらも 8 のまま）。前はすべてのプログラムに 8 と 0。実機と同じ（`tests/frame-metrics.c`） | Windows 7 のシェル |
| `comctl32-win7-sheet-button-pressed` | comctl32: Windows 7 のシェルでは、コモン コントロール 6 のプロパティ シートのコールバックに、押したボタンを `PSCB_BUTTONPRESSED`（3。記載あり）で知らせる。OK と適用は表のページが `PSN_KILLACTIVE` を受け入れた後、`PSN_APPLY` の前、キャンセルのボタンは `PSN_QUERYCANCEL` の後、`PSN_RESET` の前（参照機でメッセージのフックと `tests/sheet-button-pressed.c` で確かめた順）。Windows 7 の「スクリーン セーバーの設定」はここで設定を書き、前は OK と適用を押しても何も保存されなかった。prsht.h に `PSCB_BUTTONPRESSED` を足す | Windows 7 のシェル |
| `dlls-win7-window-color-preview` | user32, win32u: Windows 7 のシェルでは、「ウィンドウの色とデザイン」のプレビューを Windows 7 と同じに描く。`DrawMenuBarTemp` はプログラムから呼ばれると毎回項目を並べ直し、クラシックのメニュー バーをメニュー バーの色で描き、渡された四角を書き換えない（Wine の非クライアント領域の描画は前のまま）。`DrawCaptionTempW` は窓もアイコンも無いときアイコンを描かず、場所も空けない。`LoadImageW` はシステムのアイコンとカーソルを `LR_SHARED` 無しでは読まない（記載あり。エラー 1813）。どれも参照機で `tests/preview-temp.c` で確かめた。前はタイトル バーを高くするとメニュー バーがアクティブな窓のタイトル バーに重なり、メニューはテーマの灰色の項目で、タイトル バーに既定のアイコンが出ていた | Windows 7 のシェル |
| `win32u-refit-frames` | win32u: シェルのセッションでは、`SPI_SETNONCLIENTMETRICS` で寸法が変わると、開いているすべての窓（ほかのプロセスのものも）の枠を合わせ直す。位置とクライアント領域の大きさはそのままで、窓が大きさを変える（参照機の Windows 7、XP、Windows 2000 と同じ。`SPIF_SENDCHANGE` が無くても、`WM_SETTINGCHANGE` を DefWindowProc に渡さない窓も。`tests/ncm-frames.c`）。窓のスレッドは `WM_WINE_NCMETRICS` を受けて、覚えている寸法とメニューのフォントを読み直す。前は開いていた窓が前の枠のままで、起動し直すまで変わらなかった（XP の画面のプロパティでスタイルを変えても、ログオンし直すまで寸法が変わらなかった。#43）。小さいアイコン（`SM_CXSMICON`）は、XP と違って Windows 7 ではメニューのボタンが大きくなっても 16 のまま（参照機で確かめた）で、Windows 7 のシェルでは XP の決め方を使わない | シェルのセッション（小さいアイコンは Windows 7 のシェル） |
| `win32u-win7-reload-sys-colors` | win32u: Windows 7 と Windows 2000 のシェルでは、`SetSysColors` で変わったシステムの色を、ほかのプロセスも読み直す（すべてのトップレベルの窓のスレッドが `WM_WINE_SYSCOLORS` で読み直してから `WM_SYSCOLORCHANGE` を受ける。変わった色のブラシとペンは消さずに新しくする）。個人設定はテーマの色を別のプロセス（explorer /factory）から設定し、前は Windows クラシックにしてもデスクトップがログオン時の色（Windows 7 のテーマの黒）のまま、ログオンし直すまで変わらなかった | Windows 7、XP、ReactOS、Windows 2000 のシェル |
| `win32u-win7-other-process-children` | win32u, winex11: Windows 7、XP、Windows 2000 のシェルでは、ほかのプロセスの窓に入れた子の窓（スクリーン セーバーの設定のプレビューで、`/p` で起動したスクリーン セーバーの窓）が描いたものを画面に出し、親が描き直しても残す。子の窓は親のトップレベルの X の窓に直接描くので、その DC を放すときにドライバーの描画を送り出し（`X11DRV_ReleaseDC`。`winex11-external-gc-flush` から GC を作るときには送らない）、子のプロセスは `WM_WINE_SURFACEREGION` でトップレベルに知らせて、トップレベルはそれからほかのプロセスの子の窓の場所を自分のサーフェスのクリップから除く（ピクセル形式のある子と同じ）。参照機では `WS_CLIPCHILDREN` の親が WM_PAINT でも GetDC でも子を塗りつぶさない（`tests/foreign-child.c`）。前は「ブランク」（1 度だけ黒く塗る）のプレビューに、ダイアログがプレビューの窓に描くデスクトップの絵が出ていた。XP の画面のプロパティでは、「スクリーン セーバー」タブを開いたとき、別のスクリーン セーバーを選ぶまで前のタブの絵が残っていた（実機の XP でも `tests/foreign-child.c` は PASS） | Windows 7、XP、Windows 2000 のシェル |
| `user32-win7-pointer-scheme` | user32, win32u: Windows 7 のシェルでは、システムのカーソル（`LoadCursor(NULL, IDC_ARROW)` など）を `HKCU\Control Panel\Cursors` の配色のファイル（.cur と .ani）から読む（プロセスごとに 1 回）。Aero のファイルと空の値は今までどおり user32 のカーソル（セッションの X のカーソルのテーマ）。「マウスのプロパティ」やテーマで選んだ配色が保存されるだけで出ていなかった。配色が変わると起動中のプログラムにもすぐ反映する: `SPI_SETCURSORS` を成功にして、フラグによらず `WM_SETTINGCHANGE`（SPI_SETCURSORS）を送る（マウスのダイアログは `SPIF_SENDCHANGE` だけを渡す）。user32 はプロセスの共有のシステム カーソルを配色のファイルでも自前のものでも 1 つのハンドルで持ち、通知を受けると値の変わったカーソルを読み、新しい絵をそのハンドルに入れ替える（`NtUserCallTwoParam_ReplaceCursor`。ドライバーは X のカーソルを作り直す）。参照機と同じく `LoadCursor(NULL, IDC_ARROW)` は前と同じハンドルで新しい絵になる（アニメーションのカーソルも。`tests/scheme-cursors.c`）。 | Windows 7、XP、ReactOS、Windows 2000 のシェル |
| `control-shell32-rundll32-external-applets-from-run` | control・shell32・rundll32: Windows 7 のシェルのセッションで、「ファイル名を指定して実行」の `control`、`control printers`、`ncpa.cpl`、`sysdm.cpl` が Windows 7 の画面を開く（前は Wine のコントロール パネルが開くか、何も出なかった）。`Control_RunDLL` が COM を初期化し、`ShellExecute` がシェルのフォルダーの名前（`::{…}`）をシェルの explorer に渡し、アプレットの無い `sysdm.cpl` はタブの `SystemProperties*.exe` を動かす。どのシェルでも、別の rundll32 を待つ rundll32 がメッセージに答える（Windows 2000 の `ncpa.cpl` は DDE の問い合わせがそこで止まり、開くまで 30 秒かかった） | 外部シェル |
| `shell32-external-open-folders-dde` | shell32: プログラムが `ShellExecute` でフォルダーを開くと、シェルの窓で開く。XP では失敗（30）していた（DDE の topic の登録が無く、あっても命令の表示方法と ID が空だった）。フォルダーの ID リスト（XP）と `::{…}` の名前（XP・2000・ReactOS）でも開く。`tests/open-folders.c` | 外部シェル |
| `shell32-win7-programs-and-features` | shell32, advapi32, winsta: Windows 7 のシェルで、Windows 7 の「プログラムと機能」（appwiz.cpl）を使えるようにする。`appwiz.cpl` はコントロール パネルのページを開く（Windows 7 SP1 の appwiz.cpl にはアプレットが無い。Wine の mshtml と mscoree が使う `appwiz.cpl install_gecko` などは Wine のものに渡す）。グループ ポリシーのアプリケーション（`GetManagedApplications` は記載あり、`GetLocalManagedApplicationData`）は無しと答え、`WinStationGetTermSrvCountersValue`（構造体は phnt の winsta.h）はセッション 1 つと答える。前はどちらも関数が無く、ページを開くか、アンインストールを始めるとウィンドウが落ちた | shell32 は Windows 7 のシェル、ほかはすべてのプログラム |
| `ntdll-winsta-win7-switch-user` | ntdll, wineboot, winsta: Windows 7 のスタート メニューの「ユーザーの切り替え」。ワークステーションの版に VER_SUITE_SINGLEUSERTS、共有データに VER_SUITE_TERMINAL とコンソールのセッション 1 を持たせ（実機で測った値）、`WinStationDisconnect` で画面をロックしてログオン画面に切り替える | Windows 7 のシェル（`WinStationDisconnect` は外部シェルのセッション） |
| `netapi32-win7-user-accounts` | netapi32: Windows 7 のシェルでは、`NetQueryDisplayInformation` のレベル 1（名前順）をアカウント プロバイダー（`netapi32-local-accounts`）から返し、`NetUserChangePassword` は古いパスワードをプロバイダーの `AccountProviderLogonUser`（セッションの利用者の PAM）で確かめてレベル 1003 で新しいものにする。`NetUserModalsGet` のレベル 0 は Windows の既定（最小の長さ 0、最長 42 日、履歴なし）を返す。Windows 7 の「ユーザー アカウント」の「別のアカウントの管理」とパスワードの変更が使う | 一覧とパスワードの変更は Windows 7 のシェル（プロバイダーがあるとき）、レベル 0 はすべてのプログラム |
| `advapi32-win7-logon-user` | advapi32: Windows 7 のシェルでは、ローカルのアカウントの `LogonUserW` をアカウント プロバイダーで確かめる（空のパスワードは `ERROR_ACCOUNT_RESTRICTION`、違えば `ERROR_LOGON_FAILURE`）。「ユーザー アカウント」は空のパスワードを試して、パスワードがあるかを見る。前はスタブで常に成功し、どのアカウントもパスワードなしと出た | Windows 7 のシェル（プロバイダーがあるとき） |
| `ole32-win7-elevation-moniker` | ole32: Windows 7 のシェルでは、昇格のモニカー「Elevation:Administrator!new:{CLSID}」（CoCreateInstanceAsAdmin、記載あり）でクラスをプロセス内に作る。シェル以外のプロセスは、マニフェストで昇格を求めたプログラムと同じくローダーの方法でトークンを昇格したものにする（「ユーザー アカウント制御の設定」がそれを確かめる）。管理者のパスワードは Linux 側（polkit）が聞く。前は MK_E_SYNTAX で、盾の付いたリンクが何もしなかった。`BIND_OPTS2` に `CLSCTX_ACTIVATE_32_BIT_SERVER` があれば 32 ビットの dllhost.exe に作る（「プログラムと機能」での 32 ビットのプログラムのアンインストール。前はエラーになった） | Windows 7 のシェル |
| `samlib-win7-account-provider` | samlib: Windows 7 のシェルでプロバイダーがあるとき、shacct.dll が使う SAM（接続、ドメイン、名前と RID の対応、クラス 21・28・29 の問い合わせとクラス 28 の設定。構造体は phnt の ntsam.h）を、LookupAccountName/Sid と NetUserGetInfo の上に持つ。パスワードのヒントと画像は `HKLM\Software\win4wine\SAM\<RID>` に置く。使わない関数は中止せず STATUS_NOT_IMPLEMENTED | Windows 7 のシェル（プロバイダーがあるとき） |
| `userenv-win7-delete-profile` | userenv: Windows 7 のシェルでは `DeleteProfileW` を成功にする（ホームは消さない。アカウントの削除もホームを残す）。「ユーザー アカウント」はアカウントの前にプロファイルを消し、失敗するとそこで止まっていた | Windows 7 のシェル |
| `winsta-win7-console-session` | winsta: Windows 7 のシェルでは、セッションの利用者の「Console」のセッション 1 つを `WinStationEnumerateW` と `WinStationQueryInformationW`（WinStationInformation。構造体は phnt の winsta.h）で返す。`WinStationFreeMemory` を実装。「ユーザー アカウント」がアカウントの削除の前にログオン中かを見る | セッションは Windows 7 のシェル、FreeMemory はすべてのプログラム |
| `winbio-no-units` | winbio: 生体認証の装置の無いコンピューター（装置・プロバイダーは 0 個、セッションは WINBIO_E_INVALID_UNIT、資格情報は無し）。「ユーザー アカウント」がアカウントの削除の前に指紋の資格情報を消そうとして、スタブでシェルが落ちていた | すべてのプログラム |
| `vaultcli-no-service` | vaultcli: 資格情報コンテナーのサービスの無いクライアント（コンテナーは見つからない、ERROR_NOT_FOUND）。Windows 7 の vaultcli.dll はサービスが無いと落ち、「資格情報マネージャー」を開くとシェルが終わっていた | すべてのプログラム |
| `setupapi-win7-device-manager-classes` | setupapi, win32u: Windows 7 の「デバイス マネージャー」で、デバイスの種類にアイコンと訳した名前を出す。画像リストを Windows 7 の comctl32 で作り、画面を調べ直すときにディスプレイとモニターの種類の名前とアイコンを消さない | comctl32 の選択は Windows 7 のシェル。ほかはなし |
| `setupapi-win7-system-devices` | setupapi: Windows 7 の「デバイス マネージャー」に、Linux の USB のコントローラー・ハブ・機器、ディスク、CD/DVD ドライブを出す（見るだけ）。/sys から読み、Windows 7 で測ったハードウェア ID で、Windows 7 の INF と照らす。機器の名前（`DEVPKEY_NAME`）に、レジストリの FriendlyName も使う | デバイスは Windows 7 のシェル。名前はすべて |

### `win2k`: Windows 2000 のシェル

Windows 2000 の explorer とその DLL（yuyukkuri さんの PR #14 から引き継いだもの）のためのものです。

| 名前 | 内容 | opt-in |
|---|---|---|
| `user32-win2k-system-icons` | user32: Windows 2000 のシェルでは、システムのアイコンを Windows 2000 の user32.dll（データとして `C:\win2k\res\user32-win2k.dll`）から読み、モジュール無しの番号 100〜105 もそのアイコンにする（explorer はスタート ボタンの旗を `LoadImageW(NULL, 105)` で読む） | Windows 2000 のシェル |
| `user32-win2k-composed-icons` | user32: Windows 2000 のシェルでは、`CreateIconIndirect` が DIB セクションでないビットマップのアルファを使わない（2000 に半透明のアイコンは無い）。2000 の shell32 は、アイコンの登録が無い種類のファイルに、紙の上へプログラムの小さいアイコンを描いたものを使う。描いた一部だけにアルファが付き、紙が透明になって、フォルダーのアイコンが空白になっていた | Windows 2000 のシェル |
| `shell32-win2k-registered-folders` | shell32: Windows 2000 のシェルでは、`_SHRegisterFolders` が既定の英語のパスでなく登録されたフォルダを作る。日本語の prefix で空の「Programs」がスタート メニューの項目として出ていた | Windows 2000 のシェル |
| `shell32-win2k-profile-layout` | shell32, wineboot: Windows 2000 のシェルでは、Windows 2000 のプロファイルの配置にする。`%ALLUSERSPROFILE%`・`%PUBLIC%`・`%ProgramData%` は Documents and Settings\All Users、User Shell Folders に無いフォルダ（管理ツール）は Shell Folders から読み、セッションの環境は ALLUSERSPROFILE と HOMEPATH `\` を持ち LOCALAPPDATA を持たない。スタート メニューに All Users の項目と管理ツールが出る | Windows 2000 のシェル |
| `win32u-win2k-display-mode-fields` | win32u: Windows 2000 のシェルでは、`EnumDisplaySettingsExW` の一覧のモードに深さ・大きさ・表示のフラグ・リフレッシュ レート（不明なら 1）だけを持たせる。Windows 2000 の「画面のプロパティ」の「設定」がこれで開く | Windows 2000 のシェル |
| `kernelbase-win2k-console-session` | kernelbase: Windows 2000 のシェルでは、`ProcessIdToSessionId` がコンソールのセッション（Wine では 1）を 0 と答える（Vista より前はコンソールが 0）。Windows 2000 の「電源オプション」は CPL_INIT でセッション 0 でなければ止まり、コントロール パネルに出なかった。これで電源設定を一覧し、`dlls-power-options-to-linux` の powrprof で保存し、セッションが XP と同じく Linux のモニターの電源とスタンバイに反映する（原因は PR #14 が見つけたもの） | Windows 2000 のシェル |
| `win32u-sys-colors-temp` | win32u, user32: SetSysColorsTemp の色（`user32-sys-colors-temp`）を win32u にも渡し、そのプロセスで win32u が描くもの（DrawCaptionTemp、DrawEdge など）も、戻されるまでその色と、その色のブラシとペンで描く（Windows と同じ）。Windows 2000 の「画面のプロパティ」の「デザイン」の見本のタイトル バーが、選んだ配色でなく使用中の色のままだった | SetSysColorsTemp を呼ぶプログラム（画面のプロパティ） |
| `setupapi-win2k-connection-name` | setupapi: Windows 2000 のシェルでは、Linux のインターフェイスの接続の名前を Windows 2000 の netshell.dll の「ローカル エリア接続」（文字列 16022。無線も同じ）にし、Windows と同じく 2 つ目から番号を付ける。XP と Windows 7 の文字列（1811、1813）は Windows 2000 の netshell.dll に無く、英語の名前になっていた | Windows 2000 のシェル |
| `ntdll-win2k-explorer-image-list-depth` | ntdll: Windows 2000 のシェルでは、w2k-explorer.exe が色深度を指定せずに作るイメージ リスト（`ImageList_Create`）を 24 ビットにする。Windows 2000 の comctl32 では 4 ビットになり、今の Linux のプログラムの通知領域のアイコン（入力メソッドのキーボードなど）が黒い四角になっていた。yuyukkuri さんの PR #14 から | Windows 2000 のシェル |
| `win32u-win2k-menu-bar-layout` | win32u: Windows 2000 のシェルでは、メニュー バーの項目をバーの上端から並べ（余りの 1 行は下。XP と同じ）、バーの文字を DT_VCENTER より 1 ピクセル上に描く。yuyukkuri さんの PR #14（Windows 2000 で測った） | Windows 2000 のシェル |
| `win32u-external-shared-window-icons` | win32u: Win4WineIcon・Win4WineIconSm の窓のプロパティで、窓のアイコン（WM_SETICON）を所有者がサーバーに置き、別のプロセスの窓の題名の描画（DrawCaptionTemp の DC_ICON）がそれを使う。Windows 2000 のタスク バーは各ボタンを DrawCaptionTemp（DC_NOSENDMSG）で描き、WM_GETICON を送らないので、WM_SETICON だけでアイコンを付ける Linux のアプリ（プロキシの窓）のボタンが Windows のロゴになっていた。描くアイコンは `win32u-external-foreign-icons` の他のプロセスのアイコン。トップレベルの窓のアイコンが変わると、Windows と同じく RegisterShellHookWindow の窓（`user32-shell-hook-subscriptions`）に HSHELL_REDRAW を送り、ボタンが描き直される（表示の後で WM_SETICON する Wine のプログラム） | 外部シェルのセッション |
| `comctl32-win2k-start-button-bitmap` | comctl32: Windows 2000 のスタート ボタン（Win4WineStartButton）のビットマップを XP クラシックより 2 ピクセル右に描き、枠の内側で切る。押したときはビットマップを 1 ピクセル右下に動かし、フォーカスの四角形を縁から 3 ピクセル内側に描く（実機と同じ） | Windows 2000 のシェル |
| `setupapi-win2k-disk-prompts` | setupapi: Windows 2000 と XP の「画面のプロパティ」のフォント サイズ（font.inf）が、Windows と同じく聞く。キューのファイルがすべてあれば、`SetupScanFileQueue` が `SPQ_SCAN_INFORM_USER` でシェルの setupapi.dll のメッセージ（0xEA68）で今のファイルを使うか聞く。既定のコールバックは、元にファイルが無いと `SetupPromptForDisk` で聞く（持ち主が隠れていれば飛ばす。wineboot は rundll32 の隠れた窓で wine.inf を入れる）。前は同じフォルダを答え続け、フォントが無いと「画面のプロパティ」が固まっていた | Windows 2000 と XP のセッション（スキャンの確認はシェルの setupapi.dll を名指す prefix） |
| `shell32-external-win2k-no-vista-folders` | shell32: prefix の更新（`wineboot -u`）のとき、Windows 2000 に無いフォルダー（Music・Videos・Contacts・Downloads・Links・Saved Games・Searches、共通の Music・Pictures・Videos など）を作らず、登録もしない。Temp と Microsoft は、登録されている Windows 2000 の場所に作る。前は更新のたびに All Users とユーザーのフォルダーに増えていた（w4w が空のものを片付けていた）。`shell32-win2k-registered-folders`・`shell32-win2k-profile-layout` の続き | Windows 2000 のシェル |
| `win32u-external-win2k-inactive-press` | win32u: Windows 2000 のシェルでは、マウスで押された窓が `MA_NOACTIVATE` と答えたら、そのスレッドには離す処理が終わるまで前面の窓を無し（`GetForegroundWindow` が NULL）と答える。Windows では押した時点でそうなる（`tests/noactivate-click.c`）。Windows 2000 のタスク バーは、前面の窓がボタンの窓のままだと何もしないので、作業中のボタンを押しても最小化されなかった。実際の前面とキーボードの行き先は変えない | `WIN4WINE_SHELL=win2k` |

### `storage`: ドライブとリムーバブル メディア

mountmgr.sys が UDisks2 に従ってドライブを作り、取り出せるようにするものと、ドライブの情報を速く答えるものです。

| 名前 | 内容 | opt-in |
|---|---|---|
| `mountmgr-udisks2-signals-only` | mountmgr: D-Bus の PropertiesChanged を UDisks2 のものだけ受け取る。ほかのサービスのシグナルのたびに CPU を使っていた（LunaticOS 0162） | なし |
| `mountmgr-drive-change-notifications` | mountmgr: ボリュームの到着はマウントされたときに 1 回、取り外しも知らせる。UDisks2 の変化のたびに DBT_DEVICEARRIVAL を送り、ディスクの窓が何度も開いていた（LunaticOS 0163） | なし |
| `mountmgr-eject-disc-images` | mountmgr: マウントしたディスク イメージ（ループデバイスの CD・DVD）を「取り出し」でアンマウントする（LunaticOS 0164） | なし |
| `mountmgr-removable-disks` | mountmgr: USB メモリとメモリーカードを、1 つのドライブ文字の「リムーバブル ディスク」にする。パーティションの無いハイブリッドの USB メモリのディスク全体や、暗号化した USB メモリの外側にはドライブを作らない（LunaticOS 0168） | なし |
| `mountmgr-eject-sticks` | mountmgr: USB メモリの「取り出し」と「ハードウェアの安全な取り外し」で、アンマウントして電源を切る（暗号化したものは先にロックする）（LunaticOS 0169） | なし |
| `mountmgr-free-removed-letters` | mountmgr: 外したドライブの文字を空ける。Wine を止めている間に抜いたものの残りも起動時に消す（LunaticOS 0170） | なし |
| `ntdll-network-drives-no-stat` | ntdll: つながらないネットワーク ドライブがあっても、そのドライブ以外の処理を待たせない。Unix のパスを Windows のパスにするたびに全ドライブを stat していた（LunaticOS 0174） | なし |
| `ntdll-mountmgr-drive-device-eject` | ntdll・mountmgr: ReactOS のシェルの「取り出し」で、マウントしたディスク イメージ（と USB メモリ）を取り出す。ReactOS は `\\.\E:` を開いて、ロック、`FSCTL_DISMOUNT_VOLUME`、取り出しの許可、`IOCTL_STORAGE_EJECT_MEDIA` を送るが、Wine はドライブの Unix のデバイス（ループ デバイスなど、root と disk のグループしか開けない）を開いてアクセス拒否になっていた。ユーザーが Unix のデバイスを開けないドライブは、DOS 名がリンクする mountmgr のデバイスを開き、mountmgr はディスク イメージと USB メモリへのディスマウントと取り出しの許可に応える（XP は mountmgr のボリュームを開くので前から動いていた。取り込みの確認で直したもの） | なし |
| `mountmgr-disc-image-bus-type` | mountmgr: ディスク イメージ（ループ デバイスの CD ドライブ）の `STORAGE_DEVICE_DESCRIPTOR` の BusType を `BusTypeFileBackedVirtual` にする（Windows でマウントした ISO と同じ。`ntddstor.h` に `BusTypeVirtual` と `BusTypeFileBackedVirtual` を足す）。XP の「ハードウェアの安全な取り外し」が、コンピュータ自身の CD ドライブを「ディスク イメージ」として出していた（取り込みの確認で直したもの） | なし |
| `kernelbase-drivetype-volume-guid` | kernelbase: `GetDriveTypeW` がボリュームの GUID のパス（`\\?\Volume{...}\`）を受け付け、そのボリュームの種類を返す（最初のマウント ポイントに置き換える）。Windows 2000 の shell32 はドライブの種類をこのパスで聞き、DRIVE_UNKNOWN だとマイ コンピュータのドライブ名が化けていた。参照機の Windows 7 では `C:\` と同じ 3（`tests/expand-paths.c`） | すべてのプログラム |
| `kernelbase-external-drive-types` | kernelbase・mountmgr.sys: ドライブの種類を、ドライブの構成が変わらない間、最長 1 秒覚える。前は窓を 1 つ開くたびに 100 回以上、ルートを開いて調べていた（CD-ROM が遅い） | 外部シェル |
| `kernelbase-external-optical-drive-asked-once` | kernelbase: 光学ドライブの `GetVolumeInformationW` の答えを、0.5 秒間（ドライブの変化があればそこまで）覚える。装置を開く間（30〜55 ms）は wineserver がどのプログラムにも答えられず、フォルダーの窓は 1 回に 2 度聞く | 外部シェル |
| `kernelbase-drives-in-one-go` | kernelbase: `GetLogicalDrives` が、オブジェクトを 1 個ずつではなくまとめて受け取る。XP のエクスプローラーの起動で要求が約 260 回減る | なし |
| `kernelbase-ntdll-external-shown-file-system` | kernelbase・ntdll: ドライブのプロパティの「ファイル システム」に、Linux の本当の名前（ext4、btrfs など）を出す。前はどれも NTFS だった。名前を変えるのは `shell32.dll` が尋ねたときだけで、ほかのプログラムには今までどおり NTFS と答える（アクセス権と大きいファイルが使えるかをこの名前で決めるものがあるため）。`tests/shown-file-system.c` | 外部シェル |

### `network`: ネットワーク（接続、ドライブ、共有、アカウント、アクセス権）

XP の「ネットワーク ドライブの割り当て」「共有」タブ、「ユーザー アカウント」を Linux（Samba とアカウント）につなぎ、ファイルのアクセス権を Linux の権限と合わせるものと、
XP、ReactOS、Windows 7 と Windows 2000 の「ネットワーク接続」と TCP/IP の設定を、Linux のインターフェースにつなぐものです。

| 名前 | 内容 | opt-in |
|---|---|---|
| `mpr-persistent-connections` | mpr: 覚えたネットワーク ドライブを再接続し、UNC 名を答える。CONNECT_INTERACTIVE の接続もネットワーク プロバイダーに渡す（LunaticOS 0171） | なし |
| `mpr-external-connect-dialogs` | mpr: 「ネットワーク ドライブの割り当て」と「切断」で、XP の mprui.dll のダイアログを出す（stub で何も起きなかった）。Windows 2000 の mprui.dll の接頭辞の無い名前も使う（LunaticOS 0172） | あり |
| `credui-credential-control` | credui: CredUIInitControls が資格情報のコントロール（ユーザー名とパスワードの欄）を登録する。「別のユーザー名で接続」が開けなかった（LunaticOS 0173） | なし |
| `mpr-network-browsing` | mpr: ネットワーク プロバイダーのコンピュータと共有フォルダを XP のシェルがたどれるようにする（WNetGetProviderTypeW など）。「ワークグループのコンピュータを表示する」が開けなかった（LunaticOS 0175） | なし |
| `netapi32-local-shares` | netapi32: このコンピュータの共有の関数（NetShareAdd など）を、登録された共有プロバイダー（`linuxshare.dll`、Samba の usershare）に渡す。XP の「共有」タブでフォルダを共有できる（LunaticOS 0176） | あり（プロバイダーがあるとき） |
| `hnetcfg-no-firewall-services` | hnetcfg: Wine にはファイアウォールが無いので、どのサービスも有効と答える。「共有」タブの項目がすべて灰色だった（LunaticOS 0177） | なし |
| `advapi32-effective-rights` | advapi32: GetEffectiveRightsFromAclW を実装する（stub だった）。「ネットワーク ユーザーによるファイルの変更を許可する」の状態が分かるようにする（LunaticOS 0178） | なし |
| `netapi32-local-accounts` | netapi32: このコンピュータのアカウントの関数（NetUserAdd など）を、登録されたアカウント プロバイダー（`linuxaccounts.dll`、Linux のユーザー）に渡す。XP の「ユーザー アカウント」が使う（LunaticOS 0179） | あり（プロバイダーがあるとき） |
| `advapi32-local-account-names` | advapi32: プロバイダーのアカウントに LookupAccountSidW などで名前を付ける（LunaticOS 0181） | あり（プロバイダーがあるとき） |
| `control-external-userpasswords2` | control: `control userpasswords2` で XP の「ユーザー アカウント」を開く（LunaticOS 0182） | あり |
| `control-external-shell-folders` | control: XP、ReactOS、Windows 2000 のシェルのセッションで、「ファイル名を指定して実行」の `control` と `control printers` が、シェルのコントロール パネルと「プリンタと FAX」を開く（`explorer.exe` にフォルダのパスを渡し、`explorer-external-folder-shell` でシェルの explorer に届く）。それぞれ Wine のコントロール パネルが開くか、何も開かなかった。Windows 7 の `control printers`（デバイスとプリンター）は変えない（取り込みの確認で直したもの）。XP のシェルでは `control desk.cpl` などのアプレットも、XP のシェルと同じく `C:\windows\rundll32.exe` と XP の shell32 で開く（前は Wine の 64bit の desk.cpl が開いた。LunaticOS 0210）。Windows 2000 のシェルでは `C:\win2k\win2k-rundll32.exe` と Windows 2000 の shell32 で開く | あり |
| `advapi32-inheritance-source` | advapi32: GetInheritanceSourceW と FreeInheritedFromArray を足す。持ち主だけが開けるフォルダの「共有」タブが開けなかった（LunaticOS 0183） | なし |
| `server-external-folder-admins` | server: XP のセッションで、自分のフォルダの DACL に Administrators も入れる。共有をやめたフォルダをもう一度共有できなかった（LunaticOS 0184） | あり（XP のセッション） |
| `server-external-home-closed` | server: XP のセッションで、ホームフォルダ（マイ ドキュメント）をほかの人に開く DACL を受け付けない（LunaticOS 0185） | あり（XP のセッション） |
| `advapi32-dacl-protection` | advapi32: SetSecurityInfo で保護した DACL を保護したままにし、継承のエントリを重ねない（LunaticOS 0186） | なし |
| `server-external-unix-rights` | server: XP のセッションで、XP のアクセス権（DACL）を Linux の POSIX ACL とモードに反映し、Linux 側の権限から XP の DACL を作る。「共有」タブの文言どおりのことが Linux のプログラムにも効く（LunaticOS 0187） | あり（XP のセッション） |
| `advapi32-tree-reset-security` | advapi32: TreeResetNamedSecurityInfoW を実装する（成功を返すだけの stub だった）。「このフォルダをプライベートにする」が中のファイルまで届く（LunaticOS 0188） | なし |
| `server-external-shown-lists` | server: XP のセッションで、保存した DACL は Linux の権限と合っている間だけ見せる。`chmod` の後も古い DACL が見えていた（LunaticOS 0189） | あり（XP のセッション） |
| `advapi32-external-inherit-walk` | advapi32: XP のセッションで、フォルダの新しい権限を中のファイルとフォルダにも反映する（LunaticOS 0190） | あり（XP のセッション） |
| `iphlpapi-dhcp-enabled-from-tcpip-parameters` | iphlpapi: GetAdaptersInfo の DhcpEnabled を、Windows と同じくアダプタの TCP/IP の設定（`Tcpip\Parameters\Interfaces\{GUID}` の `EnableDHCP`）から答える（値が無ければ前と同じく TRUE）。前はいつも TRUE で、ReactOS の TCP/IP の画面がいつも「自動的に取得する」だった | 値のある prefix（ReactOS のシェルの prefix）だけ変わる |
| `setupapi-reactos-network-adapters` | setupapi: ReactOS のシェルのセッションで、ネットワーク アダプタのクラス（すべてのクラス）を数えるとき、Linux の Ethernet と無線のインターフェイスを Windows のクラス インストーラと同じ形のデバイスにする（`Enum\Root\NET`、ドライバのキーの `NetCfgInstanceId`、接続の名前、TCP/IP の設定。設定の補助の `adapters` から）。TCP/IP の設定の変更を待ち、変わったアダプタの設定を NetworkManager のプロファイルに渡す（`ipv4-set`）。前は ReactOS のネットワーク接続が空だった | ReactOS のシェル、設定の補助のあるセッション |
| `setupapi-win7-network-components` | setupapi: `pSetupLoadIndirectString`（`@inf,%str%;既定` は `DriverStore\<言語>\<inf>_loc` の訳から、`@module,-id` はモジュールの文字列から。戻り値とエラーは Windows 7 で測ったとおり）、デバイスのクラスのイメージ リストとアイコン（`IconPath` から）、`SetupDiGetDeviceInfoListClass` などを持つ。Windows 7 のセッションでは `setupapi-reactos-network-adapters` のアダプタのドライバのキーに Windows 7 と同じ値（`ComponentId`、インターフェイスの種類、バインド）を書き、アダプタが変わったらバインド（`Control\Network\Config`）を消して netcfgx.dll に作り直させる。読み直す前に待っている設定を NetworkManager に渡す。前は接続のプロパティにコンポーネントが無く、TCP/IP のプロパティが開かなかった | 新しい関数はすべて、アダプタのキーは ReactOS と Windows 7 のシェル、バインドは Windows 7 のシェル |
| `setupapi-xp-network-adapters` | setupapi: XP のシェルのセッションでも `setupapi-reactos-network-adapters` のネットワーク アダプタのデバイスを書き、XP の netcfgx.dll が読むドライバのキーの値（`Linkage` の `Export`、上のバインドは TCP/IP だけ。Windows 2000 も同じ）を書く。接続の名前は XP の「ローカル エリア接続」。デバイスの `ConfigFlags` を残し、無効にした接続はプロファイルが有効になるまで無効のまま。設定の補助が一覧を出せなかったときはデバイスを消さない | XP、ReactOS、Windows 7 と Windows 2000 のシェル |
| `rasdlg-win7-manual-dial` | rasdlg: `RasUserGetManualDial`（手動ダイヤルしない。管理者と同じ）、`RasUserEnableManualDial`、`RasUserPrefsDlg` を持つ（Windows 7 のネットワーク接続の netshell.dll が import して、前は開くと止まった） | すべて（新しい関数だけ） |
| `combase-local-server-in-process` | combase: `InprocServer32` に `LocalServerInProcess` のあるクラスは、ローカル サーバーとして求められたときもプロセスの中に作る（Windows 7 のネットワーク接続はサービスの接続マネージャーを求め、prefix にそのサービスは無い） | その値のあるクラス（Windows 7 の prefix の netman.dll のクラス） |
| `netman-win7-connections` | netman: 接続マネージャーと LAN の接続マネージャーが、ネットワーク アダプタ（`setupapi-win7-network-components` の Linux のインターフェイス）の LAN 接続を数え、`INetConnection`（名前、状態、プロパティ）と `INetLanConnection`（デバイスの GUID）、LAN 接続の作成を持つ。netcon.idl にそのインターフェイス。前は netman.dll がクラスを持たず、Windows 7 のネットワーク接続が空だった | netman.dll を使うもの（Windows 7 のネットワーク接続） |
| `iphlpapi-win7-internal-store` | iphlpapi: Windows 7 の tcpipcfg.dll が使う `Internal*` の関数（ストア: 0 保存した設定、1 今の設定、2 両方。Windows 7 で測ったとおり）と `Initialize*Entry`、`ConvertIpv4MaskToLength` を持つ。保存した設定はアダプタのレジストリの TCP/IP の設定で、`setupapi-win7-network-components` が NetworkManager に渡す。前は TCP/IP のプロパティが開くと止まった | すべて（新しい関数だけ） |
| `dnsapi-dhcpcsvc-mswsock-win7-apply` | dnsapi、dhcpcsvc、mswsock: TCP/IP のプロパティが「OK」で呼ぶ `DnsQueryConfigDword`、`DnsSetConfigDword`、`DnsResolverOp`、`DhcpHandlePnPEvent`、`MigrateWinsockConfiguration` が成功を返す（設定そのものはレジストリから `iphlpapi-win7-internal-store` で渡る） | すべて（新しい関数だけ） |
| `rpcrt4-inq-server-princ-name` | rpcrt4: `RpcMgmtInqServerPrincName(A/W)` が `RPC_S_BINDING_HAS_NO_AUTH` を返す（Windows 7 の接続の「状態」が NLA のサーバーに聞いて、前は止まった） | すべて（新しい関数だけ） |
| `netman-win7-rename` | netman: LAN 接続の「名前の変更」が名前を `Control\Network\{クラス}\{GUID}\Connection` の `Name` に書く（Windows と同じ場所。前は何もしなかった） | netman.dll の LAN 接続 |
| `rtutils-tracing-api` | rtutils: トレースの API の残り（`TraceDeregister*`、`TracePrintf*`、`TraceVprintfEx*`、`TracePutsEx*`）が成功を返し、rtutils のチャンネルに出す（XP の netshell.dll と 802.1X の DLL が import して、前は読み込めなかった） | すべて（新しい関数だけ） |
| `mprapi-admin-server-connect` | mprapi: `MprAdminServerConnect` が `RPC_S_UNKNOWN_IF` を返す（ルーティングとリモート アクセスのサービスが無いときの XP の値。XP で測った）。`MprAdminServerDisconnect`、`MprConfigServerDisconnect`、`MprConfigBufferFree` も持つ（XP の TCP/IP のプロパティが「OK」で呼ぶ） | すべて（新しい関数だけ） |
| `netman-xp-connections` | netman: XP のネットワーク接続のためのグループ ポリシーのクラス（`{BA126AD8-...}`、どの変更も許す）、XP の形の `INetLanConnection` の情報（通知領域のアイコンと接続が限られたときの通知のチェック。接続のキーに残す）、アイコンを出す接続の特性 0x10、接続マネージャーの接続ポイント（`INetConnectionNotifySink` に、状態、アドレス、名前、プロパティの変化を XP で測った順で知らせる。Windows 2000 のシェルではプロパティの変化を `NETCON_PROPERTIES` の形で渡す。リンクは `MediaConnectState` で見る）、「無効にする」「有効にする」（Linux のインターフェイスを設定の補助で切断・接続し、デバイスを無効の印にする） | netman.dll の LAN 接続（XP の形と特性は XP と Windows 2000 のシェルだけ） |
| `ndis-xp-connection-statistics` | ndis.sys: XP の接続の「状態」が使う `IOCTL_NDIS_RESERVED7`（OID の一覧を受け取り、{OID, 大きさ, 値} を並べて返す。XP で測った形）で、カウンター、リンクの速度、メディアの状態、接続している秒数を返す。どちらの ioctl もインターフェイスの今の値を読む（nsiproxy.sys と同じプロセスなので、要求を保留して別のスレッドで答える） | ndis.sys |
| `nsiproxy-link-speed` | nsiproxy.sys: インターフェイスのリンクの速度を `/sys/class/net/<名前>/speed` から読む（前は Linux では速度が無かった） | Linux |
| `ndis-netbt-devices` | ndis.sys: インターフェイスごとに NetBIOS over TCP/IP のデバイス（`\Device\NetBT_Tcpip_{GUID}`）を作り、XP の「修復」が送る名前のキャッシュの消去（0x210078）と名前の解放・再登録（0x2100cc）に成功を返す（Wine は NetBIOS の名前を持たないので、することは無い。前はデバイスが無く「NetBT の消去」で止まった） | ndis.sys |
| `iphlpapi-flush-ip-net-table` | iphlpapi: シェルのセッションで、`FlushIpNetTable` が設定の補助（`settings neigh-flush`）で Linux のインターフェイスの IPv4 の近隣を消す（root の補助を polkit が管理者のパスワードの後に動かす。断られたら `ERROR_ACCESS_DENIED`。前はスタブで、XP の「修復」が「ARP キャッシュの消去」で止まった） | シェルのセッションの `FlushIpNetTable` |
| `dhcpcsvc-repair-renew` | dhcpcsvc: `DhcpAcquireParameters(ByBroadcast)` がリースを取り直す（設定の補助の `device 名前 renew` で NetworkManager のデバイスを接続し直す）、`DhcpStaticRefreshParams` が成功を返す（Linux は DNS に名前を動的に登録しない。前は XP の「修復」がこれらのスタブを呼んでシェルが終わった） | dhcpcsvc.dll |
| `dhcpcsvc-notify-config-change` | dhcpcsvc: `DhcpNotifyConfigChange(Ex)` と `DhcpFallbackRefreshParams` が成功を返す（XP の TCP/IP のプロパティが新しいアドレスを適用するときに DHCP に知らせる。アドレスは NetworkManager が自分で取る。前はスタブで、呼び出しが止まり XP が再起動を求めた） | dhcpcsvc.dll |
| `tcpip-driver` | tcpip.sys: 何もしない TCP/IP のドライバを Tcpip サービス（自動開始、NDIS・nsiproxy と同じ winedevice）として入れる（Wine の TCP/IP はホストのもの。XP の TCP/IP のプロパティは、これが動いていないと新しいアドレスに再起動を求めた） | 全 prefix の Tcpip サービス |
| `dnsrslvr-dns-client-service` | dnsrslvr: DNS Client サービス（Dnscache。自動開始、W32Time などと同じ svchost）。動いて STOP・PARAMCHANGE を受けるだけ（名前はホストが引く。XP の TCP/IP のプロパティは、これが無いと新しいアドレスに再起動を求めた。XP SP3 で DNS Client を止めても再起動は求めないことを確かめた） | 全 prefix の Dnscache サービス |
| `netprofm-win7-private-list-manager` | netprofm: Windows 7 の非公開の Network List Manager（{A47979D2-...}、`_INetworkListManager`。クラス・インターフェイス・メソッド名は Microsoft の公開シンボルから、値は Windows 7 で測った）をプロセス内で持つ。Linux のインターフェイスからネットワークを作り（ゲートウェイの MAC と DNS サフィックスで識別、「ネットワーク」「識別されていないネットワーク」）、Windows と同じく NetworkList のプロファイルに残し、3 秒ごとに見てイベントを送り、変わったら開いているネットワークと共有センターを F5 と同じく更新させる。アイコン（pnidui.dll のベンチなど）とプロパティ バッグも同じ形。公開のネットワークにもプロパティ バッグを付け、`GetNetwork` は失敗時に NULL を返す。ネットワークと共有センターの地図とネットワーク、通知領域のネットワーク アイコンが出る | クラスの登録は Windows 7 のシェルのみ（公開側の修正は全シェル） |
| `netman-static-client-security` | netman: 接続ポイント コンテナ・接続ポイント・列挙子にも `IClientSecurity` を付ける（プロセス内なので何も変えない）。ネットワークのフライアウト（VAN.dll）の RasMM.dll がこれで止まっていた | Windows 7 のシェル（クラスの登録は Windows 7 のみ） |
| `ndis-query-selected-stats` | ndis.sys: Windows 2000 の接続の「状態」が使う `IOCTL_NDIS_QUERY_SELECTED_STATS` に、`ndis-xp-connection-statistics` の `IOCTL_NDIS_RESERVED7` と同じ形（ntddndis.h の `NDIS_STATISTICS_VALUE` を並べたもの）で答える。聞く OID は XP と同じ 14 個（トレースで確かめた）。前は失敗して「状態」のウィンドウが出なかった | なし |
| `netcfgx-class-installer` | netcfgx: `NetClassInstaller`（すべての要求を SetupAPI の既定の処理に任せる `ERROR_DI_DO_DEFAULT`）と `NetPropPageProvider`（ページを足さない）。Windows 2000 の prefix はネットワークのクラスのインストーラにこの名前を書き（Windows と同じ）、64 ビットのプロセスが Linux のインターフェイスのデバイスのためにそれを呼ぶと、Wine のスタブで止まり、prefix の更新も止まっていた | なし |
| `wlanapi-win7-wireless-networks` | wlanapi・wlanhlp・nlaapi・wlansvc: ネットワークのフライアウトの無線の一覧（信号の強さ、保護の有無）と更新、接続・切断・「自動的に接続する」。一覧と操作は設定の補助（`wifi-list`、`wifi-scan`、`wifi-connect`、`wifi-disconnect`、`wifi-autoconnect`。NetworkManager）で、キーは Windows 7 の wlandlg.dll の画面と文で wlanapi が聞く（補助には、利用者だけが読めるファイルで渡す）。wlanhlp.dll と nlaapi.dll（アダプターがつながっているか）は、Windows 7 の DLL が呼ぶ機能だけ。wlansvc は動いているだけのサービス（一覧がサービスの動作を求める。Dnscache と同じ svchost） | Windows 7 のシェル（wlanhlp、nlaapi、wlansvc は常にある） |
| `wlanapi-win7-connection-state` | wlanapi: 無線のインターフェイスと、つながっている接続（名前、品質、信号の強さ、チャンネル）を Linux の無線の ioctl から読み、3 秒ごとに見て変化を知らせる（`WlanRegisterNotification`）。前は無線だけでつながっていると、通知領域のネットワーク アイコンに赤い × が付いた | Windows 7 のシェル |

### `printing`: 印刷

winspool を CUPS のキュー、ジョブ、設定に合わせるものです。

| 名前 | 内容 | opt-in |
|---|---|---|
| `winspool-follow-cups` | winspool: FindFirstPrinterChangeNotification などを実装し、CUPS のプリンタの追加・変更・削除に追いつく。「プリンタと FAX」が CUPS のプリンタを表示する。PPD の取得は 2 秒で諦める（LunaticOS 0193） | なし |
| `winspool-property-sheets` | winspool: DevicePropertySheets と DocumentPropertySheets を足す。プリンタの「プロパティ」と「印刷設定」が開く（LunaticOS 0194） | なし |
| `wineps-report-ok` | wineps: プロパティ ページで OK を押したときの選択を残す（LunaticOS 0195） | なし |
| `winspool-cups-jobs` | winspool: EnumJobs で CUPS の印刷ジョブを返す。XP のキューの窓にジョブが出る（LunaticOS 0196） | なし |
| `winspool-cups-changes` | winspool: XP からのプリンタの一時停止とジョブの取り消しを CUPS に伝える（LunaticOS 0197） | なし |
| `winspool-cups-default` | winspool: 「通常使うプリンタに設定」を CUPS の既定のプリンタにする（LunaticOS 0198） | あり |
| `winspool-cups-delete` | winspool: XP でプリンタを削除すると CUPS のキューも削除する（LunaticOS 0199） | CUPS への要求はあり |
| `localspl-cups-job-title-length` | localspl: CUPS の印刷ジョブに、ASCII でない題名も全部渡す（変換先の大きさを len + 3 + 1 と渡していて、XP のテスト ページ「テスト ページ」が「テスト 」になっていた）。cups-pdf のファイル名は既定では PostScript の %%Title（wineps が ANSI のコード ページで書く）から付くので、`scripts/setup.sh` が PDF のプリンタの TitlePref を 1 にし、ジョブの題名から付けます（「テスト_ページ-job_23.pdf」。取り込みの確認で直したもの） | なし |
| `winspool-no-network-look-at-start` | winspool: 印刷の部品を読むプログラム（メモ帳、ワードパッドなど）が、起動のたびにネットワークのプリンターを 1 秒探すのをやめる。CUPS が持つキューと既定のプリンターだけを尋ね、前に取り込んだときと同じなら取り込まない。ネットワークは 5 分に 1 回まで、プログラムを待たせずに裏で探す。キューの追加・変更・削除は今までどおり次の起動で反映される（`tests/print-list.c`）。メモ帳の起動が 1.28 → 0.29 秒（Fedora 45） | winspool.drv を読むすべてのプログラム |
| `winspool-load-printers-outside-dllmain` | winspool: DLL の読み込み（DllMain）ではプリンターを読み込まず、別スレッドか最初のプリンターの呼び出しで 1 回だけ読み込む。前はローダーのロックを持ったまま、ほかのプロセスが持つミューテックスを無期限に待ち、CUPS の応答も待っていた（その間、ほかのスレッドは DLL を読み込めない）。読み込み直後の EnumPrinters の結果は前と同じ（`tests/print-list.c`）。`winspool-no-network-look-at-start` の続き | なし |
| `winspool-cups-without-varargs` | winspool: `httpAssembleURIf` を使わず、`httpSetTimeout` は無くてもよいことにする。Box64 0.4.4 がこの 2 つを ARM64 の libcups に渡せず、CUPS を全く使えなかった（ARM64 で印刷できなかった） | なし |
| `wineps-cff-outlines` | wineps: CFF の輪郭を持つ OpenType フォント（Noto Sans CJK など）の字を印刷する。前は `glyf` テーブルしか読まず、字が幅だけの空白になった（XP のメモ帳の既定のフォントがこのフォントで代用されると、白紙が出た） | なし |
| `winspool-changed-queues-at-start` | winspool: ほかのプログラムがプリンターを読み込んだ後でも、CUPS のキューが変わっていれば、起動したプログラムが読み込み直す。印刷できるプログラムが動いている間は、足したプリンターが出ず、消したプリンターが残っていた。CUPS が答えないときは 0.5 秒で諦める（LunaticOS L0058） | なし |

### `settings`: シェルの設定を Linux へ

シェルの設定のダイアログでの変更を、`WIN4WINE_SETTINGS` の補助（session/settings.c）を通して Linux に反映するものと、Windows のサービスの代わりです。

| 名前 | 内容 | opt-in |
|---|---|---|
| `dlls-date-time-to-linux` | ntdll・kernelbase・wineserver: XP の「日付と時刻」で、Linux の時計とタイムゾーンを変える。`SetLocalTime` などの時刻の変更（2 秒以上）とタイムゾーンの変更を、セッションの設定の補助（`session/settings.c`。systemd-timedated と polkit）に渡す。`SetDynamicTimeZoneInformation` も実装。動いている Wine も `/etc/localtime` の変化に気づく。XP と ReactOS のシェルでは、夏時間のないゾーンの夏時間の差を 0、夏時間の名前を標準時の名前にする（XP の実機と同じ。「東京 (夏時間)」と出ていた） | `WIN4WINE_SETTINGS`（XP の値は XP、ReactOS と Windows 2000 のシェル） |
| `ntdll-time-set-turns-sync-off` | ntdll: Linux が NTP で同期しているときに手で時刻を設定すると、設定の補助（`settings time`）が先に同期を切ってから設定し（終了コード 2）、NtSetSystemTime が W32Time の `Parameters\Type` を NoSync にする。「インターネット時刻」は次に開いたとき同期がオフと出る。前は systemd-timedated が断り、「変更を保存できませんでした」になっていた | `WIN4WINE_SETTINGS` |
| `dlls-mouse-keyboard-to-linux` | user32・win32u: XP の「マウス」と「キーボード」で、Linux のポインタの速さ・加速・左右のボタンの入れ替えとキーのリピートを変える。`SystemParametersInfo` のこれらの値が変わると、変わった値（キーのリピートは 2 つ一緒）と順番の番号をセッションの設定の補助（`session/settings.c`）に渡す（X は xinput と xset、Wayland は labwc の rc.xml）。左右の入れ替えは X が行うので、Wine のキーの状態では入れ替えない。`SPI_SETMOUSESPEED` は Windows と同じく pvParam の速さを使う（uiParam が 0 のとき。XP の画面で速さが 0 になっていた） | `WIN4WINE_SETTINGS`（pvParam の速さはすべて） |
| `dlls-power-options-to-linux` | powrprof・ntdll: XP の「電源オプション」で電源設定を一覧・変更・保存・削除し、選んだ設定のとおりにモニタを消してスタンバイにする。電源設定を XP と同じくレジストリに読み書きする（`HKCU\Control Panel\PowerCfg` と `HKLM\...\Controls Folder\PowerCfg`。Wine はスタブで、空の画面になっていた）。`ValidatePowerPolicies` を足し、`IsPwrSuspendAllowed` は S1〜S3 のどれかで可とする。`SystemPowerCapabilities` は Linux のできること（`/sys/power/state` の mem と disk、スワップ、ふた、電池）を返し、`SetSuspendState`（XP の「コンピュータの電源を切る」のスタンバイ）はセッションの設定の補助で logind にスタンバイ・休止状態を頼む。モニタとスタンバイの時間はセッション（`session/screen.c`）が読む | `WIN4WINE_SETTINGS`（レジストリの読み書きは、電源設定があるときすべて） |
| `dlls-sound-volume-to-linux` | winepulse・mmdevapi・winmm: XP の「サウンドとオーディオ デバイス」と「ボリューム コントロール」で、Linux の音量とミュートを変え、ほかで変えた音量（キー、パネル、pavucontrol）にもついていく。音声ドライバに 2 つの呼び出し（音量とミュートの読み書き `endpoint_volume`、変化を待つ `wait_endpoint_change`）を足し、winepulse ではデバイスの PulseAudio・PipeWire のシンク・ソース（既定のデバイスは既定のもの）で行う（ほかのドライバは未実装のまま）。`IAudioEndpointVolume` はそれを使い、コールバックに変化を伝える（Wine は自分だけの値で、何も変えなかった）。XP と ReactOS のシェルでは、winmm のミキサーのマスターがその音量になり（XP と同じ。Wine はプロセスの音量）、1 チャンネルでソースのラインを持たず、`MM_MIXM_CONTROL_CHANGE` を送る。`MIXER_GETLINECONTROLSF_ONEBYID` はコントロールからラインを決める（ボリューム コントロールがコントロールを見つけられず、つまみが上に張り付いていた） | `WIN4WINE_SETTINGS`（ミキサーは XP、ReactOS と Windows 2000 のシェル） |
| `dlls-screen-resolution-to-linux` | user32・win32u: XP の「画面のプロパティ」（設定）で選んで残した解像度を、次のログオンでも使う。`CDS_UPDATEREGISTRY` で残したモードを当てたとき（`CDS_NORESET` で入れてから NULL で当てたときも）、セッションの設定ヘルパー（`display`）が X サーバーの出力のモードを記録し、次のログオンで当て直す（Wine はレジストリのモードを揮発性のキーに置き、セッションが終わると消えていた）。プログラムが自分のために変えたモードは記録しない。外部シェルでは、`SPI_SETWORKAREA` で決めた作業領域を、主モニターの矩形が変わったら捨てる（Windows と同じ。画面を小さくして戻すと、XP のデスクトップが小さい作業領域の大きさのまま残り、壁紙の右と下が描き直されなかった） | `WIN4WINE_SETTINGS`（作業領域は `WIN4WINE_EXTERNAL_SHELL`） |
| `dlls-computer-name-to-linux` | netapi32・dnsapi・kernelbase・advapi32・services・srvsvc・wineboot ほか: XP の「システムのプロパティ」（sysdm.cpl と、「コンピュータ名」タブの netid.dll）で、Linux のホスト名と説明を変える。コンピュータ名の変更（`SetComputerNameExW`）をセッションの設定ヘルパー（`hostname`。systemd-hostnamed と polkit）に渡し、Linux が受け付けない名前は `ERROR_INVALID_COMPUTERNAME`、断られたら `ERROR_ACCESS_DENIED` にする。「コンピュータの説明」（`NetServerGetInfo`・`NetServerSetInfo` の 101 のコメント）は Linux の pretty host name（`/etc/machine-info`、ヘルパーの `description`）。名前の確認（`I_NetNameValidate`、`NetValidateName`、`DnsNameCompareEx_W`、`DnsStatusString`。XP で測った答えのとおり。`DnsValidateName` は制御文字も不正な文字にする）、ワークグループ（`NetJoinDomain` がレジストリに残し、`LsaQueryInformationPolicy`・`NetGetJoinInformation`・`DsRoleGetPrimaryDomainInformation` がそれを返す。既定は XP と同じ WORKGROUP）を足す。「変更」が使えるよう、srvsvc が Workstation サービス（LanmanWorkstation）も動かし、wineboot が `Tcpip\Linkage` をアダプタごとに書く。services.exe は、共有プロセスのサービスを同じバイナリの動いているプロセス（svchost.exe）で始める（Wine はサービスごとに svchost.exe を起こしていた）。「詳細設定」の「起動と回復」と「ユーザー プロファイル」のために、`Rtl*BootStatusData`（bootstat.dat の無いときの答え）、`pSetupDoesUserHavePrivilege`、`DeleteProfile`（断る）、netid.dll のために msvcp60 の `char_traits::assign` を足す。ワークグループは Samba には渡さない | `WIN4WINE_SETTINGS`（Linux への変更だけ） |
| `dlls-reactos-computer-name-to-linux` | kernelbase・srvsvc・services: ReactOS の「システムのプロパティ」で、Linux のホスト名と説明を見て変える。`SetComputerNameExW` は Windows と同じく次の起動の名前（`NV Hostname`、`NV Domain`）も書く（ReactOS の netid.dll はそれを読み、フル コンピュータ名が「.」だった）。セッションでは services.exe がサービスに `WIN4WINE_SETTINGS` を渡し、Server と Workstation のサービスのプロセスがレジストリの説明（`srvcomment`。ReactOS は `NetServerSetInfo` を使わずここに書く）を見張って、初めは Linux の説明にし、変わったら `NetServerSetInfo`（パッチ `dlls-computer-name-to-linux`）で Linux に渡す（断られたら Linux の説明に戻す） | NV の値はすべて、ほかは `WIN4WINE_SETTINGS` |
| `audiosrv-windows-audio-service` | audiosrv: 「Windows Audio」サービス（AudioSrv）。動いていると報告するだけ（Wine の音声は各プロセスの中で動く）。Windows 7 の通知領域の音量アイコンはこのサービスが止まっていると × を付ける | すべて（wine.inf） |
| `w32time-linux-ntp-service` | w32time: Windows Time サービス（W32Time）と w32time.dll を足し、Linux の NTP クライアントの代わりにする。セッションでは起動のたびに Linux の設定（同期するか、サーバー、前回の同期）をレジストリに写し、「日付と時刻」の「インターネット時刻」（XP・ReactOS・Windows 7）でのオン・オフを Linux に渡す（`session/settings.c ntp`、polkit）。パスワードが入らず Linux が変わらなかったときは、止められてもサービスは動き続け、自動で起動する設定に戻る（Windows 7 の「日付と時刻」は同期を切るときサービスを無効にして止め、動いているかで同期を表示するため）。「今すぐ更新」は systemd-timesyncd を再起動する。状態の関数（MS-W32T の `W32TimeQueryStatus` ほか）と設定の関数は Windows 7 で測った戻り値どおり。別のサーバーは Linux に渡さない（Linux のサーバーに戻る） | すべての prefix（Linux への反映はセッションだけ） |

### `sound`: 音量とサウンド

通知領域の音量と、サウンドのダイアログ、サウンド スキームの音のためのものです。

| 名前 | 内容 | opt-in |
|---|---|---|
| `mmdevapi-win7-endpoint-masks` | mmdevapi: `EnumAudioEndpoints` のマスクを Windows 7 と同じく調べる（状態のビットも 28〜30 ビットも無いときだけ `E_INVALIDARG`、ほかのビットは無視）。Windows 7 の「サウンド」（mmsys.cpl）は 0x1000000f を渡す。テストつき | すべて |
| `mmdevapi-win7-endpoint-icons` | mmdevapi: オーディオ エンドポイントに Windows 7 と同じアイコンのプロパティ（mmres.dll の形状ごとのアイコン）を持たせる。Windows 7 の音量ミキサーはアイコンの無い装置を出さず、通知領域の音量アイコンは「オーディオ出力デバイスがインストールされていません」になる | すべて |
| `mmdevapi-winepulse-peak-meter` | mmdevapi, winepulse.drv: 装置の `IAudioMeterInformation`（ピーク メーター）。winepulse は出力先のモニター ソースからピークを読む。ほかのドライバーは未実装を返し、メーターは無音になる | すべて（メーターが動くのは PulseAudio のみ） |
| `mmdevapi-win7-sound-device-interface` | mmdevapi: Windows 7 のセッションの 64bit のプログラムで、装置が Windows 7 の「サウンド」（mmsys.cpl）の求める文書の無いインターフェース `{ed899cbb-…}` を返す。5 番目と 9 番目のメソッドでデバイスの状態を渡し（Windows 7 で測った形）、ほかは呼び出し側のデータを変えずに成功する。無いと「オーディオ デバイスがインストールされていません」と出ていた。「準備完了」「既定のデバイス」、既定のデバイスの印、レベル メーターが出て、無いデバイスは出ない | Windows 7 のシェル（64bit） |
| `message-beep-sound-scheme` | win32u・user32: MessageBeep が Windows と同じくサウンド スキームの音を鳴らす（MB_OK と 0xffffffff は「一般の警告音」`.Default`、MB_ICONHAND は `SystemHand`、MB_ICONQUESTION は `SystemQuestion`、MB_ICONEXCLAMATION は `SystemExclamation`、MB_ICONASTERISK は `SystemAsterisk`。音の無いイベントは鳴らさない）。user32 のコールバック（NtUserSoundEvent。WoW64 の変換つき）が winmm の PlaySoundW で鳴らし、失敗したときだけ X のベル。メッセージ ボックスは出たときにアイコンの音を鳴らす。前は X のベルだけで、メッセージ ボックスは鳴らなかった | XP、Windows 7 と Windows 2000 のシェル（ReactOS はスキームが無いのでベルのまま） |
| `winmm-drivers32-midi` | winmm: Windows と同じく、Drivers32 の `midi` と `midi1`〜`midi9` の MIDI ドライバーを読み込み、マッパーより前に自分の番号を持たせる。XP のセッションはここに DirectMusic のシンセのドライバー（`swsynth.dll`、XP の gm.dls）を置き、MIDI がソフト シンセで鳴る（LunaticOS 0207） | すべて（値が無ければ変わらない） |
| `winmm-preferred-device-init` | winmm: `waveOutMessage`・`waveInMessage` の `DRVM_MAPPER_PREFERRED_GET` が、先にデバイスを一覧してから既定のデバイスを答える（Windows はプロセスの最初の呼び出しでも既定のデバイスを返す）。前はプロセスで最初の winmm の呼び出しだと -1（デバイス無し）を返し、Windows 2000 の stobject.dll が続く `mixerGetID` に失敗して、通知領域の音量のアイコンを出さなかった | なし |
| `winmm-mmio-open-unicode-name` | winmm: mmioOpenW が、ファイルを Unicode の名前のまま開く（前は ANSI に変換していたので、コード ページに無い文字の名前のサウンドを開けなかった。中国語の名前のサウンドなど） | なし |
| `winmm-playsound-current-first` | winmm: PlaySound が、イベントの `.Current`（利用者が選んだサウンド。空なら「なし」）を先に読む。前は `.Default` を先に読み、サウンドを変えても「なし」にしても、元の音が鳴っていた | なし |

### `taskmgr`: タスク マネージャー

Windows のタスク マネージャーに、Linux のプロセス、アプリケーション、利用者を出すためのものです。

| 名前 | 内容 | opt-in |
|---|---|---|
| `win32u-external-maximized-popup-menu` | win32u: メニューのある WS_POPUP の窓を最大化しても、メニューの高さだけ上へずらさない（XP と Windows 7 で実測）。タスク マネージャーのタイトル バーが画面の上に隠れ、元に戻すと一瞬、小さい窓が左上に出ていた（`tests/task-manager.c`） | 外部シェル |
| `ntdll-external-linux-processes` | ntdll・wow64: Linux のプロセスの一覧と終了。独自の情報クラス `SystemWineUnixProcessInformation` で、`/proc` にあるもののうち、このセッションの Wine のプロセスとカーネルのスレッドを除いて返す。終了は SIGKILL で、番号と開始時刻で相手を決める（番号が使い回されていたら何もしない）。セッションに要るもの（wineserver、WM、X サーバーなど）は拒む | 外部シェル |
| `taskmgr-linux-processes-and-layout` | taskmgr（ReactOS のシェルで使う。ほかは Windows のもの）: Linux のプロセスを一覧に並べる。列のクリックで並べ替え、選んだプロセスを更新の後も選んだままにし、「すべてのユーザーのプロセスを表示」、ユーザー名、「プロセス ツリーの終了」、「プロセスの表示」を働かせる。ページはタブの中いっぱいに広げ（白い縁が消える。Windows 7 のシェルでは本物と同じく白い地）、グラフは窓の大きさに合わせて描き直す | 常に（Linux のプロセスと Windows 7 の白い地は外部シェル） |
| `ntdll-external-windows-task-manager` | ntdll: Windows のタスク マネージャー（Wine のものでない `taskmgr.exe`）がプロセスを聞いたら、`ntdll-external-linux-processes` の Linux のプロセスも並べる。番号は Linux のもの（Windows のプロセスと重なるときは 0x40000000 を足す）。ほかのユーザーのものはセッション 0 とし、「全ユーザーのプロセスを表示する」で出る。その番号を開いたハンドルで、問い合わせと終了（`ntdll-external-linux-processes` の決まりのとおり）ができる。専用ワーキング セット、カーネル メモリ、システム キャッシュ、キャッシュ済みと空きのメモリ（`SystemSuperfetchInformation`）、コンピューターの起動時刻を `/proc` から返す（`tests/task-manager-windows.c`） | 外部シェル（一覧は `taskmgr.exe` だけ） |
| `pcwum-processor-counters` | pcwum: Windows 7 のタスク マネージャーが読む CPU ごとの使用率のカウンター（「Processor Information」）。形は Windows 7 SP1 で呼び出しを記録して合わせた。前は DLL が無く、起動しなかった | 常に |
| `winsta-utildll-wtsapi32-users` | winsta・utildll・wtsapi32: プロセスとセッションのユーザーの名前（Linux のプロセスは、自分のもの、root は SYSTEM、ほかはそのアカウントか LOCAL SERVICE）。Windows 7 の「ユーザー」タブの「切断」は画面のロック、「ログオフ」はログオフ。前は stub で、名前が空だった | 常に（切断とログオフは外部シェル） |
| `iphlpapi-nsiproxy-connection-names` | iphlpapi・nsiproxy: ネットワーク接続の名前（`NhGetInterfaceNameFromDeviceGuid`）と、無線の速度。前は XP のタスク マネージャーが「ネットワーク」タブで落ちていた | 常に |
| `user32-external-win7-button-base-class` | user32: Windows 7 のプログラムが Button から派生したクラスを作るとき、`GetClassInfo` も窓と同じボタン（`comctl32-external-themed-shell-controls`）を返す。前は Windows 7 の Common Controls のものを返し、窓を作るところで落ちていた（タスク マネージャーの枠。`tests/button-base-class.c`） | Windows 7 のシェル |
| `taskmgr-linux-window-process` | win32u・ntdll・taskmgr: Windows のタスク マネージャーが Linux の窓（proxy.exe の枠）のプロセスを尋ねたとき、proxy.exe ではなく、枠のプロパティ `Win4WineUnixPid` にある Linux のプロセスの番号を返す（「プロセスの表示」がそのアプリを選び、「プロセスの終了」で proxy.exe が終わらない）。Wine の taskmgr も同じプロパティで選ぶ | 外部シェル |

### `console`: コンソール

コンソールの窓（conhost）の見た目とプロパティを、シェルに合わせるものです。

| 名前 | 内容 | opt-in |
|---|---|---|
| `conhost-shortcut-title-and-icon` | conhost・kernelbase・shell32: ショートカットから開いたコンソールのタイトルを、ショートカットの表示名（Windows 7 の「Command Prompt.lnk」は desktop.ini の「コマンド プロンプト」）に、アイコンをショートカットの指定か、起動したプログラムのものにする（XP と Windows 7 で実測）。前は .lnk のパスがタイトルで、アイコンはどれも同じだった（`tests/console-link.c`） | 常に（32bit のシェルで system32 のアイコンを syswow64 から先に探すのは外部シェル） |
| `conhost-external-classic-frame` | conhost・uxtheme・win32u: コンソールの窓を各 Windows の実機の見た目にする。XP のシェルでは、Luna でも枠・ボタン・スクロール バーをクラシックで描く（プロパティの枠は Luna のまま）。高いタイトル バーのアイコンと文字の位置も XP に合わせる。Windows 7 は前と同じくテーマの枠。どのシェルでも、文字の領域にくぼんだ縁を付け、文字を白から灰色にする。前に Wine が既定値として保存した白は灰色と読む（`tests/console-frame.c`） | 外部シェル（クラシックの枠とアイコンの位置は XP） |
| `conhost-external-menus-and-size` | conhost・user32: コンソールのメニュー・キー・最大の大きさを実機に合わせる。Alt+Space でシステム メニューを開き、Alt+F4 では閉じない。システム メニューは「閉じる」の下に編集・既定値・プロパティ、右クリックは編集メニュー（日本語と英語は Windows の文言とキー）。窓は画面バッファーより大きくならず、最大化は左上に、バッファーの幅（80 桁）と作業領域に入る行数で出す。バッファーの既定は 300 行。ほかの窓のシステム メニューからも「Wine について」を除く。XP の 17 ピクセルの上矢印は 1 ピクセル下げる（`tests/console-frame.c`） | 外部シェル（矢印は XP） |
| `conhost-external-paste-scroll-find` | conhost: 編集メニューを Windows 7 で調べたとおりに動かす。複数行の貼り付けは 1 行ずつ実行され、コピーの改行は CR+LF、「すべて選択」は文字のある最後の行まで。「スクロール」（矢印、PageUp・Down、Home・End。Enter か Esc で終わる）と「検索」のダイアログが使え、題名の頭に「範囲指定」「選択」「スクロール」が付く。Alt+Enter は何もしない（前は `^M` が入力された。XP の全画面は無い）（`tests/console-clipboard.c`、`tests/console-find-scroll.c`） | 外部シェル |
| `conhost-rundll32-windows-property-sheet` | conhost・rundll32: コンソールの「プロパティ」と「既定値」を、各 Windows の console.dll の画面にする（前は Wine の別の画面）。conhost が rundll32 を補助のプロセスとして起動し（7 は 64 ビット、ほかは 32 ビット）、戻ってきたフォント・色・大きさ・位置・履歴などを窓に反映する。画面を開いている間もコンソールは止まらない。保存は Windows と同じレジストリの値で、フォントの大きさがピクセルで書かれた印に `Win4WineFontPixels` を使う。console.dll が無い prefix では前と同じ Wine の画面。ショートカットから開いた窓の設定も、.lnk ではなくレジストリに保存される | 外部シェル |
| `gdi32-win32u-console-font-list` | gdi32・win32u: `conhost-rundll32-windows-property-sheet` の画面のフォントの一覧に要るもの。`SetFontEnumeration` を足し、ラスター フォントの列挙に NTM_NONNEGATIVE_AC を付け（無いと大きさの一覧が空になる）、Windows 7 のシェルでも日本語の OEM_FIXED_FONT を Terminal にする（前は MS ゴシックに落ち、大きさが 1 つしか出なかった） | 外部シェル（`SetFontEnumeration` は常に） |
| `win32u-external-oem-raster-fonts` | win32u: 文字セットに OEM_CHARSET（255）を指定すると、その文字セットのラスター フォントを高さ、幅の順で先に選び、選んだフォントの文字セットも 255 と答える（XP SP3 で測定。`tests/raster-charset.c`）。前は同じ高さの日本語のフォントを幅だけ変えて使い、128 と答えていたので、コンソールのプロパティのラスター フォントに 7x8 と 10x18 が余分に出ていた。高さが同じで幅の違うフォントも別のものとして残す（前は最初の 1 つだけで、英語版の一覧に 16x8・5x12・7x12 が無かった） | 外部シェル |
| `kernelbase-windows-codepage-names` | kernelbase: `GetCPInfoEx` のコード ページの名前を Windows の書き方（「932   (ANSI/OEM - 日本語 Shift-JIS)」）にする。日本語で出るのは 437・932・1252 で、ほかは英語 | 外部シェル |
| `conhost-external-shortcut-settings` | conhost・rundll32: ショートカットから開いたコンソールで、.lnk にあるコンソールの設定（フォント、色、レイアウトなど）を使う。プロパティの変更も、本物と同じく .lnk に保存する（XP・2000 は確認あり、Windows 7 は確認なし）。ReactOS の設定画面はショートカットを扱わないので、レジストリに保存したものを優先する | 外部シェル |
| `conhost-external-raster-font-width` | conhost: コンソールのプロパティで選んだラスター フォントの幅を使う。前は高さしか見ず、英語版で 5x12・7x12・16x8 を選んでも、同じ高さのほかのフォントのままだった（日本語版は前と同じく MS ゴシックで描く） | 外部シェル |
| `conhost-scroll-beyond-buffer` | conhost: `ScrollConsoleScreenBuffer` の範囲と移動先が画面バッファーからはみ出したら、文書のとおりに切り取る。前は失敗し、XP のコマンド プロンプトの `cls` で文字が消えなかった。`tests/console-scroll.c` で確かめた（LunaticOS L0055） | なし |

### `speed`: 速さ

フォルダーの窓を開くときやプログラムの起動で繰り返される問い合わせを減らすもの、窓を作る、描く、大きさを変えるときの wineserver と X サーバーとのやり取りと
描画の計算を減らすもの（画素は変わりません）、ログイン、プログラムの起動、システムコールを速くするものです。どのプログラムにも効くものが多くあります。
ほかの速さのパッチも `ntdll-external-registry-remembered` の共有ページを使います。

| 名前 | 内容 | opt-in |
|---|---|---|
| `ntdll-external-registry-remembered` | ntdll・server: 同じレジストリ キーと値を、変わらない間は聞き直さない。Explorer は窓を 1 つ開くたびに、同じキーを何十回も開いて読んで閉じ、無いキーも同じだけ聞く。wineserver がキーと値の変更の回数を共有ページ（`include/wine/shared_changes.h`）に書き、回数が同じ間は、無かったキーと読んだ値を ntdll が答える。閉じたキーのハンドルは取っておき、次に同じ開き方をしたときに渡す（別のトークンのスレッド、変更の通知を頼んだキーなどは除く） | 外部シェル |
| `ntdll-external-registry-values-in-lists` | ntdll・server: レジストリの値を順に読むとき、2 個目からはまとめて受け取り、どこかの値やキーが変わるまで使う（フォントの一覧は、起動するプログラムごとに約 190 回聞いていた）。DLL の読み込み順（DllOverrides）も同じ方法で読み、名前は手元で探す。`tests/registry-values-list.sh`、`tests/dll-overrides-change.c` | 外部シェル |
| `uxtheme-external-profile-fonts-remembered` | uxtheme: テーマのフォントの設定を、レジストリが変わらない間は読み直さない | 外部シェル |
| `uxtheme-external-open-theme-without-server` | uxtheme・server: テーマを開くたびに wineserver へ聞くのをやめる（65 → 0.55 µs。タイトルバー、メニュー、スクロールバーを描くたびに呼ばれる）。テーマの変更の合図は、レジストリの値がどれか変わった後（`ntdll-external-registry-remembered` のカウンター）だけ確かめる。リストボックスの 1000 行が 255 → 122 ms | 外部シェル |
| `uxtheme-compare-names-without-locale` | uxtheme: テーマの中の名前を、ASCII だけなら言語の並び順の表を使わずに比べる（結果は同じ）。テーマの読み込みの大半を占めていた（同じ PC で起動ごとに約 60 ms） | なし |
| `ntdll-external-last-time-zone-first` | ntdll: プログラムが起動するたびに、レジストリのタイムゾーンを名前順に全部調べるのをやめ、前回見つけたものを先に確かめる（小さいプログラムの起動で wineserver への要求が 1148 → 174 回）。条件が前回と違うときは、元どおり全部調べる。`tests/time-zone-lookup.sh` | 外部シェル |
| `combase-one-endpoint-per-process` | combase: COM の受け口（RPC のエンドポイント）を、アパートメントごとでなくプロセスに 1 つにする（Windows と同じ）。受け口は消せず、1 つのスレッドが 64 個までしか待てないので、フォルダーを 62 個開くと（閉じても減らない）、次のログインまでフォルダーが開かなくなっていた | 常に |
| `ntdll-read-a-folder-once-for-a-missing-name` | ntdll: 無い名前を探すとき、フォルダーを 2 回ではなく 1 回だけ読む（2 回目はリパース ポイントを探すため）。一覧では、リパース ポイントの属性を付く可能性のあるファイルだけで読む。5000 件のフォルダーで、無い名前 1 つが 3.5〜5.4 → 2.2 ms、一覧が 44 → 25〜36 ms（`tests/find-file-names.c`） | なし |
| `kernelbase-shell-counters-in-shared-memory` | kernelbase: シェルのカウンター（`shell.{GUID}` という名前のセマフォ。設定の変化を知るため、XP と 2000 が 1 ファイルに約 7 回読む）の数を共有メモリに置き、wineserver に聞かない。5000 件のフォルダーが 4.0 → 0.75〜0.9 秒で出る（`tests/shell-counters.c`） | なし |
| `win32u-external-directuser-rests-between-steps` | win32u・user32: DirectUser（XP の DUSER.dll。フォルダーの左の作業ウィンドウ）が、アニメーションのコマの間にメッセージを待つようにする。元は待ち時間 0 の確認を休みなく繰り返し、Win+E 1 回で wineserver を約 5000 回起こしていた → 約 130 回。対象は DirectUser のフックを通る呼び出しだけ | 外部シェル |
| `uxtheme-external-frame-painted-once` | uxtheme: 大きさの変更 1 回につき、テーマの枠を 1 回だけ描く（前は 2 回）。角の形は、大きさ・部品・テーマが変わったときだけ作り直す（前は 3 回）。拡大縮小に使うビットマップは残して使い回す（前は 1 回の変更で 75 枚ほど作っていた）。画素は変わらない | 外部シェル |
| `win32u-uxtheme-external-folder-resize` | win32u・uxtheme・winex11・server: フォルダーの窓の大きさの変更と描き直し。子の窓を動かすたびの問い合わせ（窓の形、親の表示領域、左上にある窓）、キャレットの無い窓の `BeginPaint`、同じカーソルの `SetCursor`、ウィンドウ ステーションの取得では、サーバーに聞かない。テーマの部品は見える所だけを描き、角・辺・中央の 9 片は組み立ててから 1 回で描く。角の丸い窓の新しい縁の Expose はまとめ（1 回の変更で約 5 回の転送が 3 回）、自分で送った大きさのヒントを X に聞き直さない。作業用ビットマップは横長用と縦長用に分け、描くたびに作り直さない。画素は変わらない（`tests/theme-part-clip.c`） | 外部シェル（キャレット、ウィンドウ ステーション、作業用ビットマップは常に。結果は同じ） |
| `uxtheme-external-copy-rows` | uxtheme: 引き伸ばす部品の絵を、1 ドットずつではなく行や同じ色の並びごとにコピーする。32 ビットでの 64 ビットの割り算を避ける。画素は同じ（`tests/theme-part-clip.c`） | `draw_pieces` で描く部品 |
| `win32u-external-window-creation` | win32u・user32・server: 子の窓を作る・消すたびの親の窓の更新、隠れた窓の描き直し、だれも頼んでいない WinEvent、窓の所有者・既定のキーボード配列・アイコンの変更を知らせる窓（`win32u-external-shared-window-icons`）の問い合わせを省く。`SetWinEventHook` の独自のフラグ `WINEVENT_TOPLEVEL_ONLY` で、bridge には子の窓のことを知らせない | 外部シェル（所有者などは常に。結果は同じ） |
| `server-win32u-external-fewer-resize-requests` | server・win32u: 窓の大きさを変えるときの wineserver への問い合わせを約 15 % 減らす。DC の見える範囲を、関係する窓が変わるまで使い回す。消去の残っている窓の数を共有メモリに置き、無いときは聞かない。枠の無い窓の WM_NCPAINT で DC を取らない。GetProp の答えを 512 件まで覚える（`tests/visible-region-changes.c`） | 外部シェル（GetProp は共通） |
| `win32u-external-window-order-shared` | win32u・winex11・server: ウィンドウの前後・親・最初と最後の子を共有メモリーから読む（GetWindow、SetWindowPos、DestroyWindow の要求が不要になる）。メニューと DeferWindowPos のハンドルは 16 個ずつまとめて受け取り、解放もまとめて返す。プロパティーを一度も設定していない窓の GetProp は聞かずに答える。winex11 がポップアップごとにデスクトップの全部の窓を調べるのをやめる。`tests/window-order.c`、`tests/handle-groups.c` | 外部シェル |
| `win32u-external-visible-with-update` | win32u・server: 背景を消すときと描くとき、更新範囲と一緒にウィンドウの見える範囲も受け取り、サーバーへの要求を 2 回から 1 回にする。間にウィンドウが動いたら使わない。`tests/paint-visible.c` | 外部シェル |
| `win32u-user32-external-transparent-blt-in-one-step` | win32u・user32: 32 ビットの描画先への TransparentBlt を、マスクと 4 回の転送でなく 1 回の書き込みで行う（38 → 2 µs、結果は 4 バイト目まで同じ）。幅か高さが 0 の FillRect は何もせずに戻る。XP のフォルダー窓がどちらも多用する（`tests/transparent-blt-targets.c`） | 外部シェル |
| `winex11-external-no-alpha-for-opaque-windows` | winex11: 24 ビットの窓を画面に送るとき、使われない 4 バイト目を 1 点ずつ書き直さない | 外部シェル |
| `win32u-scroll-bar-arrows-when-changed` | win32u・uxtheme: スクロールバーの矢印は、有効・無効が変わったときだけ描く。値を設定し直すたびに描くのは溝とつまみだけ（XP で測った動きと同じ。値が同じでも描く。`tests/scroll-bar-repaint.c`） | なし |
| `win32u-faster-halftone-stretch` | win32u: 32bit の画像の HALFTONE での拡大・縮小を約 4 倍速くする（結果の画素は同じ）。画面に合わせて引き伸ばした壁紙は、ウィンドウの下から現れるたびに拡大し直される。800x600 → 1920x1200 で 55.6 → 12.6 ms | なし |
| `winex11-win32u-remember-font-answers` | winex11・win32u: フォントのアンチエイリアスの設定と、文字のグリフ番号を覚えておく | 共通 |
| `win32u-external-metrics-cache` | win32u: `GetSystemMetrics` や `AdjustWindowRect` のたびに 3 つのフォントを作って高さを測るのをやめ、結果を覚える。フォントの追加・削除で捨てる。`tests/metrics-cache.c` | 外部シェル |
| `win32u-external-keep-more-fonts` | win32u: 使い終わったフォントと文字の絵を 48 個まで残す(文字の絵は合計 2 MB まで)。フォントを追加・削除したら、前に選んだものは使わない(追加した直後のフォントが代わりの字形のままになるのを直す)。`tests/font-cache.c` | 外部シェル |
| `server-save-registry-keys-created-by-full-path` | server: フルパスで作ったレジストリのキー（`NtCreateKey` に親を渡さない）も保存する。前は、同じファイルのほかの所が変わるまで、そのキーも、その下の後からの変更も、終了時にさえ保存されなかった。親の変更を見ているプログラムにも知らせる（`tests/registry-saved.c`） | なし |
| `server-write-the-registry-less-often-and-faster` | server: 変わっていないレジストリを書かない（前は起動の 30 秒後に必ず全部を書き、その間は全プログラムが止まった）。書き出しも速くする（5 MB で 42 → 16 ms、内容は 1 バイトも変わらない） | なし |
| `combase-find-a-started-server-sooner` | combase: 起動した COM のサーバーを 1 秒おきではなく、20 ms 後から間隔を延ばしながら確かめる。すぐに準備のできるサーバーが 1.03 → 0.2 秒以下で使える。待つ時間の上限（30 秒）は同じ（`tests/com-server-start.c`） | なし |
| `win32u-list-of-fonts-in-a-file` | win32u: フォントの一覧を `PREFIX/.fonts-*.list` に記録し、次に起動するプログラムはそれを読む。元のフォント、フォルダー、fontconfig の設定のどれかの大きさ・時刻・inode が変わっていれば作り直す。前は起動のたびに全フォントを開いていた（632 書体、省電力のノート PC で約 0.2 秒） | なし |
| `user32-external-copyimage-return-original` | user32: `LR_COPYRETURNORG` を付けた `CopyImage` は、大きさの合うアイコンとカーソルをコピーせずにそのまま返す(実機の XP と同じ)。XP のシェルがログインのときに約 200 個のアイコンを読み直していた。`tests/copy-icon.c` | 外部シェル |
| `wineboot-external-desktop-beside-services` | wineboot: デスクトップのプロセス（`explorer.exe /desktop`）を、サービスと並べて先に始める。前はサービスが全部始まった後にシェルが始め、グラフィックスの確認が終わるのを待っていた | 外部シェル |
| `ntdll-server-calls-without-signal-masks` | ntdll: wineserver への要求のたびにシグナルを止めて戻す 2 回のシステムコールを、スレッドごとの印に替える（x86_64）。要求中に来た SIGUSR1（一時停止、APC）と SIGINT は、要求の後で送り直す。`tests/suspend-while-calling.c` | なし |
| `ntdll-server-own-ntsync-interface` | ntdll・wineserver: ntsync（Linux のカーネルの中のイベント・ミューテックス・セマフォ）を、ビルドする環境のヘッダーに関係なく使えるようにする。Debian 13 で作るリリースには今まで入っていなかった。`/dev/ntsync` が無ければ今までどおり wineserver が行う。イベントの設定と待ちが 41 → 0.7 µs、別のスレッドとの往復が 41 → 19 µs | なし（`ntsync` モジュールを読み込んだ Linux 6.14 以降） |
| `wow64-cheaper-user-callbacks` | wow64・wow64cpu: 32 ビットプログラムのウィンドウプロシージャーなどを Wine の Unix 側から呼ぶとき、レジスターの読み書きをシステムコールなしで行い、戻るときのスタックの巻き戻しも省く。1 回の呼び出しが 3 分の 1 の時間で済む。32 ビットプログラム全部に効く | なし |
| `winebuild-strip-one-at-a-time` | winebuild: `make install` で不要な情報を削る（strip）とき、モジュールを 1 つずつ処理する。まとめて渡すと、Debian 13 の MinGW の strip が 2 つ目以降のファイルの並びを 4096 → 512 バイトに詰め、Wine が共有できずにプロセスごとにメモリへ読み込んでいた（v0.20.0 では 1353 個中 1323 個）。`wine/build.sh` は最後に並びを確かめる | リリースと同じ作り方をした Wine のインストールだけ |
| `ntdll-external-registry-values-by-name` | ntdll: 同じキーの値を 2 つ目に読むとき、残りの値も全部まとめて受け取る（`ntdll-external-registry-values-in-lists` の一覧）。以後は、無い値も含めて、どこかのキーか値が変わるまで手元で答える。このプロセスが開いたか作ったキーすべてが対象（前は、パスの長いキーなどは覚えていなかった）。Windows 7 のエクスプローラーの起動で、値の問い合わせが約 7100 → 1400 回（`tests/registry-values-by-name.c`） | 外部シェル |
| `ntdll-server-external-no-token-known` | ntdll・server: 自分のトークンを持たないスレッドは、wineserver に聞かずに「無い」と答える。クラスのレジストリと COM が毎回聞き、Windows 7 のエクスプローラーの起動で約 2200 回あった。別のスレッドやプロセスから渡されたときは、サーバーが共有ページ（`ntdll-external-registry-remembered`）で知らせる（`tests/thread-token.c`） | 外部シェル |
| `gdiplus-blend-bitmap-rows` | gdiplus: ビットマップへの塗りと合成を、1 画素ごとの関数呼び出しではなく行ごとに行う（640x480 の塗りが 4.5 → 1.5 ms、半透明が 6.0 → 2.4 ms）。結果の画素は前と同じ | なし |
| `gdiplus-sample-fewer-rounding-switches` | gdiplus: 拡大・縮小・回転した画像とテクスチャのブラシの画素の計算で、丸めの切り替えを減らす（32bit のプログラムで 640x480 の拡大が 148 → 20 ms）。結果の画素は前と同じ（プローブの 872 通りのハッシュが 64bit・32bit とも一致） | なし |
| `edit-wrap-long-paragraph-item-widths` | user32・comctl32: 折り返しのある複数行のエディット コントロールで、1 行ごとに段落の残り全部を解析していたのをやめ、Uniscribe の項目ごとの幅を覚えて足す（20,000 文字の段落の途中での 1 キーが、日本語で 153 → 33 ms）。行の区切りは前と同じ（プローブの 672 通り × 2 クラスが 64bit・32bit とも一致） | なし |

## 書式

- ファイルは `wine/patches/<フォルダー>/<DLL>-[external-][win7-]<内容>.patch` です。番号は付けません。`external` は opt-in のときだけ効くもの、`win7` は Windows 7 の
  シェルのためのもの（`external-win7` は `WIN4WINE_SHELL=win7` のときだけ効くもの）に付けます。いくつもの DLL にまたがるものは `dlls` にします。
  名前は、ほかのフォルダーのパッチとも重ならないものにします。
- 先頭は `From:` と `Subject: [PATCH] <DLL>: <内容>` です。本文は英語で、次の項目のうち必要なものを書きます。ほかのパッチは名前で指します。
  - `Purpose:` 目的
  - `XP behavior:` / `Windows behavior:` 実際の XP や Windows 7（参照用の VM で、公開 API と画面）で測った挙動
  - `Wine before:` 変更前の Wine の挙動と、その原因
  - `Change:` 変更の内容
  - `Evidence:` 根拠になる試験（`tests/`）や測定
  - `Scope:` 効く範囲（opt-in の有無、対象のウィンドウやクラス）
  - `Old patches:` 最初の整理（2026-10-10）より前の番号（書いた時点のまま残しています）
- 本文の後に `---` と diffstat、`git diff` の形の差分を置きます。

## パッチを足すとき

- ファイルを分野のフォルダーに置き、`series` の末尾に 1 行足します。番号は付けず、ほかのパッチの名前や順番は変えません。
  合うフォルダーが無いときだけ、新しいフォルダーを作ります。
- 既存のパッチを直す変更は、後のパッチがそのまま当たるなら、そのパッチに含めます。当たらなくなるなら、新しいパッチにして末尾に足します。
- この文書の表（そのフォルダーの見出しの下）に 1 行足します。`series`、ファイル、この表の食い違いは `w4w` のテスト
  （`w4w/internal/patchstate` の `TestPatchLayout`）が調べます。
- XP のシェルのための挙動は `win4wine_external_shell()` で限ります。文書化された Win32 の挙動の修正で、普通の Wine の
  アプリにも正しいものは、opt-in にしません（`wine-fixes` のパッチと同じ扱い）。
- 未改変の Wine 11.0 に、`.local/bin/w4w patch-state <ソース> wine/patches --apply` で全部当たることを確かめます。
- WoW64 のビルドでは PE のモジュールが i386 と x86_64 の両方になります。プロセスの間で受け渡す構造体は、handle の幅と
  大きさを固定してください（`shell32-external-notify-icon`）。Unix 側の浮動小数点の結果は、32bit と 64bit で同じ丸めになるようにしてください（`winex11-external-drop-shadow`）。
- 新しいファイルを加えたときは、新しいソースとビルドディレクトリで configure からビルドして確かめます。
  使い回したビルドディレクトリでは、Makefile の一覧の漏れや古いオブジェクトに気づけません。
