# PropertyAux GTK2 runtime 調査（2026-10-08）

## 結論

PropertyAux の起動には GTK2 だけでなく、GTK/GDK/ATK、Pango（pangox を含む）、IIIMF クライアントライブラリなどを含む実行時依存一式が必要。さらに、実際の補助ウィンドウ表示には IIIMCF を介した ATOK 側との連携が関係する。最小ランタイムは未確定であり、今回の調査では製品 GUI を起動していない。

## 調査条件と確認事項

- ブランチ `feature/propertyaux-gtk2-runtime`（`main` の `0e049b0` 起点）。
- 既存の Docker イメージ `atok-propertyaux-investigation:20261005`（ID `13efdc77e11f`）と X11 用イメージ（ID `6a113ed54890`）を確認。以前の `/tmp/opencode/propertyaux-investigation` スクリプトは存在しなかった。
- 調査はネットワーク無効、UID 1000、capability 全削除、`no-new-privileges`、PID 上限64、メモリ256 MiB、32 MiB tmpfs の読み取り専用外部資産マウントで実施。製品メディアの IIIMF クライアント／プロトコル用 i386 tarball は tmpfs に展開し、ホストへのインストールや実ホームの利用はしていない。
- `LD_LIBRARY_PATH=/tmp/iiim-libs/usr/lib:/legacy/usr/lib/i386-linux-gnu:/assets/root/opt/atokx3/lib/client` を設定し、`/lib/ld-linux.so.2 --list PropertyAux` でライブラリ解決を確認。
- 確認した環境パッケージは GTK2 `libgtk2.0-0t64:i386 2.24.33-7`、Pango `1.56.3-1`、libc `2.41-12+deb13u4`。pangox は `/legacy/usr/lib/i386-linux-gnu/libpangox-1.0.so.0.0.0` にあり、Debian のバイナリパッケージは `libpangox-1.0-0_0.0.2-5.1_i386.deb`。
- PropertyAux の `DT_NEEDED` は18項目。GTK/GDK/ATK、pixbuf、pangoxft/pangox/pango、gobject/gmodule、dl/glib、IIIMF（iiimp/iiimcf）、標準 C++、m/c/gcc、X11 を含む。間接依存は約60ライブラリに及び、cairo、fontconfig、freetype、harfbuzz、gio、xcb なども含むため GTK2 単体では不足。
- `jsgtkext.so` は dlopen される製品拡張で、メイン実行ファイルの `DT_NEEDED` に現れなくても GTK2/pangox 依存を持つため、依存列挙対象に含める必要がある。GTK im-xim、pixbuf loader、フォント、locale 等のモジュール／データも実行時に必要となる可能性があり、必要範囲は未確定。
- `auxd` の直接依存は X11、iiimp、iiimcf、stdcpp、m/c/gcc で、GTK はない。起動補助候補ではあるが、worker bridge に必須とは未確認。
- PropertyAux が import する IIIMCF 関数18個を `readelf` で確認：`initialize`、`create_attr`、`destroy_attr`、`attr_put_integer_value`、`attr_put_string_value`、`create_handle`、`destroy_handle`、`create_context`、`destroy_context`、`create_seticfocus_event`、`create_aux_getvalues_event`、`create_aux_setvalues_event`、`forward_event`、`peek_next_event`、`get_next_event`、`ignore_event`、`get_event_type`、`get_aux_event_value`。加えて `Jciii_Init` の逆アセンブル（`0x080f5091`–`0x080f50a7`）では、handle から先頭ポインター、そこから offset 4 のポインター、さらに offset 4 の値をたどり、値を fd 候補としてオブジェクトの offset `0x18`/`0x1c` に格納して callback に渡す処理を確認した。製品と同梱されたソースでは `investigation/source/trunk/lib/iiimcf/iiimcfint.h` 75–77行の handle 先頭フィールドが `IIIMF_stream *pstream`、`lib/iiimp/misc/stream.h` 14–19行で stream の `timeout(int)` に続く `private_data(pointer)`、`lib/iiimp/misc/stream-socket.c` 60–65行で private struct が `flags(int)`、`fd(int)`、`timeout(int)` と確認できる。i386 ではこれが逆アセンブルの handle→pstream→private_data→fd の辿り方と整合する。これはソースと逆アセンブルの静的な対応で、動的挙動や完全な ABI 再現を確認したものではない。GUI は内部 socket fd をイベントループに使うため、shim には同じ辿り方・レイアウトに合う実イベント通知用 fd（socket/pipe）が必要となるか、stock iiimcf を保ったまま下位 stream 層を介入する選択肢がある。import 一覧は完全な連携仕様を示しておらず、bridge は未完成。
- 過去に隔離 Xvfb 上で `iiim-xbe → auxd → BasicAux → PropertyAux` 経由の表示成功記録がある。一方、PropertyAux の直接起動で確認できたのは200×200の非表示ウィンドウ（`IsUnMapped`）のみ。

## ランタイムを分けて考える

