# 辞書系ツールの入口調査（2026-10-15）

調査開始HEAD: `394025692004fd61892bb2ffdb7de751efda3144`。
今回は調査のみ。製品GUIの起動、connectorの実装変更、辞書編集は行っていない。
製品資産・解析全文・変換済み製品ヘルプはリポジトリ外に保持する。

## 入口の整理

| 利用者が挙げた機能 | 確認できた入口・実体 | 確認範囲 |
|---|---|---|
| 辞書ユーティリティ | パレット／メニューの辞書メンテナンス→辞書ユーティリティ。`/opt/atokx3/lib/client/xaux/DicUTAux`、AUX class `jp.co.justsystem.atokx3.DicUTAux`、index 5 | パレットの静的解析・auxd実行名表・同梱ヘルプで確認。接続実行は未確認 |
| 文書学習ツール | 対応する独立実行形式・起動経路は未確認 | 同名入口を確認できていない。カスタマイズ用の「AI辞書トレーナー」ラベルはあるが、機能が利用可能という証拠ではない。同一binary内モード等を含む不存在は断定しない |
| 辞書インポートツール | DicUTAux内の単語／用例一括処理・辞書合併。旧形式の辞書変換は別CLI `/opt/atokx3/bin/atokx3diccvttool` | 独立したインポートGUIの入口は未確認。テキストの取込みと旧辞書の変換は別機能 |
| 辞書・学習設定 | `PropertyAux`の辞書・学習シート、AUX index 4 | 既存設定画面と同じ実行形式。メニューから直接そのシートを指定する値は追加確認対象 |

通常の単語登録には別の`RegWordAux`（index 3）もある。DicUTAux内の登録・編集機能と
同一の起動先ではない。

利用者からも、文書学習はWindows専用かもしれず、Mac版にも見当たらないとの補足があった。
Linux版での不存在をこれだけで確定せず、当面は文書学習の追跡を保留し、実体が確認できた
DicUTAuxの接続調査を優先する。

## パレットからの起動方式

パレット／ATOKメニューの描画主体は`BasicAux`。辞書ユーティリティには独立した
DicUTAuxプロセスがあり、単なるPropertyAuxのタブではない。

disassemblerが確認したauxdの静的経路では、aux indexに対応する実行名を引き、
二重fork後に受信用fd 3・送信用fd 4を渡してexeclする。追加のツール選択argvはなく、
起動後のAUX通信による初期化も必要になる。このfdペアはIIIMCF経由のイベント通信と
区別する必要がある。実際の起動・通信順序を動的に確認した結果ではない。

`atokx3aux.so`と`atokx3auxd`が起動経路に関与するが、aux moduleをloadするprocessの
所在や、全メニューcommand値からの起動分岐は今回の調査では未確定。追加照合でも
aux moduleのload主体をiiimdと固定する根拠は得られず、その説明は採用しない。私有関数の直呼びや、
既存のホストIIIMF起動設定を再現する作業は行わない。

## DicUTAux起動直後の初期化

追加解析で`OnAAPNegotiate`→`StartMyAAP`から次の要求を順に送る経路を確認した:

1. `GetDicSet`（辞書セット）
2. `GetDicUtil`（辞書ユーティリティの状態）
3. `GetDicLearn`（学習状態）
4. `GetInputTransfer`
5. `GetVer16DicRead`（旧辞書読込み可否）
6. `GetDicFileList0`（辞書ファイル一覧）

IIIMCF handle/context作成、focusイベント送信、AUX名とindexの変換を伴う。
初期表示にはbinaryのexecに加え、Negotiateとこの要求列への応答が必要。
各要求の整数command値・payload形・期待replyの実測は次段階に残る。

辞書操作については`SendAAPRegisterWord`・`MakeDicFile`・`GetWordInfo`・
`GetDicFileList`・`StartSearch`・`Poll`・`Interrupt`等の送信／返信処理があり、
登録・作成・検索等をAAPでLEへ依頼する経路が確認された。
ただし追加報告の一部はsymbol名の照合が根拠であり、全操作の実際の送信や書込み先を
確認したものではない。直接I/Oが一切ないという結論にはしない。

## 既存connectorから再利用できる部分と不足

- 既存launcherにはpipe準備、shimにはIIIMCF handle/context・イベントキュー・
  AUX要求／返信を中継する足場がある。
- ただし現在のshim・AuxService・workerはPropertyAuxのindex・既知command/shape・
  session aliasに合わせた実装。DicUTAuxを指定するだけで接続できるとは判断できない。
- 通常Getと設定Saveの許可は、辞書編集や文書学習の許可ではない。
  DicUT固有の初期化、AUX class/index、SetValues、開始／終了、応答の形を確認する必要がある。
- launcher単体は任意PROGRAMをexecできるが、それは各製品ツールの互換性確認でも
  filesystemの隔離でもない。
- GUI側がファイルを直接扱う可能性があるため、workerのFOP guardだけでは足りない。
  単語ファイル等の入出力と、AAPで依頼する辞書操作の範囲を分けて追跡する。

## 次の実装に向けた順序案

1. DicUTAuxの起動直後のhandshake・Get／Set・replyと終了手順を確定する。
2. fresh tmpfsの単一試験辞書に限定した接続・初期表示を、既存設定画面と独立して試す。
3. 登録済み／学習済み単語の一覧取得、その後に試験単語の登録・削除と実LE変換を検証する。
4. 単語ファイル取込み・合併はさらに別の試験とし、持込ファイルの読取り範囲と
   出力／辞書書込み範囲を限定する。

