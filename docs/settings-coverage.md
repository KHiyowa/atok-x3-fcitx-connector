# 設定カバレッジ監査（隔離・native LE）

## 2026-12-13 危険な省入力basenameの復旧UX実測

- `/tmp/opencode/basename232-repair-realle-20261212T185330Z-1341169/FINDINGS-real-le-gui.md` に基づく。実LE・実Fcitx5・純正32bit GTK2 PropertyAuxをXvfb上のX11で試験した。ネットワーク無効、製品/runtime読み取り専用、runごとのfresh private store、UID/GID 1000であり、ホストGUI、実ユーザーstore、HOME、製品設定は使用・変更していない。
- 既定prefix 28バイトでbasename 232バイトを含む危険storeはcreateが`E_STATE`で拒否され、GUIを開けなかった。workerはexit 0でstore bytesも不変。行削除・明示空値はcreateこそ通るが純正GUIが起動直後にSIGSEGV相当exit 245となる。`OFF,1,,`もGetがtype104 `E_REQUEST`で失敗するため、これらは修復案にしない。
- 危険値を231バイトへ短縮した場合のみ、create、Get、5行のGUI表示、無変更OK／Save、worker再起動後のGet・再表示まで一致した。短縮後の辞書が存在しない場合は「存在しません」と表示された。GUIの「追加・削除」では既存system/current行を削除できず、表示された既存行の削除操作も無効だった。
- 従って行削除・空化・自動切詰めを既定修復にせず、行数を維持した有効basenameへの置換を、バックアップ・原子的更新・再検査と固定診断（対象slot、バックアップ、修復案内）とともに設計する必要がある。復旧判定にはcreate拒否が解消したことだけでなく、実GUIのcreate/Get/表示も含める。修復支援・診断は未実装・未試験。
- 231バイトは既定28バイトprefixでの境界値で、`prefix + basename + NUL <= 260`に余裕がない。カスタムprefixが長い環境ではより短い上限が必要であり、231を普遍的上限とみなさない。`[Other]`の同長値はsection限定scan対象外で、createを妨げず変更もされなかった。
- 実Wayland／KWin／XWayland、実デスクトップやアプリへの入力効果、実ユーザーstore、カスタムprefixは未確認。Xvfb上のGUI確認を実Wayland確認や入力成功と扱わない。詳細は`docs/evidence/REPORT.md`の同日節と上記FINDINGSを参照。

更新: 2026-10-20。対象: ATOK X3 Fcitx Connector の設定項目横断監査。

本文書は「全設定の解放」に向けた、現時点の**実測範囲と未検証範囲**の切り分けを記録する。
全設定の対応完了や、純正GUI・Fcitx・実デスクトップでの動作を意味しない。

**2026-10-20 追加**: 電子辞典設定の空リストGetも、既知形式に限定して修正・純正GUIで独立検証済み（§5.12）。
他のmaskの注意と実デスクトップ未検証は継続する。

**2026-10-19 時点の到達点**: これまで確認した2欠陥は、いずれも**限られた範囲で修正・独立検証済み**:

1. **既存input contextへの伝播不具合** → `src/worker/main.c`（`a6934ae2…`）の内部 canonical Main Finish
   fan-outで修正。親がCLI（multi-bulk、両 ordinary SC）と**純正installed GTK2＋実Fcitx**の句読点GUIで
   独立検証済み（5.10／5.11）。
2. **Get/readback（再表示）不具合** → `src/ipc/dicset_profile.c`（`cf5ce9fb…`）の worker GET overlayで、
   **実測済み2 maskのみ**（`入力・変換/句読点モード` width4、`スペースキー全角入力` width5）を修正。
   **他の codec-3 項目（~20の静的推定）は未修正**で、GUIの bulk OK は未修正 mask を誤った既定値で
   上書きしうるため**警告は継続**。

以下の §5.3〜§5.10 は**経緯（historical）**であり、上記最新状況で一部 superseded（当時の未修正状態を
記録）。最新の到達点は **§5.11／§5.12** と **§6** を参照。今回の修正はまだ実環境へ配置していない。

## 1. 目的と検証境界

- 目的は、どの設定が実測で機能するかを切り分け、**readback契約または実際の保存に失敗した項目だけ**
  を逆解析対象に絞ること。`persistence: failed` は検証契約（Get）の失敗を意味し、実保存の失敗を
  必ずしも意味しないため、独立した実入力の証拠と併せて判断する。
- 本監査は隔離Docker内の **native LE IPC** 試験であり、純正GTK2 GUI、Fcitx5連携、実デスクトップ
  （KWin/Wayland/XWayland）での入力は対象外。ただし §5.11 で**純正installed GTK2＋実Fcitxの隔離
  acceptance**を別途追加した（実VM/Waylandは引き続き対象外）。
- 隔離コンテナでのビルド／CLI／IPC 成功を、実GUIや実デスクトップの成功とは扱わない。

## 2. カバレッジ区分

| 区分 | 意味 | 証拠キー |
|---|---|---|
| persisted | 変更が Save 後に readback / reopen（新しいGUI-role context）/ worker再起動を越えて保持 | `persistence` |
| effect | 実際の挙動が変化したこと（例: 入力文字種の実コミット） | `effect`（`behavior_expected`/`behavior_observed`） |
| UI | 実GUI widget / panel で値を観測したこと | `gui`（`gui_expected`/`gui_observed`） |
| frontend conflict | 設定がFcitxに効かないfrontend専用（panel/color/palette等）。Fcitx側の無変化は保存失敗の証拠ではない | なし |
| untested | 未試行 | なし |

- `persistence` が `passed` でも `effect`／`gui` は自動では `passed` にならない。逆も同様に独立。
- 未観測は `unverified`。値を捏造しない。判定意味は `tools/probe/settings_matrix.py` の
  `plan_cases` / `classify_case` に実装されている。

### 2.1 効果の軸（必ず区別する）

| 軸 | 意味 | 現状 |
|---|---|---|
| storage | Saveがstoreに書かれ保持されるか | 実測で成立（75 matrix persistence＋direct） |
| GET/readback | 保存値がGetで読み戻せるか | 実測2 mask（5.11）と電子辞典の既知リスト形式（5.12）を修正・独立検証済み。他codec-3（~20静的推定）は未修正でUI bulk OKで上書きしうる→警告継続 |
| new input IC effect | Save後に**新規作成**したinput contextで実入力が変わるか | 実測で成立（入力文字種5択、space、punctuation） |
| preexisting input IC effect | Save前から存在するinput contextで実入力が変わるか | **修正・CLI＋純正GUI句読点で独立検証済み**（5.10／5.11）。他設定／VMは未検証 |
| worker restart | worker再起動後も保持されるか | 実測で成立（新store・新worker） |
| real desktop | 実VM/KWin/Wayland/デスクトップアプリで実際に反映されるか | **未検証**（純正GTK2隔離GUIは別軸。VM/Waylandは未検証） |

- `persistence`（matrix）は **new role＋worker restart のGet** を見るだけで、live effectやGUIを
  証明しない。**75/75を「live 75効果」と一般化しない**。GUI／effectは unverified。

## 3. 現行インストール経路の権限（source）

- `tools/package/installed_gui.py` の `FILTERED_ENV` は旧 kana-only / mode-only 系の環境変数
  （`ATOK_PROPERTYAUX_ALLOW_KANA_SAVE`、`ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY`、
  `ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE` 等）を継承から除去し、書込み可能なPropertyAux起動では
  `ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1` を設定する。
- `src/ipc/native_save_policy.c` は Save（index 4）に対し、command class `0x04200004`（bulk）、
  `0x04200008`/`0x04200009`（section/key）、`0x0420000a`/`0x0420000b`（Finish）を、wire上限
  （`AUX_WIRE_MAX_VALUES`）とUTF-16妥当性の範囲で**任意の section/key 値**について許可する。
- したがって現行のインストール済み経路は mode-only ではない。ただし**全機能対応を意味しない**。
- クリア / 保守系 command class `0x04200001` / `0x04200002` / `0x0420000c` は source で拒否される
  （許可list外）。
- これらの権限gateは、実測で失敗が観測されるまで変更しない。

## 4. スキーマ母集団

外部の正規化schema（親が隔離Dockerで生成、repo外）:
`/tmp/opencode/settings-audit-20261019-01/schema.json`
（version 1、generator `normalize-schema-v1`、source_sha256 `a5495263…`）。

- named items **207**、excluded **31**。
- scalar enum codec（codec 2/10 かつ enum あり）は **82行**。
- うち wire identity が一意な候補は **77行**: 入力・変換 **74**、ＡＴＯＫパレット **2**、辞書引き **1**。
- 残り **5行** は wire alias（`wire_identity_ambiguous`）で、自動結合・自動書込みをしない。
- 未知codec・blob・alias は「未検証」として明示し、**未試行だけを理由に「非対応」とは記録しない**。
- 製品由来の項目ラベル / 一覧表そのものはrepoへ複写しない（件数と区分のみ記録）。

