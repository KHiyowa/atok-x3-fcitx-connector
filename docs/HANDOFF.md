# 新環境・新セッションへの引き継ぎ

## 2026-11-28 codec-3候補系Getの保存値破壊を修正

- HEAD `78adcfb`からの第2修正。`dicset_profile`のbitmask whitelistへ候補系codec-3の7項目を追加し、worker側key判定・応答生成上限・割当配列・解放ループを合計9項目へ拡張。純正GUI bulk Getの106 keyには9対象すべてが同居するため、旧上限2のままでは不足していた。
- 値幅は候補の自動追加=4、半角全角カタカナ／英字／数字／記号候補の追加=各2、後変換候補の追加=5、かな英字置換候補の追加=2。各保存値の0/1文字列を加工せず返す。欠損キーは従来どおりprofileへ追加せず、LE既定値を維持（自動追加の既定1111を新規に保存しない）。
- REDはprofile helperと106-key bulk相当worker fixtureで確認。Docker m32 readonly FOP全体exit 0、profile unittest 8/8、bitmask plain／ASan/UBSan/LSan fixture PASS。隔離fresh-store実LEでは既存句読点6値のSave→Finish→Get／worker再起動後Get・入力効果、および候補7項目それぞれの個別Save→Finish→Get→再起動後Get、全9値のbulk Get→Save→Finish→再起動後Getを確認。Docker Debug **472/472 PASS**、ASan/UBSan **472/472 PASS**。runner末尾のrepository auditはコンテナからworktree Git metadataを解決できず失敗したが、CTestは両構成で完了・成功。実GUI／Fcitx／Waylandは未確認。詳細・制約・ログは`docs/evidence/REPORT.md`末尾。
- 変更は別コミット済み（このセッションの最後にhash記載）。実store・本番GUI・Fcitx設定は使用・変更していない。

## 2026-11-28 候補選択キーのworker profile readbackと隔離実LE確認（検証済み）

- branch `fix/property-candidate-settings`、基点HEAD `e91309486118e26a432564292e4457e478a3d01c`。通常入力roleの候補選択キーGetProperty固定shapeだけを`aux_get`内で`host_aux_get`前に判定し、既存`read_profile(&profile,host_native_mode())`経由でprofileを読む。既存のowner/mode、`O_NOFOLLOW`、regular file、inode/metadata race、legacy store tmpfs要件は維持。数値／token・section/keyの完全一致、`saving==false`、ordinary roleを要求する。GUI role、他key、他shape、SaveはLE pathを維持する。不在・読取／parse異常・key欠落・未知値は数字として返し、候補選択キーqueryをLEにfallbackしない。profile read helperの戻り値は「英字」の完全一致だけalphabet、それ以外はnumeric。
- 実LEはnetwork none、read-only product/runtime、private native store、UID 1000の隔離workerで確認。生成worker SHA-256 `adabc43e8dca5171593c8b2cdd20ddc109212f3052a7742f9cb6ade0b5f1db3c`。実LE SaveだけではFinish前の通常input readbackは「数字」のまま、Finish後は「英字」に変わり、GUI role終了後も維持。workerを再起動した新しいgenerationでも「英字」を取得し、後続新workerでも維持した。キーSの既存KEY/COMMIT経路は動作継続を確認。全wire shape・store値・試行は`/tmp/opencode/candkey_worker_reflect_result_20261128.json`、生ログは`/tmp/opencode/candkey_worker_reflect_run_20261128.log`。保存済み過去結果は上書きしていない。これはheadless実LE検証であり、実Fcitx／GUI入力の成功ではない。
- m32 readonly FOP Dockerで新規worker fixtureをnative store・legacy storeそれぞれplainおよびASan/UBSanで実行。profile helperは英字／数字／未知／欠落値を検証。workerはfake `host_aux_get`を使い、固定queryではLE host呼出0回・token echo・schema応答を検査、他key／他queryとGUI roleでは従来host pathを確認。store file不在時も数字応答。repoとIIIMF sourceはRO、legacy profile storeは専用tmpfs、network none。
- Fcitx側はmalformed AUX_REPLY（version不正）のみ`candidateKeyQuery && wireType==AuxReply`でoptional-faultとして扱う。Snapshot／Done等の破損は従来どおりfatal。候補label再描画はsession／epoch／request generation／入力generation／active/reset/savePending、reply妥当性、query自身の可視Snapshot、focusを要求し、古い`latestSnapshot_`からのfallbackを行わない。候補ラベル、保存Finish後の英字反映、不正値／ERROR／malformed AUX後の入力継続など関連5 CTestはDebug **5/5**、ASan/UBSan **5/5 PASS**。m32 FOPも全体終了成功。
- 最新の`sh tools/docker/check-fcitx5.sh`はDebug **323/323 PASS**（588.69秒）、ASan/UBSan **323/323 PASS**（600.80秒）。両構成でIIIMF依存CTestはIIIMF_SOURCE_DIR未指定のため登録されずskipされている。runner末尾`audit_repository.py`はworktree Git metadataをコンテナから解決できずexit 1だが、CTestは両方完了し成功。host側`python3 tools/audit_repository.py --working-tree`は**955 files PASS**、`git diff --check`もPASS。最新結果は`docs/evidence/REPORT.md`末尾を参照。
- 共通AsyncClient timeoutや真のtransport破損は今回もfail-closedで、共通socket closeとEngine failureにより入力は停止する。新worker経路が除去するのは通常入力roleのこの候補設定queryがLE同期AUXで詰まる経路であって、transport故障全般の局所化ではない。timeout testは未実施。カスタム選択キー配列は未対応、予測候補はラベルなし、実GUI／Fcitx／native Wayland／XWaylandは未検証。本番環境へ導入しない。

## 2026-11-27 insert nonceの定数メモリ化とHome release回帰確認

- trackerは現在のdisplayとserial high-waterのみを保持し、エンジンのdisplay/generation identity gateを通過したinsertのみをconsumeする。古いdisplayの再送はgateによって拒否される。また、serial 302〜600の連続受理と重複拒否のテストを追加した。
- Homeに戻った後は、捕捉したHomeのrelease/repeatのみを抑制し、他のキーの新しいpressは通常通り送出する。releaseを取りこぼした場合は、その後の新しいpressで抑止状態を解除する。
- Docker環境の全CTest（`test_insert_nonce`を含む）は、IIIMFソースを`/external`に読み取り専用でマウントした条件下で、Debug 467/467、ASan/UBSan 467/467 PASS。m32 readonly FOPは、ネットワーク無効、ルートファイルシステム読み取り専用、リポジトリおよびIIIMFソース読み取り専用、専用の`build/unit`のみ書き込み可能の条件でPASSした。独立監査は、リポジトリと共通のGitメタデータを同一の絶対パスに読み取り専用でマウントし、952ファイルPASS。runner末尾のauditの失敗はworktreeメタデータのマウント漏れによるものであり、独立監査で補完した。
- 実GUI、実Fcitx、Wayland、XWayland、実LE、およびstoreでの動作は未確認である。変更は未commit。

## 2026-11-27 候補なし辞典リンク後のHomeによるroot復帰

- type 22／26の「候補なし辞書表示」をrootとして保存する。viewerで適用が確認されたリンク先へ遷移した後、条件を満たす状態でHomeが押下された際にrootを再表示する。この際、Homeおよび対応するreleaseはLEへ送らず、対象context、focus、snapshot、epoch／入力generation、span identity／lease、viewer helperの有効性を確認する。説明要求の処理中や入力状態の不一致がある場合は捕捉しない。説明が表示されている場合でも、1回目のHome押下ではrootへ戻り、2回目のHome押下では従来どおりLEへ送る。
- rootのtitle、全辞書entry（本文・リソースを含む）、および選択中の辞書IDを保持する。復帰時は新しいcomposition generationで表示し、viewer上でroot identityの辞書タブを明示的に選択させる。説明タブは保持する。古いpage ledgerは破棄し、新しいroot表示のapply ack後は、同一のroot leaseから再度リンクを辿れるようにする。入力または表示が無効化された際は、rootが保持するデータを解放する。
- REDは実装を含まないca9ea46相当の隔離コピーで、type 22／26の両経路における同一root leaseのリンク再実行fixtureが失敗することを確認。最新ソースのDocker全CTestはDebug **316/316 PASS**、ASan/UBSan（直列）**316/316 PASS**。ASanで見つかった`navigation_outside` fixtureの画像base64検査時点も修正済み。Home試験と説明表示中の捕捉・2回目Home配送はDebug／ASan/UBSanで確認。Docker runner末尾のrepo auditはworktree metadataを解決できず失敗したが、repoと共通git metadataを同じ絶対パスにread-only mountした独立監査は**948 files PASS**。
- この確認は合成Engine/viewer試験であり、実LE／実Fcitx／実GUI（native Wayland・XWayland）は未確認。実store・製品資産・本番設定は使用・変更していない。

## 2026-11-26 Viewer「確定」barrierの安全性確認・デフォルト設定の有効化（未commit）

- HEAD `f172aa4b88a1379cc9cd0e1ddcaa798716e50ead`、既存の未commit差分あり。詳細な実装・RED/GREENログは`docs/evidence/REPORT.md`末尾。
- 決定論的mock barrierを用いて、focus out/inを空のSnapshotの後、DONEの前に挟み、後続キーだけが確定することを確認。focus-generation guard除去によるREDと復帰後のGREENを記録。internal Error／FORWARD／同一transaction内の古いCOMMITを組み合わせ、古い文字をcommit／forwardせず、後続キーだけが通るfixtureも追加。キャンセル済み要求IDの残りframeを処理対象から除外する。
- candidate、type 22、type 26のconfirm試験はcapability環境変数を未設定にして成功。未設定時はcandidate/span capabilityをデフォルトで有効、`ATOK_DETAIL_CONFIRM_INSERT=0`で全体を無効、`ATOK_DETAIL_CONFIRM_INSERT_SPAN=0`でspanのみを無効にする。新viewerは旧engineのcapabilityフィールドが欠落している場合に項目を表示せず、旧viewer相当は任意のフィールドを受け取ってもactionを返さない。
- Docker `atok-x3-fcitx5:detail-qt6-cjk`の全CTest Debug **313/313 PASS**、ASan/UBSan **313/313 PASS**。指定どおり`atok-x3-fcitx5-m32:resolute`でread-only rootfs／UID 1000／network none、repositoryとIIIMFをRO、`/work/build/unit`のみRWとして`sh tests/unit/test_readonly_fop.sh`に成功。
- 実GUI・Fcitx設定・store操作、stage、commitは未実施。旧viewer相当は互換動作を確認するmockであり、実際の旧バイナリを起動した試験ではない。実GUIでの選択・確定操作は利用者の確認が必要。

## 2026-11-25 大辞林「分類:地名」リンク（未commit）

- HEAD `464274afa2f7664abec3e3a518cf29bd9c564c0e`。大辞林「京橋」の分類リンク先「日本（全国）」から現れる`<A href="分類:地名">地名</A>`を辿れるよう、詳細マークアップ、ビューア、FEナビゲーション、q21/q27コーデック、ワーカー、ホストアンカーの検査条件を統一した。ASCIIコロンは語頭の完全一致`分類:`に続く非空文字列で、追加コロンがない場合だけ許可する。`a:b`、`分類:`、`分類:a:b`、`http://`、`file:///`等は拒否する。スラッシュ、バックスラッシュ、制御文字、q27固有の禁止文字、UTF-16検証、256コードユニットの上限は維持した。
- REDでは`test_span_link_anchor_red.c`に分類リンクの本文アンカーのフィクスチャを追加し、変更前のアンカー検査では許可対象のリンクが見つからず、アサーションが失敗することを確認した。detailモデル、FEパーサー／プロトコル、wireのエンコード／デコード、q21ワーカーの検索語にも、有効・不正な分類語と連鎖要求の回帰試験を追加した。
- Docker `atok-x3-fcitx5:resolute`のDebugおよびASan/UBSanで全CTest各**286/286 PASS**。対象4件（`detail_model_edges`、`span_link_protocol`、`detail_navigation_parser`、`detail_engine_navigation_outside`）のsanitizer単独再実行も**4/4 PASS**。Docker `atok-x3-fcitx5-m32:resolute`のreadonly FOP全体はplain・ASan/UBSanを含め成功し、q21ワーカーの検索語フィクスチャも通過。m32のspan-link wire/anchorはplain・ASan/UBSanでも個別実行成功。`git diff --check`に成功。
- Fcitx Docker runnerの最後のrepository auditだけは、containerからgit worktree metadata `/home/khiyowa/ATOK for Linux X3/atok-x3-fcitx-connector/.git/worktrees/atok-x3-main-docs`を解決できずexit 1。CTestのDebug／sanitizer成功とは別の失敗として扱う。短い分類語修正後の対象CTestはDebug／ASan・UBSan各3/3、m32は対象wire／anchor等の個別試験であり、全CTest／FOPの修正後再実行ではない。現行sourceの隔離実LE再試験は`/tmp/opencode/classprobe-current-20261125/FINDINGS.md`に記録し、q26→q27の京橋起点4-hopで「小分類『大阪』」に到達、q21の分類語取得・不正語拒否・後続入力も確認した。実GUI／実Fcitx、実ユーザーstoreは未確認。製品設定は変更していない。

### 2026-11-25 追加レビュー: 短い分類語の再検証

- 親レビューにより、`detail_bridge.cpp`と`engine.cpp`はUTF-8のコードポイントを処理した後に`i+=n`しているため、コロン以降の検査`i+n < word.size()`が`分類:a`等を誤って拒否すると判明した。両関数を、デコード後の位置で後続文字の有無を判定する`i < word.size()`へ修正した。
- RED: パーサーに`分類:a`／`分類:地`の受理テストを追加すると、旧パーサーで`分類:a`のアサーションが失敗した。パーサー修正後、エンジン側だけ旧判定に戻した統合フィクスチャでも、`分類:a`のナビゲーションが詳細ヘルパーへ届かず失敗することを確認した。
- GREEN: Dockerの対象CTest 3件（`detail_navigation_parser`、エンジンの`分類:a`／`分類:地` navigation fixture）をDebug／ASan・UBSanで再実行し、各 **3/3 PASS**。テストには空のprefix・追加コロン等の既存拒否も含む。`git diff --check`に成功。
- これは追加レビューに対する対象試験であり、前項の全CTest結果を置き換えない。実LE・実GUI・実Fcitx・実ユーザーstoreは未確認。stage／commitなし。

## 2026-11-23 変換・無変換キー配送方針（未commit）

- base HEAD `8c4d1376bebaade1df6a21fcf3edfc2f7cf3dd19`（XKB修正）。Henkan／Muhenkanそれぞれに独立した4択を追加し、既定は1「常にATOKを優先」。1は未確定文字列の有無を問わず、Fcitxのグローバル割当より先にATOKへ送る。2は未確定文字列なしならFcitx／ありならATOK、3は未確定文字列なしならFcitx／ありなら押下・リピート・解放を消費、4は常にFcitxのグローバル処理を選ぶ。Fcitx側で未処理のキーはATOKへフォールバックせず、元のキーをアプリへ渡す。
- 判定は既存の順序付きキュー上で、先行KEY等の結果を反映したcomposition状態に基づいて行う。Fcitx経路はFcitxのキー処理へグローバル専用で再投入し、未処理ならアプリへ転送する。押下時の配送先を解放まで保持し、リピート／解放の対、focus／epochによる無効化、既存のFcitx replay・FORWARD・native modifier guardを維持する。キュー予約に失敗したpressは消費し、対応するreleaseも消費する。
- Fcitx標準enum設定はコンボボックス向けメタデータであり、ラジオボタン表示ではない。enumの保存値はASCIIの4件だけを`FCITX_CONFIG_ENUM_NAME`に列挙し、日本語表示名は独立した`EnumI18n/0..3`へ記述する。以前の`FCITX_CONFIG_ENUM_NAME_WITH_I18N`利用では日本語名もenum値として登録される不具合があったため修正し、説明にEnum／EnumI18nが各4件だけ含まれること、ASCII値の全4件保存・再読込、日本語名の保存値拒否を設定試験に追加した。ラジオ表示が必須ならカスタム設定UIが別途必要。今回の差分にラジオ表示は含まれず、実GUIで設定画面を表示しての確認も行っていない。
- 旧`BlockIdleConversionKeys=True`を新しい選択肢3へ機械変換しない。旧値は無視し、新しいHenkan／Muhenkan設定はともに1を既定とする。REDでは新しいpolicy helperのテストがヘッダー未実装でコンパイル失敗し、helper実装後に成功。
- Dockerで`atokx3`製品用アドオンをDebug／ASan・UBSan構成でbuild。関連するmock CTestはDebug **39/39 PASS**、ASan/UBSan **39/39 PASS**。4択×未確定文字列なし／あり×Henkan／Muhenkan、設定の独立保存、グローバル割当あり／なし、アプリへのフォールバック、選択肢3のリピート、修飾キー、既存の順序／focus失効fixtureを含む。sourceはread-only、network無効。実GUI／実Fcitx／実store未使用、stage／commitなし。

## 2026-11-22 type 22／27辞典リンク仕様・実LE再確認（未commit）

- 候補なしEndのtype 22は現行FEがschema 2、8 byte（flags bit 0）で要求する。通知能力を持つsessionだけにq22 rootを公開する。legacy 4-byte schema 1は局所`E_STATE`で拒否し、session隔離やLE復元を行わない。応答type 110はschema 1のまま。
- type 27のoriginはtype 22または26。viewerの`navigation-applied` ackがある可視ページだけを後続link sourceとして認め、同じrootを起点とする最大4語のchainを行う。復元を証明できない失敗はsession隔離。FEは自動Escapeを送らず、古いworkerの任意機能`E_REQUEST`後も通常入力を継続する。
- 実LE fresh-store試験でschema 2 q22→root、非root q27、2-hop linkを実施し、Escape前に`a` KEYが受理されたことを確認。legacy schema 1は局所`E_STATE`、非隔離を確認。証跡は`/tmp/opencode/recon-type22-chain-restore/`。これは隔離fresh-storeの限定試験で、実GUI・実storeではない。
- Debug／sanitizer CTest各419/419実測。audit全runnerはexit 1であり、CTest成功とは分離する。実GUI、native Wayland／XWayland、実ユーザーstoreは未確認。編集はdocsのみ、stage／commitなし。

## 2026-11-22 校正解説タブを左端へ（未commit）

- 統合ビューアのタブを「校正解説→用例・辞典」に変更。辞典グループ内の順序とLE選択辞典の初期選択は維持する。PAGEは従来どおり用例・辞典グループ内だけで巡回し、校正解説は巡回しない。解説の追加／非表示、別scope更新時の選択保持も維持。
- 左端への移動に伴うdetail indexのずれを修正。detail選択・PAGEのdetail範囲を解説tab数分offsetし、進行中q27応答はtab位置が変わっても辞典IDからsource slotを解決する。新規画像・リンク・KWIC copy handleを表示時のglobal tab indexへretargetする。
- RED: `test_explain_viewer`に左端順序、初期選択、select、PAGE wrap、解説hide／再表示を追加。変更前viewerでtab順assertが失敗（Docker、exit 134）。GREEN: Docker `atok-x3-fcitx5:resolute`（network無効、UID 1000、capability削除）で対象CTest 8/8 PASS: `explain_viewer`、`detail_dictionary_tabs`、`detail_select_fallback`、`detail_viewer`、`detail_viewer_window`、`detail_viewer_stream`、`detail_markup_resources`、`detail_kwic_copy`。schema2 span q27応答待ちの間に解説tabを追加し、source slotを維持して結果を適用するfixtureも確認。
- 親レビュー後、元の「解説hide→in-flight q27 response」fixtureを別ケースとして復元。schema2 span q27は解説tab追加後に応答するケースに加え、解説tab追加・hide後の応答ケースも追加し、両方で正しいtab・page ackを検査する。hide時のQt tab removalがcurrentChanged経由でpending navigationを取り消し得たため、説明tab削除中はdetail traversal cancelを抑制する。
- 校正タブ先頭時に画像のQTextDocument resource URLがglobal tab indexへ更新され、資源実体を取得できること、KWIC copy markerが置換文言を返すことを追加確認。後者は初回追加試験で失敗し、HTML anchorのretargetがcopy boundary挿入より後だったため、順序を修正。辞典音声は解説tabを含む3 tab表示から音声helper processへchunk全体が渡り、解説hide後もdetail tabが残ることを確認（可聴再生の実環境確認ではない）。
- Docker Debug関連CTest **8/8 PASS**。`ATOK_SANITIZE=ON`独立buildの関連CTest **4/4 PASS**。Docker内で`QT_QPA_PLATFORM=offscreen`としてDebug／ASanそれぞれの`test_audio_viewer`も直接実行成功。worktreeのGit metadataとsourceをread-only mountしたcontainer内で`audit_repository.py --working-tree`も944 files PASS。実GUI、実Fcitx、実LE／store、可聴出力は未確認。stage／commitなし。
- 実GUI、実Fcitx、LE、storeは未使用。実機の見た目・入力確認は未確認。stage／commitなし。

## 2026-11-21 schema2 q26/q27隔離通知のFE接続（自動試験済み・実GUI未確認）

- FEの通常q26 schema2要求を8 byte payload（capability bit 0）にし、q26の入力未証明隔離通知を有効化。workerは成功q26でsession単位の通知能力を記録し、同じsessionのq27復元未証明隔離にも115 reason 1を送る。DESTROYで能力を破棄し、正確なEscapeによる手動復旧時のreason 2は既存worker経路を維持。自動Escapeは追加していない。
- FEは115をstatus areaの`ATOK: 入力を保護中 — Escapeで手動復旧`アクションとして表示し、同sessionの復旧成功通知で警告アクションを解除する。クリックが入力キーを代行する動作はない。headless Engineでforeign-session reason 2拒否、epochが古い同session reason 2の受理、focus loss時の非表示／復帰時の再表示を検査。実GUI未確認。
- IPC／仕様文書は契約を更新。115は単に受け取って捨てず、FEのstatus areaへ反映する。旧worker互換は任意queryの拒否を局所化し、通常入力継続を維持する。
- REDはHEADの隔離copyへ新しいq27 notice回帰を移し、古い`async_client.cpp`で`--q27-quarantine-notice`を実行して失敗（mock EOF、exit 1）を確認。修正後は`atok-x3-fcitx5:resolute`のDocker内で`test_fcitx_ipc`／`test_detail_engine`をビルドし、q27 notice・q26/q27 status area表示とEscape自動送信なし・旧worker拒否後の通常入力継続を含む対象CTest 5/5 PASS。`test_fcitx_ipc`全体および`--schema2-115-tests`もPASS。q26要求の既存期待をpayload 8 byte／flags=1へ更新した。さらにsession destroy後のsession ID再利用では、q26再交渉前のq27 noticeをFEが拒否する回帰を追加。
- `atok-x3-fcitx5-m32:resolute`（network none、read-only rootfs、UID 1000、外部IIIMF source RO）でreadonly FOP全体PASSし、`make worker`も成功。FOP内の`test_detail_dispatch`は復旧Escape・隔離別sessionのKEY継続をPASS。GUI・実LE・実storeは未使用。status areaの実desktop表示は未確認。
- 並行作業差分は保持。stage／commitなし。fixupは隔離基盤`5887461`またはspan link`00ef89a`（workerの通知能力・隔離通知）と通常化`b6b9d3f`（FE opt-in、表示、schema 2 payload期待）へ分割可能。docsも各変更に対応して分割する案が自然だが、統合時に親側で履歴・変更範囲を照合すること。

## 2026-11-21 校正span schema 2を通常機能化（commit `e622219`）

- 校正spanのtype 26要求を常時schema 2（4 byte、flags=0）に変更し、compile option／環境変数による切替を撤去。候補なしEndのtype 22は変更していない。
- schema 2の4 byte形式は115通知にopt-inしないが、入力未証明時の隔離は発生する。capabilityは115の送信だけを制御し、隔離後の正確なEscape KEYによる手動復旧に不要（reason 2通知だけがcapability依存）。FEは自動Escapeを送らない。
- 現sourceでは校正span schema 2は通常機能で、CMake／実行時切替はない。runnerが固定する旧addon hash `c8884cdaaaeff3aaf1a99dd0c5c1492e5b641df2455106c85c0e2ae68c8968aa`に限り、hash確認と旧buildのCMakeCache gate確認後に`ATOK_TEST_SCHEMA2_SPAN_OPT_IN=1`を渡す互換例外を設ける。これは現sourceの機能切替ではない。保存済みsnapshot artifact／hashの再生成・更新はしない。
- viewer連鎖のページ適用ack・連鎖上限等は既存実装を利用する。試験件数と現時点の検証結果は`docs/evidence/REPORT.md`末尾の2026-11-21追記を参照。
- RED確認は実施済み（詳細は`docs/evidence/REPORT.md`末尾）。利用者から受領した実GUIの動作確認報告は、通常化前の試験用opt-in導入版に対するものであり、通常化（commit `e622219`）後の実GUI成功を示さない。通常化後の実GUI、ビルド一式、実LE失敗系、隔離・復旧の失敗経路、native Wayland／XWaylandを分けた入力確認は未確認である。
- 本変更はcommit `e622219` に含まれる。保存済みevidenceと固定hash snapshot artifactは再生成・更新していない。

## 2026-11-19 通常desktop trial runner・P0修正（未commit、最終独立監査待ち）

- P1再監査対応を追加。controllerとinner workerの両方に同一nonce由来の別名を付与し、cleanupはFcitx先行停止後、両containerを正確な名前ごとに停止・不在確認する。停止／Docker照会が不確実ならcleanup不完了・非zeroで終了し、広域docker rm/pruneは使わない。二度目SIGINTをcleanup中無視する。
- Fcitx起動環境をallowlistで構築し、LD_PRELOAD等の注入系、Qt/Python plugin path、PropertyAux／DicUT関連変数を継承しない。readyはログやsocketだけでなく、唯一の同UID fcitx5 PID、session bus owner PID、`/proc/<pid>/maps`のprivate addon pathとsnapshot SHA-256を照合する。実要求前なのでactive IM、LE初期化、request handlingは未証明と明記。
- runnerは`WAYLAND_DISPLAY`をFcitxへ渡さず、shell-launched Fcitxからnative Wayland成功とは扱わない。DISPLAYを使うX11/XWayland側だけを対象とするが、XWayland実入力も未確認。
- fake unitはdesktop runner 8件、disabled launcher 3件PASS。inner worker停止失敗・controller停止失敗の個別注入、Docker照会失敗、二度目SIGINT、環境allowlist、PID/path/hash検証、停止順を含む。`sh -n`と`git diff --check`も成功。
- cleanup順変更後のworker-only実Docker試験: 2026-11-18T17:43:53Z（ホスト時計）。session nonce `80ccb6426373f6b6`、controller `atok-gui-controller-80ccb6426373f6b6`、worker `atok-gui-worker-80ccb6426373f6b6`。内側worker SHA-256 `ce6e97a256cf405ddd265ddb271e342b1555237cb5c5be91da54017a65672b11`、UID/GID 1000:1000、network none、read-only rootfs、cap-drop ALL、`/worker`はsnapshotからRO、socket UID/GID/mode `1000:1000:700`。controllerを先にstopし、続けてworker exact nameを確認、両container不在を確認した。ログ `/tmp/opencode/atok-gui-worker-check-80ccb6426373f6b6/controller.log`。Fcitx PID 1973は存在したが、起動・停止・GUI操作はしていない。
- 通常デスクトップrunnerは引き続き未実行。shell-launched FcitxはKWin seat固有native Wayland接続ではなく、session bus/display共有と非sandboxの残余リスクもある。native Wayland／XWayland入力、active IM選択、実LE初期化・変換は未確認。安全性の完全な証明とはしない。
- 最終監査指摘に対応し、`worker.sh`のDocker CLIは`ATOK_DOCKER_BIN`（未指定時`docker`）を`command -v`でPATH解決後に実行する。propertyaux plan fixtureは安全条件を緩めず、専用`/tmp/opencode/atok-gui-*` session・private `ipc`・worker binary fixtureを使う形にした。desktop runner fake testsはstdout ready handshake／bus-owner check barrierで同期し、テスト終了時はSIGINT cleanupを待つ。Makefileの`test-gui-private-trial`を標準`test`へ登録。
- Docker中心の反復確認: `atok-x3-test:bookworm`、UID/GID 1000、network none、read-only rootfs、cap-drop ALLで`make test-gui-private-trial`を5連続実行し、各回propertyaux 11/11、disabled launcher 3/3、desktop runner 8/8 PASS。fake-only試験用に空のFcitx addon directory tmpfsと通常ファイルのDocker socket代替を使い、実daemon／Fcitx／GUIには接続していない。これはshell runnerの統合実起動試験ではない。
- 証拠の訂正:先行nonce `447bff3000ee2fbe` runはworkerを先に止めたためcontroller logにworker exit 143／例外が残る。container内hash・policy等の測定記録にはなるが、正常なcontroller shutdown証明としては扱わない。後続nonce `80ccb6426373f6b6`はcontroller先行stopのworker-only試験で、helper経路での起動・hash・属性と両exact-name不在を確認した。ただし`start-desktop-private-trial.sh`全体や実GUIのcleanup受入を証明するものではない。詳細はREPORTの追記を参照。
- 追加監査対応: D-Bus activation serviceによる通常Fcitxの自動起動可能性をdocsへ明記。activation抑止は行わず、開始前／worker起動中／Fcitx readiness／実行中／cleanupでprocess一覧とbus owner PIDを再確認し、不一致でfail closed。外部process／ownerは停止せず残留として報告する。競合窓やrunner終了後のactivationを防ぐものではない。
- `worker.sh`／`worker.py`のsession名を`/tmp/opencode/atok-gui-`＋8桁英数字に限定し、private IPC directoryとcontainer名の形式・同nonce一致を検証する。Docker CLIは`command -v`で解決。PropertyAux plan fake statはDocker socketのgroup queryだけ固定し、それ以外は実statへ委譲する。desktop testは固定snapshot依存を外した独立fake artifact／hash fixtureで実行する（UID/GID 1000はrunner前提）。
- 今回のDocker反復結果により先行の試験件数を更新: `make test-gui-private-trial` 5周回連続PASS、各周回propertyaux 12/12、disabled launcher 3/3、desktop runner 14/14。worker readiness失敗／即時終了、Fcitx即時終了、SIGTERM、開始前・実行中の外部process／bus owner、bad session／IPC／container nameを含む。fake fixture試験であり実daemon／Fcitx／GUI受入ではない。
- session形式厳密化後の実worker-only Docker runも再実施（`2026-11-18T19:00:04Z`、ホスト時計）。session `atok-gui-37c4f440`、controller／workerは`atok-gui-controller-37c4f44092c6cb0e`／`atok-gui-worker-37c4f44092c6cb0e`。worker hashとUID/GID、network/rootfs/capability、RO mount、socketを確認。controller graceful stop後に両containerの不在を確認。これはhelper経由worker-onlyの範囲に限り、実Fcitx／GUI runner／LE入力を証明しない。詳細はREPORT末尾。
- 利用者指摘のP0を修正: helperを`/tmp`へコピーせず、repo内の`tools/gui/worker.sh`を元位置から実行する。`worker.py`のROOTはrepoを指す。worker buildはsnapshotの`artifacts/worker32`へ固定し、実worker hashを照合する。sessionは`/tmp/opencode/atok-gui-*`、UID/GID 1000、mode 0700。FCITX config/data homeはsessionの`config`／`data`と一致。
- 既存`worker.sh` controllerには一意名を付け、cleanupはこの名前だけstopする。controller内のworker.pyがfresh worker containerを停止する。controllerはhostのsessionだけをRW、worker buildをROでbindし、`/tmp/opencode`全体はcontroller内tmpfsにする。worker.pyのUID／peer UID／network none／read-only rootfs／cap-drop／fresh store tmpfs／製品ROの安全条件は維持。
- fake試験は新runner 5件、既存disabled launcher 3件PASS。worker readiness failure、unexpected worker/Fcitx exit、TERM cleanup、live Fcitx拒否、private HOME/XDG/FCITX dirs、repo helper path、build/container mountを確認。
- 実worker-only Docker試験は2026-11-19に実施。通常Fcitx PID 1973は実行時点で稼働していたが触らず、GUI runner／実Fcitxは起動していない。container内worker SHA-256 `ce6e97a256cf405ddd265ddb271e342b1555237cb5c5be91da54017a65672b11`一致、socket UID/GID 1000・mode 0700、worker container UID 1000・network none・RO rootfs・cap-drop ALL・fresh store tmpfsを確認。controllerとworkerの両container停止を確認。
- **GUI runnerはまだ実行禁止**。通常デスクトップのDISPLAY／WAYLAND_DISPLAY／session busは意図的共有で、残余リスクがある。環境変数継承、Fcitx addonの実起動／fallback拒否、実GUI・native Wayland・XWayland入力は未確認。最終差分の独立安全監査が通るまでは、利用者向けGUI実行手順を案内しない。詳細は`docs/gui-private-trial.md`、証跡は`docs/evidence/REPORT.md`末尾。
- HEAD・既存CMake差分を含む作業ツリーを保持。stage／commitなし。旧`start-private-trial.sh`は`UNSUPPORTED`のまま。
- 追加監査対応: Fcitxのfork～`$!`記録区間はsignalを保留し、子PIDと`/proc` starttimeを記録後に通常cleanupへ戻す。停止・ escalation前にもidentityを照合し、別PIDへ変化した場合はsignalせずcleanup不完了。Docker cleanupはinspectしたexact-name `Created` containerを個別rmし、controller CLI reap後にexact nameを複数回照会・cleanupする。照会不能／container残留は成功表示しない。`/tmp/opencode`はsession作成前に非symlink・実UID所有・mode 0700を要求。
- fake試験をdesktop runner 19件へ拡張（Fcitx/controller各fork直後TERM、Created、遅延create、危険scratch modeを含む）、`worker.py` main／cleanup負例4件を新設。worker helperはCreated containerをexact nameで除去し、container不在を照会できなければ例外終了する。`docs/gui-trial.md`冒頭に旧手順と新runnerを混同しない注意を追加。artifact消失時は再構築・hash再確認が必要で、推測復元しない旨も記載。
- 前回の独立監査では重大な未修正欠陥は指摘されていないが、ユーザーの実操作は未実証。利用者自身がリスクを理解して行う場合の手順を`docs/gui-private-trial.md`へ追加し、旧来の実行禁止文を更新した。DISPLAY／session bus共有、D-Bus activation非抑止、native Wayland対象外、異常時Escapeを送らないこと、通常Fcitx復旧を明記。エージェントは実Fcitx・GUIを操作していない。
- worker-controller fork race追加後、Docker `atok-x3-test:bookworm`（UID/GID 1000、network none、read-only rootfs、cap-drop ALL、repo RO、専用`/tmp/opencode`）内で`make test-gui-private-trial`を5回連続実施。各回propertyaux 12/12、launcher 3/3、desktop 19/19、worker main 4/4 PASS。fake Dockerのみで実daemon／Fcitx／GUIなし。現Fcitx PID 1973は稼働中だが触れていない。commitなし。

## 2026-11-18 schema 2 span-link viewer適用確認・実LE R7/R8（未commit）

- HEAD `76ecd5a1f5291b90e52545ff4b2f982814da0629`。作業ツリーには今回対象外のCMake・source・test差分が存在し、既存変更を保持している。今回の編集はdocsのみ。commit／stageなし。
- viewerのcurrent-spanページについて、表示・資源検証・適用が完了した後に`navigation-applied`を返し、そのack済みページだけを次のlink sourceとして認めるFE/viewer連携を追加した差分。sourceごとにpage tokenを束縛し、同一rootのword chainを最大4語、FE台帳を最大16ページに制限する。未ack／stale／不一致は認可しない。`applyAck:true`が初期displayでの能力交渉で、legacy viewerには一段表示を残し連鎖を許可しない。詳細は`docs/ipc-v1.md` §27と`docs/detail-viewer-protocol.md`を参照。
- 隔離実LEはworker CLIでR7、R8各1試行。R7ではq26 selected index 0に対する非選択source 2から「的[4]→的[2]」のschema 2二語chainが成功（116 1件、DONE 0、ERRORなし、資源7件、q26後snapshot一致、後続SPACE成功）。R8ではselected index 0のsource 0から「的外れ→的[2]」が成功（116 1件、DONE 0、ERRORなし、資源12件、snapshot一致、後続SPACE成功）。いずれもrootfs read-only、network無効、製品runtime read-only、fresh store、UID 1000、実home・GUI不使用のrunner記録がある。R7/R8のsummary: `/tmp/opencode/spanlink-chain-r7-20261118/evidence/r7-summary.json`、`/tmp/opencode/spanlink-root-source0-20261118-02/evidence/source0-summary.json`。これはworker CLIの隔離実LE試験であり、viewerの実GUI成功ではない。R8の先行one-hop探索は予期しない応答時に停止した試行で、成功証跡として数えない。
- 最新Docker CTestはDebug／sanitizer各266/266 PASS。ただしrunner終端のworktree Git監査アクセス失敗によりrunner全体の終了値は1。別のreadonly FOP全体exit 0は今回のviewer最終修正より前のsourceによる結果であり、最終差分全体の成功とは扱わない。viewer関連19件はPASS。詳細なログ位置は実行領域のrunner記録を参照し、上記の件数・終了状態を混同しない。
- 【2026-11-18時点の記録・現行訂正は本書先頭およびcurrent-specを参照】`E_STATE`単独では局所失敗とsession隔離を識別できない。type 27の出力観測による`E_STATE`は隔離せず入力を保持し、input drift／検索・復元失敗は対象sessionを隔離する。type 27には115通知がない。schema 2の4 byte／flags=0でも隔離は発生し得るが、115は送信しない。隔離後の手動Escapeはcapabilityを要しない一方、FEが自動Escapeを送ることはない。
- **未確認**: viewerの実GUI、native Wayland／XWayland別の実入力、実Fcitx5、実LE失敗系、type 27音声111。今回のDocker CTest・viewer 19件・worker CLI試験を実GUI受入へ読み替えない。安全な手動確認の範囲は、利用者が既に用意した隔離試験環境と一致するaddon／worker／viewerを使い、通常の変換後に既存の詳細表示が開閉・タブ表示できるかを、native WaylandとXWaylandで別々に確認すること。個人情報を含まない短い文字列だけを使い、設定・環境変数・自動起動・入力メソッド選択を変更しない。schema 2連鎖やリンク試験を実GUIで有効化する手順は現時点で提示しない。異常時は追加入力を止め、可能なら通常のアプリ切替だけで入力状態を保留し、再起動・設定変更・Escape連打は行わず、アプリ名、経路（Wayland/XWayland）、使用版、操作、表示、時刻、関連ログを共有する。試験のため設定変更が必要になった時点で作業を止め、事前確認を求める。今回は設定変更を行っていないため戻し操作も不要。
- `docs/ipc-v1.md`と`docs/detail-viewer-protocol.md`の連鎖／ack記述を現差分に整合させ、`E_STATE`の判別限界とschema 2 opt-in条件を追記。詳細は`docs/evidence/REPORT.md`末尾。

## 2026-11-18 span link 二段探索 host試作・overflow分類とhop上限（commit `85a30f8`）

- HEAD `85a30f8`。host層試作として、成功したリンクhopごとに選択辞典path・見出し・本文・revision・output sequence・depthをcapture所有の複製として記録し、`host_span_link_search_next` が最後の検証済みリンク先表示から同一取引内で2段目以降を検索する。root証明（original path／heading／body／prefix）はhopでも変化せず、復元は従来通りrootへ行う。link hopはwireへ出さない。
- 分類契約は `search` と対称化した。output sequence overflowは同一性・incarnation検証を通過したcaptureに対してのみ capture clear＋`OUTPUT_SEEN`（legacy capture）または既存incarnation失効経路経由の `ERROR`（leased capture）で、alias・stale incarnation・hop無し・depth上限超過・引数不正の呼出はLEイベント0・sequence未消費・capture保持・より新しいroot不変の無副作用拒否である。alias代入れがregistered sessionのroot bufferをfreeしていたASan実測のuse-after-free／double-freeを解消した。
- hop深さ上限 `HOST_SPAN_LINK_MAX_HOP_DEPTH=4` を追加し、`search`／`search_entry`／`search_next` の入口でフレーム送信前に拒否する（uint32 wrap回避、拒否後はrestore継続可能）。hop途中のlease revalidateはverified revisionがrestore時のみ前進するため原理的に失敗しrootを失効させる。連鎖は単一取引内でrestoreまで完了し、revalidateはroot復元後に限定する契約を `le_host.h` のコメントに明記した。
- tests/unit/test_span_link_chain_red.c は6用例（2hop成功、overflowのsearch基準、overflow停止、stale captureの新root保護、depth cap、alias保護）でCTestとreadonly FOP（plain／ASan・UBSan・LSan）に登録済み。test_span_link_host_contract_red.c には未登録session・overflow時のsearch_next無副作用（capture不変・root nonce非消費）を追加した。Docker32のhost 5 suite＋contract（plain／ASan・UBSan・LSan）とreadonly FOP全体がexit 0。監査probe（`/tmp/opencode/overflow-audit/`）の再実行でも stale・hop-less・alias・foreign いずれも拒否のみ・root生存・lease clean releaseを実測した。
- 未完了: `host_span_link_search_next` のproduction caller（worker）とhop列のwire payload、FEの発行ページledger設計は未実装。真の二段リンクの実LE検証、type27音声111、実LE失敗系、実GUI／native Wayland／XWayland／実Fcitx5は未確認。実LE二段probeと実GUI手順の提示が次の段階である。

## 2026-11-18 span link root lease・同一q26 rootからのtype27複数回（未commit）

- HEAD `ea805af` に未commit差分がある。q26 schema2の成功により公開されたrootに対して、session内で1件のleaseを取得し、leaseが有効な間は同じ`origin_request`に対するtype 27を複数回実行できる。workerはone-shot capture APIを直接呼ばず、leaseのacquire／revalidate／capture／releaseとローカルclearだけを使う。lease handle・nonce・captureはwireへ出さず、clientが指定できるのはq26 origin ID、source表示位置、語だけである。
- rootごとにownerは1件であり、generation／nonce／ownerの一致をLE操作前に再検証する。nonceはhostがpublish時に採番する単調なcounterであり、client入力でも自己申告tokenでもない。ただし、publish incarnationの同一性のみを束縛し、render／音声／114送信の実成功までは証明しない。既存publish tokenの自己申告制約は残る。
- 失効条件は、受理されたq26 schema2（LE操作前）、q26失敗・入力未証明、有効なKEY、`FOCUS=0`、DESTROY、q26再publish、output観測・sequence overflow、verified revision／表示hash／path／prefixのdriftである。staleなincarnationの失効は、より新しいrootへ波及しない。BasicAux sequenceはrootとcaptureにhigh-water markを引き継ぎ、複数回取得で再利用しない。one-shot captureがleaseの履歴を継承する場合も同様である。
- 116はsearchとrestoreの成功後にだけ送る。output観測時は116を送らず`E_STATE`で対象sessionの入力を保持し、隔離しない。入力drift・search／restore失敗は116を送らず対象sessionを隔離し、他sessionとworkerは継続する。type 27は115通知capabilityを持たないため、この隔離は追加通知を伴わない。
- fake fixtureで同一q26 rootへの2回のtype27が各1件の116（schema2・result=1）、音声111各1回、BasicAux sequenceの単調増加、root復元（selected=0、body復元）を確認した。lease単体fixtureは再検証、one-shot互換、output overflow、未消費KEY grant、acquire失敗、空prefix正常化、不正prefix、sequence非再利用、one-shotへの履歴継承、未完了captureの旧sequence拒否を確認している。Docker32のhost 4 suite（plain／ASan／UBSan／LSan）とreadonly FOP全体も成功した（`/tmp/opencode/lease-doc-20261118/fop3.log`、exit 0）。これらは合成fake LEであり、実GUI・実入力の成功を意味しない。
- 【当時の記録】実LEのlease再利用はR5で2試行確認した（`/tmp/opencode/spanlink-lease-r5-20261118/evidence/FINDINGS.md`）。各fresh storeで同一q26 rootへのtype27を2回実行し、各回116が1件、DONE 0、ERRORなし、q26直後snapshot一致、続くSPACEも成功した。詳細はREPORT末尾。確認したのは同一q26 rootからの複数回取得であり、二段以上のリンク先を起点にさらにたどる連鎖とは異なる。type27音声111、lease内部値、sequenceの実LE内部利用、安全設定の独立測定、実LE失敗系、実GUI／native Wayland／XWayland／実Fcitx5は未確認。今回store操作差分は記録していない。schema2要求は当時opt-inであり、2026-11-21の通常機能化後は本書先頭を参照する。別ページを起点とする連鎖リンク、過去ページ再開、リンク先を新rootとする連続リンクは未実装。
- `docs/ipc-v1.md` のtype27節を現契約へ更新し、one-shot rootの2回目拒否という旧記述を複数回lease契約に置き換えた。source/testは変更せず、commitもしない。既存証跡は上書きせず、`docs/evidence/REPORT.md` 末尾へ今回分を追記した。

## 2026-11-18 span link 一段取得・ordered restore（未commit）

- 【当時の記録】HEAD `e07d73e` に未commitのsource一段対応差分がある。q26で公開されたrootを起点に、type 27で指定された表示source位置を一度だけ参照する。選択sourceに限らず非選択sourceも指定でき、q26の表示順indexではなくsourceに対応するowned pathでリンク先を検索し、rootを復元する。リンク先辞典の資源は出力前にstageし、116等の出力開始後にLE操作を行わない。入力復元が未証明の場合は対象sessionを隔離する。復元順序検証と空prefix正常化を含む。リンク先からさらにたどる連続リンクは未実装。schema2要求は当時本番既定で有効化しておらず、2026-11-21の通常機能化後は本書先頭を参照する。
- 実LE証跡 `/tmp/opencode/spanlink-restore-r4-20261118/evidence/FINDINGS.md`。repo外の隔離コピーからworkerをビルドし、各試行fresh worker/store、network無効・製品資産read-onlyで実施。3試行ともq26 `selected=0`、sourceは新明解2件・広辞苑1件で、いずれもselectedとsourceが異なる。q26は3辞典、音声111を1件ずつ含む。type 27の116は各1件、done=0、resource_count 3/10/15、type 27に付随する音声111は0件。
- 3試行でq26直後とtype 27後のsnapshotが一致し、続く通常SPACEはdone=0、115なし、commitなしで候補表示へ進んだ。実LEでは成功例のみで失敗系は発生させていない。入力未証明時のsession隔離、他session継続、Escape復旧、出力後のLE操作停止はfake fixtureでの確認であり、実LEの失敗動作を確認したものではない。type 27音声111の実測と実GUI／native Wayland／XWayland／実Fcitx5は未確認。
- 旧HANDOFF先頭の2026-11-17記録は当時の状態であり、旧root-publication-only段階と混同しないよう本節を最新状態として追記した。`docs/evidence/REPORT.md` は既存記録を残し、今回分を同文書の末尾へ追記した。

## 2026-11-17 span link 一段取得（未commit）

- HEAD `829d9ca`、未commit差分あり（当時）。選択rootの一段リンク取得を実装。q26 schema2の選択rootを基点にtype 27を一度だけ許可し、リンク先検索後にrootを復元する。非anchor語・stale role／状態・再利用要求は拒否する。非選択辞典の連続リンクは未対応。後続のHEAD・実測は最上段の2026-11-18 lease節を参照。
- 実LE隔離probeはネットワーク無効・製品読取専用・fresh storeで実施。q26 schema2の114で3辞典と資源12件を取得し、実anchor「的外れ」から116 schema2を取得、DONE 0を確認。今回の項目は音声宣言がなく111は発生していない。実LE probeで確認した拒否はcapture段階の拒否で、その場合は後続入力が継続した。restore失敗・input drift時の隔離はfake LE試験で確認し、当該sessionはEscapeまで保護される。他sessionとworkerは継続する。outputのみでは隔離せず同session入力を継続する。詳細は `/tmp/opencode/spanlink-read-only-20261117/FINDINGS.md`。
- FE最新の親実行は256/256 PASS。レビュー記録の253/254はFE cancel前の結果であり、最新結果と混同しない。32bit readonly FOP最新のplainおよびASan/UBSanも親実行でPASS。要求中でない116は局所破棄し、入力IPC接続を維持する。通常headless同音語の失敗は証拠ログがないため、baseline確認済みと断定しない。
- 【当時の記録】FEのschema2要求はtest opt-inで、本番既定では有効化されていなかった。2026-11-21の通常機能化後の状態は本書先頭を参照する。通常type 21は維持。実LEの音声111経路および実GUI（native Wayland／XWayland）は未確認。

## 2026-11-17 q26 root publication caller接続（未commit）

- `correction_span_reply` でaccepted schema2 queryの入口から旧rootを失効させ、captureをtransaction/render/audio/114送信まで保持し、送信成功後の単一地点でrootをpublishする接続を実装済み。publish後のlink capture/search/restoreを呼ぶFEまたはworker production経路は未接続。rootはhost_sessionあたり単一snapshot slotで、page table・non-root entry・body hashは未実装。
- transaction/render/audioなどの各失敗ではcaptureをabortし、既存のUNPROVEN quarantine分類は維持。publish失敗は既送114をERRORへ変えずrootを利用不可のままにする。fixtureではgrant消費後の再query失敗と、grant再arm後に実driftでcaptureを拒否するcaseを区別し、plainでもabort call/active capture/owned fieldを計数検証する。
- tokenは固定magicとcaller自己申告で、session/request/captureに結び付かず再利用可能。成功を機械的に証明するものではない。production側では生のtransaction rcとrender/audio/send結果を同一callerで確認してからのみ設定する。
- 独立レビュー `/tmp/opencode/review-q26-root-publish-20261117-01/REVIEW.md` は、当時の差分をDocker32 plain・ASan/UBSan/LSan・FOP・CMakeで確認。関連CTestの22失敗名はHEAD baselineと完全一致（detail helper/一時領域前提の既存環境失敗）。追修正ではgrant消費と実drift capture失敗を別fixtureにし、render/audio/transaction/output失敗のabortをplainでactive/owned state込みで数えるtest-only seamを追加した。
- 追修正後のDocker32 readonly FOP全体はplain＋ASan/UBSan/LSanでRC=0。追加11 modeのplain/sanitizer実行、mutantによるplain abort検出と「114後publish失敗をERROR化」の感度確認、CMake全target build、schema2 transaction/host/audio CTest 105/105 PASSを確認した。詳細と独立レビューのbaseline差分は `docs/evidence/REPORT.md` 末尾。
- 実LE・実home/store・実GUI（native Wayland／XWayland含む）未使用。Docker合成fake-LEの成功を実環境の入力・リンク動作成功とは扱わない。未commit・未stage。

## 2026-11-16 schema2 dispatch safety review（初回停止時点）

- Workerのschema2 type26 dispatch案と115 capabilityを追加し、出力stickyの後も実host verifyで入力状態を検査。入力未証明だけsession隔離、確認済み入力の選択／restore局所失敗は`E_STATE`。schema1は保持。flag bit 0 opt-in時の通知順は115→ERROR→DONEで、114は出さない。
- Docker C32 readonly FOP full＋ASan/UBSan/LSan成功。実`le_host.c`＋synthetic fake LE transaction、schema2 transaction分類、およびclient `fcitx_ipc`も成功。証跡は[`evidence/REPORT.md`](evidence/REPORT.md)の2026-11-16節。
- この節は統合fixture作成前の停止時点を記録する。後続の再開・fixture・検証状況は直下の再開節を参照。

## 2026-11-16 dispatch統合再開（受入未完了）

- 独立レビュー `/tmp/opencode/review-q26-dispatch-20261116-01/REVIEW.md` を受け、`test_readonly_fop.sh` のhost fixture linkから重複定義元 `wire.c` を外し、実dispatch依存の`electronic_title.c`／`aux_wire.c`等を加えた。後続の独立レビュー `/tmp/opencode/review-q26-dispatch-20261116-02/REVIEW.md` でDocker C32 readonly FOP全体 plain・ASan/UBSan/LSan成功を確認した。
- reviewで確認された到達性: `SELECT_FAILED`は入力状態が可視検証された場合に維持され得る。通常の実host経路では`RESTORE_FAILED`と入力証明済みの組合せは到達不能で、restore不一致は`INPUT_UNPROVEN`へ分類され隔離される。従って「restore失敗後に通常KEY継続」は保証しない。`INPUT_UNPROVEN`後はsession隔離し、通知はcapability opt-in時のみ。
- 受入fixtureのflags=0 driftとSELECT_FAILED後KEY継続は2回目レビュー指摘で修正し、FOP plain/ASan両loopおよびCMake/CTestへ登録。今回のC32 readonly FOP全体はPASS。隔離table満杯fail-openは通常session lifetimeでは到達不能とのレビュー結論を維持し、実装変更は行わない。`RESTORE_FAILED`を入力証明済みとして記録しない。実LE・実GUI・実home未使用、commit／stageなし。`D AGENTS.md`と旧未追跡REDを保持。

## 2026-11-16 schema2 current-span renderer Stage A

- HEAD `7b2040d` の専用schema2 rendererを追加。transaction resultの選択entryは捕捉時のowned path一致から確定し、wireには `schema=2, title, selected_index, entry_count` と `span-only:N` の各name/body、`resource_state=NOT_FETCHED, resource_count=0, omitted_count=0` を出す。owned pathは非公開。
- 既存schema1 renderer・type26 dispatch・FE・通常経路は未接続／不変更。Stage A wire契約は `docs/ipc-v1.md` §「校正対象spanの電子辞典cache参照」。
- C32 Docker（network none、UID 1000、IIIMF source read-only）でtransaction/host関連44件、ASan/UBSan同44件がPASS。実LE・GUI・実homeは未使用。renderer単体のdispatch/FE統合は未実施。

## 2026-11-05 現在の参照先（文書整理後の案内）

- 現行機能・互換維持範囲・安全境界・確認済み／未確認の要約は [`current-spec.md`](current-spec.md)。
  現在のプロセス構成と状態所有は [`architecture.md`](architecture.md)。入口は [`../README.md`](../README.md)。
- 今回段階: review項6の文書整理。READMEを入口へ整理し、旧README全文と旧headless architectureを
  [`history/`](history/README.md)へ保存した。製品コード・IPC schema・旧viewer scopeなし形式は変更していない。
- 確認済み: Engine段階Debug 228/228、ASan 227/228（既存DETAIL-002のみ）。viewer段階Debug／ASan各228/228。
  worker C32、parent workerのreadonly FOP／native store／`make test`／help、`make probe check-ipc check-probe`、
  production addon/viewerのLayerShell・KWin placement buildは成功。詳細は `evidence/REPORT.md` の2026-11-05節。
- 未確認: 今回リファクタ後の実GUI（native Wayland／XWayland・KWin・実Fcitx5・実アプリ）、
  実GUIでのcontext切替／複数候補表示・クリック、実ホーム接続。
  worker補助ASan 2 fixtureのリンク未解決、audit既存5ファイルUnapproved、DETAIL-002は未修正のまま。
- 以下の時系列記録は内容を変更せず保持する。古い仕様・未対応の記述は書かれた時点の状態であり、
  現行の対応範囲は `current-spec.md` を優先する。

## 2026-11-05 同音語optional通知のmalformed耐性

- 識別済みBasicAux `0x88100003` の不正payloadは旧homonym cacheを原子的に失効し、fatal callbackにせず通常入力を継続する。未知命令、callback構造異常、preedit／commit等の必須経路は変更しない。診断は `ATOK_HOMONYM_DIAG=1` の固定reasonのみで既定off。
- callback中に入力contextへ安全に結び付けられる既存Fcitx通知APIを確認できず、画面通知は追加していない。Docker `tools/docker/check.sh` は既存 `test-kana-baseline` の `AddressSanitizer:DEADLYSIGNAL` で停止し全suite未完了。実GUI試験なし、未commit。

## 2026-11-03 キー配送の固定処理見直し

- 利用者は推測候補のTab操作が実GUIで動作すると報告。Tab／Ctrl+上下の候補向け固定横取りはなく、非native idle Ctrl+Cの直接配送だけを除去候補とした。fresh store実LEではidle Ctrl+CにFORWARDを確認。idle Ctrl+CもATOKへ渡し返却に従う変更を実施。親独立Docker Qt有効Debug **227/227 PASS**（`/tmp/opencode/atok-help-consistency-parent-20261102-01/key-routing-ctest.log`）。別非Qt構成の詳細表示系65件失敗は原因未確定。変更後の実GUI Ctrl+C／クリップボードは未確認、未commit。

## 2026-11-02 ヘルプ配置・公開先・メニューの調査と更新

- 利用者の実環境でヘルプ表示を確認したとの報告を受領（ブラウザ等の詳細未報告）。snap Firefoxが `/opt/atokx3` を読めないとの報告を受け、製品 `help`／`information` の公開コピーを `/usr/share/doc/atokx3` にstageし、Fcitxメニューのopenerを公開先へ変更。後続の利用者指示で新規stageは `/usr/share/doc/atokx3` のみに一本化し、既存 `/opt/atokx3/doc` は変更しない方針へ更新。純正設定画面内Helpは対象外。
- ヘルプメニュー非表示について旧addon＋新helper、LIBDIR不一致を隔離再現したが実機原因は未確定。stage/installでaddon内helper pathを検証し、欠落・不安全時は固定警告。異なるLIBDIR、製品LEとaddonの同名ファイルも検査する。
- Dockerで関連unit 20件（配置先一本化時）、Help Python 19/19（snap対応）、16/16（メニュー非表示対応）、初期helper実装時12/12が成功。Qt有効Debugは各 **226/226 PASS**。実製品資産ROのstage／installer dry-run成功。snap Firefox／VMでの表示、導入、実GUI再確認は未実施。調査資料は管理外 `investigation/atok-snap-help-access-20261102-01/FINDINGS.md`、`investigation/atok-help-menu-missing-20261102-01/FINDINGS.md`。

## 2026-11-02 校正・省入力問い合わせ遅延の修正（実GUI未確認）

- 利用者は `4242245` の同一ビルドを確認後、「おめにかかっていただく」の変換後Endでツールチップと解説が出たと報告。隔離調査 `investigation/atok-correction-display-delay-20261102-01/FINDINGS.md` は、実LEがSpace直後に校正tipを保持し、Homeで解説を生成する一方、`ee61948`以降の合成FEでは問い合わせが後続キーまで遅れる条件とHome時HIDEで解説問い合わせが抑止される条件を確認。実LE+FEでの校正表示自体は未再現で、実GUIの原因確定とは区別する。
- HIDE時の認証済みsnapshot保持とbusy drain時の有限再試行を実装。親RED `window_actions_hide-query` と新たなHIDE・focus・stale・再問い合わせ防止回帰を追加。親独立Docker Qt有効Debug **224/224 PASS**、ASan/UBSan **208/208 PASS**（`/tmp/opencode/atok-detail-separate-20261031-01/{correction-ctest.log,correction-sanitize.log}`）。実GUI・再割当は未確認。利用者の指示でcommitする。push・導入は未実施。既存の `D AGENTS.md` と `docs/.gui-trial.md.swp` は保持。

## 2026-11-01 解説と用例・辞典の通知別切替（実GUI未確認）

- 利用者の希望により単一ビューアを維持し、ATOK通知を基準に解説と用例・辞典のタブを選択。辞典のPAGEは用例・辞典だけを巡回し、解説を含めない。キー名を固定判定せず、通知がなければ切り替えない。既に同音語がliveのときHome後のEndに再表示通知がない場合は用例へ戻らない制約を利用者に説明済み。`investigation/atok-unified-detail-switch-20261031-01/FINDINGS.md`。
- 親独立Docker Qt有効Debug **218/218 PASS**、ASan/UBSan **202/202 PASS**（`/tmp/opencode/atok-detail-separate-20261031-01/{final2-ctest.log,sanitize-ctest.log}`）。途中の辞典検索オフ時に選択要求へ不要なIDを含める問題を修正後に再検証。addonとviewerの同時更新が必要。PageDown等でATOKが解説通知を再送すると解説が選択され得る。実GUI・再割当は未確認。利用者の指示でcommitする。push・導入は未実施。

## 2026-10-31 ビューア初期サイズ変更

- 利用者の希望で統合ビューアの初期サイズを280×420から400×440に変更。最小180×220は維持。親独立Docker Qt有効Debug全CTest **213/213 PASS**（`/tmp/opencode/atok-window-size-20261031-01/final-ctest.log`）。commit `18de27a`導入後、利用者が「確認できた」と報告。詳細な入力経路は未報告。
- 利用者は候補番号の半角スペースを実GUIで確認済み。追加依頼により番号を `1. ` 形式にし、重点テスト2/2成功、commit `c4b440e`。

## 2026-10-31 純正同音語用例窓のサイズ調査

- 管理外 `investigation/atok-native-homonym-window-size-20261031-01/FINDINGS.md`。純正kind 0の静的解析では初期client幅400px・初期／fallback高さ440px・最小200×100px、高さは本文等に応じて可変で画面高の2/3が上限。本文viewportの固定サイズは未確定。古い同梱help画像の外形400×266・本文372×238は環境／版不明の参考値で、現行Linux版の実測ではない。純正GUIの隔離実測は環境不足で未実施。connectorの280×420は独自設定。

## 2026-10-31 候補番号の間隔（実GUI未確認）

- 通常候補の表示用番号ラベル末尾に半角空白1つを追加。候補文字列・コメント・選択番号を変更せず、予測候補のラベルは変更しない。Fcitx classicui等では描画上の間隔になるが、Plasma kimpanelや利用者の実GUIでの見え方は未確認。調査 `investigation/atok-candidate-spacing-20261031-01/FINDINGS.md`。
- RED `/tmp/opencode/atok-candidate-spacing-fix-20261031-01/red.log`、親独立Docker Debug／ASan・UBSan各 **198/198 PASS**（`/tmp/opencode/atok-remaining-fix-20261031-01/{spacing-debug.log,spacing-sanitize.log}`）。半角空白は利用者が実GUIで確認、`ffcc517`にcommit済み。その後 `c4b440e` でドットを追加し利用者が「確認できた」と報告。

## 2026-10-31 Escの標準動作調査

- 利用者の変換中Escで全文字が消えるとの質問について、管理外 `investigation/atok-escape-semantics-20261031-01/FINDINGS.md`。Linux X3標準スタイルの隔離実LEではEscは全文字削除、Backspaceは変換取消、Insertは全変換取消で読みへ戻る。純正helpとも一致。利用者の設定・実GUI・MS-IMEスタイルへの切替結果は未確認。実装や設定の変更なし。

## 2026-10-31 残りキーのATOK配送（実GUI未確認）

- 利用者の承認により、候補一覧表示中の↑をLOOKUP 5ではなくATOKへKEY配送。無修飾Insert／KP_Insert・KP_Enter・F2〜F5・F11とCtrl+F11／F12を追加。CapsLock／NumLock／Repeatは許容し、他の未確認修飾は対象外。テンキー数字、無修飾F1／F12は変更しない。
- 隔離fresh store実LE対照は管理外 `investigation/atok-remaining-key-semantics-20261030-01/FINDINGS.md`。標準設定での↑のKEYと従来LOOKUPの観測結果は一致。InsertのkeyCharは文字誤入力を避け0とする。Ctrl+F11／F12の実GUIウィンドウ表示、再割当、native Wayland／XWaylandは未確認。
- 親独立Docker Debug／ASan・UBSan全CTest各 **198/198 PASS**（`/tmp/opencode/atok-remaining-fix-20261031-01/{red.log,final-debug.log,final-sanitize.log}`）。旧↑LOOKUP前提の詳細表示テストはKEY配送に移行し表示維持・更新を検査。実GUI確認は未実施。利用者の指示で本変更をcommitする。push・導入は未実施。

## 2026-10-30 PageUp／PageDownのATOK配送

- **利用者実GUI確認**: commit `8dbad13`について「動いてます」と報告を受領。アプリ・入力経路や個別のページ操作の結果は未報告。続けて他のキーへの対応を依頼された。
- 利用者は追加で、純正Linux版でHomeの解説とEndの同音語用例が同時表示されるか、現在のキー操作で解説通知がそもそも届くかを質問。統合タブはアドオン側の設計であり、純正UIの同時表示を意味しない。進行中の残キー調査の後、実LE通知・本文取得条件と純正UIの表示条件を区別して調べる。未調査のため確定しない。
- **解説・用例の調査結果**: `investigation/atok-linux-explain-homonym-coexistence-20261030-01/FINDINGS.md`。fresh storeの校正指摘「おめにかかっていただく」→Space→Homeで0x87解説通知・q25本文7行を実測。指摘なし「つ」ではHomeで解説通知なし。「解説表示しない」でも通知なし。Home後Endでは解説cacheを保ったまま電子辞典SHOW通知が発生し、逆順End後Homeでは電子辞典HIDEが発生。今回両本文が揃う語・純正2窓の実際の同時表示は未確認。同音語0x88 SHOWも今回未観測。現在addonの統合巡回は独自UIで、detailDisplayed_がない解説単独状態でEndによる巡回は起きない。調査のみ、実装変更なし。
- 利用者の承認により、候補一覧表示中もPageUp／PageDownを固定の候補ページ操作へ変換せず、ATOKへKEYとして渡す。利用者の設定ではPageUpが末尾1文字確定、PageDownが先頭1文字確定。画面上の候補ページ操作と候補クリックは既存経路を維持する。
- 親独立Docker Debug／ASan・UBSan全CTestは各 **198/198 PASS**。Pageキーの配送、候補リストのnext／prev、busy・境界・stale clickを合成fixtureで確認。ログ `/tmp/opencode/atok-page-fix-20261030-01/{red.log,parent-debug.log,parent-sanitize.log}`。実GUIは未確認。利用者の指示で本変更をcommitする。push・実機導入は未実施。
- Page以外の固定キー処理がATOKのカスタム割当と衝突する可能性について、disassembler `ses_e73efeb20ffemWLGoSd6SwdUI1` が別途調査中。Page修正だけで他キーを変更しない。
- **固定キー監査結果**: 管理外 `investigation/atok-fixed-key-interception-audit-20261030-01/FINDINGS.md`。HEAD `4fc4eb7`の候補一覧表示中には無修飾↑がLOOKUP 5へ固定変換され、ATOKのカスタム割当と衝突し得る。Pageキーは今回の未commit修正で透過予定。Insert等の`mapKey`未対応キーはLEへKEY送信されずアプリへ返る経路があり、純正helpのInsert取消に影響し得る。合成FEでの検証であり、実GUI・再割当対照・↑の純正実LE動作は未確認。今回の修正範囲はPageのみで、↑や未対応キーは変更していない。

## 2026-10-30 変換中の下キー部分確定（実GUI未確認）

- **利用者による実GUI確認**: commit `4fc4eb7`の候補一覧表示中の↓部分確定・Shift+↓1音確定はいずれもOK、↑もOKと報告。PageUp／PageDownは候補一覧表示中に無反応、非表示では動くとのこと。利用者のATOK設定ではPageUpが末尾1文字確定、PageDownが先頭1文字確定。候補クリック結果、アプリ・入力経路、以前のPage動作は未報告。Pageキーの配送経路・純正割当の限定調査を開始し、設定変更や実装は行っていない。
- 利用者から候補クリックも正しく動作したと追加報告。前項の候補クリック未報告を訂正する。
- **Pageキー限定調査**: `investigation/atok-page-key-routing-20261030-01/FINDINGS.md`。候補一覧表示中の無修飾PageUp／PageDownはaddonがLOOKUP 6／7へ変換し、1ページしかない場合はLOOKUPさえ送らず消費する。非表示ではKEYを送る。隔離実LEではKEYが表示中でもPageUpで末尾1文字、PageDownで先頭1文字を確定。純正helpとも整合。横取りは旧実装から存在し、`4fc4eb7`による新規回帰ではない。PageキーをATOKへ渡す修正は未着手で、候補ページ操作の扱いを含め利用者の方針確認待ち。
- **部分確定修正**: 利用者の承認を受け、候補一覧の有無にかかわらず無修飾↓をATOKへKEYとして渡す。↑・PageUp／PageDown・候補クリックは従来経路を維持し、Shift+↓もKEY配送を維持。親の合成fixtureは候補表示中／非表示の↓と表示中Shift+↓の配送を確認。親独立Docker Debug／ASan・UBSanは各 **197/197 PASS**（`/tmp/opencode/atok-down-fix-20261030-01/{parent-debug-02.log,parent-sanitize-02.log}`）。実GUIは未確認。利用者の指示で本変更をcommitする。push・導入は未実施。以下の「実装なし」は調査時点の履歴。
- 利用者より↓／Shift+↓が候補操作に取られLEへ届かない疑い。管理外 `investigation/atok-down-key-routing-20261030-01/FINDINGS.md` の限定調査では、候補一覧表示中の無修飾↓はaddonがLOOKUP 4へ変換するためKEYは届かない。Shift+↓は合成FEでKEY配送、隔離実LEでは1音確定。純正help上は↓が部分確定、Shift+↓が1音確定で別機能。実GUIの入力経路／スタイル／設定とShift+↓の結果は未確認。修正は行っていない。
- 利用者から実環境のShift+↓は1音確定し、↓／Shift+↓の割当は標準のままと補足あり。前項のShift+↓実GUI未確認は訂正。アプリ・入力経路は未報告。
- 追加実GUI確認で、候補一覧表示中は↓で部分確定しない一方、一覧なしでは部分確定し、Shift+↓は一覧の有無にかかわらず効くと報告。addonの表示中↓→LOOKUP変換と整合。修正は未着手。
- 利用者は続けて「たいしょう」Space1回・候補窓なしの同音語用例取得が通知方式で可能か調査依頼。disassembler `ses_e749c710bffexoBLdqUul4Acx2` が別途調査中。通知の存在だけを本文取得可能性の証拠としない。
- **調査結果**: `investigation/atok-taishou-hidden-homonym-20261030-01/FINDINGS.md`。工場fresh storeの「たいしょう」→Space1回では候補総数・ordinal・page_countが0。Endで電子辞典SHOWは発生するが同音語SHOW／本文通知は観測されず、既存GET_DETAILは空、ENSUREはE_STATE。Space2回で候補一覧を開くと同音語本文を取得できた。今回の条件では通知方式だけで同音語本文を取得できない。純正表示設定など別条件や非公開経路は未検証で、全経路の不存在と断定しない。ordinal捏造・安全検査撤去はしない。実装なし。

## 2026-10-30 新候補での自動辞典表示予約

- **利用者確認**: commit `7c4fef4`の修正について、2候補目で同音語用例ウィンドウが表示されない問題の解消報告を受領。実行アプリ・native Wayland／XWaylandの別・明示クローズの確認結果は未報告で、他の条件へ拡張しない。
- 利用者報告: 広辞苑ありで「きょうと」を入力し素早くSpaceを2回、候補一覧の「教徒」で待ち続けても初回は辞典が出ない。別候補へ進んで戻すと表示され、辞典マークは出る。HEAD `ee61948`で調査開始。
- 隔離実LEの同じ候補遷移では、新候補のsnapshotとHIDEが同じKEY応答に含まれる。従来FEはHIDE時にsnapshotを破棄し、その後の自動表示予約まで失っていた。修正では新候補の認証snapshotを保持して予約を継続し、同一候補の明示HIDEは従来どおり閉じたままにする。利用者環境での実原因・修正効果は実GUI未確認。空の辞典結果に対する無条件retryは追加していない。
- 新規FE 3件は、新候補とHIDEの同時到着、自動表示済みの同一候補HIDE、表示待ち中の同一候補HIDEを検査。親独立Docker Debug **196/196 PASS**、ASan/UBSan **196/196 PASS**、Qt関連 **11/11 PASS**。ログ `/tmp/opencode/atok-auto-hide-20261030-01/{red-02.log,parent-debug.log,parent-sanitize.log,parent-viewer.log}`。調査は管理外 `investigation/atok-detail-hide-reservation-20261030-02/FINDINGS.md`。
- 利用者の指示により本変更をcommitする。実機導入は未実施。native WaylandとXWaylandは別々に、利用者が同じ「きょうと」→Space2→教徒で待ち、初回表示および明示クローズ後の非再表示を確認する。操作・設定はエージェントが変更しない。

## 2026-10-30 窓操作通知の実装（親独立回帰・限定実LE検証済み、実GUI未確認）

- **最終結果**: 親独立DockerでDebug **193/193 PASS**、ASan/UBSan・リーク検出有効の直列実行も **193/193 PASS**。従来baseline扱いの4件も除外せず成功。Qt表示関連 **11/11 PASS**、adapter 5 fixtureはC32／ASan/UBSanとも成功、Python unitは250件成功・2 skip（外部full source／書込みを要するpropertyaux build fixtureのみ除外）。親ログ `/tmp/opencode/atok-window-actions-parent-20261030-01/{ctest-full-06.log,sanitize-full-06.log,viewer-06.log,python-unit-06.log}`。以下の停止・途中失敗は作業経緯であり、最新状態は本項を参照する。
- 手動受入は `docs/window-actions-desktop-test.md`。workerとアドオンの同時更新が必要。実GUI、再割当キーでの通知対照、多辞典の選択復元、変換／session／再起動を越えたlast-used保持は未確認。last-used独自永続化は追加していない。利用者の指示で本変更をコミットする。push・実機導入・実環境設定変更は行っていない。

- 利用者承認により下記調査から実装へ移行。固定End横取り／キー割当読戻しではなく、ATOKのSHOW/PAGE/HIDE通知を統合ビューアへ接続する。PAGEは解説を含む全タブのローカル順送り、HIDEはdetail scopeだけを非表示にする。解説取得の独立通知経路は維持する。
- snapshot schema 3に最大32件のsequence・family・kind・origin・選択辞典IDを追加。成功したKEYのDONE後だけ適用し、内部取得・古い世代・重複のUI副作用を抑制。worker／アドオン／CLIを同時に更新する。schema 1/2の受理は維持するが、旧workerへのEnd横取りfallbackは廃止。
- 親独立の新規FE14件は全成功。選択辞典からの初期表示・解説込みのタブ折返し・scope別非表示の実Qt試験も成功。初回全193件のDebug回帰では旧End横取り前提のfixtureが多数失敗し、通知送信へ移行中。途中ログも保存し、完了扱いにしない。
- クラウド実装担当が利用上限で中断したため、ローカル担当へ未commit差分を引継いだ。親strict fixtureと既存本文・世代・タイミングの検査は弱めない。実workerのfresh store隔離検証は別担当で進行中。
- 作業・証跡領域は `/tmp/opencode/atok-window-actions-parent-20261030-01/`。手動受入は `docs/window-actions-desktop-test.md`。再割当キーでの実LE対照、実GUIのnative Wayland／XWayland別受入は未実施。新変換・別session・再起動を越えたlast-used永続化は追加しない。commit・push・実機導入は未実施。
- **検証の中断**: 現workerの隔離実LE検証担当は `Unsupported package for hologram/Qwen3.8-Flash-Next-Uncensored-oQ4e-mtp` で起動に失敗した。AGENTSに従い親・coderで代行しない。現worker実LE検証の成功証跡はなく、従来trace workerによる通知調査とは区別する。実装担当はsynthetic回帰修正のみ継続する。
- **実装も停止**: 引継ぎ先local-coder0も `Unsupported package for clara0/qwen3.8:27b-uncensored-262k` で起動失敗／出力なしとなった。クラウドは利用上限、ローカルは起動不可のため、親が実装を代行せず未commit差分を保持して停止した。前項の「継続する」はこの時点で終了。新規14件のDebug／sanitizer成功は全回帰完了を意味しない。残件は既存fixture移行、連打時の重複取得・hidden spanのheartbeat保持、不正homonym制御通知の非fatal化、選択辞典preferenceの寿命・identity整合、sequence hi/lo読順の確定。再開には実装担当モデルの起動復旧が必要。
- **環境再起動後の再依頼**: 利用者が設定をcoder／disassemblerへ簡素化したとして再開を指示。旧sessionを継続せず新規coder `ses_e75534bd9ffeRaUlmMwzPX7Uyt`、disassembler `ses_e7552e3c8ffee8AW2zoLUox1WB` へ依頼した。disassemblerは再び同じhologramモデルのUnsupported packageで起動失敗し、実LE検証は中断。親では代行しない。coderは別途結果待ち。
- coderは起動・修正を実施できた。既存detail/save fixtureの通知化、不正881通知および識別可能な短い制御通知の非fatal化、sequence hi/loの読順明示、未使用End release member削除を受領し、全回帰確認を継続している。親の最新adapter 5 fixtureはC32／ASan/UBSanとも全成功（`test_*-{c32,sanitize}-03.log`）。これは最新のinit origin・owned選択情報・不正881通知のassertionを含む。停止記録は経緯として保持し、現在はsynthetic回帰のみ再開中。
- サーバー再起動で親Debug／sanitizer shellがcancelとなり、利用者指示で再実行した。`sanitize-full-05.log`は既知4件除外の **174/189 PASS、15 FAIL**。save fixture7件、audio dictionaries/span、即時表示の重複取得、hidden dictionaries/spanのheartbeat保持、cursor診断2件、stale navigationが残り、coder `ses_e7546093dffeHgyCbNzMjmALXV` に修復を再依頼。Qt関連は `viewer-04.log`で11/11 PASS。現worker実LE検証は新規disassembler `ses_e754a44cdffe9Xa5ZqLUZqny6V` へ再依頼し結果待ち。完成・全回帰成功とは扱わない。
- **実LE再試行は限定成功**: `investigation/atok-window-actions-implementation-probe-20261030-03/FINDINGS.md`。現WIP C32 worker `81f2c08e…`でSHOW/PAGE/HIDE、KEY origin 1／内部取得origin 2、単調sequence、STATEバッチ空を隔離fresh storeで確認。KEY SHOWの選択辞典IDは全run空で、非空IDは内部scanでのみ確認。多辞典選択・再割当キー・実GUIは未確認。親Debugは177/193成功・16失敗で修復中。過去baseline4件は今回成功したため、全193件成功を次の回帰目標とする。
- **coder修復完了**: `/tmp/opencode/atok-window-actions-fix-20261030-01/ctest-debug-full-02.log` と `ctest-sanitize-full-01.log` はそれぞれ193/193 PASS。保存fixtureのschema整合、通知KEY後の重複取得抑止、scope別hide判定、非同期KEY配送待ちを修正。timeout延長で回避せず、worker／adapterは実LE検証時から不変（親hash照合済み）。親の最新buildで全Debug／全sanitizer／Qtを独立再実行中。Pythonは `python-unit-06.log`で250件成功・2 skip（外部full sourceと書込みを要するpropertyaux build fixtureは除外）。停止・途中失敗の記録は経緯として残す。

## 2026-10-30 同音語用例・電子辞典の表示キー追従（調査のみ）

- HEAD `6573c06` で利用者よりATOK側のキー設定に窓表示が追従可能か調査依頼。現行FEは修飾なしEndを固定判定して明示取得／ローカルタブ切替を行うため追従しない。同梱X3 Linux manualで、表示・表示切替とクローズをスタイル／入力状態別に再割当可能と確認した。
- 有力案は公開GetKeyValueによる割当読取り→FEのキー照合。既存AUX経路を利用できる見込みだが、対象機能ID・状態スロット・修飾／タグ・サブテーブルの対応は動的対照が未実施で、実装契約は未確定。LE通知だけでの追従も巡回・解除が未確定。推定IDの集合や下位byteだけの照合を実装しない。
- 成果は管理外 `investigation/atok-detail-key-assignment-20261030-01/FINDINGS.md` と `investigation/atok-detail-key-identifiers-20261030-01/FINDINGS.md`。報告内の一部ID断定は親で確定表として採用せず、`docs/evidence/REPORT.md` 末尾に根拠と留保を追記した。次は隔離fresh storeの純正再割当の前後readback差分＋新旧キー発火対照が必要。実装・実GUI操作・設定変更・commit・pushは行っていない。以前停止したHenkan割当・終了クラッシュ調査は再開していない。
- **追加調査で通知方式を再評価**: 管理外 `investigation/atok-detail-window-actions-20261030-01/FINDINGS.md`。工場既定キーの隔離実LE試験でSHOW=`0x8c100001`、PAGE=`0x8c100005`、HIDE=`0x8c100002`を確認し、前段の「Shift+End無通知」を訂正。キー判定をATOKに任せる通知方式が有力で、割当読取り必須とはしない。再割当キーでの通知対照は未実施。PAGEは純正ではページ送りであり、統合タブ順送りとの対応はFE側方針として要設計。
- metadataに選択辞典indexがあるが、次の変換／別session／再起動でのlast-used保持は未検証。内部取得も同じ通知を生むため原因transaction・世代の照合が必須。q19の失敗経路で選択を復元しない可能性も静的指摘され、ユーザーの最後の辞典と内部走査末尾を混同しない。詳細・訂正はREPORT末尾。調査のみでproduction／testsは変更していない。

## 2026-10-30 入力文字種とFcitxキーマップの連動（Docker検証済み）

- 開始HEADは `efaf039`、branch `fix/spec-alignment`。利用者より同commitの変換キー抑止は「想定通り」と実機報告があった。続く依頼は「全角英数／半角英数ならFcitxから英字キーを送る」ことで、ATOKをOFFにする機能ではない。変換キー割当調査は停止を維持する。
- 漢字入力モードと入力文字種を別に保持し、英数文字種だけカナ配列を無効にする。ひらがな／全角・半角カタカナへ戻すと、実読取りした漢字入力モードに従う。設定をキーマップ変更目的で上書きしない。
- 親が追加した文字種18ケースは、初期5文字種×2入力モード、未知／欠落／token不一致／DONE失敗／切れた応答、hardware codeなしの英数、focus取消、native Save/Finish後のかな→全角英数→半角英数→かなの送信切替を検査する。SaveテストはmockによるFcitx送信値の確認。調査で既存native Finishの通常sessionへの再読込みを確認し、`docs/settings-coverage.md` §5.10には5文字種の既存context実LE反映成功証跡がある（§5.7の失敗はその修正前）。今回新たな実LE試験やworker変更は行っていない。
- 親独立Docker Debug全CTestは **175/179 PASS、4 FAIL**。失敗は従来と同じ `fcitx_ipc`／`fcitx_installed_dicut_menu`／`fcitx_installed_gui`／`fcitx_installed_scope`。同4件を除く全175件はASan/UBSan・リーク検出有効の直列実行で **175/175 PASS**。新規18件も両buildで成功。ログ `/tmp/opencode/atok-character-type-parent-20261030-01/{ctest-full-02.log,sanitize-final.log}`。途中のsanitizer並列実行では既存音声navigationのdeadline超過が1回あったが、同build単独5回と最終直列全回帰で成功した（timeoutは変更していない）。
- 文字種Getは漢字入力モードGetの直後に直列queueへ挿入し、既に待つ入力より先に完了させる。取消・reset・destroyの境界で文字種キャッシュを失効。未知・欠落は診断付きfail-closedで、未検証値のまま入力を配送しない。
- 実GUI受入は未実施。`docs/character-type-desktop-test.md` に同じ入力欄での英数切替・かな復帰、native Wayland／XWayland別の手順を記載。保存値連動のみで、キー操作によるlive文字種の常時追跡は対象外。利用者の追加指示により本変更をcommit対象とする。push・実機導入は行っていない。

## 2026-10-30 未確定文字列なしの変換キー抑止（実機未確認）

- HEAD `8f3f675` 起点で、Fcitx addon設定 `BlockIdleConversionKeys`（既定False）を追加。True時はATOKがactiveでも未確定文字列がないHenkan／Muhenkanをworkerへ送らず、Fcitxの既存global割当を先に尊重し、割当が処理しないfallbackだけを抑止する。未確定中は従来どおりATOKへ送る。到着時の状態でなく既存のordered queue decisionで再判定し、replay経路にも同じgateを置く。キー割当・モード・製品資産は変更しない。
- UI名は「未確定文字列がないとき、変換・無変換をATOKに渡さない」。tooltipはFcitx ON/OFF設定尊重、US配列＋外付け変換キー向け、未確定中はATOKへ配送する旨。
- addon実装とmock testsを追加した。pending中にEnterが先にclearした後のFcitx global Muhenkan OFFが保たれるよう、空状態のpending conversionは必ず通常global hotkey pipelineへreplayし、unhandled fallback時だけEngine内で抑止する。replay token handlerより前でfallback gateを適用。Docker `atok-x3-fcitx5:resolute`、network無効・readonly source/root・UID 1000で、新規11件と既存重点36件をDebugで47/47 PASS（coder scratch `/tmp/opencode/atok-conversion-option-coder-20261030-01/`）。親の独立全CTest／最終検証は別途。実機Wayland／XWayland GUI、実home設定、製品LEは未確認。native modifier shortcut成功報告（8f3f675導入後）とは別件として扱う。commit／導入なし。
- 最終親独立検証: Debug全CTest **157/161 PASS、4 FAIL**。失敗は従来と同じ `fcitx_ipc`／`fcitx_installed_dicut_menu`／`fcitx_installed_gui`／`fcitx_installed_scope` で変更していない。重点47件はDebug・ASan/UBSan/LSanとも **47/47 PASS**。ログは `/tmp/opencode/atok-conversion-option-parent-20261029-01/{ctest-green.log,sanitize-green.log}`。本設定の実機確認・導入は未実施。調査は利用者指示で停止したままで、ATOKのキー割当調査や変更は再開していない。

## 2026-10-29 native Wayland修飾キー転送修正（未commit・未導入）

- 現branchは `fix/spec-alignment`、HEAD `97cb5d3`（下記のCtrl・変換routing第1段はこのcommitに含まれる）。その後のKate native WaylandでCtrl+A/Vが素のa/vになる報告を受け、native `wayland` frontendに限り、LEがFORWARDしたキーをphysical code-onlyで配送する修正を追加した。修飾キー単体は通常のfrontend経路へ残し、LEのキー所有判定は維持する。
- nativeのCtrl+C特例も外してLEのFORWARD／消費判定に統一。非native経路の既存動作は保持。nativeでLEが消費したキーのstray releaseは抑止し、repeat・focus／epoch境界の台帳を管理する。codeがない場合は従来のsymbol／modifiers配送へ戻す。
- 親独立Docker検証: Debug全CTest **146/150 PASS、4 FAIL**。失敗は従来と同じ `fcitx_ipc`／`fcitx_installed_dicut_menu`／`fcitx_installed_gui`／`fcitx_installed_scope`。重点36件（native12＋conversion14＋Ctrl+C9＋keymap1）はDebug・ASan/UBSan/LSanとも **36/36 PASS**。ログは `/tmp/opencode/atok-native-forward-parent-20261029-01/{ctest-green-01.log,sanitize-green-01.log}`。
- 隔離実KWinで修正版の送信列を再生すると、Ctrl保持中の転送・Shift矢印・複合修飾・LE消費時の無配送を確認できた。実KWin＋実Fcitx＋addon＋mock LEの起動／Create・Focus・STATE接続も成立。ただし物理キーをIMへ注入する経路が隔離環境にないため、キー配送の一気通貫試験ではない（`investigation/atok-native-forward-fullstack-20261029-01/`）。
- **残る制約**: LE応答前に物理Ctrlを離すと、code-only転送時のseat修飾は既に解除され、素のaになる場合を隔離KWinで実測。保持中でも修飾が落ちる不具合への修正であって、全タイミングの修飾保持を保証する修正ではない。実機Kateで未確認、未commit・未導入。ホスト設定・実ホーム・実機GUIは変更していない。

## 2026-10-29 Ctrl+C・変換キーrouting（Docker検証済み・未commit）

- `fix/ctrl-ime-key-routing`（開始HEAD `ae5a0d9`）で標準Ctrl+Cの空／未確定振分けに加え、Henkan／Muhenkanを未確定中はLEへ、空状態はFcitx通常処理へ通す変更を実装。保留キーの順序、IME OFF後の後続入力、focus世代も扱う。
- 最終親Docker Debug全CTestは **133/137 PASS、4 FAIL**。失敗は変更前HEADでも同理由で再現した `fcitx_ipc`、`fcitx_installed_dicut_menu`、`fcitx_installed_gui`、`fcitx_installed_scope`（環境根因は未確定）。Ctrl+C 9件＋変換routing 13件＋keymap 1件はDebug・ASan/UBSan/LSanとも **23/23 PASS**。`pending-refocus` も含む。最終ログは `/tmp/opencode/atok-key-routing-parent-20261029-01/{ctest-final-03.log,sanitize-final-03.log}`。
- 変換キーはHenkan `{0x1c,0xff23}`、Muhenkan `{0x1d,0xff22}`。標準Ctrl+C以外の一般unused/custom Ctrl割当とcustom Ctrl+Cの意味保全は未実装。clipboard通知も未対応のため、LEへ届くことを注目文節のclipboardコピー成功とは扱わない。
- 実GUI未確認。native WaylandとXWaylandを分けた利用者手動確認は `docs/key-routing-desktop-test.md`。native worker起動のコード経路対応を、本mock fixtureの隔離mode-readback試験で実native startup確認済みとはしない。製品終了クラッシュ調査は再開していない。

## 2026-10-29 Ctrl+C routing 第1段（未commit）

- main起点の `fix/ctrl-ime-key-routing`（開始HEAD `ae5a0d9`）で、標準Ctrl+Cに限り、空状態はアプリへ、composition中はLEへ送る第1段を実装。先行IPC完了位置でのexact queue decisionとraw key照合を含む。詳細証跡は `docs/evidence/REPORT.md` 末尾。
- カスタムCtrl割当／一般Ctrl unused routing／変換・無変換／clipboard実体は未対応。native Waylandのmodifier race・実GUI入力は未確認。全体機能完成ではない。
- 2026-10-29のDocker mock CTestは本段の9 variantのみ9/9 PASS。別途、先行段の `test_fcitx_ipc` 実行結果はREPORTに範囲を分けて記録。commit・host導入・実GUI操作なし。
- 親独立全CTestはDebug 119/123 PASS、4 FAILは変更前HEADのbaselineでも同理由で4/4再現（回帰とは観測されず、環境根因は未確定）。CtrlCopy9はDebug・ASan/UBSanとも9/9 PASS。初回全suiteのtimeout等もREPORTに記録。conversion-keymap REDは次段待ち。

## 2026-10-29 3e8b55c導入後のKate→Konsole実機報告

- 利用者は `3e8b55c` 導入後、「落ちてない + 文字種問題なくなった」と報告。Kateを終了した後、Konsole（native Wayland）へ切り替えた際の文字種とアプリ切替時クラッシュについて、利用者の手動確認範囲では問題が解消したものとして記録する。
- 確認対象はこのKate終了→Konsole native Waylandへの切替と報告された文字種・クラッシュ有無に限る。全アプリ、全入力経路、全切替条件での保証や長時間安定性の確認とは扱わない。追加ログ・再現条件・環境差は未採取。
- 本記録は利用者の実機報告であり、エージェントによるGUI操作・独立実機再検証は行っていない。既存証跡は上書きせず追記のみ。既存 `D AGENTS.md` と `docs/.gui-trial.md.swp` は保持し、commitしていない。

## 2026-10-29 Kate終了後の全角英数（destroy時のモードreadback再取得・実機未確認）

- **利用者実機報告（native Wayland）**: Kateで入力→Kateを終了→Konsoleで入力すると**全角英数**で入力される。クラッシュではない。**ATOK設定画面を開いてOKで閉じると文字種がひらがなに戻り、そのまま直る**。修正版での実機確認はまだ行っていない。
- **機構（source＋隔離実測から）**: `Engine::destroyContext` が `kanaMode_` をFcitx側の保存既定（`ConnectorConfig::KanaMode`、既定false）へ戻す一方で `modeKnown_` を無効化していなかった。そのためアプリ終了でcontextを作り直した直後の新LE sessionは `activate` の `!modeKnown_` ガードに阻まれて `漢字入力モード` のreadbackを発行せず、FEが**未検証のasciiローマ字経路**でキーを流す。LE実モードは `カナ漢` のままなので、ATOKがasciiを全角パススルーして全角英数になる。設定GUI OKはSave callbackで `modeKnown_` を落として再readbackするため復旧する、という説明が報告と整合する。
- **実LE fresh store probe（管理外 `investigation/atok-input-mode-destroy-probe-20261029-01/FINDINGS.md`）**: SC破棄（全破棄／peerのみ破棄／focused・deactivate後破棄の順序差／worker再起動）のいずれでもグローバル `漢字入力モード` は **`カナ漢` 不変**で、破棄がモードを書き換える候補（製品側）は否定。`カナ漢` 期に作られたSCへascii `a` を流すと preedit **`ａ`(U+FF41)**→Enterで**全角英数COMMIT**、半角カナkeysym(0xff81)は **`ち`** で正常。**SCのascii入力挙動は創造時のグローバルモードに固定**され、後のSaveでは既存SCは変わらない。設定GUI OK相当（Save+noop+Finish）は破棄後の新SCでも成功しreadbackも一致するが、ascii→全角の挙動自体は変わらない。＝「OKで直る」はFE側のkeysym種切替であり、LEの文字処理ではない。
- **FE修正（未commit）**: `Engine::destroyContext` で `modeKnown_`／`modeQueryPending_`／`modeReplySeen_`／`queriedMode_`／`modeReplyBytes_` を無効化し、`kanaMode_` を保存既定へ戻す代入を関数前方へ移した。破棄済みsessionのpending queryはepoch/session検査で遅延replyが捨てられるため、新contextを永久にbusyにしない。新contextはCreate/Focus後に `漢字入力モード` を再readbackし、その完了までキーをdeferする。
- **mock試験（RED→GREEN）**: `tests/fcitx5/test_client.cpp` に `destroyedContextForcesModeReadbackTest`（通常／readback欠落の2 variant、CLI `--destroy-mode-readback`／`--destroy-mode-missing-readback`）と、回帰ガード `contextHandoffKeepsVerifiedModeTest`（`--handoff-mode`）を追加。REDは「destroy後の新sessionでAuxGetが届かず、キーがasciiで先に出る」。修正後、**当該3 caseはGREEN**（mock試験成功の報告）。readback欠落variantはキーを送らずfail-closedで捨てる。既存のfocus handoff（session維持のA→B）はreadbackを追加せず `kanaMode_` を保持することを確認し、readbackの過剰連投を避けている。
- **実機との一致は未確定**: 実機の `ConnectorConfig::KanaMode` 保存値と実LEの `漢字入力モード` 実値、destroy→activate時の `modeKnown_`／`kanaMode_` 遷移は未採取。Kate／Konsole native Waylandそのものは隔離で再現できず（コンテナ内成功を実GUI成功と扱わない）、本件はmock＋LE境界の非GUI切り分けに留まる。管理外の先行調査は `investigation/atok-input-mode-kate-konsole-20261029-01/FINDINGS.md`。
- **状態**: 独立DockerでASan／UBSan／LSan全CTest **137/137 PASS**。修正の実機確認は未実施。commitはしていない（作業ツリーに `src/fcitx5/engine.cpp` と `tests/fcitx5/test_client.cpp` の変更が残る）。既存証跡は上書きせず追記のみ。`D AGENTS.md` と `docs/.gui-trial.md.swp` は対象外として保持する。

## 2026-10-29 解説・辞典共有viewerの最新状態

- **2026-10-29 実LEの解説・電子辞典共存結果を受領**: 管理外 `investigation/atok-explain-dictionary-coexist-20261028-01/FINDINGS.md` によると、隔離fresh storeの実LEでHome後の解説0x87とEndの電子辞典0x8cは同一preedit上で独立cache/revisionとしてliveし、Endでは解説は消えない。ESC／focus-off／teardownではclearされる。おめ fixture の「お目」は対象spanのechoで本文なし。別positive fixture「津」では辞典本文266単位を確認。両方の本文が同時に揃う語、および統合viewerの実GUI表示は未確認。native Wayland／実デスクトップ成功や全語での挙動には一般化せず、詳細なunknownは同FINDINGS.md §6を維持する。
- detail/explainの共有viewer改修を統合中。scopedな独立タブ、hide、generation管理を含み、navigation/audio関連テストを追加した。共有viewer改修とInputContext destroy時のUI更新抑止は別変更として扱い、前者単独のCTest件数は未確認。以前 `detail_engine_audio_navigation` にintermittent timeoutがあったため、過去の不安定性も記録する。
- 別branch `origin/report/proofreading-corrections` の `4718d67` は、InputContext destroy後のUI flushによるUAF分析を記録。親側REDで再現したとの報告がある。クラッシュ修正はこの統合branchには含めず、実機での再発防止も未確認。
- native Waylandでのshared viewer動作は未確認。製品Linuxの機能名は設定／manualに合わせて「解説ウィンドウ」とする。実際のWM window titleは未確認。
- Konsole native Waylandの初回窓現象は、利用者報告では573faa4後の再起動でも再現しなかったため深追い不要。隔離KWinでの観測は実機原因の確定を意味しない。

## 校正・訂正候補（2026-10-28）

- **解説表示の隔離検証**: 0x87をadapter cacheに保持し、通常role専用の固定読取25→113で既存Qt補助viewerの独立paneへ渡す変更を検証中。Home固定の横取りやLEへの再操作はしない。独立Docker ASan/UBSan/LSan全CTest 135/135、C32 adapter試験成功。実LE fresh storeでHome後の7項目・flags・Shift+Home消去・設定オフを確認し、XvfbでFcitx＋実LE＋viewerを通す本文表示も確認した。XIM focus-outは変換を取り消し窓を閉じる；preeditを保持するfocus遷移とnative Wayland/KWinは未確認。管理外証跡 `investigation/atok-explain-integration-20261028-01/REPORT.md`、`FOLLOWUP-focus-gui.md`。Home以外へのキー再割当は静的に可能な設計だが動的に未確認。
- **解説調査結果**: 0x87本文は件数・型配列と各本文／同長の訂正spanフラグ列で構成され、Home後SetData＋Show、Shift+Homeでclearを実測。type4「解説表示 : 」はキー操作案内であり本文の見出しではない。純正設定の「解説表示」する／しないは実測で本文表示のオン／オフを制御するが、Homeそのもののキー再割当は未実測（別Disassembler task）。初回Homeで隔離ストアの校正履歴ファイルが変わる場合があり、受動操作・無副作用と断定しない。表示は固定Home横取りではなくLEの0x87通知を根拠にし、既存IPCの要求・応答契約とsession／世代／窓寿命を調和させる。管理外 `investigation/atok-proofread-home-explain-20261028-01/FINDINGS.md`。
- **最新依頼: 校正解説表示とHome割当の調査**: 利用者は `a9d7faa` の候補操作が実機で動作したと報告。単一訂正でCtrl+Up/DownはLE消費だが一覧なし。隔離実LEでは「おめにかかっていただく」→Space→Homeで0x87解説本文が到着し、Shift+Homeで非表示。「京田辺市」ではHome後も本文なし。利用者はHome後の本文を既存候補補助窓で表示する実装と、Homeがキー設定で変更可能かのDisassembler調査を依頼。type4「解説表示」は操作案内の可能性があるが、根拠確認前に断定しない。LE通知から候補・世代・sessionを安全に関連付け、本文と見出し・例や表示／消去の契機を確認してからRED→coder実装へ。任意AUXや固定キー横取りは禁止。
- 実ATOKのfresh storeで「つづきぐんたなべちょう」→Spaceは訂正チップ「京田辺市」、Shift+Enterで訂正後を確定、通常Enterは「綴喜郡田辺町」を確定。Tabは消費されるが候補一覧は開かない。Endの照会対象は訂正候補ではなく「綴喜郡」で、京田辺市の辞典本文は取得できていない。
- 「まとをえる」→Spaceは「当を得る」「的を射る」の2件を同時通知。Tabでは選べず、Ctrl+Up/Downで選択、Shift+EnterでATOKが正規確定する。校正候補をFcitxへ表示し、クリックも選択候補とのCOMMIT一致を検証する実装を検証中。schema2に変更するためworkerとaddonは同時更新が必要。
- 修正版の親Docker Debug／ASan・UBSan・LSan全CTestは各131/131成功。実LE・Xvfb／GTK2 XIM隔離GUIで、通常の「いつもお」→Tab一覧、京田辺市Shift+Enter、まとをえるCtrl+Down→Shift+Enterを確認。候補クリックと二重クリック拒否は直前fix3版で確認、fix5版では未再実行。native Wayland／実デスクトップは未確認。管理外証跡 `investigation/atok-correction-gui-20261028-01/RERUN-REPORT-FIX5.md`、`RERUN-REPORT-02.md`。
- 校正解説の長文本文取得（PROOFREAD-001）は未解決で、この候補表示実装とは別。未検証の辞典対象や解説を補完しない。最終安全レビュー後にcommit／pushする。

## ブランチ運用の継続承認（2026-10-26）

- 利用者が「このブランチはprivate、テスト環境とはgitでしか繋がらないので常にコミット・pushして」と指示。`feature/abbreviation-prediction` でエージェントが作成・検証した変更は、以後個別の再承認を待たずcommitして `origin` の同名branchへ通常pushする。未解決事項と検証範囲は明記する。force-pushや既存変更の破棄、ホスト導入・実機操作を許可する指示ではない。
- 既存 `D AGENTS.md` と `docs/.gui-trial.md.swp`、製品資産・ユーザーデータ・管理外調査実行物は対象外のまま保持する。採取collectorの更新だけで済む場合は、実機側にバイナリ再ビルドやストア初期化を求めない。

## 2026-10-25 更新後に設定・辞書が開かない件（調査中）

- **Tab一覧の実機報告**: `46b3b72` 案内後、利用者は「行けたわ。native Waylandについては特に問題もなさそう。XWaylandではフロート表示にしているためか推測候補出てこないね。まあこれは制約でいいだろう」と報告。native Waylandの当該操作は利用者確認済み、XWaylandフロート表示で推測候補が出ない事象は利用者了承の制約として記録。フロート表示が原因とは未確定であり、全XWayland環境へ一般化しない。
- **純正Tab一覧への切替（2026-10-27）**: 利用者指示で `f24d4d8` のチップ複数表示変更を取り消し、Tab／ISO_Left_Tabを通常KEYとしてATOKへ透過する。独立Docker Debug全CTest 127/127成功。隔離Xvfb／GTK2 XIM／classicui・実LEで「いつもお」→チップ→Tabで4件一覧→Tab／Shift+Tab／Spaceで移動→Enterで選択候補と一致する正規COMMITを確認。native Wayland／実デスクトップは未確認。workerとaddonはschema1で揃える。証跡は管理外 `atok-prediction-tab-gui-20261027-01/`。
- **複数候補対応の検証（2026-10-27）**: 合成複数候補の一覧とindex付き選択を実装。独立レビューでFEの1基ordinal→workerの0基index変換、範囲検査、正規COMMIT全文一致と二重選択拒否を確認。親Docker Debug全CTest 128/128、ASan／UBSan／LSan全CTest 128/128、C32 adapterおよびreadonly回帰が成功。実ホストの変数名衝突を独立C32試験で発見し修正後再試験済み。実LEの複数件通知は未観測、新schemaの実LE／GUI受入は未実施。workerとaddonの同時再ビルドが必要で、実デスクトップの成功は未主張。Shift+Enterの既存LE処理は変更しない。
- **複数候補の解析結果と実装状況**: `investigation/atok-multi-prediction-selection-20261027-01/FINDINGS.md` を受領。Shift+Enterは既存Fcitx経由でLEに渡り、LEが候補全文を正規COMMITすることを隔離試験で確認。Enter／Downは読みの確定であり、候補選択用に横取りしない。LE候補選択イベントはindex設定と即時確定の複合で、LE自体は範囲外indexを拒否しないためworkerで事前検査する。複数件の実通知は未観測で静的解析に基づく合成試験のみ。異なる打鍵での逐次pushは観測済みだが同時候補として蓄積しない。親の2候補REDをDocker C32で確認し、ping/pong後local-coder0に実装を委譲中。正規COMMIT全文一致、世代・revision・index等の検証を維持する。
- **最新依頼: 全省入力候補表示と純正キー操作の解析・実装（2026-10-27）**: 利用者がShift＋EnterのFcitx／ATOK責務を含む元の選択キー操作をDisassemblerで解析し、返却候補を1件制限せず全部表示する実装を承認。新Disassembler `ses_e8541e691ffeN041khTa78qzmK` へ、複数通知の実形状・indexと選択／確定・元キー処理・安全な固定index付きAPI契約を限定調査依頼。成果先 `atok-multi-prediction-selection-20261027-01/FINDINGS.md`。親は確定契約を受けてRED→coder→独立検証→commit／pushへ進む。未解析キーをFcitxで勝手に横取りせず、既存workerへ渡る純正操作なら新割当を足さない。候補集合／世代／revision／indexを照合し、選んだ全文と正規COMMITの一致・一度だけ選択を維持する。
- **実機で予測表示・全文確定の成功報告（6bbd7f6案内後）**: 利用者が「いつもお→いつもお世話になります。 Shift + Enterで全文確定までいけました」と確認。入力中の当該候補表示とShift＋Enterによる全文確定を実機手動確認済みとして記録する。Shift＋Enterの内部経路は未解析で、新たな独自キー割当を実装したとは扱わない。クリック・全入力経路・長時間保持等をこの報告だけで実機成功へ拡張しない。worker終了切替問題と校正解説取得は別件の残件。
- 最終文言修正も受領し、追加のproductionロジック変更なし。検証済みのlocal-release修正版、親RED／追加回帰4case、手順・記録を選択してcommit／通常pushする段階。既存AGENTS削除・swap・管理外資産／ログを除外する。更新対象は新deploy commitのFcitx addon（worker／protocolは今回不変）。利用者には既存導入手順で実行addonを切り替え、「いつもお」をSpaceなしで入力して表示を確認してもらう。ストア初期化・lock削除は求めない。
- **local-release欠落修正版の最終検証完了**: 親Debug全124／ASan・UBSan・LSan全124がPASS、追加2case込み予測14件をDebug／sanitizerで再検証PASS、Python249（2skip）／C32回帰PASS。新addon＋実LEの隔離GTK2 XIM／classicui GUIはitsumoo候補表示・3.5秒保持・正規一度確定・二重クリック拒否・Escape非表示が成功。レビューのF1追加欠落指摘は既存世代ガードの読み落としと確認され撤回、blockingなし。press毎の一度限り再評価予約という実態にコメントを整えてからcommit／pushする。実機主因の一致とnative Wayland復旧は未確認、ストア初期化不要。worker／LE／protocolは変更せず、更新対象はFcitx addon。
- 校正解説の次段は取得不可で区切った。純正クリックイベントの静的形状と0x87本文形式は確認したが、fresh CLIではクリック相当イベントが本文ではなく訂正文COMMITを発生し、入力消去・履歴更新を伴う。受動取得として実装しない。内部の解説有効条件／純正full-stack実操作の対応が未確認。管理外 `atok-proofreading-native-explain-action-20261027-01/FINDINGS.md`。PROOFREAD-001にblocker追記、広範解析は再承認・範囲限定なしに続けない。予測local-release修正はcoderで並行継続中。
- **通常版のlocal release待ちによる欠落をRED実証**: Disassembler最終確認で、最終press KEYのDone時にlocal release/passthroughがqueueに残るとbusy判定でqueryを見送り、local drain後の再開点がない経路を特定。親が同一callbackでpress＋releaseを送る `prediction_engine_release_pending` を追加、Docker build成功後0.66秒で候補なしassert失敗を確認。古い世代の再queryを要求しない正当なRED。失焦取消時queryなしの `release_cancel` も追加し、ping→pong後local-coder0へ最小実装を委譲した（最新世代だけ、不要なtimer/pollingなし、既存安全条件維持）。実機主因との一致はまだ未確認。
- Disassemblerは空いたため、校正解説の次の限定task `ses_e86578e02ffeiI0s2VlVL7R6sd` で純正「解説表示」操作→固定イベント→0x87本文応答だけを調べる。見出しのみcacheでは完成しない。新成果先 `atok-proofreading-native-explain-action-20261027-01/FINDINGS.md`。production実装は依頼せず、推測イベント投入を禁止。
- **取得漏れの原因説明を訂正・通常HEADの不具合は再検証中**: Disassembler再確認で通常heartbeatはbusy時STATEをenqueueせず、GUI陰性のSTATE占有は約125msの観測fork変更由来と判明。親の初回REDは前提不成立のため自身のtest／CMake追加だけを撤回（管理外ログ保持）。次KEY overlapも、最終KEY完了時に最新世代queryが出れば正常であり、古い世代への再queryを要求する修正は不可。新Disassembler task `ses_e86670a92ffeDBlUVft6fYx8GS` に通常HEADで最新有効snapshotの候補が永続的に取得されない経路の有無を批判的に限定確認させる。原因未証明のtimer／retry実装は行わない。
- **校正解説取得の限定結果**: type4通知は今回も「解説表示 : 」と空欄のみで長文はwire未到達。全文窓は0x87 ExplainView系、純正consumer操作が必要らしいが実wire未観測。8f100002は入力状態変更通知で本文handleではない。type0訂正と省入力はs1ラベルで区別できる。管理外 `atok-proofreading-explanation-route-20261027-01/FINDINGS.md`。ラベルだけを解説本文として表示する実装はしない。取得経路は未完、残件を維持。
- Disassembler表示経路結果を受領: 既存artifact＋隔離GTK2 XIM／classicuiでitsumoo→候補1件→IsViewable→3.5秒保持→クリックの正規COMMIT・二重クリック拒否まで成功。計装workerの別runではLE通知あり／最終KEY後query23なしの陰性があり、busy gateの取得機会損失を候補原因として報告。親の最初のunit RED（KEYを2.3秒遅延してheartbeat queueを想定）は23がSTATEより先に出て想定を満たさず、原因実証のREDとはまだ扱えない。Disassemblerへ実際のqueued要求と決定的再現手順の限定再確認を依頼し、修正の前に再現条件を固める。親は既存GUI trace再演も開始。Disassemblerは空いたため、別fresh taskで校正解説取得経路調査も開始済み（同じ担当へRED条件の短い確認を追加依頼）。production未変更。
- **local停止・詳細引継ぎ完了**: `atok-prediction-genuine-gui-20261026-01/HANDOFF.md` を受領しDisassemblerへ追送。localはコード読取り・証跡復元・既存ハーネス再利用設計・readonly InputPanel observer source準備までで、**GUI docker runは未実施**。所有process／container残存なし。よってGUI陽性／陰性はまだ確認されておらず、Disassemblerが実GTK2 XIMでitsumoo入力→23／112→候補窓Mapの段階実測を続ける。artifactのstrings確認は機能入りの参考であり、最新sourceと厳密revision一致の証明ではない点も伝えた。
- **最新の実装・次調査承認（2026-10-27）**: 利用者が「表示経路の不具合が分かったら修正実装してコミット」「Disassemblerが空いたら校正支援の解説文表示取得経路を調べる」と指示。表示経路の原因判明後、親RED→coder実装→親独立検証→commit／通常pushへ進む。Disassembler現taskには原因・最小RED案を優先して返すよう通知済み。完了後に新taskで校正解説取得経路を調査させる（同時Disassemblerは1つ）。既存候補補助ウィンドウの再利用を基本案とするが、取得／更新／非表示契機・入力状態不変を調査し、既存ロジックを無検証で流用しない。解説表示の実装は取得調査と分ける。
- Disassembler新task `ses_e86dfc0ebffexrtGZDlax5kQet` を開始し、確定済みCLI陽性条件・GUI未検証の境界・localの担当範囲を先に要約して渡した。localの停止／詳細HANDOFF受領までは既存証跡の照合と経由パス調査のみを独立開始し、local実行物を再実行しない。localからの詳細要約は到着後追送する。新成果先 `atok-prediction-gui-path-disassembler-20261027-01/FINDINGS.md`。解説表示残件はscope外。
- 利用者が校正支援の解説文表示を残件化し、local-coder0で進行中のパス調査を要約してDisassemblerへ引き継ぐよう明示指示。localへ調査停止・取得済み証跡／unknown／再開手順の短い要約を管理外 `atok-prediction-genuine-gui-20261026-01/HANDOFF.md` に保存して返すよう依頼した。要約受領後に新Disassemblerへ限定引継ぎする。解説表示は `docs/backlog.md` のPROOFREAD-001で管理し、候補表示経路の調査と混同しない。
- **校正支援の限定調査完了（2026-10-27、実装変更なし）**: 既存GUI-role設定経路で `[入力・変換] 校正支援=する(強)` を保存し再起動後も保持。Space1回で「おめにかかっていただく」→「お会いいただく」、「せんせいにはいどくいただく」→「先生にお読みいただく」のtype0訂正通知とquery23 visible1を実LEで確認。行内の校正注釈もSNAPSHOTに届く。解説系type4通知と8f100002も発行されるが未対応。現cacheはラベルを見ず省入力と訂正を区別しないため、両者の同一視を仕様として確定しない。既定「する」でも同結果、「しない」で消失。実GUI表示・長文解説取得・専用選択処理の検証は未完。管理外 `atok-proofreading-response-20261027-01/FINDINGS.md`。依頼は調査のみであり表示実装は追加しない。
- **学習不要の予測陽性例を取得（2026-10-27）**: 利用者のVer20例をDisassemblerがfresh実LEで検証。既定設定のままSpaceなし `itsumoo` → preedit「いつもお」でtype0 SetData／Show、query23 visible1／text「いつもお世話になります。」を4run再現し、現worker artifactの選択→正規COMMIT一致も確認。Ver20の「いつもお世話になっております」と文言は異なる。管理外 `atok-itsumoo-prediction-20261027-01/FINDINGS.md`。進行中のlocal GUI隔離試験には複雑な学習手順でなくこのfixtureを使うよう連絡済み。CLI陽性であり実GUI表示成功はまだ未主張。新AGENTSで既存実装の経由パス調査もDisassembler担当になったためlocalにも境界を通知した。
- 駅名ON＋「なごや」の限定調査完了: 管理外 `atok-station-prediction-trigger-20261026-01/FINDINGS.md`。native saveで駅名省入力データONと再起動後Get維持を確認したfresh storeでは、各prefixの生LE SetData／Showが0件、query23もvisible0。別の既知学習対照は7unit後にtype0通知→query23 visible1→選択の正規COMMIT一致が成功。この条件での「なごや」は生成前に止まっており、FE表示障害の陽性試験には使えない。ただし純正実機で必ず出ない、または利用者環境のFEに問題がないとは断定しない。省入力データ.dar ONと通常変換辞書.dic（本試験OFF）は別。合成キー・fresh履歴・CLI試験であり実GUI受入ではない。追加triggerや未対応type1対応を推測で足さない。
- **最新訂正: 入力中の省入力候補は出ない**と利用者が追加報告。直前の「保持・再表示に問題なし」を変換前候補表示の成功に拡張しない。設定画面表示／保存データの保持・再表示と、入力途中の自動候補は別件。変換前候補表示は未解決として調査を再開する。既存electronic detail collectorにprediction専用診断はなく、GUI復旧ログだけでLE候補未生成／adapter拒否／FE抑止／UI非表示を区別できない。まず使用アプリと推測変換設定・候補が出ると分かっている入力かを確認する。辞書・学習履歴の削除や実機設定の勝手な変更は行わない。
- **実機復旧の利用者確認あり（b3d09f8案内後）**: 「設定画面出ました。省入力候補の保持、再表示も問題ないです」と報告。設定画面表示と省入力候補の保持・再表示を手動確認済みとして扱う。稼働binaryのhashやWayland／XWayland経路は新たに採取していない。辞書ツール単独表示、候補クリック確定など未報告の操作まで成功と拡張しない。`fcitx5-remote -e`／再ログインでworkerが切り替わらない問題は別件として未解決。
- **3field読取互換版をcommit／pushする段階**: 実装・静的整合・親独立試験・最終文言レビューが完了。新deploy commitのworkerを再ビルド・導入し、実行プロセスの切替を確認してから設定を1回開いてもらう。旧10947b9は診断版であり修正を含まない。ストア初期化不要。開かない場合は新collectorの固定detailで別拒否を確認する。実GUIの表示成功と終了問題の解決は未主張。
- Disassembler最終確認: NULL label slot（空文字列ではない）でcodec7 Saveの連結が打切られ、name非空のsystem枠に3fieldを書ける。Getの末尾commaは純正Ar formatterと同じで、consumer token化とbasenameだけのregistry照合にも整合。実機値の生成元とflag/type/nameの合法性は未確定。成果 `atok-abbrev-three-field-compat-20261026-01/FINDINGS.md`。親は旧worker RED／新worker GUI GREENと独立試験成功を確認済みで、最後の文言修正後にcommit／pushする。実機では新deploy commitのworkerへ切替後、設定画面を1回開いて表示結果を確認する。ストア初期化不要。終了／再ログイン時のworker切替問題は別件のまま。
- 3field互換の実装が到着し親独立検証: C32 runner22本、parser／abbrev worker／readonly scopeのASan・UBSan・LSan、parser C64、新通常worker buildと実LE fresh-store bulk31／保存／OFF／削除／3世代restart／profile不変がPASS。純正GTK2対照試験は旧worker `genuine-red-10947b9-01` がfields=3で表示待ちtimeout、新worker `genuine-green-compat-01` は **IsViewable／real_gui=true／get_only_store_unchanged=true**。同じprivate factory5枠の3field fixtureで比較した。実デスクトップの値が有効か・表示するかは未確認。Disassemblerの限定確認とaddon build結果を待ち、確定後commit／pushして新deploy commitを明示する。
- 最新report **`e3c0b94`／`20261026T083203Z-427626e4`**（checkout10947b9、443行）で `aux_failure reason=abbrev_value detail=fieldcount fields=3` を取得。3項目の中身は未知でありflag/type/basenameが合法とはまだ断定しない。有効な `ON|OFF,1,nonempty_basename` の表示名省略だけを読取互換として追加するREDを親が作成、parser／worker双方C32 compile成功後134でRED確認。local-coder0へping→pong後 .c/.hと最小関連文書のみ委譲中。Getだけ末尾comma付きへ正規化し、保存元bytes・user枠・無関係設定・4field既存動作・安全検査は維持する。DisassemblerへNULL-label生成条件とGet互換の限定確認も依頼中。実GUI成功／worker終了問題の解決は未確認。
- 詳細診断版はlocal／cloudの分担実装が到着し、親独立GREEN。Python **249件・2skip・22.955秒**、C32 readonly runner22本、parser／abbrev／readonly scopeのC32 ASan・UBSan・LSan、parser C64、Fcitx addon build＋parser CTestが成功。新通常worker＋fresh-store実LEのbulk31／保存／OFF／削除／3世代restart／Getと無関係設定不変もPASS。新sourceのworker再ビルド・導入・実行プロセス切替が必要で、7907172の粗分類だけではdetailは出ない。根因修正は未完了。次回は新しいdeploy commitを明示し、利用者が設定を1回開いた後に既存collectorでdetailを採取する。ストア初期化不要、OS再起動は自動的な必須手順として追加しない。
- 合法保存grammarの追加解析完了 (`atok-abbrev-value-grammar-20261026-01/FINDINGS.md`): factory／codec7 Save／Ar Getで現行4field parserの仕様と矛盾するproducer実例なし。37fixtureのC32 probeも仕様通りで、3field等を推測で許可しない。実機abbrev_valueの具体拒否枝は未知。親は固定detail（fieldcount／flag／type／basename_empty／control／materialize／internal）のREDを追加し、parser enum未実装でcompile RED、worker出力にdetailなしでruntime134、collectorでPython1failを確認。localはping→pong後parser .h/.cのみ、cloudはworker／collector／手順のみ並列委譲。返答・grammarは変えない診断追加であり、根因修正完了とは扱わない。
- **最新実機の固定分類を取得**: report HEAD `35cbd01`／`20261026T073603Z-1e5c03df`（69行）に `aux_failure event=failed reason=abbrev_value` 1件。省入力取得は相関と安全profile読取り後、保存値grammar／返却値生成で失敗している。gui_open1件・lock_active1件もある。新Disassembler `ses_e88db1425ffe7S5nbahfcy4gsS` に純正producerの合法保存grammar（3/4field、空枠、flag/type、label内comma等）と現parserの整合を限定確認させる。根拠なしのgrammar緩和・空成功fallbackはしない。追加採取やOS再起動は現時点で不要。
- 利用者は `fcitx5-remote -e` と再ログインではworkerが再起動せず、OS再起動が必要と報告。独立した終了／再起動症状として残し、今回の省入力値エラーと因果を混同しない。終了前後のPIDなどは未採取で、実際の残存／別インスタンス／更新失敗のどれかは未確定。
- 最優先: 利用者がdeploy対象 `b9f2384` でよいか質問。親は**今回のworker診断版は `7907172` 以降**であり、b9f2384は旧collectorのlock分類のみと明示して訂正した。b9を導入していた場合はaux_failure不在を説明できるが、実際の導入commitは質問だけでは確定しない。対象revisionの明示不足を謝罪し、先のhash確認は保留。まず新診断版sourceをビルド・導入する。ストア初期化不要。
- 利用者は再ビルド・再導入済みと説明。途中、日本語入力が未確定英字のみ・設定／辞書メニュー消失となったが、利用者によるOS再起動で日本語入力が復帰。原因をsource回帰と断定しない。再起動後report `bab2519`／`20261026T072925Z-cedcaff0`（63行）ではsettings query成功、gui_open1件、lock_active1件、aux_failure0件。更新版workerの実稼働はまだfile一致で確認していないため、次は `build/worker/atok-worker` と既知の導入先workerのhash一致を利用者へ確認する。GUIを繰り返し起動したりlockを削除したりしない。
- 最新reportをfetch: remote HEAD `f7508bc`、`20261026T071847Z-6faed1d5`（採取checkout `4324e4e`、136行、journal終了0）。report側sourceにはaux_failure診断とcollector分類が含まれるが、ログにaux_failureは0件、settings gui_openは1件。source更新を実行中worker更新の証明にはせず、診断0件を成功とも扱わない。次は利用者にworker再ビルド・導入・Fcitx再起動の実施状況と、今回の画面表示有無を確認する。reportはmergeせず、remoteの履歴更新のみ受け入れた。
- 固定reason診断はcloud引継ぎ後に完成、親独立検証済み: Python **248件・2skip・22.332秒**、readonly runner **C32 22本**、abbrev／readonly scopeのC32 ASan・UBSan・LSan、通常worker buildが成功。新worker＋実LE fresh-storeのbulk31／保存／OFF／削除／3worker世代／Getのprofile不変／無関係設定保持もPASS。診断版worker SHA256 `459aa1e9c621464374712d5832f8676964edb041018b42295b77f65a1f5acdd3`。実機code5の具体分岐は未確定のままで、修正完了ではない。次は利用者側で新workerを再ビルド・導入してFcitxを再起動後、設定を1回開いて既存collectorで採取する。LEstore再作成不要。診断はATOK_IPC_DIAG不要で固定reasonのみ、旧workerのままでは出ない。
- local-coder0はcontext上限（278875 > 262144）で停止、部分変更は保持した。新cloud-coders session `ses_e88fa8f18fferhKonj9J37xBSV` へ同じREDと残差分を引継ぎ、未完の宣言順・診断分類等を仕上げさせる。親Python全体は既存部分collectorで **248件・2skip・21.604秒GREEN**。C32／通常worker／native受入は仕上げ後の独立検証待ち。根因修正が完了したとは主張しない。
- 利用者が修正着手を承認。親は原因判別のREDを追加: worker enginefailureの固定reasonのみを常時1行で出し、collectorはallowlistの分類以外を保存しない。C32の相関不良／取得失敗／不正保存値／unsafe profileとreadonly cleanup拒否、Python投影でRED確認。local-coder0はping→pong後、この診断追加のRED→GREENのみ委譲中。根因修正や空応答fallbackはまだ行わない。実機code5の具体分岐は現情報では未確定であり、診断追加を修正完了と扱わない。
- 静的追加解析完了 (`atok-propertyaux-config-error-20261026-01/FOLLOWUP-error-gate.md`): 純正はconfig03 token1〜16のpendingを一括設定し、各応答で対応bitを消し、全完了時のみGetWinInfoを送る。token2応答欠落はmain showへ進まない構造と実機ログが整合する。動的な失敗注入検証は未実施で、worker E_ENGINEの具体分岐は引き続き未知。空値の成功frame合成を根因修正として採用しない（設定消失の危険）。次の焦点はworker側の拒否理由の特定。以前のwininfo token0x1d「特定エラーでshow skip」は誤りで、既表示時の再表示variantと訂正された。
- 最新解析: token2/count31は省入力データ（ユーザーデータ＋システムデータ１〜３０）と特定。E_ENGINEの具体分岐は未特定で、既存C32読戻し等の隔離回帰は成功。id27もcount31だが別ページか不明なので「同一取得が後で成功」と解釈しない。shimのpipe経路でworker error時に製品へ返答しないことと、純正側のpending／main showとの因果を新Disassembler `ses_e89d45632ffesMQYvlMPeyX9Xt` へ限定依頼中。追加実機操作は不要。
- **親の説明を訂正**: 下記の「api_diagは無条件出力」は誤り。親が `shim.c:23` のfprintfマクロを見落とした。基本API診断も `ATOK_IPC_DIAG=1` によって制御される。診断変数未設定ならjournal 0件は不自然ではない。ただし稼働build/hashの同一性やstderr配送自体を証明したことにはならない。
- 端末診断の実測到着: Python経由の `ATOK_IPC_DIAG=1`／`--read-only` 起動も画面なし。create_context status=0、negotiate ff200000 reply／done=0、初期一覧取得も成功。config03 `0x04200003` のid12（token2、31件要求、ni5/ns32）だけerror／done code5=E_ENGINEでreplyなし。後続token3〜17、style05/06（id28/29）は成功している。提示範囲にはGetWinInfo ff200006なしだが全文欠落か未送信かは未確定。新Disassembler `ses_e89f6e916ffegE9J8nUQRedcAV` へ当該グループとworker読戻し処理・main showへの影響だけを限定委譲。元起動と保存権限・端末環境が異なる補助再現であることを維持し、追加実機操作は一旦不要とした。
- Disassembler follow-up完了: 管理外 `atok-propertyaux-invisible-analysis-20261026-01/FOLLOWUP-probe-race.md`。probe接続競合は通常70試行で成立、collision試行でも拒否再現なし（別ERRあり）。今回の原因と確定せず別候補へ分離する。CREATE失敗断定も撤回。報告の「ATOK_IPC_DIAG未設定なので診断0件」は採用しない: `shim.c` の `api_diag()` は無条件stderr出力であり、変数が制御する追加traceとは別。次は利用者操作でlauncherのみ通常TERM→終了確認→一回限り診断変数を付けた端末起動を提案。read-onlyなら保存権限と端末環境が元起動と異なることを明示し、結果を同条件の再現とは扱わない。
- 追加実機確認: `journalctl --user -b --since today -o cat` のPAUX_BRIDGE件数は0。PropertyAux PID31954のmapsには `/usr/lib/x86_64-linux-gnu/atokx3/gtk2/libiiimcf.so.3` があり、`(deleted)` なし。想定の配置先だが、pathだけでは稼働bridgeのbuild/hashを証明しない。Disassemblerへ共有済みで限定follow-upを待つ。同じjournal再採取は求めず、実機プロセスは引き続き保持する。端末からの一時診断起動は検討中で、まだ終了・再起動の操作は依頼していない。
- 全日採取の最新reportは `origin/report/abbreviation-prediction` HEAD `41526e2`、`20261025T164620Z-160e793b`（496行）。gui_launchはlock_active7件のみでbridge_apiは0件。期間拡大だけでは初回APIを取得できなかった。生journalにPAUX_BRIDGEが存在するか、実ロードbridgeの世代が何かは未知。これ以上同じcollector採取を繰り返す前に、利用者側でprefixの件数だけを確認する。source修正はまだ行わない。
- 最優先の実機追加証拠: workerPID31771の親はfcitx5PID31336で、`--native-store`／`--native-gui`／`--native-dicut` が全て付いている。user手動ssではPropertyAuxPID31954 fd10（inode378554）とfcitx5fd35（inode378555）がaux.sock上でESTAB、両側RecvQ／SendQ=0。listenerもfcitx5fd29で存在。このため前解析の「CREATE失敗で切断済みに固定」という推定は採用せず、現在の接続生存と整合する初期通信／dispatch／show抑制を見直す。Disassemblerへ訂正評価を依頼済み。最初のGUI起動時APIが直近10分採取から漏れた可能性があるので、次は既存collectorの `--since today --commit` で期間を広げる。新binary導入／実機変更は不要。
- 最新: 利用者がmain id0x1c0001eの `Map State: IsUnMapped` を確認。Disassembler完了（管理外 `atok-propertyaux-invisible-analysis-20261026-01/FINDINGS.md`）。純正GUIはGetWinInfo成功処理でmainをshowし、窓生成だけでは未表示。隔離EOF endpointでcreate_context失敗→未mapのまま36秒以上生存・lock保持・後続両tool拒否を再現。実機の初期通信失敗は未観測なので、この再現との一致だけでCREATE失敗に確定しない。次はworker argvの `--native-store`／`--native-gui`／`--native-dicut` と親子関係を利用者に確認する。
- 解析記録訂正: 前回Disassemblerの「stand-inでもtop-levelをmapした」はX treeの存在をmapと混同した誤り。今回per-window MapStateで未mapと確認し訂正。negotiate無応答試験では約10秒後終了したが、他のすべての未map原因を排除したわけではない。純正GetWinInfoの特定エラーでshowをskipする経路も残る。機能コードの修正・実機kill・ストア変更はしていない。
- 最新の実機手動確認: `lslocks` でPID31950 python3がlockを実保持。launcher argvは `atokx3-tool.py --socket …/aux.sock --owner-pid 31336`、親PID26331、子PID31954 PropertyAux。`ps` はfcitx5 31336=Sl／ep_poll、launcher=S／hrtimer_nanosleep、PropertyAux=Sl／poll_schedule_timeout.constprop.0。X treeには「ATOK プロパティ」200x200+0+0（id0x1c0001e）とPropertyAux200x200、10x10のwindow objectがある。MapStateは未採取で、viewable／初期化完了とは断定しない。これでロック残骸ではなく、実プロセスが保持して後続起動を拒否する構図を確認した。最初のGUIが見えない根因は未確定。
- Disassembler新session `ses_e8c437d34ffeDeBWR9F16KFUPc` に、既定200x200の窓作成からmain map/showまでの初期化・AUX通信の限定追跡を依頼。前回のプリspawn拒否／X認証優先説は実機window object確認に応じて見直す。新成果先は管理外 `investigation/atok-propertyaux-invisible-analysis-20261026-01/`。実機のプロセスはそのまま残し、kill／lock削除／ストア変更は求めていない。
- 2026-10-26追加採取: report branchをfetchしHEAD `128bff2` を確認。最新 `20261025T153609Z-58ea9113`（210行）に `gui_launch event=refused reason=lock_active tool=unknown` が3件。launcherがflock取得に失敗し別GUI稼働中と報告する分岐へ進んだことを確認。権限／open／hardlink拒否の分類ではない。実際のholderと最初のGUIが見えない理由は不明で、次は保持プロセスを利用者側で確認する。ロックファイルを削除して排他を回避しない。採取窓は旧reportと重複し得るため件数を足し合わせない。
- 2026-10-26最新: report branchをfetchし、新HEAD `10b87b2` を確認（利用者側で履歴更新され、旧report commitとhashが変わった。こちらでforce-pushはしていない）。新collector `1e53c2f` を含む履歴で採取された最新 `20261025T152340Z-6b99e723` は146行、`gui_launch event=refused reason=lock tool=unknown` が2件。これでロックに関するlauncher拒否を実機で確認したが、現在の分類では競合／open失敗／不正owner・mode／hardlinkを区別できない。ロックファイル削除や権限変更はしない。
- 親が同collectorのlock分類を細分化するREDを書き、Dockerで失敗確認。復旧済みlocal-coder0へこの単純なRED→GREENのみ委譲（前回中止した探索診断は再開しない）。launcher／ロック挙動・安全検査自体は変更しない。既存journalの再採取だけで分類できるようにし、生成変更は継続承認に従いcommit／pushする。
- 細分化は到着し、親独立DockerのPython全体 **247件・2skip・20.655秒PASS**。既存launcher lock単体もPASS。採取collector／テスト／手順と記録だけをcommit・pushし、実機で同じ既存コマンドを再実行してもらう。稼働binaryの更新やストア初期化は不要。古いcanonical `reason=lock` 自体にsubreason情報はないので、元journalからの再採取が必要。

- 利用者は当初、追加直後は省入力辞書が見えるが親プロパティを閉じて開き直すと空、推測候補も出ないと報告。その時点では試験環境のcommit不一致に気付き、修正版での再現とは判断せず保留した。追加・削除は実環境ではクラッシュしないとの訂正あり。以前のSIGSEGVは隔離環境上の観測に限定する。
- 更新後に利用者自身がLEstoreを初期化・再作成しFcitx5も再起動したところ、通常入力・変換は使えるが設定／辞書が無反応との新報告。エージェントは実ホームのstore・入力設定・実GUIに触れず、追加初期化を求めない。
- 利用者レポートはfetchのみ実施。`origin/report/abbreviation-prediction` の `0937557`（親 `f0cda5b`）に `docs/evidence/electronic-detail-runs/20261025T124217Z-47557f04/{REPORT.md,diagnostics.log}` がある。mergeなし。516行中 `settings gui_open reason=ok` が5回、`gui_blocked reason=input_busy` が1回。設定readback queryも成功し、起動gateだけで全症状を説明できない。既存collectorはlauncher一般stderrとGUI子の終了状態を採取しないため、それらは未知。
- 利用者が「こちら側で調べて。local-coder0はping疎通後に使う」と依頼。新sessionでping→pongを確認し、localへ起動指示後のinstalled launcher／private home／endpoint／環境／package差の限定診断を委譲。まだproduction実装は依頼していない。必要なら親RED後に診断採取または修正を委譲する。追加情報が必要な場合は、利用者がコピペできない試験環境で使えるcommit／push方式を維持する。
- 最新の担当変更: 利用者が「単なるRED→GREEN実装ではなくDisassembler向き」と判断し、coder0を停止。cancel通知を確認した。新Disassembler session `ses_e8c9f19a1ffegHlwRnPRQo2jIJ` に起動指示後〜純正GUI初期化／bridge／初期AUX通信の調査を引継ぎ。実装は依頼せず、静的根拠・隔離再現・実機ログの境界を分け、追加採取が必要かを報告させる。成果先は管理外 `investigation/atok-gui-launch-disassembler-20261025-01/FINDINGS.md`。
- Disassembler完了: `gui_open` はstartProcess前でlauncher／child終了を観測しない。設定と辞書のlauncher／endpoint／privatehome／依存検査は共通で、通常入力とは別経路。Dockerでpreflight拒否はstderr＋終了1＋窓なし、正常preflightとbridge初期APIの実行も確認。実機のlauncher拒否／X接続／初期通信のどれかは未知で追加採取が必要。辞書の起動gateに構造化traceが無いことも確認したが、現段階では稼働addonへ推測修正を加えない。
- 親RED `tests/unit/test_gui_launch_report.py` を追加し、既存journal内のlauncher拒否／GTK display error／固定bridge初期APIを、pathや生errorを一切含まない `component=gui_launch` の固定分類へ変換するテストをDockerでRED確認。単純なcollector実装のみcloudへ委譲（coder0の診断は停止済み）。既存 `--since ... --commit`／生成2filesのみ／pushなしの手順を維持する。新binary導入なしに既存stderrを採取する拡張で、stderrがjournalに来ていなければ未取得のままと扱う。根因修正・ホスト操作は未実施。
- collector拡張は実装・親検証済み、未commit。署名のlookalike拒否と実際のroot拒否文も親追加RED→GREEN。DockerのPython全体 **246件・2skip・20.929秒PASS**、Disassembler実ログから認証ファイル拒否とcontext失敗の分類も確認（管理外 `atok-gui-launch-report-parent-20261025-01/`）。採取手順は `docs/electronic-detail-report.md`。次は利用者承認後に採取変更をcommitして試験checkoutへ渡し、実機で設定／辞書を試して既存 `--since '10 minutes ago' --commit` で再採取・report branchへpushしてもらう。根因は追加採取待ち。
- 利用者の「OKコミットして」に従い、採取collector・親RED・手順と調査記録をまとめてcommitする。既存AGENTS削除・swapは対象外、pushなし。以後はこの承認を最新状態として参照し、実機での追加採取を待つ。

## 2026-10-25 省入力データ設定の空リスト修正（読戻し修正済・GUI追加削除に制限）

- 利用者が、既調査の「設定画面で省入力用辞書が空になる問題」の修正を依頼。起点は `16b43eb`／`feature/abbreviation-prediction`。既存 `D AGENTS.md` とswapを保持し、実ホームには接続しない。
- 以前の解析は本書の2026-10-20節と `docs/settings-coverage.md` §5.13、管理外 `/var/tmp/atok-shonyuryoku-readback-analysis-20261020-01/disasm/FINDINGS-q1-q2.md`。保存自体は成功し、Ar readerの空成功応答がfallbackを抑える読み戻し不良。空GetをOK保存すると既存30枠が消えるため、修正受入までは空欄画面をキャンセルする。
- 正Getは `ON/OFF,1,basename,`、Saveはラベル付き4field。保存値をそのまま返す旧案は採用しない。専用reader外のユーザーデータは今回のシステム30枠補正と分離する。DisassemblerへGUI codec4 consumerの受理形式・表示名補完だけを限定確認依頼中。
- 親が `tests/unit/test_abbrev_readback_worker.c` を追加。GUI-only／全角１〜３０／live update・OFF・明示空削除・missing保持／token等応答照合／安全なprofile file／ユーザーデータと未知key保持を対象にC32 compile成功・空値でruntime RED確認。証跡 `investigation/atok-abbrev-settings-parent-20261025-01/`。
- localは直前の利用上限エラーで使えないため、cloud-codersへworkerとprofile parserの狭い補正・既存runner登録・C32／ASan回帰を委譲。既存read_profileのUID／mode／no-follow／TOCTOU等を再利用し、保存形式・設定値・予測候補・通常role・任意AUX権限を変えない。純正GUIの隔離受入と通常worker実LE検証はこれから。
- backend到着後、親独立のreadonly-FOP全体／通常worker build／新C32 ASan・UBSan・LSanが成功。worker SHA256は `15d07828722957cef3c4dd9607c319d546244d16856d5e2f55fb073bde5019a7`。親実LE CLIはbulk31／factory5／1枠label保存／OFF／明示削除／3世代restart／Getのprofile byte不変／全無関係section保持がPASS（上記親証跡の `cli-green/summary.json`）。Pythonは239件・2skip PASS。純正GTK2はこの修正版で受入中、GUI表示名の補完と実操作成功は未確認なので修正完了とはまだ扱わない。
- 最新: 純正GTK2でfactory5件の表示名／ON/OFF復元と、慣用表現ON→OFFを保存して新GUIでOFFのまま再表示することを確認。他4件も保持。OFF→ONへの復元Save／ACKも成功したが、その後の画面再表示は未確認。「追加・削除」はTab focus＋Spaceでも純正GUI childがSIGSEGV（-11）で終了し、旧workerでも同じ現象を再現。今回の読戻し修正とは独立した従来の隔離環境上のblockerとして記録し、GUIでの追加／削除完了は主張しない。実デスクトップ導入・commit・pushなし。GUI証跡は `investigation/atok-abbrev-settings-gui-20261025-01/{REPORT.md,acceptance-summary.json}`。Disassemblerのconsumer静的根拠は最終報告待ち。
- Consumer静的解析も完了（`investigation/atok-abbrev-settings-consumer-20261025-01/FINDINGS.md`）。当初の「GUI codec4」という呼称を訂正: 実受信はPathInfoのcodec7。末尾label空を受理し、表示名はbasename照合したDAR registryのtitleから補完する。空値は行なし／Save空、OFFは行保持の無効状態。ユーザーデータはSave30枠から除外される。実GUI観測と一致し、現行Get formatterやsystem30限定の修正方針を変更する必要はない。追加dialogのSIGSEGV内部解析は未実施。
- 利用者の「OK。コミットしておいて」に従い、起点 `16b43eb` からの読戻し修正・テスト・文書を同じ機能コミットにまとめる。既存 `D AGENTS.md` とswap、管理外の製品資産・調査実行物は含めず、pushやホスト導入は行わない。

## 2026-10-25 省入力・推測候補の初期実装・Docker検証完了（最新）

- 対象はSpace前の入力中にATOKが通知するtype0／DataNum1の候補。Fcitx標準候補窓へ未選択・数字ラベルなしで表示し、クリックのみで固定event1を送る。複数候補／独自キー選択／他UnifyTip typeは未対応。候補生成は設定・履歴依存で、短いfresh-store入力で出ない場合もある。
- adapterの所有cache・厳密UTF-16・SetData≠Show・世代失効、wire23／24／112、worker広告revision＋snapshot照合と単発消費を実装。選択中の出力は保留し、候補全文に一致するLE正規COMMIT1件のみ送る。不一致／確定なし／複数確定／FORWARDは出さない。実ホームのユーザー辞書は接続しない。
- 実LE初回で発見した過去lookup page残留は、focused／非表示／preedit非空／全feedbackがunderlineのraw描画に限って失効する修正で解消。reverse／mixed／表示中lookupとhidden詳細保持は維持。localが利用上限で停止したためcloudへ引継ぎ、到着済み差分を検証してfreezeした。
- 親独立Docker検証: 配置ON Debug **122/122・230.23秒**、ASan／UBSan／LSan **122/122・246.85秒**、Python **239件・2 skip**、最終C32 adapter／readonly／wireと予測dispatchのC32 ASanがPASS。途中の既存3件の散発的失敗は対象各10回と最終Debug全体で再現せず、失敗証跡も保持。各build／C回帰の対象範囲はREPORT末尾。
- **通常worker＋隔離実ATOKのfresh-store受入を2回PASS**。7 training unit後にSpace前の候補を取得し、query前後のsnapshot／store不変、選択COMMITの全文一致、二重選択拒否、その後の通常変換、worker正常終了を確認。管理外 `atok-prediction-parent-native-20261025-{02,03}/result.json`。特殊trace workerではなく通常 `tools/build_worker.sh` の成果物を使用した。
- 実GUI受入・ホスト導入・設定変更は未実施。次は同一版bundleで利用者が `docs/prediction-desktop-test.md` のnative Wayland／XWayland、候補表示・3秒保持・一度だけ確定・focus／通常変換の手順を確認する。利用者の「コミットしておいて」に従い、起点 `78fce03` からの実装・試験・文書を `feature/abbreviation-prediction` にまとめてコミットする。pushなし。既存 `D AGENTS.md` と `docs/.gui-trial.md.swp` は保持・対象外。

## 2026-10-25 省入力・推測変換の実装経過（上記最新を優先）

- 2026-10-25追加承認: 利用者が「実装できそうなら実装しておいて」と依頼。表示条件・操作キーはATOK設定／純正動作を優先し、安全な候補取得・選択・確定経路を確認後に親RED→coder実装→Docker検証へ進む。実GUI受入は利用者が行う。現時点で確認必須の質問なし。coderは `local-coder0` 優先、使用中で独立作業があれば `cloud-coders`。Disassemblerへこの承認を伝えたが、その担当は限定調査のみ。
- 利用者の対象定義は「Spaceなどの変換キーを押す前に候補が出る機能」。当初はMCP検索でFcitx5対応を調べ、その後DisassemblerでATOK側の候補取得経路を調査し、実装可否を報告する依頼だった。実装の承認範囲は上記2026-10-25の追記を優先する。
- 起点は `78fce03`／`feature/abbreviation-prediction`。MCP検索と公開API／fcitx5-mozcの一次資料から、Fcitx標準InputPanelで未選択の変換前候補を表示できることを確認。根拠と接続点は `docs/prediction-investigation.md`。
- 第一段解析は完了。管理外 `investigation/atok-prediction-analysis-20261024-01/FINDINGS.md` と保存ログreq104〜105を親も照合し、type0／DataNum1のSetData→Show、固定event1→候補全文と一致するLE正規COMMITを確認。確認済みの単一候補を実装中。複数候補や純正キー操作は追加の限定解析待ちで、推測実装しない。既存の省入力データ空Getとは区別し、空設定画面のOK保存で設定を消す手順を避ける。
- 親RED→local-coder0がadapter、local使用中の独立worker／FEをcloud-codersへ委譲。wireはquery23／revisionだけの選択24／応答112、query広告revision＋fullsnapshot照合・単発消費、固定BasicAux event1のみ。表示cacheからローカルcommitしない。adapter公開APIとworker統合が到着し、通常worker build／C32 dispatch／ASanが成功した。差分は未commitで導入しない。
- FE親独立Debugは10/10・8.53秒PASS（管理外 `connector-prediction-parent-red-20261025-01/review3-tests.log`）。初回の照合不足／heartbeat消失／数字ラベルを親REDで検出し、修正後に成功。FEはfreeze、親の配置ON ASan全体は122/122・246.85秒PASS（`connector-prediction-parent-asan-20261025-01/tests-02.log`）。既存Python239件（2 skip）もPASS。親全体Debugでは既存3ケースの散発的失敗があり、各10回反復は成功したが原因未確定。通常workerでの隔離LE往復はadapter公開API未到着で停止中。実GUI受入は未実施で、手順は `docs/prediction-desktop-test.md`。
- 追加解析は静的＋保存ログ照合で完了し、新probeなし。s2は1候補、event1はindex0設定＋内部key-list生存時のみ確定であるため、workerへ出力一時保留・正規COMMIT1件と候補全文の照合を追加した。親dispatch REDのnoCOMMIT／不一致／二重COMMIT／FORWARD拒否はC32＋ASanで成功、実LE確定は下記の表示抑止問題でまだ未検証。fixtureの予測textをowned化して失敗時clearと整合。複数候補は静的index対応が確認できても未実測なので対象外。
- 親の通常worker native初回は20unitでも予測hiddenのためFAIL（`atok-prediction-parent-native-20261025-01/result.json`）。新raw読みfeedback2なのに過去のlookup pageがsnapshotに残り、厳密なpage-less条件が通らない事実を確認。条件を緩めず、hiddenかつ全feedback2の新raw描画で過去pageを失効させる親adapter REDを追加し、空いたlocal-coder0へ限定修正を委譲中。reverseのhidden変換候補／既存詳細保持は維持する。native再試験は新規出力directoryと `run_native_v2.sh` を使い、既存失敗証跡を上書きしない。
- 製品証跡は管理外 `investigation/atok-prediction-analysis-20261024-01/`、追加解析は `atok-prediction-selection-20261025-01/`、親通常worker受入scriptは `atok-prediction-parent-native-20261025-01/check_native.py`。ホスト `/tmp` は空き0のため新成果は管理外の物理disk側へ保存し、保存済み証跡を削除しない。

## 2026-10-24 main統合・次の作業ブランチ

- 利用者の依頼で `feature/homonym-detail-window` の履歴を機能単位にまとめ、mainへ統合する。調査・実機報告・1.0.0の制約と残件記録を含め、最終ファイル内容は保持する。統合前の履歴は `backup/homonym-detail-window-before-squash-20261024` に残すため、以下の旧コミットSHAも参照できる。
- 次の作業は省入力・推測変換。統合したmainから `feature/abbreviation-prediction` を作成する。この履歴整理では省入力・推測変換の機能実装や製品設定変更を行わない。
- 既存の `D AGENTS.md` と `docs/.gui-trial.md.swp` は作業ツリーに保持し、統合コミットには含めない。remoteへのpushは行わない。

## 2026-10-24 1.0.0の制約として受容・残件登録

- 利用者が候補一覧表示前の同音語用例を **1.0.0の既知の制約** とし、残件として管理することを承認した。`docs/backlog.md` の **DETAIL-001** に登録し、READMEから参照する。1.0.0のための追加実装・逆解析はここで区切る。
- この機能は完了ではなく延期。候補一覧表示後の既存用例と、一覧表示前の現在変換語の電子辞典検索は維持する。再開条件・完了条件は残件に記載。辞書記憶／no-hitメッセージ再現は含めない。

## 2026-10-24 利用者確認と次の対応範囲

- 利用者が `1f9c905` 後の初回ちらつき解消を確認。XWaylandでも約0.8秒待って右上固定表示されることを確認した。XWaylandの隣接配置成功とは扱わない。
- 変換済み・辞典該当なしは窓が出ず、crashもないとの実機報告あり。純正の「最後の辞書で検索して見つからない旨を表示」は現状の辞書記憶機能と別課題のため、利用者が今回は該当なし無表示を受容した。辞書記憶／no-hitダイアログ再現は対応範囲外。
- 新しい依頼は**候補一覧を出す前の同音語用例対応**。page0の電子辞典取得と混同せず、同音語用例を持つ語でのnative通知・安全な取得手順を調査してから実装する。候補番号の捏造、候補窓を勝手に出して選択を変える回避、安全検査の撤去は行わない。
- 同一フル辞書storeでpage presentの用例positive controlを確認した上で、page0「対象」へのevt14／物理Endでは88100003が出ないと実測。管理外 `investigation/atok-page0-homonym-analysis-20261024-02/REVIEW.md` を優先（前担当の取得成功という最終返信は誤り）。公開AUX調査は `investigation/atok-page0-homonym-accessor-20261024-01/FINDINGS.md`。別GETも未解決symbol／ID必須で有効経路未発見のため、危険なdispatchは試していない。
- 最後の限定core調査は終了。管理外 `investigation/atok-page0-homonym-core-20261024-01/FINDINGS.md`。用例getterは既存handleを入力とする読み取りで、page0の現在語からそのhandle／IDを得る安全な既存経路は今回の調査範囲で確認できなかった。coreの候補生成／handle構築は状態操作で、未測定の内部flag・実行時値も残るため、原理的不可能性の証明とはしない。候補を動かさないことを保証できる取得手順がない状態での実装はここで保留。worker／FE／wireの機能変更・REDテストの捏造は行っていない。候補生成へ踏み込む別設計が必要か、ここで区切るかを利用者と確認する段階。
- ホスト `/tmp` は満杯のため調査証跡を管理外の物理disk側へ保存した。既存ファイルの清掃、ホスト設定／GUI操作、製品書換、commit／pushは行っていない。既存の用例／電子辞典／音声／配置は変更しない。

## 2026-10-24 初回表示の端へのちらつき（追加修正）

- `08bce5c` 導入後、利用者から「一瞬端に出てからカーソル追従する」と報告。viewerは位置leaseなしでも固定位置へshowし、非同期geometry到着後に移動していた。
- 初回mapのみ、表示境界後の認証済geometry受理→配置適用→showの順にする。event loopは止めず最大1000msで固定位置fallback。表示済みの内容更新はremapしない。待機中のhide／close／不正messageは取消し、更新で期限を延長しない。詳細は `docs/detail-window-kwin-placement.md` とdesktop-testの初回表示確認項目。
- ホストへの導入・GUI操作・設定変更・pushは行わない。画面上のちらつきが解消したかは利用者のKate／Konsole別の目視確認が必要。
- 最終freeze後の親独立Docker検証は **Debug112/112・228.26秒、ASan/UBSan112/112・239.49秒 PASS**。機能OFFのaddon／viewer build＋対象3/3、待機・取消し・期限・再表示の10回反復、Python239件（2 skip）、製品なし実KWin2/2も成功。詳細ログと制約はREPORT末尾。次は同一版bundleへ更新後、desktop-testの「初回表示の順序」を利用者が確認する。

## 2026-10-24 hidden Wayland anchor実装・隔離検証完了、実機受入待ち（最新）

- 利用者が「動く、もしくは実機確認を要するところまで走ってコミット」を承認。先行調査の差分と今回の実装・試験・文書を同じfeatureコミットの対象とする。ホスト導入・設定変更・GUI操作・pushはしない。既存 `D AGENTS.md` と `docs/.gui-trial.md.swp` は保持・対象外。
- `ATOK_DETAIL_KWIN_PLACEMENT=ON` 時だけ、native frontend `wayland`＋`classicui` の非表示詳細に透明1×1・空input regionのinput-panel v1 overlayを使う。既存Fcitx接続をFocusGroupで一意に照合し、借用displayをdisconnect／dispatch／roundtripしない。viewer／geometry script／leaseの認証・期限・曖昧時拒否は変更なし。通常接続の権限制限も緩めていない。v2／XWayland／custom UI等ではanchorだけ無効。
- 候補・aux・server-side preeditが非空なら作成しない。取得時はICのInputPanelを一度同期flushし、戻った後に現在のpolicy／接続を再検査してからmap。event dispatcherの順序だけに依存しない。同じownerにはprepared latchを使い、STATEで毎回再生成しない。候補UIのflush前にunmap、確定／取消し／focus／接続終了／詳細失敗／teardownで破棄。音声・既存消失修正・通常候補の本文保持は維持。
- 製品なし実KWin **6.6.6** でproduction低level backend自体を使用し、caret移動・窓移動・候補相当160×40→anchor1×1→候補相当の復帰、active維持、disable／破棄後panel0、teardownを親独立でも確認。**合成client／候補相当窓の試験であり、実Fcitx classicui＋LE＋Kate／Konsoleの受入ではない**。次は利用者が `docs/detail-window-desktop-test.md` のanchor受入手順で実機確認する段階。新診断 `component=anchor` のeligible／connections／mapped／UI分類とviewerのplacementを合わせて判断する。
- 最終親独立Docker検証: **Debug110/110・227.21秒、ASan/UBSan110/110・239.77秒、実KWin2/2・3.892秒、Python239件・2 skip・21.505秒 PASS**。feature OFFのaddon build＋対象3/3、Node observer／既存production script回帰もPASS。新lowlevelのC/C++とaddonがsanitizer付きであること、addonへQtをlinkしていないことも確認。ログは `/tmp/opencode/atok-detail-anchor-parent-{debug-final,asan-final,kwin-final}-20261024-01.log`、`atok-detail-anchor-parent-python-final-20261024-02.log`、詳細はREPORT末尾。
- CMakeの公開protocol生成依存 `wayland-protocols`／`libwayland-bin` はDockerfile.detailのpassive-developmentだけに追加。利用者が古いlayer開発imageを使い続けないよう再buildする。実機へ隔離試験専用observer／move scriptを読み込まない。page0同音語／画像turn等は今回触らない。

## 2026-10-24 実機レポート取り込み後の候補非依存配置調査（最新）

- 利用者承認で実機レポート2件をfast-forward merge、HEAD `29300db`。最新採取は `docs/evidence/electronic-detail-runs/20261024T085743Z-0bb6a36e/`。cursor 13件すべて `wayland / unspecified / rect_valid=0`。最初のhidden表示は確定まで約14.8639秒保持、hidden STATE保持7件。候補ありは横配置、なしはno-lease固定配置。アプリ別目視結果はないためKate／Konsole別の受入とは扱わない。
- 利用者の「始めて」に従い隔離調査を開始。公開ソース上、通常Wayland接続からinput-panel v1へはKWinのglobal filterで到達できない。Fcitx既存接続をaddonで受け取る公開callbackはあるが、KWinは単一panelで追加panelが前panelを破棄する。独立した2枚目のanchorを即実装しない。詳細・参照SHAは `docs/detail-window-kwin-placement.md`。
- 新しい `tests/probe/test_kwin_registry_isolated.py` と専用runner／`Dockerfile.kwin-isolated` を追加。製品なし実KWin **6.6.6** のregistry比較は親独立でも成功。`--network none --cap-drop ALL --security-opt no-new-privileges`、UID1000、repoRO、ホストdisplay／bus／device／HOME mountなし。通常接続ではv1 input-panel／input-methodなし、専用inputmethod接続では両方あり、v2 managerは両接続でなし。通常の試験では明示opt-inがなくskipする。既存Node mock試験と混同しない。
- 次は合成text-input clientと単一panelの所有権切替を隔離検証する段階。registry比較はcaret追従・候補共存・focus保持の成功を意味しない。実機での再採取はまだ依頼していない。
- 最終親独立試験は実KWin registry **1/1・0.466秒 PASS**、Python **236件・2 skip・21.233秒 PASS**（新offline安全試験4件を含む）。ログ `/tmp/opencode/atok-kwin-registry-parent-real-final-20261024-02.log` と `atok-kwin-registry-python-final-20261024-02.log`。再実行手順は配置調査文書、詳細はREPORT末尾。製品C++コードは変更していないため全体buildは再実行していない。
- 製品コード／音声／消失修正は変更しない。ホスト導入・設定変更・GUI操作・pushなし。調査差分は未commit。既存 `D AGENTS.md` とswapは保持。

## 2026-10-24 native Wayland配置診断の拡張と消失修正を同時コミット（最新）

- 利用者の依頼で非表示Endの消失修正と配置診断拡張を同じコミットへまとめる。カーソル位置への配置そのものは未実装。Kate／Konsoleのnative Waylandが調査対象で、XWayland横配置は対象外。ホスト導入・GUI操作・設定変更・pushは行わない。
- `component=cursor` で固定分類frontend、RelativeRectと座標系（relative／unspecified）、実scaleFactor、edge差分からの矩形、focus／表示状態、単調時計を採取する。幅0caretとscaleだけの変更も扱う。診断無効時は出力せず、変化通知の重複抑制とactivation／display境界でリセットするサンプル上限を設けた。無条件に画面絶対座標とはみなさない。
- viewerの既存placement／startup／show／hidden等をcollectorが許可表で保存できるようにし、同じ配置でも再表示境界で再採取する。hiddenの保持処理は変えず、実際のSTATE応答の保持だけ `retain / hidden_heartbeat` と記録する。本文・候補・タイトル・path・生のjournal・任意frontend名は保存しない。
- 利用者の採取は、同一版の診断bundleへ更新後に `python3 tools/probe/collect_electronic_detail.py --placement --commit`。5秒静止・候補窓有無・窓移動前後・終了境界を利用者が手動確認する。新cursor／placement行が欠けた採取を成功扱いしない。手順は `docs/electronic-detail-report.md`。配置profileは従来の電子辞典用観察promptを実行しない。
- 最終親独立Docker検証はlayer／KWin配置ONで **Debug108/108・227.97秒、ASan/UBSan・LSan108/108・238.10秒 PASS**（`/tmp/opencode/atok-cursor-diag-parent-final-{debug,asan}-20261024-04.log`）。Python **232件・2 skip・23.966秒 PASS**。下記106件は診断拡張前の結果。配置trace再表示境界はsource reviewで確認し、実GUI／KWinでの再採取は利用者待ち。
- コミット対象はこの追加修正・診断・試験・文書のみ。既存 `D AGENTS.md` と `docs/.gui-trial.md.swp` は引き続き保持・対象外。

## 2026-10-24 非表示Endの消失修正・位置は未解決（最新）

- 利用者が発生アプリを **Kate／Konsole、両方native Wayland** と追加確認。配置対応はnative Waylandに絞り、現状未対応のXWayland候補窓横配置は今回の範囲外とする。通常入力・音声をXWaylandで無効化する意味ではない。アプリのWayland使用とFcitx frontend種別は同一視しない。
- 利用者が実音声再生の成功を報告。非表示Endはカーソル位置に出ず約1秒で消えるが再表示可能との報告を受けた。消失は2秒周期STATEが非表示候補snapshotで無条件hideする問題として親REDで3経路再現。
- coder実装で表示時の認証済snapshotを別に保持し、同じhidden identityの状態更新だけ詳細を保持する。preedit／caret／feedback／focus／page／ordinal変更、確定等では従来どおり閉じる。visible候補の旧本文保持仕様は維持。配置ONで音声viewer試験がbuildできない構成不整合も修正した。
- 最終版の親独立Docker検証は、layer／KWin配置ONで **Debug106/106・217.61秒、ASan/UBSan・LSan106/106・228.34秒 PASS**。ログ `/tmp/opencode/atok-hidden-parent-final-{debug,asan}-20261024-04.log`。Python225件（2 skip）もPASS。既存cacheへの並行再構成による途中build不整合と、最初のpage／ordinal否定fixture不備は修正し、失敗ログを保存。最終試験は独立したDebug／ASan cacheで実施した。
- **位置は未修正**。現viewerはKWinの表示中候補窓geometryに依存し、候補窓なしでは固定配置。Fcitx Wayland v1のカーソル座標受信やKWin内部cursorRectangleの公開経路は現方式になく、相対座標・マウスポインタ・古い矩形を推測で代用しない。調査は `docs/detail-window-kwin-placement.md`。利用者にはアプリ名／native Wayland・XWaylandの別、5秒静止して消えないか、確定／取消し／focus移動で閉じるかの確認が必要。
- この時点では未commitだった追加修正を、上記の診断拡張と同じコミットへまとめる。ホスト導入・設定変更・GUI確認・pushなし。既存 `D AGENTS.md` とswapは保持し対象外。① `cabeaa3`、② `1ce77cf` はそのまま。

## 2026-10-24 ②音声の最終検証完了（以下の途中記録より優先）

- ①は `cabeaa3` にコミット済み。②は通常候補19／辞典内リンク21／現在変換語22の音声を分割転送し、4MiB以内のMP3／WAVだけをクリック時に別の固定ffplayプロセスで再生する。同時1件、候補変更・タブ変更・窓終了で停止。保持本文の再クリック後も停止通知を省略しない。通常frame／画像／queueの既存上限は維持し、音声合計は1要求8MiBまで。
- 親独立の最終Docker検証は **Debug95/95・178.77秒、ASan/UBSan・LSan全95/95・186.88秒 PASS**。ログは `/tmp/opencode/atok-audio-parent-final-{debug,asan}-test-20261024-16.log`。C32／C32 sanitizer、Python225件（2 skip）、fresh-store実LEで津4辞典取得とraw拒否の非回帰も成功。性能修正は一時コピー・重複escape走査の削減で、deadlineや安全検査は緩めていない。
- installerはUbuntu/Debianの`ffmpeg`提供の64bit `/usr/bin/ffplay`を適用前にread-only検査し、自動導入しない。ホスト導入・実GUI／音出し・pushは未実施。実辞典音声の取得とWayland／XWaylandでの再生・停止は利用者確認待ち（`docs/detail-window-desktop-test.md`）。既存AGENTS削除とswapは保持しコミット対象外。
- 画像`turn=true`は意味未確定のため描画変更なし。page0同音語用例、native変換済みno-hit等の以前の未確認事項も完了扱いしない。証跡はREPORT末尾に追記し、途中の失敗記録も残した。

## 2026-10-24 ②音声実装中（最新）

- 旧版の親Debug **95/95 PASS・182.83秒**に対しASanは2件の音声表示期限に達した。coderがsource runtime profilingでbridgeの4MiB chunk生成約2.19秒を特定し、一時コピーとJSON escape再走査を省く同等変換で約0.27秒へ短縮。最終コードのcoder ASan全体は **95/95 PASS**（`/tmp/opencode/atok-audio-asan-performance-20261024-15/`）。親の最終ASan／Debug全体はログ16で再試験中、成功前は②をcommitしない。deadline／caps／sanitizerは維持。
- buildはホスト `/tmp` の容量不足を避け、repo外物理disk `investigation/connector-audio-build-20261024-12` をDockerの `/tmp/build` へbindして行う。cacheはASanON、helper安全検査に合わせdirectory ownerはコンテナ実行UID0。ホスト導入や製品・既存設定の所有権変更はない。保存済み証跡を消さない。
- ①非表示Endは `cabeaa3` にコミット済み。ホスト導入・pushなし。無関係なAGENTS削除とswapを保持。
- ②の親REDから、SOUNDモデルのクリック用asset／4MiB境界、別QProcess player（fake playerでDebug／ASan成功）、111 chunk codec／再構成、worker collectorと音声runtime preflightをcoderへ分割委譲。ViewerとFE／bridgeの統合は進行中、未commit。
- backendは親がcollector経由で4MiB×2資源＝8MiB合算・各64分割と、4MiB超を転送しないことをC32 full runnerで確認（`atok-audio-collection-boundaries-parent-20261024-01.log`）。Viewerの一般資源capを音声のために広げず、専用chunkの完成後にassetへ渡す設計。未完成・別identity・重複・逆順・予算超過を拒否する。
- 再生は固定 `/usr/bin/ffplay`、必要パッケージはDebian/Ubuntuの`ffmpeg`。インストーラは書込前に形式・権限を検査し、自動apt導入や試験再生はしない。別の依存確認専用Dockerでffplayのhelp/versionだけを確認済み。実GUI／音出しは利用者が行う。

## 2026-10-24 非表示Endの最終検証（以下の途中記録より優先）

- 親独立Docker検証: Debug **89/89・170.50秒**、ASan/UBSan・LSan関連 **70/70・165.32秒**、readonly C32、C32 collectorのsanitizer、Python **222件（2 skip）**が成功。最終ログは `/tmp/opencode/atok-page0-parent-final-{debug,asan}-ctest-20261024-01.log`、関連証跡はREPORT末尾。
- 非表示の残留候補pageでは従来の用例・辞典取得、初回Space直後のpage0では専用22／110で現在変換語の電子辞典を取得。page0の同音語用例は未確定で対象外、辞典内リンクも無認可の番号0検索へ流さず対象外。raw／混在／見出し不一致／caret変更／snapshot欠落は表示しない。非表示自動表示はしない。
- 通常worker `8392bf2d1ac88f26895ff495c6b57ec37cd4136929d44d7ef5e814ba77d9de0a` でpage0津の4辞典・資源、raw拒否、再取得、通常候補pageへの復帰と22拒否、入力／aen不変を親独立確認。nativeの変換済みno-hitは未確認。実GUIのWayland／XWayland受入は利用者が行う（`docs/detail-window-desktop-test.md`）。
- ①を検証済みの実装範囲でコミットした後、②音声を別コミットで実装する。音声要件は1件4MiB、MP3／WAV、明示クリックのみ、Viewer別プロセス、同時1件、別再生／候補変更／窓終了で停止。必要な依存はインストーラへ反映し、ホスト導入・音出し・pushはしない。既存のAGENTS削除とswapはコミット対象外。

## 2026-10-24 利用者の追加依頼（進行中）

- 最新の統合レビュー: 親がhidden snapshot保持条件からpage0が漏れている原因を特定し、FE coderへ修正とcaret／DONE時の照合・否定回帰を依頼。backendのdispatch成功fixtureは資源GETを未実装だったため、coderが正規の空raw応答を追加しC32全体（2辞典resources含む）が成功。別coderが失敗時選択復元を修正中。親のprotocol／Viewer独立2/2は成功（`atok-page0-protocol-parent-review-ctest-20261024-01.log`）。最終版native／Debug／sanitizerは未確認、①未commit・②未着手。
- page0の解析結果到着。`/tmp/opencode/atok-hidden-page0-analysis-20261024-01/FINDINGS.md`。固定evt14でも現在spanの辞典consultが走り、見出しがpreedit全文と一致することを実測。通常page取得とは別の限定要求22／応答110をIPC文書へ先行定義し、親がnative同様page0のEnd回帰を追加、REDを確認（`/tmp/opencode/atok-page0-parent-red-ctest-20261024-01.log`、1.99秒）。番号を捏造せず、page0／全feedback1／echo全文一致／freshrevision／入力世代で認証する。
- fresh coder `ses_e962b910affeQRrkRSlVYArlsw` へpage0の専用経路を委譲。既存17〜21のpage認可は保持、viewerも明示span identity＋ordinal0で候補identityと区別する。snapshotの候補別flagsをpage0状態bitに流用しない。Disassembler `ses_e962db0a1ffeDQRqFEzxOIcUt1` へ同音語語のpage0実測P-Aと可能なら1辞典のresourceGETを限定依頼した。「page0では原理的に用例生成不可」は未測定語まで一般化しない。
- 親独立最終回帰はDebug **85/85・158.53秒**、ASan/UBSan・LSan関連 **48/48・150.62秒** 成功（`/tmp/opencode/atok-hidden-end-parent-final-{debug,asan}-ctest-20261024-01.log`）。ただし下記の実LE page0 blockerが残り、①完了／commitではない。turn画像調査はいったん成果を保存して区切るよう指示し、終了応答後に新規Disassemblerへpage0の現在候補取得を優先依頼する。親やcoderが逆解析を代行しない。
- 最優先の①実LE blocker: 新workerで実キー `tsu`→Spaceを送ると `visible=0, preedit=津, total=ordinal=page_count=0`。現修正のpage整合必須経路では認識できず18はE_STATEとなる。候補情報を残したmockの85/85成功だけで①完了／commitとしない。coderへ純正KEY Endがこのpage0状態で返す通知の限定診断を依頼中。候補番号捏造・生入力を変換中と断定・安全検査撤去はしない。実測詳細 `/tmp/opencode/atok-hidden-end-coder-review-20261024-01/FINDINGS.md`。
- 親のC32／実worker buildは成功、Python222件（2skip）もユーザー情報ro mountを補って成功。Debug／ASanは別実行結果待ちだが、上記実LE blockerはそれと独立。①commit前なので②は未着手。
- ①は未完了・未commit。初版のhidden辞典省略を親REDで検出して修正を依頼、coder Debug85/85まで成功したが、親の実worker/C32検証でbuildエラーと既存回帰失敗を検出した。`le_host.c` のコメント閉じ忘れと `test_detail_worker.c:22` のexpect_none失敗。親REDログは `/tmp/opencode/atok-hidden-end-parent-{worker-build,c32}-red-20261024-01.log`。fresh coder `ses_e966f746cffePASUBJUk8sm2EE` へ両REDと実LE検証を委譲、②はまだ開始しない。
- C32用は `atok-x3-test:bookworm`（multilibあり）、Qt用は `atok-x3-fcitx5:detail-qt6-cjk`（32bit libcヘッダなし）と使い分ける。IIIMFの確実なpathは `/home/khiyowa/ATOK for Linux X3/investigation/source/trunk`。管理外ro mount、container privateworkでbuildする。資産未設定を不存在と誤認しない。
- 利用者がマーク修正を実環境で確認し「完了。問題なさそう」と報告。修正コミットは `ff904ee`。
- 次は①候補窓非表示時のEnd対応→検証・コミット、②音声対応→検証・別コミットの順で進める承認あり。画像 `turn=true` はDisassemblerへ並行調査のみ依頼済み（`ses_e96943912ffeyGZVzGxicFK4r1`）。意味の確定前に描画実装を追加しない。
- 音声は1件4MiB、まずMP3／WAV、純正同様にクリック時のみ再生。Viewerとは別の再生プロセス、同時1件、別音声再生・候補変更・窓終了で停止する方針を利用者が承認。画像やIPC全体の上限は一律に広げない。必要な再生依存があればインストーラも更新する。ホストの導入・設定変更・音出しはせず、実環境確認は利用者が行う。
- ①は既存調査 `/tmp/opencode/atok-end-hidden-window-20261023-01/FINDINGS.md` を参照。ただしpreedit非空だけで変換中と断定せず、現在候補・page／ordinal・世代・全文一致・新規取得を組み合わせる。親が非表示／metadataなしのEnd回帰を追加しREDを実行中。3連続失敗で停止レビュー、commit前に親独立検証、push／installはしない。

## 2026-10-24 候補マーク修正の最終検証完了（以下の途中記録より優先）

- 親の独立Docker検証はDebug全体 **83/83 PASS・155.25秒**、ASan/UBSan・LSan関連 **14/14 PASS・75.36秒**。ログは `/tmp/opencode/atok-marker-final-parent-{debug,asan}-ctest-20261024-01.log`。設定保存、検索ON→OFF→ON、表示disabled時の古い辞典マーク、用例だけの自動／手動表示、既存IPC／AuxService共存を確認した。
- 最終実装は確定Disabled時に `▶` のみ抑止し、`＞` は更新済みmetadataに従う。従来のbridge有効時に加え、`detailMode_==DetailMode::Disabled && detailSettingsAvailable_` の場合だけavailability更新を許可する。本文取得・窓表示を復活させず、追加getterやGUI側の設定連動も追加しない。通常snapshotのflags合成は除去し従来代入へ戻した。一時QDA診断も除去済み。
- 実LEの設定反映・古いcacheは隔離診断で確認済みだが、今回の最終Engineを実デスクトップで受け入れた結果ではない。native Wayland／XWaylandでの入力・マーク・窓表示、設定GUI再表示は利用者の手動確認待ち。
- HEADは `7a68aae`、今回のマーク修正は未commit／install／push。既存の `D AGENTS.md` とswapは保持し対象外。承認済みtmp清掃では旧object約653MiBだけを削除し、証跡・runtime・store・進行中buildは保持した。

## 2026-10-23 電子辞典検索設定への対応依頼（最優先）

- 2026-10-24 利用者の「coder困ってそう」で親レビュー介入。coderへ停止と報告を依頼し、差分・`/tmp/opencode/debug-ctest.log`（79/83）・コンテナ内LastTestを確認した。新stale回帰はPASS。fcitx_ipc／aux coexistはviewer非使用時までmetadata queryを増やしたことによる要求順序不一致、disabled/configuredは親fixtureがtype20でflags0を返した後にEndでflags3を再注入する不整合と判断。
- 親はfixtureを持続cacheへ修正（type20で0へ更新、後続Keyにも保持）、期待値は元注釈のみを維持。coderには追加のmetadata query許可を確定Disabledの必要範囲に限定し、Unknown／Failed／helper利用不可等への無関係な範囲拡大を避けるよう指示して再開。unconditionalな一時QDAデバッグ出力は除去する。まず失敗4件＋stale回帰、次に全体／sanitizerを検証し、再度3連続失敗で停止。未commit／install／push。
- 追加実測で残留原因を確認: 独立OFF storeはtype20前後mask0x2が0、独立ONはtype20後に1。同workerでON→OFF保存後は新Key snapshotに古い辞典flagが残り、type20で0へ更新。入力中SaveはE_STATE、Escapeで非表示後Saveは成功。Engineが表示disabled時にtype20を止めていることと整合する。検索getter追加ではなく、辞典availability更新を別窓の有効／無効から分離する方針。
- 親は同Engine/AuxServiceで表示manual+検索ON→表示disabled+検索OFF→manual+検索ONを保存し、type20まで古い辞典flagを維持する恒久回帰を追加。`/tmp/opencode/atok-dictionary-stale-red-01.log` でRED（build成功、4.41秒）。別fresh coderへ最小実装を委譲（`ses_e96f2399dffeW0eFkparTvlXEq`）。本文query／検索／窓のdisabled制御は維持し、metadata更新だけ切り離す。focus/ordinal/epoch/generation/peer等の安全検査は維持。
- 表示ON固定の検索ON→OFF→ON保存回帰は既存実装でPASS（`/tmp/opencode/atok-dictionary-toggle-ctest-01.log`、6.38秒）。既存standalone disabled fixtureはtype20がflag0を返すので元注釈のみを期待するよう更新。表示設定だけで両マークを一括消すのではなく、更新済みmetadataに追従することを検査する。最終全体試験・commit／install／pushは未実施。
- 検索ON/OFFの隔離実測が到着（`/tmp/opencode/atok-electronic-search-live-20261023-01/FINDINGS.md`）。表示auto固定・同一「津」候補でONは辞典flag mask2がtrue／4辞典、OFFはfalse／type19 E_ENGINE、両者入力不変。検索設定はLEの既存availabilityへ反映されるため、当該経路に追加getterは不要。same-worker Save/FinishのON→OFF→ON ordinary Getも成功。ただし保存後のavailability再取得まで同一workerで検証した結果ではない。
- 親は実測どおり検索OFFのmetadataとtype19 E_ENGINEを模したEngine回帰を追加。auto／manualの両方で `▶` のみ・用例本文維持・辞典タブなしが2/2 PASS（`/tmp/opencode/atok-dictionary-off-engine-ctest-01.log`）。さらに同じEngineで検索設定だけをON→OFF→ON保存する恒久回帰を追加して実行中。現時点で辞典側の製品コード追加変更はしていない。
- 元の「表示OFF後＞が残る」症状について、type20の明示refresh前にKey snapshotへ古い辞典flagが残る可能性を診断coderへ追加確認依頼。Engineは表示disabled時にavailability queryを発行しないため、初回実測だけで元症状解消を断定しない。結果待ち。用例のみ差分は保持。
- 利用者が「辞典側対応して」と依頼。まず既存LEの検索ON/OFF反映を隔離実測し、必要な制御を親RED→free coderで実装する。表示ON・検索OFFでは用例だけ、検索ONで辞典マーク／タブを復帰できる独立性を確認する。GUI側の強制連動は変更しない。用例のみの検証済み差分は保持。
- 診断専用coderへ、表示auto固定・検索ON/OFFの独立fresh storeと通常workerでmetadata／本文結果を比較するよう委譲（`ses_e96fa19b7ffeIlQjoY6AXWqycq`）。ON側の辞典検出成功・設定読み戻し・入力状態不変を必須とし、両側0件／Errorは判定保留。実装は親REDができるまで行わない。逆解析は委譲対象外。
- ホスト `/tmp` は残約22MB。既存証跡の清掃や別pathへの大容量コピーは行わず、ビルド・隔離runtimeはDockerの独立tmpfs、小さい新規log／FINDINGSだけ管理外へ出す。容量不足で進めない場合は停止して利用者へ必要操作を伝える。ホストGUI／実ホーム設定／install／push／commitは未実施。

## 2026-10-23 無効設定時の候補マーク残留（最優先・修正中）

- 限定再確認が完了し、初回結論を訂正（同成果directoryの `REVIEW.md` を優先）。検索設定からcoreの検索状態を経由して既存availabilityを抑止する経路が静的に見つかった。「反映されない／getter必須」は撤回・保留。connectorの実LE直結経路でprofile値がそのfieldへ渡るかは未実測。次の判断には、表示ON固定・検索ON/OFFだけを変えた独立fresh store比較が必要（network none・製品ro・既存runner、ON側の辞典検出成功も必須）。追加試験は未実施、容量不足下の大容量出力や清掃も行わない。用例のみ修正は検証済みで保持し、辞典制御実装を先行しない。
- 電子辞典設定の初回解析結果が到着（`/tmp/opencode/atok-electronic-search-setting-20261023-01/FINDINGS.md`）。正確なkeyは `[辞書引き] 検索`、ラベルはする／しない。profitem/schemaと保存・再読の実測は過去の包括調査に含まれていた。GUI連動・消費側は今回新規。表示／遅延と別sectionのため取得するなら別Getになる。schema既定はするだが、既存fresh store Getは空で、ordinary role Get／実際の空値表示は未確認。
- 初回報告の「検索OFFがavailabilityに反映されない／追加getter必須」は親レビューで確度留保。報告自身がcore初期化の `tag_DRMIFDATA_EX+0x1ec` で検索状態を無効化する経路と、当該fieldと設定keyの対応未確定を記載しているため、間接反映の可能性が未排除。disassemblerへ既存の小さい証跡だけで結論確度を再確認依頼、追加実装は先行しない。`/tmp`容量不足の報告があり、大容量dump・清掃・実LE追加実行は依頼していない。
- 用例 `▶` のみの修正について親独立検証完了: sanitizerなしDebug全体 **79/79 PASS・136.57秒**（`/tmp/opencode/atok-homonym-marker-parent-debug-ctest-02.log`）、ASan/UBSan・LSan関連 **7/7 PASS・38.34秒**（`/tmp/opencode/atok-homonym-marker-parent-asan-ctest-02.log`）。無効時の用例マーク抑止、手動復帰、既存注釈／辞典マーク維持、設定取得失敗時の既存動作を確認。実GUI未確認・未commit／install／push。電子辞典設定の解析は引き続きdisassemblerの結果待ち。
- 用例のみ抑止の実装が到着。LookupListで確定Disabled時だけ `▶` を抑止し、`＞` はmetadataのbit1に従う。取得完了時の既存候補再描画もfocus／stateガード付きで追加。coderのsanitizer有効CTestは78/79、唯一の失敗は親testが取得失敗（Failed）でもdisabled期待を要求していた不整合。親が `cycle==1 && !probeFailure` のときだけ `▶` 非表示を期待するよう訂正した。取得失敗時のマークpolicyを変更しないという今回の範囲に合わせるためであり、disabled成功の検査は維持。親のクリーンDebug全体／関連ASan・UBSan検証を実行中。未commit／install／push。
- 最新の利用者指示で範囲を限定: coderは用例 `▶` だけをウインドウ表示OFF時に抑止し、`＞` は既存metadataによる付加を維持する。電子辞典検索設定の取得・検索制御は別調査待ち。親も回帰期待をdisabled時 `ordinary-short-comment ＞`、manual時 `ordinary-short-comment ▶＞` に変更し、両マーク一括抑止を通さないようにした。
- 電子辞典検索ON/OFFの確定解析は既存docsと管理外FINDINGS検索で未発見（表示／遅延の2key解析は既存）。disassemblerへ既存成果確認と対象設定だけの解析をバックグラウンド委譲済み。正確なsection/key/値、GUI連動、metadata／検索への反映を調べ、既存解析と未解析を区別して報告する。製品逆解析を親やcoderが代行せず、調査成果は管理外unique pathへ保存する。
- 利用者訂正を最優先: GUIでの強制連動は設定画面側の責務。マークは `▶` をウインドウ表示設定、`＞` を「電子辞典を検索する」にそれぞれ連動させる想定で調査する。「表示する＋電子辞典検索OFF（用例だけ表示）」の独立経路を落とさない。親の両マーク一括mode制御という初期方針は不十分で、coderへ実装確定を止めて既存metadata／設定取得経路の静的確認を依頼した。既存REDだけでは独立性を証明していない。キーを推測して取得項目を追加しない。
- `7a68aae` 後の利用者確認: 「同音語用例・電子辞典ウインドウを表示: しない」は純正GUIの電子辞典検索tab「電子辞典を検索する」とも連動して無効になる。これは利用者の観測として記録し、今回connector側で連動自体を変更しない。
- 自動→無効で詳細窓は停止するが、候補の `▶`・`＞` が残る。LookupListがmodeに関係なくsnapshotのdetailFlagsを注釈へ付加していることを親が確認。親は無効時に元注釈だけを保持し、手動へ戻すとマークが復帰するREDを追加、Dockerの2回帰が失敗（`/tmp/opencode/atok-disabled-markers-red-01.log`、build成功）。free coderへ最小修正を委譲中。Unknown／Failedなどの既存policyやworker metadataは今回変更しない。
- 設定画面の再表示不能は利用者が今回は遭遇していない。再現なしと解消確認を区別する。ホストGUI・設定をエージェントから操作せず、修正後も実GUI受入は利用者が行う。今回追加のcommit／push／installは未実施。

## 2026-10-23 診断拡充の最終レビュー（以下の途中記録より優先）

- 親の独立最終検証も完了。Debug CTest **79/79・137.39秒**、Python **222件（2 skip）・38.596秒**、ASan/UBSan・LSan保存回帰 **5/5・32.98秒** が成功。証跡は `/tmp/opencode/atok-settings-diagnostics-parent-final-ctest-02.log`、`atok-settings-diagnostics-parent-python-02.log`、`atok-settings-diagnostics-parent-asan-ctest-02.log`。本項の保存後queue修正・診断・回帰・文書を利用者依頼に基づき一括コミット対象とした。未導入・未pushで、GUI再起動不能の解消確認は引き続き利用者の手動試験待ち。
- free coderの実装が完了。保存後queue競合の修正、固定 `component=settings` 診断、collectorの厳格な許可表、保存5回帰を一括コミットする利用者承認あり。内部helperは `completeDetailReadback` に改名し退役API guardとの衝突を回避。query_doneは解析1回・完了後flags・実request IDを記録し、enqueue成功前のok出力を廃止。
- coderの最終Docker試験はPython222件（2 skip）、Debug CTest79/79、ASan/UBSan保存5/5が成功。コマンドと証跡は `/tmp/opencode/atok-settings-diagnostics-final-20261023-01/FINDINGS.md`。親の独立最終試験を実行中。実GUI起動不能の解消は未確認であり、コンテナ試験を実GUI受入と扱わない。
- `docs/electronic-detail-report.md` に新診断・flagsと利用者による再採取手順を記載。設定値・mode値・入力・本文・path・生エラー文字列は記録しない。既存の `D AGENTS.md` と `docs/.gui-trial.md.swp` はコミット対象外。push／install／ホスト設定変更は行わない。

## 2026-10-23 診断拡充と修正の一括コミット依頼

- 3連続失敗でcoderを停止して親レビュー。残る26abortはASan/PIEではなく、ホストbuild dirの775権限／所有者がhelperのsafeExecutable親directory検査に抵触していた。親が同一ASan binaryを危険path mountで実行するとunsafe拒否、container内700 dirへのコピーでPASSを実測（`/tmp/opencode/atok-settings-review-{unsafe,safe}-path-01.log`）。安全検査は変更せず、コンテナ内private buildへ戻す。ホストの既存build証跡はchmod／削除しない。
- 差分レビューでquery_doneが完了前のpending状態・request0を出す問題も検出。親追加RED `/tmp/opencode/atok-settings-review-completion-red-01.log` に基づき、完了後flagsと実request ID、parse一度のみ、queued成功前okを出さない診断へ修正するよう指示して再開。未使用queryDoneReason引数も整理する。最終commitは再検証後。

- 利用者追加方針: 同じ目的の回帰試験が3回連続で失敗したらcoderの修正反復を止め、親が差分・直近3回のログ・実行command・失敗箇所・テスト前提をレビューする。ビルド失敗／実行失敗／環境不備を区別し、期待値を弱めて通さない。稼働中coderへ伝達済み。親レビュー後に修正方針を明示して再開する。

- 利用者が診断ツール拡充を依頼し、完了後は保存後queue修正と合わせてコミットするよう承認。commitは親が最終検証後に行い、push／installは承認対象外。
- 固定の `component=settings` イベントでsave callback、refresh、probe/query開始・完了、設定GUI起動要求／拒否、client failureを追跡する。bool／整数の待機・focus・世代等だけを収集し、設定ラベルやmode値、本文、入力、path、生エラー文字列は収集しない。
- 親はcollectorの厳格schema／プライバシー回帰と実Engineの保存・probe・queryイベント出力回帰を追加。両方Docker build／実行でイベント不足RED（`/tmp/opencode/atok-settings-diagnostics-{collector,engine}-red-01.log`）。free coderへ実装と関連回帰・説明更新を委譲中。既存queue修正・collector settings_changed・親の全test/docs変更を保持。

## 2026-10-23 3モード連動の実GUI不具合報告（最優先・調査中）

- collectorの採取漏れは固定enum `settings_changed` 1件の追加だけで修正済み。親独立Dockerのreport／report_commit関連5tests PASS（`/tmp/opencode/atok-detail-settings-report-parent-green-01.log`）。設定値・path・生ログの収集は増やしていない。queue競合修正と合わせて未コミット・未導入。既存の収集済みreportから欠落行を復元することはできない。

- queue修正後の親独立Debug全体CTestは79/79 PASS・136.95秒（`/tmp/opencode/atok-detail-save-parent-final-ctest-01.log`）、保存5回帰のASan/UBSan・LSanは5/5 PASS・33.29秒（`/tmp/opencode/atok-detail-save-parent-asan-ctest-01.log`）。連続保存／inactive／次キー先行／取得エラー後の入力と再接続／遅いDestroyを検証。これは実GUIの設定画面起動不能の解消確認ではなく、診断採取漏れのcoder修正は引き続き結果待ち。未commit／install／push。

- 再現済みの原因: idle probeのDONE時、GUI Destroy等がqueueに残るだけで `client_.busy()` により設定getterを破棄していた。coder最小修正はfocus喪失検査を維持しbusyによる破棄だけを除去、queue末尾へgetterを予約しreadbackまでdeferred keysを保持。親の保存後active/inactive2回帰はcoderのsanitizer試験でPASS報告。
- 親は追加で次キー先行（getterを200ms遅延しreadback追越し禁止）、probe/getterエラー後の通常入力・GUI再接続、遅いGUI Destroyの3ケースを追加。全体Debugと保存回帰ASan/UBSanをDockerで独立再実行中。設定画面起動不能・自動→手動でも自動の全症状が解消したとはまだ主張しない。
- collectorの `settings_changed` 採取漏れも親REDで確認し、固定enum1件のみを追加する最小修正を別coderへ委譲。設定値・path・生ログを収集する変更はしない。未コミット・未導入。

- 利用者report `origin/report/electric-dict-20261021` の `e8b8aa7` をfetchのみで照合（mergeなし）。978行に辞典prepareエラー5件はあるが、保存callback／設定取得／GUI起動拒否は採取されておらず原因同定不可。collectorが `settings_changed` を許可していないため、その行の欠落はrefresh不発の証拠にならない。report HEAD3b9914fは収集元repoの版で稼働binary証明ではない。詳細はREPORT末尾。親REDの修正はfree coderで継続中。

- 親が同一Engine＋実AuxServiceのGUI socket経由でnative Save2key→MainFinish→Destroy→新入力を連続する恒久回帰 `test_detail_save_engine.cpp` を追加。active caseは手動保存後のEnd表示が来ずRED、inactive→activate caseはPASS（`/tmp/opencode/atok-detail-save-parent-tests-01.log`、build成功）。free coderへこのREDの修正を委譲。GUI cleanup等がqueueに残る際のidle probe再試行／キー解放順を重点確認するが原因確定前に断定しない。
- もう一つの診断は純正GUI送信順・callback・GUI再起動不可を継続調査中。SaveCallback失敗時abortやstyleFinish非完了はコード上の経路候補にとどまり、利用者症状と結び付く実測はまだない。安全検査を推測で緩めない。

- `a18895c` 後、利用者が「自動→するでも自動表示、しない→するでは表示されず、設定画面も開かなくなった」と報告。①の実GUI受入は失敗であり、前項のコンテナ試験成功を実環境成功とは扱わない。ホストの設定・プロセスへエージェントから変更しない。
- free coderへ診断のみ委譲。保存callback・フォーカス復帰・deferredKeys・probe待機と再試行・GUI起動gateを調査。親は同worker／同入力sessionのnative Save→2key getterを5遷移（auto→manual→disabled→manual→auto）検査しPASS、state不変・exit0。証跡 `/tmp/opencode/atok-detail-settings-live-parent-20261023-01/`。これはEngine/AuxService/GUI経路の受入ではなく、その層の問題を除外しない。
- 設定画面起動試行時のFcitxログを利用者へ依頼済み。原因未確定・修正未実装。既存AGENTS削除・swap保持、commit／install／pushなし。

## 2026-10-23 補助窓3モード連動・検証結果

- ①の実装とコンテナ試験を完了。Fcitxの `ShowExampleWindow` を廃止し、ATOKの表示／遅延表示2keyでdisabled・manual・automaticを制御する。空値は自動、取得失敗／不正応答は補助窓のみ停止。保存後・再有効化・context切替で再取得し、古い表示・取得世代を無効化する。READMEのKWin依存・GNOME制限の追記も保持。
- 親独立の全体CTest74/74・104.18秒、ASan/UBSan追加回帰15/15・18.43秒PASS。実LEの限定getter試験も4/4PASS（`/tmp/opencode/atok-detail-settings-worker-get-20261023-01/FINDINGS.md`）。Engineと同一の90-byte/2key要求に対し、独立fresh storeの欠落=(空,空)、無効=(しない,しない)、手動=(する,しない)、自動=(する,する)を実測。各state不変・worker exit0。非defaultのseedは各独立storeへのnative Save/Finishのみ。
- これは実GUI受入ではない。別途Engine＋実workerの辞典試行はfixture期待不一致で完走しておらず、その結果は保持する。利用者手動で同一版bundleのfresh profileを使い、自動1500ms／手動End／無効と、保存後の反映をnative Wayland／XWaylandそれぞれ確認する必要がある。
- ②候補非表示Endは調査完了・未実装。音声も残件。今回の変更は未コミット・未導入・未push。既存 `D AGENTS.md` とswapは保持。

## 2026-10-23 ATOK補助窓3モード連動の着手

- 親独立のクリーンDocker全体CTestは **74/74 PASS・104.18秒**（`/tmp/opencode/atok-detail-settings-parent-final-ctest-01.log`）。正しい `ATOK_SANITIZE=ON` の追加回帰も **15/15 PASS・18.43秒**（`/tmp/opencode/atok-detail-settings-parent-asan-ctest-02.log`）。coder環境の4失敗は親のこの実行では再現せず、除外なしで成功。実LEの3モード読み戻し結果は引き続き待ち、実GUI受入・commit／install／pushは未実施。

- ①初版到着: coder報告のDocker CTest71/71、関連ASan/UBSan13/13はPASS。ただし親レビューで、全存続sessionへのSNAPSHOTのうち別sessionを設定取得失敗扱いする不具合を検出。親のState/AuxGetにsession99通知を混在させるREDが `/tmp/opencode/atok-detail-settings-multisession-red-01.log` で失敗。加えてAsyncClientのcurrent_不存在検査前参照を発見し、DONE直後の余分なreplyをfail closedにする親回帰を追加。まだ最終完了ではない。
- 旧coderがcontext上限で継続不能となり、新しいfree coderへ上記修正、対象session通知必須の維持、実LEの2key getter形状・3モード確認、全体再試験を委譲中。②と音声は未実装のまま。commit／push／installなし。

- ②の調査完了: `/tmp/opencode/atok-end-hidden-window-20261023-01/FINDINGS.md`。nativeの非表示時End対応は既存実測で確認済みだが、connectorのFE／worker／hostの可視性検査とadapterのhide時cache消去が障害。単純なvisible検査撤去では不整合となる。focused・preedit・page／ordinal整合・候補語全文照合と、End後の新規取得・世代検査を組み合わせる設計候補。preedit非空だけで変換中とは認定しない。production経路の非表示end-to-endは未検証。①の完了後にREDとIPC仕様整理から着手する。今回新規の製品実行はなく、既存実測と静的解析による調査。
- 設定欠落時のnative既定は有効・自動相当という解析結果。欠落storeの純正GUI radio描画は未観測。利用者の追加依頼でREADMEに横配置のKWin依存、GNOME/Mutter非対応、LayerShell要件と固定配置fallbackの限界を明記済み。

- 起点HEAD `3b9914f`。利用者が京都のSOUND以外の修正を実環境で確認。今回、①ATOK側の3モード連動を実装し、Fcitxの `ShowExampleWindow` 有効／無効設定は廃止することを依頼。ローマ字／かな入力と同様に取得・保存後再取得へ統合する。未設定時は「する（自動）」を基本とし、取得失敗／不正値とは区別する。
- ②候補窓非表示時のEndはDisassemblerへ並行調査のみ依頼。現在候補の安全な特定・stale cache区別・native準備イベントと認可の整合が主題。結果待ちであり、visible gateだけを取り除く実装はしない。
- 親は `tests/fcitx5/test_detail_engine.cpp` にATOK manual／disabledのsingle-key getter fixtureと、Fcitx option不存在の検査を追加。Dockerの `--atok-manual` は約1.5秒で自動表示されて失敗し、機能REDを確認（`/tmp/opencode/atok-detail-settings-manual-red-01.log`）。free coderに実装と追加回帰を委譲中。実装完了・実GUI受入・commit／install／pushは未実施。既存の `D AGENTS.md` とswapは保持。

## 2026-10-23 京都修正の最終範囲（利用者決定）

- 利用者は音声1件の大容量転送を一旦残件とすることを選択。今回の修正は書式／画像30警告の巻き添え省略解消とSOUND typeの共通構文対応まで。音声の上限・再生は変更せず、京都のSOUND1警告は可視のまま残す。未コミット・未導入。
- Disassembler結果 `/tmp/opencode/atok-koujien-kyoto-20261023-02/FINDINGS.md` により、音声3621は376704bytes・26segmentsで単独128KiB超と確定。SOUND type属性はnativeが値を解釈せず、wire fmtが権威。free coderでMP3限定値制約を撤回し任意type値を許容、未知の他属性／不正bytes／欠落資源の警告は維持。最終全体試験は `atok-kyoto-parent-type-final-ctest-01.log` へ実行中。
- 将来の上限／再生方式は利用者から相談あり。まだ実装依頼・上限変更の承認とは扱わない。広辞苑の観測最大MP3は384576bytes、JPEG226221bytesで512KiB/資源が候補だが、他辞典・全資源の上限保証ではない。worker→addonのIPC上限1MiBに加え、bridge/viewerの256KiB JSON／base64等の上限・合算予算も整合させる必要がある。
- 任意のSOUND type値を許容する最終版の親独立全体CTestは61/61・90.83秒PASS（`/tmp/opencode/atok-kyoto-parent-type-final-ctest-01.log`）。今回の修正は完了、実GUI確認待ち。音声1警告は利用者指定の残件。commit／install／pushなし。

## 2026-10-23 広辞苑「京都」資源一括省略の修正作業中

- 実normal workerの京都Query19 schema2は3回同一・入力不変で本文取得成功、KOUJIEN資源0件。`decoded-resource-cap` により全資源が省略され、EXT30×4／EXT20×1／I1×23／IMG×2の警告。別にSOUND type="MP3"属性も未対応。診断は `/tmp/opencode/atok-koujien-kyoto-20261023-01/FINDINGS.md`。
- 親は超過binaryで無関係のBASE／EXTを捨てないREDを `test_electronic_collection.c` に追加し、C32 `/tmp/opencode/atok-kyoto-parent-style-retention-red-02.log` でresources==2失敗を確認。01のQt imageでは32bitヘッダ不足でbuildできず、RED根拠は02のみ。
- free coderへ安全上限を緩めない分割取得・書式保持を委譲。DisassemblerはSOUND typeのnative意味と個別資源サイズを別途調査中。警告の非表示化・上限拡大retryは行わない。実装・試験・実GUIは未完了、commit／install／pushなし。
- 続報: free coderのbatch最大8キー・同一128KiB capの分割取得実装が到着。query-wide64回・合算96KiB予算を維持。親の実取得 `/tmp/opencode/atok-kyoto-parent-capture-20261023-01/capture/query.json` は3回一致・入力不変でKOUJIEN10資源を取得、SOUND3621は未添付。実資源Qt再描画と親独立試験を実行中。coderが役割を誤解し再帰委譲で停止した初回は未実装、その後coder本人へ委譲済みと明確化して実装再開した。
- 親独立検証: Qt有効Debug CTest61/61・90.62秒（`/tmp/opencode/atok-kyoto-parent-batch-ctest-01.log`）、full readonly C32（`atok-kyoto-parent-readonly-c32-01.log`）、collection C32／ASan・UBSan・LSan（`atok-kyoto-parent-collection-{c32,asan}-01.log`）PASS。実資源再描画・SOUND解析は引き続き結果待ち。
- 実資源Qt再描画 `/tmp/opencode/atok-kyoto-batched-render-20261023-01/FINDINGS.md` で京都のEXT/I/IMG警告30件が解消、リンク19件・画像2件、他3タブ警告0を確認。SOUND1件は残る。親RED後free coderが観測済みtype="MP3"を受理する最小修正を追加、資源欠落／不正bytes／未知属性の警告を維持。親の最終全体試験を再実行中、個別音声資源サイズのDisassembler解析待ちで全警告解消とはしない。
- SOUND type修正後の親最終全体CTestは61/61・90.24秒PASS（`/tmp/opencode/atok-kyoto-parent-final-ctest-01.log`）。未コミット・未導入、Disassemblerの音声資源解析は継続中。

## 2026-10-23 ATOK補助窓3値設定の取得方法調査

- Disassemblerの成果物はGit外 `/tmp/opencode/atok-douon-window-setting-20261023-01/FINDINGS.md`。`[入力・変換] 同音語用例の表示`／`同音語用例の遅延表示` の2つのラベル値で、しない=(しない,しない)、する=(する,しない)、する（自動）=(する,する)。解説表示は別設定。
- 既存のBasicAux index4 GetProperty `0x04200003`（idle通常roleまたはnative GUI role）を利用できる見込み。既存matrixは各keyの保存・再読・worker再起動後の保持を確認しているが、3値組合せの動的試験・欠落値のGUI既定・実入力への効果は未確認。今回の解析では製品実行なし。設定連動の実装はまだ行っていない。
- 利用者は `ebfd576` のEnd即時表示修正を実環境で確認済み。新たな依頼の広辞苑「京都」Unsupported多発を、free coderで実本文・資源の取得から調査中。既存D AGENTS.md・swapは維持する。

## 2026-10-23 詳細窓の初回表示前Endを即時表示要求へ

- 候補窓が表示中で、選択候補のmetadataに用例または電子辞典がある場合、初回表示前のEndで既存の詳細取得を即時化する。進行中のEnsureは完了を待ち、その後も1500msへ戻さない。表示済みEndは従来どおり次タブへ進む。
- Endのpress/release転送、通常の自動初回1500ms、候補／世代／lifecycle stale guardを維持。候補窓非表示時の挙動、ATOK 3値設定との連動、音声は対象外。
- Docker Debug full CTestは50/50 PASS（`/tmp/opencode/atok-end-immediate-final-ctest.log`）。同音語のみ・辞典＋同音語の初回End即時回帰を含む。実Wayland／KWin／XWayland GUIは未確認。
- 親の独立再buildではQt viewerを有効化し61/61・90.01秒PASS（`/tmp/opencode/atok-end-parent-final-ctest-01.log`）。Ensureを250ms遅延させた間のEnd再押下で、Ensure／本文／辞典要求が各1回であることと初回next未送信も確認。ATOK表示設定の取得方法はDisassemblerが調査中で、設定連動は未実装。
- commit／install／pushなし。作業開始時からの `D AGENTS.md` と `docs/.gui-trial.md.swp` は維持。

## 2026-10-23 英和tailのA警告（修正・実本文比較完了、実GUI未確認）

- 実本文確認完了: free版coderのコンテキスト上限で新規セッションへ引き継いだ後、GENIUSEJのtailに空白を含む6つのA参照があると確認。現在ソースを親が再buildして保存済み実本文に適用し、内部リンク10件・Aおよび閉じAの警告0を確認（`/tmp/opencode/atok-tail-parent-actual-render-20261023-02.log`）。本文全体にはIMG1件・SOUND4件の警告が残り、全警告解消ではない。本文取得probeは状態不変・readonly書込0を記録した後、終了時dlcloseで異常終了しており、公開worker経由の検索・実GUI受入は未確認。詳細はREPORT末尾。未コミット・未導入。
- 続報: 内部検索語のASCII空白をmodel／viewer／bridge／engine／protocol／workerの全経路で保持する修正済み。親独立の全体CTestは64/64・91.30秒（`/tmp/opencode/atok-tail-parent-ctest-final-20261023-01.log`）、full readonly C32・collection ASan/UBSan・LSan・Python220件2skipもPASS。親通常workerは `/tmp/opencode/atok-tail-parent-worker-20261023-01/atok-worker`。実tailの本文照合は継続中で、報告された警告の解消はまだ未確認。未コミット・未導入。
- 起点は追加辞典対応をコミット済みの `b54f827`。利用者がGENIUSEJのtailでA警告を報告。実本文の取得・照合はfree版coderで進行中。既存のAGENTS削除・swapは維持する。
- 親の合成回帰で、辞典内Aの英語複合語と末尾ASCII空白をURL同様に拒否することを再現。model修正後の親ASan/UBSan・LSanはPASS（`/tmp/opencode/atok-tail-parent-model-asan-20261023-01.log`）。Qtのクリック経路にも同じ拒否が残り、恒久fixtureでREDとなったためviewer修正を同じfree版coderへ委譲中。実tailの警告解消と合成試験の成功は区別する。
- 音声再生は実現見込みを説明したのみで、今回の実装対象には含めない。現状は検証済みMP3／WAVの表示まで。Qt開発イメージにはQt6Multimediaがなく、再生対応時にはDocker依存追加・明示クリックの再生設計・実デスクトップ手動確認が必要。ホストへの導入・設定変更・音声アクセスは行っていない。

## 2026-10-23 追加辞典の書式終端・タブ設定順（自動試験完了、未コミット）

- 最終更新: 以下の途中記録より本項を優先。SOUND source収集漏れ、ID3付きMP3／WAVの音声表示、px・空値・BASE単位flag継承、IMG type／fold配置は修正済み。最終workerは `/tmp/opencode/atok-extra-responses-20261023-01/parent-sound-worker-01/atok-worker`。親full readonly C32・collection ASan/UBSan・LSan・Python220件2skip（20.534秒）PASS。最終Qt `parent-real-values-fold-final-03.log` は津／花各6辞典の全タブ警告0、日国の326×300図版、新明解の音声indicatorを確認。追加5辞典全256 EXT＋BASE／Iの定義を使った合成描画も警告0。英和の実headword本文と実Wayland／XWayland受入は未確認。turn=true・純正の細かな図版margin・音声再生は未対応／未確定として残す。コピー禁止と未知タグ警告は維持し、commit／push／導入は未実施。最終全体CTest `parent-fold-unit-ctest-final-01.log` は64/64・90.99秒PASS。既存井筒図版の再描画も `parent-igeta-regression-final-03.log` でPASS。
- 続報: 追加辞典のpx／空値／BASE継承とID3付きMP3・WAVの音声表示をmodelへ実装。音声再生・外部コマンド起動は追加しない。未知属性・不正値の警告、画像copycontrolは維持。新native_values／sound fixtureを含む `parent-values-sound-ctest-01.log` は64/64・90.68秒、5つのモデルfixtureの親ASan/UBSan・LSanもPASS。workerのSOUND source収集漏れの修正・実辞書最終描画は進行中。mixed-frame疑惑はprobe抽出ファイルの別path試験による上書きと判明し、production codecの変更は不要。裸font-sizeをptとした過去の描画説明は撤回し、単位flagの継承条件を追加解析中。詳細はREPORT末尾。
- `6ec7798` 後の追修正。MYPAEDIAの正常なBASE定義末尾 `>` を拒否する問題をBASE／EXT／I1〜I3で修正。styleの許可表・未知タグ警告は維持する。親の実LE＋最新Qt描画で「津」の4辞典を確認し、MYPAEDIAは20pt・警告0。
- タブ順は一時的なLE通知順ではなく、現storeの保存済み日本語・英語各30枠の数値順に一意のbasenameで対応付ける。同名basenameの異なるpathは曖昧として未対応付け、未登録辞典はLE順で末尾へ。設定不正／読取不能時はLE順へ戻る。設定によるprovider有効化はせず、本文IDとリンクpath対応も同じ順序へそろえる。
- 親独立worker `/tmp/opencode/atok-mypaedia-order-20261023-01/parent-order-worker-01/atok-worker`。`parent-order-green-01/` は「津」8回連続で単漢字→駅名→広辞苑→MYPAEDIA、入力不変をPASS。`parent-order-navigation-green-02/` は2回収集後の駅名リンクが同じID・辞典へ解決してPASS。同応答の最新Qt描画も4辞典警告0。
- `parent-order-backend-01.log` はfull readonly C32、新しい数値slot／重複／Unicode／不正設定／権限拒否fixture、ASan/UBSan・LSan、Python220件2skipをPASS。collection sanitizerも `parent-order-collection-asan-01.log` でPASS。最新全体CTestは62/62・89.88秒（`parent-order-ctest-01.log`）。
- SINMEIKAI／GENIUSJE／NIKKOKU／GENIUSEJのEXT・SOUNDはdisassemblerで解析中。全辞典対応完了とはしない。実Wayland／XWayland確認・ホスト導入・commit/pushは未実施。製品資産・本文・設定はGit外、既存AGENTS削除・swapは維持。詳細はREPORT末尾。

## 2026-10-23 先頭以外の候補で電子辞典本文が出ない問題

- マークアップ対応は `44767f8` でコミット済み。利用者は図版表示を確認したが、柘・大勝・大正の本文欠落を報告。これらは誤マークではなく、hostのrawdic認可がordinal=1固定で、書式付きschema2だけ失敗する不具合だった。
- `src/host/le_host.c` の認可へ現在ordinalを渡す最小修正と、`test_rawdic_host.c` のordinal3／次ページ14・不正状態拒否の回帰を追加。期待ordinal、focus／page、readonly、応答照合の安全検査は維持。今回の追修正は未コミット・未導入・未push。
- 親の独立workerは `/tmp/opencode/atok-markup-20261022-01/parent-marker-worker-20261023-01/atok-worker`。`parent-marker-backend-20261023-01.log` はfull readonly C32、host ASan/UBSan・LSan、Python220件2skipをPASS。`parent-marker-fixed-{tsuge,win,era,tsu,target}-20261023-01/` は実LEでschema2→1→2の本文一致・入力不変と、隔離Qtの全タブ描画・警告0をPASS。大正の駅名本文649 UTF-16 units・赤字16ptを確認。実Wayland／XWaylandの確認は利用者手動で別途必要。詳細はREPORT末尾。
- 最終全体CTest `parent-marker-ctest-20261023-01.log` は62/62・90.84秒PASS。

## 2026-10-22 辞典マークアップの共通描画（作業中・未コミット）

2026-10-23更新: 以下の途中記録よりこの更新を優先。共通書式・画像・図版・表・KWIC・DLU字下げは実装済み。最終レビューのreply解放中COMMIT漏れもcoder修正済みで、親 `parent-cleanup-backend-20261023-01.log` のfull C32／64bit ASan・UBSan・LSan／Python220件2skipがPASS。修正後workerは `parent-worker-cleanup-20261023-01/atok-worker`。実LE再試験 `parent-cleanup-real-{tsu,igeta}-20261023-01/` とQt再描画もPASS（48pt、赤字16pt、514×158図版、対象警告0）。最新全体CTest `parent-cleanup-ctest-20261023-01.log` は62/62・91.24秒PASS。fold/turn/vsourceの視覚効果など未確定項目は解析レポート参照。未知タグ警告は維持し、実デスクトップ受入・導入・commit/pushは未実施。

- 利用者の `img/駅名.png`・`単漢字.png`・`広辞苑.png`・`広辞苑_現状実装.png` が起点。辞書名別の例外ではなく、LEの書式定義・埋め込み資源を読み共通描画する。**デバッグ中の未対応警告は残す**。先行の警告抑制案は利用者指示で撤回済み。
- HEADは `9da1318` のまま。codec・host・worker・protocol・bridge・model・viewerと回帰試験に未コミット変更あり。既存 `D AGENTS.md`／swapは今回対象外。製品本文・画像・参考画像・同梱sourceはGitに入れない。
- 解析は `.../atok-markup-20261022-01/analysis-{01,02-rawdic,03-layout}/FINDINGS.md`。rawdic要求は **type/keyの2整数組**、応答seqは0固定、CMWは15bit/unitの非圧縮搬送符号。前段の3整数組・16bit長さ式は誤りとしてREPORTで訂正。EXTの意味は辞書内の定義で異なり、番号別の太字／色hardcodeは不可。
- schema2の本文／検索応答へ、pathを公開せずentry単位の書式・画像を添付する。schema1は保持。hostはindex1の固定rawdic読み取りfamilyだけを検証後に通し、workerはコピー済みmetadata path・応答相関・状態不変・FOP書込拒否を検査する。codecのlimitは破損と区別し、上限を広げる再decodeはしない。bridgeはframe超過時、本文／styleを保持しbinary添付だけ省略。欠落はviewerの代替文字＋可視警告で分かる。
- 親の実LE＋隔離Qt確認で津の駅名赤字16pt、単漢字48pt、広辞苑の埋め込みGIFが描画できた。`parent-real-tsu-04/`・`parent-real-igeta-02/` のresult／render-result／tab画像。井桁→井筒の図版は `parent-real-igeta-navigation-04/` でGIF8493 bytes取得まで成功、copycontrol属性の描画・clipboard制御を実装中。これを図版表示完了とはしない。
- copycontrol・表／入れ子表・HR・SOUND icon・KWIC（表示本文とコピーsubst）・EXT状態（openでOR、closeでBASE）は実装・対象fixtureで確認中。親がKWICのblock終端／EOF／同一表示文字の別subst／本文と内部markerの衝突もRED化し修正した。backendの合成EXT定義／signed画像ID収集は親C32・ASan確認済み。最後のindent換算と表セル内のローカルstyle文脈を修正してから全体最終試験へ進む（model fileの同時編集はしない）。
- **indent訂正**: `analysis-04-indent/FINDINGS.md` により「裸整数=u16なのでpx」は誤りと確定。native消費側はDLU値にGetDialogBaseUnits().LOWORDを乗じ、このX11版は定数8。従ってI1=2→16px、I2=4→32px、I3=6→48px。未定義時は32/64/96px、多ビット同時は0px。親RED `test_detail_indent.cpp` はこの換算・全行margin・多重scopeを検証する。n<=256はnative由来ではなく、正の257等も有効。以前のREPORT中のpx直用は時点別記録で、後段の訂正を優先する。
- artifact rootは `/tmp/opencode/atok-markup-20261022-01/`。tmp満杯に対し完了済analysis02を `investigation/evidence/atok-markup-20261022-01/` へ移動、元pathはsymlink維持。親persistent Qt buildは同evidence配下 `parent-build-03/`。既存試験は前段57/57・Python220件2skip PASSだが、その後の新layout/copycontrol REDはまだ未解決。最新の親backend full C32は `parent-readonly-rich-04.log`、collection／host／codec ASan・UBSan・LSanは `parent-rich-backend-asan-04.log` がPASS。実Wayland／XWayland受入・ホスト導入・commit/pushは未実施。

## 2026-10-22 追加電子辞典の汎用読み取り修正（広辞苑・隔離GUI成功）

- `KOUJIEN.DRT` の「広辞苑 第六版」をprivate Xvfbの「電子辞典検索→ファイルから追加」で登録し、日本語／英語の有効化、保存、設定画面の再表示とON読み戻し、井桁の本文636 UTF-16 units取得を親独立確認。入力不変・製品3資産hash不変。最新証跡は `/tmp/opencode/atok-koujien-fix-20261022-01/parent-gui-final-05/`（04もPASS）。最終workerは `parent-worker-final-02/atok-worker`、sha256 `dd871a7e1a2173c134275751a8dff68d4f32936bb7724810c4039c641fa355d9`。実Wayland／XWaylandでの利用者受入やホスト導入とは区別する。
- DRTタイトル復元は固定directory・ASCII・拡張子の許可表を廃し、LE登録の絶対UTF-16 pathを逐語で安全に読み、header内容を検証する。設定読み戻しもfilenameを表示用の不透明dataとして保持。実section/keyで補正し、要求token・固定23-key・辞典番号30・補正配列60件への依存を除去。形式・サイズ・応答section/key/token照合・write認可は維持する。
- `0x04200003` getter family全体をFOP書き込み拒否scope内で実行し、reply解放中の書込試行もfail closed。05/06の既存scopeとSave familyの別認可は維持。GetValues全体を読み取りとはみなさない。親のscope／opaque token／100辞典／Unicode・path・長値／key順序変更／不正応答・値のREDをcoderでGREEN化。疎な所有配列の解放漏れも親LSan REDから修正した。
- 最終段の親CTest `parent-ctest-final-03.log` は53/53・89.78秒、Python `parent-python-current-04.log` は220件・2skip・24.405秒。必須field／件数一致の境界REDも修正後、親 `parent-envelope-final-02.log` の最終worker build・full C32・scope／readback ASan/UBSan・LSanがPASS。タイトルreaderのprivate fixtureも親 `parent-title-reader-final-asan.log` でPASS。詳細な時系列はREPORT末尾。
- **調査上の訂正**: 外部GUI harnessの再表示判定が誤ったdict keyを参照し、XID再利用も拒否していた。先行試行の「製品clientが表示前で停止」という推定は撤回。別コピーで新CREATE session＋map確認へ修正し、親が再表示画面を確認した。worker切断もproxyの120秒deadlineによるもので、製品の停止原因ではない。旧証跡は書き換えず、`analysis-reopen-02/FINDINGS.md` とREPORTへ訂正を記録。
- 作業開始時からの `D AGENTS.md` と `docs/.gui-trial.md.swp` は無関係なので保持・stageしない。製品資産・同梱source・画像・生設定はすべてGit外。元storeと過去証跡は上書きしない。

## 2026-10-22 リンク・異体字・CONTENTS・タブ名修正（親独立GREEN、実GUI確認待ち）

- 電子辞典の内部 `A` を固定検索21／応答109でたどれる。単漢字情報の異体字も同じ経路で、通常の同音語グループや不透明IDを操作しない。hrefの末尾U+3000は逐語保存。複数レコードのCONTENTSを構造表示し、選択タブの正式名に窓内見出しとOSタイトルが追従する。外部URLは明示クリック時の検証済みHTTP(S)だけ許可し、自動資源取得は引き続き禁止。
- 安定IDは初期metadata全pathを全文照合し、公開済みsource maskを別管理。未知pathへのID再割当て、未公開source、disabled provider、入力状態変化、古いordinal、未更新revision、見出しエコー不一致を拒否する。Viewerはタブ別描画revisionとrequestToken、Engineは表示identity／transaction ticketと現在状態を検査し、古い結果で上書き・再表示しない。missを非モーダル表示し、cancel／4秒timeoutで待機だけ解除する。Qtをaddonへリンクする追加依存はない。
- 親独立Docker最終: `/tmp/opencode/atok-detail-links-20261022-01/parent-ctest-final-53.log` は53/53・88.35秒、`parent-python-final.log` は220件・2 skip・25.759秒。`parent-readonly-c32.log` はfull readonly C32、`parent-adapter-first.log` はadapter C32／ASanとhomonym layout、`parent-{renderer,collection,protocol,parser}-asan.log` は変更箇所のASan/UBSan（既定LSan）がPASS。新しいreverse JSON parserの小数丸め・不正Unicode・重複キー・過大object/treeのREDもcoder修正後にGREEN。
- 親通常workerは `parent-worker-normal/atok-worker`（sha256 `5851e5d319734bef32084729c4731f6b36495ee0b1bfc8a62c6bcae640a3119b`）。実LE run rootは `/tmp/opencode/atok-sai-report-20261022-01/`。`navigation-final-{station,variant}-20261022-01/`、`navigation-repeat-{station,variant}-20261022-01/`、`navigation-miss-recovery-{station,variant}-20261022-01/` が駅名／斎→齋の多段・同語連続・miss後の再参照・入力不変をPASS。`navigation-regression-sai-20261022-01/` は57候補（43本文あり、14空、later-page 37本文）、`navigation-homonym-{taishou,dai}-20261022-01/` は従来group回帰もPASS。すべてnetwork none・製品ro・fresh store・実ホーム非接続。
- 実GUIは利用者の手動確認待ち。手順は `docs/detail-window-desktop-test.md` の「電子辞典リンク・異体字・CONTENTS・選択タブ名」。コンテナ試験を実Wayland／XWaylandの入力成功とは扱わず、host導入・設定変更・pushはしていない。既存 `D AGENTS.md` と `docs/.gui-trial.md.swp` は保持する。以下の作業途中記録は経緯であり、この最終節が優先する。

## 2026-10-22 リンク・異体字・CONTENTS修正の経緯（完了前の記録）

- 起点HEADは`08e4f31`。前回の本文修正は利用者が表示成功を確認済み。今回の未コミット変更は選択タブ名へのOSタイトル／窓内見出し追従、明示クリックの外部リンク、CONTENTS構造表示、電子辞典内参照。既存の `D AGENTS.md` と `docs/.gui-trial.md.swp` は変更しない。
- 直列disassembler解析は2段とも完了。管理外 `/tmp/opencode/atok-detail-links-20261022-01/analysis-{electronic,variants}/FINDINGS.md`。異体字は同音語IDではなく単漢字情報本文内の `EXT02 > KWIC > A`。駅名・異体字とも固定type 2検索で、hrefは末尾U+3000の有無を含め逐語保存する。実LEはmetadata／bodyを更新し、別辞典への解決、多段参照、空本文missを返す。通知間のslot番号は安定しないため全文pathを使う。
- 新IPCは21／109。要求はschema 1・現在ordinal・source `electronic:N`・語1..256 UTF-16単位。応答はschema 1・ordinal・headword・id/name/body。missはheadwordのみ非空で後ろ3項目が空。GET_DETAILのschema 1/2は変えず、通常の同音語はliteralのまま。詳細は `docs/ipc-v1.md`、逆方向viewer actionは `docs/detail-viewer-protocol.md`。
- CONTENTS-onlyのrenderer 2試験は `contents-only-green.log`、親ASan/UBSanは `parent-renderer-asan.log` がPASS。親の既存adapter C32／ASan・homonym layoutは `parent-adapter-first.log`、Python 220件・2 skipは `parent-python-resume-first.log` がPASS。これらは最終統合版full suiteの代わりではない。
- backend初版はcoderが実装し、親の隔離実LE駅名2段参照は `/tmp/opencode/atok-sai-report-20261022-01/navigation-green-station-20261022-01/result.log` でPASS。variant側の同suffix初回FAILはcheckerのfirst-page限定探索で検索21未到達だったため、親がpage走査へ訂正済み。旧worker REDは同rootの `navigation-red-20261022-01/`。未知pathによるID上書きと未公開sourceの受理を親レビューで検出し、追加REDによるguard修正をcoderへ委譲中。backend buildはartifact rootの `backend-build/worker-build/atok-worker`。
- viewer／bridge／Engineは別coderが統合中。親REDは `test_detail_dictionary_tabs.cpp` のnavigation結果・同一タブ更新後の古いhandle拒否・他タブ継続・miss表示・hidden/stale拒否、および `test_detail_engine --navigation`／`--navigation-stale`（CMake登録済み）。後者は逆方向frameの分割、古いordinalの拒否、Unicode＋U+3000のUTF-16保存、入力後の古い109破棄を検査する。
- 次は最終backendを親がビルドし直して実LEの駅名／斎→齋、full readonly C32／sanitizers／CTest／Pythonを独立再実行し、front統合をreviewする。途中のPASSを全体GREENとして扱わない。実GUIは未実施、host導入・設定変更・commit・pushなし。利用者向け手順は `docs/detail-window-desktop-test.md` のリンク・異体字節。
- 続報: backend guard修正は完了。親が `parent-worker-normal/atok-worker` を再ビルド（sha256 `5851e5d319734bef32084729c4731f6b36495ee0b1bfc8a62c6bcae640a3119b`）し、full readonly C32、collection検索fixture／protocolのASan/UBSanがPASS。実LE `navigation-final-{station,variant}-20261022-01/` の2段参照、`navigation-repeat-{station,variant}-20261022-01/` の同語連続検索を含む3段参照、Sai全57候補回帰、対象／代のgroup回帰も親独立PASS（各client／worker 0）。artifact rootとrun rootは上記と同じ。残りはfrontend coderの統合完了・親review・最終CTest／Python。まだ実GUI受入・commit・導入はしていない。

## 2026-10-22 電子辞典queryの無効slot復元修正（親独立GREEN、実GUI確認待ち）

- 利用者報告は「電子辞典マークは表示されるが本文が出ない」。旧workerのfresh-store走査では、齋はordinal 21／page start 18でavailability flagを持ち、Query19は1本文を返したため、**齋そのものの本文欠落は旧workerで再現していない**。別候補ordinal 24/27では本文を1件収集した後、prepare後に無効になったslotのrestoreでE_ENGINEとなり、有効本文を含むreply全体が失われた。ordinal 6ではworker exit 139も再現した。したがってmarker表示不具合とは区別する。
- `dictionary_reply()`はprepare後のselectionとmetadata path identityをsnapshotし、そのpathが現在raw-enabledの場合だけ復元する。旧candidateのmetadata indexをprepare後へ流用せず、無効slotをLEへ再selectしない。enabled slotのrestore、path identity、候補／入力状態のstale guardは維持。
- `tests/unit/test_electronic_collection.c`はprepareで全slotが無効化される場合にselectしないこと、有効本文を収集後に無効slotへrestoreしないことを検証する。disabled空name slotの旧restore期待は更新し、enabled restore coverageを維持。
- 親独立GREEN（artifact root `/tmp/opencode/atok-sai-report-20261022-01/`）: `parent-c32-first.log` のadapter normal/ASan＋readonly C32 suite、`parent-worker-builds-first.log` のnormal/diagnostic 32-bit worker build、`parent-asan.log` の10 fixtures（ASan/UBSan＋default LSan）、CTest 50/50・83.98s（`parent-ctest.log`）、Python 220 tests・2 skips・20.942s（`parent-python.log`）すべてPASS。
- 現行normal production workerの `regression-all-green/result.log` は全57候補PASS（43 markedで本文あり、14 unmarkedはempty、37 later-page bodies、齋本文あり）。`regression-marked-green/result.log` はmarked 43件・57候補走査・37 later-page本文をPASS。TEST-ONLY全name空注入workerの `regression-injected-green/result.log` も同じ全候補でDRT正式名fallbackを含めPASS。各試験でquery前後のinput/comments不変、Endなし、worker exit 0。既存 `homonym-taishou-green/`（group3＋辞典収集後復元＋候補移動）、`homonym-dai-green/`（group2）、`electronic-tsu-green/`（2辞典query再実行）もPASS。旧workerの全候補REDは `regression-all-red-02/`（no-hit ordinal 6でexit 139）、marked-only REDは `regression-marked-red-02/`（ordinal 24/27相当のstage=restore、E_ENGINE 5でvalid body喪失）。これ以前の`*-red`起動失敗は試験client fixtureの接続待ち不備で、製品の失敗とは扱わない。
- `f346f96`由来の利用者変更は親が`ca195a6`へcherry-pick済み。今回のsource hash／import関係と証跡の詳細は `docs/evidence/REPORT.md`末尾。隔離条件は製品read-only／network none／fresh store。実GUIの齋報告を文字どおり再現・受入したとはしない。実Wayland／KWin／XWaylandの手動確認待ち。link／unsupported CONTENTSは変更せずdeferred。host未導入・設定未変更・未push。最終review後に親が修正をcommit予定。既存 `D AGENTS.md` と `docs/.gui-trial.md.swp` を保持。

## 2026-10-22 同音語グループ一括表示の最終検証（親独立GREEN、実GUIのみ保留）

- 対象はbackend／bridge／engineとviewerの同音語グループ表示。GET_DETAIL schema 2の応答は、従来の選択中title/bodyとidentity guardを保ったまま、adapterが所有する同音語cacheの全非空項目をLE順で同一replyへ含める。schema 1の要求・応答shapeは不変で、旧probe向けの `detail_reply()` も従来どおり。
- 選択中候補のguardは「現在のfocused／candidate表示／有効page／序数」と「owned cache内の完全一致」だけを条件とする。ページ範囲によるfilter、重複排除、並べ替え、LE再走査／再選択、追加I/O、candidate comment変更は行わない。語数上限9はadapter配列のlocal capacityであり製品仕様の上限ではなく、54候補すべてを取得する意味でもない。全項目＋selected title/bodyのUTF-16とwire sizeを送信前にpreflightし、非空項目のNULL pointerもinvalidとして部分送信しない。空（length 0）項目だけは従来どおり省略する。
- Engineは常にschema 2を要求し、既存mockのschema 1応答も互換受理する。通常combined表示、dictionary enqueue失敗時fallback、dictionary reply missing／error時fallbackの全経路が同じhomonym groupをBridgeへ渡す。Bridgeは `id=homonym` のdictionaryだけに `sections` を付け、labelは「同音語情報」。電子辞典は従来のATOK markup・選択candidateのみ・最大11タブ・End循環を維持する。
- 親独立GREEN: 実production 32-bit worker（hookなし）で `taishou-green/result.log` が実際の「対象」3項目、`dai-green/result.log` が「代」2項目をschema 2で返し、dictionary 19＋event14復元後の再取得、ensure／Endなしの別グループ候補移動でも全項目順序・入力・comments不変を確認。TEST-ONLYで全辞典notification nameを空にした `/injected-green/result.log` も「代」2項目とheader復元経路でPASS（製品DLL patchなし）。
- 自動回帰: `parent-worker-builds-green.log`（通常／診断32-bit build）、`parent-c32-final.log`（adapter C32 normal／ASanとFULL readonly FOP suite、新group workerを含む）、`parent-asan-final.log`（adapter／homonym_layout／homonym_host／homonym_group_worker／electronic_adapter／diagnostics／collection／availability／empty_host／titleの10 fixture、64-bit ASan/UBSan・既定LSan）、`parent-ctest-green.log`（50/50・83.22秒。Qt viewerの太字見出し・literal escape・`<hr>`・11タブ・End wrap・negative sections、headless Engineのgroup normal／fallback／stale／lifetimeを含む）、`parent-python-green.log`（220件・2 skip・35.440秒）、`viewer-green.log`（viewer単体）がすべてPASS。最初の `parent-c32-green.log` は旧 `test_detail_dispatch.c` がGET_DETAIL schema 2をinvalid扱いしたためFAILしたが、これは意図したnegotiation追加に対する旧テスト側の期待であり、親がschema 2をvalidとして受理し、schema 3をinvalidとして拒否する検査へ訂正後にfull suiteがPASSした。worker fixtureのalias不具合も親が別bufferへ訂正済みで、production不具合ではない。
- 未完了は実desktop GUI確認のみ。実KWin／native Wayland／XWaylandで、利用者が同一版のaddon・worker・viewer・CLIをbundleとして導入し、通常logout/login後に手動確認する。設定OFF/ONだけではworkerは更新されず、`fcitx5 -r` は使わない。host install・設定変更は本作業では行っておらず、親が最終review後にcommit予定。既存 `D AGENTS.md` と `docs/.gui-trial.md.swp` は保持する。links／unsupported CONTENTSは今回は変更せず、後続の修正課題として残す。

## 2026-10-21 同音語グループ一括表示（実装、最終検証は2026-10-22節）

- 実装対象はbackend/bridge/engineのみ。GET_DETAILはschema 2を要求し、workerは選択中候補との既存identity guardを保ったままcache上の全同音語をLE順で返す。schema 1の応答shapeは保持する。Engineは通常combined／辞典取得fallbackの全表示経路へgroupを渡し、Bridgeは1つの「同音語情報」tab内のsectionsとして出す。
- Viewerは別担当の実装で、section見出し太字・区切り線・同一tab内scroll。電子辞典のATOK markupおよびcandidate selection/current electronic candidateは不変。links／unsupported CONTENTSは明示的にdeferし、既存挙動から変更しない。
- 証跡base directoryは `/tmp/opencode/atok-homonym-group-20261021-01/`。実LE IPCの `tests/ipc/check_homonym_group.py` は旧workerでREDとなり、最終版で親がGREENを独立確認した。
- 実desktopのnative Wayland／XWayland受入は未実施。利用者手動確認でLE順・ページ外同音語を含む全section、候補文字列／注釈／確定不変を確認する。commit/push、host install/config/GUI操作はしない。既存 `D AGENTS.md` と `docs/.gui-trial.md.swp` は維持する。

## 2026-10-21 同音語可変行レイアウト修正（親独立GREEN、実desktop native GUIのみ保留）

- `0x88100003` のLE producerは `ints=[5+2T, T+Σnᵢ, command, 0, T, nᵢ..., IDᵢ...]`、stringsは各単語の直後にその語の全行を並べる可変形式。従来の`8+T`整数／`3T`文字列仮定は、`8+T=5+2T`かつ`3T=T+Σnᵢ`となるT=3・全語2行の場合だけ偶然一致する。よって旧実装の「3語で動作」は一般則ではなく、代（T=2）等を拒否して実LEのworker failureになっていた。利用者報告の取込元は`9fb9be7`を`6fae0eb`へcherry-pickしたもので、sanitized evidenceは保持する。
- adapterは正確な整数・文字列count、可変行数、各UTF-16文字列、改行込み結合本文上限を検証し、全データをowned copyへ作成してからcacheを一括更新する。malformed/OOM時は既存cacheを保持し、正しいT=0（5 integers・0 strings）はclear通知として受理する。IDはopaque u32（負値含む）として扱う。語数上限9は既存adapter配列のlocal capacityであり、製品仕様の上限とはしない。
- 回帰はlayout境界（T=1..9、0/1/3行、nᵢ/T INT_MAX、不足count、late不正encoding、aggregate overflow、clear）と実host fail-fast回復fixtureをreadonly C suiteへ登録し、layoutはadapterのASan/UBSan suiteにも追加した。既存synthetic T=1 fixtureもproducer準拠へ訂正した。
- 親独立GREEN: 実LE `green/result.log` は実際の「だい」→「代」で18/17/19を2回、同音語と電子辞典の両方、入力不変、通常worker・readonly・networkなし・fresh 2辞典fixtureでPASS。全metadata name空注入の`injected-green/result.log`もPASS（実際のheader復元を含む。TEST-ONLY wrapperで製品DLL patchなし）。`parent-c32-green.log`（adapter 32、ASan/UBSan、FULL readonly FOP suite、probe`/etc/passwd` mount）、`parent-worker-builds-green.log`、`parent-asan-green.log`（9 fixture、既定LSan）もPASS。`parent-ctest-green.log` 50/50・83.72秒、`parent-python-green.log` 220件・2 skip・20.200秒。coder環境のnative GUI `user_name` assertionはUID lookup mount欠落で、回帰ではない。
- 最終normal production worker（32-bit、hookなし）でも既存`check_electronic_query.py`の津・2辞典照会とEndなし再取得・入力不変が`tsu-green/result.log`でPASS。既存`check_electronic_homonym_continuity.py`の対象で辞典収集後、再ensureなし・Endなしに対照の同音語詳細へ戻るcontinuityも`continuity-green/result.log`でPASS。全自動試験は完了。
- 未完了は実desktop native GUI確認のみ（実KWin／native Wayland／XWayland）。利用者の手動確認領域で、隔離suiteやmetadata注入GREENを実GUI受入とは扱わない。host install・設定変更・commit・pushは行っていない。既存 `D AGENTS.md` と `docs/.gui-trial.md.swp` は保持する。

## 2026-10-21 電子辞典名の欠落を既知read-onlyヘッダから補う修正（実GUI受入待ち）

- 実報告 `docs/evidence/electronic-detail-runs/20261021T102259Z-76968b8b` は、slot 0/1の両辞典ともLE通知nameが空（n=0）、pathは非空、raw enabled=1だった。adapterの実効enabledは0となり、workerのemitted=0、津では詳細窓なし・同音語のみだった。name/pathのどちらが空かという点は今回の報告で確定している。製品名や総称ラベルは発明せず、正式名をheaderから回復する。
- 訂正解析 `/tmp/opencode/atok-edict-title-overlay-analysis-20261021-01/FINDINGS.md` では、`0x8c100003` の名は `DRMIF_GetDicTitle` の出力ではなく `DRMIF_GetDicType` のout2経路であり、解決失敗時はout2が未記入のまま残り空名になり得る。DRTの正式名はheader `[0x40,0x80)` のNUL終端CP932で、`DRT\0`@0x00、`ATOK`@0x08、size>=128。以前の `0x19890222` 依存案は採用しない。LEがなぜ実際のdesktopで空名を通知するかは未証明で、この修正はmetadata gapを補うものであり、上流原因を解明したとは扱わない。
- 新 `src/host/electronic_title.h/.c` は、header先頭128バイトだけを検査し、magic・64バイト内NUL終端・非空を確認して、`iconv`のCP932→UTF-16LEで厳密変換する。transliteration/ignoreは使わず、不完全列・不正列・埋込みNUL・対にならないsurrogate・制御文字は失敗として空を返す。ファイル読取は固定の絶対prefix `/opt/atokx3/share/systemdic/` とASCII `[A-Za-z0-9_.-]` のbasenameだけを許可し、相対path・別prefix・slash・traversal・dot-leading・非ASCIIを拒否する。`/`から`O_DIRECTORY|O_NOFOLLOW`でwalkし、leafは`O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC`で開いてregular fileかつsize>=128だけを先頭128バイトpreadする。symlink/FIFO/directory/短いfileは拒否し、user辞書・home・任意pathは読まない。file名・title・本文・raw bytesはlogしない。
- adapterは従来の実効 `electronic_enabled` と既存guardを維持したまま、owned `electronic_raw_enabled[10]` に検証済みv[6+i]をname空でも保持し、clear_electronic／cache境界で消す。workerはraw enabledかつname空かつ非空の有効pathのときだけhelperを呼び、成功時はそのlocal名を同一queryのselect/restore/reorder中ずっと保持して既存のpath identity選択・LE本文コピーに使う。失敗時はそのslotだけ省略しfatalにしない。nameあり・raw disabled・path欠落ではhelperを呼ばない。helper名をadapterのraw LE fieldやmetadataへ書き戻さず、空pathを選択しない。slot idとpath順は従来どおり。
- 回帰: `tests/unit/test_electronic_title.c`（header decode/reader境界）、`tests/unit/test_electronic_collection.c`（両slot名欠落の復元、helper失敗、raw disabled、path欠落、本文index一致、empty raw flagの非昇格）、親の `tests/unit/test_electronic_title_reader.c`（private tmpfs限定の実prefix security fixture）を追加／更新。`tools/build_worker.sh` と `tests/unit/test_readonly_fop.sh` へhelperを登録した。reader fixtureはinstall済み製品assetへ書き込み得るため通常suiteへ無条件登録しない。
- Docker readonly C32 suite PASS（`/tmp/opencode/atok-edict-empty-name-20261021-01/parent-readonly-final.log`）、Debug CTest **50/50・83.03秒**（`parent-ctest-final.log`）、Python **220件・2skip PASS・21.423秒**（`parent-python-final.log`）。adapter／diagnostics／collection／availability／empty-host／title／title-readerの7 fixtureはASan/UBSan・既定LeakSanitizer有効でPASS（`parent-asan-final.log`。title-readerだけはprivate asset tmpfs fixture）。private tmpfs reader C32 fixtureもPASS（`reader-first.log`）。通常およびdiagnostic-defaultの32-bit worker build PASS（`parent-worker-builds-final.log`）。前段のcoder検証は `/tmp/opencode/atok-edict-empty-name-20261021-01/coder-fix-20261021-05/` に保存。
- 親のTEST-ONLY `empty_name_host.c` は実host callbackのmetadata名だけを毎回空にし、製品バイナリ・本文を変更しない。同一の実LE・read-only・networkなし・既知2辞典storeで、旧workerは `/injected-red/worker.log` のname_empty=1/path=0/raw=1/effective=0、count=2/emitted=0、checker FAIL。修正workerは `/injected-green/worker.log` で同じLE metadataのままcount=2/emitted=2、`result.log` は実際のDRT header由来の正式名・駅名321 UTF-16 units／漢字266 units、Endなし・入力不変、2回目収集もPASS。これは実LE＋実host callback＋metadata名注入の隔離試験であり、実desktopでLEが空名を出す理由の証明でも実GUI受入でもない。
- 未完了: 実desktop native経路の上流空名原因、実KWin／native Wayland／XWaylandでのGUI受入。実LE＋実host callbackの隔離試験と自動suite成功をGUI受入に読み替えない。host install・設定変更・commit・pushは行わない。親が最終review後に修正・tests・docsをcommit予定。既存 `D AGENTS.md` と `docs/.gui-trial.md.swp` は維持する。

## 2026-10-21 電子辞典・詳細表示の内容非公開診断

- 利用者報告は「crash fixed後もdictionary markerあり、homonym-only tab、津で窓なし」。共有engine traceでは同じkind=0でも画面を出さない例とkind=1では表示する例がある。これだけでは原因・修正の関係は確定しない。empty name/path metadataの取扱いと今回の症状が関係するという仮説も未証明であり、今回の作業は診断追加のみで、bug fixや実GUI受入を主張しない。
- `ATOK_IPC_DIAG=1` または狭い `ATOK_ELECTRONIC_DIAG=1` でadapterはslot位置、name/path空bool、LE raw enabled、adapter effective usableだけを出す。名前・path・長さ・本文は記録しない。workerは成功時のcount/emitted（emitted=0を含む）と固定stage別errorだけを出す。
- `ATOK_BUILD_TRACE_DETAIL=1` の診断bundleは従来のaddon traceに加えて、workerとadapterの狭い電子辞典診断をcompile-defaultで有効化する。通常buildは診断off。既存native workerは起動元から `ATOK_IPC_DIAG` を子へ継承しうるため、親環境変数を付ければ自動で届くとは限らない。診断bundleでは同版Fcitx addon／workerを揃え、通常logout/login後に手動試験する。`fcitx5 -r` やhost環境設定変更は行わない。
- Engineはdetail trace opt-in時、QueryDictionariesのissue/reply(entry count)/error/Done/reply-missing/stale/fallback/displayを別の `event=dictionary_query` schemaで出す。homonym `kind`を辞典数として再利用しない。全行はrequest/session/ordinal/ticket/current-valid等のmetadataのみ。
- 利用者用の一回採取手順は [電子辞典・詳細表示診断](electronic-detail-report.md)。`python3 tools/probe/collect_electronic_detail.py --commit` は手動GUI操作を案内し、journalの固定allowlistだけをunique private reportへ保存、2ファイル限定commitを行う。診断行0件・journal失敗・GUI観察はPASS扱いしない。pushはしない。
- Docker readonly C32 suiteは `/tmp/opencode/atok-edict-diagnostics-20261021-01/green-readonly-c32.log`、diagnostic-default worker buildは `worker-build-diagnostic.log`、engine compileは `engine-build-final.log`、engine関連CTest 10/10は `engine-ctest-final.log`、runner tests 4/4は `report-tests.log`。最初のfull CTest試行はsignature不一致でcompile fail（`parent-ctest.log`）し、その後signature/call sitesを修正した。最初のnative ASan/UBSan試行はruntime `AddressSanitizer:DEADLYSIGNAL`で停止した（`asan-native.log`）。個別再実行ではelectronic adapter/diagnostics/collection/availabilityの4 fixtureがASan/UBSan・既定LeakSanitizer有効でPASS（`asan-native-4.log`）。作業開始時のREDは `red.log`。独立full-suite最終再試験は親が実施する。
- 既存 `D AGENTS.md` と `docs/.gui-trial.md.swp` は既存状態を維持。host install、GUI操作、setting変更、commit/pushは行わない。

## 2026-10-21 電子辞典metadata空欄によるworker終了の修正

- 実デスクトップ報告でBasicAux `0x8c100003` metadataが`entry-empty`となり、LE hostが拒否instructionでfail-fastする経路を確認。報告だけでは空欄がname/pathのどちらか、何entry目か、製品仕様上正常かは分からないため推測して補完しない。
- adapterはUTF-16、サイズ、レイアウト、選択序数、flag検査を維持したまま、空nameまたは空pathのslotを元の配列位置ごと保持し、実効enabledをfalseにする。空placeholder同士はduplicate判定せず、同じ表示名でも異なる非空pathなら有効。非空duplicate pathは従来どおりrejectし、identity曖昧性を許容しない。
- workerは不完全slotを返信・選択対象から省略し、空pathをLEへ送らない。元選択pathが空なら復元操作を行わず、本文cacheを別の辞典へ付け替えない。元pathが非空の場合は従来のidentity復元・状態不整合拒否を維持。全slotが空でも辞典0件の応答後にhomonym ensure 14を復元する。
- 回帰: adapterの各4空欄／選択中不完全slot／全空、同名別path、duplicate非空path、上限10件を追加。実production host wrapper経由で各空欄後のcommit継続を確認する `test_electronic_empty_host.c` をreadonly C32 suiteへ登録。collection fixtureは空name/path、raw enabled 0/1、全空・応答index・空path非送信・ensure復元を検査。
- 親の独立確認: host C32およびASan/UBSan PASS（`/tmp/opencode/atok-edict-empty-20261021-01/host-green.log`, `host-asan-green.log`）、readonly C32 suite PASS（`readonly-parent.log`）、Debug CTest **50/50**（`ctest.log`）、Python **216件・2skip PASS**（`python.log`）、worker build（`worker-build-parent.log`）。coder側のreadonly C32（`readonly-coder-final-02.log`）と32-bit worker build（`worker-build-coder-final.log`, SHA256 `4ce233fd694522cb74e22512143522f9ba334452a3538331a48ffc0b123a491f`）もPASS。
- 最終独立確認でreadonly C32 suite PASS（`readonly-parent-final.log`）、Debug CTest **50/50・83.69s**（`ctest.log`）、Release `-O2 -UNDEBUG` CTest **50/50・83.92s**（`ctest-release.log`）。電子辞典adapter／collection／availability／empty-hostのnative ASan/UBSan、既定LeakSanitizer有効で4件すべてPASS（`asan-parent-final.log`）。以前のcoder側LeakSanitizer実行でruntime `DEADLYSIGNAL`となった試行記録は残すが、最終独立実行は成功している。
- 実LEの隔離確認は有効な既知2辞典（321/266 UTF-16 units）とhomonym continuityのみPASS（`real-dictionaries/result.log`, `real-homonyms/result.log`）。これは製品が空欄metadataを発行する実機desktopでの再確認ではない。実LEの空欄通知・実GUI入力は未確認であり、利用者の手動追試待ち。
- 作業証跡は `/tmp/opencode/atok-edict-empty-20261021-01/`。検証時点ではhost未導入・未push。利用者の指示により修正・回帰・reportを合わせてcommit予定。既存 `D AGENTS.md` と `docs/.gui-trial.md.swp` は変更せず保持。

## 2026-10-21 電子辞典の別窓統合（隔離検証完了・実機GUI受入待ち）

- 用例窓へ「用例」タブと最大10件の電子辞典タブを統合。タブ順は設定済みpath identityに対応付け、LEの内部順序変更後も設定／初期metadata順を維持する。タブ名は収まる場合はfull名を保持し、overflow時だけ省略する。タブ領域はスクロールせず窓幅も拡張しない。full名はtooltipで示す。
- Endは次タブへ進み、末尾から先頭へ循環する。旧LEコメントtoggleを置き換える。候補コメントは常時そのまま表示し、表示マークは用例 `▶`、電子辞典 `＞`、両方 `▶＞`。本文・commitは不変。
- 初回表示は1500ms静止後。表示済み内容の更新は即時。取得できる詳細がない場合は既存の本文全体とタブ状態を保持する。close／commit／cancel／focus喪失で隠し、focusを奪わない。
- readonly GET_DETAIL 17を維持。新規19は辞典情報収集要求、108は応答、20は固定内部BasicAux利用可否。通常role・ordinal/page/sequence/state整合を検査し、異常時のcommit/forward等出力を抑止する。任意AUX操作は公開しない。
- 最終回帰で、辞典evt17がLE mode 4へ切り替わり後続の同音語更新が止まる不具合をRED確認（証跡`real-homonym-continuity/result.log`: 対象kind1→次対照kind0）。worker 19の完了後に固定homonym ensure 14を復元し、成功・安全なerror経路とも実施。GET17はreadonly、Endは送らない。`real-homonym-green/result.log` で初回18を一度だけ、17対象、19収集、20可否、対照選択後のkind1を新規18／Endなしで確認した。
- 最終独立検証は完了。Debug full CTest **50/50 PASS**（`full-suite-final.log`、83.22s）、Release `-O2 -UNDEBUG`・assertion維持のfull **50/50 PASS**（`release-suite-02.log`、82.95s）。初回Release buildは警告をエラー扱いして停止し（`release-suite.log`）、fixtureのchecked write修正後に再実行した。Python **216件・2skip PASS**（`python-final-02.log`）、adapter回帰、readonly C32、新electronic adapter／collection／session可否のASan/UBSanもPASS。32bit workerはSHA256 `78382452…08d087`。
- 実LEはfresh private store・製品ro・networkなしで、19/20両辞典（津: 駅名321 units／漢字266 units、Endなし・入力不変）、同音語continuity、no-hit空結果と通常commit、実LE→実Engine→Bridge→capture（実 `＞`、初回1500ms、End3回で次タブ・forwardなし、Return津のみ）、capture→Qt viewer offscreen replay（両本文・次タブ・hide・資源取得なし）までPASS。aen hashはreal-engine-finalと一致し `79850fc9…e6241f831`。
- 上記は実Qt X11 GUIのjoint受入でも実KWin／native Waylandデスクトップでもない。host未導入・未commit・未push。証跡baseは`/tmp/opencode/atok-edict-tabs-parent-20261021-01/`。利用者が [デスクトップ確認手順](detail-window-desktop-test.md) に沿ってnative WaylandとXWaylandを別々に手動確認する。viewer・addon・worker・CLIは同じ版へ揃え、bundle導入後は通常logout/loginを使う（設定OFF/ONだけではworker更新にならず、`fcitx5 -r` は行わない）。
- 単一VMでの既存KWin probeは維持し、マルチモニター確認は保留。履歴整理は辞典統合の受入後まで保留し、未実施を完了扱いしない。

## 最新の利用者確認とマーク修正

- 利用者より最新版の実環境動作は「OK動いた」と報告あり。
- 表示用例マークを `▶`（U+25B6）へ訂正。電子辞典マークは `＞`（U+FF1E）、両方なら `▶＞`。電子辞典接続・新bit追加は今回は行わず次段仕様として記録。
- この表示字形修正は表示用commentのみ。text／commit／wire comment／bit metadata／1500ms初回待機／表示後即時更新／窓幅・太字挙動は変更しない。

## 2026-10-21 表示後の用例即時更新・窓幅縮小（隔離検証対象）

- 利用者指定: 初回表示の1500ms静止は維持し、表示済み窓の用例更新は待機なし。候補句headingだけbold、窓幅560→280／最小幅360→180、高さ420／最小220を保持する。
- 用例なしは直前本文保持、close／commit／cancel／focus境界で即閉じ、stale返信抑止、heartbeatによる無意味なredisplay禁止を維持する。辞典本番接続は対象外。
- 利用者は以前の実KWin版で横配置等の動作を確認済み（下記履歴）。この縮小幅・即時更新を含む今回変更の実KWin/native Wayland受入は未確認。利用者の手動確認待ち。
- 初回は1500ms静止後にGETして表示する。初回ENSURE_DETAILを送信・完了しただけでは即時化せず、表示済み窓の更新だけ待機なしでGETする。close後の新変換も初回扱いで1500ms待つ。viewerは280x420／最小180x220、heading labelだけbold、PlainTextとwrapを維持。
- 最終Docker Debug／Release CTest **各47/47 PASS**、自動delay／heartbeat各5回PASS、Python **215件・2skip PASS**。stale fixtureのcommit-hide timeout計測開始点をcommit要求時点に合わせて修正し、assertionは維持。
- Release viewer/window／acceptance／placement／private DBusの対象6件PASS。長いheading・辞典名でも幅280を保持する回帰を追加。
- 実LE checker `/var/tmp/atok-detail-immediate-real-green-20261021-02` PASS。実LE→隔離Fcitx→Qt X11の初回表示・表示後更新・commit/cancel/store保持。実KWin/native Waylandは未確認。
- 独立RED証跡 `/tmp/opencode/atok-detail-immediate-20261021-01/red.log`、`red-timing.log`。実LE本番辞典接続は対象外。
- 未commit／未push／host未導入。`D AGENTS.md` と `docs/.gui-trial.md.swp` は既存状態のまま保持する。

## 2026-10-21 自動表示と用例マーク（最終仕様・隔離検証完了）

- 利用者の追加指示により、当初の1秒固定を取りやめ、純正GTKの**選択静止1500ms**に合わせた。
  GTK内のtimer自体はFcitxから利用できないため、同じ待ち時間をFcitxのmonotonic timerへ引き継ぐ。
  初回も別用例への更新も1500ms。新入力で再計時、用例なしは直前本文を保持、終了境界では即閉じる。
  hover350msは公開Fcitx APIに通知がなく未対応。窓reset1000msを表示待ちや終了猶予へ転用しない。
- readonly GET_DETAIL17は不変。別の固定ENSURE_DETAIL18（schema1＋期待ordinal）で
  BasicAux evt14の用例表示状態を準備し、静止時間満了時にcacheを読む。End自動注入なし。
  通常role・focus・候補可視・選択一致を検査し、任意AUXは受け付けない。異常COMMIT/FORWARDは抑止して用例をfail-closed。
- 用例ありはBasicAux pageのHomonymID非zeroで判定し、候補注釈の右側へ `>` を表示する。
  signed負のopaque IDも有効。候補text／wire commentsは不変、Snapshot末尾拡張の構造化bitだけで表示する。
  旧Snapshot受信は可能だが旧clientは拡張を拒否するため、**addon／workerを同じ版へ更新**する。
  電子辞典だけの有無GETはLE追加通信を伴うため、本番辞典接続と一緒に次段で扱い、今回は推測マークを付けない。
- 親の最終独立検証: CTest47/47、Python215件（2skip）、adapter通常＋ASan/UBSan、32bit worker build、
  異常出力抑止のdispatch ASan/UBSan、Release build＋private sway／bus横配置wireがPASS。
  `/var/tmp/atok-detail-auto-marker-parent-green-20261021-01/result.json` は
  End無し1500ms表示・更新、ensure前の候補別metadata、用例なし保持、Space改ページ、確定／取消し／focus離脱、
  uninstall後のstore保持までPASS。実KWin／native Waylandの今回の自動表示受入とは区別する。
- 開発証跡 `/var/tmp/atok-detail-auto-parent-20261021-01/`、解析は
  `/var/tmp/atok-detail-auto-analysis-20261021-01/` と `/var/tmp/atok-detail-availability-analysis-20261021-01/`。
  未commit・未push・ホスト未導入。実機は同版bundleへ更新後、通常ログアウト／ログインが必要。
  viewer設定OFF／ONだけではworkerが更新されない。`fcitx5 -r` は使わない。
  [実機確認](detail-window-desktop-test.md) の手順で利用者が確認する。履歴整理は電子辞典接続後へ保留中。

## 候補選択後の自動表示：初期REDと途中のblocker（後続作業で解消）

- 利用者は自動横配置 `f5ddd25` の実機動作を確認。「OK動いた」。履歴整理は電子辞典接続まで保留する。
- 今回はEnd不要の自動表示を依頼。初回も、別の用例あり候補への本文更新も、選択後1秒静止してから行う。
  用例なしで直前本文を保持すること、候補終了／確定／取消し／focus喪失で閉じることは維持する。
  用例・電子辞典あり候補の右端マークも、確かな候補別metadataを取得できる場合は付ける。
- 親が `test_detail_lifetime_engine --auto-delay` を追加し、旧実装の即時表示をRED確認。
  `check_installed_detail.py --automatic` も追加し、旧addon＋実LEではEnd無し初回表示がtimeoutするREDを確認。
  証跡は `/var/tmp/atok-detail-auto-parent-20261021-01/` と `/var/tmp/atok-detail-auto-real-red-20261021-02/`。
  real-red-01は外部資産path指定誤りの環境障害であり、機能REDではない。
- timer／表示の実装・回帰はcoder、LE側の非toggle取得要求と候補属性の解析はdisassemblerに委譲中。
  タイマーからEndを注入しない。readonly GET_DETAILを副作用付き要求に変更しない。
  Fcitxの公開候補APIはpointer hover通知を持たないため、LEが実際に選択した候補と見かけのhoverを区別する。
  実ホーム・ホストKWin／Fcitx設定は操作しない。未commit・未push。
- coderがFcitx側の1秒timerを実装。親の初回／更新／600ms後の再操作による再計時／heartbeat回帰は各5回PASS。
  親の最終 `feature-timing-final.log` は47/47成功。旧即時取得前提のfixtureも別coderが調整し、
  mock受信markerでin-flight reply取消とtimer待機中取消を区別して検証するよう強化した。
- **ただし実LEのEnd無し初回表示は未達**。timerだけ変更した中間版も
  `/var/tmp/atok-detail-auto-timeronly-red-20261021-01/result.json` で表示timeout。
  cacheを読むGET_DETAILだけでは初回本文が得られない。製品側の安全な自動取得操作を解析する必要がある。
  `>` の属性判定も未完了で、現時点では追加していない。合成47件成功を製品の自動表示完成と扱わない。
- この中間変更は導入用ではない。disassemblerの非toggle取得操作の根拠が得られたら、まず実LEの診断で
  COMMIT／FORWARDなし・選択不変を確認し、狭い要求として実装をcoderへ委譲する。
  readonly GET_DETAILや既存IPCの権限を緩めず、親 `--automatic` の実LE GREENまで完了としない。

## 2026-10-21 横配置の自動管理（隔離検証完了）

- 利用者は再インストール後に右上固定へ戻る点を報告。現仕様では一時KWin scriptの手動load/runと
  120秒で停止することを説明したところ、横配置を普段使いへ移し、手動操作をなくすことを依頼した。
  「実験終了して固定配置」ではなく「自動で横配置」が意図であると確認済み。
- 既存の一時probe／安全deadline／試験手順はマルチモニター検証用に保持する。
  自動管理は横配置対応layer viewerだけで行い、KWin設定やログイン時自動起動設定は書き換えない。
  単一画面限定、複数画面・曖昧な座標・期限切れで固定配置へ戻る方針は不変。
- 親の契約RED→coder実装→親独立検証を完了。有限寿命の既存scriptを埋込resourceから一時ファイルへ出し、
  同一UIDのKWin unique ownerへ非同期load/runする。約100秒で自分のscriptをunloadし、削除確認後に更新する。
  受信endpoint登録成功＋native Wayland layer backendの時だけ起動する。別窓設定OFFによるhelper終了時は清掃を送信する。
  viewer起動時の `ATOK_DETAIL_KWIN_AUTOSTART=0` は手動probe用opt-out。feature build自体のopt-inは従来どおり。
- 親reviewでunload拒否後の復帰停止、stop/start時の同owner再開不能をRED確認し、coderが修正。
  失敗時の一時ファイル回収も補正した。最終独立CTest44/44、Python215件（2skip）、通常Qt39/39、
  private DBusで125秒の実時間継続、短縮timerの更新拒否回復・停止再開・KWin遅延起動／名前再取得がPASS。
  Release buildとprivate sway／DBusの横配置wire・privacy回帰もPASS。
  full CTestの並行回帰時に既存 `detail_lifetime_lookup` のcommit-hide待ちが1回失敗し、同じbinaryの直列再試験は44/44成功。
- 証跡 `/var/tmp/atok-detail-placement-managed-parent-20261021-01/`。未commit・未push・ホスト未導入。
  実KWinの自動load／100秒更新は未確認。新bundle導入後は別窓OFF適用→数秒→ON、または通常再ログインでviewerを切り替え、
  手動scriptなしで表示・2分超の継続・終了／focusを利用者が確認する。既知の旧手動probeは初回だけunloadする。
  終了時のDBus清掃はbest-effortで、異常終了時も実行中scriptは120秒deadlineで停止するがobjectの即時消滅は保証しない。
  旧ownerの遅延replyを新ownerへ適用しないepoch検査は実装済みだが、全通信raceの専用試験は未網羅。
  1秒自動表示／電子辞典接続／候補注釈の取得タイミングは今回範囲外。

## 2026-10-21 用例を別窓へ一本化（候補注釈を保持）

- 利用者が改ページ修正 `522e9b7` の実環境での解消を確認。
  続いて「別窓へ一本化→候補選択1秒後に自動表示→電子辞典接続」の順序を指定し、今回は一本化だけを依頼した。
  候補注釈もEndを押すまで見えず、有無を事前に分からないという使い勝手の問題は別途対応する。
- `atok_adapter_comment()` の同音語による上書きだけを削除し、本来のpage候補注釈を常に返す。
  用例cache／GET_DETAIL／別窓／End開始／ページ移動中の保持／終了境界は変更していない。
  別窓OFF・未build・起動失敗時も用例を候補コメントへ戻さない。本来の候補注釈は維持する。
- 親がadapterの新契約REDと実LEの重複表示検査REDを確認し、coder実装後に独立GREENを確認。
  adapter通常・ASan/UBSan、readonly C suite、横配置feature CTest43/43、Python212件（2skip）がPASS。
  private実LE→Fcitx→Qt(X11)も、候補コメントに用例が混ざらないこと、別窓の本文更新、
  Space改ページ往復、End切替、確定／取消し／focus喪失がPASS。
- 証跡 `/var/tmp/atok-detail-unify-parent-20261021-01/` と
  `/var/tmp/atok-detail-unify-parent-{red,green}-20261021-01/`。
  未commit・未push・ホスト未導入。実KWinでの一本化後の追試は未実施。
  新bundle導入後は通常ログアウト／ログインでworker更新（設定OFF／ONだけでは不可、`fcitx5 -r` 不使用）。
  具体的な追試は `docs/detail-window-adjacent-trial.md` 冒頭。

## 2026-10-21 横配置の実機結果とページ切替の不具合（調査中）

- 利用者が候補窓横への表示、右端で左へ切替／下端補正、確定／取消し／別アプリ移動時の終了と入力継続をOKと報告。
  同一ページ内の用例保持は動くが、候補ページを切り替えると最後の用例で更新が止まり、
  Fcitx候補側の用例も消え、Endでも再表示しないと報告。全体受入完了ではない。入力先frontendは未確認。
- `atok_adapter.c` はページ更新で `clear_homonyms()` を呼び、本文とhomonym_visibleを両方消している。
  共通の用例状態に関係する可能性があるが、製品の通知順序をまだ観測できておらず原因未確定。
  古い本文を別候補へ誤対応させるようなcache保持修正は行っていない。
- 親が `tests/probe/check_installed_detail.py` にPageDown→PageUp→既知の用例あり候補への復帰検査を追加。
  実行証跡 `/var/tmp/atok-detail-pagination-parent-red-20261021-01/`。ホスト `/tmp` が100%で、
  Docker execがrunc一時ファイル作成時に `no space left on device` となり、入力試験前に中断。
  これは不具合のRED再現ではなく環境障害。試験用コンテナは終了済み。既存一時ファイルの削除はしていない。
- 次は `/tmp` の空きを利用者が確保した後、fresh store／network none／製品read-onlyの同じ隔離試験を
  新しい証跡directoryで再実行し、ページ切替時のsnapshot／用例応答を確認する。
  実装修正は原因を契約化したREDを作ってcoderへ委譲。横配置やfocus終了条件は変更しない。
- 利用者がページ送りは **Space連打** と補足。親の再現試験もSpaceを1回ずつ送り、
  選択変化を待ちながら次ページへ進むよう修正した。PageDown／Lookup経路の再現とは区別する。
  補足後もホスト `/tmp` は100%であり、再実行は保留中。
- 続報: 利用者が完了・main統合済み開発データの削除または `/var/tmp` 利用を許可。
  親は削除せず、古い検証2directoryを `/var/tmp/atok-tmp-archive-20261021-01/` へ退避。
  全通常ファイルのSHA256とsymlink先を前後照合し、元パスにはsymlinkを残した。稼働containerのmountと非重複。
  約578MiBの空きができ、再現試験を `/var/tmp/atok-detail-pagination-parent-red-20261021-02/` で再実行。
  Spaceで次ページ→PageUp→ordinal1へ戻ってもDetailReplyがkind1へ復帰せず、真のREDを確認した。
  実装はcoderへ委譲中。先の「環境障害で未再現」は01実行時の経緯として残す。
- 修正と親独立検証が完了。ページ更新では用例cacheを保持し、現候補との完全一致でのみ読取り。
  明示hide／commit／preedit完了／focus喪失／破棄では消す。Engine・viewer・横配置・IPCは変更していない。
  親fresh workerによる実LE→Fcitx→Qt(X11)試験で、Space改ページ往復、既知用例への復帰、
  End2回切替後のfresh replyと本文画像一致、確定／取消し／focus喪失終了、隔離store保持がPASS。
  native C回帰とASan/UBSan（worker fixtureはdetect_leaks=1）、CTest43/43、Python212件（2skip）もPASS。
- 実KWinの追試は未実施。今回はworkerの修正で、viewer設定のOFF／ONだけでは新workerに切り替わらない。
  利用者が新bundleを再build／導入し、通常ログアウト／ログイン後にSpace改ページ往復とEndを確認する。
  手動 `fcitx5 -r` は使わない。追試手順は `docs/detail-window-adjacent-trial.md` 末尾。

## 2026-10-20 単一画面での候補窓横配置の試験実装

- 実機報告 `4a72bdf` を取り込んだ。同じwindowId=2のx往復と、End後の79x274→459x304、
  Enter後のhidden／removedを確認。窓の役割の断定や各中間矩形の実描画の証明ではない。
- 利用者は任意有効化の横配置実装を了承。VMでは複数モニターを確認できないとの制約あり。
  初版は単一画面に限定し、複数画面は固定配置へ戻す。複数画面対応の実装・実機受入は別課題。
- 方針: 明示ビルドoption＋一時KWin script。geometryだけをsession busへ渡し、
  viewer側でKWinのbus owner／UIDを確認し、受信側の単調時計で1500msのleaseを管理する。
  右隣→左隣、上下は画面内へ補正、曖昧・無効・期限切れ・収まらない場合は従来の右上固定へ戻す。
  座標受信は表示／非表示や本文・世代を操作しない。focus方針と確定／取消し／focus喪失の終了条件も不変。
- 親がpolicy／source／実Wayland wireのREDを作成し、実装をcoderへ委譲。
  実機操作・設定変更・パッケージ導入は利用者手動。コンテナのprivate swayとprivate D-Busでの成功を
  実KWin／実GUI入力の成功と扱わない。候補コメントの二重表示解消も今回の範囲外。
- 実装と親独立検証が完了。通常Qt CTest39/39、layer40/40、横配置43/43、Python212件成功
  （Nodeなしで2件skip、両Node mockは専用imageで別途成功）。private bus＋swayの実wire試験、
  Release／診断既定ONのbuild・wire・trace privacyも成功。実KWinの横配置はまだ未確認。
- 壁時計の後退・凍結で監視が延長しないよう120秒の独立QTimer deadlineを使用。
  診断は匿名window_id、候補矩形、work area、viewer寸法、marginを記録し、本文は出さない。
- 次は利用者が `docs/detail-window-adjacent-trial.md` に沿って新版bundleを導入し、
  用例別窓設定をOFF適用→数秒待つ→ON適用して新viewerへ切替、一時scriptをloadして単一画面で確認する。
  入力先アプリのnative Wayland／XWaylandは別々に確認し、終了後にscriptをunloadする。
  `fcitx5 -r` は使わない。ホストへの導入・設定変更は本作業では行っていない。

## 2026-10-20 KWin実機報告の取込とprobe v2

- `origin/report/kwin-candidate-geometry-20261020` の `36ec2ac` をfast-forwardで取り込んだ。
  実機でEndによる用例表示と79x274→459x304、Enter確定とhidden／removedが時刻対応した。
  inputMethod窓の座標取得は観測できたが、候補／用例の窓構成とx=820↔846の理由は未確定。
- 追加probeは実行内だけの窓連番 `windowId` と開始からの `elapsedMs` を導入したschema 2。
  IDはATOKの識別情報ではなく、複数窓の混在と同一窓の矩形変化を区別するためのもの。
  揺れは補正しない。横配置・コメント抑制・実GUI操作は今回の実装範囲外。
- 親独立検証でsyntax check／Node mock／専用12件PASS。既存Pythonは209件成功（Nodeなしで1件skip、
  そのmockは専用imageで別途PASS）、layer版の新規buildとCTest 40/40 PASS。新版の実KWin試験は未実施。
  経過時間は壁時計の差分を非負・非減少に補正した値で、厳密な単調時計の計測値ではない。
- 次の実機確認は旧scriptをunload後に新版をloadし、schema 2であることを確認して採取する。
  `docs/kwin-candidate-geometry-probe.md` を参照。実機操作は引き続き利用者手動。

## 2026-10-20 KWin候補窓座標の一時probe初版追加時の記録

- 利用者から、KWin実機で座標取得を試すためのprobe追加とcommitを依頼された。
  現在の作業ブランチは `feature/homonym-detail-window`。mainの不具合修正とは分離する。
- 対象はKWin 6の公開スクリプトAPI。inputMethod窓の矩形／表示状態だけを一時観測し、
  候補本文・アプリタイトル・他アプリの一覧は記録しない。窓移動・focus変更・常設設定変更はしない。
  inputMethodだけでFcitx候補と断定せず、利用者の操作時刻との対応で識別可否を判断する。
- 親RED→coder実装→親独立試験で、専用Dockerの12件とNode mockがPASS。
  既存Python回帰209件成功（Nodeなし環境ではmockの1件skip、専用imageで別途検証済み）、CTest 34/34 PASS。
- `tools/probe/kwin_candidate_geometry.js` を一時loadして使用する。
  自動停止120秒・512イベント上限・32窓上限、信号切断、既存窓／新規窓／破棄の監視と重複抑制を実装。
  手順は `docs/kwin-candidate-geometry-probe.md`。再インストール／Fcitx再起動は不要、最後にscriptをunloadする。
  窓ごとの識別番号はなく、複数の入力メソッド窓が同時に存在する場合はログの対応に限界がある。
  初版追加時点では実KWinで座標が取れるか未確認だった。その後の実機報告と追加probeは上記を参照。

## 2026-10-20 layer版の実機表示報告・候補窓横配置の調査

- 利用者は通常版で消失が続く一方、layer版は表示できたと報告。layer方式を採用する方向。
  全入力経路の受入完了とは扱わない。候補窓横配置と候補コメントの二重表示解消を希望。
- KWin公開ソース上では任意スクリプトの `workspace.windowList()`／`inputMethod`／
  `frameGeometry`／変更通知を使う連携に実現可能性あり。詳細は `docs/detail-window-kwin-placement.md`。
  次は利用者による一時的な読み取りprobeで対象候補窓を識別できるかを確認する。
  実機probe・横配置・コメント抑制は未実装。KWin設定やスクリプトの自動変更はしていない。

## 2026-10-20 用例窓の非フォーカス化修正試行（隔離検証PASS・実KWin未確認）

- VM実測の「display直後のWayland deactivateで窓が消える」に対し、表示中の無条件
  `show(); raise();` を除去（初回／close後の再表示のみ `show()`）し、実験option
  `ATOK_DETAIL_LAYER_SHELL=ON` のviewerだけnative Waylandでlayer-shell
  （LayerTop／KeyboardInteractivityNone／activateOnShow=false／exclusiveZone 0）を使う実装した。
  compositorが `zwlr_layer_shell_v1` をadvertiseしない場合は窓を出さないfail-closed。
  既定ビルド・X11・Engine／worker／IPCの挙動仕様は不変。deactivate無視の隠蔽はしていない。
- viewerにも `component=viewer` のmetadata-only診断を追加（backend分類、display／show／hide、
  activation／focus系、identity数値のみ。既定OFF、診断ビルドで既定ON）。
- 親独立検証: CTest 通常39/39・layer ON 40/40・layer ON／診断既定ON 40/40、Python 202件、
  実LE→Fcitx→Qt(X11)受入PASS（`/var/tmp/atok-detail-wayland-passive-parent-gui-20261020-01/`）。
  headless swayでlayer role・keyboard_interactivity=0をプロトコルレベルで確認（KWinではない）。
- 実機手順と制約は `docs/detail-window-wayland-trial.md`。実KWin／native Waylandでのfocus保持は
  未確認で、利用者の手動確認が必要。layer版のruntimeには `liblayershellqtinterface6` が要るため
  導入は利用者承認事項。ホスト未導入・未push。

## 2026-10-20 VM診断既定ON bundle・focus喪失の実測

- VMのFcitxはKWin配下から起動され、手動起動したFcitxではATOKが有効化できなかったとの報告。
  よって環境変数による一時起動ではなく、診断用addonをビルド時既定ONにした。
- `ATOK_BUILD_TRACE_DETAIL=1` がbundle buildで `ATOK_FCITX_TRACE_DETAIL_DEFAULT=ON` を指定する。
  通常のCMake／bundle buildは既定OFFのまま。診断対象は用例窓のengine／bridge metadataで、本文・入力文字・
  キー列・パスは記録しない。Fcitx全体のdebug loggingをONにするものではない。
- 用例窓診断を有効にすると、同じ `ATOK detail` prefixで `component=lifecycle` の
  activate／deactivate／reset／destroyとInputContext状態も記録する。通常ビルドでは
  `ATOK_FCITX_TRACE_DETAIL=1` が両方を有効化し、`ATOK_FCITX_TRACE_LIFECYCLE=1` は
  lifecycleだけの独立opt-inとして残す。どちらも無指定なら通常ビルドは全trace OFF。
- Docker通常／診断buildの独立CTestは各34/34 PASS。Qt込みRelease bundleもbuild済み。
  利用者承認で72ファイルを撤去・再導入し、利用者の再ログイン後にlifecycle診断を確認した。
  addon SHA256 `6c766381b46ef62ee2f385b19226bcc28047d3634f13a7461d68c8a85f7c4e6d`。
- 11:53:53.291のdisplay直後、同53.306にWaylandのdeactivate（focus=0、busy=0）を受けhide。
  後続destroyはtracked=0で、追跡中contextの破棄・再作成とは断定しない。入力モード値は未採取。
  詳細はREPORT末尾。KWin起動方式・自動起動・Fcitx profileは変更していない。

## 2026-10-20 VM報告に基づく用例窓の表示寿命修正（隔離GUI受入PASS・未commit）

- `origin/report/vm-feedback-20261018` をfetchし、`c535056` のEnd後に別窓が一瞬で消える実機報告を確認。
  reportブランチのmerge／checkoutはしていない。作業HEADは `bfe1035`。
- 利用者は表示寿命の修正と、再現時に理由を追える診断追加を承認。
  一度出した本文は候補移動中も維持し、有効な新用例だけに差し替える。用例なしは直前の本文を保持する。
  候補窓終了・確定／取消し・focus喪失・reset等で閉じる。古いreplyの破棄・安全検査は維持する。
- 親が `test_detail_engine --lifetime` を追加し、kind0で既存本文を消すREDを確認、coderへ実装修正を委譲した。
  実LE／実Qtのprobeも「対象」→「対照」→「大正」（用例なし）→「対称」の本文更新／保持を検査するよう拡張。
  旧Release bundleで `candidate without detail must retain previous window` のREDを独立確認した。
  旧版での失敗記録: `/var/tmp/atok-detail-lifetime-parent-red-gui-20261020-01/`。
- ホスト導入・実GUI操作・既存設定変更は行わない。実KWin／native Wayland／XWaylandの再確認は利用者が行う。
  既存の `D AGENTS.md`／swapは引き続き保持。今回の修正は未commit。
- 最終実装は取得無効化 `clearDetailFetch()` と終了境界 `hideDetail(reason)` を分離。
  visible=falseだけでなく空の候補一覧もcloseとし、GetDetail内の自session snapshotも終了判定する。
  旧返信・他session snapshotから復活させない。helper／protocol異常は従来どおり機能だけfail-closed。
- `ATOK_FCITX_TRACE_DETAIL=1` の時だけEngineのdisplay／retain／hide／stale理由と、BridgeのHUP／送信失敗等を記録。
  本文・見出し・入力文字・キー列・パスは出さない。既定OFF。手動手順は `docs/detail-window-desktop-test.md`。
- 親の最終独立full CTest **37/37 PASS（39.47s）**、Python **202/202**、readonly C suite PASS。
  最終lifetime／同期化staleも各5回PASS、helper crashのbridge HUP診断と既定OFFを確認。
  担当のQt OFF **32/32**、ASan／UBSan detail **14/14**（leak検査無効）、反復70/70PASS。
  親logは `/var/tmp/atok-detail-lifetime-parent-final-20261020-01/`。
- 最終Release配布物 **`/var/tmp/atok-detail-lifetime-parent-bundle-20261020-02/`**、addon SHA256
  `1e0ff816c38f17a2ef7667928c822b6d3c67e70d3a1777478f7c9c61de27bf97`。
  viewer／workerは前版と同じhash。最終の実GUI受入は `/var/tmp/atok-detail-lifetime-parent-gui-20261020-02/` に保存。
  初回kind0で非表示、対象／対照の更新、大正kind0で対照の実画像同一保持、対称への更新、focus保持、
  commit／cancel／focus lossで非表示、uninstall後store保持をすべてPASSした。
  表示経路はprivate Xvfb/openbox＋GTK2 XIM。実VMでEnd直後に消えた全因果の特定やWayland成功とは扱わない。
- 中間のfull37件中2件FAILと旧stale fixtureのタイミング依存もREPORTへ記録して保存済み。
  stale fixtureはpipe同期へ変更し、新入力の受理後にだけ旧replyを返す。旧bfeソースでも10/10PASSを確認した。

## 2026-10-20 用例窓の配布・Fcitx設定接続（隔離GUI受入PASS・未commit）

- 利用者の依頼は「まず用例ウインドウを実機で動かせるところまで」。同音語・手動Endを対象に限定し、
  電子辞典／省入力修正は触らない。ホスト導入や実デスクトップ操作は行わない。
- `ShowExampleWindow`（既定false、日本語labelあり）をFcitxの標準アドオン設定へ追加。
  有効時はCMakeの `${libdir}/atokx3/atok-detail-viewer` を安全検査して起動、idle時の無効化で閉じる。
  従来の環境変数による開発用明示opt-inは独立して残る。
- stageへ `--detail-viewer`、installerへ `--build-dir`／helper検出、bundle builderへ
  `ATOK_BUNDLE_BUILD_DIR`／`ATOK_BUILD_DETAIL_VIEWER=1` を追加。Qtの自動導入はしない。
  system-root preflightはi386 Qtをx86-64と誤認しないようSONAME／ABIを照合する。
- viewerのtitle・560x420初期サイズ・最小360x220を追加。WMの×はhideのみとし、次のdisplayで再表示。
  `Dockerfile.detail --target installed-runtime` から `atok-installed-detail:resolute` を作成済み。
- 最終の親Debug full CTest **31/31**、親Python **202/202**、readonly C suite PASS。
  担当のQt OFFは26/26、ASan/UBSanのdetail-engine系8/8（leak検査無効）。
  実GUI E2Eで見つけたKeyReleaseによるticket破棄とlocal queue待ちで照会を予約し損ねる不具合は修正済み。
  `--release`／`--release-fast` を追加し、releaseでは世代を変更せず、必要ならone-shot timerで最新状態を再照会する。
- 最終親Release bundle: **`/var/tmp/atok-detail-installed-parent-bundle-20261020-02/`**。
  addon SHA256 `9fdf9dfb9b6de727deeb148d4e5ed6f0a95ddd31a32b7c541ef635126ad4e848`、
  viewer `eba84e3f9537a4f697ea37d700cdf0332eabfa1b75628ab94ad8b1bbd7c16000`、
  worker `5768b3db6c363f9aea3c157e89ca75ed9b4034f2ab7efa4fb9f1acb0154495f7`。
  親の独立Debug build／試験logは `/var/tmp/atok-detail-installed-parent-final-20261020-01/`。
  実GUIの失敗証跡は `/var/tmp/atok-detail-installed-parent-gui-20261020-{01,02,03}/`。
  -01はinstallerのroot制約で起動前停止。gateは緩めず、以後controller内の `/tmp/opencode` aliasへ
  私有scratchをbindし、host `/tmp` 満杯を回避。-03には全payloadhexとfailure-screenを保存した。
- **実GUIの最終受入は -04／-05 の2回ともPASS**（同prefixの新規dir）。
  実bundleの隔離install→実Fcitx→実LE→実Qt窓で「対照」の本文を表示。表示／ホイール時の入力先focus保持、
  説明表示でcommitなし、Returnは選択語だけ1回、Escapeで非表示、再表示、uninstall後store保持を確認した。
  -04の `detail-window.png`／`detail-screen.png` は親が実画素と日本語を確認済み。
- 実LE→installed Fcitx→実Qtの受入testは `tests/probe/check_installed_detail.py`。
  手動確認は `docs/detail-window-desktop-test.md`。実KWin/native Wayland/XWaylandは利用者の確認領域。
  source/test/docsは未commit、HEAD `c681480`、既存 `D AGENTS.md`／swapとrepo build/は保持。

## 2026-10-20 省入力データの取得調査（修正未実装）

- ユーザーの新依頼は2本: 省入力データで「乗換案内 駅名省入力データ」を追加しても再表示で空になる問題の
  Disassembler調査と、並行して用例別窓の実装。省入力のproduction修正はまだ行っていない。
  初回解析session `ses_eaae0253cffe7ifseykwsuwjJU` の実LE再現は完了し、成果先は
  `/var/tmp/atok-shonyuryoku-readback-analysis-20261020-01/`（開始時は `/tmp/opencode/` 側を指定）。
  親も `/var/tmp/atok-shonyuryoku-readback-parent-20261020-01/` で独立確認: factory5行が非空でも
  Get31キーすべて空、ラベル付き4field Saveは保持、同store新workerでもGet空、空Saveで30行が空になる。
  **空欄のままOK保存しないこと**。正しいGetの形式やLE内部原因はSave形式だけでは断定できない。
  初回担当は再委譲の深度制限で内部逆解析を実施していなかったため、Q1/Q2（分岐・formatter・fallback）だけを
  新しいdisassembler session `ses_eaab10030ffeTvJUCpH2j4opEh` に直接実施として再依頼し、完了した。
  出力先 `disasm/FINDINGS-q1-q2.md`。専用Ar blockの非NULL空slotがrc=1の空文字を返し、
  INI fallbackを抑える静的経路を特定。実行時blockのowner／初期化がなぜ空のままかは未特定。
  **初回FINDINGSの「INIそのままをGetに返す」案は採用しない**。実formatterは
  `ON/OFF,1,basename,`（末尾comma・表示名なし）で、実測Saveの表示名付き4fieldと異なる。
  GUI codec4の受理・名称補完は未検証なので、これもGUI受入前に完成した修正形式とは断定しない。
  Q3〜Q7、純正GUIのこの項目の実クリック、実VM storeは未確認。追加background解析は現在なし。

## 2026-10-20 用例別窓の初期実装

- 別窓は既定無効の試作。`ATOK_FCITX_DETAIL_HELPER` で安全なhelperを明示した場合のみ起動。
  workerは通常role専用type17／107で表示中の選択候補の同音語用例cacheを返す。LE呼出しなし、
  旧v3 snapshot/comments不変、旧workerの拒否・helper停止は別窓だけ無効化して入力を継続する。
- `src/fcitx5/detail_bridge.*` が非同期・有界stdin通信、Engineが入力世代／ticket／ordinalを照合し、
  DONE前や古い結果を捨てる。入力／確定／取消／focus離脱等でhide。従来の候補コメントは残す。
- `src/detail/` は限定HTML変換・独立した1秒静止判定model・Qt6 viewer。plain/atokを区別し、
  全resource読込み／リンク起動を拒否。書式不明を可視化し、世代tombstoneで古い表示を抑止する。
  Qt6は `ATOK_BUILD_DETAIL_VIEWER=ON` のhelperだけに必要（既定OFF）。本番電子辞典取得・切替と
  1秒自動取得の接続、hover、実Waylandでの横配置／focus保持は未完了。ホスト導入なし。
- 親検証: full CTest Qt ON **26/26**、Qt OFF **22/22**、Python **182/182**、readonly C suite PASS。
  model2 fixtureとworker detail fixtureのASan／UBSan（leak検査有効）PASS。担当のcore ASanは22/22（leak検査無効）。
  親の実Engine→実Bridge→実Qt viewer（mock worker、offscreen）はbaseline／stale、確定hide／EOF成功を確認。
- 親の独立worker `/var/tmp/atok-detail-real-parent-20261020-01/worker/atok-worker`、SHA256
  `1f4a384969aa288a25566d04b5c349bdcddef46cbb0dc6ab8b7710a1e8648d5c`。
  実LE fresh storeの `taishou`／Endで同音語本文を取得、snapshot不変・取得時COMMIT/FORWARDなし・focusoutでnoneを確認。
  証跡は同dir `real-final-01/`。取得済み駅名／単漢字本文の描画と日本語PNGは `cjk-render/`。
  電子辞典本文の本番通信や、実LE→新別窓の全経路を通した実デスクトップ受入ではない。
- 親build／CTest: `/var/tmp/atok-detail-parent-build-20261020-01/`（Qt）、
  `/var/tmp/atok-detail-parent-core-20261020-01/`（Qtなし）。`/tmp` が満杯のため後半は `/var/tmp` 使用。
  既存証跡は削除せず、新出力dirの0775がhelper安全検査に拒否された際は親が作成したdirだけ0700へ変更した。
- 利用者の指示により、用例別窓のsource/test/docsと省入力取得の調査文書を別々のcommitに分ける。
  push／インストールは行っていない。
  repo `build/`、既存 `D AGENTS.md`／swap、製品・実ホーム・入力設定は変更していない。
  別窓の次の課題は電子辞典の構造化輸送と経路別GUI受入。

## 2026-10-20 電子辞典設定の空リスト再表示を修正（最新）

- 利用者の依頼により、電子辞典を保存したのにGUI再表示で一覧が空になり、OKで保存値まで消える問題を修正。
  `src/ipc/dicset_profile.c/.h` と `src/worker/main.c` の狭いGet補正で、Save cacheや製品patchは使わない。
- 原因として確認した経路: contextの辞典名slotが空文字だと製品Getが「取得成功・値なし」と返し、
  保存ファイルへのfallbackを抑制する。どの初期化instanceの配線で空になったかまでは未確定。
- 対象は `[辞書引き]` の日本語辞書１〜３０・英語辞書１〜３０の既知形式のみ。
  `ON/OFF,1,ASCIIの安全なbasename.drt` を、製品Getの `ON/OFF,1,basename.drt,` に変換。
  明示的空値は空枠、missing keyはLE値保持。不正・unsafe profileはE_ENGINE。通常role／検索／他sectionは不変。
- 親独立build: `/var/tmp/atok-edict-readback-parent-build-20261020-01/build/atok-worker`、
  SHA256 `80025619ab58f1b7210844f81dd2e30fda3a7cc79f4d39015f25ad06351fb7ac`。
  coderの最終buildと一致。repoの既存 `build/` は更新していない。
- 親検証: Python182/182、readonly-FOP C suite、新しい電子辞典C fixtureのASan／UBSan（leak検査あり）PASS。
  既存space2例・句読点6例もbulk／既存2context／busy Finish／新workerを含め再試験PASS。
- 純正GUI: `/var/tmp/atok-edict-gui-parent-green-20261020-03/` で両辞典がチェック付きで表示され、
  OK Save／Finish後に再表示して保持。`/var/tmp/atok-edict-gui-off-parent-20261020-01/` で駅名をOFFにして
  保存・再表示でもOFFを保持。親が実widget画面・wire ACK・aenの辞書引きsectionを照合した。
  両ケースの保存storeをコピーし、新しいcontainer／workerから開いて保持も確認した。
- 限界: 実KWin／native Wayland／XWayland・既存実homeは未検証。任意path／別ID／非ASCIIの追加辞典名は
  対応完了を主張しない。他のcodec-3 maskは未修正のため、GUI全体の無変更OKが全設定を保持する保証はない。
  実環境への配置・host設定変更・pushは行っていない。利用者の指示で修正・回帰・関連文書をcommit対象にした。
- `tests/unit/test_edict_readback_worker.c` は `tests/unit/test_readonly_fop.sh` に登録済み。
  詳細・途中失敗・証跡はREPORT末尾。以前のREPORT変更・別窓設計・`D AGENTS.md`・swapは保持。

## 2026-10-19 設定readback／既存context反映の修正（現在の状況）

利用者要請を受け、設定の「保存済みなのに読み戻し・実入力に反映されない」問題を修正した。以下が
**現時点の到達点**で、未完了を含めて明示する。

- **既存input context反映**: `src/worker/main.c`（sha `a6934ae2…`）が、認可済みGUI Finish ACK後に
  内部 canonical Main Finish を通常roleへ fan-out。同一id・SC再作成なし・host focusなし・新wireなし。
  親のCLI（multi-bulk、両 ordinary SC）と**純正installed GTK2＋実Fcitx**（句読点GUI）で独立検証済み。
- **readback（Get）**: `src/ipc/dicset_profile.c`（sha `cf5ce9fb…`）＋`.h`（`fc628bfb…`）の worker GET
  overlay。スコープは**実測2 maskのみ**: `入力・変換/句読点モード`(width4)、`スペースキー全角入力`(width5)。
  **他の codec-3（~20静的推定）は未修正**。live fan-outは維持。Save cache／store書込み／製品patch／
  新wire typeなし。missing targetはLE値保持、不正bit値／unsafe profileは E_ENGINE。
- 親独立: Docker build（readonly／network none／synthetic passwd／UID1000）
  `/tmp/opencode/settings-readback-parent-20261019-01/build/atok-worker` sha `67459033…`、full Python
  **182/182 PASS（16.612s）**、readonly C scope（新 `test_bitmask_worker.c`）PASS。CLI
  `space-multi-bulk-01`／`punc-multi-bulk-01` 全 Get/effect PASS。final matrix
  `matrix-after-readback-01` 75 scalar persistence PASS／150 clean generations。純正GUI acceptance
  `installed_gtk2_pass`、専用 `check_settings_gui_readback.py` が punc `0111` で PASS。
- 限界（未完了を明示）: **他codec-3 maskは未修正**（GUI bulk OKで上書きしうる→**警告継続**）。`space`の
  純正GUI個別検証・実VM/Wayland/KWin/XWayland手動確認は未実施。runnerは診断用 `xdotool windowclose` を
  使用し proper WM lifecycle は主張しない。**新fixは未rollout**（repo／`build/`／workerは旧、利用者VM
  installedも旧）。host install／入力config／製品原本変更／commit／pushなし。sourceは未commit。
- 詳細: `docs/settings-coverage.md`（§5.11／§6）と `docs/evidence/REPORT.md`。

## 2026-10-19 DicUT「終了」ボタン（直接hide）対応：明示AAP Close SETによる終了認可

VM報告（`d46009d`）で、辞書窓下部の製品「終了」ボタンは `delete-event` を出さず製品自身が
`gtk_widget_hide()` を直接呼び、DicUTAux/launcherが `installed-gui.lock` を保持し続けることを確認した。
`src/propertyaux/shim.c` の DicUT限定opt-inブリッジに、`gtk_widget_hide` interposeを追加した。
可視・非transient `GTK_WINDOW_TOPLEVEL` のhideを実hide前にdestroy watch付きで候補記録し、製品自身の
**index5（class 5）AAP Close SET** `[4,0,0xff000000,0]`（ns=0・DicUTAux名）が公開AUX APIで
正常dispatchされたときだけ、最外 `gtk_main`（level1）・他に可視toplevel無し・対象が隠れた条件で
`gtk_main_quit()` を要求する。任意のhide終了・時間窓・widget破棄・kill・XDestroyWindow・flock解放・
status捏造はしない。delete-event（タイトルバー×）は独立・単回の認可として維持し、destroyed targetは
認可しない。create単独／別command／`iv[3]!=0`／string付き／dispatch拒否／起動時hide／入れ子loop／
reenterは終了しない。

公開GTK2 fixtureは **39/39 PASS**（`tests/probe/dicut_close_mock.h` のmock worker peerで公開IIIMCF
API経由にClose SETをforward。mockのackはlifecycle scopeの検査で、真正製品の成功とは区別）。shim mock契約も
PASS。実製品では **Exitボタン経路** のstrict受入を追加（実XTestで辞書窓の「終了」をクリック→
製品/launcher exit1・非残存・実flock再取得→設定GUI→元/別client入力・handoff→idle再作成→worker再起動
保持→2回目もExit）。runner `check_installed_dicut_close.py` は `--close-method {titlebar,exit-button}` で、
タイトルバー経路も同一runner/checkerでstrict受入PASS。verify設定モードの `_finalize` は検証close methodを
実経路2種（`wm_titlebar_button`／`dicuit_exit_button`）に限定し、診断専用legacy `xdotool_windowclose` は
fail-closedで除外する。凍結source `shim.c` SHA256 `ae2d13cd…`、bridge
`libiiimcf.so.3` SHA256 `d8faf479…`。証跡・再現command・
限界は `docs/evidence/REPORT.md` の同節。実KWin/Wayland手動確認、実home/既存辞書、host installは未実施で、
隔離成功を実GUI成功とは扱わない。commit／pushなし。

親の独立最終検証: source `ae2d13cd…` のbookworm再ビルドはbridge `d8faf479…` と一致。
GTK2回帰39/39、全Python単体 **151/151 PASS**。最終runner（`da1e500f…`）で実製品strictを
両経路とも再実行しPASS: Exitは `/var/tmp/atok-x3-exit-button-parent-20261019-02/`、
タイトルバー×は `/var/tmp/atok-x3-titlebar-parent-20261019-03/`。各phase=`installed_dicut_pass`、
unfulfilled=`[]`、DicUT exit1・実flock解放・設定GUI exit0・元/別client入力・handoff復帰・
11.5秒idle・明示worker再起動後の登録語保持・2回目close・uninstall store保持を確認。
途中のタイトルバー `-02` はinstall時ENOSPCでGUI起動前に失敗した記録として保存した。
working-tree監査は既存の `docs/.gui-trial.md.swp` のみを拒否し、同ファイルと `D AGENTS.md` は保持。
今回もcommit/push・host/VM install・入力設定変更なし。詳細と再現commandはREPORT末尾。

## 2026-10-19 `7f16a76` VM再現の修正：delete-event対象ベースの終了ブリッジ

実KWin/Waylandセッションで、先行のinstalled DicUT終了ブリッジがarmされず、タイトルバー×後も
DicUTAux/launcherが生存して `installed-gui.lock` を保持し続けることをVM報告で確定した
（`docs/evidence/REPORT.md` の「`7f16a76` 実デスクトップ再現」）。原因は起動時に可視
非transientトップレベルを走査してarmする方式で、製品が `gtk_main()` 突入後に辞書窓を
`gtk_widget_show()` するため候補ゼロのまま一度もarmされないこと。

`src/propertyaux/shim.c` のブリッジを、`delete-event` emission hookが受ける対象ウィンドウを
記録する方式へ変更した。可視・非transientの `GTK_WINDOW_TOPLEVEL` だけを対象とし、入れ子
`gtk_main`（level≠1）はhook時点で拒否、対象の `destroy` を監視（同時1本、切替時にdisconnect）して
stale pointerを避け、他に可視トップレベルが無い場合だけ最外 `gtk_main` の終了を要求する。
各 `gtk_main` invocationのIDはmonotonic counterと別に保持し、呼び出し前後でactive IDを
save/restoreする。返ったinvocationに属する保留観測はloop scopeでcancelするため、後の無関係な
loopを終わらせない（`reenter`／`nested-then-reenter`）。
kill／XDestroyWindow／lock強制解除／status捏造はしない。lifecycle診断（ready／blocked_*／
quit_main）は `ATOK_IPC_DIAG` 未設定でも既定で出力し、他のIPC traceは既定で有効化しない。

検証（すべて隔離Docker内、repo ro・network none）: `tools/probe/check_dicut_close_lifecycle.py`
の公開GTK2 fixture **14/14 PASS**（main／late-main／late-modal／other-visible／nested／
nested-unwind／reenter／nested-then-reenter／refuse-close／popup／modal／startup／propertyaux／
optout）。
buildは `tools/build_propertyaux.sh` を `atok-x3-test:bookworm` で実行し、bridgeはrepo外
`/tmp/opencode/dicut-close-fix-20261019-04/bridge`（`libiiimcf.so.3` SHA256
`7aebf1f2…`）。shim mock契約（style_queries／
test_shim_contract×3／test_shim_kana×4）もPASS。途中、先行実装（idle時のlevelのみ検査）では
nested-unwindとreenterがrc12、次の版では `nested-then-reenter` がrc12（generation未復元）で
失敗し、いずれも親snapshotで再現された（REPORTに追記）。

親の独立最終検証はPASS。source `src/propertyaux/shim.c` は SHA256
`2f86d8b3d59d2d0ce8c8aebf3090aff532e40d25ffcb7df00b6aa304bf01c5fd` で凍結し、bookwormで
独立再ビルドした `libiiimcf.so.3` は `7aebf1f2…`（開発側 `-04` と一致）。公開GTK2 fixture
14/14、Python unit 149/149（`atok-installed-gtk2:resolute`、ro source/header、tmpfs
`/work/build`、synthetic `/etc/passwd`）、core CTest normal／ASan 各15/15
（`detect_leaks=0`）PASS。実製品の隔離strict受入は
`/var/tmp/atok-x3-delayed-close-parent-20261019-02/` でEXIT0、phase=`installed_dicut_pass`、
unfulfilled=`[]`（close_method=`wm_titlebar_button`、DicUT exit1・非残存・実共有flock再取得、
PropertyAux exit0・非残存、元PID54／window6291459保持、別PID1130／window8388611入力、
idle約11.5秒、worker114→1880の明示再起動と登録語保持、2回目の実WM×もexit1、製品logはstrict
checker通過）。ただし同一のnetwork none／製品ro／fresh store／private Docker Xvfb+openbox／
test public action条件で、物理tray・実KWin/Wayland/XWaylandの手動確認は未実施；隔離成功を
実GUI成功とは扱わない。host install／設定変更／VM操作／commit／pushは行っていない。
報告ブランチの `b05a468`（`origin/report/vm-feedback-20261018`）のREPORT追記は
mergeやcherry-pickではなくpatchで追記取込し、両系統の追記を保持した。最終検証と再現commandの
詳細は `docs/evidence/REPORT.md` の「親の独立最終検証と実製品strict受入PASS」を参照。

## 2026-10-19 追加VM報告の取込・タイトルバー×修正（隔離総合受入PASS）

親独立の最終厳格試験 `/var/tmp/atok-x3-vm-close-parent-20261019-06/` はEXIT0、
phase=installed_dicut_pass、unfulfilled=[]。最終bridge a621d855…。
実WM×でDicUT exit1・非残存・実flock解放→PropertyAux起動／実WM× exit0→元PID54／window6291459
を維持した入力と別PID1132／window8388611の入力・元アプリへの再引き継ぎをPASS。
GTK破棄異常は全製品logで不在。11.5秒idle、worker115→1880の明示再起動後の登録語読戻し、
2回目の実WM×、uninstall store保持もPASS。Python全unitは親独立149/149PASS（scratch境界回帰追加後）。
途中の不足・訂正・証跡はREPORT末尾。実Wayland/KWin／XWaylandは別途利用者の手動確認が必要。

`origin/report/vm-feedback-20261018` の `0e17e23` までfast-forward済み。
[`vm-feedback-20261019.md`](vm-feedback-20261019.md) とREPORTのGit収録証跡要約を転記した。
VM一時領域の生ログ4ファイルはGit未収録で未転記。VMへの追加操作は行っていない。

実openboxタイトルバー×はDicUT窓だけをhideし、純正processとlauncherが生存して
共通GUI lockを保持することを隔離再現した。従来の `xdotool windowclose` のexit1は
BadDrawableを伴う強制X drawable破棄で、正常なWM×終了を示さない。後述の先行受入の
「close成功」はこの制限付きの過去記録として読むこと。訂正と失敗証跡はREPORT末尾に保存した。

実装済み:
- native workerは0700 `generation-XXXXXX/worker.sock` をspawnごとに生成し、旧固定socketを
  live／staleとも削除しない。作成directoryと最初に観測したsocketのdev/inodeを固定し、
  reap後の同一物だけcleanupする。差替え・無関係ファイルを保存する親の追加REDもGREEN。
- handoff保留ログに8つの実条件を取消処理前のsnapshotで出力。入力textなし、barrierは変更なし。
- installed DicUTだけ `ATOK_DICUT_EXIT_ON_CLOSE=1` とし、public GTK delete-event後のhideから
  製品自身のmain終了処理へ戻す。先行gtk_widget_destroy案は製品cleanup順序のGTK警告を
  親が検出したため、outer gtk_main_quit方式へ訂正し隔離受入PASS。kill／XDestroyWindow／lock強制解除は使わない。
  modal／起動時hide／PropertyAux／opt-outは通常どおり。親のpublic GTK fixtureも5mode PASS。
  ただしこの方式は起動時に可視トップレベルを走査してarmするため、実KWin/Waylandセッションでは
  成立しなかった（上の「`7f16a76` VM再現の修正」とREPORTを参照。以下の受入は隔離Xvfb/openboxの結果）。
- 実flock拒否時にlauncher/toolのholder metadataを表示。書込み前にhardlinkを拒否する。

親独立のnormal／ASan CTest各15/15（ASan leak検査なし）、新supervisor＋実LEの
CREATE／FOCUS／KEY／STOPはPASS。証跡 `/tmp/opencode/vm-close-parent-review-20261019-01/`。
元アプリPID/windowを保持したWM×→設定GUI→元／別アプリ入力・登録語再起動保持の
最終結果は、REPORTの後続記録を参照すること。実Wayland/KWinとXWaylandは利用者の手動確認待ち。
既存 `D AGENTS.md`／`docs/.gui-trial.md.swp` は保存し、task変更と混ぜない。

最新VMフィードバック（2026-10-18再インストール後）:
[`vm-feedback-20261018.md`](vm-feedback-20261018.md)。23:38:09のworker切断は新coreなし、
無通信10秒EXIT10経路を隔離再現（GUI原因は未確定）。DicUTはmain未取込ではなくinstalled/native未統合。
利用者は開発環境で修正する方針で、このVMでは追加修正・再インストールを行わない。

## 2026-10-19 開発環境での切断対策・親独立回帰

最終: インストール済みDicUTの厳格な総合受入も親が独立再実行してPASS。
`/tmp/opencode/vm-feedback-parent-review-20261019-01/dicut-gui-02-same-client/`。
日本語入力、登録・一覧・変換、元アプリのPID54／window6291459維持のままの入力復帰、
context破棄後11.5秒idleからの再入力、明示的Fcitx再起動後の新workerでの登録語一覧保持、
製品GUI exit1／worker exit0、uninstall保持を確認。worker PID113→1264、同じprivate storeを使用。
日本語入力はXTestの実KEY→LE COMMIT→受動GTK readbackで検証し、登録fixture充填と分離した。
試験専用menu addonの公開activate API・launcher終了状態記録wrapper・受動GTK moduleを使用し、
実tray操作や実Wayland/KWin確認ではない。全Python unitはDocker内で123/123PASS。
これにより後述の「runner未完」「元アプリ復帰未確認」は当時の経過となった。

`origin/report/vm-feedback-20261018` をfetchし、installer branchへ `b706e55` までfast-forward済み。
完全IPCフレーム間は無期限待機とし、途中のheader／payloadだけ従来の受信timeoutで打ち切る。
実LEでcontext破棄→11秒無通信→新context作成・入力を確認済み。終了診断は
`ATOK_IPC_DIAG=1`で最終要求の時刻・種別、受信errno、close、waitpidのexit/signalを記録し、
Fcitx側の観測待ちはイベントループで非同期に行う。worker死亡時の自動再起動は追加していない。
VMでの実切断原因や別件のFcitx本体SIGSEGVが解消したとは扱わない。

親の独立normal／ASan CTest各15/15、wire 32bit／ASan+UBSan、no-probe NSS実LEの入力／設定保存と
native DicUT Negotiate／権限分離、既存installer回帰はPASS。
`/tmp/opencode/vm-feedback-parent-review-20261019-01/settings-gui-03` で設定GUIの
Save／readback／通常入力同期／close後Fcitx生存／uninstall後store保持も独立再確認PASS。
製品GUI exit1、worker exit0。これは隔離XvfbのPropertyAux回帰で、DicUTの総合受入とは別。
親追加のnative DicUT COMMIT/FORWARD遮断・不正SETのE_STATE検査も修正後PASS。
経過・失敗試行・build metadata条件は `docs/evidence/REPORT.md` の末尾に追記した。

## 2026-10-19 インストール済みDicUT経路（PHASE 2 CORE）

完全payloadのインストール済みアドオンが `atokx3-dicut` actionを登録し、standalone launcher
（`atokx3-tool.py --tool dicut --socket <private endpoint> --owner-pid <PID>`）を専用endpointで
起動できるようにした。IPCは新type 16 `CREATE_NATIVE_DICUT`（worker内 `ROLE_NATIVE_DICUT`）で、
worker起動argv `--native-store /private/store --native-dicut`（6引数、または`--native-gui`併記の
7引数・順序不問）のときだけ有効。環境変数では付与できない。type 13/14はnative辞書roleについても
専用のargv capabilityとpinned native storeだけで認可し、fresh tmpfs attestationや
`ATOK_DICUT_ALLOW_INITIAL_VIEW`を再利用しない。fresh/legacy DicUT（type 12/13/14）と従来5引数
native worker、`CREATE_NATIVE_GUI`（type 15）のgateは不変。native workerのargvは
settings-only起動（`--native-gui`のみ）とdictionary-only起動（`--native-dicut`のみ）を分離した。

検証（すべてDocker内、repo ro／外部assets ro／network none／UID1000／fresh store）:
`atok-x3-fcitx5:resolute`のCTest normal・ASan各15/15PASS（新`fcitx_installed_dicut_menu`、親REDの
`fcitx_installed_scope`を含む）。実LEの `tests/ipc/check_native_dicut.py` は
「explicit capability, legacy rejection and cross-tool isolation」PASS。`make check-ipc`（nested
Docker）はcheck_worker／native_save／native_gui／dicut_negotiate／dicut_permissions／selection
23/23／internal_escapeが全PASS。`check_account.py`（probeなしUID1000）PASS。installed_dicutの
environment/launcher/package/acceptance unitとnative_lifecycle/wire/aux_wire/native_worker_port
もPASS。当初 `test_installed_dicut_runner_review` はFAILだったが、その後の親レビュー修正と
最終総合受入で解消した（上記の最終結果を参照）。

制約: 検証済みは隔離Docker内の実LE IPC・CTest・unitまで。純正tray右クリックからの実起動、
実Wayland/KWin/デスクトップでの辞書操作、既存辞書・実home接続は未確認。
新規の隔離native storeに限った登録語の再起動後保持は上記最終受入で確認済み。
本開発環境への新たなhost/VM installは行っておらず、commit/pushもしていない。詳細は
`docs/ipc-v1.md`の2026-10-19追記と`docs/evidence/REPORT.md`を参照。

## 2026-10-18 VMインストールと固定ユーザー名クラッシュ修正

利用者の明示承認で本VMへインストールし、workerの固定 `probe` identityが原因の起動時SIGSEGVを
修正して、インストーラで撤去・再インストール済み（71ファイルの整合性確認済み）。ユーザーデータ・
Fcitx profile・GTK2依存パッケージは保持。Fcitx5の再起動は利用者が手動で行う。
`src/host/account.h` が実効UIDからNSSアカウント名を取得・検証・複写し、LEのdesktop/UI_USER_NAMEと
workerのfresh attestation／native profile読取が同じ名前を使用する。USER/LOGNAMEには依存しない。
アカウント不明は起動拒否し、socket権限・peer UID・storeのsymlink等の検査は維持する。
`probe` のないUID1000 `vmtester` の隔離コンテナで新 `tests/ipc/check_account.py` による実LEの
入力・確定・native GUI roleのSave/readbackをPASS。単体試験とinstaller回帰もPASS。
修正後のnative Wayland/XWayland GUI入力は未確認。別件のFcitx5本体SIGSEGVは未解決。
以下の「host/VM未承認」は過去時点の記録。詳細・試験の制限は `docs/evidence/REPORT.md` の追記を参照。

## 2026-10-16 インストーラGTK2設定GUI統合（隔離コンテナ検証まで完了）

インストール済みGTK2設定GUIまでの新実装をworking treeへ反映済み。使い捨てDockerコンテナ内の
隔離された実インストールで設定GUIの一巡（設定変更・保存・通常入力・GUI終了後もFcitx生存・
uninstall後のstore保持）まで確認した。ただしnative Wayland/KWin・実デスクトップ・既存の実home・
永続辞書／LE再起動後の保持・全設定項目は未確認で、host/VM installは未承認のまま。

IPC: 新type 15 `CREATE_NATIVE_GUI`（worker内 `ROLE_NATIVE_PROPERTYAUX`）。worker起動引数が
`LE.so sock --native-store /private/store --native-gui` の6引数形式のときだけ有効で、環境変数では
有効化できない。type 11 `NATIVE_SAVE`はこのroleで別opt-in `ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1`
とpinned native storeを要求する。従来5引数`--native-store`／通常3引数のfresh role／従来
CREATE_GUI roleのgateは変更していない。Profile Getの辞書セット補完はnative store rootの
dup fd（`host_native_store_dup()`）で読み、fresh tmpfs attestationは一切再利用しない。
native store上のDicUTは未対応、fresh DicUT経路は不変（native store DicUTは2026-10-19の
PHASE 2 COREで追加。上の新セクション参照）。詳細は `docs/ipc-v1.md`。

担当worker報告: Docker bookwormで `tests/unit/test_readonly_fop.sh`、`test_native_store.sh`、
`make worker check-ipc`、`tests/ipc/check_native_gui.py --worker-binary build/worker/atok-worker`
がPASS（実LEでnative Save／Finish／Get readback、legacy/normal role拒否を確認）。

ただし`check_dicset_compat.py`はexternal caseが`assets()/connector-stores`へ書き込むため、
製品treeが読取専用の条件でEROFSとなり**コマンド自体が失敗**した。これは条件の限界ではなく
製品ro条件とcase要求の不整合による未完了で、fresh部分PASS（`--worker-binary`実行）と
external部分未完を区別し、`make worker check-ipc`を含むsuite全体が成功したとは扱わない。

親の追加実測: bookworm（repo ro／network無効／UID1000／tmpfs `/tmp`・`/tmp/opencode`）で
`python3 -m unittest discover -s tests/unit -p 'test_installed_gtk2*.py'` 3/3PASS、
`python3 tests/package/check_install.py` PASS。親の初回fresh normal CMakeビルド
`/tmp/opencode/installed-gtk2-parent-review-20261016/normal`は13CTest中3FAILでしたが、原因は
「並行編集途中のsource」ではありません。`fcitx_ipc`と`fcitx_installed_gui`は親scratchの`/tmp`が
noexecでmock workerを起動できなかった環境要因、`fcitx_installed_menu`は`/usr/bin/python3`
（`python3.14`へのsymlink）をinterpreter安全検査が誤って拒否していた実bugで、interpreter検査は
statベースに修正済みです。`exec`付きtmpfsで再実測したfresh normal/ASanの14CTest
（`/tmp/opencode/installed-gtk2-auto-20261016/{normal,asan}`、新`fcitx_installed_scope`を含む）は
各14/14PASSです。

installer staging: `stage_runtime.py --with-gtk2 --propertyaux-bridge DIR` が3成果物
（`propertyaux-launcher`, `libiiimcf.so.3`, `libiiimp.so.1`）と純正 `lib/client`（`PropertyAux`）を
stageし、`installed-gui.json`、standalone launcher `atokx3-tool.py`、multiarch lib配下の
`atokx3/gtk2/` を配置する。既定stageはbridgeなしでは拒否、`--propertyaux-bridge`単独も拒否。
launcherはアドオンが起動したAuxServiceのendpoint（private runtime配下`aux.sock`）へ接続し、
private homeとno-session-busで純正GTK2ツールを起動、通常設定は変更しない。
インストール済みアドオンは`ATOK_FCITX_ENABLE_NATIVE`未設定時に既定pathの現行workerとLEを安全検査
（絶対path・最終symlinkなし・rootまたは本人所有・group/other書込みなし・workerは実行可、LEは読取可）
のうえで検出すればnative起動を自動選択（明示`=1`は要求、明示`=0`は無効化、隔離socketがあれば優先）。
設定GUIの登録はこれに加えて安全なlauncherとinterpreterがそろう場合のみ自動で、launcher単独では
登録しません。
GTK2依存preflight（`dependency_preflight.py`）は`ldconfig -p`を調べるだけでパッケージ導入も
`ldd`実行もしない。legacy PangoX sono名`libpangox-1.0.so.0`はUbuntu 26.04の通常packageでは
供給されず、承認済みの別ライセンスruntimeをprivate pathで解決させる必要がある。欠落時は
未インストールとしてpreflightが拒否する。完全に簡単なinstallが成立したとは称さない。

container内の使い捨てDocker imageへ`/`を対象に実インストールする検証は許可済みで、host/VM
installとは混同しない（host package・Fcitx profile・Wayland/X11 session・user dataへ触れない）。
手順・依存・rollbackは `docs/vm-install-test.md` を参照。host/VM操作と実home接続は明示承認まで
行わない。製品配布資産はrepo非収録、commit/pushは行わない。

隔離コンテナ実装試験（2026-10-16最終）: `/tmp/opencode/installed-gtk2-real-20261016-11`（担当）と
同`-12`（親の独立再実行、正式bundle bridge `build/installer-propertyaux`）がEXIT0
「PASS installed GTK2 settings: genuine GUI Save/readback, input, close, uninstall」。
純正設定GUIの起動は利用者環境での実tray右クリックではなく、試験専用Fcitx addonが登録済みの実
action（`atokx3-propertyaux`）を公開API `activate` で呼ぶ。通常入力セッションが保存後のカナ漢
モードを自身のMODE_GETで観測（`engine_input_mode_readback`）し、再表示GUIのreadbackは別sessionから
独立取得してGUI値を通常セッションへ複写しない。設定保持の再表示とuninstall後のprivate store保持は
確認済み。再現command・bridge/座標依存（`fixture`とGTK font依存で一般環境固定を保証しない、
screenshot観測が必要）・host側はorchestrationのみで実CLIはコンテナ内実行という役割分担は
`docs/vm-install-test.md`。

最新source同一の確定結果: 親の`sh tools/docker/check-installer-tests.sh`は3＋19＋2と
`tests/package/check_install.py`が全PASS、最新frame/controller unitを含む全Python unitは87/87PASS。
最新engine mode-sync fix後の親独立fresh normal/ASanは
`/tmp/opencode/installed-gtk2-parent-review-20261016/final-sync-{normal,asan}/`（core build ro repo・
no host home・network none・user1000・tmpfs rw/exec、log `final-sync-{normal,asan}-ctest.log`）で
各14/14EXIT0。先の`final-{normal,asan}`14/14はmode-sync fix前の結果であり、最新buildの結果として
流用しない。既存の未追跡`docs/.gui-trial.md.swp`（本作業の生成物ではない）による
`tools/audit_repository.py --working-tree`のfull監査FAILは未解消のまま保持する。

## 2026-10-15 mainへのinstaller移植状況

installer staging/system install toolingをmain `1ec24b1`を土台に移植済み。
旧先端`3f4d2cf`は`backup/installer-staging-before-main-port-20261015`へ退避。
旧Qt/brokerを戻さず、現IPC v3・AsyncClient・GTK2/DicUT・serial handoffを維持した。
`tools/package/stage_runtime.py`は現行addon metadata・worker artifact・LE・製品server/share/config
を含むstageを作り、core/deだけupdater由来にoverlayする。Qt settings/broker assetsは含めない。
`install_system.py --stage ... --root /tmp/opencode/...`は合成stageによる隔離CLI検証用。
host rootへのinstall/uninstallは実行していない。

追加reviewでCMakeの4 install directory metadataを`cmake_paths()`で読み、multiarchを含む
addon/data/lib destinationsをstage toolへ渡すよう修正。重複key・不正値を拒否するunit test 3件PASS。
CMake metadata生成とcompile時worker既定パスの一致も確認済み。bundle builderは既定
`atok-x3-fcitx5:resolute`、overrideは`ATOK_FCITX_TEST_IMAGE`、worker imageは
`ATOK_TEST_IMAGE`を使う。VM手順は旧Qt提案をhistorical fileへ隔離し、現行ファイルを
fresh-trial限定・VM/system操作未承認・事前gate/rollback中心へ置換した。

Docker `atok-x3-test:bookworm`で新RED test、synthetic isolated installer CLI（rollback、hash/inode、
symlink拒否、/var/run保持、unrelated/user data保持）をPASS。実製品assetをread-onlyでstageし、
最新addonと32bit workerをmultiarch配置した。native起動は明示opt-inのみ、隔離socket経路を優先。
起動待ちは4秒で打ち切り、focus離脱／context破棄時は保留キーと起動世代を無効化する。
native storeではfresh attestation・GUI role／Saveを許可せず、従来fresh GUI経路の検査を維持。
親の独立Dockerビルドで通常／ASan CTest各11/11、native unit2件、installer unit3件PASS。
native supervisor＋実LEのCREATE/FOCUS/KEY/STOPで標準変換・確定・終了もfresh scratch内でPASS。
証跡は`/tmp/opencode/installer-main-port-final-20261015/`。GTK2 GUIはpackage同梱せずfresh trial限定。
host install／VM操作／導入後GUIは未実施で、通常運用readyとは称さない。
`docs/installer-staging-investigation.md`内の旧日付・Qt/broker関連検証は当時の履歴であり、
現mainの機能／検証結果ではない。

更新日: 2026-10-14。プロジェクト名: **ATOK X3 Fcitx Connector**。
最終対象はKubuntu / Fcitx5。まずこの文書、`README.md`、`docs/ipc-v1.md` を読むこと。

## 1. 最重要：移動するものとGitの状態

**IPC試作とこの引き継ぎ文書は、初期コミットに続く追加コミットへ収録。**
`2242ef8` は初期Cアダプターと調査証跡のみ。移動には追加分を含む最新HEADを使う。
`git log -1` と `git status --short` で収録内容・残る変更を確認する。
remote設定・pushは行っていないので、remoteからcloneしても未送信のローカル
コミットは取得できない。

移動には **リポジトリ全体＋`.git/`** をコピーするか、最新ローカルコミットを
Gitで転送する。追加の未コミット／未追跡ファイルがある場合は別途含める。

- 必須: `src/`, `tests/`, `tools/`, `docs/`, `Makefile`, `README.md`, `.gitignore`, `.git/`。
- 不要: `build/`, `__pycache__/`, `tools/probe/*.log`（再生成物）。
- `docs/evidence/` 内の保存ログは必要。**`*.log` を全体から一律除外しない。**
- 元の `investigation/` はリポジトリではない。外部資産と古い診断結果を含む。
- ATOKバイナリ・辞書・製品設定・ユーザーデータ・media/archive・同梱IIIMF
  ソース／ヘッダは、リポジトリへコピー／stage／commitしない。

現環境の場所（移動先ではパスを読み替える）:

```text
/home/khiyowa/ATOK for Linux X3/atok-x3-fcitx-connector/  ← ソース＋証跡＋Git
/home/khiyowa/ATOK for Linux X3/investigation/          ← 外部製品資産等
```

移動先でまず `git status --short` を見て、以下の存在を確認する:

```text
src/worker/main.c
src/ipc/wire.c
src/host/le_host.c
tests/ipc/check_worker.py
tests/ipc/check_selection.py
docs/ipc-v1.md
docs/evidence/ipc-prototype/
docs/HANDOFF.md
```

証跡REPORT中の未コミット状態は文書整備時点の履歴であり、その後ユーザーの
依頼で追加コミットすることになった。実際のHEADとstatusを正とし、無関係な
変更をreset／削除しない。

## 2. 現在地

最新の利用者確認`E3ZxMwMb`: Kateで通常変換・確定→DicUT起動→単語欄で
フロートpreedit表示・変換・確定→Kateへ戻って再入力が成功。指定語の登録と変換も成功との報告。
親が保存logでdbus↔xim切替、IsViewable632x592、登録0x0520002c成功ACKも確認。
実機での1文節・一覧行の詳細・辞書窓close後のtrial継続はこの報告に含まれず、別途未確認。
logのFcitx終了はSIGINT/SIGTERM、従来SIGSEGVは今回範囲で見当たらないが、全close保証にはしない。
フロートはclient-preedit非対応XIM向けpanel fallback。trial終了でfresh辞書は破棄される。
hostの通常起動環境/KWin設定は未変更、commit/pushなし。最新REPORT末尾に記録済み。

最新結果: 真正GTK2 DicUT→XIM→本物Fcitx Engine→実LEの入力受入PASS。
`/tmp/opencode/dicut-xim-engine-input-20261015-17/`でXTest a→snapshot「あ」、Space/Return→
実LE COMMIT「亜」とGTK2 entry readback一致、WM_DELETE_WINDOW後のproduct終了とFcitx生存を確認。
product exit1は明示し、exit0の製品正常終了／全close経路保証とは称さない。workerはproxy EOF0。
検証済み`build/dicut-xim-check-ready-20261015-01/`を通常/診断scriptとCLIの既定へ反映済み。
native/ASan CTest各9/9、公開時のDocker unit22件とmanifest/syntax/diff check PASS。
auditは保持中の利用者editor swapを拒否して失敗、削除/監査緩化なし。
ホストでの入力・Kate復帰・close成功は未確認。新診断trialで手動確認を依頼する。
以下の未実装／検証中記述は前段の経緯で、最新実XIM結果はREPORT末尾を参照。

最新`l3MOfTxo`: handoffでDicUTへのKEY配送は通ったが画面に出ず内部preedit増加。
XIMfocusoutにResetがなく未確定残留、新Kateactivateが先着する順序もありKate復帰拒否。
DicUTを閉じた後FcitxSIGSEGV、未解決。親REDをpanel fallback/DontCommit、XIM取消しと
両activation順序、破棄中UI更新禁止へ拡張しcoderC修正中。
mock native/ASanPASSだけで再度ユーザーへ実機試験をお願いせず、真正XIM統合足場を構築する。
proxy単体はGREEN、GTK2readback observer準備済、Fcitx/Xvfb起動bootstrapは別coder担当。

直列handoff実装済み: 非活性・空入力・FOCUS=0完了・処理/Save/reset等pendingなしの場合だけ、
単一normal LE sessionのまま別frontendへwatcherを引継ぐ。親A→B→A REDはGREEN、
Docker native/ASan Fcitx CTest各9/9PASS、active中の別context拒否は維持。
新stage`build/dicut-handoff-ready-20261015-01/`を通常/診断起動の既定へ更新、旧stage不変。
実worker/純正GUIでのhandoffは未確認。check_dicut_xim_input.pyの統合試験runnerは未実装。
最終auditは利用者の未追跡editor swapを拒否し失敗、削除や監査緩和はしていない。
ホストKWin/環境/自動起動の常用統合と、既知のcontext破棄crashは未解決。

最新`y1wr5MyG`: DicUTのxim activateがEngineへ届いた直後、single-context制限で拒否された
ことをlifecycleログで確認（tracked0/active0/busy0/resetPending0→second context警告）。
原因が絞れたため、親serialContextHandoffTest REDを追加しcoderCに安全なA→B→A切替を委譲中。
単一normal session維持、非活性・空・処理完了時だけ引継ぎ、同時入力の拒否は維持。
Kate明示envは経路限定の暫定試験で、host全体をATOK無効化する安全スイッチではない。
通常デスクトップ統合は別課題、host環境/KWin/自動起動の恒久変更は行わない。

最新続報`1r8Dsu6Z`: XIMenv変更後もDicUT入力不可。KateはQT_QPA_PLATFORM=wayland／
QT_IM_MODULE=fcitx指定時だけ動く。Qt/WaylandとGTK2/X11は別経路。
保存logではFcitx xim addonとGUI im-xim.so読込は確認したが、接続／配送成功は未証明。
Engineのsingle-context制限によるKate→DicUT拒否の可能性をsource調査中（警告はlogに無い）。
末尾normal DESTROY付近にSignal11／libxim UIflush stackもあり未修正。環境変数だけで解決とは扱わない。

最新実機結果: 診断trial `DrDEZakk`は利用者が窓と辞書ファイル名表示を確認。
診断logでもIsViewable632x592を確認したが、旧未表示原因の特定とは別。
新問題はGUI内でATOK有効化できず日本語入力不可。DicUTのsimple/none環境がIMを
無効にしていた。GTK2 XIM→試験FcitxへつなぐDicUT containerlocalenv変更は完了、module/cache確認、
plan/menu/diagnostics16tests PASS。ただし実XIM入力統合runnerは未実装で、入力成功は未確認。
親REDはtest_dicut_planのXIM契約と未達のcheck_dicut_xim_input.py。PropertyAux／host設定は変更しない。

最新依頼: 利用者がPropertyAux時と同様の実機診断採取を逆解析と並行するよう要求。
DicUT専用診断script／metadata-only strace／自窓map・geometry・exit観測を実装中。
従来dicut.pyはGUIcontainerへATOK_IPC_DIAGを渡しておらず、実機ログ不足の一因。
親reviewでbash-c引数転送漏れと終了時だけのtrace保存を追加REDにし、生成command経路と
逐次保存を最終確認中。通常trace無効・payload/画面採取なし・既存stageと隔離を維持。
最終確認済み: `start-dicut-diagnostic-trial.sh`から実機診断可能。
生成commandの引数転送と逐次保存を修正し、Docker26tests PASS、実生成dispatch経由の
Xvfb/default stage確認もPASS（証跡`/tmp/opencode/dicut-startup-diagnostic-20261015-17/`）。
利用者は既存trial終了後に診断trial起動→不具合再現→15秒待機→trial通常終了しtrial名を共有。
窓を閉じられなくてもログは逐次保存される。実機の採取結果はまだ未確認。

最新続報: trial `utOzXy9r`で利用者が確定後に開こうとするとDicUT自体が出ない。
ログ上はGUI起動・初期Get完了、FileListは12件、worker crashや拒否の証拠なし。
可視性は未観測で、通信成功を表示成功とは扱わない。利用者のdisassembler再起動通知を受け、
表示前条件の逆解析を再開し、source側focus／起動差の調査も別に依頼中。
確定とSpace変換・取消しの差は未確定。実機GUI／稼働storeは操作せず、ログだけ参照。

最新の実機問題（trial `gTaPyOwT`）: DicUTのATOK辞書comboと参照が空との報告。
初期Getは完了するがFileListは12件で、登録成功試験の13件と異なる。
成功試験は先に通常文字入力／変換／取消しを行い、今回trialはGUI起動前にKEYなし。
fresh3条件比較ではFOCUSのみ／入力取消しのみは12件、Space変換後のみ13件となり
`atok20u1.dic`が現れた。同trialで変換・取消し後にGUIを開き直す手動確認を案内済み。
証跡は`/tmp/opencode/dicut-trigger-compare-20261015-01/results-04/`。
ホストcomboでの解消は未確認。以下の登録受入PASSはheadless条件であり、
実機の空combo解消を保証しない。稼働trialstoreやホストGUIはエージェントが触らない。

単語登録目標の最終結果（2026-10-15）: 利用者指定の1語について、真正DicUTAux登録・
実LE一覧行・同じworker/通常session100での1文節変換／実commitまでfresh受入PASS。
Space→ShiftRight→ShiftLeftで指定表記全文がreverse-activeのまま、Enterで1件だけ実commit。
文節数は内部fieldではなく公開表示／操作による行動証拠。ホストGUIの登録・入力は未確認。
新stage `build/dicut-registration-ready-20261015-01/`を5artifact照合済み、既存DicUT起動script/
CLIの既定を更新。latest verifierでのfresh証跡はrepo外
`/tmp/opencode/dicut-registration-acceptance-ready-20261015-02/`。
PropertyAux/IPC/native+ASan Fcitx CTestはPASS、全make testはASan DEADLYSIGNAL再発で未完走。
working-tree auditは615files PASS。手動登録手順は`docs/dicut-runtime.md`末尾、hash等はREPORT。
指定語句・raw証跡・辞書はrepo外、実home・既存辞書には未接続。以下は前段の経緯。

DicUT単語登録の検証中（2026-10-15）: 利用者指定の1語を標準辞書セット・固有人他で登録し、
一覧と1文節変換を確認する依頼。指定値はrepo外fixture
`/tmp/opencode/dicut-registration-target-20261015-01.json`に保持し、repoへ転記しない。
真正GUIの登録要求・成功返信と一覧画像は得られたが、同じworkerの登録後変換／commitと
1文節の最終受入はまだ未達。採取loggerのUTF16下位byte整形ミスは修正、通信bytesは不変。
現在は試験用relayのpost timer寿命／時間単位／heartbeatをREDで修正中。プロダクトworkerの
timeoutは緩めない。詳細はREPORT末尾、登録acceptanceは`tests/probe/check_dicut_registration.py`。

最新の利用者確認（2026-10-15）: メニュー起動を案内した後、trial識別子`e3nrMCBK`で
DicUTAuxを表示できたとの報告。実機の初期表示は利用者確認済み。
閉じる・再表示・GUI後入力・辞書編集はこの報告には含まれず、未確認のまま区別する。
使用stage hash・入力アプリ／経路・実ログは未採取。

DicUTメニュー追加（2026-10-15）: 利用者依頼によりFcitx右クリックに
「ATOK辞書ユーティリティ」（action id `atokx3-dicut`）を追加、PropertyAux項目も維持。
専用opt-in/private trial等の起動条件は維持し、実home接続・PropertyAux保存許可は拡大しない。
同時GUIは一つ、閉じてからtoolを切り替える。再表示のログ分離・二重起動拒否・owner終了追従を実装。
新stage `build/dicut-menu-ready-20261015-01/`を5artifact照合済み、DicUT起動scriptの既定を更新。
native/ASan CTest各9/9、menu/plan/evidence unitと直接／AuxService実LE表示回帰PASS。
手動起動は従来どおり`tools/gui/start-dicut-screen-trial.sh`、以後は右クリックから起動できる。
ホストGUIの実操作は未確認、手順は`docs/dicut-runtime.md`、証跡はREPORT末尾。

DicUT初期表示の最新（2026-10-15）: 真正DicUTAux＋実LE＋Xvfbで、worker直接接続と
実AuxService/AsyncClientを使うheadless relay経由の両方がPASS（668×602・IsViewable、
Negotiate＋16初期Get、pending/rejection0）。relayは動的worker session100への対応を照合。
Engine全体をロードした試験ではなく、ホストGUIは未確認。専用stage
`build/dicut-initial-ready-20261015-01/`の5必須artifactを照合済み。
`tools/gui/start-dicut-screen-trial.sh`→別端末の`tools/gui/dicut.py`で利用者手動確認へ進む。
手順は`docs/dicut-runtime.md`。通信はFF/DicUT family単位で広めに許可するため、
書込みを一律拒否する試験ではない。実home・既存辞書非接続、製品ro/fresh/network無効を維持。
編集・削除・取込み・合併は未試験。全make/IPC/PropertyAux・CTest9/9・auditが最終実行PASS、
先行ASan一時失敗の記録も維持。証跡はrepo外`/tmp/opencode/dicut-final-20261015-01/`とREPORT末尾。

辞書ツール入口調査（2026-10-15）: `BasicAux`パレットから辞書ユーティリティ
`DicUTAux`（AUX index 5）、辞書・学習設定は既存`PropertyAux`（index 4）への入口を確認。
取込み・合併はDicUT内、旧辞書変換は別CLI。文書学習の入口は未確認・保留。
DicUT起動後はNegotiateから辞書セット／ユーティリティ状態／学習／辞書一覧等を取得する。
既存PropertyAux bridgeはそのままでは対応しない。実装・GUI起動・辞書編集は未実施。
詳細・未確定点・次の順序案は`docs/dictionary-tools-investigation.md`とREPORT末尾。

最新の利用者確認（2026-10-15）: ユーザー辞書名の接続修正後、純正設定画面の警告が
消えたとの報告。学習は以前から動作しているようで、今回の変更でも特に問題は見られない
とのこと。trial path・入力アプリ・再表示や再起動の個別結果・ログは未採取。
警告解消を利用者確認済みとし、厳密な学習保持の根拠は下記Docker試験と区別する。
実home・既存辞書の永続接続や全GUI操作の保証には拡大しない。

2026-10-15 利用者続報: 純正設定画面で入力方式を切り替えて保存できたとのこと。
trial名・入力アプリ・保存後の再起動保持は未採取。同画面に
OKで閉じる際「ユーザー辞書が設定されていません この辞書セットは学習しません
よろしいですか?」という趣旨の警告が出るとのこと（文言は利用者の記憶に基づく）。
対象は明示的な単語登録ではなく学習。利用者は変換後に学習しているようだと観察しており、
設定画面だけがworkerの学習先を認識していない可能性を調査する。既存ユーザーデータには
接続せず、fresh storeで同一セッション内の候補順変化とworker再open後の保存学習を分けて
検証する。以下の「純正GUI保存未確認」は、この利用者報告以前の検証範囲を示す。

学習調査続報: `tests/probe/check_learning_reopen.py`と
`tools/probe/run_learning_reopen.py`で、単一fresh tmpfs内の別probeプロセスへの
再open後も「幹事」の先頭候補化が保持されることをDockerで確認。CloseDesktop/CloseIF後の
quick exitであり、ELF destructorを含む通常終了や実worker/GUI経路の保証ではない。
初回ENOENTだった`atok20u1.dic`は後続および再openでopen成功。純正画面の警告原因・
画面保存後の学習先整合性は引き続き解析中。証跡とhashは`docs/evidence/REPORT.md`末尾。

disassembler解析続報: 純正画面にはユーザー辞書名NULL/空で警告する経路があり、既存fresh
Get fixtureの`ユーザー辞書=1,`（番号あり・名前空）、`学習=する`と一致する。
GUI向け辞書名不足とLE実学習の食い違いが有力。空名時の純正Saveは当該keyをskipする
分岐を持つ。ただし利用者の今回のGet/Save payloadやGUI保存前後の学習保持は未採取。
警告解消修正・辞書名補完拡大は未実施。解析メモはrepo外
`/tmp/opencode/paux-userdic-warn-20261015/FINDINGS.md`、詳細はREPORT末尾。

接続修正の続報: 同一workerでFOCUS・学習前後も全10セットのGetは`1,`のままだが、fresh
profileにはセット別の正規basenameが存在。GUI known-shape/fresh attestation限定で、実値が
厳密な`1,`の場合だけ安全なprofile値を補うhelperとworker処理を追加。一般lookup・通常role・
Save処理は不変。unit通常/profile ASanと実LE dicset/native Save/userdic Save後学習回帰PASS。
全make testは後の再実行でkana baseline ASan起動失敗があり安定PASSとはしていない。
新stage `build/userdic-gui-ready-20261015-01/`は5 artifact manifest検証済みだが、現時点では
disassemblerによるGUIの解釈・Save整合確認待ちで使用保留。純正GUI警告解消は未確認。
実行証跡・制限・hashはREPORT末尾およびrepo外
`/tmp/opencode/userdic-gui-prep-evidence-20261015/RUNS.md`。

最終照合: disassemblerが純正Get固定format`1,%s`とGUIのbasename decode/Saveを確認し、
profile補完の形式整合を裏付けた。全10セットのexact GUI値Save→Finish→再Get一致、通常role
不変、標準セットinput context再作成後の学習保持がPASS。Docker repository auditもPASS。
新旧stageのmanifest再照合済み。新stageの解析待ち保留を解除し、fresh-store限定の利用者
手動GUI確認候補とした（実GUI警告解消は未確認）。起動は既存native-save launcherへ
`ATOK_NATIVE_SAVE_STAGE="$PWD/build/userdic-gui-ready-20261015-01"`を指定。default stageは不変。
具体手順・制限・停止/戻し方は`docs/propertyaux-runtime.md`末尾。全セットの実変換学習先を
確認したわけではなく、通常終了全体・実ユーザーデータ永続接続も未保証。

最新追記（2026-10-14）: PropertyAux用AuxService、GUIローカルsession 1/2の動的worker
context割当て、GTK2 shim／launcherと読み取り専用guardを統合。コンテナbuild・guard検査、
通常／ASan試験PASS。Xvfbでは製品GUIの表示（720×534、IsViewable）と実LE返信DONE=0を確認。
さらに利用者がfresh trial `MCxOrDYz`のtrixie-diagnostic runtimeでホストXWayland上の
PropertyAux表示を手動確認（ログ：`ff200000/config03/style05/06/wininfoDONE0`）。更新workerで
表示とDONE=0を確認できたことから、以前の表示失敗の主因はworker更新漏れと判断。今回の
成功窓のgeometryは未観測。GUI後の入力確定・STOP/DONE正常停止、native Wayland製品GUI、
設定保存／変更は未確認で、ユーザーデータにも未接続。手順・制限は
[`docs/propertyaux-runtime.md`](propertyaux-runtime.md)。

2026-10-15: 利用者承認済みのsource-compatibilityとして、GUI roleのknown-shape辞書セットGetに限り、実LEの空値または厳密な`""`に対し安全に読んだfresh profile値を補完する。通常role・他key・保存許可は変更しない。`build/dicset-compat-ready-20261015-01/` は最新sourceのaddon/worker/PropertyAux一式、SHA256 manifestを備え、normalおよびASan CTest 7/7と実LE headless回帰がPASS。source-only GUI role profile compatibilityであり、native GUIでの設定保存や、ATOK保存後のFcitx実LE readbackによるmode同期は未確認。製品binaryは変更していない。詳細・手動手順は[`docs/propertyaux-runtime.md`](propertyaux-runtime.md)。

2026-10-15 native PropertyAux save opt-in: 別wire operation 11を追加し、fresh tmpfs GUI role・空preedit・worker直列dispatchを維持したまま04/08/09/0a/0bの構造検証済みraw payloadをLEへ転送する。value semantics、baseline/enum/filter/縮約、mode以外のreadbackは要求しない。実LE ACK/DONEは観測するが全保存内容を保証しない。Docker normal/ASan CTest 9/9、PropertyAux shim tests、native worker build、fresh tmpfs実LEの04 bulk Save/Finish・opaque key readbackと権限gate、headless real Engine/AuxService operation 11 Save/no-op/Finish→mode同期→同じinput contextの「あ」→「ち」実commitはPASS。stage `build/native-save-ready-20261015-01/` は新規CMake configureとworker/PropertyAux buildから作成し、5 artifact `SHA256SUMS` を照合済み。GUI peerはmock protocol clientで、純正GUIの操作・保存結果・GUI後入力は未確認。`tools/gui/start-native-save-screen-trial.sh`のみ明示opt-inで、旧mode-only/default read-only起動は維持。実home・既存userdata・原製品mountへ書き込まない。詳細は`docs/ipc-v1.md`, `docs/propertyaux-runtime.md`, `docs/evidence/REPORT.md`。

利用者報告: 辞書セットは10個で、表示順は標準辞書セット／人名変換辞書セット／郵便番号辞書セット／アクセサリ辞書セット／オプション辞書セット／一文字入力辞書セット／辞書セット7／8／9／0。正規Linuxインストールでは通常表示されるとのこと。connector隔離環境は純正バイナリを用いても正規インストールのIIIMF環境そのものではないため、正規環境でも表示されない・製品不具合と結論せずconnectorの初期化／接続差をまず疑う。今回の補完は既存profileから値を読む限定互換で、純正経路の再現ではない。固定表示名やsynthetic Get値を追加しない。

続報: 利用者がXWayland上で入力後にPropertyAuxを表示し、キャンセルボタンで閉じて再表示する
操作を2回行い、2度目のキャンセル後に入力を再開できることを確認。trial名・入力アプリは未報告。
GUI後の確定文字列一致、STOP/DONE正常停止、native Wayland製品GUI、設定保存／変更は引き続き未確認。

最新（reset競合対応）: 下記idle限定の実装を拡張。処理待ちresetも先行要求をDONEまで読み切り、
内部FOCUS=1→STATE→必要ならEscで取消し確認。旧世代COMMIT/FORWARD/SNAPSHOTとlocal keyを配信しない。
同じcontextへの即時activateは停止せず、取消し中の新キーは最大256件保持し、確認後に直列送信する。
再reset／focus離脱／context破棄はその時点までの待機入力を破棄。通信失敗や取消し異常は停止・再送なし。
通常／ASan/UBSan模擬9競合ケース、実LE headless6ケース、CLI／従来実LE回帰PASS。
利用者はQt6 Kateで今回の対応の成功を確認。個別case内訳とログは未採取で、全frontendの保証ではない。
証跡 `docs/evidence/reset-race-2026-10-05/`。
単一context・inline preeditを標準とする。reset以前の遅延確定は破棄し、LE学習の巻き戻しはしない。

最新reset更新: idle時はSTATE検査し、空なら維持、未確定なら内部Escを1回送り、
COMMIT/FORWARD無し・空snapshot・成功DONEを確認して維持する。重複resetは集約。
focus離脱時FOCUS=0は取消し完了後へ延期する。処理待ちreset／完了前の入力・focus復帰は停止。
通常／ASan/UBSan、fresh store実LE＋headlessで取消し・focus復帰・再入力確定までPASS。
空resetは利用者GUI確認済み。未確定focus離脱時の消去と復帰後の再入力・確定も利用者が確認。
ケース内訳／全frontend／即時復帰は未確認。過去の停止記述は当時の状況。
証跡 `docs/evidence/reset-cancel-2026-10-05/`、手順 `docs/inline-lifecycle-investigation.md`。

最新追記（2026-10-05）: 以下の最小試作記述は当初時点のもの。
候補一覧・クリック・ページ操作は追加済みで、利用者の実GUI成功報告もある。
Backspace→矢印／ページ／modifier→文節強調・伸縮→候補コメント・同音語用例を追加。
追加分はfresh store実LE headless／模擬suiteで確認済み。利用者が用例を含む追加機能一式の
実GUI動作を確認した（アプリ名・Wayland/XWayland/toolkit経路の詳細は未採取）。
同音語用例は`taishou`の候補でEnd表示／Shift+End非表示を実証した。
現wireはv3（preedit decorationと候補コメント追加）。worker／addon／Python clientを
同時再ビルドし、新規trialを使う。詳細は `docs/fcitx5-prototype.md` と `docs/gui-trial.md`。
inline preeditは標準動作。通常／ASan headlessで表示状態とcaret／feedback、
deactivate時の表示消去・合成commitなしを確認。利用者がQt6 Kateで実GUI表示を確認。
focusを外すとfrontend reset未対応でworkerが終了し、trial supervisorがFcitxへSIGTERMする挙動も
ログで確認（Fcitx SIGSEGVではない）。reset／取消しの安全な意味付けは未解決。単一context制限は維持。
2026-10-05にユーザー再開指示で入力中クラッシュを調査。ホストFcitx5 5.1.19の
SIGSEGV coreを2件確認し、XIM/InputContextのUI flush経路まで追跡したが、根本原因は未確定。
Docker worker終了はFcitx crashと同秒で、trial controllerが片側終了時に他方を止める。
詳細は `docs/evidence/fcitx5-crash-2026-10-05/README.md` とREPORT追記。

```text
Fcitx5 64bit C++ addon（単一contextのheadless試作済み、実GUIは未検証）
             │
Unix domain socket IPC v1（GUIなし試作済み）
             │
32bit C worker（独立実行形式、試作済み）
             │ 公開LE/IML ABI＋ATOK固有AUX payload
外部のATOK X3 LE / up2 core・de / 辞書
```

workerは診断用interpositionやATOK内部関数の直呼びを含まない。IIIMFの参照IML
実装とABIヘッダは外部treeに依存する。製品コードを置き換えたわけではない。
`RTLD_LAZY`を使用する。`RTLD_NOW`には未解決シンボル問題があり、変更しない。

今動くのは**fresh storeの隔離コンテナでのCLI入力とFcitx5 API経由のheadless入力**。
ホストFcitx5への登録、Kubuntuの実GUI入力、実ホームの設定／ユーザー辞書への接続、
自動起動、インストール、パッケージングは未実装。

2026-10-05の追加: 既存Docker回帰分を `4a1f523` にコミット後、
`src/fcitx5/`、CMake、Ubuntu 26.04 / Fcitx5 5.1.19のDockerビルドを追加した。
nonblocking IPC、限定キー変換、panel preedit、LE commit、未消費キー返却、
障害時の無効化とheartbeatを試作。候補UI・複数context・汎用resetは未対応。
詳細・再現手順・制限は **`docs/fcitx5-prototype.md`**。
ホストにはFcitx5未導入（APT候補5.1.19-1）で、エージェントのsessionはTTY。
その後、利用者がFcitx5とQt/GTK frontendを導入し、KDE Wayland上の稼働を確認した。
GUI試験の手動手順は `docs/gui-trial.md`。通常configを変更せず専用profileを使用し、
`tools/gui/worker.sh` でsingle-useのfresh store workerを起動する。実GUI入力は未検証。

### 検証済み

- adapterとframing単体: 32bit、およびnative ASan/UBSanでPASS。
  sanitizerは製品コードやworker全体を検査したものではない。
- IPC越しの選択／状態遷移: **23/23**。
  probeのRESET no-op試験1例は除外（IPCにはRESETがない）。
- 学習で候補順が変わる同一session反復: **20/20** current候補とcommit一致。
- 実LEの2session: Aの「幹事」、Bの「箸」を未確定保持してfocus往復、確定先も一致。
- 非表示cacheの操作拒否、Esc取消し／Enter forwarding、session再作成、16session上限。
- 不正frame5種類: 切断・worker exit=10。
- 既存probe: 選択24/24、AUX交渉14/14、反復20/20、2session試験も成功。

証跡: `docs/verification.md`, `docs/evidence/ipc-prototype/` とSHA256一覧。
旧176ログは `docs/evidence/logs/`。調査の詳細は `docs/evidence/REPORT.md`。
REPORTは時系列で、初期Darwinの記述・否定結果・無効試験も残してある。
旧workspace相対パスが載っていても、その資産をGitに収録したという意味ではない。

## 3. GUI / Wayland / Fcitx5が必要な範囲

| 作業 | GUI | Fcitx5 | Wayland |
|---|---|---|---|
| worker／framing／IPC／キー変換の単体検証 | 不要 | 不要 | 不要 |
| C++ addonのビルド／API確認 | 不要 | 開発ヘッダ・ライブラリが必要 | 不要 |
| 候補UI・preedit・commit・focusをアプリで確認 | 必要 | 稼働中の本体・frontendが必要 | X11でも初期検証可 |
| KWin/Wayland・nativeアプリ・XWaylandの実入力 | 必要 | 必要 | 必要 |

**Waylandがないから開発が止まるわけではない。** ただし最終対象での実入力は
実際のKubuntuセッションで確認する。Fcitx5はnative Wayland、XWayland、toolkit
frontendで経路が異なるため、1つのアプリの成功を全経路の成功としない。

移動先ではOS、CPU arch、session種別、Qt、Fcitx5の版・開発パッケージを記録。
`XDG_SESSION_TYPE`, `WAYLAND_DISPLAY`, `DISPLAY` は参考になるが、稼働中の入力経路も
確認する。必要なパッケージはそのKubuntu版で確認して導入する。
候補はGCC multilib、make、Python3、Docker、およびFcitx5のcore/config/utils開発
パッケージ、CMake、C++ compiler。CMakeのaddon targetは追加済み（DockerではC++20）。
未確認の環境変数設定やKWin入力メソッド設定を一律に上書きせず、既存設定を記録する。

## 4. 外部資産と初回再現

利用者が別途持ち込む外部tree（**リポジトリ外**）:

```text
external-investigation/
  root/usr/lib/iiim/le/atokx3/atokx3.so
  root/opt/atokx3/                  # base server librariesと必要な辞書等
  root/etc/opt/atokx3/              # 製品設定
  update/opt/atokx3/lib/server/     # up2 core/de
  source/trunk/include/            # IIIMF ABI headers
  source/trunk/iiimsf/lib/iml/      # 参照IML実装
```

製品を利用者が別途用意する前提。元バイナリを上書きしない。
up2のcore/deだけを外部runtimeコピーへoverlayする既存方式を維持する。
`connector-runtime/` は再生成可能。実ユーザーデータや過去のnamed storeを
初回試験へ持ち込まず、fresh storeを使う。保存時／配布時の権利確認は別途必要。

リポジトリrootで:

```sh
export ATOK_EXTERNAL_DIR=/absolute/external-investigation
export IIIMF_SOURCE_DIR="$ATOK_EXTERNAL_DIR/source/trunk"

make test
make probe
make worker
make check-ipc
make check-probe
python3 tools/audit_repository.py --working-tree
```

順序に注意: **`make worker`だけではruntimeを準備しない**。
`make probe`が準備する。probe自体を作らないなら先に
`python3 tools/probe/prepare_runtime.py` を実行してからworkerをビルドする。

現在の試験環境依存:

- Linux x86_64 + `gcc -m32`が使えるmultilib。ARMへそのまま移せない。
- ホストの `/lib32`, `/usr/lib32`, `/lib32/ld-linux.so.2`。
- Dockerアクセスと**既存** `python:3.11-slim` イメージ。
  runnerは `--pull=never`、依存物の自動取得なし。移動先で別途準備する。
- IPC runnerは**host UID=1000**を要求し、workerも1000。異なるUIDなら、
  runner・passwd fixture・tmpfs所有者を整合させる変更が必要。
  socket権限／peer UID検査を緩める回避はしない。
- `/tmp/opencode/` にprivate socket用一時directoryを作る。
- runnerはnetwork無効・製品mount読取専用・ユーザーデータtmpfs。
  外部runtimeの準備先は `connector-runtime/`、`ATOK_RUNTIME_DIR`で変更可能。

失敗したら先に環境差を確認。生成logは `build/ipc/` と `tools/probe/*.log`。
保存証跡を上書きしない。ビルド結果は移動先で再生成する。

## 5. 再調査せず引き継ぐべき判断

- LEホストは32bit C、Fcitx5 addonは64bit C++、IPCでプロセス分離。
- commitは**実LEのIMM_COMMITだけ**。候補cacheから文字を作って確定しない。
- focus・候補visibility・cache・ordinal・preeditをsessionごとに分離。
  page取得だけでは候補UIは開かない。非表示／範囲外選択を拒否。
- BasicAux最小identityでtested lookupは動く。focus切替で所有先を明示的に再登録。
  別AUX所有sessionからの汎用routingや並行dispatchを確認した結果ではない。
- ResetSCはこのLEではno-op。NULLを取消し成功と解釈せず、hideも取消しではない。
  frontend resetの意味は別途設計する。
- 学習で候補順は即変化。反復試験では現在の候補とcommitを比較。
- IIIMF keyCodeとX11 keysymを混同しない。
  Upは `(keyCode=0x26, keyChar=0xff52)`、英字はuppercase code/lowercase char。
- wireの文字列／caretはUTF16単位。Fcitx5のUTF8やcursor APIへ明示的に変換。
- callback operandは借用値。IPCへはcopyし、pointer／ABI structを送らない。
- `--lookup-bridge`／`--select-ex`は否定的診断実験。修正として採用しない。
- 明示的lifecycle＋`_Exit`は試験上の終了回避であり、修正ではない。
  入力中crashは2026-10-05に調査再開。ホストFcitx5のSIGSEGVを2件確認したが、
  addonの関与／根本原因は未確定。Ubuntuのcrashを根拠なくIIIMF／ATOKのせいにしない。

## 6. 接続計画と次の作業

以下の1〜4は当初の計画。2026-10-05に移動先CLI回帰、対象API／Docker環境、
最小C++ addon＋非同期IPC＋単一contextのheadless実LE接続まで実装・検証した。
現wireの10秒timeoutには2秒間隔のidle STATEで対応し、worker自体は変更していない。
次は候補UI／複数contextを追加するか、利用者の承認後に実GUIの初期試験へ進む。
汎用resetは未対応で、frontend reset要求時は試作接続を停止する。

1. 上の環境確認とCLI回帰を移動先で実行。失敗したらaddonへ進む前に切り分ける。
2. Fcitx5 API／実session設定を確認し、user/config mappingとキー変換を設計。
   workerは今は固定user `probe`・試験desktopで、local_fopはsandboxではない。
   当初はfresh store／隔離workerのままaddon試作をつなぐ。
3. 小さなC++ addon＋IPC clientを作る。入力context→session ID、focus、キー、候補選択、
   preedit、commit、未消費キーを対応させる。
4. 現wireは同期・1接続・最大16session、各I/O timeout=10秒。
   Fcitx5のUI/event loopをsocket待ちで止めない設計が必要。
   FORWARDで元キーを二重送信しない。worker障害時は状態を無効化し、DONE不明の
   transactionを自動replayしない（重複commit防止）。再接続／supervisionは未実装。
5. Kubuntuでtoolkitのnative WaylandアプリとXWaylandアプリを分けて試験。
   候補クリック、数字／矢印／ページ操作、Esc、Enter、アプリfocus往復、2contextを確認。
   既存Fcitx5設定や他IMEを壊さず、製品／ユーザーデータの安全境界を維持する。

未完成: conversion status export、候補コメント／属性／feedback、その他AUX、
汎用reset、全modifier／キー、長時間安定性、学習保存中断の耐久性、通常GUIの全互換。
公開ライセンスもまだ未指定。外部IIIMFコードを将来vendorするなら別途ライセンス確認。

## 7. 新セッションに貼る開始文

```text
ATOK X3 Fcitx Connectorの続きをお願いします。
まず docs/HANDOFF.md, README.md, docs/ipc-v1.md を読み、git statusを確認してください。
32bit C workerとUnix socket IPCは試作・回帰済み、64bit Fcitx5 addonも最小試作済みです。
docs/fcitx5-prototype.mdを読み、headless検証と実GUI未検証を区別して続きを進めてください。
製品バイナリ・辞書・ユーザーデータ・同梱ソースはリポジトリへ入れないでください。
終了・入力中crashは証跡を調査済みだが根本原因未確定。実ユーザーデータへの接続はまだ行わず、
fresh storeの隔離検証から始めてください。調査成果は docs/evidence/REPORT.md へ追記。
```

## 2026-11-18 schema 2 二語連鎖 実LE確認（R7）

- `/tmp/opencode/spanlink-chain-r7-20261118/evidence/r7-summary.json` に記録された実LEの一試行で、q26 request 15のroot（selected index 0）から非選択source 2へ、schema 2要求1回・2語「的[4]→的[2]」を送信した。116は1件、schema 2/result=1、最終語「的[2]」、DONE 0、ERRORなし。q26後と連鎖後のsnapshotは一致し、続くSPACEもDONE 0、115なし、ERRORなしで成功した。worker SHA-256は `4f1dbdb4d09cbe0fe424cd4a7977b8d30a981c9d4b889213f5a127a3273e3a59`。
- fresh store、networkなし、rootfs read-only、capability全削除、no-new-privileges、UID/GID 1000、製品runtime読取専用、実home・GUI不使用はrunnerの設定記録で、独立測定ではない。store_changed_count=3。1試行限定である。
- R6は同一q26 rootへの別々の一段要求2回であり、二段連鎖成功ではない。実GUI、実LE失敗系、type 27音声111は未確認。Docker32 FOP全体exit 0および合成試験成功は実LE結果と区別する。CMake clean buildはcmakeがなく未検証。FE page ledgerは対象外。
- `docs/ipc-v1.md` のschema 2記述を現状へ更新。未commit。既存証跡は上書きしていない。
## 2026-11-21 校正spanリンクの同一タブ反映／破棄時UI更新抑止（未commit）

- HEAD `4cd8bec`、開始時worktree clean。実機報告は「まとをえる」End q26 schema2で、q26 `span-only:N`とq27 `electronic:N`のID差によりviewerが別タブを追加する症状、およびFcitx classicui flushのSIGSEGV疑い。後者は破棄中InputContextへのstatus-area UI更新が候補だが、原因確定ではない。
- `destroyContext()`では破棄直前のInputContextに対しquarantine actionのremove／UI refreshを行わず、状態値だけを失効させる。他の解除経路は変更しない。Fcitx実機での解放順序・SIGSEGV再現は未確認。
- q27成功結果のpageTokenが認証済みspan page (`span-page-`／`span-result-`)に由来し、クリック時のsource slotがまだ同一のときだけ、結果をそのタブ位置へ適用する。detailTabs側のtab情報も対応slotで更新する。通常辞典・explain link、legacy viewer、取消／miss、音声処理、Escape動作の変更はしない。root／multihopのpageToken・revision・branch認証は既存契約のまま。
- 追加Qt fixtureは、span q27結果が新しい電子辞典IDでもクリック元タブ数・位置を維持し、結果ページから次リンクへ進めることを確認。旧実装REDは追加assertで別タブ数増加により失敗。Docker `atok-x3-fcitx5:resolute`内のDebug Qt fixtureと補正span schema2 Engine関連12 CTestは成功。ASan/UBSan版も同12件成功。コマンド出力は作業時のDocker一時領域内で、保存ログではない。
- q27 `E_STATE`／旧worker `E_REQUEST`のfixtureではnavigation cancelと自動Escapeなしを確認。Engineは後続キーイベントを受け付けるが、`E_STATE`で入力隔離された実workerがそのキーを処理できる証明ではない。実workerでの復元証明・隔離解除を新たに試していないため、安全な通常入力継続は未確認。隔離境界、復元検査、worker復旧処理は緩めていない。
- 実LE、実Fcitx／classicui、GUI、store操作なし。誤用訂正リンクの実機再現・修正確認、SIGSEGVの原因特定、隔離状態の実復元は未確認。残留リスクとして、破棄中status actionの実Fcitx所有権、同一辞典IDが別source slotに重複する場合のタブ選択挙動、実GUI上のbranch遷移がある。stage／commit禁止。

## 2026-11-21 破棄UI flush REDとsource slot衝突回帰（未commit）

- `test_client.cpp`の既存破棄fixtureを拡張し、隔離actionを実際にInputContextへ付けたうえで破棄を行う。破棄後の`InputContextFlushUI`通知、Engineのaction所有・新Contextへの誤継承、同一actionの新Contextでの再利用、deactivate／同Context再activate後の再装着を直接検査する。
- **RED/GREEN**: `destroyContext()`を旧`clearInputQuarantineStatus()`に一時的に戻したDocker Debug版`fcitx_ipc`は、破棄後のstatus-area UI flush検査で失敗（CTest 0/1）。状態のみ失効する実装に戻した後はDebug／ASan/UBSanとも対象CTest（`fcitx_ipc`＋span schema2 Engine 12件）**13/13 PASS**。複数Context、action再利用、deactivate／同Context再activateも含む。
- Qt fixtureに、初期選択でない2番目のspan辞典からのリンク、同じ`electronic:0`へ解決するsource slot衝突、2タブの反復・切替後にそれぞれ異なる本文／pageTokenから次リンクを送るケースを追加。global slotからdetail group indexへの対応が矛盾すれば別entryへ誤適用せず破棄する。独立index検査はglobal slot 2→detail index 1と重複IDを確認。実画面fixtureでは2番目sourceのroot receipt、各q27結果のack、重複ID生成後に両タブから別pageTokenでリンクすること、非対象タブ切替で余分なroot ackを出さないことを確認。最終変更後のQt Debug／ASan/UBSan fixtureは成功。
- これらはheadless模擬InputContextとviewer試験であり、実Fcitxのstatus-area解放順やclassicui障害原因の確定ではない。実LE・GUI・store操作なし。workerは変更していない。stage／commit禁止。
## 2026-11-23 Type 22 出力ID欠番の修正（未commit）

- WorkerのType 22 (110) の応答において、表示不可能な辞書をスキップした後のIDを、設定順のインデックスではなく、実際の応答内での位置に基づいて採番するように変更しました。Slot IDも同様に、表示位置に対応させています。通常候補、Type 21、`main.c`のwire ID連番検証、およびFEの連番検証は変更していません。
- RED/GREENテスト結果: 先頭の辞書をスキップするfixtureにおいて、以前はIDが `electronic:1` となるため root が公開できない問題がありましたが、修正後は `electronic:0` として root を公開できることを確認しました。中央の辞書をスキップする3辞書fixtureにおいても、表示ID `electronic:0` および `electronic:1`、2件のroot slot、および source index 1 からの q27 成功を確認しました。既存のFEにおける契約外ID欠番拒否のfixtureは維持しています。
- Docker `atok-x3-fcitx5-m32:resolute`（ネットワーク無効、UID 1000、IIIMF source read-only）にて、`tests/unit/test_readonly_fop.sh` 全体が正常終了（exit 0）することを確認しました（plainおよびASan/UBSan loopを含む）。別の Docker `atok-x3-fcitx5:resolute` Debug build では、`test_detail_engine --end-hidden-span-q22-gap` もPASSしました。`git diff --check`成功。
- 本修正適用後のfresh隔離実LE (`type22-midskip` / `type22-realish-mid`) における実存anchorの確認、およびEscape前KEYは未実施です。過去の `/tmp/opencode/recon-type22-chain-restore-final` 証跡は再利用・上書きしていません。実GUI、実ユーザーstore、stage、commitは未実施です。
## 2026-11-23 Type 22 欠番修正後のfresh隔離実LE確認

- 既存証跡を上書きせず、runner/probeを `/tmp/opencode/recon-type22-dictionary-gap-followup-20261123/`、`...-retry/`、`...-nonroot/` へ新規コピーし、probe変更はrepo外だけで実施した。各runはfresh tmpfs storeを使用。runner設定はnetwork none、read-only rootfs、UID 1000、cap-drop ALL、no-new-privileges、repo・製品・辞典・runtime・IIIMF sourceのread-only mount。GUI、Fcitx、実ユーザーstoreは使用していない。これはrunner設定記録であり、独立測定ではない。
- source SHA-256: `worker_dictionary.c` `7cb9cc523ecfb085cefdb90ec95581f8bb7eaa4e0c800ca49517352411d33a11`、`main.c` `6b2dc1b82b4e6bc08cbd54ba80ef205e77f1ca8dc7dd6a07efc83c23bc68f7e3`。両成功runのworker SHA-256は `7a699f20c7967dd3594b9f63c3f00f56de7e39127724be781452fe82710c3357`。LE/core hashは `ada9d83d...`／`b4f1f555...`。詳細なpreflight/result/logは各runnerの `out-type22-{midskip,realish-mid}/` に保存した。
- `type22-midskip`ではschema 2／flags 1のq22が表示ID `electronic:0`（広辞苑）・`electronic:1`（新明解）の2件を返した。実在anchor「的[4]」を使ったsource index 1のq27はresult=1で、同じrootの「的[4]→的[2]」2-hopも成功。別のfresh runではsource index 0・anchor「的所」のq27もresult=1。selected root sourceとの関係は独立に観測していないため、非rootとは断定しない。
- 同modeの各q22/q27、Escape前の`a` KEY、EscapeはDONE 0で、quarantine_countは0。`a` KEYはCOMMIT 1で受理された。
- `type22-realish-mid`ではatokki/KOUJIEN/MYPAEDIA/SINMEIKAI/NIKKOKU/GENIUSJEを設定し、MYPAEDIAを中央slotに置いた。schema 2／flags 1のq22は5件を `electronic:0`〜`electronic:4` で返した。実在anchor「的所」を使ったsource index 1のq27はresult=1、DONE 0、quarantine_count 0。別fresh runでEscape前の`a` KEY（DONE 0、COMMIT 1）とEscape（DONE 0）も確認した。
- `realish-mid`の別試行ではq27自体はresult=1だったが、結果本文に後続anchorがなく、chain actionがAssertionErrorで停止した。この失敗runでは後続KEY/Escapeを実施していない。別runner copy／fresh storeのretryでchainを外し、q22→q27 1-hop→`a` KEY→Escapeを確認した。midskipでは2-hop chainに成功している。いずれのrunでも115は未観測。
- q22/q27のstore diffは追加・削除・変更なし。`a` KEY後に変更されたのは各隔離tmpfs store内の `users/probe/atok20u1.dic`。実GUI、実ユーザーstore操作、stage、commitは行っていない。
