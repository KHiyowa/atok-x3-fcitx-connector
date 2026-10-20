# KWin／Waylandでの非フォーカス用例窓・試験手順

## 修正候補の目的

VMで `433da6d` を確認したところ、用例本文の取得と表示には成功するものの、表示の約16ms後に
Wayland入力contextがfocusを失い、`deactivate` によって窓が閉じた。
これを「focusを失っても窓を残す」変更で隠すことはしない。

実験用の任意ビルドでは、通常のQtツール窓の代わりに **LayerShellQtのlayer surface** を使い、
`KeyboardInteractivityNone` と `activateOnShow=false` を設定する。
Qtのウィジェット設定だけでなく、コンポジターにキーボードfocusを受け取らない意図を伝える候補である。
通常ビルドの動作・FcitxのWayland入力経路は変更しない。XWaylandへの強制切替でもない。

対象はwlr-layer-shellに対応するKWin等。対応していないコンポジターへの一般化はしない。
**実KWinで解消したかは利用者の手動確認が必要**。隔離試験はその成功の代わりにならない。
入力モードが全角英数へ変化したとの報告もあるため、窓の可視性だけで成功と判定しない。

方針の参考は公開の [LayerShellQt README](https://github.com/KDE/layer-shell-qt) と
[Window API](https://github.com/KDE/layer-shell-qt/blob/master/src/interfaces/window.h)。
Qt／KWinの挙動は版とshell integrationに依存するため、既存の `raise()` 呼出しだけを消失の実因果とは断定しない。

## 試験用ビルドと実機導入の前提

通常のQt開発用imageとは別に、LayerShellQtを含む任意のDocker imageを使用する。
ホストへ開発用依存を導入しない。製品資産はリポジトリ外に置く。

```sh
docker build -f tools/docker/Dockerfile.detail --target passive-development \
  -t atok-x3-fcitx5:detail-layer-qt6 tools/docker

BUILD=/var/tmp/atok-detail-layer-build-new
ASSETS=/path/to/external-assets
mkdir -m 0700 "$BUILD"
ATOK_BUNDLE_BUILD_DIR="$BUILD" ATOK_BUILD_DETAIL_VIEWER=1 \
ATOK_BUILD_DETAIL_LAYER_SHELL=1 ATOK_BUILD_TRACE_DETAIL=1 \
  sh tools/package/build-installer-bundle.sh "$ASSETS/ATOKX3" "$ASSETS/atokx3up2"
```

CMakeを直接使用する場合は `-DATOK_BUILD_DETAIL_VIEWER=ON -DATOK_DETAIL_LAYER_SHELL=ON`。
実機にはQt6のWayland platform pluginに加えて、このビルドに対応するLayerShellQtのruntimeが必要になる。
通常のQtライブラリ検査だけでは追加runtimeの存在まで保証しない。
依存が不足する場合は導入判断が必要であり、installerやエージェントが自動導入することはない。

導入は利用者の判断と操作で行う。既存manifestのある環境へ自動上書きせず、
[既存の導入・撤去手順](vm-install-test.md) に従い、ユーザーデータとFcitx profileを保持する。
まずスナップショット付きVM／専用ユーザーを使用する。

## KWinからの通常起動を維持する

KWinの仮想キーボードとして起動されるFcitxを、診断環境変数付きの手動 `fcitx5 -r` へ置き換えない。
VMではそれによりATOKが有効化できなくなったとの報告がある。
診断既定ONの試験用bundleを使用し、未確定入力を終えてから通常のログアウト／ログインで新版をロードする。
KWin設定・仮想キーボード設定・環境変数・自動起動・window ruleは変更しない。

Fcitx側のATOKアドオン設定「同音語用例を別ウインドウに表示」を有効にする。
純正「ATOKプロパティ」で変更する項目ではない。

## 手動確認

native WaylandアプリとXWaylandアプリで**別々に**実施し、アプリ名と経路の判定根拠を記録する。
Waylandセッションで起動しただけではアプリ自体がnative Waylandとは限らない。

1. Ｒ漢のローマ字入力で `taishou` を変換し、用例を持つ「対象」または「対照」を選ぶ。
2. 未確定のままEndを押す。別窓が表示され、何も操作せず **5秒以上残る**ことを確認する。
   入力先のfocusを保持し、説明文や候補が勝手に確定されていないことも確認する。
3. 用例あり候補へ移動すると本文を更新し、「大正」等の用例なし候補では直前の本文／見出しを保持することを確認する。
4. 別窓上でホイールを操作し、本文がスクロールできても入力先のfocusが移らないことを確認する。
5. Returnで選択語だけが1回確定し、別窓が閉じることを確認する。
6. 再度Endで表示し、Escapeで候補を取り消す。候補窓終了に合わせて別窓も閉じることを確認する。
7. 未確定入力を取り消した後、`a` を入力して「あ」になるか確認する。
   「ａ」になる等、意図せず入力文字種が変わっていないか、入力モード表示と併せて確認する。
8. 再度表示して別アプリへ切り替える。この**意図したfocus喪失では別窓が閉じる**ことを確認する。

layer surfaceは従来の自由配置ツール窓と役割が異なる。候補窓の真横への配置や、通常のwindow managerの
枠・ドラッグ移動・リサイズ操作は保証しない。表示場所、複数モニター、倍率、画面端での欠けも記録する。

## 共有してほしい情報・中止と復旧

- 導入したaddon／viewer／workerの版、Qt／LayerShellQt／KWinの版。
- アプリ名とnative Wayland／XWaylandの別、表示後にfocusを保ったか、実際の確定文字、入力モードの変化。
- 再現時刻と操作。journalの `ATOK detail` 行（engine／bridge／lifecycle／viewer）を内容確認のうえ共有する。
  viewer側のbackend選択とshow／activation／focusの系列を、Fcitx側deactivateと対応付ける。
  本文や入力文字を診断へ追加して採取する必要はない。

focus喪失、入力不能、予期しない確定・文字種変化が起きたら、その入力経路での試験を中止する。
入力内容を確認し、確定／取消しを終えてからアドオン設定で別窓を無効化する。
従来の候補コメントは残る。必要なら以前の配布物へ既存手順で戻す。
ユーザーデータ・辞書やKWin設定を削除して復旧を試みない。
