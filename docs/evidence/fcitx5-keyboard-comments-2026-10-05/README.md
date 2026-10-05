# キー・文節・コメント拡充の証跡

2026-10-05、Docker内のビルド・模擬／sanitizer・fresh store実LE試験。
GUIアプリやnative Wayland入力の成功を証明するものではない。

- `backspace-check.log`, `keys-check.log`, `segments-check.log`: 各機能のFcitx suite。
- `segments-cli-check.log`: 文節feedback追加時の32bit adapter／wireとCLI回帰。
- `comments-homonym-check.log`: 最終版Fcitx通常／ASan/UBSan suite。
- `comments-homonym-cli-check.log`: 最終版32bit adapter／wireとCLI／probe回帰。
- `comments-homonym-real-check.log`: 全追加機能の最終版実LE headless試験。
  「対象」「対照」「対称」の意味・用例、End表示／Shift+End非表示、本文のみ確定を確認。
- `taishou-comments-end-20261005.log`: 同音語用例のBasicAux通知を調べた診断ログ。
  `--word taishou --keys SPACE,SPACE,AUXPREV,END --aux-identity --trace-engine --exit-style quick`。

実LEはnetwork無効・製品mount読取専用・fresh storeで実施。実ユーザーデータには未接続。
診断ログの通知文字列は試験出力であり、製品バイナリ・辞書ファイル・同梱ソースは収録しない。
