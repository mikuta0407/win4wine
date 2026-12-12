# Windows 2000 のシェル（試作）

利用者の Windows 2000 SP4 のメディアから、Windows 2000 Professional の `explorer.exe` とその周りの DLL を取り出し、
XP のシェルの代わりに動かすセッションです。XP のシェルと同じ Wine、同じ bridge（ウィンドウマネージャー、代理ウィンドウ、
トレイ）、同じ supervisor で動きます。

yuyukkuri さんの PR #14（Windows 2000 のシェル）を引き継ぎ、今の master の作り（C のセッション、1 本のパッチ列と
`WIN4WINE_SHELL=win2k` での切り替え）に合わせて移したものです。取り出し（`extract/win2k.py`）、prefix
（`prefix/win2k.py`、`prefix/win2k_defaults.py`、`prefix/win2k-defaults.c`）と Wine のパッチの多くは、PR のものを元にしています。

```sh
scripts/setup.sh --shell win2k --media <Windows 2000 SP4 の ISO かインストール済みの WINNT フォルダ> [--greeter] [--wayland]
```

ログイン画面でセッション「**Windows 2000 Shell (Wine, X11)**」を選びます。ほかのシェルも入れてあれば、セッションが並びます。
`--greeter` を付けると、LightDM のログイン画面が Windows 2000 のログオン画面になり、そのまま Windows 2000 のシェルに
ログインします（下の「ログオン画面とロック」）。

## メディア

Windows 2000 Professional SP4（SP4 を統合したもの）の ISO か、インストール済みの Windows のフォルダを使います。
`extract/win2k.py` は `I386` の圧縮されたファイルを展開し、`TXTSETUP.SIF` と `LAYOUT.INF` の名前でシェルが使うものだけを
`.local/assets-win2k` に取り出します。何もダウンロードしません。言語はメディアから決まります（日本語と英語）。

非公式の拡張カーネルを統合したメディアは使えません。更新された DLL が、メディアに無い DLL（`SETUPXPI.dll` など）を
インポートしていて、prefix を作るときの登録が失敗します。

## 今できること

- デスクトップ、タスク バー、スタート メニュー（プログラム、管理ツール、設定、検索、ファイル名を指定して実行、シャットダウン）、
  クイック起動、フォルダのウィンドウ、マイ コンピュータ
- コントロール パネルのアプレット（画面、マウス、地域のオプション、システム、電源オプションなど）。Windows 2000 の shell32 で動きます
  （Wine 0313）。電源オプションの「モニタの電源を切る」「システム スタンバイ」は XP と同じく Linux に効きます（Wine 0359、0252）
- 起動と終了の音（Windows 2000 の「Windows の起動」と「Windows の終了」。ログオフでも「Windows の終了」）、入力言語
  （Wine 0043）、Linux のアプリのスタート メニュー、セッションの外からの `win4wine-wine`

## ログオン画面とロック

どれも Windows 2000 の `msgina.dll` のダイアログ（テンプレート、バナーのビットマップ、文字列）と `winlogon.exe` の
文字列を実行時に読んで、C で描きます（`greeter/w2kdialog.c`）。並べ方とフォントは、yuyukkuri さんが PR #14 で本物の
Windows 2000 で測った規則（`greeter/w2kdialog.py`）を移したもので、ログオン、シャットダウン、お待ちください、
Windows のセキュリティ、ログオフの各ダイアログは PR の Python の絵と 1 ピクセルまで同じです。

- **ログオン画面**（`greeter/win2k-greeter.c`、`greeter/install.sh --win2k`）: 「Windows へログオン」のダイアログが
  最初から出て、最後のユーザーの名前が入り、パスワードの欄に入力できます。「オプション」で広がり、「シャットダウン」で
  シャットダウン、再起動、スタンバイ（休止状態）を選べます。パスワードが違うと msgina のメッセージが出ます。
  `/etc/win4wine/win2k-greeter.json` の `"ctrl_alt_del": true` で、先に「Ctrl+Alt+Del キーを押してログオンしてください」
  を出します（既定は出さない。DisableCAD の Windows 2000 と同じ）。
- **起動と終了の画面**（`greeter/w2k-splash.c`）: 「お待ちください...」のダイアログで、帯が流れ、「個人設定を適用しています...」
  「ログオフ スクリプトを実行しています...」「設定を保存しています...」「Windows をシャットダウンしています...」を出します。
- **画面のロック**（`greeter/shell-lock.c --shell win2k`）: Win+L、スクリーン セーバー、スリープからの復帰で
  「コンピュータのロック」、Ctrl+Alt+Del で「コンピュータのロックの解除」になります。パスワードは Linux のものです。
- **Ctrl+Alt+Del**（`greeter/win2k-security.c`）: セッションの中では「Windows のセキュリティ」が出ます。
  コンピュータのロック、ログオフ、シャットダウン（ログオフ、シャットダウン、再起動）、パスワードの変更（端末で `passwd`）、
  タスク マネージャ（Wine のもの）。X11 のセッションだけで、Wayland のセッションでは今までどおりタスク マネージャです。
- **管理者の許可**（`greeter/permission-w2k.c`）: Windows 2000 にこのダイアログは無いので、msgina の帯と
  Windows 2000 のクラシックの見た目で作った独自の配置です。

ロック中の 2 つのダイアログ（コンピュータのロック、ロックの解除）と許可のダイアログは、手元に Windows 2000 が無いので
測っていません。msgina のテンプレートと PR の規則から推した配置です（ロックの解除はドメインと「オプション」を除いた
畳んだ形）。英語のメディアは手元に無いので、英語の絵は確かめていません。

## まだ無いもの

- 通知領域の音量・電源・ネットワークのアイコン、PR の細かな見た目の修正（アイコンの縮小、キャプションのグラデーション、
  メニュー バー、文字の描画など）、Web 表示、EUDC

PR の X11 全体の改良と root で動く部分（Plymouth、音声の権限、設定の補助）は、この取り込みには含めていません。
