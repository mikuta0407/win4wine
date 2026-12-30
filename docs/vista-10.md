# Windows Vista、8、8.1、10 のシェル（実験的）

[Windows 7 のシェル](windows7.md)と同じ仕組みで動きます。ディスクのシェルのファイルには手を加えず、足りないところは Wine のパッチと
win4wine の補助プログラムで埋めます。このページは、Windows 7 と違うところだけを書いています。

| シェル | メディア | 取り出し | prefix |
|---|---|---|---|
| Vista | Windows Vista SP2（x64） | `w4w extract-vista` → `.local/assets-vista` | `.local/prefix-vista` |
| 8 | Windows 8（x64） | `w4w extract-win8` → `.local/assets-win8` | `.local/prefix-win8` |
| 8.1 | Windows 8.1 Update（x64） | `w4w extract-win81` → `.local/assets-win81` | `.local/prefix-win81` |
| 10 | Windows 10 Enterprise 2015 LTSB（x64） | `w4w extract-win10` → `.local/assets-win10` | `.local/prefix-win10` |
| 10 1507 | Windows 10 バージョン 1507 Home、Pro（x64） | `w4w extract-win1507` → `.local/assets-win1507` | `.local/prefix-win1507` |

セッションは `WIN4WINE_SHELL=win7` に加えて `WIN4WINE_SHELL_VERSION`（Vista は `vista`、8 と 8.1 と 10 は `8`）を設定します。
Wine はこの値とテーマの種類で、枠、色、日付の書式など、版ごとに違うものを選びます。

## Windows のファイルに手を加えない

- prefix に置く Microsoft のファイルは、メディアのものとバイト単位で同じです。レジストリの登録は、部品のマニフェストから作ります。
- `win4wine` の名前が付くもの（`startscreen.exe` など）と Wine の DLL は、このプロジェクトと Wine のものです。
- Windows のライセンスの確認は、そのままにしています。確認が要る Snipping Tool と付箋は起動しません。8 からの「個人設定」と、
  デスクトップの隅のエディションの表示も、確認の結果のとおりです。

## 版ごとの見た目

- Vista: 最大化した窓とタスク バーは暗くなり、題名のうしろがぼんやり光ります（0460）。既定のボタンは明滅します（0485）。
- 8 と 8.1: 枠は平らで、題名は中央です。題名の色は、枠の明るさで黒か白になります（0460）。
- 10: 題名は左、枠は 1 px の線です（0439、0460）。検索ボックスを押すと、入力できるスタート メニューが開きます（0468）。
- どの版も、枠 11 種類を実機の画面と比べました。1 画素の差の平均は、8、8.1、10 で 1 段階、Vista で 3 段階（256 段階のうち）を下回ります。

## スタート メニューとスタート画面

Windows 8.0 では、メディアの没入型シェル（`twinui.dll`）がそのまま動きます（0557〜0574）。スタート画面、すべてのアプリの一覧、検索、
5 つのチャーム、電源のメニュー、左下と右の隅、Win+C、I、Q、K、H、F、X、Tab のキーです。Linux のプログラムも一覧と検索に出ます。

- ファイルとレジストリは `w4w extract-win8` が取り出し（`registry-immersive.reg`）、セッションの初めの `w4w win8 stage` が入れます。
  印は prefix の `.w7-immersive` で、これがあると `startscreen.exe` は出ません。古い版で取り出したファイルでは、これまでどおり `startscreen.exe` です。
- 動くアプリは「PC 設定」と「リーダー」です。Windows に付属の無料のアプリだけを win4wine が起動します。ストアのライセンスの確認には
  手を加えていません。スタート画面の色と模様は、既定のものです。
- 「ネットワーク」の一覧は空です。「キーボード」「セカンド スクリーン」「ロック」の項目は出ません。
- 背景の描画は CPU で行います。タッチの操作はありません。

8.1 も同じ仕組みで、画面の分割とアプリの切り替え、「電卓」「アラーム」「サウンド レコーダー」も動きます。

