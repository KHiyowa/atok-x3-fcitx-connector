# PropertyAux 画面schema一括復元: 静的解析レポート

日付: 2026-10-06。依頼書: `docs/propertyaux-schema-analysis-request-2026-10-06.md`。
対象: `investigation/root/opt/atokx3/lib/client/xaux/PropertyAux`（ELF32 i386・GCC 3.4.3 Red Hat EL4 ビルド、`.comment` セクションより）。
製品の実行なし。製品原本は read-only 参照。中間成果物・抽出成果はすべて
リポジトリ外の `investigation/probe/propertyaux-binary-analysis-2026-10-06/`（以下 probe/）。

## 1. 結論（先行サマリ）

- `_AET_GTKTABLE`（stride 0x120）と `tag_ProfItem`（stride 0x6c）の
  (field offset / 型 / 終端) を、逆アセンブルによる直接的な解析結果として確定した。
- **12表 238項目の設定schema**（日本語section名・key名・型・enum・min/max・
  default対）を製品実行なしの静的抽出で一括復元した（probe/out/profitems.csv）。
  依頼書§「wire上のsection/keyはまだ未特定」は解消されており、wire/INI に記載される名前は
  この table 内の UTF-8 文字列そのもの。
- 基本ページ（入力・変換 / `CInputCnvMain`）の control↔property 結合を
  `SetProperties`/`GetProperties` の解析により確定。`0x627`=ローマ字入力、
  `0x628`=カナ入力（`CheckRadioButton(base+val)` と逆方向の読み戻しの両方向で整合）。
- AAP command は、クライアント側の sender 記号名とIDの対応をすべて取得した（§7）。
  未確定の残りは §9 に列挙。

## 2. 描画table `_AET_GTKTABLE` の仕様（確定）

- **stride 0x120**。根拠: 再帰builder（`Aedp_MakeWindow`+0x2bc 呼出先、静的関数
  `0x080dcd28`）の `leal 0x120(%edi), %eax` 直接参照。さらに全54表の
  symbol size が 0x120 の整数倍であり、全テーブルの終端行classが末尾ちょうどに一致
  （抽出器 anomaly 0件、§5）。
- 行の先頭はルートノード。`+0x00` は **親行index**（自分の行番号を親に持つ行が
  子として直列に並ぶ flat ツリー。builderは子区間を再帰で辿る）。
- **終端: `+0x04`（class id）が -1**。symbol span の最終行で確認。

| offset | 内容 | 根拠 |
|---:|---|---|
| +0x00 | 親行index | builder 走査比較・全54表で実際の親番号と整合 |
| +0x04 | widget class id（-1=終端） | builder `pushl 0x4(%edi)` → `Aewd_FindClassi` |
| +0x08 | control id | 実データ `0x627`/`0x628` 等が §4 の画面コードと一致 |
| +0x0c | radio グループ先頭id（Radio以外0） | `0x628`行に`0x627`, `0x62c`行に`0x62b` |
| +0x10 | label 文字列 ptr（UTF-8） | `'ローマ字入力(_R)'` 等が解決。encoding=UTF-8 |
| +0x14 | flags（bit0可視/bit1/bit2非sensitive/bit4 realize等） | builder の testb 分岐 |
| +0x4c,+0x50 | width, height（`gtk_widget_set_usize`） | builder 直接 |
| +0x118,+0x11c | tooltip引数（`AedpS_MakeTooltips(int,int,w,owner)`） | builder 直接 |

- widget class enum は登録関数（`Aewd_Regist*` 43箇所）と静的レコード
  （`_AET_WIDGETCLASS` stride 0x18, `+0x04`=id, `+0x08`=create）から復元。
  主要: 0x01 Window / 0x02〜0x05 Box系 / 0x07 Table / 0x08 Note / 0x09 Page /
  0x0b Scroll / 0x0c Frame / 0x15 Event / 0x16 Space / 0x19 Label / 0x1a Entry /
  0x1c Spin / 0x1e Button / 0x21 Check / 0x22 Radio / 0x24 Combo / 0x25 Option /
  0x26 ListBox / 0x27 CList / 0x29 CTree / 0x2d CheckLBox / 0x33 TextView 他
  （全表: probe/scan_clsrec.py 出力、抽出器 CLSNAMES）。