これは実装の順序案であり、実装・接続成功の報告ではない。パレット全体を先に再現する
必要があるか、FcitxメニューからDicUTAuxを直接起動できるかはhandshake調査後に判断する。
実ホーム・既存ユーザー辞書には接続せず、ホストGUIの操作は利用者が行う。

## 単体接続の実装着手（2026-10-15・作業中）

利用者がDicUTAux単体の接続・初期表示とindex 5対応を承認した。
さらに、未確認commandを1件ずつ拒否してGUIを停止させる方式を避け、disassemblerで
ユーザー環境への影響を確認できた通信群を広めに許可する方針が示された。
これは製品mount読取専用・fresh tmpfs・実home非接続・network無効・UID/socket検査を
緩める指示ではなく、DicUTプロトコル側の許可粒度を見直すものとして扱う。

親が起動planとworker権限のREDを追加し、coderCが以下の足場を実装した:

- 専用opt-in `ATOK_DICUT_ALLOW_INITIAL_VIEW=1`、workerの独立DicUT role。
- wire type 12/13（CREATE_DICUT/DICUT_INITIAL）。既存PropertyAuxの要求typeは不変。
- 専用起動plan `tools/gui/dicut.py`。PropertyAux Save環境は引き継がず、
  GTK IM・XMODIFIERS・session busも専用の隔離設定にする。
- shimのtool bindingで、DicUT要求をPropertyAux index 4に誤転送しないための入口。

現時点のtype 13は未実装の通信を拒否するstubであり、GUI用CLI・AuxService経由・
実LEの初期要求通過・初期表示はまだ完成していない。起動planのテスト成功は
DicUT接続成功を意味せず、まだ利用者へGUI起動を案内しない。

Dockerで旧workerの権限RED→新workerのGREEN、起動plan 3件、既存PropertyAux検査、
repository auditの成功報告を得た。GTK/session bus隔離の追加REDも修正後GREEN。
次はdisassemblerが確認する通信群の副作用・初期handshakeを反映し、
実LE接続とXvfbでの初期表示を検証する。未知commandを無条件に全許可する変更は未実施。

### 続報: 真正DicUTAuxと実LEによる初期表示を確認

上記stubは実装済み経路へ置き換わった。type 12で独立DicUT roleを作成し、
type 13/14でindex 5のAUX Get/Setを中継する。明示opt-inとfresh tmpfs attestation、
通常入力の空preedit／非表示barrierを維持する。
許可は共通FF帯と正規DicUT帯`0x0520xxxx`を中心とするfamily単位で、count・サイズ・
UTF-16・tool/indexを検査する。これは「読み取り専用」の保証ではなく、
設定Saveや辞書変更を含み得る通信を隔離試験内で中継する方針。実userdataへは接続しない。

製品非同梱のXvfb検証イメージを用意し、依存取得と製品実行を分離した。
最初の真正GUI試験はwindowがIsUnMapped、初期Getゼロだった。
自作shimのSTART/LaunchにPropertyAuxのindex 4固定が残っており、DicUTの登録末尾5と
不一致だったことをソース／実ログで確認。親がSTART・登録・Launch・正規DicUT帯の
mock REDを追加し、coderCがtool別の対象indexへ修正した。

`/tmp/opencode/dicut-initial-20261015-14/`では真正DicUTAuxのwindowが
**IsViewable・668×602**。実LE Negotiateと、その後16件の初期Get返信を確認した。
GUI request/reply/DONEとworkerの実reply整数をID・session・command・count・seqで照合し、
未完了0・rejection 0。辞書セット10件分と他の初期設定／一覧取得を含む。
合成の設定値・辞書一覧・Negotiate replyは使っていない。

この試験はGUIからworkerへ直接接続する経路。Fcitx AuxService経由の真正GUI試験と
手動確認用stage/CLIは次の作業中で、ホストWayland/XWaylandでの成功とは扱わない。
登録・削除・取込み・合併も未試験。GUI／workerの試験停止は通常終了全体の証明ではない。
詳細とhashはREPORT末尾。

### 最終続報: AuxService経由もPASS・手動確認用stage作成

真正GUIを実`AuxService`＋`AsyncClient` relayへ接続し、worker session100への動的対応を含め
17要求／返信を照合した。直接経路・relay経路ともIsViewable668×602、初期Get16件、
未完了／拒否0。relayは本番実装クラスを使うがEngine全体の起動試験ではない。
新規stage `build/dicut-initial-ready-20261015-01/`の5artifactを照合済み。
CLI・起動scriptと手動確認手順は`docs/dicut-runtime.md`。
表示文言の「書込み禁止」は実装と合わないため訂正し、fresh storeへの書込みは起こり得ると
明示した。初期表示以外の辞書操作や、ホストGUIでの成功はまだ確認していない。

## 根拠・外部成果

- disassembler成果: `/tmp/opencode/palette-dictionary-entrypoints-20261015-01/FINDINGS.md`。
  メニューラベル、auxdの実行名表・fd設定・execl、AUX managerを静的に照合。
  逆アセンブル全文は同directory内に留める。
- 追加照合: 同directoryの`ADDENDUM-20261015T1210.md`。
  aux moduleのload主体についての初報を撤回し、DicUT初期化要求列とAAP操作群を補足。
- ソース確認: `src/propertyaux/shim.c`、`src/propertyaux/launcher.c`、
  `src/fcitx5/aux_service.cpp`、`src/worker/main.c`、`src/host/local_fop.c`等。
- 同梱ヘルプの該当ページを親が参照（本文は転載しない）:
  `at09_other/aw_start_tool.html#ut`、`at08_subindex/ut_how.html`、
  `at07_hint/aw_tr_tool_08.html`。
