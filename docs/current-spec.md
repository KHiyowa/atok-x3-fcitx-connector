# 現行仕様（2026-11-27）

この文書は、現在の実装が提供する機能、互換性の維持範囲、安全境界、確認済み／未確認の範囲を
短く体系化した入口である。通信のバイト列、設定項目の実測範囲、個別機能の受入手順は
専門文書へ委ね、ここでは全文を重複させない。

- 通信仕様: [`ipc-v1.md`](ipc-v1.md)
- 詳細ビューア通信: [`detail-viewer-protocol.md`](detail-viewer-protocol.md)
- 設定の実測範囲: [`settings-coverage.md`](settings-coverage.md)
- 現行構成と状態所有: [`architecture.md`](architecture.md)
- 直近の引き継ぎ: [`HANDOFF.md`](HANDOFF.md)
- 文書整理前の記録: [`history/README.md`](history/README.md)

## 1. 対象

Kubuntu / Fcitx5 上で、ATOK X3 の32bit LEを直接64bitプロセスへ読み込まず、
32bit workerとのローカルIPC越しに利用するconnectorである。製品資産はリポジトリ外に置き、
隔離したfresh storeでの検証に加え、利用者報告による限定的な通常storeでの実環境利用実績がある。
通常storeでの利用は製品設定・ユーザー辞書に関わり、隔離検証とは区別する。

対象Fcitx5は5.1.19系で確認している。Ubuntu/Kubuntu 26.04の隔離Dockerを主な検証環境とし、
実デスクトップでの動作は利用者による手動確認に分ける。バージョン・distributionの一般互換は
保証しない。

## 2. 現行機能

| 領域 | 現行の動作 | 専門文書 |
|---|---|---|
| 入力 | 通常入力をactiveにできるcontextは同時に1つ。context切替は旧frontendとLEのFOCUS=0がidleになった後の直列handoffで、2 contextを同時に多重化しない。worker／IPCは最大16 session（通常・GUI・DicUT role）を扱う。KEY/LOOKUP、preedit、候補一覧、候補クリック、ページ移動、部分確定、focus/handoff、reset、古い応答の破棄。inline preeditは標準。 | [`fcitx5-prototype.md`](fcitx5-prototype.md)、[`ipc-v1.md`](ipc-v1.md) |
| 候補ラベル | 通常入力roleの固定shape GetPropertyだけ、保存済みの「候補選択キー」を安全なprofile read-only経路から返す。「英字」なら通常候補pageの表示をA/S/D/F/G/H/J/K/Lへ切替。予測候補は従来どおりラベルなし。GUI role、他のkey、異なるshapeは従来のLE経路を使う。 | 本変更の制約を参照 |
| キー配送 | ATOKへKEYを渡し、返却されたFORWARDだけを元キーへ戻す。Henkan／Muhenkanは独立したアドオン設定の各4択で配送を制御し、既定では常にATOKを優先する。Fcitx選択時はglobal割当後、未処理ならアプリへ渡す。詳細窓は固定End横取りではなく、成功したKEYに付くSHOW/PAGE/HIDE通知を使う。PageUp/PageDown等も固定の候補操作へ変換しない。 | [`key-routing-desktop-test.md`](key-routing-desktop-test.md)、[`ipc-v1.md`](ipc-v1.md)、[`window-actions-desktop-test.md`](window-actions-desktop-test.md) |
| 予測・校正候補 | schema 2の候補集合（1..8件、単一もcount=1）をFcitx標準候補窓へ表示し、候補クリックはATOK側の確定処理を使う。校正候補はkind=2で区別する。独自キー割当は追加しない。 | [`prediction-investigation.md`](prediction-investigation.md)、[`ipc-v1.md`](ipc-v1.md) |
| 詳細表示 | 別プロセスのQt6 `atok-detail-viewer` に、同音語用例・電子辞典本文・校正解説を表示。校正対象spanの辞典表示・認証済みページを起点とした最大4語のspan-link連鎖も通常機能。type 22／26の候補なしrootからリンク先へ移動した後、表示・入力identityとfocusが一致し、explain表示や処理中要求がない場合、Homeで保存rootを再表示する。HomeはLEへ送らず、root leaseを保って後続リンクを可能にする。明示的な選択文字列の確定機能はdisplay identityを再検証し、display単位の単調nonceで再送を拒否する。`detail`/`explain` scope、タブ、辞典内参照、外部リンクの明示クリック、KWin/LayerShell配置、明示クリックの音声再生。 | [`electronic-dictionary-popup-design.md`](electronic-dictionary-popup-design.md)、[`detail-window-desktop-test.md`](detail-window-desktop-test.md) |
| 設定GUI | インストール済みGTK2 PropertyAuxをnative settings roleで起動し、Save/readbackを中継。全設定項目の解放ではない。 | [`propertyaux-runtime.md`](propertyaux-runtime.md)、[`settings-coverage.md`](settings-coverage.md) |
| 辞書GUI | 純正DicUTをfresh role／native DicUT roleで起動。読み取り専用の辞典照会と登録・一覧・変換を隔離環境で確認。 | [`dicut-runtime.md`](dicut-runtime.md) |
| ヘルプ | Fcitxメニューから公開先の製品ヘルプを開く。新規stageは `/usr/share/doc/atokx3` のみを配置し、既存 `/opt/atokx3/doc` を変更しない。 | [`vm-install-test.md`](vm-install-test.md) |
| 入力文字種 | 保存された全角英数／半角英数に合わせてFcitx側のキーマップを切り替える。キー操作による一時変更の常時追跡は対象外。 | [`character-type-desktop-test.md`](character-type-desktop-test.md)、[`fcitx-kana-config.md`](fcitx-kana-config.md) |
| 導入物 | 64bit addon、32bit worker、Qt viewer、GTK2 bridge、ヘルプ等を外部資産からstageする。ホストへの導入は別承認。 | [`vm-install-test.md`](vm-install-test.md)、[`docker-testing.md`](docker-testing.md) |

