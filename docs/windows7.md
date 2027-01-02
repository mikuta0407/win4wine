# Windows 7 のシェル（実験的）

Windows 7 SP1（x64）の `explorer.exe` とその周りの DLL を、XP のシェルの代わりに動かすセッションです。見た目は
「Windows 7 ベーシック」（Aero のテーマを、デスクトップの合成なしで描いたもの）か、「Windows クラシック」です。半透明のガラスなどの Aero の効果はまだありません。
XP のシェルと同じ Wine、同じ bridge（ウィンドウマネージャー、代理ウィンドウ、トレイ）、同じ supervisor で動きます。

```sh
scripts/setup.sh --shell win7 --media /path/to/Windows7SP1x64.iso
```

ログイン画面でセッション「**Windows 7 Shell (Wine, X11)**」を選びます。XP や ReactOS のシェルも入れてあれば、セッションが並びます。
`--greeter` を付けると、LightDM のログイン画面が Windows 7 のログオン画面になり、そのまま Windows 7 のシェルに入ります。

> [!WARNING]
> XP のシェルより新しく、確かめた範囲も狭い試作です。下の「制限」を読んでから試してください。
> Windows 7 の ISO はご自身で用意してください。Microsoft のファイルの扱いは、Microsoft の使用許諾に従ってください。

## 使う Windows 7 のファイル

`w4w extract-win7` が、ISO（またはそれをマウントしたフォルダ）の `sources/install.wim` から次のものだけを `.local/assets-win7` に取り出します。
エディションごとのイメージのうち Professional を使います（無ければ最後のもの）。シェルのファイルはどのエディションでも同じです。
言語はイメージの既定の言語で決まり、その言語の MUI ファイル（`ja-JP\shell32.dll.mui` など）も取り出します。

| ファイル | 使い方 |
|---|---|
| `explorer.exe` | `C:\w7\w7-explorer.exe` として置くシェル（x64） |
| `explorerframe`、`shell32`、`shlwapi`、`propsys`、`shdocvw`、`dui70`、`duser`、`profapi`、`thumbcache`、`linkinfo`、`winbrand` | Windows 7 のシェルの DLL。シェルと、セッションのプログラムのファイルのダイアログが使います（下の「どのプログラムが Windows 7 の DLL を使うか」） |
| `sndvolsso`、`shacct`、`authui`、`printui`、`compstui` | シェルだけが使う DLL（通知領域の音量、スタートメニューのエディション名・利用者の画像・終了、「デバイスとプリンター」の印刷キューとプリンターのプロパティ。Wine の printui には印刷キューの窓が無く、compstui にはプロパティのシートが使う機能が無いため） |
| `actxprxy` | Windows 7 のインターフェースの proxy。`w7actxprxy.dll` の名前で置きます（Wine の actxprxy.dll は Wine の DLL の proxy に残します）。Wine の更新は、Wine の actxprxy.dll にもあるインターフェース（IShellBrowser など）の proxy を Wine のものに登録し直すので、更新のあと Windows 7 の登録に戻します（Wine のものは項目 ID の一覧を最初の 1 バイトしか送らず、フォルダーのダブルクリックやスタートの「コンピューター」が開かなかった） |
| `imageres`、`sud`、`DeviceCenter` | 文字列とアイコンだけを読む DLL（override なし） |
| `fundisc`、`fdProxy`、`fdPnp`、`fdprint`、`DeviceDisplayObjectProvider.exe`、`DDOIProxy`、`DDORes`、`DeviceDisplayStatusManager`、`DeviceMetadataParsers`、`dmrc`、`PNPXAssoc`、`PNPXAssocPrx`、`devobj`、`devrtl`、`StructuredQuery`、`prncache`、`prnfldr` | 「デバイスとプリンター」（`DeviceCenter.dll`）が使う Function Discovery、デバイス表示オブジェクトのプロバイダー、プリンター フォルダーなど。Wine に同じ名前の DLL が無いので `system32` に置きます（`.local/assets-win7/devices`）。登録は別の `registry-devices.reg` に入れます |
| `stobject`、`batmeter`、`mmres`、`SndVol.exe` | 通知領域のシステム アイコン（音量と電源。`batmeter` は電池の表示）、音声の装置のアイコン（Wine の `mmdevapi-win7-endpoint-icons` が装置のプロパティにします）、音量アイコンが開く音量のフライアウトと音量ミキサー。`devices` と同じく `system32` に置きます（`.local/assets-win7/tray`）。登録（システム トレイのオブジェクトと、電源アイコンと電源オプションが読む電源の設定とプラン）は別の `registry-tray.reg` に入れます |
| `timedate.cpl`、`mmsys.cpl`、`powercfg.cpl`、`powercpl.dll`、`sysdm.cpl`、`netid.dll`、`SystemPropertiesComputerName.exe`、`SystemPropertiesAdvanced.exe`、`SystemPropertiesRemote.exe`、`SystemPropertiesProtection.exe`、`Display.dll`、`shgina.dll`、`systemcpl.dll`、`cttune.exe`、`main.cpl`、`devmgr.dll`、`themecpl.dll`、`themeui.dll`、`desk.cpl`、`usercpl.dll`、`shpafact.dll`、`UserAccountControlSettings.exe`、`UserAccountControlSettings.dll`、`wpccpl.dll`、`Wpc.dll`、`infocardcpl.cpl`、`infocardapi.dll`、`icardres.dll`、`Vault.dll`、`appwiz.cpl`、`osbaseln.dll`、`runonce.exe`（32bit だけ） | 「日付と時刻」（時計のフライアウトの「日付と時刻の設定の変更」から）と「サウンド」（音量アイコンの「再生デバイス」「録音デバイス」から）と電源オプションの詳細設定（powercpl.dll はその変更を書く電源プランのオブジェクト。powrprof.dll の MUI も名前と単位のために置きます）とシステムのプロパティ（「コンピューター名」「ハードウェア」「詳細設定」のタブ）とコントロール パネルの「ディスプレイ」（文字の大きさと画面の解像度のページ。shgina.dll は Display.dll が開くときに作るオブジェクト）と「システム」（systemcpl.dll。「コンピューター」の「プロパティ」）と「ClearType テキスト チューナー」（cttune.exe。「ディスプレイ」の「ClearType テキストの調整」。全ユーザーに当てる昇格用のサーバーは入れません）と「マウス」「キーボード」（main.cpl。ハードウェアのタブは devmgr.dll）と「個人設定」（themecpl.dll）と「ウィンドウの色とデザイン」（themeui.dll と desk.cpl。desk.cpl は Wine のものの代わりに native）と「ユーザー アカウント」（usercpl.dll。shpafact.dll は管理者のページが使う昇格のファクトリ）と「ユーザー アカウント制御の設定」と同じカテゴリの「保護者による制限」（wpccpl.dll と Wpc.dll）、「Windows CardSpace」（infocardcpl.cpl と infocardapi.dll。icardres.dll は名前とアイコン）、「資格情報マネージャー」（Vault.dll）と「プログラムと機能」（appwiz.cpl と、それが import する osbaseln.dll。32 ビット版も `syswow64` に置き、登録は `registry-settings-wow64.reg` に入れます）、Run キーの 32bit のプログラムをログオンで起動する `runonce.exe`（explorer.exe が呼びます）。日付と時刻・タイム ゾーンは Wine の `dlls-date-time-to-linux` が、「インターネット時刻」は Wine の w32time（`w32time-linux-ntp-service`）が Linux の設定にします。`devices` と同じく `system32` に置きます（`.local/assets-win7/settings`）。登録（時計のフライアウトのクラスなど）は別の `registry-settings.reg` に入れます |
| `ncpa.cpl`、`netshell.dll`、`wlanutil.dll`、`netcfgx.dll`、`tcpipcfg.dll`、`netcenter.dll`、`qutil.dll`、`pnidui.dll`、`VAN.dll`、`RASMM.dll`、`WlanMM.dll`、`WLanConn.dll`、`wlandlg.dll`、`xwizards.dll`、`xwizard.dtd`、`xwreg.dll`、`xwtpdui.dll`、`xwtpw32.dll`、`DriverStore\ja-JP\*.inf_loc`、`setupapi.dll`（データ） | 「ネットワーク接続」（netshell.dll のフォルダー）と接続のプロパティ（netcfgx.dll。ネットワークのコンポーネントとバインド）と「インターネット プロトコル バージョン 4 (TCP/IPv4) のプロパティ」（tcpipcfg.dll）と「ネットワークと共有センター」（netcenter.dll。qutil.dll を import します）と通知領域のネットワークのアイコン（pnidui.dll）とそのフライアウト（VAN.dll。一覧はメディア マネージャーのもので、RASMM.dll がダイヤルアップと VPN、WlanMM.dll が無線）と無線への接続のウィザード（WLanConn.dll と、それを動かす xwizards.dll など。wlandlg.dll はキーを聞く画面と文だけを Wine の wlanapi.dll が読みます）。`devices` と同じく `system32` に置き（`.local/assets-win7/network`。netcfgx.dll は Wine の fake の上に置き、native で読みます）、登録は `registry-network.reg` に入れます。`inf_loc` はコンポーネントの名前の訳（Wine の setupapi が Windows 7 と同じく `system32\DriverStore\<言語>` から読みます）で、イメージのレジストリが持つコンポーネントの INF のものだけを取ります。setupapi.dll はデバイスのクラスのアイコンだけを読み、`C:\w7\res\setupapi.dll` に置きます |
| `Cursors\*.cur`、`*.ani`、`user32.dll` | Windows 7 のカーソル。Aero の配色を X のカーソルのテーマ `win4wine-win7` にします（I ビームと十字は user32.dll のもの）。すべての配色のファイルを prefix の `Windows\Cursors` に置き、配色の一覧（SOFTWARE のハイブの `Control Panel\Cursors`）を `registry-cursors.reg` にします |
| `Bubbles.scr`、`Mystify.scr`、`PhotoScreensaver.scr`、`Ribbons.scr`、`scrnsave.scr`、`ssText3d.scr` | スクリーン セーバーの設定が並べ、セッションが起動するスクリーン セーバー（`settings` と同じく `system32` に置きます） |
| `Branding\Basebrd\basebrd.dll` | ログオン画面のエディションの名前 |
| `Utilman.exe` と MUI（データ） | ログオン画面とロック画面の「コンピューターの簡単操作」の文字とアイコン |
| 上の DLL と `imageres` の 32bit 版（`SysWOW64`） | 32bit のプログラムのファイルのダイアログ、アイコンと名前 |
| Common Controls 6（amd64 と x86） | Windows 7 の DLL だけが使う comctl32。`C:\w7\comctl32.dll`（32bit は `C:\w7\wow64\comctl32.dll`） |
| user32.dll（データ） | システム アイコンだけを読む。`C:\w7\res\user32-w7.dll`（Wine の `user32-external-win7-system-icons`） |
| `ja-JP\notepad.exe.mui`（データ） | テキスト ファイルの種類名（「テキスト ドキュメント」、新規作成の名前）だけを読む。`C:\w7\res\notepad.exe.mui`。メモ帳そのものは Wine のもの |
| Segoe UI（Segoe UI Symbol も）、Consolas、Tahoma、Microsoft Sans Serif、メイリオと MS UI Gothic（日本語のとき） | Windows 7 の UI とダイアログのフォント。Segoe UI Symbol と Consolas は電卓が「←」「1/x」のキーと表示部に使います |
| Marlett | 窓のボタンとスタートメニューの矢印の記号（クラシック） |
| `Resources\Themes\Aero` | Aero のテーマ（形式 4 の msstyles。Wine の `uxtheme-msstyles-format-4` で読みます） |
| `Windows\Media`（サウンド スキームのフォルダも） | サウンド（`C:\windows\Media` に置きます）。サウンド スキームは既定のユーザーのハイブ（`Users\Default\NTUSER.DAT`。読むだけで残しません）の `AppEvents` と `Control Panel\Sound` を `registry-sounds.reg` にし、prefix に 1 回だけ入れます（そのあとは「サウンド」のダイアログでの利用者の設定です）。イメージは Windows を D: に置いて作られていて、スキームの音が `D:\Windows\Media\…` なので、インストールした Windows 7 と同じく `C:\Windows\Media\…` に直します（前の版が D: のまま入れた prefix は、次の `setup.sh` で C: に直します）。起動音は `imageres.dll` のリソース（WAVE 5080）です |
| `mmc.exe`、`mmcndmgr.dll`、`filemgmt.dll`、`services.msc`、`servdeps.dll`、`devmgr.dll`、`WindowsShell.Manifest` | 管理コンソールと、「サービス」（`servdeps.dll` はプロパティの「依存関係」タブ）「デバイス マネージャー」。`WindowsShell.Manifest` は `C:\windows` に置きます（Windows 7 の comctl32 が、プロパティのシートをテーマで描くのに読みます） |
| アクセサリ（`calc.exe`、`charmap.exe` と、文字の名前を持つ `getuname.dll`（無いと起動しません）、`mspaint.exe`、`wordpad.exe`、`SoundRecorder.exe`、`SnippingTool.exe`、`StikyNot.exe` と、この 2 つが使う手書きの部品 `InkObj.dll`、`rtscom.dll`、`InkDiv.dll`、`tpcps.dll`、`InkEd.dll`、`wisptis.exe`、外字エディター `eudcedit.exe` と、それが起動で作るヘルプ ウィンドウの代理 `HelpPaneProxy.dll`、`UIRibbon.dll`、`syncui.dll`、コマンド プロンプト `cmd.exe`（64bit と 32bit。32bit のプログラムのバッチ ファイルは syswow64 のもので動きます。prefix の Windows 10 ではなく Windows 7 のバージョンを見せ、起動時の著作権の行は Windows 7 の winbrand.dll で出します）、タスク マネージャー `taskmgr.exe`（64bit と 32bit。Ctrl+Shift+Esc で開くのは 64bit のもの。Linux のプロセスも並びます。CPU の使用率は Wine の `pcwum-processor-counters` の pcwum.dll が答えます。「サービス」のボタンは Windows 7 の「サービス」を開きます。「リソース モニター」は、開く先のプログラムを入れていないので何も開きません）、拡大鏡 `Magnify.exe`（「コンピューターの簡単操作」のフォルダ。描画は Wine の magnification.dll（Wine の `dlls-win7-magnifier`）で、Windows 7 の Magnification.dll は Wine の user32 にない win32k の呼び出しで描くので使いません。Windows 7 のバージョンを見せるのでデスクトップ コンポジションがなく、Windows 7 の Basic やクラシックと同じく画面の上にドッキングします。全画面とレンズは使えません））、ゲーム（ソリティア、スパイダ ソリティア、フリーセル、ハーツ、マインスイーパ、Purble Place、上海、Chess Titans）、Windows Media Player 12（64bit と 32bit。Windows 7 と同じく 32bit のもので開きます。ファイルの関連付けも。ネットワーク共有と DRM の部品は入れません）、Jet 4.0・DAO・32bit の ADO と OLE DB、`drivers\gm.dls` | Windows 7 自身のプログラム。それぞれのファイルを持つコンポーネント（WinSxS）と、その言語の文字列のコンポーネントを取り出し、マニフェストに書かれた置き場所（`apps/GROUP.json`）、スタート メニューの項目、レジストリ（`registry-apps-GROUP.reg` と `-wow64.reg`）を作ります（`w4w extract-win7` の `APPS`）。prefix は Windows 7 と同じ場所に置き、同じ名前の Wine のプログラム（WordPad、コマンド プロンプト、タスク マネージャー）は native にし、ペイントとワードパッドのリボン（`UIRibbon.dll`）も 64bit と 32bit の両方に置いて native にします。ワードパッドは MFC（`mfc42u.dll`）と Wine の `urlmon-unc-intranet`（設定の XML の DTD の既定値）も使います。項目は Linux のプログラムと同じフォルダ（「アクセサリ」「ゲーム」）に 1 回だけ作り、名前は Windows 7 と同じく desktop.ini で付けます（Windows 7 はそれを gameux.dll などのリソースで書きますが、prefix のその DLL は Wine のものなので、抽出のときにメディアの .mui から読んだ文字列を書きます）。フォルダも Windows 7 と同じく英語の名前（Accessories、Games）で作り、desktop.ini で日本語の名前を付けます（最初のログオンでスタート メニューのよく使うプログラムに入る電卓などを、Windows 7 はこの英語のパスで探します）。ゲームの項目はゲームそのものを開きます（Windows 7 では「ゲーム」フォルダを通します）。外字エディターの項目は、Windows 7 では新しいユーザーごとのスタート メニュー（Default のプロファイル）に作られますが、ここではほかの項目と同じ共通のフォルダ（「アクセサリ」の「システム ツール」）に作ります。外字の登録（`EUDCCodeRange` と `HKCU\EUDC`）は XP や Windows 2000 と同じものを入れ、描いた文字はほかのプログラムの文字にも出ます（Wine `comctl32-treeview-width-after-custom-draw`、`win32u-drawcaptiontemp-pushed-dither`）。`gm.dls` は MIDI のソフト シンセ（`swsynth.dll`、64bit と 32bit。Wine の `setupapi-win7-network-components` が Drivers32 から読みます）の音色です。Windows 7 の Common Controls 6 は Wine の `control-win7-system-page` が渡します |
| `img0.jpg`、User Account Pictures、スタートメニューの `desktop.ini` | 壁紙、利用者の画像、スタートメニューのフォルダの日本語の名前 |
| `Resources\Themes\*.theme`、`Resources\Ease of Access Themes\*.theme`、`Web\Wallpaper`、`Globalization\MCT`（国のテーマ。日本語なら「日本」）、`PhotoMetadataHandler.dll`、`mctres.dll` | 個人設定のテーマの一覧と背景の画像（Wine の prefix の小文字の `windows\resources\themes` に置きます。前の版が作った `Resources\Themes` はそこへ移します）。PhotoMetadataHandler.dll は画像の縮小版を作るクラスで、Windows 7 と同じくサムネイルのキャッシュの代理プロセス（dllhost.exe）で動きます（その結果のビットマップを Wine の `combase-rpcss-cross-process-calls-one-surrogate` が別のプロセスへ渡します）。mctres.dll は国のテーマの名前。`w4w win7 stage` が国のテーマを Windows 7 の既定と同じく `InstalledThemes\MCT` に登録します |

