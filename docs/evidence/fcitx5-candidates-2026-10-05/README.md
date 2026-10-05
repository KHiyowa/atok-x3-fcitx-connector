# 候補UI接続のDocker検証（2026-10-05）

- `check.log`: Fcitx5 5.1.19の通常／ASan/UBSan suite、模擬候補・page・クリック・安全検査。
- `gui-tools-check.log`: private profile／backup、fresh worker、実LE候補操作を含む
  headless入力、single-use拒否・signal／時間上限停止の回帰。
- `real-client.log`: 独立workerに接続するheadless Fcitx試験。次→前→次page、
  2page目候補のクリック相当から「完二」を一度だけ確定。
- `SHA256SUMS.sha256`: 上記ログのhash。

GUI／session bus／実ホームを接続せず、実LEはnetwork無効・製品mount read-only・fresh tmpfs。
通常／sanitizer試験の警告は全addon無効の模擬frontend環境によるもの。
製品コードをsanitizerで検査した意味ではない。

実描画・マウスイベント・Kubuntuでの候補UI操作は未検証。
既存の基本変換成功の利用者報告とは区別する。
