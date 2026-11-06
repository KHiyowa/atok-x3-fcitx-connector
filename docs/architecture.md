# アーキテクチャ（現行実装）

更新: 2026-11-05。対象は review 項6の文書整理後の実装である。
旧headless試作時代の説明は [`history/architecture-headless-2026-11-05.md`](history/architecture-headless-2026-11-05.md)
に保存した。現行の仕様要約と未確認範囲は [`current-spec.md`](current-spec.md) を参照する。

## 1. 全体像

```text
Kubuntu / Fcitx5 (64bit)
  fcitx5 addon: atokx3.so
    Engine
      ├─ AsyncClient            nonblocking Unix socket client
      ├─ AuxService             GUI/DicUT peer↔worker routing
      ├─ NativeWorker           installed worker/LE supervisor
      └─ DetailBridge           duplex bridge to Qt viewer
  atok-detail-viewer (Qt6, separate process)
  native GTK2 PropertyAux / DicUT (product GUI, separate process)
  help opener
              │  local IPC v3 (framing version 3)
              ▼
32bit worker: atok-worker
  main.c                        startup, peer UID, role, dispatch, readonly gates
  worker_dictionary.c           electronic-dictionary transactions and identity
  host adapter / le_host / local_fop
              │
              ▼
ATOK X3 32bit LE/core and dictionaries
  (external read-only product asset, fresh isolated store)
```

64bit側はFcitxのイベントループを止めない。32bit workerは単一socket・直列処理で、
製品LEのABI境界を閉じ込める。Qt viewerとGTK2 GUIは別プロセスであり、
workerやaddonのクラッシュ・停止と入力sessionの状態を同一プロセスに閉じ込めない。

## 2. プロセスと責務

| 構成要素 | bit / 言語 | 主な責務 | 主な実装 |
|---|---|---|---|
| Fcitx5 addon | 64bit C++ | 入力イベント、キー配送、候補、予測・校正、設定readback、詳細表示の要求と検証、GUI起動 | `src/fcitx5/` |
| Engine | 64bit C++ | Fcitx engineの入口。Fcitx APIとconnectorの状態を接続する | `engine.cpp`、`engine.h` |
| AsyncClient | 64bit C++ | nonblocking connect/send/recv、DONEまでの直列queue、request相関、期限、旧応答の破棄 | `async_client.cpp` |
| AuxService | 64bit C++ | 純正GUI/DicUTのpeerとworker sessionを仲介。role別のSave/Finishを中継 | `aux_service.cpp` |
| NativeWorker | 64bit C++ | インストール済みworker/LEの安全検出、世代別socket・storeの起動と後始末 | `native_worker.cpp` |
| DetailBridge | 64bit C++ | viewerとのfd/JSON framing、display/hide/select/navigation/audio制御 | `detail_bridge.cpp` |
| Qt detail viewer | 64bit C++/Qt6 | JSONの構造検証、HTML生成、タブ・scope・音声・配置・表示状態 | `src/detail/` |
| worker | 32bit C | 起動、peer UID、session、role認可、readonly FOP、IPC dispatch | `src/worker/main.c` |
| worker dictionary | 32bit C | 電子辞典のavailability／本文／検索／現在span、公開identity、音声chunk | `src/worker/worker_dictionary.c` |
| host adapter | 32bit C | LE sessionごとのcaller-owned object、入力状態・候補・AUX cacheのコピー、受動通知 | `src/host/` |
| propertyaux bridge | 32bit C | GTK2 GUIのlauncher／shim／IIIMF互換 | `src/propertyaux/` |

## 3. 主要なデータフロー

### 3.1 入力とキー

1. Fcitxが`Engine::keyEvent()`へキーを渡す。
2. EngineはキーをKEYまたはLOOKUP等へ変換し、`AsyncClient`の直列queueへ積む。
3. workerはsession・role・入力状態を検査し、LEへ同期SendEventする。
4. LEのSNAPSHOT、COMMIT、FORWARD、DONEをworkerがIPC応答へ変換する。
5. Engineはrequest ID、session、focus世代、composition世代、DONE成功を照合する。
   成功したKEYに付く窓操作通知だけを後続UIへ使う。
