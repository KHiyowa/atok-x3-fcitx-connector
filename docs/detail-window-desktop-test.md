# 用例・電子辞典ウインドウの実機確認

## 電子辞典統合の受入（利用者が実施）

この機能の実GUI受入は未完了です。source実装はaddon・worker・viewer・CLIを同一版に揃えたbundleで使い、既存のインストールが更新済みであるとは扱いません。利用者がbundleを導入し、通常logout/loginでworkerを更新してください。設定OFF/ONだけではworkerは更新されず、`fcitx5 -r` は使いません。ホスト設定を変更せず、試験用profile/storeを使ってください。

native WaylandアプリとXWaylandアプリで以下を別々に確認します。

### 電子辞典マーカーと本文のページ横断確認（今回の修正）

この受入はまだ利用者の実GUI確認待ちです。既存の候補marker仕様を確認した後、以下を**native WaylandアプリとXWaylandアプリで別々に**行います。addon・worker・viewer・CLIは同一版bundleで、利用者が通常logout/login後に起動したものを使います。host設定の変更やエージェントによる再起動は行いません。

1. `さい`を入力して変換し、電子辞典marker `＞` が付く候補を1つずつ選択する。markerのある候補の本文が表示されること。初回表示だけ約1500ms待ち、表示中の候補更新は待機なしで反映される。
2. 最初の候補pageだけでなくlater pageへ進み、齋を含むmarker付き候補を選択する。電子辞典タブが開き、本文が見えることを確認する。markerがあるのに本文が空／以前の本文が誤表示される場合、page、候補表記、タブ名を記録する。
3. 同じ変換内でno-hit候補（markerなし）へ移動する。worker／入力が継続し、no-hitで説明本文を新規表示しないことを確認する。従来のpopup寿命仕様により既に表示した本文を保持する場合は、保持と新規query結果を区別して記録する。
4. later pageからfirst pageへ戻り、再びlater pageへ進む。marker付き候補の本文が毎回正しい候補に対応し、普通の候補注釈・確定文字列が変わらないことを確認する。必要ならEscapeで取消し、続けて別の入力を行ってworkerが生存していることを確認する。

期待結果: enabledな辞典本文がcandidate/page変更後も取得され、無効slotの復元失敗で有効本文全体が失われない。no-hit、入力状態、候補注釈の既存動作を維持し、クラッシュしない。利用者の齋報告そのものは隔離CLIで字句どおり再現できたとは限らないため、GUIで成功／不成功を別途共有してください。候補順は学習等で変わり得るので語のordinal固定は求めません。

### 従来の同音語・電子辞典共通確認

1. 電子辞典（「津」）: 「津」を変換し、初回は1500ms後に表示、表示中の更新は待ち時間なしで反映されること。最大10辞典の初期metadata順とタブ表示を確認する。「津」自体は同音語グループの確認対象ではない。
2. 同音語グループ3件（「対象」）: Ｒ漢で `taishou` を入力してSpace、同音語のある「対象」または「対照」を選び、Endを押さず約1500ms待つ。1つの「同音語情報」タブ内に、LE cache順で複数の見出し（例: 対象・対照・対称）が並ぶことを確認する。各見出しは太字で区切られ、内容が長い場合は同じタブ内をスクロールできる。見出し・本文はliteral表示で、HTMLやATOK書式として解釈されない。
3. 同音語グループ2件（「代」）: `dai` を入力してSpaceで「代」を選ぶ。同様に、1つの「同音語情報」タブ内へ複数の見出しがLE cache順で表示されることを確認する。
4. Endの移動先: Endは同音語グループ内の語を切り替えず、タブを次へ移動する。末尾から先頭へ循環する。長いタブ名は省略され、辞典10件でも窓幅280pxを超えず、タブ列自体はスクロールしない。
5. 辞典収集後の保持: 電子辞典を表示した後や、別の同音語グループを持つ候補へ移動した場合も、追加のensureやEndなしで各グループの全項目と順序が保たれることを確認する。利用者の環境に存在する範囲で確認し、特定件数や全候補の取得を合否条件にしない。
6. 候補注釈: 同音語と辞典本文を切り替えても、普通の候補注釈がEnd前から見えること。用例ありは `▶`、辞典ありは `＞`、両方なら `▶＞` で、候補本文・注釈・確定文字列は変わらない。
7. 操作境界: タブクリック・ホイール操作で入力先focusが変わらないこと。Returnは候補だけを一度確定し、説明文字列を挿入しないこと。
8. 終了: Escape、focus離脱、closeで窓が消えること。詳細のない候補や古い応答では現在の本文全体／タブ状態が保持され、別内容で上書きされないこと。