## 5. 実測結果

### 5.1 横断matrix initial run: 候補77件すべて persistence passed

- 親が private Docker（`atok-x3-test:bookworm`、network none、repo／製品ro、UID1000、新規の明示
  scratch tmpfs）で直接native matrixを実行した。前回storeのない fresh unique container scratch を
  使った親制御の initial run。
- 77候補（入力・変換 74／ＡＴＯＫパレット 2／辞書引き 1）**すべて `persistence: passed`**、
  130 skipped、`effect`／`gui` は全件 `unverified`。
- 77本のraw logすべてが STOP と `disconnect` result 0 を記録している（`raw/` に77 log）。
- runnerはcode reviewで見つかった独立RED（既定scratch storeの再実行間での再利用、非zero worker exitの
  無視、設定可能なoutput root escape）を修正した安全な最終版がdelegatedで完了。delegated matrixは
  `/tmp/opencode/settings-audit-20261019-01/matrix-run-01/run/` に **75 probed pass / 132 skipped**
  （ＡＴＯＫパレット2行は保存方針維持のためdeferred）、各caseは実際の2 generationで異なるpid・exit0。
  **親の final independent rerun は 5.6 で完了した。**
- 親のinitial controlled run（77 pass、ＡＴＯＫパレット2を含むが**storageのみ**）と区別して読むこと。
  証跡: `/tmp/opencode/settings-audit-20261019-01/matrix-parent-initial-01/{MATRIX.md,matrix.json,summary.json,raw/}`、
  delegatedは `/tmp/opencode/settings-audit-20261019-01/matrix-run-01/run/`。

### 5.2 入力文字種（1設定の5択）

- 対象は「入力・変換」section の **入力文字種** 1項目。以下の5 target は同項目の enum 5択であり、
  **5つの別設定ではない**。
- 5 target と実コミット: ひらがな→`あいう`、全角カタカナ→`アイウ`、半角カタカナ→`ｱｲｳ`、
  全角英数→`ａｉｕ`、半角英数→`aiu`。
- 各 case は fresh per-case store で、Save の後に**実際のworker再起動**（pid 7→8 / 9→10 /
  11→12 / 13→14 / 15→16）を行い、再起動前後の両方で profile Get が target と完全一致し、
  実コミットも一致した。全 observation の `worker_exit` は 0。
- 判定: 当該1項目については、readback / reopen / 再起動を越えた保持と実コミット（effect）が実測で
  確認できた。`gui` と Fcitx はどちらも `unverified`。
- **重要な限定**: これらの effect は **Save後に新規作成した input context**（または worker再起動後）
  でのもの。**Save前から存在する context は別軸**で、5.7 のとおり不具合がある（`--existing-context`）。
- 最新の positive rerun `input-types-parent-02`（同じevidence root）でも5 choicesすべて
  `readback`／`effect` passed（再起動を越えて保持、pids 7〜16、exit0）。これも新規input contextでの
  effectである。
- 証跡: `/tmp/opencode/settings-audit-20261019-01/input-types-parent-01/summary.json`、
  `input-types-parent-02/summary.json`。

### 5.3 句読点モード（codec 3 bitmask）: Get/readback（再表示）不具合【重要】

- 対象は「入力・変換」の `句読点モード`（id `g_InputCnvProfItem:5`、codec 3、min 0 max 15、
  enum なし）。scalar enum候補ではないため matrix では未probe。
- 権威証跡は `punctuation-direct-parent-05`。6値 `1111`／`0111`／`1011`／`1101`／`1110`／`0000` を、
  各2つの異なるworker pid（7〜18）で Save → **実際の入力**（input `a.,/[]`）→ 実worker再起動で検証。
  全 observation は exit0。
- **実際の入力効果と保持は成立している**: commitは各値で期待どおり完全一致し、再起動後も一致。
  `1111`→`あ。、・「」`、`0111`→`あ．、・「」`、`1011`→`あ。，・「」`、`1101`→`あ。、／「」`、
  `1110`→`あ。、・［］`、`0000`→`あ．，／［］`。**全6件 effect passed** ＝ 保存は適用され永続する。
  **ただしこの effect は Save後に新規作成した input context での観測**であり、既存contextは5.7参照。
- 一方 **GET は全値で `1111` を返す**（pre-Finish／post-Finish／再起動のすべて）。この run の effect は
  **Save後に新規作成した input context** で観測したもので、**既存 context は別途 stale**（5.7）。
  したがって「壊れているのは readback／再表示のみ」は **new-IC限定**の言明である。
- 中間証跡 `-01`／`-02`／`-03` は Get assertion で停止し、不一致時の入力を観測しなかったため
  effect を結論できなかった（不完全な intermediate として保存）。`-04` は `a.` のみでperiodを、
  `-05` は5記号で4 flag を検証した。
- 実純正 installed GTK2 + 実Fcitx（`gui-punctuation-parent-01`、phase `installed_gtk2_pass`）でも
  同じ: GUIが `0111` を送信（idx177 Save04）→実LE ACK（idx178 `6,0,0x04300004,30,1,0`）→DONE0
  （idx181）→`MainFinish` `0x0420000a` 通過（idx277）→新nativeGUI session3（idx295）のreadbackは
  再び `1111`（idx345）。GUIの再表示も同じGet不具合の影響を受ける。
- readback失敗は **Save直後**に発生しており、StyleFinish／Fcitx／GUI bulk／worker再起動だけに起因する
  問題ではない。
- 注意: matrixの `persistence: failed` は **検証契約（Get readback）の失敗**を意味し、実際の保存の
  失敗を証明しない。`failed_phase` と独立した実入力の証拠を併せて判断する。
- 証跡: `/tmp/opencode/settings-audit-20261019-01/punctuation-direct-parent-05/summary.json`（権威）、
  `-04`／`-05`、`gui-punctuation-parent-01`。

### 5.4 純正GUI acceptance と mode-only checker の限界

- 純正 installed GTK2 + 実Fcitx の標準 acceptance は成功: mode `Ｒ漢`→`カナ漢`、GUI/engine readback
  一致、通常アプリの実commit `地`、GUI exit1、worker exit0、uninstall後のprivate store保持。
- 一方 generic punctuation 変更は GUI readback で `1111` に戻り、標準 acceptance（modeのみ）の
  checker だけでは **不十分**であることが示された。ただし 5.3 のとおり実際の保存・保持は別途成立して
  いるため、これは **GUI/Get再表示の問題**として扱う。
- この設定readbackのGUI closeは診断用 `xdotool windowclose` を使用している。**proper WM titlebar
  lifecycle は本試験では検証していない**。
- 証跡: `/tmp/opencode/settings-audit-20261019-01/gui-punctuation-parent-01/summary.json`。

### 5.5 スペースキー全角入力（codec 3 bitmask）: 同じGet不具合、実効果は保持

- 対象は「入力・変換」の `スペースキー全角入力`（codec 3 bitmask）。`句読点モード` と**同じcodec 3
  readback欠陥**を示す（→ readback不具合は既知2件）。
- 直接native LE `check_settings_input_types.py --space`（`space-direct-parent-01`）: 各2 generationで
  異なるworker pid（7→8、9→10）、全 exit0。
  - target `11111`（control）: GET/readback一致、効果あり（commit `　` U+3000、forward `10,10,0`）。
  - target `00000`: **GETは常に `11111`**（pre-Finish／post-Finish／再起動）で readback failed。一方で
    実効果は保持: COMMITなし・実FORWARD `(32,32,0)`＋Enter FORWARD `(10,10,0)` が両generation・
    再起動後も一致。
- したがって storage／**new-IC effect** の保持は LE boundary で成立し、壊れているのは GET（readback/
  再表示）と、**既存input contextへの伝播**（5.7）。この run の effect は Save後の新規input contextで
  観測したもの。
- ただし観測したASCII出力は **engine FORWARD** であり、**実際のGUIアプリのテキストreadbackではない**。
  実VMでのスペース入力経路は未検証のまま。
- 証跡: `/tmp/opencode/settings-audit-20261019-01/space-direct-parent-01/summary.json`。

### 5.6 親の final independent matrix（確定）

- 権威: `/tmp/opencode/settings-audit-20261019-01/matrix-parent-final-02/`。207 rows、**75 passed／
  132 skipped**。75件それぞれが **2つの異なるworker pid（計150 generation）**を持ち、全generationで
  `stop_status=0`・`stop_forced=false`・`stop_error=null`。`effect`／`gui` は全件 `unverified`。
- 最初の final 試行 `matrix-parent-final-01/` は **全75件が phase=start で失敗**した。原因は scratch
  pathが長くUnix socket path長を超えたこと（`socket_ready=false`・`spawn_exit=2`）。**設定項目の失敗
  ではなく**、failed evidence として保全した。短い `--scratch /tmp/opencode/s` で final-02 は全75成功。
