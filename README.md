# ATOK X3 Fcitx Connector

「ATOK X3 for Linux」を現代の Linux（Kubuntu 26.04・26.10 の Fcitx5 環境）で使うための非公式 Fcitx5 コネクタです。

> **重要なお知らせ**
>
> - **本ソフトウェアは試作品です。** 全体の安定性、すべての機能・設定・アプリケーション環境での動作、および再配布可能性は保証されません。
> - **製品資産は同梱していません。** ATOK X3 のプログラム本体、辞書、設定ファイル、ユーザーデータ、アップデータ、IIIMF のソース／ヘッダなどはこのリポジトリに一切含まれていません。利用者自身が用意した正規の製品資産（`ATOKX3/` および `atokx3up2/`）をリポジトリの外側に配置して利用します。
> - **ユーザーデータの保護に注意してください。** 通常利用では製品設定やユーザー辞書を扱うため、導入や未確認の設定を試す際は事前のバックアップをおすすめします。

---

## できること（主な機能）

### 日本語入力・変換

- ローマ字入力・かな入力（インライン未確定表示）、変換・部分確定、候補一覧の表示・ページ移動・候補クリックによる選択ができます。
- ATOK 本体の設定「候補選択キー」が「数字」または「英字」の場合、候補一覧のラベル表示が設定に合わせて切り替わります（「英字」の場合は現在ページの候補に `A/S/D/F/G/H/J/K/L` を表示）。
- ATOK の入力文字種（ひらがな・全角カタカナ・半角カタカナ・全角英数・半角英数）に合わせて入力状態が連動します。

### 省入力（予測）候補・校正候補

- ATOK が提示する推測変換（省入力）候補や校正支援の訂正候補を Fcitx5 の候補ウィンドウに表示し、クリック等で選択・確定できます。

### 情報ウィンドウ（同音語用例・電子辞典・校正解説）

- 変換中に専用の情報ウィンドウで以下の内容を確認できます。
  - **同音語用例**の表示
  - **電子辞典**の本文表示、辞典内リンク参照（大辞林の分類リンク等を含む最大 4 語の連鎖参照、`Home` キーによる元の語への復帰）、音声のクリック再生
  - **校正支援**の解説表示
- 情報ウィンドウ内で選択した文字列を明示的な操作で確定挿入できます。
- KDE Plasma（KWin）の Wayland セッションでは、候補ウィンドウやカーソル付近への自動隣接配置に対応しています（`classicui` / `kimpanel` の両方）。

### ATOK 純正ツールの起動（Fcitx5 メニューから利用）

システムトレイ等の Fcitx5 メニューから、以下の純正ツールやヘルプを起動できます。

- **ATOKプロパティ（設定）**: 純正の設定画面から設定の閲覧・保存を行えます（対応範囲については後述の制限事項を参照）。
- **ATOK辞書ユーティリティ**: 純正の辞書ユーティリティを起動して辞書の登録・確認を行えます。
- **ATOKヘルプ**: 製品の HTML ヘルプをブラウザで開けます。

### Fcitx5 側のカスタマイズ設定

Fcitx5 設定ツールの「ATOK X3」設定画面から、以下のコネクタ独自設定を変更できます。

- **かな配列のカスタマイズ**: ATOK が「カナ漢」モードのときに使用する XKB かな配列ファイル（絶対パス）を指定できます（空欄時は標準の `jp(kana)`）。US キーボード向けの Mac かな配列互換サンプル [`data/kana-us-mac.xkb`](data/kana-us-mac.xkb) を同梱しています。作成・設定方法の詳細は [`docs/fcitx-kana-config.md`](docs/fcitx-kana-config.md) を参照してください。
- **変換／無変換キーの動作設定**: 「変換」「無変換」キーそれぞれについて、以下の 4 択から独立に設定できます。
  1. **常に ATOK を優先**（既定）
  2. **未確定なしは Fcitx／ありは ATOK**
  3. **未確定なしは Fcitx／ありは消費**
  4. **常に Fcitx を優先**

