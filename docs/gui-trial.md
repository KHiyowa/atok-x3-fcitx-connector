# 実機での短時間試験と復元

> **runner適用範囲の注意:** この文書は旧`check-gui-trial.sh`／`start-trial.sh`系の手順・
> 条件を記録したものです。新しい`tools/gui/start-desktop-private-trial.sh`とは前提・cleanup・
> 確認項目が異なります。この文書の旧手順を新runnerの安全条件や実行許可として読み替えないでください。
> 新runner固有の境界と監査状況は`docs/gui-private-trial.md`を参照してください。既存の旧手順は変更せず、
> 独立監査が完了するまで新runnerを実行しないでください。

この手順のGUI操作は利用者が行う。PropertyAuxメニュー起動の実GUI確認は別途手動で行い、
コンテナbuild／CLI試験成功をホスト表示成功と扱わない。
ホストに導入済みのFcitx5 5.1.19を使い、設定・アドオンは試験専用directoryへ配置する。
通常の設定は変更しないが、同じsession busのFcitx5を一時停止するため、
試験中は他のアプリのIMEにも影響する。保存中の文書・未確定入力を閉じてから実施する。
システムへのinstall、KWin設定、autostart、profileの恒久編集、全体の環境変数設定は行わない。

準備ツールのDocker検証は `ATOK_EXTERNAL_DIR=… sh tools/docker/check-gui-trial.sh`。
一時設定、fresh store実LE接続、single-use拒否、signal／時間上限での停止を確認済み。
これはホストGUI入力の検証ではない。

## 0. 前提と現状の記録

PropertyAuxを確認する場合は、fresh trialでATOKを一度activateし、入力メソッドを右クリックして
「ATOKプロパティ（閲覧）」を選択します。画面が表示されたら閲覧だけを行い、保存・変更せず
windowを閉じてください。PropertyAuxはGTK2/X11アプリのため、ホストがWayland sessionの場合も
XWayland経由で動作します（native Waylandアプリではありません）。利用者はXWayland上でメニュー表示を
2回、キャンセル後の再表示、2度目のキャンセル後の入力再開を手動確認済みです。今回のtrial名・
入力アプリは未報告で、GUI後の確定文字列一致とSTOP/DONE正常停止は未確認です。追加試験時はtrial名、
表示成否、`propertyaux-menu/launch-*`内の機密値を含まない関連ログを共有してください。
試験前にXauthority内容や既存Fcitx設定を変更しないでください。

KDEのKonsoleで実施する。別TTY／SSHではGUI用の環境がない場合がある。
リポジトリrootを作業directoryとする。Docker CLI回帰、Fcitx5ビルドが成功していること。

```sh
cd "$HOME/ATOK for Linux X3/atok-x3-fcitx-connector"
fcitx5 --version
fcitx5-remote -q
fcitx5-remote -n
pgrep -a -u "$(id -u)" -x fcitx5
printenv XDG_SESSION_TYPE WAYLAND_DISPLAY DISPLAY FCITX_CONFIG_HOME FCITX_DATA_HOME FCITX_DATA_DIRS FCITX_ADDON_DIRS QT_IM_MODULE
```

出力を手元に保存する（個人情報をGitへ入れない）。既存daemonに独自の起動引数／環境が
ある場合は復旧時の同じ起動方法を先に確認する。通常のKWin起動なら、復旧もKWin側の
起動手段を優先する。KWin「仮想キーボード」設定は現状を記録し、今回は変更しない。
自動再起動で停止できない場合は、その時点で中止して状況を共有する。

## 1. 通常daemonを止める

通常Fcitx5を一時停止する操作は利用者が行う。これは恒久設定変更ではない。

```sh
fcitx5-remote -e
pgrep -a -u "$(id -u)" -x fcitx5
```

最後のコマンドに何も出ないことを確認する。再起動してくる場合は先へ進まない。
停止後に下記のstart scriptを実行する。設定snapshotとfresh trial directoryは自動作成される。

## 2. worker・試験Fcitxをまとめて起動（Konsole A）

reset追加実験の最新手順は `inline-lifecycle-investigation.md` の末尾を参照。
処理待ちresetと取消し完了前の再入力／同じcontextへのfocus復帰にも対応を追加した。
隔離headless確認済みで、利用者はQt6 Kateで今回の対応の成功を確認。先行要求の旧応答は配信せず、
取消し確認後に新入力を送る。通信異常／取消し結果不正／queue上限超過は停止を維持する。

```sh
ATOK_EXTERNAL_DIR="$HOME/ATOK for Linux X3/investigation" sh tools/gui/start-trial.sh
```

