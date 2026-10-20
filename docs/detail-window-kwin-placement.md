# KWin候補窓との横配置連携・実現可能性調査

座標取得の実機確認には [一時probeの実行・停止手順](kwin-candidate-geometry-probe.md) を使用する。
これは矩形を観測するためのprobeであり、横配置やカーソル回避を実装するものではない。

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
