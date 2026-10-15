# 新環境・新セッションへの引き継ぎ

更新日: 2026-10-14。プロジェクト名: **ATOK X3 Fcitx Connector**。
最終対象はKubuntu / Fcitx5。まずこの文書、`README.md`、`docs/ipc-v1.md` を読むこと。

## 1. 最重要：移動するものとGitの状態

**IPC試作とこの引き継ぎ文書は、初期コミットに続く追加コミットへ収録。**
`2242ef8` は初期Cアダプターと調査証跡のみ。移動には追加分を含む最新HEADを使う。
`git log -1` と `git status --short` で収録内容・残る変更を確認する。
remote設定・pushは行っていないので、remoteからcloneしても未送信のローカル
コミットは取得できない。

移動には **リポジトリ全体＋`.git/`** をコピーするか、最新ローカルコミットを
Gitで転送する。追加の未コミット／未追跡ファイルがある場合は別途含める。

- 必須: `src/`, `tests/`, `tools/`, `docs/`, `Makefile`, `README.md`, `.gitignore`, `.git/`。
- 不要: `build/`, `__pycache__/`, `tools/probe/*.log`（再生成物）。
- `docs/evidence/` 内の保存ログは必要。**`*.log` を全体から一律除外しない。**
- 元の `investigation/` はリポジトリではない。外部資産と古い診断結果を含む。
- ATOKバイナリ・辞書・製品設定・ユーザーデータ・media/archive・同梱IIIMF
  ソース／ヘッダは、リポジトリへコピー／stage／commitしない。

現環境の場所（移動先ではパスを読み替える）:

```text
/home/khiyowa/ATOK for Linux X3/atok-x3-fcitx-connector/  ← ソース＋証跡＋Git
/home/khiyowa/ATOK for Linux X3/investigation/          ← 外部製品資産等
```

移動先でまず `git status --short` を見て、以下の存在を確認する:

```text
src/worker/main.c
src/ipc/wire.c
src/host/le_host.c
tests/ipc/check_worker.py
tests/ipc/check_selection.py
docs/ipc-v1.md
docs/evidence/ipc-prototype/
docs/HANDOFF.md
```

証跡REPORT中の未コミット状態は文書整備時点の履歴であり、その後ユーザーの
依頼で追加コミットすることになった。実際のHEADとstatusを正とし、無関係な
変更をreset／削除しない。

## 2. 現在地

最新の利用者確認（2026-10-15）: ユーザー辞書名の接続修正後、純正設定画面の警告が
消えたとの報告。学習は以前から動作しているようで、今回の変更でも特に問題は見られない
とのこと。trial path・入力アプリ・再表示や再起動の個別結果・ログは未採取。
警告解消を利用者確認済みとし、厳密な学習保持の根拠は下記Docker試験と区別する。
実home・既存辞書の永続接続や全GUI操作の保証には拡大しない。

2026-10-15 利用者続報: 純正設定画面で入力方式を切り替えて保存できたとのこと。
trial名・入力アプリ・保存後の再起動保持は未採取。同画面に
OKで閉じる際「ユーザー辞書が設定されていません この辞書セットは学習しません
よろしいですか?」という趣旨の警告が出るとのこと（文言は利用者の記憶に基づく）。
対象は明示的な単語登録ではなく学習。利用者は変換後に学習しているようだと観察しており、
設定画面だけがworkerの学習先を認識していない可能性を調査する。既存ユーザーデータには
接続せず、fresh storeで同一セッション内の候補順変化とworker再open後の保存学習を分けて
検証する。以下の「純正GUI保存未確認」は、この利用者報告以前の検証範囲を示す。

学習調査続報: `tests/probe/check_learning_reopen.py`と
`tools/probe/run_learning_reopen.py`で、単一fresh tmpfs内の別probeプロセスへの
再open後も「幹事」の先頭候補化が保持されることをDockerで確認。CloseDesktop/CloseIF後の
quick exitであり、ELF destructorを含む通常終了や実worker/GUI経路の保証ではない。
初回ENOENTだった`atok20u1.dic`は後続および再openでopen成功。純正画面の警告原因・
画面保存後の学習先整合性は引き続き解析中。証跡とhashは`docs/evidence/REPORT.md`末尾。

