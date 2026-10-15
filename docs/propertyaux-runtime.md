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
# Historical kana input-mode screen trial (2026-10-14)

`build/kana-screen-ready-20261014-01/` は今回の入力方式保存画面確認用に分離した
buildです。通常の `build/fcitx5`, `build/worker`, `build/propertyaux` は上書きしていません。
bridgeの保存は明示opt-inの実験機能です。保存は対象kana設定だけに限定し、完全な純正GUI
bulk保存互換を保証しません。baseline全keysetと送信catalogが一致しない場合や必須値を
省略した場合は拒否します。native Save要求が全カテゴリを送信するGUIでは拒否される可能性が
あり、guardを弱めて回避しないでください。

mainの旧実装との照合では、Fcitx設定変更はATOKへ書き込まず、ATOK側の保存要求が成功し、
DONEと実LE読戻しでモードが確定してからFcitx入力方式を更新します。不明な結果ではfail-closed、
自動再送なしです。KanaKeymapのカスタム値は維持されます。

この節の旧strict stageは現在の起動手順ではありません。

## 入力方式だけ保存するisolated trial（2026-10-15）

`build/input-method-only-ready-20261015-02/` は既存stageを上書きせず作成したimmutable
stageです。addon・worker・PropertyAux artifactsを含み、stage rootの`SHA256SUMS`を検証します。
`tools/gui/start-kana-screen-trial.sh`と`start-dicset-screen-trial.sh`はこのstageを既定にします。

利用者が保存を明示opt-inしたこのtrialではnative bulk Saveから入力・変換のnamed mode
（漢字入力モード）だけを保存します。その他の項目はGUI上で変更されていても保存されません。
Fcitx menu labelは「ATOKプロパティ（入力方法だけ保存・他は破棄）」で、launcher terminalにも
同じ制限を表示します。GUI起動時は`ATOK_PROPERTYAUX_ALLOW_KANA_SAVE=1`と
`ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY=1`を明示します。通常・旧strict起動は既定で変更しません。

Dockerでpure policy 1件、CTest 8/8、PropertyAux plan/menu/guard、direct/routed shim fixtureを確認。
fixtureでは追加のother値が変化したnative Saveがmode-only worker requestになり、legacy strictでは
拒否されます。さらにfresh tmpfs storeの実LE shim helperでnative GET/Save/Finish、kana readback、
restoreを確認しました。実LE fixture自身はother-key差分を持たないため、その差分分離の根拠はpure/mock
fixtureです。これはheadless検証でありnative GUIのSave操作や実アプリの入力確認ではありません。
GUI試験は利用者のみが新しいfresh trialで実施してください。native GUI Save後のFcitx実LE readback
同期・「あ/ち」入力・無関係profile値不変の確認は未実施です。

## Native Save隔離trial（2026-10-15）

新stage `build/native-save-ready-20261015-01/` は旧stageを上書きせず、addon・worker・PropertyAux
artifactを新規buildしてmanifestで検証します。CMakeは新しいbuild directoryからconfigureし、旧stageの
CMakeCacheやproduct設定・profile・辞書をコピーしません。起動は
`tools/gui/start-native-save-screen-trial.sh` の明示opt-inのみで、既存host Fcitx5が動作中なら拒否し、
`ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1`を設定して旧mode-only flagをunsetします。既定のlauncherは
このNative policyへ切り替えません。

Native pathはknown structural shapeだけを検査し、Save 04の複数pair、SaveKey 08、SaveRoma 09、
Finish 0a/0bのraw payloadを実LEへ転送します。style packed valueをtable decodeせず、section/key/valueの
enum・baseline・差分一致や全項目readbackを要求しません。未知command、malformed count、invalid UTF-16は
拒否します。GUI labelは「ATOKプロパティ（純正保存・隔離試験）」、起動terminalはfresh user store専用・
動作未保証・実ユーザーデータ未接続と表示します。

