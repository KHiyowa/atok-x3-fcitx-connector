# コンテナ内X11入力clientからのATOKパレット・設定画面起動

調査日: 2026-10-05。branch: `investigate/propertyaux-startup`、起点: `33facd5`。
前段: `../propertyaux-server-2026-10-05/README.md`。製品／connector実装変更なし。

## 結論

**VMやUbuntu 20.04を使わず、現代ホスト上のDebian 13コンテナ＋Xvfbで、旧ATOK
パレットと製品設定画面の描画まで成功した。**

- 同梱32bit `iiim-xbe` と `xiiimp.so.2` を用意してXIM frontendを起動。
- XIM対応clientはコンテナの64bit xterm。XIM serverを `iiimx` に限定。
- 製品 `atokx3aux.so → atokx3auxd → BasicAux` の自動起動を観測。
- Ctrl+F12で `PropertyAux` が通常起動し、「ATOK プロパティ」が720×583、
  **`Map State: IsViewable`** になった。設定項目の描画も画像で確認。
- 別fresh試験で **ATOKパレットのメニュー → プロパティ（環境設定）** からも起動成功。
  6タブ、項目tree、選択肢、OK／キャンセル／ヘルプ等の実描画を確認した。

前段の単独PropertyAux／単独auxd起動では足りなかったが、通常XIM入力clientを含めた
経路なら表示できる。この構成が、再実装前の旧GUI通信観測の比較対象になる。
GTK2依存を剥がした結果や、ホストKDE/Waylandでの表示成功ではない。
設定保存、Get/Save/Finish仕様の確定、Qt移植は今回も行っていない。

## 環境

前段imageへ、Docker buildで以下を追加した（ホストへの導入なし）：

```text
xterm xdotool imagemagick fonts-noto-cjk locales
libxaw7:i386 libxtst6:i386 libxpm4:i386
localedef -i ja_JP -f UTF-8 ja_JP.UTF-8

image: atok-propertyaux-x11-investigation:20261005
ID: sha256:6a113ed54890d117a7f6808b840f37b41a755a71a5ab3cb12d29b81587bf7472
```

同梱 `iiimf-x-trunk_r3104-js3.i386.tar.gz` を新規コンテナtmpfsへ展開した。
iiimx、iiim-xbe、xiiimp.so.2はELF32/i386。今回はwatchdogのiiimx実行ファイルではなく
**iiim-xbeを直接起動**し、サーバー起動や再起動をwatchdogに任せなかった。

`/usr/lib/iiim` にも16MiBのtmpfsを設け、展開したfrontend/libraryへのsymlinkと、
`le → /assets/root/usr/lib/iiim/le` を作成。stock binaryが参照する絶対pathを
コンテナ内だけで成立させた。製品treeやホストの `/usr/lib` は変更していない。

## 安全境界

- network=none、read-only rootfs、UID/GID1000、capabilityなし、no-new-privileges。
- pids=128、memory=768MiB。HOME=/tmp、新規 `/var/lib/iiim` のtmpfs storeのみ。
- 製品、config、LE、up2 runtime、passwd fixture、調査scriptはread-only mount。
- 前段同様のcore/de overlay・libnsl single-file mount・IIIMF library展開を使用。
- ホストのFcitx、IM環境変数、X11/Wayland socket、session bus、実HOMEには接続しない。
- Xvfb :99、1280×900×24、`-nolisten tcp`。window managerなし。
- xdotool操作は**コンテナ内Xvfbだけ**に送信。実デスクトップの自動操作ではない。
- 設定checkbox／comboは変更せず、OK／初期値復元／保存は押していない。
- 描画画像とsyscall traceだけを専用の外部一時directoryへ出力。store本体は破棄。
- 全試験は別freshコンテナ。以前の証跡・試験storeを上書き／再利用していない。
- 終了は調査process groupへSIGTERM。終了障害／入力中crashの調査ではない。

## 成功した起動経路

```text
xterm（64bit XIM client）
   │ XIM / X11
   ▼
iiim-xbe（32bit、XIM server名 iiimx）
   │ xiiimp.so.2 / IIIMP Unix socket
   ├──────────────► iiimd（32bit）→ ATOK LE / core
   │
   └─ atokx3aux.so → atokx3auxd → BasicAux（ATOKパレット）
                                       │ 設定起動操作
                                       ▼
                                  PropertyAux
                                       │ IIIMP / AUX
                                       └────────► iiimd / LE
```

これは観測したcomponent経路の要約。X11とIIIMPを横断する全通知routingや、
個別Launch payloadが解明済みという意味ではない。

### 手順

前段同様にiiimdをper-userで起動。続いてXvfbを起動し、以下をコンテナ内で設定：

```sh
export DISPLAY=:99 LANG=ja_JP.UTF-8 LC_ALL=ja_JP.UTF-8
# HOME=/tmp、library path・製品mount等は前段と同じ
/usr/lib/iiim/iiim-xbe -if atokx3 -lc_basiclocale ja_JP.UTF-8
```

