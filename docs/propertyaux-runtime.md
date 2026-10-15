# PropertyAux GTK2 runtime（隔離試験）

PropertyAuxを動かす32bit GTK2/X11互換実行環境と、Fcitx5 AuxServiceへ
つなぐbridgeの手順です。これは通常のATOK入力UIではありません。legacy runtimeでの
隔離Xvfb表示成功と、trixie runtimeを使う今回のhost XWayland起動は別の試験です。
PropertyAuxはGTK2/X11アプリです。ホストがWayland sessionでもXWayland経由で表示し、
native Waylandアプリとして動作するものではありません。ホストFcitx5共存、および
設定画面の表示問題の原因は未確認です。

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

選択中のATOK addonが動作し、trial内の `ipc/aux.sock` が存在する状態で、Fcitx入力メソッドを
右クリックし **ATOKプロパティ（閲覧）** を選択します。右クリック起動ではPythonの手入力は不要です。
従来の手動起動を使う場合は、GUIを起動する利用者のローカルX11 sessionから次を実行します。

```sh
python3 tools/gui/propertyaux.py /tmp/opencode/atok-gui-XXXXXXXX "$DISPLAY" "$XAUTHORITY"
```

`DISPLAY`はローカルの`:N`形式に限り、X socketと利用者所有の通常ファイルXauthorityが
必要です。Xauthorityを指定・参照できない場合は中止してください。試験はhost UID 1000
を要求します。UID remapや`xhost +`で検査を回避しないでください。

各試験は必ず新しいfresh trial/sessionを使い、既存Fcitx5 addon/AuxServiceが
稼働して `ipc/aux.sock` が用意された状態にします。メニュー項目はそのsessionで
有効な場合のみ表示され、同じtrialで閉じた後の再表示も可能です。
起動ログにはstderrの `PAUX_RUNTIME phase=prepared` と `phase=exec` が出ます。
前者はcontainer内HOME/XDG/GTK/X display設定、後者は製品exec直前の実行ファイルと
displayを示します。Xauthorityの内容はログに出しません。設定画面では閲覧のみとし、
設定の保存・変更はしないでください。生成されたログ／trial出力は再利用・上書きせず、
診断の共有が必要な場合は機密値を含まない必要箇所だけを確認してください。

### 起動位置のmetadata-only診断（明示opt-in）

通常起動ではtraceしません。`strace`を含む製品非同梱の別イメージを、通常runtime
作成後にDocker内でbuildします。

```sh
docker build -f tools/docker/propertyaux/diagnostic.Dockerfile \
  -t atok-propertyaux-runtime:trixie-diagnostic .
export ATOK_PROPERTYAUX_RUNTIME_IMAGE=atok-propertyaux-runtime:trixie-diagnostic
python3 tools/gui/propertyaux.py /tmp/opencode/atok-gui-XXXXXXXX "$DISPLAY" "$XAUTHORITY" --trace-startup
```

`--trace-startup`はbridgeのIPC protocol metadata診断（`ATOK_IPC_DIAG=1`）も有効にし、
`strace -f -tt`で限定した起動syscallだけを追跡します。通常起動ではこのbridge診断も無効です。
read/write等の
全I/O syscallは`raw=`指定で引数をraw表記にし、内容をdecodeしません。`-y`/`-yy`/`-xx`
は使いません。execve環境変数、Xauthority、read/write等のpayloadは出力しません。
ログにはsyscall名、時刻、数値引数や開いたファイルpath等のmetadataが含まれることがあります。
診断trace計画markerもpayloadを含みません。

traceは起動時のみのopt-inです。診断イメージが未指定ならtrace時の既定tagを使いますが、
明示した`ATOK_PROPERTYAUX_RUNTIME_IMAGE`は尊重されます。`strace`不在や権限拒否では
エラーとして中止し、capability追加、seccomp解除、権限検査緩和などのfallbackはありません。
手動／trace起動はsingle-use markerを使うため、新しいfresh trialで再実行します。
製品GUIの起動とX displayへの接続を含むため、コマンドは利用者が手動実行してください。

実行コンテナはネットワーク無効、読み取り専用root、権限drop、製品ツリー・bridge・Xauthority・
X socketの読み取り専用mount、新規tmpfsを使います。`$HOME`や既存ユーザーデータはmountしません。
製品設定の保存操作はしないでください。ローカルguardは対象FOP操作を制限しますが、
ファイルシステムsandboxではありません。GTK2 PropertyAuxの保存／変更要求は許可せず、
未知の要求も拒否します。

この起動ではGUIプロセスに限ってXDG設定・cache・data先をcontainer内tmpfsへ分離し、
`GTK_IM_MODULE=gtk-im-context-simple` と `XMODIFIERS=@im=none` を設定します。
GTK simple IMは文字入力のIMEを使わない設定画面向けで、ホストIME設定は変更しません。
これは環境準備とprocess-local IM isolationであり、過去の設定画面未表示の原因を
特定・解消した証明ではありません。

通常の入力を一度activateしてworkerのsessionが作成された後にメニューを使います。
メニュー起動の出力はtrial内 `propertyaux-menu/launch-*` ごとに保存し既存ログを上書きしません。
ホスト表示可否はコンテナbuild／CLI試験から保証されません。利用者の手動試験では、XWayland上で
入力後にPropertyAuxを表示し、キャンセルボタンで閉じて再表示する操作を2回行い、2度目の
キャンセル後に入力を再開できることを確認しました。試験trial名・入力アプリの情報は未報告です。
PropertyAuxのGUIプロセスが終了するとGUIコンテナのみ終了し、Fcitx5／worker
は停止しない設計です。この手動試験ではキャンセル後の再表示と入力再開を確認しましたが、
STOP/DONE正常停止は未確認です。
終了コード143はcontroller側の停止要求を示し、worker crashの証拠ではありません。
Fcitx5／workerを止める場合は既存trialの手動終了・復旧手順に従い、既存
常駐プロセスや入力設定を置き換えないでください。ログや試験ディレクトリを再利用・上書きせず、
再試験には新しい試験環境を使います。

通常のXKB inline入力は従来経路のままです。この追加runtimeはGTK2補助GUI専用で、
製品資産をイメージへ焼き込まず、別マシンへ移す場合はコードを移送して再ビルドします。
現状x86_64 host向けでARMには対応していません。この環境で作成したruntime imageのIDは
`sha256:79fe4d6900ffe164607c471ed087034131c7d02e94e75e7d119104396aea95f5`です。
このimageの作成と隔離build／guard試験は確認済みです。Xvfbでの製品GUI表示（720×534、
IsViewable）と実LE返信DONE=0も確認済みです。さらに2026-10-14、利用者がfresh trial
`MCxOrDYz`でtrixie-diagnostic runtimeを使ったホストXWayland上のPropertyAux表示を手動確認しました。
記録は`ff200000/config03/style05/06/wininfoDONE0`です。更新後workerで表示とDONE=0を確認できたため、
以前の表示失敗の主因はworker更新漏れだったと判断しています。成功窓の新たなgeometry観測はなく、
既知の720×534を今回の表示結果として断定しません。手動確認済みなのはXWayland上のメニュー表示2回、
キャンセル後の再表示、2度目のキャンセル後の入力再開です。GUI後に確定した文字列の一致、
STOP/DONE正常停止、native Waylandでの製品GUI表示、設定保存／変更は未確認です。
製品設定・ユーザーデータを変更せず、実ユーザーデータにも
接続していません。調査経緯は
[`docs/evidence/REPORT.md`](evidence/REPORT.md) を参照してください。