disassembler解析続報: 純正画面にはユーザー辞書名NULL/空で警告する経路があり、既存fresh
Get fixtureの`ユーザー辞書=1,`（番号あり・名前空）、`学習=する`と一致する。
GUI向け辞書名不足とLE実学習の食い違いが有力。空名時の純正Saveは当該keyをskipする
分岐を持つ。ただし利用者の今回のGet/Save payloadやGUI保存前後の学習保持は未採取。
警告解消修正・辞書名補完拡大は未実施。解析メモはrepo外
`/tmp/opencode/paux-userdic-warn-20261015/FINDINGS.md`、詳細はREPORT末尾。

接続修正の続報: 同一workerでFOCUS・学習前後も全10セットのGetは`1,`のままだが、fresh
profileにはセット別の正規basenameが存在。GUI known-shape/fresh attestation限定で、実値が
厳密な`1,`の場合だけ安全なprofile値を補うhelperとworker処理を追加。一般lookup・通常role・
Save処理は不変。unit通常/profile ASanと実LE dicset/native Save/userdic Save後学習回帰PASS。
全make testは後の再実行でkana baseline ASan起動失敗があり安定PASSとはしていない。
新stage `build/userdic-gui-ready-20261015-01/`は5 artifact manifest検証済みだが、現時点では
disassemblerによるGUIの解釈・Save整合確認待ちで使用保留。純正GUI警告解消は未確認。
実行証跡・制限・hashはREPORT末尾およびrepo外
`/tmp/opencode/userdic-gui-prep-evidence-20261015/RUNS.md`。

最終照合: disassemblerが純正Get固定format`1,%s`とGUIのbasename decode/Saveを確認し、
profile補完の形式整合を裏付けた。全10セットのexact GUI値Save→Finish→再Get一致、通常role
不変、標準セットinput context再作成後の学習保持がPASS。Docker repository auditもPASS。
新旧stageのmanifest再照合済み。新stageの解析待ち保留を解除し、fresh-store限定の利用者
手動GUI確認候補とした（実GUI警告解消は未確認）。起動は既存native-save launcherへ
`ATOK_NATIVE_SAVE_STAGE="$PWD/build/userdic-gui-ready-20261015-01"`を指定。default stageは不変。
具体手順・制限・停止/戻し方は`docs/propertyaux-runtime.md`末尾。全セットの実変換学習先を
確認したわけではなく、通常終了全体・実ユーザーデータ永続接続も未保証。

最新追記（2026-10-14）: PropertyAux用AuxService、GUIローカルsession 1/2の動的worker
context割当て、GTK2 shim／launcherと読み取り専用guardを統合。コンテナbuild・guard検査、
通常／ASan試験PASS。Xvfbでは製品GUIの表示（720×534、IsViewable）と実LE返信DONE=0を確認。
さらに利用者がfresh trial `MCxOrDYz`のtrixie-diagnostic runtimeでホストXWayland上の
PropertyAux表示を手動確認（ログ：`ff200000/config03/style05/06/wininfoDONE0`）。更新workerで
表示とDONE=0を確認できたことから、以前の表示失敗の主因はworker更新漏れと判断。今回の
成功窓のgeometryは未観測。GUI後の入力確定・STOP/DONE正常停止、native Wayland製品GUI、
設定保存／変更は未確認で、ユーザーデータにも未接続。手順・制限は
[`docs/propertyaux-runtime.md`](propertyaux-runtime.md)。

2026-10-15: 利用者承認済みのsource-compatibilityとして、GUI roleのknown-shape辞書セットGetに限り、実LEの空値または厳密な`""`に対し安全に読んだfresh profile値を補完する。通常role・他key・保存許可は変更しない。`build/dicset-compat-ready-20261015-01/` は最新sourceのaddon/worker/PropertyAux一式、SHA256 manifestを備え、normalおよびASan CTest 7/7と実LE headless回帰がPASS。source-only GUI role profile compatibilityであり、native GUIでの設定保存や、ATOK保存後のFcitx実LE readbackによるmode同期は未確認。製品binaryは変更していない。詳細・手動手順は[`docs/propertyaux-runtime.md`](propertyaux-runtime.md)。