workerは実LEのACK reply shapeとDONEを確認しますが、LE handler status 1/0だけでは各値や全項目が保存された
ことを保証しません。Finish成功後、かな入力同期のための実LE mode Getは行いますが、他設定のreadbackは
行いません。Docker normal/ASan CTest 9/9、PropertyAux shim test、worker build、fresh tmpfs実LEのnative
bulk Save/Finish/opaque fixture key readbackとopt-in/GUI-role/fresh-store拒否を確認しています。
さらにheadless実Fcitx Engine/AuxService＋実LEのNative operation 11 Save/no-op/Finish、Finish後の
mode Get同期、同じinput contextで「あ」→「ち」の実commitまで確認しました。GUI peerはmock
PropertyAux protocol clientであり、製品画面操作ではありません。
native Wayland/XWaylandを含む純正GUI操作・保存後の実入力は未確認です。実home、既存store、product mount
へのwriteはありません。従来のmode-only screen trialとdefault read-only起動は独立して維持します。

実LE確認時もnetwork無効、製品mount read-only、UID 1000、private socket/storeを維持します。
製品binaryを変更せず、実ホームや既存ユーザーデータを使いません。保存したログを上書きせず、
今回の調査記録は `docs/evidence/REPORT.md` に追記します。

過去の辞書セット画面限定Get互換試験にはimmutable stage
`build/dicset-compat-ready-20261015-01/` を使用します。`tools/gui/start-kana-screen-trial.sh`
の当時のdefaultもこのstageでした。現在は上記input-method-only stageがdefaultです。
`ATOK_KANA_SCREEN_STAGE`で明示上書きできます。
起動launcherは必要なaddon/worker/PropertyAux artifactの存在を確認後、stage内
`SHA256SUMS`をstage相対pathで検証します。manifestが欠落・不一致なら起動しません。
別cwdから起動してもrepo rootとstageを解決して検証し、既存stage artifactは変更しません。
trial controllerへも選択済み`ATOK_WORKER_BUILD_DIR`を明示転送し、controllerから実worker containerへ
同じworker buildをmountします。`ATOK_IPC_DIAG=1`は明示opt-in時だけcontrollerとworker containerへ
伝搬し、通常起動では無効です。診断はprotocol metadataのみでpayload／辞書値を記録しません。

互換範囲はsource-only GUI roleのknown-shape Getです。実LEの既知system-dictionary空値と、
利用者が明示承認したcanonical `辞書セット名称` keyのみ、安全に読んだfresh profile値で補完します。
名称は実LE値が空または厳密に`""`の時だけ補い、非空実値・user dictionary・学習値・他keyは
変更しません。名称を含む設定保存も追加許可しません。Get互換はnative GUIでの保存成功を意味せず、
ATOK保存後にFcitxから実LE readbackしmode同期できることも未確認です。製品binaryは変更していません。
辞書画面validation解消も未確認のため成功扱いしません。40/40名称replyが`""`（二重引用符2文字）
だった事実を「実名称あり」とした過去記述は誤りとして撤回済みです。

当時のこのstageにはsourceのaddon・worker・PropertyAux artifactがあり、Docker通常
CTest 7/7、ASan CTest 7/7（`ASAN_OPTIONS=detect_leaks=0`）、および実LE headless kana-save/readback
回帰がPASSしています。これはcompiled＋headless passまでのscreen-trial準備であってGUI成功保証では
ありません。LSanを無効化しているためリーク検証成功とは扱いません。native GUI保存、readbackによる
mode同期、validation解消は利用者確認待ちです。

上記dicset stageの過去の画面試験案内です。現在の画面試験は必ず入力方式だけ保存するpolicyと
明示を伴う最新sectionの手順を優先してください。画面試験は利用者が行ってください。既存Fcitx5を手動で終了し、古いtrialがあればそのterminalで
Ctrl+Cしてから、新しいfresh trialのみを使います。他の設定を編集したり、未確定入力中に操作したり
しないでください。辞書セット画面で基本的なdictset errorが解消するかは未確認です。表示停止時は
無言で繰り返し試さず中止し、trialのlog pathと表示されたerrorを共有してください。再表示成功は
保証しません。製品設定保存はこの試験の確認対象ではありません。

一行の起動コマンド（実行は利用者のみ）:

```sh
ATOK_EXTERNAL_DIR=/absolute/external/investigation sh "/path/to/atok-x3-fcitx-connector/tools/gui/start-kana-screen-trial.sh"
```

ATOK設定変更を試す場合でも、画面の表示だけから成功と判断せず、保存後のFcitx実LE readbackとmode
同期を別途確認してください。現時点では未確認です。

