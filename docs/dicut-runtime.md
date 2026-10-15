# DicUTAux単体の初期表示試験

2026-10-15。パレットを経由せず、純正辞書ユーティリティ`DicUTAux`を起動する専用試験。
実ホーム・既存ユーザー辞書には接続しない。設定や学習は使い捨てのfresh store内だけで扱う。

利用者続報: メニュー起動案内後、trial`e3nrMCBK`で表示できたとの確認を得た。
以下のホストGUI未確認という記述はこの報告以前の範囲を示す。
閉じる・再表示・GUI後入力・辞書編集の結果や、入力アプリ／経路・ログはまだ未採取。

追加検証: 利用者指定の1語について、コンテナ内の真正GUI登録→実LE一覧行→同一workerの
通常入力での1文節変換・実commitまで受入PASS。ホストGUIでの登録は確認待ち。
以下の「登録未確認」は初期表示時点の範囲であり、最新の操作手順は末尾の登録確認を参照。

## 確認済みの範囲

- 真正DicUTAux＋実LE＋隔離Xvfbで、668×602・IsViewableを確認。
- worker直接経路と、実装クラス`AuxService`＋`AsyncClient`を使うheadless relay経路の双方がPASS。
  Negotiate 1件と初期Get 16件の実返信を照合し、未完了／通信拒否0。
- relay経路はGUI session 1→worker session 100への動的割当ても確認。
  Fcitx Engine全体をロードした試験ではなく、ホストWayland/XWaylandでの表示は未確認。
- `make test`、`make check-propertyaux`、`make check-ipc`、Fcitx CTest9/9、repository auditがPASS。
  ASanの一時的な起動失敗も先行実行で記録しているため、全環境での安定性保証とはしない。

現在の専用stage: `build/dicut-xim-check-ready-20261015-01/`。
現sourceからworker・addon・shim等を作成した5必須artifactとSHA256 manifestを含む。
既存stageは上書きせず、新stageは書込み不可にして照合済み。

Fcitxの入力メソッドの右クリックメニューに、安定した項目名
**「ATOK辞書ユーティリティ」**（action id `atokx3-dicut`）を追加した。
通常のPropertyAux項目も維持する。現在の表示条件は専用opt-inとprivate trial等の既存条件であり、
本番の実userdata接続を実装したという意味ではない。
GUIは同時に一つだけ開き、閉じてから他方のツールを開く。

## 通信の許可と制限

`ATOK_DICUT_ALLOW_INITIAL_VIEW=1`はDicUT専用role・index 5を有効にする。
共通FF帯とDicUT帯`0x0520xxxx`をfamily単位で中継し、framing/count/UTF-16・tool/index・
fresh attestation・入力の空preeditを検査する。既存PropertyAux Save opt-inは継承しない。

**この試験は辞書書込みを一律拒否するものではない。**
許可されたfamilyには使い捨てstoreを変更する操作も含み得る。
「初期表示を確認済み」と「編集機能を禁止済み」は別である。
製品mount read-only、実home／既存辞書非接続、network無効等の隔離は維持するが、
登録・削除・取込み・合併や検索threadの動作はまだ検証していない。
最初の手動確認は表示と終了に絞り、辞書編集は次の段階で別途確認する。

## 手動確認

以下は利用者が行う。エージェントはホストGUIを起動していない。
通常Fcitxの一時停止・復帰は`docs/gui-trial.md`を参照。
既存trialはその起動端末のCtrl+Cで終了し、新しいtrialを作る。
既存Fcitxが稼働中ならscriptは拒否し、勝手に終了／置換しない。

### 端末A: fresh workerと試験Fcitx

リポジトリrootで実行:

```sh
export ATOK_EXTERNAL_DIR='/home/khiyowa/ATOK for Linux X3/investigation'
sh tools/gui/start-dicut-screen-trial.sh
```

`Fresh trial:`に表示されたpathを控える。scriptはstageのmanifestを検証する。
従来の試験と同様、新しい入力アプリで一度入力・確定し、未確定文字列がない状態にする。
入力アプリのWayland/XWayland経路も記録しておく。

### Fcitxの右クリックメニューから起動（推奨）

端末Aの新trialでATOKを選び、新しい入力アプリで入力を確定してから、
Fcitxアイコンを右クリックして**「ATOK辞書ユーティリティ」**を選ぶ。
GUI起動用の別端末は不要。未確定入力やworker処理中は起動しない。

