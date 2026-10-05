# PropertyAux画面・設定schemaの一括復元：追加解析依頼

## 結論と今回の確認

対象の定義は変換coreではなく、製品設定GUI本体
`investigation/root/opt/atokx3/lib/client/xaux/PropertyAux` にある。
同梱IIIMFソース内に対応するUIソースは今回の検索では見つからず、製品treeにも
`.ui`／`.glade`／`.rc`／`.xml` の外部画面定義は見つからなかった。
ソース未発見と、バイナリから定義を復元できないことは別。

ELF32のdynamic symbolをread-onlyで確認すると、**54個の `*_MainGtkTable`、
11個の `g_*ProfItem`** が存在する。全項目を手操作するより、次の3層を結合して
schemaを抽出するのが有効。単一tableに全情報があるとはまだ断定しない。

| 層 | 対象 | 欲しい情報 |
|---|---|---|
| 描画 | `*_MainGtkTable`、`*_AccelTable`、参照文字列 | control ID、種別、label、親子／group、位置・大きさ、callback |
| 設定 | `g_*ProfItem`、pack/unpack | section／key、型、構造体offset、範囲、default、値変換 |
| binding | 各画面の `SetProperties`／`GetProperties`／`init_ctl` | control ID ↔ property category＋field offset、radio／comboのenum対応 |

## 優先する解析順序

### 1. 汎用table形式を一度だけ復元

`Aedp_MakeWindow(_AET_GTKTABLE*, CWnd*, CWnd*)`（`0x080dd868`）と、呼び出される
control生成関数を読み、`_AET_GTKTABLE` のentry stride、各fieldのoffset／型、
tableの終端／個数、widget種別enum、文字列encodingを確定してほしい。
callback pointerや実行時書換え領域を定数と混同しないこと。

初回のtable対象：

| symbol | vaddr | dynamic symbol size |
|---|---:|---:|
| `CInputCnvDlg_MainGtkTable` | `0x081510a0` | `0x3720` |
| `CInputCnvMain_MainGtkTable` | `0x081ac7c0` | `0x6420` |
| `g_InputCnvProfItem` | `0x0818f780` | `0x2d24` |

これらのsizeはELF symbol値であり、entry数の断定ではない。

### 2. 設定table形式を一度だけ復元

`CAtokPropertyManager::packProfItem`（`0x080b9a78`）、
`unpackProfItem`（`0x080ba280`）、table走査とGet/Save要求生成関数から
`tag_ProfItem` を復元してほしい。

既存逆アセンブルにはtable走査の `+0x6c` がある（例：`IsDefault` 内）。
`packProfItem` ではentryの `+0x8` を出力構造体のoffsetとして使い、`+0xc` で
書込幅を分岐、`+0x18` を0～10のdispatchに使う箇所がある。これらは
復元の手掛かりであり、全fieldの意味や全tableの同一strideは未確定。
section/key pointer、mask、型、min/max、default群、特殊codecの有無を確認する。

`g_InputCnvProfItem` 以外にある11表全体の候補：
`g_AbbrevDataProfItem`、`g_AutoAlphaInfoProfItem`、`g_DicRegProfItem`、
`g_DicSetProfItem`、`g_DisabledConvTypeProfItem`、`g_DouonYoureiProfItem`、
`g_DrmSearchProfItem`、`g_ExpressionModeProfItem`、`g_PaletteProfItem`、
`g_PathInfoProfItem`。名前が `ProfItem` で終わる表はInputCnvを含め11個。
別に `g_DrmSearchProfItem2` も既存symbol一覧にあるため、suffix違いもinventoryに含める。

### 3. 画面と設定を結合

最初は基本ページの全項目をまとめて対象にする：

- `CInputCnvMain::init_ctl` `0x080d1ae4`
- `CInputCnvMain::SetProperties` `0x080d1cf0`
- `CInputCnvMain::GetProperties` `0x080d1fc8`
- `CInputCnvMain::OnButtonDefault` `0x080d22c8`
- `CInputBaseDlg::InitCategoryTree`、`CInputCnvDlg::create_sheet`
- `CAtokPropertyManager::GetProperty` と Get／Save入力・変換要求、応答処理

確認できたbindingの起点：`SetProperties` は `GetProperty(1)` の返す構造体を
使い、先頭signed16値に `0x627` を足して `CheckRadioButton(0x627,0x628,選択ID)`
を呼ぶ。したがって入力方法はcategory 1・field offset 0・control ID
`0x627/0x628` の対応候補が強い。どちらがローマ字／カナかは描画labelと逆向きの
`GetProperties` を照合して確定すること。wire上のsection/keyはまだ未特定。

基本ページの結合が成立したら、同じ抽出器を54個の描画tableと全ProfItemへ展開する。
特殊なキー割付／ローマ字table／辞書操作は通常scalar schemaと分け、未対応のまま明示する。

## 欲しい成果物

1. `_AET_GTKTABLE`／`tag_ProfItem` のfield offset・型・stride・終端仕様と根拠。
2. 一括抽出script。製品ELFを引数でread-only参照し、repo外へCSV／JSONを出力。
3. 基本ページの結合表：
   `page, control_id, widget_type, label, category, field_offset, section, key,
   value_type, enum_value, enum_label, default, range, codec, confidence, evidence`。
4. 全画面のinventoryと、未結合entry一覧。ラベル一致だけでbindingを推定しない。
5. Get/Save/Finish payloadの最小例：section/keyの並び、token、個数、成功／失敗値。
   commandはinteger payload内のIDであり、IIIMP `class_index=4` と混同しないこと。
6. sourceが別資産に実在する場合はpathと対象版。decompileした疑似コードを製品ソースと
   呼ばず、復元型・推定と実ソースを分けること。

## 次の動的照合と境界

ユーザーが提案した公開IIIMF／LE APIでのテキスト取得はまだ未実施。
schema抽出後、基本ページ全体をAPIで取得して既定値と照合し、入力方法一項目だけを
fresh storeで変更・Finish・再起動・再Get・復元する。全項目を順に変更する必要はない。
静的schemaの復元だけで全設定の保存／反映互換が証明されたことにはしない。

製品ELF、同梱source/header、全label dump、逆アセンブル全文、生成storeはrepoへ
コピー・stageしない。製品原本は上書きせず、追加解析はread-only参照。
既存中間物は `investigation/probe/propertyaux-binary-analysis-2026-10-06/`。
本調査では製品実行・追加の広範な逆アセンブル・ホスト設定変更は行っていない。
