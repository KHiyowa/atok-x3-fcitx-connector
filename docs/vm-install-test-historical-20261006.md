# Historical proposal: Kubuntu VM test (2026-10-06 snapshot; not current instructions)

This file is preserved only to retain the earlier proposal. It describes an obsolete Qt settings
window and earlier worker behavior. Do not execute it or treat it as current readiness evidence;
see [`vm-install-test.md`](vm-install-test.md) for current status and gates.

> This is an earlier proposed plan, not an authorization to run a system install. Current-main
> native worker/store integration and GUI client readiness are pending; do not use this plan as
> evidence of current installability. For this port task only synthetic disposable-root tests ran.

目的は「Docker内の試験」ではなく、実際に配置されたaddon・native worker・設定窓を通常ユーザーで使えるか確認すること。
普段使う実機や既存のATOK辞書は対象にしない。1.0.0 tagもこの確認後に作る。

## 1. VMと準備

- 既定のbuild imageと合わせ、まずKubuntu 26.04 amd64を使用する。Fcitx5は5.1.19以降が必要。
- VMへソースと利用者所有の `ATOKX3/`, `atokx3up2/` を持ち込む。製品資産はGitへ追加しない。
- READMEの依存パッケージ案をそのreleaseで確認し、必要なものだけ手動で導入する。
- Fcitxの既存profile、OS/Fcitx/Qtの版、Wayland/X11 sessionを記録する。
- インストール前にVM snapshotを保存する。既存IMEは代替入力用に残す。
- VM内でDocker buildとbundle buildを行う。既定build controllerはUID1000が必要だが、導入後のworkerは実UIDに対応する。

```sh
docker build -t atok-x3-test:bookworm tools/docker
docker build -t atok-x3-fcitx5:26.04 tools/docker/fcitx5
sh tools/package/build-installer-bundle.sh
make check-install
make check-native-worker
python3 tools/package/install_system.py
```

期待結果: dry-runで衝突がなく、予定配置先だけが表示される。build/CLI試験成功はGUI成功とは扱わない。

## 2. VMへの配置

FcitxとATOK設定窓を終了させた状態で、VM内だけで実行する。

```sh
sudo python3 tools/package/install_system.py --apply
```

依存不足の場合はその場で中止し、正しい32bit依存を確認する。`libnsl.so.1`等を名前だけのsymlinkで代用しない。
installerはAPT、IIIMF、Fcitx profile、環境変数、自動起動を変更しない。
Fcitxを再起動後、設定画面でATOKを手動で追加・選択する。

## 3. 手動確認と共有してほしい結果

| 確認 | 期待結果 |
|---|---|
| 通常ユーザーでローマ字入力→変換→確定 | 日本語が一度だけ確定する |
| ATOKメニューから設定窓を開く | PyQt6窓が開き、入力方式を読める |
| ローマ字→かな→ローマ字 | 表示と物理キーの変換が切り替わる |
| Fcitx再起動／ログアウト後の再ログイン | 選択した入力方式が復元される |
| 起動直後の入力・reset・focus往復 | 離脱前の古いキーが後から混入しない |
| 候補・文節移動・Backspace・Esc・Enter | 消去・取消し・確定が正しい |
| 同一アプリの別入力欄、別アプリへの往復 | 制限や入力不能がないかを記録する |
| native WaylandとXWayland | 各経路を別々に確認する |

単一context制限はまだ残る。別入力欄で素通りする場合は既知制限として記録し、1.0.0の範囲判断へ戻す。
各caseのアプリ名・版・入力経路・期待と実際の結果、およびFcitx/workerのログを共有する。
学習/設定は `$XDG_DATA_HOME/atokx3/le-store`（未指定なら`~/.local/share/atokx3/le-store`）にだけ作成される。
`/var/lib/iiim`や既存の辞書へ接続しない。試験dataを製品由来のままGitへ追加しない。

## 4. 撤去と再導入

Fcitx profileのATOKを手動で外し、Fcitxと設定窓を停止してから実行する。

```sh
python3 tools/package/install_system.py --uninstall
sudo python3 tools/package/install_system.py --uninstall --apply
```

期待結果: manifestにある未変更のファイルだけが削除され、無関係なファイル・Fcitx profile・ユーザーdataは残る。
配置ファイルを編集／置換していたら削除前に拒否する。検査を無効化せず、変更内容を確認して対応する。
directoryは空の場合だけ削除し、再帰削除しない。旧format1 manifestには自動撤去を行わない。

同じinstallerを再適用して起動し、設定と学習dataが残ることも確認する。in-place upgradeは行わず、停止→撤去→再導入を使う。
問題が解決できなければVM snapshotへ戻す。全結果を見て1.0.0にし、その後に実機へ導入する。