---

## 動作環境と事前に用意するもの

### システム要件

- **アーキテクチャ**: amd64 元バイナリがi386のため、arm64環境ではそのままでは動きません。
- **Fcitx5**: 5.1.19 以降
- **情報ウィンドウの要件**: 同音語用例・電子辞典・校正支援の表示には Linux カーネル 5.4 以上、 glibc 2.39 以上と `pidfd_spawn` 系の機能が必要です。利用できない環境では情報ウィンドウのみ無効になりますが、通常の文字入力は使用できます。
- **情報ウィンドウのカーソル位置配置**: KDE Plasma / KWin（Wayland）環境を前提としています。

対象OSはKubuntu 26.04 および 26.10（amd64）で開発しています。他のディストリビューションでの確認は行っていませんが、依存関係を満たすKDE環境であればおそらく動きます。なお、情報ウィンドウを使わない場合は、KDE環境以外でも動くはずです。

### 事前に用意するもの

- **正規の ATOK X3 製品資産**: 展開済みの本体ディレクトリ `ATOKX3/` およびアップデートモジュール `atokx3up2/`。原則としてこのリポジトリの親ディレクトリに配置します（別の場所を使う場合は環境変数 `ATOK_ASSETS_ROOT` で指定）。資産は読み取り専用のまま扱われ、リポジトリ内にはコピーされません。
- **Docker**: コネクタやツールのビルドに使用します（ビルド作業は UID 1000 の一般ユーザーでの実行を想定）。
- **ネットワーク接続**: ビルド用 Docker イメージの作成時、ホストへの依存パッケージ導入時、および旧 `libpangox-1.0.so.0` の取得時に必要です。

---

## 使い始め方（Kubuntu 26.04・26.10 向け）

手順の詳細は [`docs/kubuntu-2604-install.md`](docs/kubuntu-2604-install.md) にもまとめています。

### Step 1: ディレクトリ配置

リポジトリの親ディレクトリ直下に、`ATOKX3/` と `atokx3up2/` を並べて配置します。

```text
<作業用親ディレクトリ>/
├── ATOKX3/
├── atokx3up2/
└── atok-x3-fcitx-connector/
```

以降のコマンドは `atok-x3-fcitx-connector` ディレクトリ内で実行します。

### Step 2: ビルド用 Docker イメージを準備する

ご利用の OS バージョンに合わせて、Docker イメージを作成します（イメージ作成時のみネットワークを使用します）。

#### Kubuntu 26.04 の場合

```sh
docker build --build-arg BASE_IMAGE=ubuntu:26.04 \
  -t atok-x3-test:2604 tools/docker
docker build --build-arg BASE_IMAGE=ubuntu:26.04 \
  -t atok-x3-fcitx5:resolute tools/docker/fcitx5
docker build --build-arg BASE_IMAGE=atok-x3-fcitx5:resolute \
  -f tools/docker/Dockerfile.detail --target passive-development \
  -t atok-x3-fcitx5:detail-layer-qt6 tools/docker
```

#### Kubuntu 26.10 の場合

```sh
docker build --build-arg BASE_IMAGE=ubuntu:26.10 \
  -t atok-x3-test:2610 tools/docker
docker build --build-arg BASE_IMAGE=ubuntu:26.10 \
  -t atok-x3-fcitx5:2610 tools/docker/fcitx5
docker build --build-arg BASE_IMAGE=atok-x3-fcitx5:2610 \
  -f tools/docker/Dockerfile.detail --target passive-development \
  -t atok-x3-fcitx5:detail-layer-qt6-2610 tools/docker
```

> 情報ウィンドウの LayerShell / KWin 配置を使わない下位プロファイル用のイメージ構成については、[`docs/kubuntu-2604-install.md`](docs/kubuntu-2604-install.md) の「Docker イメージの準備」を参照してください。

### Step 3: 導入内容を事前確認する（dry-run）

