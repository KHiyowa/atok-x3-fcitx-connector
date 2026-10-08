# schema駆動Qt6設定クライアント：撤回済み実装計画

更新: 2026-10-06。根拠: `propertyaux-schema-analysis-2026-10-06.md`、
`propertyaux-schema-analysis-request-2026-10-06.md`、`evidence/REPORT.md`。
本書は計画のみ。設定API／Qt UIの実装・検証完了を意味しない。

2026-10-06追記: P0〜P4の入力方法enumによる最小縦切りを実装した。
このQt6設定試作と専用PropertyAux worker APIは撤去済み。過去の実行証跡は
`docs/evidence/REPORT.md` と保存済みログに残す。schema抽出・正規化ツールは静的調査用に保持する。
以下は策定時点の計画を保持する。全codec／全画面／実GUI確認の完了ではない。

## 1. 方針変更

**PropertyAuxのクライアント部分を置換する。項目ごとのAPI・手書き画面は作らない。**

- 製品PropertyAuxの描画／ProfItem定義を抽出し、中間schemaへ正規化する。
- Qt6は共通widgetとbinding規則によりフォームを生成する。
- 設定値の取得・保存・Finishは既存32bit LEの公開AUX境界を使う。
- LE／config／coreの純正処理を残す。設定ファイル直編集・core直結はしない。
- 32bit LE ABIはworker内に閉じ込める。QtにはABI構造体・pointerを渡さない。

描画tableはLEから配信されるものではなく、**PropertyAux内の静的データ**。
現在値はAUXから別途取得する。widget生成callbackや旧GUIのGet/Set処理を
table抽出だけで再現できるとは仮定しない。

解析済み: 54描画table／2009行、12設定table／238行（終端行含む）、基本ページbinding。
238行すべてが編集可能なscalar設定ではない。blob、終端、未確定codecは区別する。
実証済み: 旧GUIで入力方法を保存し、隔離コンテナ再作成後にも保持・復元された。
未実証: 新しいAPI clientによるGet/Save/Finish、カナ入力の文字挙動、全設定の互換性。

## 2. 構成と責務

```text
外部PropertyAux ELF → read-only抽出器 → 外部schema JSON
                                           ↓
                           64bit Qt6 Widgets / SettingsModel
                                           ↕ 汎用設定protocol
                           Fcitx addon内の設定仲介（統合段階）
                                           ↕ 単一worker接続
                           32bit worker / Property AUX adapter
                                           ↕ 公開LE SendEvent
                           ATOK LE → config / core → 隔離store
```

初期CLI／Qt試験ではaddonを使わず、設定clientが試験workerの唯一の接続を占有する。
統合段階ではaddonがworker接続を保持し、Qtからのprivate管理socket要求を同じqueueへ
仲介する。**第2clientを現workerへ直接接続しない。同じstoreを別workerで同時に開かない。**
brokerの独立process化やworkerの多接続化は初期範囲から外す。

### schemaとbinding

二層の表示を同じSettingsModel上に用意する。

1. **汎用設定一覧**: section/key、型、enum、範囲から生成。UI control結合を必要としない。
   日常利用の名称・分類はschemaの表示metadataで改善する。
2. **旧画面を参考にしたページ**: 確定済みcontrol bindingと親子／group情報を使う。
   絶対座標・旧サイズを忠実複製せず、Qtのlayoutで表示する。

GUI表のlabelとProfItemのkeyを文字列一致だけで自動結合しない。
binding未確定でも、codec・保存意味が確定した項目は汎用一覧に表示可能。
旧GUIのdependent enable、動的combo、bit単位radio、特殊codecは宣言的なbinding／
capability規則へ変換し、例外は小さな専用handlerへ分離する。

schemaにはversion、対象ELF hash／抽出器version、安定item ID、section/key、
型／codec、enumの保存値と表示名、範囲、検証状態、groupとbindingを記録。
生pointer・callback address・実行コードは出力せず、Qtで製品関数を実行しない。
default対の意味が不明な間は「初期値に戻す」を提供しない。

## 3. 実装工程と完了条件

### P0: 抽出成果の正規化・検証（製品を実行しない）

- 外部の既存 `extract_schema.py` とCSV／JSONの実物を確認し、再利用可能な抽出処理を整備。
- 終端、sectionless blob、codec未確定、binding不足を明示的に分類する。
- ELF hashと抽出anomalyを検査し、未知版を既知版と同じschemaとして扱わない。
- 共通schema validatorと合成fixtureの単体試験を用意する。
- pointerや住所に依存しない正規化JSONを生成する。

完了条件: 一括抽出を再現でき、通常値／特殊値／未対応値の数が説明できる。
製品由来labelやschema dumpはrepo外に保管し、repoの試験は独自の合成データを使う。
抽出器をrepoへ移す場合も、製品データ・同梱source/headerを一緒に持ち込まない。

### P1: 公開LE AUX APIでテキスト往復を実証（Qtなし）

- 既存診断hostを基にPropertyAux登録／交渉とGet要求を追加する。
- 応答の整数／UTF16文字列を寿命内にcopyし、JSON／UTF-8へ出力する。
- 既知section/key群をまとめてGetし、schemaと照合する。
- まず入力方法のみ、0=ローマ字／1=カナをGet→Save→Finish→再Getで照合する。
- 同一専用fresh storeで順次workerを再起動し永続値を再Get、元値を復元して再Getする。
- 部分Saveが可能か、group全体の保存が必要かを検証し、要求形式を確定する。

完了条件: 画像判読不要のテキスト証跡で初期値・変更値・再起動値・復元値が一致。
Get/Save/Finishのcommandはinteger payload内、Property slotはclass_index=4として区別。
カナの実入力は別のkeymap試験であり、この工程の保存成功判定には使わない。