取り出したファイルには手を加えません。prefix には、Windows 7 と同じく DLL の隣の言語のフォルダに MUI ファイルを置き
（`system32\ja-JP\shell32.dll.mui`）、Wine がそれを読みます（Wine のパッチ `ntdll-mui-files`。言語に依存しない DLL で見つからない
リソースを、その DLL の MUI ファイルから探します）。名前を変えて置くもの（`w7-explorer.exe`、`w7actxprxy.dll`）は、MUI ファイルも
その名前にします。

### レジストリ

Windows 7 は、部品（component）ごとのマニフェスト（`WinSxS\Manifests`）にファイルとレジストリの値を書いています。
`w4w manifests` が、上のファイルの部品のマニフェストから、レジストリのキーと値、設定の既定値（configuration の schema）を
`.reg` にします。インストール済みの Windows のレジストリを丸ごと移すことはしません。使うファイルの部品が登録するものだけを入れます。
アイコンを番号（`shell32.dll,3`）で指す値は、リソースの ID（`shell32.dll,-4`）に直します（ID は Windows 7 と Wine の shell32 で同じ
ですが、並びは違います）。32bit の部品は自分のマニフェスト（`wow64_`）を持つので、32bit の登録（`registry-wow64.reg`）も同じように作り、
32bit の regedit で入れます。テキスト ファイルの種類とアイコンは notepad の部品から取ります（開くのは Wine の Notepad です）。

Windows 7 の comdlg32 の部品が登録する `FileOpenDialog`（シェルの「参照」が開くダイアログ）は、`w4w win7` が Wine の comdlg32 の
ダイアログに向けます（部品のファイルは Wine のものなので、取り出しません）。

ネットワークのコンポーネント（クライアント、サービス、プロトコル）は INF からセットアップで入るもので、マニフェストに登録が
ありません。`registry-network.reg` には、イメージの SYSTEM ハイブ（`Windows\System32\config\SYSTEM`。取り出して読むだけで、
残しません）から、そのクラスのキーと `Control\Network` のキーを入れます。`Control\Network` の `Config`（コンポーネントの
バインド）は入れず、Windows 7 と同じく netcfgx.dll がセッションのアダプタに合わせて作ります。アダプタのクラスはキーそのもの
だけで、アダプタは Wine の `setupapi-reactos-network-adapters` と `setupapi-win7-network-components` が Linux のインターフェイスから作ります。クラスの `IconPath` は `C:\w7\res\setupapi.dll` に
書き換えます。

## prefix（`w4w win7`）

`.local/prefix-win7` は WoW64 の prefix で、XP の prefix と同じ考え方で作ります。

- Windows 7 のシェルの DLL は `C:\w7\native`（64bit）と `C:\w7\wow64`（32bit）に置き、`system32` と `syswow64` に写します。
  どのプログラムがどれを使うかは、下の「どのプログラムが Windows 7 の DLL を使うか」のとおりです。
- Windows 7 の Common Controls 6 は `C:\w7\comctl32.dll`（32bit は `C:\w7\wow64\comctl32.dll`）に置きます。Windows 7 のシェルの
  セッションでは、シェル（`w7-explorer.exe`）と、ほかのプログラムの中の Windows 7 の DLL（Windows のフォルダーなど、Windows 7 の
  置き場所にあるもの。`ntdll-win7-system-properties-comctl32`）がこれを使い、プログラム自身とその DLL は Wine の Common Controls 6 のままです
  （Wine のパッチ `ntdll-external-win7-comctl32`。Windows 7 の comctl32 をプログラムに使わせると Wine のアプリが壊れるため）。
  サムネイルを作る `dllhost.exe` は、Wine の Common Controls 6 のままにします。
- `HKLM\...\Winlogon` の `Shell` を `w7-explorer.exe` にします。
- 利用者のフォルダー（ドキュメント・ピクチャ・ミュージック・ビデオなど）、パブリックのフォルダーとライブラリは Windows 7 と同じ日本語の名前で出ます
  （desktop.ini と、Windows 7 の読み取り専用の代わりのシステム属性。Linux のフォルダーへのリンクになっているものには書きません）。
- フォントのつなぎ（FontLink）と置き換え（FontSubstitutes）は日本語の Windows 7 と同じです（MS Shell Dlg は MS UI Gothic、
  MS Shell Dlg 2 は Tahoma、Segoe UI には Tahoma とメイリオ。参照用の実機で読んだ値）。古い形のダイアログの文字も Windows 7 と
  同じフォントです。以前に取り出したファイル（MS UI Gothic と Tahoma が無い）では、これまでどおりメイリオ UI で代わりにします。