追加の静的確認では、PropertyAuxと`jsgtkext.so`の未定義シンボル一覧に`pango_x_*`は見つからず、通常のPango API参照が中心だった。ただし`libpangox`は両者の`DT_NEEDED`にあり、現状のローダーは実体を要求する。`dlsym`や間接的な使用を調べていないため、不要な依存や空の互換ライブラリで代替可能とは判断しない。製品バイナリの依存書き換えも行っていない。

ローダーの出力から解決先を重複除去すると、共有ライブラリとローダーは60ファイル、実体の合計は29,610,033 bytes（約28.2 MiB）だった。これは当該イメージでのELF依存一式の規模であり、製品本体、`jsgtkext.so`、フォント、モジュール、設定、rootfs全体を含む配布サイズではない。削減済みの最小構成という意味でもない。

1. ELF の直接・推移依存ライブラリとローダー。
2. GTK のモジュールキャッシュ、フォント／locale、製品 `jsgtkext.so` と設定。
3. 同じ入力 worker のイベントキューへ接続する IIIMCF bridge。

stock `iiimd` / `iiim-xbe` / `xterm` / Xvfb / strace 等は比較ベースラインとしてのみ使用する。最終配布ランタイムの候補からは除外するが、bridge が完成・検証されていないため、除外後の構成が動作するとは未確認。

## 再現・次の確認段階

パッケージ依存とELF依存は一致しない。確認したGTK2パッケージはCUPS、アイコンテーマ、shared-mime-infoにも依存し、pixbufパッケージはTIFFにも依存する。一方、今回のPropertyAuxの起動時ELF依存一覧にはCUPS／TIFFが出ていない。印刷backendや画像loaderなどが後からロードされる可能性があるため、パッケージ丸ごとの導入を最小構成と呼ばず、必要な画面操作で動的依存を確認してから削減する。

通信の橋渡しには二つの候補がある。純正の`libiiimcf.so.3`／`libiiimp.so.1`を残してローカルIIIMPの必要部分を受ける方式なら、GUIが参照する内部handleとsocket fdを純正ライブラリに任せられる。一方、IIIMCF互換ライブラリを新規実装する方式では、その内部参照まで互換にする必要がある。どちらも接続・context・AUX登録／交渉・通知と既存workerへの仲介が必要であり、既存workerの独自socketにそのまま接続できるわけではない。最小化を理由に、先に純正クライアントライブラリまで除去するとは決めない。

既存の調査イメージを使う場合の依存解決確認コマンド（`ASSETS` は外部製品資産の実パス）。ネットワーク無効・read-only root・UID 1000:1000・capability 全削除・`no-new-privileges`・PID 上限64・メモリ256 MiB・実行可能な32 MiB tmpfs・資産 read-only mount で起動し、tmpfs に IIIMF クライアント／プロトコルの i386 tarball を展開する。

```sh
docker run --rm --pull=never --network=none --read-only --user 1000:1000 \
  --cap-drop=ALL --security-opt=no-new-privileges --pids-limit=64 --memory=256m \
  --tmpfs /tmp:rw,exec,nosuid,nodev,size=32m \
  --mount "type=bind,source=$ASSETS,target=/assets,readonly" \
  --entrypoint /bin/sh atok-propertyaux-investigation:20261005 -c '
    set -eu
    mkdir /tmp/iiim-libs
    for a in client protocol; do
      tar -xzf "/assets/media/ATOKX3/bin/tarball/IIIMF/iiimf-${a}-lib-trunk_r3104-js3.i386.tar.gz" -C /tmp/iiim-libs
    done
    export LD_LIBRARY_PATH=/tmp/iiim-libs/usr/lib:/legacy/usr/lib/i386-linux-gnu:/assets/root/opt/atokx3/lib/client
    /lib/ld-linux.so.2 --list /assets/root/opt/atokx3/lib/client/xaux/PropertyAux'
```

この例はローダーの依存解決確認用。`/legacy` は調査用イメージ側の構成に依存する。再現時には既存スクリプトを前提にせず、依存列挙手順を再構成する。

1. 依存列挙を再現し、開発ツールを含まない最小ランタイムイメージを作る。
2. 隔離 Xvfb で PropertyAux の map/display を比較する。
3. 起動・context 作成・ネゴシエーションを追跡し、同一 worker への bridge を検証する。
4. すべての隔離検証後、利用者が承認した場合に限り、新規 store で GUI 保存を手動確認する。製品 GUI はエージェントが実行しない。

## 関連記録

- [`propertyaux-binary-analysis-2026-10-06.md`](propertyaux-binary-analysis-2026-10-06.md)：バイナリ依存・import/export 分析。
- [`propertyaux-schema-analysis-2026-10-06.md`](propertyaux-schema-analysis-2026-10-06.md)：schema の分析。
- [`propertyaux-schema-analysis-request-2026-10-06.md`](propertyaux-schema-analysis-request-2026-10-06.md)：分析依頼・前提。
- [`evidence/propertyaux-startup-2026-10-05/README.md`](evidence/propertyaux-startup-2026-10-05/README.md)：単体起動と未 map の記録。
- [`evidence/propertyaux-x11-2026-10-05/README.md`](evidence/propertyaux-x11-2026-10-05/README.md)：X11 経由の表示調査記録。