システムへ何も書き込まずに、導入されるパッケージ・Docker イメージ・配置手順を確認します。

```sh
sh tools/package/install-kubuntu-2604.sh --plan
```

### Step 4: インストールを実行する

内容を確認したら、インストールを実行します。既定では情報ウィンドウ・LayerShellQt・KWin 隣接配置のすべてが有効になります。

```sh
sudo sh tools/package/install-kubuntu-2604.sh --apply
```

- 情報ウィンドウが不要な場合は `--without-detail-viewer` を指定できます（その他のビルドオプションは [`docs/kubuntu-2604-install.md`](docs/kubuntu-2604-install.md) を参照）。
- 実行開始時と、書き込み一覧（dry-run）の表示後の **2 回**、確認プロンプトが表示されます。
- インストーラは Fcitx5 の入力メソッド選択、`~/.config/fcitx5`、ユーザー辞書、自動起動設定、環境変数を自動で変更しません。
- オプションや導入パッケージの詳細は [`docs/kubuntu-2604-install.md`](docs/kubuntu-2604-install.md) を参照してください。

### Step 5: Fcitx5 に「ATOK X3」を追加して使い始める

1. KDE システム設定 → キーボード → 仮想キーボード から Fcitx 5 を選択します。
2. Fcitx5 設定ツール（`fcitx5-config-qt`）を開き、入力メソッドの一覧に「ATOK X3」を追加します。
3. デスクトップへ再ログインします。
4. 必要に応じて「ATOK X3」の設定画面からかな配列や変換／無変換キーの設定を行います。
5. システムトレイの Fcitx5 メニューから「ATOKプロパティ（設定）」「ATOK辞書ユーティリティ」「ATOKヘルプ」を利用できます。

### アンインストール（元に戻す）

システムへ配置したファイルを削除したい場合は、まず削除予定一覧を確認してから適用します。

```sh
sudo python3 tools/package/install_system.py --uninstall
sudo python3 tools/package/install_system.py --uninstall --apply
```

ユーザー辞書や Fcitx5 の個人設定は保持されます。導入時に追加した apt パッケージや `/legacy`（旧 PangoX）の削除方法については [`docs/kubuntu-2604-install.md`](docs/kubuntu-2604-install.md) を参照してください。

---

## 使うときのヒント

- **`Shift+Enter` / `Ctrl+Enter` がアプリへ届かない場合**
  未確定文字列がない状態でチャットや電卓の改行として入力できない場合、ATOK のキー割付で「文字未入力時に推測変換確定」に標準で両キーが割り当てられていることが原因になり得ます。ATOK のキー割付設定から両キーの割当を外すと、ATOK に消費されずアプリへ渡るようになります（実環境で確認済み）。
- **ステータス領域に「ATOK: 入力を保護中 — Escapeで手動復旧」と表示された場合**
  辞典参照等で入力状態の復元が確認できなかった際の保護状態です。安全のため自動で Escape キーは送信されないため、手動で `Escape` キーを押して復旧してください。

---

## 現時点でできないこと・既知の制限事項

### 対応環境・インストールの制限

- 本コネクタは試作品であり、長時間安定性や、native Wayland / XWayland 上のあらゆるアプリケーションでの網羅的な動作は検証・保証されていません。
- 案内している導入手順は Kubuntu 26.04・26.10（amd64）向けです。他ディストリビューションや別バージョンでの互換性は保証しません。
- 既にインストール済みの状態からの上書きアップグレードには対応していません。更新する場合は先にアンインストールを行ってください。
- インストールされた状態でのディストリビューションのメジャーアップグレードには対応していません。アンインストールしてからディストリビューションをアップグレードし、再ビルドしてインストールしてください。

### 入力・変換の制限