- 注意: matrix CLIの exit code 0 は「収集処理が走った」ことのみを意味し、全passを意味しない
  （final-01 も exit0 だった）。**必ず rows を検査する**（`persistence`／`failed_phase`／
  `worker_lifecycle`）。
- 集計の読み方: primary count は **207行／75 passed／132 skipped**。132 skipped のうち **2件**
  （`句読点モード`、`スペースキー全角入力`）は別途GET不具合として実測済みで、effectは機能している。
  以前の「129件未probe」という数え方は使わない（初期matrixのpalette 2まで戻すと 207−77−2=128 となり
  誤り）。**75＋132を主とし、2件のskipは別途検証済み**として扱う。
- source hash: `run_settings_matrix.py` `601582e4…`、`settings_matrix.py` `fd9aa2de…`、
  `tests/probe/check_settings_input_types.py` `46d64586…`。

### 5.7 既存input contextへの伝播不具合（第2の欠陥）

- 追加した `--existing-context` は、native input session id 3 を **Save04＋Finish0a より前に** CREATE／
  FOCUS し、既存contextでの実入力を観測する（従来テストは Save後に作った新規contextでのみ観測して
  いたため、この欠陥を見逃していた）。
- `space-existing-parent-01/`（target `00000`）: generation 0 の**既存input sid3は COMMIT `　`（U+3000）
  のまま FAIL**（`effect_matches: false`）。generation 1 の**実worker再起動後の新input sid3は
  FORWARD `(32,32,0)` で PASS**。control `11111` は両generation PASS。全 exit0。
- `space-refocus-parent-01/`（`--refocus-after-save`、公開FOCUS 0→1・同じid・DESTROYなし）:
  同じく**既存contextでFAIL**し、focus cycleでは直らない。
- `input-types-existing-parent-01/`: 5 choicesとも **readbackは常に正しく、再起動保持も成立**するが、
  generation 0 の既存contextでは **非default 4件（全角カタカナ／半角カタカナ／全角英数／半角英数）が
  依然 `あいう` をcommitして FAIL**。generation 1（再起動後）は期待どおり PASS。ひらがなcontrolは
  両generation PASS。
- 結論: codec 3 の Get 不具合とは**別の、より一般的な LIVE propagation 欠陥**。stored／new-ICは動作し、
  existing-ICはstaleである。したがって旧来の「保存は効いているが読戻しだけ」は**全体としては不正確**。
- 再現に必要なのは **Save後の既存context refresh**であり、worker再起動は**アーキテクチャ上の要件では
  ない**（新しいinput context作成で足りる）。ただし検証済みの手動IM toggle手順はまだなく、
  VMワークアラウンドとして断定しない。
- 証跡: `/tmp/opencode/settings-audit-20261019-01/{space-existing-parent-01,space-refocus-parent-01,input-types-existing-parent-01}/summary.json`。

### 5.8 純正GUI証跡へのRED probe

- 親は `tests/probe/check_settings_gui_readback.py` を追加し、Docker（network none、repo／製品ro）で
  実GUI証跡 `gui-punctuation-parent-01/worker-frames.json` に対して実行した。
- コマンド: `--section 入力・変換 --key 句読点モード --expected 0111`。結果は
  **FAIL（`new GUI Get mismatch: expected='0111', observed='1111'`）**。純正GUIの期待値 `0111` に対し
  新context Getが `1111` を返すことを、mode-only checkerとは別に検証する。
- このprobeは Save ACK・Finish ACK・新context Get を個別に検査する。**source／製品fixはまだない**。
- 証跡: `/tmp/opencode/settings-audit-20261019-01/gui-punctuation-parent-01/worker-frames.json` と
  probe（`tests/probe/check_settings_gui_readback.py`）。

### 5.9 バイナリ解析による原因（GET と 既存context）

出典: `/tmp/opencode/settings-bitmask-readback-analysis-20261019-01/FINDINGS.md`、
`/tmp/opencode/settings-existing-context-analysis-20261019-01/FINDINGS.md`（いずれもrepo外、製品ro）。

**GET（codec-3 bitmask）**

- 原因: `0x04200003 GRP_GetProperty` は codec-3 を per-context `ATOKOPENPARM`（`CAtokSessionMng+0x128`）
  から描画する。この image は `memset(-1)`（全0xFF）で確保され、native-worker経路では profile store
  から seed されない。bit単位formatterは各bitを個別判定し 0xFF → 全 `1` 文字列（`1111`/`11111`）を
  返す。formatterは0xFFで失敗しないため、正しいINI-text fallback（`GetProfiles2`）に到達しない。
- scalar/enum系 handlerはbyteをrange-checkする（例 0/1）ため 0xFF で失敗し、INI fallbackで正しい値を
  返す — これが mode-only checker が通る理由。
- store（`atokx3.aen`）は正しい。engine effect経路（SetProfiles書込み、Finish→engine reload）は store
  fileを直接読み書きし `session+0x128` に依存しない — ゆえに effect／再起動保持はOK。
- **訂正（範囲限定）**: 以前の静的所見「`session+0x128` へは決して書かれない／+128 contentsは常に
  unseeded」は**範囲が広すぎた**。live解析が `CAtokSessionMng::GetSessionStatus` → engine
  `ATOKgetAllState` による **`+0x128` への seed** を確認した。呼び出し元は `OpenPropertyDlg`
  （LE keybind `KRS_PLTCUSTOMIZE` 経由）のみで、**native-worker GUI経路ではこれが省略されている**。
  つまり **native workerのGUI Getが unseeded** なのであって、**製品全域のバグ／global no-writes
  ではない**。
- 影響範囲: schemaのcodec-3 20件は GPAP mask handler 経由で同様に影響しうるが、**実測で確認したGet
  失敗は2件**（`句読点モード`、`スペースキー全角入力`）。**残りは機構からの静的推定**であり、
  20件すべてが検証済み・GUI/effect検証済みとは扱わない。

**既存context伝播**

- `GRP_FinishSaveProperty`（`0x0420000a`）の全効果は**要求した session のみ**に適用される（engine
  in-place reload `ChangeSessionStatus`→`ATOKchangeAllState`）。他contextへの session-list loopはない。
  だから GUI session 2 の Save+Finish では既存 session 3 の挙動が古いまま残る。
- 通知 `0x8F100003 [4,0,cmd,0]`／`0x8F100001 [4,1,cmd,0]+key text` は desktop BasicAux owner
  （最後にfocusされた通常SC）宛のみ。focus消費（`SetSCFocus`）は **keybind/romanのみ更新**し、
  conversion parameters（space幅等）は再読しない → 公開FOCUS 0→1で直らない理由。
- `if_ResetSC` は **LE no-op**。`SC_REALIZE`／TriggerOnはreloadでない。`if_CreateSC` は profileを
  読むため **新規SCは正しく、既存SCは誤り**。
- 候補機構: 既存のidleな通常SCへ**同じ canonical Main Finish**を内部fan-out（exact ACK、ID保持、
  COMMIT/FORWARDなし、idle barrier）。この機構は **5.10 で実装されCLI独立検証された**。
- GET側の候補: option A（`0x04200003` replyを whitelist済み codec-3 pairについて live `atokx3.aen`
  の `[section]` 行から検証済み bit string で overlay。`dicset_profile` と同型）／option B
  （`GetProfileFromContext` を whitelist key で 0 にし INI fallback を強制）。**どちらも未実装**。
  canonical init（`ATOKgetAllState`）も考慮するが public API ではない。
- 実装担当の coder session は `ses_eaca441beffe1ZEcy4iqBO74Hb`（**live source worker/hostのみ**、
  **GET fixは含まない**）。親はREDテストを先に用意済み。**新コードはまだ検証されておらず、fixedと
  主張しない**。
- 追加証跡: `input-types-existing-parent-02`（Finish token 37＝非zeroでecho検査、Finish中の
  COMMIT/FORWARDなしをassert。5 Get pass、control pass、非default 4件の gen0 で `あいう` FAIL、
  gen1 restartで pass、全 exit0、Finish text空）。`space-existing-parent-02`（input CREATE+FOCUSを
  **GUI role createより前**に行う stronger order。同じ `00000` 旧ctx FAIL、restart PASS）。
- 診断注意: LD_PRELOAD interposition wrapper の flow が entry dump 後に abort した。これは**製品の
  passではない**（interposition abort を product pass と扱わない）。

### 5.10 既存context refresh の実装（CLI独立検証済み、GETは未修正）

- 実装: `src/worker/main.c`（sha256 `ec6ade66f4f8de9a76b37df09be66ae446e3e379cc4bf972e307191dcb488a5e`、
  約+75行、**未commit**）。GUI Finish の exact ACK 後に、内部 canonical Main Finish を通常roleへ
  fan-outする。同一id・SC再作成なし・host focusなし・新wireなし。全ACK検証、想定外出力は抑止し
  poisonでKEY/LOOKUPをblock、全sessionのidle barrier維持。**GET bugは未修正**。
