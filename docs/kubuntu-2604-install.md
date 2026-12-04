# Kubuntu 26.04 / 26.10 向けインストール手順

対象は Kubuntu / Ubuntu 26.04（resolute）および 26.10 の amd64 です。32bit の製品 LE と
GTK2 PropertyAux を動かすため、i386 multiarch と、26.04 の通常パッケージから
削除された旧 `libpangox-1.0.so.0` を別途用意します。

この文書は `tools/package/install-kubuntu-2604.sh` の専用説明です。リポジトリ
共通の README とは別に、26.04 固有の依存、確認手順、制限をまとめています。

`--apply` の既定プロファイルは、Qt6 詳細ビューア、LayerShellQt、KWin 隣接配置の
3 つをすべて有効にします。Kubuntu / Ubuntu の KWin Wayland セッションを想定した
既定値です。viewer だけ、または layer-shell までに留めたい場合や、KWin 以外の
compositor を使う場合は、後述の下位プロファイル選択か明示的な opt-out を使います。

## 前提

- 製品資産 `ATOKX3/` と `atokx3up2/` はリポジトリの外にあります。既定では
  リポジトリの親ディレクトリを使います。別の場所なら
  `ATOK_ASSETS_ROOT=/absolute/parent` を指定します。
- 資産は読み取り専用のまま扱います。コピー、上書き、リポジトリへの stage は
  行いません。
- `--apply` は root で実行します。Docker の bundle build は
  `build-installer-bundle.sh` の前提に合わせて UID 1000 の利用者で実行します。
  `sudo sh ... --apply` なら `SUDO_USER` を使います。直接 root で実行する場合は
  `ATOK_BUILD_USER=<UID 1000 の利用者>` を指定してください。`ATOK_ASSETS_ROOT` や
  `ATOK_BUNDLE_BUILD_DIR` を sudo 経由で渡す場合は `sudo -E` を使うか、
  `sudo env ATOK_ASSETS_ROOT=... sh ...` のように明示してください。
- Docker と、既存の build 用イメージが必要です。既定プロファイルは worker と
  layer/KWin イメージを検査します。layer/KWin イメージは addon イメージを親に
  build し、viewer を含みます。viewer のみの下位プロファイルでは worker と
  detail viewer イメージを使います。新規環境では下記の
  「Docker イメージの準備」を先に実行してください。`--plan` は Docker を
  起動しません。
- build 出力先は未存在の新しいディレクトリでなければなりません。既存の
  build 出力を再利用・上書きしません。既定は
  `<repository>/build/kubuntu-2604-install` です。別の場所を使う場合は
  `ATOK_BUNDLE_BUILD_DIR` に未存在の絶対パスを指定してください。
- 正規化して重複を拒否する対象は製品2ディレクトリ
  `ATOKX3/` と `atokx3up2/` だけです。両ディレクトリの外側で、資産親
  ディレクトリ内の別名 build 出力は許可されます。
- apt と `archive.debian.org` からの取得にはネットワークが必要です。

## 確認だけ行う

最初に必ず読み取り専用の plan を確認します。

```sh
sh tools/package/install-kubuntu-2604.sh --plan
```

`--plan` は apt、curl、Docker、ldconfig、`install_system.py` のいずれも実行せず、
ファイルを書きません。次を表示します。

- ホストの OS / アーキテクチャ、i386 の有効状態、32bit loader の有無
- 導入する 64bit / i386 パッケージ
- 旧 PangoX の取得元 URL、Debian ファイル名、固定 SHA256
- `/legacy`、`/etc/ld.so.conf.d/00-legacy-pangox.conf` の扱い
- 選択中の detail プロファイルと、layer-shell / KWin placement の
  compositor 前提
- bundle build と installer dry-run を含む作業順序

不明なオプションは拒否されます。

## 導入

plan を確認し、利用者の明示的な承認を得てから実行します。既定では Qt6 詳細
ビューア、LayerShellQt、KWin 隣接配置をすべて build / 導入します。

```sh
sudo sh tools/package/install-kubuntu-2604.sh --apply
```

下位プロファイルを明示する場合は次のオプションを使います。後から指定した
プロファイルが優先され、依存する下位構成は自動的に有効になります。

```sh
sudo sh tools/package/install-kubuntu-2604.sh --apply --with-detail-viewer
sudo sh tools/package/install-kubuntu-2604.sh --apply --with-layer-shell
sudo sh tools/package/install-kubuntu-2604.sh --apply --with-kwin-placement
```

- `--with-detail-viewer`: viewer のみ（layer-shell と KWin placement は無効）
- `--with-layer-shell`: viewer + LayerShellQt（KWin placement は無効）
- `--with-kwin-placement`: viewer + LayerShellQt + KWin placement（既定と同じ）

既定から一部だけ無効にする場合は、明示的な opt-out を使います。