6. FORWARDされたキーだけを、保存した元のraw key・時刻でFcitx／アプリへ戻す。
   LEが消費したキーは戻さない。

キー配送の固定横取りは現行では行わない。候補一覧のクリックとページ移動は
Fcitxの候補UIを経由するが、物理キーのPageUp/PageDown等はLEへ渡す。
窓操作（SHOW/PAGE/HIDE）はworker snapshot schema 3の通知を使い、
内部取得や古いtransactionの副作用をUI操作に使わない。

### 3.2 詳細表示（同音語・電子辞典・解説）

1. Engineは成功したKEYのsnapshotから、詳細取得の対象（候補pageまたは現在span）を決める。
2. workerへ読み取り専用のGetDetail／EnsureDetail／QueryDictionaries等を送る。
   workerはroleとsessionを再検査し、LE cacheを読む。辞典取得はCOMMIT／FORWARDを出さない。
3. Engineは応答を`DetailFetchState`へ蓄積し、入力世代・ordinal・page・preedit・
   dictionary revision・音声chunkの完全性を検証する。
4. 検証済みの本文だけを`DetailBridge`へ渡す。bridgeはviewerへUTF-8 JSON frameを送る。
5. viewerは`parseDetailMessage()`でJSON全体・サイズ・型・上限を検証し、
   `prepareDisplay()`でHTML・画像・コピー領域・音声をwidget非依存の値へ組み立て、
   `applyDisplay()`で世代・tombstone・scope所有権を確認してから表示状態を更新する。
6. 表示中の本文は`DetailDisplayState`が所有し、取得中の`DetailFetchState`が失効しても保持する。
   SHOW通知は`DetailSelectionState`として一度だけ待ち、表示中本文を置き換えない。
7. HIDEは`detail` scopeだけを閉じる。解説`explain` scopeは独立したgenerationとtombstoneを持つ。
8. 辞典内参照のクリックはviewerからbridgeへnavigation frameとして戻り、
   Engineが新しい読み取り専用検索を発行する。外部リンクは検証済みhttp(s)の明示起動だけ。
9. 音声は`audio-chunk`で先に転送し、表示identityと一致したentryにだけ添付する。
   再生はviewerの明示クリックで`ffplay`を別プロセス起動し、自動再生しない。

### 3.3 設定GUIと辞書GUI

- 純正GTK2 PropertyAux／DicUTは別プロセスのGUIであり、`AuxService`がprivate socketで
  要求・応答を中継する。
- workerはGUI roleを通常入力roleと分離する。`ROLE_PROPERTYAUX`／`ROLE_DICUT`は
  fresh trial用、`ROLE_NATIVE_PROPERTYAUX`／`ROLE_NATIVE_DICUT`はインストール済みの
  private store用である。native roleは専用argvとstoreを要求する。
- 設定のSave/Finishはrole別の許可範囲だけを中継する。bulk OKが未修正maskを
  既定値で上書きし得る既存の注意は[`settings-coverage.md`](settings-coverage.md)に残す。
- DicUTの辞書照会は読み取り専用で、fresh storeの試験辞書とnative storeの登録辞書を
  同一の通常入力経路へ混ぜない。

### 3.4 配置と音声

- 配置は任意ビルドのKWin placement／LayerShellQtで行う。viewerがKWin一時scriptと
  D-Busの座標通知を使い、所有者・UID・期限・対象の曖昧さを検証する。
- 座標が得られない、期限切れ、対象が曖昧、複数画面の場合は固定位置へ戻る。ただし
  layer-shell自体を利用できない環境で通常windowへ自動的に切り替える保証はない。
  GNOME/Mutterの横配置は対象外である。
- 音声はviewer内の1件だけを再生し、候補変更・タブ変更・hide・終了で停止する。
  再生器へURL・辞典本文・shell commandを渡さない。

