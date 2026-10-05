# PropertyAux単体起動調査

調査日: 2026-10-05。起点: main `c1d4281`。実装変更なし。

## 結論

**製品の32bit `PropertyAux` は隔離コンテナで単体起動でき、ATOK固有のXウィンドウを
生成した。しかし設定画面としての表示・操作は成功していない。**
Xvfbで確認した「ATOK プロパティ」は200×200、`Map State: IsUnMapped`だった。
IIIMF接続は失敗し、約7秒の観測中プロセスは待機を続けた。
ウィンドウ生成をGUI表示成功や設定取得成功と扱わない。

GTK2の32bit実行環境は今回Debian 13コンテナ内に作れた。ただし追加の旧Pango X互換
ライブラリが必要だった。利用者の実環境で動作する、またはGTK2依存を外せたという
意味ではない。旧GUIを観測するための隔離環境として有用である。

## ソースの区別と前の説明の訂正

同梱IIIMF treeには、性質の違う設定画面がある。

| 対象 | ソースで確認できる範囲 |
|---|---|
| `program/iiim-properties/` | IIIMF共通設定。general.cはIM有効、status表示・位置、言語切替policy等を扱う。ATOKの辞書・キー・ローマ字の設定GUIではない |
| `leif/tch_le_sun/src/auxiliary_windows/gtk2/property_window.c` 等 | 個別の別エンジンの設定画面。ATOKがこの画面に設定schemaを渡して描画させるという証拠はない |
| `leif/sampleja4/xaux/` | `com.sun.sampleja4.PropertyAux` 等の登録と外部プログラム起動のサンプル。共通起動処理は `execl(path, xc->classname, NULL)`。ATOK製品の起動仕様と同一とは未確認 |
| 製品 `lib/client/xaux/PropertyAux` | ATOK固有の実行ファイル。今回ウィンドウ生成を実行確認。対応する製品UIソースは手元の同梱treeでは発見していない |

調査前の会話で「IIIMF側に設定画面の枠があり、ATOKの画面を出す」と説明したのは
粗すぎた。**共通のAUX通信・起動機構と、共通の設定画面／schema rendererは別物**。
ソースがある他エンジンの画面を移植しても、ATOK設定の取得・保存が自動的に
再現される根拠はない。sampleja4内のATOK/JustSystems名称検索も一致なし。
製品ソースがどこにも存在しないと証明したわけではない。

## 隔離条件

- Docker実行は `--pull=never --network=none --read-only --user 1000:1000`。
- `--cap-drop=ALL --security-opt=no-new-privileges --pids-limit=128 --memory=512m`。
- 製品tree、外部資産、調査script、追加試験の製品config／passwd fixtureはread-only。
- HOMEは新規 `/tmp/home`。書込みはsingle-useの128MiB tmpfsのみ。
  実ホーム、実ユーザー辞書、既存trial storeはmountしていない。
- Xvfb `:99 -screen 0 1024x768x24 -nolisten tcp` をコンテナ内だけで起動。
  ホストのDISPLAY、X11／Wayland socket、session bus、Docker socketは渡さない。
- iiimd、atokx3auxd、Fcitx、LE workerは起動していない。設定変更・保存もしていない。
- 観測後は試験プロセスgroupへSIGTERM、Xvfb停止、`--rm`でコンテナを破棄。
  自然終了や終了問題の検証ではない。
- 依存取得時だけnetworkを使用したDocker image buildを、製品実行とは分離した。
  ホストへのpackage導入・IM設定変更なし。バイナリの書換え・逆アセンブルなし。

## 依存環境

image: `atok-propertyaux-investigation:20261005`

image ID: `sha256:13efdc77e11f6e3d757d41172d8135b7ad26979b08ebf0bf9e268276a773a314`

既存 `python:3.11-slim`（Debian 13.6）を基にi386 architectureを追加し、コンテナ内に
binutils、file、strace、xvfb、x11-utils、libgtk2.0-0t64:i386、libstdc++6:i386、
libxt6t64:i386、libxmu6:i386、libnsl2:i386、libpangoxft-1.0-0:i386を導入。
GTK2 packageは2.24.33-7、Pangoは1.56.3-1。

不足する `libpangox-1.0.so.0` は次の旧Debian packageをコンテナbuildで取得し、
`dpkg-deb -x`で `/legacy` へ展開した（製品をimageへ組み込んでいない）：

`https://archive.debian.org/debian/pool/main/p/pangox-compat/libpangox-1.0-0_0.0.2-5.1_i386.deb`

製品メディアの `iiimf-client-lib-trunk_r3104-js3.i386.tar.gz` と
`iiimf-protocol-lib-trunk_r3104-js3.i386.tar.gz` は、試験ごとにコンテナtmpfsの
`/tmp/iiim-libs` へ展開。既存外部資産は変更しない。

## 再現条件と観測結果

製品rootの `opt/atokx3` を `/opt/atokx3` にread-only mountし、以下を設定：

```text
HOME=/tmp/home
LD_LIBRARY_PATH=/tmp/iiim-libs/usr/lib:/legacy/usr/lib/i386-linux-gnu:/opt/atokx3/lib/client
GTK_IM_MODULE=xim
NO_AT_BRIDGE=1
```