- 見た目: ClearType（Windows 7 の既定。色の付き方も Windows 7 と同じ: Wine の `win32u-external-win7-cleartype`）、Aero のテーマ（`prefix/theme-settings.c`）。テーマのフォント（メイリオ 9pt）を利用者の
  フォントとして保存します（`prefix/theme-fonts.c`。Windows でテーマを当てたときと同じ。日本語のフォント名はテーマの MUI にあるので、
  prefix の言語で動かします）。壁紙は Windows 7 と同じく `TranscodedWallpaper.bmp` に変換して使います。
- 「ドキュメント」は Linux のホーム（`H:`）です（XP のシェルと同じ）。
- 「デバイスとプリンター」: 上の表の Function Discovery などのファイルを `system32` に置き、`registry-devices.reg` を入れ、
  デバイスのメタデータの置き場（`C:\ProgramData\Microsoft\Windows\DeviceMetadataStore`。無いとプロバイダーが終了します）を作ります
  （`stage` が毎回確かめ、登録はその `.reg` が変わったときだけ入れます）。コンピューター本体、Wine のデバイス（マウス・キーボードなど）、
  CUPS のプリンターが出ます。プリンターの右クリック（印刷ジョブの表示、通常使うプリンターに設定、印刷設定、プリンターのプロパティ）と
  テスト ページの印刷も使えます。Wine 側はパッチ `dlls-win7-devices-and-printers`（デバイスの木構造とプロパティ、private namespace、NDR の式、プリンターの変更通知の中身など）。
  Wine の更新は Windows 7 の DLL のクラスの登録（`InProcServer32`）も Wine の shell32 のもので上書きするので（シェル項目のマーシャラーが
  "Apartment" になり、スレッドの間で項目を渡せなかった。プリンター フォルダーは Wine のものに戻った）、更新のあとインターフェースの proxy と
  一緒に Windows 7 の登録に戻します。
- 通知領域の音量: 上の表の `stobject` などを `system32` に置き、`registry-tray.reg` を入れます（「デバイスとプリンター」と同じく、
  登録はその `.reg` が変わったときだけ）。音量アイコンは Windows Audio サービス（Wine の `audiosrv-windows-audio-service`）が動いていることと装置のアイコン（`mmdevapi-win7-endpoint-icons`）を
  確かめて出ます。アイコンのクリックで開くフライアウト（`SndVol.exe -f`）は、Wine の `mmdevapi-winepulse-peak-meter`（ピーク メーター）、`user32-win7-calculate-popup-position`（タスクバーの上の
  位置）、`win32u-win7-dialog-keyboard-cues`・`comctl32-win7-trackbar-focus-cues`（マウスで開いたときはフォーカス枠を出さない）で Windows 7 と同じに出ます。prefix は Windows 10 を名乗り、
  `SndVol.exe` はそのときデスクトップの合成（Wine は有効と答えます）を前提にした枠を作るので、`SndVol.exe` だけ AppDefaults で
  Windows 7 にします。
- 日付と時刻: 上の表の `timedate.cpl` を `system32` に置き、`registry-settings.reg` を入れます（`tray` と同じ）。Windows 7 の
  timedate.cpl は shlwapi の序数 630 で「インターネット時刻」のタブを出すかを聞くので、Wine の `shlwapi-win7-registry-ordinals` がそれを持ちます。暦の関数
  （`kernelbase-calendar-date-functions`）、wkscli と logoncli（`wkscli-logoncli-forwarders`）、マニフェストの無い DLL の activation context（`ntdll-win7-module-activation-context`）、プロパティ シートのページのフォント（`comctl32-win7-propsheet-page-font`）、
  `Control_RunDLL` がアプレットに送るメッセージの順（`shell32-win7-cpl-messages`）も要ります。「インターネット時刻」は XP と同じく Linux の NTP です（architecture.md）。
- サウンド: 上の表の `mmsys.cpl` を「日付と時刻」と同じく置きます。装置の一覧は、各装置に文書の無いインターフェースを
  求めるので Wine の `mmdevapi-win7-sound-device-interface` がそれを返し（Windows 7 のセッションの 64bit だけ）、タイル表示で並べるので Wine の `comctl32-listview-tile-view` が list view の
  タイル表示を持ちます（タイルとアイコン・文字の位置は実機と同じ）。装置の名前は Wine の名前（「Out: default」など）で、状態の行
  （「既定のデバイス」）、既定の装置のチェック、レベル メーターはまだ出ません。「サウンド」「通信」のタブも開きます。
- 電源オプション: 上の表の `powercfg.cpl` と `powercpl.dll` を同じく置き、`w4w win7 stage` が powercpl.dll の電源プランのオブジェクト
  （`{5BFF4E02-D379-4050-A382-C6504A980D46}`）だけを登録します（コンポーネントの残りはコントロール パネルの窓の電源オプションの
  ページで、Windows 7 のコントロール パネルの窓が要るので入れません）。開くのは詳細設定のダイアログで、引数の無い `powercfg.cpl` も
  Wine の `shell32-win7-power-options` がそれにします。プランと値は Wine の `powrprof-power-plans` の powrprof がレジストリから読み書きし、「OK」「適用」で書くのは `comctl32-propsheet-lastchanceapply` の
  `PSN_LASTCHANCEAPPLY` のときです。「既定のプランの復元」も使えます。選んだプランの「ディスプレイの電源を切る」「スリープ」
  「休止状態」はセッションが X の DPMS と logind のスリープにします（architecture.md）。dui70 と duser は Wine に無いので、
  Wine のプログラム（control.exe や rundll32.exe）に builtin を指定しません（指定すると powercpl.dll が読み込めませんでした）。
  「復帰時のパスワードを必要とする」は Windows 7 では管理者の権限が要る灰色ですが、Wine は昇格したまま動くので変えられます
  （セッションはスタンバイから戻るとき `lock_on_suspend` のとおりロックします）。
- システムのプロパティ: 上の表の `SystemPropertiesComputerName.exe` と `sysdm.cpl`、`netid.dll` を同じく置きます。Windows 7 の
  sysdm.cpl には `CPlApplet` が無く、Windows 7 と同じく `SystemPropertiesComputerName.exe` から開きます（「ファイル名を指定して実行」の `sysdm.cpl` も。`control-shell32-rundll32-external-applets-from-run`）。「コンピューター名」タブ
  の netid.dll には Wine の netjoin.dll（`netjoin-licensing-check`）と `NetpwNameValidate`（`netapi32-name-validate`）が要り、シートとページが同じ Windows 7 の
  Common Controls 6 になるよう、Wine の `ntdll-win7-system-properties-comctl32` がこのプログラムに Windows 7 の Common Controls を使わせます。「変更」で決めた名前は
  XP と同じく Wine の `dlls-computer-name-to-linux` が Linux のホスト名にし（polkit がセッションの Windows 7 の見た目の画面でパスワードを聞きます）、
  Windows 7 と同じく再起動を求めるメッセージと「後で再起動する」が出ます。「システムの保護」と「リモート」のタブは入れていません。
  スタート メニューの「コンピューター」の「プロパティ」（`control system`、Wine の `control-win7-system-page`）は Windows 7 と同じくコントロール パネルの
  「システム」のページ（systemcpl.dll）を開きます。ページが import する slc.dll の関数を Wine の `slc-genuine-local` が持ち（ライセンス認証は「状態を確認できません」）、エディションの名前と
  ロゴは `w4w win7 stage` が `C:\Windows\Branding` に置く basebrd.dll（と MUI）と shellbrd.dll から出ます。左の「システムの詳細設定」は
  `SystemPropertiesAdvanced.exe` の「詳細設定」タブを開きます。「リモートの設定」「システムの保護」はそのタブが無いので「コンピューター名」
  タブで開きます。「Service Pack 1」の行は `w4w win7 stage` がレジストリに書く `CSDVersion`（Windows 7 SP1 と同じ「Service Pack 1」
  と 0x100）から出ます。版は Wine の既定の Windows 10 のままです（Wine の `Version` を win7 にすると、ページから「システムの保護」の
  リンクが消えました）。Windows エクスペリエンス インデックスは評価を実行していない Windows 7 と同じく「システムの評価を利用できません。」
  です（ページの裏のスレッドが評価の文字列とビットマップを COM で窓のスレッドに渡し、その受け取りを Wine の `combase-hbitmap-inproc-unmarshal` が直します。
  前は「システムの評価を取得しています」のままでした）。WinSAT とその「パフォーマンスの情報とツール」は入れていないので、そのリンクは何も
  開きません。左の「デバイス マネージャー」は Windows 7 の管理コンソール（mmc.exe）で開きます。
- ディスプレイ: 上の表の `Display.dll` と `shgina.dll` を同じく置き、`registry-settings.reg` に入れます（コントロール パネルの項目、
  デスクトップの右クリックの「画面の解像度」）。どちらも Windows 7 のコントロール パネルの窓（スタート メニューの「コントロール
  パネル」）の中のページです。窓の中の絵は 32bit のビットマップを縮めたもので、Wine の `user32-win7-stretch-keeps-alpha` がアルファを残して縮めます（前は窓が
  空でした）。ページの移動は 32bit の dllhost の `IOpenControlPanel` を通るので、Wine の `combase-32-bit-surrogate-from-64-bit` が 64bit のプログラムに 32bit の
  サーバーを出し、`w4w win7 stage` が ShellWindows の Wine の `InprocServer32`（64bit の側）を消します（Windows 7 と同じく
  explorer が持ちます）。「画面の解像度」で選ぶと Wine の `user32-align-rects` の `AlignRects` で「適用」が有効になり、「適用」は `user32-set-display-config` の
  `SetDisplayConfig` が `ChangeDisplaySettingsEx` にして X の解像度を変えます（`dlls-screen-resolution-to-linux` で次のログオンにも残ります）。Windows 7 と
  同じく「このディスプレイ設定をそのままにしますか?」が出て、15 秒で元に戻ります。「テキストやその他の項目の大きさの変更」の
  100%・125%・150% は `HKCU\Control Panel\Desktop\LogPixels` に書き（Wine の `ntdll-rtl-registry-user`）、次のログオンから効きます（「今すぐ
  ログオフ」も使えます）。タスクバーとアイコンも Windows 7 と同じく大きくなります（125% で 48 ピクセル。Wine の `win32u-external-win7-icon-size-dpi`）。「詳細設定」（アダプターとモニターのプロパティ）と「スクリーン セーバーの変更」はまだ開きません。