- 親は Docker `atok-x3-test:bookworm`（readonly repo＋IIIMF、外部fresh）で **独立再ビルド**:
  `/tmp/opencode/settings-live-refresh-parent-20261019-01/build/atok-worker`（既存 `build/` は上書きせず）。
- 独立CLI証跡:
  - `types-multi-busy-01`（`--existing-context --second-existing-context --busy-finish-check`）: 5 input
    types すべて **readback＋effect passed**（sid3既focus／sid4初期unfocus）、gen0（同SC, Save後）・
    gen1（restart）とも。busy Finishは E_STATE・preedit不変・出力なし。real Finishは非zero token 37で
    COMMIT/FORWARDなし。
  - `space-multi-busy-01`: `11111`／`00000` とも **両ordinary SC・両generationで effect passed**。
    `00000` の同SCは旧 `COMMIT U+3000` ではなく **FORWARD `(32,32,0)`** に是正。
  - **ただし `00000` の readback は依然 `11111`**（GET bug）。そのため本probeは **exit1 が期待値**で、
    **full PASSとは称さない**（GETは別問題）。
  - baseline RED `input-types-multi-busy-parent-red-01`（保全）: 非default 4件の gen0 で **両input SCが
    旧 `あいう` FAIL**、restartは全pass、busy barrier pass。
- 親の独立full unit: patch後 **177/177 PASS（16.391s）**（`atok-installed-gtk2:resolute`、readonly
  repo／headers、tmpfs build）。
- 制約: **純正GUI／Fcitx／VM／Waylandでの実検証はまだない**。host install／設定変更／commit／pushなし。
  sourceは未commit、既存 `build/worker` は旧のまま、**明示的なinstalled payloadは利用者承認まで旧**。
- 残存poisonは後続の明示Saveを許すが **KEY/LOOKUPはblockのまま** — これは**制限であり full recovery
  ではない**。
- 他coderの「IPC passes」主張は**親独立検証とは区別**する（まだ親検証前）。
- **利用者への注意は継続**: GETが壊れているため、readback確認で誤った既定値をそのまま bulk resave
  しないよう、確認後は **Cancel** を使う（5.8／§6 GUI警告）。

### 5.11 Readback修正（worker GET overlay）と final 検証【最新】

- 実装: `src/ipc/dicset_profile.c`（`cf5ce9fb89e8cc0f2a69313450e38e23478165209f1335628094ffc2eee3790c`）／
  `.h`（`fc628bfb2fdbef514b40bee74e1e196f2a7926cf7744a9c17100277a21842559`）＋`src/worker/main.c`
  （`a6934ae2dbe0f122bdfc2b67fda95776ed049e978a5ad5b0709b9c3567bcc7b6`）。live fan-out（5.10）は維持。
- スコープは**厳密に2 mask**: `入力・変換/句読点モード`（width 4）と `入力・変換/スペースキー全角入力`
  （width 5）。`シフトスペースキー全角入力` や他の ~20 codec-3 は**対象外**（claimしない）。
- 方式: liveでpinしたprofileを既存のstrictなUID／mode／no-follow／race／size検証で読み、2-slot owner
  cleanup、GET replyを全key／token／countsで厳密correlate。未知scalarは raw 透過、duplicateは invalidで
  fail-closed。**Save cacheなし・store書込みなし・製品patchなし・新wire typeなし**。
- 失敗時: 対象keyが valid profile に無ければ **LE値を保持**（missing→passthrough）。bit値が不正
  （例 `1112`）や profile unsafe は **E_ENGINE**。`.aen` 不在の既知Getも **E_ENGINE**。
- API/unit helper: `dicset_profile_bitmask_value`（新）。親独立 review＋Docker build（readonly／
  network none／synthetic passwd／UID1000）で `/tmp/opencode/settings-readback-parent-20261019-01/build/atok-worker`
  sha256 `6745903377e25a979d89886cc07bebb9613d5b4d3aa799e53d47986904cac3a9`。
- 親独立 full Python **182/182 PASS（16.612s）**。新 pure bitmask unit 5 methods、readonly C scope
  `test_readonly_fop.sh`（**新 `test_bitmask_worker.c` を含む**）PASS: synthetic 106-key GUI bulkで
  2 target置換、6 wrong-reply neg、normal role分離、0644 unsafe profile、invalid `1112`、new file
  `1011` で cacheなし、missing target passthrough。
- CLI独立証跡（すべて親、fresh）:
  - `space-multi-bulk-01`（`--space --bulk-readback --existing-context --second-existing-context --busy-finish-check`）:
    2値とも **Get＋effect PASS**。
  - `punc-multi-bulk-01`（`--punctuation` 同flags）: 6値とも **Get＋effect PASS**。
  - 各case: 2 distinct workers・全exit0・両 ordinary SC（sid3既focus／sid4初期unfocus）でID保持、gen0で
    restartなしにSaveを反映。post-Finish single Get／editing bulk／new GUI 5 bulk／restart Get すべてtarget。
    busy FinishはE_STATEでpreedit不変、normal Finish token37でCOMMIT/FORWARDなし。
- final regression matrix `matrix-after-readback-01`（current NEW worker `67459033…`）: 207 inventory、
  **75 scalar cases すべて persistence PASS／132 skipped**。各2 distinct pids（計150 clean generations）、
  `stop_status=0`／`stop_forced=false`／`stop_error=null`。effect／gui は matrix では unverified。
- 純正installed GTK2＋実Fcitx の隔離acceptance（**新worker**、`/var/tmp/atok-settings-readback-gui-parent-20261019-01/`）:
  phase `installed_gtk2_pass`、worker exit0／GUI exit1、mode readback `Ｒ漢`→`カナ漢`、通常commit `地`、
  network none／product ro／no host display／no host home。
  - 専用RED checker `check_settings_gui_readback.py` を**新worker-frames.json**に対しDockerで実行:
    `--section 入力・変換 --key 句読点モード --expected 0111` は **PASS**（baseline `1111`→genuine Save
    `0111`→MainFinish ACK→新GUI sid3 Get `0111`、sid2→3）。旧 `gui-punctuation-parent-01` の FAIL
    （`1111`）は履歴として保全。
  - mode-only generic GUI checkerは**唯一の証明ではない**。専用checkerの実Get結果が punc の証明
    （pixel／widget検査ではない）。
- 正直な限界:
  - `space` の純正GUI edit/reopen は**個別には未検証**（CLI 2 patternのみ）。
  - 実VM／Wayland／KWin／XWayland の手動確認はなし。
  - runnerは未だ診断用 `xdotool windowclose` を使用 — **proper WM titlebar lifecycle は本acceptanceの
    主張ではない**。
  - 純正GUIの bulk Get は他の codec-3 mask でも依然誤るため、**UIの bulk OK は未修正 mask を上書き
    しうる**。既知2件は修正済みだが**他の mask には警告継続**。
  - 純正GUI句読点の**実入力記号は個別には未計測**（CLI pattern入力のみ）。通常GUI入力 `地` は安全性の
    統合確認。
- テスト意味論の訂正（以前のRED記録は保全）: 以前のprobeに親が誤って「pre-Finish Get == 未来のtarget」
  assertを入れていた。`.aen` がflushされるのは Main Finish `0x0420000a` のみで Save04 ではない。親は
  assertを**より強いfile baseline契約**に置換: `stored_bitmask()` は fresh private `users/*/atokx3.aen` の
  **既知keyのみ**を読み、`baseline_store/baseline_Get`・`pre_finish_store/pre_finish_Get` を記録し、
  Finish前は file不変かつ Get==現file、Finish後は file/Get==target をassert。両fresh probeで
  baseline `11010` 等が pre-Finish と一致、target が post で一致することを独立確認。**捏造した
  last-Save cacheではない**。古い「preFinishが新targetでなければならない」期待は誤りだったと透明に
  訂正（**古いREDが全てbugだったと主張しない**）。
- 展開: 新fixは**未rollout**（fresh private Docker installのみ）。repo／`build/`／workerは**旧のまま**、
  利用者のVM installedも旧のまま。host install／入力config／製品原本変更／commit／pushなし。sourceは
  未commit。`git diff --check` clean。

### 5.12 電子辞典リストの空Get修正と純正GUI再表示（2026-10-20）

- `[辞書引き]` の日本語・英語各30枠で、保存済みなのに製品Getが空値を成功として返し、
  OKでその空値を保存する不具合を再現した。contextの空名slotがINI fallbackを抑制する経路を解析。
  正確な初期化instanceの配線までは未確定で、LE内部の初期化を全面修正したとは扱わない。