- 別系統の文字列注入 API（`Aedp_SetStringTable(AET_STRTABLE*)` 0x080dc958、
  Tips/Help table）が存在するが、基本ページでは未使用。全54ページでの使用有無は未調査。

## 3. 設定table `tag_ProfItem` の仕様（確定）

- **stride 0x6c**。根拠: 12表 size の gcd = 0x6c（0x6c=108が共通除数）であり、
  `packProfItem`/`unpackProfItem` の読取offsetと矛盾なし。実データ抽出により
  §4 以降の整合が成立。
- 各table末尾に **section ptr = NULL の終端行**（抽出では key 空として現れる）。

| offset | 内容 | 根拠 |
|---:|---|---|
| +0x00 | item id | 送信部 `cmpl $0x67,(%ecx,%eax)` 等、実コードで比較使用 |
| +0x04 | category bitmask（2のべき乗多重） | 実データの値域・`GetProperty(cat)`分岐 |
| +0x08 | property 構造体内 byte offset | Set/GetProperties の読取offsetと一致（§4） |
| +0x0c | 書込幅（1/2/4） | pack `movb/movw/movl` 分岐、unpack `movzbl/movzwl/movl` |
| +0x10 | **section 名 ptr（UTF-8日本語）** | `'入力・変換'` 等が解決 |
| +0x14 | **key 名 ptr（UTF-8日本語）** | `'漢字入力モード'` 等が解決 |
| +0x18 | codec 型（0..10 の switch） | pack 内 jump table（`ja` 打ち切り 0xa） |
| +0x1c | enum個数 or byte長 | 分岐両系統で確認 |
| +0x20,+0x24 | min, max | pack 範囲チェック分岐 |
| +0x28,+0x2c | default 値の対（意味未確定） | 実データで +0x28==+0x2c が支配的 |
| +0x30,+0x34 | default 値の対2（意味未確定） | 同上。例外2件は §5 |
| +0x38〜+0x4c | enum 値配列（最大6） | unpack type0xa で `0x38(%esi,%eax,4)` |
| +0x54〜+0x68 | enum ラベル ptr 配列（最大6・UTF-8） | 実データ。`+0x1c` と個数一致（抽出検証） |

- codec 分布（全238項目）: 4=110 / 2(enum)=92 / 3(bitmask)=20 / 0=11 /
  7=2 / 1,6,10=各1。codec 0..10 の個別意味は、pack/unpack の解析結果を §8 に
  簡略に記載しており、すべての意味を断定しているわけではない。
- `g_DicSetProfItem` は 24項目すべて section/key なし（blob系: 辞書セット情報）。
  辞書操作・キー割付・ローマ字table は通常scalar schemaと別扱いのまま（依頼書方針）。

## 4. 基本ページ（入力・変換）の結合

`CInputCnvMain::SetProperties`（0x080d1cf0）/ `GetProperties`（0x080d1fc8）は
`GetProperty(1)` の返す `tagINPUTCNVPROP*`（cat 1→manager+0x8）の読み戻しにより、
以下の通りコードの解析によって確定（join 表: probe/out/join-inputcnv.csv）。

- s16@0x00 ↔ radio `0x627/0x628` = 漢字入力モード。**val0=ローマ字入力、
  val1=カナ入力**（Set: `CheckRadioButton(0x627,0x628,0x627+val)`、
  Get: `GetCheckedRadioButton(0x627,0x628)-0x627`→@0。GtkTable label と一致）。
- u16@0x02 ↔ combo `0x629`（入力文字種）: 内部値2↔表示sel3、3↔sel2 の入れ替え
  分岐あり（sel0→0, 1→1, 4→4）。
- u16@0x04 ↔ combo `0x62a`（漢字変換モード）: 値1分岐で struct+0x8 を読む
  異常パターンあり（§9）。