2026-10-15 native PropertyAux save opt-in: 別wire operation 11を追加し、fresh tmpfs GUI role・空preedit・worker直列dispatchを維持したまま04/08/09/0a/0bの構造検証済みraw payloadをLEへ転送する。value semantics、baseline/enum/filter/縮約、mode以外のreadbackは要求しない。実LE ACK/DONEは観測するが全保存内容を保証しない。Docker normal/ASan CTest 9/9、PropertyAux shim tests、native worker build、fresh tmpfs実LEの04 bulk Save/Finish・opaque key readbackと権限gate、headless real Engine/AuxService operation 11 Save/no-op/Finish→mode同期→同じinput contextの「あ」→「ち」実commitはPASS。stage `build/native-save-ready-20261015-01/` は新規CMake configureとworker/PropertyAux buildから作成し、5 artifact `SHA256SUMS` を照合済み。GUI peerはmock protocol clientで、純正GUIの操作・保存結果・GUI後入力は未確認。`tools/gui/start-native-save-screen-trial.sh`のみ明示opt-inで、旧mode-only/default read-only起動は維持。実home・既存userdata・原製品mountへ書き込まない。詳細は`docs/ipc-v1.md`, `docs/propertyaux-runtime.md`, `docs/evidence/REPORT.md`。

利用者報告: 辞書セットは10個で、表示順は標準辞書セット／人名変換辞書セット／郵便番号辞書セット／アクセサリ辞書セット／オプション辞書セット／一文字入力辞書セット／辞書セット7／8／9／0。正規Linuxインストールでは通常表示されるとのこと。connector隔離環境は純正バイナリを用いても正規インストールのIIIMF環境そのものではないため、正規環境でも表示されない・製品不具合と結論せずconnectorの初期化／接続差をまず疑う。今回の補完は既存profileから値を読む限定互換で、純正経路の再現ではない。固定表示名やsynthetic Get値を追加しない。

続報: 利用者がXWayland上で入力後にPropertyAuxを表示し、キャンセルボタンで閉じて再表示する
操作を2回行い、2度目のキャンセル後に入力を再開できることを確認。trial名・入力アプリは未報告。
GUI後の確定文字列一致、STOP/DONE正常停止、native Wayland製品GUI、設定保存／変更は引き続き未確認。

最新（reset競合対応）: 下記idle限定の実装を拡張。処理待ちresetも先行要求をDONEまで読み切り、
内部FOCUS=1→STATE→必要ならEscで取消し確認。旧世代COMMIT/FORWARD/SNAPSHOTとlocal keyを配信しない。
同じcontextへの即時activateは停止せず、取消し中の新キーは最大256件保持し、確認後に直列送信する。
再reset／focus離脱／context破棄はその時点までの待機入力を破棄。通信失敗や取消し異常は停止・再送なし。
通常／ASan/UBSan模擬9競合ケース、実LE headless6ケース、CLI／従来実LE回帰PASS。
利用者はQt6 Kateで今回の対応の成功を確認。個別case内訳とログは未採取で、全frontendの保証ではない。
証跡 `docs/evidence/reset-race-2026-10-05/`。
単一context・inline preeditを標準とする。reset以前の遅延確定は破棄し、LE学習の巻き戻しはしない。

最新reset更新: idle時はSTATE検査し、空なら維持、未確定なら内部Escを1回送り、
COMMIT/FORWARD無し・空snapshot・成功DONEを確認して維持する。重複resetは集約。
focus離脱時FOCUS=0は取消し完了後へ延期する。処理待ちreset／完了前の入力・focus復帰は停止。
通常／ASan/UBSan、fresh store実LE＋headlessで取消し・focus復帰・再入力確定までPASS。
空resetは利用者GUI確認済み。未確定focus離脱時の消去と復帰後の再入力・確定も利用者が確認。
ケース内訳／全frontend／即時復帰は未確認。過去の停止記述は当時の状況。
証跡 `docs/evidence/reset-cancel-2026-10-05/`、手順 `docs/inline-lifecycle-investigation.md`。