- 個人設定と「ウィンドウの色とデザイン」: Windows 7 の themecpl.dll（個人設定のページ）、themeui.dll、desk.cpl（Wine のものの
  代わりに native）を置き、`registry-settings.reg` に入れます。個人設定にはエディションのライセンスの値
  （`Personalization-Enabled`。テーマの比較には `Microsoft-Windows-DesktopWindowManager-Core-TransparencyAllowed` も）が要り、`w4w win7 stage` が `HKLM\Software\Wine\LicenseInformation` に入れます。ディスプレイの
  「配色の変更」と個人設定の「ウィンドウの色」は `desk.cpl,Advanced,@Advanced` で「ウィンドウの色とデザイン」を開き、Windows 7 と
  同じ見た目です（Wine の `dwmapi-composition-capable`、`shlwapi-property-bag`、`uxtheme-enum-theme-properties`、`shell32-win7-control-rundll-fields`、`shell32-display-html-extensions`: dwmapi の序数 106、shlwapi の `SHPropertyBag_`、uxtheme の序数 69 `EnumThemeProperties`、
  shell32 の `Control_RunDLL` の引数の読み方と themeui が作るクラス）。「適用」「OK」で、寸法、フォント、色が Windows 7 と同じく
  すぐ反映され、開いている窓（ほかのプログラムのものも）はクライアント領域の大きさを保ったまま枠が変わります（Wine の `shcore-create-thread-with-handle`、`dlls-win7-window-color-preview`、`win32u-refit-frames`）。
  プレビューも Windows 7 と同じに描きます（`dlls-win7-window-color-preview`）。`control desk.cpl`（引数なし、`,,3`、`,,4`）は Windows 7 と同じくディスプレイの「画面の解像度」、`,,2` は個人設定、`,,1` はスクリーン セーバーの設定を開きます（Wine の `shell32-win7-open-control-panel`。desk.cpl が個人設定を開くのに使う Open Control Panel オブジェクトも `shell32-win7-open-control-panel` です）。「ウィンドウの色とデザイン」での変更は個人設定に「未保存のテーマ」として
  出ます。テーマを適用すると、デスクトップの壁紙と色はログオンし直さなくてもすぐ変わります（Wine の `win32u-win7-reload-sys-colors`、`user32-ordinal-2000`）。.theme・.themepack のファイルを開くと（ダブルクリック）、Windows 7 と同じく個人設定の窓が開いてそのテーマが当たります（Wine の
  `shell32-win7-control-rundll-fields`、`control-win7-name`、`shell32-win7-cp-item-commands`。desk.cpl とテーマの適用は `C:\w7\w7-control.exe` が Windows 7 の DLL で動かします。
  個人設定の一覧と下の段も、開いたテーマのものになります: `control-win7-theme-file-page`）。「ClearType テキストの調整」は Windows 7 の
  cttune.exe を開き、選んだ設定（ClearType か標準、並び、コントラスト）を `HKCU\Control Panel\Desktop` に書きます。その後に
  起動したプログラムから効き（標準にしたときも、Wine の `win32u-shell-standard-smoothing` がセッションの fontconfig より優先します）、動いているシェルは次の
  ログオンからです。「詳細設定」は
  themeui.dll の「Windows Display Settings」を作り、それにはアダプターとモニターのプロパティ ページ（deskadp.dll、deskmon.dll）と、
  Wine に無いビデオ ドライバーのサービスの登録（`Control\Video\{GUID}\Video` の `Service`）も要ります。「ディスプレイ」には
  モニターの EDID の名前（VM なら「QEMU Monitor」）と推奨の解像度が出ます（ログオンの X サーバーのリセットの後、出力の EDID は
  プローブまで無いので、セッションが Wine の前に出力をプローブします。前はログオン直後に「Display1」でした）。
- ユーザー アカウント: 上の表の `usercpl.dll` と `shpafact.dll` を置き、`registry-settings.reg` に入れます。XP と同じく
  Linux のアカウントを扱います: `w4w win7 stage` が 64bit のアカウント プロバイダー（`bridge-wm/build.sh` の
  `linuxaccounts64.dll` を `C:\w7\bin\linuxaccounts.dll` に）と補助プログラム `account` を置き、`HKLM\Software\win4wine` の
  `AccountProvider` に登録します。Windows 7 では全員が Users に入り（Power Users は空）、「標準ユーザー」は sudo に入っていない
  人、「管理者」は sudo の人です（sudo のグループが無い Arch や Fedora では wheel）。アカウントの一覧（Wine の `netapi32-win7-user-accounts`）、パスワードの有無（`advapi32-win7-logon-user`）、自分と他の人のパスワードの変更と
  ヒント、名前、画像（shacct.dll の SAM、`samlib-win7-account-provider`。ヒントと画像は `HKLM\Software\win4wine\SAM\<RID>`）、種類の変更、
  作成（ログインできないロックされたアカウント。後でパスワードを付けられます）、削除（`userenv-win7-delete-profile`、`winsta-win7-console-session`、`winbio-no-units`。ホームは残ります）が
  Linux に反映され、管理者の権限が要るときは Windows 7 の見た目のパスワードの画面が出ます（polkit。setup.sh が
  XP と同じく `account-setup` を入れます）。盾の付いたリンクは昇格のモニカー（`ole32-win7-elevation-moniker`）で開きます。**既知の制限**: パスワードの
  削除は Windows のポリシーのメッセージで断ります（Linux に空のパスワードは作りません）。Guest アカウントは Linux に無いので
  オンにできません（「オン」を押しても変わりません）。画像は Linux の AccountsService には伝えません。左側の「環境変数の変更」は
  開きますが、「パスワード リセット ディスクの作成」（keymgr.dll のウィザードが Wine に無い）、「オンライン ID をリンク」、
  「ファイル暗号化証明書の管理」（rekeywiz.exe。EFS は Linux に無い）、「ユーザー プロファイルの詳細プロパティの構成」は開きません。
  「ユーザー アカウント制御設定の変更」は Windows 7 の画面を開き（`w4w win7 stage` が新しい Windows 7 と同じ既定の値を入れます）、
  値を書きますが、セッションでそれを読むものはありません。
- 「ユーザー アカウントと家族のための安全設定」のカテゴリ: Windows 7 Professional と同じく「ユーザー アカウント」「保護者による
  制限」「Windows CardSpace」「資格情報マネージャー」が並びます。保護者による制限はエディションのライセンスの値
  （`parentalcontrols-EnableFeature`）があるときだけ出て、カテゴリの名前もそれで変わるので、`w4w win7 stage` が一度だけ入れます。
  CardSpace の名前・アイコン・カテゴリは部品の登録には無く（Windows では .NET のセットアップが書きます）、同じく `w4w win7 stage`
  が入れます。アイコンは icardres.dll の MUI にしかなく、Wine の `user32-mui-icons` が MUI からアイコンを取り出します。**既知の制限**:
  「保護者による制限」は Linux に相当するものが無く、開こうとするとユーザーの一覧を読んだ後でカテゴリのページに戻ります
  （原因は未解明）。CardSpace は Windows と同じ「Windows CardSpace サービスを開始できません」のメッセージを出します（.NET 3.0 の
  サービスが無い）。資格情報マネージャーは資格情報コンテナーのサービス（vaultsvc）が無いので、Wine の `vaultcli-no-service` の vaultcli.dll が
  「コンテナーが見つからない」と答え、Windows 7 の「資格情報コンテナーまたは項目が見つかりません」のメッセージ（2 回）の後で
  説明だけのページになります（Windows 7 の vaultcli.dll はサービスが無いとシェルごと落ちていました）。
- 「時計、言語、および地域」の「地域と言語」: Windows 7 の intl.cpl で、Windows 7 Professional と同じ 4 つのタブ（形式・場所・
  キーボードと言語・管理）が開きます。intl.cpl が kernel32 に求める関数（ポリシーの確認、変更の通知、言語の属性）は Wine の `kernelbase-win7-intl-cpl` です。
  ポリシーは Windows と同じ `Software\Policies\Microsoft\Control Panel\International` の値を読みます（値が無ければすべて出ます）。
  表示言語を選ぶ欄は、エディションが許す表示言語の数（`Kernel-MUI-Number-Allowed`）が 1 のとき出ないので、Ultimate/Enterprise
  以外では `w4w win7 stage` が 1 にします。形式の変更は `HKCU\Control Panel\International` に書かれ、タスク バーの時計も追従します。
  **既知の差**: ロケールの名前は英語（「Japanese (Japan)」）で、システム ロケールは Linux のロケールに従います（「管理」タブから変えても
  セッションは読みません）。
- 「キーボードと言語」の「キーボードの変更」: Windows 7 の「テキスト サービスと入力言語」（input.dll）です。入力言語は XP と同じく
  `HKCU\Keyboard Layout\Preload` で、最初は Linux のシステムの配列（`w4w win7 stage` が一度だけ `session/keyboard.c seed` で入れます）、
  変えるとセッションの配列（setxkbmap / labwc）がすぐに従います（proxy がキーを見ます。Wine の `win32u-external-input-languages`）。配列の一覧（HKLM の
  Keyboard Layouts）は抽出時に Windows 7 の配列の部品（164 個）のマニフェストからレジストリだけを読み、配列の DLL は使いません
  （キーは XKB に従います）。「入力言語の追加」のチェックには Wine の `comctl32-treeview-checkbox-notify`、ダイアログの日本語には `ntdll-mui-files` が要ります。日本語の入力
  （fcitx5 と Mozc）は入力言語が英語でも使えます。**既知の差**: 言語の名前は英語（「English (United States)」）で、Microsoft IME
  の行はありません（IME は Linux 側のもの）。「言語バー」タブの設定はセッションでは使いません。
- 「デスクトップのカスタマイズ」の「フォント」: Windows 7 のフォント フォルダー（fontext.dll と、フォントを並べる fms.dll）で、Linux の
  フォント（ファミリーごと）と Windows 7 のフォントが並びます。fms.dll はフォントのファイルを GetFontFileInfo の大きさから得たパスで
  探すので、Windows と同じパス（ドライブ文字から）と大きさを返す Wine の `win32u-font-file-info` が要ります（前は最後の 1 文字が欠けて、レジストリの
  ファイル名で登録されたビットマップ フォントの 5 つしか出ませんでした）。Windows 7 のフォントは、Windows と同じ名前
  （「Meiryo & Meiryo Italic & ... (TrueType)」）でレジストリの Fonts キーに `w4w win7 stage` が入れます（名前は抽出時に部品の
  マニフェストから `fonts.json` に読みます）。
- 「ネットワークとインターネット」の「インターネット オプション」: Wine の inetcpl.cpl が開きます。コントロール パネルでの名前・説明・
  アイコンは Windows 7 の inetcpl.cpl（`C:\w7\res`）のもので、`w4w win7 stage` が一度だけ登録します。Windows 7 のタスクのリンクは
  Internet Explorer の登録を条件にしているので出ません。「セキュリティ」のタブのゾーンの名前と説明は、メディアの urlmon.dll.mui
  から抽出時に読み（`media.json`）、`w4w win7 stage` がレジストリに入れます（Windows 7 と同じ「制限付きサイト」など。Wine `urlmon-shell-zone-names`）。
- 「プログラムと機能」: Windows 7 の appwiz.cpl のページで、`appwiz.cpl`、コントロール パネルの「プログラムのアンインストール」、
  `control /name Microsoft.ProgramsAndFeatures` から開きます。Wine にインストールしたプログラム（64 ビット、32 ビット、ユーザー単位）が
  並び、アンインストール、変更、修復ができます。32 ビットのプログラムは、Windows と同じく 32 ビットの dllhost.exe がアンインストールします
  （Wine の `shell32-win7-programs-and-features`）。ページは自分の文字列とアイコンを `appwiz.cpl` の名前で読むので、`system32` に置きます。Wine の mshtml と mscoree が
  Gecko と Mono を入れるときに使う Wine の appwiz.cpl は、`control.exe` だけが内蔵のものを読みます。**既知の差**: 「Windows の機能の
  有効化または無効化」は、Wine に当たるものが無いので「見つかりません」になります。`appwiz.cpl,,2`（Windows の機能）と `,,3`
  （既定の設定）も「プログラムと機能」を開きます。
