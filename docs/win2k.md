# Windows 2000 のシェル

Windows 2000 Professional（SP4）の `explorer.exe` とその周りの DLL を、XP のシェルの代わりに
動かすセッションです。見た目は Windows 2000 のクラシック（「Windows スタンダード」の配色）です。
ほかのシェルと同じ bridge（ウィンドウマネージャー、代理ウィンドウ、トレイ）と
supervisor で動きます。Wine は共通パッチに Win2k 向けのパッチを足した専用ビルドです。
専用ビルドは Win2k セッションとその prefix の準備に使います。通常の Wine、XP、Windows 7、
ReactOS は共通ビルドを使います。

```sh
scripts/setup.sh --shell win2k --media <Windows 2000 の ISO かインストール済みフォルダ>
```

ログイン画面でセッション「**Windows 2000 Shell (Wine, X11)**」を選びます。ほかのシェルも
入れてあれば、それぞれのセッションが並びます。Windows 2000 のログオン画面では、
**オプション** を開いて **セッション** から切り替えます。

## 使う Windows 2000 のファイル

`extract/win2k.py` が、利用者の Windows 2000 SP4 のメディア（ISO、またはインストール済みの
Windows フォルダ）から次のものだけを `.local/assets-win2k` に取り出します。取り出した
ファイルは再配布しません。`manifest.json` に各ファイルの SHA-256 が残ります。
手元の ISO は Git 管理外の `localres/`、抽出ファイルと prefix は `.local/` に置きます。
LightDM が読む素材とシステムのカーソルの実体は
`/usr/local/share/win4wine/greeter/.local/` に残します。テーマ検索用のリンクは `/usr/share/icons/` に置きます。
サウンド、電源、タイムゾーン、フォント、キーボードの設定は、利用者のメディアにあるセットアップ INF から
必要な項目を読み、Wine の SetupAPI で prefix に登録します。

| ファイル | 使い方 |
|---|---|
| `explorer.exe` | `C:\win2k\w2k-explorer.exe` として置くシェル |
| `shell32`、`browseui`、`shdocvw`、`shlwapi`、`browselc`、`shdoclc`、`comctl32` | w2k-explorer.exe だけが使う DLL（後述） |
| `msgina` | ログイン画面（greeter）がダイアログを読む DLL |
| `webvw`、`mydocs`、`linkinfo` | シェルの部品（Wine に同名の内蔵が無いもの） |
| `winlogon.exe` | ログオン周りの参照用に取り出す（セッションでは Wine のまま） |
| `sysdm.cpl`、`logon.scr` | システムのプロパティとスクリーンセーバー |
| `tahoma`、`tahomabd`、`msgothic.ttc`、`marlett` | フォント（日本語の UI は MS UI Gothic / MS Gothic） |
| `user32.dll` | カーソルテーマと、スタートボタンなどのシステムアイコンの素材を読みます |
| `setupapi.dll` | デバイスクラスと状態のアイコンを読みます。Wine の SetupAPI はそのまま使います |
| メディアのサウンド | ログオン・ログオフなどのシステムサウンド |

32bit 版を使います。ほかの 32bit シェル（ReactOS）と同じ WoW64 の 32bit の経路で動きます。
Windows 2000 には uxtheme も shellstyle も無いので、テーマ切り替えの対象にはなりません
（クラシックのみ）。

抽出版が 30 以下の場合、起動はできます。デバイスクラスのアイコンも
Windows 2000 のものにするには、セットアップに使った ISO から資産を再抽出してください。

## prefix（`prefix/win2k.py`）

`.local/prefix-win2k` は WoW64 の prefix で、ReactOS の prefix と同じ考え方で作ります。

- DLL は `C:\win2k\native` に置き、prefix 全体では Wine の DLL のままにし、
  Explorer と、同世代の DLL が必要な Win2k の設定・アクセシビリティ用プログラムに AppDefaults を設けます。
- `HKLM\...\Winlogon` の `Shell` を `w2k-explorer.exe` にします（両方のレジストリ view）。
- フォルダーは Windows 2000 の Explorer で開きます。セッション内の `explorer.exe C:\\` も
  Windows 2000 の Explorer に引き渡します。
- エクスプローラーの Web 表示は、同じ Windows 2000 メディアから取り出した HTML エンジンと
  フォルダー テンプレートで描画します。エンジンは Win2k prefix のエクスプローラーに限って読み込まれ、
  表示の切り替えはエクスプローラーの「フォルダ オプション」で行います。
  旧バージョンで抽出した素材を使用している場合は、`scripts/setup.sh` に同じ ISO を渡して素材を更新します。
