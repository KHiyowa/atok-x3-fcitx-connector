# 電子辞典・詳細表示の手動診断レポート

## native Waylandの配置・非表示Endを調べる

候補窓がない状態のEndについて、カーソル矩形の取得可否と座標系、固定配置へ戻る理由、静止中の詳細窓の寿命を調べる専用手順です。対象はnative WaylandのKate／Konsoleです。XWaylandの横配置は対象外で、配置機能そのものの修正ではありません。

利用者が同一版のaddon／worker／viewerを導入し、通常のログアウト／ログインで更新した後に採取します。新しい収集スクリプトだけでは、古い実行バイナリに診断を追加できません。診断は既存の `ATOK_FCITX_TRACE_DETAIL` が有効なときだけ出ます。既定ONの診断bundleは `ATOK_BUILD_TRACE_DETAIL=1` で作成できます。収集スクリプトは環境変数・自動起動・KWin／Fcitx設定を変更せず、サービスも再起動しません。

```sh
python3 tools/probe/collect_electronic_detail.py --placement --commit
```

1. 試験用profileで同音語用例の表示「する」・遅延表示「しない」を使う。変更前の値を記録し、試験後に戻す。実ホームの辞書・設定へエージェントが接続することはありません。
2. Kate、続けてKonsoleで別々に試す。「つ」をSpace1回で「津」にし、候補窓がないままEndを押す。5秒以上静止して消えないか、カーソル付近か固定位置かを観察する。Endのタブ巡回とEnter確定後の終了も確認する。
3. 変換をやり直し、Escape取消しと入力先からのfocus移動で詳細が閉じることを別々に確認する。古い本文が再表示されないことも確認する。
4. 候補窓を一度表示してから隠した場合と、一度も表示しなかった場合を比べる。入力位置を変える／アプリ窓を移動する前後でもやり直し、以前の位置に取り残されるか観察する。GUI操作はすべて利用者が行う。
5. 採取後は元のATOK設定へ戻すか試験用profileを破棄する。目視結果は、Kate／Konsoleのどちらかと各操作の成否を別途共有する。配置profileは診断採取のみで、自由記述や従来の電子辞典用観察promptは求めません。既存入力メソッドやWayland環境の切替は不要です。

過去ログだけを採取する場合は `--placement --since '2026-10-24 12:00:00'` のように指定できます。`--commit` の保存・commit対象は従来どおり今回生成した2ファイルだけです。

診断の読み方:

- `component=cursor`: 固定分類したFcitx frontend、`relative_rect`、`coordinate_space`、scale、数値のカーソル矩形、focus／snapshot／表示状態を採取する。`relative` の原点は未特定であり、`unspecified` は画面絶対座標を意味しない。`rect_valid=1` も数値矩形としての有効性だけで、正しい画面上のカーソル位置を保証しない。
- `component=viewer event=placement`: 候補窓のlease、固定位置へのfallback理由、画面の作業領域と余白を記録する。`reason=no-lease` は表示中候補窓の座標を使えていないことを表す。
- `component=anchor event=state`: 非表示End用の透明基準窓の状態。固定分類frontend／UI、`eligible`、同じFocusGroupの `connections`、`mapped`、`panel_empty`、単調時計だけを保存する。`mapped=1` とviewerの `status=adjacent` は別の段階であり、両方を確認する。`ui=other`、接続0件や複数、panel非空等では安全のためanchorを作らない。実機の設定を推測で切り替えず、該当metadataとアプリ別目視結果を共有する。
- `component=engine event=retain reason=hidden_heartbeat`: 同一の非表示変換について、定期STATEで閉じずに詳細を保持したことを表す。実機で5秒静止した目視結果とは分けて判断する。
- `time_us` は単調増加時計の数値で、UTCや個人情報ではない。記録された行同士の時間差を調べるための情報です。

