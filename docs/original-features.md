# オリジナル機能

win4wine は XP の見た目と動きをそのまま再現するのが基本ですが、XP には無い機能もいくつか足しています。
窓の寄せは既定ではオフです。`session.json`（ReactOS のシェルなら `reactos-session.json`）で有効にできます。

## X11 のモニター配置とクリップボード

モニターの配置、解像度、回転と主画面をログオフ時に保存し、次のログオン時に接続中の画面へ復元します。
`Win+Shift+S` で画面の範囲を選び、`Win+V` で Clipman の履歴を開きます。
切り取った画像は PNG と BMP で提供され、Linux と Wine のアプリで貼り付けられます。

## Windows のカーソル素材（X11）

配布された `.cur` と `.ani` ファイルは、手元で役割とファイル名を対応づけて使えます。
たとえば、ファイルと同じフォルダーに次の `scheme.json` を作ります。

```json
{
  "Arrow": "normal.cur",
  "Hand": "link.cur",
  "Wait": "busy.ani"
}
```

```sh
python3 greeter/cursors.py --pack /path/to/scheme.json ~/.local/share/icons/my-pointer
```

`~/.config/win4wine/win2k-session.json` に `"cursor_theme": "my-pointer"` を設定すると、次のログオンから
Wine と Linux アプリの標準ポインターで使えます。省略した役割は Windows 2000 のテーマを継承します。
対応する役割には `IBeam`、`Crosshair`、`AppStarting`、`Help`、`No`、`UpArrow`、`NWPen` と
`SizeNS`、`SizeWE`、`SizeNWSE`、`SizeNESW`、`SizeAll` もあります。

## 窓の寄せ（`window_snap`）

Windows 7 の Aero Snap のように、窓を画面の左右の半分に寄せたり、最大化したりできます。

```json
{
  "window_snap": true
}
```

次にログインしたときから効きます。XP、Windows 2000、ReactOS のシェルで使えます。
Wine の窓にも、Linux のアプリの窓（XP の枠を付けたもの）にも同じように効きます。

### 操作

| 操作 | 動き |
|---|---|
| Win+← / Win+→ | 前面の窓を、作業領域（タスクバーを除いた範囲）の左／右の半分に寄せます。反対向きを押すと、寄せる前の位置と大きさに戻ります。同じ向きをもう一度押すと、隣のモニターの近い側の半分へ移ります |
| Win+↑ | 最大化します |
| Win+↓ | 最大化していれば元に戻し、寄せていれば寄せる前に戻し、どちらでもなければ最小化します |
| タイトルバーを画面の左／右の端へドラッグ | その側の半分に寄せます。端に着いている間は、行き先を XP のドラッグの枠と同じ網掛けで示します |
| タイトルバーを画面の上端へドラッグ | 最大化します |
| タイトルバーを四隅へドラッグ（X11） | 対応する作業領域の4分の1に寄せます |
| 寄せた窓のタイトルバーをドラッグ | 寄せる前の大きさに戻って、そのまま動かせます |
| 最大化した窓のタイトルバーをドラッグ | 少し動かすと元の大きさに戻って、そのまま動かせます（XP では最大化した窓は動かせません） |

左右の端は、画面全体の外側の端だけです。モニターとモニターの境目では寄せません。

### 仕組み

- **キー**: Wine の窓では proxy（`bridge-wm/proxy.c`）が Win+矢印を `RegisterHotKey` で受け取ります。
  Linux の窓では X11 の WM が直接処理し、Wayland では labwc が矢印キーを proxy に渡します。
- **X11 のドラッグ**: タイトルバーのドラッグは Wine の移動のループが行います。Wine のパッチ 0038 で、ループが
  EVENT_SYSTEM_MOVESIZESTART/END（Windows と同じ通知）を送るようにし、proxy がそれを受けて行き先の枠を出し、離したときに寄せます。
  寄せた窓の大きさを引き剥がしたときに戻すのと、最大化した窓を元の大きさに戻すのは、ドラッグ中の窓を外から変えられないので
  Wine のループの中で行います。
- **Wayland**: 元の大きさの窓のドラッグは labwc が行い、labwc 自身の寄せ（snapping）を使います。どの窓を寄せたかは labwc だけが
  覚え、proxy は Win+矢印を labwc に頼みます。ドラッグ中の行き先は labwc が proxy に知らせ、proxy が X11 と同じ網掛けの枠で示します。

詳しくは [architecture.md](architecture.md) の「キー操作」と、[patches.md](patches.md) の 0038 にあります。

### 制限

- 試作です。隣のモニターへ移す操作は、モニター 1 台の環境でしか確かめていません。
- 寄せた窓の大きさを変えると、寄せた状態ではなくなります（Windows 7 と同じ）。