表示が異なる場合は入力経路、選択語、タブ順、focus／commitの結果を共有してください。利用者による導入・GUI操作以外のホスト設定変更は行いません。

## 手動診断を1回で採取する

利用者がGUI試験を行い、その前後のjournalから許可済み診断行だけを抽出して報告します。
リポジトリrootで次の1コマンドを実行し、表示される津／対象の操作を手動で行ってください。

```sh
python3 tools/probe/collect_electronic_detail.py --commit
```

このコマンドは入力を自動操作せず、ホスト設定変更やFcitx再起動もしません。生journalは保存せず、
辞書名・path・本文・候補文字列などを除外した診断だけを、mode 0700の一意な
`docs/evidence/electronic-detail-runs/` 内へmode 0600で保存します。`--commit` はその実行で作った
REPORT.mdとdiagnostics.logの2ファイルだけをcommitし、pushしません。診断0件やjournal取得失敗は
成功ではなく未取得です。README形式の手順・結果の解釈・制約は
[電子辞典・詳細表示の診断レポート手順](electronic-detail-report.md)を参照してください。

既存の単一VM向けKWin probe手順はそのまま保持します。マルチモニター確認は別環境が必要なため保留です。

KWin／Waylandで表示直後にfocusを失うVM報告への修正候補は
[非フォーカスlayer surfaceの試験手順](detail-window-wayland-trial.md) を参照。
通常のQtツール窓と実験用LayerShellQtビルドは区別して検証する。

## 対象と境界

今回の対象は **初回は選択後約1500ms静止して表示し、表示済み窓は別候補へ待機なしで更新する機能**。
電子辞典の切り替えとpointer hoverは対象外。本来の候補注釈は残し、用例本文は別窓にだけ表示する。
Waylandのlayer版と通常Qt版を区別する。KWinの単一画面横配置は [横配置と自動管理](detail-window-adjacent-trial.md) を参照。

エージェントはホストへのインストール、Fcitxの再起動、実デスクトップでの入力操作を行わない。
インストール済みの旧版へ自動上書きしない。既存manifestがある場合はinstallerが更新を拒否するため、
利用者がバックアップ・撤去計画を確認したうえで別途導入する。
まずスナップショット付きの使い捨てVMまたは専用テストユーザーを使い、既存の辞書・設定を接続しない。

## 配布物の作成（Docker）

既存のFcitx／32bit試験用イメージを準備済みの開発環境で実行する。製品ディレクトリはリポジトリ管理外に置く。
Qt開発依存の取得はDockerのimage作成時だけ行い、製品を使う試験はnetwork noneとする。

```sh
docker build -f tools/docker/Dockerfile.detail --target development \
  -t atok-x3-fcitx5:detail-qt6-cjk tools/docker

# 新しい私有ディレクトリを使う。既存buildや既存証跡を削除・上書きしない。
BUILD=/var/tmp/atok-detail-build-new
ASSETS=/path/to/external-assets   # ATOKX3/ と atokx3up2/ を含む上階層
mkdir -m 0700 "$BUILD"
ATOK_BUNDLE_BUILD_DIR="$BUILD" ATOK_BUILD_DETAIL_VIEWER=1 \
  sh tools/package/build-installer-bundle.sh "$ASSETS/ATOKX3" "$ASSETS/atokx3up2"
```

成果物は `fcitx5/atokx3.so`、`fcitx5/atok-detail-viewer`、`worker/atok-worker`、
`installer-propertyaux/`、`fcitx5/atokx3-install-paths.txt`。
installerの組立て時には `--build-dir "$BUILD" --with-gtk2
--propertyaux-bridge "$BUILD/installer-propertyaux"` を指定すると、viewerも検出して配布物へ含める。
個別stageには `stage_runtime.py --detail-viewer PATH` を使える。

ここでは実ホストへの導入は実行しない。導入承認後の実行・撤去手順は
[VM導入手順と確認境界](vm-install-test.md) に従い、既存manifestのある環境への自動上書きを避ける。
system rootへの導入前はinstallerがx86-64 Qt6ライブラリを確認するが、platform pluginやフォント、
OS／Qtの版の互換性まですべて保証する検査ではない。依存パッケージを自動導入する機能はない。

開発側の実GUI受入は、展開済み製品tree（`root/`・`update/`）を別途指定して実行できる。
ホストの画面・ホームは使わず、stage／install／入力／uninstallを私有Docker環境で検査する。

