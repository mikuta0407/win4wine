# Windows 2000 のシェル（試作）

利用者の Windows 2000 SP4 のメディアから、Windows 2000 Professional の `explorer.exe` とその周りの DLL を取り出し、
XP のシェルの代わりに動かすセッションです。XP のシェルと同じ Wine、同じ bridge（ウィンドウマネージャー、代理ウィンドウ、
トレイ）、同じ supervisor で動きます。

yuyukkuri さんの PR #14（Windows 2000 のシェル）を引き継ぎ、今の master の作り（C のセッション、1 本のパッチ列と
`WIN4WINE_SHELL=win2k` での切り替え）に合わせて移したものです。取り出し（`w4w extract-win2k`）、prefix
（`w4w win2k`、`prefix/win2k-defaults.c`）と Wine のパッチの多くは、PR のものを元にしています。

```sh
scripts/setup.sh --shell win2k --media <Windows 2000 SP4 の ISO かインストール済みの WINNT フォルダ> [--greeter] [--wayland]
```

ログイン画面でセッション「**Windows 2000 Shell (Wine, X11)**」を選びます。ほかのシェルも入れてあれば、セッションが並びます。
`--greeter` を付けると、LightDM のログイン画面が Windows 2000 のログオン画面になり、そのまま Windows 2000 のシェルに
ログインします（下の「ログオン画面とロック」）。

## メディア

Windows 2000 Professional SP4（SP4 を統合したもの）の ISO か、インストール済みの Windows のフォルダを使います。
`w4w extract-win2k` は `I386` の圧縮されたファイルを展開し、`TXTSETUP.SIF` と `LAYOUT.INF` の名前でシェルが使うものだけを
`.local/assets-win2k` に取り出します。何もダウンロードしません。言語はメディアから決まります（日本語と英語）。

非公式の拡張カーネルを統合したメディアは使えません。更新された DLL が、メディアに無い DLL（`SETUPXPI.dll` など）を
インポートしていて、prefix を作るときの登録が失敗します。

## 今できること

- デスクトップ、タスク バー、スタート メニュー（プログラム、管理ツール、設定、検索、ファイル名を指定して実行、シャットダウン）、
  クイック起動、フォルダのウィンドウ、マイ コンピュータ
- コントロール パネルのアプレット（画面、マウス、地域のオプション、システム、電源オプションなど）。Windows 2000 の shell32 で動きます
  （Wine `rundll32-shell32-entry-points`）。電源オプションの「モニタの電源を切る」「システム スタンバイ」は XP と同じく Linux に効きます（Wine `kernelbase-win2k-console-session`、`dlls-power-options-to-linux`）
- Linux に届く設定: 日付と時刻とタイム ゾーン（Wine `dlls-date-time-to-linux`）、コンピュータ名（「システムのプロパティ」の「ネットワーク ID」の
  「プロパティ」。Linux のホスト名を変え、管理者の許可を求めます。Wine `dlls-computer-name-to-linux`）、画面の解像度、マウスとキーボード、電源オプション、
  音量（「ボリューム コントロール」と「サウンドとマルチメディア」が Linux の音量とミュートを示し、変える。Wine `dlls-sound-volume-to-linux`）
- マウスのポインタのデザイン（Windows 2000 の 8 つ。選ぶと起動中のプログラムのポインタもすぐ変わる。Wine `user32-win7-pointer-scheme`）、
  スクリーン セーバーとそのプレビュー（Wine `winex11-external-screen-saver-setting`、`win32u-win7-other-process-children`）。Windows 2000 のセットアップが入れる 10 個（3D 迷路、3D パイプ、
  3D フラワーボックスなど。メディアから。3D パイプの描画は Wine `opengl32-single-buffered-front-present`）