```sh
sudo sh tools/package/install-kubuntu-2604.sh --apply --without-kwin-placement
sudo sh tools/package/install-kubuntu-2604.sh --apply --without-layer-shell
sudo sh tools/package/install-kubuntu-2604.sh --apply --without-detail-viewer
```

- `--without-kwin-placement`: viewer + layer-shell は残し、KWin placement だけ無効
- `--without-layer-shell`: viewer は残し、layer-shell と KWin placement を無効
- `--without-detail-viewer`: viewer と依存機能をすべて無効

環境変数も同じ意味です。3 つとも未設定なら 3 機能すべて有効（既定）です。
`ATOK_WITH_DETAIL_VIEWER=1` などは対応する `--with-*` と同じプロファイルを
選ぶため、単独で指定すると下位プロファイルになります。`=0` は対応する段階と
依存する上位段階を無効にします。環境変数よりコマンドラインの指定が優先されます。

layer-shell の実行時には `liblayershellqtinterface6`、KWin 配置には
Qt6 DBus runtime を使います。KWin 配置は KWin が公開する
`org.kde.KWin` DBus interface と、`zwlr_layer_shell_v1` を広告する
compositor を前提とします。

### 非対応 compositor での注意

既定の layer-shell viewer は、`zwlr_layer_shell_v1` を広告しない compositor や
`libLayerShellQtInterface.so.6` が解決できない環境では、安全側に倒れて詳細窓を
表示しません。xdg-toplevel への暗黙の fallback は行いません。また KWin 配置は
`org.kde.KWin` DBus interface が無いと機能しません。この場合も変換・候補窓など
ほかの機能を壊さず、詳細窓だけが表示されない状態になります。

KWin 以外の compositor や、layer-shell 非対応のセッションでは、次を使って
下位プロファイルにしてください。

```sh
sudo sh tools/package/install-kubuntu-2604.sh --apply --without-kwin-placement
sudo sh tools/package/install-kubuntu-2604.sh --apply --without-layer-shell
```

`--without-kwin-placement` は layer-shell 表示を維持し、`--without-layer-shell`
は通常の viewer 構成に戻します。どちらもビルド済み viewer のその他の機能は
維持します。

`--apply` は次の順で進みます。

1. amd64 の Kubuntu / Ubuntu 26.04 または 26.10、外部資産、UID 1000 の build 利用者、
   Docker アクセス、既存 `manifest.json` の不在を確認する。
2. 未存在の新規 build 出力先を検査する。既存ディレクトリは再利用しない。
3. 既存の `tools/package/build-installer-bundle.sh` で addon、native worker、
   PropertyAux bridge を build する。既定では Qt6 viewer / layer-shell /
   KWin placement も Docker 内で build する。ホストのパッケージや GUI 設定は
   変更しない。
4. i386 foreign architecture を必要なら有効にし、`apt-get update` の後、
   下記のパッケージだけを `--no-install-recommends` で導入する。
5. 旧 PangoX の Debian package を取得し、固定 SHA256 を照合する。
6. `/legacy` の専用 prefix と、ライブラリ本体・soname symlink の既存状態だけを
   検査してから、一致するものは再利用し、無いものだけを配置する。
   Debian package の `usr/share/doc` ツリーは配置しない。
7. `/etc/ld.so.conf.d/00-legacy-pangox.conf` を検査または作成し、`ldconfig`
   を実行する。layer-shell 有効時は `libLayerShellQtInterface.so.6` の解決も
   確認する。
8. `install_system.py` を `--apply` なしで実行し、書込み対象の dry-run を表示する。
9. 表示内容に対する二度目の明示確認の後だけ、`install_system.py --apply` を
   実行する。

`--apply` の開始時と dry-run 後の二回、端末上で確認を求めます。端末が無い
場合は中止します。`/var/lib/atokx3-fcitx/manifest.json` が既にある場合は、
上書きせずアップグレード未対応として停止します。

## 導入するパッケージ

64bit:

```text
fcitx5
fcitx5-config-qt
fcitx5-frontend-gtk3
fcitx5-frontend-gtk4
fcitx5-frontend-qt5
fcitx5-frontend-qt6
libqt6core6t64 libqt6gui6 libqt6widgets6 libqt6dbus6
liblayershellqtinterface6
qt6-qpa-plugins qt6-wayland
ffmpeg fonts-noto-cjk
ca-certificates curl
```

26.04 では設定ツールのパッケージ名は `fcitx5-config-qt` です。
`fcitx5-configtool` という名前のパッケージは 26.04 には存在しないため、
apt には渡しません。

i386:

```text
libc6:i386 libgtk2.0-0t64:i386 libpango-1.0-0:i386
libpangoxft-1.0-0:i386 libx11-6:i386 libglib2.0-0t64:i386
libstdc++6:i386 libgcc-s1:i386
```