- 「新規作成」の「ショートカット」: 同じ appwiz.cpl の「ショートカットの作成」のウィザードが開きます。シェルはショートカットを隠しの一時ファイルに
  書いてから入れ替えるので、元のファイルの属性を残す Wine の `kernelbase-replacefile-keep-attributes` が要ります（前は作ったショートカットが見えませんでした）。
- 「コンピューターの簡単操作」と「自動再生」: Windows 7 の画面は開きますが、拡大鏡・ナレーター・自動再生などを Linux 側に結ぶものが
  無いので入れていません（カテゴリは「表示する項目がありません」になります）。
- コントロール パネルのほかの項目: 「フォルダー オプション」と「タスク バーと [スタート] メニュー」は `rundll32.exe shell32.dll,Options_RunDLL`
  を起動し、Wine の shell32 にはその入口が無いので、Wine の `rundll32-shell32-entry-points` が `C:\w7\w7-rundll32.exe`（`w4w win7 stage` が置く Wine の rundll32 の
  複製。WINE_PROGRAMS でないので Windows 7 の shell32 を使います）で動かし直します。Windows 7 と同じダイアログが開きます。「既定の
  プログラム」は Windows 7 のページ、「キーボード」「マウス」は Wine のダイアログです。「詳細な電源オプション」
  は `control.exe "powercfg.cpl",詳細な電源オプション` で、名前は applet を選ぶだけなので（Wine の `shell32-win7-applet-name`。前は名前が引数として渡り、
  powercfg.cpl がコントロール パネルの窓のページを開こうとして何も開きませんでした）、引数の無いときと同じく詳細設定のダイアログが
  開きます。そのダイアログは SysLink を持ち、powercfg.cpl は活性化コンテキストを外して（NULL で）作るので、Common Controls 6 の
  マニフェストを持たないプロセス（Wine の rundll32.exe）からは開きません（control.exe からは開きます）。Windows 7 の「電源オプション」
  のページ（powercpl.dll）は、実機と同じく「お気に入りのプラン」にバランスと省電力、「追加のプラン」に高パフォーマンスを出します
  （プランの「パーソナリティ」の値は、実機と同じく既定のプランの GUID です。Wine の `powrprof-power-plans`。バッテリ メーターの Flyout のキーは
  `w4w win7` が実機と同じく入れます）。
  「管理ツール」には「サービス」だけがあります。ほかの項目（コンピューターの管理、イベント ビューアー、タスク スケジューラ、ODBC、メモリ診断、
  iSCSI、PowerShell など）は、開くものが Wine に無いので入れていません。
- 管理コンソール: 「サービス」と「デバイス マネージャー」は Windows 7 の mmc.exe です。サービスは Wine のもので、開始、停止、スタートアップの種類の
  変更ができます。プロパティの「回復」の設定は保存されず、「拡張」の表示はありません。「依存関係」のタブに、読み込み順グループへの依存は出ません。
  デバイス マネージャーに出るのは、Wine が持つデバイスと、Linux のマウス、キーボード、USB のコントローラー・ハブ・機器、ディスク、CD/DVD ドライブです
  （Wine の `setupapi-input-devices` と `setupapi-win7-system-devices`。/sys と /proc から読み、名前は Windows 7 の INF と機器から取ります）。
  見るだけで、無効にはできません。抜き差しは、開き直すか「ハードウェア変更のスキャン」で一覧に反映されます。Windows 7 の INF に無い機器（USB 3 のコントローラーなど）は、
  Linux が知る名前で「ユニバーサル シリアル バス コントローラー」の下に出ます。デバイスの種類の名前とアイコンは Windows 7 の登録から入れます
  （クラスのインストーラーとフィルターは入れません）。
- 電源のアイコン: 充電器の抜き差しと電池の残量は、Windows が全部の窓に送る `WM_POWERBROADCAST`（`PBT_APMPOWERSTATUSCHANGE`）で変わります。
  Wine は送らないので、proxy が 2 秒ごと（電池が無ければ 30 秒ごと）に `GetSystemPowerStatus` を見て、変わったときに送ります。
- 時計のフライアウト: 時計のクリックで開くフライアウトのカレンダー（Windows 7 の Common Controls 6 の月のカレンダー）は、Vista からの
  暦の関数を使うので、Wine の `kernelbase-calendar-date-functions` がそれを持ちます（引数の順や範囲、エラーは Windows 7 で測ったとおり）。日本語の日付の書式
  （長い日付に曜日が無く、曜日は時計の下に出る。短い日付は `yyyy/MM/dd`）、省略した月の名前、元号の数え方も `kernelbase-calendar-date-functions` で Windows 7 に
  合わせています（XP でも同じ書式です）。カレンダーが数字の前に入れる左から右への記号は、Windows と同じく描きません（`gdi32-bidi-format-controls`）。
- ネットワーク接続: 上の表のネットワークのファイルを置きます。Windows 7 と同じく、コントロール パネルの「ネットワークとインターネット」の
  「ネットワークと共有センター」の「アダプターの設定の変更」から開きます（`ncpa.cpl` からも）。共有センターの地図（このコンピューター →
  ネットワーク → インターネット）とアクティブなネットワーク（名前、場所、アクセスの種類、接続）は、Windows 7 ではネットワークの場所の
  認識（NLA）のサービスの非公開の Network List Manager が出すもので、Wine の netprofm.dll（`netprofm-win7-private-list-manager`）がプロセスの中で持ちます。
  ネットワークはゲートウェイの MAC と DNS サフィックスで見分け、Windows 7 と同じく「ネットワーク」「ネットワーク 2」…と名前を付けて
  レジストリ（`NetworkList`）に残します。ゲートウェイの無いインターフェイスは「識別されていないネットワーク」です。通知領域には
  ネットワークのアイコン（pnidui.dll）が出て、クリックで Windows 7 と同じフライアウト（VAN.dll。「現在の接続先」、ネットワークと
  アクセス、「ネットワークと共有センターを開く」。`netman-static-client-security`、`control-win7-name`）が開きます。無線のインターフェイスがあれば、
  範囲の無線のネットワークも並び、接続（キーの入力と「自動的に接続する」）、切断、一覧の更新ができます（ネットワークの「プロパティ」は開きません）（`wlanapi-win7-wireless-networks`。設定の補助を
  通して NetworkManager が行います。名前を出さないネットワークは並びません）。Windows 7 ではネットワーク接続のサービス（netman）が接続を持ちますが、
  prefix にそのサービスは無いので、Wine の netman.dll（`netman-win7-connections`）が接続マネージャーをプロセスの中に作ります（`w4w win7 stage` が
  クラスに `LocalServerInProcess` を付け、Wine の `combase-local-server-in-process` がローカル サーバーの求めをプロセスの中にします）。接続は Linux の
  Ethernet と無線のインターフェイスで（`setupapi-reactos-network-adapters`、`setupapi-win7-network-components`。名前の変更は `netman-win7-rename`）、「プロパティ」は Windows 7 と同じコンポーネントの一覧と
  アイコンと日本語の名前（`setupapi-win7-network-components`）を出し、「インターネット プロトコル バージョン 4 (TCP/IPv4)」のプロパティは今の設定（NetworkManager
  のプロファイル）を出して、「OK」で IP アドレス、サブネット マスク、デフォルト ゲートウェイ、DNS サーバーを NetworkManager の
  プロファイルに書きます（`iphlpapi-win7-internal-store`、`dnsapi-dhcpcsvc-mswsock-win7-apply`。設定の補助の `ipv4-set`）。Windows 7 と同じく、新しいアドレスはその場で効き、再起動は求めません（TCP/IP の画面は NetBIOS over TCP/IP のサービス（NetBT）のキーを開けないと再起動を求めるので、`w4w win7 stage` がそのキーを入れます）。「状態」と「詳細」は今のアドレスを出します。「状態」の
  IPv4/IPv6 の接続は、ネットワークの場所の認識（NLA）のサービスが無いので「接続していません」と出ます。「無効にする」「診断する」は
  何もしません。TCP/IP のコンポーネントの通知オブジェクト（tcpipcfg.dll、netcfgx.dll）は INF からの登録なので、`w4w win7 stage`
  が登録します。
- `w4w win7 stage` は毎回のセッションの前に動き、Wine の更新で上書きされた DLL と登録（「コンピューター」「コントロール パネル」
  「ネットワーク」の名前など）を入れ直します。

### どのプログラムが Windows 7 の DLL を使うか

Windows のアプリのファイルを開く・保存するダイアログを Windows 7 の形にするため、ダイアログが読み込む DLL は
アプリにも使わせます。それ以外の DLL はシェルだけです。

| プログラム | Windows 7 の DLL | 設定 |
|---|---|---|
| シェル（`w7-explorer.exe`） | 上の表のシェルの DLL すべて（14 個）と、Windows 7 の Common Controls 6 | AppDefaults で `native` |
| Windows のアプリ（64bit と 32bit） | ファイルのダイアログの 10 個（`explorerframe`、`shell32`、`shlwapi`、`propsys`、`shdocvw`、`dui70`、`duser`、`profapi`、`thumbcache`、`linkinfo`） | DllOverrides で `native,builtin` |
| Wine 自身のプログラム（デスクトップの `explorer.exe`、サービス、`start`、`winemenubuilder`、`winebrowser`、`control`、`rundll32`、`winecfg` など） | なし | AppDefaults で `builtin` |
| サムネイルを作る `dllhost.exe` | ファイルのダイアログの 10 個（Common Controls 6 は Wine のもの） | AppDefaults で comctl32 だけ `builtin` |

アプリの中では、Windows 7 の DLL は Windows 7 の Common Controls 6 を、アプリ自身は Wine の Common Controls 6 を使います
（Wine のパッチ `ntdll-external-win7-comctl32`）。

Windows 7 の DLL でうまく動かないアプリには、Wine の DLL を使わせることができます（ファイルのダイアログは Wine のものに
なります）。実行ファイルの名前で指定し、prefix に記録されるので、次からもそうなります。

```sh
.local/bin/w4w win7 builtin .local/prefix-win7 app.exe          # Wine の DLL にする
.local/bin/w4w win7 builtin .local/prefix-win7 app.exe --undo   # Windows 7 の DLL に戻す
```

一度だけ試すときは、セッションの端末から
`WINEDLLOVERRIDES="$WINEDLLOVERRIDES;explorerframe,shell32,shlwapi,propsys,shdocvw,dui70,duser,profapi,thumbcache,linkinfo,comctl32=b" wine app.exe`
のように起動します（セッションが入れている値に足します）。

## テーマ（ベーシックとクラシック）

既定は Windows 7 ベーシックです。`scripts/setup.sh --shell win7 --theme classic`（入れた後なら
`.local/bin/w4w win7 theme .local/prefix-win7 classic`。戻すときは `basic`）で、Windows 7 の「Windows クラシック」にします。
セッションの中で実行すると、すぐに変わります（太字の描き方だけは次のログオンからです）。

