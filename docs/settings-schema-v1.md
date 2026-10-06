# 設定schema v1（診断段階）

優先する入口はversion-pinnedな `tools/settings/extract_schema.py`。
製品ELFを直接参照し、既知SHA256のみ受け付け、54描画表／2009行と12設定表／241行を
正規化JSONへ出力する。元CSV抽出器の `endswith('ProfItem')` が除外した
`g_DrmSearchProfItem2` の3行も含むため、解析報告の238行と差がある。
widgetには親index・class・control ID・radio group・label・flagsのみを収録し、
callbackやpointerは出力しない。親indexの範囲は検査するが、旧builderのlayout再現は
未実装。bindingは未importとして記録する。

直接抽出の241行はsection/key付き209件＋excluded32件。209件のcodec別内訳は
0:5、1:1、2:81、3:22、4:98、6:1、10:1。これは編集可能数ではない。
異なるProfItemでsection/keyが重複する3組（6行）を検出し、
`wire_identity_ambiguous=true` として自動結合・policy書込み昇格を禁止する。
全行の「終端／blob」の詳しい分類やcodecの動的意味検証は残る。
共通validatorは `tools/settings/schema.py`。Qt依存なしでschema版・hash・item ID・
codec／enum・UTF16表現可能なtextを検査する。

```text
python3 tools/settings/extract_schema.py EXTERNAL/PropertyAux EXTERNAL/schema.json
```

`tools/settings/normalize_schema.py` はリポジトリ外のProfItem CSVを読み、
pointerや実行コードを含まないJSONへ変換する。製品ELFのSHA256を記録するが、
入力CSVがそのELFから生成されたこと自体は保証しない。抽出器による再生成と
hash対応の確認が別途必要。未知版に既知のoffsetを自動適用しない。

実行例（Docker内、製品とソースはread-only mount）：

```text
python3 tools/settings/normalize_schema.py EXTERNAL/profitems.csv EXTERNAL/PropertyAux EXTERNAL/schema.json
```

出力はrepo外限定、既存ファイルは上書きしない。version=1、source_sha256、generator、
provenance、items、excludedを持つ。itemにはid（table:index）、section/key、codec、
category、field_offset、width、min/max、enum、default_candidates、verification、
writable、reasonを保持する。default_candidatesは意味未確定なので初期化操作に使わない。
category/field_offsetはbinding照合用metadataであり、Qtからpointer計算を行うものではない。

現在は全itemがstatic-only・writable=false。codecの保存意味や依存条件を動的に
検証するまで、enumが抽出できたことだけを根拠に書込みを許可しない。
section/keyなしはexcludedへ分離する。終端とblobの詳しい区別は次の抽出器検証工程。

## Property CLI probe

`tools/probe/run_probe.py property --property-section SECTION --property-key KEY`
は公開LE `if_SendEvent` のAUX Get応答をUTF8 textで出力する診断用拡張。
`--property-value VALUE` を付けると初期Get→Save→Finish→再Getを実行する。
VALUEはwire表現そのもの。Qt enum index／labelを無確認で渡してはいけない。
`--exit-style quick` と専用の新規 `--store NAME` を使い、再起動試験を順次行う。
製品内部関数のdirect callやconfigファイル編集は追加していない。

このprobeは実験用。応答形式と最小要求が実LEで検証されるまでproduction APIとはしない。
要求値は外部schema由来のsection/key。request/responseの検証失敗時は後続操作を止める。
元値への復元はVALUEを指定する別実行で行い、再起動Getで一致確認する。
