# DockerでのCLI回帰

Linux x86_64、Docker Engineへのアクセス、host UID=1000、展開済みの外部資産が必要。
ホストへのmultilibや開発パッケージの導入は不要。

リポジトリルートで実行する:

```sh
export ATOK_EXTERNAL_DIR='/absolute/path/to/investigation'
sh tools/docker/check.sh
```

初回はネットワークを使って、ホストと同じ Ubuntu リリース（26.04 または
26.10）と開発パッケージを取得し、`atok-x3-test:2604` または
`atok-x3-test:2610` をビルドする。イメージに製品資産は含めない。
Dockerfileのあるディレクトリだけをbuild contextとして送信する。
`tools/docker/Dockerfile` の `BASE_IMAGE` は `ATOK_TEST_BASE_IMAGE` で変更でき、
`ATOK_TEST_IMAGE` でタグを明示できる。ベースイメージとAPTパッケージの
digest／版は未固定のため、完全な再現性は未保証。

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

`tools/docker/check-fcitx5.sh` は同様に `--network=none` と呼出元UID/GIDを使い、
コンテナ内 `/tmp` を `rw,exec,nosuid,nodev` の3GiB tmpfsとして明示する。
一部Docker環境では通常のscratch領域が `noexec` となり、Python unit testが一時
ネイティブmockを起動できないためである。これは試験用scratchに限定され、製品資産や
ホスト領域を実行可能にする変更ではない。mock起動失敗時はrunnerの実行条件と
`build/fcitx5/check-<実行ID>.log` を確認する。Fcitx5 runnerは各実行で `/tmp` 内に新しい
build directoryを使い、既存build cacheに依存しない（実行IDごとの一時出力は`/opt/atok-fcitx-build`へbindしたリポジトリ外の一時ディレクトリ）。Debug／sanitizerともviewerを明示的に有効にする。ログは`build/fcitx5/runner-<実行ID>/check.log`へ保存し、既存ログを上書きしない。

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