- クラシックは、ビジュアル スタイルなしで、実機の Windows 7 の値に合わせます（`prefix/theme-settings.c` の `win7-classic`）。
  枠 1（パディングなし）、スクロールバー 16、キャプションとメニュー 18、小さいキャプション 12x15、字体は classic.theme のもの
  （themeui.dll の文字列 2037〜2042。日本語は MS UI Gothic 9 pt、英語は Tahoma 8 pt。キャプションは太字）、壁紙なし（背景 58 110 165）、
  リンクの色（HotTrackingColor）0 0 128。ほかの色は Wine のクラシック（Windows スタンダード）で、Windows 7 と同じです。
- フォルダの窓の DirectUI は、クラシックでは `System32\shellstyle.dll`（Aero の `Themes\Aero\Shell\NormalColor` のものとは別の、
  クラシック用のもの）を使います。無いと窓が空のままなので、取り出し（`EXTRACT_VERSION` 27）と prefix が置きます。
- スタートボタンは、実機と同じく explorer が層状の Button から WM_PRINTCLIENT で絵をもらい、アルファなしの
  UpdateLayeredWindowIndirect で出します（Wine のパッチ `win32u-comctl32-win7-classic-start-button`）。フォーカスの点線は DC の文字と背景の色で XOR します（`user32-external-xp-message-boxes`）。
- MS UI Gothic の太字（キャプション、スタートボタン）は、Windows と同じく埋め込みのビットマップを 1 px 太らせて描きます。
  そのため、クラシックでは Wine の `AntialiasFakeBoldOrItalic` を `N` にします（ベーシックに戻すと消します）。
- 窓の閉じる・最小化・最大化のボタンの記号と、スタートメニューの「すべてのプログラム」とシャットダウンの矢印は Marlett です。
  Windows の Marlett はヒンティングで大きさごとに形を整えています（Wine の Marlett にはヒンティングが無く、矢印は×印です）。
  そのため、取り出し（`EXTRACT_VERSION` 28）がメディアの `marlett.ttf` を取り、prefix が `Fonts` に置きます。Windows 7 は Marlett を
  ClearType でも滑らかにしないので、Windows 7 のシェルの Wine もそうします（`win32u-win7-marlett-mono`）。
- シャットダウンのボタン（分割ボタン）は、テーマの無いボタンの Windows 7 の大きさ（文字と余白に横 5 px、縦 7 px。分割の部分は
  記号より 1 px 広い）で描きます（`comctl32-win7-classic-buttons`）。

## カーソルとログオン画面

- カーソル: `greeter/cursors.c`（`.local/bridge/cursor-theme --win7`）が、Windows 7 の Aero の配色（shell-cursors の部品のマニフェストにある既定の割り当て）の
  `.cur`・`.ani` を X のカーソルのテーマ `win4wine-win7` にします。画像の影は Windows 7 のファイルに入っているものです。待ち（`aero_busy.ani`）と
  バックグラウンドで作業中（`aero_working.ani`）は動くカーソルです。Wine のアプリも Linux のアプリも、このテーマのカーソルを使います。
- ポインターの配色: 「マウスのプロパティ」の「ポインター」は Windows 7 と同じ 12 の配色（Windows Aero、その大きいサイズ、
  Windows スタンダード、Windows 黒、Windows 反転色、拡大ポインター）を並べ（`w4w win7 stage` がファイルと一覧を入れます。
  名前は Wine の `kernelbase-indirect-string-environment`）、選んだ配色（テーマが決める配色も）を Wine のアプリのシステムのカーソルにします（`user32-win7-pointer-scheme`。Aero のままなら
  上の X のテーマ）。起動中のプログラムも Windows 7 と同じくすぐ変わります（`user32-win7-pointer-scheme`）。**既知の制限**: ルート ウィンドウと
  Linux のアプリは Aero のテーマのままです。
- ログオン画面: `greeter/win7-greeter.c`（LightDM の greeter。`bridge-wm/build.sh` が作り、`greeter/install.sh --win7` が
  `/usr/local/libexec/win4wine-win7-greeter` に入れます）が、Windows 7 の LogonUI の画面を描きます（`greeter/w7logon.c`）。
  背景（imageres.dll。画面の縦横比に近いもの）、利用者の写真とその枠、パスワードの欄と矢印のボタン、下のボタンと文字（authui.dll と
  その MUI。字体は MUI の指定で、日本語はメイリオ、英語は Segoe UI）、エディションの名前（basebrd.dll）は、メディアのファイルの
  ものです。大きさや位置は authui のレイアウトのファイル（UIFILE）と、Windows 7 SP1（日本語は実機の 1024x768 と 1280x800、
  英語は VirtualBox の英語版の 1152x864）で測ったものです。パスワードが違うときのメッセージ、
  シャットダウンのボタンと、その横の ▲ のメニュー（再起動、スリープ・休止状態（できる場合）、シャットダウン）があります。
  利用者の写真は、LightDM（AccountsService）に設定されたものか、Windows 7 の既定の `user.bmp` です。
  利用者の名前は、実機と同じくフル ネーム（LightDM の表示名。ロック画面では `/etc/passwd` の GECOS の最初の欄）を出し、
  無ければログイン名を出します。一覧の順は実機の Windows 7 SP1 と同じくログイン名の順です。
  下のボタンにポインタを置くと 0.5 秒後にツールチップを出し、Caps Lock が入っているとパスワードの欄の下に警告を出します。
  セッションのある利用者は、一覧の名前の下に「Logged on」（日本語版は MUI の文字）と出します。
- パスワードの無い利用者は、選ぶ（Enter かクリック）と何も聞かずにログオンします。利用者が 1 人だけのときは小さな枠で出し、
  自動ではログオンしません（ログオフしたばかりのセッションに戻ってしまうためです）。
- Ctrl+Alt+Delete: `/etc/win4wine/win7-greeter.json` の `"ctrl_alt_del": true` で、先に「Press CTRL + ALT + DELETE to log on」
  （日本語版は MUI の文字）を出します。その後の画面には「キャンセル」があり、これか Esc で戻ります（一覧から利用者を選んだ画面は
  「ユーザーの切り替え」のままです）。ロック画面も同じ設定に従います。`greeter/install.sh --win7` は、すでにある Windows 7・XP・
  Windows 2000 のログオン画面の設定からこの値を引き継ぎます（無ければ false）。
- コンピューターの簡単操作: ログオン画面とロック画面の左下のボタンで、Windows 7 の窓を出します（`greeter/w7ease.c`。文字と
  アイコンは `Utilman.exe` と MUI、枠・ボタン・チェックボックスは aero.msstyles。`EXTRACT_VERSION` 51）。6 つの項目のうち、
  固定キー機能とフィルター キー機能は X サーバーのキーボード拡張で効き、セッションが始まる（ロック画面ではロックを解除する）と
  元に戻ります。ナレーター、拡大鏡、ハイ コントラスト、スクリーン キーボードは灰色で、選べません。`Utilman.exe` が無いと
  ボタンは何もしません。
- 利用者が複数いるときは、Windows 7 と同じく、まず利用者の一覧（小さな枠の写真と名前、名前の順、1 行で中央）を出し、
  選んだ利用者の写真とパスワードの欄の下に「ユーザーの切り替え」のボタンを出します。クリックか矢印キーと Enter で選び、
  「ユーザーの切り替え」・Esc・Alt+W で一覧に戻ります。枠の絵（authui.dll）、間隔、位置、ボタンの大きさは実機
  （1280x800、2 人と 4 人、長い名前）で測りました。5 人（幅の狭い画面では 4 人など）より多いと行に分かれ、
  4 行目からはスクロールします（ホイール、スクロール バー、矢印キー。1280x800・1024x768・800x600、15 人と 27 人で
  測りました）。入らない名前は「...」で切ります。
- ログオン後と終わるとき: パスワードを入れた（パスワードの無い利用者は選んだ）ときからシェルが動き出すまで「ようこそ」（ロック
  画面もパスワードを確かめる間は「ようこそ」）、ログオフ中は「ログオフしています...」、終了と再起動では
  「シャットダウンしています...」を、ログオン画面の背景に回る印と一緒に出します（`greeter/w7-splash.c`）。文字は
  winlogon.exe と wininit.exe の MUI、回る印は imageres.dll の BITMAP 5000〜5004（18 コマ）、並び方は authui のレイアウト（状態の表示）と
  実機で測ったものです。プレフィックスの元のファイル（`w4w extract-win7` の出力）を使うので、`--greeter` なしでも出ます（session.json の `welcome_screen` で止められます）。
  ログオフの後は、X サーバーが終わるまで回る印の最後のコマも画面に残ります。ログオンの後は、デスクトップの後ろに
  利用者の壁紙を置きます（`w7-splash desktop`）。実機と同じく、ログオフではタスク バーが消えて壁紙だけになり、それから
  「ログオフしています...」が出ます。
- 管理者のパスワード: Linux が管理者のパスワードを求めるとき（polkit。設定の画面で Linux の設定を変えるときなど）、X11 の
  セッションの polkit のエージェント（`session/polkit-agent.c`）が、Windows 7 のユーザー アカウント制御の資格情報の画面の形で
  聞きます（`greeter/permission-w7.c`）。セキュリティで保護されたデスクトップと同じく画面を暗くし（明るさ 80/255）、Basic の枠、
  盾の帯、プログラムと操作、polkit のメッセージ、選んだ利用者のタイル（写真と枠、名前、パスワードの欄）、「はい」「いいえ」を出します。
  枠・ボタン・タイルの背景は aero.msstyles（`greeter/aero.c` が形式 4 を読みます）、盾・エラー・プログラムのアイコンは
  imageres.dll、写真の枠は authui.dll、文字はメイリオか Segoe UI です。位置と大きさは実機（管理者に資格情報を求める設定、
  `ConsentPromptBehaviorAdmin` 1 で出したもの）で測りました。パスワードが違うときは Windows 7 と同じく、エラーの分だけ高くなって
  画面の中央に残ります。言葉は win4wine のもの（XP の画面と同じ）で、「詳細を表示する」はありません。利用者の写真は Linux の
  アカウントのもの（AccountsService）か Windows 7 の既定の `user.bmp` です。キーボードとポインタはこの画面が持ちます（XP と同じ）。
  ロック画面（Win+L、スタートメニューの「ロック」、スリープの前）は Windows 7 の Win+L の画面です（`greeter/shell-lock.c`。
  [architecture.md](architecture.md) の「スクリーンセーバーとロック画面」）。利用者にパスワードが無いとき（`passwd -S` が NP）は
  小さな枠のタイルを出し、選ぶと解除します（確かめるのは PAM で、断られたらパスワードの欄を出します）。Ctrl+Alt+Delete、
  ツールチップ、Caps Lock の警告、「コンピューターの簡単操作」はログオン画面と同じです。スクリーンセーバーは個人設定の「スクリーン セーバーの設定」で
  選んだ Windows 7 のもの（バブル、ラインアート、リボン、ブランク、写真、3D テキスト）を、XP と同じくセッションが `/s` で起動します。
  「再開時にログオン画面に戻る」ではその後ろにロック画面を出します。
  ユーザーの切り替えでは、実機と同じくロック画面を見せずに「Please wait...」（日本語版は MUI の文字）を回る印と一緒に出し、
  ログオン画面に移ると黒くします（その間もロックしています）。切り替えやロックの解除が来ないときは、キーやクリック、
  または時間切れで、ロック画面に戻ります。ロックとユーザーの切り替えではログオフの音（`WindowsLogoff`）、解除と
  入り直しではログオンの音（`WindowsLogon`）を、実機の Windows 7 SP1 と同じく鳴らします。

