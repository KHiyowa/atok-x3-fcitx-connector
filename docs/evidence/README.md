# 調査証跡の保存方針

旧workspaceの調査成果を明示的なファイル単位で取り込みました。
元の調査ディレクトリは変更していません。

| 旧パス | リポジトリ内 |
|---|---|
| `investigation/REPORT.md` | `docs/evidence/REPORT.md` |
| `investigation/probe/*.log` | `docs/evidence/logs/*.log`（176件） |
| `investigation/probe/README.md` | `docs/evidence/probe-original.md` |
| `investigation/host/README.md` | `docs/evidence/host-prototype-original.md` |
| `investigation/probe/runtime-libraries.sha256` | `docs/evidence/runtime-libraries.sha256` |
| `investigation/host/atok_adapter.*` | `src/host/atok_adapter.*` |
| 診断ホスト・回帰Python | `tools/probe/`（外部資産参照へ変更） |

`import-manifest.json` は取込元と**取込時**SHA256。移植後のコード変更があるので、
変更後ファイルのhashを表すものではありません。保存ログ／報告の旧本文は維持し、
REPORT末尾にはIPC試作の結果を追記しています。
REPORT先頭の初期Darwin環境の記述を、後日のLinux実験で上書きしていません。
報告中の無効試験・否定結果も残し、成功例だけに選別していません。

未収録：ATOK製品、辞書・設定・ユーザーデータ、配布media/archive、同梱IIIMF
ソース／ヘッダ、逆アセンブル全文・シンボル表、生成済み実行ファイルとobject。
報告中のそれらのパスは、リポジトリに存在するとの主張ではありません。
hashやログ中の製品パスは参照情報で、製品データを含みません。

再実行ログは `tools/probe/*.log`（Git対象外）へ書き、保存証跡を上書きしません。
新しい成果を証跡へ追加するときは内容を確認し、明示的にコピー・stageしてください。
`make audit` はGit indexの全ファイルを型・文字列内容・entry modeで検査します。
バイナリの「.gitignoreで隠すだけ」には頼りません。

IPC試作の証跡は `ipc-prototype/` と `ipc-prototype.sha256`。現在の生成結果は
`build/ipc/` に書き、保存済み証跡には自動で上書きしません。
未stageの変更も検査するときは `python3 tools/audit_repository.py --working-tree`。
