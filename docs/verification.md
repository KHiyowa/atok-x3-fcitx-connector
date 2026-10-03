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
