# 設定protocol（v3のopt-in拡張）

2026-10-06。通常workerは設定操作を拒否。第4引数に外部policyを指定した専用worker
だけが対応する。通常入力のv3 framingは変更しない。types 8/9/106は設定client専用で、
旧clientへ自動配信しない。sessionは通常CREATEで作成、要求はDONEまで直列化。

| type | 操作 | payload |
|---|---|---|
| 8 | READ | group:u32（現在1のみ、policyが定める最大64項目の検証group） |
| 9 | APPLY | base_revision:u32, count:u32, `(item_index:u32, signed_enum_value:i32)` × count |
| 106 | 設定snapshot | revision:u32, count:u32, 下記item × count |

item: section:text, key:text, wire_value:text, choices:u32,
`(signed_enum_value:i32, wire_label:text)` × choices。
textは既存counted UTF16BE。policyのtextは最大256単位、enum最大6選択肢。
typed値はs16 codec-2 enumのみ。snapshotのwire_valueが未知labelならそのまま表示・保持。
schemaのitemとsection/key・enumを照合し、未検証項目を勝手に昇格させない。

成功時は設定snapshot→入力snapshot→DONE。不正要求はERROR→DONE。
追加error: 6=stale／要再読込、7=保存状態不明（Save開始後の失敗）。
stale・不正型・未知index・enum範囲外・余剰byte・重複indexはSave前に拒否する。
全入力sessionのpreedit／候補が残っているApplyも拒否する。READは保存を行わない。
snapshot/revisionは接続内・session所有。DESTROYで所有snapshotを無効化する。

APPLYは最新Getと全original値を比較→変更項目のみ個別Save→Finish→全Get。
個別キーの部分Saveを入力方法で実証したが、任意groupの独立性を保証しない。
変更集合は原子的transactionではない。途中失敗時の自動rollback／再送は行わない。
Save開始後の失敗、Finish失敗、再Get不一致はREADまでApply禁止。
READ後にも以前の保存がdiskへ到達したか／全contextへ反映したかは別判定。
最終GetとSaveの間の外部競合は検出できない。同一storeの別worker同時利用は禁止。

## 外部policy

`tools/settings/make_policy.py SCHEMA OUTPUT --verified-id TABLE:INDEX`。
選択IDは実LE往復を別途検証したものだけを明示する（動的検証の自動認証ではない）。
この段階では入力方法1件のみを検証。初期値、特殊codec、Clear、ファイルpathやraw AUXは
protocolへ公開しない。policyはversion=1,countに続き各section,key,choicesと数値label。
製品由来の文字列を含むためrepo外に生成。worker起動時に範囲、重複、UTF16、余剰を検査。
これは信頼する同UIDによる実験用policyで、署名・製品hash attestation機構ではない。

## 試験

- `make test`: 合成backendによるstale・不正値・未知値保持・保存失敗。native ASan/UBSan。
- `tests/ipc/check_property.py`: CLI probe、専用fresh storeで保存・再起動・復元。
- `tests/ipc/check_settings_worker.py POLICY`: 同等のworker IPC試験と負の要求検査。

Qt／Fcitx統合状況はREPORTと `qt6-settings-trial.md` を参照。

## addon管理socket

`ATOK_FCITX_SETTINGS_SOCKET` のprivate pathにbindする。既存pathは削除しない。
同UIDの一接続・一未完了要求だけを受理。types8/9、session=0、nonzero request IDのみ。
workerの要求sessionはaddonの現在の入力sessionへ置換し、返答IDは管理clientのIDへ戻す。
設定snapshot／ERROR／DONEのみを管理peerへ返す。入力通知を管理peerへ流さない。
初期版は入力sessionが未作成、client busy、前の管理要求が未完ならerror3。
設定要求中のキーは拒否（消費）、無制限待機／自動replayなし。
入力session破棄等は既存queueで設定要求の後に直列化する。
fragment／要求処理／書込み中は10秒deadline。要求完了後の編集idleはdeadlineなし。
切断したpeerの処理をreplayせず、worker DONEまで次peerを受け付けない。
所有者・0700親directory・SO_PEERCREDを検査。署名・他UID管理・network公開はしない。
