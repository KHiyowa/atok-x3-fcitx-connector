# 電子辞典・詳細表示 手動診断レポート

- Repository HEAD: `9fb9be7e8e6b6a805fe8c1dc5ceee4068c755605`
- Collection mode: since (existing journal logs)
- Collection start (UTC): not recorded
- Collection end (UTC): 2026-10-21T15:15:00+00:00
- journalctl since: `provided (redacted)`
- journalctl exit status: 0
- Sanitized diagnostic line count: 708

> これは自動GUI検証ではありません。利用者が手動で操作し、目視した結果の記録です。
> 入力・表示・タブ切替の成功を自動判定したものではなく、PASSを主張しません。
> journalctlエラー、診断行0件、期待イベントの欠落はPASSを意味しません。

## 保存範囲

辞書名、path、本文、候補title、入力文字、ユーザー設定、生のjournal行は保存しません。
`diagnostics.log` には、許可した固定fieldを数値・列挙値として検証し、
既知の診断行だけを再構築した内容を記録します。