Qt6 詳細ビューアは 64bit Qt6 Widgets、X11 / Wayland の QPA plugin、
日本語フォントを必要とします。辞典音声の再生には `ffmpeg` が提供する
`/usr/bin/ffplay` を使います。viewer を build しない場合も、これらの
runtime は 26.04 用の依存一式として導入対象に含めています。

## Docker イメージの準備

新規環境では、リポジトリのあるディレクトリで、導入先と同じ Ubuntu
リリースのイメージを作成します。build 用イメージの作成時だけ network を
使い、製品資産は含めません。`--apply` はイメージを自動 build せず、既存の
事前 build 済みイメージだけを使います。

既定プロファイルは viewer + layer-shell + KWin placement なので、build は
worker と layer/KWin イメージを使います。layer/KWin イメージは addon イメージを
親に build し、viewer を含みます。viewer のみの下位プロファイルでは、worker と
addon、detail viewer イメージを使います。`--plan` は 4 イメージの選択結果を
表示するため、利用するプロファイルに必要なイメージ名を事前に把握できます。

32bit worker と PropertyAux bridge の build には、以前の bookworm ではなく
Ubuntu 26.04 / 26.10 の worker/build イメージを使います。64bit addon、
viewer、layer/KWin も同じリリースで揃えます。

### Kubuntu / Ubuntu 26.04 の場合

```sh
docker build --build-arg BASE_IMAGE=ubuntu:26.04 \
  -t atok-x3-test:2604 tools/docker
docker build --build-arg BASE_IMAGE=ubuntu:26.04 \
  -t atok-x3-fcitx5:resolute tools/docker/fcitx5
```

viewer のみ（`--with-detail-viewer`）を使う場合:

```sh
docker build --build-arg BASE_IMAGE=atok-x3-fcitx5:resolute \
  -f tools/docker/Dockerfile.detail --target development \
  -t atok-x3-fcitx5:detail-qt6-cjk tools/docker
```

既定プロファイル、または layer-shell / KWin placement を使う場合:

```sh
docker build --build-arg BASE_IMAGE=atok-x3-fcitx5:resolute \
  -f tools/docker/Dockerfile.detail --target passive-development \
  -t atok-x3-fcitx5:detail-layer-qt6 tools/docker
```

### Kubuntu / Ubuntu 26.10 の場合

```sh
docker build --build-arg BASE_IMAGE=ubuntu:26.10 \
  -t atok-x3-test:2610 tools/docker
docker build --build-arg BASE_IMAGE=ubuntu:26.10 \
  -t atok-x3-fcitx5:2610 tools/docker/fcitx5
```

既定プロファイル、または viewer / layer-shell を使う場合は、26.10 の addon
イメージを親にします。

```sh
docker build --build-arg BASE_IMAGE=atok-x3-fcitx5:2610 \
  -f tools/docker/Dockerfile.detail --target development \
  -t atok-x3-fcitx5:detail-qt6-cjk-2610 tools/docker
docker build --build-arg BASE_IMAGE=atok-x3-fcitx5:2610 \
  -f tools/docker/Dockerfile.detail --target passive-development \
  -t atok-x3-fcitx5:detail-layer-qt6-2610 tools/docker
```

`tools/docker/Dockerfile`、`tools/docker/fcitx5/Dockerfile`、
`tools/docker/Dockerfile.detail` の開発 stage は、どれも `BASE_IMAGE`
build argument で親イメージを切り替えられます。既定は 26.04 です。
`--build-arg` を省略して 26.04 イメージを 26.10 用タグへ付け替えると、
layer viewer の Qt native interface revision 不一致を再発させます。

`--plan` はホストの `VERSION_ID` から上記の既定タグを自動選択し、26.04 と
26.10 の両方の正確な作成コマンドを表示します。ホストに一致する既定
イメージが無い場合は、古い 26.04 イメージへ黙って fallback せず、build が
`docker image inspect` で失敗します。イメージ名を明示する場合は
`ATOK_TEST_IMAGE`, `ATOK_FCITX_TEST_IMAGE`, `ATOK_DETAIL_VIEWER_IMAGE`,
`ATOK_DETAIL_LAYER_IMAGE` を指定します。明示 override はそのまま使われます。
sudo 経由では `sudo -E` を使うか、`sudo env ATOK_...=... sh ...` のように
明示してください。

## 旧 PangoX の固定取得元

26.04 の通常パッケージには `libpangox-1.0.so.0` がありません。既存の
`tools/docker/propertyaux/Dockerfile` と同じ公開 Debian package を使います。

```text
URL:    https://archive.debian.org/debian/pool/main/p/pangox-compat/libpangox-1.0-0_0.0.2-5.1_i386.deb
File:   libpangox-1.0-0_0.0.2-5.1_i386.deb
SHA256: 0a7c9c4bbe54086ea1d2091673ddad06516a1cc61608f42e69abbc0d93914598
```