`/lib/ld-linux.so.2 --list /opt/atokx3/lib/client/xaux/PropertyAux` は依存解決成功、exit=0。
`file`、`readelf -d`でもELF32/i386、GTK2/X11、libiiimcf.so.3／libiiimp.so.1依存を確認。

| 条件 | 結果 |
|---|---|
| DISPLAYなし、引数なし | exit=1、Gtk-WARNING: cannot open display |
| DISPLAYなし、`--help` | 同上。CLIヘルプは得られず |
| DISPLAY=:99、引数なし | 約7秒待機。ATOK プロパティ200×200生成、非表示 |
| DISPLAY=:99、`--help` | 同じウィンドウ生成・待機。ヘルプ文字列は出力されず |
| 製品 `/etc/opt/atokx3` と試験passwd fixtureを追加し、上記4条件を再試験 | 依存解決・終了code・非表示の結果は同じ。設定fileのread成功、試験usernameはprobe |

ウィンドウtreeは起動2秒後に `xwininfo -root -tree`、タイトル付きwindowの状態は
`xwininfo -id <id>` で取得した。`--help` が正式なオプションかは未確認。

`strace -f -s 120 -e trace=file,network,process` の要点：

- 製品configなし試験では `/etc/opt/atokx3/atokx3client.cf` はENOENT。
  追加試験ではO_RDONLYでopen成功。HOMEの `.atokx3client.cf` は両試験ともENOENT。
- `/opt/atokx3/lib/client/jsgtkext.so` のopen成功。
- コンテナ内XvfbのUnix socketへのconnect成功。
- `/tmp/.iiimp-unix-Unknown`（初回）／`/tmp/.iiimp-unix-probe`（passwd追加）を探索。
- `/var/run/iiim/.iiimp-unix/9010` はENOENT。
- loopbackのTCP 9010への最終接続はIPv4/IPv6ともECONNREFUSED。
  一部のconnect成功記録だけをIIIMPセッション成立と扱わない。
- 観測した実行先はPropertyAuxのみで、atokx3auxd／iiimdの自動起動は観測されなかった。

**標準出力が空でプロセスが生きているだけでは設定画面成功とはいえない**ことを実証。
IIIMF接続失敗が画面非表示の唯一の原因か、さらにLaunch通知等が必要なのかは未確定。

### 無効試験の記録

最初に不足libraryでexit=127。依存補完後もtmpfsの既定noexecで、展開したlibiiimpが
`failed to map segment`となった。試験tmpfsだけ `exec,nosuid,nodev` として再実行した。
安全な製品mount・network・UID・socket境界を緩めた回避ではない。

最初のXvfb試験はウィンドウ生成後、straceだけをterminateして子processがpipeを
保持し、調査scriptがtimeoutした。コンテナ破棄後、process group全体へSIGTERMする
観測scriptに修正して新規コンテナで再試験。上表は修正後の結果。
このtimeoutを製品の終了障害や入力中クラッシュとして調査していない。

## 次の調査

1. コンテナ内にfreshなサーバーstoreを用意し、IIIMP接続成立までを別試験で確認する。
   既存独自worker socketとは互換ではない。旧iiimdを比較用に起動する場合は、
   必要な依存・試験ユーザー・書込先・認証設定を先に確認する。
2. `atokx3auxd` を介する通常起動との違い、Property AUX登録・交渉・Launch通知・
   X11 property／message routingをソースと通信観測優先で追う。
   サンプルの無引数execがATOKにも当てはまると決めつけない。
3. 実際にMap／画面初期化が成功してから設定取得を観測し、保存試験は非破壊的な
   1項目・新規storeに限定する。今回Get/Save/Finish成功、GUI項目表示、永続性は未確認。

旧GUIを観測できる環境を確保したので、Qt再実装へ進む前に通信の比較対象として
利用する価値がある。旧GUIの本番採用やGTK2依存の維持を推奨する結論ではない。

## 識別情報

製品（hashのみ収録、バイナリ・設定内容・同梱ソース・逆アセンブルは収録しない）：

```text
a549526356fea898a6e3b8c3ee8fe6dde6e2ef2c1956c33e3a9ec1013c90912e  root/opt/atokx3/lib/client/xaux/PropertyAux
95f7284bb586231bb7ac6e9b0293d051af8960e0000fcbd6e0508031fc43bd0a  root/opt/atokx3/lib/client/jsgtkext.so
```

調査script、Dockerfile、観測ログは外部 `/tmp/opencode/propertyaux-investigation/` に
生成した一時資料。製品を含まないがGitへ収録していない。再現条件と結果は上に記録。
主要観測の抜粋は本directoryの `observations.log` に収録した（完全なsyscall traceではない）。
一時logのSHA256（ファイルの恒久保存を保証しない）：

```text
208152e949593e148e86645580c70e700a7d430b44500d3cd4daf055f7fa1d77  probe-final.log
68dc1aabb1e6891cb8e6fce3b3124e737767ef1907a295c7ca405278aab246d8  probe-config-passwd.log
```