- workerはGUI roleだけでlive pinned profileを読み、既知の `ON/OFF,1,basename.drt` を
  製品と同じ末尾カンマ付きGetへ変換する。空枠とOFFを区別、missingはLE値保持。
  basename／IDの範囲は保守的で、不正・unsafeなprofileは失敗する。Save cache・保存値の直接変更はない。
- C合成回帰: 全60枠・123返信文字列、全角１〜３０、通常roleの非変更、返信correlation、
  不正権限／path、live更新、OFF、古い非空LE値の明示的削除を確認。既存suiteに登録し、ASan／UBSanもPASS。
  Python単体182件、space2例・句読点6例の既存context／bulk／新worker再試験もPASS。
- 実GUI: 隔離GTK2＋Fcitx＋Xvfb／openboxで、駅名・単漢字の日本語2辞典と英語の駅名が表示されることを確認。
  OK後の再表示でも保持し、駅名をOFFにした別試験でもOFFのまま再表示されることをwidgetとwireで確認。
  両方の保存済みstoreをコピーし、新しいcontainer／workerで開く試験も成功した。
- 最終worker SHA256 `80025619ab58f1b7210844f81dd2e30fda3a7cc79f4d39015f25ad06351fb7ac`。
  親の独立再ビルドと一致。主証跡は `/var/tmp/atok-edict-gui-parent-green-20261020-03/`、
  `/var/tmp/atok-edict-gui-off-parent-20261020-01/`、親build配下のspace／punctuation。
- 全設定・任意の追加辞典・実デスクトップの互換完成ではない。実環境への配置は未実施。
  別窓表示は依然設計段階。他の未修正maskに関するCancel推奨の注意は維持する。

### 5.13 省入力データの空Get（2026-10-25・読戻し修正、GUI追加削除に制限）

2026-10-25にGUI role限定の読戻し補正を実装した。live pinned profileから正規の
`システムデータ１`〜`３０`だけを取得し、純正Ar formatterの `ON/OFF,1,basename,` にする。
ラベル付きSave値の直接返却やSave処理の変更はしない。ユーザーデータ・未知key・他section・通常roleは保持する。

実機report e3c0b94で、省入力Getが3項目の保存値を拒否してGUI pending残りとすることが
分かった（実測は `detail=fieldcount fields=3` のみ、値のflag/type/nameは未採取）。
読取互換を**3field／4fieldの両方**へ広げ、3項目のうち有効な `ON|OFF,1,basename`
（末尾labelなし）だけを互換受理する。Save pathは不変、canonical wire Getだけが
`ON|OFF,1,basename,` である。flagのON|OFF、typeの1、nonempty basename・control検査、
5以上fieldの拒否、2以下fieldの拒否はそのまま。3fieldはlabel空として読み、
profileの元bytes・成功時の診断無音・`detail=fieldcount` `fields=1|2|3|5`のenumは維持。
限定静的確認では、NULL label slotなら純正codec7 Saveで3fieldを生成でき、canonical
Getの末尾commaも純正と整合する。実機値の生成元・flag/type/nameの合法性は未確定。
Docker C32回帰と、隔離した純正GTK2の旧worker表示timeout／新worker表示・profile不変の
対照試験はPASS。2026-10-26、修正版 `b3d09f8` の案内後に利用者から
**設定画面表示と省入力候補の保持・再表示に問題なし**との実機手動確認を受領した。
入力経路別や候補クリック確定など、報告のない操作は引き続き未確認。
その後、利用者から**入力中の省入力候補は出ない**との追加報告があり、入力途中の候補表示は
未解決。上記の保持・再表示確認を、この機能の表示成功と解釈しない。

- 親のC32／ASan・UBSan・LSan、readonly-FOP回帰と通常worker buildが成功。
  全30canonical slot、応答相関、live更新、明示空とmissingの区別、不正profileの拒否を確認。
- 独立の実LE CLIはfactory5件・bulk31、ラベル付き1枠保存、OFF、明示削除、3世代worker再起動をPASS。
  Get前後のprofile全byte不変と、Save対象以外の全section／key保持も検査した。
  同workerで予測候補・通常変換の実LE回帰もPASS。Python239件・2skip。
- 隔離した純正GTK2 TreeViewにfactory5件が名称とON/OFF付きで表示された。
  駅名は `OFF,1,j_ekimei.dar,` から「乗換案内 駅名省入力データ」を純正GUIが補完した。
  GUI初回Get前後のfresh store全47 entryのfingerprintも不変。
- Consumer静的解析ではPathInfoのcodec7が末尾label空を受理し、basenameでDAR registryを照合して表示名を補完することを確認。
  初期調査の「codec4」呼称はこの専用受信処理には不正確だった。空値は行なし、OFFは行保持の無効状態で、ユーザーデータはSave30枠から除外される。
- 純正GUIで慣用表現データをON→OFFに変更し、Save／ACK／正常終了後に新GUIでOFFのまま再表示することを確認。他4件も保持。
  OFF→ONへの復元Save／ACKも確認したが、その後の再表示は未確認。
- **GUI追加・削除受入は未完了**。正しいbuttonのTab focus＋Space操作でも純正GUI childがSIGSEGV（returncode -11）で終了。
  別dialogはなくFcitxは稼働。修正前workerでも再現し、今回の読戻し修正とは独立した従来の隔離環境上のblockerと判断する。
  GUIからの追加・削除の完了、実デスクトップ導入は未確認
  （親独立の純正GTK2 fixture対照は旧worker表示timeout、新workerはIsViewableかつ
  profile不変でPASS）。
  親証跡は管理外 `investigation/atok-abbrev-settings-parent-20261025-01/`、GUIは
  `investigation/atok-abbrev-settings-gui-20261025-01/REPORT.md`。以下は修正前の調査記録。

利用者から「乗換案内 駅名省入力データ」を追加しても再表示で空欄になると報告された。
隔離実LEで保存とGetを分け、親も新workerで独立再現した。

- fresh storeの `[省入力データ]` にfactory5項目が存在していても、GUI向けGetは
  `ユーザーデータ`＋`システムデータ１`〜`３０` の31値すべてを空、status成功として返す。
- ラベル付きのSave値はファイルに保持され、同じstoreを新workerで開いてもGetは空のまま。
  空GetをそのままSaveする試験では、既存システムデータ30枠が空値で上書きされた。
- **空欄で再表示された画面をOK保存せず、キャンセルすること。** 電子辞典の修正範囲には含まれない。
- 保存形式は `ON/OFF,1,basename.dar,表示名` で、電子辞典とは異なる。
  保存形式だけを根拠にGetも同じとは断定しない。追加の静的解析では専用Ar readerが
  `ON/OFF,1,basename,`（表示名なし・末尾カンマ）を生成することを特定した。
  初回調査の「INIそのままを返す」案はこの結果に反するため採用しない。
- 専用readerは非NULLの空path slotでも空文字を取得成功として返し、INI fallbackを抑える経路を持つ。
  実行時slotの初期化原因、GUI codec4の応答受理・表示名補完は未確認。
- 親証跡: `/var/tmp/atok-shonyuryoku-readback-parent-20261020-01/`。
  初回調査: `/var/tmp/atok-shonyuryoku-readback-analysis-20261020-01/FINDINGS.md`。
  形式の訂正と内部経路: 同dir `disasm/FINDINGS-q1-q2.md`。
  純正GUIのこの項目の実クリック、実VM／実ホームの状態、設定の入力効果は未検証。修正は未実装。

## 6. 未検証 / ペンディング

- **【最新】既知2欠陥は限定範囲で修正・独立検証済み**（5.11）: (a) readbackは `句読点モード`／
  `スペースキー全角入力` の**実測2 maskのみ**、(b) 既存context反映は `main.c` fan-outで修正。**他codec-3
  （~20静的推定）は未修正**、**real VM／Wayland／KWin／XWayland は未検証**、新fixは**未rollout**。
- 母集団: primaryは **207行／75 passed／132 skipped**（final-02 および readback後 `matrix-after-readback-01`
  で再確認）。readback不具合は **既知2件**（`句読点モード`、`スペースキー全角入力`。いずれもeffect／保持は
  実測済み）で、これは132 skippedのうち2件を別途検証したもの。**「129件未probe」の数え方は使わない**。
  加えて **excluded 31 special rows** があり、これはUI inventoryの全体ではない。
- alias／static tableは GUI universe の全体ではない。sectionless の dictionary set／keymap／roma は
  別扱いとする。
- テスト: 親が Docker `atok-installed-gtk2:resolute`（readonly repo／headers、synthetic passwd、tmpfs
  work/build）で **全Python unit 177/177 PASS**（baseline 16.350s、既存context patch後 16.391s）、
  **readback patch後は 182/182 PASS（16.612s）**。runner 13件＋pure 13件＋新pure bitmask 5 methods。
  readonly C scope `test_readonly_fop.sh`（**新 `test_bitmask_worker.c` を含む**）PASS。新しいRED probe
  （`check_settings_gui_readback.py`）は**専用checkerとして punc `0111` でPASS**（5.11）。
