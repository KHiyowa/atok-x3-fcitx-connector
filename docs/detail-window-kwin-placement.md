# KWin候補窓との横配置連携・実現可能性調査

座標取得の実機確認には [一時probeの実行・停止手順](kwin-candidate-geometry-probe.md) を使用する。
これは矩形を観測するためのprobeであり、横配置やカーソル回避を実装するものではない。

## 2026-11-21 表示済み窓は一時的なlease消失で移動しない

KWin scriptは、可視input-method窓が1枚だけであることを確認できない場合（候補窓の終了と再作成の間、
anchorのunmap、管理対象scriptの更新中など）に `active:false` を送る。従来はviewerがこれを受けて
直ちに右上固定へ再配置していたため、誤用訂正候補からEndで辞典窓を開いた後のBackSpaceなど、
候補とanchorの状態が切り替わる操作で窓が一瞬右上へ飛ぶことがあった。

表示済みで、最後に認証済みleaseで隣接配置された窓は、`placed=false` の判定では移動しない。
新しい認証済みの隣接leaseが届けば移動し、非表示後の次回表示は従来どおり最大1000msの初回待機後に
右上固定へfallbackする。この維持はlease更新を延長・復活させるものではなく、画面構成変更や、
`active:false`・曖昧なgeometry・lease期限切れ・KWin owner交代などで認証済みleaseが失われた後も、
窓が表示され続ける限り最後の配置が残ることを意味する。その位置は長時間維持され、画面変更後は
画面外または意図しない位置になる可能性がある。画面変更を別途監視して再配置する処理はなく、
移動契機は新しい認証済みleaseか、いったん非表示にして次に表示する境界である。
leaseの1500ms期限、KWin ownerの同一UID検査、単一画面条件、曖昧な場合の拒否は変更しない。
過去の候補矩形を新しい配置に再利用したり、geometryの新しい取得元を追加したりするものではない。

## 2026-10-24 候補なしのnative Wayland配置: anchor実装、実機受入待ち

### 初回表示前の位置待ち

利用者から「一瞬端に出てからカーソル追従する」と報告があった。従来は表示要求を受けた時点でleaseがなくても固定位置へmapし、非同期でgeometryが届いてから隣接位置へ移していた。初回表示は、表示境界後の認証済geometryを受けて配置を適用するまで保留する。表示済みの内容更新ではhide／再mapしない。

待機はevent loopを止めず、最大1000ms。取得不能・隣接配置不能では固定位置へfallbackする。hide／close／不正messageは待機も取り消すため、遅い応答で窓が復活しない。同一待機中の内容更新では最初の期限を延長しない。位置情報が1000msより遅い場合まで初回隣接表示を保証するものではない。実機でのちらつき解消は別途目視確認が必要。

`ATOK_DETAIL_KWIN_PLACEMENT=ON` のbuildで、非表示Endの詳細を表示している間だけ、Fcitxの既存Wayland接続上に透明1×1のinput-panel v1 overlayを作る。これは画面絶対caret座標をFcitxから取得する方式ではない。**KWinがcaret基準で配置した窓のgeometry**を、既存の認証済KWin script／lease経由でviewerへ渡す。viewerの配置計算やleaseの認証・期限・曖昧時拒否は変更しない。

- 対象はfrontend `wayland`、current UI `classicui` または `kimpanel`、focusとsnapshotが有効で候補が非表示、詳細が実際に表示中、同じFocusGroupの接続が一意、候補・aux・server-side preeditが空の場合だけ。client preeditは入力先で描くため除外しない。ClientSideInputPanel／custom UI／v2／XWayland／不明経路ではanchorを作らない。kimpanelでも、同じ条件（候補非表示、候補一覧・aux・server-side preeditが空、client側panelでない）を満たす場合だけ対象とする。
- 追加surfaceはARGB全ゼロ・空input regionで、focusや入力を受け取らない。候補UIが戻る前に破棄する。定期STATEで同一hidden詳細を保持するときは、anchorも毎回作り直さない。確定・取消し・focus/context変更・接続終了・詳細失敗・addon終了では破棄する。
- Wayland displayは借用し、Fcitxが所有する接続をdisconnect／dispatch／roundtripせず、display user dataも変更しない。自分のregistry・proxy・shmだけを所有する。通常接続にAPIを公開するようKWinの制限を緩和していない。
- `component=anchor event=state` は固定分類frontend／UI、eligible、接続一致数、mapped、panel_empty、単調時計だけを記録する。mappedはprotocol上のbuffer commitまでを表し、viewerの配置診断や目視結果とは分けて扱う。`connections=0` や `ui=other` 等を見て、同じ実機採取の繰り返しではなく未対応条件を切り分ける。