```sh
ATOK_EXTERNAL_DIR="$HOME/ATOK for Linux X3/investigation" sh tools/gui/start-trial.sh
```

Fcitx logに`uses inline client preedit`が出ることを確認する。preeditは標準でinline表示する。
resetのLE取消し確認とfocus復帰を追加しており、文書末尾の最新調査手順で試す。
異常時はaddonがfail-closedし、worker終了に続いてtrial supervisorがFcitxへSIGTERMする
（それだけではFcitx crashではない）。問題があれば追加操作せず停止し、ログを控える。

スクリプトはprivate backupと一時profileを作り、fresh worker・試験Fcitx5を起動し、
atokx3のloadを確認してから選択／有効化する。Dockerイメージは既存の
`atok-x3-test:bookworm` を使用し、pull/buildしない。
trusted controllerのみDocker socketを使う（sandboxではない）。実workerには渡さない。
試験directoryのうちworkerへ渡すのは `ipc/` のみで、通常設定のbackupは渡さない。
workerはnetwork無効・read-only rootfs・UID=1000・private socket・製品mount読取専用。
ユーザーデータは毎回新しいtmpfs。外部runtime overlayを使用し、元製品は変更しない。
開始済みdirectoryは再利用不可。最大30分、Ctrl+Cでこの試験Fcitxとworkerを停止する。
自動再起動なし。storeは停止時に破棄する。ログは試験directoryに残る。

接続前はaccept待ちなので、daemon起動まで10秒以上かかってもよい。
接続後は既存の10秒I/O timeoutとaddonの2秒STATE heartbeatを使用する。
context破棄後、reset、切断時にはworker／addonが停止し得る。失敗したら再接続を試みず、
試験Fcitxも終了し、prepareから新しいdirectoryで再開する。

ready表示後、このKonsoleを開いたままにする。別terminalを使う場合は、trial pathと
ログpathを画面から控える。アプリのcomposition中にKonsoleへfocusを移すとfrontend resetが
起き、試作が停止し得る。

## 3. まず1つの新規Qt 6アプリだけで入力

最初は **native Waylandのウィンドウ＋QtのFcitxプラグイン（DBus frontend）** を使う。
KWinのinput-method protocol経由の試験とは区別する。アプリ限定の環境変数で起動し、
通常のアプリ起動環境は変更しない。既存processへ統合されないアプリを使う。
Kateが導入済みなら、新規processを指定する例:

```sh
env QT_QPA_PLATFORM=wayland QT_IM_MODULE=fcitx kate --new
```

Kateがなければ追加aptはせず、導入済みのQt 6エディターを確認してから置き換える。
start scriptがアプリ起動前に入力メソッドを選択・有効化する。
アプリを新規起動し、**composition中はfocusを別windowへ移さない**。frontend resetで
`prototype disabled`になる現在の制限と、第二context拒否に注意する。
既定trialでは`kanji` → Space → Space → Enterで、パネルのpreeditと同じ文字が一度だけ文書へ確定すること。
続いて `hashi` → Space → Space → Escで取消し、空の状態のEnterが一度だけ文書へ渡ること。
12秒待ってから `a` がpreeditになり、Escで取消せること。
候補一覧・クリック確定・前後ページ操作を追加済み。preeditは常にclient preeditへ表示する。

Inline opt-in trialでは、まず`kanji`を入力し、ローマ字／かな／変換後の文字列がカーソル位置に
一度だけ出て、caretも追従すること、Fcitx panelには同じpreeditが重複しないことを見る。
Space×2で候補一覧が出ること、Enter後は選択文字列が一度だけ文書へ入ることを確認する。
別の入力で`hashi`→Escapeを行い、未確定文字が消えて文書に入らず、その後の新しい入力が動くことを確認。
さらに`a`→Backspaceで未確定文字だけが消え、既存文書の文字を消さないことを見る。
focus移動・reset・アプリ切替の試験はこの段階では行わない。可能なら通常panel表示とは別trialで比較し、
アプリ名・Qt/GTK・native Wayland/XWaylandの別、画面表示、確定結果を記録する。
候補UIの実機確認は、上の基本試験とは別に次の順で行う（同じ試験で基本試験後に実行してもよい）:

1. `kanji` → Space → Spaceで、候補一覧と現在候補の強調が出ることを確認。
2. 一覧の次ページボタン、前ページボタンを順に操作し、候補が切り替わって戻ることを確認。
3. 再び次ページへ進み、表示された候補を1回クリック。クリックした文字が文書へ
   一度だけ確定され、一覧が消えることを確認する（Enterは不要）。
