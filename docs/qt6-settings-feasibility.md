# 設定画面のQt6再実装とIIIMF依存解消：実現性・工数調査（過去の検討）

> この文書は過去の静的調査記録であり、Qt6設定クライアントの実装計画ではない。
> 試作と専用worker APIは撤去済み。現行の設定UIは提供しない。

**2026-10-06 方針更新:** schema一括解析と旧GUIでの永続設定試験を踏まえ、
項目別の手書きUI／APIよりschema駆動フォームを採用する計画に変更。
現行の実装計画は [qt6-schema-settings-plan.md](qt6-schema-settings-plan.md) を参照。
以下の工数・未確定事項は2026-10-05時点の調査記録であり、現行の見積りではない。

調査日: 2026-10-05。対象は設定GUIを中心とし、辞書GUIは別見積り。
**静的調査による概算**。設定の動的Get/Save成功、Qt6 GUIのビルド／起動は未検証。
今回コード変更・製品実行・実ユーザーデータ接続・終了／crash調査は行っていない。

後続調査の追記（2026-10-05）: 隔離コンテナの旧X11入力clientから、ATOKパレットと
製品PropertyAuxの設定画面描画に成功した。これにより旧GUIを通信観測の比較対象に
使える。以下の静的見積りは更新しておらず、Get/Save/Finish仕様・Qt6実装は未確定。
詳細: `docs/evidence/propertyaux-x11-2026-10-05/README.md`。

## 1. 結論

**Qt6で設定画面を書き直す技術的な可能性は十分ある。** ただし実証済みではない。
現実的な目標は「64bit Qt6 GUIとFcitxから、旧GTK2 GUI・iiimd・IIIMP通信を不要にし、
既存32bit LEとその最小互換層はworkerの中に閉じ込める」構成。

推奨はGTK3への中間移植ではなく、**設定用AUXを仕様化→typedな独自IPC→Qt6 UI**。
最大の不確実性はQtではなく、項目キー／値と保存・反映手順、session間の通知・所有。
まず基本設定を1項目だけ読み書きする実証で判断する。

「IIIMF依存を完全に切る」がLEのABIまで排除する意味なら、Qt6化だけでは達成できない。
既存LEはIIIMFの構造体・callback ABIを使う。コア直結またはLE相当の再実装が別途必要で、
現時点で全体の完了工数を見積もれるほど仕様が判明していない。

## 2. 依存を切る範囲の整理

| 目標 | 見通し | 残るもの／理由 |
|---|---|---|
| Qt6 GUIからGTK2／libiiimcf／libiiimp依存をなくす | 高い。設計として可能 | UIは独自IPCだけを使い、ATOK処理はworkerへ。まだ動的実証なし |
| iiimd／IIIMPネットワーク通信／旧auxdを使わない | 基本入力は既に成立。設定も有望 | Property AUXをLEへ直接SendEventする適応層が必要 |
| 外部IIIMFヘッダ・参照IMLソースをビルドから除く | 別作業。原理上は互換実装で置換可能 | ABI互換の定義・メモリ／callback処理は残る。設定機能の増加で必要範囲も増え得る |
| IIIMF由来のABI／意味を一切使わない | 現LE利用とは両立しない | コアの独自ABIを解析してLEを迂回する必要。入力・辞書・設定・学習まで大幅に範囲拡大 |
| 全構成を64bit化する | Qt6側は可能、製品LE／coreは別 | ELF32製品を再リンクで64bit化できない。ソースまたは64bit製品提供がない限り32bit workerを維持 |

「IIIMF仕様書」は、**標準IIIMF全体ではなく、ATOK設定用の必要なAUX subset＋LE境界仕様**
に絞る。UI側はその仕様も知らず、設定キーの意味と独自サービスAPIだけを扱う形が望ましい。

## 3. 今回追加で判明したこと

### 3.1 設定GUIには相応の機能量がある

