# 電子辞典metadata通知によるworker終了の調査報告

調査日: 2026-10-21
対象: `feature/homonym-detail-window` の電子辞典統合後に発生した候補窓表示時のworker終了
報告元ブランチ: `report/kwin-candidate-geometry-20261020`（現行HEAD `864f77f` までfast-forward済み）

## 結論

候補窓表示時のworker終了はSIGSEGVではなく、電子辞典metadataのBasicAux通知をadapterが拒否したことによるfail-fast終了だった。診断版で拒否条件を固定カテゴリに分けた結果、今回の通知は **`entry-empty`** に該当した。

これは電子辞典metadataの少なくとも1つの名前またはパス欄が空だったことを示す。どちらの欄か、何番目の辞典かは診断していない。内容・名前・パスをログに出さない方針を維持したためであり、欠落値を推測で受理する変更は行っていない。

## 実機で観測した経路

| 時刻 (JST) | 観測 |
|---|---|
| 17:12:37.182557 | `dictionary_availability` の問い合わせ発行 |
| 17:12:38.683106 | 候補ordinal 2への `ensure_issued` |
| 17:12:38.684421 | `ensure_complete` |
| 17:12:38.686617 | adapter診断 `electronic metadata rejected reason=entry-empty` |
| 17:12:38.687907 | LE hostがBasicAux `AUX_DRAW` を拒否。opcode=21、整数8、文字列5、command=`8c100003` |
| 17:12:38.687981 | Fcitx側がworker切断を検出し、pending requestを破棄 |

`0x8c100003` は実装で電子辞典metadataに使うcommandであり、この件数は電子辞典2件相当のpayload形状と整合する。`unsupported or invalid adapter instruction` を受けてworkerはfail-fast終了した。対象時刻にSIGSEGVを示す観測はない。

## 診断・検証

- 診断ログは固定カテゴリのみ。候補本文、辞典名、パス、metadata文字列、値は記録していない。
- metadataレイアウトと選択序数の検査は通過し、その後のentry検査で拒否された。
- 第2診断bundleはDocker内でビルドし、CTest **48/48 PASS**。
- 再導入前に既存版を検査付きで撤去し、第2診断版を導入。Fcitx profileとユーザーデータは保持した。
- addon、worker、viewerの導入後SHA-256はbuild bundleと一致。
- 実機での診断再現は1回。追加再現は実施していない。

## 修正担当向けに判明したこと

既に集まっている情報は、拒否された通知種別・件数・command、およびadapterが拒否した検査カテゴリ `entry-empty` である。このため修正担当は、電子辞典metadataの空欄を扱う契約（省略可能な名前／パスの定義、表示時の扱い、同一辞典識別の条件）を確認し、安全な受理または明示的な省略条件を設計する段階へ進める。

このログだけでは、空欄が辞典名かパスか、どのentryか、空欄が製品仕様上正常か不正かは分からない。実際の文字列やパスを共有・記録する必要はなく、必要なら開発側でローカルにentryごとの「name empty / path empty」だけを追加確認できる。ただし追加の実機再現は利用者の承認なしに依頼しない。

## 対象外・未確認

- 修正はこの調査では実施していない。
- 空欄の製品側仕様と、表示上の扱いは未確定。
- 電子辞典の詳細本文を実機表示できるかは、この失敗通知からは判断できない。
- KWin配置・geometryが原因ではないことは今回のworker拒否経路と整合するが、この報告はKWin配置機能の受入報告ではない。