4. `hashi` → Space → Space → Escで一覧が消え、確定されないことを確認。

ページ送りはFcitx UIのページ操作またはPageUp/PageDownを使用する。
候補表示中のUp/Downは前／次候補へ移動する。
先頭の前／末尾の次は無効とし、クリックによるページwrapはしない。
操作待機中や古い一覧へのクリックは無視するため、候補更新を待ってから操作する。
UI pluginによってボタンの見た目は異なる。クリックでfocus/reset問題が出る場合は中止し、
ログを共有する。今回の追加で既存のreset制限を解消したわけではない。

Backspaceは追加済み。`a` → Backspaceでpreeditが空になり、文書の既存文字を消さないことを確認する。
Left/Right、Home/End、Delete、F6〜F10、Shift/Ctrl/Alt/MetaのABI変換も追加済み。
Super/Hyper/AltGrは未対応でpass-through。設定やアプリのshortcutとの競合は実機で別途確認する。
失敗時に同じキーを繰り返し送らない。
frontend resetで `prototype disabled` になる場合は記録して中止する。

文節試験（ATOK標準style）: `watashihanihongowonyuuryokushimasu` → Space → Space。
パネルの注目文節が強調されることを確認し、Shift＋左右で注目文節を移動する。
先頭へ戻して右キーで読みの区切りを1文字伸ばし、左で縮め、Spaceで再変換、Enterで確定する。
現在の試験styleではShift＋左右は伸縮ではなく文節移動。styleを変えると割当も変わり得る。
文節処理はLEに任せ、UI側で読みや確定を合成しない。preeditはinline表示する。
候補コメントも追加済み。LEがコメントを返す候補では、候補本文とは別の注釈として表示する。
空のコメントから説明を合成しない。同音語情報は別通知も取り込む。
`taishou` → Space → Space → Upで「対象」を選び、Endを押す。
「対象」「対照」「対称」の意味・用例が注釈に現れ、Shift＋Endで消えることを確認する。
候補クリックでは本文だけが確定され、意味・用例は文書に入らないことを確認する。
この操作はfresh store実LEのheadlessで確認済みだが、非空注釈の実GUI表示は未確認。
UI pluginによって注釈の配置・改行の扱いが異なる場合がある。
属性／コメント追加によりIPCはv3になったため、旧worker／addonのtrialは再利用しない。

KonsoleでのIME状態照会時にはfocusが移るため、結果だけでアプリfocus中の状態を断定しない。
アプリ名／version、起動コマンド、表示preedit、確定文字、重複・欠落、worker／Fcitxログの
該当箇所を共有する（backupや製品資産は共有しない）。

XWayland確認は**別のfresh試験**で `QT_QPA_PLATFORM=xcb QT_IM_MODULE=fcitx` として同じ入力を行う。
native WaylandのKWin protocol経路（Qt built-in Wayland IM）も別試験とし、今回のDBus経路の
成功をその成功と扱わない。GTK経路・複数アプリは後段。

## 4. 必ず通常環境へ戻す

1. 未確定文字は試験アプリでEsc。試験アプリを閉じる。
2. Konsole AでCtrl+C。start scriptが試験Fcitxとworkerを停止する。
   ログ／backupは残る。通常daemonを巻き込む `killall` は使わない。
4. 通常の起動手段でFcitx5を再起動する。独自起動設定がなければ、通常環境のKonsoleで
   `fcitx5 -d`。試験専用環境は `fcitx.sh` の子process内だけなので親shellには残らない。
5. `fcitx5-remote -q` と通常アプリで従来の入力状態へ戻ったことを確認する。
   元profileがなかった場合はATOK試験groupが通常環境に残っていないことを確認する。

通常configはこの手順では上書きしていないので、**復元のためにbackupを自動上書きしない**。
Fcitxの通常起動で新しくprofileが生成されることはある。厳密に試験前へ戻す必要がある場合:

- 通常Fcitxを再度停止し、`backup/original-path` と `backup/state` を確認する。
- 元pathに現在の設定があれば、別の未使用pathへ `mv` して退避する（削除しない）。
- `present` なら `backup/fcitx5` を `cp -a` で元pathへ戻す。`absent` なら元pathを空けたままにする。
- 元pathがsymlinkの場合はbackupのリンク先も確認し、リンク先データを上書きしない。
- 通常Fcitxを通常の方法で起動する。復元先に新しいユーザー変更がある場合は先に比較する。

profile以外のKWin・環境変数・自動起動は変更しないため、そこへの復元操作は不要。
試験directoryの削除は復旧確認後に利用者が行う。ユーザー設定を含むbackupは機密として扱う。
