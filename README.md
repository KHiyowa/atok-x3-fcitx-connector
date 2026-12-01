# ATOK X3 Fcitx Connector

Kubuntu / Fcitx5向けに、ATOK X3の32bit LEを別プロセスのworkerから利用するconnectorである。
64bitのFcitx5 addon、32bit C worker、Qt6詳細viewer、純正GTK2設定／辞書GUIの橋渡しで構成する。

**これは試作であり、全体の安定性や再配布可能性を保証しない。**
利用者報告に基づく限定的な実環境確認はあるが、全機能・全設定・全入力経路の受入ではない。
通常storeでの本番利用とfresh storeの隔離検証を区別し、コンテナ内のbuild・CTest・CLI成功を
実GUIの成功とは扱わない。

## まず読む文書

| 文書 | 内容 |
|---|---|
| [`docs/current-spec.md`](docs/current-spec.md) | 現行機能、互換性維持範囲、安全境界、確認済み／未確認の要約 |
| [`docs/architecture.md`](docs/architecture.md) | 現在のプロセス構成、データフロー、状態所有 |
| [`docs/HANDOFF.md`](docs/HANDOFF.md) | 直近の引き継ぎと時系列の記録 |
| [`docs/backlog.md`](docs/backlog.md) | 未完了の残件（DETAIL-001／DETAIL-002／PROOFREAD-001等） |

## 概要

- Fcitx5 addonは64bit C++で、nonblocking IPC越しに32bit workerへ要求を送る。
  入力イベントループを止めず、DONEまでの直列queue、session・世代・古い応答の検査を行う。
- workerは32bit Cで、ATOK X3のLEを呼び出す。通常入力roleと、PropertyAux／DicUTの
  GUI roleを分離し、readonly辞典照会、peer UID、role別権限を検査する。
- 電子辞典処理は`worker_dictionary.c`として独立し、mainのstatic状態やtransportへ直接触れない。
- 詳細表示は別プロセスのQt6 viewerで行う。viewerはJSONを`parse`→`prepare`→`apply`の順に
  全体検証してから表示し、同音語用例・電子辞典・校正解説を`detail`／`explain` scopeで扱う。
- 純正GTK2 PropertyAux／DicUTは`AuxService`経由で起動し、native settings／native DicUT roleを
  専用argvとprivate storeに限定する。

## 対応範囲

現行の詳細は[`docs/current-spec.md`](docs/current-spec.md)を参照する。要点だけを示す。

| 領域 | 現行の範囲 |
|---|---|
| 入力・キー | 通常入力をactiveにできるcontextは同時に1つ。context切替は安全なidle後の直列handoffで、2 contextの同時多重化はしない。worker／IPCは最大16 session（通常・GUI・DicUT role）を扱う。KEY/LOOKUP、候補一覧・クリック・ページ移動、部分確定、inline preedit、reset。ATOK設定の候補選択キーが「英字」の場合、現在pageの候補表示ラベルをA/S/D/F/G/H/J/K/Lにする。変換／無変換キーは各4択の独立設定で配送を制御する。固定End横取りは廃止し、ATOKのSHOW/PAGE/HIDE通知を使う。 |
| 予測・校正 | schema 2の候補集合（1..8件、単一もcount=1）をFcitx標準候補窓へ表示し、候補クリックはATOK側の確定処理を使う。校正候補はkind=2で区別する。独自キー割当は追加しない。 |
| 詳細表示 | 同音語用例、電子辞典本文・検索・リンク参照、校正解説、音声、タブ、KWin/LayerShell配置。 |
| 設定・辞書GUI | インストール済みGTK2設定GUIとDicUTを隔離環境で確認。全設定項目の解放ではない。 |
| 入力文字種 | Fcitx設定のかな配列指定（空欄時は標準jp(kana)）を利用する。ATOKの入力方法設定とは別で、キー操作による一時変更の常時追跡は対象外。 |
| ヘルプ | 新規stageは`/usr/share/doc/atokx3`のみ。既存`/opt/atokx3/doc`は変更しない。 |

現行でも残る主な制約:

- 通常storeで本番利用した実績がある。製品設定・ユーザー辞書に関わるため、隔離fresh storeでの
  検証とは区別し、未確認の設定・入力を試す際はデータ保護に注意する。