- **複数入力欄の同時並行入力（マルチコンテキスト同時入力）は非対応**: 同時にアクティブにできる入力コンテキストは 1 つです。
- **カスタム候補選択キー配列は非対応**: ATOK の候補選択キー設定の読み取りは標準の「数字」と「英字（A〜L）」のみを想定しています。独自のカスタム選択キー配列を設定している場合、画面表示と実際のキー操作が一致しない可能性があります。また、予測候補には選択ラベルが付きません。
- キー操作による入力文字種の一時変更の常時追跡、汎用的なリセット処理、全キーの再割当は未完了または対象外です。
- 通信異常やタイムアウトなどの致命的な障害が発生した場合、安全のため入力が停止する場合があります。

### 情報ウィンドウ（同音語用例・電子辞典・校正解説）の制限

- **校正支援の長文解説の取得は未完了**です（残件 `PROOFREAD-001`）。
- **情報ウィンドウの表示・自動隣接配置は KDE KWin（Wayland）が前提**: 非フォーカス表示に `zwlr_layer_shell_v1`、候補窓・カーソル付近への隣接配置に KWin 連携を利用しています。GNOME / Mutter など layer-shell 非対応の Wayland コンポジターや、XWayland アプリでの候補窓横配置は対象外です。
- 辞典内リンクの連鎖参照は同一の起点語から最大 4 語までです。リンク先を新たな起点にした連鎖や、閉じた過去ページの再開には対応していません。
- 安定性保護のため表示件数・文字数・音声サイズにコネクタ独自の上限があります（例: 同音語グループは 21 件以上で表示を抑止）。

### ATOK 設定（プロパティ）・純正ツールの制限

- 純正設定画面からの全設定項目の保存・反映が検証されているわけではありません。一部のビットマスク系設定では、設定画面でまとめて保存（OK）した際に未対応項目が既定値で上書きされる可能性があります（実測範囲の詳細は [`docs/settings-coverage.md`](docs/settings-coverage.md) を参照）。
- 候補ウィンドウの外観などフロントエンド専用の設定は Fcitx5 側には反映されません。候補ウィンドウのサイズは、Fcitx 5の設定→アドオンタブ→クラシックユーザインターフェイス で変更できます。
- ATOK パレット・文字パレット・クリックパレットは実装されていません。
- Snap でインストールされたアプリケーションにフォーカスがあるときは、「ATOKプロパティ（設定）」および「ATOK辞書ユーティリティ」が開かない場合があります（Snap のサンドボックスによる制約と思われますが、いまひとつ再現性がなく、現時点では未調査です）。

---

## 開発者向け情報・詳細ドキュメント

内部設計、ビルド／テスト手順、プロトコル仕様、調査記録などは `docs/` 配下にまとまっています。

- 現行仕様: [`docs/current-spec.md`](docs/current-spec.md)
- プロセス構成・状態所有: [`docs/architecture.md`](docs/architecture.md)
- 直近の引き継ぎ: [`docs/HANDOFF.md`](docs/HANDOFF.md)
- 未完了の残件: [`docs/backlog.md`](docs/backlog.md)
- Kubuntu 26.04 / 26.10 インストール詳細: [`docs/kubuntu-2604-install.md`](docs/kubuntu-2604-install.md)
- Fcitx かな配列設定: [`docs/fcitx-kana-config.md`](docs/fcitx-kana-config.md)
- 設定カバレッジ実測: [`docs/settings-coverage.md`](docs/settings-coverage.md)
- Docker での開発・回帰テスト: [`docs/docker-testing.md`](docs/docker-testing.md)
- IPC 仕様: [`docs/ipc-v1.md`](docs/ipc-v1.md)
- 詳細ビューア通信: [`docs/detail-viewer-protocol.md`](docs/detail-viewer-protocol.md)
- 証跡: [`docs/evidence/REPORT.md`](docs/evidence/REPORT.md)
- 文書整理前の履歴: [`docs/history/README.md`](docs/history/README.md)

---

## ライセンス

公開ライセンスはまだ指定していません。外部 IIIMF ソースを将来同梱する場合は、そのライセンスと通知義務を別途確認します。ATOK 資産は今後も同梱しません。
