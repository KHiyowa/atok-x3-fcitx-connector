# ATOK X3 Fcitx Connector

Kubuntu / Fcitx5向けに、ATOK X3の32bit LEを別プロセスで利用するための試作。
現在は **32bit C LE worker＋非同期IPC＋64bit Fcitx5アドオンの最小試作** まで。
単一contextのheadless入力検証済み。実GUIの全経路互換・インストーラーは未完成で、
実ユーザーデータには未接続です。

**新環境・新セッションで再開する場合は [docs/HANDOFF.md](docs/HANDOFF.md) を先に読んでください。**
IPC追加分と引き継ぎ文書を含む最新コミットを移動してください。
初期コミット `2242ef8` だけにはworker／IPC試作が含まれていません。

## 構成

2026-10-15: 現行mainを土台にinstaller stagingとisolated-root installer toolingを移植しました。
Qt settings/brokerは含めず、stageは製品server/share/config/LEとupdater core/de overlay、
current addon metadataおよびworker artifactを対象にします。Docker内で配布・撤去、multiarch配置、
実製品asset staging、native workerの実LE起動・変換・確定・終了を確認しました。
Fcitx Engineのnative起動はmockで検証し、通常／ASan CTest各11件PASSです。
native起動は`ATOK_FCITX_ENABLE_NATIVE=1`の明示指定時のみで、既存の隔離socket接続を優先します。
GTK2 PropertyAux/DicUTはfresh-trial限定で、installer同梱物ではありません。
host install・VM操作・導入後GUIは未検証です。常用可能という意味ではありません。
Docker bundle buildは既定`atok-x3-fcitx5:resolute`を使い、
`ATOK_FCITX_TEST_IMAGE`（およびworker用`ATOK_TEST_IMAGE`）で差替え可能です。
詳細・後続接続点は[installer移植記録](docs/installer-staging-investigation.md)と
[引き継ぎ](docs/HANDOFF.md)を参照。

- `src/host/`: 実環境向け実装の基礎となるCアダプター。
- `src/worker/`, `src/ipc/`: 診断用介入を含まないworkerとIPC framing。
- `src/fcitx5/`: 64bit C++アドオン、非同期IPC、限定キー変換。
- `tests/unit/`: 製品コードを実行しない単体試験。
- `tests/ipc/`: 64bitクライアントから実32bit workerへの隔離試験。
- `tools/probe/`: 32bit LE診断ホストと再現試験。実運用コードではありません。
- `docs/evidence/`: これまでの報告・176件の実行ログ・取込元のhash。
- `docs/architecture.md`: 境界と未実装部分。

**ATOKバイナリ、辞書、製品設定、ユーザーデータ、配布アーカイブ、同梱IIIMF
ソース／ヘッダは収録していません。** 逆アセンブル全文とシンボル表も未収録です。
必要な資産は利用者が別途用意し、リポジトリ外に置きます。

## ビルド・検証

Docker中心の環境では [docs/docker-testing.md](docs/docker-testing.md) の手順で、
ホストに開発パッケージを導入せずCLI回帰を実行できます。
Fcitx5アドオンのDockerビルド・headless検証は [最小試作](docs/fcitx5-prototype.md) を参照。
PropertyAux GTK2 bridgeの隔離ビルド・単体検証、Fcitx右クリックメニューによる閲覧専用起動と手動GUI試験の制限は
[PropertyAux runtime](docs/propertyaux-runtime.md) を参照。
GTK2 shimのkana Save/Finishをfresh-store実LEへ接続するGUIなし試験は、
`tools/docker/check-propertyaux-real-kana.sh` を参照（`docs/evidence/REPORT.md`にmock試験と実LE試験を区別して記録）。
実機でのfresh store起動・設定退避・復元手順は [GUI試験](docs/gui-trial.md) を参照。
かな配列は製品設定窓とは別の[Fcitx標準connector設定](docs/fcitx-kana-config.md)で選択できます。
標準XKBまたはユーザー用XKBファイルをカナ漢の間だけ使用し、Ｒ漢の入力配列は変更しません。
USキーボードのMacかな配列互換サンプルは `data/kana-us-mac.xkb`。
Windows版の互換配列は同梱しません。必要な場合は独自のXKB配列を用意してください。
worker／試験Fcitx起動とATOK選択は `tools/gui/start-trial.sh` でまとめて行えます。

