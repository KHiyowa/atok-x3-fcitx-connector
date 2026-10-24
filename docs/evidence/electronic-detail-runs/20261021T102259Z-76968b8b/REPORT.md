# 電子辞典・詳細表示 手動診断レポート

- Repository HEAD: `aabe14ac4d07a746d7c3e14b97d57ee5b7ca6ddb`
- Collection mode: interactive manual trial
- Collection start (UTC): 2026-10-21T10:21:47+00:00
- Collection end (UTC): 2026-10-21T10:22:30+00:00
- journalctl since: `provided (redacted)`
- journalctl until: `provided (redacted)`
- journalctl exit status: 0
- Sanitized diagnostic line count: 50

> これは自動GUI検証ではありません。利用者が手動で操作し、目視した結果の記録です。
> 入力・表示・タブ切替の成功を自動判定したものではなく、PASSを主張しません。
> journalctlエラー、診断行0件、期待イベントの欠落はPASSを意味しません。

## 保存範囲

辞書名、path、本文、候補title、入力文字、ユーザー設定、生のjournal行は保存しません。
`diagnostics.log` には、許可した固定fieldを数値・列挙値として検証し、
既知の診断行だけを再構築した内容を記録します。

## 操作者の観察（固定選択のみ）

- A: 津でEndなしに詳細ウィンドウが表示された: no
- A: 津で電子辞典タブが2件見えた: no
- B: 対象で用例タブが表示された: yes
- B: 対象で電子辞典タブが表示された: no
- B: Endでタブが切り替わった: no