候補ラベル設定のprofileがない、値が不正・未知の場合は製品既定の「数字」にし、候補key照会をLEへ再送しない。不正なAUX応答／ERROR／DONE失敗はラベル機能だけの失敗として扱い、数字ラベルで入力を続ける。候補照会は通常入力roleの固定queryに限りLEを経由しないため、当該queryがLE同期AUX処理で後続KEYを塞ぐ経路を排除する。一方、socket切断など共通transport自体の異常・timeoutは従来仕様どおり共通接続を閉じてEngine全体をfail-closedにする。このtransport障害まで局所化・入力継続できるとはしない。カスタム選択キー配列は未対応のため、既定英字列と実際のカスタム配列が異なる場合は表示とキー操作が一致しない可能性がある。実GUI／実Fcitx／native Wayland／XWaylandは未検証。本変更の隔離実LE・Docker検証結果は`docs/evidence/REPORT.md`末尾を参照。

### 2.1 詳細表示の現行範囲

- 同音語用例は候補一覧が存在する状態を基本とする。候補一覧表示前の同音語用例は
  **DETAIL-001** の既知制約であり、現在の対応完了ではない。
- 通知駆動のPAGEは、同音語用例・電子辞典のタブだけを1つ進める。解説タブは巡回しない。
  HIDEは`detail` scopeだけを閉じ、独立した`explain` scopeを保持する。
- 電子辞典の取得・本文・検索は読み取り専用で、LEのCOMMIT／FORWARDを生成しない。
  辞典内参照はviewerの認証済みクリックだけを契機にし、http(s)等の外部起動も明示クリックに限る。
- type 22／26の候補なし辞典rootは、リンク先の適用確認後にHomeで復帰できる。保存rootの本文・resource・選択辞典を再表示し、適用ack後は同じroot leaseからリンクを再実行できる。explain表示中や入力／表示identity不一致時はHome復帰を捕捉しない。Dockerのtype 22／26 Engine fixtureで確認済みだが、実LE・実Fcitx・実GUIでのキー入力・表示は未確認。
- 音声はentryに宣言されたMP3/WAVだけを、明示クリックで別プロセスの`ffplay`へ渡す。
  自動再生、URL再生、シェル経由の再生はしない。
- 窓配置はKWinのD-Bus座標と任意ビルドのLayerShellQtを使う。GNOME/Mutterの横配置は
  現行対応の対象外である。layer-shell等の表示backendが利用できる範囲では、座標取得不能・
  期限切れ・対象の曖昧さ・複数画面で固定位置へ戻る。**layer-shell自体を利用できない環境で
  通常windowへ自動的に切り替える保証はない。**

