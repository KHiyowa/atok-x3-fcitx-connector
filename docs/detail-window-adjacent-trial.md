# 候補窓の横配置（自動管理と手動検証）

## 横配置の自動管理への移行（2026-10-21）

横配置対応のlayer viewerが、KWin scriptの起動・更新・終了を管理する。
別窓を有効にした通常利用では手動load／run／unloadは不要で、120秒後も横配置を継続する。
以下の一時scriptの直接操作は、将来のマルチモニター試験や切り分け用として残す。

安全上、probeそのものの120秒deadlineは削除しない。viewerが期限前にinstanceを更新し、
viewerが異常終了した場合もscript単体は期限で止まるようにする。
終了時のunload送信はbest-effort。プロセス破壊後の非同期応答や、異常終了時のscript objectの即時削除は保証しない。
KWin設定ファイルやログイン時の自動起動設定を変更する方式ではない。
単一画面限定と固定配置へのfallbackは変更しない。初回の用例表示は選択後1500ms静止、表示済み窓の更新は待機なし。

新版導入後は別窓設定をOFF適用→数秒待ってON適用し、新viewerへ切り替える。
通常のログアウト／ログインでもよい。以前手動でloadしたprobeがある場合だけ、その既知の名前でunloadする。
他のKWin scriptは止めない。以下の過去の追試にある手動script起動は、通常利用では行わない。

実機では手動scriptもEnd操作もなしで選択後約1.5秒待ち、2分以上後にも横配置が使えることと、確定／取消し／focus喪失を確認する。
今回の自動管理はprivate DBusの模擬KWinと実時間125秒で検証したもので、実KWinでの更新成功は利用者が確認する。

手動probeを再使用する場合は、自動管理と同時に走らせないよう、**viewer起動時に**
`ATOK_DETAIL_KWIN_AUTOSTART=0` を渡した検証環境を使う。実行中viewerへの後付け設定では効かない。
これは検証用の環境変数であり、ホスト設定への常設やFcitxの手動再起動を勧めるものではない。

## 2026-10-21 用例別窓への一本化の追試

用例をFcitx候補コメントへ重ねる処理だけを廃止。本来の候補注釈は保持する。
初回表示は選択後1500ms静止してから行い、表示済み窓の更新は待機なし。pointer hoverと電子辞典接続は未対応。

1. 下記build／既存installer手順で新版bundleを導入し、通常ログアウト／ログインで新workerへ切り替える。
   設定OFF／ONだけではworkerは切り替わらない。手動 `fcitx5 -r` は使わない。
2. 別窓を有効にし、「たいしょう」を変換してEndを押す。
   意味・用例は別窓にだけ現れ、候補窓へ同じ長文が重複しないことを確認する。
3. Spaceで次ページへ進んで戻り、用例あり候補の本文が更新されること、
   確定／取消し／別アプリ移動で閉じることを確認する。
4. 既知の候補注釈ありの語では、その注釈が従来どおり残ることを確認する。
   注釈がEndまで届かない問題は今回変更していない。語と操作順を共有してほしい。
5. 別窓設定を無効にした場合は、用例が別窓にも候補窓にも出ないのが今回の仕様。
   本来の候補注釈は残る。確認後に設定を元値へ戻し、一時KWin scriptを使った場合はunloadする。

不具合時は入力先のnative Wayland／XWaylandの別、操作順、時刻を共有する。
前版に戻す必要がある場合は前版bundleを既存installer手順で再導入し、通常再ログインする。

## 2026-10-21 Space改ページ後の用例停止修正の追試

候補ページ更新で用例データまで消していたworker側の処理を修正した。
隔離した実LE→Fcitx→Qt(X11)では復帰を確認済みだが、実KWinでの追試は利用者が行う。

