# Security

[日本語](#セキュリティ)

Please do not report a vulnerability in a public issue, pull request or discussion.
Use [Report a vulnerability](https://github.com/win4wine/win4wine/security/advisories/new) instead: only you and the maintainers can read it.
English or Japanese is fine. Tell us:

- what an attacker could do, and what they need for it (an account on the PC, for example);
- the steps to reproduce it;
- the win4wine version, the distribution, and the shell (XP, 7, 2000 or ReactOS).

We fix problems in the latest release and on `master`; older releases do not get fixes.

| Where the problem is | Report it to |
|---|---|
| win4wine's own programs, such as the logon and lock screens, the helpers that run as root, and `scripts/setup.sh` | here |
| win4wine's patches for Wine, labwc and wlroots | here |
| Wine, labwc, wlroots or Box64 without our patches | that project |
| Windows' own programs | Microsoft. We cannot fix them, and old versions of Windows no longer get updates |

If you are not sure, report it here.
[The rules on leaked source code and disassembly](CONTRIBUTING.md#what-we-cannot-accept) apply to reports too.

---

# セキュリティ

脆弱性は、公開の Issue、PR、Discussions に書かないでください。
[脆弱性の報告](https://github.com/win4wine/win4wine/security/advisories/new)から送ると、報告した方と管理者だけが読めます。
日本語でも英語でもかまいません。次のことを書いてください。

- 攻撃者に何ができるか、そのために何が要るか（その PC のアカウントなど）
- 再現の手順
- win4wine のバージョン、ディストリビューション、シェル（XP、7、2000、ReactOS）

直すのは最新のリリースと `master` です。古いリリースには修正を出しません。

| 問題のある所 | 報告先 |
|---|---|
| win4wine 自身のプログラム（ログイン画面とロック画面、root で動く補助プログラム、`scripts/setup.sh` など） | ここ |
| Wine、labwc、wlroots への win4wine のパッチ | ここ |
| パッチを当てていない Wine、labwc、wlroots、Box64 | それぞれのプロジェクト |
| Windows 自身のプログラム | Microsoft。win4wine では直せません。古い Windows には、もう更新がありません |

迷ったときは、ここに報告してください。
[流出したソースコードと逆アセンブルについての決まり](CONTRIBUTING.md#受け付けられないもの)は、報告にも当てはまります。
