# Wine のパッチの変遷（記録）

パッチを足したり、番号を振り直したりした経緯と、以前の番号との対応表です。今のパッチの一覧と書式は
[../patches.md](../patches.md) にあります。この文書は書いた時点の記録で、文体も当時のままです。

- 2026-10-10 の段階 2 で、Wine 10.0 用の 0001〜0076 の 76 本を機能ごとの 55 本にまとめ直した。
- 2026-10-10 の段階 5 で基にする Wine を 11.0 にした。upstream に同じ修正が入った3本を外し、11.0 で必要になった1本
  （0016）を加えて、53 本を 0001〜0053 に振り直した（下の「10.0 → 11.0」）。
- 2026-10-10 の段階 6（日本語入力）で2本（0026、0027）を加え、0053（段階 5 の 0051）を広げた。55 本を 0001〜0055 に
  振り直した（下の「段階 6」）。
- 2026-10-10 の段階 7（WoW64）で1本（0017）を加え、0025（今の 0027）と 0026（今の 0028）を直した。56 本を 0001〜0056 に
  振り直した（下の「段階 7」）。
- 2026-10-11 に 0022 を広げた（別のプロセスのクラスのアイコン。下の「64-bit のアプリのタスクバーのアイコン」）。続けて
  2本（0023、0041）を加え、58 本を 0001〜0058 に振り直した（下の「Windows キーと日本語のコンソール」）。
- 2026-10-11 の段階 8（後回しの候補）で1本（0041）を加え、0032 と 0037 を直した。59 本を 0001〜0059 に振り直した
  （下の「段階 8」）。
- 2026-10-11 の段階 9（ログイン画面）で1本（0043）を加えた。60 本を 0001〜0060 に振り直した（下の「段階 9」）。
- 2026-10-12 の段階 10（DPI）で1本（0044）を加え、0036、0046、0049 を広げた。61 本を 0001〜0061 に振り直した
  （下の「段階 10」）。
- 2026-10-12 の段階 11（Wayland のセッション）で 0027 を広げ、1 本（0062）を末尾に加えた（下の「段階 11」）。番号の振り直しは無い。
- 2026-10-12 の ReactOS のシェル（段階 12）で 0035 と 0047 を広げ、4 本（0063〜0066）を末尾に加えた（下の「段階 12」）。番号の振り直しは無い。
- 2026-10-13 に 5 本（0067、窓を動かしたときの下の窓の描き直し。0068、選んだメニュー項目のフェード。0069 と 0070、変換中の文字を入力欄の中に出す。0071、Win+R のダイアログが有効にならないことがあった）を末尾に加えた。番号の振り直しは無い。
- 2026-10-13〜16 に、ウィンドウの寄せ（0073）、描画の速さ（0074、0075）、DrawThemeParentBackground の位置（0076）、ClearType（0077）、
  Windows 7 のシェル（0078〜0119）を末尾に加えた。番号の振り直しは無い。
- 2026-10-16 に、末尾に溜まった 0067〜0119 を整理した。既存のパッチを直すだけのもの 5 本を元のパッチに含め（0071 → 0023、
  0069 → 0029、0117 → 0102、0116 と 0118 → 0105）、ほかはまとまりに合う位置に移した。Windows 7 のシェルのパッチは
  「API と Wine の修正」「版 4 のテーマ」「セッション」「見た目」に分け、名前を書式（`external`、`win7`）に揃えた。119 本を
  0001〜0114 に振り直した（下の「2026-10-16 の整理」）。整理の後で、0296 は ReactOS にも広げて `rundll32-win7-shell32-entry-points` から名前を変えた（下の表は新しい名前）。
最後に当てた後のソースは整理の前と同じ。
  この整理の前の Windows 7 の文書は、0078 より前のパッチを、移植用のリポジトリのコミットの番号（例: 0053 = 今の 0065
  タスクバーの背景）で書いたところがある。
- 2026-10-16 に 0115（riched20。Windows 7 の検索欄の日本語）を「Windows 7 の見た目」の最後に加えた。番号の振り直しは無い。
- 2026-10-16 の polish ブランチで 0115 を広げ（ホストの書式、DEFAULT_CHARSET）、0116（コンボ ボックスの一覧を外のクリックで閉じる）と 0117（IME の変換中の文字の下線）を末尾に加えた。master に入れる前に、まとまりの位置に並べ直す。
- 2026-10-16 の polish ブランチで、XP のセッションの細部を実機と比べて合わせる 0118〜0123 を末尾に加えた（並べ直しは master の前）。
- 同じく 0124（ReactOS のシェルの Common Controls 6）を末尾に加えた。
- 2026-10-16 の polish ブランチで、末尾の 0116〜0118 をまとまりの位置に移した（下の「polish の並べ直し」）。0119〜0124 は
  Windows 7 のシェルのために加えた仕組みを使うので、末尾の「XP と ReactOS のシェルの細部」のまとまりとして残した。あわせて、
  0069（今の 0072）が書き直していた 0059（今の 0062）の XP の拡大縮小を、書き直した後の形で 0059 に含めた。最後に当てた後のソースは並べ直しの前と同じ。
- 2026-10-17 の taskbar-settings ブランチ（Windows 7 のタスクバーの設定）で、2 本を「Windows 7 のシェルが呼ぶ API と Wine の修正」の
  最後に加え（0096 SendNotifyMessage のブロードキャストの文字列、0097 DM_REPOSITION）、最大化した窓を作業領域に合わせ直す変更を
  0024 に含めた。旧 0096〜0124 は 0098〜0126 になった（下の「タスクバーの設定」）。
- 2026-10-17 の win7-wayland ブランチ（Windows 7 のシェルの Wayland のセッション）で、0079 の gdi32 CreateBitmapFromDxSurface を
  スタブから失敗を返す関数にし（フォルダの窓の後でスタートボタンを押すとシェルが落ちた）、0107 を Wayland のセッション
  （`WIN4WINE_COMPOSITED`）では合成しないようにした。0079 の PaintMonitor をモニターごとの壁紙にし、0109 で Windows 7 の
  シェルのプロセスには DwmIsCompositionEnabled を FALSE にした。番号と本数は変えていない。labwc のパッチを広げ、wlroots に
  0003 を加えた。
- 2026-10-17 の見直し（review-fixes ブランチ）で、0075 を「Wayland のセッション」のまとまりに加えた（別のスレッドからの前面の
  知らせが遅れて届いたとき、その後に前面にした窓を活性化し直さない）。旧 0075〜0126 は 0076〜0127 になった（下の「見直し」）。
  上の win7-wayland の項の 0079・0107・0109 は、今の 0080・0108・0110。
- 2026-10-20 の性能の調整で、0009 を「Wine 一般の修正」の最後に加えた（TrackMouseEvent の追跡が、上に重なった窓で
  終わるように）。旧 0009〜0127 は 0010〜0128 になった（下の「性能」）。
- 2026-10-20 の english-win7 ブランチで、0010・0011・0110 を加えた（下の「英語版の Windows 7」）。続く quick-launch ブランチで、
  0129〜0131（XP と ReactOS の細部）の後の末尾に 0132（ほかのプロセスの窓の SetWindowPlacement）と 0133（Windows 7 の項目
  ダイアログ）を加え、0094 を広げた。
- 2026-10-21 に末尾の 0132・0133 をまとまりの位置に移した（下の「クイック起動の後の整理」）。最後に当てた後のソースは並べ直しの前と同じ。
- 2026-10-21 に AshesTom さんのフォークの XP のセッションのための 17 本を、まとまりの位置に加えた（下の「AshesTom さんのフォークの
  統合」）。150 本。
- 2026-10-21 の後、LunaticOS の取り込み、シェルの設定、Windows 7 のコントロール パネルなどの 172 本（0152〜0322）を末尾に加えた。
- 2026-12-10 に、末尾の 0152〜0322 をまとまりの位置に分け、既存のパッチを直すだけの 6 本を元のパッチに含めた（下の「2026-12-10 の整理」）。
  316 本。最後に当てた後のソースは整理の前と同じ。
- 2026-12-11 に、Windows 7 の「Windows クラシック」の 4 本（0317〜0320）のうち 3 本を「Windows 7 の見た目」の後に移し、1 本を
  0142（今の 0146）に含めた（下の「2026-12-11 の整理」）。319 本。
- 2026-12-11 に、MessageBeep とメッセージ ボックスのサウンドの 1 本を「音量とサウンド」の最後（0253）に加えた
  （下の「2026-12-11 のサウンド」）。320 本。
- 2026-12-11 に、LunaticOS の新しい 9 本をまとまりの位置に加え、2 本の直しを既存の 0191・0220（今の 0201・0230）に含めた
  （下の「2026-12-11 の LunaticOS の取り込み」）。Windows 7 のワードパッドのための msxml3 の 1 本（今の 0197）と、ワードパッドとペイントのリボンのための user32 の 1 本（0138、
  「Windows 7 の見た目」の最後）も加えた。331 本。
- 2026-12-11 に、Windows 7 の個人設定のテーマの絵のための combase と rpcss の 1 本を「Wine 一般の修正（その 2）」の最後
  （0200）に加えた。それまでの 0200〜0331 は 0201〜0332 になった。332 本。同じときに、文書の「0266/0287」のような `/` で
  つないだ番号の 2 つ目以降が前の振り直しで直っていなかったのを、パッチの名前で確かめて直した。
- 2026-12-11 に、Windows 7 の個人設定のための 3 本（user32 の画像の壁紙、uxtheme の形式 4 の説明のプロパティ、dwmapi の 2 つの序数）を
  「Windows 7 のコントロール パネル」の最後（0324〜0326）に加えた。それまでの 0324〜0332 は 0327〜0335 になった。335 本。
- 2026-12-11 に、Windows 7 の個人設定の残り（「デスクトップ アイコンの設定」）のために 4 本を加えた。comctl32 のリスト ビューの
  位置の 1 本を「Wine 一般の修正（その 2）」の最後（0201）に、shell32 の 3 本（コントロール パネルの項目のコマンド、デスクトップ
  アイコンの設定、アイコンの変更）を「Windows 7 のコントロール パネル」の最後（0328〜0330）に。それまでの 0201〜0326 は
  0202〜0327 に、0327〜0335 は 0331〜0339 になった。339 本。
- 2026-12-11 に、Windows 7 の個人設定が当てたテーマを「未保存のテーマ」にしないための win32u と uxtheme の 1 本を
  「Windows 7 のコントロール パネル」の最後（0331）に加えた。それまでの 0331〜0339 は 0332〜0340 になった。340 本。
- 同じ日に、Windows 7 のマウスのポインターの配色のための kernelbase と user32 の 2 本を「Windows 7 のコントロール パネル」の
  最後（0332、0333）に加えた。それまでの 0332〜0340 は 0334〜0342 になった。342 本。
- 2026-12-12 に、Windows 7 のスクリーン セーバーの設定のための comctl32、win32u、winex11 の 3 本を「Windows 7 のコントロール
  パネル」の最後（0334〜0336）に加え、0206 を Windows 7 のセッションにも広げた（名前から xp を除いた）。それまでの 0334〜0342 は
  0337〜0345 になった。345 本。
- 同じ日に、Windows 7 の「ウィンドウの色とデザイン」の適用とプレビュー、テーマの適用の後のデスクトップのための shcore、user32 と
  win32u、win32u、win32u、user32 の 5 本を「Windows 7 のコントロール パネル」の最後（0337〜0341）に加えた。それまでの 0337〜0345 は
  0342〜0350 になった。350 本。
- 同じ日に、ほかのプロセスの窓に入れた子の窓（スクリーン セーバーのプレビュー）のための win32u と winex11 の 1 本を
  「Windows 7 のコントロール パネル」の最後（0342）に加えた。それまでの 0342〜0350 は 0343〜0351 になった。351 本。
- 同じ日に、ポインターの配色を起動中のプログラムに反映する user32 と win32u の 1 本を「Windows 7 のコントロール パネル」の
  最後（0343）に加えた。それまでの 0343〜0351 は 0344〜0352 になった。352 本。
- 同じ日に、Windows 2000 のシェル（yuyukkuri さんの PR #14 の引き継ぎ）のための 6 本を新しいまとまり「Windows 2000 のシェル」
  （0353〜0358）として最後に加え、0019（`WIN4WINE_SHELL_WIN2K`）、0043、0120 と 0313 を Windows 2000 のセッションにも広げた。358 本。
- 同じ日に、Windows 2000 の「電源オプション」のための kernelbase の 1 本を「Windows 2000 のシェル」の最後（0359）に加えた。359 本。
- 同じ日に、0206、0249、0253、0265、0333、0342、0343 を Windows 2000 のセッションにも広げ、0017 にパスの無い音の
  ファイル名（Windows 2000 のサウンドの設定）を加えた。本数は変わらない。
- 同じ日に、INF のレジストリのビューのための setupapi の 1 本を「Windows 2000 のシェル」の最後（0360）に加えた。360 本。
- 同じ日に、XP（と Windows 7）向けだった 0052（最小化のアニメーション）、0157（ブリーフケース）、0210（ストリームの名前）、0232
  （`control`）、0340（ほかのプロセスへのシステムの色）を Windows 2000 のセッションにも広げ、フォントの列挙のシステム リンク
  （0361）と SetSysColorsTemp の win32u への伝達（0362）を「Windows 2000 のシェル」の最後に加えた。362 本。

- 2026-12-12 に、Windows 2000 のシェルのための 19 本（0363〜0381: 接続の名前、ndis、netcfgx、LR_LOADTRANSPARENT、winmm、ゾーンの名前、
  リスト ボックス、OpenGL、イメージ リスト、サイズ変更、模様、メニュー バー、グラデーション、アイコン、外字）を
  「Windows 2000 のシェル」の最後に加えた。381 本。
- 2026-12-13 に、2026-12-10 の整理の後に末尾に溜まった Windows 7 の個人設定（0325〜0343）と Windows 2000 のシェル（0353〜0381）の
  パッチのうち、どのシェルにも効く修正をまとまりの位置に移し、既存のパッチを直すだけの 2 本を元のパッチに含めた
  （下の「2026-12-13 の整理」）。379 本。
- 2026-12-16 に、v0.20.0 の前に末尾に溜まった 0380〜0394 を整理した。既存のパッチを直すだけの 7 本を元のパッチに含め、
  ほかはまとまりの位置に移した（下の「2026-12-16 の整理」）。387 本。
- 2026-12-16 に、v0.20.0 の rc.2 で Windows 2000 のシェルの 3 本（0388〜0390。小さいアイコンの縮小、フォーカスの四角形、スタート ボタンの
  ビットマップ）を「Windows 2000 のシェル」の最後に加え、0089（見えないトップレベルの窓への SetFocus でフォアグラウンドにしない）を広げた。390 本。
- 2026-12-17 に、0021 を Windows 7 のシェルにも広げた（`\w7-explorer.exe` を `C:\w7\explorer\explorer.exe` と答える。スタート メニューの
  よく使うプログラム）。
- 2026-12-17 に、CompareString の NORM_STOP_ON_NULL（0223）を「Wine 一般の修正（その 2）」の最後に加え、既存のパッチを直すだけの 2 本
  （0388、0389）を元のパッチに含めた（下の「2026-12-17 の整理」）。389 本。

それ以前の文書（`docs/history/investigations.md` の各節と、Git 管理外の開発の記録）に出てくるパッチ番号は、書いた時点の番号（段階 2 より前の旧番号、
段階 2〜4 の 10.0 版の番号、段階 5 の 11.0 版の番号、または段階 6 の番号）。下の対応表で今の番号に読み替える。

## 2026-12-20 の変更

.theme・.themepack を開くと Windows 7 と同じくテーマが当たるように、0361（`desk.cpl desk,@Themes ...` のように .cpl の後が空白の
コマンド）、0364（`control /applet`）、0368（`?Theme=` のページと desk.cpl のテーマの動作を `C:\w7\w7-control.exe` で動かす）を
変えた。番号と本数は変わらない。あわせて、2026-12-18 の整理（その 3）で docs/windows7.md の番号の参照が 4〜6 ずれて
いたもの（135 か所）を直した。

Windows 7 のセッションで ShellExecuteEx がどの URL でも ERROR_FILE_NOT_FOUND で失敗していたのを直すため、0097 の ieframe に
「インターネット」のフォルダ（CLSID_Internet）を足した（Windows 7 のセッションだけ）。番号と本数は変わらない。

## 2026-12-19 の変更

0373 を XP、Windows 2000、ReactOS のシェルにも広げ（開いている窓の枠を合わせ直す。#43 のスタイルの寸法）、名前を
`win32u-win7-refit-frames` から `win32u-refit-frames` にした。