- 同時にactiveな複数input contextの並行入力は対象外。直列handoffはEngine合成試験で確認済みだが、実GUIでのcontext切替は未確認。
- 複数候補の表示・クリックはEngine試験（2件）とprotocolの1..8件範囲で確認済みだが、実LE・実GUIでの複数候補受入は未確認。
- 候補ラベルでは通常入力roleの固定GetProperty要求だけ、検証済み設定profileを読み「数字／英字」を返す。LE同期AUX読取りを通さず、不在・読取失敗・未知値は数字にする。カスタム選択キー配列は読み取らないため、既定の英字列と異なる配列では画面表示と実際のキー操作が一致しない可能性がある。予測候補にはラベルを付けない。malformed AUX_REPLY等の機能内エラーは数字へfallbackするが、共通socket/transport timeout・破損は従来fail-closedで入力を停止し得る。実GUIは未検証。
- 汎用reset、長時間安定性、全設定項目、全キー再割当は未完了または対象外。
- KWin/LayerShell横配置は、layer-shell非対応環境で通常windowへ自動的に切り替える保証がない。
- 候補一覧表示前の同音語用例（DETAIL-001）、校正支援の長文解説（PROOFREAD-001）は未完了。
- `detail_engine_audio_navigation`の過去のASan flake（DETAIL-002）はbacklogで解決済み。
- 旧IPC schema、旧viewerのscopeなし形式は互換維持のため残しており、廃止時期は未決定。

### Shift+Enter／Ctrl+Enterがアプリへ届かない場合

未確定文字列がない状態でShift+Enter／Ctrl+Enterがチャットや電卓の改行として届かない場合、
ATOKのキー割付でコマンド「文字未入力時に推測変換確定」に標準で両キーが割り当てられていることが原因になり得る。
ATOKのキー割付設定でこのコマンドからShift+Enter／Ctrl+Enterの割当を外すと、両キーはATOKに消費されずアプリへ渡る
（実環境で確認済み）。設定画面の具体的なメニュー名・階層は環境により異なるため、ここでは確定した名称を記載しない。

## リポジトリ構成

- `src/host/`: 実環境向けの32bit Cアダプター。LE session、候補・preedit・AUX cache。
- `src/worker/`, `src/ipc/`: 32bit worker、IPC framing、電子辞典、設定・保存policy。
- `src/fcitx5/`: 64bit C++ addon。Engine、AsyncClient、AuxService、DetailBridge、native worker。
- `src/detail/`: Qt6詳細viewer。`detail_message`のparse、HTML準備、scope・音声・配置。
- `src/propertyaux/`: GTK2 PropertyAux／DicUTのlauncher／shim。
- `tests/unit/`, `tests/fcitx5/`, `tests/ipc/`, `tests/probe/`, `tests/package/`: 各層の試験。
- `tools/docker/`, `tools/package/`, `tools/probe/`, `tools/gui/`: Docker回帰、stage／install、診断。
- `docs/`: 現行仕様、architecture、専門protocol、設定実測、証跡、履歴。
- `docs/history/`: 文書整理前のREADMEとarchitectureの全文。

**ATOKバイナリ、辞書、製品設定、ユーザーデータ、配布アーカイブ、同梱IIIMF
ソース／ヘッダは収録していない。** 逆アセンブル全文とシンボル表も未収録である。
必要な資産は利用者が別途用意し、リポジトリ外の読み取り専用領域に置く。

## 導入・ビルド

動作要件はLinux 5.4以上である。「情報ウインドウ(同音語用例・電子辞典・校正支援)」には、
glibc 2.39以上と`pidfd_spawn`およびpidfd関連操作が実際に利用できることも必要となる。
これらが利用できない場合は情報ウインドウのみ無効となるが、この理由だけでATOKの導入や
通常の文字入力を拒否・停止しない。

ホストへのパッケージ導入、Fcitx設定・環境変数・自動起動の変更は行わない。
Docker中心の開発と隔離検証の手順は[`docs/docker-testing.md`](docs/docker-testing.md)を参照する。

### DockerでのCLI回帰

Linux x86_64、Docker Engineへのアクセス、host UID=1000、展開済みの外部資産が必要である。

```sh
export ATOK_EXTERNAL_DIR='/absolute/path/to/investigation'
sh tools/docker/check.sh
```

初回はネットワークを使って開発イメージを取得・buildする。実LE試験コンテナは
network無効、read-only rootfs、製品mount読取専用、capability削除、UID 1000、fresh storeを維持する。
ホストのDocker socketを持つ開発コンテナはsandboxではないため、信頼するコードだけを実行する。

### Fcitx5 addonと実LEのheadless試験

```sh
export ATOK_EXTERNAL_DIR='/absolute/path/to/investigation'
sh tools/docker/check-fcitx5.sh
sh tools/docker/check-fcitx5-real.sh
```

詳細は[`docs/fcitx5-prototype.md`](docs/fcitx5-prototype.md)を参照する。

### ローカルbuild（既存のGCC multilib環境がある場合）

依存物の自動取得はしない。IIIMF ABIヘッダは外部ソースtreeから参照する。

```sh
export IIIMF_SOURCE_DIR=/absolute/external/iiimf/trunk
make test
```

実LE試験には、これまでの調査と同じ展開済みtreeをリポジトリ外に用意する。

```sh
export ATOK_EXTERNAL_DIR=/absolute/external/investigation
# root/opt/atokx3, root/etc/opt/atokx3, root/usr/lib/iiim/le/atokx3,
# update/opt/atokx3/lib/server, source/trunk が必要。
export IIIMF_SOURCE_DIR="$ATOK_EXTERNAL_DIR/source/trunk"
make probe
make check-probe
make worker
make check-ipc
```

