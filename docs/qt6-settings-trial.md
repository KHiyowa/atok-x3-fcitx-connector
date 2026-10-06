# Qt6設定の試作と実機への引き継ぎ

2026-10-06。P0〜P4の**入力方法enumによる最小縦切り**を実装・隔離検証。
すべてのcodec・54画面の再現完了ではない。入力方法以外の書込み昇格、bool／整数／text、
bit binding、動的選択肢、辞書／キー／ローマ字編集は工程5以降で扱う。
schemaの未検証項目は理由付き読取専用表示（現在値を未取得の項目もある）。

## 検証済み／残る制約

- CLIとworkerのGet→Save→Finish→再Get→再起動→復元→再起動がPASS。
- Qt6/PyQt6のoffscreen合成試験、単独workerフォームの変更・復元・再起動確認がPASS。
- Qt→private addon管理socket→単一workerで同じ変更・復元を確認。
  復元後、同じworkerのheadless Fcitx contextで「漢字」を変換・確定。
- 未確定入力中のApply拒否、設定後のfocus往復・通知／commitの宛先もheadlessで確認。
- 利用者が実GUIで設定窓の表示、入力方法の切替・保存、窓を再表示したときの設定保持を確認。
  アプリ名・Wayland／XWayland経路の詳細と、trial再起動後の保持は未採取。
- 最新の利用者再確認では、英語配列キーボードで「カナ漢」に変更・Applyすると全角英数入力になり、
  「Ｒ漢」へ戻してApplyするとローマ字入力が復旧する。
  これはかなキー生成を追加する前の実機報告。現在は標準XKBかな配列を追加し、
  Dockerの実LE headlessで設定連動・かな入力・変換・確定・Ｒ漢復帰を確認。
  利用者から新実装で「かな動きました」と実機成功報告あり。個別操作結果・アプリ名・frontend経路は未採取。
  さらに全段のカスタムUSかな配列と拡張文字対応後にも、利用者から実機動作成功の報告あり。
- 「設定値がＲ漢のまま」という前の報告は、ApplyのつもりでRead/Resyncを押していた操作誤りと判明。
  保存不具合の根拠とはしない。Read/Resyncは変更の保存ではなく再読込み。
- 保存原子性・rollback・全context反映は未保証。実ホーム／実データには接続しない。

## Docker再検証

```sh
export ATOK_EXTERNAL_DIR=/absolute/external-investigation
sh tools/docker/check-settings.sh
```

既知のPropertyAux hashのみを受け付ける。外部資産は読取専用、runtime overlay・専用
fresh store・外部生成schema/policyのdirectoryだけ書込み可。controllerはDocker socketを
使う信頼コードでありsandboxではない。製品を実行する子コンテナにはsocketを渡さない。
依存取得はimage buildだけ。Qt試験は `/usr/bin/python3`（APT版PyQt6）で動かす。
Python imageの `/usr/local/bin/python3` にはAPT版PyQt6がないことに注意。
生成schemaとpolicyをGitへ追加しない。

## Fcitxから独立窓を開く（2026-10-06追加）

利用者との相談により、**Fcitxの設定画面への埋込みではなく、Fcitx側のATOKメニューから
Qt6独立窓を開く方式**を採用した。既存の管理socket仲介をそのまま使い、別workerは起動しない。
表示する項目名は「ATOK設定（隔離試験）」。トレイ／パネルでの配置はFcitxのUIによる。

`check-XXXXXXXX` は `tools/docker/check-settings.sh` が毎回作る生成先directory名。
成功時の最後の出力に実際の名前が出る。schemaとpolicyは必ず同じdirectoryの組を使う。
**以下の自動スクリプトなら、この名前を手で指定する必要はない。**

まず準備だけ実行する（通常Fcitxを止めなくてもよい。GUIやtrial daemonは起動しない）:

```sh
export ATOK_EXTERNAL_DIR="/home/khiyowa/ATOK for Linux X3/investigation"
sh tools/gui/start-settings-trial.sh --prepare-only
```

`docs/gui-trial.md` の通常Fcitxの手動停止・退避・復元手順を実施してから:

```sh
sh tools/gui/start-settings-trial.sh
```

スクリプトは直近の成功記録からschema／policyを選び、両方の環境変数を自動設定して
`start-trial.sh` へ渡す。既存の古いschema／policy環境変数を手でunsetする必要はない。
`ATOK_EXTERNAL_DIR` 未指定なら、このworkspaceの配置（repositoryの隣の `investigation/`）を使う。
別環境では外部treeを明示指定する。

成功記録 `connector-settings/last-successful.json` がない・組が変更された・ビルド成果物がない場合は、
Docker設定統合試験を自動実行してworker／addonとschema／policyを準備する。
途中失敗した `check-*` や単に更新時刻が新しいdirectoryは選ばない。
以前の試験で作ったdirectoryには成功記録がないため、初回は一度再検証する。
ソース変更後など、明示的に再ビルド・再検証したいときは `sh tools/docker/check-settings.sh` を実行する。
以前の生成directoryや証跡は削除しない。通常Fcitxの自動停止・置換、ホストpackage導入は行わない。