製品ヘルプでは6系統のシートがある：入力・変換、辞書・学習、校正支援、パレット、
キー・ローマ字、電子辞典検索。詳細説明directory `at12_d_property/` は
**51 HTML、うち32ファイル名がdindexを含む**。ページ数は画面数・項目数ではないが、
単純な数個のcheckboxを置く画面ではないことの目安になる。

キー編集は入力状態ごとの割付・検索、スタイルの選択／追加／削除、ローマ字編集は
検索・並替え・追加／変更／削除・特殊設定・他styleからの読込／text出力を含む。
UIを丸ごと再現するより、現在の接続で有効な設定から段階的に実装するべき。

### 3.2 LE側で設定操作を受ける境界が確認できる

既存LEの外部シンボル表から、重複を除いたhandler名を集計した：

| manager | handler群 | 解釈の限界 |
|---|---|---|
| Property | GRP 11＋GRQ 11＝22 | 対応する11機能族。22個の独立したUI機能という意味ではない |
| Common | GRP 20＋GRQ 20＋DRW 1＋SVL 1＝42 | 共通操作。全20機能が設定MVPに必要という意味ではない |
| DicUT | GRP 44＋GRQ 44＝88 | 辞書GUI用の大きな別機能群。設定画面工数には含めない |

Propertyの11機能族は、Get/SaveProperty、Get/SaveKeyValue、Get/SaveRomaValue、
FinishSaveProperty、FinishSaveStyle、ClearUserDic、ClearAbbrevHistory、ClearModifyHistory。
Commonにはuser情報、辞書／style一覧・属性、辞書set検証、交渉等がある。
**名称が残ることは入口の発見に有利だが、各payloadや成功条件が確定したわけではない。**

### 3.3 単なる設定ファイル編集では足りない根拠

外部の既存逆アセンブルから呼出し先を確認した（実行結果ではない）：

- `GRP_GetProperty`はUTF16/UTF8変換、`GetProfileFromContext`、fallbackの
  `CAtokConfigMng::GetProfiles2`を使う。返却は7整数と`2*N+1`文字列を組む形に見える。
  項目キーと値をまとめて扱える可能性があるが、正式なfield仕様としては未確定。
- `GRP_SaveProperty`は`SetProfiles`と`ReadProfileSetting`を呼ぶ。
  Saveの応答を受けても設定適用全体が完了したと決めつけられない。
- `GRP_FinishSaveProperty`はengineとの通信、session状態変更、辞書set情報更新、
  `UpdateKeySetting`、`UpdateRomanSetting`、property-changed通知などを含む。
  **保存終了の手続きと現在のengineへの反映を仕様化する必要がある。**
- `GRP_FinishSaveStyle`も別の完了処理を持つ。

従って「Qtでファイルを直接編集すれば完了」は推奨しない。稼働中の状態、未知設定の保持、
排他・反映の責任を落とす。まず既存LEの操作を利用し、その意味を調べる方が範囲を限定できる。

`atokx3config.so`のDT_NEEDEDにはGTK／X11／IIIMF libraryはなかった。
ただし独立APIの仕様・構造体・動的ロード依存は未確認。これをQtから直結できる証拠ではない。

## 4. 選択肢の比較

| 方針 | 評価 |
|---|---|
| 旧GUIをそのまま使い通信だけ互換化 | UI再実装は省けるがGTK2/X11・32bitとIIIMF client互換が残る。調査用の比較対象には有用 |
| GTK2→GTK3、さらに64bitへ | UIソースが必要。今回PropertyAux等の製品UIソースは確認していない。バイナリだけでは通常のsource portはできない。IIIMF通信も別途直す必要があり、本目標では優先しない |
| **Qt6新UI＋LEのAUX adapter** | 推奨。UIは64bit・Wayland対応のQt側へ、旧仕様はworkerに隔離。必要な範囲だけ段階的に実装可能 |
| Qt6からconfig libraryを直接操作 | 未公開の32bit API・型と適用処理の解析が必要。結局process分離が要る。初手として優位性なし |
| Qt6＋変換coreへ直結、LEも廃止 | IIIMF ABIまで除去する案。設定UIだけの課題を大きく越えるため、別project級の検討になる |