製品なし実KWin **6.6.6** で、**productionの `DetailAnchorConnection` 自体**を合成text-input clientと組み合わせ、次を親独立でも確認した:

| 操作 | client bufferの原点 | caret（client内） | 実測panel geometry |
| --- | --- | --- | --- |
| 候補相当panel | (100,100) | (30,40,2,18) | (130,158,160,40) |
| production anchorへ切替 | (100,100) | (30,40,2,18) | (130,158,1,1) |
| caret移動 | (100,100) | (70,90,2,18) | (170,208,1,1) |
| 入力先の窓移動 | (300,250) | (70,90,2,18) | (370,358,1,1) |
| 候補相当panelへ復帰 | (300,250) | (70,90,2,18) | (370,358,160,40) |

各表示段階のpanelは1枚、clientはactiveを維持し、unmap／text-input disable／client破棄後は0枚。これは低level surfaceと所有権引継ぎの合成試験であり、**実Fcitx classicuiと製品LE、Kate／Konsoleを組み合わせたGUI受入ではない**。その最終確認は利用者が [手動受入手順](detail-window-desktop-test.md#非表示endのwayland-anchorを実機確認する際の手順) で行う。XWayland横配置は範囲外のまま、通常入力と音声は維持する。

再実行はregistry用と同じ隔離条件で、`Dockerfile.kwin-isolated` を更新してbuildした `atok-kwin-isolated:panel-resolute` imageから `python3 tests/probe/test_kwin_panel_isolated.py` を実行する。helperとprotocol codeのコンパイル先もコンテナの専用temp directoryで、製品資産は不要。`kwin_panel_observer.js` と `kwin_panel_move_once.js` は自分の合成窓だけを観測・移動する**隔離試験専用script**であり、実機へ読み込まない。

試験初期にreadyForPaintingをJSから読めると誤認して3回失敗し停止した。親レビューでKWinには該当Q_PROPERTYがなくsignalだけが公開されていることを確認し、unknownとfalseを区別するよう試験側を訂正した。既存のproduction geometry scriptもその区別を行っており変更していない。geometry／focus／panel数の期待値や安全検査を緩めたものではない。

## 2026-10-24 候補窓なしのEndの配置は未対応

### 候補窓に依存しない経路の再調査

取り込み済みの実機採取 `29300db`（`20261024T085743Z-0bb6a36e`）では、cursor 13件すべてが `frontend=wayland`、`relative_rect=0`、`coordinate_space=unspecified`、`rect_valid=0`。hiddenのSTATE保持は7件、固定配置は9件、候補窓横配置は4件だった。最初の非表示Endは表示から確定まで約14.8639秒保持されている。アプリ別の操作記録・目視結果はないため、Kate／Konsoleそれぞれの受入成功とは扱わない。

公開ソースの参照点はKWin `8dfcb9b21b20c71d3d0bd39634be02d23433340d`（Plasma/6.6）、Fcitx5 `456ff901705de75a979fa4b75b4be35edc73aeb9`（master）。実機のbuildとの同一性は未確認。

| 経路 | 確認した制約と判断 |
| --- | --- |
| KWin script／VirtualKeyboard D-Bus | 調査した公開APIには入力caret矩形がない。マウス位置・active窓の矩形は代用品にしない。内部 `InputMethod::cursorRectangle()` はtext-inputの矩形とfocused windowのbuffer位置から算出されるが、その存在だけでscriptから読めるわけではない。 |
| 別viewerの通常Wayland接続でinput-panel v1 | `src/wayland_server.cpp` のglobal filterは `zwp_input_panel_v1` と `zwp_input_method_v1` を専用 `inputMethodConnection()` に限定する。同じUIDや同じsocket名でも専用接続にはならない。直接利用できる前提を置かない。 |
| input-method v2 popup | Fcitxはv2 frontendでは `getInputMethodV2()` と `getInputPopupSurface()` を使う。今回の実機frontendはv1の `wayland` であり、このAPIへ置き換えるだけでは解決しない。KWinのv2 manager対応は実registryでも別途確認する。 |
| Fcitx既存接続の再利用 | Wayland moduleの公開callbackは `wl_display *` とFocusGroupを渡し、登録時点で既存接続も通知する。classicuiもその接続からinput-panel v1を作るため、addon内で使える可能性はある。ただし別processへ同じsocket FDを複製して独立したWayland clientとして共有する設計ではない。既存event queue／proxy／接続寿命の所有権を維持する必要がある。 |
| 追加のinput-panelをanchorにする | KWinの `InputPanelV1Window` は構築時に `InputMethod::setPanel(this)` を呼び、`setPanel()` は前のpanelを `destroyWindow()` する。候補窓と独立した2枚を安全に共存させられるとはいえない。classicuiは非表示化でpanelとsurfaceを破棄するが、表示再開・切替との競合は未検証。 |

次の有望な調査対象は、**Fcitx接続上で単一panelの所有権を調整する方式**。既存候補panelと独立に2枚目を作る実装は避ける。単一surfaceへの統合、または候補がない間だけの明示的な所有権引継ぎのどちらも、候補再表示・focus変更・取消し・接続再生成・終了時の復帰を隔離環境で先に検証する必要がある。現時点で方式の採用や製品コード変更は行っていない。

KWin upstreamには `autotests/integration/inputmethod_test.cpp::testOverlayPositioning()` があり、caret＋window位置へのoverlay配置、画面端の補正、入力先のactive維持を検査している。ただしこれは**上流テストの内容を読んだ結果**であって、本リポジトリでの実行成功や候補panelとの共存の証拠ではない。

隔離検証は段階を分ける:

1. 実KWinのvirtual backendを専用D-Bus・fresh HOME・専用runtimeで起動し、通常接続／専用inputmethod接続のregistryを比較する。ホストのdisplay・bus・device・HOME・製品資産はmountしない。既存 `Dockerfile.kwin-probe` のNode mock試験と混同しない。
2. 製品なしの合成text-input clientから既知のcaret矩形を送り、overlayが位置変更と窓移動に追従するか、focusを奪わないかを観測する。protocolのregistry公開だけではここまで成功とはいえない。
3. 候補相当panel→非表示→詳細相当panel→候補相当panelの所有権移行と、focus変更・disable・切断・teardownを試す。2枚同時の置換挙動も否定試験に含め、前panelの破棄を正常な共存と解釈しない。
4. 上記を通った方式だけFcitxの実接続とclassicuiで試し、その後に利用者の実機でKate／Konsoleを個別確認する。音声・通常入力・既存候補横配置は保持する。実機で同じ診断を取り直すだけの依頼はしない。

### 実KWin registry比較の結果と再実行

第1段階は製品なしのUbuntu 26.04コンテナ、実KWin **6.6.6** で確認した。`kwin-wayland=4:6.6.6-0ubuntu0.1`、`wayland-utils=1.3.0-1`、`dbus-daemon=1.16.2-2ubuntu4`。

| registry interface | 通常接続 | KWin専用inputmethod接続 |
| --- | --- | --- |
| `wl_compositor` | あり | あり |
| `zwp_input_panel_v1` | なし | あり |
| `zwp_input_method_v1` | なし | あり |
| `zwp_input_method_manager_v2` | なし | なし |

この表は**4種類に絞った観測結果**であり、通常接続に他のprotocolが一切ないという意味ではない。専用接続はKWinの `--inputmethod` で起動したhelperが継承し、既存FcitxやホストGUIは使わない。caret入力clientもpanel surfaceもまだ作成しないため、追従・focus・共存は未検証。

既存の製品なし開発base `atok-x3-fcitx5:detail-layer-qt6` が必要。依存取得はbuild時のみnetworkを使用する。

```sh
docker build -f tools/docker/Dockerfile.kwin-isolated \
  -t atok-kwin-isolated:resolute tools/docker
docker run --rm --network none --cap-drop ALL \
  --security-opt no-new-privileges --user 1000:1000 \
  -e ATOK_ISOLATED_KWIN_TEST=1 -e PYTHONDONTWRITEBYTECODE=1 \
  -v "$PWD:/work:ro" -w /work atok-kwin-isolated:resolute \
  python3 tests/probe/test_kwin_registry_isolated.py
```

image内の `kwin_wayland` のfile capabilityはbuild時に除去する。ホストのcapability変更やDockerへの権限追加ではない。runnerはfresh HOME／XDG directory、private D-Bus、virtual backendとsoftware renderingを使用し、出力を排他的に作成する。隔離opt-inなしでは実行を拒否する。起動失敗時はコンテナ内 `/tmp/opencode/atok-kwin-isolated-failure-*.log` へ製品なしKWinの診断を残す。通常の `--rm` ではそのlogも消えるため、失敗調査で保持が必要な場合だけ、ホストのdesktopとは無関係な専用証跡directoryを用意する。

親独立実行の証跡は `/tmp/opencode/atok-kwin-registry-parent-real-20261024-01.log` と `/tmp/opencode/atok-kwin-registry-parent-result-20261024-01.log`。権限を追加せず成功したが、KWinのversion／help取得時にreal-time priority要求の拒否とQThreadStorageの終了時warningが出た。検査対象のregistry・private bus・fresh HOMEは成功し、warningを理由にホスト権限を緩和していない。

参照:

- [KWin global filter](https://github.com/KDE/kwin/blob/8dfcb9b21b20c71d3d0bd39634be02d23433340d/src/wayland_server.cpp)
- [KWin InputMethod](https://github.com/KDE/kwin/blob/8dfcb9b21b20c71d3d0bd39634be02d23433340d/src/inputmethod.cpp)
- [KWin input-panel window](https://github.com/KDE/kwin/blob/8dfcb9b21b20c71d3d0bd39634be02d23433340d/src/inputpanelv1window.cpp)
- [Fcitx classic Wayland input window](https://github.com/fcitx/fcitx5/blob/456ff901705de75a979fa4b75b4be35edc73aeb9/src/ui/classic/waylandinputwindow.cpp)
- [Fcitx Wayland公開API](https://github.com/fcitx/fcitx5/blob/456ff901705de75a979fa4b75b4be35edc73aeb9/src/modules/wayland/wayland_public.h)
- [Fcitx WaylandIM公開API](https://github.com/fcitx/fcitx5/blob/456ff901705de75a979fa4b75b4be35edc73aeb9/src/frontend/waylandim/waylandim_public.h)

利用者の追加確認: 症状はKateとKonsoleで発生し、いずれもnative Wayland。配置対応はnative Waylandを対象とし、現状未対応のXWayland候補窓横配置は今回の対応範囲から外す。これは配置の範囲指定であり、XWaylandでの通常入力や音声を無効化する方針ではない。なお、アプリがnative WaylandであることだけでFcitxのfrontend種別や有効な座標系までは確定しない。

利用者から、候補窓がない状態のEndで詳細がカーソル位置に出ないとの報告を受けた。現在のviewerは表示中のinputMethod窓のgeometry leaseを使うため、候補窓がなければ固定位置へ戻る。定期STATEによる詳細消失とは別問題であり、寿命の修正だけで配置も直ったとは扱わない。

公開ソースで確認した制約:

- Fcitxの `InputContext::cursorRect()` は全frontendで有効な画面絶対座標ではない。`RelativeRect` を持つ経路もある。Wayland v1の `waylandimserver.cpp` には入力カーソル矩形の受信処理がなく、flagがないことだけで有効な座標と判断してはならない。
- KWin Plasma/6.6の内部 `InputMethod::cursorRectangle()` は存在するが、`VirtualKeyboardDBus` の公開propertyにも `WorkspaceWrapper` のscript APIにも公開されていない。`workspace.cursorPos` はマウスポインタであって文字入力のカーソルではない。
- 非表示になった最後の候補窓矩形を無期限に再利用すると、入力先の移動・変更後に誤配置する。既存leaseの期限・曖昧時の拒否を緩める解決策は採らない。

## 2026-10-28 校正解説paneの配置

`--pane explain` は通常detailとは別の `org.atokx3.DetailPlacement.explain`
service/object path と専用KWin script DESTを使う。通常detailの既存service名は維持する。
解説表示中もWayland anchor policyの対象になるが、従来のfocus・対象UI（classicui／kimpanel）・
空panel・接続一意性・snapshot非表示条件は変えない。表示／非表示／失焦後にanchorを同期する。

lease schema、同一UID/KWin owner確認、鮮度期限、および複数可視input-method窓を曖昧として
inactiveにする安全方針は変更しない。このため両pane同時表示や候補panelとの重複位置が
発生しないことは保証しない。Dockerのbus/build回帰はnative Wayland/KWin実機での配置成功を
証明しない。実機入力経路での確認は利用者の手動試験が必要。

今後は入力経路別に有効な座標またはcompositorによる入力カーソル基準のpopup配置経路を確認する必要がある。全Wayland方式で不可能と結論したわけではないが、現在の候補矩形通知だけでは解決しない。ホストのFcitx／KWin設定や既存UIの表示状態を変更する回避策は実施していない。

確認した公開ソース（2026-10-24）:

- https://github.com/fcitx/fcitx5/blob/master/src/frontend/waylandim/waylandimserver.cpp
- https://github.com/KDE/kwin/blob/Plasma/6.6/src/inputmethod.h
- https://github.com/KDE/kwin/blob/Plasma/6.6/src/virtualkeyboard_dbus.h
- https://github.com/KDE/kwin/blob/Plasma/6.6/src/scripting/workspace_wrapper.h

## 2026-10-20 実機報告と追加probeの目的

`report/kwin-candidate-geometry-20261020`（`36ec2ac`）の報告を取り込んだ。
実機でinputMethod窓の矩形を観測でき、Endによる用例表示と `79x274` → `459x304`、
Enter確定とhidden／removedの時刻が対応した。詳しくは `docs/evidence/REPORT.md`。
ただし窓ごとのIDがない旧probeでは、候補と用例が同一窓か、複数窓かは確定していない。
`x=820 ↔ 846` の反復もあるため、単一の矩形をそのまま配置先に使う段階ではない。

次のprobeでは各追跡窓に実行内だけの連番 `windowId` を付け、全イベントに `elapsedMs` を付ける。
同じIDの矩形変化か、別IDのイベントが混ざっているか、破棄・再作成があるかを調べる。
IDはKWinの識別子でもATOK候補である証明でもない。揺れは補正せず記録し、
viewer横配置や候補コメント抑制は引き続き別の実装課題とする。
各geometryは通知時点の値であり、途中の矩形がすべて実際に描画されたとまでは判断しない。

## 2026-10-20 追加実機報告と横配置試験の範囲

`4a72bdf` を取り込み、x=820↔846が同じwindowId=2の矩形変化であり、
End後の79x274→459x304も同じ追跡窓であることを確認した。
同じ窓の公開矩形を追う材料が得られたため、利用者の了承を受けて横配置の試験実装へ進む。

- 初版は単一画面に限定する。VMでは複数モニターの実機確認ができないため、
  複数出力を検出したら従来の固定配置へ戻す。未試験の複数出力対応を暗黙に有効化しない。
- 座標取得専用scriptは一時loadとし、候補窓も入力先アプリも移動・activateしない。
  元のprobe v2は観測用として残す。新scriptはgeometryのみをviewerへ送る。
- 受信口はsession busのKWin ownerと同一UIDに限定し、普通のqdbusや他の同UIDプロセスからの
  送信は受理しない。これはbus名のownerを信頼する方式であり、実行バイナリの署名検証ではない。
- データの1500ms lease、対象1窓への限定、サイズと座標の検査、単一出力とwork areaへの包含を条件にする。
  通常は右隣、収まらなければ左隣、上下はwork areaへ補正する。
  対象が曖昧・無効・不明・期限切れ、あるいは左右どちらにも収まらなければ右上固定へ戻す。
- KWin scriptの所有者だけでは「ATOK候補窓」を証明できない。
  利用者がFcitxの候補表示と対応を確認した環境での任意試験であり、仮想キーボード等との競合はfallbackとする。
  focus保持や候補寿命を変更せず、座標通知からviewerを開いたり閉じたりしない。

ビルド・一時有効化・VM受入と復旧の手順は `docs/detail-window-adjacent-trial.md` に記載する。

## 2026-10-20 公開ソース調査時点の結果（当時は実装・実機probe未実施）

利用者から、通常Qt版は消失が続く一方、layer版は表示できたとの報告を受けた。
layer方式を維持し、候補窓横配置を優先して調査。情報取得はMCP web-and-fileを使用した。

結論: **「Waylandだから座標取得は一切無理」ではない。KWinスクリプト経由には実現可能性がある。**
ただしKWin固有の任意連携が必要で、現在の実機の候補窓を実際に識別できるかは未確認。
常用スクリプトの有効化・KWin設定変更をエージェントが自動で行うものではない。

## 公開ソース上で確認できた根拠

- Fcitx `src/ui/kimpanel/kimpanel.cpp` の `Kimpanel::update()` は、KDEのWayland／XWaylandの条件下で
  候補表示をclassicuiへ渡す実装。Plasma風の見た目だけでkimpanelが候補を描いているとは判断できない。
  kimpanelのSetSpotRect系はカーソル位置を送る要求であり、実際の候補窓矩形の返答ではない。
- Fcitx `src/ui/classic/waylandinputwindow.cpp` はWayland v1でinput-panel overlayを使用。
  v2には別のinput-popup経路もあるため、全frontendを同じ窓種別として扱わない。
- KWin Plasma/6.5およびPlasma/6.6の `InputPanelV1Window::isInputMethod()` はtrue。
  `Window` は `inputMethod` と `frameGeometry` をQt propertyとして公開し、`frameGeometryChanged` を持つ。
- KWin Plasma/6.6の `WaylandServer::initWorkspace()` はinput-panel窓をregisterWindowへ接続。
  `Workspace::addWaylandWindow()` は窓をwindows一覧へ追加し、スクリプトの `workspace.windowList()` は
  その一覧を返す。`windowAdded`／`windowRemoved` もスクリプトへ転送される。
- 同版の `InputPanelV1Window::resetPosition()` は、カーソル矩形と表示領域から候補窓の
  上下反転・画面端補正を実施する。**補正後の候補窓矩形を参照する**案なら、その計算の推測を避けられる。
- スクリプトには `callDBus` がある。座標だけを私有の受信側へ渡し、layer viewerの出力選択と
  anchor／marginを更新する構成が候補。KWinの窓移動APIでlayer窓を強制移動する方式は前提にしない。
- VirtualKeyboard D-Bus公開propertyはavailable／enabled／active／visible等で、候補矩形の公開ではない。
  `queryWindowInfo` は対話的な窓選択なので、自動追従の手段にはしない。

## 次に行うべき検証

1. 対象実機のKWin／Fcitx版と候補表示の経路を確認する。
2. 利用者が一時的に読み取り専用のKWin probeスクリプトをロードし、候補窓に対応する
   `inputMethod`／表示状態／矩形更新だけを観測する。タイトル・入力文字・候補本文・他アプリ一覧は採取しない。
   窓移動・focus変更・常設設定変更は行わず、試験後にunloadする。
3. 候補窓の生成・破棄、上下反転、別画面への移動を追えるなら、その実機経路向け連携を実装する。
   inputMethod=trueだけでは仮想キーボード等も含むので、Fcitxとの対応確認と曖昧時のfallbackが必要。
4. 横配置は右→左→上下等の順に空き領域を評価し、候補窓と重ならない位置を選ぶ。
   出力の原点、論理座標、倍率、小画面を考慮し、配置更新でfocusを奪わないことを再試験する。
5. 連携が使えない経路では、信用できるカーソル座標があれば回避配置、それもなければ画面端配置。
   相対カーソル座標を画面絶対座標と誤認しない。画面端配置だけで「カーソルを必ず避ける」とは主張しない。

これはソースに基づく実現可能性評価であり、実機での座標取得・横配置成功は未確認。
Fcitx／KWin本体のpatchは現段階で必須とは考えていない。まず一時probeで可否を絞る。

## 参照

- https://github.com/fcitx/fcitx5/blob/master/src/ui/kimpanel/kimpanel.cpp
- https://github.com/fcitx/fcitx5/blob/master/src/ui/classic/waylandinputwindow.cpp
- https://github.com/KDE/kwin/blob/Plasma/6.5/src/window.h
- https://github.com/KDE/kwin/blob/Plasma/6.6/src/window.h
- https://github.com/KDE/kwin/blob/Plasma/6.6/src/inputpanelv1window.h
- https://github.com/KDE/kwin/blob/Plasma/6.6/src/inputpanelv1window.cpp
- https://github.com/KDE/kwin/blob/Plasma/6.6/src/wayland_server.cpp
- https://github.com/KDE/kwin/blob/Plasma/6.6/src/workspace.cpp
- https://github.com/KDE/kwin/blob/Plasma/6.6/src/scripting/workspace_wrapper.cpp
- https://github.com/KDE/kwin/blob/Plasma/6.6/src/scripting/scripting.cpp
- https://github.com/KDE/kwin/blob/Plasma/6.6/src/virtualkeyboard_dbus.h
