# PropertyAux GTK2 runtime（隔離試験）

PropertyAuxを動かす32bit GTK2/X11互換実行環境と、Fcitx5 AuxServiceへ
つなぐbridgeの手順です。これは通常のATOK入力UIではありません。隔離Xvfbでの製品GUI表示は
確認済みですが、更新版統合の完了、native Wayland／XWayland、ホストFcitx5共存は未確認です。

## ビルド・単体検証

ATOK製品資産とIIIMFソース／ヘッダはリポジトリ外に置きます。IIIMFヘッダを含む
外部ソースツリーを明示してください。製品資産の配置例は [`HANDOFF.md`](HANDOFF.md)。
開発用イメージの作成時だけ依存物を取得し、実行時はネットワークを無効にします。

```sh
export ATOK_EXTERNAL_DIR=/absolute/path/to/external-investigation
export IIIMF_SOURCE_DIR="$ATOK_EXTERNAL_DIR/source/trunk"
docker build -t atok-x3-test:bookworm tools/docker
docker build -t atok-propertyaux-runtime:trixie tools/docker/propertyaux
```

上記の開発イメージと外部IIIMFソースを使い、リポジトリ内でビルド・試験します。
パスは実際の配置から取得し、ホストへの開発パッケージ導入は不要です。

```sh
repo=$(pwd -P)
iiimf=$(realpath "$IIIMF_SOURCE_DIR")
docker run --rm --network=none --cap-drop=ALL \
  --security-opt=no-new-privileges --user="$(id -u):$(id -g)" \
  --mount "type=bind,source=$repo,target=/work" \
  --mount "type=bind,source=$iiimf,target=/iiimf,readonly" \
  --env IIIMF_SOURCE_DIR=/iiimf --workdir=/work \
  atok-x3-test:bookworm sh -c 'make worker propertyaux check-propertyaux'
```

外部ソースは読み取り専用でmountし、生成物はリポジトリの`build/`に置きます。
製品資産をリポジトリへコピーしないでください。別途、worker実行用runtimeを準備する
手順は[`HANDOFF.md`](HANDOFF.md)を参照してください。

`check-propertyaux`はGUIを起動せず、起動計画、mock workerの正常・不正ID応答、FOP
読み取り専用guardを検証します。`make test`は外部IIIMFヘッダを必要としません。
これらの成功は実LE／製品GUI／デスクトップ入力の成功を意味しません。

## 手動GUI試験の準備と制限

既存の隔離Fcitx試験手順 [`gui-trial.md`](gui-trial.md) を使い、新しい試験環境を用意します。
Fcitx5の設定や常駐プロセスをエージェントや試験スクリプトが自動変更することはありません。
`tools/gui/worker.sh`を起動する前に、PropertyAux用イメージをworkerへ明示します。
`tools/gui/start-trial.sh`を使う場合も、同じ環境変数を設定してから起動してください。

```sh
export ATOK_PROPERTYAUX_RUNTIME_IMAGE=atok-propertyaux-runtime:trixie
```

選択中のATOK addonが動作し、trial内の `ipc/aux.sock` が存在する状態で、GUIを
起動する利用者のローカルX11 sessionから次を実行します。

```sh
python3 tools/gui/propertyaux.py /tmp/opencode/atok-gui-XXXXXXXX "$DISPLAY" "$XAUTHORITY"
```

`DISPLAY`はローカルの`:N`形式に限り、X socketと利用者所有の通常ファイルXauthorityが
必要です。Xauthorityを指定・参照できない場合は中止してください。試験はhost UID 1000
を要求します。UID remapや`xhost +`で検査を回避しないでください。

実行コンテナはネットワーク無効、読み取り専用root、権限drop、製品ツリー・bridge・Xauthority・
X socketの読み取り専用mount、新規tmpfsを使います。`$HOME`や既存ユーザーデータはmountしません。
製品設定の保存操作はしないでください。ローカルguardは対象FOP操作を制限しますが、
ファイルシステムsandboxではありません。GTK2 PropertyAuxの保存／変更要求は許可せず、
未知の要求も拒否します。

PropertyAuxを閉じるにはCtrl+Cを使います。閉じるのはGUIコンテナのみで、Fcitx5／worker
は停止しません。終了コード143はcontroller側の停止要求を示し、worker crashの証拠では
ありません。Fcitx5／workerを止める場合は既存trialの手動終了・復旧手順に従い、既存
常駐プロセスや入力設定を置き換えないでください。ログや試験ディレクトリを再利用・上書きせず、
再試験には新しい試験環境を使います。

通常のXKB inline入力は従来経路のままです。この追加runtimeはGTK2補助GUI専用で、
製品資産をイメージへ焼き込まず、別マシンへ移す場合はコードを移送して再ビルドします。
現状x86_64 host向けでARMには対応していません。この環境で作成したruntime imageのIDは
`sha256:79fe4d6900ffe164607c471ed087034131c7d02e94e75e7d119104396aea95f5`です。
このimageの作成と隔離build／guard試験は確認済みです。Xvfbでの製品GUI表示（720×534、
IsViewable）と実LE返信DONE=0も確認しましたが、GUI後の入力確定・正常停止は未確認です。
実GUI試験に使ったのは更新前のworkerであり、拡張後の読み取り方針を含む最終版でのGUI成功とは
扱いません。native Wayland／XWaylandおよびホストFcitx5での確認は利用者による手動試験が必要です。
設定保存は許可せず、製品設定・ユーザーデータを変更していません。調査経緯は
[`docs/evidence/REPORT.md`](evidence/REPORT.md) を参照してください。