cursor行・placement行・期待する保持イベントがない場合、診断が無効／古いbundle／未対応backend等を切り分ける必要があります。行がないことやスクリプト正常終了を、取得成功・配置成功・消失修正の実GUI成功と扱わないでください。入力本文、候補、辞書名、アプリのタイトル、path、環境変数の値やraw journalは保存しません。

## 新しい手動試験を実施

リポジトリのルートで、次の1コマンドを実行します。

```sh
python3 tools/probe/collect_electronic_detail.py --commit
```

スクリプトはGUIを自動操作しません。案内に従って利用者が操作し、開始・終了時にEnterを押します。
対象アプリがWayland nativeかXWaylandかを記録しておいてください（入力を行わず、ファイルにも保存しません）。

1. 変換中の未確定入力を確定または取消し、詳細窓があれば閉じます。
2. 「つ」→「津」を選び、Endを押さず2秒以上待ちます。詳細窓と、利用可能なら2件の電子辞典タブを確認します。Escapeで取消します。
3. 「たいしょう」→「対象」を選び、Endを押さず2秒以上待ちます。用例タブ、利用可能な電子辞典タブを確認し、Endでタブ切替を観察します。Escapeで取消します。
4. スクリプトの固定選択promptで目視結果をyes/no/未記録として記録するか選びます。自由記述は求めません。

既定出力先は `docs/evidence/electronic-detail-runs/` の一意なprivate directoryです。
`--commit` は今回作成した `REPORT.md` と `diagnostics.log` だけをcommitします。pushはしません。
既存のindexにstage済みの変更はcommit対象に含めず、stage状態のまま残します。
開始前にgit identityを検査し、未設定なら採取前に停止します。採取後のcommit失敗時は生成済みレポートを保持します。pushは行いません。

## 既存ログを採取

手動再現をもう一度行わず、すでにjournalにあるログを採取する場合は次のようにします。

```sh
python3 tools/probe/collect_electronic_detail.py --since '2026-10-21 18:00:00' --commit
```

`--until '2026-10-21 18:10:00'` のように終了時刻を足すこともできます。

`--since` は必須で、`--until` は省略できます。この経路ではjournal範囲の採取だけを行い、GUI操作や観察promptは行いません。
成功・0件・journalctl失敗を自動PASSとは扱いません。

作成したcommitを別の開発checkoutへ取り込む場合は、使用するremoteとbranchを各自確認した後、開発checkout側で
通常の `git fetch <確認済みremote>` と `git merge --ff-only <確認済みremote>/<確認済みbranch>` を行います。
この手順はremote/branchを推測せず、スクリプト自身はfetch・merge・pushを行いません。

## プライバシーと検証境界

収集対象は既知のengine／cursor／viewer／lifecycle／adapter／worker診断行だけです。既知keyの値も数値範囲・真偽値・列挙値で検証し、
未知keyや不正値の行は破棄します。辞書名、path、本文、候補title、入力文字、一般のLEエラー行、
ユーザー設定、raw journalは保存しません。journalctl出力はメモリ上でallowlist projectionした後に破棄します。

REPORTのRepository HEADはこのcheckoutのソースrevisionであり、実行中に導入済みのbinary revisionを示すものではありません。
REPORTには明示的に「自動GUI検証ではない」と記録します。人が観察した結果も自動判定ではなく、
Wayland/XWaylandそれぞれの受入を代替しません。診断行が0件、期待イベントが欠落、journalctlが失敗した場合は
未取得として扱い、製品の成功とは判断しません。

診断bundleが古い場合、電子辞典の新しいdiagnostic eventがjournalに出ないことがあります。
`--since` は既存ログの採取に利用できますが、新fieldの検証には現行診断bundleへの更新が必要です。
bundleの更新・導入・ログアウト/ログイン等は利用者が既存の確認手順に従って行い、このスクリプトは実行しません。

## 設定readback診断 (component=settings)

### 設定・辞書画面が開かない場合