1. 下記の横配置用build flagsで新bundleを再buildし、既存installer手順で導入する。
   元の設定値を控え、通常のログアウト／ログインで新workerへ切り替える。
   **今回はworker更新のため、用例別窓設定のOFF／ONだけでは不十分**。
   `fcitx5 -r` による手動再起動は行わない。
2. 一時scriptを再load／runし、「たいしょう」を変換して候補一覧を開き、Endで用例を表示する。
3. Spaceを繰り返して次ページへ進み、前ページへ戻って「対象」「対照」「対称」など
   用例ありの候補を選ぶ。用例なしの候補では直前の本文が残り、用例ありへ戻ると本文が更新されることを確認する。
4. Endを2回押しても、用例あり候補の表示へ復帰できることを確認する。
   確定／取消し／別アプリへの移動では従来どおり閉じ、次の変換へ古い本文を持ち越さないことも確認する。
5. 異常時は操作順と時刻、入力先がnative WaylandかXWaylandか、下記のprefix限定ログを共有する。
   試験後はscriptをunloadし、変更したUI設定を控えた元値へ戻す。

複数モニターの試験はVMでは不要。今回、横配置とfocus方針・候補コメントの重複表示は変更していない。

## 目的と範囲

同音語用例viewerを、KWinが観測した候補窓の右隣、右が入らなければ左隣へ置く。
本機能は**任意ビルドの試験実装**で、既定OFF。複数モニターは実装・検証の対象外であり、
実行時に画面が1枚でない場合は従来の右上固定へ戻す。

- 対象は**viewer自身**がnative Waylandのlayer-shell backendで動く場合だけ。
  viewerがXWayland／xcb、offscreen、通常のQt toplevelで動く場合はgeometry受信口を
  登録しない。入力先アプリ側はXWaylandでも、viewerがnative Wayland layer-shellなら
  対象になり得る（この組合せの実GUI確認は未実施）。
- 横配置対応buildではviewerが一時KWin scriptを自動管理する。通常の手動loadは不要。
  KWin連携が使えなければ従来どおり右上12px固定になる。
- 既存のATOK入力、worker、IPC、用例本文、close寿命、候補コメントは変更しない。
- viewerはFcitx bridgeの長寿命childである。**binaryを新しくしても既存viewer processは
  旧版のまま**であり、scriptをloadしただけでは新endpointを持たない。

## ビルド

既存のlayer版と同じく、ホストへ開発dependencyを入れずDocker内でbuildする。
`ATOK_DETAIL_KWIN_PLACEMENT=ON` は `ATOK_DETAIL_LAYER_SHELL=ON` と
`ATOK_BUILD_DETAIL_VIEWER=ON` を要求し、viewerにだけ Qt6 DBus を追加する。
通常ビルド（feature OFF）はQt6 DBusを要求しない。

```sh
BUILD=/var/tmp/atok-detail-adjacent-build-$(date +%Y%m%d-%H%M%S)
ASSETS=/path/to/external-assets          # 製品資産はリポジトリ外
mkdir -m 0700 "$BUILD"

ATOK_BUNDLE_BUILD_DIR="$BUILD" \
ATOK_BUILD_DETAIL_VIEWER=1 \
ATOK_BUILD_DETAIL_LAYER_SHELL=1 \
ATOK_BUILD_DETAIL_KWIN_PLACEMENT=1 \
ATOK_BUILD_TRACE_DETAIL=1 \
  sh tools/package/build-installer-bundle.sh \
    "$ASSETS/ATOKX3" "$ASSETS/atokx3up2"
```

CMakeを直接使うのは、Qt6 Widgets／DBus／LayerShellQtを導入済みの**開発コンテナ内だけ**に
する。ホストへこれらの開発パッケージを追加したり、ホストのcmakeでこの構成をビルドしたり
しない（ホストでの直接cmakeは推奨しない）。以下はコンテナ内のシェルで実行する:

```sh
cmake -S /work -B /out/build -DCMAKE_BUILD_TYPE=Release \
  -DATOK_BUILD_DETAIL_VIEWER=ON \
  -DATOK_DETAIL_LAYER_SHELL=ON \
  -DATOK_DETAIL_KWIN_PLACEMENT=ON
cmake --build /out/build -j2
```

開発imageは `atok-x3-fcitx5:detail-layer-qt6`、layer runtime imageは
`atok-installed-detail:layer-qt6`。後者には `libQt6DBus.so.6` と
`libLayerShellQtInterface.so.6` が入っている。配布先にもこの2つが必要で、
不足時の自動導入は行わない。導入可否は利用者が判断する。

## 導入とviewerの切替

インストールは利用者の操作で、既存の
[導入・撤去手順](vm-install-test.md) に従う。ホスト設定、Fcitx profile、
KWin設定、自動起動、環境変数をエージェントが変更しない。
以前のlayer版bundleへ戻せるよう、導入前に版と配布物を控える。

導入後に新しいviewerへ切り替えるには、FcitxのATOKアドオン設定
「同音語用例を別ウインドウに表示」を**一度OFFで適用し、旧viewer childの終了を数秒待ってから
ONで適用**する。`Engine::syncDetailFeature()` がOFFで旧bridgeを閉じ、ONで新しい
`atok-detail-viewer` childを起動する既存経路を使う。旧viewerが終了する前に直ちにONへ
切り替えると、新しいviewerのservice名が一時的に競合し得るため、OFFのまま数秒待つ。
この操作で切り替わらない場合は、KWin管理下のFcitxを維持したまま、
利用者の通常のログアウト／ログインでセッションを再作成する。
**`fcitx5 -r` による手動再起動は行わない**（VMでATOKが有効化できなくなった報告がある）。
scriptのloadだけでは旧viewerは新endpointを持たないため、順序は
「新bundle導入 → viewer切替」とする。自動管理版ではこの後の手動script loadは不要。

`ATOK_FCITX_DETAIL_HELPER` を明示設定している場合は、この設定toggleより明示overrideが
優先されるため新viewerへは切り替わらない。その場合は明示設定を外した**通常セッションの
再作成**が必要になる。環境変数、自動起動、Fcitx profileをエージェントが変更しない。

## 手動検証専用: 一時scriptのloadとrun

この節は自動管理を無効にした検証環境用。通常利用では実行しない。

対象はKWin 6.5／6.6の公開script API。`tools/probe/kwin_detail_placement.js` は
`inputMethod===true` のwindowだけを最大32窓追跡し、100ms間隔でsampleする。
変更時だけ最大10Hzで送信し、同値は400ms間隔のheartbeatに留める。
120秒の停止は壁時計の差分ではなくQtの単発deadline timerが所有するため、時計が凍結・
後退しても監視は延びない。停止時は最終的に `active:false` を送って全signalと全timerを切断する。
送信回数とtick数にも安全上限を置く。
window移動、focus、設定、shortcut、KWin windowの位置変更は一切しない。

```sh
cd "/path/to/atok-x3-fcitx-connector"

if command -v qdbus6 >/dev/null 2>&1; then
  QDBUS=qdbus6
elif [ -x /usr/lib/qt6/bin/qdbus ]; then
  QDBUS=/usr/lib/qt6/bin/qdbus
else
  echo "qdbus6 not found"; exit 1
fi

NAME="atok-adjacent-trial-$(date +%Y%m%d-%H%M%S)-$$"
JS="$(pwd)/tools/probe/kwin_detail_placement.js"

"$QDBUS" org.kde.KWin /Scripting \
  org.kde.kwin.Scripting.isScriptLoaded "$NAME"

ID="$("$QDBUS" org.kde.KWin /Scripting \
  org.kde.kwin.Scripting.loadScript "$JS" "$NAME" | tr -d '[:space:]')"
echo "loaded id=$ID name=$NAME"

case "$ID" in
  ''|*[!0-9]*|-1)
    echo "load failed or name already loaded; do not run"
    exit 1
    ;;
esac

# このscriptだけをrunする。KWin設定の全script一括startは使わない。
"$QDBUS" org.kde.KWin "/Scripting/Script${ID}" \
  org.kde.kwin.Script.run
```