## 3. 互換性の維持範囲

現時点では、送信側が新形式へ移っていても受信側の旧形式を削除しない。
互換性の判断は「今の送信実装が使っているか」ではなく、この表の契約で行う。

| 契約 | 現行の扱い |
|---|---|
| IPC framing | version 3。worker／addon／CLIは原則として同時更新。 |
| snapshot schema | schema 1／2／3を受信側で受理する。schema 3は窓操作通知（sequence/family/kind/origin/選択辞典ID）を持つ。新形式の通知がない旧workerに対して固定End横取りへ戻らない。 |
| 詳細viewer message | schema version 1。現行bridgeは`scope:"detail"`／`"explain"`を送るが、scopeなしの旧frameも受信側で受理し続ける。 |
| 詳細viewer action | `hide`／`stop-audio`／`audio-chunk`／`next`／`select`／`navigation`／`display`を維持。`select`非対応の旧viewerとはaddon/viewerを同時更新する。 |
| worker辞典schema | schema 1と2の両方を解釈する。新要求を旧workerが`E_REQUEST`で拒否した場合は、その任意機能だけを無効化し通常入力を継続する。 |
| 予測・校正 | schema 2の要求・応答を維持。旧schema 1の予測要求は受理しない。 |
| 解説 | 固定query schema 1と応答113を維持。旧workerの拒否では解説だけを無効化する。 |
| 校正span | FEはtype 26 schema 2を8 byteで送り、115のcapability bit 0にopt-in。隔離時はstatus areaに入力保護中／Escape手動復旧の表示を出し、正確なEscape KEYによる復旧成功通知で表示を解除する。EscapeはFEから自動送信しない。q26 capabilityは同じsessionの後続q27隔離にも適用され、DESTROYまで保持する。4 byteしか受け付けない旧workerは8 byte q26を`E_REQUEST`で拒否するため、その詳細要求だけを失敗として通常入力を継続する。候補なしEndのtype 22はschema 2／flags bit 0を使い、通知能力のあるsessionに限りrootを公開する。legacy 4-byte schema 1は局所`E_STATE`で拒否し、隔離・復元を行わない。schema 1のtype 110応答形式は維持する。q22／q26 rootからのq27はFEのapply ack済みページのみをsourceにし、最大4語の連鎖を行う。入力未証明の復元失敗は対象sessionを隔離するが、FEは自動Escapeを送らない。旧workerの`E_REQUEST`後も通常入力を継続する。 |
| 旧AUX／設定 | 既存の読み取り経路、role別権限、readonly FOPを維持する。共通化を理由に検査条件を緩めない。 |

同音語グループの**20件上限**は、connectorがメモリ・応答サイズを守るためのlocal safety capacityで
あり、ATOK製品仕様の上限ではない。21件以上はグループ全体を抑止し、通常入力は継続する。
解説本文のentry数・unit数・音声サイズ等の上限も、明記されたconnector-local safetyである。

## 4. 安全境界

- 64bit clientと32bit workerの間で、ABI構造体やpointerを渡さない。wireは明示的な
  big-endian framingとUTF-16列に限定する。
- workerは通常入力roleとGUI/DicUT roleを分離し、role別に要求を認可する。
  native settings／native DicUTは専用argvとprivate storeを要求し、通常roleへ権限を広げない。
- 辞典照会は読み取り専用で、出力callback中のCOMMIT／FORWARDを抑止し、不一致はqueryを
  fail closedにする。製品辞書・設定・ユーザーデータへの書込みは行わない。
- 隔離実LE試験はnetwork無効、read-only rootfs、製品mount読取専用、capability削除、UID 1000、
  fresh storeを維持する。通常storeでの本番利用実績とは試験条件を混同しない。
- 製品バイナリ、辞書、設定、配布アーカイブ、同梱IIIMFソース／ヘッダをリポジトリへ入れない。
- 新規stageのヘルプ公開先は`/usr/share/doc/atokx3`のみ。既存`/opt/atokx3/doc`は変更しない。
- hostへのinstall、システム設定、Fcitx設定、環境変数、自動起動の変更は、利用者の明示承認なしに行わない。
- 実GUI（Wayland/KWin/Fcitx5/アプリ）の確認は利用者が行う。コンテナ内のCTestやCLI成功を
  実GUIの成功として扱わない。native WaylandとXWaylandは別経路として確認する。