同じ項目から再表示でき、起動ごとに`TRIAL_PATH/dicut-menu/launch-…/dicut.log`へ
出力するため既存ログを上書きしない。二重起動は拒否し、起動元Fcitxの終了時は
対応するGUIコンテナだけを停止する。PropertyAuxとは同時に開かず、一方を閉じてから開く。
表示・閉じる・再表示・GUI後の通常入力を利用者が確認する。

メニューがない場合は新stageでtrialを作り直したか、`DISPLAY`／`XAUTHORITY`が
起動端末に設定されているかを確認し、trial pathと`fcitx.log`を共有する。
ホストの設定・認証cookie・安全検査は変更しない。

### 別端末から直接起動（診断用の代替）

こちらもリポジトリrootで実行し、`TRIAL_PATH`を端末Aの実際のpathへ置き換える:

```sh
ATOK_EXTERNAL_DIR='/home/khiyowa/ATOK for Linux X3/investigation' \
ATOK_DICUT_ALLOW_INITIAL_VIEW=1 \
ATOK_DICUT_STAGE="$PWD/build/dicut-xim-check-ready-20261015-01" \
python3 tools/gui/dicut.py TRIAL_PATH "$DISPLAY" "$XAUTHORITY"
```

`DISPLAY`はローカルXWayland/X11 display、`XAUTHORITY`は読み取り可能な実ファイルのpath。
空の場合や条件検査で拒否された場合は、権限や安全検査を緩めず、エラーと変数のpathだけを共有する。
認証cookieの中身は共有しない。CLIはUID1000、private trial/socket、local display、
stage manifestを検査し、GUI出力を単一trial内へ保存する。

期待結果:

1. 「ATOK辞書ユーティリティ」が表示される。
2. 辞書選択・初期画面が表示され、初期化エラーが出ない。
   fresh辞書なので、登録単語が空でも異常とはしない。
3. 編集・削除・取込みを行わず閉じる。入力アプリへ戻り、通常入力が再開できるか確認する。
   閉じる操作とGUI後入力は今回のコンテナ初期表示試験とは別の手動確認項目。

共有してほしい情報:

- trial path、入力アプリ／経路、画面が開いたか、表示された辞書名、エラーの正確な文言。
- 閉じた後の入力結果。
- メニュー起動は`TRIAL_PATH/dicut-menu/launch-…/dicut.log`、直接起動は
  `TRIAL_PATH/dicut-output/dicut.log`。あわせて`fcitx.log`、`worker.log`、`controller.log`。

## 停止・戻し方

異常時は追加操作をせず、端末AでCtrl+C（直接起動の場合は端末Bも）。
メニューから起動したGUIも起動元Fcitxの終了に追従して停止する。試験storeは停止時に破棄される。
通常Fcitxへの復帰は`docs/gui-trial.md`の手順で行う。
通常設定を上書きしていないため、backupの自動復元は不要。
従来のPropertyAux試験へ戻す場合は、その専用起動scriptで新規trialを作る。

コンテナ試験ではGUI／workerを停止してcleanupしており、製品の正常なStop/DONEや
通常終了全体を保証するものではない。

## 証跡

repo外`/tmp/opencode/dicut-final-20261015-01/`の`direct/`・`via-aux-service/`。
`RUNS.md`と表示文言訂正`RUNS-addendum-20261015-01.md`を併せて参照する。
解析根拠は`docs/dictionary-tools-investigation.md`、hash等はREPORT末尾。

メニュー追加の証跡: repo外`/tmp/opencode/dicut-menu-evidence-20261015-01/`。
Engineの模擬試験でaction登録・status area追加・安全なargv起動を確認し、
新stageの真正GUI初期表示は直接／AuxService relay経由で回帰PASS。
native/ASan CTestは各9/9、DicUT menu/plan/evidenceおよびPropertyAux menu unitもPASS。
ホストGUIの右クリックからの実際の表示は利用者の確認待ち。

## 単語登録・一覧・1文節変換の確認

コンテナ試験では、標準辞書セットに対応する辞書へ、利用者指定の異なる読み／表記を
品詞「固有人他」で真正GUIから登録した。実LEの登録成功ACKと一覧行を照合し、
登録前から存在する同じ通常入力sessionで、全体変換と実commitが一致した。
ユーザー指定値・画像・raw payloadはrepo外に保存し、本文やsourceへ転記しない。

