# Windows NT 4.0 のシェル（実験的）

利用者の Windows NT Workstation 4.0 の CD から、`explorer.exe` とその周りの DLL を取り出し、Wine の上で動かすセッションです。

```bash
scripts/setup.sh --shell nt4 --media <Windows NT Workstation 4.0 の ISO>
```

ログイン画面でセッション「**Windows NT 4.0 Shell (Wine, X11)**」を選びます。確認したのは英語版の Workstation 4.0 SP1 の CD だけです。

## しくみ

- `w4w extract-nt4` は CD の `I386` から、シェルが使うものだけを `.local/assets-nt4` に取り出します。何もダウンロードしません。
  レジストリの既定値（ハイブと INF）は `.reg` にします。
- `w4w nt4 create` は Windows 2000 のシェルと同じ場所（`C:\win2k`）にファイルを置いた prefix を作ります。セッションは
  `WIN4WINE_SHELL=win2k` と `WIN4WINE_SHELL_VERSION=nt4` で動くので、Windows 2000 のために入れた Wine のパッチがそのまま効きます。
- Windows NT 4.0 の shell32、comctl32、comdlg32 を読み込むのは、エクスプローラー、コントロール パネル、タスク マネージャ、
  ファイル マネージャなど CD のプログラムだけです。それらには Windows のバージョンも 4.0 と答えます。ほかの Windows の
  プログラムは Wine の DLL を使い、Windows 2000 と見えます。
- 利用者のプロファイルは、Windows NT 4.0 と同じ `C:\windows\Profiles` です。
- Wine のパッチは 0422〜0426 です（[patches.md](patches.md)）。

## 動くもの

- デスクトップ、スタート メニュー、タスク バーと通知領域（音量）、「ようこそ」の窓
- マイ コンピュータ、エクスプローラー、検索、ごみ箱、ファイルのプロパティ、ネットワーク コンピュータ
- コントロール パネル: ユーザー補助、アプリケーションの追加と削除、コンソール、日付と時刻、画面（配色、パターン、解像度）、
  インターネット、ジョイスティック、キーボード、マウス、マルチメディア、地域、サウンド、システム
- コマンド プロンプト、タスク マネージャ、ファイル マネージャ、プログラム マネージャ、レジストリ エディタ（`regedt32`）、
  Windows NT 診断プログラム、ワードパッド、ペイント、メモ帳、電卓、ゲーム（ピンボールを含む）、マルチメディアのプログラム
- スタート メニューの Linux のプログラム
- **Ctrl+Alt+Del** の「Windows NT Security」、ログオフ、シャットダウン、画面のロック、管理者の許可のダイアログ。
  前の 4 つは CD の `msgina.dll` のダイアログを `greeter/w2kdialog.c` が描きます。文字は、Pango がビットマップ フォントの
  MS Sans Serif を描けないので Arial です。許可のダイアログは Windows NT 4.0 に無いので、独自の配置です。

## 制限

- X11 のセッションだけです。ログオン画面（`--greeter`）はありません。
- ヘルプは Wine のビューアーで開き、目次がありません（CD の `winhlp32.exe` は Wine から操作できません）。
- Windows 自身のサービスが要るものは入れていません: ダイヤルアップ ネットワーク、クリップブック、ユーザー マネージャ、
  イベント ビューア、パフォーマンス モニタ、バックアップ、ディスク アドミニストレータ。
- バージョンの表示は、CD の Service Pack によらず「Service Pack 6a」です（Wine の Windows NT 4.0 の値）。
- 「画面のプロパティ」の「設定」は、開いたときに色数が「256 Colors」と出ます。
- フォント ファイルをダブルクリックしたときの見本（`fontview.exe`）は開けません。