- `NAME` は他scriptと重ならない一度限りの名前にする。旧geometry probe
  (`tools/probe/kwin_candidate_geometry.js`) をloadしたままにせず、
  先にその旧名を `unloadScript` してから本scriptをloadする。両方を同時にrunしない。
- `org.kde.kwin.Scripting.start` による全script一括起動は使わない。
- 起動・停止の確認はjournalの `ATOK kwin-placement` 行、配置の確認は
  `ATOK detail component=viewer event=placement` 行で行う。placement行は
  `source=kwin`、匿名の `window_id`、`candidate_x/y/width/height`、
  `work_x/y/width/height`、`viewer_width/height`、実際に適用した
  `margin_x/y` の有限数値だけを出す。どちらの行も本文、入力文字、title、class、
  resource、PID、bus unique name、path、環境変数値、例外文字列、raw JSONを出さない。
  `window_id` はscript実行内だけの連番で、KWin内部IDではない。

## 証跡の採取（利用者操作）

操作前に、prefixを限定した採取を別端末で開始する。全journalの保存や、無関係な行の
共有はしない（候補本文や他アプリの情報を含み得るため）。

```sh
journalctl --user -b -f -o short-precise \
  | grep --line-buffered -E 'ATOK (kwin-placement|detail)'
```

次の情報を、操作時刻と対応させて共有する。

- 操作時刻（表示、移動、確定、取消し、script unloadなど）
- 実際の見え方: 右隣／左隣／右上固定、重なりの有無、入力先のfocusと未確定文字列
- 入力先アプリとviewerの経路分類: native WaylandかXWaylandか（viewer自身のbackend）
- `ATOK kwin-placement` のstart/stopと、`window_id`、`candidate_*`、`margin_*` の推移
- 期待と違った点、その直前の操作

採取したlogはリポジトリへ追加せず、リポジトリ外の試験用ディレクトリに置く。

## 手動検証専用: 停止と後片付け

通常の自動管理ではviewerが起動したscriptだけを終了時に清掃する。
この節のunloadだけで自動管理を恒久停止できるわけではない。

120秒経過でscriptは自分で停止する。その後の操作を続ける場合は同じ手順で
新しい一意名のscriptをloadする。試験終了時は、runしたscriptを明示的にunloadする。

```sh
"$QDBUS" org.kde.KWin /Scripting \
  org.kde.kwin.Scripting.unloadScript "$NAME"
"$QDBUS" org.kde.KWin /Scripting \
  org.kde.kwin.Scripting.isScriptLoaded "$NAME"
```

`isScriptLoaded` が `true` のままなら、推測で無関係なscriptを止めず、
`stop` と `unload` を再試行するか結果を共有する。旧probeや旧trialの名前が
分かっている場合も、試験後に同様にunloadする。viewerを固定配置へ戻すだけなら
scriptのunloadで足り、入力設定やFcitxを変更しない。

scriptのunload後、viewerは受信済みgeometryのlease（最大1500ms）が切れ、
受信側のpoll（200ms間隔）が反映した時点で右上12px固定へ戻る。つまり固定へ戻るまで
最大でおよそ1.5〜1.7秒かかり、即時に消えるわけではない。これはviewerの表示／非表示や
本文寿命を操作するものではなく、hide／show／raise／再mapも行わない。

## 単一画面VMでの受入（利用者操作）

事前に、画面が1枚であり、候補窓とviewerが同じ出力にあることを確認する。
native WaylandアプリとXWaylandアプリは**別々に**確認し、アプリ名と経路の根拠を記録する。
unit testや隔離wire試験の成功を、実GUIの成功とは扱わない。

