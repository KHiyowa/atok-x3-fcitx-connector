# 旧iiimdへの接続とPropertyAux表示条件

調査日: 2026-10-05。`investigate/propertyaux-startup`、起点 `f684c48`。
前段: `../propertyaux-startup-2026-10-05/README.md`。実装変更なし。

## 結論

**旧32bit iiimdは隔離環境で起動し、ATOK LEをロードできた。PropertyAuxも接続承認、
desktop/session作成、Property AUXの開始・要求／応答まで進んだ。**
ただし設定ウィンドウは引き続き非表示。IIIMF接続だけで画面表示が完成するわけではない。

さらにatokx3auxdを無引数起動すると、各AUXのversion検査とBasicAuxの自動起動を観測した。
これだけではPropertyAuxは表示されず、BasicAuxの名前付きwindowも非表示だった。
通常の入力クライアントからの起動操作・Launch通知等が次の調査対象になる。
表示開始通知のIDや必要payloadを今回確定したという意味ではない。

## 実行環境と安全境界

前段のDocker imageへlibcrypt1:i386、libpam0g:i386、libwrap0:i386、libxml2:i386を追加。
取得は製品mountなしのDocker buildでのみnetworkを使用した。

```text
image: atok-propertyaux-server-investigation:20261005
ID: sha256:ae288736a50c9abfb3100425810747d2936ff36f558d16b509812b18aaebd0d6
```

実行はnetwork無効、read-only rootfs、UID/GID=1000、capabilityなし、
no-new-privileges、memory=512MiB、pids=128。HOMEはコンテナtmpfsの `/tmp`。
実ホーム、実ユーザー辞書、ホストFcitx、X11/Wayland socket、session busには未接続。
Xvfbはコンテナ内 `:99`、TCP listener無効。ホストのIM設定は変更していない。

- `/tmp` は128MiBのfresh tmpfs（IIIMF client library展開のためexec、nosuid/nodev）。
- `/var/lib/iiim` は別の128MiB fresh tmpfs（試験userの設定・辞書生成先）。
- 製品root/config/LE、up2 iiimd/utils、外部runtime、試験passwdはread-only。
- 不足する旧SONAME `libnsl.so.1` は既存 `/lib32/libnsl.so.1` を単一fileで
  `/compat/libnsl.so.1` へread-only mount。ホストへのpackage導入なし。
- 同梱client/protocol tarballはtmpfsに展開。libiiimutils.so.0のsymlinkもtmpfsに
  作成し、up2の実fileへ向けた。元の展開資産にsymlinkを追加していない。
- 最終試験は既存 `investigation/connector-runtime` を製品server directoryへ
  read-only overlay。core/deがup2とSHA256一致することを実行前に確認した。
  本体LE、PropertyAux、BasicAux、auxdはbase製品を使用。
- 製品iiimd.xml.confのACL/authは未変更。`-user` のper-user Unix socket経路を使用。
  ソース `IMSvrXMLConf.cpp` のUSER時listenerと、実行logのPF_UNIX承認を確認した。
  password/ACLをpermitに書き換える回避はしていない。
- 各試験後はprocess groupをSIGTERMしてコンテナ破棄。終了障害やcrashの調査ではない。

## 起動手順

コンテナ内環境：

```text
HOME=/tmp
LD_LIBRARY_PATH=/tmp/iiim-libs/usr/lib:/assets/update/usr/lib:/assets/root/usr/lib:/compat:/legacy/usr/lib/i386-linux-gnu:/opt/atokx3/lib/client
GTK_IM_MODULE=xim
NO_AT_BRIDGE=1
```

`/assets` は外部investigation、製品configは `/etc/iiim` と `/etc/opt/atokx3`、
製品optは `/opt/atokx3`、server library overlayは `/opt/atokx3/lib/server`。
passwdは既存 `tools/probe/passwd` fixture（user probe、UID1000、home=/tmp）。

```sh
/assets/update/usr/bin/iiimd -nodaemon -d -user \
  -cf /etc/iiim/iiimd.xml.conf \
  -ifpath_name /assets/root/usr/lib/iiim/le -vardir /var/lib/iiim
```

server起動3秒後にsocket生成とprocess生存を確認。続いてXvfbを起動し、
`DISPLAY=:99 /opt/atokx3/lib/client/xaux/PropertyAux` を無引数実行。
4秒後にwindow tree/map stateを取得し、atokx3auxdを無引数追加起動。
さらに10秒後に同じ観測を行った。

別のfreshコンテナではPropertyAuxのargv[0]だけを
`jp.co.justsystem.atokx3.PropertyAux` に変更して同手順を実行。これでも非表示。
サーバの設定、接続先、保存先は変えていない。

