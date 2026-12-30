# ドキュメント

| 文書 | 内容 |
|---|---|
| [architecture.md](architecture.md) | 仕組み。部品の役割、WM と proxy と IPC、Linux の窓の XP の枠、トレイ、セッション、ログイン画面、DPI |
| [design.md](design.md) | 設計の要点。どの部品を XP のものにしたか、守っていることとその理由 |
| [patches.md](patches.md) | Wine の 655 本のパッチの一覧、opt-in の判定、並び順、書式、足し方 |
| [development.md](development.md) | 開発の手順。chroot でのビルド、試験、手作業での導入、既存の環境の更新 |
| [reactos.md](reactos.md) | ReactOS のシェル。XP の ISO の代わりに ReactOS の explorer を使うセッション、取得とライセンス、prefix、制限 |
| [windows7.md](windows7.md) | Windows 7 のシェル（実験的）。Windows 7 の ISO から作るセッション、取り出すファイル、部品のマニフェストからのレジストリ、prefix、制限 |
| [vista-10.md](vista-10.md) | Windows Vista、8.0、8.1、10（LTSB 2015）のシェル。Windows のファイルを変えずに Wine が持つ部分、実機と比べた結果、残る違い |
| [win2k.md](win2k.md) | Windows 2000 のシェル（試作、PR #14 の引き継ぎ）。SP4 のメディアから作るセッション、できることとまだ無いもの |
| [nt351.md](nt351.md) | Windows NT 3.51 のシェル（実験的）。プログラム マネージャのデスクトップ、できることとまだ無いもの |
| [windows1-3.md](windows1-3.md) | Windows for Workgroups 3.11、2.11、1.01 のシェル（実験的）。プログラム マネージャと MS-DOS Executive、1.01 の並ぶ窓、制限 |
| [win9x.md](win9x.md) | Windows Me、98、95 のシェル（実験的）。16 ビットの部分の動かし方、できることとまだ無いもの |
| [nt4.md](nt4.md) | Windows NT 4.0 のシェル（実験的）。CD から作るセッション、できることとまだ無いもの |
| [qt.md](qt.md) | Qt 5 と Qt 6 のアプリの見た目（英語）。シェルのテーマで部品を描く Qt のスタイル、読む設定、制限 |
| [gtk.md](gtk.md) | GTK 2 と GTK 3 のアプリの見た目（英語）。GTK 2 のテーマエンジン、GTK 3 のパッチとエンジン、オフにする設定、制限 |
| [wayland.md](wayland.md) | Wayland のセッション（試験中）。パッチを当てた labwc、モニターごとの倍率、X11 のセッションとの違い |
| [original-features.md](original-features.md) | XP には無いオリジナル機能。窓の寄せ（`window_snap`、Vista のほかは既定でオン） |

使い方と導入は、リポジトリの [README](../README.md) と [INSTALL.md](../INSTALL.md) にあります。

## 記録（history/）

開発の途中で書いた記録です。書いた時点の内容と文体のままにしてあります。今の説明は上の文書にあります。

| 文書 | 内容 |
|---|---|
| [history/investigations.md](history/investigations.md) | 調査と判断の記録（行った順）。不具合の原因、実際の XP で測った値、採らなかった方法 |
| [history/patch-history.md](history/patch-history.md) | パッチの追加と番号の振り直しの経緯、以前の番号との対応表 |
| [history/wayland-study.md](history/wayland-study.md) | Wayland の compositor の比較と、最初の試作の結果 |

記録に出てくる「段階 N」は、開発の作業の区切り（2026-10 の段階 1〜11）です。