`tools/gui/fcitx.sh TRIAL` を個別に使う場合も、同じschema環境変数で起動導線が有効になる。
schema未指定なら新しい導線は有効にしない（従来の手動Qt接続は可能）。
起動Pythonは既定 `/usr/bin/python3`。PyQt6のある別のPythonを使うなら、その絶対パスを
`ATOK_SETTINGS_PYTHON` に指定する。ホスト依存の導入は利用者判断であり自動導入しない。

手動確認:

1. 一つの新規入力アプリでATOKのローマ字変換・確定を行い、未確定入力をなくす。
2. Fcitxのトレイ／パネルのATOKメニューから「ATOK設定（隔離試験）」を選ぶ。
   初期化前・通信中・取得済み状態が未確定入力中なら起動要求を拒否し、`TRIAL/fcitx.log` に理由を残す。
3. Qt独立窓が開き、初期Readが成功することを確認する。メニューを再度押しても別窓は開かない。
   既存窓を前面に出す処理はないため、必要ならウィンドウ一覧から選ぶ。
4. 初期値を控え、入力方法変更→Apply→Read、元値へ復元→Apply→Readを確認する。
5. 窓を閉じ、元の入力アプリでローマ字変換・確定を確認。再度メニューから開けることも確認する。
6. Qt窓を閉じてからtrialを停止し、通常環境を既存手順で復元する。

launcherは同UID・private socketを検査し、socketごとのlockで通常の二重起動を防ぐ。
Qt子プロセスにだけ `QT_IM_MODULE=compose`、`XMODIFIERS=@im=none` を設定し、設定窓自身の
Fcitx入力module使用を避ける。元のFcitx／アプリ／セッション環境は変更しない。
管理peer切断時に入力workerへSTOPを送らない。窓はFcitx停止で自動終了しないため手動で閉じる。
PyQt6不足などの起動エラー・二重起動通知は `TRIAL/fcitx.log` を確認する。

DockerのFcitx action起動試験、launcherのlock／引数／子環境試験は検証済み。
**実Wayland／XWaylandのメニュー表示・窓起動・focus復帰は未検証**。上の手順を経路別に確認し、
初期値／変更Read値／復元Read値・メニュー表示・再起動・入力先とlogを共有してほしい。
2026-10-06に `main` のfocus/reset対応（`b784317`）上へrebaseした。
focus離脱時のresetで接続を即停止する旧処理ではなく、mainの状態確認・内部取消し・即時復帰処理を使う。
設定要求／設定窓の起動はreset確認中には拒否する。単一context制限は維持する。
旧trialは停止し、再ビルドしたaddon／workerで新規trialを用意する。

## 標準かな配列の実機確認（利用者が手動実施）

2026-10-06追加。配列設定ファイルを変更する必要はない。旧trialには反映されないため、
既存手順で旧trialを停止し、`sh tools/gui/start-settings-trial.sh` で新規trialを起動する。
Dockerでビルド・設定統合試験済みの成果物を使用する。通常Fcitxの停止／復元は既存手順に従う。

1. 同じ入力アプリでＲ漢のローマ字入力を確認し、入力を確定する。
2. ATOK設定窓で「カナ漢」を選び、**Apply**を押す。Read/Resyncは保存ではない。
3. 設定窓を閉じ、英語配列の物理キー `A` を押す。「ち」になることを確認し、Escで消す。
4. `T → Y → D → [`（Shiftなし）で「かんじ」、Spaceで変換、Enterで確定する。
   `[` は英語配列の左角括弧キー（標準JISでは濁点の位置）。候補順は学習で変わり得る。
5. 未確定入力をなくし、設定を「Ｒ漢」へ戻してApply。窓を閉じて`kanji`のローマ字変換を確認する。
6. アプリ名、native Wayland／XWaylandの別、各段階の結果、trialのfcitx.logを共有する。
   失敗時は入力を続けずログを採取し、旧trialを停止して通常環境を既存手順で復元する。

カナ漢の間だけconnector内のXKBかな配列を使用する。Ｒ漢ではfrontendのキーに戻る。
既定は`jp(kana)`。その後追加した[Fcitx側のconnector設定](fcitx-kana-config.md)で、
カスタムXKBファイルを選択できる。製品設定用Qt窓とは別の設定で、Fcitx入力グループも変更しない。
ATOK設定の成功DONEを確認してから切り替える。policy有効時はsession作成直後に保存値を読み、
同期中の入力を消費して拒否する。キーボード配列切替の専用キーは追加していない。
Fcitx形式のXKB hardware keycodeが必要で、供給されない経路はログを残して入力接続を停止する。
英語配列にはJISの一部の物理キーがないため、そのキーのかなはこの標準配置では入力できない。

## 実機での専用fresh-store trial（利用者が手動実施）