- 「画面のプロパティ」の「デザイン」: Windows 2000 の 36 の配色（セットアップの `hivedef.inf` から）。見本は選んだ配色で描かれ
  （Wine `win32u-sys-colors-temp`）、適用するとタスク バーやデスクトップなど起動中のプログラムもすぐ変わります（Wine `win32u-win7-reload-sys-colors`）。既定の
  「Windows スタンダード」で言語の警告は出ません（Wine `win32u-enumerate-linked-charsets`）。日本語の配色のフォントは、`hivedef.inf` では
  Tahoma（8 ポイント）のままで、Wine では小さい別の字体になるので、同じ `hivedef.inf` の日本語の既定と同じ MS UI Gothic 9 ポイントにしています。視覚効果は Windows 2000 の既定（フラットでないメニュー バー）
- 「ファイル名を指定して実行」の `control` と `control printers` が Windows 2000 のコントロール パネルとプリンタのフォルダを、
  `control desk.cpl` などが Windows 2000 のアプレットを開きます（Wine `control-external-shell-folders`）。最小化・最大化のアニメーション（Wine `user32-external-xp-caption-animation`）、
  ブリーフケース（Wine `ntdll-external-xp-readonly-folders`）、ストリームの名前のファイルを作らない（Wine `ntdll-external-xp-no-stream-files`）は XP と同じです
- ダイアログの部品の説明: 部品を右クリックして「ヘルプ」、または F1 で、メディアのヘルプファイル（`windows\help`）の説明を吹き出しで出します
  （XP と同じ Wine `user32-winhlp32-context-popups`）
- 「ユーザーとパスワード」: Linux のユーザーとグループ（Administrators は sudo などの管理者）を出し、追加、削除、
  フル ネームと説明、グループ メンバシップ、パスワードの設定が Linux に届きます（管理者の許可を求めます）。XP の
  「ユーザー アカウント」と同じ仕組みです（Wine `netapi32-local-accounts` のアカウントの提供者と `session/account.c`）
- マウスとキーボードの「ハードウェア」タブ: Linux のマウスとキーボードを、メディアの msmouse.inf・keyboard.inf・input.inf と
  照らしたデバイスとして出し、プロパティ（全般、ドライバ）も開きます（XP と同じ Wine `setupapi-input-devices`）
- 「ネットワークとダイヤルアップ接続」（コントロール パネル、スタート メニューの「設定」、アクセサリの「通信」）:
  Linux の Ethernet と無線のインターフェイスが「ローカル エリア接続」として並び（Wine `setupapi-win2k-connection-name`）、「状態」（接続時間、速度、
  バイト数。Wine `ndis-query-selected-stats`）、「無効にする」「有効にする」、「プロパティ」で Windows 2000 の既定の構成要素（Microsoft ネットワーク用
  クライアント、ファイルとプリンタ共有、TCP/IP。メディアの INF から）を出します。TCP/IP の IP アドレスと DNS は Linux の
  値を示し、変えると Linux（NetworkManager）に届きます（XP と同じ Wine `setupapi-reactos-network-adapters`、`setupapi-win7-network-components`、`setupapi-xp-network-adapters`、`netman-xp-connections`）。接続の共有と新しい接続の
  作成（ダイヤルアップ）は、Windows 2000 自身のポリシー（`NC_ShowSharedAccessUi`、`NC_NewConnectionWizard`）で出しません
- 外字エディタ（アクセサリ）: 描いた文字を保存でき（`EUDC.TTE`）、ほかのプログラムの文字の中にも出ます（Wine `gdi32-eudc`、`win32u-eudc-glyph-substitution`、
  PR の `gdi32-uniscribe-fallback-baseline`、`user32-mui-icons`、`uxtheme-v4-documentation`）。XP と Windows 7 のセッションにも同じものがあります
- ネットワーク ドライブ: 「ネットワーク ドライブの割り当て」（Windows 2000 の画面）で Samba の共有をつなぎ（XP と同じ
  `linuxnp.dll` と gvfs、Wine の `mpr-persistent-connections`、`mpr-external-connect-dialogs`、`credui-credential-control`、`mpr-network-browsing`）、ドライブの右クリックの「切断」で外します。「ログオン時に再接続する」のドライブは
  ログオンでつなぎ直し、相手が応答しない間は外します（`netdrive-watch`）。「ツール」の「ネットワーク ドライブの切断」の
  一覧の画面はありません（Windows 2000 の mprui.dll に、Wine から呼べる形の関数がありません）