最新追記（2026-10-05）: 以下の最小試作記述は当初時点のもの。
候補一覧・クリック・ページ操作は追加済みで、利用者の実GUI成功報告もある。
Backspace→矢印／ページ／modifier→文節強調・伸縮→候補コメント・同音語用例を追加。
追加分はfresh store実LE headless／模擬suiteで確認済み。利用者が用例を含む追加機能一式の
実GUI動作を確認した（アプリ名・Wayland/XWayland/toolkit経路の詳細は未採取）。
同音語用例は`taishou`の候補でEnd表示／Shift+End非表示を実証した。
現wireはv3（preedit decorationと候補コメント追加）。worker／addon／Python clientを
同時再ビルドし、新規trialを使う。詳細は `docs/fcitx5-prototype.md` と `docs/gui-trial.md`。
inline preeditは標準動作。通常／ASan headlessで表示状態とcaret／feedback、
deactivate時の表示消去・合成commitなしを確認。利用者がQt6 Kateで実GUI表示を確認。
focusを外すとfrontend reset未対応でworkerが終了し、trial supervisorがFcitxへSIGTERMする挙動も
ログで確認（Fcitx SIGSEGVではない）。reset／取消しの安全な意味付けは未解決。単一context制限は維持。
2026-10-05にユーザー再開指示で入力中クラッシュを調査。ホストFcitx5 5.1.19の
SIGSEGV coreを2件確認し、XIM/InputContextのUI flush経路まで追跡したが、根本原因は未確定。
Docker worker終了はFcitx crashと同秒で、trial controllerが片側終了時に他方を止める。
詳細は `docs/evidence/fcitx5-crash-2026-10-05/README.md` とREPORT追記。

```text
Fcitx5 64bit C++ addon（単一contextのheadless試作済み、実GUIは未検証）
             │
Unix domain socket IPC v1（GUIなし試作済み）
             │
32bit C worker（独立実行形式、試作済み）
             │ 公開LE/IML ABI＋ATOK固有AUX payload
外部のATOK X3 LE / up2 core・de / 辞書
```

workerは診断用interpositionやATOK内部関数の直呼びを含まない。IIIMFの参照IML
実装とABIヘッダは外部treeに依存する。製品コードを置き換えたわけではない。
`RTLD_LAZY`を使用する。`RTLD_NOW`には未解決シンボル問題があり、変更しない。

今動くのは**fresh storeの隔離コンテナでのCLI入力とFcitx5 API経由のheadless入力**。
ホストFcitx5への登録、Kubuntuの実GUI入力、実ホームの設定／ユーザー辞書への接続、
自動起動、インストール、パッケージングは未実装。

2026-10-05の追加: 既存Docker回帰分を `4a1f523` にコミット後、
`src/fcitx5/`、CMake、Ubuntu 26.04 / Fcitx5 5.1.19のDockerビルドを追加した。
nonblocking IPC、限定キー変換、panel preedit、LE commit、未消費キー返却、
障害時の無効化とheartbeatを試作。候補UI・複数context・汎用resetは未対応。
詳細・再現手順・制限は **`docs/fcitx5-prototype.md`**。
ホストにはFcitx5未導入（APT候補5.1.19-1）で、エージェントのsessionはTTY。
その後、利用者がFcitx5とQt/GTK frontendを導入し、KDE Wayland上の稼働を確認した。
GUI試験の手動手順は `docs/gui-trial.md`。通常configを変更せず専用profileを使用し、
`tools/gui/worker.sh` でsingle-useのfresh store workerを起動する。実GUI入力は未検証。

### 検証済み

- adapterとframing単体: 32bit、およびnative ASan/UBSanでPASS。
  sanitizerは製品コードやworker全体を検査したものではない。
- IPC越しの選択／状態遷移: **23/23**。
  probeのRESET no-op試験1例は除外（IPCにはRESETがない）。
- 学習で候補順が変わる同一session反復: **20/20** current候補とcommit一致。
- 実LEの2session: Aの「幹事」、Bの「箸」を未確定保持してfocus往復、確定先も一致。
- 非表示cacheの操作拒否、Esc取消し／Enter forwarding、session再作成、16session上限。
- 不正frame5種類: 切断・worker exit=10。
- 既存probe: 選択24/24、AUX交渉14/14、反復20/20、2session試験も成功。

証跡: `docs/verification.md`, `docs/evidence/ipc-prototype/` とSHA256一覧。
旧176ログは `docs/evidence/logs/`。調査の詳細は `docs/evidence/REPORT.md`。
REPORTは時系列で、初期Darwinの記述・否定結果・無効試験も残してある。
旧workspace相対パスが載っていても、その資産をGitに収録したという意味ではない。