- 見た目（作るときだけ）: 「Windows スタンダード」の配色と寸法、UI フォント
  （日本語は MS UI Gothic、英語は Tahoma）、スタートメニューのフォルダ名
  （日本語は「スタートアップ」「管理ツール」）。
- `win2k.py stage` は毎回のセッションの前に動き、Wine の更新で上書きされた DLL と
  登録を入れ直します。Wine が共通フォルダーを `C:\\users\\Public` に戻していた場合は、
  バージョンの記録が変わっていなくても Windows 2000 の共通プロファイルに戻します。
- セッションの復旧では共通ビルドまたはシステムの Wine のファイルブラウザーを使います。
  通常用の Wine が見つからない環境では復旧用の端末を開きます。

## ログイン画面

`--greeter` を付けると、LightDM の greeter が Windows 2000 のログオン画面になります
（`greeter/w2kdialog.py`）。ほかのシェルの greeter と同じく、本物の `msgina.dll` の
ダイアログ テンプレートと文字列とバナーを実行時に読んで描きます。**msgina 自体の
コードは実行しません**（それは別の仕事として計画に分けてあります）。
ダイアログ番号とコントロール番号は本物の msgina のもの（ようこそ 1400、ログオン 1500、
シャットダウン 2200）で、日本語版 SP4 のファイルから読み取りました。
英語版のログオン画面には Tahoma を使います。日本語フォントは日本語版の素材にだけ必要です。

「ユーザーとパスワード」で自動ログオンを有効にした場合、管理者認証を経て
LightDM にその Linux アカウントの設定を登録します。起動時に、登録済みのアカウントの権限で
対象 prefix の設定を確認します。無効にした場合や確認できなかった場合は、通常の認証に戻ります。

コントロール パネルの **Win4Wine 設定** で、区間ごとにログオン画面の文言、太字、斜体を変更できます。
設定は `/etc/win4wine/win2k-greeter.json` の `tagline` に保存されます。
既定値では `Built on NT Technology` の `NT` だけが太字です。たとえば、既存の
JSON オブジェクトに次の項目を加えると、末尾を斜体にできます。

```json
"tagline": [
  {"text": "Built on "},
  {"text": "NT", "bold": true},
  {"text": " Technology", "italic": true}
]
```

各区間の `bold` と `italic` は併用でき、省略時は標準の字形になります。単一の文字列は
装飾なしで描画し、空の配列は文言を隠します。変更は LightDM が次にログオン画面を
起動したときに読み込まれます。

描いていないものを隠しません: ログオン ダイアログは常に展開形（テンプレートの形）で描き、
シャットダウンの「ヘルプ」ボタンは押せません（Windows 2000 の HTML ヘルプが要るため）。
法的通知の欄は空です（Linux のログオンにその設定が無いため）。

電源オフと再起動を確定すると、Windows 2000 のバナーと進行状況を表示します。
セッションから終了する場合は、終了画面を描画してから電源操作に進みます。

## セッション設定と通知領域

- コントロール パネルの「システム」は、利用者の Windows 2000 メディアにある
  `sysdm.cpl` から標準アイコンを読み込み、専用のホストで元のプロパティを開きます。
- タスクバーの右クリックメニューで「タスク バーを固定」を切り替えます。
  **Win4Wine 設定** の「ウィンドウ」で変更したスナップは次回のログオンから有効です。
  新しい prefix ではクイック起動を表示します。タスクバーの「ツール バー」から表示を切り替えられます。