10 では、スタート、アクション センター、時計、音量は Microsoft の `ShellExperienceHost.exe`、「設定」は `SystemSettings.exe` が出します（0624〜0640）。
デスクトップの右クリックの「ディスプレイ設定」と「個人用設定」は `ms-settings:` のリンクで、`w4w win10 stage` がそれを「設定」に結び付けます（Wine の 0653）。

- エクスプローラーの前に `C:\w7\w10-host.exe` が `sihost.exe` を始めます。アプリの一覧（`StateRepository`）は `w4w win10 stage` が
  マニフェストから作ります。Microsoft の展開サービス（AppXSvc）は動かしません。
- タイルのデータは `svchost -k appmodel` の `tiledatamodelsvc` が、Windows と同じ ESE のデータベースに持ちます。
- 1507 の「電卓」「アラーム & クロック」「ボイス レコーダー」は Microsoft のアプリのまま動きます。アプリの通知（トースト）は
  エクスプローラーの通知プラットフォームとアクション センターが出し、時刻の通知は win4wine の `timebrokerclient` が起こします（ログイン中だけ）。
- 検索とネットワークのパネルは `startscreen.exe /panels` です。
- 右下の「Windows 10 Enterprise 2015 LTSB」の文字と、壁紙の無いことは、Windows のライセンス認証が無いためです。

## タスク マネージャー

どの版も、メディアのタスク マネージャーがそのまま動き、Linux のプログラムも見えて終わらせられます（0529〜0532、
[architecture.md](architecture.md)）。CPU とメモリの使用率は本当の値で、ディスクとネットワークはいつも 0 です。

## Ctrl+Alt+Del とロック画面

- **Ctrl+Alt+Del**（`greeter/w7-security.c`）: その版の画面で、ロック、ユーザーの切り替え、ログオフ、パスワードの変更
  （ターミナルの `passwd`。パスワードは Linux のものです）、タスク マネージャーを選べます。右下のボタンは電源です。
  左下（10 では右下）のコンピューターの簡単操作と、10 のネットワークは絵だけです。
- **ロック画面**（`greeter/shell-lock.c`）: 8、8.1、10 では絵と時計が出て、キーかクリックでパスワードの画面になります。
- どちらのロックにも `/etc/pam.d/win4wine-lock` が必要です。ないときは「ロック」と「ユーザーの切り替え」が出ません。
  `greeter/install.sh --lock` が入れます（`setup.sh` は、`--greeter` のときだけ入れます）。

## 制限

- 11 px の Tahoma と Microsoft Sans Serif は、実機より 3 分の 2 画素ほど右に出ます。
- ストア アプリはありません。8.1 と 10 には、没入型シェルのもの（チャーム、タスク ビュー、アクション センター、「設定」）もありません。
- Aero Shake は、Windows と同じく 7 以降にあります（Vista にはありません）。
- Aero Peek、Vista のサイドバーと、窓が開閉するときに大きさの変わる動きはありません。
- 無線 LAN は、つながっているものだけが出ます。一覧と接続は Linux で行います。
- Windows 10 の時計、音量、ネットワークのパネルは、win4wine が描くもの（`xp-explorer/helpers/flyouts10.c`）で、Windows の XAML ではありません（0527）。
  時計にマウスを置いたときの日付は出ません。
- 音量ミキサーには、音を出している Linux のプログラムも出ます（0645）。Vista のミキサーには、Windows と同じくプログラムごとのメーターがありません。
- 「サービス」（services.msc）では、「ローカル」に Wine のサービス、「Linux」に systemd のサービスが出ます（0644）。
  アカウント、回復、説明の変更と一時停止はできず、「依存関係」のタブはありません。
- 「セキュリティ」の詳細設定では、「継承元」と監査の一覧が出ません。
- エクスプローラーのウィンドウの下段や、コントロール パネルの項目の一部（共有、オフライン ファイル、BitLocker、ディスクのクリーンアップなど）はありません。
- 確かめたのは英語版のメディアだけです。