1. 用例を持つ候補でEndを押し、viewerが候補窓の**右隣**に出る。
   候補窓と重ならず、入力先のfocus、入力モード、未確定文字列が保たれる。
2. 右にviewerが入らない場合を確認する。いったん未確定入力を終了し、**入力先アプリの窓と
   入力カーソル**を画面右端近くへ手動で配置してから再変換する。**候補窓自体はドラッグしない**
   （候補窓は入力に追従するため、候補窓を直接動かす試験にしない）。候補が右端側にあり、
   viewerが入らない場合は**左隣**へ切り替わる。
3. 画面下端側の候補で、viewerの下端がwork areaを越えず、上方向へclampされる。
4. 候補移動で本文が更新され、用例なし候補では直前の本文が保持される。
   候補キー操作、入力、viewer上のホイールスクロールで入力先focusが移らない。
5. Returnで選択語だけが1回確定し、viewerが閉じる。Escape、候補窓終了、
   意図したfocus喪失でも閉じる。再表示で再び配置される。
6. **通常の自動管理では2分以上経過後も**横配置が使えることを確認する。
   更新の前後に勝手なhide／show／raise／再mapや入力・候補の消失がないことを見る。
   手動検証モードの場合だけ、scriptのunload／120秒停止で右上固定へ戻る旧試験も行う。
7. 複数画面は今回の受入では**実施不要**。将来、2枚目の画面をruntimeで追加する安全制限を
   任意で確認する場合だけ、隣接配置ではなく固定へfallbackすることを見る。これは安全制限の
   確認であり、**複数モニターの横配置は未実装・未検証**である。

中止条件: viewerが入力focusを奪う、入力モードが変わる、勝手に確定する、
候補窓ごと消える、configure/unmapが繰り返される。この場合は
ATOKアドオン設定「同音語用例を別ウインドウに表示」をOFFにし、手動probeを使っていればunloadして
以前のlayer版bundleへ戻す。ユーザーデータやKWin設定を削除して復旧しない。

試験前に、ATOKアドオン設定など**既存UI設定の元値を控える**（可能なら画面と値の両方）。
試験後は利用者の操作で元の値へ戻す。エージェントはホストの設定、自動起動、Fcitx profile、
KWin設定を自動変更しない。**`fcitx5 -r` による手動再起動は行わない**。

## 既知の限界

- `inputMethod===true` だけではATOKの候補窓と断定できない。仮想キーボード等の
  同時windowがあると曖昧として `active:false` になる。Fcitxをtrusted sessionと
  みなす一時連携であり、ATOK固有の識別を追加したものではない。
- 候補窓の矩形はKWinの通知時点の値で、補正・平滑化をしない。画面端の反転や
  xの揺れを推測しない。
- 座標は論理座標のwork areaで計算し、output originを引いてlayer marginへ変換する。
  device pixel ratioは掛けない。小数edgeはpolicy側でceil/floorする。
- viewerはコンポジターのlayer-shell実装に依存する。layer-shellが無い、または
  `zwlr_layer_shell_v1` をadvertiseしない場合は、通常のxdg-toplevelへfallbackせず
  **viewerを表示しないfail-closed**になる（固定配置で表示するのではない）。
- viewerがlayer-shellで動作している場合でも、script未load、geometry未受信、bus名の競合、
  `org.kde.KWin` owner喪失、受信値が無効／期限切れ、複数画面などでは、動作中のlayer surfaceを
  右上12px固定へ戻す。前者（表示しない）と後者（表示したまま固定）を混同しない。
- 実KWin、native Wayland、XWaylandでの横配置は利用者の手動確認が必要。
  本リポジトリの隔離wire試験は単一出力のheadless compositorとprivate busでの
  範囲であり、実KWinのfocus挙動や複数画面の成功を証明しない。