- 起動画面では導入した Plymouth テーマの標準版と黒翼猫版を選べます。
  グラフィカルなテーマは任意で、Plymouth の script と label プラグインを導入してから
  `sudo boot/install.sh` で登録します。Win4Wine 設定で選ぶと起動イメージを更新します。
  Fedora の GRUB では、配布ファイルを `localres/` に置き、次の一手順で抽出と適用ができます。
  標準版は Windows 2000 の ISO、黒翼猫版は利用者が用意した拡張コアの配布ファイル（WLU や EXE）か
  展開済みの `ntoskrnl.exe` を指定します。必要なものは Pillow、7z、cabextract、Plymouth の
  script と label プラグインです。

  ```sh
  ./boot/install.sh --media localres/media/ja_win2000_pro_sp4.iso
  ./boot/install.sh --style blackwingcat --media localres/extended-core/Windows2000-KB979683-v14b-JPN.wlu
  ```

  配布ファイルを実行せず、公開仕様の PE 画像資源だけを読みます。抽出後に管理者認証が必要です。
  画像は各 Plymouth テーマの `.local/` に保存し、選択したテーマの画像を initramfs に含めます。
  起動画面は Plymouth が起動時に確保した DRM モードで、各出力に描画されます。
  Win4Wine のテーマを有効にすると、そのモードの物理画素を直接使います。
  QEMU では 3840×2160 の単画面と、1280×800 および 7680×4320 の混在を確認しています。
  実機の起動時に選ばれるモードは、早期に起動したグラフィックスドライバーとモニターに依存します。
  Fedora 標準の LightDM 設定では、Xorg が起動時のフレームバッファーを引き継げるようにします。
  引き継ぎの可否は、Xorg のグラフィックスドライバーと切り替え前後の画面構成に依存します。
  以前のテーマから用意した PNG 一式は `--artwork <ローカル素材ディレクトリ>` でも指定できます。
  Windows 2000 のバナー付き終了ダイアログは、青い背景と動く波を保ったまま Linux 側に引き継ぎます。
  Xorg と同じ仮想端末がアクティブな場合は、その端末で Plymouth の終了画面を開始します。
  素材付きで適用した Plymouth テーマでは、Linux から直接シャットダウンや再起動をした場合も
  同じダイアログを使用し、文言は Windows 2000 メディアの言語に従います。
  LightDM に切り替える前に起動画面を青い背景に更新し、グラフィックドライバーが退避した起動画面を
  終了時に再表示するのを防ぎます。終了時の波は X11 と Plymouth で同じシステムの時計を基準にします。
  LightDM に独自のディスプレイ設定スクリプトがなければ、X11 の初期背景にも同じ青を使います。
  LightDM が使う仮想端末（TTY1）は画面を切り替える前に消去し、以前の文字表示が戻るのを防ぎます。
  電源断や再起動では、Xorg が画面を明け渡す直前にこの仮想端末の背景を青にします。
  UEFI 側のフレームバッファに残った起動画面が再表示される構成では、
  素材の適用時に `--native-kms i915` のように実機のグラフィックドライバーを指定できます。
  Plymouth はファームウェアのフレームバッファを使わず、initramfs が指定のドライバーを先に読み込みます。
- ログオフ音は、コントロール パネルの「サウンドとマルチメディア」で「Windows の終了」に設定します。
  Win4Wine はログオフやシャットダウンが確定すると、設定した音を Linux の音声サービスで再生します。
  電源断時も、他の終了処理と並行して再生し、音声サービスは再生終了後に停止します。
- コンパネの「ネットワークとダイヤルアップ接続」は Windows 2000 のメディアのアイコンを表示し、
  NetworkManager を操作します。マイ コンピュータの Web 表示からも同じ接続画面を開けます。
  画面のプロパティでは Windows 2000 の `desk.cpl` が開きます。
- Explorer のフォルダー オプションで Web 表示とクラシック表示を選べます。
- 通知領域は XP と同じヘルパーを使います。音量と電源には Windows 2000 の素材を優先します。
  Wi-Fi には Windows 2000 メディアだけでも簡易表示があり、`--xp-tray-media` で XP の素材を追加できます。
  Bluetooth は BlueZ に接続します。Wi-Fi、Bluetooth、バッテリーの表示は接続されている機器に応じます。
- X11 の **Ctrl+Alt+Del** は、手元の Windows 2000 メディアのダイアログを開きます。
  ロックは LightDM、パスワードの変更は Linux の `passwd`、タスク マネージャーは Wine を使います。

## Fedora

```sh
scripts/setup-fedora.sh --shell win2k --media /path/to/Windows2000SP4.iso --greeter
```

Fedora は DNF と glibc の言語パックを使います。`--greeter` を指定すると LightDM を既定のディスプレイマネージャにします。

## 状態と制限

- 日本語版 Windows 2000 Professional SP4 の ISO からの抽出、Wine 11.0 での新規 prefix
  作成、X11 セッションの起動、タスクバーとフォルダーの表示を確認しています。
- Fedora 44 の QEMU VM で、LightDM から X11 の Windows 2000、XP、Windows 7、
  ReactOS の各セッションを選んでログオンできることを確認しました。
- 英語設定のログオン画面は、日本語フォントを省いた素材構成で確認しました。
  英語版 Windows 2000 ISO からの一式導入と Wayland セッションは未検証です。
- Wine 同梱の `d3dx9_43.dll` を有効にし、既存 prefix の更新後に、東方錦上京（th20）と
  東方虹龍洞（th18）が X11 のウィンドウモードでタイトル画面まで進むことを確認しています。
- Linux アプリと Wine アプリでは fcitx5 と Mozc の入力モードを共有できます。
  MS-IME 2000 本体の動作と候補ウィンドウの統合は未実装として留保します。
- 残っているパッチごとの互換性と検証条件は [パッチ一覧](patches.md) に記載しています。