## 5. 確認済みの範囲（2026-11-05時点）

以下は今回のリファクタリング後に親が固定した結果である。詳細なログと条件は
[`evidence/REPORT.md`](evidence/REPORT.md)の2026-11-05節に追記する。

| 対象 | 結果 |
|---|---|
| Engine段階 Debug | 228/228 PASS |
| Engine段階 ASan/UBSan | 227/228 PASS。唯一の失敗は既存flake **DETAIL-002**（`detail_engine_audio_navigation`のdeadline）で、変更前baselineでも再現。新規回帰ではない。 |
| viewer段階 Debug / ASan | 各228/228 PASS（DETAIL-002もこの回は成功） |
| worker C32 | readonly FOP全件、native store、`make test`、worker buildが成功 |
| parent worker固定ソース | readonly FOP全件、native store、`make test`（非PIE）、help 22件が成功 |
| parent worker実CLI | `make probe check-ipc check-probe`がEXIT 0。選択23例、probe 24例、AUX 14例、反復20回、2 session、権限・保存の検査が成功 |
| worker実LE fresh store | 上記に加え、唯一のSKIPはbaselineと同じ「unattested bind-store case: external connector-stores is absent/read-only」。製品RO・network無効・fresh storeの条件を維持。 |
| production build | addon/viewerを`BUILD_TESTING=OFF`、Debug、LayerShell・KWin placement ONでbuild成功 |

意味の区別:

- Debug成功とASan成功は別。ASanの既知flakeをDebugの成功で置き換えない。
- workerのC32成功、実LE CLI成功、Fcitx Engineの合成fixture成功、実GUI成功はそれぞれ別の証拠である。
- 親の再実行結果と担当側の結果を混ぜず、上表は固定済みの親結果を優先する。

## 6. 未確認・既知の制約

- 利用者報告による個別の実GUI操作確認はあるが、native Wayland／XWayland別、
  KWin・実Fcitx5・実アプリ全般の受入は未確認である。
- 実ホームの設定・ユーザー辞書の全挙動、長時間安定性、全設定項目、全キー再割当、汎用reset、
  並行dispatchは未確認または対象外。
- 通常入力をactiveにできるcontextは同時に1つで、同時multi-context入力は未対応。直列handoffは
  Engine合成試験（2 contextのpass-through・A→B→A handoff）で確認済みだが、実GUIでの
  context切替は未確認である。
- 予測・校正のschema 2は1..8候補集合（単一もcount=1）を表現し、Engine試験では2件の表示・
  個別クリックを確認済みだが、実LE・実GUIでの複数候補表示／クリック受入は未確認である。
- worker補助ASanの一部fixture（`test_electronic_order`／`test_audio_chunks`）は、
  ops tableの未使用symbolによりリンクできず未実施。通常C32実行は成功している。
  これは未確認であり、成功として扱わない。
- repository working-tree auditの最新結果は947 PASS。以前の既存5ファイルUnapprovedは解消済み。
- 過去に記録されたASan flake **DETAIL-002** は[`backlog.md`](backlog.md)で2026-11-06解決済み。
- 候補一覧表示前の同音語用例（**DETAIL-001**）と、校正支援の長文解説取得
  （**PROOFREAD-001**）は未完了。推測で本文やordinalを作らない。
- 限定的な実GUI確認を「全機能の受入」と同一視せず、「実装済み」「コンテナ内で確認済み」
  「実デスクトップで確認済み」を区別する。

## 7. 文書の役割

- `README.md`: 概要、対応範囲、導入・build、試験、参照先の入口。
- `docs/current-spec.md`: 現行機能、互換維持範囲、安全境界、確認済み／未確認の要約（本文書）。
- `docs/architecture.md`: 現在のプロセス構成、データフロー、状態所有。
- `docs/HANDOFF.md`: 直近の時系列引き継ぎ。先頭の案内以外は履歴として保持する。
- `docs/ipc-v1.md`／`docs/detail-viewer-protocol.md`／`docs/settings-coverage.md`:
  それぞれの専門契約と実測範囲。
- `docs/evidence/REPORT.md`: 追記専用の証跡。過去の記録を上書きしない。
- `docs/history/`: 文書整理前のREADMEとarchitectureの全文。