続けて、外部シェルの窓の組の 0245 の後に 0246 `winex11-external-pointer-leave`（Linux の窓へ出たポインタ。#43 のツールチップ）を
入れた。旧 0246〜0397 は 1 つずつ後ろの 0247〜0398 になり、全部で 398 本。上の 0373 の変更は、この後の番号では 0374。

## 2026-12-18 の整理（その 3、PR #44）

旧番号は、この整理の前（b92a9af）の番号。PR #44 の 2 本（拡大鏡、不透明度 0 の層の窓）は、PR では最後（0380・0381）にあったものを、
Windows 7 のシェルが呼ぶ API（0113）と外部シェルの窓（0246）の組に置いた。
2 本の中身は PR と同じで、間に入ったことで、後のパッチとの境目（user32 の序数 2000、win32u の窓の関数の並び）だけを合わせた。
パッチの本文のコメントのパッチ番号も新しい番号にした（ファイルのモードの 8 進数は変えない）。

| 現在 | 旧番号 | 名前 |
|---|---|---|
| 0001〜0112 | 同じ | （順は同じ） |
| 0113 | （PR #44） | `dlls-win7-magnifier` |
| 0114〜0245 | 0113〜0244 | （順は同じ） |
| 0246 | （PR #44） | `win32u-external-alpha-zero-layered` |
| 0247〜0397 | 0245〜0395 | （順は同じ） |

## 2026-12-18 の整理（その 2）

旧番号は、この整理の前（ccd234d）の番号。XP と Windows 7 のスタイルの枠の当たり判定と `GetTitleBarInfo`（0340）は、それが使う
Windows 7 のキャプションの枠（0338）と `WM_GETTITLEBARINFOEX`（0339）の後に置いた。
最後に当てた後のソースは、整理の前に直しを足したものと同じ。

| 現在 | 旧番号 | 名前 |
|---|---|---|
| 0001〜0339 | 同じ | （順は同じ） |
| 0340 | （新しい） | `uxtheme-themed-frame-hit-test` |
| 0341〜0395 | 0340〜0394 | （順は同じ） |

## 2026-12-18 の整理

旧番号は、この整理の前（b9f0097）の番号。Windows 2000 と XP の「大きいフォント」（120 DPI）とその周りの直しを、元のパッチに含めた:
0056（DIB の拡大縮小の画素の選び方）、0061（コンピュータの DPI、twip で持つ寸法、120 DPI のストック フォント）、0142（ビジュアル
スタイルのメニュー バーの色）、0146（Windows 2000 のメッセージ ボックス）、0208（DelReg の行）。新しいスクロールバーの角の
サイズ グリップ（0224）、wineserver のフックの数え方（0225）、XP と Windows 7 のスタイルのキャプション ボタンの幅（0226。Windows 7
のツール ウィンドウのキャプションも）は「Wine 一般の修正（その 2）」の最後に、Windows 7 の `WM_GETTITLEBARINFOEX`（0339）は
Windows 7 のキャプションの枠（0338。Vista より前のプログラムとクラシックの枠を直した）の後に、setupapi の確認とディスクの要求
（0394）は「Windows 2000 のシェル」の最後に置いた。0226 は 0284（旧 0281）の後の user32 の sysparams.c の位置に合わせて当てる。
最後に当てた後のソースは、整理の前に直しを足したものと同じ（ソースの中のパッチ番号のコメント 6 ファイルだけが違う）。

| 現在 | 旧番号 | 名前 |
|---|---|---|
| 0001〜0223 | 同じ | （0056、0061、0142、0146、0208 に直しを含めた） |
| 0224 | （新しい） | `win32u-scroll-corner-size-grip` |
| 0225 | （新しい） | `server-hook-counts-removed-hooks` |
| 0226 | （新しい） | `user32-themed-caption-button-widths` |
| 0227〜0338 | 0224〜0335 | （順は同じ。0338 に直しを含めた） |
| 0339 | （新しい） | `user32-win7-title-bar-info` |
| 0340〜0393 | 0336〜0389 | （順は同じ） |
| 0394 | （新しい） | `setupapi-win2k-disk-prompts` |

## 2026-12-17 の整理

旧番号は、この整理の前（59b1b68）の番号。既存のパッチを直すだけの 2 本を元のパッチに含めた: 0388 → 0145（Windows 2000 の小さいアイコンも
画素を拾って縮める）、0389 → 0146（Windows 2000 のフォーカスの四角形も Windows 7 の模様）。新しい 0223（CompareString の
NORM_STOP_ON_NULL。opt-in なし）は「Wine 一般の修正（その 2）」の最後に置いた。
最後に当てた後のソースは、整理の前に 0223 を足したものと同じ（ソースの中のパッチ番号のコメント 9 か所だけが違う）。

| 現在 | 旧番号 | 名前 |
|---|---|---|
| 0001〜0144 | 同じ | （順は同じ） |
| 0145 | 0145 + 0388 | `user32-external-xp-system-icons` |
| 0146 | 0146 + 0389 | `user32-external-xp-message-boxes` |
| 0147〜0222 | 同じ | （順は同じ） |
| 0223 | （新しい） | `kernelbase-compare-string-stop-on-null` |
| 0224〜0388 | 0223〜0387 | （順は同じ） |
| 0389 | 0390 | `comctl32-win2k-start-button-bitmap` |

## 2026-12-16 の整理

旧番号は、この整理の前（v020-fixes、7def980）の番号。既存のパッチを直すだけの 7 本を元のパッチに含めた: 0384 → 0051
（Show Desktop の 2 回目の前面の権利）、0385 と 0390 → 0089（遅れた活性化）、0393 → 0231（平滑化を切った設定。今の 0233）、
0380、0388、0389 → 0316（Windows キーとタスク リスト。今の 0323。名前を `dlls-external-start-menu-keys` にした）。opt-in の要らない
0391（ツリー ビュー）と 0394（DrawCaptionTemp の押されたボタン）は「Wine 一般の修正（その 2）」の最後（0221、0222）に、
外部シェルのフォアグラウンドの 0381〜0383、0386、0387 は「外部シェルの窓」の最後（0236〜0240）に、Windows 2000 のタスク バーの
アイコンの 0392 は「Windows 2000 のシェル」の最後（0387）に移した。0392 は 0316（今の 0323）の後でないと当たらない。
最後に当てた後のソースは整理の前と同じ（ソースの中のパッチ番号のコメント 9 か所だけが違う）。

| 現在 | 旧番号 | 名前 |
|---|---|---|
| 0001〜0050 | 同じ | （順は同じ） |
| 0051 | 0051 + 0384 | `win32u-external-other-process-placement` |
| 0052〜0088 | 同じ | （順は同じ） |
| 0089 | 0089 + 0385 + 0390 | `win32u-external-stale-activation` |
| 0090〜0220 | 同じ | （順は同じ） |
| 0221 | 0391 | `comctl32-treeview-width-after-custom-draw` |
| 0222 | 0394 | `win32u-drawcaptiontemp-pushed-dither` |
| 0223〜0232 | 0221〜0230 | （順は同じ） |
| 0233 | 0231 + 0393 | `win32u-shell-standard-smoothing` |
| 0234〜0235 | 0232〜0233 | （順は同じ） |
| 0236 | 0381 | `winex11-external-minimized-no-net-active` |
| 0237 | 0382 | `server-external-starting-program-foreground-lock` |
| 0238 | 0383 | `win32u-external-minimize-activates-next` |
| 0239 | 0386 | `server-external-hotkey-user-input` |
| 0240 | 0387 | `winex11-external-foreign-active-window` |
| 0241〜0322 | 0234〜0315 | （順は同じ） |
| 0323 | 0316 + 0380 + 0388 + 0389 | `dlls-external-start-menu-keys`（旧 `dlls-external-win7-start-menu-keys`） |
| 0324〜0386 | 0317〜0379 | （順は同じ） |
| 0387 | 0392 | `win32u-external-shared-window-icons` |

## 2026-12-13 の整理

旧番号は、この整理の前（master、bde010b）の番号。どのシェルにも効く修正を、それぞれのまとまりの最後に移した。
「Wine 一般の修正（その 2）」に、Windows 7 の個人設定と Windows 2000 のシェルのための一般の修正と外字（0202〜0220）、
「外部シェルの窓」にほかのプロセスの子の窓と模様（0232、0233）、「ドライブ」にボリュームの GUID のパス（0243）、
「音量とサウンド」に winmm（0289）、「ネットワーク接続」に ndis と netcfgx（0314、0315）。Windows 7 だけのものは
「Windows 7 のコントロール パネル」に、Windows 2000 だけのものは「Windows 2000 のシェル」に残した。shcore の 1 本（0350）は
0326（旧 0301）の shlwapi の序数の後でないと当たらないので、SetSysColorsTemp の 1 本（0376）は 0358・0359（旧 0339・0340）の
後でないと当たらないので、それぞれのまとまりに残した。既存のパッチを直すだけの 2 本を元のパッチに含めた（0343 → 0333、
0381 → 0379）。0333 は 0343 の位置（0361）に移して含め、題を `user32, win32u: Windows 7's pointer scheme, also in running programs` にした。
最後に当てた後のソースは整理の前と同じ（ソースの中のパッチ番号のコメント 9 か所だけが違う）。

| 現在 | 旧番号 | 名前 |
|---|---|---|
| 0001〜0201 | 同じ | （順は同じ） |
| 0202 | 0325 | `user32-wallpaper-pictures` |
| 0203 | 0326 | `uxtheme-v4-documentation` |
| 0204 | 0332 | `kernelbase-indirect-string-environment` |
| 0205 | 0335 | `win32u-screen-saver-secure` |
| 0206 | 0341 | `user32-ordinal-2000` |
| 0207 | 0356 | `user32-expand-icon-file-names` |
| 0208 | 0360 | `setupapi-addreg-view-flags` |
| 0209 | 0361 | `win32u-enumerate-linked-charsets` |
| 0210 | 0366 | `user32-loadtransparent-rle` |
| 0211 | 0368 | `urlmon-shell-zone-names` |
| 0212 | 0369 | `user32-listbox-setfont-integral-height` |
| 0213 | 0370 | `opengl32-single-buffered-front-present` |
| 0214 | 0372 | `win32u-sizing-from-pointer` |
| 0215 | 0375 | `win32u-gradient-fixed-step` |
| 0216 | 0376 | `user32-icon-color-count` |
| 0217 | 0377 | `user32-icon-shrink-average` |
| 0218 | 0378 | `win32u-caption-gradient-edges` |
| 0219 | 0379 + 0381 | `gdi32-eudc` |
| 0220 | 0380 | `win32u-eudc-glyph-substitution` |
| 0221〜0231 | 0202〜0212 | （順は同じ） |
| 0232 | 0336 | `winex11-external-child-of-other-process` |
| 0233 | 0373 | `user32-shell-desktop-pattern` |
| 0234〜0242 | 0213〜0221 | （順は同じ） |
| 0243 | 0353 | `kernelbase-drivetype-volume-guid` |
| 0244〜0288 | 0222〜0266 | （順は同じ） |
| 0289 | 0367 | `winmm-preferred-device-init` |
| 0290〜0313 | 0267〜0290 | （順は同じ） |
| 0314 | 0364 | `ndis-query-selected-stats` |
| 0315 | 0365 | `netcfgx-class-installer` |
| 0316〜0349 | 0291〜0324 | （順は同じ） |
| 0350 | 0337 | `shcore-create-thread-with-handle` |
| 0351 | 0327 | `dwmapi-win7-theme-apply` |
| 0352 | 0328 | `shell32-win7-cp-item-commands` |
| 0353 | 0329 | `shell32-win7-desktop-icons` |
| 0354 | 0330 | `shell32-win7-pick-icon` |
| 0355 | 0331 | `win32u-uxtheme-win7-metrics-as-given` |
| 0356 | 0334 | `comctl32-win7-sheet-button-pressed` |
| 0357 | 0338 | `dlls-win7-window-color-preview` |
| 0358 | 0339 | `win32u-win7-refit-frames` |
| 0359 | 0340 | `win32u-win7-reload-sys-colors` |
| 0360 | 0342 | `win32u-win7-other-process-children` |
| 0361 | 0333 + 0343 | `user32-win7-pointer-scheme` |
| 0362〜0370 | 0344〜0352 | （順は同じ） |
| 0371 | 0354 | `user32-win2k-system-icons` |
| 0372 | 0355 | `shell32-win2k-registered-folders` |
| 0373 | 0357 | `shell32-win2k-profile-layout` |
| 0374 | 0358 | `win32u-win2k-display-mode-fields` |
| 0375 | 0359 | `kernelbase-win2k-console-session` |
| 0376 | 0362 | `win32u-sys-colors-temp` |
| 0377 | 0363 | `setupapi-win2k-connection-name` |
| 0378 | 0371 | `ntdll-win2k-explorer-image-list-depth` |
| 0379 | 0374 | `win32u-win2k-menu-bar-layout` |

## 2026-12-11 の LunaticOS の取り込み

旧番号は、この取り込みの前（master、8267688）の番号。LunaticOS（84da729）の新しいパッチ 9 本を、それぞれのまとまりの位置に
加えた（括弧は LunaticOS の番号）。LunaticOS が既存のパッチに加えた直し 2 つ（壁紙の位置をすぐ変える、XP のシェルでアプレットを
XP の shell32 で開く）は、元の 0191 と 0220 に含めた。LunaticOS の 0216 は、同じ変更が 0175（今の 0178）にあるので加えていない。

| 現在 | 旧番号 | 名前 |
|---|---|---|
| 0001〜0137 | 同じ | （順は同じ） |
| 0138 | 新 | `user32-win7-single-line-line-feed`（Windows 7 のリボンのため） |
| 0139〜0155 | 0138〜0154 | （順は同じ） |
| 0156 | 新（0202） | `wineboot-external-quote-run` |
| 0157 | 新（0215） | `ntdll-external-xp-readonly-folders` |
| 0158〜0192 | 0155〜0189 | （順は同じ） |
| 0193 | 新（0206） | `ntdll-gsbase-restored` |
| 0194 | 新（0213） | `comctl32-wizard-proptitle` |
| 0195 | 新（0214） | `riched20-empty-face-name` |
| 0196 | 新（0217） | `msxml3-load-dispatch` |
| 0197 | 新 | `msxml3-dtd-default-attributes`（Windows 7 のワードパッドのため） |
| 0198 | 新（0218） | `comctl32-wizard-watermark-repaint` |
| 0199 | 新（0219） | `urlmon-unc-intranet` |
| 0200〜0263 | 0190〜0253 | （順は同じ。0201 と 0230 は直しを含む） |
| 0264 | 新（0207） | `winmm-drivers32-midi` |
| 0265〜0331 | 0254〜0320 | （順は同じ） |

## 2026-12-11 のサウンド

旧番号は、この並べ直しの前（sounds ブランチ、9d484a7）の番号。末尾に加えた 0320 を「音量とサウンド」（0249〜0252）の後に移した。
最後に当てた後のソースは並べ直しの前と同じ（0254 の中の、0255 を指すパッチ番号のコメント 1 か所だけが違う）。

| 現在 | 旧番号 | 名前 |
|---|---|---|
| 0001〜0252 | 同じ | （順は同じ） |
| 0253 | 0320 | `message-beep-sound-scheme` |
| 0254〜0320 | 0253〜0319 | （順は同じ） |

## 2026-12-11 の整理

旧番号は、この整理の前（win7-classic ブランチ、1480dc2）の番号。末尾に加えた Windows 7 の「Windows クラシック」のうち 3 本を、
「Windows 7 の見た目」（0129〜0137）の後の新しいまとまり（0138〜0140）に移した。フォーカスの枠の 0318 は、その枠を描く 0142 を
直すものなので、0142 に含めた。最後に当てた後のソースは整理の前と同じ（ソースの中のパッチ番号のコメント 10 か所だけが違う）。

| 現在 | 旧番号 | 名前 |
|---|---|---|
| 0001〜0137 | 同じ | （順は同じ） |
| 0138 | 0317 | `win32u-comctl32-win7-classic-start-button` |
| 0139 | 0319 | `win32u-win7-marlett-mono` |
| 0140 | 0320 | `comctl32-win7-classic-buttons` |
| 0141〜0144 | 0138〜0141 | （順は同じ） |
| 0145 | 0142 + 0318 | `user32-external-xp-message-boxes` |
| 0146〜0319 | 0143〜0316 | （順は同じ） |

## 2026-12-10 の整理