`xprop -root XIM_SERVERS` は `@server=htt, @server=iiimx` を返した。
iiim-xbeは `/usr/lib/iiim/xiiimp.so.2` と `le/atokx3/atokx3aux.so` をopenし、
auxdを **`argv=["atokx3auxd", "-s7"]`** でexecした。
`-s7` の正確な意味は今回未確定。前段の無引数auxd起動と同じとは扱わない。

clientは次の条件で起動（catなので入力文字列をshell commandとして実行しない）：

```sh
XMODIFIERS=@im=iiimx xterm -u8 \
  -xrm 'XTerm*inputMethod: iiimx' \
  -xrm 'XTerm*preeditType: OverTheSpot,Root' \
  -title ATOK-Isolated-Client -geometry 80x20+100+150 -e cat
```

xdotoolでこのclientにwindowfocusし、Ctrl+Spaceを送信。パレットの描画を確認。
XIM接続によるパレットはCtrl+Space前から一部表示されており、Ctrl+Spaceだけが
表示の唯一の原因だとは断定しない。

| fresh試験 | 操作・結果 |
|---|---|
| 初回 | Ctrl+Space、短い入力試行、Ctrl+F12。PropertyAuxが自動起動、設定画面IsViewable |
| 2回目 | パレットのmenu buttonをhoverしてtooltip「メニュー [Ctrl+F10]」を確認。クリックで基本menu表示。ここでは設定項目をまだ選択していない |
| 3回目 | 同じmenuを開き、表示された「プロパティ（環境設定）(R)...」をmnemonicのrで選択。PropertyAux起動、設定画面IsViewable |

2回目のhoverで、目的のbuttonがプロパティ直結ではなく**メニュー**であると確認した。
別の保存／登録buttonを推測でクリックしていない。3回目は実際に見えたmenu項目の
mnemonicを選択した。座標は今回のパレット幅301に対してwindow内 `(width-72,15)`。
恒久的な自動GUI操作APIとしてこの座標を採用するものではない。

3回目の設定windowは720×583、+384+404、IsViewable。window managerがないため
下部が仮想screen外へ出たので、**表示成立を確認した後**にxdotool windowmoveで+50+50へ
移動し、画面全体を撮影。強制mapで成功を作ったわけではない。

## 画面と通信の観測

描画画像で、入力・変換、辞書・学習、校正支援、パレット、キー・ローマ字、
電子辞典検索の6タブと、入力・変換の項目tree／基本設定controlsを確認した。
表示された値がすべてサーバーから正しく取得されたか、全tabが操作できるかは未検証。

auxd配下でversion検査とは別に、次の通常起動を観測：

```text
execve("/opt/atokx3/lib/client/xaux/PropertyAux",
       ["jp.co.justsystem.atokx3.PropertyAux"], ...)
```

PropertyAuxを先に単体で立ち上げるのではなく、製品の通常経路に起動させた点が
前段と違う。設定項目を描画する段階まで到達したため、今後はこの起動前後のAUX通信を
比較できる。今回はcommand/schema一覧、GetPropertyの各field、Save/Finishの意味を
解析・確定していない。raw traceや画像をGitへ収録せず、観測抜粋だけを保存した。

## 限界

- **隔離X11画面での表示成功**。現ホストのWayland/KWin/Fcitxで製品GUIが動くという結果ではない。
- 初回の `nihongo → Space → Enter` は、xtermに英字と不鮮明なpreeditが出たため、
  「日本語」の正しい変換／確定を実証した結果として扱わない。xtermにはfont警告も
  あったが、原因がfontだけとは断定しない。設定画面起動は独立して成功した。
- 3回目は文字列入力や変換をせず、パレットmenuから設定起動のみ。storeは36files。
  初回は入力試行を含み38files。生成数をデータ健全性・保存成功の検証と扱わない。
- 保存・既定値復元・辞書登録なし。Qt6新GUIやconnectorの設定adapterは未実装。
- カーネル差を原因と仮定せず、この環境で旧ユーザー空間が動作することを確認できた。
  すべての現代環境での互換性まで保証するものではない。

## 次の調査

VM準備より先に、**この旧GUIを比較対象に初回設定取得の通信を仕様化**できる。
起動／Launch／AUX登録・交渉と項目取得を区別し、まず入力・変換の基本項目だけを追う。
公開IIIMP packing/unpackingソースと観測を優先し、バイナリ解析の追加を避ける。
Save/Finishの確認は別の限定したfresh-store試験で行い、表示成功と混同しない。

## 証跡

主要結果は `observations.log`。外部一時資料は
`/tmp/opencode/propertyaux-investigation/x11-out/`（製品GUI画像・raw trace、Git対象外）と
同directoryの親の調査script／Dockerfile／stdout log。元の製品画像や設定は転載しない。
これらの外部一時fileの恒久保存は保証しない。

```text
43fb3139dd19a62c1de2a51c037f5ec70683776e1d839e6b53e55edf3a0387e7  x11-first.log
58706bb2ed4782218f6c43bc2abe35d97069ed4e09161610136b030fcf7696f2  x11-palette-second.log
2327400571160adbe16b222f1a2994cb56ea3532c94268067165ddac29f81617  x11-palette-third.log
39385c67fb5e4ba2aef16c2547b2a9c3c3b784b24c0e7a2db962c61de6fae42a  palette-third-property-palette-repositioned.png
```