- s16@0x06 ↔ combo `0x6c1`（変換タイプ）: `g_ConvType` リストを `IsValidConvType`
  でフィルタし `SetItemData(sel, convtype)` を呼び出す。読み戻しは `GetItemData` を直接
  行う。ProfItem `+0x00`=0x67（変換タイプ id）は送信部でも特例分岐。
- u16@0x0A の bit ↔ radio ペア: bit2→`.`/`。`（0x62b/0x62c）、bit3→`,`/`、`
  （0x62d/0x62e）、bit0→0x62f/0x630、bit1→0x631/0x632（句点/読点系フレーム内）。
  句読点モード default=0xf（+0x28/+0x30 両組）。
- Frame `0x9c83/0x9c84` は `Aedp_SetSizeGroup(this,2,{0x9c83,0x9c84,0})`。
  Button `0x43f`（初期値に戻す(_D)）→ `OnButtonDefault`（0x080d22c8）。
- 変更有無は `SetArrangedPropType(1)`（dirty フラグ）で追跡。

ラベル一致だけに依存した結合はない（full enum ラベルは ProfItem 由来、
control id / offset はコードの即時値由来）。combo の sel↔val 全順序の最終照合のみ
が §9 の残タスクである。

## 5. 全画面・全ProfItem inventory（抽出成果）

抽出器 `probe/extract_schema.py` の出力（probe/out/）:

- `profitems.csv`: 12表・**238行**（終端行含む）。section 内訳:
  入力・変換 110 / 辞書引き 61 / 省入力データ 31 / ATOKパレット 4 /
  和英自動モード変更 1 / 辞書・学習 1 / 空(sectionless) 30。
- `gtktables.csv`: **54表・2009行**、**anomaly 0件**（全表が stride 0x120 整数倍・
  `cls=-1` 終端が末尾ちょうど・親index整合）。
- `acceltables.csv`: `_AccelTable` 全数の inventory（format 未復元、明示的未対応）。
- `extract-report.json`: anomaly と行数サマリ。
- default 対の例外は全238行中2行のみ（`g_InputCnvProfItem` index66
  「半角全角カタカナ指定」 +0x28=3/+0x2c=2、index74「後変換操作への半角全角
  変換適応」+0x28=0/+0x2c=1）→ +0x28/+0x2c（および +0x30/+0x34）は
  「同一値が支配的だが別値の実例あり」＝2つの異なるデフォルトの可能性。意味は未確定。

- **未結合**: 54ページのうち結合表を作成したのは基本ページ（CInputCnvMain）のみ。
  残49ページ（キー割付・ローマ字・辞書操作系を含む）は schema（section/key/
  enum/default）のみ抽出済みで control 結合は未実施。`_AccelTable` もすべて
  未復元。
  結合用パターン（`movs?wl off(%reg)` と control id 即時の組み合わせ抽出）は§4で
  確立済みなので、展開は機械的に可能。

## 6. 動的終了（wire）対応の復元状況

- `GetProperty(cat)`（0x080b8110）はキャッシュ済みの構造体アクセサ:
  cat1→+0x8（tagINPUTCNVPROP）、cat2→+0xc、cat4→+0x10、cat0x20→+0x14。
  wire 往復は `SendAAPGet*`（§7）と `ReceiveAAPDicSetProperty` 等の
  `unpackProfItem` 系で、**section/key 名は table 内 UTF-8 文字列がそのまま
  送信 payload になる**（`SendAAPGetInputCnvProperty` 0x080bbf48 の
  `CAuxData::AppendStr` 引数=ProfItem+0x10 群）。
- `SetArrangedPropType`（0x080bb410）dirty 通知がローカル完結か wire送信かは未確認。

## 7. AAP command id 対応（client 側 sender・確定）