- マイ ネットワーク: LAN の Web ページ・プリンタ・SSH・共有のあるコンピュータのショートカットを置き（XP と同じ
  `network-places`。Avahi と UPnP）、Web ページは Linux のブラウザで開きます
- Web 表示: フォルダの窓の左の欄（説明、関連項目、ドライブの容量の円グラフ）を Windows 2000 の mshtml.dll で出します
  （w2k-explorer.exe だけがメディアの HTML エンジンを読み、ほかのプログラムには mshtml がありません）
- エクスプローラ バー: 「フォルダ」（フォルダのツリー）、「お気に入り」、「履歴」（「今日」など）を、メディアの Internet Explorer 6 の
  shdocvw.dll で出します
- 検索: ファイル名と含まれる文字列での検索、検索結果のフォルダ、コンピュータの検索。スタート メニューの「検索」、F3、フォルダの窓の
  「検索」から使います。クラスとメニューの登録は、メディアの shell32.dll、browseui.dll、shdocvw.dll の登録データから入れます。
  文字列は実機と同じくファイルの中身をそのまま探すので、UTF-16 のテキストや、タグで分かれた HTML の語は見つかりません
- ファイルの種類: Wine が登録しない拡張子を、メディアの HIVECLS.INF と mshtml.dll の登録データから入れます（prefix にある
  関連付けは変えません。Wine の英語の種類の名前は Windows 2000 のものにします）。画像は BMP がペイント、TIFF がイメージング、GIF・JPEG・PNG が Web ページと同じく Linux の既定の
  アプリ、音声と動画は Windows Media Player で開きます
- 画面のプロパティの「効果」タブ（デスクトップのアイコン、視覚効果）と、「設定」の「詳細」の「アダプタ」「モニタ」
  「トラブルシューティング」（Windows 2000 の plustab.dll、deskadp.dll、deskmon.dll、deskperf.dll）
- 画面のプロパティの「設定」の「詳細」の「フォント サイズ」: 「小さいフォント」と「大きいフォント」（メディアの font.inf）。
  変えると Windows 2000 と同じく「既存のファイルを使いますか?」と聞き（Wine `setupapi-win2k-disk-prompts`）、次のログオンからタイトル バー、
  メニュー、フォント、システムのフォント（120 DPI のビットマップ フォント）が実機の 120 DPI と同じになります（Wine `win32u-external-xp-dpi`、`setupapi-addreg-view-flags`）
- スクロール バーの角のサイズ グリップ（Windows 2000 と同じ形。ドラッグで窓の大きさを変えます。Wine `win32u-scroll-corner-size-grip`）
- 自動再生: CD とディスク イメージの autorun.inf を Windows 2000 と同じく実行します（ダイアログはありません。
  Shift で飛ばせ、NoDriveTypeAutoRun の CD-ROM のビットと Cdrom サービスの Autorun に従います。
  `autoplay.exe --watch`。Windows 2000 の Explorer は Wine のドライブからは AutoRun を取りません）
- 共有: フォルダとドライブの「共有」タブ（Windows 2000 の ntshrui.dll）で、Samba の共有を作り・外します（XP と同じ
  `linuxshare.dll` と `smb-share`。Wine `netapi32-local-shares`、`hnetcfg-no-firewall-services`、`advapi32-effective-rights`）。新しい共有は XP と同じく Everyone の読み取りです
- 通知領域: Windows 2000 の stobject.dll の音量のアイコン（クリックで音量とミュート。Linux の音量に届きます。Wine
  `winmm-preferred-device-init`）、電源のアイコン（バッテリがあるか「アイコンをタスク バーに常に表示する」のとき）、ネットワーク接続のアイコン
  （接続の「接続時にタスク バーにアイコンを表示する」。切り替えるとすぐ出入りします。Wine `netman-xp-connections`）。どれも Windows 2000
  と同じ既定です