```sh
docker build -f tools/docker/Dockerfile.detail --target installed-runtime \
  -t atok-installed-detail:resolute tools/docker
PYTHONDONTWRITEBYTECODE=1 python3 tests/probe/check_installed_detail.py \
  --addon "$BUILD/fcitx5/atokx3.so" --worker "$BUILD/worker/atok-worker" \
  --viewer "$BUILD/fcitx5/atok-detail-viewer" --bridge "$BUILD/installer-propertyaux" \
  --external /path/to/investigation --output-dir /var/tmp/atok-detail-gui-new --automatic --require-example-markers
```

これはXvfb/openbox上のGTK2 XIM経路の試験であり、実KWin／native Wayland／XWaylandの成功根拠にはしない。

## 有効化

1. 新版のaddon・worker・`atok-detail-viewer` を同じ配布物から導入してあることを確認する。
   導入後は、利用者自身が未確定入力を終えてから通常のログアウト／ログインで新版をロードする。
   今回はworkerも更新するためviewer設定OFF／ONだけでは不足する。`fcitx5 -r` による手動再起動は行わない。
   viewerには64bit Qt6 Widgetsと使用する表示backendのplatform plugin、日本語フォントが必要。
   開発用パッケージは実機には不要。実機への依存パッケージ導入は利用者が判断して行う。
   開発・隔離GUI試験はUbuntu 26.04系のイメージを使う。そこで作ったバイナリを、より古いOSへ
   依存互換性を確認せずに流用しない。
2. 未確定入力を確定または取り消して、Fcitxが入力処理中でない状態にする。
3. Fcitx5設定のアドオンからATOK X3の設定を開き、
   **「同音語用例を別ウインドウに表示」**を有効にして適用する。初期値は無効。
   ここで使うのはFcitx側の設定であり、純正の「ATOKプロパティ」ではない。
   `ATOK_FCITX_DETAIL_HELPER` 等の環境変数や、自動起動設定の編集は不要。
   以前の開発用試験でこの環境変数を手動設定してある場合は、そちらの明示指定が優先される。
   通常利用では使わず、試験用の起動環境とインストール済み設定による起動を混在させない。
4. 設定画面を閉じ、ATOKを選んだテキスト入力欄に戻る。

## 入力経路ごとの確認

native WaylandアプリとXWaylandアプリを**分けて**、以下を実施する。
セッションがWaylandであることだけでは、そのアプリの入力経路は特定できない。

1. Ｒ漢のローマ字入力で `taishou` を入力し、Spaceで変換候補を開く。
   同音語用例を持つ「対象」または「対照」を選ぶ。「対象」「対照」「対称」に `▶`（U+25B6）があり、
   「大正」にはないことも確認する。マークは通常の注釈の右側へ付き、行の窓右端へ揃える機能ではない。
2. **Endを押さず、確定せずに約1.5秒待つ**。「同音語情報」タブに選択中の1件だけではなく、
   cache内の全非空項目がLE順で並ぶことを確認する（例: 対象・対照・対称）。見出しは太字、項目は区切られ、
   本文は同じtab内でscrollできる。項目本文・見出しはliteral textとして表示される。
3. 新しい変換で `dai` を入力し、Spaceで「代」を選択する。Endなしで約1.5秒待ち、
   「同音語情報」タブに「代」を含むcache内2項目がLE順に並ぶことを確認する。
   両groupの各項目を切り替えるためにEndを使わない。Endは次tabへ進み、末尾から先頭へ循環する。
   通常の短い候補コメントだけでは別窓は開かない。
   電子辞典だけがある候補の判定は今回未対応。電子辞典マークは `＞`（U+FF1E）、両方なら `▶＞` とする。
3. 別窓の表示後も入力先のカーソルが残り、入力欄に説明文が挿入されていないことを確認する。
4. 別窓へポインターを移し、ホイールでスクロールする。
   入力先のfocusが移ったり、未確定文字が勝手に確定されたりしないことを確認する。
5. 入力先へReturnを送り、選択した語だけが1回確定し、用例窓が消えることを確認する。
6. 新しい変換で再度用例窓を表示し、Escapeで取り消す。本文が確定されず、窓が消えることを確認する。
7. 用例窓を開いたまま候補を移動する。別の同音語groupを持つ候補ではensureやEndを追加せず新groupの
   全項目・LE順へ更新し、用例のない候補では **直前に表示した本文全体をそのまま維持**する。
   候補移動のたびに窓が閉じたり点滅したりしないことを確認する。
   `taishou` の「対象」「対照」は用例あり、「大正」は用例なしの比較対象として使える。
   意図的に保持している直前の本文と、古い取得応答による上書きは区別する。
8. 入力先を別アプリへ切り替えた場合も窓が消え、元アプリに戻って入力を続けられることを確認する。

