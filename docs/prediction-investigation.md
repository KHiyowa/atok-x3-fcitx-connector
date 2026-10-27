# 変換前の省入力・推測候補の調査

調査開始: 2026-10-24。対象HEAD: `78fce03`、ブランチ: `feature/abbreviation-prediction`。
当初は調査のみの依頼。**2026-10-25に「実装できそうなら実装」の承認あり**。安全な候補取得・選択・確定経路の確認後にREDテストとcoderへの実装委譲へ進む。ホスト設定変更・実ホームの製品設定変更・エージェントによる実GUI操作は行わない。

## 対象

利用者のいう省入力・推測変換は、Spaceなどの変換キーを押す前に、入力途中の文字に応じて候補が自動表示される機能。変換後の同音語用例や、設定画面の省入力データ一覧とは区別する。

2026-10-27追加承認: 単一候補の制限を外して返却候補をすべて表示し、純正の選択・確定キー操作と
Shift＋EnterのFcitx／ATOK責務をDisassemblerで解析して実装する。現在は調査開始段階であり、
複数候補・キー選択への対応済みを意味しない。候補数／index／世代を固定APIで照合し、正規LE
COMMITを選択候補全文と検証する。独自キー割当やFcitx側の直接文字列確定で代用しない。

## Fcitx5側: 標準候補窓で表示可能

MCPの `web-and-file.search_web` で検索し、`fetch_page_contents` で一次資料を確認した。検索スニペットだけでは判定していない。参照時点の上流commitを固定したリンクは以下。

