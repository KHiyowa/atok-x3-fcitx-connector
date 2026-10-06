# 利用者指定USかな配列の全段更新

利用者から通常／Shiftの全段が明示され、Shift+]は長音「ー」と追加訂正された。
明示承認のある実機ファイル`~/.xkb/symbols/us`だけをバックアップして編集。
`jp(kana)`継承を外し、47キーを明示。元ファイルはrepoへコピーしない。

- `fcitx-tests.log`: 通常／ASan/UBSan、全角ひらがな→LE向け全角カタカナ、ASCII記号のwire変換。
- `file-validation.log`: 編集後の実ファイルを読取り専用mountし、connectorから94割当を取得。
  利用者の全段指定と独立に照合して一致を確認。
- `extended-commit.log`: 新規tmpfs実LEに特殊かな・記号を送り、読みとcommitを確認。
- `integration.log`: 実LE headlessのFcitx→設定連動→特殊Shiftかな→LE読み／確定と従来回帰。
- `mac-sample-tests.log`: 同梱Mac互換サンプルの94割当回帰（通常／ASan/UBSanともPASS）。
  末尾のworking-tree auditは利用者のエディタswapファイルを検出して拒否。
  そのファイルは変更・stageせず、commit前にindex監査を別途実施する。

バックアップ: `~/.xkb/symbols/us.backup-20261006-124022-303329`。
Fcitxの再適用／稼働中trialの操作はしていない。後続の利用者報告で新配列の実機動作成功を確認。