- 起動と終了の音（Windows 2000 の「Windows の起動」と「Windows の終了」。ログオフでも「Windows の終了」）、メッセージ
  ボックスの音（Wine `message-beep-sound-scheme`、`winmm-expand-sound-paths`）、入力言語（Wine `win32u-external-input-languages`）、Linux のアプリのスタート メニュー、セッションの外からの
  `win4wine-wine`

## ログオン画面とロック

どれも Windows 2000 の `msgina.dll` のダイアログ（テンプレート、バナーのビットマップ、文字列）と `winlogon.exe` の
文字列を実行時に読んで、C で描きます（`greeter/w2kdialog.c`）。並べ方とフォントは、yuyukkuri さんが PR #14 で本物の
Windows 2000 で測った規則（`greeter/w2kdialog.py`）を移したもので、ログオン、シャットダウン、お待ちください、
Windows のセキュリティ、ログオフの各ダイアログは PR の Python の絵と 1 ピクセルまで同じです。
部品の位置はメディアの言語のテンプレートから決めます。英語版のログオンのダイアログは、GUIdebook の本物の画面写真と比べて合わせました。

- **ログオン画面**（`greeter/win2k-greeter.c`、`greeter/install.sh --win2k`）: 「Windows へログオン」のダイアログが
  最初から出て、この画面から前回ログオンしたユーザーの名前が入り、パスワードの欄に入力できます。「オプション」で広がり、「シャットダウン」で
  シャットダウン、再起動、スタンバイ（休止状態）を選べます。パスワードが違うと msgina のメッセージが出て、
  閉じるまで後ろのダイアログは無効（灰色）のままです。パスワードの欄はメッセージを閉じたときに空になります。
  `setup.sh --ctrl-alt-del`（XP のクラシック ログオンと共通の設定。`/etc/win4wine/win2k-greeter.json` の
  `"ctrl_alt_del": true`）で、先に「Ctrl+Alt+Del キーを押してログオンしてください」を出します（既定は出さない。
  DisableCAD の Windows 2000 と同じ）。そのときは「キャンセル」でそこへ戻れます。「ヘルプ」のリンクは、キーの押し方を
  アニメーションで見せる「ログオンのヘルプ」を開きます（XP のクラシック ログオンと共通）。
  ダイアログとメッセージはタイトルバーのドラッグで動かせます（ロックと Windows のセキュリティも同じ）。枠は掴めず、
  「Windows のシャットダウン」は動きません。ログオンのダイアログは「Windows へようこそ」のあった所に出て、ほかは
  いつも決まった所に出ます。「オプション」で畳んでも広げても、ダイアログの上端は変わりません。
  メッセージは XP と同じ大きさと位置で、アイコン（`user32.dll` から。無ければ自前の三角）と閉じるボタンが付きます。
  ログオフのダイアログにも閉じるボタンがあり、アイコンは 48 ピクセルです。開いたダイアログの後ろには、
  元のダイアログが灰色のタイトルで見えます（どれも Windows 2000 SP4 の英語版、640x480 で測りました。
  日本語版は行の高さだけ PR #14 の値のままで、畳んだときの位置は英語版からの推定です）。
  パスワードの確認中はダイアログが無効になり、バナーの下の帯が流れます（Windows 2000 SP4 で確認）。正しければすぐに
  「個人設定を適用しています...」の状態ダイアログになり、セッションの起動画面（`w2k-splash`）が同じダイアログを引き継ぐまで
  帯が流れます（XP の「Loading your personal settings...」は Windows 2000 では見られませんでした。仕組みは XP の
  クラシック ログオンと共通の `win2k-greeter --moving-strip ASSETS LANG` と `greeter/w2kdialog.c` の `w2k_logon_line()`）。
  帯は 20 ms ごとに 5 ピクセル動きます（VirtualBox の SP4 で測定。XP SP3 も同じ）。
  これらは、Windows の公開されたインターフェイス（Winlogon の通知パッケージ、資格情報マネージャの `NPLogonNotify`、
  MSV1_0 のサブ認証フィルタ）に登録した自作の小さな DLL で各段階を数秒ずつ止め、画面を撮って調べました。
