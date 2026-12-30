# Windows Me、98、95 のシェル（実験的）

利用者の Windows Me、98 Second Edition、95（OSR 2.5）の CD から、`explorer.exe` とその周りのファイルを取り出し、Wine の上で
動かすセッションです。NT ではない Windows のシェルなので、プログラムの一部は 16 ビットです。エミュレーターは使いません。
16 ビットのコードは、Wine の krnl386 と user.exe16 が CPU の互換モードでそのまま動かします。

```bash
scripts/setup.sh --shell winme --media <Windows Me の ISO>
scripts/setup.sh --shell win98 --media <Windows 98 Second Edition の ISO>
scripts/setup.sh --shell win95 --media <Windows 95 の ISO>
```

ログイン画面でセッション「**Windows Me Shell (Wine, X11)**」「**Windows 98 Shell (Wine, X11)**」「**Windows 95 Shell (Wine, X11)**」を
選びます。確認したのは英語版の CD だけです（Me は 4.90.3000、98 は 4.10.2222 A、95 は OSR 2.5）。

## しくみ

- `w4w extract-winme`、`extract-win98`、`extract-win95`（`w4w/internal/extract9x`）は、CD のセットアップの INF を読み、標準の
  インストールが置くファイルのうちシェルが使うものを、置き場所のまま `.local/assets-NAME/drive_c` に取り出します。
  INF のレジストリの項目は `.reg` にします。何もダウンロードしません。
- `w4w winme create` など（`w4w/internal/win2k/win9x.go`）は、Windows 2000 のシェルと同じ場所（`C:\win2k`）にシェルを置いた prefix を
  作ります。セッションは `WIN4WINE_SHELL=win2k` と `WIN4WINE_SHELL_VERSION=me`（`98`、`95`）で動きます。
- CD の shell32、comctl32、comdlg32 などを読み込むのは CD のプログラムだけです。それらには Windows のバージョンも Me、98、95 と
  答えます。ほかの Windows のプログラムは Wine の DLL を使い、Windows 2000 と見えます。
- Windows 9x のプログラムは、16 ビットの DLL を 32 ビットのコードから直接呼び（flat thunk）、NT が断る形の引数も渡します。
  そのための Wine のパッチは [patches.md](patches.md) の 0537 からです。
- 見た目は、同じ版の Windows を入れた仮想マシンの画面とメモリに合わせました。

## 動くもの

- デスクトップ、スタート メニュー、タスク バー、クイック起動、通知領域、「ようこそ」
- マイ コンピュータ、エクスプローラー（Me と 98 は Web 表示も）、検索、ごみ箱、フォルダー オプション、印刷
- コントロール パネルのほとんど（画面、マウス、キーボード、日付と時刻、地域、サウンド、システム、電源、ユーザー補助など）
- 付属のプログラムとゲーム、ヘルプ、`winver`
- スタート メニューの Linux のプログラム、タスク バーの Linux の窓、**Ctrl+Alt+Del** のタスク マネージャ（Windows 9x の
  「プログラムの強制終了」の代わりに Wine のもの。Linux のプロセスも出せます）、管理者の許可のダイアログ

## 制限

- X11 のセッションだけです。ログオン画面（`--greeter`）と画面のロックはありません（Windows 9x にもロックはありません）。
- Me の「ヘルプとサポート」は Microsoft の Jet データベースが要るので動かず、代わりに Windows のヘルプの本が開きます。
  メディア ガイドのページは空です。
- 「デバイス マネージャ」には「コンピュータ」だけが出ます。「Windows ファイル」（Windows セットアップ）の部品の一覧は空です。
  「パフォーマンス」の一部の行には値がありません。
- モデム、テレフォニー、ダイヤルアップ ネットワーク、Web フォルダーは入れていません。ゲーム コントローラは Wine のものです。
- ハイパーターミナル、NetMeeting、Movie Maker、Outlook Express、インターネット ゲームは入れていません。
- ディスクのフォーマットの 16 ビット側（`dskmaint.dll`）は、本物のディスクに書き込むものなので、わざと入れていません。
- 「インターネット」は Wine のブラウザーの窓を開きます。
- MS-DOS のプログラムは動きません（MS-DOS プロンプトは Wine の `cmd` です）。
