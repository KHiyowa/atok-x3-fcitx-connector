# 通常デスクトップ上の一時Fcitx試験runner

## 対象と境界

`tools/gui/start-desktop-private-trial.sh` は既存runnerとは別の試験経路である。
`start-trial.sh`、`fcitx.sh`、無効状態の`start-private-trial.sh`は変更せず、ここから呼び出さない。
このrunnerは通常のデスクトップ表示とsession busを意図的に共有する。private compositor、
bus、display sandboxではない。session busとdisplayは共有資源であり、分離されない。

**利用者が通常のFcitxを手動で停止してから実行する。** runnerは開始前と起動直前の二度、
同UIDの`fcitx5`を検査する。稼働中なら試験directory作成前またはFcitx起動前に拒否し、
既存プロセスを停止・置換しない。Fcitxプロセス名の別名実行などは検出保証外なので、
通常Fcitxが残っているか不明な場合は実行しない。

session busに`org.fcitx.Fcitx5`のactivation serviceが登録されていると、runnerの確認後でも
他クライアントの要求を契機に通常Fcitxが起動する可能性がある。runnerはactivationの抑止・
service設定変更を試みない。開始前に同UIDの`fcitx5`とbus owner PIDを確認し、worker起動中・
試験Fcitxのreadiness待ち・実行中・cleanup時にもprocess一覧とbus owner PIDを再確認する。
想定外processまたはowner PIDの出現・不一致時は非成功終了し、試験用PIDだけを停止する。
想定外のprocess／bus ownerは停止せず、残留を報告する。ただしcheckとactivationの間の競合、
runner終了後のactivationを防ぐ保証はない。

この経路でprivateにするのはHOME、XDG config/data/cache/runtime、Fcitx設定・データ、
addon設定、worker socket、logである。HOMEを読む／複製することはない。worker controllerと
Fcitxにはallowlistによる`env -i`を使い、継承した`LD_*`、Qt/Python plugin、save・diagnostic、
PropertyAux／DicUT関連変数は渡さない。`DISPLAY`、session bus address、検査済みの
`XAUTHORITY`は例外として渡す。`WAYLAND_DISPLAY`は意図的に渡さず、native Wayland経路として
起動しない。XAUTHORITYはruntime directory内にあることを確認するが、共有資源をsandbox化する
ものではない。

このrunnerはshellから起動したFcitxであり、KWin管理下のseat固有IM接続ではない。DISPLAYを
使うX11/XWayland側の経路のみを対象とするが、実機確認は未実施でXWayland利用自体も断定しない。

Fresh workerはリポジトリ内の実体`tools/gui/worker.sh`をその位置から起動する。
controllerの`ROOT`が常にrepository rootになるよう、helperを`/tmp`へコピーしない。
`ATOK_WORKER_BUILD_DIR`はhash確認したsnapshotの`artifacts/worker32`へ固定する。
sessionは既存controllerの想定どおり`/tmp/opencode/atok-gui-*`、host UID/GID 1000、
private mode 0700である。実行する`worker32/atok-worker`のSHA-256もsnapshot内のbinaryと
一致することを起動前に確認する。Fresh workerは既存`tools/gui/worker.sh`経由で起動する（Docker、`--network=none`、
製品mount read-only、peer UID・socket検査を含む既存条件を変更しない）。ホスト設定、
manifest、system install、既存storeを編集しない。Fcitxの試験設定・dataとsocketは
`/tmp/opencode/atok-gui-*`内だけに作る。Fcitx設定/data homeはsession内の`config`と`data`に
一致させる。worker controllerと内側workerには同じnonceを含む別々のsession固有名を付ける。
cleanupは最初に試験Fcitxを停止し、その後に完全一致する内側workerとcontrollerを個別に停止・
停止確認する。controller側のSIGTERM処理は補助的なcleanupとして維持する。停止またはDocker状態
照会を確認できない場合はcleanup不完了を報告し、成功扱いにしない。`Created`状態は完全一致した
session名をinspectした上で個別`docker rm`し、controller CLIをreapした後も短い安定不在確認を行う。
広域`docker rm`／pruneは使わない。Fcitx fork直後のsignalは子PIDと`/proc` starttimeの記録まで保留し、
同一process identityを再確認した上でそのPIDだけを停止する。identityが変化・取得不能ならsignalを送らず
cleanup不完了とする。
worker.pyのDocker socket操作・UID検査・mount制約を迂回しない。
既存helperはcontroller内の`/tmp/opencode`を一時tmpfsにし、host側は選択sessionだけを
read-write、選択worker buildだけをread-onlyでbind mountする。hostの`/tmp/opencode`全体を
controllerへread-writeで公開しない。
試験終了時は試験Fcitx／workerを停止し、
ログとprivate設定を同directoryに残す。確認後、表示された正確な試験directoryだけを
利用者が削除できる。既存manifestを含む別の場所を削除しない。