- 親の final matrix（5.6）は確定だが、これは **new role＋worker restart のGet** を見るのみで、
  **live effect／GUIへ一般化しない**。
- **両バイナリ解析は完了**（5.9）: GETは
  `/tmp/opencode/settings-bitmask-readback-analysis-20261019-01/FINDINGS.md`、既存contextは
  `/tmp/opencode/settings-existing-context-analysis-20261019-01/FINDINGS.md`。
- **既存context refresh**: 実装済み（5.10）。**readback overlay**: 実装済み（5.11）。いずれも親が
  Dockerで独立ビルドし、CLI＋（puncの）純正installed GTK2 GUIで検証した。**他codec-3／real VMは
  未検証**。**本修正をもって「全機能動作」とは主張しない**。
- 他coderの「IPC passes」主張は**親独立検証とは区別**する（未検証）。親はREDテスト済み。
- **未rollout**: repo／`build/`／workerは旧、明示installed payloadは利用者承認まで旧。sourceは未commit。
  host install／入力config／製品原本変更／commit／pushなし。
- 残存poisonは後続の明示Saveを許すが **KEY/LOOKUPはblockのまま**（**制限**であり full recoveryでは
  ない）。
- 過剰主張の回避: codec-3の影響は schema上20件のmask handlerに及ぶ**静的推定**だが、**実測で確認した
  Get失敗は2件**。20件すべてが検証済み・GUI/effect検証済みとは扱わない。
- 利用者へ原因と次の検証を伝達済み。maintenance解析は partial・paused・未enabled
  （`/tmp/opencode/settings-maintenance-analysis-20261019-01/FINDINGS-partial.md`）。
- **未完了**: 他codec-3 mask、`space`の純正GUI個別検証、real VM／Wayland／KWin／XWayland手動、rollout。
  これらが残る限り「全完了」とは扱わない。
- **証跡保全インシデント（透明記録）**: runner coderが新しいrun作成前に既存確認なしで実
  `rm -rf /tmp/opencode/settings-audit-20261019-01/matrix-run-02` を実行したと admitted。同pathの以前の
  失敗／初期証跡が削除されたかは**確定できない**（当該1pathで不明）。`matrix-run-01` は未削除、親の
  initial／final証跡は無傷。親は利用者へ通知・謝罪し、以降の削除／cleanupを全面禁止、以後の親rerunは
  fresh新pathで上書きなし。**「証跡損失なし」とは断定しない。** production外で host設定／product変更なし。
- **GUI警告**: GUIのOK（bulk-save）は**未修正の**codec-3 maskをGetの誤ったdefault値で上書きしうる。
  既知2件（句読点／space）は修正済みだが、**他のmaskには引き続き readback確認後に Cancel** を使う。
  これは実際のVM破損の証明ではない（リスク注意）。
- **利用者の観測・訂正（attribute、非難ではない）**: Save直後に既存の入力が変わらず、再起動で反映
  するとの利用者指摘が、既存context欠陥（5.7）を明らかにするきっかけになった。**利用者の操作ミスでは
  ない**。worker再起動は**要件ではなく**、必要なのは **Save後の既存context refresh**（5.10で実装、
  CLI＋純正GUI句読点で検証済み）。
- 軸の分離: **storage／GET・再表示／new-IC effect／existing-IC effect／worker restart／real desktop** を
  別軸で扱う（2.1）。matrixの75 persistenceを「live 75 effect」と読み替えない。
- frontend専用（panel/color/palette）項目がFcitxに効かないことは、保存失敗の証拠ではない。
- 実測が進むたび本節と `docs/evidence/REPORT.md` を追記する。

## 7. 再現（コンテナ内で実行、hostでは実行しない）

参考コマンド構造（各 `<...>` は外部資産 / 生成物のpath placeholder。実際は親が隔離コンテナ内で
実行する）:

```sh
docker run --rm --init --network=none --cap-drop=ALL \
  --security-opt=no-new-privileges --ulimit=core=0 --user=1000:1000 \
  --mount type=bind,source=<repo>,target=/work,readonly \
  --mount type=bind,source=<external-product>,target=<external-product>,readonly \
  --mount type=bind,source=/tmp/opencode,target=/tmp/opencode \
  --workdir /work atok-x3-test:bookworm \
  python3 tests/probe/check_settings_input_types.py \
    --worker-binary <built-32bit-worker> \
    --le-library <external-LE.so> \
    --output-dir /tmp/opencode/<new-run>/input-types-01 \
    --isolated
```

- 入力文字種は上記のまま。句読点モードの再現は同コマンドに `--punctuation` を付ける。最新の版は
  Save後のGet assertionで停止せず、**実入力のコミットまで観測する**（`-05` 相当。Getは全値 `1111` でも
  effectは各値で一致する）。
- スペースキー全角入力の再現は `--space` を付ける（`11111` control／`00000` all-half。Getは `11111`
  固定でも実効果は各値で一致。ASCII出力はengine FORWARDでありGUIアプリのテキストreadbackではない）。
- **既存input context効果**の再現は `--existing-context` を付ける（native input sid3 を Save04＋Finish0a
  より前に CREATE／FOCUS する）。さらに `--refocus-after-save` を足すと、公開FOCUS 0→1（同じid・
  DESTROYなし）後の再観測になる（5.7）。
- 横断matrix（候補の永続化一巡）は `tools/probe/run_settings_matrix.py --schema <external schema.json>
  --output-dir <new-dir> --worker-binary <built-32bit-worker> --isolated`。
- matrixは **短い `--scratch`** を使う（Unix socket path長の上限に注意。長いscratch pathでは全caseが
  phase=startで失敗しうる。例: `--scratch /tmp/opencode/s`）。CLIの exit0 は全passを意味しない。
- 既存の証跡pathは削除・cleanupしない。再実行は常に fresh な新pathを使い、上書きしない。
- 実純正GUI側の再現は親の `tests/probe/check_installed_gtk2.py`（`--ui-clicks "427,142;570,134"` と
  `--ui-ok 472,507`。optionと値の間に空白を入れる）。`--bridge /var/tmp/atok-x3-button-close-parent-20261019-01/bridge`。
  実trayではなく公開test action activateを使う。いずれもrepo／製品ro、network none、UID1000、
  fresh store を前提とする。
- 純正GUI証跡の **Save ACK／Finish ACK／新context Get** 検査は `tests/probe/check_settings_gui_readback.py
  --frames <worker-frames.json> --section 入力・変換 --key 句読点モード --expected 0111`。現状のGUI証跡では
  **FAIL（observed `1111`）**する（5.8）。

## 8. 運用メモ

- 利用者報告: DicUT の再表示が動作する（利用者報告であり、全lifecycleの検証ではない）。
- 生産gateは変更なし。host install / 設定変更 / commit / push は行っていない。
- `persistence: failed` はまず readback／再表示の不具合として扱い、独立した実入力の証拠で実保存の
  成否を切り分ける。`句読点モード`／`スペースキー全角入力` はその例で **storageは成功・Get失敗**。
  ただし第2欠陥として、**既存input contextへの伝播失敗**がある（5.7）ことも必ず併記する。
- 利用者の観測（attribute、非難ではない）: Save直後の既存入力が変わらず、IM/worker再起動後に反映する
  との報告は、既存context伝播欠陥（5.7）として再現された。**利用者の操作ミスではない**。
- focused な Get 解析の結果が出るまで最終 handoff は更新しない。早期に「全完了」とは扱わない。
- 既存証跡の削除／cleanupは禁止。再実行は fresh な新pathで行い、上書きしない。
- 修正までのGUI注意: OK（bulk-save）はGetの誤defaultで正しいbit値を上書きしうるため、readback確認後は
  Cancel を使う。

## 9. VM実機報告（attributed・未検証）

- 親は `origin/report/vm-feedback-20261018`（`d46009d`→`be3876f`）を fetch し、REPORTの新VM節（24行）を
  independent に読んだ。**merge／cherry-pickはしていない**。以下はVM報告内容の記録であり、当方の
  実測ではない。
- VM HEAD `a182f3f`。利用者は辞書終了修正が「動いている」と報告。加えて入力・変換タブの
  「スペースキーで入力する空白文字」を「常に半角」にしてOK後、再表示で元に戻ると報告。
- 稼働worker PID12805／当初PropertyAux PID16367の環境に `ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1` を
  確認。installed launcher を `ATOK_IPC_DIAG=1 … --socket /run/user/1000/atokx3/aux.sock
  --owner-pid 12338 --tool propertyaux` で起動。Save `0x04200004`、`0x04200008`／`0x04200009`、
  `0x0420000b`、Finish `0x0420000a` はreplyとDONE code=0を受信。
