# KWin候補窓geometry読み取りprobe

## 目的と範囲

KWin 6.5／6.6のWaylandセッションで、Fcitx5の候補窓と思われる
`inputMethod=true` のwindowについて、**読み取り専用**で次だけを観測する。

- `frameGeometry` の論理座標 `x` / `y` / `width` / `height`
- 公開property `hidden` / `minimized` / `deleted` / `readyForPainting` のうち、
  そのKWin版に実在する真偽値
- 上記propertyの変更signalのうち実在するもの
- `workspace.windowAdded` / `workspace.windowRemoved` によるwindow数の変化

次は行わない。

- windowの移動、resize、raise、focus変更、activate
- 常設scriptのinstall、KWin設定の変更、shortcutの登録、hook
- D-Busの送信（probe script自身からは行わない）
- 候補本文、入力文字、window title、class/name、process id、内部window idの読み出しや出力
- 他アプリのwindow一覧の出力

`inputMethod=true` は仮想キーボード等も含む。したがって、このprobeが捉えた
windowを「ATOKの候補窓である」と断定はしない。候補窓の識別可否を実機で絞るための
一時観測である。

## 対象APIの根拠（公開ソース）

KWin `Plasma/6.5` と `Plasma/6.6` の公開ソースで確認した。

- `src/scripting/scripting.cpp`
  - plain JavaScript extensionでは `QJSEngine::ConsoleExtension` をinstallし、
    `QTimer` と `workspace` をglobalへ公開する。`print()` は前提にせず、
    probeは `console.warn()` だけを使う。
  - `ScriptAdaptor` を `/Scripting/Script<id>` に登録する。
  - `/Scripting` は `org.kde.kwin.Scripting` として登録され、
    `loadScript(filePath, pluginName)`、`unloadScript(pluginName)` を持つ。
  - `QTimer` は `ScriptTimer` で、`singleShot` / `interval` / `timeout` を使える。
- `src/scripting/org.kde.kwin.Script.xml`
  - `/Scripting/Script<id>` の `org.kde.kwin.Script` interfaceは
    `run()` と `stop()` を持つ。`run()` で初めてscript本体が評価される。
- `src/window.h`
  - `inputMethod` は `Q_PROPERTY(bool inputMethod READ isInputMethod)`。
  - `frameGeometry` は `Q_PROPERTY(KWin::RectF frameGeometry ... NOTIFY frameGeometryChanged)`。
  - `hidden` は `NOTIFY hiddenChanged`、`minimized` は `NOTIFY minimizedChanged`。
  - `deleted` は `CONSTANT` で変更signalを持たない。
  - `readyForPaintingChanged` signalはあるが、`readyForPainting` のscript向けpropertyは
    版によって有無がある。probeはpropertyが真偽値として読めた場合だけ出力する。
- `src/scripting/workspace_wrapper.h`
  - `windowList()`、`windowAdded(Window*)`、`windowRemoved(Window*)`。

参照:

- https://github.com/KDE/kwin/blob/Plasma/6.6/src/scripting/scripting.cpp
- https://github.com/KDE/kwin/blob/Plasma/6.6/src/scripting/scripting.h
- https://github.com/KDE/kwin/blob/Plasma/6.6/src/scripting/org.kde.kwin.Script.xml
- https://github.com/KDE/kwin/blob/Plasma/6.6/src/scripting/workspace_wrapper.h
- https://github.com/KDE/kwin/blob/Plasma/6.6/src/window.h
- https://github.com/KDE/kwin/blob/Plasma/6.5/src/scripting/scripting.cpp
- https://develop.kde.org/docs/plasma/kwin/

## probeの安全設計

実装は `tools/probe/kwin_candidate_geometry.js`。

- 起動時に `workspace.windowList()` を一度だけ列挙し、`inputMethod` が
  真偽値として読めるwindowだけを判定する。`true` のwindowだけ追跡する。
  propertyが無い/読めないwindowは追跡しない。
- 初期windowにも `frameGeometryChanged` を接続する。`windowAdded` で増えたwindowも
  同じ経路で追跡する。同じwindowを二重に追跡しない。
- 追跡するwindowは最大32。超える場合はfail-closedで観測を停止する。
- 出力は最大512 event（最後の `stopped` を含む）。超える場合は全signalを切断して停止する。
- `frameGeometry` の連続同値はdedupする。`x` / `y` の負値と小数サイズは許可する。
  `NaN` / `Infinity` / `null` / 数値でない値 / 極端に大きいrectは、
  生値を出さず固定の `geometry-invalid` eventにする。
- 自動停止は120秒。`QTimer` の `timeout` で全workspace/window signalをdisconnectし、
  window参照を捨て、timerを止める。
- window削除時はそのwindowのsignalをdisconnectし、保持参照を除去する。
- `console.warn()` だけを使う。KWinのdebug logging設定は変更しない。
- `windowList()` やsignal APIが無い/失敗しても、例外文字列を出さず固定statusで記録する。

## ログ形式

1行は必ず次のprefixで始まる。

