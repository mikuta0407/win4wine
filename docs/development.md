# 開発

使うだけなら、[INSTALL.md](../INSTALL.md) の `scripts/setup.sh` で足ります。この文書は、パッチや bridge を変えて試すときの手順です。

## リポジトリの構成

| 場所 | 中身 |
|---|---|
| `wine/` | 基にする Wine（`upstream.env`）、パッチ（`patches/` と `series`）、ビルド（`build.sh`） |
| `bridge-wm/` | X11 の WM（`wm.c`）、Win32 の代理（`proxy.c`）、トレイの仲介（`tray.c`）、調査用の道具（`inspect.c`） |
| `wayland/` | Wayland のセッション: labwc と wlroots の版（`upstream.env`）、パッチ（`patches/`）、ビルド（`build.sh`）、labwc の設定（`labwc/`）、起動（`session.sh`） |
| `session/` | セッションの起動と見張り（`supervisor.c`。画面のロックなどは `screen.c`）、Linux のアプリの通知（`notify.c`）、常駐する C の見張り（`*.c`。`bridge-wm/build.sh` がビルド）、Linux のアプリのスタートメニュー（`linux-apps.c`）、セッションの外から使う `win4wine-wine`（`wine.c`。Wine の環境は supervisor と同じ `shells.c`）、セッションの登録 |
| `w4w/` | Go で書いた道具の `w4w`（`w4w/build.sh` が `.local/bin/w4w` にビルド）: ISO から必要なファイルだけを取り出す（`w4w extract` など）、XP の言語の判断（`w4w media`）、prefix の作成（`w4w create`）、更新（`w4w stage`）、見た目と DPI（`w4w display`）、レジストリの設定（registry profile）、パッチの適用（`w4w patch-state`）、手で使う道具（保存された DACL の保存と復元の `w4w dacl-backup`、パスの権限の表示の `w4w show-rights`、前からある共有の権限の直しの `w4w share-rights`）。詳しくは [w4w/README.md](../w4w/README.md) |
| `prefix/` | prefix の中で動かす補助プログラム（`theme-settings.c` など。`bridge-wm/build.sh` がビルド）と、XP の prefix の DLL の組み合わせの切り替え（`profile.sh`） |
| `greeter/` | LightDM の XP のようこそ画面、ログオン・ログオフの画面、XP のカーソル |
| `scripts/` | まとめて入れる（`setup.sh`）、開発用の chroot（`debian.sh`）、ARM64 で Box64 を通す Wine（`box64-wine.sh`）と、それに要る x86-64 のライブラリ（`box64-libs.sh`）、Wine と bridge のビルドに要る Debian のパッケージ（`packages/`。CI、`Dockerfile`、`setup.sh`、`debian.sh` が読む） |
| `flake.nix`、`nix/` | NixOS のパッケージとモジュール（[nixos.md](nixos.md)）。`setup.sh` や `build.sh` に必要なものが増えたら、ここにも足す |
| `tests/` | 統合試験と、Wine と実際の XP の両方で動かす公開 API のプローブ（C） |
| `xp-explorer/helpers/` | XP のシェルの補助プログラム: 通知領域（`xptray.c`）、自動再生（`autoplay.c`）、Linux の列と「Linux の端末で開く」（`linuxcols.c`）、「ファイル名を指定して実行」の Linux のコマンド（`linuxrun.c`）、「マウスのプロパティ」の「スクロール」タブ（`linuxscroll.c`）、ReactOS の入力候補（`roscomplete.c`）、ネットワーク プロバイダー（`linuxnp.c`）、共有とアカウントのプロバイダー（`linuxshare.c`、`linuxaccounts.c`）、「ユーザー アカウント」の入口（`linuxusers.c`） |
| `Dockerfile`, `docker/` | Docker でのビルドと、ブラウザーで使うセッション（`desktop.sh`）。[setup.md](setup.md#docker) を参照。セッションに要るパッケージの一覧は `setup.sh` の写しなので、変えるときは両方を直します |
| `resources/` | 自前のアイコン（.iso のアイコンなど）。描き方はリポジトリの直下の `XP-Style Icon Guide.md` |
| `localres/`, `.local/` | ISO、取り出したファイル、prefix、ビルド、ログ、画面。**Git の管理外です** |

## Git の設定

```sh
git config core.hooksPath .githooks
```

コミット前の検査（`w4w check-staged`）は、`localres/`・`.local/` のファイル、PE、レジストリのハイブ、字体、NUL を含む
バイナリを拒否します（`git add -f` でも拒否します）。例外は `docs/images/` の PNG（README のスクリーンショット）だけです。

## chroot での開発環境

ホストで git、sudo、debootstrap が使え、15 GB 以上の空きが要ります。chroot は `.local/debian` に作られ、中の `/work` がこのリポジトリです。

```sh
scripts/debian.sh init
scripts/debian.sh run /bin/bash
```

chroot の中で次のように作ります。

```sh
cd /work
./wine/build.sh > .local/wine-build.log 2>&1    # Wine の取得、パッチ、ビルド
# 進み具合を見るなら: .local/bin/w4w progress .local/wine-build.log Wine -- ./wine/build.sh
./bridge-wm/build.sh                            # .local/bridge（proxy.exe、linux-launch.exe など）
./tests/build.sh                                # プローブ
./w4w/build.sh                                  # .local/bin/w4w（Go の道具）
.local/bin/w4w extract localres/WindowsXPSP3.iso .local/assets
Xvfb :95 -screen 0 1280x800x24 -nolisten tcp > .local/xvfb.log 2>&1 &
export DISPLAY=:95 WINE=/work/.local/wine-install/bin/wine
.local/bin/w4w create .local/assets .local/prefix-dev --home /home/builder --wine "$WINE"
```

- `wine/build.sh` は `WINE_SOURCE`、`WINE_BUILD`、`WINE_INSTALL`、`JOBS` で場所と並列数を変えられます。
  Wine は新しい WoW64 の方式（`--enable-archs=i386,x86_64`）でビルドするので、i386 のライブラリは要りません。
- パッチを変えたら、**新しいソースとビルドディレクトリで configure から**ビルドして確かめてください。使い回したビルド
  ディレクトリでは古いオブジェクトが残り、漏れ（ヘッダーの登録など）に気づけません。
- `w4w/` を変えたら、リリースで配る 386 と arm64 でもコンパイルできるか確かめてください（`cd w4w && GOARCH=386 go vet ./...`、`GOARCH=arm64` も）。PR と master では、CI（`.github/workflows/go.yml`）が `gofmt`、この `go vet`、`go test ./...` を実行します。
- `w4w extract` と `w4w create` は、出力先がすでにあると止まります。やり直すときは別の名前で作ってください。
- `wayland/build.sh` は labwc を取得し、wlroots と libsfdo を subproject として取得してパッチを当て、静的に組み込みます
  （`LABWC_SOURCE`、`LABWC_BUILD`、`LABWC_INSTALL`、`JOBS`）。chroot には `scripts/setup.sh` の `--wayland` のパッケージが
  要ります。入れ子で試すときは、chroot の Xvfb の上で `WLR_BACKENDS=x11 WLR_X11_OUTPUTS=2 WLR_RENDERER=pixman` として
  `wayland/session.sh LABWC --config CONFIG` を動かします（出力の名前は `X11-1`、`X11-2`）。

## パッチ

```sh
.local/bin/w4w patch-state SOURCE wine/patches --apply   # 未改変の Wine 11.0 に全部当たるか
```

labwc と wlroots のパッチも同じ道具で確かめられます（`.local/bin/w4w patch-state SOURCE wayland/patches/labwc --apply`。
wlroots は `SOURCE/subprojects/wlroots` に `wayland/patches/wlroots` を当てます）。

一覧、フォルダーの分け方、書式、足し方、opt-in の判定は [patches.md](patches.md) にあります。`.local/wine-upstream` を直接変えたものを成果物にせず、
必ずパッチにしてください。

## 試験

| 試験 | 内容 |
|---|---|
| `tests/wm_integration.py` | WM 単体（Alt+Tab、フォーカス、最小化、Windows キーの受け渡し、モーダルのダイアログ、タスクバーから窓へのクリック）。どちらの WM にも使えます |
| `tests/wm_steps.py` | WM に枠、コマンド、アイコン、最大化、重なり順を順に与え、1 歩ごとの状態を `tests/wm_steps.txt` と比べます（Python 版の WM と `wm.c` が同じだったときの記録。新しい Xvfb で動かします）。WM の動きを変えたときは、確かめてから `--record` で書き直します |
| `tests/wm_random.py` | 2 つの WM（変更前と変更後の `wm.c` など）に同じ乱数のクリック、窓の表示と最小化、状態の変更を与え、1 歩ごとの重なり順、アクティブな窓、フォーカスを比べます。Xvfb は自分で起動します。`tests/wm_random.py 変更前の WM 変更後の WM [種] [歩数]` |
| `tests/wm_monitors.py` | モニター 2 台での WM 単体（それぞれのモニターでの最大化、Win+Shift+矢印の受け渡し）。Wine なし、Xvfb で動かします |
| `tests/input_method_wake.py` | フォーカスが変わった後、WM が古い fcitx5 を起こすメッセージを送るか。Wine も fcitx5 も使わず、Xvfb で動かします |
| `tests/nc-activate-flash.c [回数]` と `tests/nc-activate-flash.py [秒]` | 窓の切り替えや題名の変更の間に、クラシックの枠が画面に出ないか（`user32-external-whole-frames`）。前者をセッションの中で、後者を同じ画面で並べて動かします（PASS/FAIL） |
| `tests/user-picture-event.c [番号]` | XP のスタート メニューが利用者の画像を読み直す拡張イベントを送る（既定は 11。`xp-explorer/helpers/useraccounts.c`）。win4wine では `mshta.exe` という名前で動かします |
| `tests/os-edition.c` | prefix が答える版: `GetVersionEx` の製品の種類とスイートのマスク、`IsOS` の答え（`shcore-isos-editions`。XP Professional なら PASS） |
| `tests/wizard-title.c` | PSH_PROPTITLE のウィザードと題の無いページの窓の題（`comctl32-wizard-proptitle`。PASS/FAIL） |
| `tests/richedit-face.c [riched20]` | 空の RichEdit の EM_GETCHARFORMAT と、空の書体名の EM_SETCHARFORMAT（`riched20-empty-face-name`。XP と同じく Arial なら PASS。XP でも動きます） |
| `tests/richedit-lines.c` | RichEdit の行間と、日本語の折り返し位置（`riched20-line-spacing`、`riched20-cjk-line-breaks`）。結果は `richedit-lines.txt` にも書く。MS Gothic と 96 DPI が前提。XP でも動きます |
| `tests/track-mouse-leave.c` | 子の窓の HTTRANSPARENT の部分へマウスが移ったときの WM_MOUSELEAVE（`win32u-track-mouse-leave-transparent-child`。PASS/FAIL）。マウスを動かす。Windows 7 でも動きます |
| `tests/win2k-looks.c [フォルダー]` と `tests/win2k_looks.py Windows の結果 Wine の結果` | クラシックの見た目（メニュー、題名の帯、押されたボタン、ステータス バー、MDI）を場面ごとに BMP に書き、2 つの結果を画素で比べる（`win32u-user32-external-menu-details` など）。配色とメニューのフォントを一時的に変える。Windows 2000、XP、7（クラシック）でも動きます |
| `tests/menu-owner-draw.c` | オーナードローの項目が混ざるメニューの幅（`win32u-external-owner-draw-menu-width`）と、動いたステータス バーの元の場所の描き直し（`comctl32-status-bar-move-repaint`）。PASS/FAIL（7 のシェルでは、ショートカットの項目は FAIL）。Windows 2000、XP、7 でも動きます |
| `tests/minimized-menu.c` | 窓が普通、最大化、最小化のときの、システム メニューの既定の項目と選べる項目（`win32u-external-minimized-system-menu`）。PASS/FAIL。Windows 2000、XP、7 でも動きます |
| `tests/system-menu-hook.c` | タスクバーの頼み（0x0313）でシステム メニューが開いたとき、シェルに HSHELL_SYSMENU が届くか（`win32u-external-shell-hook-system-menu`）。PASS/FAIL。Windows 2000、XP、7 でも動きます |
| `tests/richedit-repaint.c` | リッチ エディットの EM_SETRECT と位置の変更で、どこが塗り直しになるか（`riched20-external-repaint`）。PASS/FAIL。Windows 2000、XP、7 でも動きます |
| `tests/context-help.c [--hold 秒]` | 部品の説明の吹き出し（`user32-winhlp32-context-popups`）: F1・「?」・右クリックでの表示、位置、Esc とクリックで閉じること。`windows\help\windows.hlp` が必要。キーとマウスを動かすので、ほかの操作をしない。XP でも動きます |
| `tests/msxml-load-dispatch.c` | DOMDocument を VT_DISPATCH で渡した `load`（`msxml3-load-dispatch`。XP でも動きます。終了コード 0 で PASS） |
| `tests/msxml-dtd-defaults.c` | DTD が既定値を宣言する属性を、`getAttribute`・`getAttributeNode`・`getQualifiedItem` で取れるか（`msxml3-dtd-default-attributes`。項目ごとに PASS/FAIL） |
| `tests/thumbnail-surrogate.c 画像...` | Windows 7 のサムネイルのキャッシュ（thumbcache.dll）に、渡した画像の縮小版を同時に求める（`combase-rpcss-cross-process-calls-one-surrogate`。代理プロセスの dllhost.exe で作られる）。それぞれ黒くないか、新しい dllhost.exe が 1 つ以下か（PASS/FAIL）。Windows 7 の prefix で、64bit（`MINGW_CC=x86_64-w64-mingw32-gcc`）で動かします |
| `tests/theme-documentation.c テーマ` | `GetThemeDocumentationProperty` の名前ごとの答え（`uxtheme-v4-documentation`）。Windows 7 の Aero.msstyles では参照機と同じく ThemeName「Aero」、DisplayName「Aero style」、ToolTip「Aero Visual Style」、author「MSX」で、ほかは 0x80070648。Windows でも動きます |
| `tests/sheet-button-pressed.c` | プロパティ シートのコールバックが `PSCB_BUTTONPRESSED` を、適用と OK では `PSN_KILLACTIVE` と `PSN_APPLY` の間に、キャンセルでは `PSN_QUERYCANCEL` と `PSN_RESET` の間に受けるか（`comctl32-win7-sheet-button-pressed`。参照機の Windows 7 と同じ。PASS/FAIL）。Wine では Windows 7 のシェルのセッションだけ。Windows でも動きます |
| `tests/preview-temp.c` | 窓の無い `DrawMenuBarTemp` と `DrawCaptionTempW`（「ウィンドウの色とデザイン」のプレビューの描き方）と、`LR_SHARED` 無しのシステムのアイコンとカーソルの `LoadImageW`（`dlls-win7-window-color-preview`。参照機の Windows 7 と同じ。Windows 7 のセッションで。PASS/FAIL） |
| `tests/install-application.c 出力先` | `InstallApplication` が、配布の無い拡張子とクラスに返す値を書き出す（`advapi32-installapplication`。Windows でも動きます。どちらも 2147746148） |
| `tests/classes-root.c [出力先]` | `HKEY_CLASSES_ROOT` で、利用者と `HKLM` の片方・両方にあるキーの読み取り、一覧、書き込み、削除がどうなるかと、COM が利用者のクラスを見つけるかを書き出す（`kernelbase-user-classes-root`・`combase-ole32-user-classes`。Windows でも動きます。管理者で動かした Windows XP と、COM の行の 0x80070005（DLL が無いときの Wine の番号。Windows は 0x8007007e）を除いて同じなら正常。昇格した Windows 7 では、COM に利用者のクラスが見えない） |
| `tests/raster-charset.c [出力先 [フォント]]` | ラスター フォント「Terminal」を、大きさと文字セットを変えて作り、選ばれたフォントの大きさと文字セットを書き出す（`win32u-external-oem-raster-fonts`。Windows でも動きます。Wine では 2 番目の引数に `app932.fon` を渡します。名前が Terminal で文字セットが 255、高さ 6〜22 の行が XP と同じなら正常） |
| `tests/control-chars.c [出力先]` | CR・LF・TAB を含む文字列の幅、文字ごとの位置、描かれた列を書き出す（`gdi32-external-blank-controls`。Windows でも動きます。CR・LF・TAB の行が、`ansi` の値を除いて同じなら正常） |
| `tests/link-blocks.c [出力先]` | ショートカットの追加データのブロックが、追加・保存・読み込み・対象の変更でどう残るかを書き出す（`shell32-shell-link-data-blocks`。Windows でも動きます。Windows が自分で足すブロック 3・5・9・b は、違っても正常） |
| `tests/graph-callback.c ファイル [出力先]` | 動画を開くとき、quartz がどのフィルターを選び、作り、グラフに残すかを書き出す（`quartz-reuse-spare-filters`。Windows でも動きます。圧縮した AVI で、グラフの Video Renderer が最初に作られたものと同じ番号なら正常） |
| `tests/media-tags.c フォルダー [出力先]` | 音楽と動画のファイルのプロパティと、MUI ファイルのあるファイルのバージョン情報を書き出す（`mf-media-property-handlers`・`mf-media-property-writing`・`dlls-version-resource-of-mui-file`。Windows でも動きます。同じファイルで、両方にある行の型と値が Windows 7 と同じなら正常） |
| `tests/media-tags-write.c フォルダー [出力先 [each\|keep]]` | フォルダーの音楽と動画の写しにタグを書き、読み直した値とファイルの中の構造を書き出す（`mf-media-property-writing`。`each` は 1 つずつ書き、`keep` は写しを残す。Windows でも動きます。読み直した値が Windows 7 と同じなら正常。ID3v2.4 のファイルは違います） |
| `tests/com-killed-server.c [出力先]` | COM のローカル サーバーを終了させた後、同じクラスをもう一度使えるかを書き出す（`rpcss-forget-ended-servers`。Windows でも動きます。別のサーバーで成功すれば正常） |
| `tests/initialize-spy.c [出力先]` | `IInitializeSpy` のコールバックの間と、その中で登録を外した後の参照の数を書き出す（`combase-initialize-spy-reference`。Windows でも動きます。Windows 7 の出力と同じなら正常） |
| `tests/theme-text-options.c [出力先]` | `DrawThemeTextEx` の色の指定と、描かれた文字の色を書き出す（`uxtheme-drawthemetextex-colorprop`。Windows でも動きます） |
| `tests/jscript-semicolon-else.js` | `};else` を JScript が受け付けるかを書き出す（`jscript-semicolon-before-else`。`cscript //nologo` で動かす。Windows でも動きます。4・5 行目の式だけが error 1002 なら正常） |
| `tests/dsa.c [6]` | `DSA_DeleteItem` の戻り値と、項目を消すごとの配列の大きさを書き出す（`comctl32-dsa-deleteitem`。Windows でも動きます。`6` を付けるとコモン コントロール 6 で動きます。`same` と `moved` の違いを除いて XP の出力と同じなら正常） |
| `tests/drawcaptiontemp-return.c 出力先` | `DrawCaptionTempW` の戻り値を、フラグごとと幅ごとに書き出す（`win32u-drawcaptiontemp-return`。Windows でも動きます。文字幅 + 22 から TRUE） |
| `tests/noactivate-click.c 出力先 秒数` | `MA_NOACTIVATE` と答える窓を押している間の `GetForegroundWindow` を書き出す（`win32u-external-win2k-inactive-press`。窓の左半分と右半分を手でクリックします。右は `SetCapture` 付き。Windows 2000 では常に NULL） |
| `tests/open-folders.c` | プログラムが `ShellExecute` で開くフォルダーの窓が出る（パス、`::{…}` の名前、`explore`、ID リスト。4 シェルのセッションで、フォルダーの窓を閉じてから動かす） |
| `tests/shown-file-system.c` | プログラムには C: が NTFS のまま見え、シェルのプロパティに出す名前は Linux のもの（引数: `C:\ ext4 Z:\dev\shm tmpfs`） |
| `tests/ncm-frames.c` | `SPI_SETNONCLIENTMETRICS` でタイトル バーを高くしたとき、開いている窓（`WM_SETTINGCHANGE` を DefWindowProc に渡さない窓、渡す窓、子プロセスの窓）の枠が変わり、クライアント領域の大きさが変わらないか（`win32u-refit-frames`。参照機の Windows 7、XP、Windows 2000 と同じ。どのシェルのセッションでも。終わりに元の高さに戻す。PASS/FAIL） |
| `tests/desktop-listview.c` | user32 の序数 2000 が TRUE を返し、デスクトップのリスト ビューが透明（`CLR_NONE`、`LVS_EX_TRANSPARENTBKGND`）か（`user32-ordinal-2000`。参照機の Windows 7 と同じ。デスクトップのあるセッションで。PASS/FAIL） |
| `tests/foreign-child.c` | ほかのプロセスの子の窓（スクリーン セーバーのプレビュー）が描いたものが画面に出て、`WS_CLIPCHILDREN` の親が描き直しても残るか（`win32u-win7-other-process-children`。参照機の Windows 7、実機の XP と同じ。Windows 7 か XP のセッションで。PASS/FAIL） |
| `tests/replace-attributes.c` | `ReplaceFile` で入れ替えたファイルの属性と日時の一覧（`kernelbase-replacefile-keep-attributes`。参照機の Windows 7 では元のファイルの属性が残る） |
| `tests/registry-values-by-name.c` | 値を名前で読む答えが、まとめて受け取る場合と 1 つずつの場合で同じか（`ntdll-external-registry-values-by-name`。シェルのセッションの環境で `tests/registry-values-list.sh WINE registry-values-by-name.exe`） |
| `tests/thread-token.c` | スレッドのトークンの有無を正しく答えるか。自分、別のスレッド、別のプロセス、パイプの相手から受け取る場合（`ntdll-server-external-no-token-known`。PASS/FAIL） |
| `tests/console-clipboard.c` | コンソールに貼り付けた文字がどのキーになるかと、コピーした中身（`conhost-external-paste-scroll-find`。コンソールの窓で `console-clipboard.exe 出力ファイル`。結果を Windows のものと比べる） |
| `tests/console-find-scroll.c` | コンソールの「スクロール」「検索」で、窓・選択・題名がどう動くかと、ダイアログの寸法（`conhost-external-paste-scroll-find`。同上） |
| `tests/scheme-cursors.c` | ポインターの配色（`HKCU\Control Panel\Cursors`）を変えて `SPI_SETCURSORS` を送ると、起動中のプログラムの `LoadCursor(NULL, IDC_ARROW)` と `IDC_WAIT` が同じハンドルのまま新しい絵になり、戻すと元の絵になるか（`user32-win7-pointer-scheme`。参照機の Windows 7 と同じ。値は元に戻す。Windows 7 のセッションで。PASS/FAIL） |
| `tests/expand-paths.c` | `GetDriveTypeW` がボリュームの GUID のパスでも `C:\` と同じ種類を返し、`ExtractIconExW` と `PrivateExtractIconsW` が `%SystemRoot%` のままのファイル名でアイコンを返すか（`kernelbase-drivetype-volume-guid`、`user32-expand-icon-file-names`。参照機の Windows 7 と同じ。どこでも。引数のファイルにも書く。PASS/FAIL） |
| `tests/listview-positions.c` | 最初に描く前に `LVM_SETITEMPOSITION` で置いたリスト ビューの項目の位置が、描いた後も同じか（`comctl32-listview-early-positions`。参照機の Windows 7 と同じ。PASS/FAIL）。Windows でも動きます |
| `tests/text-line-feed.c` | DT_SINGLELINE の DrawText が改行文字（CR・LF）を描かず幅にも数えないか（`user32-win7-single-line-line-feed`。Windows 7 のセッションで。フォントと項目ごとに PASS/FAIL） |
| `tests/unc-zone.c` | UNC のパスのセキュリティ ゾーン（`urlmon-unc-intranet`。XP でも動きます。終了コード 0 で PASS） |
| `tests/stretch-centres.c` | DIB の StretchBlt が、拡大でも縮小でも各画素の中心の下の元の画素を取るか（`win32u-external-transparent-blt-mapping`。16 から 12・20・22・24・28、32 から 20・24・40 の縦横。Windows 2000・XP・7 の実機と同じ。XP・Windows 7・Windows 2000 のセッションで。PASS/FAIL） |
| `tests/size-grip.c [win2k\|xp\|win7]` | DrawFrameControl のサイズ グリップ（4〜48 ピクセル）の帯と、スクロール バーの角の当たり判定（大きさを変えられる窓・変えられない窓・最大化した窓・子の窓・左のスクロール バー）が実機と同じか（`win32u-scroll-corner-size-grip`。XP・Windows 7・Windows 2000 のセッションで。PASS/FAIL） |
| `tests/setupapi-delreg.c` | INF の DelReg の行がフラグによらず値を消すか（`setupapi-addreg-view-flags`）。Windows 2000 と XP のセッションでは、元に無いファイルを、持ち主が隠れていれば聞かずに飛ばすか（`setupapi-win2k-disk-prompts`。A 版の既定のコールバックで。PASS/FAIL） |
| `tests/stock-fonts-dpi.c` | 日本語の Windows 2000 と XP のセッションのストック フォント（Terminal・FixedSys・System・MS UI Gothic）の LOGFONT と描く大きさが、96 と 120 DPI で実機と同じか（`win32u-external-xp-dpi`。フォント サイズを変えて再起動した後に。PASS/FAIL） |
| `tests/caption-button-widths.c` | ビジュアル スタイルが有効な XP と Windows 7 のセッションで、SM_CXSIZE・SM_CXSMSIZE・iCaptionWidth が実機と同じか（`user32-themed-caption-button-widths`）。XP は 96 DPI で 25・17・25、120 DPI で 31・21・31。Windows 7 はボタンの幅を 21・12・50 にしても、キャプションの高さとスタイルの閉じるボタンの画像から 35・20・35（iSmCaptionWidth は保存した値）。寸法は元に戻します（キャプションの幅は保存した値で。Windows 7 向けにリンクするので、パディングを枠に足しません。PASS/FAIL） |
| `tests/title-bar-info.c` | Windows 7 のセッション（96 DPI、既定の寸法）で、`WM_GETTITLEBARINFOEX` と `GetTitleBarInfo` のタイトル バー・状態・ボタンの四角が実機と同じか（`user32-win7-title-bar-info`。Windows 7 ベーシックとクラシックの両方。PASS/FAIL） |
| `tests/tool-window-caption.c` | XP（Luna）と Windows 7（Windows 7 ベーシック）のセッション（96 DPI、既定の寸法）で、ツール ウィンドウの閉じるボタンの当たり判定、キャプションの当たり判定、四角い角が実機と同じか（`user32-themed-caption-button-widths`。PASS/FAIL） |
| `tests/frame-hit-test.c` | XP（Luna ブルー）と Windows 7（Windows 7 ベーシック）のセッション（96 DPI、既定の寸法）で、8 種類の窓の当たり判定の地図（全部の画素）と `GetTitleBarInfo` のタイトル バーが実機と同じか（`uxtheme-themed-frame-hit-test`。PASS/FAIL。1 分ほどかかる） |
| `tests/frame-metrics.c` | どのセッションでも（96 DPI、既定の寸法）、プログラムの読む枠の寸法（SM_CXFRAME、SM_CXPADDEDBORDER、`NONCLIENTMETRICS` の枠）と窓の枠の太さ。Windows 7 では 4.0 向け（`frame-metrics4-test.exe`）と 6.1 向け（`frame-metrics6-test.exe`）で実機と同じ値か、ベーシックとクラシックで（`win32u-uxtheme-win7-metrics-as-given`。PASS/FAIL） |
| `tests/propsheet-actctx.c` | PSP_USEFUSIONCONTEXT のページを、その activation context の中で作る（`comctl32-propsheet-fusion-context`。PASS/FAIL） |
| `tests/gs-base.c [回数]` | %gs に null のセレクタを読み込んだ後もシステム コールが動く（`ntdll-gsbase-restored`。FSGSBASE の無い CPU で意味があります。PASS/FAIL） |
| `tests/wallpaper-style.c [X Y]` | 画面のプロパティと同じく壁紙の位置だけを変え、画面の画素ですぐ変わったかを見る（`win32u-external-shell-wallpaper-change`。XP のセッションで、画面より小さい壁紙のとき。PASS/FAIL） |
| `tests/jet.c [FILE.mdb]` | XP の Jet 4.0 と MDAC（ADOX と ADO）で .mdb を作り、書いて読み戻す（32bit。`--read FILE` で既存の表の行を数えます。終了コード 0 で PASS） |
| `tests/midi-synth.c [--hold N]` | ソフト シンセ（`winmm-drivers32-midi` と `swsynth.dll`）と MIDI マッパーで和音、GS の音色、ドラム、SysEx を鳴らす（項目ごとに PASS/FAIL。XP でも動きます。Windows 7 のセッションでは 64bit（`MINGW_CC=x86_64-w64-mingw32-gcc`）でも試します） |
| `tests/hung-window.c MODE [秒] [題名]` | 応答しなくなるプログラム（すぐ、クリックで、キーで、ドラッグ中、メニューを開いたまま、閉じるよう頼まれたとき、モーダルのダイアログを出して）を、指定の秒数かずっと。タスクバー、Alt+Tab、ゴーストの窓、「プログラムの終了」を試します（[architecture.md](architecture.md) の「応答しないプログラム」） |
| `tests/alt-tab.c` | 動いているセッションで、proxy の Alt+Tab の決まり（モーダルのダイアログ、隠れた持ち主、ツール ウィンドウ）を試す窓。どれが一覧に出るかは先頭に書いてあります |
| `tests/wine_restore.py` | Win32 から最小化して元に戻した Wine の窓が、もう一度表示される（`WINE` と `WINEPREFIX` を渡します） |
| `tests/win7_sounds.py ASSETS` | Windows 7 の取り出し（`w4w extract-win7` の出力）に、セッションと MessageBeep が鳴らすイベントの音（`registry-sounds.reg` の `.Current` と `media/` のファイル）がある |
| `tests/win7_cursors.py ASSETS` | Windows 7 の取り出しに、「マウスのプロパティ」が並べる 12 のポインターの配色（`registry-cursors.reg` の `Control Panel\Cursors\Schemes`）と、それが指す `cursors/` のファイルがある |
| `tests/path-valid-char.c` | `PathIsValidCharA`・`PathIsValidCharW` の答えを、文字 0〜126 と 127・128・200・255・256・65535 について、クラス 0 と全部のビットで書き出す（`kernelbase-PathIsValidChar-letters`。Windows でも動きます。Windows 8.1 の出力と同じなら正常） |
| `tests/safe-boot-mode.c [null]` | `GetOsSafeBootMode` を kernel32 と kernelbase のどちらが持つかと、12345 を入れた変数で呼んだ答えを書き出す（`kernelbase-GetOsSafeBootMode`。Windows でも動きます。`null` を付けると NULL で呼ぶ（Windows 8.1 では落ちる）。Windows 8.1 の出力と同じなら正常） |
| `tests/property-bag-read-dword.c` | 自前のプロパティ バッグで `PSPropertyBag_ReadDWORD` を 12 通りの答えで呼び、`Read` に渡された名前、VARIANT の型、エラー ログと、返り値と値を書き出す（`propsys-PSPropertyBag_ReadDWORD`。Windows でも動きます。Windows 8.1 の出力と同じなら正常） |
| `tests/property-bag-dword-types.c` | 30 通りの VARIANT について、`PSPropertyBag_ReadDWORD`、`VariantToUInt32`、`PropVariantToUInt32`、`VariantChangeType` の答えを並べて書き出す（`propsys-PSPropertyBag_ReadDWORD`。Windows でも動きます。Wine の `VariantToUInt32` はスタブなので、Wine では呼ばない。ReadDWORD と VariantChangeType の列が Windows 8.1 と同じなら正常） |
| `tests/release_tag.py` | 導入の手順（README.md、INSTALL.md と英語版）が、すべて同じ、最新か出すところのリリースのタグを指す |
| `tests/bridge_integration.py` | WM と proxy と XP のシェル |
| `tests/native_frames.py` | Linux のウィンドウの XP の枠（Luna とクラシック） |
| `tests/xterm_redraw.py`, `tests/wm_latency.py` | 再描画と遅れ |
| `tests/wayland_compositor.py` | Wayland のセッションの labwc を Wine なしで（入れ子、倍率 1.5）: X の空間、作業領域、IPC、枠の対応、重なり順（キーやクリックで並べ直さないことも）、最大化、最前面。`DISPLAY`（Xvfb）と `LABWC` を渡します |
| `tests/tray_host.py` | トレイの仲介（StatusNotifierItem と XEmbed。libappindicator のオブジェクト パスの登録、通知と対応させる PID と Id も） |
| `tests/tray_takeover.py` | 終わったセッションの tray から watcher と登録済みの項目を引き継ぐこと、まだ動いているセッションの tray には譲ること |
| `tests/notifications.py` | 通知の仲介（libnotify の `org.freedesktop.Notifications`: markup、アプリのアイコンと通知の画像、送り主の PID、操作、timeout、`CloseNotification`、`*.notify` のコマンド） |
| `tests/linux_apps.py` | Linux のアプリのスタートメニュー |
| `tests/update_media.py` | 新しいバージョンが ISO のファイルを追加で使うのに、ISO が前回の場所に無いとき、`setup.sh` が何も変えずに止まり、設定ツールからの更新ではソースも元のバージョンに戻る。`--boot-screen` を使えるシェルと、2000 と 7 の起動画面に ISO が要ること（7 は `--boot-screen` が無ければ要らないこと）（仮のリポジトリ。sudo は必ず失敗させる） |
| `tests/all_users.py` | すべてのユーザー用のインストール: `scripts/system-install.sh` のコピーと古いものの削除、`setup.sh` のオプション、`win4wine-wine` がシェルごとのインストールに渡すこと（仮のフォルダー。root は要らない） |
| `tests/setup_tool.py` | win4wine の設定の Linux 側: 更新、シェルの追加と切り替え（ログイン画面が入っていないシェルへの切り替えを含む）、起動画面のシェルの印（`win4wine-setup-root boot-screen`）、中断、1 日 1 回の確認（仮のリポジトリと `setup.sh`、root の代わりの `WIN4WINE_TEST_ROOT`） |
| `tests/chosen_picture.py` | ようこそ画面が、誰でも書けるフォルダから利用者の画像として受け取るファイル（`greeter/welcome.c`。本人の 48x48・24 ビットのビットマップだけ） |
| `tests/account_setup.py` | root の補助プログラムと polkit のアクションの導入と削除 |
| `tests/recovery_integration.py CONFIG.json` | シェルが落ちたときの切り替え |
| `tests/reactos_session.py CONFIG.json` | ReactOS のシェルのセッション: タスクバーとデスクトップ、`explorer.exe` で開くフォルダ（`explorer-external-folder-shell`）、ログオフ（`user32-external-session-request`） |
| `tests/greeter_session.py` | ログイン画面が始めるセッション: 画面のシェルのもの。X11 と Wayland は前に使った方（python3-gi-cairo が要ります） |
| `tests/reactos_greeter.py ASSETS [OUTDIR]` | ReactOS のログイン画面の配置（英語と日本語）、ロック画面の長い名前（枠と欄の外に描かないこと）、起動・ログオフの画面（`greeter/ros-splash.c`）と、Xvfb と LightDM の代わり（`WIN4WINE_GREETER_FAKE`）で動かしたグリーター（`greeter/reactos-greeter.c`）のキーボード・マウス・パスワード・シャットダウン。ASSETS は `w4w extract-reactos` が取り出したもの |
| `tests/passwd.py` | クラシック ログオンの「パスワードの変更」が `passwd` の質問に答える順（`greeter/passwd.c`。今のパスワードがないアカウント、やり直しの質問）を、`passwd` の代わりを使って |
| `tests/textedit.py` | ログオン画面とロック画面の入力欄の Ctrl+Z（`greeter/textedit.c`）: パスワード欄では、`--retain-xp-insecure-behaviors` のときだけ元に戻ること |
| `tests/last_picture.py` | X サーバーの切り替えの間に残す絵の帯（`greeter/last-picture.c --display`）: 渡された帯そのものを、ほかのプログラムと同じ時計で流すこと。Xvfb と python-xlib とユーザー名前空間が要ります |
| `tests/xp_classic.py` | XP のクラシック ログオン（`greeter/w2kdialog.c` の XP の配置、`w2k-splash --xp`、`shell-lock --shell xp`）と XP、Windows 2000、Windows 7 の起動画面の道具（`boot/boot-art.c`）を、作った資源ファイル（`tests/lib/fake_xp.py`）で。Windows のファイルは要りません（[xp-classic-boot.md](xp-classic-boot.md)） |
| `tests/boot_install.py` | `boot/install.sh` を一時フォルダで、sudo・Plymouth・initramfs の道具の代わりを使って。XP、Windows 7、Windows 2000 の画面がそれぞれ入ること、以前のテーマからの移行、作り直しに失敗したときに前のテーマに戻ること、戻すのに失敗してもやり直せること、dracut と mkinitcpio の両方があるとき。root も Windows のファイルも要りません |
| `tests/win7_greeter.py ASSETS [OUTDIR]` | Windows 7 のログオン画面の配置（`greeter/w7logon.c`、1024x768 と 1280x800 の実測値）、起動・ログオフの画面（`greeter/w7-splash.c`。起動画面のテーマに渡す回る印の絵も）、Xvfb と LightDM の代わりで動かしたグリーター（`greeter/win7-greeter.c`）の利用者の一覧（多いときのスクロールも）・キーボード・マウス・パスワード・ユーザーの切り替え・シャットダウンのメニュー。ASSETS は `w4w extract-win7` が取り出したもの |
| `tests/shell_lock.py WIN7_ASSETS REACTOS_ASSETS` | Windows 7 と ReactOS のロック画面（`greeter/shell-lock.c`）の各状態の絵（X なし）と、ファイルや PAM の設定がないときの終了コード |
| `tests/greeter_layout.py ASSETS`, `tests/cursor_theme.py ASSETS` | ようこそ画面の配置（96・120・144 DPI）、カーソル（32 と 64） |
| `xvfb-run -a python3 tests/xsettings.py` | セッションの XSETTINGS（カーソルテーマ、GTK の倍率）。GTK 3 の Python バインディングがあれば、settings.ini より XSETTINGS が優先されること。`session/xsettings.c` をその場でライブラリにビルドして ctypes で呼びます（`tests/c_build.py`。gcc、pkg-config と開発用のファイルが要ります）。`tests/screen_guard.py`（`screen.c`）、`tests/logoff.py`（`logoff.c`）、`tests/dpi_settings.py`（`dpi.c`）も同じです |
| `tests/session_wine.py` | セッションの端末からの `win4wine-wine` が、`PATH` の先頭に別の `wine` があっても、セッションの Wine を環境を変えずに起動する（仮の Wine と設定で） |
| `tests/font_parser.py`, `tests/workarea.py`, `tests/dpi_settings.py`, `tests/box64_wine.py` | 単体の試験 |
| `cd w4w && go test ./...` | `w4w` の単体の試験。Wine は使わず、偽の `wine`（`internal/testkit`）が受けた引数と .reg を確かめます: registry profile の言語ごとの値（`internal/registry`）、取り出したファイルの言語の判断（`internal/media`）、新しい prefix のフォントの設定と `w4w display`（`internal/create`、`internal/display`）、ReactOS の DLL のバイトの直しと設定画面の初めの値（`internal/reactos`。リリースのファイルを使う試験は `.local/assets-reactos` か `W4W_REACTOS_ASSETS` が無ければ飛ばします）、Windows 7 のインターフェイスのプロキシ（`internal/win7`）、パッチの適用と、`wine/patches` の `series`・ファイル・`docs/patches.md` の表の食い違い（`internal/patchstate`）、共有の権限（`internal/sharerights`）、変わっていないファイルの記録（`internal/samefile`）など |
| `tests/xp_language.py [ja=ASSETS] [en=ASSETS] [de=ASSETS]` | 取り出したファイルの言語を `w4w media` が正しく判断するか。ASSETS が無ければ飛ばします |
| `tests/extraction_integration.py [ASSETS]` | `w4w extract` でインストール済みの Windows ディレクトリから取り出す（ASSETS が無ければ飛ばします） |
| `tests/removable.py`, `tests/iso_mount.py`, `tests/smb_connect.py`, `tests/smb_share.py`, `tests/netdrive_watch.py`, `tests/network_places.py`, `tests/samba_setup.py`, `tests/account*.py`, `tests/polkit_agent.py`, `tests/permission_prompt.py ASSETS...` と `tests/permission_drive.py ASSETS`（管理者のパスワードの画面 `greeter/permission.c`。前者は描く内容を XP・ReactOS・Windows 7 の展開先ごとに、後者は入力と polkit の補助プログラムとのやり取りを、どちらも X なしで）, `tests/screen_guard.py`, `tests/logind_watch.py`, `tests/brightness.py`, `tests/logoff.py`, `tests/posix_acl.py`, `tests/wine_dacl.py`, `tests/dacl_backup.py`, `tests/linuxcols.py`, `tests/keyboard.py`, `tests/shell_verbs.py`, `tests/settings_helper.py`, `tests/wifi_connect.py`（XP と Windows 2000 の通知領域の無線ネットワークの接続・切断。`settings wifi-connect` など。にせの nmcli で） | LunaticOS から入った部分の単体の試験（`shell-verbs` は ReactOS と Windows 7 のシェルの右クリックの項目）。Wine も root も使わず、偽のコマンドと作った prefix で動きます（`tests/idle_watch.py BINARY` は Xvfb で `session/idle-watch.c` を、`tests/tray_host.py` と `tests/tray_takeover.py` と `tests/notifications.py` は `dbus-run-session` の中で）。C のプログラム（`removable`、`network-places`、`netdrive-watch`、`polkit-agent`、`logind-watch`、`brightness`、`linux-apps-watch`、`iso-mount`、`shell-verbs`、`network-shortcuts`、`smb-connect`、`smb-share`、`account`、`win4wine-account`、`account-setup`、`samba-setup`）の試験は、`.local/bridge` にビルドしたものを、私用の D-Bus に立てた UDisks2、Avahi、polkitd、logind の代役などに対して動かします |
| `tests/file_acl.py`, `tests/netbrowse.c`, `tests/netdrive.c`, `tests/netshare.c`, `tests/print-*.c`, `tests/cups-calls.c` | アクセス権、ネットワーク、プリンタのプローブ。XP のセッションと、決まった共有とパスワードの Samba のサーバーや CUPS のキューが要るものがあります（それぞれの先頭に書いてあります）。アクセス権を変えるものは、コンテナか仮想マシンで動かします |
| `tests/computer-name.c` | XP の「コンピュータ名」タブが確かめる名前（`NetValidateName`、`I_NetNameValidate`、`DnsNameCompareEx_W`）とワークグループを、XP SP3 で測った答えと比べます（`dlls-computer-name-to-linux`）。XP でも PASS になります |
| `tests/list-view-classes.c` | リスト ビューを持つプログラムの「開く」に一覧が出ること。リスト ビューとダイアログの、どちらを先に作っても動くこと（`user32-external-win7-control-class-version`。FAIL が無ければ正常） |
| `tests/*.c` | 公開 API のプローブ。同じものを Wine と実際の XP で動かして数値を比べます（DPI は `dpi-metrics.c`、`char-widths-dpi.c`、`caption-glyph-dpi.c`、`text-bits-dpi.c`。引き伸ばすプログラムの見分けは、シェルのフォルダーの外と中で `dpi-stretch.c`） |

## ウィンドウの中で試す（`xp.sh`）

Arch / CachyOS などで、いま使っているデスクトップ（KDE など）を離れずに XP のセッションを試すための入口です。
システムのファイルには触れません（必要なパッケージは足りないときに表示します）。

```sh
./xp.sh setup /path/to/WindowsXP-SP3.iso   # Wine、bridge、取り出し、prefix（setup.sh と同じ .local/ に作る）
./xp.sh run 1280x800                       # Xephyr の窓の中で本物のセッション（.local/bridge/supervisor）を動かす
./xp.sh log proxy                          # 動いているセッションのログ（既定は xp-shell）
./xp.sh kill                               # セッションと prefix のプロセスを止める
```

`run` のセッションは自分の D-Bus で動き（トレイの仲介がデスクトップの StatusNotifierWatcher を取らない）、スタートメニューの
「終了」はその窓のセッションを終えるだけです（`shutdown_command` を `true` にします）。`XP_PREFIX`、`XP_LOG`、`XP_DISPLAY`、
`XP_WINEDEBUG` で、別の prefix、ログの場所、X のディスプレイ、Wine のデバッグ チャンネルを選べます。

## 手作業での導入

`setup.sh` を使わずに入れるときは、Wine、bridge、取り出したファイル、prefix を上と同じに作り、`~/.config/win4wine/session.json` を
書いてください（キーは [setup.md](setup.md#設定ファイル)）。

```sh
./session/install.sh                         # /usr/local/bin/xp-shell-session と xsessions の登録
./session/install.sh --wayland .local/labwc-install/bin/labwc   # 任意: Wayland のセッションも（labwc は wayland/build.sh で）
./greeter/install.sh /absolute/path/assets   # 任意: ようこそ画面
```

`session/install.sh` が入れる起動用のスクリプトはこのチェックアウトを指すので、チェックアウトを移したら入れ直してください。

## リリース

リリースはタグ（`vX.Y.Z`）と GitHub の Releases です。master は開発中で、利用者にはタグを入れてもらいます。

1. README.md、INSTALL.md、`.github/readme/README.ja.md`、`.github/readme/INSTALL.en.md` の `git clone --branch` と
   `git checkout` のタグを新しいバージョンにし、コミットします（`tests/release_tag.py` が、4 つがそろっていて、最新のタグより
   古くないことを確かめます）。
2. そのコミットに注釈付きのタグを付けて push し、Releases を作ります。

## 既存の環境を更新する

1. セッションを止め、wineserver が終わったことを確かめます。
2. Wine の install を入れ替えます。
3. `.local/bin/w4w stage --wine "$WINE" "$WINEPREFIX"` を実行します。wine.inf の更新を見て wineboot、XP の COM の再登録、
   registry profile の適用、XP の DLL の配置を行います。セッションの起動時にも自動で動きます。
   wineboot による prefix の更新は 1 回だけです。更新のあいだ `.update-timestamp` は `disable:w4w-update` になり（Wine が自分で更新を始めません）、
   終わってから wine.inf の時刻が入ります。途中で止まった更新は、次の stage がやり直します（`w4w/internal/shellprefix` の `UpdateWine`）。
4. `bridge-wm/build.sh` で bridge を作り直し、セッションを起動し直します。

見た目と DPI は、セッションを止めてから `.local/bin/w4w display --theme luna|classic --menu xp|classic --dpi N` で変えます（`--theme` は XP のテーマと同じく壁紙も変えます。classic はなし、luna は Bliss）。N は XP と
同じく 96（通常）、120（大きいサイズ）、またはカスタムの 19〜480 です。DPI に対応していないアプリの引き伸ばしは `--scaling auto|off`、1 つだけなら `--scaling off --program NAME.exe`（`on`、`auto` も）です（AppCompatFlags の Layers）。セッションは同じ DPI を Linux のアプリにも渡します
（`Xft.dpi`、fontconfig、カーソルの大きさ、Qt 5 の拡大、192 以上では GTK の倍率。`session/dpi.c`、`session/xsettings.c`）。Wayland では出力の倍率も合わせます。ようこそ画面の DPI は
`/etc/win4wine/greeter.json` の `"dpi"` で決めます（XP でもマシン全体の設定です）。

## 既存の XP のハイブから取り込む

ハイブは読み取り専用で読んで変換します（`w4w hive-to-reg`。hivex は使いません）。名前空間の CLSID と NLS の限られた値だけを扱い、サービス、ドライバ、
ログオン、製品情報は移しません。

```sh
.local/bin/w4w hive-to-reg --software .../SOFTWARE --system .../SYSTEM --output .local/shell-hive.reg
```
