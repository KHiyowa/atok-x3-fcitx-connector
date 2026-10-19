# VM: DicUTを閉じた後に設定GUI・日本語入力が使えなくなる（2026-10-19）

## 対象と実施範囲

- 利用者報告: 辞書ユーティリティを開いて閉じ、設定を開こうとすると開かず、日本語入力もできない。
  クラッシュには見えない。
- 閉じ方について利用者から「タイトルバーの×だったと思う」と追加回答あり。
  記憶に基づく情報であり、操作ログで確定したものではない。
- HEAD `d51be5ef9a897940e193b3f5955b5e73ec8cb4e6`、branch `investigation/installer-staging`。
- worker/addonの配置hashはbuild成果物と一致。旧binaryの取り残しではない。
- 今回はログ・process・socket・lock・sourceを調査。再起動、残留socket削除、インストール、
  ソース修正、実home storeへの試験接続は実施していない。
- 新しいcoreはない。SIGSEGVや旧10秒idle終了の再発と断定する根拠はない。

## 実測した時系列（JST）

| 時刻 | 観測 |
| --- | --- |
| 09:16:04 | Fcitx5 PID1941がinstalled GUI endpointを用意しaddon load |
| 09:16:19 | DicUTAux PID2480 Started |
| 09:16:21 | AuxServiceの辞書コマンド中継が続く（worker session2） |
| 09:16:30 | 最後に見える中継: command `0xff200002`, gui_request19, worker_request57 |
| 09:16:34 | launcher PID2572: `another ATOK settings GUI is already active` |
| 09:16:47 | launcher PID2575: 同じ拒否 |
| 09:17:14 | launcher PID2597: 同じ拒否 |
| 09:17:36 / 40 | PID1941: `ATOK context handoff deferred until previous frontend is safely idle` |
| 09:17:41 | KDE Shutdown service起動（ログアウト手順） |
| 09:17:42 | PID1941: Signal15、続いてworker disconnectedとaddon unload |
| 09:17:50 | 新Fcitx5 PID2924がaddon load |
| 09:17:54以降 | `worker socket path already exists; refusing to remove or reuse it` を繰り返す |

`worker disconnected` は今回も出ているが、**ログアウト時SIGTERM後**の記録。
最初のGUI／入力不能の原因を「workerが先に落ちた」とする証拠にはならない。
09:16:51に最初のKateの終了時リソース記録、09:17:00に別Kate起動もある。
元の入力contextから新contextへの切替と引き継ぎ保留が関係する可能性がある。

## A. 設定GUIが開かない直接の理由: 共通GUI lock

`tools/package/installed_gui.py:466–497,543–569`:

- settingsもdicutも同じ `installed-gui.lock` を排他的flockする。
- launcherは子（propertyaux-launcherがexecした純正GUI）の終了をpollで待ち、その間lockを保持。
- 終了条件は子process終了、owner Fcitx終了、launcherへのSIGINT/SIGTERM。
  ウインドウの非表示／消滅だけではlockを解放しない。
- 今回の3回の拒否ログは、lockがその時点で**実際に他processから取得済み**だったことを示す。
  空のlockファイルが単に存在しただけではこの拒否にはならない。
- 表示上「辞書を閉じた」後も、先行launcherまたはそのGUIが残っていた可能性が高い。
  ただし拒否時点のprocess/fd snapshotがないため、保持者PIDと待ち箇所は特定できない。
- 両toolで共通のエラー文が「settings GUI」となっており、辞書の残存でも設定起動中と表示される。

既存の隔離受入 `tools/probe/run_installed_dicut.py:_close_and_confirm` は
`xdotool windowclose` → 実launcherの終了status取得を確認する。
実KWinの「×」、純正終了ボタン、Esc等と同じ終了経路とは未証明。
**この受入にはDicUT終了後にPropertyAuxを連続起動する確認も必要。**

## B. 入力が戻らない経路: context handoff保留

`src/fcitx5/engine.cpp:431–459` は追跡contextと新contextが違う場合に安全条件を確認する。
今回09:17:36/40に実際に保留ログへ到達。

候補条件: `!handoffReady_`, `!created_`, `client_.busy()`, `resetChecking_`,
`compositionActive_`, deferredKeys, `modeQueryPending_`, `auxService_->savePending()`。
このログには各フラグ値がないため、**どれが戻らなかったか未特定**。
GUI lockの保持とhandoff保留は別の仕組みであり、同じ原因と断定しない。

`ATOK_FCITX_TRACE_LIFECYCLE=1` は詳細フラグを記録するが当該再現には出力がない。
`ATOK_IPC_DIAG=1` のworker終了診断も当該ログにはない。

## C. 現在の再ログイン後の入力不能: stale worker.sock（確定）

09:20以降のsnapshot:

- Fcitx5 PID2924は生存。atok-worker / DicUTAux / PropertyAux / installed launcherは不在。
- `worker.sock` は09:16:04生成のものが残存（本人所有・mode0700のUnix socket）。
- `ss -xlpn` にworker.sockのlistenerはなく、aux.sockだけPID2924がlisten。
- `lslocks` にinstalled-gui.lock／native store lockの保持者はない。
- 新coreなし（`coredumpctl list --since '2026-10-19 09:15:00'`）。

`src/fcitx5/native_worker.cpp:159–171` は既存socket pathを無条件に拒否するため、
再ログイン後のworker起動拒否は説明できる。安全検査自体は妥当で、勝手なunlinkで回避していない。

`NativeWorker::stop` は待機後にSIGTERM/SIGKILLで停止できるが、worker.socketのunlinkは行わない。
workerの正常loop終了ではunlinkする一方、signal終了なら残り得る。
今回の終了statusは記録不足で未確定。所有inodeと生存processを照合したcleanup、または世代ごとに
衝突しないsocket設計を開発側で検討すべき（安全検査を外すだけでは不可）。

## 次回の最短切り分け

実GUI操作は利用者が手動で行い、再現直後はログアウト／Fcitx再起動せず採取する。

1. 閉じ方を記録: タイトルバー×／純正終了ボタン／Esc等。
2. 「閉じた」直後のlauncher・DicUTAuxのPID、状態、wchan、fd、lock保持者、XWayland window情報。
   窓だけ消えprocessが残るのか、IPC応答待ちなのかを区別。
3. lifecycle／IPC診断を有効にした別試行で、最後の要求・reply・contextフラグを取得。
4. DicUT→PropertyAux→通常入力の順序を同じ元アプリと別アプリの両方で確認。
5. その後、Fcitxの明示的停止・再起動でworker終了statusとsocket cleanupを検証。

今のlock保持者は既に消えているため、当時のwait stackは復元できない。
再現時に残存GUIを勝手にkillすると待ち状態を失うので、まずsnapshotを優先する。
復旧のためVMを再起動すると通常 `/run/user/1000` の残留socketは消えるが、
初回不具合の解消・根本修正にはならない（本調査では操作していない）。

## 証跡

VM一時領域（repo非収録）:
`/tmp/opencode/dicut-close-20261019-a7vp_ubv/`
に `timeline.txt`, `sockets.txt`, `locks.txt`, `new-cores.txt` を新規保存。
repoにはこの要約とREPORT追記のみ。core・製品資産・実ユーザーデータは収録しない。
