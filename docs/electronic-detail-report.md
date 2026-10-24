# 電子辞典・詳細表示の手動診断レポート

## 新しい手動試験を実施

リポジトリのルートで、次の1コマンドを実行します。

```sh
python3 tools/probe/collect_electronic_detail.py --commit
```

スクリプトはGUIを自動操作しません。案内に従って利用者が操作し、開始・終了時にEnterを押します。
対象アプリがWayland nativeかXWaylandかを記録しておいてください（入力を行わず、ファイルにも保存しません）。

1. 変換中の未確定入力を確定または取消し、詳細窓があれば閉じます。
2. 「つ」→「津」を選び、Endを押さず2秒以上待ちます。詳細窓と、利用可能なら2件の電子辞典タブを確認します。Escapeで取消します。
3. 「たいしょう」→「対象」を選び、Endを押さず2秒以上待ちます。用例タブ、利用可能な電子辞典タブを確認し、Endでタブ切替を観察します。Escapeで取消します。
4. スクリプトの固定選択promptで目視結果をyes/no/未記録として記録するか選びます。自由記述は求めません。

既定出力先は `docs/evidence/electronic-detail-runs/` の一意なprivate directoryです。
`--commit` は今回作成した `REPORT.md` と `diagnostics.log` だけをcommitします。pushはしません。
既存のindexにstage済みの変更はcommit対象に含めず、stage状態のまま残します。
開始前にgit identityを検査し、未設定なら採取前に停止します。採取後のcommit失敗時は生成済みレポートを保持します。pushは行いません。

## 既存ログを採取

手動再現をもう一度行わず、すでにjournalにあるログを採取する場合は次のようにします。

```sh
python3 tools/probe/collect_electronic_detail.py --since '2026-10-21 18:00:00' --commit
```

`--until '2026-10-21 18:10:00'` のように終了時刻を足すこともできます。

`--since` は必須で、`--until` は省略できます。この経路ではjournal範囲の採取だけを行い、GUI操作や観察promptは行いません。
成功・0件・journalctl失敗を自動PASSとは扱いません。

作成したcommitを別の開発checkoutへ取り込む場合は、使用するremoteとbranchを各自確認した後、開発checkout側で
通常の `git fetch <確認済みremote>` と `git merge --ff-only <確認済みremote>/<確認済みbranch>` を行います。
この手順はremote/branchを推測せず、スクリプト自身はfetch・merge・pushを行いません。

## プライバシーと検証境界

収集対象は既知のengine／adapter／worker診断行だけです。既知keyの値も数値範囲・真偽値・列挙値で検証し、
未知keyや不正値の行は破棄します。辞書名、path、本文、候補title、入力文字、一般のLEエラー行、
ユーザー設定、raw journalは保存しません。journalctl出力はメモリ上でallowlist projectionした後に破棄します。

REPORTのRepository HEADはこのcheckoutのソースrevisionであり、実行中に導入済みのbinary revisionを示すものではありません。
REPORTには明示的に「自動GUI検証ではない」と記録します。人が観察した結果も自動判定ではなく、
Wayland/XWaylandそれぞれの受入を代替しません。診断行が0件、期待イベントが欠落、journalctlが失敗した場合は
未取得として扱い、製品の成功とは判断しません。

診断bundleが古い場合、電子辞典の新しいdiagnostic eventがjournalに出ないことがあります。
`--since` は既存ログの採取に利用できますが、新fieldの検証には現行診断bundleへの更新が必要です。
bundleの更新・導入・ログアウト/ログイン等は利用者が既存の確認手順に従って行い、このスクリプトは実行しません。

## 設定readback診断 (component=settings)

`ATOK_FCITX_TRACE_DETAIL=1`（または既定ON bundle）では、設定readback・GUI起動判定の固定metadataが
`ATOK detail component=settings` として出力されます。収集対象は `component=settings` の allowlist に
限定され、設定値、入力、本文、path、生のerror文字列、mode名・数値は収集しません。`detail_ready`
は取得状態（ready）のみを表し、実際の表示modeは出力しません。

主なevent/reason:
- `save_callback`: `ok` / `save_failed`
- `refresh`: `none`
- `probe_queued`: `ok` / `enqueue_failed`
- `probe_done`: `ok` / `not_idle` / `focus_lost` / `worker_failed`
- `query_queued`: `ok` / `enqueue_failed`
- `query_done`: `ok` / `invalid_reply` / `not_idle` / `worker_failed`
- `gui_open`: `ok`
- `gui_blocked`: `input_busy` / `worker_failed` / `reset_pending` / `composition_active` / `not_ready` / `unavailable`
- `client_failure`: `worker_failed`

真偽値フラグは `active`, `focus`, `busy`, `created`, `failed`, `reset_pending`,
`composition_active`, `mode_pending`, `settings_pending`, `settings_attempted`,
`detail_ready`, `helper_available` です。`deferred_keys` はbounded queue長です。
`helper_available` はviewer helperの利用可否であり、`detail_ready` はreadback取得状態です。
GUI起動成功はプロセスspawn要求までを意味し、実GUI表示成功を意味しません。

Repository HEAD はこのcheckoutのソースrevisionです。実行中のbinary revisionとは異なる場合があります。

### 保存後の不具合を再採取する場合

新しい診断に対応したbundleを利用者が導入した後、収集を開始し、未確定入力のない状態で
ATOK設定を自動→手動→無効→手動の順に保存してください。各保存後に設定画面を開き直せるか、
手動では2秒待っても自動表示されずEndで開くか、無効では開かないかを確認します。
異常が出たらそれ以上の設定変更はせず収集を終了し、生成レポートと、失敗した操作・
native Wayland／XWaylandのどちらかを共有してください。設定値そのものは診断ログには記録されません。
実ホームの辞書・設定を使った試験はエージェントから実行せず、利用者が試験用プロファイルで行います。