辞書ユーティリティはパレットを経由せず、Fcitx右クリックの「ATOK辞書ユーティリティ」から起動します。
fresh storeでの純正GUI登録・一覧・1文節変換まで隔離検証済みです。
利用者はtrial `E3ZxMwMb`で辞書画面内の日本語入力・確定、Kateへの復帰、指定語登録と変換を確認しました。
辞書画面ではXIM向けフロートpreeditを使用し、試験辞書は終了時に破棄されます。
起動・手動確認・制限は[DicUT runtime](docs/dicut-runtime.md)を参照してください。

既存のLinux GCC multilib環境が必要です。依存物の自動取得はしません。
IIIMF ABIヘッダは外部ソースtreeから参照します。

```sh
export IIIMF_SOURCE_DIR=/absolute/external/iiimf/trunk
make test
```

実LE試験には、これまでの調査と同じ展開済みtreeをリポジトリ外に用意します。

```sh
export ATOK_EXTERNAL_DIR=/absolute/external/investigation
# root/opt/atokx3, root/etc/opt/atokx3, root/usr/lib/iiim/le/atokx3,
# update/opt/atokx3/lib/server, source/trunk が必要。
export IIIMF_SOURCE_DIR="$ATOK_EXTERNAL_DIR/source/trunk"
make probe
make check-probe
make worker
make check-ipc
```

Dockerの既存 `python:3.11-slim` イメージとホストの `/lib32`, `/usr/lib32` を使います。
network無効、製品mount読取専用、新規ユーザーデータの隔離環境です。
runtimeライブラリのコピー先は外部treeの `connector-runtime/`。
`ATOK_RUNTIME_DIR` で別の**リポジトリ外**ディレクトリを指定できます。
コンパイル結果のみ `build/`、再実行ログは `tools/probe/*.log` に出力し、Git対象外です。
`--store` の永続試験データは外部treeの `connector-stores/` に置きます。

`make check-ipc` は現在host UID=1000を要求し、private Unix socket用の一時
ディレクトリを `/tmp/opencode/` に作成します。実LE試験はfresh storeのコンテナのみ。
IPC仕様は `docs/ipc-v1.md`。`tools/ipc_client.py` は既に起動しているworkerのsocketへ
接続するGUIなしサンプルです。現在はworkerを実ホームの設定／辞書へ接続しないこと。

## 現状

分離前と同じ選択24例・AUX交渉14例・反復20回に加え、実LEの2入力sessionの
focus往復／状態保持／確定先を確認しています。単体試験は32bitとnative
ASan/UBSanで実施。IPC越しの選択・状態遷移は23/23（RESET API未実装の1例除外）、
学習込み反復20回と2sessionも成功。記録は `docs/verification.md` と
`docs/evidence/ipc-prototype/`。

BasicAux所有先はfocus切替時に明示的に再登録する方式です。完全なGUI互換、
候補属性、汎用reset、並行処理、長時間安定性は未完成。
入力中クラッシュの記録を調査し、Fcitx5本体のSIGSEGVと同時にDocker workerが終了する
事例を確認しました。UI flush中のXIM/InputContext経路まで特定しましたが、根本原因が
Fcitx5側かアドオンとの相互作用かは未確定です。終了処理の修正ではありません。

Fcitx5 5.1.19向けの64bit C++アドオンと非同期IPCを試作しました。Docker内で
loader、模擬context、実LEへの単一context接続を確認済みです。
基本変換は利用者がKate Waylandで確認済みです。候補一覧・クリック確定・ページ送りは
追加しDocker headlessで検証済みで、利用者から実GUI候補操作の成功報告もあります。
Backspace、矢印・ページキー・modifier、文節強調と伸縮、候補コメント・同音語用例も
機能順に追加し、隔離headlessで検証済みです。利用者は用例を含む追加機能一式が
実GUIで動作したと確認しています（入力アプリ／経路の全組合せを確認したものではありません）。
現行IPCはv3で、worker／アドオン／クライアントを同時再ビルドしてください。
複数context・汎用resetは未対応です。
inline preeditは標準動作です。LEのpreeditをFcitx client preeditへ表示します。
headless試験と実GUI表示を確認済みです。
idle時resetはSTATEでLEを確認し、未確定なら内部Escで取消し結果を検査して接続を維持します。
この追加処理は隔離headlessで検証済み。利用者はKate試験の続報で、focus離脱時の未確定消去と
復帰後の再入力・確定の成功を確認しています（全frontendの確認ではありません）。
処理待ちreset・取消し完了前の再入力／同じcontextへのfocus復帰にも対応を追加しました。
旧応答の配信を遮断し、取消し確認後に新入力を送ります。通常／ASan/UBSanとfresh store実LE
headlessはPASS。利用者はKateで今回の対応の成功を確認しました（全frontendの確認ではありません）。
単一context・inline preeditは維持します。