```text
ATOK kwin-probe {"event":...}
```

`seq` はprobe内だけの連番で、windowの識別子ではない。
KWinのwindow id、title、class/name、process idは一切含めない。

### event

| event | 意味 |
|---|---|
| `startup` | 列挙結果とAPI可否。`windows=0` も正常なsnapshot |
| `geometry` | 追跡中windowの `x`,`y`,`width`,`height`（論理座標） |
| `geometry-invalid` | rectが不正。`reason` は固定 `invalid-geometry`。生値なし |
| `state` | 公開表示propertyのうち読めた真偽値。`available` は読めた個数 |
| `window-added` | 追跡対象のwindowが増えた。数値の `seq` のみ |
| `window-removed` | 追跡対象のwindowが消えた。数値の `seq` のみ |
| `stopped` | 観測終了。`reason` は `timeout` / `event-limit` / `window-limit` / `timer-unavailable` |

### startupの見方

例:

```json
{"event":"startup","schema":1,"timeoutMs":120000,"maxEvents":512,"maxWindows":32,
 "windowList":"ok","windowAdded":"connected","windowRemoved":"connected",
 "windows":42,"candidates":0,"missingInputMethod":40,"inputMethod":"available",
 "timer":"armed","seq":0}
```

- `windowList`: `ok` / `error` / `unsupported`
- `windowAdded`, `windowRemoved`: `connected` / `unsupported`
- `inputMethod`: `available` / `missing` / `unknown`
- `windows=0` は「window一覧が空だった」という観測であり、0件一致とは別。
- `inputMethod=available` かつ `candidates=0` は「APIはあるが、その時点で
  `inputMethod=true` のwindowが無い」という意味。
- `inputMethod=missing` は「windowはあるが、どのwindowからもpropertyを読めない」。
  これは0件一致とは区別する。
- `timer=unavailable` の場合は自動停止できないため、その場でfail-closed停止する。

### stateの見方

`hidden` / `minimized` / `deleted` / `readyForPainting` は、そのKWin版で
真偽値として読めたものだけが入る。**欠けている項目は「不明」**であり、
`false` と同一視しない。`deleted` は6.6では定数propertyで変更signalが無い。
`readyForPainting` も版によっては読めない。

## 開発コンテナでの確認

Node.js入りの専用imageを次のようにbuildする。networkが必要なのはこのimageの
依存取得時だけ。

```sh
cd "/home/khiyowa/ATOK for Linux X3/atok-x3-fcitx-connector"
docker build -f tools/docker/Dockerfile.kwin-probe \
  -t atok-kwin-probe-test:bookworm tools/docker
```

mock workspaceによる寿命・dedup・上限・privacy試験は、networkなし・repo読取専用・
UID 1000で実行する。

```sh
docker run --rm --network none -u 1000:1000 \
  -e PYTHONDONTWRITEBYTECODE=1 \
  -v "$PWD:/work:ro" -w /work atok-kwin-probe-test:bookworm \
  sh -c 'node --check tools/probe/kwin_candidate_geometry.js &&
         node tests/probe/test_kwin_candidate_geometry.js &&
         python3 -m unittest tests.unit.test_kwin_candidate_probe tests.unit.test_kwin_probe_audit'
```

**このmock試験PASSは、実KWinで座標が取れる証明ではない。**
確認できるのは、公開APIの使い方、寿命、上限、privacyがfixture上で破綻しないことまで。

## 実機での一時probe手順（利用者操作）

前提:

- Plasma 6.5系または6.6系のKWin Waylandセッション。
- 下のrepository pathは実際の配置に読み替える。
- 常設scriptのinstallやKWin設定変更はしない。load/run/unloadだけを一時的に行う。
- 既存の入力メソッド設定、環境変数、自動起動は変更しない。

### 1. qdbusと版を確認

```sh
cd "/home/khiyowa/ATOK for Linux X3/atok-x3-fcitx-connector"

if command -v qdbus6 >/dev/null 2>&1; then
  QDBUS=qdbus6
elif [ -x /usr/lib/qt6/bin/qdbus ]; then
  QDBUS=/usr/lib/qt6/bin/qdbus
else
  echo "qdbus6 not found"; exit 1
fi

kwin_wayland --version || true
plasmashell --version || true
```

### 2. ログ監視を別terminalで開始

```sh
journalctl --user -b -f -o cat | grep --line-buffered 'ATOK kwin-probe'
```

debug loggingが抑止されている環境では何も出ないことがある。これは
「座標が取れない」という結論ではない。KWin/Qtのlogging ruleで
warningが抑制されていないかも併せて確認する。

### 3. 一時loadとrun

plugin名は1回限りの一意な名前にする。既に同じ名前がloadされていないか先に確認する。

```sh
NAME="atok-kwin-probe-$(date +%Y%m%d-%H%M%S)-$$"
JS="$(pwd)/tools/probe/kwin_candidate_geometry.js"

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

"$QDBUS" org.kde.KWin "/Scripting/Script${ID}" \
  org.kde.kwin.Script.run
```