旧番号は、この整理の前（win7-polish ブランチ、c6d917d）の番号。2026-10-21 の後に末尾に溜まった 0152〜0322 を、まとまり
（Wine 一般の修正（その 2）、外部シェルの窓、ドライブ、ネットワーク ドライブと共有、印刷、設定を Linux へ、ReactOS の設定、
音量、ネットワーク接続、Windows 7 のコントロール パネル、Windows 7 のユーザー アカウント）に分けた。既存のパッチを直すだけの
もの 6 本を元のパッチに含めた（0321 → 0043、0320 → 0102、0240 → 0231、0269 → 0243、0297 → 0246、0268 → 0248）。
0043 の名前は `win32u-external-xp-input-languages` から、0248（旧）の名前は `shell32-win7-power-options-advanced` から変えた。
最後に当てた後のソースは整理の前と同じ（ソースの中のパッチ番号のコメントと、win32u/input.c の関数 1 つの位置だけが違う）。

| 現在 | 旧番号 | 名前 |
|---|---|---|
| 0001〜0042、0044〜0101、0103〜0151 | 同じ | （順は同じ） |
| 0043 | 0043 + 0321 | `win32u-external-input-languages` |
| 0102 | 0102 + 0320 | `ntdll-mui-files` |
| 0152 | 0155 | `ntdll-unix-process-handles` |
| 0153 | 0156 | `dlls-window-property-cache` |
| 0154 | 0157 | `opengl32-batch-immediate-mode` |
| 0155 | 0158 | `ole32-clipboard-window-thread-exit` |
| 0156 | 0159 | `gdi32-uniscribe-script-cache-race` |
| 0157 | 0160 | `server-release-clip-on-thread-exit` |
| 0158 | 0161 | `shcore-reg-set-path-size` |
| 0159 | 0162 | `msi-component-from-descriptor` |
| 0160 | 0163 | `combase-surrogate-needs-appid` |
| 0161 | 0253 | `combase-32-bit-surrogate-from-64-bit` |
| 0162 | 0165 | `win32u-menu-start-end-events` |
| 0163 | 0168 | `ntdll-query-information-by-name` |
| 0164 | 0184 | `ntdll-run-encoding` |
| 0165 | 0203 | `shcore-isos-editions` |
| 0166 | 0212 | `uxtheme-theme-sys-metrics-of-handle` |
| 0167 | 0241 | `gdi32-bidi-format-controls` |
| 0168 | 0242 | `comctl32-taskdialog-resource-title` |
| 0169 | 0244 | `comctl32-listview-tile-view` |
| 0170 | 0226 | `comctl32-vertical-trackbar-channel` |
| 0171 | 0247 | `comctl32-propsheet-lastchanceapply` |
| 0172 | 0267 | `comctl32-propsheet-fusion-context` |
| 0173 | 0292 | `comctl32-propsheet-frame-own-context` |
| 0174 | 0254 | `user32-align-rects` |
| 0175 | 0255 | `user32-set-display-config` |
| 0176 | 0256 | `ntdll-rtl-registry-user` |
| 0177 | 0262 | `combase-hbitmap-inproc-unmarshal` |
| 0178 | 0281 | `wow64win-set-window-long-ptr` |
| 0179 | 0293 | `gdi32-uniscribe-fallback-baseline` |
| 0180 | 0299 | `dwmapi-composition-capable` |
| 0181 | 0300 | `shlwapi-property-bag` |
| 0182 | 0301 | `uxtheme-enum-theme-properties` |
| 0183 | 0311 | `oleaut32-expand-typelib-path` |
| 0184 | 0316 | `user32-mui-icons` |
| 0185 | 0319 | `win32u-font-file-info` |
| 0186 | 0322 | `comctl32-treeview-checkbox-notify` |
| 0187 | 0152 | `win32u-external-hold-unpainted-surface` |
| 0188 | 0153 | `win32u-external-shell-wallpaper-change` |
| 0189 | 0154 | `user32-external-xp-shell-icon-file` |
| 0190 | 0164 | `user32-hung-windows` |
| 0191 | 0166 | `winex11-external-xp-screen-saver-setting` |
| 0192 | 0167 | `user32-lock-work-station-request` |
| 0193 | 0202 | `user32-external-whole-frames` |
| 0194 | 0204 | `win32u-external-desktop-no-fullscreen-clip` |
| 0195 | 0205 | `ntdll-external-xp-no-stream-files` |
| 0196 | 0219 | `win32u-external-display-change-broadcast` |
| 0197 | 0263 | `win32u-shell-standard-smoothing` |
| 0198 | 0169 | `mountmgr-udisks2-signals-only` |
| 0199 | 0170 | `mountmgr-drive-change-notifications` |
| 0200 | 0171 | `mountmgr-eject-disc-images` |
| 0201 | 0172 | `mountmgr-removable-disks` |
| 0202 | 0173 | `mountmgr-eject-sticks` |
| 0203 | 0174 | `mountmgr-free-removed-letters` |
| 0204 | 0178 | `ntdll-network-drives-no-stat` |
| 0205 | 0207 | `ntdll-mountmgr-drive-device-eject` |
| 0206 | 0209 | `mountmgr-disc-image-bus-type` |
| 0207 | 0175 | `mpr-persistent-connections` |
| 0208 | 0176 | `mpr-external-connect-dialogs` |
| 0209 | 0177 | `credui-credential-control` |
| 0210 | 0179 | `mpr-network-browsing` |
| 0211 | 0180 | `netapi32-local-shares` |
| 0212 | 0181 | `hnetcfg-no-firewall-services` |
| 0213 | 0182 | `advapi32-effective-rights` |
| 0214 | 0183 | `netapi32-local-accounts` |
| 0215 | 0185 | `advapi32-local-account-names` |
| 0216 | 0186 | `control-external-userpasswords2` |
| 0217 | 0208 | `control-external-shell-folders` |
| 0218 | 0187 | `advapi32-inheritance-source` |
| 0219 | 0188 | `server-external-folder-admins` |
| 0220 | 0189 | `server-external-home-closed` |
| 0221 | 0190 | `advapi32-dacl-protection` |
| 0222 | 0191 | `server-external-unix-rights` |
| 0223 | 0192 | `advapi32-tree-reset-security` |
| 0224 | 0193 | `server-external-shown-lists` |
| 0225 | 0194 | `advapi32-external-inherit-walk` |
| 0226 | 0195 | `winspool-follow-cups` |
| 0227 | 0196 | `winspool-property-sheets` |
| 0228 | 0197 | `wineps-report-ok` |
| 0229 | 0198 | `winspool-cups-jobs` |
| 0230 | 0199 | `winspool-cups-changes` |
| 0231 | 0200 | `winspool-cups-default` |
| 0232 | 0201 | `winspool-cups-delete` |
| 0233 | 0206 | `localspl-cups-job-title-length` |
| 0234 | 0213 | `dlls-date-time-to-linux` |
| 0235 | 0245 | `ntdll-time-set-turns-sync-off` |
| 0236 | 0214 | `dlls-mouse-keyboard-to-linux` |
| 0237 | 0215 | `dlls-power-options-to-linux` |
| 0238 | 0216 | `dlls-sound-volume-to-linux` |
| 0239 | 0217 | `dlls-screen-resolution-to-linux` |
| 0240 | 0218 | `dlls-computer-name-to-linux` |
| 0241 | 0220 | `dlls-reactos-computer-name-to-linux` |
| 0242 | 0227 | `audiosrv-windows-audio-service` |
| 0243 | 0237 | `w32time-linux-ntp-service` |
| 0244 | 0221 | `dlls-reactos-tray-icons` |
| 0245 | 0222 | `uxtheme-reactos-clock` |
| 0246 | 0223 | `mmdevapi-win7-endpoint-masks` |
| 0247 | 0224 | `mmdevapi-win7-endpoint-icons` |
| 0248 | 0225 | `mmdevapi-winepulse-peak-meter` |
| 0249 | 0243 + 0269 | `mmdevapi-win7-sound-device-interface` |
| 0250 | 0260 | `iphlpapi-dhcp-enabled-from-tcpip-parameters` |
| 0251 | 0261 | `setupapi-reactos-network-adapters` |
| 0252 | 0274 | `setupapi-win7-network-components` |
| 0253 | 0282 | `setupapi-xp-network-adapters` |
| 0254 | 0271 | `rasdlg-win7-manual-dial` |
| 0255 | 0272 | `combase-local-server-in-process` |
| 0256 | 0273 | `netman-win7-connections` |
| 0257 | 0275 | `iphlpapi-win7-internal-store` |
| 0258 | 0276 | `dnsapi-dhcpcsvc-mswsock-win7-apply` |
| 0259 | 0277 | `rpcrt4-inq-server-princ-name` |
| 0260 | 0278 | `netman-win7-rename` |
| 0261 | 0279 | `rtutils-tracing-api` |
| 0262 | 0280 | `mprapi-admin-server-connect` |
| 0263 | 0283 | `netman-xp-connections` |
| 0264 | 0284 | `ndis-xp-connection-statistics` |
| 0265 | 0285 | `nsiproxy-link-speed` |
| 0266 | 0286 | `ndis-netbt-devices` |
| 0267 | 0287 | `iphlpapi-flush-ip-net-table` |
| 0268 | 0288 | `dhcpcsvc-repair-renew` |
| 0269 | 0289 | `dhcpcsvc-notify-config-change` |
| 0270 | 0290 | `tcpip-driver` |
| 0271 | 0291 | `dnsrslvr-dns-client-service` |
| 0272 | 0305 | `netprofm-win7-private-list-manager` |
| 0273 | 0306 | `netman-static-client-security` |
| 0274 | 0210 | `dlls-external-win7-start-menu-keys` |
| 0275 | 0211 | `dlls-win7-devices-and-printers` |
| 0276 | 0228 | `user32-win7-calculate-popup-position` |
| 0277 | 0229 | `win32u-win7-dialog-keyboard-cues` |
| 0278 | 0230 | `comctl32-win7-trackbar-focus-cues` |
| 0279 | 0231 + 0240 | `kernelbase-calendar-date-functions` |
| 0280 | 0232 | `wkscli-logoncli-forwarders` |
| 0281 | 0233 | `ntdll-win7-module-activation-context` |
| 0282 | 0234 | `comctl32-win7-propsheet-page-font` |
| 0283 | 0235 | `shell32-win7-cpl-messages` |
| 0284 | 0236 | `shlwapi-win7-registry-ordinals` |
| 0285 | 0238 | `win32u-win7-caption-frames` |
| 0286 | 0239 | `shell32-win7-rundll-window` |
| 0287 | 0246 + 0297 | `powrprof-power-plans` |
| 0288 | 0248 + 0268 | `shell32-win7-power-options` |
| 0289 | 0249 | `netjoin-licensing-check` |
| 0290 | 0250 | `netapi32-name-validate` |
| 0291 | 0251 | `ntdll-win7-system-properties-comctl32` |
| 0292 | 0266 | `ntdll-win7-comctl32-builtin-programs` |
| 0293 | 0252 | `user32-win7-stretch-keeps-alpha` |
| 0294 | 0257 | `slc-genuine-local` |
| 0295 | 0258 | `control-win7-system-page` |
| 0296 | 0259 | `rundll32-shell32-entry-points` |
| 0297 | 0264 | `shell32-win7-applet-name` |
| 0298 | 0265 | `setupapi-bidi-localized` |
| 0299 | 0270 | `comctl32-win7-listview-double-buffer` |
| 0300 | 0294 | `win32u-shell32-win7-applet-position` |
| 0301 | 0296 | `setupapi-input-devices` |
| 0302 | 0298 | `dtpb-unhandled-parent` |
| 0303 | 0302 | `shell32-win7-control-rundll-fields` |
| 0304 | 0303 | `shell32-display-html-extensions` |
| 0305 | 0304 | `shell32-win7-open-control-panel` |
| 0306 | 0307 | `control-win7-name` |
| 0307 | 0318 | `kernelbase-win7-intl-cpl` |
| 0308 | 0295 | `ntdll-winsta-win7-switch-user` |
| 0309 | 0308 | `netapi32-win7-user-accounts` |
| 0310 | 0309 | `advapi32-win7-logon-user` |
| 0311 | 0310 | `ole32-win7-elevation-moniker` |
| 0312 | 0312 | `samlib-win7-account-provider` |
| 0313 | 0313 | `userenv-win7-delete-profile` |
| 0314 | 0314 | `winsta-win7-console-session` |
| 0315 | 0315 | `winbio-no-units` |
| 0316 | 0317 | `vaultcli-no-service` |

## AshesTom さんのフォークの統合（2026-10-21）

旧番号は、この統合の前（v0.14.0、7e14d50）の番号。新しいパッチは AshesTom さんのフォーク（AshesTom/win4wine の
09c7b93 と 0ca1242。そちらの 0127〜0141、0143、0144）から入れたもの。

| 現在 | 旧番号 | 名前 |
|---|---|---|
| 0001〜0015 | 同じ | （順は同じ） |
| 0016 | （AshesTom） | `user32-sys-colors-temp` |
| 0017 | （AshesTom） | `winmm-expand-sound-paths` |
| 0018 | （AshesTom） | `kernelbase-geo-friendly-name` |
| 0019〜0041 | 0016〜0038 | （順は同じ） |
| 0042 | （AshesTom） | `winex11-external-keep-shell-window-down` |
| 0043 | （AshesTom） | `win32u-external-xp-input-languages` |
| 0044〜0051 | 0039〜0046 | （順は同じ） |
| 0052 | （AshesTom） | `user32-external-xp-caption-animation` |
| 0053〜0063 | 0047〜0057 | （順は同じ） |
| 0064 | （AshesTom） | `win32u-external-xp-simulated-bold` |
| 0065〜0084 | 0058〜0077 | （順は同じ） |
| 0085 | （AshesTom） | `uxtheme-classic-metrics-exports` |
| 0086 | （AshesTom） | `uxtheme-display-properties-styles` |
| 0087 | （AshesTom） | `uxtheme-external-theme-refresh` |
| 0088〜0143 | 0078〜0133 | （順は同じ） |
| 0144 | （AshesTom） | `apphelp-advapi32-run-checks` |
| 0145 | （AshesTom） | `uxtheme-export-ordinals` |
| 0146 | （AshesTom） | `uxtheme-is-theme-active-by-policy` |
| 0147 | （AshesTom） | `uxtheme-external-caption-small-icons` |
| 0148 | （AshesTom） | `user32-external-xp-themed-controls-beside-comctl32` |
| 0149 | （AshesTom） | `ntdll-external-xp-comctl32-beside-exe` |
| 0150 | （AshesTom） | `user32-external-xp-plain-comctl32-classes` |

フォークの 0142（wineboot が StartUp の desktop.ini を開かない）は、同じことをする 0010 があるので入れていない。入力言語（0043）、
最小化・最大化のアニメーション（0052）、擬似太字（0064）は XP のセッションだけにした（フォークでは外部シェル全体）。
apphelp と uxtheme の関数の表、タイトルバー、comctl32 の切り替えに触れる 7 本（0144〜0150）は、Windows 7 のためのパッチの後の
「XP と ReactOS のシェルの細部」に置いた。どの段階でも、最後のツリーはフォークのパッチを末尾に当てたもの（移植用のリポジトリの
タグ ash-before-reorder）と同じ。

統合の後、0086 の DrawNCPreview（画面のプロパティの見本）の文字を、呼んだ themeui.dll の文字列（日本語版では日本語）にし、
Luna の見本のタイトルの文字をスタイルのタイトルの文字色（白）にした（フォークでは英語の固定の文字と、DC の黒い文字色）。
0086 では、クラス名なしの OpenThemeDataFromFile にスタイル全体の値を返し（クラシックから Windows XP スタイルに戻せなかった）、
XP のセッションでは Wine 自身の Light を一覧に出さないようにした。0087 は、新しいスタイルを後から読んだプロセスが自分の窓に
WM_THEMECHANGED をもう一度送る。0149 と 0150 は、システムのディレクトリのプログラム（メモ帳など）を XP の comctl32 の横とみなさない
（フォークでは system32 の Wine の comctl32.dll を見て、メモ帳の編集欄とステータス バーが作られなかった）。

## クイック起動の後の整理（2026-10-21）

旧番号は、この整理の前（quick-launch ブランチのマージ、ea3f56e）の番号。0001〜0045 は同じ番号のまま。

| 現在 | 旧番号 | 名前 |
|---|---|---|
| 0046 | 0132 | `win32u-external-other-process-placement` |
| 0047〜0126 | 0046〜0125 | （順は同じ） |
| 0127 | 0133 | `comdlg32-external-win7-item-dialog` |
| 0128〜0133 | 0126〜0131 | （順は同じ） |

