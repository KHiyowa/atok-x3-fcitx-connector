# ATOK X3 Fcitx Connector

2026-10-30: 同音語用例・電子辞典の表示／送り／非表示をATOKの通知へ接続。End固定の横取りをやめ、送りは解説を含む統合タブを1つ進めます。workerとアドオンの同時更新が必要です。親独立のDebug／ASan・UBSan回帰は各193件、Qt表示関連は11件すべて成功。隔離実ATOKでは通知契約を確認済みですが、再割当キー・複数辞典の選択復元・実GUIは別途[手動確認](docs/window-actions-desktop-test.md)が必要です。[引継ぎ](docs/HANDOFF.md)も参照してください。

2026-10-30: 保存した入力文字種が全角英数・半角英数の場合、Fcitx側もカナ配列ではなく英字キーを送る連動を追加。かな文字種へ戻すと漢字入力モードに従う配列へ復帰します。ATOKは有効のままで、キー操作による一時的な文字種変更の常時追跡は対象外です。実GUI確認は利用者による[手動確認手順](docs/character-type-desktop-test.md)を参照してください。

2026-10-25: 変換キーを押す前の省入力・推測候補に初期対応しました。確認済みの単一候補をFcitx標準候補窓へ未選択で表示し、クリック時はATOK自身の確定処理を使います。複数候補・独自キー操作は未対応。DockerでDebug／ASan各122件、C32回帰と隔離した実ATOKの候補取得・確定・二重選択拒否を確認しました。実デスクトップでの受入は未実施です。[対応範囲](docs/prediction-investigation.md) と [利用者による実機確認](docs/prediction-desktop-test.md) を参照してください。

2026-10-24追加: KWin配置ONの詳細窓は、初回表示前に新しい位置情報を待ってから配置・表示します。取得不能時は最大1秒で固定位置へ戻します。実機での初回ちらつき解消は目視確認待ちです。