`gui_open` はaddonが起動を指示する直前の記録であり、製品GUIの起動・描画成功を意味しません。
また、現在のDicUT起動gateには設定側と同じ構造化traceがないため、設定側の記録を辞書側の成功へ読み替えないでください。

collectorは既存journal内のlauncher拒否、製品名付きGTKのdisplay接続エラー、bridgeの固定初期APIを
`component=gui_launch` に分類して保存します。元のerror文、path、ユーザー名、認証情報や環境変数の値は保存しません。
一般launcher拒否の `tool=unknown` は設定／辞書のどちらから出たか不明という意味です。
`bridge_api` のstatus=0も、そのAPIの返却値でありGUI描画成功の証拠ではありません。

ロックの拒否は `lock_active`（launcherが別GUI稼働中と報告）、`lock_open`（lockのopen失敗）、
`lock_permissions`（owner／mode／file種別不正）、`lock_hardlink`（hardlink拒否）に分類します。
`lock_active` は実際の生存holderを独立確認した意味ではありません。未知の拒否と旧レポートの `lock` も保持します。
原因確定前にlock fileを削除したり、権限を変更して回避したりしないでください。

設定と辞書の起動をそれぞれ一度試した後、リポジトリ直下で実行します。

```sh
python3 tools/probe/collect_electronic_detail.py --since '10 minutes ago' --commit
```

この追加分類だけならcollectorの更新で使え、稼働addon／workerの再ビルド・ストア再初期化・設定変更は不要です。
実機GUI操作は利用者が行います。collectorはGUIを起動せず、生成した2filesだけをcommitし、pushはしません。
launcherのstderrがuser journalに届いていなければ分類は0件になり得ます。0件は成功を意味せず、子の終了状態や
X接続の成否が依然不明な場合は、必要な次の採取を別途判断します。生journal全体をgitへ保存しないでください。

`ATOK_FCITX_TRACE_DETAIL=1`（または既定ON bundle）では、設定readback・GUI起動判定の固定metadataが
`ATOK detail component=settings` として出力されます。収集対象は `component=settings` の allowlist に
限定され、設定値、入力、本文、path、生のerror文字列、mode名・数値は収集しません。`detail_ready`
は取得状態（ready）のみを表し、実際の表示modeは出力しません。

主なevent/reason:
- `save_callback`: `ok` / `save_failed`
- `refresh`: `none`
- `probe_queued`: `ok` / `enqueue_failed`
- `probe_done`: `ok` / `not_idle` / `focus_lost` / `worker_failed`
- `query_queued`: `ok` / `enqueue_failed`
- `query_done`: `ok` / `invalid_reply` / `not_idle` / `worker_failed`
- `gui_open`: `ok`
- `gui_blocked`: `input_busy` / `worker_failed` / `reset_pending` / `composition_active` / `not_ready` / `unavailable`
- `client_failure`: `worker_failed`

真偽値フラグは `active`, `focus`, `busy`, `created`, `failed`, `reset_pending`,
`composition_active`, `mode_pending`, `settings_pending`, `settings_attempted`,
`detail_ready`, `helper_available` です。`deferred_keys` はbounded queue長です。
`helper_available` はviewer helperの利用可否であり、`detail_ready` はreadback取得状態です。
GUI起動成功はプロセスspawn要求までを意味し、実GUI表示成功を意味しません。

Repository HEAD はこのcheckoutのソースrevisionです。実行中のbinary revisionとは異なる場合があります。

### AUX取得失敗の診断（component=aux_failure）

workerがAUX取得に失敗して `E_ENGINE` を返すとき、`ATOK detail component=aux_failure event=failed reason=<fixed>` を標準エラーへ1行出します。`ATOK_IPC_DIAG` は不要です。**診断を追加したworkerの再ビルド・導入が必要**ですが、ストアの初期化・再作成は不要です。journalに届いた行は、既存の `--since ... --commit` で収集できます。

`reason` は失敗箇所の固定分類です。パス・保存値・セクション名・キー・token・errno・要求内容は含みません。

