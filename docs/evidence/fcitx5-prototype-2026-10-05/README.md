# Fcitx5最小試作の証跡（2026-10-05）

既存CLI回帰分を `4a1f523` にコミットした後の、未コミットのFcitx5試作を検証。
実装と制限・再現手順は `docs/fcitx5-prototype.md`。

- `check.log`: Ubuntu 26.04 / Fcitx5 5.1.19-1、通常版2/2 suite、ASan/UBSan版2/2 suite。
  protocol、nonblocking IPC、模擬frontend、context破棄後の遅延COMMIT破棄、socket安全検査、
  SharedLibrary loader／factory／入力メソッド定義を検証。
- `real-client.log`, `real-worker.log`: 64bit Fcitx API試験engine→32bit実LE worker。
  漢字の確定、Esc取消し、Enter FORWARD一度、12秒待機後の再入力、context破棄。
  workerは通常終了0で、ログは空。製品を含まないclientと製品をmountするworkerを別コンテナで実行。
- `cli-regression.log`: 追加後も既存の `make test probe worker check-ipc check-probe` と監査がPASS。
- `image.json`: Fcitx開発image情報。build contextに製品資産は含めない。
- `SHA256SUMS.sha256`: 上記ログ・image情報のhash。

headless testは通常のアドオンを全て無効にしてFcitx `Instance` を初期化するため、
`keyboard-us` がないというcoreログが出る。GUI/frontendを起動せず、試験用contextから
engine APIを直接呼ぶ設計であり、loader suiteでは別途 `Loaded addon atokx3` を確認。
sanitizerはconnectorコードに適用し、ATOK／workerや配布版Fcitx本体をinstrumentしていない。

実GUI／Wayland入力の証跡ではない。ホストのパッケージ導入・設定変更、実ユーザーデータ接続、
候補UI、複数context、汎用reset、終了／入力中クラッシュ調査は行っていない。