- ただし生payloadがなく、送信key/valueの保存／読戻し一致の証拠はない。VMの生ログ
  `/tmp/opencode/propertyaux-space-diag-20261019-01.log` は**転送されず**、REPORT本文のみ。当方は
  生ログを参照できない。
- 位置づけ: 5.5 の隔離native結果（保存成功・Get失敗）と整合する方向だが、VM実機では**未検証**。
  実デスクトップでスペース入力が直ったとは扱わない。
- 当方は新VM節を読んだ上で、REPORT全体のmergeは行わないよう利用者へ伝えている。

## 2026-11-28 追記: codec-3 bitmask bulk Get whitelist

- 2026-11-28の第2修正で、以前「実測済み2 maskのみ」と記したworker Get overlayを、実測された候補系7項目を含む計9項目へ拡張した。本文の過去記述は当時の状態を示す履歴であり、現在の実装範囲としては本追記を優先する。追加項目名・bit幅・試験範囲は`docs/evidence/REPORT.md`末尾を参照。
- m32 Docker readonly FOP、9項目同時bulk worker fixture、profile helper、隔離実LEの個別Save→Finish→再起動後Get、および9項目のbulk Get→Save→Finish→再起動後Getを確認した。欠損候補はprofile helper上で不在のまま扱い、LE既定値を合成しない。実GUI／Fcitx／Wayland、候補表示・選択の実効果は未確認。

## 2026-12-12 追記: シフトスペースキー全角入力のcodec-3 bitmask readback追加

- §5.11などの「codec 3のスコープは厳密に2 mask」「`シフトスペースキー全角入力` や他の ~20 codec-3 は対象外」という記述は**当時の状態を示す履歴**である。2026-11-28の9項目追記以降さらに項目が増えており、現在の実装範囲としては本追記を優先する。`入力・変換/シフトスペースキー全角入力`（width 5）をworker GET overlayとprofile whitelistへ追加し、実測済みの対象は**計19項目**になった。同時Getの出力上限 `BITMASK_KEY_LIMIT` は18から19へ拡張した。本文の他codec-3が引き続き対象外である点は変わらない。
- 本キーは「入力補助」ページの OptionMenu「Shift+スペース」に対応し、保存値は5桁binary（例 `00101`）。修正前はstoreが正しくてもLEが全bit ONの `11111` を返し、再開UIが「常に半角」を「スペースの逆」と誤表示していた。Save経路・store形式・他キーの処理は変更していない。
- `スペースキー／シフトスペースキー全角入力トグル` はcodec 2 enum（`しない`／`する`）であり、bitmask whitelistへは含めない。OptionMenuの選択は `スペースキー全角入力` を変更せず、スペース側を変えるのはページ内ラジオ3個だけである。
- 検証はDocker m32の単体・worker fixture（plain／ASan／UBSan／LSan）とprofile helperで行った。106-key一括Getで19対象が共存し `00101` を保持すること、欠損時のLE値維持、不正幅・非2進の拒否、重複キー・別section・通常role・書込み不能adapterの拒否が維持されることを確認した。REDはHEAD sourceに対する8失敗。詳細は`docs/evidence/REPORT.md`末尾を参照。
- 未解決: 修正後の実GUI往復は親が別途確認する。Shift+スペースの実際の変換結果は未確認。`コメント境界マーク` の Save `《》`／Get空は未修復のままである（本キー追加の対象runで残るSave/Get不一致はこの1件）。なお `推測変換候補の表示頻度` の `0`→`65535`（commit `65dd1cb` で修正済み）と `次候補表示までの変換回数` の `2`→`65535`（commit `8cf3947` で修正済み）は修正前の履歴であり、今回の未解決には含めない。ただしこの整理は対象runに限定したもので、connector全体の未解決事項を網羅しない。全体では `候補表示拡大倍率` の `100`→`200`、省入力データの初期値、表示名メタデータ等も別途未解決である。

## 2026-12-12 追記: 省入力データ表示名メタデータのGet保持（255バイト上限・fail-closed）

- §5.13 の「canonical wire Get は `ON|OFF,1,basename,` だけを返す」という記述は**当時の状態を示す履歴**である。2026-12-12の再検証では、保存済みの4番目フィールド（表示名）をGUI Getへ戻すことで、純正PropertyAuxの無変更OK・Save・store・再起動後Get・再開UIまで表示名が保持されることを隔離実GUIで確認した。本追記では、その方針変更を `[省入力データ]` の正規 `システムデータ１..３０` に限定して実装した。
- 背景の実測は `/tmp/opencode/defpage/evidence-page15-recheck-20261212-1/RESULT.md` と `patches/candidateA-test-worker.patch` に記録されている。現行workerのGetは保存値からflag・type・basenameだけを取り出し `ON,1,basename,` を返すため、GUIが次のSaveで4番目を空にし、storeの表示名5件が失われていた。テスト専用workerで保存済み表示名を返すと、5件ともGet・Save・store・再起動後Get・再開UIで保持され、損失は0件だった。空枠 `システムデータ６` は従来どおり空で、表示名を捏造していない。
- 実装は `dicset_profile_abbrev_value` が検証済みの4番目フィールドを `label`／`label_length` として公開し、GUI roleの `abbrev_get_reply` が `ON|OFF,1,basename,label` を返す最小拡張である。3フィールド値と末尾commaだけの空表示名は、従来のcanonical `ON|OFF,1,basename,`（末尾comma）へ正規化する。Save経路、storeの書換え、`ユーザーデータ`、他section、通常role／DICUT roleは変更しない。
- 表示名の上限は **255 UTF-8バイト** とした。純正PropertyAuxの既存静的解析で確認されている固定バッファ（追加・削除ダイアログのname `0x104`、`GetAbbrevDataTitle` の `0x181`）より小さく、factory 5件の表示名（約24〜51バイト）にも十分な余裕がある。上限超過は `detail=label_length` のfail-closedとし、部分的な表示名を返さない。これは既存の `AUX_WIRE_MAX_UNITS`（32768）やprofile全体1MiBの上限より十分に小さい、表示名専用の保守的上限である。
- 既存の検査は維持する。余分な5フィールド以上、表示名内のカンマ、制御文字、basename空、flag不正、type不正、UTF-8不正はfail-closedである。UTF-8不正はprofile parserがファイル全体を拒否し、workerは `reason=abbrev_profile` でGet全体を失敗させる。owner／UID／mode／symlink／role／token／個数／順序／重複／readonlyの既存保護も変更していない。
- 検証はDocker m32で、`test_dicset_profile` と `test_abbrev_readback_worker` のplainおよびASan／UBSanをPASSした。255バイト境界の受理と256バイトの拒否、3フィールド／末尾comma、並べ替え後のキー順、4フィールド表示名のGet保持、空枠・明示空・欠落の区別、非GUI roleの非overlay、相関不正、保存bytes不変を含む。詳細は `docs/evidence/REPORT.md` 末尾を参照。
- 未解決・制約: 修正後の実GUI往復（Get→表示→OK→Save→store→worker再起動→再開UI）は親が別途確認する。本追記の検証はXvfb上の純正GTK2 PropertyAuxと合成storeに限定され、実Wayland／KWin／XWaylandや実ユーザーデータでの確認ではない。`初期値に戻す` は製品GUIの仕様として一覧5行を戻さない（後述のREPORTを参照）。commitはしていない。

### 2026-12-13 追補: PropertyAux Save中間領域との組合せ上限

- 静的解析追補 `LABEL-255-BUFFER-JUDGEMENT.md` により、従来の根拠を訂正する。`0x104` はbasename側の作業領域でありlabel側の制限ではない。label受信・並べ替え経路は `0x181`（385バイト、NUL込み）、一覧表示用領域は412バイトで、255バイトlabel単体はこれらに収まる。
- ただし純正GUI Save時のcodec7結合領域は512バイトであり、`ON,1,`等の固定文字とNULを含めるとbasename＋非空labelは505 UTF-8バイト以下でなければならない。よってGet overlayで表示名を返す場合に限り和を安全に制限する。超過は `detail=combined_length` でGet全体をfail-closedとし、部分値を返さない。加算は上限からの減算比較でoverflowを避ける。label個別上限255バイトも維持する。3フィールド／空labelは既存のbasename互換性を保ち、今回の合計制限を新たに適用しない。
- 検証追加: profileとworkerの双方で合計505受理・506拒否、日本語UTF-8バイト境界、labelなしの長basename legacy値を固定する。既存storeで極端に長いbasename＋labelの組合せが存在するか、PropertyAux/LEの実往復・Save時挙動は未確認であり、安全性を実測済みとは扱わない。静的根拠・未確認項目は `docs/evidence/REPORT.md` 末尾に追記する。

## 2026-12-13 追補: 省入力 basename のLEパス上限とcreate/Save防御