## セッション

session.json（`~/.config/win4wine/win7-session.json`）の `"shell": "win7"` で、supervisor は次のように動きます。

- `C:\w7\w7-explorer.exe` を起動し、`w4w win7 stage` を使います。ようこそ画面は Windows 7 のもの（下の「カーソルとログオン画面」）で、共有の prefix を用意する前に出します。
- `WIN4WINE_SHELL=win7` を設定します。Windows 7 のためだけの Wine のパッチ（`server-external-stored-dacl`、`ntdll-external-win7-readonly-folders`、`dlls-external-win7-start-button`、`shell32-external-win7-notify-icon`、`dlls-external-win7-keys-folder-windows` の一部）は、これがあるときだけ効きます。
- Linux の窓は、アプリ（X11 の `WM_CLASS`、Wayland の app_id）ごとにタスクバーのボタンにまとまります（proxy が窓に
  AppUserModelID を付けます）。スタートメニューにあるアプリなら、ジャンプリストの題とアイコンはそのアプリのもので、
  「タスク バーにこのプログラムを表示する」で固定でき、固定したボタンから起動できます（`session/linux-apps.c` が
  `C:\xp\linux-apps\relaunch.tsv` に名前・コマンド・アイコンを書き、proxy が Windows 7 の shell32 と同じ窓のプロパティ
  （AppUserModel の RelaunchCommand、RelaunchIconResource、RelaunchDisplayNameResource）に付けます。以前は題が "proxy" でした）。
- Linux のトレイアイコン（StatusNotifierItem と XEmbed）は、Windows 7 の通知領域に出ます（Wine の `shell32-external-win7-notify-icon`）。
- 自動起動: Run キー（全ユーザーの 64bit と 32bit、ユーザー）と「スタートアップ」のフォルダのプログラムを、ログオンごとに
  1 回起動します（Wine の `wineboot-win7-session-info`。前は RunOnce だけでした）。付箋は、開いたままログオフすると次のログオンで
  また開きます。
- 「バージョン情報」（`ShellAbout`）は、どのプログラムでも Windows 7 のものが開きます
  （Wine の `comctl32-win7-shell-controls-in-programs`、`kernelbase-win7-about-version`）。使用者の名前は、レジストリに
  無ければ `w4w win7` がログイン名を入れます。
- サウンド: ログオンのたびに Windows 7 の起動音（`imageres.dll` のもの）、ログオフ、シャットダウン、再起動で `SystemExit` が鳴ります。
  どちらも explorer が自分で鳴らします（supervisor も鳴らすと音が重なります）。
  メッセージ ボックスと MessageBeep はスキームの音を鳴らします（Wine の `message-beep-sound-scheme`。前は X のベル）。
- 日本語入力は XP のシェルと同じ fcitx5 + Mozc です。入力モード（「あ」など）は通知領域に出て、Wine のアプリでは窓の中で
  変換します。
- Windows のアプリがスタートメニューに作るショートカットは、「すべてのプログラム」に並びます。
- ファイルを開く・保存するダイアログ: Windows のアプリ（64bit・32bit）は Windows 7 のダイアログです（一覧は Windows 7 の shell32 と
  explorerframe が描きます。ダイアログの枠は Wine の comdlg32 で、Windows 7 と同じ大きさ・配置・フォントにし、上の段の戻る・進む、
  パンくずのアドレス（各フォルダーの ▸ でその中のフォルダーの一覧、空いた所のクリックで入力）、更新、検索欄も実機と同じ部品で
  描きます。Wine の `comdlg32-external-win7-item-dialog`）。検索は今のフォルダーの中を名前で絞り込みます（実機は Windows Search の索引を検索しますが、prefix には
  ありません）。最初に開くのは「ドキュメント」フォルダーです（実機はドキュメント ライブラリ。ライブラリの一覧には Windows Search の
  部品が要ります）。Notepad のように古い形のダイアログを使うアプリも、一覧は Windows 7 の
  ものです（Wine の `comdlg32-view-activate`、`comctl32-foreign-imagelists`）。Linux のアプリ（GTK 3・GTK 4・Qt）はそれぞれのダイアログです。どちらも「ドキュメント」（`H:`）は
  Linux のホームで、日本語の名前のファイルも開け、保存できます。
- Windows キー、Ctrl+Esc（Linux の窓からも）、Win+R、Win+E、Alt+Tab が使えます。
- タスクバーを右クリックして「プロパティ」を開くと、実機と同じように「小さいアイコンを使う」（高さ 30 px のタスクバー）と
  「タスク バーのボタン」（常に結合、ラベルを非表示／タスク バーがいっぱいの場合に結合／結合しない）を変えられます。
  「適用」か「OK」ですぐにタスクバーが変わり、最大化した窓（Wine の窓も Linux の窓も）も新しい作業領域に合わせ直します
  （Wine の `winex11-external-workarea-refresh`、`win32u-broadcast-notify-strings`、`user32-dm-reposition`）。設定は prefix のレジストリ（`HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced` の
  `TaskbarSmallIcons` と `TaskbarGlomLevel`）に残り、次のセッションでもそのままです。Linux の窓のボタンも、ラベル付きのボタンになります。
- クイック起動: 実機と同じく、タスクバーの右クリック →「ツール バー」→「新規ツール バー」で
  `%APPDATA%\Microsoft\Internet Explorer\Quick Launch` を選ぶと、タスクバーに出ます（「ボタン名の表示」と「タイトルの表示」を外し、
  固定を外して左へ動かすと Vista までの形）。左へ動かした直後は、実機と同じくクイック起動の帯が残りの幅を取り、起動中のアプリは
  右端に寄ります。起動中のアプリの帯のつまみを左へ引きずると、普通の幅に戻ります（ログオフで保存されます）。フォルダには Windows 7 の既定のユーザーと同じく「デスクトップの表示」と
  「ウィンドウを切り替える」が入ります（ISO から取り出したものを prefix が一度だけ置きます。EXTRACT_VERSION 6）。ツールバーは
  ログオフで保存され、次のセッションでもそのままです。「デスクトップの表示」は 2 回目に窓を元に戻し、最後に使っていた窓が前面に
  戻ります（Wine の `win32u-external-other-process-placement`）。フォルダの選択のダイアログは実機と同じ「フォルダー:」と「フォルダーの選択」で、入力した `%APPDATA%`
  などを展開し、入力したフォルダを受け付けます（Wine の `comdlg32-item-dialog-windows-browser`、`comdlg32-external-win7-item-dialog`）。
- ピン留め: タスクバーのボタンを右クリックして「タスク バーにこのプログラムを表示する」で、Windows のアプリも Linux のアプリも
  タスクバーに残り、そこから起動できます（ログオフ後も残ります）。既定のピン留めはエクスプローラーと Windows Media Player です（実機の
  Internet Explorer は prefix に無いので置きません）。実機は最初のログオンで付けるので、`w4w win7 stage` が 1 回だけ RunOnce に
  `C:\w7\taskbar-pin.exe`（`session/taskbar-pin.c`。「タスク バーに表示する」の動詞 `taskbarpin` を実行）を入れ、次のログオンで
  付けます。開くとライブラリの窓で、窓はピンのボタンにまとまります。スタートメニューの「アクセサリ」の「エクスプローラー」も
  実機と同じくあり（`apps/shortcuts.json`）、どちらもシェル（`C:\w7\w7-explorer.exe`）を開きます。
- タスク一覧の空いた所の明るい光（大きいアイコンのとき）は実機と同じです（Windows 7 の TaskBand2 の部品。小さいアイコンでは
  出ません）。
- フォルダーは、Windows のアプリからも、Wine 自身のプログラム（`wine explorer C:\パス`、`wine start C:\パス`）からも Windows 7 の
  フォルダーウィンドウで開きます（Wine の `dlls-external-win7-open-folders`）。フォルダーウィンドウのアドレス バーと検索欄の高さは実機と同じです（Wine の `uxtheme-min-part-size`）。
- フォルダーウィンドウのナビゲーション ウィンドウは実機と同じです: 「お気に入り」のダウンロード・デスクトップ・最近表示した場所
  （prefix の `user-profile.exe` が Links フォルダーに作るリンクと日本語の名前）、ライブラリごとのアイコン（Wine の `xmllite-random-access`）。
  既定のライブラリ（ドキュメント・ピクチャ・ビデオ・ミュージック）も `user-profile.exe` が Windows 7 の shell32 に作らせます。
  ダウンロードが Linux のフォルダーへのリンクのときは、そこに desktop.ini を置かないため、アイコンは普通のフォルダーです。
- 詳細ペインなど、アイコンを元の大きさ以外で出すところは Windows 7 と同じく面積平均で縮めます（Wine の `windowscodecs-fant-scaling`）。
- リスト ビュー（Explorer テーマ）とメニュー バーは、実機と同じくマウスの下の項目を光らせます。無効な窓のメニュー バーの文字は
  灰色です（Wine の `comctl32-external-win7-listview`、`win32u-themed-menus`）。
- Tahoma（MS Shell Dlg 2）などの中の日本語は、実機と同じ大きさと字形です（8 pt のダイアログの文字は MS UI Gothic の
  12 px のビットマップ。Wine の `win32u-external-win7-linked-fonts`）。
- 種類の列のテキスト ファイルは「テキスト ドキュメント」です（Windows 7 のメモ帳の MUI の文字列。メモ帳そのものは Wine のもの）。
- Alt+Tab は Windows 7 ベーシックの形です。Windows 7 のテーマの `AltTab` クラスで描き（背景、選んだ項目の枠、題の字体と色）、
  大きさや並びは Windows 7 SP1 の実機に合わせています（1 行に 7 個、行は作業領域に入るだけ）。最初の行の最後に「デスクトップ」が
  入り、選ぶとすべての窓を最小化します（Windows 7 では、デスクトップを見せたあと元に戻せますが、ここでは窓ごとに戻します）。
- 窓の枠とキャプションのボタンは Windows 7 ベーシックと同じ大きさです（枠 8 px、最小化・最大化・閉じるのボタン 31x17。Wine の
  `uxtheme-padded-border-caption-buttons`。Windows 7 SP1 の実機で同じ位置・大きさの Notepad と画素ごとに比べています）。ダイアログやメッセージ ボックスなど、
  大きさを変えられない窓も、実機と同じくキャプションがあれば同じ 8 px の枠です（Wine の `win32u-win7-caption-frames`。広がった枠ではサイズは変わりません）。
  Vista より前のプログラムの窓とクラシックでは、実機と同じく 3 px のダイアログの枠です。ツール ウィンドウも小さいキャプションを
  スタイルで描き（角は四角、閉じるボタンの当たり判定も実機と同じ）、`WM_GETTITLEBARINFOEX` はボタンの位置と状態を実機と同じく返します（Wine の `user32-themed-caption-button-widths`、`user32-win7-title-bar-info`）。
  枠の当たり判定（どこをつかむと大きさが変わるか、隅の範囲）も実機と同じです（Wine の `uxtheme-themed-frame-hit-test`）。
  Vista 以降向けのプログラムには、実機と同じく `GetSystemMetrics` の SM_CXFRAME をパディングを除いた 4 で、SM_CXPADDEDBORDER を 4 で返します（古いプログラムは 8 と 0。Wine の `win32u-uxtheme-win7-metrics-as-given`）。
