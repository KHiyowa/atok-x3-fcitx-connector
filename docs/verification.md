# リポジトリ分離後の検証（2026-10-03）

Ubuntu 24.04.4 x86_64、既存GCC multilib／Docker環境で、移植したパス構成を使用。
Kubuntu/Fcitx5上の入力試験ではない。

```sh
ATOK_EXTERNAL_DIR=/absolute/external/investigation \
IIIMF_SOURCE_DIR=/absolute/external/investigation/source/trunk \
make test probe check-probe
```

| 検査 | 結果 |
|---|---|
| pure C adapter単体（32bit） | PASS |
| pure C adapter単体（native ASan/UBSan） | PASS |
| 候補選択・状態遷移 | 24/24 PASS |
| AUX登録／交渉 | 14/14 PASS |
| 同一session反復 | 20/20候補／確定一致 |
| 実LEの2session往復 | A=幹事／B=箸、正しいsessionへ確定 |

再検証の実LEログ40件は `evidence/repository-check/`、そのhashは
`evidence/repository-check.sha256` に保存。外部runtimeの準備先はリポジトリ外。
本体／辞書mountは読取専用。Git対象の製品資産はゼロ。

元の176ログと報告は `evidence/logs/` と `evidence/REPORT.md` に保存し、
分離後の再検証で上書きしていない。終了／クラッシュ調査は再開せず、
既存quick終了を試験補助として使用しただけ。

## IPC worker試作の追加検証

```sh
make test worker check-ipc check-probe
```

同じ外部資産を使い、独立workerを診断ホストとは別にビルドして検証した。
unitはadapterに加えてframingも32bit／native ASan/UBSanでPASS。
IPC selectionは23/23（RESET no-opの1例はAPIを追加せず除外）。
2session focus往復・確定先、候補ページ移動、Esc取消し、非表示cache拒否、
学習込み20回、session再作成、16session上限が成功。
不正frame5種類はexit=10で切断。既存probe全試験も再実行成功。

`evidence/ipc-prototype/` にrequest/reply transcript、worker出力、集計と
ビルド・試験全文を保存。hash一覧は `evidence/ipc-prototype.sha256`。
実ユーザー環境とFcitx5入力は未検証、終了・crash調査は引き続き保留。