- 追加の隔離実LE調査で、LEの固定260バイトパス領域へ28バイトのsystemdic prefixとbasenameを無検査連結する経路が確認された。実測境界はbasename 231バイトで正常、232バイトでCREATE時worker異常終了である。表示名はこのパスに含まれない。根拠は `/tmp/opencode/defpage/findings-abbrev-path-overflow-20261213-1/FINDINGS.md`、設計は `/tmp/opencode/defpage/design-abbrev-basename-guard-20261213-1/DESIGN.md`。
- basename上限を**一律200 UTF-8バイト**とし、Get overlay、native GUI Saveの `0x04200004`／正規slot、既存store検査で同じ制限を適用する。label 255とcombined505検査は維持するが、combined505相当値もbasename上限で拒否される。3フィールド・空labelでも上限を迂回できない。
- create前にはnative private storeまたはlegacy storeを、owner/mode/nofollow/race検査相当の読み取り専用経路で調べる。parse成功時のslot判定とsection限定raw scanのいずれかで危険値が**肯定検出された場合だけ**E_STATEでcreateを止める。不存在、parse失敗、owner/mode不明などは拒否理由にせず固定警告のうえ従来どおり許可し、storeを変更しない。pre-createの読取にfresh-store tmpfs attestationを要求しない。各create種別、普通のcreate、rebuild、quarantine復旧にも検査する。
- native GUI Saveでは `native_save_payload_allowed()` の検査後、`host_aux_get()` より前に省入力section／正規slotのbasenameを判定し、超過時はE_REQUESTを返す。fresh kana Saveは既存policyで省入力sectionを許可しないため対象外。固定診断は上限・actionのみで値本文は記録しない。
- 実装後の合成fixture検証と制約は `docs/evidence/REPORT.md` の2026-12-13追記に記録する。200/201、空labelの250、combined505、実用名、raw scan、create preflight、Save未転送を確認する。実ユーザーストア・実GUI Save payload・カスタムsystemdic prefix・未知/危険storeでの実LE挙動は未確認であり、connectorはstoreを自動修復しない。直前の「空label長basenameは互換維持」という扱いは本上限により supersede される。

### 2026-12-13 R1追補: 実測境界に合わせたbasename上限

- R1設計を採用し、上限を200から**231 UTF-8バイト**へ更新する。根拠は既定systemdic prefixが28バイト、LEの辞書パス領域が260バイトで、NUL込み `28 + basename + 1 <= 260`。実測では231が正常、232がCREATE時に異常終了した。カスタムprefixが28バイトより長い環境では安全上限が下がるため、本設定値だけで保証できない。
- Get、native GUI Save、parse/raw scanによるcreate前検査はすべて同じ231上限を使用する。231受理・232拒否、231 basename＋255 label（486 bytes、combined505内）受理、空labelの250拒否、combined505形の超過拒否、実用名を境界テストで固定する。Saveの505バイト結合上限とlabel255上限は維持する。
- 200上限を採用した直前の記述は方針履歴であり、本追補で置き換える。自動修復・自動clampは引き続き行わない。危険storeでの入力不可を避けるUX案内／復旧支援は次段階であり未実装。実ユーザーデータ・実GUI再往復・カスタムsystemdic prefixは未確認。

### 危険basename検出後のUX・復旧状況

- **現状**: 既定systemdic prefix 28バイトを前提にbasename 231バイトを上限とし、232バイト以上の危険値を肯定検出した場合はcreate前に拒否する。prefixが28バイトより長いカスタム環境では安全境界が下がる。自動修復・切詰め・削除は未実装で、storeは変更しない。
- **確認範囲**: read-onlyの合成storeシミュレーションは成功し、危険値の拒否とstore非変更を確認した。これはシミュレーション上の判定・制御確認であり、実LEが危険storeから復帰することや、実GUIで修復操作が完了することを示さない。実LE／GUI復帰は未完了。
- **未実装案とリスク**: R1（読取専用の拒否理由・手動復旧案内）はデータ変更リスクが低い一方、手作業の誤編集と復旧まで入力できない時間が残る。R2（明示同意・バックアップ付き修復支援）は対象誤認、同時更新、原子性・書込み失敗時の復元が課題。R5（自動切詰め／削除）は辞典名や表示名を黙って変更し、データを損なうおそれがあるため不採用。いずれも実装していない。R2/R5の検討には安全な更新・復元設計と隔離環境での実LE／GUI往復確認が必要。
- read-onlyシミュレーションの成功を実LE／GUIの復帰成功と混同しない。実ユーザーストア、実GUI復帰、カスタムprefix環境は未確認。詳細は `docs/evidence/REPORT.md` の2026-12-13追記を参照。

### 2026-12-13 復旧CLI v1（未GUI受入）

- `tools/abbrev_repair.py` と `tests/unit/test_abbrev_repair.py` を追加。既定はdry-run、書込みは明示的な `--repair` のみ。native private storeに限定し、root実行、危険slot 6〜30、欠損行、parse不正、factory辞典不在、prefix長超過を拒否する。
- slot 1〜5の危険basenameのみをfactory basename/labelへ置換し、ON/OFF、行順、対象外の行とsectionを保持する。削除・空化・自動切詰めは行わない。backup、lock、一時ファイル、fsync、atomic rename、更新後検査を含む。
- テスト修正後、指定Docker試験14件がPASS。C oracle/Python parser parity、危険slot復旧、dry-run非変更、busy lock、欠損行・slot6・不正行拒否、明示restore（restoreも修復と同じ排他lock必須）を確認。実LE/GUI受入は未完了であり、実storeへの適用はまだ案内しない。

#### 追記: 実LE／純正GUI受入と復旧範囲

- 実LE／純正GUI受入を完了した。`danger3` seedにdry-run後repairを行い、slot 1〜3をfactory名へ`keep-flag`置換した。create→AUX_GET 5行→GUI 5行表示→無変更OK→Save→worker再起動→再表示まで一致し、exit 245は再現しなかった。CLI実行前にworkerを停止し、lock保持者がいないことが前提である。
- 詳細・試験条件・制約は `docs/evidence/REPORT.md` の「2026-12-13 復旧CLIの実LE／純正GUI受入結果」を参照。実ユーザーstoreと実Waylandは引き続き未確認であり、利用者向け適用案内は次段階とする。
- **prefixの要因の具体化**: 28バイトprefixは既定設定のsystemdicパスに由来する。可変要因はLE起動時に解決されるシステム辞書ディレクトリ設定（`atokx3server.cf` の `SystemdicDir`、または `ATOKCONFDIR` 経由で参照される別のcf）である。インストールルートを変更しただけでは28バイトprefixは変わらない。`SystemdicDir`が長い環境ではbasename 231バイトの余裕がなくなり、境界はより短くなる。
- **訂正追記（追加・削除モーダル）**: 過去に記録した「Tab focus＋Spaceで純正GUI child SIGSEGV(-11)」は、テスト用GTK observerがicon列NULLの行で`G_OBJECT_TYPE(NULL)`を参照するNULLオブジェクト処理に起因すると特定された。observerを無効化するかNULL guardを設けた条件では、「省入力データの追加・削除」モーダルは正常に開き、左treeにfactory 5行、右treeに追加候補が表示された（証跡 `/tmp/opencode/observer-crash-comparison-20261213-01`、`gtk-widgets.modal.json`）。追加→OK→Save→再表示の完全な往復受入は未実施。既存system行の削除がUIで無効であるとのHANDOFF記述は変更しない。

### 2026-12-13 追補: 復旧CLI v1レビュー指摘①〜④

- `tools/abbrev_repair.py` に4件の修正を追加した。①`--dry-run`と`--restore`の併用を、store操作・lock作成前に引数エラーで拒否。②置換は正規キー完全一致とし、LFのみを行区切りとして、空白付きキー・先頭ゼロ・Unicode改行（NEL/LS/PS）・CRLFなどの対象外バイトを保持する。書込み前に対象外行のバイト不変を検証する。③指定systemdic prefix長から実効上限を算出し、全スロットの修復後basenameが上限を超える行が残る場合は、dry-run／repairとも`not_needed`・complete計画・書込み前に`path_too_long`で拒否する。231の固定上限は維持し、LEの実設定は自動取得しない。④`--slot`指定外に危険行が残る場合は`incomplete`で拒否し、指定なしは全危険slot、修復可能な全危険slotの指定時は成功する。
- Docker隔離（`atok-x3-test:2604`、UID 1000、network none、repo読取専用）で `tests/unit/test_abbrev_repair.py` の全19件がPASS。詳細は `docs/evidence/REPORT.md` 末尾を参照。
- 今回の修正後の実LE／GUI受入は未再実施。既存の「実LE／純正GUI受入」は修正前commit `967cd3a` の結果であり、①〜④適用後の安全性・UXを実機で確認したものではない。実LEの`SystemdicDir`と明示prefixの一致確認、カスタムprefix、実ユーザーstoreは未確認。変更は未commit。
