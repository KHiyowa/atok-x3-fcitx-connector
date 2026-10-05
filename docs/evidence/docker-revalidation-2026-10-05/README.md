# Docker環境での再検証（2026-10-05）

- 元HEAD: `893efa9`。Docker対応と単体試験のビルド変更は未コミット。
- ホスト: Ubuntu 26.04.1 LTS、Linux x86_64、UID/GID=1000、Docker Engine 29.8.2。
- 試験イメージ: `atok-x3-test:bookworm`、Debian bookwormベース、GCC 12.2.0、Python 3.11.17。
- 実行: `ATOK_EXTERNAL_DIR='/home/khiyowa/ATOK for Linux X3/investigation' sh tools/docker/check.sh`。
- 最終実行は終了コード0。ホストへのパッケージ導入・GUI設定変更・実ユーザーデータ接続なし。

## 結果

- adapter／wire: 32bit単体試験とnative ASan/UBSanがPASS。
- native非PIE sanitizer版を各100回連続実行し、双方100/100 PASS。
- IPC選択・状態遷移23/23、学習込み反復20/20、実LEの2sessionがPASS。
- 不正frame5種類は切断・worker exit=10。16session上限、再作成、非表示cache拒否などもPASS。
- probe選択24/24、AUX交渉14/14、反復20/20、2sessionがPASS。
- リポジトリ監査がPASS（この証跡保存前の318ファイル）。

実LE試験はnetwork無効、read-only rootfs、製品読取専用、新規ユーザーデータtmpfs。
開発controllerのみDocker socketを利用し、実LE試験コンテナには渡さない。

## 環境調整と制約

最初の実行は実LE試験まで成功したが、監査用Gitがイメージになく監査に失敗した。
Gitを追加後の再実行では、native PIE ASan版adapterが断続的に
`AddressSanitizer:DEADLYSIGNAL` を出して終了139となった。
同一バイナリの連続実行でも1回目成功・2回目失敗を観測。
非PIE版adapterが100回連続成功したため、adapterとwireのsanitizer版を
`-fno-pie -no-pie` でビルドし、その後全回帰と各100回のsanitizer試験を成功させた。
起動失敗の根本原因を確定したものではなく、sanitizerは無効化していない。
製品コード／worker全体のsanitizer検査や終了・入力中クラッシュの調査は行っていない。
Fcitx5／Wayland実入力も未検証。

## 保存内容

- `docker/check.log`: 最終回帰の出力。
- `docker/sanitizer-repeat.log`: ELF形式と各100回のsanitizer試験。
- `docker/image.json`, `packages.log`: イメージ情報と導入パッケージ版。
- `ipc/`: worker出力、request/reply transcript、集計。
- `diagnostic-probe/`: probe回帰ログ。
- `probe/runtime-libraries.sha256`: 外部runtimeの取込元hash。
- `sanitizer-initial-failure.log`: Git追加後のPIE ASan試験失敗記録。
- `SHA256SUMS.sha256`: 保存ログ等のhash（本READMEは対象外）。

旧証跡は変更していない。製品資産やコンパイル済み実行形式は保存していない。
