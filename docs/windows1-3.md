# Windows for Workgroups 3.11、2.11、1.01 のシェル（実験的）

利用者の Windows for Workgroups 3.11、Windows 2.11、Windows 1.01 のディスクから、プログラム マネージャや MS-DOS Executive と
付属のプログラムを取り出し、Wine の上で動かすセッションです。Windows のプログラムはどれも 16 ビットです。エミュレーターは使いません。
16 ビットのコードは、Wine の krnl386 と user.exe16 が CPU の互換モードでそのまま動かします。

```bash
scripts/setup.sh --shell wfw311 --media <Windows for Workgroups 3.11 の ISO またはフォルダー>
scripts/setup.sh --shell win211 --media <Windows/386 2.11 のディスクの 7z、zip、フォルダー>
scripts/setup.sh --shell win101 --media <Windows 1.01 のディスクの 7z、zip、フォルダー、イメージ>
```

ログイン画面でセッション「**Windows for Workgroups 3.11 Shell (Wine, X11)**」「**Windows 2.11 Shell (Wine, X11)**」
「**Windows 1.01 Shell (Wine, X11)**」を選びます。確認したのは英語版だけです。

## しくみ

- `w4w extract-wfw311`、`extract-win211`、`extract-win101` は、ディスクから使うファイルだけを `.local/assets-NAME` に取り出します。
  2.11 と 1.01 はフォントとシステムの絵（アイコン、ポインター）を、VGA と EGA のドライバーから取ります。1.01 は、インストール済みの
  ディスクのイメージ 1 枚でもかまいません。`WIN100.BIN` にまとめられたファイルも読みます。
- prefix の作りとデスクトップは Windows NT 3.51 のシェルと同じです（[nt351.md](nt351.md)、`xp-explorer/helpers/nt351shell.c`）。
  セッションは `WIN4WINE_SHELL=win2k` と `WIN4WINE_SHELL_VERSION=wfw311`（`win211`、`win101`）で動きます。
- 2.11 と 1.01 の見た目（8 色とその網かけ、固定幅の太い System フォント、メニュー、スクロール バー、ダイアログ、アイコンの帯）は
  Wine が描きます（`include/wine/win4wine.h` の `win4wine_win2()`）。寸法、色、画面の大きさなどの値は、同じ版の Windows を入れた
  仮想マシンのメモリと画面から取りました。Linux のプログラムの枠はブリッジ、中身は Qt と GTK のスタイルが同じ色で描きます。
- 2.11 と 1.01 の MS-DOS Executive には、Linux のプログラムが `C:\PROGRAMS` に並びます。スタート メニューのフォルダーごとに 1 つの
  フォルダーがあり、名前は MS-DOS の 8 文字です。

### Windows 1.01 の窓の並べ方

Windows 1.01 の窓は重なりません。画面は列に分かれ、列は段に分かれます（`dlls/win32u/tile.c`）。Linux の窓も同じように並びます。

- タイトルを別の窓の上下の端へ引くと、その間に入ります。左右の端なら新しい列、真ん中なら入れ替えです。下の帯へ引くか、タイトルを
  ダブルクリックするとアイコンになります。
- アイコンをダブルクリックすると最初の列の一番下に開き、引いてくるとその場所に開きます。
- 大きさは、右上の四角（size box）を境の線の向こうまで引いて変えます。隣の窓だけが変わります。
- システム メニューの「Zoom」は画面いっぱいにし、もう一度で戻します。キーは Alt+Space のメニューから。
- MS-DOS Executive から始めたプログラムは、その場所に開きます（Windows 1.01 と同じく、Executive はアイコンになります）。
- ダイアログと、大きさの決まった Linux の窓は、並ばずに上に浮きます。

## 動くもの

- 3.11: プログラム マネージャとグループ、ファイル マネージャ、コントロール パネル、プリント マネージャ、タスク一覧、クリップブック、
  付属のプログラムとゲーム、ヘルプ、スクリーン セーバー、背景の模様と壁紙
- 2.11: MS-DOS Executive、ノートパッド、ライト、ペイント、カードファイル、カレンダー、計算機、時計、ターミナル、リバーシ、
  コントロール パネル、スプーラー、PIF エディター
- 1.01: 上の 2.11 から PIF エディターを除いたもの、窓の並べ方
- どれも: Linux のプログラムの起動、窓、アイコン、**Alt+Tab**、**Alt+Space** のシステム メニュー、キーでの移動と大きさ、
  **Ctrl+Alt+Del** のタスク マネージャ、管理者の許可のダイアログ、「Exit」「End Session」でログアウト

## 制限

- X11 のセッションだけです。ログオン画面（`--greeter`）と画面のロックはありません（Windows にもありません）。
- 2.11 と 1.01 の枠とアイコンは拡大しません（`--dpi` は 96 のまま使ってください）。
- 中から画面の解像度を変えるところはありません。`xrandr` か、ほかのシェルで変えてください。
- MS-DOS のプログラムは動きません（COMMAND は Wine の `cmd` です）。
- 1.01 のペイントの紙の大きさとライトのフォントは、プリンターで決まります。今のプリンターの紙と解像度になるので、当時の
  プリンターを入れた Windows とは違って見えます。
- 3.11 に入れていないもの: Mail、Schedule+、ファックス、リモート アクセス、Windows セットアップ、ネットワーク セットアップ、
  ログオン/ログオフ、`regedit`。Net Watcher、WinMeter、WinPopup、Chat は、相手の部品が無いので使えないと言います。
