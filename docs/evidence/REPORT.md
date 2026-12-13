# ATOK X3 の現代 IM framework 接続可能性：予備調査

## 2026-11-18 desktop runner P1 hardening・更新後worker-only Docker確認

- runnerのFcitx環境をallowlistで組み立て、継承環境の`LD_*`、Qt/Python plugin、save/diagnostic、PropertyAux／DicUT変数を落とす。共有`DISPLAY`／session bus addressと検査済みXAUTHORITYのみ明示的に渡し、`WAYLAND_DISPLAY`は渡さない。従ってnative Wayland成功とは扱わず、DISPLAY経路もXWayland実入力の検証を意味しない。
- readinessは単なるログ／socket判定から、同UIDの唯一の`fcitx5` PID、`org.fcitx.Fcitx5` owner PID、`/proc/<pid>/maps`上のprivate addon pathとsnapshot SHA-256の一致へ変更。これはaddon loadまでの確認に限定し、active IM selection、LE初期化、request handlingは実要求前に断定しない。
- controllerとinner workerに同一nonce由来の別々の完全名を付与。cleanupはFcitxを先に停止後、両containerを個別にexact-name stopし、Docker一覧から消えたことを確認する。停止・状態照会が確実でない場合は非成功終了と残留報告、広域`docker rm`／pruneは不使用。SIGINT後の二度目のSIGINTはcleanup完了まで無視する。
- fake tests: `test_gui_desktop_private_trial.py` 8/8、`test_gui_private_trial.py` 3/3 PASS。worker/controller各停止失敗、状態照会失敗、二度目SIGINT、allowlist、bus/PID/path/hash不一致、Fcitx先行のcleanup順を含む。shell構文検査と`git diff --check`もPASS。
- cleanup順変更後にworker-only Docker runを再実施（`2026-11-18T17:43:53Z`、ホスト時計）。GUI／試験Fcitxは起動していない。controller名`atok-gui-controller-80ccb6426373f6b6`、inner worker名`atok-gui-worker-80ccb6426373f6b6`。コンテナ内worker SHA-256 `ce6e97a256cf405ddd265ddb271e342b1555237cb5c5be91da54017a65672b11`。UID/GID 1000:1000、network `none`、read-only rootfs、cap-drop `ALL`、`/worker` bind RO、host socket `1000:1000:0700`を確認。controllerを先にstopし、続けてworkerのexact nameを照会、両名の不在を確認した。記録 `/tmp/opencode/atok-gui-worker-check-80ccb6426373f6b6/controller.log`。
- 通常Fcitx PID 1973は稼働中だったが触れていない。GUI runnerも未実行。実GUI/native Wayland/XWayland、active IM、実LE初期化・変換は未確認。通常デスクトップrunnerはsession bus/displayを共有しsandboxではないため、残余リスクを解消・安全性を完全証明したという結果ではない。

## 2026-11-18 最終監査指摘への追補・証拠範囲の訂正

- `tools/gui/worker.sh`は`ATOK_DOCKER_BIN`（未指定なら`docker`）を`command -v`でPATH解決し、その実行可能性を確認してから使う。PropertyAux plan試験のworker fixtureを専用`/tmp/opencode/atok-gui-*` session、mode 0700の`ipc`、worker binary fixtureへ更新した。session検査を緩めず、`tests/unit/test_propertyaux_plan.py`は11/11 PASS。
- cleanup競合試験を固定sleep頼みから、ready出力とbus-owner check markerの同期へ変更。試験終了時はSIGINTを送り、cleanupを待ってから必要時のみ強制終了する。unittest streamも閉じる。Makefileに`test-gui-private-trial`を登録し、標準`test`からpropertyaux plan、disabled launcher、desktop fake試験を実行する。
- Docker `atok-x3-test:bookworm`内（UID/GID 1000、network none、read-only rootfs、cap-drop ALL）で`make test-gui-private-trial`を5回連続実行。各周回 propertyaux 11/11、disabled launcher 3/3、desktop fake 8/8 PASS。runner fakeのため空addon-directory tmpfsと通常ファイルのDocker socket stat代替を使用し、実Docker daemon、実Fcitx、GUIには接続していない。5回の成功はraceの不在を完全証明するものではない。
- 先行nonce `447bff3000ee2fbe` runの証拠範囲を訂正する。そこでのcleanupはinner workerを先にstopし、controller logにworker exit 143と例外が出た。SHA-256・UID/GID・container policy等の観測値は保持するが、正常なcontroller shutdownやrunner cleanup成功の証明には数えない。
- 後続nonce `80ccb6426373f6b6`のworker-only runはcontrollerを先にstopし、続けてinner worker名を照会して両containerの不在を確認。helper経由で起動、worker SHA-256、UID/GID、network/rootfs/capability、read-only mount、socket属性を確認した。これは`worker.sh`／`worker.py`単独経路の検証であり、desktop runner全体のcleanup統合、実Fcitx、GUI入力の証明ではない。既存Fcitx PID 1973は両runを通じて操作していない。
- `WAYLAND_DISPLAY`はFcitx allowlistに含めない。shell起動Fcitxをnative Wayland成功とは扱わず、DISPLAYを使うX11/XWayland側を意図した経路とするが、XWayland自体も実入力未確認である。session bus/display共有と非sandboxの残余リスクは解消していない。

## 2026-11-18 追加独立監査指摘・activation監視・決定的failure試験

- session busにFcitx activation serviceがある場合、runnerの確認後に別クライアントの要求で通常Fcitxが起動する可能性を明記した。service activation抑止や設定変更は行わない。runnerは開始前、worker startup、Fcitx readiness、実行中、cleanupで同UID `fcitx5` process一覧と`org.fcitx.Fcitx5` owner PIDを監視し、不一致時は非成功終了する。停止対象は起動した試験PIDだけで、予期しないprocess／ownerは停止せず残留報告とする。check/activation間の競合とrunner終了後は防止・監視しない。
- 新規fake testは、workerがready socketを作らないfailure、ready直後のworker exit、Fcitx即時exit、SIGTERM cleanupを同期markerで確認。さらに実行中にunexpected processまたは別bus owner PIDが現れるcaseでfail closedと外部markerが残ること（停止しないこと）を確認した。誤session parent/name、IPC symlink／mode、controller/worker container name形式・nonce不一致も追加した。
- `worker.sh`のsession名を`/tmp/opencode/atok-gui-`＋8桁英数字へ厳密化し、`worker.py`にも同じ条件を適用。IPC安全確認は維持し、controller／worker名のsuffix一致を追加。Docker CLIは`ATOK_DOCKER_BIN`または`docker`を`command -v`で解決する。PropertyAux planのfake `stat`はsocket group queryだけを模擬し、session owner/mode queryは実`stat`へ委譲。固定snapshot不在でfake suiteがskipしないよう独立fake artifactを使用する。
- Docker `atok-x3-test:bookworm`（UID/GID 1000、network none、read-only rootfs、cap-drop ALL）内で`make test-gui-private-trial`を5回連続実行し、各回propertyaux **12/12**、disabled launcher **3/3**、desktop runner **14/14 PASS**。repoはread-only、test専用`/tmp/opencode`、空addon-directory tmpfs、通常ファイルのDocker socket stat代替を使用。fake Docker commandだけを実行し、daemon、Fcitx、GUIには接続していない。UID/GID 1000以外ではworker前提によりdesktop suiteがskipする。
- fake hash fixtureは固定digestを返す独立試験用で、製品snapshotの真正性を証明しない。反復成功もraceの不存在を完全証明しない。実GUI、native Wayland／XWayland、実LE、D-Bus activationそのものは未試験。activation後のprocess/owner検出と非停止をfakeで確認した範囲に限る。

## 2026-11-18 session形式厳密化後のworker-only Docker再確認

- `worker.sh`／`worker.py`のsession名を`atok-gui-`＋8桁英数字へ厳密化した後、worker-only Docker起動を再確認（ホスト時計 `2026-11-18T19:00:04Z`）。session `/tmp/opencode/atok-gui-37c4f440`、controller `atok-gui-controller-37c4f44092c6cb0e`、inner worker `atok-gui-worker-37c4f44092c6cb0e`。
- inner worker hash `ce6e97a256cf405ddd265ddb271e342b1555237cb5c5be91da54017a65672b11`、UID/GID 1000:1000、network none、read-only rootfs、cap-drop ALL、`/worker` snapshot bind RO、socket UID/GID/mode `1000:1000:0700`を確認。controllerを先にstopしworker.pyのgraceful cleanup完了後、両exact-name container不在を照会した。ログ `/tmp/opencode/atok-gui-37c4f440/controller.log`。
- これは最新のsession検査を通したworker-only起動証拠。実Fcitx、session bus、GUIには接続していない。desktop runner全体、D-Bus activation競合、実LE入力や実GUI成功の証明ではない。既存Fcitx PID 1973は停止・操作していない。

## 2026-11-17 host span-link 試作 round 1–4 追補

- host限定の `host_span_link_search()`／`host_span_link_restore_root()` とfake LE fixtureを整備。searchはcapture済みprovider pathとhref anchorを要求し、前後のheading/body/revision/provider/input/action状態を検査する。restoreはcaptured pathへ戻し、失敗後の再試行を抑止する。APIはproduction workerから未接続であり、worker dispatch/call siteは追加していない。
- round 2独立再監査でCMakeの `test_host_republish_probe` に不足していた `src/worker` include／`span_link_anchor.c` 依存と、capture寿命内sequenceの記憶不足を発見。CMake依存を補い、high-water markによる単調増加・重複拒否、wire signed-int境界、失敗後のsequence消費を実装・fixture化した。呼出前入力drift、searchの事前／事後条件、restore sticky output／select actionも回帰fixtureとmutation probeで確認した。
- round 3でsearch seqの上限を `INT_MAX-2` 以下へ制限し、successful search後もrestore可能なsequenceを残す。restoreは `INT_MAX-1` を許可し、prepareのsequence `INT_MAX` まで検証する。sessionのoutput-sequence overflowはcaptureをclearして `OUTPUT_SEEN` を返す。呼出側sticky `output_seen` はcaptureを残す仕様を維持し、callerのabort責務をheaderに記載した。
- round 4では `restore(INT_MAX)` の拒否fixtureが欠けていたため、同一captureで `restore(INT_MAX)` がERROR／イベント0／capture active、その後 `restore(INT_MAX-1)` とprepare `INT_MAX` が成功する検査を追加。Docker32 ASan/UBSanでfixtureを実行し、`restore_reserve_0`（INT_MAXを許可）と `restore_reserve_2`（INT_MAX-1を拒否）の両mutationを検出した。
- 検証範囲: Docker32 plain／ASan・UBSan・LSan fixture、readonly FOP runner、CMakeフルビルド、関連CTestを実施。round 2の全CTestは335件中259 PASS・76 FAIL。失敗はFcitx/detail helper応答期限切れ・worker disconnect・hang等を含むが、全件の環境起因性を個別に確定できていないため「未分類の失敗」として扱い、全CTest成功とはしない。後続round 3／4のフルCTestは未実行で、独立reportにある一部の環境失敗も本変更のPASS/FAILに数えない。
- **未対応・未検証**: B1 provenance-B（q26 provider回転後にprefixが消えた形）のcapture条件は緩和していない。production caller／quarantineのend-to-endは未実装。実LE、fresh storeでの本API実行、実GUI／Fcitx5／Waylandは未検証。Docker fake LE成功を実LE・実GUI成功とは扱わない。
- 独立監査報告とログ: `/tmp/opencode/audit-span-link-20261117-01/`〜`-04/`。この追補は既存証跡を保持するための追記であり、commitしていない。

## 2026-11-17 schema 2 資源・音声の独立最終レビュー追記

- 独立レビュー `/tmp/opencode/atok-q26-rereview-20261117-02/REPORT.md` は、レビュー対象の開始・終了時点のsnapshot一致を確認。実画像とSOUNDが同一keyの場合、通常取得とLIMIT再分割で画像を保持し、114 payloadがバイト単位で一致すること、およびrenderer単体がtransaction音声合計8 MiB超を拒否することを再確認した。
- 最新worker fixtureは36 modeを64-bit plain、32-bit plain、64-bit ASan/UBSan、32-bit ASan/UBSanの各構成で実行し、それぞれ36/36 PASS。FE protocol 18ケースはplain/ASan+UBSanで成功し、worker dispatch生成114をFE decoderで復号するcross-decodeも成功。新規登録CTestは38/38 PASS。既存の関連transaction/resource/audio試験もPASS。
- **この最新結果と過去の検証記録を区別すること**: 直前の記録にある33 mode plain/ASanおよびschema2 transaction/host/audio CTest 94/94は、その時点での実行結果として維持する。今回の独立レビュー時点では36 mode／関連CTest 38/38へ更新されており、異なるfixture・登録時点の数値である。
- 独立レビューのフルCTestは、同報告記載のDocker環境（`atok-x3-fcitx5:resolute` / `atok-x3-fcitx5-m32:resolute`、network無効、UID 1000、repoとIIIMF trunkはread-only mount）で349件中72件が環境依存で失敗。`detail_*` 58件と`window_*` 14件はinstalled detail viewer unavailable/unsafeによるabortであり、変更対象を含む関連97件はPASS。これは独立報告の実行条件下の結果で、全CTestが無条件にPASSしたという意味ではない。
- 実LE、実Fcitx5、native Wayland、XWaylandおよび実GUIでの入力・表示・音声再生は未検証。今回の成功はcontainer内のunit／dispatch／FE decoder等の検証結果である。

## 2026-11-17 schema 2 資源・音声仕様の再確認

- schema 2 transactionではAUX発行64回を全entry・画像・音声間で共有し、各entryの資源blob上限は96 KiB。各AUX要求にはtype 4 BASE key 0を含める。音声は1件4 MiB以下、transaction合計8 MiB以下とし、全114のrender検証後に111を送信、すべて成功した場合だけ114を送る。途中失敗時は114を送らず、DONE(error)等で部分assemblyを破棄する。
- 未対応形式、空データ、本文との不一致等は該当entryで省略・`PARTIAL`扱い。`span-only:N`は応答内表示用であり、q19辞典リンク／検索sourceの認可には使わない。production request/表示経路はschema 1のままで、実LE・実GUI入力は未検証。
- schema 2 transaction/host/audio CTestは94/94 PASS。IMG/SOUND同一keyの実画像（通常・LIMIT分割）、renderer/sendの8 MiB超過を含む直近対象CTestは5/5 PASS。追加fixtureのplain/ASan各33モードもPASS。
- 直近の32-bit readonly FOP全体は親実行でexit 0。UID 1000（passwd/group entryあり）、IIIMF source read-only、network none、writable/exec `/tmp` の条件でplainおよび各ASan loopを実施。host probeは`ASAN_OPTIONS=detect_leaks=0`（host probe単体のLSanは無効）。

## 2026-11-17 空prefix→非空prefix時のrepublish guard回帰

- worker fake transactionの`empty-prefix-becomes-nonempty`は`DETAIL_ONLY`・entryなし・query scope終了を確認し、preedit変更variantは`UNPROVEN`・LE未操作・entryなしを確認する。実`le_host.c`＋synthetic LEの同名variantも分類と部分結果なしを確認する。通常空prefix transactionは辞典順／本文・IDを検証するが、one-shot grant状態までは検証していなかった。sticky outputは通常prefixの実host fixtureで確認済みだった。
- 実host fixtureへ`h-empty-prefix-output-sticky`を追加し、空prefix transaction中の出力で`OUTPUT_SEEN`、部分結果なし、sticky保持、capture済みKEY grantの再armなし・generation/selected不変・span cache消費を確認する。空prefix drift fixtureも実host callbackのprepare送信数を数え、0であることを確認。独立host probeには、空prefixのcaptureを実際に作り、republish拒否・prepare未送信・output/actionなし・verify `DETAIL_ONLY`を検査するcaseを追加した。
- host guard除去mutantで直接probeの空→非空caseはREDとなり、prepare=1・`revisions_advanced=1`を観測（rc=-1）。当初はprefix driftだけだとrevision一致検査で先に拒否されていたため、fixtureでsynthetic LE通知を模してmetadata/body revisionも進めるよう修正した。`correction_input_equal()`はlookup prefixを比較しない。worker側`original_prefix` guard除去mutantではfake transactionの同caseがREDとなり、republish call counter=1を観測（`rc=DETAIL_ONLY`）。実host fixtureでのworker-only mutantは新設host empty-prefix guardがprepare前に拒否して`prepare_events=0`となりworker guardを覆い隠す（`RESTORE_FAILED`分類の不一致も観測）。この層間の違いを別々のassertionで検出し、専用call seamは不要。mutant logs: `/tmp/opencode/relaxed-first/unit/review-run/host-mutant.log`, `worker-mutant.log`。
- 32bit Docker readonly FOP全体（plain＋ASan/UBSan/LSan）を実行し、終了成功、GREEN 116・RED 0。ログ `/tmp/opencode/relaxed-first/unit/review-run/readonly-fop.log`。条件: `atok-x3-test:bookworm`、`--network=none --read-only --cap-drop=ALL --security-opt=no-new-privileges --user=1000:1000`、repo入力はreadonly・build overlayはscratch、IIIMF `/home/khiyowa/ATOK for Linux X3/investigation/source/trunk` read-only。`/tmp`は書込み・exec可能なtmpfs（`--tmpfs /tmp:rw,exec,nosuid,nodev,size=512m,uid=1000,gid=1000,mode=1777`。readonly FOPの`mkstemp`と実行用）、UID 1000のpasswd/group entryもmount（`host_account_name()`用）。direct host probeのASan/UBSanは`ASAN_OPTIONS=detect_leaks=0`であり、host probe単体ではLSan検出off。
- 実製品LE・実home・GUIは不使用。実LE／native Wayland／XWayland／GUIでの再現は未実施。既存の未commit production変更は維持し、stage／commitなし。

## 2026-11-17 空prefix transactionテストの補強

- 独立レビュー `/tmp/opencode/review-empty-prefix-20261117/REPORT.md` の非blocking指摘を反映。実hostの空prefix one-shotテストでgrant状態・generation・selected・span cache消費を確認し、辞典順 `[D2,D0,D1,D3]` の各entryのpublic ID/name/bodyも検査する。fake transaction側でも同じ順序とentry内容を確認する。
- empty-prefix capture後のprefix非空化は `WORKER_Q26_TX_DETAIL_ONLY`、preedit変更は `WORKER_Q26_TX_UNPROVEN` とし、部分結果がないことをfake/実host経路それぞれで検査する。prefix変化はselect後の最終確認で拒否され、preedit変化はLE操作前に拒否される。
- fake captureに実 `le_host.c` と同じ `feedback_count > SIZE_MAX / sizeof(*feedback)` overflow guardを追加。
- 32bit Docker readonly FOP suite全体を再実行し成功（通常・ASan/UBSan/LSanを含む）。条件: `atok-x3-test:bookworm`, `--network=none`, `--read-only`, `--cap-drop=ALL`, `--user=1000:1000`、IIIMF sourceはread-only mount。ソース/buildは `/tmp/opencode/review-empty-prefix-20261117/snap-current` で実施。製品LE・実home・GUIは使用していない。
- 独立レビューはfake mirrorとHEADの実 `le_host.c` の9シナリオで挙動一致を確認し、fakeのoverflow guard欠落のみ差分として指摘していた。今回の変更はテスト補強とguard parityであり、production実装は変更していない。実LE/GUIでの確認は未実施。

## 2026-11-17 空prefixのhost capture条件

- 空prefixの場合は非空heading/bodyとheadingのreverse span先頭一致を要求し、空値の所有コピー・比較を安全に扱う。非空prefixとschema1の条件は維持。host captureはこの時点では本番dispatch未接続。
- 独立レビュー `/tmp/opencode/review-empty-prefix-20261117/REVIEW.md` でfake callback、32bit readonly FOP、ASan/UBSanおよび6種のmutationが成功。実LE内部状態や空prefix資源・実GUIの証明ではない。

## 2026-11-17 校正辞典cacheのprefix条件再検討

- 実LEで正当な本文通知にも空prefixがあるため、同一KEY中のmetadata・SHOW・body通知に基づくgrantでは、bodyのheadingと本文を必須としたままprefix非空のみを外した。schema1の表示側条件は変更していない。
- 実callbackを通す合成REDは修正前に失敗、修正後にDocker 32bitで成功。UID 1000・passwd/groupと外部IIIMF read-only・network noneのreadonly FOP全体も成功。
- 空prefixと現在の校正対象の対応、複数辞典のselect／restoreや実GUIはこの段階では未検証。実LE調査は管理外 `investigation/atok-schema2-prefix-gate-20261117-01/FINDINGS.md`。

## 2026-11-16 schema2 prefix republish probe の独立レビュー追補

- `/tmp/opencode/verify-schema2-fixtures-20261116/FINDINGS.md` の blocking 指摘を反映。先行記録（次節）は当時の測定・記載として保持するが、revision不変の非vacuous検証とreadonly suite完走の主張には誤りがあった。
- `test_host_republish_probe.c` の `P_NOREP` はprepare後のrevisionを変えず、prefixを `"a"` に戻し、正常なactionも発生させる。これにより「prefix非空」だけでは失敗しないfixtureとなり、現行hostは `no-revision` をGREEN（拒否）にする一方、revision比較だけを削除したmutantはREDになる必要がある。
- scope fixtureも両scope欠落だけでなく、current-span scopeのみ／resource scopeのみをそれぞれ与える片側欠落を追加。各々prepare送信前に拒否されることを検査し、片側のscope要件を外すmutationを検出する。
- 独立レビューの先行証跡ではDocker 32bit readonly FOP全体が `readonly_fop rc=0` ではなくwire link errorで未完了だった。後続のwire修正後のsuite成功とは区別する。今回のfixture修正後の実行結果は再検証完了後に追記する。
- 実LE・実home・GUIは未使用。既存 `D AGENTS.md` と未追跡の旧RED fixtureは保持し、stage／commitなし。

### 修正後の再検証

- `run_focused.sh`: C32 plainとASan/UBSanでhost republish probe **13/13 GREEN**。追加のcurrent-span-only／resource-only scope欠落も、LE prepare送信前拒否を確認。path rotation／dispatch focused casesもplain・ASan/UBSanで成功。
- `mutation/run_norev_isolated.sh`: 修正後probeで現行実装は`GREEN no-revision`、revision比較だけを削除したmutantは`RED no-revision`（probe rc=1）。prefixは非空かつactionを発生させるため、revision検査の退行を非vacuously検出する。
- `run_units.sh`: Docker 32bit readonly FOP全体 `readonly_fop rc=0`、212行、GREEN 104／RED 0（独立再集計で訂正）。これはwire.c runner修正後かつ今回のfixture修正を含む再実行結果であり、先行の未完了runとは別。
- `run_cmake.sh`: 対象CTest **3/3 PASS**（rotation中select、prefix republish、host republish probe）。
- 条件: `atok-x3-test:bookworm`、UID/GID 1000（passwd read-only）、`--network none --read-only --cap-drop ALL --security-opt no-new-privileges`、repoと`/home/khiyowa/ATOK for Linux X3/investigation/source/trunk`をread-only、build outputは`/tmp/opencode/verify-schema2-fixtures-20261116/`。製品LE・実home・GUI不使用。後続の独立レビュー `/tmp/opencode/review-schema2-fixtures-20261116-r2/FINDINGS.md` ではscope片側ずつを落とすmutationも検出した。

## 2026-11-16 schema2 multi-provider prefix republish 独立probeのrepo登録

- 独立レビュー `investigation/atok-schema2-prefix-multiprovider-review-20261116-02/FINDINGS.md` §6の所見を受け、別実装のhost probeを `tests/unit/test_host_republish_probe.c` としてrepo fixtureへ追加し、readonly FOP runnerとCMake/CTestへ登録した。prepare成功の非vacuous controlに加え、prepare後のrevision不変、body不一致、空prefix、preedit変化、action overflowでの失敗、scope不足時にLEへprepareを送らないこと、action mark/truncateで先行actionを保持すること、capture one-shot、別session拒否を確認する。
- 実LE隔離測定では2〜3辞典の複数entry応答（2〜3件）、storeのq26差分なし、COMMIT/FORWARD/quarantineなしを確認。比較はIPCで観測したname/body長/hash等に限られ、LE内部の選択やGUI上の可視表示を完全証明しない。`selected_index > 0` の実LEケースは未測定。GUI/native Wayland/XWaylandも未確認。条件・個別語・hashはレビューFINDINGS §5を参照。

## 2026-11-16 schema2 dispatch fixture修正・再検証

- 2回目の独立レビュー `/tmp/opencode/review-q26-dispatch-20261116-02/REVIEW.md` の指摘を反映。`dispatch-schema2-unknown-no-notice` は出力後入力mutationを起こす`B_OUTPUT_INPUT_MUTATE`を注入し、flags=0で隔離・115なし・`ERROR(E_STATE)→DONE(E_STATE)`を確認する。`dispatch-schema2-select-failed-key` は意味的不正の仕様どおり`ERROR→DONE`（SNAPSHOTなし）を期待し、その後のKEY配送を検査する。両modeを`test_readonly_fop.sh`のplain/ASan loopおよびCMake/CTestへ登録した。
- Docker `atok-x3-fcitx5-m32:resolute`、UID/GID 1000（合成passwd/groupをread-only bind）、`--network=none --cap-drop=ALL --security-opt=no-new-privileges --ulimit=core=0`、IIIMF `/home/khiyowa/ATOK for Linux X3/investigation/source/trunk` read-onlyでreadonly FOP全体を再実行し、**FOP_RC=0**。新2 modeを含むhost fixtureはplainとASan/UBSan/LSanの双方で成功。ログ `/tmp/opencode/q26-dispatch-verify-20261116/logs/readonly-fop.log`。Docker build scratchはレビュー用repo外コピー内、製品LE・実home・GUIは不使用。
- CMakeは`atok-x3-fcitx5:detail-layer-qt6`で同一の外部IIIMF read-only、UID/GID 1000、network none条件でconfigure/build後、該当2 CTestを実行し **2/2 PASS**（tests #69–70）。ログ `/tmp/opencode/q26-dispatch-verify-20261116/logs/cmake-targeted.log`。
- `test_detail_dispatch.c` の「production path has no setter caller」コメントも、現行main dispatchからのproduction setter呼出しを反映する表現へ訂正した。table飽和はレビューで通常session lifetimeでは到達不能と評価されており、今回 fail-open 実装やtable容量は変更していない。実LE安全、schema2 transaction/restore/Esc/COMMITおよび実GUIは未検証。既存 `D AGENTS.md`・旧未追跡REDを保持、commit/stageなし。

## 2026-11-16 schema2 dispatch runner修正（初回再開時点・再実行前）

- 独立レビュー `/tmp/opencode/review-q26-dispatch-20261116-01/REVIEW.md` のblocking指摘に基づき、readonly host fixtureのrunner linkからfixture内実装と競合する`src/ipc/wire.c`を除外し、実dispatchから参照される`electronic_title.c`、`aux_wire.c`、rawdic/kana/native-save policy、dicset profileを加えた。plainおよびASan/UBSanのmode loopに`dispatch-schema2`／`dispatch-schema2-input-drift`を登録。
- この追記は2回目レビュー前、Docker runner再実行前の時点記録。link修正・suite全体の結果は直上の最新追記を参照し、この時点の未確認事項を現在の状態とは扱わない。
- 当時レビュー確認された境界: 実host経路で`RESTORE_FAILED`かつ入力証明済みは到達不能であり、restore path不一致は`INPUT_UNPROVEN`となる。`SELECT_FAILED`かつ入力証明済みはworker dispatchで局所`E_STATE`となり得る。flags=0でのdispatch隔離・115なし、dispatch後KEY継続は未検証。隔離table飽和時のfail-openは未解決。後続のfixture検証結果は直上の最新追記を参照。実LE／実GUI／実homeは未使用。

## 2026-11-16 schema2 dispatch safety review（実host fake LEまで、dispatch統合は未確認）

- `worker_dictionary_correction_transaction`のsticky output後も、実`host_correction_verify(..., 0)`で入力・選択provider状態を独立検証するよう変更。EXACT／DETAIL_ONLY以外は入力未証明として扱い、outputやrestore失敗分類で隠さない。検証済み入力の選択／restore局所失敗はworker dispatchで`E_STATE`に分類し、後続KEYを許す。
- type 26 schema 2は4-byte schema-only（通知capabilityなし）または8-byte flagsを許可し、flag bit 0を115 opt-inとする。未知bitは`E_REQUEST`。入力未証明の時だけ対象sessionを隔離し、opt-in時は115(reason 1)→ERROR→DONE、114／途中結果なし。捕捉失敗時もone-shot grantを消費。FEのencode／受信相関も8-byte capabilityへ対応したが、現行FEはschema 1送信のままでschema2表示機能は未接続。
- Docker `atok-x3-fcitx5-m32:resolute`、`--network=none`、capability drop、UID/GID 1000（合成passwd/group read-only bind）、repoとIIIMF `/home/khiyowa/ATOK for Linux X3/investigation/source/trunk` read-only、build overlay分離で`tests/unit/test_readonly_fop.sh`全体がexit 0。32-bit readonly FOP suite、全type26 transaction mode、実`le_host.c`＋synthetic `if_SendEvent` fake LEのhost modeが通常およびASan/UBSan/LSanで成功。追加fake modeはoutput stickyとpreedit mutationを同時発生させ、UNPROVENが優先されることを確認。CMake `test_fcitx_ipc` 1/1 PASS。`git diff --check`成功。
- **停止点**: real `main.c` dispatchのschema2→実`le_host.c` fake LEを一体化した自動試験は未作成。現状のmain dispatch fixtureはhost correction boundaryをstubし、real-host fixtureはtransaction単体を駆動するため、115 opt-in/off、session isolation、115/ERROR/SNAPSHOT/DONE順、Esc回復、dispatch横断のgrant消費を一つの統合経路では証明していない。実LE・実home・GUIは未使用。従ってschema2本番接続完成とは扱わず、FEはschema1のまま。commit／stageなし。既存`D AGENTS.md`と旧未追跡REDは保持。

## 2026-11-16 schema2 renderer review指摘1・2対応

- `test_readonly_fop.sh` の通常／ASan両loopへschema2 renderer wire modeとreject modeを追加。各reject fixtureはmutation前に同じテスト内で妥当なschema2 control resultのrender成功・非空出力を確認し、その後に対象mutation／小容量を適用して拒否、出力全体の不変、`out`不変を検査する。renderer未実装時のweak stubが常にrejectするだけではcontrol成功条件でREDとなる。
- Docker `atok-x3-fcitx5-m32:resolute`、UID/GID 1000（合成passwd/group read-only bind）、`--network=none --read-only --cap-drop=ALL --security-opt=no-new-privileges`、repo入力とIIIMF `/home/khiyowa/ATOK for Linux X3/investigation/source/trunk` read-only、buildはcontainer内tmpfsへコピーして`tests/unit/test_readonly_fop.sh`全体を実行しexit 0。新規tx schema2 modeは通常・ASan/UBSan/LSanで全GREEN。
- 同条件のDocker内で対象CMake buildとCTestを実行。tx／hostのCMake対象 **44/44 PASS**。`git diff --check`成功。既存の`D AGENTS.md`、変更済みファイル、未追跡旧REDは保持。dispatch／FE接続、実LE・実home・GUIは未実施。commit／stageなし。

## 2026-11-16 schema2 multi-dictionary restore追加試験

- 最新未commit差分を対象に、Docker `atok-x3-test:bookworm`、UID/GID 1000（合成passwd/groupをread-only bind）、`--network=none --read-only --cap-drop=ALL --security-opt=no-new-privileges`で`tests/unit/test_readonly_fop.sh`全体を実行しexit 0。通常の32-bit readonly FOP suite、schema2 transaction全23 mode、host transaction全7 modeの通常／ASan・UBSan経路が成功した。追加した`output-restore-fail`、`detail-only`、`request-flags`、`profile-read-fail`も通常・sanitizer双方でGREEN。
- 別Docker runner（`atok-x3-fcitx5:resolute`、同UID・合成passwd/group、network none、readonly root、IIIMF read-only）で対象CMake/CTestも実行。DebugとASan/UBSanの各構成で`test_type26_schema2_tx`／`test_type26_schema2_tx_host`をbuildし、schema2関連CTest **30/30 PASS**。CTestログは`/tmp/opencode/atok-schema2-cmake{,-asan}/Testing/Temporary/LastTest.log`。このFcitx imageには-m32 libc開発環境がなく、CMake側は`ATOK_HOST_M32_SUPPORT`不成立のためhost architectureでの試験（32-bit確認は上記readonly FOP runnerが担当）。
- IIIMFは`/home/khiyowa/ATOK for Linux X3/investigation/source/trunk`をread-only mount。実製品LE、実home、GUIは使用していない。`git diff --check`成功。既存変更は保持し、commit／stageなし。

## 2026-11-16 correction capture 重複pathのdedupとschema2 stale gate

- `host_correction_capture_begin()` はraw-enabled pathを一意集合へ集約する。選択／復元時は従来どおり対象pathの一意解決を要求し、schema2 transactionもcaptured set全体が現在metadataへ1:1解決できない場合、LE操作前に`WORKER_Q26_TX_STALE`で終了する。
- 新規`test_type26_schema2_tx_host h-duplicate-path`をcapture失敗期待から契約テストへ変更。重複を含む4 slotからcapture成功・`allowed_count==3`を確認し、transaction後もcapture active、STALE、LE event／cleanup／outputなし、query scope非active、metadata/body revision・選択辞典・preedit/body不変、結果空を検査する。既存fixtureの期待は変更していない。
- Docker `atok-x3-test:bookworm`、UID/GID 1000、合成passwd/group read-only bind、`--network=none --read-only --cap-drop=ALL --security-opt=no-new-privileges`で32-bit readonly FOP suite全体を実行しexit 0。関連する既存resource/correction重複path fixture、schema2 worker全mode、host fixture plain/ASan/UBSanが成功。host fixtureのASan `h-duplicate-path`も個別に再実行しPASS（LSan有効）。
- リポジトリはrepo外隔離コピーをread-only mount、IIIMF `/home/khiyowa/ATOK for Linux X3/investigation/source/trunk`もread-only mount。build出力だけprivate scratchへ分離。suiteログ `/tmp/opencode/dup-path-verify-20261116/suite.log`。実製品LE、実home、GUIは使用していない。commit・stageなし。

## 2026-11-16 dictionary nested scope 最終レビュー追補

- 独立最終レビュー `/tmp/opencode/dict-nested-final-review-20261116/REPORT.md` の証跡ギャップを補完。`fetch_raw_resource_batch` はreadonly begin前に失敗した場合、query scopeを開始していないため `dictionary_query_end()` を呼ばず、外側scopeを維持する。`nested-resource-prebegin-failure` が detail-state不一致とreadonly-begin失敗を連続実行して外側scopeの存続を検査する。独立レビューのHEAD対照はassert abort（exit 134）、作業ツリーはPASS。cleanup／pre-begin failure／COMMIT stickyの検査結果は上記レビュー §1–2 のmatrix記載を参照。
- `output_seen` は最外query beginでのみresetされる。したがって同じouter scope内で一度でも出力が観測された後は、後続の兄弟fetchも健全なLE応答であってもfail closedとなる。これは兄弟providerの取得を打ち切り得る意図的な安全側契約であり、nest／multi-provider restore導入時に扱いを再確認する。独立probeのM5/M6/M6bを参照。
- review指摘のfixture所有権を修正。`test_type26_resource_host.c` の全 `run_*` が使う `if_methods_t` はprocess-static backing storageとし、global `methods` に関数終了後のstack pointerを残さない。`fixture-lifetime` は複数fixtureを同一process内で順次実行し、最後に `methods` が生存中のテーブルを指すことを確認する。通常・ASan/UBSanの両runner経路に登録。
- Docker `atok-x3-test:bookworm` で32-bit readonly FOP suiteと対象fixtureのASan/UBSan経路を実行し、exit 0。コマンドは `/tmp/opencode/dict-nested-fixture-fix-20261116` の一時コピーで実行（`--pull=never --network=none --read-only --cap-drop=ALL --security-opt=no-new-privileges --user 1000:1000`、IIIMF/repo入力はread-only相当）。出力 `/tmp/opencode/dict-nested-fixture-fix-20261116/log/suite.log`。実LE・実home・GUIは使用せず、変更・commit・stageなし。

## 2026-11-03 開発機への導入

- 利用者の明示依頼・承認によりUbuntu 26.04.1へi386実行依存を導入。aptは84新規・11更新。Debian archiveの旧PangoXを `/legacy/usr/lib/i386-linux-gnu` に置き、`/etc/ld.so.conf.d/00-legacy-pangox.conf` へ登録、32bit preflight成功。
- main `baf97d3` から詳細診断既定ON・Qt viewer有効bundleをDocker構築し、dry-run後 `--apply` で731 files導入。addon／workerのbuild成果物と導入物のSHA-256一致。ログ `/tmp/opencode/atok-host-diag-bundle-20261103-01/{build.log,install-dryrun.log,install-apply.log}`。Fcitx設定・実GUIは未操作、既存辞書には接続していない。
- 公式PDF／helpとの照合 `investigation/atok-manual-gap-audit-20261103-01/FINDINGS.md` を作成。設定GUIの未修正項目をOKで上書きし得る既知リスクがあり、古いbacklogと利用者確認済み機能の矛盾は再確認が必要。

## 2026-11-02 キー配送・ヘルプ記録の追補

- Tabでの推測候補操作は利用者が実GUI確認。固定候補処理調査ではTab／Ctrl+上下の固定横取りはなく、非native idle Ctrl+Cの直接配送を確認。fresh store実LEはFORWARDを返したためATOKへ配送するよう変更。Qt有効Debug **227/227 PASS**（`/tmp/opencode/atok-help-consistency-parent-20261102-01/key-routing-ctest.log`）。別非Qt構成の詳細表示65件失敗は原因未確定、実GUI Ctrl+C／clipboard未確認。
- snap Firefoxが `/opt/atokx3` を読めない報告を受け、製品help／informationを `/usr/share/doc/atokx3` に公開しFcitx menuから開く経路を追加。その後の指示で新規stageは同所のみ、既存 `/opt/atokx3/doc` は変更しない方針に一本化。純正設定画面内Helpは対象外。
- メニュー非表示について旧addon＋新helper、LIBDIR不一致は隔離再現したが実機原因未確定。helper pathのstage/install検証と欠落・不安全時警告を追加。配置先一本化のhelp unit 20件、snap向けHelp Python 19/19、menu欠落回帰16/16、初期実装12/12成功。各Qt有効Debug全回帰 **226/226 PASS**。製品RO stage／installer dry-run成功。実snap／VM／実GUI未確認。

## 2026-11-02 校正・省入力問い合わせ遅延

- **利用者による実GUI確認の追補**: commit `dbbc0f1` について、省入力ツールチップ、誤った敬語のSpace後の校正ツールチップ、Homeによる解説が復旧したとの報告。アプリとnative Wayland／XWayland経路は未報告。
- 利用者は同一ビルドを確認し、「おめにかかっていただく」変換後Endでツールチップと解説が出たと報告。隔離調査 `investigation/atok-correction-display-delay-20261102-01/FINDINGS.md` では実LEのSpace直後に校正tipがあり、Homeで解説通知が出た。合成FE比較で `ee61948`以降、特定のbusy／HIDE条件でq23／q25問い合わせが後続キーまで進まないケースを確認。実LE+FEで校正表示そのものは未再現。Endで実GUIに見えたものが解説ペインか注記かは未確定。
- Home時のHIDEが解説問い合わせを妨げるREDを追加し、認証済みsnapshot保持と有限のdrain再試行を実装。focus取消・stale・無効snapshot・再問い合わせ防止も回帰。親独立Docker Qt有効Debug **224/224 PASS**、ASan/UBSan **208/208 PASS**（`/tmp/opencode/atok-detail-separate-20261031-01/{delay-red.log,correction-ctest.log,correction-sanitize.log}`）。実GUI・commit・導入は未実施。

## 2026-11-01 解説と用例・辞典の通知別切替

- 純正実ATOKの隔離調査 `investigation/atok-unified-detail-switch-20261031-01/FINDINGS.md` では同音語live中に解説を挟んだ後のEndに同音語SHOW/PAGEが出ない例があり、キーを推測せず通知に従う場合は用例へ戻らない。利用者の承認で単一viewerのまま通知によるscope選択とdetail内PAGE巡回を実装。再割当や実GUIは未確認。PageDown等による解説通知再送でも選択され得る。
- 親独立Qt有効Debug全CTest **218/218 PASS**、ASan/UBSan **202/202 PASS**（`/tmp/opencode/atok-detail-separate-20261031-01/{final2-ctest.log,sanitize-ctest.log}`）。初回全回帰では辞典検索オフ時に選択要求へ不要な辞典IDを送る問題を検出し修正。addon／viewer同時更新が必要。実機受入・commit・導入は未実施。

## 2026-10-31 ビューアサイズ変更・候補番号ドット

- 利用者は候補番号の空白を実GUIで確認し、純正のような `1. ` 表示を依頼。重点テスト2/2 PASS（`/tmp/opencode/atok-candidate-spacing-fix-20261031-01/dot-green.log`）、commit `c4b440e`。
- 利用者の希望により統合ビューア初期サイズを280×420から400×440に変更、最小180×220は維持。Qtの初期・再表示・長文・多数タブ検査を更新し、親独立Docker Qt有効Debug全CTest **213/213 PASS**（`/tmp/opencode/atok-window-size-20261031-01/final-ctest.log`）。担当環境のviewer安全検査失敗は独立再実行では発生せず。`18de27a`を番号ドットの後にcommitし、利用者から「確認できた」と報告。具体的な入力経路は未報告。

## 2026-10-31 純正同音語用例窓のサイズ

- 利用者依頼により管理外 `investigation/atok-native-homonym-window-size-20261031-01/FINDINGS.md` で純正BasicAuxを調査。静的解析上、同音語kind 0の初期client幅は400px、初期／fallback高さ440px、最小200×100px。高さは実行時に調整され画面高の2/3が上限。本文viewportの固定ピクセル値は確認されていない。
- 古い同梱help画像では窓外形400×266、本文viewport約372×238だが、版・環境不明で現行GUI実測ではない。現行Linux GUIは隔離実測未実施（既存専用イメージ不在）。connectorの560→280×420は独自UI設定で純正値ではない。kind 0でボタン行を隠すとの過去推定は誤りで、該当条件は解説kind 1。

## 2026-10-31 候補番号と候補の間隔

- 利用者から番号と候補の間隔を広げたいとの依頼。管理外 `investigation/atok-candidate-spacing-20261031-01/FINDINGS.md` の調査に基づき、通常候補の表示用custom labelの末尾へ半角空白を1つ追加。基のlabel、候補text・comment・ordinalおよび予測候補は変更しない。合成テストで表示labelと候補文字列の分離を確認、既存クリック・候補ページ回帰を維持。
- 親独立Docker Debug／ASan・UBSan全CTestは各 **198/198 PASS**（`/tmp/opencode/atok-remaining-fix-20261031-01/{spacing-debug.log,spacing-sanitize.log}`）。空白は `ffcc517` にcommit後、利用者が実GUIで確認。ドット追加 `c4b440e` もその後「確認できた」と報告。具体的なUI・入力経路は未報告。

## 2026-10-31 Escの標準動作

- 利用者から変換中Escで未確定文字列全体が消えるとの質問。管理外 `investigation/atok-escape-semantics-20261031-01/FINDINGS.md` の隔離factory fresh store実LE対照では、入力中・変換中・候補表示中いずれもEscで未確定全体が空になりCOMMITなし。生LE callbackもpreeditを空にする。純正Linux標準キー表はEscを全文字削除、Backspaceを変換取消、Insertを全変換取消と記載し、実LEで後二者は読みへ戻った。既に確定した文節は残る。
- addonはEscをKEYとして配送し、独自の取消処理はしない。Windows側の利用者設定、LinuxのMS-IMEスタイルやキー再割当、実GUI入力経路は未確認。調査のみで実装・利用者設定は変更していない。

## 2026-10-31 残りキー配送の修正と検証

- 利用者が↑のATOK透過と、Insert／KP_Insert／KP_Enter、F2〜F5／F11、Ctrl+F11／F12の追加を選択。テンキー数字・無修飾F1／F12・未確認修飾は対象外。配送値とfactory fresh storeの実LE対照は管理外 `investigation/atok-remaining-key-semantics-20261030-01/FINDINGS.md`。↑は標準設定の観測範囲で従来LOOKUPとKEYが一致したが、再割当は未検証。
- 追加テストは旧実装でInsert未対応と↑のLOOKUP変換を検出（`/tmp/opencode/atok-remaining-fix-20261031-01/red.log`）。旧↑LOOKUP前提の詳細表示fixtureをKEY配送へ移行後、親独立Docker Debug・ASan/UBSan全回帰は各 **198/198 PASS**（同ディレクトリ `final-debug.log`／`final-sanitize.log`）。途中の旧fixtureによる失敗や担当環境のviewer安全検査失敗、容量不足は各ログに保持。実GUIとCtrl+F11／F12の窓表示は未確認。commit・push・導入は未実施。

## 2026-10-29 3e8b55c導入後のKate→Konsole実機報告

- 利用者は `3e8b55c` 導入後、「落ちてない + 文字種問題なくなった」と報告した。Kateを終了してKonsole（native Wayland）へ切り替える際の文字種とクラッシュ有無を手動確認した報告として記録する。
- 報告範囲はこのアプリ切替と確認された入力に限られる。全アプリ・全条件での非クラッシュや文字種正常を保証せず、長時間安定性、他frontend／XWayland、別の切替順序は未確認。ログや詳細な再現手順は受領していない。
- これは利用者による実機確認であり、エージェントが実GUIを操作・再検証した結果ではない。既存証跡を上書きせず追記し、commitしていない。既存 `D AGENTS.md` とswapファイルには触れていない。

## 2026-10-29 解説・辞典共有viewerの更新

- **2026-10-29 実LE共存結果の受領による時点更新**: 下記「実LE共存調査結果は未受領」は記録当時の状態であり、現在は管理外 `investigation/atok-explain-dictionary-coexist-20261028-01/FINDINGS.md` の隔離実LE fresh-store結果を受領済み。Home後の解説0x87とEndの電子辞典0x8cは独立cache／revisionとして同一preedit上でliveし、Endは解説を消さない。ESC／focus-off／teardownではclearされる。おめ fixture の「お目」はspan echoで辞典本文なし。一方、別の辞典ありpositive fixture「津」では本文266単位を確認した。両本文が同時に存在するfixtureと統合viewerの実GUI表示は未確認。native Wayland／実デスクトップの成功とは扱わず、`FINDINGS.md` §6のunknown（`8c100005`の意味、辞典索引条件、Home clear後のcache revision、Shift+End等）を維持する。
- detail/explain shared viewer差分は、scoped independent tabs、hide、generation管理を含み、navigation/audio testsを追加した。共有viewer変更とInputContext destroy時のUI更新抑止は別変更として扱い、前者単独のCTest件数は未確認。以前 `detail_engine_audio_navigation` でintermittent timeoutがあったため、その履歴も保持する。
- `origin/report/proofreading-corrections` の `4718d67` に、InputContext destroy後のUI flushによるUAF分析がある。親REDで再現したとの報告がある。クラッシュ修正はこの統合branchに含めず、実機で再発しないことも未確認。
- native Wayland上のshared viewerは未確認。製品Linuxの設定／manual上の名称は「解説ウィンドウ」に統一するが、実WMのwindow titleは未確認。
- Konsole native Waylandの初回窓現象は、利用者報告では573faa4適用後の再起動でも再現せず、深追い不要。隔離KWinでの仮説・観測から実機原因を確定しない。
- 本追記は既存証跡を保持するための追加記録であり、既存の未commit差分・`D AGENTS.md`・swapファイルには触れていない。commit／実機操作は行っていない。

## 2026-10-28 解説窓のKWin配置修正

- 利用者はnative Waylandで解説の表示・消去を確認した一方、窓がカーソルに追従しないと報告。解説・辞典viewerの配置サービス名競合と解説paneがanchor対象外である点を修正。pane指定は配置受信機の起動前に適用する。
- 隔離KWin 6.6.6で現ソースからビルドした両paneの同時起動、anchor移動への追従、解説paneのhide・終了時の独立性を検証（16項目成功）。解説paneの短時間での再起動では3回中2回、スクリプト再取得が遅れ一時的に固定位置へフォールバックした。実LE・実デスクトップでの追従は未確認。管理外証跡 `investigation/atok-explain-placement-20261028-01/FINDINGS.md`。
- 独立Docker全CTestは修正前段のDebug 135/135、最終版のASan/UBSan/LSan 136/136成功。KWin配置OFFのviewerビルドも担当側で成功。

## 2026-10-28 校正解説のHome表示実装依頼

- 解説表示変更の独立Docker検証でadapter C32／サニタイザーと全CTest ASan/UBSan/LSan 135/135が成功。実LE fresh storeの固定queryでHome後7項目、訂正span、Shift+Home非表示、設定オフ、通常COMMITを確認。解説query自体はLEを呼ばずストア差分なし。Home操作に関連する校正履歴はworker停止時に更新される観測がある。XvfbではFcitx・実LE・既存Qt viewerを通してHome後に本文が表示された。XIM focus-outは変換を取り消し窓を閉じる。preeditを保持するfocus遷移、native Wayland/KWinは未確認。詳細は管理外 `investigation/atok-explain-integration-20261028-01/REPORT.md` と `FOLLOWUP-focus-gui.md`。
- Disassembler結果 `atok-proofread-home-explain-20261028-01/FINDINGS.md` を受領。純正設定「解説表示」する／しないで0x87本文とtype4案内がそれぞれ有効／無効になることをfresh storeで実測。これは機能のオン／オフであり、Homeを別キーへ再割当できることの実測ではない。キー割当そのものは別fresh taskで限定確認する。type4の「解説表示 : 」はキー操作案内であり本文ではない。0x87は件数・型配列と各UTF-16本文／同長の0・1フラグ列、Showとclearを実測。Home時に隔離ストアの校正履歴が変わる場合があり、Home操作を無副作用の読取要求として扱わない。表示はLEからの通知に従う方針で、要求／応答プロトコルと寿命の安全な整合を先に設計する。

- 利用者が `a9d7faa` の候補操作の実機成功を報告。単一訂正候補に対するCtrl+Up/Downは「京田辺市」「お会いいただく」の両例でLEは消費するが候補一覧を開かず、候補も変わらなかった。隔離実LEで「お会いいただく」候補のHomeにより0x87 ExplainViewの見出し・本文・例が取得でき、Shift+Homeで非表示になった。京田辺市ではHome後も0x87本文は出なかった。管理外 `investigation/atok-single-correction-ctrl-arrows-20261028-01/FINDINGS.md`。
- 利用者は既存候補補助ウィンドウを再利用してHome後に本文を表示する実装、およびHomeが設定で可変かのDisassembler調査を依頼した。type4「解説表示」はWindows版のキー操作案内との類推として受領し、ATOK X3での役割と実文言は別途確認。0x87の構造・表示／消去・候補との関連付け・キー設定を限定調査し、通知から表示する安全契約を確立後にRED→coder実装→隔離検証へ進む。実装完了・実GUI成功はまだ未主張。

## 2026-10-28 校正候補の隔離検証（最終時点）

- 実LEで「つづきぐんたなべちょう」→Spaceの訂正候補「京田辺市」はShift+Enterで正規確定、Tabで一覧は開かない。Endは先頭span「綴喜郡」を照会し、訂正候補の辞典本文は取得できなかった。実測範囲はfresh store・工場設定。
- 「まとをえる」→Spaceは「当を得る」「的を射る」を同時通知し、Ctrl+Up/Downで選択・Shift+EnterでLE正規COMMITする。Tabは候補選択に使わない。校正候補一覧の受信・表示・候補別選択をschema2で追加し、FEの直接確定や任意AUX公開はしない。workerとaddonの同時更新が必要。
- 親独立Docker Debug／ASan・UBSan・LSanの全CTestはそれぞれ131/131成功。隔離実LE＋Xvfb／GTK2 XIM・Fcitx classicuiで、通常省入力・Tab一覧、京田辺市のShift+Enter、2件の誤用候補でCtrl+Down／Shift+Enterを実測。2候補のクリックと二重選択拒否は直前fix3版で確認、fix5版では未再実行。製品RO・fresh store・networkなし、native Wayland／実デスクトップは未確認。長文の校正解説取得は別残件。

## 2026-10-21 電子辞典照会IPCの実装作業（途中時点の記録）

この段落は途中時点の状態記録であり、最終状況は末尾の「電子辞典タブ統合の進捗」を参照。workerに通常role限定のtype 19／response 108を追加し、入力状態を確認したうえで電子辞典本文を収集する経路を実装した。辞典pathはIPCへ公開せず、出力IDは`electronic:N`とする。辞典切替後のmetadata並び替えを考慮してpathで選択先を再特定し、開始時の選択pathへ戻す。

当時はDockerの32-bit worker buildと既存dispatch試験のみ成功し、電子辞典の合成ケースと実LE検証は未完了だった。後続修正・検証は末尾の追記を参照。ホスト設定・製品資産・実ユーザーデータは変更していない。

調査日: 2026-10-03。提供されたアーカイブを展開し、同梱ソース、ELF動的シンボル、依存ライブラリ、限定的な逆アセンブルを確認した。インストーラや製品バイナリは実行していない。ホストは Darwin arm64 なので Linux i386 バイナリの起動・変換結果は未検証。

## 判断

基本的な日本語入力を IBus/Fcitx5 へ接続する可能性は高め。公開 LE ABI による明確な境界と、標準の preedit/commit/lookup 経路が実在する。ただし「簡単な shim で全機能が動く」ことまでは確認できない。

初期調査では iiimd を残すブリッジを提案したが、ユーザーから現代 Ubuntu で IIIMF がクラッシュし、復旧に再ログインを要するとの報告があった。これを踏まえ、現在の実装方針は既存 ATOK LE をロードする新しい32bitホスト。Linuxへ持ち込み、まずCLIで初期化・変換を検証する。クラッシュログ自体は今回確認していない。

| 目標 | 静的調査からの評価 |
|---|---|
| iiimd を残して基本入力を新 framework へ接続 | 有望。公開クライアントAPIとサンプルがある |
| 小さな32bit LEホストで iiimd を置換 | 実現余地あり。ただしセッション・メモリ・辞書アクセス等も必要 |
| core.so を直接呼んで IIIMF 全撤去 | 境界の型定義が不足し、現段階では優先度低い |
| 設定・単語登録・電子辞典・パレットも完全統合 | 追加作業が大きい。独自 AUX UI の解析／置換が必要 |
| 64bit/ARM のプロセスにエンジンを直接ロード | 提供バイナリのままでは不可。i386 の別プロセスが必要 |

確率や工数の数値は、起動・一往復の変換を確認するまでは出せない。

## 展開内容

- `media/ATOKX3/`: 本体メディア。
- `media/atokx3up2/`: アップデータ。
- `source/`: ソース配布パッケージと、その内部の `trunk/`。
- `root/`: 本体の ATOK i386、ATOK x86_64補助パッケージ、IIIMF server を作業用に展開したもの。
- `update/`: updater の ATOK と IIIMF server。root には上書きしていない。
- `gtk216/`, `dpkg1158/`: 追加配布物。前者は jsgtkext.so、後者は Debian 向け IIIMF パッケージとインストーラ。
- `evidence/`: シンボル表・逆アセンブル。

元のアーカイブと既存の opt/ は変更していない。辞書更新は今回の境界調査には必要ないため適用していない。

## 実際に見つかった構造

```text
IIIMF client (libiiimcf + libiiimp)
    │ IIIMP / Unix socket または TCP
    ▼
iiimd (i386)
    │ LE ABI: if_GetIfInfo → if_methods_t
    ▼
/usr/lib/iiim/le/atokx3/atokx3.so (i386)
    │ dlopen/dlsym、ATOK固有の型・関数
    ▼
/opt/atokx3/lib/server/atokx3core.so 他 (i386)
    │
    ▼
辞書・スタイル・ユーザー設定
```

別系統に `atokx3aux.so → atokx3auxd → xaux/BasicAux, PropertyAux, RegWordAux ...` の補助UIがある。全体の各通信詳細はまだ追っていない。

### LE 境界は実在する

`root/usr/lib/iiim/le/atokx3/atokx3.so` は `if_GetIfInfo` を動的シンボルとして export している。IIIMF のローダーも同名を `dlsym` してメソッド表を受け取る。

確認先:

- `evidence/atokx3-demangled.txt`: `if_GetIfInfo`, `CAtokIfMng`, `CAtokDesktopMng`, `CAtokSessionMng`。
- `source/trunk/iiimsf/lib/iml/SunIMConf.c`: `dlopen`, `get_ifinfo`, `_iml_dup_iml_methods`, `if_OpenIF`。
- `source/trunk/include/iml/SunIMMthd.h`: `if_methods_t`, `iml_methods_t`, desktop と namespace の構造。

入力側は OpenIF/OpenDesktop/CreateSC/SendEvent/SetSCFocus/ResetSC 等。出力側は preedit、commit、lookup、status、aux のコールバック／命令生成を渡す構成。つまりホスト再実装に必要な標準の型・構造体配置は同梱ソースにある。

ただしリンク時の import 数だけで shim の小ささは判断できない。LE は構造体内の関数ポインタ経由でホストを呼ぶので、動的シンボル表に IIIMF import が少なくても必要なホスト処理は多い。

### 変換コアも別ライブラリ

LE 内に `dlopen`, `dlsym` と `atokx3core.so`, `atokx3config.so`, `atokx3de.so`, `atokx3ae.so`, `atokx3te.so`, `atokx3rt.so`, `atokx3dr.so`, `atokdr*.so` の文字列がある。

core 側には `JS_SetCommonFuncTable`, `ATOKCtxtCreate`, `ATOKCtxtDestroy` 等のシンボルが残っている。一方、`ATOKOPENPARM`, `ATOKCEPACKET`, `NSIO_MNG` 等の ATOK 固有型を使う。これらの完全な定義を同梱 IIIMF の公開ヘッダから得られることは確認できなかった。直接 core を呼ぶより既存 LE を使う方が解析範囲を小さくできる。

本体LEのシンボル表に ATOK の C++ 関数一つが未定義として残る点も見つかった。実際に必要となる条件／解決元は未確認。これだけでロード不能とは判断できず、実機ロード時に検証する。

### 標準の候補表示へフォールバックできる兆候

`CUILookupMng::Show(int,int)` を逆アセンブルすると、`IsEnableAtokAux()` が偽の場合に `CIMLLookupMng` を生成し、候補文字列とラベルを集め、`Start` と `Draw` を呼ぶ経路がある。独自 AUX 側へ進む経路は `DRW_Lookup_Show()` を呼ぶ。

これは単なる関数名の推測より強い根拠で、ATOK 独自候補ウィンドウなしで通常候補を取り出せる可能性を示す。ただし AUX 無効時の初期化、全変換モード、注釈、候補選択イベントは未検証。

同じLEには `CIMLPreeditMng`, `CCommitMng::CommitString`, `CIMLStatusMng` もある。基本入力と豊富な専用UIを分けて段階的に実装できそう。

### 32bit依存は確定

LE と `opt/atokx3/lib/server/*.so` はすべて ELF32 / Intel 80386。x86_64 パッケージは `usr/lib/iiim/le/atokx3/64/atokx3aux.so` を提供するが、64bit変換エンジンではない。既存製品も64bitクライアントと32bitサーバを分離する方向の構成。

LE の DT_NEEDED は libdl, libpthread, libstdc++, libm, libc, libgcc_s。要求する版には GLIBC_2.0〜2.3.2、GLIBCXX_3.4、CXXABI_1.3 がある。依存名・版が古いことだけでは現代 Linux での可否は確定しない。

iiimd はさらに libcrypt.so.1, libpam.so.0, libwrap.so.0, libnsl.so.1, libxml2.so.2, libiiimp.so.1, libiiimutils.so.0 等に依存する。まず32bit実行環境でここを解決する必要がある。

### shim はキー入力だけでは済まない

server.cf には `[FileAccess] NameSpaceIO=1` があり、LEには `Nsio_GetNsioCfFile`, `NSIO_MNG` 等のシンボルがある。公開ヘッダにも namespace の open/read/write/stat と desktop listener がある。shim では少なくとも以下を調べる必要がある。

- IF/desktop/session のライフサイクルとユーザー情報。
- 正確な32bit構造体配置、命令生成、メモリの寿命。
- 辞書・学習・設定のファイルアクセスと保存先。
- focus/reset、キーの消費／アプリへの返却、UTF-16 と表示属性。
- AUX の能力通知と標準 lookup への切り替え。

## 現在の方針：新しい32bit LEホスト

```text
IBus engine / Fcitx5 addon (64bit)
    │ IPC
    ▼
新LEホスト (32bit Linux)
    │ 同梱ヘッダの LE ABI
    ▼
atokx3.so → ATOK core
```

同梱 IIIMF ソースを ABI 定義と必要な処理の参考実装として使う。既存 LE を再利用し、ATOK core の独自 ABI を直接再実装する範囲を避ける。必要なホスト機能の範囲は未確定であり、極小の shim で済むとは見積もらない。

最初はGUIやIPCを付けず、キー列を受け取り preedit・lookup・commit をログに出すCLIを作る。

1. Linux i386 実行環境で依存を解決し、ATOK LEをロードする。up2 の core/de 更新を反映した構成を使う。
2. `if_GetIfInfo` からメソッド表を取得し、IF → desktop → session を初期化する。
3. メモリ管理、辞書・設定のファイルアクセス、出力命令の処理を実装する。
4. 「nihongo → Space → Enter」を送り、未確定文字列・候補・確定文字列を取得する。AUXなしの標準候補経路を確認する。
5. 候補移動、focus/reset、複数セッション、学習保存・再起動を確認する。
6. 一往復の変換が安定したら、IPCと IBus/Fcitx5 側を実装する。

### クラッシュの切り分けと復旧

iiimd は同じプロセス内で ATOK LE と変換ライブラリをロードする。そのため、ログに iiimd のクラッシュと記録されても、原因が IIIMF 本体か ATOK バイナリかはプロセス名だけでは区別できない。コアダンプのバックトレース、命令位置とロード済みライブラリを確認する必要がある。再ログインが必要となる理由も未確認。

新ホストでも ATOK 側の不具合は残り得るが、ホストをフロントエンドから別プロセスに分離すれば、障害検出と復旧を制御できる。クラッシュ原因がホストか ATOK かにかかわらず、フロントエンドを存続させて次の処理を行う設計とする。

- プロセス終了・IPC切断を検出する。ハングには応答タイムアウトを設ける。
- 未確定文字列・候補表示をクリアし、旧セッションと処理中の要求を破棄する。
- ホストを再起動して新しいセッションを作り、次の入力から再開する。
- 頻繁に落ちる場合は再試行間隔と回数を制限し、無限再起動を防ぐ。

変換途中の状態は失われる。落ちる直前のキーや未完了要求は自動再送しない。確定通知の送達状況が不明な場合、再送で文字が二重入力になる可能性がある。IPCには要求IDとホスト起動世代を持たせ、再起動前の応答が新しいセッションへ混ざらないようにする。

学習・辞書への書き込み途中のクラッシュによる影響は別途検証する。再起動できることと、保存データが無傷であることは別の検証項目。異常終了後の再起動・再接続も試作の確認対象に含める。

## 比較・診断用の代替案：iiimd を残すブリッジ

```text
IBus engine / Fcitx5 addon (64bit)
    │ libiiimcf (64bitでソースからビルド) + IIIMP
    ▼
iiimd + atokx3.so + ATOK core (32bit Linux)
```

IIIMF の GTK モジュールや iiimx は新しいアプリ側には不要。古いサーバを裏側に残せばよい。別途独自の32/64bit IPCを発明する必要も、初回から LE ホスト全体を再実装する必要もない。libiiimcf の近代環境でのビルドは未検証なので、必要ならクライアントも32bit helper に分ける。

公開クライアントAPIは `source/trunk/include/iiimcf.h` にあり、キー送信、focus、変換ON/OFF、preedit、lookup、commit、AUX を扱える。`lib/iiimcf/test/check/sendkey1.c` と `common.c` にGUIなしでキーを送り表示状態を取得する例もある。

Fcitx5側ではキー処理・preedit・候補一覧を input method addon に実装する形になる。公式資料: https://fcitx-im.org/wiki/Develop_an_simple_input_method

次の検証は Linux i386 実行環境で行う。

1. 同梱 iiimd と ATOK LE をロードできるか確認する。up2 の core/de と server 更新を反映した構成で進める。
2. libiiimcf のサンプルをベースに、ATOKを明示選択して「nihongo → Space → Enter」を送り、preedit・候補・commit をログへ出す。
3. ATOK AUX をロードしないクライアントで標準候補が得られるか、候補の移動と確定ができるか確認する。
4. 学習保存・再起動・複数コンテキスト・focus 切り替えを確認する。
5. この一往復が通ってから IBus/Fcitx5 の UI/API へ接続する。

これは現在の本命ではなく、既存サーバを安定して動かせる環境がある場合の比較・診断手段として残す。新ホストと同じキー列に対する出力を比較できれば、互換実装の確認に役立つ。

## アップデータの位置づけ

本体に含まれるソースは `iiimf-trunk_r3104-js3.src.tar.gz`。引用された js1 より新しい。ソース配布は upstream tarball と JustSystems のパッチ、32/64bit の spec からなる。makeだけで製品全体がソースからビルドできるわけではなく、ATOKはバイナリ。

up2 の ATOK tarball は core/de と一部 AUX UI 等を更新し、LE `atokx3.so` 自体は含まない。IIIMF server更新と `permitotheruser.patch`, `unload_aux.patch` もある。README の更新日は2009-03-03。GTK周りの差分と、サーバ／エンジン境界の調査は分けて扱える。

## この調査が示していないこと

実際の文字変換、現在のディストリビューションでの実行可否、全機能の互換性は未確認。個人利用でのライセンス上の可否は本調査の判定対象外。構造的な実現余地と、実装着手時の最短の検証経路を確認した段階。

## 追加調査：LinuxでのLEロード・IF初期化（2026-10-03）

この節以降はLinux実測。冒頭のDarwin／未実行という記述は予備調査時点のもの。

### 実行環境と検証方法

- 現在のホストは Ubuntu 24.04.4 LTS、Linux x86_64。`gcc -m32` でコンパイルと実行ができ、ポインタ幅4byteを確認した。32bitローダー・libc・libstdc++が既にあるため、追加インストールはしていない。
- `probe/le_probe.c` は同梱 `include/iml/SunIM.h` と `iml_fop.h` を使う診断プログラム。`probe/run_probe.py` で既存の `python:3.11-slim` イメージを使った使い捨てコンテナ内で実行。ネットワークなし、非root、capabilityなし、ワークスペースと製品ファイルはread-only、書き込みは一時領域のみ。製品インストーラ、既存iiimd、既存デスクトップIM設定は変更・起動していない。
- `probe/runtime/opt/atokx3/lib/server/` に本体のserverライブラリをコピーし、up2のcore/deのみ重ねた。原本の `root/`、`update/`、既存 `opt/` は変更していない。新LEホストの検証なのでup2のiiimdは使用しない。

### ロード可否：遅延解決では成功、即時解決では失敗

`probe/lazy.log`：`dlopen(RTLD_LAZY)` → `dlsym("if_GetIfInfo")` → メソッド表取得まで成功。IF versionは `1.2`、`IF_NEED_THREAD_LOCK=1`。構造体サイズは `IMArg=8`、`iml_if_t=96`、`iml_desktop_t=60`、`iml_methods_t=116`。`iml_if_t` の `m`、`nsc_get_function`、`m_wrapper` のoffsetはそれぞれ12、60、92byte（今回のヘッダ・ビルド条件）。全構造体のABI一致をこれだけで保証するものではない。

`probe/now.log`：`dlopen(RTLD_NOW)` は以下のシンボルが未解決で失敗（終了コード3）。

```text
_ZN16CAtokAapBasicMng22GRP_Homonym_GetDicDataEP24_IMAuxDrawCallbackStructS1_
CAtokAapBasicMng::GRP_Homonym_GetDicData(_IMAuxDrawCallbackStruct*, _IMAuxDrawCallbackStruct*)
```

元のIIIMFローダーも `RTLD_LAZY` を使う。したがって即時解決の失敗は基本入力の不可能を意味しないが、該当AUX経路が実行されれば問題になり得る。解決元と呼び出し条件は引き続き未確認。

### IF初期化に必要なのは新しいFOP表

LEの `Nsio_GetNsioCfFile` を逆アセンブルすると、`iml_if_t.nsc_get_function`（offset60）から `_fopc_create`、`_fopc_free`、`_fop_basicfopset` を取得する。実測ログでも同じ3件を確認した。必要な表の型は **`include/iml/iml_fop.h` の `iml_fop_basic_fopset_t`**。`SunIMMthd.h` 内の古い `iml_nsc_basic_fioset_t` とは順序・型が違うため、そちらだけを実装しても互換にならない。

参考実装は `iiimsf/lib/iml/fop.c:2092–2215`、ローカルファイルbackendは `fop_file.c`。新FOPのcontext typeはLE=0、desktop=1で、旧ヘッダのenumとは異なる。診断プログラムでは公開FOP型に沿ったローカルPOSIX操作表と、簡易contextを用意した（本番用のnamespace制御ではない）。

### OpenIFは成功。ただしプロセス終了時にクラッシュ

初回の `probe/open.log`、`probe/close.log` では、server.cf未配置でも `OpenIF=1` を取得し、明示的な `CloseIF` も1を返した。これはIF段階のみの結果であり、desktop/sessionや辞書を使った変換成功を意味しない。

どちらもその後のプロセス終了時にSIGSEGV（終了コード139）になった。バックトレースは以下の経路を示す。

```text
LEの終了処理 → CLoaded::~CLoaded → Cmdl_AllForceClose → dlclose → glibcローダー
```

`Cmdl_AllForceClose`（LE offset `0x82b1c`）は、同じライブラリハンドルに対し `dlclose` が0を返す間、繰り返し `dlclose` する命令列を持つ（`0x82b60–0x82b70`）。参照数を使い切った後も無効になったハンドルを渡す構造で、現代glibcでの終了時クラッシュの有力な原因候補。これは新しい診断ホストで再現した **ATOK LE内の終了経路** の問題であり、ユーザー報告の入力中のiiimdクラッシュと同一原因とはまだ言えない。`CloseIF` を呼ばない場合にも再現した。

この終了処理を避けることと、辞書・学習を正常保存することは別問題。今後、通常のdesktop/session終了と保存処理を確認したうえで、LEをアンロードしない別プロセス設計などを検討する。現段階で安易な `dlclose` stubやバイナリ書き換えはしていない。

### desktop/session初期化と辞書アクセスも成功

その後、コンテナに本体の `/opt/atokx3` と `/etc/opt/atokx3` をread-onlyで配置し、serverライブラリだけをup2適用コピーで置換した。コンテナ専用の `probe` ユーザー（uid1000、home=/tmp）を定義し、`/var/lib/iiim/le/atokx3` にuid1000所有の使い捨てtmpfsを用意した。これはホストのユーザー辞書や設定を使わない完全に新規の検証データ。

- `probe/desktop.log`：書き込み用var領域をまだ用意していない段階でも `OpenDesktop=1`、`CloseDesktop=1` を取得。ただし設定・履歴のopenはENOENTだったため、これだけで十分な初期化とは判断しなかった。
- `probe/session.log`：書き込み用var領域を配置した後、`OpenIF=1` → `OpenDesktop=1` → `CreateSC=1` → `DestroySC=1` → `CloseDesktop=1` を取得。標準辞書 `atok20.dic` 等、スタイル `atok20.sty`、電子辞典関連ファイルのopen成功も確認した。
- 初回desktop作成時、LE自身が `/opt/atokx3/share/original/` の設定・スタイルを読み込み、`/var/lib/iiim/le/atokx3/users/probe/` にユーザー設定・辞書類を生成した。ユーザー情報と書き込み可能なvar領域が必要で、`HOME` だけでは保存先を切り替えられない。

命令生成・メモリ管理・wrapperは同梱の `SunIMSubr.c`、`SunIMSubr2.c`、`IMUtil.c` をそのままコンパイルして利用した。診断ホスト側はFOP、命令のログ出力、lookup-startへの簡易応答を担当する。remote listenerは無効、getvalueはNULL、setvalueはログのみ。全ホスト機能を実装したわけではない。sessionのpreedit/statusキャッシュ初期化は `SunIM.c:576–626` を参照した。

### 実際の基本変換と標準候補取得を確認

**基本変換は実測で成功した。** 以下はすべて既存iiimd・libiiimcfを使わず、新しい32bit診断ホストからLE ABI経由で行った。

| 検証ログ | キー列 | 観測した出力 |
|---|---|---|
| `probe/convert-basic.log` | `nihongo → Space → Enter` | preeditが「日本語」、commitが「日本語」 |
| `probe/convert.log` | `nihongo → Space → Space → Enter` | 標準lookupに「日本語」「にほんご」、ラベル1/2、current=1。commitは「にほんご」 |
| `probe/convert-select.log` | 上記2回Spaceの後に `Up → Enter` | Up（keyCode=38, keyChar=0）でcurrentは1のまま、commitは「にほんご」。矢印での選択は未成立 |
| `probe/convert-cycle.log` | `nihongo → Space → Space → Space → Enter` | 3回目のSpaceでlookup currentは1→0へ変化するが、commitは「にほんご」のまま。不一致の原因は未解明 |

実行手順は、`SetSCFocus` → `SetSCValues(SC_TRIGGER_ON_NOTIFY)` → `SendEvent(IM_EventKeyList)`。英字は `IM_VK_*` の大文字keyCodeと小文字keyChar、Spaceは32/32、Enterは10/10を送信した。`SC_TRIGGER_ON_NOTIFY` で `IMM_SET_STATUS` の変換ON（1）を受け取った。

preeditは **全文ではなく変更範囲つきの差分** として出る。「nihongo」入力中は `ｎ`、`に`、`ｈ`、`ほ`、`ｎ`、`んｇ`、`ご` という変更文字列と `chg_first`／`chg_length` を受信した。将来のフロントエンドはこれを蓄積して全文を再構成する必要がある。

2回目のSpaceで `IMM_LOOKUP_START`（reply required）と `IMM_LOOKUP_DRAW` を受け取った。候補文字列・ラベル・現在位置を公開型から読み取れる。診断側のlookup-start応答は `whoIsMaster=IMIsMaster`、`CBPreference=IMPreference` とした。これは最小の試験応答であり、候補選択の互換性まで確認したものではない。

ATOKのAUXクライアント／UIはロードせず、AUXイベントも送信していない。この条件で標準候補が実際に出ることを確認した。一方でfocus時に `IMM_AUX_START_2` 自体は出るため、「AUX命令が一切出ない」という意味ではない。静的には `SetEnableAtokAux` の呼び出しが `CAtokAapGenericMng::SVL_IAm` にあることも確認した（`evidence/atokx3-disassembly.txt:38914–38959`）。

全変換試験はcommit取得・`DestroySC`・`CloseDesktop` まで進んだ後、前述の終了処理でSIGSEGV／終了コード139になった。**変換出力の成功と、プログラム全体が正常終了・安定動作することは区別する。** 未定義AUXシンボルによる実行時エラーは今回の基本入力経路では出なかった。

### 再現方法と保存物

ワークスペース直下で実行する。既存の32bit開発環境、Docker、およびローカルにある `python:3.11-slim` イメージが必要。イメージpullやシステムパッケージ追加は行わない。

```sh
sh investigation/probe/build_probe.sh
python3 investigation/probe/run_probe.py lazy
python3 investigation/probe/run_probe.py now
python3 investigation/probe/run_probe.py session
python3 investigation/probe/run_probe.py convert-basic
python3 investigation/probe/run_probe.py convert
python3 investigation/probe/run_probe.py convert-select
python3 investigation/probe/run_probe.py convert-cycle
```

`now` の終了コード3、IF初期化後の試験の終了コード139は現在の未解決問題をそのまま残したもの。実行ごとの全文ログは `probe/<mode>.log` に保存し、同じmodeの再実行ではそのログを置換する。生成するユーザーデータはコンテナ削除とともに消えるため、現段階では学習の永続性を評価していない。

- `probe/prepare_runtime.py`：本体serverライブラリのコピーとup2 core/de overlay。
- `probe/runtime-libraries.sha256`：コピー元の選択とSHA-256。LEは本体のものをそのまま使う。
- `probe/build_probe.sh`：公開ヘッダ・同梱IML実装と診断ホストの32bitビルド。
- `probe/le_probe.c`、`probe/run_probe.py`、`probe/passwd`：診断ホスト、隔離実行、コンテナ専用ユーザー定義。
- `probe/force-close-disassembly.txt`、`probe/create-sc-disassembly.txt`：終了処理とsession初期化の追加逆アセンブル。

### 次の優先調査（今回の実測を受けた更新）

1. **候補選択の整合性**：標準lookupのカーソル移動が実際のcommitへ反映される仕組みを調べる。まず元のIIIMFのlookup応答・キー処理と、LEの `CAtokEventKeyListMng`／`CIMLLookupMng` を比較する。UpのkeyCharやmodifierの仕様も確認する。「一覧を取得できる」だけでは候補選択完成としない。
2. **終了時クラッシュの切り分けと安全な終了**：`Cmdl_AllForceClose` の重複 `dlclose` を詳細に確認し、session/desktop終了・保存と、ライブラリの終了処理を分離する方法を検討する。別プロセスだから許容するとせず、保存データの整合性を別に試験する。
3. **反復・reset・複数session・学習保存**：変換の反復、focus切替、取消し、未消費キーの返却、保存データを残した再起動と異常終了試験。現状は1session・短い固定キー列のみで、長時間安定性は未確認。
4. これらが通ってからIPC／IBus／Fcitx5へ接続する。今回、core直接呼び出しやiiimd再利用を本命に戻す必要は見つからなかった。

## 追加調査：候補選択の整合性、終了・学習保存（2026-10-03）

前節の未解決事項を32bit診断ホストで追試した。以下は追記時点の結果であり、前節の「保存未検証」「回避策未適用」は前回時点の記録。製品バイナリは変更していない。今回は診断ホストに限定したELFシンボル介入、終了回避、専用データの永続化を追加した。

### 候補選択：標準IML表示とLEの内部表示状態の差を確認

- 新規データの対照試験 `probe/selection-fresh-control.log` では、`nihongo → Space → Enter` が引き続き「日本語」を確定する。
- `probe/selection-cycle-final.log` では、2回Spaceでcurrent=1、3回Spaceでcurrent=0になるが、Enterのcommitは「にほんご」。通常の終了処理とは無関係に再現する（明示的CloseIF後の `_Exit` で終了コード0）。
- `probe/select-number1.log`／`select-number2.log`：候補表示後の数字1/2はいずれも「にほんご」をcommitする。`trace-number1-v3.log` では数字1が新しいpreedit「１」になっており、候補ラベル1の選択ではなく通常文字入力として扱われた。
- `probe/trace-up.log`：Up=38/0はAAJ値 `0xffff` へ変換される。したがって前回のUp試験は適切な特殊キー表現ではなかった。
- `probe/trace-up-symbol.log`／`trace-down-symbol.log`：keyCharにX11 keysym `0xff52`／`0xff54` を渡すとAAJ値 `0x165`／`0x168` を取得する。しかし今回の標準lookup条件では、これでも希望する候補移動・commitの整合は成立しない。特殊キー翻訳の修正だけでは解消しない。
- `probe/select-cycle-reset.log`：3回Space後のResetSCはNULLを返した。「日本語」のcommit取得に代わる手段とは確認できなかった。

逆アセンブルとC++メソッドの診断ログから、以下を切り分けた。

1. `CUILookupMng::SetDataFinished(int)`（`0x5c194`）はAUX sessionがない分岐で `CIMLLookupMng::Start`／`Draw` を呼び、標準IML候補を直接生成する。この経路はオブジェクトoffset `0x68` に1を格納する（`0x5c311`）。
2. 一方 `CUILookupMng::IsShowing()`（`0x5ad70`）が読むのはoffset **`0x64`**。`Show(int,int)` の別経路にはそこへ1を書き込む命令がある（`0x5af65`）。診断ログでは標準候補が実際に表示された後も `IsShowing=0`、`Show(int,int)` の呼び出しは観測されない。
3. `CAtokEventKeyListMng::FeedKey`（追加逆アセンブル `probe/feed-key-disassembly.txt`）には `IsShowing` による分岐がある。今回の候補表示中のキーでもその値は0で、engine operation `0x160` に進む。`Process_KRS_CHANGED`（`0x3fdb4`）はengine packetの文字列と長さを `CCommitMng::CommitString` に渡す。少なくともホストがlookupのcurrentからcommit文字列を勝手に合成しているわけではない。

これは **標準lookupの表示状態と、候補キー処理が参照する内部状態の不一致を示す具体的な手がかり**。ただし、これだけでoffset `0x64` を強制変更すれば正しくなるとは言えない。AUXからの選択通知、callback応答、モード依存の条件などが未実装・未確認で、完成した修正はまだない。内部オブジェクト書き換えや候補文字列の直接commitは行っていない。

元のIIIMF `IIIMP_ICState.cpp:978–1044` はlookup drawのfirst/last/currentをプロトコルへ転送して応答を待ち、lookup processもindex/pageを転送する。この表示転送自体はATOKコアへの候補確定処理ではない。今回のホストは簡易lookup-start応答だけであり、元IIIMF相当の全callback往復を再現したとは主張しない。

### 終了クラッシュ：解放後の再度のdlcloseを実測

`--trace-loader` を使って公開 `dlopen`／`dlclose` を記録した。`probe/loader-unguarded.log` では、`DestroySC=1 → CloseDesktop=1 → CloseIF=1` の後、coreハンドルへのcloseが記録上の参照数 **1→0** に達し、同じハンドルへの次のcloseでglibcローダー内SIGSEGV／139となった。前回の逆アセンブルで見つけた `Cmdl_AllForceClose` の反復closeと一致する。

診断用 `--guard-dlclose` は、観測した参照数が0のハンドル（およびNULL）を実際のローダーへ渡さず **-1** を返す。正当なcloseは実行するため、全closeを成功扱いで無視するstubとは異なる。`probe/loader-guarded.log` と、NULL判定・Docker initを修正して再試験した `loader-guarded-v2.log` はどちらも終了0。core/de/config/te/rt/ae各ハンドルについて、解放済みの追加closeを拒否してループが終了した。最後のNULL closeも拒否した。

この介入結果は、今回の終了クラッシュに重複closeが関与していることを強く裏付ける。ただしこの表は公開API呼び出しの観測数にすぎず、ローダー内部の参照・依存関係を完全にモデル化していない。ハンドル再利用、未観測呼び出し、スレッド安全性、アンロード時の他オブジェクト破棄順序も未保証。**本番用の汎用dlclose修正として採用しない。** ユーザーの以前の入力中iiimdクラッシュとの同一性も未証明。

別の終了試験として、`--exit-style quick` は `UnsetSCFocus → DestroySC → CloseDesktop → CloseIF` を実行した後、LEを明示的にアンロードせず `_Exit(0)` でプロセスを終える。ELF/C++ destructorをスキップして今回の変換試験を終了0にできる。保存できるかは次項で別途確認した。これは隔離workerの候補設計であり、完全な通常終了・全資源解放を実証したものではない。

### 専用ストアで学習保存と再起動を確認

`--store NAME` により、書き込み先を **`probe/stores/NAME/` の新規検証用データ** に限定してbind mountした。実ユーザーの辞書・設定は使用していない。`probe/persistence-results.json` に各試験直後のファイルサイズ・SHA-256・結果を保存した。各ストアに38ファイル（ユーザー辞書、履歴、設定、辞書のplnk等）が生成された。

| 初回ログ → 再起動ログ | 初回の終了 | 次の起動で `nihongo → Space → Enter` |
|---|---|---|
| `persist-learn-1` → `persist-learn-2` | 2回Spaceで「にほんご」を確定、明示的lifecycle後に `_Exit`、0 | 「にほんご」をcommit、0 |
| `persist-guard-1` → `persist-guard-2` | 同じ確定、検証用closeガードで通常return、0 | 「にほんご」をcommit、0 |
| `persist-kill-v2-1` → `persist-kill-v2-2` | 同じ確定、キー列完了直後にSIGKILL、137（DestroySC前） | 「にほんご」をcommit、0 |
| `persist-callback-kill-1` → `persist-callback-kill-2` | 「にほんご」のcommit callback内でSIGKILL、137 | 「にほんご」をcommit、0 |

新規ストアの対照では最初の候補が「日本語」なので、上記は候補順位の学習が次のプロセスへ持ち越されたという行動上の証拠。ユーザー辞書 `users/probe/atok20u1.dic` は150,784byteで、各組の再起動前後で同じSHA-256を維持した。kill試験後の再起動では `atokrh.bin`／`atokch.bin` が変化したため、「全ファイルが保存済み／不変」とはしない。

注意：最初の `persist-kill-1` はDockerのnamespace PID 1がSIGKILLで終了せず、その後通常cleanupまで進んで139になった **無効な異常終了試験**。記録は残したがkill耐性の根拠に含めない。runnerに `--init` を追加してprobeをPID 1から外し、新しい別ストアで `persist-kill-v2-1`／callback試験をやり直した。実際の137と、終了APIへ進まないログを確認した。

今回言えるのは短い1単語の学習が、明示的な終了後だけでなく確定直後のプロセスkillでも残ったことまで。電源断、fsyncによる耐久性、保存write途中の中断、学習辞書全体の構造検査、長時間・大量入力、全設定の保存、複数workerによる同時アクセスは未検証。SIGKILL後に読み込めることは、任意の中断で破損しない保証ではない。

### 再現コマンド・次の焦点

ワークスペース直下で実行する。既存ログを保持したい場合は新しい `--tag` を使用し、学習試験には未使用の `--store` 名を使う（既存ストアを自動初期化しない）。

```sh
sh investigation/probe/build_probe.sh
python3 investigation/probe/run_probe.py convert --keys SPACE,SPACE,SPACE,ENTER --trace-engine --exit-style quick --tag my-cycle
python3 investigation/probe/run_probe.py convert-basic --trace-loader --exit-style normal --tag my-shutdown
python3 investigation/probe/run_probe.py convert-basic --guard-dlclose --exit-style normal --tag my-guard
python3 investigation/probe/run_probe.py convert --keys SPACE,SPACE,ENTER --exit-style quick --store my-learn --tag my-learn-first
python3 investigation/probe/run_probe.py convert --keys SPACE,ENTER --exit-style quick --store my-learn --tag my-learn-restart
python3 investigation/probe/run_probe.py convert --keys SPACE,SPACE,ENTER --abort-at after-keys --store my-kill --tag my-kill-first
python3 investigation/probe/run_probe.py convert --keys SPACE,ENTER --exit-style quick --store my-kill --tag my-kill-restart
```

次は標準lookup経路の状態（offset0x68）とShow経路の表示状態（0x64）の意味・通知経路を追い、正式なABIイベントでコアへ選択を反映できるか確認する。候補currentの変更だけを成功扱いにしない。終了方法は、今回学習を保持できた明示的lifecycle＋worker終了を有力候補としつつ、保存途中の中断・反復・reset・複数sessionと資源使用を追加検証する。IPC／IBus／Fcitx5統合は引き続き後段。

## 追加調査：実際に開いた候補一覧への選択反映（2026-10-03、続報）

ユーザーの方針に従い終了処理の調査は保留し、選択通知に集中した。入力中のIIIMFクラッシュがIIIMF起因かATOK起因かは依然未確定。またユーザーから「通常GUIでは選択文字列と確定文字列がずれた経験はない」「IIIMFからXIMへのフォールバックが影響するか」という情報を受け、最小診断ホストと通常GUIの条件差を優先して比較した。

**今回の重要な訂正：前節で見つけた0x64／0x68の差を、単純な表示フラグのバグと扱ってはいけない。候補データの取得・保持と、実際に選択可能な候補一覧を開くことは別だった。実際に開いた一覧では、既存のキー経路とAUXイベント経路の双方で、コアの選択とcommitが一致する例を確認した。**

### コアへの選択経路を特定

`CAtokAapBasicMng::SetValues`（LE `0x4b830`）はinteger_values[2]の **`0x81001001`** を `SVL_Lookup_SendEvent` に振り分ける。後者（`0x48a44`）の分岐表と命令列を確認し、次を特定した。

- AUX名：`jp.co.justsystem.atokx3.BasicAux`。
- 6個の整数：`[6, 0, 0x81001001, 0, action, ordinal]`。整数・文字列数のヘッダを含むATOK独自payload。
- `ordinal` は **全候補の通算1始まり**（ページ内の番号ではない）。LE内で1を引いてコアへ渡す。
- `action=2`：選択のみ。LEの `CommunicateEngineSC(0x336, index)` を呼び、応答を `AfterFeedKey` へ通してpreedit／候補を更新する。
- `action=1`：選択後にvirtual key `0x31b` を送って確定する。選択はpacket offset `0x100` の16bit indexを使う。

診断ホストの `AUXSELECT<N>`／`AUXCOMMIT<N>` は、公開 `IMAuxDrawCallbackStruct`／`IMInputEvent` を構築し **`if_SendEvent(IM_EventAuxSet)`** から送る。コアの関数を直接呼ばず、ATOK GUIライブラリをロードせず、LE内部のオブジェクトも書き換えない。ただしpayloadの意味は公開IIIMF ABIではなく、今回のATOKバイナリから調べた独自プロトコルである。

`probe/selection-feed-disassembly.txt` では通常数字キーも、候補一覧が開いている場合に `0x336` で選択した後 `0x31b` で確定する経路を持つ。コア側の `EngSelectCand` も `0x336`、`EngSelectCandEx` は `0x338` を使用する（`probe/core-select-disassembly.txt`）。

### 「日本語」の不一致は、開いていない候補一覧を扱っていた条件で発生

初期の追加試験では「日本語」の候補位置が0へ変わっても「にほんご」をcommitした。しかし、語を増やすと以下の差が出た（全て新規ユーザーデータ）。

| 入力と選択 | 結果 |
|---|---|
| `kanji → Space×2 → 数字1` | 「感じ」をcommit |
| `kanji → Space×2 → 数字3` | 「幹事」をcommit |
| `hashi → Space×2 → Up`（keyChar=0xff52） | 候補current=1→0、「橋」をcommit |
| `hashi → Space×3 → Enter` | current=2、「箸」をcommit |
| `kanji → Space×2 → AUXSELECT1/2/3 → Enter` | それぞれ「感じ」「漢字」「幹事」 |
| `hashi → Space×2 → AUXSELECT1/2/3 → Enter` | それぞれ「橋」「端」「箸」 |

「漢字」「箸」ではLEの `CUILookupMng::Show` が実際に呼ばれ、offset0x64が1になる。**追加の表示フラグ介入なしに通常の数字選択が機能する。** 前回の矢印問題についても、一覧が本当に開いている場合のUpは適切なX11 keysymで正常に選択できた。Downは今回希望する次候補移動を確認できておらず、全矢印の対応が完成したという意味ではない。

読み取り専用の診断ログでは、AUXSELECT1時のコア状態が「日本語」ではmode=2/submode=2、「漢字」「箸」ではmode=2/submode=7だった。`SetKohoNoExtMlData`（up2 core `0x29dec8`）は候補位置を変更して `reDispProc` を呼び、`reDispProc`（`0x29d060`）はmode/submodeが2/7のとき `JikohoDsp`、それ以外は別の再表示経路へ進む。候補位置の値だけで、どのモードでも同じ変換文字列更新が起こるわけではない。

「日本語」のSpace連打も2候補を単純に循環するものではなかった。3回Spaceではcore submode=3となり、候補current=0でもpreedit／commitは読み「にほんご」。4回目でsubmode=2に戻り、preedit／commitが「日本語」になる。この条件でlookupのcurrentだけを見て確定文字列を予測することはできない（`core-state-cycle.log`、`nihongo-spaces-4.log` 等）。モードの正式名称は断定せず、観測値として扱う。

### AUX登録で「候補データ」と「表示」の区別を実測

`--aux-identity` はGenericAuxへ最小のidentity message `[5,0,1,0,1]` を送る。LEの `SVL_IAm` がBasicAuxのsessionを登録し、AUX有効の経路へ切り替える。外部GUIを立ち上げず、必要な通知だけを観測した。完全なGUIのversion交渉、機能一覧通知、別session構成は再現していない。

BasicAuxが返す以下のメッセージは、静的な `DRW_Lookup_Show/Hide/SetPage/SetCurrent` と照合した。

| integer_values[2] | 意味 |
|---|---|
| `0x81101001` | lookupを表示 |
| `0x81101002` | lookupを非表示 |
| `0x81101003` | 候補ページデータ。**この通知自体は表示指示ではない** |
| `0x81101004` | 現在の通算ordinal／ページ内ordinalを更新 |

SetPage payloadは43 integers／19 strings。整数[4]は全候補数、[5]は通算現在位置（1始まり）、[6]は当該ページ候補数、[7]はページ内現在位置（1始まり）。strings[0..8]はページ候補、[9..17]はコメント、[18]は省略関連文字列。試験ホストは候補文字列と位置をログに出すだけで、全表示機能を実装していない。

- `probe/identity-nihongo-v2.log`：Space×2で2候補の **SetPageだけ** が来る。lookup-showは来ない。
- `probe/identity-kanji-v2.log`：39候補・9件のSetPage後に **lookup-show** が来る。候補選択後、更新と「感じ」のcommitを取得した。
- 初期の `identity-nihongo.log`／`identity-kanji.log` はビルドエラー後に旧実行ファイルを使ってしまった無効試験。identity比較の根拠は修正・ビルド成功後の `*-v2.log` と後述のregressionログに限定する。

この差は、ユーザーの「GUIで不一致を見たことがない」という情報と整合する。GUI経路では、受け取った候補データを保管することと、選択可能なウィンドウを開くことを区別する。今回の最小ホストが標準IMLの候補データを常に選択可能とみなすと、本来一覧が開いていないモードでも候補選択を送ってしまう。GUIの不具合を再現したと判断するのは早計だった。

`--lookup-bridge` でoffset0x68をIsShowingにORする試験は、まさにこの区別を失わせる。数字からコア `0x336` への通知は出せるが「日本語」のcommit不一致は直らない。`--select-ex` で `0x336→0x338` に置換する試験も直らなかった。両方とも診断用の否定例として保存し、**解決策として採用しない**。

### 実際の一覧に限って、選択・ページまたぎ・確定を確認

`--aux-visible-only` はAUXのshow/hideを独立して記録し、showを受信していない場合とhide後には選択を送らない。範囲外ordinalもホスト側で拒否する。これはsingle-sessionの診断用stateで、本番の複数session管理ではない。

- `visible-kanji-select3.log`：表示中の通算ordinal3へ選択、current通知も3、Enterで「幹事」。
- `visible-kanji-select10.log`：通算ordinal10を送ると第2ページへ移り、ページ内ordinal1が「完二」。Enterも「完二」。ページ内番号1と通算番号10を混同しない。
- `visible-kanji-toggle.log`：3→1→2の選択を繰り返し、最後に「漢字」を確定。
- `visible-kanji-commit3.log`：action1で「幹事」を選択・確定。hide後の追加選択は拒否。
- `visible-kanji-range.log`：ordinal999を拒否し、元の「漢字」を確定。
- `visible-nihongo-reject.log`：SetPageは来るがshowがないため選択を拒否。その後のEnterは表示中preeditどおり「にほんご」。無理に「日本語」をcommitさせない。

`probe/check_selection.py` に12件の新規データ回帰試験を追加し、**12/12成功**。この回帰試験は表示フラグbridge、operation置換、engine traceを使用しない。終了は前項の `_Exit` 経路を試験補助として使うだけで、終了問題の再調査はしていない。`probe/regression-*.log` に結果を保存した。

### XIMとの関係と現時点の判断

今回の一覧・確定の差は、XIMを起動せず、同じLE／同じcoreで、候補数・モードとBasicAux登録条件の違いだけで観測された。したがって **今回の診断ホストの現象を説明するためにXIMへのフォールバックを仮定する必要はない**。一方、ユーザーの実際のアプリでどの経路が選ばれているかは記録していないので、XIMの影響が一般に無いとも断定しない。

同梱ソースにも `iiimxcf/htt_xbe/src/main.cpp` の「IIIMX XIM Server」など、XIMフロントエンドがある。「XIM経由」というだけで、独立した別ATOKコアへ切り替わったことやIIIMFサーバーを使わなくなったことを意味するとは限らない。経路差を実証するには実アプリの使用モジュール、XMODIFIERS等、接続先・AUX通知を比較する必要がある。今回はGUI通常動作の故障や、入力中クラッシュの原因について結論を出していない。

### 更新した方針と再現方法

コアへの選択反映は、**実際に開いた候補一覧＋既存のAUX選択イベント** の条件では成立する。新ホストは候補キャッシュ／表示／現在位置を別管理し、候補文字列をホストで勝手にcommitしない。標準IMLのみの最小経路を唯一の正解とせず、GUIライブラリに依存しない小さなATOK AUXアダプターを有力な互換経路とする。

```sh
sh investigation/probe/build_probe.sh
python3 investigation/probe/run_probe.py convert --word kanji --keys SPACE,SPACE,3 --exit-style quick --tag my-kanji-number3
python3 investigation/probe/run_probe.py convert --word kanji --keys SPACE,SPACE,AUXSELECT10,ENTER --aux-identity --aux-visible-only --exit-style quick --tag my-aux-page2
python3 investigation/probe/run_probe.py convert --keys SPACE,SPACE,AUXSELECT1,ENTER --aux-identity --aux-visible-only --exit-style quick --tag my-cache-only
python3 investigation/probe/check_selection.py
```

残る選択関連の焦点は、完全なAUX交渉の最小要件、cancel/reset/focus変更時の一覧状態、候補属性・省略／同音語、ページ移動キー、学習後の候補順位、複数session間の状態分離。今回の12例だけで全語・全操作の完成とはしない。終了と入力中クラッシュは別課題として保留する。

## 追加調査：取消し・focus復帰・ページ移動・同一session反復（2026-10-03、続報）

終了・クラッシュはユーザー指示どおり保留し、候補操作の状態遷移を検証した。既存の隔離環境、最小BasicAux登録、表示／候補データの分離、`SendEvent` 経由の通知を引き続き使用する。内部表示フラグの変更やoperation置換は使用していない。

### 取消しは成立するが、ResetSCは空実装

- `probe/lookup-escape-trace.log`：Escape（keyCode=27、keyChar=0xff1b）はAAJ `0x11b` に翻訳される。候補一覧を開いた状態から送ると、preeditが空になり、lookup-hideが来る。次のEnterはcommitではなく `IMM_KEYPRESS` としてホストへ返却された。今回のスタイルでは **Escが変換全体を取消す**。
- `probe/lookup-escape-newword.log`／`regression-aux-escape-newword.log`：取消し後の古いAUXSELECT3を拒否し、同じsessionで `hashi` を新しく入力・変換して「箸」を確定できた。
- 一方 `probe/reset-sc-disassembly.txt` の `CAtokSessionMng::ResetSC`（LE `0x38280`）は、単にEAXを0にしてreturnする7byteの関数。**コアへのreset操作はない。**
- `lookup-reset-confirm.log`／`regression-aux-reset-noop.log` でも、ResetSCの返り値はNULL、候補一覧は表示中のまま。その後のAUXSELECT3とEnterで、reset前の変換に対する「幹事」をcommitした。前の調査でNULLを取得したのは「文字列がなく、変換が消えた」証拠ではなかった。

新ホストでResetSC=NULLを成功した取消しと解釈してUIだけ消すと、見えないコアの変換状態が残る。試験で確認できたEsc取消しと、汎用フロントエンドのreset要求の意味（未確定文字列を捨てるのか返すのか）は区別して設計する。今回LEのResetSC実装は変更していない。

### focus喪失は一覧を閉じるが、変換状態は復帰する

`probe/lookup-refocus.log`／`regression-aux-refocus.log`：

1. `kanji → Space×2` で一覧を表示。
2. `UnsetSCFocus` を呼ぶとAUX lookup-hideが来る。非表示中のAUXSELECT3はホストが拒否する。
3. `SetSCFocus` で39候補のページデータとlookup-showが再通知され、同じ一覧が復帰する。
4. 復帰後のAUXSELECT3／Enterが「幹事」をcommitする。

したがって、今回のfocus喪失は「変換を取消す」操作ではない。UIは非表示にしつつ、再focus時のページデータ・現在位置・showを処理する必要がある。`regression-aux-page-hidden.log` では非表示中のページ移動も拒否し、復帰後のページ移動を受け付けた。複数session間のfocus切替はまだ未検証で、単一sessionの往復結果に限定する。

### 明示的なAUX前後移動・ページ移動を確認

`SVL_Lookup_SendEvent` の分岐表を引き続き調べ、次のactionを実測と照合した。payloadは前節と同じ `[6,0,0x81001001,0,action,0]`。対象は表示中の一覧だけとする。

| action | 操作 | LEのvirtual key | `kanji` 初回一覧での実測 |
|---|---|---|---|
| 4 | 次候補 | `0x308` | 通算ordinal2→3、commit「幹事」 |
| 5 | 前候補 | `0x309` | ordinal2→1、commit「感じ」 |
| 6 | 次ページ | `0x33e` | ordinal10／ページ内1へ移り、数字1で「完二」 |
| 7 | 前ページ | `0x33f` | 第2ページからordinal1へ戻り、数字1で「感じ」 |

診断トークンは `AUXNEXT`、`AUXPREV`、`AUXPAGEDOWN`、`AUXPAGEUP`。通常の `IM_EventAuxSet` で送信し、core直接呼び出しはしていない。

- `lookup-page-wrap.log`／`regression-aux-page-wrap.log`：最初のページから前ページへ移ると、最終ページ（通算ordinal37、3候補）へ折り返す。そこから次ページでordinal1へ戻る。
- `lookup-last-page.log`／`regression-aux-last-page.log`：最終ページの通算ordinal39を選択・確定し、「観じ」を取得した。最終ページは9件ではないため、候補数を固定せずpayloadのpage_countを使う。
- 初期の `lookup-aux-next.log`／`lookup-aux-prev.log`／`lookup-aux-pageup.log`／`lookup-aux-pagedown.log` はトークン名の前後割当を仮置きした試験。実測で逆方向と分かったため修正した。正しい割当の根拠は **`*-v2.log` とregressionログ**。古いログは調査経過として保持する。

生のPageDown（keyCode=34、keyChar=0xff56）、PageUp（33／0xff55）も送ったが、今回のATOKスタイルでは候補ページ移動にならなかった。`lookup-page-down.log` は後続数字1で「漢」だけ、`lookup-page-up.log` は「二」だけをcommitした。数字1はその時点の候補ページの1番を選ぶ操作として一律に扱えない。既定スタイルの特殊キー機能割当を尊重し、フロントエンドの候補UIでページ移動したい場合は、確認できたAUX action6/7を使うのが現在の有力な経路。全アプリのPageUp/PageDownを無条件に置き換える方針ではない。

### 学習による候補順変更を含む同一session反復

`probe/lookup-repeat.log`／`regression-aux-repeat-learn.log` は同じsessionで次を実施した。

```text
kanji → 候補3を確定「幹事」
hashi → 候補3を確定「箸」
kanji → 候補1を確定「幹事」
```

初期の `kanji` の候補1は「感じ」だったが、学習後の候補1は「幹事」。一覧を再び開くたびに最新の候補データを使う必要があり、「ordinal1＝感じ」のような固定対応は成立しない。各確定後にhideを受け、次の変換でSetPage／showを再取得できた。

さらに **`probe/check_repeated_selection.py`** を追加し、`kanji`／`hashi` を交互に20回、同じsessionで変換・候補3を確定した。各回の現在のAUXページから選択対象文字列を取得し、commitと比較する（期待文字列を固定しない）。**20/20一致**。`probe/regression-repeat20.log` に全文を保存した。

観測したcommitは「幹事、箸、漢字、端、感じ、橋、…」と学習に応じて変わった。20回の一致は、単なる固定語列の再現ではなく、更新された候補ページとコア確定の対応を確認した結果。ただし長時間安定性、メモリ増加、複数session・並行アクセスの検査ではない。

### 回帰試験と現時点の設計上の要件

`probe/check_selection.py` を12→**24例**へ拡張し、全例成功。追加した試験はEsc取消しと未消費Enter返却、取消し後の再入力、ResetSCのno-op検出、focus往復、学習後の再変換、前後候補移動、前後ページ・折り返し、最終ページ、非表示中のページ操作拒否。ResetSCの試験がPASSなのは、空実装という観測を回帰チェックできたためであり、reset機能の完成を意味しない。

```sh
sh investigation/probe/build_probe.sh
python3 investigation/probe/check_selection.py
python3 investigation/probe/check_repeated_selection.py
python3 investigation/probe/run_probe.py convert --word kanji --keys SPACE,SPACE,UNFOCUS,AUXPAGEDOWN,FOCUS,AUXPAGEDOWN,1 --aux-identity --aux-visible-only --exit-style quick --tag my-refocus-page
```

新ホストに必要な状態管理は、少なくとも (a) 変換中のpreedit、(b) 候補キャッシュと通算／ページ内位置、(c) 一覧の表示状態、(d) focus、を分離すること。hideは取消し・focus喪失・確定のどれでも来るので、hideだけをコアresetと扱わない。選択・ページ移動の拒否条件と、学習後のキャッシュ更新も必要。

次の候補操作関連の課題は、最小AUX交渉の要件を固定すること、複数sessionへの状態分離、候補属性／同音語・省略関連payload、汎用フロントエンドreset要求への意味の対応付け。今回の診断cacheは引き続きsingle-session用で、本番アダプターとして完成してはいない。終了・入力中クラッシュは調査対象に戻していない。

## 追加調査：AUX登録とversion交渉の最小要件（2026-10-03、続報）

候補操作で必要だったBasicAux登録を、GenericAux登録、AUX一覧通知、version／機能flag交渉から切り分けた。終了・クラッシュの調査は保留のまま。隔離した新規ユーザーデータで、公開 `IM_EventAuxSet`／`IM_EventAuxGet` を使用した。

**今回の範囲での最小条件は、既存のfocus／TriggerOnに加え、BasicAuxのidentityを現在のsessionから送ること。AUX一覧通知とversion／flag交渉を省略しても、一覧表示、選択、ページ移動、確定は成立した。** ただし、通常GUI全機能や別versionの製品について不要と断定したものではない。

### 3種類のメッセージは役割が違う

送信先名は全て `jp.co.justsystem.atokx3.GenericAux`、aux_index=0とした。

| 操作 | イベント／integer payload | 設定するもの |
|---|---|---|
| BasicAux identity | AuxSet `[5,0,1,0,1]` | AUX有効化、desktopのAUX slot1に現在のsessionを登録、BasicAux開始 |
| GenericAux identity | AuxSet `[5,0,1,0,0]` | AUX有効化、slot0のsession登録。**slot1は登録しない** |
| AUX一覧通知（2件） | AuxSet `[7,2,2,0,2,0x11006,0x11006]`＋GenericAux/BasicAuxのUTF16文字列 | slot0/1の一覧version・domain名。session登録はしない |
| 交渉要求 | AuxGet `[7,0,0xff200000,42,0,0x11006,flag]`、文字列なし | 要求元sessionへ既に登録済みのAUX slotにversion／flagを記録、応答を返す |

各ヘッダの先頭はinteger数、2番目はstring数。identityの最後の値はAUX slot indexで、versionではない。slot1を指定したidentityをGenericAuxへ送る構造であり、「BasicAux宛てに何か送れば登録できる」という意味ではない。

静的根拠は `probe/aux-generic-identity-disassembly.txt`、`aux-negotiate-disassembly.txt`、`aux-version-disassembly.txt`、`aux-routing-disassembly.txt`。

- `SVL_IAm`（LE `0x4764c`）はsession／desktopを確認し、`SetEnableAtokAux`、指定slotの `SetSession`、`Start(slot)` を呼ぶ。BasicAux slot1ではdestroy状態の解除も行う。version情報を登録条件として読まない。
- `SVL_PutAuxList`（`0x47550`）は件数（最大32）を読み、先頭から各slotのversion／domain名を設定する。今回の2件リストはGenericAuxとBasicAuxだけを扱い、通常GUIの全AUXカタログを再現していない。
- `CAtokAapMng::Draw`（`0x43184`）はAUX有効状態と、対象slotに登録されたsessionの有無を確認する。今回の通常lookup通知に必要なのはこの登録で、確認した分岐では交渉version／flagを表示の条件にしていない。強制通知用引数による別分岐もあり、全AUX通知に同じ条件が必須とは断定しない。
- version setterは値0を保存せずreturn0、非0値を保存する。flag setterは0も保存する。この実装だけから「version値0が許可された互換version」と解釈してはいけない。

### 交渉はGetValues応答で、応答と状態更新を区別する

`GRQ_Negotiate` はinteger数7／string数0とpayloadヘッダ7／0を確認する。`GetValues` はcommand `0xff200000` をこの処理に振り分ける。診断ホストは `IMInputEvent.auxget.fromaux` に要求を置き、`if_SendEvent` 後にLEが設定した **`auxget.toaux` を読み、sessionのiml_delete前にログへ写す**。非同期AUX drawと同一視しない。

実測応答は次だった。

```text
integers: [7,2,0xff300000,42,0,0x11006,1]
strings:  server host name, user name
```

42は要求で指定した相関用の値で、応答へコピーされる。server側versionは0x11006、flagは1で固定して構築される。要求flagを0にしても同じ応答だった。**応答flag1は、クライアントflagとの積集合を計算した結果ではない。** bit0のGUI機能上の意味は未確定で、今回は生の0／1として比較しただけ。応答成功を「全機能の互換性を確認済み」と扱わない。

`GRP_Negotiate` はdesktopの32個のAUX slotを走査し、`GetSession()==要求元session` のものだけに `SetVersion_Negotiate` と `SetFuncFlag` を呼ぶ。一覧に名前があるだけの未登録slotには保存しない。**未登録でも応答は作る**ため、応答を受け取った事実だけではBasicAuxの交渉済みを保証しない。

この違いを、元setterを変更せず呼び通す診断traceで確認した。

| 送信順 | 保存先slot数 | 候補操作 |
|---|---:|---|
| negotiate1だけ | 0 | BasicAux表示通知なし |
| negotiate1→basic | 0（交渉した時点） | BasicAux登録後は候補操作可能だが、交渉metadataは保存されていない |
| basic→negotiate0/1 | 1 | version／flagをBasicAuxへ保存、候補操作可能 |
| generic→negotiate1 | 1 | GenericAuxにだけ保存。BasicAux表示通知なし |
| generic→basic→negotiate1 | 2 | 両方のslotに保存、候補操作可能 |
| list→negotiate1→basic | 0（交渉した時点） | 一覧通知はsession登録の代わりにならない |

したがって、候補だけの最小アダプターはBasicAux登録のみで成立するが、交渉結果も保持したい場合は **登録→交渉** の順にする。これは確認できたLEの状態更新順であり、通常GUIの実際の送信順を採取した結果ではない。

### 省略・順序比較14例の結果

`probe/check_aux_handshake.py` を追加。各例で新規データを使い、`kanji → Space×2 → AUXPAGEDOWN → 数字1` を送り、候補通知、metadata setterの呼出し数、commitを比較した。

- BasicAux登録あり：次ページの通算ordinal10へ移動し、ページ内1の「完二」をcommit。
- BasicAux登録なし：AUX showが届かないのでページ移動をホストが拒否。通常数字経路で「感じ」をcommit。これは変換不能ではなく、BasicAux経路が成立していない対照例。
- `basic` 単独、`basic,negotiate0/1`、`list,basic`、一覧・交渉の順を変えた組合せ、GenericAuxのみ等、**14/14例が期待した通知／保存／確定と一致**。
- 既存の選択・状態遷移回帰24/24、同一session反復20/20も再実行して一致を確認した。

主な結果は `probe/regression-handshake-*.log`。metadata traceは `--trace-engine` 時のみ出力し、setterの挙動は変更しない。既存のbridge／operation remapは使っていない。

注意：初期の `handshake-list.log`、`handshake-list-basic.log`、`handshake-list-basic-negotiate1.log` では一覧commandを誤って3としたため、domain文字列がcommitされた。GenericAuxの一覧commandは **2**（3は別機能）。この3つは無効な一覧交渉試験として保持し、一覧通知の根拠には使わない。修正・再ビルド後の `handshake-v2-*`、`handshake-meta-*`、`regression-handshake-*` を採用する。

### 再現と残る範囲

```sh
sh investigation/probe/build_probe.sh
python3 investigation/probe/check_aux_handshake.py
python3 investigation/probe/run_probe.py convert --word kanji --keys SPACE,SPACE,AUXPAGEDOWN,1 --aux-handshake list,basic,negotiate1 --aux-visible-only --trace-engine --exit-style quick --tag my-handshake
```

`--aux-handshake` は指定順に `basic,generic,list,negotiate0,negotiate1` を送る診断オプション。`--aux-identity` は従来どおりBasicAux identityのみ。今回の比較はfocus→TriggerOn後、文字入力前の同一sessionで実施した。入力途中でのAUXの後付け、別session上のGUI AUX所有、desktop間の分離、全version間互換、flag bitの意味、全AUX機能は未検証。

現在の結論は「通常GUIを丸ごとロードしなくても、候補操作に必要な最小登録を公開イベントで再現できる」。ただし独自payloadの境界検証、sessionごとの候補／表示状態、resetの意味付け等は本番ホストに必要。LEの各SetValuesは入力長を一律に厳格検証するわけではないため、将来のアダプターでは今回の固定長を安易に可変入力へ一般化しない。次はこの最小条件を前提に、AUX所有sessionと入力sessionの分離を調べる余地がある。終了・クラッシュは引き続き保留。

## CによるローカルAUXアダプター試作（2026-10-03）

ユーザーの承認を受け、調査コード内にあったAUX処理をCモジュールとして分離した。**`investigation/host/atok_adapter.c`／`.h`** が独立した状態管理・イベント変換部分で、既存32bit診断ホストから利用する。まだ単独workerやIPCサービスではなく、IBus/Fcitx5接続も含まない。製品LE/coreは変更せず、終了・入力中クラッシュの調査も再開していない。

### 実装した境界

- 入力sessionごとに caller-owned `atok_adapter` を持ち、focus、候補表示、通算／ページ内位置、候補文字列、preeditを分離する。モジュール自体にglobalなUI状態はない。
- 候補／preeditのUTF16文字列をコピーして所有する。LEのinstruction領域を `iml_delete` した後も参照可能。ページ置換は全候補を検証・コピーできた後に行う。
- `IMM_PREEDIT_DRAW` の `chg_first/chg_length` に従う差分適用でpreedit全体を復元する。`IMM_PREEDIT_DONE` はpreeditを空にする。
- BasicAuxのshow/hide、ページ43 integers／19 strings、current通知について固定長と範囲を検証する。候補最大9件、1文字列最大32768 UTF16単位、総候補数65535を試作の上限とした。別形式は推測せずエラー。
- 最小identityと選択／前後候補／ページ移動の `IM_EventAuxSet` を構築する。選択にはfocus・show・ページ取得・有効ordinalを要求する。
- **LEが返した `IMM_COMMIT` だけ** を出力callbackへ渡す。未消費キーも別のcallback種別で返す。候補文字列からcommitを生成しない。

要求オブジェクトは自身のinteger配列／aux構造体へのポインタを持つため、構築後に移動・コピーせず、同期 `SendEvent` 終了まで保持する。commit/key callbackのoperandは呼出し中だけ有効な借用値で、将来IPCへ非同期送信するならcallback内でコピーする必要がある。モジュールは信頼済みのローカルABIオブジェクトを受け取り、不正ポインタを含む外部wireデータを直接解析するものではない。

診断ホスト `probe/le_probe.c` はsessionポインタごとのadapterを登録するよう変更し、strict AUX要求・commit／未消費キー出力を新モジュールへ接続した。focus設定はLEのfocus呼出しより先にadapterへ伝える。session破棄後にadapterが所有する文字列を解放し登録を外す。診断registryは最大16slot・同期処理で、並行server実装ではない。非strictオプションには過去の診断用イベント経路を残してあるが、本モジュールの正式なlookup APIは非表示選択を許可しない。

### 単体試験

`host/test_adapter.c`／`test_adapter.sh` を追加し、32bit実行とnative ASan/UBSan実行の双方で成功した。

- 元の候補bufferを書き換えてもcacheが保持されること。
- 2つのadapterの候補／preedit／出力先が混ざらないこと。
- データ取得だけでは表示／選択可能にならないこと。
- focus喪失で非表示になるが変換cacheは保持され、focus復帰だけでは勝手に表示されないこと。
- header不一致、候補数超過、範囲外ordinal、不正preedit差分を拒否すること。
- 失敗したページ更新で既存cacheを部分的に上書きしないこと。
- 選択要求ではcommitが出ず、実際のcommit命令だけが出力されること。

sanitizerの検査対象は新しい純Cアダプターであり、ATOK製品コードや全ホストの安全性を保証する結果ではない。feedback／候補属性／コメント／省略文字列はまだ保存・描画していない。

### 実LEの2入力sessionで状態分離を確認

`convert-two` シナリオと **`probe/check_two_sessions.py`** を追加。1desktop上に2つの実LE sessionを作り、次を確認した（新規ユーザーデータ）。

1. Aで `kanji` の候補3を選択し「幹事」を未確定で保持、その後unfocus。
2. Bをfocus・TriggerOnし、BasicAuxをBへ登録。`hashi` の候補3を選択して「箸」を未確定で保持。
3. Aのcacheは非表示・39候補・ordinal3・preedit「幹事」。Bは表示中・9候補・ordinal3・preedit「箸」。
4. Bをunfocusし、AへfocusとBasicAux再登録。Aの一覧とpreeditが復帰し、Enterで **Aから「幹事」** をcommit。
5. Bへ戻しBasicAux再登録。Bの一覧とpreeditが復帰し、Enterで **Bから「箸」** をcommit。
6. 最後は両方のpreeditが空で、候補は非表示。

出力callbackへ渡したsessionポインタを `commit_session` として記録し、どちらのcommitかも検証した。**実LEの2session試験成功**。全文は `probe/regression-adapter-two.log`（探索時の結果は `adapter-two.log`）。

これは **shared desktop上のBasicAux所有先をfocus切替時に明示的に再登録した条件** の結果。独立した第3のAUX所有sessionから別入力sessionへ自動routingできること、複数desktopや並行アクセスの安全性を確立したものではない。汎用的なAUX所有session分離には引き続き検証の余地がある。

### 既存回帰と次の段階

新モジュールをリンクした状態で、選択・状態遷移 **24/24**、AUX登録・交渉 **14/14**、同一sessionの学習込み反復 **20/20** を再実行して成功。表示フラグbridge／operation remapは使用していない。保存済み `regression-*.log` は今回の実行結果に更新した。

```sh
sh investigation/host/test_adapter.sh
sh investigation/probe/build_probe.sh
python3 investigation/probe/check_selection.py
python3 investigation/probe/check_aux_handshake.py
python3 investigation/probe/check_repeated_selection.py
python3 investigation/probe/check_two_sessions.py
```

利用方法と制約は `host/README.md`。次に進めるなら、今回のmodule境界を維持し、LE初期化／呼出し部分を診断ログから分けたworkerと、小さなローカルIPCを作る。IPCはUTF16／UTF8の扱い、session ID、focus、候補page/current/show、commit、未消費キー、エラーを明示し、LE callbackの借用ポインタを外へ出さない設計が必要。reset要求の意味付け、候補属性、追加AUX通知、長時間運用は未完成。終了・入力中クラッシュは別課題として保留する。

## ATOK X3 Fcitx Connector：独立worker＋IPC試作（2026-10-03）

Kubuntu/Fcitx5を最終対象とする `atok-x3-fcitx-connector/` リポジトリを作成し、製品資産とソース／証跡を分離した。初期コミットは `2242ef8`。ATOKバイナリ、辞書、ユーザーデータ、配布アーカイブ、同梱IIIMFソース／ヘッダは一切収録していない。ビルド時はリポジトリ外の資産を明示的に参照する。

その上で診断ホストから、**診断interposition・internal ATOK呼出しを含まない32bit C worker** を独立させた。実装は `src/host/le_host.c`（LE初期化・session）、`local_fop.c`（local POSIX backend）、`src/worker/main.c`（dispatch）、`src/ipc/wire.c`（長さ付きframing）。既存AUXアダプターをそのまま利用する。

Unix domain socketで64bit Pythonクライアントと接続した。wireはbig-endian u32と長さ付きUTF16BEだけで、ABI構造体／pointerは渡さない。session作成／破棄、focus、キー、候補選択／ページ移動、状態取得を受け、実LE commit・未消費キー・session別snapshot・error・completionを返す。単一接続・同期処理、最大16session。focus移動時は旧sessionをunfocusし、BasicAux所有を新sessionへ登録する。TriggerOnは初回だけ。候補cacheからcommitを生成しない。

frame長は16〜1048576、versionは1のみ。各要求payloadは固定長検証後にLEへ渡す。親directoryは同UID所有かつprivate、SO_PEERCREDで同UID確認。既存socket pathは上書きしない。partial frame／長さ超過／version不一致は切断。file backendはsandboxではなく、現時点では**従来同様のfresh store隔離コンテナのみで実LEを検証**。実ユーザー設定／辞書への接続は未対応。

### 検証結果

- adapterとframingの単体試験：32bitとnative ASan/UBSan、双方PASS。framingはcoalesced frames、EOF／truncation、長さ境界、生成した1000種類の長さも検査。
- IPC越しの選択・状態遷移：**23/23 PASS**。既存24例からRESET no-op試験だけ除外し、未定義のreset APIは作らなかった。
- 同一sessionの学習込み候補／確定比較：**20/20 PASS**。
- 実LEの2session：Aに「幹事」、Bに「箸」を未確定保持し、focus往復で復帰、**それぞれ正しいsessionへcommit**。
- Esc後の選択拒否とEnter forwarding、`nihongo`の非表示cache拒否、session破棄／再作成、16session上限：PASS。
- oversized／短いframe／version不一致／partial header／partial payload：**5種類とも切断・exit=10**。
- 従来probeの24例・交渉14例・反復20回・2sessionも再実行して成功。

Up試験の最初のIPCクライアントはkeysymをkeyCodeへ入れていたため不一致となった。元probeと同じ **IIIMF keyCode=0x26／keyChar=0xff52** へ修正して一致した。Fcitx5からの汎用キー変換はまだ実装していない。これは製品側の障害を示す結果ではない。

仕様と再現手順はリポジトリの `docs/ipc-v1.md`／`README.md`。request/reply全文と状態／commitのtranscript、worker出力、試験集計は `docs/evidence/ipc-prototype/` に保存し、SHA256一覧を付けた。旧176ログと初期報告の本文は維持し、リポジトリ側のREPORTにもこの節を追記する。

次の段階は実環境のuser/config mappingとキー変換を設計し、64bit C++ Fcitx5 addonへ接続すること。IPCはまだ未安定、候補属性／status／reset／再接続／supervision／非同期frontendは未完成。長時間安定性・Kubuntu上の入力は未検証。明示的lifecycle後の `_Exit` は従来試験方式を継続しただけで、終了・入力中crashの修正ではなく、両調査は引き続き保留。

### GUI環境への移動・セッション引き継ぎ

現環境にWaylandがないとのユーザー申告を受け、Kubuntu側の新環境・新セッションで再開するため `atok-x3-fcitx-connector/docs/HANDOFF.md` を整備した。GUIなしでもworker／IPC／キー変換の単体開発は継続でき、addonのビルドにもGUIは不要。ただしFcitx5開発ライブラリは必要で、実入力・候補UI・focus・toolkit連携の確認には稼働中Fcitx5とGUI、Wayland固有経路の確認には実Wayland sessionが必要。ここではGUI設定変更やaddon実装を追加していない。

引き継ぎ文書には現状、検証結果、外部tree構造、環境依存（multilib、既存Docker image、host UID=1000）、再現手順、キー／文字列／状態の設計上の注意、次の作業、保留事項、新セッションへ貼る開始文を記載した。**IPC追加分と引き継ぎ文書は未コミット**であり、HEAD `2242ef8` のcloneだけでは移動できない。未追跡ファイルを含むworking treeとGit metadataを移すか、利用者が確認して追加コミットしてから移す。製品資産は引き続き別保管し、生成物は再ビルドする。

## Docker中心の新環境での再検証（2026-10-05）

実HEADは `893efa9`、開始時の未追跡ファイルは前の依頼で作成した `AGENTS.md`。
ホストはUbuntu 26.04.1 LTS / Linux x86_64、UID=1000、Docker Engine 29.8.2。
ホストに `/lib32` と `/usr/lib32` はなく、既存の試験用イメージもなかったため、
ホストへ依存を導入せず `tools/docker/Dockerfile` で32bit開発・実行環境を構築した。
GCC 12.2.0、Python 3.11.17、multilib、make、Git、Docker CLIをイメージ内に導入。
製品資産はbuild contextに入れず、イメージにも同梱しない。

`tools/docker/check.sh` は同じ絶対パスを共有する開発コンテナから既存runnerを実行する。
runnerに試験イメージ選択とコンテナ内32bitライブラリ利用の設定を追加し、
従来のホストライブラリmount方式も既定として保持した。
開発controllerはホストDocker socketを利用するためsandboxではないが、
実LE試験コンテナにはsocketを渡さず、network無効・製品読取専用・fresh storeを維持した。
runtimeはリポジトリ外の既存コピーへbase＋up2 core/deを準備した。

最初は全回帰試験成功後、Git不足で監査のみ失敗した。
Git追加後、native PIE ASan単体試験が断続的に終了139となり、同一バイナリでも
成功・失敗が混在した。非PIE版adapterは100回連続成功したため、単体試験の
sanitizer版のみ `-fno-pie -no-pie` に変更し、ASan/UBSanを維持した。
根本原因は未確定であり、製品／workerの障害と判断していない。

最終的に `make test probe worker check-ipc check-probe` とworking-tree監査を
コンテナ内で実行し終了コード0。adapter／wireの32bitとnative ASan/UBSanがPASS、
IPC選択23/23、学習込み反復20/20、2sessionの保持と正しいcommit先、
不正frame5種類の切断・exit=10、16session上限等を再確認した。
probeも選択24/24、AUX交渉14/14、反復20/20、2sessionがPASS。
その後native非PIE adapter／wire sanitizer版を各100回連続実行し、双方100/100 PASS。

今回のログ・transcript・イメージ情報・パッケージ版・SHA256は
`docs/evidence/docker-revalidation-2026-10-05/` に新規保存した。旧証跡は上書きしない。
再現手順は `docs/docker-testing.md`。ホストへのパッケージ導入、実ユーザーデータ接続、
GUI設定変更、Fcitx5／Wayland実入力検証は行っていない。
終了処理・入力中クラッシュの調査は引き続き保留。

## Fcitx5対象API・Dockerビルド・非同期IPC・単一context試作（2026-10-05）

利用者の依頼で、既存のDocker回帰対応と証跡を `4a1f523` に先にコミットした。
作成者情報がホストで未設定だったため、利用者の承認に基づき直前コミットと同じ
名前・メールをそのgit commitだけに指定した。global Git設定は変更していない。

ホストFcitx5は未導入でAPT候補は5.1.19-1、接続sessionはTTY。
Ubuntu 26.04の別Docker開発imageへFcitx5とcore/config/utils開発パッケージ5.1.19-1、
G++ 15.2.0、CMake 4.2.3を導入。対象ヘッダはC++20を使用する。
ホストへのパッケージ導入、Fcitx/KWin/IME設定変更は行っていない。
上流5.1.19のengine、input context、text、instance、loader APIを確認し、
新規 `src/fcitx5/`、CMake target、addon／入力メソッド定義を実装した。

IPC clientはnonblocking socketをFcitxイベントループへ登録し、1要求ずつDONEまで処理。
待機queue上限256、I/O callback budget 64KiB、connect／transaction deadline 3秒。
frame分割／結合、request ID、ERROR/DONE、UTF16文字列とcaret境界を検査する。
workerの10秒read timeoutは無入力にも作用するため、session存在中のidle時に
2秒間隔でSTATEを送る。worker／製品コードは変更していない。
切断時はqueueとUIを無効化し、DONE不明の要求の自動replay・再接続は行わない。

単一contextをworker sessionへ対応させ、focus、限定キー、panel preedit、LE commit、
未消費キーを接続。入力文字列はUTF16からUTF8へ、caretはUTF8 byte offsetへ変換。
Fcitx coreがunfocus時にclient preeditを自動commitし得るため、inline preeditは空にし、
入力パネル側だけにpreeditを表示する。commitはLE命令だけから出す。
元キーはacceptした後、LEのFORWARDで一度だけ返す。release／未対応キーも先行要求の
後へ並べる。修飾bit互換性は未検証なので修飾付きキー等はworkerへ渡さない。
弱いcontext参照とsession IDでcontext破棄後の遅延出力を拒否する。
第二contextはpass-through。frontend resetは未対応なので接続を停止する。

製品なしのCTestは通常版2/2、非PIE ASan/UBSan版2/2がPASS。
模擬workerの遅延中もイベントループtimerが動き、fragmentation/coalescing、
ID・session不一致、ERROR/DONE不整合、oversize、途中EOF、commit後DONE前のEOF、
timeout、queue上限、UTF16 surrogate／caret、private directory／socket mode検査を確認。
模擬frontendではpreedit／commit／元キー転送／第二context拒否／unfocus非確定／
reset時停止／破棄後遅延COMMITを確認。別suiteでSharedLibrary loader、factory、
入力メソッド定義を読み込めることを確認した。

初期の実LE接続ではEsc後のpreedit文字列は空だったが、空文字列から作ったFcitx Textの
pieceが残り `Text::empty()` がfalseとなって試験clientのassertが失敗した。
これは新規connectorのUI表現の問題で、空snapshotにはdefault Textを使って修正した。
製品のクラッシュと判断していない。試験用Instanceを同一processで複数作る場合の
CLI parser状態も `optind=0` で初期化し、addon全無効の条件を維持した。

その後、従来のfresh store隔離を維持した別コンテナ間で、実LE workerへの接続がPASS。
試験用Fcitx Instanceと模擬frontendからengine APIを直接呼び、`kanji`→Space×2の
preedit「漢字」と実LE commitの一致、`hashi`→Esc取消し、Enter FORWARD一度、
12秒無入力後の再入力、context破棄を確認。client終了0、worker終了0。
通常のアプリfrontendからの実入力やKubuntuの実GUI成功を確認した結果ではない。

既存CLI回帰も再実行し `make test probe worker check-ipc check-probe` と監査がPASS。
新規証跡は `docs/evidence/fcitx5-prototype-2026-10-05/`、手順と制限は
`docs/fcitx5-prototype.md`。旧証跡は上書きしていない。
今回のFcitx5実装はまだ未コミット。候補UI、複数context、キー範囲拡大、汎用reset、
focus境界の完全な順序保証、再接続・監視、実ホームへの接続は未完成。
終了処理・入力中クラッシュの調査は引き続き保留する。

## 実機試験用fresh store起動と通常設定の退避・復元手順（2026-10-05）

利用者がホストにFcitx5 5.1.19とQt/GTK frontendを導入し、KDE Wayland上の
daemon稼働を診断で確認した。`fcitx5-remote -l` は存在しないオプションだったため、
今後の手順では `-q`／`-m` を使用する。Qt built-in Wayland IMが選ばれる環境であり、
診断の環境変数警告だけを理由に全体設定を変更しない。

今回 `tools/gui/prepare.sh`、`worker.sh`／`worker.py`、`fcitx.sh` と
`docs/gui-trial.md` を追加。通常daemonを利用者が停止してからprivateな試験directoryへ
通常Fcitx設定を退避コピーし、元設定には書き込まない。一時profileとaddonを別配置する。
復旧は試験daemon／workerの停止と通常daemonの再起動。厳密な設定復元が必要な場合は
現在設定も別途退避し、試験前の有無とsymlinkを確認してからコピーする手順を記載した。
backupを自動で上書き復元しない。KWin・autostart・全体環境は変更しない。

workerはtrusted Docker controllerからsingle-use containerで起動する。network無効、
read-only rootfs、製品mount読取専用、UID=1000、fresh tmpfs、private socketと既存の
peer UID検査を維持。workerへ試験directory全体を渡さず `ipc/` だけを渡すため、
backupされた通常設定にはアクセスできない。最大30分、Ctrl+C／SIGTERMで今回の
固有container名だけを停止し、storeを破棄する。自動再起動・replayはしない。

Docker内で通常設定のある／ないfixtureを使い、private backupと元設定不変を確認。
GUIなしの配布版Fcitxで一時profile・addon検索pathを検証し、実LEへのheadless接続で
漢字確定・Esc・Enter一度だけの転送・12秒待機後入力・通常終了を確認。
使用済みdirectoryでのworker再起動も拒否する。GUI試験はnative Wayland window上の
Qt Fcitx plugin／DBus経路から始め、XWaylandとKWin protocol経路は別試験と明記した。

ホストの実設定変更、daemon停止、GUI試験はエージェント側では実施していない。
終了処理・入力中クラッシュの原因調査は引き続き保留。変更は未コミット。
追加で接続前のSIGTERM停止と時間上限停止もDocker内でPASS。
証跡は `docs/evidence/gui-trial-2026-10-05/`。既存証跡は上書きしていない。

## 実GUI初回試験の切り分け（2026-10-05）

利用者の初回試験では試験Fcitxのログに `Could not locate library libdbus.so`,
`libwayland.so`, `libxcb.so`, `libclassicui.so` 等が出ていた。原因は
`FCITX_ADDON_DIRS` がデフォルトのシステムlibrary pathを置き換え、試験addon directory
だけを検索していたこと。atokx3自体はロードされたが、通常frontend/UI addonが欠落するため
trayがUSのまま・preeditが出ない結果と整合する。worker containerも後の確認で停止済み。

`tools/gui/fcitx.sh` を修正し、`/usr/lib/*/fcitx5` のシステムaddon directoriesを
試験addonの後ろに含める。Docker headless検証でatokx3とclassicuiがloadでき、
`libdbus.so`を探索できること、profile/backup検査・実LE worker input lifecycleがPASS。
隔離containerにはsession busがないためdbus接続自体はこの試験の合格条件にしていない。
Kubuntu実機での再試験は未実施。ユーザーに現在の試験Fcitxをそのforeground端末で停止し、
古いsingle-use trialを使わず新しいdirectoryで再実行するよう依頼。

ユーザー提供の今回のtrial (`/tmp/opencode/atok-gui-rJesZ8jZ`) のlogを直接確認。
再試験ではシステムaddon群（wayland, xcb, dbus, dbusfrontend, classicui等）と
atokx3が正常にロード済み。したがって前項のaddon search path問題は修正済み。
しかし `12:58:58` に `engine.cpp:33 ATOK isolated prototype disabled: frontend reset is not implemented`
が記録され、その後worker socket/containerもなく、KEYはFcitxへ届かない状態だった。
profileのtrial copyは `DefaultIM=atokx3`。backup側profileはDefault/keyboard-usで、通常設定は別。
Fcitx logのWayland診断値はnative protocol `0`、QT_IM_MODULE空だが、これはFcitx daemon自身の
環境値であり、対象Qt processのIM module選択を証明しない。実アプリ名・起動環境は未採取。

入力途中に別Konsoleへfocusを移してfcitx5-remoteを実行すると、frontend resetが起きて
試作を無効化した可能性が高い（タイミングは一致するが確定ではない）。手順の誤りを修正し、
アプリ起動前に `fcitx5-remote -s atokx3` と `-o` を済ませ、composition中はfocusを
動かさない順に `docs/gui-trial.md` を更新した。次回はfresh trialが必要。

利用者依頼により `tools/gui/start-trial.sh` を追加。fresh profile/backup作成、worker起動、
試験Fcitx起動、atokx3 load確認、D-Bus readiness、IM選択／有効化を1コマンドで行い、
アプリ起動前の待機状態へ入る。既存Fcitx daemonがあれば拒否し、Ctrl+Cで試験processだけを
停止する。app起動自体はユーザーが別terminalで行う。`worker.sh`もexecでDocker controllerへ
置き換わりsignalを渡しやすくした。Docker内のfixture/lifecycle検証は継続PASS。

## Kubuntu実GUIでの初回変換成功（2026-10-05）

利用者より「変換できました」と報告。実機のGUI入力を初めて確認したとのこと。
現時点でアプリ名、Wayland/XWayland経路、入力シーケンス、確定結果、ログは未採取のため、
この報告だけから対応範囲をQt/GTKや全frontendへ一般化しない。試験ログはtrial directoryに
保持されるが、ユーザー設定backupや製品データは共有・収録しない。

追加報告: KDE Wayland上のKateで `kanji` → Space → Space → Enterにより「漢字」を確認。
Kate終了後にFcitxも終了したとのこと。実機変換成功は記録するが、終了理由・終了code・
crashの有無は未調査。現試験runnerはworker終了時に一時Fcitxも停止する設計で、最後の
context破棄後はSTATE heartbeatが止まりworkerがwire timeoutする可能性がある。観測だけから
製品／Fcitxのcrashとは判断しない。終了処理・crash調査は明示的な再開指示まで保留。

## UI接続・製品ツール対応の静的調査（2026-10-05）

利用者依頼で、実装を変更せず対応表を `docs/ui-mapping-investigation.md` に作成した。
HEADは `4a1f523a1839b1991260088715f8625e67675244`。既存の未コミット変更を保持した。
Fcitx5 5.1.19のCandidateList／PageableCandidateList／CandidateWord、InputPanel、
status／Action、設定APIをMCP取得した上流ヘッダで確認し、現adapter・IPCと照合した。
基本候補表示・クリック・ページ操作は既存wireから橋渡しする案が成立するが、
現在pageだけを取得するためLE駆動のpage実装と古いUI操作の拒否が必要。

外部製品clientのELF／依存／importをnetwork無効のread-only Docker内で静的確認。
PropertyAuxとDicUTAuxは32bit GTK2/X11＋libiiimp／libiiimcfに依存し、AUX Get/Setを
作るimportと、設定保存／辞書操作のAUX応答処理の名前を持つ。GUI自体を再利用できる余地と、
IIIMF通信互換を用意する必要は分けて考える。単なる起動で現workerへ接続できるという証拠はない。
BasicAuxにも製品側lookup UIがあり、「候補描画はすべてIIIMF担当」という仮説は修正が必要。
製品GUI・toolの実行、ホスト設定変更、実ユーザーデータ接続、終了／crash調査は行っていない。

## 設定GUIのQt6再実装と依存解消の工数調査（2026-10-05）

利用者依頼により `docs/qt6-settings-feasibility.md` を作成。静的調査のみ。
LE側Propertyは11組のGRP/GRQ、Commonは20組、DicUTは44組のhandlerを確認。
製品Property詳細helpは51 HTML（dindex名32件）で、6系統のシート・style／キー／roman editor等を含む。
既存逆アセンブルのGetProperty／SaveProperty／FinishSavePropertyを照合し、
設定取得・保存とは別にengineへの反映、key／roman更新、property変更通知が存在すると確認した。
応答のfield仕様、enum、実際の保存・反映成功は動的検証していない。

Qt6＋typed IPC＋32bit LE adapterで旧GTK2／IIIMF client通信を不要にする案は有望。
ただしLEを使う限りIIIMF ABIは残り、外部参照IMLの除去とABIそのものの除去は別課題。
現workerの1接続制限により設定GUIには仲介／protocol拡張が必要。
概算は基本設定MVP27〜54人日、主要設定60〜110人日、広い設定互換90〜180人日（累計）。
辞書GUIは追加60〜130人日。仕様未確定のため確約ではなく、最初の1項目実証5〜10人日で
再見積りする案を記載した。製品実行・コード変更・実データ接続・保留課題調査は行っていない。

## Fcitx候補一覧・クリック・ページ操作の実装（2026-10-05）

利用者承認により `src/fcitx5/engine.cpp/.h` にLE駆動のCandidateList／PageableCandidateListを追加。
表示はSNAPSHOTのvisibleに従い、クリックはLOOKUP action=1と通算ordinal、次／前pageは
action=6/7を送る。既存worker／IPCは変更せず、確定はLEのCOMMITだけを使用する。
ページ端のUI操作は無効化し、任意pageジャンプ・PageUp/PageDown割当・注釈は未対応。
処理待ち・古い表示世代・別context・破棄済みengine/contextのcallbackを拒否する。

Dockerの通常／ASan/UBSan suiteを実行し、一覧・部分末尾page・cursor／label、
クリック時の要求／確定順序、hide後cache非表示、preedit保持、連打・古いUIの拒否を確認。
初回の追加試験はEventLoopを複数回execしてStale file handleで失敗したため、
試験を単一event loop内の段階実行へ修正。製品終了／crash調査ではない。
fresh store実LE＋headless Fcitxで次→前→次pageを操作し、2page目の候補クリック相当から
「完二」を一度だけcommit、候補一覧hideを確認。基本変換／Esc／Enter／12秒idle回帰もPASS。
候補ウィンドウの実描画とマウスクリックは未確認。利用者向け手順を `docs/gui-trial.md` に追加。
ホストの設定・daemon操作、実データ接続、保留中の終了／crash調査は行っていない。

最終版で通常／sanitizer suiteとGUI準備・worker lifecycle回帰を再実行してPASS。
ログを新規 `docs/evidence/fcitx5-candidates-2026-10-05/` へ保存し、以前の保存証跡は上書きしない。

## 利用者による実GUI候補操作の確認（2026-10-05）

候補UI実装後、利用者から「候補ウィンドウ表示、スペースでのカーソル移動、
次のページへの遷移、クリックを確認できました」と報告を受けた。
上記4項目を実GUIでの利用者確認として記録する。今回の報告にはアプリ名・起動方法・
入力経路の再提示、クリック後の確定文字列、前ページ操作・Escの結果、ログは含まれない。

## 利用者再開指示によるGUI trial crash調査（2026-10-05）

### 確認した直接証拠

`coredumpctl`にホスト `/usr/bin/fcitx5`（Fcitx 5.1.19-1、build-id
`285dc18e13bbc65eaf8c850da1be41fbe3aa98e3`）のSIGSEGVが2件あった。
17:27:15 JST / PID 10550 / boot `dbe20bce…`、21:01:22 JST / PID 11580 /
boot `af44d431…`。両方のGDB backtrace先頭は同じ:

```text
fcitx::InputContext::frontendName() const
fcitx5/libxim.so
fcitx::Instance::postEvent(fcitx::Event&) const
fcitx::UserInterfaceManager::flush()
Fcitx event loop
```

2件目のfault PCは`frontendName()+14`の`mov 0x10(%rax),%rcx`。
不正なInputContext/vtable等を参照した形に見えるが、どこで生じたかはcoreだけで特定できない。
2つのcoreはいずれも別single-use GUI trialの`/tmp/opencode/atok-gui-…/addon/atokx3.so`
がmappingされていた。active stackにatok addon自体のframeはない。

### Docker workerとの関係

21:01:22 JSTのcoreと同じ秒に、名前`atok-gui-4871b1677adf47b2a4e93a4ede1a22e2`の
worker container taskも終了。17:27の別trialでも同じstackのcoreと同秒にworker taskが終了した。
`start-trial.sh`はFcitx／workerのどちらかが終わると残る側を停止し、`worker.py`はその際に
名前付きDocker containerをstopする。このため「FcitxとATOK起動scriptが同時終了」は、
Docker内ATOKのcrashを意味せず、FcitxのSIGSEGVを検知してwrapperがworkerを停止した結果と
整合する。少なくともFcitx本体がSIGSEGVした事実は確定。

ただしtrial directory（`/tmp`）はその後のrebootで消え、containerは`--rm`で削除済み。
そのためworkerの最終exit code／末尾logを回収できず、同時終了の因果順序を独立には確定できない。
kernel logにOOM killやworker segfaultを示す記録は見つからなかった。

### 結論と未確定点

- クラッシュしたprocessは隔離container内のATOK workerではなく、ホストのFcitx5 daemon。
- 失敗箇所はFcitx5のUI flush→XIM frontend→InputContext frontendNameで、同一署名を2回確認。
- addonは両coreでmappingされていたが、直接のfault frameではない。addonがFcitx状態を壊したか、
  Fcitx/XIM固有のlifetime bugか、別の要因かは断定できない。IIIMF／ATOKの責任とは断定しない。
- 既存trial logsはrebootで消失し、debug symbolsもなく、再現時の最後の操作・app/toolkit経路も未採取。
- 従ってcrash発生箇所とwrapperによる連鎖終了までは解明、根本原因と修正は未決着。

調査参照: `docs/evidence/fcitx5-crash-2026-10-05/README.md`。
従来のKate Wayland試験と同一条件とは断定せず、全frontend対応や長時間安定性に一般化しない。

追加報告で、候補クリック後に文書へ確定するところまで確認済みとの回答を得た。
候補表示・Spaceでのカーソル移動・次ページ遷移・クリック確定の実GUI確認が成立した。
確定文字列、重複の有無、前ページ操作、Esc、入力経路の詳細は引き続き未採取。

## 機能別拡充1: Backspace（2026-10-05）

公開SunIM.hのIM_VK_BACK_SPACE=8と既存診断経路を確認し、FcitxのBackSpaceを
IIIMF (8, 0xff08, 0)へ変換。通常／ASan/UBSan suiteとfresh store実LE試験をPASS。
実LEで`a`のpreeditをBackspaceで削除し、文書へのFORWARDやCOMMITが増えないことを確認。
GUI手順に追加。実機Backspaceは未確認。既存のreset／単一context制限は維持。

## 機能別拡充2: 矢印・ページキー・modifier（2026-10-05）

SunIM.hでキー／modifier定義を確認し、Left/Right/Down、PageUp/Down、Home/End、Delete、
F6〜F10、Shift=1/Ctrl=2/Meta=4/Alt=8への明示変換を追加。Caps/NumLockはsymbolに反映済みとし、
wire modifierには含めない。Super/Hyper/AltGr等の未確認bitはpass-through。
modifierとuppercase symbol、Ctrl+CのLE FORWARDによる元キー返却を模擬suiteで確認。
候補表示中のUp/DownとPageUp/Downは既存LOOKUP action=5/4/7/6へ対応する。
raw Down送信だけでは今回の候補cursorが動かなかったため、候補UI操作として明示的に橋渡しした。
通常／ASan/UBSan suiteとfresh store実LEのUp/Down往復・PageDown/UpをPASS。
全modifier・追加キーの実LE機能を網羅した結果ではない。実機操作は未確認。

## 機能別拡充3: 文節強調・移動・伸縮（2026-10-05）

preeditの公開IMText feedbackからdecorationをUTF16単位ごとにowned copyし、
差分置換で前後の属性も保持する。IPCをv2へ更新し、Fcitxでreverse→HighLight、
underline→Underlineへ変換。surrogate途中の属性境界は拒否。RGB／annotationは未対応。
文節伸縮自体は既存のキー送信とLEの差分応答を使う。UI側で文節を分割・確定しない。
実LEで`watashihanihongowonyuuryokushimasu`の複数文節と強調を確認。
Shift+Rightで注目を「わたしは」から「日本語を」へ移動、Shift+Leftで戻し、
Rightで「わたしはに」へ区切りを伸ばし、Leftで戻し、Space再変換とLE確定を確認した。
製品helpの標準style表も照合し、Shift左右の移動を伸縮と混同しないよう試験を修正した。
通常／ASan/UBSan suite、32bit adapter／wire、CLI回帰、fresh store実LEをPASS。
実GUIの文節操作は未確認。インラインは引き続き空。workerとaddonは同時再ビルドが必要。

## 機能別拡充4: 候補コメント（2026-10-05）

現BasicAux 19文字列形式の9+iを候補iのコメントとしてowned copyし、候補本文と同時に
transactionalに置換する。IPC v3で同数のコメントを送信し、Fcitx CandidateWord::commentに
設定する。空コメントは非表示、注釈はcommitへ含めない。末尾情報／辞典popupは対象外。
合計payloadが1MiBのwire上限を超える場合、送信bufferへ書き込む前にfail-closedする。
模擬suiteで非BMP文字を含むコメント表示、本文のみのLE確定、adapterで借用値のcopyと
不正コメントによるpage更新の拒否を検証。実LEのfresh store「kanji」は空コメントのため、
非空コメントを実LEから取得／実GUIで表示したという確認ではない。
最終版で通常／ASan/UBSan suite、adapter／wire／CLI回帰、実LEを再検証する。

### 利用者による実GUI確認（追記）

利用者から、同音語の意味・用例表示を含む候補コメント機能が実GUIで一通り動作したとの確認。
これは上記headless試験とは別の実GUI確認である。アプリ名、Wayland/XWayland/toolkit経路、
操作詳細は未採取のため、全経路・全アプリでの互換を意味しない。

### 利用者提案「対象」での同音語用例実証

`taishou`のpageコメントは空だったが、製品helpの
`at04_useful/pr_jmed_homonym_on.html`／`pr_jmed_homonym_auto.html`にEnd表示の説明があり、
標準styleのEndをfresh storeで送信するとBasicAux `0x88100003`の別通知を得た。
今回の形式は11整数／9文字列（3組の単語・意味・用例）、続いて`0x88100001`のshow。
pageコメントの9+iと同音語用例の別通知は別物であることを確認した。
adapterで同音語組をowned copy、意味と用例を改行で結合し、show中だけ完全一致する
候補本文の注釈へ対応付ける。hide／focus離脱で非表示、新pageでcacheを破棄する。
pageコメントより優先し、該当しない候補はpageコメントへ戻す。現在1〜9組の形式に限定。
実LE headlessで「対象」「対照」「対称」の非空意味・用例、Shift+Endで非表示、
Endで再表示、クリックで「対象」本文だけのCOMMITを確認。実GUI成功とは扱わない。
模擬／ASan/UBSan、32bit adapter／wire、CLI回帰も最終版でPASS。
証跡は `docs/evidence/fcitx5-keyboard-comments-2026-10-05/`。

## Inline preedit最小opt-in実験（2026-10-05）

既定動作（panel preedit、client preedit空）を維持し、試験Fcitx processに限って
`ATOK_FCITX_INLINE_PREEDIT=1`で表示先をclient preeditへ切り替える選択肢を追加した。
preedit文字列・caret・現在のreverse／underline feedbackを同じ`fcitx::Text`として渡し、
panel preeditは空にする。候補一覧は引き続きFcitx input panelに設定する。
`tools/gui/fcitx.sh`は未指定を0とし、指定値を0/1に検証して起動ログへ記録する。
ホスト設定は変更しない。

headless Fcitx模擬contextでpanel／inline両モードの表示先排他、UTF8 cursor、feedback、
LE commit／forward順序を確認。deactivate時にclient preeditが消え、合成commitが増えないことも確認。
`sh -n`、Docker通常suite・ASan/UBSan suite（`tools/docker/check-fcitx5.sh`）PASS。
実GUI／native Wayland／XWayland／Qt／GTKの動作は未確認。headless InputContextはtoolkit frontendの
commit-on-unfocus動作を再現しないため、この試験結果はfocus離脱安全性を保証しない。

利用者による次の手動確認は `docs/gui-trial.md` のInline opt-in trial手順を使用する。
入力中に別windowへfocusを移す試験はまだ行わない。reset意味付け、取消し／focus lifecycleは未解決。

### 利用者のQt6 Kate実GUI確認とfocus離脱時のtrial終了（追記）

利用者から、Qt6 Kateでinline preeditが正しく表示されたとの確認を得た。アプリは確認できたが、
Wayland/XWayland等のfrontend経路は個別に記録されていない。

focusを外した時刻のtrial証跡 `/tmp/opencode/atok-gui-9WckxKph/` を確認:

- `fcitx.log` 22:25:35.356に `frontend reset is not implemented; no synthetic cancel or commit`。
- 続いてworker containerのtaskが同秒に終了。`controller.log` は `Worker exited: 0` と記録。
- Fcitxの同じlogにSignal No.15（SIGTERM）のstackと、続くaddon／frontendの通常unloadがある。
- この時刻以降のFcitx SIGSEGV coreは`coredumpctl`にない。

`start-trial.sh`はworker process終了後に終了し、cleanupで残ったFcitxへSIGTERMを送る。
したがって今回の「focusを外すとFcitxが落ちる」はFcitxのcrashではなく、frontend resetを
未対応としてconnection abort→worker正常終了→supervisorがFcitxを停止、という保守的な試験設計の
連鎖動作と整合する。どのfrontend event順でresetが要求されたか、resetを安全に扱う実装方法は未解決。
coreがないこととSIGTERMの明示ログから、前回のSIGSEGV事例とは別の現象と判断する。

## Inline lifecycle対応表と隔離実験（2026-10-05）

利用者指示でFcitx 5.1.19とQt frontend 5.1.13（導入package版を照合）の上流タグを調査。
対応表・根拠・Kate操作手順を `docs/inline-lifecycle-investigation.md` に記載した。
Fcitx coreとQt側の自動commitの両方がDontCommitを除外することを確認した。
Qt commit/resetは同じDBus resetを送るため、reset理由をaddonへ通知されたeventだけから
取消し／focus整理へ対応付けることはできない。reset停止処理は維持した。

Docker通常／ASan/UBSan headlessでplain client preeditのcore自動commit、DontCommitでの抑止、
ClientUnfocusCommitによるclient委譲、reset→focusOutとfocusOut→resetのイベント差を実証。
既存inline/panel模擬回帰、fresh store実LE CLI回帰（Esc／focus往復／ResetSC no-op等）もPASS。
これらは実Qt GUIの動作や安全なreset代替実装の完成を意味しない。
`ATOK_FCITX_TRACE_LIFECYCLE=1`でcallbackのfrontend・event・focus・busy等を記録する
限定ログを追加（入力本文は記録しない）。実GUI操作は利用者待ち。
証跡は `docs/evidence/inline-lifecycle-2026-10-05/`。既存証跡は上書きしない。

### 利用者のKate focus操作とtrace確認

利用者は入力中／候補表示中ともfocus移動で未確定表示が消え、trial daemonとFcitxが終了すると報告。
確定後のfocus移動でも終了し、確定済み文字は残った。
22:39〜22:41の4つのfresh trial（yk7amsFW、TIcRjYbW、pnWZHT9B、y3FRI1nd）の
fcitx.log/controller.logを読み取り確認した。操作番号と各trialの対応は未採取。
全てfrontend=dbus、ClientUnfocusCommit=1、busy=0で、focus=1のresetが
deactivate/FocusOutより先に到達。最初のresetでfail-closedし、続くresetはactive=0、
その後deactivateはfocus=0。最初のpreeditBytesは6、0、9、0だった。
全trialでworker exit=0、Fcitx Signal No.15で、未対応resetによる連鎖停止を確認。
表示が空でもresetが来て停止するため、空preedit時のresetも常用化前の修正対象。
未確定表示消去は確認できたが、停止によりLE状態も失われるので安全な取消し／復帰の実証ではない。

## Reset段階1: idle時の空LE状態確認（2026-10-05）

作業順の承認を受け、active・CREATE完了・要求待ち無しのresetに限りSTATEを送って検査する処理を追加。
同sessionのSNAPSHOTでpreedit空かつ候補visible=falseを確認し、成功DONEまで受けて接続を維持する。
snapshot無し、非空preedit、表示中候補、想定外出力は停止。reset確認中の重複resetは同じSTATE確認へ集約。
KEY等は既存transaction queueでSTATEの後に直列化する。待機中reset、inactive resetは停止を維持。
この変更はLEへreset／Escを送らず、取消し成功を合成しない。

Docker通常／ASan/UBSanで空状態確認後の再入力、非空状態拒否、snapshot無し拒否、重複reset集約をPASS。
初回試験はtest context destructorがloop終了後にDESTROYをenqueueしてStale file handleを発生させた。
試験の破棄順をengine先行に修正。次のsanitizer試験は拒否snapshotで切断した際にmockのDONE送信と競合したため、
mock replyを1回の送信にまとめた。最終版で両suiteをPASS。製品のクラッシュ修正とは扱わない。
未確定reset／内部Escの検証、処理待ちresetの対応は後続段階。GUI確認は利用者待ち。

### 空resetの利用者GUI確認

利用者から、確定後focusを外しても停止せず、同じ入力欄へ戻って再入力・確定できたと報告。
未確定resetの取消し対応が完成したという確認ではない。

## Reset段階2の前提実験: 内部Esc（2026-10-05）

`tests/ipc/check_internal_escape.py`を追加しmake check-ipcへ組み込んだ。
既存worker隔離runnerで各ケースfresh store、network無効、製品mount read-onlyを維持。
空／未完ローマ字／かな読み／一回変換／候補表示／複数文節の6ケースを検査した。
未確定ありの5ケースではEsc (27,0xff1b,0)でCOMMITもFORWARDも無し、STATEでpreedit空・候補非表示。
空状態ではEscがFORWARDされ、取消し後2回目のEscも全ケースでFORWARDされた。
全ケースでその後hashiを入力・変換し、LE preeditに一致する「橋」を一度だけ確定した。

最初のrunnerはMakefileのrecipe字下げ誤りで開始前に失敗。tabに修正後Docker CLI全回帰PASS。
空／反復EscのFORWARD期待値を回帰assertとして固定した。
結論は試験style・このLE版に限る。学習／モード／全設定の副作用が無いことは保証しない。
内部Escをアプリへ転送せず、重複resetで二度送らず、LE結果を確認してから取消し完了とする必要がある。
addonの未確定reset停止は今回変更していない。次は内部操作識別と確認後再入力の模擬試験を伴う実装。

## Reset段階2: 内部取消し実装と隔離確認（2026-10-05）

利用者指示で実装から隔離確認まで実施。idle時STATEで未確定がある場合だけ内部Escを1回送信。
成功条件は取消しSNAPSHOTでpreedit空・候補非表示＋成功DONE。内部COMMIT/FORWARDはアプリへ流さず停止。
重複resetは集約し、focus離脱のFOCUS=0を内部取消し完了後へ延期する。
先行要求ありreset、完了前の新キー／activateは停止を維持し、自動replayしない。

通常／ASan/UBSan模擬で取消し成功、内部FORWARD/COMMIT拒否、非空／snapshot欠落拒否をPASS。
`--real-reset`試験とDocker runner `--reset`を追加し、fresh store実LE＋headless Fcitxで
読み・変換・候補・複数文節の4ケースから重複reset→focus離脱→取消し→focus復帰→再入力・確定をPASS。
既存CLI全回帰、実LE候補・文節・用例headless回帰もPASS。GUI操作／ホスト設定変更はしていない。
証跡 `docs/evidence/reset-cancel-2026-10-05/`。次は利用者のKateケース1/2再確認。

### 利用者による未確定resetの実GUI確認

利用者から、focusを外すと未確定文字が消去され、復帰後に再入力→確定できることを確認したとの報告。
直前のKate手動確認の続報として記録する。個々の入力中／候補表示中ケースの内訳、操作時刻、
frontend経路、ログの再提示はないため、全ケース／全frontendや即時復帰の安全性には一般化しない。
処理待ちreset・取消し完了前の入力／activateの制限は引き続き残る。

## Reset段階3: 処理待ち・即時復帰の制限解除（2026-10-05）

利用者の再開指示を受けて実装・隔離確認を実施。HEAD開始時は938d91d、作業ツリーはクリーン。
先行要求はDONEまで読み切り、client-local世代で旧COMMIT/FORWARD/SNAPSHOTとlocal key配信を遮断。
内部tag付きFOCUS=1→STATE→必要ならEscで取消しを確認し、同contextへの即時activateを受け付ける。
確認中の新キーは最大256件保持、取消し完了後にfocus同期して直列送信。reset／focus離脱／destroyで
旧待機入力を破棄する。内部COMMIT/FORWARD、非focus snapshot、不正結果、通信異常は停止・再送なし。
wire変更、ホスト設定変更、実ユーザーデータ接続、製品資産の追加はしていない。

模擬9競合ケース（CREATE/KEY、旧COMMIT/FORWARD、重複reset、確認中新キー、focus再離脱、
先行FOCUS=0、release／未対応キー、LOOKUP、heartbeat STATE）を通常／ASan/UBSanでPASS。
確認中destroy、queue上限、既存取消し異常試験と追加の非focus拒否もPASS。
fresh store実LE headless6ケースで即時focus復帰→確認中再入力→旧読みが混ざらずLE確定をPASS。
処理待ちKEY群と旧Enter COMMIT待ちも含む。CLI全回帰、従来実LE候補・文節・用例回帰もPASS。

初回headlessは従来engineTestがreset abortによるsocket切断に依存していたため、mock.waitが待ち続け、
timeout後のtest context破棄でStale file handleとなった。testのengine先行破棄とsocket close後のmock.waitへ
修正後PASS。既存Fcitx SIGSEGVの原因特定／修正とは扱わない。初回失敗ログも保存。

意味上の注意: reset前の遅延確定は破棄する。LE側で既に起きたKEY処理や学習を巻き戻すものではない。
単一contextとinline opt-inは維持し、即時復帰のKate実GUI確認は利用者待ち。
最新手順 `docs/inline-lifecycle-investigation.md`、証跡 `docs/evidence/reset-race-2026-10-05/`。

### 段階3の利用者GUI確認

最新手順の案内後、利用者から「Qt6 Kateでいけました」と成功報告を受けた。
処理待ちreset・即時focus復帰・取消し中の新入力への対応の実GUI確認として記録。
個別case内訳、操作時刻、frontendログは未採取で、全frontendや全競合条件へ一般化しない。
利用者の指示により、実装・隔離試験証跡・この成功報告をコミットする。
## PropertyAux単体起動・設定UIソースの区別（2026-10-05）

利用者の依頼でmain `c1d4281`から `investigate/propertyaux-startup` を作成。
実装は変更せず、設定GUIの単体起動をnetwork無効・read-only製品mount・非root・
fresh tmpfs・コンテナ内Xvfbで調査した。実ホーム、実辞書、ホストGUI／Fcitxには未接続。

Debian 13のi386 GTK2/Pangoと旧libpangox互換library、同梱IIIMF client/protocol libraryを
コンテナ内だけで揃えると、PropertyAuxの依存解決は成功。無引数実行でも
「ATOK プロパティ」Xウィンドウを生成し、約7秒待機した。ただし200×200で
`IsUnMapped`、IIIMF Unix socket不在・TCP9010拒否。製品configと試験passwdを追加しても
同じ結果。**プロセス起動は確認、設定画面の表示・操作・Get/Save/Finishは未確認**。

前の会話の「IIIMFに設定画面の枠がある」という説明を訂正。同梱のiiim-propertiesは
IM/status/言語切替等の共通設定、property_window.cは別エンジンの画面、sampleja4は
AUX登録と外部起動のサンプルであり、ATOK設定を自動描画する共通schemaの証拠ではない。
製品PropertyAuxのUIソースは手元のtreeでは未発見。ソースにある共通AUX通信・起動機構を
参考に、旧GUIの接続／登録／Launchを観測する方針が、再実装前の次の調査になる。

依存取得はDocker buildに限定。ホストpackage／設定、製品資産は変更なし。
バイナリ書換え・逆アセンブル、終了／入力中crashの追加調査は行っていない。
無効試験と訂正を含む詳細は `docs/evidence/propertyaux-startup-2026-10-05/README.md`。

## 旧iiimdの隔離起動・Property AUX接続（2026-10-05）

利用者の続行指示で同じ調査branchを継続。コンテナ内にserverのi386依存を追加し、
up2 iiimd/utils、本体LE、既存up2 core/de runtime overlayを使って `-user -nodaemon -d`
で起動した。network無効、read-only製品mount、UID1000、fresh HOME/store、Xvfbのみ。
既存製品ACL/authは未変更。ホストFcitx／GUI、実ホーム／辞書には接続していない。

**iiimd起動、ATOK LEロード、per-user Unix socketのlisten/accept、PropertyAuxの
接続承認とdesktop/session作成を確認。** GenericAuxからPropertyAux slot4の開始と
GETVALUES/REPLY（交渉command 0xff200000）まで通信したが、Property windowは
200×200・IsUnMappedのまま。設定取得・保存成功ではなく、接続だけで表示されない結果。

atokx3auxdを追加すると6種AUXの `--version` 検査と、BasicAuxをdomain名argv[0]で
自動起動した。追加後10秒でもProperty/Basicの名前付きwindowは非表示。
別freshコンテナでPropertyAuxのargv[0]をdomain名に変えても同じ結果。
次は通常IIIMF入力clientからのプロパティ起動操作とLaunch通知の観測を優先する。

各最終試験で36filesの新規storeが生成されたがコンテナ終了時に破棄。Save/Finish、
GUI操作、入力注入、バイナリ書換え・逆アセンブル、終了／入力中crash調査は行っていない。
詳細・限定した証跡は `docs/evidence/propertyaux-server-2026-10-05/`。

## 旧X11 client・ATOKパレットから設定画面表示成功（2026-10-05）

利用者の指摘を受け、カーネル差を主な障害と仮定せず、同じ現代ホストの隔離コンテナへ
同梱32bit iiim-xbe/xiiimpを追加。Xvfbと64bit xtermをXIM経路で接続した。
製品aux.soがauxdを `-s7` 付きで起動し、BasicAuxのパレット描画まで進んだ。

**Ctrl+F12、および別fresh試験のATOKパレットmenu→プロパティ（環境設定）から、
製品PropertyAuxを通常起動して設定画面の描画に成功。** 「ATOK プロパティ」は
720×583・IsViewable。6タブ、設定tree／controls、OK・キャンセル等を描画画像で確認。
VMや古いUbuntuを用意せず、旧ユーザー空間とX11環境で観測対象を動かせた。
前段の「単体起動では非表示」はその条件での結果として維持し、今回の成功と区別する。

2回目はhoverでmenu buttonと確認しmenu表示まで。3回目は実際に見えたproperty項目を
mnemonic rで選択して成功。表示確認後にwindowを移動して撮影、強制mapはしていない。
保存／設定変更は行っておらず、設定key/value・Save/Finishの仕様はまだ未確定。
初回の短い文字入力は不鮮明なpreedit等のため正しい変換成功とせず、設定起動と分離。

network無効、read-only製品mount、非root、fresh store。ホストFcitx／Wayland／実ユーザー
データには未接続。実装変更・逆アセンブル・終了／入力中crashの調査なし。
次は旧GUIの初回取得通信を公開IIIMPソースと比較して仕様化できる。
詳細は `docs/evidence/propertyaux-x11-2026-10-05/`。raw traceとGUI画像は外部一時領域のみ。

## fresh storeで入力方法radioをコンテナ再起動越しに確認（2026-10-06）

network無効、read-only製品mount、UID1000、Xvfbの隔離Dockerを4回起動。
他の実験storeを使わない専用の `investigation/connector-stores/
property-method-restart-20261006/` を作り、LEのuser storeだけを同じ場所へbind mountした。
各containerのiiimd、xbe、X11 clientとPropertyAuxは毎回終了・再作成し、同一storeを
引き継いだ。

1. store初回作成後、PropertyAuxの初期選択「ローマ字入力」を確認。
2. 「カナ入力」を選択しOK。PropertyAuxが閉じた後、コンテナを終了。
3. 同じstoreで新しいコンテナを起動しPropertyAuxを開くと、初期選択が
   **「カナ入力」**。radio設定がコンテナ終了を越えて保存された。
4. 同じstore上で「ローマ字入力」を選びOK。さらに別コンテナから開き直し、
   初期選択が**「ローマ字入力」**であることを確認。検証storeを元の表示値へ復元した。

よって「設定変更→保存→プロセス／コンテナ再起動→再取得→元値への復元」は画面上で実証。
まだradio項目のPropertyAux内部key／enum値をpayload上で特定しておらず、IIIMF keyCode／
keyCharを使ったカナ入力の文字挙動も未実証。raw traceにはAUX設定payloadがありうるため
一時領域 `/tmp/opencode/propertyaux-investigation/` に限り、repoへはコピーしていない。
専用storeはrepo外に残し、実ホーム・実ユーザーデータには接続していない。

## 画面・設定schemaの一括復元へ方針変更（2026-10-06）

利用者の指示で、項目ごとのGUI操作やAPI probe実装より、定義tableの探索を優先。
同梱IIIMFソースには対応UIソースが見つからず、製品treeにも外部UI resourceは未発見。
PropertyAuxのELF dynamic symbolをread-onlyで確認し、54個の `*_MainGtkTable` と
11個の末尾 `ProfItem` の表を確認（suffix違い `g_DrmSearchProfItem2` も別に存在）。
既存逆アセンブルから、描画table／設定table／画面Get・Set bindingを結合する解析起点を
特定した。実ソースの発見、schema全体の抽出、公開APIによる設定値のテキスト取得はまだ。
追加解析の対象・優先順位・欲しいCSV/JSON仕様を
`docs/propertyaux-schema-analysis-request-2026-10-06.md` に整理した。
製品原本・既存証跡は変更せず、製品実行や広範な追加逆アセンブルは行っていない。

## schema解析結果を受けたQt6実装計画（2026-10-06）

後続 `docs/propertyaux-schema-analysis-2026-10-06.md` により、12設定table・238行
（終端行含む）、54描画table・2009行、基本ページbindingの静的復元が報告された。
前節の「schema全体の抽出はまだ」はその時点の記録。特殊codec・他ページbinding・
default対・新clientでの動的往復には未確定が残る。

利用者との方針修正により、項目別API／手書き画面でなく、抽出schemaを正規化して
Qt6共通widgetからフォームを生成する計画を `docs/qt6-schema-settings-plan.md` に作成。
純正LE AUXの保存・Finishを再利用し、LE ABIは32bit worker内に残す。
汎用設定一覧を先行させ、全画面のcontrol結合や旧配置の完全復元を開始条件にしない。
APIでのテキスト往復実証→汎用worker protocol→Qt単独試験→addon仲介統合の工程を定義。
本追記は計画策定のみ。コード実装・追加実LE試験・Qt起動・ホスト変更は行っていない。

## schema正規化・Property CLI probe準備（2026-10-06、実装途中）

計画を `eb28e59` にコミット後、`tools/settings/` に正規化処理と既知ELF hash限定の
直接抽出器を追加。Docker内で54描画table・2009行を再生成した。
ProfItem CSV経由は207個のsection/key付き項目＋31個のexcluded行。
直接抽出では `g_DrmSearchProfItem2` も拾い12表241行。
解析側CSV抽出器の名前filterがこの3行を除外するため、報告の238行とは差がある。
全項目static-only・書込み不可。合成fixtureの単体試験5件はDocker内でPASS。
製品由来の生成JSONは `/tmp/opencode/propertyaux-investigation/` に限定。

既存LE probeにProperty登録とGet／Save／Finish／再Getの診断mode、専用fresh storeで
再起動・復元するcheckerを追加した。ただし本追記時点では32bit開発imageの依存取得中で、
probeのコンパイル・実LEテキスト往復は未検証。P1完了とは扱わない。
初回Docker buildは120秒timeoutで停止し、timeoutなしのbackground buildとして再開。
依存取得は開発imageのみで、製品実行試験はnetwork無効を維持する。
worker protocol／Qt画面はまだ追加していない。ホストpackage・設定・実データ変更なし。

## Property CLI／workerテキスト往復成功（2026-10-06）

32bit開発imageのビルド完了後、公開LE AUX Get／Save／Finish／GetをCLIから実行。
専用fresh store `property-d9cac75b3d5f` で初期「Ｒ漢」→変更「カナ漢」→別コンテナ
再起動「カナ漢」→復元「Ｒ漢」→さらに再起動「Ｒ漢」を全てテキストで確認した。
Get応答は7整数＋3文字列、Save／Finishは6整数・文字列なし、status[4]=1,[5]=0。
最初のcontroller実行はDocker socketのgroup指定不足で126、製品を実行していない。
既存controllerと同じsocket GIDのgroup-addを指定し成功。peer UID等は緩めていない。

workerに汎用READ(group)／APPLY(revision,changes)を追加。外部policyで許可した項目に
限定、現在s16 codec-2 enumのみ。項目ごとのAPIはない。変更なしのwire値は保存しない。
revision・再Get競合・型／index／enum・重複・余剰を検査し、保存開始後の失敗では
状態不明としてREAD必須。未確定入力中のApplyは拒否。raw AUX／Clear操作は未公開。

専用fresh store `settings-a05b2fb67a5e` の実32bit workerでも保存→再起動→復元→再起動が
PASS。不正index・範囲外値・stale revisionの負試験もPASS。
既存adapter／wire単体（32bit＋native sanitizer）と新settings合成backendのnative
ASan/UBSan、schema合成試験5件がPASS。実入力挙動・全context反映・原子性は別判定。
証跡の原本は `tools/probe/property-d9cac75b3d5f-*.log` と `build/ipc/settings-a05b2fb67a5e-*.log`。
Qt6試験用imageを準備中。Fcitx管理socket仲介は本追記時点では未実装。

## Qt6フォーム／addon管理socketの最小縦切り（2026-10-06）

P0〜P4の入力方法enumによる縦切りを実装・隔離検証した。
`tools/settings/qt_settings.py`（Qt6/PyQt6、製品library非依存）はschemaから共通comboを生成。
original／draft／保存結果を分離し、通信はQThreadで直列化。未知labelは保持し、
未検証／未取得項目は読取専用。aliasされたsection/keyは自動結合・policy書込みを拒否。
直接抽出の241行は209件＋excluded32件、重複wire keyは3組6行。codec内訳はschema仕様参照。
bool／整数／text／bit bindingや全table配置の再現は未実装、工程5以降へ残す。

addonにsame-UID private管理socketを追加。既存workerの唯一のAsyncClientへtypes8/9を
仲介し、入力要求と直列化。第二worker／第二worker接続なし。管理要求中のキーは消費拒否。
未確定入力中Applyはworkerで拒否し、この期待されるsettings errorではaddonを無効化しない。
切断時は保存要求を再送せず、明示Readでのみ管理peerを再接続する。

Qt offscreen合成試験がPASS。専用fresh store `qt-settings-de9870dc1ec0` で単独workerへの
Qtフォーム編集→Apply→復元→別worker再起動Get一致を確認した。
headless addon仲介でREAD→未確定入力中Apply拒否→取消し→変更Apply→復元Apply→focus往復→
「漢字」変換・同じcontextへのLE commitがPASS。
さらにQt→管理socket→addon→単一workerの実経路でも変更・復元後に同workerで「漢字」を確定。
fresh store `qt-settings-1fb47a986456` と別worker再起動Getで復元値一致を確認した。

再現runner `tools/docker/check-settings.sh` を追加し、全経路を再実行してPASS。
最終runnerのschema/policyは外部 `connector-settings/check-P646yhv9/`、
ログは `build/docker/settings-check-20261006-retry.log`。
限定抜粋は `docs/evidence/settings-schema-2026-10-06/`。失敗した初回CMake path違い等も
同READMEに記載し、証跡・cacheを削除せず修正した。
既存workerの23選択例と2session／20反復／不正frame回帰もPASS。
ホストpackage・通常Fcitx・実HOME・実データの変更なし。工程5の展開や実GUI試験は未実施。

追記: 最終合成試験はschema8件／Qt4件、settings backendのnative ASan/UBSanがPASS。
既知ELF hash以外を拒否する抽出器と共通validatorを採用。schema／policyの配布や
製品版同一性の署名認証を実装したものではない。実機へ持ち込む際は試験文書の制限を維持する。

追加負試験込みで統合runnerを再実行し全経路PASS。
最終ログ `build/docker/settings-check-20261006-final.log`、生成物
`investigation/connector-settings/check-XVcjQZm9/`。全named試験storeの成功往復は元値へ復元済み。

## FcitxメニューからQt6独立設定窓を起動（2026-10-06）

利用者との相談で、Fcitx設定UIへの埋込みではなく、Fcitx側のATOKメニューから独立窓を
開く方式を採用。`Engine` に `atokx3-settings` action（「ATOK設定（隔離試験）」）を追加した。
既存管理brokerが有効で、絶対パスのlauncher／schema／Pythonが利用可能な場合だけ登録する。
入力session初期化前、通信中、取得済みsnapshotに未確定入力／候補表示がある場合は起動を拒否。
引数vectorで起動し、schemaパスの空白／セミコロンをshell構文として解釈しない。

`tools/settings/launch_fcitx.py` は同UID・private socketとlockを検査し、同じ管理socketに
対する通常の二重起動を防ぐ。Qt子プロセスだけcompose／XIM無効環境で起動する。
起動先は既存 `qt_settings.py --manager-socket`。workerの追加起動・直接接続・STOPは行わない。
`tools/gui/fcitx.sh` は `ATOK_SETTINGS_SCHEMA` 指定時にtrial内の管理socketとlauncherを設定。
対応するpolicyは従来どおりworkerへ渡す。通常Fcitx／実ホーム／ユーザーデータは変更していない。

`sh tools/docker/check-fcitx5.sh` が通常版・ASan/UBSan版ともCTest 2/2 PASS。
追加action試験で登録／status areaへの配置／初期化前・通信中・未確定入力中の拒否／
未確定状態解消後の起動／管理socketのみのliteral引数を確認した。
launcherの製品非依存試験4件（lock競合・再開、private権限、symlink拒否、引数・子環境）がPASS。
テスト初回はevent loop終了後に模擬contextの破棄が要求をenqueueし `Stale file handle` で失敗。
テストの寿命順序を修正し、engineをcontextより先に破棄してPASS。
製品の終了処理／入力中クラッシュ調査を再開したものではなく、それらの修正はしていない。

Docker設定統合runnerもPASS。外部生成物 `connector-settings/check-FsQmpT4I/`。
単独Qt store `qt-settings-93f3c8c8b12c`、broker経由Qt store `qt-settings-22570c142d11` で
変更・元値復元・再起動Get一致を再確認し、同workerのheadless contextで「漢字」を確定した。
この統合試験はメニューactionからQtを実起動するend-to-end試験ではなく、action起動と
既存Qt/broker/worker経路を別々に確認したもの。最終actionの未確定guardは上のCTestで検証。
実GUIのメニュー表示・窓起動・focus復帰、Wayland／XWaylandは未検証。
専用fresh-store手順、共有してほしい値／log、通常環境の復元先を `docs/qt6-settings-trial.md` に追記。

最終コードでも設定統合runnerを再実行し全経路PASS。ログ
`build/docker/settings-menu-check-20261006.log`、外部生成物 `connector-settings/check-xa1iZHX3/`。
単独Qt store `qt-settings-1dc020ca1324`、broker経由Qt store `qt-settings-bac782b2f460` は元値へ復元済み。

## 設定trialの生成先選択を自動化（2026-10-06）

利用者が絶対パスに直した設定試験文書を保持し、`check-XXXXXXXX` の手動置換を不要にした。
`tools/gui/start-settings-trial.sh [--prepare-only]` を追加。直近の成功記録から同一directoryの
schema／policyを選び、既存の環境変数より優先して専用trialへ渡す。
`--prepare-only` は通常Fcitx稼働中でも使用可能で、GUI／trial daemonを起動しない。
引数なし実行は通常Fcitx稼働中なら拒否し、PythonのPyQt6 importを事前確認する。
ホストpackage導入・通常Fcitxの停止／置換は自動化しない。実GUI起動は利用者の手動操作。

Docker統合試験がすべて成功した後にだけ `connector-settings/last-successful.json` を原子的に更新。
`tools/settings/trial_assets.py` は生成directory名とschema／policyのSHA256を記録・検査する。
途中失敗した新しいdirectoryを更新時刻だけで選ばず、未記録／不足／改変／path逸脱を拒否。
使用可能な記録またはビルド成果物がない場合は統合Docker試験で準備し直す。
旧生成directory・既存証跡は削除しない。ソース変更後の明示再検証は従来のcheck-settingsを使う。

製品非依存Docker試験5件がPASS（成功組選択、改変・不足、途中失敗時の旧記録保持、
path逸脱／symlink、wrapperの準備専用動作・自動準備成功／失敗伝播）。shell構文検査もPASS。
実資産のDocker統合runnerを再実行しPASS、外部生成物は `connector-settings/check-xdchy49L/`。
ログは `build/docker/settings-auto-check-20261006.log`。
外部treeとrepositoryを読取専用mountしたDockerでも実生成物の `--prepare-only` 選択がPASS。
実ホストのGUI／通常Fcitx／実ユーザーデータは変更していない。

## mainのfocus/reset対応上へのrebase（2026-10-06）

利用者から設定窓へのfocus移動でtrialが停止し、mainで対応済みとの報告・rebase指示を受けた。
開始HEAD `21984a3`、対象はローカルmain `b784317`。origin/mainはfetch時点で `c1d4281` のため、
origin/mainだけではなくローカルmainのreset対応2コミットを含む先端へrebaseした。
main自体は変更していない。設定ブランチのrebase後HEADは `b1abca1`。

未コミットの設定導線・自動準備スクリプト・利用者の絶対パス文書編集は一時stash後に復元。
退避stash `4046ceef84d76e29ddd5a3b44e028b7d35a2d77b` は安全用に残した。
REPORTの両系統追記、mainのinline preedit／reset barrier／epochによる旧出力隔離と設定brokerを保持して競合解消。
管理要求はreset確認中に拒否し、epoch付きで既存入力queueへ送る。管理要求中のキー拒否はreset待機入力より優先。
設定窓起動actionもreset確認中は拒否。remoteへのforce pushはしていない。

`tools/docker/check-fcitx5.sh` の通常・ASan/UBSan CTestがPASS。
main由来のidle取消し8ケース、処理待ちreset／即時focus復帰9ケース、queue上限、
inline/panel入力、旧contextへの遅延出力遮断に加え、設定actionとlauncher／生成先選択試験もPASS。
ログ `build/docker/settings-rebase-fcitx5-20261006.log`。実GUIは自動操作していない。

最終コードのDocker設定統合runnerもPASS。外部生成物 `connector-settings/check-6WwF4AUZ/` を
成功記録へ更新し、Qt/broker/workerの設定変更・元値復元と「漢字」確定を再確認した。
さらに `check-fcitx5-real.sh --reset` の実LE headless6ケースで、reset／focus離脱／即時復帰／
再入力後の「橋」確定がPASS。ログは `build/docker/settings-rebase-integration-20261006.log` と
`build/docker/settings-rebase-reset-20261006.log`。新規GUI trialでの設定窓往復は利用者確認待ち。

## 利用者の設定窓・保存保持確認とカナ漢入力の未解決挙動（2026-10-06）

利用者が実GUIで設定画面表示、入力方法の切替・保存、設定窓の再表示後も設定が保持されることを確認。
trial／workerの再起動後の保持を確認した報告ではない。アプリ・frontend経路・版・logは未採取。
「カナ漢」へ変更して入力すると全角英字になったとの報告あり。実機は英語配列で、
英字入力とかな漢字変換の切替専用キーがなく、利用者による現時点の追加切り分けは困難。

現在の `src/fcitx5/keymap.cpp` は英字キーを英字keyCharとして送り、Kana／英数／全角半角の
専用キー対応や英語配列でのカナ入力割当は実装していない。
ただし全角英字になる原因がキー対応・LEの現在の入力モード・設定反映のいずれかは未確定。
英語配列だけを原因と断定せず、保存・再読込の成功とカナ実入力の成功を分けて記録する。
入力モード切替のLEキーイベントを隔離CLIで調べれば、実機の専用キーなしでも切り分けは可能。
本報告ではキー割当変更や実ホームへの接続は行っていない。

追加報告: カナ漢から「Ｒ漢」に戻しても全角英字入力が継続した。
入力方法enumを元に戻すだけで元の入力動作に復旧するとは言えない。
LEの現在の英字／かな漢字入力モード、既存入力sessionへの反映、設定値の再読込結果を
分けて確認する必要がある。Ｒ漢へ戻した後のRead値と、新規fresh trialでの挙動は未採取。
先の「当面Ｒ漢へ戻す」という案内は、この状態の復旧手順としては不十分だった。

追加の切り分け報告: 現在の試行では「カナ漢」へ変更してApply→Readしても設定値が「Ｒ漢」のまま。
設定窓の開閉後もローマ字入力は継続して可能。今回の試行は保存成功と扱わず、
先の全角英字入力の報告とは分ける。Apply直後のstatus／送信有無／error codeは未採取。
コード上はSave→Finish後の再Get一致を成功条件にし、不一致ならE_UNCERTAINを返す。
明示Readは画面上部のエラー表示を同期完了表示で置き換えるため、Read前のApply結果の採取が必要。
既存trialログには設定要求・結果の十分な記録がなく、今回の原因は未特定。
本確認はコードと既存ログの読取りのみで、稼働中trialの接続／設定変更や実装変更はしていない。

### 利用者による操作訂正と再確認（2026-10-06）

利用者より、Applyを押すつもりでRead/Resyncを押していたと訂正があった。
正しくApplyを押せば設定変更できることを再確認。「設定値がＲ漢のまま」という直前の報告は
未送信draftの再読込みによるもので、保存処理の不具合の根拠にはしない。
さらにカナ漢へ変更すると全角英数入力になり、Ｒ漢へ戻すとローマ字入力が再び可能になることを確認。
先の「Ｒ漢へ戻しても全角英字が継続」という報告より、この最新の再確認を現在の動作として採用する。
カナ漢の実入力は未解決で、LEの入力モードとカナ用keymapの原因切り分けはまだ行っていない。
文書の現状要約を訂正し、時系列の旧報告は残した。実装変更・再ビルド・trial操作はしていない。

### かなキー生成とFcitx/XKB再利用の調査（2026-10-06）

外部IIIMFソースの`iiimgcf/IIIMGdkEventKey.c`と
`iiimxcf/xiiimp.so/iiimp/KeyMap.c`に通常／Shift用かな対応表を確認。
英字のkeyCodeを保持し、keyCharを半角カナへ変えるクライアント側処理がある。
旧方式はHTT_GENERATES_KANAKEYとフロントエンドのカナ生成モードを使用し、
LEの「カナ漢」設定だけで自動的に有効になるとは限らない。
製品ソース／表はリポジトリへコピーしていない。

新規tmpfs・network無効・製品mount読取専用の実LE診断
`tests/ipc/check_kana_keychar.py`で、カナ漢のAキーについてASCII keyCharなら「ａ」、
半角カナkeyCharなら「ち」を確認。濁点を含む「かんじ」→「漢字」の変換・確定もPASS。
Ｒ漢へ復元してfocus往復後、ローマ字から「かんじ」の読みと変換・確定を確認。
ログは`build/docker/kana-keychar-20261006-final.log`。
先行2回の診断は復元後候補を「漢字」と固定したassertで失敗したが、再試行では
読みが正常で候補が「感じ」になったことを確認し、読みと実際のpreedit／commit一致で検証した。
これはworkerへの直接送信試験であり、Fcitxのかな入力実装／GUI成功ではない。

利用者提案を受けFcitx5 5.1.19上流`src/lib/fcitx/instance.cpp`を確認。
入力メソッド別layoutをXKBで変換し、結果をsetRawKeyで設定する既存機構がある。
connectorが使用するrawKeyは配列変換後、origKeyは変換前のキー。
ホストの`/usr/share/X11/xkb/symbols/jp`には`kana`配列があり、A位置はkana_CHI。
したがって物理キー→かなの対応表はXKBを再利用する方針が有力。
ただし現在のconnectorのmapKeyはかなkeysym未対応で、設定連動だけでは動かない。
かなkeysym→LE keyChar／keyCodeのABI変換と、Ｒ漢／カナ漢に合わせた配列選択が別途必要。
利用者の配列カスタマイズ先は通常Fcitx独自のかな表ではなくXKB symbols設定になる。
ユーザー定義配列の探索・登録、Wayland/XWaylandでのhardware keycode供給と動作は未検証。
今回のFcitx/XKB調査で実装や実機設定は変更していない。

### 標準XKBかな配列の実装（2026-10-06）

利用者依頼により、カナ漢／Ｒ漢に連動するキー経路とATOK ABI変換を追加。
Fcitx入力グループのsetGroupは配列だけでも入力メソッド再切替を通知するため、
focus/reset経路への介入やprofileの変更を避け、connector内に標準XKB `jp(kana)`を読み込む。
物理キー→かな表は持たず、XKBを使用。IIIMFソース／表のコピーはしていない。
ユーザー定義配列は利用者の指定により今回は設定・検証しない。

`src/fcitx5/kana_layout.*`でXKB hardware keycodeとShiftからかなkeysymを取得。
X11 JIS X0201かな領域を半角カナUnicodeへ変換し、同じ物理位置の標準jp(106)から
IIIMF keyCodeを決める。濁点位置はAT(512)。Ctrl/Alt/Meta等のshortcutはかなにしない。
protocol decoderはverified section/keyの設定値を識別し、Engineは成功DONE後に配列を更新。
policy有効時の初期READでも保存値を同期し、管理同期中のキーは従来同様拒否。
不確定保存、初期値同期失敗、かな配列不足、カナ漢でhardware keycode無しの場合は
入力接続を停止し、値／配列を推測して続行しない。Ｒ漢では元のfrontendキー経路に戻る。
ビルド依存libxkbcommon-devとxkb-dataは開発Dockerに追加し、ホストpackageは変更していない。

通常・ASan/UBSanの模擬試験で、保存値Ｒ漢／カナ漢それぞれの初回キーを確認。
通常kana、Shift小書き、単一levelキーのShift、濁点、shortcut、Spaceを確認。
新規tmpfs実LE＋headless addonでApply→物理T/Y/D/[→「かんじ」→「漢字」変換・確定、
Ｒ漢へのApply復元→ローマ字入力・変換・確定をPASS。
Docker設定統合suite（worker保存／再起動、Qtフォーム、broker、Qt管理後の入力）もPASS。
最新成功schema/policy生成先は外部`connector-settings/check-A156NN2O`に記録。
証跡は`docs/evidence/kana-xkb-2026-10-06/`。先行試行ログはbuild/dockerに残し上書きしていない。
稼働中trialは操作していない。新実装のGUI確認は利用者に依頼し、経路別結果は未採取。

### 標準かな配列の利用者実機確認（2026-10-06）

利用者より「かな動きました。切り分け済んだ」と成功報告。
新実装のかな入力は実機確認済みとするが、各操作の結果、Ｒ漢復帰、アプリ名、
native Wayland／XWaylandの別は今回の報告では個別に採取していない。
利用者は後でかな配列をカスタマイズする予定。現在はconnectorがjp(kana)を固定選択するため、
Fcitx側に別配列を登録するだけでは反映されず、選択対応が別途必要と案内した。
今回の対応は文書更新のみ。追加実装・実機設定変更・trial操作はしていない。

### Fcitx標準設定へのカスタムかな配列導線（2026-10-06）

利用者依頼により、ATOK製品設定用Qt窓ではなくFcitx側のconnector設定として実装。
addon／inputmethodのConfigurableを有効にし、EngineのgetConfig/setConfig/reloadConfigを追加。
`KanaKeymap`はカスタムcomplete XKB keymapの絶対パス（空欄は標準jp(kana)）。
Fcitx標準設定の`conf/atokx3.conf`へ保存し、入力グループ／システムXKBは変更しない。
ATOKの設定成功DONE／初期Readから得るカナ漢の間だけこの配列を使用し、Ｒ漢は元の経路。
カナ配列の設定からATOK本体の入力方法を変更する処理は追加していない。

独自のincludeベース雛形`data/kana-custom.xkb`と、利用者用の作成script
`tools/gui/create-kana-keymap.sh`を追加。既存ファイル／symlinkの上書きを拒否。
製品IIIMFソース／配列表はコピーしていない。雛形のみauditの個別許可へ追加し、
既存のbinary／製品資産・UTF8検査は維持。
custom keymapはregular file、最大1 MiB、NULなし、単一group、標準evdev keycodesを検証。
不正設定は保存・適用しない。未確定入力／通信／reset中も配列変更は拒否。
保存済み配列の読込失敗時はカナ漢入力を停止し、黙って標準へ戻さない。
GUI内の即時エラーダイアログは未実装で、拒否理由はログ、保存値は設定再表示で確認する。

通常／ASan/UBSanの回帰と設定保存・reload・新Engine復元、標準への復帰、
カスタム／標準×Ｒ漢／カナ漢の初回キー連動、不正／巨大／NUL／FIFO／複数group拒否をPASS。
実LE headlessのFcitx設定APIでA→かのcustom配列を保存し、ATOKカナ漢へのApply後に「か」を確認。
入力途中の配列変更拒否、かな読み「かんじ」→「漢字」確定、標準配列復元、Ｒ漢のローマ字継続もPASS。
Qt管理・worker再起動／保持・brokerを含む設定統合suiteもPASS。
最新成功schema/policyは外部`connector-settings/check-Otllhouc`。
証跡は`docs/evidence/fcitx-kana-config-2026-10-06/`。
試験は専用Fcitx config directoryを新規作成し、呼出し元の設定を読書きしない。
実機設定ツールの表示／適用とnative Wayland／XWaylandの別は利用者確認待ち。
今回も稼働中trial・実ホーム設定・ホストpackageは操作せず、version変更・commit／pushも行っていない。

### 単独symbolsファイルの読込対応（2026-10-06）

利用者よりFcitx設定画面の表示成功、絶対パスの配列指定後も保存値が空欄になると報告。
最新trial `atok-gui-rVwkt5BZ/fcitx.log`に、symbolsだけをkeymapへcompileできないエラーと
configuration rejectedを確認。保存先障害ではなく、loaderがcomplete keymapのみ対応していたため。
利用者の指定は絶対パスであり、相対パス拒否が原因ではない。
拒否理由をFcitx設定GUIに表示せず旧値を維持する点も既知の導線上の不足。

利用者依頼により単一のxkb_symbols定義を検出し、標準evdev keycodes、complete types／
compatibility、基本PCキーをメモリ内で組み合わせてcompileする処理を追加。
セクションはそのまま使用し、複数symbols定義は拒否。complete keymapの既存対応と安全検査は維持。
外部ファイルの変更・コピー・システム登録は行わない。
USのTLDE位置はJISではモードキーなので、そこへかなを割り当てた場合はIIIMF grave keyCode(192)を使う。
物理キー→かな表を追加したわけではなく、割当は引き続きXKB定義から取得する。

利用者の`/home/khiyowa/.xkb/symbols/us`を読取り専用でDockerへmountし、compile成功と
A=U+FF81、TLDE=U+FF9E、BKSL=U+FF9Bを確認。ファイル内容はrepoへコピーしていない。
通常／ASan/UBSan、symbols形式の保存・reload・新Engine復元、複数定義拒否をPASS。
模擬symbols定義の実LE headless試験で「か」＋TLDE濁点→「が」、BKSL→「ろ」、
「かんじ」→「漢字」変換・確定、Ｒ漢への復元後のローマ字入力を確認。
新addonの実GUI保存・再表示は利用者確認待ち。証跡は`docs/evidence/kana-symbols-2026-10-06/`。
稼働中trial・実機設定・利用者ファイルは変更せず、先行試行ログも残した。

### 利用者指定USかな配列の全段更新と拡張文字対応（2026-10-06）

利用者の実機ファイル編集の明示承認に基づき`~/.xkb/symbols/us`を編集。
最初に問題の4キーとAC12/BKSL aliasの衝突を訂正し、バックアップを作成。
その後全47キーの通常／Shift指定が提示されたため、再度バックアップして全段を更新。
Shift+]は利用者の追加訂正どおり長音「ー」。jp(kana)継承を外し、全47キーを明示した。
全段更新前のバックアップは`us.backup-20261006-124022-303329`。
Windows側106／kbdusの調査ではkbdusのsourceとDLLにかな表がなかったため、
今回の配置は推測したWindows互換ではなく利用者の明示指定を正とする。
利用者ファイル／Windows sourceやDLLはrepoへコピーしていない。

隔離実LEで、全角ひらがなの直接keyCharはFORWARDされる一方、全角カタカナで送ると
ヮ→ゎ、ヰ→ゐ、ヱ→ゑとなり、ヵも受け取れることを確認。
connectorはU3041〜U3096を全角カタカナへ変換して送信し、全角カタカナ／ASCII記号も
選択したXKB配列から送るよう拡張。graveとasciitildeはLE自身が｀／〜へ処理する。
Fcitxで独自に文字をcommitする処理は追加していない。

編集後の実ファイルを読取り専用Docker mountして47キー×2levelの94割当を取得し、
利用者の4段の通常／Shift指定（Shift+]訂正を含む）と全件一致を確認。
通常／ASan/UBSan回帰、隔離実LEの特殊文字読み／commit、headless addonからの
Shift F/V/BKSL/T→「ゎゐゑヵ」読み／commit、通常かな変換とＲ漢復帰をPASS。
証跡は`docs/evidence/kana-full-layout-2026-10-06/`。
既存Fcitxへの再適用や稼働中trialは操作していない。addon変更があるため新規trialが必要。
実GUIでの新配列全段確認は利用者に依頼。commit／push／version変更はしていない。

### カスタムUSかな配列の実機成功とサンプル収録（2026-10-06）

利用者より全段更新後に「動いた」と成功報告。新配列と拡張文字対応の実機動作を確認済みとする。
個別キー全件のGUI結果・アプリ名・frontend経路の内訳は今回も未採取。
利用者の明示許可により、実機配列の割当を`data/kana-us-mac.xkb`へサンプルとして収録。
名称は「USキーボードのMacかな配列互換ファイル」。コメントと表示名以外の47キーの割当は
実機ファイルと一致する。Windows版は提供せず、必要な利用者が独自配列を作成する方針。
Windows source/DLL、製品バイナリ・辞書・設定、他の利用者データは収録しない。
サンプル94割当の回帰試験と利用手順を追加。既存の設定統合・かな入力対応も利用者依頼でcommit対象とする。
version変更・tag・pushはこの依頼の範囲に含めない。

### Qt6設定試作の除去と回帰確認（2026-10-08）

利用者の選択に基づき、`feature/propertyaux-gtk2-runtime`でQt6設定画面と専用の設定API／brokerを除去した（`6d4221e`）。`main`の`0e049b0`は変更していない。後続コミットに混在するXKBかな配列対応とinline preeditを残すため、履歴から元コミットを抜かず、除去・調整コミットで対応した。過去の証跡とschema抽出・正規化ツールは保持。

Qt設定APIによるATOK入力モードの自動取得・連動もなくなるため、暫定的にFcitx側の`KanaMode`でかな配列の使用を指定する。これはATOK本体のローマ字／かな設定を変更する機能ではなく、両者を一致させる必要がある。純正PropertyAuxとの連携は未実装。

親エージェントが外部資産パスを指定して`tools/docker/check.sh`を実行し、32bit worker/probeビルド、adapter／wire通常・sanitizer、fresh storeの実LE IPC・選択23/23・内部Esc6ケース、probe選択24/24・AUX交渉14/14・反復20/20・2session試験、資産混入検査の成功を確認した。依存取得はDocker build内だけで行い、実LE試験の既存隔離条件を維持した。

既存`atok-x3-fcitx5:26.04`イメージ内で`tools/docker/run-fcitx5.sh`も再実行し、通常・ASan/UBSanのCTest各2/2、Qt設定除去検査、schema8件、かなテンプレート2件を確認した。ログは`build/docker/check.log`と`build/fcitx5/check.log`。かなの新しい手動指定経路を実LEと組み合わせた入力およびホスト実GUIは今回未検証。ホストの入力設定・実ホーム・製品原本は変更していない。

## 追加調査：PropertyAux最小GTK2ランタイム予備調査（2026-10-08）

`main` の `0e049b0` を起点とする `feature/propertyaux-gtk2-runtime` で、既存の隔離Dockerイメージを用いて PropertyAux のローダー依存を調査した。既存イメージ内の libc `2.41-12+deb13u4`、GTK2 `2.24.33-7` と pangox 補助を用い、`/lib/ld-linux.so.2 --list` で依存解決を確認した。`jsgtkext.so` は間接ロードされるため、依存列挙に含める必要がある。

これは予備調査であり、今回の GUI は起動していない。IIIMCF bridge と最小配布ランタイムは未完成。ホスト環境への変更、実ユーザーデータの利用、保存操作は行っていない。詳細と再現条件は [`../propertyaux-gtk2-runtime-investigation-2026-10-08.md`](../propertyaux-gtk2-runtime-investigation-2026-10-08.md) を参照。

## worker起動失敗のログ確認（2026-10-14）

最新の `/tmp/opencode/atok-gui-GjHSP7D5/worker.log` と直前の `atok-gui-Mjjcft1e/worker.log` は、ともに `No such image: atok-propertyaux-runtime:trixie` を記録。最新の `controller.log` の `Worker not ready` はその結果である。`docker image ls` でも指定タグは存在しない。worker本体が実行される前に、`--pull=never` のDocker起動が失敗している。必要なイメージのビルド手順は `docs/propertyaux-runtime.md` にある。今回はログとイメージ一覧のみ確認し、イメージ作成、worker再起動、ホスト設定変更は行っていない。再試験には新規trialが必要。

## PropertyAux手動試験の起動前提と未表示の確認（2026-10-14）

利用者のaux.sock欠落報告を確認。`atok-gui-VSgTrWl8`はFcitx停止・worker exit=0の終了済みtrialだった。続く`atok-gui-6HZx7FHs`では稼働中ログを確認したが、trial側と`build/fcitx5/atokx3.so`の双方に`ATOK_AUX_SOCKET`文字列がなく、旧版アドオンだった。Docker再ビルド後の`atok-gui-P8XmNTS9`ではPropertyAuxのsocket検査を通過し、次にbridge成果物3点の不足を確認。製品資産は存在しており、利用者へ`make propertyaux check-propertyaux`の隔離ビルドを案内した。

その後、利用者から実行できるが画面が出ないと報告。同trialの`propertyaux.log`は空で、Dockerのプロセス一覧では製品PropertyAuxが生存しpoll待機。読み取り専用の`/proc`確認でGTK2とbridgeのlibiiimcf.so.3／libiiimp.so.1がロードされ、launcherのpipe fdも存在することを確認した。IIIMCF初期化・bridge通信ログはまだ観測できず、GUI表示成功とは扱わない。未表示の原因は未確定。ホストの設定変更、プロセス停止、製品保存操作、終了・クラッシュ調査は行っていない。

利用者の`xwininfo`で、窓`0x120001e`（ATOK プロパティ）が200×200、`Map State: IsUnMapped`であると確認。背面の表示済み窓ではなく、生成された未表示窓である。bridge成果物にはAPI診断文字列も存在し、ログは引き続き空。既存の静的逆アセンブルでは通信初期化に`iiimcf_initialize`呼出しがあるが、実行位置は確認できていない。`/proc/11901/syscall`の読取りは権限で拒否されたため、それ以上の実行位置確認や権限の緩和は行わなかった。窓の強制mapは行っていない。

## 利用者による限定的な実環境確認と文書の範囲訂正（2026-11-24）

- 利用者から、訂正候補表示中にEndを押すと表示が閉じること、候補なし状態でEndを押すと次の候補へ進むこと、通常候補表示中に辞典を開けることを確認したとの報告があった。また、本番Fcitx設定画面と入力メソッド名「ATOK X3」が問題なさそうとの報告もあった。これは報告された個別操作の確認であり、他の操作や全体の安定性を保証しない。
- 変換／無変換キーの独立した各4択すべての動作、WaylandとXWaylandの経路別動作、context切替全般、長時間安定性は未確認。予測・校正候補の独自キー割当の有無と、変換／無変換キーの配送設定は別の機能として記載する。
- 最新監査は947 PASS。以前記録された5ファイルの監査指摘は解消済み。過去の「228/228」は2026-11-05時点の結果であり、現時点の試験数として読み替えない。
- `make test`は成功したとの報告。ただしLSanは無効で実行されており、リーク検出成功を意味しない。Dockerの`check.sh`による今回の実LE検証は未実施で、過去の隔離実LE証跡とは区別する。
- `docs/backlog.md`ではflakeは2026-11-06に解決済みと記録されている一方、README/current-specのDETAIL-002記述には未修正の残存表現があった。今回READMEの記述をbacklogの状態に合わせ、未確認箇所や既存証跡の数値は削除・上書きしていない。
- 通常storeでの本番利用実績を踏まえ、READMEとcurrent-specの「実ホームの設定・ユーザー辞書へ接続しない」という一律の表現を訂正した。隔離fresh storeの検証条件と通常store利用を区別し、限定的な利用者確認から全機能の安全性・安定性を推論しない。

### investigation同期後の既存証跡の再確認

利用者から外部`investigation`の同期漏れと起動経路の解析済みとの訂正があり、新規逆アセンブルの委譲を中止。同期済み`production-propertyaux-20261014-3/README.md`、`result.json`、`gui-argv-env.json`を再確認した。この試験はrepo-built shim／workerとAuxServiceを用い、legacy image `atok-propertyaux-x11-investigation:20261005`内のXvfbで720×534・IsViewable、GUI local session 1→worker session 42への29要求、style 05/06の実LE返信と各DONE=0を確認済み。post-GUI入力とSTOP DONEは未確認で部分成功に留まる。

今回の手動試験は別image `atok-propertyaux-runtime:trixie`とホストXWaylandを用いる。成功記録はXDGの各ディレクトリを明示し、外部GUI起動scriptを使っており、現行Python launcherと実行条件が同一ではない。成功記録の存在を踏まえ、起動経路そのものを未解析とするのではなく、既知の成功条件と現行runtime／launcherの差分を調査対象とする。image差やXDG差を未表示原因と断定はしない。今回の再確認は記録の読取りとcoderの読み取り専用レビューのみで、追加GUI試験・製品操作・実装変更は行っていない。

### ホストXWayland向け起動準備の追加

利用者のホスト実起動を目指す指示に基づき、親が起動計画のREDテストを追加しDocker内で失敗を確認、coderへ実装を委譲した。`tools/gui/propertyaux.py`でcontainerローカルのHOME/XDG各ディレクトリをumask077で作成し、runtime dirを0700に設定。設定GUI自身のIME接続待ちを切り分けるため、GUI containerだけに`GTK_IM_MODULE=gtk-im-context-simple`と`XMODIFIERS=@im=none`を指定。製品exec前に`PAUX_RUNTIME phase=prepared`／`phase=exec`をstderrへ記録する。Xauthority内容は記録せず、LD_PRELOADは従来どおり製品だけに設定し、argv0とpipe launcherを維持。欠落したsocket／成果物の起動前エラー説明も改善した。

Docker内の起動計画4件PASS。親が実際の準備用shell部分を製品exec／preloadなしで実行し、HOME/XDG各ディレクトリの0700、両ログマーカー、Xauthorityデータを出さないことを確認した。ホスト設定・稼働trial・製品原本は変更せず、実GUIは起動していない。未表示原因の確定やGUI成功とは扱わず、新しいtrialでの利用者手動確認が必要。Python起動手順のみの変更で製品／bridge再ビルドは不要。

### nC6K9koIの未表示と起動トレース準備

利用者の再試行`atok-gui-nC6K9koI`でも未表示との報告。ログには`PAUX_RUNTIME phase=prepared`と`phase=exec`があり、XDG／GTKの新設定が適用されている。一方、IIIMCF初期化ログはない。環境準備のみでは表示に至らず、製品exec後の待機箇所は未特定。

親がopt-in起動トレースのREDテストを書きDocker内で失敗確認、coderへ実装を委譲。`--trace-startup`と別診断image `atok-propertyaux-runtime:trixie-diagnostic`を追加した。起動する自分の子プロセスだけをstraceで追跡し、read/write/送受信系はraw形式でバッファ内容をdecodeしない。Xauthorityや通信payloadを記録せず、ホストpackage導入・SYS_PTRACE追加・seccomp解除などの権限緩和はしない。coderがDocker内のimage build、計画5件PASS、同じUID1000／network none／rootRO／cap-drop ALL／no-new-privileges条件で製品なし`/bin/true`のtrace成功を確認した。make test全体は外部IIIMFパス未指定で停止し、全suite成功とは扱わない。稼働中GUIやtrialの再実行はせず、診断付きの新規trial起動は利用者の手動確認待ち。

### LYfafdRsの初回GUI接続の観測

診断試行`atok-gui-LYfafdRs/propertyaux.log`では`/ipc/aux.sock`へのconnectが成功し、20byte送信、4＋16＋4byteの応答2組の受信後にsocketを閉じている。その後GTKのevent loopで待つ。payloadはdecodeしていない。初期化ログがないことから初期化自体が未実行とした先行推測は訂正する。socket接続と通信は観測できた。

coderの読み取り専用レビューと親のソース確認で、通常worker clientはEngine::activate時に初めてconnectし、AsyncClient::enqueueは未接続時false、AuxServiceのGUI CREATEは同clientのenqueueを使用することを確認。CREATEをdispatchできない場合のGUI ERROR／DONEはそれぞれ4byte payloadであり、観測サイズと整合する。ただしサイズだけから応答codeを断定しない。Fcitxログに入力contextの操作記録はなく、worker.logは空。既知の成功proxyは先に入力sessionを作っていたため、次の手動確認はfresh trialで通常ATOK入力・確定を先に行い、その後GUIを起動する順序とする。現時点で未接続が実際の拒否原因だと確定はせず、設定保存・製品終了調査・稼働trial変更も行っていない。

### vxi1wr1sの通信前進と診断フラグ漏れの訂正

`atok-gui-vxi1wr1s/fcitx.log`でLE空状態のreset確認を観測。GUI traceはaux.sockへ接続し、最初の20byte要求に対し応答1組を受信してsocketを維持、その後20byteヘッダ＋40bytepayload要求を送信し、4bytepayloadの応答2組を受けてGUIが終了したことを示す。応答payloadは解読せず、具体的codeは未確認。先行試行と異なり、通常worker未接続だけで後続要求の拒否を説明することはできない。製品終了原因の解析には進まず、起動プロトコルの応答確認を次の対象とする。

shim.c冒頭でfprintf全体が`ATOK_IPC_DIAG=1`にgateされていることを確認した。diagnostic起動のDocker argvにはその指定が漏れており、ログなしを初期化未実行と判断した説明を訂正。親がtrace時のみ同envを渡すREDテストを追加してFAIL確認し、coderが起動計画・文書を修正してDocker計画5件PASS。通常起動には診断フラグを追加せず、トレースもpayload非decodeの条件を維持。既存試行は変更・再利用せず、新規trialでのprotocol metadata採取を利用者へ案内する。

### Yebca9UFのworker不正要求応答と古い成果物

`atok-gui-Yebca9UF`では通常入力clientのCREATE／FOCUS／KEY／STATEが成功し、GUI local session 1に対応するworker session 2のCREATEも成功した。最初の`0xff200000`（ni7/ns0）のAUX_GETはFcitx側で検査を通過しworkerへ送信されたが、workerからerrorcode=1が返り、GUI側にもERROR／DONE code=1が届いた。したがって今回は通常worker未接続やGUI socket権限ではなく、workerの要求処理で拒否されている。

`build/worker/atok-worker`はmtime 2026-10-06 15:37、SHA256 `cd2b2463b246b87974049a4df4d10abc0a29225e56f701f671a31715bd5af8aa`だった。coderがGit履歴を確認し、W_AUX_GETは10月14日のHEADで追加、旧来の未知requestはcode1を返すこと、runnerはこのbuild/workerをreadonly mountして実行することを確認した。アドオン／bridgeの再ビルド案内にworkerを含めなかった更新漏れが有力。バイナリ内容は解析せず断定は保留。稼働trialのworkerを上書きせず、利用者がGUI／trialを止めた後にDocker内でworkerとbridgeを同時再ビルドする手順を案内する。

### worker／bridgeの差し替え前ビルド

利用者からDockerビルド・検証はエージェントが実行し、実機コマンドは複数行ペーストを避けるとの指示。Yebca9UFのworker containerがなお稼働しているため、実行中build/worker／propertyauxを上書きせず、`build/host-ready-VvoZIUp0`へ生成した。既存bookworm image、network無効、UID1000、cap-drop ALL、no-new-privileges、repoと外部IIIMFソースreadonly mountで、container一時ディレクトリに開発ソースを複製し、出力のみstagingへ保存した。製品資産の複製・実行は行わない。

`make worker propertyaux check-propertyaux`成功。計画5件、style05/06のUTF16往復とSAVE拒否、shim ABI／mock worker、誤request ID拒否、readonly FOP検査がPASS。稼働workerは旧版のまま保持し、利用者がtrialを手動停止してから通常buildパスへ差し替える。ホストGUI確認は未実施。

利用者の停止報告後、docker psが空であることを確認し、stagingのworker／bridgeを通常`build/worker`／`build/propertyaux`へ差し替えた。旧成果物は同stagingの`previous-worker`／`previous-propertyaux`へ退避し、削除していない。新worker SHA256は`db73cb0a6e4697e97a7973b1af6e6eef4356c237c0a7eb3f852ac82a843f27be`。差し替え後の通常buildパスをreadonly Docker mountして計画5件、style query、shim ABI、誤ID拒否を再確認しPASS。製品実行・ホストGUI起動・入力設定変更は行わず、新規trialの利用者確認待ち。

### ホストXWaylandのPropertyAux表示成功

更新済みworker／bridgeを使用するfresh trial `atok-gui-MCxOrDYz`で、利用者が「画面出た」と報告。trixie診断runtimeからホストXWayland上での製品PropertyAux表示を利用者が確認した。ログも初回`0xff200000`、設定読取り`0x04200003`、style05/06、`0xff200006`に対する実LE返信とDONE=0を示している。旧workerでは初回AUX_GETがcode1、更新後は同要求がcode0となり、workerの更新漏れが今回の主因だったと判断する。

今回の確認は製品設定画面の表示と読取りまで。設定保存・変更、native Waylandへの製品GUI対応、GUI終了後の入力確定と正常停止、通常ユーザーデータへの接続成功とは扱わない。利用者はこの時点の変更をコミットし、その後mainの旧設定導線を参考にFcitx右クリックメニューから起動できるよう依頼した。

### チェックポイントとFcitxメニュー導線の追加

表示成功までの起動・診断・文書変更を`2910e7c`にコミット。利用者変更の`AGENTS.md`削除はコミットに含めず維持した。以後はmainの旧SimpleAction／startProcess導線のみ参考に、feature branchのままPropertyAux起動を実装した。Qt設定画面・SettingsBroker・旧設定APIは復活させていない。

親が先にPythonの起動排他・ログ分離・owner identity・GUI-only停止とC++のメニュー登録／引数渡しのREDテストを追加し、Dockerで失敗を確認してcoderへ実装を委譲した。新しいaction `atokx3-propertyaux`は「ATOKプロパティ（閲覧）」を表示し、隔離opt-in・AuxService・信頼した起動パス・Xauthorityなどの前提を満たす場合に登録。入力contextのstatus areaへ追加する。クリック時は初期化済みidle入力sessionのみ許可し、Python／launcher／trial／DISPLAY／Xauthority／owner PIDを引数配列で直接起動する。ホスト入力設定の書換え・shellへのユーザー値展開は行わない。

メニュー起動は`propertyaux-menu/launch-*`のprivate出力先と0600の非symlink lockを使い、同時起動を拒否、GUIプロセス終了後は新しい出力先で再起動できる。FcitxのUID/starttime identityを監視し、owner終了・GUIhelper中断時に止めるのは当該GUIコンテナのみ。従来の手動single-use marker、製品readonly mount、fresh tmpfs、network none、UID／peer／socket検査、保存拒否を維持。実画面を閉じた後の再起動はまだ利用者未確認で、mock上のGUI終了後再起動との区別を文書に記載した。

Docker内でPython計画5件・メニュー7件、通常／ASan/UBSanのCTest各4/4（新menu mock、既存入力・reset・AuxService・loaderを含む）PASS。廃止設定API検査もPASS。checkpointに追加した診断Dockerfileの監査例外漏れを発見し、親REDテスト3件を作成、coderがファイル名の個別許可だけを追加してPASS。他Dockerfile名の禁止とbinary拒否を維持し、working-tree資産監査もPASS。

新しいアドオンとIPC libraryは`build/menu-ready-tZ4Ebajo`で隔離ビルドし、稼働worker containerがないことを確認後に通常build/fcitx5へ差し替えた。旧成果物は同staging内`previous-build-fcitx5`に保存した。システムへのinstall・製品GUI起動・稼働trial操作は行っていない。メニュー表示／クリック起動は新規trialで利用者によるホストXWayland確認が必要。メニュー追加分はこの追記時点で未コミット。

### メニュー反復起動とキャンセル後の入力復帰の実機確認

利用者が「入力→プロパティ表示→キャンセルボタン→プロパティ表示→キャンセルボタン→入力」を実機で試せたと報告。Fcitxメニュー経由の表示、キャンセル後の再表示、および2回目のキャンセル後の入力再開を利用者確認済みとする。今回のtrial ID・入力文字列・確定文字列・終了コードは追加採取していないため、GUI後の確定文字列一致、STOP/DONE正常停止、保存／設定変更、native Wayland製品GUI対応の証明には拡張しない。既知の実行経路はホストXWayland。利用者の依頼によりメニュー追加分もコミットする。

### kana-mode保存のshim接続と隔離検証（2026-10-14）

opt-in `ATOK_PROPERTYAUX_ALLOW_KANA_SAVE=1`時に限り、PropertyAux shimが実LEの`04300003` Get replyを借用値から所有copyしてbaseline化し、native bulk Saveをbaselineの完全一致key setと比較して対象の「漢字入力モード」だけへ絞る処理を接続した。同値ならsectionのみのN=0 no-op Save、対象値だけが「カナ漢」／「Ｒ漢」間で異なる場合はN=1 Saveとし、その他の差分・未知key・不正shapeは拒否する。workerの実AUX_REPLYだけをnative replyとして返し、N=1成功後・同じownerのFinish時のみW_AUX_SAVEを送る。通信不確定時に再送せず、既定読み取り専用と他のPropertyAux書込み拒否を維持する。製品資産のrepo内コピーは行っていない。

隔離staging `/home/khiyowa/ATOK for Linux X3/atok-x3-fcitx-connector/build/kana-native-ready-20261014-02/`に32bit worker、GTK2 shim、Fcitx addon/clientを構築。通常CTest 6/6、ASan/UBSan CTest 6/6、PropertyAux plan 6件・menu 7件、style query、shim ABI contract、bad worker ID拒否がPASS。fresh store実LE worker試験ではdefault save拒否、invalid label／preedit拒否、Save→wrong-owner Finish拒否→no-op ACK→Finish→Get／別GUI context／input context再読出し→「ち」commit→restart後restoreを確認。Fcitx Engine/AuxServiceはactive・inactive双方でSave/Finish/reopen readbackと「ち」commitがPASS。証跡は`build/kana-save-e2e-9adbb91ccd47/`、`build/kana-save-e2e-b4ebbb4233e5/`、およびstaging直下のactive/inactive controller log。

既存`tests/propertyaux/test_shim_contract.c`はopt-out/default read-only、GET経路、shim ABIとID不一致を確認するが、opt-in native bulk Save／Finish経路は実行しない。そのためshim native Save/Finish→実LE ACKの一連試験は未実施であり、native GUI保存の成功とは扱わない。baselineの正確なkey setに一致しないnative omission（例: LE側のpair省略）はfail-closedの制限として残し、codec／未知encodingを推測していない。`test_readonly_fop.sh`はworker-scope fixtureのlink時にkana policy関数未解決で失敗した（fixture link行にpolicy実装がない）；このtest／fixtureは変更していない。GUI、native Wayland、ホスト設定、通常ユーザーデータは試していない。

### kana baselineのmulti-section保持とshim opt-in mock契約（2026-10-14）

親セッションが作成したREDの`test_kana_baseline.c`／`test_shim_kana.c`を変更せず利用した。失敗原因はGet replyを`ni=5`として扱っていたshimと、baselineが直近section一つを保持していたこと。shimは`ni=7`のGet replyを受け、worker replyのrequest ID/session IDおよびreply tokenと元のGet要求tokenの一致を照合する。baselineは借用値をcopyし、section単位で最大64件、baseline管理領域込み累積1 MiBまで保持する。Save時にsection名、完全なkey集合、変更差分を照合し、重複・既知key omission・他sectionの値変更を拒否する。対象canonical「入力・変換」sectionの「漢字入力モード」以外の差分は拒否する。他sectionの既知keyは値を完全維持する場合のみscalar N=0 no-opへ通す。対象モードはRoman baselineから「カナ漢」への変更のみ許可し、値をSave成功扱いでbaselineへ先行反映しない。取得・検証・容量失敗はfail-closed。

新規staging `build/kana-native-ready-20261014-03/`で32bit shim／launcher／mock契約を構築。multi-section C unit、opt-in shim pipe契約（Get `ni=7`→不許可他設定差分→bulk `0x62`をN=1対象Saveへ縮約→同値bulkをN=0へ縮約→Finish ACK）、既存shim ABI contract／bad worker ID、PropertyAux plan 6件・menu 7件、readonly FOP 3 fixtureをPASS。標準CTest 6/6、ASan/UBSan CTest 6/6、既存unit suiteおよびkana policy/baseline sanitizer試験PASS。readonly worker-scope fixtureの許可されたrunner link行へkana policy実装を追加した。mock shim契約が検証するACKはfixture workerが作るもので、製品LEからのACKではない。

同stagingのworkerとFcitx addon/clientによるfresh-store実LE Engine/AuxService試験はactive／inactive双方PASS（Save／Finish／reopen readback、`あ`→`ち`）。これはFcitx addon経路の実worker確認であり、GTK2 shimを通したnative PropertyAux Save/Finish実LE往復、製品GUI保存、ユーザーデータ保存の証拠ではない。試行ログは`build/kana-save-e2e-89e0bac6f140/`、`build/kana-save-e2e-52cdc8b5501b/`。native GUI、native Wayland、通常ユーザーデータは未試験。既知key omissionや未知encodingは引き続き拒否する。

### GTK2 shim kana Save/Finishのfresh-store実LE往復（2026-10-14）

親セッションが作成した`tests/propertyaux/test_shim_real_kana.c`を変更せず、`tools/build_propertyaux.sh`から`test_shim_real_kana`を32bit `-Wall -Wextra -Werror`で追加buildした。専用`tools/docker/check-propertyaux-real-kana.sh`はtrusted controllerだけにDocker socketを渡し、worker／shim clientを別containerで実行する。両containerはnetwork無効・UID 1000・cap-drop ALL・no-new-privileges。実LE workerはfresh store tmpfs、元製品mount readonly、外部runtime overlay readonly、workerとshim client双方でkana-save opt-inを明示。clientはstage `/test`をreadonly mountし、Docker socket・製品GUI・host GUIへ接続しない。`/tmp/opencode`配下のprivate 0700 socket dirはworker/client間で共有し、run後に消去する。workerは`build/kana-native-ready-20261014-03/worker/atok-worker`、GTK2 bridge/test binaryは新規`build/kana-native-ready-20261014-04/propertyaux/`を使用した。ログは`build/propertyaux-real-kana/{shim,worker}.log`。

実LE試験はPASS。GTK2 shimのnative pipe経由GetでRoman初期値を読み、kana bulk Saveをworkerへ送り、同baseline unchanged RomanをN=0 no-op Save、Finish、再Getでkanaを検査し、そのfresh read baselineからRomanへ戻すSave／Finish、最終GetでRomanを照合した。`iiimcf_destroy_handle`後にworkerはsocket EOFを正常処理しexit 0。これは隔離fresh storeにおける実LEのshim往復であり、製品GUI操作・native Wayland・通常ユーザーデータへの保存成功ではない。

初回は古い`build/worker/atok-worker`を誤選択し、workerがSave requestをE_REQUESTで拒否した（ログ上、初回Getは成功、Saveはcode 1）。runnerをstage `-03` worker指定に修正した後、Save/Finish/N=0/再Getまで成功したが、restore Saveがworkerへ届かずtest alarm=20秒で停止した。shim logはrestore前の実Getによりkana stateがbaseline化された後、Roman restore pipe requestで停止していた。根因は`kana_baseline_prepare_save`が初回Roman modeのみを許容し、fresh read後のkana→Roman復元を拒否すること。既知の二つのmode（Roman／kana）のいずれをfresh readで観測しても、次のSaveではその現modeからもう一方へ変える場合だけ対象keyを通すようruntime policyを修正し、再Getのcurrent baselineを維持した。`test_shim_real_kana.c`のassertionやfixtureは変更していない。新しいbaseline unit assertionでkana再読出し後のRoman restoreも確認した。

再実行ではshim logにGet / bulk kana Save（N=1）/ unchanged Roman N=0 / Finish / Get kana / restore Roman Save（N=1）/ Finish / Get Romanが順に記録され、worker logでは対応するAUX_GET/AUX_SAVE全件DONE=0とEOF disconnectを確認。mock回帰は別に`test_style_queries`、`test_shim_contract`、bad worker ID拒否、`test_shim_kana`がPASS。これらmockのACKはfixture由来で、実LE試験の代用として扱わない。baseline unitは通常実行とASan/UBSanでPASS。save-policy unitは通常実行でPASSしたが、単体ASan/UBSan実行では`AddressSanitizer:DEADLYSIGNAL`連続表示・exit 139が発生し、verbosity有効の再試行はruntime interceptor警告（printf/pthread/xdr/crypt等）後に初期化・終了0となったため、この単体sanitizer結果は不安定／inconclusiveとしてPASS扱いしない。既存のstage -03でのCTest通常6/6・ASan/UBSan 6/6は別の過去検証であり、この単体再試行の代替証拠ではない。実LE成功とmock成功を別証拠として扱い、GUI／ユーザーデータの試験範囲は拡張しない。
# 2026-10-14 — kana input-mode screen-test stage

Compared the current settings/PropertyAux path with `main`'s older Fcitx config and
readback flow: changing the connector XKB setting does not write ATOK settings. The
experimental PropertyAux save remains scoped to the Kana mode keyset. Fcitx input
mode changes only after successful Save/Finish completion and an actual LE readback;
unknown completion/readback fails closed, with no automatic replay. KanaKeymap remains
customizable. Strict baseline keyset/catalog validation is retained; a native GUI bulk
save may therefore be rejected. No schema/codec allowance was broadened.

Added environment-based build selection for the GUI launcher and a user-run screen
trial wrapper. Built a separate `build/kana-screen-ready-20261014-01/` stage (addon,
32-bit worker, GTK2 bridge) in Docker; normal addon CTest 6/6, propertyaux plan tests
7/7, menu plan tests 7/7. `tests/unit` discovery on the host was not a valid run: the
host lacks `make` and the IIIMF build environment; do not interpret its 2 errors as
product test failures. Real-shim fresh-store integration passed using this worker and
bridge, with a unique log directory. SHA256SUMS is stored alongside the staged output.
The output directories are write-protected against accidental edits, not cryptographic
immutability.

Manual GUI save, restart/readback through the actual product window, native Wayland
input, and full native GUI bulk-save compatibility remain unverified. Screen procedure
is in `docs/propertyaux-runtime.md`; do not alter the strict reject path to force a GUI
save.

### GUI IPC diagnostic environment propagation (2026-10-14)

The kana screen-trial wrapper exports `ATOK_IPC_DIAG=1`, but the normal (non-strace)
PropertyAux Docker plan previously forwarded that flag only for `--trace-startup`.
Consequently this trial path did not enable the bridge's metadata diagnostics. Updated
the argv planner to forward the diagnostic flag when the host environment explicitly
sets it, without enabling strace or changing the default environment. This makes
metadata-only shim command-count/status logging available on a subsequent launch;
payloads, dictionary names, and values are not logged. This is a diagnostic plumbing
fix only, not a finding about the kana-save rejection cause. No existing GUI container
was restarted and no new GUI trial was run; there is no new trial log or screen result.

### PropertyAux dictionary-set catalog Get against fresh LE (2026-10-14)

Used the exact external fixture `/tmp/opencode/paux-dicset-fixture-20261014a/dicset-get-request-fixture.json` (SHA256 `f5f8bda02ae0ebedabe8e5d5ba280237dc714597161ff4dd8e23a8a4a344db`) without copying it into the repository or substituting any section/key. The fixture generated the ten `0x04200003` Get requests, each with 23 keys; every AUX_REPLY matched reply shape, request category echo, section marker, and all 23 requested key positions, and every request completed without worker/protocol error. No values, dictionary names, or paths were written to output.

Ran the current `src/worker/main.c` build `build/dicset-get-20261014a/worker/atok-worker` (SHA256 `b6ef1d17f0e75bb3abf6923343c13e4e4ec4c48364872830256b53e0e60d2c36`) in `atok-x3-test:bookworm`: trusted host controller only, worker UID 1000, network disabled, read-only root/product/config/runtime mounts, fresh 32 MiB store tmpfs, private UID-owned socket directory, no kana-save opt-in, and no SAVE/Finish request. Get was the only PropertyAux operation after CREATE/focus. Worker transcript: `/tmp/opencode/dicset-get-investigation-20261014b/worker-current-source.log`; metadata-only harness: `/tmp/opencode/dicset-get-investigation-20261014b/run5.py`.

Metadata totals across ten sections: `has_name=10/10`, name length 2 UTF-16 units each, dictionary slots nonempty 20/110, empty returned values 100, and normalized dictionary paths resolving to files under the read-only product root 0. The required native-GUI basic-name gate (all empty or all ten present) therefore passes; this does not establish that a GUI's own catalog or dictionary path resolution is identical. Existing product config files were inspected by path/stat only; `/opt/atokx3/share/original/atokx3.aen` exists as a possible profile seed source, while no `.aen` existed in the fresh store immediately before Get and one existed immediately after the ten Gets. This count transition is observed, but the exact seed/open/copy source for that fresh-store file was not traced, so it is not attributed to the catalog values. No GUI, profile edit, dictionary read, or user store was involved. Current evidence does not explain why GUI had reported a basic-dictionary rejection; a GUI-side/catalog-comparison trace or read-only resolution of the returned slot values would be needed before assigning that cause.

#### Slot-value shape and worker-build cross-check (2026-10-14)

Repeated the exact ten-section/23-key Get fixture with `build/kana-screen-ready-20261014-01/worker/atok-worker` (SHA256 `6e5103c628154a3298e4f9b9a7ccddb8848e5c46a65fb14c18ebbc6229713b9e`) in a separate fresh store, using the same network-disabled, UID-1000, private-socket, read-only product/config/runtime setup; no SAVE/Finish request was sent. It produced the same shape and totals as the source build: 10/10 names present, 20/110 nonempty dictionary slots, 100 empty returned values, and 0 product-root file resolutions. Fixture echo/shape checks passed for all ten requests. Transcript and metadata-only harness are `/tmp/opencode/dicset-get-investigation-20261014b/worker-screenstage.log` and `run-screenstage.py` (outside the repository).

Without recording any slot strings, the 20 nonempty values classify syntactically as 10 basenames and 10 composite values; none is absolute, relative-with-directory, or numeric. None could be normalized as an absolute path beneath the product root. Thus the prior “0 files exist” result is not evidence of missing dictionaries: these strings have not been established as filesystem paths, and `fileexists=0` has no diagnostic meaning if they are names/IDs or composite metadata. No product format decoder or path interpretation was attempted. Existing `/etc/opt/atokx3` files and `/opt/atokx3` tree were only read/stat inspected; dictionary contents were not read. Whether composites contain aliases/IDs and how either shape maps to a GUI dictionary entry remain pending the independent GetFileInfo/catalog contract investigation.

The two worker binaries differ by hash. The current source diff adds the kana-save command path/guards, while the ordinary AUX_GET path used here remains the same apart from a `saving=false` parameter and conditional save-only branches; the observed equal reply counts corroborate no count effect for this fixture, not full equivalence. Denominators are distinct: 23 keys were requested in each of 10 requests (230 key positions), whereas the reported slot total is 11 slots × 10 sections = 110. The `empty returned values=100` metric is the harness's separate reply-value counter, not `110 - 20` and not a count of missing files; the response also carries name/key-associated values, so it must not be presented as the complement of the slot count. Cause of the GUI rejection remains unresolved.

#### Native dictionary-file catalog Get and sysdic-key comparison (2026-10-14)

Extended the existing metadata-only host controller outside the repository at `/tmp/opencode/catalog-dicset-investigation-20261014a/run.py`; it read the exact catalog fixture `/tmp/opencode/paux-dicset-fixture-20261014a/catalog-request.json` and the exact ten-section fixture above. It ran `build/kana-screen-ready-20261014-01/worker/atok-worker` (SHA256 `6e5103c628154a3298e4f9b9a7ccddb8848e5c46a65fb14c18ebbc6229713b9e`) in `atok-x3-test:bookworm`, UID 1000, network disabled, read-only product/config/runtime mounts, fresh 32 MiB store tmpfs and private socket directory. The only PropertyAux operations were CREATE/focus, one catalog Get (`0xff200007`, category `0x14`), ten fixture Gets (`0x04200003`), and STOP; no Save/Finish was sent. No GUI or user store was involved.

The real catalog reply arrived through the worker with integer header `[7,48,0xff300007,0x14,1,0,12]`, 48 strings and thus 12 four-string records. This records the observed bounded shape; version/kind integer meanings were not decoded. Catalog record names were held in memory only and compared as exact UTF-16BE bytes against the returned sysdic slot values; no normalization, splitting, path interpretation, or names/values were printed. All ten fixture Gets retained the expected reply shape, section marker, 23 keys, and successful status. Per section the byte-exact comparison found 0 matching and 1 unmatched nonempty candidate slot; totals were `match_count=0`, `unmatched_count=10`. The 10/10 two-unit set names remained present. The reply record count and category/status fields demonstrate the catalog request completed, but do not alone prove how a live GUI's request reaches this worker.

This is new positive evidence for a catalog/slot-key disagreement under the exact fresh-LE fixture, consistent with the separately confirmed GUI strcmp contract; it is not proof of the original GUI failure's complete cause. In particular, the other dictionary slot values were empty, and the nonempty unmatched value's format/meaning is still unknown. No dictionary paths were resolved or dictionary contents read; earlier `fileexists=0` results remain non-diagnostic. The run did not capture per-operation FOP enumeration/denial diagnostics, so whether the read-only FOP affects catalog construction remains untested. Next RED should exercise the actual catalog response through the GUI/worker forwarding path and assert byte-exact sysdic matching with metadata-only output; do not synthesize catalog records or weaken the guard. If matching stays zero, request independent expert decoding of the opaque slot/library mapping before proposing a code change.

#### Expanded read-only AUX Get run (2026-10-14)

Created and ran the external metadata-only harness `/tmp/opencode/paux-dicset-fixture-20261014a/readget_harness.py`; raw replies and worker log are saved beside it (`*.reply.bin`, `readget-worker.log`). It uses the exact three contract fixtures in that directory and the screen-stage worker `build/kana-screen-ready-20261014-01/worker/atok-worker`. The controller alone has Docker access. Worker ran UID 1000, network disabled, read-only root/product/config/runtime mounts, fresh 32 MiB store tmpfs, and private mode-0700 socket directory. No SAVE/Finish codes 04/0a/08/09/0b were issued; `0xff200004` is the distinct read-only dictionary-attribute Get. No GUI or user store was involved.

Sequence on one fresh worker: CREATE(session 1), catalog `0xff200007` (`[4,0,cmd,0x14]`), attributes `0xff200004` (fixture-derived `[5,N,cmd,0x18,N]`, N exact catalog names), WinInfo `0xff200006` (`[4,0,cmd,0x1c]`), ten exact `0x04200003` fixture Gets, one read-only negative-control Get with category 15 (outside fixture set range 5–14), then STOP. Catalog AUX_REPLY had integers `[7,48,0xff300007,0x14,1,0,12]`, 48 strings / 12 records. Attribute reply had ni=79, ns=12, existence true=12/12, nonzero version=12/12, system kind=0, user kind=12 (classification follows the supplied contract: kind integer 2=system, other=user). WinInfo reply integers were `[4,0,0xff200006,0x1c]`; discriminator `ints[3]==0x1d` was false. Each of ten valid dicset Gets had the expected reply header/echo, 47 strings, and successful DONE (10/10); each reported a meaningful non-whitespace set name, one nonempty sysdic slot, and nonempty userdict value. Exact comparison after stripping a pair of surrounding quote bytes found zero matches across the 11 compared sysdic candidates per set (0/110; 11 misses each). The category-15 negative control returned AUX_REPLY with ni=7, ns=47, echo=15, status field=1 and successful worker DONE; this records the bounded status only and does not assign undocumented semantics to status 1. Only booleans/counts and reply hashes were printed; values/names were not included.

This run directly establishes those read replies/statuses for this worker and fresh store. The negative control changed only the category selector and stayed within the same read-only Get command; it is not a malformed wire-shape test. It does not establish GUI propagation, opaque slot-value meaning, or cause of any GUI error. A malformed-shape Get was not sent because no independent byte-level malformed request contract was supplied. No current-dictionary-index inference was made (the fixture explicitly leaves its writer unresolved). No source, tests, or guard was changed by the harness run; the REPORT entry is metadata-only.

#### Correction: screen-stage dicset wire decode (2026-10-14)

The preceding paragraph's `one nonempty sysdic slot` and `0/110` comparison are invalid: its consumer selected the wrong string positions from the 47-string reply. Do not use that comparison as evidence of catalog/slot disagreement. The exact saved replies were re-parsed by an external metadata-only harness at `/tmp/opencode/paux-dicset-wiredecode-20261014T2015/analyze.py` (summary: `metadata-summary.json`); no worker restart was needed. The codec7 behavior used is C `strtok(value, ",")`: runs of commas/empty fields are skipped, at most seven nonempty tokens are retained, and token contents are not whitespace-trimmed or quote-decoded. System keys are the ten schema entries at indices 2–11 of the 23-key fixture; selected means ASCII case-insensitive token 0 equals `ON`, and catalog matching uses bounded token 2 followed by POSIX basename and exact string equality.

Verified metadata: catalog shape is 12 records (all 12 names nonempty); the saved attribute reply has 12/12 existence and 12/12 nonzero version per the earlier contract decode. All ten section Gets have valid expected shape and successful DONE. For each slot 0–9, all ten system-dictionary key/value pairs are present but their returned values are empty; each slot therefore has `sys_selected=0`, `selected_matched=0`, `selected_unmatched=0`, `selected_name_empty=0`, `sys_value_empty=10`, `sys_keys_missing=0`. Across all slots: 100 empty system values and no selected names to compare. This is a wire-state observation, not evidence that catalog records mismatch, and it does not establish which profile/default source produced the empty values. Synthetic codec7 checks passed 8/8 (normal, repeated/leading/trailing commas, empty-token skipping, ASCII case, no quote processing, no whitespace trim, seven-token bound); POSIX basename trailing-slash and root edges also passed. Only synthetic inputs were used for these cases. No SAVE/Finish, GUI, repository source/test/guard change, product-value output, or user data was involved.

Static decoding confirms the supported comparison mechanics but does not locate the consumer-side state initialization/default-profile source. The dictionary-configuration question remains unresolved: empty Get values explain the absence of selected dictionaries in this wire reply, while why those ten fields are empty and whether the GUI's initial manager fields differ remain unproven. The previous recommendation to investigate raw-name/catalog mismatches is superseded. Smallest next RED: drive the exact read-only Get reply through the isolated GUI/worker forwarding contract and assert that empty dictionary fields stay unselected while the 12-record catalog remains intact; separately capture metadata-only initial GUI manager selection state before user action. Do not edit/save profile data or modify source/guards before that test distinguishes initial-field/default seeding from reply-forwarding behavior.

#### Read-only source-profile key-count control (2026-10-14)

Privately parsed only exact UTF-8 INI section/key names from the external
`root/opt/atokx3/share/original/atokx3.aen`; no profile values or section contents
were emitted or copied. All ten exact dictionary-set sections and all ten
`辞書セット名称` keys exist and have nonempty values. Against the exact ten
`システム辞書１`…`システム辞書０` keys used by the read-only wire fixture, the
source profile contains 20/100 keys and 15/100 nonempty values (per section,
present-key counts are 3,4,3,4,1,1,1,1,1,1; nonempty counts are 3,4,3,4,1,0,0,0,0,0).
The fresh-LE Get result above instead has all 100 requested keys present and
100/100 returned values empty. Thus the external source profile is not wholly
empty, but a direct comparison does not prove the LE should source those values
for this PropertyAux query or that this file seeded the generated user profile.

`local_fop.c` passes the requested path directly to POSIX `open` (no profile
path rewrite) and the current host does not set `ATOKCONFDIR`. Existing read-only
diagnostic transcript `docs/evidence/fcitx5-keyboard-comments-2026-10-05/taishou-comments-end-20261005.log`
records successful opens of both `/opt/atokx3/share/original/atokx3.aen` and
`/var/lib/iiim/le/atokx3/users/probe/atokx3.aen`; it does not record contents,
copy semantics, or dictionary-profile lookup results and predates this exact
worker/Get run. Earlier fresh-Get metadata records no user `.aen` before the
first Get and one after, but did not retain/parse its metadata. No FOP denial is
established for the dictionary-set Gets; the existing read-only guard is only
activated for its documented style-query shape. Therefore default-file seeding,
current fresh-profile contents, and the reason the ten LE return values are empty
remain unresolved. Do not copy the product default into a store or change FOP,
schema, or save policy on this evidence alone.

#### Fresh-store exact dicset Get with local-open trace (2026-10-14)

Built an investigation-only worker from a private copy of the connector source in
Debian Bookworm, using the external IIIMF source tree read-only. The only source
instrumentation logs `local_open` path, flags, returned fd, and error; it leaves
the original `open` call arguments and return behavior unchanged. The controller
ran in a network-disabled Bookworm container (Docker socket available only to
that controller); its worker used UID 1000, the existing read-only product,
configuration, runtime, and source mounts, a fresh persistent store, and the
existing private socket/peer-UID checks. No SAVE/Finish/STOP request was sent.

After CREATE, the controller sent only the ten exact `0x04200003` requests from
the fixture (categories 5–14, 23 keys each); all ten received AUX replies and
successful completion. On the newly generated user profile, the ten exact
sections contained 20/100 requested system-dictionary keys and 15/100
nonempty values. The actual Get returned 0/100 nonempty system-dictionary
values. This run opened the product-default `.aen` successfully once and the
generated user `.aen` successfully 124 times; the trace records paths and open
metadata only, not file contents. The product-default source profile's
independent metadata count is 15/100 nonempty values (above). These counts do
not establish why the Get result differs or prove the source of profile seeding.

Fresh store: external
`investigation/connector-stores/dicset-get-iss2rcjr/`. Private metadata
summary and open trace: `/tmp/opencode/dicset-investigation-20261014/`.
The exact fixture and product assets remain outside Git; no dictionary values
were copied or reported. Investigation worker SHA256:
`628a6003cbd325f3bcefa808d0103b154dad096ed28b99138eb5eeabdba6d363`.

## 2026-10-14 config Get dynamic observer (counts only)

Isolated fresh-store LE run, read-only observer overlay on the config provider
(original bytes unchanged; observer + private traces live only under
`/tmp/opencode/newpriv-dicsetget-20261014T2115`). Worker wire replies for the
10 dicset Gets were byte-identical to the existing saved fixture.

- provider registered: yes (observer load ok, both original symbols resolved)
- context callback calls: 230 (10 Gets x 23 keys); hits (ret!=0): 120
  - hit with empty out: 100; hit with nonempty out: 20 (quote-placeholder 10, value 10)
- profile callback (GetProfiles2) calls: 122; returns success: 122; empty out: 0
- profile path null count: 0; path matches fresh user store bool: true (122/122)

Conclusion: sys100-empty is caused by context hit with empty out (fallback
skipped at LE 0x4ce86 test eax/jne). Fallback itself never failed in this run;
providers were registered and reached. Full evidence note:
`investigation/evidence/append-20261014-config-get-probe.md` (outside repo).

## 2026-10-14 public FOCUS lifecycle dicset Get check

Ran a separate fresh-store experiment with the uninstrumented external baseline
runtime (no config observer overlay), the exact saved 23-key / ten-category
`0x04200003` Get fixture, and only ordinary IPC CREATE, FOCUS, AUX_GET, and
STOP operations. The worker ran network-disabled, UID 1000, product/config and
runtime mounts read-only, fresh user-store tmpfs, private socket, and normal
peer-UID validation. Worker: `build/kana-screen-ready-20261014-01/worker/atok-worker`
(SHA256 `6e5103c628154a3298e4f9b9a7ccddb8848e5c46a65fb14c18ebbc6229713b9e`);
runtime core SHA256 `b4f1f555844f60a4439b925622f41e9e8084c5add44fc3c785e23b9674c9d448`.

Sequence was CREATE(1) → ten Gets before focus → FOCUS(1,1) → ten Gets →
FOCUS(1,0) → ten Gets → CREATE(2), left unfocused → ten Gets. All 40/40
replies passed exact shape, command/category, section, key-echo, and reply-echo
validation. For every phase all ten sets had a nonempty/valid set-name value;
each had 1/11 returned system-dictionary values nonempty and 10/11 empty.
Thus the exact system-key results did not change across focus-in/out and were
also the same on a newly created unfocused context. Focus and unfocus emitted
no COMMIT or FORWARD. No KEY, LOOKUP, SAVE, or Finish operation was issued;
there was no learning input or requested profile save. This distinguishes the
public focus lifecycle from the previously observed unfocused-context result:
FOCUS alone does not make the system-dictionary values appear. This does not
test GUI host behavior or profile persistence beyond the fresh-store run.

Private controller, logs, and runtime copy: `/tmp/opencode/dicset-focus-lifecycle-20261014-01/`.

### Correction (2026-10-14): focus lifecycle sys-dictionary counts withdrawn

The preceding `1/11 nonempty, 10/11 empty` interpretation is invalid. The fixture
has 23 keys, but only `keys[2:12]` are the ten system-dictionary keys
(`システム辞書１`…`システム辞書０`). The old helper counted `v[2:13]` (11 entries),
thereby including a non-system setting, and used denominator 11. Its 23-key echo
validation remains distinct from this faulty count. The helper now extracts reply
values by exact key mapping (`dict(zip(replytexts[1::2], replytexts[2::2]))`)
and requires exactly ten system keys for each category.

No raw reply payloads or saved stdout metadata were present in the private run
directory, so before-focus, after-focus, after-unfocus, and context-2 system
nonempty counts cannot be recomputed read-only. All four earlier system counts
are withdrawn; no replacement count is claimed. Inspection also confirms the
helper never compared phase values against one another, so the previous statement
that phase values were identical is withdrawn. The helper did validate/echo all
23 fixture keys, but this does not validate the former system counts.

This correction does not affect the independent dynamic observation of 100
context hits with empty output and the associated skipped fallback; it remains
the observed decoding/root-cause issue. However, the lifecycle data do not
establish whether Focus improved system dictionary values. Corrected helper and
audit metadata: `/tmp/opencode/dicset-focus-lifecycle-20261014-01/run.py` and
`/tmp/opencode/dicset-focus-lifecycle-20261014-01/metadata-correction-20261014-01.json`.

### Fresh rerun with corrected counts and saved raw replies (2026-10-14)

Re-ran the lifecycle check in a new private directory
`/tmp/opencode/dicset-focus-lifecycle-20261014-02/` and unique Docker container
`dicset-focus-lifecycle-20261014-02`. This was a fresh worker/store; the prior
directory and its artifacts were not changed. The controller used the exact
fixture `/tmp/opencode/paux-dicset-fixture-20261014a/dicset-get-request-fixture.json`:
23 keys, with exactly `keys[2:12]` as the ten system keys. It decoded the 47
reply strings as `dict(zip(strings[1::2], strings[2::2]))`, verified all 23 key
echoes and reply/category/section shape for every reply, and asserted exactly
10 system values per set. The section-name echo and the value for `keys[0]`
were not counted as system dictionary values.

The sequence was CREATE(1), 10 Gets before focus, FOCUS(1), 10 Gets, FOCUS(0),
10 Gets, CREATE(2) left unfocused, then 10 Gets. All 40/40 replies passed
validation; each phase had 10/10 nonempty valid set-name values. Corrected
system-key counts (nonempty/empty across ten sets) were: before focus **0/100
and 100/100**; after FOCUS(1) **0/100 and 100/100**; after FOCUS(0) **0/100
and 100/100**; context 2 unfocused **0/100 and 100/100**. Thus the prior 1/11
interpretation remains withdrawn; with the correct ten-key denominator the
actual result is no nonempty system dictionary values in any phase.

The harness explicitly compared the ordered raw UTF-16 key/value pair contents
for each set, excluding reply token/context metadata, section echo, and other
header metadata. Against before-focus, exact pair values matched in 10/10 sets
after FOCUS(1), 10/10 after FOCUS(0), and 10/10 in the new unfocused context.
FOCUS(1) and FOCUS(0) emitted no COMMIT or FORWARD. No KEY, LOOKUP, SAVE, or
Finish request was issued; only public FOCUS/AUX_GET lifecycle operations (plus
CREATE/STATE/STOP) were used.

Worker was the unmodified `build/kana-screen-ready-20261014-01/worker/atok-worker`
(SHA256 `6e5103c628154a3298e4f9b9a7ccddb8848e5c46a65fb14c18ebbc6229713b9e`).
The unmodified external runtime used baseline `atokx3core.so` SHA256
`b4f1f555844f60a4439b925622f41e9e8084c5add44fc3c785e23b9674c9d448` and
`atokx3config.so` SHA256
`9d61cacf13a9fc1edd9826087d5c66a08d4d75d1b19fae1c34a14784cd014023`. The
worker ran as UID 1000 with network disabled, product/config/runtime mounts
read-only, fresh store tmpfs, private mode-0700 socket directory and normal
peer-UID checks; Docker root socket access was limited to the host controller.
Worker exited 0. No host config, GUI, user home, packages, or source/tests/guard
files were changed.

All 40 raw AUX_REPLY payloads are retained privately (mode 0600) under
`/tmp/opencode/dicset-focus-lifecycle-20261014-02/raw/`; metadata-only summary
and external harness are `metadata-result.json` and `run.py` in the same
directory. Raw payloads contain dictionary-setting values and remain outside
the repository. The aggregate raw-file checksum-list checksum is
`85426875d446415504d289a9f9c60dbf8bcb8649e72ee240bcfad9cac0c2af44`.

Conclusion: in this fresh-store test, Focus did **not** make system dictionary
values appear; corrected results also show exact pair-value equality across all
tested phases. This does not establish behavior in a GUI or a persisted profile.

## 2026-10-14 fresh-store GUI辞書Get互換

辞書セット画面のGet要求について、GUI roleかつopt-in済みで起動時fresh tmpfs attestationを通過したworkerだけを対象に、実LEの応答中の空システム辞書値をprivate profileから補完する処理を追加した。未知カテゴリGetは通常どおり転送し、対象カテゴリのGet shape・category/section一致・一意なキーechoを検査する。未知profile値の内容は保持し、値や辞書名の記録は行わない。profile parserの試験データは合成fixtureのみ。

Docker `atok-x3-test:bookworm` で32bit workerをbuildし、`build/dicset-compat-ready-20261014-02/worker/atok-worker` を使用した隔離fresh-store実LE試験はPASS: opt-out CREATE_GUI拒否、通常roleの入力方式GetとGUI roleの同Get一致、辞書カタログとの選択名照合、通常roleのGet前後不変、attestation不成立時のCREATE_GUI拒否。profile parser ASan/UBSan単体、Makefile `make test`（LeakSanitizer不安定のため `ASAN_OPTIONS=detect_leaks=0`）、Fcitx5 addon CTest 7/7、kana Save/Finish/readback/別context commit回帰もPASS。GTK2 real-shim Save/Finish試験もPASSし、workerは通常EOF終了した。

`tests/unit/test_readonly_fop.sh` は今回workerのprofile parser統合後、fixture worker sourceに `src/ipc/dicset_profile.c` のlinkがなくリンク失敗した。テスト変更は行っていない。実GUI・実ホーム・native Waylandでの確認は行っていない。製品設定／辞書・ユーザーデータはリポジトリへコピーしていない。

## 2026-10-15 profile境界修正・検証結果

`tests/unit/test_dicset_profile.c` のRED期待値に合わせ、lookup可能なsection/key suffixを全角数字１文字（０〜９）に限定した。未知section/keyはopaqueとして保持しつつ、parserの二次探索を有限にするため4096 entry・128 sectionでfail-closedする。単体試験はDocker ASan/UBSanでPASS。`tests/unit/test_readonly_fop.sh` のfixture worker compileへ `src/ipc/dicset_profile.c` を追加し、readonly FOP suiteはDockerでPASSした（assertion変更なし）。

fresh-store profile読取ではtmpfs root ownerを従来どおり実効UIDに限定した上でgroup/other write bits (`0022`) を拒否し、profile fdのfstat前後およびpath上のinode・size・mtime・ctime一致を必須化した。これは読取中の同一inode変更やpath差替えを検出してfail-closedにする補強であり、既存UID/socket/peer検査は緩めていない。

Docker `atok-x3-test:bookworm` で `make test` はPASS。`make check-propertyaux` はbuild、plan/menu、style/shim contractまではPASSしたが、既存 `test_shim_kana` 実行がstatus 2となり完走しなかった。個別の失敗位置をここでは特定しておらず、kana shim統合全体をPASSとはしない。`test_readonly_fop.sh` 単独は再実行してPASS。

新stage `build/dicset-compat-ready-20261015-01/` のworkerとPropertyAux artifactはDockerで生成した。`atok-x3-test:bookworm` imageにcmakeおよびFcitx開発依存がなく、addon再buildとCTest 7/7、実LE `check_dicset_compat.py` の新worker実行を完了できなかった。従ってstageは未完成でGUI起動に使用しない。旧stage `build/dicset-compat-ready-20261014-02/` は変更していない。生成物hash: worker `c3d0846a2c2af4f2858218fb90a890776a5cbd260cc0789a8713911fb77027ae`; `propertyaux/libiiimcf.so.3` `c84fe642a240415e458c97e29555c7ebfb1f2c4c5e470715c83ca3f34520c662`; `libiiimp.so.1` `dbb9fb1f221e10bbecbd4eec6e628382e711aee7ce67ceaea018cdc1fdb7eac6`; launcher `5330b0ccfaac6d7688ed1a21e559a283450c3b8bd4d53ceaaefd64b689623ba5`.

製品catalogとの辞書名matchは当時旧stage試験の事前証拠のみで、新stageの再確認ではなかった。GUI未確認。互換範囲はknown-shape GUI Getに限り、未知要求・保存・他設定の許可拡大は行わない。辞書画面validation解消を成功扱いしない。全検証はnetwork無効Docker内で行い、製品treeはread-only、storeはfresh tmpfs、ホスト設定や製品資産は変更・repo取込していない。

## 2026-10-15 GUI Get辞書セット名称の限定補完

利用者の明示承認を受け、既存のsource-compatibility Getに追加の限定項目として`辞書セット名称`だけを対象にした。承認の範囲は設定の保存・更新ではなく、既知Get replyの表示値補完のみ。profile parserはcanonical section `辞書セット`＋全角数字１文字と、exact key `辞書セット名称`の組だけをlookup可能にした。user dictionaryなど他keyのlookup拒否は維持。

GUI roleのknown Getについて、実LEの名称値がゼロ長、またはUTF-16で厳密に二重引用符2文字(`""`)の場合に限り、安全に読んだ同じcanonical sectionのprofile名称が存在し非空なら、その値をquote stripping済みUTF-8からUTF-16へ変換して補う。profile名が欠落／空／変換不能ならsynthetic nameを作らず元replyを維持（変換不能は全reply fail-closed）。実LEがその他の非空名称を返した場合は一切上書きしない。システム辞書10件の件数検査は名称とは独立に保持し、既存のsection/category一致も先に厳密検証する。user dictionary、学習値、他のprofile value、Save/Finish許可には拡張なし。

保存replyを正しく再parseした親セッションの照合では、40/40セット名がempty stringではなく、引用符のみの2文字`""`だった。従来「10/10のnonempty名称、各2 code unitあり」と解釈した記録は誤りであり撤回する。この誤判定は今回のGet補完範囲追加の根拠となった。証跡本文・このREPORTへ辞書名や生の名称値は転載していない。

親追加RED（`test_dicset_profile.c`の合成fixture keyと`check_dicset_compat.py`の厳密な空値条件）を変更せず、Docker `make test`を`ASAN_OPTIONS=detect_leaks=0`でPASS、`test_readonly_fop.sh` PASS、worker/PropertyAux shimを再build。実LE fresh-store `check_dicset_compat.py` はPASSし、通常role Get不変、各GUI replyで空／`""`名称の実profile補完、10 system-keyの別カウント、catalogに含まれる選択辞書の照合、unattested storeでのGUI role拒否を検証した。通常roleに対する補完なしも同runで検証。Dockerのfresh tmpfsは既定world-write modeでprofile root guardに拒否されたため、テストrunnerとGUI worker/propertyaux runnerのfresh store mountに`mode=0700`を指定し、guardを弱めずattestation条件へ合わせた。

最新worker SHA256 `5de78887d19f6151588c4fef9b6e074b56f498a1540b6173cc2a2c42baaddf65`。既存PropertyAux shim SHA256 `c84fe642a240415e458c97e29555c7ebfb1f2c4c5e470715c83ca3f34520c662`。Docker imageにcmake/Fcitx開発依存がないため最新sourceのaddon再buildとCTest 7/7は未実施。従って`build/dicset-compat-ready-20261015-01/`はworker/shimを含むがaddon未生成の未完成stageであり、GUI起動に使わない。native GUI未確認。validationが解消するとは主張しない。

### 2026-10-15追記: 新stage整備・先行記録の訂正

上記2039行の「addon未生成／未完成stage」は追記時点では正しかったが、その後の親セッション作業でstageが完成しており、現状説明としては撤回する。`build/dicset-compat-ready-20261015-01/`には最新source由来addon、worker、PropertyAux runtimeが存在する。親報告のDocker通常CTest 7/7、`ATOK_SANITIZE=ON`の`fcitx5-san` CTest 7/7（`ASAN_OPTIONS=detect_leaks=0`）、実LE `AuxService --inactive`／kana-save readback headless回帰PASSを受領した。保存後の`あ→ち`証跡は`build/kana-save-e2e-a47f83e7074e`。LSanは無効化されているのでリーク検証成功とは主張しない。native GUI保存成功とFcitx実LE readbackによるmode同期は未確認である。

起動script `tools/gui/start-kana-screen-trial.sh` のdefaultをこのstageに更新し、`ATOK_KANA_SCREEN_STAGE` overrideを維持した。必須addon/worker/PropertyAux runtime存在確認後、stage相対pathの`SHA256SUMS`を検証する。manifestは実行artifact5件を対象とし、別cwdでもscriptがrepo rootを基点にstageを解決してからstage内でhash照合する。新stageのmanifest（別途保存、旧stage／既存log不変更）:

```text
fa727b888c7408edd18f58c7773226f40bbcacfde58510ea2d17c053b0203f24  fcitx5/atokx3.so
5de78887d19f6151588c4fef9b6e074b56f498a1540b6173cc2a2c42baaddf65  worker/atok-worker
5330b0ccfaac6d7688ed1a21e559a283450c3b8bd4d53ceaaefd64b689623ba5  propertyaux/propertyaux-launcher
c84fe642a240415e458c97e29555c7ebfb1f2c4c5e470715c83ca3f34520c662  propertyaux/libiiimcf.so.3
dbb9fb1f221e10bbecbd4eec6e628382e711aee7ce67ceaea018cdc1fdb7eac6  propertyaux/libiiimp.so.1
```

profile `root mode 0700` attestationに合わせ、既存GUI/実LE runnerのfresh tmpfs指定もmode=0700となっている。安全検査は緩和していない。GUI role補完はsource-compatibilityであり、従来のopaque LE replyをそのまま扱う場合と区別する。利用者承認範囲はGUI roleのknown-shape Getにおける実LE空値／厳密な`""`への、許可済みsystem dictionary keyおよびcanonical `辞書セット名称`のprofile補完だけ。設定の保存範囲、通常role、非空実値、user dictionary、学習値、他keyは拡張しない。製品binaryは無変更。

このstageはcompiled＋headless passをもって画面試験準備済みとするだけで、GUI成功を意味しない。辞書画面の基本dictset error解消、native GUIでの保存、保存後Fcitx実LE readbackによるmode同期はいずれも未確認。表示停止時に無言の再試行をせず停止・log pathを共有する利用者手順を`docs/propertyaux-runtime.md`に記載した。実画面の起動は行っていない。

### 2026-10-15追記: launcher/controller stage伝搬のRED修正

親追加RED `test_worker_controller_forwards_selected_stage` が、`tools/gui/worker.sh` のDocker controller argvに`ATOK_WORKER_BUILD_DIR=<selected stage>`がなく、controller内`worker.py`が旧`build/worker`へfallbackする不具合を検出した。shellは選択stage（未指定時は従来どおり`$root/build/worker`）をcontrollerへ明示転送する。`ATOK_IPC_DIAG`は値が厳密に`1`の場合だけcontrollerへ渡し、通常未指定時は伝搬しない。controller内`worker.py`もこの明示opt-inだけを実worker containerへ転送する。既存worker.pyのselected build symlink/directory検査、UID/socket/peer checks、network無効、readonly product/runtime mounts、fresh store `mode=0700`を保持し、guardを緩めていない。

親REDを含むDocker plan suite 9/9、PropertyAux menu suite 7/7 PASS。`tests/fcitx5/check_gui_trial.py`は指定外部資産、`ATOK_TEST_IMAGE=atok-x3-test:bookworm`、container libraries、selected stage workerを明示して実行し、Fcitx addon isolated profile、fresh-store real-LE headless input/lifecycle、signal/duration stopまでPASS。ユーザーGUIは起動していない。`ATOK_IPC_DIAG=1`を用いた再実行もPASSし、flagはcontroller→workerに限定して伝わる。trace payloadは取得・記録していない。新stage `SHA256SUMS --check --strict`、shell構文と`git diff --check`もPASS。

利用者提供情報として、辞書セットは10件であり、表示順は標準辞書セット／人名変換辞書セット／郵便番号辞書セット／アクセサリ辞書セット／オプション辞書セット／一文字入力辞書セット／辞書セット7／8／9／0、正規Linuxインストールでは通常表示されるとの報告を記録する。connector隔離環境は純正binaryを動かしても正規インストールのIIIMF環境そのものではない。ゆえに正規環境でも非表示・製品不具合と断定せず、connector側の初期化／接続差をまず疑う。source profileの空値補完はこの経路を再現するものではなく、承認済みknown-shape Getだけの限定互換である。表示名のhardcode、fake Get値、互換scope拡大はしていない。

## 2026-10-15: native GET型 kana Save/Finishの限定転送

利用者がfresh trial `csC0yKYA`でPropertyAuxを表示し、dictcheckを通過した一方、kana保存時のnative `create_aux_getvalues_event`（event type `0x80005`、class 4、command `0x04200004`、`ni=5, ns=213`）が拒否され、worker Saveは0件だったと報告した。これは、shimの既存保存処理がSET型`0x80003`だけを対象にし、GET型`0x80005`側の`allowed_command()`にもSave/Finishがなかったためと確認した。旧mainのhost_property経路でもnative GET型Saveの使用を確認している。以前の診断では拒否branchに到達せず、baseline差異理由を観測できていなかった。

`src/propertyaux/shim.c`を最小変更し、GET型のcommand `0x04200004`（Save）と`0x0420000a`（Finish）だけを既存のopt-in、baseline、kana-only validation、pending/owner guardに合流させた。worker operationは引き続き`W_AUX_SAVE=9`であり、`W_AUX_GET=8`へSaveを混ぜない。baseline取得、通常のGET、SET metadata登録、style/query allowlist、unknown Save command、opt-out拒否は維持。metadata-only診断はGET型Saveでもvalidator拒否理由・pair counts・key fingerprintを記録する。未確認のGUI保存を成功扱いせず、worker DONE／実LE ACK／readback依存も変えていない。

Docker検証では合成shim fixtureのGET型Save/Finishをdirect worker roleおよびrouted AuxService roleで実行し、baseline GET→他key変更拒否→妥当なbulk Save ACK→unchanged/no-op Save ACK→native GET型Finish ACKまで確認した。`ATOK_IPC_DIAG=1`のGET Save fixtureでは拒否reason=`other_changed`、`changed_mode=1`、`changed_other=1`、expected/actual pairs=`2/2`と、妥当な変更の`accepted`およびworker request/reply/DONE=0を実際に観測した（synthetic fixtureのkey fingerprintのみで製品値ではない）。従来pipe Save/Finish direct/routed回帰、opt-out/read-only contract、bad worker ID、style queryもPASS。Docker `atok-x3-test:bookworm`で新stageのPropertyAux buildと`test_readonly_fop.sh`、plan 9/9、menu 7/7を確認。`atok-x3-fcitx5:resolute`の通常CTests 7/7およびASan/UBSan CTests 7/7もPASS（`ASAN_OPTIONS=detect_leaks=0`、LSan成功とは扱わない）。新stage `build/save-diagnostic-ready-20261015-01/`には最新sourceのaddon、worker、PropertyAux artifactsとessential artifact 5件だけを対象にした`SHA256SUMS`があり、manifest照合PASS。mutable build cache/logはmanifest対象外。fresh-store実LE GTK2 shim kanaの既存pipe Save/Finish/readback回帰もPASSし、worker normal EOF exit 0。

実LE harness `tests/propertyaux/test_shim_real_kana.c`はpipe Save/Finishを試験し、今回のnative GET型Saveを送るfixtureは持たない。実LEにnative GET型Save→Finish→readback/restoreを通す試験は未実施であり、必要な場合は親セッションへharness変更の可否を確認する。利用者による実GUI保存、保存後の実LE readback/mode同期は未確認。製品GUIを起動せず、製品treeはread-only、storeはfresh、ホスト設定・製品binary・製品資産を変更／repo取込していない。

## 2026-10-15: AuxService socketでのshim CREATE role誤送信

利用者報告のtrial `XucjHen2`でPropertyAux画面が起動せず、既存ログ
`/tmp/opencode/atok-gui-XucjHen2/propertyaux-menu/launch-70efa2bb48384d7bb8b7ad8ec21d267a/propertyaux.log`
に `shimworker_control id=1 type=10`、続いてFcitx AuxService `error=1`、shim `create_context=1001`
を確認した。shimは `ATOK_AUX_SOCKET`（Fcitx GUI-local AuxService）と
`PAUX_WORKER_SOCKET`（worker直結）を同一endpointとして扱い、kana opt-in時に常に
`CREATE_GUI(10)`を送っていた。AuxServiceのGUI-local protocolは`CREATE(1)`を受けてworker roleを
割り当てるため、最初のcontext生成時点で拒否されていた。これは辞書画面処理より前のpacket role不一致。

`src/propertyaux/shim.c`では接続時に選択したendpoint roleを保持し、AuxService経由はopt-inの有無に
かかわらず`CREATE(1)`、worker直結は従来どおりopt-in時だけ`CREATE_GUI(10)`とした。roleは
handle破棄時にクリアし、環境変数の後変更で接続roleが入れ替わらない。GUI-localのsession 1/2と
worker context割当ては変更していない。AuxService側でGUI roleを拡大許可する変更やguard緩和はしていない。

既存未コミットRED test `tests/propertyaux/test_shim_kana.c`のendpoint分岐を維持して実行し、direct
worker opt-inとrouted AuxService mockの双方でPASS。PropertyAux plan/menu・style query・readonly
contract/bad worker ID・shim kana contractもPASS。Docker `atok-x3-test:bookworm`（network none、UID
1000、外部tree read-only）で実施。既存Docker image `atok-x3-fcitx5:resolute`
（sha256:4631edda45313f22410900f6d6d0a0f6b214bb037d06bd6f10943c58b3bbe466）でCTest 7/7 PASS。
AuxService unit suiteも含むが、shim→実AuxService→workerのcombined CREATE往復を一つのassertで
検証するheadless試験は今回構成できず未実施。GUI/live controller試験は行わず、既存終了記録exit 0のまま。

新しい`build/dicset-compat-ready-20261015-02/`を作成し、旧stage
`dicset-compat-ready-20261015-01`は変更せず、旧stageのfcitx5 addon/workerを引継ぎ、新PropertyAux
shim一式で差し替えた。新stageの`SHA256SUMS`を再生成し全記載artifactを検証した。screen-trial
launcherのdefaultを新stageへ更新（`ATOK_KANA_SCREEN_STAGE` overrideは維持）。実GUIでの表示確認は
未実施であり、このstage作成をGUI成功とは扱わない。

## 2026-10-15: native GET型Save/Finishの実LE読み戻し

親セッションが`tests/propertyaux/test_shim_real_kana.c`を、純正と同じ
`iiimcf_create_aux_getvalues_event`によるSave/Finishに変更してDocker内で実行した。
実LEのGetでローマ字を確認後、GET型Save→pipe型の変更なしSave→GET型Finish→
実Getでかなを確認し、GET型Save/Finishでローマ字へ復元、実Getで復元確認までPASS。
各Save/Finishの実返信とDONE=0を確認し、workerは通常EOFでexit 0。
この試験は単項目の実LE経路であり、純正GUIの106項目一括保存成功を示すものではない。

使用worker/bridgeは`build/save-diagnostic-ready-20261015-01/`。
最新test binaryだけを別出力`build/get-save-real-20261015-01/propertyaux/`へ作成し、
旧stageを上書きしていない。ログは`build/get-save-real-20261015-01/logs/`。
初回runner呼出しは`ATOK_RUNTIME_DIR`未指定で起動前に失敗し、同変数を設定して再実行した。
製品・runtimeは読取専用、network無効、UID 1000、private socket、fresh tmpfsの条件を維持。
製品GUI・実ホームは未使用。GUIの保存許可範囲は入力方法一項目のまま。

## 2026-10-15: 入力方式だけ保存policy

利用者が明示承認した保存範囲を「入力方法だけ保存」に限定した。native bulk Saveに他の差分が
含まれてもそれらをworkerへ渡さず、入力・変換sectionのnamed `漢字入力モード`（Ｒ漢／カナ漢）のみを
実LEへ書く。対象mode不変時・非対象sectionでは、実workerのzero-pair no-op Saveを使い、opt-in policyの
pending ownerを保持して実Finishまで要求する。missing/unknown/duplicate target、unknown mode、invalid
shape/valueはfail-closed。従来strict APIとflag未設定時のother-change拒否は維持した。

追加pure API `kana_baseline_prepare_mode_only` と `tests/unit/test_kana_mode_only.c` は、既知baselineに対する
target mode変更＋other差分がmode pair一件だけを選ぶこと、mode不変時はzero pair、厳密APIがother差分を
拒否すること、未知mode/重複key/誤command・sectionが拒否され非対象sectionはno-opになることを確認。
native Save payload内の有効な未知非target keyも値として転送しない。

既存の未コミット `tests/propertyaux/test_shim_kana.c` を変更せず使い、PropertyAux fixtureへstrict default、
new mode-only env、native GET型Save/Finish、direct worker／routed AuxService roleを追加実行した。
mode-only fixtureはother keyを意図的に変更したdraftでもmock workerがmode pairだけを受信することをassertし、
legacy strict fixtureは同じ差分を拒否した。Docker `atok-x3-test:bookworm`（network none、UID 1000）で
`make check-propertyaux`全件PASS。Docker `atok-x3-fcitx5:resolute`でpure helper＋addon build、通常CTest 8/8と
ASan/UBSan CTest 8/8 PASS（`ASAN_OPTIONS=detect_leaks=0`でLSanは無効）。

新immutable `build/input-method-only-ready-20261015-01/` を旧stageから別directoryに作り、addon・worker・
PropertyAux bridgeを今回sourceでbuildし、`SHA256SUMS`生成後に全5 artifactを検証した。既存stageと製品資産は
変更していない。既存`tools/propertyaux_real_kana_runner.py`は明示時のみnew policy envをclient containerへ
転送する（worker containerへは転送しない）ようにした。同runnerでfresh tmpfs store上の実LE native
GET/Save/Finish、kana mode readback、roman restore/readbackまでPASSし、workerは正常EOF exit 0。今回のログは
`/tmp/opencode/input-method-only-real-20261015-02/`に保存し、既存証跡は上書きしていない。stage manifest
SHA256は`c7b31db3883e1bec9ed770599ae74b98557419836c8c1398c8aca31dab38bb3f`。
実LE helperはother-key差分を含まないため、その分離根拠はpure/mock testsであり、他設定値の実LE不変性を
実証したとは扱わない。native GUI、GUI後のFcitx readback同期、入力contextでの「あ/ち」確認は未実施。

GUI menu labelはnew env時に「ATOKプロパティ（入力方法だけ保存・他は破棄）」を表示し、起動scriptと
terminalにも制限を明記した。metadata-only diagnosticsにはpolicy、changed counts、expected/actual/retained/
discarded pair countsを出し、値や辞書名は出さない。説明を`README.md`、`docs/ipc-v1.md`、
`docs/propertyaux-runtime.md`へ追記。
変更はsource-only。network disabled、外部製品mount read-only、UID 1000/private socket、fresh storeを維持し、
製品binaryや実ホームを変更・接続していない。保存済みログは上書きしていない。

## 2026-10-15: mode-only backendの非target保存値と入力切替の追加確認

専用の新規fresh workerを使い、入力方法のscalar Save/Finish前後に同じworker内の生成profileを
メモリ上で比較した。全304項目のうち非target 303項目について、かな保存後・ローマ字復元後とも
変更・追加・削除は0。各保存後の実Getも期待modeに一致し、workerはexit 0。
helperはrepo外`/tmp/opencode/newuniqueprivate/mode_only_profile_audit.py`。
profile本文・保存値は出力やrepoへの取込みを行わず、比較はメモリ内のみ。
この確認は通常CREATEでのscalar backend保存であり、GUIの一括payloadを使った試験ではない。
一括payloadから他値を転送しない根拠は前節のshim mock/pure試験と区別する。

親セッションは最新stage `build/input-method-only-ready-20261015-01/` のworkerとFcitx test clientで、
headless実LE Engine/AuxServiceのinactive caseをDocker内実行した。保存・Finish・別GUI contextでの
読み戻し後、同じ入力contextが物理Aキーの「あ」から「ち」へ切り替わり、実commitも一致した。
証跡は`build/kana-save-e2e-a93f813d30b0/`。これらを実GUIでの一括保存成功とは扱わない。

## 2026-10-15: no-op native SaveのAuxService転送とFinish

利用者のfresh trial `kP3UN8F6`で、最初のmode Saveはworkerへ転送され、実LEから
`AUX_REPLY`（6整数、`0x04300004`）とDONE=0を受けた。一方、次のnative zero-pair
no-op Save（command `0x04200004`, `ni=5/ns=1`, token 31, pair count 0）は、
Fcitx `AuxService::validAuxPayload`のshape検査が`ns=3`のみ許可していたためworker到達前に
local ERROR=1となった。shim error=1001→GUI peer close→save callback false→input client中断、
worker EOF exit=0、controller cleanup SIGTERM=15の順を確認した。最初の実LE mode writeは
既に行われていたが、Finish未完了なので保存transactionの成功とは扱わない。fresh storeは破棄済み。
この試験で製品asset／実ユーザーデータは使っていない。

`src/fcitx5/aux_service.cpp`を限定修正し、Save commandの既存bulk shapeは維持したまま、
`ni=5/ns=1` shapeだけを追加した。構造・UTF-16検査後、値は既存の
`kana_noop_save_allowed`を必ず通し、その他の書込commandやbulk shapeは緩和していない。
dispatch済みのno-opもpending transactionとして記録し、実worker replyと成功DONEなしには
Finish成功にしない。owner/session/replay、Finish実ACK/readback要件は変更していない。

親セッションが用意したAuxService RED cases（missing Finish ACK拒否、mode Save→no-op→Finish、
no-op-only→Finish）を変更せず実行し、Docker normal CTest 8/8、ASan/UBSan CTest 8/8 PASS。
ASan時は`ASAN_OPTIONS=detect_leaks=0`であり、LSan検証とは扱わない。さらに新stageのworkerと
test clientを使ったfresh tmpfs実LE Engine/AuxService inactive試験で、mode Save後にnative no-op
Saveをworkerへ転送し、Finish実ACK、別GUI contextでのreadback、入力contextで「あ」→「ち」の
実commitまでPASS。workerは正常EOF exit=0。初回試験はresolute imageに32bit loaderがなく起動せず、
続いて`atok-x3-test:bookworm`を指定し、外部library mountなしで実行成功した。記録は
`build/kana-save-e2e-6a7af8dbff16/`。ホストGUI・設定・常駐daemonは操作していない。

旧immutable stageを変更せず`build/input-method-only-ready-20261015-02/`を作成し、addon、worker、
PropertyAux一式を備えた。essential 5 artifact manifestを生成して照合PASS。二つのscreen-trial
launcherの既定を新stageへ更新し、`ATOK_KANA_SCREEN_STAGE` overrideは維持した。headless成功は
native GUI保存やGUI後のFcitx readback同期を証明しない。

## 2026-10-15: Native Save raw-payload transfer opt-in

利用者承認方針に基づき、既存のmode-only Save policy／AuxSave=9は維持し、別の
`ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1`とworker wire operation `NATIVE_SAVE=11`を追加した。
worker GUI role作成は旧opt-inまたはnative opt-inのいずれかと起動時fresh tmpfs attestationを
要求し、operation 11はGUI role、attestation、空preedit、同じ所有者のSave/Finishを要求する。
既存UID/socket/framing/直列queue/実LE ACK・DONE境界とauto-replayなしを維持した。

`src/ipc/native_save_policy.c`はindex=4、count/frame安全性、prefix長、UTF-16のみを検査する。
04はsection＋pair数（`ns=1+2N`）を検査し、08/09はni=4/ns=2、Finish 0aはni=4/ns=0、
FinishStyle 0bはni=4/ns=1を検査する。style値はopaqueな文字列としてそのまま転送し、enum、
baseline、section/key/value比較、重複判定、delta縮約を行わない。未知command/03/07と不正構造は
拒否する。3つのstyle commandは専門確認済みのnative wire shapeのみを反映し、値の意味は調査していない。
共通reply shapeは実LEから受けた`ni=6/ns=0,[6,0,command+0x00100000,requestEcho,1,0]`を検査し、
改変せずGUIへ返す。worker/Addonは実DONEも確認する。LE status 1/0は全値保存の保証とは解釈しない。

Docker `tools/docker/check-fcitx5.sh`: normal CTest 9/9、ASan/UBSan CTest 9/9 PASS。
`make check-propertyaux`のplan/menu/shim direct+routed/readonly FOP試験はPASS。workerはbookworm
test image内で最新sourceからbuildした。fresh tmpfs real-LE IPC fixtureでnative bulk 04 Save→Finish、
未知fixture keyのreadback、native opt-in不足・通常role・未attested storeの拒否を確認した。
この実LE headless試験は製品のnative GUI画面や設定save成功を証明しない。08/09/0bの実LE operation、
純正GUI操作後のFcitx mode readback、native Wayland/XWayland GUIは未実施。加えてnew stageのFcitx test clientを
使ったheadless real Engine/AuxService→fresh tmpfs worker→実LE試験で、Native op11によるmode Saveと
zero-pair Save、Finish 0aの実ACK/DONE、reopen readback、Finish後mode Get同期、同じinput contextで
roman「あ」→kana「ち」の実commitまでPASS。GUI peerはmock protocol clientであり純正製品画面ではない。
このe2eでは08/09/0bを実LEへ発行していない。新stage
`build/native-save-ready-20261015-01/`を旧stageと分離して作成した。addonはfresh CMake build directory
でconfigure/build/CTest、workerとPropertyAuxは同stage配下へDocker buildし、5 artifactの
`SHA256SUMS`生成・照合がPASSした。旧stageのCMakeCache/製品設定をコピーしていない。
原製品assetはread-only、実home/user dataなし。storeはfresh tmpfs（未attested negative fixtureは
外部store path）に限定し、製品binaryは変更していない。

### 2026-10-15: native Save framing / enqueue-to-input barrier follow-up

単体validatorはbulk Save `0x04200004` の整数prefixを正確に5個とし、6個以上を拒否する。
UTF-16文字列中の埋込NULも拒否する。GTK/worker間の文字列はNUL終端表現なのでwireの残りを
切り捨てて別内容として処理する不整合を防ぐためのtext framing検査であり、設定値の意味・内容
filterではない。UTF-16 surrogate検査、未知key・重複key・任意値の受理、v3 echo=0は維持した。
native Saveの合法なenqueueが成功した直後にGUI owner-bound pendingを立て、実reply/Finish処理が
終わるまで同じinput contextからのraw keyをworkerへ送らない。異owner制限、複数Write中の同owner
Write、Finish owner check、unknown/missing ACK・DONE error・disconnect時のfail-closed/no replayは維持。

新規CMake directoryで構築したimmutable stage `build/native-save-ready-20261015-02/` の normal
CTest 9/9は9.13秒、ASan/UBSan CTest 9/9は8.94秒でPASS（ASanは明示的に
`ASAN_OPTIONS=detect_leaks=0`、LSan試験ではない）。開発イメージにCMakeがなかったためCMake/addon
試験は既存resolute image、32-bit worker/PropertyAux buildと隔離試験は既存bookworm imageを使用。
追加の従来`make test`は初回のASan実行で複数`AddressSanitizer:DEADLYSIGNAL`となり失敗したが、
同じDocker bookworm imageで`ASAN_OPTIONS=detect_leaks=0 make test`を再実行し全項目PASSした。
初回失敗の原因は特定していないため、LSanを含む既定実行の成功とは扱わない。
PropertyAux shimのdirect/routed native・legacy cases、strict read-only guard、IPC worker回帰はPASS。
fresh tmpfs実LE試験はnative bulk Save/Finish、opaque non-mode valueのpaired Get readback、未知
command/shape・non-GUI/default role・未attested store拒否をPASS。さらにheadless実Engine/AuxService
ではnative Save複数回→Finish実ACK/DONE→reopen mode readback→同一input contextの「あ」→「ち」実commit
をactive/inactive双方でPASS。これはmode同期と試したopaque fieldのreadbackであり、全設定保存の保証ではない。

stageは新規configure/buildからworker/addon/PropertyAuxを揃え、manifestはlauncherが使うessential
5 artifactだけを列挙してSHA256照合PASS。launcherの既定stageをこの新stageへ更新し、明示overrideを
維持した。native opt-inだけを有効化し、legacy Save flagとmode-only flagはunset。旧stageやそのcacheは
変更・コピーしていない。Dockerはnetwork無効、製品/source read-only、fresh tmpfs storeで実行。
GUI peerは模擬protocol clientであり、純正GUI/native Wayland/XWaylandでの実保存は依然未確認。

親セッションも最新stageの`check_native_save.py`をDocker内で再実行し、任意の非mode値を含むbulk
Save/Finish/readbackと、opt-in／GUI role／fresh store境界をPASS確認した。さらに同stageの
`test_fcitx_ipc`でnative inactive caseを実行し、複数Save・Finish・reopen後の「あ」→「ち」実commitを
確認した。証跡は`build/native-save-e2e-f656918929d1/`。初回はtest binaryを誤ってstageの`fcitx5/`配下に
指定し起動前にexit 127となった（`build/native-save-e2e-552d38358c59/`）。stage直下の正しいtest binaryで
再実行した結果であり、失敗記録は上書きしていない。全項目の保存結果検証や実GUI試験は行っていない。

### 2026-10-15: 純正 PropertyAux native Finish 0b / 0a の分離

利用者のfresh trial `DwVUVW7q` の報告では、辞書未設定警告を了承し、設定窓を閉じずにCancel後、かな入力へ
戻り文字が反映された。窓がFinish操作だけで閉じたことは確認されていない。保存画面ログ
`/tmp/opencode/atok-gui-DwVUVW7q/propertyaux-menu/launch-9f89199888ae4e199a54313821d68e42/propertyaux.log`
の474–489行では、native Save 04後にFinishStyle 0bの実reply/DONE=0があり、続くMain Finish 0aは
owner無しで拒否された。実GUIでの08/09/0b reply DONE=0は今回初観測だが、全設定値の保存readback保証ではない。
native 04 pendingと08/09 style pendingを別管理し、同じGUI ownerの0bはstyle完了だけとし、04 property pendingを
保持する。後続0aの実ACK/DONEでのみproperty transactionを完了する。08/09のみのstyle-only→0bは従来どおり完了。
shim・worker・AuxServiceで保存payloadの意味解釈や縮約を追加せず、直列dispatch、実reply/echo/DONE、owner境界、
no fake ACK/auto replayを維持した。

親セッションが追加したAuxService RED case（04→0b actual reply/DONE後もcallback無し・pending保持）は
Docker normal CTest 9/9およびASan/UBSan 9/9（`ASAN_OPTIONS=detect_leaks=0`）でPASS。
stage `build/native-save-ready-20261015-03/` は新規CMake configureからaddonをbuildし、workerとPropertyAux
artifactもDockerで再build、essential 5 artifact manifestを照合した。以前のstage artifact/cacheはコピー・変更
せず、opt-in native Save画面launcherの既定stageを03へ更新した。実LEの04→08→09→0b→0a連続シーケンス、
native headless active/inactive input readback、およびshimの両経路を含む回帰はこの実行では未確認。
したがって今回の修正はAuxService REDを満たしたが、純正画面ログ由来のworker/shim end-to-end原因・修正確認は
未完了である。LE status/ACKは個々または全設定の永続化を保証しない。ネットワーク無効・UID 1000・fresh store・
製品mount read-only・実ホーム未接続の方針を維持し、commitしていない。

### 2026-10-15 続報: two-stage Finish worker / shim / Engine 統合

親セッションが追加した未コミットの`tests/ipc/check_native_save.py --two-stage-finish`を変更せず使用。
stage 02 workerではSave 04→fixture string `connector-native-fixture`付きStyle Finish 0bが実ACK/DONE=0の後、
Main Finish 0aがworker error 1で拒否されるREDをfresh-store Dockerで再現した。stage 03では同じ隔離条件で
04→0b→0aを通し、Getによる全fixture値
`[入力・変換, 漢字入力モード, カナ漢, connector-native-fixture, arbitrary-value]`の期待値一致までGREEN。
実LE style packed valueの解釈・合成はしていない。このworker確認は04のbulk Saveに0b/0aを組み合わせたtwo-stage
Finishで、08/09 Saveの実送信は含まない。

既存`test_shim_kana.c`と`test_shim_contract.c`を`/tmp/opencode/aux-native-finish-harness/`へ複製し、そこでだけ
mock worker sequenceを拡張した（repository内testsは変更していない）。actual protocol frame shapeのAUX_REPLY
106＋DONE 105、request ID/session、token echo、statusをfixtureで検査し、0b payloadは既知の
`connector-native-fixture`。shimのnative Save pipe routeの後、0bを直接GET worker pathへ、Main 0aをpipe pathへ
流した。direct endpoint (CREATE 10) とGUI-routed endpoint (CREATE 1) の双方でPASS。これはshim/transport mock試験で
あって製品GUIやLE試験ではない。

stage 03 `test_fcitx_ipc`＋`worker/atok-worker`で既存`tests/fcitx5/check_kana_save.py --native`をactive/inactive双方
実行し、各々Save→Main Finish 0a→実mode readback→同じEngine contextの「あ」→「ち」commitがPASSした。
証跡ディレクトリは`build/native-save-e2e-98fab6f71da0/`と`build/native-save-e2e-f77353738a44/`。
ただし既存Engine test sequenceは04→0aのみで、0bを含むactive/inactive同期は未試験。`tests/fcitx5/test_client.cpp`
の`realKanaSaveTest()`、GUI child lambda内、既存bulk Save/no-opの後・Main Finish 0aの前に、以下を追加して親レビューを
依頼する: `integers({4,4,1,4,1,0x0420000b,0})`へ既知fixture文字列`connector-native-fixture`をappendして
`NativeAuxSave` requestし、replyの`0x0430000b`・echo 0・status 1・tail 0とDONE=0を既存`request()` helperで検証する。
その直後に既存Main Finish 0aを続け、mode Get readback・かな入力確認を現行通り行う。実Engine active/inactive二試行を
この2段Finish sequenceで再実行するまで、Engine二段Finish同期はGREENとしない。

利用者の`DwVUVW7q`ログには08/09のni/ns shapeと実reply/DONEは記録されているがpacked string payload/valueは記録されて
おらず、再利用可能なprivate payload captureは見つからなかった。したがって実LEの08/09 full sequenceは未確認のまま。
未知packed値は生成せず、製品binary解析も行っていない。stage 03のessential SHA256SUMSは再照合して5/5 OK。
stage 02・以前のstage・stage 03のCMake cacheは変更していない。全実LE試験はnetwork無効、製品/runtime assets
read-only、source read-only、UID 1000、fresh tmpfs store/socket、実home未接続で行った。製品GUI操作は未実施、commitなし。

### 2026-10-15 続報: Engine native 04→0b→0a active/inactive

親が`tests/fcitx5/test_client.cpp`の`realKanaSaveTest()`へ追加したnative Style Finish 0b requestと実reply shape／echo／status／DONE検査を確認した。既存stage 03のessential artifactは変更せず、fresh `build/native-finish-engine-20261015/cmake`をconfigureし`test_fcitx_ipc` targetだけbuild。stage 03 `worker/atok-worker`とこの新test binaryで既存`check_kana_save.py --native`をactive/inactive双方実行し、どちらもSave 04→Style Finish 0b→Main Finish 0a、実mode readback、同一Engine contextの「あ」→「ち」実commitまでPASS。証跡`build/native-save-e2e-a61772fdc13b/`（active）、`build/native-save-e2e-f873248f09cc/`（inactive）。ソース修正不要。stage 03のessential 5 SHA256SUMSは再照合5/5 OK。GUI製品画面は未操作。08/09の実LE full sequence未確認、全保存値readback保証なし、commitなし。

### 2026-10-15 利用者の学習先警告報告と同一session学習の切り分け（調査中）

利用者は純正設定画面で入力方式を切り替えて保存できたと報告。一方、OKで閉じる際に
「ユーザー辞書が設定されていません この辞書セットは学習しません よろしいですか?」
という趣旨の確認が表示されるという（正確な文言・trial名は未採取）。依頼対象は
明示的な単語登録ではなく学習先。利用者は変換後の学習らしい挙動も観察している。
画面だけが学習先を認識していないという仮説と、メモリ内学習だけという仮説を区別する。

coderCが既存probeを用い、製品mount read-only・network無効・fresh tmpfs・実homeおよび
既存store不使用で実LEを検証。同一sessionで`kanji`の先頭は「感じ」、3番の「幹事」を
実LEでcommitすると再変換の先頭が「幹事」になった。親もraw logの候補列とcommitを確認。
ログは`build/userdict-learning-unique/same-session-learning-candidate-order.log`、
SHA256 `8ee2eead176c99333292bf73f83c89c555f269b3f414b05ad684aaec8157e2a6`。
同ログには`atok20u1.dic`のopen失敗（ENOENT）、`atokrh.bin`および`atokch.bin`のopen成功も
あるが、それぞれの学習上の役割はこのログだけでは確定しない。

これはユーザー辞書への保存や、純正画面の警告が誤判定であることの証明ではない。
probeはCloseDesktop/CloseIF後に`_Exit`するため、通常のELF destructorを含む終了の証明でもない。
親が`tests/probe/check_learning_reopen.py`に同一fresh tmpfs内の別プロセス再openによる
保存学習の受入テストを追加し、coderCへrunner実装・実行を依頼。disassemblerには
警告の判定条件・画面とworkerの学習先参照差・画面保存時の空値上書きリスクを調査依頼中。
この時点で再open後保持および警告解消は未確認。実ユーザーデータには接続していない。

### 2026-10-15 続報: fresh tmpfs内の別プロセス再open後も学習を保持

親の受入テスト`tests/probe/check_learning_reopen.py`はmissing runnerでREDを確認した後、
coderCが`tools/probe/run_learning_reopen.py`を実装。Docker開発コンテナ内で受入テストPASS。
製品read-only・network無効・UID 1000の単一コンテナに新規tmpfsを割り当て、
2つの診断probeプロセスを逐次実行した。既存store・実home・製品設定画面は不使用。

- learn: `kanji`先頭「感じ」→3番「幹事」を実LE commit→同一session再変換先頭「幹事」。
- DestroySC→CloseDesktop result=1→CloseIF result=1→quick `_Exit`、process status=0。
- reopen: 同じtmpfsへ新しいprobeプロセスで接続し、先頭「幹事」を観測。
  CloseDesktop/CloseIFとも1、process status=0。

親もsummaryとraw logを確認。`atok20u1.dic`はlearn初回openこそENOENTだが、後続のopenは成功し、
commit時のflags=2のopenも成功。reopenでも同fileのopenが成功した。初回ENOENTだけをもって
ユーザー辞書未作成／接続不能とする解釈は撤回する。別プロセスでも学習効果が残ることは実証したが、
どのfileにどの学習データが格納されるかの厳密な帰属、純正GUIの警告原因および画面経由保存後の
学習先整合性は、この試験だけでは確定しない。quick-after-closeifはELF destructorを回避する
既存診断経路であり、通常終了全体の保証ではない。実worker/Fcitx/GUI経路の試験とも区別する。

証跡: `/tmp/opencode/learning-reopen-20261015-coderC-3/`。
SHA256:

```text
ac1258937aaa0e1d3d6f981b9822cd944bbc37b9d62b5612a90f4bb3406cbc79  learn.log
56011ca0565ce730712fecb4597ad7daa5eb05999b94f0150cacb3666498cc4c  reopen.log
08cbb00326e3d2141bd9bace45485aa70cbea060529ec2add99b47e4faff8b11  summary.json
```

### 2026-10-15 続報: disassemblerによる純正画面の学習先警告条件

disassemblerがPropertyAuxを解析し、成果をリポジトリ外
`/tmp/opencode/paux-userdic-warn-20261015/FINDINGS.md`に保存した。
逆アセンブル全文は同ディレクトリの`paux.dis.txt`に留め、製品資産とともにGitへ入れない。
親は解析メモを読み、以下を実測と分けて記録する。

- 静的解析: `CDicGakuDlg::chkDicset`→`chkMsgAtokUsrdic`→
  `chkAtokUsrdic`（0x08093df4）に、選択辞書セットのユーザー辞書名がNULLまたは空なら
  警告側へ進む分岐がある。非空名については辞書形式等の追加検査もある。
  この空名判定は「学習=する/しない」値そのものを検査する経路ではない。
- 既存のfresh-store辞書セットGet返信fixtureでは`ユーザー辞書`が`1,`（番号あり・名前空）、
  `学習`は`する`。この返信は上記の空名警告条件に一致する。
  ただし利用者の今回の画面操作におけるGet payloadを新規採取したものではない。
- 実測: 同一fresh tmpfsで、診断probeの学習と別プロセス再open後の候補順保持がPASS。
  `atok20u1.dic`へのopenも成功する。画面に渡る名前が空でも、LE側の学習が実際に
  保存される経路は存在する。警告だけから学習不能と判断できない。
  保存先の厳密なfile別帰属や、全辞書セットの番号解決規則まではこの試験では証明しない。
- 静的解析: `SendAAPSaveDicRegProperty`のユーザー辞書分岐（0x080bf676）は
  名前がNULL/空なら当該keyの追加をskipする。したがって、この空名分岐については
  純正GUIが「空名のユーザー辞書key」をSaveへ追加する経路ではない。
  これはnative Save全体の安全性や、他の値・全画面操作の保存結果を保証しない。

結論: 利用者の「workerでは学習し、設定画面だけ認識できていない」という観察と整合する。
最も有力なのは、GUI向けGetに辞書名が載らず、画面の検証が空名を未設定と扱う接続差。
実LEの学習機能そのものの接続不能は隔離試験では再現しなかった。
今回の変更は診断runner・受入テスト・記録のみ。名前の固定値注入、ユーザー辞書Getの
補完拡大、警告抑止、製品binary変更、既存辞書接続は行っていない。
純正GUIの警告解消、GUI保存前後の学習保持比較、実worker/Fcitx経路の再起動後保持は
未確認であり、修正済みとは扱わない。

### 2026-10-15 接続修正: fresh profile由来のユーザー辞書名をGUI Getへ限定補完

利用者から警告解消の接続修正を依頼された。親の
`tests/ipc/check_userdic_connection.py`をcoderCが実行し、同じworkerのFOCUS前・後・
「幹事」実commit後でも、全10セットの通常role/GUI roleのユーザー辞書値が`1,`のまま
であることを確認。RED観測はrepo外
`/tmp/opencode/userdic-connection-red-20261015-attempt2.json`。

次にcoderCが同一の安全条件でfresh profileの該当項目だけを観測。
各辞書セットの`ユーザー辞書`には実際には`1,atok20uN.dic`（N=セットの1〜9,0）があり、
FOCUS・学習で変わらなかった。証跡は
`/tmp/opencode/userdic-profile-observation-20261015-rerun.json`。
この事実から、先頭の`1`を辞書ファイル番号・セット番号と同一視して名前を生成する
従来の説明は不適切。正規profileのbasename自体を使う必要がある。

親はprofile helperのRED unitと実LE受入テストを追加。coderCが以下を実装した:

- `dicset_profile_userdic_value()`は実LE値が厳密に`1,`のときのみ、正規sectionの
  profile値を参照。候補値は`1,`＋NAME_MAX以下のASCII basename（英数字・`.`・`_`・`-`、
  先頭`.`禁止、末尾`.dic`）に限定。型prefix不一致・空名・path・余分なcomma等は失敗。
  key欠落時は不変、非空の実LE値・未知形式も不変。名前の固定値生成はしない。
- 既存`dicset_profile_lookup()`のallowlistは拡大せず、専用helperでだけ値を取得。
  parserはユーザー辞書項目にも既知keyとしてquote/backslashの厳密検証を適用。
- workerの既知shape・GUI role・fresh tmpfs attestation済み経路だけで補完する。
  通常role、Save処理、製品binaryは変更しない。

検証: helperの未定義symbolによるRED後、通常unitおよびprofile ASan/UBSanがPASS。
Docker実LEで`check_dicset_compat.py`、`check_native_save.py --two-stage-finish`、
`check_userdic_connection.py --save-userdic`がPASS。全10セットの名前補完と対象外値の不変、
標準セットのexact返却値を04 Save→0a Finishへ送って再Get一致、入力context再作成後の
「幹事」先頭候補維持を確認した。全`make test`は初回PASS報告がある一方、後の採取付き再実行は
`test_kana_baseline`でASan DEADLYSIGNALが発生。今回変更したprofile unitは独立再実行でPASSだが、
全suiteの安定PASSとは扱わない。

実行コマンド・log・JSON・SHA256はrepo外
`/tmp/opencode/userdic-gui-prep-evidence-20261015/RUNS.md`および同directory。
親は実装diffとRUNSを確認し`git diff --check`も成功。
新規stage `build/userdic-gui-ready-20261015-01/`をcoderCが作成し5 artifact manifest照合PASS。
workerは新規`build/userdic-ready-20261015-01/worker/atok-worker`、addon/launcher/shimは
stage03の検証済みartifactを再利用。既存stage03は上書きせず、前後manifest検証・hash一致。
新manifest SHA256は`7b325056c7295eda256c3fa271c38300e7d782f3931a0e4839c5ba46a51f5816`、
worker SHA256は`993590263b31a923299f442d580ccd53ad42ccf7f63b081963a22629114c3da6`。

この時点では純正GUIの辞書名解釈・CheckAtokDic・packed Saveとの整合をdisassemblerが解析中で、
GUI利用開始は保留。純正GUIでの警告解消は未確認。ホストFcitx/GUIは起動せず、実home/既存storeは
未接続。今回のnative限定key回帰を純正画面の保存成功と同一視しない。

### 2026-10-15 最終照合: 純正形式の確認と10セットSave回帰

disassemblerがrepo外`/tmp/opencode/paux-userdic-normal-20261015/FINDINGS.md`へ追加解析を保存。
純正`atokx3config.so`のユーザー辞書Get getterはbasenameに固定format`1,%s`を適用する。
先頭`1`は辞書番号ではなく固定リテラルであり、今回のprofile由来basename補完は純正形式と一致。
GUIのdecode/Saveもbasenameを扱う。ユーザー辞書検査はmemory catalogで名前を照合し、
catalog missでは当該警告を出さない経路があり、未作成default辞書名がただちにinvalidとはならない。
ただしLE内部の名前bufferが空のままになる全原因・合法的初期化経路の網羅は未完了。
製品不具合と断定したり、私有API呼出しや製品binary変更で解決したとは扱わない。

親は受入テストの`--save-userdic`を全10セットへ拡張。coderCが同一fresh tmpfs workerで
全セットの実測GUI返却値をそれぞれ04 Saveし、0a Main Finish後の全10再Get完全一致を確認。
通常role値は不変、標準セットの通常input context再作成後も「幹事」が先頭でPASS。
これは10セットの設定値往復であり、実変換による全セットの学習先確認ではない。

証跡: `/tmp/opencode/userdic-gui-prep-evidence-20261015/userdic-save-all-10.json`、
SHA256 `527965f3735861cd6eb0bc6d447a2f196ec4bdfe6e39c60632d3f6644aa2af34`。
Docker dev内のrepository auditもPASS（596 files、binary/archive/asset tree混入なし）。
新旧stageのmanifest再照合PASS、旧stage03 hash不変。

以上を受け、親は`build/userdic-gui-ready-20261015-01/`をfresh-store限定の
利用者手動GUI確認候補とする。解析待ちの使用保留は解除するが、GUI動作成功の宣言ではない。
起動には既存launcherの`ATOK_NATIVE_SAVE_STAGE`指定を用い、default stageは変更しない。
手順・期待結果・ログ・停止/戻し方は`docs/propertyaux-runtime.md`末尾に追記。
利用者による警告解消・保存後再表示・入力/学習確認は引き続き未確認。
試験storeは停止時に破棄され、実home・既存userdataへの永続接続は今回も未実装。

### 2026-10-15 利用者確認: 純正設定画面のユーザー辞書警告が解消

上記接続修正の手動確認を案内した後、利用者から「警告消えましたね。学習は元々されてそう
でしたし、今回の変更でも特に問題なさそうです」と報告された。
純正設定画面での警告解消は利用者確認済みとする。学習については利用者の観察として記録し、
操作別の定量的な回帰確認や再起動後保持の実機証明とは扱わない。
trial path、使用stageのhash、入力アプリ・経路、保存後再表示・再起動の個別結果、ログは未採取。
Dockerでの全10セット設定値往復・標準セット学習保持と実機報告を区別し、全セットの実変換、
通常終了全体、実home・既存辞書への永続接続まで確認範囲を広げない。追加の本体変更は行わない。

### 2026-10-15 コミット前の別セッションレビュー・再検証

利用者の依頼で変更をレビュー。GUI known-shape・fresh attestationの既存境界内でのみ
厳密な`1,`を同sectionの安全なprofile値で補い、通常role・一般lookup・Save処理を
変更しないことを確認した。Docker内でprofile unitの通常版とASan/UBSan版
（`ASAN_OPTIONS=detect_leaks=0`）を再コンパイル・実行しPASS。LSanや全suiteの安定成功は
主張しない。repository working-tree auditも596 filesでPASS。

manifest検証済み`build/userdic-gui-ready-20261015-01/worker/atok-worker`に対して
`check_dicset_compat.py`、`check_native_save.py --two-stage-finish`、
`check_userdic_connection.py --save-userdic`を再実行し全件PASS。
全10セットの辞書名Save/readback、通常role不変、標準セットのinput context再作成後の
「幹事」先頭候補維持を確認した。`tests/probe/check_learning_reopen.py`も別のfresh tmpfsで
再実行し、別probeプロセスで再open後の学習保持とCloseDesktop/CloseIF成功を確認。
quick exitの制限は従来どおり。stageの必須5 artifactのSHA256も全件一致した。
今回のレビューではホストGUI・通常ユーザーデータは操作していない。

### 2026-10-15 辞書系ツールの入口調査（実装前）

利用者から、ATOKパレットを入口として辞書ユーティリティ・文書学習・辞書インポート・
辞書・学習設定をまず調査するよう依頼された。開始HEADは
`394025692004fd61892bb2ffdb7de751efda3144`、既存の`D AGENTS.md`は維持。
disassemblerが製品資産read-only・network無効のDockerで静的解析し、coderCが
既存connectorのソースから再利用範囲と制約を調査した。製品GUIや実home・既存辞書は不使用。

辞書ユーティリティは独立`DicUTAux`（AUX index 5）、辞書・学習設定は既存`PropertyAux`
（index 4）。パレット表示／メニューは`BasicAux`。auxdの実行名表とfd 3/4を渡すexecl経路を
静的に確認した。単語・用例ファイルの一括取込みと辞書合併は同梱ヘルプでもDicUT内の機能で、
旧辞書変換には別CLI `atokx3diccvttool`がある。文書学習の独立入口は未確認。
「AI辞書トレーナー」等のラベルだけで機能実在とは判断せず、逆に別binaryや同名文字列の
不在だけで全モードを含む機能不存在とも断定しない。

既存bridgeはPropertyAuxの既知index/command/shape・fresh storeに限定されており、
辞書編集のGet/Set・開始終了・直接ファイルI/Oには別途調査と対応が必要。
辞書`.dic`の実編集がGUI直接かLE中継かは未確定。メニュー整数command値、文書学習等の
ラベルの実接続、aux moduleのload主体はdisassemblerへ追加照合を依頼。
詳細と次の順序案は`docs/dictionary-tools-investigation.md`。
解析全文はrepo外`/tmp/opencode/palette-dictionary-entrypoints-20261015-01/`に保持。
今回はconnector実装・allowlist変更・新GUI起動・辞書編集をしていない。

追加照合の結果（repo外`ADDENDUM-20261015T1210.md`）:
DicUTの`OnAAPNegotiate`→`StartMyAAP`がGetDicSet/GetDicUtil/GetDicLearn/
GetInputTransfer/GetVer16DicRead/GetDicFileList0を順送する静的経路を確認。
登録・作成・検索等にもAAP送信／replyの処理があるが、実送信・全ファイルI/Oの網羅は未確認。
aux moduleのload主体をiiimdとする初報は撤回し、library経由のdlopen導線までを確認範囲とする。
メニュー項目→整数commandの中間対応表は追加追跡でも確定できず未確認として残す。
利用者からも文書学習はWindows専用かもしれないとの補足があり、文書学習は保留、
実体のあるDicUTAuxを優先する。各OSでの機能の有無は断定しない。
次の候補はDicUTAux固有の初期handshakeとreply形を確定し、fresh storeで単独接続・
初期表示を目指すこと。パレット全体の再現を先に必須とする根拠はまだない。
本調査で実装・GUI起動・辞書書込みは行っていない。

### 2026-10-15 DicUT単体の接続・初期表示へ着手（途中経過）

利用者がindex 5の通信・初期化対応とDicUTAux単体の接続・初期表示を承認。
その後、個別command拒否によるGUI停止を繰り返さず、disassemblerで影響を確認した通信群を
広めに許可する方針が示された。実行環境の隔離を緩めず、許可粒度を見直す。

親は`tests/unit/test_dicut_plan.py`、`tests/ipc/check_dicut_permissions.py`を追加。
coderCが専用opt-in/worker role/wire type 12・13、専用起動planとworkerへのopt-in伝播、
shimのtool binding入口を実装。旧workerで権限RED、新workerでGREEN、Dockerで起動planと
既存PropertyAux検査・repository auditの成功報告。親がGUIのIM/session bus隔離を追加REDにし、
`LANG`・`GTK_IM_MODULE`・`XMODIFIERS`・専用DBUS addressの明示後に3件GREENも確認報告を得た。

ただしtype 13は現在stubで、実LEの初期通信・AuxService経由・GUI表示は未実装／未検証。
専用planも起動argvを作る足場であり、手動GUI起動手順はまだ提供しない。
disassemblerへ初期handshakeの具体値と、namespaceごとの副作用・直接I/O・外部実行の確認を
依頼中。許可範囲は解析根拠を受けて拡張する。既存作業ツリーと製品原本は維持。

### 2026-10-15 DicUT真正GUI・実LEの初期表示がPASS（直接接続）

disassemblerの追加照合でDicUT正規帯は`0x052000xx`、Propertyは`0x042000xx`、
replyの差分は`0x00100000`と訂正された。初報の書込みprimitive網羅やexec経路不存在は
依存SO・間接call未網羅のため静的範囲に限定。安全性はtrusted製品・同UIDpeer・
製品ro・network無効・実home無し・fresh tmpfsの複合前提とし、全関数の安全を断定しない。
ユーザー指定に従い、index/tool/roleとbounded framingを保持しながらfamily単位で中継。
type 13はGetValues経由でも変更操作に到達し得るため、親が13/14双方の空入力barrierを
実LE REDへ追加し、coderCが13にも適用してPASS。PropertyAuxのSave許可とは分離する。

既存imageにXvfbが無かったため、製品非同梱の検証用Dockerfile/imageを追加。
ホストpackage・設定は変更せず、image依存取得と製品実行(network無効)を分離。
初回真正GUI試験は`/tmp/opencode/dicut-initial-20261015-08/`に保存し、
window200×200/IsUnMapped、generic登録`[5,0,1,1,5]`、初期Getゼロだった。
親が自作shimを確認するとSTART/Launchがindex4固定。親のshim mock REDは
DicUT START5・登録対象5・Launch5・正規052帯中継を要求し、coderCが修正してGREEN。

また親は証跡判定のREDを追加し、GUIログだけでは成功としないことを要求。
`initialization_evidence()`がworker実reply整数とGUI request/reply/DONEを照合する。
実workerログ欠落やowner/cmd不一致で成功にしないunitもPASS。

最終直接接続試験`/tmp/opencode/dicut-initial-20261015-14/`:

- 真正`/opt/atokx3/lib/client/xaux/DicUTAux`、実LE、コンテナ内Xvfb、fresh tmpfs、
  UID1000、製品ro、network無効、ホストdisplay不使用。
- window IsViewable、668×602。
- 17要求＝実Negotiate 1件＋初期Get返信16件。ID/session/cmd/count/seq/DONEと
  worker実reply整数を照合。初期shape検査PASS、未完了0、rejection 0。
- `make check-propertyaux`、`make check-ipc`、`make test`、Fcitx CTest9/9 PASS報告。
  先行実行でASan DEADLYSIGNALがあった事実は取り消さず、今回の実行成功と区別する。

親もsummaryと判定ソースを確認。SHA256:

```text
f74c07f8de1eb6cedfa268e13939e45844874c0d83de673d6a12284688450899  summary.json
0fe4f1ae4e2b4d05ccaced628b4cebf0f445dc0a1a0cc9cbf97e51c4f668751a  gui.log
e3af54a8ea9f37d252cdd35786cf25ef9c02c576b5ca28f6392c4d913b48cea5  worker.log
04103d606d00697b1f92a92d939ab69a8a606c0fbb04c05da9f82fc8aba058a5  window.json
```

Fcitx AuxService経由の真正GUI試験と手動確認用stage/CLIは次の工程に残る。
初期表示を辞書編集・登録・削除・取込み・合併やホストGUI入力成功の証明にはしない。
試験cleanupによるプロセス停止は通常終了全体の保証でもない。実home・既存辞書は未接続。

disassembler追加メモ`/tmp/opencode/dicut-initial-protocol-20261015-1135/ADDENDUM-20261015T14.md`
では、OnAAPLaunchのgate条件とindex5/ff100003の整合を確認。GetDicSetは10セット分loopし、
他の初期取得と合わせ16 Getになることがcallsiteと外部実ログで一致した。
共通Getのint[3]はseq、int[4]はsubselector。handler名だけで応答形式を一律とせず、
実返信のni/nsを使う。依存SOの間接call・全変更経路の未網羅という制限は維持する。

### 2026-10-15 DicUT AuxService経由の真正GUI確認と手動stage完成

親が`check_dicut_initial_view.py --via-aux-service`のREDを追加し、coderCが真正GUI→
実AuxService/AsyncClient→実workerのheadless relay fixtureを実装。
GUI session1とworker session100の対応をrelayログとworker実replyで検証した。
17要求のID/session/command/seq/count/DONEが一致し、Negotiate＋初期Get16件、
pending0/rejection0、window668×602・IsViewableを確認。直接接続も新stage artifactで再確認PASS。
このrelayは本番実装クラスを使うが、Engine全体やホストFcitx/Wayland/XWaylandはロードしていない。
親もrelayの照合ソース・実行記録を確認し、成功範囲を限定する。

新規stage`build/dicut-initial-ready-20261015-01/`は新configure/buildのworker/addon/shim等
5必須artifactとmanifestを含み、製品資産・userdata・build cacheは含まない。
照合後に書込み不可とし、既存stageを上書きしない。新CLI・起動scriptはstage manifestと
private trial/socket/UID/local displayを検査し、稼働中のホストFcitxは勝手に停止せず拒否する。

最終回帰はmake test/check-propertyaux/check-ipc、Fcitx CTest9/9、audit607 filesがPASS。
make testは先行実行でprofile unitのASan DEADLYSIGNALがあり、再実行でPASSしたことを区別する。
親が案内文の「No dictionary writes are allowed」「DicUTAux is read-only」を不正確と判断し
REDを追加。coderCが文言のみを、初期表示確認済み・編集未検証・fresh storeへ書込み得る旨へ訂正、
plan unit5件PASS。PropertyAux Save opt-in非継承を、DicUTの書込み禁止と混同しない。

証跡directory: `/tmp/opencode/dicut-final-20261015-01/`。
既存RUNS/log/manifestは上書きせず文言訂正addendumを追加。SHA256:

```text
fd982a45060d571b4e0c5d31d50b12db4a28b3c3140b3befa7a96dc7bf80adfa  SHA256SUMS（証跡manifest）
f463b106161157a1acb86869e4c4453f43238ac2d64176c153275c26b23bd2b5  via-aux-service/summary.json
f1887cd7347cb842346ad890f89abee47f1a685591376359072aac4b7fb9ec11  stage SHA256SUMS
```

利用者手動確認手順を`docs/dicut-runtime.md`に記載。ホストGUI表示・閉じる・GUI後入力は未確認。
辞書編集・登録・削除・取込み・合併の成功や正常な製品Stop/DONEを保証しない。
実home・既存辞書に接続せず、試験storeは停止時破棄する。commitはしていない。

### 2026-10-15 Fcitx右クリックメニューへDicUT追加

利用者から、設定画面と同じFcitx右クリックメニューに辞書ユーティリティを追加し、
本番でも同じメニューを使いたいとの依頼。親がEngineのメニューREDを拡張し、
`atokx3-dicut`と安定した「ATOK辞書ユーティリティ」ラベル、専用opt-in、status area登録、
未初期化時起動禁止、idle時のdirect argv/session/display/Xauthority/owner引渡しを要求。
Python REDは起動毎のログ分離、二重起動拒否、symlink拒否、owner identity、
owner終了/Ctrl+C時の該当GUIコンテナだけの停止、wrapperの設定伝播を要求した。

coderCがEngine action・CLI `--from-menu/--owner-pid`・wrapperを実装。
PropertyAux actionも維持し、AuxServiceは同時に一つのGUI roleを扱い、終了後に別roleへ切替える。
PropertyAux保存許可の追加や実home接続は行わない。
新stage `build/dicut-menu-ready-20261015-01/`を作成して必須5artifactを照合し、
起動scriptとDicUT CLIの既定を更新。既存stageは上書きしていない。

Dockerでnative/ASan CTest各9/9、DicUT menu5/plan5/evidence4、PropertyAux menu7がPASS。
新stageで真正GUI＋実LEの直接／AuxService relay初期表示回帰もPASS、repository auditもPASS。
親はEngine/AuxService/wrapper diffと手順を確認。ホストGUIでの右クリック操作は未実施。

証跡: `/tmp/opencode/dicut-menu-evidence-20261015-01/`。
SHA256:

```text
e2d8220556644d405d176caa24aafa588a9cc8f562c6851b5e2e0cbc3bf8852a  new stage SHA256SUMS
259ac8800dc02b0ac7bd1636a239e33deb461c987b6c156b101e53468dadd86d  evidence SHA256SUMS
```

手動手順は`docs/dicut-runtime.md`の右クリック起動を推奨に更新。
メニュー起動ログはtrial内`dicut-menu/launch-…/dicut.log`。
実際の表示・閉じる・再表示・GUI後入力は利用者確認待ち。今回のmenu追加は、
本番実userdata接続・辞書編集・取込みの動作保証を意味しない。commitはしていない。

### 2026-10-15 利用者確認: trial e3nrMCBKでDicUT表示成功

Fcitx右クリックメニュー起動の案内後、利用者から「e3nrMCBK 表示できました」と報告された。
trial識別子`e3nrMCBK`でのDicUTAux実機初期表示を利用者確認済みとして記録する。
この報告だけでは閉じる・再表示・GUI後入力・登録／削除／取込みを確認したとは扱わない。
使用stageのhash、入力アプリ・Wayland/XWayland経路、実ログは未採取。
追加の本体変更や実userdata接続は行わない。

### 2026-10-15 DicUTから指定語を登録・一覧・1文節変換する受入へ着手

利用者が指定した表記・読みの1語を、品詞「固有人他」、登録先「標準辞書セット」で登録し、
語句一覧と1文節での実変換を確認する目標。ユーザー値はrepo外のprivate fixture
`/tmp/opencode/dicut-registration-target-20261015-01.json`に保存し、source/testsへ埋め込まない。
親が汎用`tests/probe/check_dicut_registration.py`をREDとして追加。

Docker fresh workerの未登録baselineでは、指定romajiから正しい読みになる一方、
全体語句の候補はなく、先頭部分のみreverse・末尾underlineだった。証跡は
`/tmp/opencode/dicut-registration-baseline-20261015-02/`。この時点では文節数は断定しない。

disassemblerが登録AUXを解析。訂正後の根拠はrepo外
`/tmp/opencode/dicut-register-protocol-20261015-1420/ADDENDUM-20261015T1640.md`。
品詞「固有人他」は4、登録はindex5・`0x0520002c`・ni7/ns3、
文字列は辞書basename／読み／表記。応答`0x0530002c`・ni6/ns0のints[4]非zeroが成功。
ints[3]はtransport stampで固定値ではなく、後続2flagは英字大小区別・抑制登録。
初報の「読みと表記は同じ」「固定stamp」「0成功」「最終flagは残値」は撤回し採用しない。
decoration切替点から文節境界を直接断定する説明も撤回。単文節は公開preeditの全域activeと
左右文節移動の行動証拠として検証する。

真正GUIをXvfbで操作した`/tmp/opencode/dicut-registration-ui-capture-20261015-07/`には
登録要求／返信と、指定読み・表記・品詞・登録markerを含む一覧画像がある。
初回「payload不一致」とされた理由を親がreviewすると、自作shimのcapture formatterで
UTF16の下位byteをmaskしていなかった。通信自体ではなく16進ログ表示の誤りだった。
親はsynthetic BMP/surrogate pairのwire bytesとcapture表示を比較するREDを追加、
coderCがformatterだけを修正。診断opt-inは親テストのcapture区間に局所設定・復元し、
通常envの`make check-propertyaux`もPASS。

次のfresh `/tmp/opencode/dicut-registration-post-20261015-07/`で登録文字列のraw exactと
成功ACKを確認したが、post-conversion JSONは未生成。別の失敗run03は登録tabを選択せず
検索欄へ入力していた自動操作ミスであり、connectorの登録失敗とは扱わない。
登録tab選択後のrun07のworker末尾はread timeoutに整合するdisconnect10。
親reviewで、relayのtrigger timerがloop実行前にscope終了すること、us単位で100秒になっていること、
Engine相当のheartbeat欠如、post key数検査のoff-by-oneを指摘。
親は`tests/fcitx5/check_dicut_relay_post.py`に、12秒idleでも接続維持し、trigger後5秒以内に
同じnormal sessionで変換・左右移動・実commitを記録するREDを追加してcoderCへ修正依頼中。
workerのtimeoutや隔離を緩める回避は行わない。

`one_segment_evidence()`の合成unit3件はPASSだが、これは実単文節の証明ではない。
現時点では最終の登録→一覧→同worker変換／実commitの受入はRED。
全試験は実home／既存store非接続・製品ro・network無効・fresh tmpfs・UID境界を維持。
実機の登録操作や、利用者trialへの指定語投入はエージェントが実施したものではない。

### 2026-10-15 指定語登録・一覧・1文節変換／実LE commitの受入PASS

post試験の中間snapshotが空だった原因は、fixtureがnormal要求に伴う全sessionのsnapshotを
owner検査なしで採取し、空のGUI sessionの状態を使っていたことだった。
親が第2GUI contextを併存させるREDを追加し、coderCがreply.sessionの選別を修正。
heartbeatとtimerの修正、EOF exit0（STOP成功とは別）の期待値も源コードに合わせ、
12秒idle後に同じnormal sessionでpost変換を駆動するREDがPASS。

owner訂正後のSpaceでは指定表記へ変換できていたが、普通のRight/Leftで読みへ変化していた。
親が同梱helpテキストを確認すると、ATOK標準の普通の矢印は文節区切り変更、
注目文節移動はShift＋矢印だった。出典は製品helpの`appendix/aw_key_atok.html`および
`at02_first/aw_correct_bunsetsu_chg.html`（本文・変換済みhelpはrepo外）。
親のREDをShift modifier1へ訂正し、実キーのmodifierも証跡へ記録。

fresh run`/tmp/opencode/dicut-registration-post-20261015-12/`で、真正GUI登録と一覧の後、
同じnormal session100のSpace→ShiftRight→ShiftLeftで指定表記全文・UTF16全域reverseが維持され、
Enterによる実LE commitも指定表記と一致した。文字列や確定を候補cacheから合成していない。
これは公開操作による1文節の行動証拠であり、内部engine文節数fieldの直接観測ではない。

親はraw registration/list replyの検証unitを追加し、coderCが汎用runner
`run_dicut_registration.py`を完成。実LE辞書セット返信から標準セット→実basenameを解決し、
登録のfilename/読み/表記順、品詞4、成功ACK、一覧の単一row、同session変換／commitを照合する。
新fresh受入`/tmp/opencode/dicut-registration-acceptance-20261015-18/`はPASS。
指定語句やその辞書実体・画像・payloadは外部に保持し、repoへ埋め込まない。

親reviewでは、verifierのstamp3072固定と品詞labelの無検査転記を追加REDにした。
coderCが任意request stampのACK echo一致、対応品詞label/codeの明示検査、segment未検証時の
失敗、余分なcommitの拒否、実commit由来のsummaryを実装。合成unit8件PASS。
既存18証跡を新verifierで復号して結果不変を確認したが、新fresh再実行とは称さない。
最終stageの新規作成と、そのstage／最新verifierを使う再回帰は別工程で実行中。
ホストGUIでの登録・一覧・変換は利用者確認待ち。実home・既存辞書には接続しない。

### 2026-10-15 最終公開stageで指定語登録のfresh受入PASS

新規immutable `build/dicut-registration-ready-20261015-01/`に、成功run12で照合した
worker/addon/launcher/shim等の必須5artifactを配置。hashを比較し、現在sourceのDocker buildと
整合するaddonを選択した（汎用build/fcitx5の古いaddonを誤採用しない）。製品資産・userdata・
cacheはstageへ入れない。worker/launcherは0555、shared libraryとmanifestは0444、directory0555。
最初の組立で実行bitが無かった点は訂正後にfresh受入し、content hashは不変。
既存stageは上書きせず、DicUT起動script/CLIの既定だけ新stageへ更新した。

新stage・current relay・最新verifierを明示した
`/tmp/opencode/dicut-registration-acceptance-ready-20261015-02/`で
`tests/probe/check_dicut_registration.py`がfresh PASS。
真正GUIの指定語登録、実辞書セット情報からの登録先解決、実LE一覧の読み・表記・品詞、
同worker/通常session100のSpace・Shift左右での全文active、Enterによる実commit1件一致を確認。
語句や確定を合成せず、指定ユーザーデータはrepo外に保持した。

最終回帰は`/tmp/opencode/dicut-registration-final-20261015-01/RUNS.md`等:
check-propertyaux、check-ipc、native/ASan Fcitx CTest、targeted evidence/segment unitがPASS。
全`make test`はASan実行形式のDEADLYSIGNALが複数試行で再発し完走していない。
これを成功とは扱わない。
当初のauditはindexed filesだったため、親がworking-tree auditを追加要求。
product-free `tools/docker/dicut-ui/Dockerfile`のexact-pathのみ既存special allowlistへ追加して、
Docker read-only repo/network無効で615files PASS。チェック条件そのものは緩めていない。
証跡は`/tmp/opencode/dicut-registration-audit-working-tree-20261015-01/`、
初回unknown-path失敗ログも保存し、上書きしていない。

親がstage hash・RUNS・受入summary/verifierを確認。SHA256:

```text
2eb63947f17b8a5ea1fc4b4d0a7ff1a6947c4f2f406151a3133cbc0453857d6e  stage SHA256SUMS
18680c124ac02f8796c1766fb36d05fa5de0fb5a826dfca36ab05b6fef314c27  ready acceptance summary.json
97c7f38e37955f23f2b2ddd033b58cc3f4cbe0dee7e34cee8265d438010c3276  ready acceptance segment.json
468ae820ec1bd7c87bb468baaea08697d78ba7abcc51f77439c1eb764f46d46a  ready acceptance post-conversion.json
35ac7b5961e4733cf8714f8eac58a834ea5665dceaed0ac7809048788c4d6354  working-tree audit-final.log
```

手動確認手順は`docs/dicut-runtime.md`末尾。実機の登録・一覧・変換は利用者確認待ち。
試験終了時のfresh store破棄は維持し、実home・既存辞書の永続接続、他品詞／削除／修正／
取込み／合併、正常終了全体に保証を拡大しない。commitしていない。

### 2026-10-15 実機trial gTaPyOwTの辞書選択欄が空との報告

利用者からDicUTのATOK辞書comboが空で、参照でも何も表示されないとの報告。
辞書セット名と辞書ファイル名の表示差だけでは説明できない。
親が当該trialの保存ログを読取確認（GUI／稼働store／設定は操作しない）。
workerのindex5初期Getは返信され、FileList `0xff200010`はni55/ns48・件数12。
成功した登録受入の同返信はni59/ns52・件数13。今回のGUI起動前は通常sessionの
CREATE/FOCUSはあるがKEY要求はなく、成功した受入は文字入力・変換・取消し後にGUIを開いていた。
fresh user辞書の遅延作成など初期化条件の差を疑うが、この時点では原因を確定しない。
コンテナ受入PASSを実機の辞書選択成功へ拡張せず、この実機不具合は未解決として扱う。

追加のfresh実LE比較は`/tmp/opencode/dicut-trigger-compare-20261015-01/results-04/`。
同じimmutable stageを用い、各条件を別fresh storeで比較した結果、通常sessionの
CREATE/FOCUS/FOCUS解除のみではFileList12件、文字入力→Escでも12件、
文字入力→Space変換→Escでは13件となり、最後の条件だけ`atok20u1.dic`が追加された。
単なる入力ではなく、今回の比較では変換実行が一覧にユーザー辞書を現す条件だった。
実LE返信・DONE=0を確認し、COMMIT/FORWARD/要求エラーはなく、各条件でDESTROY後STOP。
製品・runtime read-only、network無効、UID1000、worker内fresh tmpfsで実施し、
既存store／実home／ホストGUIには触れていない。製品／runner source変更なし。
ホストcomboが実際に表示されることは未確認であり、同trialで一度変換・取消ししてから
GUIを開き直す手動切り分けを利用者へ案内した。仮の辞書名やFileList項目は追加しない。

### 2026-10-15 trial utOzXy9rで確定後のDicUT未表示報告

利用者から、新trial `utOzXy9r`では確定してから開こうとすると辞書ユーティリティ自体が
表示されないとの報告。またdisassembler再起動済みとして追加解析の再開を許可された。
親は当該trialの保存ログのみ確認し、ホストGUIや稼働storeには触れていない。
メニューlaunchは1件あり、GUI exec後、CREATE_DICUTとNegotiate・初期GetはDONE=0で完了。
FileListは依然ni55/ns48・12件。その後GUI側から共通Save `0xff200002`とSetが送られている。
workerはその後も通常STATE/FOCUSを処理し、最後はEOFのdisconnect0。
この範囲ではworker crash／初期要求拒否の証拠はないが、窓のMap／可視性は未観測であり、
通信完了をGUI表示成功とは扱わない。確定後と、比較試験で一覧が増えたSpace変換・取消し後は
同条件とは断定しない。source側の起動／focus条件調査と、専任disassemblerによる純正GUIの
Show前条件／window情報／初期化経路の解析を分けて依頼した。修正・解消はまだ未確認。

追加のtest-only比較として、通常入力を変換して取消し／実commitした後、normal focusを維持／
解除する4条件を独立fresh worker＋Xvfbで実行。親が追加した
`tests/probe/check_dicut_startup_states.py`の契約に合わせ、coderCがrelay fixtureと
`run_dicut_initial_view.py`にfinalize／keep-focus選択と実commit採取を追加した。
本体Engine・worker・shim・immutable stageは変更していない。
`/tmp/opencode/dicut-startup-states-capture-20261015-02/comparison.csv`および各caseの
baselineでは、全4条件IsViewable、FileList13件、commit条件のみ実LE commit1件、最終preedit空。
親も比較表とcommit-focusedのbaselineを確認。確定／focus維持だけでは未表示を再現しなかった。
source担当による初期表示回帰・証跡／登録unit・post-driver・構文検査はPASS。
この時点のcapture02には親scriptのcomparison.jsonがないため、親は別fresh outputで
親RED自体の通し実行も追加依頼した。Xvfb成功をホスト解消とは扱わない。

その後、親scriptを新規output
`/tmp/opencode/dicut-startup-states-parent-red-20261015-01/`で通し実行し終了0。
4条件はそれぞれ新fresh試験で実行され、`comparison.json`4行を生成。
全条件IsViewable、commit条件のみ実LE commitがあり、cancel条件はcommitなし。
確定・normal focus有無だけでは未表示を再現しない、という切り分け結果を維持する。

### 2026-10-15 利用者依頼によりDicUT実機診断採取を並行準備

利用者からPropertyAux時と同様に、逆解析と並行して実機ログを採るよう依頼。
親が診断opt-in用REDを追加してcoderCへ実装委譲。GUIcontainerへATOK_IPC_DIAGが
渡っていなかったため、従来の実機dicut.logはphase=exec以降の橋渡し診断を欠いていた。
専用起動script、metadata-only syscall trace、対象DicUT窓のみのmap/geometry/PIDと
終了status観測を準備。payload／入力内容／スクリーンショット／root tree全体は保存しない。
通常起動はtrace無し、既存隔離・権限・stage検証は維持する。

初期診断wrapperをXvfbで検証した証跡は外部
`/tmp/opencode/dicut-startup-diagnostic-20261015-13/`、default registration stageでの
追加確認は`/tmp/opencode/dicut-startup-diagnostic-20261015-14/`。
IsViewable668x602、初期要求／完了各17、process/window/終了を観測したが、
これだけでは実メニュー用commandのdispatch全体を保証しない。
親reviewでdicut.py生成bash-cからobserverへの引数転送漏れを発見して追加REDにし、
さらに窓が閉じられない場合も証跡を失わない逐次trace保存をREDへ追加。
実メニューと同じ生成argv経路での最終確認を依頼中であり、この段階では実機コマンド未案内。

最終修正: observerへ`"$@"`を転送し、strace出力先を`/dev/stderr`へ変更して
既存dicut.logへ逐次保存する。窓が出ず閉じられない場合にも終了前から証跡が残る。
追加REDは修正前失敗を確認し、修正後の診断/menu/plan/PropertyAux回帰はDocker26件PASS。
current default stageで、手書きの代替ではなく実際の`dicut.command()`が生成するdispatchを
通すXvfb試験もPASS。証跡`/tmp/opencode/dicut-startup-diagnostic-20261015-17/summary.json`。
初期要求・完了はworker／AuxService各17件、IsViewable668x602、process start/exitを確認。
終了status143は試験終了時のSIGTERMで、自然終了成功とは扱わない。
dispatch SHA256は`5ffe88f2f38e60cbef3560e99a7e54ddccb9f10d0133f5c00fbe4fb42d29d065`。
immutable stageは変更せず、画像／root dump／payload採取なし。初期working-tree auditは
620files PASS（その後親が引数転送REDと文書を追加）。実機GUIはエージェント未操作。
利用者へ専用script起動→再現→15秒待機→trial通常終了→trial名共有を案内する。

逆解析も完了。外部成果`/tmp/opencode/dicut-launch-noshow-20261015-1700/FINDINGS.md`。
専任担当によると、FileListの12／13件や特定userdicの有無そのものを条件に初回Showを
中止する分岐は見当たらず、GetWinInfo reply本文も初回geometryとしてparseされない。
SaveUIInfo `0xff200002`はOnOK経路から送信され、対応返信後にhide/Closeへ進む。
旧trialログには実窓map/geometryの証跡がないため、配置・背面・一時表示後の閉鎖等は
実機診断で区別する。OnOKを生じさせた操作主体も旧ログでは未決。原因確定とは扱わない。
成果冒頭の登録文字列順の要約には過去訂正と矛盾する表記があるため、その記載は採用しない。
登録の確定済み順序は辞書basename／読み／表記を維持し、今回は表示／終了callsiteの調査として記録する。

### 2026-10-15 診断trial DrDEZakkの実機表示成功・GUI内日本語入力不可

利用者から`DrDEZakk`では窓が表示され、辞書ファイル名も表示されたとの報告。
親が当該dicut.logを確認し、対象窓`0x120001e`のIsUnMapped200x200から
IsViewable632x592+644+434（root1920x1080）への遷移を観測。終了status143も記録されている。
これは今回の実機表示の証拠であり、旧trial未表示の原因特定／恒久解消とは区別する。

同時に、辞書ツール画面ではATOKを有効にできず日本語入力できないとの報告。
現launcherはGTK_IM_MODULE=gtk-im-context-simple、XMODIFIERS=@im=noneを明示しており、
日本語入力経路を意図的に無効化していた。session busを共有せず既存X socket/Xauthorityを使う
GTK2 XIM→試験Fcitx経路を検証する方針。親はDicUT起動envのREDと、真正GUI entryへの
XTestキー→実Fcitx Engine→実LE commit→GTK2 widget readbackの隔離受入REDを追加し、
coderCへ委譲した。単なるentry set_textや文字貼付をIM成功とは扱わない。
ホストGUI／設定はエージェント未操作、PropertyAuxの入力環境は本件では変更しない。

XIM接続の小変更は完了。DicUT container内だけGTK_IM_MODULE=xim／XMODIFIERS=@im=fcitxを
指定し、GTK2 im-xim moduleとcacheを確認した。plan/menu/diagnosticsのDocker16件PASS。
stage artifactやhostの永続設定、session bus mountは変更していない。
一方、既存Xvfb runnerはAuxService relayであり実Engineではないため、純正DicUT entryへの
本物XIM入力→LE commit→entry readback統合runnerは未実装。親の追加実入力受入は未達であり、
env unit成功を日本語入力成功とは扱わない。利用者へ同じ診断scriptの新trialで手動確認を案内する。

### 2026-10-15 trial 1r8Dsu6ZでもGUI入力不可・Kate経路との違い

利用者はXIM環境変更後の`1r8Dsu6Z`でも登録画面でATOK有効化不可と報告。
Kateは`QT_QPA_PLATFORM=wayland QT_IM_MODULE=fcitx`をプロセス限定で指定して起動し、
KateでのみIMが効くとの補足。これはQt／Wayland側の経路でありGTK2／X11のDicUTとは異なる。
Kate専用envはFcitxメニューが起動するDicUTへ自動適用されず、QT変数はGTK2の入力選択ではない。

親が保存ログを確認すると、Fcitxはxcb/xwaylandとxim addonを読み込み、GUIcontainer側も
GTK_IM_MODULE=xim／XMODIFIERS=@im=fcitxおよび32bit im-xim.so/module cache読込を確認。
module読込だけではXOpenIM／IC focus／Engineへのキー配送成功を保証しない。
Engineには最初の入力context以外のactivateをpass-throughする制限があるため、
KateからDicUTへの別context切替が阻害される可能性もsource調査対象にした。
当該logにsecond-context警告は見当たらず、これを原因とはまだ断定しない。

またfcitx.log末尾ではnormal DESTROY付近でSignal11が記録され、stackは
InputContext::frontendName→libxim.so→UI flush。既存のXIM/context破棄問題との関連は未確定。
ユーザー入力時の不活性と末尾crashを同じ原因と断定せず、追加の実機再試験を急がず
XIM接続とEngine context routingを分けて調査する。既存の未追跡editor swapも保持し、
host設定・GUI・稼働storeは操作していない。

追加診断は既存`ATOK_FCITX_TRACE_LIFECYCLE`を利用。親が専用診断wrapperのexportをREDにし、
coderCが`start-dicut-diagnostic-trial.sh`へその1行だけ追加。
DockerでRED確認後、diagnostics/menu/plan16件とshell syntax PASS。
Engineの既存activate/deactivate/reset/destroyログでfrontendと追跡context一致等を採取する。
新stage／本体のcontext制限解除は行わず、稼働中のFcitxへ設定変更もしない。
次の利用者起動trialでGTK2 XIM activation到達と、Qt frontendとの違いを切り分ける。

### 2026-10-15 trial y1wr5MyGで辞書入力拒否の原因を確定

利用者から`y1wr5MyG`の報告と、Kateの明示env起動を不要にする時期ではないかとの質問。
保存fcitx.logでは最初の入力はfrontend=dbus、通常context非活性後に
17:13:09のfrontend=xim activateがsession1/tracked0/active0/busy0/resetPending0で到達し、
直後に「only one input context; second context passes through」と記録。
17:13:53にも同じ拒否がある。今回、DicUT側XIMがEngineへ届いた後にsingle-context制限で
拒否されることを確認できた。モジュール不足やKateのQt環境変数が直接の原因ではない。

Kateの明示envはnative Wayland＋Qt Fcitx pluginの既知経路を選ぶ試験条件。
host全体の環境／KWin／自動起動を変えない方針による暫定案内であり、ATOKを全体で
無効化するスイッチを設けているわけではない。ログ上native input method protocolは0。
通常デスクトップ起動への統合は別に必要であり、今回host設定の恒久変更は行わない。

親は本物Engine＋mock workerのserialContextHandoffTestをREDとして追加。
旧frontendが非活性かつ処理完了・空入力の境界で、単一normal LE sessionのまま
A→B→Aを切替え、commit帰属と旧contextキー拒否を検査する。
旧contextの生存中でも非活性時に切替可能にしなければKateから辞書への入力は成立しない。
同時入力や処理中の安易な制限解除は行わず、coderCへ安全な直列handoff実装を委譲した。
現時点では実装／実機入力成功は未確認。ログ末尾には再び破棄付近Signal11があり、別途未解決。

### 2026-10-15 idle frontend直列handoffの実装とmock Engine受入

coderCが親serialContextHandoffTestをRED→GREENにし、旧context非活性・空preedit・
FOCUS=0完了を確認した境界だけ、単一normal LE sessionのままfrontendを引き継ぐよう変更。
epoch/candidate世代を更新し旧contextキーは処理しない。busy/reset、未確定、待機キー、
mode query/save pending等は切り替えず、active中の別context拒否も既存テストで維持。
本物Engine＋mock workerでA→B→Aと各commitの帰属を検査。
Docker native/ASan Fcitx CTestは各9/9PASS。これは実GUIのXIM入力成功ではない。

新immutable stage`build/dicut-handoff-ready-20261015-01/`を作成しmanifest照合、
通常／診断DicUT起動の既定を更新。旧stageは上書きせず、worker/shim/launcher等は既存artifact、
addonに変更を反映。親が起動script・handoff guard/完了条件・manifestをread確認し、diff checkも成功。
manifest SHA256: `ba58a23af7f01658622fecc2fa391491fb11b4a995dd8421d36afc31fe4b3259`。

最終Docker確認script全体は、保持指定の未追跡`docs/.gui-trial.md.swp`をauditが拒否して非zero。
swapはユーザー作業の可能性があるため削除せず、監査条件も緩めない。全回帰成功とは扱わない。
実workerでのhandoff／純正entry XIM統合受入は未確認、check_dicut_xim_input.pyは未実行。
context破棄時のlibxim crashも未修正。利用者へ、確定後に辞書画面へ移り入力し、窓を閉じずに
Kateへ戻るfocus往復の実機確認を案内する。hostの常用環境/KWin設定は変更しない。

### 2026-10-15 trial l3MOfTxoでXIM入力の不可視・復帰失敗・close時crash

利用者報告: Kate確定は成功、DicUT欄でATOKへ切り替えてキーを押しても表示なし、
Kateへ戻ると直接英字のみ、DicUTを閉じるとtrial終了。
親が保存ログのみ確認。xim activate後のFOCUS/KEYはworkerで成功し、XIM側deactivate時の
preeditBytesは6→9→15と増加。表示されなくても内部未確定入力が存在していた。
Kate dbus activateが旧xim deactivateより先に到着してactive条件で拒否され、
旧XIMのfocus-outではQtと異なりresetなしでFOCUS0だけ送信され、未確定が残る。
その後のKate activateも安全なidle条件に達せず拒否された。
閉じる時のDicUT Saveはworker空入力barrierによりerror3、GUI role破棄の後Fcitx自身の
SIGSEGVが記録されている。単なる正常trial停止ではない。

親は次のREDを追加した:
- TestContextにclient-preedit能力を明示し、能力なしのXIM相当contextでは
  panel preeditをDontCommit付きで表示する契約。従来は能力0でもinline期待のfixtureだった。
- 未確定XIMのfocus-outでcoreResetが来なくても公開LE STATE/Escで取消し、
  新activate→旧deactivateと旧deactivate→新activateの両順序で安全に復帰する契約。
- context破棄通知中にfrontend preedit更新を要求しない契約。

coderCがpanel fallback・取消し待機handoff・破棄中UI更新抑止を実装し、最初のevent順では
native/ASan Fcitx CTest各9/9PASS。その後の親reviewで取消しがpending target到着へ依存していた
片側順序の不足を指摘し、両順序REDへ拡張して追加修正を依頼中。
これらは本物Engine＋mock worker検証であり、真のGTK2/XIMやSIGSEGV解消の証明ではない。
新たな実機再試験は、コンテナの実XIM経路を検証するまで案内しない。

既存XIM統合runnerはstubのままだったため、不足を小分けにした。
GTK2受動widget readback observerを準備、親の透過IPC unit REDをcoderCがGREENにして
`tools/probe/dicut_test_proxy.py`を追加。これもproxy単体の成功に限る。
同時に新専用Xvfb socketを共有する隔離Fcitx5/XIM/GTK2の起動足場を構築中。
実COMMITはwireを無改変中継する試験専用proxyから採取し、合成文字列やset_textで成功扱いしない。
ホストGUI・実home・既存辞書は操作せず、製品ro/network無効/fresh/UID・空入力barrierを維持。

統合足場の中間結果: `/tmp/opencode/dicut-xim-bootstrap-20261015-06/`で、
専用Xvfb private socket経由の本物Fcitx5起動、xcb/xim/dbusfrontend/atokx3 loadを確認。
この時点では製品や実LEを使用せず、summaryはbootstrap_only。proxy単体もDocker unit PASS。
次段として同じ専用Xserverへfresh LE/proxyと真正GTK2 DicUTを結合するよう委譲した。

Engine側はXIM取消しの両event順序でRED失敗を確認して修正。Qt既存要求列との衝突を避け、
focus-out自動取消しをclient-preedit非対応frontendへ限定した最終版のnative/ASan回帰は実行中。
最初の9/9結果をこの最終版の結果へ流用しない。破棄時UI更新抑止もmock REDの修正に限り、
本物Fcitx close時の生存を統合試験で確認するまでSIGSEGV解消と称さない。

最終sourceの独立build確認: `/tmp/opencode/dicut-xim-stage-check-20261015-01/`で
Docker native／ASan CTest各9/9PASS。HEADとengine.cpp/h、test_client.cppのbefore/after hash不変。
新試験専用immutable stage`build/dicut-xim-check-ready-20261015-01/`を作成・manifest照合。
manifest SHA256 `ec4723d6671efc75c6f274fe356537d21b8400179e793f89b3cc56192ff4c848`。
旧stage由来のworker/launcher/shim/stubの同一性を確認し、addonだけ新buildを使用。
実XIM統合担当へこのstageを明示するよう共有したが、起動script既定はまだ更新せず、
実機入力／close成功を意味するものではない。

次段の実Engine＋worker＋純正GUI結合試行
`/tmp/opencode/dicut-xim-engine-input-20261015-02/`は未達。Fcitxがkeyboard-usのまま、
通常Engineのworker接続前にGUI CREATE_DICUTを送り失敗していた。
親reviewで、test用remoteが入力context無しの起動直後に-sを送るだけで、
GTK prime入力欄のfocus後に入力ONを行っていないことを確認。
prime focus→同じ専用DBus内で入力ON/ATOK選択→readbackとnormal CREATE/FOCUS完了確認→
DicUT起動のbounded handshakeへ変更を依頼した。ユーザーはcontinueを指示。

また親の最終受入呼出に明示`--try-input`を追加し、入力しないbootstrapを成功試験へ
取り違えないよう整合。GUI closeはDocker強制停止ではなくXTest Escapeを送り、
IC破棄後もFcitxが生きていることを要求する。
正常cleanupはFcitx専用daemon停止→proxy正常EOF→worker exit0として検証し、
idle timeout exit10やSTOP/DONE成功と混同しないよう担当へ共有した。
旧02失敗証跡は保存し、入力成功・crash解消とは扱わない。

統合08`/tmp/opencode/dicut-xim-engine-input-20261015-08/`では通常CREATE/FOCUSを確認後に
真正GUIのIsViewable表示と初期AUXに到達。ただしXTest a後に期待snapshotが無いとして停止し、
Escapeでは閉じず、成功判定はしていない。
親がproxy-eventsとsourceを確認すると、Snapshotが全要求を通じて1件も記録されていなかった。
原因は試験proxyのpackage import失敗を例外処理で無言dropしていたこと。
親がstandalone import条件でSnapshot保存を要求するREDを追加し、coderCがdecoderを
明示filepathで読み込む形に修正。decode_errorはmetadataとして保持し、KEY三整数も
test-only eventsへ追加。Docker unit2件PASS、中継bytesは不変。
よって08の観測だけではLEが「あ」を返さないと断定できない。

親の実入力受入では、実測で非対応だったEscapeのほか標準WM_DELETE_WINDOWイベントによる
正常closeも許可し、実product process終了とその後のFcitx生存を別に要求した。
force kill／Docker stopを正常GUIcloseに代用しない。修正proxyと最新stageでfresh再実行中。

### 2026-10-15 真正DicUTの実XIM入力／確定／close後Fcitx生存の受入PASS

`/tmp/opencode/dicut-xim-engine-input-20261015-17/`で親受入scriptがfresh PASS。
stageは`build/dicut-xim-check-ready-20261015-01/`、manifest全件一致。
本物Fcitx5 EngineとXIM frontend、純正GTK2 DicUT、同fresh実LEを接続し、
XTest KEY(code65/char97/mod0)でsnapshot「あ」、SpaceとReturnでwireの実COMMIT「亜」1件。
GTK2公開APIの受動observerで、事前空のentryが同文字列になることを照合。
normal／AUX roleが同workerで共存し、56snapshot・decode_errorなし。
文字列をentryへ直接設定／貼付せず、候補からcommitを合成していない。

X11標準WM_DELETE_WINDOWで製品processが実際に終了し、その後もFcitx生存を確認。
製品exit statusは1で、exit0の正常終了とは称さず、143の強制終了でもない。
親は許容終了値を0/1に絞りsignal終了を拒否するよう受入を強化した。
試験Fcitx専用DBus内の正常停止後、proxy EOFでworker status0。
これは製品STOP/DONE成功の証明ではない。
ホストDISPLAY/session busを使わず、network無効、製品mount ro、UID1000、fresh store、
peer UID／空入力barrierを維持。test observer/proxyは通常実機logへ入力内容を出さない。

親がsummary・source・実KEY3件・commit/readbackとclose証跡をreview。
summary SHA256 `d295d1e348f0efaf80d08e1cef9026e135c2df414e28594312e93eab5cb627b5`。
stage manifest SHA256 `ec4723d6671efc75c6f274fe356537d21b8400179e793f89b3cc56192ff4c848`。
親の起動stage REDをcoderCがGREENにして、通常/診断起動scriptとDicUT CLIの既定を
この検証済みstageへ統一（override維持、immutable内容と旧stageは変更せず）。
公開時Docker plan/menu/evidence/proxy/diagnostics22件、manifest/syntax/diff check PASS。
既存17証跡が強化後の終了条件も満たすことを確認したが、再fresh実行とは称さない。
working-tree auditは保持指定の`docs/.gui-trial.md.swp`で失敗、削除や監査緩化なし。
実機のGTK入力・Kate復帰・close後生存は利用者確認待ちであり、KWin／通常起動環境は変更しない。

### 2026-10-15 利用者trial E3ZxMwMbで辞書内日本語入力・Kate復帰・指定語登録／変換を確認

利用者報告: Kateで通常変換・確定→DicUT起動→単語欄で入力（フロート表示）・変換・確定、
Kateへ戻って再入力が成功。さらに外部fixtureで指定された語を登録し、変換できたとの確認。
ユーザー指定の文字列そのものは本文へ転記しない。

親は`/tmp/opencode/atok-gui-E3ZxMwMb/`の保存ログのみread確認。
fcitx.logにはfrontend=dbus→xim→dbusのactivate/deactivateがあり、今回の参照範囲で
handoff拒否やSignal11は見当たらない。辞書窓はIsViewable632x592+644+434、
worker request134/session2の登録0x0520002cに
`ints=[6,0,0x0530002c,3072,1,0]`の成功ACKを確認した。
worker末尾はDESTROY後EOF disconnect0。

フロート表示はclient-preedit非対応側でFcitx panelを使う実装と整合する。
実機でも入力往復・指定語登録・変換が成立したという利用者確認として記録。
ただし実機の全体1文節判定や一覧行の詳細、辞書画面close後のtrial継続は明示報告されていない。
fcitx.log末尾のSignal2/15、GUIprocess exit143は保存しており、製品の自然終了／
全終了経路のcrash修正証明にはしない。従前のコンテナ1文節試験の根拠とは分離する。
realhome／既存辞書へ接続せず、trial終了時にfresh辞書を破棄する方針は不変。
host通常起動・KWin・自動起動・全体envの変更やcommit/pushは行わない。

### 2026-10-15 現行main向けinstaller staging移植（synthetic Docker試験）

旧installer実装を現行Engine/Aux/GTK/DicUT sourceへ単純cherry-pickせず、Qt設定UI/brokerを
再導入しない形で移植。stageは外部製品treeのserver/share/config/LE、updaterのcore/de overlay、
現行addon metadataとworker artifactを扱う。外部資産・製品binaryはrepositoryへ追加していない。

Docker `atok-x3-test:bookworm`（network無効、read-only container）で親提供の
`tests/unit/test_installer_main_port.py`を2 tests PASS。さらに合成stageのみを使い、
`tests/package/check_install.py`でisolated `--root` dry-run/apply/uninstall、manifest SHA256・
inode/mode検査、changed/replaced拒否、途中失敗rollback、symlink拒否、`/var/run -> /run`と
unrelated/user data保持をPASS。いずれも使い捨て`/tmp/opencode` rootでありsystem rootへ適用なし。

これはstage/installerのCLI・filesystem safety testで、製品runtimeを起動した結果ではない。
現製品assetを使ったstage検証、native worker/store integration、製品client GTKの実動作は未確認。
旧`installer-staging-investigation.md`および保存済みinstaller logsは旧日時・旧実装のhistorical
evidenceであり、現mainへの再実行結果として引用しない。詳細は`docs/HANDOFF.md`。

追記: reviewで発見されたmultiarch install path欠落を修正。installerはCMake出力
`build/fcitx5/atokx3-install-paths.txt`から4つの固有キーを読み、addon/data/lib pathをstageへ渡す。
親追加のmetadata unit testを含むDocker check-install 3 tests PASS。
CMake metadata生成自体は別作業で未確認のため、実asset staging・bundle build・native worker/store
・install readinessは依然未達。bundle Docker image defaultを現行`atok-x3-fcitx5:resolute`へ合わせ、
既存`ATOK_FCITX_TEST_IMAGE`/`ATOK_TEST_IMAGE` overrideを受ける。旧VM手順のQt窓記述は
`docs/vm-install-test-historical-20261006.md`へ隔離し、`docs/vm-install-test.md`は未承認gateと
rollbackの現行手順に差替えた。system-root/VM操作は引き続き行っていない。

親の追加確認: `ATOK_EXTERNAL_DIR=<外部investigation> sh tools/docker/check-stage.sh`がPASS。
実製品資産はread-only mountし、stageはコンテナ内の使い捨てtmpfsのみ。
base/updaterのデータ抽出、core/de overlay、既存destination拒否、dry-run不変、
`/var/run`と無関係ファイル保持、旧Qt assets不在を確認した。
これは配置内容の検証であり、native workerによる実LE動作やインストール後GUI成功ではない。
親によるDicUT単体試験30件もDocker内で再実行PASS。

native担当の初回報告はnormal/ASan CTest各10/10、spawn単体PASSだが、親reviewで
ready待機が無期限である点、legacy tmpfs attestationを別のnative storeへ誤用し得る点、
unused mockに旧SETTINGS wire importが残る点、readonly FOP試験のlink依存不足を発見。
親が起動timeout・現IPC mock・native時GUIrole拒否のREDを追加し、coderCへ修正を依頼した。
この段階は載せ替え完了・ホスト導入可能とは扱わない。

### 2026-10-15 installer branchの現mainへの載せ替え最終検証

旧`investigation/installer-staging`先端`3f4d2cf`を
`backup/installer-staging-before-main-port-20261015`へ保存し、main `1ec24b1`から再構成。
旧Qt client／policy/schema／broker／SETTINGS IPCは復活させず、現Engineの非同期IPC、
mode query、frontend handoff、GTK2/DicUT trial経路を維持した。

親REDに対しcoderCが、現IPC mock、native起動4秒deadline、focus/破棄時の起動世代無効化、
native store時のGUI role／Save拒否、readonly FOPのlink依存を修正。
bundleのworker出力も`ATOK_WORKER_BUILD_DIR`へ統一し、旧二重worker directory問題を解消。
32bit workerはmultilib入りBookworm containerでビルドできた。初回の別containerでの
headers不足はホストへ依存を追加せず解消した。

親が最終sourceを独立してビルドし、証跡を
`/tmp/opencode/installer-main-port-final-20261015/`へ保存。
normal/asanそれぞれconfigure/buildログとCTestログを保持し、各11/11PASS。
起動timeout、native store境界、実Engine＋現IPC mockのnative初期入力も含む。
generic `build/fcitx5`／`-sanitized`には古い9件版が残っていたため、そちらの再実行PASSは
新sourceの根拠とせず、独立directoryの11件版を最終根拠とした。
metadataのaddonは`/usr/lib/x86_64-linux-gnu/fcitx5`、LIBDIRは
`/usr/lib/x86_64-linux-gnu`でcompile-time worker pathと一致。
最新addonと32bit workerを実製品ro treeから同証跡directory内のstageへ配置しPASS。

親が追加でnative supervisorをBookworm内でbuildし、既存Tríxie i386 runtime container内で
`tests/package/check_native_worker.py`を実行、実LEのCREATE/FOCUS/KEY/STOPがPASS。
通常の読みから変換・確定された標準語をwire COMMITで確認し、private scratch storeへ限定。
製品ro・network無効・UID1000・fresh tmpfs・実home非接続を維持した。
この環境はhost `/lib32`を持たないため、既存のcontainer内32bit依存を使用。
初回の誤ったruntime mount path、host library mount要求はDockerが起動前に拒否し、
ホスト依存を導入せず正しい既存runtimeへ切り替えた。
native実LE結果は`native-real-le.log`に保存。実Engine＋実LEのnative GUI試験ではない。

installer隔離CLI・親unit3件とnative unit2件も親が再実行PASS、DicUT回帰30件PASS。
readonly FOP／worker-scope試験は担当のDocker再実行でPASS。
GTK2 PropertyAux/DicUTはpackageに含めず、引き続きfresh-trial限定。
実デスクトップ導入・VM操作・実home／既存辞書接続は行っていない。

### 2026-10-16 インストール済みnative store設定roleとGTK2設定GUI staging（worker報告と検証中範囲）

インストール済みGTK2設定GUIまでの新実装をworking treeへ反映中。IPCは新type 15
`CREATE_NATIVE_GUI`（worker内 `ROLE_NATIVE_PROPERTYAUX`）を追加し、worker起動引数が
`LE.so sock --native-store /private/store --native-gui` の6引数形式のときだけこのroleを
許可する。環境変数では付与できない。type 11 `NATIVE_SAVE`はこのroleで別opt-in
`ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1`とpinned native storeを要求し、fresh tmpfs
attestationは要求も再利用もしない。Profile Getの辞書セット補完はnative store rootの
dup fd（`host_native_store_dup()`）で実LE書込み先の`users/probe/atokx3.aen`を読む。
従来5引数native worker・通常3引数fresh role・従来CREATE_GUI roleのgateは変更していない。
native store上のDicUTは未対応、fresh DicUT経路は不変。詳細は `docs/ipc-v1.md`、
`docs/HANDOFF.md`。

担当workerのDocker bookworm報告（実LEを使用）: `tests/unit/test_readonly_fop.sh`、
`tests/unit/test_native_store.sh`、`make worker check-ipc`、
`python3 tests/ipc/check_native_gui.py --worker-binary build/worker/atok-worker` がPASS。
check_native_gui.pyは、fresh tmpfs workerでSave opt-inだけあってもtype 15がE_STATEで
拒否されること、`--native-gui`なしのpinned store workerでCREATE_NATIVE_GUI／CREATE_GUI／
CREATE_DICUTが拒否されること、`--native-gui`ありでSave opt-inなしならCREATE_NATIVE_GUIは
通るがNATIVE_SAVEが拒否されること、full capabilityで実LEのnative Save／Finishと
変更後のGet readbackが成立することを確認した。

ただし `tests/ipc/check_dicset_compat.py` は今回のbookworm実行でexternal caseが
`assets()/connector-stores` を使うため、製品treeが読取専用（ro）の条件でEROFSとなり
**コマンド自体が失敗**した。これは「失敗ではなく条件の限界」ではなく、製品ro条件と
書込み用store生成を要求するcaseの不整合による未完了である。したがってfresh部分
（上記`--worker-binary`実行でPASSしたrole／gate範囲）とexternal部分（未完）を区別し、
`make worker check-ipc`を含むsuite全体が成功したとは扱わない。同じexternal storeを使う
`check_native_save.py`はabsent／ro時にSKIPして完走するのに対し、`check_dicset_compat.py`に
その逃げ道がなくコマンドごと落ちた、という差も残る。

インストーラ側は `stage_runtime.py --with-gtk2 --propertyaux-bridge DIR` がbridge 3成果物
（`propertyaux-launcher`, `libiiimcf.so.3`, `libiiimp.so.1`）と純正`lib/client`（`PropertyAux`）を
stageし、`installed-gui.json`、standalone launcher `atokx3-tool.py`、multiarch lib配下の
`atokx3/gtk2/`を配置する。`install_system.py`はsystem assemblyで`--with-gtk2
--propertyaux-bridge`と`installed-gui.json`検証を必須にし、`/`対象時は
`dependency_preflight.py`で32bit loader／GTK2・X11・Pango・PangoX sonameを検査し、
欠落時は何も書かずに拒否する。legacy `libpangox-1.0.so.0`はUbuntu 26.04の通常packageには
なく、承認済み別ライセンスruntimeをprivate pathで解決する必要があり再配布しない。
launcherはアドオンが起動したAuxService endpoint（private runtime配下`aux.sock`）へ接続し、
private homeとno-session-busで純正GTK2ツールを起動する。これらのsynthetic unit testは
`tools/docker/check-installer-tests.sh`へ組み込み中。

親による追加実測（bookworm、repo ro／network無効／UID1000／tmpfs `/tmp`と`/tmp/opencode`）:
`python3 -m unittest discover -s tests/unit -p 'test_installed_gtk2*.py'` は3/3 PASS。
`python3 tests/package/check_install.py` はPASS（rollback、mode／inode、symlink拒否、
unrelated store保持を含む）。ただしこれらはsynthetic install CLIとunitの合格であり、
実GUI・実機を通した結果ではない。

親のfresh normal CMakeビルド
`/tmp/opencode/installed-gtk2-parent-review-20261016/normal` ではCTest 13件中3件FAIL:
`fcitx_ipc`（`FAIL: initial key must be buffered during native worker startup`、logは
`ATOK native worker: installed worker or ATOK LE is unavailable`）、
`fcitx_installed_menu`（`FAIL: installed settings menu must not require an isolated trial session`）、
`fcitx_installed_gui`（role mappingのPASS出力後に`FAIL *`）。これは並行編集途中の
snapshotをビルドしたことによるもので、担当が現在修正中。証跡は同ディレクトリ
`normal/Testing/Temporary/LastTest.log`（他10件はPASS）。したがって現時点のnormal CTestは
未完了であり、最終結果は修正後の別追記で訂正する。

container内の使い捨てDocker imageへ`/`を対象にした実インストール検証は許可済みだが、host/VM
installとは区別する（host package・Fcitx profile・Wayland/X11 session・user dataへ触れない）。
real GUI installed統合試験（installed launcher、native設定role、純正GUI Save、uninstall）は
まだ成功を確認しておらず「検証中・未完」。host install・VM操作・実home接続・Wayland/KWin動作・
永続化保証・GUI Save完走はいずれも主張しない。製品配布資産はrepo非収録、commit/pushなし。

### 2026-10-16 親初回FAILの原因訂正とinstalled設定role自動検出のGREEN（normal/ASan 14/14）

前節の「親のfresh normal CMakeビルド…13件中3件FAIL…これは並行編集途中のsnapshotをビルドしたことに
よるもの」という原因の断定は誤りだったため、ここで訂正する（前節の本文と証跡はそのまま保持する）。
`/tmp/opencode/installed-gtk2-parent-review-20261016/first-normal-last-test.log`の実測による内訳は
次のとおり。`fcitx_ipc`（`FAIL: initial key must be buffered during native worker startup`、logは
`ATOK native worker: installed worker or ATOK LE is unavailable`）と`fcitx_installed_gui`
（role mappingのPASS出力後の`FAIL *`）は、親scratchの`/tmp`がnoexecでmock workerを`access(X_OK)`
できず起動できなかった環境要因である。`fcitx_installed_menu`（`FAIL: installed settings menu must
not require an isolated trial session`）は、`/usr/bin/python3`が`python3.14`へのsymlinkであるため
interpreter安全検査が誤って拒否していた実bugで、symlink解決後の実体をstatで検査するよう修正済みで
ある（launcher本体の最終symlink拒否は維持）。いずれも「並行編集途中のsource」が原因ではない。

新`tests/fcitx5/test_installed_scope.cpp`の最終blockは、親要件『安全なlauncher＋実行可能なmock
worker＋読取可能なLEがそろい`ATOK_FCITX_ENABLE_NATIVE`未設定ならinstalled設定roleを登録する』を
要求するREDで、`/tmp/opencode/installed-gtk2-parent-review-20261016/scope-red/Testing/Temporary/
LastTest.log`に`FAIL complete installed payload must register settings without environment opt-in`
として実測済みである。このREDを弱化せず、`src/fcitx5/engine.cpp`の`nativeRequested_`を「環境変数が
存在すれば`==1`、未設定なら`NativeWorker::installedAvailable()`」へ戻し、`src/fcitx5/
native_worker.{h,cpp}`に`installedAvailable()`を追加した。これはconfigured overrideまたはcompile
既定pathのworkerが絶対path・最終symlinkなし・rootまたは本人所有・group/other書込みなし・実行可で、
LEが同条件で読取可のときtrueを返し、shell spawnもLE実行もしないlstat/accessのみで判定する。
installed設定roleの登録はこれに加えて安全なlauncherとinterpreterがそろう場合のみで、launcher単独・
明示`=0`・隔離socket優先は従来どおり拒否する。`--native-gui`付与、従来5引数native起動契約、
worker argc flag、native保存gate、fresh roleは変更していない。

再実測は新artifact dir `/tmp/opencode/installed-gtk2-auto-20261016/{normal,asan}`で、Docker
`atok-x3-fcitx5:resolute`（repo ro・network無効・UID1000・`/tmp`と`/tmp/opencode`は`exec`付きtmpfs・
host homeなし）にfresh out-of-treeビルドした。normal・ASan（`-DATOK_SANITIZE=ON`、cacheで確認）とも
14CTest各14/14PASS（`normal.log`／`asan.log`）。`fcitx_installed_scope`は全case PASSで、endpointを
登録したのはexplicit enable時とcomplete payload時のみ、isolated socket・native`=0`・launcher単独では
登録しない。`test_no_settings_prototype.py`／`test_settings_schema.py`／`test_kana_template.py`／
`test_native_gui_test_wiring.py`と`tests/unit/test_installed_gtk2_{package,launcher,home,audit}.py`
もPASS。製品資産のrepoコピーはなく、host install・GUI実行・commit/pushは行っていない。
`tools/audit_repository.py --working-tree`は既存の未追跡swap file`docs/.gui-trial.md.swp`
（本作業の生成物ではない）により失敗する点は未解消である。

### 2026-10-16 installed GTK2 設定GUIの純正メニュー起動と通常入力セッションの保存モード再同期GREEN

親の新REDは`tests/probe/check_installed_gtk2.py`の`engine_input_mode_readback ==
input_mode_after`と`json.loads(entry_text_after_gui)['text'] == first_commit_text`。旧`-10`
証跡（`/tmp/opencode/installed-gtk2-real-20261016-10`、保持）は`input_mode_before='Ｒ漢'`、
`input_mode_after='カナ漢'`、`input_mode_readback=None`、`engine_input_mode_readback=None`、
`menu_action_triggered=False`でFAILしていた。原因は二つ。製品側は`src/fcitx5/engine.cpp`の
保存後モード再取得gateが`(propertyModeOptIn_ || propertyNativeSaveOptIn_)`のみで、installed設定
role（`installedGui_`）だけのときfalseとなり、通常入力セッションの再フォーカス時に`MODE_GET`を
発行しないこと。試験側は`menu_action_triggered`を真とする起動経路が無く、runnerが
`atokx3-tool.py`をargv一致で直接起動していた。

製品修正は`src/fcitx5/engine.h`へ公開述語`modeReadbackEnabled()`＝
`propertyModeOptIn_ || propertyNativeSaveOptIn_ || installedGui_`を追加し、`engine.cpp`の4条件を
置換した。隔離socket・native`=0`・launcher単独の拒否、worker起動契約、native保存gateは変更して
いない。`tests/fcitx5/test_installed_scope.cpp`に各caseの`modeReadbackEnabled()`値を追加検証した。

試験修正はrunnerのstage/install/uninstall CLIをホストPythonから`atok-x3-test:bookworm`の
controllerコンテナへ移した（repo ro・外部資産ro・`--network=none`・`--read-only`・
`--cap-drop=ALL`・UID1000・workrootのみrw・絶対パス同一で`--root /tmp/opencode/...`を維持、
host rootへは未接触）。純正メニュー起動は`tests/probe/fcitx_menu_probe.cpp`（試験専用Fcitx
addon、製品header/binaryのコピーなし）をruntime image内でC++20ビルドし、`.so`と生成したaddon
confを標準path（`/usr/lib/x86_64-linux-gnu/fcitx5/atokx3menupprobe.so`、`/usr/share/fcitx5/
addon/atokx3menupprobe.conf`）へ読取専用mount、`Category=Module`で常駐させ、公開API
`userInterfaceManager().lookupAction("atokx3-propertyaux")->activate(ic)`を通常入力セッション
idle後に外部triggerで1世代1回だけ実行する。`FCITX_ADDON_DIRS`上書きは撤去し、製品addon・helper
ともdistro標準探索でロードした。

結果は`/tmp/opencode/installed-gtk2-real-20261016-11/summary.json`で`phase='installed_gtk2_pass'`。
`input_mode_before='Ｒ漢'`、`input_mode_after='カナ漢'`、`input_mode_readback='カナ漢'`、
`engine_input_mode_readback='カナ漢'`、`menu_action_triggered=True`（evidence
`['action_exists=true','activate_complete=true']`、`gui_launch_method=
'installed_fcitx_action_activate_openPropertyAux'`）、`first_commit_text='地'`＝
`entry_text_after_gui={"text":"地"}`、`gui_exit_status=1`、`worker_exit_status=0`、
`runtime_source_repo_visible=False`、`host_home_used=False`、`network_none=True`、
`product_readonly=True`。

`worker-frames.json`の実測。通常入力セッションはsession1（初回CREATE）、保存前`idx=7 session=1
Ｒ漢`。編集中GUIはsession2（`idx=10` CREATE、保存前）。保存後`idx=289 session=1 カナ漢`が通常
入力セッション自身の`MODE_GET`応答で、これが`engine_input_mode_readback`の唯一の根拠である。
再オープンGUIはsession3（`idx=295` CREATE、保存後）の`idx=345 カナ漢`で、これが
`input_mode_readback`である。両者は独立に取得し、GUI値を通常セッションへ複写していない。

回帰は`sh tools/docker/check-fcitx5.sh`でnormal・ASanとも14/14PASS（`fcitx_installed_scope`を
含む）。`python3 -m unittest discover -s tests/unit -p 'test_installed_gtk2_*.py'`は19件PASS
（frame解析6件、controller isolation 5件を含む）。bundleは
`sh tools/package/build-installer-bundle.sh`で再ビルドした。`-10`証跡は保持。commit/pushなし、
host install・host設定変更・host GUI session接続なし。UIクリック座標は`-10`の`gui-window.png`
実測（client原点`+385+365`）から`--ui-clicks 427,142 --ui-ok 472,507`。

残: `tools/audit_repository.py --working-tree`は既存の未追跡`docs/.gui-trial.md.swp`（本作業の
生成物ではない）で失敗する。本作業の追加ファイルは`tests/probe/fcitx_menu_probe.cpp`、
`tests/unit/test_installed_gtk2_controller.py`のみで監査上は許可種別である。

### 2026-10-16 最終文書整合と重複assert整理、親独立full acceptance確定

本節は追記のみ（既存の証跡・本文は変更しない）。上記までの「検証中・未完」「pending」記述のうち、
親の独立full acceptanceが確定した範囲をここで確定へ更新する。

親の独立再実行 `/tmp/opencode/installed-gtk2-real-20261016-12`（正式bundle bridge
`build/installer-propertyaux`、`ATOK_EXTERNAL_DIR='/home/khiyowa/ATOK for Linux X3/investigation'`）は
EXIT0「PASS installed GTK2 settings: genuine GUI Save/readback, input, close, uninstall」。
`-11`（担当）の保存証跡は不変。両者で設定GUIの保存・readback・通常入力・GUI終了後もFcitx生存・
uninstall後のprivate store保持を確認した。純正メニュー起動は利用者環境の実tray右クリックではなく、
試験専用Fcitx addonが登録済みの実action（`atokx3-propertyaux`）を公開API `activate` で呼んだもので、
menu probe addonは製品header/binaryをコピーしない。host側Pythonはorchestrationとevidence検査のみを
担い、stage/install/uninstallの実CLIは隔離controllerコンテナ内で host rootへ触れずに実行する。

最新source同一の確定結果。親の `sh tools/docker/check-installer-tests.sh` は3＋19＋2と
`tests/package/check_install.py` が全PASS。最新frame/controller unitを含む全Python unitは87/87PASS
（runtime image＋ro headers＋tmpfs exec bridge）。最新engine mode-sync fix後の親独立fresh normal/ASanは
`/tmp/opencode/installed-gtk2-parent-review-20261016/final-sync-{normal,asan}/`
（core build ro repo・no host home・network none・user1000・tmpfs rw/exec、log
`final-sync-{normal,asan}-ctest.log`）で各14/14EXIT0。

時系列の区別（流用禁止）。先の`final-{normal,asan}`14/14はmode-sync fix前の結果であり、最新buildの
結果として流用しない。担当の`sh tools/docker/check-fcitx5.sh`はnormal/ASanともtest 14/14PASSだが、
末尾の`tools/audit_repository.py`ステップは既存の未追跡`docs/.gui-trial.md.swp`（本作業の生成物では
ない）によりFAILするため、testPASSとauditFAILを区別しフルscript EXIT0とは断定しない。親の
all-76-Python PASSは今回のframe/controller unit追加前の結果であり、現行は87である。

重複assert整理。`tests/probe/check_installed_gtk2.py` に二重化していた`engine_input_mode_readback`
比較（message付き）と`entry_text_after_gui`比較（`isinstance`/`dict` guard付き）をfirstの強いassertとして
保持し、後続の完全重複2行のみを削除した。要件は弱化していない。test sourceの変更はこの2行削除のみ。

未検証点（変更なしの保持）。native store上のDicUTは未対応、fresh DicUT経路は不変。host install・
VM操作・実home接続は未承認。native Wayland/KWin・実デスクトップ・既存の実home・永続辞書／LE再起動後の
保持・全設定項目は未確認。GTK2 runtime（legacy `libpangox-1.0.so.0`等）は別途承認済みruntimeの
private path解決が必要で、preflightは欠落時に何も書かずに拒否する（fail-closed）。製品配布資産は
repo非収録、host package/system変更なし、commit/pushなし。`docs/.gui-trial.md.swp`によるfull監査FAILは
未解消として保持する。再現commandは `docs/vm-install-test.md` に記載した
（`check_installed_gtk2.py --bridge build/installer-propertyaux --ui-clicks 427,142 --ui-ok 472,507`、
座標はfixtureとGTK font依存で一般環境固定を保証しない）。

## 2026-10-18 実機（VM検証環境）への host install 実施（利用者の明示承認による初回）

事前の文書状態は「host/VM installは未承認」で、`docs/vm-install-test.md` は host/VM rootへのinstaller実行を
禁じていた。今回は利用者が「このマシンは実機ではなくVM検証である」と明示し、host root（`/`）へのインストールと
i386 GTK2ランタイムのapt導入を承認したため、文書のゲート（レビュアー承認に相当する利用者承認）を満たした
単発のVM検証として実施した。使い捨てコンテナ検証（2026-10-16）とは別の実施であり、流用しない。

環境（実測）: Ubuntu 26.04.1 LTS (resolute)、i386 multilib有効、UID1000、Waylandセッション
（`XDG_SESSION_TYPE=wayland`, `WAYLAND_DISPLAY=wayland-0`, `DISPLAY=:0`）、`/lib32/ld-linux.so.2`あり。
製品資産は repo外 `/home/khiyowa/ATOKX3` と `/home/khiyowa/atokx3up2`（既定 `--assets-root /home/khiyowa`）。
既存の製品インストール（`/opt/atokx3`, `/usr/lib/iiim/le`）は無し。インストール前のpreflightは
7 sonames欠落で fail-closed 拒否（書込み0）だった。

実施内容（順序どおり）:

1. 32bit GTK2/X11/Pango runtime を host へ apt 導入（利用者承認）:
   `sudo apt-get install -y --no-install-recommends libgtk2.0-0t64:i386 libpangoxft-1.0-0:i386
   libstdc++6:i386 libxt6t64:i386 libxmu6:i386 libxml2-16:i386 libxaw7:i386 libxtst6:i386
   libxpm4:i386 libc6:i386` → EXIT0。
2. legacy `libpangox-1.0.so.0` は repo既定レシピ（`tools/docker/propertyaux/Dockerfile`）と同じ
   `https://archive.debian.org/debian/pool/main/p/pangox-compat/libpangox-1.0-0_0.0.2-5.1_i386.deb`
   を取得し SHA256
   `0a7c9c4bbe54086ea1d2091673ddad06516a1cc61608f42e69abbc0d93914598` を検証、`dpkg-deb -x` で
   `/legacy` へ展開。`/etc/ld.so.conf.d/00-legacy-pangox.conf` に `/legacy/usr/lib/i386-linux-gnu` を
   1行だけ追加して `ldconfig`。`ldconfig -p`でi386 7 sonamesが解決することを確認し、preflightは
   missing none となった（検査は緩めていない）。
3. bundle build: `ATOK_FCITX_TEST_IMAGE=atok-x3-fcitx5:26.04 sh tools/package/build-installer-bundle.sh`
   → EXIT0（network無効・read-only・UID1000）。`build/worker/atok-worker`,
   `build/fcitx5/atokx3.so`, `build/fcitx5/atokx3-install-paths.txt`, `build/installer-propertyaux/`
   の3bridge成果物を生成。イメージtagのみ `26.04` を使用（repo既定の `resolute` tagは本VMに無い）。
4. dry-run（書込みなし）: `python3 tools/package/install_system.py --assets-root /home/khiyowa
   --with-gtk2 --propertyaux-bridge build/installer-propertyaux` → 71 files、既存パスとの衝突0。
   出力は `/tmp/opencode/install-dryrun.txt`（一時領域、repo非収録）。
5. apply: 同コマンドに `--apply` と sudo → `PASS installed 71 files under /`、EXIT0。
6. 検証: `python3 tools/package/install_system.py --uninstall`（dry-run）が
   「verified 71 unchanged installed files」でEXIT0（hash/inode/mode/nlink一致、削除なし）。
   非rootの動的リンカ検査（`ld-linux --list`、製品コード実行なし）で addon（64bit）、
   worker／LE（32bit）とも `not found` なし。PropertyAuxは `libpangox-1.0.so.0` を
   `/legacy/usr/lib/i386-linux-gnu` 経由で解決した。配置は `/usr/lib/x86_64-linux-gnu/fcitx5/atokx3.so`,
   `/usr/lib/x86_64-linux-gnu/atokx3/{atok-worker,atokx3-tool.py,installed-gui.json,gtk2/*}`,
   `/usr/lib/iiim/le/atokx3/atokx3.so`, `/usr/share/fcitx5/{addon,inputmethod}/atokx3.conf`,
   `/opt/atokx3/**`, `/etc/opt/atokx3/*.cf`, manifest `/var/lib/atokx3-fcitx/manifest.json`。

未確認（区別の維持）: 実Fcitx5セッションでのaddon load、native Wayland/KWin・実デスクトップでの入力、
GUI設定保存、永続辞書／LE再起動後の保持、全設定項目。Fcitxの入力メソッド選択はper-userのままで、
本作業はIM選択・環境変数・自動起動を変更していない。Fcitx5は本VMで未起動の状態を確認した。

rollback: ファイル撤去は `sudo python3 tools/package/install_system.py --uninstall --apply`
（hash/inode不変のファイルのみ削除、`/var/run`・per-userデータ・Fcitx profileは保持）。apt導入した
i386 runtimeは `sudo apt-get remove` 系、`/legacy` と `00-legacy-pangox.conf` は個別に削除して
`ldconfig` で戻せるが、本記録では未実施。製品資産はrepoへ未収録、commit/pushなし。

## 2026-10-18 atok-worker SIGSEGV（strdup(NULL)）原因特定（利用者の調査依頼による）

利用者から「atok worker crashed with SIGSEGV in strdup()」の報告を受け、原因を調査した。AGENTS.mdの
「終了処理・入力中クラッシュの調査は利用者が再開を指示するまで保留」は、今回の利用者からの明示依頼で
満たした。保存済み証跡は上書きせず、本節を追記する。

### 観測

- `/var/crash/_usr_lib_x86_64-linux-gnu_atokx3_atok-worker.1000.crash`（Signal 11、`SegvReason:
  reading NULL VMA`）。スタック:
  `strlen (eax=0)` ← `strdup` ← `CManager::CManager(char*, NSIO_MNG*, NSIO_FLAG)`
  (`/opt/atokx3/lib/server/atokx3core.so`) ← `ATOKCtxtCreate` ← `ATOKopen` ← `CreateSession`
  ← `CAtokEngineCoreMng::CreateSC` (`/usr/lib/iiim/le/atokx3/atokx3.so`)
  ← `CSessionMng::CreateSC` ← `host_create` (`src/host/le_host.c:131`) ← `dispatch`
  (`src/worker/main.c`) ← `main`。ProcCmdline は native GUI role
  （`... atokx3.so /run/user/1000/atokx3/worker.sock --native-store
  /home/khiyowa/.local/share/atokx3/le-store --native-gui`）。
- 同時刻に Fcitx5本体のクラッシュ（`/var/crash/_usr_bin_fcitx5.1000.crash`）も残っていた。こちらは
  `libxim` → `Instance::postEvent` → `UserInterfaceManager::flush()` → `InputContext::frontendName()` で
  `SegvReason: executing writable VMA [heap]`。既報の未確定Fcitx5問題と同一signatureで、本節の
  原因とは別事象。worker死亡によるaddon側の連鎖か、独立かの切り分けは未実施。

### 再現（隔離、`/tmp/opencode` のみ使用。製品資産・実home storeは複製を読むだけ）

インストール済みworkerを直接起動し、`tools/ipc_client.py` から最初のCREATEを送ると、**100%再現**した。

```
d=/tmp/opencode/repro-worker-crash-20261018
mkdir -p $d/ipc $d/store && chmod 700 $d $d/ipc $d/store
LD_LIBRARY_PATH=/opt/atokx3/lib/server:/lib32:/usr/lib32:/lib/i386-linux-gnu:/usr/lib/i386-linux-gnu \
  /usr/lib/x86_64-linux-gnu/atokx3/atok-worker /usr/lib/iiim/le/atokx3/atokx3.so \
  $d/ipc/worker.sock --native-store $d/store --native-gui   # → CREATE で SIGSEGV
```

条件を変えても再現（環境・ロケール・ユーザー名・store内容・`--native-gui`有無は無関係だった）:
minimal env / `LANG=C.UTF-8` / `USER=probe` / 空store / 実store複製 / 5引数（native通常role）。

### 原因（実測で確定）

**workerが IIIMF desktop のユーザー名を `probe` に固定している**（`src/host/le_host.c:111,114`:
`desktop.user_name="probe"`, `IMArg{UI_USER_NAME,"probe"}`）。製品側 (ATOK LE/core) はこの名前を
**システムのユーザーDBで解決**（`getpwnam` 系 → NSS `/etc/passwd` 読み）し、その結果を `CManager`
コンストラクタで `strdup()` する。本VMには `probe` アカウントが無いため解決結果が NULL になり、
`strdup(NULL)` で SIGSEGV（`si_addr=NULL`）。

根拠:

1. strace（`-f`）で、SIGSEGV直前に製品プロセスが `/etc/nsswitch.conf` → `/etc/passwd`
   （`openat`/`read`/`close`）を繰り返す以外に目立ったファイル操作が無い。
2. 同一store・同一手順のまま、private mount namespace（`unshare -m -U -r`）内で `/etc/passwd` に
   1行 `probe:x:1001:1001:,,,:/tmp/.../probe-home:/bin/sh` を bind mount すると、同じCREATEが
   **正常応答（CREATE OK）**。同namespaceで `probe` 行を足さなければ同じく SIGSEGV。
   （`/tmp/opencode/passwd-probe-test.sh`、host package追加なし）
3. 過去のコンテナ検証がPASSしていたのは、probe環境が `/etc/passwd` を fixture で差し替えていたため。
   `tools/probe/passwd` は `probe:x:1000:1000:ATOK isolated probe:/tmp:/bin/sh` を含み、
   `tools/probe/run_probe.py`（`--mount ... target=/etc/passwd,readonly`）と
   `tools/probe/run_installed_gtk2.py`（bind mount）がこれを注入していた。実機にはこの差し替えが無い。
4. worker自身も固定名前提の実装を含む（`src/worker/main.c` のfresh store attestation/profile読取は
   `users/probe/atokx3.aen` を直接見る）。

なお実home storeには `users/probe`（今回のクラッシュ実行が作成、`.bin`未完）と `users/khiyowa`
（22:51、install前に作成）が併存していた。後者の生成主体は未特定（本節の結論には影響しない）。

### 修正の方向（未実施）

workerが実アカウントを LE に渡すよう変える（例: `getpwuid(geteuid())->pw_name` と実homeを使い、
固定 `"probe"`/`"localhost"` の試験identityを廃する）。ただしfresh store attestation・profile読取・
probe fixture・単体試験が固定名 `probe` 前提のため、同時に更新と再検証が必要。今回はコード変更・
rebuild・再installを行っていない（利用者の指示待ち）。

rollback/後始末: 本節の実験はすべて `/tmp/opencode` 配下と read-only の製品参照のみで、host install済み
71ファイル・manifest・実home store（利用者実行分を除く）を変更していない。`/etc/passwd` の差し替えは
private mount namespace 内のみで、hostの `/etc/passwd` は不変。

## 2026-10-18 利用者依頼による撤去・固定identity修正・VM再インストール

利用者から「一度撤去し、修正して再インストール」の明示依頼を受け実施。
開始時HEADは `3b33cd0c47ba54114b1218681243e433a965ab50`、既存変更は本REPORTのみ。
`sudo python3 tools/package/install_system.py --uninstall --apply` が71ファイルを撤去し、
per-user store・Fcitx profileを保持。GTK2依存パッケージ・legacy pangox設定も保持した。
Fcitx5はPID14288で起動中だったが、エージェントによる停止・再起動・設定変更は行っていない。

修正: 新 `src/host/account.h` は実効UIDの `getpwuid` 結果を検証し、アカウント名を複写して保持。
空名・`.`/`..`・slash・255byte超・UID不一致・解決失敗は拒否し、USER/LOGNAMEを参照しない。
`le_host.c` のdesktop/UI_USER_NAME、workerのfresh attestationとprofile読取を同じ名前に変更。
アカウント解決失敗時はworkerがsocket作成前に拒否。`localhost` 等の無関係な値は変更しない。
peer UID、private socket/store、O_NOFOLLOW、inode/hardlink等の安全検査は緩めていない。
実homeの内容を移動・削除・マイグレーションしていない（旧 `users/probe` も保持）。

Dockerでbundle再ビルド:
`ATOK_FCITX_TEST_IMAGE=atok-x3-fcitx5:26.04 sh tools/package/build-installer-bundle.sh` → PASS。
network無効・製品mount読取専用・UID1000で実施、ホスト開発パッケージ追加なし。

回帰試験:

- `tests/unit/test_native_store.sh` に新 `test_account.c` を追加。32bitとASan/UBSanで、非probe名、
  libc静的passwd領域の上書き、偽USER/LOGNAME、解決失敗と不正名の拒否を検証。
- `tests/unit/test_readonly_fop.sh`（native GUI profile読取試験を含む）と上記unitはbookworm内でPASS。
  初回はimageにUID1000のNSS entryが無く、profile試験のassertで失敗。安全検査を弱めず、
  `/etc/passwd` fixtureを `vmtester:x:1000:1000:...:/tmp:/bin/sh`（probeなし）にして再実行PASS。
- `sh tools/docker/check-installer-tests.sh` → unit 3＋19＋2件、isolated installer CLIすべてPASS。
- 新 `tests/ipc/check_account.py`: `/tmp/opencode/account-fix-install-20261018` にscratch installした
  製品をread-only mount、repo ro、network none、read-only container、UID1000 `vmtester`、fresh
  tmpfs storeで実LE検証。USER/LOGNAMEは意図的にprobeへ偽装。通常nativeとnative GUI workerの
  CREATE・FOCUS・「あ」入力と確定、native GUI role Save/Finish/readback、storeが
  `users/vmtester/atokx3.aen` に生成され `users/probe` は生成されないこと、STOP EXIT0を確認。
  初回の新試験はSaveのwire配列長を誤りE_REQUESTとなったため、既存試験と同じ合法payloadへ修正。
  最終結果は `PASS non-probe account: input/commit, native GUI Save/readback, account store`。
  純正GTK2 GUIを操作した試験ではなく、実LEのIPC試験である。

再インストール:
`sudo python3 tools/package/install_system.py --assets-root /home/khiyowa --with-gtk2
--propertyaux-bridge build/installer-propertyaux --apply` → `PASS installed 71 files under /`。
続く `python3 tools/package/install_system.py --uninstall`（dry-run）は71ファイルの不変性確認PASS、
削除なし。`git diff --check` PASS。製品資産をrepoへ収録せず、commit/pushなし。

実デスクトップの再起動・入力・設定GUI確認は利用者が手動で行う。現在のFcitx5は旧プロセスのままで、
修正後のnative Wayland/KWinやXWaylandの入力成功とは扱わない。別のFcitx5本体クラッシュの根本原因は
引き続き未確定。撤去は従来同様 `sudo python3 tools/package/install_system.py --uninstall --apply`。

## 2026-10-18 再インストール後の切断・DicUT未統合の開発側報告

利用者の「落ちた、stack traceを調べて開発環境向け報告をまとめる」依頼を受け、
`docs/vm-feedback-20261018.md` を作成。ソース修正・再インストール・GUI設定変更は行っていない。

- 23:38:09、PID18392のjournalにworker disconnectedを確認。調査時Fcitxは生存、worker不在。
  今回時刻の新core／signal stack traceは見つからない。23:37台のDrKonqiは旧coreの再表示。
- 旧Fcitx coreのDateは22:52:02、worker初回は23:05であり、先の「同時刻」の記述から同時発生を
  推定してはいけない。23:36:01のtraceはログアウト時SIGTERM(15)でSIGSEGVではない。
  旧worker Apportファイルは先行再現時にDate=23:10:55の再現版へ置換済み。今回の調査では不変。
- 隔離コンテナ（network none・製品/repo ro・UID1000・fresh tmpfs store）で、CREATE後にIPCを
  追加送信しないと10.41秒でread_end errno=11、disconnect status=10、EXIT10となることを実測。
  Fcitxは条件付き2秒heartbeatを持つため、今回GUI切断の原因確定ではなくlifecycle調査候補。
- GitHubのmain/installer branch先端を`git ls-remote`で確認、各 `1ec24b1` / `3b33cd0`。
  HEADはmainの子孫。DicUTコードはあるがfresh trial条件のメニュー登録のみ、native workerは
  CREATE_DICUTを拒否しており、installed DicUT統合が未実装。main未追従とは区別する。
- 報告書にstack traceの時刻別分類、再現ログ、関連ソース、未コミット修正の移送対象、開発優先度を記載。
  core・製品資産・実homeデータはrepoへ収録せず、commit/pushなし。

## 2026-10-19 worker切断lifecycle修正（PHASE 1）の開発側報告

対象は親レビューのPHASE 1、すなわち「完全なIPCフレーム間の無通信を異常としない」「未完の
header/payloadはSO_RCVTIMEOで有界に失敗させる」「malformed/EOFを安全に扱う」「監督下native
workerの終了を診断する」のみ。PHASE 2のDicUT統合は実装せず、`fcitx_installed_scope` のREDは
意図的失敗として残す。ソース修正とビルド・試験はすべてDocker内、製品資産はrepo外、repoはDocker
経由、network none・製品mount読取専用・UID1000・fresh storeを維持した。commit/pushはしていない。

変更:

- `src/ipc/wire.c`: フレーム先頭待ちを `poll(POLLIN, -1)` にし、完全フレーム間の無通信を
  受信timeoutと混同しない。いったん開始したheader/payloadの受信は従来どおり `SO_RCVTIMEO` で
  有界。`receive` は 0=clean EOF、-2=開始後EOF（truncated）、-1=errorを返す。`wire_read` は
  -2と「header完了後、payload 0byte以上を読む前の即時EOF」を `ECONNRESET`、時間切れは元の
  `EAGAIN` errnoを保持、clean EOFは0/errno=0とする。
- `src/worker/main.c`: monotonic `at_ms`・`last_request_ms`・`idle_ms`・最終request種別/長を出力。
  `read_end` は受信errnoを保持。peer/storeのcloseとsocket unlinkにmarkerを追加。`close()` は
  LinuxではEINTRでもfdが閉じているためretryを削除（危険な再試行を広げない）。
- `src/fcitx5/native_worker.{h,cpp}`: `pid()` を追加。`exited()` を実際にreapした時だけ
  `exitStatus_` を設定。`stop()` の最終waitpid失敗では `exitStatus_=0` を捏造せず-1、
  ECHILDはpid/statusを-1、新規spawn成功時にstatusを-1へリセット。
- `src/fcitx5/engine.{h,cpp}`: `logNativeWorkerExit()` はsleepせず、既に得たpid/status/observedを
  出力するだけにした。`observeNativeWorkerExit()` は `ATOK_IPC_DIAG=1` の時のみ
  `EventSourceTime` の10ms×最大50回（500ms）でwaitpidを非同期観測し、Fcitx/UI threadを
  ブロックしない。startup timeout時は実際のpidとreap statusを記録する。
- `tests/fcitx5/mock_native_worker.py` に `ATOK_TEST_MOCK_EXIT_DELAY_MS` を追加し、
  >40ms遅延終了でも実監督経路で観測できるfixtureにした。
- `Makefile` のunitに `test_native_lifecycle_diagnostics.py` を組み込み。

回帰試験:

- `tests/unit/test_wire_idle.c`（親追加の `truncated_payload_eof()` を含む）を
  `tests/unit/test_wire.sh` から32bitとASan/UBSanで実行。完全フレーム間idle、未完payload、
  malformed header、clean EOF、truncated payloadの全caseで
  `PASS wire: endian, coalesced frames, EOF, bounds, truncation, 1000 generated lengths`。
- `python3 tests/unit/test_native_lifecycle_diagnostics.py` → OK。`src/fcitx5/engine.cpp` から
  `std::this_thread::sleep_for` は排除（`grep` で0件）。
- `make check-ipc`（bookworm、repo rw・外部assets ro・Docker socket、EXIT=0、PASS 50行）に
  成功。実LEで `real LE idle 11s between complete frames keeps the worker alive`、
  `real LE CREATE after DESTROY + idle 11s accepts input`、malformedのoversize/short-frame/
  wrong-version/partial-header/partial-payloadを確認。既存のselection 23/23、internal Escape、
  native Save/GUI、DicUT Negotiate/permissionsもPASS。
- `tests/ipc/check_account.py` を、UID1000でprobeなしの `/etc/passwd`
  （`vmtester:x:1000:1000:...:/tmp:/bin/sh`）fixtureで再実行。
  `PASS non-probe account: input/commit, native GUI Save/readback, account store`。
  同時に `tests/unit/test_native_store.sh` も同fixtureでPASS（account安全検査は緩めていない）。
- CTest normal（`atok-x3-fcitx5:resolute`）: `13/14` PASS。`fcitx_ipc` は15.70秒でPASS。
  失敗は `fcitx_installed_scope` のみで、これはPHASE 2の意図的RED。
- CTest ASan（同image、`ASAN_OPTIONS=detect_leaks=0`）: `13/14` PASS、同じく
  `fcitx_installed_scope` のみ。`fcitx_ipc` は16.03秒でPASS。
- `tests/fcitx5/test_client.cpp` の `nativeWorkerExitDiagnosticTest` は、通常exit code 7、
  SIGTERM signal 15、遅延exit code 9の3 caseで、`ATOK_IPC_DIAG` の
  `component=engine event=worker_exit context=failure observed=1 ...` を検証。
- Python unit（no_settings、native_lifecycle、repository_audit、installer_main_port、
  installed_gtk2 package/launcher）はbookworm内でOK。親担当のlauncher installed 30/30は
  親側で独立確認済み。
- PHASE 2準備として親が独立coderに依頼した `aux_service.{cpp,h}` / `protocol.h` / `wire.h` の
  変更により、CTestの `fcitx_installed_gui` はrole mappingを含めてPASSする状態になった。
  ただしengine/main側はPHASE 1スコープを維持しており、DicUT登録を行う
  `fcitx_installed_scope` は意図的にREDのまま。

診断の実測:

- 実worker（`ATOK_IPC_DIAG=1`）のpartial-payloadで `read_end ... errno=104`（ECONNRESET）、
  wrong-versionで `errno=71`（EPROTO）、idle 11秒workerで `at_ms=22082 last_request_ms=22082`
  を確認。ログにrequest本文・key出力・入力文字列は含まれない。
- Engine側は上記のexit code/signalを `ATOK_IPC_DIAG` 時のみ、非ブロッキングのイベントループ
  タイマで記録する。入力喪失時の自動再起動や安全検査の緩和はしていない。

制約と未確定:

- 別のFcitx5本体クラッシュ／VM側の根本原因は引き続き未確定。コンテナ内のIPC成功を実GUI入力の
  成功とは扱わない。実Wayland/KWin/Fcitx5/GUIアプリ確認は利用者が手動で行う。
- `make test` 全体はbookworm内の `test-kana-baseline` ASanが `AddressSanitizer:DEADLYSIGNAL` で
  再現失敗するため完走しない。これは本変更以前からの環境依存事象で、同じkana baselineは
  resolute imageのCTest ASanではPASSする。他のunitは個別にPASS済み。
- `tests/fcitx5/test_installed_scope.cpp` の完全payload DicUT登録REDはPHASE 2として未実装のまま。
  上記CTest結果ではこの1件だけを除外して評価する。
- 成果物は `build/`・`/tmp/opencode` 配下のみ。製品バイナリ・辞書・製品設定・実home
  ユーザーデータ・配布アーカイブ・同梱IIIMFソースはrepoへコピー・stage・commitしていない。

## 2026-10-19 インストール済みDicUT経路（PHASE 2 CORE）の開発側報告

親のPHASE 2 CORE、すなわち「インストール済みnative storeでもDicUTを本物のworker/engine
経由で起動できるようにする」を実装した。完全payloadのインストール済みアドオンが
`atokx3-dicut` actionを登録し、standalone launcher（`atokx3-tool.py --tool dicut`）を
専用endpointで起動できるようにしつつ、fresh/legacy DicUTのgateは変更していない。
ソース修正と全試験はDocker内、製品資産はrepo外（`/home/khiyowa/ATOK for Linux X3/investigation`）、
network none・製品mount読取専用・UID1000・fresh storeを維持し、repoへ製品をコピーしていない。
commit/pushはしていない。

### 実装

- `src/ipc/wire.h` / `src/fcitx5/protocol.h`: 新type 16 `W_CREATE_NATIVE_DICUT` /
  `CreateNativeDicut` を追加。既存type 12 `CREATE_DICUT` はfresh専用のまま。
- `src/worker/main.c`: `native_dicut_enabled` と `ROLE_NATIVE_DICUT=4`、`native_dicut_session()`
  を追加。この能力は環境変数では付与できず、worker起動argvが
  `LE.so sock --native-store /private/store --native-dicut`（6引数）または
  `--native-gui` 併記（7引数、順序不問）のときだけ有効。type 16作成は
  `native_dicut_enabled && host_native_mode()` の両方を要求し、それ以外はE_STATE。
  type 13/14（DICUT_INITIAL/SET）はnative roleについても専用の`native_dicut_enabled &&
  host_native_mode()`とpinned native storeだけで認可し、fresh tmpfs attestationや
  `ATOK_DICUT_ALLOW_INITIAL_VIEW`を再利用しない。native roleではindex 5以外・未知shapeを
  E_STATEとして拒否する。従来argc 3/5/6の意味は不変。
- `src/fcitx5/aux_service.cpp`: インストール済みendpoint（`installed_`）がDictionaryを作る際、
  type 12ではなくtype 16をworkerへ送る。fresh経路はtype 12のまま。
- `src/fcitx5/native_worker.{h,cpp}`: `setInstalledDicut(bool)` と `installedDicut_` を追加し、
  `--native-dicut` を `setInstalledGui` とは独立に付与する。settings-only起動のargvは不変で、
  dictionary-only起動は `--native-dicut` だけを追加する。
- `src/fcitx5/engine.{h,cpp}`: インストール済みendpointで `startAuxService(socketPath,false,true,
  true,true)` とし、`atokx3-propertyaux` に加えて `atokx3-dicut` actionを登録。
  `openDicUT()` のインストール済み分岐は `{guiPython_, guiLauncher_, "--tool","dicut",
  "--socket", installedSocketPath_, "--owner-pid", getpid()}` を起動する。fresh分岐は不変。
  `activate()` で `nativeWorker_->setInstalledDicut(installedDicut_)` を設定。

### 回帰試験（すべてDocker内）

- CTest（`atok-x3-fcitx5:resolute`、normal・ASan/UBSan）: 各15/15 PASS。
  新規 `fcitx_installed_dicut_menu`（`test_client.cpp --installed-dicut-menu`）を含む。
  親REDの `fcitx_installed_scope`（完全payloadで`atokx3-dicut`登録、
  native=0／isolated socketで拒否）も PASS。normal buildディレクトリは
  `BUILD_TESTING=OFF` のまま残っていたため `-DBUILD_TESTING=ON` で再configureして実行した。
- `tests/ipc/check_native_dicut.py`（実LE・product-ro container）:
  `PASS native DicUT explicit capability, legacy rejection and cross-tool isolation`。
  `--native-dicut`有無で type16が受理／E_STATE、legacy type12は常にE_STATE、
  PropertyAux Save(11)・KEY(2)・cross-index(13 index1/2)はnative辞書sessionから拒否される。
- `make check-ipc`（`atok-x3-test:bookworm`、nested Docker、EXIT=0）: `check_worker.py`、
  `check_native_save.py`、`check_native_gui.py`、`check_dicut_negotiate.py`、
  `check_dicut_permissions.py`、`check_selection.py`（23/23）、`check_internal_escape.py` が全PASS。
- `tests/ipc/check_account.py`（UID1000・probeなし`/etc/passwd` fixture、実LE）:
  `PASS non-probe account: input/commit, native GUI Save/readback, account store`。
- `tests/unit/test_installed_dicut_environment/launcher/package/acceptance`:
  全PASS。`test_native_lifecycle_diagnostics.py`、`test_wire.sh`（新`test_wire_idle.c`含む）、
  `test_aux_wire`、`test_native_worker_port`、repository/installer/gtk2 unitもPASS。
- `tools/probe/run_installed_dicut.py` を参照する `test_installed_dicut_runner` は全PASSだが、
  `test_installed_dicut_runner_review` の2件（窓消滅をexit status 0にしない／worker死亡時の
  自動復帰を要求しない）は現行runner scriptに対してFAIL。これはrunner（別担当）側の範囲で、
  本COREの変更では`tools/probe/run_installed_dicut.py`を編集していない。

### 環境上の注意（本変更前からのもの）

- `atok-x3-test:bookworm` には `/usr/bin/python3` が無く、ASan PIEバイナリはこのホストカーネルで
  `AddressSanitizer:DEADLYSIGNAL` になる。`make test` 完走には、rootで
  `ln -sf /usr/local/bin/python3 /usr/bin/python3`、`--security-opt seccomp=unconfined` と
  `setarch x86_64 -R`（ASLR無効）、UID1000用passwd fixtureが必要。これらはいずれも
  テスト環境側の回避で、安全検査やテスト内容は緩めていない。fcitx5 CTestのASanは
  `-fno-pie -no-pie` 指定のため影響を受けない。

### 制約と未確定

- 検証済みは隔離Docker内の実LE IPC・CTest・unitまで。純正tray右クリックからの実起動、
  実Wayland/KWin/デスクトップでの辞書操作、登録語の永続辞書保持は未確認で、
  実ユーザーデータ・実homeには接続していない。コンテナ内の成功を実GUI入力の成功とは扱わない。
- `tools/probe/run_installed_dicut.py` によるインストール済みDicUTの総合受入（GUI入力・登録・
  worker再起動後の保持・uninstallまで）はrunner側の未完項目が残るため、未達のまま。
- 成果物は `build/`・`/tmp/opencode` 配下のみ。製品バイナリ・辞書・製品設定・ユーザーデータ・
  配布アーカイブ・同梱IIIMFソース／ヘッダはrepoへコピー・stage・commitしていない。

## 2026-10-19 親の独立再検証とnative DicUT追加レビュー

親の独立fresh buildは `/tmp/opencode/vm-feedback-parent-review-20261019-01/`。
`atok-x3-fcitx5:resolute`、repo ro、network none、UID1000、host home非接続、exec付きtmpfsで
normal／ASanを別directoryへconfigure/buildし、CTest各15/15 PASSを確認した。
ログは `normal-{configure,build,ctest}.log` と `asan-{configure,build,ctest}.log`。
ASanは `ASAN_OPTIONS=detect_leaks=0:abort_on_error=1`、UBSanは `halt_on_error=1` であり、
リーク検査まで成功したとは扱わない。

親はさらにbookworm内で `test_wire_idle.c` の32bit／ASan+UBSan実行と
`test_native_lifecycle_diagnostics.py` を独立実行しPASS。
`sh tools/docker/check-installer-tests.sh` も3＋19＋2件と隔離install/uninstall CLIをすべてPASS。

workerレビューでは二つの不足をREDテストで確認し、別のcoderが修正した。

- native DicUT roleからの予期しないCOMMIT／FORWARDを、fresh DicUT同様exit9で遮断する。
  修正前の親 `test_native_gui_scope.c` は子processのexit9要求でFAILした。
- native DicUT SETのindex／command family不一致は、GET同様E_STATEとする。
  修正前はE_REQUESTで親の拒否code検査がFAIL。malformed framingのE_REQUESTとfreshの従来挙動は維持。

親は修正後のscope testをno-probe passwd fixtureで独立再実行し、COMMIT／FORWARDの両方の
fail-fastと拒否codeをPASS確認。最新scratch workerは
`/tmp/opencode/review-scratch-20261019-01/worker/atok-worker`。
同workerを `atok-installed-gtk2:resolute` 内で、製品ro／repo ro／network none／UID1000
`vmtester`（probeなし）／fresh tmpfs native storeに接続し、拡張した `check_native_dicut.py`
（実Negotiate返信のsequence・NSS名、index5でのcross-family GET/SET拒否を含む）と
`check_account.py` の両方を親が独立実行しPASSした。

親の設定GUI再試験の失敗も保持する。`settings-gui-01` は `ATOK_EXTERNAL_DIR` 指定漏れで
製品起動前に停止。`settings-gui-02` は親の単体試験用CMake metadataがdistro標準配置ではなく、
Fcitxが `atokx3.so` とmenu probeを探索できずFAILした。これは設定保存の失敗やworker crashの
観測ではない。以後のGUI再試験は公式bundleと同じ `CMAKE_INSTALL_PREFIX=/usr` と
`FCITX_INSTALL_USE_FCITX_SYS_PATHS=ON` で別buildする。失敗ログを上書きしない。

この時点では総合DicUT GUI受入は未達。runner内の窓消滅からexit0を作る判定と、worker死亡時の
未対応な自動再起動を要求する試験は親レビューで拒否し、実終了status・明示的なFcitx再起動・
新workerでの辞書一覧再取得を必須にした。実デスクトップの操作・設定変更・host install、
commit/pushは行っていない。

### 親の設定GUI回帰 `settings-gui-03` PASS

上記の配置metadataを修正した親の別build（`installed/`、Release、公式bundle同様の
`/usr`／distro標準multiarch設定）で、最新scratch workerと既存公式bridgeを指定して実行した。
`ATOK_EXTERNAL_DIR='<外部investigation>' python3 tests/probe/check_installed_gtk2.py
--output-dir /tmp/opencode/vm-feedback-parent-review-20261019-01/settings-gui-03
--addon /tmp/opencode/vm-feedback-parent-review-20261019-01/installed/atokx3.so
--worker /tmp/opencode/review-scratch-20261019-01/worker/atok-worker
--bridge build/installer-propertyaux --ui-clicks 427,142 --ui-ok 472,507` はEXIT0。

実actionを試験専用addonの公開activate APIから起動し、純正GTK2設定画面のSave／再表示readback、
通常入力session自身のMODE_GET同期、通常入力・実entry readback一致、GUI終了後Fcitx生存、
uninstall後のprivate store・無関係ファイル保持を再確認した。summaryは
`Ｒ漢 → カナ漢`、両readback `カナ漢`、実COMMITとentryとも `地`、製品GUI exit1、worker exit0。
これは既存設定GUIの隔離Xvfb回帰であり、DicUTの登録・保持成功や実tray右クリック、
Wayland/KWin上の確認へ流用しない。

### native DicUT回帰の標準suite組込みと親再実行

親の `test_native_dicut_wiring.py` のRED（Makefile未登録・worker helper引数不足）に対し、
coderが `check-ipc` へ新native DicUT試験を登録し、helperの明示 `native_dicut` 引数と
Docker orchestration／直接container実行の二つの試験起動経路を実装した。
どちらも同じ実Negotiate・NSS identity・role分離・cross-index／family拒否を検査する。

親は信頼済みDocker controllerから `make -o worker check-ipc` を独立実行しEXIT0。
`-o worker` はrunnerの公式bundle生成と競合しないよう既存成果物の再ビルドだけを省く指定であり、
各IPC試験は省略していない。実LE idle 11秒とcontext再生成、native settings、追加native DicUT、
fresh DicUT、selection 23/23、internal EscapeがPASS。
`check_native_save.py` のunattested external bind-store caseは、外部connector-storesが
absent／read-onlyのため明示SKIP。他のfresh/native Save検査のPASSと区別し、当該caseの成功とは扱わない。
追加native DicUT単独試験は別途no-probe `vmtester` でもPASS済み。

### DicUT総合受入の先行PASSと、元アプリ復帰条件の追加レビュー

担当は純正 `DicUTAux` の登録・一覧・変換、制御されたFcitx再起動後の新worker
での一覧再取得、11.5秒idle後のcontext再生成、実GUI exit1／worker exit0、uninstall保持まで
先行checkerでPASSした（証跡
`/tmp/opencode/dicut-run-evidence/installed-dicut-parent-final-20261019-032334/` ほか）。
親も別ディレクトリ `vm-feedback-parent-review-20261019-01/dicut-gui-01` で同checkerを独立実行し
EXIT0。ただし、この版のrunnerはDicUT終了後に通常入力クライアントを閉じて再作成していた。
よってこのPASSだけで「元のアプリへ戻ってそのまま入力できる」とは主張しない。

親はcheckerに `original_client_input_after_gui` を必須として追加し、元process／元windowを
維持した入力再開を要求した。既存の担当最終summaryを新checkerへ渡すDocker試験は実際に
`KeyError: original_client_input_after_gui` でRED。この条件を含む総合受入は後続結果まで未達。
また、試験proxyの古いsocket掃除は有界のworker終了待ちが尽きた場合に失敗することを要求し、
旧workerが残っていても無条件unlinkするrunnerの不足を親の追加REDで検出した。
これらは試験条件を弱めず、実際の復帰と終了を検証するための追加レビューである。

### 親のPython全unit再実行

親は `atok-installed-gtk2:resolute`、network none／read-only root／repo ro／UID1000で
`python3 -m unittest discover -s tests/unit -p 'test_*.py'` を実行し123/123 PASS。
IIIMF headersは外部treeを `/iiimf` へro mountし、`IIIMF_SOURCE_DIR=/iiimf`、
`/work/build` は新規rw/exec tmpfsとした。bridgeの再buildとmock契約試験もDocker内で完走し、
ホストのmake・headers・コンパイラには依存していない。ログは
`/tmp/opencode/vm-feedback-parent-review-20261019-01/python-unit.log`。

## 2026-10-19 最終：同じ元アプリ復帰を含むinstalled DicUT親独立受入PASS

先行runnerの元アプリ再作成を廃し、元のwindow／PIDがDicUT終了後も一致することを検査した。
X focusをいったん外して元のGtkEntryへ戻す操作で、同じアプリの実FOCUS／KEY／COMMITが到達し、
受動widget readbackと一致する。先行runnerが新CREATEだけを待っていたことから、元アプリでは
入力できない製品制限と断定した説明は撤回する。coreの追加変更は不要だった。
試験proxy socket掃除も、有界の終了待ちでworkerが残る場合は明示失敗するようにした。

担当の厳格受入 `/tmp/opencode/dicut-run-evidence/installed-dicut-same-client-20261019-03`
に続き、親は別の新規directoryで次のコマンドを独立実行してEXIT0を確認した。

```sh
ATOK_EXTERNAL_DIR='/home/khiyowa/ATOK for Linux X3/investigation' \
  python3 tests/probe/check_installed_dicut.py \
    --output-dir /tmp/opencode/vm-feedback-parent-review-20261019-01/dicut-gui-02-same-client \
    --fixture /tmp/opencode/dicut-registration-target-20261015-01.json \
    --bridge build/installer-propertyaux
```

親summaryは `phase=installed_dicut_pass`。元clientのwindow6291459・PID54は終了後も同じで、
`original_client_no_restart=true` と `original_client_input_after_gui=true` を確認。
純正GUI内の実日本語入力と受動readback、実登録成功ACK・登録語一覧・通常入力での変換を観測。
contextの実DESTROY後に11.500秒idleし再入力成功。Fcitxを明示的に停止・再起動した別世代では、
同じprivate native storeでworker PID113→1264となり、新GUI／新workerからの実辞書一覧でも
登録語・読み・品詞が一致した。個別の登録文字列は外部fixture／外部証跡にのみ保持する。
製品GUIは最初と再起動後とも実exit1、旧／最終workerはexit0。Fcitx生存、uninstall後のstore保持もPASS。

試験専用addonが実登録actionを公開activate APIで起動し、終了status記録wrapperが引数／環境を
無改変で実インストール済みlauncherへ転送する。受動GTK moduleは読み取りのみ。
製品資産ro、network none、UID1000、新規private native store、私有Xvfb／DBus／homeを維持し、
runtimeからrepo全体やhost display／host homeは見せていない。先行版や失敗分は上書きしない。

確定範囲: 切断lifecycle回帰、native DicUT role統合、純正GTK2両GUIの隔離総合受入、
normal／ASan CTest各15/15、Python unit123/123、標準IPC suite（external bind-storeの明示SKIP1件を除く）。
未確認範囲: VMでの実切断の直接原因、別件Fcitx本体SIGSEGV、物理tray操作、native Wayland/KWin／
XWayland上の実アプリ経路、既存の実home／辞書、全設定項目、長期安定性。
本作業はhost install・host設定変更・commit/pushを行っていない。
`tools/audit_repository.py --working-tree` は既存の保持指定 `docs/.gui-trial.md.swp` だけでFAILのまま。

## 2026-10-19 利用者の再起動完了回答後の再インストール

利用者の「fcitx再起動してから再インストール」依頼に対し、実セッション再起動の手動実行を案内し、
利用者から「OK」の回答後に実施。開始HEADは `d51be5e`、作業ツリーはクリーン。
bundleは `ATOK_FCITX_TEST_IMAGE=atok-x3-fcitx5:26.04 sh tools/package/build-installer-bundle.sh`
で再ビルドPASS。既存i386 runtimeを使用し、apt変更なし。
`install_system.py --assets-root /home/khiyowa --with-gtk2 --propertyaux-bridge
build/installer-propertyaux` のdry-runが71ファイルで成功、sudo付き `--apply` が
`PASS installed 71 files under /`。uninstall dry-runは71ファイル不変性確認PASS（削除なし）。
検証出力は `/tmp/opencode/reinstall-20261019-verify.txt`。

注意: 観測したFcitx5は引き続きPID2924、workerなし。09:16:04生成の
`/run/user/1000/atokx3/worker.sock` が残り、そのlistenerはない（aux.sockのみFcitxがlisten）。
利用者回答だけで再起動成功やruntime清掃を実測したとは扱わない。既存socketは本作業では削除せず、
Fcitx再起動・GUI操作・入力確認も行っていない。同HEADの再導入であり、報告済みGUI終了／残留socket
不具合の追加修正は含まれない。per-user store・profileは保持、commit/pushなし。

## 2026-10-19 開発側修正（d51be5e）後のVM再インストール（利用者指示）

利用者の「インストーラ更新しました。再インストールして」の指示により、開発側修正
`d51be5e`（`fix: preserve idle worker sessions and integrate installed DicUT`）を
既存の明示承認（2026-10-18の本VM検証）と同一のVM環境で再インストールした。
開始時 `git status --short` は空、HEADは `d51be5e`（`origin/investigation/installer-staging` と一致）。
`a9845f1`（報告）と `b706e55`（固定probe修正）が `d51be5e` の祖先であることを
`git merge-base --is-ancestor` で確認（開発側が取り込み済み）。

実施:

1. bundle再ビルド: `ATOK_FCITX_TEST_IMAGE=atok-x3-fcitx5:26.04 sh tools/package/build-installer-bundle.sh`
   → EXIT0 `PASS built addon and native worker`。network無効・read-only・UID1000、イメージtagのみ
   `26.04`（repo既定の `resolute` は本VMに無い）。ホストへの開発パッケージ追加なし。
2. dry-run（書込みなし）: `python3 tools/package/install_system.py --assets-root /home/khiyowa
   --with-gtk2 --propertyaux-bridge build/installer-propertyaux` → EXIT0、`files=71`、既存パス衝突0、
   計画に `/opt/atokx3/lib/client/xaux/DicUTAux` を含む。出力は
   `/tmp/opencode/install-dryrun-20261019.txt`（一時領域、repo非収録）。
3. apply: 同コマンドに `--apply` と sudo → `PASS installed 71 files under /`、EXIT0。
4. 検証: `python3 tools/package/install_system.py --uninstall`（dry-run）→
   `verified 71 unchanged installed files`、削除なし。manifestは `/var/lib/atokx3-fcitx/manifest.json`。
   配置binaryはbuild成果物とSHA256一致:
   worker `d456f659d56386d44042348d7aa26a505ec0d483392dc037ecb5f9ec4eb78f64`、
   addon `eaabdb396a9eb5a53aae61bb8b2370e943df4ea3c2b6edc8d3331a10e1f1c274`。
   旧インストール時とはhashが変化（新source反映）。
5. 非rootの動的リンカ検査（製品コード実行なし）: 64bit addon、32bit worker、32bit LEはいずれも
   `not found` なし。32bit GTK2ツールは `libpangox-1.0.so.0` を
   `/legacy/usr/lib/i386-linux-gnu` 経由で解決（PropertyAux・DicUTAuxとも）。
   i386 GTK2ランタイムと `/legacy` は利用者の判断で保持済みのものを再利用し、今回apt変更なし。

host状態の区別: 本作業はVM root（`/`）への再インストールと配置検証まで。Fcitx5の再起動、IM選択、
環境変数、自動起動は変更していない（実行中Fcitx5 PID18392は削除済み旧addonをマップしたままで、
新addonのloadには再起動が必要）。native Wayland/KWin・XWayland上の実GUI入力、純正tray右クリック、
辞書ウインドウの実操作、登録語の永続保持、別件Fcitx本体SIGSEGVは未確認。コンテナ内の隔離検証成功を
実デスクトップ成功とは扱わない。rollbackは従来どおり
`sudo python3 tools/package/install_system.py --uninstall --apply`（per-userデータ・profile保持）。

## 2026-10-19 DicUTを閉じた後の設定起動拒否・入力不能のVM調査

利用者の再現報告により `d51be5e` のVMログとprocess/socket/lock、sourceを調査。
詳細は `docs/vm-feedback-20261019.md`。既存の本REPORT変更を保持して追記した。

- 09:16:19 DicUTAux起動、09:16:34/47・09:17:14の設定起動は
  `another ATOK settings GUI is already active` で拒否。共通GUI lockがその時点では保持中。
  ウインドウ終了後の純正GUI／launcher残存が疑われるが、当時の保持者PIDと待ちstackは未取得。
- 09:17:36/40にcontext handoff保留を確認。フラグ詳細がないため該当条件未特定。
- 09:17:42のworker切断はKDEログアウトのSIGTERM(15)後。最初の不具合の原因とは断定しない。
- 再ログイン後はFcitx5 PID2924生存／worker不在、listenerのない旧worker.sock（09:16:04生成）が
  残り、NativeWorker::startの既存path拒否で入力を再開できないことを確認。
  現在GUI lockの保持者なし。新coreもなし。既存socketの削除や安全検査緩和はしていない。
- build/配置hash一致。新しいソース修正・再install・GUI操作・設定変更・Fcitx再起動なし。
  新規証跡は `/tmp/opencode/dicut-close-20261019-a7vp_ubv/` に保存し、報告書には
  lock／handoff／再起動後stale socketを分け、次回のGUI手動確認と採取点を記載。
- 利用者追加回答: 辞書の閉じ方は「タイトルバーの×だったと思う」。記憶ベースの情報として
  詳細報告へ追記し、実操作ログによる確認とは区別した。

## 2026-10-19 VM更新証跡の開発環境への転記と残留socket修正

開発環境でHEAD／作業ツリーを確認後にfetchし、`origin/report/vm-feedback-20261018` の
`0e17e23` までfast-forwardした。`docs/vm-feedback-20261019.md` とREPORT追記をそのまま
取り込んだ。VM一時領域の `timeline.txt`／`sockets.txt`／`locks.txt`／`new-cores.txt` 自体は
Git未収録のため、この環境には未転記。取り込んだのはGit収録の証跡要約であり、生ログを
転送・再解析したとは扱わない。既存の `D AGENTS.md` と `docs/.gui-trial.md.swp` は保持した。

親のRED `test_native_worker_generation.py` は、旧固定 `worker.sock` がstale／liveの両場合に
起動拒否することをDocker内の模擬workerで確認した。修正は安全検査の解除や旧socketのunlinkではなく、
private runtime下に毎回新規の予測不能な0700 `generation-XXXXXX` を作り、その中のsocketを
workerへ渡す設計とした。旧固定socket・無関係ファイル・native storeの単一writer lockは維持する。

最初の実装にはstop時の再pinで別socketを自分のものと誤認する不足があり、親の追加REDが
`cleanup removed an unknown replacement, mode=0` を検出。別coderがsocketの最初のinode pinを
不変とし、runtime／generationのdirfdとdev/inodeを固定した。ready時の差替えは拒否し、cleanupは
世代directoryとsocket双方の同一性を確認してからanchored unlinkat／空directory削除を行う。
差替えsocket、rename後の差替えdirectory、未観測socket、無関係ファイルは削除しない。
bookwormにはUID1000のNSS entryがないため、追加REDの初回はアカウント解決で停止した。
これはcleanup検査の結果とせず、probeなしvmtester passwd fixtureをro mountして実際のREDを再確認した。

handoffは原因条件がVM証跡で未確定なので、barrierを緩めず診断のみ追加。
既定の保留ログにhandoffReady／created／busy／resetChecking／compositionActive／deferredKeys／
modeQueryPending／auxSavePendingの実値を、取消処理による変更前のsnapshotとして記録する。
入力textやraw keyは出力しない。これ自体をGUI入力不能の根本修正とは主張しない。

親の独立Docker再実行（`atok-x3-fcitx5:resolute`、repo ro／network none／UID1000／exec tmpfs）は
generation・port・handoff診断・既存非同期終了診断unitの計6/6 PASS。
ログ: `/tmp/opencode/vm-close-parent-review-20261019-01/native-unit.log`。
この時点ではWMタイトルバー×→PropertyAux→元／別アプリ入力の総合受入は実施中で、未達。
host/VM install・実GUI操作・システム設定変更・commit/pushは行っていない。

### 親の新supervisor独立build／実LE確認

`/tmp/opencode/vm-close-parent-review-20261019-01/{normal,asan}` にfresh out-of-tree buildし、
親のCTest normal／ASan各15/15 PASS。repo ro・network none・UID1000・exec tmpfs・host homeなし。
`CMAKE_INSTALL_PREFIX=/usr`／distro標準pathを指定し、ASanは
`detect_leaks=0:abort_on_error=1`／UBSan `halt_on_error=1`。
ログは同directoryの `normal-{configure,build,ctest}.log`／`asan-{configure,build,ctest}.log`。

さらに親は `tests/package/test_native_worker.cpp` と最新 `native_worker.cpp` をDocker内で
64bit supervisorへビルドし、`tests/package/check_native_worker.py` で実32bit LEを起動した。
`atok-installed-gtk2:resolute`、製品／repo ro、network none、UID1000 vmtester（probeなし）、
fresh scratch storeでCREATE／FOCUS／KEYによる変換・確定／STOPをPASS。
実行workerは既存の `/tmp/opencode/review-scratch-20261019-01/worker/atok-worker` をro参照
（今回worker/main.cに変更なし）。ログ `native-real.log`。
模擬workerだけでなく新世代socketを渡す実supervisor経由の入力成立を確認したが、
タイトルバー×後のGUI lock解放や実KWinの不具合解消へはまだ流用しない。

## 2026-10-19 実WMタイトルバー×の隔離再現：DicUTのhideとGUI lock保持

最終supervisor／診断sourceを含む公式bundleで、担当が
`tests/probe/check_installed_dicut_close.py` を実行した。
`/tmp/opencode/titlebar-final-20261019-02/` はEXIT1・phase=blocked。
私有Xvfb／openboxの装飾ボタンを実XTestでクリックし、`_NET_FRAME_EXTENTS` とgeometryから
座標を決定した（client0x80001e、668x602+307+297、extents0,4,24,0、click965,285）。
実KWinの操作再現ではなく、標準WM_DELETE_WINDOW経路の別WMでの検証である。

クリック後、clientはIsUnMappedだが純正DicUTAux PID131は生存し、poll待ち・2thread。
実installed launcher PID129も生存してnanosleep待ち、fd3で共通installed-gui.lockを保持していた。
試験wrapper PID128は子待ち。`/proc/locks` にPID129のFLOCK WRITEが実在した。
snapshotはteardown前の `close-lingering-snapshot.txt` と `dicuit-window-after-close.txt` に保存。

その状態で実登録PropertyAux actionを公開activate APIから呼ぶと、本当に別launcherが起動し、
実flock拒否とholder metadataに基づき `pid=129 tool=DicUTAux owner_pid=27` を表示して拒否した。
つまり、VMで疑われていた「窓は閉じたように見えるが先行GUIがlockを持ち続ける」経路を
この隔離条件で直接観測できた。lockの強制解除や隠れたprocessのkillでは回避していない。
teardown後にだけlauncherのexit1が記録されたため、それを×による自然終了とは扱わない。

### 先行close試験の意味の訂正

対照の `/tmp/opencode/close-windowclose-diag-20261019-01/` は
`xdotool windowclose` により `GdkWindow ... unexpectedly destroyed`／BadDrawableを記録した。
従来のexit1はsignal終了ではないが、これだけで製品の正常な×／終了ボタン経路を示すものでもない。
以前の受入の「GUI close成功」は、このX drawable強制破棄経路の終了として読み替える。
本REPORTの先行記録は保存し、この訂正と後続の実WM×試験を優先する。

別対照 `/tmp/opencode/propertyaux-titlebar-diag-20261019-01/` では、上記の不適切なDicUT終了を
使って設定画面まで到達した後、PropertyAux自体の実WM×はexit0で終了し残存しなかった。
これはPropertyAux終了経路の対照観測に限り、DicUT→PropertyAux連続起動の受入成功ではない。
この対照では元アプリの最初の入力計測が未達（別アプリ入力と後続の元アプリ変換は成功）で、
focus／計測条件も引き続き切り分ける。handoff barrierの緩和はしていない。

親は追加のpublic GTK2 fixture `test_dicut_close_lifecycle.c` を作り、DicUT型の
delete-event→hide(TRUE)を模擬した。既存shimをpreloadし、明示的なDicUT close opt-inを与えても
main破棄が起きず、Docker内で実exit7のREDを確認した。modal close／startup hide／PropertyAux／
opt-outではmainを終了しない条件も用意し、GTKの通常destroy経路を通す限定的修正へ委譲した。
製品バイナリの変更・強制kill／XDestroyWindowによる成功偽装・lockの強制解除は認めない。

launcherの新holder metadata書込みについては、親の追加REDでhardlink先の私有ファイルを
誤ってtruncateし得る不足も検出した。書込み前にlink数を検査し、無関係ファイルを保存して拒否することを要求した。
上記の生存・窓・lock観測はいずれも外部プロセス観測と公開GTK APIによるもので、
libxdoへの補助的なstrings調査には依存しない。追加のバイナリ解析は行わない。

### public GTK終了bridgeの実装と検証中の環境障害

`src/propertyaux/shim.c` にDicUT／明示opt-in限定のpublic GTK2 bridgeを追加した。
gtk_main開始時に、visible・non-transientのprimaryが一つだけの場合に監視を開始する。
複数候補なら推測せず拒否する。primaryのdelete-event後のidleで、製品handlerがhide済みかつ
他のvisible toplevelがない場合だけgtk_widget_destroyを呼ぶ。destroy signalで監視pointerを
無効化し、製品自身のdestroy処理とmain復帰へ進める。toplevel GListは全経路で解放する。
PropertyAux／opt-outには適用せず、modalのclose・startup hideもmain終了の契機にしない。
launcherはinstalled DicUTを明示選択した場合だけopt-inを設定し、継承値は他toolから除去する。
lock metadataのhardlink拒否も実装済み。

5mode GTK fixtureは最終bridge `b86f199ea06929652c5efae00a7f3a29fb92be16b707423433174c8c852f21b9`
で全PASS。`/tmp/opencode/dicut-close-accept-20261019-02` は総合PASSだったが、
GList／primary選択の追加レビュー前bridge `6975f692…` を使っているため最終版の証明とはしない。
元アプリへの実commitはあったが累積mirrorと最終commitの全体比較が誤っていた点を訂正し、
同じPID/windowを保持したbefore/afterの追記部分と実KEY／COMMITを比較するようにした。

最終版の担当run03、および親の再実行01／02は `/tmp` の7.7GiB tmpfs枯渇（errno28、
stdout flush失敗によるexit120）で完了しなかった。空のlogや初期summaryを成功証跡にはしない。
親は今回のnormal／ASan buildの再生成可能な `.o` だけを除去したが、まだ容量が足りなかったため、
自身のbuildと今回委譲のphase1 buildを以下へ退避し、元pathにsymlinkを残して証跡を保持した。
`/home/khiyowa/ATOK for Linux X3/investigation/vm-close-build-archive-20261019-01/`。
過去の製品stage・user data・失敗証跡は削除していない。

親run03は空白を含む外部output pathでrunnerのprobe compile shell quoting不足により停止。
親run04は再びhardcoded scratch `/tmp/opencode` のstageでENOSPCとなった。
これらをGUI終了の回帰とは扱わない。CLIに私有scratch rootを明示できる回帰REDを追加し、
既定path・隔離条件は維持しつつ、容量のあるディスクで再実行できるよう委譲した。
その際、再起動後の2回目のDicUT終了もtitlebar指定時は実WM×を使うことを要求した。

親のPython全unit再実行も記録: Fcitx-only imageでは32bit libc header不足、GTK imageの初回は
並行編集中の一時的なunused-variable compile error。source freeze後は145件中1ERRORで、
親が厳格化したclose checkerの追加条件をpositive fixtureが未設定なことによるKeyErrorだった。
実装を緩めずfixtureを更新して再実行する。未達のまま「全unit PASS」とは記録しない。

### 終了順序の追加RED（先行functional PASSの制限）

親がrun02のprimary実WM× `private/gui-product-1.log` を追加確認すると、
`dicut_close_bridge_destroy_primary` の直後から多数の `invalid unclassed pointer`／
`Gtk-CRITICAL ... gtk_object_set_data` があった。primaryでBadDrawableがなくても、
product自身のpost-main cleanupより先にwidget treeをdestroyしている可能性があり、
lock解放とexit1だけで「正常終了」とは呼べない。post-restartの旧closeにも
`unexpectedly destroyed` が残っていたため、2回目も実WM×を使う必要がある。

親はpublic GTK fixtureを強化し、main loopから戻るまでwidget treeが未破棄で、その後に
application自身が破棄する順序を要求した。bridge b86f…はmain rc10でREDとなった。
対応はhidden primaryへのgtk_widget_destroyではなく、outer gtk_main（level1）からの
public gtk_main_quitで製品自身のpost-main終了処理へ戻す方式を検証する。
nested modal／複数primaryは推測せず拒否し、close要求なしのhideでは発動しない。
strict checkerには全製品logのGTK破棄異常を拒否する条件も追加するよう委譲した。
run02は機能回復の観測としてのみ保持し、警告なしの最終終了受入を示すものではない。

親がfreeze済みnative部分を再確認し、Makefileの `make nativeunit`（port2＋generation3）5/5、
handoff／終了診断unit2/2をDocker内で再PASS。ログは退避先の `nativeunit-final.log`。
新generation回帰は既定のnativeunitから実行され、handoff診断回帰も既定testへ登録した。

scratch root指定と厳格なproduct log検査をrunnerへ追加後、親もGTK2 image／repo ro／
外部IIIMF source ro／network none／UID1000／buildとtmpのexec tmpfsでPython全unitを独立再実行し、
148/148 PASS（16.477s）。証跡は退避先 `python-unit-final-148.log`。
同一元PID/window・別PID/window・handoff-back・PropertyAux非残存のnegative case、
未収録log／GTK破棄異常の拒否、再起動後も実WM×を使うguardを含む。
これはCLI／unitの結果で、main終了順序修正版の実製品総合受入とは分ける。

### 終了順序修正版のbridgeとscratch境界

main loop level1でのみgtk_main_quitへ戻す修正を実装し、GList解放symbolも必須とした。
親の独立fixture5modeは全PASS（`parent-gtk-cleanup-order-green.log`）。
source `shim.c` SHA256 `6dfbb60b73b4217d0b3c6d00de68b892aad3acb273d1fdeda2f727640c009c91`、
最終installer bridge `a621d8551bdf29aa909f7c06ffcfb3307e5d88d099e4cd3f1958ce71816c3668`。
監視のためにwidgetを先にdestroyせず、製品自身のpost-main cleanupを維持する。

親run05は `/var/tmp` のscratchを指定してstageを作れたが、installerが
`alternate installation roots are only allowed below /tmp/opencode` で正しく拒否した。
scratch-root追加だけではこの安全境界を越えられない。installer検査は緩めず、CLIの
validatorも同じ境界で早期拒否する方針に修正した。ドキュメントの `/var/tmp` scratch推奨も訂正。
最終run06は既定scratchへ戻し、outputのみ `/var/tmp/atok-x3-vm-close-parent-20261019-06/` を使用。
親自身の失敗run03／04のstage（`installed-dicut-ay9sc75d`／`installed-dicut-0s2jgn5k`）だけを
退避先へ移し元pathにsymlinkを残して容量を確保した。元の製品・過去の証跡は変更していない。

## 2026-10-19 親独立最終受入：実WM×→設定GUI→元／別アプリ入力 PASS

最終bridge a621d855…で以下を親が独立実行し、strict checker EXIT0。

```sh
ATOK_EXTERNAL_DIR='/home/khiyowa/ATOK for Linux X3/investigation' \
  python3 tests/probe/check_installed_dicut_close.py \
  --output-dir /var/tmp/atok-x3-vm-close-parent-20261019-06 \
  --fixture /tmp/opencode/dicut-registration-target-20261015-01.json \
  --bridge build/installer-propertyaux
```

`summary.json`: phase=`installed_dicut_pass`、unfulfilled=[]。
標準の本物DicUT入力・登録・一覧・変換・fresh store・readonly製品・network none・
private home・native role/capability分離の全条件に加え、以下を確認した。

- 実openbox装飾×のXTest click → DicUT実exit1、純正product／launcher残存なし、実flock再取得成功。
- 続く登録済みPropertyAux actionで本物設定GUIを開き、実WM×でexit0、残存なし。
- 元アプリはPID54／window6291459を維持し入力成功。別アプリPID1132／window8388611でも入力成功。
  元アプリへforegroundを戻した後も再入力成功。mirrorの追記部分と実KEY／LE COMMITが一致した。
- context破棄後11.500454961秒idle → 再作成／入力成功。
- 明示的Fcitx再起動でworker PID115→1880、旧／新worker exit0。同じprivate storeの新workerから
  登録語一覧を実読戻し成功。2回目のDicUTも実WM×でexit1（post_restart_close_methodもwm_titlebar_button）。
- uninstall成功、private store保持。
- すべてのlauncherに対応する製品logが存在し、`BadDrawable`／`unexpectedly destroyed`／
  `invalid unclassed pointer`／`Gtk-CRITICAL`／`GLib-GObject-CRITICAL`を検査して全て不在。
  単にwindowが消えた、exit1だったという理由だけで正常終了とは判定していない。

実行log: 退避先 `parent-close-chain-06.log`。証跡本体は上記 `/var/tmp/...-06/` に保存。
fixture文字列・製品asset・実storeはrepoへコピーしない。途中失敗・古いbridgeの機能PASS・
ENOSPC・GTK警告・scratch境界拒否は前節のまま保存し、本結果と混同しない。

検証範囲はDocker内の実LE／Fcitx／Xvfb／openbox。menu起動は試験専用addonの公開activate APIであり、
物理tray操作ではない。実Wayland/KWin／XWaylandデスクトップ、既存home辞書、全設定、
長期安定性、別件Fcitx SIGSEGVの解消は未確認。VMへの追加install／設定変更は行っていない。

scratch-rootのinstaller境界を早期拒否する回帰追加後、親の最終Python全unit再実行は
149/149 PASS（16.851s）。`python-unit-final-boundary.log` に保存。
`git diff --check` はPASS。working-tree auditは保存した既存 `docs/.gui-trial.md.swp` の
3指摘のみでFAIL（未承認拡張子／binary／非UTF8）。当該user作業を消してauditを通してはいない。
task source／文書はworking treeに保持し、commit／pushは行っていない。


## 2026-10-19 利用者指示による撤去・手動再起動・`7f16a76`再インストール

利用者の「pull忘れてた。一回撤去して、その後マシン再起動して確実にsock葬ってから再インストール」
指示により実施した。再起動は利用者が手動で行った（エージェントは実行していない）。

- 撤去: 現行 `d51be5e` 版を `sudo python3 tools/package/install_system.py --uninstall --apply` →
  `PASS uninstalled 71 files; per-user data and Fcitx profiles retained`。
  `/opt/atokx3`、`/usr/lib/x86_64-linux-gnu/atokx3`、`/usr/lib/.../fcitx5/atokx3.so`、
  `/usr/lib/iiim/le/atokx3/atokx3.so`、manifestの消滅を確認。
- 再起動: 利用者操作。`uptime -s` = `2026-10-19 10:58:54`、再ログイン後の確認時刻 11:05。
  `/run/user/1000/atokx3` ディレクトリ自体が消え、09:16:04生成の旧 `worker.sock` も消滅。
  新Fcitx5 PID1942が稼働、worker不在。旧socketは削除せず再起動で解消した。
- リモート反映: HEAD `7f16a76`（`fix: finish DicUT titlebar closes and isolate worker socket
  generations`、`origin/investigation/installer-staging` と一致）。本修正は
  (a) installed DicUT限定のGTK終了処理によりタイトルバー×後のGUIロック解放、
  (b) worker起動ごとの私有 `generation-XXXXXX/worker.sock` 分離（旧固定socketは削除・再利用しない）、
  (c) context handoff保留時のgateフラグ診断、を含む。installer本体は `d51be5e` との差分なし。
- bundle再ビルド: `ATOK_FCITX_TEST_IMAGE=atok-x3-fcitx5:26.04 sh tools/package/build-installer-bundle.sh`
  → EXIT0。addon SHA256 `16071f65ab7150b370b9bb9cc610de12efd285998c2752a97ed91bf6b145b3d4`
  （`d51be5e` 版から更新）、worker `d456f659…`（不変）。network無効・read-only・UID1000、apt変更なし。
- dry-run: `files=71`、衝突0、計画に `DicUTAux` を含む（`/tmp/opencode/install-dryrun-20261019-b.txt`）。
  apply → `PASS installed 71 files under /`。uninstall dry-run → `verified 71 unchanged installed files`
  （`/tmp/opencode/uninstall-verify-20261019-b.txt`）。
- 配置binaryはbuild成果物とSHA256一致。非rootの動的リンカ検査で64bit addon／32bit worker／
  32bit DicUTAuxはいずれも `not found` なし。`libpangox-1.0.so.0` は `/legacy` から解決。
- 未実施: Fcitx5再起動、IM選択、実GUI入力、辞書の実操作。装着時点のFcitx5 PID1942は
  本addon未loadのため、実GUI確認前にFcitx再起動が必要。per-user store・profileは保持、commit/pushなし。

## 2026-10-19 `7f16a76` 実デスクトップ再現: DicUT終了ブリッジがarmされずロック残留

利用者がログインし直して新addonをロード後、実KWin/Waylandセッションで再現した。
「設定GUIの再表示はできる。辞書ユーティリティを一度開くと、辞書の再表示も設定オープンもできない」。

観測（JST、新Fcitx5 PID5841は11:17:56起動）:

- 11:18:22 worker PID6311が `generation-7tXryA/worker.sock` で起動（世代socket分離は機能、旧固定socket不使用）。
- 11:18:38 辞書ユーティリティ起動: launcher `atokx3-tool.py --tool dicut` PID6331（親はsystemd、fd3で
  `/run/user/1000/atokx3/installed-gui.lock` をflock保持）→ 製品 `DicUTAux` PID6333。
- 利用者がタイトルバー×で閉じた後も **launcher 6331とDicUTAux 6333が生存**。`lslocks` の
  `installed-gui.lock` 保持者は6331のまま。lockファイル内容は
  `pid=6331 tool=DicUTAux owner_pid=5841 started=2026-10-19T11:18:39+0900`。
  主ウィンドウ XID `0x1c0001e`（"ATOK 辞書ユーティリティ" 632x628）は `Map State: IsUnMapped`。
- 辞書の再表示／設定起動は 11:18:43 に
  `atokx3-tool.py: another ATOK settings GUI is already active: pid=6331 tool=DicUTAux ...` で拒否。
  以降も同じ拒否が続き、ユーザー可視症状と一致する。
- 新coreなし（`coredumpctl list --since '11:10'` は空）。入力用worker 6311は稼働のまま。

### 終了ブリッジが動いていないことの直接証拠（gdb、read-only検査）

DicUTAux 6333へattachして確認（表示・kill・設定変更はしていない）。

1. スタック: `main()` → `CDialog::DoModal()` → `gtk_main`（`/usr/lib/.../gtk2/libiiimcf.so.3` の
   ブリッジ）→ `gtk_main`（libgtk-x11-2.0）→ `g_main_loop_run` → `ppoll`。
   LD_PRELOADによる `gtk_main` 横取り自体は**実セッションでも効いている**。
2. ブリッジ内部状態: `lc_ready=1` / `lc_armed=0` / `lc_destroyed=0` / `lc_idle_source=0` /
   `lc_main_window=NULL`。`lc_install()` は成功（hook設置済み）だが、**`lc_arm()` がいちども
   主ウィンドウを確定していない**。`lc_arm()` は
   (a) 可視かつ非transientな `GTK_WINDOW_TOPLEVEL` がちょうど1つ、でなければ
   (b) 複数候補は "ambiguous" としてfail-closed、候補ゼロもそのまま何もしない（無言）。
   armされないと `delete-event` hookは何もせず、`gtk_main_quit()` は呼ばれない。よって
   製品は `DoModal()` のループから戻らず生存し、flockを保持し続ける。
3. `gtk_window_list_toplevels()` 実測: 種別0（TOPLEVEL）が2件 —
   無題 `0x8650df0`（X `0x1c00003` 200x200, `_NET_WM_WINDOW_TYPE_NORMAL`, 実現済）と
   `0x865f280`（X `0x1c0001e`, 辞書ウィンドウ）。他に種別1（POPUP）が10件。
   現在は全て `visible=0/mapped=0`。
4. ブリッジの `PAUX_BRIDGE event=dicut_close_bridge_*`（ready/armed/ambiguous/…) は、
   **readyが成功しているにもかかわらずjournalに1件も出ていない**。
   一方、製品自身の `DicUTAux[6333]: ... Started` は出ており、gdbから
   `write(2,...)` と `fprintf(stderr,...)` を実行すると双方ともjournalに出た。
   つまり実セッションではブリッジの診断だけが可視化されず、arm失敗が無言で起きていた。

### 追試（利用者承認のうえgdb配下で辞書を再起動して確定）

残留launcher PID6331をSIGTERMで終了（childも終了しflock解放、`installed-gui.lock`保持者なしを確認）し、
`atokx3-tool.py --tool dicut --dry-run` が返す正規のargv/envで `propertyaux-launcher`+`DicUTAux` を
gdbから起動して `lc_arm` 突入時に停止、GTK状態を実測した（`/tmp/opencode/arm-dump2-20261019.txt`）。

- `lc_arm` 突入時: `lc_ready=1` だが種別0（TOPLEVEL）の2件は**どちらも `visible=0`** —
  無題ウィンドウと `ATOK 辞書ユーティリティ`。種別1（POPUP）は14件、すべて `visible=0`。
  → `lc_arm()` は候補ゼロで無言return、`lc_armed=0` のまま（ambiguousではなく候補ゼロ）。
- `gtk_main()` から戻った直後も `lc_armed=0`。以降の `gtk_widget_show` を追跡すると、
  **最初のshowが辞書ウィンドウ自身 (arg0=辞書widget, is_dic=1)** で、その直後に
  `dic_visible=1` になる。つまり製品は `gtk_main()` に入った**後**に主ウィンドウをshowする。
- 併せて `ATOK_IPC_DIAG=1` を付けた実行で、ブリッジ診断
  `PAUX_BRIDGE event=dicut_close_bridge_ready` は出るが `armed` は出ないことを確認。
  ただし診断は `shim.c` の `#define fprintf(stream,...) do{ if(diagnostics_enabled()) fprintf(...);}while(0)`
  により `ATOK_IPC_DIAG=1` のときだけ出力される設計で、通常のインストール起動では無言になる。
  そのため実セッションでのarm失敗は観測不能だった（診断欠落ではなくopt-in設計）。

### 結論（VM側で確定）

- `7f16a76` の世代socket分離は機能（workerは `generation-7tXryA/worker.sock`、旧固定socket不使用）。
- 一方 **installed DicUTの×終了処理は実セッションでは発動しない**。直接原因は、
  `lc_arm()` が `gtk_main()` 突入時に「可視な非transientトップレベルが1つ」を要求するのに、
  この製品は `CDialog::DoModal()` が呼ぶ `gtk_main()` に入った**後**に辞書ウィンドウを
  `gtk_widget_show()` するため、突入時点では候補が0でarmできないこと。
  armされないと `delete-event` hookは常に素通りし `gtk_main_quit()` が呼ばれず、製品は生存して
  launcherが `installed-gui.lock` を保持し続ける → 以降の辞書再表示・設定起動が
  `another ATOK settings GUI is already active` で拒否される。
  隔離Xvfb受入では（show順が異なるため）armできており、実KWin/Wayland/XIM環境との差が出た。
- 実装提案: `gtk_main()` 突入時に主ウィンドウを事前確定する方式をやめ、`delete-event`
  emission hookが受け取る `params[0]` のウィンドウ自体を対象にする。その窓が隠れ、他に可視
  トップレベルが無くなった時点で `gtk_main_quit()` すれば、show順序に依存しない。
  併せて実セッションでarm状態を確認できるよう、診断既定値を検討する
  （`ATOK_IPC_DIAG=1` 前提のままだと今回の無言失敗が再発しうる）。
- 追試は追跡終了時にgdbがinferiorをkillしており、残留DicUTAux/launcherは残っていない。
  `installed-gui.lock` の保持者なし、Fcitx5 PID5841とworker PID6311は稼働のまま。
  設定変更・再インストール・commit/pushは行っていない。

## 2026-10-19 開発側修正: delete-event対象ベース終了ブリッジ（隔離14/14、実GUI未確認）

利用者転記VM報告（上の「`7f16a76` 実デスクトップ再現」）を受け、実KWin/Waylandで発動しなかった
installed DicUT終了ブリッジを再設計した。利用者が転記したREPORTの指摘を開発環境で確認・修正したもので、
バイナリ逆解析は行っていない。

原因（VM報告のgdb観測）: 先行実装は interposed `gtk_main()` 突入時に
`gtk_window_list_toplevels()` を走査し、可視・非transientな `GTK_WINDOW_TOPLEVEL` が1つだけなら
armする方式だった。しかし製品は `CDialog::DoModal()` が呼ぶ `gtk_main()` に入った後に辞書窓を
`gtk_widget_show()` するため、突入時点で候補ゼロとなり一度もarmされない。armされないと
`delete-event` hookは素通りし `gtk_main_quit()` が呼ばれず、DicUTAux/launcherが生存して
`installed-gui.lock` を保持し続け、以降の辞書再表示・設定起動が拒否される。

修正（`src/propertyaux/shim.c`、公開GTK2/GLibのみ）:
- `gtk_main()` 突入時の可視走査をやめ、`delete-event` の emission hookが受け取る `params[0]`
  （emission hookでは先頭がinstance）のウィンドウ自体を対象にする。対象は可視・非transientの
  `GTK_WINDOW_TOPLEVEL` に限定。公開signal hookなので `n_param_values>=1` を検査する。
- 入れ子 `gtk_main`（`gtk_main_level()!=1`）はhook時点で `blocked_nested_main` として拒否し、
  さらにidle側でもlevelを再検査する。入れ子modalを終わらせてもprocessは終わらず、また製品が
  idle前にnested loopから戻るとidleが最外levelを見て誤って終了しうるため。
- 対象の `destroy` を監視してstale pointerを避ける。destroy watcherは同時に1本だけ保持し、
  対象が切り替わったら直前のwatcherを `g_signal_handler_disconnect` で外す（対象ごとに
  接続を積み上げない）。idleでは対象が隠れ、他に可視トップレベルが無い場合のみ最外
  `gtk_main` の終了を要求する。widget破棄／kill／X resource破棄／flock解放／exit status捏造はしない。
- interposed `gtk_main()` 各呼び出しにmonotonic counterから別IDを払い出し、最内で実行中のIDを
  `lc_active_loop` に保持して呼び出しの前後でsave/restoreする。観測は捕捉時のactive IDを記録し、
  そのinvocationが返った時に保留観測（idle sourceと対象）を `g_source_remove` でcancelする。
  counterとactive IDを分離してreturn時に復元しないと、nested loopのIDが残り、その後の外側
  deleteが誤ったgenerationを記録してcancelが効かず、次のloopを終了してしまう（下記-03の失敗）。
- lifecycle診断 `PAUX_BRIDGE event=dicut_close_bridge_*`（ready／blocked_target_visible／
  blocked_other_visible／blocked_nested_main level=／unavailable／quit_main）は `ATOK_IPC_DIAG`
  未設定でも既定出力する。既存の `#define fprintf` gatingはそのままなので、他のIPC traceは
  既定で有効化されない。製品text／ユーザー入力は出力しない。

RED→GREEN（親が拡張した公開GTK2 fixture、`tests/probe/test_dicut_close_lifecycle.c` 14モード）:
- 初回実装（idle時のlevelのみ検査）は親の追加REDで2件失敗した。`nested-unwind` は製品自身が
  delete handlerからnested loopを `gtk_main_quit()` で抜け、外側loopでidleがlevel1を見て
  rc12。`reenter` は製品自身が先行外側loopを抜け、hidden窓のまま2度目の `gtk_main()` に入ると
  残ったidleが新loopを終了しrc12。親snapshot `review-bridge` の再現ログは
  `/tmp/opencode/vm-delayed-close-parent-20261019-01/lifecycle-nested-review-red.log`
  および `lifecycle-loop-scope-review-red.log`（初回REDは `lifecycle-expanded-red.log`、
  late-main rc7／既定診断欠落）。
- loop-scope修正（本節最終形）でも、親の追加RED `nested-then-reenter` が `-03` artifactで
  rc12＋誤 `quit_main` だった。原因は `lc_loop_generation` を払出しcounterと実行中IDの両方に
  使い、nested loopのreturn時に外側IDへ戻していなかったこと（nested loop2 return後も
  generation=2が残り、後続の外側deleteがgeneration2を記録→外側returnのcancel比較が不一致→
  次のloopを終了）。親ログは
  `/tmp/opencode/vm-delayed-close-parent-20261019-01/lifecycle-nested-generation-red.log`
  （他13モードPASS）。修正はcounterとactive IDを分離し、呼び出しごとにsave/restoreする方式。
- 上記修正後、fresh bridgeで14/14 PASS。実行:
  `python3 tools/probe/check_dicut_close_lifecycle.py --bridge /tmp/opencode/dicut-close-fix-20261019-04/bridge`
  （image `atok-installed-gtk2:resolute`、repo ro、`--tmpfs=/tmp`、network none、UID1000）。
  main／late-mainは既定で `quit_main` 診断を出力。nested系は `blocked_nested_main level=2`、
  other-visibleは `blocked_other_visible`、refuse-closeは `blocked_target_visible`。
  `reenter`／`nested-then-reenter` は `ready` のみで `quit_main` を出さない（返ったloopの
  保留観測がcancelされ、後のloopを終わらせない）。
- bridge build: `tools/build_propertyaux.sh` を `atok-x3-test:bookworm`（repo ro、
  `/iiimf` ro headers、network none、UID1000）で実行。最終artifactはrepo外
  `/tmp/opencode/dicut-close-fix-20261019-04/bridge`（`libiiimcf.so.3` 71776 bytes、
  SHA256 `7aebf1f2a84777bd5bee2a0a493d129cd9bc9fa84cfefbe09e03a82767a3188e`）。
  対象ウィンドウ判定は `g_type_check_instance_is_a` でGtkWindow型を確認してから
  `gtk_window_get_window_type` を呼び、GtkWidget信号を誤ってGtkWindowへcastしない。
  先行の `/tmp/opencode/dicut-close-fix-20261019-02/bridge`（型検査追加前）と
  `/tmp/opencode/dicut-close-fix-20261019-03/bridge`（generation bug残）は比較用に保持。
- shim mock契約（`atok-x3-test:bookworm`、`/tmp/opencode` tmpfs）:
  test_style_queries、test_shim_contract（通常／badid／dicut-start）、test_shim_kana（4モード）
  すべて rc=0。test_shim_kanaは `/tmp/opencode` と `./libiiimcf.so.3` を要求するため、
  環境によりrc2となる（コード回帰ではない）。

未確認・限界: 上記は隔離Docker内の公開GTK2 fixtureとmock契約まで。実KWin/Wayland/XWaylandでの
手動確認、実製品GUIのタイトルバー×、実home／既存辞書、host installは行っていない。隔離Xvfbの
成功を実GUI成功とは扱わない。親のfinal real product strict acceptanceとPython全unitは別途。
commit／push／host設定変更はしない。既存の `D AGENTS.md` と `docs/.gui-trial.md.swp` は保持。
`origin/report/vm-feedback-20261018`（`b05a468`）のREPORT追記はmerge/cherry-pickせずpatchで
append-only取込し、両系統の追記を保持した。

## 2026-10-19 親の独立最終検証と実製品strict受入PASS（隔離、docs確定）

親が開発側 `-04` artifactと現作業ツリーを独立検証し、実製品の隔離strict受入までPASSした。
本節はその結果の転記で、追加の実装・試験は行っていない（docsのみ）。

- source凍結: `src/propertyaux/shim.c` SHA256
  `2f86d8b3d59d2d0ce8c8aebf3090aff532e40d25ffcb7df00b6aa304bf01c5fd`。
- bridge独立再ビルド: 親が `tools/build_propertyaux.sh` を bookwormで実行し
  `/tmp/opencode/vm-delayed-close-parent-20261019-01/final-bridge/libiiimcf.so.3` を生成。
  SHA256 `7aebf1f2a84777bd5bee2a0a493d129cd9bc9fa84cfefbe09e03a82767a3188e` は開発側
  `/tmp/opencode/dicut-close-fix-20261019-04/bridge/libiiimcf.so.3` と一致
  （build log `final-bridge-build.log`）。
- 公開GTK2 fixture: `lifecycle-final.log` は14/14 PASS（既定診断含む）。
- Python unit: `python-unit-final.log` は149/149 PASS（16.303s）。条件は
  `atok-installed-gtk2:resolute`、ro source/header、tmpfs `/work/build`、synthetic `/etc/passwd`。
- core CTest: `ctest-normal.log` は15/15、`ctest-asan.log` は15/15
  （`ASAN_OPTIONS=detect_leaks=0`）。
- 実製品strict受入: 出力dir `/var/tmp/atok-x3-delayed-close-parent-20261019-02/`
  （`summary.json`、ログ `strict-product-final-02.log` は親の
  `/tmp/opencode/vm-delayed-close-parent-20261019-01/` 側）はEXIT0、
  `PASS installed DicUT WM titlebar close -> settings -> original/second-client input`。
  `summary.json` は phase=`installed_dicut_pass`、unfulfilled=`[]`、close_method=
  `wm_titlebar_button`、DicUT `gui_exit_status=1`・`gui_product_lingering_after_close=false`、
  実共有flockの再取得 `gui_lock_reacquired_after_dicut=true`、PropertyAux
  `propertyaux_exit_status=0`・`propertyaux_lingering_after_close=false`、元clientはPID54／
  window6291459を保持（`original_client_pid_reused`／`window_reused`=true）、別clientはPID1130／
  window8388611、`original_client_after_settings`／`second_client_after_settings`／
  `original_client_handoff_back`=true、`idle_seconds_after_context_destroy`=11.50011414900655、
  workerは `restart_old_worker_pid=114`→`restart_new_worker_pid=1880`（generation 1→2、
  old worker exit0）、`dictionary_survives_worker_restart`／`real_le_list_after_restart_matches`=
  true、2回目のDicUTも `post_restart_close_method=wm_titlebar_button` で exit1。製品logはstrict
  checkerを通過（BadDrawable／unexpectedly destroyed／invalid unclassed pointer／Gtk-CRITICAL／
  GLib-GObject-CRITICALなし）。
- 条件: network none／product ro／fresh store／private Docker Xvfb+openbox／test public action。
  物理trayや実KWin/Wayland/XWaylandでの入力は未確認で、隔離成功を実GUI成功とは扱わない。

失敗した中間試行（GUI失敗ではない）:
- `/var/tmp/atok-x3-delayed-close-parent-20261019-01/`（`strict-product-final.log`）は
  controllerのinstallが **ENOSPC**（`[Errno 28] No space left on device`）で失敗し、
  GUIに到達する前の停止。GUI失敗でも成功でもない。
- 容量回復のため、失敗中のcurrent workroot `/tmp/opencode/installed-dicut-qkssnf60` と、
  既知完了済みの先行親strict workroot `/tmp/opencode/installed-dicut-kjold4de`
  （`/var/tmp/atok-x3-vm-close-parent-20261019-06` summary由来）を
  `/var/tmp/atok-x3-delayed-close-archive-20261019-01/` へ各basenameを保ってarchiveし、
  元pathはevidence参照用にsymlink化した。両dirを参照する稼働Docker mountがないことを確認済み。
  他の旧ファイルは削除していない。最終 `-02` の新workroot
  `/tmp/opencode/installed-dicut-49rmzm46` は許可boundary下の実pathのまま。
  scratch検証は緩和していない。archiveは保存専用で、supported scratchrootではない。

unit setupの前提・中間失敗（正式受入とは区別）:
- `python-unit.log`: bookwormでNSS/headersなし・`/usr/bin/python3`不在。
- `python-unit-configured.log`: `/usr/bin/python3` のみ不在。
- `python-unit-resolute.log`: resoluteで32bit dev headers不在。
- `python-unit-review.log`: 編集中の未使用関数を対象にした試行で失敗し、最終stable149とは別。
- これらは前提不足／中間試行で、真正GUIの失敗ではない。採用するのは
  `python-unit-final.log` の149/149のみ。

その他:
- repository working-tree auditは既存 `docs/.gui-trial.md.swp` のみでFAIL
  （`audit-working-tree.log`、Unapproved file type／Binary-archive／Not UTF8）。
  同swpと `D AGENTS.md` は保存。`git diff --check` はPASS。
- host install／設定変更／VM操作／commit／pushは行っていない。

再現command（隔離Docker。実asset・worker・addonを別途用意する前提）:
- fixture:
  `python3 tools/probe/check_dicut_close_lifecycle.py --bridge /tmp/opencode/vm-delayed-close-parent-20261019-01/final-bridge`
  （開発側latestは `/tmp/opencode/dicut-close-fix-20261019-04/bridge`）。
- 実製品strict受入:
  `python3 tests/probe/check_installed_dicut_close.py --output-dir <空dir> --fixture <fixture>
  --bridge <bridge>`（親は `/var/tmp/atok-x3-delayed-close-parent-20261019-02` を使用。
  scratch rootは `/tmp/opencode` 配下に限る）。

## 2026-10-19 利用者指示による撤去と `6e1710a` 再インストール（VM）

利用者から「修正したので撤去して再インストール」と依頼を受け、`6e1710a`
（`fix: handle delayed DicUT display and scope close requests to GTK loops`）で実施。
開始時点のHEADは `6e1710a`、作業ツリーはクリーン。前回装着（`7f16a76`）を先に撤去した。

- 撤去: `sudo python3 tools/package/install_system.py --uninstall` のdry-runが
  `verified 71 unchanged installed files; no files removed`、`--apply` が
  `PASS uninstalled 71 files; per-user data and Fcitx profiles retained`。
  `/opt/atokx3`・`/usr/lib/x86_64-linux-gnu/atokx3`・`.../fcitx5/atokx3.so`・
  `/var/lib/atokx3-fcitx/manifest.json` の消滅を確認。per-user store
  `/home/khiyowa/.local/share/atokx3/le-store` は保持。
- bundle再ビルド: `ATOK_FCITX_TEST_IMAGE=atok-x3-fcitx5:26.04 sh
  tools/package/build-installer-bundle.sh` がEXIT0（host apt変更なし）。
- 装着: dry-runが `destination root=/; files=71`、conflict 0。`--apply` が
  `PASS installed 71 files under /`。直後のuninstall dry-runも
  `verified 71 unchanged installed files` で整合。
- 一致確認: addonは `16071f65ab7150b370b9bb9cc610de12efd285998c2752a97ed91bf6b145b3d4`
  （前回と同一 = `src/fcitx5`系は未変更）、workerは
  `d456f659d56386c44042348d7aa26a505ec0d483392dc037ecb5f9ec4eb78f64`（同一）。
  今回の機能差は `src/propertyaux/shim.c` のブリッジのみで、装着物
  `/usr/lib/x86_64-linux-gnu/atokx3/gtk2/libiiimcf.so.3` は
  `7aebf1f2a84777bd5bee2a0a493d129cd9bc9fa84cfefbe09e03a82767a3188e`（開発側の凍結
  source `2f86d8b3…` からの独立再ビルド報告と一致）。`installed_gui.py` の差はコメントのみ。
- manifest SHA256 `c1c432474447800f2b9fe31d4c04b0841d8586e1bf86386c528539cc3907e521`。
- ローダ確認（非root、`--list`）: 64bit addon、32bit worker、32bit `DicUTAux`／`PropertyAux`
  いずれも `not found` なし。
- 未実施: Fcitx5再起動、実GUIでの辞書×→設定起動／入力確認、設定変更、commit/push。
  addon／workerは前回と同一ハッシュのため、ブリッジ修正は次回の辞書起動で読み込まれる
  （Fcitx再起動は必須ではない）。
- 証跡: `/tmp/opencode/uninstall-dryrun-20261019-c.txt`、
  `/tmp/opencode/uninstall-apply-20261019-c.txt`、`/tmp/opencode/build-20261019-c.txt`、
  `/tmp/opencode/install-dryrun-20261019-c.txt`、`/tmp/opencode/install-apply-20261019-c.txt`。

## 2026-10-19 「再表示できない」原因特定: 辞書ウィンドウ内「終了」ボタンは delete-event を出さない（VM実機）

利用者から `6e1710a` 再装着後に「やはり再表示しない」との報告。再起動・Fcitx再起動・
kill は行わずに採取したところ、`6e1710a` の delete-event 方式では拾えない閉じ経路が
あることを実機で特定した。ブリッジ実装の欠陥ではなく、製品側のもう一つの閉じ経路。

利用者症状の実測（12:40:10 起動の辞書ユーティリティ、PID 12832/12834）:
- 起動時に `PAUX_BRIDGE event=dicut_close_bridge_ready` は出る（新ブリッジが
  `LD_PRELOAD=/usr/lib/x86_64-linux-gnu/atokx3/gtk2/libiiimcf.so.3` で読み込まれている）。
- 12:41 時点で辞書ウィンドウ `0x1c0001e` は `IsUnMapped`、DicUTAux 12834 は生存、
  launcher 12832 が `installed-gui.lock` を保持。以降の辞書再表示・設定起動は
  `another ATOK settings GUI is already active` で拒否（12:39:19 / 12:40:14 に記録）。
- ブリッジ診断は `ready` のみで `quit_main` も `blocked_*` も出ていない。gdb 実測でも
  `lc_ready=1 lc_target=NULL lc_target_generation=0 lc_target_watched=NULL`
  → delete-event emission hook は**一度も発火していない**（`lc_target` が消費された
  のではなく hook 自体が呼ばれていない）。

対照: タイトルバー×に相当する経路は正常（この装着で確認）:
- KWin スクリプトの `window.closeWindow()`（タイトルバー×と同じ `Client::closeWindow()`）
  → `ready` → `quit_main`、DicUTAux 終了、window消滅、lock解放。
- X から合成した素の `WM_DELETE_WINDOW` ClientMessage でも同じく `quit_main` → 終了。
- なお `_NET_CLOSE_WINDOW` を root へ送る版は KWin に無視され不成立（窓は開いたまま）。
- フォーカス喪失（別窓アクティブ化）でも、Escape でも隠れない。

原因（製品の「終了」ボタン経路）:
- 画面上の辞書ウィンドウ（632x628、`ATOK 辞書ユーティリティ`）を取得・確認したところ、
  下部に製品の「終了」ボタンがある（window-relative 約 497,606 付近、ラベル `終了`）。
- このボタンを XTest でクリックすると、ウィンドウは `IsUnMapped` になり、DicUTAux は
  生存したまま、lock も保持され、ブリッジは `ready` のみ（`quit_main` なし）。
  利用者症状を完全に再現できる。
- 同プロセスを gdb で覗くと、辞書toplevel `ATOK 辞書ユーティリティ` の widget は破棄
  されず `visible=0`（隠しただけ）で生存。プロセスは15秒以上そのまま。
- `gtk_widget_hide` にブレークポイントを置いて「終了」を押すと、製品自身のコードから
  呼ばれている。バックトレース（製品バイナリはシンボルあり）:
  `CAtdicutDlg::XWindowProc` / `CAtdicutDlg::XVWindowProc` →
  `CAtdicutDlg::OnAAPSaveUIInfo(CAuxData*)` → `CAtdicutDlg::SendAAPClose()` →
  `CWnd::ShowWindow(int)` → `ShowWindow(_GtkWidget*, int)` → `gtk_widget_hide()`。
- つまり「終了」は delete-event を媒介せず、製品が直接 `gtk_widget_hide()` で窓を隠す。
  旧ATOK補助ツールは常駐前提のため、窓を隠してもプロセスは終了しない。connector の
  launcher は子プロセス終了まで共有 lock を保持するので、結果的に再表示・設定起動が
  すべて拒否される。

対策の方向（開発側判断用。当VMではコード変更・再装着はしていない）:
- shim（`src/propertyaux/shim.c`）で `gtk_widget_hide` を interpose し、対象が
  「可視の非transient GTK_WINDOW_TOPLEVEL」「外側 gtk_main level==1」「他に可視toplevel
  なし」の条件で `gtk_main_quit` する（delete-event 側の `lc_qualify`／`lc_idle_check`
  と同じ判定を再利用できる）。注目点: hide は emission hook ではないので
  `gtk_widget_hide` の interpose か、対象toplevelの可視性変化（`notify::visible`／
  unmap）の監視が必要。
- あるいは製品が「終了」時に送る AAP close 通知（`SendAAPClose`）を addon／launcher 側で
  捕まえ、GUIプロセスを正常終了させる（製品はAAPへcloseを通知している）。

補足・後始末:
- 採取中に残っていた阻害プロセス（launcher＋DicUTAux）は `SIGTERM` で正常終了させ、
  lock 解放・残留なしを確認（`pgrep -x DicUTAux` なし、`installed-gui.lock` 解放）。
  設定変更・Fcitx再起動・入力メソッド変更は行っていない。
- ブリッジ診断は stderr 出力のため、addon 起動時は journal（`kwin_wayland_wrapper[PID]`）、
  手動起動時は launcher の stderr に出る。
- 証跡: `/tmp/opencode/evidence-hide-trace-20261019.txt`（gdb `gtk_widget_hide`
  ブレークポイントのバックトレース）、
  `/tmp/opencode/evidence-dicut-終了-button-20261019.png`（辞書ウィンドウの取得画像）、
  `/tmp/opencode/dicut-launch-20261019-{c,d,e,f}.txt`（合成×／KWin close／
  フォーカス・Escape／「終了」ボタン各試行のブリッジ診断）、
  再現用補助: `/tmp/opencode/send_wm_delete.py`、`/tmp/opencode/send_net_close_window.py`、
  `/tmp/opencode/click_at.py`、`/tmp/opencode/send_key.py`、`/tmp/opencode/grab_window.py`。

## 2026-10-19 `d46009d` VM報告の取込と「終了」ボタンの親RED

開発側HEAD `6e1710a` で `git fetch origin` を実行し、報告ブランチの更新
`b05a468..d46009d` を取得した。上の再インストール・終了ボタン調査の2節は、既存の
REPORTを上書きせず、報告側の追加本文をそのまま末尾へ取り込んだ。取込後にGit本文との完全一致と
ローカルHEADのREPORT全体がprefixとして残ることを確認した。VM一時ファイルの生ログ／画像は
未転送で、Gitの報告本文を根拠とする。開発側からhost/VMへ再インストール・設定操作はしていない。

親が公開GTK2 fixtureへ `button-*` ケースを追加した。実 `GtkButton::clicked` のhandlerから
直接 `gtk_widget_hide()` を呼び、`delete-event` が一度も発火しないことも検査する。
既存の `6e1710a` bridge（`7aebf1f2…`）に対し、元の14ケースとbuttonの除外条件は通るが、
`button-main`／`button-late-main` はrc7（timerまでmainが返らず、既定quit診断も無し）でRED。
続けて非同期返信後のhideを模した `button-async-*` を追加した。これらは公開GTKだけの
合成回帰で、純正製品の受入とは区別する。保存先は
`/tmp/opencode/dicut-button-close-20261019-parent/{lifecycle-red.log,lifecycle-async-red.log}`。
起動時のprogrammatic hide/showを終了と誤認しない既存 `startup` 回帰も維持する。

検証開始時 `/tmp` の空きが約146MiBだったため、完了済みscratch 6件を削除せず
`/var/tmp/atok-x3-button-close-archive-20261019-01/` へ移し、元pathにsymlinkを保存した。
対象は `installed-dicut-{49rmzm46,42a3vws4,7c7embq8,u7qaguad,cncpo0ea,bz630auh}`。
実行中Dockerのbind mountがどの対象にも該当しないことを移動前に確認した。
archiveは保全用で、新しいrunner scratchとしては使用しない。新規scratchがresolve後も
`/tmp/opencode` 配下でなければならない安全検査は変更していない。

## 2026-10-19 開発側: DicUT「終了」ボタン（直接 hide）の終了認可 — 明示AAP Close SET観測

VM報告（`d46009d`）で、辞書窓下部の製品「終了」ボタンは `delete-event` を出さず、製品自身が
`CAtdicutDlg::OnAAPSaveUIInfo` → `gtk_widget_hide()` を直接呼ぶことを確認した（hideの後に
`SendAAPClose`＝index5 AUX_SETVALUES `[4,0,0xff000000,0]`）。この経路では従来のdelete-event方式の
bridgeが発動せず、DicUTAux/launcher が生存して `installed-gui.lock` を保持し続けた。
親のRED（`tests/probe/test_dicut_close_lifecycle.c`＋`tests/probe/dicut_close_mock.h`、39モード）に
対し、`src/propertyaux/shim.c` の DicUT限定opt-inブリッジを拡張した。既存のdelete-event方式
（タイトルバー×）は独立・単回の認可として維持する。

設計（公開GTK2/GLibと公開IIIMCFのみ、明示opt-in限定。任意のhide終了や時間窓は使わない）:
- `gtk_widget_hide` を interpose。opt-in（`ATOK_DICUT_EXIT_ON_CLOSE=1`＋`ATOK_AUX_TOOL=DicUTAux`）時のみ、
  可視・非transientの `GTK_WINDOW_TOPLEVEL` のhideを「終了候補」として、**実hideの前**に
  destroy watch付きで記録する。hide handlerがwidgetを破棄・finalizeしても、借用pointerは
  destroy signalで無効化され、以降そのpointerへ触れない。
- 終了の認可は、製品自身の **index5（class 5）のAAP Close SET** `[4,0,0xff000000,0]`（ns=0、
  DicUTAux名）が **公開AUX APIで実dispatchされworker応答が成功**したときだけ与える。
  create単独（未forward）・別command・`iv[3]!=0`・string付き・dispatch拒否は認可しない。
  ブリッジ自身が通知を捏造することはない。
- 認可後も、対象toplevelが隠れ・他に可視toplevelが無く・`gtk_main_level()==1`（最外loop）の
  ときだけ、製品自身のpost-main cleanupへ戻すため `gtk_main_quit()` を要求する。widget破棄・
  kill・XDestroyWindow・flock解放・exit status捏造はしない。
- delete-event由来の認可は単回（旧実装と同じ）：拒否されたdeleteの後に来る無関係なprogrammatic
  hideでは終了しない。起動時hide/show、単なるhide、marker先行、入れ子`gtk_main`、
  modal/popup/other-visible、reenter／nested-then-reenter、その後に関連loopが返った場合の
  持ち越しは、既存のloop generation機構で取消す。

検証（すべて隔離Docker。repo/製品/外部IIIMF ro、network none、UID1000、fresh store）:
- 公開GTK2 fixture **39/39 PASS**。`button-*` は `dicut_close_mock.h` のmock worker peer（実private
  Unix socket・実framing）で、製品のindex5 Close SETを公開IIIMCF API経由でforwardする。
  create-only／rejected／wrong-close／wrong-token（iv[3]=1）／with-string（ns=1）／unnotified／
  destroy-in-hide／refuse-then-hide／other-visible-then-hide の負例を含む。mockのackはlifecycle
  scopeの検査であり、真正製品の成功を意味しない。
- shim mock契約: `style_queries`、`test_shim_contract`（通常／badid／dicut-start）、`test_shim_kana`
  4モード = 7/7 PASS。
- 実製品strict受入（**Exitボタン経路**、runnerは `--close-method exit-button`）: 私有Xvfb/openboxで
  実辞書窓の「終了」を実XTestでクリック → 製品/launcherがexit1・非残存・実flock再取得 →
  以降の設定GUI（実WM×）→元client（同一PID/window）／別client入力・handoff復帰 → context破棄
  11.5s後の再作成入力 → worker再起動（新世代socket）後の登録語保持 → **2回目もExitボタン**で
  exit1。製品logはstrict checker通過。`summary.json` は `phase=installed_dicut_pass`、
  `unfulfilled=[]`、`close_method=dicuit_exit_button`（`post_restart_close_method` も同じ）、
  `gui_exit_status=1`／`post_restart_gui_exit_status=1`、`gui_product_lingering_after_close=false`、
  `gui_lock_reacquired_after_dicut=true`、`propertyaux_exit_status=0`、
  `original_client_pid/window_reused=true`、`second_client_pid_reused=true`、
  `original_client_handoff_back=true`、`idle_seconds_after_context_destroy=11.500108969048597`、
  `worker_pid_changed_on_restart=true`、`real_le_list_after_restart_matches=true`、
  `uninstall_completed=true`。窓相対 `exit_button_close_point=[520,577]` をroot(827,874)へ1回
  clickして製品が終了した（2回目も同一）。
  証跡: `/var/tmp/atok-x3-exit-button-dev-02/`（ログ `exit-button-acceptance-dev-02.log`、最終行
  `PASS installed DicUT exit-button close -> settings -> original/second-client input`）。
- タイトルバー経路は `--close-method titlebar`（既定）。同一runner/checkerで
  `/var/tmp/atok-x3-titlebar-dev-01/` も `phase=installed_dicut_pass`、`unfulfilled=[]`、
  `close_method` と `post_restart_close_method` は `wm_titlebar_button`、`gui_exit_status=1`、
  `gui_lock_reacquired_after_dicut=true`、`propertyaux_exit_status=0`、`real_le=true`、
  `uninstall_completed=true`、最終行
  `PASS installed DicUT titlebar close -> settings -> original/second-client input` PASS。
  両runの `private/gui-product-*.log` はいずれも禁止GTK/X痕跡なし。

実装・runner変更（RED fixtureは親所有・無改変。`src/propertyaux/shim.c` のみ実装変更）:
- `src/propertyaux/shim.c`: `gtk_widget_hide` interpose、AAP Close SET認可、hide候補の実hide前記録、
  delete単回消費、destroyed targetの拒否、`lc_resolve_widget_hide` のRTLD_NEXT解決＋
  no-load handle fallback＋明示診断（RTLD_DEFAULTは再帰するため使わない）。
- `tools/probe/run_installed_dicut.py`: `exit-button`（`dicuit_exit_button`）close method、窓相対の
  `exit_button` クリック、post-restartも同経路、`_close_and_confirm` への `clicks` 受渡し、
  `_finalize` の検証close methodを実経路2種（`wm_titlebar_button`／`dicuit_exit_button`）に限定
  （診断専用のlegacy `xdotool_windowclose` はverifyモードでfail-closedに除外）、早期raceする
  `real_le` の全フレーム再評価。未使用の `attempts_key`／`point_key` 引数を削除（`_click_exit_button`
  はattempts/pointを戻り値で返すため後方互換に影響なし）。
- `tests/probe/check_installed_dicut_close.py`: `--close-method {titlebar,exit-button}` と
  `post_restart_close_method` 整合検査。

artifact／hash（開発側凍結source）:
- source `src/propertyaux/shim.c` SHA256
  `ae2d13cd48dcd552ed4a02f5601c4d0b8e580c1efd432252551f1d97149a321e`。
- runner `tools/probe/run_installed_dicut.py` SHA256
  `da1e500face56bc6eba903fe9228b49e293f7d2d60a3a0a330760e3de484cba6`。
- checker `tests/probe/check_installed_dicut_close.py` SHA256
  `cb9f30c69538c2e89de9acdadfba50e8656aa2902a210cbe2cf7ed0ac480c703`。
- bridge `libiiimcf.so.3` SHA256
  `d8faf479555aef9ef8edf762e35ed456b2c6cde284e31ddcf7d42505592be8e2`
  （`/var/tmp/atok-x3-button-close-dev-01/bridge/`、親の独立再ビルドと一致）。
- lifecycle 39/39ログ: `/var/tmp/atok-x3-button-close-dev-01/lifecycle-39-green.log`。
  shim mock契約は同bridgeで7/7。

再現command（隔離Docker。実assetは別途用意する前提）:
- lifecycle:
  `python3 tools/probe/check_dicut_close_lifecycle.py --bridge <bridge>`
- build:
  `IIIMF_SOURCE_DIR=<ext>/source/trunk ATOK_PROPERTYAUX_BUILD_DIR=<out>/bridge sh tools/build_propertyaux.sh`
  （`atok-x3-test:bookworm`）
- 実製品 Exitボタン:
  `ATOK_EXTERNAL_DIR=<ext> python3 tests/probe/check_installed_dicut_close.py --output-dir <空dir> --fixture <fixture> --bridge <bridge> --close-method exit-button`
  （titlebar経路は `--close-method titlebar`。scratch rootは `/tmp/opencode` 配下に限る）

未確認・限界: 実KWin/Wayland・XWaylandの手動確認、実home／既存辞書、host installは未実施。
隔離Xvfb/openboxの成功を実GUI成功とは扱わない。物理tray操作ではなく試験専用addonの公開activate APIで
起動している。worker側のAAP Close SET応答に依存する認可であり、応答失敗時はfail-closedで
従来どおり生存する（exit statusの捏造はしない）。commit／push／host設定変更は行っていない。

### 親の独立最終検証：Exit／タイトルバー×の両strict受入PASS

親はsource `ae2d13cd48dcd552ed4a02f5601c4d0b8e580c1efd432252551f1d97149a321e` を
hashで固定し、bookwormで独立再ビルドした。bridgeは `d8faf479555aef9ef8edf762e35ed456b2c6cde284e31ddcf7d42505592be8e2`
で開発側と一致。source／fixture／mock header／fixture runnerはbuild前後と最終受入後にも一致を
確認した。証跡rootは `/var/tmp/atok-x3-button-close-parent-20261019-01/`。

- `bridge-build.log` と `source-hashes.json`: repo／外部header ro、network none、UID1000、
  `atok-x3-test:bookworm` でbuild成功。成果は同rootの `bridge/`。
- `lifecycle-independent.log`: 公開GTK2＋明示mock transportの回帰 **39/39 PASS**。
  初期のclicked-only試験は、その後、既存の専任解析結果
  `/tmp/opencode/dicut-launch-noshow-20261015-1700/FINDINGS.md` の既知Close SET契約に合わせて
  mock peerと公開APIを経由する試験へ精密化した。peerは実際に受信したSET件数も検査する。
- 親は途中の実装に対し `refuse-then-hide` と `button-destroy-in-hide-main` がrc12となる
  誤終了を独立再現した。前者はdelete拒否後の無関係なhide、後者はhide callbackによる対象破棄を
  誤認する回帰で、単回認可消費・hide前のdestroy監視・NULL/dead target拒否で解消した。
  保存先 `/tmp/opencode/dicut-button-close-20261019-parent/lifecycle-parent-review-intermediate.log`。
  後続の `other-visible-then-hide` も含めた39ケースで最終GREENを確認した。
- runnerのverified-close gateが一時的に診断専用 `xdotool_windowclose` まで許可していた点は、
  親RED `test_verified_close_does_not_accept_the_legacy_destroy_path` で修正した。
  Exitクリックの座標・実XTestコマンド・記録値のbehavior testも親が追加した。
  `runner-legacy-gate-red.log` にREDを保存。最終runnerは実2経路だけを許可する
  `da1e500face56bc6eba903fe9228b49e293f7d2d60a3a0a330760e3de484cba6`。
- `python-unit-final.log`: 全Python単体 **151/151 PASS（17.093s）**。
  `atok-installed-gtk2:resolute`、ro repo/header、tmpfs `/work/build`、synthetic `/etc/passwd`。
  開発側の全unit試行では `test_propertyaux_build` がro build領域への書込みで失敗したが、親は
  従来どおりbuildだけprivate tmpfsにして全件を独立実行した。失敗試行を全件成功とは数えない。
- 最終runnerを使った実製品strictを両方とも独立再実行した（repo／製品ro、network none、
  fresh private store、private Docker Xvfb/openbox、実XTest、公開action API、受動readback）。

| 経路 | 最終証跡 | 元client → 別client | worker明示再起動 | idle |
|---|---|---|---|---|
| 終了ボタン | `/var/tmp/atok-x3-exit-button-parent-20261019-02/` | PID55/window6291459 → PID1118/window8388611 | 115→1865 | 11.500108246982563s |
| タイトルバー× | `/var/tmp/atok-x3-titlebar-parent-20261019-03/` | PID54/window6291459 → PID1130/window8388611 | 115→1877 | 11.500107815023512s |

両方でphase=`installed_dicut_pass`、unfulfilled=`[]`、初回と再起動後のDicUT exit1、
製品／launcher非残存、**実flock再取得**、PropertyAux起動と実WM×（exit0・非残存）、元clientの
PID/window保持・別client入力・元clientへのhandoff復帰、worker exit0、再起動後の登録語読戻し、
uninstall後store保持を確認。Exit側は初回・2回目ともroot座標(827,874)へ1回ずつ実クリックし、
`close_method`／`post_restart_close_method` は `dicuit_exit_button`。タイトルバー側は両方とも
`wm_titlebar_button`。両runの全 `private/gui-product-*.log` はstrict checkerの禁止GTK/X痕跡検査を
通過した。logは親rootの `strict-exit-button-final.log`／`strict-titlebar-final-03.log`。

途中のタイトルバー `/var/tmp/atok-x3-titlebar-parent-20261019-02/` は、isolated install時の
`ERROR: [Errno 28] No space left on device` でGUI起動前に失敗した（`strict-titlebar-final.log`）。
GUI失敗や受入成功とは扱わない。容量確保のため、完了済み3件と当該失敗scratchを、実行中Docker
mountに使用されていないことを確認して `/var/tmp/atok-x3-button-close-archive-20261019-02/` へ
保全し、元pathにsymlinkを残した。対象は `installed-dicut-{dvq41ewp,pzs9f3wj,6_jq_xc_,xfl44a47}`。
新しいタイトルバー `-03` はresolve後も `/tmp/opencode` 配下の新規scratchを使用した。

記述上の訂正: 上の開発側記録のshim mock「7/7」は、列挙したstyle query 1件＋contract 3件＋
kana 4件と数が一致しないため、合計件数の根拠には使わない。個別契約のPASS記録として読む。
また「marker先行」はそれだけでは終了せず、同じ有効loopでqualified hideが揃うまで待つ。
loop復帰後のmarkerが前loopのhideを利用できないことは `button-unnotified-reenter` で検査した。

working-tree監査（`audit-working-tree.log`）は保持中の既存 `docs/.gui-trial.md.swp` だけを
Unapproved file type／Binary/archive／Not UTF8として拒否した。swapと既存の `D AGENTS.md` は保存。
`git diff --check` はPASS。実KWin/Wayland・XWaylandや既存home/辞書は今回も未確認で、host/VM
install・入力設定変更・commit・pushは行っていない。別件Fcitx5 SIGSEGVの解消とも扱わない。

再現（各outputは未作成の空きpathを指定。fixtureはrepo外の利用者指定入力を保持）:
`ATOK_EXTERNAL_DIR=<ext> python3 tests/probe/check_installed_dicut_close.py --output-dir <new-output> --fixture <fixture> --bridge /var/tmp/atok-x3-button-close-parent-20261019-01/bridge --close-method exit-button`
（タイトルバーは `--close-method titlebar`）。実デスクトップでの確認は利用者が手動で行う。

## 2026-10-19 設定カバレッジ監査（隔離native LE）：入力文字種5択の実測

判定区分・権限・スキーマ母集団の全体像は `docs/settings-coverage.md` に記録した。以下は今回の
実測証跡と制約のみ。

- 対象は「入力・変換」section の **入力文字種** 1項目の enum 5択であり、5つの別設定ではない。
- 親が隔離Docker（network none、repo／製品ro、UID1000、fresh per-case store、実NSS passwd
  fixture）で `tests/probe/check_settings_input_types.py` を実測。これは **native LE IPC** 試験で、
  純正GTK2 GUI・Fcitx・実デスクトップは対象外。
- Save後の**実際のworker再起動**前後で一致: ひらがな→`あいう`（pid 7→8）、全角カタカナ→`アイウ`
  （9→10）、半角カタカナ→`ｱｲｳ`（11→12）、全角英数→`ａｉｕ`（13→14）、半角英数→`aiu`（15→16）。
  各generationでprofile Getがtargetと完全一致し、実コミットも一致。
- 全observationの `worker_exit` は0。親は実行後にworker exit検査を追加し、記録済み exit 0 はその
  条件を満たす。最終の独立再実行は後日。
- 判定: 当該1項目の readback／再起動保持と effect は実測。`gui`・Fcitx は `unverified`。純正GUI・
  実デスクトップでの確認は未実施。
- source権限: `tools/package/installed_gui.py` の `FILTERED_ENV` は旧 kana-only／mode-only 変数を
  継承から除去し、書込み可能PropertyAuxで `ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1` を設定する。
  `src/ipc/native_save_policy.c` は Save（index 4）に `0x04200004`/`08`/`09`/`0a`/`0b` を範囲内の
  任意 section/key で許可し、mode-onlyではない。クリア／保守 `0x04200001`/`0x04200002`/`0x0420000c`
  はsource拒否。**全機能対応とは扱わない**。
- schema（repo外 `/tmp/opencode/settings-audit-20261019-01/schema.json`、generator
  `normalize-schema-v1`、source_sha256 `a5495263…`）: 207 named + 31 excluded、scalar enum
  codec 82行、一意候補77（入力・変換74／ＡＴＯＫパレット2／辞書引き1）、wire alias 5。未知codec・
  blob・aliasは明示し、未試行のみを理由に非対応としない。製品ラベル一覧はrepoへ複写しない。
- 証跡: `/tmp/opencode/settings-audit-20261019-01/input-types-parent-01/summary.json`。
- 横断matrix runnerは実装中で、残設定は未完了。実測に応じ本節と `docs/settings-coverage.md` を追記する。
- 利用者報告のDicUT再表示動作は全lifecycleの検証とは扱わない。生産gate不変、host install／設定変更／
  commit／pushなし。永続化失敗が未観測のため逆アセンブルは開始していない。

## 2026-10-19 設定カバレッジ監査（続報）: matrix 77/77 initial persistence と句読点モードの実測保存失敗

前節の「永続化失敗が未観測」は本節で更新する。`句読点モード` で実測の保存失敗が確定した。
区分・母集団・再現commandの全体は `docs/settings-coverage.md` を参照。

- 横断matrix initial（親、private Docker `atok-x3-test:bookworm`、network none、repo／製品ro、
  UID1000、新規の明示scratch tmpfs、前回storeなし）: 207行中 probeable 77、**77/77 persistence
  passed**（入力・変換 74／ＡＴＯＫパレット 2／辞書引き 1）、skipped 130、effect／gui は全件
  `unverified`。77本のraw logすべてが STOP と `disconnect` result 0 を記録。
- ただしrunnerのcode reviewで独立RED（既定scratch storeの再実行間での再利用、非zero worker exitの
  無視、設定可能なoutput rootによるescape）を検出し、別coderが修正中。initial結果は **fixed runner
  での pid／status 証跡つき最終再実行が未了**。証跡
  `/tmp/opencode/settings-audit-20261019-01/matrix-parent-initial-01/{MATRIX.md,matrix.json,summary.json,raw/}`。
- 句読点モード失敗（codec 3、id `g_InputCnvProfItem:5`、min 0 max 15、enumなし。scalar enum候補では
  ないためmatrixでは未probe）:
  - 直接native LE `check_settings_input_types.py --punctuation`: `punctuation-direct-parent-03` で
    `1111` は control PASS（pre/post Finish readback一致・実commit `あ。`・pid 7→8・exit0）。
    `0111`／`1011`／`1101`／`1110`／`0000` は **pre-Finish readbackの時点で既に `1111`**、post-Finishも
    `1111`（pid 9〜13、各 exit0）で **fail**。
  - 実純正 installed GTK2＋実Fcitx（`gui-punctuation-parent-01`、phase `installed_gtk2_pass`）でも同じ:
    idx60 Get `1111` → idx177 Save04 が `0111` を送信 → idx178 実LE ACK `6,0,0x04300004,30,1,0` →
    idx181 DONE0 → idx277 `MainFinish` `0x0420000a` 通過 → idx295 新nativeGUI session3 →
    idx345 Get は再び `1111`。**純正GUIは変更値を送って受理されるが、読み戻すと戻る**。
  - 失敗は Save 直後の readback で発生しており、StyleFinish／Fcitx／GUI bulk／worker再起動だけに
    起因する問題ではない。失敗行の実 effect（Western-period commit `あ．`）は未達で、readback失敗
    以外の effect 結果は主張しない。証跡
    `/tmp/opencode/settings-audit-20261019-01/{punctuation-direct-parent-01,punctuation-direct-parent-02,punctuation-direct-parent-03,gui-punctuation-parent-01}`。
- 純正GUIの標準acceptanceは成功（mode `Ｒ漢`→`カナ漢`、GUI/engine readback一致、通常アプリの実commit
  `地`、gui exit1／worker exit0、uninstall後private store保持）。generic punctuationがfailしたため
  **mode-only checkerでは不十分**。この設定readbackのGUI closeは診断用 `xdotool windowclose` で、
  **proper WM titlebar lifecycle は本試験では未検証**。
- 新しい source test の追加assertは実際の修正まで RED。
- disassemblerは source-denied の clear-maintenance 3 command（`0x04200001`/`0x04200002`/`0x0420000c`）
  のみを解析中で、binary agentは最大1。返り次第、親が focused な punctuation Save/Get 解析を開始する。
- 母集団現在地: 77候補 initial persistence success、明示的なbitmask失敗1件、残り named 129件は未probe
  （130 skippedのうち1件が既知の失敗）、加えてexcluded 31 special rows。alias／static tableは GUI
  universe の全体ではなく、sectionlessのdictionary set／keymap／romaは別扱い。
- 生産gateは不変。host install／設定変更／commit／pushは行っていない。

## 2026-10-19 設定カバレッジ監査（訂正）: 句読点モードは保存成功・Get/再表示のみ失敗

前節（続報）の「`句読点モード` で実測の保存失敗」という表現を訂正する。前節の `-01`/`-02`/`-03` は
Get assertion で停止し、不一致時の**実際の入力を観測していなかった**ため effect を結論できず、
不完全な intermediate である。それらは履歴として保持する。分量の全体と最新の区分は
`docs/settings-coverage.md` を参照。

- 権威証跡 `/tmp/opencode/settings-audit-20261019-01/punctuation-direct-parent-05/summary.json` は
  Save 後に**実際の入力**を観測して検証した。6値 `1111`/`0111`/`1011`/`1101`/`1110`/`0000` を各2つの
  異なるworker pid（7〜18）で、実worker再起動の前後とも検証し、全 observation は exit0。
- 実際の入力（input `a.,/[]`）の commit は各値で期待どおり完全一致し、再起動後も一致: `1111`→
  `あ。、・「」`、`0111`→`あ．、・「」`、`1011`→`あ。，・「」`、`1101`→`あ。、／「」`、`1110`→
  `あ。、・［］`、`0000`→`あ．，／［］`。**全6件 effect passed ＝ 保存は適用され永続する**。
- 一方 **GET は全値で `1111` を返す**（pre-Finish／post-Finish／再起動のすべて）。壊れているのは
  **readback／再表示のみ**で、保存失敗ではない。`-04` は `a.` のみでperiodを、`-05` は5記号で4 flagを
  検証した。
- matrix classifier の `persistence: failed` は **検証契約（Get readback）の失敗**を意味し、実保存の
  失敗を証明しない。`failed_phase` と独立した実入力の証拠を併せて判断する。
- 純正GUI（`gui-punctuation-parent-01`）でも同じGet不具合: GUIが `0111` を送信（idx177 Save04）→実LE
  ACK（idx178 `6,0,0x04300004,30,1,0`）→DONE0（idx181）→`MainFinish` `0x0420000a` 通過（idx277）→
  新nativeGUI session3（idx295）のreadbackは `1111`（idx345）。
- runner coder は安全な最終版を完成。delegated matrix は
  `/tmp/opencode/settings-audit-20261019-01/matrix-run-01/run/` に **75 probed pass / 132 skipped**
  （ＡＴＯＫパレット2は保存方針維持のためdeferred）、各caseは実際の2 generationで異なるpid・exit0。
  delegatedではrunner 11件＋pure 13件のテストもpass。ただしこれは **delegated（agent実行）であり親の
  独立再実行ではない**。親の full independent rerun は未了。親initial controlled runは77 pass
  （ＡＴＯＫパレット2を含むが**storageのみ**）。
- disassemblerの maintenance 解析は wrapup を依頼済み。新しい fresh context が **LE／`GetProfiles2` の
  bitmask読み取りのみ**を対象にする。focusedなGet解析の結果を待って最終 handoff を更新する。
- 生産gateは不変。host install／設定変更／commit／pushは行っていない。

## 2026-10-19 スペース設定の追試（隔離native）とVM報告の照合

codec 3 readback欠陥は `スペースキー全角入力` でも同様に確認した。区分・母集団の全体は
`docs/settings-coverage.md` を参照。

- 親が隔離Docker（network none、repo／製品ro、UID1000、fresh per-case store）で
  `tests/probe/check_settings_input_types.py --space` を独立実行。証跡
  `/tmp/opencode/settings-audit-20261019-01/space-direct-parent-01/summary.json`。
- target `11111`（control）は readback一致・効果あり（commit `　` U+3000、forward `10,10,0`）。target
  `00000`（all-half）は **GETが常に `11111`**（pre-Finish／post-Finish／再起動）で readback failed。
  一方で実効果は保持: COMMITなし・実FORWARD `(32,32,0)`＋Enter FORWARD `(10,10,0)` が両generation
  （pid 7→8／9→10、全exit0）・再起動後も一致。すなわち保存/効果は LE boundary で成立し、**壊れて
  いるのは GET（readback/再表示）**。ただし観測したASCII出力は engine FORWARD であり、実際のGUI
  アプリのテキストreadbackではない。
- 入力文字種の positive rerun `input-types-parent-02`（同じevidence root）: 5 choicesすべて
  `readback`／`effect` passed across restart（pids 7〜16、exit0）。
- VM報告（`origin/report/vm-feedback-20261018` `d46009d`→`be3876f`、親が fetch し independent に読了。
  merge／cherry-pickなし）: VM HEAD `a182f3f`。利用者は辞書終了修正は動作と報告。「スペースキーで
  入力する空白文字」を「常に半角」にしてOK後、再表示で元に戻ると報告。稼働worker PID12805／当初
  PropertyAux PID16367の環境に `ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1`。installed launcherを
  `ATOK_IPC_DIAG=1 … --socket /run/user/1000/atokx3/aux.sock --owner-pid 12338 --tool propertyaux` で
  起動し、Save `0x04200004`、`0x04200008`／`0x04200009`、`0x0420000b`、Finish `0x0420000a` のreplyと
  DONE code=0を受信。ただし生payloadがなく送信key/valueの保存／読戻し一致の証拠はない。VM生ログ
  `/tmp/opencode/propertyaux-space-diag-20261019-01.log` は転送されず、REPORT本文のみ。位置づけは
  隔離native結果と整合する方向だがVM実機では未検証で、実デスクトップで修正されたとは扱わない。
- runner coderの安全修正で新たに2件のRED（graceful STOP要求時のエラーを wait 0 で握り潰す、read
  replyのsection/key未検査）が検出され、coderが自ファイルで修正中。テスト総数は runner 13件＋pure
  13件で、修正まで2件RED。
- disassemblerは fresh session（`ses_ead2a97bbffez8U3tw436CHq9e`）を起動し、**LE／`GetProfiles2` の
  bitmask読み取りのみ**を対象にする。maintenance解析は partial で paused・未enabled
  （`/tmp/opencode/settings-maintenance-analysis-20261019-01/FINDINGS-partial.md`）。
- 親は coder修正と（可能なら）binary getter修正の後に full suite／matrix を再実行する。早期に
  「全完了」とは扱わない。生産gateは不変で、host install／設定変更／commit／pushは行っていない。

## 2026-10-19 設定監査の最終検証と証跡保全インシデント（透明記録）

- 親は Docker `atok-installed-gtk2:resolute`（readonly repo／headers、synthetic passwd、tmpfs
  work/build）で **全Python unit 177/177 PASS（16.350s）** を独立実行した。runner 13件＋pure 13件
  ＝**26件**で、以前のRED 2件も修正済み（24ではない）。
- 親の final real matrix: `/tmp/opencode/settings-audit-20261019-01/matrix-parent-final-02/`、207 rows、
  **75 passed / 132 skipped**。json assertで75件それぞれ **2つの異なるworker pid（計150 generation）**、
  全generation `stop_status=0`・`stop_forced=false`・`stop_error=null`、`effect`／`gui` unverifiedを確認。
- 最初の final 試行 `matrix-parent-final-01/` は **全75件が phase=start で失敗**（scratch pathが長くUnix
  socket path長を超過、`socket_ready=false`・`spawn_exit=2`）。**設定項目の失敗ではなく**、failed
  evidenceとして保全した。短い `--scratch /tmp/opencode/s` で final-02 は全75成功。
- 注意: matrix CLIの exit0 は「収集処理が走った」ことのみを意味する（final-01 も exit0）。**rows を
  検査しないと全passと誤認する**。
- 集計: primaryは **207／75／132**。132 skipped のうち2件（`句読点モード`、`スペースキー全角入力`）は
  別途GET不具合として実測済み（effectは機能）。以前の「129件未probe」は誤りとして使わない。
- source hash: `tools/probe/run_settings_matrix.py` `601582e4…`、
  `tools/probe/settings_matrix.py` `fd9aa2de…`、`tests/probe/check_settings_input_types.py` `46d64586…`。
- **証跡保全インシデント（透明記録）**: runner coderが新しいrun作成前に既存確認なしで実
  `rm -rf /tmp/opencode/settings-audit-20261019-01/matrix-run-02` を実行したと admitted。同pathの以前の
  失敗／初期証跡が削除されたかは**確定できない**（当該1pathで不明）。`matrix-run-01` は未削除、親の
  initial／final証跡は無傷。親は利用者へ通知・謝罪し、以降の削除／cleanupを全面禁止、以後の親rerunは
  fresh新pathで上書きなし。**「証跡損失なし」とは断定しない。** 本件はproduction外で、host設定／
  product変更はない。
- GUI警告: 現行では GUIのOK（bulk-save）が、Getの誤ったdefault値で正しいbit値を上書きしうる。修正
  までは readback確認後に **Cancel** を使う。これは実際のVM破損の証明ではない（リスクの注意）。
- focused bitmask disassembler（`ses_ead2a97bbffez8U3tw436CHq9e`）は実行中で、**production getter fixは
  まだない**。maintenance解析は partial・paused・未enabled。HANDOFFは Get解析結果待ちで未更新。
- 生産gateは不変。host install／設定変更／commit／pushは行っていない。

## 2026-10-19 設定監査の第2欠陥: 既存input contextへの伝播不具合（重要訂正）

利用者指摘（attribute、非難ではない）: Save直後の既存入力が変わらず、再起動で反映する。親は、以前の
テストが **Save後に新規作成した input context** でのみ effect を観測していたことを認めた。したがって
旧来の「effect works」は **new-IC限定** であり、既存contextは別軸として扱う。軸の全体は
`docs/settings-coverage.md`（2.1／5.7）を参照。

- 追加 `--existing-context` は native input sid3 を Save04＋Finish0a より前に CREATE／FOCUS する。
  - `space-existing-parent-01/`（target `00000`）: generation 0 の**既存input sid3は COMMIT `　`（U+3000）
    のまま FAIL**。generation 1 の**実worker再起動後の新input sid3は FORWARD `(32,32,0)` で PASS**。
    control `11111` は両generation PASS。全 exit0。
  - `space-refocus-parent-01/`（`--refocus-after-save`、公開FOCUS 0→1・同じid・DESTROYなし）: 同じく
    **既存contextでFAIL**し、focus cycleでは直らない。
  - `input-types-existing-parent-01/`: 5 choicesとも readbackは常に正しく再起動保持も成立するが、
    generation 0 の既存contextでは**非default 4件（全角カタカナ／半角カタカナ／全角英数／半角英数）が
    依然 `あいう` をcommitして FAIL**。generation 1（再起動後）は期待どおり PASS。ひらがなcontrolは
    両generation PASS。
- 結論: codec 3 Get とは**別の、より一般的な LIVE propagation 欠陥**。stored／new-ICは動作し、
  existing-ICはstale。旧来の「保存は効いているが読戻しだけ」は**全体として不正確**。再現に必要なのは
  **Save後の既存context refresh**で、worker再起動は**アーキテクチャ要件ではない**（新規input context
  で足りる）。ただし検証済みの手動IM toggle手順はまだなく、VMワークアラウンドと断定しない。
- 追加RED probe `tests/probe/check_settings_gui_readback.py` を実GUI証跡
  `gui-punctuation-parent-01/worker-frames.json` に対して Docker（network none、repo／製品ro）で実行:
  `--section 入力・変換 --key 句読点モード --expected 0111` は
  **FAIL（`expected='0111', observed='1111'`）**。Save ACK・Finish ACK・新context Getをmode-only
  checkerとは別に検査する。**source／製品fixはまだない**。
- source-only coder研究 `ses_ead211a34ffeA14OWTbGkctNDw` は Finish callback／BasicAux mode-only sync／
  公開API を追跡したが**実装変更なし**。focused binary GET agent（最大1 disassembler）は**GETのみ**を
  解析中。live propagation issueには**次の fresh binary task が必要になる可能性**がある。
- 軸の分離: storage／GET・再表示／new-IC effect／existing-IC effect／worker restart／real desktop を別軸で
  扱う。matrixの75 persistenceは **new role＋worker restart のGet** のみで、**live 75 effectやGUIを
  意味しない**。
- テスト: 親の **全Python unit 177/177 PASS** が baseline。最新の追加は probe-only で **unit数は不変**。
  新しいRED probeは**期待どおりFAIL**する。全 prior intermediate は保全。
- 生産gateは不変。host install／設定変更／commit／pushは行っていない。HANDOFFはGet解析結果待ちで未更新。

## 2026-10-19 設定監査: 両バイナリ解析完了（原因特定）と範囲限定の訂正

両タスク完了。GETは `/tmp/opencode/settings-bitmask-readback-analysis-20261019-01/FINDINGS.md`、既存
contextは `/tmp/opencode/settings-existing-context-analysis-20261019-01/FINDINGS.md`。区分は
`docs/settings-coverage.md`（5.9）を参照。

- GET原因: `0x04200003 GRP_GetProperty` は codec-3 を per-context `ATOKOPENPARM`
  （`CAtokSessionMng+0x128`）から描画する。imageは `memset(-1)`（全0xFF）で、native-worker経路では
  profile storeからseedされず、bit formatterが0xFFを全 `1`（`1111`/`11111`）として返す。0xFFで
  formatterが失敗しないため、正しいINI fallback（`GetProfiles2`）に到達しない。scalar/enum系はbyte
  をrange-checkするため0xFFで失敗しINI fallbackで正しい値を返す — これがmode-only checkerが通る理由。
  store（`atokx3.aen`）は正しく、engine effect経路はstoreを直接読み書きするため effect／再起動保持はOK。
- **範囲限定の訂正**: 以前の静的所見「`session+0x128` へは決して書かれない／常にunseeded」は
  **範囲が広すぎた**。live解析が `CAtokSessionMng::GetSessionStatus`→engine `ATOKgetAllState` による
  `+0x128` への seed を確認した。呼び出し元は `OpenPropertyDlg`（LE keybind `KRS_PLTCUSTOMIZE` 経由）
  のみで、**native-worker GUI経路ではこれが省略されている**。つまり **native workerのGUI Getが
  unseeded** なのであって、**製品全域のバグ／global no-writes ではない**。
- 既存context原因: `GRP_FinishSaveProperty`（`0x0420000a`）の全効果は**要求したsessionのみ**に適用
  される（engine in-place reload `ChangeSessionStatus`→`ATOKchangeAllState`）。他contextへの
  session-list loopはない。通知 `0x8F100003 [4,0,cmd,0]`／`0x8F100001 [4,1,cmd,0]+key text` は desktop
  BasicAux owner宛のみで、focus消費は keybind/romanのみ更新 → 公開FOCUS 0→1で直らない。`if_ResetSC`は
  LE no-op。新規SCはprofileを読むため正しく、既存SCは誤り。候補機構は既存idle SCへの canonical Main
  Finish 内部fan-out（exact ACK、ID保持、COMMIT/FORWARDなし、idle barrier）— **runtime証跡はまだない**。
- GET候補: option A（`0x04200003` replyを whitelist済み codec-3 pairについて live `atokx3.aen` の
  検証済み bit string で overlay。`dicset_profile` と同型）／option B（`GetProfileFromContext` を
  whitelist keyで0にしINI fallbackを強制）。**どちらも未実装**。canonical init（`ATOKgetAllState`）は
  public API ではない。
- 追加証跡: `input-types-existing-parent-02`（Finish token 37＝非zeroでecho検査、Finish中の
  COMMIT/FORWARDなしをassert。5 Get pass、control pass、非default 4件の gen0 で `あいう` FAIL、gen1
  restartで pass、全 exit0、Finish text空）。`space-existing-parent-02`（input CREATE+FOCUSを **GUI role
  createより前**に行う stronger order。同じ `00000` 旧ctx FAIL、restart PASS）。
- 実装担当coder session `ses_eaca441beffe1ZEcy4iqBO74Hb` は **live source worker/hostのみ**で進行中
  （**GET fixは無し**）。親はREDテストを用意済み。**新コードはまだ検証されておらず、fixedと主張しない**。
- 過剰主張の回避: codec-3の影響はschema上20件のmask handlerに及ぶ**静的推定**だが、**実測で確認した
  Get失敗は2件**。20件すべてを検証済み・GUI/effect検証済みとは扱わない。LD_PRELOAD interposition
  wrapper flowのabortは**製品passではない**（interposition abortをproduct passと扱わない）。
- 全 prior record／intermediate は保全。利用者へ原因と次検証を伝達済み。生産gateは不変で、host
  install／設定変更／commit／pushは行っていない。HANDOFFは実装検証待ちで未更新。

## 2026-10-19 既存context refresh 実装と CLI独立検証（GETは未修正）

- 実装: `src/worker/main.c` sha256 `ec6ade66f4f8de9a76b37df09be66ae446e3e379cc4bf972e307191dcb488a5e`
  （約+75行、**未commit**）。GUI Finishのexact ACK後に内部canonical Main Finishを通常roleへfan-outする。
  同一id・SC再作成なし・host focusなし・新wireなし。全ACK検証、想定外出力は抑止しpoisonでKEY/LOOKUPを
  block、全sessionのidle barrier維持。**GET bugは未修正**。
- 親は Docker `atok-x3-test:bookworm`（readonly repo＋IIIMF、外部fresh）で独立再ビルド:
  `/tmp/opencode/settings-live-refresh-parent-20261019-01/build/atok-worker`（既存 `build/` は非上書き）。
- 独立CLI証跡 `/tmp/opencode/settings-live-refresh-parent-20261019-01/`:
  - `types-multi-busy-01`（`--existing-context --second-existing-context --busy-finish-check`）: 5 input
    types すべて **readback＋effect passed**（sid3既focus／sid4初期unfocus）、gen0同SC・gen1 restart。
    busy FinishはE_STATE・preedit不変・出力なし。real Finishは非zero token 37でCOMMIT/FORWARDなし。
  - `space-multi-busy-01`: `11111`／`00000` とも **両ordinary SC・両generationで effect passed**。
    `00000` の同SCは旧 `COMMIT U+3000` ではなく **FORWARD `(32,32,0)`** に是正。**ただし `00000` の
    readbackは依然 `11111`（GET bug）で、本probeは exit1 が期待値。full PASSとは称さない。**
  - baseline RED `/tmp/opencode/settings-audit-20261019-01/input-types-multi-busy-parent-red-01/`（保全）:
    非default 4件のgen0で**両input SCが旧 `あいう` FAIL**、restartは全pass、busy barrier pass。
- 親の独立full unit: patch後 **177/177 PASS（16.391s）**（`atok-installed-gtk2:resolute`、readonly repo／
  headers、tmpfs build）。
- 制約: **純正GUI／Fcitx／VM／Wayland未検証**。host install／設定変更／commit／pushなし。sourceは未commit、
  既存 `build/worker` は旧のまま、**明示installed payloadは利用者承認まで旧**。
- 残存poisonは後続の明示Saveを許すが **KEY/LOOKUPはblockのまま** — これは**制限であり full recovery
  ではない**。
- 他coderの「IPC passes」主張は**親独立検証とは区別**する（未検証）。
- 利用者への注意継続: GETが壊れているため、readback確認で誤った既定値をそのまま bulk resave しない
  （確認後は `Cancel`）。
- 全 prior record／intermediate は保全。HANDOFFはGET未修正のため未更新。

## 2026-10-19 設定readback（Get overlay）修正と final 回帰検証【最新】

利用者要請（「readbackを直せ」）を受け、production coderが `src/ipc/dicset_profile.c/.h` と worker の
GET overlay、および既存context fan-out（5.10からの live fan-out は維持）を実装した。親が独立に
source review＋Docker build＋CLI／純正GUI検証を行った。**他codec-3 maskとreal VM／Waylandは未検証**。

### 実装（未commit）
- `src/ipc/dicset_profile.c` sha256 `cf5ce9fb89e8cc0f2a69313450e38e23478165209f1335628094ffc2eee3790c`
- `src/ipc/dicset_profile.h` sha256 `fc628bfb2fdbef514b40bee74e1e196f2a7926cf7744a9c17100277a21842559`
- `src/worker/main.c` sha256 `a6934ae2dbe0f122bdfc2b67fda95776ed049e978a5ad5b0709b9c3567bcc7b6`
- スコープは**厳密に2 mask**: `入力・変換/句読点モード`（width 4）、`入力・変換/スペースキー全角入力`
  （width 5）。`シフトスペースキー全角入力` や他の ~20 codec-3 は**対象外**。live fan-out は維持。
- 方式: liveでpinしたprofileを既存のstrict検証（strict UID／mode／no-follow／race／size）で読み、
  2-slot owner cleanup、GET replyを全key／token／countsで厳密correlate。未知scalarはraw透過、
  duplicateはinvalidでfail-closed。**Save cacheなし・store書込みなし・製品patchなし・新wire typeなし**。
- 失敗時: 対象keyがvalid profileに無ければ **LE値を保持**（missing→passthrough）。不正bit値（`1112`）や
  profile unsafeは **E_ENGINE**。`.aen` 不在の既知Getも **E_ENGINE**。
- 新API/unit helper: `dicset_profile_bitmask_value`。

### 親の独立build／test
- Docker（readonly repo／network none／synthetic passwd／UID1000）で fresh
  `/tmp/opencode/settings-readback-parent-20261019-01/build/atok-worker`
  sha256 `6745903377e25a979d89886cc07bebb9613d5b4d3aa799e53d47986904cac3a9`。
- 親独立 full Python **182/182 PASS（16.612s）**。新 pure bitmask unit 5 methods。
- readonly C scope `test_readonly_fop.sh`（**新 `test_bitmask_worker.c` を含む**）PASS: synthetic 106-key
  GUI bulkで2 target置換、6 wrong-reply neg、normal role分離、0644 unsafe profile、invalid `1112`、
  new file `1011` で cacheなし、missing target passthrough。

### 親の REAL CLI 証跡（fresh）
- `space-multi-bulk-01`（`--space --bulk-readback --existing-context --second-existing-context --busy-finish-check`）:
  2値とも **Get＋effect PASS**。
- `punc-multi-bulk-01`（`--punctuation` 同flags）: 6値とも **Get＋effect PASS**。
- 各case: 2 distinct workers・全exit0・両 ordinary SC（sid3既focus／sid4初期unfocus）で**ID保持**、
  gen0で **restartなしにSaveを反映**。post-Finish single Get／editing bulk／new GUI 5 bulk／restart Get
  すべてtarget。busy FinishはE_STATEでpreedit不変、normal Finishはtoken 37でCOMMIT/FORWARDなし。

### final regression matrix
- `/tmp/opencode/settings-readback-parent-20261019-01/matrix-after-readback-01/`（current NEW worker `67459033…`）:
  207 inventory、**75 scalar cases すべて persistence PASS／132 skipped**。各2 distinct pids（計150 clean
  generations）、`stop_status=0`／`stop_forced=false`／`stop_error=null`。effect／gui は matrix では unverified。
- JSON assertで各case 2 distinct pids・total 150 clean generations・stop_status 0／no forced／no stop error
  を検証。direct mask summary 8 cases（space 2＋punc 6）すべて Get/effect PASS、2 distinct pids、全exit0、
  両 ordinary SC effect matches、busy Finish rejected＋Finish text []（8 cases／16 processes）。

### 純正installed GTK2 GUI acceptance（新worker）
- output `/var/tmp/atok-settings-readback-gui-parent-20261019-01/`、phase `installed_gtk2_pass`、
  worker exit0／GUI exit1、mode readback `Ｒ漢`→`カナ漢`、通常commit `地`、installed launcher／private
  fresh／no host display／no host home／network none／product ro。
- 実行（記録）: `ATOK_EXTERNAL_DIR='/home/khiyowa/ATOK for Linux X3/investigation' python3
  tests/probe/check_installed_gtk2.py --output-dir /var/tmp/atok-settings-readback-gui-parent-20261019-01
  --worker /tmp/opencode/settings-readback-parent-20261019-01/build/atok-worker --bridge
  /var/tmp/atok-x3-button-close-parent-20261019-01/bridge --ui-clicks '427,142;570,134' --ui-ok 472,507`。
- 専用RED checker `check_settings_gui_readback.py` を**新worker-frames.json**に対しDocker実行:
  `--section 入力・変換 --key 句読点モード --expected 0111` は **PASS**（baseline `1111`→genuine Save
  `0111`→MainFinish ACK→新GUI sid3 Get `0111`、sid2→3）。旧 `gui-punctuation-parent-01` の FAIL
  （`1111`）は履歴として保全。mode-only generic GUI checkerは**唯一の証明ではない**（専用checkerの
  実Get結果が punc の証明。pixel／widget検査ではない）。

### テスト意味論の訂正（以前のRED記録は保全）
- 以前のprobeに親が誤って「pre-Finish Get == 未来のtarget」assertを入れていた。`.aen` がflushされるのは
  Main Finish `0x0420000a` のみで Save04 ではない。親は assertを**より強いfile baseline契約**に置換:
  `stored_bitmask()` は fresh private `users/*/atokx3.aen` の**既知keyのみ**を読み、
  `baseline_store/baseline_Get`・`pre_finish_store/pre_finish_Get` を記録し、Finish前は file不変かつ
  Get==現file、Finish後は file/Get==target をassert。両fresh probeで baseline `11010` 等が pre-Finish と
  一致、target が post で一致することを独立確認。**捏造したlast-Save cacheではない**。古い「preFinishが
  新targetでなければならない」期待は誤りだったと透明に訂正（**古いREDが全てbugだったとは主張しない**）。

### 正直な限界／未完了
- `space` の純正GUI edit/reopen は**個別には未検証**（CLI 2 patternのみ）。
- 実VM／Wayland／KWin／XWayland の手動確認はなし。
- runnerは未だ診断用 `xdotool windowclose` を使用 — **proper WM titlebar lifecycle は本acceptanceの
  主張ではない**。
- 純正GUIの bulk Get は他の codec-3 mask でも依然誤るため、**UIの bulk OK は未修正 mask を上書きしうる**
  （既知2件は修正済み、**他のmaskには警告継続**）。
- 純正GUI句読点の**実入力記号は個別には未計測**（CLI pattern入力のみ）。通常GUI入力 `地` は安全性の統合確認。
- 他coderの「IPC passes」主張は**親独立検証とは区別**する。

### 変更境界
- 新fixは**未rollout**（fresh private Docker installのみ）。repo／`build/`／workerは**旧のまま**、利用者の
  VM installedも旧のまま。host install／入力config／製品原本変更／commit／pushなし。sourceは未commit。
  `git diff --check` clean。
- 全 prior record／intermediate／旧RED（`gui-punctuation-parent-01`、`input-types-multi-busy-parent-red-01` 等）
  は保全。production gateは不変。

## 2026-10-19 電子辞典・同音語用例の別窓表示の検討開始

- 利用者より設定修正後に「動くようになった」との報告。HEADは `b7fe83e`。
  エージェントが実デスクトップで再検証したという意味ではない。
- 新たな要請は、純正設定GUIで「乗換案内 駅名電子辞典」「単漢字情報」を追加し、未確定の
  「つ」→「津」で両辞典の応答を調べ、HTMLを表示できる別窓を設計すること。
  現行用例処理の撤去、アドオンの実装変更、ホスト設定変更はまだ行わない。
- 製品同梱ヘルプをCP932で読んだ。`pr_douongo_drmouse.html` の自動表示条件は「反転カーソル」を
  合わせてしばらく待つことで、pointer hoverだけを指していない。表示設定は「する」と「する（自動）」が
  別で、Endは表示だけでなくページ送り・同音語との切り替えにも使われる。正確な1秒はヘルプから未確定。
- 現行 `atok_adapter.c` の `0x88100003` は同音語用例で、未知AUXを電子辞典HTMLとして出力する処理はない。
  `engine.cpp` は意味・用例を `CandidateWord::setComment()` へ流している。
- Docker内Fcitx 5.1.19-1の公開headerとupstream tag 5.1.19を確認。
  `CandidateWord` にhover callback、ClassicUIの公開addon APIに候補行の位置取得口はない。
  ClassicUIのhoverは内部の反転表示であり、`InputContext::cursorRect()` はアプリの入力位置である。
  Waylandのinput-method popup／overlay surfaceと、別processの通常Qt窓を同一視しない。
- 設計案は `docs/electronic-dictionary-popup-design.md`。選択中候補の静止判定、HTML描画、
  候補窓への追従を分離し、取得データの検証・世代管理・focus保持・資源読込み制限を受入条件にする。
  heartbeat snapshotごとの `candidateGeneration_` 更新を、そのまま静止判定に使わない。
- Qtは採用候補。既存 `atok-installed-gtk2:resolute` 内の `pkg-config` ではQt6Widgets／Qt6WebEngineWidgetsが
  未登録だった。Qt UIのビルド・実描画はまだ未検証で、追加依存の導入もしていない。
- ここまではAPI・ヘルプ・sourceの調査であり、指定2辞典の実応答取得成功を主張する記録ではない。
  実製品の隔離調査は別途記録する。製品由来のHTML・バイナリ・辞書はgitへ収録しない。

### 電子辞典の隔離実測：駅名本文1件のみ、単漢字情報は未取得

- coder証跡 `/var/tmp/atok-edict-tsu-investigation-20261019-01/deliverable-partial-01/`。
  `result.json`、GUI追加・チェック画面、入力画面、raw AUX、UTF-16LE payload、入力フレームを管理外に保存。
  初回fresh private storeに純正GUIで両辞典を追加し、そのコピーで入力試験を実施。
  network none／製品ro／host display・実home不使用。実ホームの設定変更は行っていない。
- 親は `genuine-gui-both-enabled.png` で日本語辞典の駅名・単漢字両方のチェックを確認。
  英語辞典側にも駅名辞典のチェックがある。これを「両本文取得」の根拠とはしない。
- raw traceの `0x8c100003` は8整数／5文字列で、`j_ekimei.drt`・`atokki.drt` のpathを含む。
  続く `0x8c100004` は7整数／4文字列で、文字列0が「津」、文字列3が駅名本文321 UTF-16単位。
- 親がDocker内で生callbackの文字列3をUTF-16BEとして復号し、保存済みUTF-16LE payloadと完全一致を確認。
  642 bytes、SHA256 `bfdd0fd48018c4cc8c55bb148cff494d772d0e725381dc023f015974629e27c9`。
  津の読み・ローマ字・住所・鉄道会社・路線参照・外部地図リンクを含む。地図URLにはアクセスしていない。
- 本文は汎用HTMLだけではない。`EXT01`／`EXT02`／`I1`／`I2`／`URL` と `A` を含むATOKの書式。
  外部地図のURLと、路線名をhrefにした辞典内リンクを区別する必要がある。
  設計案に「ATOK書式→検証済み表示用構造→限定HTML等」の変換層を追加した。
- 入力は `tsu`→Space→1.5秒待機→End。自動表示とEndによる表示を分離した計測ではなく、
  「1秒の自動表示を実証」とはしない。親も `worker-frames-at-end.json` にtype102 COMMITがないことを確認。
- 単漢字情報の本文は未取得。別の検索ランタイムでは設定GUIの辞典一覧が空に見え、電子辞典callbackも
  出なかった。原因未確定であり、未対応や非ヒットの証明ではない。
- 親のRED checker `/tmp/opencode/check_edict_tsu_contract.py` は両辞典の実本文を要求し、
  このpartial証跡へのDocker再実行でも `AssertionError: 単漢字情報`。全体の受入は未達。
  辞典切り替え要求に対象を限定した解析をdisassemblerへ委譲した。親・coderは逆アセンブルを行わない。
- production source、既存用例処理、ホスト設定は変更なし。設計文書と本REPORT追記のみ。

### 電子辞典追試の前提確認：再表示試験用コピーでの空値保存

- 準備資料 `/var/tmp/atok-edict-followup-prep-20261019-01/PREP.md`。coderは新たなGUI検索・binary解析をせず、
  実行元とコピー先、既存helperの履歴・trace worker再ビルド手順を整理した。
- 親もDocker内のreadonly mountで、GUI保存元 `install-root-07` と成功した検索用コピー `install-root-09` の
  aenを照合。両方とも17626 bytes、SHA256
  `79850fc96c91b5baa81e42e88a5ffa0feb113030f854b7c9079a028e6241f831`。
  `[辞書引き]` の検索は「する」、日本語辞書１は `ON,1,j_ekimei.drt`、２は `ON,1,atokki.drt`。
  検索用コピーに両設定が残っており、単漢字本文未取得を保存消失と同一視しない。
- 親が `tsu-search-03/worker-frames.json` を独立確認。request29のGet reply `0x04300003` は
  日本語辞書１／２が空、その後request53のSave `0x04200004` も同じ空値を送っていた。
  再表示試験用コピー `install-root-10` のaenは17577 bytes、SHA256
  `b3c2f543dcea33804ea121838d6d30a4fee774cd539187a8a56286f852d38f98` で、両辞典値が空になっていた。
  **空表示は保存前のGetに既に存在し、その後のOKが空値を保存した**。原因自体はまだ未解明。
- これは新規の試験用コピー上の結果であり、正常な元store・検索用コピーや実ホームを上書きしたものではない。
  読み戻し確認のみならCancelを使うという既存の注意を維持する。正常な設定を保ったコピーで追試する。

### 辞典切り替え要求の特定（静的解析、実LE追試前）

- disassembler成果 `/var/tmp/atok-edict-switch-analysis-20261019-01/FINDINGS.md`。
  Docker内binutils、network none、製品ro。親・coderは逆アセンブルを行っていない。
- BasicAux `BSELD_Dialog::aapSvlSelectDic(int)`（0x8067fa4）が送る公開要求は、index1のAUX SET
  `0x8c000002`、整数 `[5,1,command,非zeroのseq,辞典index]`、文字列 `[選択先のUTF-16辞典path]`。
  製品メニューは現在と異なるindexだけを送る。今回のmetadataの駅名はindex0、単漢字はindex1。
- metadata `0x8c100003` のcount・選択index・各enableと、本文 `0x8c100004` の複数segmentの形状が
  製品clientの処理と整合することを同agentが確認。未知argの意味は確定扱いにしない。
- Endに対応する `0x8c100005` は製品viewerのローカルページ送りであり、辞典選択ではない。
  原理上設定を再保存せず切り替えられるが、server側の再送動作は静的には未証明。
- RED checkerが依然要求する「単漢字情報の実本文」を得るため、coderへ同一SCでの公開SET追試を委譲した。
  新規の管理外診断ソース・成果先のみを使い、本番workerの認可範囲・IPCを拡大しない。

### 辞典切り替えの初回追試は実LE起動前に停止／診断fixtureの誤りを検出

- `/var/tmp/atok-edict-switch-probe-20261019-01/BLOCKED.md`。計測workerはbuildできたが、
  不要な隔離installerを経由したため `/tmp/opencode` の容量不足でinstall中に停止。
  SET未送信・実LE未起動であり、辞典切替や単漢字の動作失敗を示す証拠ではない。
  旧証跡・試験storeは削除せず保持した。
- 親のsource reviewで、同診断ソースの `path_units` が32bit `int` 配列なのに16bit `UTFCHAR*` にcastされている
  誤りを発見。parent RED `/tmp/opencode/check_edict_switch_path.py` が実C宣言をgcc -m32で検査し、
  index1で actual0000／expected006f と失敗することをDocker内で確認した。
  build済みworker `c2ea9e…` は正しい要求を送る診断として使わない。まだ製品へ送信されていない。
- coderへ、新規の管理外コピーで型を修正して上記REDをGREENにし、既存CLI試験と同様のdirect native workerで
  一度だけ追試するよう委譲した。追加GUI・staging・installerは不要。`/var/tmp` に小さいprivate store／出力を
  作り、network none・製品ro・peer UID・pinned store検査は維持する。ホスト設定の変更ではない。

### 電子辞典追試の最終結果：同じ未確定「津」で2辞典の実本文取得PASS

- 成果 `/var/tmp/atok-edict-switch-direct-20261019-01/`、結果 `run-01/result.json`、
  原文 `run-01/payloads/`、生callback `run-01/raw_aux_trace.log`、完全log `worker-trace.log`、
  実IPC `ipc.jsonl`、Docker command、修正差分と `FOLLOWUP.md` を管理外に保存。
  途中partial・ENOSPC・不正fixtureの証跡は削除・上書きしていない。
- 純正GUIで追加・保存した `install-root-07` のstoreを新規コピーした。GUIの再表示／OK保存は行わず、
  direct native workerをDocker（network none、製品／runtime ro、UID1000、private store/socket）で実行した。
  今回はstaging・installerを使わず、容量不足の境界変更やホスト設定の変更も不要だった。
- 診断workerは `f318f2e4696a84f7ff9f191d1794b01bcbe449aa8af73550ba85e9c2f3963149`。
  外部診断コピーのpath配列を `UTFCHAR[]`＋末尾NULにし、char_lengthはNULを除く長さとした。
  親の `/tmp/opencode/check_edict_switch_path.py` をDocker内gcc -m32で再実行し、実配列と長さが
  要求先pathに一致することをPASS確認。旧 `c2ea9e…` とは別artifactである。
- 同一ordinary SC（session1）で `tsu`→Space→End。駅名bodyを受けた後、公開IIIMF `IM_EventAuxSet`、
  BasicAux index1、`[5,1,0x8c000002,1,1]`＋`/opt/atokx3/share/systemdic/atokki.drt` のUTF-16を1回送信。
  その後に単漢字bodyが返った。両方を一括返信する方式ではなく、辞典を選択して本文を取得する方式。
- 駅名本文: 321 UTF-16単位／642 bytes、SHA256
  `bfdd0fd48018c4cc8c55bb148cff494d772d0e725381dc023f015974629e27c9`。
  読み・ローマ字・住所・鉄道会社・路線参照・外部地図リンク。地図は開いていない。
- 単漢字本文: 266 UTF-16単位／532 bytes、SHA256
  `53e01cc53a174edda8ba2a8a1ee4b9e05f198c11d358bd03f6527dcad5825ee4`。
  対象字「津」、音読みシン、訓読みつ、部首さんずい、9画、文字コード等を含む。
  `KWIC` の独自タグ、タグ外の改行・全角空白もあり、通常HTMLへそのまま渡さない設計を維持する。
- 親の独立検証: 両本文の生callback文字列3を復号し、保存payloadと完全一致・上記hash一致を確認。
  両callbackの見出しは津、station body時刻 < SET要求時刻 < kanji body時刻。
  `/tmp/opencode/check_edict_tsu_contract.py`（2タイトル・異なる実本文を要求）のDocker再実行もPASS。
- 親が実 `ipc.jsonl` を全件検査: COMMIT(type102)／FORWARD(103)／ERROR(104)なし、全DONE成功。
  Space後・End＋切替後のpreeditは「津」、診断前後のadapter fingerprintも一致。
  worker exit0。aenの現在ファイルも親がhash照合し、保存元・検索前・検索後すべて
  `79850fc96c91b5baa81e42e88a5ffa0feb113030f854b7c9079a028e6241f831` で不変。
- 限界: CLIでは `visible=0` の変換中preeditに対するEnd検索と辞典切り替えを検証した。
  候補窓へのpointer hover、正確な1秒自動表示、Qt描画、native Wayland／XWaylandの横配置・focus保持は未検証。
  設定GUIでの空リストGet／OK上書き問題は未修正。外部の診断workerでの成功であり、本番アドオンの
  AUX受付範囲拡大・IPC追加・用例表示撤去・host install／設定変更・commit／pushは行っていない。
- 最終設計は `docs/electronic-dictionary-popup-design.md`。ATOK書式の変換と安全なリンク処理、辞典タブ、
  遅延表示の世代管理、候補と詳細の相対配置を分離する。全設定・全辞典の互換完成は主張しない。

## 2026-10-19 電子辞典の設定再表示：空リストGetの調査・修正開始

- 利用者が別窓実装より先に本件の調査と、可能なら修正まで進めるよう依頼した。
  HEADは `b7fe83e`。既存のREPORT変更・別窓設計・削除状態のAGENTS・swapは保持する。
- 親のRED `/tmp/opencode/check_edict_readback_acceptance.py` をDocker内で保存済みの
  `tsu-search-03/worker-frames.json` に適用し、`日本語辞書１` の値が空で失敗することを確認した。
  保存済み証跡に対する失敗であり、新たな実LE再現と混同しない。
- 実GUIの要求は「検索」＋日本語辞書１〜３０＋英語辞書１〜３０の計61キー、
  request `[5,62,0x04200003,16,61]`、reply `[7,123,0x04300003,16,1,0,61]`。
  「検索」は正しい「する」、60個の辞典値が空で、後続OK保存も空値を送っている。
- 取得・保存codecと原因のbinary解析を指定disassemblerへ、独立した直接CLI再現helperの作成を
  指定coderへ委譲した。まだproduction sourceは変更していない。
- 親の修正前baseline: Docker内Python unittest 182/182 PASS（16.838秒）。最初の試行は
  `IIIMF_SOURCE_DIR` 未指定によりbuildテスト1件が失敗したが、同envを外部readonly headerへ指定して全件再実行した。
  ホストへの依存追加・実ホーム操作・既存証跡の削除・追加インストールは行っていない。

### 新規直接再現と合成worker回帰RED

- 正しいGUIと同じ61キーでの新規再現は `/var/tmp/atok-edict-readback-repro-20261019-02/`。
  親の既存worker `67459033…`、正常なGUI保存元root07由来のstoreコピーを使用。
  単独の日本語辞書１、およびbulkの辞典値が空になることを観測、worker exit0、aenは前後不変。
- 最初の `...-01` のhelperは10以降の番号を一文字で生成しており、重複・非正規キーを含んでいた。
  親が確認して `/tmp/opencode/check_edict_bulk_keys.py` のREDで検出し、coderが新しい `...-02` へ
  生成方法を修正して再実行した。元の誤ったbulkは実GUI再現の根拠にしない。単独キーの空値は別途観測している。
- 親が `tests/unit/test_edict_readback_worker.c` に合成profile＋空のLE応答による回帰REDを追加した。
  Docker内gcc -m32、実workerの `aux_get` を呼び、日本語辞書１の空値で期待どおり失敗する。
  role隔離、返信の対応付け、不正profile権限、live変更も試験する予定。製品本文・辞書資産は含めない。
  初回linkはfixtureのwire_put不足、次はsynthetic passwd未mountで失敗したが、両者を直して本来のREDを確認した。
  production実装の変更はまだない。

### 2026-10-20 解析結果と修正方針の確定

- 指定disassembler成果 `/var/tmp/atok-edict-readback-analysis-20261019-01/FINDINGS.md`。
  `GRP_GetProperty` はcontext読取がhandledならINI fallbackを使わない。電子辞典のformatterは
  path slotがNULLならfallbackを許すが、非NULLの空文字ならhandled成功のまま値を設定しない。
  これで保存済みの辞典が空値として返る経路が成立する。
- contextのDrmIF登録枠がどの初期化instanceから来たかは静的には未確定。profile open失敗か別instanceへの
  配線かを完全に特定したとは主張しない。一般的なcontext初期化修正・公開APIでの再取得方法は未実証で、
  入力contextへダミー入力を注入して回避しない。
- 確定した製品Get形式は `ON,1,basename,` または `OFF,1,basename,`（末尾カンマあり）。
  保存値は `ON,1,basename` の3項目で、素通しでは正しいGUI応答にならない。空スロットとOFFも別物。
  profileの「検索」は修正対象外。60キーは全角十進表記１〜３０（日本語／英語）。
- 親のRED checkerとC fixtureの期待値をこの根拠に合わせ、末尾カンマまで厳密にした。
  C fixtureにはLEが古い非空値を返す場合の上書き、OFF、明示的空値による削除も追加した。
- workerのAUX文字列から製品への変換は長さを使ってNUL終端を追加するため、元の末尾NUL未確保は
  本件の直接原因ではない。関連のないtransport変更は行わない。
- 指定coderへ、既存のprofile補正と同様にlive pinned aenから認可済みGUI向けの既知60項目だけを
  製品形式へ整形する実装を委譲した。通常role、他の設定、Save経路や認可範囲を拡大しない。
  別coderは管理外の既存staged payloadをroで使う最小GUI受入を準備し、追加installerや/tmp容量不足を避ける。

### 電子辞典Get補正の最終実装と親独立検証【2026-10-20 最新】

#### 実装と境界

- 指定coderが `src/ipc/dicset_profile.c/.h` と `src/worker/main.c` を変更した。
  `[辞書引き]` の日本語辞書１〜３０／英語辞書１〜３０のみを認識する共通validatorを使い、
  GUI／native GUI role限定でlive pinned aenから応答を補正する。通常role／検索／他sectionは不変。
- 保存形式は空値、または `ON/OFF,1,basename.drt`。ID1、長さNAME_MAX以下、先頭dot不可、
  basenameはASCII英数字・dot・underscore・hyphenのみで末尾 `.drt`。不正path／追加fieldは拒否する。
  この保守的範囲外の追加辞典・非ASCII名・別IDまで互換完成とは主張しない。
- 製品Getに合わせて末尾カンマ付きへ変換する。OFFをONへ戻さず、明示的空値は古い非空LE値も消す。
  missing keyはLE値を保持。現在のファイルから毎回取得し、Save cacheや保存値の直接書換えはしない。
  `dicset_profile_edict_value` のflag出力はprofile所有の**全文字列**への参照であり、独立したtokenではない。
  呼び手はprefix比較を行い、profile解放前に応答を所有コピーする。
- request／replyのcommand・token・counts・status・section・全key順序・重複を確認してから差し替える。
  token16だけに固定せず単独Getも扱い、既存token5〜14の辞書セットgateは緩めていない。
  60本の所有bufferを別管理して成功／エラーとも解放する。既存のUID・権限・nofollow・race・size検査を維持する。
- 途中実装はtoken16に固定、非空LE値を上書きしない、空とmissingを同一扱いなどで親REDに失敗した。
  修正後もworker側の重複validatorが３０を取りこぼし、親の値比較で失敗。validatorを共通化して解消した。
  途中の失敗を成功扱いにはしていない。caster／NULを含む以前の別診断の誤りとは別件である。

#### build・単体・既存機能の回帰

- coder最終build `/var/tmp/atok-edict-readback-final-20261020-01/build/atok-worker`。
  親もrepo ro・外部IIIMF header ro・network none・UID1000のDockerで独立buildし、
  `/var/tmp/atok-edict-readback-parent-build-20261020-01/build/atok-worker` と完全一致した。
  SHA256 **`80025619ab58f1b7210844f81dd2e30fda3a7cc79f4d39015f25ad06351fb7ac`**。
- 親再実行: `IIIMF_SOURCE_DIR=/iiimf python3 -m unittest discover -s tests/unit -p 'test_*.py'`、
  `atok-installed-gtk2:resolute` のreadonly source／tmpfs buildで **182/182 PASS（17.071秒）**。
- `tests/unit/test_readonly_fop.sh` の全C suiteをbookwormで親もPASS確認。
  新 `test_edict_readback_worker.c` を同suiteに登録済み。日本語／英語30枠、123返信文字列、
  60個の非空差し替え、全角１０／３０と不正alias、通常role隔離、返信不一致、profile権限、
  live変更、OFF、明示的空値、不正basenameを検査する。
  新C fixtureを別途 `-fsanitize=address,undefined`・`ASAN_OPTIONS=detect_leaks=1` でもPASS確認した。
  coderが報告したexec権限の停止は、親のexec付きtmpfs mountでは再現せず、正しい実行条件で全件通過した。
- 親buildで従来の `check_settings_input_types.py` も再実行。
  `space/` の2例、`punctuation/` の6例が readback／effect PASS。
  いずれも既存2context・bulk Get・busy Finish保護・generationごとの新workerを含む。
  75件matrix全体は今回再実行していない。過去のmatrix結果を新workerの再実行結果とは記載しない。

#### 実LEの直接Getと、純正GUIの再表示・保存

- 直接Get証跡: `/var/tmp/atok-edict-readback-final-20261020-01/run-01/`。
  native GUI role、正確な61キーbulk／単独Getで末尾カンマ付きの値を取得。worker exit0。
  aenは前後 `79850fc96c91b5baa81e42e88a5ffa0feb113030f854b7c9079a028e6241f831` で不変。
  bulkキーchecker／readback checkerともPASS。登録済み3枠と残り空枠を実storeと照合した。
- 親のGUI受入REDは `/tmp/opencode/check_edict_gui_reopen.py`。既存staged payloadをro mountし、
  新private HOME/store、private Xvfb／openbox、genuine Fcitx menu action・PropertyAuxを使う。
  installerの再実行はせず、旧store・製品・ホスト設定を書き換えない。
- 最初のGUI RED試行はstageのlauncherがmode0664で安全検査に拒否されたためwindow前で停止した。
  stageやguardは変更せず、同じlauncher／JSONのprivate copyだけをinstaller相当の0644としてro mountした。
  `/var/tmp/atok-edict-gui-parent-red-20261020-02/` では旧worker `67459033…` の純正GUIを起動でき、
  保存済みの辞典が空になる本来のREDを再現した（OK保存せず終了）。
- 最終GUI ON証跡: **`/var/tmp/atok-edict-gui-parent-green-20261020-03/`**。
  同じ設定のコピーで、日本語側の駅名／単漢字、英語側の駅名がチェック付きで表示された。
  実OK click → Save／Finishの実ACK → 別GUI session3で再表示し、全登録名とチェックが保持された。
  親が `reopened-window.png` と `reopened-screen.png` を確認。生Get値だけの成功ではない。
- 最初のgreen-01／02では `xwd -root` の再表示画像が黒だったため、GUI画素の証拠として採用しなかった。
  green-03で明示的な `-screen -root` と対象windowの両方をcaptureし、実widgetを確認した。
  初回の画面は取得できており、wireも保持していたが、黒画像だけで再表示成功とは主張しない。
- OFF証跡: **`/var/tmp/atok-edict-gui-off-parent-20261020-01/`**。
  日本語駅名のcheckboxをOFFにしてOK保存し、別GUIで未チェックのまま再表示された。
  単漢字と英語駅名はONのまま。親がwidgetとGetの `OFF,1,j_ekimei.drt,` を照合した。
- 親がON／OFF両方のwireを独立検査。Saveは3項目の値を送り、正しい実Save ACK／Finish ACKと
  DONE成功がある。保存aenの `[辞書引き]` **全61項目**がそのSaveと一致する。
  両試験ともCOMMIT／FORWARD／ERRORなし。GUI全体の他sectionは無変更保証の対象外とする。
- 保存後のstoreをコピーし、**新しいcontainer／Fcitx／worker**からGUIを開く試験もON／OFFともPASS。
  証跡 `/var/tmp/atok-edict-gui-persisted-parent-20261020-01/`、
  `/var/tmp/atok-edict-gui-off-persisted-parent-20261020-01/`。
  同じworker PIDや同じstore inodeのまま再起動した試験ではなく、保存済み内容を新processで読み直した試験である。
  最後のOFF再読込 `/var/tmp/atok-edict-gui-final-persisted-parent-20261020-01/` には実docker inspectも保存し、
  network none・readonly rootfs・UID1000・製品3箇所のro mountを試験内でassertした。

#### 未実施・保全

- 実KWin／native Wayland／XWayland、実ホーム・任意の追加辞典は未検証。今回のbuildは未配置。
  既存のrepo `build/`、利用者の入力設定・起動環境、製品原本は変更していない。commit／pushなし。
- 他のcodec-3 maskは引き続き未修正のため、GUI全体のbulk OKが無変更で安全とは一般化しない。
  今回の辞典一覧・ON/OFF保持の成功を、全設定の互換完成と扱わない。別窓表示は実装していない。
- 以前のREPORT・管理外の失敗記録・製品本文は保全。今回のsource/testに製品資産は含めない。
  README／HANDOFF／settings-coverageと別窓設計の現在状態を更新する。

## 2026-10-20 省入力データ再表示の調査依頼／用例別窓の初期実装

### 依頼と作業の分離

- 利用者から、入力・変換→省入力・推測変換→省入力データ→追加・削除で、右側の
  「乗換案内 駅名省入力データ」に「<追加」を行っても再表示で空欄になると報告された。
  Disassemblerに保存・Get・GUI反映の正確な経路と形式の調査だけを委譲した。
  電子辞典と同根だとは仮定せず、今回この設定を直接書換えるproduction修正は行っていない。
  background session `ses_eaae0253cffe7ifseykwsuwjJU`、成果先は
  `/var/tmp/atok-shonyuryoku-readback-analysis-20261020-01/`。本追記時点は解析結果待ち。
- 並行して用例別窓を初期実装した。親が合成REDテストを作成・Dockerで失敗を確認し、
  `coder(deepseek-v4.1-flash-free)` に実装を委譲。親は独立試験・証跡照合を担当した。
  実デスクトップの設定操作や入力経路の変更は行っていない。

### 実装範囲

- 通常role専用GET_DETAIL=17、DETAIL_REPLY=107で選択中の同音語用例cacheを構造化して取り出す。
  schema1、noneまたはhomonym、global ordinal、title／空dictionary ID／plain本文。
  focus・候補一覧・同音語表示・候補ページの対応を確認し、通常コメントは本文として流用しない。
  LEへの追加呼出し・End注入・設定IOなし。既存v3 snapshot/commentsは不変、GUI／DicUT roleは拒否する。
- `ATOK_FCITX_DETAIL_HELPER` を明示した場合だけFcitxが安全なhelperをspawnする。
  shellは使わず、socketpairによる非同期・有界のstdin通信、request完了後の照会、ticket／入力世代／
  context／session／ordinal／候補見出しの照合で古い応答を破棄する。別sessionの正規snapshotは無視する。
  詳細取得中の異常出力や未対応workerは別窓のみ無効化し、通常入力のerror規則を緩めない。
- `src/detail/` のQt6 viewerはplain／ATOK markupを区別し、限定HTMLへ変換して表示する。
  EXT01／EXT02、I1／I2、KWIC、URL／Aと限定した通常HTMLを扱い、不明タグは本文を残して可視化する。
  文字列・配列・深さ・frame長を制限、全resource取得・リンク起動は禁止。見出しはPlainText。
  focusを要求しないwindow flags、非同期stdin読取り、hide tombstone、EOF終了を備える。
  flagsやoffscreenでの成功だけで実デスクトップのfocus保持を保証しない。
- 1秒静止判定は独立modelと単体試験まで。本番の自動取得、pointer hover、電子辞典の本文輸送／切替、
  native Waylandでの候補窓横への配置は未実装／未検証。従来の同音語候補コメントは撤去しない。
  viewer buildは `ATOK_BUILD_DETAIL_VIEWER=ON` のときだけ（既定OFF）、Fcitx module自身はQtへlinkしない。

### REDで見つけた不整合と最終検証

- 親REDは `test_detail_model.cpp`、`test_detail_model_edges.cpp`、`test_detail_worker.c`、
  `test_detail_protocol.cpp`、`test_detail_engine.cpp`、`test_detail_viewer_acceptance.cpp`。
  存在しないAPI／未接続でのREDに加え、URL閉じタグ、entity二重decode、focus復帰の静止判定、
  実viewerのbody field／非active属性／hide ordinal0／旧世代の扱いのREDを確認してから修正した。
  reader単独やmock QTextBrowserでは通る不具合を、実Viewerと実Bridgeの往復で検査した。
- 親full Docker CTest: Qt ON **26/26 PASS**、Qt OFF **22/22 PASS**。
  Qt側最終log: `/var/tmp/atok-detail-parent-build-20261020-01/ctest-final.log`。
  Qtなしbuild: `/var/tmp/atok-detail-parent-core-20261020-01/build/`。
  Pythonは最終 **182/182 PASS（18.529s）**。readonly FOP C suiteもPASS。
  親のmodel2 fixtureとworker詳細fixtureはASan／UBSan・leak検査有効でPASS。
  担当によるcore ASan／UBSanは22/22PASS（既存方針のdetect_leaks=0、親の同一full suite再実行ではない）。
- 親の新出力dirが0775だった初回core試験はhelper安全検査で拒否され、baseline／staleの2件がFAIL。
  guardは緩めず、親が新規作成した出力dirだけ0700へ変更し、全22件を再実行してPASSした。
  readonly C suiteの初回はsynthetic passwd mountがなくaccount解決で失敗し、既存のpasswd mount付きでPASS。
- 親の実Engine→実DetailBridge→**実Qt viewer**の往復（workerだけ合成mock）はbaseline／staleでPASS。
  別session snapshot、遅延応答破棄、plain本文、候補コメント維持、確定後hide、EOFでviewer exit0を確認。
  `/var/tmp/atok-detail-parent-build-20261020-01/final_roundtrip.sh` と
  `actual-viewer-final-status.txt`（`0`, `0`）。proxyは試験用teeであり配布しない。
- 親が32bit workerを独立再build。SHA256
  `1f4a384969aa288a25566d04b5c349bdcddef46cbb0dc6ab8b7710a1e8648d5c`。
  `/var/tmp/atok-detail-real-parent-20261020-01/real-final-01/` の実LE fresh-store受入で、
  `taishou`→候補一覧→Endから選択用例を取得、候補とのordinal／見出し／本文一致、
  Get前後snapshot不変、GetにCOMMIT／FORWARDなし、focusout後none、worker exit0を確認した。
  network none・製品ro・synthetic passwd・private tmpfs fresh store。実ホームには接続していない。
- 以前取得した駅名／単漢字の実本文を管理外から読取り、実Viewerの書式変換・日本語描画を独立確認。
  PNGは `/var/tmp/atok-detail-real-parent-20261020-01/cjk-render/`。親が両PNGの日本語を確認した。
  最初のfontなしimageは豆腐だったためその画像を成功根拠にせず、開発DockerだけへNoto CJKを追加した
  別tag `atok-x3-fcitx5:detail-qt6-cjk` で再試験。元の失敗画像は上書きしない。
  これは取得済み本文の描画試験であり、本番worker→電子辞典別窓の通信成功とは扱わない。

### 制限・保全

- 実LEの読取り試験とmock-workerの実viewer往復は別々の試験。実LEから実GUI新別窓までの全経路受入、
  native Wayland／KWin／XWaylandの実入力・配置・focus保持、長期安定性は未検証。
- ホストの依存導入・入力設定・環境変数の永続変更・インストールは行わない。既存repo `build/`、
  製品原本、実ユーザーデータ、`D AGENTS.md`、swapは保持した。HEAD `3b15570`、今回の変更は未commit／未push。
- `/tmp` の7.7GB tmpfsが満杯になったため後半の生成物は `/var/tmp` を使用し、既存証跡は削除しなかった。
  本追記前のREPORT先頭502711 bytes、SHA256
  `7ea3f42b819f591940381b4bdaa9bc6f3732573262c1d9cf3df02e2a075eede8` を保全する。

### 2026-10-20 続報: 省入力の実LE再現を親も確認、内部解析は追加委譲

- 初回担当のFINDINGSが到着。factory設定の非空行を持つ状態でも31キーGetが空になり、
  Saveはラベル付き4fieldを保持、worker再起動でもGet空、空Saveで既存値を消すという切り分けを報告した。
  ただし担当は再委譲のdepth limitを理由に、予定したLE内部の逆アセンブルを未実施だったと明示した。
  よって初回の「調査完了」を内部原因の確定とは扱わない。
- 親が `/var/tmp/atok-shonyuryoku-readback-parent-20261020-01/check.py` を書き、
  同担当の再現sequenceへ独立client／assertを追加してDocker内で再実行した。使用workerは親の
  新独立build `1f4a384969aa288a25566d04b5c349bdcddef46cbb0dc6ab8b7710a1e8648d5c`。
  network none／製品ro／private tmpfs fresh store／synthetic passwd／UID1000を維持した。
- 親clientは生wireを切り詰めず `run-01/ipc.jsonl` に記録し、31キー名・status・token・全空値、
  初期storeの5項目、駅名ON Save後の表示名を含む値と他4項目の保持、同storeの新worker、
  空Save後の全30枠空値をassertしてPASS。段階store内容も `parent-check-01.log` に保存した。
  元の初回probeはhexを400文字で切り詰め、詳細recordをstdoutだけに出していたため、
  そのsummary.jsonのokだけで全キーの独立照合成功とは扱わなかった。
- 確認したのは**保存失敗ではなく読み戻し不良**と、その空値の再保存による消去。
  空欄再表示のままOK保存しないよう注意する。実VMの既存storeが既に消去されているとは断定せず、
  実ホーム読取り・書換え・factory値の復元は行っていない。純正GUIのこの項目の実クリックは未追加。
- 保存値の4field・表示名保持は実測できたが、それだけで正しいGet応答もINIそのままとは確定しない。
  電子辞典でSaveとGetの末尾形式が違った経験を踏まえ、formatter／fallbackの根拠なしに補正を転用しない。
- 新しいDisassemblerに、再帰委譲ではなく本人が直接解析する担当として、質問書のQ1／Q2のみを再依頼した。
  background session `ses_eaab10030ffeTvJUCpH2j4opEh`、成果先
  `/var/tmp/atok-shonyuryoku-readback-analysis-20261020-01/disasm/FINDINGS-q1-q2.md`。
  Q3〜Q7の全writer追跡は今回の追加依頼に含めない。省入力のproduction修正は引き続き未実装。

### 2026-10-20 続報: 省入力の専用reader・fallback抑制経路とGet形式の特定

- 追加DisassemblerのQ1／Q2が完了。成果は
  `/var/tmp/atok-shonyuryoku-readback-analysis-20261020-01/disasm/FINDINGS-q1-q2.md`。
  Docker内静的解析で、製品ro・既存証跡不変。親自身はバイナリ解析を行わず報告を確認した。
- 報告による確定事項: configの `GetProfileFromATOKOPENPARM` に省入力データ分岐があり、
  全角１〜３０の接尾語を照合して `GetStr_ArDicData_pszArSystemDic` を呼ぶ。
  電子辞典のblockとは異なるAr blockを参照する。ユーザーデータkeyはこの30枠readerに一致しない。
- readerは非NULLのpath slotが空文字でもrc=1、空の出力文字列を返す経路を持ち、
  保存ファイルへのfallbackを抑える。この静的経路は「store非空／Get成功だが値空」の実測と整合する。
  ただし実行時にどのblockがどの初期化経路で空のまま残るかの追跡は、本passの範囲外。
  全31キーを同じreader経路が処理しているという意味ではない。
- **初回FINDINGS §3／§5の「INI行をそのままGetへ返す」提案を訂正する。**
  Ar readerの非空値formatterは `%s,1,%s,`。flagとbasenameを使い、末尾カンマあり・表示名なし。
  一方、実測Saveは表示名付き4fieldを保持する。保存値の形式とGetの生成形式は一致しない。
  初回提案をそのまま実装することは避ける。元のFINDINGSは履歴として上書きせず残す。
- readerの生成形式自体は静的根拠があるが、GUI codec4がその値をどう受理し、表示名をどこから補完するかは
  未検証。formatter形式を返す補正も、純正GUIの表示・再保存・再表示試験前に完成扱いしない。
  次に修正へ進むならclient consumer／fallback codecを絞って確認し、独立したREDとGUI受入を作る。
- 省入力の修正、ユーザー設定の復元・書換え、commit／push／導入は行っていない。
  この追加解析sessionは完了し、現在動作中のbackground解析はない。

## 2026-10-20 用例窓を実機で試すための配布・設定接続

### 対象と追加実装

- 利用者が用例窓を実機で動かせる段階への実装を依頼。まず同音語・手動Endを対象とし、
  電子辞典の取得／切替、1秒自動取得、hover、省入力修正は今回の対象外とした。
  ホストへの導入、永続環境変数変更、実デスクトップ入力は実施しない。
- 親がpackage／configured Engine／実ViewerのREDを追加し、Dockerで失敗確認後coderへ委譲した。
  packageには任意helper artifactのstage、外部build root、manifest install/uninstall連携を追加。
  sourceや製品資産をgitへコピーせず、既存GTK2 mandatory／writer gateは維持した。
- Fcitx標準設定 `ShowExampleWindow`（日本語label、既定false）でinstalled helperを有効化できる。
  環境変数による試験opt-inは独立して残すが、通常利用では不要。idle時の設定切替と永続化を確認。
  無効時はhelperもGET_DETAILも使わない。helper不在・停止は入力全体の停止として扱わない。
- viewerに識別可能なtitle、初期560x420・最小360x220を追加。×でhelperを終了せずhideし、
  正規displayで再表示する。NoFocus／非active属性、全resource拒否・限定HTML等は維持。
  同担当のXvfb/openbox実viewer smokeでは、別のxclockのfocus保持、WM close後の再表示、EOF exit0を確認した。
- `Dockerfile.detail` へ `installed-runtime` stageを追加し、Qt6 Widgets／xcb・Wayland QPA plugin／
  日本語fontを持つproduct-free `atok-installed-detail:resolute` を作成。開発依存の取得はDocker内のみ。
  pluginの存在をnative Waylandの実入力成功とは扱わない。

### 配布・単体の確認と実GUIで見つけたRED

- 親Debug full CTestは、この段階で28/28PASS。出力
  `/var/tmp/atok-detail-installed-parent-build-20261020-01/`。
  親が実bundle builderも外部出力で実行し、Release addon／viewer／i386 worker／GTK2 bridgeを作成した。
  `/var/tmp/atok-detail-installed-parent-bundle-20261020-01/build.log`、repo build/は更新しない。
- Qt runtime preflightの初版はSONAMEのsubstringだけを照合し、i386-onlyやwrong suffixも通る欠陥を親REDで検出。
  exact SONAMEとx86-64 ABIへ修正し、他arch／lib32偽装／欠落／ldconfig失敗も拒否する回帰を追加した。
  依存パッケージを導入する検査ではない。親の最終Pythonはこの段階で202/202PASS（17.233s）。
- bundle builderはviewerを指定しない場合もCMake OFFを明示する。既存出力に残る古いhelperは勝手に削除しないため、
  検証・配布には新しいbuild rootを使う。system assemblyはそのbuild rootのhelperを検出してstageする。
- 親の実GUI REDは `tests/probe/check_installed_detail.py`。
  実assetsのstage→隔離installer→実Fcitx→i386 GTK2 XIM入力→実LE→Qt窓を、private Xvfb/openboxで通す。
  runtimeへsource repoはmountせず、network none・製品ro・UID1000・fresh HOME/store・private D-Busを維持。
- -01はinstallerの「alternate rootは/tmp/opencode以下」のguardでGUI起動前に停止した。
  guardを緩めず、以後はcontroller内の `/tmp/opencode` に親所有の新規scratchをbindし、
  hostの満杯/tmpを使わずに既存承認のroot制約を維持した。
- -02／-03では実キー列 `taishou`→Space→Space→Endから用例本文が得られても新窓が出ず、
  `GET_DETAIL` の受信途中や完了直後に実KeyReleaseがticket／snapshot有効性を破棄する不具合を検出した。
  もう一方のタイミングでは、KEY DONE時にlocal releaseキューがあり、照会を予約し損ねた。
  旧headless試験はpressだけだったため見逃したもので、LEやQt runtimeの故障とは扱わない。
- 親が `--release`（150ms遅延reply中にrelease）／`--release-fast`（press直後にreleaseキュー）のREDを追加し、
  両方で `no structured detail delivered to helper` を独立確認してEngine担当へ再委譲した。
  -03は全wire payloadhexと画面を記録。元のbyte-transparent proxyの**試験用コピーの観測だけ**を拡張し、
  wireの変更・応答捏造・製品patch・Endの自動注入は行わない。
  証跡: `/var/tmp/atok-detail-installed-parent-gui-20261020-{01,02,03}/`。保存済み失敗記録は削除・上書きしない。

本追記前のREPORT先頭514437 bytes、SHA256
`98f66ac6636e679d6df3cd313dac3b68cb585dfbf61cf1ce73a0098869c8708c` を保全する。

### 最終: KeyRelease修正後のRelease配布物で実LE／実Fcitx／実Qt受入PASS

- Engineは通常のKeyReleaseだけでは用例の世代を無効化しないよう修正した。押下・LOOKUP・focus喪失・
  reset／destroy等の無効化は維持。KEY DONE時にlocal release等が残る場合はone-shot timerで再予約し、
  epoch／session／ordinal／入力世代を照合してから最新状態を一度だけ照会する。
  retryは上限付き、heartbeatからの照会や世代変更、enqueueLocalからのpump再入は行わない。
- 親は別の新規Debug buildでfull CTest **31/31 PASS（32.29s）** を独立確認。
  `/var/tmp/atok-detail-installed-parent-final-20261020-01/ctest-final.log`。
  release2種・configured ON/OFF・stale・helper crash／旧worker・actual viewer windowを含む。
  Qt OFF full26/26、detail-engine ASan／UBSan8/8は担当の検証（leak検査無効）。
  親の最終Pythonも **202/202 PASS**、readonly FOP C suiteは同音語export／role／既存設定回帰を含めPASS。
- 親が実bundle builderを新規出力へ再実行した。最終Release配布物は
  **`/var/tmp/atok-detail-installed-parent-bundle-20261020-02/`**。
  - addon SHA256 `9fdf9dfb9b6de727deeb148d4e5ed6f0a95ddd31a32b7c541ef635126ad4e848`
  - viewer `eba84e3f9537a4f697ea37d700cdf0332eabfa1b75628ab94ad8b1bbd7c16000`
  - worker `5768b3db6c363f9aea3c157e89ca75ed9b4034f2ab7efa4fb9f1acb0154495f7`
  Debugのunitだけでなく、このRelease成果物をstage／installして実GUIへ接続した。
- 実GUIの最終受入は **`/var/tmp/atok-detail-installed-parent-gui-20261020-04/`**、
  別のfresh HOME/storeでの独立した再実行 **`…-05/`** の両方でPASS。
  - stageへhelperを含め、installerで私有rootへ導入してから、runtimeへinstalled payloadをro mount。
  - private Fcitx設定 `ShowExampleWindow=True` を使用。helper pathやnative-enableの手動opt-inは与えず、
    CMake既定のinstalled helperとinstalled native worker経路を使った（workerのみbyte-transparent観測proxy経由）。
  - 実GTK2 XIMへXTestで `taishou`、Space、Space、Endを送り、選択中「対照」の意味・用例が実Qt窓へ表示された。
    親が -04の `detail-window.png`／`detail-screen.png` の実画素・日本語を確認した。
  - 窓表示／ホイール操作の前後でXのinput focusが元entryのまま。説明表示中はCOMMITなし、entry本文は空。
    Returnで選択語だけが1回確定し、窓は非表示。再度表示してEscapeで非表示、追加COMMITなし。
  - GET_DETAILのrequest IDにCOMMIT／FORWARDは結び付かず、純正設定Save type11も送信していない。
    初回変換ではnoneと本文の2回の詳細照会があり、表示は実kind1の完了後だけ。
  - runtime終了後のuninstallでhelperが消え、生成済みの私有store全ファイルの内容が保たれた。
  - `result.json` は `pass=true`、`gui_pass=true`、`commit=対照`、focus保持・store保持がtrue。
    network none・readonly rootfs・UID1000・製品／helper payload roは `inspect.json` でassertした。
- これで「実LEの取得」と「mock workerのQt描画」を別々に検証する段階から、
  **実LE→installed Fcitx→実Qt窓の全経路**を通す段階へ進んだ。
  ただし入力frontendはGTK2 XIM、表示はX11 Xvfb/openbox。実KWin／native Wayland／XWayland、
  実ホーム・長期安定性・任意アプリの成功へは一般化しない。
- 利用者向け手順は `docs/detail-window-desktop-test.md`。Fcitx側のアドオン設定から有効化し、
  実機のnative WaylandとXWaylandを分けて手動確認する。設定の無効化と中止条件も記載した。
  既存の候補コメントは残す。電子辞典・自動取得・省入力修正は引き続き対象外。
- source/test/docsは未commit／未push、ホスト未導入。既存repo build/、`D AGENTS.md`、swap、
  製品原本・実ユーザーデータ・入力設定・永続環境変数を変更しない。working-tree監査は既存swapのみ拒否した。

## 2026-10-20 VM報告後: 用例窓の表示寿命の修正

### 実機報告と独立したRED

- 作業開始HEAD `bfe1035`。`origin/report/vm-feedback-20261018` をfetchし、最新 `c535056` の
  「End後に別窓が一瞬で消える」報告を確認した。報告branchはcheckout／mergeしていない。
  利用者は先に表示寿命を修正し、理由を追える診断ログを添える方針を承認した。
- 仕様は、一度表示した窓を候補窓終了まで維持し、用例あり候補で更新、用例なし候補で直前本文を保持すること。
  表示中の本文の寿命と、候補操作に伴う取得要求の世代無効化を分離する。
  close／確定／取消し／focus喪失等では閉じ、旧応答による上書きや再表示は引き続き拒否する。
- 親RED `test_detail_engine --lifetime`: 有効本文→空のkind0→遅延kind1の置換→確定の順に送り、
  空応答ではframeを追加せず、候補移動中もhideしないことを検査。
  旧ソースで `empty detail must not replace or hide retained body` の失敗をDocker内で確認し、coderへ委譲した。
- `tests/probe/check_installed_detail.py` も拡張。実LE／installed Fcitx／実Qt窓で、End後の0.7秒連続可視性、
  「対象」／「対照」の更新、「大正」の空応答でも直前本文を実画像の同一性で維持、「対称」への更新を検査する。
  ネットワーク遮断・製品read-only・fresh store・private Xvfbを維持し、traceは隔離コンテナだけで有効にする。
  旧Release配布物を使った独立REDは `candidate without detail must retain previous window`。
  `/var/tmp/atok-detail-lifetime-parent-red-gui-20261020-01/` にwire・失敗画面・resultを保存した。
- これは候補移動時の実装上の表示寿命違反の再現であり、VMでEnd直後に消えた全原因の特定ではない。
  実VM固有のfocus等の順序は未採取のため、修正後も再現した場合には理由付き診断で切り分ける。

今回の追記前のREPORT先頭523304 bytes、SHA256
`cbbd5c3f118171c3a6a751ab679619912b16698d4c1ad3254ec9732aa4c6daf0` は保持する。

- 親の診断用REDも旧版で `no dedicated detail lifecycle trace found` を確認した。
  `/var/tmp/atok-detail-lifetime-parent-final-20261020-01/trace-baseline-red.log`。
  同dirの `check-trace.py` は専用ログにdisplay／retain／hideが含まれることと、試験本文・commentが
  漏れていないことを検査する。通常のFcitx／他アドオンの全ログが匿名であると主張する検査ではない。

- 親は旧binaryの既存variantsも再実行した。`/baseline` mountではconfigured fixtureのビルド時固定パス
  `/out/fcitx5/test_detail_engine` が存在せずhelperを拒否したため、同じ私有出力を `/out` にro mountして再実行した。
  このとき既存 `--stale` が1回 `stale detail reached helper` で失敗したが、単独の連続5回はPASSした。
  新修正で発生した問題とは扱わず、最終版でも遅延応答の回帰を繰り返して確認する。
  `old-variants-baseline*.log`／`stale-baseline-repeat.log` は今回の親final dirに保持した。

- 追加の旧版 `--stale` 20回は19PASS／1FAILだった。固定150ms待ちとtimerの50msだけでは、event loopが遅れた場合、
  新しい入力を注入する前に正当な旧本文が表示され得る。そこで親がfixtureをready／gateの2pipeへ変更した。
  mockは初回GetDetail受信を通知して待機し、親が新しいキーをEngineへ受理させた後だけ旧replyを解放する。
  旧replyが本当にobsoleteである順序を、実時間の推定ではなく同期で確定する。release系の遅延試験は変更しない。
  DockerのC++20 `-Wall -Wextra -Werror -fsyntax-only` で新fixtureの構文を検証した。

- 親は `git archive HEAD` の `bfe1035` ソースを新しい外部scratchに展開し、親の最新版fixtureだけをro bindして
  旧Engineでビルドした。同期化した `--stale` は10/10PASS、`--lifetime` は同じ空本文保持assertでREDだった。
  fixture改善が製品実装の修正ではないこと、元の表示寿命違反を依然検出することを独立確認した。
  `/var/tmp/atok-detail-lifetime-baseline-fixture-20261020-01/`（source／build／両log）。
  現在の作業ツリーや既存の変更をcheckout／復元したものではない。

### 親の中間検証

- 新規独立Debug buildの初回full CTestは37件中35PASS。親のlifetime／同期化staleはPASS。
  新規customのlookupはmock alarm後にtimeout、emptyは完了stage不一致でFAILした。
  `build-and-ctest-first.log`／`ctest-first.log` を保持し、担当へ原因調査と修正を戻した。
- 同buildの親 `--lifetime` 10回／同期化 `--stale` 10回はすべてPASS。
  `repeat-and-trace-first.log`、`trace-lifetime.log` の専用診断にdisplay／retain／hideを確認し、
  試験本文・commentの非漏洩、traceの既定無効を検査した。
- 中間Release bundle `/var/tmp/atok-detail-lifetime-parent-bundle-20261020-01/` で、
  実LE→installed Fcitx→実Qtの拡張GUI受入はPASS。
  `/var/tmp/atok-detail-lifetime-parent-gui-20261020-01/` にresult・wire・画面を保存した。
  初回kind0では窓を出さず、End後は継続表示、対象／対照の用例を更新、大正kind0では対照の本文／見出しを
  実PNGの同一性で保持、対称の本文へ更新した。表示／全候補移動後のfocus保持、Return／Escape／実X focus喪失での
  非表示、uninstall後のfresh store保持もPASS。親が保持／置換の実画像を目視確認した。
- 実GUI専用trace66行に入力語・見出しの「対象」「対照」「対称」「大正」「taishou」が含まれないことも検査した。
  原本ログはFcitx／他アドオンの出力も含むため、全文の匿名性を保証するものではない。
- reviewでbridgeのHUP／send失敗等が無言だった診断上の不足を確認。Engine側にhideがないままhelperが消える場合を
  区別できるよう、同じopt-inでbridgeの固定reason／errno等だけを記録する最小追加も担当へ依頼した。

### 最終ソースの独立検証とRelease再受入

- 最終版で親のfull CTest **37/37 PASS（39.47s）**。
  `ctest-final.log`／`build-and-ctest-final.log` は中間logと別に保存した。
  新規lookup／close／reset／race／visible=true空候補の全customも通過し、単に失敗caseを外したものではない。
- 同じ最終buildのlifetime／同期化staleを各5回反復してPASS。専用traceにdisplay／retain／hideを確認、
  本文／commentの非漏洩、既定OFF、helper crash時の `component=bridge event=stop reason=hup` も検証した。
  `trace-lifetime-final.log`／`trace-disabled-final.log`／`trace-crash-final.log` を別名で保持。
- Bridgeへopt-inの固定metadata診断を追加。launch／socket／spawn／nonblock／HUP／ERR／send／queue／frame異常を区別し、
  本文・見出し・JSON・パスを出さない。reap方式・実行file／親dirの安全検査・上限を緩めない。
  全体frameの上限超過も無言で落とさず、optional featureをfail-closedにする。
- 診断fieldも整合させた。lookup actionを実request IDとして記録せず、hide送信成否をdetail kindとして偽装しない。
  詳細reply以外のkindは未該当値を用いる。理由は固定enum名、通常kind0のretainと異常時の終了を区別する。
- 親Pythonは **202/202 PASS（17.116s）**、readonly C suiteもPASS。
  担当の最終Qt OFFは32/32、ASan／UBSan detail14/14（`detect_leaks=0`）、lifetime／stale／新5modeの各10回、
  計70/70PASS。担当のlogは `/var/tmp/atok-detail-lifetime-coder-20261020-01/` にあり、親検証とは区別する。
- 全修正後に親が新規Release bundleを作り直した。最終配布物は
  **`/var/tmp/atok-detail-lifetime-parent-bundle-20261020-02/`**。
  - addon SHA256 `1e0ff816c38f17a2ef7667928c822b6d3c67e70d3a1777478f7c9c61de27bf97`
  - viewer `eba84e3f9537a4f697ea37d700cdf0332eabfa1b75628ab94ad8b1bbd7c16000`
  - worker `5768b3db6c363f9aea3c157e89ca75ed9b4034f2ab7efa4fb9f1acb0154495f7`
- この最終Release配布物を使い、拡張した実GUI受入をもう一度PASS。
  **`/var/tmp/atok-detail-lifetime-parent-gui-20261020-02/`**（result／inspect／wire／画面／Fcitx log）。
  対象／対照の正の対照、大正への移動時の実画像保持、対称への置換、表示と全移動後のfocus保持、
  commitは選択語「対称」だけ1回、Escape／実X focus lossでhide、private storeを保ったuninstallを検査した。
  初回kind0では窓を開かず、End後のキー解放でも表示を維持。GetDetail要求にCOMMIT／FORWARDはなく、設定Saveも送らない。
  最終専用trace68行にはEngine／Bridgeの両方があり、対象語・見出し・ローマ字列の非漏洩も再確認した。
- 仕様上の表示寿命を満たす修正と、再現時の切り分けに必要な診断を揃えた。
  VMのEnd直後の消失について、特定hideの実因果を採取して確定したという意味ではない。
  実KWin／native Wayland／XWayland／実ホームは未確認で、ホスト未導入・未commit／未push。
  利用者の再確認でまだ消える場合だけ、`docs/detail-window-desktop-test.md` の診断手順を使う。
- 最終 `git diff --check` はPASS。追記前REPORT先頭523304 bytesのSHA256も一致し、append-onlyを確認した。
  working-tree監査は既存の `docs/.gui-trial.md.swp` のみ拒否。swap／既存 `D AGENTS.md` は変更せず保持した。
## 2026-10-19 VM設定保存追試：空白文字設定がOK後に戻る（原因未確定）

VMのHEADは `a182f3f`。利用者は辞書終了修正について「動いてます」と報告。
続いて、入力・変換タブの入力補助ツリー「スペースキーで入力する空白文字」を
「常に半角」にしてOKを押しても、設定画面を再表示すると元に戻ると報告した。
この画面に「適用」はない。GUI操作は利用者が実施した。

- 稼働中worker PID12805と当初のPropertyAux PID16367の環境に
  `ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1` を確認。保存全体が無効という状態ではない。
- 利用者が設定画面を閉じた後、installed launcherを
  `ATOK_IPC_DIAG=1 python3 /usr/lib/x86_64-linux-gnu/atokx3/atokx3-tool.py
  --socket /run/user/1000/atokx3/aux.sock --owner-pid 12338 --tool propertyaux`
  で起動。Fcitx/workerの再起動や常設環境設定変更はしていない。
- 証跡: `/tmp/opencode/propertyaux-space-diag-20261019-01.log`。
  type11のSave `0x04200004`、追加保存 `0x04200008` / `0x04200009`、
  `0x0420000b`、最後のFinish `0x0420000a` はreplyとDONE code=0を受信した。
- `src/worker/main.c` のsaving==2は実LEの応答形状・token・status（1,0）を検査するが、
  個別設定値の読戻し一致までは検証しない。成功応答を空白設定の保存成功とは扱わない。
  現行bridgeの診断にはPropertyAuxの文字列payload（設定key/value）が含まれないため、
  「常に半角」の値が送信されたか・保存されたか・読戻されたかはこのログだけでは未確定。
  製品LEの保存不良と断定せず、対象key/valueの送信前後比較と読戻しの追加観測が必要。
- 利用者はこの診断起動でもOKを押し、再表示で値が戻ることを確認した。
  エージェントによる追加の設定変更・commit・pushはしていない。

## 2026-10-19 VM利用者報告：ATOK ON中にCtrl+C等が効かない（原因未確定）

利用者より、ATOKがONの間はCtrl+C等が効かず、IMEをOFFに戻す必要があると報告を受けた。
対象アプリ、入力経路（native Wayland／XWayland）、未確定文字・候補の有無、
Ctrl+C以外の個別キーについては未確認。エージェントによるGUI再現試験は未実施。

報告時のリポジトリHEADは `b7fe83e`。同版の撤去・再装着後も旧worker PID12805が
削除済み実行ファイルを実行していることを直前に確認し、Fcitx5再起動を依頼していた。
本症状が新workerで発生したかは未確認で、`b7fe83e` の回帰とは断定しない。

ソース確認（`b7fe83e`）:
- `src/fcitx5/keymap.cpp` はCtrl修飾をマッピング対象とし、Ctrl付き英字もLEへ送る経路がある。
- `src/fcitx5/engine.cpp` の `keyEvent` / `submitKey` は非同期要求としてキーを受理し、
  LEのFORWARD応答または非マップキーの順序付き転送でアプリへ返す構成。
- 責務はLEの消費／未処理判断と、コネクタの修飾キー変換・未処理キー返送にまたがる。
  Fcitx5本体の不具合、LEによる消費、コネクタによる取りこぼしのどれかは現時点で未確定。

開発側への調査依頼:
1. 未確定文字・候補がない状態でCtrl+C／V／X／Aを個別に確認し、IME OFF時と比較する。
   アプリ名と入力経路を記録し、端末のCtrl+C（割込み）とGUIのコピーを区別する。
2. keyCode／keyChar／modifiers、LEのCOMMIT／FORWARD／DONE、アプリ向け転送を追跡し、
   LEが消費したのか、修飾が誤変換されたのか、返送が失われたのかを切り分ける。
3. 変換中・候補表示中は別条件で検証する。ATOK固有のCtrlキー操作を壊さないよう、
   Ctrl付きキーの無条件素通しを修正方針として確定しない。

本追記は利用者報告とソース上の調査候補の記録であり、原因特定・修正・実機成功の証明ではない。

## 2026-10-20 VM実機報告：別窓用例が一瞬表示後に消える／表示寿命の仕様確認

利用者がFcitx設定の「同音語用例を別ウインドウに表示」を有効にし、候補窓でEndを押して実機確認。
別窓は一瞬表示するが、すぐ消える。対照として、別窓表示を無効にした場合は、通常の候補窓内に
用例が正しく出る単語「対象」で試しているとのこと。したがって少なくとも今回の再現では、
「対象」に用例データがないため表示されなかった、という説明では足りない。
アプリ名、native Wayland／XWaylandの別、End後の候補移動・キー列、画面/log採取は未実施。

報告時のソースは `bfe1035`（`feat: package and configure homonym detail window for desktop trials`）。
現在のソースを読むと、実測画面ログはないものの、表示が消える経路と、実機で求める表示寿命の差が分かる。

- `src/fcitx5/engine.cpp` の `keyEvent()` は各key pressで `invalidateDetail(true)` を呼び、viewerへhideを送る。
  その後のKey／Lookup transactionからdetail queryを行い、用例replyが返ればdisplayする。
- `src/worker/main.c:detail_reply()` は現在選択中候補に一致する用例があれば `kind=1`、なければ
  `kind=0` を返す。`engine.cpp` のGetDetail `Done` handlerは、対象ordinalの有効なkind=1 reply以外で
  `detailBridge_->hide(...)` を呼ぶ。
- よって「対象」は通常UIでは用例ありでも、別窓側のdetail exportが異なる状態／タイミングで
  kind=0を返す場合、先行display後のhideが送られる実装になっている。全キーpress時の先行hideもあり、
  実機でどのhideが今回の瞬間表示を消したかは未確定。journalにもdetail show/hide単位の診断は見つからない。
- 利用者が示した意図する仕様は次のとおり: (1) Endで一度表示した用例窓は候補窓を閉じるまで維持、
  (2) 用例のある候補へカーソル移動すれば表示内容を更新、(3) 用例のない候補へ移動しても直前の本文を維持。
  候補窓を閉じる／確定・取消し等のclose境界は開発側と具体化が必要。

開発側の次の調査・修正候補:
1. `display`／`hide` の送信理由とcomposition generation、候補ordinal、detail kindを個人データなしで
   診断可能にし、End press/release、Lookup、detail reply、focus/resetの順序を実機ログで確認。
2. 「表示中」状態をキーイベントごとの一時detail fetch状態から分離する。表示開始前の失敗は窓を出さず、
   表示後はkind=0や取得失敗で既存本文を消さず、kind=1の有効な新候補だけ内容を差し替える。
3. hideは候補窓close／確定／取消し／focus喪失など仕様上の終了条件へ限定し、候補変更操作で閉じない。
   sequence raceで旧detailが新候補を上書きしない世代検査は維持する。
4. 通常候補窓に用例が出る「対象」を正の対照として、別窓ON/OFF、End表示、用例あり候補間移動、
   用例なし候補への移動、候補窓close/確定/取消しを分けたnative WaylandとXWaylandの受入を追加。

本記録は利用者の実機報告とコード上の経路分析であり、特定hideの直接因果確定や修正済みの証明ではない。

## 2026-10-20 VM: 診断既定ON版で用例別窓のdisplay直後のfocus喪失を確認

### 導入と診断コード

- 土台は `investigation/installer-staging` の `433da6d`。表示寿命修正後も利用者が「対象」のEnd表示で
  窓が一瞬で消えると報告。消失後にひらがなから全角英数へ変わり、設定画面のOKで復旧するとの報告もある。
- KWin配下の仮想キーボードとしてFcitxを起動しているVM。診断環境変数を付けた手動起動では
  IM選択後も有効化できず、利用者が再ログインして復旧した。通常起動方式を維持するため、
  `ATOK_BUILD_TRACE_DETAIL=1` → CMake `ATOK_FCITX_TRACE_DETAIL_DEFAULT=ON` を追加。
- 通常buildの既定はOFF。診断buildでは環境変数なしで用例窓とlifecycle traceをONにする。
  `ATOK_FCITX_TRACE_DETAIL=1` でも両方ON、`ATOK_FCITX_TRACE_LIFECYCLE=1` は独立opt-inとして残す。
  lifecycleはactivate/deactivate/reset/destroyのevent type・session・tracked・focus・active・busy・frontend・
  epoch・resetPending・保留件数・clientUnfocusCommit・preeditのbyte数のみ。本文・キー値・窓タイトルは記録しない。
- coderへ実装を委譲し、親もDocker（network none、製品を使わないCTest）で通常／診断buildを独立検証。
  両方 **34/34 PASS**。初回は親が作ったscratchのgroup-write権限をhelper安全検査が拒否し11件FAIL。
  そのscratchだけ0700に直して再試験成功。安全検査は緩和していない。
- Release bundle: `/var/tmp/atok-detail-lifecycle-diagnostic-20261020-01/bundle/`。
  addon SHA256 `6c766381b46ef62ee2f385b19226bcc28047d3634f13a7461d68c8a85f7c4e6d`、
  viewer `eba84e3f9537a4f697ea37d700cdf0332eabfa1b75628ab94ad8b1bbd7c16000`、
  worker `5768b3db6c363f9aea3c157e89ca75ed9b4034f2ab7efa4fb9f1acb0154495f7`。
- 利用者の明示承認でVMの72ファイルを撤去・再導入。導入後のuninstall dry-runで72ファイル整合、
  addonの実配置hash一致を確認。ユーザーデータ・Fcitx profile保持、host packageやKWin設定変更なし。
  エージェントは今回の導入時にFcitxを停止せず、利用者が終了・再ログインして新addonをロードした。

### 実journalの抜粋（2026-10-20 JST、Fcitx PID 36536）

```text
11:53:53.291511 component=engine event=detail_reply reason=reply_received kind=1 request=16 session=1 generation=13 ordinal=1 ticket=13
11:53:53.291511 component=engine event=display reason=displayable kind=1 request=16 session=1 generation=13 ordinal=1 ticket=13 snapshot_valid=1 snapshot_visible=1 snapshot_focused=1 displayed=1
11:53:53.306924 component=lifecycle name=deactivate event=4100 session=1 tracked=1 focus=0 active=1 busy=0 frontend=wayland epoch=1 resetPending=0 deferredKeys=0 clientUnfocusCommit=1 preeditBytes=6
11:53:53.307913 component=engine event=hide reason=deactivate session=1 generation=14 ordinal=1 snapshot_valid=1 snapshot_visible=1 snapshot_focused=1 displayed=1
11:53:53.315111 component=lifecycle name=destroy event=4098 session=1 tracked=0 focus=0 active=0 busy=0 frontend=wayland epoch=2 resetPending=0 deferredKeys=0 clientUnfocusCommit=1 preeditBytes=0
11:53:53.315901 component=lifecycle name=activate event=4099 session=1 tracked=1 focus=1 active=0 busy=0 frontend=wayland epoch=2 resetPending=0 deferredKeys=0 clientUnfocusCommit=1 preeditBytes=0
```

上記は主要fieldの抜粋で、lifecycle時刻は埋込みFcitx時刻、他はjournal時刻。
原本はVMの `journalctl --user -b`／system journalにあり、Gitにはこの抜粋のみ収録。
先行の用例窓のみ診断版でも11:35:12.455398のdisplayから同12.472307のdeactivate hideを観測した。

### 判断と次の確認候補

- 今回の直接のhide契機はdeactivateで、その入口で追跡中Wayland InputContextのfocus=0。
  helper HUP／送信異常やkind=0による表示破棄を示す系列ではない。
- **後続destroyはtracked=0**。追跡中contextそのものの破棄・再作成とは断定できない。
  前の対話で「入力contextが破棄・再作成された」と説明した点は、この限定を付けて訂正した。
- 表示から約16msでfocusが失われるためviewerの表示時activation／KWinとのfocus連携が調査候補。
  因果は未確定。viewerの非focus・非activation指定を確認し、必要なら匿名context IDとviewerの
  show/activation/focus診断を追加して対応付ける。viewerだけXWaylandにする比較も未実施の候補。
- 入力文字種の実値はこのtraceにないため、全角英数への変化や設定OKとの関係は未確定。
  deactivate時hideを抑える修正は行っていない。実GUIでの改善・修正完了は主張しない。

## 2026-10-20 KWin／Waylandの用例窓focus喪失・非フォーカスsurfaceの修正試行

### 方針とRED

- 作業開始HEAD `62c5268`。利用者から修正試行と、必要な実機確認の手順提示を依頼された。
  既存 `D AGENTS.md`／swapは保持し、ホストのWayland／KWin／Fcitx起動設定を変更しない。
  Engineの正当なdeactivateを無視して表示だけ残す修正は行わない。
- 通常のxdg-toplevelとコンポジターのfocus方針が調査候補。Qt6.10.2の公開実装では
  `requestActivateOnShow()` がWindowDoesNotAcceptFocus等を検査する一方、アプリの非focus希望を
  コンポジターの新規toplevel focus方針へ一般に強制できるとは限らない。
  `raise()` もshell integrationによってno-op等になり得るため、単独で実機消失の原因と断定しない。
- 任意ビルドの修正候補として、native Waylandの用例viewerだけLayerShellQtを使い、
  `KeyboardInteractivityNone`／`activateOnShow=false` をsurfaceへ指定する方針をcoderへ委譲。
  通常Qt-onlyビルドは互換維持。XWaylandへの強制切替や、KWin window ruleの自動追加は行わない。
  LayerShellQtの公開Window APIとプロトコル実装はMCPで確認した。コンポジター側のkeyboard focusを
  受け取らない意図を明示できるが、今回の実KWinで解消したかは手動確認が必要。
- 親RED `tests/unit/test_detail_viewer_window.cpp` は、表示中の本文更新がZOrderChangeを発生させないことを検査。
  旧版は `show(); raise()` により `stacking.changes==0` のassertでFAILを確認した。
- 親のactual helper診断REDは、旧Release helperに `ATOK_FCITX_TRACE_DETAIL=1` を渡しても
  `component=viewer` がなく `missing metadata-only viewer diagnostics` でFAIL。
  `/var/tmp/atok-detail-wayland-passive-parent-20261020-01/` にchecker／失敗logを保存した。
  新診断も本文・見出し・キー値・token文字列・パスを出さず、既定OFFとする。
- Web検索・取得は利用者の指示以後、MCP `web-and-file` に限定した。
  参考: `https://github.com/KDE/layer-shell-qt`、
  `https://github.com/KDE/layer-shell-qt/blob/master/src/interfaces/window.h`、
  `https://github.com/KDE/layer-shell-qt/blob/master/src/qwaylandlayersurface.cpp`。
  製品バイナリの解析・製品資産のgit収録は行わない。

追記前のREPORT先頭545780 bytes、SHA256
`9621ea4b69a93fdd2b5da26dde64405c7a0a500cccfdfa6699fa15585d2570de` は保全する。

### coder実装と親独立検証（同一セッション）

- coderが `src/detail/viewer.cpp`／CMake／Dockerfile.detail／bundle builder／新規testを実装。
  Engine・worker・IPC・親REDは未変更を確認した。表示中の無条件 `show(); raise();` を除去し、
  初回／close後の再表示だけ `show()`。`ATOK_DETAIL_LAYER_SHELL=ON` のviewerだけnative Waylandで
  `zwlr_layer_shell_v1` advertiseをpublic Qt native interfaceで検査し、LayerTop／
  KeyboardInteractivityNone／activateOnShow=false／AnchorTop|Right／margin 12px／exclusiveZone 0を設定。
  protocol不在時はxdg-toplevelへfallbackせず窓を出さないfail-closed。通常ビルドはbackend=qt-toplevel従来。
- 親が独立再検証（`--network=none --read-only`、repo read-only mount、
  `/var/tmp/atok-detail-wayland-passive-parent-verify-20261020-01/`）:
  Qt ON／layer OFF CTest 39/39 PASS、Qt ON／layer ON 40/40 PASS（新規detail_viewer_layer_shell含む）、
  layer ON／診断既定ON 40/40 PASS。親trace checkerは旧baselineでRED→新viewerでGREEN
  （`parent-trace-green.log`。本文／見出し／token／environment漏洩なし、既定OFF／診断既定ON両方針PASS）。
  headless sway layer check PASS（`get_layer_surface(..., 2, "atok-detail-viewer")`、`set_keyboard_interactivity(0)`、
  sway treeにxdg-toplevelなし。host KWinではない）。
- Python単体 202/202 OK（`IIIMF_SOURCE_DIR` mount付き）。bundle builderはlayer指定+viewerなしでexit 2。
  workerは前回検証とバイト一致（SHA256 `5768b3db…`）、addon `95fce5bb…`、viewer通常 `e284145f…`／
  layer版 `1bf6c0cf…`。
- 実LE→installed Fcitx→実Qt(X11 Xvfb/openbox)受入 `check_installed_detail.py` が新default bundleでPASS
  （`/var/tmp/atok-detail-wayland-passive-parent-gui-20261020-01/`）。End後の0.7秒可視継続、focus非奪取、
  「対象」更新、「大正」保持、「対称」差替、確定／取消し／focus喪失でhide、uninstallでfresh store保持。
  native layer pathはこのX11受入の対象外で、native Wayland上のKWin確認は未実施（利用者手動）。
- `raise()`除去だけを実機消失の因果と断定はしない。layer対応compositorでのfocus保持もheadless swayの
  protocol観測までで、KWinのfocus policyの証明にはならない。

## 2026-10-20 利用者によるlayer版表示確認・KWin横配置連携調査

- 利用者は通常版について「やっぱり消えてしまう」、layer版について「2はちゃんと出た」と報告。
  layer方式の採用方向を確認した。ただし全入力経路・取消し後の文字種・倍率等の全受入完了とは扱わない。
  候補窓横への配置、最低限カーソルを避ける配置、および既存Fcitx候補コメントとの二重表示解消を希望。
- 利用者の依頼に従いMCP web-and-fileでFcitxとKWinの公開ソースを調査。
  KWin Plasma/6.5／6.6で入力メソッド窓の `inputMethod`、`frameGeometry` propertyを確認。
  Plasma/6.6ではinput-panel窓の登録とスクリプト側 `workspace.windowList()`、windowAdded／Removed、
  callDBusまでの経路を確認。KWin任意スクリプトで補正後の候補窓矩形をviewerへ伝える案には実現可能性がある。
  一般Wayland APIで他プロセスの窓座標を直接読めるという意味ではない。
- 詳細と参照先、実機probe条件は `docs/detail-window-kwin-placement.md`。
  ソース調査のみで、実機の候補窓識別・座標採取・横配置は未実施。ホスト設定変更・スクリプト導入は行っていない。
  inputMethodは仮想キーボード等も含むので単独の識別根拠には不十分。曖昧・未対応ならfallbackが必要。
  候補コメント抑制も今回の調査では未実装。

## 2026-10-20 KWin候補窓座標の一時probe・RED

- 作業開始HEAD `5fa6063`、ブランチ `feature/homonym-detail-window`。
  利用者からKWinで座標取得を試すためのprobe追加とcommitを依頼された。
  既存 `D AGENTS.md`／swapは保持し、host KWin／Fcitx設定変更・画面操作・パッケージ導入は行わない。
- 親が `tests/unit/test_kwin_candidate_probe.py` と実JSをmock workspaceで動かす
  `tests/probe/test_kwin_candidate_geometry.js` を追加。probe不存在で2件FAILのREDを
  `atok-x3-test:bookworm` のnetwork無効・repository read-only環境で確認した。
  保存先 `/var/tmp/atok-kwin-probe-parent-20261020-01/red.log`。
- RED仕様は既存窓／新規窓／破棄、非対象窓の非購読、矩形更新・同値抑制、非公開情報への非アクセス、
  負の原点・論理座標小数の保持、無効値を出力しないこと、自動停止後の全信号切断とイベント数制限。
  実装はcoderへ委譲。Nodeの試験依存はDocker内のみとし、hostへ導入しない。
- KWin Plasma/6.6公開sourceで、QJSEngine console extensionと `/Scripting/Script<id>` の
  一時script object登録、`loadScript`／`unloadScript` を確認。debugログの全体有効化を要求しない
  metadata-onlyのprobeとし、常設script install／Fcitx手動再起動／KWin reconfigureは行わない。
  参考: https://github.com/KDE/kwin/blob/Plasma/6.6/src/scripting/scripting.cpp 、
  https://github.com/KDE/kwin/blob/Plasma/6.6/src/scripting/scripting.h 。取得はMCP web-and-fileを使用。
- 追記前REPORT先頭552284 bytesのSHA256:
  `861487fa6c9bbe2109ab40890e1dc0bef6e823c1727894d25d5f582f03798927`。

- 親が既存入力系の回帰を独立実行。Qt viewer OFF構成をnetwork無効・repo read-only・UID1000の
  Dockerで新規buildし、CTest 34/34 PASS。
  `/var/tmp/atok-kwin-probe-parent-20261020-01/cxx-build-test.log`／`ctest.log` に保存。
  これは入力エンジン等の回帰であり、KWin scriptの実機動作を証明するものではない。

### 一時probe実装と親独立検証

- coder実装 `tools/probe/kwin_candidate_geometry.js` をreview。inputMethod=trueだけの矩形・公開真偽値を
  console.warnの `ATOK kwin-probe ` prefixで出力。タイトル・class・PID・候補本文は読まず、窓移動やfocus操作なし。
  初期列挙／追加／削除、同値抑制、invalid geometryの固定理由、自動停止120秒・512イベント・32窓上限を実装。
  自動停止は観測の停止であり、D-Bus script objectのunloadは利用者の後片付け手順で別途実施する。
- `tools/docker/Dockerfile.kwin-probe` でNodeを開発コンテナ内だけに導入。
  監査は今回のJS2ファイルとDockerfileだけを明示許可し、JS全般やbinaryの許可はしていない。
- 親が `atok-kwin-probe-test:bookworm` のnetwork無効・read-only・UID1000環境でsyntax check、
  実JSのNode mock、専用probe／監査／既存監査の12件を独立実行してすべてPASS。
  `/var/tmp/atok-kwin-probe-parent-20261020-01/probe-green.log`。
- 全Python回帰は従来の `atok-installed-gtk2:resolute`、IIIMF外部source読取専用、fresh tmpfsで
  209件成功（Nodeなしによるmockの1件skip、そのmockは上記専用imageで別途PASS）。`python.log` に保存。
  coderのbookworm全回帰で不足していた既存環境依存とは区別して再検証した。
- 手順書 `docs/kwin-candidate-geometry-probe.md` はload/run/unloadとログ採取、操作と期待結果を記載。
  親reviewでEndは用例を表示する操作（候補終了ではない）に修正し、画面端試験は入力先・カーソル位置を変えて再変換する手順へ補正。
  複数inputMethod窓のログには窓ごとのIDがないため一意対応できない制約も明記した。
- 実KWinへのload／操作は未実施。ATOK再インストールやFcitx再起動は不要。
  コード本体／installer／runtime設定／製品資産は変更しない。mainの先端も `9ab46e5` のまま。

## 2026-10-20 KWin実機: 用例表示に対応したinputMethod window geometry変化を観測

- 利用者が `feature/homonym-detail-window` の一時script `tools/probe/kwin_candidate_geometry.js` を
  KWinへload/runし、`journalctl --user -b -f -o short-precise` で `ATOK kwin-probe` を採取した。
  起動は22:07:32.189、startupは `windowList=ok`／windowAdded・Removed接続済／`inputMethod=available`／
  `timer=armed`、初期7窓中candidates=0。本文・タイトル・アプリ識別情報は記録されていない。
- 操作は「taishou入力→変換→候補窓表示→1ページ目の9番目まで移動→2番目へ戻る→Endで用例窓表示→Enterで確定」。
  利用者は、用例窓を出したのが22:07:45ごろ、Enter確定が22:07:46ごろとの時刻対応を確認した。
- 実ログの主要系列（JST、同じ行に複数eventが出る場合あり）:

```text
22:07:37.146810 window-added seq=1; geometry x=820 y=449 48x34; visible
22:07:37.737223 geometry 0x0; hidden=true; window-removed seq=6
22:07:39.957080 window-added seq=7; geometry x=846 y=449 79x274; visible
22:07:39.965473 geometry x=820 then x=846, same y/size
22:07:41.587860–22:07:44.037868 repeated x=820 ↔ 846; y=449, size=79x274
22:07:45.094080 geometry x=846 y=449 459x304
22:07:45.096977 geometry x=820 then x=846, size=459x304
22:07:45.840302 geometry x=820 then x=846, size=459x304
22:07:46.539474 geometry 0x0; hidden=true; window-removed seq=51
```

- よってEndで用例窓を出す操作と `79x274`→`459x304` のgeometry変化、Enter確定とhidden／removedの時刻が
  利用者操作と対応することを確認した。KWinが公開する `inputMethod=true` windowのgeometryを、用例表示に
  同期して観測できた。候補窓横配置の調査を進めるための有用な座標候補となる。
- ただし `inputMethod=true` はATOK候補窓の十分条件ではなく、probeは窓ごとの識別子を出力しない。
  `window-added` 後に別のadd/removeを挟まず矩形が変化しているが、459x304のwindowが候補窓か用例窓か、
  また2つのx座標を交互に報告する理由は未特定。geometryはKWinの論理frame座標で、Fcitx内部anchorや
  本文領域そのものではない。座標を使った配置実装・focus操作・KWin設定変更は今回行っていない。
- 実ログは上記の時刻・矩形・状態eventのみをGitへ要約収録。実機scriptは一時load/runであり、常設登録していない。
  利用者向け手順に従って最終的にunloadする（unload済みかはこの報告時点で未確認）。

## 2026-10-20 KWin実機報告の取込とprobe v2のRED

- 利用者の依頼で `origin/report/kwin-candidate-geometry-20261020` の `36ec2ac` を
  `feature/homonym-detail-window` へfast-forward。上の報告全文を保持し、mainには変更を加えない。
  既存の `D AGENTS.md` と `docs/.gui-trial.md.swp` は保持した。
- 実機の矩形変化は確認できたが、候補／用例の窓構成とx座標交互変化の原因は不明。
  追加probeでは実行内だけの窓連番 `windowId` と全イベントの経過時間 `elapsedMs` を導入し、
  同一窓の移動と複数窓の混在、破棄と再作成を切り分ける。座標を補正・平滑化せず、そのまま記録する。
- 親がJS mockへschema 2、初期窓2個の別ID、重複addの抑制、同じIDでの820→846→820の保持、
  state／remove／invalid geometryのID対応、削除後IDの非再利用、再実行時IDリセット、
  全イベントの有限・非負・非減少の経過時間を検証するREDを追加。
  network無効・repo read-only・UID1000の `atok-kwin-probe-test:bookworm` で
  旧schema 1のためFAILを確認。`/var/tmp/atok-kwin-probe-v2-parent-20261020-01/red.log`。
  実装はcoderへ委譲し、ホストKWin／Fcitxの操作・設定変更は行わない。
- この追記前REPORT先頭559116 bytesのSHA256:
  `8c4fc847d95fb4576397b0860aad33881e27d12f30b2765ac4bb91988a7d3163`。

- 既存Python回帰を、従来の `atok-installed-gtk2:resolute`、外部IIIMF source読取専用、
  fresh tmpfs・network無効・UID1000で実行し209件成功（Nodeなしによるmockの1件skip）。
  `/var/tmp/atok-kwin-probe-v2-parent-20261020-01/python.log`。
  この環境ではJS mockは走らないので、専用Node imageで別途検証する。
- layer版の既存回帰も親が独立実行。`atok-x3-fcitx5:detail-layer-qt6` のnetwork無効・
  repo read-only環境でviewer ON／layer-shell ONの新規buildとCTest 40/40 PASS。
  `layer-build-test.log`／`ctest.log` を同じ親証跡dirへ保存した。
  このbuild／単体試験は実KWinへのprobe loadや実GUIでの入力成功を示すものではない。

### probe v2実装と親独立検証

- coderが `tools/probe/kwin_candidate_geometry.js` をschema 2へ更新。
  初期窓を含む各追跡recordに実行内だけの正整数 `windowId` を一度割り当て、
  geometry／geometry-invalid／state／window-added／window-removedに付ける。
  重複addでは再採番・再出力せず、削除済み番号は再利用しない。KWinの内部ID等は読まない。
- 全イベント（startup／stopped含む）に `elapsedMs` を付ける。
  Date.now差分を有限・非負整数・非減少に補正し、時計の不正値・例外・後退では直前値を維持。
  壁時計の差分なので厳密な単調時計ではない。起動時に時計が取得できなければ経過値は0のままとする。
  座標値には平滑化やdebounceを行わず、既存の同値抑制・120秒・512event・32窓上限と監視解除を保持。
- 親が差分review後、network無効・read-only・UID1000・fresh tmpfsの専用Node imageで
  syntax check、補強済み実JS mock、probe／監査の12件を独立実行してすべてPASS。
  `/var/tmp/atok-kwin-probe-v2-parent-20261020-01/probe-green-01.log`。
  時計のNaN／Infinity／例外・後退、複数窓・初期窓・削除・再追加・event-limitのmetadataも検証した。
- 手順書を更新し、旧probeを先にunload、新版startupのschema 2を確認し、操作間に数秒おいて
  候補移動・End・Return・独立変換のEsc・画面端・入力経路別に試す手順を追加。
  同じwindowIdの矩形変化と別IDの混在を区別するが、ATOK候補の同定や各中間矩形の実描画は断定しない。
- 新版の実機loadは未実施。配置実装・viewer・Engine・installer・常設設定は変更していない。
  ホストのパッケージ導入・KWin／Fcitxの再起動・GUI操作も行っていない。

## 2026-10-20 KWin実機: probe v2で候補移動・用例表示のgeometry系列を識別

- 利用者がprobe v2を取得して再実行。ログprefix `ATOK kwin-probe`、schema 2。
  `windowId` はprobe実行内だけの匿名連番で、KWin内部IDや他のログとの恒久識別子ではない。
  `elapsedMs` とjournal時刻の両方を記録し、window lifecycleとgeometryを同じ追跡対象に対応付けられる。
- 操作は先の確認と同じ「taishou→変換→候補窓表示→1ページ目の9番目まで進む→2番目へ戻る→End→用例表示→Enter確定」。
  以前の22:07実測について、利用者はEndが22:07:45ごろ、Enterが22:07:46ごろとの対応を確認済み。
  今回の22:36ログも同じ順序で実施した測定として受領した。
- 今回のログ（JST）:

```text
22:36:08.689 windowId=1 added; geometry x=820 y=545 48x34; visible
22:36:08.813 windowId=1 geometry 0x0; hidden=true; removed
22:36:10.625 windowId=2 added; geometry x=846 y=545 79x274; visible
22:36:10.629–22:36:14.588 windowId=2 repeatedly alternates x=820 ↔ 846; y=545, size=79x274
22:36:15.568 windowId=2 geometry x=846 y=545 459x304
22:36:15.574 / 22:36:16.840 windowId=2 x alternates 820 ↔ 846; y=545, size=459x304
22:36:17.563 windowId=2 geometry 0x0; hidden=true; removed
22:36:23.662 windowId=3 added; geometry x=846 y=545 30x34; visible
22:36:24.834 windowId=3 geometry 0x0; hidden=true; removed
```

- 1ページ目の9番目まで移動し2番目へ戻した操作中、**同じ `windowId=2` が**幅79・高さ274、y=545を保ち、
  x=820と846を反復して報告した。利用者の操作順との対応から、このxの往復は候補移動によるgeometry更新と
  見るのが自然であり、前節に記した「原因未特定」から判断を更新する。ただし、各矢印入力と各x値の厳密な
  一対一対応、またKWinの内部でどの座標規則により二位置を選ぶかまではログだけでは確定しない。
- End操作に対応する時刻に、追跡中の同一 `windowId=2` が79x274から459x304へ拡大した。Enter確定後に
  0x0／hidden／removedとなった。この相関は、End後に同じ `inputMethod=true` と判定されたKWin windowの
  frameGeometryが変化し、Enterで消えることを示す。**これは対象アプリ上での操作との時刻相関であり、
  windowの役割や内部実装を単独で証明するものではない**。
- `windowId=1` の48x34、および操作後の `windowId=3` の30x34は別々の追跡lifecycle。現時点で役割は未同定。
  画面上のATOK候補窓／用例窓への対応づけは利用者操作の時刻を根拠にした暫定分類に留める。
- 調査上の更新: KWinが公開する同一windowの論理frame座標に、候補移動に伴うとみられるx切替と、End後の
  大きなgeometry変化が観測された。横配置の座標追従を実装する材料として有用だが、実装・配置制御・
  viewerへの座標受け渡しは未実施。複数monitor／scale、画面端、Wayland/XWayland別の確認もまだ必要。

## 2026-10-20 任意の横配置試験・単一画面制限とRED

- 作業開始HEAD `2a1d31c`、ブランチ `feature/homonym-detail-window`。
  実機報告 `origin/report/kwin-candidate-geometry-20261020` の `4a72bdf` をfast-forwardで取り込んだ。
  既存 `D AGENTS.md`／`docs/.gui-trial.md.swp` は保持し、mainは変更しない。
- 利用者は、任意有効化・右隣優先／左隣fallback・曖昧時固定配置・focus非操作という試験実装を了承。
  複数モニターはVMでは確認できないため、初版は単一画面限定とし、複数画面は固定へ戻す。
  複数モニター対応を実装済み・実機確認済みとは扱わない。
- 親が `tests/unit/test_detail_placement.cpp`、`test_detail_placement_contract.py` を追加。
  論理座標の右／左／上下補正・負原点・小数・不正値と、strictなgeometry JSONの1500ms leaseを契約化。
  missing header／実装ファイルでのREDをDockerで確認した。
- `tests/probe/test_kwin_detail_placement.js` は実sourceをprivate VMで実行し、
  単一visible対象、heartbeat、geometry burstの集約、複数窓の曖昧性、不明visibility、ゼロサイズ、
  削除時解放、ID非再利用、120秒停止、対象上限、他アプリ情報非参照と送信payload限定を検査するRED。
- `tests/integration/detail_placement_driver.cpp` と `check_detail_adjacent.py` を追加。
  private D-Busでfake KWin ownerと同UIDの非ownerを作り、private headless swayの実viewerで
  layer-shell margin更新を観測する試験。旧layer binaryでは受信口がないためREDを確認した。
  右隣／左隣／下端補正・非ownerがleaseを消せない・期限切れ固定・hide後の復活なし・surface再mapなし・
  keyboard interactivity=0・本文の非出力を検証する。実KWinを偽装してホストへ接続するものではない。
- 証跡 `/var/tmp/atok-detail-adjacent-parent-20261020-01/`:
  `red-python.log`／`red-policy.log`／`red-source.log`／`red-wire.log`。
  driver初回compileはコンテナの一時領域がread-onlyで失敗したため、そのログを保持し、
  fresh tmpfs追加後にcompile成功した。ホストへの依存導入はしていない。
- 実装はcoderへ委譲。viewer's backend以外の入力処理・本文IPC・候補寿命・候補コメントは変更しない方針。
  ソース確認ではKWinのcallDBusが文字列をasync method callへ渡せることと、開発コンテナの
  LayerShellQt public headerにanchors／margins setterがあることを確認した。
  KWin公開source取得はMCP web-and-fileを使用。製品資産の解析・コピーは行っていない。
- この追記前REPORT先頭566395 bytesのSHA256:
  `b3f8a434b2c638467e65b66d05e6006ae000b140ad27addbdd3101f92b54a6bc`。

- LayerShellQt公開sourceをMCP web-and-fileで追加確認。
  `src/interfaces/window.cpp` のsetterは同値なら何もせず、変更時にsignalを出す。
  Plasma/6.6の `src/qwaylandlayersurface.cpp` ではanchors／margins変更をWayland要求へ渡すが、
  そのsetter自身にはwl_surface.commitがない。
  親wire試験はmarginの要求だけでなく、同じsurfaceの後続commitまで確認する契約にした。
  位置更新のためにshow／raise／surface再作成を使う回避はしない。
  参照: https://github.com/KDE/layer-shell-qt/blob/master/src/interfaces/window.cpp 、
  https://github.com/KDE/layer-shell-qt/blob/Plasma/6.6/src/qwaylandlayersurface.cpp 。

- KWin Plasma/6.6の `src/dbusinterface.cpp` は `QDBusConnection::sessionBus()` 上で
  `org.kde.KWin` を登録する。前記 `Script::callDBus()` も同じsessionBusから送信するため、
  新受信口が要求する「KWinの現在のbus ownerから来た通知」という条件には公開source上の根拠がある。
  取得はMCP web-and-file。実機でこの経路が動くことの確認とは区別する。
  参照: https://github.com/KDE/kwin/blob/Plasma/6.6/src/dbusinterface.cpp 。

### 初回実装レビューと追加RED

- 初回coderはfeature CTest 43/43、通常Qt 39/39、layer 40/40、専用Python15件、private wire、
  feature bundle Release build成功を報告。証跡 `/var/tmp/atok-detail-adjacent-coder-20261020-01/`。
  これはcoderの検証報告であり、親独立検証や実KWinでの受入とは区別する。
- 親reviewで、一時sourceの120秒停止がDate.nowの進行だけに依存している点を発見。
  壁時計が凍結・後退してheartbeatや送信上限も進まない場合に、監視が期限を越えて続く。
  Node fixtureへ壁時計凍結・後退を追加し、`red-source-clock.log` でFAILを確認した。
  geometry field getterの例外をinactiveにする検査も追加し、生例外文字列を出さないことを要求した。
- viewer診断の定数 `source=1` は匿名windowIdと紛らわしく、受信windowIdも破棄されていた。
  有効leaseと同じ寿命の匿名ID getterをpolicy契約へ追加し、`red-source-id.log` でcompile FAILを確認。
  callback／診断にもIDと候補矩形・work bounds・配置marginを通すこととした。KWin内部IDではない。
- 現在のKWin ownerの確認をcached watcherだけに依存しないよう、500ms上限のdaemonへの照会で
  通知時のowner一致も検査する補強を依頼した。同UIDでも非ownerのclear／refreshは引き続き拒否する。
  これらの実装修正は別coderへ追加REDを渡して委譲。親自身では実装しない。
- 親wire fixtureも補強。非ownerの不正JSONがleaseを消せないこと、trusted不正JSONが固定へ戻るが
  本文寿命は変えないこと、非ownerのvalid JSONが期限を延長できないことを観測し、
  不正packetに含むsentinel文字列もviewer診断へ出ないことを確認する契約とした。

### フォローアップ実装と親独立最終検証

- 追加REDを受けたcoderが停止期限・property例外・匿名ID診断・owner再確認を修正。
  単発QTimerの120秒deadlineとsample tick上限、全timer停止と信号切断を実装した。
  壁時計凍結／後退でも観測は終わり、不正geometry getterはinactiveへ戻る。
  診断のwindow_idはscript実行内の匿名連番であり、KWin内部IDやアプリ識別子ではない。
  証跡 `/var/tmp/atok-detail-adjacent-followup-coder-20261020-01/`。
- 親が最終sourceからDocker内で新規buildし、独立で以下を確認した。
  - Qt通常版 CTest **39/39**、layer版 **40/40**、横配置版 **43/43**。
  - Python全体 **212件成功、2件skip**。Nodeがないimageで両mockがskipになるため、
    専用Node imageでplacement／従来probe／audit契約 **10件成功**、両実source mockもPASS。
  - private D-Bus＋headless swayの実viewerで **wire試験PASS**。
    右→左／下端補正のset_marginと同一surfaceのcommit、非ownerのclear／refresh拒否、
    trusted不正JSONで固定への復帰、期限切れ復帰、hide後の非復活、surface作成1回、
    keyboard interactivity=0、秘密sentinel非出力を確認した。
  - 横配置Release／診断既定ONを `BUILD_TESTING=OFF` で別途新規buildし、同じwire試験PASS。
    trace privacyはDebug既定OFF／Release既定ONの双方でenv未指定・0・1の3条件がPASS。
  - coderのRelease＋test有効時は既存test_detail_model.cppのNDEBUG下unused変数で失敗したため、
    単体試験はassertが有効なDebugで実行した。Release製品targetのbuild成功とは区別する。
- 親証跡 `/var/tmp/atok-detail-adjacent-parent-20261020-01/`:
  `normal-build-test.log`、`layer-build-test.log`、`feature-build-test-wire.log`、`green-wire/`、
  `release-build-wire.log`、`release-wire/`、`python-regression-final.log`、`node-audit-03.log`。
  Node試験初回はmodule名の誤指定、次回はtmpfs不足で失敗したログも保持し、修正した試験環境で再実行した。
- working-tree全体のauditは既存の `docs/.gui-trial.md.swp` のbinary判定で失敗する。
  利用者のswapを削除せず、taskの変更／新規source・文書だけをprivateコンテナの一時Git indexへ
  コピーして同じauditを実行し成功（`task-source-audit.log`）。元のGit indexは変更していない。
  `git diff --check` と追記前REPORTの566395 bytesのSHA256不変も確認した。
- 新手順 `docs/detail-window-adjacent-trial.md` に、明示build flags、旧viewerからの切替、
  個別script runとunload、単一画面での通常／右端／下端・候補移動・End・確定／取消し／focus喪失、
  prefix限定journal採取、復旧を記載した。入力先のWayland／XWaylandとviewer backendは区別する。
- **実KWinでの横配置・focus保持の受入は未実施**。複数モニターの隣接配置は未実装・未検証で、
  runtimeの複数画面検出時は従来の右上固定。VMで複数モニター試験を要求しない。
  候補コメントの二重表示抑制も別作業のまま。ホストへの導入・設定操作・手動Fcitx再起動は行っていない。

## 2026-10-21 横配置の実機報告と候補ページ切替の不具合

- HEAD `86e0ed9`、ブランチ `feature/homonym-detail-window`。既存AGENTS.md削除とswapは保持。
- 利用者は実KWinで候補窓横への表示成功を報告。続いて、右端で左へ切替／下端補正はOK、
  確定／取消し／別アプリ移動で用例窓が閉じて入力が続くこともOKと報告した。
  一方、同一ページ内は本文を保持するが、ページ切替後は最後に表示した用例のまま更新が止まり、
  Fcitx候補側の用例も消え、Endでも再表示しないと報告した。入力先のfrontendやページ送り操作は未確認。
  この結果を横配置全体・全frontendの受入完了とは扱わない。
- コード確認: `src/host/atok_adapter.c` の新ページ処理は `clear_homonyms()` を呼び、
  同関数はword／note cacheとhomonym_visibleを消す。workerのDetailReplyと候補コメントは
  共にこのcache／flagへ依存する。ただし実製品のページ切替時の通知順序・再通知条件は未観測であり、
  ここが根本原因だとはまだ断定しない。stale本文の再利用を許す修正やfocus処理の回避は行っていない。
- 親が実LE→installed Fcitx→Qtの既存受入へページ往復検査を追加。
  用例あり候補「対称」でPageDown→PageUpし、既知の「対象」へ戻ってDetailReplyがkind1へ復帰し、
  本文も対象の画像へ更新されることを要求する。ページ送り中は既存窓の保持・focus非奪取も検査する。
- 実行証跡 `/var/tmp/atok-detail-pagination-parent-red-20261021-01/`。
  network none／fresh store／製品read-onlyでstage／起動後、入力entryをcompileするDocker execが、
  ホストruncの `/tmp/runc-process...` 作成時に `no space left on device` で失敗した。
  `/tmp` は7.7GiBのtmpfsが100%、`/var/tmp` のディスクには169GiB空き。
  **症状のRED再現には到達していない**。元の一時ファイルやホスト設定は変更せず、試験コンテナは終了済み。
  空き確保後にfreshな証跡directoryで再試験する必要がある。実装・commit・pushはこの調査では行っていない。

- 利用者の補足: 症状が出るページ送りは **Space連打**。PageDownや候補窓ボタンではない。
  再現fixtureをSpaceで候補を順に進め、各snapshotの選択変化を待って次ページ到達を確認するよう変更した。
  復帰確認はPageUp→既知の用例あり候補のままとし、発症操作とは区別する。
  この補足後の容量確認でも `/tmp` は100%。再現試験の実行・不具合原因の確定はまだできていない。

### 一時領域の退避とSpace改ページのRED再現

- 利用者が完了・main統合済み開発データの削除、および `/var/tmp` 利用を許可した。
  削除でなく退避を選び、`/tmp/opencode/installer-main-port-final-20261015` と
  `/tmp/opencode/installed-gtk2-parent-review-20261016` の2directoryを
  `/var/tmp/atok-tmp-archive-20261021-01/` へ移した。通常ファイルのサイズ／SHA256とsymlink先を前後照合し一致。
  manifestも同退避directoryへ保存し、元の2パスは退避先へのsymlinkとして保持した。
  移動前に稼働Docker containerのmountと非重複であることを確認した。他の証跡・製品原本・設定は変更しない。
  `/tmp` に約578MiBの空きができた。最初のhere-documentコマンドは満杯の一時ファイル作成で実行前に失敗し、
  一時ファイル不要のpython `-c` で同じ限定退避操作を実行した。開発依存のホスト導入はない。
- 次のfresh実行 `/var/tmp/atok-detail-pagination-parent-red-20261021-02/` では、
  実LE→installed Fcitx→Qtの従来の表示／用例あり差替／用例なし保持まで成功。
  Spaceで次ページへ進み窓の保持も確認したが、PageUpとUpでordinal1「対象」へ戻った後、
  `known detailed candidate recovers after pagination` のDetailReply kind1復帰待ちがtimeoutとなった。
  **入力試験まで到達した真のRED**。初回01の環境障害とは区別する。
  network none／製品mount read-only／fresh store／private Docker Xvfb+openboxの隔離条件を維持し、
  ホストのKWinや入力設定には接続していない。終了時に試験containerも停止済み。
- この親REDをcoderへ渡し、製品通知順序を確認した上での最小修正と単体・実LE回帰を依頼した。
  stale用例を別compositionへ再利用するような単純cache保持や、focus／横配置の変更は行わない方針。

- 親がRED02のworker frameを本文なしのmetadataだけで独立確認。
  request24はDetailReply `(version=1,kind=1,ordinal=4)`。Spaceを順に進め、request37で
  Snapshot `ordinal=10,page_start=9,visible=1`、request38はDetailReply `(1,0,0)`。
  PageUpのrequest39でSnapshot `ordinal=1,page_start=0,visible=1` へ復帰したが、
  request40もDetailReply `(1,0,0)` だった。候補UIは閉じておらず詳細要求も発行されているため、
  この再現ではviewerの位置処理や要求未送信ではなく、workerが返す用例状態まで問題を絞れた。
  製品本文・raw payload・画像は外部のprivate証跡に保持し、リポジトリへはコピーしていない。

- 再発防止のため、稼働containerのmountから参照されない過去の `installed-dicut-*` 36directoryも
  同じ `/var/tmp/atok-tmp-archive-20261021-01/` へ追加退避した。通常ファイル／symlink／directory以外の
  special fileがあれば停止する条件とし、各treeの移動前後manifest（全通常ファイルのサイズ／SHA256とsymlink先）を
  照合して一致。元パスはsymlinkで保持し、証跡・隔離storeを捨てず、製品原本や実ホームには触れていない。
  退避後 `/tmp` は使用3.8GiB・空き3.9GiB（50%）、`/var/tmp` のディスク空き164GiB。
  新しい試験証跡とbuild出力は引き続き `/var/tmp` に置く。

### ページ切替cache修正・独立GREEN

- coderが実LEの通知順を確認し、ページ更新 `0x81101003` 時に用例cacheと表示状態を消す処理が原因と判断。
  LEは前ページへ戻った際にも用例payload `0x88100003` を再送しないため、kind0のままになっていた。
  `src/host/atok_adapter.c` はページ更新でowned cacheを保持するよう変更し、現候補との完全一致条件は維持。
  明示の用例hide／候補hide、commit、preedit完了、focus喪失、session破棄でcacheを破棄する。
  Engine／viewer／横配置／IPC形式は変更せず、GetDetailの読取り専用性も維持した。
- coderがadapter／workerのsynthetic回帰を追加。非一致のページでは用例を返さず、
  元の語へ戻ればkind1に復帰すること、終了境界後はcacheが残らないことを検査する。
  初回coder証跡 `/var/tmp/atok-detail-pagination-coder-20261021-01/`。
- 親reviewでworker fixtureのheap候補上書きによるリークを発見し、test-only修正を別coderへ依頼。
  さらに親 `ASAN_OPTIONS=detect_leaks=1` で空コメントbuffer上書きの2byte leakをRED確認し、
  coderが上書き前解放とowned cleanupを補正。productionの追加変更はない。
- 親が最終workerをDocker内でsourceから独立buildし、拡張した実LE受入を実行。
  `/var/tmp/atok-detail-pagination-parent-green-20261021-01/` で **PASS**。
  Space次ページ→前ページ→ordinal1のkind1復帰と往復前後の画像一致を確認した。
  追加のEnd2回toggleでも両押下のfresh DetailReplyを待ち、元の本文への復帰と画像一致を確認。
  候補移動中の窓保持・focus非奪取・確定／取消し／focus喪失終了・uninstall時の隔離store保持もPASS。
- 親の最終回帰証跡 `/var/tmp/atok-detail-pagination-parent-verify-20261021-01/`:
  `worker-build.log`、`native-regression-final.log`、`feature-ctest.log`、`python-final.log`。
  adapter通常／ASan・UBSan、readonly/native-scope/bitmask/edict/detail worker/dispatch回帰、
  detail workerのASan・UBSan＋LeakSanitizerがPASS。横配置feature CTest **43/43**、Python **212件成功（2skip）**。
  native-regression初回はコンテナpasswd fixture不足、02は上記2byte leakで失敗し、最終runで両方解消した。
  過去ログは上書きしていない。全build・native試験はDocker内、実LE試験はnetwork none・製品read-only・
  fresh store・private Xvfb/openboxのみで、実ホームやホスト入力設定へは接続していない。
- **実KWin／native Wayland／XWaylandでの修正後追試は未実施**。
  新bundle導入後はworkerを切り替える必要があり、viewer設定OFF／ONだけでは不十分。
  利用者による通常ログアウト／ログイン後のSpace改ページ往復・End・終了操作を手順へ追記した。
  手動 `fcitx5 -r` は使わない。ホスト導入・commit・pushは本修正の検証中には行っていない。

### 2026-10-21 用例別窓への一本化・候補注釈の保持

- 利用者が `522e9b7` の実環境での解消を確認。その後、用例一本化／1秒自動表示／電子辞典接続の順を指定し、
  今回は一本化のみを依頼した。候補注釈の有無が候補窓から分からずEndが必要という問題も報告されたが、
  その取得・表示タイミング改善は今回に混ぜない。
- 親がadapter synthetic testを更新し、意味・用例表示中でも元の候補注釈が返る契約をRED確認。
  `/var/tmp/atok-detail-unify-parent-20261021-01/adapter-red.log`。旧実装は候補注釈を用例で上書きして失敗。
  cache保持・payload所有・invalid更新のatomicityの既存検査は直接homonym cacheへ移して維持した。
- 実装はcoderへ委譲。`src/host/atok_adapter.c` の `atok_adapter_comment()` からhomonym上書き7行のみ除去。
  BasicAux pageの注釈はそのまま返す。空注釈の用例による補完もしない。
  用例cache／語の完全一致検査／GET_DETAIL／別窓／End／focus・終了境界には変更なし。
  別窓OFF・未build・失敗時も用例を標準コメントへ戻さず、表示経路を一本にする。
- 親が実LE probeへ、kind1本文がSNAPSHOT候補commentsへ混入しない検査を追加。
  旧worker（`522e9b7`）では `/var/tmp/atok-detail-unify-parent-red-20261021-01/` で
  `homonym explanation duplicated into Fcitx candidate annotations` の **RED** を確認した。
  sourceからDocker内で独立buildした新workerで同一probeを実行し、
  `/var/tmp/atok-detail-unify-parent-green-20261021-01/` が **PASS**。
  用例本文は別窓へ届き、候補commentsには混ざらない。本文更新／用例なし保持／Space改ページ往復／
  End2回／focus非奪取／確定・取消し・focus喪失終了／隔離store保持の既存受入も成功した。
- 独立回帰は `/var/tmp/atok-detail-unify-parent-20261021-01/`:
  `native-build.log` のadapter通常／ASan・UBSan、readonly C suite（detail worker／dispatchを含む）がPASS。
  `feature-ctest.log` は横配置feature **43/43**、`python.log` は **212件成功（2skip）**。
  全build／単体はDocker、実LEはprivate Xvfb/openbox・network none・製品read-only・fresh store。
  製品本文・画像・payloadをrepoへコピーせず、ホストGUIや設定も操作していない。
- README／IPC仕様／設計書を新しい分離仕様へ更新し、実機追試手順も追加。
  候補注釈保持はsyntheticで確認済みだが、実KWin上の既知の注釈付き語は利用者による追試が必要。
  **1秒自動表示・注釈の事前表示・電子辞典の本番接続は未実装**。未commit・未push・ホスト未導入。

### 2026-10-21 横配置を手動試験から自動管理へ移す依頼

- 利用者が再導入だけでは固定配置へ戻ることを報告。一時scriptの手動起動と120秒停止の仕様を説明したところ、
  手動操作を不要にして横配置を普段使いにするよう依頼された。「固定配置へ戻して実験終了」との意味ではなく、
  「自動で横表示」であることを選択肢で確認した。既存の検証用実装は将来の複数画面試験向けに保持する。
- 親が `test_detail_placement_managed_contract.py` を追加し、自動管理クラスのbuild／viewer統合の不足でREDを確認。
  `/var/tmp/atok-detail-placement-managed-parent-20261021-01/contract-red.log`。
  同じtestで既存probeの120秒deadlineと送信上限の保持も検査する。手動probeのNode mockは独立PASS
  (`manual-probe-node.log`)。実装はcoderへ委譲した。
- MCP web-and-fileでKWin公開実装を確認（master、2026-10-21取得）:
  https://raw.githubusercontent.com/KDE/kwin/master/src/scripting/scripting.cpp と同directoryの `scripting.h`。
  `/Scripting` の `loadScript(filePath, pluginName)` は整数IDを返し、`/Scripting/Script{id}` のrunが実行する。
  runは非同期ファイル読取り後に遅延DBus応答を返すため、投入した一時ファイルはrun完了まで保持する必要がある。
  `unloadScript(pluginName)` はdeleteLaterであり、trueの応答だけではその場で完全に削除された保証にならない。
  既存nameの衝突時loadは-1。この知見をcoderへ共有し、owner世代・非同期終了・削除確認の安全性を求めた。
- 方針は、有限寿命の既存scriptをviewerが期限前に自動更新すること。script自体の停止上限を外さず、
  viewer異常終了後に監視だけが無期限に残るのを避ける。自分が起動したinstanceのみを清掃し、
  他script／KWin設定／ログイン時自動起動設定は操作しない。複数画面の固定fallbackと1500ms leaseも維持する。

### 自動管理の実装・独立回帰

- coderが `PlacementScript` を追加。既存JSをQt resourceへ埋め込み、0600のQTemporaryFileをrun応答まで保持する。
  全RPCは有限timeout付き非同期で、同一UIDのKWin unique ownerを宛先にする。owner世代をepochで区別する。
  約100秒でnonce名の自己instanceだけをunloadし、isScriptLoadedのfalse確認後に再loadする。
  同時instanceの並走は避け、失敗時は回数・待機時間を区切って再試行する。
  本来の受信認証・geometry lease・単一画面の配置計算は変更していない。
- viewer統合はnative Wayland layer backendかつreceiver endpoint登録成功後だけ。
  X11／offscreen／通常Qt／feature OFFでは起動しない。`ATOK_DETAIL_KWIN_AUTOSTART=0` で手動probeに戻せる。
  probeの実処理・120秒deadline・送信上限を維持し、コメントだけを共用仕様に更新。
  qrcだけをrepository監査の具体path allowlistへ追加し、bundle案内の手動起動必須文も更新した。
- 親reviewで一時unload拒否後にpollだけになり永遠に更新しない問題を発見し、fake KWinで拒否1回を入れるRED追加。
  `unload-retry-red.log`。coderがunload再試行を実装しGREEN化した。
  続いてstop/start後に同じownerだと再開しない問題を親 `restart-red.log` でRED確認。
  別coderが再開処理とunload完了時の一時ファイル回収を補正した。
- 親はmock D-Bus fixtureにKWin名の喪失・再取得、初期不在からの遅延起動も追加してPASSを確認。
  `--real-duration` ではproductionの100秒timerを短縮せず125秒待ち、reload済みでactive instanceがあることを検査。
  `feature-final-02.log` は最終 **CTest44/44＋実時間125秒継続＋短縮timerの拒否回復／停止再開／owner再接続がPASS**。
  先行 `real-duration-01.log` も成功。最終全試験と125秒試験を同じbinaryで実行した。
- 親証跡は `/var/tmp/atok-detail-placement-managed-parent-20261021-01/`。
  `normal-ctest.log` 通常Qt39/39、`python-final.log` Python215件成功（2skip）、
  `manual-probe-node.log` 既存Node mock成功。`release-wire-final.log` は最終Release buildとprivate sway／busの
  横配置／期限切れ／不正sender／metadata privacy回帰に成功した。
  wire初回はdriver executable名の誤り、02はruntime imageにswayが無い環境障害、開発imageの03は成功。
  `feature-final.log` ではPython並行実行中に既存の `detail_lifetime_lookup` のcommit-hide待ちが1回失敗した。
  その後の同一binary・直列 `feature-final-02.log` は44件成功。失敗ログは保持し、テストは弱めていない。
- 自動管理のmockは終了時にunloadが送信されることを検査するが、終了後の非同期処理完了を保証する試験ではない。
  異常終了時もscriptの実行は最長120秒の独立deadlineで止まる一方、KWin内objectが残る可能性はある。
  owner世代のguardは実装済みだが、全遅延reply／timeout raceを専用試験で網羅したわけではない。
  **実KWinでの自動起動・更新、複数モニターの横配置は未検証**。利用者の実機追試と分離する。
  新版導入後はviewer切替だけで通常のscript手動操作は不要。旧手動probeだけ既知名で一度unloadする。
  ホスト導入・設定変更・commit・pushは行っていない。全build／試験はnetwork noneのDockerとprivate bus/display。
- 親が一時Git indexへ今回の明示したsource／docsだけを反映し、Docker内でrepository監査を実行。
  `audit.log` は764件のregular UTF8 textを承認し、binary／archive／製品assetなしでPASS。
  本来のindexにはstageしておらず、既存の `D AGENTS.md` と `docs/.gui-trial.md.swp` は変更・取込みしていない。

## 2026-10-21 選択後1秒の自動表示・候補の用例有無表示

- 利用者が自動横配置 `f5ddd25` の実機動作を確認。mainへの履歴整理は電子辞典接続後に行うこととし、
  次にEnd不要の自動表示を依頼した。初回表示も別用例への更新も、候補選択後1秒待つことを明示。
  本家で用例または電子辞典がある候補の右端に出る `>` も、実現可能なら追加したいとの要望。
- 作業開始時HEAD `f5ddd25`、branch `feature/homonym-detail-window`。
  既存の `D AGENTS.md` と `docs/.gui-trial.md.swp` は引き続き変更しない。
- 親は実装を行わず `test_detail_lifetime_engine --auto-delay` を追加し、旧即時queryで
  `automatic detail displayed before one second` のREDを確認した。
  `/var/tmp/atok-detail-auto-parent-20261021-01/auto-red.log`。初回・更新両方の下限、更新中の本文保持を検査する。
  続いて更新待ち600ms後の再入力で静止時間をやり直す検査を追加した。
- 親は実LE checkerへ `--automatic` を追加。初回Endを送らず650ms時点で未表示、以後表示を要求する。
  別用例候補への移動後も650msまで前の画像と一致し、以後更新することを検査。
  既存の用例なし保持／Space改ページ／End明示切替／確定／取消し／focus喪失も引き続き検査する。
- 旧addonとworkerに対して `--automatic` を実行し、fresh storeの実LE→installed Fcitx→Qtで
  初回End無し表示が15秒timeoutするREDを確認。
  `/var/tmp/atok-detail-auto-real-red-20261021-02/result.json` はhost home/displayともfalse、fresh_store true。
  01はexternal path指定誤りによるmount失敗で、機能REDではない。いずれも保存し上書きしていない。
- timer実装・回帰はcoder、LEの狭い非toggle取得操作と `>` の候補属性の特定はdisassemblerへ委譲。
  自動End注入、readonly GET_DETAILの副作用化、注釈や全候補への推測 `>` 付与は行わない方針。
  候補選択はLEの反転選択を対象とし、公開Fcitx APIに通知がないpointer hoverとの同一視はしない。
- 親がMCP web-and-fileでFcitx 5.1.19の公開実装を再確認:
  https://raw.githubusercontent.com/fcitx/fcitx5/5.1.19/src/lib/fcitx/candidatelist.h と
  https://raw.githubusercontent.com/fcitx/fcitx5/5.1.19/src/ui/classic/inputwindow.cpp 。
  CandidateWordはtext／comment／番号のcustomLabelを持つが、行右端専用suffixを持たない。
  ClassicUIはlabel→text→commentを並べ、hoverは内部hoverIndexだけを変更している。
  候補属性が特定できればcomment末尾等の右側マーク表示は可能だが、全行の窓右端への整列と
  pointer hover選択を公開addon APIだけで実現したとは主張できない。
- Fcitx側のtimerだけを1秒へ変更した中間版も親が実LEで検証した。
  `/var/tmp/atok-detail-auto-timeronly-red-20261021-01/result.json` は初回表示timeout。
  合成mockの `--auto-delay` は初回・更新・600ms後の再入力による再計時を2.85秒でPASSしたが、
  それだけでは実LEからの自動取得を実現できないことを分離して確認した。GET_DETAILはcache読取りのまま。
  取得要求の解析を継続し、実LE受入前に完了と扱わない。
- Fcitx側coderは1秒timerとauto-delay／heartbeatのCTest登録を実装。
  親は同candidate再操作の600ms後再計時と、無操作2.2秒間のheartbeatによる再display防止も検査した。
  `auto-stability.log` はそれぞれ5回ずつ成功。単独試験の初回 `auto-repeat.log` は/tmp/opencode未作成による
  mkdtemp失敗で、runner側にprivate directoryを作ることで `auto-repeat-02.log` で5回成功した。
- 旧regression fixtureは即時GETを仮定していたため、中間全試験ではlookup／race／empty等が失敗した。
  別coderへREDを渡し、mockの実受信markerでGETがin-flightになったことを確認してから新入力やcloseを行うよう修正。
  close-pendingは30msで閉じ、GET未発行のまま予約取消しを確認する別モードとして登録した。
  reset用fixtureが周期heartbeatのStateまで誤って候補を消す問題も、Focus→Stateバリアと区別して修正。
  既存のstale discard／kind0保持／empty close／commit単一性のassertは保持した。
- 親追加heartbeat試験の初回 `auto-heartbeat.log` はアプリcommitがhelper記録より先に届く既存raceで失敗した。
  親はhelper pipe記録の到着を最大500msだけ待機するようfixtureを補正し、hide必須assertは維持した。
  `auto-heartbeat-02.log` が成功。以後のtimer repeatも安定した。
- 親の独立 `feature-timing-final.log` は **47/47、75.10秒で成功**。
  Python baseline215件（2skip）、adapter baseline、nativeworker baselineのDocker buildも成功。
  coder側の別Python試験にはtmpfs等の環境障害報告があったが、親の成功ログと混ぜず、成功として数えない。
- **未完了のblockerはLEからのEnd無し初回取得と候補 `>` metadata**。
  disassemblerへ解析を依頼中で、まず狭い非toggle取得要求を優先し、候補属性は次段へ分割するよう範囲を狭めた。
  親とcoderによる逆解析代行・推測AUX送信・End自動注入は行っていない。
  この中間版のホスト導入・commit・pushは行わず、実LE `--automatic` がGREENになるまで完成と扱わない。

### 非toggle取得要求の静的解析結果を受領

- disassemblerの結果 `/var/tmp/atok-detail-auto-analysis-20261021-01/FINDINGS.md` を受領。
  BasicAuxの静止timerはclient側にあり、満了時にSET `0x81001001` のevt14・arg0を送る。
  LEの分岐は `SetHomonymStatus(3,0)` で、End/cycleのevt15／18とは区別される。
  この専用要求を使うこと自体には静的根拠が得られたが、状態設定単通で即本文がpushされるかは未実証。
- 純正timer値はhover350ms・選択静止1500ms・窓reset既定1000msと複合しているとの結果。
  今回は利用者が明示した**1000ms**をconnector仕様にする。純正も一律1秒であるとは主張しない。
- producerのpage属性はints[10+i]がHomonymIDで、clientのmode bit0の元となる。
  電子辞典は別GET `0x81201002`→応答`0x81301006`からmode bit1を得るという先取り結果。
  正確なGET shapeとbounds・候補対応付けは、別disassemblerの新しい限定タスクへ分割した。
- coderへ、外部診断workerだけでevt14を単通・再送し、本文push／GET_DETAIL応答と
  COMMIT／FORWARDなし・preedit／選択／候補内容不変を検査するよう委譲した。
  本番実装や汎用AUX受付の拡張はまだ行わず、readonly GET_DETAILの仕様も維持する。

### 専用取得の実測・1500msへの仕様変更・候補マーク

- coderの外部診断 `/var/tmp/atok-detail-auto-ensure-coder-20261021-01/run-01/result.json` を親が確認。
  初期はkind0、固定evt14の後にkind1・ordinal2「対照」を取得。再送でもstate_same true／hide false。
  前候補「対象」への対応、用例なし「大正」のkind0も確認している。製品readonly・network none・fresh store。
  本番にはENSURE_DETAIL18を別立てで実装し、GET_DETAIL17はcache read-onlyのまま維持した。
- 18はschema1＋期待ordinalだけの狭い要求で、normal role・focused／visible・page整合を検査。
  固定のBasicAux SET evt14のみを生成し、任意index／event／文字列はclientへ公開しない。
  初回に表示状態を準備しておき、Fcitxの静止timer満了で17を読む。新入力／終了でticketを無効化する。
  workerは18中のCOMMIT／FORWARDを転送せずE_STATEとし、前後の入力状態も照合する。
  親がfault注入でCOMMIT／FORWARD抑止・ordinal変化の拒否・古いordinalでhost未呼出しを追加検査した。
- 1秒版はcoderが実LE GREENを得たが、利用者が純正timerの値を知り、無理に1秒固定せず流用できる仕様を使うよう変更を依頼。
  純正GTKtimerそのものはFcitxから使えない点を説明し、**選択静止1500ms**をFcitx側に引き継ぐこととした。
  hover350msは通知APIがなく対象外、窓reset1000msは表示遅延やfocus喪失後のclose猶予へ転用しない。
- 親は合成試験を1400ms未満表示禁止／1500ms以降表示へ変更し、旧1秒版の早期表示REDを
  `native1500-red.log` で確認してcoderへ渡した。実LE checkerも1150ms時点の未表示／本文不変を検査するよう変更。
  coderが待機時間とfixture budgetを整合し、in-flight reply取消／timer待機取消の区別は維持した。
  Fcitx event timerのaccuracy=0は既定のcoalescing遅延を許すため、accuracy=1にして静止deadlineを明確にした。
- 親の1500ms初回試験01は、coder buildのinstall pathsが/usr/localだったためaddon未検出の環境障害。
  /usrの正規pathsで独立buildし直した02 `/var/tmp/atok-detail-native-delay-parent-green-20261021-02/result.json` はPASS。
  失敗01は保存し、timer機能のREDや成功件数へ数えない。
- 候補属性の追加解析は `/var/tmp/atok-detail-availability-analysis-20261021-01/FINDINGS.md`。
  HomonymIDはBasicAux ints[10+i]の非zeroのみで判定し、符号や全体のints[9]では判定しない。
  親が負のopaque ID・範囲外・ページ置換の契約REDを作成し、coderがadapterへowned bool配列を追加した。
  新Snapshotは従来の8整数・text・feedback・commentsを維持し、末尾にschema2/count/flagsを追加。
  新clientは旧形式も受理し、未知bit・count不整合等は拒否。旧clientは新末尾を拒否するため同版更新が必要。
- Fcitx表示時だけ元注釈へ `>` を追加し、候補text／wire comments／commit値を変更しない。
  純正はmode bit0/bit1でXPMを選ぶことも特定された（前解析のCandStr4Disp帰属は訂正された）。
  ただし電子辞典有無GET `0x81201002` は候補ごとの実エンジン通信を伴うため、今回は本番へ追加せず
  電子辞典接続と一緒に次段へ分ける。マークなしを電子辞典も存在しないという断言には使わない。

### 最終の親独立検証（1500ms・用例マーク版）

- `/var/tmp/atok-detail-auto-parent-20261021-01/final-ctest.log`: **47/47 PASS**。
  `final-python.log`: **215件・2skipで成功**（coder側の一部除外runではなく、親が全対象を再実行）。
  `final-native.log`: adapter通常／ASan／UBSan＋32bit worker build成功。
  `final-dispatch-sanitized.log`: COMMIT／FORWARD fault抑止、選択変化拒否を含むASan／UBSan成功。
  `final-release-wire.log`: Release buildとprivate sway／busの横配置・不正sender・lease・privacy回帰成功。
  `final-audit.log`: tracked source監査PASS。製品asset／binaryをrepositoryへ追加していない。
- 同じ親build addon／workerで `--automatic --require-example-markers` を実行。
  `/var/tmp/atok-detail-auto-marker-parent-green-20261021-01/result.json` は **pass=true**、
  automatic_end_free=true、example_markers_verified=true、host_home/display=false、fresh_store=true。
  初回prepare18前に対象／対照のflagあり・大正flagなしを検査し、1150ms時点の初回未表示・更新前本文不変、
  End注入なし、実用例表示／更新、用例なし保持、Space改ページ往復、手動End切替、commit対象1回、取消し／focus離脱、
  uninstall後のstore保持まで確認した。親がdetail-screen.pngで3候補の `>` と大正のマークなしも目視した。
- これはprivate Xvfb/openboxのGTK2 XIM入力＋Qt X11の成功であり、実KWin／native Waylandでの今回の自動表示成功ではない。
  導入・実機入力は利用者が手動で行う。同版addon／workerを導入した後に通常再ログインし、End無しで約1.5秒待つ。
  未commit・未push・ホスト未導入。既存D AGENTS.mdとswapは変更／取込みしていない。

## 2026-10-21 初回待機・表示後即時更新・幅半減の追試

- 親reviewで、`detailEnsureSent_` は初回ensure開始時点でtrueとなるため初回待機を短絡し得ると指摘された。即時予約条件を `detailDisplayed_` だけに限定し、ensureSentでは初回待機を短絡しないよう修正した。初回表示1500ms、同一選択再操作による予約restart、表示済み更新即時、新変換後の初回待機をheadless lifetime fixtureで検証する。
- `closePendingMode` は初回timer取消に置き換え、キャンセルから1800ms以上観測。初回GETの受信markerと、表示本文が出ないことを確認する。表示済み本文保持、close境界・遅延reply・heartbeat回帰を削除していない。
- Viewerは280x420、最小180x220。見出しlabelだけfont-bold、PlainText／折返しを維持し、辞典comboの長文が横幅を押し広げないよう最小幅を制約した。電子辞典本番接続は対象外。
- Docker隔離のDebug CTest **47/47 PASS**（`/tmp/opencode/atok-detail-immediate-coder-20261021-01/full-ctest-final.log`）、auto-delay／heartbeat各5連続PASS（`auto-repeat.log`）。Python unit **215件・2skip PASS**（`python-final.log`）。
- Release build成功。Release CTestは46/47 PASSだが `detail_engine_stale` が `commit did not hide detail window` で失敗し、直列5回再試験でも再現した（`release-safe.log`）。このRelease失敗は未解決であり、Release suite全体の成功とは扱わない。最終ビルドでRelease viewer/window／acceptance／placement／private DBus tests **6/6 PASS**（`release-targeted-final.log`）。長いheading・辞典名でも幅280を保持する。
  private headless swayでQt Wayland viewerの実layer-shell display wireを確認（`private-sway.log`、backend=layer、layer protocol/shell=1、visible=1・active=0、viewer=280x420）。
- 実LE隔離試験 `--automatic --require-example-markers` はPASS、最終証跡 `/var/tmp/atok-detail-immediate-real-green-20261021-02`（同条件の先行passは`-01`）。初回表示、表示済み更新、用例なし保持、終了境界、fresh store保持を確認。これはprivate Xvfb/openbox＋Qt X11であり、**実KWin／native Waylandは未確認**。電子辞典本番通信も未実施。
- HEADは作業開始時 `648f63a`。未commit／未push、ホスト未導入。既存 `D AGENTS.md` と `docs/.gui-trial.md.swp` は保護して保持。

### 追記訂正: 最終Release回帰

- 上記のRelease CTest 46/47は途中経過。原因は `detail_engine_stale` fixtureがcommit直後のhideを、最初のキー入力から数えた固定3秒で制限していたため。stale応答待ち／新入力の経過時間を含んでいたので、計測開始を実際のcommit要求時点へ移し、hide assertion自体と3秒許容値は維持した。
- 修正版fixtureでDocker Debug CTest **47/47 PASS**（`debug-final-02.log`）、Docker Release CTest **47/47 PASS**（`release-final-02.log`）。Python **215件・2skip PASS**、auto-delay／heartbeat各5連続PASS。前段のRelease failureは解消済み。

### 追記: 初回ensureと即時化条件の訂正

- 初回予約の即時化条件に `detailEnsureSent_` を含めた中間版では、ENSURE_DETAILの完了後に初回GETが1500ms deadlineを待たず、auto-delay／heartbeat fixtureが `automatic detail displayed before native selection delay` で失敗した。原因はensure完了を「既に表示済み」と誤認していたこと。
- 条件を `detailDisplayed_` のみに限定。ensureの送信・完了は初回待機を短絡しない。表示済み窓の更新だけ待機なしで予約し、close後の新変換は初回待機へ戻る。初回再操作の予約restart、新変換後の初回表示、初回pending timer cancelもfixtureで確認。Debug／Release CTest各47/47、auto-delay／heartbeat各5連続、実LE隔離checkerは上記の最終証跡どおりPASS。

### 親の独立最終確認

- 親がソースから独立再buildし、Docker CTest **47/47 PASS**。ログ `/tmp/opencode/atok-detail-immediate-20261021-01/parent-green.log`。
- 同buildのaddon／viewerと変更不要の既存workerで、`--automatic --require-example-markers` の実LE受入を再実行しPASS。
  `/tmp/opencode/atok-detail-immediate-parent-real-20261021-01/result.json` は automatic_end_free／example_markers_verified／store保持がtrue。
  初回1150ms未表示、表示後更新500ms以内、用例なし保持・改ページ往復・確定／取消し／focus離脱を確認。
  親が同ディレクトリの `detail-screen.png` で幅縮小と候補句「対照」の太字を目視した。
- ホスト未導入・未commit・未push。実KWinでの縮小後の横配置は利用者の手動確認が必要。
## 2026-10-21 用例マーク字形訂正

- 利用者が最新版の実環境動作を「OK動いた」と確認。表示用例マークをASCII `>` から `▶`（U+25B6）へ訂正した。
- 電子辞典マークは `＞`（U+FF1E）、両方ある場合は `▶＞`。電子辞典接続とmetadata bit追加は次段仕様に留め、今回は実装しない。
- 独立した表示確認用テストは `tests/fcitx5/test_client.cpp` の候補comment assertion。実測はDocker隔離CTestを通して記録する。
## 2026-10-21 電子辞典タブ統合の進捗（実機GUI受入待ち）

- 既存のpassive 280x420 viewerへ「用例」＋最大10件の電子辞典タブを統合。path identityで設定／初期metadata順を保持し、長い名前は省略、タブ領域は非スクロール・窓幅固定。Endは循環する次タブ移動に置換。
- 元候補コメントは常時表示し、用例 `▶`／電子辞典 `＞`／両方 `▶＞` のmarkerを使う。表示・切替・読取はcandidate text、commit、preeditを変更しない。初回1500ms、表示済み更新即時、詳細なしなら本文全体とtabsを保持、close／commit／cancel／focus喪失でhide、focus stealなし。
- readonly GET_DETAIL(17)維持。新要求19／応答108で電子辞典情報収集、20は固定内部BasicAux可否判定。通常role・ordinal/page/sequence/state検査と異常出力抑止を維持。restricted ATOK markupは資源・network・リンク起動なし。
- 確認済み: offscreen 11タブ geometry 280/180、mixed plain homonym/restricted-markup protocol C++。adapter ASanと既存回帰。Python 215件・2 skip。readonly C32 full suite `/tmp/opencode/atok-edict-unit-fixtures-20261021-01/readonly.log` PASS。
- 実LEはfresh private store、製品read-only、networkなしで19/20を検証。津の駅名321 UTF-16単位・漢字266単位。`/tmp/opencode/atok-edict-tabs-parent-20261021-01/real-green-03/result.log`。別の実LE→実Engine→DetailBridge→capture helper `/tmp/opencode/atok-edict-tabs-parent-20261021-01/real-engine/result.log` で初回遅延、End三回目の次タブ、非forward Returnを確認。これは実Qt GUI／KWinではない。aen hashはreal-green-02で期待値 `79850fc96c91b5baa81e42e88a5ffa0feb113030f854b7c9079a028e6241f831` と不変。
- RED記録は `/tmp/opencode/atok-edict-tabs-parent-20261021-01/tabs-baseline-red.log`（QTabBarなし、rc134）、`dictionary-engine-red.log`（query19なし、rc134）、`real-red/result.log`（unknown19）。中間の `/real-green/result.log` は初回host gate E5で失敗し、公開helper利用に修正した後の`real-green-02`がGREEN。失敗記録は機能成功数に含めない。
- 最終 full CTest／frontend確認は未完了で、完了扱いしない。ホスト未導入、未commit、未push。実KWin/native WaylandとXWaylandは利用者が別々に手動確認する。viewer設定OFF/ONのみではworkerは更新されないため通常logout/login。`fcitx5 -r`不使用。履歴整理は辞典統合受入まで保留。既存 `D AGENTS.md` と `docs/.gui-trial.md.swp` は維持。

## 2026-10-21 電子辞典タブ統合の最終独立検証（隔離）

- 親がcoder成果を独立再buildし、Debug full CTest **50/50 PASS**（`/tmp/opencode/atok-edict-tabs-parent-20261021-01/full-suite-final.log`、83.22秒。以下の相対pathは同directory配下）。Releaseは`-O2 -UNDEBUG`かつassertionを残した構成でfull **50/50 PASS**（`release-suite-02.log`、82.95秒）。Release初回buildは警告をエラーとして停止し（`release-suite.log`）、fixtureのchecked write修正後に再実行した。この初回失敗は成功件数へ含めない。
- Pythonは**216件・2skip PASS**（`python-final-02.log`）。既存adapter回帰（`adapter-regressions.log`）、readonly C32 suite（`readonly-final-02.log`）、新electronic adapter／collection／session可否のASan/UBSan（`electronic-asan-final-02.log`）もPASS。32bit worker `final-worker-04/atok-worker` のSHA256は`783824524ecdff9b0a788558ce56fd35f5309977eae9223ed58235fddd08d087`。
- 最終実LE回帰で、辞典evt17がLE mode 4へ切り替わり後続の同音語更新を止める不具合を発見した。REDは`real-homonym-continuity/result.log`で、対象kind1の後にselection対照がkind0となった。worker 19の処理後に固定homonym ensure 14を成功・安全なerror経路とも復元し、GET17はreadonlyのまま、Endは送らない。`real-homonym-green/result.log`は初回18を一度だけ、17対象、19収集、20可否、対照選択後のkind1を新規18／Endなしで確認した。`real-dictionaries-final/result.log`は実LE 19+20で両辞典（津: 駅名321 UTF-16 units、漢字266 units、Endなし、入力不変）を確認した。
- 実LE→実Engine→DetailBridge→captureは`real-engine-final/result.log`でPASS。実`＞`マーカー、初回1500ms、End3回で次タブ、forwardなし、Return津のみを確認した。続くcapture→実Qt viewerのoffscreen replayは`real-capture-viewer-final-02.log`で両本文・次タブ・hide・資源取得なしを確認した。profile aen hashは`79850fc96c91b5baa81e42e88a5ffa0feb113030f854b7c9079a028e6241f831`でreal-engine-finalと一致する。
- 実LE試験はnetworkなし、製品mount読取専用、fresh private store、製品のコピーのみのtest storeを使用し、実ホームへ接続していない。空のfresh storeでは辞典なしの空結果と通常commitがPASS（`real-nohit-02/result.log`）。Python clientの要求19に対する応答108のrouting欠落は`python-client-red.log`でRED確認後に修正し、上記full PythonでPASSした。
- タブ名は収まる場合はfull名を保持し、overflow時だけcompactする。RED `title-adaptive-red.log`の後、full Qt回帰でGREEN。full名はtooltipで示す。`tests/unit/test_electronic_capture_viewer.cpp`はstandalone外部引数の任意試験で製品本文を埋め込まない。`tests/fcitx5/test_electronic_real_engine.cpp`はprivate socketを要する任意試験で自動CTestには含めない。
- 上記は隔離した実LEとoffscreen viewerの検証であり、実Qt X11 GUIのjoint受入、実KWin、native Waylandデスクトップの確認ではない。実機では利用者が`docs/detail-window-desktop-test.md`に沿って経路別に確認する。ホスト未導入・未commit・未push、既存履歴の整理は未実施。HEADは`6667cdc`（`feature/homonym-detail-window`）で、既存の`D AGENTS.md`と`docs/.gui-trial.md.swp`は保持した。辞典統合の利用者受入後に履歴整理を行う。
- 本節より前の「最終 full CTest／frontend確認は未完了」「Python 215件」等の途中記録は当時の状態であり、最終状況は本節の50/50・216件・実LE continuity PASSで置き換える。過去の記録自体は削除しない。

## 2026-10-21 BasicAux電子辞典metadata空欄によるworker終了の修正

- 実デスクトップ報告で、電子辞典metadata BasicAux `0x8c100003` が adapter `entry-empty` で拒否され、LE host wrapperが unsupported/invalid instructionとしてfail-fastする経路を確認した（元の調査報告 `electronic-dictionary-worker-failure-20261021.md`）。この報告は空欄がnameかpathか、どのslotか、製品側で省略可能かを確定していない。欠落値の補完や仕様の推測は行わない。
- adapterは既存のpayload layout/count、UTF-16・上限・surrogate検査、選択序数、enabled flag検査を維持。well-formed empty name/pathは元slot位置で保持し、当該slotの実効enabledをfalseにする。空placeholderはduplicate identityとして比較しない。同名で別の非空pathを持つentryは受理するが、非空duplicate pathはLE reorder後のidentityが曖昧なため従来どおり拒否する。
- workerはname/pathいずれかが空またはraw disabledのslotを返信しない。欠けたpathをselect/restoreに送信しない。開始時の選択pathが空なら復元操作を省き、cache bodyを別slotへ流用しない。一方、開始時に存在した非空pathが処理中に見失われた場合は従来どおりqueryを失敗させ、状態不整合を隠さない。全slot不完全時はcount 0の応答を返し、固定homonym ensure 14を復元する。
- RED→GREEN: `adapter-red.log` は各4 empty fieldの合成adapter回帰でabort、`host-red.log` は実 `le_host.c` wrapperを通したcallback後、通常commit前にexit 9。新 `tests/unit/test_electronic_empty_host.c` は同じ4 fieldすべてについてwrapperが生存し、後続commitを1回処理することを検証し、`tests/unit/test_readonly_fop.sh` に32-bitとして登録した。adapter回帰には選択中slot、全空、同名別path、非空duplicate path拒否、10件上限も追加した。collection回帰は不完全slotの有効な別辞典出力、元slot id、空path選択なし、全空のcount 0とensure復元を検証する。
- 親独立検証はhost C32 `host-green.log`、host ASan/UBSan `host-asan-green.log`、readonly C32 suite `readonly-parent.log`、Debug full CTest **50/50** `ctest.log`、Python **216件・2skip PASS** `python.log`、worker build `worker-build-parent.log` がPASS。coder側で最新ソースのreadonly C32を再実行し `readonly-coder-final-02.log` もPASS。coder worker build `worker-build-coder-final.log` のSHA256は`4ce233fd694522cb74e22512143522f9ba334452a3538331a48ffc0b123a491f`。adapter／collection native ASan/UBSan（LeakSanitizer無効）は個別実行PASS（`adapter-sanitizer-final.log`, `collection-sanitizer-final.log`）。そのcoder側のLeakSanitizer有効実行ではruntime `DEADLYSIGNAL`となった試行があるが、これは後の最終独立実行で解消・再検証された。
- 最終独立確認: readonly C32 suite PASS（`readonly-parent-final.log`）、Debug CTest **50/50・83.69s**（`ctest.log`）、Release `-O2 -UNDEBUG` CTest **50/50・83.92s**（`ctest-release.log`）。電子辞典adapter／collection／availability／empty-hostのnative ASan/UBSanは既定LeakSanitizer有効で4件すべてPASS（`asan-parent-final.log`）。
- 親の実LE隔離試験では既知の有効な辞典2件（津: 321 UTF-16 units、単漢字: 266 units、入力不変）および辞典照会後のhomonym continuityがPASS（`real-dictionaries/result.log`, `real-homonyms/result.log`）。これらはnetworkなし・製品read-only・fresh/copied test store条件であり、報告された空欄callbackを実LEが発行することや、実desktopでの入力表示を再確認したものではない。空欄の実LE意味と実desktop再検証は未確認。
- 全証跡は `/tmp/opencode/atok-edict-empty-20261021-01/`。検証時点ではproduct install、host設定変更、commit、pushなし。利用者の指示により修正・回帰・reportを合わせてcommit予定。既存 `D AGENTS.md` と `docs/.gui-trial.md.swp` は保持。
## 2026-10-21 電子辞典・詳細表示の内容非公開診断（原因未確定）

- 利用者報告: crashfixed後もdictionary markerが見える、homonym-only tabとなる場合があり、「津」では詳細windowが表示されない。既存shared-engine logsではEnsure/Queryの後kind=0で表示されない例とkind=1で表示される例がある。これは辞典返信件数を示す値ではなく、同音語detail kindのままである。報告から障害原因や修正との関連は確定していない。
- 今回は内容非公開の診断だけを追加した。adapterは opt-in時にslot index、name_empty/path_empty、raw enabled、effective usableを出す。workerはdictionary query成功のmetadata count/emitted（ゼロ出力を含む）または固定failure stageを記録する。Engine traceは別schemaで辞典reply entry count、error code、Done、reply missing、stale/fallback/displayをrequest/session/ordinal/ticket/current-valid metadataとともに記録し、既存のkindを流用しない。payload、name/path、その長さ、本文、候補文字列はログしない。
- 通常workerは `ATOK_ELECTRONIC_DIAG=1` または既存の広い `ATOK_IPC_DIAG=1` の明示opt-inで狭い診断を有効化する。`ATOK_BUILD_TRACE_DETAIL=1` のdiagnostic bundleはaddon detail traceとともにworker/adapterの狭い診断をcompile-defaultで含む。installed native workerの環境継承は親環境から行われるため、通常Fcitx起動前だけの環境設定に依存しないbundle経路を用意した。同版addon/workerを導入して通常logout/loginする必要があり、`fcitx5 -r` は案内しない。通常bundleは診断offのまま。
- 一回の手動採取は [手順書](detail-window-desktop-test.md) から `python3 tools/probe/collect_electronic_detail.py --commit` を実行する。GUI操作は利用者が行う。runnerはjournal生行を保存せずallowlistで再構成したログと固定観察だけを一意なprivate reportへ書き、今回生成した2ファイルだけをcommitする。pushしない。0診断行／journal error／未記録GUI結果はPASSではない。
- 試験: readonly C32 suite PASS (`/tmp/opencode/atok-edict-diagnostics-20261021-01/green-readonly-c32.log`)、diagnostic-default worker build PASS (`worker-build-diagnostic.log`)、engine diagnostic build PASS (`engine-build-final.log`)、detail-engine関連CTest **10/10 PASS** (`engine-ctest-final.log`)、report runner tests **4/4 PASS** (`report-tests.log`)。親full CTestの先行試行は実装中の `traceDictionary` signature/call mismatchでcompile error (`parent-ctest.log`)、修正後にengine targetをbuildしてfocused testsを再実行した。最初のnative ASan/UBSan実行は `AddressSanitizer:DEADLYSIGNAL` (`asan-native.log`)。再試行ではelectronic adapter/diagnostics/collection/availabilityの4 fixtureがASan/UBSan・既定LeakSanitizer有効でPASS (`asan-native-4.log`)。
- 実LE/GUIでの手動再現や受入は本作業では実施していない。empty name/path handlingとこの症状の関係は仮説のままであり、診断結果が得られるまでバグ修正を断定しない。

## 2026-10-21 空の電子辞典名を既知DRT headerから復元

- 直前節の「診断のみ／修正を断定しない」は、その節を記録した時点の状況。後続の実報告 `docs/evidence/electronic-detail-runs/20261021T102259Z-76968b8b` ではslot 0/1の両辞典で通知nameが空、path非空、raw enabled=1、adapter effective enabled=0、worker emitted=0を確認した。したがって今回の事象でname/pathのどちらが空か、対象slotが何かは既に明確である。LEがdesktopでなぜ空名を通知するかは確定していない。
- 訂正disassembler結果 `/tmp/opencode/atok-edict-title-overlay-analysis-20261021-01/FINDINGS.md` は、BasicAux `0x8c100003` のnameが`DRMIF_GetDicTitle`ではなく`DRMIF_GetDicType` out2経由であること、DRT header正式名がraw offset `0x40`からの最大64 CP932 byte・NUL終端であることを確認した。header signatureは`DRT\0`@0、`ATOK`@8、サイズ128以上。別の初回分析ファイルには誤りがあるため根拠に使わない。固定値`0x19890222`にも依存しない。
- 実装はworkerが固定prefix `/opt/atokx3/share/systemdic/` の下だけを読み、basenameを既存profile validator同様のASCII集合に制限する。component walkとleaf openで`O_NOFOLLOW`を使い、leafはregular file・size>=128を要求して先頭128 bytesだけをpreadする。CP932変換はiconvのstrict modeで、transliteration/ignore/replacementを行わない。unsafe path、symlink、FIFO、directory、短いheader、magic不一致、不正CP932、制御文字等はそのslotのみ省略する。製品バイナリ・辞書は変更しない。
- parent test-only host wrapper `/tmp/opencode/atok-edict-empty-name-20261021-01/empty_name_host.c` は、実host callbackの電子辞典metadata nameだけを各回空にし、LE product binaryやbodyをpatchしない。同じread-only/no-network/fresh isolated two-dictionary test storeで、baseline workerは`injected-red/worker.log`のname_empty=1/path=0/raw=1/effective=0、count=2/emitted=0となり、checkerは失敗（`injected-red/result.log`）。修正版workerでは同じ空通知のままcount=2/emitted=2、正式名と本文321/266 UTF-16 units、Endなし・入力不変、および再収集がPASS（`injected-green/worker.log`, `injected-green/result.log`）。この試験はLE名をhost callbackで故意に空にしたものであり、実desktopでの空通知原因やnative GUI受入を証明しない。
- 親最終独立確認: readonly C32 suite PASS（`parent-readonly-final.log`）、Debug CTest **50/50・83.03秒**（`parent-ctest-final.log`）、Python **220件・2skip PASS・21.423秒**（`parent-python-final.log`）、通常およびdiagnostic-defaultの32-bit worker builds PASS（`parent-worker-builds-final.log`）。adapter／diagnostics／collection／availability／empty-host／title／title-readerの7 fixtureがASan/UBSan・既定LeakSanitizer有効でPASS（`parent-asan-final.log`）。reader fixtureは空のprivate tmpfsをfixed prefixへmountした場合だけ実行し、同C32 security fixtureもPASS（`reader-first.log`）。最終試験には親が追加した「2名とも欠落し復元成功」「復元失敗はcount 0で安全終了」のcollection assertionsも含む。
- 実LE＋実host callbackのTEST-ONLY metadata-name injection隔離試験は、同じ空name通知のまま正式名と両本文を復元し、Endなし・入力不変・再収集をPASSした（`injected-green/result.log`）。この試験、自動suiteの成功とも実desktop native経路でLEがなぜ空nameを返すかの証明ではない。実KWin/native Wayland/XWayland GUI受入も未実施。host install・設定変更・pushなし。親が最終review後に修正・tests・docsをcommit予定であり、本作業ではcommitしない。既存 `D AGENTS.md` と `docs/.gui-trial.md.swp` は保持する。

## 2026-10-21 同音語BasicAux可変行数の修正（親独立GREEN、実GUIのみ保留）

- disassemblerの既存調査 `/tmp/opencode/atok-combined-detail-20261021-01/analysis/FINDINGS.md` により、producerは`T`語に対して整数`[5+2T, T+Σnᵢ, 0x88100003, 0, T, nᵢ..., IDᵢ...]`、文字列を`(wordᵢ, lineᵢ...)`の順に発行することを確認した。従来の`8+T`／`3T`仮定は、`8+T=5+2T`かつ`3T=T+Σnᵢ`となるT=3・全語2行の場合だけ偶然一致する。したがって旧実装の「3語で動作」は一般則ではなく、代（T=2）等を拒否して実LEでworker failureになっていた。利用者報告の取込元は`9fb9be7`を`6fae0eb`へcherry-pickしたもので、sanitized evidenceは保持する。
- adapterの`homonyms()`を厳密な可変arity parserへ変更。整数・文字列の正確なcount、非負行数、UTF-16 encoding/pointer/size、各本文と改行込みaggregateの32768単位上限を検証し、全owned copyを一時領域へ作成してからcacheを一括更新する。malformed/OOM時は旧cacheを変更せず、有効なT=0（5 integers・0 strings）だけをclear通知として受理する。IDはopaque u32（負値含む）として扱う。語数上限9は既存adapter配列のlocal capacityであり、製品側の上限を意味しない。
- 既存T=1 synthetic fixture `{9,3,...,2,2,2,ID}` はproducer上あり得ないため `{7,3,...,2,ID}` とcallback count 7へ訂正した。新規layout境界（T=1..9、0/1/3行、nᵢ INT_MAX、T INT_MAX、不足count、late不正encoding、aggregate overflow、clear）と実host fail-fast回復fixtureをreadonly C suiteへ登録した。既存の通常候補comment・availability・保持detail・focus/lifecycle・event14復元は変更していない。
- 親独立GREEN: 実LE `green/result.log` は実際の「だい」→「代」で18/17/19を2回、同音語と電子辞典の両方、入力不変、通常worker・readonly・networkなし・fresh 2辞典fixtureでPASS。全metadata name空注入の`injected-green/result.log`もPASSで、実際のheader復元を含む。これはTEST-ONLY `empty_name_host.c` wrapperによる隔離試験で、製品DLL patchではない。
- 親suite: `parent-c32-green.log`（adapter 32、ASan/UBSan、FULL readonly FOP suite。probeの`/etc/passwd` mount付き）、`parent-worker-builds-green.log`（通常・診断32-bit build）、`parent-asan-green.log`（adapter/homonym_layout/homonym_host/electronic_adapter/diagnostics/collection/availability/empty_host/titleの9 fixture、ASan/UBSan・既定LSan）、全PASS。`parent-ctest-green.log` 50/50・83.72秒、`parent-python-green.log` 220件・2 skip・20.200秒。先にcoder環境で出たnative GUIの`user_name` assertionはUID lookup mount欠落によるもので、回帰ではない。
- 未完了は実desktop native GUI確認のみ（実KWin／native Wayland／XWayland）。利用者の手動確認領域であり、隔離suiteやmetadata注入GREENを実GUI受入とは扱わない。host install・設定変更・commit・pushは行っていない。既存 `D AGENTS.md` と `docs/.gui-trial.md.swp` は保持する。
- 最終normal production worker（32-bit、hookなし）でも既存`check_electronic_query.py`の津・2辞典照会とEndなし再取得・入力不変が`/tmp/opencode/atok-combined-detail-20261021-01/tsu-green/result.log`でPASS。既存`check_electronic_homonym_continuity.py`の対象で辞典収集後、再ensureなし・Endなしに対照の同音語詳細へ戻るcontinuityも`continuity-green/result.log`でPASS。自動試験は完了し、実desktop native GUIのみ未確認。
- 2026-10-21 同音語group表示の仕様追記: negotiated GET_DETAIL schema 2は従来selected title/bodyを残し、LE順の1..9 cache entriesを同じreplyに追加する。全項目を含め、ページ範囲filter、LE再走査／再選択、候補comment変更は行わない。schema 1 responseは従来shapeのまま。Bridge/Engineはこのgroupを1つの「同音語情報」tabへ渡し、電子辞典は別tabの既存ATOK表示を維持する。link／unsupported CONTENTSはdeferredで変更なし。実LE IPC GREEN・GUI手動受入は親確認待ち。

## 2026-10-22 同音語グループ一括表示の最終確認（親独立GREEN、実GUIのみ保留）

- 実production 32-bit worker（hookなし）で、`taishou-green/result.log` は実際の「対象」でschema 2の3項目、`dai-green/result.log` は「代」で2項目を返した。両方とも項目順を保持し、dictionary 19とevent14復元後の再取得、およびensure／Endを送らない別グループ候補への移動後も取得でき、入力と候補commentsは不変だった。TEST-ONLYで全辞典notification nameを空にした `/injected-green/result.log` も「代」2項目とheader復元経路でPASSし、製品DLLはpatchしていない。これは実desktop GUIの受入ではない。
- 自動回帰は `parent-worker-builds-green.log`（通常／診断32-bit build）、`parent-c32-final.log`（adapter C32 normal／ASan、FULL readonly FOP suite。新group workerを含む）、`parent-asan-final.log`（adapter／homonym_layout／homonym_host／homonym_group_worker／electronic_adapter／diagnostics／collection／availability／empty_host／titleの10 fixture、64-bit ASan/UBSan・既定LeakSanitizer）、`parent-ctest-green.log`（50/50・83.22秒。Qt viewerの太字見出し・literal escape・区切り・11タブ・End wrap・negative empty／overlimit sections、headless Engineのgroup normal／dictionary fallback／stale／lifetimeを含む）、`parent-python-green.log`（220件・2 skip・35.440秒）、`viewer-green.log`（viewer単体）がすべてPASS。group worker fixtureは、非選択entryの不正surrogate、非空entryのNULL pointer、9×(32768+32768)のaggregate WIRE_MAX超過を、いずれもwire_send前に拒否して部分送信しないことを含む。
- 途中の `parent-c32-green.log` は、旧 `test_detail_dispatch.c` がGET_DETAIL schema 2をinvalidと期待していたためFAILした。これは意図したnegotiation追加に対する旧テスト側の期待であり、productionの不具合ではない。親がschema 2をvalidとして受理し、schema 3をinvalidとして拒否する検査へ訂正した後、full suiteはPASSした。worker fixtureでselected bufferとcache entryが同じ配列を指していたaliasも、親が独立したunrelated candidate bufferへ訂正済みで、production不具合として扱わない。
- 語数上限9はadapterのlocal capacityであり製品仕様の上限ではない。groupはLE cache上の全非空項目を対象とし、現在page外も含むが、54候補すべてを取得するものではない。選択候補のidentity guard、schema 1の従来shape、電子辞典のATOK markup・選択candidate・最大11タブ・End循環は変更していない。
- 未完了は実desktop GUI確認のみ。実KWin／native Wayland／XWaylandで、利用者が同一版のaddon・worker・viewer・CLIをbundleとして導入し、通常logout/login後に手動確認する。設定OFF/ONだけではworkerは更新されず、`fcitx5 -r` は使わない。host install・設定変更は行っておらず、親が最終review後にcommit予定。既存 `D AGENTS.md` と `docs/.gui-trial.md.swp` は保持する。links／unsupported CONTENTSは今回は変更せず、後続の修正課題として残す。

## 2026-10-22 電子辞典のdisabled-slot restore修正：親独立最終GREEN

利用者報告は電子辞典markerがある候補で本文が見えないというもの。旧workerのfresh-store scanでは齋（ordinal 21、page start 18、flag 2）のQuery19は1本文を返し、齋自体の本文欠落は再現しなかった。別候補ordinal 24/27ではQuery19が有効本文を1件収集後、`stage=restore`でE_ENGINE 5となりreply全体が失われた。no-hit ordinal 6ではworker exit 139も再現した。原因はprepare後にdisabledとなった辞典slotを古いselection情報でrestoreしようとする経路と判断した。marker欠落とは区別する。

`src/worker/main.c`はprepare後metadataのselected index／pathをsnapshotし、raw-enabledが立つ同一path identityだけをrestoreする。無効slotはLEへ選択しない。path identity照合、enabled slotのrestore、候補／入力stale guardsは維持する。`tests/unit/test_electronic_collection.c`は全slot disabled時にselectしないこと、有効本文の収集後にdisabled slotへrestoreせず成功replyを保つことを検証する。raw-disabled slotの旧restore期待を更新し、enabled restore coverageを維持した。

取込来歴: 利用者報告f346f96は親がcommit `ca195a6`へcherry-pick済み。確認時のHEADは`ca195a6015d7d0a6358629811364ddcbdcd9bce7`。親artifact rootは `/tmp/opencode/atok-sai-report-20261022-01/`。独立Docker検証は`parent-c32-first.log`（adapter normal/ASanとfull readonly C32 suite）、`parent-worker-builds-first.log`（normal／diagnostic-default 32-bit worker build）、`parent-asan.log`（10 fixtures、ASan/UBSan・default LSan）、`parent-ctest.log`（50/50・83.98秒）、`parent-python.log`（220 tests・2 skips・20.942秒）すべてPASS。

実LE受入は製品・source read-only、network none、fresh store。normal production workerの`regression-all-green/result.log`は全57候補を走査し、43 marker-positiveすべてに本文、14 marker-negativeにempty query、37 later-page本文（齋本文あり）を確認。`regression-marked-green/result.log`はmarked 43件・全57件走査・later-page 37件をPASS。TEST-ONLYで全dictionary notification nameをblankにする`regression-injected-green/result.log`も全57件同様にPASSし、正式DRT header name fallbackを通した。各試験でquery前後のinput/comments不変、Endなし、worker exit 0。既存`homonym-taishou-green/`（group3＋辞典収集後復元＋候補移動）、`homonym-dai-green/`（group2）、`electronic-tsu-green/`（2辞典query再実行）もPASS。

旧worker比較は`regression-all-red-02/`（no-hit ordinal 6でexit 139）と`regression-marked-red-02/`（本文1件収集後のrestoreでE_ENGINE 5、本文喪失）。suffix 02なしの先行REDは試験fixtureが`connect(args.socket)`を欠いていた接続失敗で、製品回帰とはしない。今回の隔離CLI GREENは利用者の齋報告を文字どおり再現したことや実GUI受入を意味しない。native Wayland／XWayland手動再確認は`docs/detail-window-desktop-test.md`「電子辞典マーカーと本文のページ横断確認」を参照。links／unsupported CONTENTSはdeferredのまま未変更。hostには未導入、設定未変更、未push。親は最終review後に修正をcommit予定。既存`D AGENTS.md`と`docs/.gui-trial.md.swp`は保持。

## 2026-10-22 リンク・タブ名・CONTENTS調査（作業途中、未受入）

- 利用者は前項の本文表示修正を確認済み。追加課題は電子辞典リンク、齋の異体字クリック、選択タブの正式名へのタイトル追従、原の駅名本文で露出するCONTENTS未対応表示。
- 直列解析の第1段は完了。成果物は管理外の `/tmp/opencode/atok-detail-links-20261022-01/analysis-electronic/FINDINGS.md`。fresh-store実LE（network none、製品read-only）で原の駅名本文に属性なしCONTENTSの並列3ブロック、津の単一本文には同タグなしを確認した。レコード内の改行と入れ子のI1/URL・I2/Aを保持する必要がある。製品の枠線・余白の見た目は未確認で、純正と同じ描画とは主張しない。製品本文・バイナリ・ソースはgitへ転記していない。
- BasicAuxの静的解析では、URLは明示クリックからブラウザ起動（LE通信なし）、Aは辞典内検索となる。内部検索の固定payloadはAUX index 1、整数 `[5,1,0x8c000003,seq,2]` とhrefのUTF-16文字列1件。末尾U+3000も除去しない。type 2の実LE応答はこの時点では未確認であり、実装受入には別途確認が必要。KWICは右クリックコピーであり、異体字の選択操作だとは扱わない。第1段終了後、別disassemblerセッションで第2段の異体字操作解析を開始した。
- 未コミットのviewer修正では、OSタイトルと窓内kind見出しを選択中タブの正式名へ同期し、外部リンクだけを検証済み描画ハンドルから開く。初回・クリック切替・End循環、実マウスイベント、12リンクの識別、不正URL、percent-encoded制御文字／backslash、古い世代・別タブ・非表示時の拒否をDocker offscreenで検証済み。自動資源取得は禁止のまま。`external-mouse-green.log` はviewer関連2試験PASS。
- 親の `parent-ctest-except-contents.log` は意図したREDであるdetail_modelを除いた49/49 PASS（84.17秒）。先行 `python-first.log` は220件・2 skip PASS。CONTENTSの追加回帰は `contents-red.log` のとおり未対応を検出し、属性・対応する閉じタグ・内部リンク文字列保存の試験も追加済み。**full suite GREENではない**。
- 指定coderへのCONTENTS実装委譲はレート制限で失敗（継続セッション2回、新規セッション1回）。役割分担に従い親は実装を代行していない。CONTENTS・辞典内ナビゲーション・異体字クリックは未実装、全体の受入・commit・push・host導入は未実施。既存の `D AGENTS.md` と `docs/.gui-trial.md.swp` は保持する。
- 第2段も完了。管理外成果物は `analysis-variants/FINDINGS.md`（同じartifact root）。斎の異体字リンクは単漢字情報の電子辞典本文内 `EXT02 > KWIC > A` にあり、hrefは齋の文字列そのもの。同候補のGET_DETAIL schema 2はkind 0／group_count 0、availabilityは電子辞典だけのbit 1であり、同音語IDを公開・操作する必要はない。この入れ子の合成renderer回帰を追加した。href末尾U+3000の有無は項目依存で、常に逐語で保持する。
- git外診断workerの8ケースでtype 2往復を実測した。ヒットはmetadata／body revision更新と検索語の逐語見出しエコーを返し、ミスは同様の通知と空本文を返す。別辞典への解決、多段参照、通知間のslot順序変更を確認し、提供辞典の同一性は全文path照合が必須。全ケースCOMMIT／FORWARDなし、候補・preedit・comments・ordinal・page・focus状態hash不変。後続の通常要求19は候補見出しへ戻るため、参照結果の更新を同要求で代用できない。実GUIのクリック確認、同語連続検索の通知省略有無は未確認。診断専用21/109やgit外コピーを製品実装・受入済みとは扱わない。
- 利用者の9:00以後の再開指示によりcoder委譲を再開。CONTENTSは属性なし・対応する閉じタグ必須のトップレベルblockへ対応し、既存リンクの許容文字条件は変更せず `contents-only-green.log` のrenderer 2試験がPASSした。辞典内検索21／応答109、viewer逆方向action、Engineのticket検証は別のREDから実装を進めている段階で、まだ全体GREENではない。
- 親の新規 `tests/ipc/check_dictionary_navigation.py` は、別起動済みprivate socketだけを受け取り、多段参照・見出し語の逐語一致・空本文miss・古いordinal拒否・候補／入力不変・通常要求19での候補駆動復帰を検証する。旧08e4f31診断workerは `/tmp/opencode/atok-sai-report-20261022-01/navigation-red-20261022-01/result.log` で最初の21にERROR 1を返してRED（client 1／worker 0）。これは未実装要求の拒否であり、以前の本文収集不具合の再発とは区別する。製品本文は試験メモリ内だけで扱い、gitには保存しない。
- backend初版worker（artifact `backend-build/worker-build/atok-worker`、sha256先頭 `597d77879d2c442e6cfd81f7`）で、親のfresh-store実LE `navigation-green-station-20261022-01/result.log` は駅名→路線→駅名の2段参照、該当なし、古いordinal拒否、入力不変、通常要求19による復帰をPASSした（client 0／worker 0）。同時の `navigation-green-variant-20261022-01` はcheckerが候補を最初のpageだけで探したため失敗し、検索21へ到達していない。親は候補pageを既存LOOKUPの次候補操作で走査するようfixtureを訂正し、実装回帰とは区別した。
- 親レビューで、未知の提供pathを現在slot番号の公開IDへ上書き割当てする経路と、未公開disabled slotをクリック元として受け付ける経路を検出。新しいREDで未知pathの拒否、公開元mask、非empty本文でも提供slotがraw-disabledなら拒否、応答見出し256単位上限を追加してcoderへ修正委譲した。初版の実LE PASSだけを最終受入とはしない。
- 上記backend guard修正後、親の `parent-worker-build.log` で通常32-bit workerを独立ビルドし、`parent-readonly-c32.log` のfull readonly suite、`parent-collection-asan.log` のcollection＋検索fixture（ASan/UBSan、既定LeakSanitizer）がPASSした。親worker sha256は `5851e5d319734bef32084729c4731f6b36495ee0b1bfc8a62c6bcae640a3119b`。
- 同workerの実LE `navigation-final-station-20261022-01/` と `navigation-final-variant-20261022-01/` は、それぞれ駅名→路線→駅名と斎→齋→斎の2段参照、miss、古いordinal拒否、候補query復帰、入力不変がPASS（各client 0／worker 0）。`navigation-repeat-{station,variant}-20261022-01/` は同語の連続検索を間に挟む3段でもPASSし、解析時の同語通知省略の未確認点をこの2ケースでは解消した。製品一般の全語について通知省略がないという主張ではない。
- 既存回帰 `navigation-regression-sai-20261022-01/` は全57候補、43 marked本文あり／14 unmarked空、later-page 37本文、齋本文、入力不変をPASS。`navigation-homonym-{taishou,dai}-20261022-01/` も同音語グループ取得と辞典取得後のcontinuityをPASSした。すべてfresh store、network none、製品read-only、通常worker、実ホーム非接続。frontendの統合と最終full suite／実GUI受入は依然別の確認領域。

## 2026-10-22 リンク・異体字・CONTENTS・タブ名：親独立最終GREEN

- 前節の作業途中記録を更新する最終結果。viewer／duplex bridge／Engine／workerの統合実装が完了した。URLは現在描画されたhandleからの明示クリックで検証済みHTTP(S)だけを開く。内部Aは匿名socketの逆方向actionから21を発行し、109とDONE成功後だけ参照本文へ反映する。異体字はKWICの内側のAをたどり、同音語のplain-text解釈やopaque ID操作は追加しない。CONTENTSは構造block、タイトルと窓内種別は選択タブの正式名へ追従する。
- Workerのpath identity・published source maskとraw-enabled provider検査を親レビュー後に修正済み。Viewerのタブ別revisionは、sender generationを保った同一タブ更新でも古いhandleを拒否し、未更新の他タブは引き続きクリックできる。requestToken不一致、古いordinal、入力中に届いた古い109、hide後の参照応答は無視し、窓を再表示しない。missは本文とタイトルを保持したまま可視の「該当する項目がありません」を表示し、worker errorのcancelとは区別する。4秒timeoutや新しい明示クリックで待機を解除でき、自動再検索はしない。
- 逆方向JSONの親レビューではdouble丸めで `1.00000000000000000001` が整数1として通る問題を新規 `test_detail_navigation_parser.cpp` でRED化した。`parser-boundaries-red-02.log` が意味のあるREDで、suffixなしはCMakeの新target未configureによりビルド規則が無かっただけ。coderは数値lexemeの厳密整数検査、session／ordinal範囲、canonical source ID、parserのnode/member/array上限を追加した。UTF-8・surrogate pair／不正片側surrogate・NUL・重複key・余剰data・過大treeの回帰も通した。Qtや新規JSONライブラリをaddonの依存に追加していない。
- 親独立Docker最終 `parent-ctest-final-53.log` は53/53・88.35秒、`parent-python-final.log` は220件・2 skip・25.759秒でPASS。前段の `parent-ctest-final.log` はparser境界test追加前の52/52 PASSで、最終結果は53件の方。`parent-readonly-c32.log` はfull readonly C32、`parent-adapter-first.log` はadapter C32／ASanとhomonym layout、`parent-{renderer,collection,protocol,parser}-asan.log` は変更箇所のASan/UBSan・既定LeakSanitizerがPASS。親artifact rootは `/tmp/opencode/atok-detail-links-20261022-01/`。
- 親通常workerと実LEの来歴・hash・57候補／group回帰は前節のとおり。追加 `navigation-miss-recovery-{station,variant}-20261022-01/` は、同語連続検索を含む3段参照の後にmissを返し、coverageが全無効になった状態からもprepare／要求19なしの明示検索で再びヒットすることをPASS（各client 0／worker 0）。通常要求19で候補駆動表示へ戻ることも確認した。
- 既存入力仕様は、280×420・最小180×220・passive focus・配置・同音語group一括表示・最大10電子辞典・End循環・普通の注釈とmarker・初回1500ms／表示後即時・no-detail時保持・終了境界を回帰確認した。新入力後のflagless snapshotでは、availabilityのpage dedupeを解き、消えた電子辞典markerを固定availability queryで復元する修正も含む。本文の自動再検索ではない。
- 未完了は実GUI手動受入。実Wayland／KWin／Fcitx5／XWaylandをエージェントは操作しておらず、hostへの導入・パッケージ追加・設定変更・再起動・pushはしていない。利用者が同一版bundleを導入し、`docs/detail-window-desktop-test.md` の経路別手順を実施する。既存の `D AGENTS.md` と `docs/.gui-trial.md.swp` は保持し、この修正に含めない。製品本文・バイナリ・辞書・配布物・同梱ソースをgitへ追加していない。

## 2026-10-22 広辞苑 第六版のファイル追加・検索・設定再表示の隔離確認（未達あり）

- 利用者は6159d00について「OK動いた」と報告した。ただし入力経路別の詳細は未指定で、全Wayland／XWayland項目の受入完了とは扱わない。続く依頼は管理外systemdicへ置いたKOUJIEN資産のGUI追加、有効化、いげた→井桁の辞書検索、追加後の設定画面再表示。当初DIC指定だったが、利用者の訂正で選択対象は `KOUJIEN.DRT` に変更した。
- artifact rootは `/tmp/opencode/atok-koujien-20261022-01/`。既存installed GTK2 runnerを基に、Docker／network none／製品read-only／コピーしたprivate store／private Xvfbで実施。ホストの実デスクトップや実ホームには接続せず、production実装は変更していない。複数試行・診断用preseedは別directoryへ保持し、GUI操作による追加と混同しない。
- 親が `run-06/step-04-koujien-drt-selected.png` を確認し、ファイル選択でKOUJIEN.DRTとタイトル「広辞苑 第六版」を認めた。`step-06-edict-tab-enabled.png` では日本語・英語双方の辞典一覧で同タイトルがチェック済み。正式表示には空白がある。coder監査ではSave／Finish応答と、当該storeの設定に日本語辞書3・英語辞書2のON登録を確認した。GUI観測器がcustom controlのtitleを取れず `run-06/result.json` にnullを残したため、そのfield単独で登録失敗とは判定しない。
- GUIで保存した実storeは `/tmp/opencode/installed-gtk2-u2z_0a95/install-root/home/probe/.local/share/atokx3/le-store`。監査用コピーを通常workerで検索した `audit-01/query-01/result.json` では、井桁をordinal 1で選択し、要求19は成功したが108のentriesは空だった。入力・候補状態は不変、worker exit 0。worker logはname空・pathあり・raw enabledなslotを含むmetadataを示すが、emitted 0。対照の津では単漢字情報の本文を取得できた。したがって「井桁の広辞苑本文が引ける」は未達であり、辞書自体の非互換や根本原因を確定したとはしない。
- 設定の再表示も未達。`run-06/step-09-reopen-failed.png` にPropertyAuxは表示されず、Fcitx logには再表示時のinitialized idle input session警告がある。その後にworker disconnectedも記録されている。最初の警告は切断より前なので、切断だけが全再表示失敗の原因とは断定しない。保存後の設定を再オープンしたGUIで読み戻せたという主張はしない。
- 親レビューでは `src/host/electronic_title.c` がheader名復元対象を小文字 `.drt` に限定し、今回の大文字 `.DRT` を受理しないことも見つかった。ただし、この確認だけで本文欠落や再表示失敗の原因を確定せず、ファイルの改名や保護検査の緩和で成功を作っていない。
- 親の `result.json` は上記画像・同一保存storeコピーのquery・再表示ログを監査した結果で、`acceptance-observed-red.log` は本文取得がfalseのためRED。最初の `acceptance-red.log` は試行前の結果file未生成を検出したもので実装不具合の証跡ではない。既存のexplore／only-koujien等のpreseed診断をGUI追加の成功証拠へ流用していない。
- 資産3件のSHA256を親がDocker read-only mountから前後比較し、全件一致。製品本文・画像・生設定・辞書資産はgitへ追加しない。ホスト設定・入力メソッド・環境変数・自動起動は未変更。確認結果は「GUI追加とON保存は確認、井桁本文取得と設定再表示は未達」で、修正は別途必要。既存 `D AGENTS.md` と `docs/.gui-trial.md.swp` は保持する。

## 2026-10-22 辞典の読み取り制限見直し（修正途中・親独立確認）

- 利用者の方針は、保有・観測できた辞典やリクエストに限らず、書き込みを伴わない機能の制限をできるだけ減らすこと。ファイル名・拡張子・要求token・観測件数による許可を、形式検査・資源上限・応答の対応検査と区別した。
- `electronic_title.c` はLEの登録metadataにある絶対UTF-16 pathを大文字小文字・Unicodeを保って読み、拡張子や固定directoryではなくDRT header内容で判定する。componentごとの `O_NOFOLLOW`、通常file確認、限定長の読み取りを維持。親の実製品read-only試験 `parent-product-title.log` は `KOUJIEN.DRT` の正式名「広辞苑 第六版」を確認した。
- 設定読み戻しでは、保存値の小文字 `.drt` 限定検査が大文字名を拒否し、opaque token 5〜14を固定23-key辞書セット読取に結び付けていた。実際のsection/keyで補正対象を判定し、tokenは応答照合にのみ使う。辞典asset fieldは書込先ではなく表示用dataとして扱い、Unicode・path・任意拡張子・長い値を保持する。ON/OFF・type・field境界・制御文字の検査は残す。辞書番号30件と補正配列60件の固定上限も要求サイズに基づく処理へ置き換えた。
- 親独立 `parent-readback-independent-02.log` はDocker C32および64bit ASan/UBSan（LeakSanitizer有効）でPASS。opaque token変更、100辞典、辞書セット部分読取、未知keyの保持、不正応答・値の拒否を含む。`parent-readonly-full-01.log` は既存full readonly C32 suiteをPASS。`host_readonly_begin()` はcommand IDを許可表とせず、既存の入れ子禁止・書き込み拒否を維持する機構へ変更した。これは新しいIPC/native操作の許可ではない。
- artifact rootは `/tmp/opencode/atok-koujien-fix-20261022-01/`。親が現ソースから `parent-worker-current-01/atok-worker` をbuildし、**実際にGUIで保存した元store**から新しい `parent-saved-store-01/store` を作って検証した。`parent-saved-store-01/result.json` は以前失敗した設定再表示prelude（frame 332〜451）と辞書引きbulk Get（456）の全応答成功・worker exit 0を記録。`parent-saved-store-01/query/result.json` は井桁ordinal 1に対して「広辞苑 第六版」の本文636 UTF-16 unitsを取得し、入力不変・worker exit 0を記録した。元storeや過去証跡は上書きしていない。
- **未完了**: 解析はバックグラウンドで継続中。native getterの意味確認に依存する許可拡張は未実施。現修正でのGUI追加・保存・画面再表示の一連の再試験、full CTest/Python等の最終回帰、最終commitは未完了。一括Get成功を実GUI再表示成功とは扱わない。ホスト設定・実ホーム・実デスクトップへの変更はない。
- 全体試験初回 `parent-ctest-current-01.log` は48件中32件PASS・16件FAIL。detail helperは `unsafe` と判定されて無効になった。初回の `/build` tmpfsはuid 1000で既定mode 1777だったため、親directoryの安全条件を満たさない。安全検査は変更せず、mode 700のprivate build先で再試験を開始した（`parent-ctest-current-02.log`、LayerShell/KWinオプションも有効）。Python回帰も `parent-python-current-01.log` で実行中。開始時点では成功を主張しない。
- Python初回は220件・2skipで3fail／2error。`current UID has no passwd entry` とIIIMF source未指定を確認した。probe用passwdのread-only mount、外部IIIMF source指定、private build tmpfsを補い `parent-python-current-02.log` で再実行を開始。新workerを `--worker` で指定したprivate Xvfb GUI試験も `parent-gui-current-01/` で開始した。既存の外部GUI harnessはresultのhash欄に旧artifact pathを固定しているため、この欄を新workerの来歴には使わず、summaryの実artifact pathと別途hashで確認する。完了前のGUI成功は主張しない。
- Python再試験02では1errorのみ残り、synthetic worker起動fixtureが失敗した。fixture作成fileが安全条件に適合するようコンテナ内のumaskを022に明示して03を開始（製品実装・安全検査は未変更）。GUI試験01は `ATOK_EXTERNAL_DIR` 未指定でbootstrap停止し、GUI操作には未到達。外部資産directoryを明示した `parent-gui-current-02/` で再試験を開始した。
- `parent-ctest-current-02.log` は **53/53 PASS・89.72秒**。Python03でも1errorが残ったため、親がfixtureに起動errorの表示を追加して診断し、`cannot start native ATOK worker: No such file or directory` を確認した。bookworm test imageには `/usr/local/bin/python3` があり `/usr/bin/python3` は存在しない。fixtureの固定shebangを `sys.executable` に訂正してPython04を開始した。これは起動成功・所有子process終了等の期待を変えないテスト側の移植性修正であり、製品コードの緩和ではない。umaskは当該errorの原因ではなかった。
- 親独立 `parent-python-current-04.log` は **220件・2skip PASS・24.405秒**。これで現ソースのfull CTestとPython回帰は成功。GUI再試験とバックグラウンド解析は、この時点では完了通知がなく未完了のまま。
- GUI再試験02は完了したが**再表示は未達**。private Xvfb・network none・製品ro・fresh storeで `KOUJIEN.DRT` のGUI追加・「広辞苑 第六版」の表示・有効化・Save/Finish応答を確認した。workerはsummaryの `parent-worker-current-01/atok-worker`（親実hash `c60f767c21ef7e98ffcde1910b35bb0c99e7d26add26270307c0643559b4cab4`）であり、harnessの固定旧hash欄は使用しない。元製品3資産のhashも一致。新しい保存storeは `/tmp/opencode/installed-gtk2-qkryn090/install-root/home/probe/.local/share/atokx3/le-store`。
- 同試験の再表示session 3では、`private/worker-frames.json` の331〜479にCREATE・全prelude・辞書セット・辞書引き61key・後続style読取の成功応答とDONEを確認した。以前失敗したbulk Getは455要求／456応答で成功。FOCUSも480要求〜483 DONEで成功し、その後STATEにも応答した。しかしウインドウはmapされず、`ps-before_fallback.txt` に2回目のPropertyAux processが残る。fcitx logでは02:59:14にworker disconnected、その後02:59:37からidle警告がある。これは旧run-06の警告順とは異なる。記録上のworker exit -15だけでnative crashとは断定しない。
- GUI harnessは再表示失敗で後続queryへ進んでいないので、同試験resultの本文falseは本文queryの失敗を意味しない。本文取得成功の証跡は先述の実GUI保存storeコピー `parent-saved-store-01/query/result.json`。最新の未達箇所をバックグラウンド解析へ共有した。GUI clientの応答処理・session状態・試験harnessの影響を含め、残原因は未確定。修正完了・commit済みとは扱わない。
- 委譲解析が完了し `analysis-settings/FINDINGS.md` を受領。旧bulk-61失敗はLE成功後の小文字suffix検査であることを診断replayで確定。`0x04200003` は `GRP_GetProperty` というgetter familyで、template／保存済storeの54要求形状・計71guard spanにFOP mutation試行はなく、store manifestも不変だった。LE自体はtokenとsectionの不一致を拒否しないため、要求tokenによる意味の保証には使わない。familyの識別・書込拒否・応答照合を維持し、このfamily全体へのreadonly scope適用を親RED `parent-property-guard-red.log` からcoderへ委譲した。Save familyは別認可のまま。
- 再表示に関する解析では、2回目clientの全応答受領とGTK widget構築後、X window生成／表示前の停止を確認した。worker切断は停止の約95秒後のharness fallback teardownで、停止原因ではない。続く再試行の一部は残ったtool processのsingle-instance lockに阻まれており、原因の証拠とはしない。どの待機・イベントが表示を妨げるかは未確定。前の解析完了後、次の解析を `analysis-reopen-02/` に限定して逐次委譲した（同時に複数のdisassemblerは起動しない）。
- readonly scopeを03 familyへ適用後、親独立 `parent-property-guard-full-c32-01.log` はfull C32 suiteをPASS、`parent-property-guard-asan-01.log` はscope／readbackの64bit ASan/UBSan・LSanをPASS。新build `parent-worker-guard-01/atok-worker` を使う `parent-saved-store-guard-01/` でも旧実GUI保存storeの新コピーで全prelude／bulk読取成功、井桁の広辞苑本文636 units・入力不変・worker exit 0を確認。readonly spanの診断も記録されている。
- 追加の親レビューで、dicset補正の所有配列が要求位置で疎に格納されるのに件数分しか解放されず、未知keyが先行すると漏れる問題を発見。`generic_dictionary_set_read()` へ順序入替を追加した `parent-sparse-readback-red.log` でLeakSanitizer REDを得て、coderへ所有追跡の修正を委譲した。前段のASan成功は当該順序を含まないため、このREDをもって全解放確認済みとは扱わない。
- coderがdicset補正stringの所有配列を連続格納へ修正し、親独立 `parent-sparse-readback-green-01.log` で未知key先行・順序入替を含むASan/UBSan・LSanがPASS。coderのC32 scope／readbackもPASS。GUI表示停止の解析は継続中で、全体修正完了とはしていない。
- 追加解析 `analysis-reopen-02/FINDINGS.md` により、**前記の「2回目製品clientが表示前に停止」という判断を撤回**。外部harnessは `windows()` が返す `id` に対して `window` を参照して常にNoneを得たうえ、正常なXID再利用も拒否していた。4回の対照試験では2回目GUIがmapされ、旧判定だけが不成立。旧runの空画面はfallbackがlive GUIを終了した後の撮影で、未表示の証拠にはならない。またproxyの絶対120秒deadlineがworkerを終了していた。旧runで実際のmap瞬間を撮影したという主張はせず、原因は再現実験で切り分けた。
- 過去harnessを保存したまま別コピー `parent-harness-03/` の判定を修正。新CREATE sessionの証拠とタイトル一致／IsViewableで判断し、XID差を要求せず、再表示待ちは10秒・1回に限定。`parent-reopen-predicate-unit.log` は旧判定RED、新判定で再利用XIDを受理、古いsessionだけ・未mapは拒否する親独立fixtureをPASS。
- 親の最新worker build＋full C32は `parent-worker-final-c32-01.log` がPASS。`parent-gui-final-03/` はGUI追加・有効化・保存・**再表示成功**を確認し、親が `step-10-reopened-edict-tab.png` で広辞苑の日本語／英語両チェックを確認した。query段階は外部 `query_socket.py` の未import `DESTROY` によるNameErrorで結果保存に未到達（製品の検索失敗ではない）。別コピーの当該importを直し、同一手順を新規 `parent-gui-final-04/` で再試験開始。過去resultのfalseは書き換えない。
- `parent-gui-final-04/result.json` は新fresh storeへのGUI追加・有効化・保存・新sessionでの再表示とKOUJIEN読戻し・井桁本文取得をすべてPASS。タイトル「広辞苑 第六版」、本文636 UTF-16 units、入力不変、製品3資産hash不変を確認。queryを同じstoreの通常role workerで実施したことをharnessに記録。これはprivate Xvfb上の設定GUIとCLI本文queryを組み合わせた検証で、実Wayland／XWayland上のviewer入力受入ではない。
- 最新full CTest `parent-ctest-final-03.log` は **53/53 PASS・89.78秒**。最後の親レビューでgetterの必須fieldを欠くni3/ns0まで通る変更を検出し、通信の必須field／件数照合を保つRED `parent-property-envelope-red.log` を追加した。先のscope fixtureで03にもstyle用ni4を使ったのは親テスト側の誤りで、03はni5・section＋keyの正規形式へ訂正した。汎用化はtoken・key内容・辞典数に依存しないことを意味し、不完全な通信形式の受理を意味しない。境界修正をcoderへ委譲して最終確認中。
- 必須field／件数照合を復元した最終sourceで、親 `parent-envelope-final-02.log` のworker build・full readonly C32・scope／readback ASan/UBSan・LSanがすべてPASS。新artifactは `parent-worker-final-02/atok-worker`。親 `parent-title-reader-final-asan.log` もprivate tmpfs限定のUnicode／任意拡張子／別directory／不正path等のreader fixtureをASan/UBSan・LSanでPASS。最新binaryのGUI一連確認を新しい `parent-gui-final-05/` で開始した（04の成功も別証跡として保持）。
- **最終結果**: `parent-gui-final-05/result.json` は追加・有効化・保存・設定再表示・井桁本文取得・入力不変・製品3資産hash不変をすべてPASS。親が再表示後の `step-10-reopened-edict-tab.png` でも日本語／英語両方の広辞苑チェックを確認した。最終worker sha256は `dd871a7e1a2173c134275751a8dff68d4f32936bb7724810c4039c641fa355d9`。最終修正の未解決項目はなく、実デスクトップ導入・Wayland／XWayland入力経路別受入・pushは未実施。前段の「GUI再表示未達」「解析中」は時点別の記録であり、この最終確認で解消した。既存のAGENTS削除とswap fileは今回の変更に含めない。
- 2026-10-22追加依頼（マークアップ描画、作業開始）: 利用者がGit外 `img/` に示した駅名・単漢字・広辞苑の本来表示と現状表示を確認した。目標は辞典名ごとの例外ではなく、LEの書式指定による色・文字サイズ・構造・画像の共通描画。起点HEADは `9da1318`、既存 `D AGENTS.md` とswapは保持する。現rendererはEXT01/02等を固定変換しEXT30・IMGを未対応表示、viewerは全resource読込を拒否している。書式定義・画像参照の正確な意味と取得経路の解析を単一のdisassemblerへバックグラウンド委譲した（証跡root `/tmp/opencode/atok-markup-20261022-01/`）。推測でEXT番号に辞書別の意味を与えない。
- 準備の親RED `parent-fallback-red.log` は未知wrapper内の本文・既知の入れ子書式を保ちつつ、タグごとの警告を本文へ反復挿入しないことを要求する。未対応の診断flag、HTML escape、資源取得禁止は維持する。coderへ委譲中。これは縮退表示の改善だけで、色・大字・図版の再現完了とは扱わない。製品資産・参考画像・生本文はGitへ追加しない。
- 縮退表示の修正後、親独立Docker `parent-fallback-ctest-01.log` は53/53・88.82秒PASS。親 `parent-fallback-asan-01.log` でもmodel／edges両fixtureのASan/UBSan・LSanがPASS。これは警告の反復挿入をやめる準備段階の確認であり、色・大字・画像対応は引き続き解析中・未完了。
- 利用者の追加方針により、デバッグ中に表示欠落が分からなくなる警告抑制は採用しない。親がUNKNOWN／FUTUREの開始・終了タグの警告を可視に保つRED `parent-debug-warning-red.log` を追加し、coderが自身の警告抑制変更だけを取り消した。rendererは起点HEADと同一の警告表示へ戻った。coderのDocker通常／ASan・UBSan・LSan fixtureはPASS（`debug-warning-green-{01,asan-01}.log`）。既知の入れ子書式・本文の保持と未知属性の非転送も検査する。まず解析によるタグ種別・書式・画像参照の全体像を確認し、全タグ対応を優先する。警告を消すことで未対応を覆い隠さない。
- 第一段解析 `analysis-01/FINDINGS.md` を受領。主要本文パーサの固定タグはIMG・SOUND・A・URL・HR・CONTENTS・KWIC・TABLEの8種、番号族はI1/I2/I3とEXT＋2桁16進（00〜FF）。表内部のTD等は別処理で、上記を全構文の最終総数とはしない。EXTの色・サイズは各辞書のraw-data書式定義にあり、EXT01を一律太字とする現処理は根拠にならない。定義はtype1（EXT）・type2（indent）・type4（BASE）、画像はtype3として取得する機構を確認した。画像はDRT内に埋め込まれ、本文IMGの数値sourceは10進である。EXTの16進と混同しない。書式テキストのCSS色とnative COLORREFのBGR内部表現も区別する。
- 次段はrawdic要求0x8c200011／応答0x8c300011の実測形状、書式定義、画像搬送符号の正確な復号・境界、入力状態不変を `analysis-02-rawdic/` で逐次解析する。第一段で未確定の応答shape、画像source派生選択、TABLE内部構文、KWIC substの挙動を推測で実装しない。ホスト変更・製品資産変更・新タグ実装はこの時点では行っていない。
- 第二段 `analysis-02-rawdic/FINDINGS.md` を受領。実LE診断1768往復でGETは `[2n+5,1,0x8c200011,seq,n,(type,key)×n]`、応答は `[5+4m,ns,0x8c300011,0,m,(type,key,format,segCount)×m]`、文字列は要求pathの完全一致エコー・各payload segment・末尾空文字列と確定した。応答seqは0固定で要求seqの照合には使えない。前段の3整数組とoff/sizeの推定は誤りとして訂正する。CMWも圧縮ではなく15bit/unitのバイト搬送符号で、長さ式は `((u0-0x1000)<<15)+(u1-0x1000)`、各segment独立headerを持ち復号結果を連結する。前段の16bit shift／offset式は採用しない。
- 実測書式は同一EXT01でも単漢字の48pt、駅名の赤・16pt・数値weight、広辞苑の下線等で異なる。数値／引用符付き属性が混在する。TABLE内部のTR/TDも語彙にあり、表は本文中の処理でrawdicの新typeではない。画像formatはGIF/JPEG、同namespaceにはMP3もある。station/kanjiのtype3未解決例は代替文字と未対応診断を保持し、任意file読み込みで回避しない。readonly診断819 spanはmutation/denyとも0、入力state hashは1260比較すべて不変だった。残る表・KWIC・画像属性の意味は第三段 `analysis-03-layout/` へ逐次委譲した。
- 親の合成RED `test_rawdic_data.c` をcoderがGREEN化し、共通 `rawdic_data.{h,c}` を追加。応答path／type-key／順序／件数の照合、empty missとitem欠落の区別、CMW全unit範囲・正確な符号長・aggregate上限・分割連結を検証する。親独立 `parent-rawdic-green-01.log` は32bitおよびASan/UBSan・LSanでPASS。製品の不完全な長さ検査は引き継がない。
- 共通書式rendererと本文への資源付加、viewerへの安全な画像配送はそれぞれ親REDからcoderへ実装委譲中。本文query／検索のschema2へ辞書pathを公開せず書式と資源を付加し、旧schema1は保持する設計。未対応警告は維持する。現在は未統合・未完了であり、参考画像の色・大字・図版を再現済みとは扱わない。
- 実装の途中報告では、rawdic codec・汎用style parser・schema2のworker取得が対象fixtureでPASSした一方、frontendの初回担当は画像配送を未実装のまま終了した。親が `parent-resources-protocol-current.log` でschema2検索応答のheader拒否を再現し、通信／JSON配送とQt描画を範囲分割して再委譲した。Engine側REDもschema2の定義・画像がhelperへ到達することを要求するよう拡張し、旧「schema2は不正」の試験はschema3拒否へ更新した。対象試験の途中成功を統合完了とは扱わない。
- 親レビューでworker参照収集が `subst` を検出すると画像取得自体を省略する不具合と、sourceの後ろに別属性があると数値を読めない不具合を検出。`parent-resource-references-red-02.log` は代替文字付き画像、引用符内の偽source／`>`、大文字小文字、同一参照の重複、未知tag prefixを区別する意味のあるRED。警告だけでなく画像を実際に取得させる修正を委譲した。suffix無しlogは親fixtureの字下げに起因するcompile失敗で、意味のあるREDとは区別する。
- 資源サイズ上限だけで本文query全体が失敗しないよう、codecに破損と区別可能な `RAWDIC_LIMIT` を導入するREDを追加。すべてのsegmentの形式・件数・相関を検査した後にのみlimit判定し、後続の破損をlimitとして覆い隠さない。codec担当の対象試験はPASS報告、workerへの組込みと上限超過時の本文保持はまだ検証中。
- 参照スキャナー修正はcoderの32bit／ASan fixtureでPASS報告。親は上限判定を128MiBへ広げて再decodeする実装を検出し、128KiBを越える再試行を禁止する追加RED `parent-resource-cap-no-retry-red.log` を得た。完全な形式検査後に返す `RAWDIC_LIMIT` だけを本文保持へ分岐させ、上限を迂回する大きな割り当ては行わないよう再委譲した。親独立 `parent-rawdic-limit-green-01.log` は上限／破損区別のcodecを32bit・ASan/UBSan・LSanでPASS。
- 親全体build `parent-rich-ctest-01.log` は新Qt資源試験targetのLayerShell/KWin compile定義不足でcompile停止（製品の実行時失敗とは扱わない）。既存の隣接viewer試験と同じ定義・依存を適用するよう担当へ共有。新Qt試験は同一EXT番号でも別辞典の定義に切り替わること、古い画像handleが別tabで再利用されないことも要求する。統合GUI・全体回帰はまだ未完了。
- `/tmp` が100%となり後続のcompileが失敗したため、完了済みの `analysis-02-rawdic/` 約758MiBを内容を削除せず `/home/khiyowa/ATOK for Linux X3/investigation/evidence/atok-markup-20261022-01/analysis-02-rawdic/` へ移動し、元の論理pathはsymlinkで維持した。新しい親buildは同じGit外evidence配下のprivate directoryを利用する。ホストpackage・設定は変更していない。
- 親のfresh-store実LE試験 `parent-real-igeta-01/` はschema2がE_ENGINEとなり、実 `host_aux_get()` のindex1拒否を検出した。workerの許容mockだけでは見逃したため実host境界fixture `test_rawdic_host.c` を追加し、確認済みrawdic読み取りfamilyだけを厳密envelope検査後に通す修正を委譲した。他のBasicAux操作や一般raw-AUXの外部認可は増やさない。初回GREEN確認はsign-compare compile失敗だったため修正し、担当が32bit／64bit／ASan/UBSan・LSan／worker buildの成功を報告した。
- 修正後の親通常worker `parent-worker-rich-02/atok-worker` で `parent-real-igeta-02/` と `parent-real-tsu-04/` の実LE schema2 queryがPASS。本文・辞典名は従来schema1の内容と一致し、入力・候補・注釈・選択・focus不変。井桁は広辞苑の書式3件・埋め込みGIF11件を回収した。津の初回比較試験02/03は2回のprepare間でLE metadata順が変わるのにslot ID／順序の一致まで要求したfixtureの誤りで、保存したlegacy/current本文のname/body対応が一致することを確認し、04は各collection固有IDでなく内容を比較した。順序の差を資源が別辞典へ混入した証拠とはしない。
- 同じ実LE出力を親のDocker Qt rendererへ渡す `parent-real-qt-render-01.log` がPASS。`parent-real-tsu-04/render-result.json` は単漢字48pt、駅名の赤い「津」と16pt、広辞苑GIF3件を実際のQTextDocument属性・資源cacheで確認。`parent-real-igeta-02/render-result.json` は広辞苑GIF4件描画・赤字を確認。いずれも当該本文のunsupported警告0で、別途unknown-tag警告の可視試験は維持。親が同directoryのtab screenshotも確認した。これは隔離Qt描画でありnative Wayland／XWaylandの実機入力成功とは区別する。
- 親の `parent-native-img-attrs-red.log` はsource/substだけの最小fixtureでは見逃すnative IMGのvariant・color・fold・turn属性を再現し、実際のbaseline属性で描画できるよう修正した。前段全体CTest02はこの境界を含むbuild時点で55/56 PASS・1画像試験FAIL（88.74秒）で、当該修正後の対象Qt試験10件PASSは担当報告。全体再実行は後続とする。またJSON frame予算超過時の本文全破棄は `parent-bridge-budget-red.log` でRED化し、本文・styleを残してbinary添付だけ省略する修正後、担当のprotocol／Engine予算・辞典・navigation 5件がPASS。
- 実LEの図リンク追跡 `parent-real-igeta-navigation-03/` では、schema2検索応答がschema番号だけ変えて資源countを付けていない接続漏れを検出した。親 `parent-navigation-resources-red.log` を追加し、hitは解決先providerのpathによる資源添付、missは明示的な0件を返すよう委譲中。表・SOUNDなどの全タグ対応とこの検索経路は未完了で、作業全体の完了とはしない。
- 検索資源の接続漏れ修正後、親build `parent-worker-rich-03/atok-worker` と `parent-real-igeta-navigation-04/` で実LEの井桁→井筒をschema2で追跡し、書式・画像の取得と入力不変をPASS。図版はtype3 key1152・GIF・8493 bytesとして配送された。しかしQtの実描画確認 `parent-navigation-qt-render-01.log` はunsupported警告を検出してFAIL（終了code139という見かけだけで製品segfaultとはしない。logの実際の失敗は親fixtureの `warnings==0` assertion）。図版のIMGにある `copycontrol="true"` をrendererが未知属性として拒否したことを特定し、`parent-img-copycontrol-red.log` へ合成REDを追加した。コピー制御の意味を推測で無視せず、進行中の第三段解析へ実例を共有した。
- 親 `parent-rich-ctest-03.log` はその後のcopycontrol RED追加**前**の構成で **57/57・90.62秒PASS**。これは図版copycontrol／残る全タグの受入完了ではない。新REDは未解決で、実デスクトップ導入・設定変更・commit/pushも未実施。Python回帰も別途再実行中。
- 親 `parent-python-01.log` は **220件・2skip・20.667秒PASS**。copycontrol等の描画未完了箇所を覆う結果ではなく、既存Python回帰の成功として記録する。
- 第三段 `analysis-03-layout/FINDINGS.md`／`synth/RED-LAYOUT.md` を受領。copycontrolはIMG/SOUNDの既知per-tag情報で、trueはnativeでbitを保持するが取得・描画を妨げない。コピー強制の実GUI挙動は未確定なので、connectorでは図を描画しつつ制御情報を保持し、selection自体を無効にせずコピー抽出から制限対象画像を除外する安全側の設計にする。親Qt REDへ描画・自動clipboard不変・選択維持・明示コピーの画像除外と前後の本文保持を追加し、coderへ委譲した。
- 残タグの確定仕様: TABLE/TR/TDは本文内再帰構造、背景色と表border等を持ち、width/align/colspan/rowspanのnative語彙は確認されない。KWICは表示本文とコピー用substが別で、KWIC自体を太字にする根拠はない。Iの幅は裸の整数pxでありemではない。EXTはHTMLのstyle stackではなくopenが現在indexへOR、closeでBASE(0)へ戻る。SOUNDはアイコン描画で自動再生しない。意味未確定の画像変換や未解決binary取得経路は推測で成功扱いしない。
- 親 `test_detail_native_layout.cpp`／`parent-native-layout-red.log` は合成データでEXT合成index、close後BASE、KWIC表示／コピー用subst、表・入れ子表・セル背景、HR、px indentを要求する。既存の「KWICはstrong」「indentはem」等の旧仮定も解析結果に合わせて試験を訂正した。backend側には合成EXT番号の定義収集とsigned resource keyが必要で、`parent-native-resource-keys-red.log` を追加し修正を委譲した。これら新REDはまだ未解決であり、57/57という前段結果を新構成の成功とは扱わない。
- backendの合成style／signed key対応後、親 `parent-readonly-rich-04.log` がfull C32をPASS、`parent-rich-backend-asan-04.log` がcollection／実host境界／codecをASan/UBSan・LSanでPASS。copycontrol修正後は担当のQt clip fixture1件・既存viewer6件がPASS報告。親が `render-real-02` で同じ実LEの `parent-real-igeta-navigation-04/navigation.json` を再描画し、`parent-navigation-qt-render-02.log` とrender-resultで図版を含むGIF4件・unsupported警告0を確認、tab screenshotでも図形と図注が見えることを確認した。Qt内の表示とcopy policyを修正し、製品資産や本文は変更していない。
- 残layoutの実装を新coderへ逐次委譲した（copycontrol担当終了後なのでfile競合なし）。またnative indentの裸整数をpxとした第三段の判断について、参考画像の相対字下げ量との整合を最後に検証するため、raw値だけでなくnative呼出先でのfont-metric換算まで限定して `analysis-04-indent/` へ調査を依頼した。単位が未確認のままテスト期待だけを正解とせず、必要なら訂正する。
- layout初回担当とMODEL担当は一部実装のまま終了したため、対象をさらに分割してREDから修正を継続。親 `parent-native-layout-current-02.log` でEXT close後の外側CSS継承を検出し、text runごとに現在のEXT styleを適用する修正後はBASE色・サイズ・weightの復帰まで通った。native-layoutの初期fixtureはCSS名greenとQtのlime相当のQt::greenを混同していたため、親がCSS green=(0,128,0)へ訂正した。これは後続のBASE復帰REDを覆うものではない。
- KWICは表示文字とコピーsubstを別データとして保持し、生成した境界anchorをrender identityで束縛する方式。親 `test_detail_kwic_copy.cpp`／`parent-kwic-copy-red.log` の同一表示文字・別subst・EOFを含むfixtureを担当修正でPASSした。一方、親 `parent-native-layout-current-03.log` ではKWIC終端が次のblockへ接する場合にコピー置換が起きない境界を検出し、さらに担当へ修正依頼中。制限画像のcopy抽出除外と自動clipboard不変は維持する。
- 親独立 `test_detail_tables.cpp`／`parent-tables-green-01.log` はQtで表1行2列・セル背景・青字・入れ子表・空self-close表と、未知colspanの非転送・可視診断をPASS。SOUNDの非自動再生icon、signed画像ID、未知属性／不正styleの可視診断を含むpure model/stylesも担当が通常／ASan・UBSan・LSanでPASS報告。indent単位とKWIC block終端、最新全体suiteはまだ未完了。
- KWIC block終端の修正は、Qtが空anchorを次blockへ付け替えるため正確な範囲が得られないケースに対し、内部の一時境界文字列を解析後に除去する方式へ変更。親が本文と予測可能な境界文字列の衝突を `parent-kwic-marker-collision-red.log` で再現し、本文を削除してしまう問題をさらにRED化した。担当はQt正規化後の本文に存在しないprefixを選ぶよう修正し、衝突fixture・copycontrol fixtureがPASS、native-layoutもコピー用文字列のHTMLエスケープ・block境界・table内KWICを通過して最後のindent期待まで到達した。selectionの範囲IDで処理し、同じ表示文字を持つ別KWICのsubstを混同しない。
- 親独立 `parent-model-asan-05.log` は現時点のmodel／stylesをASan/UBSan・LSanでPASS。追加したtable／KWIC／rawdic codec各fixtureもCMakeへ登録した。残るindentの解決後に最新全体suiteと実LE／図版の最終再描画を行う。現時点では全体GREEN・commit済みとはしない。

### 2026-10-23 マークアップ統合の最終回帰と解放時の出力抑止

- **先行記録の訂正**: `analysis-04-indent/FINDINGS.md` により、裸整数の字下げを直接pxとした記述は撤回する。値はDLUで、nativeの消費箇所はGetDialogBaseUnitsの下位wordを乗じる。このX11版の値は8固定なのでI1=2は16px、I2=4は32pxとなる。未定義時は32/64/96px、多重levelは0px。修正後のindent／表セルのローカル書式／KWICを含む `parent-ctest-final-07.log` は62/62・92.40秒PASS。Qtとmodel/protocolの最終sanitizerログは `parent-qt-asan-final-06.log`／`parent-model-protocol-asan-final-07.log`。これらは後述のcleanup RED追加前の結果。
- 親最終レビューで `host_aux_get_done()` より前に出力抑止flagを解除する問題を発見し、`test_electronic_collection.c` のmode4で解放中のCOMMITがwire102へ漏れることを `parent-resource-cleanup-output-red.log` に再現した。Go指定のcoderが `src/worker/main.c` だけを修正。reply解放とreadonly scope終了まで出力抑止を保ち、その後に出力検出flagと状態hashを再検査する。異常時は本文応答を送らず失敗する。
- 親独立 `parent-cleanup-backend-20261023-01.log` は修正後workerの32bitビルド、full readonly C32、64bit ASan/UBSan・LSan collection、およびPython 220件（2skip、20.276秒）をPASS。coderの `cleanup-output-go-green-asan64.log` は詳細なcompiler出力を含まない成功markerのみなので、64bit sanitizerの根拠は親の明示的なビルド・実行コマンドを優先する。
- 修正後worker `parent-worker-cleanup-20261023-01/atok-worker` を使い、fresh-store・network none・製品読取専用の `parent-cleanup-real-tsu-20261023-01/` と `parent-cleanup-real-igeta-20261023-01/` が入力状態・従来本文不変と資源取得をPASS。同じ出力を既存の最終Qt検証器で再描画した `parent-cleanup-real-qt-20261023-01.log` もPASS。単漢字48pt、駅名の赤字16pt、井桁→井筒の514×158図版を確認し、対象本文のunsupported警告は0。未知タグ診断を抑制した結果ではない。実Wayland／XWaylandの利用者受入、ホスト導入、commit/pushは未実施。
- cleanup修正後の親全体回帰 `parent-cleanup-ctest-20261023-01.log` は **62/62・91.24秒PASS**。既存の無関係な削除・swapは保持し、今回の検証で製品資産・実ホーム・デスクトップ設定は変更していない。

### 2026-10-23 辞書マークがある候補のschema2本文取得失敗（調査中）

- 利用者から図版表示成功の報告後、「つ→柘」「たいしょう→大勝」で辞書マークがあるのに本文が出ない、「たいしょう→大正」で存在するはずの駅名辞書が出ないとの報告を受領。起点HEADは `44767f8`。既存の `D AGENTS.md`／swapを保持する。
- 親のGit外診断 `check_marker_consistency.py` とfresh-store Docker実LEで3例すべて再現。`marker-tsuge-20261023-02/`、`marker-taishou-win-20261023-02/`、`marker-taishou-era-20261023-02/` のconsistency.jsonはマークbit2が立ち、schema2 query19がE_ENGINE、直後のschema1は本文成功、再度のschema2は同じ失敗となることを記録。柘は単漢字・広辞苑、大勝は広辞苑、大正は駅名・広辞苑の本文が存在する。従ってこの3例を「辞書がないのに誤マーク」と結論しない。
- `marker-noavail-taishou-win-20261023-01/` は存在判定query20を省略してもschema2のみ失敗する。マーク取得操作が本文取得を壊したという仮説も現段階では支持されない。旧本文には対象の内容があり、書式・画像の添付経路を限定してcoderに診断を委譲中。原因確定前にマークを消したり、応答照合・readonly・copy制御を緩めて回避したりしない。製品本文・診断結果はGit外に保持する。
- coder診断 `/tmp/opencode/atok-marker-diag-20261023-01/FINDINGS.md` により原因を確定。hostのindex1読み取り認可が `basic_dictionary_session(id,1,...)` と候補ordinalを1に固定しており、ordinal3の柘・大正、ordinal5の大勝ではnative呼出し前に拒否していた。先頭の津・対象だけ成功し、既存host fixtureもordinal1しか検証していなかった。画像の有無や空文字列encodingの問題ではなく、実際のstyle-only応答は既存codecで正常に復号できた。
- 親 `test_rawdic_host.c` にordinal3と次ページordinal14の許可、およびfocus／visible／page整合／total上限／未知commandの拒否を追加し、`parent-marker-ordinal-red-20261023-01.log` でREDを確認した。current ordinalを検査に渡す最小修正をcoderへ委譲。worker側の期待ordinal・状態不変検査、hostの有効page検査、固定rawdic要求の認可、readonly・応答照合は緩めない。修正後の実3例の再確認は後続とする。
- coderの最小修正は `src/host/le_host.c` のliteral 1を現在ordinalへ変更するものだけ。`basic_dictionary_session()` は負数のunsigned変換を含む範囲外値を1..65535検査で拒否し、focus・visible・page関係検査も保持する。coderのhost C32／32・64bit ASan/UBSan・LSan／full readonly／worker buildのログは `/tmp/opencode/marker-worker-fixed-20261023-01/marker-ordinal-green-*.log`。証跡は上書きしていない。
- 親独立 `parent-marker-backend-20261023-01.log` は通常32bit workerの再ビルド、full readonly C32、新host fixtureの64bit ASan/UBSan・LSan、Python220件（2skip、20.273秒）をPASS。親workerは `parent-marker-worker-20261023-01/atok-worker`。
- 同workerで `parent-marker-fixed-{tsuge,win,era,tsu,target}-20261023-01/` のfresh-store実LE再試験をPASS。全例でschema2→schema1→schema2の非空本文一致、マークbit2、入力・候補・注釈・選択・focus不変を検査しworker exit 0。柘は単漢字267／広辞苑299、大勝は広辞苑113、大正は駅名649／広辞苑738 UTF-16 unitsを取得した。先頭候補の津・対象も継続成功。`parent-marker-fixed-noavail-win-20261023-01/` はquery20なしでも成功し、存在判定操作への依存はない。各provenance.jsonにworker hashとpathを保存した。
- 同じ実応答を既存Qt検証器で描画した `parent-marker-qt-20261023-01.log` と各 `render/render-result.json` は5例全タブPASS。大正の駅名は赤字16pt、柘の単漢字は48ptで対象本文のunsupported警告は0。未知タグ警告は維持している。これは隔離offscreen描画であり、実KWin／native Wayland／XWayland受入ではない。今回の追修正のcommit・push・ホスト導入・設定変更は未実施。
- 最終の親全体回帰 `parent-marker-ctest-20261023-01.log` は **62/62・90.84秒PASS**。既存の `D AGENTS.md`／swapは対象外として保持し、製品資産や本文はGitへ追加していない。

### 2026-10-23 追加辞典のBASE／EXT警告と設定タブ順（調査・修正中）

- 起点HEADはordinal修正の `6ec7798`。利用者がMYPAEDIA.DRTを追加し「つ→津」でBASE警告、設定した単漢字→乗換案内→広辞苑→マイペディアのタブ順が毎回変わると報告。さらにSINMEIKAI.DRT・GENIUSJE.DRT・NIKKOKU.DRT・GENIUSEJ.DRTでEXT01〜14・0A等とSOUNDを報告し、disassemblerへの解析を依頼した。未知タグ警告を隠さず、番号・辞典名の決め打ちはしない。
- coderの隔離Docker診断は `/tmp/opencode/atok-mypaedia-order-20261023-01/FINDINGS.md`。GUI作成のfresh storeからrawdicで取得したMYPAEDIAのBASEは単純なfont-size指定だったが、現rendererは末尾の `>` を含む文字列全体を属性parserへ渡して失敗する。既存の合成fixtureは主に `/>` を使っており見逃した。親は製品本文を含まないBASE／EXT0Aの非self-closing定義と、不正値・未知属性の拒否を `test_detail_styles.cpp` に追加し、`parent-style-terminator-red-02.log` でruntime RED（exit134）を確認。01はC++17指定によるcompile失敗で、製品不具合の証拠には使わない。最小修正をcoderへ委譲中。
- タブ順はpost-prepareの一時的なLE metadata順を使っており、設定のslot順を参照していない。親の独立Docker試験 `parent-order-red-01/` はfresh storeをさらにコピーし、同一「津」で8回のschema2取得を実行。入力不変のまま、設定順と乗換案内／マイペディアを入れ替えた順が交互になり、明示した設定順assertでRED。過去の試験で本文比較をsortしていたため内容一致は検査できても、設定順遵守を保証できていなかった。安全な現store読取りとpath identityによる並べ替え、リンクIDと復元先の整合を保つ修正を委譲中。
- 追加4辞典のEXT属性・SOUNDのnative文法は別途disassemblerで解析中。管理外の `/tmp/opencode/atok-extra-dictionaries-analysis-20261023-01/` へ記録予定。現段階で全警告解消・全辞典対応完了とはしない。製品資産・実ホーム・デスクトップ設定は変更せず、既存AGENTS削除・swapも保持する。
- BASE／EXT／I1〜I3の定義解析はcoderが `src/detail/detail_model.cpp` のみ修正。引用符内の `>` と本当のタグ終端を区別し、終端の手前までを属性parserへ渡す。`styleCss()` の許可表と値検査は不変。親の `parent-terminator-asan-01.log` はstyles／model／model_edgesのC++20・ASan/UBSan・LSan（assert有効）をPASS。
- 実LE応答の独立再取得 `parent-render-input-01/entries.json` を最新ソースから作り直したQt検証器 `parent-render-terminator-01` で描画し、`parent-real-qt-terminator-01.log` と同runの `render/render-result.json` が4辞典全タブPASS。MYPAEDIAは20pt・赤字11 units・unsupported警告0。先行 `atok-markup-20261022-01/parent-mypaedia-terminator-20261023-01/` は旧stageのmountにMYPAEDIAが含まれず3辞典しか返らなかったため、MYPAEDIA成功の根拠には使わない。今回の描画成功は製品資産全体を読取専用mountする別runnerの4辞典応答による。タブ順の8回繰返し修正受入と追加4辞典・SOUNDの確認は未完了。
- parser修正後の全体CTest `parent-terminator-ctest-01.log` は62/62・91.78秒PASS。続けて親が恒久fixtureへI1〜I3の `>` 終端、閉じていない引用符、slash後の属性拒否を追加し、`parent-terminator-asan-02.log` でPASS。全体CTestはこの追加前の版であり、タブ順修正後に最新全体を再実行する。
- タブ順coderのHTTP503中断後、同担当が再開して `src/worker/main.c` のみ修正した。現native storeを既存の厳格なprofile readerで読み、日本語→英語の各30枠を数値順で照合する。設定のbasenameを複数metadata pathが持つ場合は曖昧として対応付けず、未登録pathとともにLE順で末尾に置く。設定不正・読取不能はLE順へfallback。設定は並び順だけに使い、LEのenabled状態や資産アクセス認可を変えない。復元用original_pathは並べ替え前に確保し、表示ID・公開済みmask・検索のidentity pathは並べ替え後の配列を共有する。
- 親はfixture linkへnative_store／dicset_profileを追加し、`test_electronic_order.c` を恒久追加した。private tmpfs内の合成storeだけでslot1〜3／10・11・30の数値順、重複登録、同basenameの曖昧さ、Unicode、大小文字区別、設定欠落／不正／過大な権限のfallbackを検査する。`parent-order-backend-01.log` は通常worker再build、full readonly C32（新fixture含む）、新fixtureのASan/UBSan・LSan、Python220件2skip・20.683秒をPASS。`parent-order-collection-asan-01.log` は新依存を含むcollectionのASan/UBSan・LSanをPASS。
- 親worker `parent-order-worker-01/atok-worker` の `parent-order-green-01/` はfresh storeコピー・network none・製品roの「津」8回連続で設定順・入力不変をPASS。同replyの `parent-order-render-green-01.log`／`render/render-result.json` は4辞典のQt描画・警告0をPASS。`parent-order-navigation-green-02/` は並べ替えが必要になる2回目の収集後、駅名のelectronic:1からの参照が同じID・正式辞典名で3018 UTF-16 unitsの本文を返し、入力不変をPASS。navigation-green-01はrunnerへ渡す引数のfixture不整合で検索未到達だったため、製品失敗とは扱わない。
- 最新全体CTest `parent-order-ctest-01.log` は **62/62・89.88秒PASS**。追加4辞典・SOUNDのdisassembler結果待ちは継続。実GUI受入・導入・commit/pushは未実施。
- disassemblerの `/tmp/opencode/atok-extra-dictionaries-analysis-20261023-01/FINDINGS.md` を受領。SINMEIKAI／NIKKOKU／GENIUS系の実定義にはpx接尾辞の文字サイズ、MYPAEDIAには空のfont-style値があり、現実装の値検査で拒否することを確認。引用符なしenumは既にparserが受理しており、追加対応が必要な点とは区別する。定義の未知属性・未知値まで無警告で無視する方針へは変更しない。
- **文字サイズの先行説明を訂正**: nativeでは裸整数のfont-sizeは直接device単位、明示的なptだけがpoint換算される。過去の「単漢字48pt・駅名16pt・MYPAEDIA20pt」は旧connectorが裸整数をptとして出力したことの描画確認であり、native互換性の証明ではなかった。親の新 `test_detail_native_values.cpp` はpx／裸整数／明示pt、既知属性の空値継承、数値weight650、BASEサイズに対するsuper/sub半分を検査する。既存point試験は定義を明示ptへ修正して維持し、Qtへ18pxのpixelSize実検査も追加。`parent-values-red-01.log` でREDを確認し、model担当coderへ委譲中。
- **SOUND解析の先行説明を訂正**: analysis-03の「音声APIなし」は誤り。BasicAuxにはfmt16 WAV／fmt17 MP3を外部playerで再生する内部経路がある。ただし表示時とクリック時の起動条件は未確定で、connectorの自動再生・外部コマンド実行は今回追加しない。実MP3はID3v2 prefixを持つため現byte0同期検査では拒否する。新 `test_detail_sound.cpp` はID3付きMP3・raw MPEG・WAVの音声表示と、切れたheader・偽sync・過大ID3長・不正format拒否をRED化（`parent-sound-red-01.log`）。資源上限・未知属性診断・copycontrol保護は維持する。
- disassemblerが記録したmixed style/binary応答の違いは、probe側の取り違えかproduction collectorでも起きるか未確定。実schema2応答とpure-text定義の比較を別coderへ診断依頼中。これを理由に応答count／相関検査を緩めたり、無条件で取得方式を変更したりしない。
- **mixed-frame仮説の訂正**: `/tmp/opencode/atok-extra-responses-20261023-01/FINDINGS.md` の独立検証では、保存containerのbatch-all／pure-sweep／single-keyすべてが同じMYPAEDIA EXT01定義だった。別pathへのnegative試験が同じseq0抽出filenameを上書きしていたため、抽出済みファイルだけを見ると異なる定義に見えた。production collectorの3回連続応答で資源と要求keyの対応は安定し、混在cursor破損は再現しなかった。既存codec／相関検査は変えない。
- 実津／花のschema2応答で、SOUND sourceが資源として添付されない独立の不具合を発見。`parse_resource_attributes()` がIMGのときしか属性名照合を実行せず、SOUNDのsourceを無視していた。親は `test_electronic_collection.c` にSOUND source・引用符あり／なし・符号付きID・重複・IMG専用属性と似たtag名の除外を追加し、`parent-sound-collection-red-01.log` でC32 runtime REDを確認。実LEの `parent-real-sound-red-01/` も新明解のSOUNDに対応するtype3資源がないことをassertしてRED。worker担当へ最小修正を委譲中。
- modelのpx／空値／BASE継承／音声表示はcoder実装済みだが、親reviewでID3v2.2／2.3の予約flagを許容する検査漏れを発見。合成header＋MPEGの `parent-sound-flags-red-02.log` でREDを追加し、version別flag mask補正を再委譲。Qt追加fixtureの表示ID不一致と旧native-layout fixtureの裸整数point期待は親が訂正。既存point検査を削除せず、定義へ明示ptを付けて維持する。
- ID3予約flag補正後、親独立 `parent-values-sound-asan-01.log` はstyles／native_values／sound／model／model_edgesをASan/UBSan・LSan、assert有効でPASS。新2fixtureを登録した最新全体 `parent-values-sound-ctest-01.log` は **64/64・90.68秒PASS**。実SOUND資源収集修正・実辞書最終描画と、BASEがpt指定のときのEXT単位flag継承に関する追加解析は未完了。
- SOUND資源収集はworker担当がsource属性だけを追加する最小変更で修正。親の `atok-extra-responses-20261023-01/parent-sound-backend-01.log` は最終通常32bit worker再build、full readonly C32（order／SOUND回帰を含む）、collection ASan/UBSan・LSan、Python220件2skip・20.534秒をPASS。workerは同rootの `parent-sound-worker-01/atok-worker`。
- 親実LE `parent-real-sound-{tsu,hana}-green-01/` は各3回連続の同一本文・資源／入力不変をPASS。新明解の津39031は3586 bytes、花49053は3694 bytesのfmt17 ID3付きMP3として添付され、`sound-acceptance.json` が各3回の音声存在検査を記録。最終workerで4辞典の順序8回（`atok-mypaedia-order-20261023-01/parent-order-final-green-02/`）と2回収集後の駅名リンクidentity（`parent-order-navigation-final-03/`）も再PASS。
- 最新Qt検証器 `parent-render-values-01` の津は6辞典全タブ警告0。単漢字48px、駅名16px、MYPAEDIA20px、新明解／日国18px、新明解の音声indicator1を確認した。一方、花の全6辞典描画は日国の `<IMG ... type="GIF" fold="true" copycontrol="true" />` でIMG警告1となり、`parent-real-values-sound-qt-01/02.log` はRED。この画像資源自体は9979 bytesのGIFで正しく届いており、未知type属性・fold=trueの未実装は別の残件。警告は隠さず、disassemblerへ実属性の解析を追依頼した。
- 花の既知未対応日国画像を持つタブ以外の5辞典は `parent-real-hana-subset-qt-01.log` で描画・警告0をPASS（ジーニアス和英を含む）。これは日国タブも成功したという結果ではない。さらにpure-textの保存応答containerを直接読み、5追加辞典の全256 EXT keyとBASE／I定義を合成本文に適用した `parent-stylesweep-render-01/`／`parent-stylesweep-qt-01.log` は全タブ警告0。英和の実見出し本文は未取得で、GENIUSEJの結果は実定義＋合成本文の描画検査として区別する。抽出済みseq0ファイルは使わず、cross-path上書きの誤判定を避けた。
- 追加解析 `UNIT-CLARIFICATION.md` により単位flagの継承条件を確定。BASEがptの場合、EXTの裸整数／pxはflagを戻さずptとして描画される。explicit ptだけがflagをptへ変更し、super/subはEXT独自sizeより後でBASE size半分とBASE単位を上書きする。現5辞典のBASEにはpt指定がなく、実描画結果への影響はないが汎用対応に必要。親は3×3単位組合せとvertical優先順位を恒久fixtureへ追加し、`parent-unit-inheritance-red-01.log` でREDを確認。
- `IMG-FOLD-TYPE.md` はfoldのconsumerを追跡し、exact `false` のみinline、その他／未指定は独立行配置であることを確認。type属性はnativeの参照対象ではなく、wireのformatと資源bytesが形式の根拠となる。親Qt fixtureはtypeと実GIFの不一致でもwire形式で安全に描画すること、fold=false／true／TRUE／未指定のinline・独立行差、copycontrol=trueでのコピー画像除外を検査し、`parent-fold-type-red-01.log` でRED。model担当へ最小修正を委譲。turnの視覚効果・純正の独立行margin値・実GUI確認は未確定として残す。
- model担当はEXTの単位flag継承とIMGの独立行配置を修正。type属性は描画へ転送せず形式決定にも使わない。foldはexact falseだけinline、その他は独立行とし、turn=trueの警告・copycontrolの保守的な保護は維持する。親独立 `parent-fold-unit-asan-final-01.log` はstyles／native_values／sound／model／model_edgesをASan/UBSan・LSanでPASS。
- 最終ソースでQt検証器を新規buildした `parent-render-values-final-03`／`parent-real-values-fold-final-03.log` は、実本文の津6辞典・花6辞典の全タブを警告0でPASS。先行の花の日国IMG REDも解消し、326×300の独立図版が描画された。新明解の津／花とも音声indicator1。5辞典の全256 EXT keyとBASE／I定義を使う合成本文も再PASS（各 `render-final-03/render-result.json`）。これは実英和headwordの受入ではなく、既存の実定義検査という範囲を維持する。
- 最終親全体回帰 `parent-fold-unit-ctest-final-01.log` は **64/64・90.99秒PASS**。既存の井桁→井筒の保存済み実応答も最新rendererで `parent-igeta-regression-final-03.log` に再描画し、514×158図版と警告0をPASS。新たに実LEのリンク操作まで行った試験とは区別する。今回の追修正は未コミット・未導入・未push。実Wayland／XWayland受入、英和実本文、turn視覚効果、音声再生は残る制限として明示する。

### 2026-10-23 GENIUSEJのtailに残るA警告（調査・修正中）

- 利用者から英和tailのA警告と音声再生の見込みについて報告・質問を受領。起点HEADは追加辞典対応コミット `b54f827`。既存の `D AGENTS.md`／swapを保持し、実装は指定どおり `opencode/deepseek-v4.1-flash-free` のcoderへ委譲。音声再生は見込みを説明する範囲で、今回実装しない。
- 親は内部AのASCII空白付き合成検索語・末尾空白・entityの逐語保持と、C0／URL形式内部targetの拒否をmodel_edges fixtureへ追加。`/tmp/opencode/atok-tail-link-spaces-red-20261023-01.log` はruntime RED（exit134）。URLと内部検索語で同じ `c<=0x20` 制限を使っていた。coderは内部検索語だけASCII空白を許可し、C0／DEL／backslashと内部colon・slashの拒否、外部URLの空白拒否を維持した。
- coderのQt検査ではviewerのクリック経路にも同じ空白拒否があり、親の恒久fixtureが `phraseActions.size()==1` でRED。同coderへviewer内の内部検索語検査の補正を追加依頼中。親は未知リンク属性と外部URL空白の拒否も恒久化し、`/tmp/opencode/atok-tail-parent-model-asan-20261023-01.log` でmodel／model_edgesのASan/UBSan・LSanをPASS。実tail本文との照合は別free coderで継続し、この合成試験を実tail成功とは扱わない。
- 音声は配送・形式検証まで既に対応しているため、クリック再生の実装は可能と考えられる。ただし開発QtイメージにはQt6MultimediaがないことをDocker内pkg-configで確認。再生対応は依存追加・明示操作・停止／置換と寿命管理の設計・実音声の利用者手動確認が別途必要。製品指定コマンドの実行・自動再生・ホスト音声接続は今回行わない。
- model／viewer修正後のcoder全体CTestは64/64・90.67秒PASS。ただしこれは空白付き検索語を通信全層で通す受入ではない。追加のsource確認でbridge・engine・protocol・workerにも同じASCII空白拒否があると分かり、親はparser・request/reply codec・実engine mock navigation（通常／stale）・worker collection検索の恒久fixtureを更新した。既存の不正target空白ケースはTABへ置き換え、C0等の拒否を維持。`/tmp/opencode/atok-tail-pipeline-red-20261023-01.log` は4試験すべてRED、`atok-tail-worker-spaces-red-20261023-01.log` はC32 runtime RED。free版coderへ内部検索語の空白guardだけの追修正を委譲した。未知リンク属性・外部URL空白の拒否は維持する。
- 通信4層の修正は各1行の空白境界変更のみ。coderのfull CTestは64/64・90.37秒、full readonly C32／collection sanitizerもPASS。親独立 `atok-tail-parent-backend-final-20261023-01.log` はfull readonly C32・64bit collection ASan/UBSan・LSan・Python220件2skip（20.851秒）をPASS。既存のsource ID・stale・readonly・path認可やUTF検査・長さ上限は変更しない。親の最新全体CTestと実tailの本文照合は継続中。
- 親最終全体CTest `/tmp/opencode/atok-tail-parent-ctest-final-20261023-01.log` は **64/64・91.30秒PASS**。通常32bit workerも `atok-tail-parent-worker-20261023-01/atok-worker` へ再build成功（`atok-tail-parent-worker-build-20261023-01.log`）。実tailとの照合は別free版coderで継続中。合成複合語リンクの成功を利用者報告の解消とはまだ扱わない。
- 利用者の停止・continue依頼に従い、診断coderのcancel通知を確認後に同セッションへcontinueを送信したが、context上限で再開に失敗。同じ `opencode/deepseek-v4.1-flash-free` の新規セッションへ短い引継ぎと保存証跡を渡し、実本文の診断を完了した。有料モデルへの手動切替はしていない。
- `/tmp/opencode/atok-geniusej-tail-20261023-01/tail-actual-render-20261023-01/FINDINGS.md` は実GENIUSEJ tail本文のA警告原因を確認。空白付きの6参照はtail end／tail finと、角括弧付きsense識別子を含む4参照。旧modelでは空白なし4件だけを認識し、修正modelでは10件すべてを認識してA／閉じAの警告が0。本文はEnglish-direct rawdic GETで取得しstate_same=1、readonly mutations=0を記録しているが、probeは応答保存後のdlcloseで異常終了した。実GUI・公開workerによるheadword取得／参照先検索の成功とは区別する。製品本文・タグの詳細はGit外の証跡に限定する。
- 親も最新リポジトリのmodelをDockerで新規compileして、保存済みtail本文・資源manifestを再描画。`/tmp/opencode/atok-tail-parent-actual-render-20261023-02.log` は内部リンク10件・画像28件、A／閉じA警告0を確認。ただしIMG警告1・SOUND警告4は残り、全警告0とはしない。01はmanifestの相対pathを誤った作業directoryから解決して資源を読めなかった試行であり、資源描画の根拠には使わない。02はmanifestに合わせた作業directoryから実行した。今回の変更は未コミット・未導入・未push。

### 2026-10-23 詳細窓の初回表示前Endを即時表示要求へ

- 候補窓が表示され、現在候補のdetail availability metadataに用例または電子辞典が示されているとき、初回表示前に押されたEndで既存の1500ms予約を即時化する。ENSURE_DETAILがin-flightならその要求を重複させず、完了後のGET_DETAIL／辞典取得へ同じ即時意図を引き継ぐ。detail queryが既にin-flightなら重複要求しない。Endのpressと対応releaseは従来どおりworker／入力先へ転送しない。表示済み状態でのEndは従来のviewer next-tab操作を維持する。
- 通常の自動初回表示1500msと既存のepoch/session/ordinal/context/focus/lifecycle guardを維持する。Endの即時要求状態はfetch invalidation／hide時に消去し、候補窓非表示時のEnd動作、ATOK 3値設定との連動、音声再生は対象外。仕様と手動確認手順を `docs/electronic-dictionary-popup-design.md`、`docs/detail-window-desktop-test.md` に追記。
- 親RED `/tmp/opencode/atok-end-immediate-red-03.log` の2件は修正前にそれぞれ1秒deadlineで失敗。homonym-onlyのfixtureはavailability bitと候補marker `▶` を追加して、実装対象を正しく表すよう調整した（失敗期待の緩和ではない）。最初の統合CTestでは同fixtureの旧comment期待だけが不一致で1件失敗したため、marker metadataに即した期待値へ更新。
- Docker開発image `atok-x3-fcitx5:detail-qt6-cjk`、`--network none`、repo read-only mount、`/tmp:exec`でDebug構成・build・full CTestを実行。最終buildは `/tmp/opencode/atok-end-immediate-final-build.log`、full CTest `/tmp/opencode/atok-end-immediate-final-ctest.log` は **50/50 PASS・89.10秒**。End-immediate同音語のみ／辞典＋同音語の両回帰、既存detail engine、automatic delay／heartbeatを含む。初回1500ms自動表示の維持はfull CTestで確認。
- 実GUI試験はしていないため、Wayland／KWin／XWaylandでの表示・Endの受入は未確認。ホスト設定／実ホーム／製品データは変更せず、install／commit／pushも未実施。`D AGENTS.md` と `docs/.gui-trial.md.swp` は作業開始時からの状態を維持。

### 2026-10-23 End即時表示・親の独立最終検証

- 親が回帰を追加し、Ensure応答を250ms遅延、その途中でEndを再押下。用例のみ／用例＋辞典の両経路で初回1秒以内の本文到達、Ensure／GET_DETAIL／辞典照会の重複なし、初回next未送信、End releaseの消費を確認。
- `atok-x3-fcitx5:detail-qt6-cjk`、network none、repo ro、exec tmpfs内の独立Debug buildで `ATOK_BUILD_DETAIL_VIEWER=ON`。`/tmp/opencode/atok-end-parent-final-build-01.log` と `/tmp/opencode/atok-end-parent-final-ctest-01.log` は **61/61 PASS・90.01秒**。これは当該構成の全登録テストであり、過去の別構成64件と同一件数ではない。
- 先行baselineは48/48・87.34秒の完了ログが残ったがshell全体が120秒制限に達したため、最終受入根拠は上記の正常終了した独立実行とする。最初のRED／RED-02はscratchディレクトリ不足／noexec上のhelper起動失敗があり、機能REDの根拠には使わない。
- 手動確認手順を「取消しで詳細窓を閉じ、新たな変換で初回Endを試す」へ明確化。実デスクトップ受入、設定連動、候補窓非表示時のEnd、音声は未確認／対象外のまま。設定取得解析はDisassemblerで継続中。commit／push／installなし。

### 2026-10-23 ATOK補助窓表示設定・Disassembler調査結果

- 調査成果物はGit外 `/tmp/opencode/atok-douon-window-setting-20261023-01/FINDINGS.md`。製品実行なし、既存解析・既存matrix証跡とDocker内のread-only解析による報告である。今回新規に保存／取得を実測したものではない。
- GUIの3値は `[入力・変換] 同音語用例の表示`／`同音語用例の遅延表示` の2ラベル値へ対応。しない=(しない,しない)、する=(する,しない)、する（自動）=(する,する)。item id 0x2bf/0x2c0、codec2。1500msはBasicAux側既定値であり、このプロファイルの数値ではない。解説表示は別key。
- 取得候補は既存BasicAux index4 GetProperty `0x04200003`、single-key envelope `[5,2,cmd,token,1]`＋section/key。通常roleはidle時の既存gateを維持し、FOP書込拒否を緩めない。既存matrixが確認したのは各key独立の保存・再読・worker再起動保持であり、3値組合せの動的round-tripやGUI・入力効果ではない。欠落値の扱いと保存後FE再取得も実装時の確認事項。
- 設定連動は未実装。利用者は `ebfd576` のEnd即時表示について「OK直ってる」と報告し、広辞苑「京都」のUnsupported多発修正を新たに依頼。free coderで診断を開始した。ホスト導入／設定変更／新規commitは行っていない。

### 2026-10-23 広辞苑「京都」Unsupported診断・書式保持RED

- free coderの実API診断は `/tmp/opencode/atok-koujien-kyoto-20261023-01/FINDINGS.md`。通常workerによる京都Query19 schema2を3回反復して本文・応答資源同一、入力不変、worker exit0。KOUJIEN本文は取得できるが資源は0件で、workerのdecoded-resource-capによる全資源省略が原因。Qt modelでEXT30×4／EXT20×1／I1×23／IMG×2、別途SOUND×1警告を確認。書式と画像を合成補完するとSOUND type="MP3"拒否だけが残る。個別資源のサイズとnative属性意味は未確定。
- 親は `test_electronic_collection.c` の既存150000-byte binary超過fixtureに、本文だけでなくBASE／EXT定義2件を維持する検査を追加。decoder budget<=128KiB検査は維持。Docker bookworm C32で `/tmp/opencode/atok-kyoto-parent-style-retention-red-02.log` がresources==2でRED。最初のQt imageは32bit開発ヘッダ不足でコンパイル不能、機能REDとしては扱わない。
- safe bounded batchingによる無関係の書式保持をfree coderへ委譲。DisassemblerへSOUND typeの消費側と京都の個別資源サイズ調査を依頼。上限拡大retry・未知警告抑制・実home接続・製品資産のGit追加は禁止を維持。まだ修正完了・実GUI受入とはしない。

### 2026-10-23 京都資源batch実装・親の実取得

- free coder本人が実装。最大8キーのbatchが同一128KiB decode上限へ達したときだけ小さいキー集合へ分割し、単一超過資源を省略。query全体最大64回・合算96KiB予算を維持し、各batchとborrowed reply cleanupまでreadonly／state hash／出力抑止を検査。後段異常時に先行batchの部分応答を送らない。初回coderは親の役割分担を誤解し再帰coder起動を試みて停止したが、委譲済みcoder本人として実装するよう明確化後に再開。
- coder追加fixtureのwire parserと予算期待を親がレビュー指摘し修正。元の親REDとbudget<=128KiB検査を維持し、巨大資源と小さい資源の共存・合算予算・後段malformed／cleanup副作用を検証。coderのC32 full readonlyおよびcollection ASan/UBSan/LSanはPASS（`/tmp/opencode/atok-kyoto-resources-readonly-c32-final-01.log`、`/tmp/opencode/atok-kyoto-resources-collection-asan-final-01.log`）。関連fixture結合試行のASan DEADLYSIGNALは個別再実行PASSと区別する。
- 親は通常worker `/tmp/opencode/atok-kyoto-resources-worker-20261023-01/atok-worker` を既存隔離runnerで実行。network none・製品ro・元fresh storeの新コピー・UID1000・passwd ro・実home非接続。`/tmp/opencode/atok-kyoto-parent-capture-20261023-01/capture/query.json` はstatus ok、3回一致・入力不変。KOUJIENは10資源（BASE、EXT48/32、I1、画像0..5）を取得、音声3621は省略されたまま。これはまだ実GUI受入や全警告解消の根拠ではない。実資源Qt再描画、親独立試験とSOUND解析を継続中。
- 親独立再検証も完了。Qt viewer有効のDebug全CTest61/61・90.62秒（`/tmp/opencode/atok-kyoto-parent-batch-ctest-01.log`）、full readonly C32（`/tmp/opencode/atok-kyoto-parent-readonly-c32-01.log`）、collection C32とASan/UBSan/LSan（`/tmp/opencode/atok-kyoto-parent-collection-c32-01.log`、`/tmp/opencode/atok-kyoto-parent-collection-asan-01.log`）をPASS。実GUI受入ではなく、SOUND対応はまだ未実装。

### 2026-10-23 京都の実資源Qt再描画・SOUND type回帰

- `/tmp/opencode/atok-kyoto-batched-render-20261023-01/FINDINGS.md` は親の実capture全4タブをQt offscreen再描画。広辞苑のEXT30／EXT20／I1／IMG警告30件は解消、辞典内リンク19件・画像2件、他3タブ警告0を確認。全10資源のbase64・長さ・SHA256を照合、画像6件の合計1234bytes。合成資源で補完していない。残るSOUND警告は1件。workerの各回decoded-resource-capは1件で、aggregate／batch-call上限ではない。logにkeyがないため音声3621との対応は応答差分による判断。
- 親は `test_detail_sound.cpp` へsource＋type="MP3"と実MP3 fixtureの受理、missing bytes／未知属性の拒否を追加。C++20による `/tmp/opencode/atok-kyoto-parent-sound-type-red-02.log` でRED（01はC++17指定ミス）。free coderが観測済みのMP3表記だけを許可する最小model修正。wire format／payload検査は上書きしない。親は未知type、不正MP3、誤wire formatの拒否も追加し、最終全体試験を再実行中。音声データ自体が省略されている実京都の残り1警告は、このgrammar修正だけでは消えない。native意味・個別サイズはDisassembler結果待ち。
- SOUND type修正・追加の拒否回帰を含む親独立最終build／CTestは `/tmp/opencode/atok-kyoto-parent-final-build-01.log` と `/tmp/opencode/atok-kyoto-parent-final-ctest-01.log`、全61/61・90.24秒PASS。実GUI・残る音声1件は未解決、commit／install／pushなし。

### 2026-10-23 京都SOUND解析確定・利用者による範囲決定

- Disassembler成果 `/tmp/opencode/atok-koujien-kyoto-20261023-02/FINDINGS.md`。Docker network none・製品ro・fresh storeで京都音声3621はfmt17 MP3、26segments、decoded376704bytes。単一資源の範囲取得はなく、キー分割でも現行128KiBへ収まらない。音声以外の小資源を保持する今回のbatch修正で30警告を解消する一方、音声1警告は残る。
- 純正はSOUND type属性の値を形式選択に使用せず、wire fmtKindで選択する。親の追加回帰に基づきfree coderがMP3限定を撤回、任意type値を許容し形式overrideなしへ変更。type="MP3"でもwire16＋valid WAVはWAVとして表示し、不正bytes・誤wire形式・未知の他属性・欠落資源の拒否を維持。coderの通常／ASan・UBSanはPASS、親の再度の全体試験は `/tmp/opencode/atok-kyoto-parent-type-final-ctest-01.log` へ実行中。
- 親が「音声は残件／有限上限を再設計し転送も対応」の選択を確認し、利用者は「一旦残件」と決定。上限見直し・worker側再生案等については設計相談であり、追加実装は行わない。広辞苑観測77音声の最大384576bytes、JPEG最大226221bytesで512KiBは候補であって全辞典の保証ではない。実GUI受入・音声再生・新規commit／install／pushなし。
- 任意type値の許容を含む親独立最終Qt有効Debug build／CTestは `/tmp/opencode/atok-kyoto-parent-type-final-build-01.log` と `/tmp/opencode/atok-kyoto-parent-type-final-ctest-01.log`、**61/61 PASS・90.83秒**。書式／画像30警告の実資源描画解消、音声1警告の残件化までを今回の完了範囲とする。実GUI受入とcommit／install／pushは未実施。
# 2026-10-23 補助窓3モード設定連動の作業開始

- 利用者は京都についてSOUND以外の修正を実環境で確認し、残件①ATOK設定連動を実装、②候補窓非表示時EndをDisassemblerで並行調査するよう依頼。Fcitx独自の有効／無効項目は廃止し、ローマ字／かな入力と同様の読み取り・保存後再取得に統合する。初期設定「する（自動）」は欠落時の基本方針であり、通信失敗や不正応答を自動扱いして隠さない。
- 開始HEAD `3b9914f664b90bdc98af67755362b2c4cc7b2075`、既存のAGENTS削除・swapは保持。親REDのmanual fixtureは単一key AUX_GETへsection/key/tokenをechoし、手動設定にもかかわらず約1.5秒後に自動表示される現挙動を再現。Docker Debug build成功後、`/tmp/opencode/atok-detail-settings-manual-red-01.log` に `manual mode must not display automatically after selection delay` で失敗。buildログは同prefixのred-build-01.log。
- free coderへ実装を委譲。disabled/manual/auto、missing／不正値の区別、保存後の古い表示・予約取消し、context lifecycle、相関とreadonly制約維持を要求。Disassemblerは②の安全な現在候補特定を調査、親はバイナリ解析を代行しない。製品資産・実ホーム・ホスト設定へ変更なし、commit／push／installなし。

### 2026-10-23 候補非表示Endの調査完了・KWin依存の明記

- Disassembler成果 `/tmp/opencode/atok-end-hidden-window-20261023-01/FINDINGS.md`。本調査は既存実測の参照と静的解析であり、新規製品実行によるproduction経路の受入ではない。nativeは候補非表示でも本文更新可能だがshow通知を伴わない場合があり、FE／worker／hostのvisible前提とadapter hide時のcache消去との不整合を確認。
- 安全な拡張案はfocus・preedit・page／ordinalの整合・現在候補語全文照合、明示Endに伴う新規取得と既存世代guardを併用するもの。preedit非空単独では変換状態やcache鮮度の証明にならない。物理Endとevt14の二重注入を避け、設定は取得済みcacheを使用し、入力中にlive getterを挿入しない。IPC仕様整理・RED・非表示実LE経路の検証が必要であり、②は未実装。
- 設定欠落時はnative有効・自動相当という解析結果を得た。純正GUI radioの欠落store描画は未観測。別途利用者依頼によりREADMEへ現行Wayland横配置のKWin依存とGNOME/Mutterでそのまま使えない旨を記載。本文取得・Qt描画、KWin座標取得・通知、LayerShell表示を区分し、固定配置fallbackとbackend利用不可を混同しない説明とした。

### 2026-10-23 設定連動初版の親レビュー・追加RED

- free coder初版はDocker Debug CTest71/71・関連ASan/UBSan13/13成功と報告（`/tmp/opencode/atok-detail-settings-20261023-01/`）。workerコード変更なし、実GUI未試験、未コミット・未導入。
- 親レビューで、正常取引に含まれる別sessionのSNAPSHOTを新設定probe/queryハンドラがエラー扱いする不整合を検出。`test_detail_engine.cpp` のState/AuxGetへsession99の通知を追加し、Docker build成功後 `/tmp/opencode/atok-detail-settings-multisession-red-01.log` で詳細が届かずRED。設定GUI等のsessionが存続する場合を想定し、別sessionは無視しつつ対象sessionのidle通知を必須にする修正を要求。
- AsyncClientの新分岐がcurrent_有無の検査より前にoptionalを参照する点も指摘。親は `test_client.cpp` に正常DONE直後の余分なAuxReplyを同一writeで送り、接続をfail closedにする回帰を追加（この時点では未実行）。通常／sanitizer検証と修正を依頼。
- 元coderは継続依頼時にcontext上限エラーとなったため新しいfree coderへ引き継ぎ。実LEの2key getter形状・3モードの隔離確認も依頼。初版の合成試験成功を最終完了／実GUI成功と扱わない。既存変更・製品資産・ユーザーデータは保持、commit／push／installなし。

### 2026-10-23 複数session修正後の親独立試験（途中）

- 新coderは別session SNAPSHOTを無視し、対象sessionのidle通知必須を維持。AsyncClientのcurrent_検査も参照より前へ移動した。coderの追加回帰は通常／ASan・UBSan15/15成功と報告。一方、全74件のうち4件はworker／LE不在に伴い失敗したと報告しており、除外後70/70と全件成功は区別する。
- 親の独立クリーンbuildと全体CTestを実行中。追加15回帰の独立実行は `/tmp/opencode/atok-detail-settings-parent-asan-ctest-01.log` で15/15・16.08秒PASS。ただしこの01はCMakeに存在しない `ATOK_ENABLE_SANITIZERS` を指定していたため**通常試験**でありsanitizer成功とは扱わない。正しい `ATOK_SANITIZE=ON` の02を別途実行中。
- coderのEngine＋実worker試行はSTATE／AUX_GET完了を記録したが辞典fixture不一致でtimeoutし、総合受入にはならない。辞典に依存しない2key getterの3モード・欠落値確認を追加依頼し、実測結果待ち。②候補非表示Endと音声は未実装、commit／push／installなし。

- 親独立の正しい `ATOK_SANITIZE=ON` による追加回帰は `/tmp/opencode/atok-detail-settings-parent-asan-ctest-02.log`、**15/15 PASS・18.43秒**（ASan／UBSan、detect_leaks=1）。さらにクリーンDocker Debug全体CTestは `/tmp/opencode/atok-detail-settings-parent-final-ctest-01.log`、**74/74 PASS・104.18秒**。coder環境で報告された4件の失敗はこの親実行では再現せず、除外なしで全件成功した。実LE読み戻しの限定試験はまだ結果待ちであり、実GUI受入とは区別する。

### 2026-10-23 実LEの補助窓2key読戻し・今回の完了範囲

- 限定試験 `/tmp/opencode/atok-detail-settings-worker-get-20261023-01/FINDINGS.md` を親が確認。Engineとbyte-for-byte同一の90-byte `AUX_GET`、整数 `[5,3,0x04200003,1,2]` とsection／2keyを使用し、実normal worker＋製品LEで4/4PASS。応答は全ケース `[7,5,0x04300003,1,1,0,2]`、文字列はsection・key・value・key・valueの5件で、実装のparserと一致。
- 独立したfresh store4件の結果: 欠落=(空,空)、無効=(しない,しない)、手動=(する,しない)、自動=(する,する)。全ケース入力state不変、normal worker exit0、設定seedもexit0。非default値は各コピー内への既存native Save/Finishで保存し、別起動workerで読み戻した。network none・製品／runtime ro・UID1000／passwd・同一UID peer・実home非接続を維持。
- 今回は①設定連動の実装・回帰とREADMEのKWin依存整理を完了範囲とする。実GUIの保存後反映や入力経路別受入は利用者の手動確認が必要。限定getter成功を、辞典fixture不一致で終了した別Engine試行の成功へ読み替えない。②は調査のみ、音声は残件、commit／push／installなし。

### 2026-10-23 a18895cの実GUI不具合・保存遷移の切り分け

- 前項の変更は利用者依頼で `a18895c` としてコミット済み。その後利用者が「する（自動）→するでも自動表示、しない→するで表示されず、設定画面も起動しなくなる」と報告。実GUIの設定連動は未受入・不具合ありとして再開。前回の各モード起動／別worker読み戻しでは同一Engineの保存後連続遷移を検証できていなかった。
- 親の新規限定試験 `/tmp/opencode/atok-detail-settings-live-parent-20261023-01/check_live.py` は、同一worker・同一ordinary sessionを保持し、GUI sessionを都度CREATE→native Save2key→Main Finish→通常session getter→DESTROYとした。auto→manual→disabled→manual→autoの5遷移すべて保存値と一致、各getter前後state不変、worker exit0。従ってこの限定経路では製品の保存／通常role読み戻し不良を再現せず、Engine／AuxServiceのcallbackやfocus／待機制御の診断を継続する。
- Docker network none・read-only root・製品／runtime ro・独立empty fresh store・UID1000/passwd／peer同一UIDを維持。実home非接続・元資産不変。診断をfree coderへ委譲し、まだ本実装修正は依頼していない。利用者へ設定画面起動試行時のFcitxログを依頼。commit／install／pushなし。

### 2026-10-23 同一Engine保存後の手動表示RED

- 診断の静的候補は `/tmp/opencode/atok-detail-settings-save-transition-20261023-01/FINDINGS.md`。失敗Save callbackからclient abortへ進む経路、styleFinish単独ではproperty transactionが完了しない仕様、focus不在／busy時probe再試行の条件を確認したが、実GUIの最終送信順やabortの有無は未実測。診断agentへ純正隔離GUI経路または外部harnessでの動的切り分けを継続依頼。
- 親は `tests/fcitx5/test_detail_save_engine.cpp` とCMakeに恒久回帰を追加。同一Engine＋実AuxServiceへGUI peerがCreate→NativeAuxSave2key→MainFinish0a→Destroyを送り、手動→無効→手動の各設定の後に新入力・1.8秒非自動確認・手動End表示・確定とGUI再接続を行う。deactivate／activateありとなしを比較。
- Docker buildは成功（`/tmp/opencode/atok-detail-save-parent-build-01.log`）。`/tmp/opencode/atok-detail-save-parent-tests-01.log` でactive caseが `manual End must work after save/reenable` によりRED、inactive caseはPASS。設定getterだけでなく保存callback／queue／表示までを検査する初の連続保存回帰である。GUI再起動不能の完全再現ではないため、利用者症状全部の再現とは扱わない。
- 別free coderへこのREDの実装修正を委譲。busy queue時のprobeとdeferred key解放、GUI cleanupの順序を重点確認し、Save失敗や不正Finishの安全検査は推測で緩めない。commit／install／pushなし。

### 2026-10-23 利用者pushのreportと再現試験の照合

- 利用者依頼で `git fetch origin` のみ実施。`origin/report/electric-dict-20261021` の `e8b8aa7`、`docs/evidence/electronic-detail-runs/20261023T064033Z-47e0c3fb/{REPORT.md,diagnostics.log}` をgit showで読んだ。merge／pull／cherry-pickはせず作業変更を維持。ログの管理外コピーは `/tmp/opencode/atok-user-report-20261023T064033Z-47e0c3fb.log`。
- 978行の採取ログには辞典prepare失敗が5回（387/408/441/805/813行）、engineの辞典要求code5と対応。ただし保存callback・設定getter・GUI起動拒否やabort文は収集されていないため、親の保存後手動End失敗REDと同じ原因であると確定できない。後段にもcommit／focus遷移があるが、since収集で操作時刻を特定できず、利用者の不具合発生後も入力が継続した証拠とは断定しない。
- reportのRepository HEADは `3b9914f`。collectorは収集元のgit rev-parse HEADを記録する仕様で、installed/running binaryのversionを測るものではない。古いbundleを実行したと断定しない。現collectorのENGINE_REASONSには新しい `settings_changed` がなく、該当行が原ログにあっても採取されない。採取ログに無いことを「callback／refreshが起きなかった」と読み替えない。
- 実装担当coderへ照合結果を共有。再現済みqueue問題の修正は継続するが、実GUIの全症状解決という主張はしない。固定enum／数値だけの保存・設定取得状態診断の拡充が必要な可能性がある。プライバシー許可表を広げて生ログや設定値を収集しない。

### 2026-10-23 queue競合の最小修正・追加回帰

- coderが親REDの原因を確認: SaveCallback後のState probe完了時にGUI Destroy等がqueueへ残り、`client_.busy()` が真のため取得を中断、detailMode Unknownのまま次入力を処理していた。最小修正はbusy条件だけを除去し、focus喪失検査は維持。getterをqueue末尾へ予約しreadback完了までdeferred keysを保持する。正常Native Save/Finish認可や不正replyの検査は緩和しない。
- coderはactive／inactive2保存回帰をsanitizer有効DebugでPASS報告。親は次キー先行（getter200ms遅延・保存後readback追越し禁止）、取得エラー後の通常入力とGUI再接続、遅いDestroyの3ケースを追加し、全体Debug／保存回帰ASan・UBSanを独立再実行中。全GUI症状の受入ではない。
- 親はcollectorへ `settings_changed` を安全に残す検査を追加し、`/tmp/opencode/atok-detail-settings-report-reason-red-01.log` でRED。設定値・path等は引き続き省略し、固定enum1件のみを許可する最小実装を別coderへ委譲。既存reportは上書きしない。commit／install／pushなし。

- queue修正と親追加回帰の独立検証が完了。Debug全体CTestは `/tmp/opencode/atok-detail-save-parent-final-ctest-01.log`、**79/79 PASS・136.95秒**。ASan／UBSan・detect_leaks=1の保存回帰は `/tmp/opencode/atok-detail-save-parent-asan-ctest-01.log`、**5/5 PASS・33.29秒**。取得エラー時もGUI peerの次回Save／Destroyと通常入力が通ることを確認。ただしmenu起動・純正GUI・実Wayland／XWaylandの受入は対象外で、起動不能解消や自動→手動の実環境全症状の修正完了はまだ主張しない。

- collectorの採取漏れ修正が到着。変更はENGINE_REASONSへの既存固定enum `settings_changed` 1件の追加のみで、設定値・path・生ログの採取は拡大しない。親独立Dockerのreport／report_commit関連5testsもPASS（`/tmp/opencode/atok-detail-settings-report-parent-green-01.log`）。過去のsanitized reportから元々除外された行を復元するものではない。queue修正と新回帰を含め未commit／install／push、実GUIでの起動不能は未確定のまま。

### 2026-10-23 利用者依頼の設定診断拡充RED

- 利用者が診断ツール拡充と、完了後の既存修正との一括commitを依頼。push／installや実環境設定変更は依頼されていない。
- 診断方針は固定 `component=settings` のsave_callback／refresh／probe_queued／probe_done／query_queued／query_done／gui_open／gui_blocked／client_failure。既知reasonとuint/boolだけでready・focus・queue・世代等を記録し、設定値／mode名やmode数値／本文／入力／path／生失敗文字列は出さない。既知fieldの不正値や重複をrejectし、未知fieldはdropする。
- 親はcollectorの正常イベント・不正enum／値／重複と機密field省略の回帰、および保存Engine fixtureでのtrace採取とsave／probe／query6event存在検査を追加。Dockerで `/tmp/opencode/atok-settings-diagnostics-collector-red-01.log` と `/tmp/opencode/atok-settings-diagnostics-engine-red-01.log` がRED、Engine buildは成功した。free coderに最小実装と関連全試験・説明を委譲。実GUI起動不能の修正完了とは主張しない。

### 2026-10-23 3連続失敗後の親レビュー

- 利用者の追加方針に従いcoderを停止し、差分と実失敗ログを親がレビュー。`/home/khiyowa/ATOK for Linux X3/docker-build-full/ctest.log` の失敗はASanクラッシュではなく `ATOK installed detail viewer unavailable or unsafe` の後に本文待ちdeadlineでabortしていた。host build dirは775・owner1000、コンテナではroot実行であり、safeExecutableの親directory検査に抵触する。
- 親は**同一ASanバイナリ**で比較実験: 元build dirを `/tmp/build:ro` にmountして実行するとexit134（`/tmp/opencode/atok-settings-review-unsafe-path-01.log`）、コンテナtmpfs内の700 `/tmp/build` へ同じbinaryをcopyするとPASS（`.../atok-settings-review-safe-path-01.log`）。環境原因はこの比較で確認し、未確認のPIE／増分不整合説と区別した。製品側の安全検査を緩めず、ホストbuild dirのchmod／削除もしない。
- 診断差分には、query_doneを完了処理より前に記録しokでもsettings_pending1・attempted0・ready0、request0となる問題と、未使用queryDoneReason引数があった。親は完了後stateと実requestを必須とする追加回帰を作成し、安全private buildで `/tmp/opencode/atok-settings-review-completion-red-01.log` にREDを確認。coderへ完了処理の整理（parse一度・固定reason・完了後flags・実ID）とenqueue成功前okログの是正を指示して再開。
- 以後はcontainer-local tmpfs private buildで全Debug／保存sanitizerを実行する。親はPython全unitも独立実行中。commit／push／installなし。

- 親Python全unit初回 `/tmp/opencode/atok-settings-diagnostics-parent-python-01.log` は223tests中7fail・3error・2skip。7failとmatrixのUIDerrorはroot実行禁止の期待を満たさない実行条件、PropertyAux builderrorは外部IIIMF指定なし／build出力未準備という実行条件だった。一方、退役APIのsubstring guardが `finishDetailSettingsReadback` の `SettingsRead` に反応する実在の命名衝突もあった。guardを弱めず内部helperを衝突しない名前に変えるようcoderへ指示。Python再実行はUID1000・passwd ro・外部IIIMF ro・/src/buildのみuid1000のexec tmpfsとし、repo本体roを維持する。

### 2026-10-23 設定診断の実装修正完了・親最終検証

- free coderが `completeDetailReadback` への改名、parse一度、query_doneの完了後flags／実request ID、enqueue成功後のみokを出す修正を完了。設定値・mode値・本文・入力・path・動的エラー文字列は記録しない。既存の安全検査とfocus喪失検査を維持した。
- coderの最終証跡は `/tmp/opencode/atok-settings-diagnostics-final-20261023-01/FINDINGS.md` と同directoryのlogs。Python222件（2 skip）、Debug CTest79/79、ASan/UBSan保存5/5が成功。Python初回のpasswd entry不在はread-only passwd mountで解消し再実行した。親も独立最終検証中。
- 再採取の操作と期待結果を `docs/electronic-detail-report.md` に追記。実GUI起動不能の解決やnative Wayland／XWaylandの受入成功は未確認。利用者承認の一括commitのみ予定し、push／install／ホスト設定操作は行わない。既存AGENTS削除・swapは除外する。
- 親独立Python全unitは **222件・2 skip・38.596秒、OK**（`/tmp/opencode/atok-settings-diagnostics-parent-python-02.log`）。UID1000、passwd／外部IIIMF／repoはread-only、build出力だけUID1000のexec tmpfsを使用。親独立Debug＋ASan/UBSan・LSan保存回帰も **5/5 PASS・32.98秒**（`/tmp/opencode/atok-settings-diagnostics-parent-asan-ctest-02.log`）。コンテナ内700 buildを用い、安全検査・期待値の緩和なし。
- 親独立の最終Debug全体CTestも **79/79 PASS・137.39秒**（`/tmp/opencode/atok-settings-diagnostics-parent-final-ctest-02.log`）。全試験を除外なしで完走し、利用者承認の保存後queue修正・設定診断・collector・回帰・関連文書を一括コミット対象とした。既存AGENTS削除・swap・製品資産・管理外ログはstageしない。実GUI受入・導入・pushは実施しない。

### 2026-10-23 利用者確認・無効設定時の候補マーク残留RED

- 保存後queue修正と診断拡張は `7a68aae` としてcommit済み、push／installはエージェントから実行していない。その後利用者から、純正GUIの表示「しない」が電子辞典検索tabの「電子辞典を検索する」も連動して無効化するとの観測あり。この連動は今回変更対象にしない。
- 利用者環境では自動→無効で詳細窓は止まるが、用例／電子辞典の存在マークだけ残る。親の静的確認でもLookupListは表示modeに関係なくdetailFlagsの `▶`／`＞` を追加していた。既存無効回帰もマーク残留を期待していたため、無効では元注釈だけを保持する期待へ修正し、用例＋辞典両flagを与えた。保存連続回帰にも手動→無効→手動の注釈抑止／復帰検査を追加した。
- 親Dockerの安全private buildで2回帰がRED（`/tmp/opencode/atok-disabled-markers-red-01.log`、2/2失敗、build成功）。単独無効caseは既存候補注釈検査で失敗し、保存caseは無効cycleの表示確認時にabort。free coderへdisabled時だけの表示抑止と復帰・既存注釈保持を最小実装するよう委譲。worker metadata、通常入力、辞典検索の安全検査、Unknown／Failed時の既存policyは変更しない。
- 利用者は設定画面再表示不能には今回は未遭遇。これを解消確認とは扱わない。今回追加修正のcommit／push／installおよびホストGUI操作なし。

- 利用者が追加訂正: 表示OFF時の強制連動は設定画面側の責務であり、用例マークはウインドウ表示設定、電子辞典マークは「電子辞典を検索する」に連動させる想定。「表示する＋電子辞典検索OFF（用例のみ）」の経路が存在するはず、との指摘。親の両マーク一括mode制御という初期方針は不十分と認め、coderへ実装確定を止めて既存metadata／検索設定取得経路を調査するよう依頼。先のREDはdisabled状態しか検証しておらず、独立設定の正しさを証明しない。設定キーやnative挙動を推測で追加・断定しない。
- 続く利用者指示により、coderの今回の実装は用例 `▶` のみへ限定。電子辞典 `＞` の付加と検索処理は維持する。親は両flagの無効fixtureでも辞典マークを残す期待（`ordinary-short-comment ＞`）へ変更し、manualへの復帰時は `▶＞` を期待する。実ユーザーのGUI連動を模擬する試験ではなく、connectorが表示設定だけで辞典マークまで落とさないことを検査する。
- 親の既存docs／管理外FINDINGS検索では「電子辞典を検索する」の正確な設定key・値・意味の確定成果は未発見。disassemblerへ既存成果の再確認と対象設定だけの解析を委譲（`ses_e97bf8ae4ffeV9Es4flD7o0X9f`）。既存の表示／遅延2key成果と区別し、section/key/値、GUI強制連動、metadata/queryへの反映、独立ケースを調べる。実装先行・キー推測・ホストGUI操作をしない。親は用例のみの修正済み回帰をDockerで実行中（`/tmp/opencode/atok-homonym-marker-only-*-01.log`）。
- 親の用例のみ期待の回帰も2/2 RED（`/tmp/opencode/atok-homonym-marker-only-tests-01.log`、6.86秒、build成功）。coderに共有後、LookupListの `▶` のみ抑止と、設定取得完了後のfocus／stateガード付き候補再描画が実装された。電子辞典設定やmetadata/query自体は変更していない。
- coderのsanitizer有効全体CTest報告は78/79。失敗は親追加testの `detail_save_engine_probe_failure` で、取得が失敗してmode=Failedのときにもcycle1を無効とみなした注釈期待が原因。ユーザー指定の今回は確定Disabledだけを変更し、Unknown／Failedは現状維持という範囲に合わせ、親が `cycle==1 && !probeFailure` のときだけ `＞` を期待し、それ以外は `▶＞` と訂正。無効設定の取得成功ケースでは引き続き `▶` 非表示を必須とする。
- 親はクリーンprivateコンテナでsanitizerなしDebug全体と、ASan/UBSan・LSanの保存／無効／手動回帰を独立実行中（`/tmp/opencode/atok-homonym-marker-parent-{debug,asan}-*-02.log`）。coder報告のsanitizer有効78/79をsanitizerなしDebug全体PASSと読み替えない。未commit／push／install、電子辞典設定のdisassembler解析待ち。
- 親独立ASan/UBSan・LSanの関連回帰は **7/7 PASS・38.34秒**（`/tmp/opencode/atok-homonym-marker-parent-asan-ctest-02.log`）。保存5ケース、手動、無効を検証し、取得失敗ケースも成功した。sanitizerなしDebug全体は引き続き実行中。
- 親独立のsanitizerなしDebug全体も **79/79 PASS・136.57秒**（`/tmp/opencode/atok-homonym-marker-parent-debug-ctest-02.log`）。用例マークのみの変更はコンテナ回帰を完走した。電子辞典検索設定の解析結果は未着、実GUI受入・追加commit／install／pushは未実施。

### 2026-10-23 電子辞典検索設定の既存解析再発見・初回解析レビュー

- disassembler初回成果: `/tmp/opencode/atok-electronic-search-setting-20261023-01/FINDINGS.md`。既存包括解析の `g_DrmSearchProfItem` index0、item0xbb8、section `辞書引き`／key `検索`、category0x40000000。過去の `settings-audit-20261019-01/matrix-parent-final-02/cases/001-g_DrmSearchProfItem_0.json` にbaseline空、しないへの保存ack、再読・2世代exit0の実測があった。先の親検索で見つからなかったことを「未解析確定」とはしない。schema既定はするだがfresh Getは空、ordinary role Getは未確認。
- GUI連動の静的解析は今回新規。PropertyAuxのSetProperties／GetPropertiesが表示OFF時に検索チェックをOFFへ調整・保存し、検索をONへ変更すると確認後に表示を自動へ戻す経路がある。検索をOFFにする場合は表示設定を変えないため、利用者指摘の「用例のみ」経路と整合する。一部runtime flagの意味と純正GUIの空値描画は未確定。
- 初回成果は検索OFFがmetadataへ反映されず追加getter必須と結論したが、同じ報告がcore InitDrmIFの `tag_DRMIFDATA_EX+0x1ec==0` によるGetSearchStatus無効化と当該fieldの設定key対応未確定を記載していた。親は間接反映の可能性が排除されていないとレビューし、結論の確度を留保した。disassemblerへ既存証跡だけで限定再確認を依頼、元成果を上書きせずREVIEW.mdに追記するよう指定。単独key文字列不在・connector未取得だけで非反映を断定しない。
- disassemblerから/tmp容量不足の報告あり。追加大容量dump・任意清掃・保存先変更・実LE実行は依頼せず、製品ro／repo無編集の静的確認に限定。電子辞典側のgetter・marker/query変更は未実装、用例のみ修正の検証済み差分は保持。
- 限定再確認の成果 `REVIEW.md` が到着。初回の「検索OFFはavailabilityに反映されない」は根拠不足・過剰断定と訂正。検索keyの記述子、共有領域からのfieldコピー、InitDrmIFでの検索状態無効化が対応し、設定が既存availabilityを抑止しうる静的経路が見つかった。初回の隣接field名対応も訂正された。元FINDINGSは保持し、訂正内容はREVIEWを優先する。
- ただしconnector実行時の共有領域へのprofile反映は未実測で、既存辞典成功例は検索ONだけだった。「追加getterが必須」は撤回し保留。次の判定案は表示ON固定で検索ON/OFFだけを変えた独立fresh storeの比較（既存runner・network none・製品ro）。ON側で対象候補の辞典検出が成功し、両側の候補／注釈／ordinal・取得結果・設定読み戻しが整合することが必要で、両側0件や試験失敗から設定反映を結論しない。追加試験・getter実装・清掃は未実施。

### 2026-10-23 利用者依頼の辞典側対応開始

- 利用者が辞典側対応を依頼。既存LEの検索設定反映を先に実測し、表示ON・検索OFFで用例のみを維持、検索ONで辞典マークとタブが復帰するよう必要な対応を行う。GUI側強制連動を変更せず、未知設定を推測しない。用例のみの検証済み修正は保持。
- free coderへ診断限定で既存runnerによる独立fresh storeの検索ON/OFF比較を委譲。表示auto固定、ON側のpositive辞典検出、設定読戻し、入力状態不変を必須とし、可能なら同workerで保存後OFF→ONも確認する。製品ro・network none・UID／peer／socket安全検査・既存overlay方針を維持。実装は親のREDと方針確定まで待つ。
- 作業開始時HEAD `7a68aae`、既存の用例修正・docs変更・AGENTS削除・swapを確認して保持。ホスト/tmpは7.7GB中残約22MBのため、ビルド／runtimeはコンテナ独立tmpfsを使用し、管理外に保存する成果は小さいlog／json／FINDINGSに限定。既存証跡削除やホストへの大容量コピーは承認なしに行わない。容量が障害なら停止して報告する。
- 診断coderが実LEのON/OFFを比較（`/tmp/opencode/atok-electronic-search-live-20261023-01/FINDINGS.md`）。表示auto固定、独立試験用storeの同一候補「津」に対してONはavailability mask2 true・4辞典、OFFはmask2 false・type19 E_ENGINE、前後入力state不変。ordinary role GetのON/OFF、同worker Save/FinishでOFF→ONの読み戻しも成功。通常workerは既存京都資源試験用binary（hashはFINDINGS記載）であり、新たなHEADのworker再buildではない。明示type20後のavailabilityで検索設定が反映されることを確認し、追加getter必須説を採用しない。
- 親は検索OFFのmetadata（用例flagのみ）とtype19 E_ENGINEを模したEngine回帰を自動／手動に追加し、**2/2 PASS・4.42秒**（`/tmp/opencode/atok-dictionary-off-engine-ctest-01.log`）。用例本文・元注釈・用例マーク維持と電子辞典タブなしを検査。既存のfallback経路がこの組合せを処理できるため、この試験は新規機能REDではなく既存動作の恒久回帰である。
- 同じEngineで表示は手動ONのまま、検索だけON→OFF→ONへ保存してマーク・用例本文・辞典タブの削除／復帰を検査する親回帰も追加し実行中。元の表示disabled時の辞典マーク残留については、Engineがdisabled時にtype20を送らない点を踏まえ、明示type20前の通常Key snapshotのflag更新を診断coderへ追加確認依頼した。same-worker Get成功だけでavailability再取得成功まで主張しない。
- 表示ON固定の検索保存ON→OFF→ON回帰も **1/1 PASS・6.38秒**（`/tmp/opencode/atok-dictionary-toggle-ctest-01.log`）。既存metadata/fallbackで用例を保ったまま辞典tabを除去・復帰できることを確認した。これは保存後新入力で各設定に対応するmetadataを返すfixtureであり、native cacheが古いまま残るケースとは区別する。
- 診断coderの追加実測では、独立OFF storeはtype20前後とも辞典flag(mask0x2、bit1)が0、独立ON storeはtype20前0・後1。同worker ON→OFF保存後の新入力はtype20前に古いflagが1で残り、type20後0となった。入力アクティブ中SaveはE_STATE拒否、Escapeで非表示にしてからのSaveは成功。FINDINGS末尾への追記として保持。これにより単に検索keyが反映されないのではなく、availability再取得不足が残留を説明することを確認。
- 親はstale cacheを保持しtype20時のみ更新するMockを追加、同Engine/AuxServiceの表示manual+検索ON→表示disabled+検索OFF→manual+検索ON回帰を追加した。disabledで元注釈のみ・本文なし、manualへ戻すと両マークと辞典本文復帰を期待する。`/tmp/opencode/atok-dictionary-stale-red-01.log` に **RED・4.41秒**（build成功）。親はsrc実装をせず、fresh free coderへavailability更新とviewer有効制御の最小分離を委譲。本文query／検索／窓をdisabled時に復活させず、安全検査を維持する。

### 2026-10-24 辞典availability修正の親レビュー介入

- 利用者の「coder困ってそう」を受け追加修正の停止・現状報告をcoderへ依頼し、親が差分と実ログをレビュー。`/tmp/opencode/debug-ctest.log` は **79/83・4失敗**、stale保存回帰はPASS。残るfcitx_ipc／aux coexist／configured／atok_disabledの最初の失敗は既存コンテナ `284880e79e6c57889a67db3dce97657db5344dc6d759e35fe9f5d2e9e1a6482a` の `/tmp/build/Testing/Temporary/LastTest.log` でも確認した。コンテナの停止・削除はしていない。
- fcitx_ipcは `race initial request order`、aux coexistは `input key before GUI`。availability関数からbridge/helper条件を全面撤去するとviewer非使用や設定Unknown／Failedでも余分なqueryが出るため、今回の必要範囲を超えた要求順序変更と判断。旧bridge有効時の動作を維持し、追加許可は確定Disabled等の必要条件に限定するようcoderへ指示。
- configured／atok_disabledは `existing candidate comment preserved`。親fixtureはtype20でflags0を返した後、通常End Keyでhardcoded flags3を再送していた。pageKeyはflagsを含まないため再queryせず復活するが、実LEのcache更新を模していなかった。親がdisabledCachedFlagsを導入しtype20で0へ更新、後続Keyにも保持するよう修正。期待値（元注釈のみ）や安全検査は変更していない。
- ソースに一時的なunconditional QDA_SNAPSHOT fprintfとflag配列全出力が残っていたため、最終実装から除去するよう指示。既存固定schema診断を維持し、追加getterや両マーク一括抑止へは方針変更しない。限定失敗4件＋stale回帰→全体→sanitizerの順で再開を指示し、3連続失敗時の停止レビューを継続。未commit／push／install。

### 2026-10-24 利用者承認によるtmp清掃

- 利用者が待機中のtmp清掃を依頼し、取り込み済みのものは削除可と承認。対象を `/tmp/opencode` 内の旧CMakeビルドの再生成可能な `.o` に限定した。既存機能（設定連動・辞典markup・即時表示等）はHEADの祖先へ取り込み済み。実行中コンテナのmountを確認し、coderへ旧buildを使用しないよう伝えた。
- 11個の明示的な旧build root配下CMakeFilesからobject **801件・684,738,064bytes（約653MiB）** を削除。変更競合を避けるため削除前にinode／mtimeを記録・再照合し、symlinkは除外。権限不足の45件は変更・権限昇格せず残した。削除候補manifestと結果は `/tmp/opencode/tmp-cleanup-20261024-01{,-result}.json`。
- `/tmp` の空きは約22MiBから **675MiB** へ改善。解析結果・再現ログ・ソースcopy・実行binary・製品資産・store／runtime・進行中のコンテナ内buildはすべて保持した。Git作業変更や既存AGENTS削除・swapには触れていない。

- 辞典修正の限定再開後、失敗4件＋辞典保存2ケースは **6/6 PASS・33.97秒**（`/tmp/opencode/dict-stale-limited-1792768158.log`）。coderは全体試験の結果取得時にコンテナexecの `procReady not received` に遭遇し、全体／sanitizer未確認として報告した。この6件を全83件成功とは扱わない。
- 親の再レビューで、通常snapshotのdetailFlagsを同pageの過去flagsで上書きする追加blockを検出。fixture修正後は元の残留再現に不要で、正当な新flagまで固定するおそれがある上、描画側はr.stateを使っており整合しない。coderへこの追加blockだけを除去し従来のsnapshot代入へ戻すよう依頼。確定Disabled時のmetadata更新許可・用例マーク抑止は保持し、親が最小差分で独立最終試験する。既存コンテナや稼働中試験は停止・削除していない。

### 2026-10-24 候補マーク修正の親独立最終検証

- 不要なsnapshot合成と一時QDA診断を除去した最終差分で、親が独立Docker build／試験を完了。Debug CTest **83/83 PASS・155.25秒**、ASan/UBSan・LSan関連 **14/14 PASS・75.36秒**。証跡は `/tmp/opencode/atok-marker-final-parent-debug-ctest-20261024-01.log` と `/tmp/opencode/atok-marker-final-parent-asan-ctest-20261024-01.log`、同prefixのconfig／buildログ。
- image `atok-x3-fcitx5:detail-qt6-cjk`、network none、repo読取専用、独立exec tmpfsのmode700 `/tmp/build`、`--ulimit core=0 --pids-limit 256`、build `-j2`、Debug／detail viewer有効。全体成功後に同private buildを `ATOK_SANITIZE=ON` で再構成し、保存全ケース・configured／disabled／manual・辞典OFF自動／手動・IPC／AuxService共存を `ASAN_OPTIONS=detect_leaks=1` で検査した。
- 最終の追加許可はbridge有効の従来経路、または `detailMode_==DetailMode::Disabled && detailSettingsAvailable_` のときだけ。focus／page／epoch等の既存安全検査を維持し、本文queryや窓を有効化しない。`▶` だけ表示設定で抑止し、`＞` はLEの更新済みavailabilityに従う。検索ON→OFF→ON、表示OFF後の古い辞典flag更新、検索OFFでも用例のみ維持を回帰で確認。追加getter・GUI設定連動の再実装・通常snapshotのflags固定は行わない。
- 上の途中記録の「全体／sanitizer未確認」は本結果で更新。実LE隔離診断と最終Engineのmock回帰を区別し、実Wayland／XWayland入力や設定GUI再表示の解消は未確認のままとする。HEAD `7a68aae`、今回の差分は未commit／install／push。無関係なAGENTS削除・swapは保持し対象外。

### 2026-10-24 実環境のマーク確認と次の2件への着手

- 利用者が `ff904ee` のマーク修正を「完了。問題なさそう」と確認。これはマーク修正の受入報告であり、設定GUI再表示問題など全残件の解消とはしない。
- 利用者承認順は①候補窓非表示時のEnd対応→検証・コミット、②音声対応→検証・別コミット。音声は1件4MiB、MP3／WAV、純正同様クリック時のみ再生、Viewerとは別process、同時1件、別音声再生・候補変更・窓終了で停止。必要なパッケージはインストーラにも反映する。ホスト導入・音出しはエージェントでは行わず、利用者が実環境確認する。画像turn=trueはDisassemblerへ並行調査のみ委譲。
- 親は既存Engine fixtureへ非表示・metadataなし・manual modeのEnd回帰を追加。候補窓を出さず、End press/releaseを二重転送せず、18/17各1回で本文を表示しcommitで閉じることを検査。Docker build成功、**RED・2.14秒**（`/tmp/opencode/atok-hidden-end-parent-red-ctest-20261024-01.log`）。最初の失敗は `hidden conversion End must use ensure, never also forward to LE`。設定manualで1700ms待ち、自動表示しないことも検査する。
- REDをfree coderへ渡して①だけの実装を委譲。既存Disassemblerの非表示End調査を参照しつつ、preedit非空だけで変換中と判定せず、現在page／ordinal・候補全文・世代・新規取得を併用するよう指定。単純なvisible検査の一括撤去、非表示自動表示、readonly認可の拡大は行わない。親が独立検証後コミットし、②はその後に着手する。

- ①の初版はcoder Debug84/84が成功したが、親レビューでhidden時のtype19を送らず電子辞典を省いている点、worker側のhidden cache鮮度／否定回帰不足、実LE・readonly C32未実測を確認。コミットせず、親が辞典ありの非表示End回帰 `detail_engine_end_hidden_dictionaries` を追加した。**RED・4.82秒**（`/tmp/opencode/atok-hidden-dictionary-parent-red-ctest-20261024-01.log`）、最初の失敗は本文未到着deadline。用例だけの成功を①全体の完了と扱わない。
- coderへ辞典本文・tab循環、辞典のみ候補、hidden18後の新しいcache確認、stale／非変換／disabled／focus等の否定回帰、実LEでのinput不変検査を追加するよう指示。外部IIIMFは管理外 `/home/khiyowa/ATOK for Linux X3/source/trunk` に存在し、既存の実LErunnerとproduct root／storeも利用可能なことを案内した。依存未設定を資産不存在と扱わず、既存の安全なrunnerを再利用する。②は未着手。
- turn=trueの初回調査は既存のparser bit0x8設定までの再整理で、子agent起動を試みdepth-limitに遭遇したためconsumer解析は未実施だった。Disassembler本人が再委譲せず限定解析するよう新規セッションで再依頼。初回証跡は `/tmp/opencode/atok-image-turn-20261024-01/FINDINGS.md`、再調査は別ファイルに保存し、既存証跡は上書きしない。回転角等はまだ確定していない。

- hidden辞典追加後のcoder Debug85/85は成功したが、親がC32用imageで独立検証すると実workerのbuildは失敗した。`/tmp/opencode/atok-hidden-end-parent-worker-build-red-20261024-01.log` に `le_host.c:host_aux_get` 内コメントの閉じ忘れ（nested comment warning、unused authorized、EOF）を記録。Qt用imageの32bitヘッダ不足と実装の構文不良は区別した。
- 親は既存の `atok-x3-test:bookworm`、外部IIIMF `investigation/source/trunk` ro mount、repo ro mount、container独立tmpfs privateworkで `tests/unit/test_readonly_fop.sh` を実行。**RED**（`/tmp/opencode/atok-hidden-end-parent-c32-red-20261024-01.log`）、最初の失敗は `test_detail_worker.c:22 expect_none captured_size==24`。既存readonly exportの否定回帰を壊しているため①は未commit、fresh coderへ両REDを渡し修正／実LE確認を委譲した。親は実装を代行せず、既存検査や期待値を弱めて通すことも認めない。

- coderがhost_aux_getのコメントを閉じる修正を実施。親がC32 fixtureをレビューした結果、追加hidden試験が末尾comments-only回帰の前にhomonym_notesを非空のまま残していたことを確認。親はその直前で従来のNULL/0を復元し、期待値は変更しなかった。「最初のexpect_noneが現在語と一致」というcoderの説明は誤りで、最初はqページ／w用例の不一致を検査している。失敗行だけで呼出箇所を断定しない。
- 修正後、親独立の **worker32bit build成功・readonly C32 runner成功**（`/tmp/opencode/atok-hidden-end-parent-worker-build-review-20261024-01.log`、`/tmp/opencode/atok-hidden-end-parent-c32-review-20261024-01.log`）。readonly selected homonym export、dispatch認可、FOP、辞典availability等を完走した。実LE確認はcoderへ優先して依頼し、親は別途Debug全体／ASan関連／非root Python全体を実行中。これだけで実LE hidden18→17/19成功とは扱わない。

- 親のPython全体は初回にUID1000のpasswd entryがコンテナにない環境不備で3 failure／1 error（`/tmp/opencode/atok-hidden-end-parent-final-python-20261024-01.log`）。安全検査は変更せず、`/etc/passwd`・`/etc/group`をread-only mountし同じ非root UID1000／外部IIIMF roで再実行。**222件成功（2 skip）・26.423秒**（`/tmp/opencode/atok-hidden-end-parent-final-python-20261024-02.log`）。ホストのユーザー情報・設定は変更していない。

- coderの実LE試験で、新worker（SHA256 `8a8f09c0409bffff389f487c11064e877c1c25ab76932f12b234b1b7129b4e2a`）の実キー `tsu`→Space後は `focused=1,visible=0,preedit=津,feedback=[1],total=ordinal=page_count=0` と確認。候補情報が残るhidden mockとnativeの初回変換が異なり、18ordinal1はE_STATEで17/19へ進めなかった。これは①未完了のblockerであり、mock85件やworker compileの成功から実機対応済みと主張しない。証跡は `/tmp/opencode/atok-hidden-end-coder-review-20261024-01/FINDINGS.md`。安全検査やpageデータを書き換えず、通常KEY Endのnative応答と生入力時との差を限定診断するよう追加依頼した。①未commit・②未着手。

- 通常KEY Endの限定実測は生入力 `つ`（feedback2）と変換後 `津`（feedback1）の両方で、preedit／feedback／caret／visible／page不変・COMMIT/FORWARDなし。どちらもEnd後に4辞典metadata callbackが来たが、snapshotはpage0のまま。元store aen hashは両case不変。既存privacy限定ログからhomonym本文通知や本文のcurrent-word同一性は判断できない。`/tmp/opencode/atok-hidden-end-coder-review-20261024-01/NATIVE-END-OBSERVATION.md` と `native-end/{raw,conversion}/` に保存。rawもmetadataを生じるため、電子辞典通知があることだけを変換候補認証の代用にしない。次にはpage0用の安全なidentity／取得仕様の調査が必要。既存17/19のguardは緩めず、まだ成功と扱わない。

- 親独立の最終回帰は **Debug85/85・158.53秒、ASan/UBSan・LSan関連48/48・150.62秒 PASS**（`/tmp/opencode/atok-hidden-end-parent-final-{debug,asan}-ctest-20261024-01.log`）。単独再試行なしで成功。これで現差分の回帰は確認できたが、実LE page0状態の未対応は別問題として残る。①を未完成のままコミットして②へ進むことはしない。
- 主作業①のblockerを優先するため、進行中のDisassemblerへ画像turn解析を現時点の成果で区切り・終了するよう指示した。終了通知後にpage0/current candidateの限定解析を新規セッションで依頼する。Disassembler同時1の制約を維持し、親やcoderでのバイナリ解析代行は行わない。

### 2026-10-24 画像turn解析の区切りとpage0調査への切替

- Disassemblerが画像の解析結果を `/tmp/opencode/atok-image-turn-20261024-01/CONSUMER-REVIEW.md` と `consumer-disasm/` に保存して終了。`turn=true` はbit0x8、BasicAuxのresource取得へ渡すflagは縦組み時のみ合成される。`getValidRatioImage` の変種群選択はisVertical由来であり、従来のcolor由来という解釈を訂正。elem+0x28はIMG/SOUND kindで、turn既定flagではない。
- BasicAux内の確認済み描画経路は拡縮のみだが、turnに由来するflagは外部RT providerへ渡る。provider側の消費と回転角・方向・視覚効果は未確定。importにrotate/flipがないだけで製品全体に効果がないと断定せず、今回描画実装や警告抑止を追加しない。既存成果は上書きしない。
- 終了報告中の「親が別途commit済み」は事実ではない。Git HEADは引き続き `ff904ee`、画像調査／①は未commit。重複した終了通知は同一調査の報告であり追加の独立確認とは数えない。
- 終了後、別の新規Disassembler `ses_e96605939ffeKvxzKhpOK3jAXE` へpage0の現在変換対象・native End／BasicAux固定操作・preeditfeedbackと多文節の認証根拠・最小の別identity仕様を限定調査として委譲。同時実行はしていない。①の完了・commit前に②を開始しない。

### 2026-10-24 page0専用取得の仕様化と親RED

- page0解析が完了（`/tmp/opencode/atok-hidden-page0-analysis-20261024-01/FINDINGS.md`）。物理End／固定evt14が電子辞典consultを実行し、`8c100004`見出しが現在span全文（津／日本等）と一致することをnative traceで確認。evt17の候補引数はpage0で意味を持たず、番号1を捏造して流用してはいけない。既存page-present経路とは状態族を分離する。
- 親はIPC仕様へ要求22 `QUERY_CURRENT_SPAN`（payload schema1だけ）と応答110 `CURRENT_SPAN_REPLY`（schema1、headword、108schema2相当の辞典entry/resources配列）を先行定義。page0／全UTF16feedback1／focus／preedit非空をworkerも認証し、固定evt14のscope内のheadword全文一致・fresh revision・input不変・generation一致を要求。旧candidate番号は0のまま、viewerはspan identityで別扱いとする。snapshotの候補count0に状態bitを詰める案は採用しない。
- 親は `detail_engine_end_hidden_span` を追加。本物と同じtotal／ordinal／page_count0、preeditとfeedback1だけのfixtureから明示Endで22を1回発行し、2辞典／資源／tab切替／候補窓非表示／commit時hideを要求。18/17/19の番号付き経路やEnd二重転送を拒否する。**RED・1.99秒**（`/tmp/opencode/atok-page0-parent-red-ctest-20261024-01.log`）、build成功、最初の失敗は既存End転送。
- fresh coderへ上記REDと専用経路実装を委譲。既存page型85回帰とreadonly認可を維持し、通常workerのnative page0→22→110成功・input/aen不変まで検証する。一方、先行解析の「page0では原理的に同音語が出ない」は同音語語P-A未測定と矛盾する一般化なので、新規Disassemblerへ2語程度で限定実測し観測範囲を訂正するよう依頼した。ここでも①未commit・②未着手。

- page0一括実装のcoderは完了できず、親は通信／Viewer、worker成功経路、FE／bridgeへファイル所有を分けて再委譲した。親が追加したprotocol／Viewer／dispatchのREDは `/tmp/opencode/atok-page0-modules-red-ctest-20261024-01.log` と `atok-page0-dispatch-positive-red-20261024-01.log`。通信110のordinal誤読、host predicate括弧、見出しの自己比較、ensure戻り値と最終resultの混同を親レビューで修正依頼。対象通信／Viewer2件とC32／worker buildはその後成功した。途中失敗を記録に残し、期待を弱めて通していない。
- 選択中の辞典1件だけを返す成功骨格へ、親が全辞典2件＋BASE／EXT資源を要求するcollection回帰を追加。**RED**（`/tmp/opencode/atok-page0-multiple-resources-parent-red-20261024-01.log`、count2 assertion）。workerの1辞典成功を全辞典対応完了とは扱わず、別の小タスクとして共通collector再利用・選択復元をcoderへ委譲。

### 2026-10-24 page0専用要求の親独立実LE試験（選択中1辞典の段階）

- 親が管理外にnative回帰テスト `/tmp/opencode/atok-page0-parent-native-20261024-01/check_span.py` を作成。既存runnerの同じ32bit loader／mount／UID1000／socket経路を使い、新worker `d27ab016de050a323823d95088fe4940c01db1d864af1404b35d5aa97c2dad0f` に22 schema1を送信。110のschema／headword／辞典entry／resource構造をテスト側で検証した（既存Python Clientが110未対応のためspan要求のテスト実装だけ追加）。製品コードを親が実装したのではない。
- **conversion PASS**: 実キーtsu→Space、preedit津・feedback1、total／ordinal／page_count0の状態で、110が見出し「津」・単漢字情報の本文266文字（Python文字数）を返した。**raw PASS**: tsuのみのpreeditつ・feedback2では22をE_STATE拒否。両方で全snapshot不変、COMMIT／FORWARDなし、worker exit0、隔離storeのaen hash不変。`conversion/result.json`・`raw/result.json` と各controller／worker.logを保持。
- Dockerは `atok-x3-test:bookworm`、network none、read-only root、cap-drop ALL、no-new-privileges、UID/GID1000、core0／CPU120／pids32／memory256m。product・runtime overlay・通常worker・元storeをro mount、fresh storeはprivate tmpfsへcopy、実home非接続。これは最終FE／Viewerの実GUI試験ではない。現在の応答は選択中1辞典・資源0であり、全辞典と資源を追加した最終版を再検証する必要がある。

### 2026-10-24 page0統合レビューの継続

- FEのEnd転送失敗は、通常hidden snapshot処理が `hideDetail()` 後にpageあり候補だけを保存し、page0の最新snapshotを破棄していたことが原因。親が条件漏れを特定し、coderへ専用predicateに適合する状態の保存、caret一致、DONE前snapshot照合と遅延応答の否定回帰を依頼した。検査を外してEndを一律消費する修正ではない。
- backendのdispatch positiveが失敗する理由は、追加collectorがBASE資源を取得するのにfixtureのhost_aux_getが常に失敗するため。coderがpositiveケースに限定して正規の空raw応答を追加し、成功110／別見出しERRORという期待を維持した。C32 runnerと後続の2辞典resources回帰が成功（`/tmp/opencode/atok-page0-collection-review-20261024-02c/readonly.log`）。collectorの失敗時選択復元は別の小タスクとして修正中。
- 親はprotocol110へschema2拒否・見出し空拒否・件数上限・重複ID拒否・session0拒否を追加し、Viewer acceptanceとともに独立Docker再試験 **2/2 PASS**（`/tmp/opencode/atok-page0-protocol-parent-review-ctest-20261024-01.log`）。①は最終版の統合／実LE確認前で未commit、②音声は未着手。

### 2026-10-24 全辞典版workerの親独立実LE・境界試験

- 失敗時選択復元を含むworkerを親が再ビルド。SHA256 `8392bf2d1ac88f26895ff495c6b57ec37cd4136929d44d7ef5e814ba77d9de0a`、保存先 `/tmp/opencode/atok-page0-parent-final-native-20261024-01/build/atok-worker`。親独立readonly C32も成功（`/tmp/opencode/atok-page0-parent-c32-final-20261024-01.log`）。Python全体 **222件（2 skip）・26.517秒 PASS**（`/tmp/opencode/atok-page0-parent-python-review-20261024-01.log`）。
- 同じhardened Docker条件で、page0「津」から **4辞典すべて**を取得。設定順に単漢字情報（本文266文字／資源3件）、乗換案内 駅名電子辞典（321／5）、広辞苑 第六版（566／12）、百科事典マイペディア（1317／5）。生入力「つ」はE_STATE拒否。両caseでsnapshot不変・COMMIT/FORWARDなし・aen不変・worker exit0。証跡は同directoryの `conversion/result.json`・`raw/result.json`。
- 追加境界試験は、同一語の再取得が正常に同一結果を返すこと、続くSpaceで通常の候補page表示へ戻れること、pageあり状態では22が拒否されsnapshotが不変なことを確認（`boundaries-02/result.json`）。初回 `boundaries/` は「再要求は必ずE_STATE」と過剰に限定したテスト前提で失敗。全辞典の選択復元を挟むため新しい通知が得られる場合もあり、仕様どおり新規成功または局所E_STATEを受け入れ、成功時は4辞典の同一結果を要求するようテストを訂正した。製品の鮮度検査は変更していない。
- native no-hitの追加試行は `nuruhoge`→Spaceでもfeedback1にならず、変換済みというテスト前提を満たさなかった（`nohit/controller.log`）。成功に数えず、nativeの変換済みno-hitは未確認。既存のraw拒否と混同しない。今回native回帰は通常workerであり、実GUIでの入力成功を意味しない。
- FEではsnapshot保持条件だけでなく、要求開始・正常DONEの `clearDetailFetch()` が認証済みsnapshotを失効させる点を修正するようレビュー。親fixtureにも、待機中EndがDONE後に送られていた配置と、spanに存在しない用例文字列をhide順序検査に使う不整合があり訂正した。本文・caret不一致／snapshotなし応答を拒否する3回帰を追加し、最終Debug／sanitizerを実行中。

- 親独立のFE hidden関連 **6/6 PASS・14.97秒**（`/tmp/opencode/atok-page0-parent-negative-review-ctest-20261024-01.log`）。page残留型の用例／辞典、page0表示、別見出し／caret変更／snapshot欠落の拒否を確認。negative初回3失敗は親が無表示確認を誤ってlifetime専用branch内に置いたfixture不備だったため、期待を変えず正しいstage1へ移して再検証した。誤ったテスト配置の失敗を製品不良の件数に数えない。
- 親がC32 collectorを `-fsanitize=address,undefined -fno-omit-frame-pointer` と `ASAN_OPTIONS=detect_leaks=1` で独立ビルド・実行し成功（`/tmp/opencode/atok-page0-parent-c32-asan-{build,test}-20261024-01.log`）。失敗時選択復元／heap所有コピーを含む2辞典資源回帰で、sanitizer・leak診断なし。実デスクトップの受入は引き続き利用者が行う。

- Disassemblerの限定調査が終了（`/tmp/opencode/atok-hidden-page0-analysis-20261024-01/PAGE0-HOMONYM-REVIEW.md`）。用例データを持つ漢字候補がprobe環境で構成できず、page0同音語用例の有無は**未確定**。従来の「page0では原理的に用例が出ない」は一般命題として撤回し、今回の専用経路は電子辞典のみという実装範囲と区別する。読み仮名spanでは固定evt14と物理Endの応答が異なる観測もあるため、常に同等とは主張しない。新規見出し／本文が得られない場合は古い結果を表示せず局所失敗とする。追加逆解析や試行は行わず、保存済み証跡は上書きしていない。

### 2026-10-24 ①非表示Endの最終検証完了

- 親独立の最終Docker回帰は **Debug89/89・170.50秒、ASan/UBSan・LSan関連70/70・165.32秒 PASS**（`/tmp/opencode/atok-page0-parent-final-{debug,asan}-ctest-20261024-01.log`）。C32／C32 collector sanitizer／Python222件（2 skip）／通常workerのpage0津4辞典と資源取得も上記のとおり成功。`git diff --check` 成功、一時診断traceは除去済み。
- ①は「残留pageの非表示End＋page0現在変換語の電子辞典取得」という確認済み範囲でコミットする。page0同音語用例の一般的な可否、page0辞典内リンク、native変換済みno-hit、実GUI受入は未確認／対象外として明記。実GUI手順を `docs/detail-window-desktop-test.md` に追加した。②音声は①コミット後の別実装とする。ホスト導入・設定変更・pushはしていない。無関係なAGENTS削除・swapは保持しコミットから除外する。

### 2026-10-24 ①コミットと②音声のRED／部分検証

- ①を **`cabeaa3`** にコミット。無関係なAGENTS削除・swapは対象外、未install／未push。
- ②は親REDをモデル、player、111 codec、collector、Viewer、FE bridge、installerへ分割。モデルはvalid MP3/WAVのみ・1件4MiB・renderer生成リンク、別QProcess playerはfake実行ファイルでstdin一致／置換前停止／終了回収／不正音声拒否を確認。実音声デバイスを使っていない。protocolは通常frame上限を維持して64KiBずつの111と4MiB再構成を実装し、未完成／逆順／重複／8MiB予算の回帰を追加。
- 親独立C32で、collectorが2辞典の各4MiB音声を計128 chunksで送信し、1件4MiB超ではchunkを送らず入力状態不変・COMMIT/FORWARDなしを確認（`/tmp/opencode/atok-audio-collection-boundaries-parent-20261024-01.log`）。SOUND専用decode allowanceだけを4MiBへ分離し、画像と通常資源の128KiB等の上限は維持する。
- installerへ`ffmpeg`／`/usr/bin/ffplay`のread-only preflightを追加するcoder作業が成功。パッケージは自動導入せず、stagingではホストをprobeしない。親の依存確認専用Dockerだけでffmpegを取得し、ffplayのhelp/versionを実行（`atok-audio-ffplay-{container-deps,help,version}-20261024-01.log`）。固定引数 `-nodisp/-autoexit/-f/-i/-protocol_whitelist pipe` の対応をhelpで確認。製品mount／実ホーム／音声デバイスを使わず、ホストへパッケージを導入していない。
- ViewerとFE bridgeの4MiB end-to-endは未完了。親レビューで、完成chunkを一般inline capへ戻す誤り、display時に今回chunkまで消す誤り、resources省略互換、chunkの予約予算・entryIDとdisplay identityの区別を指摘しcoderへ限定修正を依頼中。②はまだ未commit。

### 2026-10-24 ②音声の統合レビュー継続

- Viewer fake-playerのcaptureがPIDのみになる原因は、pipeを `QFile::readAll()` で読んだfixtureが、QProcessの非同期writeが届く前の読み取りをEOF相当としていたこと。親がPOSIX readで実EOFまで待つ方式へ変更し、captureも一時fileからrenameして完成後のみ公開した。4MiB全量一致の期待を維持したまま **detail_audio_viewer PASS・1.15秒**（`/tmp/opencode/atok-audio-viewer-parent-review-test-20261024-02.log`）。製品playerの上限や転送を緩めていない。
- 親が追加した未宣言entry・candidate ordinal0／span ordinal1拒否と、stale display／別generationの停止通知が現在再生を止めない検査、close時の停止はcoderで統合確認中。FEはidentity・部分frame送信順・失敗処理・停止通知callをレビュー中で、全体完了ではない。
- 親独立C32 ASan/UBSan・LSanで、collectorの4MiB×2資源／超過拒否を含む全fixtureが成功（`/tmp/opencode/atok-audio-parent-c32-asan-{build,test}-20261024-02.log`）。Python全体 **225件・2 skip、25.290秒 PASS**（`/tmp/opencode/atok-audio-parent-python-20261024-02.log`）。
- 音声collectorを含む通常workerを再ビルド、SHA256 `cf302e45516fbba04cb66e95c44fa5e90938a6fa686ee73ddbdb2501f84c761a`。network無効／製品ro／fresh tmpfs store／実home非接続の隔離実LEでpage0「津」の4辞典・資源とraw「つ」拒否、snapshot・aen不変、worker exit0を再確認（`/tmp/opencode/atok-audio-parent-native-20261024-02/{raw,conversion}/result.json`）。これは音声資源を持つnative語の取得・実再生の検証ではなく、辞典取得の非回帰確認である。

- Viewerの追加境界と辞典リンク先の音声chunkはcoderの独立小試験が成功。navigationはdisplay identity/tokenに加えrequestTokenで組立てを分離し、現在世代の音声を過去クリックへ再利用しない。親追加のnavigation音声RED、既存辞典tabs／acceptance／markup resourcesとViewer ASan・LSanが成功（`/tmp/opencode/atok-audio-viewer-navigation-20261024-09/build.log`）。FE側の21接続はまだ別途確認が必要。
- FEの3失敗後の親レビューでは、19の全64chunkがappend／attach成功しdisplayへ到達した証跡を確認。直近の失敗はmarker保持検査へ移った。長い音声fixtureではheartbeat STATEが入り、fixtureがavailability応答のflagsを後続snapshotで0へ戻していたため、親がnative同様にflagsをcacheするよう訂正した。marker保持の期待は変更していない。音声fixtureのchild alarmだけを12秒とし、通常の5秒や表示等の機能期限は据え置く。captureの繰返し読取りも一括readへ変更し、テスト自身がevent loopを占有しないようにした。
- 新規統合回帰は19の4MiB表示、21のリンク先4MiB、22のpage0 4MiBの3経路。送信queueはframe単位で部分送信を保持し、音声の停止・hideで未送信chunk／古displayを取り消す設計へ修正中。全体Debug回帰は実行中、②は未commit。

- FEの21接続と22音声の追加実装後、22の4MiB経路はcoderの小試験で成功。19の追加失敗は、親のflags cache訂正がcommit後の候補0件snapshotにも1件のflagsを付けてしまったfixture不備。親がflags付与をshown時だけへ限定した。21のcaptureは送信中の部分frameを即時失敗にしていたため、既存の機能期限内で完成を待ち、完成したnavigation結果には128chunk全部を要求するよう訂正した。検証前提だけの訂正でありprotocolの不正flags拒否・frame上限・機能期限は変更していない。
- 途中の親全体Debugは **87/94 PASS・180.96秒**（`/tmp/opencode/atok-audio-parent-full-test-20261024-04.log`）。7失敗は上記の未修正fixtureを含んだbuildで、6件がcommit後のflags件数不整合、1件がnavigation転送途中のchunk数検査。訂正後の最終回帰は別ログで実行中。成功結果に置き換えず、この途中結果も保存する。
- 親の独立ASan/UBSan・LSanは、モデル／codec／MP3・WAV player／Viewer（4MiB・停止・リンク先音声） **4/4 PASS・4.48秒**（`/tmp/opencode/atok-audio-parent-viewer-asan-test-20261024-05.log`）。C32 chunk helper単体もsanitizer成功（`/tmp/opencode/atok-audio-parent-chunks-asan-{build,test}-20261024-05.log`）。

- 最終build06は、親が追加したpartial-frame完成待ちblockを誤ったscopeへ置いたためテストのコンパイルで停止（`atok-audio-parent-final-build-20261024-06.log`）。製品コードを緩めずblockを正しいloop直後へ移した。永続Docker build07での親独立targetは **5/6 PASS**（`/tmp/opencode/atok-audio-parent-final-target-test-20261024-07.log`）：通常辞典、19音声（3.06秒）、22音声（3.30秒）、従来navigation／staleが成功。
- 残った21音声は転送とnavigation表示後、commitでの音声停止通知が欠ける**製品側の不具合**を検出。Engineはresolved辞典IDへ更新していたがbridgeのactive音声identityが旧IDのままだった。親が「最後のnavigation本文より後にresolved IDのstop-audio」を要求する回帰を追加し、typed送信queueの取消identityとwire上のsource identityを分離する修正をcoderへ依頼した。これが通る前に②をcommitしない。

- 上記の修正後、coderのFE targetは **6/6 PASS**（`/tmp/opencode/atok-audio-fe-nav-stop-20261024-08-02.log`）。続く親の全体build09はコンパイル中にホスト `/tmp` のtmpfs容量不足で停止し、試験成功として数えない（`atok-audio-parent-final-build-20261024-09.log`）。親が今回作成した永続build directoryだけを `cmake --build ... --target clean` し、保存済み証跡は削除していない。次の全体buildはrepo外の物理disk上 `investigation/connector-audio-build-20261024-12` をDockerへbindして行う。
- 追加の親レビューで「stop後も保持本文を再クリックできる」「音声無しのnavigation先へ移っても古いtabには音声が残る」境界を確認。bridgeがstop時に音声availabilityを忘れると、2回目以降の候補変更で通知を省略する問題をsocketpairだけの新規RED **detail_audio_bridge** で再現（`/tmp/opencode/atok-audio-bridge-retained-red-test-20261024-10.log`）。実再生の有無をbridgeは知らないため、availabilityはstop後も保持し、新display／hide等で破棄する修正をcoderへ限定依頼。実ffplayやホスト音声は使用していない。

- 保持本文の停止availabilityを修正し、coderのsocketpair／FE音声3経路／辞典／navigation／lifetimeは **17/17 PASS**（`/tmp/opencode/atok-audio-bridge-retained-green-20261024-11/{test,lifetime}.log`）。親の全体build12は成功したが、build directoryをホストUID1000で作成しコンテナUID0で試験したため、helperの親directory所有UID検査で拒否された（56/95 PASS、`atok-audio-parent-final-debug-test-20261024-12.log`）。ソース不良とは扱わず成功にも数えない。
- 対処は今回作成したビルドdirectoryそのものだけをコンテナ実行UID0へ揃えるもので、peer UID・実行file・親directory検査やpermissions条件は一切変更していない。既存のソース／製品／ユーザー設定の所有権は変更せず、再試験はbuild13の別ログへ保存する。

- UID整合後の親Debugは **95/95 PASS・182.83秒**（`/tmp/opencode/atok-audio-parent-final-debug-test-20261024-13.log`）。同じ版のASan/UBSan・LSanは **74/76 PASS・187.74秒**で、失敗はaudio navigation／spanのfixture期限。sanitizerの診断エラーではないが、成功には数えない（`atok-audio-parent-final-asan-test-20261024-13.log`）。
- 親がcapture監視を再レビュー。stage1以外に文字単位の全量再読込が残り、navigationでは未完了転送の数MiBも10msごとに再検査していた。全stageを同じbounded差分readerへ統一し、navigationの全chunk検査はmatching結果の到着時にまとめて実施するようfixtureのみ訂正。128chunk全量・identity・空宣言・各frame上限・既存表示期限・停止の期待は変更していない。まずASanの6件を別ログ14で再確認する。

- 差分capture版14もASanのnavigation／spanが期限に達したため、試験期限を延ばさずcoderへsource runtime profilingを委譲。受信・assembly・attachは約0.12秒、display JSONは約0.3msに対し、bridgeの4MiB chunk生成が約2.19秒かかることを実測した。一時Bytesコピー・base64文字列・JSON escape再走査を取り除き、64KiBごとに予約済みJSONへbase64を直接書く同等変換で約0.26〜0.28秒へ短縮した。
- coderの最終コード検証は **ASan/UBSan全95/95 PASS**、音声3経路と辞典・span lifecycle・navigation/stale **7/7 PASS**。変換同等性・境界の確認とprivacy-safe計測ログは `/tmp/opencode/atok-audio-asan-performance-20261024-15/`。一時traceは除去済み、frame／queue／音声上限・flush budget・stale/cancel/停止処理は維持。親は同じ最終コードのASan全体とDebug全体をログ16へ独立再試験中。

### 2026-10-24 ②音声の親独立最終検証完了

- 最終コードの親独立Docker試験は **ASan/UBSan・LSan全95/95・186.88秒、Debug全95/95・178.77秒 PASS**（`/tmp/opencode/atok-audio-parent-final-{asan,debug}-test-20261024-16.log`）。通常候補／辞典リンク／page0の4MiB転送、frame上限、宣言とchunk identity、MP3／WAVのfake別プロセス再生、置換・候補変更・保持本文再クリック・窓終了の停止と回収、古い応答・不正chunkの拒否を含む。本文・入力・marker・既存lifetime回帰も維持した。
- 併せて親C32全体、C32 collector／chunk helperのASan/UBSan・LSan、Python225件（2 skip）、通常worker `cf302e45516fbba04cb66e95c44fa5e90938a6fa686ee73ddbdb2501f84c761a` の隔離実LEで津4辞典取得・raw拒否・入力／aen不変が成功。実LEのこの回帰は音声資源の取得成功を意味しない。実辞典音声取得と実GUI／実デバイスでの再生・停止は利用者の確認待ちである。
- ②は①と別のコミットとする。installerの再生依存チェックと利用者向け受入手順を含める。パッケージのホスト導入、設定変更、実GUI／音出し、pushは行っていない。無関係なAGENTS削除とswapは引き続き保持・コミット対象外。画像turnやpage0同音語用例等の未確定事項を音声対応の完了範囲へ含めない。

### 2026-10-24 利用者の音出し成功報告と非表示Endの寿命・位置の調査

- HEAD `1ce77cf` で利用者から「音はちゃんと出た」と報告。実音声再生の成功として記録するが、入力経路・形式別や全停止境界の受入完了には拡張しない。同時に、非表示Endがカーソル位置に出ず約1秒で消えるが何度でも再表示できるとの報告を受けた。
- 親が既存hidden End 3経路に表示後2.5秒の保持確認を追加。2秒周期のSTATEを跨ぐと3件とも `unchanged hidden End detail must survive ordinary heartbeat snapshots` でRED（合計12.90秒）。ログ `/tmp/opencode/atok-hidden-lifetime-parent-red-20261024-03.log`。普通Snapshot処理の無条件 `hideDetail(SnapshotHidden)` が原因。修正はcoderへ委譲し、同一入力の認証と実際の終了・変更境界を区別する。
- RED準備のログ01はbuild bind先を既存cacheの `/tmp/build` と違う `/build` にしたためテスト未検出、ログ02はコンテナ内 `/tmp/opencode` 不在による `mkdtemp` 失敗。いずれも実装のREDや成功とは数えない。bind先とコンテナ内directoryを整えたログ03が実RED。安全検査や期待値は緩めていない。
- 位置はviewerの `updateAdjacentPlacement()` がKWinの表示中inputMethod窓のleaseだけを使い、候補窓がなければ固定配置へ戻る構造。Fcitx公開 `cursorRect()` を無条件に絶対座標とみなしてはならない。2026-10-24に公開ソースのFcitx `src/frontend/waylandim/waylandimserver.cpp` とKWin Plasma/6.6 `src/{inputmethod.h,virtualkeyboard_dbus.h,scripting/workspace_wrapper.h}` を確認。Wayland v1 frontendにはカーソル矩形受信経路がなく、KWin内部の `InputMethod::cursorRectangle()` もこれらの公開D-Bus／workspace script APIには公開されていない。これは全手段の不可能性の証明ではなく、現方式に候補窓なしの入力カーソル取得経路がないという調査結果。マウスポインタや最後の候補矩形で代用せず、位置修正は未完了として分離する。
- ホスト導入・設定変更・GUI操作は未実施。利用者向け手順に5秒静止確認と位置／入力経路の切り分けを追記した。
- 親の独立Python非回帰は **225件・2 skip・20.609秒 PASS**（`/tmp/opencode/atok-hidden-python-parent-20261024-03.log`）。コンテナだけにUID1000のpasswd entryを作り、外部IIIMF headerをreadonly mountし、`/src/build` はexec可能なコンテナ内tmpfsとした。ログ01はroot拒否とheader未指定、ログ02はpasswd entry欠如とtmpfs noexecによる環境不整合で失敗。いずれも成功扱いせず保存し、安全検査は維持した。位置の既存Python契約試験も別途成功（`atok-hidden-placement-contract-parent-20261024-01.log`）だが、カーソル配置が実装されたことは意味しない。
- 親は別の物理disk cache `investigation/connector-hidden-parent-build-20261024-01` でDebug／layer／KWin配置ONを独立構築。全体buildは音声viewer試験の構成不整合（LayerShellQt／placement helper未宣言）で失敗したため成功扱いせず、coderへ追加REDとして委譲した（`/tmp/opencode/atok-hidden-parent-fresh-debug-20261024-01.log`）。既にbuild済みのhidden End 3経路は親独立で **3/3 PASS・15.41秒**（`atok-hidden-parent-fresh-target-20261024-01.log`）。配置ONの全体buildと全体試験完了の代わりにはしない。
- 表示時の認証済snapshotを最新snapshotとは別に保存して照合する実装をcoderが追加。途中版の親Debug全100件が成功した一方、最初のASan buildはcoderも親cacheをclean／再構成したためPIE設定が混在して失敗した。以後は親ASan専用 `investigation/connector-hidden-parent-asan-20261024-02` を分け、他agentからの使用を禁止。安全検査は変えていない。
- 親fresh ASanの追加否定回帰入り初版は104/106成功・228.50秒で、page／ordinalの2件がinvalid snapshotで失敗（`/tmp/opencode/atok-hidden-parent-fresh-asan-20261024-02.log`）。前coderの成功報告とは区別し、親が実ファイルの不備を確認して別coderへ委譲。候補数だけ変える／offset挿入するfixtureを完全な有効snapshot再生成へ訂正した。decoderは変更せず、変更後hideと入力継続の期待も維持。親最終03はDebug106/106・217.77秒、ASan106/106・227.60秒成功。
- 最終レビューで、初版coderがvisible snapshotの変更時までhideする分岐を追加していたことを確認。これは通常候補の本文保持仕様を変えるためcoderへ取り消しを委譲し、保持例外を両snapshotがhiddenの場合だけに限定した。最終sourceの親独立Docker全体は **Debug106/106・217.61秒、ASan/UBSan・LSan106/106・228.34秒 PASS**（`/tmp/opencode/atok-hidden-parent-final-{debug,asan}-20261024-04.log`）。layer／KWin配置ON、音声、page0、hidden 3経路の2.5秒保持、identity変更6件、既存lifetimeを含む。`git diff --check` も成功。ホスト導入・GUI確認・commit・pushは未実施、位置は未解決のまま分離した。
- 利用者の追加報告で、発生アプリはKateとKonsole、いずれもnative Waylandと確認。XWayland候補窓横配置は現時点で未対応との訂正と、今後も今回の対応対象に含めなくてよいとの意向を受け、配置の修正・受入対象をnative Waylandへ限定した。XWaylandの通常入力・音声等の機能削除は行わない。native Waylandという情報だけではFcitxのfrontendやカーソル座標系を特定したとは扱わない。

### 2026-10-24 配置診断の拡張と非表示End消失修正の同時コミット

- 利用者の依頼は、現在の診断を実機調査に不足しないよう拡張し、消失修正とまとめてコミットすること。配置の実装やホスト設定変更の承認とは扱わない。実機での入力・End・窓移動は後で利用者が行う。
- 親がPythonのcursor／placement／viewer寿命行の許可・不正値拒否・二重sanitize・専用profile・exact2files commit回帰と、headless Engineの診断ON/OFF回帰を追加。初回REDはPython3失敗（`/tmp/opencode/atok-cursor-diag-parent-python-red-20261024-01.log`）、EngineはONで `End must sample frontend cursor metadata`、OFFは成功（`atok-cursor-diag-parent-engine-red-20261024-01.log`）。実装はcoderへ委譲した。
- Engineに固定frontend分類、RelativeRectとrelative／unspecified、実scale、数値矩形、focus／表示状態、単調時計の診断を追加。activate／End／displayと表示中cursor変更を採取し、重複抑制・表示／activation境界でリセットするサンプル上限を設けた。幅0caretと同じrectでのscale変更を回帰で要求。保持条件は変えず、`hidden_heartbeat` のログだけ実STATE応答に限定した。
- 親の初回fixtureは `fcitx::Rect(x,y,width,height)` と誤認していたため、コンテナの実headerと公開 `InputContext::setCursorRect` 実装を確認して `Rect().setPosition().setSize()` へ訂正した。producerがright／bottomを幅／高さと扱ったりscaleを1へ固定したりする途中実装は不採用とし、64bit edge差分と `scaleFactor()` を使うようcoderへ修正を委譲。安全検査や期待値を弱めた変更ではない。
- collectorは既存viewer placement行を以前は捨てていた。今回、実producerのbackend／event別fieldを許可表で再構築し、finite／座標上限／非負寸法／重複／欠落／不正列挙値を検査する。5000桁整数も例外を出さず拒否する。本文・タイトル・path・任意文字列は保存しない。placementの再表示境界でtraceの重複抑制をリセットし、同じ配置でも新しい採取に含められるようにした。通常のgeometry heartbeat抑制と配置計算・focus・lease条件は維持。再表示traceの実GUI／KWin確認は未実施であり、source review以上の成功とは扱わない。
- `--placement` はnative WaylandのKate／Konsole専用手順を表示し、従来の電子辞典手順・観察promptとは分離する。`--since` と併用可、`--commit` は新しいレポート2ファイルだけ、pushなし。新cursor／placement等の行がなければ未取得として切り分ける。スクリプトはGUIを操作せず、設定変更・サービス再起動も行わない。
- 親独立試験は、Python対象13件成功、全Python **232件・2 skip・23.966秒 PASS**（`/tmp/opencode/atok-cursor-diag-parent-python-full-20261024-03.log`）、Engine診断ON/OFF・hidden 3経路・lifetime **6/6・30.34秒 PASS**（`atok-cursor-diag-parent-engine-review-20261024-02.log`）。最終全体はlayer／KWin配置ONで **Debug108/108・227.97秒、ASan/UBSan・LSan108/108・238.10秒 PASS**（`atok-cursor-diag-parent-final-{debug,asan}-20261024-04.log`）。全体試験前後のsource／test／CMake差分SHA256はともに `8d565cc11d37cfcaafdb4348c8b9b79c9901b5efe3980805f180970f947bcd82` で一致した。
- 利用者承認に従い消失修正・診断・回帰・文書を同一コミットの対象とする。既存AGENTS削除とswap、製品資産・ユーザーデータは対象外。ホスト導入・実GUI検証・pushなし。カーソル位置への配置そのものは引き続き未修正。

### 2026-10-24 候補窓なし配置の隔離調査・実KWin registry比較

- 利用者のfetch／確認依頼に続き、承認された実機レポート2件をfast-forward mergeしてHEAD `29300db`。最新 `20261024T085743Z-0bb6a36e` は309行、cursor13件すべてwayland／relative_rect=0／unspecified／rect_valid=0、hidden STATE保持7件、固定配置9件、横配置4件。最初のhidden表示から確定まで約14.8639秒。目視結果・アプリ別操作記録は含まれず、Kate／Konsole別の受入とは扱わない。
- 利用者が隔離調査の開始を承認。KWin `8dfcb9b21b20c71d3d0bd39634be02d23433340d`（Plasma/6.6）とFcitx5 `456ff901705de75a979fa4b75b4be35edc73aeb9`（master）の公開ソースをレビュー。調査したKWin script／VirtualKeyboard D-Busにはcaret矩形の公開経路がない。通常Wayland接続からinput-panel／input-method v1はglobal filterで隠される。Fcitxの公開Wayland接続callbackは既存接続も通知するが、KWinは単一panelを保持し、追加panelの構築は前panelをdestroyする。独立anchorの共存を仮定しない。
- 親が `tests/probe/test_kwin_registry_isolated.py` をRED作成。既存開発imageで実行してrunner不存在の失敗を保存（`/tmp/opencode/atok-kwin-registry-red-20261024-01.log`）。coderへ製品なし実KWin用Dockerfileとrunnerの実装を委譲した。既存 `Dockerfile.kwin-probe` はNode mockのまま維持し、実compositor検証とは分離。
- `tools/docker/Dockerfile.kwin-isolated` をbuildし、実KWin **6.6.6**（`kwin-wayland=4:6.6.6-0ubuntu0.1`）、`wayland-utils=1.3.0-1`、`dbus-daemon=1.16.2-2ubuntu4` を使用。依存取得はbuild時のみ。image内kwinのCAP_SYS_NICE file capabilityを除去し、ホストのcapabilityや設定は変更していない。build logは `/tmp/opencode/atok-kwin-isolated-build-20261024-01.log`。
- 親独立Docker実測は `--network none --cap-drop ALL --security-opt no-new-privileges --user 1000:1000`、repoROのみ。ホストdisplay／D-Bus／device／HOME／製品mountなし。runnerがfresh HOME・XDG・runtime、private D-Bus、virtual backendを用意し、専用inputmethod helperの完了とbus継承も確認する。通常接続と専用接続の双方でwl_compositorあり、input-panel／input-method v1は通常でなし・専用であり、v2 managerは双方でなし。4種類だけの比較であり、他protocolがないという意味ではない。
- 親レビューで出力の再openによるsymlink race、helperの未完了capture、busの自己申告、group leaderが終了済みの場合のteardown漏れを修正するようcoderへ委譲。出力fdはO_EXCL作成のまま保持、helperは終了code付きの完了通知を使い、private busを実問い合わせする。親のoffline試験はopt-inなし拒否、既存file／symlink保持、protocol名完全一致、終了済みleaderのprocess groupへのSIGTERMを検査。最後のteardown REDは `/tmp/opencode/atok-kwin-registry-teardown-red-20261024-01.log` に保持した。
- 最終親独立試験: 実KWin registry **1/1・0.466秒 PASS**（`/tmp/opencode/atok-kwin-registry-parent-real-final-20261024-02.log`）、Python **236件・2 skip・21.233秒 PASS**（`/tmp/opencode/atok-kwin-registry-python-final-20261024-02.log`、新offline安全試験4件を含む）。別起動の実測JSONは `/tmp/opencode/atok-kwin-registry-parent-result-20261024-01.log`。version／help取得時のreal-time priority拒否とQThreadStorage終了warningは保存し、権限追加で回避していない。製品コードは無変更なのでC++全体buildの再実行はしていない。
- **到達点はregistry制限の確認のみ**。合成text-inputからのcaret追従・窓移動・focus維持・候補panelとの所有権切替・Fcitx実接続との統合は未検証。次は単一panelの所有権を調整する方式を製品なし隔離環境で試す。上流overlay配置試験はソースを読んだだけで、この場で実行したとは扱わない。実機の再採取はまだ依頼しない。
- ホスト導入・GUI操作・設定変更・commit・pushなし。既存AGENTS削除とswapは保持し、製品資産・ユーザーデータは扱っていない。調査文書・専用probe・試験は未commit。消失修正・通常入力・音声・既存横配置の実装は変更していない。

### 2026-10-24 hidden Wayland anchor実装・実KWin追従／復帰検証、実機受入待ち

- 利用者が、動作または実機確認が必要な段階まで進めてコミットすることを承認。親がpolicy、借用connection、protocol build依存、anchor診断、実KWin panel追従／復帰のテストを追加し、実装は指定coderへ委譲した。初期REDは `/tmp/opencode/atok-detail-anchor-policy-red-20261024-01.log`、`atok-detail-anchor-connection-red-20261024-01.log`、`atok-detail-anchor-packaging-red-20261024-01.log`、`atok-detail-anchor-diagnostics-red-20261024-01.log`、`atok-kwin-panel-red-20261024-01.log`。先のcoderの途中engine失敗は親既存cacheで2/2・7.30秒成功を確認し、実装修正前のregressionとは断定せず環境差として扱った（`atok-anchor-parent-baseline-engine-20261024-01.log`）。
- `DetailAnchorConnection` はFcitxの既存 `wl_display` を借用し、自分のregistry／compositor／shm／input-panel proxyと透明1×1 surfaceだけを所有する。ARGB全ゼロ、空input region、4byte memfd。接続のdispatch／roundtrip／disconnectやuser data変更は行わない。失敗はanchorだけ無効化し、通常入力をabortしない。Wayland moduleの公開callbackとFocusGroup一致による一意な接続だけをcontrollerが選ぶ。
- policyはKWin配置ON・native frontend wayland・classicui・active/focus・有効なfocused hidden snapshot・詳細表示中・接続一意・実UIが空であることを必須にした。clientPreeditは空判定から除き、候補／aux／server-side preedit、ClientSideInputPanel、custom UIはanchorを禁止する。v2／dbus／xim等の入力や音声を無効にする変更ではない。
- 親レビューで、EventDispatcher.scheduleだけではUIManagerのdefer flush後という順序を保証できないことを指摘。acquisition時は一度ICのInputPanelを同期flushし、戻った後のgetter／世代／接続一意性を再確認してからmapする方式に修正した。同じownerのprepared latchで自己flush再帰とSTATEごとの再作成を防ぐ。Fcitx5.1.19のimmediate更新も内部でflushを通ることを公開sourceで確認し、FlushUIの外部利用可能phaseで候補UI dispatch前のunmapを行う。ReservedFirst等の外部禁止phaseは使わない。
- Engineは詳細表示3経路・snapshot後の候補UI同期と結合し、hide／失敗でclear、teardownではcontrollerを先に破棄する。遅延処理はweak lifetimeと世代で無効化する。既存viewer、production geometry script、leaseの認証・有効期限・曖昧時拒否、非表示STATE保持、音声と画像描画は変更しない。新metadata診断 `component=anchor event=state` はfrontend／UI固定分類、eligible、connections、mapped、panel_empty、単調時計だけで、collectorも固定schema検証と二重sanitizeに対応した。
- 製品なしhelperにxdg-shell＋text-input-v3 clientと候補相当panelを実装し、anchorだけはproduction低levelソースを直接使用。専用image `atok-kwin-isolated:panel-resolute` をbuildしてKWin6.6.6で実測した。image初回build時に存在しない `wayland-scanner` package名で失敗し、実際の提供package `libwayland-bin` へ訂正。依存取得はbuild時のみで、実測はnetwork無効・capability全drop・no-new-privileges・UID1000・repoRO・ホストdisplay／D-Bus／device／HOME／製品mountなし。
- candidate段階が3回続けて失敗したため実行を止め、親レビューを実施。証跡は `/tmp/opencode/atok-kwin-isolated-failure-1792834124-9.log`、`1792834160-9.log`、`1792834200-9.log`。正しいgeometryとactiveは得られていたが、test-only observerがJS非公開のreadyForPaintingをundefinedからfalseへ誤分類していた。KWin window.hでは該当signalは公開されるがQ_PROPERTYはなく、production scriptと同じunknown／false区別へ訂正した。Qt.rectへの未確認依存も既存typed geometry更新へ直し、window移動後は旧sampleを採用しない条件を追加。geometry／focus／panel数の期待やproduction安全検査は緩めていない。Nodeの欠落property／Qt.rectなしfixtureも成功。`atok-panel-observer-api-red-20261024-01.log` は修正と並行して既にPASSだったため、名前に反してRED証拠とは扱わない。
- 親独立実KWin実測は、client原点(100,100)、caret(30,40,2,18)で候補(130,158,160,40)→production anchor(130,158,1,1)。caretを(70,90,2,18)へ動かすとanchor(170,208,1,1)、client原点を(300,250)へ動かすと(370,358,1,1)、候補相当窓へ戻すと(370,358,160,40)になった。表示段階のpanelは1枚でclientはactiveを保持し、unmap／disable／client破棄後は0枚。JSONは `/tmp/opencode/atok-kwin-panel-parent-result-20261024-02.json`、実行logは同名 `.log`。これは合成入力先／候補相当窓とproduction低levelの実測で、実Fcitx classicui＋製品LE＋Kate／Konsoleの目視受入とは区別する。
- 最終親独立Docker CTestはlayer／KWin配置ONで **Debug110/110・227.21秒、ASan/UBSan110/110・239.77秒 PASS**（`/tmp/opencode/atok-detail-anchor-parent-{debug,asan}-final-20261024-01.log`）。新anchor lowlevelのC／C++とaddonへsanitizer flagsが付くことも確認（`atok-detail-anchor-parent-sanitizer-flags-20261024-01.log`）。旧Debug／ASanの独立physical cacheを使い、同一cacheを並行再構成していない。
- 最終実KWin registry＋panel **2/2・3.892秒 PASS**（`atok-detail-anchor-parent-kwin-final-20261024-01.log`）、Python **239件・2 skip・21.505秒 PASS**（`atok-detail-anchor-parent-python-final-20261024-02.log`）。feature OFFは従来imageでaddon build＋policy／engine／lifetime **3/3・7.60秒 PASS**（`atok-detail-anchor-parent-feature-off-20261024-01.log`）。Node observerと既存production geometry scriptの回帰もPASS（`atok-detail-anchor-parent-node-final-20261024-01.log`）。addonはlibwayland-clientが加わるがQtをlinkしていない（`atok-detail-anchor-parent-link-check-20261024-01.log`）。
- source／test／tools／data／CMakeの追跡・新規ファイル340件の集約SHA256は全体試験前後で `70af447f94a7389b5c9e77cae1ea0f3b9827b85c4a4617449899ae19139d1a31` が一致（`atok-anchor-final-inputs-before-20261024-01.log`）。build用公開protocol XML／scannerはDockerfile.detailのpassive-developmentにのみ依存を追加し、ホストやruntimeへ開発packageを要求しない。
- 到達点は**実機受入用実装と隔離検証の完了**。利用者は同一版bundleへ更新後、native WaylandのKate／Konsoleを別々に、非表示End・5秒静止・窓移動・候補再表示・終了境界・音声を確認する。手順とrollbackは `docs/detail-window-desktop-test.md`、採取は `python3 tools/probe/collect_electronic_detail.py --placement --commit`。test-only observer／move scriptは実機に読み込まない。ホスト導入・GUI操作・設定変更・pushなし。利用者の依頼に従い調査・実装・試験・文書をコミットし、既存AGENTS削除・swap・製品資産・ユーザーデータは含めない。

### 2026-10-24 初回表示を位置情報受理後へ変更

- `08bce5c` の後、利用者から「一瞬端に出てからカーソル追従する。位置計算後に表示できないか」と報告。viewerはshow要求時にleaseがない場合も固定位置へmapし、別process／KWin script経由のgeometryが到着すると移動していた。押下時の計算処理だけが原因なのではなく、初回mapと非同期geometry受理の順序の問題と判断した。
- 親がpure first-show gate、actual Viewerのoffscreen統合、認証済geometry受理revisionのREDテストを追加し、指定coderへ実装を委譲。puregateはheader不存在、busは新API不存在でREDを確認。Viewer統合の初回compileは編集中のhideラッパーがprivateでproduction mainからも呼べない状態を検出した。親旧cacheにCMakeCacheが残っていなかったため、今回の親Debug／ASan／OFFは別の新規cacheを使用した。
- 初回map前だけgateし、表示境界後に受理した認証済active geometryを使って配置を適用してからshowする。既存change callbackの同geometry／同id heartbeat dedupは維持し、別のaccepted callback／revisionで待機を解除する。untrusted／直接呼出し／malformed／inactiveはrevisionを進めない。既存の認証・UID・owner・期限・曖昧時拒否は緩めない。
- 待機は単調時計とsingle-shot Qt timerで最大1000ms、入力event loopをblockしない。取得不能では固定位置fallback。内容更新でdeadline／freshness境界を延長せず、表示済み更新ではremapしない。hide／close／不正message／EOFの既存終了経路は待機もcancelする。テスト用の位置ready injectionはcompile時限定でproductionのstdin／環境変数には公開しない。
- 親レビューで、timer自体の再startによる期限延長、CoarseTimerの早め発火後に待機が残る可能性、timeout後に旧leaseを再許可する可能性を指摘し修正対象とした。feature OFF試行の1回目は親のtarget名誤記で停止、2回目はfeature guard外のfield参照でcompile失敗を検出しcoderへ修正を依頼した。これらの失敗を成功として扱わず、後続の検証結果と分ける。
- ホスト導入・設定変更・GUI操作・pushなし。今回の目標は初回showの順序であり、実機でのちらつき解消の目視確認は利用者に依頼する。通常入力・音声・候補anchor backend・画像turn semanticsは変更しない。
- 親独立feature OFFのaddon／viewer buildとfirst-show／viewer-window **3/3・0.73秒 PASS**（`/tmp/opencode/atok-first-show-parent-off-final-20261024-01.log`）。Python **239件・2 skip・42.237秒 PASS**（`atok-first-show-parent-python-20261024-01.log`）。従来の製品なし実KWin registry／anchor引継ぎも **2/2・5.609秒 PASS**（`atok-first-show-parent-kwin-20261024-01.log`）。後者はanchor backendの非回帰であり、今回のviewer初回frameの目視確認ではない。
- actual Viewerの待機／取消し／期限／再表示テストはfeature OFFでも同じorchestrationへin-process injectionして実行し、親で10回連続成功（`atok-first-show-parent-timer-repeat-20261024-01.log`）。productionにはテスト用entryを公開していない。offscreenの成功は実Wayland surfaceの初回frameを保証するものではない。
- 初回の親full検証はDebug112/112・224.35秒成功。実装freezeより早くcompileされたobjectが残る可能性をmtimeで確認したため、その結果だけを最終版の根拠にせず、freeze後に全targetの再buildと全CTestを実行し直した。最終結果は **Debug112/112・228.26秒、ASan/UBSan112/112・239.49秒 PASS**（`/tmp/opencode/atok-first-show-parent-debug-final-20261024-01.log`、`atok-first-show-parent-asan-final-20261024-01.log`）。cacheは別々で並行再構成していない。
- freeze前後確認時のsource／test／tools／data／CMakeの343ファイル集約SHA256は `d8ec32e42d5ba3b0d4acd83aadb64625b449f0ab5e5aaad4564b0d89b8be02bc` で一致（`atok-first-show-parent-inputs-20261024-01.log`）。既存AGENTS削除とswapはコミット対象外として保持。更新・確認・戻し方は既存desktop-testを使い、native Wayland Kate／Konsoleで初回から隣接位置へ出るか、待機中終了で復活しないかを利用者が確認する段階。

### 2026-10-24 利用者の実機確認・page0同音語用例の対応開始

- 利用者が初回ちらつきについて「直った」と確認。XWaylandは約0.8秒の遅延後に右上固定表示されることも確認した。XWaylandの隣接配置や、未報告のアプリ別操作を受入済みとは読み替えない。
- 変換済み・辞典該当なしの場合は窓が出ずcrashもしないとの報告。純正の最後に表示した辞書を再検索して該当なしメッセージを出す動作は認識しつつ、辞書記憶が未実装の現状では無表示で実用上問題ないと利用者が受容した。今回その動作を変更しない。
- 利用者から候補一覧を出す前の同音語用例対応を依頼。既存page0調査は津／日本等で電子辞典通知を確認した一方、用例を持つ語の初回Space状態での同音語本文生成を未測定としていた。指定disassemblerへこの点だけの既存結果精査・隔離実測と安全な取得可否の調査を委譲した。親は逆解析を代行せず、native根拠のないordinal捏造やpage認可の撤去は行わない。
- フル辞書storeで再実測した担当の返信は「page0でfresh同音語groupを取得」と主張したが、保存された `investigation/atok-page0-homonym-analysis-20261024-02/FINDINGS.md` は逆に「page0では通知なし、page presentのpositive controlのみ通知あり」と記述していた。親が矛盾を検出し、成功と解釈せず実装を保留。新しいdisassembler contextへ保存済みJSON／callback logのstep・request対応だけを再検証するよう依頼した。追加の製品実行や既存証跡の書換えは依頼していない。
- `df` でホスト `/tmp` は7.7GiBのtmpfsが100%使用、空き0、物理disk側は147GiB程度の空きを確認。既存ファイルを削除せず、追加成果は管理外の物理disk側へ置く。担当runのenvironment不備・容量不足による途中失敗も成功扱いしない。
- 再検証の新証跡は同管理外directoryの `REVIEW.md`。page0の `f1_inj14_p0` はreq12／seq1（worker3.log82〜88行）で、8c電子辞典通知のみ・88100003なし・page生成なし・JSON前後状態不変。88100003はpage presentのreq15／17／27／30だけで確認した。前担当の「page0取得成功」という返信は誤りとして棄却する。ただしこの負例を、未調査のすべてのLE操作に一般化して原理的取得不能とはしない。
- 次の限定調査として新disassemblerへ、候補一覧や選択を変えずに現在語の用例を得る別の固定AUX／公開LE操作の探索を委譲した。既存evt14の同条件反復は行わず、小さいstatic領域から取得候補を特定する。副作用ある候補循環→復元を勝手に実装すること、state書換え、番号捏造、任意AUXのIPC開放は認めない。根拠のある取得手順が確定するまでworker／FEの実装は保留。
- 公開AUX調査の結果は管理外 `investigation/atok-page0-homonym-accessor-20261024-01/FINDINGS.md`。GETの用例候補0x88201006は応答provider定義が製品bundle内で見つからず、呼出し側ID供給も必要とのstatic報告。危険なdispatchは実行していない。既存evt14／evt17等は状態操作で、現在の公開surface内でpage0用の有効な取得手順は未発見。これは調査範囲内の結論であり原理的不可能性の証明とはしない。
- 最後の限定調査として新disassemblerへ、coreの既存getterから現在変換spanのHomonymID／SubIDまたは用例handleを入力不変で取得する経路だけを追うよう依頼。scopeをDicUTや任意語検索へ広げず、固定version下でも型・ABI・寿命・副作用の根拠が不十分なら実装不可として報告を求めた。今回もsource実装・候補循環・内部state強制・未定義GETの実行は依頼していない。
- 限定core調査の成果は管理外 `investigation/atok-page0-homonym-core-20261024-01/FINDINGS.md`。担当のstatic追跡では、用例getterは明示handleを必要とし、handleはcoreの候補table／用例sortを経たpacket構築で設定される。page0の現在語からID／handleを入力不変で取得する既存getterは調査範囲で未発見。coreのcommand処理は状態操作のためread-only getterとして代用しない。新規runtime probeは0件、既存のpage0負例とpage present正例に照らした判断である。
- 内部gateの語義やpage0時の実行時値は未測定のまま残っており、担当の強い「ABI上不能」という表現を未調査の全手法に一般化しない。親の到達点は**今回調べた既存手順では、安全な取得経路を確定できず実装保留**。候補生成へ踏み込む別設計が必要で、選択を変えて戻す回避・内部state強制・番号捏造・安全検査撤去を行って機能成功とすることはしない。
- 今回は調査記録の更新のみ。worker／FE／viewer／IPCの機能変更や機能完成を主張するmockテスト追加はなし、build／GUI受入成功も主張しない。該当なし無表示の受容、音声、候補一覧表示後の既存用例と配置は維持。ホスト導入・設定変更・製品変更・清掃・commit・pushなし。利用者へ制約を報告して次の範囲を確認する。
- 利用者が「1.0.0では制約にしよう。残件として積んどいて」と承認。候補一覧表示前の同音語用例は1.0.0の既知の制約として受容し、`docs/backlog.md` の **DETAIL-001** に延期登録した。READMEへ制約と当面の操作（候補一覧表示後にEnd）を明記し、HANDOFFにも今回の区切りを追記。対応完了とはせず、再開条件と受入条件を残す。機能実装・version変更・ホスト操作・追加解析は行わない。

### 2026-10-24 変換前の省入力・推測候補の調査開始

- `78fce03`、`feature/abbreviation-prediction` で開始。利用者が対象を「変換キーを押す前に出る候補」と定義し、MCP検索によるFcitx対応調査→Disassemblerによる候補取得経路調査→実装可否報告を依頼。機能実装は未承認。既存の `D AGENTS.md` とswapを保持する。
- MCP `web-and-file.search_web` と `fetch_page_contents` でFcitx5／fcitx5-mozcの公開一次資料を確認。Fcitx上流 `456ff901705de75a979fa4b75b4be35edc73aeb9` のInputPanel／CandidateListと、Mozc `78376a9d375d9e32a04cec0c90510795279fed79` のresponse parser／config／candidate_windowを参照。変換前候補の表示・未選択状態・候補クリックをエンジンへ戻す仕組みは利用可能。基本APIはFcitx5.0.21にも存在し、現connectorの要求版5.1.19で最新上流専用APIが必要となる話ではない。リンクと制約は `docs/prediction-investigation.md`。
- Fcitx側がATOKの候補を生成するという意味ではない。指定Disassemblerへ、BasicAux／純正clientの候補通知shape・発行契機・idle timer・選択／確定／取消しを限定調査するよう依頼。実装／repo編集は依頼せず、必要なら既存安全runnerに従うfresh-store隔離CLIのみを許可した。ホスト設定・製品原本・実ホームは変更しない。
- `df` で `/tmp` は引き続きtmpfs100%・空き0、物理disk側は147GiB程度の空き。新規証跡は管理外 `investigation/atok-prediction-analysis-20261024-01/`、保存済み証跡を消さない。現時点ではFcitx表示のAPI適合だけを確認した段階で、ATOK候補取得／実GUIの成功はまだ主張しない。

### 2026-10-25 省入力・推測候補の条件付き実装承認

- 利用者がcoder構成を `local-coder0` と `cloud-coders` に整理し、localを優先、使用中ならcloudを使う方針を指定。また「推測変換・省入力候補が実装できそうなら実装しておいて」と承認した。確認必須の質問は現時点ではなく、ATOKの設定・純正操作を優先する方針を伝えた。
- 限定解析中のDisassemblerへ追加承認を通知。ただし解析担当に実装を任せるのではなく、取得／選択／確定の根拠が揃ってから親がREDを書きcoderへ委譲する。現時点で機能コードは未変更、実装可能性・CLI成功・実GUI成功は未確定。ホスト設定／実ホーム接続／GUI操作を許可されたとは解釈しない。
- 第一段解析が終了し、親が保存ログreq104〜105（934〜946行）を照合。Space前の `0x8a100003` type0／DataNum1／s2候補→Showと、固定event1のLE正規COMMIT=s2を確認した。単一候補の経路を実装可能と判断。複数候補／キー操作は未確定のため新Disassemblerへ候補モデルとSC0x33d選択意味だけの限定追加調査を委譲し、未確認番号を実装へ流用しない。
- 親REDはadapter所有cache／失効、workerの広告revision＋snapshot照合と二重選択拒否、FEの112codec／標準候補表示／正規commit／stale失焦クリック拒否／旧worker非対応を対象。adapterとworkerは未定義field/APIでcompile RED、FEはDocker Debug build成功後 `unknown reply` でRED。最初のFE buildは出力directoryのUID不整合でPermission denied、1000:1000へ整合させた再試行がRED到達（権限検査の撤去ではない）。
- local-coder0へadapterを優先委譲、local使用中の独立したworkerとFEをcloud-codersへ委譲。cloudの途中返答はwire／codecだけの未完成であり、完成とは扱わず後続実装を継続依頼した。証跡場所と範囲は `docs/prediction-investigation.md`。親は管理外に通常worker用のnative受入テストを作成したが、製品再検証・全回帰・GUI成功はまだ未確認。
- FE coderの初期4ケース成功報告後、親が追加のsnapshot認証REDを作成。Docker親独立9ケースでfeedback変更／total変更が未検出となる2失敗を確認した（`connector-prediction-parent-red-20261025-01/review-red.log`）。preedit／caretだけでなく全snapshot identityを照合する修正を再委譲。さらに同一snapshotの2秒heartbeatで候補が消える問題を `prediction_engine_heartbeat` で再現（同dir `heartbeat-red.log`、3.02秒FAIL）し、同一状態のみ保持する修正を依頼した。模擬試験の初期成功を機能全体の成功とは扱わない。
- 親の既存Python単体回帰は **239件・2 skip、22.454秒でPASS**（同管理外dir `python-final.log`）。初回は開発試験のtmpfsがnoexecで実行／dlopen不可、IIIMF header／build mount不足、次回はUID1000のpasswd entry欠落で失敗した。開発試験に必要なcontainer内exec tmpfs、外部headerRO・専用buildRW、既存synthetic passwdROを整合させて再試験した。ホスト設定・peerUID検査を変えず、実製品隔離試験と依存取得・単体試験を区別した。
- 通常workerの親build予備確認は、直接script実行の権限エラー後に `sh tools/build_worker.sh` で再実施し、並行adapter APIが未到着のcompileエラーを確認（管理外 `atok-prediction-parent-native-20261025-01/build-worker{-02,}.log`）。native成功とは扱わず、adapter担当へ統合依存と合意済み公開APIの先行確定を伝えた。ログを消さず、未完成をパッケージへ導入しない。
- FE修正後の親独立Debug再検証は **10/10 PASS・8.53秒**（`connector-prediction-parent-red-20261025-01/review3-tests.log`）。候補の空ラベル／未選択表示、同一STATEの保持後のクリック確定、snapshotのfeedback／page変化・重複／欠落／別session応答の拒否、失焦／入力変更後の旧クリック、旧worker拒否を確認。これは模擬Fcitx経路の結果であり、通常worker＋実LEの往復・全体回帰・実GUIは別途検証待ち。
- 配置ON／ASanの親初回configureは、既存 `atok-x3-fcitx5:detail-layer-qt6` imageが古くwayland-scanner／input-method v1 XMLを欠くため失敗。既存Dockerfile.detailのpassive-development targetを新tag `atok-x3-fcitx5:prediction-development-20261025` へbuildして成功（`connector-prediction-parent-on-20261025-01/image-build.log`）。開発依存の取得だけで、ホストへの導入や実LE試験のnetwork許可ではない。新imageで配置ON Debug／ASan全体の再検証を開始し、結果は未確定。初回失敗ログは残す。
- 親配置OFF全体初回は102件中47失敗（`review3-full-tests.log`、271.92秒）。詳細helperがunsafeとして拒否されていた。親が作成したbuild出力directoryがumask由来の775だった一方、実行fileは755／UID1000であり、既存の親directory安全検査に抵触した。親作成の専用build directory3つだけを755へ整合させて再試験開始。製品sourceの安全検査やホスト設定は変更せず、初回失敗を成功扱いしない。
- FE担当のfreeze報告後、保存済み `connector-prediction-frontend-review-20261025-01/ctest-allfe.log` の79/79・228秒PASSを親が確認。親配置ON全体は120/122・216.89秒で設定保存2ケースがabort、直後の対象2件再検証は2/2・13.40秒PASS。親OFF再検証は101/102・223.40秒で既存span-no-snapshotがworker切断後にtimeoutした。全体成功とはせず、対象反復と異常終了時のcontainer内fixture診断保存を開始。配置ON／ASanのコンパイルを含む並行負荷はあるが、原因を負荷と断定したりdeadlineを延長して回避したりしない。
- span-no-snapshotの親独立10回反復は全10回PASS・25.68秒（`connector-prediction-parent-red-20261025-01/span-repeat.log`）。単独反復では再現せず、全体での一度の失敗ログは保持する。これだけで全体成功とはしない。
- 設定保存の親対象2件×各10回反復は全20回PASS・136.41秒（`connector-prediction-parent-on-20261025-01/save-repeat.log`）。deadline変更なし。全体の散発的失敗の原因は未確定のままで、対象反復の成功と区別する。
- 追加Disassemblerの限定解析終了。`atok-prediction-selection-20261025-01/FINDINGS.md` を親が読取り、s2＝1候補、event1＝index0設定＋key-list生存時だけ確定、複数候補は未実測を確認。新probeは実施しておらず静的根拠と保存ログ照合である。内部呼出し成功と確定成功を分けるため、親worker REDへnoCOMMIT／不一致COMMIT／二重COMMIT／FORWARDを追加し、正規COMMIT1件・候補全文一致まで外部出力を保留する改修をworker担当へ委譲。adapter API未到着によるcompile依存は継続し、追加REDはcompileエラーで停止したログを保存（`connector-prediction-parent-red-20261025-01/dispatch-identity-red.log`）。
- 親配置ONのASan／UBSan／LSan全体は **122/122 PASS・246.85秒**（`connector-prediction-parent-asan-20261025-01/tests-02.log`）。新開発image、UID1000・専用builddir755・コンテナexec tmpfsで実施。FE候補表示／古い応答拒否／heartbeatを含むが、adapter／workerの新C経路はまだ別途compile待ちであり、この結果を通常worker＋実LE成功とは扱わない。worker担当から到着したCOMMIT quarantineの差分を親が読み取り、失敗時cacheclearと整合するよう親fixtureの予測textをheap所有へ変更した。
- local adapter実装が到着し、親独立のC32＋ASan／UBSan単体は先行RED範囲でPASS（`adapter-parent-final.log`）。worker compileは出力quarantineのsigned／unsigned比較2箇所で-Werror停止（`dispatch-integrate-red.log`）。localが空いたので、新contextのlocal-coder0へworker統合・C回帰・新テストの既存runner登録を優先委譲した。
- 親adapter source reviewで、失焦中SetDataのcacheがrefocus後Showで復活し得る点と、ns0でも合法な非NULL文字列配列pointerをShow／Hideが過剰拒否する点を検出。親末尾REDを追加してruntime abortを確認（`adapter-lifecycle-red.log`）。localはworker担当で使用中のため、この独立2点だけcloudへ限定修正を委譲。従来のtype4Hide隔離・文字列上限・世代認証・optional decodeの通常入力保護は変えない。
- adapter境界2点の差分が到着。担当はbookworm imageのcmake不足を理由に検証未完了と報告したが、この単体はgcc直接実行で足りるため、親が独立して **新RED全体C32＋ASan／UBSanをGREEN** と確認（`adapter-edge-parent-green.log`）。続けて既存 `test_adapter.sh` のadapter／homonym回帰もPASS（`adapter-edge-regression.log`）。通常worker buildは依然worker側compile修正待ちで、`build-worker-04.log` に失敗を保存した。adapterの成功と製品往復を混同しない。
- local worker統合が到着し、親通常worker buildはPASS（native-01 `build-worker-05.log`）。親dispatch C32はPASS、ASan初回は親commandでdicset_profile.cを二重列挙したためlink失敗、重複を除いた独立再試験はC32 ASan／UBSan PASS（`dispatch-parent-sanitized-green.log`）。担当のC32 readonly21件・関連sanitizer成功ログは管理外 `atok-prediction-worker-integration-20261025-01/`。
- 親通常workerでhardened fresh-store実LEを実行したが、20unitで予測がhiddenのままとなりFAIL（`atok-prediction-parent-native-20261025-01/{run-native.log,result.json,worker.log}`）。同じ学習手順のsnapshotと保存traceを比較し、新raw『かんじ』feedback[2,2,2]／visible0に過去lookupのtotal9／39・page_count9・候補配列が残るため、workerとFEのpage-less条件が通らないことを確認。実装の安全条件を緩めず、hidden全rawの描画で過去pageを失効する親RED（reverseのhidden変換候補は保持）を追加してruntime134確認、localへ修正を委譲。保存済みnative失敗証跡は上書きせず再試験用 `run_native_v2.sh` を追加した。まだ製品往復成功ではない。
- 親配置ON Debugの再build＋全体回帰は **122/122 PASS・230.23秒**（`connector-prediction-parent-on-20261025-01/tests-03.log`）。先行ASan122/122と合わせFE全体の成功を確認。ただし並行中のadapter過去page失効修正は別のC経路であり、その修正完了後のC再検証と通常worker実LE往復は引き続き必要。
- 過去page失効の担当local-coder0が利用枠上限エラーで停止したため、進行状況の推測や親による実装に切り替えず、独立した新cloud-codersへ同じREDとscopeを引き継いだ。優先順はlocal→使用不可時cloudを維持。親は追加でvisible lookup／mixed decoration保持のnegativeも新REDへ追加し、安全条件を緩めない。ホスト設定変更や課金設定操作は行わない。
- cloud引継ぎ時に過去page失効の実装差分が既に到着しており、追加編集せずC32／ASanでGREEN確認との報告を受領。親がsourceとREDを照合し、focused／hidden／page_count非zero／preedit非空・全feedback2の条件だけでpage所有候補／注釈／番号を破棄し、reverse／mixed／visible lookupは維持することを確認した。
- **親通常worker＋実LEのfresh-store受入が2回PASS**。新規 `atok-prediction-parent-native-20261025-02/` と `-03/` に通常build／`run-native.log`／`result.json`／`worker.log` を保存。両runともworker SHA256 `71afd467fa368afc78cfd30ae177cc9cf7f462b16028157cbd5aee3d7903e2a4`、7 training unit後にquery113でrevision214の候補を取得し、select114で正規COMMITの全文一致、次の同一selectはE_STATE、その後queryはhidden、通常変換・取消し・DESTROY／STOPとworker exit0を確認。query前後のsnapshotとfresh-store全file hash不変もassertした。特殊trace worker／sentinel KEYを使用せず、製品RO・network none・UID1000・peerUID・private HOME・fresh tmpfs storeを維持。元の失敗run-01は保持する。
- 最終親C回帰は `final-adapter.log`（C32＋ASan予測・既存adapter／homonym）、`final-readonly-02.log`（C32 readonly全体・新dispatch）、`final-wire.log`、`final-dispatch-sanitized.log`（C32 ASan／UBSan予測dispatch）がPASS。readonly初回はsynthetic passwd mountの付け忘れでuser_name assertion停止（`final-readonly.log`）し、既存passwdROを整合した再試験で成功。コードのUID安全検査は変更しない。
- 最終親Pythonは **239件・2 skip・20.910秒PASS**（`python-final-02.log`）。FE全体の最終結果は配置ON Debug122/122・230.23秒、ASan122/122・246.85秒。adapter raw-page修正は別C経路で最終C試験と通常worker実LE2回で検証した。実GUI受入・ホスト導入・設定変更・commit／pushは未実施、既存 `D AGENTS.md` とswapを保持する。初期対応の制限と利用者による操作手順はREADME／`docs/prediction-desktop-test.md` に記載した。

### 2026-10-25 省入力・推測候補のコミット承認

- 利用者が「OK。コミットしておいて」と承認。起点 `78fce03` の `feature/abbreviation-prediction` に、今回の実装・RED／回帰試験・文書をまとめてコミットする。文書の最新状態だけを更新し、検証済み機能コードは変更しない。
- 既存の `AGENTS.md` 削除と `docs/.gui-trial.md.swp` はstage対象外として保持する。管理外の製品資産・ユーザーデータ・調査実行物を含めず、pushやホスト導入は行わない。実GUI受入は引き続き利用者確認待ち。

### 2026-10-25 省入力データ設定の空Get修正依頼とRED

- 利用者が既調査の省入力用辞書の空リスト問題を修正するよう依頼。起点HEAD `16b43eb`、作業ツリーの既存AGENTS削除・swapを確認して保持した。以前の静的根拠と親実測を読み直し、保存成功／読戻し空成功／空Saveによる消去を区別する。実ホームの値を読む・復元する・GUI設定を変更する承認とは解釈しない。
- Disassemblerへ残るGUI codec4受理形式と表示名補完だけの限定確認を新規委譲。既知Ar formatterは `ON/OFF,1,basename,` で、ラベル付きSave値をそのまま返す案は採用しない。内部block初期化の全追跡や予測候補の機能拡張へ広げない。新解析成果は管理外 `investigation/atok-abbrev-settings-consumer-20261025-01/`。
- 親が合成worker RED `tests/unit/test_abbrev_readback_worker.c` を追加し、C32 compile成功後、非空保存値に対するGetが空でruntime134となることを確認（管理外 `atok-abbrev-settings-parent-20261025-01/red-{build,run}.log`）。本物のAUX_GET経路、GUI限定、全30枠、キー別対応、ユーザーデータ／未知key保持、OFF／live update／明示削除／missing、応答照合と安全なprofile fileを検査する。
- local-coder0は前taskの利用上限エラーで使用不可のためcloud-codersへ限定実装を委譲した。既存のlive pinned profile読取と安全検査を維持し、Saveや製品バイナリを変更せず、GUI向けの確認済みsystem30枠だけを補正する。現段階は未修正で、GUI再表示や通常worker実LE成功はまだ主張しない。

### 2026-10-25 親の独立実LE受入準備・RED

- 管理外 `investigation/atok-abbrev-settings-parent-20261025-01/acceptance.py` に独立CLI検査を追加。新規隔離storeでbulk31読戻し／正規formatter／Get前後profile byte不変、ラベル付き1枠保存、OFF、1枠明示削除、同storeで3世代workerを検査し、対象以外の全section／全key保持も比較する。旧調査scriptの全枠空Saveは実行しない。
- 既存通常workerを用いた実行は `cli-red/` に保存。製品RO／network none／UID1000／synthetic passwd／private tmpfs fresh storeの環境で、factory `システムデータ１=ON,1,atokkh.dar,慣用表現データ` にGet空を観測して期待どおり失敗した。後続Saveはassert前なので未実行。これはテスト自体の起動不良ではなく独立した実LEのREDである。
- Python全体の初回は239件中3failure／2error／2skip。実行コンテナのsynthetic passwd／IIIMF_SOURCE_DIRを指定していなかったことに起因する既存native-worker／PropertyAux build試験の失敗で、これを機能回帰成功とは扱わない。必要なpasswd・外部source RO・専用build RWを補った2回目を実行する。失敗logも上書きせず保持する。
- 2回目は **239件・2skip・21.934秒PASS**（`python-unit-02.log`）。PropertyAux native bridgeの実build／style query contractも成功。現時点の既存Python回帰であり、未到着のbackend実装や純正GUI受入の成功を意味しない。

### 2026-10-25 省入力Get補正到着・親の独立GREEN

- backendは `dicset_profile_abbrev_key/value` と `abbrev_get_reply` を追加し、正規全角system30のみをGUI roleのGetで補正。label付き保存値を検証してAr formatterへ変換し、ユーザーデータ／未知key／他section／通常roleは保持する。返信全体のtoken・status・名前順序・個数と重複を検査し、existing live pinned profileの安全検査を再利用。明示空値はstale LE値を消し、missingは保持する。Saveや予測候補処理の変更はない。
- 親が別Docker実行でreadonly-FOP一式と通常 `tools/build_worker.sh` を再実行して成功、新REDはGREEN。新テスト単独のC32 ASan／UBSan／LSanもPASS（親 `green-build/{readonly.log,worker-build.log,abbrev-asan.log}`）。製品・外部headersはRO、repo RO＋専用build RW、network none／UID1000／synthetic passwdを維持した。
- 親通常worker SHA256 `15d07828722957cef3c4dd9607c319d546244d16856d5e2f55fb073bde5019a7` で独立 `acceptance.py` が完走（`cli-green/{summary.json,ipc.jsonl,container.log,worker-*.log,*.aen}`）。factory5項目の正規Get、全31keyの順序・相関とON/OFF、空の第6枠へのlabel付き駅名保存、同store新worker再表示、OFF、明示空削除、3代目で削除保持を確認。対象外のfactory第5枠の駅名OFFと他4枠は保持した。
- 各Getの前後でprofile全byte不変、各1枠Saveの前後で全section／全keyを比較し、その枠以外は不変をassertした。これはCLI経路の受入であり、GUIのlabel補完／追加dialog／checkbox／削除clickの成功とは区別する。隔離純正GTK2担当へ修正版通常workerを連絡し、最終GUI受入を依頼した。parser不正grammarの追加回帰もcoderへ依頼中。未commit・未push、実ホーム・ホスト導入は未実施。
- 同じ親通常workerで既存の省入力・推測候補のfresh-store実LE受入も再実行しPASS（親 `prediction-regression/result.json`）。候補取得・ATOK自身の確定・二重選択拒否と、その後の通常変換を確認した。GUI-only補正が通常入力や直前の予測候補対応を壊していないことを、C合成回帰だけでなく実LE側でも確認した。
- 追加parser回帰は `tests/unit/test_dicset_profile.c` に登録。全30canonicalキー／別名拒否／flag・第2field・comma・空basename・制御文字label拒否、Unicode／空白を含む不透明表示dataと空label許可、missingと明示空を確認。coderのC32＋ASan／UBSan・更新readonly runner成功に加えて、親も別Dockerでこの最終parserをASan／UBSan／LSan付き再build・実行してPASS（`green-build/profile-final-asan.log`）。この追加はproductionコードを変更していない。

### 2026-10-25 純正GTK2の一覧表示は確認、編集dialog受入はblock

- GUI担当が新規通常worker／addonをDockerでbuildして隔離GTK2で確認。製品RO・network none・UID1000・private Xvfb／D-Bus／homeを維持した。GUI worker SHA256 `f2ef1b5da836faaac14a99293899da30cee5fda61d89f09ac0078fcd4a2bd42f`、addon `752acce4a310a3c29d737c5a2ba768e3480da15b89a3dc7f544f270de5032d98`。親独立buildとはbuild path等が異なり、hashを同一と主張しない。
- 親も `current-worker-abbrev-page/fullframe-abbrev-data.png` と `acceptance-summary.json` を確認。省入力データのTreeViewに慣用表現／英単語・文例ON、経済・ビジネス／コンピュータ・インターネット／乗換案内駅名OFFの5件が表示された。担当は実GTK modelとGetの30slotを照合し、label空の正規Ar Getから純正名称を復元したことを確認。GUI初回Get前後のfresh store全47 entryのfingerprint一致も確認した。
- ただし追加・削除buttonのXTest click後にmain画面が消え、dialogのtop-levelもSave wireも観測できないため、GUI編集の成功とは扱わない。画面消失の原因が座標／harnessか、純正GUI processの異常かは未確定。担当へbutton位置・focus操作・process exit/signal／stderr・window treeでの限定切分けと、独立した既存行ON/OFF保存再表示を追加依頼した。後続成功はまだ主張しない。証跡は管理外 `atok-abbrev-settings-gui-20261025-01/{REPORT.md,acceptance-summary.json}` と各run。

### 2026-10-25 GUIのOFF保存再表示成功と追加・削除の既存SIGSEGV

- GUI担当が限定切分けを完了。画像とGTK allocationでbuttonを照合し、Tab focusが「追加・削除(_A)...」であることを観測してSpaceでactivateしても、launcherが起動した純正GUI childはreturncode **-11／SIGSEGV**。xwininfo tree／psに別dialogはなく、Fcitxは稼働したまま。座標誤操作やwindow title pollだけの失敗ではない。
- 修正前worker（SHA256 `e3cabebb53187d8eaa04407995e13a54df4c97b561f7c50a1e13f7851a9fcc0b`、一覧は空だがAdd/Remove有効）でも同じfocus＋Space操作でSIGSEGVを再現。今回のGUI-only readback backendとは独立した従来の隔離環境上の不具合と判断する。クラッシュ内部原因や実ホストでの再現は未特定で、製品バイナリの変更やcrashの根本修正は行わない。
- 別fresh storeの `factory-row-toggle-cycle-04/` では、純正GUIの「慣用表現データ」をON→OFFにしてOK保存し、Save ACKと正常終了を確認。新GUIのGet／TreeView／画面でOFFのまま保持し、他4件も変わらない。続いてOFF→ONへ戻すcheckbox操作とSave request／ACK／正常終了も確認したが、その後の画面再表示は未確認。親も更新済み `acceptance-summary.json` のfocus／wait status／OFF再表示／Save値を確認した。
- GUIの追加／削除、新workerを用いたGUI再表示、ON復元後の表示は未受入。これらをCLIでの追加／削除／3worker再起動成功で置き換えて完成扱いしない。一覧読戻しと通常GUIのOFF保存再表示は確認済みとして、未検証範囲を `docs/settings-coverage.md` に明記した。実ホーム・ホスト導入・commit／pushは未実施。

### 2026-10-25 Consumer静的解析の完了とcodec呼称訂正

- Disassemblerの限定解析が完了。成果は管理外 `investigation/atok-abbrev-settings-consumer-20261025-01/FINDINGS.md` と関数dump。Docker内で製品RO／network none／UID1000の静的解析のみを行い、今回LEやGUIを新規実行していない。保存GNU／LLVM disassemblyの整形差を全文一致と扱わず、引用箇所の命令・即値を再生成GNU側と照合した。
- 当初依頼の「GUI codec4」呼称を訂正する。実際の `ReceiveAAPAbbrevProperty` → `packProfItem` は `g_PathInfoProfItem` の **codec7** でcomma分割し、末尾label空を受理する。nameはbasename化し、`GetAbbrevDataTitle` がDAR registryのkind-1 recordと照合してtitleを補完する。registry miss時はprofile label／basename／空へfallbackする。現行の純正Ar形式 `ON/OFF,1,basename,` は受理され、factory5件の実GUI観測と整合する。
- name空は表示行を作らずSave空文字、OFFは行を保持して無効にする。Save system30枠はON/OFF・1・basename・labelをjoinし、label空なら末尾commaを維持する。ユーザーデータはSave30枠から除外され、今回の補正から分離する方針と一致した。静的根拠は既存formatter・明示空／missingのテスト期待を支持し、productionの追加変更は不要。
- ユーザー側DARのregistry kind差によるlabel fallbackやserver Save parser全体、Add/RemoveのSIGSEGV内部原因は今回未解析。factory辞書でのGUI受入を任意外部DARや追加dialogの互換完成へ一般化しない。これで当初の限定consumer確認は完了、既知のGUI追加削除blockerは残件として保持する。

### 2026-10-25 省入力データ読戻し修正のコミット承認

- 利用者が「OK。コミットしておいて」と承認。起点 `16b43eb` からのGUI限定読戻し修正・合成／parser回帰テスト・runner登録・検証文書をまとめてコミットする。機能コードは検証済みの状態から変更しない。
- 既存の `AGENTS.md` 削除と `docs/.gui-trial.md.swp`、管理外の製品資産・ユーザーデータ・調査実行物はstage対象外。push・ホスト導入なし。GUI追加削除の既存SIGSEGVと未受入範囲は文書に残す。

### 2026-10-25 実環境の訂正と更新後のGUI未起動調査

- 利用者は追加・削除が実環境ではクラッシュしないと報告。以前の純正GUI SIGSEGVは隔離環境に限定した観測であり、実環境の不具合原因へ一般化しない。追加した省入力辞書が親プロパティを閉じて開き直すと空になり、推測候補も出ないとの報告は、当時の試験環境commit不一致に利用者が気付いたため、修正版での失敗確定とは扱わず保留した。
- 続いて更新とLEstore再作成・Fcitx5再起動後、通常日本語入力／変換は動くが、設定と辞書画面が無反応との報告。エージェントは実ホーム／ストア／GUI／設定に触れていない。利用者へ追加初期化や権限変更を求めず、既存collectorでの限定journal採取とレポートcommit／pushを案内した。
- fetch対象の指定branch `report/gui-launch-20261025` はremoteに存在せず、report refsを列挙して `report/abbreviation-prediction` の `0937557` を取得した。親 `f0cda5b` に追加されたレポート2filesのみで、mergeは行わない。REPORTのcheckout HEADは `f0cda5b`、journalctl終了0、sanitized516行。ただしcheckout HEADは実行binaryの版証明ではない。
- `settings gui_open reason=ok` 5件、`gui_blocked reason=input_busy` 1件と設定query成功を確認した。gui_openはstartProcessの直前であり、launcher実行成功やGUI描画の証拠ではない。既存collectorはlauncher stderr／子終了statusを保存しないので、これらの失敗がないとは判断できない。最新ソースに対する前段cloudの静的診断でもgate／launcher拒否／GUI初期Getをまだ区別できなかった。
- 利用者がこちら側での調査を承認し、復旧したlocal-coder0へpingを送ってから使用するよう指定。新sessionで `pong` を受け取った後、localへsource・既存隔離harness中心の診断のみを依頼した。必要な最小RED／追加診断を提案させ、親は実装に先立ってテストを書く。現在のrepo機能コードは `f0cda5b` から変更せず、既存AGENTS削除・swapも保持している。
- その後、利用者が本件はRED→GREEN実装よりDisassembler向きと指示し、coder0を停止した（cancel通知あり）。新Disassemblerへ直接引継ぎ、純正GUIの開始・bridge・初期通信・描画前終了とlauncherのpreflightを必要な範囲だけ調査する。production修正は依頼せず、隔離AddRemove SIGSEGVとの混同を禁止し、実機追加採取の要否を明示させる。管理外成果先は `investigation/atok-gui-launch-disassembler-20261025-01/`。この担当変更で機能コード・ホスト環境は変更していない。

### 2026-10-25 Disassemblerの起動診断完了・観測不足を埋めるRED

- DisassemblerはsourceとDocker内の実32bit製品／bridge ROを用いて、preflight成功、各安全検査の拒否、bridge初期通信失敗を分離した（管理外 `atok-gui-launch-disassembler-20261025-01/{FINDINGS.md,gate-repro.log,gate-repro-xauth.log}`）。network none／UID1000／private tmpfs／private Xvfbで実施。preflight拒否はstderr／終了1／窓なし。正常preflight後にプロトコルを返さないstand-inへ接続した試験では、bridgeのcontext失敗前にPropertyAux top-levelを観測した。このstand-in試験は本物workerでのGUI成功ではない。
- `gui_open` がspawn前の記録であること、両toolの共有起動chain、辞書側の構造化起動trace欠落、collectorのlauncher／bridge一般stderr欠落を確定した。実機の真因は引き続き未確定。Xvfbのlocal接続信頼によりcookieなしでも接続したため、実機XWaylandの認証成功／失敗をこの試験から断定しない。
- 最小の追加採取として、既存journalに既に存在し得る `atokx3-tool.py:` 拒否、製品名が明示されたGTK display error、`PAUX_BRIDGE event=api` の固定初期APIだけをcollectorで分類する方針を採った。root/path/環境/ユーザー名/認証cookie/生error/要求payloadを保存せず、固定enumとbounded statusのみを再構築する。stdoutや環境全dump、実GUI自動操作、実機ストアの読書きは追加しない。
- 親が `tests/unit/test_gui_launch_report.py` を追加しDockerでRED確認（管理外 `atok-gui-launch-report-parent-20261025-01/red.log`）。各拒否分類、未知errorの内容破棄、dependencies／Xエラーのtool分類、context API statusの範囲・重複拒否、canonical再sanitizeとreport保存、秘密文字列の非保存を検査する。実観測したinitialize／create_handleの入口APIも追加した。
- ユーザーが止めたcoder0に再診断は依頼せず、cloudへこの単純なcollector RED→GREENだけを委譲した。addon／worker／installed launcher／安全検査は変更対象外。既存 `--since ... --commit` の採取・生成2files限定commit・pushなしの契約を維持する。これは原因修正ではなく追加観測であり、stderrがjournalに届かなければ分類0件もあり得る。

### 2026-10-25 GUI起動失敗の固定分類collector・親検証

- cloudが `collect_electronic_detail.py` に固定分類を追加し親REDをGREEN化。親reviewでlauncher名・event名のsubstring誤認と実際のroot拒否文（colonなし）の未採取を追加REDで検出し、署名境界の修正後に成功した（`signature-red.log` とcoderの `signature-green.log`）。既存の一般error保存禁止やenum／数値範囲・重複field拒否、canonical再sanitizeを維持する。
- 親はDisassemblerの実 `gate-repro*.log` をDocker内でメモリ上だけ投影し、`reason=xauthority` と `reason=create_context_worker_create status=1001` を採取できること、元の `/tmp/` pathを残さないことをassertした（親 `actual-log-projection.log`）。これは隔離ログの採取試験で、実機の原因確定ではない。
- 親独立DockerのPython全体は **246件・2skip・20.929秒PASS**（`atok-gui-launch-report-parent-20261025-01/python-final.log`）。network none／UID1000／repo RO／synthetic passwd RO／外部IIIMF source RO／専用build RW／private tmpfsを維持し、既存native bridge buildとstyle query contractも成功した。`git diff --check` も成功。
- 生journalの保存・実環境の認証情報や環境変数の採取・GUI自動起動・ストア操作・常駐プロセス再起動・ホスト導入は追加していない。次の実機採取はcollectorの更新だけで実行でき、稼働addon／workerを再ビルドする必要はない。変更は未commit／未pushで、利用者へ採取用変更を渡す承認を求める。根因の修正はまだ行っていない。

### 2026-10-25 GUI起動診断の採取変更・コミット承認

- 利用者が「OKコミットして」と承認。起点 `f0cda5b` からのcollector拡張・親RED・採取手順・調査結果をまとめてcommitする。検証済みのcollectorコードは変更しない。
- 既存 `D AGENTS.md` と `docs/.gui-trial.md.swp`、管理外の製品資産・調査実行物は含めない。push・ホスト導入・実機操作は行わず、追加採取による原因の確定を待つ。

### 2026-10-26 追加レポート確認とcommit／pushの継続承認

- `origin/report/abbreviation-prediction` の `ed47b0e` をfetchして確認。新レポート `20261025T151802Z-7a4ec81e` は採取時checkout HEAD `0937557`、journalctl終了0、76行。設定queryとgui_openは確認できるが、当該branchのcollectorにgui_launch分類はまだ含まれない。採取拡張 `1e53c2f` をこちらが未pushだったため、原因判別の追加情報は未取得として扱う。レポートbranchのmergeはしていない。
- 利用者が、private branchでテスト環境との接続はgitのみのため、今後は常にcommit・pushするよう明示承認した。`feature/abbreviation-prediction` の検証済みエージェント変更を `origin` 同名branchへ通常pushする運用をHANDOFFに記録する。今回の採取拡張と運用記録もpush対象。force-push・既存変更破棄・ホスト導入・実機操作は行わない。

### 2026-10-26 新collectorで実機のロック関連拒否を確認

- 利用者の依頼でreport branchをfetch。remote側の履歴が更新され、`origin/report/abbreviation-prediction` は `10b87b2`、親に `be32c5f`／`b8a1b8e`／`86cd543` と採取拡張 `1e53c2f` がある。こちらでremote履歴の書換えは行っていない。最新2report `20261025T151934Z-f35a78b3`（77行）と `20261025T152340Z-6b99e723`（146行）をgit showで確認した。checkout HEADと実行binary版は区別し、mergeはしない。
- 最新146行には `ATOK detail component=gui_launch event=refused reason=lock tool=unknown` が2件。設定readback queryは成功し、設定のgui_openも観測された。今回初めてlauncherのロック関連拒否を実機レポートで確認できた。ただしreportの採取窓は重複するため、別reportの件数を足して独立試行回数とは扱わない。
- 現collectorは `another ATOK settings GUI...`／`cannot open settings lock...`／private owner・mode不正／hardlink拒否をすべてreason=lockへまとめるため、競合やファイル状態のどれかは未特定。「古いロックファイルが原因」「実際にGUIが生存中」とはまだ断定せず、ロック削除・chmod・ユーザーデータ初期化は行わない。特にlauncherはflockのOSError全般でactiveという文を出すため、その文を分類してもlive holderの直接証明にはならない。
- 親REDで固定reasonを `lock_active`／`lock_open`／`lock_permissions`／`lock_hardlink` に細分化し、未知lockと過去canonicalreason=lockも保持するテストを追加。DockerでREDを確認（管理外 `atok-gui-lock-report-parent-20261026-01/red.log`）し、local-coder0へこの限定collector実装だけを依頼した。生のholder identityやpathは保持せず、launcher／worker／製品バイナリと安全検査は変更しない。これは原因判別の精密化であって修正完了ではない。
- localの限定実装後、親reviewで編集範囲がcollectorのenum／組合せ検査／prefix分類だけであることを確認。親独立DockerのPython全体は **247件・2skip・20.655秒PASS**（同親証跡 `python-final.log`）。既存launcher lock単体も別実行でPASS（`launcher-lock-tests.log`）。network none／UID1000／repo RO／専用build RW／外部headersとsynthetic passwd ROを維持した。`git diff --check` も成功。
- 利用者の継続承認に従い、採取精密化・RED・手順・調査記録をcommitして `origin/feature/abbreviation-prediction` へ通常pushする。既存AGENTS削除・swap・管理外成果は対象外。実機の元journalから再採取すれば分類できるため、稼働binary更新・LEstore初期化・lock削除は不要。新しい分類結果を待ち、根因をまだ断定しない。

### 2026-10-26 最新実機レポートでlock_active分岐を確認

- 利用者の依頼でreport branchをfetchし、新HEAD `128bff2` を確認。remoteでreport履歴が更新されているが、こちらではforce-push／merge／既存作業の破棄は行わない。最新レポート `20261025T153609Z-58ea9113` は採取時checkout HEAD `1503d16`、journalctl終了0、sanitized210行。
- 新分類 `ATOK detail component=gui_launch event=refused reason=lock_active tool=unknown` を3件確認。設定queryは成功し、gui_openも記録されている。launcherがflock取得に失敗して「another ATOK settings GUI is already active」と報告する分岐を、権限／lock open／hardlink拒否と区別できた。実際の保持PIDやtoolは採取していないので、個々の拒否を設定／辞書のどちらかへ推測で帰属させない。
- 次に必要なのは保持プロセスの確認。見えない既存GUIやlauncherの残存は候補だが、launcherがflockのOSError全般を同じ分岐で扱う制限も残るため、live holderを証明済みとはしない。最初のGUIが見えない原因も未特定。ロックファイル削除・権限変更・プロセス強制終了・ストア再初期化は実施せず、この段階の確認結果を文書としてcommit／通常pushする。

### 2026-10-26 実機でロック保持プロセスとPropertyAuxのX窓を確認

- 利用者が手動 `lslocks` でPID31950 python3を確認。続く手動psでlauncherは `atokx3-tool.py --socket …/aux.sock --owner-pid 31336`、親PID26331、子PID31954 PropertyAuxと報告した。pathは記録上省略し、認証情報や環境変数の値は採取しない。
- 利用者出力: fcitx5 PID31336はSTAT Sl／WCHAN ep_poll、python3 PID31950はS／hrtimer_nanosleep、PropertyAux PID31954はSl／poll_schedule_timeout.constprop.0。launcherと製品GUIが実際に生存しlockを保持することを確認した。通常のpoll待ちをこの情報だけでデッドロックやhangと断定しない。
- X treeにはid0x1c0001e「ATOK プロパティ」200x200+0+0、id0x1c00003「PropertyAux」200x200+0+0、id0x1c00001「PropertyAux」10x10+10+10が存在。window objectの作成までは進んでいるが、MapState／描画完了／viewableは未知。前段の「プロセスが起動しない／X接続前拒否」だけでは、この最初のGUIが見えない状況を説明できない。後続起動のlock_activeは、生存中のこの系統と整合する二次症状として扱う。
- Disassemblerへ新contextで、純正GUIの既定窓作成からmain map/showまでの初期化・bridge／AUX通信を限定調査するよう依頼した。成果は管理外 `atok-propertyaux-invisible-analysis-20261026-01/`。実機プロセス・store・lockは変更せず、追加観測を必要最小で判断する。今回の記録変更も継続承認に従いcommit／通常pushする。

### 2026-10-26 未mapの実機確認と純正GUI初期通信の限定解析

- 利用者が `xwininfo -id 0x1c0001e` で `Map State: IsUnMapped` を確認。実際にこのmain窓が画面外／背面へ表示されている説明は成立しない。ただし単一時点の観測なので、未mapのままか、一度map後にunmapされたかまでは断定しない。
- Disassemblerの新静的根拠では、純正 `CAtutDlg::OnAAPGetWinInfo` がpending bitをクリアし、各タブ初期化後にShowWindowを行う。特定応答エラー0x1dではshowをskipする経路もある。通常の初期往復はCREATE→START／登録→negotiate→各一覧・設定取得→GetWinInfo。成果は管理外 `atok-propertyaux-invisible-analysis-20261026-01/`。
- Dockerのaccept即close endpointでbridge create_context失敗後、純正GUIが既定窓未mapのまま36秒以上生存し、launcher lock保持と後続PropertyAux／DicUTの拒否を再現した。CREATE成功後にnegotiate応答を保持した別試験は約10秒後に製品が終了しlockを解放した。正常fullFcitx経路は以前の証跡で720x534／IsViewableを確認済み。隔離・製品RO・private fresh store方針を維持し、実機は変更していない。
- **訂正**: 以前の起動解析にあった「stand-in通信不全でもtop-levelがmapされた」は、X treeのwindow object存在を表示成功と取り違えた記録だった。今回per-window MapStateで未mapと確認し、正しくは「window objectが生成されるだけ」と訂正する。通信失敗の再現を、実機でもCREATE失敗が確定した証拠として一般化しない。実機の初期通信結果は未採取で、後段の別エラー経路もすべて排除したわけではない。
- 次は利用者側でworker argvのGUI／辞書role起動フラグと親子関係を確認する。まだ原因修正は行わず、lock削除・kill・権限変更・store初期化は求めない。この調査結果と訂正を継続承認に従いcommit／通常pushする。

### 2026-10-26 実機でworkerのroleフラグとGUI接続生存を確認

- 利用者手動psにより、workerPID31771はfcitx5PID31336の子で、`--native-store`／`--native-gui`／`--native-dicut` が全てあると確認。製品・store・socketのpath全文はここでは再掲しない。単純なGUI role起動フラグ欠落を除外した。
- 利用者手動ssにより、PropertyAuxPID31954 fd10（socket inode378554）とfcitx5PID31336 fd35（inode378555、aux.sock名）が相互のpeerとしてESTAB、RecvQ／SendQは両側0。fcitx5fd29にはaux.sockのlistenerもある。PropertyAuxfd8／fd9は別socketpair。fd2も共通socketでlauncher／worker／Fcitx等と共用している。本文・認証情報・ユーザーデータは採取していない。
- この証拠により、最初のGUIが「初期接続失敗で既に切断済み」のままという説明は一致しない。ソース上の失敗時close動作と、実機でロードされたbridge世代も含め再評価する。Disassemblerの前報告にあったCREATE失敗の断定を採用せず、管理外FOLLOWUPへ訂正するよう依頼した。親が指摘したpreflight probe→child接続の競合も別のコード上候補に留め、今回の生存接続を無視して主因扱いしない。
- socket ESTABとqueue0だけではCREATE成功、イベントdispatch成功、GetWinInfo完了やGUI表示成功を意味しない。最初のGUI起動が直近10分の採取窓より古ければ、初回PAUX_BRIDGE APIが漏れる可能性があるため、次は既存collectorで採取範囲をtodayへ広げる。新コード・デバッグbinary導入・プロセス終了・store操作は不要。この追加観測をcommit／通常pushする。

### 2026-10-26 全日採取レポートの確認

- 利用者の依頼でreport branchをfetchしHEAD `41526e2` を確認。最新 `20261025T164620Z-160e793b` はcheckout HEAD `128bff2`、journalctl終了0、sanitized496行。gui_launchの採取結果はlock_active7件のみで、bridge_apiやX接続エラーは含まれない。既報の採取窓と重複するため7件を新たな独立試行7回と解釈しない。
- todayへの期間拡大だけでは初回bridge APIは得られなかった。元journalにPAUX_BRIDGEが無いのか、存在するが未対応形状なのか、稼働bridge世代やstderr配送が違うのかは不明。接続生存／native起動フラグありという既存の実機証拠を優先し、CREATE失敗や通信切断へ結論を戻さない。
- Disassemblerへ新reportを共有した。次の最小確認として利用者側でPAUX_BRIDGE prefixの行数だけを数え、生ログ全体や環境変数、認証情報は提出しない方針。機能コードやcollectorを再変更する前に、この観測境界を確認する。記録をcommit／通常pushする。

### 2026-10-26 元journalの診断件数とロード先を確認

- 利用者手動確認で、user journalの当日・当該bootにあるPAUX_BRIDGE行は0件。collectorの許可形式から漏れただけという説明を裏付ける行も得られていない。出力先や稼働buildは未確定で、診断0件を初期API未実行の証明にはしない。
- PropertyAux PID31954のmapsにあるlibiiimcfは `/usr/lib/x86_64-linux-gnu/atokx3/gtk2/libiiimcf.so.3`、`(deleted)` なし。想定配置先と一致するが、同じpathの別buildまで除外したわけではない。既報のGUI↔Fcitx接続生存と併せてDisassemblerへ共有した。
- 追加の限定follow-up待ち。実機のプロセス終了・再起動、library差替え、store変更は依頼も実施もしていない。端末からの一時診断起動は候補として評価中で、実施済みとは記録しない。今回は観測記録のみをcommit／通常pushする。

### 2026-10-26 Follow-up受領と次の観測計画

- Disassembler成果は管理外 `atok-propertyaux-invisible-analysis-20261026-01/FOLLOWUP-probe-race.md` とprobe_race配下。通常70試行は接続成立、collision試行でも拒否を再現せず別ERRが残った。probe handoffを今回の原因とは扱わない。実機ESTABと矛盾するCREATE失敗の先行断定も撤回された。接続状態だけで具体的な後続APIの完了を証明しない。
- 親によるsource照合: follow-upの「ATOK_IPC_DIAG未設定だからbridge診断0件が期待どおり」という説明は誤り。`src/propertyaux/shim.c` の `api_diag()` は無条件fprintfで、追加 `api_trace()` の変数による制御とは異なる。稼働build同一性・stderr配送は引き続き未確定とする。
- 次の利用者操作として、本人確認したlauncherへ通常TERMを送り、launcherとchildの終了を確認後、一回限り `ATOK_IPC_DIAG=1` でinstalled launcherを端末から起動する案を提示する。handlerはchildへTERM後5秒待ち、未終了ならkillするので、完全な無変更観測ではなく既存GUIセッションを終了する操作である。Fcitx／workerの再起動、lock削除、store初期化は不要。read-only起動は保存を防ぐが元の保存権限・端末環境との差を含む補助試験とし、成功しても元の根因を確定しない。生ログ全体の提出は求めない。機能コード変更なし、文書のみcommit／通常push。

### 2026-10-26 端末診断でCREATE成功とconfig03の単独エラーを確認

- 利用者の直接script実行はPermission deniedとなり、改行後の引数も別commandとして実行された。chmodは求めず、Python経由の1行起動へ修正。`ATOK_IPC_DIAG=1` と `--read-only` でbridge診断が出るが画面は出ないとの報告。その後、文字列本文なしの要求・応答metadataを受領した。
- create_context status=0。id2のnegotiate `0xff200000` はreply ni7/ns2、done code0。id3〜9の初期取得も成功し、launch result0。これで少なくとも今回の端末起動をCREATE失敗／初期negotiate失敗として説明する余地はなくなった。元Fcitx起動と保存権限・端末環境が異なる点は残る。
- config03 `0x04200003` のid12はni5/ns32、token2、count31で、error code5／done code5、replyなし。wire定義上5はE_ENGINE。id10/11およびid13〜27の同commandはreply／done0で、後続token3〜17も取得している。id28/29のstyle05/06もreply／done0。提示範囲にGetWinInfo `0xff200006` はないが、提示が全文末尾かは未確認で、未送信と断定しない。
- 当該失敗と未表示との因果は未確定。新Disassemblerへtoken2/count31グループのconsumer、workerの読戻し補正・E_ENGINE分岐、show前初期化への影響を限定依頼した。成果予定は管理外 `atok-propertyaux-config-error-20261026-01/FINDINGS.md`。追加実機操作・推測修正はせず、今回の観測をcommit／通常pushする。

### 2026-10-26 省入力データ取得への特定と診断条件の訂正

- Disassemblerの静的照合により、最初のcount31（token2）は `g_AbbrevDataProfItem`、省入力データのユーザーデータとシステムデータ１〜３０に対応すると判明。E_ENGINE発生はworker aux_getの複数の検証・読戻し補正・readonly検査のいずれかで、具体分岐は未特定。既存dicset／readonly／bitmask／edict／abbrevの隔離C32回帰は成功と報告されたが、実機profileの成功を意味しない。
- id27もcount31だが同じsectionか未特定。同数であることだけから「同じ取得が後で成功したので恒久的な形不正ではない」とは結論しない。省入力読戻し補正が原因との確定や、過渡的な書込み試行との確定もしていない。
- **親の誤りを訂正**: 前節の「api_diagは無条件fprintfでATOK_IPC_DIAGに制御されない」は誤り。親が関数本体のみを見て `shim.c:23` のfprintfマクロを見落とした。同マクロはdiagnostics_enabled()で全fprintfを制御するため、基本APIも診断変数が必要。利用者へ訂正した。変数未設定時のjournal 0件は想定と矛盾しないが、稼働buildや配送先の証明ではない。
- pipe経路はworker error時に製品へ応答を書かない。これが純正pendingを残してmain showを止めるかは未確定で、純正consumerの失敗応答契約とGetWinInfo発火条件だけを次の限定解析へ依頼した。根拠のないerror frame実装や安全検査緩和はしない。追加実機操作は不要、文書のみcommit／通常pushする。

### 2026-10-26 config03応答欠落からmain show停止までの静的根拠

- 管理外 `atok-propertyaux-config-error-20261026-01/FOLLOWUP-error-gate.md` を受領。純正 `SendGetAllProperty` はtoken1〜16のpending bitを一括設定。各config03応答ハンドラは自bitを消し、全bit完了時にのみGetWinInfo token0x1cを送る。token2応答が欠けると他の取得や独立したstyle取得が進んでもこの条件を満たさない。shimがworker errorを製品pipeへ返さない挙動と合わせ、今回の取得エラー→未表示という機構を静的に説明できる。実機の失敗注入による動的証明とは区別する。
- LE側の通常config03はキーとtokenを相関させた成功shapeを返し、profile取得不能では空値を返すとの静的報告。これを理由にconnector検証失敗を空の成功frameで埋める修正は行わない。空設定が正規データとして保存される危険と、worker側の未特定不整合を隠す問題がある。まずE_ENGINEに至る具体分岐の特定が必要。
- **訂正**: 以前の「GetWinInfo token0x1dは特定エラーでshowをskip」は誤り。追加解析では既表示時の再表示variantであり、初回showのtoken0x1cと異なる。今回のconfig03応答欠落gateとは無関係。今回も機能コード・製品・実機環境は変更せず、追加実機操作は求めない。記録のみcommit／通常pushする。

### 2026-10-26 修正着手承認・worker拒否理由の固定分類RED

- 利用者が「OK。修正進められます?」と着手を承認。実機code5の具体分岐を裏付ける情報が不足しているため、推測でgrammar／owner検査を緩めず、まず拒否理由を固定分類で区別する診断を追加する。これは根因修正完了ではない。
- 親REDは `test_abbrev_readback_worker.c` のenginefailure診断（相関不正／host取得失敗／保存値grammar／unsafe profile）、`test_readonly_worker_scope.c` のcleanup時書込み拒否診断、`test_gui_launch_report.py` の固定reason投影・未知／重複／lookalike拒否。worker診断はipc_diag無効時も固定1行、path・設定値・キー・section・任意エラー本文なし。成功時は診断なしも検査する。実機と同じ31キー一括取得の合成回帰を補強した。
- Docker C32でabbrevテストはビルド成功後、診断が空のためassert134。readonly scopeもビルド成功後、診断が空のためassert134。Python対象9件中、新規診断投影の1件のみ失敗してRED。初回build tmpfsはnoexecにより実行126だったためexecを明示して再実行した。安全検査を変更した結果ではない。
- local-coder0へping→pongを確認し、このRED→GREENだけを委譲。外部製品・実機には接続しない。親は別途dicset parserのC32 ASan／UBSan／LSanを成功確認。Python全体の最初の実行は合成passwdとIIIMF/build環境を指定し忘れ、新規RED以外に既存試験の環境エラーを出したため、正式回帰成功としては扱わない。正しいコンテナ条件で再検証する。
- 合成passwd・外部IIIMF RO・container内exec build tmpfsを整えた親Python再実行は **248件、2skip、新規REDの1件のみ失敗、23.159秒**。既存試験の前回環境エラーは再現しなかった。実装後に再度GREEN確認する。
- 親が既存通常workerの隔離CLI受入も再確認。初回はproductを `/product` にだけmountし、既定資産参照先 `/opt/atokx3` が欠けたため、省入力sectionなしでharnessがKeyErrorとなった（管理外 `atok-aux-failure-parent-20261026-01/` に失敗時成果保持）。製品本体の正規参照先RO mountと既存server overlay ROを整えた別fresh-store実行は、省入力bulk31／ラベル付き保存／OFF／削除／3worker世代／Getのprofile不変／無関係設定保持をPASS。証跡は管理外 `atok-aux-failure-parent-native-baseline-20261026-02/`。旧workerのbaseline確認であり、新診断版の受入や実機原因の再現とは扱わない。
- 関連Fcitx側も親が独立Dockerで再ビルドし、viewer／LayerShell／KWin配置ON Debug **122/122、238.26秒PASS**。source RO、network none、合成passwd、UID1000、buildはcontainer内exec tmpfsで実施。ログは管理外 `atok-aux-failure-parent-20261026-01/fcitx-{config,build,tests}.log`。実デスクトップの設定GUI表示成功を意味しない。
- local-coder0はcontext上限（278875 > 262144）で停止。worker／collector／手順の部分変更は残っていたため破棄せず、新cloud-codersへ同じREDと実装残差分を引き継いだ。親レビューでabbrev_failure_reasonの宣言順などの未完箇所を指摘し、安全検査・返答内容を変えずに仕上げるscopeを維持した。
- 親独立DockerのPython全体は、部分collectorを含め **248件・2skip・21.604秒PASS**。未知分類・重複field・lookalike拒否とprivate field非保存を含む。worker側GREEN／C32 sanitizer／新通常workerのnative受入は仕上げ後に別途行い、Python成功だけをもって診断版完成とはしない。

### 2026-10-26 固定reason診断の完成・親独立GREEN

- cloudが中断差分を完成。診断変数の宣言順を直し、enginefailureに一致する `result==-2` のみで固定1行を出す。readonly終了検査の失敗を優先し、要求不正・認可拒否・成功は無音。共有profileを先に読むdicset補正で失敗した場合も、省入力sectionに限り `abbrev_profile`、他sectionは `dicset_reply` と区別する。読取り・返答・保存・権限・安全検査の挙動は不変。
- 親が中間sourceを検証した際のC32ログ `c32-tests.log` は最終unsafe profile分類の不一致で134となった。中断後の中間成果として保存し、完成版の失敗とは混同しない。親は他sectionの不正profileを省入力と誤分類しない追加REDも入れた。
- 完成sourceに対する親独立Docker: `test_readonly_fop.sh` の **C32 22本PASS**（`c32-green.log`）。`test_abbrev_readback_worker` と `test_readonly_worker_scope` は **C32 ASan／UBSan／LSan PASS**。31件一括取得、30枠目不正で部分replyなし、割当済みoverlayの解放、復旧後取得、成功時無音、readonly cleanup拒否9通りの固定分類を確認した。
- 親Python全体も完成後に **248件・2skip・22.332秒PASS**（`python-green.log`）。先行して関連Fcitx Debug 122/122も成功済み。新workerの通常build成功（`worker-build.log`）、SHA256 `459aa1e9c621464374712d5832f8676964edb041018b42295b77f65a1f5acdd3`。ログ・buildは管理外 `atok-aux-failure-parent-20261026-01/`。
- 新workerで既存CLI受入を別fresh storeへ再実行し、省入力bulk31／ラベル付き保存／OFF／明示削除／3worker世代／Get前後profile bytes不変／無関係設定保持をPASS。network none、製品とruntime overlay RO、UID1000・合成passwd・private socketの既存方針を維持。証跡は管理外 `atok-aux-failure-parent-native-green-20261026-01/`、正常経路のworkerログにaux_failureなし。実機GUI成功や実機code5の根因解消とは扱わない。
- 継続承認に従い診断・RED・手順・記録をcommit／通常pushする。実機ではこのworkerへの再ビルド・導入とFcitx再起動が必要で、collectorだけ更新しても新reasonは出ない。LEstoreの再作成・辞書消去・権限変更は不要。利用者が設定を1回開いた後、既存since採取で固定reasonを確認してから最小根因修正へ進む。

### 2026-10-26 診断版push後の最新実機reportをfetch

- report branch HEAD `f7508bc`、最新 `20261026T071847Z-6faed1d5` を確認。採取checkoutは `4324e4e`、journal終了0、sanitized136行。remoteでは履歴更新がありfetchはforced update表示だったが、親はmerge／force-push／既存変更破棄をしていない。
- report側sourceには新workerのaux_failure出力とcollector allowlistが含まれることを確認した。一方、当該diagnosticsにはaux_failureが0件、settings gui_openが1件、gui_launch分類も0件。GUI表示成功や実行中workerのrevisionは証明しない。新workerのビルド・導入・Fcitx再起動の実施状況と、今回の画面表示有無を利用者へ確認し、0件から過去のcode5が解消したとは推測しない。今回も実機変更はせず、観測記録のみcommit／通常pushする。

- 続くfetchでreport HEAD `3eccb8a`、`20261026T072124Z-db6b3a05`（checkout `d65d6aa`、149行、journal終了0）を確認。aux_failureは引き続き0件。gui_openの1行は前レポートと同じgeneration3/epoch2で、追加末尾はanchor/lifecycleのみ。採取の追加は確認できるが、新たな設定起動試行やworker更新をこの差分から証明できない。更新後の設定起動操作の有無と再ビルド・導入・再起動の実施状況を確認する。表示成功／根因解消は主張しない。

### 2026-10-26 OS再起動後の入力復帰とGUIロック拒否

- 利用者は再ビルド・再導入を実施済みで、初回はreport branchの古いcollectorで採り、rebaseして再採取したと説明した。その後、日本語入力が未確定英字のみで設定／辞書メニューも消えたとの報告があり、親は追加の再導入・ストア変更を止めて状態確認を提案した。続いて利用者自身のOS再起動で日本語入力が復帰したと報告。中間状態のプロセス証拠は得ておらず、新診断sourceが原因とも、特定の設定問題とも断定しない。
- 依頼に従いreportをfetchしHEAD `bab2519`、`20261026T072925Z-cedcaff0`（checkout `3eccb8a`、journal終了0、63行）を確認。settings query成功、gui_open1件、gui_launch lock_active1件、aux_failure0件。query成功は製品GUI初期化成功ではなく、lock拒否は最初のGUIが見えない根因ではない。
- 新workerの診断不在を解消済みと扱わず、build bundleが生成する `build/worker/atok-worker` と既知の導入先workerのhash一致を次の最小確認とする。pathはビルドscriptと過去の実機psから既知であり、辞書・設定内容は読まない。異なるhashなら不一致、同一でもsourceとの一致・GUI成功まで証明したとはしない。実機lock削除・store初期化・追加再起動は求めない。記録のみcommit／通常pushする。
- 続いて利用者が「デプロイするのb9f2384であってますよね?」と質問。今回の新worker固定reason診断は `7907172`、`b9f2384` は旧collectorのlock分類だけであると親が明示した。deploy対象commitの説明不足を謝罪し、hash確認より先に対象revisionを揃える方針へ変更。b9導入なら診断不在と整合するが、質問だけで実際の稼働revisionを確定しない。

### 2026-10-26 実機でabbrev_value分類を取得

- 利用者から再取得依頼。report branchをfetchしHEAD `35cbd01`、`20261026T073603Z-1e5c03df`（checkout `618cd97`、journal終了0、69行）を確認。`ATOK detail component=aux_failure event=failed reason=abbrev_value` を1件取得した。settings gui_open1件、gui_launch lock_active1件も含む。これで新診断の実発行とcollector採取を確認できた。
- abbrev_valueは、abbrev_get_replyで応答照合とprofile読取りを通過後の保存値解釈／返却値生成を指す。実際の不正形式や割当失敗までこの分類だけで断定しない。純正producerが許容する保存形式と現在の厳密4field parserとの不一致を、新Disassemblerへ管理外 `atok-abbrev-value-grammar-20261026-01/FINDINGS.md` の限定調査として委譲した。実機の設定値・辞書内容は読まず、grammarの推測緩和や空の成功応答は行わない。
- 利用者は、この版では `fcitx5-remote -e` と再ログインでworkerが再起動せずOS再起動が必要とも報告。別の終了／再起動症状として記録し、PIDや親子・開始時刻を採っていないため機構は未特定。通常入力の復帰と新診断取得が済んだ段階で、更なるOS再起動を求めない。今回の実機分類をcommit／通常pushする。

### 2026-10-26 合法保存形式の照合と固定detailのRED

- Disassembler追加成果 `atok-abbrev-value-grammar-20261026-01/FINDINGS.md` を受領。製品factoryの5行、GUI codec7 Save、Ar Get formatterの静的根拠を区別して照合し、現行 `ON|OFF,1,basename,label` parserを変更すべきproducer実例は得られなかった。37fixtureのC32 probeも期待通り。末尾commaなし3fieldの未実測可能性は残るが、これだけで実機値を合法としたり、形式を緩和したりしない。
- 実機でどの拒否枝が走るかが未確定なため、親が次段の合成REDを追加した。parserは既存0/1/-1契約・判定を維持しつつ、拒否分類enumを返却structへ付ける。workerは既存reason=abbrev_valueに固定detail（fieldcount／flag／type／basename_empty／control／materialize／internal）だけを添える。raw値、キー、slot番号、パスを含めず、別reasonに変わった場合はdetailを残さない。成功・missing・明示空で診断状態が残らないことも検査する。
- Docker RED: parserはenum／field未実装でcompile失敗、workerはビルド後にdetail欠落で134、Python対象10件中追加detailの1件fail。既存粗分類を失わず、未知・重複detailや他reasonとの不正組合せを拒否するテスト。localへping→pong後、parser2fileだけを委譲し、cloudへworker／collector／手順だけを並列委譲した。実機の新操作や保存値の採取は行わない。これは詳細診断追加であり根因修正ではない。
- 同じREDに、区切り数エラーだけは固定整数 `fields=1/2/3/5` を添える契約を追加した。5は5以上に飽和し、3fieldと余分commaを次回の一度の観測で区別できる。文字数・値・slot番号は含めない。他のdetailではfieldsを出さず、未知数値・重複・不正組合せをcollectorが拒否する。成功／空／missing後の分類・件数のresetも検査する。

### 2026-10-26 詳細診断の完成・親独立検証

- localはparser header／実装だけを変更し、既存return 0/1/-1と4field grammarを維持してfailure enum／飽和field_countを追加。cloudはworker／collector／手順だけを変更した。workerはreason=abbrev_valueのときだけ固定detailを出し、fieldcount時だけ固定整数fieldsを添える。別reasonへの上書きや次の要求へ状態を持ち越さない。collectorは旧粗分類を受理しつつ、新fieldの未知値・重複・不正組合せを拒否する。親が両差分をレビューした。
- 親独立Dockerの最終Python **249件・2skip・22.955秒PASS**、readonly runner **C32 22本PASS**。parser、abbrev worker、readonly worker scopeのC32 ASan／UBSan／LSanが成功。parserのC64回帰も成功。新headerを使うFcitx addonの再ビルドとparser CTestも成功。詳細版で新たにFcitx全122件を実行したわけではなく、前版の122件成功と区別する。
- 新通常workerをbuildし、既存受入を新fresh storeで再実行。bulk31／ラベル付き保存／OFF／明示削除／3worker世代／Get前後profile bytes不変／無関係設定保持をPASS。network none、製品とruntime overlay RO、UID1000・合成passwd・private socketを維持。build／testログは管理外 `atok-abbrev-value-detail-parent-20261026-01/`、実LE受入は `atok-abbrev-value-detail-parent-native-green-20261026-01/`。実GUI表示成功や実機の不正形式の特定はまだ主張しない。
- 継続承認に従い詳細診断・親RED・手順と記録をcommit／通常pushする。新workerへの再ビルド・導入とプロセス切替が必要で、7907172は粗分類までのため今回のdetailを出せない。対象deploy commitを利用者へ明示する。ストア初期化・権限変更・空成功fallbackは不要であり、未解決のworker終了症状に対してOS再起動を常設の解決手順として押し付けない。

### 2026-10-26 実機3field拒否と表示名省略互換のRED

- reportをfetchし `e3c0b94`／`20261026T083203Z-427626e4` を読取り確認（mergeなし）。採取checkout10947b9、443行に `aux_failure event=failed reason=abbrev_value detail=fieldcount fields=3` を取得した。これで3項目の保存値が拒否されたことは分かるが、未採取のON/OFF・種別・basenameまで合法とは断定しない。
- 有効な `ON|OFF,1,nonempty_basename` だけを表示名省略として受理する親REDを追加。3項目でもflag／type／空basename／controlを検査し、2項目以下・5項目以上は拒否する。workerの混合3/4field bulk31、OFF返却末尾comma正規化、保存元profile bytes／user枠／無関係設定不変と成功時診断なしを検査する。Docker C32は両testともcompile成功後assert134でRED。local-coder0へping→pong後、parserと最小関連文書のみ実装委譲した。
- Disassemblerへ前解析で残っていたNULL-labelによる3field保存条件と、既存Getの末尾comma形式との互換を限定再確認依頼。管理外 `atok-abbrev-three-field-compat-20261026-01/` に成果を置く。純正GTK2 fresh-store回帰driverも準備し、製品RO・private storeだけへの合成3field注入に限定して旧worker RED／新worker GREENを確認する。実ホームのstore修正や初期化は行わない。
- 旧worker10947b9の純正GTK2回帰 `genuine-red-10947b9-01` は、private fresh storeの既定5枠だけを3fieldへ短縮した後、`aux_failure reason=abbrev_value detail=fieldcount fields=3` を発生し、画面表示待ちtimeoutでRED。fixture注入5件はsummaryで確認できた。新workerでの対照確認は実装到着後に行う。
- 親Python初回は合成passwdとIIIMF mountを付け忘れ、UID名不在とbuild依存不足による3failure／2errorだった。実装回帰と扱わず、既存runnerのmount／環境を復元した別ログ `parent-python-green-02.log` で **249件・2skip・21.793秒PASS** を確認。初回ログも上書きせず残す。
- localの最小実装は3fieldのbasename終端を値末尾にし、表示名検査は4field時だけ行う変更。その他の判定・return・role／slot制限・保存処理は不変。親独立C32 runner22本、parser／abbrev worker／readonly scopeのC32 ASan・UBSan・LSan、parser C64がPASS。新通常workerを別build-dirへ作成し、実LE fresh-storeのbulk31／ラベル付き保存／OFF／削除／3世代restart／Get前後profile bytes不変／無関係設定保持もPASS。
- 純正GTK2の同一fixture対照 `genuine-green-compat-01` が成功。private fresh storeのfactory5枠からlabelだけ省略し、旧workerではfields=3でGUI表示待ち失敗、新workerでは **real_gui=true、window_map_state=IsViewable、get_only_store_unchanged=true** を確認した。純正720x534窓のxwininfoもIsViewable。network none／製品ROをsummaryで確認した。これは隔離Xvfb上の設定画面Get＋Cancelの試験であり、利用者の実Wayland／XWaylandでの表示成功や、未採取の実機3fieldのflag/type/nameまで保証しない。
- 親のFcitx addon再buildとparser CTestもPASS（管理外 `parent-fcitx-*.log`）。最終commitは限定静的確認と文言レビューの完了後に行う。worker終了・再ログイン時の切替問題は今回未修正の別件として残す。
- Disassembler最終成果を受領。system枠のname非空かつlabel slotがNULLならcodec7連結がlabel手前で打切られて3fieldを生成でき、空文字列labelなら末尾commaは残る。保存はverbatim。Get末尾commaは純正Ar formatterと同一で、consumerの末尾delimiter token化とbasenameだけのregistry照合に整合する。新たに失う情報はなく、profile無書換の読取互換として矛盾しない。実機の3fieldの生成元・内容の合法性は依然未知で、修正後にflag/type等の別拒否が残る可能性を明記する。成果 `atok-abbrev-three-field-compat-20261026-01/FINDINGS.md`。実機表示成功は利用者の手動確認待ち。
- 最終文言レビューも完了。継続承認に従いparser最小修正・親RED・関連文書・証跡を選択してcommit／通常pushする。旧10947b9は診断版のみなので、新deploy commitを明示してworker再ビルド・導入とプロセス切替後の設定1回表示を依頼する。ストア初期化・lock削除は不要。既存AGENTS削除・swap・管理外資産／実行証跡はcommit対象外。

### 2026-10-26 3field互換版案内後の実機復旧報告

- 修正版 `b3d09f8` をcommit／pushし、worker再ビルド・導入・実行プロセス切替後の設定表示確認を案内した。その後、利用者から「設定画面出ました。省入力候補の保持、再表示も問題ないです」と報告を受けた。設定画面表示と省入力候補の保持・再表示は、利用者による実機手動確認済み。
- この報告に伴うbinary hash・入力経路・新journalの採取は行っていない。辞書ツール単独表示、候補クリック確定、他アプリ／別入力経路など、報告のない操作の成功は主張しない。workerの終了・再ログインでの切替問題は今回の復旧報告と分け、未解決として維持する。追加のストア初期化や設定変更は依頼しない。

### 2026-10-26 訂正: 入力中の省入力候補表示は未解決

- 利用者から「それはそうと入力中の省入力候補が出ないんですよ」と追加報告を受領。直前の保持・再表示成功は、入力途中の自動候補表示成功の根拠ではない。設定画面と保存データの復旧、および変換前の候補表示を明確に分け、後者を未解決として調査再開する。
- source読取りではelectronic detail collectorにprediction専用診断がなく、既存のGUI復旧ログだけではLE未生成・adapterの形状拒否・FE query抑止・UI非表示のどこかを判別できない。単一type0のみの初期対応であること、fresh storeの短い入力で候補未生成の実測があることは既存検証範囲として維持し、今回の実機症状の原因とは断定しない。入力先アプリと推測設定・既知の候補生成条件を確認し、必要なら内容を保存しない固定診断のREDへ進む。実ホームの辞書／学習履歴を消す検証は行わない。

### 2026-10-26 駅名省入力ON＋「なごや」の限定確認

- 利用者は純正ATOKが動く比較実機を持たず、陽性読みを特定できないと説明し、駅名省入力データONで「なごや」なら「名古屋」が出るのではと提案。親は必ず出るとは断定せず、Disassemblerへfresh実LEでの候補生成／adapter取得の限定切分けを委譲した。
- 成果 `atok-station-prediction-trigger-20261026-01/FINDINGS.md`。native GUI roleの既存codec7 saveで駅名省入力データをONにし、GetのON正準応答とworker再起動後保持、変更が該当slotだけであることを確認。既定の省入力候補追加／推測表示は有効。合成 `nagoya` の全prefixでは生LEのSetData／Showが0件で、query23は成功するがvisible0。実worker artifactでも同様だった。履歴を伴う別の既知対照では7unit後にtype0 SetData／Show→query23 visible1→選択のLE正規COMMIT一致が成功し、観測経路の陽性を確認した。
- この試験条件の「なごや」はLEが候補を通知しておらず、FE表示障害を判定する陽性入力として使えるとは確認できない。駅名省入力データ.darの寄与も観測範囲では未証明。通常変換の駅名辞書.dicは別で本試験OFF、履歴はfresh、キーは合成、設定は純正ダイアログでなく既存codec saveを使用。純正実機の同条件の挙動や利用者環境のFE正常性を保証しない。追加trigger・type1対応・任意AUX拡張を導入する根拠とはしない。
- network none、製品／runtime RO、fresh tmpfs store、UID1000とpasswd／peer検査を維持。実ホーム・実ユーザー辞書・実GUIには接続せず、probe／生profile／ログは管理外に保持。今回は文書のみcommit／pushし、利用者へ再ビルドや実機ストア初期化を求めない。

### 2026-10-27 「いつもお」で学習不要の予測陽性例を確認

- 利用者がATOK Ver20（2007）の機能一覧の「いつもお」→「いつもお世話になっております」を提示。DisassemblerへLinux X3のfresh実LEで未学習／学習後を分けた限定試験を委譲した。成果 `atok-itsumoo-prediction-20261027-01/FINDINGS.md`。
- 既定データ・未学習・Spaceなしの `itsumoo` でpreeditが「いつもお」となり、生LEはtype0 SetData（ni15/ns3）／Showを通知。query23もvisible1で「いつもお世話になります。」を返した。現worker artifactで選択→候補全文と一致する正規COMMIT、二重選択拒否も確認。factory挙動は4runで再現。従来の複雑な学習対照なしで試せる陽性例が得られたが、実GUIの表示成功とはしない。
- Ver20の期待文言とは不一致。全文読みの通常変換と正式確定を6回行っても、新プロセスでの「いつもお」の候補は「いつもお世話になります。」のまま。学習セッション内の短い候補・早い発火も観測されたが永続履歴との差は未特定。世代・辞書版・長期学習状態まで一般化しない。
- 推測表示等は既定有効、駅名省入力データはOFFのまま。network none／製品とruntime RO／fresh tmpfs store／UID1000・passwd・peer検査を維持し、実ホーム・実ユーザー辞書は未使用。調査ログとprofileは管理外。進行中のlocal隔離GUI再現には、この決定論的な短い入力を使うよう連絡した。今回は文書だけをcommit／pushし、再ビルド不要。

### 2026-10-27 校正支援「指摘する（強）」の応答調査

- 利用者依頼の2例をDisassemblerが隔離した実LEで確認。設定の正確な保存値は `[入力・変換] 校正支援=する(強)`。純正schema／ラベルを照合し、既存GUI-roleのcodec Get／Save／finishで保存、Get応答・profile該当1行だけの差分・再起動後保持を確認。安全検査やallowlistは変更していない。製品既定値は `する`。
- 正しいかなpreeditからSpaceちょうど1回で、「おめにかかっていただく」には「お会いいただく」、「せんせいにはいどくいただく」には「先生にお読みいただく」の訂正候補が返る。type0 SetData（ni15/ns3、s0=確定:、s1=NULL、s2=訂正全文）とShowが出て、現workerのquery23もvisible1で同文を取得。通常の番号付き候補一覧ページ通知はなくtotal0。preeditには「《謙譲語と尊敬語の混同》」等の指摘注釈が連結されSNAPSHOTに到達する。
- 同時にtype4 SetData（ni15/ns2、解説表示ラベル）／Showと8f100002が発行されるが、現adapterは解説系を表示へ渡していない。現prediction cacheはs1ラベルを区別せず、訂正も省入力と同じ112 textへ投影する。この事実を校正支援完全対応の根拠にはせず、訂正候補の選択意味と長文解説の取得元は別途未確認とする。
- 対照は `しない` で校正由来通知・注釈・query23候補が消失。既定 `する` と `する(強)` はこの2例では同じ結果で、強固有の効果は未確定。CLI合成キーと実LE／workerまでの検証であり、Fcitx実GUI・Wayland／XWaylandの窓表示は未確認。
- 成果は管理外 `atok-proofreading-response-20261027-01/FINDINGS.md` と上書きしない別名ログ群。network none／製品とruntime RO／fresh tmpfs store／UID1000・passwd・peer検査を維持。実ホーム・ユーザー辞書へ接続せず、production実装変更なし。今回は調査記録のみcommit／pushし、再ビルドは不要。

### 2026-10-27 解説表示の残件化とGUI候補調査の担当切替

- 利用者は校正支援の解説文表示をいったん残件とし、進行中のlocal-coder0のパス調査を要約してDisassemblerへ引き継ぐよう指示。`docs/backlog.md` にPROOFREAD-001として記録し、今回の候補表示経路調査に解説表示の実装を追加しない。
- local-coder0へ調査・実行・編集の継続停止と、安全な所有processの終了、既存証跡を保持した短い引継ぎ要約を依頼した。管理外 `atok-prediction-genuine-gui-20261026-01/HANDOFF.md` に到達点、実行環境／artifact、23／112と窓表示の事実、itsumoo試験の有無、unknown、再開手順を保存させ、受領後にDisassemblerへ引き継ぐ。既存実装の経由パス調査をDisassemblerへ委譲する最新AGENTS方針にも従う。
- Disassembler新taskへ、確定済みのfactory itsumoo陽性、GUI表示は未検証、local担当範囲と既存ハーネスの概要を先に引き継いだ。local詳細要約は受領後追送する。並行作業は既存確定証跡とパス読取りに限定し、localの停止確認前には同じGUI実行物を再実行しない。新成果を別dir `atok-prediction-gui-path-disassembler-20261027-01/` に置き、production編集せず停止箇所と最小RED案を返すよう依頼した。

### 2026-10-27 表示経路修正と次の解説取得調査の承認

- 利用者が、表示経路の不具合が分かったら修正実装してcommitするよう明示承認。既存の通常push承認と合わせ、原因とREDが確定した範囲をcoderへ委譲し、独立検証後にcommit／pushする。Disassemblerにはproduction編集せず原因・根拠・最小RED案を返すよう通知した。原因未知のまま安全条件を緩める対応はしない。
- Disassemblerが空いたら、校正支援の解説文取得経路を別の新taskで調べる指示も受領。現表示経路調査と混ぜず、Disassemblerの同時実行1つを維持する。表示側は利用者提案の既存候補補助ウィンドウ再利用を基本案とする。取得方法・訂正候補との関連付け・更新／消去契機・入力状態保持を先に調べ、既存ロジック再利用の可否はその証拠と分けて判断する。`PROOFREAD-001` を調査待ちへ更新した。
- local停止の詳細要約を受領し、新Disassemblerへ追送した。管理外 `atok-prediction-genuine-gui-20261026-01/HANDOFF.md` に再開手順とunknownあり。localの到達点はコード読取り／証跡復元、既存GUIハーネス差替え設計、readonly InputPanel observer source準備までで、GUI docker runは未実施。所有process／containerは残っていない。Disassemblerへ実行競合懸念の解消と、GUIのKEY到達・query23／112・候補窓Mapはいずれも未実測と明示した。artifactのstringsで機能入りを確認したことを、厳密なbuild revision一致とは扱わない。

### 2026-10-27 隔離GUI陽性と取得機会損失の再現条件を確認中

- Disassembler成果 `atok-prediction-gui-path-disassembler-20261027-01/FINDINGS.md` を受領。既存artifact worker／addonと実GTK2 XIM・classicui・Xvfbで `itsumoo` のquery23／112 visible1、InputPanel候補1件、候補窓IsViewable、3.5秒保持中の再queryなし、クリックの正規COMMITとentry更新・二重クリック拒否・Esc非表示まで確認。これは隔離XIMのGUI受入であり実native Waylandは未確認。
- 計装workerの2runではLE通知ありにもかかわらず最終KEY後のquery23がない陰性があり、Disassemblerはbusy gateによる取得機会損失と再試行欠如を指摘した。親は決定的REDを作る前にこの因果を実証する。初回unit harnessはKEYを2.3秒遅延しheartbeat queueを想定したが、実際はquery23がSTATEより先に到着したため、想定queueが作れていない。assert失敗を製品不具合のREDとは扱わない。
- 初回Dockerは `/tmp/opencode` 未作成でmkdtemp失敗。作成した別実行 `red-test-02.log` で上記のテスト前提不成立を確認。ログを上書きせず管理外 `atok-prediction-queue-parent-20261027-01/` に保持し、Disassemblerへ実際のqueued要求と最小test操作の限定再確認を依頼した。親は既存trace GUIの独立再演も開始。production実装は未変更。
- 表示経路task完了でDisassemblerが空いたため、ユーザー承認に従い新taskで校正解説文の取得・更新／消去契機を調査開始。成果先は別管理外 `atok-proofreading-explanation-route-20261027-01/`。表示実装はまだ追加しない。
- 親の独立trace GUI再演 `parent-trace-red-01` はrc0で、23が7本、最後の112 visible1を取得する陽性だった。計装workerだけで必ず陰性になるわけではなく、前runとのtiming差または別条件の確認が必要。unitの前提不成立と合わせてDisassemblerへ追送し、busy skipの実証と決定的な最小注入手順を求めた。修正を急いで原因を断定しない。親作成の一時workroot `parent-trace-red-01-998cb094`（約1.9GiB）は、外部成果dirとsummaryを保持したうえで正確な当該pathだけ削除して整理した。

### 2026-10-27 取得漏れの原因説明訂正と校正解説取得の限定結果

- Disassemblerの `QUEUED-RED.md` で、通常heartbeatはbusy中にSTATEをenqueueしないと確定。前GUI陰性でのSTATE占有は約125ms観測fork変更由来で、通常版の同条件の不具合根拠にはならない。当初の「定期STATE要求と競合して候補を失う」という説明を訂正する。KEY overlap自体も、最終KEY後に最新snapshotのqueryが出れば正常。古いA世代のqueryをB完了後に要求するテストや、serial clientでA DONEをBのwire観測まで待つdeadlockになるテストを採用しない。
- 親は前提不成立の未commit --queued-heartbeatテストとCMake登録について、自身の追加だけをpatchで撤回した。管理外の失敗ログ・buildは保持。通常HEADの不具合が存在するかを新しいDisassemblerへ限定再確認し、安全gateを緩める実装や根拠のない再試行を避ける。実機の主因は未確定のまま。
- 校正解説の取得調査 `atok-proofreading-explanation-route-20261027-01/FINDINGS.md` を受領。Space後にSTATEを16回／約4秒観察してもtype4の見出しと空欄だけで追加本文pushなし。長文解説は製品内に存在するが、純正の全文窓は0x87 ExplainView系で、consumer操作なしの今回試験ではwire未観測。8f100002は入力状態変更であり、本文やhandleと解釈しない。type4のShow／Hide等の契機と、省入力・訂正をs1ラベルで区別できる点は確認した。
- 解説の長文本文は未取得で、現段階のcache化だけでは表示機能を完成できない。既存補助窓の再利用方針は維持するが、本文取得と純正操作の確認が先。任意AUX操作を推測投入せず、見出しだけを本文として表示しない。production変更なし、管理外証跡をGitにコピーせず、文書のみcommit／pushする。

### 2026-10-27 通常版のlocal release待ちによる候補取得欠落をRED実証

- Disassemblerの最終成果 `atok-prediction-production-path-review-20261027-01/FINDINGS.md` を受領。最初の完了通知には結論・fileがなかったため、追加調査を広げず報告を仕上げるよう依頼して受領した。通常版でも最終press KEYのDone時にwire不可視のlocal release/passthrough workがqueueに残ると、busy guardがqueryを見送り、そのlocal workがdrainした後に再開機会がないことを特定。serialで次KEYを待つ旧案はdeadlock、途中KEY overlapだけは最終KEYで回復するため欠落証明にならないと確認した。
- 親は既存prediction engine試験に、同じevent loop callbackでpress A／release Aを注入する `--release-pending` を追加。MockはKEYへ通常応答し、最後の最新snapshotで候補表示・未選択・表示だけではcommitしない・一度の正規選択確定を期待する。Docker build成功後 **0.66秒で候補なしのassert失敗**を確認（`release-red-test.log`、CTest exit8）。人工heartbeat変更・古い世代の再query・無条件visible0 retryを要求しないREDである。
- 失焦／deactivate直後は保留queryを出さずpanelも作らない `--release-cancel` と、release系でqueryは1回だけという追加安全規格も作成。local-coder0へping→pong後、最新有効世代のquery機会をlocal drain後に一度だけ回復させる最小実装を委譲した。親tests／CMake期待は緩めず、既存snapshot／epoch／session／focus／revision・one-shot選択・heartbeat中広告不更新を維持する。実機の不表示主因と同一かは未確認であり、修正完了や実機復旧はまだ主張しない。
- Disassemblerが空いたため、校正解説の次段を別fresh taskへ委譲。純正consumerの「解説表示」操作から固定LEイベントと0x87本文応答だけを狭く調べる。成果先 `atok-proofreading-native-explain-action-20261027-01/`。見出しだけの通知を長文本文と誤認せず、純正操作の根拠なしにイベントを合成投入しない。

### 2026-10-27 校正解説のクリック経路と確定副作用

- `atok-proofreading-native-explain-action-20261027-01/FINDINGS.md` を受領。純正consumerのクリックからLEイベントへの静的形状を両端照合し、0x87 ExplainViewの本文応答形式も確認した。ただしfresh CLIで同形状の操作を照合しても、0x87本文は一度も返らず、訂正候補の正規COMMITとhide群が返った。
- この操作は受動取得でなく、preedit消去と履歴更新を伴う。profileは不変だが入力の副作用があるため、本文取得の新固定IPCや自動操作として流用しない。見出しだけのcacheを本文対応完了とも扱わない。解説を有効化する内部条件と、純正full-stackの実クリックとの対応が未確認。内部条件の追及は広範逆解析となるため停止した。
- 成果は管理外のみ、production実装変更なし。Docker network none／製品・runtime RO／fresh store／UID・peer検査を維持し、実ホームには接続しない。PROOFREAD-001へblockerを追記し、再開時は内部条件の限定解析または純正full-stack実操作の観測のどちらかを明示する。予測のlocal-release欠落修正は別taskのcoderが継続中。

### 2026-10-27 local-release修正到着と親独立検証開始

- local-coder0が最小実装を返した。AsyncClientのlocal work drain後idle境界に再評価hookを追加し、Engineは最新入力の候補取得を一度だけ再検査する。timer・visible0時のポーリング・busy guard全廃・worker／protocol変更はない。23／24／112の診断名も固定名へ修正。coder側のprediction 12件はPASS、全体回帰の一部はhelper配置先の安全検査で環境失敗と報告されたため、親は安全なprivate build pathで独立全体検証を行う。
- 親は新diffの安全性を独立Disassemblerレビューへ委譲し、Debug／ASan・UBSan・LSanの全CTestとPython／C32回帰を並列開始。buildはrootから祖先がgroup-writableな管理外outdirでなく、UID1000所有mode700のprivate tmpfs `/build` を使う。安全検査を緩めて回避しない。結果確認前は実機復旧や最終検証成功を主張しない。
- 親独立Pythonは **249件・2skip・40.058秒PASS**、C32 runnerも成功。private `/build` のDebug全CTestは **124/124・231.64秒PASS**（helper安全検査による失敗なし）。サニタイザーと独立レビューは継続中。
- 新addonの最初の隔離GUI実行 `parent-release-fix-green-01` は入力試験の前にaddonロード待ちでtimeout。新buildの既定prefix `/usr/local` と既存ハーネスの `/usr/lib/x86_64-linux-gnu` 配置前提が不一致で、addonとobserverともlibrary未発見だった。表示処理の回帰とは判定せず、既存と同じ `/usr`／multiarch libdirの別buildを開始し、原ログは保持した。親の当該一時workrootだけを削除して約1.9GiBを整理した。
- 親ASan／UBSan／LSanの全CTestも **124/124・249.40秒PASS**。`/usr`／multiarch設定の別buildは予測12件PASSで、新artifactを使う隔離GUI再実行 `parent-release-fix-green-02` を開始。最終安全レビューとGUI結果の確認後に修正版をcommit／pushする。
- `parent-release-fix-green-02` は新addon＋既存通常workerでGUI成功。itsumooの7KEY／7query、最終112 visible1、InputPanel実観測1候補「いつもお世話になります。」、候補窓 **IsViewable 180x58**、保持中再query0、クリックSELECT1／COMMIT1で本文一致・entry更新、二重クリックSELECT0／COMMIT0、Escape非表示、worker終了0を確認した。Xvfb＋GTK2 XIM／classicuiの隔離試験であり、利用者native Waylandの復旧は別途手動確認が必要。成果dirとsummaryを保持し、親所有の当該約1.9GiB一時workrootだけ整理した。
- 独立レビューは単発local-release修正のdrain境界・取消・二重query防止を支持した一方、旧queryのstale Doneが次pressの予約まで消すF1を指摘。親は同期pipeでQ1受信を観測して保留→B press／releaseを投入→Q1返信再開→B応答を行う `query-overlap` と取消版を追加した。現実装のまま **2/2 PASS**（0.98／0.75秒、`overlap-red-test.log`）。通常版ではquery総数2・後者B世代・panel表示と正規一度確定、取消版では総数1・panelなしをassertした。指摘どおりの追加欠落は再現されていないため、F1を不具合と断定せずレビュー担当へ因果再確認を依頼した。
- pressの予約条件について「前世代が未応答のときだけ」というcoderコメント／文書は不正確だった。実際は各press後の最新世代に対する一度限りの再評価予約なので、ロジック変更なしでこの文言だけをcoderへ修正依頼。追加testとレビューの最終整合確認後にcommitする。
- 追加2caseを含む予測関連は親Debug **14/14・11.53秒**、ASan／UBSan／LSan **14/14・11.58秒PASS**。先の全124件成功に対して追加された2caseを再検証したもので、「全126件を同一実行で成功」とは記録しない。productionのロジック追加変更はしていない。
- 独立review最終回答は **F1撤回・blockingなし**。QueryPrediction応答分岐冒頭の既存入力世代ガードで旧応答は即returnし、次pressの予約を消す後段clearには到達しない。親の追加2caseのGREENとも整合するため、推測による追加修正は不要。review成果の追記で訂正済み。予約bitの「未応答時だけ」という説明だけをpress毎の一度限り再評価に整える。
- 最終成果は、通常版でpress＋releaseが重なった最新入力のquery機会をidle drain境界で一度だけ回復する狭い修正。追加のtimer／visible0ポーリング・古い世代query・安全gate撤去・worker／LE／protocol変更はない。実機の不表示主因との一致は未確認で、利用者は新Fcitx addonを既存手順で再ビルド・導入・実行プロセス切替後、「いつもお」をSpaceなしで確認する。ストア初期化は不要。worker終了切替問題・校正解説取得は別件のまま。
- coderから最終コメント／文書修正を受領。実態の説明だけでproductionロジックは変えていない。親がdiff／whitespaceを最終確認し、承認どおり修正・親RED／追加回帰・手順／記録をcommit／通常pushする。既存AGENTS削除とswap、製品・管理外調査物は対象外。検証済みであるのは上記の隔離条件までで、利用者実デスクトップの候補復旧は未主張。

### 2026-10-27 予測候補表示とShift＋Enter確定の実機成功報告

- 修正版 `6bbd7f6` をcommit／pushし、新addonへの更新後に「いつもお」をSpaceなしで試すよう案内した。利用者から「いつもお→いつもお世話になります。 Shift + Enterで全文確定までいけました」と報告を受領。入力中の当該予測候補表示とShift＋Enterによる全文確定は利用者の実機手動確認済み。
- 新たなbinary hash／入力経路／journalは採取していない。Shift＋Enterは利用者が確認した既存キー経路の挙動であり、今回の修正で独自のキー割当を追加したわけではない。処理経路の意味と他のキー操作への一般化は未解析のまま。クリック、長時間保持、全アプリ／Wayland・XWaylandの両経路成功など、未報告の項目まで拡張しない。
- 今回の候補復旧を記録して文書のみcommit／pushする。worker終了／切替問題と校正支援の長文解説取得は別件として維持する。追加のストア初期化・学習データ消去は依頼しない。

### 2026-10-27 複数候補と純正選択キーの解析・実装承認

- 利用者が、Shift＋EnterはATOK基本操作だがFcitxとATOKのどちらが実処理しているか不明と説明し、複数候補と元のキー選択をDisassemblerで解析しながら、返却候補全部を表示する実装を依頼した。従来の単一type0/DataNum1制限からの拡張承認として記録する。
- 新Disassemblerへ、複数候補の実通知形状、index／cursor対応、元の選択・確定・取消キー、Shift＋Enterの現経路と純正の意味、固定index付き選択APIの安全契約を限定調査依頼した。成果は管理外 `atok-multi-prediction-selection-20261027-01/`。旧Down試験の「読み確定」を候補選択成功と混同せず、省入力と校正訂正の区別も維持する。
- 親は既存パス解析を担当せず、確定した契約からREDを作りcoderへ実装委譲する。candidate set／revision／session／epoch／index上限を照合し、選んだ候補全文とLE正規COMMITの一致・一度だけ選択を維持する。任意AUX/vkey開放、推測のキー横取り、Fcitxの直接文字列確定、旧schemaへの黙ったfallbackは行わない。製品・実ホームは保護し、Docker内のfresh storeで検証後commit／pushする。

### 2026-10-27 複数候補解析結果と合成RED

- Disassembler成果 `atok-multi-prediction-selection-20261027-01/FINDINGS.md` を受領。Shift+EnterはFcitxから修飾付きKEYとしてLEに渡り、LEが候補全文をCOMMITする。Enter／Downは読みを確定するため、推測の選択キーを追加しない。候補クリック相当のeventは内部cursor設定とその場の確定を組み合わせ、範囲外でも現在候補を確定する実測があるため、workerによる事前index境界検査が必須。
- fresh storeの多数試行では実LE通知はすべて1件。2件以上の配列形式は静的解析に基づき、実LEからの複数件通知は未検証。異なる打鍵ごとに別の単一候補へ置換される事象は確認したが、それを同時に存在する一覧の証拠とは扱わない。
- 親はadapterの合成2件SetData→Showを期待するREDを追加。Docker C32 `tests/unit/test_adapter.sh` で既存adapter試験成功後、該当assertでexit 134を確認。local-coder0のping/pongを確認して安全な一覧表示・固定index選択の実装を委譲した。production変更・実機GUI成功の主張はまだない。
- local担当の途中作業キャンセル後、cloud担当が既存差分を保持し実装を完成。途中レビューが検出したFEの1基ordinalとworkerの0基indexの不一致を修正し、候補選択の回帰を追加。最終の独立読み取りレビューではblockingなし。実LE複数通知は未観測であり、複数候補の検証は合成fixtureに限定する。
- 親Docker C32 adapterはPASS。readonly初回はpasswd未設定で失敗、補正後は実ホストの `host_prediction_select` 引数と変数の名前衝突を検出した。coder修正後、親独立readonly全体がPASS。独立Debug全CTest **128/128（240.70秒）**、ASan／UBSan／LSan全CTest **128/128（251.04秒）**。実LEの新workerおよび新addonによる隔離GUI、実機での複数件受入は未実施。workerとaddonはschema2へ同時更新が必要で、旧schemaへの黙ったfallbackはしない。

### 2026-10-27 純正Tab候補一覧への切替

- マニュアルの省入力候補窓を手掛かりに、チップとTabで開く一覧が異なる通知経路と判明。利用者が `f24d4d8` のチップ複数表示実装を取り消し、Tab／Shift+Tabの純正操作を隔離環境まで実装・検証するよう指示。履歴は保存したまま該当変更を逆適用し、Tab／ISO_Left_TabをATOKへの通常KEYとして追加した。独自候補移動・直接文字列確定は追加しない。
- 親のTabキーmap REDはDockerで失敗を確認後、修正済みaddonで独立Debug全CTest **127/127（241秒）**。Disassemblerの隔離GUI `atok-prediction-tab-gui-20261027-01/run-tab-01` ではXvfb／GTK2 XIM／classicuiと実LEで「いつもお」→チップ→Tabで4候補・cursor0→Tab×2→Shift+Tab→Space→Enterを観測。KEY形状と画面、選択候補全文とLE正規COMMIT／entryの一致、フォーカス維持・一覧閉鎖を確認した。実LEはfresh tmpfs store・製品RO・networkなし。native Wayland、XWayland実デスクトップやキーバインド競合は未確認。
- `46b3b72` 案内後、利用者から「行けた」「native Waylandについては特に問題もなさそう」と報告。今回のTab一覧操作について実機確認として記録する。XWaylandではフロート表示のためか推測候補が出ないとの報告もあり、利用者は制約として了承した。フロート表示との因果や他のXWaylandアプリでの再現は未確認で、原因を断定しない。

### 2026-10-28 校正解説viewerのWayland配置

- `investigation/atok-explain-placement-20261028-01/FINDINGS.md` の調査に基づき、explain paneの配置bus owner競合とanchor policy不参加を修正。通常detailの既存bus名・認証、矩形leaseの検証条件と複数可視window時の曖昧inactive方針は維持し、explainは専用service/path/ script DESTを使用する。explain可視化・hide・失敗時にanchorを同期する。
- Docker（`atok-x3-fcitx5:prediction-development-20261025`、network無効、UID 1000、repo read-only、build tmpfs）でaddon・detail viewerおよびbus／script／anchor policy 3テストをビルド、3/3 PASS。`check-fcitx5.sh`の全体実行は追加IIIMF header `iml/SunIM.h` がなくbuild target `test_prediction_adapter` で停止した。実KWin／実GUIでの解説追従は未確認。detail/explain同時表示の重なりとpanel複数時の追従は未解決・保証外。
### 2026-10-29 Kate終了後の全角英数：destroy後readback欠落と隔離切り分け

- **実機報告**: Kate native Waylandで入力後にKateを終了し、Konsoleで入力すると全角英数になる。ATOK設定画面を開いてOKで閉じるとひらがなに戻って復旧する。修正版を使った実機確認は未実施であり、実機との原因一致は未確定。
- 先行source調査（管理外 `investigation/atok-input-mode-kate-konsole-20261029-01/FINDINGS.md`）では、context破棄時にFEの `kanaMode_` を保存既定値へ戻す一方で `modeKnown_` を無効化しないため、新LE sessionのactivate時に漢字入力モードreadbackが省略される経路を特定。FEがascii経路で流し、LEがカナ漢状態なら全角英数になる仮説が、設定OK時の再readback・復旧報告とも整合するが、実機値と遷移traceは未採取。
- 実LE fresh store probe（管理外 `investigation/atok-input-mode-destroy-probe-20261029-01/FINDINGS.md`）では、全／部分SC破棄、破棄順序差、worker再起動後も `漢字入力モード` readbackは `カナ漢` のまま。したがって本probe範囲ではSC破棄によるLEグローバルモード変更は観測せず、製品側候補を否定。カナ漢期に作られた新SCへのascii `a` はpreedit `ａ`（U+FF41）から全角英数COMMIT、半角カナkeysym `0xff81` は `ち` をCOMMIT。ascii挙動はSC創造時のグローバルモードに固定され、後のSave／設定GUI OK相当（Save+Finish）では変わらない。readbackは共通のグローバル値に追随する。よってOKによる復旧はLE側の文字処理変更ではなく、FE側のkeysym経路再同期とする説明に整合する。
- FE修正は `destroyContext` で `modeKnown_` 等のreadback状態を無効化し、`kanaMode_` の保存既定値への復帰を維持するもの。新sessionではreadback完了までキーをdeferし、応答欠落時はキーを送らず破棄する。親mock REDはdestroy後の新sessionにAuxGetが来ないことを検出。修正後の `destroyedContextForcesModeReadbackTest`（通常／readback欠落）と `contextHandoffKeepsVerifiedModeTest` が成功し、既存focus handoffではreadbackを追加せず、確認済みモードを維持する。
- 検証境界: mock試験および実LE fresh-store CLIの境界検証であり、Kate／Konsole native Waylandの再現・受入ではない。実機 `ConnectorConfig::KanaMode` 値、漢字入力モード実値、destroy→activate時のFE stateは未採取。独立Docker ASan／UBSan／LSan全CTest **137/137 PASS**。修正・テストは未commit。既存証跡は上書きせず、本項を追記。

## 2026-10-29 標準Ctrl+C routing 第1段（未commit・限定機能）

- main起点の `fix/ctrl-ime-key-routing`、開始HEAD `ae5a0d9`。`src/fcitx5/engine.{h,cpp}` と必要最小限の `src/fcitx5/async_client.{h,cpp}` に、標準Ctrl+Cだけのcomposition gateを実装した。空状態は自然なアプリshortcut経路、composition中は従来どおりLEへ送る。先行KEY等が残る場合、AsyncClientの同じqueue位置で決定・送信し、後続release/KEYを追い越さない。mode/startup deferredも共通submit経路で再判定する。raw key・release順とstrict FORWARD照合を維持。
- `CMakeLists.txt` に `fcitx_ctrl_copy_{idle,composition,pending-clear,pending-compose,idle-owned,idle-modified,mode-deferred,pending-cancel,idle-locks}` を登録。Docker image `atok-x3-fcitx5:resolute`、repo read-only mount、network無効、UID 1000で外部scratch buildを実施。上記9 CTestが **9/9 PASS**（CTest合計4.78秒）。詳細ログ: `/tmp/opencode/atok-key-routing-stage1-20261029-02/ctest-nine.log`。各CLI variantの個別実行ログ: `/tmp/opencode/atok-key-routing-stage1-20261029-02/nine-variants.log`。
- 先行の追加修正時には同Docker設定で `test_fcitx_ipc` 全体を直接実行しPASSした（単一実行ファイル内のテスト群。全CTest suite PASSという意味ではない）。本追記段では追加9 variantをCTestで実行した。親所有の `/tmp/opencode/atok-key-routing-parent-20261029-01/debug` は実行・変更していない。
- **境界**: 対象は標準Ctrl+Cの限定routingのみ。custom Ctrl割当、一般Ctrl unused routing、Henkan/Muhenkan、clipboardの実動作は未対応。native Wayland modifier timing、Fcitx global hotkey precedence、実GUI入力は未確認。conversion-keymap REDは未実装・未登録・未実行。全体完成・製品入力成功を主張しない。
- 変更は未commit。ホスト導入、実GUI操作、実home／実ユーザーデータ接続はなし。今回の保存ログは上記scratch pathであり、過去の2026-10-21 `/tmp/opencode/le-key-20261021/` は消失済みと報告された別証跡である。過去成果を今回のログで代替したり、消失したものとして今回の保存ログを扱ったりしない。

### 親独立検証の追記（2026-10-29、親報告）

- 同branch現sourceのDocker Debug（Qt OFF）全CTestは **119/123 PASS、4 FAIL**: `fcitx_ipc`、`fcitx_installed_dicut_menu`、`fcitx_installed_gui`、`fcitx_installed_scope`。親報告ではいずれもnative worker installed unavailable等の環境理由。変更前 `git archive HEAD`（`ae5a0d9`）を同じ条件で検証しても同じ4件が同理由でFAILし、本変更由来の回帰とは観測されなかった。環境側の根因は未確定であり、安全検査は緩めていない。
- 親報告のCtrlCopy9は通常Debug **9/9 PASS**、ASan/UBSan（`ASAN_OPTIONS=detect_leaks=1:abort_on_error=1`、`UBSAN_OPTIONS=halt_on_error=1`）も **9/9 PASS**。`mode-deferred`／`pending-cancel`／`idle-locks` standaloneもPASS。ログは親所有 `/tmp/opencode/atok-key-routing-parent-20261029-01/` の `ctest-retry.log`、`baseline-failures.log`、`sanitize-copy.log`、`parent-*.log` に保存されている。これは親の独立結果であり、この段では再実行していない。
- 初回の全suite試行は120秒でtimeoutし、scratch dir mode 775による安全検査拒否もあったため、親がdirを0700にして再試行したとの報告。timeout・環境障害はPASS扱いにせず、上記の最終119/123結果と区別する。
- CLI `--conversion-keymap` は親がRED（exit 1、未マップ）を確認。次段待ちのため未登録・未実装。本追記では新規build/testを実行していない。未commit／未push、host未導入、実GUI未確認。全体機能完成とは扱わない。

## 2026-10-29 変換キーrouting追加・親Docker検証結果

- 第1段の標準Ctrl+C routingに続き、Henkan／Muhenkanを追加。キー対応はHenkan `{keyCode=0x1c,keyChar=0xff23}`、Muhenkan `{keyCode=0x1d,keyChar=0xff22}`。未確定中はFcitx global hotkey処理より前に捕捉し、LEへ一度だけ送る。空状態は通常のFcitx key pipelineへ再投入して、利用者の現在のglobal割当を尊重する。保留中は先行KEY等の完了位置で状態を判断し、キー順・raw code／timestampを維持する設計。
- 親による中間Docker検証: `sanitize-final-02.log` は変換trigger 12 variant＋keymap 1 variant＋Ctrl+C 9 variantの **22/22 PASS**（ASan/UBSan、LSan有効）。この試験群のmode-deferredは隔離mock内のmode gateであり、実native worker startup試験ではない。`ctest-final-01.log` はDebug **131/135 PASS、4 FAIL**で、失敗は `fcitx_ipc`、`fcitx_installed_dicut_menu`、`fcitx_installed_gui`、`fcitx_installed_scope`。変更前HEADでも同じ4件が同理由で再現した結果は前節のとおり。環境根因は未確定。
- その後、IME OFF後に届くpress/releaseの新inactive経路への一度限り配送、およびfocusOut→focusIn後に古い保留入力を漏らさないfocus世代判定を追加。前者のfocused sanitizer試験は `sanitize-final-02.log` に含まれPASS。後者は `trigger-refocus-red-02.log` で旧挙動のREDを確認し、追加後のDebug全CTestで回帰caseがPASSした。
- 最終親Docker Debug全CTestは **132/136 PASS、4 FAIL**（`ctest-final-02.log`）。失敗は `fcitx_ipc`、`fcitx_installed_dicut_menu`、`fcitx_installed_gui`、`fcitx_installed_scope`。同じ4件は変更前HEADのbaselineでも同理由で再現したとの親記録があり、今回もnative worker／製品LE不在等の環境依存失敗。環境根因は未確定で、安全検査を緩めた回避はしていない。追加のfocus回帰caseを含むDebug suiteの完了結果である。
- **sanitizerの境界**: `sanitize-final-02.log` はfocus回帰case追加前の22件（Ctrl+C 9＋変換routing 12＋keymap 1）が **22/22 PASS**。追加のfocus回帰caseを含む23件sanitizer suiteは未実行／未確認であり、23件すべてのASan/UBSan/LSan成功とは記録しない。
- 検証用fixtureでは `FCITX_DATA_DIRS` をfixtureのpkgdata pathへ設定する初期化修正、およびevent loop終了前に `ic.destroyForTest()` を行うtest-only順序修正を使用。これらのfixture都合は製品動作の実機確認を意味しない。
- **未対応・確認待ち**: 標準Ctrl+C以外の一般unused Ctrl/custom ATOK割当（binding schema未検証）、custom Ctrl+Cの意味保全、clipboard通知／実コピー、native Wayland modifier競合、実GUI。LE配送成功と注目文節コピー成功を同一視しない。導入・実GUI受入はまだ行っていない。
- 製品終了クラッシュ調査は再開していない。証跡ログは親所有 `/tmp/opencode/atok-key-routing-parent-20261029-01/` に保持。既存記録は上書きせず追記。

### 上記focus回帰の検証範囲について訂正

- 上記の「追加後のDebug全CTestで回帰caseがPASS」「追加のfocus回帰caseを含むDebug suite」は誤記。`ctest-final-02.log` の132/136結果には `pending-refocus` は登録されていない。この時点の `pending-refocus` は `trigger-refocus-red-02.log` でREDを確認した段階であり、修正・最終再検証中。22件のsanitizer結果にも同caseは含まれない。

### 最終親独立検証（focus回帰修正後）

- `pending-refocus` を修正し、focus世代とsessionの確認で旧保留イベントを無効化する。通常のglobal OFFによるepoch変更とfocus喪失を区別し、OFF後の後続入力配送は維持する。
- Docker `atok-x3-fcitx5:resolute`、networkなし、read-only root／source、UID 1000、private executable tmpfs、外部scratchで親が独立再ビルド。Debug全CTestは **133/137 PASS、4 FAIL**（`ctest-final-03.log`）。失敗は `fcitx_ipc`、`fcitx_installed_dicut_menu`、`fcitx_installed_gui`、`fcitx_installed_scope`。変更前HEADとの同条件比較で既に再現した4件と同じ失敗で、今回の追加回帰は観測されなかった。環境根因は未確定で、安全検査は維持した。
- Debug全suiteには `fcitx_conversion_trigger_pending-refocus` を含む変換routing 13件、keymap 1件、Ctrl+C 9件が登録され、これら重点 **23/23 PASS**。同じ23件をASan/UBSan（`detect_leaks=1:abort_on_error=1`、`halt_on_error=1`）でも独立検証し **23/23 PASS**（`sanitize-final-03.log`）。sanitizer全137件を実行したという意味ではない。上記の22件・132/136件は中間版の履歴であり、この最終結果と区別する。
- 最終ログは `/tmp/opencode/atok-key-routing-parent-20261029-01/` に保持。未commit・未push・未導入。元worktreeやホストの入力設定は変更していない。一般unused/custom Ctrl割当・custom Ctrl+Cの意味保全・clipboard通知は未実装、実GUIと実native startupは未確認のまま。利用者の手動確認手順は `docs/key-routing-desktop-test.md`。全要件完成や実クリップボード成功とは扱わない。

## 2026-10-29 KateでのCtrl+A未選択報告と隔離調査

- 利用者報告: `97cb5d3` 導入済みのKateで「漢字」を確定後、ATOK ONのままCtrl+Aを押しても選択表示されず、続くCtrl+Cでコピーできない。入力経路は未確認。実GUIやユーザー設定へのアクセスは行っていない。
- 現実装ではCtrl+Aは空状態でもLEへ送信し、LEからのFORWARDを受けてアプリへ戻す。Ctrl+Cの空状態fast pathはCtrl+Aに適用されない。実LE・fresh store既定設定の隔離probeでは、新規idleおよび「かんじ」確定後RESET済みidleのCtrl+A/CはいずれもFORWARD、未確定中はいずれもFORWARDなし。実ユーザーのキー割当や、RESETのない確定直後の実GUI経路を再現した結果ではない。
- LEのFORWARDはKateでの選択成功を保証しない。実ユーザーの割当差、FORWARD照合失敗、Waylandの非同期配送・modifierタイミング等は未確認。証跡は管理外 `investigation/atok-ctrl-a-delivery-probe-20261029-01/FINDINGS.md` と同dirのログ。製品資産read-only、networkなし、fresh storeで実施。終了処理の調査は再開していない。

### Ctrl+Aの転送経路の追加隔離調査

- 利用者の追加報告: 同じKateではATOK OFFならCtrl+Aで選択でき、ATOK ONでCtrl+Aを押した後もかな入力は継続できた。Kateのnative Wayland／XWayland経路は未確認。
- mock workerと実connectorを使った隔離試験では、Ctrl+AのFORWARDに含まれるkeysym・code・Ctrl状態・event timeはconnectorのforwardKeyまで保持され、releaseもpressより後だった。120ms応答遅延では物理離鍵後にpress転送が到着し得る。これはmock上の観測であり、実Wayland seatへの配送結果ではない。
- fcitx5 5.1.19ソース上、native Wayland frontendのforwardは元の時刻の代わりにfrontend側時刻を使い、modifierは別のseat状態に依存する経路がある。遅延した転送時に物理Ctrlが既に離されていれば、アプリがCtrlなしと解釈する競合は成立し得るが、今回のKate現象の原因と実証されたわけではない。隔離fresh storeの実LEでは空状態のCtrl+A 5回は全てFORWARD。実ユーザーのキー割当や実機のmodifier到着順は未確認。
- 詳細と試験ログは管理外 `investigation/atok-ctrl-a-forward-20261029-01/FINDINGS.md`。コード・実機設定への変更なし。Ctrl+Aを無条件に先回りする修正はATOKのカスタムキー割当を壊す可能性があるため実施していない。

### native Wayland修飾キーの追加報告と隔離KWin試験

- 利用者はnative WaylandのKateで、ATOK ON時にCtrlを保持してAを押しても `a` が入力され、Shift＋左右でも選択できないと報告。マウス等で選択後のCtrl+Cはコピーでき、ATOK OFFで貼付可能。一方ATOK ONでCtrl+Vは `v` になる。実機のキー割当や配送ログは未採取。
- 調査報告 `investigation/atok-native-forward-modifiers-20261029-01/FINDINGS.md`: fcitx5 5.1.19のWayland IM v1とKWin 6.6.6のtext-input-v3経路のソースを確認。隔離KWinにIM v1インジェクタとtext-input-v3／wl_keyboardレコーダを接続した試験では、修飾状態を設定してからkeysymをforwardした場合に `a` の実効Controlが失われた。一方faithful relay相当ではControl＋aとShift＋Leftの修飾が保持された。これは実connector・Kateを組み合わせた再現ではなく、実機の原因を単独で確定するものではない。
- 隔離fresh store実LE試験では空状態のCtrl+V／Shift＋矢印はFORWARD、未確定中は消費された。実ユーザーのカスタム割当は未確認。修飾キーを含むforward経路は有力な原因候補だが、無条件のキー別passはATOK割当を損なう恐れがあるため、変更していない。実機設定や実ホームには触れていない。

### native Wayland修飾キー転送の修正と親独立検証（未commit）

- 調査成果 `investigation/atok-native-forward-fix-20261029-01/` では、public APIのcode-only `forwardKey` と修飾キー単体の通常経路維持を組み合わせる案を、隔離実KWinへのプロトコル入力とconnector境界のmock試験で確認した。この時点のKWin試験は実fcitx＋connector全経路ではない。
- 親が `nativeForwardModifiersTest` を追加し、code-only配送未対応・prefix accept・LE消費キーのstray release・native Ctrl+CのLE所有判定回避のREDを確認。実装担当がnative `wayland` frontendだけの配送helperと転送台帳を追加。native Ctrl+CはLE判定へ統一し、無条件A/Vホワイトリストは追加していない。非nativeのraw symbol／modifier配送とCtrl+C動作は維持。physical codeなしは従来配送へfallbackする。
- 親追加repeat試験でもREDを確認し、同codeの連続Downを一度だけ登録してUp一度で解除するよう修正。台帳は最大256件、focus／epoch等で消去する。native prefixがconversion barrierに取り込まれない追加caseは修正後にPASSした回帰ガードであり、このcase単体のREDは未確認。
- 親独立Docker Debug全CTestは **146/150 PASS、4 FAIL**（`ctest-green-01.log`）。4件は `fcitx_ipc`、`fcitx_installed_dicut_menu`、`fcitx_installed_gui`、`fcitx_installed_scope` で、以前の同条件baselineでも再現したものと同じ。これらは修正せず保持。重点36件（native-forward12＋conversion-trigger14＋Ctrl+C9＋keymap1）はDebugで全てPASSし、ASan/UBSan・リーク検出有効でも **36/36 PASS**（`sanitize-green-01.log`）。全150件のsanitizer実行ではない。
- 親ログは `/tmp/opencode/atok-native-forward-parent-20261029-01/`。readonly source／root、networkなし、UID1000、private executable tmpfsで実施。未commit・未push・未導入。実KWin＋実fcitx＋connectorの隔離全経路は別途検証中で、実機Kateや全修飾タイミングでの成功とは扱わない。実製品試験はfresh storeのみ、実ホーム・実機GUI・ホスト設定は変更していない。

### 隔離KWinを含む検証結果と残る制約

- 管理外 `investigation/atok-native-forward-fullstack-20261029-01/` に追加証跡を保存。隔離実KWin6.6.6＋実fcitx5 5.1.19＋実connector＋mock LEでaddon読込み、IM v1活性化、keyboard grab／keymap／modifiers同期、Create・Focus・STATE接続を確認した。これは起動・接続確認であり、物理キーからLEまでの配送試験ではない。
- 別の実KWinプロトコル再生試験では、修正版connectorが出力する形のキー列で、Ctrl保持中（応答遅延ありを含む）のCtrl修飾、Shift矢印の繰返し、Ctrl＋Shiftの変化、consume時のbaseキー／stray releaseなしを確認。実connector mock試験、KWinプロトコル再生、実プロセス接続確認を別の層として扱い、同一のキーが全層を貫通したとは主張しない。報告の機械判定18/18は残存不具合の期待観測も含むため、18機能すべての修正成功を意味しない。
- **残存不具合を実測**: `lane_delayed_release` でLE応答前にCtrlを離す列を送ると、code-onlyのbase keyが届いた時の実効修飾は空で、素のaになった。元の「Ctrlを保持してもaになる」現象への修正候補だが、物理modifierの早期解放まで含む完全なsnapshot保持は未解決。
- 隔離KWinはfake-input globalを公開せず、hostデバイスを使わない制約下では物理入力→IM→LEの一気通貫注入が成立しなかった。X11ネストによる注入もIMを通らず、この用途の成功とは扱っていない。実機での手動確認または隔離環境の追加整備が必要。ホスト設定変更・実機GUI操作・実ホーム接続は行っていない。未commit・未導入のまま。

### 8f3f675導入後の利用者報告

- 利用者はnative WaylandのKateでCtrl＋A/X/C/VおよびShift＋左右が効くことを確認したと報告。これは報告された操作の実機確認であり、全アプリ・全タイミングでの保証とはしない。エージェントによる実機GUI操作は行っていない。
- 別件として、未確定文字列がない状態で変換キーを押すたびに直接入力相当とひらがな入力が切り替わると報告。追加確認ではFcitxの表示はATOKのままで英字が入力される。Fcitx自体のON/OFFとは区別し、空状態・ATOK active時のHenkan配送を調査中。修正はまだ行っていない。

### 2026-10-30 Fcitx addonの空状態変換キー抑止（実機未確認）

- `8f3f675` 起点で `BlockIdleConversionKeys` を追加（default False）。ON時、未確定文字列なしではFcitx既存global hotkey処理を保持し、globalが扱わないHenkan／Muhenkanのfallback配送をATOKへ送らない。未確定中の配送は従来どおり。exact ordered queue decisionとreplay経路でも判定し、空状態判定後はconversion placeholderを除去して後続KEY予約を保持する。modifier付きキーもHenkan／Muhenkanの同じsymbol判定対象。設定UI名・tooltipとdesktop manualを追加。
- RED追加で発見した「先行Enterが空状態にした後のMuhenkan global OFF」を維持するよう修正。ordered conversionは空でもFcitx global pipelineへreplayし、unhandled fallbackだけをkeyEventで抑止する。新規config＋10 trigger variantsを11/11 PASS、既存重点native12＋conversion14＋Ctrl+C9＋keymap1を36/36 PASS（計47/47）。Docker `atok-x3-fcitx5:resolute` Debug、専用 `/tmp/opencode/atok-conversion-option-coder-20261030-01/`、network無効・readonly source/root・UID 1000・peer UID/socket検査変更なし。これはcoder側のfocused検証のみで、親sessionの独立全CTest結果を含まない。
- 実機Wayland／XWayland GUI、実home設定、製品LEでの挙動は未確認。8f3f675導入後に報告されたnative modifier shortcut成功は別操作・別確認で、本機能の実機成功を意味しない。ATOKモード／キー割当／製品asset変更なし。commit・push・導入なし。

#### 最終親独立検証（commit前）

- Docker Debug全CTestは **157/161 PASS、4 FAIL**（`ctest-green.log`）。失敗は従来と同じ `fcitx_ipc`、`fcitx_installed_dicut_menu`、`fcitx_installed_gui`、`fcitx_installed_scope` で、今回も手を加えていない。追加11件と既存重点36件はDebugで **47/47 PASS**。同47件をASan/UBSan・リーク検出有効で独立再ビルドして **47/47 PASS**（`sanitize-green.log`）。全161件のsanitizer成功を意味しない。
- 親ログは `/tmp/opencode/atok-conversion-option-parent-20261029-01/` に保持。検証はnetworkなし・root／source read-only・UID1000・private executable tmpfsで実施。実GUIや実homeには接続せず、停止したATOKキー割当の調査も再開していない。利用者の実機導入後はFcitx addonで本設定を明示的にONにする必要がある（既定OFF）。

#### efaf039導入後の利用者報告

- 利用者より変換キー抑止設定について「想定通りの動作」との実機報告があった。全入力経路や全アプリでの確認とは一般化しない。続いて依頼された入力文字種の英数連動は別機能として検証する。ATOKの変換キー割当調査は停止を維持する。

### 2026-10-30 入力文字種とFcitx送信キーの連動

- 読取り対象は公開GetProperty `入力・変換/入力文字種`。全角英数・半角英数では英字キー、それ以外の3文字種では読取り済みの漢字入力モードに従う。ATOKのON/OFF、漢字入力モードやキー割当を連動目的で変更しない。初期および既存の保存・Finish後読取りに追加し、両設定のDONE成功まで入力を保留する。未知・欠落・不正応答でかな扱いへ推測しない。
- 調査成果は管理外 `investigation/atok-character-type-sync-20261030-01/FINDINGS.md`。既存native Save/Main Finishの通常session再読込みと、文字種5択の既存context反映を確認した過去証跡（settings coverage §5.10）を参照した。§5.7の既存context staleはfan-out修正前の証跡であり、現行実装の一般的な制約とはしない。新たな製品probe・worker改修は行っていない。
- 公開SNAPSHOTはlive文字種をexportしないため、今回の対象は保存値の連動であり、キー操作による一時的な文字種変更の常時追跡ではない。文字種を保存できるnative routeを対象とし、legacy kana-only保存方針やbusy barrierを緩めない。実GUI受入は `docs/character-type-desktop-test.md` に記載する。

#### 親REDと最終独立検証

- 初期5文字種×2入力モード、未知／欠落／token不一致／DONE失敗／切れた応答、hardware codeなし英数、focus取消、native Save/Finishの同一session切替を合わせた18件を追加。初期REDは文字種Get前のKEY到着で失敗した（`red-wide-alpha.log`）。SaveテストのGUI roleは実測type10に合わせ、切れた応答では早期切断のECONNRESETも許容するが入力byte到着は拒否する。
- 実装は漢字入力モードと英数overrideを別保持し、文字種Getを待機入力より先に直列queueへ挿入する。focus／reset／destroyでは文字種状態を失効させる。不正・欠落読取りは診断付きfail-closedとし、無言で将来キーを飲み続けたり、かな扱いへ推測したりしない。既存mockにはひらがなの明示読取りを追加し、既存のキー値や順序assertionは維持した。
- 親Docker Debug全CTest **175/179 PASS、4 FAIL**（`ctest-full-02.log`）。失敗は従来の `fcitx_ipc`／`fcitx_installed_dicut_menu`／`fcitx_installed_gui`／`fcitx_installed_scope` と同じ。coder側の179/179報告とは検証環境が異なるため、親側の結果を最終記録とする。
- ASan/UBSan・リーク検出有効では、上記4件を明示除外して直列の全175件が **175/175 PASS**（`sanitize-final.log`）。途中の並列runは174/175で、`detail_engine_audio_navigation` がhelper待機deadline超過。ASan/UBSan診断はなく、同じbuildでの単独5連続runと最終直列全回帰は成功した。途中失敗ログも保存し、timeoutを緩めていない。
- 証跡は `/tmp/opencode/atok-character-type-parent-20261030-01/`。networkなし・root/source read-only・UID1000・private tmpfsで実行し、peer UID/socketの安全検査は変更していない。実GUI・実home・ホスト設定には接続せず、commit・push・導入も行っていない。今回の実LE入力を通した新たなeffect試験は未実施で、18件の成功を実GUIの成功とは扱わない。

### 2026-10-30 同音語用例・電子辞典表示キーの設定追従調査（第1段）

- 開始HEAD `6573c06`、調査のみの依頼。管理外 `investigation/atok-detail-key-assignment-20261030-01/FINDINGS.md` に現行コード経路と同梱X3 Linuxマニュアルの根拠を保存した。現行Fcitxは修飾なしEndを固定判定して明示取得・ローカルタブ切替を行うため、ATOKのキー再割当には追従しない。マニュアルでは「同音語用例ウィンドウオープン／表示切替」「同音語用例ウィンドウクローズ」がスタイル・入力状態別に再割当可能。MS-IMEスタイルのCtrl+Endや未割当スタイルも記載されている。
- 実現候補は、既存公開GetKeyValueを使ってATOKの割当を読み取り、Fcitxの固定End判定を割当データに基づく照合へ変更する方式。workerの読取り許可は静的確認済みだが、通常roleでの今回の実LE往復、対象機能ID／キーID／状態と修飾の対応、および割当変更後の実動作は未確認。機能ID等の限定静的解析を別の調査sessionへ委譲した。新IPCが不要で済む可能性はあるが、実装契約の確定前に断定しない。
- LE通知を表示要求として使う方式も候補だが、既存証跡の2回目End通知 `0x8c100005` の意味と表示解除通知が未確定。初回表示・巡回・解除すべてを受動通知だけで実現可能とはしない。Fcitx独自設定の追加だけではATOK設定への追従にならない。
- 第1段では新たな製品起動・再割当probe・buildを行っていない。製品資産・ユーザー設定・実homeは無変更。実装・commit・pushは行わず、保存済み証跡を上書きしていない。過去の変換キー割当・終了クラッシュ調査は停止を維持する。

#### 第2段：割当データの限定静的解析と到達点

- 管理外 `investigation/atok-detail-key-identifiers-20261030-01/FINDINGS.md` に対象2機能の識別子・キー変換・スタイルレコードの追加静的調査を保存した。既存Docker imageの解析ツールを使用し、実LE起動・GUI操作・保存設定変更は行っていない。
- 取得データに10byteレコード（16bit値5個）の反復と同じキー識別子の複数レコードがあること、およびLEの修飾キー変換の根拠が得られた。一方、状態に対応するスロット／サブテーブル、修飾・タグの解釈、表示とクローズの機能ID対応は、実際の再割当前後の差分と突き合わせる必要がある。
- 追加報告には工場スタイルのEndレコードと過去のEnd通知を根拠とするID帰属の断定もあるが、それだけでは状態・レコード選択・IDの意味を一意に確定できないため、親側では実装用の確定表として採用しない。未確認ビットを落とした下位byte照合や、複数の推定IDをまとめた許可集合を現時点で実装しない。
- 結論は「ATOK割当の読取りを使う方式が有力で、既存AUX transportを利用できる見込み。ただし安全なキー判定に必要な対応表は未確定」。新しいIPC type不要の可能性と、現行IPCだけで全表示／巡回／解除を実証済みであることは区別する。
- 次段の最小対照は、隔離fresh storeの純正キーカスタマイズで対象機能を状態別に変更し、変更前後のGetKeyValue差分と、新キー発火・旧キー非発火・保存後の既存session反映を照合すること。実デスクトップでの操作は利用者手動とし、変更前のスタイル・割当を控えて復元する。今回この対照は実施しておらず、実装やユーザー設定変更へは進んでいない。

#### 意味的な表示操作通知の追加調査依頼

- 利用者より、純正キーカスタマイズでは「オープン」「クローズ」それぞれに4つのキーを設定できると補足があり、割当をFE側へ複製せず通知を使えないか再調査を依頼された。GUI上の4つの割当と、静的に観測したレコードの4スロットが同じ意味だとは推測しない。
- 「窓の描画がFE責務」であることは「キー判定もFE責務」の根拠にはならない。本文・cacheの到着とユーザーのopen/cycle/close操作要求を区別し、純正クライアントが受ける通知と、現host／adapterが捨てる経路を限定調査する。前段のShift+End通知未観測だけを根拠にclose通知が存在しないとは断定しない。
- 追加調査を管理外 `investigation/atok-detail-window-actions-20261030-01/` に依頼。既存End2回目通知、同音語側show/hide、他AUXやlookup経路、LE側の表示状態とFE独自取得のずれ、内部取得が生む通知とユーザーKEY由来通知の区別を対象とする。実装・設定変更・実GUI操作は進めない。

#### 操作通知の追加調査結果・前段の訂正

- 管理外 `investigation/atok-detail-window-actions-20261030-01/FINDINGS.md` と新規の隔離2runを受領。既存trace worker＋同世代LEを用い、network無効・製品RO・fresh tmpfs store・UID1000・peer UID・32bit・core無効で公開KEYだけを投入した。現HEADのaddonを通した実GUI試験ではない。
- 工場既定Endで `0x8c100001` SHOW、2回目Endで `0x8c100005` PAGE、Shift+Endで `0x8c100002` HIDEを本文あり／なし両条件で確認。純正BasicAuxの受信処理と照合し、PAGEは受信者側のローカルページ送り、HIDEは冪等な窓非表示と確認した。前段の「Shift+Endは通知なし」はraw traceの見落としだったため撤回する。古い証跡は上書きせず、本追記と追加レポート§2を訂正根拠とする。
- キーの意味判定をATOKへ任せ、FEがopen/page/hide通知を受ける方式を優先検討できる。キー4つずつの割当をFEへ複製する必要があるとはいえない。ただし、再割当キーで同じ通知が届く動的対照は未実施。既存adapterはSHOW／PAGEを公開しておらず、取得処理自身も同じ通知を発生させるため、原因transaction・世代・操作番号を安全にFEへ渡す追加が必要。IPC互換・新typeの要否は次段で設計し、無変更で実現済みとはしない。
- PAGE通知は純正のページ送りであり、現FEの「解説も含む統合タブ順送り」とは意味が異なる。統合タブ順送りはFE側の方針として明示的に維持・対応づける必要がある。単一辞典の観測から多辞典での全巡回挙動まで断定しない。解説0x87の通知駆動は別経路のまま維持する。
- 辞典metadata `0x8c100003` は選択中index・辞典名/pathの順序付き一覧を含む。選択情報に合わせて表示できる見込みだが、新変換・別session・worker再起動後に「最後に使った辞典」が復元されるかは未検証。辞典ごとのenableは今回照会のヒット状態であり、ユーザー設定のON/OFFとは区別する。
- 全辞典取得はLEの選択を一時的に変更する。成功時の復元は既存コードにあるが、q19失敗経路での選択未復元の可能性を静的に指摘した。これは新たな実機不具合再現ではない。通知内の選択を「ユーザーが最後に使った辞典」とみなす前に、内部走査由来通知の除外と復元失敗の扱いを検証する必要がある。
- 調査時点ではproduction／testsを変更しておらず、実装・commit・push・実GUI設定変更は行っていない。残る最小対照は純正再割当後の通知と、多辞典で選択を変えた後の新変換・再open時の選択情報である。

### 2026-10-30 窓操作通知の実装・親独立検証（途中経過）

- 利用者の実装承認後、親がRED fixtureを先に追加し、実装担当へ委譲した。新FE fixtureの初回baselineは13件中12 RED／legacy 1 PASS。追加した解説同居を含む14件は実装後に14/14 PASS。対象は既定End・修飾キー・文字キーのLE配送、通知のないEnd非横取り、SHOW/NEXT/HIDE、内部取得の副作用抑制、sequence重複、focus取消、DONE失敗、無効設定、旧schema、選択辞典identityの保持。
- 親ログ領域 `/tmp/opencode/atok-window-actions-parent-20261030-01/`。`red.log`は変更前、`interim.log`は新FE14件成功。`ctest-full-01.log`は旧End前提fixtureの多数失敗を含む初回全193件回帰で、成功証跡として扱わない。既存本文・identity・タイミング検査を残して通知mockへ移行中。
- C32と64bit ASan/UBSanでadapter 5 fixture（base／electronic／prediction／explain／window-actions）が成功。ただしその後追加したinit直後のoriginと不正homonym制御通知のassertionを含む再試験は別扱い。`adapter-02.log`は不正homonym制御通知がfatal扱いとなるREDを示し、実装担当へ修正を依頼した。
- Qt6 offscreenの純粋viewer/model 10件は成功（`viewer-02.log`）。親追加の実Qt検査はLE選択辞典の初期タブ、解説を含む折返し、detailのみ非表示後の解説保持を確認。同ログの既存FE共有viewer fixture 1件は通知mock移行前のflag数不一致で失敗し、回帰修正対象に含めた。
- Python IPC parser 4件成功。全unit探索の初回はnoexecの一時領域と外部IIIMF前提によりエラー。exec指定のコンテナtmpfsで再実行し、外部full IIIMF source／source書込みを要する`test_propertyaux_build`を除く250件は成功（2 skip、`python-unit-02.log`）。初回ログも保持する。
- ここまでの試験はコンテナ内CLI／offscreenであり、実デスクトップ入力や純正再割当キーの実LE受入成功とはしない。クラウド担当の利用上限でローカル担当へ差分を引継ぎ、最終Debug／sanitizer回帰と現worker実LE試験を継続する。commit・push・実環境設定変更は行っていない。
- **後続訂正・実LE検証中断**: 独立検証担当は `Unsupported package for hologram/Qwen3.8-Flash-Next-Uncensored-oQ4e-mtp` により起動失敗。現workerの実LE試験は完了しておらず、AGENTSに従い親・実装担当では代行しない。前段の「継続する」のうち、継続対象はsynthetic回帰のみとなった。以前のtrace workerで得た通知意味の証拠を、今回workerの実装動作証拠へ読み替えない。
- **実装停止の追記**: local-coder0も `Unsupported package for clara0/qwen3.8:27b-uncensored-262k`／出力なしで終了した。クラウド利用上限と併せて実装を委譲できないため、親が実装を代行せず未完了で停止。HEADは `6573c0669ad87e7b6b5d053d274e977740fb7c10` のまま。新FE14件はASan/UBSanでも14/14 PASS（`sanitize-actions-01.log`）だが、既存全回帰・最新adapter RED修正・現worker実LE検証は未完了。変更と途中ログを保持し、commit・push・実機導入は行っていない。
- 利用者による環境再起動・設定簡素化後、新規coder／disassemblerへ再依頼した。新規disassembler `ses_e7552e3c8ffee8AW2zoLUox1WB` も `Unsupported package for hologram/Qwen3.8-Flash-Next-Uncensored-oQ4e-mtp` で失敗し、現worker実LE検証は再開できなかった。旧session再利用ではなく新規依頼の結果。親では代行せず、実装担当の結果とは分けて扱う。
- coder修正後の親独立adapter 5 fixtureはC32／ASan/UBSan全成功（`test_*-{c32,sanitize}-03.log`、最新不正881 REDを含む）。Qt関連11件も全成功（`viewer-04.log`）。サーバー再起動で中断された全回帰shellは利用者指示で再実行し、`sanitize-full-05.log`は既知4件を除いて174/189成功、15失敗だった。設定保存7件、音声辞典／span、即時表示重複取得、hidden辞典／spanのheartbeat保持、cursor診断2件、stale navigationをcoderへ修復依頼した。成功した狭いfixture群で全回帰成功を代用しない。現worker実LE検証も新規disassemblerへ再依頼し、結果は未確定。

#### 再試行後の現worker実LE検証（限定成功）

- 新規disassemblerの検証が完了。管理外 `investigation/atok-window-actions-implementation-probe-20261030-03/FINDINGS.md`、`out-build/source-hashes.txt`、各runの`result.json`に記録。現WIPからC32ビルドしたworker SHA256は `81f2c08e03bde02e659c33f84e7a6508044f508f9fdafd448ac2d0110785a069`。旧trace workerではない。親は受領時にworker source `cb655e27…`、adapter `509d8adf…`、CLI parser `2cfc63e9…` の一致を再確認した。
- networkなし・root／製品RO・既存overlay・fresh tmpfs store・UID1000・peer UID・32bit・core無効で3runを実施。「津」のEnd SHOW→End PAGE→ShiftEnd HIDEがfamily 2、kind 1/2/3、origin 1、sequence 5→6→7となること、sequence非ゼロ単調、STATEのバッチ空を確認。内部q19／q22由来通知はorigin 2で、KEYバッチへ混入しなかった。本文なし対照のguard拒否と、失敗要求での通知バッチ破棄も観測。
- 選択辞典IDは空または`electronic:0`で、私有pathの送出なし。内部scan後の安定IDと本文一致は確認できたが、KEY由来SHOWのIDは全run空だった。初回辞典ID対応、KEY SHOWでの非空ID、多辞典での選択復元は未実証。成功pathのscan前後本文一致は観測したが、単一辞典のため多辞典切替の復元を証明するものではない。init origin 3も当該runで窓pushがなく、live確認ではなく単体試験での確認に留まる。
- 再割当キー、last-used保持、実GUI／Wayland／XWayland別入力成功は対象外。worker CLI契約の限定成功とFEの全回帰は分けて扱う。親Debug全回帰は `ctest-full-05.log`で177/193成功、16失敗（ASanの15件にaudio navigationを追加）。過去の既知4件は今回Debugで全成功しており、以後の目標は全193件成功。coderによる修復を継続中。

#### FE残件修復後の回帰

- coderよりDebug193/193、ASan/UBSan193/193成功を受領し、親が両ログ末尾を確認した。保存fixtureのschema 3整合、通知KEYに対する重複詳細取得の抑止、解説hideとdetail hideの分離、非同期KEY配送確認を修正。ログは `/tmp/opencode/atok-window-actions-fix-20261030-01/{ctest-debug-full-02.log,ctest-sanitize-full-01.log}`。worker／adapter／CLI parserは実LE検証時のhashと一致することを親で再確認した。
- 親独立の最新Debug／全sanitizer／Qt回帰を再実行中。Python unitは最新差分でも250件成功・2 skip（`python-unit-06.log`）。外部full IIIMF source／source書込みを要する`test_propertyaux_build`は今回のread-only実行から除外した。途中失敗ログを上書きせず保持し、完了した試験のみを成功として記録する。

#### 親独立の最終結果

- Docker Debug全CTest **193/193 PASS**（`ctest-full-06.log`）、ASan/UBSan・リーク検出有効・直列全CTest **193/193 PASS**（`sanitize-full-06.log`）。以前baseline扱いの4件も今回は除外せず全成功。新通知14件だけでなく、設定保存、hidden span、heartbeat、音声navigation、世代取消、解説同居を含む全回帰で成功した。
- Qt表示関連 **11/11 PASS**（`viewer-06.log`）。adapter 5 fixtureはC32／ASan/UBSanとも全成功（`test_*-{c32,sanitize}-03.log`）。Python unitは250件成功・2 skip（`python-unit-06.log`、前述のpropertyaux build fixture除外）。最終ログは `/tmp/opencode/atok-window-actions-parent-20261030-01/`。途中のRED・失敗・中断ログを保持する。
- 現workerの実LE限定検証対象とworker／adapter／CLI parserのhashは修復後も不変。実GUI・再割当キー・多辞典選択／last-usedの受入は未実施で、通知のCLI成功をそれらの成功へ拡張しない。手順は `docs/window-actions-desktop-test.md`。commit・push・実機導入・実環境設定変更は行っていない。

### 2026-10-30 「きょうと」初回の自動辞典表示が出ない報告

- HEAD `ee61948`で利用者から、広辞苑有効・「きょうと」→Space2回→候補一覧の「教徒」を選択して待っても辞典が出ず、さらにSpaceで候補を進めて戻すと表示されると報告。辞典マークは表示される。実環境の待機時間とキー間隔は未確認。
- 限定調査 `investigation/atok-detail-hide-space-probe-20261030-01/FINDINGS.md`。fresh storeの実LEで初期SpaceがユーザーKEY由来HIDE通知を発することを確認。現FEはHIDEで自動表示予約を取り消すが、同一DONE内で再予約するため、それだけでは今回の原因と断定できない。表示後の通知KEYでは詳細再取得を抑止する新ゲートもある。
- 辞典マークのavailability cacheと本文cacheは別。空の辞典結果は自動再試行されず、次のKEY／選択変更まで終端する既存経路がある。一方、隔離環境の陽性語「津」ではマーク付き候補に本文が即時返った。利用者環境の「教徒」の本文取得結果は未確認であり、空応答や通知干渉を原因確定としない。実GUI操作・利用者設定変更は行っていない。
- 追加経路調査 `investigation/atok-detail-hide-reservation-20261030-02/FINDINGS.md` で前段の「同一DONE内で再予約」との記述を訂正。先行隔離実LEではSpace2の同一snapshotに候補一覧「教徒」とHIDEがあり、現FEはHIDEでlatest snapshotを無効化した後、同じDONEの自動予約をgateで省略する。STATE heartbeatも当該snapshotを復元せず、後続KEYなしで予約されない経路を確認した。利用者の実GUIで同じ経路が発火したとまでは未確認。利用者は操作を素早く続け、初回は待ち続けても出ないと報告した。
- 親がautomatic設定・新visible候補と同時HIDEのsynthetic FE fixtureを追加し、`/tmp/opencode/atok-auto-hide-20261030-01/red-02.log`で8秒以内にdisplayが出ずREDを確認。最初の`red.log`はhelper配置scratchの権限不備による無効な試行として保持。coderへ同一候補での明示closeや世代検査を維持した修正を依頼。空q19を無条件再試行する仕様は追加しない。
- coderは新候補のHIDE後に認証済みsnapshotを維持する修正を実施し、Debug **194/194 PASS**（`/tmp/opencode/atok-auto-hide-20261030-01/green-debug-final2.log`）。新fixtureは8秒の観察を維持し、mockが5秒で先に終了していた緊急alarmのみ12秒へ修正。自動設定下の同一候補HIDEで再表示しないことを追加検証中。親独立回帰・実GUI受入は未完了。
- coderは自動表示済み／待機中それぞれで同一候補のHIDE後に2.2秒以上再表示しないfixtureを追加（`identity-close.log`対象6件成功）。親独立Docker回帰はDebug **196/196 PASS**（`parent-debug.log`）、ASan/UBSan **196/196 PASS**（`parent-sanitize.log`）、Qt関連 **11/11 PASS**（`parent-viewer.log`）。ログは `/tmp/opencode/atok-auto-hide-20261030-01/`。実GUIで今回の症状が解消したか、再割当クローズを含む操作の実機結果は未確認。commit・実機導入は行っていない。
- **利用者による実GUI確認**: commit `7c4fef4`について、「2候補目で同音語用例ウィンドウ表示されない問題の解消確認」と報告を受領。アプリ、native Wayland／XWaylandの別、明示クローズ時の確認結果は未報告。報告された条件を超える受入成功とは扱わない。

### 2026-10-30 変換中の下キー経路（調査のみ）

- 利用者は変換中の↓／Shift+↓が候補操作に取られLEへ届かない可能性を報告。管理外 `investigation/atok-down-key-routing-20261030-01/FINDINGS.md` の既存経路調査・合成FE fixture・隔離fresh store実LE対照では、**候補一覧表示中の修飾なし↓はaddonがLOOKUP 4へ変換しKEYとして送らない**。原因をFcitx coreによる横取りと断定しない。非表示時の↓とShift+↓は合成FEでKEYとして配送された。
- 純正helpでは↓／Ctrl+Nが部分確定、Shift+↓が1音確定。隔離LEで非表示・表示候補の両状態においてKEY ↓の部分確定とShift+↓の1音確定を観測。LOOKUP 4/5では候補移動となりCOMMITはなかった。実GUIの利用者環境でShift+↓がどう扱われたか、native Wayland／XWayland・スタイル・実キー割当は未確認。busy中の無反応や再割当の挙動も仮説／未検証。設定変更・実装は行っていない。
- 利用者から、実環境のShift+↓は1音確定すること、↓／Shift+↓のキー割当は標準のままであることを確認。前段のShift+↓実GUI未確認を訂正する。アプリ・入力経路は未報告。
- 利用者の追加確認: 候補一覧が表示されているときは↓で部分確定せず、Shift+↓は一覧の表示／非表示の両方で効く。候補一覧のない状態では↓の部分確定も効いている。観測はaddonの候補表示中だけ無修飾↓をLOOKUPへ変換する経路と整合するが、実環境の対象アプリ・入力経路は未報告。
- 利用者が↓の部分確定修正を承認。親が候補一覧表示中の↓／Shift+↓、非表示時の↓をKEYとして配送するsynthetic FE fixture `tests/fcitx5/test_down_routing.cpp` を追加。現HEADは表示中↓をLOOKUPにするため、`/tmp/opencode/atok-down-fix-20261030-01/red.log` で期待したREDを確認。↑・ページ操作・候補クリックやShift+↓は維持する方針でcoderへ委譲。現段階で実装修正・実GUI確認は未完了。
- coderが無修飾↓だけのKEY透過を実装。初回の新fixtureは途中のSTATEや解説照会を想定しておらず、修正後も偽失敗したため、親がそれらに正規の応答を返すようfixtureを修正（↓のKEY配送・修飾の検査は維持）。`/tmp/opencode/atok-down-fix-20261030-01/green-03.log` で新fixture成功。coderの初回全回帰はdetail helper安全検査で多数失敗し、scratch権限の影響が疑われるため安全検査を緩めず再実行を依頼。最終全回帰・実GUIは未完了。
- coderがscratchをmode 700にして再実行し、Debug **197/197 PASS**（`/tmp/opencode/atok-down-key-coder-20261030-01/debug-ctest-02.log`）。旧real LE用試験の「↓は候補移動」を除き、↑の候補移動およびページ移動・候補クリックの検査は保持。real LE用の↑検査は今回のCTestで実行されていない。親独立全Debug／ASan/UBSanを再実行中。実GUI・再割当は未確認。
- 親独立Docker Debug／ASan・UBSan全回帰とも **197/197 PASS**（`/tmp/opencode/atok-down-fix-20261030-01/{parent-debug-02.log,parent-sanitize-02.log}`）。初回はtmpfs容量不足でASanビルドが停止し、Debugログも途中で切れたため、過去の不要な自分の一時buildだけを削除して再実行した。証跡ログは保持。隔離実LEでのKEY機能調査は修正前workerの直接観測であり、修正後addonを経由した実GUI成功とはしない。commit・実機導入は未実施。
- **利用者実GUI確認（commit `4fc4eb7`）**: 複数文節の候補一覧表示中、↓で部分確定・Shift+↓で1音確定・↑の操作はいずれもOK。PageUp／PageDownは候補一覧表示中には無反応、候補一覧非表示時は動くと報告。利用者設定上、PageUpは末尾1文字確定、PageDownは先頭1文字確定とのこと。候補クリックの結果、アプリ・入力経路および過去のPage動作は未報告。Pageキー経路を別途調査中で、製品の正式名称・工場設定を未確認のまま断定しない。
- 追加報告で候補クリックも正しく動作すると確認。前項の候補クリック未報告を訂正する。
- **Pageキーの限定調査**: 管理外 `investigation/atok-page-key-routing-20261030-01/FINDINGS.md`。候補一覧表示中の無修飾PageUp／PageDownはaddonが候補ページ移動のLOOKUP 6／7へ変換、1ページしかない場合はページ移動自体が行われずキーが消費される。候補一覧非表示時はKEY配送。隔離実LEでKEYを直接送ると一覧表示／非表示いずれでもPageUpは末尾1文字、PageDownは先頭1文字確定となり純正helpと整合した。LOOKUP 6／7は候補ページ操作でCOMMITしない。Pageキー横取りは旧実装から存在し、直前の↓修正による新規回帰ではない。利用者の「各々」はfactory storeで再現できず、向きの確認は別語で行った。修正・実GUI設定変更はしていない。
- 利用者がPageキーをATOKへ透過する修正を承認。親が表示中PageUp／PageDown、表示中Shift+PageUp、非表示PageDownをKEYとして送るsynthetic FE fixtureを追加し、現HEADでは `page_routing` がLOOKUP変換でREDとなることを `/tmp/opencode/atok-page-fix-20261030-01/red.log` で確認。候補リスト上のページ操作・クリックは維持し、実装をcoderへ委譲中。実GUI設定変更・実装完了・commitはまだ行っていない。
- Pageキーの横取りを除去した後、候補リストのnext／prev・LOOKUP 6／7・busy中重複拒否・ページ境界・stale clickの合成検査を維持。親独立Docker Debug／ASan・UBSan全CTestはそれぞれ **198/198 PASS**（`/tmp/opencode/atok-page-fix-20261030-01/{parent-debug.log,parent-sanitize.log}`）。実GUIでのPageキーや画面上のページ操作は未確認。commit・push・実機導入は行っていない。
- 利用者からcommit `8dbad13`について「動いてます」と実機確認報告を受領。アプリ・入力経路や画面上のページ操作の個別結果は未報告。続けて他のキーへの対応を依頼された。
- 利用者は、Homeによる解説とEndによる同音語用例を統合タブ化した現在の実装について、純正Linux版で同時表示されるのか、通常の表示経路で通知が発生するのか質問。統合タブはアドオン側の設計であり、純正UIの同時表示や、任意のHome操作で通知が出ることの証明ではない。残キーの調査後、状態・設定別のLE通知／本文取得と純正UI側の条件を区別して調査する。現時点では未確認。
- 並行調査 `investigation/atok-linux-explain-homonym-coexistence-20261030-01/FINDINGS.md`: 隔離fresh storeの校正指摘「おめにかかっていただく」→Space→Homeで0x87本文／SHOW通知とq25のvisible=1・7行を観測。指摘のない「つ」→Space→Homeおよび解説表示「しない」では解説通知なし。Homeは無条件の解説表示キーではないが、条件付きの標準通知経路は実在する。
- 同一session／preeditでHome→Endは解説cache可視を保ちつつ電子辞典8c SHOWを観測。End→Homeは8c HIDE後に解説を出すため順序差あり。今回の校正語では電子辞典本文がなく、同音語88 SHOWも観測していない。純正UIは解説・用例・辞典に別window objectを持つが、実際の2窓同時表示は未検証。現addonはHomeを固定判定せず通知後にq25を読む。End PAGEを全タブへ写像するのはaddon独自で、detailDisplayed_がない解説単独時は巡回しない。実GUI・両本文が揃う語・再割当は未確認。
- 利用者の「他のキーにも同様の現象があるか」との質問に対し、管理外 `investigation/atok-fixed-key-interception-audit-20261030-01/FINDINGS.md` でHEAD `4fc4eb7`の経路と合成FEを調査。Pageキー以外では候補一覧表示中の無修飾↑をLOOKUP 5へ固定変換し、ATOKのキー再割当と衝突し得る。また`mapKey`未対応のInsert等はLEへKEY送信されずアプリへ返る経路があり、純正helpのInsert取消に影響し得る。↑の純正実LE対照、Insertの実GUI、ATOK再割当やfrontend設定は未確認。busy時の安全検査を緩めず、Page以外のキーは今回変更していない。

### 2026-10-30 「たいしょう」候補窓なし同音語用例（調査のみ）

- 通知方式ならSpace1回・候補窓なしで取得できないかとの利用者質問に対し、管理外 `investigation/atok-taishou-hidden-homonym-20261030-01/FINDINGS.md` で現worker `81f2c08e…` と隔離fresh store実LEを対照。Space1回のsnapshotはtotal／ordinal／page_countが0、Endは電子辞典familyのSHOWを出したが同音語SHOW／本文は観測されず、GET_DETAILは空、ENSUREはE_STATE。自動待機相当のSTATEも通知なし。
- positive controlではSpace2回で候補一覧を開くと同音語SHOWと本文を取得。今回の工場store条件では通知方式単独でpage0の同音語本文を得る口は確認できなかった。通知schema3は操作情報であり本文を運ばない。純正表示設定・非公開経路など未検証のため全経路の不存在とは断定しない。ordinal捏造・安全検査撤去・設定変更はしていない。先に内部span照会を行ったrunでは後続EndがSHOWでなくPAGEとなる副作用も観測した。

### 2026-11-05 単漢字候補の同音語結線とoptional通知malformed耐性

- 管理外調査 `../atok-homonym-identity-20261105-01/FINDINGS.md`／`ID-SPACE-FINDINGS.md`。従来は候補表示文字列とgroup見出しの全文一致だけで結線していたため、「とる→取」「かえる→帰」のような単漢字／語頭形候補では不一致。実LEは候補別HomonymIDをpage `0x81101003` の `ints[10+i]`、entry別HomonymIDをgroup `0x88100003` の `ints[5+T+i]` に出していた。
- adapterは両ID列とgroup到着時の `page_revision` を保持。`atok_adapter_homonym_pair()` は候補ID非zero・同一page generation・group内ちょうど1件の場合だけ結線し、0件／重複／旧generation／ID0は拒否。workerはID結線を優先し従来の全文一致をfallbackにする。schema 1/2ともtitle/bodyは送信entry内の結線entryそのものとし、Fcitxのselected検査を満たす。ordinal・generation・visible gate・`T>16` kind=2・wire上限・surrogate・FE世代検査等は維持。
- fresh store実LE（networkなし・製品mount RO・UID1000）で `toru` と `kaeru` のID集合が候補／group間で対応し、`check_homonym_group.py` のkind=1・entry所属・後続group検査に合格。`taishou 対象` の既存positive caseも維持。残るharness不一致は `moved` が候補にあるgroup見出しを前提とする点、および10件以上要求と3件caseの不整合。実行証跡 `../atok-homonym-identity-20261105-01/real-{toru,kaeru,taishou}/`。
- 新規C32／ASan/UBSan `test_homonym_identity.c` とC32 worker fixture追加。`test_adapter.sh`・`test_wire.sh`・`test_readonly_fop.sh`・`make worker`・`tests/ipc/check_worker.py` はDockerで成功。変更前HEAD `eb35c0a` でも `test_adapter.sh` は失敗しており、古いmalformed期待をdocs準拠（nonfatal、cache失効、再Showで復旧）へ更新。`make test` のGTK2 staging欠落、nativeunit passwd未mount、check-ipc docker.sock未mount、auditの既存Unapprovedは環境／既存要因として区別。
- `0x88100003` の識別済みoptional notificationのmalformed payloadは旧homonym cacheを失効しadapterから0を返す。部分適用なし。未知命令・callback構造不正・必須入力経路のfail-fastは維持。`ATOK_HOMONYM_DIAG=1` の時だけ本文・候補語・入力を含まない固定reasonをstderrへ出す。callback contextから安全に入力contextへ紐付くFcitx通知APIを確認できず、画面通知は未実装。`tools/docker/check.sh` は既存 `test-kana-baseline` のASan `DEADLYSIGNAL` で全suite未完了。別途adapter／host fixtureのC32 `-Wall -Wextra -Werror -fsyntax-only` と `git diff --check` は成功。
- 未確認: core側のHomonymID採番・一意性・page再生成後の再利用規則、実GUI（native Wayland／XWayland・KWin・Fcitx5）表示、利用者storeでの `▶` とworker終了有無。実LE確認は隔離fresh storeに限り、実GUI成功とは扱わない。commit・導入なし。

### 2026-11-05 CMakeテスト定義の共通化（レビュー項5）

- `CMakeLists.txt` のEngine系テスト11 targetを、共通ソースリスト `ATOK_ENGINE_TEST_SOURCES` と `atok_add_engine_test()` に集約。各テスト固有のcompile definitions（installed定義、test asset path、self-capturing detail viewer）、link、compile options、`EXTRA_SOURCES` は呼出側に残した。object libraryへの一本化は行っていない。
- detail/ビューア系テストは `ATOK_DETAIL_TEST_SOURCES` と `atok_add_detail_test()` に集約。`UNDEBUG`、offscreen/timeoutのCTest登録、Qt link、`ATOK_DETAIL_VIEWER_DEFINITIONS`、`ATOK_DETAIL_KWIN_PLACEMENT` 時のqrc、`ATOK_DETAIL_VIEWER_TESTING` の有無を呼出引数で明示した。CTestの登録名・引数・プロパティ・登録順は変更していない。将来のEngine追加cppは `ATOK_ENGINE_TEST_SOURCES`、viewer parser追加cppは `ATOK_DETAIL_TEST_SOURCES` へ1か所追加で各テストへ配線できる。
- 製品C／C++コード、テストassertion、`docs/HANDOFF.md` は変更していない。`tests/unit/test_installed_gtk2_package.py` の旧`/opt`ヘルプ期待を`/usr/share/doc/atokx3`へ修正した既存作業は保持した。
- 変更前baselineは親記録のDebug／ASan・UBSan各228/228、`make test`、help 22件、read-only FOP、native store、probe/IPC、KWin・layer-shell production build成功を前提とした。今回の指示により本体ビルド・テスト実行は行わず、独立scratchのconfigureと生成metadata比較に限定した。
- 検証条件: image `atok-x3-fcitx5:detail-layer-qt6`、source `/work` read-only、scratch `/evidence`（root 0755）、UID 1000、networkなし、root read-only、`/tmp` tmpfs exec。Debugは `-DCMAKE_BUILD_TYPE=Debug -DATOK_BUILD_DETAIL_VIEWER=ON`、sanitizerは追加で `-DATOK_SANITIZE=ON`。KWin・layer-shellは両option ONで、旧`HEAD`の`CMakeLists.txt`（`orig-src`、git archive）と新定義を同一条件でconfigureして比較した。
- 結果（`refactor-metadata-comparison.log`）: Debug／sanitizeとも **228 tests** のadd_test名・コマンド・引数・CTestプロパティがbaselineと一致し、**56 target** の`flags.make`と`link.txt`が全一致。viewer OFFの既定構成も旧新比較で **212 tests／38 target** が全一致。KWin・layer-shell・tests ONの旧新比較は **235 tests／66 target** が全一致。親`baseline-layer`のproduction 6 targetもflags/link全一致。未ビルドscratchの`ctest --show-only=json-v1`は実行ファイル未生成のためcommandを省略するので、command/property比較は生成済み`CTestTestfile.cmake`で行った。
- 失敗・環境要因: 初回Qt baselineはscratch root 0775を`safeExecutable`が拒否して失敗した。scratch rootを0755に修正後は全成功し、安全検査は緩めていない。既存`tools/audit_repository.py --working-tree`は5ファイルをUnapprovedとして失敗する既知状態のままで、今回変更なし。auditはbaseline成功判定に含めていない。
- 証跡: `/tmp/opencode/atok-refactor-review-20261105-01/` の `baseline-*`（親baseline）、`refactor-check-{debug,sanitize,default-orig,default-new,layer-orig,layer-new}-configure.log`、`refactor-check-{debug,sanitize}-target-flags.json`、`refactor-compare-metadata.py`、`refactor-metadata-comparison.log`。commit・push・host設定変更は行っていない。

### 2026-11-05 Engine reply分離と詳細状態の構造化（レビュー項1・6）

- `Engine::reply()` を固定の仲裁順だけを持つ約40行のdispatcherにし、分岐本体を挙動そのまま `src/fcitx5/engine_reply_detail.cpp`（audio chunk／current span／settings probe／settings query／dictionary availability／ensure／get detail／query dictionaries／search dictionary）と `src/fcitx5/engine_reply_input.cpp`（prediction／通常input・state）へ移した。仲裁順（QueryExplain→QueryPrediction→AudioChunk→QueryCurrentSpan→detailSettingsProbe→detailSettingsQuery→QueryDictionaryAvailability→EnsureDetail→GetDetail→QueryDictionaries→SearchDictionary→input/state）、AuxServiceの先頭処理、失敗判定順、session／epoch／generation／role／DONEの成功条件、stale guard、初期値・clear境界、呼出順、ログ文字列は変更していない。
- 詳細系の純粋な述語・payload生成／復号と `LookupWord`／`LookupList` は新規internal header `src/fcitx5/engine_internal_helpers.h`（`namespace atok::detail_internal`、header-inline）へ集約し3 TUで共有した。ルールの二重実装は作っていない。
- 状態は `engine.h` のnested structへ1対1で改名した: `DetailFetchState detailFetch_`、`DetailDisplayState detailDisplay_`、`DetailSelectionState detailSelection_`、`DetailSettingsState detailSettings_`（旧`detailSettingsAvailable_`は`available`として内包）、`DictionaryAvailabilityState dictionaryAvailability_`、`DictionarySearchState dictionarySearch_`、`PredictionState prediction_`。field名・初期値は機械的に維持し、単一の巨大`detailState`や重複memberは作っていない。共有`latestSnapshot_`は移動していない。`clearDetailFetch`は表示済み本文を消さない既存境界のまま。
- 分割中に見つけた等価性の破損は修正済み: dispatcherに残っていた`auxService_->onReply(q,r)`を`handleInputReply`先頭へ戻し、新TUの`LookupList`と`using namespace detail_internal`を補った。`detail_save_engine`系のAuxService routingはこれで復旧した。
- `CMakeLists.txt`は`atokx3`のMODULE sourcesと`ATOK_ENGINE_TEST_SOURCES`へ新2 cppを追加しただけ。他のCMake整理（レビュー項5）には触れていない。
- 検証（image `atok-x3-fcitx5:detail-layer-qt6`、source `/work` read-only、scratch `/evidence`、UID 1000、networkなし、root read-only、`/tmp` tmpfs exec、`/tmp/opencode` writable）:
  - Debug configure／build成功（`engine-debug-configure.log`、`engine-debug-build-all.log`、228 targets）。
  - Debug全CTest **227/228 PASS**（`engine-debug-ctest-full.log`）。唯一の失敗`fcitx_installed_help_menu_missing`はEngine変更と無関係のfixture競合。`-j2`で`fcitx_installed_help_menu`（108）と同時実行すると109が必ず失敗し、直列では2/2 PASS（`help-menu-race-debug.log`）。親baseline-debugの同じバイナリでも108並走時に109が3/3失敗（`baseline-help-menu-1.log`、`baseline-help-missing-1.log`）。両テストは`/tmp/opencode/atokx3-help-opener`を共有し、108が作成中の固定pathを109が「不在」前提で検査するため。
  - Engine重点回帰 **113/113 PASS**（prediction／correction／down／page／window_actions／detail_save／detail_engine／electronic_real／detail_lifetime、`engine-debug-ctest-focused-03.log`）。
  - ASan build（`-DATOK_SANITIZE=ON`）と`test_detail_engine`のビルド成功（`engine-sanitize-build.log`）。

#### `detail_engine_audio_navigation` 既存のASan間欠失敗（調査のみ、製品コード変更なし）

- 現象: ASanで`test_detail_engine --audio-navigation`が間欠的に`no structured detail delivered to helper before deadline`（`tests/fcitx5/test_detail_engine.cpp:768`）でabortする。今回の分割前から存在し、親baseline-sanitizeでも再現（`cmake-phase-sanitize-audio-repeat.log`、3回目2.75秒）。今回のASan実測は**15/20 PASS・5/20 FAIL**（`audio-navigation-sanitize-repeat.log`、`asan-run-*.log`）。失敗は全て同じdeadlineメッセージで、ASan／UBSanの診断は出ていない。Debugは**30/30 PASS**。
- 経路: このfixtureは初期KEYから2.5秒以内に、初期詳細表示と、helperが返す逆方向`navigate`に対する解決済み表示の両方を要求する。初期表示はnativeの1.5秒quiet reservation（`kNativeSelectionDelayUsec`）＋先頭4MiB音声64 chunkの送出。helperは`dictionary-body-A`を見て`navigate` frameを1 byteずつ書き（`test_detail_engine.cpp:140`付近）、engineは`detail_bridge.cpp`の`readAvailable`／`drainFrames`で受けて電子辞典を引き、`navigationResult()`が2回目の4MiB音声64 chunkを`queueAudio`で先に送ってから`navigation`display frameを送る。したがって`displayed`判定に必要な`navigation-resolved-body`は2回目の4MiB送出完了後にしかhelperへ届かない。
- 実測trace（`audio-trace-1.log`）: activate 4378993395µs、初期`display` 4381127788µs（+2.13秒）、直後に`nav_issued`、`nav_reply`／`nav_hit`の直後（activate+約2.6秒）にdeadline。1.5秒quiet＋2回の4MiB base64／FIFO／captureが直列し、ASanでは各4MiBが約0.4〜0.5秒。2.5秒予算がほぼ境界で、10ms周期のtimerが2.5秒を跨いだ最初のtickで`!displayed`を見ると失敗する。製品側の非決定要因ではなく、**テストの同期・予算不足**。
- 改善案（実装はしない。assertion／timeoutを弱めない）:
  1. 推奨: navigation phaseに独立のdeadlineを与える。既存の`readyPipe`／`gatePipe`と同様に、mock workerがnavigate照会を受けた時点で親へ1 byte通知し、テストはそれを受けて`ready=now`（別変数`navReady`）へ再設定する。初期表示は従来どおり2.5秒、navigate解決も2.5秒で検査でき、意味を弱めない。
  2. 次点: helperの逆方向frameを1 byteずつではなく、先頭数byteだけ分割し残りを1回の`send`にする（nonblocking readerの分割受信は維持）。約250回のevent-loop turnを削減できるが、4MiB本体のコストは残る。
  3. 非推奨: このfixtureだけtimeoutを4.5秒へ延ばす／音声を縮小する。既存の4MiB・2.5秒の検査意図を弱めるため、親の判断なしには行わない。
- 切り分け: 製品コード・テスト・timeoutは変更していない。ASan全成功としては記録しない。

- 未確認: 親独立のDebug／ASan全回帰、`make test`、KWin／layer-shell本番build、実GUI（native Wayland／XWayland）での入力・表示。ASanは全228件を分割後に完走しておらず、`test_detail_engine`に限定した確認のみ。
- 変更は未commit・未push。`AGENTS.md`削除、`docs/HANDOFF.md`、`docs/evidence/REPORT.md`、`tests/unit/test_installed_gtk2_package.py`の既存変更は保持。証跡は `/tmp/opencode/atok-engine-split-20261105-01/`。

#### 追記（2026-11-05）レビュー指摘の型修正と音声fixture改修の取り下げ

- 親レビューで `DetailFetchState::ticket` が旧 `uint64_t detailTicket_` に対し `uint32_t` へ狭まっていたことを指摘され、`uint64_t` へ復元した（`Request::auxTag` と同幅）。全状態fieldの型・初期値・寿命を旧 `engine.h` と一対一照合し、他のnarrowingは無し。`compositionGeneration_`／`detailDisplay_.contextGeneration`／`detailSettings_.generation` 等は旧型のまま。`queryTimer` はstruct内へ移動したが、`~Engine` が `clearDetailFetch()` で先に無効化し、event loopはEngineより長命のため寿命変更なし。
- 音声navigationの段階同期改修（初回detail確認→明示navigate解放→worker受信通知→独立deadline）は試作し `tests/fcitx5/test_detail_engine.cpp` に一時適用して反復したが、利用者方針（リファクタ新規回帰でない残件は深追いせず大局へ進む）により**取り下げ**、同ファイルは開始時の未変更状態へ戻した。試作差分は `/tmp/opencode/atok-engine-split-20261105-01/test-sync-withdraw.patch` に保持。製品コードへのタイミング対策・IPC自動replay・timeout延長は行っていない。
- これにより確定差分はEngine分離（`engine.cpp`／`engine.h`／`engine_reply_detail.cpp`／`engine_reply_input.cpp`／`engine_internal_helpers.h`／`CMakeLists.txt`）とticket型修正のみ。ASan音声navigationの断続失敗は、変更前同一ソース／親 `baseline-sanitize` でも再現する未修正の既存flakeとして `docs/backlog.md` の DETAIL-002 に残す。
- 参考: 修正前の直列Debug全CTestは **228/228 PASS**（`engine-debug-ctest-full-sequential.log`、307.60秒）。`-j4` の227/228は `fcitx_installed_help_menu_missing` がヘルプfixtureの固定pathを共有する並走競合で、baselineバイナリでも再現する。Debug重点回帰は **113/113 PASS**（`engine-debug-ctest-focused-03.log`）。

### 2026-11-05 詳細ビューア message の parse／prepare／apply 分離（レビュー項3）

- 対象は `src/detail/viewer.cpp` の `Viewer::message()` のみ。Engine、worker、音声fixture、HANDOFF、README、時間切れ既存flakeの修復には触れていない。
- 新規 `src/detail/detail_message.h`／`src/detail/detail_message.cpp` を追加し、JSON envelope・identity・scope・各actionの構造検証をwidget非依存の純粋関数 `parseDetailMessage()` へ分離した。返す型は `DetailMessage`／`MessageIdentity`／`ParsedDictionary`／`ParsedSection`／`ParsedLine` の値型で、受信 `QJsonObject` へのポインタやwidget参照は保持しない。
- parseは次を検証する: action／version／identityのsession・contextGeneration・compositionGeneration・ordinal、targetKind、dictionaryId、scope、token、format、kind／heading、dictionaries件数（1〜11）、entryのid／name／body、重複id、resources（既存の型・key・format・base64・集約上限）、homonym sections（`ATOK_HOMONYM_MAX` 以下・heading／body・集約上限）、explain lines（1〜16・type・text／spans同長・0/1・surrogate対）、identityDictionaryの存在。hide／stop-audio／audio-chunk／next／select／navigationのaction固有構造も同じparserで検証する。
- `Viewer::prepareDisplay()` は、検証済みの値から全タブのHTML・復号画像・コピー領域・音声をローカル `PreparedDisplay` に構築する。resourceへの音声chunk添付条件、`atok`描画、broken image差し替え、plain／explain／homonym sectionsの生成順は既存条件のまま。失敗時は表示状態・widget・音声状態を変更しない。
- `Viewer::applyDisplay()` が世代／tombstone／context／scope所有権を判定し、成功時だけdetailTabs_／explainTabs_、display*、generation*、`renderSerial_`、タブwidget、タイトル、本文を原子的に更新する。hide／stop-audio／audio-chunk／next／selectは個別の `apply*` が担当し、`rejectMessage()` が拒否時の音声停止・hideを一元化する。
- 不変条件は維持: 旧scopeなしframe、新scope detail／explain、hide／select／navigation／audio全形式、scope別tombstone、stale no-op、context切替時のclear、layer-shell unavailable、first-show gate、表示中更新でraiseしないこと、拒否時の音声停止とhide、全体検証成功前に部分適用しないこと、診断文言。既存assertの削除・弱化・skip・timeout延長は行っていない。
- CMake: productionの `ATOK_DETAIL_VIEWER_SOURCES` に `detail_message.cpp` を追加。`ATOK_DETAIL_TEST_SOURCES` はQt非依存modelテストと共用のため変更せず、viewer専用 `ATOK_DETAIL_VIEWER_TEST_SOURCES` を新設し、`atok_add_detail_test(... VIEWER)` でviewer.cppをincludeする15 targetへ配線した。CTest登録名・引数・プロパティ・順序は変更していない。
- 変更ファイル: `src/detail/detail_message.h`（新規）、`src/detail/detail_message.cpp`（新規）、`src/detail/viewer.cpp`、`CMakeLists.txt`。既存の未commit変更（Engine分離、CMake helper整理、`tests/unit/test_installed_gtk2_package.py`、HANDOFF等）は保持。
- 検証（image `atok-x3-fcitx5:detail-layer-qt6`、source `/work` read-only、scratch `/evidence`、UID 1000、networkなし、root read-only、`/tmp` tmpfs exec）:
  - Debug configure／build成功（`configure-viewer-msg-split.log`、`build-viewer-msg-split.log`）。CTest #1〜#31 **31/31 PASS**（`ctest-viewer-msg-split.log`）。
  - KWin placement・layer-shell ONのDebug configure／build成功（`configure-viewer-msg-split-layer.log`、`build-viewer-msg-split-layer.log`）。#1〜#38（model／viewer／audio／explain／select／markup／native layout／dictionary tabs／layer shell／placement viewer／viewer paneを含む）**38/38 PASS**（`ctest-viewer-msg-split-layer.log`）。
  - 音声testは変更していない。ASan/UBSanのviewer単独再実行は親の独立回帰に委ねた。
- 親の固定engine-source独立Docker直列全回帰: Debug **228/228 PASS**（314.11秒、`engine-phase-debug-ctest.log`）、ASan/UBSan **227/228**（335.64秒、`engine-phase-sanitize-ctest.log`）。唯一の失敗は `detail_engine_audio_navigation` の既知 `no structured detail delivered to helper before deadline` で、変更前同一バイナリでも再現済み（DETAIL-002）。ASan／UBSanの診断出力はなく、ユーザー方針どおり反復・flake修正は行わず、Engine段階の新規回帰なしとして扱う。
- 未確認: 実GUI（native Wayland／XWayland・KWin・Fcitx5）での表示操作、`make test`、ASan/UBSanでのviewer全target再実行、commit・push。コンテナ内CTest成功を実GUIの成功とは扱わない。

#### 追記（2026-11-05）親差分レビュー指摘2点の意味保存修正

- display tokenの検証を旧viewerと同じ「stringかつ非空」に戻した。`detail_message.cpp` の `parseDisplay` にあった独自の `boundedString(token,1024,1024)` を削除した。フレーム全体は従来どおり `FrameReader` の262144 byte上限に従う。audio chunkの`requestToken`／`token`の既存上限は変更していない。
- explain linesのUTF-16 surrogate pairについて、両unitのunderline flag一致検査 `spans[unit+1] != spans[unit]` をparserのline検証へ戻した。不一致はメッセージ全体の拒否となり、旧`render`ループ内の検査と同じ結果になる。既存assertは削除・弱化・skip・timeout延長していない。
- `tests/unit/test_explain_viewer.cpp` へ小さな確認2ケースを追加: 2048 unitのdisplay tokenが受理されること、surrogate pairのspansが`01`で不一致ならframeが拒否されること。
- 再検証（image `atok-x3-fcitx5:detail-layer-qt6`、同じ隔離条件）:
  - Debug viewer重点 #1〜#31 **31/31 PASS**（`build-viewer-msg-split-fix.log`、`ctest-viewer-msg-split-fix.log`）。
  - KWin placement・layer-shell ON #1〜#38 **38/38 PASS**（`build-viewer-msg-split-layer-fix.log`、`ctest-viewer-msg-split-layer-fix.log`）。
- 移設差分を旧`Viewer::message()`と再照合し、token以外の独自長制限追加がないこと、lineのflag／surrogate検査、resources／sections／linesの上限、identity／scope／世代判定の条件が保存されていることを確認した。コードは再固定済みで未commit・未push。

### 2026-11-05 worker電子辞典処理の独立TU化（レビュー項2）

- `src/worker/main.c` から電子辞典のidentity／本文応答／検索／markup資源収集を新規 `src/worker/worker_dictionary.c`／`.h` へ分離した。`.c`のunity includeや行移動だけの分割ではなく、productionと全関連unit testで同じ独立TUをリンクする。
- 依存APIは `worker_dictionary_ops` に限定した。mainが所有する `ordinary_session`、hidden ensure判定、`detail_state_hash`、`ensure_detail`、page0 ensureの出力抑止、wire text検証／比較／複製、title復旧、rawdic decode、profile読出し、UTF-8変換、request id、電子辞典診断、`put_text`、`send_message`、audio chunk送出の17フックだけを明示的に渡す。モジュールはmainのstatic状態へ直接触れず、role／permission／readonly／peer UID／generation／schema／相関検査の判断を持たない。
- mainに残したのはdispatchのrole別認可、readonly開始／終了、native store capability、schema検査、`ensure_detail`、詳細表示、AUX設定、prediction／explain、起動／peer検証。電子辞典の公開entryは薄いbridgeのみで、既存testが見る `dictionary_reply`／`dictionary_reply_version`／`dictionary_search_reply`／`dictionary_search_reply_version`／`query_availability`／`current_span_reply`／`build_edict_order`／`collect_resource_keys` の名前とシグネチャを維持した。
- モジュールが所有する状態: `dictionary_identity`（initial metadata path、hash、published mask）、辞典queryの出力抑止flag、resource batching、provider順序、音声資源の集約。mainの`output()`はモジュールの `worker_dictionary_query_active()`／`note_output()` を参照し、query中のCOMMIT／FORWARDを従来どおり破棄してqueryをfail closedにする。
- 維持した性質: prepare→select→body取得→original path復元→ensureの順序、metadata reorder前のidentity pin、disabled slotをlinkableにしないpublished mask、raw resourceのreadonly＋出力抑止transaction、batch call上限／decode上限／96KiB集約budget／4MiB音声上限、schema 1と2のbyte列、chargeされるdiagnostics文言。test fixture用に `rawdic_decode_reply`／`atok_electronic_title_read` のmacro差し替えがmain側のbridgeで従来どおり効くよう、decodeとtitle復旧はops経由にした。
- 変更ファイル: `src/worker/main.c`（2828→1938行）、`src/worker/worker_dictionary.c`（新規）、`src/worker/worker_dictionary.h`（新規）、`tests/unit/test_readonly_fop.sh`（worker系15 linkへ新TU追加）、`tools/build_worker.sh`（新TU追加）。既存の未commit変更（Engine分離、CMake helper整理、viewer分離、`tests/unit/test_explain_viewer.cpp`、`tests/unit/test_installed_gtk2_package.py`、HANDOFF等）は保持。製品資産・IIIMF headerのrepoコピー、fresh storeの外部接続、commit／push／host設定変更は行っていない。
- Docker検証（image `atok-x3-test:bookworm`、UID 1000、networkなし、cap-drop ALL、no-new-privileges、`/iiimf` RO、`tools/probe/passwd`→`/etc/passwd` RO、scratch `/tmp/opencode/atok-refactor-review-20261105-01`→`/evidence` RW、独立 `worker-source`）:
  - `tools/build_worker.sh`: 成功。`atok-worker` は ELF 32-bit LSB i386、debug_info付き（`worker-dict-build.log`、`worker-dict-final.log`）。
  - `tests/unit/test_readonly_fop.sh`: 全件EXIT 0。readonly FOP／guard failures／worker scope／native GUI scope／bitmask／edict／dicset／abbrev／detail worker／homonym group・identity／detail・prediction・explain dispatch／electronic empty host／audio chunks／electronic order／availabilityを含む（`worker-dict-readonly.log`）。
  - `tests/unit/test_native_store.sh`: PASS（`worker-dict-native-store.log`）。
  - `make test CC='gcc -fno-pie -no-pie'`: EXIT 0。kana baseline、dicset profile、native worker port／generation、adapter／wire、aux wire、no-settings guard、lifecycle／handoff diagnostics、electronic detail report、repository audit、installer main port、installed GTK2 package／launcherがOK（`worker-dict-make-test.log`）。
  - 補助ASan/UBSan（C32）: `test_electronic_collection`、`test_readonly_worker_scope`、`test_native_gui_scope`、`test_electronic_availability` はPASS。`test_electronic_order`／`test_audio_chunks` はASanリンク時に未使用のops tableが保持されfixture側の未定義symbolでlinkできず未実施（通常C32実行はPASS）。既存testのtimeout／assert／skipは変更していない。
- 親の固定viewer-source独立Docker全CTest: Debug **228/228 PASS**（305.64秒、`viewer-phase-debug-ctest.log`）、ASan/UBSan **228/228 PASS**（324.51秒、`viewer-phase-sanitize-ctest.log`）。今回のviewer phaseでは音声flakeも成功したが、DETAIL-002は未修正のままbacklogに残す。
- 未確認: 実LE（atokx3core.so）を用いたbuild／CLI／実GUI入力、実ホームstore接続、worker全pathのASan/UBSan完走。実LE検証は親がfresh store隔離runnerの既存条件（network無効・製品mount RO・fresh store）で行う。コンテナ内C32試験成功を実GUI入力成功とは扱わない。


### 2026-11-05 文書を現行仕様と開発履歴に分離（レビュー項6）

- `README.md`を「概要／対応範囲／リポジトリ構成／導入・build／試験／参照先／ライセンス」の入口へ整理した。過去の時系列記録は内容を欠落させず`docs/history/readme-2026-11-05.md`へ全文保存し、移動に伴うリポジトリ内相対リンクだけを`docs/history/`から解決できる形へ調整した。旧`docs/architecture.md`（初期headless試作の説明）も`docs/history/architecture-headless-2026-11-05.md`へ全文保存した。
- 新規`docs/current-spec.md`に、現行機能、互換性維持範囲（IPC framing v3、snapshot schema 1/2/3、viewer schema 1とscopeなし旧形式、worker辞典schema 1/2、予測・解説schema）、安全境界、確認済み／未確認を要約した。詳細protocol、設定実測、実機手順は既存専門文書を参照し、全文を重複させない。同音語グループ20件上限はconnector-local safetyであり製品仕様上限ではないと明記した。
- `docs/architecture.md`を現行実装へ更新した。64bit Fcitx addon／nonblocking `AsyncClient`／32bit worker／host adapter／独立`worker_dictionary`／Qt viewerのparse→prepare→apply／純正GTK2 PropertyAux・DicUT role／KWin・LayerShell配置／明示クリック音声の構成と、Engine・worker・viewer・adapterの状態所有を記載した。詳細取得中と表示済みの状態を分ける既存不変条件、detail/explain scopeの独立、role/readonly/peer UID/schema検査を緩めない境界を明記した。
- `docs/HANDOFF.md`は先頭に「現在の参照先／今回段階／確認済み／未確認」の短い案内だけを追加し、既存の時系列本文は全保持した。`docs/history/README.md`を履歴の入口とし、現行文書との役割を対応付けた。
- 文書検査（Docker `atok-x3-test:bookworm`、source read-only、networkなし、UID 1000、`/tmp` tmpfs exec）:
  - `test_handoff_diagnostics.py` 1/1 PASS（`unit-test_handoff_diagnostics.py.log`）。
  - `test_detail_placement_contract.py` 3件中2 PASS・1 skip（Node fixtureはprobe-test imageで別実行、`unit-test_detail_placement_contract.py.log`）。
  - `test_electronic_detail_report_commit.py` 3/3 PASS（`unit-test_electronic_detail_report_commit.py.log`）。
  - リポジトリ内Markdownの相対リンク／見出しanchor検査は、既知の既存履歴1件だけをallow指定して69ファイル・139リンクで欠落0（`link-check.log`）。`docs/evidence/REPORT.md`の6564行目（`detail-window-desktop-test.md`）は今回の変更前からある壊れた相対リンクで、追記専用方針のため修正していない。新規追記分のリンクは実在ファイルを指す。
  - `tools/audit_repository.py --working-tree`は既存5ファイル（`tests/probe/test_kwin_panel_observer.js`、`tools/docker/Dockerfile.kwin-isolated`、`tools/probe/CMakeLists.txt`、`tools/probe/kwin_panel_move_once.js`、`tools/probe/kwin_panel_observer.js`）のUnapprovedだけでEXIT 1（`audit-working-tree.log`）。今回の文書追加による新規Unapprovedはない。baseline成功判定には含めない。
- parent worker固定ソースの確定結果: readonly FOP全件、native store、`make test`（非PIE）、help 22件が成功（`parent-worker-readonly.log`、`parent-worker-native-store.log`、`parent-worker-make-test.log`、`parent-worker-help.log`）。`make probe check-ipc check-probe`もEXIT 0（`parent-worker-real-cli.log`）で、選択23例、probe 24例、AUX 14例、反復20回、2 session、権限・保存の検査が成功した。唯一のSKIPはbaselineと同じ「unattested bind-store case: external connector-stores is absent/read-only」。network無効・製品RO・fresh storeの条件を維持し、実GUI成功とは扱わない。
- production addon/viewerの最終固定build: `BUILD_TESTING=OFF`、Debug、`ATOK_BUILD_DETAIL_VIEWER=ON`、`ATOK_DETAIL_LAYER_SHELL=ON`、`ATOK_DETAIL_KWIN_PLACEMENT=ON`でconfigure／build成功（`final-layer-configure.log`、`final-layer-build.log`）。
- Engine段階Debug 228/228、ASan/UBSan 227/228（既存DETAIL-002のみ）、viewer段階Debug／ASan各228/228、worker C32のreadonly FOP／native store／`make test`／build成功は既存の本節前段記録を維持する。新規回帰と既存flakeを区別し、ASanの既知audio navigation失敗を成功へ読み替えない。
- 未確認・残件: 今回リファクタ後の実GUI（native Wayland／XWayland、KWin、実Fcitx5、実アプリ）、実ホームstore接続、worker全pathのASan/UBSan完走。worker補助ASanの`test_electronic_order`／`test_audio_chunks`はリンク未解決で未実施。DETAIL-002は未修正。製品コード・IPC schema・旧viewer scopeなし形式は今回変更していない。
- 変更: `README.md`、`docs/current-spec.md`（新規）、`docs/architecture.md`、`docs/history/README.md`・`docs/history/readme-2026-11-05.md`・`docs/history/architecture-headless-2026-11-05.md`（新規）、`docs/HANDOFF.md`（先頭案内のみ追加）、本REPORT追記。製品資産のrepoコピー、commit、push、host導入・設定変更は行っていない。

#### 追記（2026-11-05）親文書レビュー差戻し（文書のみ）

- README／`current-spec.md`／`architecture.md`／HANDOFF先頭の関連記述を、現行実装と実GUI未確認の区別が明確になるよう修正した。歴史README・製品コード・IPC schema・旧viewer形式は変更していない。
- 入力context: 通常入力を同時にactiveにできるのは1つで、context切替は旧frontendのFOCUS=0後に単一LE sessionへ再bindする直列handoff。Engine試験は2 contextのpass-throughとA→B→A handoffを確認済み。worker／IPCの最大16 sessionは通常・GUI・DicUT roleを含むsession枠であり、同時multi-context入力を意味しない。実GUIでのcontext切替は未確認。
- 予測・校正: protocol schema 2は1..8候補集合（単一もcount=1）を表現し、Engine試験では2件の表示・個別クリックを確認済み。実LE・実GUIでの複数候補受入は未確認。独自キー割当は追加しない。
- 配置: layer-shell等の表示backendが利用できる範囲では座標取得不能等で固定位置へ戻るが、layer-shell自体を利用できない環境で通常windowへ自動fallbackする保証はない。GNOME/Mutterの横配置は対象外。
- 再確認: Markdown相対リンク／anchor 69ファイル・140リンク欠落0（既知の既存REPORT 6564行目1件だけallow）、`test_handoff_diagnostics.py` 1/1 PASS（`link-and-handoff-recheck.log`）、`git diff --check`成功。commit／pushなし。

### 2026-11-06 installed probe 共通helper抽出（Tier 1/2）

- `run_installed_gtk2.py` の `atomic_json`／`read_text`／`wait_for` を `tools/probe/installed_evidence.py` へ抽出し、GTK2 runnerとDicUT runnerの既存API名は同じ関数objectの再exportとして維持した。`controller_mounts`／`run_in_controller`／`desktop_env`／`parse_install_paths`／`docker_exec` とcontroller image定数は `tools/probe/installed_container.py` へ抽出した。runnerからの再exportを維持し、共通controllerの `subprocess.run` は標準subprocess moduleを通すためrunner側の既存monkeypatch契約を維持する。
- isolation記録処理はrepository rootを引数に取る内部helperへ移し、既存runnerの `_record_container_isolation(container, summary)` wrapperは従来シグネチャで維持した。`run_dicut_xim_input.py` は同名helperとの同一契約を確認できなかったため変更していない。
- `tools/docker/check-installer-tests.sh` に `test_installed_common*.py`、`test_installed_dicut*.py`、`test_installed_gui_lock.py` の実行を追加し、複数行形式へ整理した。
- Docker `atok-x3-test:bookworm`、network無効・source RO・cap-drop ALL・UID 1000で `tools/docker/check-installer-tests.sh` を実行し成功。installer main port 3件、installed common 10件、installed GTK2 19件、installed DicUT 51件、GUI lock 6件、native GUI wiring 3件に加え、package install回帰がPASS（`/tmp/opencode/installed-common-refactor-20261106/installer-tests.log`）。
- 同Docker条件で `tests/probe/check_installed_detail.py --help`、`tools/probe/run_installed_gtk2.py --help`、`tools/probe/run_installed_dicut.py --help` のimport/CLI smokeも成功（`/tmp/opencode/installed-common-refactor-20261106/import-smoke.log`）。
- 未実施: 実LE受入、実GUI入力、実ホームstore接続。製品資産・ホスト設定には触れていない。commit／pushなし。

#### 追記（2026-11-06）Tier 2 isolation helper移設の完了

- `record_container_isolation(container, summary, repository_root)` の実装を `tools/probe/installed_container.py` へ移し、GTK2 runnerは共有関数をimportする。従来の `_record_container_isolation(container, summary)` はrunnerの `ROOT` を渡す薄い互換wrapperとし、中間 `_root` helperを削除した。既存のsummary fields・Docker inspect・network/product/home/display判定は維持した。`read_text` importを上部へ移動し、unused `time` importおよびGTK2 runnerの空controller見出し／余分な空行も整理した。
- 親追加の `test_isolation_wrapper_passes_runner_repository_root` を含むDocker `check-installer-tests.sh` は全成功。installed common **11件**、GTK2 19件、DicUT 51件、GUI lock 6件、installer main port 3件、native GUI wiring 3件、およびpackage install回帰がPASS（`/tmp/opencode/installed-common-refactor-20261106-followup/installer-tests.log`）。
- `check_installed_detail.py --help`、GTK2 runner `--help`、DicUT runner `--help` はDocker内import/CLI smoke成功（`/tmp/opencode/installed-common-refactor-20261106-followup/import-smoke.log`）。`git diff --check`、Python compile、shell syntax checkも成功。
- working-tree auditはEXIT 1で、既存5件だけがUnapproved: `tests/probe/test_kwin_panel_observer.js`、`tools/docker/Dockerfile.kwin-isolated`、`tools/probe/CMakeLists.txt`、`tools/probe/kwin_panel_move_once.js`、`tools/probe/kwin_panel_observer.js`。今回の変更では解消していない（`/tmp/opencode/installed-common-refactor-20261106-followup/audit.log`）。
- 実LE受入・実GUI入力は未実施。commit／pushなし。

### 2026-11-06 stage CLI command shared helper extraction

- Added `tools/probe/installed_stage.py` with `stage_runtime(..., *, repository_root)`. Both installed GTK2 and DicUT runners now call the shared helper for the unchanged controller stage CLI argv and stdout result. Runner ownership of external asset checks, scratch/workroot and mount setup, install root/home, evidence, PASS, and summary remains unchanged. Install/uninstall extraction and package/runtime implementation were not changed.
- Added `test_installed_stage*.py` to `tools/docker/check-installer-tests.sh`. Docker regression completed successfully: installer main port 3, installed common 11, GTK2 19, DicUT 51, GUI lock 6, native GUI wiring 3, plus package install checks (log `/tmp/opencode/installed-stage-refactor-20261106/check-installer-tests.log`). The focused stage tests passed 5/5. Stage CLI and both installed runner `--help` smoke checks passed. `py_compile` and `git diff --check` passed.
- Existing product-stage baseline was not repaired or rerun: the saved prior check failed with `Errno 28: No space left on device` while copying external product assets into the container stage (`/tmp/opencode/installed-stage-refactor-20261106/baseline-check-stage.log`). This is an environment capacity failure, not evidence of a successful product stage.
- No real LE or GUI acceptance, host configuration change, product asset copy into the repository, or commit was performed. Commit remains with the parent.

#### Follow-up: controller import review and stage baseline retry

- Removed the redundant `installed_stage.run_in_controller` wrapper and its private alias. `installed_stage` now directly imports the established `installed_container.run_in_controller` entrypoint, retaining its full signature and hardened behavior. Parent regression `test_stage_uses_existing_hardened_controller_entrypoint` now passes; focused stage tests pass **6/6**.
- Reran `tools/docker/check-installer-tests.sh` successfully, including installed common **11**, stage **6**, GTK2 **19**, DicUT **51**, GUI lock **6**, installer main port **3**, native GUI wiring **3**, and package install checks. The script still does not run `test_installed_install*.py`; install extraction remains the next stage. Verification log: `/tmp/opencode/installed-stage-refactor-20261106/check-installer-tests-followup.log`.
- Correction to the preceding baseline note: a separate retry succeeded using a new private scratch directory mounted read-write while repository and external product assets remained read-only, network was disabled, rootfs read-only, UID 1000, capabilities dropped, and no-new-privileges enabled. All seven lines in `baseline-check-stage-retry2.log` report PASS/NOTE. Command and constraints are preserved in `baseline-check-stage-retry2.command.txt`. The earlier no-space failure remains a valid record of that earlier attempt, not an unresolved stage failure; the retry staged files only and did not start the real LE.
- Commit remains with the parent; no real GUI or real-LE acceptance was performed.

### 2026-11-06 install/uninstall CLI shared helper extraction

- Added `install_runtime` and `uninstall_runtime` to `tools/probe/installed_stage.py`. They invoke the established `installed_container.run_in_controller` entrypoint with the existing install/uninstall CLI argv and return stdout unchanged. Both installed GTK2 and DicUT runners now delegate only those command invocations; their existing PASS checks, summary updates, logs, finalization ordering, fresh-store/root/home/mount/scratch ownership, and other acceptance behavior remain runner-owned. No package installer, Docker command/bootstrap/proxy, frames, or window matcher behavior was changed.
- Added `test_installed_install*.py` to `tools/docker/check-installer-tests.sh`. Docker installer regression passed: installer main port 3, installed common 11, stage 6, install 5, GTK2 19, DicUT 51, GUI lock 6, native GUI wiring 3, and package install checks (`/tmp/opencode/installed-install-refactor-20261106/check-installer-tests.log`). A single-process discover run of all `test_installed*.py` passed **113 tests**, checking import/monkeypatch interactions (`installed-discover-and-help.log`). The three requested CLI `--help` smoke checks passed (`cli-help-smoke.log`). Python compile, shell syntax, and `git diff --check` passed.
- Stage product baseline remains the already-passing scratch-mount retry recorded above; it was not repeated. No real-LE or real-GUI acceptance was performed. No commit/push or host configuration change was made; commit remains with the parent.

### 2026-11-06 詳細viewer LayerShellSurface抽出（stage 1）

- `src/detail/layer_shell_surface.h/.cpp` に `atok::detail::LayerShellSurface` を追加し、初期surface policy、配置専用anchor/margin更新、LayerShell capability検出、backend選択を移設した。配置更新はlayer/focus/exclusion-zone/scopeを変更せず、show/hide/raise/activateや再mapを行わない。viewerからLayerShellQt直接参照とWayland registry検査を除去し、配置計算・PlacementBus/Script・画面signalはviewerに残した。
- 安全順序として、native Wayland window factoryは `zwlr_layer_shell_v1` 広告確認後にだけ呼ぶ。非対応時は `LayerUnavailable` のままで `winId()` を生成しない。LayerShell無効buildのbackend挙動も維持する。stage 2 controllerやplacement lease/revision等の抽出は含めていない。
- Docker `atok-x3-fcitx5:detail-layer-qt6`、network無効・source ro・build scratch rw・UID 1000・container read-only rootfs・private `/tmp` のDebug buildで、LayerShell有効のproduction viewerと `test_detail_viewer_layer_shell`／`test_detail_placement_viewer` をbuild。offscreen CTestは両既存testと新 `detail_surface_contract` の **3/3 PASS**。LayerShell無効でもproduction viewerと `test_detail_viewer` がbuildしoffscreen **1/1 PASS**。ログはrepo外 `/tmp/opencode/placement-refactor-20261106/stage1-logs/{layer-debug.log,no-layer-debug.log}`。
- KWin/Wayland実環境、compositor surfaceの生成・表示、実GUI入力は未試験。製品資産・実home・host display/busには接続していない。commitは親担当。

### 2026-11-06 詳細viewer KWinPlacementController抽出（stage 2）

- 配置policyを純粋な`decidePlacement`へ移し、`KWinPlacementController`がPlacementBus／Script、lease・accepted revision・first-show boundary、screen監視、配置判定、placement traceとdedupを所有する構成にした。Viewerは配置結果と準備状態のみを利用し、`FirstShowGate`の1000ms期限・表示寿命を維持する。`LayerShellSurface`は初期surface policyと変更時だけの配置適用／dedupを所有し、nullまたはLayerShell未取得のwindowを適用済みと扱わない。
- Controllerのtrace回帰ではboundaryによって無効化された既存leaseのgeometry／window idが`no-lease`診断へ漏れず、重複抑止と明示的なsample resetが機能することを確認。resetがboundaryを解除しないこと、active lease保持中の破棄・停止後のcallback／境界解放もprivate-bus testで確認した。`QCoreApplication`環境でGUI screen APIへ不正castしない。
- `find_program(dbus-run-session)`をprivate-bus test登録前へ移動。fresh ASan/UBSan configure後の`ctest -N -R detail_placement_controller`でtest登録を確認した（1件）。親追加のmanaged contract、viewer surface-only、null-window、trace captureを含むstage 2テストは変更せず通過。
- Docker `atok-x3-fcitx5:detail-layer-qt6`、network無効・repo `/src` read-only・build dirを`/build`へ直接mount・UID 1000（helper祖先の安全検査を満たす親ディレクトリ）で確認。KWin+LayerShell Debug構成の関連11件 **11/11 PASS**、別scratchのASan+UBSan構成は **9/9 PASS**。LayerShell ON／KWin OFFではproduction viewer buildと関連 **4/4 PASS**、LayerShell OFF／KWin OFFではproduction viewer buildとviewer／first-show／surface contract **3/3 PASS**。再実行用コマンドとログはrepo外`/tmp/opencode/placement-refactor-20261106/stage2-logs/`に保存し、過去証跡は上書きしていない。
- 先行した全CTest試行でhelper起動を含む多数の失敗が出た。既存safeExecutableの所有者／祖先mode検査は変更していない。親共有の診断ではworkspace親をscratchとしてmountした環境不一致が原因で、safeExecutableに適合するmountでは代表worker回帰がPASSした。改修前baselineの正しいmountによる全suite再試験は別coderが確認中のため、現時点で結果は未確定。今回のstage 2判定は上記配置・first-show・feature matrixに限定する。
- 親確認のDocker `check-installer-tests.sh`も全成功し、Python runner変更の回帰なし（専用ログは保存されていないためpath記載なし）。実LE／実GUI受入は未実施。commitは親担当。

#### stage 2 全Debug回帰比較（safe mount）

- stage1-buildの既存`Testing/Temporary`証跡を実行前に`/tmp/opencode/placement-refactor-20261106/stage2-logs/preexisting-stage1-testing-temporary/`へコピーして保持した。host上のstage1-buildはmode 777だったため、stage1-build内容をmode 755の独立scratch builddirへ複製し、Docker内ではrepoを`/src:ro`、そのbuilddirを直接`/build:rw`、UID 1000、network無効、read-only rootfs、capabilities drop、no-new-privileges、fresh HOME/XDG/tmpfsで実行。`/build`のmode/ownerを確認後、全test targetsをbuildしてCTestをserial実行した。
- 改修後の全Debugは **240件中235 PASS／5 FAIL**。失敗は旧baselineと同じ`fcitx_ipc`、`fcitx_installed_dicut_menu`、`fcitx_installed_help_menu`、`fcitx_installed_gui`、`fcitx_installed_scope`。旧228件との共通test名は228件、削除0件、新規12件、既存PASSからFAILへの回帰0件、旧FAILの解消0件で、共通testの失敗集合は一致した。残る5件は既存環境／fixture条件の未解消として記録し、製品必須の失敗とは断定しない。fixtureコードや安全検査は変更していない。
- 旧baseline結果 **223/228 PASS** は親提供の`/tmp/opencode/placement-refactor-20261106/logs/safe-mount-20261106-01/full-228.log`を比較元とした。改修後build・CTestログ、実行コマンド、共通test比較は`/tmp/opencode/placement-refactor-20261106/stage2-logs/full-debug-stage2-bind-{build,ctest}.log`、`full-debug-stage2-bind-safe.command.txt`、`full-debug-stage2-comparison.txt`に保存した。元Testing証跡・過去ログは上書きしていない。

### 2026-11-06 配置レビュー軽微2点の追修正

- 親追加のsource契約RED 2件（`test_first_show_does_not_recompute_placement_readiness`、`test_geometry_notifications_do_not_reconnect_screen_signals`）を含む6件が修正後に **6/6 PASS**（`/tmp/opencode/placement-review-followup-20261106/logs/contract-green.log`）。親作成テストは変更していない。RED時点の **2 FAIL** は親ログ`/tmp/opencode/placement-review-followup-20261106/contract-red.log`に保存済み。
- `Viewer::refreshAndReleaseFirstShow`は`updateAdjacentPlacement()`を一度だけ呼び、その戻り値を初回表示のreadinessとして共有する。`updateAdjacentPlacement()`は非Layer／再入中／windowなしで`false`、適用後は`result.placed && surface_.adjacentApplied()`を返す。`result`は`decision()`でfirst-show boundaryとaccepted revisionの鮮度filter済みであり、`applyPlacement()`のchanged戻り値はreadinessに使わない。surface更新が同値で`changed=false`でも、既に`adjacentApplied`ならreadyは維持される。再計算用の`placementController_->placementReady()`呼び出しとControllerの`placementReady()`宣言／定義は削除した。
- `KWinPlacementController::attachScreenSignals`は`screenAdded`／`screenRemoved`だけで再接続する。`geometryChanged`／`availableGeometryChanged`は再接続せず、両方とも`changed_`通知を維持する。
- Docker `atok-x3-fcitx5:detail-layer-qt6`、repo `/src:ro`、既存builddir直接mount、UID 1000、network無効、read-only rootfs、capabilities drop、no-new-privileges、fresh HOME/XDG、private `/tmp`で確認した。KWin+LayerShell Debug **11/11 PASS**（`kwin-layer-focused.log`）、ASan+UBSan **9/9 PASS**（`asan-ubsan-focused.log`）、LayerShell ON／KWin OFF **4/4 PASS**（`layer-no-kwin.log`）、LayerShell OFF／KWin OFF **3/3 PASS**（`no-layer-no-kwin.log`）、production build成功（`production-build.log`）。全ログ・実行commandはrepo外`/tmp/opencode/placement-review-followup-20261106/logs/`へ保存した。
- 実行前に再利用builddirの`Testing/Temporary`を`/tmp/opencode/placement-review-followup-20261106/protected-testing/`へコピーして保護した。sourceの実装確認は`source-behavior-check.log`、親stageとworktreeの差分確認は`staged-vs-worktree.log`。親stage済み4ファイル（実装3＋契約test）に追加差分はなく、worktreeのsrc／test差分なし。既存の`D AGENTS.md`、`docs/HANDOFF.md`、`docs/evidence/REPORT.md`既存追記には干渉していない。全CTest、実LE、実GUIは今回の対象外で未実施。commitは親担当。

### 2026-11-06 6175a1e 実機フル再導入（公式 uninstall → new-stage install）

- ユーザーが手動でFcitxを終了した後、親が `ps -C fcitx5,atok-worker,atok-detail-viewer,propertyaux-launcher,iiimd` で0 processを確認した。エージェントによるプロセス停止・再起動は行っていない。
- immutable source（6175a1e）の公式installerで `sudo ... --uninstall --root / --apply` を実行し `PASS uninstalled 731 files; per-user data/Fcitx profiles retained`。次に `new-stage` の install dry-run、`sudo ... --stage /tmp/opencode/deploy-6175a1e-20261106/new-stage --root / --apply` で `PASS installed 731 files under /`、最後に `--uninstall` dry-runで `verified 731 unchanged installed files` を確認した（`/tmp/opencode/deploy-6175a1e-20261106/host-{uninstall,install-dry-run,install,post-install-integrity}.log`）。
- 導入後のviewer/addon/workerのsha256はbundleと一致した: viewer `de81e3f87a7222f5ba166dcb13d3878ecacf5335ba2e47bab5f1593c8068a886`、addon `fb0c0acebcce557226639a1858ea3450775e70cb7d78ef08552ffb00cb0e4f64`、worker `0a0e8fe8a9ad202048585efcba1c916a22a2bf4f345bf7d3ef56b6852f1e70f5`。
- 旧731 filesはrollback stageの全sha256一致とDocker内dry-run検証の後、root backup `/var/backups/atokx3-fcitx/20261106-6175a1e-full/{rollback-stage,manifest-before.json,rollback-payload.sha256}` にコピー済み。custom viewer-only deployは全未実行。
- ホスト依存、IME選択、autostart、環境変数の変更はない。profile内容SHAは前後で一致したが、Fcitx停止を挟んだためmtime差の原因は断定せず、metadata全体が不変とは扱わない。le-storeディレクトリのdev/inode/size/mtime/mode/uid/gidは一致し、store内容には接続していない。
- Fcitx起動とGUI入力確認はユーザー手動で行う。親から起動してよい旨を連絡済みで、実GUI成功は未判定。custom viewer-only用の未使用script 4点（repo外）は今回不要のため削除した。

### 2026-11-06 音声navigation試験の段階deadline同期（DETAIL-002）

- 対象は`tests/fcitx5/test_detail_engine.cpp`の`--audio-navigation`だけで、製品コード、IPC schema、helper frame、安全検査は変更していない。親が追加した`detail_engine_audio_navigation_slow_tail`とtype21直前の1.2秒遅延はそのまま維持した。
- 旧fixtureは初期KEYから単一2.5秒予算だった。mock childはtype21を受理した時点の実際の`CLOCK_MONOTONIC`時刻を8 byteで専用pipeへ送り、親はcapture fileを先に観測してからpipeを非同期に読む。初期本文`dictionary-body-B`は初観測時刻で`ready+2.5秒`の独立期限を常に検査し、受付を先に観測してもこの期限を置き換えない。受付後は親のpoll時刻ではなくchildが送った受付時刻から解決本文の2.5秒を測り、本文未観測時の符号なし差は計算しない。部分frameと未完了表示の期限も同じ段階期限を使う。子のwrite endは親でfork後に閉じ、read endは終了時に閉じる。
- 旧単一予算でのRED: `detail_engine_audio_navigation`はPASS（2.51秒）、slow_tailは`no structured detail delivered to helper before deadline`でFAIL（約3.18秒）。修正後はDebugで通常2.75秒／slow_tail4.00秒、どちらもPASS。
- 否定対照は一時的なfixture注入だけをbuildし、元ファイルへ復元した。初期本文2.8秒遅延は`no structured detail delivered to helper before phase deadline`、type21受付2.8秒遅延は`worker accepted navigation before phase deadline`、解決本文2.8秒遅延は`no structured detail delivered to helper before phase deadline`で、各段階ともFAILした。prod/testのソースに否定対照用envは残していない。
- 回帰: Docker `atok-x3-fcitx5:resolute`、network無効、`/opt/atok-fcitx-build`をrepo外build bind、UID 1000で実行。DebugとASan・UBSanの通常／slow_tail各10回連続PASS。`ctest -R '^detail_engine'`はDebug 52/52、sanitizer 52/52 PASS。4MiB×2、chunk identity、stop-audio identity、既存assertionは変更していない。
- ログ: `/tmp/opencode/red2-20261106T124824Z-151266.log`、`/tmp/opencode/verify2-20261106T130338Z-157045.log`、`/tmp/opencode/neg-20261106T131151Z-159095.log`。実GUI／実LE／ユーザー資産は未使用で、全suiteの`detail_engine*`以外は今回再実行していない。commitは親担当。

### 2026-11-07 未確定文字列なしのCtrl+Enter／Shift+Enter（調査のみ・実装なし）

- 対象: branch `investigate/idle-modified-enter`、HEAD `458c4b7`。依頼は、未確定文字列がない状態でCtrl+Enter／Shift+Enterがチャット／Calcの改行に届かない問題の経路切り分け。詳細と生ログは管理外 `investigation/atok-idle-modified-enter-20261107/FINDINGS.md` と同`evidence/`。
- 実LE fresh store（HEAD sourceから再buildしたworker、network無効、read-only rootfs、製品mount RO、UID 1000、core=0、GUIなし、fresh tmpfs store）のIPC実測:
  - idle Enter `(10,10,0)` → FORWARD。idle Shift+Enter `(10,10,1)`／Ctrl+Enter `(10,10,2)` → **COMMITもFORWARDもなく消費**。idle Ctrl+Shift+Enter `(10,10,3)` → FORWARD。
  - 未確定「かんじ」Enter → COMMIT。Shift+Enter／Ctrl+Enter → 消費されpreedit不変。Space×2の候補表示中もShift/Ctrl+Enterは消費。
  - keyCodeを13にした `(13,13,1)`／`(13,13,2)`（および`13,10`、`13,0xff0d`）はidle・未確定中ともFORWARD。keyCode=10のままkeyCharだけ変えた`(10,0,*)`／`(10,13,*)`／`(10,0xff0d,*)`は消費。code13はplain Enter `(13,13,0)`でもFORWARDし未確定を確定しない。
  - したがって現行wireのままではLEがキーを所有して返却しない。workerはLEの出力をそのまま送るだけで、FORWARD欠落の原因ではない（`idle-shift-enter.jsonl`等はSNAPSHOT/DONEのみ）。
- 独立Fcitx fake LE fixture（非native／native Wayland相当のcode-only）:
  - mockが`FORWARD(10,10,1)`を返す場合、非nativeはReturn+Shiftのpress/releaseを配送、nativeはcode=28のcode-only press/releaseを配送。
  - mockが消費する場合、非nativeはpressなし・releaseのみ、nativeはpressもreleaseもなし。LEが返さない限りEngineからpressは出せないことを確認。
- 修正選択肢: (A) idleのShift/Ctrl+EnterだけLEへ`13,13,mods`を送りFORWARDを戻す（ATOK-first維持だが合成キー形状でidleのATOK再割当を迂回）、(B) idleのこれらのキーをFcitx側で特例pass-throughする（`BlockIdleConversionKeys`と同系のopt-inが安全）、(C) 消費時にEngineがfallback配送する案は「返却されたFORWARDだけを戻す」現行契約を破るため非推奨。RED test案はidle A/B、未確定中と候補表示中の非変更、busy境界、非native/nativeのconsume/forward、release非KEY化、設定既定値。
- 未確認: 実GUI（native Wayland／XWayland、KWin、実Fcitx5、チャット、Calc）、実ユーザーstoreの再割当・学習履歴、code13の他LE版での挙動、Fcitx coreのglobal hotkey競合。実装・commit・push・host設定変更は行っていない。既存の `D AGENTS.md` は保持。

### 2026-11-07 追補: fake LE fixtureのidle readback応答（調査のみ・実装なし）

- 独立Fcitx fixtureを実idle snapshot（`focused=1, visible=0, preedit空`）へ修正したところ、idleモードだけが`mock: modified Enter press must reach ATOK as KEY`で失敗した。原因はキー配送ではなく、idle snapshotでEngineが起動する任意のdetail-settings readback（`STATE` probe→読み取り専用`GetProperty`）にfixtureが応答していなかったこと。
- fixtureへ`AuxReply`＋`Snapshot`＋`Done`の正当な応答を追加し、idle／composing × FORWARD／consumeの4モードが全PASS。応答を除いた負の対照は同じcheckで再現FAIL（`exit 134`）。readbackを`ATOK_FCITX_DETAIL_HELPER=/usr/bin/true`で明示有効化したrunでも4モード全PASSで、idleモードだけにdetail無効警告が出る（validな`AuxReply` parse後にのみmodeがAutomaticへ遷移するため、readback経路の実通過を確認）。
- 生ログは管理外 `investigation/atok-idle-modified-enter-20261107/evidence/` の`fake-le-fixtures.log`、`fake-le-fixtures-detail-readback.log`、`fake-le-fixtures-negative.log`、`fake-le-fixtures-idle-fail-before-fix.log`。fixture sourceとbuild/run scriptも同`evidence/`へ保存。結論・修正選択肢・未確認範囲は前項から変わらない。commit／push／host変更なし。既存の `D AGENTS.md` は保持。

#### 2026-11-07 追記: 実環境の標準キー割付による原因特定（設定は利用者対応）

- 利用者が実環境でATOK標準キー割付「文字未入力時に推測変換確定」にShift+Enter／Ctrl+Enterが割り当てられていることを特定した。当該割当を外すと、未確定文字列なしのShift+Enter／Ctrl+Enterが両方ともチャット／Calcへ通ると報告を受けた。
- これにより前項の未確定文字列なしmodified EnterはLE側の標準キー割付が原因と整理でき、Fcitx側の修正案（A: 合成キー送信、B: Fcitx特例pass-through）はこの条件では不要と判断した。前項のIPC実測・fixture結果は当時の観測として保持し、削除・上書きしない。
- キー割付の変更は利用者自身が実環境で実施した。エージェントは実GUI検証・設定操作を行っておらず、native Wayland／XWayland、KWin、実Fcitx5、チャット、Calcでの受入は未判定。実装・commit・push・host設定変更なし。既存の `D AGENTS.md` は保持。

### 2026-11-08 uninstall時の更新済みsystem dictionary許可（実装・Docker検証）

- 既存format 2 manifestを維持したまま、`/opt/atokx3/share/systemdic/` 直下の
  `.dic`/`.drt`/`.dar`/`.dxp`（大小文字問わず）だけ、ATOKによるhash/mode/device/inodeの
  変化を許容してuninstallする。対象はmanifest記載pathに限定し、symlink・hardlink・
  directory等の非regular fileは拒否する。削除直前に対象のdevice/inodeを再検査する。
- 上記以外のmanifest管理ファイルは従来どおりhash/mode/device/inode/nlinkを厳格に検査し、
  1件でも不一致なら削除前に全件中止する。未登録ファイル、per-user data、profileは保持する。
  dry-runは更新済みsystem dictionaryを明示し、`--apply`なしでは削除しない。
- `tests/package/check_updated_systemdic.py` をDocker `atok-x3-test:bookworm`、network無効、
  read-only rootfs、UID 1000、`/tmp/opencode`一時領域でPASS。既存
  `tests/package/check_install.py` もPASS。ホストへのinstall/uninstallは実行していない。

### 2026-11-15 main既存不具合2件の修正（全角indent／span ordinal 0でのhelper disable）

- 対象はbranch `main` 由来の作業ブランチ `rebuild/dictionary-minimal`。既存証跡は変更せず本項を末尾追記のみとし、commitは親担当で未実施。既存の `D AGENTS.md` は保持。
- **辞書本文の全角indent**: `53fb86b`（Render horizontal dictionary images with display hints）時点のmainで、全角数字indentが解釈されないREDを確認した（再現・build/test領域 `/tmp/opencode/dictionary-minimal-indent-red`）。`2f75950`（Accept full-width digits in dictionary indentation）で修正し、関連test **9/9 PASS**。
- **span ordinal 0でのdetail helper disable**: mainでspan linkのordinal 0をviewerへ通知するとhelperがdisableされる不具合を、親RED `detail_audio_bridge` で確認した（`tests/fcitx5/test_detail_audio_bridge.cpp:99` の `nav.enabled()&&handled==0` assertion失敗、`/tmp/opencode/dictionary-minimal-indent-red/Testing/Temporary/LastTest.log`）。`4e9e615`（Keep detail helper alive on span link clicks）で、span link clickのcancel経路でもhelperを維持するよう修正した。
- 回帰: Docker Debug構成の `detail_` 系＋`window_actions` が **115/115 PASS**（0 failed、`/tmp/opencode/atok-detail-ordinal0-20261115T041002Z-110376/full-ctest.log`）。ASan/UBSan構成の関連6件（`detail_navigation_parser`、`detail_audio_bridge`、`detail_engine_audio_navigation`、`detail_engine_audio_span`、`detail_engine_navigation`、`detail_engine_navigation_stale`）も **6/6 PASS**（同ディレクトリ `sanitize-ctest.log`）。
- 空name問題との区別: mainではtype21／q19／q26の空nameは復元済みであり、今回の旧type27由来の空name問題はこれらとは別事象として扱う。当該調査はコードと合成データに限定し、実LEでの再測定は行っていない。
- 未確認: 実GUI（native Wayland／XWayland、KWin、実Fcitx5）での受入は未実施。実LE・実ユーザーstoreは今回使用しておらず、ホスト設定の変更もない。

### 2026-11-15 type26 current-span cacheのfreshness／identity回帰

- 独立レビューfixture `/tmp/opencode/review-type26/` のq25 interleave、preedit stale、raw selectedと公開IDの混同、borrowed objectのin-place変更REDを既存unit suiteへ移した。変更範囲は現HEAD `2532e89` の未commit worker差分に限定し、`D AGENTS.md` は維持。
- 同一sessionの成功KEY grantは読み取り専用Q25／GET_DETAIL／STATEをまたいで保持し、type26で一度だけ消費する。preedit変更・DONE・COMMIT・focus離脱・hide、別操作／別session、cache revision／選択の差異で失効。辞典公開IDは設定順のpath identityから解決し、raw selectedを直接wireへ出さない。本文、heading、lookup prefix、path、nameは別owned copyで保持・比較し、in-place変更を検出する。
- 識別済み電子辞典本文通知のmalformed shapeは本文関連cacheを失効し、handled callbackとして通常入力を続ける。C32 synthetic LE-host callback fixtureはresult-required callback後もCOMMITが通ることを確認。未知命令・必須入力通知・callback構造破損のfatal境界は変更していない。
- Docker `atok-x3-test:bookworm`、network無効、read-only rootfs／source／IIIMF、UID/GID 1000、capability全削除、passwd/groupの最小read-only bindで `tests/unit/test_readonly_fop.sh` を実行し成功。新current-span stale／in-place change／configured identity、dispatch interleave、adapter、role/schema/one-shot、電子辞典readbackを含む。C32ログは `/tmp/opencode/review-type26/build-unit/current-span-c32.log`、3新規worker fixtureのASan/UBSanは `current-span-sanitizer.log`。
- 未確認: 実LEがmalformedな本文notificationを送る条件、実LEでのKEY通知順・複数辞典選択順、実GUIのnative Wayland／XWayland受入。資源は引き続き意図的に0で、画像・音声取得は対象外。コンテナsynthetic結果を実LE／実GUI成功とは扱わない。
- 独立レビュー指摘A/C/D/Eの追修正: identity snapshotが存在するのに未収載のselected pathは114を返さず失敗し、snapshotが無い場合の従来fallback（fixtureでは通知順 `electronic:2`）と既存identity経路（設定順 `electronic:0`）を対照した。dispatch unitでは不成立KEYのmalformed／refresh_poison／host failureがすべてactive=0で終わることをassert。26のmalformed schemaはgrant失効と文書化し、113の旧FE記述を25節へ移動、preedit条件を「2 UTF-16 unit以上、reverse prefix後の全unit underline」と明記した。q22・FE統合は変更していない。
- 追試ログ: 最終変更後のC32 identity／dispatchの両target fixture PASS（`/tmp/opencode/type26-logs/target-c32-final.log`）。readonly FOP全体はpasswd/group未mount時に`test_native_gui_scope`がaccount-name assertで停止し、最小passwd/groupを追加した再試行は新規target suiteを含む多数PASS後、末尾`test_rawdic_host`まで完走せず中断（`readonly_fop.log`）；全体PASSとは扱わない。target sanitizer実行はASan `DEADLYSIGNAL`で終了し、有効なsanitizer PASS証跡なし（`target-sanitizer.log`）。これらは隔離C32 fixtureの結果であり、実LE／GUI試験ではない。

### 2026-11-15 type26現sourceの隔離実LE再検証・identity probe訂正

- 管理外 `investigation/atok-type26-current-verify-20261115/FINDINGS.md`。対象はHEAD `2532e8936ebe6b1f19f4050bdbd8f8068605cd09` の現source。`atokx3.so`／`atokx3core.so`をreadonly mountし、現sourceからworkerを構築した。Dockerはnetwork無効、read-only rootfs、capability全削除、UID 1000、fresh tmpfs store。実ホーム・実ユーザーstore・実GUIは使用せず、製品mount等の安全条件は緩和していない。
- 単一辞典の隔離実LEでは、`ome-space-home-end`、`ome-space-end-home`、`omekakaru-space-home-end` の3シナリオすべてでq26-after-end **114 OK**、ID `electronic:0`、名称「ジーニアス和英辞典 第3版」、本文734 units（sha12 `cefd68c2b93e`）。成功後の同要求再実行、STATE後、ESC後はいずれも`E_STATE`でone-shot。各KEY後にq25を挟んでもq26は成功し、主経路ではq25 `1/7` 後に114、end-home経路では`0/0`後にも114。全phase・全opでCOMMIT／FORWARDは0件。
- q26を含む全op単位のstore diffはadded／removed／changedすべて0。phase単位では初回keyseqのtype中にfresh storeの初回ユーザー辞書作成として`users/probe/atok20u1.dic`・`atokau.dar`が追加され、`atokch.bin`が変化したが、q26単体による変更ではない。他3 phaseのphase diffは0。現実装のresource_countは0（画像・音声資源は対象外）。辞典未収載の`tsu-space-home-end`はq26=`E_STATE`。実GUI（native Wayland／XWayland）・実ホーム・実ユーザー設定・複数辞典選択は未確認。traceなしのためq26中のLE呼出し回数は未計測。
- ID probeの先行「aliasing YES」再現主張は、fixtureが`electronic_selected=0`（公開済み`/a`）を使っており、未収載`/c`を選択していなかったため誤り。`dictionary C`という表示ラベルも誤りで、公開済み`/a`へ自身のIDを返した結果だった。修正probeで現sourceを測定し、snapshot存在時の未収載`/c`／`/c.drt`は`-2`・無応答、収載`/b`は114・`electronic:1`。snapshot不在時はfallbackし、basename不一致fixtureではidentity順、`.drt`一致fixtureでは設定順（`/a.drt`→`electronic:1`、未収載`/c.drt`→先頭`electronic:0`）となった。したがって先行alias再現の断定は撤回し、修正後に未登録path拒否とsnapshot不在時fallbackを実測したものとして区別する。repo identity fixtureもC32／ASan・UBSanでPASS。
- GUI受入は未実施。本文取得の成功、資源0、初回fresh storeの作成差分はそれぞれ区別し、実GUI成功やq26単体のstore無変更を超えて一般化しない。

### 2026-11-16 type26資源接続の独立レビュー・隔離再試験

- 独立レビュー資料 `/tmp/opencode/review-type26-resource2/REVIEW-current.md`。対象はHEAD `e14daeb943ab8144031926506459642ad6f4e3a5` と未commit差分（`git diff` SHA-256 `710140aff5b0c80a0648443c6d462df773f3184546bbd02723fe4665685fbe34`）。レビュー・検証中にリポジトリは変更しておらず、既存の未commit変更と `D AGENTS.md` は保持した。build/test/実LEはrepo外の凍結snapshot `/tmp/opencode/review-type26-resource2/snap`（manifest `dadd88fdb36752f3ae227fbe4b9db7f28c5c0aa1fd16299bbd6f70f9f103be9e`）で実行。
- **独立した実host境界確認**: 実 `le_host.c`＋実 `worker_dictionary.c` を使った独立32bit harness（`indep/test_indep.c`）を通常とASan/UBSanで実行し、q19/q21相当の通常resource要求、q22相当のhidden span要求、type26を分離して確認した。通常経路は1/14画像（後者は8+7の2 batch）とも成功し、resource scopeを設置しない。q22相当も1/14画像で成功し、q26 scopeへ巻き込まれない。
- **type26のBASE・batch・再帰分割・SOUND**: 7/14/15/16画像は1/2/3/3 batchで成功。追加batchにもBASEを付け、BASEは出力上1回へdedupeし、画像key順を維持する。decode capで再帰分割した親・左右childの全要求にBASEがあり、114を送出。`<SOUND source=77 />` ではBASE付き音声要求、音声chunk（key 77、format 16、1 byte、`electronic:0`）1件と114を確認した。画像なし本文でも114を返した。画像batch途中のdecode失敗および音声decode失敗ではscopeを解除し、readonly FOPのbegin/endを均衡させ、部分114・COMMIT/FORWARDを送らず失敗する。
- **scope・認可・片付け**: q26 scope中はBASEなし、scope pathと異なるpath、別session、NULL path、raw-disabled選択を拒否。scope解除後の通常要求は成功した。異常時はいずれもresource scope id 0へ戻る。docsの「q26処理中だけscopeを所有し、通常辞典要求の認可を維持」と実装が一致することを確認。
- **FE audio専用回帰**: correction spanの音声chunk正常、音声なし、別dictionary ID、malformed音声の4 modeと、既存q22 `--end-hidden-span-audio` の計5 targetをDebug／ASanの対象として実行し、**各5/5 PASS**。これは限定target試験であり、FE最終変更後の全体回帰ではない。先行の全体 **243/243** はこのaudio fixture追加前の結果で、最終FE変更後に全体は再実行していない。`tools/docker/check.sh` の全体検証は `AddressSanitizer:DEADLYSIGNAL` で停止し、全体PASSとは扱わない。
- **隔離実LE**: ネットワーク無効、read-only rootfs/source/product/runtime、capability削除、UID 1000、fresh tmpfs store、実ホーム・実設定未mountでq26 probeを実施。確認できたのは1本文・9 resources（SOUNDなし）。3つの正常語シナリオで114、本文734 units（SHA prefix `cefd68c2b93e`）、辞典「ジーニアス和英辞典 第3版」を取得。対象語に応じたq25 interleave後も挙動を確認し、同phase再送・STATE後・ESC後のone-shot再要求はE_STATE。COMMIT/FORWARDは0件。q26 operationごとのstore diffはadded/removed/changedなし。一方phase全体では初回romaji TYPE時にfresh storeのユーザー辞書・`atokau.dar`が生成され、`atokch.bin`に変化があり、これはq26起因としない。辞典未収載の語はE_STATE。
- **確認範囲の境界**: q19/q21/q22の実LE full dispatchではなく、合成host境界での共有resource経路確認である。実LEのSOUND、実LEのq19/q21/q22 full dispatch、大容量resourceの実LE分割、FEからq26音声chunkを実LE経由で配送する一気通貫、実GUI（native Wayland／XWayland、KWin、実Fcitx5）は未確認。合成fixture・隔離CLI成功を実GUI成功とは扱わない。
- 主な証跡: `/tmp/opencode/review-type26-resource2/{indep-run.log,indep-asan.log,unit-run.log,fe-build/ctest.log,real-le/run.log,real-le/out/result.json,real-le/out/preflight.txt}`。独立harness両ログSHA-256は `48b34d0c5c0222f6b2a69a56d79de4ae9811411fa0b7dd93a311eecfc220c9c9`、unit logは `45c1cf397ddd7cad166a262086b9868a9ddec14d58a2d80acb9dad5f6be1eff4`、FE CTest（13件）は `962e51b24c5005783d8c1b4baa38c2e24c93eef67885683d0fc79406fec711eb`。既存証跡の上書き・他ファイル編集・commitは行っていない。

### 2026-11-16 type26 schema2 capabilityと115 advisory通知のFE回帰

- type 26のencodeは既存schema 1に加えてschema 2 capabilityを許可し、それ以外のschema・payload長・session 0は引き続き拒否する。Engineの送信schemaは変更せずschema 1のまま。現workerのschema 2／type 115生成・隔離動作は未実装のため、この変更で実worker動作を有効化していない。
- type 115はschema 2 type 26、および正確なEsc KEY三つ組（keyCode 27、keyChar `0xff1b`、modifier 0）の要求に限りbest-effort受理する。要求ID不一致は従来どおり接続fail-closed。115の非zero source sessionはrequest sessionと異なっても通知payloadに保持し、payload不正通知だけを捨ててtransactionを継続する。旧workerのschema 2 `E_REQUEST`後の通常KEY継続、実Esc後の次KEYも回帰確認した。
- Docker `atok-x3-fcitx5:resolute`、network無効・capability全削除・UID/GID現ユーザー、製品資産／実home／GUIなしのfresh DebugとASan構成で対象を新規configure/build。`detail_protocol` と `fcitx_ipc` はDebug **2/2 PASS**、ASan **2/2 PASS**。ログ `/tmp/opencode/schema2-115-followup-20261116/final-targeted.log`（build dirも同じ管理外ディレクトリ内）。
- 全CTest、実worker／実LE、実GUIは今回の検証範囲外。変更は未commit。既存 `D AGENTS.md` と未追跡RED testは保持。

### 2026-11-16 worker 入力隔離基盤の独立再レビューと検証

- 対象はHEAD `a701cab` と未commit差分。独立レビュー `/tmp/opencode/review-quarantine-20261116b/REVIEW.md` は15項目の独立fixture検査を含み、前回の重大回帰（ERROR時にSNAPSHOTを送る）は修正済みで再現しなかった。隔離中の通常入力・lookup抑止、正確Esc成功時の `115(schema=1,reason=2) → 空SNAPSHOT → DONE(0)`、失敗時の隔離維持、session境界、destroy・table境界等を確認。worker隔離基盤はfixtureからのみ直接起動され、production multiには未接続、schema 2は未受理。
- 独立レビューでFEの潜在契約問題を確認。internal reset用の正確Escに115が返ると現行 `Engine::handleInputReply` はabortする。REDは `/tmp/opencode/internal-reset-red.log` に記録（実Esc 115で `RED_EXIT=134`）。修正後のDebugおよびASan/UBSan/LSanはそれぞれGREEN（`/tmp/opencode/internal-reset-debug.log`、`/tmp/opencode/internal-reset-sanitize.log`）。現行resetは隔離中の空STATEからinternal Escを送らないため、この経路は通常到達しないが、FE配線前に115の扱いを契約化する必要がある。
- 親の最終readonly FOP suiteは、Docker内でsource read-only、IIIMF read-only、UID 1000、network noneの条件で全件PASS（2026-11-16）。実行物は `/tmp/opencode/quarantine-suite-final/unit`。旧IIIMF path誤り、fixtureのrequest_id誤assertに起因してsuite一式が失敗した試行は、この最終成功とは区別する。
- FE全CTestは247件中240件の時点でtimeoutし、完走していない。実LE・実GUI（native Wayland／XWaylandを含む）は未検証。独立レビュー・Docker fixtureの成功を実環境での入力成功とは扱わない。

### 2026-11-16 未接続host correction capture／verify基礎

- HEAD `fd9b8f9` と差分の独立レビューは `/tmp/opencode/host-correction-review-3/REVIEW.md`。実 `le_host.c` を使う合成試験で、異なるpathのslot回転、path不一致の優先分類、表示hash、one-shot grant再設定後の不正入力検査を確認し、新たなblockingは見つからなかった。snapshot一致はadapter可視状態の部分一致であり、LE内部状態やCOMMIT／FORWARD不発の証明ではない。
- Docker 32bit readonly FOP一式は成功。Debug CTestは逐次 **235/235 PASS**。並列実行では `/tmp/opencode` を共有するfixtureの競合により1件失敗し、単独・逐次では成功。32bit合成probeのASan/UBSan/LSanも成功した。
- `select`／`restore` は常に失敗するstubで、本番dispatchには未接続。直接注入された重複pathをcaptureが集約するため、将来のselect／restoreではpathの一意解決を別途検査する必要がある。手動のselect-mutationおよび複数辞典REDは完成機能の合格試験ではない。
- 今回のcapture／verify差分について製品LE、実GUI、実入力は未検証。通常schema 1・q19／q21／q22の回帰確認は合成fixtureによるものである。

### 2026-11-16 未接続host correction select／restore

- HEAD `cde7c74` 上のhost-only差分を、実 `le_host.c`／adapterとfake LEで検証。独立レビュー `/tmp/opencode/host-correction-select-restore-review-20261116/REPORT.md` のevent path所有権の指摘を修正後、独立probeは64bit通常・ASan/UBSanとも20/20 PASS。修正後ログは同ディレクトリの `indep-current-64bit.log`。
- Docker network無効、UID 1000、外部IIIMFとrepoを読取専用として32bit readonly FOP一式が成功。select／restoreの対象13モードは通常・ASan/UBSanとも成功した（`full-fop-32bit-current-rerun.log`）。途中のtmpfs設定不備とpasswd未設定による失敗は最終結果と区別する。
- pathの一意解決、slot回転、既存action保持等は合成fixtureで確認した。host単独ではCOMMIT／FORWARDの不発を保証できず、workerの外側scope・深さ管理・隔離への接続は未実装。本番dispatchにも未接続。action overflow時には既存actionが失われ得る既存仕様に注意する。製品LE、実GUI、実入力は未検証。

### 2026-11-16 `4e9e615` 実機導入・利用者確認

- `4e9e615` 時点のRelease版を導入。事前に現行731ファイルをmanifestと照合して復旧stageを `/var/backups/atokx3-fcitx/pre-4e9e615-20261116/` に保存し、利用者がFcitxを停止した後に正式installerで入れ替えた。導入後731ファイルはmanifestと一致。Docker Debug CTestは適切なhelperパス権限で **232/232 PASS**。先行の67件失敗はグループ書込み可能な試験ディレクトリを安全検査が拒否したためで、negative controlでも同じ警告を再現した。
- 利用者は三省堂・明鏡・ジーニアス等のリンクが開け、他も問題ないと報告。一方、Endを押さず自動表示された辞書ウィンドウに限り、Endによるタブ送りができないとの報告あり。アプリ名やnative Wayland／XWaylandの別は未報告。自動表示以外との原因比較は未実施。

### 2026-11-16 dictionary query scope の深さ管理（RED→GREEN）

- HEAD `d0aade4` と親追加RED `tests/unit/test_dictionary_nested_scope_red.c` に対し、`src/worker/worker_dictionary.c` の `dictionary_query_begin/end` をbooleanから深さ管理へ変更した。最外のbeginだけが`output_seen`をresetし、内側のendはactiveを維持、最外end後も結果を照会でき、次の最外beginでのみresetする。余剰endは深さを負にせず無視する。通常のq19/q21/q22/q26経路のbegin/end対は変更していない。旧boolean実装をrepo外copyへ戻した対照実行では、親REDがline 14、追加depth試験がline 44でabortし、RED→GREENを確認した（`/tmp/opencode/dict-nested-green-20261116/out/red-sensitivity.log`、SHA-256 `ac75a4f4ae79661597e34226e878cfa4004c6b242990df482f28b896a77ff216`）。
- 回帰を追加した。`tests/unit/test_dictionary_nested_scope.c` はdepth 3での出力発生、内側cleanup後のactive／output_seen保持、通常の連続scope、endなしbeginや余剰endの不正balanceを検査する。`tests/unit/test_detail_dispatch.c` は実`main.c`の`output()`と同じTUで検査し、nested scope中のCOMMIT／FORWARD抑止、内側end後も抑止継続、最外end後の解除、次のbeginでのresult resetを確認する。両fixtureと親REDを`tests/unit/test_readonly_fop.sh`へ登録した。
- Docker `atok-x3-test:bookworm`、`-m32`、network none、capability全削除、`--no-new-privileges`、UID/GID 1000、最小passwd/groupのread-only bind、外部IIIMF read-only mount、repo外の書込み可能copyで`tests/unit/test_readonly_fop.sh`を実行し、**全件成功**。新規nested fixtureの通常32bitとASan／UBSan 32bitも成功した（`ASAN_OPTIONS=detect_leaks=0`。LSan成功とは扱わない）。本番`tools/build_worker.sh`も同条件で32-bit workerをビルドできた。ログ: `/tmp/opencode/dict-nested-green-20261116/out/readonly-fop-full-final.log`（SHA-256 `f1ea0f1dc0abbd66cb80c0b2e4a080ced113fd4f5d9524124e95a5f1921f5de0`）、`target.log`、`dispatch-targets.log`、`worker-build.log`。
- 変更は`src/worker/worker_dictionary.c`、`tests/unit/test_dictionary_nested_scope.c`（新規）、`tests/unit/test_detail_dispatch.c`、`tests/unit/test_readonly_fop.sh`、`docs/evidence/REPORT.md`。既存の`D AGENTS.md`、REPORT既存差分、`tests/unit/test_type26_resource_host.c`、未追跡`tests/unit/test_type26_multidict_restore_red.c`は保持した。commitはしていない。schema 2、多辞典、隔離動作には接続していない。実LE、実GUI、実入力は未検証。
# schema2 span transaction: independent non-blocking coverage follow-up (2026-11-16)

独立レビュー `/tmp/opencode/review-schema2-independent-20261116/REPORT.md` の非blocking指摘を受け、
worker fixtureへ `WORKER_Q26_TX_DETAIL_ONLY`、`request_flags!=0`、profile読取失敗時の全path順fallbackを追加し、
実 `le_host.c`＋synthetic LE fixtureへ「入力状態は無傷だがrestoreのみ拒否」のケースを追加した。
profile読取失敗では、設定順が利用できないためfull path順へ倒れることを確認する。
非zero flagsはLE操作前に`STALE`拒否。detail-onlyは結果を空にして拒否する。
restore拒否も入力bytesが保持されていても成功扱いせず、部分結果を返さない。

Docker検証: `atok-x3-test:bookworm`、32-bit、`--network=none`、read-only root、
UID 1000と合成passwd/group、IIIMF source read-only。追加した4 modeを通常版および
ASan/UBSan（`detect_leaks=1`）で全件実行し、すべてGREEN。
独立レビューが記録したreadonly suite全体の先行成功結果は同レポート参照。
今回も製品LE・実home・GUIは使わず、本番dispatch接続・commitは行っていない。

schema2 display-only ID `span-only:N` は応答内位置であり、取得集合の変化で同一pathの番号も変わり得る。
capture時のpath dedupとtransaction側の曖昧provider解決拒否は別段階として`docs/ipc-v1.md`に明記した。
`le_host.c`の意味不変な書き換えはHEADの形に戻した。既存の未追跡RED fixtureおよび削除済み`AGENTS.md`は保持。

### 2026-11-16 schema2 current-span FE decoder

- schema2の114をFEで検証・保持し、要求と応答のschema、selected index、表示専用ID、資源状態を照合する。通常辞典のリンクsourceにはspan-only IDを使わない。FE要求・viewer・worker dispatchへの本番接続はまだ行っていない。
- 独立レビュー `/tmp/opencode/atok-schema2-fe-review-20261116-01/REVIEW.md` では、実worker rendererから実FE decoderへの受け渡し、wire matrix 39/39、async probe 81検査、protocol probe 74検査、worker readonly FOP全体が成功。full FE CTestは変更前後とも246/247で、同一の `fcitx_installed_help_menu_missing` が失敗した。表示関連48/48は変更前後とも成功。
- 製品LE内部・実home・実GUI・native Wayland／XWaylandは未検証。試験環境のディレクトリ権限による初期失敗は適切な権限で再実行して区別した。

### 2026-11-16 schema2 current-span FE表示基盤

- schema2の複数entryはselected indexを初期タブに使い、span-only IDのリンク操作は検索せず取消す。schema1のpreferred dictionaryと通常リンクは維持する。schema2要求はテスト専用opt-inに限定し、本番dispatchは未接続。
- 独立レビュー `/tmp/opencode/schema2-fe-review-20261116/REVIEW.md`: Docker Fcitx5全CTestはDebug・ASan/UBSanとも248/248、worker 32-bit readonly FOP全体も成功。合成Engineとhelperで2辞典、選択index 1、リンク取消、worker検索なし、helper維持を確認した。
- 実Qt viewerでのspan-only複数タブ操作、実LE schema2 end-to-end、実GUI・実homeは未検証。

## 2026-11-17 span link anchorのviewerパリティ再監査

- `span_link_anchor_contains` は表示本文中の辞書リンクだけを検索許可するhelperとして実装した。viewerの実 `src/detail/detail_model.cpp::renderMarkup` と突き合わせた独立レビューで、初回は引用符を考慮しないタグ終端・commentの独自スキップ・複数空白の扱いにより5件のfalse positiveが見つかった。タグ終端をviewer同様quote-awareにし、commentを特別扱いせず、tag name直後の空白規則を合わせて5件を修正した。その後の再監査で `<a/href=...>`、`<A/href=...>`、単引用の3件が追加で見つかったため、tag nameの終端を`/`ではなくviewer同様whitespaceだけに修正し、regressionとdifferentialへ登録した。各段階の独立報告は `/tmp/opencode/review-span-link-anchor-20261117-01/REPORT.md`、`/tmp/opencode/review-span-link-anchor-recheck-20261117-01/REPORT.md`、`/tmp/opencode/review-span-link-anchor-recheck2-20261117-01/REPORT.md` に保存されている。既存の報告・証跡は変更していない。
- 最終独立再監査は実viewer parserと46ケースを比較し、45一致・false positive 0・over-reject 1（後述の257文字語）を報告した。さらに229,637件の組合せmatrix、59,016件の単一文字mutate、50,000 body×8語のrandom differential fuzzでいずれもfalse positive 0を確認した。slash偽タグを含むfuzzの前回結果も50,000×8比較でfalse positive 0。worker helperの32-bit Docker normal/ASan・UBSan test、境界probe、CMake span-link CTestも通過した。これらは合成markupと実viewer parserの比較であり、製品データを使った確認ではない。
- lone high/low surrogateを有効anchorの後ろに置くnegativeを追加し、UTF-16 validatorを無効化するmutantがrepo redで検出されることを確認した。`MAX_BODY`を超えた長さのfixtureは早期gateの回帰検出に有効だが、参照領域を意図的に小さくしているため、gate削除mutantはplain実行では必ずしも失敗せず、ASan/UBSan実行でout-of-boundsとして検出される。したがってこの境界回帰の検出保証はsanitizer runnerに依存する。
- helperの`MAX_WORD=256`制限は維持しているため、257文字の語は拒否する一方、viewerはその語をリンク表示する。これは独立corpusで確認された唯一のover-rejectであり、helper側の明示的な安全上限である。body全体の不正UTF-16拒否もfail-closedであり、viewerの置換表示とは入力次第で差があり得る。
- **未接続・未検証範囲**: helperはproduction worker経路から未接続で、実際のLE本文・実ATOK・実home/store・実GUIでは試験していない。実LE、Fcitx5 GUI、native Wayland/XWayland、KWin上での入力・表示も未検証。今回の結果をproductionのリンク認可成功や実環境動作の証明として扱わない。変更は未commit。

## 2026-11-17 q26 link root provenance API / audit follow-up

- 独立監査 `/tmp/opencode/review-q26-link-root-provenance-20261117-01/REVIEW.md` のA–H／GCを受け、publishにq26 status OK・render・audio・reply成功を全て明示するcaller tokenを必須化。publish失敗は旧rootをinvalidateし、q26 failure/unproven/quarantineでは公開 `host_span_link_invalidate` を呼ぶ契約にした。publish/capture双方でoutput-sequence overflowを拒否し、root capture時はprovider pathの重複を一意解決拒否する。
- rootは `host_session` あたり単一スロットのまま。READY/IN_USE等のpage table、non-root entry、body hashは未実装と明記。成功copy先はゼロ初期化またはclear済みの所有captureとし、copy開始時に既存所有分をclearする。root capture後に既存search/restoreを実fake-LE fixtureで実行し、EXACT search→NORMALIZED restoreとone-shotを確認した。
- 実host fixtureで、q26 source解放後のdeep copy、other session拒否、空／非空prefix、B1非空→空拒否、preedit/feedback/caret/key/revision/display/path/provider/heading/body/prefix drift、duplicate provider、overflow、publish drift／失敗後invalidate、KEY/focus/lookup/invalidate、destroy・同ID再作成を確認。q26の既存capture/verify/republish条件、worker/main.c、FE接続は変更していない。
- Docker32 `atok-x3-test:bookworm` のreadonly FOP全体をplainおよびASan/UBSan/LSan（`detect_leaks=1`）で実行し、exit 0。追加provenance fixtureも両構成で成功。条件はnetwork無効、read-only root、capability全削除、no-new-privileges、core無効、UID/GID 1000、synthetic passwd/group、IIIMF read-only、exec可能な一時scratch。CMake `atok-x3-fcitx5:resolute` 全target buildは100%成功、`span_link_provenance` CTest 1/1。
- mutation 10種（publish success token、one-shot、explicit invalidate、invalidate free、KEY/focus/destroy hook、unique path、overflow、failed publish時旧root保持）を実行し全て検出。ASan/LSanを含む。gcなしlinkでも `span_link_anchor.c` 明示依存を含めbuild/CTest成功。
- 実LE、製品資産、実home/store、GUI未使用。production caller未接続、commit/stageなし。

## 2026-11-17 q26 schema2 dispatch root publication

- `correction_span_reply` は受理済みschema2 queryの入口で既存root proofをinvalidateし、captureをtransaction後に破棄せずrender・audio・114送信まで保持する。capture/transaction/render/audioの失敗ではcaptureをabortし、入力未証明時の既存quarantine分類と通知を変えていない。
- render成功・全audio成功・114送信関数の正常復帰を直接確認した後、単一箇所でcapture rootをpublishする。publish失敗後にERRORへ変更せず、すでに送った114を維持する。publish tokenはcallerの生戻り値に基づく自己申告であり、session/request/captureへ結び付く証明ではない。
- fake-LE dispatch fixtureはaudio時点と114送信時点ではroot未公開、次のSNAPSHOT時点では公開済みを確認する。加えて114後publish拒否でも114成功・ERRORなし・rootなし、既存rootの置換、capture/audio/select/output失敗時の旧root失効、空prefixの成功、session分離、one-shot、abort capture拒否を追加した。CMakeとreadonly FOPのplain／ASan/UBSan/LSan実行一覧へ登録。
- Docker `atok-x3-fcitx5-m32:resolute`、network none、UID/GID 1000、合成passwd/group、IIIMF read-onlyでreadonly FOP全体がexit 0。追加9 modeは32-bit plainとASan/UBSan/LSan（`detect_leaks=1`）で全成功。CMake全target buildは `atok-x3-fcitx5:resolute` 内で100%成功し、最終schema2 transaction/host/audio CTestは103/103 PASS。ログは `/tmp/opencode/q26-publish-20261117-01/{fop-final.log,cmake-build.log,ctest-final.log}`。
- 実LE、製品資産、実home/store、実GUIは未使用。commitなし。

## 2026-11-17 q26 link root provenance 2nd review follow-up

- 独立レビュー `/tmp/opencode/review-q26-link-root-provenance-20261117-02/REVIEW.md` の未固定gateをfixture化: token magic拒否、publish時output overflow拒否、copy `dst==src`拒否、capture root snapshotのallowed-count健全性拒否、link captureをq26 rootとして再publishする拒否。非空prefix `a` のroot capture→EXACT search→EXACT restoreもfake-LE統合fixtureに追加。
- 明示success tokenは固定magicとcaller自己申告のstatus/booleanであり、session/request/captureに結び付かず再利用可能。rc/render/audio/sendの実成功を証明する機能ではない。header・HANDOFF・本記録に限界を明記。将来のproduction callerは `correction_span_reply` の単一箇所に閉じ、生q26 rcとrender/audio/send戻り値を直接検証し、114送信後にpublishする。114送信後のpublish失敗では後続ERRORを送らず、既送114を維持しlinkだけ無効とする。各失敗・quarantine・publish未実施経路では明示invalidateが必要。worker/main.c・FEへの接続はしない。
- `reply_succeeded`は成功したsend関数から戻った後にだけtokenへ設定する契約で、現在のsend失敗はworker終了となるため、production callerでの値は実質常に1。token自体は安全性証明ではなく、呼出順序・生戻り値の検証を置き換えない。
- Docker32 `atok-x3-test:bookworm` のreadonly FOP全体を再実行し、plainおよびASan/UBSan/LSan（`detect_leaks=1`）ともexit 0。追加fixture単体も両構成で成功。5 gate mutant（magic、publish overflow、self-copy、snapshot generation健全性、link capture再publish）と、非空prefixの不一致受理 mutantを実行し、6/6を検出。CMake targetはgcなしlinkでbuildし、関連CTestは2/2 PASS。

## 2026-11-17 root publication dispatch 独立レビュー追修正

- 独立レビュー `/tmp/opencode/review-q26-root-publish-20261117-01/REVIEW.md` は当時の差分8ファイルをrepo外copyで確認した。レビュー実行時の関連CTestは133件中22件失敗だったが、未commit差分なしのHEAD baselineでも失敗22件の名前集合が完全一致し、今回差分による増加は0件。全22件はdetail helper/隔離一時領域に関する `FAIL mkdtemp` であり、全体CTest成功とは扱わない。レビュー時のFOPは32bit plain＋ASan/UBSan/LSanでRC=0、CMake全target buildもRC=0。独立証跡は保持し、上書きしていない。
- capture失敗fixtureの名称をgrant消費後の再queryに合わせ、実際にKEY grantを再armした後、負caret driftでcapture拒否を確認する別modeを追加。さらにrender、audio、transaction select、入力drift、outputを含む失敗経路で、test-only abort wrapperが呼出数・capture active状態・owned path/body/prefix/feedbackを計数し、plainでも明示的abort欠落を検出する。productionのLE認可や安全条件には変更なし。
- 感度確認: audio failure経路のabort呼出を削除するmutantはplain fixtureでabort count不一致として検出。114送信後のpublish失敗を `E_ENGINE` に変えるmutantも `dispatch-schema2-publish-fail-after-114` のplain fixtureで検出し、114後のERROR不発契約がテストされていることを確認した。最新ログは `/tmp/opencode/q26-publish-review-fix-20261117-01/{fop-final.log,modes2.log,cmake-test-final.log,mutant-abort-final.log,mutant-publish-final.log}`。
- tokenは依然固定magicとstatus/booleanの自己申告でありsession/request/captureにbindされない。publish先host APIのlive verifyとcallerの順序・生戻り値確認が実際のgateで、token自体を証明・認証機構とは扱わない。
- 実LE、製品資産、実home/store、実GUI/native Wayland/XWaylandは未検証。fake-LE、Docker FOP、CMake/CTest結果を実入力・実リンク動作の証明とは扱わない。変更は未commit。

### 2026-11-17 q26 root publication review fixes: final verification

- capture失敗modeを `grant-consumed` と命名し、既存KEY grantをcaptureが消費した後の再queryで拒否される実態をfixtureコメントにも明記した。別 `capture-drift` modeはKEY grantを再armしたうえでcaret driftを起こし、captureが拒否され旧rootも失効することを確認する。
- `test_type26_schema2_audio_red.c` 内だけのtest seamでworker callerの `host_correction_abort` 呼出数、abort時のcapture active、owned path/body/prefix/feedbackを計数。render/audio失敗、transaction select/input/output失敗をplainでも識別し、capture begin拒否ではcaller abortが不要なことを別assertで検査する。production実装の認可・capture条件・LE安全検査は変更していない。
- 追加11 modeをDocker32 plainおよびASan/UBSan/LSan（`detect_leaks=1`）で成功。audio failure時のabortを除去したplain mutantはabort計数不一致で検出。114後のpublish失敗を `E_ENGINE` 化するplain mutantは、114送信済み・後続ERRORなしのassertionで検出した。最終readonly FOP全体もexit 0。
- 最新CMake全target build成功、関連CTest 105/105 PASS。条件はnetwork無効、read-only root、capability全削除、no-new-privileges、core無効、UID/GID 1000、合成passwd/group、IIIMF read-only、build/logはrepo外scratch。ログ `/tmp/opencode/q26-publish-review-fix-20261117-01/{fop-final.log,modes2.log,cmake-test-final.log,mutant-abort-final.log,mutant-publish-final.log}`。
- 独立レビュー時点の22 CTest失敗は未commit差分なしHEAD baselineでも完全同一。これは既存 `FAIL mkdtemp` 環境失敗であり、後続の新CTest 105件対象試験とは範囲が異なる。tokenは固定magicと自己申告でsession/request/captureに結び付かず、証明・認証機構ではない。実LE、製品資産、実home/store、実GUI/native Wayland/XWaylandは未検証。commitなし。

## 2026-11-17 選択rootからの一段span link取得

- HEAD `829d9ca` の未commit差分に、q26 schema2で選ばれたrootからtype 27を一度だけ実行し、リンク先を検索してrootを復元する処理を接続した。非anchor語・stale role／状態・one-shot再要求を拒否する。非選択辞典からの連続リンクは未対応。type 21の通常検索は維持し、FE schema2要求はtest opt-inのままで製品既定では有効化していない。
- 実LE隔離probeは `/tmp/opencode/spanlink-read-only-20261117/FINDINGS.md`。ネットワーク無効、製品読取専用、fresh storeで114 schema2から3件の辞典entryと資源12件を取得し、選択root本文中の実anchor「的外れ」から116 schema2（`electronic:0`、資源8件）を取得、DONE 0を確認した。今回のroot／link先に音声宣言はなく、実LEでの111音声経路は未確認。実LE probeで確認したone-shot再要求等の拒否はcapture段階に限り、その場合は後続KEYが継続した。q26/type27操作によるstore差分はなかった。
- 親実行のFE最新CTestは256/256 PASS。独立レビュー記録の253/254はFE cancel変更前の結果であり、最新結果ではない。Docker 32bit readonly FOPの最新plainおよびASan/UBSanは親実行でPASS。restore失敗または資源取得中のinput driftによる隔離はfake LE試験で確認したもので、当該sessionはEscapeまで保護され、他sessionとworkerは継続する。outputのみでは隔離せず同session入力を継続する。要求中でない116は局所破棄し、入力IPC接続を維持する。通常headless同音語の失敗は該当証拠ログがないためbaseline確認済みとは扱わない。
- 実LEの音声111 end-to-end、実GUI・native Wayland／XWaylandは未確認。独立レビュー `/tmp/opencode/spanlink-read-only-20261117/FINDINGS.md` にFE cancel前の試験結果が含まれる点に注意。未commit。既存証跡は上書きしていない。

## 2026-11-18 span link 一段取得 ordered restore 実LE証跡追記

- 実験証跡は `/tmp/opencode/spanlink-restore-r4-20261118/evidence/FINDINGS.md`。`HEAD e07d73e`と未commit差分をrepo外へコピーしてDocker内ビルドし、3試行それぞれfresh worker／fresh storeで実施。network無効、製品資産・runtime read-only、実ホーム・実GUI不使用。repo側のHEAD、作業ツリー、検査対象source hashに試験前後の変化はない。ただし、試験時に記録したsource hashは弱参照防御の変更前の値であり、その後sourceは変更済みのため現行sourceとの同一性を示さない。
- 3試行（新明解「笛[3]」「適[3]」、広辞苑「敵」）すべてq26 schema2の`selected_index=0`に対し、sourceはそれぞれ2、2、1で、選択表示順とsourceが異なるケースだった。q26は3辞典で、q26応答の音声111は各1件。type 27応答は各1件の116（schema2、result=1、resource_count 3/10/15）、done=0、errorなし。type 27に付随する111は各0件。
- q26後とtype 27後のsnapshotは3試行すべて一致（preedit 20 units、feedback一致）。その後の通常SPACEはdone=0、115なし、commitなしで候補表示（visible=1、total=6）へ進んだ。
- 実LEで失敗系は発生させていない。復元失敗・入力未証明時の対象session隔離、他session継続、Escape復旧、資源出力後のLE操作停止はfake fixtureでの確認で、実LEで確認した事実とは区別する。今回type 27の音声111は0件のため、type 27音声の実送信・順序は未確認。実GUI、native Wayland、XWayland、実Fcitx5も未確認。
- `safety`値はrunner設定を示すものであり、実LE失敗系の試験を意味しない。q26の表示順indexをリンク先sourceと取り違える旧root説明を訂正し、owned path対応を使う現差分と区別する。schema2要求は本番既定で有効化されておらず、非選択辞典からの連続リンクも未実装。過去のREPORT本文は変更せず、本追記のみ追加した。

## 2026-11-18 span link root lease・同一q26 rootからのtype27複数回

- HEAD `ea805af` に対する未commit差分として、q26 schema2で公開されたrootにsession内で1件のleaseを取得し、leaseが有効な間は同じ`origin_request`へのtype 27を複数回実行できる基盤とworker接続を実装した。rootごとのownerは1件であり、workerはone-shot capture API（`host_span_link_capture_root`）をtype 27経路から直接呼ばず、leaseのacquire／revalidate／capture／releaseとローカルclearだけを使う。機能検出のためweak symbolの存在は確認する。lease handle・nonce・captureはwireへ出さず、clientが指定できるのはq26 originのrequest ID、`root_source_index`、語だけである。
- 各type 27はLE操作前に、session生存、generation／nonce／owner、rootのowned path対応、raw有効辞典path集合の重複なし完全一致、verified metadata／body revision、表示hash、入力identity、未使用KEY grant、output sequenceの不変・非overflow、空prefix正常化を再検証する。nonceはhostがpublish時に採番する単調counterであり、client入力でもwire値でもない。publish incarnationの同一性のみを束縛し、q26のrender／音声／114送信の実成功を証明しない。既存publish tokenがcallerの自己申告である制約は残る。
- 失効は、受理されたq26 schema2の入口（LE操作前）、q26失敗・入力未証明の隔離経路、有効なKEY、`FOCUS=0`、DESTROY、q26再publish、output観測・sequence overflow、verified revision／表示hash／path／prefixのdriftで行う。staleなincarnationの失効はより新しいrootへ波及しない。BasicAux sequenceはsearch／restoreの消費値をrootとcaptureのhigh-water markへ引き継ぎ、複数回取得でも再利用しない。one-shot captureがleaseの履歴を継承する場合も同様で、未完了captureの旧sequenceは拒否する。
- 116はsearchとrestoreの成功後だけ送る。output観測時は116を送らず`E_STATE`とし、対象sessionの入力は保持する（隔離しない）。入力identityのdrift、search／restoreの失敗は116を送らず対象sessionを隔離し、他sessionとworkerを継続する。type 27は115通知capabilityを持たないため、この隔離は追加通知を伴わない。115 reason通知とEscape復旧はschema2 type26のcapability opt-inがあるsessionに限る既存契約のままである。
- fake fixtureは同一q26 rootへの2回のtype 27で、各回1件の116（schema2、result=1、`electronic:1`）、音声111各1回、BasicAux sequenceの単調増加、root復元（selected=0、body復元）、rootのgeneration／nonce不変、隔離なしを確認した。lease単体fixtureは、復元後の再検証、one-shot互換、output overflow拒否、未消費KEY grant拒否、acquire失敗時のhandle破棄、空prefix正常化の受理、不正prefix拒否、sequence非再利用、one-shotへの履歴継承、未完了captureの旧sequence拒否を確認する。
- Docker 32bitの合成fake LE環境（network無効、capability全削除、no-new-privileges、core無効、UID/GID 1000、合成passwd/group、IIIMF source read-only）で、readonly FOP全体を現行sourceからビルドして実行し、exit 0だった。host 4 suite、lease fixture、dispatchのlease再取得modeを含み、plainとASan／UBSan／LSan（`detect_leaks=1`）で成功した。ログは `/tmp/opencode/lease-doc-20261118/fop3.log`。これは合成LEとfake fixtureの結果であり、実LE・実入力・実GUIの動作証明ではない。
- 実LEの最新証跡は旧one-hop成功3例（`/tmp/opencode/spanlink-restore-r4-20261118/evidence/FINDINGS.md`、`HEAD e07d73e`当時）に限る。lease再利用、type 27に付随する音声111、失敗系は実LE未実測。実GUI、native Wayland、XWayland、実Fcitx5も未確認。schema2要求は本番既定のopt-inのまま。別ページを起点とする連鎖リンク、過去ページ再開、リンク先を新rootとする連続リンクは未実装で、rootはsession当たり単一slotのままである。
- `docs/ipc-v1.md` のtype 27節を現契約へ更新し、「one-shot rootの再利用は`E_STATE`」という旧記述を、lease有効時の複数回取得と失効条件の記載に置き換えた。source/testは変更せず、commitもしない。既存のREPORT記録は上書きせず、本節を末尾へ追記した。

## 2026-11-18 span link root lease・同一q26 rootへのtype27複数回 実LE確認

- 隔離試験の証跡は `/tmp/opencode/spanlink-lease-r5-20261118/evidence/FINDINGS.md` と `r5-summary.json`。worker SHA-256は `b339ec1d1986b7579e168f208142a97974798cba7573bdaa342fa6bbc49e6442`。repo外コピーからbuildし、network無効、製品資産/runtime read-only、実ホームを使わないfresh storeで各試行を実施した。各trialはfresh worker/store。
- 2試行とも同一q26 root（origin request 15）へtype27を続けて2回送信し、各回116が1件、DONE 0、ERRORなし、type27の111なし、q26直後snapshotとの一致を確認した。L01はsource 2「笛[3]」→source 2「適[3]」、L02はsource 2「笛[3]」→source 1「敵」。2回後のSPACEも両試行で継続し、DONE 0・115なし・COMMITなし、候補6件を確認した。
- これは同じq26 rootからのtype27複数回成功であり、二段以上のリンク先を起点にさらにたどる連鎖リンクとは異なる。連鎖リンク、過去ページ再開、リンク先を新rootとする連続リンクを実証したものではない。
- type27音声chunkの実LE配送、lease内部値（handle／generation／nonce／sequence等）、LE内部で使用したsequence、安全設定値の独立測定、lease失効等の実LE失敗系、実GUI（native Wayland／XWayland、KWin、実Fcitx5）は未確認。起動安全項目はrunner設定であり、独立測定ではない。q26側では111を1件観測したがtype27音声の証拠ではない。store操作差分は今回記録しておらず、type27単独のstore無変更を主張しない。
- 準備段階のrunner／harness停止3件は実LEの失敗結果に数えない。実LEでの失敗系は未実測のままである。source/testの編集およびcommitは行っていない。

## 2026-11-19 通常desktop trial runner安全修正・worker-only Docker確認

- 独立監査で指摘されたP0を修正した。以前の試作は`worker.sh`を`/tmp` sessionへ複製し、`worker.py`の`ROOT`を`/tmp`へ誤らせる構造だった。修正版はrepo内の`tools/gui/worker.sh`を元位置から起動し、Docker controllerの`ROOT`をrepositoryに固定する。実Fcitx runnerは今回起動していない。
- `ATOK_WORKER_BUILD_DIR`をsnapshotの`artifacts/worker32`へ明示固定し、`worker32/atok-worker`のSHA-256を起動前に検証。期待hashと実行workerのコンテナ内hashは `ce6e97a256cf405ddd265ddb271e342b1555237cb5c5be91da54017a65672b11` で一致した。snapshot addon/viewer/worker hashは既知値照合済み、CMakeCacheの`ATOK_TEST_SCHEMA2_SPAN_OPT_IN=ON`を確認した。
- sessionは`/tmp/opencode/atok-gui-*`、UID/GID 1000、mode 0700。Fcitx config/data homeはそれぞれsessionの`config`／`data`直下。worker controller内の`/tmp/opencode`はtmpfsにし、hostからは当該sessionだけをread-write、指定worker buildだけをread-onlyでbind mountする。既存`worker.py`のUID、session、peer credential、network none、read-only rootfs、cap-drop、fresh store tmpfs、製品read-only条件を維持した。host homeはmountしない。
- `worker.sh`へ任意の一意controller container nameを渡せる小変更を追加した。trial runner cleanupはその名前だけを停止し、controller内の既存`worker.py`がfresh worker containerを停止する。予期せぬFcitx／worker終了は非0で終了する。fake試験5件はlive-Fcitx preflight拒否、helper呼出しのrepo rootとmount/build path、private HOME/XDG/FCITX config/data、Fcitx unexpected exit、worker readiness／unexpected exit、TERM cleanupを確認。旧`start-private-trial.sh`は`UNSUPPORTED`のまま保持し、旧disabled testも3件成功した。
- 2026-11-19に既存helper経路を実Dockerでworker-only起動。Fcitx起動・停止なし。socket owner UID/GID 1000、mode 0700。worker containerは`1000:1000|network=none|read-only rootfs|cap-drop ALL|HOME=/tmp`、fresh `/var/lib/iiim/le/atokx3` tmpfsを実inspectした。`/worker` mount sourceは上記snapshot build、read-only。controllerをstop後、controller／worker両containerが終了した。LEの変換やGUI入力は送っておらず、実LE機能・実GUI受入とはみなさない。
- 実行前から通常Fcitx PID 1973が動作していたが、runnerは呼ばず、プロセスを変更しなかった。従って通常desktopとのdisplay／session bus共有、継承環境変数による影響、実GUI／native Wayland／XWayland、addonの実起動・fallback拒否は未確認。最終差分の独立監査が完了するまでGUI runnerを実行しない。ログ・fresh sessionは検証後に自分が作成した専用範囲のみ整理した。
- `docs/gui-private-trial.md`へP0修正、実worker-only測定、未確認境界を追記。CMakeListsの既存schema2 compile-option差分は保持。stage／commitなし。

## 2026-11-18 span link 二段探索 host試作 監査・修正追記（commit `85a30f8`）

- 独立監査（読み取り専用、`/tmp/opencode/audit-src/chain_scratch.c` と `/tmp/opencode/overflow-audit/overflow_red4.c`／`contract_next_red.c` のprobe）で、未commitの二段探索試作に次の欠陥を実測した。①`host_span_link_search_next` のoverflow先行分岐が同一性gateより前に `host_span_link_invalidate`＋capture clear を実行し、stale captureの呼出がより新しいrootを消してlease releaseを失敗させる。②`host_session alias=*S` 経由の同一呼出がalias memcpy経由でregistered session所有のroot bufferをfreeし、ASanでheap-use-after-free（`correction_same`）とdouble-free（`correction_text_clear`）を記録。③hop-less captureや未登録session（id==0）のoverflow呼出もrootを壊し、`span_link_root_invalidate` の無条件採番でhost全体のroot nonce counterを消費する。④hop途中のlease revalidateはverified revisionsがrestore時のみ前進するため原理的に失敗し、rootを死亡させてcaptureを孤児化する（by designとして明文化が必要）。⑤`link_hop.depth` に上限がなくuint32 wrapがあり得る。⑥chain testがどのランナーにも未登録だった。
- 修正（commit `85a30f8`）: 入口を sticky output_seen → 同一性・incarnation・hop有効ゲート → depth cap（`HOST_SPAN_LINK_MAX_HOP_DEPTH=4`、`search`／`search_entry` 含む送信前拒否） → sequence・word検証 → ゲート通過後のみ overflow分岐（leased captureは既存incarnation失効経路で `ERROR`、legacy captureは capture clear＋`OUTPUT_SEEN`、いずれも送信0）へ列挙し、`search` と対称の無副作用拒否とした。拒否系で invalidate・capture clear・nonce採番が発生しないことをテストで固定した。
- 検証: tests/unit/test_span_link_chain_red.c の6用例（2hop成功・overflowのsearch分類基準・overflow停止・stale captureの新root保護・depth cap送信前拒否と拒否後restore可能・aliasのowner保護）と test_span_link_host_contract_red.c のsearch_next無副作用追加用例。Docker32（atok-x3-test:bookworm、-m32、-Werror、UNDEBUG、network無効）plainとASan・UBSan・LSan（detect_leaks=1）でchain・lease・host・provenance・restore_r3・host contractの全suite成功、readonly FOP全体（cap-drop ALL・no-new-privileges）exit 0。修正後の監査probe再実行実測: stale（`ERROR`・capture保持・新root valid・lease release 0）、hop-less（`ERROR`・root保持）、alias／foreign（`ERROR`・root・snapshot・capture不変・ASan報告なし）、sticky output_seen契約不変（LE frame 0）。
- 区別・未検証: これらは合成fake LEでのhost層契約であり、`host_span_link_search_next` のproduction caller・hop列のwire payload・FE発行ページledgerは未実装。実LEでの真の二段replay（root→第1リンク→第2リンク→復元一致）、type27音声111、実LE失敗系、実GUI／native Wayland／XWayland／実Fcitx5は未確認のまま。probe成果物は `/tmp/opencode/overflow-audit/`（ソースのみ保持、バイナリ整理済み）と `/tmp/opencode/audit-src/chain_scratch.c` にある。

## 2026-11-18 schema 2 二語連鎖 実LE確認（R7）

証跡: `/tmp/opencode/spanlink-chain-r7-20261118/evidence/r7-summary.json`。worker SHA-256 `4f1dbdb4d09cbe0fe424cd4a7977b8d30a981c9d4b889213f5a127a3273e3a59`。実LEの一試行で、q26 request 15（selected index 0）から非選択source 2を指定し、schema 2要求1回に2語「的[4]→的[2]」を含めた。116は1件（schema 2、result=1、最終語「的[2]」、資源7件）、DONE 0、ERRORなし。q26 snapshotと連鎖後snapshotは一致。続くSPACEもDONE 0、115なし、ERRORなしで成功した。store_changed_count=3。

networkなし、rootfs read-only、capability全削除、no-new-privileges、UID/GID 1000、製品runtime read-only、fresh store、実home・GUI不使用はrunner設定の記録であり、独立測定ではない。結果は一試行に限る。R6は同一rootへの別々の一段要求2回で、二段連鎖成功ではない。実GUI、実LE失敗系、type 27音声111は未確認。Docker32 FOP全体exit 0および合成試験成功は実LE検証と区別する。CMake clean buildはcmakeがないため未検証。FE page ledgerは今回の対象外。

## 2026-11-18 viewer適用ack連鎖・実LE R7/R8・最終回帰追記

- 開始時のHEADは`76ecd5a1f5291b90e52545ff4b2f982814da0629`。既存のsource／test／build差分は保持し、今回の編集はdocsだけ。stage／commitなし。
- 現差分ではcurrent-span viewerのページが実際に表示・適用された後で`navigation-applied`を返し、FEはそのackに結び付くページだけを後続type 27のsourceとして許可する。`applyAck:true`で能力交渉し、ackがない旧viewerではroot起点の動作を維持するが連鎖を許可しない。ページ台帳は最大16、word chainは最大4語。viewer／FEのprotocol更新は`docs/detail-viewer-protocol.md`、worker wire／FE契約は`docs/ipc-v1.md`に記載。
- 実LE試験はworker CLIの隔離試行であり、viewerを起動したGUI試験ではない。R7 summary `/tmp/opencode/spanlink-chain-r7-20261118/evidence/r7-summary.json` はselected index 0に対する非選択source 2、二語「的[4]→的[2]」の一試行。116 1件、schema 2/result 1、DONE 0、ERRORなし、資源7件、q26後snapshot一致、続くSPACE成功。R8 summary `/tmp/opencode/spanlink-root-source0-20261118-02/evidence/source0-summary.json` はselected index 0のsource 0、二語「的外れ→的[2]」の一試行。116 1件、schema 2/result 1、DONE 0、ERRORなし、資源12件、snapshot一致、続くSPACE成功。いずれもfresh store・network無効・rootfs／製品runtime read-only・UID 1000・実home／GUI不使用はrunner設定記録。worker hashはR7 `4f1dbdb4d09cbe0fe424cd4a7977b8d30a981c9d4b889213f5a127a3273e3a59`、R8 `f4015530310c5ede5e3bba9823f2f8b3509fb81f69d9b052c55b4eda2970ef4d`。R8の前段one-hop探索はunexpected responseで安全停止しており、成功として数えない。
- 最新Docker CTestはDebug／sanitizerとも266/266 PASSとの実行結果。ただしrunner終端でworktreeのGit監査アクセスに失敗しrunner exit 1。readonly FOP全体exit 0はviewer最終修正以前のsourceを対象にした結果で、最新差分全体のPASSと扱わない。viewer関連19件はPASS。これらの試験は実GUI／native Wayland／XWayland受入を意味しない。
- `E_STATE`単独は局所失敗とsession隔離の識別子ではなく、入力復元可否も表さない。type 27で出力が観測された場合は`E_STATE`を返して入力を保持し、隔離しない。一方、input driftまたはsearch／restore失敗は対象sessionを隔離するが、type 27は115 capabilityを持たず追加通知しない。type 26の隔離開始通知115はpayloadが8 byteの`schema=2, capability_flags`形式かつbit 0を指定した場合だけのopt-inで、4 byte schema 2／flags=0は通知を有効にしない。test buildでのFE opt-inは`ATOK_TEST_SCHEMA2_SPAN_OPT_IN=1`（該当test compile gate付き）であり、production FEはschema 1要求のまま。この試験用値を一般利用者の設定として案内しない。クライアントが`E_STATE`を受けて自動Escapeを送信する復旧契約はない。隔離中の入力に対しEscapeを自動送信しない。
- 利用者による手動確認の安全境界: 現行schema 2連鎖はproduction FEで有効化されていないため、GUIで連鎖成功を試す手順は案内しない。通常の詳細表示UIを確認する場合に限り、利用者自身が既に用意した試験環境で同一版のaddon／worker／viewerを使い、個人情報を含まない短い入力を一度変換し、既存の詳細表示の表示・タブ・閉じる動作を確認する。native WaylandとXWaylandは別々に記録し、設定・環境変数・自動起動・入力メソッド選択・ホームデータは変更しない。期待結果は、現行機能の範囲で画面表示が入力欄を妨げず、明示的な閉じる操作後に勝手に再表示しないこと。これはspan連鎖の受入ではない。異常時は追加キー（Escapeを含む）を打たず、操作を止めてアプリ名、経路、使用版、操作順、画面状態、発生時刻、該当ログを共有する。試験に設定変更が必要と判明したら実施前に確認を求める。今回は利用者設定を変えていないため復元操作は不要。

## 2026-11-19 desktop runner fork race・exact-name Docker cleanup 監査追補

- Fcitx forkから`$!`の保存までINT／TERM／HUP handlerを一時的な記録handlerにし、子PIDと`/proc` starttimeを記録後に通常trapへ戻す。停止・SIGKILL escalationの直前にもstarttimeを再確認し、PID identityが失われた場合はsignalせずcleanup不完了とする。同期fakeでenv fork直後にTERMを送信し、runner終了後にforkした同一PIDが消え、他process markerに触れないことを確認した。
- Docker cleanupはexact nameをinspectしてstateを判定する。`Created`、`Exited`、`Dead`はその完全一致名だけを`docker rm`し、running系だけstopする。controller worker CLIをreap後、両名前で短い安定不在確認を行い、遅延createを検出した場合は再度exact-name cleanupする。照会不能・残留時は成功を表示しない。selector、prune、広域削除は使用しない。fakeではCreatedと遅延createの両経路を追加確認した。
- session作成前に`/tmp/opencode`が存在する非symlink directory、実行UID所有、mode 0700であることを検査。不在・不安全はfail closed。`docs/gui-private-trial.md`に一時artifactの消失時は再構築とhash/build条件再確認が必要であることを記載。`docs/gui-trial.md`冒頭には旧runner手順を新runnerへ読み替えない注意だけを加え、旧手順本体は変更していない。
- `worker.py`にexact-name worker cleanupの状態確認を加え、Created containerは個別rm、存在が再確認されたままなら例外終了する。main validation／cleanupのmock負例4件を追加（session parent/name、IPC symlink／permission、duration、container nonce、Created removal、cleanup未確認）。
- Docker内反復: `atok-x3-test:bookworm`、UID/GID 1000、network none、read-only rootfs、cap-drop ALL、repository read-only mount、専用`/tmp/opencode`、通常ファイルのDocker socket代替を用い、`make test-gui-private-trial`を5回連続実行。各回propertyaux 12/12、disabled launcher 3/3、desktop runner 18/18、worker main 4/4 PASS。実Docker daemonへの接続はなく、Fcitx／GUIも起動していない。session root mode検査、fork signal、Created removal、同期barrierでの遅延create試験を含む。
- 実Fcitx PID 1973は停止・操作せず、実GUI runner未実行、stage／commitなし。fake試験はactivation競合や実daemon raceを完全保証しない。独立監査／GUI runner実行許可の代替ではない。

## 2026-11-19 worker controller fork race と利用者向け試験境界

- 独立監査で`worker.sh`起動のfork～`worker_pid=$!`間にもsignal raceが残ると指摘された。Fcitxと同様、INT／TERM／HUPを記録する一時handlerをfork前に設定し、child PIDと`/proc` starttimeを保存してから通常signal handlerへ戻す。cleanup冒頭はINT／TERM／HUPを無視するtrapを先に設定し、EXIT trapを解除する順にした。controller PID identityを確認できない場合はsignalしない。
- fake regressionはenvが`worker.sh`をexecするfork windowで親runnerへTERMを同期送信する。runnerが非成功signal statusで終了し、child PIDが消失、trial Fcitx未起動、fake Docker container markerなし、`Cleanup verified`で終わることを確認する。
- `docs/gui-private-trial.md`から旧「最終監査まで実行禁止」の文を更新。監査で重大な未修正欠陥は見つかっていないという評価と、ユーザーの実デスクトップ操作が未実証であることを分けて記載し、利用者が行う場合の通常Fcitx停止／activation競合確認／絶対pathの`ATOK_EXTERNAL_DIR`指定／XWaylandでの試験／Ctrl+C一度／cleanup完了待ち／incomplete時のexact container名・log確認／通常環境への手動復旧を追加した。DISPLAY／session bus共有の非sandbox、native Wayland対象外、activation非抑止、異常時Escapeなしも明記。旧`gui-trial.md`の既存手順本文は変更していない。
- worker-controller fork regression追加後、Docker `atok-x3-test:bookworm`（UID/GID 1000、network none、read-only rootfs、cap-drop ALL、repo RO、専用`/tmp/opencode`と通常ファイルsocket）内で`make test-gui-private-trial`を5回連続実施。各回propertyaux 12/12、disabled launcher 3/3、desktop runner 19/19、worker main 4/4 PASS。controller-fork直後TERMの専用fakeも全回成功。fake Dockerのみで実daemon／Fcitx／GUIに接続していない。通常Fcitx PID 1973は変更なし。stage／commitなし。
- 監査指摘修正とfake/Docker試験は完了したが、実デスクトップのFcitx停止・再起動、XWayland入力、native Wayland入力は未実施であり成功と扱わない。利用者向け限定手順は`docs/gui-private-trial.md`に記載した。

## 2026-11-20 span diagnostics reason分類・32bit CTest

- q27診断を分岐で設定する固定`diag_reason`方式へ整理した。lease slot不正とweak capability不足を区別し、検索／chain sequence、検索失敗、entry不足、資源取得、復元sequence／復元失敗、出力先行、入力状態変化、音声送信失敗を区別する。後段でreason文字列を比較して原因を推測する処理は除去した。優先順位は入力状態変化、予期しないoutput、復元失敗の順。wire、LE操作、失効・隔離処理は変更していない。
- q26は`root_published`をpublish成功時の中間状態とし、slot検証およびlease取得まで通った状態を`link_root_ready`として分けた。lease slot不正、capability不足、acquire失敗も個別reasonとした。
- Runtime CTestはstderr各行を固定許可リストと照合し、診断無効時の無出力を確認する。q26 root publish／lease ready、q27 restore failure、nonroot audio send failure、nonroot resource時のoutput、chain途中のoutputを実行時に検査し、query sentinel `word` の漏出も拒否する。CTest登録は既存の`BUILD_TESTING`および外部IIIMF source条件下とした。
- `test_type26_schema2_tx_host`およびaudio関連test targetに不足していた`src/worker/span_link_anchor.c`を追加した。fake audio callbackが失敗する`dispatch-span-link-nonroot-audio-fail`も追加し、replyなし・ERROR/DONE・root保持・隔離なしを確認する。
- 2026-11-20、Docker `atok-x3-fcitx5-m32:resolute`でCMake／CTestを実施。network無効、capability全削除、no-new-privileges、core無効、UID/GID 1000。repositoryは通常mount、`/home/khiyowa/ATOK for Linux X3/investigation`はread-only mountとし、IIIMF sourceには`/home/khiyowa/ATOK for Linux X3/investigation/source/trunk`を指定した。CMakeの`ATOK_HOST_M32_SUPPORT`はSuccess。tx、tx_host、audio、およびaudioのmissing-capability各fixtureをbuildし、標準workerも`ATOK_WORKER_BUILD_DIR=build/span-diag-m32/worker sh tools/build_worker.sh`でbuild。`readelf -h`でworkerとtx_host test executableがともにELF32／Intel 80386と確認。`ctest --test-dir build/span-diag-m32 --output-on-failure -R "type26_schema2_(tx|audio)|span_diag_runtime"`は132/132 PASS。診断OFF／許可reason一致／sentinel非漏出／音声失敗modeを含む。
- 検証用`build/span-diag-m32`は検証後に削除する。`/tmp/opencode`、既存の他者資産、実環境設定、daemon、storeは変更していない。結果はfake fixtureとDocker内32bit build/testであり、実LE／実GUI受入を示さない。stage／commitなし。

## 2026-11-20 q27 空名称復元・診断契約の監査修正

- 先行する同日作業報告の「q27診断を固定理由へ分類した」との記載は不正確だった。`entry_unavailable`が残り、entry理由の制御にも診断文字列比較を使っていたため、Python契約試験`tests/unit/test_span_diagnostics.py`に不整合が残っていた。加えて、restore前outputによる隔離とrestore後outputによる非隔離を同じreasonで報告していた。ここで訂正し、同文書の既存記録は上書きしない。
- entry取得失敗は固定subreason `name`／`body`／`identity`／`invalid`／`copy`へ分類し、理由設定済みの明示flagで制御する。q26 rootのpathが検証済みであることを前提に、表示名が空の場合だけ`dictionary_ops.read_title`へ同pathを渡す。戻り値のowned textは通常のq27終了処理で解放し、非空名の場合はread_titleを呼ばない。read_title失敗fixtureでは`E_STATE`、root復元済み、隔離なしを確認する。空名称成功fixtureでは正しいsource pathへの呼出1回、116、root復元を確認する。
- output診断を`unexpected_output_before_restore`（従来どおり対象sessionを隔離）と`unexpected_output_after_restore`（従来どおり隔離しない）に分けた。処理順・隔離動作自体は変更していない。
- Docker `atok-x3-fcitx5-m32:resolute`でCMake configure/buildと関連CTestを実行した。network無効、capability全削除、no-new-privileges、core無効、UID/GID 1000、repositoryはread-only、外部`investigation/source/trunk`もread-onlyでマウント。最後の `ctest --test-dir /tmp/opencode/q27-audit-build -R "type26_schema2_(tx|audio)|span_diag_runtime"` は **136/136 PASS**。新規fixtureはq26成功後の空名・read_title成功（`/D1.DRT`への呼出1回、116、root復元）、read_title失敗（`E_STATE`、root復元、非隔離）、通常の非空名ではread_title未呼出を確認する。診断実行時試験はrestore前outputの隔離reasonとrestore後outputの非隔離reasonを別々に検査し、無効時無出力・理由allowlist・語／sentinel漏出なしも検査する。
- `python3 -m unittest tests/unit/test_span_diagnostics.py` は **4/4 PASS**。作業中に契約testが削除済みの一般reason `unexpected_output` をまだ要求していることも検出し、before／afterの固定reason契約へ合わせた後に再実行して成功した。初回CTestは関連実行ファイル3つをbuild対象に含めなかったため **133件成功・3件Not Run** だった。3 targetを追加buildして同一CTestを再実行し、136/136 PASSを確認した。初回のNot Runはテスト失敗ではなく実行ファイル未生成によるもので、最終結果と区別して記録する。ログは`/tmp/opencode/q27-audit-{cmake,build,build-missing,build-final,ctest-final,python-final}.log`（初回CTestは`q27-audit-ctest.log`）。
- 実機・GUI操作は行っていない。これらは32bit Docker内の合成fixture／source契約試験であり、実LEや実GUIでの確認ではない。
## 2026-11-21 校正span schema 2を通常機能化（未commit）

- 校正対象spanのtype 26を常時schema 2の4 byte payload（flags=0）で問い合わせるようFEを変更した。候補なしEndのtype 22経路は変更していない。type 26の4 byte形式は隔離通知115のcapability opt-inではなく、通知が必要な利用者は従来どおり明示的な8 byte形式とbit 0を要する。FEは旧workerによるtype 26／27の`E_REQUEST`を詳細機能の失敗として扱い、通常入力を継続する。自動Escapeは送信しない。
- CMake option／compile definition、desktop trial runnerのCMakeCache gateと環境変数を撤去した。関連Engine fixtureは環境変数を未設定にし、校正span queryのschema 2、4 byte、flags=0を検査する。既存の認証済みmultihop fixtureもこの既定経路を通る。旧worker fixtureの`E_REQUEST`後も入力処理を継続し、自動Escapeを送らないことを検査する。
- 過去の固定hash snapshot trial artifactは履歴証跡であるため更新・再生成していない。過去artifactのhash検証記録は今回のsourceを含まない。
- 検証状況: source反映前のREDを実行していないため、REDでの失敗確認は未実施。Debug CMake buildの`test_detail_engine` targetはDocker `atok-x3-fcitx5:resolute`内で成功した。CTestはfixture helper executableが`/work`配下にあるため安全検査で起動拒否となり、同じ29件をCTest経由でPASSさせられなかった。実行ファイルをDocker内`/tmp/opencode`のprivate directoryに複製して全29 modeを直接起動し、校正span基本表示、既定schema 2連鎖、multi-hop、旧worker `E_REQUEST`後の通常入力継続・Escape未送信、ack／malformed／audio／stale等の正例・負例を29/29 PASS。これはCTest登録経由とは区別する。desktop runner fake Python試験20/20 PASS。別途Docker CTestのdetail/electronic/resource/span-link/span-audio protocol等9/9 PASS。初回CTestは`/tmp/opencode`不在の`mkdtemp`失敗（29件）、次のPython試験もmode準備不足で17/20失敗しており、両方の環境条件を修正して再検証した。REDでの失敗確認は依然未実施。
- 実LE、実daemon、実Fcitx、実GUI、native Wayland／XWayland入力は未確認。stage／commitなし。

## 2026-11-21 独立監査指摘の修正・旧snapshot互換／回帰再確認（未commit）

- IPCの現行説明を訂正した。4 byte schema 2／flags=0でも入力未証明ならworkerはsessionを隔離し得る。capability bit 0は115(reason 1)の隔離開始通知を送るかだけを制御し、隔離そのものの条件ではない。type 27の復元未証明も隔離し得るが115は送らない。隔離後の正確なEscape KEYによる手動復旧はcapability不要で、reason 2通知のみがcapabilityに従う。FEは自動Escapeを送らない。`current-spec.md`とHANDOFFの現況を同じ意味に更新し、HANDOFFの2026-11-18記述は当時点の記録として明示した。既存REPORT記録は書き換えず、ここへ訂正を追記する。
- desktop trial runnerは固定addon hash `c8884cdaaaeff3aaf1a99dd0c5c1492e5b641df2455106c85c0e2ae68c8968aa`等の既存検査を維持し、その検査後に限りsnapshotの`build64/CMakeCache.txt`で旧compile gate ONを確認する。固定旧addonを起動する場合だけ`ATOK_TEST_SCHEMA2_SPAN_OPT_IN=1`をFcitx環境allowlistへ渡す。これは現在のsource（常時schema 2）に追加する機能切替ではなく、ハッシュ固定された旧snapshotとの互換措置である。固定artifact自体は再生成・更新していない。fake testで環境変数伝達とgate欠落時の起動拒否を確認した。
- obsolete fixtureを再設計した。correction cancelはroot page apply-ack欠落時にlink actionをcancelする負例、schema2 multiはentry count 11の上限超過負例とした。旧workerによるtype 27 `E_REQUEST`の後も通常入力が継続し自動Escapeが送信されないfixtureを追加し、既存type 26 `E_REQUEST`の継続試験も維持した。音声宣言/chunkを選択中の`span-only:1` entryに一致させ、異なるentry IDの負例も維持した。無効化した環境変数のdead `unsetenv`とtest-only opt-inコメントは削除した。
- **RED**: HEAD `57c9f34`の旧実装を別の一時source copyへarchiveし、今回のdefault-schema2 Engine fixtureだけを載せてDocker内build／実行した。旧実装は環境変数未設定でschema 1を送信し、fixtureの「correction span cache query is fixed schema only」検査に失敗して異常終了（exit 134）。schema 2既定化前の失敗を確認した。archive copyは試験後に削除した。
- **GREEN／回帰**: Docker `atok-x3-fcitx5:resolute`内で`test_detail_engine` target build成功。補正後Engine fixture 30 modeは`/tmp/opencode`のprivate pathから直接起動して30/30 PASS（CTest登録経由ではなく、helper executableを`/work`から起動すると既存安全検査に拒否されるため）。desktop runner fake Python 21/21 PASS。detail／electronic／resource／span-link／audio protocol系CTest 9/9 PASS。`git diff --check`とrunnerの`sh -n`もPASS。
- 実LE・実daemon・実Fcitx・実GUI、native Wayland／XWayland、ユーザーデータ／store操作は未実施。stage／commitなし。既存の他者差分は変更・破棄していない。

## 2026-11-21 訂正追記: 通常化の試験件数・runner互換・確認範囲

本節は上記の既存記録を書き換えず、読み方を明確にする追記である。上から順に読むと矛盾して見える箇所があるため、時系列と最終結果をここで区別する。

- **試験件数の推移**: 通常機能化直後の節にある「29 modeを直接起動し29/29 PASS」は、その時点のfixture集合に対する結果である。独立監査対応でfixtureを再設計・追加した後の最終集合は30 modeで、`/tmp/opencode`のprivate pathから直接起動した結果は30/30 PASSだった。29/29と30/30は同一時点の相反する結果ではなく、fixture追加前後の履歴であり、最終値は30/30である。どちらもCTest登録経由ではなく、helper executableを`/work`から起動すると既存安全検査に拒否されるための直接起動である。
- **REDの状態**: 通常機能化直後の節にある「RED未実施」は当時の状態である。独立監査対応時にHEAD `57c9f34`の旧実装を一時copyへarchiveして同じfixtureを実行し、旧実装がschema 1を送って「correction span cache query is fixed schema only」検査に失敗することを確認した（exit 134）。最終的なRED確認は「実施済み（旧実装が失敗）」であり、未実施のままではない。
- **過去節の「production FEはschema 1」「本番既定のopt-in」**: これらは各節を書いた時点の記録である。現行FEはtype 26をschema 2の4 byte（flags=0）で常時送信し、CMake optionや通常運用の環境変数による切替はない。過去節の記述を現行状態として引用しない。
- **runner旧snapshot互換の履歴**: `ATOK_TEST_SCHEMA2_SPAN_OPT_IN=1`は、現sourceの機能切替でも通常運用の設定でもない。desktop trial runnerが固定旧addon hash `c8884cdaaaeff3aaf1a99dd0c5c1492e5b641df2455106c85c0e2ae68c8968aa`を起動する場合に限り、既存hash検査とsnapshotの`build64/CMakeCache.txt`で旧compile gate ONを確認したうえで渡す互換措置である。固定済みのsnapshot artifact／hashは再生成・更新していない。現sourceをbuildしたaddonにはこの環境変数は不要で、runnerも別hashではgate確認なしに渡さない。2026-11-19節の「snapshotのCMakeCacheでgate ONを確認」は、その固定旧artifactを対象にした履歴であり、現sourceの既定を表さない。
- **確認範囲**: 利用者から受領した実GUIの動作確認報告は、通常化前の試験用opt-in導入版に対するものであり、通常化（commit `e622219`）後の実GUI成功を示さない。通常化後の実GUI、ビルド一式（clean buildや配布物全体）、実LE失敗系、隔離・復旧の失敗経路、native Wayland／XWaylandを分けた入力確認は未確認である。通常化前の試験版での成功を通常化後の状態へ拡張しない。
- **store境界**: 上記の実LE・runner記録はfresh storeと製品資産read-onlyの条件下で得たものであり、実ユーザーstoreの内容変更や互換性を確認したものではない。fresh storeの操作差分についても、記録のある試行（例: 2026-11-18 R7の`store_changed_count=3`）以上に「無変更」や「安全」を断定しない。実ホーム・既存ユーザー辞書への接続は行っていない。

## 2026-11-21 通常schema2 q26/q27隔離通知のFE接続（自動試験済み）

- q26要求をschema2 8 byte payload（capability bit 0）へ変更し、workerで能力をsession単位に保持。q27で入力未証明として隔離する両経路にも、q26 capabilityが有効なら115 reason 1をERROR/DONEより先に送る。DESTROYで能力状態を消す。Escapeの自動送信は実装していない。
- FEは115をstatus areaの状態表示に反映し、「ATOK: 入力を保護中 — Escapeで手動復旧」と表示する。正確なEscapeによる同sessionの復旧成功通知を受けると警告actionを取り除く。status actionはEscapeを送信せず、単なる案内である。
- REDは`git archive HEAD`のrepo外copyに試験変更だけを移し、旧`async_client.cpp`で`--q27-quarantine-notice`を起動してexit 1（mock EOF）を確認。修正後GREENはDocker `atok-x3-fcitx5:resolute`（network none、read-only rootfs、UID 1000、`/tmp`と`/var/tmp` tmpfs）で実施。`test_fcitx_ipc`と`test_detail_engine`のbuild成功、`--q27-quarantine-notice`／`--schema2-115-tests`成功、関連CTest 5/5 PASS（q26/q27 status area表示、q27 E_STATE後のEscape自動送信なし、通常schema2、旧worker q27拒否を含む）。`test_fcitx_ipc`全体もPASS。既存q26 wire期待を28-byte frame／schema2＋flags bit 0へ更新した。`atok-x3-fcitx5-m32:resolute`（network none、read-only rootfs、UID 1000、IIIMF source RO）で`tests/unit/test_readonly_fop.sh`全体と`make worker`も成功。FOP内の`test_detail_dispatch`は復旧Escapeと隔離session以外のKEY継続をPASS。
- Escape手動復旧はAsyncClient mockで正確なEscape tripleとreason 2通知を検査し、実workerの既存detail-dispatch fixtureでも成功・失敗経路を検査した。status actionのreason 1表示、reason 2後の解除、foreign-session reason 2による誤解除拒否、同sessionの古いepoch reason 2の受理、focus lossで非表示／同session focus復帰で再表示、およびq27 E_STATEでEscape自動送信なしをheadless Engine fixtureで確認した。session ID再利用時のFE capability消去も追加fixtureで確認。実LE、実GUI、native Wayland／XWayland、実storeは未使用。
- 並行作業差分は保持。stage／commitなし。fixupは隔離基盤`5887461`またはspan link`00ef89a`（worker通知能力・隔離通知）と通常化`b6b9d3f`（FE opt-in、表示、schema 2 payload期待）への分割が可能。docsも各変更に対応して分割する案が自然だが、統合時に親側で履歴・変更範囲を照合すること。

## 2026-11-21 sanitizer fixture所有権の修正

- 本番前sanitizer失敗2件は製品コードではなくfixtureの所有権漏れだった。`test_type26_schema2_audio_red.c`は未使用providerのpath/name/body確保を追跡し、fixtureのbody通知でアダプタ所有へ移す処理を明示した。テストfakeは旧bodyを解放せず保持するため、置換で旧bodyが孤立する場合はfixture側で回収し、COMMITによる実アダプタ解放と二重解放しない。`test_host_republish_probe.c`は各テスト後にadapter destroyを行い、アダプタに移っていないfixture確保分を回収する。個別の明示freeもfixture所有表から除いて二重freeを防ぐ。製品コードは変更していない。
- `test_readonly_fop.sh`で`dispatch-missing-search-next`をASan/UBSan＋LSan有効でbuild/runするようにし、host probeの`detect_leaks=0`抑制を解除した。
- Docker `atok-x3-test:bookworm`、network無効、capability全削除、no-new-privileges、IIIMF source read-only mountで64bit ASan/UBSan＋LSanを実測。host probe全15ケースと`dispatch-missing-search-next`がリークなしで成功し、`h-output-commit`を含むtype26/audio multi-mode 66ケースもLSan有効で二重解放／UAFなし。`tests/unit/test_readonly_fop.sh`全体は同Docker内32bitで実行し、213 PASS/GREENを確認した。実行にはNSSの`getpwuid`が試験UIDを解決できるようホスト`/etc/passwd`を読み取り専用で追加mountした。IIIMF sourceは検証済み抽出scriptで`/tmp/opencode/iiimf-trunk-r3104-sanitizer`へ展開し、コンテナへread-only mountした。
- 初回の全script実行はUID名を解決できず`test_native_gui_scope`で停止した。passwdをread-only mountした再実行は全件成功。実LE・daemon・store・GUIは使用していない。Dockerログは`/tmp/opencode/readonly-fop-final.log`および`/tmp/opencode/type26-modes-final.log`。生成したテスト実行物はrepositoryのbuild/unit内のみ。stage／commitなし。

## 2026-11-21 q26/q27リンク表示とInputContext破棄時のUI更新（未commit）

- HEAD `4cd8bec`、作業開始時worktree clean。実機障害報告は校正span q26のID `span-only:N`からq27の結果ID `electronic:N`へ変わるためviewerが新タブを追加する問題、およびclassicui flush SIGSEGVの疑い。flush障害の原因は未確定。
- RED: Qt tab fixtureにq27結果がsource tabを置換しtab数を増やさないassertを先に追加。旧viewerはtab数が増えるためassert失敗（Docker実行、exit 139/abort）。GREEN: 認証済みspanのpageTokenとsource slotを保った場合だけ、成功したq27結果をクリック元tabへ反映し、detailTabsのtab状態も同期。次のリンク操作で返すpageToken/revisionとmultihop処理は引き続き検査する。
- `destroyContext()`から破棄中InputContextへのstatusArea remove／`updateUserInterface`呼出しを避け、quarantine状態だけを破棄する。他経路の状態表示、隔離・復元検査、自動Escape禁止に変更なし。SIGSEGVとの因果は推定に留める。
- Docker `atok-x3-fcitx5:resolute`、network無効・capability削除でQt `test_detail_dictionary_tabs`、Debugのspan schema2 Engine関連CTest **12/12 PASS**、ASan/UBSan版同CTest **12/12 PASS**。RED／GREEN／sanitizerは同一fixtureの内容を記録。別にq27 `E_STATE`、旧worker拒否、stale、no-root-ack、bad/late-ack、multi-hop等を含むfixtureを通過。q27失敗後もEngineが後続キーイベントを受け付ける範囲は合成fixtureで確認したが、隔離workerがキーを処理できる証明ではない。復元完了・隔離解除は示しておらず、安全な通常入力継続は未確認。
- 実LE・実Fcitx classicui・GUI・native Wayland／XWayland・store操作なし。実障害原因、status actionの破棄所有権、実GUIの誤用訂正リンク・multihop、同一辞典IDの別source slot重複時の選択挙動は未確認。stage／commitなし。

## 2026-11-21 破棄中status UI flush REDとspan source slot衝突の追加回帰

- 破棄時の既存headless Engine fixtureを拡張し、quarantine `SimpleAction`の装着状態でInputContextをdestroyし、destroy後の`InputContextFlushUI`イベントを監視する。Engineが保持するaction pointerの再利用、新規Contextへの古い隔離状態の非継承、detach後の同Context再activateでの再装着も検査する。
- **RED**: status-only失効変更を一時的に旧`clearInputQuarantineStatus()`へ戻して同fixtureを実行。Docker Debug CTest `fcitx_ipc` は破棄後flush検査でabortし、0/1。**GREEN／回帰**: 修正を戻し、Debug／ASan/UBSanそれぞれで`fcitx_ipc`＋span schema2 Engine 12件の対象CTestを **13/13 PASS**。fixtureは複数InputContextとEngine寿命内のaction再利用を含む。Engine破棄後のaction manager内部参照は検査対象外。
- Qt tab fixtureは、初期の選択辞典以外のsource tabからリンクし、q27結果IDが既存`electronic:0`と衝突してもクリック元slotを更新すること、複数結果後の切替と各本文からの次リンクpageToken／revisionを検査する。global slot 2→detail index 1と重複IDのgroup indexも直接検査した。2番目sourceのroot receipt、q27結果ごとのapply ack、重複ID後に各タブから別pageTokenで送るlink、非対象タブ切替が余分なroot ackを発生させないことも確認した。sourceSlotはviewer全体のtab indexでありdetail group indexとは同一と仮定せず、先行tabのgroup membership数からgroup indexを求める。不整合時は別entryへの更新を拒否する。最終変更後のDebug／ASan/UBSan両版のQt fixtureも成功。
- `git diff --check`成功。破棄fixtureのRED/GREENは同じテスト源・同じDocker構成で確認した。変更前は旧status clear実装、変更後はstate-only失効実装である。
- headless試験に限る。実Fcitxのstatus area解放順、classicui flush SIGSEGVの原因、実GUIの複数辞書タブ／multihopは未確定。worker、実LE、store、GUIは不使用。stage／commitなし。

## 2026-11-21 統合確認：span link復元・viewerタブ・破棄UI（未commit）

- 上記3修正を統合した作業ツリーで、Docker内Debug全CTest **414/414 PASS**、ASan/UBSan全CTest **414/414 PASS**を確認した。32bit readonly FOP全体も成功。個別fixtureのRED/GREEN記録は上記各項を参照し、同じ試験を重複して別件数として加算しない。
- fresh storeの隔離実LEで報告された「まとをえる」からの誤用訂正リンクを再現し、修正後のリンク取得を確認した。実LEの確認はこの限定された経路に限る。実Fcitx/classicui、GUI、native Wayland／XWayland、storeの既存データ、通常環境での入力受入は対象外。
- 変更範囲はspan linkのordered restore時の一時的provider集合変動、認証済みspan source slotへのq27結果反映、InputContext破棄時のstatus UI更新回避、および対応する回帰試験・文書である。既存の未stage変更を含め、今回対象外の差分がないことを確認してからコミットする。監査・差分検査・コミットおよび新HEADからの本番条件buildは後続手順として実施する。

## 2026-11-21 表示済み辞典窓の一時lease消失による右上移動

- 利用者報告: 「まとをえる」変換→誤用訂正候補→Endで辞典窓→BackSpaceで窓が一瞬画面右上へ飛ぶ。リンク時のクリック元タブ保持とタブ往復の内容維持は利用者が成功確認済み。今回の変更は配置判定だけで、タブ・本文・リンク処理には触れていない。
- 最新runは`ATOK_FCITX_TRACE_DETAIL`無効のためplacement診断行はない。journalではmanaged KWin scriptの`ATOK kwin-placement start`が約100秒間隔で記録され、`stop`／`fail`は見当たらなかった。この更新間隔と、scriptが可視input-method窓をちょうど1枚と確認できないサンプルに`active:false`を送る条件（`tools/probe/kwin_detail_placement.js`の`snapshot()`）から、次の経路を特定した。`active:false`→`PlacementBus`がleaseをclearして変更通知→`PlacementBus::poll()`の1500ms失効も同じ通知→viewerのchanged handlerが`updateAdjacentPlacement()`を呼ぶ→`decidePlacement()`の`placed=false`を`LayerShellSurface::applyPlacement`へ即適用し、右上固定（`AnchorTop|AnchorRight`、margins `0,12,12,0`）へ移動する。
- RED: `tests/unit/test_detail_visible_placement_viewer.cpp`を追加。表示済み・隣接配置済みのviewerに非placed決定を与え、位置維持を要求する。旧実装では`assert(viewer.testAdjacentApplied())`が失敗した（Docker `atok-x3-fcitx5:detail-layer-qt6`、QT_QPA_PLATFORM=offscreen、exit 134）。
- 修正: `src/detail/viewer.cpp`の`updateAdjacentPlacement()`で、`placed=false`かつ表示中かつ直近の適用が隣接配置の場合はsurfaceへ適用しない。新しい認証済み隣接leaseでは従来どおり移動し、非表示後の次回表示は最大1000msの初回待機後に右上固定へfallbackする。leaseの1500ms期限、KWin ownerの同一UID検査、単一画面条件、曖昧時の拒否は変更しない。古い候補矩形を新しい座標計算に再利用しない。診断上は`decision()`が`status=fixed reason=no-lease`を記録し得るが、その決定を適用しなかったことを示す行は追加していない。
- GREEN／回帰: Docker内Debug buildで`test_detail_visible_placement_viewer`、`test_detail_first_show_viewer`、`test_detail_placement_decision`、`test_detail_layer_surface_updates`、`test_detail_placement_controller`（private bus）に加え、既存`test_detail_dictionary_tabs`を実行し、CTest 6/6 PASS。新規の配置試験は表示中の非配置判定後も位置を保持し、新leaseで移動、hide後の次回表示でfallbackする経路を確認する。これは時間経過・実画面変更を実測する試験ではない。`git diff --check`成功。
- 安全境界の査定: lease喪失後に表示を続ける限り最後の座標を保持するため、長時間後や画面構成変更後は位置が古くなり、画面外になる可能性がある。画面変更自体を検知する実装ではない。active false、lease失効、KWin owner交代等でleaseは従来どおり失効し、次の認証済みleaseは配置を更新する。非表示後の次回表示では初回待機後にfallbackする。geometryの取得元追加、lease期限延長、同一UID検査・単一画面条件・曖昧時拒否の緩和はない。
- 未確認: 実GUIでの目視、BackSpace時のplacement trace、実KWinのleaseイベント、ASan/UBSan。設定・環境変数・store・Fcitx／workerの操作は行っていない。

## 2026-11-22 親レビュー対応：in-flight hide・資源handle retarget回帰（未commit）

- `test_explain_viewer`の従来の「in-flight navigation→explain hide→response」順序を独立fixtureとして復元。response後hideへ変更した試験は残しつつ、元経路を失わない形にした。
- schema2 span q27について、解説tabを追加してからresponseを適用する既存fixtureに加えて、request後に解説tabを追加・hideし、その後にsuccess responseを適用するfixtureを追加。root/source tabの識別、`navigation-applied`のpageToken/revision、適用後本文および次のリンク操作に使うpage receiptを確認する。
- REDで確認された失敗: 解説tabをpending q27中にhideすると、`QTabBar::removeTab`のcurrentChangedがpending navigationを取り消し、応答を破棄してpage ackを出さなかった。explain tab除去中は`selectingTab_`でtraversal cancelを抑制し、detailのhide時の既存cancel動作は変更しない。
- 校正tabを先頭にした後のresource回帰を追加: embedded imageの`QTextDocument` resourceはglobal tab indexにretargetされ、実resource取得が有効であることを確認。KWICのcopy boundary markerもretargetして置換文言（`copied selection`）がclipboardへ入ることを確認。新fixtureで当初copy置換が失敗し、copy HTML markerのglobal-index変更をboundary処理より前へ移動して修正した。
- audio fixtureを解説tab表示中のdetail合成へ変更し、解説0／用例1／辞典2の順で辞典音声リンクを実行。テストhelper processが4 MiB chunk全体を受信し、解説hide後もdetailが残ることを確認。これは音声処理／配送の合成検証であり、可聴出力の確認ではない。
- Docker Debug関連CTest **8/8 PASS**、`ATOK_SANITIZE=ON`別buildの関連CTest **4/4 PASS**（explain、dictionary tabs、markup resources、KWIC copy）。Docker内で`QT_QPA_PLATFORM=offscreen`としてDebug／ASan各buildの`test_audio_viewer`も直接実行成功。network無効、capability削除、UID 1000。Git metadata・source read-only mountの`audit_repository.py --working-tree`は944 files PASS。`git diff --check`成功。
- 未確認: 実GUI・native Wayland／XWayland・実Fcitx、実LE／store、実画像表示・KWICコピー、実際に聞こえる音声出力。関連fixtureは`ATOK_SANITIZE=ON`（ASan／UBSan）でも成功済み。stage／commitなし。

## 2026-11-22 通常候補辞典リンクのクリック元タブ保持

- 通常候補（非span）の辞典リンク応答は、解決先IDが別タブに既にあってもIDでそのタブを更新せず、クリック元の表示slotを更新する。結果タブからの次リンクは結果IDをsource identityとして送る。scope付き詳細ではglobal tab slotを説明tabの増減分補正し、対応するdetail group slotも同期する。span経路のpageToken/revision認証とsource-slot処理は分離して維持する。
- RED: `test_detail_dictionary_tabs`へ、通常候補のSource Aからリンクし、既存Source Bと同じresolved IDを返すケースを追加。旧実装でクリック元slotに結果を適用せず、タブ数／選択slotの期待に失敗することを確認。新しい試験はA側の結果とリンクを維持し、Bの名前・本文・次リンクsourceが不変であること、miss時にAの表示本文を保つことを検査する。
- worker／FEの相関確認: viewerはクリック中の表示slot IDをaction identityへ設定する。Engineは候補ordinal・session/context/generation/tokenと現在のfocused snapshotを要求前後に照合し、canonical electronic IDかつ現在のdetail displayに含まれるsource IDだけをtype 21検索へ渡す。成功時の結果IDはworkerの辞典応答entry由来であり、source identityとは区別される。先の「初期dictionaryIds外の結果は次リンクで拒否される」との記述は誤りである。`engine_reply_detail.cpp` は`sent && !miss`の成功時に解決IDを`detailDisplay_.dictionaryIds`へ登録し、missでは登録しない。worker側も公開済みpath identityを照合し、capture内でpathが解決した場合だけpublished bitを更新する。詳細は次回追記の往復Engine／worker fixtureで検証する。spanは別途ack済みpage ledgerとsourceIndexで照合する。
- 同ID衝突と他タブ不変は通常候補fixtureおよび既存span collision fixtureで検査。画像・音声のresource配列はsource slotのtab配列と同位置に適用され、ID一致だけで他slotの音声資源を消去しないよう、不正navigation audio時のclear対象もクリック元slotに限定した。音声helperへchunk全体を渡す回帰は既存`detail_audio_viewer`で実行。
- Docker `atok-x3-fcitx5:resolute`（networkなし、capability全削除、UID 1000、source/IIIMF read-only）でDebug関連CTest `detail_dictionary_tabs`、`explain_viewer`、`detail_select_fallback`、`detail_audio_viewer` **4/4 PASS**。別の`ATOK_SANITIZE=ON`（ASan/UBSan）buildでも同4件 **4/4 PASS**。変更前HEADの実GUI、native Wayland／XWayland、実Fcitx・実LE・storeは使用していない。実タブ往復・可聴音声は未確認。stage／commitなし。

## 2026-11-22 校正解説タブを左端へ（未commit）

- 統合ビューアの表示順を「校正解説→用例・辞典」に変更。detailグループ内の辞典順と選択通知、選択辞典の初期選択は維持する。PAGEはdetailグループ内のみを巡回し、解説tabへ移動しない。解説hide後もdetail表示を維持し、後続の解説表示で左端に追加する。
- tab index shiftを考慮し、detail select/PAGEのindexを解説グループ長で補正。q27処理中に先頭へtabが追加されても、source dictionary IDから現在slotを再解決する。表示HTML中のリンク・画像・atok-copy handleも、tab材料化時の現在global indexへ更新する。
- **RED**: `test_explain_viewer`へ左端tab順序、detailの初期選択、detail select/PAGE wrap、explain hide・再表示を追加し、変更前viewerでtabText(0)のassertが失敗（Docker exit 134）。さらにq27応答待ちの間にexplain tabを挿入するfixtureを追加。
- **GREEN**: Docker `atok-x3-fcitx5:detail-layer-qt6`、network無効・capability削除・UID 1000、source／worktree metadata read-only mountで関連8 CTestを実行し **8/8 PASS**（`explain_viewer`、`detail_dictionary_tabs`、`detail_select_fallback`、`detail_viewer`、`detail_viewer_window`、`detail_viewer_stream`、`detail_markup_resources`、`detail_kwic_copy`）。q27 schema2 span応答待ちの解説tab追加、source slot維持、リンク先保持、detail辞典のPAGE順を含む。`ATOK_SANITIZE=ON`（ASan／UBSan）の別buildでも`explain_viewer`、`detail_dictionary_tabs`、`detail_markup_resources`、`detail_kwic_copy`が **4/4 PASS**。`QT_QPA_PLATFORM=offscreen`でDebug／sanitizer両buildの`test_audio_viewer`を直接実行して成功。`audit_repository.py --working-tree`は944 files PASS、`git diff --check`も成功。
- 合成Qt試験のみ。実GUI、native Wayland／XWayland、実Fcitx、実LE／storeは未確認。tab位置変更後の実機での画像表示・KWICコピーも未確認。関連CTestは`ATOK_SANITIZE=ON`（ASan／UBSan）で4/4 PASS。stage／commitなし。

## 2026-11-22 type 22 root・type 27 chain fresh-store実LE再確認（未commit）

- fresh storeの隔離実LEで、schema 2 type 22によるroot取得、非root sourceからのtype 27取得、同一root起点の2-hop linkを実施した。Escapeを送る前に`a` KEYが受理された。legacy 4-byte type 22 schema 1は局所`E_STATE`で拒否され、sessionは隔離されなかった。
- 条件・run metadata・ログは`/tmp/opencode/recon-type22-chain-restore/`に保存。これはfresh storeのworker実LE確認であり、実GUIや実ユーザーstoreの確認ではない。
- 作業ツリーでDebug／ASan・UBSan CTest各419/419を実測した。audit全runnerはexit 1となったため、CTest成功とは別の結果として扱う（audit runner全体の成功とは記載しない）。
- `ipc-v1.md`、`current-spec.md`、`detail-viewer-protocol.md`、HANDOFFの現況記述を修正。編集対象はdocsのみ。実GUI、native Wayland／XWayland、実storeは未確認。stage／commitなし。

## 2026-11-22 辞典リンクsource一貫性・type 22連鎖修正の最終確認

- 今回の対象差分は候補辞典リンクのsource slot維持、viewer apply-ackとFEのpage ledger、type 22 schema 2 root公開・type 27 chainと復元境界、workerのschema 1 type 110応答、および関連テスト・仕様文書。未追跡`tests/unit/test_type22_weak_host.c`もoptional host symbolがない場合の失敗閉鎖を確認する同一変更のfixtureとして含めた。
- Debug／ASan・UBSanの対象CTestは各 **245/245 PASS**。type 22 weak-host fixtureの最終修正後、該当する3試験を両構成で各8回実行し、各回 **3/3 PASS**。32-bit Docker readonly FOPは成功。これらの結果は今回の最終差分に対する結果であり、先行HANDOFFに記録した419/419（前段のtree）とは区別する。
- fresh-store隔離実LEではschema 2 type 22 root、非root sourceからのtype 27、同一root起点2-hop linkを確認し、Escape前の通常`a` KEYを確認。legacy 4-byte type 22 schema 1は局所`E_STATE`で拒否され、session隔離なし。ログ・条件は`/tmp/opencode/recon-type22-chain-restore/`。実GUI・native Wayland／XWayland・実Fcitx・実ユーザーstoreは未確認。
- `git diff --check`成功。Docker `atok-x3-test:bookworm`内の`audit_repository.py --working-tree`は945 files PASS（worktree Git metadataとsourceをread-only mount）。Docker CTest／FOP等の合成・隔離検証結果を実GUI受入と扱わない。
- 関連source・test・docsをcommit `d69e8ee`（`Fix dictionary link source consistency`）へまとめた。push／merge・Fcitx/store/GUI/installer操作は行っていない。HEADからRelease bundleを`/home/khiyowa/atokx3-links-production-20261122T133340Z/build/`へ新規構築。設定は`BUILD_TESTING=OFF`、Release、viewer・LayerShell・KWin placement ON、multiarch、native 32-bit worker。Docker build成功。worker `atok-worker` SHA-256 `4cffe866b7c9ef91c3b6fcf864ebfffb2f07281019f40d5e3986d067225be2c4`（ELF i386）、addon `atokx3.so` SHA-256 `8d230db9f0bd29ede4d905d44c10a3697f3591490a35097e483ced6d8e15b84a`、viewer `atok-detail-viewer` SHA-256 `72f6fa329ebab6e6da19074af717fb6716511ea7d1b9f4bb57dc56f16e36f4e9`。実GUI、native Wayland／XWaylandは未確認。
## 2026-11-23 Type 22 出力ID欠番の修正（未commit）

- WorkerのType 22 (110) の応答において、表示不可能な辞書をスキップした後のIDを、設定順のインデックスではなく、実際の応答内での位置に基づいて採番するように変更しました。Slot IDも同様に、表示位置に対応させています。なお、通常の候補およびType 21については変更していません。
- RED/GREENテスト結果: 先頭の辞書をスキップするfixtureにおいて、以前はIDが `electronic:1` となるため root が公開できない問題がありましたが、修正後は `electronic:0` として root を公開できることを確認しました。中央の辞書をスキップする3辞書fixtureにおいても、表示ID `electronic:0` および `electronic:1`、2件のroot slot、および source index 1 からの q27 成功を確認しました。既存のFEにおける契約外ID欠番拒否のfixtureは維持しています。
- Docker `atok-x3-fcitx5-m32:resolute`（ネットワーク無効、UID 1000、IIIMF source read-only）にて、`tests/unit/test_readonly_fop.sh` 全体が正常終了（exit 0）することを確認しました（plainおよびASan/UBSan loopを含む）。また、別の Docker `atok-x3-fcitx5:resolute` Debug build においても、`test_detail_engine --end-hidden-span-q22-gap` がパスしました。`git diff --check` も成功しています。
- 本修正適用後の fresh 隔離実LE (`type22-midskip` / `type22-realish-mid`) における、実存 anchor の確認、および Escape キー押下前のキー入力に関する確認は未実施です。過去の `/tmp/opencode/recon-type22-chain-restore-final` 証跡は再利用・上書きしていません。実GUI、実ユーザーの store、stage、および commit は行っていません。
## 2026-11-23 Type 22 欠番修正後のfresh隔離実LE確認

- 既存証跡を上書きせず、runner/probeを `/tmp/opencode/recon-type22-dictionary-gap-followup-20261123/`、`...-retry/`、`...-nonroot/` へ新規コピーし、probe変更はrepo外だけで実施した。各runはfresh tmpfs storeを使用。runner設定はnetwork none、read-only rootfs、UID 1000、cap-drop ALL、no-new-privileges、repo・製品・辞典・runtime・IIIMF sourceのread-only mount。GUI、Fcitx、実ユーザーstoreは使用していない。これはrunner設定記録であり、独立測定ではない。
- source SHA-256: `worker_dictionary.c` `7cb9cc523ecfb085cefdb90ec95581f8bb7eaa4e0c800ca49517352411d33a11`、`main.c` `6b2dc1b82b4e6bc08cbd54ba80ef205e77f1ca8dc7dd6a07efc83c23bc68f7e3`。両成功runのworker SHA-256は `7a699f20c7967dd3594b9f63c3f00f56de7e39127724be781452fe82710c3357`。LE/core hashは `ada9d83d...`／`b4f1f555...`。詳細なpreflight/result/logは各runnerの `out-type22-{midskip,realish-mid}/` に保存した。
- `type22-midskip`ではschema 2／flags 1のq22が表示ID `electronic:0`（広辞苑）・`electronic:1`（新明解）の2件を返した。実在anchor「的[4]」を使ったsource index 1のq27はresult=1で、同じrootの「的[4]→的[2]」2-hopも成功。別のfresh runではsource index 0・anchor「的所」のq27もresult=1。これらのq27がselected root sourceに対して非rootかどうかは独立に観測していないため、非rootとは断定しない。
- 同modeの各q22/q27、Escape前の`a` KEY、EscapeはDONE 0で、quarantine_countは0。`a` KEYはCOMMIT 1で受理された。
- `type22-realish-mid`ではatokki/KOUJIEN/MYPAEDIA/SINMEIKAI/NIKKOKU/GENIUSJEを設定し、MYPAEDIAを中央slotに置いた。schema 2／flags 1のq22は5件を `electronic:0`〜`electronic:4` で返した。実在anchor「的所」を使ったsource index 1のq27はresult=1、DONE 0、quarantine_count 0。別fresh runでEscape前の`a` KEY（DONE 0、COMMIT 1）とEscape（DONE 0）も確認した。
- `realish-mid`の別試行ではq27自体はresult=1だったが、結果本文に後続anchorがなく、chain actionがAssertionErrorで停止した。この失敗runでは後続KEY/Escapeを実施していない。別runner copy／fresh storeのretryでchainを外し、q22→q27 1-hop→`a` KEY→Escapeを確認した。midskipでは2-hop chainに成功している。いずれのrunでも115は未観測。
- q22/q27のstore diffは追加・削除・変更なし。`a` KEY後に変更されたのは各隔離tmpfs store内の `users/probe/atok20u1.dic`。実GUI、実ユーザーstore操作、stage、commitは行っていない。
# 2026-11-23 FcitxかなXKB配列の入力モード連動

- 手動設定項目`KanaMode`を削除。モード読み戻しが有効なセッションでは、最初のキーを変換する前にATOK本体の入力モードを読み戻す。入力コンテキスト破棄時は次のセッションでの読み戻しまで実効モードを無効にする。古い設定の`KanaMode`値は無視される。
- `KanaKeymap`が空欄、または指定ファイルが読めない／不正な場合は、新たに生成した標準`jp(kana)`配列を使う。修復可能なよう指定パスは保存し、不正パスへの再読込や、カスタム適用後の不正パス指定で以前のカスタム配列が残らないようにした。標準配列自体を生成できない場合は、安全のためカナ漢入力を停止する。この標準配列生成失敗条件自体は試験環境から注入できず、未試験。
- 試験経緯: 最初の全環境読み戻し試行は、読み戻しを想定しない既存モックの要求順を崩しDebug CTest 79/272失敗したため、その変更を戻した。続く全体Debug試験は`fcitx_ipc`内の新規不正配列ケースが期待値を誤り1/272失敗。期待値を標準配列へ修正後、隔離Docker（network無効、repo読取専用、製品資産・GUI・実Fcitxなし）で対象`fcitx_ipc` CTestをDebug **1/1**、ASan/UBSan **1/1** PASS。両構成で、旧`KanaMode`無視、ATOKモード読み戻し、通常／カスタム配列、指定不可配列の標準fallback、カスタム適用後の不正パスfallback、永続化再読込を含む。全272件の再実行は未実施。
- `tests/unit/test_no_settings_prototype.py`、`tests/settings/test_kana_template.py`、`git diff --check`もPASS。実GUI、実Fcitx、製品store、ユーザー設定の操作なし。stage／commitなし。

## 2026-11-23 変換・無変換キー配送方針（未commit）

- base HEAD `8c4d1376bebaade1df6a21fcf3edfc2f7cf3dd19`（XKB修正）。Henkan／Muhenkanそれぞれに独立したenum設定を追加し、既定は1「常にATOKを優先」とした。1は未確定文字列の有無を問わずATOKへ送り、Fcitxのグローバル割当より優先する。2は未確定文字列なしならFcitx／ありならATOK、3は未確定文字列なしならFcitx／ありなら押下・リピート・解放を消費、4は常にFcitxのグローバル処理を選ぶ。Fcitx側が未処理ならATOKへフォールバックせず、元のキーをアプリへ渡す。
- 方針判定は既存ordered queue上で先行KEY等の完了後に行い、その時点のcomposition状態を使う。Fcitx経路はglobal-onlyで通常のkey pipelineへ再投入する。押下時の配送先を解放まで保持し、リピート／解放の対、focus／epochによる無効化、FORWARD、native modifier guardを維持する。キュー予約に失敗したpressは消費し、対応するreleaseも消費して別経路へ漏らさない。
- Fcitx標準enum設定のメタデータはコンボボックス用であり、ラジオボタン表示ではない。実装確認で`FCITX_CONFIG_ENUM_NAME_WITH_I18N`にASCII名4件と日本語名4件を渡すと、日本語名もenum値として扱われる不具合を確認したため、ASCII値4件のみを`FCITX_CONFIG_ENUM_NAME`へ渡し、日本語表示名を`EnumI18n/0..3`として独立記述する形に修正した。4択は標準UIから選択可能だが、ラジオボタン表示が必須ならカスタム設定UIが別途必要で、今回の変更には含まれない。実GUIで設定画面を表示しての確認は未実施。
- 旧`BlockIdleConversionKeys=True`を新しい選択肢3へ機械変換しない。旧値は無視され、新しい両設定はともに1を既定とする。REDではpolicy helperのテストが新header未実装でコンパイル失敗し、helper実装後に単体テストが成功した。
- Docker隔離環境（network none、source read-only）で`atokx3`製品用アドオン、`test_fcitx_ipc`、`test_conversion_key_policy`をDebug／ASan・UBSan両構成でbuild。関連CTest各 **39/39 PASS**。設定説明中のASCII enum／EnumI18n各4件、ASCII保存値全4件の保存・再読込、日本語表示名の保存値拒否、4択×未確定文字列なし／あり×両キー、設定の独立性、グローバル割当あり／なし、アプリへのフォールバック、修飾キー、選択肢3のリピート・解放、既存の順序／focus失効fixtureを含む。これはmock試験であり、実GUI・実Fcitx・実storeの受入ではない。stage／commit／実機操作なし。
- 試験範囲の区別: 上記39/39は変換キー設定に関係するsubset。全CTestはDebug **286/286 PASS**、sanitizer **286/286 PASS**。`make test`も成功したが、このMakefileの`test`ターゲットではLSanは無効であり、LSan有効試験の結果とは扱わない。32bit FOP試験は別途実施済み。`check.sh`による実LE試験は未実施であり、mock結果を実LE試験の成功と扱わない。実GUI／Fcitx設定画面／入力経路も未確認。実機操作・実store操作なし。

## 2026-11-25 大辞林「分類:地名」リンク（未commit）

- 既知の拒否条件により、詳細本文の`<A href="分類:地名">地名</A>`から始まる辞典遷移が止まっていた。detailマークアップ、ビューア、FEナビゲーション、q21/q27のwire検証、ワーカーの検索語・spanアンカー、ホスト検証の全層で、ASCIIコロンを語頭の完全一致`分類:`に続く非空文字列で、追加コロンがない場合に限って許可するよう統一した。`a:b`、`分類:`、`分類:a:b`、`http://`、`file:///`、スラッシュ／バックスラッシュ／制御文字等の既存拒否を維持し、q27固有の`* ? " < > |`、UTF-16／サロゲート検証、256コードユニットの上限も維持する。type 21とtype 27の双方に適用する。
- RED: `test_span_link_anchor_red.c`の分類リンクアンカーのフィクスチャは、旧実装では許可対象のアンカーが見つからず失敗した。detailモデル、FEナビゲーションのパーサー／プロトコル、q21ワーカーの検索語、q27のwireコーデックに、正常な分類語、prefix-only、追加コロン、不正なスラッシュ、多段要求のフィクスチャを加えた。
- GREEN: `sh tools/docker/check-fcitx5.sh`のDebug CTest **286/286 PASS**、sanitizer CTest **286/286 PASS**。ただし末尾のrepository auditは、container内からgit worktree metadataを解決できずscript exit 1（`fatal: not a git repository: /home/khiyowa/ATOK for Linux X3/atok-x3-fcitx-connector/.git/worktrees/atok-x3-main-docs`）。このaudit失敗はCTest結果に含めない。別途Docker内sanitizerの対象4件**4/4 PASS**、`test_span_link_protocol`の最終更新後の再ビルド・実行もPASS。Docker m32の`tests/unit/test_readonly_fop.sh`全体はnetwork無効で、`IIIMF_SOURCE_DIR`を含む外部調査treeをread-onlyでmountして成功し、q21ワーカーの回帰テストを含む。実LE、製品ランタイム、保存領域は起動・参照していない。span-link wire/anchorのm32 plainおよびASan/UBSanもPASS。`git diff --check`に成功。
- 初回sanitizer全CTestでは新しい分類語をFE parserが拒否した。UTF-8 byte位置と文字列長の照合を修正後、対象sanitizer 4件と全286件の再試験がPASSした。初回の`detail_engine_navigation_outside`失敗は画像base64伝送fixtureのassertionであり、修正後の全件再試験ではPASS。
- 現行sourceから作成した隔離snapshot上の実LE fresh-store probeで、q26 schema 2の「京橋」rootからq27 schema 2の4 hop「中分類『日本（全国）』→分類:地名→分類:地名＞近畿地方→小分類『大阪』」が成功した。最終116は`小分類「大阪」`、大辞林、本文2308 UTF-16 units・105 links、DONE 0、ERROR／quarantineなし。別runの3 hop最終ページは302 units・10 linksで直接LE probeと一致した。q21も「漢字」の可視候補ページから`分類:地名`（454 units・13 links）と「中分類『日本（全国）』」（3616 units・138 links）を取得。不正語5件は`E_REQUEST`で拒否され、後続有効検索とKEY入力が成功した。q26/q27後も同sessionで入力が継続し、要求自体はCOMMIT／FORWARD／quarantineを生じなかった。隔離条件、worker／LE hash、source identity、試行ごとの詳細は`/tmp/opencode/classprobe-current-20261125/FINDINGS.md`を参照する。実GUI（native Wayland／XWayland、KWin）、実Fcitx5、実ユーザーstoreは未確認。4 hop最終ページの資源tail内訳、音声111、q26 schema 1は未確認。実機の入力成功へ一般化しない。製品設定の変更なし。
- 試験結果の境界: Debug／ASan・UBSan全CTest各286/286とm32 readonly FOP（plain・ASan/UBSan）は、短い分類語の境界修正より前の実施結果である。境界修正後に確認したのは対象CTest（parserおよび`分類:a`／`分類:地` engine fixture）Debug／ASan・UBSan各3/3であり、全286件を再実行した結果ではない。m32確認も修正後に実施したspan-link wire／anchorの個別plain・ASan/UBSanとq21 worker fixtureであり、FOP全体の再実行ではない。Fcitx runnerのrepository auditはworktree metadata解決失敗でexit 1となり、CTestの成功とは分けて記録する。

### 2026-11-25 追加レビュー: 短い分類語の誤拒否修正

- 親レビューにより、`src/fcitx5/detail_bridge.cpp`と`src/fcitx5/engine.cpp`ではUTF-8コードポイントのデコード後に`i+=n`しているため、コロン以降の確認に使う`i+n < word.size()`が後続1文字の語を誤って拒否すると判明した。両方を`i < word.size()`へ修正し、語頭の完全一致`分類:`、非空の後続、追加コロンなしという既定方針を維持した。
- RED: navigation parserに`分類:a`と`分類:地`の受理を追加し、修正前に`分類:a`のアサーション失敗を確認した。engine統合フィクスチャは`分類:a`および`分類:地`をリンク先とする操作後にq21検索要求と結果ページを確認する。parser修正後もengineの旧判定を残した試行では、helperへの詳細出力がなく失敗した。
- GREEN: Dockerの対象CTest 3件（parser、engineの`分類:a`／`分類:地`）はDebug **3/3 PASS**、ASan/UBSan **3/3 PASS**。全286件の再実行ではなく、この修正に関連する試験である。`git diff --check`成功。
- 実LE、実GUI、実Fcitx、実ユーザーstoreは今回も未使用。前項の全CTest・m32 FOP結果とは別の追試であり、stage／commitなし。

## 2026-11-25 辞典本文の右クリックコピー（未commit）

- 既定の`QTextBrowser`コンテキストメニューは`QMenu`／`Qt::Popup`となるため使用せず、既存の非フォーカス辞典ビューア内に「コピー」ボタンを持つ通常の子ウィジェットを追加した。選択時のみ表示し、選択状態は保持する。表示位置はウィンドウ内に制限し、ウィンドウ外のクリック、ホイール操作、タブ変更、本文更新、リサイズ、hide／closeで閉じる。選択がない場合は表示せず、右クリックでリンクを起動しない。ボタンは既存の`QTextBrowser::copy()`のみを呼び出し、KWIC置換、copycontrol画像や不透明ハンドルの除去は既存のMIME生成処理に委ねる。focus-out時などの既存のhide方針は維持した。
- RED: 追加した`detail_copy_menu`を旧viewerでオフスクリーン実行し、右クリック後にコピー用ウィジェットが存在しないことをアサーションで確認した（exit 134）。既定ポップアップの`exec()`による停止を避けるため、試験側でポップアップを閉じる処理を使用した。
- GREEN: `test_detail_copy_menu`を含む辞典ビューア関連CTest 11件を、Docker `atok-x3-fcitx5:resolute`（ネットワーク無効環境）で実行し、Debug **11/11 PASS**、ASan/UBSan **11/11 PASS**。新規試験では、type 22相当の`electronic:N` span／ordinal 0、type 26相当の`span-only:N`、候補`electronic:N`の3 identity、コピー後もウィンドウ表示継続・ポップアップなし・フォーカスなし、選択なしの場合にクリップボードのsentinelが維持されること、選択状態の保持、表示範囲内への配置、複数回の右クリック、メニューのdismiss、別タブ・hide、KWIC置換、copycontrol画像の非開示、リンク非遷移を確認した。既存の関連試験には詳細表示、タブ、画像、音声、KWICを含む。全Debug CTestは **438/438 PASS**（`build/fcitx5/runner-20261125T011225Z-97811/check.log`）。
- 同runnerの全ASan/UBSan CTestは、401件完了時点で30分のタイムアウトにより停止した（402件目を実行中、exit 143）。全スイートの成功とは扱わない。別のDockerコンテナでビューア関連11件をASan/UBSanで再実行し、**11/11 PASS**（`build/fcitx5/copy-menu-asan-20261125T014252Z/check.log`）。Debug全438件とSanitizer対象11件の結果を区別して記録する。
- 実GUI、Native Wayland／XWayland、実Fcitx GUI・実store操作は未実施。Docker内のオフスクリーン試験をGUI受入確認とは扱わない。`git diff --check`成功。Stage／Commitなし。

## 2026-11-25 passive viewer実ポインター配送時のコピー補強（未commit）

- 先行の実機調査では、メニューの描画・hoverはできる一方、pressがコピー項目でなく本文viewportへ届き、選択解除後にWayland clipboardの`set_selection`が行われない経路が観測された。従来の`QPushButton::click()`試験はこの配送不整合を再現しない。
- コンテキストメニュー位置の決定を`globalPos()`依存からcontext eventのviewport-local座標をviewer座標へ変換する方式に変更。passive layer surfaceでは信頼できないglobal座標を使わず、menu表示中の左press/releaseが本文viewportへ届いた場合にviewer内座標でメニュー範囲を判定し、press/release両方が範囲内のクリックだけを既存`QTextBrowser::copy()`へ接続する。押下後のドラッグ離脱、外側press、他ボタンはコピーしない。選択・KWIC置換・copycontrol画像保護は既存MIME経路を維持する。
- `test_detail_copy_menu`の3 identity経路（type22相当span、type26相当span-only、候補detail）を、ボタンをプログラムクリックする代わりに、viewer上の項目位置に対してviewportへ配送される左press/releaseで検査するよう変更。オフスクリーンはQPAの実compositor入力を代替しないため、実Waylandのclipboard `set_selection`を確認したとは扱わない。
- Docker `atok-x3-fcitx5:resolute`（network none、UID/GIDを実行者へ限定）で対象を新規隔離buildし、Debug `test_detail_copy_menu`、`test_detail_kwic_copy`、`test_detail_viewer`を実行しPASS。ASan/UBSanでもcopy-menuとKWICの2件を実行しPASS。実GUI、fake compositorの実行、実Wayland clipboard offer確認は未実施。既存のfake compositor素材は`/tmp/opencode/fakecomp-test`にあるが、本作業で実行していない。`git diff --check` PASS。Stage／Commitなし。

## 2026-11-25 QWidgetWindow配送経路の追加修正（未commit）

- disassemblerの最終候補に従い、`QApplication`全体のeventFilterではviewer自身の`windowHandle()`に限って`QWindow`の位置をviewer-localとみなし、子`QWidget`イベントは`mapTo(viewer, position)`で変換する。他の非widget QObject／foreign QWindowはviewer座標として処理しない。左pressと対応releaseが同じメニュー範囲内のときだけ既存コピー経路を実行する。
- RED: 3 identityのコピー試験を`QPushButton::click()`／子viewport配送から`QMouseEvent`をviewerの`windowHandle()`へ送る試験へ変更。修正前はmenuが先に閉じ、clipboardの期待本文assertionで失敗（exit 139）。GREEN後は3経路とも本文をコピーし、viewer表示・selection・focus安全性の既存assertionを維持した。
- 安全回帰: viewer-window drag/release outsideはclipboard sentinel維持、foreign QWindowから同じ数値座標に送るpress/releaseでもコピーなし、既存のviewport outside press、右クリック後の再表示、選択なし、tab/hide、KWIC・copycontrol画像・リンクの回帰を確認。Qt offscreen上のQWindow合成イベントであり、実compositor配送の再現・Wayland clipboard protocolのsource/offer/set_selection/reader全文確認ではない。
- Docker `atok-x3-fcitx5:resolute`（network none）でDebug `test_detail_copy_menu`、`test_detail_kwic_copy`、`test_detail_viewer`、`test_detail_viewer_acceptance` PASS。ASan/UBSan `test_detail_copy_menu`、`test_detail_kwic_copy` PASS。`git diff --check` PASS。disassemblerからfake compositorの詳報が届いた後、実配送試験を別途再確認する。実機・fake compositor未実施、stage／commitなし。

## 2026-11-25 fake Wayland E2E結果とQWidgetWindow wheel dismiss修正（未commit）

- disassemblerの隔離fake Wayland最終報告 `/tmp/opencode/evidence-final/REPORT.md` によると、repo最終版（HEAD `0b642bf`＋当時の未commit viewer/test）を使った実pointer E2Eで、span/electronic:0、span-only:0、candidate/electronic:0の3 identityすべて、`create_data_source → offer(text/html, text/plain, text/plain;charset=utf-8) → set_selection(serial 14) → readerへ全文送信`を確認。選択再表示、外クリックでメニュー閉・誤コピーなしも報告された。実KWin/Wayland Ctrl+Vは未確認で、これをGUI受入や実機確認とは扱わない。
- 同報告では外側ホイールが2/2回メニューを閉じず、event targetの`QWidgetWindow`ラッパーと`windowHandle()`のポインタ不一致が原因と特定。報告中のdynamic property案を参考にしつつ、boolean markerではなくviewer自身の`QObject*` identityを`windowHandle`のdynamic propertyへ登録し、QWindow event object上の同じidentityと照合する処理を追加した。foreign QWindowにはviewer markerがないため座標判定しない。自身のwindow-level wheelはviewer座標、menu外でdismiss、menu内は維持する。
- RED: 試験にviewer marker付きQWindow wrapperからmenu外wheelを送るケースを追加。修正前はmenuが残り、`!menu->isVisible()` assertionで失敗（exit 139）。GREEN:修正後はdismissを確認し、通常`windowHandle()`上のmenu内wheelと未登録foreign QWindowのwheelはmenuを維持することを確認。3 identity pointer-copy、drag離脱、foreign QWindow、選択なし／clipboard sentinel、右クリック、外クリック回帰も維持した。
- Docker `atok-x3-fcitx5:resolute`（network none）でDebug copy-menu／KWIC／viewer／viewer-acceptance各試験、ASan/UBSan copy-menu／KWICがPASS。`git diff --check` PASS。fake Waylandの実pointer E2E成功は報告書の当時のrepo最終版に対する結果であり、今回のwheel修正後ソースではfake compositorを再実行していない。したがって今回のdynamic property修正はoffscreen合成試験での確認まで。実GUI・実機・stage／commitなし。

## 2026-11-25 Viewer自身へ伝播するmenu内wheelの修正（未commit）

- disassemblerの`/tmp/opencode/evidence-wheel-final/REPORT.md`は、3 identityのpointer copy（3 MIME offer、`set_selection` serial 14、reader全文）、外wheel dismiss、外クリック誤コピーなしを報告。一方menu内wheelがViewer自身へ伝播し、既存wheel分岐のfallbackでmenuが閉じる残存問題も確認した。同報告の候補修正（`viewerSelf=widget==this`をwindow-level／viewer childと同じlocal targetとして扱い、viewer-local positionで幾何判定）は隔離fake Wayland候補buildで、menu外wheelはdismiss、menu内wheelは維持、foreign windowは維持、copy 3 identityを確認した。実KWinでのCtrl+Vは未確認。
- RED: `Viewer`自身へmenu内位置の`QWheelEvent`を送る回帰試験を加え、修正前にmenu visible assertionが失敗（exit 139）。GREEN: viewer自身のwheelをviewer-local座標で判定し、menu内では維持、外側ではdismissするように変更。own windowHandle/wrapper、viewer child、viewer selfの座標を区別し、foreign windowはviewer-localとして扱わない。
- Docker `atok-x3-fcitx5:resolute`（network none）でDebug copy-menu／KWIC／viewer／viewer-acceptance、ASan/UBSan copy-menu／KWICがPASS。3 identity copy、drag中止、menu外wheel、menu内wheel、foreign QWindow、外クリック誤コピーなしの回帰を含む。`git diff --check` PASS。
- fake Wayland成功の記録はdisassemblerの同報告にある候補build（source SHA-256 `f2c25513…`）に対するもの。今回のrepo worktreeで同じviewerSelf処理を適用しoffscreen RED/GREENを確認したが、最終worktreeそのものをfake compositorで再実行した証跡ではない。実GUI／実機操作なし。stage／commitなし。

## 2026-11-25 最終fake Wayland pointer E2E確認（clipboard配送修正）

- `/tmp/opencode/evidence-final4/REPORT.md` の検証記録を追記。対象viewerソースのSHA-256は `aad9d23e9e6f6145ec037f7b2f82b529e2b052f16d03e08c118a03e7085ac20f`、試験ソースは `1d1136e0fe9a6929947c498a7b918cbd6f046a345c3efbf33632aeae796521d1`。repo HEAD `0b642bf` に今回の未commit差分を適用した版を、隔離fake compositor環境でビルド・検証したもの。
- 実pointerによる3 identity（type22相当 `span/electronic:0`、type26相当 `span-only:0`、候補 `candidate/electronic:0`）すべてで、`create_data_source`、`text/html`・`text/plain`・`text/plain;charset=utf-8`の3 MIME offer、serial 14での`set_selection`、readerへのclipboard全文送信を確認。選択維持・再表示、menu内wheelで表示継続、menu外wheelと外クリックで閉じること、foreign windowでmenuが維持されること、いずれも誤コピーや追加`set_selection`がないことを確認した。試験終了は全3 identityでexit 0。
- menu pixelの外クリック後表示はフレーム反映遅延があり、最終判定は+1400msの`MENU_PIXELS_FINAL`とdamage列（閉状態）を採用。reader側`QClipboard::text()`の部分受信は判定根拠にせず、Wayland `data_source.send()`による全文受信を確認した。fake compositorの結果であり、実KWin/WaylandでのCtrl+Vや実GUIの操作感は未確認。Fcitx/store/installer操作も未実施。
- 同報告記載のoffscreen `test_detail_copy_menu`、`test_detail_kwic_copy`、`test_detail_viewer`もexit 0。関連DebugおよびASan/UBSan試験の結果は上記「Viewer自身へ伝播するmenu内wheelの修正」節に記載した通りで、実GUI確認とは区別する。

## 2026-11-25 Viewer「確定」段階1（機能交渉と安全な逆方向frame）

- `docs/detail-viewer-protocol.md`にviewer側opt-in契約を追記。`display`の`insertCapability:1`を受けた時だけ、選択テキストがある電子辞典／span tabに「確定」を表示する。現行production FEはこのfieldを送らず、engine側の取消し／commitも未実装なので、通常利用では有効にならない。旧engine相当（機能交渉なし）では項目を非表示にし、逆方向frameを送らない。
- 選択データは既存SafeBrowserのMIME生成を再利用し、KWIC置換、copycontrol画像／opaque image handle除去後のplain textだけを使う。clipboardは変更しない。空文字、UTF-16 4096単位／UTF-8 16KiB超過、不正サロゲート、C0/C1制御（改行・タブを含む）を送信前に拒否する。逆方向frameにはtoken、session／contextGeneration／compositionGeneration／ordinal／active dictionary ID／targetKindを含める。
- RED: HEADの一時コピーを使った隔離ツリーへ新回帰テストを適用し、未実装Viewerで`test_detail_copy_menu`のbuildを実行。新テストが要求する`setInsertHandler`が存在せずcompile failure（exit 2、`/tmp/opencode/viewer-confirm-stage1-red3.log`）。GREEN: reverse action handler、opt-inメニュー、安全化済みMIME plain text生成と制御／長さ／サロゲート検査を追加。`test_detail_copy_menu`では機能交渉なし／あり、候補・type22 span・type26 span-only identity、KWIC plain text、clipboard不変、改行拒否、4097単位拒否、機能field型不正拒否、viewport経由の送出を回帰確認。
- Docker `atok-x3-fcitx5:detail-qt6-cjk`、network noneでviewer executableをbuildし、Debug CTest `detail_copy_menu`, `detail_kwic_copy`, `detail_span_audio`, `detail_markup_resources`, `detail_viewer_acceptance`, `detail_viewer_integration` は6/6 PASS（`/tmp/opencode/viewer-confirm-stage1-green.log`）。関連6件以外の全CTestやASan/UBSanは未実施。
- この段階はviewer側の送出まで。DetailBridgeはまだ`insert`を受理しないため、engine機能の実装・実入力・実GUI受入の証明ではない。現行FEが機能交渉fieldを送らず、通常利用では確定機能が無効であることを確認する範囲に留める。実機・store・clipboard実環境への操作なし。commitなし。

## 2026-11-26 Viewer「確定」段階2 安全経路の追加mock検証（未commit）

- Engineは明示confirm actionをsession/context/display identityで照合し、viewer request tokenをdisplay token＋単調serialの形式に束縛する。nonce再利用とstale display/requestを拒否し、activeTab indexが表示済みdictionary ID順の当該IDと一致することを検証する。候補paneの表示ID順はviewerと揃え、homonymを先頭に置く。確定直前にはsession、epoch、focus generation／focus、quarantine、display identityと空snapshotを再確認する。候補・span capabilityは引き続き環境変数によるopt-inで、既定OFF。
- reset barrier内の状態identity drift、quarantine、Escape後も空にならない状態、worker Error／COMMIT／FORWARD、timeoutではcommitしない。Escapeは1回まで。内部KEYのDONEがユーザーKEY queueをpopしないこと、double-clickとpost-click deferred key orderingもmockで検査した。focus out、別context handoff、deadline超過では確定しないことを追加確認した。
- 明示確定の成功fixtureは通常候補、type 22 current span、type 26 correction spanを個別に通し、activeTab indexと辞典IDが一致する状態でEscape後の確定・hideを検査。別の表示済み辞典IDを組み合わせたactiveTab不一致は、REDで誤って確定することを確認してから拒否を追加した（`/tmp/opencode/viewer-active-tab-red.log`／GREEN `/tmp/opencode/viewer-active-tab-green.log`）。旧viewer相当（capabilityなし）では送出されず、engineのcapability gateも既定OFFを維持する。
- Docker `atok-x3-fcitx5:detail-qt6-cjk`（network none）でDebugの対象21件（Engine confirm／失敗系、type 22／26、parser、viewer copy menu）**21/21 PASS**。ASan/UBSan同対象も**21/21 PASS**。Engine関連全件も現sourceのDebug **109/109 PASS**。`git diff --check` PASS。
- なお、これは合成mock／Docker試験であり、実LE・実Fcitx・実GUI／Wayland／XWayland・storeでは試していない。capability既定ON化、stage、commitは行っていない。

## 2026-11-26 Viewer「確定」全回帰確認と既定有効化の保留（未commit）

- 取消し済み内部要求の残りframeを同じrequest IDに限って破棄する後処理を追加。Reply側のrequest IDで照合し、Doneで識別子を解除する。Docker Debug/ASanの全ビルドは成功。
- Docker `atok-x3-fcitx5:detail-qt6-cjk`（network none、source read-only）で全CTest **308/308 PASS**。ASan/UBSanでも全CTest **308/308 PASS**。
- `test_readonly_fop.sh` の32bit検査は同Dockerで試みたが、32bit libcヘッダーがなくコンパイルできず未実施。したがってFOP/m32回帰確認済みとは扱わない。
- candidate/span capabilityの既定ONは保留し、既定OFFを維持する。mockで広範な状態遷移を確認した一方、focus raceと内部Error/FORWARD/COMMIT後の新しいユーザー入力・古い同一transaction frameの全順序を決定的fixtureで網羅した証跡が不足し、m32検査と実GUI経路も未確認である。既定ONにする安全根拠が不十分と判断した。明示opt-inは維持。
- 実GUI/Fcitx設定/store操作、stage、commitは未実施。

## 2026-11-26 Viewer「確定」決定論的barrier試験と通常のデフォルト設定（未commit）

- 決定論的barrier fixtureを追加。focus raceはEscape後の空のSnapshotをworkerが送信した直後、DONEの実行を停止した間にfocus out/inと後続Returnを実行し、確定文字列ではなく、後続Returnに由来する`after`だけがcommitされることを確認する。focus-generation照合を除いたREDは `/tmp/opencode/viewer-focus-race-generation-red.log`、GREENは `/tmp/opencode/viewer-internal-focus-green.log`。
- 内部出力試験では、Error→同一requestの古いCOMMIT→FORWARD→古いCOMMIT→失敗DONE、およびCOMMIT→FORWARD→同一requestの古いCOMMIT→DONEをbarrier fixtureで連続送信する。どちらも古いframeを入力へ流さず、後続Returnだけを処理し、`after`だけをcommitする。単独Error/FORWARD/COMMIT失敗fixtureも、後続キーが通過するように強化した。取消済みrequestの残りframeの抑止を外したREDは `/tmp/opencode/viewer-internal-stale-red.log`、修正後GREENは `/tmp/opencode/viewer-internal-focus-green.log`。
- 確定経路の通常候補、type 22、type 26は、両方のcapability環境変数を未設定にして実行し、メニュー表示から確定処理までを確認。`ATOK_DETAIL_CONFIRM_INSERT=0`は候補とspanを無効化し、`ATOK_DETAIL_CONFIRM_INSERT_SPAN=0`はspanのみを無効化するfixtureを追加した。旧viewer相当のfixtureでは任意のcapabilityフィールドを受け取ってもreverse actionを送らず、確定barrierも開始しない。旧FE相当（capabilityなし）のviewer unit testも維持する。旧版の実バイナリを同時稼働させた試験ではない。
- `atok-x3-fcitx5:detail-qt6-cjk`（network none、source RO）全CTest Debug **313/313 PASS**、ASan/UBSan **313/313 PASS**。`atok-x3-fcitx5-m32:resolute`（network none、read-only rootfs、UID 1000、repo/IIIMF RO、`/work/build/unit`のみRW）で`IIIMF_SOURCE_DIR=/ext/trunk sh tests/unit/test_readonly_fop.sh` **PASS**。
- 以上を受け、candidate/spanの`insertCapability`は環境変数未設定時にデフォルトで有効に変更。明示的な`ATOK_DETAIL_CONFIRM_INSERT=0`で全体を無効化し、`ATOK_DETAIL_CONFIRM_INSERT_SPAN=0`でspanのみを無効化できる。新viewerは旧engineのcapabilityフィールドが欠落している場合に確定項目を表示せず、旧viewerは追加フィールドを無視してreverse actionを送らない互換性を維持する。
- 合成mock・Docker検証のみ。実GUI/Fcitx設定/store操作、stage、commitは未実施。

## 2026-11-26 Viewer「確定」fake Wayland実ポインターE2Eとmock FE/workerの分離確認（未commit）

- 対象ソースはworktree `/home/khiyowa/ATOK for Linux X3/atok-x3-main-docs`、branch `fix/dictionary-classification-link`、HEAD `f172aa4b88a1379cc9cd0e1ddcaa798716e50ead`、未commit変更15件の状態。ビルドした `atok-detail-viewer` のSHA-256は `82bf67a261c0afe38c2fc6db88c33a1ca131c27a0eb44ec8297a7722d3938bc4`。全ハッシュと `git status` は `/tmp/opencode/evidence-confirm-final-20261126/source/SHA256SUMS.txt` に保存し、コンテナ内snapshot `/work/confirm-final-src` の同名ファイルSHA-256もworktreeと一致した。
- 隔離はDocker `atok-x3-confirm-e2e:local`（基底 `atok-x3-fcitx5:detail-layer-qt6`）で、`--network none`、`--cap-drop ALL`、`--security-opt no-new-privileges`、`--pids-limit 300`、bind mountなし。ホストのWayland/X11 socket、Fcitx socket、製品store、ユーザー設定はmountしていない。compositor本体は `QT_QPA_PLATFORM=offscreen` のQt Wayland Compositorと最小 `zwlr_layer_shell_v1` 拡張で構成し、viewer子プロセスだけにWayland displayを与えた。実KWinではない。
- 実ポインターE2Eは3 identity（type 22相当 `electronic:0`／`span`／ordinal 0、type 26相当 `span-only:0`／`span`／ordinal 0、通常候補 `electronic:0`／`candidate`／ordinal 1）で、fake compositorが `QWaylandSeat::sendMouse*Event` で配送する `wl_pointer` により、ダブルクリック選択→右クリック→メニュー下段「確定」クリックを実行した。3実行とも逆方向 `action:"insert"` は1件だけ受信し、identity、`token`／`requestToken` のnonce形式、`text:"confirmword"` が一致した。表示tokenをengineと同じ数値 `1` にした追試3実行も同様に一致した。共通検査行は `actions=1 identity=1 nonce=1 text=1 textval=<<confirmword>> set_selection=0 data_source=0 offer=0 focus_ok=1 residual=0 menu_closed=1 visible=1`。
- 同じ3実行すべてで、viewer接続の `wl_data_source`、`offer`、`set_selection` は確定操作の前後とも0件で、viewerはclipboard sourceを作成していない。ただしこれはprotocol-levelの判定で、既存clipboard ownerの内容を読み戻した試験ではない。
- 同じ3実行すべてで、別のxdgクライアントに与えたkeyboard focusは確定操作の前後で同一のままで、viewerのlayer surfaceへ移動しなかった。これもfake compositorのkeyboard focus判定で、実KWinのactivationや実アプリの入力focusを測ったものではない。
- 同じ最終ソースからビルドしたmock FE/workerの `test_detail_engine` は `ctest -R detail_engine_insert` で **24/24 PASS**（`/tmp/opencode/evidence-confirm-final-20261126/logs/e-insert-ctest.log`）、隔離containerでの再実行も **24/24 PASS**（`logs/isolated-insert-ctest.log`）。対象は通常候補・type 22・type 26の成功、double click、stale display／stale request、activeTab不一致、input drift、focus out、別context、timeout、quarantine、Error／FORWARD／COMMITと古い同一request frameの複合、focus race barrier、span capabilityのON／OFFを含む。viewer単体 `test_detail_copy_menu` も通常・隔離の両方でexit 0（`logs/confirm-copymenu.log`、`logs/isolated-copymenu.log`）。
- 上記viewerの送出wireとmock engineの受入／取消しwireは、同じsource・同じschemaで**別々に**検証したものであり、実viewerの逆方向frameを実engineへ直接流した連続E2Eではない。実Fcitx5、実ATOK LE、実worker、実storeは使っていない。
- 実施時点の区別: 全CTest Debug **313/313 PASS**、ASan/UBSan **313/313 PASS**、および `atok-x3-fcitx5-m32:resolute` の `test_readonly_fop.sh` **PASS** は、前節「決定論的barrier試験と通常のデフォルト設定」の実装段階で取得した結果であり、本節のfake Wayland E2E／mock 24/24（ログ時刻2026-11-26 02:36〜02:45 JST）では再実行していない。したがって313/313とm32 FOPを本節の時点で再確認したとは扱わない。
- 実GUI（native Wayland／XWayland、KWin）、実Fcitx5、実ユーザーstore、実ATOK製品は未使用で、実GUIでの選択・確定操作は未確認。利用者による確認が必要。証跡取得時点ではrepo編集・stage・commitを行っておらず、既存証跡も上書きしていない。

## 2026-11-27 候補なし辞典リンク後のHomeによるroot復帰

- type 22／26の候補なし辞典rootを保存し、認証済みリンク先ページの適用後にHomeでrootを再表示する。rootのtitle、全辞典entryとresource、初期選択辞典をowned snapshotとして保持し、新しいcomposition generationで再表示する。古いpage ledgerは破棄し、root表示のapply ackで再構築することで同一root leaseからのリンク再実行を保つ。
- HomeはLEへ送る前に捕捉し、Home press/releaseを局所的に処理する。context、focus、snapshot、epoch／入力generation、span identity／lease、helper有効性を確認し、説明表示、要求・transaction処理中、identity不一致等は対象外とする。既存explain表示経路は変更しない。
- RED: Home実装のないca9ea46相当の隔離コピーに今回のCMake／test fixtureを移してDebug buildし、`detail_engine_end_hidden_span_q22_home_return`と`detail_engine_end_hidden_span_correction_schema2_home_return`を実行。初回はfixture用`/tmp/opencode`未作成で開始できなかったが、隔離Docker内に作成して再実行し、両方とも同一root leaseでのリンク要求継続fixtureが失敗することを確認した。
- GREEN: `atok-x3-fcitx5:resolute` Dockerで最新ソースを再ビルドし、Debug全CTest **316/316 PASS**、ASan/UBSan全CTest（直列）**316/316 PASS**。説明表示中Homeを含むfocused試験も両構成でPASS。ASan試験で見つかった`detail_engine_navigation_outside` fixtureの検証時点を調整し、リンク先本文のviewer到着後に画像base64を検査するよう修正した。`git diff --check`もPASS。全CTest runner末尾の監査はworktree metadata不在で失敗したが、repoと共通git metadataをそれぞれ同じ絶対パスへRO mountし、`git safe.directory`を指定した独立`tools/audit_repository.py --working-tree`は**948 files PASS**。
- 実LE、実Fcitx、実GUI（native Wayland／XWayland）、実store、本番設定は使用・変更していない。コンテナの合成fixture結果を実GUI受入とは扱わない。

## 2026-11-27 詳細ビューア確定nonceのメモリ上限とHome release配送の回帰確認

- insert nonce trackerは、現在のdisplay tokenとserial high-waterのみを保持する定数メモリ方式とした。エンジンはtracker.consumeの前にdisplay tokenやgenerationなどのidentity gateを検証するため、古いdisplay tokenの再送はtrackerを更新せず拒否される。serialは、ゼロ、範囲外、形式不正、prefixの不一致、およびhigh-water以下の値を拒否する。受理時のみconsumeし、不正なactionによるnonceの枯渇を防ぐ。
- Homeに戻った後は、捕捉したHomeのrelease/repeatのみを抑制し、他のキーの新しいpressは通常通り送出する。releaseを取りこぼした場合は、その後の新しいpressで抑止状態を解除する。Home release guardの回帰試験を含め、全CTestで確認した。
- 同一displayでserial 302〜600を順次受理した後、それぞれの重複を拒否する回帰試験を追加した。Docker最新ツリーにおける、`test_insert_nonce`および関連エンジン試験を含む全CTestは、Debug 467/467、ASan/UBSan 467/467ですべてPASSした。コンテナ内で`/tmp/opencode`を作成してから実行し、IIIMFソースは`/external`に読み取り専用でマウントし、`IIIMF_SOURCE_DIR=/external/source/trunk`を指定した。
- m32 readonly FOPは、`atok-x3-fcitx5-m32:resolute`を用い、ネットワークなし、ルートファイルシステム読み取り専用、リポジトリおよびIIIMFソース読み取り専用、テスト出力用の`build/unit`のみ書き込み可能の条件で実行し、正常終了（exit 0）した。Docker runner末尾のauditはworktreeのGitメタデータがマウントされていないため失敗したが、リポジトリと共通のGitメタデータを同一の絶対パスに読み取り専用でマウントした独立の`audit_repository.py --working-tree`は952ファイルすべてPASSした。`git diff --check`もPASSした。
- これはDocker環境内での合成試験であり、実GUI、実Fcitx、Wayland、XWayland、ATOK LE、およびstoreでの動作は未確認である。設定や製品資産は変更しておらず、stageやcommitも行っていない。

## 2026-11-28 候補選択キーラベル切替の試験結果と共通timeoutによる停止リスク（未commit）

- branch `fix/property-candidate-settings`、基点HEAD `e91309486118e26a432564292e4457e478a3d01c`。PropertyAux GetPropertyでsection「入力・変換」／key「候補選択キー」を読み、「数字／英字」に応じ通常候補ラベルとcustomLabelを切り替える差分を作成した。予測候補のラベルなしは維持する。カスタムキー配列は未対応であり、英字の既定列A/S/D/F/G/H/J/K/Lと異なるキー割当では表示と実キー操作が一致しない可能性がある。
- 保存済みのDocker全CTestはDebug **322/322 PASS**（577.88秒）、ASan/UBSan **322/322 PASS**（594.16秒）。試験全件は成功したが、runner全体は末尾の`audit_repository.py`でexit 1となった。エラーはcontainerから`/home/khiyowa/ATOK for Linux X3/atok-x3-fcitx-connector/.git/worktrees/atok-x3-main-docs`のworktree metadataを解決できないことによる。別途、working treeに対する`python3 tools/audit_repository.py --working-tree`は954 files PASS。`git diff --check`もPASSした。これら全件結果の後に候補キーのrequest-current guardと関連fixtureを小修正し、最終作業ツリーの候補キー関連4試験（label decoder、Save Finish英字、不正値、ERROR）はDebug **4/4 PASS**、ASan/UBSan **4/4 PASS**。全322件はその小修正後には再実行していない。
- Save Finish成功callback後に設定を再取得し、`savePending`、request generation、session、epoch、active/reset状態を確認する。候補リストが可視でfocusが一致する場合だけラベルを再描画する。専用Engine fixtureはFinish後の英字切替、不正値／ERROR時のnumeric fallbackを確認する。Finishとdeadline切れや接続切断が同時に発生する競合全体の保証ではない。
- **安全性上のブロッカー**: `AsyncClient`の共通deadlineは既定3秒で、期限超過は`abort("IPC deadline exceeded")`を呼ぶ。`abort()`は共通IPC接続を閉じて現在要求・queueを破棄し、Engine failure callbackは`failed_=true`／`active_=false`として候補表示を消し、Engineからの以後の入力を停止する。したがって候補選択キーGetPropertyだけが応答しない場合でも、エラーは候補ラベル機能に局所化されず、通常入力を継続できない。ここでいうabortはFEの共通transport／Engine停止であり、これだけで監督対象workerプロセス自体の終了が保証されるという意味ではない。候補キーtimeout故障注入は未実施。この挙動を安全・局所的と評価できないため、機能要件に対する未解決問題として扱い、コミットを保留する。
- 実Fcitx、実GUI、native Wayland／XWayland、実store、製品設定は使用・変更していない。Dockerテストを実環境受入へ読み替えない。保存済み証跡は上書きしていない。作業ツリーには本機能のsource/test/docs差分とこの記録が残り、commitは作成していない。
## 2026-11-28 候補選択キーprofile readback再検証（未commit）

- 最新workerを外部一時領域 `/tmp/opencode/candidate-key-worker-current/atok-worker` にDocker m32で再ビルドした（SHA-256 `adabc43e8dca5171593c8b2cdd20ddc109212f3052a7742f9cb6ade0b5f1db3c`）。隔離fresh native store・実LEで保存前「数字」、Save Finish後「英字」、worker再起動後も「英字」を取得。Finish前後のkey S操作は既存KEY/COMMIT応答を維持した。詳細JSONは`/tmp/opencode/candkey_worker_reflect_result_20261128.json`。これはheadless IPC／実LEの確認であり、実GUI／実Fcitxでの入力成功ではない。
- m32 Dockerで最新`tests/unit/test_readonly_fop.sh`を再実行したところ、candidate-key worker fixtureのnative caseはPASSしたが、続くlegacy caseが`tests/unit/test_candidate_key_readback_worker.c:76`で期待値照合に失敗し、スクリプトはexit 134で停止した。従ってFOP suiteの今回結果はFAILであり、legacy検証は未完了。過去の成功結果を最新確認として扱わない。調査・修正後にnative／legacy plainおよびASan/UBSanを再実行する必要がある。
- `sh tools/docker/check-fcitx5.sh` による最新Debug／ASan全CTestは本記録追記時点で実行中。完了結果とrunner末尾auditの結果を別々に追記する。以前の322件結果は最新差分の確認には使わない。
- 新設計でもAsyncClient共通transport timeout・破損はfail-closedのままである。candidate queryが通常入力roleでprofileから返る場合のLE同期待ち経路を避けるもので、transport障害一般の局所化は行わない。カスタムキー配列、実GUI、実Fcitx、native Wayland／XWaylandは未検証。本番使用・push・commitは、legacy fixtureと最新全CTestが解決・成功するまで保留。
- 追記: 最初のFOP再実行ではlegacy store tmpfsをmode指定なし（既定mode）で作ったため、要求されるprivate store条件を満たさずlegacy fixtureが失敗した。tmpfsを`mode=0700,uid=1000,gid=1000`で作り直した再実行ではnative／legacy両方の候補worker fixture、ASan/UBSan両方を含む`test_readonly_fop.sh`全体が完了し、末尾`SUMMARY failures=0 control_failures=0`。この失敗はテスト起動条件の不備であり、worker実装の失敗ではない。全CTestの完了結果は別途確認する。
- 追記: 最新`sh tools/docker/check-fcitx5.sh`はDebug **323/323 PASS**（588.69秒）、ASan/UBSan **323/323 PASS**（600.80秒）。両方でIIIMF依存CTestは`IIIMF_SOURCE_DIR`未指定のため未登録（明示的skip）。CTest完了後のrunner監査だけはworktree Git metadataをcontainerから解決できず失敗した。別途、host側`python3 tools/audit_repository.py --working-tree`は955 files PASS、`git diff --check`もPASS。CTest結果とrunner全体のexit 1を混同しない。
- この証跡更新時点で候補機能に関係するsource/test/docs以外の差分は見当たらない。実GUI／実Fcitxは未確認のため、実環境入力成功や本番使用可能とは評価しない。
# 2026-11-28 codec-3 bitmask bulk Getを9項目へ拡張

- HEAD `78adcfb`からの第2修正。GetでLEが全ONを返すcodec-3設定について、保存済みprofile値を正確に返すwhitelistを既存2項目から計9項目へ拡張した。追加した候補系7項目と幅は、半角全角候補の自動追加=4、半角全角カタカナ候補の追加=2、半角全角英字候補の追加=2、半角全角数字候補の追加=2、半角全角記号候補の追加=2、後変換候補の追加=5、かな英字置換候補の追加=2。欠損値は従来どおり不在として扱い、profileに行を作らずLE既定値を維持する。
- RED: 新しいprofile helper試験では追加7項目の正確な値・幅・各OFF bit・全9項目の同時格納・不正幅・欠損・他section／未知keyの非介入を追加。変更前のhelperでは候補keyが未認識となり、期待した保存値ではなく未変更値が返って失敗（Python unittest **8件中失敗あり**）。worker fixtureにも純正GUIの106-key bulk内で既存2＋追加7＋非対象keyが同居する合成replyを追加し、変更前のprofile値照合が失敗することを確認。
- GREEN: `python3 -m unittest tests.unit.test_bitmask_profile -v` **8/8 PASS**。Docker m32 plainで従来`test_bitmask_worker`と新規`test_bitmask_bulk_worker`がPASS。新規worker fixtureのASan/UBSan/LSanもPASS。fixtureは純正GUIと同じ106 keyを要求し、9対象全てをbulk内へ配置。既存の`tests/unit/test_readonly_fop.sh`全体をDocker `atok-x3-fcitx5-m32:resolute`で再実行しexit 0。Dockerはnetwork none、read-only root、cap-drop ALL、no-new-privileges、UID/GID 1000、repo・IIIMF source read-only、専用build/unitのみ書込み可能、fresh store tmpfs。全体ログは`/tmp/opencode/fop_bitmask_20261128.log`。
- worker fixtureは全9項目のOFF bit保持、非対象key維持、重複key／幅不正拒否、欠損候補をLE値のまま維持、他section非介入、通常role非介入、保護属性不正の拒否を確認。reply用UTF-16割当は共通上限9に拡張し、解放ループも同じ上限で検査した。Sanitizerでは9値同時置換とエラー終了経路のリークなしを確認。
- 実LEの隔離fresh-store再試験では、更新workerで句読点モード6値（`1111`, `0111`, `1011`, `1101`, `1110`, `0000`）をSave→Finish→Get／新worker再起動後Getし、各readbackと実入力効果がPASS。Dockerは`--network=none`、read-only root/product/runtime、UID/GID 1000、private fresh store。生成worker SHA-256 `ab7e0dedd4eb891e54e4ebbe61523a012e32e1b7d1bb417387f59b3df88cb55c`、結果は`/tmp/opencode/bitmask-real-20261128/punct-sanity/`。
- 追加7候補項目も、各fresh native storeの隔離実LEでGet baseline→個別Save→Finish→Get→worker再起動後Getを実行し、すべて保存値一致。半角全角候補の自動追加は既定baseline `1111`から`0111`へ、他6項目もそれぞれ幅2または5の混合値へ変更・維持できた。全9項目の同時bulk Get→同じ値でbulk Save→Finish→bulk Getを行い、さらにworker再起動後も9値すべて一致した。候補7項目のログは`/tmp/opencode/bitmask-real-20261128/candidate-save-restart.log`。これは隔離native LE IPCの保存・再読出し確認であり、実際の候補選択効果を証明しない。
- 純正GUI相当の106-key bulkは合成host fixtureで確認した。実純正GUI／Fcitx／Wayland／XWaylandは未確認。実store、本番GUI、Fcitx設定は使用・変更していない。`git diff --check` PASS。

### 追試: Debug／ASan・UBSan CTest

- `ATOK_EXTERNAL_DIR="/home/khiyowa/ATOK for Linux X3/investigation" sh tools/docker/check-fcitx5.sh` を実行し、Docker Debug **472/472 PASS**（586.00秒）、ASan/UBSan **472/472 PASS**（602.36秒）。両構成で全CTestが完了。
- CTest完了後、runner末尾の`audit_repository.py --working-tree`だけはコンテナからworktree Git metadata `/home/khiyowa/ATOK for Linux X3/atok-x3-main-docs/.git`の実体である`/home/khiyowa/ATOK for Linux X3/atok-x3-fcitx-connector/.git/worktrees/atok-x3-main-docs`を解決できず失敗し、runner全体はexit 1。CTest成功とaudit失敗を区別する。全出力はOpenCode shell log `/home/khiyowa/.local/share/opencode/shell/10a057de9afc9ba6d4a7456bec2ccabcbad39d9c/sh_2218c3370001NshJX9T2hWlUFF.out`。

## 2026-12-01 旧分岐全体照合で見つかった5件の修正と検証範囲

- 基点は`main`の`ed6d125`、修正ブランチのHEADは`3d46fe0`、照合した旧ブランチは`26a3abc`。2026-12-01に旧分岐全体を照合し、見つかった5件をテスト先行で修正した。各RED/GREENコミットは次のとおり。
  - 設定保存handoff: RED `c83d946`、GREEN `4410061`。
  - GUI probe競合: RED `3c3f146`、GREEN `70a86b2`。
  - 辞書resourceのUTF-16検証: RED `458c9b1`、GREEN `80cab94`。
  - dicsetのUTF-8境界: RED `876a9c0`、GREEN `0ac4379`。
  - 候補readback破棄中の送信: RED `379952c`、GREEN `3d46fe0`。
- Docker Debugの全CTestは**532/532 PASS**。ログは`/tmp/opencode/atok-review-20261201/evidence/regress-3d46fe0.log`。統合対象は**16/16**。追加Python試験はDicUT **51件**、GTK2 **25件**、UTF共有 **1件**がPASS。
- dicset個別試験は独立コピーでplainおよびASanが成功した。一方、広い`test_readonly_fop.sh`はlegacy store root未設定で停止したため、同スイートは未検証であり、成功とは扱わない。
- 実GUI、native Wayland、XWaylandは未確認。旧ブランチの削除も実施していない。これらの未確認事項を実環境での成功や完了と解釈しない。
- その他のレビュー残件は未解決である。具体的にはM-3（文節移動時の隠しページ）、3-1（自動復旧）、1-4（caret/free_cache）、256件キュー、M-4/M-5（重複整理）。本記録はこれらの解消を示すものではない。

### 追試: read-only FOP suite（2026-12-01）

- スナップショット`3d46fe0`に対し、以前「legacy store root未設定で停止」と記録した`tests/unit/test_readonly_fop.sh`を追試した。Dockerは`--network=none`、`--cap-drop=ALL`とし、ソースおよびIIIMFは読み取り専用で使用した。コンテナ内の`/var/lib/iiim/le/atokx3`は、UID/GIDを実行ユーザーに一致させた`mode=0700`のtmpfsとして用意し、fresh storeで実行した。
- スイートは終了コード0で完了した。ログ: `/tmp/opencode/atok-review-20261201/evidence/fop-3d46fe0-retry.log`。
- 実GUIおよび本番データは使用していない。この追試はDocker内の試験結果であり、実環境での動作確認を示すものではない。

### 1-4とM-3の解消、1-2の解消確認（2026-12-01）

- M-3（文節移動時の隠しページ）: RED `19b0b1c`/`c77ee39`、GREEN `af9afff`/`e674f18`。候補ページ差し替え後のreverseマップ再取得を含む。adapterテスト（32bit・ASan/UBSan）は終了コード0。ログ: `/tmp/opencode/atok-review-20261201/evidence/span3-nav-green.log`。
- 1-4（host所有IIIMFキャッシュ未解放）: RED `390e7fe`、GREEN `a0cb452`。`host_destroy`で`free_cache`による解放を追加。`test_readonly_fop.sh`全体は隔離ストアtmpfs付きで終了コード0。ログ: `cache-lifecycle-green.log`。
- 1-4（外部IIIMF `SunIMSubr.c` caret拡張UAF／二重解放）: 原本は変更せず、ビルド時の一時コピーから早すぎる`free`を除去するoverlay方式を採用。RED/GREENテスト `3169b12`（原本ASanでheap-use-after-freeを検出、overlayでASan/UBSanクリーン、511/512/513 UTF-16単位を動的検証）、workerビルド反映 `8eaadd8`。ログ: `caret-extension-5.log`（原本ASan失敗とoverlay GREEN）、`worker-build-overlay.log`（overlay付きworkerビルド成功）。IIIMF原本のsha256不変もテスト内で検証している。
- 1-2（`DetailBridge::reapLater`の無制限detachスレッド）: 現行コードはpidfd監視＋イベントループタイマーの`ChildReclaimer`へ置換済み（`57010bb`）。`std::thread`・`detach`・`sleep_for`・`waitpid`は`detail_bridge.cpp`に残存していないことを確認した。追加修正は不要。
- 以上はDocker内の試験結果であり、実GUI・native Wayland・XWaylandでの入力確認は未実施。

### 追加修正と検証上の訂正（2026-12-01）

- 設定のライブリロード失敗時に通常セッションを再作成する変更（`1e5f229`）と、`span_link_wire`内の検索語検証の共通化（`98540c0`）をコミットした。親がDocker内でread-only FOPスイートを再実行し、終了コード0を確認した。ログ: `/tmp/opencode/atok-review-20261201/evidence/fop-poison-dedup-3.log`。これは全体回帰や実GUIでの成功を意味しない。再作成時のフォーカスと設定状態の整合性は追加確認中である。
- ユーザー辞書の設定文字列に共通の変換上限を適用した（`605e3b4`）。担当のFOPスイートに加え、親がDocker内で関連テストの通常版とASan/UBSan版を実行し、成功した。ログ: `/tmp/opencode/atok-review-20261201/evidence/userdic-parent-check.log`。
- ワーカー障害後の復旧は未コミットの変更がある。ソース契約テストとビルドに加え、実際のEngineとソケットを使う連続障害テストを追加した（`8a3079a`）。初回復旧後に古い設定読み戻しの待機状態が残り、入力が妨げられる問題を検出した。修正と再検証が必要であり、完了扱いしない。ログ: `/tmp/opencode/atok-review-20261201/evidence/worker-retry-dynamic-red-3.log`。
- タイマーの自己破棄がイベントループを停止させるとした先の説明は、試験側で終了用タイマーの所有権を保持しなかったことによる誤判定だった。終了条件を修正した試験では、ASan/UBSanを有効にして自己破棄と後続タイマーの完了を確認した。自己破棄によるハングの根拠として旧試験を扱わない。
- 実環境への導入、ユーザー設定の変更、旧ブランチの削除は行っていない。

### 最終再レビュー（2026-12-01）

- コード先端`32c9bea`。親側DockerでDebug CTest **535/535件成功**を確認。
- R1～R5の5件が残っている。詳細は`docs/review-20261201-final.md`を参照。
- 実GUIは未確認。報告後、追加修正・試験を行わず停止した。

### 2026-12-01 R1〜R5修正後の再レビュー（421f2a0）

- 親が `f3de456..421f2a0` の修正差分と関連箇所を再レビューした。結論は要修正。前回のDebug CTest 537/537成功とreadonly FOP成功を否定するものではないが、既存試験で確認していない3件を一時テストで検出した。今回のレビューでは製品コードとリポジトリ内のテストを変更していない。
- **High / R1** — `src/fcitx5/engine.cpp:1209-1227,2631-2635`。容量不足で保留キーが残っていても、新規打鍵はその列に追加されず直接配送される。reset中に256件を受理し、バリア解除後の配送中にzを追加すると、旧キー列のindex 255で期待v（118）より先にz（122）が届いた。新規キーも既存保留列の末尾に直列化する必要がある。ログ: `/tmp/opencode/fresh-input.log`。モックは順序不一致を検出して終了するため、その後の接続断は別個の製品障害として数えない。容量超過によるabortの可能性も静的には残るが、今回動的に確認したのは順序逆転である。
- **Medium / R3** — `src/worker/main.c:2604-2620`。再生成後のフォーカス復元に失敗すると、新しいセッションは非フォーカスのまま残る。2回目のEscapeでは `was_focused==0` を根拠にフォーカス復元を省略し、隔離状態を解除する。host_createが本番実装と同様にfocusを0にするフィクスチャとhost_focus失敗を使い、2回目のEscapeで隔離維持のアサーションが失敗することを確認した。元のフォーカス復元要求を再試行間で保持する必要がある。ログ: `/tmp/opencode/repeat-focus.log`。
- **Medium / R5** — `src/worker/main.c:1995,2021-2026`。フォーカス復元失敗で保護対象となったセッションを再度rebuildすると、直前失敗後の `ui.focused==0` を根拠にフォーカス復元を省略して保護を解除する。フィクスチャで再試行後のfocusedアサーション失敗を確認した。元のフォーカス要求を保持する必要がある。ログ: `/tmp/opencode/refresh-repeat-focus.log`。
- R3/R5はモックへの故障注入による復旧仕様の検証であり、実LEでフォーカス失敗を再現したものではない。現行host_focusはif_SetSCFocusの戻り値を確認しないため、本番で同じ条件が観測されるかは未確認である。
- R2のCREATE成功後AUX再開、R4のuint16_t配列への値コピーには、今回の差分から追加指摘はない。ただしAUX動的試験は再接続までであり、GUI要求の応答往復までは確認していない。無関係な機能追加は認められなかったが、R1では新しい保留状態と入力受付の整合性が不足している。全変更が最小差分であることや、マージ可能とは判定しない。
- 再現用スクリプト: `/tmp/opencode/review-421f2a0-probes.py`。Docker `atok-x3-fcitx5-m32:resolute`、network無効、製品資産不使用、リポジトリ・既存build・外部IIIMFは読み取り専用で実行した。初回のリンクはlink.dへの書込みが読み取り専用mountで拒否されたため、一時テストのリンク依存ファイル出力だけを除いて再実行した。3件とも期待するアサーションまたは順序検査で失敗した。作成した実行ファイルと一時オブジェクトは削除済みで、スクリプト・テストソース・ログは保持している。
- 実GUI・native Wayland・XWaylandは未確認。依頼は再レビューのため追加修正には着手せず、報告で停止する。

### 2026-12-01 再レビュー3件の修正
- 保留入力中の新規打鍵・変換キー・frontend再配送を保留列に加えてFIFOを維持（34555e1）。既存上限は維持し、通常キー・変換キー押下／解放・frontend再配送の動的回帰を追加した。
- session再生成失敗後のフォーカス復元意図をID単位で保持し、連続失敗時の隔離・設定refresh保護を維持する（aa96795）。2度失敗後に成功するEscapeと、非フォーカス状態からのrefresh再試行をフィクスチャで検証。旧動作はRED。
- 親側Docker atok-x3-fcitx5-m32:resoluteでフルビルド・Debug CTest 537/537成功（153.76秒、ログ /tmp/opencode/atok-review-20261201/evidence/review2-full-regression.log）、readonly FOP全体成功（ログ /tmp/opencode/atok-review-20261201/evidence/review2-focus-parent.log）。関連fcitx_ipc等3/3成功。実GUI・実LE失敗系は未確認。修正後の独立した再レビューは未実施。

### 2026-12-01 aa96795の再レビュー

- 対象: `421f2a0..aa96795` の2コミットと関連箇所。親自身による再レビューとDockerの追加試験で、High 1件・Medium 1件を確認した。結論は要修正。前回のDebug CTest 537/537成功とreadonly FOP成功はそのまま有効だが、今回の境界条件を確認するものではない。今回、全体試験は再実行していない。
- **High / 再配送キーの順序逆転** — `src/fcitx5/engine.cpp:655-665,675-700,2647-2651`。frontendReplayを入力パイプラインへ戻した際、Engine::keyEventが排出中のガードまたは残りの保留入力を見て、同じキーを保留列の末尾へ追加する。再配送x→通常yの保留列から、workerにy（121）がx（120）より先に届くことを確認した。再配送済みのキーと新規入力を区別する必要がある。既存fixtureは `--disable=all` のため通常キーがEngineに戻らずforwardKeyへ流れ、この問題を検出しない。追加fixtureではイベント監視からEngine::keyEventへ渡して入力メソッドの処理段階を模擬した。実GUI試験ではない。ログ: `/tmp/opencode/frontend-replay-fifo.log`。順序不一致の後にモックが終了して起きる接続断は、別個の製品障害として数えない。
- **Medium / フォーカス解除後も古い復元要求が残る** — `src/worker/main.c:2019-2020,2046-2052,2587-2600`。フォーカス復元失敗後に明示的なW_FOCUS=0が成功してもrefresh_focus_idsを消さないため、次の再生成で古い要求に基づき再フォーカスする。失敗→FOCUS=0→再生成のfixtureで、非フォーカスを維持するアサーションが失敗した。別セッションがactiveの場合、本番host_focusは他セッションをunfocusするため意図しないフォーカス移動につながる。明示的なフォーカス変更で復元要求も更新する必要がある。ログ: `/tmp/opencode/explicit-unfocus.log`。モックへの故障注入による確認であり、実LEのフォーカス失敗を再現したものではない。
- 再現スクリプト: `/tmp/opencode/review-aa96795-probes.py`。一時テストのソースとログを保持し、作成した実行ファイル・オブジェクトは削除済み。Docker `atok-x3-fcitx5-m32:resolute`、network無効、repo・既存build・外部IIIMFは読み取り専用、製品資産不使用。初回は試験用/tmp/opencodeがなくmkdtempに失敗したため、コンテナ内の試験用ディレクトリを用意して再実行し、両条件の失敗を確認した。
- 前回3件に対する修正は入っているが、上記の境界条件に不備が残る。無関係な機能追加は認められなかった。復元要求の寿命と再配送のガード条件の整理が必要であり、マージ可能とは判定しない。コード修正は行っていない。実GUI・native Wayland・XWaylandは未確認。

### 2026-12-01 aa96795再レビュー2件の修正

- frontend再配送を新規入力と識別し、保留FIFOの先頭の順序を維持（`8db90cd`）。再配送中にreset・readback待ちが生じた場合は先頭へ戻して排出を中止する。実Engineのイベント処理を模擬するFIFO回帰試験を追加し、旧動作のREDと修正後GREENを確認した。担当側の関連16試験はDebugおよびASan/UBSanで各成功（IIIMF依存試験は未登録）。
- 明示的なフォーカス変更が成功した場合、古い復元意図を更新する（`41015e8`）。focus-out失敗時の意図保持、成功時の解除、別セッションへのfocus移動後に古いセッションが奪い返さないこととpoison維持をフィクスチャで確認した。
- 親側Docker `atok-x3-fcitx5-m32:resolute`でフルビルドとDebug CTest **538/538成功**（154.13秒、`/tmp/opencode/atok-review-20261201/evidence/review3-full-regression.log`）。readonly FOP全体成功（`/tmp/opencode/atok-review-20261201/evidence/review3-focus-parent.log`）。実GUI・実LEフォーカス失敗は未確認。修正後の独立した再レビューは未実施。

### 2026-12-01 機能単位squashと再レビュー
- HEAD 41015e8をバックアップ `backup/review-20261201-before-functional-squash` に保持し、別worktreeで f3de456以降の同一機能をsquash。ファイルツリーが完全一致することをgit diffで確認した。コード先端 e4daea7。もとの未コミット証跡は保持。
- High: `src/fcitx5/engine.cpp:501-510,655-664,2584-2592`。reset中に変換キー等を保留するとconversionBarrierPending_が増えるが、続くresetはdeferredKeys_だけclearし、破棄された保留キー分のバリアを解放しない。deactivateやdestroyにも同様のclear箇所がある。バリアが残ると以降の通常キーが不要なfrontend再配送経路へ入る。一時テストでreset→変換キー保留→重複resetの直後、バリア件数が0であるべきアサーションの失敗を確認。ログ `/tmp/opencode/reset-barrier-review.log`、再現スクリプト `/tmp/opencode/review-squash-barrier-probe.py`。実GUI未確認。コード修正は行わず、マージ可能とは判定しない。
- 前回Debug CTest 538/538とreadonly FOP成功はsquash前の同一ツリーでの結果。今回全体試験を再実行していない。実GUI・実LE失敗系未確認。

## 2026-12-01 保留変換バリア破棄の修正

- reset・deactivate・context破棄で未配送の保留キーを捨てる際、変換キー／frontend再配送に対応する予約だけを解放する（`4cc0c72`）。AsyncClientに配送済みのdecision予約は保持する。
- 重複reset時の両種予約解放、deactivate・destroyでの保留予約解放と配送済みdecision予約維持、frontend replay順序を動的テストで確認した。親側Docker `atok-x3-fcitx5-m32:resolute`でフルビルド、追加のライフサイクル試験およびDebug CTest **538/538成功**（153.73秒）。ログ: `/tmp/opencode/atok-review-20261201/evidence/barrier-full-regression.log`。
- 今回のsanitizer全体、startup中の予約破棄、実GUI・実LEは未確認。修正後の独立した再レビューは未実施。

### 2026-12-01 4cc0c72再レビュー

- reset・deactivate・通常のcontext破棄で、未配送予約だけを解放し配送済みdecision予約を保持する差分を親が再レビューした。今回の変更自体に追加指摘はないが、前回未確認のnative起動中の破棄で予約解放漏れが残る。
- **Medium** — `src/fcitx5/engine.cpp:2644-2646`。起動中に変換キーを受理するとstartupKeys_とconversionBarrierPending_が増える。destroyContextのworkerStarting_分岐はstartupKeys_だけを消し、予約を解放せずreturnするため、後続の通常キーが不要なfrontend再配送経路へ入る。mock native workerを使い、activate→Henkanのイベント入力→起動完了前のcontext破棄を実行し、予約が0になるべきアサーションの失敗を確認した。ログ: `/tmp/opencode/startup-destroy-review.log`、再現: `/tmp/opencode/review-4cc0c72-startup.py`。
- 前回のDebug CTest538/538成功とは別の境界条件であり、今回は全体試験を再実行していない。Docker networkなし・repo/build読み取り専用・mock workerのみで検証した。実LE・実GUIは未使用。コード修正は行わず、全残件解消とは判定しない。

### 2026-12-01 起動中context破棄時の予約解放

- native worker起動中のcontext破棄でstartupKeys_とconversionBarrierPending_を共に破棄する（`004af70`）。起動中のHenkanと後続frontend再配送を保留して破棄し、置換contextの通常入力がworkerへ届くこと、起動中deactivateでも予約が消えることをmock native workerで確認した。修正前のREDは `/tmp/opencode/startup-destroy-review.log`。
- 親側Docker `atok-x3-fcitx5-m32:resolute`でフルビルド・Debug CTest **540/540成功**（154.69秒）。ログ `/tmp/opencode/atok-review-20261201/evidence/startup-fix-regression.log`。実GUI、実LE、全体sanitizerは未確認。
- 親が今回のコード差分、破棄・deactivate・failureの予約クリア経路を再レビューし、今回の変更に新たな指摘はなかった。追加したnative mock試験は実GUIを証明しない。

## 2026-12-02 2c5eb86以降の修正とfocus世代レビュー

- 開始時点の基点は`2c5eb86`。以降のコミットは、`f5ffbdf`（input context handoff後のactivation状態復元）、`b0b6073`（span link遷移時のtab identity保持）、`5b85534`（transport queue圧迫時の安全な入力保留）、`9659efd`（途中入力を挟んだ候補キー設定維持）、`76775c9`（quarantine復旧後の入力mode再検証）、`8194bc5`（focus loss時のhidden candidate状態追跡）、`8239884`（描画辞典リンクとwire制約の整合）、`f0e9089`（lifecycle要求向け上限容量の確保）、`143b5b5`（通常入力でのfocus generation維持）の順である。
- 最後の`143b5b5`前に親レビューで実キー入力時のfocus世代欠落を検出した。focus世代を保持できない旧状態を使ったREDでは回帰fixtureが失敗し、修正後のGREENで通過した。修正前の全CTestは親Dockerで**557/557成功、157.91秒**。この全体結果は`143b5b5`適用前であり、適用後の確認は対象試験**3/3成功**に限る。
- 担当側のdebug/sanitizer試験は**407/407成功**（IIIMF依存試験は未登録、`143b5b5`適用前）。M2-5のm32 sanitizer試験も成功した。親Dockerの実行条件は外部IIIMFを読み取り専用で参照し、network none。いずれも実GUIまたは実LEでの確認ではない。
- readonly FOPは、全体ディレクトリの必要条件不足により未完了であり、成功とは扱わない。P4 startup/pidfdは既存設計のまま。本試験範囲では同一IDの全体再表示、およびstartup保留キーの個別試験を確認していない。実GUI・実LEは未確認である。
- 追試として、`143b5b5`適用後の最終コードを親Dockerで全ビルドし、外部IIIMF読み取り専用・network noneの条件でDebug CTest **558/558成功**（158.27秒）を確認した。ログ: `/tmp/opencode/atok-review-20261201/evidence/review1201-2-focus-final-regression.log`。これは`143b5b5`適用前の557/557とは別の最終コード試験である。

## 2026-12-02 readonly FOP legacy試験の追試

- 以前のreadonly FOP legacy試験は、必要な`/var/lib/iiim/le/atokx3`がないため停止しており、未完了として記録していた。親側でDocker `atok-x3-fcitx5-m32:resolute`を使い、network none、read-only rootfs、cap-drop、UID/GID一致、mode 0700のfresh tmpfs store、repositoryおよびIIIMFの読み取り専用mount、作業領域tmpfsの条件で`tests/unit/test_readonly_fop.sh`全体を実行し、exit 0を確認した。
- ログ: `/tmp/opencode/fop-parent-20261202-gS7dS5.log`。実LE・GUI・実storeは未使用。ホスト設定変更なし。

## 2026-12-02 R1202修正と親側回帰確認

- **R1202-1**（`7cbcda4`）: 未訪問rootタブの元entryを認証する修正。旧版でREDを確認し、親側対象試験**3/3成功**、担当側`detail_engine`**126/126成功**。
- **R1202-2**（`166bfd0`）: 非recoveryのmode/character読戻しを専用2枠とし、満杯時に再試行する修正。旧版REDを4条件で確認。担当側Debug**22/22成功**、対象ASan/UBSanも成功。統合試験では`fcitx_ipc`モックEOFにより一度失敗したが、単独再実行は成功した（原因未特定）。親側対象試験**18/18成功**。
- 両修正後、親側Dockerでnetworkなし・IIIMF読み取り専用のフルbuildを行い、Debug CTest **563/563成功**（160.79秒）を確認した。ログ: `/tmp/opencode/review1202-regression-wywQRV.log`。`git diff --check`も成功。
- 実GUI・実LE、両修正後の全体ASan/UBSan、readonly FOPは未確認。これらの成功を示すものではない。

## 2026-12-02 未使用 AsyncClient::enqueueAhead 削除後の全体試験

- 未使用の`AsyncClient::enqueueAhead`を削除した後、親側Dockerでnetwork無効、リポジトリおよび外部IIIMF読み取り専用の条件で全体ビルド・Debug CTestを実行し、**563/563成功**（163.34秒）を確認した。ログ: `/tmp/opencode/remove-enqueue-debug-kDPwWk.log`。
- ASan/UBSanは初回ビルドが時間上限で中断したため再開。並列CTestでは**562/563成功**となり、`fcitx_installed_help_menu_missing`が失敗した。ヘルプaction自体は存在していたが、失敗原因は未特定。並列実行との干渉は仮説であり、原因として確定していない。ログ: `/tmp/opencode/remove-enqueue-asan-resume-sQ0GkU.log`。その後、全件を直列で再実行し**563/563成功**（679.60秒）を確認した。ログ: `/tmp/opencode/remove-enqueue-asan-serial-LL2bW5.log`。
- 実GUI・実LEは未確認。

## 2026-12-04 Kubuntuインストーラーの未使用i386パッケージ除去

- 現行stageのATOK X3実行で不要と調査で確認した9件（libcrypt1:i386、libpam0g:i386、libwrap0:i386、libxml2-16:i386、libxt6t64:i386、libxaw7:i386、libxmu6:i386、libxpm4:i386、libxtst6:i386）を、`tools/package/install-kubuntu-2604.sh`の`I386_PACKAGES`と`docs/kubuntu-2604-install.md`のi386一覧から除去した。必要8件（libc6、libgtk2.0-0t64、libpango-1.0-0、libpangoxft-1.0-0、libx11-6、libglib2.0-0t64、libstdc++6、libgcc-s1）とPangoX固定取得は維持した。詳細ビューアとテスト用Dockerの依存一覧は変更していない。
- `tests/test_kubuntu_2604_install.py`へ回帰テストを追加し、plan出力で削除9件が現れないことと必要8件が現れることを確認した。Docker `atok-x3-test:bookworm`（network none、read-only rootfs、cap-drop、UID/GID一致、リポジトリ読み取り専用）で対象**15/15成功**（0.22秒）。
- 実GUI・実LE、実インストーラー`--apply`によるホストへの導入は未確認であり、本結果はそれら成功を示すものではない。

## 2026-12-04 Kubuntu 26.10 で情報ウインドウが出ない報告の隔離調査（調査のみ・修正なし）

- 対象: branch `fix/kubuntu-2610-installer` HEAD `b135923`（作業ツリーは無変更）。利用者報告は「Kubuntu 26.10で導入すると変換はできるが情報ウインドウが出ない」。情報ウインドウは `src/fcitx5/detail_bridge.cpp` が `pidfd_spawn` で起動する `atok-detail-viewer`（`docs/refactor-v1.0.0-20261129.md` N-3 `474877e`）と特定して調査した。
- 環境: hostはUbuntu 26.04.1（glibc 2.43、kernel 7.0.0-44）。新規Dockerイメージ `atok-x3-fcitx5:2610-dev`（ubuntu:26.10 = glibc 2.44-1ubuntu2.1、Qt 6.11.2、fcitx5 5.1.22、ICU 78、LayerShellQt 6.7.5）、`:2610-x11`、`:2610-trace`、`:2610-runtime`、`:2610-ctest`、`:2610-layer`。全実行は既存runnerと同じ安全条件（`--network=none`、`--cap-drop=ALL`、`--security-opt=no-new-privileges`、`--user 1000:1000`、tmpfs `/tmp:rw,exec,nosuid,nodev`、リポジトリは read-only bind mount、製品資産・実store・実ホーム・Docker socket未使用）。開発依存とイメージ取得だけネットワーク使用（実LE隔離試験とは別枠）。リポジトリ内は書き換えず、全成果は repo外 `/tmp/opencode/atok-pidfd-2610/`。
- **pidfd syscall / glibc symbol は26.10で正常**（再現せず）: `pidfd_spawn`/`pidfd_spawnp` は glibc 2.44 に存在。`pidfd_open(self)`→`pidfd_send_signal(self,0)`→`waitid(P_PIDFD, WNOWAIT)` は ECHILD を返し `pidfdOperationsAvailable()==true`（host 26.04でも同一）。26.10でリポジトリを read-only mount し `cmake -DATOK_BUILD_DETAIL_VIEWER=ON` で configure・build 成功、選択CTest **34/35 PASS**（`detail_protocol`、`detail_pidfd_probe`、`detail_pidfd_unavailable`、`detail_reap_{normal,term,ignore,abandon,multiple}`、`window_actions_*` 全22、`detail_engine_lifetime`、`detail_lifetime_{key_navigation,close,focus}`）。残る1件 `detail_reap_no_pidfd` はバイナリ未ビルドによる Not Run で失敗ではない（`logs/ctest-2610.log`）。
- **seccomp も原因ではない**: Docker既定profileでは `clone3` が ENOSYS になるが、glibc 2.44 の `pidfd_spawn` は `clone(CLONE_VM|CLONE_VFORK|CLONE_PIDFD)` へフォールバックして成功（`pidfd_spawn rc=0`、実子の `waitid` 成功、`strace` で `clone3 ENOSYS`→`clone`→`close_range(3,…,0)`→`execve` 成功を確認）。`--security-opt seccomp=unconfined` では `clone3` 成功。残る `errno=38` は glibc 内部の残存値で失敗ではない。
- **viewer起動と protocol は26.10で成功**: `QT_QPA_PLATFORM=xcb` + Xvfb で socketpair stdin に 4byte長 + JSON display frame を流すと `viewer event=startup backend=xcb` → `event=show visible=1` → `event=display reason=displayable ordinal=1 shown=1`、`xwininfo` に 400x440 の窓、stdin EOFで exit 0。headless weston でも `backend=qt-toplevel` で同じく shown=1。protocol受理条件として `ordinal==0` の非span display frameは `parseDisplay` が拒否し viewer は exit(2)（`ordinal>=1` が必要）。
- **26.04ビルド→26.10実行（installerと同じ形）**: `atok-x3-fcitx5:detail-qt6-cjk`（26.04）で build した `atokx3.so`／`atok-detail-viewer` は 26.10 runtime で `ldd` 全依存解決（`libFcitx5Core.so.7`／`libFcitx5Config.so.6`／`libFcitx5Utils.so.2`、ICU78、QPA plugin xcb/wayland/offscreen 揃う）。26.04ビルドの試験バイナリを 26.10 で実行した選択CTestは **35/35 PASS**（`detail_reap_no_pidfd` を含む、`logs/ctest-2610-runtime-on-2604-build.log`）。
- **再現した唯一の失敗（layer-shellビルド限定）**: 26.04でビルドした `ATOK_DETAIL_LAYER_SHELL=ON` の viewer を 26.10 runtime（LayerShellQt 6.7.5／Qt 6.11）で headless sway 上に実行すると **2/2回**で
  `qt.nativeinterface: Native interface revision mismatch (requested 1 / available 2) for interface QWaylandApplication`
  → `viewer event=startup backend=layer-unavailable layer_protocol=0 layer_shell=0`
  → `event=display reason=layer_unavailable … shown=0`（窓なし）。同一バイナリの26.04コントロール（LayerShellQt 6.6.4／Qt 6.10.2 + sway）では `backend=layer` で `shown=1`。同一条件下で 26.10ビルドの layer viewer は `backend=layer` / `shown=1`。ログ `logs/layer-shell-2610-vs-2604.log`、`logs/layer-shell-2604-control.log`。
  原因箇所は `src/detail/layer_shell_surface.cpp:90` の `qApp->nativeInterface<QNativeInterface::QWaylandApplication>()`（ネイティブinterface revisionはヘッダ側でインライン展開されるため **ビルド配布版に固定**）で、26.10のQt 6.11では不一致で null になり `configureBackend()` が `Backend::LayerUnavailable` を返し、`src/detail/viewer.cpp:1078` の fail-closed 分岐で `hide()` して表示しない。layer-shellビルド＝`--with-layer-shell`／`--with-kwin-placement` の導入構成に該当し、変換・候補窓はそのまま動く。非layer（既定の `--with-detail-viewer`）ビルドは libwayland 依存がなく（`readelf -d` で NEEDED 0件）、26.04ビルドでも26.10で窓が出る。
- **installer依存名は26.10で全て解決**: 64bit一覧（fcitx5、fcitx5-config-qt、fcitx5-frontend-{gtk3,gtk4,qt5,qt6}、libqt6core6t64、libqt6gui6、libqt6widgets6、libqt6dbus6、liblayershellqtinterface6、qt6-qpa-plugins、qt6-wayland、ffmpeg、fonts-noto-cjk）と i386 8件（`dpkg --add-architecture i386` 後、libc6:i386 2.44 等）に欠落なし。26.10のfcitx5は 5.1.22（26.04は5.1.19）でsonameは同一。
- **調査中にはまった点（結論ではない）**: `detail_bridge.cpp` は `<sys/syscall.h>` を含まないため、`-std=c++17` で単独コンパイルすると `SYS_pidfd_open` 未定義となり `pidfdOperationsAvailable()` が `#else return false` 側に落ちて情報ウインドウだけが無効化される（`-dM -E` で 26.04/26.10 とも確認）。productionは `CMAKE_CXX_STANDARD 20`（`-std=gnu++20`）で両配布版とも `SYS_pidfd_open`/`SYS_pidfd_send_signal` が定義されるため実害は観測していない。自作C++ harness（`detail_bridge.cpp` を直接 include し `bridge.start()`/`bridge.display()` を呼ぶだけ）では、26.04・26.10 の両方で viewer stderr と窓が観測できなかった（同一バイナリを `posix_spawn`＋同一 file_actionsで起こすC言語 harness では窓が出る）。この harness 異常は 26.04でも再現するので 26.10固有の信号ではない。
- 実GUIとの制約・未確認: 実Kubuntu 26.10（Plasma/KWin）での native Wayland／XWayland 入力、KWin の `zwlr_layer_shell_v1` 広告と `org.kde.KWin` DBus 配置、実Fcitx5プロセス環境（`WAYLAND_DISPLAY` 等有無）、実LE・実store・ATOK設定「同音語用例の表示」 readback（既定はAutomatic）、layer-shell/KWin配置の ON/OFF は未確認。headless sway/weston は KWin の代わりではない。Docker既定seccompの clone3 ENOSYS は実機にはない条件。
- 実機で切り分けるべき項目（エージェント側では取得できず）: (1) `--with-detail-viewer`／`--with-layer-shell`／`--with-kwin-placement` のどれで導入したか、(2) 導入済み `…/atokx3/atok-detail-viewer` の存在と権限（`safeExecutable` と `access(…, X_OK)`）、(3) fcitx5ログの `ATOK detail component=bridge event=launch reason=…`、`component=engine … helper_started/helper_unavailable`、`component=viewer event=startup backend=…`、`reason=layer_unavailable`、`pidfd_spawn_unavailable`、`pidfd_operations_unavailable`、`unsafe` の有無、(4) Qt の native interface revision mismatch 行の有無。
- 修正は行っていない。既存証跡を上書きせず本節を末尾へ追記した（新規ログは `/tmp/opencode/atok-pidfd-2610/logs/`）。コード変更・commitは行っていない。

## 2026-12-04 Kubuntu 26.04/26.10 インストーラーの既定 detail プロファイル

- `tools/package/install-kubuntu-2604.sh` の既定を viewer + LayerShellQt + KWin placement の 3 機能有効に変更した。`--with-detail-viewer` は viewer のみ、`--with-layer-shell` は viewer + layer-shell の下位プロファイルを選び、`--without-*` と `ATOK_WITH_*=0` は対応する段階と依存する上位段階を無効にする。`ATOK_WITH_*=1` は従来どおり対応する `--with-*` と同じプロファイルを選ぶ。`docs/kubuntu-2604-install.md` と `--plan` / `--help` の説明、Docker イメージ必須案内、非対応 compositor の fail-closed 注意を更新した。
- 回帰テストを `tests/test_kubuntu_2604_install_hardening.py` に追加し、既定・下位プロファイル・明示 opt-out・環境変数 override・不正値拒否・compositor 注意表示を確認した。Docker `atok-x3-test:2610`（network none、read-only rootfs、cap-drop、UID/GID一致、リポジトリ読み取り専用、fresh tmpfs）で `tests.test_kubuntu_2604_install_hardening` と `tests.test_kubuntu_2604_install` の **33/33 成功**（2.24秒）。`tools/docker/check-installer-tests.sh` も成功した。
- 既存の 2026-12-04 の隔離調査にある「非layer（既定の `--with-detail-viewer`）」は変更前の既定を指す。今回の変更後の既定は layer-shell ビルドであり、26.10 ではホスト一致の 26.10 イメージを使う必要がある。
- 実GUI・実LE、実インストーラー `--apply` によるホスト変更は未確認。ホスト設定は変更せず、commit も行っていない。

## 2026-12-11 ASCII 印字記号の LE 配送修正と回帰試験

- 調査は `/tmp/opencode/symbol-survey-report.md`（素通し20記号の実 LE 受理確認、基底キー方式の推奨）に基づく。`src/fcitx5/keymap.cpp` の `mapKey()` に `! " # $ % & ' ( ) * + < = > ? _ { | } ~` の基底キー code と keyChar を追加し、`%` は 53、`?` は 47 を用いた。実 LE が FORWARD する ASCII code 37/63 は使わない。
- `FcitxKey_yen` は `(92,0xA5)` から `(92,0x5C)` へ変更した。0xA5 は実 LE で中黒になり、円記号にならない。既存の `Shift` 単独処理、Ctrl/Alt/Meta の修飾ビット変換、Super/Hyper の素通し、FORWARD 時の生キー返却と押下・解放の対は変更していない。
- 回帰試験は `tests/fcitx5/test_client.cpp` に追加した。全20記号の Shift tuple、apostrophe と equal の修飾なし・あり、yen、Super/Hyper の素通し、Ctrl+Shift/Alt の修飾ビットを確認する。カスタムかな配列が基底記号を呼ぶ経路として、`dollar`・`quotedbl`・`asciitilde` を独自 symbols 断片に置いた `KanaLayout::map()` 試験も追加した。親が追加済みの `Shift+dollar == {52,'$',1}` は保持している。
- Docker `atok-x3-fcitx5:resolute`（network none、cap-drop、リポジトリ読み取り専用 mount、UID/GID 一致、`/tmp` tmpfs）で確認した。対象 `fcitx_ipc` は **1/1 成功**（22.10秒）。Debug 全体 CTest は **394/394 成功**（660.27秒）。
- 本試験はコンテナ内の単体・統合試験であり、実 LE での入力表示、実 GUI、native Wayland/XWayland の入力経路は未確認である。既存の試験証跡は上書きせず本節を末尾へ追記した。

## 2026-12-11 基本ページ設定GUIの隔離Xvfb確認（初期値復元・保持保存）

- 目的は、ATOKプロパティの基本ページにある入力方式と句読点・記号・括弧のラジオ設定を、隔離した純正GUIと実Fcitx5/実LEで操作し、保存後のGUI再表示まで確認すること。シナリオは2件で、(A) ラジオを変更してから「初期値に戻す」を押してOKする `press_default_then_ok`、(B) 変更を保持したままOKする `retain_modification_then_ok`。いずれも既存の隔離runnerを再利用し、製品コードの変更は行っていない。
- 実行条件はDockerイメージ `atok-installed-gtk2:resolute`、`--network=none`、read-only rootfs、`--cap-drop=ALL`、`--security-opt=no-new-privileges`、`--user=1000:1000`、`--pids-limit=128`、`--memory=1g`、`/tmp` と `/run` のtmpfs。コンテナ内でXvfb `:99`（1280x900x24、`-nolisten tcp`）とopenboxを起動し、`dbus-run-session` 内で実Fcitx5を動かした。製品資産はinstall-rootから読み取り専用mountし、storeはfreshなprivate領域 `/home/probe/.local/share/atokx3/le-store` を使用した。ホストのDISPLAY・ホーム・リポジトリは使っていない。GUIはインストール済みlauncherのFcitxアクション `openPropertyAux` で起動し、`action_exists=true` と `activate_complete=true` を確認した。
- (A) の結果は、初期状態のローマ字入力、句点「。」、読点「、」、記号「・」、括弧「「 」」に対し、句点「.」、読点「,」、記号「/」、括弧「[ ]」へ変更したのち「初期値に戻す」で初期状態へ戻り（`default_restores_initial_radios=true`、`default_restores_initial_combos=true`）、OK後のGUI再開でラジオ10件は初期状態と一致した（`default_reopen_radios_match=true`）。基本ページにチェックはなく、チェックとコンボはいずれも空配列で、`default_reopen_checks_match=true`と`default_reopen_combos_match=true`は空同士の比較である。表示ラベルと対象Get/Saveの値は再開後も一致した（`page1_save_matches_reopen_get=true`、句読点モードは既定の`1111`）。
- (B) の結果は、変更した句点「.」、読点「,」、記号「/」、括弧「[ ]」がOK後のGUI再開でも保持され、ラジオ10件は一致した。チェックとコンボは空配列で、それぞれ空同士の比較である。表示ラベルと基本ページのGet/Saveは一致し、句読点モードは非既定の`0000`で保存ペイロードと再開後Getが一致した（`page1_save_matches_reopen_get=true`）。これは既定値`1111`以外の値も保存・再表示できることの確認であり、変換結果の確認ではない。
- 両シナリオでGUIのroleは`native_propertyaux`、窓は「ATOK プロパティ」720x534、map状態は`IsViewable`。プロトコル上はOK後にGet 24件・Save 17件・Finish(key) 1件・Finish(main) 1件、再開後にGet 42件・Save 17件・Finish(key) 1件・Finish(main) 1件の要求と応答を確認した。再開は同一workerの接続記録上でsession 1→2→3として現れ、workerの再起動を示す記録はない。ただしworkerプロセスの同一性をpidで照合したわけではなく、worker再起動を跨ぐ再開は未確認である。
- 入力モードはGUIのGetで開始前・OK後・再開後とも`Ｒ漢`、engine側readbackも`Ｒ漢`だった。一方、GUI操作後の通常キー入力は実行しておらず（`normal_input_after_gui=false`、`first_commit_text=null`）、変換・確定・入力継続は未検証である。この確認は実Wayland・KWin・XWayland上の入力経路を示すものではない。
- GUI終了時の後処理として、GTK設定observerに `Gdk-WARNING: GdkWindow ... unexpectedly destroyed` と `GLib-GObject-CRITICAL` / `Gtk-CRITICAL` が複数出た。また最終GUIの`gui_exit_status`は245、`gui_process_exited=false`、`fcitx_alive_after_gui_close=false`、workerの`worker_exit_status=0`だった。これらは後処理・観測タイミングの記録であり、機能の成功または失敗の根拠として過大評価しない。uninstallは完了し、private storeと無関係ファイルは保持された（`uninstall_completed=true`、`private_store_preserved_on_uninstall=true`、`unrelated_files_preserved=true`）。
- 証跡はrepo外の `/tmp/opencode/defpage/run-full-4/` と `/tmp/opencode/defpage/run-mod-1/` に保存した。主なファイルは各`summary.json`、`docker-run.json`、`gui-readback.log`、`fcitx.log`、`worker-frames.json`、`window-tree.txt`、`default-before.png`、`default-modified.png`、`default-after-ok.png`、`default-after-reopen.png`、`gui-window.png`、`private/settings-widgets.json.*`、`private/worker-argv.json`、`private/worker-exit-status`。run-full-4のみ`default-after-press.png`、run-mod-1のみ`state-before-ok.png`を含む。既存証跡は変更せず本節を末尾へ追記した。

## 2026-12-11 入力補助ページ「固定入力確定優先」のcodec-3 readback追加

- ブランチ `fix/property-default-readback`、基点 `0d9d13a`。親作成のRED `tests/unit/test_bitmask_profile.py::test_fixed_input_bitmask_readback` は保持した。対象key `固定入力確定優先` をcodec-3幅5の既存profile overlayへ最小追加した。変更は `src/ipc/dicset_profile.c` の検証済みビットマスク表へ1件追加、`src/worker/main.c` の `bitmask_key_name` へ同keyを追加し、同時Getの出力上限 `BITMASK_KEY_LIMIT` を9から10へ増やしただけである。既存の句読点・スペース・候補追加のキー、欠損時のLE値維持、不正幅の拒否、重複key・別section・通常role・応答adapterの拒否条件は変更していない。
- `tests/unit/test_bitmask_bulk_worker.c` はGUIと同じ106 keyのまま維持し、内訳を「10対象＋96の無関係key」へ更新した。10対象が1回のGetで共存し、保存値（`固定入力確定優先=00000` を含む）へそれぞれ置換され、OFFビットも保持されることを確認する試験にした。106件という件数は変えていない。
- Docker `atok-x3-fcitx5-m32:resolute`（`--network=none`、UID/GID 1000、リポジトリは作業用にbind mount）で、`python3 tests/unit/test_bitmask_profile.py` は **9/9成功**。新規の幅5正当値4件と不正値4件（空、4桁、6桁、非2進）を含む。
- 同Dockerで `tests/unit/test_bitmask_bulk_worker.c` を通常ビルドおよびASan/UBSanビルドで実行し、いずれも **PASS**。106 keyの一括Getで10対象が置換され、欠損・不正幅・重複・別section・通常role・書込み不能adapterの既存拒否も維持された。ログはこのセッションのシェル出力に留め、リポジトリ外へは新規保存していない。
- 既存の隔離Xvfb証跡 `/tmp/opencode/defpage/run-page2-default` では、GUIのSaveが `固定入力確定優先=00000` を送ったのに対し、再開後のGetが `11111` を返し、`fixed_input_enabled=false` だった。今回の追加はこのreadback不一致を対象にしている。同runでは `シフトスペースキー全角入力` が `00101`→`11111`、`推測変換候補の表示頻度` が `0`→`65535` の不一致も実測されている。
- `/tmp/opencode/defpage/run-page2-fixed` は `固定入力確定優先` のSave/再開Getとも `11111` で、`fixed_input_enabled=true`。ただしこのrunでも `シフトスペースキー全角入力` の `00101`→`11111` と `推測変換候補の表示頻度` の `0`→`65535` は残った。両runとも既存の隔離Xvfb・実Fcitx5・実LE・製品読み取り専用・fresh private storeの証跡であり、今回の変更後にGUIを再実行したものではない。
- 今回の対象外で未解決の他項目は、`文語モードでのかな制限`、`校正支援環境依存文字`（および詳細・ユーザー単語適用）、`句読点変換`、`次候補表示までの変換回数`、`学習記号指定文字`、`省入力データ` である。これらは今回の1key追加では直しておらず、実GUIでの再確認もしていない。
- 既存のREDテストと他の作業ツリー変更は保持した。
- 修正後worker（SHA-256 `4aa1adc4a75481217f2f1eb484eab90aa678fdaf4cd6169bc2dcae5150425c69`）を使い、隔離Xvfb・実Fcitx5・実LE・製品読み取り専用・fresh private storeで `固定入力確定優先` を再試験した。変更後のGUI再実行証跡は `/tmp/opencode/defpage/run-page2-default-new2`、`/tmp/opencode/defpage/run-page2-fixed-new3`、`/tmp/opencode/defpage/run-page2-rounds-new`、`/tmp/opencode/defpage/run-page2-restart-unique` に保存した。
- `/tmp/opencode/defpage/run-page2-default-new2` は初期値OFF（`固定入力では確定文字で入力する(_X)` が未チェック）からOKし、Save・再開後Get・保存ファイル `users/probe/atokx3.aen` のいずれも `固定入力確定優先=00000` で一致した。再開後はチェック6件とラジオ3件がすべて初期表示と一致した。同runの入力は、OFFのためReturn前の確定が空、Return後に `シ` が確定した（`entry_text_before_return={"text":""}`、`entry_text_after_return={"text":"シ"}`）。
- `/tmp/opencode/defpage/run-page2-fixed-new3` は同項目をONにしてOKし、Save・再開後Get・storeとも `固定入力確定優先=11111` で一致した。再開後は変更した固定入力チェックのみONへ変わり、他のチェックとラジオは初期表示と一致した。ONではReturn前に `シ` が確定し、Return後も同じ `シ` だった（`fixed_input_enabled=true`）。
- `/tmp/opencode/defpage/run-page2-rounds-new` はOFF保存後の無操作OKでも `固定入力確定優先=00000` を維持し、round1・round2のSave/Get/storeが一致した。ただしこのrunのworker再起動試行はproxy側の `container exited 1` で成立しなかったため、世代更新の根拠から除外する。
- `/tmp/opencode/defpage/run-page2-restart-unique` はunique socket（`worker-real-322.sock`）でworker世代更新を確認した。旧worker PID 114を終了後、新PID 325への置換（`restart_confirmed=true`）とPropertyAux再表示を確認し、更新後Getは `固定入力確定優先=00000`、画面の固定入力チェックはOFFだった。再起動前の `restart_fixed_before=false` と再起動後のOFFが一致している。
- 他ページの破壊は継続している。今回の各runでも `シフトスペースキー全角入力` はSave `00101` に対してGet `11111`、`推測変換候補の表示頻度` はSave `0` に対してGet `65535`、`コメント境界マーク` はSave `《》` に対してGet空だった。これらは今回の入力補助key追加の対象外で、未解決のままである。
- GUI終了コード（`gui_exit_status=1` 等）や後処理のGTK警告は成功・失敗の根拠にせず、上記のSave/Get/store・画面ウィジェット・worker世代・入力確定の実測だけを判定に用いた。無効なrunやproxy再起動に失敗したrunは上記のように除外し、unique socketで世代更新を確認したrunを根拠とした。

## 2026-12-11 変換補助ページ設定GUIの隔離Xvfb確認（既定値OK・再開一致）

- 目的は、ATOKプロパティ「入力・変換」配下の変換補助ページ（見出し「変換に関する補助的な設定を行います」、notebook index 5/20）を、隔離した純正GUI・実Fcitx5・実LEで開き、初期表示のチェック3件とラジオ7件を「初期値に戻す」→OK→GUI再開の順で確認すること。基点 `e60cb58` のビルド（addon・worker・bridge）を使用し、製品コードは変更していない。
- 実行条件はDockerイメージ `atok-installed-gtk2:resolute`、`--network=none`、read-only rootfs、`--cap-drop=ALL`、`--security-opt=no-new-privileges`、`--user=1000:1000`、`--pids-limit=128`、`--memory=1g`、`/tmp` と `/run` のtmpfs。コンテナ内でXvfb `:99`（1280x900x24、`-nolisten tcp`）とopenboxを起動し、`dbus-run-session` 内で実Fcitx5を動かした。製品資産はinstall-rootから読み取り専用mountし、storeはfreshなprivate領域 `/home/probe/.local/share/atokx3/le-store` を使用した。ホストのDISPLAY・ホーム・リポジトリは使っていない。GUIはインストール済みlauncherのFcitxアクション `openPropertyAux` で起動し、`action_exists=true`、`activate_complete=true`、窓「ATOK プロパティ」720x534、map状態 `IsViewable` を確認した。
- ページ識別は、左ツリーが受動observerにGtkTreeViewとして現れず選択行の文字列がnullだったため、見出しラベル、notebook index 5/20、スクリーンショットで行った。
- 初期表示はチェック3件（単語コメントを表示する=ON、助詞からの細切れ入力を優先的に変換する=OFF、郵便番号辞書変換で、郵便番号付き住所を表示する=ON）とラジオ7件（本則=ON、省く・送る・すべて=OFF、しない・する=OFF、自動=ON）。この時点で既に既定値だったため、「初期値に戻す」を押しても変化したウィジェットはなかった（`page3_default_changed_controls=[]`）。したがってボタンによる復元効果そのものは未確認である。
- OK後のGUI再開で、チェック3件とラジオ7件は初期表示と一致し（`default_reopen_checks_match=true`、`default_reopen_identity_match=true`、`default_reopen_combos_match=true` は空同士の比較）、ページ見出しとnotebook indexも同一だった。ページ固有の5キー（`単語コメント`、`助詞立ち直り優先`、`郵便番号付き候補表示`、`送り仮名モード`、`ローマ字立ち直り`）は、Save・再開後Get・OK後store・再開後storeの4系統で全て一致した（`page3_all_match=true`、`page3_save_matches_store=true`）。各値は する/しない/する/本則/自動。
- 一方、Saveと再開後Getの全体比較は一致しなかった（`page3_save_matches_get=false`）。変換補助ページ外の既知の差として、`シフトスペースキー全角入力` はSave `00101` に対しGet `11111`、`推測変換候補の表示頻度` はSave `0` に対しGet `65535`、`コメント境界マーク` はSave `《》` に対しGet空のまま残る。これらは今回の5キーとは別で、修正していない。
- OKにより変換補助ページ外のstore値も変化・追加され、他ページ値の破壊が継続している（fresh store上での実測）。値変化は `校正支援環境依存文字詳細` 101→111、`学習記号指定文字` 非空→空、`句読点変換文字種` 1011→1111、`次候補表示までの変換回数` 2→65535、`文語モードでのかな制限` 000→111 の5件。加えて `同音語用例の表示`、`解説表示`、`ATOKメニュー表示` など11件のキーがstoreへ追加され、削除は0件だった。ページ固有5キー以外のこれらは記録のみで修復していない。
- workerは同一接続上でsession 1→2→3として現れ（Saveはsession 2、再開後Getはsession 3）、証跡内にworker再起動の記録はない。ただしPID照合によるプロセス同一性の確認はしておらず、worker再起動を跨ぐ再開は未確認である（`worker_exit_status=0`）。
- GUI操作後の通常キー入力は実行しておらず（`normal_input_after_gui=false`）、変換・確定は未検証。実Wayland・KWin・XWayland上の入力経路も未確認であり、本結果はXvfb上の純正GUIと実LEの設定保存・再表示に限る。
- GUI終了時にはGTK設定observerへ `Gdk-WARNING: GdkWindow ... unexpectedly destroyed` とXの `BadDrawable` エラーが出ており、`gui_exit_status` はnull、`gui_process_exited=false`、`fcitx_alive_after_gui_close=false` だった。これらは後処理・観測タイミングの記録であり、成功・失敗の根拠にしない。uninstallは完了し、private storeと無関係ファイルは保持された（`uninstall_completed=true`、`private_store_preserved_on_uninstall=true`、`unrelated_files_preserved=true`）。
- 無効な予備runは成功根拠から除外した。`run-page3-default-e60cb58-2` はメニューactionが設定GUIを起動できず、`-3` は変換補助ページへ遷移できず（別ページの見出しを観測）、`run-page3-smoke-e60cb58` は診断用の途中停止、`run-page3-smoke2-e60cb58` はbootstrap段階で未開始だった。いずれも判定に用いていない。
- 証跡はrepo外の `/tmp/opencode/defpage/run-page3-default-e60cb58-4/` に保存した。主なファイルは `summary.json`、`page3-analysis.json`、`page3-widgets-initial.json`、`page3-widgets-reopen.json`、`page3-initial.png`、`page3-after-default.png`、`page3-after-ok.png`、`page3-after-reopen.png`、`window-tree.txt`、`worker-frames.json`、`fcitx.log`、`gui-page3-reopen.log`、`private/store-before/`、`private/store-after-ok/`、`private/store-after-reopen/`、`private/settings-widgets.json.*`、`private/worker-argv.json`、`private/worker-exit-status`。既存証跡は変更せず本節を末尾へ追記し、commitは行っていない。

## 2026-12-11 表示ページ設定GUIの隔離Xvfb確認（初期値復元・非既定値保持）

- 目的は、ATOKプロパティ「入力・変換」配下の表示ページを、隔離した純正GUI・実Fcitx5・実LEで開き、(A) チェックOFFとラジオ変更のあと「初期値に戻す」で初期状態へ復元してOKし、再表示が一致するか、(B) 変更を保持したままOKし、再表示でも保持されるかを確認すること。基点 `0577c4f` のビルド（addon・worker・bridge、`/tmp/opencode/defpage/rebuild-0577c4f-20261211`）を使用し、製品コードは変更していない。
- 実行条件はDockerイメージ `atok-installed-gtk2:resolute`、`--network=none`、read-only rootfs、`--cap-drop=ALL`、`--no-new-privileges`、`--user=1000:1000`、pids/memory制限。コンテナ内でXvfb `:99`（1280x900x24、`-nolisten tcp`）とopenboxを起動し、`dbus-run-session` 内で実Fcitx5を動かした。製品資産はinstall-rootから読み取り専用mountし、storeはfreshなprivate領域 `/home/probe/.local/share/atokx3/le-store` を使用した。ホストのDISPLAY・ホーム・リポジトリは使っていない（`network_none=true`、`product_readonly=true`、`fresh_private_store=true`、`host_display_used=false`、`host_home_used=false`、`runtime_source_repo_visible=false`）。GUIはインストール済みFcitxアクション `openPropertyAux` 経由で起動し、`menu_action_registered=true`、`menu_action_triggered=true`、窓「ATOK プロパティ」720x534、map状態 `IsViewable`、worker role `native_propertyaux` を確認した。観測フラグ `installed_launcher_used` はfalseのままなので、このフラグは根拠にしていない。
- ページ識別は、見出し「表示の設定を行います」、notebook index 7/20、スクリーンショットで左ツリーの「表示」行が選択されていることにより行った。受動observerはGtkTreeViewの選択文字列を取得できず `tree_selected=null` だった。ページ上の対象はチェック1件（`解説ウィンドウを表示する(_W)`、初期ON）とラジオ1グループ3件（`しない(_T)`／`する(_V)`／`する（自動）(_A)`、初期は「する（自動）」）のみ。
- (A) `run-page4-default-0577c4f` では、初期状態からチェックをOFF、ラジオを「する」へ変更したのち「初期値に戻す」を押した。直後にチェックON、ラジオ「する（自動）」ONへ戻り、初期表示と完全一致した（`restored_to_initial=true`、`was_nondefault_before=true`）。そのままOKしてGUIを閉じ、再表示すると初期化直後と完全一致し、見出し・notebook indexも同一だった（`reopen_matches_after_default=true`、`reopen_identity_matches=true`、`reopen_changed_controls=[]`）。したがって「初期値に戻す」がこのページの2コントロールを初期値へ戻し、その状態がSave→再表示で保持されることを確認した。このシナリオのページ固有3キーは `解説表示=する`、`同音語用例の表示=する`、`同音語用例の遅延表示=する` だった。
- (B) 非既定値の保持は2状態を確認した。`run-page4-retain-0577c4f` はチェックOFF、ラジオ「する」のままOKし、再表示でも同じ状態が保持された（`default_reopen_checks_match=true`、`default_reopen_identity_match=true`、`default_reopen_changed_controls=[]`）。ページ固有3キーは `解説表示=しない`、`同音語用例の表示=する`、`同音語用例の遅延表示=しない`。`run-page4-sinai-0577c4f` はラジオ「しない」のままOKし、再表示でも「しない」が保持された。ページ固有3キーは `解説表示=しない`、`同音語用例の表示=しない`、`同音語用例の遅延表示=する`（遅延キーは前回値/初期値を維持）だった。3択の観測対応は、`する（自動）`→`(同音語用例の表示=する, 同音語用例の遅延表示=する)`、`する`→`(する, しない)`、`しない`→`(しない, する)`。チェック `解説ウィンドウを表示する` は `解説表示`（ON=する、OFF=しない）に対応する。
- 2つの非既定状態を含め、ページ固有3キーはSave・再開後Get・OK後store・再開後storeの4系統で一致した（`page4_save_matches_store=true`）。ただしページ外の既知2キーは全シナリオでSaveと再開後Getが一致しない。`コメント境界マーク` はSave `《》` に対しGet空、`推測変換候補の表示頻度` はSave `0` に対しGet `65535` であり、今回の表示ページ固有キーとは別で未修正のままである。
- 一方、fresh store上で(A)のOKが未修正の他ページ設定を変化・追加した。storeは113キーから124キーへ増え、削除0件に対し値変更6件・追加11キーだった。値変更6件はいずれも他ページのキーで、`シフトスペースキー全角入力` 00101→11111、`句読点変換文字種` 1011→1111、`学習記号指定文字` 非空→空、`文語モードでのかな制限` 000→111、`校正支援環境依存文字詳細` 101→111、`次候補表示までの変換回数` 2→65535。追加11キーのうち3キーはこのページ固有の `同音語用例の表示`、`同音語用例の遅延表示`、`解説表示` で、残る8キー `ATOKメニュー表示`、`スペースキー／シフトスペースキー全角入力トグル`、`修復候補の使用`、`半角全角候補の自動追加`、`推測変換詳細モード`、`校正支援謙譲語と尊敬語の混同`、`確定アンドゥバックスペース送信`、`確定文節の訂正` が他ページ由来の追加である。これはGUIのOKが他ページ値を含むSaveを送ることによる実測であり、表示ページ固有の不具合として扱わず、修復もしていない。
- workerは同一接続上でSaveがsession 2、再開後Getがsession 3として現れ、証跡内にworker再起動の記録はない。ただしPID照合によるプロセス同一性の確認はしておらず、worker再起動を跨ぐ再開は未確認である（`worker_exit_status=0`）。
- GUI操作後の通常キー入力は実行しておらず（`normal_input_after_gui=false`、`first_commit_text=null`）、変換・確定・入力継続は未検証である。実Wayland・KWin・XWayland上の入力経路も未確認であり、本結果はXvfb上の純正GUIと実LEの設定保存・再表示に限る。
- GUI終了時は `gui_exit_status=null`、`gui_process_exited=false`、`fcitx_alive_after_gui_close=false` で、GTK設定observerに後処理由来の警告が出た。これらは観測タイミングと後処理の記録であり、機能の成功・失敗の根拠にしない。uninstallは完了し、private storeと無関係ファイルは保持された（`uninstall_completed=true`、`private_store_preserved_on_uninstall=true`、`unrelated_files_preserved=true`）。
- 予備run `run-page4-smoke-0577c4f` はページ識別用の途中停止で、成功根拠に使っていない。証跡はrepo外の `/tmp/opencode/defpage/run-page4-default-0577c4f/`、`/tmp/opencode/defpage/run-page4-retain-0577c4f/`、`/tmp/opencode/defpage/run-page4-sinai-0577c4f/`、初期Save/Get確認の `/tmp/opencode/defpage/run-page4-initial-0577c4f/` に保存した。主なファイルは各`summary.json`、`docker-run.json`、`page4-analysis.json`（defaultのみ）、`page4-widgets-initial.json`、`page4-widgets-reopen.json`、`page4-initial.png`、`page4-after-default.png`、`page4-after-modification.png`、`page4-after-ok.png`、`page4-after-reopen.png`、`window-tree.txt`、`worker-frames.json`、`fcitx.log`、`gui-page4-reopen.log`、`private/store-before/`、`private/store-after-ok/`、`private/store-after-reopen/`、`private/settings-widgets.json.*`、`private/worker-argv.json`、`private/worker-exit-status`。既存文書は変更せず本節を末尾へ追記し、commitは行っていない。

## 2026-12-11 入力支援ページのcodec-3 readback追加（自動修復ローマ字・自動修復カナ・長音・句読点の自動置換）

- ブランチ `fix/property-default-readback`、基点 `656f9cb`。ATOKプロパティ「入力・変換」配下の入力支援ページ（見出し「入力支援機能の設定を行います」、notebook index 8/20）で、非既定値をSaveした後に再表示Getが全ビットONを返す3キーを、既存の安全profile overlayへ追加した。対象は `自動修復ローマ字`（codec-3幅3）、`自動修復カナ`（幅4）、`長音・句読点の自動置換`（幅4）。
- 変更は最小限である。`src/ipc/dicset_profile.c` の検証済みビットマスク表へ3件を追加し、`src/worker/main.c` の `bitmask_key_name` へ同3キーを追加し、同時Getの出力上限 `BITMASK_KEY_LIMIT` を10から13へ増やした。既存10キーの値幅、欠損時にLE値を維持する扱い、不正幅の拒否、重複key・別section・通常role・応答adapterの拒否条件は変更していない。Save経路、store形式、他キーの処理も変更していない。
- 親作成のRED `tests/unit/test_bitmask_profile.py::test_input_assistance_bitmask_readback` は保持した。修正前のDocker実行では15件失敗（親実測）。HEADの `dicset_profile.c` をrepo外の隔離コピーへ置いて再確認した場合も `Ran 10 tests ... FAILED (failures=15)` で、3キー×5候補の全subtestが未知keyとして `unchanged` を返して失敗した。
- `tests/unit/test_bitmask_bulk_worker.c` はGUIと同じ106 keyのまま維持し、内訳を「13対象＋93の無関係key」へ更新した。13対象が1回のGetで共存し、各保存値（`自動修復ローマ字=000`、`自動修復カナ=0111`、`長音・句読点の自動置換=1010` を含む）へ置換され、OFFビットも保持されることを確認する。欠損keyのLE値維持、不正幅での失敗、重複key、別section、通常role、書込み不能adapterの既存拒否も維持した。106件という件数は変えていない。
- Docker `atok-x3-fcitx5-m32:resolute`（`--network=none`、`--user=1000:1000`、read-only rootfs、`--cap-drop=ALL`、`no-new-privileges`、repoとIIIMF sourceは読み取り専用mount、`/tmp`はtmpfs）で次を実行した。`python3 tests/unit/test_bitmask_profile.py` は **10/10成功**。`tests/unit/test_bitmask_bulk_worker.c` は通常ビルドとASan/UBSanビルドの双方で **PASS**。既存の `tests/unit/test_bitmask_worker.c` も **PASS**。`tests/unit/test_dicset_profile.c` も **成功**（exit 0）。ログは `/tmp/opencode/fop-bitmask13-20261211.log` と `/tmp/opencode/fop-bitmask13-legacy-20261211.log` の対象試験部分、RED再確認は `/tmp/opencode/red-bitmask13/red.log`。
- readonly FOP全体は今回の成功根拠にしていない。試行では対象のbitmask試験群がPASSした後、既存の `test_candidate_key_readback_worker` がlegacy storeの環境前提で停止した（1回目は `/var/lib/iiim/le/atokx3` 不在、2回目はlegacy経路の候補キー応答assert）。この停止は今回の3キー追加より前からある環境・試験前提によるもので、全FOPの成功としては扱わない。
- 実GUIの実測は、基点 `0577c4f` のビルドを使った既存の隔離Xvfb runで、今回の修正前の症状を確認したものである。`/tmp/opencode/defpage/run-page8-default-20261211-4` は画面上で値を変更した後に「初期値に戻す」でOKしたrunで、`自動修復ローマ字=111`、`自動修復カナ=1111`、`長音・句読点の自動置換=1111` がSave・再開後Get・storeで一致し、再開後のツリー行も全ONだった。
- `/tmp/opencode/defpage/run-page8-retain-20261211-1` は非既定値を保持したrunで、Saveは `自動修復ローマ字=000`、`自動修復カナ=0111`、`長音・句読点の自動置換=1010`、storeも同じ非既定値だったが、再開後Getは `111`／`1111`／`1111` へ戻った（`page4_save_matches_get=false`、`page4_save_matches_store=true`）。再開後の画面ツリー行も、変更した4行を含めて全ONだった。これが今回のoverlay追加で修正対象としたreadback不一致である。`入力支援` 自体の `する`／`しない` はSave・Get・storeで一致していた。
- 対照runも確認した。`/tmp/opencode/defpage/run-page8-retain-enable-off-20261211-1` は `入力支援` のみを `しない` にして保持したrunで、`入力支援` はSave・Get・storeとも `しない`、3キーはSave・Get・storeとも全ON（`111`／`1111`／`1111`）で `page4_save_matches_get=true`。`/tmp/opencode/defpage/run-page8-default-enable-off-20261211-1` も3キーは全ONで一致した。今回の追加は非既定値のreadbackだけを変え、全ONの既定状態や `入力支援` のscalar値には影響しない範囲である。
- 他ページの破壊は未解決のままである。上記runでも `シフトスペースキー全角入力` はSave `00101` に対してGet `11111`、`推測変換候補の表示頻度` はSave `0` に対してGet `65535`、`コメント境界マーク` はSave `《》` に対してGet空だった。fresh store上では `句読点変換文字種` 1011→1111、`学習記号指定文字` 非空→空、`文語モードでのかな制限` 000→111、`校正支援環境依存文字詳細` 101→111、`次候補表示までの変換回数` 2→65535 の値変化と、他ページ由来11キーの追加が実測されている。これらは今回の3キー追加の対象外で、修復していない。
- 実GUI runの実行条件は、Dockerイメージ `atok-installed-gtk2:resolute`、`--network=none`、read-only rootfs、`--cap-drop=ALL`、`--no-new-privileges`、`--user=1000:1000`、pids/memory制限、Xvfb `:99` とopenbox、`dbus-run-session` 内の実Fcitx5、製品資産はinstall-rootから読み取り専用mount、fresh private storeである。ホストのDISPLAY・ホーム・リポジトリは使っていない。GUIはインストール済みFcitxアクション `openPropertyAux` 経由で起動した。workerは同一接続上でSaveがsession 2、再開後Getがsession 3として現れ、証跡内に再起動記録はないが、PID照合による同一性確認はしていない（`worker_exit_status=0`）。
- 制約として、これらはXvfb上の純正GUI・実Fcitx5・実LE・fresh private storeの設定Save/Getに限る。GUI操作後の通常キー入力は実行しておらず（`normal_input_after_gui=false`）、変換・確定・入力継続は未検証である。native Wayland・KWin・XWayland上の入力経路も未確認である。GUI終了コードや後処理のGTK警告は成功・失敗の根拠にしていない。今回のコード変更後に実GUIを再実行した確認は別途必要であり、本節のpage8 runは修正前ビルドの症状実測である。
- 証跡はrepo外の `/tmp/opencode/defpage/run-page8-default-20261211-4/`、`/tmp/opencode/defpage/run-page8-retain-20261211-1/`、`/tmp/opencode/defpage/run-page8-default-enable-off-20261211-1/`、`/tmp/opencode/defpage/run-page8-retain-enable-off-20261211-1/` に保存した。主なファイルは各`summary.json`、`page4-widgets-initial.json`、`page4-widgets-reopen.json`、`page4-*.png`、`window-tree.txt`、`worker-frames.json`、`fcitx.log`、`private/store-before/`、`private/store-after-ok/`、`private/store-after-reopen/`、`private/settings-widgets.json.*`、`private/worker-argv.json`、`private/worker-exit-status`。既存証跡は上書きせず本節を末尾へ追記し、commitは行っていない。

### 2026-12-11 修正後workerの隔離実GUI再検証（入力支援3キー）

- 上記のpage8各runは修正前ビルドの症状実測であり、この小節は未コミット修正を含む現worktreeからworkerを新規ビルドして行った修正後の再検証である。両者を混同しない。HEADは`656f9cb397c68badbc3538a427418bf478bcbf5c`、未コミット差分のsha256は`1c8b4c4bc07c4d61a49021a041aa97cca93e920f47d388747e74f2fbbdc60217`、変更元のsha256は`src/worker/main.c`が`115207f053a8dfc1cdbdde074a8c2dbeb42cbbce970489bd824ded2c83ef1adb`、`src/ipc/dicset_profile.c`が`4544fba689f8f129e872b82fb9daf8ede12e2208bdddfa9c028f06a4a62ed7e7`である。
- workerはDocker `atok-x3-fcitx5-m32:resolute`で`IIIMF_SOURCE_DIR=/external/source/trunk ATOK_WORKER_BUILD_DIR=/out/artifacts/worker sh tools/build_worker.sh`によりビルドし、`--network=none`、`--user=1000:1000`、read-only rootfs、`--cap-drop=ALL`、`no-new-privileges`の条件で生成した。生成物`/tmp/opencode/defpage/rebuild-656f9cb-fix3key-20261211/artifacts/worker/atok-worker`のSHA-256は`5e6692e59b6939fa9bd1b1fc3737b86ff7d367e2856f9fbb7e82c2bdd9936e58`、size 626576。4回のrunすべてでstageされた`usr/lib/x86_64-linux-gnu/atokx3/atok-worker`のSHA-256が同値だった（stage削除前に計測）。3キーの文字列がworkerバイナリに各2回存在することも確認した。addon `atokx3.so`（`56483d32e2425a1edb6d02d8e482bbd41c19a7f8cb32527ee2ca569e7545746e`）とpropertyaux launcher（`b414474f2d5bcd44404c67b4c258acf4a0c681b5eac063f5f141fd134ead357f`）は検証済み`0577c4f`ビルドを再利用した。今回の修正はworkerのoverlayで、`dicset_profile_bitmask_value`の参照元は`src/worker/main.c`であるため、addon側の経路には影響しない。
- 4runともDocker `atok-installed-gtk2:resolute`、`--network=none`、read-only rootfs、`--cap-drop=ALL`、`no-new-privileges`、UID/GID 1000、製品資産は隔離install-rootから読み取り専用mount、fresh private store、Xvfb `:99`とopenbox、`dbus-run-session`内の実Fcitx5で実行した。ホストのDISPLAY・ホーム・リポジトリは使っておらず、GUIはインストール済みFcitxアクション`openPropertyAux`経由で起動した。
- 既定・初期値復元run `/tmp/opencode/defpage/run-page8-fix3key-default-20261211-1` では、初期状態のチェック5件すべてON、一覧7行すべてONを確認した。2チェックと4行を変更した後に「初期値に戻す」を押すと、全5チェックと全7行が初期状態へ一致した（`page4_default_restored_initial=true`）。Save・再表示Get・storeはいずれも`入力支援=する`、`自動修復ローマ字=111`、`自動修復カナ=1111`、`長音・句読点の自動置換=1111`で、再表示GUIのチェック5件・一覧7行も初期状態と一致した。
- 非既定値保持run `/tmp/opencode/defpage/run-page8-fix3key-retain-20261211-1` では、`「ー」→「－」`と`「、」→「，」`をOFF、一覧0〜3行目をOFFにして`自動修復ローマ字=000`、`自動修復カナ=0111`、`長音・句読点の自動置換=1010`とした。Save値・再表示Get値・fresh private store値はすべて一致し（`page4_save_matches_get=true`、`page4_save_matches_store=true`、`store_reopen_mismatches=[]`）、再表示GUIのチェックは`ー`と`、`のみOFF、他の3件はON、一覧は0〜3行目OFF・4〜6行目ONで変更前と完全一致した（`default_reopen_changed_controls=[]`）。`入力支援=する`もSave/Get/storeで一致した。
- 入力支援OFF保持run `/tmp/opencode/defpage/run-page8-fix3key-retain-enable-off-20261211-1` では、上記の非既定値に加えて`入力支援を有効にする`をOFFにした。`入力支援=しない`、`自動修復ローマ字=000`、`自動修復カナ=0111`、`長音・句読点の自動置換=1010`がSave/Get/storeで一致し、再表示GUIでも入力支援はOFF、3キー相当のチェックと一覧行は保持されていた。
- worker再起動後のreadback run `/tmp/opencode/defpage/run-page8-fix3key-restart-20261211-2` では、Save/Finish後にGUIを閉じ、実workerをTERMで停止した。停止前の実worker PID 108/113が、新しい入力文脈を起こした後に495/497へ変化し、`restart_confirmed=true`。Saveはsession 2、再起動後の再表示Getはsession 4で、`自動修復ローマ字=000`、`自動修復カナ=0111`、`長音・句読点の自動置換=1010`がSave/Get/storeで一致した。再表示GUIのチェックと一覧7行も変更した非既定状態と一致した。`worker_exit_status=0`は複数generationのproxyが同じファイルを更新し得るため再起動の根拠にせず、PID変化を根拠にした。
- 他ページ設定の既知破壊は今回のrunでも再現しており、3キー修正による新しい回帰ではない。Save/Getの不一致は`コメント境界マーク`がSave `《》`→Get空、`推測変換候補の表示頻度`がSave `0`→Get `65535`。fresh storeの初期値からGUI Save後に変化した値は`シフトスペースキー全角入力` 00101→11111、`句読点変換文字種` 1011→1111、`学習記号指定文字` 非空→空、`文語モードでのかな制限` 000→111、`校正支援環境依存文字詳細` 101→111、`次候補表示までの変換回数` 2→65535。fresh storeへ追加された11キーは`ATOKメニュー表示`、`スペースキー／シフトスペースキー全角入力トグル`、`修復候補の使用`、`半角全角候補の自動追加`、`同音語用例の表示`、`同音語用例の遅延表示`、`推測変換詳細モード`、`校正支援謙譲語と尊敬語の混同`、`確定アンドゥバックスペース送信`、`確定文節の訂正`、`解説表示`である。これらは今回の修正対象外で、修復していない。
- 制約として、この再検証はXvfb上の純正GUI・実Fcitx5・実LE・fresh private storeの設定Save/Get/再表示に限る。GUI操作後の通常キー入力、変換・確定・入力継続は実行しておらず（`normal_input_after_gui=false`）、native Wayland・KWin・XWayland上の入力経路も未確認である。GUI終了コードやGTK後処理の警告は成功・失敗の根拠にしていない。実行中に`/tmp`が一時的に満杯になったため、今回のrunが生成したworkrootの`stage`のみをworkerハッシュ計測後に個別削除して領域を回復した。既存の他run証跡・出力ディレクトリは削除していない。
- 証跡はrepo外の `/tmp/opencode/defpage/rebuild-656f9cb-fix3key-20261211/`、`/tmp/opencode/defpage/run-page8-fix3key-default-20261211-1/`、`/tmp/opencode/defpage/run-page8-fix3key-retain-20261211-1/`、`/tmp/opencode/defpage/run-page8-fix3key-retain-enable-off-20261211-1/`、`/tmp/opencode/defpage/run-page8-fix3key-restart-20261211-2/`、集約`/tmp/opencode/defpage/evidence-page8-fix3key-20261211/`に保存した。集約には`RESULT.md`と`result.json`があり、各runの主なファイルは`summary.json`、`page4-widgets-initial.json`、`page4-widgets-reopen.json`、`page4-*.png`、`window-tree.txt`、`worker-frames.json`、`fcitx.log`、`private/store-before/`、`private/store-after-ok/`、`private/store-after-reopen/`、`private/settings-widgets.json.*`、`private/worker-argv.json`である。旧証跡は上書きせず、この小節を追記しただけでcommitは行っていない。

## 2026-12-11 文語ページのcodec-3 readback追加（文語モードでのかな制限）

- ATOKプロパティ「入力・変換」配下の文語ページ（見出し「文語モードの詳細設定を行います」、notebook index 10/20）で、fresh storeの保存値 `000` や非既定値 `010` を再表示Getが全ビットON `111` へ化けさせるキー `文語モードでのかな制限`（codec-3幅3）を、既存の安全profile overlayへ追加した。
- 変更は最小限である。`src/ipc/dicset_profile.c` の検証済みビットマスク表へ `{"文語モードでのかな制限",3}` を追加し、`src/worker/main.c` の `bitmask_key_name` へ同キーを追加し、同時Getの出力上限 `BITMASK_KEY_LIMIT` を13から14へ増やした。既存13キーの値幅、欠損時にLE値を維持する扱い、不正幅・不正文字の拒否、重複key・別section・通常role・書込み不能adapterの拒否条件は変更していない。Save経路、store形式、他キーの処理も変更していない。
- 親作成のRED `tests/unit/test_bitmask_profile.py::test_classical_kana_bitmask_readback` は保持した。修正前のDocker実行では7件失敗（親実測）。修正後は同ファイルが **11/11成功** である。
- `tests/unit/test_bitmask_bulk_worker.c` はGUIと同じ106 keyのまま維持し、内訳を「14対象＋92の無関係key」へ更新した。14対象が1回のGetで共存し、`文語モードでのかな制限=010` を含む各保存値へ置換され、OFFビットも保持されることを確認する。欠損keyのLE値維持、不正幅での失敗、重複key、別section、通常role、書込み不能adapterの既存拒否も維持した。106件という件数は変えていない。
- Docker `atok-x3-fcitx5-m32:resolute`（`--network=none`、`--user=1000:1000`、read-only rootfs、`--cap-drop=ALL`、`no-new-privileges`、repoとIIIMF sourceは読み取り専用mount、`/tmp`はtmpfs）で次を実行した。`python3 tests/unit/test_bitmask_profile.py` は **11/11成功**。`tests/unit/test_bitmask_bulk_worker.c` は通常ビルドとASan/UBSanビルドの双方で **PASS**。既存の `tests/unit/test_bitmask_worker.c` も **PASS**。`tests/unit/test_dicset_profile.c` も **成功**（exit 0）。
- 他ページ設定の既知の破壊は未解決のままである。fresh storeは113キーから124キーへ増え、削除0件、値変更6件（うち本ページ1件）、追加11キーであった。本ページ以外の値変更5件（`シフトスペースキー全角入力`、`句読点変換文字種`、`学習記号指定文字`、`校正支援環境依存文字詳細`、`次候補表示までの変換回数`）と追加11キーは今回の対象外で、修復していない。
- 今回のコード変更後に実GUIを再実行した確認は行っていない。修正後の隔離実GUI確認は別途親が委任する。以下は修正前ビルドで症状と原因を実測した根拠である。

### 実測根拠（/tmp/opencode/defpage/evidence-page10-20261211/RESULT.md 転記）

# ATOKプロパティ「入力・変換／文語」隔離実GUI確認（2026-12-11）

## 結論

- 対象ページは「入力・変換」ツリーの「文語」で、見出し「文語モードの詳細設定を行います」、notebook 10/20 を実測で確認した。対象チェックは3件で、ラジオは0件。
- 初期表示は「小書きしない=ON、カタカナは対象外=OFF、ひらがなをカタカナで表示=ON」だった。しかしfresh storeの `文語モードでのかな制限` は `000` であり、この初期表示は保存値の正しい読み戻しではない。
- 「初期値に戻す」直後は3チェックすべてOFF（`000`）になり、製品既定は明確に全OFFだった。OK後のSaveとstoreは `000` だったが、GUI再開後のGetは `111`、画面は再び「ON/OFF/ON」へ戻った。
- 非既定状態（「小書きしない=ON、カタカナは対象外=ON、ひらがなをカタカナで表示=OFF」）を保持してOKすると、Saveとstoreは `010` で一致したが、再開後Getは `111`、画面は初期と同じ「ON/OFF/ON」へ戻り、保持した非既定状態は復元されなかった。
- 親子依存は実測できた。「小書きしない」をOFFにすると「カタカナは対象外とする」は `sensitive=false` になり、親をONへ戻すと `sensitive=true` へ戻った。「初期値に戻す」直後も親OFFのため子はグレーアウトした。
- 原因はworkerのcodec-3 readback overlayに対象キーが無いことである。`文語モードでのかな制限` は保存・Get・storeの対象経路に存在するが、`src/ipc/dicset_profile.c` の許可表13キーと `src/worker/main.c` のkey名判定に含まれていない。このためLEが返す全1の `111` がGUIへそのまま届く。
- 他ページ設定の既知の破壊は再現した。fresh storeは113キーから124キーへ増え、削除0件、値変更6件（うち本ページ1件）、追加11キーだった。本ページ以外の値変更5件と追加11キーは今回の対象外で、修復していない。

## 対象ページの識別

- section: `入力・変換`
- ツリー項目: `文語`
- 見出し: ` 文語モードの詳細設定を行います`（先頭空白を含む実測値）
- notebook: page `10` / pages `20`
- チェック3件:
  - `「っ」「ゃ」などを小書きしない(_G)`
  - `カタカナは対象外とする(_T)`（親チェックONのときだけ有効）
  - `ひらがなをカタカナで表示する(_K)`
- ラジオ: 0件
- 保存キー: `文語モードでのかな制限`（3文字のcodec-3 bitmask）

左ツリーの選択文字列は受動observerでは取得できず `tree_selected=null` だったため、見出し、notebook index、スクリーンショットの選択行、プローブ時の座標で識別した。ページ選択のプローブは `dy=172`、`y=537` で、1回目で page 10 と見出しが一致した。

## ビルド

- repo: `/home/khiyowa/ATOK for Linux X3/atok-x3-fcitx-connector`
- HEAD: `6df0dde6f6303bff99ce030b7ab532a050a44643`（`Fix input assistance settings readback`）
- 作業ツリー: clean（`git status --porcelain` が空）
- 変更元:
  - `src/worker/main.c`: `115207f053a8dfc1cdbdde074a8c2dbeb42cbbce970489bd824ded2c83ef1adb`
  - `src/ipc/dicset_profile.c`: `4544fba689f8f129e872b82fb9daf8ede12e2208bdddfa9c028f06a4a62ed7e7`
- worker: Docker `atok-x3-fcitx5-m32:resolute`、`--network=none`、`--user=1000:1000`、read-only rootfs、`--cap-drop=ALL`、`--security-opt=no-new-privileges` で、`IIIMF_SOURCE_DIR=/external/source/trunk ATOK_WORKER_BUILD_DIR=/out/artifacts/worker sh tools/build_worker.sh` を実行した。
- 生成物: `/tmp/opencode/defpage/rebuild-6df0dde-20261211/artifacts/worker/atok-worker`
- SHA-256: `801924485cf3e49b103266a8da61b8dcc1c74abf45a5ab4bdcfe0d4e6ba9d3b3`、size 626576。
- addonは検証済み `0577c4f` ビルドの `atokx3.so`（`56483d32e2425a1edb6d02d8e482bbd41c19a7f8cb32527ee2ca569e7545746e`）、bridgeは同ビルドのpropertyaux（launcher `b414474f2d5bcd44404c67b4c258acf4a0c681b5eac063f5f141fd134ead357f`）を再利用した。今回の対象はworker側のreadbackであり、addon側の経路は変更していない。
- 各runのstageに配置された `usr/lib/x86_64-linux-gnu/atokx3/atok-worker` のSHA-256は、smoke、Run A、Run B、Run C、失敗した予備Run C1のすべてで `801924...` と一致した（stage削除前に計測）。
- workerバイナリ内の文字列は、既知キー `句読点モード`、`スペースキー全角入力`、`自動修復ローマ字` が各2回、`文語モードでのかな制限` が0回だった。
- 同一sourceの既存 `656f9cb` ビルドは `5e6692e5...` で、今回の `801924...` とはハッシュが異なる（sizeは同じ626576）。ビルドの再現性は未確認であり、今回の判定には今回ビルドとstage一致だけを用いた。

manifest: `/tmp/opencode/defpage/rebuild-6df0dde-20261211/build-manifest.json`

## 隔離条件

各runとも次を `summary.json` で実測した。

- Docker image: `atok-installed-gtk2:resolute`
- `--network=none`、read-only rootfs、`--cap-drop=ALL`、`--no-new-privileges`、UID/GID 1000、pids/memory制限
- 製品資産は隔離install-rootから読み取り専用mount
- fresh private store（実行前はstore不在、`fresh_store_absent_before_runtime=true`）
- Xvfb `:99` とopenbox、`dbus-run-session` 内の実Fcitx5
- GUIはインストール済みFcitxアクション `openPropertyAux` 経由で起動（`menu_action_registered=true`、`menu_action_triggered=true`、`window_map_state=IsViewable`、`worker_gui_role=native_propertyaux`）
- ホストのDISPLAY・ホーム・リポジトリは不使用（`host_display_used=false`、`host_home_used=false`、`runtime_source_repo_visible=false`）
- uninstall完了後もprivate storeと無関係ファイルは保持（`private_store_preserved_on_uninstall=true`、`unrelated_files_preserved=true`）

## Run A: 初期表示のまま「初期値に戻す」→OK→再開

証跡: `/tmp/opencode/defpage/run-page10-default-initial-20261211-1/`

- 初期表示: 親ON、子OFF（親ONのため子は有効）、三番目ON。画面は `101`。
- 「初期値に戻す」直後: 親OFF、子OFF（`sensitive=false`）、三番目OFF。画面は `000`。変化したコントロールは親と三番目の2件で、子は親OFFにより無効化された。
- OK後: Saveは `文語モードでのかな制限=000`（session 2、frame index 193）、fresh storeも `000`。
- GUI再開後: Getは `111`（session 3、frame index 369）。画面は再び親ON、子OFF、三番目ONの `101` へ戻った。
- したがって、初期表示の `101` は既定値ではなく、保存値 `000` を正しく表示できていない症状である。「初期値に戻す」は `000` を設定でき、Saveとstoreも `000` だが、再表示で `111` に化ける。
- 見出しとnotebook indexは再開後も一致（`default_reopen_identity_match=true`）。チェック状態は不一致（`default_reopen_checks_match=false`）。

## Run B: 親子依存の実証と、変更後の「初期値に戻す」→OK→再開

証跡: `/tmp/opencode/defpage/run-page10-default-modified-20261211-1/`

- 親子依存:
  - 親「小書きしない」をOFF: 子「カタカナは対象外とする」は `sensitive=false`、activeはfalse。
  - 親をONへ戻す: 子は `sensitive=true` へ復帰。
  - `child_enabled_by_master=true`。
- 変更後: 親ON、子ON、三番目OFF（画面 `110`）。
- 「初期値に戻す」直後: 全OFF（`000`）、子は親OFFのため `sensitive=false`。変更前の `110` から `000` へ復元された（`page4_default_restored_nondefault=true`）。
- OK後: Save `000`（session 2）、store `000`。
- 再開後: Get `111`（session 3）、画面 `101`。初期化直後の `000` ではなく、初期表示と同じ誤った `101` に戻った。
- このため「初期値に戻す」自体は機能しているが、その結果を再表示できない。`page4_default_restored_initial=false` は、比較対象の「初期表示」が既に誤読した `101` だったことによる。

## Run C: 非既定状態の保持（初期化しない）→OK→再開

証跡: `/tmp/opencode/defpage/run-page10-retain-mixed-20261211-2/`

- 変更後: 親ON、子ON、三番目OFF（画面 `110`）。親子依存はRun Bと同じく確認。
- OK後: Save `文語モードでのかな制限=010`（session 2、frame index 229）、fresh storeも `010`。Saveとstoreは一致（`page10_save_matches_store=true`）。
- GUI再開後: Get `111`（session 3、frame index 405）。画面は親ON、子OFF、三番目ONの `101` へ戻り、保持した `110` は失われた（`default_reopen_checks_match=false`、`reopen_changed_controls` は子と三番目の2件）。
- SaveとGetは不一致（`page10_save_matches_get=false`）。
- 見出しとnotebook indexは再開後も一致した。

### 画面状態と保存値の実測対応（今回のサンプル）

- 画面 `101`（親ON、子OFF、三番目ON）は、再開後Get `111` に対応して表示された。
- 画面 `110`（親ON、子ON、三番目OFF）は、Save/store `010` に対応した。
- 画面 `000`（全OFF）は、Save/store `000` に対応した。
- 3サンプルだけでは全ビットの意味を確定できないため、GUI側のビット対応を推測して既定値を合成してはならない。修正は保存文字列をそのまま返す方式が安全である。

## 他ページ設定の破壊（記録のみ・未修復）

3つの本番runすべてで同じ差分だった。fresh storeは113キーから124キーへ増え、削除0件。

本ページ以外の値変更（5件）:

- `シフトスペースキー全角入力`: `00101` → `11111`
- `句読点変換文字種`: `1011` → `1111`
- `学習記号指定文字`: 非空の記号集合 → `""`
- `校正支援環境依存文字詳細`: `101` → `111`
- `次候補表示までの変換回数`: `2` → `65535`

本ページの値変更（Run Cのみ）:

- `文語モードでのかな制限`: `000` → `010`

追加された11キー:

- `ATOKメニュー表示`
- `スペースキー／シフトスペースキー全角入力トグル`
- `修復候補の使用`
- `半角全角候補の自動追加`
- `同音語用例の表示`
- `同音語用例の遅延表示`
- `推測変換詳細モード`
- `校正支援謙譲語と尊敬語の混同`
- `確定アンドゥバックスペース送信`
- `確定文節の訂正`
- `解説表示`

Save/Getの不一致（本ページ以外の既知2件）:

- `コメント境界マーク`: Save `《》` → Get空
- `推測変換候補の表示頻度`: Save `0` → Get `65535`

これらは今回の対象外で、修復もしていない。Run Cのstore deltaには本ページキーも含まれるが、他ページ一覧からは除外して集計した。

## 原因

- GUIのGetPropertyは `入力・変換/文語モードでのかな制限` をcodec-3 bitmaskとして取得するが、このランタイムではエンジンのATOKOPENPARMイメージがseedされず、LEは未seedのbitmaskを全1 `111` として返す。
- workerの `bitmask_get_reply` は、プロファイルstoreの実値を返すoverlayを13キーだけ持つ。`文語モードでのかな制限` は `src/ipc/dicset_profile.c` の `bitmask_items[]` にも、`src/worker/main.c` の `bitmask_key_name()` にも無い。
- そのため、storeに `000` や `010` が正しく保存されていても、GUIが受け取るGet応答は `111` のままになる。Saveとstoreは正しく、読み戻し表示だけが壊れている。
- 初期表示の `101` は、この `111` をGUIが表示した結果であり、製品既定の `000` ではない。「初期値に戻す」で `000` になること、fresh storeが `000` であることがその根拠である。

## テスト修正案（実装は未着手）

1. `src/ipc/dicset_profile.c` の `bitmask_items[]` に `{"文語モードでのかな制限",3}` を追加する。値幅は実測3文字（`000`/`010`/`111`）。
2. `src/worker/main.c` の `bitmask_key_name()` に同名キーを追加し、`BITMASK_KEY_LIMIT` を13から14へ増やす。GUIのbulk Getは13対象キーと同居するため、上限と割当配列・解放ループを14へ揃える必要がある。
3. `tests/unit/test_bitmask_profile.py` に、`文語モードでのかな制限` の `000`/`010`/`111` 読み戻し、欠損時のLE値維持、不正長・不正文字の拒否を追加する。
4. `tests/unit/test_bitmask_bulk_worker.c` の対象を13から14へ増やし、106キーbulk Getの中で本キーが `010` に置換され、OFFビットが保持されることを確認する。重複key、別section、通常role、書込み不能adapterの既存拒否も維持する。
5. GUI往復試験として、fresh storeの初期表示が全OFF（`000`）になること、非既定 `010` をOK後に再表示すると「親ON、子ON、三番目OFF」で復元されること、Getが `010` を返すことを追加する。初期表示の `101` を既定として固定しない。
6. 既存のbitmask overlayと同様、store不在・不正値・重複・別sectionでは推測値を返さず、従来のLE値またはfail-closedを維持する。

## 制約・未確認

- Xvfb上の純正GUI、実Fcitx5、実LE、fresh private storeの設定Save/Get/再表示に限る。
- GUI操作後の通常キー入力、変換・確定・入力継続は実行していない（`normal_input_after_gui=false`）。
- native Wayland、KWin、XWayland上の入力経路は未確認。
- workerの再起動は実施していない。Saveはsession 2、再開後Getはsession 3で、PID照合によるプロセス同一性は確認していない。
- GUI終了コードは `null`、`gui_process_exited=false` で、GTK後処理の警告が出ている。これらは観測・後処理の記録であり、成功・失敗の根拠にしない。
- `run-page10-smoke-20261211-1` はページ識別用の診断停止、`run-page10-retain-mixed-20261211-1` は `/tmp` 満杯によるinstall失敗で、いずれも結論に用いていない。
- `/tmp` 満杯への対応として、今回新規作成したRun A/B、smoke、失敗Run C1のworkrootの `stage` のみを、worker/addon/IIIMFのハッシュを `stage-hashes.json` に記録した後に削除した。既存の証跡、他者のrun、install-root、private store、summary等は削除・上書きしていない。

## 証跡

- ビルド: `/tmp/opencode/defpage/rebuild-6df0dde-20261211/`
- Run A: `/tmp/opencode/defpage/run-page10-default-initial-20261211-1/`
- Run B: `/tmp/opencode/defpage/run-page10-default-modified-20261211-1/`
- Run C: `/tmp/opencode/defpage/run-page10-retain-mixed-20261211-2/`
- 診断停止: `/tmp/opencode/defpage/run-page10-smoke-20261211-1/`
- 失敗した予備Run C1: `/tmp/opencode/defpage/run-page10-retain-mixed-20261211-1/`
- 集約: `/tmp/opencode/defpage/evidence-page10-20261211/result.json`、`stage-hashes.json`
- 各runの主なファイル: `summary.json`、`page4-widgets-initial.json`、`page4-widgets-reopen.json`、`page4-initial.png`、`page4-after-default.png`、`page4-after-reopen.png`、`page4-after-modification.png`、`window-tree.txt`、`worker-frames.json`、`fcitx.log`、`private/store-before/`、`private/store-after-ok/`、`private/store-after-reopen/`、`private/settings-widgets.json.*`

### 2026-12-11 修正後workerの隔離実GUI再検証（文語1キー）

- 上記の「実GUIを再実行した確認は行っていない」は、本小節の確認より前の状態を指す。以下は未commit修正を含む最新worktree（HEAD `6df0dde`）からworkerを新規ビルドして行った修正後の再検証であり、修正前ビルドの症状実測とは区別する。
- 新workerはDocker `atok-x3-fcitx5-m32:resolute` で `IIIMF_SOURCE_DIR=/external/source/trunk ATOK_WORKER_BUILD_DIR=/out/artifacts/worker sh tools/build_worker.sh` によりビルドした。生成物 `/tmp/opencode/defpage/rebuild-wt-kana10-20261211-1/artifacts/worker/atok-worker` のSHA-256は `f490b4ea141162e766444c62153f3ed04b70d27e48a40bc3606a22071c09841b`、size 626600。Run A / A2 / B / C のすべてでstage上のworkerハッシュが同値だった。workerバイナリ内の `文語モードでのかな制限` は2回出現し、修正前HEADビルドの0回からoverlayへ組み込まれたことを確認した。
- fresh storeの初期表示は `000` で、画面は3チェックすべてOFF（親OFFのため子は `sensitive=false`）だった。初期Get応答も `000`。初期表示の旧症状 `101` は再現しなかった。
- 「初期値に戻す」→OK→再開は2通り確認した。初期 `000` のまま初期化するrunでは、初期化直後・OK後Save・fresh store・再開後Get・再開後GUIがすべて `000` で一致した（`page4_default_changed_controls=[]`、`default_reopen_checks_match=true`）。非既定 `110` へ変更してから初期化するrunでも `000` に復元され、Save/Get/store/GUIが一致した。
- 非既定 `010`（親ON・子ON・三番目OFF）の保持は、OK後Save `010`、再開後Get `010`、fresh store `010`、再開後GUIも同じ「親ON・子ON・三番目OFF」で一致した（`page4_save_matches_get=true`、`page4_save_matches_store=true`、`default_reopen_changed_controls=[]`）。全ON相当の `110` を保存した参考runでも、Save/Get/store/GUIが `110` のまま一致し、全1 `111` への化けは出なかった。
- 親子依存も実GUIで確認した。親「小書きしない」をOFFにすると子「カタカナは対象外とする」は `sensitive=false`、親をONへ戻すと `sensitive=true` へ復帰した（`child_enabled_by_master=true`）。
- worker再起動後の確認では、Save `010` 後に実workerのPIDが `108`/`114` から `410`/`412` へ変化し、socketも `worker-real-108.sock` から `worker-real-410.sock` へ変わった（`restart_confirmed=true`）。再起動後の再表示Getは `010`（session 4）、GUIは「親ON・子ON・三番目OFF」のまま一致した。このrunの `save_ack_observed=false` はworker proxyログが世代ごとに置換されることによる観測上の制約で、Save要求自体は再起動前のworkerフレームログ（session 2、`010`、`worker-frames-before-restart.json`）で確認している。
- 他ページ設定の既知破壊は今回も同じ内容で再現し、未修復である。fresh storeは113キーから124キーへ増え、削除0件。本ページ以外の値変更5件は `シフトスペースキー全角入力` `00101`→`11111`、`句読点変換文字種` `1011`→`1111`、`学習記号指定文字` 非空→`""`、`校正支援環境依存文字詳細` `101`→`111`、`次候補表示までの変換回数` `2`→`65535`。追加11キーと、既知のSave/Get不一致2件（`コメント境界マーク` Save `《》`→Get空、`推測変換候補の表示頻度` Save `0`→Get `65535`）も従来どおりで、今回の対象外である。
- 制約として、本確認はXvfb上の純正GTK2 GUI、実Fcitx5、実LE、fresh private storeの設定Save/Get/再表示に限る。GUI操作後の通常キー入力、変換・確定・入力継続は実行していない（`normal_input_after_gui=false`）。native Wayland、KWin、XWayland上の実デスクトップ入力経路は未確認であり、ホストGUI・実ユーザーstore・製品設定は使用・変更していない。
- 証跡はrepo外の `/tmp/opencode/defpage/rebuild-wt-kana10-20261211-1/`、`/tmp/opencode/defpage/run-page10-wtfix-default-20261211-1/`、`/tmp/opencode/defpage/run-page10-wtfix-default-after-mod-20261211-1/`、`/tmp/opencode/defpage/run-page10-wtfix-retain010-20261211-2/`、`/tmp/opencode/defpage/run-page10-wtfix-restart010-20261211-1/`、集約 `/tmp/opencode/defpage/evidence-page10-wtfix-20261211-1/` に保存した。既存証跡は上書きせず、本小節を追記しただけでcommitは行っていない。

### 2026-12-11 半角・全角変換ページの記号文字列Getによる復元（未コミット）

- 修正前の隔離GUI試験 `/tmp/opencode/defpage/evidence-page11-halfwidth-20261211-1/RESULT.md` では、純正GUIのGetが `[入力・変換]` の `半角記号指定文字`・`全角記号指定文字`・`学習記号指定文字` を空の状態で返し、何も操作せずにOKを押した際に `学習記号指定文字` の既定の集合が消えることが記録されている。試験では他ページのプロファイル破壊も再現されているが、今回の修正では未解決・対象外のままとしている。
- `dicset_profile` のエントリに引用符の状態を保持し、3つのキーを `[入力・変換]` に限定した `dicset_profile_kigo_value` を追加した。引用符付きの値が必須で、内部は48 UTF-8バイト以下、ASCII記号（空白を含む）および `｡､･｢｣` のみを許可する。内部の引用符やバックスラッシュは、エスケープ処理せず文字そのものとして保持する。既存のlookupおよび `target_key` は変更していない。
- GUI/native-GUIのPropertyAux Getのみを用い、LE応答のshape、token、section、keyの順序、および重複が完全に一致することを確認した後に、既存の安全な `read_profile` を利用する。対象の値がLE側で空、または引用符付きの空である場合に限り、profileの値を二重引用符で囲んでUTF-16に変換し置換する。LEの値が空でない場合は維持し、profileに欠損がある場合もLEの値を維持する。不正な値やshapeの不一致については、既存のoverlayと同様に、応答を安全に失敗させる。一般設定キーには適用しない。追加のメモリ割り当てはaux_getの終了時に解放する。
- Docker `atok-x3-fcitx5-m32:resolute`（network無効、UID 1000、read-only rootfs、repoおよび外部IIIMF sourceは読み取り専用）環境において、`test_kigo_profile.py` (2/2)、既存のworker readback fixture、および106-key bulk worker fixtureを実行した。worker fixtureはplainおよびASan/UBSan/LSanの両方でパスし、欠損、不正値、重複、別section、通常のロール、および非空のLE値の維持を確認した。`test_dicset_profile` も成功。`git diff --check` と、readonly runnerによるシェル構文チェックも成功した。
- readonly FOP全体については、対象の試験は通過したものの、後続の `test_candidate_key_readback_worker` が `rootfd>=0` のアサーションで停止したため、全体の成功とはみなさない。実GUIでの再試験、実LEによる入力効果、およびWayland/KWin/XWaylandでの入力確認は未実施である。修正前のGUI観測結果は、修正後の成功を保証するものではない。stage／commitは行っていない。

### 2026-12-11 記号3キー修正後の隔離実GUI確認

- `/tmp/opencode/defpage/evidence-page11-kigo3-20261211-1/RESULT.md` の隔離検証では、未コミット修正を含むワーカーを、実環境のFcitx5・32bit LE・純正GTK2 GUIで確認した。製品は読み取り専用、ネットワーク無効、storeは実行（run）ごとの新規（fresh）領域を使用し、GUIはXvfb上である。ホストのGUIや実ユーザーデータは使用していない。
- 無操作でOKを押した後も `学習記号指定文字` は31文字のまま保持され、集合および多重集合が一致した。Save／Get／storeも一致し、再開時のstore差分はなかった。
- 「初期値」→OK→再開のケースでは、対象の10キーすべてのSave／Get／storeが一致し、記号の子行（10行）も初期値直後および再開後のいずれにおいても10/10一致した。
- 非既定配置では、半角 `" :;"`、全角 `"(){}[]"`、学習 `",."` がSave／Get／storeで一致した。子行10行もそれぞれの保存された集合と一致し、再開前後のstore差分は0件だった。別の非既定配置でも同様の一致を確認した。
- 保存後に実環境のワーカーを停止して新世代を起動する試験でも、3キーにおいてGet・保存値・storeが一致し、再開時のstore差分は0件だった。ビルドの詳細と実行（run）別の識別情報は参照先の `RESULT.md` に記載されている。
- 他のページ設定における既知の破壊的影響は今回も観測されたが、未修復かつ今回の対象外である。確認内容はXvfb上でのプロパティ設定の読み戻しに限定されており、実環境のWayland／KWin／XWaylandの入力経路や、実アプリへの文字入力・変換効果の確認は行っていない。保存済みの証跡は変更せず、本項を追記した。stage／commitなし。

## 2026-12-11 PropertyAux「句読点変換文字種」readback修正

- 修正前の隔離実GUI証跡 `/tmp/opencode/defpage/evidence-page12-20261211-1/RESULT.md` を要約する。HEAD `609be12abdb54b27713289ebc2275e5587f5f2b0` のworkerはcodec-3 `句読点変換文字種`（幅4）をprofile overlay対象に含めず、Save後のstore値は保持される一方、GetはLE由来の`1111`を返していた。
- 事前実測では、初期値復元後のSave/storeは`1011`だが再開Getは`1111`。非既定`0101`もSave/storeとworker再起動後のstoreには残るが、再開Getは`1111`となりOFFビットを失う。さらに無変更のままOKを押すだけでstoreの`1011`が`1111`へ上書きされた。親設定`句読点変換`（codec 2）は一致していた。
- 同じ3試行では対象ページ外にも既知のSave/Get不一致・書換えが観測された。値変更は`シフトスペースキー全角入力`、`学習記号指定文字`、`校正支援環境依存文字詳細`、`次候補表示までの変換回数`、追加11キー、`コメント境界マーク`と`推測変換候補の表示頻度`の不一致。本修正は対象codec-3キーのreadbackのみを扱い、これら他ページの破壊・不一致は未解決である。
- REDとして親が追加した `test_punctuation_conversion_bitmask_readback` は保持した。幅4のprofile whitelist、worker key認識、`BITMASK_KEY_LIMIT`を14から15へ変更。106-key fixtureは15個のbitmask対象＋3個の記号指定キー＋88個の無関係キー（計91個の対象外キー）とし、`句読点変換文字種=0101`を含めて同一Getで確認する。
- Docker `atok-x3-fcitx5-m32:resolute`、network無効・rootfs読取専用・UID 1000、リポジトリRO、`build/unit`のみ書込可能、IIIMF source ROで `sh tests/unit/test_readonly_fop.sh` を実行。bitmask worker fixture plain／ASan・UBSan、および106-key bulk fixture plain／ASan・UBSanはPASS。後続のlegacy候補キーfixtureは専用store root未設定で`rootfd>=0` assertionにより中断したため、FOP全体成功とは扱わない。`git diff --check`とprofile unittest 12/12はPASS。実GUI再検証は未実施。
- この項は修正前実測の記録である。修正後の隔離GUI再検証は以下の追記を参照。いずれもWayland／KWin／XWaylandや句読点変換の実入力効果を証明しない。

### 2026-12-11 追記: overlay修正後の隔離実GUI再検証

- `/tmp/opencode/defpage/evidence-page12-overlayfix-20261211-1/RESULT.md` に記録された修正後の試験では、未コミット差分を含む現ワークツリーから独立2回ビルドしたworkerを使用。実行workerのSHA-256は `c07431008a451d3bf00119f234cfbbcaded48c7006d0833ea034061bf9defc54`。実行コード・データ主要セクションは独立ビルド間で一致した。
- 隔離Xvfb上の実Fcitx5、実32bit LE、純正GTK2 PropertyAuxを用いて3回実行。全試行はnetwork無効、製品/runtime読み取り専用、UID/GID 1000、fresh private store。ホストGUI・HOME・実ユーザーデータは使用していない。
- 初期値 `1011` の試行では、初期表示・初期値復元後・Save・store・再開Get・再表示がすべて `1011` で一致。非既定 `0101` の試行ではSave/storeを確認後、workerを新世代へ再起動しても値が保持され、再開Get・GUI表示も `0101` で一致。無変更OKの試行でもSave/Get/store/GUIは `1011` のままで、修正前の `1111` 上書きは再現しなかった。
- 親設定 `句読点変換`（codec 2）もSave/Get/storeが一致。親OFF時は子4項目が無効、親ON時は有効となる依存関係を確認した。画面構成はチェック5件（親1・子4）、ラジオ／コンボ／入力欄なし。
- 対象ページ外の設定値変更・既知のSave/Get不一致は修正前と同じく観測され、未解決・今回の対象外である（詳細は修正前証跡および前項）。修正後の試験は隔離Xvfb上の設定読み戻しであり、実Wayland／KWin／XWayland、実アプリへの句読点変換入力効果は未確認。既存証跡は変更せず、stage／commitなし。

## 2026-12-11 PropertyAux「推測変換候補の表示頻度」readback修正

- 修正前の実GUI証跡 `/tmp/opencode/defpage/evidence-page13-20261211-1/RESULT.md` では、純正設定GUIの「推測変換候補の表示頻度」はSave/storeに `0`（低）・`1`（中）・`2`（高）が保存される一方、GUI Getが常に `65535` を返し、再開後に「低」と表示されていた。これは修正前の隔離Xvfb実Fcitx5・実32bit LE・純正GTK2 GUI観測であり、GUI側チェック「郵便番号の入力時に住所を表示する」のOFFがSaveに反映されないこと、他ページに既知の設定差分があることも併記されている。
- `dicset_profile_prediction_frequency()` を追加し、完全一致する `[入力・変換]`／`推測変換候補の表示頻度` のみ `0`／`1`／`2` を許可する。欠損・別section/keyでは置換せず、不正値では不変の出力引数を保ってエラーにする。GUI/native GUIのPropertyAux Getだけで、応答整数shape、token、section/key順、要求との一致、重複を検査後、既存の安全な `read_profile` を使い、該当値だけをUTF-16へ変換してoverlayする。別キーの値は触らず、割当領域はGet終了時に解放する。
- 106-key bulk worker fixtureへ頻度キーを追加し、既存15 bitmaskキー・3記号キーと同じ応答で `2` を読み戻すこと、欠損・不正・重複・通常入力roleの分離を検査する。別個のfrequency応答fixtureでtoken、キー順、件数不一致も拒否する。profile unittestは有効値・不正値・欠損・別section/keyを扱う。
- m32 Docker（network無効、read-only rootfs、UID 1000、repo/IIIMF source read-only）内でprofile unittest **2/2 PASS**、bulk worker plain／ASan+UBSan・LSan各PASS。実GUIでの修正後確認は未実施で、親側で行う。郵便番号チェックのSave原因は未特定のままであり、製品GUI側の原因を推定で断定しない。他ページの設定破壊・不一致も未解決である。stage／commitなし。

### 訂正追記: 「推測変換詳細モード」bitmaskのGet不一致

- 追加調査により、上記修正前記録の「郵便番号の入力時に住所を表示する」OFFが保存されないという解釈は訂正する。問題として対応する実キーは `推測変換詳細モード`（幅3、中央ビット）である。純正GUIはOFFを `101` として正常にSaveし、storeにも保持するが、Getでは `111` を返す。したがって、上記の郵便番号チェックに関する記述を同チェック固有の不具合根拠として扱わない。元の観測記録は削除せず、この訂正を優先する。
- `推測変換詳細モード` は「省入力・推測変換」画面だけでなく、省入力データ画面でも共有される設定である。Save側の値や別キーを推測して書き換えず、profile上の当該bitmaskだけをGet応答へ反映する。
- `dicset_profile` のbitmask whitelistへ幅3のキーを追加し、workerのキー認識と割当・emitted上限を15から16へ拡張した。未コミット頻度overlayと同一106-key bulk Getで共存させ、fixtureは16 bitmask対象＋90対象外（この90件には頻度キー、記号キーを含む）として検証する。
- `tests/unit/test_bitmask_profile.py` の親RED（8失敗）は保持した。Docker plainでbitmask profile **13/13**、frequency profile **2/2**、106-key bulk workerを実行。bulk workerはplainおよびASan/UBSan（LSan有効）ともPASSした。既存frequency overlayも同じbulk内で再確認済み。これは対象試験のみで全FOPの成功を意味しない。実GUI確認は親側へ委任し、stage／commitなし。

### 追記: 修正後の隔離実GUI再検証

- `/tmp/opencode/defpage/evidence-page13-fix-20261211-1/RESULT.md` に記録された試験で、頻度overlayと「推測変換詳細モード」bitmask overlayを含む未コミットworkerを隔離Xvfb上の実Fcitx5・実LE・純正GTK2 PropertyAuxで検証した。worker SHA-256は `f170553b78c3f68271ffa5bc5e78c48d4d00a87f875a0eed9335e709edacd58c`。独立2回ビルドで実行コード・データの主要セクション一致も確認されている。
- 初期値 `頻度=0`／`詳細=111`、頻度「高」=`2` と郵便番号チェックOFF時の詳細=`101`、実worker新世代起動後のGet・再開UI、頻度「中」=`1`、無操作OKの各ケースでSave・Get・storeの一致を確認した。郵便番号チェックOFF時に `郵便番号付き候補表示` は `する` のままであり、前項の対応キー訂正と整合する。詳細モードは省入力データ画面とも共有される。
- profileに詳細モードのキーがない初回Getでは、overlayせずLE値 `111` を維持することも確認した。隔離条件はnetwork無効、製品/runtime読取専用、runごとのfresh private store、Xvfb、ホストGUI・HOME・実ユーザーデータ不使用。実Wayland／KWin／XWaylandや実アプリへの入力は未確認である。
- 他ページの既知3値（`シフトスペースキー全角入力` `00101→11111`、`校正支援環境依存文字詳細` `101→111`、`次候補表示までの変換回数` `2→65535`）は残存し、今回の2 overlayでは修復していない。保存済みの証跡は上書きせず追記のみ。stage／commitなし。

## 2026-12-11 確定履歴ページの隔離実GUI検証

- `/tmp/opencode/defpage/evidence-page14-20261211-1/RESULT.md` に基づく追記。HEAD `65dd1cbb7270dec4d9d3d0bf7bae40291d3040c6` の「入力・変換／省入力・推測変換／確定履歴」（notebook 14/20）を、network none・製品／runtime読取専用・fresh private storeの隔離Xvfbで、純正GTK2 PropertyAux、実Fcitx5、実LEを通して検証した。ホストGUI・HOME・ユーザーデータは使用していない。
- 対象ページはチェック1件「確定履歴を使用する」とラジオ4件（「しない」「メモリに保存する」「よく使う履歴だけをファイルに保存する」「ファイルに保存する」）。初期値は親チェックON、ラジオ「よく使う履歴だけをファイルに保存する」（キー値 `確定語保存=する(学習のみ)`）、`省入力候補確定履歴追加=する`。4つのラジオ選択肢をそれぞれ実GUIで選んで保存し、対応値（`しない`／`メモリ`／`する(学習のみ)`／`する(全て)`）が確認された。チェックON/OFFも `する`／`しない` と一致した。
- 親チェックをOFFにするとラジオ4件がすべて操作不可になり、ONへ戻すと操作可能へ戻った。子の選択値は親の切替で変化せず、親OFFのまま保存したケースでも子の値が保存された。
- 「初期値に戻す」後のOK・再開UIは初期表示と一致。無変更OKも再開後の値を変えず、Save/Get/storeが一致した。非既定の「ファイルに保存する」＋チェックOFFでは、Save後に実workerを再起動し、新世代のGet、store、再開UIまで `確定語保存=する(全て)`／`省入力候補確定履歴追加=しない` が一致した。その他の3選択肢についてもSave/Get/store／再開UIの一致を確認し、本ページ固有の不具合や修正必要性は認められなかった。
- 他ページでは既知の破壊・不一致が残る。`シフトスペースキー全角入力`（`00101`→`11111`）、`校正支援環境依存文字詳細`（`101`→`111`）、`次候補表示までの変換回数`（`2`→`65535`）の値変化、既知の追加11キー、および `コメント境界マーク` のSave `《》`→Get空が報告された。次候補回数のSave破壊も未解決。本検証で新しい巻き添え破壊は観測されていない。
- 制約: 実Wayland／KWin／XWaylandと実アプリ入力は未確認。確定履歴データの生成・消去・保存形式は未検証で、破壊的な「確定履歴のクリア」は実行していない。default runのworker終了値 `-15` はteardown時SIGTERMの記録であり、Save ack・GUI・LE・store・再開の観測は成立したが、終了値0の証明とは扱わない（他の採用runは終了値0）。コード・stage・commitなし。証跡の詳細とrun別記録は上記 `RESULT.md` を参照。

## 2026-12-11 省入力データページの隔離実GUI検証と共有bitの調査

- `/tmp/opencode/defpage/evidence-page15-20261211-1/RESULT.md` に基づく実測。作業開始時HEADは `7d10e88b05040ccaa9f458c903172777150c81a2`。対象は「入力・変換／省入力・推測変換／省入力データ」ページ（notebook 15/20）。チェック1件と5行の一覧を確認し、ラジオ・コンボ・入力欄はなかった。本ページのチェックおよび一覧5行のON/OFFはSave・再開Get・store・再開UIで一致し、通常のOK・再開でも一致した。5件の表示名もOK後、再開後、worker再起動後のGUIに表示された。
- チェック「省入力データを使用する」は独立キーではなく、共有キー `推測変換詳細モード` の右端bitとして保存される。実測ではチェックON=`111`、OFF=`110`。storeへ `101` を投入した試験ではGet・Save・store・worker再起動後Getがすべて `101` で、本ページのチェックはONだった。非既定の一覧値とチェックOFFを保存したrunでもworkerを新世代に再起動し、Save・Get・store・再表示が一致した。
- `初期値に戻す` は別扱いで、無変更でも共有値が `111` から `011` へ変化した。一覧5行は押下前に変更したON/OFFのままで、初期状態へ戻らなかった。これは製品GUIが生成したSave値として観測され、connectorはその値をそのまま保存・Getした。別証跡 `/tmp/opencode/defpage/evidence-page15-defaultbit-20261211-1/RESULT.md` の静的解析ではcodec 3のwireは左から `0x1`／`0x2`／`0x4`、スキーマ既定値 `6` は `011` と確定されている。右端 `0x4` は本ページのチェック、中央 `0x2` はpage13の「郵便番号の入力時に住所を表示する」、左端 `0x1` はLinux純正PropertyAuxのGUI制御に対応しない。fresh storeのキー欠落時に見た `111` は未seedのLE値由来との解析である。したがって `011` は製品GUIの既定値リセット値であり、connectorで推測補正しない。左端bitの意味と、初期値操作時の他ページへの可視影響は未確認。
- 表示名についてはstore上の4番目フィールドがOK後に5行とも空になった一方、Get wireも正規形式 `ON|OFF,1,basename,`（表示名なし）で、GUIは同梱DAR registry照合により5件の名前を表示し続けた。これは実測されたstore上のメタデータ消失であり、GUI表示名自体の消失やON/OFF不整合ではない。静的調査証跡は、Save時にGUIが空labelを送ること、workerがSaveを素通ししGetもcanonical形式を返すことを説明している。labelをGetへ戻す、またはSaveで補完する変更は行っておらず、既存方針との整合・純正GUI往復確認なしに修正を推測しない。
- 他ページへの既知の巻き添えとして、無変更OKでも `シフトスペースキー全角入力` `00101→11111`、`校正支援環境依存文字詳細` `101→111`、`次候補表示までの変換回数` `2→65535` が記録され、`コメント境界マーク` はSave `《》` に対しGetが空となる。fresh storeに未存在だった多数キーの追加もあった。これらは今回の対象外で未修復であり、表示名・共有bitの調査による新たな破壊は観測されていない。
- 隔離条件はXvfb上の純正GTK2 PropertyAux、network無効、製品/runtime読取専用、fresh private storeで、実Fcitx5・実LEを使用。実ホストGUI・実ユーザーstore・製品設定は使用・変更していない。一覧の追加／削除／並べ替え／内容表示も未操作。実Wayland／KWin／XWaylandおよび実アプリへの入力効果は未確認であり、本検証を実デスクトップ入力確認とは扱わない。既存証跡は上書きせず、本項のみ追記。stage／commitなし。

## 2026-12-11 和英自動モード変更ページの隔離実GUI検証

- `/tmp/opencode/defpage/evidence-page16-20261211-1/RESULT.md` に基づく追記。HEAD `39778dc962dee799f38c20dd7c1ebbe864acc3ba`（`65dd1cb` からの差分は本REPORTのみで、worker／IPCのsource hashは前ページ検証時と一致）の作業ツリーは検証開始・終了ともクリーンだった。対象は「入力・変換／和英自動モード変更」ページ（左ツリー11行目、notebook 16/20、見出し ` 和英自動モード変更の設定を行います`）で、チェック1件「和英自動モード変更を有効にする」と `GtkRcCList` の一覧1件（列 `英字文字列`／`変更後の入力モード`、初期7行）、ボタン `追加`／`変更`／`削除`／`初期値に戻す`／`OK`／`キャンセル`／`ヘルプ` を実測した。ページ本体にラジオ・コンボ・文字入力欄はなく、`変更` ダイアログ内にentry 1件と入力モード選択1件があった。
- 初期一覧7行は `//www.`／`file:`／`ftp:`／`http:`／`mailto:`／`news:`／`www.` で、変更後の入力モードは主に「一時的に設定を無効にする」、`http:` と `www.` が「英字入力で継続」だった。チェックは `[入力・変換]` の独立キー `和英自動モード変更`（enum `する`／`しない`）に対応し、ON=`する`、OFF=`しない` を実測した。一覧は `[和英自動モード変更]` の `英字文字列１`〜`英字文字列５０`（`flag,type,text` の3フィールド）に対応し、`flag` 0〜4が「英字入力で継続」「以前の入力モードに復帰」「確定＋日本語入力OFF」「確定＋入力モード変更なしで継続」「一時的に設定を無効にする」にそれぞれ対応することを、ダイアログから変更して往復確認した。`英字文字列８`〜`５０` の空値 `=` 追加は50枠を送る既存のSave形状で、既存7行の値損失ではない。
- チェックをOFFにすると一覧と `追加`／`変更`／`削除` が insensitive になり、ONへ戻すと sensitive が復帰した。子の値は親のOFF/ONで変化せず、`初期値に戻す`／`OK`／`ヘルプ` は sensitive のままだった。`初期値に戻す` は、チェック変更後・一覧変更後・無変更のいずれでも押下直後に初期表示へ戻り、その状態のOK・再開UIも初期表示と一致した。
- 無変更OKではチェック・一覧7行がSave・再開Get・OK後store・再開後store・再開UIで一致した（`save_matches_reopen_get`／`save_matches_store_after_ok`／`store_ok_matches_store_reopen`／`gui_matches_reopen_get` すべてtrue）。非既定値（チェックOFF、一覧文字列 `//www.`→`//www.page16edit` の変更）はOK→store→実worker再起動→再開Get／再開UIでも保持された。再起動は `107/113→336/338` および `109/114→429/431` で確認した。一覧の文字列変更と入力モード5値（flag 0〜4）の各変更もSave・Get・store・再開UIで一致し、本ページ固有のSave/Get不具合は観測されなかった（RED不要、最小修正案なし）。
- 他ページへの巻き添えは前ページまでと同内容の既知項目だけだった。無変更OK・チェックOFF runで `校正支援環境依存文字詳細` `101→111`、`シフトスペースキー全角入力` `00101→11111`、`次候補表示までの変換回数` `2→65535`、`推測変換詳細モード` キーなし→`111`、`半角全角候補の自動追加` キーなし→`1111` が再現し、`コメント境界マーク` はGet空に対しSaveが `《》` となった。加えて `辞書引き` の `検索` が空→`する`、`ＡＴＯＫパレット` の `モードボタン表示` が空→`111111`、`インジケータ` が空→`0` となった。これらは本ページの対象外で未修復であり、本ページ固有の新しい破壊は観測されていない（チェックOFF runでページ固有に変化した値は `和英自動モード変更` の `する→しない` のみ）。
- 隔離条件はDockerイメージ `atok-installed-gtk2:resolute`（`sha256:2c82199b…`）上で、`--network=none`、read-only rootfs、`--cap-drop=ALL`、`--security-opt=no-new-privileges`、製品・runtimeの読み取り専用マウント、runごとのfresh private store、コンテナ内Xvfb `:99`＋openbox＋`dbus-run-session` 内の実Fcitx5、純正32bit GTK2 PropertyAuxをインストール済みlauncherから起動した。製品コード・製品設定は変更せず、ホストGUI・ホストHOME・実ユーザーデータは使用していない。全採用runで `real_gui`／`real_le`／`real_fcitx_engine`／`network_none`／`product_readonly`／`fresh_private_store`／`host_display_used=false`／`host_home_used=false` を確認した。
- 制約: Xvfb上の純正GTK2 PropertyAuxによる設定の保存・読み戻し確認であり、実Wayland／KWin／XWaylandや実アプリへの入力効果は未確認である。一覧の `追加`／`削除` は操作せず（純正GUIのSIGSEGV既知問題には触れていない）、sensitiveの確認だけを行った。`変更` ダイアログの入力モード5値は往復確認したが、`追加` ダイアログによる新規行追加は未確認である。既存証跡は上書きせず本項のみ追記し、コード・文書の編集、stage、commitは行っていない（広域削除もなし）。

## 2026-12-11 候補ウィンドウページ「次候補表示までの変換回数」readback修正

- 修正前の隔離実GUI証跡 `/tmp/opencode/defpage/evidence-page17-20261211-1/RESULT.md` を要約する。HEAD `e373d1c`（worker／IPCのsource hashはページ16検証時と同一）の対象ページはnotebook 17/20「候補ウィンドウ」で、GtkSpinButton 1個「候補ウィンドウ表示までに必要な変換回数(N)」（adjustmentは0〜99、初期表示テキスト `-1`）と3組6個のラジオ、ボタン4個を確認した。fresh storeの初期値 `2` に対し、Getは常に `65535` を返し、PropertyAuxは範囲外値のためGUIに `-1` を表示した。`7` を入力してOKするとSave／storeは `7` になるが、再接続Getは再び `65535` で往復しなかった。無操作OKでは表示テキスト `-1` がSaveされ、storeの `2` が `65535` へ破損した。worker再起動後もstoreの `7` は保持されたが、Getは `65535` のままで、壊れているのは読み出し側であった。
- 原因は `aux_get` の `[入力・変換] 次候補表示までの変換回数` にprofileストアのオーバーレイがなく、LEの内部既定値 `65535` をそのまま返していたことである。`dicset_profile_candidate_count()` を追加し、完全一致するsection／keyの正準ASCII 10進数 `0..65535` のみを受理する。`0` は有効な閾値、キー欠損・別section／keyは `1`、空・符号・空白・先頭ゼロ・桁あふれ・非数字は `-1` とし、`-1` では出力引数を変更しない。workerは既存の推測頻度overlayと同じく、GUI／native GUI role、応答整数shape、token、section／key順、重複を検査した後に既存の安全な `read_profile` を使い、該当値だけをUTF-16で置換する。キー欠損時はLE値を保持し、Save経路と他項目は変更していない。割当領域はGet終了時に解放する。
- REDとして親が追加した `tests/unit/test_candidate_count_profile.py` は保持した。追加の `tests/unit/test_candidate_count_worker.c` は境界 `0`／`65535`、有効値、不正値、欠損、別section、通常role、推測頻度・bitmaskとの共存、重複key、応答token／順序／件数／section不一致、storeのmode変更とsymlinkを検査する。既存106-key bulk fixtureにも本キーを追加し、16 bitmask＋3記号＋候補閾値＋頻度が同一Getで共存することを確認した。
- Docker `atok-x3-fcitx5-m32:resolute`（network無効、UID／GID 1000、read-only rootfs、capability全削除、no-new-privileges、repo／IIIMF source read-only、build/unitと/tmpのみtmpfs）で、`test_candidate_count_profile.py` **1/1 PASS**、既存frequency profile **2/2 PASS**、bitmask profile **13/13 PASS**、新規candidate-count worker fixture plainおよびASan／UBSan／LSan **PASS**、106-key bulk fixture plainおよびASan／UBSan／LSan **PASS**、`test_dicset_profile` **PASS**。`sh -n tests/unit/test_readonly_fop.sh` と `git diff --check` も成功した。
- 同じ証跡で、`候補表示拡大倍率` はこのページに目に見えるウィジェットがないにもかかわらず、Getが `100` を返す一方、PropertyAuxのSaveがラジオ「標準」のままでも常に `200` を送り、無操作OKを含む全runでstoreが `100→200` に変わることを確認している。これは本キーの数値オーバーレイとは独立した別系統の挙動で、今回のスコープ外・未解決である。`コメント境界マーク`（Get空→Save `《》`）、`校正支援環境依存文字詳細` `101→111`、`シフトスペースキー全角入力` `00101→11111`、追加11キーなどの既知のSave／Get不一致・他ページ破壊も残存しており、今回の修正では扱っていない。
- 修正後の隔離実GUI確認は親側で行い、結果を次項へ追記する。本項はDocker内の単体・worker fixture結果であり、実Wayland／KWin／XWayland、実Fcitx5・実LE・純正GTK2 GUIでの往復、実アプリへの変換効果を証明しない。既存証跡は上書きせず本項のみ追記し、stage／commitは行っていない。

### 2026-12-11 追記: Get修正後の隔離実GUI再検証

- `/tmp/opencode/defpage/evidence-page17-getfix-20261211-1/RESULT.md` に基づく追記。未commitのGet修正（数値オーバーレイ）をHEAD `e373d1c` からdetachした新規worktreeへ `git apply` してビルドし、先行証跡と同じ隔離Xvfb環境（実Fcitx、実32bit LE、純正GTK2 PropertyAux、network none、製品マウント読取専用、runごとのfresh store、UID／GID 1000）で再検証した。メイン作業ツリーのstage／commitはしていない。A／Bの独立2回ビルドはサイズ641620バイトで、差分はGNU build-idとデバッグパスのみ、`.text`と`.rodata`は一致した。実行workerのSHA-256はAが `8c37e02831e3775dbe56b40b44f8191716fbeecf69fbc6a3acc77f99c221c5f1`、Bが `6be53fe992f07a588c00557c3ff98a72883f610b79c40db0711f65d234cc67f4`。
- fresh storeの初期値 `2` のrunでは、初期表示・Get・storeがすべて `2` で一致し、先行証跡のGUI `-1`／Get `65535` は再現しなかった。無操作OK後もstoreは `2` のまま保持され、再接続後の表示・Getも `2` だった。`7` を入力してOKするとSave／storeが `7` となり、再接続GetとGUI表示も `7`、ラジオ3種（入力／英字／拡大）もGet／store／GUIで一致した。「初期値に戻す」は `2` を表示し、そのままOKするとstore／再接続Get／GUIが `2` だった。実workerを再起動（PID 108/113→406/408）した後もstore／Get／GUIは `7` を保持した。各runで `save_matches_reopen_get`、`save_matches_store_after`、`store_after_matches_reopen`、`initial_get_matches_store_before`、およびラジオのGUI／Get一致がtrueだった。
- `65535` 境界はGUI入力だけに制約がある。スピンへ `65535` を入力すると表示は `65` になり、OK後はSave／store／再接続Get／GUIとも `65` だった。これはGtkSpinButtonの表示幅と `upper=99` によるGUI側の制限で、今回の修正では変わっていない。したがって外部storeに `65535` を置いた場合のGUI表示は、今回のGUI runでは直接確認していない。一方、worker／profile単体では `65535` と `0` を正当値として受理し、`65536`・負数・非数値・先頭ゼロをfail-closedにすることを確認済みである。
- 観測上の注意として、PropertyAuxはGtkAdjustmentの値ではなく表示テキストを差し替えるため、観測JSONの `value_int` は `0` のままになる。生の `value_int` とGetの比較はfalseになるが、表示テキストとGetは一致しており、これは先行証跡と同じ性質で、今回の修正による新しい挙動ではない。
- 別系統の既知影響は残存する。`候補表示拡大倍率` は初期Get／store `100` に対し、ラジオ「標準」のままでもページ17のOKでSave／storeが `200` となり、noop／alt／default_only／retain／境界runのすべてで再現した。`コメント境界マーク`（Get空→Save `《》`）、`校正支援環境依存文字詳細` `101→111`、`シフトスペースキー全角入力` `00101→11111`、空項目への既定値追加も同様に未解決で、今回の修正では扱っていない。
- 本検証はXvfb上のX11 GTK2経路であり、実Wayland／KWin／XWayland、実デスクトップ、実アプリへの入力・変換効果は未確認である。既存証跡は上書きせず本項のみ追記し、stage／commitは行っていない。

### 2026-12-11 追記: `候補表示拡大倍率` 100→200 の原因解析（未実装）

- `/tmp/opencode/defpage/analysis-page17-scale-20261211-1/RESULT.md` に基づく追記。HEAD `e373d1c` と未commitの次候補回数Get修正がある状態で、純正PropertyAuxと実LE schemaを静的に解析した。リポジトリ・既存証跡は変更していない。
- 原因は純正PropertyAuxの `CCandidateSet::GetProperties`（`0x080cd56c`）が `0x080cd6a7` で `movl $0xc8,0x160(%esi)` を実行し、`候補表示拡大倍率` を無条件に200へ書き換えることである。ラジオ「標準／大」の選択結果から算出した値ではなく、旧値が200以外ならラジオの状態にかかわらず200を書き、`SetArrangedPropType(0x4000)` でdirtyを立てる。このため無操作OKでもSaveが走る。ページ17には `候補表示拡大倍率` を編集するウィジェットがなく、ラジオ `0x6b9/0x6ba` は別項目 `候補表示サイズ`（`0x154`）だけを更新する。connectorや実LE、storeの既定値ではない。
- schemaと実測初期値は次のとおり。PropertyAux側schemaはitem id `0x901`、構造体offset `0x160`、codec 0、min `100`、max `2147483647`、default対 `125`。実LE側schemaもdefault `125`、min `100`、max `10000` で、隣の別キー `候補表示一時拡大倍率` のdefaultが `200` である。一方、工場出荷 `.aen` とfresh storeの実測値は `100` で、保存済み `.aen` 358件のページ17 OK前もすべて `100` だった。ページ17 OK後のstoreだけが `200` になる。
- Get側の補正は不可である。Getは実LEの `100` を正しく返しており、PropertyAuxはGetで受け取った `0x160` を「200以外なら200」に上書きする。Getを200に偽装してもSaveは200のままで、GUIに存在しない値を返すことはreadbackの意味を壊す。
- Save側で該当キーだけをstore値へ戻す保持案は技術的には構成できるが、実装していない。対象を `W_AUX_SAVE`、native GUI session、command `0x04200004`、section `入力・変換`、key `候補表示拡大倍率` の完全一致に限定し、storeに有効な10進値がある場合だけ `host_aux_get` へ渡すコピーを差し替える設計である。しかし、`候補表示サイズ` が「大」のときLEが200を要求するか、100／200が候補ウィンドウの実表示にどう影響するかが未確認であり、将来のGUIが編集ウィジェットを追加したり外部ツールが意図的に200を保存した場合に正当な変更を壊す可能性もある。したがって現時点では「純正GUIの既知欠陥」として記録し、値の書換えは行わない。
- 今回の解析は静的逆解析と既存の隔離GUI証跡に基づく。100／200の実表示効果（とくに「大」）は未確認であり、新たなGUI runやconnectorのコード変更は行っていない。ページ17のOKで併発する `コメント境界マーク`、`校正支援環境依存文字詳細`、`シフトスペースキー全角入力`、空項目への既定値追加も別系統の未解決事項である。既存証跡は上書きせず本項のみ追記し、stage／commitは行っていない。

## 2026-12-11 追加する候補ページの隔離実GUI検証

- `/tmp/opencode/defpage/evidence-page18-20261211-1/RESULT.md` に基づく追記。作業開始時HEADは `8cf3947`（`候補表示拡大倍率` の解析記録を含む）で、作業ツリーは検証開始・終了ともクリーンだった。対象は左ツリー13行目「追加する候補」＝notebook 18/20ページ、見出し「 追加する候補の設定を行います」である。使用workerはこのHEADのsourceから独立に2回ビルドし、差分がGNU build-idとデバッグパスの32バイトだけであることを確認した。A `68ac65b6…`（採用）、B `54392517…` で、fcitx5 addon／PropertyAux起動ブリッジはページ17修正検証のartifactsを再利用し、プローブrunで `worker_gui_role=native_propertyaux`、`worker_exit_status=0` を確認した。
- ページはチェック2件と `CCheckListBox` の一覧11行（見出し「追加する半角全角変換候補・後変換候補(C)」、縦スクロールバー付き、model列は `gboolean`／`gchararray`／`gpointer`）で構成され、ラジオ・スピン・コンボ・テキスト入力欄はなかった。チェックは「ユーザー単語に対しても半角全角両候補を表示する(_U)」と「2回目の候補ウィンドウで半角全角両候補を自動追加(_A)」、一覧11行はカタカナ／英字／数字／記号の両候補表示、後変換5種（ひらがな・全角カタカナ・半角カタカナ・全角無変換・半角無変換）、カナ-英字置換2種（全角・半角）である。ボタンは「初期値に戻す(_D)」「OK」「キャンセル」「ヘルプ(_H)」で、OKと初期値のみ動作を確認した。
- UIと `[入力・変換]` キーの対応は、純正 `CAddCandidate::GetProperties`（`0x080cc51c`）と `SetProperties`（`0x080cc340`）の静的解析、および実GUI変更結果との突き合わせで確定した。チェック1=`半角全角候補追加ユーザー単語適用`（enum `しない`／`する`、初期 `しない`）、チェック2=`半角全角候補の自動追加`（4bit、初期 `1111`）。一覧はカタカナ=`半角全角カタカナ候補の追加`（2bit、初期 `00`）、英字=`半角全角英字候補の追加`（`00`）、数字=`半角全角数字候補の追加`（`11`）、記号=`半角全角記号候補の追加`（`11`）、後変換5行=`後変換候補の追加`（5bit、行順 `[ひらがな, 全角カタカナ, 半角カタカナ, 全角無変換, 半角無変換]`、初期 `10000`）、カナ英字2行=`かな英字置換候補の追加`（2bit、初期 `00`）。合計8キーで、bit maskのbit割当は `GetProperties` のストア先offset `0x164`／`0x166`／`0x168`／`0x16a`／`0x16c`／`0x16e`／`0x170` と実測値から確定した。`0x646` のチェックが `0x174` のenumキーに対応する。
- 依存確認run（`dep`）ではチェック2件と一覧11行を順にON/OFFし、各操作前後の値とsensitiveを観測した。チェック操作で他方のチェックや一覧行の値・sensitiveは変化せず、静的解析でも `OnInitDialog`（`0x080ccb7c`）がEnableWindowを切り替えるのは「初期値に戻す」ボタンだけで、チェック→一覧の連動はない。したがって本ページに入力系の親子依存・無効化はなく、13コントロールは常にsensitiveである。
- 往復はfresh storeの初期値から変更し、OK→実workerのプロセス停止・再起動→再接続の順で確認した。`alt` runで8キーすべてを初期値の逆（`1111→0000`、`00→11`、`11→00`、`10000→01111`、`しない→する`）へ変えたところ、Save・OK後store・再開Get・再開store・再開GUIがすべて一致し、`page18_save_matches_reopen_get`、`page18_save_matches_store_after`、`page18_store_after_matches_reopen`、`page18_gui_matches_saved` が真だった。worker再起動はPID 107/112→480/483で確認した。
- `edge` runではチェックを初期のまま、数字・記号をOFF、後変換を「半角カタカナ」だけON、かな英字を「カナ-全角英字」だけONにした。途中ビットだけを立てた `後変換候補の追加=00100` と `かな英字置換候補の追加=10` がSave・store・再開Get・再開GUIへそのまま戻り、行の取り違えはなかった。LEが返す全ビット1の値ではなく、connectorのbitmask overlayがstoreの非対称値をGUIへ渡していることを示す。worker再起動108/113→369/371を挟んでも同じだった。
- `noop` run（無操作OK）は本ページのキー値を初期のまま保った。`default_only`（初期値に戻す→OK）は表示・Save・storeとも初期値で、再開Get・表示も初期値だった。`alt_default`（全項目を逆へ変更→初期値に戻す→OK）は直後に13コントロールすべてが初期値へ戻り、変更値は保存されず、再開Get・表示も初期値だった。全runで `worker_exit_status=0`、ページ同定（ツリー行13／notebook 18／見出し）は一致した。
- fresh storeに `半角全角候補の自動追加` が存在せず、`noop` などのOK後に `1111` として追加された。これは「未設定＝LE既定値 `1111`」の意味であり、欠落自体は破損ではない。初期Getとstoreの比較が偽になるのは、存在しないキーをharnessが単純比較した見かけの不一致である。外部ツールが混在ビット（例 `1010`）を書いた場合は純正GUIがチェックONと表示しOKで `1111` へ正規化するが、今回のfresh storeとGUI操作では混在値を作らないため実害は確認していない（製品側の仕様で、connectorは文字列をそのまま往復させる）。
- 判定として、本ページ固有の新規不具合は検出されず、REDテスト追加やconnector修正は不要である。7つのcodec-3 bitmaskキーは `dicset_profile.c` の `bitmask_items` と `worker/main.c` の `bitmask_key_name()` に登録済みで、`BITMASK_KEY_LIMIT=16` が登録数と一致するため1回の一括Getで全対象を収容できる。enumキー `半角全角候補追加ユーザー単語適用` はbitmask overlayの対象外だが、実LEのGetがstore値を正しく返すため初期 `しない`・変更後 `する`・再起動後 `する` が一致し、overlay追加は不要である。「初期値に戻す」は純正 `CAddCandidate::OnButtonDefault`（`0x080cc8ec`）が `SetDefault(0x8000,1)` を呼ぶ製品側の動作で、connectorの関与はなく保存値も既定値で正しい。
- ページ外の既知影響は残存・未修復・スコープ外である。OKは表示中ページだけでなくGUIが保持する他ページ値も含むSaveを送るため、fresh storeは113キーから124キーへ増え、全runで `シフトスペースキー全角入力` `00101→11111`、`校正支援環境依存文字詳細` `101→111` の値変更と、`ATOKメニュー表示`、`スペースキー／シフトスペースキー全角入力トグル`、`修復候補の使用`、`同音語用例の表示`、`同音語用例の遅延表示`、`推測変換詳細モード`、`校正支援謙譲語と尊敬語の混同`、`確定アンドゥバックスペース送信`、`確定文節の訂正`、`解説表示` の追加10キーが再現した。ページ固有の `半角全角候補の自動追加` の追加を加えると従来証跡と同じ「11キー追加」になる。`コメント境界マーク` はSave `《》` に対しGetが空で、Save/Get不一致はこの1件のみだった。ページ17で問題になった `候補表示拡大倍率` の100→200と `次候補表示までの変換回数` の2→65535は、本ページのOKでは発生しなかった（Save・storeとも `100`／`2`）。ページ18のGetがこれらのキーを触らないためである。これら2キーをbitmask overlayへ追加する最小案はRESULT.mdに参考として記されているが、表示ページ・既定値・共有可否が未確認のため今回は変更していない。
- 隔離条件はXvfb 1280x900上の実Fcitxエンジン・実32bit LE・純正32bit GTK2 PropertyAuxで、`network=none`、製品マウント読み取り専用、runごとのfresh private store、UID／GID 1000:1000、ホストGUI・HOME・実ユーザーデータ非使用である。全runで `real_gui`／`real_le`／`real_fcitx_engine`／`network_none`／`product_readonly`／`fresh_private_store`／`host_display_used=false`／`host_home_used=false` を確認した。
- 制約: 設定値の保存・読み戻し・GUI表示のみを確認し、実表示フォントや候補ウィンドウの見た目は評価していない。「キャンセル」は今回操作しておらず（保存せず閉じる経路と想定されるが未確認）、「ヘルプ」は外部ブラウザ起動のためスコープ外とした。Xvfb上のX11 GTK2経路であり、実Wayland／KWin／XWayland、実デスクトップ、実アプリへの入力・変換効果は未確認で、本検証を実デスクトップ入力確認とは扱わない。既存証跡は上書きせず本項のみ追記し、コード・文書の編集、stage、commitは行っていない。

## 2026-12-12 ヘルプページの隔離実GUI検証

- `/tmp/opencode/defpage/evidence-page19-20261211-1/RESULT.md` に基づく追記。作業開始時HEADは `81f31e3`（前ページまでのREPORT追記のみで、検証対象ソースはページ18検証時と同一）で、`src/worker/main.c` は `57a90bf938a7f61f57095423498e4f58990c9d5e377316d7226a1187e35b66d1`、`src/ipc/dicset_profile.c` は `ddb02752622d636bf20efb24672aeea8f4aa542874f078c6a0624de1799ccbb7`、`dicset_profile.h` は `20710e7f470f0cec48e6c295ddb13795294b81416114fcb2b64506441f5b4d5f`。使用workerはページ18で独立2回ビルドしたA成果物 `68ac65b6…` を再利用し（B `54392517…` との差がbuild-idとデバッグパスのみであることはページ18で確認済み）、fcitx5 addonとPropertyAux起動ブリッジ（`libiiimcf.so.3`／`libiiimp.so.1`／`propertyaux-launcher`）もページ17修正検証のartifactsを再利用した。対象は左ツリー14行目（0起点）「ヘルプ」＝notebook 19/20ページ、見出し「 ヘルプの設定を行います」である。
- ページ上のコントロールは、チェックボックス1個「ATOKパレットなどのボタンでツールチップを表示する(_T)」とテキスト入力1個「ブラウザ(_N)」、ボタン「参照(_S)...」「初期値に戻す(_D)」「OK」「キャンセル」「ヘルプ(_H)」のみで、見出し・ラベルのみの行は「設定項目(Y)」「 ヘルプの設定を行います」「ヘルプブラウザ設定」だった。ラジオ・スピン・コンボ・チェックリスト・ページ内容のツリーはなく（`radios=[]`／`spins=[]`／`lists=[]`／`combos=[]`）、左側の「設定項目」ツリーは共通ナビゲーションである。
- チェックとブラウザの値は、チェックON=`する`、OFF=`しない`、ブラウザ初期値=`/usr/bin/firefox`（sensitive、editable）で、fresh store（113キー）の初期値と初期Getが一致した（`page19_initial_get_matches_store_before=true`）。キー対応は純正 `CHelpConf` の `SetProperties`（`0x080cfb1c`）／`GetProperties`（`0x080cfb9c`）とschemaの突き合わせで確定し、チェック=`[入力・変換] 基本UIのツールヒント表示`（schema id `0xa28`、offset 388、幅2、codec 2、enum `しない`／`する`、初期値 `する`）、ブラウザ=`[入力・変換] ヘルプブラウザ`（id `0xa29`、offset 392、幅4、codec 4、パス文字列、初期値 `/usr/bin/firefox`）である。`create_sheet`（`0x0809f6cc`）がシート `0x9c55` を `CHelpConf` へ割り当て、`SetProperties` は `[prop+0x184]` を `CheckDlgButton(0x9c56)`、`[prop+0x188]` を `SetDlgItemText(0x9c59)` へ渡す。`GetProperties` は `IsDlgButtonChecked(0x9c56)` と `GetDlgItemText(0x9c59, 0x105)` を書き戻し、`OnInitDialog`（`0x080cfca8`）がentryの `LimitText(0x104)` と「初期値に戻す」ボタン `0x43f` のEnable制御を行う。
- 依存確認（`dep` run）ではチェックをOFF→ONし、各操作直後のチェック・entry・ラジオ・リストを観測した。OFF直後はチェック `active=false, sensitive=true`、ON直後は `active=true` で、いずれもentryの `text=/usr/bin/firefox, sensitive=true, editable=true` と他コントロールのsensitiveは変化しなかった。静的解析でも `OnInitDialog` がEnable制御するのは「初期値に戻す」だけで、チェック→entryのEnableWindow連動はない。したがって本ページに入力系の親子依存・無効化はない。「初期値に戻す」は初期状態・変更後・復元後のいずれのサンプルでもsensitive=trueだった（本fresh storeでは無効化されなかった）。
- 往復はfresh storeの初期値から変更し、OK→実workerのプロセス停止・再起動→再接続の順で確認した。`alt` run（チェックOFF、ブラウザ `/usr/bin/xdg-open`）と `edge` run（チェックONのまま、ブラウザ `/usr/bin/x-www-browser`）のいずれも、Save・OK後store・再開Get・再開store・再開GUIが一致し、`page19_save_matches_reopen_get`／`page19_save_matches_store_after`／`page19_store_after_matches_reopen`／`page19_gui_matches_saved` がすべて真だった。worker再起動は `alt` がPID 107/113→484/486、`edge` が107/113→454/456で確認した（`restart_confirmed=true`）。`edge` のページキー差分は `ヘルプブラウザ` 1件だけで、チェック値は巻き添えで変化しなかった。
- 無操作OK（`noop`）、初期状態で「初期値に戻す」→OK（`default_only`）、変更→「初期値に戻す」→OK→再開（`alt_default`）のいずれも、直後・Save・store・再開Get・再開表示が初期値（`する`／`/usr/bin/firefox`）で一致し、`alt_default` の変更値は保存されなかった（`page19_default_restored_initial=true`、`page19_default_then_ok_reopen_matches_initial=true`）。全runで `worker_exit_status=0`、ページ同定（ツリー行14／notebook 19／見出し）は一致した（`page19_identity_match=true`）。
- `コメント境界マーク` は本ページに属さない。当ページのGUIサンプルに `コメント`／`《`／`》` を含むチェック・ラジオ・ボタン・ラベルは1つも無く（`page19_comment_boundary_widget_labels_on_page=[]`、noop／alt／alt_default／default_only／edgeの5 run）、本ページの変更・無変更OKを通じてstore値は `《》` のまま変化しなかった。Save payloadにはGUI全体のスナップショットとして `《》` が含まれる一方でGetが空を返す不一致は残存する（`page19_comment_boundary_save_get_matches=false`）。静的解析ではこの値は `CCommentSet`（シート `0x300`「コメント形式」）がラジオ `0x656`–`0x65b` の選択状態を `[prop+0x44]` へ `strcpy` し、`SetArrangedPropType(0x20000)` を設定する系統で、プリセット配列 `0x14a530` に `《》` 等を含む。したがって別コメント形式ページ側の既知事項として引き続き不一致のままであり、本ページのREDテストや修正対象には含めていない。
- ページ外の既知影響は残存・未修復・スコープ外である。OKは表示中ページだけでなくGUIが保持する他ページ値も含むSaveを送るため、fresh storeは113キーから124キーへ増え（削除0件）、全runで `シフトスペースキー全角入力` `00101→11111`、`校正支援環境依存文字詳細` `101→111` の値変更2件と、`ATOKメニュー表示`、`スペースキー／シフトスペースキー全角入力トグル`、`修復候補の使用`、`半角全角候補の自動追加`、`同音語用例の表示`、`同音語用例の遅延表示`、`推測変換詳細モード`、`校正支援謙譲語と尊敬語の混同`、`確定アンドゥバックスペース送信`、`確定文節の訂正`、`解説表示` の追加11キーが再現した。Save/Get不一致として記録されたのは `コメント境界マーク` 1件のみで、本ページ2キーには不一致がなかった。
- 判定として、本ページ固有の新規不具合は検出されず、REDテスト追加やconnector修正は不要である。2キーはschema（`g_InputCnvProfItem` の `0xa28`／`0xa29`）に登録済みで、enumとstringの標準codecによりSave・Get・storeが一致するため、bitmask overlayや特別な型変換は要らない。「初期値に戻す」は純正 `CHelpConf::OnButtonDefault`（`0x080cfe7c`）が `SetDefault` 後に `Cmcnf` の既定ブラウザを `strcpy` し、直後の再描画でチェックON・`/usr/bin/firefox` へ戻る製品側の動作で、connectorの関与はなく保存値も既定値で正しい。純正 `XWindowProc`（`0x080cff40`）の分岐も参照ボタン `0x9c5a` と初期値ボタン `0x43f` に一致する。
- 実行一覧: `probe`=`run-page19-probe-20261211-1`（ページ同定・ウィジェット・初期Get／store）、`dep`=`run-page19-dep-20261211-7`（チェックOFF/ONの依存とentry不変）、`noop`=`run-page19-noop-20261211-1`、`alt`=`run-page19-alt-20261211-1`、`alt_default`=`run-page19-alt-default-20261211-1`、`default_only`=`run-page19-default-only-20261211-1`、`edge`=`run-page19-edge-20261211-1`。ハーネスは `/tmp/opencode/defpage/page19-harness-20261211-1/run_page19_default.py`。主要スクリーンショットは `page19-initial.png`、`page19-modified.png`、`page19-after-default.png`、`page19-after-ok.png`、`page19-after-reopen.png`、`gui-window.png`。
- 隔離条件はイメージ `atok-installed-gtk2:resolute`（`sha256:2c82199b…`）上のXvfb 1280x900で、実Fcitxエンジン・実32bit LE・純正32bit GTK2 PropertyAuxを使用し、`network=none`、製品マウント読み取り専用、runごとのfresh private store、UID／GID 1000:1000、ホストGUI・HOME・実ユーザーデータ非使用である。全runで `real_gui`／`real_le`／`real_fcitx_engine`／`network_none`／`product_readonly`／`fresh_private_store`／`host_display_used=false`／`host_home_used=false`／`worker_gui_role=native_propertyaux`／`worker_exit_status=0` を確認した。
- 制約: 「参照(_S)...」のファイル選択ダイアログは今回操作しておらず、参照ボタンのハンドラ `0x9c5a` を静的解析で確認しただけである。「キャンセル」「ヘルプ(_H)」も未操作で、ページ18と同じスコープとした。Xvfb上のX11 GTK2経路であり、実Wayland／KWin／XWayland、実デスクトップ、実アプリへの入力・変換効果は未確認で、本検証を実デスクトップ入力確認とは扱わない。ハーネス上は左ツリーの初期フォーカスがツリー外にありEndキーでは移動しないため、`focus_page19` が座標クリックへフォールバックして行14を選択した（製品の不具合ではなく観測手順の都合）。また `sample_state` は「チェックまたはentryを持つサンプル」を要求し、native entryプロセスのサンプルと取り違えないようにした。証跡ディレクトリはすべて新規作成で、既存証跡・保存済みREPORTは上書きしていない。コード・文書の編集、stage、commitは行っていない。

## 2026-12-12 校正支援ページの隔離実GUI検証（先頭ページ・3モード）

- `/tmp/opencode/defpage/evidence-kousei1-20261212-1/RESULT.md` に基づく追記。作業開始時HEADは `8f934db413994a939066c4c5cf1831146ab12ca2`（「Document help settings verification」＝ヘルプページのREPORT追記）で、worker／IPCのsource hashはページ18・19検証時と同一（`src/worker/main.c` `57a90bf938a7f61f57095423498e4f58990c9d5e377316d7226a1187e35b66d1`、`src/ipc/dicset_profile.c` `ddb02752622d636bf20efb24672aeea8f4aa542874f078c6a0624de1799ccbb7`、`dicset_profile.h` `20710e7f470f0cec48e6c295ddb13795294b81416114fcb2b64506441f5b4d5f`）。使用workerはページ18のA成果物 `68ac65b6037d3117a9b08b05a660f98d389f3a6b52632fd0699f51a6b13051e4`、fcitx5 addonは `56483d32e2425a1edb6d02d8e482bbd41c19a7f8cb32527ee2ca569e7545746e`、イメージは `atok-installed-gtk2:resolute`（`sha256:2c82199b…`）を再利用した。検証開始・終了とも作業ツリーはクリーンで、コード・文書の編集、stage、commitは行っていない。
- 対象は外側タブ3番目「校正支援」（observer の外側 notebook は `page=2`）の左ツリー行0（0起点）「校正支援」＝内側 notebook `0/6`、見出し「 校正支援機能の設定を行います」である。校正支援シートの左ツリーは6行（校正支援・誤りチェック・表現の洗練・用語・用例・環境依存文字・印刷標準字体）で、今回の対象は先頭行だけである。同定は外側タブの座標クリックと、observer の `model_rows[0][0]="校正支援"`、内側 notebook `page=0/pages=6`、見出しの同時確認、および純正ヘルプ `apr_d_pr1_8_kosei_support_dindex.html` のツリー順との一致による。
- ページ本体のコントロールは `GtkOptionMenu` 1個「校正支援モード(V)」、説明ラベル3行、ボタン「初期値に戻す(_D)」「OK」「キャンセル」「ヘルプ(_H)」のみで、チェックボックス・ラジオ・スピン・リスト・テキスト入力欄・ツリーは無い。OptionMenuの表示項目は「指摘しない」「指摘する」「指摘する（強）」で、初期選択は「指摘する」（項目index 1）。observerは `GtkOptionMenu` を `GtkButton` として報告するため `buttons` に現在の表示文字列で現れる（`combos=[]`）。説明ラベルは「※校正支援の詳細を設定するには、左側の［設定項目］から」「　［誤りチェック］［表現の洗練］［用語・用例］［環境依存文字］」「　［印刷標準字体］のいずれかを選択してください。」の3行である。
- キー対応は純正 `CMeddlerSet` の `SetProperties`（`0x080d8c84`）／`GetProperties`（`0x080d8b18`）とschemaの突き合わせで確定した。キーは `[入力・変換] 校正支援`（schema id `0x44c`、offset 196、幅2、codec 2）で、保存値は `しない`／`する`／`する(強)`、初期値は `する`。表示文字列と保存値が異なるのは純正 `InitProofModeList`（`0x080d8870`）がitem data 0/1/2へ表示文字列を登録するためで、connector側で表示名を変換する必要はない。`GetProperties` は現在項目のdataを `[prop+0xc4]` へ書き、値が変わったときだけ `SetArrangedPropType(0x20001e0)` を立てる。`SetProperties` は `[prop+0xc4]` を読んで `CKouseiMode::SetOrgMode(0, value)` とcombo再設定、`OnCheckEnablemeddler` を行う。
- 依存確認（`dep` run `run-kousei1-dep-20261212-3`）では `指摘しない`→`指摘する`→`指摘する（強）`→`指摘する` の順に切り替えた。説明ラベル3行はモード1 `指摘する` のときだけ sensitive=true、モード0と2では false になった。OptionMenu自体、「初期値に戻す」、OK、キャンセル、ヘルプは全モードで sensitive=true のままである。これは純正 `OnCheckEnablemeddler` の `GetProofModeFromList(); decl; jne` 経路（モード==1だけ `EnableWindow(...,1)`）と一致する製品挙動であり、connectorの不具合ではない。モード2で無効になる非対称が意図された仕様かは純正ヘルプに明示が無く未確認で、今回のスコープでは修正しない。
- 往復はfresh storeの初期値から変更し、OK→実workerのプロセス停止・再起動→再接続の順で確認した。`alt` run（`指摘しない`）はSave／OK後store／再開Get／再開storeとも `しない` で、worker再起動はPID 107/113→445/447。`edge` run（`指摘する（強）`）はすべて `する(強)` で、再起動は107/113→457/459（いずれも `restart_confirmed=true`）。変更直後のGUIはそれぞれ「指摘しない」「指摘する（強）」で説明ラベル3行は sensitive=false、OK後も同じだった。
- 無操作OK（`noop`=`run-kousei1-noop-20261212-2`）、初期状態で「初期値に戻す」→OK（`default_only`）、変更→「初期値に戻す」→OK→再開（`alt_default`）のいずれも、直後・Save・store・再開Get・再開UIが初期値 `する`（表示「指摘する」）で一致した（`page19_default_restored_initial=true`、`page19_default_then_ok_reopen_matches_initial=true`）。`alt_default` の変更値 `しない` は保存されず、「初期値に戻す」で説明ラベル sensitive も true へ戻った。probe runでは初期Get・fresh storeが `する`、GUIが「指摘する」、説明ラベル3行 sensitive=true、左ツリー6行・内側 notebook 0/6・見出し一致を確認した。ハーネスはページ19から流用したためboolean名は `page19_*` のままである。
- 全採用run（noop-2／alt／edge／default_only／alt_default-2）で本ページキー `校正支援` について `page19_identity_match`、`page19_save_matches_reopen_get`、`page19_save_matches_store_after`、`page19_store_after_matches_reopen`、`page19_initial_get_matches_store_before`、`page19_gui_matches_saved` がすべて真だった。`worker_exit_status=0`、`worker_gui_role=native_propertyaux`。
- ページ外の既知影響（全runで再現・未修復・スコープ外）: OKは表示中ページだけでなくGUIが保持する他ページ値も含むSaveを送るためfresh storeは113キーから124キーへ増え（削除0件）、`シフトスペースキー全角入力` `00101→11111` の値変更と、`ATOKメニュー表示`、`スペースキー／シフトスペースキー全角入力トグル`、`修復候補の使用`、`半角全角候補の自動追加`、`同音語用例の表示`、`同音語用例の遅延表示`、`推測変換詳細モード`、`校正支援謙譲語と尊敬語の混同`、`確定アンドゥバックスペース送信`、`確定文節の訂正`、`解説表示` の追加11キーが再現した。`コメント境界マーク` はSave `《》`／Get空の不一致が残る（`CCommentSet`、シート `0x300` の別系統）。
- `校正支援環境依存文字詳細` はnoop-2／alt／edgeで `101→111` に変化した。default_only／alt_default-2ではSaveが `101` のままでstoreも `101` だったが、再開Getが `111` を返し、Save/Get不一致として観測された。これはcodec-3 bitmask overlayの対象外キーに関する既知の読み戻し欠落であり、本ページ `校正支援` の値ではない。修正する場合はページ18のRESULTに記録された `dicset_profile.c` の `bitmask_items` と `worker/main.c` の `bitmask_key_name()`、`BITMASK_KEY_LIMIT` 拡張と同じ系統であり、本ページのREDには混在させない。
- 判定として、本ページ固有の新規不具合は検出されず、REDテスト追加やconnector修正は不要である。`校正支援` はschema（`g_InputCnvProfItem` の `0x44c`）に登録済みで、標準enum codecによりSave・Get・storeが一致するためbitmask overlayや特別な型変換は要らない。「初期値に戻す」は純正 `OnButtonDefault`（`0x080d87a4`）の `SetDefault(0x20001e0,1)` と再描画で既定「指摘する」に戻る製品側の動作で、connectorの関与はなく保存値も既定値で正しい。無操作OK・初期値のみOKでも値は初期値のまま保たれ、ページ内の他コントロールへの巻き添え変化は無い。将来の回帰防止として、fresh storeの `する` がGUIで「指摘する」と表示されること、`指摘しない`／`指摘する（強）` のOK後に再開Getが `しない`／`する(強)` になること、モード0/2で説明ラベル3行が insensitive・モード1で sensitive になることの3点を固定テスト化できるが、今回は未実装である。
- 実行一覧: `probe`=`run-kousei1-probe-20261212-1`、`dep`=`run-kousei1-dep-20261212-3`、`noop`=`run-kousei1-noop-20261212-2`、`alt`=`run-kousei1-alt-20261212-1`、`edge`=`run-kousei1-edge-20261212-1`、`default_only`=`run-kousei1-default-only-20261212-1`、`alt_default`=`run-kousei1-alt-default-20261212-2`。ハーネスは `/tmp/opencode/defpage/kousei1-harness-20261212-1/run_kousei1_default.py`。ハーネス修正前の `noop-1`、`alt-default-1`、`dep-1/2` は最終判定に使っていない。主要スクリーンショットは各runの `screens/` 配下 `page19-initial.png`、`page19-modified.png`、`page19-after-default.png`、`page19-after-ok.png`、`page19-after-reopen.png`、`gui-window.png`。
- 隔離条件はXvfb 1280x900上の実Fcitxエンジン・実32bit LE・純正32bit GTK2 PropertyAuxで、`network=none`、製品マウント読み取り専用、runごとのfresh private store、`host_display_used=false`、`host_home_used=false` である。全runで `real_gui`／`real_le`／`real_fcitx_engine`／`network_none`／`product_readonly`／`fresh_private_store` を確認した。run後の `/tmp/opencode/installed-gtk2-*` 作業領域は削除し、既存の証跡・成果物は削除していない。
- 制約: Xvfb上のX11 GTK2 PropertyAux経路であり、実Wayland／KWin／XWayland、実デスクトップ、実アプリへの入力・変換効果は未確認で、本検証を実デスクトップ入力確認とは扱わない。「キャンセル」「ヘルプ」は未操作で、ヘルプは外部ブラウザ起動のためスコープ外とした。参照ファイル選択等のダイアログも無い。ページ外の既知破壊・Save/Get不一致は未修復で、本ページ固有の新しい破壊は観測されていない。既存証跡は上書きせず本項のみ追記し、コード・文書の編集、stage、commitは行っていない。

## 2026-12-12 校正支援シート「誤りチェック」ページの隔離実GUI検証

- `/tmp/opencode/defpage/evidence-kousei2-20261212-1/RESULT.md` に基づく追記。作業開始時HEADは `b3e1621`（「Document proofreading mode settings verification」＝校正支援先頭ページのREPORT追記）で、worker／IPCのsource hashはページ18・19・校正支援先頭ページの検証時と同一のままである。使用成果物も同一で、worker `68ac65b6037d3117a9b08b05a660f98d389f3a6b52632fd0699f51a6b13051e4`、addon `56483d32e2425a1edb6d02d8e482bbd41c19a7f8cb32527ee2ca569e7545746e`、observer `0c7e2095550be00541723cb19da658b610e60d261223421ca7cbf58c85d52ede`、ハーネス `27099d81e0d45ed1790ed73c1ae3a866ecfde085c6cc0299e66b8b6c2164c897`（`run_kousei2_default.py`）。検証開始・終了とも作業ツリーはクリーンで、コード・文書の編集、stage、commitは行っていない。
- 対象は外側タブ3番目「校正支援」（外側index 2）の左ツリー行1「誤りチェック」＝内側notebook `1/6`、見出し「 誤りチェックに関する校正支援の設定を行います」である。校正支援シートの内側ツリーは6ページあり、先頭ページ（`0/6`）の次のページとなる。
- ページ上のコントロールは、チェックボックス5個「二重敬語を指摘する」「謙譲語と尊敬語の混同を指摘する」「慣用句・ことわざの誤りを指摘する」「読み・仮名遣いの誤りを指摘する」「直前に確定した同音語の誤りを指摘する」、ラジオ2組（ら抜き表現・さ入れ表現がいずれも `しない`／`指摘する`／`訂正する`）、共有モードの `GtkOptionMenu` 1個「校正支援モード(V)」、ボタン「初期値に戻す(_D)」「OK」「キャンセル」「ヘルプ(_H)」である。
- キー対応は純正 `CMeddlerMissSet` の `GetProperties`（`0x080d73c8`）／`SetProperties`（`0x080d7828`）とschemaの突き合わせ、および実GUI操作で確定した。`[入力・変換]` の `校正支援`（offset `0xc4`、幅2）が共有モード、`校正支援ら抜き表現`（`0xc6`）、`校正支援さ入れ表現`（`0xcc`）、`校正支援敬語`（`0xce`）、`校正支援謙譲語と尊敬語の混同`（`0xd0`）、`校正支援誤用`（`0xc8`）、`校正支援仮名遣い`（`0xca`）、`確定文節の訂正`（`0xa8`）の計8キーで、いずれもcodec 2の文字列である。`確定文節の訂正` は幅4だがbitmaskではなく、実測でも `する`／`しない` の2値だけを保存し、隣接キーへの影響は無かった。
- 初期状態はfresh store 113キーで、GUIは `校正支援モード=指摘する`、ら抜き・さ入れとも `指摘する`、5チェックすべてON、全コントロール sensitive=true だった（`page19-initial.png`）。6キー（`校正支援`、ら抜き、さ入れ、`校正支援敬語`、`校正支援誤用`、`校正支援仮名遣い`）は初期Getとstoreが完全一致した。
- `校正支援謙譲語と尊敬語の混同` と `確定文節の訂正` はfactory `.aen` に存在せず、storeにキーが無いため、この2キーだけ初期Getが空文字・storeが「キー無し」となる。集約boolean `page19_initial_get_matches_store_before=false` は、存在しないキーをハーネスが単純比較した見かけの不一致である（ページ18の `半角全角候補の自動追加` と同じ性質）。値の破損やconnectorの読み戻し欠落ではなく、GUIは製品既定どおり両チェックをONで表示し、初回OKで `する` として具体化される。
- 依存確認（`run-kousei2-dep-20261212-1`、保存なし）では、5チェックを個別にOFF→ONし、各操作で変化したのは対象チェックだけで、他のチェック・ラジオ・モードへの付随変化は無かった。ら抜き表現は `しない`→`指摘する`→`訂正する`→`指摘する`、さ入れ表現も同じ循環で、変化したのは同一グループ内の選択だけ、両グループは独立、排他選択も正しかった。チェック値はラジオ操作で不変で、操作後は初期状態へ完全復帰した（`kousei2_dependency_restored == kousei2_dependency_initial`）。
- 共有 `校正支援モード` との連動は、モード0「指摘しない」で5チェックがすべてOFF表示・両ラジオが `しない` 表示・全コントロール sensitive=false、モード2「指摘する（強）」でチェックON表示・ラジオ `指摘する` 表示・全 sensitive=false、モード1「指摘する」だけが全 sensitive=true だった。これは純正 `CMeddlerMissSet::OnCheckEnablemeddler`（`0x080d6fe4`）の製品挙動であり、connector側の分岐ではない。モード1へ戻すと初期状態と完全一致した。
- 往復はfresh storeの初期値から変更し、Save・OK後store・再開Get・再開store・再開GUIの一致を確認した。全runで `page19_identity_match`、`page19_save_matches_reopen_get`、`page19_save_matches_store_after`、`page19_store_after_matches_reopen`、`page19_gui_matches_saved` が真だった。
- 無操作OK（`run-kousei2-noop-20261212-1`）は全キー既定のまま保存され、再開GUIも初期状態と一致した。非既定値（`run-kousei2-alt-20261212-1`、worker再起動PID 109/114→585/587）では8キーすべてを非既定（`校正支援=する`、ら抜き=`しない`、さ入れ=`する(訂正)`、敬語=`しない`、謙譲語=`しない`、誤用=`しない`、仮名遣い=`しない`、`確定文節の訂正=しない`）としてSave・OK後store・再開Get・再開storeが一致した。
- 部分設定（`run-kousei2-retain-20261212-1`、worker再起動108/113→500/502）は全チェックを同じ値にせず、ら抜き=`する(訂正)`、さ入れ=`する(指摘)`、二重敬語=`しない`、謙譲語=`する`、慣用句=`しない`、読み=`する`、同音語=`しない` の非対称とし、Save・OK後store・再開Get・再開store・再開GUI（`page19-reopen.png`）が一致した。行やキーの取り違えは現れず、`確定文節の訂正` をOFFにしても他のチェック・ラジオの値は変化しなかった。
- 境界（`run-kousei2-edge-20261212-1`、worker再起動109/114→449/451）はチェック既定のまま、ら抜き=`訂正する`、さ入れ=`しない` とし、Save・store・再開Get・再開GUIとも一致、他キーへの影響は無かった。
- 「初期値に戻す」は2通り確認した。`run-kousei2-default-only-20261212-1` は未変更のまま初期化→OKで、`page19_default_restored_initial=true`、`page19_default_then_ok_reopen_matches_initial=true`、保存値は全キー既定。`run-kousei2-alt-default-20261212-1` は全チェックOFF・ら抜き=`しない`・さ入れ=`訂正する` へ変更後、「初期値に戻す」で9コントロールが初期表示へ戻り（`page19_default_changed` 9件）、OK後のSave・store・再開Get・再開GUIは全キー既定で、変更値は保存されなかった。
- 本ページの8キーには、`コメント境界マーク` のようなSave/Get不一致は無い。`確定文節の訂正` の幅4もcodec 2の文字列を格納するだけで正常に往復した。
- ページ外の既知影響は全runで再現し、未修復・スコープ外である。OKは表示中ページだけでなくGUIが保持する他ページ値も含むSaveを送るため、fresh storeは113キーから11キー増・削除0件となり、`シフトスペースキー全角入力` `00101→11111`、`校正支援環境依存文字詳細` `101→111` の値変更が起きた。追加は `ATOKメニュー表示`、`スペースキー／シフトスペースキー全角入力トグル`、`修復候補の使用`、`半角全角候補の自動追加`、`同音語用例の表示`、`同音語用例の遅延表示`、`推測変換詳細モード`、`確定アンドゥバックスペース送信`、`解説表示` の9キーと、本ページ固有の `校正支援謙譲語と尊敬語の混同`・`確定文節の訂正` の2キーで、合計11キーである。`コメント境界マーク` はSave `《》`／再開Get空の既知不一致が残る（`CCommentSet`、シート `0x300` の別系統）。`候補表示拡大倍率` は `100`、`次候補表示までの変換回数` も `2` のままで、ページ17で問題になった変化は本ページのOKでは発生しなかった。
- 判定として、本ページ固有の新規不具合は検出されず、connectorのREDテスト追加・修正は不要である。8キーはいずれもschema登録済みの標準codec-2キーで、特別な型変換やoverlayは要らない。ラジオ2組・チェック5個・共有モードの連動は純正 `CMeddlerMissSet` の実装どおりで、connectorは値をそのまま往復させている。モード0/2でコントロールが無効化されるのは製品仕様であり、connectorの関与は無い。「初期値に戻す」は純正 `OnButtonDefault`（`0x080d718c`）の `SetDefault(0x20001e0, 1)` と再描画で既定へ戻り、保存値も既定値で正しい。
- 将来の回帰防止として、次の3点を固定テスト化できる（今回は未実装）。fresh storeでGUIが全チェックON・両ラジオ `指摘する` を表示し、OK後に `校正支援敬語`・`校正支援謙譲語と尊敬語の混同`・`校正支援誤用`・`校正支援仮名遣い`・`確定文節の訂正` が `する` として保存されること。非対称値（ら抜き`する(訂正)`、さ入れ`しない`、二重敬語OFF、謙譲語ON、慣用句OFF、読みON、同音語OFF）がSave・store・再開Get・再開GUIで一致すること。モード0/2で全コントロールが sensitive=false、モード1で true になり、モード1へ戻すと初期状態へ復帰すること。
- 初期Getが空になる2キーを変える場合は、factory `.aen` への既定値追加または読み取り時default overlayという別系統の変更になり、本ページのREDとは分離する。ページ外の `校正支援環境依存文字詳細` `101→111` を直す場合も、ページ18のRESULTに記録されたcodec-3 bitmask overlay追加案（`dicset_profile.c` の `bitmask_items`、`worker/main.c` の `bitmask_key_name()`、`BITMASK_KEY_LIMIT` 拡張）と同じ系統で、本ページのREDには混在させない。
- 実行一覧: `probe`=`run-kousei2-probe-20261212-4`、`dep`=`run-kousei2-dep-20261212-1`、`noop`=`run-kousei2-noop-20261212-1`、`alt`=`run-kousei2-alt-20261212-1`、`edge`=`run-kousei2-edge-20261212-1`、`retain`=`run-kousei2-retain-20261212-1`、`default_only`=`run-kousei2-default-only-20261212-1`、`alt_default`=`run-kousei2-alt-default-20261212-1`。主要スクリーンショットは `page19-initial.png`、`page19-modified.png`、`page19-after-default.png`、`page19-after-ok.png`、`page19-after-reopen.png`、`page19-reopen.png`、`gui-window.png`。ハーネスは `/tmp/opencode/defpage/kousei2-harness-20261212-1/run_kousei2_default.py`（ページ19から流用したためboolean名は `page19_*` のまま）。
- 隔離条件はイメージ `atok-installed-gtk2:resolute` 上のXvfbで、実Fcitxエンジン・実32bit LE・純正32bit GTK2 PropertyAuxを使用し、コンテナは `--network=none`、`--read-only`、`--cap-drop=ALL`、`--security-opt=no-new-privileges`、`--pids-limit=128`、`--memory=1g`、製品マウント読み取り専用、runごとのfresh private store、UID／GID 1000:1000で起動した。全runで `real_gui`／`real_le`／`real_fcitx_engine`／`network_none`／`product_readonly`／`fresh_private_store`／`host_display_used=false`／`host_home_used=false`／`worker_gui_role=native_propertyaux`／`worker_exit_status=0`／`fresh_store_absent_before_runtime=true` を確認した。
- 制約: Xvfb上のX11 GTK2 PropertyAux経路であり、実Wayland／KWin／XWayland、実デスクトップ、実アプリへの入力・変換効果は未確認で、本検証を実デスクトップ入力確認とは扱わない。ページ外の既知破壊・Save/Get不一致、および初期Getが空の2キーは未修復で本ページのスコープ外である。証跡ディレクトリはすべて新規作成で、既存証跡・保存済みREPORTは上書きしていない。コード・文書の編集、stage、commitは行っていない。

## 2026-12-12 校正支援「表現の洗練」ページの修正前実測と `校正支援助詞連続` readback修正

- `/tmp/opencode/defpage/evidence-kousei3-20261212-1/RESULT.md` に基づく追記。修正前実測の作業開始時HEADは `cf51055`（「Document proofreading error checks verification」）で、作業ツリーは未コミット変更が無かった。対象は外側タブ `校正支援` の6ページ中3番目（index 2）の左ツリー行2 `表現の洗練`＝内側notebook `2/6`、見出し ` 表現の洗練に関する校正支援の設定を行います` である。ページ上のコントロールは `校正支援モード`（共有 `GtkOptionMenu`、3値）とチェック7個・ラジオ4個（文体の統一）だけで、スピン・エントリ・`GtkComboBox` は無い。
- 修正前実測では、本ページの6キーのうち `校正支援`、`校正支援文体の統一`、`校正支援修飾関係`、`校正支援否定表現`、`校正支援くだけた表現` の5キーは、Save・OK後store・再開Get・再開store・再開GUIのすべてで一致した。`校正支援助詞連続`（幅4、初期 `1111`）だけが、Saveとstoreは正しい（`0000`／`1010`）のに、worker再起動後の再開Getと再開GUIが `1111`（4チェックすべてON）へ戻った。
- 原因はconnectorのcodec-3 bitmask読み戻しoverlayのwhitelist欠落である。`src/ipc/dicset_profile.c` の `bitmask_items[]` は16キーを列挙していたが `校正支援助詞連続` が無く、`src/worker/main.c` の `bitmask_key_name()` にも無く、`BITMASK_KEY_LIMIT` は16で既に使い切っていた。whitelist外のキーは、この実行環境ではATOKOPENPARMが未seedのためLEが全bit ONを返し、GUIはその値を表示してOKで全ページを保存する。同一runのGUI role bulk Get（要求 `0x04200003`／応答 `0x04300003`）でも、whitelist済みの `スペースキー全角入力` はstoreの `11010` を返す一方、未登録の `シフトスペースキー全角入力` は `11111`、`校正支援環境依存文字詳細` は `111` を返した。
- モード0/2でのページ内コントロール無効化、文体ラジオの排他、`初期値に戻す` の既定復帰は、純正 `CMeddlerExpSet`（`OnCheckEnablemeddler`、`OnButtonDefault`）の製品挙動であり、connectorの不具合ではない。本ページ固有の新規マッピング・保存不具合は検出されず、修正対象は `校正支援助詞連続` の読み戻し欠落だけである。
- 修正前の他ページ破壊・不一致は未解決のまま残っている。OKがGUI保持の全ページ値を含むSaveを送るため、fresh storeは113キーから124キーへ増え（追加11キー、削除0件）、`シフトスペースキー全角入力` `00101→11111` と `校正支援環境依存文字詳細` `101→111` の値が変化した。追加11キーは `ATOKメニュー表示`、`スペースキー／シフトスペースキー全角入力トグル`、`修復候補の使用`、`半角全角候補の自動追加`、`同音語用例の表示`、`同音語用例の遅延表示`、`推測変換詳細モード`、`校正支援謙譲語と尊敬語の混同`、`確定アンドゥバックスペース送信`、`確定文節の訂正`、`解説表示` である。`コメント境界マーク` はSave `《》`／再開Get空の既知不一致が残る（`CCommentSet`、シート `0x300` の別系統）。`次候補表示までの変換回数=2` と `候補表示拡大倍率=100` は本ページのOK前後で不変だった（既知の値変化は本ページでは再現していない）。
- 今回の修正は上記のうち `校正支援助詞連続`（幅4）だけを対象にした。`dicset_profile.c` の `bitmask_items[]` へ `{"校正支援助詞連続",4}` を追加し、`worker/main.c` の `bitmask_key_name()` へ同キーを追加し、`BITMASK_KEY_LIMIT` を16から17へ拡張した。あわせて実件数と合わなくなっていた「fifteen entries」「fifteen empirically confirmed items」のコメントを17件へ更新した。whitelist外＝LE値保持、storeに無い＝LE値保持という既存の安全側規則は変えていない。
- `tests/unit/test_bitmask_bulk_worker.c` はGUIと同じ106 keyを維持したまま、`settings[]`・fixture・`STORED[]` へ `校正支援助詞連続=1010` を追加し、内訳を「17対象＋89の無関係key」へ更新した。17対象が1回のGetで共存し、非対称bit `1010` が保持され、既存の欠損keyのLE値維持、不正幅での失敗、重複key、別section、通常role、書込み不能adapterの拒否も維持されることを確認する。親が追加した `tests/unit/test_bitmask_profile.py` の `test_proofreading_particle_sequence_readback` は変更せず保持した（修正前は8失敗のREDを確認済み）。
- Docker `atok-x3-fcitx5-m32:resolute`（`--network=none`、`--read-only`、`--cap-drop=ALL`、`--security-opt=no-new-privileges`、UID／GID 1000:1000、repo／IIIMF source read-only、`/work/build/unit` と `/tmp` のみtmpfs書込み可）で修正後を実行した。`test_bitmask_profile.py` は新規テストを含め **14/14 PASS**、`test_dicset_profile` もPASSした。`test_bitmask_worker` は plain とASan／UBSan／LSanがいずれもPASS、`test_bitmask_bulk_worker` も plain とASan／UBSan／LSanがいずれもPASSし、106-key一括Getで17対象が共存して `校正支援助詞連続=1010` を保持し、既存の欠損・不正・重複・別section・通常role・書込み不能adapterの拒否が維持された。
- 制約: 本項はconnectorの単体・worker fixture結果であり、実GUIでの修正後往復は別途親が確認する。実Wayland／KWin／XWayland、実デスクトップ、実アプリへの入力・変換効果は未確認で、本検証を実デスクトップ入力確認とは扱わない。`シフトスペースキー全角入力`、`校正支援環境依存文字詳細`、追加11キー、`コメント境界マーク` は未修復のまま残る。既存証跡は上書きせず本項のみ追記し、stage／commitは行っていない。

### 2026-12-12 追記: 助詞連続オーバーレイ修正後の隔離実GUI再検証

- `/tmp/opencode/defpage/evidence-kousei3-overlayfix-20261212-1/RESULT.md` に基づく追記。HEAD `cf51055bb7a8a4f1a5c64fbf38e04b80da6b4dd0`（ブランチ `fix/property-default-readback`）に対し、前項の未コミット修正（未コミット差分のSHA-256 `9a2b250f755861b3d26035e98d8ddf9cb8616eed636593b8b58b654299619caf`、変更5件）を適用した状態で、同じ隔離環境（純正32bit GTK2 PropertyAux、実Fcitx／実LE、Xvfb、`network=none`、製品マウント読み取り専用、fresh private store、`--user=1000:1000`、`--read-only`、`--cap-drop=ALL`、`--security-opt=no-new-privileges`、`--pids-limit=128`、`--memory=1g`、イメージ `atok-installed-gtk2:resolute` `sha256:2c82199b…`）で再検証した。
- 使用workerは現worktreeから新規ビルドした `atok-worker` で、SHA-256は **`204d9b9e1fb1d7df6bc862037eefc4f03c2389c66ee82c470455684f7c456903`**（641,676バイト）。addon `atokx3.so` は `56483d32e2425a1edb6d02d8e482bbd41c19a7f8cb32527ee2ca569e7545746e`、bridge `propertyaux-launcher` は `50fc494726120ee96ec73b02a5d3da1f844ca1d04c55ace11d8c15f95d6b6982`、observerは `0c7e2095550be00541723cb19da658b610e60d261223421ca7cbf58c85d52ede` を再利用した。workerバイナリ内に `校正支援助詞連続` の文字列が2箇所（profile側とworker側）存在することを確認した。fresh storeは113キー、OK後は124キー（11キー追加、削除0）で前回と同じである。
- `alt` run（`run-kousei3-overlayfix-alt-20261212-2`、worker再起動 `108/113→786/788`、`restart_confirmed=true`）では、助詞連続 `0000` がSave・OK後store・再開Get・再開storeで一致し、再開GUIも4チェックすべてOFFを表示した。修正前は同じ操作で再開Get／GUIだけが `1111` に戻っていたが、今回は再現していない。他の5キー（`校正支援=する`、文体=`する(である調)`、修飾・否定=`しない`、くだけた=`する`）もSave・store・再開Get・再開storeが一致した。
- `retain` run（`run-kousei3-overlayfix-retain-20261212-1`、worker再起動 `108/113→703/705`）では、非対称bit `1010`（`の`ON／`で`OFF／`が`ON／`を`OFF）がSave・OK後store・再開Get・再開storeで一致し、再開GUIも同じ4チェック状態を表示した。文体 `する(文体変化時)`、修飾OFF、否定ON、くだけたONも往復した。
- 初期値と無操作も確認した。`noop`（`run-kousei3-overlayfix-noop-20261212-1`）は6キーとも既定のままSave・store・再開Get・再開GUIが一致（`save_ack_observed=true`）。`default_only`（`run-kousei3-overlayfix-default-only-20261212-1`）は初期状態で「初期値に戻す」→OK→再開が初期値と一致し、`page19_default_restored_initial=true`、`page19_default_then_ok_reopen_matches_initial=true`。`alt_default`（`run-kousei3-overlayfix-alt-default-20261212-1`）は全チェック反転＋文体変更後に「初期値に戻す」→OK→再開で9コントロールが初期表示へ戻り、6キーとも既定で、変更値は保存されなかった。`edge`（`run-kousei3-overlayfix-edge-20261212-1`、worker再起動 `108/113→597/599`）は文体のみ変更し、助詞連続は `1111` のまま往復した。
- noop／default_only／alt_default／alt／retain／edgeの全runで、`page19_identity_match`、`page19_save_matches_reopen_get`、`page19_save_matches_store_after`、`page19_store_after_matches_reopen`、`page19_gui_matches_saved` がすべて真だった。本ページ固有の新しい不具合は検出されていない。
- 他ページの既知破壊・不一致は未解決のまま残る。全runで `シフトスペースキー全角入力` `00101→11111`、`校正支援環境依存文字詳細` `101→111` の値変更、追加11キー（`ATOKメニュー表示`、`スペースキー／シフトスペースキー全角入力トグル`、`修復候補の使用`、`半角全角候補の自動追加`、`同音語用例の表示`、`同音語用例の遅延表示`、`推測変換詳細モード`、`校正支援謙譲語と尊敬語の混同`、`確定アンドゥバックスペース送信`、`確定文節の訂正`、`解説表示`）、削除0件、`コメント境界マーク` のSave `《》`／再開Get空が再現した。`次候補表示までの変換回数=2` と `候補表示拡大倍率=100` はOK前後・再開後とも不変だった。値変更2キーと `校正支援助詞連続` は同じcodec-3 bitmask系統だが、今回の修正で往復するようになったのは `校正支援助詞連続` だけで、残る2キーは今回の範囲外である。
- `文体の統一` については、GUIのラジオ表示と保存テキストの対応が入れ替わって見える観測（alt: GUI `です・ます`／store `する(である調)`、edge: GUI `だ・である`／store `する(ですます調)`）が前回と同じく再現した。再開GUIの選択状態は正しく復元され、bitmask修正とは無関係の既知事項である。この表示ラベルと保存値の対応は追加調査中であり、本項では断定しない。
- `save_ack_observed` がworker再起動を伴うrunで `false` になる既知のharness側の癖、およびpage19用hookが `gui_process_exited`／`fcitx_alive_after_gui_close` をsummaryへ設定しない既知事項も前回同様に確認した。実測ではコンテナは正常終了し、`uninstall.log` は `PASS uninstalled 89 files ...`、`worker_exit_status=0`、`private_store_preserved_on_uninstall=true` であり、GUI異常終了とは扱わない。コンテナ内の `test_bitmask_bulk_worker` と `test_bitmask_profile.py` も前項記載どおりPASSした。
- 制約: Xvfb上のX11 GTK2 PropertyAux経路であり、実Wayland／KWin／XWayland、実デスクトップ、実アプリへの入力・変換効果は未確認で、本検証を実デスクトップ入力確認とは扱わない。ページ外の既知破壊・Save/Get不一致は未修復のままである。既存証跡は上書きせず本項のみ追記し、stage／commitは行っていない。
- 追記（文体設定の調査結果・確定）: 前項で「追加調査中」と記録した `文体の統一` のGUI表示と保存テキストの対応は、表現軸の違いによるものであり、不具合ではないと確定した。GUIのラジオは「指摘対象（どの文体を指摘するか）」を表し、schemaの保存値は「統一先（どの文体へ揃えるか）」を表す。純正LEの `CAnalysis::ChkBuntaiSub` 解析では、値2は「ですます調を指摘し、である調を許容する」＝保存 `する(である調)`、値3は「である調を指摘し、ですます調を許容する」＝保存 `する(ですます調)` に対応する。したがってalt runのGUI `です・ます`／store `する(である調)`、edge runのGUI `だ・である`／store `する(ですます調)` は入れ替わりではなく、それぞれ同じ表現軸の裏表である。再開GUIの選択状態を含め往復は一致しており、connector側の修正・REDは不要である。先の「追加調査中」という記録は履歴として残し、本項でその結論だけを訂正する。

## 2026-12-12 校正支援「用語・用例」ページの隔離実GUI検証

- `/tmp/opencode/defpage/evidence-kousei4-20261212-1/RESULT.md` に基づく追記。HEAD `53e990ca30bcddc5550a005cb0b2b73c109949f3`（ブランチ `fix/property-default-readback`、検証開始・終了とも作業ツリーはクリーン）で実施した。対象は外側タブ `校正支援`（外側 index 2、6ページ中）の左ツリー行3 `用語・用例`＝内側notebook `3/6`、見出し ` 用語・用例に関する校正支援の設定を行います` である。ページ上のコントロールは、共有 `GtkOptionMenu`「校正支援モード」1個（3値）、チェック4個「同音語の使い分けを支援する(_S)」「よく似た同音語の指摘を行う(_L)」「商標・商品名を指摘する(_M)」「市町村名など変更された名称を指摘する(_N)」、ラジオ3択1組「しない(_C)／する(_B)／する（コメント形式の指摘も行う）(_O)」、ボタン「初期値に戻す(_D)」「OK」「キャンセル」「ヘルプ(_H)」のみで、スピン・テキスト入力・`GtkComboBox`・チェックリスト・ページ固有の一覧ツリーは無い。observer は共有 `GtkOptionMenu` を `GtkButton` として報告し、左側の「設定項目」ツリーは共通ナビゲーションである。
- キー対応は純正 `CMeddlerWordSet` の `GetProperties`（`0x080d93e0`）／`SetProperties`（`0x080d9728`）とschema `g_InputCnvProfItem` の突き合わせで確定した。6キーはいずれもcodec 2で、共有モード `校正支援`（offset `0xc4`、幅2）、`校正支援同音語用例`（`0xdc`、幅2）、`校正支援よく似た同音語`（`0xe8`、幅4、DWORDを0/1で扱う）、`校正支援用法誤りの指摘`（`0xe4`、幅4）、`校正支援商標名`（`0xde`、幅2）、`校正支援名称変更`（`0xe0`、幅4、DWORDを0/1で扱う）である。幅4の2キーもbitmaskではなく0/1の真偽値として往復した。純正の初期表示は「する／指摘する」系で、`setCurrentModeToUI`（`0x080d95a8`）がモードに応じた表示を行い、`OnCheckEnablemeddler`（`0x080d909c`）がモード==1のときだけ有効化する。
- 初期状態（fresh store 113キー）は、GUIが同音語の使い分けON、よく似た同音語OFF、商標・商品名OFF、市町村名など変更された名称ON、用法誤りラジオ `する`、共有モード `指摘する` を表示し、全コントロール sensitive=true だった。本ページ6キーは初期Getとstoreが一致した（初期値は `校正支援=する`、`校正支援同音語用例=する`、`校正支援よく似た同音語=しない`、`校正支援用法誤りの指摘=する`、`校正支援商標名=しない`、`校正支援名称変更=する`）。
- 依存確認（`run-kousei4-dep-1`、保存なし）では、チェック4個を個別にOFF→ONし、ラジオ3択を `しない`→`する`→`する（コメント形式の指摘も行う）`→`する` の順に切り替えた。各操作で変化したのは対象コントロールだけで、他のチェック・ラジオ・モードへの付随変化は無く、ラジオは常に1つだけ選択され排他制御は正しかった。操作後は初期状態へ完全復帰した（`kousei2_dependency_initial == kousei2_dependency_restored`）。
- 共有 `校正支援モード` との連動は次のとおりで、connector側の分岐ではなく純正 `CMeddlerWordSet` の製品挙動である。モード0 `指摘しない` はチェック4個がすべてOFF表示・ラジオ `しない`・全コントロール sensitive=false、モード2 `指摘する（強）` はチェック4個がすべてON表示・ラジオ `する（コメント形式の指摘も行う）`・全 sensitive=false、モード1 `指摘する` だけが全 sensitive=true となった。モード0／2からモード1へ戻すと、操作前のチェック・ラジオ状態へ復帰した。connectorは値をそのまま往復させる。
- 往復はfresh storeの初期値から変更し、OK→実workerのプロセス停止・再起動→再接続の順で確認した。noop／default_only／alt_default／alt／retain／edgeの全runで、`page19_identity_match`、`page19_initial_get_matches_store_before`、`page19_save_matches_reopen_get`、`page19_save_matches_store_after`、`page19_store_after_matches_reopen`、`page19_gui_matches_saved` がすべて真だった。worker再起動は `alt`（PID 107/112→645/647）、`edge`（108/113→537/539）、`retain`（106/111→646/648）で確認し（`restart_confirmed=true`）、noop／default_only／alt_default は再起動なしで再開した。
- 非既定値（`run-kousei4-alt-1`、worker再起動あり）は全チェック反転＋ラジオ第3項とし、Save・OK後store・再開Get・再開store・再開GUIが一致した。Save・store・再開Get・再開storeは `校正支援=する`、`校正支援同音語用例=しない`、`校正支援商標名=する`、`校正支援名称変更=しない`、`校正支援用法誤りの指摘=する(指摘)`、`校正支援よく似た同音語=する` で、再開GUIも同音語の使い分けOFF、よく似た同音語ON、商標・商品名ON、市町村名など変更された名称OFF、用法誤りラジオ第3項を表示した。
- 非対称値（`run-kousei4-retain-1`、worker再起動あり）は同音語の使い分けOFF、よく似た同音語ON、商標・商品名ON、市町村名など変更された名称OFF、用法誤りラジオ `しない` とし、Save・OK後store・再開Get・再開storeが一致、再開GUIもこの非対称状態を正しく復元した。行やキーの取り違えは現れなかった。境界（`run-kousei4-edge-1`、worker再起動あり）はチェックを既定のまま用法誤りラジオだけ `する（コメント形式の指摘も行う）` とし、`校正支援用法誤りの指摘=する(指摘)` がSave・store・再開Get・再開storeで一致、再開GUIも第3項を選択表示し、他の5キーは既定のままだった。
- 無操作・初期値復帰も一致した。`run-kousei4-noop-1` は無操作OKで6キーとも既定のままSave・store・再開Get・再開GUIが一致（`save_ack_observed=true`）。`run-kousei4-default-only-1` は初期状態で「初期値に戻す」→OK→再開が初期値と一致し、`page19_default_restored_initial=true`、`page19_default_then_ok_reopen_matches_initial=true`。`run-kousei4-alt-default-1` は全チェック反転＋ラジオ第3項へ変更後に「初期値に戻す」で6コントロールが初期表示へ戻り（`page19_default_changed` 6件）、OK後のSave・store・再開Get・再開GUIは6キーとも既定で、変更値は保存されなかった。`run-kousei4-noop-1` の初回試行は `/tmp` の一時容量不足で隔離インストール中に停止したため、当該の作業領域と未完成のrunディレクトリだけを削除して同名で再実行した（既存証跡は削除していない）。
- ページ外の既知影響は採用した全runで再現し、未修復・スコープ外である。OKは表示中ページだけでなくGUIが保持する他ページ値も含むSaveを送るため、`シフトスペースキー全角入力` `00101→11111`、`校正支援環境依存文字詳細` `101→111` の値変更と、追加11キー（`ATOKメニュー表示`、`スペースキー／シフトスペースキー全角入力トグル`、`修復候補の使用`、`半角全角候補の自動追加`、`同音語用例の表示`、`同音語用例の遅延表示`、`推測変換詳細モード`、`校正支援謙譲語と尊敬語の混同`、`確定アンドゥバックスペース送信`、`確定文節の訂正`、`解説表示`）、削除0件が生じた。`コメント境界マーク` はSave `《》`／再開Get空の既知不一致が残る（`CCommentSet`、シート `0x300` の別系統）。`次候補表示までの変換回数=2`、`候補表示拡大倍率=100` はOK前後・再開後とも不変だった。`save_ack_observed` が `alt`／`retain`／`edge`（worker再起動を伴うrun）で `false` になるのは既知のharness側の癖で、実際には `worker-frames-before-restart.json` に `0x04200004` のSave要求が記録され、Save値・OK後store・再開Get・再開store・再開GUIが一致しておりSave不成立ではない（noop／default_only／alt_defaultは `true`）。
- 判定として、本ページ固有の新規不具合は検出されず、connectorのREDテスト追加・修正は不要である。6キーはいずれもschema登録済みの標準codec 2キーで、幅4の `校正支援名称変更` と `校正支援よく似た同音語` も0/1の真偽値として正常に往復し、特別なbitmask overlayや型変換は要らない。4チェック・3択ラジオ・共有モードの連動は純正 `CMeddlerWordSet` の実装どおりで、connectorは値をそのまま往復させている。「初期値に戻す」も純正 `OnButtonDefault`（`0x080d91c4`）の `SetDefault(0x20001e0,1)` と再描画による製品側の動作で、保存値も既定値で正しい。将来の回帰防止として、(1) fresh storeでGUIが「同音語の使い分けON、よく似たOFF、商標OFF、名称変更ON、用法誤り=する、モード=指摘する」を表示し無操作OK後に6キーが既定値のまま保存されること、(2) 非対称値（同音語用例=`しない`、よく似た=`する`、商標名=`する`、名称変更=`しない`、用法誤り=`しない`）がSave・store・再開Get・再開GUIで一致すること、(3) モード0／2で4チェックと3択ラジオが insensitive、モード1で sensitive に戻り、モード0／2から戻したときに操作前の値へ復帰すること、の3点を固定テスト化できるが今回は未実装である。
- ページ外の既知不一致を直す場合の最小案は本ページのREDとは分離する。`校正支援環境依存文字詳細` `101→111` はcodec-3 bitmaskの読み戻しwhitelistに幅3の本キーが無いためで、`src/ipc/dicset_profile.c` の `bitmask_items[]` へ `{"校正支援環境依存文字詳細",3}`、`src/worker/main.c` の `bitmask_key_name()` へ同キーを追加し、`BITMASK_KEY_LIMIT` を現在の17から18へ拡張する。`シフトスペースキー全角入力` `00101→11111` も同じwhitelist欠落で、幅5の本キーを両者へ追加する。`コメント境界マーク` のSave `《》`／Get空は `CCommentSet`（シート `0x300`）の別系統であり、単純なwhitelist追加では直らないため別ページの調査として分離する。
- 使用したworkerはHEADから新規ビルドした `atok-worker`（SHA-256 `1f0c0082ce843f989ffff43db8584f4c4101df6759a452dd4a16381be5da603b`、641,676バイト、`校正支援助詞連続` の文字列を2箇所に含む）で、addon `atokx3.so` `56483d32e2425a1edb6d02d8e482bbd41c19a7f8cb32527ee2ca569e7545746e`、bridge `propertyaux-launcher` `50fc494726120ee96ec73b02a5d3da1f844ca1d04c55ace11d8c15f95d6b6982`、observer `0c7e2095550be00541723cb19da658b610e60d261223421ca7cbf58c85d52ede`、harness `run_kousei4_default.py` `90a00a1c2eb7df2d0cec5f7c261e7e84a2bac8b7aa70fe26544d79273b73bc91` を使用した。HEADの `src/worker/main.c` は `df2a9f38ef548d87472efa5bcf66fd754667bb499a6dd8a565003de4254a869c`、`src/ipc/dicset_profile.c` は `5067fcfa97cd4cee29f5f4680b65689eff5f51b9c100bdec8e0e9a8e30baffbd`、`dicset_profile.h` は `20710e7f470f0cec48e6c295ddb13795294b81416114fcb2b64506441f5b4d5f` である。第3ページ修正検証時のworker `204d9b9e…` との `cmp -l` 差分は30バイトでGNU build-id領域に限られ、mktemp 由来の再現性差であってコード内容の差ではない。
- 実行一覧: `probe`=`run-kousei4-probe-1`、`dep`=`run-kousei4-dep-1`、`noop`=`run-kousei4-noop-1`、`default_only`=`run-kousei4-default-only-1`、`alt`=`run-kousei4-alt-1`、`alt_default`=`run-kousei4-alt-default-1`、`retain`=`run-kousei4-retain-1`、`edge`=`run-kousei4-edge-1`。採用した全runの後、`/tmp/opencode/installed-gtk2-*` の一時作業領域をrun単位で削除した。
- 隔離条件は純正32bit GTK2 PropertyAux、実Fcitxエンジン、実32bit LE、Xvfb 1280x900で、`network=none`、製品マウント読み取り専用、runごとのfresh private store、UID／GID 1000:1000、`--read-only`、`--cap-drop=ALL`、`--security-opt=no-new-privileges`、`--pids-limit=128`、`--memory=1g` で実行した。ホストGUI、ホストHOME、実ユーザーデータは使用していない。workerのビルドは `atok-x3-fcitx5-m32:resolute` 内で `IIIMF_SOURCE_DIR=/external/source/trunk`、`ATOK_WORKER_BUILD_DIR=/out/artifacts/worker`、`sh tools/build_worker.sh` により行い、リポジトリは `/work`、IIIMF sourceは `/external/source/trunk` に読み取り専用でマウントした。
- 制約: Xvfb上のX11 GTK2 PropertyAux経路であり、実Wayland／KWin／XWayland、実デスクトップ、実アプリへの入力・変換効果は未確認で、本検証を実デスクトップ入力確認とは扱わない。「キャンセル」「ヘルプ」は未操作で、ヘルプは外部ブラウザ起動のためスコープ外とした。ページ外の既知破壊・Save/Get不一致は未修復のままである。既存証跡は上書きせず本項のみ追記し、コード・文書の編集、stage、commitは行っていない。

## 2026-12-12 校正支援「環境依存文字」ページ検証と codec-3 bitmask 読み戻し修正

- `/tmp/opencode/defpage/evidence-kousei5-20261212-1/RESULT.md` に基づく追記。検証開始時のHEADは `b85a008` で、検証時の作業ツリーはクリーンだった。対象は外側タブ `校正支援`（外側 index 2、6ページ中）の左ツリー行4 `環境依存文字`＝内側notebook `4/6`、見出し ` 環境依存文字に関する校正支援の設定を行います` である。ページ上のコントロールは、共有 `GtkOptionMenu`「校正支援モード」1個（3値）、チェック4個「Unicode固有文字を含む候補」「機種依存文字を含む候補」「外字を含む候補」「ユーザー登録単語」、ボタン「初期値に戻す(_D)」「OK」「キャンセル」「ヘルプ(_H)」である。
- キー対応は純正 PropertyAux の静的表と逆解析、および実GUI変更結果の突き合わせで確定した。共有ラジオは `校正支援環境依存文字`（id `0x5dc`、offset `0xec`、幅2、codec 2、enum 3、既定 `2`、内部1→保存 `0`／内部2→保存 `1`／内部4→保存 `2`）、詳細3チェックは `校正支援環境依存文字詳細`（id `0x5dd`、offset `0xee`、幅2、codec 3、enum 3、既定 `5`、bit `0x1`／`0x2`／`0x4`）、`ユーザー登録単語` は独立キー `校正支援環境依存文字ユーザー単語適用`（id `0x5de`、offset `0xf0`、幅4、codec 2、既定 `0`）である。bit順は `default_only` で `機種依存文字` だけがOFFになり保存値 `101` になったことから、左から `Unicode固有文字`＝`0x1`、`機種依存文字`＝`0x2`、`外字`＝`0x4` と確定した。既定 `5` は `101` である。
- 修正前の実測（RED）。fresh store は `校正支援環境依存文字詳細=101` なのに、初期 Get は `111` を返し、GUI は3チェックすべてONで開いた。無操作で OK を押すだけで store が `101` から `111` へ書き換えられた（`noop`／`edge` で再現）。書込み経路は正常で、「初期値に戻す」で UI が `101` になり OK 後 store も `101` のまま、明示的に `010`／`110` を作って OK すると Save・store・再起動後 store とも一致した。異常は読み戻しだけで、worker を再起動しても再開 Get は `111` のままで、古いキャッシュではなく Get 応答の overlay 欠落によるものだった。
- ラジオ3値はすべて保存可能で、抑制＝`2`、指摘＝`1`、しない＝`0` が保存・再開後保持された。詳細3チェックは個別にON/OFFでき、`指摘する`／`候補を抑制する` で3チェックをすべてOFFにしようとすると最後の1つがONに戻り、純正 `CMeddlerCharRestrictSet::checkRestrictTargetStatus`（`0x080d5dac`）によるモーダル警告が出た。ラジオ `しない` では4チェックが操作不能になり、共有 `校正支援` モードが `指摘しない`／`指摘する（強）` のときはページ全体が操作不能になる純正挙動（`OnCheckEnablemeddler`、`0x080d559c`）も確認した。いずれもconnectorの不具合ではない。
- 原因は `src/ipc/dicset_profile.c` の `bitmask_items[]`（当時17件）と `src/worker/main.c` の `bitmask_key_name()`（当時17件）に `校正支援環境依存文字詳細` が無く、`BITMASK_KEY_LIMIT` も `17` で登録数と一致していたことである。この実行環境では ATOKOPENPARM のシード値が未設定のためLEはcodec-3 bitmaskを全bit ONで返し、connectorはwhitelist済みキーだけstore値で上書きする。whitelist外キーはLEの `111` がそのままGUIへ渡り、純正 `setCurrentModeToUI` が3チェックをONにし、無操作OKのSaveが `111` を送ってstoreを上書きする。
- 修正は最小限に限定した。`dicset_profile.c` の `bitmask_items[]` へ `{"校正支援環境依存文字詳細",3}` を追加し、`worker/main.c` の `bitmask_key_name()` へ同キーを追加し、`BITMASK_KEY_LIMIT` を `17` から `18` へ拡張した。あわせて実件数と合わなくなった「seventeen entries」「seventeen empirically confirmed items」のコメントを18件へ更新した。whitelist外＝LE値保持、storeに無い＝LE値保持、不正幅を拒否する既存の安全側規則は変えていない。
- 親が追加した `tests/unit/test_bitmask_profile.py` の `test_environment_dependent_character_detail_readback` は変更せず保持した。修正前は `101`／`010`／`110`／`111`／`000` の5件と不正値4件（空、2桁、4桁、非2進）の計9失敗をDockerで確認済みで、修正後は同ファイル15件すべてPASSした。
- `tests/unit/test_bitmask_bulk_worker.c` はGUIと同じ106 keyを維持したまま、`settings[]`・fixture・`STORED[]` へ `校正支援環境依存文字詳細=010` を追加し、内訳を「18対象＋88の無関係key」へ更新した。18対象が1回の一括Getで共存し、`101` でも `111` でもない非対称bit `010` が保持されること、既存の欠損キーのLE値維持、不正幅での失敗、重複キー、別section、通常role、書込み不能adapterの拒否が維持されることを確認する。free対象範囲は既存の動的割当範囲のままである。
- Docker `atok-x3-fcitx5-m32:resolute`（`--network=none`、`--user=1000:1000`、`--read-only`、`--cap-drop=ALL`、`--security-opt=no-new-privileges`、repo／IIIMF source read-only、`/work/build/unit` と `/tmp` のみ実行可能tmpfs）で修正後を実行した。`python3 tests/unit/test_bitmask_profile.py` は **15/15 PASS**、`test_dicset_profile` もPASSした。`test_bitmask_worker` は plain と ASan／UBSan／LSan がいずれもPASS、`test_bitmask_bulk_worker` も plain と ASan／UBSan／LSan がいずれもPASSし、106-key一括Getで18対象が共存して `校正支援環境依存文字詳細=010` を保持し、既存の欠損・不正・重複・別section・通常role・書込み不能adapterの拒否が維持された。
- 他ページの既知破壊・不一致は本ページのOKでも再現し、**未修復・スコープ外**のまま残る。OKは表示中ページだけでなくGUIが保持する他ページ値も含むSaveを送るため、`シフトスペースキー全角入力` `00101→11111` の値変更と、追加11キー（`ATOKメニュー表示`、`スペースキー／シフトスペースキー全角入力トグル`、`修復候補の使用`、`半角全角候補の自動追加`、`同音語用例の表示`、`同音語用例の遅延表示`、`推測変換詳細モード`、`校正支援謙譲語と尊敬語の混同`、`確定アンドゥバックスペース送信`、`確定文節の訂正`、`解説表示`）、削除0件が生じた。`コメント境界マーク` はSave `《》`／再開Get空の既知不一致が残る（`CCommentSet`、シート `0x300` の別系統）。`次候補表示までの変換回数=2` と `候補表示拡大倍率=100` は本ページのOK前後で不変だった。
- 制約: 本項の単体・worker fixture結果はconnectorの読み戻し修正の確認であり、修正後の実GUI往復は親が別途確認する。`シフトスペースキー全角入力`、追加11キー、`コメント境界マーク` は未修復のままである。実Wayland／KWin／XWayland、実デスクトップ、実アプリへの入力・変換効果は未確認で、本検証を実デスクトップ入力確認とは扱わない。既存証跡は上書きせず本項のみ追記し、stage／commitは行っていない。

### 2026-12-12 追記: 環境依存文字オーバーレイ修正後の隔離実GUI再検証

- `/tmp/opencode/defpage/evidence-kousei5-overlayfix-20261212-1/RESULT.md` に基づく追記。対象はHEAD `b85a008` 上の未commit修正（`src/ipc/dicset_profile.c` の `bitmask_items[]` へ `校正支援環境依存文字詳細` 幅3を追加、`src/worker/main.c` の `BITMASK_KEY_LIMIT` を17から18へ拡張し `bitmask_key_name()` へ同キーを追加）で、本節前項の単体修正を実GUIで往復確認したものである。既存証跡は上書きせず、本証跡ディレクトリは新規・一意に作成した。
- 検証workerはDocker `atok-x3-fcitx5-m32:resolute`（`--network=none`、`--user=1000:1000`、`--read-only`、`--cap-drop=ALL`、`--security-opt=no-new-privileges`、repo／IIIMF source read-only、出力のみ書込み可）で `IIIMF_SOURCE_DIR=/external/source/trunk ATOK_WORKER_BUILD_DIR=/out/artifacts/worker sh tools/build_worker.sh` によりビルドした。SHA-256は **`ec0ee92ef373f0eb667926c4db1a7213373fe6f9cc912a6d55692de30615ff09`**、641,700バイト。修正前HEADのworker `0970b461639173823d95a88aef4f0874cfba1c365899f4e1151d8eb42c79fb5a`（641,656バイト）との比較では `.text` 245,892→245,940バイト、`.rodata` 7,156→7,236バイトで、`.data`／`.data.rel.ro` はサイズ同一・内容変化だった。バイナリ内の `校正支援環境依存文字詳細` は新worker 2回、旧worker 0回で、profile whitelistとworker key判定の両方へ入ったことと整合する。変更ソースのSHA-256は `dicset_profile.c` `b21f24917ea55353223ed67add6e7ed9c099ba386ce5f51f5d50ad3f092e4295`、`main.c` `0449c6d7a0977fad15548b9b21c5b955918ff971ff095c450c150aeb8587b348`。addon `atokx3.so` `56483d32e2425a1edb6d02d8e482bbd41c19a7f8cb32527ee2ca569e7545746e` とPropertyAux launcher `50fc494726120ee96ec73b02a5d3da1f844ca1d04c55ace11d8c15f95d6b6982` は参考証跡と同一成果物を再利用した。
- 隔離条件は実Fcitx5、実32bit LE、純正GTK2 PropertyAuxをXvfb 1280x900x24＋Openbox上で操作する構成で、`--network=none`、`--read-only`、`--cap-drop=ALL`、UID／GID 1000、製品ランタイム読み取り専用、runごとのfresh private store、ホストのDISPLAY／Wayland／session bus／home非使用、実行コンテナ内にソースリポジトリ非表示、終了時uninstallと専用store保持確認を満たす。9 runすべてで `real_gui`／`real_le`／`real_fcitx_engine`／`network_none`／`product_readonly`／`fresh_private_store`／`host_display_used=false`／`host_home_used=false`／`runtime_source_repo_visible=false`／`uninstall_completed=true` を確認した。run終了後は `/tmp` 容量対策のため隔離インストール用workrootだけを個別削除し、storeコピー・スクリーンショット・summary・worker frameは証跡内に保持した。
- ページ同定は全runで一致し、外側 `校正支援`（index 2、6ページ中）、左ツリー4行目 `環境依存文字`、内側notebook index 4、見出し ` 環境依存文字に関する校正支援の設定を行います` である。初期storeは `校正支援環境依存文字詳細=101`、初期Getも `101`、GUIは「Unicode固有文字 ON／機種依存文字 OFF／外字 ON」、ラジオ `候補を抑制する`、`ユーザー登録単語` OFFで開いた。関連キーは `校正支援環境依存文字=抑制`、`校正支援環境依存文字ユーザー単語適用=しない`、共有モード `校正支援=する`（指摘する）で、初期 `101` が3チェックへそのまま反映された。修正前の「store `101`／Get `111`／全チェック ON」は再現しなかった。
- 無操作OK（`noop`／`edge`）は詳細チェックを変えていない限り `101` のままで、Save・OK後store・再開Get・再開storeとも `101`。修正前の無操作OKによる `101→111` の書換えは起きなかった。非既定値は `alt` の `010`（Unicode OFF／機種依存 ON／外字 OFF）と `retain` の `110`（Unicode ON／機種依存 ON／外字 OFF）を保存し、Save・OK後store・再開Get・再開storeの4点で一致、再開GUIもそれぞれ同じ3チェック状態を表示した。`radio-off` の `010`＋ラジオ `しない`＋ユーザー登録単語ONも同様に一致した。worker再起動は `alt` でproxy 107／worker 113からproxy 735／worker 738へ置換して `restart_confirmed=true`、`retain`／`edge`／`radio-off` でも確認し、再起動後も値が保持された。
- 「初期値に戻す」は `default_only` で初期 `101` を復元し、そのままOKしても `101` のまま保持された。`alt_default` は `010` から初期値へ戻すと `101` に復帰し、OK後・再開後とも `101` だった（`page19_default_restored_initial=true`、`page19_default_then_ok_reopen_matches_initial=true`）。ラジオ3値（しない／指摘する／候補を抑制する）はdep runで巡回でき、radio-offで `しない` を保存・再開できた。`しない` 選択時は詳細3チェックと `ユーザー登録単語` が操作不能（`sensitive=false`）になり値自体は保持された。`指摘する` で3チェックをすべてOFFにしようとすると最後の1つがONへ戻り製品のモーダル警告が出る挙動、共有モード `指摘しない`／`指摘する（強）` でページ全体が操作不能になる挙動も、純正側の製品挙動として維持された。`ユーザー登録単語` は独立キーとして保存・再開できた。
- Save／Get／store／UIの一致は、対象キーを含む4キーが全OK runで `save==reopen_get` となり、再開GUIも保存値と一致した。Save/Get不一致は既知の `コメント境界マーク`（Save `《》`／再開Get空）だけだった。`save_ack_observed=false` のrunがあるが、これは参考証跡で既知のharness側の癖で、Save frame自体は記録され、Save値・store・再開Get・再開storeが一致しているためSave不成立ではない。
- 他ページの既知影響は今回も再現し、**未修復・対象外**である。OKを送った全runで `シフトスペースキー全角入力` `00101→11111` の値変更、追加11キー（`ATOKメニュー表示`、`スペースキー／シフトスペースキー全角入力トグル`、`修復候補の使用`、`半角全角候補の自動追加`、`同音語用例の表示`、`同音語用例の遅延表示`、`推測変換詳細モード`、`校正支援謙譲語と尊敬語の混同`、`確定アンドゥバックスペース送信`、`確定文節の訂正`、`解説表示`）、削除0件、`コメント境界マーク` のSave `《》`／再開Get空が生じた。`次候補表示までの変換回数=2` と `候補表示拡大倍率=100` は本ページのOK前後で不変だった。本ページの `校正支援環境依存文字詳細` は今回の修正後は巻き添えに含まれず、`page19_page_keys_added_or_changed` は `alt`／`retain`／`radio-off` で本ページの明示変更だけ、`noop`／`default_only`／`edge` では空だった。
- 制約: 本検証はXvfb上の隔離GUI、実Fcitx5、実32bit LE、純正PropertyAuxによる設定の保存・読み戻し確認である。native Wayland／KWin／XWaylandの実デスクトップ入力、実アプリへの変換効果、実ユーザーstoreは未確認であり、実入力確認とは扱わない。ホストGUI、ユーザー設定、製品バイナリ、製品辞書は使用・変更していない。run終了後に隔離インストール用workrootを削除したためsummary内の `workroot`／`stage` パスは現在存在しないが、storeコピー・スクリーンショット・worker frame・各summaryは証跡内に残している。既存証跡は上書きせず本項のみ追記し、stage／commitは行っていない。

## 2026-12-12 校正支援「印刷標準字体」ページの隔離実GUI検証

- `/tmp/opencode/defpage/evidence-kousei6-20261212-1/RESULT.md` に基づく追記。作業開始時HEADは `97812ffa6f3396acf0581da88d248bd4b47e4f63`（`Fix environment-dependent character settings readback`、ブランチ `fix/property-default-readback`）で、検証開始・終了とも作業ツリーはクリーンだった。
- 対象は外側タブ `校正支援`（外側 index 2、6ページ中3番目）の左ツリー行5（0起点）`印刷標準字体`＝内側notebook `5/6`、見出し ` 印刷標準字体に関する校正支援の設定を行います` である。ページ上のコントロールは共有 `GtkOptionMenu`「校正支援モード(V)」1個（`指摘しない`／`指摘する`／`指摘する（強）`、初期 `指摘する`）、ラジオ3個1組「しない(_N)」「識別情報を表示する(_O)」「候補を抑制する(_L)」、チェック1個「ユーザー単語に対しても抑制する(_U)」、ボタン「初期値に戻す(_D)」「OK」「キャンセル」「ヘルプ(_H)」で、スピン・テキスト入力・`GtkComboBox`・チェックリスト・ページ固有の一覧ツリーは無い。observerは共有 `GtkOptionMenu` を `GtkButton` として報告する。静的table `CMeddlerPrintSet_MainGtkTable` と一致し、ラジオID `0x709`／`0x70a`／`0x70b`、チェックID `0x5e8`、共有モード `0x706` を確認した。
- 本ページのキーは2個である。表示系の3値キー `校正支援印刷標準字体` は schema id `0xce4`（index 63）、offset `0xf4`（244）、幅2、codec 2、enum `しない`／`表示`／`抑制`、初期値 `表示`（内部1）。チェックキー `校正支援印刷標準字体ユーザー単語適用` は id `0xce5`（index 64）、offset `0xf8`（248）、幅4、codec 2、enum `しない`／`する`、初期値 `しない`（0）で、幅4でもbitmaskではなく0/1の真偽値として往復した。対応は純正 `CMeddlerPrintSet` の `getOrgModeFromUI`（`0x080d805c`）、`GetProperties`（`0x080d8100`）、`SetProperties`（`0x080d834c`）、`OnCheckEnablemeddler`（`0x080d7d88`）、`OnButtonDefault`（`0x080d7f38`）の逆解析と実GUI変更結果で確定した。ラジオ選択はkind `0x18` 経由で `[prop+0xf4]`、チェックはkind `0x19` 経由で `[prop+0xf8]` に対応する。
- 初期表示は全runで初期store・初期Get・GUIが一致した。fresh store（113キー）の `校正支援印刷標準字体=表示`／`…ユーザー単語適用=しない` がGetでも同じで、GUIはラジオ `識別情報を表示する` を選択し、チェック `ユーザー単語に対しても抑制する` はOFFかつinsensitive、共有モードは `指摘する` だった。両キーはATOK既定値としてfresh storeに最初から存在した。
- 共有 `校正支援モード` との依存は `run-kousei6-dep-2` で確認した。モード0 `指摘しない` ではページ全体がinsensitiveになりページ固有ラジオの表示が `しない` へ変わるが、そのまま無操作OKしても保存されたページキーは `表示` のままで、`しない` への巻き添え書換えは起きなかった（`mode0` run）。モード2 `指摘する（強）` でもページ全体がinsensitiveになる一方、ページ固有ラジオの値は `表示` のまま保持された（`mode2` run）。モード1 `指摘する` でsensitiveへ戻る。無効化中の表示と保存値が一致しないのは純正 `OnCheckEnablemeddler` と `setCurrentModeToUI` の製品挙動であり、connectorの不具合ではない。
- ページ内依存として、チェックはラジオ `候補を抑制する` のときだけsensitiveになり、`しない`／`識別情報を表示する` ではinsensitiveになった。insensitive中のクリックは値を変えない。`候補を抑制する` でチェックをONにし、ラジオを `表示`→`しない`→`抑制` と切り替えてもチェックはONのまま保持された。dep runの最後は「モード1→ラジオ抑制でチェックを初期値へ→ラジオ表示」の順で初期状態へ戻し、初期viewと一致した。
- 往復はfresh storeの初期値から変更し、OK→実workerのプロセス停止・再起動→再接続の順で確認した。全採用runで `page19_identity_match`、`page19_initial_get_matches_store_before`、`page19_save_matches_reopen_get`、`page19_save_matches_store_after`、`page19_store_after_matches_reopen`、`page19_gui_matches_saved` がすべて真だった。
- 無操作OK（`run-kousei6-noop-1`）と初期状態で「初期値に戻す」→OK（`run-kousei6-default_only-1`）は、本ページキーが初期値 `表示`／`しない` のままSave・OK後store・再開Get・再開store・再開GUIで一致した。変更→「初期値に戻す」→OK→再開（`run-kousei6-alt_default-1`）でも3コントロールが初期表示へ戻り（`page19_default_changed` 3件）、OK後は初期値に戻り、変更値は保存されなかった（`page19_default_restored_initial=true`、`page19_default_then_ok_reopen_matches_initial=true`）。
- 非既定値は `run-kousei6-alt-1` の `しない`／`する`、`run-kousei6-retain-1` の `抑制`／`しない`、`run-kousei6-edge-1` の `表示`／`する`、`run-kousei6-edge-suppress-1` の `抑制`／`する` を保存し、いずれもSave・OK後store・再開Get・再開store・再開GUIで一致した。`edge` はラジオ `表示` のままチェックON（insensitive）でも、チェック値 `する` がSaveのGUIスナップショットに載って保存された。依存ラジオとチェックの組合せ（`しない+する`、`抑制+しない`、`抑制+する`、`表示+する`）も保存・再開できた。
- worker再起動は実プロセスのPID置換で確認した（`restart_confirmed=true`）。`alt` は `108/113→650/652`、`retain` は `108/113→595/597`、`edge` は `108/113→652/654`、`edge-suppress` は `108/113→622/624` で、再起動後も本ページ2キーと共有モードは保持された。
- 共有モードだけを変えた `run-kousei6-mode0-1`（`指摘しない` でOK）と `run-kousei6-mode2-1`（`指摘する（強）` でOK）は、保存されたページキーが `表示`／`しない` のままで、再開Get・storeも一致した。再開GUIのページラジオ表示は共有モードに同期し（mode0は `しない`、mode2は `表示`）、保存値と表示が異なるが、ページ固有値は巻き添え保存されていない。
- `save_ack_observed=false` となるrun（再起動を伴う `alt`／`retain`／`edge`／`edge-suppress`）があるが、これは既知のharness側の癖である。Save frameは `page19_save_frame_start`（alt／edge／edge-suppressはindex 283、retainは275）以降に記録され、Save値・OK後store・再開Get・再開store・再開GUIが一致しているためSave不成立ではない。`page19_save_get_mismatches` は既知の `コメント境界マーク`（Save `《》`／Get空）1件だけで、本ページ2キー・共有モードには不一致が無い。`page19_save_store_mismatches` にSave payloadへ載らない他セクションのキーが `save=null` として並ぶのは比較範囲の見かけ上の差である。
- 静的解析で見つかった製品側の注意点として、`CMeddlerPrintSet::GetProperties` のユーザー単語キー（kind `0x19`）のdirty判定が `0x080d81dd` の `movswl -0x1e(%ebp), %ecx` でラジオ値（kind `0x18`）を比較しており、直前に取得したユーザー値 `-0x1c(%ebp)` ではない。書き込み値自体は正しい `-0x1c(%ebp)` を `[prop+0xf8]` へ入れるため、実GUIのSaveでは正しい値が送られる。今回の全runでconnector側の観測不具合は生じておらず、実害は未観測である。この注意点はconnectorの不具合として扱わず、修正・REDも行っていない。将来の回帰防止として、(1) fresh storeの `表示`／`しない` がGUIでラジオ `識別情報を表示する`・チェックOFF（insensitive）として開き無操作OK後も変わらないこと、(2) `しない`／`抑制` とチェック `する` の非既定組合せがSave・store・再開Get・再開GUIで一致すること、(3) ラジオ `候補を抑制する` のときだけチェックがsensitiveになり、insensitive中のクリックが値を変えず値は保持されること、(4) 共有モード `指摘しない`／`指摘する（強）` でページがinsensitiveになってもOKがページ固有キーを巻き添えにしないこと、の4点を固定テスト化できるが今回は未実装である。
- 他ページの既知影響は従来どおり再現し、未修復・本ページのスコープ外である。OKは表示中ページだけでなくGUIが保持する他ページ値も含むSaveを送るため、全OK runで `シフトスペースキー全角入力` `00101→11111` の値変更、追加11キー（`ATOKメニュー表示`、`スペースキー／シフトスペースキー全角入力トグル`、`修復候補の使用`、`半角全角候補の自動追加`、`同音語用例の表示`、`同音語用例の遅延表示`、`推測変換詳細モード`、`校正支援謙譲語と尊敬語の混同`、`確定アンドゥバックスペース送信`、`確定文節の訂正`、`解説表示`）、削除0件が生じ、fresh storeは113キーから124キーへ増えた。`コメント境界マーク` はSave `《》`／再開Get空の既知不一致が残る（`CCommentSet`、シート `0x300` の別系統）。`次候補表示までの変換回数=2` と `候補表示拡大倍率=100` はOK前後・再開後とも不変だった。本ページのOKによる `校正支援環境依存文字詳細` の巻き添えは再現しなかった（HEADのoverlay修正済み）。`page19_page_keys_added_or_changed` は非既定runで本ページの明示変更だけ、noop／default_onlyでは空だった。
- 判定として、本ページ固有の新規不具合は検出されず、connectorのREDテスト追加・修正は不要である。2キーともschema登録済みのcodec 2キーで、3値enumと0/1チェックが標準codecで往復するため、bitmask overlayや特別な型変換は要らない。「初期値に戻す」は純正 `OnButtonDefault` の `SetDefault(0x2000000, 1)` と再描画で既定 `表示`／`しない` へ戻る製品側の動作で、保存値も既定値で正しい。
- 実行一覧: `probe`=`run-kousei6-probe-1`、`dep`=`run-kousei6-dep-1`（復元手順の初版。チェック復元不能を記録）、`run-kousei6-dep-2`（復元修正後の採用run）、`noop`=`run-kousei6-noop-1`、`default_only`=`run-kousei6-default_only-1`、`alt`=`run-kousei6-alt-1`、`alt_default`=`run-kousei6-alt_default-1`、`retain`=`run-kousei6-retain-1`、`edge`=`run-kousei6-edge-1`（表示＋チェックON保持）、`edge-suppress`=`run-kousei6-edge-suppress-1`、`mode0`=`run-kousei6-mode0-1`、`mode2`=`run-kousei6-mode2-1`。集計は `run-matrix.json`、ビルドは `build.json` と `build-worker.log`、ハーネスは `harness/run_kousei6_default.py`（SHA-256 `b9378b207286946328d37b939e069bee91e5652b5015932a55d5e9804aaafcef`）。主要スクリーンショットは各runの `page19-initial.png`、`page19-modified.png`、`page19-after-default.png`、`page19-after-ok.png`、`page19-after-reopen.png`、`gui-window.png`。
- ビルドはDocker `atok-x3-fcitx5-m32:resolute` 内でHEADから新規に行い、`--network=none`、`--user=1000:1000`、`--read-only`、`--cap-drop=ALL`、`--security-opt=no-new-privileges`、`--tmpfs=/tmp`、repo／IIIMF source読み取り専用で `IIIMF_SOURCE_DIR=/external/source/trunk ATOK_WORKER_BUILD_DIR=/out/artifacts/worker sh tools/build_worker.sh` を実行した。workerは `artifacts/worker/atok-worker`（SHA-256 `c19c2a8ff2fff6a34e14ad316409c0abab24104b4e539281937845746022b84e`、641,700バイト）で、直前証跡のworker `ec0ee92e…` との差は32バイト、`cmp -l` の差分はGNU build-id領域（`0x1c4`–`0x1e3`）に限られ、コード内容の差ではない。変更ソースのSHA-256は `src/worker/main.c` `0449c6d7a0977fad15548b9b21c5b955918ff971ff095c450c150aeb8587b348`、`src/ipc/dicset_profile.c` `b21f24917ea55353223ed67add6e7ed9c099ba386ce5f51f5d50ad3f092e4295`、`dicset_profile.h` `20710e7f470f0cec48e6c295ddb13795294b81416114fcb2b64506441f5b4d5f`。addon `atokx3.so` `56483d32…`、PropertyAux launcher `50fc4947…`、observer `0c7e2095…` は既存artifactsを再利用した。
- 隔離条件はXvfb 1280x900x24＋Openbox上での実GUI操作で、実Fcitx5、実32bit LE、純正32bit GTK2 PropertyAuxを起動し、`--network=none`、`--read-only`、`--cap-drop=ALL`、`--security-opt=no-new-privileges`、UID／GID 1000:1000、製品ランタイム読み取り専用、runごとのfresh private storeを満たす。ホストのDISPLAY／Wayland／session bus／HOMEは使用せず、実行コンテナ内にソースリポジトリは見えず、終了時に隔離インストールをuninstallして専用storeの保持を確認した。12 runすべてで `real_gui`／`real_le`／`real_fcitx_engine`／`network_none`／`product_readonly`／`fresh_private_store`／`host_display_used=false`／`host_home_used=false`／`runtime_source_repo_visible=false`／`uninstall_completed=true`／`worker_gui_role=native_propertyaux`／`worker_exit_status=0` を確認した。run終了後は `/tmp` 容量対策のため隔離インストール用workrootだけを個別削除し、storeコピー・スクリーンショット・summary・worker frameは証跡内に保持した。
- 制約: Xvfb上のX11 GTK2 PropertyAux経路であり、実Wayland／KWin／XWayland、実デスクトップ、実アプリへの入力・変換効果は未確認で、本検証を実デスクトップ入力確認とは扱わない。「キャンセル」「ヘルプ」は未操作で、ヘルプは外部ブラウザ起動のためスコープ外とした。`識別情報を表示する` 選択時の同音語用例警告は、fresh storeの `校正支援同音語用例=する` のため実際には発火しておらず、Escapeキャンセル経路は実装したが実GUIでは未確認である。ページ外の既知破壊・Save/Get不一致は未修復のままである。証跡ディレクトリは新規・一意に作成し、既存証跡は上書きしていない。コード・文書の編集は本項の追記のみで、stage／commitは行っていない。

## 2026-12-12 入力・変換「基本」ページ OptionMenu 全選択肢の隔離実GUI検証

- `/tmp/opencode/defpage/evidence-basic1-20261212-1/RESULT.md` に基づく追記。対象HEADは `6e1f9a3`（`Document print standard glyph settings verification`）で、検証開始時・終了時とも作業ツリーはクリーンだった。対象は入力・変換「基本」ページの OptionMenu 3個（`入力文字種`、`漢字変換モード`、`変換タイプ`）で、全選択肢、選択肢間の依存、表示と保存値の対応、保存→store→Get→再開UIの往復、初期値復元、無操作、worker再起動を実測した。
- ページ同定は、内側notebook `0/20`、見出し ` 入力・変換の基本設定を行います`、左ツリー行0、ウィンドウタイトル `ATOK プロパティ`、3つの OptionMenu の存在で行った。オブザーバの `tree_label` はrunによって `null` となり、`基本` を期待値にした初期のrunだけ `page19_identity_match` が false になった。そのため採用したrunでは見出し・notebook番号・ウィジェット構成を同定の根拠としている。`入力文字種` `漢字変換モード` `変換タイプ` は、どの値を選んでも常に `sensitive=true` だった。
- 選択肢は実ポップアップから列挙した。`入力文字種` は5項目で `ひらがな`（初期値）、`全角カタカナ`、`半角カタカナ`、`全角英数`、`半角英数`。`漢字変換モード` は5項目で `連文節変換`（初期値）、`複合語変換・固有名詞優先`、`複合語変換・人名優先`、`複合語変換・地名優先`、`自動変換`。`変換タイプ` は9項目で `一般`（初期値）、`話し言葉`、`話し言葉関西`、`話し言葉北海道東北`、`話し言葉関東`、`話し言葉中部北陸`、`話し言葉中国四国`、`話し言葉九州`、`文語` である。
- 表示と保存値の対応は次のとおり。`入力文字種` は表示と保存値が同一。`漢字変換モード` は表示5項目に対し保存値が `連文節`／`複合語`／`自動` の3値で、複合語系の下位選択は別キー `複合語変換詳細` に `固有名詞優先`／`氏名優先`／`地名優先` として書き込まれる。表示の `人名優先` に対し保存値は `氏名優先` である。`自動変換` へ切り替えても `複合語変換詳細` は直前の値を保持した。`変換タイプ` は `一般`→`一般`、`話し言葉`→`話し言葉`、`話し言葉関西`→`関西`、`話し言葉北海道東北`→`東北`、`話し言葉関東`→`関東`、`話し言葉中部北陸`→`中部`、`話し言葉中国四国`→`中四国`、`話し言葉九州`→`九州`、`文語`→`文語` で、GUIのGetは保存値をそのまま返し、PropertyAuxが表示文字列へ変換する。
- 非既定16値（文字種4、方法4、変換タイプ8）について「GUIで選択→OK→Save内容→store→再開UIのGet→再開UIの表示」を比較し、すべて一致した。方法は `複合語／固有名詞優先`、`複合語／氏名優先`、`複合語／地名優先`、`自動／地名優先（保持）` を保存し、再開UIは `複合語変換・固有名詞優先`、`複合語変換・人名優先`、`複合語変換・地名優先`、`自動変換` を表示した。変換タイプは `関西`、`東北`、`関東`、`中部`、`中四国`、`九州`、`文語` を保存し、再開UIは対応する `話し言葉…` の表示へ戻った。
- `文語` だけは、OK直後のstore即時読取が直前値 `九州` のままで、Save内容・再開後Get・再開後表示はいずれも `文語` だった。LEがstoreを非同期に書き換えるためと判断し、storeを最大10秒ポーリングする処理を追加して単独再実行したところ、`Save=文語`／`store=文語`／`Get=文語`／`再開UI=文語`、待ち時間0.0秒で一致した（`run-basic1-sweep-wengo-1`）。したがって16値すべてで往復が成立した。
- 選択肢間の依存は、方法の5値それぞれで変換タイプを `一般` に戻してポップアップ全件を取得して調べた。5つの方法すべてで変換タイプの選択肢は同一の9項目・同一順序で、増減しなかった。方法を変えても変換タイプの現在値は `一般` のままで、3つの OptionMenu は常に sensitive だった。方法の変更で連動して書き換わるのは `複合語変換詳細` のみである。逆方向（変換タイプを9値巡回）でも方法の表示と sensitive 状態は不変で、バイナリ解析上の `CInputCnvMain` の Set/GetProperties とも整合した。
- fresh store の初期値は `ひらがな`／`連文節`（表示は `連文節変換`）／`一般`、`複合語変換詳細=固有名詞優先` である。無操作でOK（`run-basic1-noop-1`）はSave・store・再開Get・再開UIとも初期値のままだった。未編集で「初期値に戻す」→OK（`run-basic1-default-only-1`）は値が変化せず、`page19_default_restored_initial=true`、OK後の再開UIも初期値と一致した。非既定値へ変更後に「初期値に戻す」→OK（`run-basic1-alt-default-1`）は3項目とも初期値へ戻り（`ひらがな`／`連文節変換`／`一般`）、OK後の再開Get・再開UIも初期値と一致し、変更値は保存されなかった。
- 保存後のworker再起動は別runで確認した。`run-basic1-alt-1` はproxy／workerが `108, 113` から `467, 469` へ置換し、再開後の値は `半角カタカナ`／`自動変換`／`文語`。`run-basic1-retain-1` は `108, 113` から `419, 421` へ置換し、`全角英数`／`複合語変換・人名優先`／`話し言葉関西`。`run-basic1-edge-1` は `107, 112` から `393, 395` へ置換し、`半角英数`／`連文節変換`／`話し言葉北海道東北`。いずれも `restart_confirmed=true` で、再起動後も設定値が保持され、Getとstoreも一致した。特に retain では `漢字変換モード=複合語` と `複合語変換詳細=氏名優先` の組合せが再起動後も保持され、再開UIは `複合語変換・人名優先` と表示した。
- ページ外への既知影響として、OKが全ページ分のSaveを送るため、`シフトスペースキー全角入力` が `00101` から `11111` へ変化し、次の11キーがstoreに追加された: `ATOKメニュー表示`、`スペースキー／シフトスペースキー全角入力トグル`、`修復候補の使用`、`半角全角候補の自動追加`、`同音語用例の表示`、`同音語用例の遅延表示`、`推測変換詳細モード`、`校正支援謙譲語と尊敬語の混同`、`確定アンドゥバックスペース送信`、`確定文節の訂正`、`解説表示`。`コメント境界マーク` は `《》` のまま変化しなかった。これらは本ページのスコープ外で未修復である。
- 手法上の注意として、OptionMenu は GtkButton（現在項目の文字列）として観測され、ポップアップ項目は GtkLabel として動的に列挙できる。GTK は現在項目をボタン位置に合わせるため可視部分だけでは全件が写らず、全件列挙は先頭項目を選んだ状態で行い、選択は `Home` → `Down`×index → `Return` が確実だった。オブザーバはGUIプロセスごとに `settings-widgets.json.<pid>` を作るため、PIDが3桁から4桁になると辞書順で古いファイルを選ぶことがあり、本ハーネスは表示中ウィンドウのPID（`xdotool getwindowpid`）でサンプルを選ぶよう修正した。保存後にGUIを閉じてもコンテナ側のPropertyAuxが残って設定ロックを保持し、次の再開が `another ATOK settings GUI is already active` となることがあるため、再開前に残存PropertyAuxを終了させた。失敗試行も `run-basic1-sweep-1`（サンプル選択の不具合）と `run-basic1-sweep-2`（残存GUIによる再開失敗）として証跡に残した。
- 証跡は本ディレクトリ配下の `runs/run-basic1-probe-1`（初期表示・初期Get・store初期値・sensitive）、`run-basic1-dep-3`（全選択肢のGUI巡回・sensitive・方法→表現の予備確認）、`run-basic1-noop-1`、`run-basic1-default-only-1`、`run-basic1-alt-default-1`、`run-basic1-alt-1`、`run-basic1-retain-1`、`run-basic1-edge-1`、`run-basic1-sweep-3`（非既定15値の往復）、`run-basic1-sweep-wengo-1`（文語のstore反映待ちを含む再確認）、`run-basic1-cross-1`（方法5値それぞれでの表現ポップアップ全件）、失敗試行の `run-basic1-sweep-1`／`run-basic1-sweep-2` である。各runの `summary.json` に機械可読な結果、`*.png` に画面、`private/` にstoreスナップショットとプロトコル記録が入る。
- 使用workerは対象HEAD由来の `c19c2a8ff2fff6a34e14ad316409c0abab24104b4e539281937845746022b84e` を再利用した。隔離条件は、実行ディレクトリ `/tmp/opencode/defpage`、Xvfb上のGTK2ウィンドウ、本セッション専用ビルドのオブザーバ、実Fcitx5経由の実32bit LE（`worker_gui_role=native_propertyaux`）、純正 `/opt/atokx3/lib/client/xaux/PropertyAux`、Docker `--network=none`、製品マウント読み取り専用、runごとのfresh private store、ホストGUI・実ユーザーデータ不使用である。
- 制約: 本検証は設定値の往復確認であり、各文字種・変換タイプを選んだ状態での実際の入力・変換結果（変換品質）は確認していない。スイープ本体（`run-basic1-sweep-3`）ではworker再起動を行っておらず、再起動は alt／retain／edge の3 runで別途確認した。`save_ack_observed` は本ハーネスが自前でOKを押すため初期値 false のままだが、Save内容・store・Get・再開UIの一致によりSave成立を確認している。`複合語変換詳細` を単独で編集するUIは本ページに無く、方法の複合語系項目を選ぶことで連動設定される。また本検証はXvfb上のX11 GTK2 PropertyAux経路であり、実Wayland／KWin／XWayland、実デスクトップ、実アプリへの入力・変換効果は未確認で、実デスクトップ入力確認とは扱わない。既存証跡は上書きせず本項のみ追記し、コードの変更、stage、commitは行っていない。

## 2026-12-12 入力・変換「シフトスペースキー全角入力」codec-3 bitmask readback追加

- `/tmp/opencode/defpage/evidence-shiftspace-20261212-1/RESULT.md` に基づく追記。作業開始時HEADは `bc1355e`（`Document basic setting menu readback`、ブランチ `fix/property-default-readback`）で、今回の編集は下記のsource・test・本項のみ。stage／commitは行っていない。
- 修正前実測（RESULT.md §6、隔離実GUI・実32bit LE・純正GTK2 PropertyAux）: 「入力・変換」内側 `1/20`「入力補助」ページの OptionMenu「Shift+スペース」は `スペースの逆`／`常に半角` の2項目で、保存値は5桁binary。`スペースキー全角入力` 側はstore・Get・再開UIが一致したが、シフト側は**Save・storeが正しくてもGetだけが壊れて**いた。fresh storeの時点で `シフトスペースキー全角入力` は `00101` なのに初期Getは `11111`（`noop-3`）。OptionMenu「常に半角」で `00000` を保存しても、再開Getは `11111`、再開UIは `スペースの逆` に戻って見えた（`alt-1`／`edge-1`）。storeは再開後も `00000` のままで、Save経路と保持は正常、壊れているのは読み戻しだけだった。原因は `src/ipc/dicset_profile.c` の `bitmask_items[]`（当時18件）と `src/worker/main.c` の `bitmask_key_name()`（当時18件）に本キーが無く、`BITMASK_KEY_LIMIT` も18だったことである。whitelist外のcodec-3 bitmaskはこの実行環境ではATOKOPENPARM未seedのためLEが全bit ON（幅5なら `11111`）を返し、その値がGUIへそのまま渡っていた。
- 関連トグルと別キーへの影響（RESULT.md §3・§4・§6）: 同ページの `スペースキー／シフトスペースキー全角入力トグル` はcodec 2 enum（`しない`／`する`）であり、bitmask whitelistへは加えない。このトグルは、スペース側が全bit ONで補数が退化するケースをOptionMenu item 0と区別するために立つ（`retain-1` で `する` を実測）。OptionMenuの選択は `スペースキー全角入力` を変更せず、スペース側を変えるのはラジオ3個だけだった。本ページでSaveにより変化したのは `スペースキー全角入力`・`シフトスペースキー全角入力`・上記トグルのみで、`固定入力確定優先` 等の他キーは全run不変だった。Save経路はGUIの送信文字列をそのままstoreへ書く別実装のため変更していない。
- 修正は最小限に限定した。`src/ipc/dicset_profile.c` の `bitmask_items[]` へ `{"シフトスペースキー全角入力",5}` を追加し、`src/worker/main.c` の `bitmask_key_name()` へ同キーを追加し、同時Getの出力上限 `BITMASK_KEY_LIMIT` を `18` から `19` へ増やした。あわせて実件数と合わなくなった「eighteen entries」「eighteen empirically confirmed items」のコメントを19件へ更新した。whitelist外＝LE値保持、storeに無い＝LE値保持、不正幅・非2進を拒否する既存の安全側規則、重複キー・別section・通常role・書込み不能adapterの拒否条件は変えていない。変更sourceのSHA-256は `src/worker/main.c` `910cc92765af3f742bb08cd2f001c1f806887dccd7976d62cf49d2c388912f15`（修正前 `0449c6d7a0977fad15548b9b21c5b955918ff971ff095c450c150aeb8587b348`）、`src/ipc/dicset_profile.c` `d65c98d3f5f632c357e5d8baf4b5f71f2ad1c31475b653d2cff65b877751467b`（修正前 `b21f24917ea55353223ed67add6e7ed9c099ba386ce5f51f5d50ad3f092e4295`）。`dicset_profile.h` は未変更（`20710e7f470f0cec48e6c295ddb13795294b81416114fcb2b64506441f5b4d5f`）。
- RED: 親が追加した `tests/unit/test_bitmask_profile.py::test_shift_space_bitmask_readback` は変更せず保持した。HEADの `dicset_profile.c`（修正前 `b21f2491…`）を工作領域へ複写して同テストをDockerで実行し、正当値4件（`00101`／`00000`／`11111`／`10101` が `(0, 値)` でなく `(1, unchanged)`）と不正値4件（`''`／`0010`／`001011`／`0010x` が `(-1, unchanged)` でなく `(1, unchanged)`）の**計8失敗**を再現した（`/tmp/opencode/coder-shiftspace-20261212-1/red-profile.log`、exit 1）。欠落キーが `(1, unchanged)` となる既存期待はそのまま通る。
- GREEN: 同一の隔離m32 Docker（`atok-x3-fcitx5-m32:resolute`、`--network=none`、`--user=1000:1000`、`--read-only`、`--cap-drop=ALL`、`--security-opt=no-new-privileges`、repo／IIIMF source read-only、`/tmp` のみ書込み可tmpfs）で、`tests/unit/test_bitmask_profile.py` は**16/16 PASS**（既存15＋新規1）。`test_dicset_profile` はPASS。`test_bitmask_worker` はplain・ASan／UBSan／LSanともPASS。`tests/unit/test_bitmask_bulk_worker.c` はGUIと同じ106 keyを維持したまま `settings[]`・fixture・`STORED[]` へ `シフトスペースキー全角入力=00101` を追加し、内訳を「19対象＋87の無関係key」へ更新した。**106-key一括Getで19対象が共存し、`00101`（全bit ONの `11111` でも全OFFの `00000` でもない非対称値）が保持される**こと、既存の欠損キーLE値維持、不正幅での失敗、重複キー、別section、通常role、書込み不能adapterの拒否が維持されることをplain・ASan／UBSan／LSanで確認した（同一ディレクトリ `/tmp/opencode/coder-shiftspace-20261212-1/` の `green-bulk-plain.log`／`green-bulk-asan.log`、`green-worker-plain.log`／`green-worker-asan.log`、`green-profile.log`、`green-dicset.log`）。
- 未解決の既知問題（RESULT.md §10・本変更のスコープ外）: (1) シフト側に「常に半角」を選んだ設定は、本修正でGetがstore値を返すようになるが、**修正後の実GUI往復は親が別途確認する**（本項は単体・worker fixtureのみ）。(2) Shift+スペースを押した際の実際の変換結果（入力動作への効果）は未確認で、本件は設定値の往復のみ。(3) `コメント境界マーク` の Save `《》`／Get空は `CCommentSet`（シート `0x300`）の別系統で未修復（本証跡の6 runでも14箇所でSave `《》`／Get空が残る）。**本証跡（対象6 run）のSave/Get不一致としては、この `コメント境界マーク` のみが残る**。(4) ただし RESULT.md §10 が「他ページの既知破壊」として併記する `推測変換候補の表示頻度` の `0`→`65535` は**修正前の履歴**である。現HEADでは commit `65dd1cb`（Fix prediction settings readback）の `dicset_profile_prediction_frequency()` により `0`／`1`／`2` を正しく返し、本証跡の全runでも `推測変換候補の表示頻度` は一貫して `"0"` で `65535` は1件も観測されない。同じく `次候補表示までの変換回数` の `2`→`65535` も commit `8cf3947`（Fix candidate display threshold readback）で修正済みである。したがってこれら2キーは今回の未解決に含めない。**「未解決が `コメント境界マーク` のみ」というのは本証跡の対象runのSave/Get不一致に限定した意味であり、connector全体の未解決事項を網羅しない。全体としては `候補表示拡大倍率` の `100`→`200`、省入力データの初期値、表示名メタデータ等も別途未解決である。**
- 制約: 本項のRED／GREENはDocker内の単体・worker fixtureとprofile helperの結果であり、実GUI・実Fcitx5・native Wayland／KWin／XWayland・実ユーザーstoreの入力確認とは扱わない。RESULT.mdの隔離実GUI実測はXvfb上のX11 GTK2 PropertyAux経路で、修正前の現象確定とトグル・別キー影響の把握に用いたものである。ホストGUI、ユーザー設定、製品バイナリ、製品辞書は使用・変更していない。既存証跡は上書きせず本項のみ追記し、stage／commitは行っていない。

### 2026-12-12 追加: 修正後の隔離実GUI再検証（evidence-shiftspace-20261212-2）

- `/tmp/opencode/defpage/evidence-shiftspace-20261212-2/RESULT.md` に基づく追記。前項の未commit修正を含む現worktree（HEAD `bc1355e`）から新workerをビルドし、実GUI・実32bit LE・純正GTK2 PropertyAuxで `シフトスペースキー全角入力` のGet読み戻しがstore値に一致することを確認した。証跡ディレクトリは新規・一意で、既存証跡（`…-20261212-1`）は上書きしていない。リポジトリの編集・stage・commitは行っていない。
- workerはDocker `atok-x3-fcitx5-m32:resolute` 内で現worktreeを読み取り専用マウントして新規ビルドした（`--network=none --user=1000:1000 --read-only --cap-drop=ALL --security-opt=no-new-privileges`、repo `/work:ro`、IIIMF `/external:ro`、証跡のみ書込み可、`IIIMF_SOURCE_DIR=/external/source/trunk ATOK_WORKER_BUILD_DIR=/out/artifacts/worker sh tools/build_worker.sh`、終了値0）。workerは `artifacts/worker/atok-worker`（SHA-256 **`3041b26805d94efa969ca8bcbc0f6729e62f83171b1be1a8a91b0547b33a07a4`**、641,720バイト）。変更sourceは `src/worker/main.c` `910cc92765af3f742bb08cd2f001c1f806887dccd7976d62cf49d2c388912f15`、`src/ipc/dicset_profile.c` `d65c98d3f5f632c357e5d8baf4b5f71f2ad1c31475b653d2cff65b877751467b`、`dicset_profile.h` は未変更 `20710e7f…` で、前項記載と一致する。新workerのバイナリ内にUTF-8 `シフトスペースキー全角入力` が2箇所（worker判定＋profile whitelist）あり、修正前workerは0箇所だった。
- 隔離条件は全8 runで満たした: Xvfb 1280x900x24上のGTK2ウィンドウをXTestで操作、実Fcitx5経由の実32bit LE（`worker_gui_role=native_propertyaux`）、純正 `/opt/atokx3/lib/client/xaux/PropertyAux`、`--network=none`・`--read-only`・`--cap-drop=ALL`・`--security-opt=no-new-privileges`・UID／GID 1000:1000、製品ランタイム読み取り専用、runごとのfresh private store、ホストのDISPLAY／Wayland／session bus／HOME不使用、実行コンテナ内にsourceリポジトリ非表示、終了時uninstallと専用store保持確認。各runで `real_gui`／`real_le`／`real_fcitx_engine`／`network_none`／`product_readonly`／`fresh_private_store`／`host_display_used=false`／`host_home_used=false`／`runtime_source_repo_visible=false`／`uninstall_completed=true`／`worker_exit_status=0` を確認した。run後の隔離workrootは `/tmp` 容量対策で削除し、storeスナップショット・スクリーンショット・summary・worker frameは保持した。
- 初期表示: fresh storeの `スペースキー全角入力=11010`／`シフトスペースキー全角入力=00101`／トグル未保存に対し、初期Getはそれぞれ `11010`／**`00101`**／`""`。修正前に観測された初期Get `11111` は再現しなかった。無操作OK（`noop-1`）でも `00101` がSave・OK後store・再開Get・再開store・再開GUIのすべてで保持された。
- 「常に半角」`00000`（`alt-1`）はSave・store・再開Getとも `00000` で、worker再起動後の再開UIは**「常に半角」**になった。修正前の「保存値 `00000` なのに再開UIがスペースの逆へ戻る」現象は再現しなかった。ラジオ3値（`入力文字種と同じ`／`常に全角`／`常に半角`）× OptionMenu2項目（`スペースの逆`／`常に半角`）の全6組合せを実測し、Save・OK後store・再開Get・再開store・再開UIがすべて一致した。トグルは「常に全角＋スペースの逆」（`retain-1`、スペース`11111`／シフト`00000`）の退化ケースだけ `する` となり、他は `しない` だった（`half-oppose-1` はシフト`11111`でも `しない` で、単なる全bit ONでは立たない）。OptionMenuの選択は `スペースキー全角入力` を変更せず、スペース側を変えたのはラジオだけだった。`edge-1`（常に全角＋常に半角）と `half-half-1`（常に半角＋常に半角）もUIまで一致した。
- 「初期値に戻す」→OKは、無変更時（`default-only-1`）も「常に半角」変更後（`alt-default-1`）も初期値 `スペースキー全角入力=11010`／`シフトスペースキー全角入力=00101`／UI「スペースの逆」へ戻り、`space1_default_restored_initial=true` を確認した。全8 runで実workerを停止・再起動し（`restart_confirmed=true`）、再起動後も `save == store(OK後) == 再開store`、`save == 再開Get`、`再開GUI == 保存時GUI` が成立した。
- 当該8 runの範囲では、本ページの明示変更以外の他ページキーstore変化は**0件**で、Get対象キーのうちSaveと再開Getが不一致だったのは `コメント境界マーク`（store `《》`／再開Get空、`CCommentSet` シート `0x300` の別系統）だけであった。`推測変換候補の表示頻度` は全run `"0"` のままで `0→65535` は再現せず、`次候補表示までの変換回数` `"2"`・`候補表示拡大倍率` `"100"`・`校正支援環境依存文字詳細` `"101"` もOK前後・再開後とも不変だった。したがって修正前証跡で「他ページの既知影響」とされた `シフトスペースキー全角入力` の `00101→11111` は本修正後の実GUIでは解消している。
- **ただし「他ページ値変化0／不一致は `コメント境界マーク` のみ」は本8 runに限定した観測であり、connector全体の未解決事項を網羅しない。** 全体では `候補表示拡大倍率` の `100`→`200`、省入力データの初期値、表示名メタデータ等も別途未解決である。
- 制約: 本検証はXvfb上のX11 GTK2 PropertyAux経路である。実Wayland／KWin／XWayland、実デスクトップ、実アプリへの入力・変換効果は未確認で、実デスクトップ入力確認とは扱わない。Shift+スペースを押した際の実際の変換結果（入力動作への効果）も未確認で、本件は設定値の往復のみ。検証workerは未commitの作業ツリーからビルドしたもので、commit済み成果物ではない。`save_ack_observed=false` は既知のハーネス側の癖で、Save frame・store・Get・UIの一致によりSave成立を確認した。ホストGUI・実ユーザーstore・製品設定・製品辞書は使用・変更していない。既存証跡は上書きせず本追記のみ行い、stage／commitは行っていない。

## 2026-12-12 入力支援ページ7行の不足分追試（行4〜6の個別OFF・初期復帰・再起動）

- `/tmp/opencode/defpage/evidence-page8-rows7-20261212-1/RESULT.md` に基づく追記。2026-12-11の入力支援3キー修正後検証では、7行一覧の行0〜3について非既定OFF・Save/Get/store・再表示・worker再起動・「初期値に戻す」を確認していたが、行4〜6は全runでONのまま観測されただけで、個別OFF・初期値復元・再起動後の保持の証跡が無かった。本項はその不足分を、HEAD `dfb9dd0e6fded5c74d128c864f037e54a21abd37`（開始時・終了時とも作業ツリーclean）から新規ビルドしたworkerで追試したものである。既存証跡は上書きしていない。
- workerはDocker `atok-x3-fcitx5-m32:resolute` 内で `--network=none --user=1000:1000 --read-only --cap-drop=ALL --security-opt=no-new-privileges --tmpfs=/tmp`、repoとIIIMF sourceを読み取り専用にして `IIIMF_SOURCE_DIR=/external/source/trunk ATOK_WORKER_BUILD_DIR=/out/artifacts/worker sh tools/build_worker.sh` でビルドした。worker `artifacts/worker/atok-worker` のSHA-256は `db51263c257158eee2e99066bf0df219a76b3d1a4aefa3a6b16503386cb50294`、641,720バイト。変更sourceのSHA-256は `src/worker/main.c` `910cc92765af3f742bb08cd2f001c1f806887dccd7976d62cf49d2c388912f15`、`src/ipc/dicset_profile.c` `d65c98d3f5f632c357e5d8baf4b5f71f2ad1c31475b653d2cff65b877751467b`。3キーのUTF-8文字列が新workerバイナリ内に各2回存在することを確認した。addon `atokx3.so` `56483d32e2425a1edb6d02d8e482bbd41c19a7f8cb32527ee2ca569e7545746e` とPropertyAux launcher `b414474f2d5bcd44404c67b4c258acf4a0c681b5eac063f5f141fd134ead357f` は検証済み成果物を再利用し、`656f9cb..HEAD` の差分にaddon側の変更は無い。
- 隔離条件は実Fcitx5、実32bit LE、純正GTK2 PropertyAux、Xvfbによる構成で、全採用runが `real_gui=true`、`real_le=true`、`real_fcitx_engine=true`、`network_none=true`、`product_readonly=true`、`fresh_private_store=true`、`host_display_used=false`、`host_home_used=false`、`runtime_source_repo_visible=false`、`worker_gui_role=native_propertyaux`、`uninstall_completed=true`、`private_store_preserved_on_uninstall=true`、`unrelated_files_preserved=true` を満たした。
- ページ同定は前節と同じ内側notebook 8/20、見出し ` 入力支援機能の設定を行います`、チェック5件、7行の一覧である。7行はすべて実GUIの `GtkTreeView` の `model_rows` から取得し、初期状態は全runで全行ON、`入力支援=する`、`長音・句読点の自動置換=1111` だった。
- ビット対応は個別OFFの保存値で確定した。行0・2（`自動修復ローマ字` の上位・下位ビット）を同時にOFFにすると `自動修復ローマ字=010`、行1だけでOFFにすると `101`、行3（`自動修復カナ` の最上位ビット）だけでOFFにすると `0111`、行4で `1011`、行5で `1101`、行6で `1110` となる。行0と行2は同時OFFのみで、単独OFFは取っていない。
- 追試runの値は次のとおり。いずれもSave値と再表示Get値が一致し、fresh private storeとも一致した（`page4_save_matches_get=true`、`page4_save_matches_store=true`、`store_reopen_mismatches=[]`）。
  - run A（保持、再起動なし）: 行0・2 OFFで `自動修復ローマ字=010`／`自動修復カナ=1111`。再表示GUIは行0・2のみOFFで、他の5行はONのままだった。`save_ack_observed=true`。
  - run B（保持＋worker再起動）: 行1・4 OFFで `101`／`1011`。実workerのPIDは `107,112` から `430,433` へ変化し、再起動後も同じ値だった。
  - run C13（保持＋worker再起動）: 行5・6 OFFで `111`／`1100`。PIDは `108,113` から `443,445` へ変化した。
  - run D（行4〜6 OFF後に「初期値に戻す」）: 押下で全7行がONへ戻り（`page4_default_restored_initial=true`、`page4_default_restored_nondefault=true`）、OK後のSave・Get・storeは `111`／`1111`／`1111`、再表示GUIも全行ONだった。`save_ack_observed=true`。再起動は行っていない。
  - run E（保持＋worker再起動）: 行6のみOFFで `111`／`1110`。PIDは `109,114` から `420,422` へ変化した。
  - run F（保持＋worker再起動）: 行5のみOFFで `111`／`1101`。PIDは `108,113` から `417,419` へ変化した。
  - run G（保持＋worker再起動）: 行3のみOFFで `111`／`0111`。PIDは `108,113` から `400,402` へ変化した。
- 再起動の範囲について、行1・4はrun B、行3はrun G、行5はrun F、行6はrun Eで確認した。行0・2はrun Aで再起動を行っておらず、既存の `run-page8-fix3key-restart-20261211-2` を根拠にした。同runは `自動修復ローマ字=000`（行0〜2をOFF）と `自動修復カナ=0111`（行3をOFF）で、PID `108,113`→`495,497` の置換後にSave/Get/storeと再表示GUIが一致している。したがって行0・2の再起動後保持は既存証跡、行1・3〜6は本追試が証跡で、run Aは現HEADでのSave/Get/store/再表示一致の追加確認である。
- 全採用runで再表示GUIの7行は保存時の行状態と完全に一致し（`default_reopen_tree_rows_match=true`、`default_reopen_changed_controls=[]`）、`worker_exit_status=0` だった。restart runの `save_ack_observed=false` は既知のハーネス側の癖で、Save frame・store・Get・UIの一致によりSave成立を確認している。Save/Get不一致は全採用runで既知の `コメント境界マーク`（Save `《》`／Get空、`CCommentSet` シート `0x300` の別系統）1件のみで、本ページの4キーには不一致が無い。
- run AとDでは、OKが全ページ分のSaveを送るため、既知の他ページキー11件（`ATOKメニュー表示`、`スペースキー／シフトスペースキー全角入力トグル`、`修復候補の使用`、`半角全角候補の自動追加`、`同音語用例の表示`、`同音語用例の遅延表示`、`推測変換詳細モード`、`校正支援謙譲語と尊敬語の混同`、`確定アンドゥバックスペース送信`、`確定文節の訂正`、`解説表示`）の追加と、Aでは `自動修復ローマ字` の意図した変更がstore差分として記録された。これらは本ページのスコープ外で判定対象に含めない。B／C13／E／F／Gでstore前後差分が空なのは比較時点のstore反映待ちの差で、本ページキーの一致判定には使っていない。
- 行4〜6は7行一覧の高さ114pxに対し初期表示ではビューポート外（行4 y=117、行5 y=146、行6 y=175）にあり、実GUI上でスクロールが必要である。ホイール連打やスクロールバー矢印クリックで可視化したrun（C、C2、C3、C5、C6diag、C7、C11）では、OKクリック時に純正PropertyAuxがSaveフレームを送らずに終了した。`worker-frames.json` にtype 11のSaveが無く、storeは既定のまま、クリック3秒後にはプロセスとウィンドウが消えていた。クリック座標は実ウィンドウ位置から再計算してもOK中心（`856,874`）と一致し、ボタンは `sensitive=true`、`mapped=true`、`visible=true` だった。C8diag／C10diagではクリック直前にPropertyAux（PID 133）とウィンドウが生存し、クリック後に消えることを確認したが、原因が製品側か合成イベント側かは切り分けていない。そのため採用証跡は、ツリーへフォーカスして `End` キーだけで行5・6を可視化したrun（C12、C13、E、F）に限定した。行4はホイールで可視化したBでも一致し、行4までのスクロールは問題なかった。この現象は設定値の不具合ではなく、隔離ハーネスと純正GUIの合成操作の組合せで生じた未解決の制約として残す。
- C4は固定socket名のproxyが複数世代で衝突し、workerが `socket/bind/listen ... Address already in use` でexit 2となった。ハーネス側の制約で、採用runは一意のsocketを使っている。
- 制約: 本追試はXvfb上のX11 GTK2 PropertyAux、実Fcitx5、実32bit LE、fresh private storeによる設定値の保存・読み戻し確認である。native Wayland、KWin、XWayland、実デスクトップ、実アプリへの入力・変換効果は未確認で、実入力確認とは扱わない。GUIの終了コードやGTK後処理の警告は成功・失敗の根拠にしていない。行5・6のEndキー限定のスクロールと、ホイール・矢印後の保存不能現象は未解決のまま残る。run終了後の隔離インストール用workroot（`/tmp/opencode/installed-gtk2-*`）は `/tmp` 容量対策で個別に削除したが、storeスナップショット、スクリーンショット、summary、worker frameは証跡内に保持している。repoの編集・stage・commitは行っていない。
- 証跡: 集約 `/tmp/opencode/defpage/evidence-page8-rows7-20261212-1/`（`RESULT.md`、`result.json`）、ビルド `/tmp/opencode/defpage/rebuild-dfb9dd0-page8rows-20261212-1/`（`build-manifest.json`、`logs/worker-build.log`、`artifacts/worker/atok-worker`）、ハーネス `/tmp/opencode/defpage/rows7-harness-20261212-1/`（`run_page8_rows7.py`、`run_page8_rows7_restart.py`）、採用run `run-page8-rows7-A-20261212-1`、`run-page8-rows7-B-20261212-1`、`run-page8-rows7-C13-endonly-56-20261212-1`、`run-page8-rows7-D-default456-20261212-1`、`run-page8-rows7-E-row6only-20261212-1`、`run-page8-rows7-F-row5only-20261212-1`、`run-page8-rows7-G-row3only-20261212-1`。スクロール診断・失敗runは `run-page8-rows7-C-20261212-1`、`...-C2-...`、`...-C3-...`、`...-C4-...`、`...-C5-...`、`...-C6diag-...`、`...-C7-row6-...`、`...-C8diag-...`、`...-C9diag-...`、`...-C10diag-...`、`...-C11-scrollonly-...`、`...-C12-endonly-scroll-...` を各ディレクトリに保持している。各runの主なファイルは `summary.json`、`page4-widgets-initial.json`、`page4-widgets-reopen.json`、`page4-*.png`、`worker-frames.json`、`private/store-before/`、`private/store-after-ok/`、`private/store-after-reopen/`、`private/settings-widgets.json.*`、`private/worker-argv.json`。

## 2026-12-12 入力・変換「半角全角変換」14行一覧のページ順・選択肢・読み戻し追試

- `/tmp/opencode/defpage/evidence-page11-rows14-order-20261212-1/RESULT.md` に基づく追記。検証したHEADは `05b7d9135c50f3e8b43b2a0919169983c9fe8f2e`（`Document input assistance list readback`、ブランチ `fix/property-default-readback`）で、本追記時点の作業ツリーはクリーンである。証跡ディレクトリは新規・一意に作成し、既存証跡（`evidence-page11-kigo3-20261211-1`、`evidence-page11-halfwidth-20261211-1` など）は上書きしていない。本項の追記以外にコード・文書の編集は行わず、stage／commitもしていない。
- 対象は「入力・変換」内側notebook `11/20`、見出し ` 半角全角変換の設定を行います`、一覧14行（親4行＋子10行）と対応する10キーである。行順は、親が 0 `カタカナ`、1 `英字`、2 `数字`、3 `記号`、子が 4 `(スペース)`、5 `() {} []`、6 `, .`、7 `" '`、8 `: ;`、9 ``# $ % & @ \ ^ _ ` |``、10 `~`、11 `* + - / < = >`、12 `! ?`、13 `。 、 ・ 「」` で、実GUIの一覧表示と一致した。
- 親行0〜2は独立した設定で、4選択肢 `しない`／`半角`／`全角`／`学習` を実アクセラレータ（Alt+N/S/F/R）で各行とも切り替えられた。選択後も一覧の選択行は維持され、対応するラジオだけがONになった。親行3 `記号` は子行4〜13の親グループで、初期状態でも行3を選択した状態でもアクティブなラジオを持たず、独立した設定値を持たない。これは純正画面の構造であり、connectorの不具合ではない。
- 子行10行は、非既定の代表配置で4選択肢すべてが出現し、再表示が保存された3つの文字集合（半角・全角・学習）と10/10で整合した。OK後のSave・Get・storeは一致し（`page11_save_matches_get=true`、`page11_save_matches_store=true`）、保存された10キーは `半角全角変換=する`、`半角全角カタカナ指定=半角`、`半角全角英字指定=学習`、`半角全角数字指定=しない`、`半角記号指定文字=" "`、``全角記号指定文字="(){}[]#$%&@\^_`|"``、``学習記号指定文字=",.:;*+-/<=>!?"``、`入力中文字への半角全角変換適応=しない`、`ユーザー単語への半角全角変換適応=する`、`後変換操作への半角全角変換適応=しない` だった。再表示は行0 `半角`、行1 `学習`、行2 `しない`、行3 `なし`、行4 `半角`、行5 `全角`、行6 `学習`、行7 `しない`、行8 `学習`、行9 `全角`、行10 `しない`、行11 `学習`、行12 `学習`、行13 `しない` である。
- 非既定配置でのOK後、実workerを停止して新世代（PID 107/112 → 1806/1808、`generation-HzsYaY`、`worker-real-1806.sock`）へ再起動しても、Save・Get・store・再表示は一致した（`killed=true`、`restart_confirmed=true`、storeのafter-okとafter-reopenは同一SHA-256、worker exit status 0）。このrunは再起動を伴うため `save_ack_observed=false` だが、`worker-frames-before-restart.json` にSave要求（session 2、type 11）と10キーの値が記録されており、Save不成立ではない。
- 初期状態（fresh store）は行0〜2が `学習`、行3が `なし`、子行4・10・13が `しない`、それ以外の子行が `学習` で、fresh storeの `学習記号指定文字`（ASCII記号31文字）を反映していた。修正前証跡のように子行が全行 `しない` になることはない。初期値の10キーは `半角全角変換=する`、カタカナ・英字・数字指定がいずれも `学習`、`半角記号指定文字=""`、`全角記号指定文字=""`、``学習記号指定文字="!"#$%&'()*+,-./:;<=>?@[\]^_`{|}"``、`入力中文字への半角全角変換適応=しない`、`ユーザー単語への半角全角変換適応=する`、`後変換操作への半角全角変換適応=しない`。
- 「初期値に戻す」→OK→再開では、親3行と子10行を含む14行が初期表示の並びへ戻り、10キーすべてSave=Get=store だった（`default_reopen_checks_match=true`）。適用後の `学習記号指定文字` は fresh の31文字と文字集合・多重集合が同じで並び順だけが変わり、修正前証跡で観測された引用符の重複（31→32文字）は現HEADでは再現しなかった。これは製品GUI側の正規化であり、読み戻し欠落ではない。
- 直接編集の可能性は、親行0、子行4、記号親行3を選択したうえでダブルクリックして確認した。いずれも選択行は変わらず、新規ウィンドウ・`GtkEntry`・編集ダイアログは出現せず、ページ内の `entries` は初期・操作後とも空だった。この一覧に文字列を直接タイプする編集UIは無く、値の変更はラジオ選択（しない／半角／全角／学習）による。storeファイルを外部ツールで直接編集する経路はGUIの機能ではなく、本検証でも実施していない。
- 現HEADでは、fresh store 113キーから124キーへ増え、削除0件、本ページの明示変更以外の他ページ値変更は0件だった。追加された11キーは従来と同じ（`ATOKメニュー表示`、`スペースキー／シフトスペースキー全角入力トグル`、`修復候補の使用`、`半角全角候補の自動追加`、`同音語用例の表示`、`同音語用例の遅延表示`、`推測変換詳細モード`、`校正支援謙譲語と尊敬語の混同`、`確定アンドゥバックスペース送信`、`確定文節の訂正`、`解説表示`）。Save/Get不一致として残ったのは既知の `コメント境界マーク`（Save `《》`／Get 空、`CCommentSet` シート `0x300` の別系統）だけで、旧証跡の `推測変換候補の表示頻度`（`0`→`65535`）は現HEADでは再現しなかった。旧証跡で報告された `シフトスペースキー全角入力` `00101→11111`、`句読点変換文字種` `1011→1111`、`校正支援環境依存文字詳細` `101→111`、`次候補表示までの変換回数` `2→65535` も本ページの操作では再現しなかった。これらは後続コミットでoverlay対象に追加されたキーで、本ページ固有の変化ではない。以上の他ページ事項は本項のスコープ外で、未修復のまま残る。
- 未検証・制約として、(1) 親チェック `半角全角変換を有効にする(_V)` をOFFにした状態のSave/Get/storeは再取得していない。(2) 子行4〜13の全行×4選択肢を一括で切り替えるマトリクスは、ハーネスの行選択とnative worker proxyの120秒制約により完走できず、4選択肢の出現と10行の保存集合整合は確認したが、各行×各選択肢の全組合せは未完了である。(3) 行13 `。 、 ・ 「」` を全角へ切り替える個別確認は現HEADで再実行しておらず、全角集合 `｡､･｢｣` としての保存は修正前証跡（HEAD `86e0047` clean）の記録に留まる。(4) storeファイルを外部エディタで書き換えた場合のGUI表示は未確認である。(5) 一括配置の目標行選択が定まらず、行1・8ではラジオ操作直後の観測値とOK時の保存値が一致しなかったため、途中の目標記録は採用せず、OK後のSave・store・再起動後の再表示で判定した。
- 不採用runはハーネス側の制約として `failed/` に分離した。`matrix-20261212-1` はスクロール行のクリック座標式が外れて全行が `selection did not settle`、`matrix-20261212-2` は一覧ダブルクリック後のEscapeがプロパティダイアログ自体を閉じた、`child-matrix-20261212-1` は行選択と120秒制約でrow 4〜7の途中終了である。`parent-direct-20261212-1` も同時実行した親マトリクス部は採用せず、直接編集確認の部分だけを採用した。採用したprobe／parent-direct-2／retain／default runはすべて worker exit status 0 で完了しており、これらは製品のSave/Get不具合ではない。
- ビルドは公式スクリプト `tools/build_worker.sh` を HEAD `05b7d91` のclean作業ツリーから Docker `atok-x3-fcitx5-m32:resolute` で行った（`--network=none --user=1000:1000 --read-only --cap-drop=ALL --security-opt=no-new-privileges --tmpfs=/tmp`、ソースとIIIMFは読み取り専用、`/out` のみ書込み可）。worker `artifacts/worker/atok-worker` のSHA-256は `133e2a2a9c48695ffb43dabec565f0af58cbe5c477f77506c1a230717762683f`（641,720バイト）。addon `atokx3.so` は `56483d32e2425a1edb6d02d8e482bbd41c19a7f8cb32527ee2ca569e7545746e`、PropertyAux launcher は `b414474f2d5bcd44404c67b4c258acf4a0c681b5eac063f5f141fd134ead357f` を検証済み成果物から再利用した。HEADと `dfb9dd0` の差分は `docs/evidence/REPORT.md` のみで、`src/worker/main.c`・`src/ipc/dicset_profile.c`・`src/ipc/dicset_profile.h` のSHA-256は一致し、workerバイナリの差はbuild-idとdebug_line_strの32バイトに限られて `.text`・`.rodata`・`.data`・`.data.rel.ro`・`.bss` はすべて一致した。
- 隔離条件は、Xvfb `:99`（1280x900x24、`-nolisten tcp`）上の純正32bit GTK2 PropertyAux、実Fcitx5、実32bit LE、runごとのfresh private storeで、`isolated_install_completed=true`、`network_none=true`、`product_readonly=true`、`host_display_used=false`、`worker_native_gui_arg=true`、`worker_gui_role=native_propertyaux`、`unrelated_files_preserved=true`、`private_store_preserved_on_uninstall=true`、`worker_exit_status=0` を実測した。ホストGUI、ホストHOME、実ユーザーstore、製品設定は使用・変更していない。`normal_input_after_gui=false`。
- 制約: 本検証はXvfb上のX11 GTK2 PropertyAux経路であり、実Wayland／KWin／XWayland、実デスクトップ、実アプリへの入力・変換効果、実際の半角全角変換結果は未確認で、実デスクトップ入力確認とは扱わない。ページ外の既知不一致（`コメント境界マーク`）と、`_V` OFF・子行の全組合せ・行13の個別全角は未検証のまま残る。既存証跡は上書きせず本項のみ追記し、コード・文書の編集、stage、commitは行っていない。

## 2026-12-12 省入力データ表示名のGet保持と「初期値に戻す」の対象外確認

- `/tmp/opencode/defpage/evidence-page15-recheck-20261212-1/RESULT.md` に基づく追記。対象は「入力・変換／省入力・推測変換／省入力データ」ページ（notebook 15/20）で、作業開始時HEADは `838a57878a072c5bf64bf162672d99d6542c9bec`（作業ツリーclean）。既存証跡は上書きしていない。
- `RESULT.md` に記録された実測は、隔離Xvfb上の純正32bit GTK2 PropertyAux、実Fcitx5、実32bit LE、`--network=none`、製品／runtime読み取り専用、runごとのfresh private store、UID／GID 1000、ホストGUI／ホストHOME不使用の条件で行った。全採用runで `real_gui=true`、`real_le=true`、`real_fcitx_engine=true`、`network_none=true`、`product_readonly=true`、`fresh_private_store=true`、`host_display_used=false`、`host_home_used=false`、`worker_gui_role=native_propertyaux` を確認している。
- **表示名メタデータの実測**: 現行workerは保存された4番目の表示名をGetで返さず `ON,1,atokkh.dar,` のようなcanonical形式だけを返していた。そのためGUIの無変更OK後にstoreの表示名5件が空になった（`noop-orig` run、損失5件）。テスト専用workerで保存済み表示名をGetへ戻すと、`システムデータ１`〜`５` の表示名がGet・Save・store・再起動後Get・再開UIで5件とも保持され、損失は0件だった（`candidateA-noop`／`candidateA-restart` run）。空枠 `システムデータ６` のGetは従来どおり空文字で、表示名を捏造していない。worker再起動は `107/113→307/310` で確認した。
- **「初期値に戻す」の実測**: 一覧5行を変更した後に `初期値に戻す` を押しても、5行のON/OFF・名前・表示名は戻らなかった（`page15_rows_reverted_by_default=false`、`page15_default_restored_initial=false`、2回押下も同じ）。押下中にAUX_GET／AUX_SAVEは発行されず、`推測変換詳細モード` だけが `111→011` になった。静的解析では `CAbbrevDataSet::OnButtonDefault` が `SetDefault(this,1,0x2000)` を呼び、`0x2000` 経路は profitem `0x708` だけを既定値 `6` に戻す。一覧行は `0x835..0x852` の別itemであり、この既定値処理の対象外である。したがって、**`初期値に戻す` が一覧5行を戻さないのは製品GUIの仕様**であり、connectorのGet不具合ではない。connector側でfresh既定5行をhardcodeしてSave値からリセットを推測する修正は、ユーザーの追加・並べ替え・表示名を破壊するため行わない。この制約は今後も「初期値は共有キーの既定値だけを戻し、一覧は戻さない」と正確に説明する。
- **並べ替えと3フィールド保存**: 実GUIの `↑上へ`／`↓下へ` は成立し、OK後のSave・store・再開Get・再開UIが一致した。移動した行だけが `ON,1,basename`（3フィールド、末尾commaなし）で保存される場合があり、これは製品GUIの `g_PathInfo[3]` がNULLになる経路である。connectorのworkerは3フィールドを空表示名として受理し、次のGetを `ON,1,basename,` に正規化する。connector側で4フィールドへ書き換えたり、表示名を捏造したりしない。
- **追加・削除ダイアログ**: `追加・削除(_A)...` は実モーダルを開き、追加・削除・キャンセルが動作した。ダイアログ内の操作だけではstore SHA-256が全段不変で、本体プロセスも生存した。今回のHEAD・隔離環境ではSIGSEGVは観測していない。ただしOKによる追加・削除の保存とファイル指定追加は未検証である。
- **実装**: 上記の候補Aを、`src/ipc/dicset_profile.c` の `dicset_profile_abbrev_value` の最小拡張（検証済み `label`／`label_length` の公開）と `abbrev_get_reply` の `ON|OFF,1,basename,label` 生成として実装した。対象は `[省入力データ]` の正規 `システムデータ１..３０` のみで、`ユーザーデータ`、他section、通常role／DICUT role、Save経路、storeの書換えは変更しない。3フィールド／末尾commaのみの値は従来のcanonical末尾commaを維持する。
- **安全条件**: 表示名の上限は **255 UTF-8バイト** とし、256バイト以上は `detail=label_length` でGet全体をfail-closedにする。純正PropertyAuxの既存静的解析で確認された固定バッファ（追加・削除のname `0x104`、`GetAbbrevDataTitle` の `0x181`）より小さい保守的上限で、factory表示名（約24〜51バイト）には十分な余裕がある。余分な5フィールド以上、表示名内カンマ、制御文字、UTF-8不正、basename空、flag不正、type不正も従来どおりfail-closedである。owner／UID／mode／symlink／role／token／個数／順序／重複／readonlyの既存保護は維持している。
- **検証**: Docker `atok-x3-fcitx5-m32:resolute` のm32で、`tests/unit/test_dicset_profile.c` と `tests/unit/test_abbrev_readback_worker.c` をplainおよびASan／UBSanでビルド・実行し、すべてPASSした。255バイト境界の受理、256バイトの拒否、3フィールド／末尾comma、並べ替え後のキー順、4フィールド表示名のGet保持、空枠・明示空・欠落の区別、非GUI roleの非overlay、相関不正（token・個数・順序・重複）、不正profile、保存bytes不変を確認した。ASan／UBSan実行時もリーク・未定義動作の報告はない。`tools/build_worker.sh` による実workerビルドもexit 0で、`atok-worker` はELF 32-bit i386、SHA-256 `10cd6eb05819868d1f7ba86e0d6f67f01e6549bf475e56d8aadc5cc0850b5116`（641,904バイト）だった。
- **制約**: 上記実測はXvfb上のX11 GTK2 PropertyAuxと合成storeに限定され、実Wayland／KWin／XWayland、実デスクトップ、実ユーザーデータでの確認ではない。**今回の実装後の実GUI往復（Get→表示→OK→Save→store→worker再起動→再開UI）は親が別途確認する。** 本項のコード・文書は未commitで、stage／commit／実環境導入は行っていない。
- 証跡: `/tmp/opencode/defpage/evidence-page15-recheck-20261212-1/`（`RESULT.md`、`analysis.json`、`build-manifest.json`、`patches/candidateA-test-worker.patch`、`summaries/`、`stores/`、`screens/`、`disasm/`、`scripts/`、`SHA256SUMS`）。本実装のDocker検証は `/tmp/opencode/abbrev-label-fix-20261212/out/` に成果物を保存した。

## 2026-12-13 省入力データ表示名上限の静的安全性追補

- 追加調査 `/tmp/opencode/defpage/evidence-page15-recheck-20261212-1/LABEL-255-BUFFER-JUDGEMENT.md` に基づく。前項の「0x104／0x181固定バッファより小さい」という説明は不正確だったため訂正する。0x104はbasename側の作業領域であり、labelの受信・並べ替え側は0x181（385バイト、NUL込み）、一覧表示領域は412バイトである。255バイトlabel単体はこれらに収まる。前項の履歴説明は削除せず、本追補で訂正を明記する。
- Save時には純正PropertyAuxのcodec7が4フィールドを512バイトの中間領域へ結合する。固定文字列およびNULを含めると、非空labelを返す場合の必要条件は `basename_length + label_length <= 505` UTF-8バイトである。したがってlabel 255単体でもbasenameが251バイト以上ならこの条件を超える。connectorはこの非空labelとの合計が505バイトを超えるGetを `detail=combined_length` で全体fail-closedとする。比較は `label_length > MAX - basename_length` 形式で加算overflowを避ける。label個別上限255は維持する。一方、3フィールド／空labelは従来のbasename互換性を保ち、合計制限を追加しない。
- 追加したprofile／workerテストは非空labelの合計505受理・506拒否、日本語のUTF-8バイト境界、長basenameでlabelが空の3フィールド互換を確認する。Docker `atok-x3-fcitx5-m32:resolute` のm32 plainおよびASan／UBSanでprofile・worker fixture双方がPASSし、GUI診断allowlist関連Python単体試験21件もPASSした。これらは合成入力の単体試験であり、PropertyAux・LEの実GUI往復、長値の実Save挙動や実store内の該当値の有無は未確認である。未確認挙動を安全と断定しない。
- 今回の訂正・実装・試験も未commit。静的根拠の対象PropertyAuxはELF32 i386、SHA-256 `a549526356fea898a6e3b8c3ee8fe6dde6e2ef2c1956c33e3a9ec1013c90912e`。元の追補ファイルに未確認事項と逆アセンブル参照先を記録している。
- 前項記載のworker build SHA-256は合計長制約を追加する前のビルドであり、この追補後のworker成果物を示すものではない。

## 2026-12-13 省入力 basename のLEパス上限・create/Save防御

- 原因根拠は `/tmp/opencode/defpage/findings-abbrev-path-overflow-20261213-1/FINDINGS.md`、実装指針は `/tmp/opencode/defpage/design-abbrev-basename-guard-20261213-1/DESIGN.md`。隔離実LE実測で `Safe_MakePath` がsystemdic prefix 28バイト＋basenameを260バイト領域へ無検査連結し、basename 231は正常、232はCREATE中に異常終了した。Get overlayだけではLEのcreate時profile読込より後なので防止できない。
- basename上限を **200 UTF-8バイト一律**とした。4フィールド値はlabelの有無にかかわらず、3フィールド値も同じ。Get parserは `detail=basename_length` で部分値なしに拒否し、native GUI Saveの正規 `0x04200004`／省入力データ／システムデータslotも `host_aux_get()` より前にE_REQUESTで止める。上限診断は固定文字列と上限値のみで、値本文を出さない。fresh kana Saveは `kana_save_allowed()` が同sectionを許可しないことをfixtureで確認した。
- Create前はnative private storeまたはlegacy storeを選び、owner・mode・regular file・nlink・nofollow・read race・1MiB上限を検査して読み取る。fresh-store専用tmpfs attestationは要求しない。parse成功時の正規slot検査とsection限定のraw scanの両方を実行し、危険値を肯定検出した場合のみE_STATEで拒否する。不存在は安全、不正profileやowner/mode等が不明な場合は固定警告のうえ許可する。storeへの書込み・修復・clampはしない。全create種別と普通の入力createに加えて、idle session rebuild／quarantine復旧にもpreflightを追加した。
- **検証**: Docker m32 plainとASan／UBSanで `test_dicset_profile`、`test_abbrev_readback_worker`、`test_native_gui_scope` を実行。200受理／201拒否、label空250拒否、basename250＋label255（combined505）拒否、実用名と255-byte label受理、parse不能な他sectionの不正UTF-8があっても対象sectionの危険値をraw scanが検出、危険なしのparse不能storeとmode不明storeを拒否しないこと、通常/native GUI/native DICUT createの危険値拒否と正常store通過、Save拒否時のhost呼出しなし／store bytes不変、200-byte Saveのhost通過を確認した。native GUI scopeはDockerの `/work` bind（tmpfsではないfilesystemであることを `fstatfs` で検査）にprivate storeを作り、preflightがtmpfs依存しないことも確認した。関連Python診断テスト21件、`git diff --check`、repository auditもPASS。
- `tests/unit/test_readonly_fop.sh` 全体はabbreviation/native GUIを含む先行worker testsを通過した後、既存 `test_candidate_key_readback_worker.c:97` の `rootfd>=0` assertionで停止した。ad-hoc runner環境のlegacy store root前提が満たされず、後続群は未実行である。保存ログは `/tmp/opencode/abbrev-label-fix-20261212/out/test_readonly_fop-basename-guard.log`。これは今回のbasename検査での失敗ではない。
- 未確認: connector管理外でgenuine GUIが危険値を保存する可能性、実GUI Save payloadのshape、custom systemdic prefix、実ユーザーストアでの表示名長値の互換、危険既存storeに対する実GUI UX。隔離実測の231/232境界は既定prefixに対するもので、200は余裕を取った保守上限である。危険storeが見つかった場合はconnectorが入力createを止めるだけで、自動修復しない。修復は利用者がバックアップ後に行う必要がある。
- 公式 `tools/build_worker.sh` もDocker m32でexit 0。最終成果物 `/tmp/opencode/abbrev-label-fix-20261212/out/worker-basename-guard/atok-worker` はELF32 i386、SHA-256 `1e36f7d86091f862615259fe0eff55da5fad5107cf84dc8b0d8f445a09ab1de6`。
- `LABEL-255-BUFFER-JUDGEMENT.md` に基づく直前追補の「空labelの長basenameは既存互換維持」「combined505受理」は、本項の原因確定後に撤回された方針履歴である。200一律上限ではcombined505値もbasename長で拒否される。全変更は未commit／未stageであり、実GUI導入はしていない。

## 2026-12-13 R1設計採用: basename上限を実測境界231へ更新

- 直前項の200バイト上限を、実測LE境界に合わせて**231 UTF-8バイト**へ変更した。既定systemdic prefix 28バイト＋basename＋NULがLE固定260バイト領域に収まる条件は `28+B+1<=260`。実隔離測定は231正常・232異常終了で一致する。prefixが28バイトより長いカスタム環境では上限が下がるため、231を普遍的な製品保証とはしない。
- parser/Get、native GUI Saveの転送前判定、parse成功時判定とraw scanのcreate前判定がすべて `DICSET_ABBREV_BASENAME_MAX=231` を共有する。3-field／空labelも例外ではない。保存bytesは書き換えない。
- label上限255と512-byte Save intermediateに由来するcombined505条件は維持。最大basename231＋最大label255は486バイトで505以内となり、両境界を同時に受理する。basename232はlabelの有無にかかわらず拒否、空label250も拒否する。以前の200上限境界テストは231/232へ更新した。combined505相当（basename250＋label255）はcombined条件内でも、basename上限により拒否される。
- **検証**: Docker `atok-x3-fcitx5-m32:resolute` m32 plain／ASan／UBSanでprofile、abbreviation worker、native GUI scope試験がPASS。境界231/232、日本語UTF-8 basename境界、basename231＋label255、空label250、combined505相当のbasename拒否、raw scan、Save 231通過・232未転送、実用名、非tmpfs native store、parse不明／mode不明の許可を確認した。関連Python試験21件、worker build、`git diff --check`、repository auditもPASS。
- `test_readonly_fop.sh` はR1更新後もabbreviation／native GUIを含む先行群を通過し、既存 `test_candidate_key_readback_worker.c:97` の `rootfd>=0` assertionで停止。legacy store root前提がこのad-hoc runnerで満たされず、後続群は未実行。ログ `/tmp/opencode/abbrev-label-fix-20261212/out/test_readonly_fop-basename-r1.log`。worker SHA-256は `b51c8976ac32c7d8c75994c81b42cc0995d985b99460299fbf124bd64e27fd98`（ELF32 i386）。
- 既存の危険storeをconnectorが自動修復・clampする処理は実装しない。入力不可時の利用者向け復旧手順などのUX案内は**次段階の未実装事項**である。実ユーザーストア、実GUI Save往復、28バイトを超えるカスタムprefixは未確認。commit／stage／製品導入はしていない。

## 2026-12-13 危険basename検出後のUX・復旧案（現状整理）

- **現状**: 既定systemdic prefix 28バイトを前提にbasename 231バイトを境界内、232バイトを危険値として肯定検出し、createをE_STATEで止める。上限超過の自動修復・切詰め・削除は未実装で、store bytesは変更しない。custom prefixが28バイトを超える場合の実効境界はより短い。
- **確認済み範囲**: read-onlyの合成storeシミュレーションでは、境界の判定、危険値の拒否、検査対象storeを変更しないこと、正常値へ戻した後の次回create許可を確認した。これは状態・制御フローのシミュレーションであり、実LEが危険storeから復帰することや、実PropertyAux/GUIで修復操作が完了することの確認ではない。実LE／GUI復帰は未完了で、実ユーザーデータも使っていない。
- **検討案**:
  - **R1 — 読取専用の案内**: 拒否理由、該当slot、バックアップ後に利用者が短縮／削除する手順を提示し、connectorは書き換えない。データ破壊リスクは最小だが、手動作業の誤編集と修復まで入力できない時間が残る。
  - **R2 — 明示同意付きの修復支援**: 利用者が対象slotと変更内容を確認し、事前バックアップ後に限定的な修復を行う。対象誤認、外部更新との競合、書込み失敗時の復旧、権限・原子性の検証が必要で、実装・検証負担が増える。
  - **R5 — 自動修復**: create前にconnectorが危険値を切詰める／削除する案。辞典名・順序・表示名を黙って変え、ユーザーデータを破壊し得るうえ、競合・部分書込み時の危険もあるため、現時点では採用せず未実装とする。
- どの案も決定・実装済みではない。特にR2/R5は安全な原子更新、バックアップ保持、同時更新、復元経路の設計と、隔離環境での実LE／GUI往復確認が先に必要。read-only simulationの成功を実LE／GUI復帰成功と表現しない。commit／stageなし。

### 2026-12-13 実LE・純正GUIでの危険basename復帰確認

- `/tmp/opencode/basename232-repair-realle-20261212T185330Z-1341169/FINDINGS-real-le-gui.md` に基づく。試験はネットワーク無効、製品/runtime読み取り専用、runごとのfresh private store、UID/GID 1000の隔離環境で、実LE・実Fcitx5・純正32bit GTK2 PropertyAuxをXvfb上のX11経路で起動した。実ユーザーstore、実HOME、ホストGUI、製品設定は使用・変更していない。
- 既定prefix 28バイト、basename 232バイトの危険値を3行含むstoreは、入力createが`E_STATE`で拒否され、GUI起動経路も使えなかった。workerは終了status 0で、値を含むstore bytesは試験前後で不変だった。
- 危険3行を削除した場合、および明示空値にした場合はLE create自体は成功したが、純正GUIは起動直後にSIGSEGV相当のexit 245となった。削除・空化は復旧手段として不採用。`OFF,1,,`もcreate後のGUI Getがtype104 `E_REQUEST`で失敗し、ページを表示できなかった。
- 危険値のフィールドを`OFF,1,,`へ置換する方法もGetに失敗した。危険basenameを231バイトへ短縮した場合だけはcreate、AUX Get、GUI 5行表示、無変更OK、Save、worker再起動、再表示まで一致した。ただし短縮名の辞書が存在しない場合はGUIに「存在しません」と表示された。
- GUIの「追加・削除」では既存system/current行が一覧に出ず、表示された既存行も削除ボタンが無効だった。したがって純正GUIから危険行を削除できるとは確認できず、ON/OFF切替もbasenameを変えないためcreate拒否を解除しない。
- UX方針として、行削除・空化・自動切詰めを既定修復にしない。必要なのは行数を維持して危険basenameを有効な短い値へ置換する、バックアップ・原子的更新・修復後再検査を伴う支援と、対象slot／バックアップ／修復手順を示す固定診断である。create検査だけでなく、実GUIのcreate/Get/表示確認も復旧判定に含める。修復支援は未実装・未試験。
- 231バイト境界は既定28バイトprefixに対する実測で、`prefix + basename + NUL <= 260`の境界に余裕がない。カスタムprefixが長い場合は231を適用できず、実行時prefixに応じた上限計算または余裕のある上限が必要。`[Other]`内の同長値は今回のsection限定scan対象外で、createを妨げず、変更もされなかった。
- 実Wayland／KWin／XWayland、実デスクトップ、実アプリへの入力効果、実ユーザーstore、カスタムprefixは未確認。create成功は入力成功を意味しない。今回のGUI試験はXvfb上のX11 GTK2経路に限定される。

## 2026-12-13 復旧CLIの実LE／純正GUI受入結果

- 証跡は `/tmp/opencode/abbrev-repair-acceptance-20261212T201047Z/`（`FINDINGS.md`、`FINAL_RESULTS.json`、`evidence-20261213.tar.gz`、`run_repair_acceptance.py`）。repo HEAD `967cd3a` のCLI/oracle読み取り専用copyを使用した。copyのSHA-256は `8ab51cb3…67d3`。oracleはDocker `atok-x3-fcitx5-m32:resolute` 内でビルドし、`ATOK_ABBREV_ORACLE` で指定した。
- 条件は実LE・実Fcitx5・純正32bit GTK2 PropertyAux、Xvfb上のX11、network none、製品読み取り専用、runごとのfresh private store、UID 1000。実ユーザーstore・実HOMEは使用していない。
- `danger3` seed（232バイト×3、231バイト×1、安全行、`[Other]`内の232バイトの値）に対し、dry-runはrc 0でslot 1〜3を計画し、各 `old_bytes=232`、factory basename `atokkh.dar`／`atoken.dar`／`atokeb.dar`、`new_bytes=10` と表示した。repairもrc 0、`action=applied`、対象slot 1〜3。backupのSHA-256はseedと一致する `a7d78998…3675f1c6`、修復後storeは `5e060707…55fcaca6`。
- 修復はworker停止後、`.connector-lock`解放後に実施した。workerは起動中にこのlockを保持するため、CLIとの同時実行はできない。実ユーザー環境での案内にはworker停止手順が必要である。
- 修復後はcreateで`E_STATE`にならず、AUX_GETは5行を返した。slot 1〜3はfactory basenameとlabelを用い、seedのON／OFF／ONを`keep-flag`として保持した。純正GUIは5行を表示し、slot 4の231バイトの名前も行として維持した（辞書がない旨の注記あり）。無変更OK→Save→worker再起動→再表示の各段で一致し、`get_matches_repaired_store`、`save_matches_get`、`store_after_matches_save`、reopen一致はいずれもtrue。exit 245はなく、worker最終exit statusは0。
- 行単位SHA-256ではslot 4の231バイトの行と`[Other]`の232バイトの行がseedから修復後、Save後、再起動後まで一致した。Save後にファイル全体のSHA-256が変化したのはLEによるstore再生成による。対照のdanger3は前回runと同一seed SHAを参照し、`CREATE→E_STATE→DONE`となりGUIは起動しなかった。
- `BadDrawable`は`xdotool windowclose`時のXエラーのみで、前回の成功run `repair_trunc`と同じ。起動直後のGUIのクラッシュは再現しなかった。今回のGUIはpassive observer付きであり、observerなしの純正起動は再実行していない。
- 結論: 復旧CLIによる復帰は、隔離実LE／純正GUIで成立した。ただしXvfb上のX11 GTK2に限られ、実Wayland／KWin／XWayland、実アプリへの入力効果、実キー入力・変換結果、カスタムprefixは未確認である。create／Get／Save成功を入力成功とは扱わない。実ユーザー環境への適用案内は、worker停止、backup、復旧手順の提示を前提に次段階とする。

## 2026-12-13 復旧CLI v1実装記録

- `tools/abbrev_repair.py` はdry-runを既定にし、`--repair` だけを更新経路とした。root実行を拒否し、native private storeの所有者・mode・symlink/hardlink・サイズを検査する。slot 1〜5の危険basenameをfactory basename/labelへ置換し、ON/OFFを保持する。slot 6〜30、行欠損、parse不正、factory file不在、prefix上限超過は拒否する。
- 修復前backupをO_EXCLで作成してfsyncし、同じdirectoryのtempをfsyncしてatomic renameする。更新前後を検査し、C parser harnessをテスト実行時に一時buildして更新後のparse/scan/slot結果を照合する。診断は固定tokenとし、元値本文を出力しない。
- テスト修正後の指定Docker試験は14件PASS。C oracle/Python parser parity（不正UTF-8・BOM・fieldcountを含む）、dry-run、keep-flag修復、backup、restore（修復と同じ排他lockを要する）、busy lock、slot6・missing rows拒否、不正行のmalformed_rows拒否を確認した。oracleはASan/UBSanでの不正入力往復でもリーク・異常終了なし。テストassertionおよび既存srcは変更していない。
- **未完了**: 実LE create、PropertyAux/純正GUIおよび実Wayland経路の受入は未実施であり、復旧成功とは扱わない。

## 2026-12-13 復旧CLIレビュー指摘①〜④の修正

- 対象は `tools/abbrev_repair.py`。通常のrestore／repair経路は維持したまま、次の4点を修正した。親は `tests/unit/test_abbrev_repair.py` に回帰テストを追加しfixtureを調整しており、テスト側の差分は親によるものである。srcは変更していない。変更は未commit。
- ① `--dry-run` と `--restore` の併用を引数エラー（rc 2）とし、storeのlstat・lock作成・読取り・書込みより前に拒否する。
- ② 置換対象を正規キー完全一致の `システムデータ１..３０` に限定し、LFのみを行区切りとして扱う。空白付きキー、先頭ゼロ、Unicode改行（NEL/LS/PS）、CRLF、その他の対象外バイトは保持し、書込み前に旧新の非対象行がバイト不変であることを検証する。
- ③ systemdic prefixのバイト長から実効上限 `min(231, 259-len(prefix))` を算出し、修復後basenameが上限を超える行が残る場合は、dry-runとrepairの両方で計画出力・`not_needed`・書込みより前に `path_too_long`（rc 4）で拒否する。231の固定上限は維持する。LEの実設定は自動取得せず、明示指定した `--systemdic-prefix` が実環境のsystemdic pathと一致していることが前提である。
- ④ `--slot` を修復対象に反映する。指定外に危険行が残る場合は計画・書込み前に `incomplete`（rc 4）で拒否し、指定なしは全危険slotを対象とする。修復可能な全危険slotを指定した場合は従来どおり成功する。
- **検証**: Docker `atok-x3-test:2604`、UID 1000、network none、repo読取専用で `python3 -m unittest -v tests.unit.test_abbrev_repair` を実行し、19件すべてPASS。dry-run/restore併用拒否、非正規行のバイト保持、長prefixでのdry-run／repair拒否、`--slot`指定外拒否と全危険slot指定成功、既存repair／restore／parser parityを含む。
- **未再実施**: 今回の修正後の実LE／純正GUI受入は行っていない。上記「2026-12-13 復旧CLIの実LE／純正GUI受入結果」は修正前commit `967cd3a` 時点の証跡であり、①〜④適用後の挙動を保証しない。実LE設定のprefix自動取得、カスタムprefix環境、実ユーザーstoreは未確認のままである。