runnerはsession作成前に`/tmp/opencode`が存在する非symlink directoryで、実行ユーザー所有かつ
mode 0700であることを確認する。不在・所有者・mode不一致の場合は作成せずfail closedする。
この作業領域は一時保管であり、artifact snapshotが消失した場合は実GUI試験を再実行する前に
保管元のbuild手順で再構築し、既知hashとbuild条件を再確認する。必要なartifactがない状態で
試験を続行・推測復元しない。

指定snapshotのaddon、worker、viewerは既知のSHA-256と照合する。viewerとworker snapshotの
保存先はmode 0700、各実行ファイルは読み取り専用にする。実行worker build directoryも
snapshotの`worker32`へ固定し、起動対象binaryのhashを検査する。現sourceでは校正span queryは通常機能で、
CMake gateや実行時環境変数は不要。これに対し、このrunnerは旧addon hash
`c8884cdaaaeff3aaf1a99dd0c5c1492e5b641df2455106c85c0e2ae68c8968aa`を固定しているため、
全snapshot hash確認後に`build64/CMakeCache.txt`の旧compile gateがONであることを検査し、
その固定旧addonを動かす場合に限り`ATOK_TEST_SCHEMA2_SPAN_OPT_IN=1`を渡す。
これは現sourceの切替ではなく、旧artifactとの互換維持である。
type 26はschema 2の4 byte（flags=0）で隔離通知115にopt-inしないが、入力未証明時の隔離は起こり得る。
115 capabilityは通知のみを制御し、隔離後の手動Escape復旧には不要。FEは自動Escapeを送らない。
過去の固定hash snapshotはその時点の証跡として保持し、今回のソース変更に合わせて書き換え・再生成しない。

Fcitx addon探索用にprivateの検索directoryを構成し、システムaddonはsymlinkで参照するが、
同名のシステム`atokx3.so`は検索対象から除く。ready判定はログやsocketだけでなく、同UIDの
fcitx5 processが一つだけであること、session busのservice owner PIDとの一致、`/proc/<pid>/maps`
に現れる試験addonの完全pathおよびsnapshotと一致するSHA-256を確認する。通常addon探索や
インストール済みmanifestは変更しない。これはprocessとaddonのload確認であり、active IM選択、
LE初期化、要求処理、入力配送を証明しない。これらは実要求前に断定しない。

## 利用者が行う場合の手順と限界

独立監査では、現時点で重大な未修正欠陥は指摘されていない。一方、これはコード・fake試験の監査結果であり、
利用者の実デスクトップ上での起動・停止・入力復旧は未実証である。この節は利用者がリスクを理解した上で
自分の判断で試験する場合の手順であり、実GUI成功や安全性の保証ではない。エージェントは実Fcitx停止、
runner起動、GUI入力を行わない。

このrunnerは`DISPLAY`とsession busを共有する非sandbox processである。D-Bus activationは抑止しない。
通常Fcitxを手動停止しても、他clientの要求でactivation serviceが通常Fcitxを再起動する可能性がある。
試験開始前に再起動が見えた場合は実行せず、試験中に通常Fcitxまたは別のbus ownerが現れればrunnerはfail closedする。
想定外のprocessは停止しないため、cleanup incompleteになることがある。開始前・実行中の検査とactivationの間の競合、
試験終了後のactivation、Docker daemon／kernelの安全性は保証しない。

### 実行前

1. KDEの通常デスクトップ上のKonsoleで、リポジトリrootへ移動する。保存中の文書を保存し、未確定入力を終える。
   通常Fcitxを止める間は、他アプリのIMEも一時的に使えなくなる。
2. 既存Fcitxを利用者自身が通常の方法で一時停止し、同UIDのprocessが消えたことを確認する。
   ```sh
   fcitx5-remote -e
   pgrep -a -u "$(id -u)" -x fcitx5 || true
   busctl --user --no-pager --no-legend list | awk '$1=="org.fcitx.Fcitx5"'
   ```
   `pgrep`にprocessが出る、またはbusにownerが出る場合は先へ進まない。手動停止後に自動再起動するなら、
   activationの競合を解消しようとして設定変更せず、中止する。activation抑止のためのservice変更やmaskは行わない。
3. 必要なsnapshot artifactsが存在し、既知hashとbuild条件を満たすことを確認する。標準の一時保管先から消えていた場合は、
   保存元のbuild手順で再構築してhashを再確認する。欠落artifactを推測で作ったり、検査を迂回したりしない。
4. `/tmp/opencode`はrunnerが非symlink・実UID所有・mode 0700を要求する。不在または不安全なら、runnerは拒否する。
   利用者が既存内容を消したりmodeを一括変更したりせず、管理者または作業環境の管理方針に従う。

### 起動とXWayland確認

リポジトリrootから、実在する外部製品調査treeの**絶対path**を指定してrunnerを起動する。以下はpath例であり、
実際のdirectoryを事前に確認する。

```sh
ATOK_EXTERNAL_DIR="$(realpath "$HOME/ATOK for Linux X3/investigation")" \
    sh tools/gui/start-desktop-private-trial.sh
```

