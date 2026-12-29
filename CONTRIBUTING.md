# Contributing to win4wine

[日本語](#win4wine-への貢献)

Thank you for helping. Issues and pull requests are welcome in English or Japanese.

## Where to write

| | |
|---|---|
| Something does not work | [Bug report](https://github.com/win4wine/win4wine/issues/new/choose), one problem per issue |
| A security problem | [Private report](SECURITY.md), not a public issue |
| Something you would like | [Feature request](https://github.com/win4wine/win4wine/issues/new/choose) |
| A question, or an idea to talk over | [Discussions](https://github.com/win4wine/win4wine/discussions) |

Before a large change, please open an issue first, so that we can agree on the direction.

## What we cannot accept

Let's keep the project, and everyone involved, including **you**, legally safe. These rules apply to code, documents, issues and comments, whoever or whatever wrote them.

- **No leaked source code**, of any version of Windows or other Microsoft software. Do not use it, quote it or link to it.
  If you have read leaked source of a component, please do not contribute to the part of win4wine that deals with it.
- **No decompiling or disassembling of Microsoft binaries**, and no code or findings that come from it.
  Study the behavior through public documentation, public APIs, traces such as Wine's `+relay`, and your own probe programs on real Windows (see `tests/`).
- **No changes to Windows binaries**, not even to the copy on the user's disk. Differences are handled in Wine and around it.
- **No Microsoft files** in the repository or in attachments: programs, DLLs, fonts, icons, sounds, themes, registry hives, or ISOs and links to them.
  Screenshots that show a problem are fine.

### Windows 3.1

We are not accepting pull requests related to Windows 3.1 for now. Its source code leaked in December 2026, and it is hard for us
to verify that new work is not based on it. Such pull requests are put on hold, and are not reviewed or merged until we revisit this policy.

## Using AI

You may use AI tools; much of win4wine is written with them. Please:

- say in the pull request that you used AI, and for what;
- read the change and understand it before you send it, and be ready to answer questions about it;
- write only what you really tested under "Tested", not what the AI expects to work;
- keep the codebase manageable by avoiding "AI slop": add only what the change needs, and keep the text short;
- make sure that the tool follows the rules above. [AGENTS.md](AGENTS.md) has them for AI agents.

## Pull requests

1. Branch from `master`. Keep one topic per pull request.
2. Run `git config core.hooksPath .githooks` once. The hook refuses Microsoft files and other binaries.
3. Build and test. [docs/development.md](docs/development.md) (Japanese) has the steps and the list of tests.
   For `w4w/`: `gofmt`, `go vet ./...` and `go test ./...` in that directory, and `go vet` with `GOARCH=386` and `GOARCH=arm64`.
4. For Wine patches, follow the format in [docs/patches.md](docs/patches.md#書式): add the file, a line in `wine/patches/series` and a row in the table.
   Behavior that only the shells need must not change ordinary Wine applications.
5. Keep the documents up to date: look for the ones that mention the parts you changed, including internals that users do not see.
   Japanese or English is enough; we will add the other.
6. Say what you tested, on what, and what you did not test. Untested is fine if you say so.

Your contribution is licensed under [LGPL-2.1-or-later](LICENSE), except `wayland/patches/labwc/` (GPL-2.0-only)
and `wayland/patches/wlroots/` (MIT).

---

# win4wine への貢献

ご協力ありがとうございます。Issue も PR も、日本語と英語のどちらでもかまいません。

## どこに書くか

| | |
|---|---|
| 動かない、おかしい | [不具合の報告](https://github.com/win4wine/win4wine/issues/new/choose)（1 件に 1 つの問題） |
| セキュリティの問題 | [非公開の報告](SECURITY.md)（公開の Issue には書かない） |
| ほしい機能がある | [機能の要望](https://github.com/win4wine/win4wine/issues/new/choose) |
| 質問、相談したい案 | [Discussions](https://github.com/win4wine/win4wine/discussions) |

大きな変更は、方向を合わせるため、先に Issue を立ててください。

## 受け付けられないもの

プロジェクトと、**あなた**を含む関わる人みんなを、法的に安全に保つための決まりです。コード、文書、Issue、コメントのすべてが対象で、書いたのが人でも AI でも同じです。

- **流出したソースコードを使わない。** Windows のどの版でも、ほかの Microsoft のソフトウェアでも同じです。引用もリンクもしないでください。
  ある部品の流出したソースを読んだことがある方は、win4wine でその部品に関わる部分への貢献を控えてください。
- **Microsoft のバイナリを逆コンパイル・逆アセンブルしない。** そこから得たコードや知見も受け付けません。
  挙動は、公開文書、公開 API、Wine の `+relay` などの記録、実際の Windows で動かす自作のプローブ（`tests/`）で調べてください。
- **Windows のバイナリに手を加えない。** 利用者のディスクにあるコピーも同じです。違いは Wine とその周辺で吸収します。
- **Microsoft のファイルを入れない。** リポジトリにも添付にも、プログラム、DLL、フォント、アイコン、音、テーマ、レジストリのハイブ、ISO やそのリンクを入れないでください。
  問題を示すスクリーンショットはかまいません。

### Windows 3.1

当面、Windows 3.1 に関する PR は受け付けません。2026 年 12 月にソースコードが流出し、新しい変更がそれに基づいていないことを
確かめるのが難しいためです。届いた PR は保留とし、この方針を見直すまで、レビューもマージもしません。

## AI の利用

AI を使ってかまいません。win4wine も多くを AI と書いています。次のことをお願いします。

- AI を使ったことと、何に使ったかを PR に書く
- 送る前に変更を読んで理解し、質問に答えられるようにしておく
- 「試したこと」には、AI の見込みではなく、実際に試したことだけを書く
- コードを管理できる大きさに保つため、「AI slop」（AI が量産した中身の薄いもの）を避ける。変更に必要なものだけを足し、文章は短くする
- 上の決まりを AI にも守らせる（AI エージェント向けは [AGENTS.md](AGENTS.md)）

## PR の出し方

1. `master` からブランチを作り、1 つの PR では 1 つの話題だけを扱います。
2. 最初に 1 度 `git config core.hooksPath .githooks` を実行します。Microsoft のファイルなどのバイナリを、コミットの前に拒否します。
3. ビルドして試します。手順と試験の一覧は [docs/development.md](docs/development.md) にあります。
   `w4w/` は、その中で `gofmt`、`go vet ./...`、`go test ./...` と、`GOARCH=386`・`GOARCH=arm64` の `go vet` を実行します。
4. Wine のパッチは [docs/patches.md の書式](docs/patches.md#書式)に従い、ファイル、`wine/patches/series` の 1 行、表の 1 行を足します。
   シェルだけに要る挙動で、普通の Wine のアプリの動きを変えないでください。
5. 文書を最新に保ちます。変えた部分に触れている文書を探し、利用者から見えない内部の説明も含めて直してください。
   日本語か英語の片方でかまいません。もう片方はこちらで足します。
6. 何をどの環境で試し、何を試していないかを書きます。試していないことがあっても、そう書いてあればかまいません。

貢献していただいたものは [LGPL-2.1-or-later](LICENSE) で公開します。ただし `wayland/patches/labwc/` は GPL-2.0-only、
`wayland/patches/wlroots/` は MIT です。
