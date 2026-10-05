# Inline preedit lifecycle調査・隔離実験

調査日: 2026-10-05。Fcitx 5.1.19、ホストQt frontend package 5.1.13-1。
reset停止方針は変更しない。実GUI操作・ホスト設定変更・実ユーザーデータ接続は行わない。

## 根拠と結論

- Fcitx `Instance`のFocusOut/ReservedFirstは、ClientUnfocusCommitが無い場合に
  client preeditの`toStringForCommit()`をcommitする。これはengine.deactivateより先。
- `Text::toStringForCommit()`はDontCommit区間を除外する。現在のaddonは全文の各runに
  DontCommitを設定するので、このサーバー側自動確定の対象文字列は空。
- Qtプラグイン5.1.13もformatted preeditからDontCommitを除外してcommit用文字列を保持する。
  ClientUnfocusCommitを宣言し、commitPreeditはcommit用文字列が空なら文字列を確定せず表示を消す。
- Qt `reset()`と`commit()`はどちらもcommitPreedit後にproxy.resetを呼ぶ。
  setFocusObjectは旧objectのcommitPreedit後にfocusOutする。Qt/Kateがいつcommit/resetを呼ぶかは
  実イベントの採取が必要で、コードだけから前回の操作順は確定しない。
- Fcitx InputContext::reset(ResetReason)も引数を捨てreset()を呼ぶ。
  resetはfocus有りの場合だけeventを発行する。engineへの通知にもfocus条件がある。
- **従ってresetをfocus喪失と同一視して無視することも、必ず取消しにすることも現段階では不可。**
- 現addonの返信判定はsession/active/hasFocusのみ。focus離脱後すぐ同じcontextへ復帰した場合、
  旧KEYの遅延COMMITを新しいfocus期間へ配信できる懸念がある。世代管理を実装前に試験する必要あり。

参照（上流タグ。Ubuntu packageのpatch差分と実Qt GUIの完全再現は未検証）:

- https://github.com/fcitx/fcitx5/blob/5.1.19/src/lib/fcitx/instance.cpp
- https://github.com/fcitx/fcitx5/blob/5.1.19/src/lib/fcitx/inputcontext.cpp
- https://github.com/fcitx/fcitx5/blob/5.1.19/src/lib/fcitx/text.cpp
- https://github.com/fcitx/fcitx5/blob/5.1.19/src/frontend/dbusfrontend/dbusfrontend.cpp
- https://github.com/fcitx/fcitx5-qt/blob/5.1.13/qt5/platforminputcontext/qfcitxplatforminputcontext.cpp

## イベント対応表

| 事象 | 確認した挙動 | 現addon | 次の実装判断／未確認 |
|---|---|---|---|
| 入力・文節更新 | LE全文/caret/属性をsnapshotで復元 | inline opt-in、全run DontCommit | Qt表示は利用者成功報告。他frontendは別確認 |
| LE COMMIT | 表示preeditからの合成ではない | focus有り・active時だけ配信 | focus世代をまたぐ遅延返信の禁止が必要 |
| Esc | 試験styleのLEで変換取消し | KEYでLEへ送りsnapshotを表示 | 内部resetの代替キーとして使うにはFORWARD/副作用検証が必要 |
| 純粋FocusOut | core自動commitはDontCommitで抑止。deactivate通知 | 表示を消しFOCUS=0、LE変換は保持 | 同context復帰方針とclient側消去の一致を確認 |
| FocusIn | activate通知 | FOCUS=1、LE snapshot再取得 | 旧focus期間のcommit/forward混入防止 |
| Qt commit/reset | client preedit整理後に同じDBus Reset要求 | connection abort、worker終了、trial連鎖停止 | reset理由を識別できない。ログで呼出し順を採取し、意味を決める |
| unfocus後Reset | coreはeventを発行しない | 通常reset callbackなし | reset-before-focusOutとの差を試験 |
| IME切替 | SwitchInputMethodで旧engine.deactivate後新activate | focus離脱同様の表示消去・FOCUS=0 | 保持と取消しのUX方針を別途決定。今回GUI未試験 |
| context破棄 | Destroyed event、UI更新対象expire | DESTROY、弱参照解除、遅延返信破棄 | inlineでの破棄／frontend動作は追加検証 |
| ResetSC | 既存実LE試験ではno-op | IPC RESET無し | ResetSC成功を取消しと扱わない |

## 実施した隔離実験

製品無しのDocker headless（Fcitx通常／ASan/UBSan双方）:

1. plain client preeditでfocusOutするとcoreが文字列を自動commitする対照試験。
2. DontCommit全文ではfocusOutによるcore commitが増えない。
3. ClientUnfocusCommitではcoreはplain文字列もcommitせず、clientへ責任を委ねる。
4. reset→focusOutでは順番通りevent、focusOut後resetは通知無し。
5. 既存panel／inline両モード、caret／属性、deactivate時消去、LE commit/forward順序の回帰PASS。

既存network無効・製品mount read-only・fresh store Docker CLI回帰もPASS。
Esc取消し後再入力、focus往復でLE変換保持、ResetSC no-op、2session分離の既存試験を再実行した。
これは新しいreset代替処理の実証ではなく、現在のLE状態遷移を再確認したもの。
ログ: `docs/evidence/inline-lifecycle-2026-10-05/`。

## 次に利用者へお願いするKate操作

新しいtrialでinline表示とlifecycleログを有効化する:

```sh
ATOK_FCITX_INLINE_PREEDIT=1 ATOK_FCITX_TRACE_LIFECYCLE=1 \
ATOK_EXTERNAL_DIR="$HOME/ATOK for Linux X3/investigation" sh tools/gui/start-trial.sh
```

