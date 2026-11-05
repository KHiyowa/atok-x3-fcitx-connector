# 開発履歴

このディレクトリは、現在の仕様や入口文書から分離した過去の記録を保存する。
現行仕様の参照元ではない。内容は当時のままで、リンクだけ移動先から解決できる形へ調整している。

| 文書 | 内容 |
|---|---|
| [`readme-2026-11-05.md`](readme-2026-11-05.md) | 文書整理前の`README.md`全文。時系列の機能追加・調査・既知の制約・当時のbuild/検証記録を含む。 |
| [`architecture-headless-2026-11-05.md`](architecture-headless-2026-11-05.md) | 文書整理前の`docs/architecture.md`全文。初期のheadless単一context試作を前提とした境界説明。 |

現行の文書:

- [`../../README.md`](../../README.md): 概要、対応範囲、導入・build、試験、参照先。
- [`../current-spec.md`](../current-spec.md): 現行機能、互換維持範囲、安全境界、確認済み／未確認。
- [`../architecture.md`](../architecture.md): 現在のプロセス構成、データフロー、状態所有。
- [`../HANDOFF.md`](../HANDOFF.md): 直近の引き継ぎ（時系列）。
- [`../evidence/REPORT.md`](../evidence/REPORT.md): 追記専用の証跡。過去の記録を上書きしない。

過去のREADMEに含まれる「現在は未対応」「既知の制約」等の記述は、書かれた時点の状態であり、
現行の対応範囲を表さない。現行の制約は[`../current-spec.md`](../current-spec.md)と
[`../backlog.md`](../backlog.md)を参照する。