### P2: workerの汎用設定adapter・protocol（項目別APIなし）

- `src/host/` にProperty AUX adapterを追加し、BasicAuxと設定応答のroutingを分離する。
- `src/worker/`、`src/ipc/` を拡張。要求は設定group取得と変更集合の適用を中心にする。
- `READ(group)` → snapshot＋revision、`APPLY(base_revision, changes[])` →
  検証→Save→Finish→再Get→結果、というservice操作を定義する。
- section/key＋wire値を保持し、codec別のtyped viewを提供する。未知値を勝手に
  enum先頭へ変換しない。未変更値は保持、検証済みallowlist外は書込み拒否。
- UIへ任意のraw AUX command、ファイルpath、Clear／辞書消去を公開しない。
- wire version／request ID／payload上限／UTF16／timeoutを仕様化し、旧clientと混在させない。

完了条件: 合成応答の単体試験と実LEのP1同等試験が通る。不正型・範囲・余剰値・
unknown key・stale revisionをLE送信前に拒否できる。
group一括保存が必須なら、最新snapshotとのmergeをworkerが担当する。

### P3: Qt6汎用フォーム生成器（模擬backendと単独worker）

- `SettingsModel` を「読込済みoriginal／編集draft／保存結果」に分ける。
- enum→combo/radio、bool→check、整数→spin、検証済みtext→entryを共通実装。
- group／ページをschemaから生成。基本ページのradio／bit bindingは共通規則で扱う。
- 読込中、dirty、保存中、失敗／状態不明を表示し、保存中は二重操作を禁止する。
- Cancelは未送信draftの破棄。保存済み値のrollbackとは呼ばない。
- 未対応codecは読取専用または非表示にし、理由を表示する。

完了条件: 合成schemaで項目追加・削除しても画面コードを変更せず表示できる。
Qt offscreenの模擬試験、単独fresh-store workerで読出し・編集・適用・再Getが通る。
Qt側にはGTK2、libiiimcf、製品libraryをリンクしない。

### P4: Fcitx入力workerとの統合

- addonがQt用private管理socketを持ち、同UID／所有者／permissionを検査する。
- 設定要求とキー要求を単一queueで直列化。apply中のキー要求は拒否／制限付き待機を
  定義し、無制限に溜めたり自動replayしない。
- 入力sessionと設定sessionの所有／登録、Finish後のBasicAux通知routingを確認する。
- revisionはローカル競合の補助であり製品の原子的transactionとはしない。
  保存前再Get・比較を行い、外部変更を検出できない条件は明記する。
- 未確定入力中のApplyは初期版で拒否。既存reset制限を設定UIの都合で回避しない。

完了条件: 同一worker／storeで設定後に入力を継続でき、focus移動と通知の宛先を混同しない。
キー変換対応済み設定でengine挙動を別途確認する。実Wayland／XWaylandのGUI確認は
利用者へ操作・期待値・復元手順を提示し手動で実施する。

### P5: schemaによる機能拡張

- codecと依存条件が確定したscalar groupを一括追加する。
- 54画面の再現を出荷条件にせず、対応item／codec／bindingのcoverageで管理する。
- 動的選択肢、style、キー／ローマ字table、辞書セットblobは独立工程へ分離する。
- 旧パレット／候補windowの表示設定はFcitxでの効果を確認し、無効なものを
  engineの動作設定と同等に「対応済み」としない。

完了条件: schema追加が主な変更で済み、新codec／特殊機能のみコード追加となる。
全項目を変更して回るのでなく、全Get＋codec単位の代表往復＋例外単位の回帰で検証する。

## 4. 保存失敗と未知値の扱い

- SaveとFinishは原子的とは未確認。成功応答、再Get一致、engine反映、永続性は別判定。
- Save成功後Finish失敗などは「未保存」ではなく「一部保存／反映不明」と表示する。
- timeout／切断時は自動再送しない。再Getで再同期するまでApplyを禁止する。
- 元値の控えを保持するが、自動rollbackの成功は保証しない。復元も通常の保存往復で行う。
- enum未知値／既存範囲外値はそのまま提示・保持する。編集できない値を既定値で潰さない。
- 配列／引用符／特殊codecをscalar変換で代用しない。

## 5. 初期範囲と優先順位

最初の縦切りは **P0→P1→P2→P3**。一項目APIを量産せず、汎用構造を一項目で実証する。
P0の合成schemaを使うQt模擬試験は、P1の実LE試験と独立に進められる。
Fcitx実統合はP4、広範なscalar展開はP5。初期版には実データ移行、installer、
全旧GUI互換、辞書編集、core直結、終了／入力中crash調査を含めない。

追加解析はまずGet/Save payloadの残ループ・成功値、codecの不足、default対、
groupの部分更新・依存条件に絞る。全画面の座標／accelerator復元は汎用フォームの
開始条件にしない。工数は旧「項目別手書きUI」の見積りを流用せず、P1後に再見積りする。

## 6. 開発・成果物の境界

ビルド依存・Qt6・試験toolはDocker内に導入。実LE試験はnetwork無効、製品read-only、
UID1000、専用fresh storeを維持。ホストpackage・設定・実HOMEには触れない。
製品由来schemaは利用者の外部資産から生成する方式を基本とし、その配布可否を推定しない。
repoには抽出器、schema仕様、合成fixture、adapter／protocol／Qt実装と限定証跡を置く。

実装の最初の成果物は、正規化schema仕様、P1のCLI probeとテキスト証跡、
設定protocol仕様、合成schemaで動くQtフォーム。証跡は `docs/evidence/REPORT.md` に追記。