- **起動と終了の画面**（`greeter/w2k-splash.c`）: 「お待ちください...」のダイアログで、帯が流れ、「個人設定を適用しています...」
  「ログオフ スクリプトを実行しています...」「設定を保存しています...」「Windows をシャットダウンしています...」を出します。設定を保存し終わるまで、後ろには
  ユーザーの壁紙が見えます（ログオンとログオフを Windows 2000 SP4 で確認。シャットダウンの行の後ろが青い画面なのは XP と同じにしたもので、
  Windows 2000 では速すぎて見られませんでした）。X サーバーが終わってからの帯は `greeter/last-picture.c` が動かします。
- **コンピュータの起動と終了の画面**（`boot/`、`setup.sh --shell win2k --boot-screen`、Plymouth）: `ntoskrnl.exe` のビットマップから作る
  起動画面と、終了時のダイアログです。起動画面は Windows 2000 SP4 を仮想マシンで測りました。640x480 の絵をモニターと同じく
  画面全体に引き伸ばし、帯（416〜425 行目）が 4 ピクセルずつ右へ流れ、進行状況のバーは 18 個のマスです（ここではバーは
  Plymouth の起動の進み具合で伸びます）。起動画面の後、ログオン画面が出るまでは起動中の状態ダイアログを
  出します（`greeter/last-picture.c`）。[詳細](xp-classic-boot.md#boot-and-shutdown-screens)（英語）。
- **画面のロック**（`greeter/shell-lock.c --shell win2k`）: Win+L、スクリーン セーバー、スリープからの復帰で
  「コンピュータのロック」、Ctrl+Alt+Del で「コンピュータのロックの解除」になります。パスワードは Linux のものです。
- **Ctrl+Alt+Del**（`greeter/win2k-security.c`）: セッションの中では「Windows のセキュリティ」が出ます。
  コンピュータのロック、ログオフ、シャットダウン（ログオフ、シャットダウン、再起動）、パスワードの変更（端末で `passwd`）、
  タスク マネージャ（Windows 2000 のもの）。X11 のセッションだけで、Wayland のセッションでは今までどおりタスク マネージャです。
- **管理者の許可**（`greeter/permission-w2k.c`）: Windows 2000 にこのダイアログは無いので、msgina の帯と
  Windows 2000 のクラシックの見た目で作った独自の配置です。

ロック中の 2 つのダイアログ（コンピュータのロック、ロックの解除）と許可のダイアログは、手元に Windows 2000 が無いので
測っていません。msgina のテンプレートと PR の規則から推した配置です（ロックの解除はドメインと「オプション」を除いた
畳んだ形）。英語のメディアは手元に無いので、英語の絵は確かめていません。

## まだ無いもの

- MIDI のファイル（`.mid`）の関連付け。Windows Media Player が使う Wine の DirectShow が MIDI を読めないので、登録していません
- フォントのファイル（`.ttf` など）を開く画面（`fontview.exe`）
- 画面のプロパティの「Web」タブ（shell32 の DeskHtmlExt）。登録すると Windows 2000 と同じく「背景」タブが shell32 のものに
  替わりますが、その「背景」が出ないので登録していません
- PR の文字の送り幅の Windows 2000 だけの違い（PR の `comctl32-propsheet-frame-own-context`、`user32-set-display-config`）と擬似の太字（`win32u-external-xp-simulated-bold`）。XP では Wine と同じ値で、
  Windows 2000 だけの違いは手元に Windows 2000 が無く確かめられないので入れていません

PR の X11 全体の改良と root で動く部分（Plymouth、音声の権限、設定の補助）は、この取り込みには含めていません。