起動中は同じKonsoleを開いたままにし、Fcitx process/addon検証のready表示を確認する。Wayland sessionでは、
このrunnerは`WAYLAND_DISPLAY`を試験Fcitxへ渡さず、native Wayland経路を対象にしない。確認する場合は、既知の
XWaylandアプリを一つだけ使い、個人情報を含まない短い入力で通常の変換と候補表示を試す。native Waylandアプリの結果と
混同せず、XWayland上の操作として記録する。PropertyAuxはGTK2/X11アプリなのでXWayland経由の確認に限る。

入力異常、固まり、予期しないprocess／owner出現時は、試験アプリへ追加キーを送らず、特に自動復旧目的のEscapeや
Escape連打をしない。通常Fcitxへ切り替わったと決めつけず、runnerを一度だけ`Ctrl+C`で中断する。
runnerが`Cleanup verified`を表示して終了するまで待つ。繰り返しsignalを送らない。

### 停止結果の確認と通常環境への復旧

`Cleanup verified`が出た場合も、これは試験PIDと2つのsession固有container名の停止確認であり、
実入力成功を意味しない。表示されたprivate session pathはログ確認後、利用者がその正確なpathだけを削除できる。

`CLEANUP INCOMPLETE`の場合は成功扱いにせず、表示された**正確な**controller／worker container名とsession pathを記録する。
まず読み取り確認だけを行う:

```sh
docker inspect --format '{{.Name}} {{.State.Status}}' 'atok-gui-controller-<表示されたnonce>'
docker inspect --format '{{.Name}} {{.State.Status}}' 'atok-gui-worker-<表示されたnonce>'
docker logs 'atok-gui-controller-<表示されたnonce>'
sed -n '1,240p' '<表示されたsession path>/logs/worker-controller.log'
tail -n 100 '<表示されたsession path>/logs/fcitx.log'
```

実際の表示名を一つずつ置き換え、存在しないnameのinspect失敗も記録する。`docker rm`、prune、名前prefixによる一括操作は行わない。
cleanupできない場合は、その2つのexact nameとsession logを共有して追加対応を相談する。

cleanup完了後、通常Fcitxをその環境で使っていた**元の起動方法**（KWin／sessionの既定起動、または利用者が以前使っていた
専用起動手段）で再起動する。runner用の環境変数を通常sessionへexportせず、profile・入力メソッド選択・autostart・
Fcitx設定を変更しない。自動起動環境なら通常のlogout/loginを用いて復旧する。最後に`fcitx5-remote -q`、
`fcitx5-remote -n`と通常アプリで元の入力状態に戻ったことを確認する。戻らない場合は追加の初期化・Escape・設定変更をせず、
状況を共有する。

## 検証と未確認事項

`tests/unit/test_gui_desktop_private_trial.py`の独立fake fixtureによる19件で、worker readiness failure／
即時終了、Fcitx即時終了とfork直後signal、SIGINT／SIGTERM cleanup、Created containerの個別削除、
controller fork直後signal、遅延create再確認、危険なscratch rootの拒否、開始前と実行中のunexpected process／bus owner検知、
addon path/hash、allowlist、個別停止失敗、状態照会失敗を確認する。fixtureはhash検査用の固定値を
テスト内で模擬し、実製品snapshotの暗号学的同一性や実Fcitxを検査するものではない。
`tests/unit/test_gui_worker_main.py`の4件ではmainのsession／IPC／duration／container-name拒否と、
Created workerの削除・cleanup不確認時の非成功をmock Dockerで確認する。
旧disabled launcherの3件も成功し、headless launcherは無効のまま別runnerと区別される。

これらは`make test-gui-private-trial`として標準の`make test`に登録し、Docker中心の通常test runnerから
実行する。fake runner用に空のaddon directoryとDocker socket属性だけの通常ファイルを隔離test
container内で与える。実daemon、実Fcitx、実GUIには接続しない。

更新後のworker-only Docker実測（2026-11-18 UTC、詳細は`docs/evidence/REPORT.md`）では、
`tools/gui/worker.sh`をrepo内の元位置から呼び出し、Fcitxを起動せずにsession固有controllerとworkerを
起動した。同一nonceを含む両container名、worker binary hash、UID/GID、network/rootfs/capability、
read-only `/worker` mount、socket属性を確認した。LE変換やGUI入力を送信していないため、
worker初期化・実LE機能の受入とは扱わない。

実行時点で通常Fcitx (`/usr/bin/fcitx5`, PID 1973) が存在したが、変更・停止せず、GUI runnerも起動していない。
実GUIのnative Wayland／XWayland入力、候補・viewer表示、schema 2機能は未確認で、通常デスクトップとの
display/bus共有に由来する影響も残る。

別設計のheadless private KWin/Fcitx実験記録は
`/tmp/opencode/private-fcitx-kwin-20261118/kwin-report.json`。この通常デスクトップrunnerの
安全性や入力成功の根拠とはしない。
