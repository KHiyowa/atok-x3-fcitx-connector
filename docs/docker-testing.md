# DockerでのCLI回帰

Linux x86_64、Docker Engineへのアクセス、host UID=1000、展開済みの外部資産が必要。
ホストへのmultilibや開発パッケージの導入は不要。

リポジトリルートで実行する:

```sh
export ATOK_EXTERNAL_DIR='/absolute/path/to/investigation'
sh tools/docker/check.sh
```

初回はネットワークを使って `python:3.11-slim-bookworm` と開発パッケージを取得し、
`atok-x3-test:bookworm` をビルドする。イメージに製品資産は含めない。
Dockerfileのあるディレクトリだけをbuild contextとして送信する。
ベースイメージとAPTパッケージのdigest／版は未固定のため、完全な再現性は未保証。

開発コンテナ内で `make test probe worker check-ipc check-probe` とリポジトリ監査を実行する。
外部資産は読取専用、外部の `connector-runtime/` のみ準備用に書込み可能とする。
ソースと生成ログはホストと共有し、ホストの利用者UIDで作成する。
`ATOK_RUNTIME_DIR` でruntimeの場所、`ATOK_TEST_IMAGE` でイメージ名を変更できる。

開発コンテナはホストのDocker socketを使い、既存runnerから別の試験コンテナを起動する。
**Docker socketへのアクセスはホストを操作できる強い権限であり、開発コンテナはsandboxではない。**
信頼するリポジトリのコードのみ実行する。外部パスとソースパスをホストと同一にmountするのは、
ホストdaemonによるbind mountを正しく解決するため。

実LE試験コンテナにはDocker socketを渡さない。network無効、read-only rootfs、
製品mount読取専用、capability削除、UID=1000、新規ユーザーデータtmpfsを維持する。
実ホームや過去のnamed storeを接続しない。

runnerの既定動作は従来どおり `python:3.11-slim` とホストの `/lib32`, `/usr/lib32`。
このスクリプトでは `ATOK_TEST_CONTAINER_LIBS=1` を指定し、ホストライブラリをmountせず、
選択したイメージに導入済みの32bitライブラリを使う。

ログは `build/docker/check.log`、`build/ipc/`、`tools/probe/*.log`。
保存済みの `docs/evidence/` のログは上書きしない。
これはCLI回帰であり、Fcitx5／Waylandでの実入力検証ではない。
Fcitx5アドオンの別イメージでのビルド・headless試験は
[Fcitx5最小試作](fcitx5-prototype.md) を参照。

この環境ではnative ASan試験のPIE実行形式に断続的な起動失敗を観測したため、
単体試験のsanitizer版は非PIEでビルドする。ASan/UBSanは引き続き有効。
製品コードやworker全体をsanitizerで検査したという意味ではない。