0046 は XP・ReactOS・Windows 7 のどのシェルの「デスクトップの表示」も使う、外部シェルの窓の扱いなので、「ウィンドウの配置、
UI 状態、メニュー、WM_PRINT、壁紙」のまとまりの最後に置いた。0127 は Windows 7 のシェルのセッションだけで効く見た目なので、
「Windows 7 の見た目」の最後に置いた。どの段階でも、最後のツリーは並べ直しの前（移植用のリポジトリのタグ pre-tidy-ql）と同じ。
説明の中の番号（ほかのパッチを指すもの）も今の番号に直した（「Old patches:」の行は書いた時の番号のまま）。

## 英語版の Windows 7（2026-10-20）

旧番号は、この変更の前（v0.12.0）の番号。0001〜0009 は同じ番号のまま。

| 現在 | 旧番号 | 名前 |
|---|---|---|
| 0010 | （新規） | `wineboot-skip-protected-startup-items` |
| 0011 | （新規） | `ntdll-basic-information-zero-attributes` |
| 0012〜0109 | 0010〜0107 | （順は同じ） |
| 0110 | （新規） | `ntdll-external-win7-readonly-folders` |
| 0111〜0131 | 0108〜0128 | （順は同じ） |

0010 と 0011 は Windows の動作に合わせる一般の修正なので、「Wine 一般の修正」のまとまりの最後に置いた。0110 は Windows 7 の
シェルのセッションだけで効くファイルの属性の扱いなので、同じく拡張属性に残す 0109（旧 0107）の次に置いた。
説明の中の番号（ほかのパッチを指すもの）も今の番号に直した。0127・0129〜0131 の説明には、以前の付け替えから
古いままだった番号（Windows 7 の対応するパッチ）があったので、それも直した。

## 性能（2026-10-20）

旧番号は、この変更の前（見直しの後）の番号。0001〜0008 は同じ番号のまま。

| 現在 | 旧番号 | 名前 |
|---|---|---|
| 0009 | （新規） | `win32u-mouse-leave-over-other-windows` |
| 0010〜0128 | 0009〜0127 | （順は同じ） |

0009 は Windows の動作に合わせる一般の修正なので、「Wine 一般の修正」のまとまりの最後に置いた。

## 見直し（2026-10-17、v0.11.0 の後）

旧番号は v0.11.0 の番号。0001〜0074 は同じ番号のまま。

| 現在 | 旧番号 | 名前 |
|---|---|---|
| 0075 | （新規） | `win32u-external-stale-activation` |
| 0076〜0127 | 0075〜0126 | （順は同じ） |

0075 は Wayland のセッションで見つかった活性化の競合（遅れて届いた前面の知らせ）の修正なので、Wayland のセッションの
まとまりに置いた。wlroots に 0004 を加え、labwc の 0001 を直した（番号は変えていない）。

## タスクバーの設定（2026-10-17）

旧番号は、この変更の前（v0.9.0）の番号。0001〜0095 は同じ番号のまま（0024 は広げた）。

| 現在 | 旧番号 | 名前 |
|---|---|---|
| 0096 | （新規） | `win32u-broadcast-notify-strings` |
| 0097 | （新規） | `user32-dm-reposition` |
| 0098〜0126 | 0096〜0124 | （順は同じ） |

## polish の並べ直し（2026-10-16）

旧番号は、並べ直しの前の polish ブランチの番号。0001〜0033 と 0119〜0124 は同じ番号のまま。

| 現在 | 旧番号 | 名前 |
|---|---|---|
| 0034 | 0116 | `winex11-external-click-outside-capture` |
| 0035 | 0117 | `riched20-external-ime-composition` |
| 0036〜0052 | 0034〜0050 | （順は同じ） |
| 0053 | 0118 | `win32u-external-xp-bitmap-metrics` |
| 0054〜0118 | 0051〜0115 | （順は同じ） |

## 2026-10-16 の整理

番号の変わったものだけを載せる（0001〜0022、0024〜0028 は同じ番号のまま）。旧番号は、整理の前の `wine/patches/` の番号。

| 現在 | 旧番号 | 名前 |
|---|---|---|
| 0023 | 0023、0071 | `win32u-external-task-list-keys` |
| 0029 | 0029、0069 | `winex11-external-xim-spot` |
| 0030 | 0070 | `imm32-external-stale-ime-ui-window` |
| 0031 | 0067 | `win32u-external-expose-flush` |
| 0032 | 0073 | `win32u-external-window-snap` |
| 0033 | 0074 | `winex11-external-gc-flush` |
| 0034 | 0030 | `win32u-external-default-cascade` |
| 0035 | 0031 | `win32u-external-ui-state` |
| 0036 | 0032 | `win32u-external-xp-popup-menus` |
| 0037 | 0033 | `user32-external-print-children` |
| 0038 | 0034 | `user32-external-rebar-alignment` |
| 0039 | 0035 | `user32-external-stretched-wallpaper` |
| 0040 | 0068 | `win32u-external-no-selection-fade` |
| 0041 | 0036 | `win32u-external-mono-text-advance` |
| 0042 | 0037 | `user32-external-drawtext` |
| 0043 | 0038 | `win32u-external-halftone-clip-mapping` |
| 0044 | 0039 | `win32u-external-transparent-blt-mapping` |
| 0045 | 0040 | `user32-external-classic-caption-glyphs` |
| 0046 | 0041 | `user32-external-icon-premultiply` |
| 0047 | 0042 | `conhost-external-double-width-cells` |
| 0048 | 0043 | `win32u-external-unpainted-window-screen` |
| 0049 | 0044 | `win32u-external-xp-dpi` |
| 0050 | 0077 | `win32u-external-cleartype` |
| 0051 | 0045 | `user32-classic-button-ideal-size` |
| 0052 | 0046 | `comctl32-external-start-button` |
| 0053 | 0047 | `comctl32-external-themed-shell-controls` |
| 0054 | 0048 | `comctl32-external-label-offsets` |
| 0055 | 0049 | `uxtheme-external-window-frames` |
| 0056 | 0050 | `uxtheme-external-caption-region` |
| 0057 | 0051 | `uxtheme-external-partial-frame-repaint` |
| 0058 | 0052 | `uxtheme-external-caption-help-button` |
| 0059 | 0053 | `uxtheme-external-image-resize` |
| 0060 | 0054 | `uxtheme-external-premultiply` |
| 0061 | 0055 | `uxtheme-external-set-window-theme-change` |
| 0062 | 0056 | `uxtheme-external-font-profile` |
| 0063 | 0057 | `uxtheme-external-localized-theme-values` |
| 0064 | 0058 | `uxtheme-external-start-user-name-shadow` |
| 0065 | 0059 | `uxtheme-external-taskbar-background` |
| 0066 | 0060 | `uxtheme-external-clock` |
| 0067 | 0061 | `uxtheme-external-rebar-grippers` |
| 0068 | 0072 | `uxtheme-external-menu-bar-height` |
| 0069 | 0075 | `uxtheme-external-paint-speed` |
| 0070 | 0076 | `uxtheme-parent-background-origin` |
| 0071 | 0062 | `winex11-external-rootless-screen` |
| 0072 | 0063 | `explorer-external-folder-shell` |
| 0073 | 0064 | `uxtheme-negative-theme-margins` |
| 0074 | 0065 | `user32-external-switch-to-this-window` |
| 0075 | 0066 | `user32-external-reactos-dialog-resource-names` |
| 0076 | 0078 | `dlls-win7-shell-imports` |
| 0077 | 0080 | `dlls-win7-start-menu` |
| 0078 | 0084 | `apphelp-allow-perm-layer` |
| 0079 | 0088 | `dlls-win7-folder-window-modules` |
| 0080 | 0099 | `advapi32-saferiisexecutablefiletype` |
| 0081 | 0087 | `xmllite-utf16-input` |
| 0082 | 0113 | `xmllite-random-access` |
| 0083 | 0089 | `combase-surrogate-bitness` |
| 0084 | 0091 | `ntdll-mui-files` |
| 0085 | 0093 | `server-hkcu-software-shared` |
| 0086 | 0094 | `comdlg32-view-font-redraw` |
| 0087 | 0095 | `comdlg32-item-dialog-windows-browser` |
| 0088 | 0097 | `comdlg32-view-activate` |
| 0089 | 0096 | `shell32-other-shell-registrations` |
| 0090 | 0098 | `comctl32-foreign-imagelists` |
| 0091 | 0114 | `kernelbase-number-format-zero` |
| 0092 | 0115 | `windowscodecs-fant-scaling` |
| 0093 | 0079 | `uxtheme-msstyles-format-4` |
| 0094 | 0090 | `uxtheme-window-theme-attribute` |
| 0095 | 0100 | `uxtheme-drawthemeparentbackgroundex` |
| 0096 | 0101 | `uxtheme-padded-border-caption-buttons` |
| 0097 | 0102、0117 | `win32u-themed-menus` |
| 0098 | 0109 | `uxtheme-drawthemetextex-callback` |
| 0099 | 0111 | `uxtheme-min-part-size` |
| 0100 | 0081 | `server-external-win7-stored-dacl` |
| 0101 | 0082 | `uxtheme-external-win7-taskbar` |
| 0102 | 0083 | `dlls-external-win7-start-button` |
| 0103 | 0085 | `shell32-external-win7-notify-icon` |
| 0104 | 0086 | `dlls-external-win7-keys-folder-windows` |
| 0105 | 0092 | `ntdll-external-win7-comctl32` |
| 0106 | 0110 | `user32-external-dt-prefixonly` |
| 0107 | 0112 | `dlls-external-win7-open-folders` |
| 0108 | 0103 | `winex11-external-win7-shadow-rounding` |
| 0109 | 0104 | `comctl32-external-win7-control-details` |
| 0110 | 0105、0116、0118 | `comctl32-external-win7-listview` |
| 0111 | 0106 | `user32-external-win7-system-icons` |
| 0112 | 0107 | `user32-external-win7-message-boxes` |
| 0113 | 0108 | `win32u-external-win7-cleartype` |
| 0114 | 0119 | `win32u-external-win7-linked-fonts` |

## 段階 12（ReactOS のシェル、2026-10-12）

| 現在 | 変更 |
|---|---|
| 0035 | WallpaperStyle 6（合わせる）と 10（塗りつぶす、ReactOS の既定）も、ReactOS の PaintDesktop と同じ計算で描く。XP の 2（拡大）は今までどおり |
| 0047 | `WIN4WINE_SHELL=reactos` のとき（ReactOS のシェル）は、スタートボタンとダイアログの部品を Wine のテーマ付きの部品に差し替えない。ReactOS の explorer はマニフェストで自分の Common Controls 6 を使う |
| 0066 | 新規。ReactOS の user32 はダイアログの部品の番号の名前を「#番号」で渡し、ReactOS の Static はその形しか読まない。Wine は Windows と同じく 0xffff と番号で渡すので、msgina のシャットダウンとログオフのダイアログのバナーとアイコンが出なかった（0047 で ReactOS の部品を使うようにしてから） |
| 0065 | 新規。Wine の SwitchToThisWindow は窓を戻すだけで前面にしなかった。ReactOS のタスクバーはこれだけで切り替えるので、Wayland のセッション（labwc は _NET_WM_USER_TIME 0 の窓を有効にしない）で戻した窓が有効にならなかった。opt-in のとき SetForegroundWindow も呼ぶ |
| 0064 | 新規。msstyles の数値の読み取りが負の符号を区切りとして飛ばし、ReactOS のテーマの負の余白（Lautus のスタートボタンの -82）が正になって、スタートボタンが 200px ほどに広がっていた。余白だけを符号つきで読む（XP の Luna の負の値は余白ではなく、変わらない） |
| 0063 | 新規。ReactOS のシェルはコントロール パネルや検索を `explorer.exe` の起動で開き、Wine の explorer の窓が開いていた。`WIN4WINE_FOLDER_SHELL` があれば、`/desktop` 以外の起動をその exe に渡す |

## 段階 11（Wayland のセッション、2026-10-12）

| 現在 | 変更 |
|---|---|
| 0027 | rootless の X サーバー（Wayland のセッションの Xwayland）ではルートの窓を読めず（BadMatch）、Explorer が落ちていた。読めなければ、影を同じ濃さの透明度を持つ黒の 32bit の窓で描き、compositor に重ねさせる。X11 では今までどおり画面を読む |
| 0062 | 新規。Xwayland では画面の読み取り（ログオフ・終了の灰色の画面の下地）が黒になっていた。XWAYLAND の拡張がある X サーバーで root の読み取りが失敗したとき、表示中の最上位の窓の中身を下から順に重ねて作る |

labwc と wlroots のパッチは `wayland/patches/`（[../wayland.md](../wayland.md)）。

## 段階 10（DPI、2026-10-12）

| 現在 | 変更 |
|---|---|
| 0044 | 新規。外部シェルのとき、プロセスを system DPI aware にする（XP には DPI 仮想化が無く、どのアプリも LogPixels で描く。Wine はマニフェストの無いアプリを 96 DPI で描いて画像のまま拡大し、ぼけていた）。AppCompatFlags の指定は優先する。GetSystemMetrics(ForDpi) の SM_CXICON を常に 32、SM_CXSMICON をメニューのボタン幅−2 の偶数への切り下げ、SM_CXCURSOR を 144 DPI まで 32・それより上で 64 にする（実XPで 96〜216 DPI の8通りを測った。`tests/dpi-metrics.c`） |
| 0036 | 外部シェルのとき、ヒンティングで変わらない送り幅を、拡大した値を1回だけ丸めた値にする（FreeType は 26.6 に丸めてから画素に丸めるので、MS UI Gothic の 15px の A・E・V・Z が XP より 1px 広かった。`tests/char-widths-dpi.c`） |
| 0046 | Start ボタンの画像リストを ILD_DPISCALE で描き、理想寸法も DPI で拡大した大きさ（切り捨て）で数える（XP の 120 DPI で 31×25、144 DPI で 37×30） |
| 0049 | caption ボタンを SM_CYSIZE−4 の正方形にし、間隔と枠からの余白を DPI によらず 2px にする。題名を SPI_GETNONCLIENTMETRICS の caption の字体で描く（テーマの 10pt を 120 DPI で換算し直すと 17px で、XP の 16px より大きかった）。DrawThemeText の単一の影の矩形を、左上だけでなく全体で動かす（中央揃えの縦のずれが半分になり、120 DPI の caption で影が 1px 上に出ていた） |

段階 10 の後、0043 を広げた: 背景を写すとき、表示中のレイヤード窓（スタートメニューのフェードする項目、shell32 の SysFader）の
部分を、その下にある同じプロセスの窓の surface から描き直す（Windows の画面の読み取りはレイヤード窓を含まない）。

0045〜0061 は前の 0044〜0060 を後ろへずらしたもの（0046 と 0049 は上の変更を含む）。0044 は win32u の文字と画素のまとまり
（0043 の後）に入れた。移植用リポジトリでは段階 10 の前の状態をタグ `stage10-base` に残した。

## 段階 9（ログイン画面、2026-10-11）

| 現在 | 変更 |
|---|---|
| 0043 | 新規。外部シェルのとき、背景ブラシの無いトップレベルの窓を表示する時、X に map する前にその下の画面を窓の面に写す（実XPはその窓が描くまで下の画面が見え、その DC から読める）。まだ表示していないトップレベルの窓の DC は画面を読む（描画は空の可視領域で切られたまま）。XP の shell32 の「Windows のログオフ」は、ブラシの無い全画面の窓（DimmedWindowClass）を表示して、自分の DC から帯ごとに読んで灰色にする。Wine は新しい面が白（表示前の DC は黒）だったので、背景が白くなっていた |

0044〜0060 は前の 0043〜0059 を後ろへずらしたもの（内容は同じ）。0043 は win32u の文字と画素のまとまり（0042 の後）に入れた。
移植用リポジトリでは段階 9 の前の状態をタグ `stage9-base` に残した。

## 段階 8（後回しの候補、2026-10-11）

| 現在 | 変更 |
|---|---|
| 0032 | 外部シェルのとき、区切りの項目の状態に MFS_GRAYED を足す。実XPは MENU・MENUEX のリソース、AppendMenu、InsertMenuItem のどれで作った区切りも MFS_GRAYED（3）を返し、Wine は MENUEX と InsertMenuItem の区切りが 0 だった（`tests/menu-separator.c`） |
| 0037 | 外部シェルのとき、文字列の末尾の `&` を描かない。DT_EXPANDTABS のタブの後の `&` の下線を、その後の字の下に引く（Wine はタブの1字を数えず、次の字の下に引くか、引かなかった）（`tests/text-underline.c`） |
| 0041 | 新規。外部シェルのとき、32-bit のアイコンを乗算済みアルファにする丸めを XP と同じ切り捨て（色×α/255）にする（Wine は四捨五入）。Alt+Tab の切り替えウィンドウのフォルダのアイコンの 146 画素の差の原因（`tests/icon-alpha.c`）。uxtheme のテーマ画像の同じ規則（0052）と合わせた |