展開先は既存の専用 prefix `/legacy/usr/lib/i386-linux-gnu` です。リンカー設定は
`/etc/ld.so.conf.d/00-legacy-pangox.conf` の 1 行
`/legacy/usr/lib/i386-linux-gnu` です。バイナリをリポジトリへ同梱・再配布せず、
ホスト導入時に取得します。

配置するのは次の 2 パスだけです。

```text
/legacy/usr/lib/i386-linux-gnu/libpangox-1.0.so.0.0.0
/legacy/usr/lib/i386-linux-gnu/libpangox-1.0.so.0 -> libpangox-1.0.so.0.0.0
```

Debian package 内の `usr/share/doc/libpangox-1.0-0/` などは `/legacy` へ
コピーしません。展開は一時領域だけで行い、実環境と同じ 2 パスに揃えます。

既存ファイルの扱い:

- 同じ内容のライブラリ本体、同じリンク先の soname symlink、root 所有で
  group/other 書込みの無い専用ディレクトリは再利用します。
- 内容・種類・リンク先・所有者・権限が異なる既存パスが 1 つでもあれば、
  `/legacy` への最初の書込み前に停止します。
- リンカー設定が既にあり内容が違う場合も上書きしません。
- 既存の `/legacy` や設定が無い場合だけ、専用ディレクトリ、2 パス、
  1 行の設定を作ります。

## ユーザーデータと Fcitx 設定

スクリプトは次を変更しません。

- Fcitx5 の入力メソッド選択、`~/.config/fcitx5`、`~/.local/share/fcitx5`
- 利用者の辞書、学習履歴、ATOK の private store
- Wayland / X11 / KWin の設定、自動起動、環境変数
- 既存の製品資産（読み取り専用のまま扱う）

`install_system.py` はシステム側の固定パスだけを manifest 管理で配置します。
既存パスがある場合は上書きせず停止します。

## 導入後の確認とロールバック

ファイルを消さずに manifest と内容を確認します。dry-run は削除予定の全 path を表示し、
ATOK が更新した system dictionary も「updated system dictionary」と明示します。

```sh
sudo python3 tools/package/install_system.py --uninstall
```

manifest 管理ファイルを削除する場合:

```sh
sudo python3 tools/package/install_system.py --uninstall --apply
```

通常の manifest 管理ファイルは、hash・mode・device・inode が記録と一致する場合だけ削除します。
例外として、`/opt/atokx3/share/systemdic/` 直下の `.dic` / `.drt` / `.dar` / `.dxp`
（大小文字を問わない）は ATOK による更新・置換を許容し、manifest に記録された path に限り
削除します。ただし symlink・hardlink・非 regular file は拒否し、削除直前にも対象の同一性を
再検査します。ほかのファイルが変更・置換されていれば、1 件も削除せずに中止します。
ユーザー辞書、Fcitx の per-user 設定、manifest 未登録ファイル、無関係なファイルは保持されます。
apt で導入した i386 / Qt6 パッケージを戻す場合は、利用者の承認を得たうえで
`apt-get remove` 系を使います。`/legacy` と
`/etc/ld.so.conf.d/00-legacy-pangox.conf` を削除する場合も個別に確認し、
削除後に `ldconfig` を実行してください。

## 検証範囲と制限

- リポジトリの Docker 検証では、`--plan` の無副作用、必須依存・取得元・
  SHA256・専用パスの表示、未知オプションの拒否を確認します。
- 既定プロファイルが viewer + layer-shell + KWin placement の 3 機能を有効に
  すること、`--with-detail-viewer` / `--with-layer-shell` が下位プロファイルを
  選ぶこと、`--without-*` と `ATOK_WITH_*=0` が依存機能ごと無効にすることを
  回帰テストで確認します。
- 26.04 / 26.10 の各ホストで、32bit worker、addon、viewer、layer/KWin の
  既定イメージがホストの `VERSION_ID` に一致して選ばれ、`ATOK_*_IMAGE` の
  明示 override がそのまま優先されることを回帰テストで確認します。
- コンテナ内の build / CLI 成功を、実 GUI の入力成功とは扱いません。
  特に layer-shell viewer の表示と KWin placement は、実セッションの
  compositor が `zwlr_layer_shell_v1` と `org.kde.KWin` を提供するかで
  結果が変わります。
- 実機の Fcitx5、native Wayland、XWayland、KWin、各 GUI アプリでの入力は
  利用者が手動で確認する必要があります。
- 実ホームの設定・辞書・Fcitx profile には接続しません。まず隔離した
  fresh store と確認用アカウントで試してください。
- この手順は実機への自動適用を意味しません。実行前に plan と dry-run を
  必ず確認し、利用者の明示承認を得てください。
