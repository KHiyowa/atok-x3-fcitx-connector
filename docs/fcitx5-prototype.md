# Fcitx5接続の最小試作

更新: 2026-10-05。基本変換は利用者がKate Waylandで確認済み。
**候補UIの追加は利用者の実GUI確認済み。inline preeditは試験用opt-inを追加し、GUI確認待ち。**

## 対象とAPI確認

resetの最新更新: 処理待ちも先行要求のDONE後に内部FOCUS=1/STATEと必要なEscを検査する。
旧世代応答は配信しない。同じcontextへの即時focus復帰と確認中の新入力（最大256件）にも対応。
取消し完了後に現在のfocusをLEへ同期し、新入力を送る。内部COMMIT/FORWARDは配信せず停止。
通信失敗／不正な取消し結果は再送しない。下の初期reset未対応記述は当時の仕様。
検証結果・最新Kate手順は `inline-lifecycle-investigation.md` を参照。

ホストはUbuntu/Kubuntu 26.04.1、x86_64、UID=1000。KWin 6.6.6、Qt 6.10.2。
エージェントのsessionはTTY。ホストのFcitx5は未導入で、APT候補は5.1.19-1。
同じUbuntu 26.04のDockerイメージでFcitx5と開発パッケージ5.1.19-1、
G++ 15.2.0、CMake 4.2.3を確認した。対象ヘッダに合わせC++20を使用する。
ベースイメージdigest／APT版は未固定。別のFcitx5版での互換性は未検証。

確認したAPI:

- `InputMethodEngine::activate/deactivate/keyEvent/reset`。
- `Instance::eventLoop()` と `EventLoop::addIOEvent/addTimeEvent`。
- `KeyEvent::filterAndAccept()`、`InputContext::forwardKey/commitString`。
- `InputPanel::setPreedit/setClientPreedit`、`Text::setCursor`（**UTF8 byte offset**）。
- `InputContext::watch()` による弱い参照と `InputContextDestroyed` イベント。
- SharedLibrary loader、addon factory、入力メソッド定義ファイル。

上流5.1.19の確認先（コードの転載・vendorはしていない）:

- https://github.com/fcitx/fcitx5/blob/5.1.19/src/lib/fcitx/inputmethodengine.h
- https://github.com/fcitx/fcitx5/blob/5.1.19/src/lib/fcitx/inputcontext.h
- https://github.com/fcitx/fcitx5/blob/5.1.19/src/lib/fcitx/text.h
- https://github.com/fcitx/fcitx5/blob/5.1.19/src/lib/fcitx/instance.cpp
- https://github.com/fcitx/fcitx5/blob/5.1.19/src/lib/fcitx/addonloader.cpp

## ビルドと製品なしの試験

リポジトリrootで:

```sh
sh tools/docker/check-fcitx5.sh
```

ホストへのパッケージ導入は行わない。Docker build contextは
`tools/docker/fcitx5/` のみ。依存取得はimage build時に行い、試験時はnetwork無効。
製品tree、Docker socket、実ホーム、GUI socket、session busは試験コンテナへ渡さない。
出力は `build/fcitx5/atokx3.so`、定義ファイルは `build/fcitx5/data/`。
**ホストへのinstall・入力メソッド設定変更は行わない。**

CTestの2suiteはIPC／headless入力contextとaddon loader。
通常版とASan/UBSan版を実行する。sanitizer対象は今回のコネクターコードであり、
製品worker・ATOK・配布版Fcitx5本体をinstrumentしたという意味ではない。
sanitizer試験実行形式は既存方針と同じ非PIE。ログは `build/fcitx5/check.log`。

## 実LEへのheadless接続

先に [Docker CLI回帰](docker-testing.md) と上のビルドを完了しておく。
worker・外部runtime・両方のイメージが必要。既存のUID=1000のfixtureを使用する。

```sh
export ATOK_EXTERNAL_DIR='/absolute/path/to/investigation'
sh tools/docker/check-fcitx5-real.sh
```