0042〜0059 は前の 0041〜0058 を後ろへずらしたもの（内容は同じ）。0041 は user32 の文字と画素のまとまり（0040 の後）に入れた。
移植用リポジトリでは段階 8 の前の状態をタグ `stage8-base` に残した。

## Windows キーと日本語のコンソール（2026-10-11）

| 現在 | 変更 |
|---|---|
| 0023 | 新規。外部シェルのとき、Ctrl+Esc と、ほかのキーを挟まずに押して離した Windows キーで、`RegisterShellHookWindow` のウィンドウ（0020 の属性）に `HSHELL_TASKMAN` を送る。キーを受けたプロセスが先に前面を渡す（XP の Explorer の SetForegroundWindow は、入力を受けていないと拒まれる）。Win+R などのホットキーでは開かない |
| 0041（段階 8 から 0042） | 新規。外部シェルのとき、DBCS のコードページのコンソールの窓では升目を半角の幅にし、2バイトの文字に2升（`COMMON_LVB_LEADING_BYTE` / `TRAILING_BYTE`）を使う。キーの無い文字（IME の確定）も入力に入れる |

0024〜0040 は前の 0023〜0039、0042〜0058 は前の 0040〜0056 を後ろへずらしたもの（内容は同じ）。並びは 0017 のときと同じく、
使う仕組みの近く（0023 は 0020 のシェルフックの登録と 0022 の後、0041 は文字のまとまりの最後）に入れた。

## 64-bit のアプリのタスクバーのアイコン（2026-10-11）

| 現在 | 変更 |
|---|---|
| 0022 | 別のプロセスのウィンドウのクラスのアイコンも返す。外部シェルのとき owner はクラスのアイコンを server に渡し（ウィンドウを作るときと `SetClassLongPtr` のとき、既存の `set_class_info`）、`GetClassLongPtr(GCLP_HICON、GCLP_HICONSM)` が他のプロセスにそれを返す。WoW64 の XP のタスクバーは 64-bit のプロセスの PEB を読めず、64-bit のアプリのボタンが既定のアイコンになっていた |

番号と並びは変えない。移植用リポジトリでは段階 7 の状態をタグ `stage7` に残した。

## 段階 7（WoW64、2026-10-10）

| 段階 7 | 変更 |
|---|---|
| 0017 | 新規。外部シェルの XP Explorer（`xp-explorer.exe`）のプロセスにだけ、自分が WOW64 で動いていると知らせない（`ProcessWow64Information` に 0 と答える）。XP の shlwapi と shell32 は WOW64 では別の処理に入り、スタートメニューの「プリンタと FAX」のアイコンが一般のフォルダになっていた |
| 0026 | 段階 6 の 0025（XP の影）。影の濃さを double で計算する。32bit のビルド（x87）と 64bit のビルド（SSE）で丸めが違い、壁紙の上の影の画素が1段階ずれていた |
| 0027 | 段階 6 の 0026（通知アイコン）。XP の形式の `cbSize` を構造体の大きさから求める。64bit のアプリでは `NOTIFYICONDATAW_V3_SIZE` が 976 になり、XP の 952 と合わなかった |

0018〜0056 は段階 6 の 0017〜0055 を1つずつ後ろへずらしたもの（内容は上の2本以外同じ）。並びと番号は利用者の判断
（外部シェルの基盤のまとまりの 0016 の後に入れた）。WoW64 のビルドでは、すべてのパッチが i386 と x86_64 の PE、x86_64 の
Unix ライブラリとしてビルドされる。

## 段階 6（日本語入力、2026-10-10）

| 段階 6 | 変更 |
|---|---|
| 0026 | 新規。外部シェルのとき、Shell_NotifyIconW が XP のタスクバーの受け取る形式（署名、メッセージ、XP の大きさの NOTIFYICONDATAW）で送る。Wine の形式は XP の Explorer が受け付けず、Wine のアプリのアイコンも通知領域に出なかった |
| 0027 | 新規。外部シェルのとき、XIC を作る前に指定された変換位置を覚えておき、XIC を作るときに渡す。各ウィンドウの最初の変換が左上に出ていた（upstream の挙動） |
| 0053 | 段階 5 の 0051。通知領域（TrayNotifyWnd）の子には TrayNotify の背景を描き、BgType が None のパーツを部分的に透明と答える（実XPと同じ）。通知領域のアイコンの背景が黒かった |

0028〜0055 は段階 5 の 0026〜0053 を2つずつ後ろへずらしたもの（内容は 0053 以外同じ）。並びと番号は利用者の判断
（「まとまりに合う位置に入れる」に従い、0018–0027 の末尾に入れた）。

## 10.0 → 11.0（段階 5、2026-10-10）

基にする Wine は 11.0（タグ `wine-11.0`、コミット db11d0fe）。11.0 の保守版（11.0.x）はまだ出ておらず、gitlab の
`stable` ブランチの先頭も 11.0 のリリースのコミットだった。

外した3本（upstream に同じ修正が入った）:

| 10.0 版 | 内容 | 11.0 の該当箇所 |
|---|---|---|
| 0001 | binutils 2.44 での遅延 import | `tools/winebuild/import.c` に同名の `output_import_section()` があり、遅延 import の表を同じく `.data$didat` / `.rdata$didat` に置く。`LdrResolveDelayLoadedAPI` の `id` も `INT_PTR` |
| 0009 | TransparentBlt の縮小 mode | `NtGdiTransparentBlt` が作業 DC に `COLORONCOLOR` を設定する（get_dc_ptr に失敗したときは中止する点だけ違う） |
| 0021 | 題名の変更の WinEvent | `default_window_proc` の WM_SETTEXT が、すべてのアプリで `EVENT_OBJECT_NAMECHANGE` を出す。残すと opt-in 時に二重に通知される |

加えた1本:

| 11.0 版 | 内容 |
|---|---|
| 0016 | 11.0 の wineboot は KnownDLLs と、それらが import する DLL を `\KnownDlls` に登録する。comctl32 も（comdlg32 や shell32 の import として）既知 DLL になり、常に system32 から読まれる。XP Explorer は SxS の activation context なしで動き、exe と同じ `C:\xp` の XP の v6 に頼っているので、XP の v5 を読んで、アイコンの文字の背景、スタートメニューの右列、タスクバーのボタン、フォルダウィンドウのメニューバーが崩れた。opt-in 時は comctl32.dll だけ `\KnownDlls` から取らない（実XPでは SxS のリダイレクトが KnownDlls より先に効く）。判断は利用者（2026-10-10） |

11.0 の構造に合わせて書き直した主なもの（番号は 11.0 版）:

| 11.0 版 | 10.0 版 | 変更 |
|---|---|---|
| 0013 | 0015 | `include/Makefile.in` の一覧の位置（11.0 で `wine/wgl_driver.h` が無くなった）。ntdll 用の判定（`RtlQueryEnvironmentVariable_U`）を加えた |
| 0021 | 0023 | 11.0 は user handle の表を session の共有メモリに置き、型と pid も表にある。サーバーの `alloc_user_handle` 要求の型は upstream が加えたのでパッチから外し、アイコンの画素の写しは表と並ぶ配列に持つ。win32u の `struct user_object` が無くなったので、`release_user_handle_ptr` は他プロセスのアイコンの写しの一覧で判定する。protocol の生成ファイルは `tools/make_requests` で作り直した |
| 0022 | 0024 | `_NET_ACTIVE_WINDOW` の処理（11.0 で追加）と並べた |
| 0023 | 0025 | 11.0 の `window_set_config` は最大化した managed のウィンドウの大きさを関数の先頭で戻す。その条件に opt-in を加えた |
| 0024 | 0026 | 11.0 の `get_window_attributes` は override-redirect を設定しない。背景の pixmap の扱いだけを移した |
| 0025 | 0027 | 影を消す判定を 11.0 の `window_set_config` の比較の後に置いた |
| 0027 | 0029 | `wine/win4wine.h` の include（10.0 版では 0021 が加えていた）を加えた |
| 0029 | 0031 | 11.0 の win32u の DefWindowProc が PRF_CHILDREN で子を印刷するようになった（Z 順の上から、親の clip なし、所有ウィンドウと非クライアント領域はなし）。user32 側の置き換えは引き続き必要。説明を直した |
| 0033 | 0035 | `wine/heap.h` が無くなったので `malloc` を使う |
| 0035 | 0037 | upstream の COLORONCOLOR（旧 0009）の上に重ねた |
| 0038〜0040 | 0040〜0042 | 11.0 で comctl32 が v5（`comctl32.dll`）と v6（`comctl32_v6.dll`）に分かれ、Button、ComboBox、Edit、ListBox、Static は v6 だけにある。変更を `dlls/comctl32_v6/` に移し、`Win4WineRegisterStartButton` と `Win4WineRegisterControl` は `comctl32_v6.spec` から出す。共有の `commctrl.c` と `comctl32.h` の部分は v6 の `#if` の中に置いた。`wine/build.sh` は `win4wine-controls.dll` を `comctl32_v6.dll` から作る |
| 0039 | 0041 | 11.0 の user32 の `init_class_name` は呼び出し側のバッファへ名前を写すようになった。そのまま使うと NULL へ書き込んで XP Explorer のウィンドウ作成が例外で止まった（「ファイル名を指定して実行」が開かない、タスクバーが崩れるなど）ので、`RtlInitUnicodeString` にした |
| 0044 | 0046 | 11.0 の user32 は ReleaseCapture などを win32u へ直接転送するので、`NtUserReleaseCapture`、`NtUserPostQuitMessage`、`NtUserGetWindowContextHelpId` を呼ぶ |

ほかのパッチは 11.0 にそのまま当たった（行の位置だけ変わった）。upstream が近くを変えた箇所（0008 の WM_NCRBUTTONDOWN、
0012 の user32.spec、0037 の user32 の Button など）は、パッチの変更がまだ必要なことを 11.0 のコードで確かめた。

## 対応表（現在の番号 → 段階 7 → 段階 6 → 段階 5 の 11.0 版 → 10.0 版 → 段階 2 より前）

| 現在 | 内容 | DLL | 段階 7 | 段階 6 | 段階 5 | 10.0 版 | 段階 2 より前 |
|---|---|---|---|---|---|---|---|
| 0001 | GetThemeSysColor の色番号の対応 | uxtheme | 0001 | 0001 | 0001 | 0002 | 0014 の metric.c |
| 0002 | GetThemeFont の NULL DC | uxtheme | 0002 | 0002 | 0002 | 0003 | 0015 |
| 0003 | テーマ適用時の system font の高さ | uxtheme | 0003 | 0003 | 0003 | 0004 | 0018 |
| 0004 | 字体属性の区切り | uxtheme | 0004 | 0004 | 0004 | 0005 | 0024 |
| 0005 | 個別に無効にしたスクロールバー矢印 | uxtheme | 0005 | 0005 | 0005 | 0006 | 0020 |
| 0006 | SetWindowTheme の空文字列 | uxtheme | 0006 | 0006 | 0006 | 0007 | 0043 |
| 0007 | 共有テーマ画像の排他（読み込みと転送） | uxtheme | 0007 | 0007 | 0007 | 0008 | 0076（opt-in をやめ、読み込みにも拡張） |
| 0008 | caption の右クリックの離した位置の判定 | win32u | 0008 | 0008 | 0008 | 0010 | 0047 |
| 0009 | SCM 準備完了イベント | services | 0009 | 0009 | 0009 | 0011 | 0005 |
| 0010 | ドッキングステーションなし | setupapi, cfgmgr32 | 0010 | 0010 | 0010 | 0012 | 0006 |
| 0011 | シャットダウン時の更新確認 | wuaueng | 0011 | 0011 | 0011 | 0013 | 0052 |
| 0012 | DestroyReasons | user32 | 0012 | 0012 | 0012 | 0014 | 0053 |
| 0013 | opt-in 判定のヘッダー | include | 0013 | 0013 | 0013 | 0015 | 新規 |
| 0014 | desktop manager がシェルの窓と endpoint を譲る | explorer | 0014 | 0014 | 0014 | 0016 | 0003, 0009 |
| 0015 | explorer.exe のモジュール名 | kernelbase | 0015 | 0015 | 0015 | 0017 | 0007 |
| 0016 | comctl32 を KnownDlls から取らない | ntdll | 0016 | 0016 | 0016 | 新規（段階 5） | — |
| 0017 | XP Explorer に WoW64 を知らせない | wow64 | 0017 | 新規（段階 7） | — | — | — |
| 0018 | セッション終了要求の記録 | user32 | 0018 | 0017 | 0017 | 0018 | 0054 |
| 0019 | X のウィンドウの Win32 識別子 | winex11 | 0019 | 0018 | 0018 | 0019 | 0001 |
| 0020 | シェルフックの登録 | user32 | 0020 | 0019 | 0019 | 0020 | 0002 |
| 0021 | 他プロセスのシステムメニュー | win32u | 0021 | 0020 | 0020 | 0022 | 0010 |
| 0022 | 他プロセスのウィンドウアイコン | server, win32u | 0022 | 0021 | 0021 | 0023 | 0025 |
| 0023 | Ctrl+Esc と Windows キー単独で XP のスタートメニュー（HSHELL_TASKMAN） | win32u | — | — | — | — | — |
| 0024 | 作業領域の追従 | winex11, win32u | 0023 | 0022 | 0022 | 0024 | 0039 |
| 0025 | 最大化の位置と大きさ | winex11 | 0024 | 0023 | 0023 | 0025 | 0041 |
| 0026 | 描かない popup の下の画面を残す | winex11 | 0025 | 0024 | 0024 | 0026 | 0042, 0055 |
| 0027 | XP の影 | winex11 | 0026 | 0025 | 0025 | 0027 | 0072 |
| 0028 | 通知アイコンを XP のタスクバーの形式で送る | shell32 | 0027 | 0026 | 新規（段階 6） | — | — |
| 0029 | XIC を作る前の変換位置 | winex11 | 0028 | 0027 | 新規（段階 6） | — | — |
| 0030 | CW_USEDEFAULT の重ね配置 | win32u | 0029 | 0028 | 0026 | 0028 | 0049 |
| 0031 | キーボードの UI 状態 | win32u | 0030 | 0029 | 0027 | 0029 | 0050 |
| 0032 | XP の popup メニュー | win32u | 0031 | 0030 | 0028 | 0030 | 0071 |
| 0033 | WM_PRINT の子・所有ウィンドウと clip | user32, win32u | 0032 | 0031 | 0029 | 0031 | 0012, 0017 |
| 0034 | ReBar の既定の配置 | user32 | 0033 | 0032 | 0030 | 0032 | 0011 |
| 0035 | 拡大表示の壁紙 | user32 | 0034 | 0033 | 0031 | 0033 | 0056 |
| 0036 | monochrome 文字の送り幅 | win32u | 0035 | 0034 | 0032 | 0034 | 0030 |
| 0037 | DrawText の縦中央、日本語の折り返し、アクセスキーの下線 | user32 | 0036 | 0035 | 0033 | 0035 | 0031, 0066 |
| 0038 | HALFTONE の部分描画 | win32u | 0037 | 0036 | 0034 | 0036 | 0036 |
| 0039 | TransparentBlt の拡大の画素対応 | win32u | 0038 | 0037 | 0035 | 0037 | 0064 |
| 0040 | クラシックの caption 記号 | user32 | 0039 | 0038 | 0036 | 0038 | 0048 |
| 0041 | アイコンの乗算済みアルファの丸め | user32 | — | — | — | — | — |
| 0042 | 日本語のコンソールの2升の文字と IME の確定文字 | conhost | — | — | — | — | — |
| 0043 | 描く前の窓に見える画面 | win32u | — | — | — | — | — |
| 0044 | 外部シェルの DPI（system DPI aware、XP のアイコンとカーソルの寸法） | win32u | — | — | — | — | — |
| 0045 | クラシックの押しボタンの理想寸法 | user32 | 0040 | 0039 | 0037 | 0039 | 0008 |
| 0046 | Start ボタン | user32, comctl32_v6 | 0041 | 0040 | 0038 | 0040 | 0013, 0033, 0037, 0044 |
| 0047 | テーマ付きコントロール（アドレスバーを含む） | user32, comctl32_v6 | 0042 | 0041 | 0039 | 0041 | 0060, 0068 |
| 0048 | チェックボックスとグループボックスの文字位置 | comctl32_v6 | 0043 | 0042 | 0040 | 0042 | 0069 |
| 0049 | Luna の枠（caption、ボタン、アイコン、題名の影） | uxtheme, user32, win32u | 0044 | 0043 | 0041 | 0043 | 0014（metric.c 以外）, 0022, 0027, 0028, 0032, 0034, 0062, 0065 |
| 0050 | caption の角の領域 | uxtheme | 0045 | 0044 | 0042 | 0044 | 0023, 0051 |
| 0051 | 枠の部分的な描き直し | uxtheme, user32 | 0046 | 0045 | 0043 | 0045 | 0074, 0075 |
| 0052 | caption のヘルプボタン | uxtheme, user32 | 0047 | 0046 | 0044 | 0046 | 0067 |
| 0053 | テーマ画像の拡大縮小と glyph の配置 | uxtheme | 0048 | 0047 | 0045 | 0047 | 0046, 0061, 0063 |
| 0054 | 乗算済みアルファの丸め | uxtheme | 0049 | 0048 | 0046 | 0048 | 0070 |
| 0055 | SetWindowTheme の変更番号 | uxtheme | 0050 | 0049 | 0047 | 0049 | 0059 |
| 0056 | 日本語 Luna の字体 profile | uxtheme | 0051 | 0050 | 0048 | 0050 | 0026, 0035, 0040, 0057 の font-profile.c |
| 0057 | localized msstyles の文字列テーブル | uxtheme | 0052 | 0051 | 0049 | 0051 | 0058 |
| 0058 | Start のユーザー名の連続影 | uxtheme | 0053 | 0052 | 0050 | 0052 | 0057 の draw.c |
| 0059 | タスクバーと通知領域の子の背景 | uxtheme | 0054 | 0053 | 0051 | 0053 | 0016 |
| 0060 | 時計 | uxtheme | 0055 | 0054 | 0052 | 0054 | 0019 |
| 0061 | タスクバーの ReBar のグリップと末尾 | uxtheme | 0056 | 0055 | 0053 | 0055 | 0021, 0029, 0038 |