- [InputPanel](https://github.com/fcitx/fcitx5/blob/456ff901705de75a979fa4b75b4be35edc73aeb9/src/lib/fcitx/inputpanel.h#L65-L71): `setClientPreedit` と `setCandidateList` は独立したAPI。Space押下済みという条件を要求しない。
- [CandidateWord／CandidateList](https://github.com/fcitx/fcitx5/blob/456ff901705de75a979fa4b75b4be35edc73aeb9/src/lib/fcitx/candidatelist.h): 候補クリックを `select(InputContext*)` でエンジンへ渡せる。未選択のcursor=-1も表現可能（CommonCandidateListの説明372行付近）。表示のために先頭候補を確定・選択する必要はない。
- [fcitx5-mozcの応答処理](https://github.com/fcitx/mozc/blob/78376a9d375d9e32a04cec0c90510795279fed79/src/unix/fcitx5/mozc_response_parser.cc): 入力応答にcandidate_windowがあればParseCandidatesへ渡し（403行付近）、Fcitx標準InputPanelへ候補一覧を設定する（462行付近）。focused_indexがない候補はcursor=-1（134行付近）。候補クリックはMozcの候補IDをエンジンへ戻す。
- [Mozcの候補protocol](https://github.com/fcitx/mozc/blob/78376a9d375d9e32a04cec0c90510795279fed79/src/protocol/candidate_window.proto#L214-L219): focused_index未設定のCandidateWindowをsuggestionと説明する。
- [Mozcの設定定義](https://github.com/fcitx/mozc/blob/78376a9d375d9e32a04cec0c90510795279fed79/src/protocol/config.proto#L333-L351): 「あ」入力時に「ありがとう」などを出す前方一致suggestを明記。履歴／辞書suggestの設定を持つ。

したがって、**Fcitx5そのものに変換前候補を表示できないという制約はない**。ただしFcitxがATOKの予測を生成するわけではなく、候補生成・取得・選択の意味はATOK側で確定させる必要がある。native Wayland／XWaylandの実GUI表示は、APIと他エンジンの実装例だけでは受入済みとしない。

これらの基本APIは[5.0.21のInputPanel](https://github.com/fcitx/fcitx5/blob/5.0.21/src/lib/fcitx/inputpanel.h)と[CandidateList](https://github.com/fcitx/fcitx5/blob/5.0.21/src/lib/fcitx/candidatelist.h)にも存在する。現connectorは `CMakeLists.txt` でFcitx5Core 5.1.19以上を要求しており、この機能の表示のために最新上流で追加されたAPIを必須にする必要はない。

## 現connectorとの接続点（source読取り）

- `src/fcitx5/engine.cpp` の `showCandidates`（1218行付近）は、現在のSNAPSHOTのvisibleと候補配列から標準InputPanelを構築する。Fcitxの独自描画窓を新造しなければならない構造ではない。
- 標準候補窓を使う案では、用例別窓のためのKWin geometry取得／layer-shell窓を予測候補用に追加する必要はない。ただし利用中のFcitx UI／frontendでの位置と操作は実機受入で確認する。
- 現LookupListは変換候補のglobal ordinal／pageを前提とし、クリックはLOOKUPへ戻す。予測候補が別の番号体系・通知なら、そのまま流用してはならない。
- `src/host/atok_adapter.c` の `aux_draw`（275行付近）は、通常候補0x81101001〜04、用例0x88100001〜03、電子辞典の一部を処理する。その他のBasicAux commandは未処理。これだけを根拠に予測候補が実際に発行されているとはしない。
- FEの2秒heartbeatはSTATEを送るだけ（`engine.cpp` 510行付近）。workerのW_STATE分岐は新しいLE操作を呼ばないため、仮に予測候補生成に専用triggerが必要なら、heartbeatで待つだけでは代替にならない。
- 省入力データ設定の空Getは別の既知問題（`docs/settings-coverage.md` §5.13）。空の再表示画面をOK保存してデータ設定を消す調査手順は使わない。

## ATOK側

指定Disassemblerの第一段調査が完了。管理外 `investigation/atok-prediction-analysis-20261024-01/FINDINGS.md` と `worker_fresh.log` を参照。

- BasicAux UnifyTipの `0x8a100003`（SetData）→`0x8a100001`（Show、type0）の通知を、変換キーなしの入力応答で確認。親も保存ログのreq104／200と通知境界を確認した。
- type0／DataNum1の実測形式は15整数・3文字列で、文字列0／1はラベル、文字列2が候補全文。req105の固定SET `0x8a001001` event1に対するLE正規COMMITが候補全文と一致することを確認。文字列をFcitx側で分割・確定する必要はない。
- 候補の発行はキー応答中のLE push。確認済みの経路にclient側idle timer／追加の生成queryは不要。ただし発火条件全体は未確定で、短い履歴では出ず、隔離した長い学習手順で出た。
- 複数候補の番号・取消し・純正キー操作は未確定。物理Downを候補選択に流用した試験では候補ではなく読みが確定しており、その流用は行わない。

**確認済み単一候補の取得・表示・クリック確定を初期実装し、隔離CLI・模擬Fcitx検証を完了。実GUI受入は未実施。** 複数候補は静的index対応が確認できても実測がないため対象外。入力世代・revision・snapshot照合を維持し、古いクリックを拒否する。

製品の解析証跡はリポジトリ管理外の `investigation/atok-prediction-analysis-20261024-01/` に保存する。ホスト `/tmp` は空き0のため、新規成果は物理disk側を使用し、既存証跡を削除しない。

## 実装の分担とRED（以下は経過記録）

追加の限定解析は完了。管理外 `investigation/atok-prediction-selection-20261025-01/FINDINGS.md` を参照。今回は既存dumpの静的確認と保存ログ照合のみで、新しい製品probeは行っていない。

- type0のs2以降は1文字列＝1候補。実測された長い連結も候補本文そのもので、分割しない。ただし同じtype0は予測以外の訂正等の候補族も共有し、コメントが表示文字列に付く場合もあるため、今回確認した予測以外の完全対応は主張しない。
- event1は候補index0へのカーソル設定に加え、内部key-listが生存する場合だけ確定操作を伴う。内部呼出しが戻っただけでは確定成功としない。親が「LE正規COMMITが1件だけで候補全文と一致」を成功条件とする追加REDを作成し、worker担当へ出力の一時保留と照合を委譲した。不一致・確定なし・複数確定・forwardでは外部へ出力しない。
- 複数候補のindex対応は静的には確認できたが、実際のDataNum>1と選択確定は未実測。今回の対象を広げず、単一候補・クリックのみを維持する。数字／Tab／矢印の独自割当は行わない。

- 親が `tests/unit/test_prediction_adapter.c`、`tests/unit/test_prediction_dispatch.c`、`tests/fcitx5/test_prediction_engine.cpp` を追加。未実装field／APIおよび112のunknown replyでREDを確認した。
- `local-coder0`: adapterの単一type0の所有cache、Show／Hideの区別、失焦／入力更新／確定時の破棄。不正な任意機能通知で通常入力を止めない。
- local使用中の独立作業を `cloud-coders` へ委譲: workerの固定query23／選択24／応答112、FEの表示と世代付きクリック。任意AUX event／vkey／文字列の新規IPC開放はしない。
- query23はcache-onlyで通常snapshotとDONEを伴い、成功したqueryで広告したrevisionと入力状態が一致する場合のみ24を認可する。24の広告は単発消費し、commitは既存LE出力だけを使う。
- FEの親REDはDocker Debug（配置OFF）でビルド成功、`unknown reply` により失敗。ログは管理外 `investigation/connector-prediction-parent-red-20261025-01/`。最初の試行はbuild出力directoryの権限不整合で失敗し、UID1000に整合させて再実施した。
- 独立した製品workerの受入用テストを管理外 `investigation/atok-prediction-parent-native-20261025-01/check_native.py` に作成。trace用の特殊KEYを使わず、正式IPCで候補取得・確定・二重選択拒否を確認する予定。まだ実行成功とはしない。

## 最終検証結果（上記の途中記録より優先）

- 2026-10-27、修正版 `6bbd7f6` の案内後に利用者が実機で「いつもお」→「いつもお世話になります。」の表示とShift＋Enterによる全文確定に成功したと報告。Shift＋Enterの経由処理は未解析で、独自キー割当の新規実装とは扱わない。入力経路別・クリック・保持等の未報告項目は別途確認する。
- 2026-10-27校正支援の追加調査で、type0は省入力以外の訂正候補にも使われることを実測。`校正支援=する(強)` でSpace1回後に「お会いいただく」「先生にお読みいただく」の訂正通知がquery23まで届くが、ラベルは省入力のものと異なる（s1=NULL）。現cacheは両者を区別しない。解説系type4と8f100002は未対応で、実GUI表示・専用選択意味・長文解説は未確認。省入力の取得成功を校正支援の完全対応へ拡張しない。成果 `investigation/atok-proofreading-response-20261027-01/FINDINGS.md`。
- 2026-10-27、学習不要の陽性例を取得: factoryのfresh実LEにSpaceなし `itsumoo` を入力し、preedit「いつもお」の時点でtype0 SetData／Showとquery23 visible1、「いつもお世話になります。」を4run再現。現worker artifactで選択の正規COMMIT一致と二重選択拒否も成功。Ver20の説明例「いつもお世話になっております」とは文言が異なる。期待文言を通常変換／確定で6回学習しても、新プロセスでは候補は前者のままだった。CLI試験であり実GUI表示は別途確認中。管理外 `investigation/atok-itsumoo-prediction-20261027-01/FINDINGS.md`。
- 2026-10-26実機報告: 設定画面と保存データの保持・再表示は復旧したが、入力中の省入力候補は出ない。純正ATOKが動く比較実機はなく、陽性の読みは未確定。
- 利用者提案の「駅名省入力データON＋なごや」をfresh storeで限定確認。native save／再起動後GetでONを確認しても、Space前の各prefixで生LE SetData／Showなし、query23もvisible0。既定の推測表示設定は有効。別の既知学習対照では7unit後にtype0通知・query23 visible1・選択の正規COMMIT一致が成功した。この条件の「なごや」は、候補表示の陽性試験に使えるとは確認できなかった。駅名省入力データ.darと通常変換辞書.dicは別で、後者は本試験OFF。fresh履歴・合成キー・CLI条件であり、純正実機の挙動や利用者のFE正常性を保証しない。成果は管理外 `investigation/atok-station-prediction-trigger-20261026-01/FINDINGS.md`。
- 初期実装は単一type0候補・クリック確定に限定。未選択表示、数字ラベルなし、通常lookup優先、同一STATEで保持、入力変更／失焦／確定で破棄する。複数候補・独自キー選択・他typeの完全対応は含めない。
- 親独立Dockerの配置ON Debug **122/122**、ASan／UBSan／LSan **122/122**、最終Python **239件（2 skip）**、最終adapter／readonly／wireのC32回帰と予測dispatchのC32 ASanが成功。テストの途中失敗と対処はREPORTに保持する。
- 通常workerの実LE初回は過去lookup pageの残留で予測が抑止された。hidden全raw描画で過去pageだけを失効させ、reverse／mixed／表示中lookupを保持する修正とREDを追加した。worker／FEのpage-less安全条件は緩めていない。
- 修正後の通常worker＋fresh-store実LE受入は **2回成功**。いずれも7 training unit後のSpace前の候補をquery23で取得し、query前後のsnapshot／store不変、24で候補全文と一致する正規COMMIT、二重選択拒否、その後の通常変換、worker正常終了を確認。管理外 `investigation/atok-prediction-parent-native-20261025-02/` と `-03/` の `result.json`／`worker.log` を参照。network無効・製品RO・UID1000・private HOME・fresh tmpfs storeの隔離条件を維持した。
- 初期実装時点では実GUIの表示・クリック・focus保持は未確認だった。後日の隔離GUI検証は次節に記録する。実デスクトップの手動受入は `docs/prediction-desktop-test.md`。

## キューdrainの再query（変換前候補の取得機会損失、2026-10-27）

- Disassemblerの確定経路（管理外 `atok-prediction-production-path-review-20261027-01/FINDINGS.md`）: 最終KEYのDone到達時にclient queueへlocal work（release／passthrough）が残るとbusy guardで `maybeQueryPrediction` が見送り、その後drainしても再発火点がないため、最新有効snapshotへのquery23が恒久に出ない。通常heartbeatはbusy時queueしないためheartbeat原因説は撤回済み。
- 最小修正: `AsyncClient` に既存idle/drain境界のone-shotフック（`setLocalDrainHook`、pumpのqueue空→idle遷移時だけ）を追加し、Engineが `retryPredictionLookup` を登録。フラグ（`predictionLookupPending_`）は、実pressのたびに、そのpress自体のKEY Done初回評価の予約を立てる（press内で世代++された後なので条件は常にtrue）。press直前の`clearPrediction`、`reset/deactivate/destroy/worker failure/予測処理`経由の`clearPrediction`、query発行、retry実行のいずれかで消費されone-shot。失焦経由の`clearPrediction`を伴わないfocus喪失ではフラグは保持されるが、retryはKEY Doneと同じ`hasFocus` gateにより不発行になる。retry自体はKEY Doneと同一のgateを合成Key requestで再実行のみで、KEY in-flight時は再queryしない。timer・ポーリング・visible0再試行・busy gateの全廃は皆無。
- 維持: 表示中heartbeat広告の保持・revision照合・one-shot選択・二重select拒否・pageなし／rawfeedback条件は変更なし。worker／LE／protocol typeも不変。
- 単位でpress+release同一コールバックREDと、直後focusOut／deactivateの取消REDの双方がDocker内GREEN。実機原因はdiag未採りのままなので「実機修復済」ではない。
- 親独立のDebug全124件／ASan・UBSan・LSan全124件が成功。取得応答待ち中の次press＋release／取消の追加2caseを含む予測14件も、Debugとsanitizerで再実行して全成功。独立レビューでblockingなしを確認した。
- 新addon＋実LEの隔離GTK2 XIM／classicui GUIで、「いつもお」から「いつもお世話になります。」を1件表示し、保持中に広告を更新せず、クリックで正規COMMITを1回だけ返すことを確認。二重クリックでは重複確定せず、Escapeで窓が消える。native Waylandと利用者の実デスクトップは別途確認待ち。管理外 `atok-prediction-gui-path-disassembler-20261027-01/parent-release-fix-green-02/` に証跡を保持。

## 実装前に確定・試験する事項

- 自動候補の発行契機と待ち時間。純正clientのタイマーが必要ならFcitxのevent loopで代替し、入力を止める待機はしない。
- 通常変換候補との区別、候補番号の基準、未選択状態、候補選択と確定の違い。表示文字列をFcitx側だけで直接commitして学習・LE状態を飛ばさない。
- 入力追加／Backspace／カーソル移動／Spaceによる通常変換移行／Escape／focus喪失／context切替での取消し。非同期候補とクリックは入力世代・session・候補世代に照合する。
- 予測ON／OFF、辞書・履歴データの有無、対象語で候補がない場合を分離し、設定取得の不具合を候補経路の不在と誤認しない。
- 数字・Tab・矢印・Returnの役割は純正のイベントを確認してから決め、候補が見えているだけで通常入力キーを横取りしない。
- 隔離CLIでの取得／選択成功と、利用者によるnative Wayland／XWaylandの実表示・操作確認は別に報告する。