1文節は内部engineの文節数fieldを直接読むのではなく、全文が単一のactive範囲であること、
Shift＋左右の注目文節移動でも全文とactive範囲が維持されることを公開LE snapshotで確認した。
**ATOK標準では、普通の←→は文節の区切り変更。注目文節移動はShift＋←→。**
試験中に普通の矢印で区切りを変更して読みへ戻したrunは、登録失敗とは区別して保存している。

手動確認は利用者が新しいfresh trialで行う:

1. 右クリックの「ATOK辞書ユーティリティ」を開き、上部の「登録」→「単語登録」へ進む。
2. 標準辞書セットに対応する辞書を選ぶ。今回のfresh設定では実LEの辞書セット情報から
   `atok20u1.dic`との対応を確認している。先頭の設定値`1,`から名前を推測したものではない。
3. 指定の表記・読みをそれぞれ「単語」「読み」へ入力し、品詞「固有人他」を選ぶ。
   「抑制単語として登録する」はオフ。今回の試験は英字大小区別も既定のオフ。
4. 「実行」を押し、エラーが出ないことを確認する。
5. 「一覧編集」へ移り、同じ辞書を選んで指定の読みを検索。
   読み・表記・品詞が一致した行と登録単語markerを確認する。
6. GUIを閉じて通常の入力アプリへ戻り、指定の読みを入力してSpaceを1回押す。
   指定表記全体が強調され、Shift＋左右でもその全体のままならEnterで確定する。

試験値を実ホームの辞書へ登録する手順ではない。fresh storeは停止時に破棄される。
この検証を削除・修正・取込み・合併や、他の品詞すべての動作確認には拡大しない。
うまくいかない場合は、trial path・登録欄・一覧行・変換前後の状態と、既存のtrialログを共有する。

受入コマンド（Docker開発コンテナ内で実行、fixture/outputはrepo外）:

```sh
python3 tests/probe/check_dicut_registration.py \
  --fixture /absolute/external/target.json \
  --output-dir /tmp/opencode/NEW_PRIVATE_OUTPUT
```

最終stage・最新verifierでのfresh受入証跡:
`/tmp/opencode/dicut-registration-acceptance-ready-20261015-02/`。
PropertyAux/IPC/native・ASan Fcitx CTest、targeted unit、working-tree auditはPASS。
全`make test`はASan DEADLYSIGNALが再発して完走せず、全suite成功とは扱わない。
stage provenance・hash・制限はREPORT末尾を参照。

## 実機の起動診断

窓が表示されない／辞書欄が空になる場合、通常trialと分けて次を利用者自身が実行する。
既存trialは先に通常終了する。既存Fcitx5が稼働中なら起動を拒否し、勝手に停止しない。

```sh
sh tools/gui/start-dicut-diagnostic-trial.sh
```

試験Fcitxの右クリックから「ATOK辞書ユーティリティ」を開き、問題の操作を再現する。
約15秒待ってtrialを通常終了し、表示されたtrial名／pathと、窓が出たかどうかを共有する。
窓が出なければ窓を閉じる操作は不要。traceは起動中から逐次保存される。
ログは`TRIAL_PATH/dicut-menu/launch-…/dicut.log`、worker/Fcitxログも同じtrial内に残る。

専用product-free Docker診断イメージを使い、初期通信・syscall metadata・対象DicUT窓の
map state／geometry／PID・終了statusを記録する。read/write等はraw pointer表示とし、
payload／入力内容／スクリーンショット／root window tree全体を保存しない。
観測はfocusや窓配置を変更しない。ログには製品パス等のmetadataが含まれるため外部公開前に確認する。
実home・既存辞書へ接続せず、network無効・製品mount read-only・fresh store・UID検査を維持。
通常の`start-dicut-screen-trial.sh`はtrace無しのまま。戻すには診断trialを終了して通常scriptを使う。

CLI直接起動には`tools/gui/dicut.py --trace-startup`もあるが、通常は上記scriptで
メニューからの起動条件を揃える。専用imageが無い環境ではDocker内で依存を準備し、
hostへのパッケージ導入や権限緩和で回避しない。

### 辞書画面内の日本語入力

DicUT起動はGTK2 XIM（`GTK_IM_MODULE=xim`、`XMODIFIERS=@im=fcitx`）を使用する。
従来のsimple/noneは日本語入力を無効化していたため変更した。変数はGUIcontainer内だけに設定し、
hostの設定やsession busを共有・変更しない。GTK2 module/cache確認と起動planの単体試験はPASSだが、
純正GUIへの実XIM入力・変換・確定は手動確認待ち。