Dockerの既存`python:3.11-slim`イメージとホストの`/lib32`, `/usr/lib32`を使う。
runtimeライブラリのコピー先は外部treeの`connector-runtime/`、永続試験データは
`connector-stores/`に置く。`ATOK_RUNTIME_DIR`で別のリポジトリ外ディレクトリを指定できる。
`make check-ipc`はhost UID=1000を要求し、private Unix socket用の一時ディレクトリを
`/tmp/opencode/`に作成する。workerを実ホームの設定／辞書へ接続しないこと。

### stage・installer

```sh
sh tools/package/build-installer-bundle.sh
python3 tools/package/install_system.py --assets-root "<external parent>" \
    --with-gtk2 --propertyaux-bridge build/installer-propertyaux
```

`install_system.py`は既定でdry-runであり、`--apply`は利用者の明示承認なしに実行しない。
ホストやVMのrootへ適用しない。詳細、依存、rollback、隔離コンテナでの実install確認は
[`docs/vm-install-test.md`](docs/vm-install-test.md)を参照する。

## 試験

現在の確認済み範囲は[`docs/current-spec.md`](docs/current-spec.md) §5にまとめる。
2026-11-05時点の固定結果は次のとおり。

- Engine段階: Debug 228/228 PASS。ASan/UBSan 227/228 PASSで、唯一の失敗は既存flake DETAIL-002。
- viewer段階: Debug／ASan各228/228 PASS。
- worker C32: readonly FOP全件、native store、`make test`、worker buildが成功。
- parent worker固定ソース: readonly FOP全件、native store、`make test`（非PIE）、help 22件が成功。
- parent worker実CLI: `make probe check-ipc check-probe`がEXIT 0。選択23例、probe 24例、AUX 14例、
  反復20回、2 session、権限・保存の検査が成功。唯一のSKIPは外部`connector-stores`不在／
  読取専用によるbaselineと同じ「unattested bind-store case」。
- production addon/viewer: `BUILD_TESTING=OFF`、Debug、LayerShell・KWin placement ONでbuild成功。

既知の未確認・未修正:

- 利用者報告による限定的な実GUI確認はあるが、native Wayland／XWayland別、全設定・全機能、
  長時間安定性は未確認。
- worker補助ASanの2 fixture（`test_electronic_order`／`test_audio_chunks`）はリンク未解決で未実施。
- working-tree auditの最新結果は947 PASS。既存5ファイルUnapprovedは解消済み。
- `detail_engine_audio_navigation`の過去のASan flake（DETAIL-002）はbacklogで解決済み。
- 実ホーム、全設定項目、長時間安定性、全キー再割当は未確認。

証跡は[`docs/evidence/REPORT.md`](docs/evidence/REPORT.md)へ追記し、保存済みの記録を上書きしない。
対応関係は[`docs/evidence/README.md`](docs/evidence/README.md)を参照する。

## 参照先

- 現行仕様: [`docs/current-spec.md`](docs/current-spec.md)
- 構成と状態所有: [`docs/architecture.md`](docs/architecture.md)
- 直近の引き継ぎ: [`docs/HANDOFF.md`](docs/HANDOFF.md)
- IPC v3: [`docs/ipc-v1.md`](docs/ipc-v1.md)
- 詳細viewer protocol: [`docs/detail-viewer-protocol.md`](docs/detail-viewer-protocol.md)
- 設定の実測範囲: [`docs/settings-coverage.md`](docs/settings-coverage.md)
- 電子辞典・同音語の設計: [`docs/electronic-dictionary-popup-design.md`](docs/electronic-dictionary-popup-design.md)
- 実機受入: [`docs/detail-window-desktop-test.md`](docs/detail-window-desktop-test.md)、
  [`docs/window-actions-desktop-test.md`](docs/window-actions-desktop-test.md)、
  [`docs/character-type-desktop-test.md`](docs/character-type-desktop-test.md)、
  [`docs/key-routing-desktop-test.md`](docs/key-routing-desktop-test.md)
- PropertyAux: [`docs/propertyaux-runtime.md`](docs/propertyaux-runtime.md)
- DicUT: [`docs/dicut-runtime.md`](docs/dicut-runtime.md)
- かな配列: [`docs/fcitx-kana-config.md`](docs/fcitx-kana-config.md)
- Docker回帰: [`docs/docker-testing.md`](docs/docker-testing.md)
- 証跡: [`docs/evidence/REPORT.md`](docs/evidence/REPORT.md)
- 文書整理前の履歴: [`docs/history/README.md`](docs/history/README.md)

## ライセンス

公開ライセンスはまだ指定していない。外部IIIMFソースを将来同梱する場合は、
そのライセンスと通知義務を別途確認する。ATOK資産は今後も同梱しない。