- `allocation`: メモリー割り当て失敗
- `readonly_begin` / `readonly_end`: 書き込み防止検査の開始／終了失敗。終了失敗は他の分類より優先します。
- `host_get`: LEのAUX取得処理の失敗
- `reply_shape` / `reply_text`: LE応答の構造／文字列の検査失敗
- `dicset_reply` / `bitmask_reply` / `edict_reply` / `abbrev_reply`: 各読み戻し補正での失敗。応答照合や保存データの検査を含みます。
- `abbrev_profile`: 省入力データ取得時の設定ファイル読取失敗・安全性検査拒否。他のセクションでは `dicset_reply` です。
- `abbrev_value`: 省入力データの保存値の形式不正、または返却値の生成失敗
- `encode`: 応答のwire形式への変換失敗

`reason=abbrev_value` の行だけは、失敗段階を示す任意の `detail=<fixed>` を同じ1行に追加できます。他のreasonには付きません。

- `detail=fieldcount`: 保存値のfield数が3・4いずれでもない（2以下、5以上）
- `detail=flag`: 先頭のON／OFFが不正
- `detail=type`: 2番目の固定値が1でない
- `detail=basename_empty`: 辞典名fieldが空
- `detail=control`: 辞典名または表示名に制御文字が含まれる
- `detail=label_length`: 省入力データの表示名が255 UTF-8バイトを超える
- `detail=combined_length`: 非空の省入力データ表示名と辞典名の合計が505 UTF-8バイトを超える
- `detail=basename_length`: 省入力データの辞典名が231 UTF-8バイトを超える
- `detail=materialize`: 保存値の検査は通ったが、返却値の生成に失敗（`reason=allocation` の場合はメモリー割り当て失敗を優先し、`detail` は付きません）
- `detail=internal`: 想定外の分類値など、上記に該当しない拒否

`detail=fieldcount` のときだけ、field数 `fields=1|2|3|5` を同じ行へ追加できます。`5` は5以上（上限飽和）を表します。値そのもの・文字数・slotは記録しません。3fieldか余分なcommaかを実機で一度に区別するための固定整数です。3/4field読取互換の修正後は3fieldは受理されるため、`fields=3` を出すのは旧workerだけですがcollectorは従来どおり受理します。

collectorは `detail` を上記の固定値だけに限定し、`reason=abbrev_value` 以外の行に付いた `detail`、未知の値、重複した `detail` を拒否します。`fields` は任意ですが、付く場合は `reason=abbrev_value` かつ `detail=fieldcount` かつ `1|2|3|5` のときだけ受理し、それ以外の組合せや重複、`fields` 単独は拒否します。従来の `detail` も `fields` もない行はそのまま受理します。値・パス・キー・slot・token・errno・任意テキストは記録されません。

これは**原因判別の診断追加であり、根因修正ではありません**。分類で失敗範囲を絞れますが、LE内部の詳細までは判定しません。成功・不正要求・認可拒否（`E_REQUEST`／`E_STATE`）では出ません。診断0件は成功を意味せず、旧workerの稼働やjournalへの未配送も考慮してください。`detail` を出すworkerへ更新するには**再ビルド・導入が必要**で、ストアの初期化・再作成は不要です。

### 保存後の不具合を再採取する場合

新しい診断に対応したbundleを利用者が導入した後、収集を開始し、未確定入力のない状態で
ATOK設定を自動→手動→無効→手動の順に保存してください。各保存後に設定画面を開き直せるか、
手動では2秒待っても自動表示されずEndで開くか、無効では開かないかを確認します。
異常が出たらそれ以上の設定変更はせず収集を終了し、生成レポートと、失敗した操作・
native Wayland／XWaylandのどちらかを共有してください。設定値そのものは診断ログには記録されません。
実ホームの辞書・設定を使った試験はエージェントから実行せず、利用者が試験用プロファイルで行います。