`loadScript` が `-1` を返した場合は**runしない**。既に同名がloadされている場合も
runしない。`isScriptLoaded` が `true` なら、以前のprobeが残っていないか確認し、
下記unloadを先に行うか、別の名前を使う。

必要ならobjectのinterfaceを確認できる。

```sh
"$QDBUS" org.kde.KWin "/Scripting/Script${ID}" \
  org.freedesktop.DBus.Introspectable.Introspect
```

`org.kde.kwin.Script` の `run` / `stop` が見えること。
KWin設定の全scriptを一括起動する `org.kde.kwin.Scripting.start` は**使わない**。

### 4. 観測する操作

次を順に行い、その時刻をメモする。開始前に入力先アプリを用意しておく。

1. Ｒ漢のローマ字入力で `taishou` → Space → Space とし、候補窓を表示する。
2. 上下キーやSpaceで候補を移動する。位置・サイズが変わらなければgeometryログが増えなくても正常。
3. 用例のある候補でEndを押す。これは別窓の表示操作であり、候補を閉じる操作ではない。
4. Returnで確定し、候補窓が閉じた時のログを確認する。
5. もう一度候補を出し、Escで取消す。取消しが段階的な場合は候補窓が閉じるまで確認する。
6. 未確定入力を終えてから入力先アプリを画面端へ配置し、そこで再び候補を出す。
   入力カーソルの位置も画面下端／右端に近づけ、上下反転・画面端補正による矩形の違いを確認する。
   候補を選び直すだけでは入力カーソル位置は移動しない。
7. 候補を出したまま別アプリへfocusを移し、候補窓終了のログを確認する。
8. native WaylandのアプリとXWaylandのアプリを**別々に**試す。
   XWaylandかどうかはアプリ側の実行環境で判断し、probe側では判定しない。

同じwindowでgeometryが変わらない限り、連続logは出ない。
`window-added` の後に `geometry`、`window-removed`、`state` の変化を確認する。

### 5. 停止とunload

probeは**120秒で自動的に観測を止める**。これはscript objectをD-Busから
unloadする処理とは別である。最後に必ず一時scriptをunloadする。

```sh
"$QDBUS" org.kde.KWin /Scripting \
  org.kde.kwin.Scripting.unloadScript "$NAME"
```

`true` が返れば終了。`false` の場合は名前を確認して再試行する。

```sh
"$QDBUS" org.kde.KWin /Scripting \
  org.kde.kwin.Scripting.isScriptLoaded "$NAME"

"$QDBUS" org.kde.KWin /Scripting \
  org.kde.kwin.Scripting.unloadScript "$NAME"
```

それでも残る場合は、返っていたIDに対して `stop` を試す。

```sh
"$QDBUS" org.kde.KWin "/Scripting/Script${ID}" \
  org.kde.kwin.Script.stop
"$QDBUS" org.kde.KWin /Scripting \
  org.kde.kwin.Scripting.unloadScript "$NAME"
```

`stop` の後も `isScriptLoaded` が `true` のままなら、名前を控えて利用者へ共有する。
KWinの再起動やログインし直しをエージェントが勝手に行わない。

`kwriteconfig`、`kpackagetool6` によるinstall/reconfigure、Fcitxの再起動は不要で、
このprobeでは行わない。専用のPython CLI launcherも用意しない。

## 共有してほしいもの

- `ATOK kwin-probe` で始まる行のコピー（候補本文などは含まれない）
- KWin / Plasma / Fcitx5の版
- 再現時刻と、どの操作（表示、画面端、Space、End、Esc、別アプリ、Wayland/XWayland）で
  どのeventが出たか
- `startup` の `windowList` / `inputMethod` / `candidates` / `timer`
- 最後の `stopped` の `reason`

`startup` すら出ない場合は、scriptのrun失敗、logging抑制、別KWin sessionへの接続などを
切り分ける。**ログが出ないことだけを根拠に「座標取得不可」と断定しない。**
`inputMethod=true` のwindowが見つからない場合も、候補窓がworkspaceのwindow一覧に
出ていない、候補がまだ生成されていない、別surface種別である等の可能性が残る。
このprobeの結果だけで候補窓の識別や横配置の成否を確定しない。

## 制約

- `frameGeometry` はKWinが公開する論理座標のframe矩形であり、候補本文の表示領域や
  Fcitx内部のanchorそのものではない。
- `inputMethod=true` はATOK候補窓の十分条件ではない。
- ログの `seq` はイベント連番のみで、窓ごとの識別番号は付けていない。
  同時に複数の入力メソッド窓がある場合は各矩形と表示状態を一意に対応付けられないため、
  その結果から候補窓を断定せず、同時表示の有無を併せて報告する。
- 本probeは観測のみで、候補窓とviewerの横配置、候補コメントの二重表示解消、
  focus保持の実装は含まない。
- 開発コンテナのmock PASS、Node.jsでの構文確認、隔離試験は実KWinの証明ではない。