旧UIの見た目を忠実に複製する必要はない。特に旧ATOKパレットの位置／外観や候補ウィンドウの
描画設定は、Fcitx UIの設定と一致しない。engineの動作設定／Fcitx表示設定／未対応設定を分け、
効果を持たない設定を「対応済み」として並べない。

## 5. 推奨構成と追加仕様

```text
64bit Qt6設定GUI（Widgets＋Model/View、非同期通信）
        │ typedな設定API／独自IPC
        ▼
接続仲介層（入力addonとの要求直列化・設定変更の排他）
        │ 既存wireの拡張または新しい管理protocol
        ▼
32bit worker（設定adapter → 公開LE SendEvent / AUX Get/Set）
        ▼
既存LE / config / core（最小IML互換層とともに隔離）
```

これは構成案。現workerは**1接続だけaccept**するため、設定GUIを第2clientとして直接
既存socketへつなぐことはできない。Fcitx側で仲介するか、brokerを置くかを選ぶ必要がある。
同じstoreを別workerで開く案は、競合・稼働engineへの反映が未確認なので採用しない。

現adapterはBasicAuxの一部のみを扱い、他AUXの設定応答をIPCへ送らない。
新機能にはPropertyの登録・交渉、要求／応答のdispatch・所有session、設定変更通知を追加する。
単一context→別設定windowへのfocus移動・reset制限も統合上の依存であり、Qt化だけでは解消しない。

UIへ任意のraw AUX commandを公開せず、検証済み操作のallowlistを使う。
schemaの型・範囲検査、同UID/private socket検査、snapshotのrevisionと競合検出、
成功未確定時の再送禁止を維持する。読み出し用という名前のGetValuesでもSave／Clear系を
dispatchするため、メソッド名だけでread-onlyと判断しない。

Qtの`QLocalSocket`はUnix domain socketとevent loopに対応し、Model/Viewはキー／ローマ字
一覧編集の受け皿になる。取得したQt資料は最新版ページ（6.12表示）なので、実装時は
現環境Qt 6.10.2で使えるAPIに限定して再確認する。Qt自体の互換性実証は今回していない。

### 仕様書に必要な内容

1. AUX domain／slot、登録順序、version・feature交渉、user・desktop・owner session。
2. command ID、request token、整数／文字列の位置・個数、UTF16、応答との対応。
3. 各設定の内部key、型、enum値、既定値、入力範囲、依存条件、未知値の保持。
4. Get→編集→Save→Finish→通知→再Getの状態遷移。Apply／OK／Cancelの意味。
5. 変更が現在context・他contextへ反映される範囲、競合・部分失敗・途中切断。
6. style、key、romanの形式・適用条件、file access先と書込権限。
7. エラー、初期値への復元、破壊的操作の確認、検証用transcriptと比較結果。

Save/Finishが原子的transactionであるとは未確認。Cancel時のrollbackが存在するとも仮定しない。
読み戻し一致・現在engineの挙動一致・再起動後の永続性は、それぞれ別の検証項目とする。

## 6. 工数の概算

1人日＝集中作業8時間。Linux C/C++・Qt・ABI解析経験のある開発者1名を想定。
**実績速度による見積りではなく、静的調査からの作業分解。確約・納期ではない。**
AI支援を使っても仕様確認と実機検証は省けない。下記はcandidate UI実装とは別枠。

### 基本設定MVP：27〜54人日（約5〜11人週）

範囲: 検証済みの基本設定10〜20項目、読出し／編集／Apply・再Get、未知設定保持、
fresh storeでの確認。キー／ローマ字の完全editor、辞書編集、全項目互換は含めない。