既存の `docs/gui-trial.md` の退避／停止／復元手順と単一context制限を維持する。
worker／addonを再ビルドし、まず上のDocker試験で生成した外部schema/policyを用意する。
この工程は通常Fcitxや実ホームの設定を変更するための手順ではない。

1. `tools/gui/prepare.sh` で新規trial directoryを用意する。
2. `ATOK_SETTINGS_POLICY=/external/.../policy.bin` を指定し、既存
   `tools/gui/worker.sh TRIAL` でfresh tmpfs workerを起動する。
   policyは外部資産tree内または `/tmp/opencode/` 内に置く（controllerにmountされる範囲）。
3. 別terminalで `ATOK_FCITX_SETTINGS_SOCKET=TRIAL/ipc/settings.sock` を指定し、
   `tools/gui/fcitx.sh TRIAL` で専用Fcitxを起動する。親directoryはUID1000・0700が必要。
4. 一つの新規アプリでATOKを選択し、まずローマ字入力を確認して完全に確定する。
   addonが入力sessionを作ってから設定READが可能になる。未確定入力中のApplyは禁止。
5. Qt6／PyQt6がある環境で（ホスト依存の導入は利用者判断）：

   ```sh
   python3 tools/settings/qt_settings.py /external/.../schema.json \
       --manager-socket TRIAL/ipc/settings.sock
   ```

   実際の絶対pathへ置換する。`--socket` は単独workerの専用接続用。
   **addonが所有するworker.sockへQtを直接接続しない。**
6. 読込値を控え、入力方法を変更→Apply→Readで一致を確認。
   カナ入力のキー挙動は上の標準かな配列試験で別に記録し、保存成功と区別する。
7. 元値へ変更→Apply→Readで復元してから同じアプリでローマ字変換・確定を確認する。
8. Qtを閉じ、専用trialを停止。fresh tmpfsは破棄される。通常環境の復元は既存手順どおり。

管理要求の間はキーを消費して拒否する（キューへ溜めず、再送しない）。保存中は入力しない。
UIのDiscardは未送信draftの破棄だけ。Save開始後の失敗は状態不明であり、未保存とは言わない。
明示Readで再同期する。管理peerの再接続はRead時だけ、Applyは自動再送しない。
worker／addon自体が終了した場合は新規trialが必要。
追加した配列連動では、保存結果が不確定（E_UNCERTAIN）の場合は配列を推測せずaddon入力接続を停止する。
その場合はReadによる継続復旧ではなく、新規trialが必要。

共有してほしい情報: Qt/PyQt/Fcitx版、Wayland/XWayland・アプリ名、初期値／変更後Read値／
復元Read値、設定後の入力・確定先、trialのworker/fcitx log。実データは含めない。

## 実装境界

`tools/settings/qt_settings.py` はschemaとbackend snapshotをsection/key・enumで照合し、
共通comboを生成する。original／draftを分離、通信はQThreadで直列、二重Applyは禁止。
同一section/keyの別ProfItemは自動結合せず、aliasを持つ項目のpolicy書込みを拒否する。
`src/fcitx5/settings_broker.*` はsame-UID管理peerを一つだけ扱い、types8/9のみを仲介。
キー要求と同じAsyncClientへ送る。broker自体は製品に接続せず、追加workerを起動しない。
詳細は `settings-schema-v1.md`、`settings-protocol.md` とREPORTを参照。

## 54ページ再現版の設定窓（2026-10-06）

旧設定画面から抽出したschemaのページ構造を使い、設定窓をフラット一覧から左ツリー＋右ページ切替へ変更した。起動手順は従来どおり、`sh tools/gui/start-settings-trial.sh`で専用trialを起動し、Fcitxメニューの「ATOK設定（隔離試験）」を選ぶ。全項目（診断）ページには209項目の一覧も表示する。

編集可能なのは入力方法（Ｒ漢／カナ漢）のradioだけ。他のコントロールや項目は表示専用で、抽出情報から組み立てたレイアウトは旧画面と完全一致する保証はない。

実機では次の点を確認してほしい。

- 各ページでラベルが欠落していないか
- radio／チェックボックスの並びに不審な点がないか
- 「未復元クラス」プレースホルダの位置が不自然でないか
- 「全項目（診断）」表で現在値が未取得と表示される項目
- 入力方法radioの切替→Apply→Read、および元の値への復元

不審点があればページidと該当する行ラベルを添えて共有してほしい。実GUIでの54ページ全体、アクセラレータキー、ページ順序は未確認であり、Docker試験結果とは区別する。

### タブ構造への追補(2026-10-06)

実機での起動・確認手順は上記と同一です。設定窓は6タブ＋シート内ツリー構造になりました。編集できるのは入力方法radioのみで、実操作行のRead／Apply／Discardを使用します。OK／キャンセル／ヘルプは再現用の装飾ボタン（未接続）です。

確認依頼に、最上位タブ6種（入力・変換／辞書・学習／校正支援／パレット／キー・ローマ字／電子辞典検索）の並び順がこのとおりか、を追加します。
