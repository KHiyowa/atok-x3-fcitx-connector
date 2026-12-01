# review-20261201対応・移植後の再レビュー

## 対象と結論
- 作業ブランチ: `fix/review-20261201`。基点: `main` `ed6d125`。コード先端: `32c9bea`。
- 照合元: `refactor/v1.0.0-20261129` `26a3abc`。指摘元: 上階層 `review/review-20261201.md`。
- 旧ブランチから必要な修正を選別して反映し、追加実装も行った。親側DockerでフルビルドとDebug CTest **535/535件成功**を確認した。
- ただし基点からの本番コード差分、ビルド・試験登録と既存試験の期待値変更を親自身が再レビューした結果、以下の5件を指摘する。**マージ可能・全指摘解消とは判定しない。** 利用者の指示どおり、この報告で停止し、再レビュー指摘への追加修正は行わない。

## 再レビュー指摘
以下は静的レビューに基づく。記載した失敗条件の動的再現試験は未実施。

### R1 [High] 遅延キー配送がtransport上限に到達してからキーを戻している
参照: `src/fcitx5/engine.cpp:1194-1205,2310-2321`、`src/fcitx5/engine_reply_input.cpp:284-297`、`src/fcitx5/async_client.cpp:87-97,120-126`。
`dispatchDeferredKey`のfalse後に残りのキーを戻しても、通常KEYやreleaseのenqueueは256件到達時点でabortする。failureがキューをクリアした後に旧epochのキーを戻してしまう。事前の容量確認と分割配送が必要。`b040ba2`のbool化・戻し処理は目的を達成しない追加変更として見直すべき。既存のresetQueueLimitTestはあふれ直後だけを確認し、バリア解消後の256件配送を確認していない。

### R2 [High] nativeワーカー復旧後のAUX endpoint再開漏れ
参照: `src/fcitx5/engine.cpp:2153,2297-2331,2360-2365`。
failureはAuxServiceをcloseして再開フラグを立てるが、再開処理はfinishActivateだけにある。nativeの非同期ready callbackはこれを通らないため、復旧後に設定・辞書GUI用接続が再開されない。外部ソケットのworker_retryテストでは検出できない。native復旧後のGUI再接続試験が必要。

### R3 [High] 入力隔離解除でfocus復元失敗を無視
参照: `src/worker/main.c:2566-2569`。
隔離復旧に失敗してセッションを再生成する経路はhost_focusの戻り値を確認せず隔離を解除する。LEが非フォーカスのままKEYを拒否し、frontendがE_STATEを局所拒否として扱うことでキーが失われる可能性がある。設定再読込時の再生成に導入したfocus結果確認と揃える必要がある。

### R4 [Medium] AUX共通化で別型の記憶領域をC関数へ渡す
参照: `src/fcitx5/engine_internal_helpers.h:124`、`src/fcitx5/aux_service.cpp:71,265`。
char16_tの記憶領域をuint16_t*へreinterpret_castしている。幅が同じでも両者は別型であり、型エイリアス規則上安全とはいえない。u16stringからvector<uint16_t>へ値をコピーして渡すべき。malloc/free廃止のためのこの型変換は不要なリスク追加である。

### R5 [Medium] refresh_poisonの全体解除が部分失敗を覆い隠す
参照: `src/worker/main.c:2487`。
新規W_CREATEの成功だけでworker全体のゲートを解除しており、以前focus復元等に失敗した生存セッションの状態を保証しない。恒久停止対策は部分的で、セッションごとの回復確認が必要。

## 移植と残りの整理
- 旧ブランチで修正済みだったworker回収、global_remove、AUX NUL拒否、context破棄、入力拒否・かなkeycode欠落の非致命化、電子辞典metadata拒否の非致命化、設定readbackの世代所有、handoff、予測・解説の一時拒否、情報ウインドウ回収、AUX request寿命とGUI probe対策を、現mainの機能に合わせて反映した。旧コードの一括適用はしていない。
- 旧ブランチでも未解決だったcache/caret、障害後復旧、キュー上限、多段Escapeと、main固有のM-1～M-5についても追加修正を行った。ただしR1～R5があり、対応完了と安全性の確認は同義ではない。
- 2-1のspan_link_anchor単独バリデータ、M-4の層をまたぐ全検証ヘルパ統合、2-6の軽微な重複整理まで全て完了したとはしない。用途の異なる検証の強引な統一は避けた。
- 無関係な機能の一括再実装や製品資産追加は認めなかった。一方、R1の戻し処理、R4の型変換、fixture連結のためのweak host_focus別名は、妥当性・必要性を再検討すべき。全変更が最小差分とは結論しない。
- 基点との差分は92ファイル、5815行追加・554行削除（報告書追加前）。大半は試験であるが、行数自体を安全性の根拠にはしない。

## 検証と限界
- コード先端32c9beaに対し、親が `atok-x3-fcitx5-m32:resolute` でフルビルドとDebug CTest **535/535件成功**を確認（153.25秒、skipなし）。ログ: `/tmp/opencode/atok-review-20261201/evidence/final-ctest-head.log`。
- 追加Python契約6本で16件成功（AUX共通化2、span-link2、queue/Escape4、worker復旧6、poison1、userdic1）。ログ: `final-python-head-2.log` の先頭6本。overlay試験で引数が足りず一度停止した後、正しい引数で実行し成功。
- overlay変換試験とGUI launcher関連4本も成功（GUI関連14件）。ログ: `/tmp/opencode/atok-review-20261201/evidence/final-python-extra-head.log`。最初のPython実行時のPYTHONPATH未設定も、環境指定を直して再確認した。
- Docker内repository audit成功: 988ファイルが承認済みUTF-8通常テキストで、バイナリ・アーカイブ・資産ツリーなし。ログ: `/tmp/opencode/atok-review-20261201/evidence/final-audit-head.log`。
- read-only FOPは各修正時に担当が成功を確認したが、最終先端での全体再実行は未実施。全体ASan/UBSanの最終先端での実行も未実施。個別試験の証跡はREPORT.md参照。
- caret長文preeditの実LE確認は既存probeのundefined symbolで未完了。M-3の実LE到達性も未確認。KWin終了時のunload、実GUI・native Wayland・XWaylandは未確認。Docker内成功を実GUI成功とは扱わない。
- 旧ブランチ削除、merge、push、実機導入、ユーザー設定変更は実施していない。

## 停止時点
コードは32c9beaで固定し、この報告と証跡追記のみを保存して停止する。R1～R5の修正は次回の指示を待つ。