## 証跡と配布

`docs/evidence/REPORT.md` は時系列の調査記録です。旧workspace相対パスと
無効試験の記述もそのまま保存しています。対応関係は `docs/evidence/README.md`。
外部資産なしで読めますが、製品を含まないため実LE試験は単独で再現できません。

公開ライセンスはまだ指定していません。外部IIIMFソースを将来同梱する場合は、
そのライセンスと通知義務を別途確認してください。ATOK資産は今後も同梱しません。

### PropertyAux bridge（2026-10-14）

PropertyAux用AuxService、workerの動的GUI context割当て、GTK2実行shim／launcherと読み取り専用guardを統合しました。隔離ビルド・guard検査、通常／ASan試験はPASS。Xvfbで製品GUIの表示（720×534、IsViewable）と実LE返信DONE=0を確認済みです。2026-10-14、利用者がfresh trial `MCxOrDYz`のtrixie-diagnostic runtimeでホストXWayland上のPropertyAux表示（ログ：`ff200000/config03/style05/06/wininfoDONE0`）も手動確認し、worker更新漏れを以前の表示失敗の主因と判断しました。この成功窓のgeometryは未観測です。さらに利用者はXWayland上でメニュー表示2回、キャンセル後の再表示、2度目のキャンセル後の入力再開を確認しました（trial名・入力アプリは未報告）。native Waylandでの製品GUI表示、設定保存／変更、GUI後の確定文字列一致・STOP/DONE正常停止は未確認で、実ユーザーデータにも接続していません。詳細と制限は[PropertyAux runtime](docs/propertyaux-runtime.md)および[調査記録](docs/evidence/REPORT.md)を参照してください。

入力方式画面試験の既定stageは`build/input-method-only-ready-20261015-02/`です。明示opt-in trialでは入力方式だけを保存し、他項目は破棄します。起動scriptはstage manifestのSHA256を検証し、stage artifactを上書きしません。native GUIでの保存とGUI後のFcitx readback同期は未確認です。手順と未確認範囲は[PropertyAux runtime](docs/propertyaux-runtime.md)を参照してください。

2026-10-15更新: 最新sourceではprofile lookupを全角数字１文字０〜９および利用者承認済みのcanonical `辞書セット名称` keyに制限し、opaque構文を含むprofile全体にも4096 entry／128 section上限を適用します。辞書名称補完はGUI Getの実値が空／厳密な`""`の場合だけです。normal/ASan CTest、shim direct/routed fixture、fresh-store実LE kana Save/Finish/readback/restoreはPASSしています。既存stage `build/input-method-only-ready-20261015-02/` は入力方式のnamed modeだけを保存するopt-inで、他項目を破棄します。

2026-10-15 native Save update: separate opt-in `ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1` はfresh-store GUI roleからnative payloadを値解釈／縮約せず転送します。構造検証はIPC framing・UTF-16・既知の04/08/09/0a/0b command shapeに限定し、実LE replyとDONEを確認します。LE reply statusだけでは個別値や全項目の保存を保証しません。Finish後のFcitx mode readback以外に全項目readbackはしません。Docker headless実Fcitx Engine/AuxService＋実LEでnative operation 11 Save/no-op/Finish、mode同期、同一contextの「あ」→「ち」commitを確認しました（mock GUI protocol client、製品画面ではありません）。専用stage `build/native-save-ready-20261015-01/` と `tools/gui/start-native-save-screen-trial.sh` はmanifestを検証し、ホストFcitxが既に動作中なら拒否します。純正GUIでの保存・GUI後の入力動作は未確認です。実ホーム／既存ユーザーデータへは接続せず、従来mode-onlyおよびdefault閲覧policyは変更しません。詳細は `docs/propertyaux-runtime.md`、`docs/ipc-v1.md`、`docs/evidence/REPORT.md`。

利用者報告では辞書セットは10個で、標準辞書セット、人名変換辞書セット、郵便番号辞書セット、アクセサリ辞書セット、オプション辞書セット、一文字入力辞書セット、辞書セット7/8/9/0の順に表示され、正規Linuxインストールでは通常表示されます。connector隔離環境は純正バイナリを使っていても正規インストールのIIIMF環境そのものではありません。したがって正規環境でも非表示／製品不具合と断定せず、まずconnector初期化・接続差を疑います。profile補完は既存profile値を実LEの空値に限って使う限定source compatibilityであり、純正経路再現や表示名のhardcode/fake Getではありません。