## 3. GUI / Wayland / Fcitx5が必要な範囲

| 作業 | GUI | Fcitx5 | Wayland |
|---|---|---|---|
| worker／framing／IPC／キー変換の単体検証 | 不要 | 不要 | 不要 |
| C++ addonのビルド／API確認 | 不要 | 開発ヘッダ・ライブラリが必要 | 不要 |
| 候補UI・preedit・commit・focusをアプリで確認 | 必要 | 稼働中の本体・frontendが必要 | X11でも初期検証可 |
| KWin/Wayland・nativeアプリ・XWaylandの実入力 | 必要 | 必要 | 必要 |

**Waylandがないから開発が止まるわけではない。** ただし最終対象での実入力は
実際のKubuntuセッションで確認する。Fcitx5はnative Wayland、XWayland、toolkit
frontendで経路が異なるため、1つのアプリの成功を全経路の成功としない。

移動先ではOS、CPU arch、session種別、Qt、Fcitx5の版・開発パッケージを記録。
`XDG_SESSION_TYPE`, `WAYLAND_DISPLAY`, `DISPLAY` は参考になるが、稼働中の入力経路も
確認する。必要なパッケージはそのKubuntu版で確認して導入する。
候補はGCC multilib、make、Python3、Docker、およびFcitx5のcore/config/utils開発
パッケージ、CMake、C++ compiler。CMakeのaddon targetは追加済み（DockerではC++20）。
未確認の環境変数設定やKWin入力メソッド設定を一律に上書きせず、既存設定を記録する。

## 4. 外部資産と初回再現

利用者が別途持ち込む外部tree（**リポジトリ外**）:

```text
external-investigation/
  root/usr/lib/iiim/le/atokx3/atokx3.so
  root/opt/atokx3/                  # base server librariesと必要な辞書等
  root/etc/opt/atokx3/              # 製品設定
  update/opt/atokx3/lib/server/     # up2 core/de
  source/trunk/include/            # IIIMF ABI headers
  source/trunk/iiimsf/lib/iml/      # 参照IML実装
```

製品を利用者が別途用意する前提。元バイナリを上書きしない。
up2のcore/deだけを外部runtimeコピーへoverlayする既存方式を維持する。
`connector-runtime/` は再生成可能。実ユーザーデータや過去のnamed storeを
初回試験へ持ち込まず、fresh storeを使う。保存時／配布時の権利確認は別途必要。

リポジトリrootで:

```sh
export ATOK_EXTERNAL_DIR=/absolute/external-investigation
export IIIMF_SOURCE_DIR="$ATOK_EXTERNAL_DIR/source/trunk"

make test
make probe
make worker
make check-ipc
make check-probe
python3 tools/audit_repository.py --working-tree
```

順序に注意: **`make worker`だけではruntimeを準備しない**。
`make probe`が準備する。probe自体を作らないなら先に
`python3 tools/probe/prepare_runtime.py` を実行してからworkerをビルドする。

現在の試験環境依存:

- Linux x86_64 + `gcc -m32`が使えるmultilib。ARMへそのまま移せない。
- ホストの `/lib32`, `/usr/lib32`, `/lib32/ld-linux.so.2`。
- Dockerアクセスと**既存** `python:3.11-slim` イメージ。
  runnerは `--pull=never`、依存物の自動取得なし。移動先で別途準備する。
- IPC runnerは**host UID=1000**を要求し、workerも1000。異なるUIDなら、
  runner・passwd fixture・tmpfs所有者を整合させる変更が必要。
  socket権限／peer UID検査を緩める回避はしない。
- `/tmp/opencode/` にprivate socket用一時directoryを作る。
- runnerはnetwork無効・製品mount読取専用・ユーザーデータtmpfs。
  外部runtimeの準備先は `connector-runtime/`、`ATOK_RUNTIME_DIR`で変更可能。

失敗したら先に環境差を確認。生成logは `build/ipc/` と `tools/probe/*.log`。
保存証跡を上書きしない。ビルド結果は移動先で再生成する。

## 5. 再調査せず引き継ぐべき判断