過去の案内として記載した入力方法画面では、PropertyAuxメニューの「ATOKプロパティ（入力方法の保存）」を使いました。
入力・変換の基本入力方法を「Kanaのみ」にしてOK、閉じて再度開き、Kanaが保持されたことを確認。
キャンセルで閉じ、入力欄で `Aち` を確定できることを確認します。次にRomanへ変更・保存し、
再表示でRomanを確認してから `Aあ` を入力・確定します。未確定文字列には触れず、他の設定や
Style Editorは変更しません。native Waylandアプリ入力とPropertyAuxのXWayland画面は別々の
経路として報告してください。これは試験版の手順で、保存成功を保証しません。

## ユーザー辞書名の接続修正・手動確認候補（2026-10-15）

利用者続報: 接続修正後、純正設定画面の警告が消え、学習についても特に問題は見られない
との報告を得ました。trial path・個別操作結果・ログは未採取です。以下の「GUI未確認」は
この報告以前の試験範囲であり、全操作や実機再起動後保持を確認したという意味ではありません。

`build/userdic-gui-ready-20261015-01/`は、実LEのGUI向けGetが厳密な`1,`を返す場合だけ、
fresh profileの同じ辞書セットの正規値を補うworkerを含みます。先頭`1`は純正Getの固定値であり、
辞書番号ではありません。ファイル名は生成せずprofileから取得します。安全なASCII basenameの
`.dic`だけを許可し、通常role・非空の実LE値・Save処理は変更しません。

disassemblerは純正Getが`1,<basename>`を生成し、GUIのdecode/Saveもbasenameを扱うことを確認。
GUIの空名警告を避けるための形式は整合していますが、純正GUIでの警告解消は未確認です。
実LEのGet/Save回帰と手動GUI確認を区別してください。全unit suiteの再実行ではkana baselineの
ASan DEADLYSIGNALも観測しており、全試験の安定成功を意味しません。詳細はREPORT末尾。

全10セットの実測GUI値をSave→Main Finish→再Getして一致し、標準セットのinput context
再作成後の学習保持も確認しました。manifest検証済みの上記stageを手動確認候補とします。
全セットで実変換した結果ではなく、純正GUIの動作もまだ確認していません。

### 手動確認手順

既存trialはその起動端末のCtrl+Cで終了します。通常Fcitxが動作している場合の一時停止は
`docs/gui-trial.md`に従って利用者が行ってください。起動scriptは既存daemonを変更せず拒否します。
リポジトリrootで、外部資産パスを自分の環境に合わせて実行:

```sh
ATOK_EXTERNAL_DIR='/home/khiyowa/ATOK for Linux X3/investigation' \
ATOK_NATIVE_SAVE_STAGE="$PWD/build/userdic-gui-ready-20261015-01" \
sh tools/gui/start-native-save-screen-trial.sh
```

1. 新しい入力アプリで通常入力し、`かんじ`の候補から「幹事」を選んで確定。
   再変換して候補順を控え、未確定文字列を取消してから純正設定画面を開きます。
2. 標準辞書セットのユーザー辞書欄に名前があることを確認します。
   辞書の追加・削除・別辞書への変更は行わず、まず無変更でOKを押します。
   期待結果は「ユーザー辞書未設定／この辞書セットは学習しません」の警告が出ないこと。
3. 再表示で辞書欄が維持されることを確認し、閉じてから再度`かんじ`を変換します。
   保存前の学習結果と通常入力が維持されるか確認してください。
4. 必要なら従来と同じ入力方式の切替保存も試します。他の設定は変更しません。

共有してほしい情報: `Fresh trial:`のpath、入力アプリとWayland/XWayland経路、
辞書欄の表示、警告の有無と正確な文言、OK後の再表示・入力・候補順、
trial内の`fcitx.log`・`worker.log`・`controller.log`（PropertyAuxログがあればそれも）。
異常時は追加の保存をせず起動端末でCtrl+C。通常Fcitxへの復帰は`docs/gui-trial.md`に従います。

これはfresh tmpfsの試験です。停止時に学習・設定は破棄され、実ホーム・既存辞書には接続しません。
戻す場合も新stageを上書きせず、次回起動の`ATOK_NATIVE_SAVE_STAGE`を以前のstageへ戻し、
新規trialを使ってください。通常設定へのbackup自動上書きは不要です。