## 対応表（段階 2 より前 → 10.0 版）

| 旧 | 新 | 旧 | 新 | 旧 | 新 | 旧 | 新 |
|---|---|---|---|---|---|---|---|
| 0001 | 0019 | 0020 | 0006 | 0039 | 0024 | 0058 | 0051 |
| 0002 | 0020 | 0021 | 0055 | 0040 | 0050 | 0059 | 0049 |
| 0003 | 0016 | 0022 | 0043 | 0041 | 0025 | 0060 | 0041 |
| 0004 | 0001 | 0023 | 0044 | 0042 | 0026 | 0061 | 0047 |
| 0005 | 0011 | 0024 | 0005 | 0043 | 0007 | 0062 | 0043 |
| 0006 | 0012 | 0025 | 0023 | 0044 | 0040 | 0063 | 0047 |
| 0007 | 0017 | 0026 | 0050 | 0045 | 0009 | 0064 | 0037 |
| 0008 | 0039 | 0027 | 0043 | 0046 | 0047 | 0065 | 0043 |
| 0009 | 0016 | 0028 | 0043 | 0047 | 0010 | 0066 | 0035 |
| 0010 | 0022 | 0029 | 0055 | 0048 | 0038 | 0067 | 0046 |
| 0011 | 0032 | 0030 | 0034 | 0049 | 0028 | 0068 | 0041 |
| 0012 | 0031 | 0031 | 0035 | 0050 | 0029 | 0069 | 0042 |
| 0013 | 0040 | 0032 | 0043 | 0051 | 0044 | 0070 | 0048 |
| 0014 | 0043（metric.c は 0002） | 0033 | 0040 | 0052 | 0013 | 0071 | 0030 |
| 0015 | 0003 | 0034 | 0043 | 0053 | 0014 | 0072 | 0027 |
| 0016 | 0053 | 0035 | 0050 | 0054 | 0018 | 0073 | 0021 |
| 0017 | 0031 | 0036 | 0036 | 0055 | 0026 | 0074 | 0045 |
| 0018 | 0004 | 0037 | 0040 | 0056 | 0033 | 0075 | 0045 |
| 0019 | 0054 | 0038 | 0055 | 0057 | 0050, 0052 | 0076 | 0008 |

## 段階 3・4 での変更（2026-10-10、番号は 10.0 版）

| 番号 | 変更 |
|---|---|
| 0015 | `include/Makefile.in` の一覧に `wine/win4wine.h` を加えた。無いと未改変のソースからの configure が失敗する |
| 0035 | アクセスキーの下線を XP と同じ長さ（文字の送り幅いっぱい）にした（`tests/text-underline.c`） |

デスクトップの右クリックメニューの区切り線（段階 3）はパッチではなく registry profile 23（`prefix/registry.py`）で直した。
- 2026-10-16 の polish ブランチで、全パッチを見直して重複を除いた。番号と本数は変えていない。各パッチにあった `WIN4WINE_SHELL` の読み取り（約 20 か所、win7 の判定に外部シェルの確認の有無や大文字小文字の扱いの違いがあった）を 0013 の `win4wine_shell()` にまとめ、Windows 7 と XP のフォーカス枠（0109・0123）、メッセージ ボックスの配置の共通部分（0112・0123）、通知領域のアイコンの送り方（0028・0103）、HALFTONE の標本の計算（0043）、DefWindowProcA/W の外部シェルの後処理（0055・0057・0058）をそれぞれ一つにした。ほかに、使っていない引数や別名の関数、ずれていた関数の説明のコメントを直し、0084 のコンパイルの警告を消した。動作は変えていない（XP・ReactOS のシーンと XP の実機との比較で確認）。
- 同じ日に、Windows 2000 の「ネットワークとダイヤルアップ接続」のために、0270（アダプタのデバイス）と 0280（XP の形の
  接続の情報）を Windows 2000 のセッションにも広げ、接続の名前（0363）、Windows 2000 の「状態」の ioctl（0364）、
  netcfgx のクラス インストーラ（0365）を「Windows 2000 のシェル」の最後に加えた。365 本。
- 同じ日に、ランレングス圧縮のビットマップの `LR_LOADTRANSPARENT`（0366）を「Windows 2000 のシェル」の最後に加えた。366 本。
- 同じ日に、マウスとキーボードの「ハードウェア」タブのデバイス（0318）を Windows 2000 のセッションにも広げた。本数は変わらない。
- 同じ日に、winmm の既定のデバイスの問い合わせ（0367）を「Windows 2000 のシェル」の最後に加えた。367 本。
- 同じ日に、0280 に Windows 2000 のシンクへの `NETCON_PROPERTIES` の形を加えた（本数は変わらない）。
- 同じ日に、urlmon のゾーンの名前（0368）を「Windows 2000 のシェル」の最後に加えた。368 本。
- 同じ日に、リスト ボックスの WM_SETFONT（0369）を「Windows 2000 のシェル」の最後に加えた。369 本。
- 同じ日に、単一バッファの OpenGL の表示（0370）を「Windows 2000 のシェル」の最後に加えた。370 本。
- 同じ日に、PR #14 の通知領域のイメージ リストの色深度（0371）を「Windows 2000 のシェル」の最後に加えた。371 本。
- 同じ日に、サイズ変更の四角形とタスク バーのドラッグ（0372）を「Windows 2000 のシェル」の最後に加えた。372 本。
- 同じ日に、デスクトップの模様（0373）を「Windows 2000 のシェル」の最後に加えた。373 本。
- 同じ日に、メニュー バーの配置（0374）とグラデーションの刻み（0375）を「Windows 2000 のシェル」の最後に加えた。375 本。
- 同じ日に、アイコンの画像の選び方（0376）と縮小（0377）を「Windows 2000 のシェル」の最後に加えた。377 本。
- 同じ日に、タイトル バーのグラデーションの端（0378）を「Windows 2000 のシェル」の最後に加えた。378 本。
- 同じ日に、0063（埋め込みビットマップの文字の黒い部分）を Windows 2000 のセッションにも広げた。
- 同じ日に、PR #14 の外字（EUDC）の 3 本（0379〜0381。EnableEUDC、文字の置き換え、保存の後の読み直し）を「Windows 2000 のシェル」の
  最後に加えた。全シェルの外字エディタのため。381 本。
- 同じ日に、0333 と 0343（ポインターの配色のファイルと、起動中のプログラムへの反映）を XP と ReactOS のシェルにも広げた。
- 同じ日に、0340（ほかのプロセスの SetSysColors を読み直す）を XP と ReactOS のシェルにも広げた。

## 2026-12-22 の整理

末尾に溜まっていた 0399〜0408 を合うまとまりに移し、0409（最大化した窓をそのモニターの端で切る）を加えた。409 本。
並べ替えた後のソースは、コメントの中のパッチの番号のほかは前と同じ。

| 前の番号 | 今の番号 | まとまり |
|---|---|---|
| 0001〜0227 | 同じ | |
| 0402〜0407 | 0228〜0233 | Wine 一般の修正（その 2） |
| 0228〜0247 | 0234〜0253 | 外部シェルの窓、ゴースト、画面のロック、環境変数 |
| 0401 | 0254 | 同上 |
| 0248〜0398 | 0255〜0405 | （順は同じ） |
| 0399、0400 | 0406、0407 | 複数モニター |
| 0408 | 0408 | 同上 |

## 2026-12-25 の整理

末尾に溜まっていた 0410〜0484 をまとまりに移し、前のパッチを直していただけの 10 本を元のパッチに入れた。0482 は、昇格のモニカーの部分だけを
今の 0402 に移した。484 → 474 本。「フォルダーを開く速さ」「描画と窓の動き、ログインの速さ」は、レジストリとフォルダー、描画、窓の動き、ログインと起動の 4 つに分け直した。
並べ替えた後のソースは、コメントの中のパッチの番号（前の付け直しから漏れていた 5 か所を含む）のほかは前と同じ。

| 前の番号 | 今の番号 | |
|---|---|---|
| 0001〜0233 | 同じ | |
| 0234〜0254 | 0236〜0256 | |
| 0255〜0264 | 0260〜0269 | |
| 0265〜0291 | 0274〜0300 | |
| 0292〜0336 | 0302〜0346 | |
| 0337〜0384 | 0348〜0395 | |
| 0385〜0410 | 0399〜0424 | |
| 0411〜0412 | 0435〜0436 | |
| 0413 | 0425 | |
| 0414 | 0438 | |
| 0415 | 0270 | |
| 0416 | 0427 | |
| 0417 | 0431 | |
| 0418〜0426 | 0464〜0472 | |
| 0427 | 0449 | |
| 0428 | 0436 | まとめた |
| 0429〜0430 | 0450〜0451 | |
| 0431 | 0443 | |
| 0432 | 0446 | |
| 0433 | 0439 | |
| 0434 | 0442 | |
| 0435 | 0452 | |
| 0436〜0437 | 0454〜0455 | |
| 0438 | 0432 | |
| 0439 | 0456 | |
| 0440 | 0434 | |
| 0441 | 0433 | |
| 0442 | 0271 | |
| 0443 | 0460 | |
| 0444 | 0457 | |
| 0445 | 0429 | |
| 0446 | 0461 | |
| 0447 | 0463 | |
| 0448 | 0301 | |
| 0449 | 0444 | |
| 0450 | 0176 | まとめた |
| 0451 | 0428 | |
| 0452 | 0102 | まとめた |
| 0453 | 0114 | まとめた |
| 0454 | 0189 | まとめた |
| 0455 | 0430 | |
| 0456 | 0272 | |
| 0457 | 0426 | |
| 0458 | 0445 | |
| 0459 | 0235 | |
| 0460 | 0462 | |
| 0461 | 0440 | |
| 0462 | 0436 | まとめた |
| 0463 | 0437 | |
| 0464 | 0447 | |
| 0465 | 0441 | |
| 0466 | 0448 | |
| 0467 | 0242 | まとめた |
| 0468〜0469 | 0473〜0474 | |
| 0470〜0471 | 0458〜0459 | |
| 0472 | 0453 | |
| 0473 | 0347 | |
| 0474 | 0453 | まとめた |
| 0475 | 0257 | |
| 0476 | 0273 | |
| 0477 | 0258 | |
| 0478〜0479 | 0396〜0397 | |
| 0480 | 0094 | まとめた |
| 0481 | 0259 | |
| 0482 | 0398 | |
| 0483 | 0367 | まとめた |
| 0484 | 0234 | |

## 番号をやめ、フォルダーに分けた（2026-12-27）

パッチが 493 本になり、番号が文書、コードのコメント、ほかのパッチの説明、フォークに広がって、足すたびの振り直しが重くなったので、
番号をここで終わりにした。ファイル名から番号を外して名前を識別子にし（番号を外しても重なる名前は無かった）、分野ごとの 19 個のフォルダーに分けた。
当てる順番は `wine/patches/series` だけが持ち、新しいパッチはその末尾に足す。パッチの中身は変えていない（ほかのパッチを指す番号を名前に直した説明と、
コメント 13 行を除く）。できる Wine のソースは、そのコメントのほかは前と同じ。

2026-12-25 の整理の後に足した 0475〜0493 を含む、最後の番号との対応表:

| 最後の番号 | フォルダー | 名前 |
|---|---|---|
| 0001 | `wine-fixes` | `uxtheme-theme-sys-color-index` |
| 0002 | `wine-fixes` | `uxtheme-optional-font-dc` |
| 0003 | `wine-fixes` | `uxtheme-applied-system-font-size` |
| 0004 | `wine-fixes` | `uxtheme-font-attribute-tokens` |
| 0005 | `wine-fixes` | `uxtheme-disabled-scrollbar-arrows` |
| 0006 | `wine-fixes` | `uxtheme-empty-window-theme` |
| 0007 | `wine-fixes` | `uxtheme-shared-theme-images` |
| 0008 | `wine-fixes` | `win32u-nc-right-click-hit-test` |
| 0009 | `wine-fixes` | `win32u-mouse-leave-over-other-windows` |
| 0010 | `wine-fixes` | `wineboot-skip-protected-startup-items` |
| 0011 | `wine-fixes` | `ntdll-basic-information-zero-attributes` |
| 0012 | `shell-base` | `services-xp-scm-readiness` |
| 0013 | `shell-base` | `setupapi-no-dock-station` |
| 0014 | `shell-base` | `wuaueng-shutdown-update-check` |
| 0015 | `shell-base` | `user32-destroy-reasons` |
| 0016 | `shell-base` | `user32-sys-colors-temp` |
| 0017 | `shell-base` | `winmm-expand-sound-paths` |
| 0018 | `shell-base` | `kernelbase-geo-friendly-name` |
| 0019 | `shell-base` | `include-external-shell-check` |
| 0020 | `shell-base` | `explorer-external-shell` |
| 0021 | `shell-base` | `kernelbase-xp-shell-module-alias` |
| 0022 | `shell-base` | `ntdll-external-comctl32-search` |
| 0023 | `shell-base` | `wow64-external-xp-shell-native` |
| 0024 | `shell-base` | `user32-external-session-request` |
| 0025 | `display` | `winex11-export-window-identity` |
| 0026 | `display` | `user32-shell-hook-subscriptions` |
| 0027 | `display` | `win32u-external-system-menu` |
| 0028 | `display` | `win32u-external-foreign-icons` |
| 0029 | `display` | `win32u-external-task-list-keys` |
| 0030 | `display` | `winex11-external-workarea-refresh` |
| 0031 | `display` | `winex11-external-owner-maximize` |
| 0032 | `display` | `winex11-external-popup-underlay` |
| 0033 | `display` | `winex11-external-drop-shadow` |
| 0034 | `display` | `shell32-external-notify-icon` |
| 0035 | `display` | `winex11-external-xim-spot` |
| 0036 | `display` | `imm32-external-stale-ime-ui-window` |
| 0037 | `display` | `win32u-external-expose-flush` |
| 0038 | `display` | `win32u-external-window-snap` |
| 0039 | `display` | `winex11-external-gc-flush` |
| 0040 | `display` | `winex11-external-click-outside-capture` |
| 0041 | `display` | `riched20-external-ime-composition` |
| 0042 | `display` | `winex11-external-keep-shell-window-down` |
| 0043 | `display` | `win32u-external-input-languages` |
| 0044 | `window` | `win32u-external-default-cascade` |
| 0045 | `window` | `win32u-external-ui-state` |
| 0046 | `window` | `win32u-external-xp-popup-menus` |
| 0047 | `window` | `user32-external-print-children` |
| 0048 | `window` | `user32-external-rebar-alignment` |
| 0049 | `window` | `user32-external-stretched-wallpaper` |
| 0050 | `window` | `win32u-external-no-selection-fade` |
| 0051 | `window` | `win32u-external-other-process-placement` |
| 0052 | `window` | `user32-external-xp-caption-animation` |
| 0053 | `text-gdi` | `win32u-external-mono-text-advance` |
| 0054 | `text-gdi` | `user32-external-drawtext` |
| 0055 | `text-gdi` | `win32u-external-halftone-clip-mapping` |
| 0056 | `text-gdi` | `win32u-external-transparent-blt-mapping` |
| 0057 | `text-gdi` | `user32-external-classic-caption-glyphs` |
| 0058 | `text-gdi` | `user32-external-icon-premultiply` |
| 0059 | `text-gdi` | `conhost-external-double-width-cells` |
| 0060 | `text-gdi` | `win32u-external-unpainted-window-screen` |
| 0061 | `text-gdi` | `win32u-external-xp-dpi` |
| 0062 | `text-gdi` | `win32u-external-cleartype` |
| 0063 | `text-gdi` | `win32u-external-xp-bitmap-metrics` |
| 0064 | `text-gdi` | `win32u-external-xp-simulated-bold` |
| 0065 | `controls` | `user32-classic-button-ideal-size` |
| 0066 | `controls` | `comctl32-external-start-button` |
| 0067 | `controls` | `comctl32-external-themed-shell-controls` |
| 0068 | `controls` | `comctl32-external-label-offsets` |
| 0069 | `theme` | `uxtheme-external-window-frames` |
| 0070 | `theme` | `uxtheme-external-caption-region` |
| 0071 | `theme` | `uxtheme-external-partial-frame-repaint` |
| 0072 | `theme` | `uxtheme-external-caption-help-button` |
| 0073 | `theme` | `uxtheme-external-image-resize` |
| 0074 | `theme` | `uxtheme-external-premultiply` |
| 0075 | `theme` | `uxtheme-external-set-window-theme-change` |
| 0076 | `theme` | `uxtheme-external-font-profile` |
| 0077 | `theme` | `uxtheme-external-localized-theme-values` |
| 0078 | `theme` | `uxtheme-external-start-user-name-shadow` |
| 0079 | `theme` | `uxtheme-external-taskbar-background` |
| 0080 | `theme` | `uxtheme-external-clock` |
| 0081 | `theme` | `uxtheme-external-rebar-grippers` |
| 0082 | `theme` | `uxtheme-external-menu-bar-height` |
| 0083 | `theme` | `uxtheme-external-paint-speed` |
| 0084 | `theme` | `uxtheme-parent-background-origin` |
| 0085 | `theme` | `uxtheme-classic-metrics-exports` |
| 0086 | `theme` | `uxtheme-display-properties-styles` |
| 0087 | `theme` | `uxtheme-external-theme-refresh` |
| 0088 | `display` | `winex11-external-rootless-screen` |
| 0089 | `display` | `win32u-external-stale-activation` |
| 0090 | `xp-reactos` | `explorer-external-folder-shell` |
| 0091 | `xp-reactos` | `uxtheme-negative-theme-margins` |
| 0092 | `xp-reactos` | `user32-external-switch-to-this-window` |
| 0093 | `xp-reactos` | `user32-external-reactos-dialog-resource-names` |
| 0094 | `win7-shell` | `dlls-win7-shell-imports` |
| 0095 | `win7-shell` | `dlls-win7-start-menu` |
| 0096 | `win7-shell` | `apphelp-allow-perm-layer` |
| 0097 | `win7-shell` | `dlls-win7-folder-window-modules` |
| 0098 | `win7-shell` | `advapi32-saferiisexecutablefiletype` |
| 0099 | `win7-shell` | `xmllite-utf16-input` |
| 0100 | `win7-shell` | `xmllite-random-access` |
| 0101 | `win7-shell` | `combase-surrogate-bitness` |
| 0102 | `win7-shell` | `ntdll-mui-files` |
| 0103 | `win7-shell` | `server-hkcu-software-shared` |
| 0104 | `win7-shell` | `comdlg32-view-font-redraw` |
| 0105 | `win7-shell` | `comdlg32-item-dialog-windows-browser` |
| 0106 | `win7-shell` | `comdlg32-view-activate` |
| 0107 | `win7-shell` | `shell32-other-shell-registrations` |
| 0108 | `win7-shell` | `comctl32-foreign-imagelists` |
| 0109 | `win7-shell` | `kernelbase-number-format-zero` |
| 0110 | `win7-shell` | `windowscodecs-fant-scaling` |
| 0111 | `win7-shell` | `win32u-broadcast-notify-strings` |
| 0112 | `win7-shell` | `user32-dm-reposition` |
| 0113 | `win7-shell` | `dlls-win7-magnifier` |
| 0114 | `theme` | `uxtheme-msstyles-format-4` |
| 0115 | `theme` | `uxtheme-window-theme-attribute` |
| 0116 | `theme` | `uxtheme-drawthemeparentbackgroundex` |
| 0117 | `theme` | `uxtheme-padded-border-caption-buttons` |
| 0118 | `theme` | `win32u-themed-menus` |
| 0119 | `theme` | `uxtheme-drawthemetextex-callback` |
| 0120 | `theme` | `uxtheme-min-part-size` |
| 0121 | `win7-shell` | `server-external-stored-dacl` |
| 0122 | `win7-shell` | `ntdll-external-win7-readonly-folders` |
| 0123 | `win7-shell` | `uxtheme-external-win7-taskbar` |
| 0124 | `win7-shell` | `dlls-external-win7-start-button` |
| 0125 | `win7-shell` | `shell32-external-win7-notify-icon` |
| 0126 | `win7-shell` | `dlls-external-win7-keys-folder-windows` |
| 0127 | `win7-shell` | `ntdll-external-win7-comctl32` |
| 0128 | `win7-shell` | `user32-external-dt-prefixonly` |
| 0129 | `win7-shell` | `dlls-external-win7-open-folders` |
| 0130 | `win7-shell` | `winex11-external-win7-shadow-rounding` |
| 0131 | `win7-shell` | `comctl32-external-win7-control-details` |
| 0132 | `win7-shell` | `comctl32-external-win7-listview` |
| 0133 | `win7-shell` | `user32-external-win7-system-icons` |
| 0134 | `win7-shell` | `user32-external-win7-message-boxes` |
| 0135 | `win7-shell` | `win32u-external-win7-cleartype` |
| 0136 | `win7-shell` | `win32u-external-win7-linked-fonts` |
| 0137 | `win7-shell` | `riched20-external-win7-gdi-layout` |
| 0138 | `win7-shell` | `comdlg32-external-win7-item-dialog` |
| 0139 | `win7-shell` | `user32-win7-single-line-line-feed` |
| 0140 | `win7-shell` | `win32u-comctl32-win7-classic-start-button` |
| 0141 | `win7-shell` | `win32u-win7-marlett-mono` |
| 0142 | `win7-shell` | `comctl32-win7-classic-buttons` |
| 0143 | `xp-reactos` | `win32u-external-xp-menu-bar` |
| 0144 | `xp-reactos` | `comctl32-external-xp-control-details` |
| 0145 | `xp-reactos` | `uxtheme-external-xp-details` |
| 0146 | `xp-reactos` | `user32-external-xp-system-icons` |
| 0147 | `xp-reactos` | `user32-external-xp-message-boxes` |
| 0148 | `xp-reactos` | `ntdll-external-reactos-comctl32` |
| 0149 | `xp-reactos` | `apphelp-advapi32-run-checks` |
| 0150 | `xp-reactos` | `uxtheme-export-ordinals` |
| 0151 | `xp-reactos` | `uxtheme-is-theme-active-by-policy` |
| 0152 | `xp-reactos` | `uxtheme-external-caption-small-icons` |
| 0153 | `xp-reactos` | `user32-external-xp-themed-controls-beside-comctl32` |
| 0154 | `xp-reactos` | `ntdll-external-xp-comctl32-beside-exe` |
| 0155 | `xp-reactos` | `user32-external-xp-plain-comctl32-classes` |
| 0156 | `xp-reactos` | `user32-two-size-icons-own-images` |
| 0157 | `xp-reactos` | `wineboot-external-quote-run` |
| 0158 | `xp-reactos` | `ntdll-external-xp-readonly-folders` |
| 0159 | `wine-fixes` | `ntdll-unix-process-handles` |
| 0160 | `wine-fixes` | `dlls-window-property-cache` |
| 0161 | `wine-fixes` | `opengl32-batch-immediate-mode` |
| 0162 | `wine-fixes` | `ole32-clipboard-window-thread-exit` |
| 0163 | `wine-fixes` | `gdi32-uniscribe-script-cache-race` |
| 0164 | `wine-fixes` | `server-release-clip-on-thread-exit` |
| 0165 | `wine-fixes` | `shcore-reg-set-path-size` |
| 0166 | `wine-fixes` | `msi-component-from-descriptor` |
| 0167 | `wine-fixes` | `combase-surrogate-needs-appid` |
| 0168 | `wine-fixes` | `combase-32-bit-surrogate-from-64-bit` |
| 0169 | `wine-fixes` | `win32u-menu-start-end-events` |
| 0170 | `wine-fixes` | `ntdll-query-information-by-name` |
| 0171 | `wine-fixes` | `ntdll-run-encoding` |
| 0172 | `wine-fixes` | `shcore-isos-editions` |
| 0173 | `wine-fixes` | `uxtheme-theme-sys-metrics-of-handle` |
| 0174 | `wine-fixes` | `gdi32-bidi-format-controls` |
| 0175 | `wine-fixes` | `comctl32-taskdialog-resource-title` |
| 0176 | `wine-fixes` | `comctl32-listview-tile-view` |
| 0177 | `wine-fixes` | `comctl32-vertical-trackbar-channel` |
| 0178 | `wine-fixes` | `comctl32-propsheet-lastchanceapply` |
| 0179 | `wine-fixes` | `comctl32-propsheet-fusion-context` |
| 0180 | `wine-fixes` | `comctl32-propsheet-frame-own-context` |
| 0181 | `wine-fixes` | `user32-align-rects` |
| 0182 | `wine-fixes` | `user32-set-display-config` |
| 0183 | `wine-fixes` | `ntdll-rtl-registry-user` |
| 0184 | `wine-fixes` | `combase-hbitmap-inproc-unmarshal` |
| 0185 | `wine-fixes` | `wow64win-set-window-long-ptr` |
| 0186 | `wine-fixes` | `gdi32-uniscribe-fallback-baseline` |
| 0187 | `wine-fixes` | `dwmapi-composition-capable` |
| 0188 | `wine-fixes` | `shlwapi-property-bag` |
| 0189 | `wine-fixes` | `uxtheme-enum-theme-properties` |
| 0190 | `wine-fixes` | `oleaut32-expand-typelib-path` |
| 0191 | `wine-fixes` | `user32-mui-icons` |
| 0192 | `wine-fixes` | `win32u-font-file-info` |
| 0193 | `wine-fixes` | `comctl32-treeview-checkbox-notify` |
| 0194 | `wine-fixes` | `ntdll-gsbase-restored` |
| 0195 | `wine-fixes` | `comctl32-wizard-proptitle` |
| 0196 | `wine-fixes` | `riched20-empty-face-name` |
| 0197 | `wine-fixes` | `msxml3-load-dispatch` |
| 0198 | `wine-fixes` | `msxml3-dtd-default-attributes` |
| 0199 | `wine-fixes` | `comctl32-wizard-watermark-repaint` |
| 0200 | `wine-fixes` | `urlmon-unc-intranet` |
| 0201 | `wine-fixes` | `combase-rpcss-cross-process-calls-one-surrogate` |
| 0202 | `wine-fixes` | `comctl32-listview-early-positions` |
| 0203 | `wine-fixes` | `user32-wallpaper-pictures` |
| 0204 | `wine-fixes` | `uxtheme-v4-documentation` |
| 0205 | `wine-fixes` | `kernelbase-indirect-string-environment` |
| 0206 | `wine-fixes` | `win32u-screen-saver-secure` |
| 0207 | `wine-fixes` | `user32-ordinal-2000` |
| 0208 | `wine-fixes` | `user32-expand-icon-file-names` |
| 0209 | `wine-fixes` | `setupapi-addreg-view-flags` |
| 0210 | `wine-fixes` | `win32u-enumerate-linked-charsets` |
| 0211 | `wine-fixes` | `user32-loadtransparent-rle` |
| 0212 | `wine-fixes` | `urlmon-shell-zone-names` |
| 0213 | `wine-fixes` | `user32-listbox-setfont-integral-height` |
| 0214 | `wine-fixes` | `opengl32-single-buffered-front-present` |
| 0215 | `wine-fixes` | `win32u-sizing-from-pointer` |
| 0216 | `wine-fixes` | `win32u-gradient-fixed-step` |
| 0217 | `wine-fixes` | `user32-icon-color-count` |
| 0218 | `wine-fixes` | `user32-icon-shrink-average` |
| 0219 | `wine-fixes` | `win32u-caption-gradient-edges` |
| 0220 | `wine-fixes` | `gdi32-eudc` |
| 0221 | `wine-fixes` | `win32u-eudc-glyph-substitution` |
| 0222 | `wine-fixes` | `comctl32-treeview-width-after-custom-draw` |
| 0223 | `wine-fixes` | `win32u-drawcaptiontemp-pushed-dither` |
| 0224 | `wine-fixes` | `kernelbase-compare-string-stop-on-null` |
| 0225 | `wine-fixes` | `win32u-scroll-corner-size-grip` |
| 0226 | `wine-fixes` | `server-hook-counts-removed-hooks` |
| 0227 | `wine-fixes` | `user32-themed-caption-button-widths` |
| 0228 | `wine-fixes` | `comdlg32-item-dialog-default-title` |
| 0229 | `wine-fixes` | `oleacc-std-accessible-proxy` |
| 0230 | `wine-fixes` | `browseui-autocomplete-class` |
| 0231 | `wine-fixes` | `ntdll-query-registry-table-end` |
| 0232 | `wine-fixes` | `win32u-registry-link-reopen` |
| 0233 | `wine-fixes` | `winex11-unplugged-primary` |
| 0234 | `wine-fixes` | `kernelbase-replacefile-keep-attributes` |
| 0235 | `wine-fixes` | `server-keep-window-dpi` |
| 0236 | `shell-base` | `win32u-external-hold-unpainted-surface` |
| 0237 | `shell-base` | `win32u-external-shell-wallpaper-change` |
| 0238 | `shell-base` | `user32-external-xp-shell-icon-file` |
| 0239 | `shell-base` | `user32-hung-windows` |
| 0240 | `shell-base` | `winex11-external-screen-saver-setting` |
| 0241 | `shell-base` | `user32-lock-work-station-request` |
| 0242 | `shell-base` | `user32-external-whole-frames` |
| 0243 | `shell-base` | `win32u-external-desktop-no-fullscreen-clip` |
| 0244 | `shell-base` | `ntdll-external-xp-no-stream-files` |
| 0245 | `shell-base` | `win32u-external-display-change-broadcast` |
| 0246 | `shell-base` | `win32u-shell-standard-smoothing` |
| 0247 | `shell-base` | `winex11-external-child-of-other-process` |
| 0248 | `shell-base` | `user32-shell-desktop-pattern` |
| 0249 | `shell-base` | `winex11-external-minimized-no-net-active` |
| 0250 | `shell-base` | `server-external-starting-program-foreground-lock` |
| 0251 | `shell-base` | `win32u-external-minimize-activates-next` |
| 0252 | `shell-base` | `server-external-hotkey-user-input` |
| 0253 | `shell-base` | `winex11-external-foreign-active-window` |
| 0254 | `shell-base` | `winex11-external-pointer-leave` |
| 0255 | `shell-base` | `win32u-external-alpha-zero-layered` |
| 0256 | `shell-base` | `ntdll-external-session-environment` |
| 0257 | `shell-base` | `ntdll-external-unix-dotnet-root` |
| 0258 | `shell-base` | `win32u-external-activate-below-topmost` |
| 0259 | `shell-base` | `win32u-end-menu-of-minimized-window` |
| 0260 | `storage` | `mountmgr-udisks2-signals-only` |
| 0261 | `storage` | `mountmgr-drive-change-notifications` |
| 0262 | `storage` | `mountmgr-eject-disc-images` |
| 0263 | `storage` | `mountmgr-removable-disks` |
| 0264 | `storage` | `mountmgr-eject-sticks` |
| 0265 | `storage` | `mountmgr-free-removed-letters` |
| 0266 | `storage` | `ntdll-network-drives-no-stat` |
| 0267 | `storage` | `ntdll-mountmgr-drive-device-eject` |
| 0268 | `storage` | `mountmgr-disc-image-bus-type` |
| 0269 | `storage` | `kernelbase-drivetype-volume-guid` |
| 0270 | `storage` | `kernelbase-external-drive-types` |
| 0271 | `storage` | `kernelbase-external-optical-drive-asked-once` |
| 0272 | `storage` | `kernelbase-drives-in-one-go` |
| 0273 | `storage` | `kernelbase-ntdll-external-shown-file-system` |
| 0274 | `network` | `mpr-persistent-connections` |
| 0275 | `network` | `mpr-external-connect-dialogs` |
| 0276 | `network` | `credui-credential-control` |
| 0277 | `network` | `mpr-network-browsing` |
| 0278 | `network` | `netapi32-local-shares` |
| 0279 | `network` | `hnetcfg-no-firewall-services` |
| 0280 | `network` | `advapi32-effective-rights` |
| 0281 | `network` | `netapi32-local-accounts` |
| 0282 | `network` | `advapi32-local-account-names` |
| 0283 | `network` | `control-external-userpasswords2` |
| 0284 | `network` | `control-external-shell-folders` |
| 0285 | `network` | `advapi32-inheritance-source` |
| 0286 | `network` | `server-external-folder-admins` |
| 0287 | `network` | `server-external-home-closed` |
| 0288 | `network` | `advapi32-dacl-protection` |
| 0289 | `network` | `server-external-unix-rights` |
| 0290 | `network` | `advapi32-tree-reset-security` |
| 0291 | `network` | `server-external-shown-lists` |
| 0292 | `network` | `advapi32-external-inherit-walk` |
| 0293 | `printing` | `winspool-follow-cups` |
| 0294 | `printing` | `winspool-property-sheets` |
| 0295 | `printing` | `wineps-report-ok` |
| 0296 | `printing` | `winspool-cups-jobs` |
| 0297 | `printing` | `winspool-cups-changes` |
| 0298 | `printing` | `winspool-cups-default` |
| 0299 | `printing` | `winspool-cups-delete` |
| 0300 | `printing` | `localspl-cups-job-title-length` |
| 0301 | `printing` | `winspool-no-network-look-at-start` |
| 0302 | `settings` | `dlls-date-time-to-linux` |
| 0303 | `settings` | `ntdll-time-set-turns-sync-off` |
| 0304 | `settings` | `dlls-mouse-keyboard-to-linux` |
| 0305 | `settings` | `dlls-power-options-to-linux` |
| 0306 | `settings` | `dlls-sound-volume-to-linux` |
| 0307 | `settings` | `dlls-screen-resolution-to-linux` |
| 0308 | `settings` | `dlls-computer-name-to-linux` |
| 0309 | `settings` | `dlls-reactos-computer-name-to-linux` |
| 0310 | `settings` | `audiosrv-windows-audio-service` |
| 0311 | `settings` | `w32time-linux-ntp-service` |
| 0312 | `xp-reactos` | `dlls-reactos-tray-icons` |
| 0313 | `xp-reactos` | `uxtheme-reactos-clock` |
| 0314 | `sound` | `mmdevapi-win7-endpoint-masks` |
| 0315 | `sound` | `mmdevapi-win7-endpoint-icons` |
| 0316 | `sound` | `mmdevapi-winepulse-peak-meter` |
| 0317 | `sound` | `mmdevapi-win7-sound-device-interface` |
| 0318 | `sound` | `message-beep-sound-scheme` |
| 0319 | `sound` | `winmm-drivers32-midi` |
| 0320 | `sound` | `winmm-preferred-device-init` |
| 0321 | `network` | `iphlpapi-dhcp-enabled-from-tcpip-parameters` |
| 0322 | `network` | `setupapi-reactos-network-adapters` |
| 0323 | `network` | `setupapi-win7-network-components` |
| 0324 | `network` | `setupapi-xp-network-adapters` |
| 0325 | `network` | `rasdlg-win7-manual-dial` |
| 0326 | `network` | `combase-local-server-in-process` |
| 0327 | `network` | `netman-win7-connections` |
| 0328 | `network` | `iphlpapi-win7-internal-store` |
| 0329 | `network` | `dnsapi-dhcpcsvc-mswsock-win7-apply` |
| 0330 | `network` | `rpcrt4-inq-server-princ-name` |
| 0331 | `network` | `netman-win7-rename` |
| 0332 | `network` | `rtutils-tracing-api` |
| 0333 | `network` | `mprapi-admin-server-connect` |
| 0334 | `network` | `netman-xp-connections` |
| 0335 | `network` | `ndis-xp-connection-statistics` |
| 0336 | `network` | `nsiproxy-link-speed` |
| 0337 | `network` | `ndis-netbt-devices` |
| 0338 | `network` | `iphlpapi-flush-ip-net-table` |
| 0339 | `network` | `dhcpcsvc-repair-renew` |
| 0340 | `network` | `dhcpcsvc-notify-config-change` |
| 0341 | `network` | `tcpip-driver` |
| 0342 | `network` | `dnsrslvr-dns-client-service` |
| 0343 | `network` | `netprofm-win7-private-list-manager` |
| 0344 | `network` | `netman-static-client-security` |
| 0345 | `network` | `ndis-query-selected-stats` |
| 0346 | `network` | `netcfgx-class-installer` |
| 0347 | `network` | `wlanapi-win7-connection-state` |
| 0348 | `win7-control-panel` | `dlls-external-start-menu-keys` |
| 0349 | `win7-control-panel` | `dlls-win7-devices-and-printers` |
| 0350 | `win7-control-panel` | `user32-win7-calculate-popup-position` |
| 0351 | `win7-control-panel` | `win32u-win7-dialog-keyboard-cues` |
| 0352 | `win7-control-panel` | `comctl32-win7-trackbar-focus-cues` |
| 0353 | `win7-control-panel` | `kernelbase-calendar-date-functions` |
| 0354 | `win7-control-panel` | `wkscli-logoncli-forwarders` |
| 0355 | `win7-control-panel` | `ntdll-win7-module-activation-context` |
| 0356 | `win7-control-panel` | `comctl32-win7-propsheet-page-font` |
| 0357 | `win7-control-panel` | `shell32-win7-cpl-messages` |
| 0358 | `win7-control-panel` | `shlwapi-win7-registry-ordinals` |
| 0359 | `win7-control-panel` | `win32u-win7-caption-frames` |
| 0360 | `win7-control-panel` | `user32-win7-title-bar-info` |
| 0361 | `win7-control-panel` | `uxtheme-themed-frame-hit-test` |
| 0362 | `win7-control-panel` | `shell32-win7-rundll-window` |
| 0363 | `win7-control-panel` | `powrprof-power-plans` |
| 0364 | `win7-control-panel` | `shell32-win7-power-options` |
| 0365 | `win7-control-panel` | `netjoin-licensing-check` |
| 0366 | `win7-control-panel` | `netapi32-name-validate` |
| 0367 | `win7-control-panel` | `ntdll-win7-system-properties-comctl32` |
| 0368 | `win7-control-panel` | `ntdll-win7-comctl32-builtin-programs` |
| 0369 | `win7-control-panel` | `user32-win7-stretch-keeps-alpha` |
| 0370 | `win7-control-panel` | `slc-genuine-local` |
| 0371 | `win7-control-panel` | `control-win7-system-page` |
| 0372 | `win7-control-panel` | `rundll32-shell32-entry-points` |
| 0373 | `win7-control-panel` | `shell32-win7-applet-name` |
| 0374 | `win7-control-panel` | `setupapi-bidi-localized` |
| 0375 | `win7-control-panel` | `comctl32-win7-listview-double-buffer` |
| 0376 | `win7-control-panel` | `win32u-shell32-win7-applet-position` |
| 0377 | `win7-control-panel` | `setupapi-input-devices` |
| 0378 | `win7-control-panel` | `dtpb-unhandled-parent` |
| 0379 | `win7-control-panel` | `shell32-win7-control-rundll-fields` |
| 0380 | `win7-control-panel` | `shell32-display-html-extensions` |
| 0381 | `win7-control-panel` | `shell32-win7-open-control-panel` |
| 0382 | `win7-control-panel` | `control-win7-name` |
| 0383 | `win7-control-panel` | `kernelbase-win7-intl-cpl` |
| 0384 | `win7-control-panel` | `shcore-create-thread-with-handle` |
| 0385 | `win7-control-panel` | `dwmapi-win7-theme-apply` |
| 0386 | `win7-control-panel` | `shell32-win7-cp-item-commands` |
| 0387 | `win7-control-panel` | `shell32-win7-desktop-icons` |
| 0388 | `win7-control-panel` | `shell32-win7-pick-icon` |
| 0389 | `win7-control-panel` | `win32u-uxtheme-win7-metrics-as-given` |
| 0390 | `win7-control-panel` | `comctl32-win7-sheet-button-pressed` |
| 0391 | `win7-control-panel` | `dlls-win7-window-color-preview` |
| 0392 | `win7-control-panel` | `win32u-refit-frames` |
| 0393 | `win7-control-panel` | `win32u-win7-reload-sys-colors` |
| 0394 | `win7-control-panel` | `win32u-win7-other-process-children` |
| 0395 | `win7-control-panel` | `user32-win7-pointer-scheme` |
| 0396 | `win7-control-panel` | `control-shell32-rundll32-external-applets-from-run` |
| 0397 | `win7-control-panel` | `shell32-external-open-folders-dde` |
| 0398 | `win7-control-panel` | `shell32-win7-programs-and-features` |
| 0399 | `win7-control-panel` | `ntdll-winsta-win7-switch-user` |
| 0400 | `win7-control-panel` | `netapi32-win7-user-accounts` |
| 0401 | `win7-control-panel` | `advapi32-win7-logon-user` |
| 0402 | `win7-control-panel` | `ole32-win7-elevation-moniker` |
| 0403 | `win7-control-panel` | `samlib-win7-account-provider` |
| 0404 | `win7-control-panel` | `userenv-win7-delete-profile` |
| 0405 | `win7-control-panel` | `winsta-win7-console-session` |
| 0406 | `win7-control-panel` | `winbio-no-units` |
| 0407 | `win7-control-panel` | `vaultcli-no-service` |
| 0408 | `win2k` | `user32-win2k-system-icons` |
| 0409 | `win2k` | `shell32-win2k-registered-folders` |
| 0410 | `win2k` | `shell32-win2k-profile-layout` |
| 0411 | `win2k` | `win32u-win2k-display-mode-fields` |
| 0412 | `win2k` | `kernelbase-win2k-console-session` |
| 0413 | `win2k` | `win32u-sys-colors-temp` |
| 0414 | `win2k` | `setupapi-win2k-connection-name` |
| 0415 | `win2k` | `ntdll-win2k-explorer-image-list-depth` |
| 0416 | `win2k` | `win32u-win2k-menu-bar-layout` |
| 0417 | `win2k` | `win32u-external-shared-window-icons` |
| 0418 | `win2k` | `comctl32-win2k-start-button-bitmap` |
| 0419 | `win2k` | `setupapi-win2k-disk-prompts` |
| 0420 | `display` | `dlls-external-multi-monitor-desktop` |
| 0421 | `display` | `win32u-external-turned-monitors` |
| 0422 | `display` | `win32u-external-unplugged-monitor-windows` |
| 0423 | `display` | `win32u-external-maximized-on-one-monitor` |
| 0424 | `display` | `win32u-external-host-modes-saved` |
| 0425 | `speed` | `ntdll-external-registry-remembered` |
| 0426 | `speed` | `ntdll-external-registry-values-in-lists` |
| 0427 | `speed` | `uxtheme-external-profile-fonts-remembered` |
| 0428 | `speed` | `uxtheme-external-open-theme-without-server` |
| 0429 | `speed` | `uxtheme-compare-names-without-locale` |
| 0430 | `speed` | `ntdll-external-last-time-zone-first` |
| 0431 | `speed` | `combase-one-endpoint-per-process` |
| 0432 | `speed` | `ntdll-read-a-folder-once-for-a-missing-name` |
| 0433 | `speed` | `kernelbase-shell-counters-in-shared-memory` |
| 0434 | `speed` | `win32u-external-directuser-rests-between-steps` |
| 0475 | `speed` | `ntdll-external-registry-values-by-name` |
| 0476 | `speed` | `ntdll-server-external-no-token-known` |
| 0435 | `speed` | `uxtheme-external-frame-painted-once` |
| 0436 | `speed` | `win32u-uxtheme-external-folder-resize` |
| 0437 | `speed` | `uxtheme-external-copy-rows` |
| 0438 | `speed` | `win32u-external-window-creation` |
| 0439 | `speed` | `server-win32u-external-fewer-resize-requests` |
| 0440 | `speed` | `win32u-external-window-order-shared` |
| 0441 | `speed` | `win32u-external-visible-with-update` |
| 0442 | `speed` | `win32u-user32-external-transparent-blt-in-one-step` |
| 0443 | `speed` | `winex11-external-no-alpha-for-opaque-windows` |
| 0444 | `speed` | `win32u-scroll-bar-arrows-when-changed` |
| 0445 | `speed` | `win32u-faster-halftone-stretch` |
| 0446 | `speed` | `winex11-win32u-remember-font-answers` |
| 0447 | `speed` | `win32u-external-metrics-cache` |
| 0448 | `speed` | `win32u-external-keep-more-fonts` |
| 0449 | `window` | `user32-external-caption-animation-frames` |
| 0450 | `window` | `winex11-external-keep-shared-memory` |
| 0451 | `window` | `win32u-winex11-external-maximize-in-one-step` |
| 0452 | `window` | `win32u-external-no-half-painted-window-at-setcursor` |
| 0453 | `window` | `win32u-winex11-external-live-border-drag` |
| 0454 | `speed` | `server-save-registry-keys-created-by-full-path` |
| 0455 | `speed` | `server-write-the-registry-less-often-and-faster` |
| 0456 | `speed` | `combase-find-a-started-server-sooner` |
| 0457 | `speed` | `win32u-list-of-fonts-in-a-file` |
| 0458 | `speed` | `user32-external-copyimage-return-original` |
| 0459 | `speed` | `wineboot-external-desktop-beside-services` |
| 0460 | `speed` | `ntdll-server-calls-without-signal-masks` |
| 0461 | `speed` | `ntdll-server-own-ntsync-interface` |
| 0462 | `speed` | `wow64-cheaper-user-callbacks` |
| 0463 | `speed` | `winebuild-strip-one-at-a-time` |
| 0464 | `taskmgr` | `win32u-external-maximized-popup-menu` |
| 0465 | `taskmgr` | `ntdll-external-linux-processes` |
| 0466 | `taskmgr` | `taskmgr-linux-processes-and-layout` |
| 0467 | `taskmgr` | `ntdll-external-windows-task-manager` |
| 0468 | `taskmgr` | `pcwum-processor-counters` |
| 0469 | `taskmgr` | `winsta-utildll-wtsapi32-users` |
| 0470 | `taskmgr` | `iphlpapi-nsiproxy-connection-names` |
| 0471 | `taskmgr` | `user32-external-win7-button-base-class` |
| 0472 | `console` | `conhost-shortcut-title-and-icon` |
| 0473 | `console` | `conhost-external-classic-frame` |
| 0474 | `console` | `conhost-external-menus-and-size` |
| 0477 | `console` | `conhost-external-paste-scroll-find` |
| 0478 | `console` | `conhost-rundll32-windows-property-sheet` |
| 0479 | `console` | `gdi32-win32u-console-font-list` |
| 0480 | `console` | `kernelbase-windows-codepage-names` |
| 0481 | `shell-base` | `ntdll-program-windows-version` |
| 0482 | `win7-shell` | `user32-external-win7-control-class-version` |
| 0483 | `wine-fixes` | `win32u-track-mouse-leave-over-other-window` |
| 0484 | `win7-shell` | `win32u-external-win7-icon-size-dpi` |
| 0485 | `win7-shell` | `win32u-external-win7-menu-bitmap-alpha` |
| 0486 | `sound` | `winmm-mmio-open-unicode-name` |
| 0487 | `sound` | `winmm-playsound-current-first` |
| 0488 | `printing` | `winspool-load-printers-outside-dllmain` |
| 0489 | `speed` | `gdiplus-blend-bitmap-rows` |
| 0490 | `speed` | `gdiplus-sample-fewer-rounding-switches` |
| 0491 | `win2k` | `shell32-external-win2k-no-vista-folders` |
| 0492 | `speed` | `edit-wrap-long-paragraph-item-widths` |
| 0493 | `taskmgr` | `taskmgr-linux-window-process` |