- LEホストは32bit C、Fcitx5 addonは64bit C++、IPCでプロセス分離。
- commitは**実LEのIMM_COMMITだけ**。候補cacheから文字を作って確定しない。
- focus・候補visibility・cache・ordinal・preeditをsessionごとに分離。
  page取得だけでは候補UIは開かない。非表示／範囲外選択を拒否。
- BasicAux最小identityでtested lookupは動く。focus切替で所有先を明示的に再登録。
  別AUX所有sessionからの汎用routingや並行dispatchを確認した結果ではない。
- ResetSCはこのLEではno-op。NULLを取消し成功と解釈せず、hideも取消しではない。
  frontend resetの意味は別途設計する。
- 学習で候補順は即変化。反復試験では現在の候補とcommitを比較。
- IIIMF keyCodeとX11 keysymを混同しない。
  Upは `(keyCode=0x26, keyChar=0xff52)`、英字はuppercase code/lowercase char。
- wireの文字列／caretはUTF16単位。Fcitx5のUTF8やcursor APIへ明示的に変換。
- callback operandは借用値。IPCへはcopyし、pointer／ABI structを送らない。
- `--lookup-bridge`／`--select-ex`は否定的診断実験。修正として採用しない。
- 明示的lifecycle＋`_Exit`は試験上の終了回避であり、修正ではない。
  入力中crashは2026-10-05に調査再開。ホストFcitx5のSIGSEGVを2件確認したが、
  addonの関与／根本原因は未確定。Ubuntuのcrashを根拠なくIIIMF／ATOKのせいにしない。

## 6. 接続計画と次の作業

以下の1〜4は当初の計画。2026-10-05に移動先CLI回帰、対象API／Docker環境、
最小C++ addon＋非同期IPC＋単一contextのheadless実LE接続まで実装・検証した。
現wireの10秒timeoutには2秒間隔のidle STATEで対応し、worker自体は変更していない。
次は候補UI／複数contextを追加するか、利用者の承認後に実GUIの初期試験へ進む。
汎用resetは未対応で、frontend reset要求時は試作接続を停止する。

1. 上の環境確認とCLI回帰を移動先で実行。失敗したらaddonへ進む前に切り分ける。
2. Fcitx5 API／実session設定を確認し、user/config mappingとキー変換を設計。
   workerは今は固定user `probe`・試験desktopで、local_fopはsandboxではない。
   当初はfresh store／隔離workerのままaddon試作をつなぐ。
3. 小さなC++ addon＋IPC clientを作る。入力context→session ID、focus、キー、候補選択、
   preedit、commit、未消費キーを対応させる。
4. 現wireは同期・1接続・最大16session、各I/O timeout=10秒。
   Fcitx5のUI/event loopをsocket待ちで止めない設計が必要。
   FORWARDで元キーを二重送信しない。worker障害時は状態を無効化し、DONE不明の
   transactionを自動replayしない（重複commit防止）。再接続／supervisionは未実装。
5. Kubuntuでtoolkitのnative WaylandアプリとXWaylandアプリを分けて試験。
   候補クリック、数字／矢印／ページ操作、Esc、Enter、アプリfocus往復、2contextを確認。
   既存Fcitx5設定や他IMEを壊さず、製品／ユーザーデータの安全境界を維持する。

未完成: conversion status export、候補コメント／属性／feedback、その他AUX、
汎用reset、全modifier／キー、長時間安定性、学習保存中断の耐久性、通常GUIの全互換。
公開ライセンスもまだ未指定。外部IIIMFコードを将来vendorするなら別途ライセンス確認。

## 7. 新セッションに貼る開始文

```text
ATOK X3 Fcitx Connectorの続きをお願いします。
まず docs/HANDOFF.md, README.md, docs/ipc-v1.md を読み、git statusを確認してください。
32bit C workerとUnix socket IPCは試作・回帰済み、64bit Fcitx5 addonも最小試作済みです。
docs/fcitx5-prototype.mdを読み、headless検証と実GUI未検証を区別して続きを進めてください。
製品バイナリ・辞書・ユーザーデータ・同梱ソースはリポジトリへ入れないでください。
終了・入力中crashは証跡を調査済みだが根本原因未確定。実ユーザーデータへの接続はまだ行わず、
fresh storeの隔離検証から始めてください。調査成果は docs/evidence/REPORT.md へ追記。
```