trusted controllerだけにDocker socketを渡し、別々のコンテナで32bit workerと
64bit Fcitx5 API試験クライアントを実行する。controllerはsandboxではない。
実LEはnetwork無効、read-only rootfs、capability削除、製品mount読取専用、fresh store。
クライアントには製品資産・Docker socketを渡さない。IPCはprivate directory内で
同UIDを使用し、worker／client両方のpeer UID検査を維持する。

試験はGUIなしのFcitx `Instance` と模擬frontendの `InputContext` を作り、
今回のengineのメソッドを直接呼ぶ。実アプリfrontendからのキー経路は試験しない。
shared module読み込みは別のloader suiteで確認する。

確認項目: `kanji`→Space×2→表示中preeditと同じLE commit、`hashi`→Esc→Enterの
一度だけのFORWARD、12秒の無入力後の再入力、context破棄。
ログは `build/fcitx5/real-client.log` と `real-worker.log`。

## 非同期処理と最小入力の仕様

- nonblocking Unix socketをFcitxイベントループへ登録。connect/send/recvの待機で
  イベントループを止めない。1要求ずつDONEまで処理し、最大256待機項目。
- 1回のI/O callbackは最大64KiBを処理。部分frame／複数frameを扱い、
  framing、request ID、ERROR/DONE対応、UTF16、caret境界を検査する。
- connectと各transactionに3秒のdeadline。障害時はqueueとUIを無効化し、
  自動replay・再接続をしない。DONE前にCOMMITを受けても、それを再送しない。
- **単一context限定**。最初にactivateしたcontextをsessionへ対応させ、
  別contextはpass-through。context破棄時はDESTROY、遅延応答は破棄する。
- キー変換は英大小文字、数字、Space、Enter、Esc、Backspace、矢印、ページキー、
  Home/End、Delete、F6〜F10。Shift/Ctrl/Alt/Metaは明示的にIIIMF bitへ変換する。
  Super/Hyper/AltGr等はpass-through。候補表示中のUp/Down、PageUp/DownはLOOKUPを使う。
- KEYを送った元イベントはacceptし、LEのFORWARDが来た時だけ保存した元の
  raw key・時刻を返す。異なるキー／重複FORWARDは接続を停止する。
  KEY releaseと未対応キーも先行要求の後へ並べるが、releaseはLEへ送らない。
- sessionが存在する間、idle時に2秒間隔でSTATEを送る。現workerの10秒
  受信timeoutは変更しない。最後のcontext破棄後はheartbeatせず、後でworkerが
  timeoutする場合がある。再接続・監視は次段階。
- UTF16の文字列とcaretをUTF8とbyte cursorへ変換。既定ではpreeditを入力パネルに表示し、
  inline client preeditは空のまま。Fcitx5のfocus離脱時の自動commitを避けるため。
  commitはLEのCOMMITだけを使い、候補文字列から生成しない。
- focus離脱中／IME切替後の遅延commit・転送はアプリへ送らない。
  この最小方針では入力を失う可能性があり、focus境界での完全な順序保証は未完成。
- frontend resetは未対応なので、要求時は接続を停止してpass-throughへ戻す。
  hideやResetSCを取消し成功と解釈しない。再試験にはworkerと試作IMEの再起動が必要。

`ATOK_FCITX_ALLOW_ISOLATED=1` と `ATOK_FCITX_SOCKET=/private/path/worker.sock` を
明示した場合のみ接続する。このopt-inはworkerの隔離状態を自動証明するものではない。
接続先はfresh storeの既存隔離方式で起動したworkerに限定する。
user/config mappingは従来の試験user `probe` のまま。実ユーザーデータは使用しない。

## 次に必要な作業

### Inline preeditの最小opt-in実験