## 4. 分割後の内部構成

### 4.1 Engine

`Engine::reply()`は固定の仲裁順だけを持つdispatcherである。機能別の本体は
`engine_reply_detail.cpp`（音声chunk、現在span、設定probe/query、辞典availability、
ensure、get detail、query/search dictionary）と
`engine_reply_input.cpp`（prediction、通常input/state）へ分かれている。
仲裁順、AuxServiceの先頭処理、失敗判定順、session／epoch／generation／role／DONEの
成功条件、stale guardは分割前と同じである。

`engine_internal_helpers.h`は、複数translation unitで共有する純粋な述語・payload生成・
復号・候補listをheader-inlineで提供する。ルールの二重実装を作らないための共有であり、
Engineの状態を所有しない。

### 4.2 worker

`main.c`は起動、peer UID、session slot、role認可、readonly開始／終了、native store
capability、dispatch、予測・解説・設定、詳細表示の調整を所有する。
`worker_dictionary.c`は電子辞典のavailability／本文／検索／現在span、公開identity、
resource収集、provider順序、音声資源の集約を所有する。

両者の境界は`worker_dictionary_ops`の明示的な関数ポインタ群である。辞書moduleは
mainのstatic状態やtransportへ直接触れず、role／permission／readonly／peer UID／
generation／schema／相関の判断を持たない。dispatchと認可はmain側に残す。
query中のCOMMIT／FORWARD抑止はmainのoutput callbackがmoduleの状態を参照して行う。

### 4.3 Qt viewer

`detail_message.cpp`はwidget非依存の純粋なparserである。受信した`QJsonObject`への
pointerを保持せず、`DetailMessage`／`MessageIdentity`／`ParsedDictionary`等の値型を返す。
`Viewer::prepareDisplay()`は検証済みの値からHTML・画像・コピー領域・音声を組み立て、
`Viewer::applyDisplay()`が世代・tombstone・scope所有権を確認してから状態を更新する。
parse／prepareの失敗では表示状態・widget・音声を変更しない。

旧viewer形式（scopeなし）と新形式（`detail`／`explain`）の受信互換は維持する。
現行bridgeはscope付きで送るが、互換削除は別の仕様判断である。

配置機能のクラス責務はプロセス境界とは別に分ける。`KWinPlacementController`が
KWin Bus／Script、lease・revision・screen監視、配置policyとplacement traceを所有し、
`LayerShellSurface`が初期設定・配置適用・実効値のdedupを所有する。`Viewer`には
1000msの`FirstShowGate`と表示寿命を残し、controllerの配置結果と準備状態を使って表示する。

## 5. 状態の所有者

| 状態 | 所有者 | 寿命・境界 |
|---|---|---|
| 入力queue、保留キー、focus/epoch/composition世代 | Engine | contextのfocus・activate/deactivate・reset・destroy。古い応答は世代で捨てる。 |
| snapshot、候補、予測・校正候補 | Engine（`PredictionState`等） | 成功したtransaction単位。同一状態の定期STATEでは表示を保持する。 |
| 詳細の取得中データ | Engine `DetailFetchState` | 入力・close・hide・stale境界で破棄。表示済み本文とは別。 |
| 表示中の詳細本文・タブ・identity | Engine `DetailDisplayState` + viewer | 取得失効では消さない。実際のclose境界だけで閉じる。 |
| SHOW通知の一度きりの選択 | Engine `DetailSelectionState` | 対応する表示が成立するまで。古い取得・closeで破棄。 |
| 詳細設定readback | Engine `DetailSettingsState` | probe/queryの完了まで。ATOK設定のDisabled/Manual/Automaticの判断に使う。 |
| 辞典availability／検索transaction | Engine `DictionaryAvailabilityState`／`DictionarySearchState` | 入力世代・ordinal・dictionary identityに結び付ける。 |
| 解説の取得・表示revision | Engineのexplain状態 + viewer `explain` scope | KEYのDONE後1回のquery。独立scopeでdetailと相互に消さない。 |
| socket、framing、request相関、直列queue | AsyncClient | connectからabort/closeまで。DONE前のCOMMITを再送しない。 |
| GUI peer、Save/Finish route | AuxService | GUI peer/session単位。入力bindingとは独立。 |
| worker session、role、readonly、peer UID | worker main | session slot単位。認可はdispatchの入口で再検査。 |
| 電子辞典identity、公開mask、query出力抑止 | worker dictionary | 辞典ごとのinitial path/hash/published mask。query中だけ出力を抑止。 |
| LE session、候補・preedit・AX cache | host adapter | caller-owned session単位。callback引数は借用値としてコピー。 |
| viewerの表示generation、tombstone、tab、音声、配置 | Qt viewer | `detail`/`explain` scope別。parse→prepare→applyの成功時だけ更新。 |

