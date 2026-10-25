# 電子辞典・詳細表示 手動診断レポート

- Repository HEAD: `f0cda5b1bd3493e45b51a34d7ac6ba25ce3cb1e4`
- Collection mode: since (existing journal logs)
- Collection start (UTC): not recorded
- Collection end (UTC): 2026-10-25T12:42:17+00:00
- journalctl since: `provided (redacted)`
- journalctl exit status: 0
- Sanitized diagnostic line count: 516

> これは自動GUI検証ではありません。利用者が手動で操作し、目視した結果の記録です。
> 入力・表示・タブ切替の成功を自動判定したものではなく、PASSを主張しません。
> journalctlエラー、診断行0件、期待イベントの欠落はPASSを意味しません。

## 保存範囲

辞書名、path、本文、候補title、入力文字、ユーザー設定、生のjournal行は保存しません。
`diagnostics.log` には、許可した固定fieldを数値・列挙値として検証し、
既知の診断行だけを再構築した内容を記録します。
