# Windows 2000 のシェル（試作）

利用者の Windows 2000 SP4 のメディアから、Windows 2000 Professional の `explorer.exe` とその周りの DLL を取り出し、
XP のシェルの代わりに動かすセッションです。XP のシェルと同じ Wine、同じ bridge（ウィンドウマネージャー、代理ウィンドウ、
トレイ）、同じ supervisor で動きます。

yuyukkuri さんの PR #14（Windows 2000 のシェル）を引き継ぎ、今の master の作り（C のセッション、1 本のパッチ列と
`WIN4WINE_SHELL=win2k` での切り替え）に合わせて移したものです。取り出し（`extract/win2k.py`）、prefix
（`prefix/win2k.py`、`prefix/win2k_defaults.py`、`prefix/win2k-defaults.c`）と Wine のパッチの多くは、PR のものを元にしています。

```sh
scripts/setup.sh --shell win2k --media <Windows 2000 SP4 の ISO かインストール済みの WINNT フォルダ> [--wayland]
```

ログイン画面でセッション「**Windows 2000 Shell (Wine, X11)**」を選びます。ほかのシェルも入れてあれば、セッションが並びます。

## メディア

Windows 2000 Professional SP4（SP4 を統合したもの）の ISO か、インストール済みの Windows のフォルダを使います。
`extract/win2k.py` は `I386` の圧縮されたファイルを展開し、`TXTSETUP.SIF` と `LAYOUT.INF` の名前でシェルが使うものだけを
`.local/assets-win2k` に取り出します。何もダウンロードしません。言語はメディアから決まります（日本語と英語）。

非公式の拡張カーネルを統合したメディアは使えません。更新された DLL が、メディアに無い DLL（`SETUPXPI.dll` など）を
インポートしていて、prefix を作るときの登録が失敗します。

## 今できること

- デスクトップ、タスク バー、スタート メニュー（プログラム、管理ツール、設定、検索、ファイル名を指定して実行、シャットダウン）、
  クイック起動、フォルダのウィンドウ、マイ コンピュータ
- コントロール パネルのアプレット（画面、マウス、地域のオプション、システムなど）。Windows 2000 の shell32 で動きます
  （Wine 0313）
- 起動と終了の音（Windows 2000 の「Windows の起動」と「Windows の終了」。ログオフでも「Windows の終了」）、入力言語
  （Wine 0043）、Linux のアプリのスタート メニュー、セッションの外からの `win4wine-wine`

## まだ無いもの

- ログオン画面、起動の画面、画面のロック、管理者の許可を求めるダイアログ（それぞれ Windows 2000 の見た目のものがまだ
  ありません。ロックと許可は今は働きません）
- 「電源オプション」。Windows 2000 の powercfg.cpl はカーネルの電源の設定（`NtPowerInformation`）を読むので、PR の
  ntdll の変更を移すまで一覧に出ません
- 通知領域の音量・電源・ネットワークのアイコン、PR の細かな見た目の修正（アイコンの縮小、キャプションのグラデーション、
  メニュー バー、文字の描画など）、Web 表示、EUDC

PR の X11 全体の改良と root で動く部分（Plymouth、音声の権限、設定の補助）は、この取り込みには含めていません。