特に重要な不変条件は、**取得中の詳細データと表示済みの詳細データを同じ状態にまとめない**こと、
**detailとexplainのscopeを相互に消さない**こと、**古いsession／世代／ordinalの応答で
現在の表示や入力を変更しない**ことである。

## 6. 安全境界と不変条件

- 64bit/32bit境界はwireだけで接続し、ABI構造体・pointerを渡さない。
- 製品LEのcallback出力は借用値である。IPCへ渡す場合はcallback内でコピーする。
- commitはLEのCOMMITだけから出力し、候補文字列やviewer本文から生成しない。
- キーはLEがFORWARDした場合だけ元キーへ戻す。別キー・重複・古い世代はfail closed。
- role／permission／readonly／peer UID／schema／request相関の検査を、分割や共通化で緩めない。
- viewerはframe全体を検証してから準備し、成功前に部分適用しない。不正frameは音声を止めて閉じる。
- 外部資源の自動取得、任意URL、任意ファイル、shell経由の再生を許可しない。
- 製品資産・ユーザーデータは外部・読み取り専用で扱い、リポジトリへ複製しない。
- 実GUI確認は利用者が行う。コンテナ内のbuild/CTest/CLI成功を実GUI成功と同一視しない。

## 7. 現行の制限

- 通常入力をactiveにできるinput contextは同時に1つ。別contextは安全なidleまでpass-throughし、
  旧frontendのFOCUS=0完了後に単一LE sessionへ再bindする直列handoffであり、2 input contextを
  同時に多重化しない。worker／IPCは最大16 sessionを扱うが、これは通常・GUI・DicUT roleを含む
  session枠であり、同時multi-context入力を意味しない。直列handoffはEngine合成試験済み、
  実GUIでのcontext切替は未確認。
- 汎用reset、長時間安定性は未完成。
- 今回のリファクタリング後の実GUI（native Wayland／XWayland、KWin、実Fcitx5、実アプリ）は未確認。
- 実ホームの設定・ユーザー辞書には接続しない。fresh storeの隔離検証に限定する。
- 全設定項目、全キー再割当、複数辞典の選択復元・last-used永続化、候補一覧表示前の
  同音語用例（DETAIL-001）、校正支援の長文解説（PROOFREAD-001）は未完了または対象外。
- ASanの`detail_engine_audio_navigation`断続失敗（DETAIL-002）は未修正。
- 旧schema・旧viewer形式は互換維持のため残しており、廃止時期は未決定。
- パッケージの公開ライセンスと、同梱しない外部依存（legacy PangoX等）の扱いは未確定。

## 8. 参照

- 現行仕様の要約: [`current-spec.md`](current-spec.md)
- IPC v3: [`ipc-v1.md`](ipc-v1.md)
- 詳細viewer: [`detail-viewer-protocol.md`](detail-viewer-protocol.md)
- 設定の実測範囲: [`settings-coverage.md`](settings-coverage.md)
- 証跡: [`evidence/REPORT.md`](evidence/REPORT.md)
- 旧headless構成: [`history/architecture-headless-2026-11-05.md`](history/architecture-headless-2026-11-05.md)