## 観測結果

| 段階 | 結果 |
|---|---|
| iiimd/auxdの依存解決 | loader --list exit=0 |
| iiimd起動 | `LE(atokx3) is loading`、version=1.2、langs=ja、`started.` |
| listener | `/tmp/.iiimp-unix-probe-<suffix>/9010` のbind/listen成功。PropertyAuxが自動発見 |
| client接続 | Unix connect/accept成功、`The access from probe@localhost was granted.` |
| ATOK context | desktop :99をopen、session context作成。core/config libraryのopen成功 |
| AUX | GenericAux開始、PropertyAux slot=4のSTART/REPLY、GETVALUES/REPLYを観測 |
| PropertyAux表示 | 「ATOK プロパティ」200×200、`Map State: IsUnMapped` |
| auxd追加 | 6種のAUXを `--version` でexec、続いてBasicAuxをdomain名argv[0]でexec |
| auxd追加後 | PropertyAuxもBasicAuxの名前付きwindowも非表示。auxd自体は生存 |
| PropertyAuxのdomain名argv[0]試験 | 接続成立・待機・非表示の結果は同じ |
| 試験store | 最終2試験とも `/var/lib/iiim` 内に36 files生成。内容はGitに保存せず破棄 |

公開opcodeは `include/iiimp/iiimp-opcode.h`、AUX field配置は
`lib/iiimp/data/im-aux-value.c` を参照。PropertyAuxの要求には既知の交渉command
`0xff200000`（7 integers）の往復が見える。**GETVALUESというopcodeの往復は、
画面の全設定項目を取得したという証拠ではない**。今回設定key/value、Save/Finish、
設定変更の反映・永続性は検証していない。

auxdのexec観測：

```text
BasicAux --version
RegWordAux --version
PropertyAux --version
DicUTAux --version
CharPaletteAux --version
ClickPaletteAux --version
BasicAux (argv[0]=jp.co.justsystem.atokx3.BasicAux)
```

version検査は短命processの起動で、設定GUIの通常起動と区別する。
sampleja4の起動ソースだけでは分からなかったATOK製品の起動条件を、syscall観測から
追加で絞れた。argv[0]変更だけでProperty表示が成立するという仮説は今回の条件では否定。

## 限界・途中試験

最初はlibiiimutils.so.0のsymlink不在でloader exit=127。tmpfs symlinkを追加して解決。
初回の接続成功試験はbase core/deで行い、その後にup2 overlayを確認して新規コンテナで
再試験した。最終結果はup2 overlay使用。古い結果を上書きして成功扱いにはしていない。

起動時、ACLのhostname解決でDNS宛てのconnectが試みられたが、network=noneで
ENETUNREACH。外部へ通信は成立していない。Unix listener/clientは動作した。
Xvfbが非rootのdirectory作成warningを出したが、X接続とwindow観測は成功。

iiimdの起動・短時間の接続成功は、長時間安定性、通常環境の互換性、終了処理の
正常性を保証しない。強制map、GUIへの疑似クリック、設定Save、キーボード入力の
注入は行っていない。PropertyAuxだけの動作でも初回store生成は起こるため、
実ユーザーデータを使わない条件は今後も必要。

## 次の限定した一手

**通常のIIIMF入力clientからCtrl+F12等の製品が案内する起動操作を送り、
どの通知がPropertyAuxの初期化・表示を開始するか観測する。**
または同梱AUX起動／X11通信ソースと製品の通信を比較し、Launchの経路を絞る。
auxdを起動しただけの状態と、実際のプロパティ起動要求を混同しない。
保存を伴わず画面表示・初回取得までを次の判断ゲートとする。

## 証跡

主要観測は `observations.log`。完全なraw payload、製品設定、生成store、同梱ソース、
バイナリは収録しない。外部の一時Dockerfile/script/logは
`/tmp/opencode/propertyaux-investigation/` にあり、恒久保存は保証しない。

```text
d58805a15d031d999c7d27613b9c45fbd68b09160ae6c63976678b245e3399d7  update/usr/bin/iiimd
25c416ebf373571438ebc6c667431412711d12144edc5981c4e6b8e0ba5313f7  update/usr/lib/libiiimutils.so.0.0.0
d7b44993c64f59026ff426b3f0e3c53547d58caed78dd3608f83d3aa57f60cd2  /lib32/libnsl.so.1
da1b4371b6980f063151568c0464cc6102aa6dc80dc031876adc8340244fbce5  server-up2-final.log
2b0a1fbb4812f2ba6a3a3c85e7ae56e2eee7f992c834d2d51a62853d3143738d  server-up2-domain-argv0.log
```