新しい診断trialで辞書ツールの「単語」欄をクリックし、普段のATOK切替キーで有効化して、
テスト用の短い読みを入力・変換・確定する。入力確認だけなら登録の「実行」は押さなくてよい。
有効化できるか、かな入力／変換／確定のどこまで進むか、trial名を共有する。

Kateを`QT_QPA_PLATFORM=wayland QT_IM_MODULE=fcitx`付きで起動した成功はQt frontendの確認であり、
GTK2/X11の辞書画面のXIM接続成功とは別。変数もKateプロセス限定で、辞書GUIへ継承されない。
診断scriptは`ATOK_FCITX_TRACE_LIFECYCLE=1`も設定し、Fcitx側のactivate/deactivate/reset/destroyと
frontend名・追跡contextの一致を記録する。GUIで入力を試した時刻も共有すると、XIM activationが
Engineへ来ていないのか、来た後でcontext制限に当たったのかを区別しやすい。

`y1wr5MyG`で、辞書画面のxim activateがEngineへ届いた後single-context制限により拒否される
ことを確認した。最新stageは、旧入力欄が非活性かつ空・処理完了の場合だけ、同じnormal LE
sessionを別frontendへ直列に引き継ぐ。native/ASanの模擬worker＋本物Engine試験で
A→B→Aとcommit配信先を確認したが、真正GUIでの入力handoffは未確認。
処理中・未確定入力あり・reset/save中は引き続き拒否する。

手動切り分けはKateで入力を確定してから辞書画面の「単語」欄へ移り、ATOK有効化・入力・確定を試す。
次に辞書画面を閉じずにKateへ戻り、再入力できるか確認する。context破棄付近のcrashは別途未解決のため、
まずfocusの往復と窓の破棄を分ける。新trial名と各段階の結果を共有する。

### 実XIM受入の最新結果

`l3MOfTxo`では内部preeditが増えても表示されず、XIMのfocus-outにResetが来ないため
未確定入力が残りKate復帰も拒否された。最新stageはfrontendのPreedit能力に応じて
client inline／Fcitx panel表示を選び、非対応側はfocus-outで公開LE取消しを確認する。
新activateと旧deactivateの到着順が前後しても、取消し・非focus完了前には引き継がない。
context破棄通知からfrontendへのUI更新も行わない。

最新stageで実Fcitx5・GTK2/XIM・純正DicUT・実LEを通すコンテナ受入がPASS。
XTest通常キーa→未確定「あ」、Space/Return→実commit「亜」がGTK2 entryへ入り、
WM_DELETE_WINDOWによる製品process終了後もFcitxは生存した。
製品exit statusは1（明示して保存）、試験Fcitxは正常停止、workerはproxy EOF0。
これは全終了経路／ホストKWinのcrash解消保証でも、製品exit0の証拠でもない。
試験用GTK observerは受動readbackのみで、clipboard／set_text／Unicode直接注入はしていない。

証跡: `/tmp/opencode/dicut-xim-engine-input-20261015-17/`。
受入: `tests/probe/check_dicut_xim_input.py`。本文のそれ以前の未実装記述は過去の段階。
ホストでは新しい診断trialを起動し、Kateで確定→辞書「単語」欄で入力/変換/確定→
窓を閉じずKateへ戻って再入力→最後に辞書画面を閉じてもtrialが続くかを手動確認する。
今回の変更は専用trial内であり、Kateの明示envやホストKWin/常用設定はまだ変更していない。

### 利用者による実機確認（E3ZxMwMb）

利用者がKateで通常変換・確定した後にDicUTを開き、単語欄で日本語入力・変換・確定でき、
Kateへ戻って再入力できたと確認。さらに指定語の登録と変換の成功報告を得た。
DicUT側はインラインではなくフロート表示で、XIMのclient-preedit能力に応じたpanel fallback。
この報告を実機の入力往復と登録・変換の成功として扱う。

実機での1文節判定、一覧行の詳細、辞書画面を閉じた後のtrial継続は今回未確認。
保存logには登録成功ACKもあり、従来のSIGSEGVは今回の参照範囲では見当たらないが、
GUIprocess終了143等もあるため自然終了や全終了経路の修正証明には拡張しない。
fresh辞書はtrial終了時に破棄され、常用辞書の永続化はまだ行っていない。