- コントロール パネルのアプレット（「日付と時刻」など）は、実機と同じくキャプションにアプレットのアイコンが出て、タスクバーにボタンが
  あります（Wine の `shell32-win7-rundll-window`）。
- メニュー（メニュー バーとポップアップ）は Windows 7 のテーマで描きます（Wine の `win32u-themed-menus`、`winex11-external-win7-shadow-rounding`）。項目の大きさや文字の位置、影は
  実機と画素ごとに同じです（ClearType の色を除く）。Windows 7 の既定どおりキーボードの手掛かりは隠れ、アクセス キーの下線は
  Alt や F10 でメニューを使う間だけ出ます。
- システム アイコン（アプリの既定のアイコン、メッセージ ボックスのエラー・警告・情報・質問、盾）は Windows 7 のものです。Windows 7 の
  user32.dll をデータとしてだけ `C:\w7\res\user32-w7.dll` に置き、Wine の user32 がそこから読みます（Wine の `user32-external-win7-system-icons`。名前を変えて
  いるのは、Wine の user32 と取り違えないため）。
- メッセージ ボックスは Windows 7 の形（白地に下のボタン帯、右寄せのボタン）で、既定のボタンの脈動とプログレス バーの光も
  Windows 7 と同じです（Wine の `user32-external-win7-message-boxes`）。
- スタートメニューの右の列の文字は実機と同じく 1 回だけ描きます（Wine の `user32-external-dt-prefixonly`）。
- スタートメニューの検索ボックス: 入力するとプログラムとコントロール パネルの項目を名前で探し、Enter や項目のクリックで開きます。
  ボックスは `HKLM\Software\Microsoft\Windows Search` の `CurrentVersion` で出ます（Windows Search のサービスは入れません。
  w4w が値だけ書きます）。`search:` と `search-ms:` のプロトコルと、それを開く explorerframe のオブジェクトは
  `microsoft-windows-search-explorer` のコンポーネントの登録（`registry-settings.reg`）です。
- URL（http、mailto、search-ms: など）は、ShellExecute、「ファイル名を指定して実行」、リンクのどこからでも、Windows 7 と同じく
  デスクトップの「インターネット」のフォルダ（CLSID_Internet）を通して開きます。http は winebrowser で Linux のブラウザを開きます。
  フォルダは Wine の ieframe が Windows 7 のセッションでだけ出します（Wine の `dlls-win7-folder-window-modules`。前はどの URL も「見つかりません」）。
- Windows のアプリのコントロール（Wine の Common Controls 6）は、ドロップダウン リスト、ステータス バー、タブ、プログレス バー、
  エディットの枠、トラック バー、リスト ビュー（詳細表示、Explorer テーマの選択と列の線）、フォーカスの点線、文字の位置を Windows 7 に合わせています（Wine の
  `comctl32-external-win7-control-details`、`comctl32-external-win7-listview`）。
- スタートメニューの「シャットダウン」と、その横のメニューの「ログオフ」「再起動」で、セッションを終えます（XP のシェルと同じく、
  終了と再起動では session.json の `shutdown_command`・`reboot_command` を実行します）。

- 壁紙は、モニターが複数あるときも、実機と同じくモニターごとに描きます（Wine の `dlls-win7-shell-imports` の PaintMonitor）。
- 日本語の prefix では、メモ帳（Wine のもの）の既定のフォントを日本語版の Windows 7 のメモ帳と同じ「ＭＳ ゴシック」12 ポイントに
  します（利用者が選んだフォントは変えません）。Wine の既定（System）には日本語の字が無く、日本語のフォントの無い Linux では
  四角になっていました。
- タスクバーのボタンを指したときの窓の一覧は、実機の Windows 7 ベーシックと同じ見た目です（シェルにはデスクトップの合成が無いと
  答えます。Wine の `dlls-external-win7-keys-folder-windows`）。
- Wayland のセッション「Windows 7 Shell (Wine, Wayland)」もあります（`setup.sh --shell win7 --wayland`）。モニターごとの倍率が
  使え、スタート ボタンの縁は compositor が本物の透明度で描きます（[wayland.md](wayland.md)）。

Windows 7 のシェルのために足した Wine のパッチは、`wine/patches/win7-shell` と `wine/patches/win7-control-panel` にあります（[patches.md](patches.md)）。

## 制限

- Aero の効果（ガラス、ライブ サムネイル、Aero Peek）はありません。デスクトップの合成（DWM）が無いためです。
- クラシックの太字（MS UI Gothic）は、Windows では 1 px 太らせた画素の一部が灰色になります（濃さは字の列ごとに決まりますが、
  規則はまだ分かっていません）。win4wine では黒のままで、アクティブなタスクボタンの名前などで少しの画素が違います。
- 自動再生（CD や USB メモリを入れたときのダイアログ）はありません。Windows 7 のダイアログは DirectUI の窓で、XP のように
  Windows 自身のダイアログのテンプレートを使って出すことができないためです（Windows 7 は autorun.inf を直接は実行しないので、
  Windows 2000 のような AutoRun だけの形にもしていません）。今後の候補です。
- Snipping Tool で「名前を付けて保存」のボタンを押すと、その下のキャンバスにペンの点が付くことがあります（保存したファイルには入りません）。
- ログオン画面（`--greeter`）とロック画面の「コンピューターの簡単操作」で選べるのは、固定キー機能とフィルター キー機能だけです。
  左上の入力言語のボタンと「パスワードのリセット...」はありません。
- セッションの中の Ctrl+Alt+Delete の画面（ロック、ユーザーの切り替え、ログオフなどを選ぶ画面）はありません。
- 確かめたのは日本語版の Windows 7 Professional SP1（x64）です。英語版は、取り出したファイルの ja-JP の MUI を、Microsoft の英語の言語パック（KB2483139）の en-US のものに入れ替えて確かめました（ログオン画面、「ようこそ」「ログオフしています」、スタートメニュー、フォルダーウィンドウ、ファイルのダイアログ。X11 と Wayland）。字体は Segoe UI、ロケールは `en_US.UTF-8` です。英語版のメディアそのものはまだ試していません。
- ネットワークは「ネットワーク接続」と「ネットワークと共有センター」と通知領域のアイコン（上）です。ネットワークの場所（「パブリック
  ネットワーク」のリンクのウィザードは Windows 7 の Aero ウィザードで、Wine の comctl32 にその形が無いので開きません）、接続の
  「状態」の接続の有無、「無効にする」「診断する」、ホームグループはまだです。ケーブルを抜くなどすると、通知領域のアイコン（赤い×）とフライアウト（「接続されていません」）は
  数秒で変わり、切断中に開いた共有センターも Windows 7 と同じ「現在どのネットワークにも接続していません」を出します。開いたままの
  共有センターも数秒で新しくなります（Windows 7 の共有センターは netprofm と netman のサービスからイベントを受けますが、prefix に
  そのサービスは無いので、変化を見つけた netprofm が F5 と同じ更新をさせます。Wine の `netprofm-win7-private-list-manager`）。ヘルプとサポートは使えません。
- 個人設定（デスクトップの右クリックの「個人設定」）: テーマの一覧（Aero、ベーシックとハイ コントラスト、国のテーマ）、背景の画像、
  テーマの適用（視覚スタイル、背景のスライド ショー、サウンド。Aero のテーマは合成が無いので Windows 7 ベーシックの見た目）は
  Windows 7 と同じく動き、ログインし直しても残ります（Wine の `combase-rpcss-cross-process-calls-one-surrogate`、`user32-wallpaper-pictures`、`uxtheme-v4-documentation`、`dwmapi-win7-theme-apply`）。当てたテーマは、開き直しても
  ログインし直しても選ばれたままです（個人設定は今の寸法、フォント、色をテーマのものとバイトごとに比べます。Wine の `win32u-uxtheme-win7-metrics-as-given` と、
  `w4w win7 stage` が入れる透明効果のライセンスの値 `Microsoft-Windows-DesktopWindowManager-Core-TransparencyAllowed`。
  Starter と Home Basic では 0）。「サウンド」と「マウス ポインターの変更」は
  サウンドとマウスのダイアログをそのタブで開き（`shell32-win7-cp-item-commands`）、「デスクトップ アイコンの変更」は Windows 7 の「デスクトップ アイコンの
  設定」です（`shell32-win7-desktop-icons`、「アイコンの変更」は `shell32-win7-pick-icon`、並びは `comctl32-listview-early-positions`）。表示の切り替えとアイコンの変更は参照機と同じ値を書き、デスクトップは
  すぐ変わります。「スクリーン セーバー」は Windows 7 の「スクリーン セーバーの設定」で、一覧、プレビュー、設定、待ち時間、
  「再開時にログオン画面に戻る」が Windows 7 と同じく保存されます（Wine の `win32u-screen-saver-secure`、`winex11-external-screen-saver-setting`、`winex11-external-child-of-other-process`、`comctl32-win7-sheet-button-pressed`。`.scr` は `w4w win7 stage` が置きます）。
  プレビューの窓にはスクリーン セーバーが別のプロセスから自分の窓を入れ、「ブランク」も Windows 7 と同じく黒く出ます（`win32u-win7-other-process-children`）。
- Windows 7 のゲーム（ソリティアなど）は、効果音（.wma）を Windows Media の読み込み（wmvcore）で開くので、Wine が GStreamer と
  組んでビルドされ、ASF と WMA を読むプラグインがある必要があります（`scripts/setup.sh` が入れ、`wine/build.sh` は GStreamer が
  無いと止まります）。ソリティアなどのカード ゲームと上海、マインスイーパは、窓の中の子窓に Direct3D で描くので、Wine が
  XComposite と組んでビルドされている必要があります（同じく `scripts/setup.sh` が入れ、`wine/build.sh` は無いと止まります）。
- Windows Media Player 12 は、音楽と動画（MP3、WMA、WMV、AVI、MP4、MPEG）の再生、ライブラリ、再生リストに使えます。ファイルの情報
  （タイトル、アーティストなど）は Wine の mf と wmvcore が読みます（`mf-media-property-handlers`、`wmvcore-metadata-editor`）。
  プレーヤーの一覧、フォルダーの詳細ウィンドウ、プロパティの「詳細」で MP3、WMA、WMV、MP4、M4A の情報を編集できます
  （`mf-media-property-writing`）。種類ごとにどの項目を出すかは、ISO のマニフェストの登録から取ります。
  ネットワークでの共有、保護されたコンテンツ（DRM）は使えません。
- スタートメニューの「スリープ」「休止状態」は何もしません（「ロック」はロック画面を出します）。
- スタートメニューの検索の「検索結果の続きを表示」は何も開きません（インデックスの場所の検索には Windows Search のサービスが
  要ります。サービスを止めた Windows 7 でも同じです）。
- `search-ms:` を検索語付きで新しい窓に開くと、シェル（w7-explorer）が落ちます。移動の後に explorerframe が検索欄に入れる検索語が
  空になり（Windows 7 では検索語）、空の検索欄と比べるところで落ちます。空になる原因は未特定です。検索語の無い `search-ms:`、
  フォルダーウィンドウの検索欄、アドレス バーに入れた `search-ms:`（Windows 7 と同じく検索欄は空のまま）は動きます。
- Wine は利用者を管理者として動かすので、管理者かどうかを題名に出すアプリ（Notepad++ の「[Administrator]」など）はそう表示します
  （Windows Vista 以降として動く prefix の Wine で同じです。Windows 7 の DLL によるものではありません）。