| 作業 | 人日 |
|---|---:|
| 1項目のAUX登録→Get→Save→Finishの実証・仕様の骨格 | 5〜10 |
| 10〜20項目のschema／enum／反映条件の解析・文書化 | 6〜12 |
| 管理IPC・仲介・設定adapter・入力との排他 | 5〜10 |
| Qt6基本画面・model・非同期Apply／エラー表示 | 5〜10 |
| 読戻し・変換挙動・不正入力／競合試験、GUI確認 | 6〜12 |
| **合計** | **27〜54** |

GUIの見た目だけを作る期間ではなく、実際にengineへ反映するまでの見積り。
既知のreset制限等が統合を阻む場合、その独立修正の追加工数はここでは未確定。

### 範囲を広げた場合（累計／増分を区別）

| 範囲 | 概算 | 条件 |
|---|---:|---|
| 基本設定MVP | 累計27〜54人日 | 上記の限定範囲 |
| 主要設定＋辞書set／style選択＋実用的なキー／ローマ字editor | 累計60〜110人日 | 全旧GUIの互換性ではない。table形式の解析で上下 |
| 旧プロパティに概ね相当する設定機能 | 累計90〜180人日 | 約4.5〜9人月（20人日/月）。Fcitxで無効な旧表示設定は明示的に対象外 |
| 辞書GUI（登録・検索編集・出力・一括処理・合併等） | **追加60〜130人日** | 44機能族、poll・中断・file操作が別の大きな範囲 |
| 外部IIIMF参照実装を最小の独自互換層へ置換 | **追加25〜60人日程度の仮置き** | 必要callback範囲確定後に再見積り。全IIIMF互換ではなく、ABI依存は残る |
| LE迂回・core直結でIIIMF ABIまで除去 | 全体見積り不能 | まず10〜20人日の独立した実現性調査を予算化する案。実装工数ではない |

設定＋辞書GUIを広く再実装すると約150〜310人日が目安で、数週間ではなく数か月以上の規模。
移植可能なUIソースがない、enumやtableが複雑、部分保存／未知値保持が難しい等の結果なら
上限を超える。法務・ライセンス確認、配布／installer、製品資産取得、長時間安定性、
実ユーザーデータへの移行、保留中の終了／crash修正はこの工数に含めない。

## 7. 次の判断ゲート

まず上記5〜10人日の第1工程を区切り、基本の非破壊的設定1項目について：

- domain／登録・request／reply形式を確定できる。
- fresh storeでGet→変更→Save→Finish→再Getが一致する。
- 現在engineの入力挙動が変わることを示せる。
- 元値へ戻せる。入力sessionとの宛先混同を防げる。

この結果でQt6化の実装開始を判断し、主要設定の工数を更新する。
動的試験は別途実装・実行の承認後、既存隔離条件で行う。旧GUIの観測が必要なら利用者が
手動で行う。実store再起動での永続性試験は、その試験だけの新規隔離データについて
範囲を合意してから行い、single-use GUI trialを勝手に再利用しない。

## 8. 確認先

- 前段調査: `docs/ui-mapping-investigation.md`。
- 現コード: `src/host/le_host.c`、`src/host/atok_adapter.c`、`docs/ipc-v1.md`。
- 外部記録: `investigation/evidence/atokx3-demangled.txt`、`atokx3-disassembly.txt`。
  Property/Common/DicUT handlerを名前で重複除去し集計。Get／Save／FinishSaveの
  関数内callを確認。シンボル表・逆アセンブル全文は収録していない。
- 外部製品: `root/opt/atokx3/lib/client/xaux/PropertyAux`と
  `lib/server/atokx3config.so`。既存Dockerでread-only、network無効の`nm -D -C`／`readelf -d`。
- 外部ヘルプ: `doc/help/at08_subindex/pr_how.html`、`at12_d_property/`。
  CP932として説明を確認。製品本文・設定ファイルは転載しない。
- MCPで確認したQt資料（設計上の受け皿確認のみ）:
  https://doc.qt.io/qt-6/qlocalsocket.html 、https://doc.qt.io/qt-6/model-view-programming.html 。