| id | sender 例 | 用途 |
|---|---|---|
| 0x4200001 | CAtokPropertyManager::SendAAPClearAbbrevHistory | 省略入力履歴消去 |
| 0x4200002 | CDicGakuDetailDlg::SendAAPClearUserDic | 辞書消去 |
| 0x4200003 | SendAAPGetInputCnvProperty / GetDicReg / GetPalette / GetDrt / GetDisabledCnvType / CAtokStyleManager::SendAAPGetStyleProperty | Get系 |
| 0x4200004 | SendAAPSaveInputCnvProperty（3分岐）/ SaveDicReg / SavePalette / SaveDrt / SaveStyleProperty | Save系 |
| 0x4200005/0x4200006 | SendAAPGetKeyValue / SendAAPGetRomaValue | キー・ローマ字取得 |
| 0x4200008/0x4200009 | SendAAPSaveKeyValue / SaveRomaValue | キー・ローマ字保存 |
| 0x420000A | SendAAPFinishSaveProperty | Finish |
| 0x420000B | SendAAPFinishSaveStyle | Style Finish |
| 0x420000C | SendAAPClearModifyHistory | 変更履歴消去 |

reply band は +0x100000（`XWindowProc` 内 `0x430000x` 比較で確認済み・前回レポート
と整合）。payload 最小例（静的、`SendAAPGetInputCnvProperty` 先頭）:
`CAuxData` に int 列 (0, 0, 0x4200003, 1, 0) を AppendInt 後、
`g_InputCnvProfItem` の走査により section 名（"入力・変換"）を AppendStr、
item id 0x67（変換タイプ）を特例分岐 — 以下のループは解析中（§9）。
GetProfiles2/SetProfiles/ReadProfileSetting 側の.LE 側対応は前回レポート §（LE）参照。

## 8. pack/unpack codec の解析メモ（部分的）

- pack: `item+0x18` で 0..10 jump table dispatch。default 分岐では
  `strtol`(base10) → `item+0x24`（max）超過・`item+0x20`（min）未満なら
  manager+0x28 既定テーブルの該当item値で代替。quoting は `"..."` 剥がし
  （`cmpb $0x22`）あり → INI 互換テキスト。
- unpack: codec 0..3 と 0xa が +0x0c 幅分岐（byte/word/dword）、codec 0xa は
  +0x38 の6slot値配列と +0x54 のラベル配列を比較する enum lookup。
- dword 配列項目（codec 4 系）は各要素を `,`（0x2c）連結でint列→文字列化。
- `item+0x1c` は enum個数（codec 2/0xa）と blob byte長（codec 4）の両文脈で使う。

## 9. 未確定・残タスク（正直な残務）

1. combo `0x629` の sel↔val 全順序の片方向未照合（0x62a 側は struct+0x8 読取の
   異常分岐を含む。`0x80d1fa2`）。
2. `+0x28/+0x2c`、`+0x30/+0x34` default 対の意味（IsDefault 系の読み取り先は
   別 context の可能性あり、未追跡）。
3. codec 0/1/6/7 の個別意味（使用11/1/1/2件のマイナー項目群）。
4. `Aedp_SetStringTable`/Tips/Help table のページ別使用状況。
5. `_AccelTable` format（size 0x10〜0x40 の inventory のみ）。
6. 基本ページ以外49ページの control 結合と、`CInputCnvDlg_MainGtkTable` に
  TreeView行が無い理由（`InitCategoryTree` が table 外生成？未確認）。
7. 動的照合（fresh store 1項目変更要領）は未実施 — schema 復元は
  保存/反映互換の証明ではない（依頼書の方針どおりガードを維持）。

## 10. 証跡

- probe/ 追加成果物（リポジトリ外）: `extract_schema.py`（一括抽出器）、
  `scan_clsrec.py`（widget class 登録抽出）、`dumptbl.py`（tableダンプ）、
  `out/profitems.csv`・`out/gtktables.csv`・`out/acceltables.csv`・
  `out/join-inputcnv.csv`・`out/extract-report.json`、
  `schema-table-sizes.txt`（54+54+12 symbol size 一覧）、
  `paux-reloc-got.txt`（GOT reloc inventory）。
- 製品ELF・同梱source/header・逆アセンブル全文は repo へ未コピー。
  本レポートの記載は関数名・ID・offset・解決済みschema名レベル。
- 復元型（`_AET_GTKTABLE`/`tag_ProfItem`）はデコンパイル由来の推定であり、
  実ソースは同梱treeに実在しない（grep 0 hits: `Aedp_MakeWindow`、
  `_AET_GTKTABLE`、`tag_ProfItem`、`MainGtkTable`）。