本文を読むGET_DETAILは読み取り専用。初回は別の固定ENSURE_DETAIL要求で純正の用例表示状態を準備し、
本文の取得・表示を静止時間満了後に行う。表示のためにEndキーを自動注入するものではない。
純正GTK候補窓のtimerそのものではなく、初回表示の選択静止1500msをFcitxのmonotonic timerへ引き継ぐ。表示済み窓の更新には人工待機を置かない。
hover350msの通知は公開Fcitx APIから得られないため未対応。窓reset1000msを終了の猶予時間にはしない。
一度表示した窓は、候補窓を閉じる・確定／取消し・focus喪失などの終了境界まで維持する。
用例のない候補では見出しも直前のものを残す（現在の候補に対応する説明があるように見せない）。
窓の画面端・倍率・複数モニターでの見え方は別途確認する。候補窓の真横に出る保証はない。

## 無効化・問題が起きた場合

- 入力を確定／取消してから、同じFcitx設定項目を無効にして適用する。
  永続的な環境変数の追加・削除は不要。通常入力と従来の候補コメントは継続する。
- viewerが起動できない、または停止した場合は用例窓だけが利用不可となる。
  未確定文字を確定してから設定を無効に戻し、起動エラーを確認する。
- focus移動や予期しない確定が起きた場合、その入力経路での利用は止めて無効化する。
  説明文の誤挿入があれば、入力先アプリで内容を確認してから取り消す。
- 省入力データの空リスト問題は今回の対象外。空欄のまま純正設定をOK保存しないこと。

共有してほしい情報: addon／worker／viewerの版、Fcitx5・Qt・KWinの版、アプリ名、
native WaylandかXWaylandか、表示した語、実際の確定文字、focusの挙動、倍率／モニター構成、
必要に応じて個人情報を隠した画面。ホストの設定やユーザー辞書全文は共有不要。

## 従来の詳細寿命診断（必要な場合のみ）

通常ビルドでは `ATOK_FCITX_TRACE_DETAIL=1` で用例窓専用の診断を有効化できる（既定は無効）。
診断用bundleはビルド時に `ATOK_BUILD_TRACE_DETAIL=1` を指定すると、Fcitxの起動元や環境変数に
依存せず診断が有効になる。設定はアドオン内の用例窓診断だけに限定し、入力本文等は記録しない。
表示・保持・非表示・古い応答の破棄の理由と、要求／session／世代／候補番号等を記録し、
見出し・本文・入力文字・キー列はこの診断に記録しない。
`component=engine` は表示寿命、`component=bridge` はhelperの起動・切断・送信失敗等を示す。
用例窓診断が有効な間は `component=lifecycle` のactivate／deactivate／reset／destroy行も同じ
`ATOK detail` prefixで出る。`deactivate` 直前のfocus・active・busy・resetPending等を確認できるが、
入力本文・キー値・ウィンドウタイトル・パス・利用者設定は記録しない。
通常ビルドでlifecycleだけを有効にしたい場合は `ATOK_FCITX_TRACE_LIFECYCLE=1` を使う。
`event=hide` のreasonと、`event=stop reason=hup` 等を区別して確認できる。

以下は通常ビルドを一時的に診断する場合に利用者が実行する手順。既定ON診断bundleでは再起動元への
環境変数追加は不要。エージェントは実機のFcitxを再起動しない。
KWinの仮想キーボードとして起動している場合、手動でFcitxを置き換えると入力不能になることがある。
その場合は以下の一時起動を使わず、診断既定ON bundleを導入し、未確定入力を終えてから
`fcitx5-remote -e`、ログアウト・ログインでKWinから再起動する。診断はjournalの
`ATOK detail` 行で確認する。これはVMで確認した経路で、全デスクトップ共通の保証ではない。
手動起動が可能な構成だけ、対象アプリ／入力経路を記録して以下を実行する。

```sh
LOG="$HOME/atok-detail-$(date +%Y%m%d-%H%M%S).log"
(umask 077; ATOK_FCITX_TRACE_DETAIL=1 fcitx5 -r >"$LOG" 2>&1)
```

この端末は診断中そのままにし、別のアプリでEnd→候補移動→取消しを再現する。
再現時刻と、消えた直前の操作を共有する。ログにはFcitx本体や他アドオンの出力も含まれるため、
共有前に内容を確認する。用例窓専用行だけを表示するには `grep 'ATOK detail' "$LOG"` を使える。
診断終了後は別端末から `fcitx5 -r` を実行して通常起動に戻す。
ログは自動削除しない。環境変数の永続設定・自動起動設定の変更は不要。
