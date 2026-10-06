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
- Wayland／XWaylandの実GUI設定操作は未検証。カナ設定時の実入力keymapも未確認。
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
   カナ入力のキー挙動は別試験として記録し、未対応keymapの問題と保存成功を区別する。
7. 元値へ変更→Apply→Readで復元してから同じアプリでローマ字変換・確定を確認する。
8. Qtを閉じ、専用trialを停止。fresh tmpfsは破棄される。通常環境の復元は既存手順どおり。

管理要求の間はキーを消費して拒否する（キューへ溜めず、再送しない）。保存中は入力しない。
UIのDiscardは未送信draftの破棄だけ。Save開始後の失敗は状態不明であり、未保存とは言わない。
明示Readで再同期する。管理peerの再接続はRead時だけ、Applyは自動再送しない。
worker／addon自体が終了した場合は新規trialが必要。

共有してほしい情報: Qt/PyQt/Fcitx版、Wayland/XWayland・アプリ名、初期値／変更後Read値／
復元Read値、設定後の入力・確定先、trialのworker/fcitx log。実データは含めない。

## 実装境界

`tools/settings/qt_settings.py` はschemaとbackend snapshotをsection/key・enumで照合し、
共通comboを生成する。original／draftを分離、通信はQThreadで直列、二重Applyは禁止。
同一section/keyの別ProfItemは自動結合せず、aliasを持つ項目のpolicy書込みを拒否する。
`src/fcitx5/settings_broker.*` はsame-UID管理peerを一つだけ扱い、types8/9のみを仲介。
キー要求と同じAsyncClientへ送る。broker自体は製品に接続せず、追加workerを起動しない。
詳細は `settings-schema-v1.md`、`settings-protocol.md` とREPORTを参照。