アプリは既存手順どおり新規Qt6 Kate processで起動する。Qt Fcitxプラグイン経路例:

```sh
env QT_QPA_PLATFORM=wayland QT_IM_MODULE=fcitx kate --new
```

各ケースは別fresh trialとし、入力先は保存不要の試験文書:

1. `kanji`入力中に別windowへfocus移動。勝手に文書へ確定したか／表示が消えたかを記録。
2. Space×2で候補表示中に同じfocus移動。
3. Enterで確定を終えてからfocus移動。

resetが来れば従来どおり停止する想定。停止時は再利用せず、残るtrialのfcitx.log/controller.logを共有する。
継続する場合のみ元の同じ入力欄に戻り、未確定文字が復帰するかを見る。別入力欄を新たに試さない。
操作時刻、起動コマンド、文書の確定結果、停止／復帰の別を記録。終了は既存Ctrl+C手順。
ログには入力本文を出さず、callback名・event数値・frontend・focus・active・busy・session・preedit byte数を記録。
戻すには新trialでTRACEとINLINEを指定せず起動する。環境変数はその起動processだけに適用される。

## Kate操作の結果（利用者確認）

入力中／候補表示中はfocus離脱で文字表示が消えてtrial全体が停止。確定後も停止するが確定文字は残る。
直近4trialのtraceではDBus frontend、ClientUnfocusCommit=1で、focus=1のresetがFocusOut/deactivateに先行。
空preeditでもresetが発生し、全trialがworker exit=0→Fcitx SIGTERMで終了した。
純粋FocusOutだけの保持・復帰試験には到達していない。
次の候補は空かつ要求待ち無しのresetの無害処理と、未確定resetのLE取消し手順の分離。
ただしUIの空判定だけではworkerの状態を保証せず、内部EscのFORWARD／副作用も未検証のため、
この調査段階では停止方針を変更しない。

## 段階1の追加実装

activeでCREATE完了、要求待ち無しの場合はSTATEを要求し、workerのpreedit空・候補非表示を
SNAPSHOTと成功DONEで確認した場合のみ接続を維持する。確認中の重複resetは集約。
非空／snapshot無し／要求待ちresetは従来の停止を維持。LE取消しは行っていない。
通常／ASan/UBSan模擬試験で確認済み。次の手動確認は上記ケース3（確定後focus移動）のみ。
戻った同じ入力欄で再入力できるかも確認する。STATE確認とKEYが重なるGUI動作の安全性は未確認。
ログの`reset confirmed empty LE state; connection retained`が確認成功の目印。

利用者は確定後focus移動・同じ入力欄への復帰・再入力と確定の成功を報告した。

## 段階2の前提: 内部Esc実LE試験

空／未完ローマ字／読み／変換／候補／複数文節の6ケースでfresh store試験を実施。
未確定ありではEscでCOMMIT/FORWARDなし、STATEでもpreedit空・候補非表示を確認。
空状態と2回目EscはFORWARD (27,0xff1b,0)。全ケースで次のhashi入力・変換・確定に成功。
実装では内部Escを通常のユーザーキーと区別し、FORWARDをアプリへ送らず検査対象にする必要がある。
重複reset集約、STATE検査後だけ必要なEscを1回送信、取消し応答とDONEの確認を検討する。
処理待ちやfocus復帰中の遅延COMMITは別課題。addon未確定resetの停止はまだ維持する。

## 段階2: 内部取消し実装・確認完了

idle時resetはSTATEを取得し、未確定状態がある場合だけ内部Escを1回送る。
取消しのSNAPSHOTでpreedit空・候補非表示、成功DONEを確認して接続維持する。
内部EscのCOMMIT/FORWARD、snapshot欠落、取消し後非空はアプリへ送らず停止。
重複resetは同じ確認処理へ集約。focus離脱中は表示を消すがLEのFOCUS=0を取消し終了後まで延期する。
これによりreset-before-focusOutでも内部EscがLEへfocused状態で到達する。
内部キーは通常ユーザーkey queueへ登録せず、一般FORWARD/COMMIT処理へ流さない。

保守的な制限: reset開始時に先行要求がある場合、取消し完了前の新キー・activateは停止。
自動replayしない。即時focus復帰・キー連打・IME切替・複数contextの完全対応ではない。

通常／ASan/UBSanで空／取消し成功／snapshot欠落／COMMIT／FORWARD／取消し後非空を検証。
fresh store実LE＋headless Fcitxでinline表示の読み・変換・候補・複数文節から
重複reset、focus離脱、復帰、再入力・LE確定を4ケースPASS。既存実LE候補・文節・用例回帰もPASS。
Qt GUI操作ではなく、engine callbacksを手動で呼ぶ隔離試験であることに注意。

### 利用者のKate再確認

上記ログ付き起動コマンド（INLINE=1、TRACE_LIFECYCLE=1）を使い、ケース1／2を別fresh trialで再確認。
キーを離し、表示更新を待ってから別windowへfocusを移す。未確定表示が消えて文書へ確定されず、
trialが残ることを確認。1秒程度待ってから同じ入力欄へ戻り、新しい文字を入力・変換・確定する。
ケース3（確定後）も回帰確認できれば望ましい。
ログに`connection retained; cancelled=1`が未確定取消し成功の目印（空ならcancelled=0）。
停止／重複確定／古い変換復帰があれば追加操作せずログを共有。戻すにはINLINE等を指定しない新trialを使うが、
reset処理自体は両表示モードに共通で適用される。以前のバイナリを復元する設定スイッチではない。

利用者確認（追記）: focus離脱で未確定文字が消え、復帰後の再入力・確定が成功したとの報告。
直前のKate試験の続報。ケース内訳とfrontend経路は未採取であり、全経路や即時復帰の保証ではない。