2026-10-24: 非表示Endの詳細窓が定期STATEで閉じる問題を修正。KWin配置ONのbuildでは、候補窓がないnative Wayland v1／classicui経路に透明anchorを追加しました。実KWin 6.6.6の隔離試験でcaret／窓移動への追従と候補相当窓への復帰、Debug／ASan各110件・Python239件（2 skip）の成功を確認。実製品＋Kate／KonsoleのGUI受入は利用者確認待ちです。[手動受入](docs/detail-window-desktop-test.md#非表示endのwayland-anchorを実機確認する際の手順) と [配置診断](docs/electronic-detail-report.md#native-waylandの配置非表示endを調べる) を参照してください。

辞典entryに含まれるMP3／WAVは、1件4MiBまで、利用者の明示クリックで別プロセス再生します。同時1件とし、候補変更・タブ変更・窓終了で停止します。親独立Docker試験はDebug95/95・ASan/UBSan95/95成功。2026-10-24に利用者から実音声再生の成功報告がありました。入力経路・形式別や全停止境界の実GUI受入は引き続き別途確認します。再生にはUbuntu／Debianの `ffmpeg` パッケージが提供する64bit x86-64 `/usr/bin/ffplay` が必要です。installerはsystem rootへの適用前に存在と形式を確認しますが、パッケージの自動導入は行いません。製品試験用Docker runtimeの依存取得はイメージ作成時のみです。

2026-10-22: 追加電子辞典の読み取りを汎用化。辞典名・拡張子・要求token・観測済み件数への依存を除き、書き込み拒否と形式・サイズ・応答照合を維持しました。隔離Docker／Xvfbで `KOUJIEN.DRT`（広辞苑 第六版）のGUI追加・有効化・保存・設定再表示・井桁の本文取得を確認。CTest 53/53、Python 220件（2 skip）、C32・ASan/UBSan回帰はPASS。実デスクトップへの導入・入力経路別受入は別途必要です。証跡と試験ハーネスの誤判定に関する訂正は `docs/evidence/REPORT.md` を参照してください。

2026-10-22: 電子辞典リンク・異体字参照・CONTENTS表示とタブ名追従に対応しました。駅名／異体字のリンクは候補や入力文字列を変えずに辞典内を参照し、地図リンクは明示クリック時だけHTTP(S)を開きます。親独立Docker CTest 53/53、Python 220件（2 skip）、readonly C32／ASan/UBSan、fresh-store実LEの多段参照・同語再検索・該当なし後の復帰・全57候補回帰はPASS。実Wayland／XWaylandのGUI受入とホスト導入は未実施です。手順は `docs/detail-window-desktop-test.md`、証跡はREPORT末尾を参照してください。

2026-10-22: 電子辞典本文queryでprepare後に無効化されたslotを復元してE_ENGINEとなり、収集済み本文まで失う問題を修正。旧workerの全候補試験ではno-hit候補でworker exit 139も再現した。親独立Docker C32／ASan／CTest 50/50／Python 220件、fresh-store実LE全57候補（normal・全name空注入）のmarker／本文整合・later-page本文・入力／注釈不変を確認。齋本文は旧worker scanでも取得成功しており、利用者報告を実GUIで再現したとはしていない。native Wayland／XWayland GUI確認は未実施。手順は `docs/detail-window-desktop-test.md`、詳細は `docs/HANDOFF.md` とREPORT末尾。

2026-10-22 用例・電子辞典別窓: 選択中の同音語グループ全件を単一の「同音語情報」タブにまとめ、最大10件の電子辞典本文とともに読み取り専用IPCで別プロセスのQt6 viewerへ渡します。グループはLE cache順の非空項目で、ページ外の項目も含みます。グループ上限20はconnector-local safety capacityで製品仕様の上限ではありません。21件以上は群全体を抑止して既存詳細を閉じ、入力workerを継続します。54候補すべてを取得するものでもありません。電子辞典タブは設定順を保ち、LE内部の順序変更に影響されません。
表示モードはATOKのプロパティ設定 `[入力・変換]` で選択します。「同音語用例の表示」と「同音語用例の遅延表示」の組合せを使い、Fcitxアドオン設定には表示ON/OFF項目を設けません。旧 `ShowExampleWindow` 設定値は無視されます。設定値が未保存で空の場合は「する（自動）」を既定候補として扱います。

| ATOK設定 | 動作 |
|---|---|
| 表示「しない」 | 詳細を取得・表示せず、Endも通常のATOKへ渡します（遅延表示の値は問いません）。 |
| 表示「する」＋遅延「しない」 | 初回は自動表示せず、候補窓でEndを押すと即時表示します。表示後は候補移動に追従し、Endはタブ切替です。 |
| 表示「する」＋遅延「する」 | 初回は選択後約1500ms静止すると自動表示します。Endによる即時表示も使えます。 |

Manual／Automatic設定で、候補窓が非表示でも変換中の現在候補が保持されている場合は、明示的なEndで用例と取得可能な電子辞典の詳細を即時取得・表示します。End以外での自動表示は行いません。commit／取消し後、focus喪失、候補page不整合、取得不能では表示せず、設定Disabled／Unknown／Failed時は従来どおりEndを通常処理へ渡します。非表示時Endの隔離試験は利用者の実デスクトップ受入を代替しません。
初回Space直後など候補ページがまだない状態は、現在の変換語を対象に電子辞典を取得する専用経路を使います。候補番号は作らず、変換表示の属性・見出し語の全文一致・新しい応答・入力状態不変を確認します。生入力や混在した変換区間は対象外です。この経路は同音語用例の候補グループ取得とは別で、辞典内リンク参照にも対応しません。

**1.0.0の既知の制約**: 候補一覧表示前の同音語用例には対応しません。用例は候補一覧を表示してからEndで確認してください。今後の対応は [残件 DETAIL-001](docs/backlog.md#detail-001-候補一覧表示前の同音語用例) として管理します。

同音語の意味・用例は別窓だけへ送り、Fcitx標準の候補コメントへは載せません。本来の候補注釈は残します。取得失敗や不正設定では詳細窓だけを無効にし、通常入力を継続します。用例を候補コメントへ戻すfallbackはありません。
純正GTK候補窓の選択静止時間に合わせたFcitx側タイマーで、純正GTKタイマーそのものを起動する方式ではありません。
用例あり候補には注釈の右側へ `▶`（U+25B6）、電子辞典あり候補には `＞`（U+FF1E）、両方なら `▶＞` を表示します。候補本文・コメント・確定文字列は変えません。
表示設定が「しない」（disabled）の場合は、用例マーク `▶` のみを候補注釈から抑止します。`＞` は既存の電子辞典 availability metadata に従い、独立した電子辞典検索設定は詳細窓の表示設定とは別に反映されます。
一度表示した用例は候補移動中も維持し、用例なしの候補では直前の本文を残します。
候補窓終了・確定／取消し・フォーカス喪失で閉じます。
viewerには「同音語情報」と最大10件の電子辞典タブを表示します。長いタブ名は収まる場合はfull名を保持し、overflow時だけ省略します。タブ数や辞典名で窓幅は広がりません。Endは用例／辞典タブの次へ移動し、末尾から先頭へ循環します（旧来のLEコメント切替は行いません）。同音語タブ内のEndは語の切替ではなくタブ移動です。窓内見出しとOSタイトルには選択タブの正式名を表示します。電子辞典本文は制限付きATOK書式表示で、画像等の資源を自動取得しません。明示クリックによる辞典内参照と、検証済みHTTP(S)の外部起動だけに対応します。隔離実LEの同音語グループ・電子辞典・リンク参照とDocker回帰は確認済みですが、実Qt GUI／実KWin／native Wayland／XWaylandでの受入は、同一版bundleを導入した利用者の手動確認待ちです。
設計と対応範囲は `docs/electronic-dictionary-popup-design.md`、通信は `docs/detail-viewer-protocol.md` を参照。
実機の有効化・経路別確認・無効化は [用例窓の実機確認](docs/detail-window-desktop-test.md) を参照。
### 候補補助ウィンドウのKWin依存・GNOMEでの制限

**候補補助ウィンドウの現行Wayland向け横位置表示はKWin依存です。GNOME（Mutter）では、そのままでは候補窓の横への配置・追従は使えません。**

依存箇所は次のとおりです。

| 処理 | 使用している仕組み・制限 |
|---|---|
| 候補窓の位置・サイズ取得 | KWinスクリプトと `org.kde.KWin` のD-Bus API。viewerが一時スクリプトを起動・更新・終了します。 |
| 座標通知の受信 | KWinのD-Bus所有者・UIDと通知の有効期限を検証して、配置用の座標を受け取ります。 |
| フォーカスを奪わないWayland表示・横配置 | 任意ビルドのLayerShellQtと、コンポジター側のlayer-shell対応が必要です。GNOME標準のMutterはこの表示経路に対応していません。 |
| 用例・辞典本文の取得とQtによる描画 | KWinスクリプトには依存しません。ただし、通常のQtウィンドウとしての表示と、上記の非フォーカス表示・横配置は別の機能です。 |

KWin側の座標が取得できない・期限切れ・対象が曖昧などの場合は、表示可能なバックエンドでは固定位置へ戻ります。
ただし、layer-shell自体を利用できない環境で通常ウィンドウへ自動的に切り替える保証はありません。
GNOME対応には別の位置取得・表示方式の実装と実環境での検証が必要であり、現行版の横配置をGNOME対応とは扱いません。

表示中の無条件な最前面化（raise）は全ビルドで廃止しました。KWin／Waylandの表示直後のfocus喪失に対しては、
任意ビルドの [LayerShellQtによる非フォーカスlayer surfaceの試験](docs/detail-window-wayland-trial.md) を用意しています。
実機での解消確認は別途必要があります。
候補窓との横配置に向けた座標取得の確認には、
[KWin一時probeの手順](docs/kwin-candidate-geometry-probe.md)を使用します。窓移動・設定変更は行いません。
単一画面のKWinで候補窓に追従させる任意ビルドの試験は、
[横配置の試験手順](docs/detail-window-adjacent-trial.md)を参照してください。
横配置対応ビルドではviewerが一時KWin scriptを自動起動・更新・終了し、通常利用での手動load／runは不要にします。
既存の120秒限定probeと手動試験手順は、将来のマルチモニター検証用に残します。
複数画面を検出した場合、対象が曖昧な場合、座標情報が期限切れになった場合は従来の固定配置に戻します。
実機受入は別途必要です。

2026-10-20 電子辞典設定の再表示修正: 保存済みの辞典一覧が空で読み戻され、OKで消える問題を、
認可済みGUI向けのlive profile読戻しで補正しました。日本語・英語各30枠の既知形式に限定し、
ON／OFF・空枠を区別して製品の応答形式へ変換します。隔離した純正GTK2＋Fcitxで一覧表示、
OK後の再表示、OFFの保持、保存済み設定から新workerを起動した場合の表示を確認済みです。
Python単体182件、C回帰、ASan／UBSan、既存space／句読点の再試験もPASS。
**未インストール**で、実Wayland／KWinは未検証、他の未修正maskに関する注意は継続します。
詳細は `docs/HANDOFF.md` と `docs/settings-coverage.md` §5.12。

2026-10-19 設定readback／既存context反映の修正: 利用者要請を受け、保存済み設定が読み戻し・既存
入力contextに反映されない問題を修正しました。`src/worker/main.c`（sha `a6934ae2…`）が認可済みGUI
Finish後に内部 canonical Main Finish を通常セッションへ fan-out し（ID保持・SC再作成なし・新wire
なし）、`src/ipc/dicset_profile.c`（sha `cf5ce9fb…`）の worker GET overlay が**実測2 maskのみ**
（`入力・変換/句読点モード`、`スペースキー全角入力`）の読み戻しを修正します。親独立でDocker再ビルド
（`67459033…`）、全Python **182/182 PASS**、CLI（space／punc multi-bulk、両通常SC）全 Get/effect
PASS、final matrix 75 scalar persistence PASS、純正installed GTK2＋実Fcitxの句読点GUI acceptance
（`installed_gtk2_pass`）を確認済みです。**他の codec-3 項目（~20の静的推定）は未修正**で、GUIの
bulk OK は未修正 mask を誤った既定値で上書きしうるため注意（確認後は Cancel 推奨）。`space`の純正GUI
個別検証、実VM/Wayland/KWin/XWayland手動確認、rolloutは未実施で、repo／`build/`／workerと利用者VM
installedは旧のままです。詳細は `docs/HANDOFF.md`。

2026-10-19 続報対応: 辞書画面内の「終了」ボタンはタイトルバー×と異なり `delete-event` を
出さないため、直接hideと製品自身の正常送信済みAAP Close通知を組み合わせる終了処理を追加しました。
単なる非表示では終了せず、入れ子loop・破棄済み窓・拒否された閉じ操作の保護も維持します。
独立ビルドでGTK2回帰39/39・Python単体151/151、隔離環境の実製品で「終了」／タイトルバー×の
両経路からのロック解放・設定再起動・入力復帰・辞書再起動保持を確認済みです。
実KWin/Wayland・XWaylandでの手動確認は別途必要です。詳細は `docs/HANDOFF.md` を参照。

2026-10-19 VM追試にもとづく終了ブリッジ修正: 実KWin/Waylandセッションでは、先行のinstalled DicUT
終了ブリッジが `gtk_main()` 突入時に可視トップレベルを走査してarmする方式だったため、製品が
`gtk_main()` に入った後に窓を `gtk_widget_show()` する順序と噛み合わず一度もarmされず、
タイトルバー×後もGUI lockが残ることをVM報告で確定しました。`delete-event` emission hookが受ける
対象ウィンドウ自体を記録する方式へ変更し、入れ子 `gtk_main` を拒否するとともに、返ったloopの
保留観測をloop scopeでcancelして後の無関係なloopを終わらせないようにしました。既定で
lifecycle診断（ready/blocked/quit）を出します。隔離GTK2 fixture14/14、shim mock契約はPASS。
親の独立最終検証もPASS: source `shim.c` SHA256 `2f86d8b3…` で凍結、bookworm独立再ビルドの
`libiiimcf.so.3` は `7aebf1f2…`（開発側 `-04` と一致）、Python unit 149/149、core CTest
normal/ASan各15/15、実製品の隔離strict受入は `phase=installed_dicut_pass`・`unfulfilled=[]`。
ただしnetwork none／製品ro／fresh store／private Docker Xvfb+openbox／test public action条件で、
物理tray・実KWin/Wayland/XWaylandの手動確認は未実施であり、隔離成功を実GUI成功とは扱いません。

2026-10-19追加VM報告: 辞書のタイトルバー×が窓を非表示にするだけでGUI lockを保持する問題を
隔離環境で再現し、installed DicUT限定のpublic GTK終了処理を追加しました。隔離Xvfb/openboxでの
親独立の実WM×（タイトルバー操作）→設定GUI→同じ元アプリ／別アプリ入力・再引き継ぎ、
GTK破棄異常なし、再起動後の登録語保持を確認済みです。
再ログイン時の残留socketは、既存socketを削除せずworkerごとの私有世代pathを使う方式へ変更しました。
以下の先行受入の「GUI終了」は実WM×を保証していなかったため、
最新状況と訂正は `docs/HANDOFF.md`／`docs/evidence/REPORT.md` を参照してください。

2026-10-18 VM検証更新: 利用者の明示承認で本VMへインストール後、固定ユーザー名 `probe` による
worker起動クラッシュを修正し、撤去・再インストールしました。LEへのユーザー名とprofile読取先は
実効UIDのNSSアカウント名を使用します。`probe` のない隔離コンテナで実LEの入力・確定・設定
Save/readbackを確認済みですが、修正後の実デスクトップ入力は未確認です。以下の「未承認」等は
2026-10-16時点の記録です。詳細は `docs/evidence/REPORT.md` の2026-10-18追記を参照。

2026-10-19 インストール済みDicUT統合・隔離総合受入完了: 完全payloadのインストール済みアドオンが
`atokx3-dicut` actionを登録し、standalone launcher（`atokx3-tool.py --tool dicut`）を専用endpointで
起動できるようにしました。workerへ新type 16 `CREATE_NATIVE_DICUT`（専用argv `--native-dicut`と
pinned native storeのみで認可、fresh attestationを再利用しない）を追加し、fresh/legacy DicUT
（type 12/13/14）のgateは不変です。`atok-x3-fcitx5:resolute`のCTest normal・ASan各15/15PASS、
実LEを使う `tests/ipc/check_native_dicut.py`・`make check-ipc`・`check_account.py`・unitがPASSです。
純正DicUTでの日本語入力・登録・一覧・変換、同じ元アプリへの入力復帰、context破棄後11.5秒の
無通信からの再入力、Fcitx／workerの明示的再起動後の辞書一覧保持、GUI終了とuninstall時のstore保持を、
隔離Docker／Xvfbで親も独立再実行して確認しました。Python unitは123/123PASSです。
完全IPCフレーム間の無通信によるworker終了も修正し、途中frameのtimeoutと終了診断は維持しています。
ただし純正tray右クリック・実Wayland/KWin/デスクトップ・既存ユーザーデータは未確認です。
VMでの実切断原因や別件Fcitx本体SIGSEGVの解消を証明するものではありません。詳細は
`docs/ipc-v1.md`の2026-10-19追記と`docs/evidence/REPORT.md`を参照。

Kubuntu / Fcitx5向けに、ATOK X3の32bit LEを別プロセスで利用するための試作。
現在は **32bit C LE worker＋非同期IPC＋64bit Fcitx5アドオン＋インストール済みGTK2設定／辞書GUI** まで。
両GUIの隔離総合試験は成功していますが、全設定項目・長期安定性・実デスクトップの経路別検証は
未完了で、実ユーザーデータには接続していません。過去VMでの承認済み導入と、開発環境への新たな
導入は別です。ホストへのインストール・設定変更は、この作業では行っていません。

**新環境・新セッションで再開する場合は [docs/HANDOFF.md](docs/HANDOFF.md) を先に読んでください。**
IPC追加分と引き継ぎ文書を含む最新コミットを移動してください。
初期コミット `2242ef8` だけにはworker／IPC試作が含まれていません。

## 構成

2026-10-15（historical。当時の記録であり、その後の変更は下の2026-10-16更新を参照）:
現行mainを土台にinstaller stagingとisolated-root installer toolingを移植しました。
Qt settings/brokerは含めず、stageは製品server/share/config/LEとupdater core/de overlay、
current addon metadataおよびworker artifactを対象にします。Docker内で配布・撤去、multiarch配置、
実製品asset staging、native workerの実LE起動・変換・確定・終了を確認しました。
Fcitx Engineのnative起動はmockで検証し、通常／ASan CTest各11件PASSです。
native起動は当時`ATOK_FCITX_ENABLE_NATIVE=1`の明示指定時のみで、既存の隔離socket接続を優先しました。
GTK2 PropertyAux/DicUTは当時fresh-trial限定で、installer同梱物ではありませんでした。
host install・VM操作・導入後GUIは未検証です。常用可能という意味ではありません。
Docker bundle buildは既定`atok-x3-fcitx5:resolute`を使い、
`ATOK_FCITX_TEST_IMAGE`（およびworker用`ATOK_TEST_IMAGE`）で差替え可能です。
詳細・後続接続点は[installer移植記録](docs/installer-staging-investigation.md)と
[引き継ぎ](docs/HANDOFF.md)を参照。

2026-10-16更新（インストール済みGTK2設定GUIの隔離コンテナ検証まで完了）:
インストール済みGTK2設定GUIまでの新実装をworking treeへ反映済みです。
`stage_runtime.py --with-gtk2 --propertyaux-bridge DIR` が純正`lib/client`（`PropertyAux`）と
bridge 3成果物（`propertyaux-launcher`, `libiiimcf.so.3`, `libiiimp.so.1`）、`installed-gui.json`、
standalone launcher `atokx3-tool.py` をstageし、`install_system.py`のsystem assemblyでも
`--with-gtk2 --propertyaux-bridge`が必須になります。これは2026-10-15時点の「GTK2は
installer同梱物ではない」という記述を置き換えるもので、DicUT clientは引き続きfresh-trial限定で
packageには含めません。IPCは新type 15 `CREATE_NATIVE_GUI`（worker専用argv
`--native-store /private/store --native-gui`、`ROLE_NATIVE_PROPERTYAUX`）を追加し、GUI Saveの
type 11はこのroleの別opt-in `ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1`とpinned native storeを
要求します。従来5引数のnative worker・通常role・fresh GUI roleのgateは変更していません。
インストール済みアドオンは`ATOK_FCITX_ENABLE_NATIVE`未設定でも既定pathの現行workerとLEを安全検査
（絶対path・最終symlinkなし・rootまたは本人所有・group/other書込みなし・workerは実行可、LEは読取可）
のうえで検出すればnative起動を自動選択します（明示`=1`は要求、`=0`は無効化、隔離socketがあれば優先）。
設定GUIの登録にはさらに安全なlauncherとinterpreterが必要で、三つがそろう場合だけ自動です。
GTK2依存preflightはパッケージ導入も`ldd`もしない検査で、legacy `libpangox-1.0.so.0`は同梱・
再配布せず、承認済みruntimeをprivate pathで解決させる必要があります。host/VM installは未承認で、
許可済みなのはcontainer内の使い捨てDocker imageへ`/`を対象にした実インストール検証のみです。
synthetic install CLIとunitは親の追加実測で `python3 -m unittest discover -s tests/unit -p
'test_installed_gtk2*.py'` 3/3PASS、`python3 tests/package/check_install.py` PASSです。親の初回
fresh normal CMake 13CTestで3件FAILが出ましたが、`fcitx_ipc`と`fcitx_installed_gui`は親scratchの
`/tmp`がnoexecでmock workerを起動できなかった環境要因、`fcitx_installed_menu`は`/usr/bin/python3`
（`python3.14`へのsymlink）をinterpreter安全検査が誤って拒否していた実bugで、いずれも「並行編集
途中のsource」が原因ではありません。interpreter検査はstatベースに修正済みです。`exec`付きtmpfsで
再実測したfresh normal/ASanの14CTest（新`fcitx_installed_scope`を含む）は各14/14PASSで、
`ATOK_FCITX_ENABLE_NATIVE`未設定でも安全に検出した既定pathの現行workerとLEでinstalled設定roleが
登録されることを確認しました。インストール済みGTK2設定GUIの統合試験は
`/tmp/opencode/installed-gtk2-real-20261016-11`（担当）と
`/tmp/opencode/installed-gtk2-real-20261016-12`（親の独立再実行、正式bundle bridge
`build/installer-propertyaux`）でEXIT0「PASS installed GTK2 settings: genuine GUI Save/readback,
input, close, uninstall」となり、設定GUIの保存・readback・通常入力・GUI終了後もFcitx生存・
uninstall後のstore保持を確認しました。純正メニュー起動は利用者環境での実tray右クリックではなく、
試験専用Fcitx addonが登録済みの実action（`atokx3-propertyaux`）を公開API `activate` で呼んだものです。
host install・VM操作・native Wayland/KWin・実デスクトップ・既存の実home・永続辞書／LE再起動後の
保持・全設定項目は未確認で、host/VM installは引き続き未承認です。native store上のDicUTは未対応、
fresh DicUT経路は不変です。再現command・依存（legacy PangoXのfail-closed）・uninstallが
user dataを保持する手順は[docs/vm-install-test.md](docs/vm-install-test.md)、
[引き継ぎ](docs/HANDOFF.md)、[IPC仕様](docs/ipc-v1.md)を参照。

- `src/host/`: 実環境向け実装の基礎となるCアダプター。
- `src/worker/`, `src/ipc/`: 診断用介入を含まないworkerとIPC framing。
- `src/fcitx5/`: 64bit C++アドオン、非同期IPC、限定キー変換。
- `tests/unit/`: 製品コードを実行しない単体試験。
- `tests/ipc/`: 64bitクライアントから実32bit workerへの隔離試験。
- `tools/probe/`: 32bit LE診断ホストと再現試験。実運用コードではありません。
- `docs/evidence/`: これまでの報告・176件の実行ログ・取込元のhash。
- `docs/architecture.md`: 境界と未実装部分。

**ATOKバイナリ、辞書、製品設定、ユーザーデータ、配布アーカイブ、同梱IIIMF
ソース／ヘッダは収録していません。** 逆アセンブル全文とシンボル表も未収録です。
必要な資産は利用者が別途用意し、リポジトリ外に置きます。

## ビルド・検証

Docker中心の環境では [docs/docker-testing.md](docs/docker-testing.md) の手順で、
ホストに開発パッケージを導入せずCLI回帰を実行できます。
Fcitx5アドオンのDockerビルド・headless検証は [最小試作](docs/fcitx5-prototype.md) を参照。
PropertyAux GTK2 bridgeの隔離ビルド・単体検証、Fcitx右クリックメニューによる閲覧専用起動と手動GUI試験の制限は
[PropertyAux runtime](docs/propertyaux-runtime.md) を参照。
GTK2 shimのkana Save/Finishをfresh-store実LEへ接続するGUIなし試験は、
`tools/docker/check-propertyaux-real-kana.sh` を参照（`docs/evidence/REPORT.md`にmock試験と実LE試験を区別して記録）。
実機でのfresh store起動・設定退避・復元手順は [GUI試験](docs/gui-trial.md) を参照。
かな配列は製品設定窓とは別の[Fcitx標準connector設定](docs/fcitx-kana-config.md)で選択できます。
標準XKBまたはユーザー用XKBファイルをカナ漢の間だけ使用し、Ｒ漢の入力配列は変更しません。
USキーボードのMacかな配列互換サンプルは `data/kana-us-mac.xkb`。
Windows版の互換配列は同梱しません。必要な場合は独自のXKB配列を用意してください。
worker／試験Fcitx起動とATOK選択は `tools/gui/start-trial.sh` でまとめて行えます。

辞書ユーティリティはパレットを経由せず、Fcitx右クリックの「ATOK辞書ユーティリティ」から起動します。
fresh storeでの純正GUI登録・一覧・1文節変換まで隔離検証済みです。2026-10-19のPHASE 2 COREで、
インストール済みnative store向けにも同じactionとstandalone launcher（`--tool dicut`）を
登録する経路を追加し、隔離Docker内の実LE IPC・CTest・unitで確認しました。実デスクトップでの
メニュー起動・辞書操作・登録語の永続保持は未確認です。
利用者はtrial `E3ZxMwMb`で辞書画面内の日本語入力・確定、Kateへの復帰、指定語登録と変換を確認しました。
辞書画面ではXIM向けフロートpreeditを使用し、試験辞書は終了時に破棄されます。
起動・手動確認・制限は[DicUT runtime](docs/dicut-runtime.md)を参照してください。

既存のLinux GCC multilib環境が必要です。依存物の自動取得はしません。
IIIMF ABIヘッダは外部ソースtreeから参照します。

```sh
export IIIMF_SOURCE_DIR=/absolute/external/iiimf/trunk
make test
```

実LE試験には、これまでの調査と同じ展開済みtreeをリポジトリ外に用意します。

```sh
export ATOK_EXTERNAL_DIR=/absolute/external/investigation
# root/opt/atokx3, root/etc/opt/atokx3, root/usr/lib/iiim/le/atokx3,
# update/opt/atokx3/lib/server, source/trunk が必要。
export IIIMF_SOURCE_DIR="$ATOK_EXTERNAL_DIR/source/trunk"
make probe
make check-probe
make worker
make check-ipc
```

Dockerの既存 `python:3.11-slim` イメージとホストの `/lib32`, `/usr/lib32` を使います。
network無効、製品mount読取専用、新規ユーザーデータの隔離環境です。
runtimeライブラリのコピー先は外部treeの `connector-runtime/`。
`ATOK_RUNTIME_DIR` で別の**リポジトリ外**ディレクトリを指定できます。
コンパイル結果のみ `build/`、再実行ログは `tools/probe/*.log` に出力し、Git対象外です。
`--store` の永続試験データは外部treeの `connector-stores/` に置きます。

`make check-ipc` は現在host UID=1000を要求し、private Unix socket用の一時
ディレクトリを `/tmp/opencode/` に作成します。実LE試験はfresh storeのコンテナのみ。
IPC仕様は `docs/ipc-v1.md`。`tools/ipc_client.py` は既に起動しているworkerのsocketへ
接続するGUIなしサンプルです。現在はworkerを実ホームの設定／辞書へ接続しないこと。

## 現状

分離前と同じ選択24例・AUX交渉14例・反復20回に加え、実LEの2入力sessionの
focus往復／状態保持／確定先を確認しています。単体試験は32bitとnative
ASan/UBSanで実施。IPC越しの選択・状態遷移は23/23（RESET API未実装の1例除外）、
学習込み反復20回と2sessionも成功。記録は `docs/verification.md` と
`docs/evidence/ipc-prototype/`。

BasicAux所有先はfocus切替時に明示的に再登録する方式です。完全なGUI互換、
候補属性、汎用reset、並行処理、長時間安定性は未完成。
入力中クラッシュの記録を調査し、Fcitx5本体のSIGSEGVと同時にDocker workerが終了する
事例を確認しました。UI flush中のXIM/InputContext経路まで特定しましたが、根本原因が
Fcitx5側かアドオンとの相互作用かは未確定です。終了処理の修正ではありません。

Fcitx5 5.1.19向けの64bit C++アドオンと非同期IPCを試作しました。Docker内で
loader、模擬context、実LEへの単一context接続を確認済みです。
基本変換は利用者がKate Waylandで確認済みです。候補一覧・クリック確定・ページ送りは
追加しDocker headlessで検証済みで、利用者から実GUI候補操作の成功報告もあります。
Backspace、矢印・ページキー・modifier、文節強調と伸縮、候補コメント・同音語用例も
機能順に追加し、隔離headlessで検証済みです。利用者は用例を含む追加機能一式が
実GUIで動作したと確認しています（入力アプリ／経路の全組合せを確認したものではありません）。
現行IPCはv3で、worker／アドオン／クライアントを同時再ビルドしてください。
複数context・汎用resetは未対応です。
inline preeditは標準動作です。LEのpreeditをFcitx client preeditへ表示します。
headless試験と実GUI表示を確認済みです。
idle時resetはSTATEでLEを確認し、未確定なら内部Escで取消し結果を検査して接続を維持します。
この追加処理は隔離headlessで検証済み。利用者はKate試験の続報で、focus離脱時の未確定消去と
復帰後の再入力・確定の成功を確認しています（全frontendの確認ではありません）。
処理待ちreset・取消し完了前の再入力／同じcontextへのfocus復帰にも対応を追加しました。
旧応答の配信を遮断し、取消し確認後に新入力を送ります。通常／ASan/UBSanとfresh store実LE
headlessはPASS。利用者はKateで今回の対応の成功を確認しました（全frontendの確認ではありません）。
単一context・inline preeditは維持します。

## 証跡と配布

`docs/evidence/REPORT.md` は時系列の調査記録です。旧workspace相対パスと
無効試験の記述もそのまま保存しています。対応関係は `docs/evidence/README.md`。
外部資産なしで読めますが、製品を含まないため実LE試験は単独で再現できません。

公開ライセンスはまだ指定していません。外部IIIMFソースを将来同梱する場合は、
そのライセンスと通知義務を別途確認してください。ATOK資産は今後も同梱しません。

### PropertyAux bridge（2026-10-14）

PropertyAux用AuxService、workerの動的GUI context割当て、GTK2実行shim／launcherと読み取り専用guardを統合しました。隔離ビルド・guard検査、通常／ASan試験はPASS。Xvfbで製品GUIの表示（720×534、IsViewable）と実LE返信DONE=0を確認済みです。2026-10-14、利用者がfresh trial `MCxOrDYz`のtrixie-diagnostic runtimeでホストXWayland上のPropertyAux表示（ログ：`ff200000/config03/style05/06/wininfoDONE0`）も手動確認し、worker更新漏れを以前の表示失敗の主因と判断しました。この成功窓のgeometryは未観測です。さらに利用者はXWayland上でメニュー表示2回、キャンセル後の再表示、2度目のキャンセル後の入力再開を確認しました（trial名・入力アプリは未報告）。native Waylandでの製品GUI表示、設定保存／変更、GUI後の確定文字列一致・STOP/DONE正常停止は未確認で、実ユーザーデータにも接続していません。詳細と制限は[PropertyAux runtime](docs/propertyaux-runtime.md)および[調査記録](docs/evidence/REPORT.md)を参照してください。

入力方式画面試験の既定stageは`build/input-method-only-ready-20261015-02/`です。明示opt-in trialでは入力方式だけを保存し、他項目は破棄します。起動scriptはstage manifestのSHA256を検証し、stage artifactを上書きしません。native GUIでの保存とGUI後のFcitx readback同期は未確認です。手順と未確認範囲は[PropertyAux runtime](docs/propertyaux-runtime.md)を参照してください。

2026-10-15更新: 最新sourceではprofile lookupを全角数字１文字０〜９および利用者承認済みのcanonical `辞書セット名称` keyに制限し、opaque構文を含むprofile全体にも4096 entry／128 section上限を適用します。辞書名称補完はGUI Getの実値が空／厳密な`""`の場合だけです。normal/ASan CTest、shim direct/routed fixture、fresh-store実LE kana Save/Finish/readback/restoreはPASSしています。既存stage `build/input-method-only-ready-20261015-02/` は入力方式のnamed modeだけを保存するopt-inで、他項目を破棄します。

2026-10-15 native Save update: separate opt-in `ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1` はfresh-store GUI roleからnative payloadを値解釈／縮約せず転送します。構造検証はIPC framing・UTF-16・既知の04/08/09/0a/0b command shapeに限定し、実LE replyとDONEを確認します。LE reply statusだけでは個別値や全項目の保存を保証しません。Finish後のFcitx mode readback以外に全項目readbackはしません。Docker headless実Fcitx Engine/AuxService＋実LEでnative operation 11 Save/no-op/Finish、mode同期、同一contextの「あ」→「ち」commitを確認しました（mock GUI protocol client、製品画面ではありません）。専用stage `build/native-save-ready-20261015-01/` と `tools/gui/start-native-save-screen-trial.sh` はmanifestを検証し、ホストFcitxが既に動作中なら拒否します。純正GUIでの保存・GUI後の入力動作は未確認です。実ホーム／既存ユーザーデータへは接続せず、従来mode-onlyおよびdefault閲覧policyは変更しません。詳細は `docs/propertyaux-runtime.md`、`docs/ipc-v1.md`、`docs/evidence/REPORT.md`。

利用者報告では辞書セットは10個で、標準辞書セット、人名変換辞書セット、郵便番号辞書セット、アクセサリ辞書セット、オプション辞書セット、一文字入力辞書セット、辞書セット7/8/9/0の順に表示され、正規Linuxインストールでは通常表示されます。connector隔離環境は純正バイナリを使っていても正規インストールのIIIMF環境そのものではありません。したがって正規環境でも非表示／製品不具合と断定せず、まずconnector初期化・接続差を疑います。profile補完は既存profile値を実LEの空値に限って使う限定source compatibilityであり、純正経路再現や表示名のhardcode/fake Getではありません。