既定は従来どおり入力パネルpreedit。fresh GUI trialの起動時だけ
`ATOK_FCITX_INLINE_PREEDIT=1` を渡すと、同じLE preedit（caret／既存feedback属性を含む）を
client preeditへ置き、入力パネル側preeditは空にする。候補一覧は従来どおり入力パネルに出す。
未指定または`0`なら従来動作。値はFcitx起動プロセスにだけ適用され、ホスト設定は変えない。

これは表示先の切替だけを試すもので、focus/reset/取消しの意味や自動commit問題を解決しない。
headless試験は両モードの文字列・caret・feedbackとdeactivate時の合成commitなし／表示消去を
確認するが、toolkit frontendでの表示・commit意味までは保証しない。GUI確認は利用者が手動で行う。

実機試験用のfresh store worker、一時profile、通常設定の退避・復元手順を
`tools/gui/` と [GUI試験手順](gui-trial.md) に追加した。実GUI操作は利用者が行う。

候補一覧・クリック確定・前後ページのAPI接続は追加し、Docker headlessで確認済み。
複数context、キー範囲拡大、汎用reset、再接続は未実装。
まず利用者の承認を得てホストにFcitx5本体／必要なfrontendを導入し、既存IME・
KWin設定を記録する。実GUI試験用のworker継続起動と一時Fcitx profileの手順を
整備してから、利用者が手動で登録・入力確認・復元を行う。
native WaylandとXWayland、QtとGTKを分け、入力パネルpreedit、確定、Esc、
未消費Enter、待機後の再入力を確認する。アプリ名・frontend・session種別・
Fcitx5ログ・期待値との差を共有する。全体の設定や環境変数は一律に変更しない。

終了処理・入力中クラッシュの調査、実ホームへの接続、永続学習、自動起動、
インストーラー／パッケージングは引き続き対象外。

## 候補UIの追加（2026-10-05）

- 現在pageだけを保持する独自CandidateList／PageableCandidateListをInputPanelへ設定。
  visible=true時だけ表示し、page ordinalを0-basedカーソルへ変換。ラベルはpage内1〜9。
- CandidateWord::selectはLOOKUP action=1、通算ordinalで選択＋確定を要求する。
  次／前pageはaction=6/7。新snapshotで一覧を置換し、ローカルでページを捏造しない。
- KEYやLOOKUP投入時、snapshot更新、focus離脱／障害で表示世代を無効化。
  処理待ち・古い一覧・異なるcontextのクリックを拒否し、連打で重複commitしない。
  engine／contextを破棄した後にUIがcallbackを保持してもアクセスしない。
- COMMITだけを確定文字列として使用する。hideは候補一覧だけを消し、preeditを取消しと扱わない。
- ページ端ではUIボタンを無効化。任意pageジャンプは未対応。
  その後、ページキーと候補注釈、preedit decorationを追加した（現行IPC v3）。

## 機能別拡充（2026-10-05）

Backspace、キー／modifier、文節強調・伸縮、候補コメントの順に追加した。
reverse／underlineの区間はLE feedbackの差分を保持して描画する。
標準styleの文節移動はShift＋左右、伸縮は左右のみ。LEの応答を使い、ローカルで文節を作らない。
コメントはBasicAux現在pageの各候補に対応させ、CandidateWord::commentへ渡す。
本文と注釈を混ぜてcommitしない。空のコメントは非表示。
同音語用例の別通知も取り込み、Endで表示／Shift＋Endで非表示にできる。
表示中は本文と完全一致する単語の意味・用例を注釈へ対応させる（1〜9組の現形式）。
電子辞典popupや任意の他AUXを代替するものではない。
上記の機能別拡充時にはRGB／annotationとinline preeditは対象外だった。inline表示の
限定opt-in実験はこの文書冒頭「Inline preeditの最小opt-in実験」に記録した。

模擬試験、通常／ASan/UBSan suite、実LEの次→前→次pageとpage2クリック相当の確定をPASS。
実LE確認はGUIなしのInputContextとUI API呼出しであり、実マウス入力ではない。
実機手順は `docs/gui-trial.md`。既存の単一context・reset・fresh store制限は維持する。
