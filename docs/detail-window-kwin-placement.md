# KWin候補窓との横配置連携・実現可能性調査

座標取得の実機確認には [一時probeの実行・停止手順](kwin-candidate-geometry-probe.md) を使用する。
これは矩形を観測するためのprobeであり、横配置やカーソル回避を実装するものではない。

## 2026-10-24 候補窓なしのEndの配置は未対応

利用者の追加確認: 症状はKateとKonsoleで発生し、いずれもnative Wayland。配置対応はnative Waylandを対象とし、現状未対応のXWayland候補窓横配置は今回の対応範囲から外す。これは配置の範囲指定であり、XWaylandでの通常入力や音声を無効化する方針ではない。なお、アプリがnative WaylandであることだけでFcitxのfrontend種別や有効な座標系までは確定しない。

利用者から、候補窓がない状態のEndで詳細がカーソル位置に出ないとの報告を受けた。現在のviewerは表示中のinputMethod窓のgeometry leaseを使うため、候補窓がなければ固定位置へ戻る。定期STATEによる詳細消失とは別問題であり、寿命の修正だけで配置も直ったとは扱わない。

公開ソースで確認した制約:

- Fcitxの `InputContext::cursorRect()` は全frontendで有効な画面絶対座標ではない。`RelativeRect` を持つ経路もある。Wayland v1の `waylandimserver.cpp` には入力カーソル矩形の受信処理がなく、flagがないことだけで有効な座標と判断してはならない。
- KWin Plasma/6.6の内部 `InputMethod::cursorRectangle()` は存在するが、`VirtualKeyboardDBus` の公開propertyにも `WorkspaceWrapper` のscript APIにも公開されていない。`workspace.cursorPos` はマウスポインタであって文字入力のカーソルではない。
- 非表示になった最後の候補窓矩形を無期限に再利用すると、入力先の移動・変更後に誤配置する。既存leaseの期限・曖昧時の拒否を緩める解決策は採らない。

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
