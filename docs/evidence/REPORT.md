# ATOK X3 の現代 IM framework 接続可能性：予備調査

調査日: 2026-10-03。提供されたアーカイブを展開し、同梱ソース、ELF動的シンボル、依存ライブラリ、限定的な逆アセンブルを確認した。インストーラや製品バイナリは実行していない。ホストは Darwin arm64 なので Linux i386 バイナリの起動・変換結果は未検証。

## 判断

基本的な日本語入力を IBus/Fcitx5 へ接続する可能性は高め。公開 LE ABI による明確な境界と、標準の preedit/commit/lookup 経路が実在する。ただし「簡単な shim で全機能が動く」ことまでは確認できない。

初期調査では iiimd を残すブリッジを提案したが、ユーザーから現代 Ubuntu で IIIMF がクラッシュし、復旧に再ログインを要するとの報告があった。これを踏まえ、現在の実装方針は既存 ATOK LE をロードする新しい32bitホスト。Linuxへ持ち込み、まずCLIで初期化・変換を検証する。クラッシュログ自体は今回確認していない。

| 目標 | 静的調査からの評価 |
|---|---|
| iiimd を残して基本入力を新 framework へ接続 | 有望。公開クライアントAPIとサンプルがある |
| 小さな32bit LEホストで iiimd を置換 | 実現余地あり。ただしセッション・メモリ・辞書アクセス等も必要 |
| core.so を直接呼んで IIIMF 全撤去 | 境界の型定義が不足し、現段階では優先度低い |
| 設定・単語登録・電子辞典・パレットも完全統合 | 追加作業が大きい。独自 AUX UI の解析／置換が必要 |
| 64bit/ARM のプロセスにエンジンを直接ロード | 提供バイナリのままでは不可。i386 の別プロセスが必要 |

確率や工数の数値は、起動・一往復の変換を確認するまでは出せない。

## 展開内容

- `media/ATOKX3/`: 本体メディア。
- `media/atokx3up2/`: アップデータ。
- `source/`: ソース配布パッケージと、その内部の `trunk/`。
- `root/`: 本体の ATOK i386、ATOK x86_64補助パッケージ、IIIMF server を作業用に展開したもの。
- `update/`: updater の ATOK と IIIMF server。root には上書きしていない。
- `gtk216/`, `dpkg1158/`: 追加配布物。前者は jsgtkext.so、後者は Debian 向け IIIMF パッケージとインストーラ。
- `evidence/`: シンボル表・逆アセンブル。

元のアーカイブと既存の opt/ は変更していない。辞書更新は今回の境界調査には必要ないため適用していない。

## 実際に見つかった構造

```text
IIIMF client (libiiimcf + libiiimp)
    │ IIIMP / Unix socket または TCP
    ▼
iiimd (i386)
    │ LE ABI: if_GetIfInfo → if_methods_t
    ▼
/usr/lib/iiim/le/atokx3/atokx3.so (i386)
    │ dlopen/dlsym、ATOK固有の型・関数
    ▼
/opt/atokx3/lib/server/atokx3core.so 他 (i386)
    │
    ▼
辞書・スタイル・ユーザー設定
```

別系統に `atokx3aux.so → atokx3auxd → xaux/BasicAux, PropertyAux, RegWordAux ...` の補助UIがある。全体の各通信詳細はまだ追っていない。

### LE 境界は実在する

`root/usr/lib/iiim/le/atokx3/atokx3.so` は `if_GetIfInfo` を動的シンボルとして export している。IIIMF のローダーも同名を `dlsym` してメソッド表を受け取る。

確認先:

- `evidence/atokx3-demangled.txt`: `if_GetIfInfo`, `CAtokIfMng`, `CAtokDesktopMng`, `CAtokSessionMng`。
- `source/trunk/iiimsf/lib/iml/SunIMConf.c`: `dlopen`, `get_ifinfo`, `_iml_dup_iml_methods`, `if_OpenIF`。
- `source/trunk/include/iml/SunIMMthd.h`: `if_methods_t`, `iml_methods_t`, desktop と namespace の構造。

入力側は OpenIF/OpenDesktop/CreateSC/SendEvent/SetSCFocus/ResetSC 等。出力側は preedit、commit、lookup、status、aux のコールバック／命令生成を渡す構成。つまりホスト再実装に必要な標準の型・構造体配置は同梱ソースにある。

ただしリンク時の import 数だけで shim の小ささは判断できない。LE は構造体内の関数ポインタ経由でホストを呼ぶので、動的シンボル表に IIIMF import が少なくても必要なホスト処理は多い。

### 変換コアも別ライブラリ

LE 内に `dlopen`, `dlsym` と `atokx3core.so`, `atokx3config.so`, `atokx3de.so`, `atokx3ae.so`, `atokx3te.so`, `atokx3rt.so`, `atokx3dr.so`, `atokdr*.so` の文字列がある。

core 側には `JS_SetCommonFuncTable`, `ATOKCtxtCreate`, `ATOKCtxtDestroy` 等のシンボルが残っている。一方、`ATOKOPENPARM`, `ATOKCEPACKET`, `NSIO_MNG` 等の ATOK 固有型を使う。これらの完全な定義を同梱 IIIMF の公開ヘッダから得られることは確認できなかった。直接 core を呼ぶより既存 LE を使う方が解析範囲を小さくできる。

本体LEのシンボル表に ATOK の C++ 関数一つが未定義として残る点も見つかった。実際に必要となる条件／解決元は未確認。これだけでロード不能とは判断できず、実機ロード時に検証する。

### 標準の候補表示へフォールバックできる兆候

`CUILookupMng::Show(int,int)` を逆アセンブルすると、`IsEnableAtokAux()` が偽の場合に `CIMLLookupMng` を生成し、候補文字列とラベルを集め、`Start` と `Draw` を呼ぶ経路がある。独自 AUX 側へ進む経路は `DRW_Lookup_Show()` を呼ぶ。

これは単なる関数名の推測より強い根拠で、ATOK 独自候補ウィンドウなしで通常候補を取り出せる可能性を示す。ただし AUX 無効時の初期化、全変換モード、注釈、候補選択イベントは未検証。

同じLEには `CIMLPreeditMng`, `CCommitMng::CommitString`, `CIMLStatusMng` もある。基本入力と豊富な専用UIを分けて段階的に実装できそう。

### 32bit依存は確定

LE と `opt/atokx3/lib/server/*.so` はすべて ELF32 / Intel 80386。x86_64 パッケージは `usr/lib/iiim/le/atokx3/64/atokx3aux.so` を提供するが、64bit変換エンジンではない。既存製品も64bitクライアントと32bitサーバを分離する方向の構成。

LE の DT_NEEDED は libdl, libpthread, libstdc++, libm, libc, libgcc_s。要求する版には GLIBC_2.0〜2.3.2、GLIBCXX_3.4、CXXABI_1.3 がある。依存名・版が古いことだけでは現代 Linux での可否は確定しない。

iiimd はさらに libcrypt.so.1, libpam.so.0, libwrap.so.0, libnsl.so.1, libxml2.so.2, libiiimp.so.1, libiiimutils.so.0 等に依存する。まず32bit実行環境でここを解決する必要がある。

### shim はキー入力だけでは済まない

server.cf には `[FileAccess] NameSpaceIO=1` があり、LEには `Nsio_GetNsioCfFile`, `NSIO_MNG` 等のシンボルがある。公開ヘッダにも namespace の open/read/write/stat と desktop listener がある。shim では少なくとも以下を調べる必要がある。

- IF/desktop/session のライフサイクルとユーザー情報。
- 正確な32bit構造体配置、命令生成、メモリの寿命。
- 辞書・学習・設定のファイルアクセスと保存先。
- focus/reset、キーの消費／アプリへの返却、UTF-16 と表示属性。
- AUX の能力通知と標準 lookup への切り替え。

## 現在の方針：新しい32bit LEホスト

```text
IBus engine / Fcitx5 addon (64bit)
    │ IPC
    ▼
新LEホスト (32bit Linux)
    │ 同梱ヘッダの LE ABI
    ▼
atokx3.so → ATOK core
```

同梱 IIIMF ソースを ABI 定義と必要な処理の参考実装として使う。既存 LE を再利用し、ATOK core の独自 ABI を直接再実装する範囲を避ける。必要なホスト機能の範囲は未確定であり、極小の shim で済むとは見積もらない。

最初はGUIやIPCを付けず、キー列を受け取り preedit・lookup・commit をログに出すCLIを作る。

1. Linux i386 実行環境で依存を解決し、ATOK LEをロードする。up2 の core/de 更新を反映した構成を使う。
2. `if_GetIfInfo` からメソッド表を取得し、IF → desktop → session を初期化する。
3. メモリ管理、辞書・設定のファイルアクセス、出力命令の処理を実装する。
4. 「nihongo → Space → Enter」を送り、未確定文字列・候補・確定文字列を取得する。AUXなしの標準候補経路を確認する。
5. 候補移動、focus/reset、複数セッション、学習保存・再起動を確認する。
6. 一往復の変換が安定したら、IPCと IBus/Fcitx5 側を実装する。

### クラッシュの切り分けと復旧

iiimd は同じプロセス内で ATOK LE と変換ライブラリをロードする。そのため、ログに iiimd のクラッシュと記録されても、原因が IIIMF 本体か ATOK バイナリかはプロセス名だけでは区別できない。コアダンプのバックトレース、命令位置とロード済みライブラリを確認する必要がある。再ログインが必要となる理由も未確認。

新ホストでも ATOK 側の不具合は残り得るが、ホストをフロントエンドから別プロセスに分離すれば、障害検出と復旧を制御できる。クラッシュ原因がホストか ATOK かにかかわらず、フロントエンドを存続させて次の処理を行う設計とする。

- プロセス終了・IPC切断を検出する。ハングには応答タイムアウトを設ける。
- 未確定文字列・候補表示をクリアし、旧セッションと処理中の要求を破棄する。
- ホストを再起動して新しいセッションを作り、次の入力から再開する。
- 頻繁に落ちる場合は再試行間隔と回数を制限し、無限再起動を防ぐ。

変換途中の状態は失われる。落ちる直前のキーや未完了要求は自動再送しない。確定通知の送達状況が不明な場合、再送で文字が二重入力になる可能性がある。IPCには要求IDとホスト起動世代を持たせ、再起動前の応答が新しいセッションへ混ざらないようにする。

学習・辞書への書き込み途中のクラッシュによる影響は別途検証する。再起動できることと、保存データが無傷であることは別の検証項目。異常終了後の再起動・再接続も試作の確認対象に含める。

## 比較・診断用の代替案：iiimd を残すブリッジ

```text
IBus engine / Fcitx5 addon (64bit)
    │ libiiimcf (64bitでソースからビルド) + IIIMP
    ▼
iiimd + atokx3.so + ATOK core (32bit Linux)
```

IIIMF の GTK モジュールや iiimx は新しいアプリ側には不要。古いサーバを裏側に残せばよい。別途独自の32/64bit IPCを発明する必要も、初回から LE ホスト全体を再実装する必要もない。libiiimcf の近代環境でのビルドは未検証なので、必要ならクライアントも32bit helper に分ける。

公開クライアントAPIは `source/trunk/include/iiimcf.h` にあり、キー送信、focus、変換ON/OFF、preedit、lookup、commit、AUX を扱える。`lib/iiimcf/test/check/sendkey1.c` と `common.c` にGUIなしでキーを送り表示状態を取得する例もある。

Fcitx5側ではキー処理・preedit・候補一覧を input method addon に実装する形になる。公式資料: https://fcitx-im.org/wiki/Develop_an_simple_input_method

次の検証は Linux i386 実行環境で行う。

1. 同梱 iiimd と ATOK LE をロードできるか確認する。up2 の core/de と server 更新を反映した構成で進める。
2. libiiimcf のサンプルをベースに、ATOKを明示選択して「nihongo → Space → Enter」を送り、preedit・候補・commit をログへ出す。
3. ATOK AUX をロードしないクライアントで標準候補が得られるか、候補の移動と確定ができるか確認する。
4. 学習保存・再起動・複数コンテキスト・focus 切り替えを確認する。
5. この一往復が通ってから IBus/Fcitx5 の UI/API へ接続する。

これは現在の本命ではなく、既存サーバを安定して動かせる環境がある場合の比較・診断手段として残す。新ホストと同じキー列に対する出力を比較できれば、互換実装の確認に役立つ。

## アップデータの位置づけ

本体に含まれるソースは `iiimf-trunk_r3104-js3.src.tar.gz`。引用された js1 より新しい。ソース配布は upstream tarball と JustSystems のパッチ、32/64bit の spec からなる。makeだけで製品全体がソースからビルドできるわけではなく、ATOKはバイナリ。

up2 の ATOK tarball は core/de と一部 AUX UI 等を更新し、LE `atokx3.so` 自体は含まない。IIIMF server更新と `permitotheruser.patch`, `unload_aux.patch` もある。README の更新日は2009-03-03。GTK周りの差分と、サーバ／エンジン境界の調査は分けて扱える。

## この調査が示していないこと

実際の文字変換、現在のディストリビューションでの実行可否、全機能の互換性は未確認。個人利用でのライセンス上の可否は本調査の判定対象外。構造的な実現余地と、実装着手時の最短の検証経路を確認した段階。

## 追加調査：LinuxでのLEロード・IF初期化（2026-10-03）

この節以降はLinux実測。冒頭のDarwin／未実行という記述は予備調査時点のもの。

### 実行環境と検証方法

- 現在のホストは Ubuntu 24.04.4 LTS、Linux x86_64。`gcc -m32` でコンパイルと実行ができ、ポインタ幅4byteを確認した。32bitローダー・libc・libstdc++が既にあるため、追加インストールはしていない。
- `probe/le_probe.c` は同梱 `include/iml/SunIM.h` と `iml_fop.h` を使う診断プログラム。`probe/run_probe.py` で既存の `python:3.11-slim` イメージを使った使い捨てコンテナ内で実行。ネットワークなし、非root、capabilityなし、ワークスペースと製品ファイルはread-only、書き込みは一時領域のみ。製品インストーラ、既存iiimd、既存デスクトップIM設定は変更・起動していない。
- `probe/runtime/opt/atokx3/lib/server/` に本体のserverライブラリをコピーし、up2のcore/deのみ重ねた。原本の `root/`、`update/`、既存 `opt/` は変更していない。新LEホストの検証なのでup2のiiimdは使用しない。

### ロード可否：遅延解決では成功、即時解決では失敗

`probe/lazy.log`：`dlopen(RTLD_LAZY)` → `dlsym("if_GetIfInfo")` → メソッド表取得まで成功。IF versionは `1.2`、`IF_NEED_THREAD_LOCK=1`。構造体サイズは `IMArg=8`、`iml_if_t=96`、`iml_desktop_t=60`、`iml_methods_t=116`。`iml_if_t` の `m`、`nsc_get_function`、`m_wrapper` のoffsetはそれぞれ12、60、92byte（今回のヘッダ・ビルド条件）。全構造体のABI一致をこれだけで保証するものではない。

`probe/now.log`：`dlopen(RTLD_NOW)` は以下のシンボルが未解決で失敗（終了コード3）。

```text
_ZN16CAtokAapBasicMng22GRP_Homonym_GetDicDataEP24_IMAuxDrawCallbackStructS1_
CAtokAapBasicMng::GRP_Homonym_GetDicData(_IMAuxDrawCallbackStruct*, _IMAuxDrawCallbackStruct*)
```

元のIIIMFローダーも `RTLD_LAZY` を使う。したがって即時解決の失敗は基本入力の不可能を意味しないが、該当AUX経路が実行されれば問題になり得る。解決元と呼び出し条件は引き続き未確認。

### IF初期化に必要なのは新しいFOP表

LEの `Nsio_GetNsioCfFile` を逆アセンブルすると、`iml_if_t.nsc_get_function`（offset60）から `_fopc_create`、`_fopc_free`、`_fop_basicfopset` を取得する。実測ログでも同じ3件を確認した。必要な表の型は **`include/iml/iml_fop.h` の `iml_fop_basic_fopset_t`**。`SunIMMthd.h` 内の古い `iml_nsc_basic_fioset_t` とは順序・型が違うため、そちらだけを実装しても互換にならない。

参考実装は `iiimsf/lib/iml/fop.c:2092–2215`、ローカルファイルbackendは `fop_file.c`。新FOPのcontext typeはLE=0、desktop=1で、旧ヘッダのenumとは異なる。診断プログラムでは公開FOP型に沿ったローカルPOSIX操作表と、簡易contextを用意した（本番用のnamespace制御ではない）。

### OpenIFは成功。ただしプロセス終了時にクラッシュ

初回の `probe/open.log`、`probe/close.log` では、server.cf未配置でも `OpenIF=1` を取得し、明示的な `CloseIF` も1を返した。これはIF段階のみの結果であり、desktop/sessionや辞書を使った変換成功を意味しない。

どちらもその後のプロセス終了時にSIGSEGV（終了コード139）になった。バックトレースは以下の経路を示す。

```text
LEの終了処理 → CLoaded::~CLoaded → Cmdl_AllForceClose → dlclose → glibcローダー
```

`Cmdl_AllForceClose`（LE offset `0x82b1c`）は、同じライブラリハンドルに対し `dlclose` が0を返す間、繰り返し `dlclose` する命令列を持つ（`0x82b60–0x82b70`）。参照数を使い切った後も無効になったハンドルを渡す構造で、現代glibcでの終了時クラッシュの有力な原因候補。これは新しい診断ホストで再現した **ATOK LE内の終了経路** の問題であり、ユーザー報告の入力中のiiimdクラッシュと同一原因とはまだ言えない。`CloseIF` を呼ばない場合にも再現した。

この終了処理を避けることと、辞書・学習を正常保存することは別問題。今後、通常のdesktop/session終了と保存処理を確認したうえで、LEをアンロードしない別プロセス設計などを検討する。現段階で安易な `dlclose` stubやバイナリ書き換えはしていない。

### desktop/session初期化と辞書アクセスも成功

その後、コンテナに本体の `/opt/atokx3` と `/etc/opt/atokx3` をread-onlyで配置し、serverライブラリだけをup2適用コピーで置換した。コンテナ専用の `probe` ユーザー（uid1000、home=/tmp）を定義し、`/var/lib/iiim/le/atokx3` にuid1000所有の使い捨てtmpfsを用意した。これはホストのユーザー辞書や設定を使わない完全に新規の検証データ。

- `probe/desktop.log`：書き込み用var領域をまだ用意していない段階でも `OpenDesktop=1`、`CloseDesktop=1` を取得。ただし設定・履歴のopenはENOENTだったため、これだけで十分な初期化とは判断しなかった。
- `probe/session.log`：書き込み用var領域を配置した後、`OpenIF=1` → `OpenDesktop=1` → `CreateSC=1` → `DestroySC=1` → `CloseDesktop=1` を取得。標準辞書 `atok20.dic` 等、スタイル `atok20.sty`、電子辞典関連ファイルのopen成功も確認した。
- 初回desktop作成時、LE自身が `/opt/atokx3/share/original/` の設定・スタイルを読み込み、`/var/lib/iiim/le/atokx3/users/probe/` にユーザー設定・辞書類を生成した。ユーザー情報と書き込み可能なvar領域が必要で、`HOME` だけでは保存先を切り替えられない。

命令生成・メモリ管理・wrapperは同梱の `SunIMSubr.c`、`SunIMSubr2.c`、`IMUtil.c` をそのままコンパイルして利用した。診断ホスト側はFOP、命令のログ出力、lookup-startへの簡易応答を担当する。remote listenerは無効、getvalueはNULL、setvalueはログのみ。全ホスト機能を実装したわけではない。sessionのpreedit/statusキャッシュ初期化は `SunIM.c:576–626` を参照した。

### 実際の基本変換と標準候補取得を確認

**基本変換は実測で成功した。** 以下はすべて既存iiimd・libiiimcfを使わず、新しい32bit診断ホストからLE ABI経由で行った。

| 検証ログ | キー列 | 観測した出力 |
|---|---|---|
| `probe/convert-basic.log` | `nihongo → Space → Enter` | preeditが「日本語」、commitが「日本語」 |
| `probe/convert.log` | `nihongo → Space → Space → Enter` | 標準lookupに「日本語」「にほんご」、ラベル1/2、current=1。commitは「にほんご」 |
| `probe/convert-select.log` | 上記2回Spaceの後に `Up → Enter` | Up（keyCode=38, keyChar=0）でcurrentは1のまま、commitは「にほんご」。矢印での選択は未成立 |
| `probe/convert-cycle.log` | `nihongo → Space → Space → Space → Enter` | 3回目のSpaceでlookup currentは1→0へ変化するが、commitは「にほんご」のまま。不一致の原因は未解明 |

実行手順は、`SetSCFocus` → `SetSCValues(SC_TRIGGER_ON_NOTIFY)` → `SendEvent(IM_EventKeyList)`。英字は `IM_VK_*` の大文字keyCodeと小文字keyChar、Spaceは32/32、Enterは10/10を送信した。`SC_TRIGGER_ON_NOTIFY` で `IMM_SET_STATUS` の変換ON（1）を受け取った。

preeditは **全文ではなく変更範囲つきの差分** として出る。「nihongo」入力中は `ｎ`、`に`、`ｈ`、`ほ`、`ｎ`、`んｇ`、`ご` という変更文字列と `chg_first`／`chg_length` を受信した。将来のフロントエンドはこれを蓄積して全文を再構成する必要がある。

2回目のSpaceで `IMM_LOOKUP_START`（reply required）と `IMM_LOOKUP_DRAW` を受け取った。候補文字列・ラベル・現在位置を公開型から読み取れる。診断側のlookup-start応答は `whoIsMaster=IMIsMaster`、`CBPreference=IMPreference` とした。これは最小の試験応答であり、候補選択の互換性まで確認したものではない。

ATOKのAUXクライアント／UIはロードせず、AUXイベントも送信していない。この条件で標準候補が実際に出ることを確認した。一方でfocus時に `IMM_AUX_START_2` 自体は出るため、「AUX命令が一切出ない」という意味ではない。静的には `SetEnableAtokAux` の呼び出しが `CAtokAapGenericMng::SVL_IAm` にあることも確認した（`evidence/atokx3-disassembly.txt:38914–38959`）。

全変換試験はcommit取得・`DestroySC`・`CloseDesktop` まで進んだ後、前述の終了処理でSIGSEGV／終了コード139になった。**変換出力の成功と、プログラム全体が正常終了・安定動作することは区別する。** 未定義AUXシンボルによる実行時エラーは今回の基本入力経路では出なかった。

### 再現方法と保存物

ワークスペース直下で実行する。既存の32bit開発環境、Docker、およびローカルにある `python:3.11-slim` イメージが必要。イメージpullやシステムパッケージ追加は行わない。

```sh
sh investigation/probe/build_probe.sh
python3 investigation/probe/run_probe.py lazy
python3 investigation/probe/run_probe.py now
python3 investigation/probe/run_probe.py session
python3 investigation/probe/run_probe.py convert-basic
python3 investigation/probe/run_probe.py convert
python3 investigation/probe/run_probe.py convert-select
python3 investigation/probe/run_probe.py convert-cycle
```

`now` の終了コード3、IF初期化後の試験の終了コード139は現在の未解決問題をそのまま残したもの。実行ごとの全文ログは `probe/<mode>.log` に保存し、同じmodeの再実行ではそのログを置換する。生成するユーザーデータはコンテナ削除とともに消えるため、現段階では学習の永続性を評価していない。

- `probe/prepare_runtime.py`：本体serverライブラリのコピーとup2 core/de overlay。
- `probe/runtime-libraries.sha256`：コピー元の選択とSHA-256。LEは本体のものをそのまま使う。
- `probe/build_probe.sh`：公開ヘッダ・同梱IML実装と診断ホストの32bitビルド。
- `probe/le_probe.c`、`probe/run_probe.py`、`probe/passwd`：診断ホスト、隔離実行、コンテナ専用ユーザー定義。
- `probe/force-close-disassembly.txt`、`probe/create-sc-disassembly.txt`：終了処理とsession初期化の追加逆アセンブル。

### 次の優先調査（今回の実測を受けた更新）

1. **候補選択の整合性**：標準lookupのカーソル移動が実際のcommitへ反映される仕組みを調べる。まず元のIIIMFのlookup応答・キー処理と、LEの `CAtokEventKeyListMng`／`CIMLLookupMng` を比較する。UpのkeyCharやmodifierの仕様も確認する。「一覧を取得できる」だけでは候補選択完成としない。
2. **終了時クラッシュの切り分けと安全な終了**：`Cmdl_AllForceClose` の重複 `dlclose` を詳細に確認し、session/desktop終了・保存と、ライブラリの終了処理を分離する方法を検討する。別プロセスだから許容するとせず、保存データの整合性を別に試験する。
3. **反復・reset・複数session・学習保存**：変換の反復、focus切替、取消し、未消費キーの返却、保存データを残した再起動と異常終了試験。現状は1session・短い固定キー列のみで、長時間安定性は未確認。
4. これらが通ってからIPC／IBus／Fcitx5へ接続する。今回、core直接呼び出しやiiimd再利用を本命に戻す必要は見つからなかった。

## 追加調査：候補選択の整合性、終了・学習保存（2026-10-03）

前節の未解決事項を32bit診断ホストで追試した。以下は追記時点の結果であり、前節の「保存未検証」「回避策未適用」は前回時点の記録。製品バイナリは変更していない。今回は診断ホストに限定したELFシンボル介入、終了回避、専用データの永続化を追加した。

### 候補選択：標準IML表示とLEの内部表示状態の差を確認

- 新規データの対照試験 `probe/selection-fresh-control.log` では、`nihongo → Space → Enter` が引き続き「日本語」を確定する。
- `probe/selection-cycle-final.log` では、2回Spaceでcurrent=1、3回Spaceでcurrent=0になるが、Enterのcommitは「にほんご」。通常の終了処理とは無関係に再現する（明示的CloseIF後の `_Exit` で終了コード0）。
- `probe/select-number1.log`／`select-number2.log`：候補表示後の数字1/2はいずれも「にほんご」をcommitする。`trace-number1-v3.log` では数字1が新しいpreedit「１」になっており、候補ラベル1の選択ではなく通常文字入力として扱われた。
- `probe/trace-up.log`：Up=38/0はAAJ値 `0xffff` へ変換される。したがって前回のUp試験は適切な特殊キー表現ではなかった。
- `probe/trace-up-symbol.log`／`trace-down-symbol.log`：keyCharにX11 keysym `0xff52`／`0xff54` を渡すとAAJ値 `0x165`／`0x168` を取得する。しかし今回の標準lookup条件では、これでも希望する候補移動・commitの整合は成立しない。特殊キー翻訳の修正だけでは解消しない。
- `probe/select-cycle-reset.log`：3回Space後のResetSCはNULLを返した。「日本語」のcommit取得に代わる手段とは確認できなかった。

逆アセンブルとC++メソッドの診断ログから、以下を切り分けた。

1. `CUILookupMng::SetDataFinished(int)`（`0x5c194`）はAUX sessionがない分岐で `CIMLLookupMng::Start`／`Draw` を呼び、標準IML候補を直接生成する。この経路はオブジェクトoffset `0x68` に1を格納する（`0x5c311`）。
2. 一方 `CUILookupMng::IsShowing()`（`0x5ad70`）が読むのはoffset **`0x64`**。`Show(int,int)` の別経路にはそこへ1を書き込む命令がある（`0x5af65`）。診断ログでは標準候補が実際に表示された後も `IsShowing=0`、`Show(int,int)` の呼び出しは観測されない。
3. `CAtokEventKeyListMng::FeedKey`（追加逆アセンブル `probe/feed-key-disassembly.txt`）には `IsShowing` による分岐がある。今回の候補表示中のキーでもその値は0で、engine operation `0x160` に進む。`Process_KRS_CHANGED`（`0x3fdb4`）はengine packetの文字列と長さを `CCommitMng::CommitString` に渡す。少なくともホストがlookupのcurrentからcommit文字列を勝手に合成しているわけではない。

これは **標準lookupの表示状態と、候補キー処理が参照する内部状態の不一致を示す具体的な手がかり**。ただし、これだけでoffset `0x64` を強制変更すれば正しくなるとは言えない。AUXからの選択通知、callback応答、モード依存の条件などが未実装・未確認で、完成した修正はまだない。内部オブジェクト書き換えや候補文字列の直接commitは行っていない。

元のIIIMF `IIIMP_ICState.cpp:978–1044` はlookup drawのfirst/last/currentをプロトコルへ転送して応答を待ち、lookup processもindex/pageを転送する。この表示転送自体はATOKコアへの候補確定処理ではない。今回のホストは簡易lookup-start応答だけであり、元IIIMF相当の全callback往復を再現したとは主張しない。

### 終了クラッシュ：解放後の再度のdlcloseを実測

`--trace-loader` を使って公開 `dlopen`／`dlclose` を記録した。`probe/loader-unguarded.log` では、`DestroySC=1 → CloseDesktop=1 → CloseIF=1` の後、coreハンドルへのcloseが記録上の参照数 **1→0** に達し、同じハンドルへの次のcloseでglibcローダー内SIGSEGV／139となった。前回の逆アセンブルで見つけた `Cmdl_AllForceClose` の反復closeと一致する。

診断用 `--guard-dlclose` は、観測した参照数が0のハンドル（およびNULL）を実際のローダーへ渡さず **-1** を返す。正当なcloseは実行するため、全closeを成功扱いで無視するstubとは異なる。`probe/loader-guarded.log` と、NULL判定・Docker initを修正して再試験した `loader-guarded-v2.log` はどちらも終了0。core/de/config/te/rt/ae各ハンドルについて、解放済みの追加closeを拒否してループが終了した。最後のNULL closeも拒否した。

この介入結果は、今回の終了クラッシュに重複closeが関与していることを強く裏付ける。ただしこの表は公開API呼び出しの観測数にすぎず、ローダー内部の参照・依存関係を完全にモデル化していない。ハンドル再利用、未観測呼び出し、スレッド安全性、アンロード時の他オブジェクト破棄順序も未保証。**本番用の汎用dlclose修正として採用しない。** ユーザーの以前の入力中iiimdクラッシュとの同一性も未証明。

別の終了試験として、`--exit-style quick` は `UnsetSCFocus → DestroySC → CloseDesktop → CloseIF` を実行した後、LEを明示的にアンロードせず `_Exit(0)` でプロセスを終える。ELF/C++ destructorをスキップして今回の変換試験を終了0にできる。保存できるかは次項で別途確認した。これは隔離workerの候補設計であり、完全な通常終了・全資源解放を実証したものではない。

### 専用ストアで学習保存と再起動を確認

`--store NAME` により、書き込み先を **`probe/stores/NAME/` の新規検証用データ** に限定してbind mountした。実ユーザーの辞書・設定は使用していない。`probe/persistence-results.json` に各試験直後のファイルサイズ・SHA-256・結果を保存した。各ストアに38ファイル（ユーザー辞書、履歴、設定、辞書のplnk等）が生成された。

| 初回ログ → 再起動ログ | 初回の終了 | 次の起動で `nihongo → Space → Enter` |
|---|---|---|
| `persist-learn-1` → `persist-learn-2` | 2回Spaceで「にほんご」を確定、明示的lifecycle後に `_Exit`、0 | 「にほんご」をcommit、0 |
| `persist-guard-1` → `persist-guard-2` | 同じ確定、検証用closeガードで通常return、0 | 「にほんご」をcommit、0 |
| `persist-kill-v2-1` → `persist-kill-v2-2` | 同じ確定、キー列完了直後にSIGKILL、137（DestroySC前） | 「にほんご」をcommit、0 |
| `persist-callback-kill-1` → `persist-callback-kill-2` | 「にほんご」のcommit callback内でSIGKILL、137 | 「にほんご」をcommit、0 |

新規ストアの対照では最初の候補が「日本語」なので、上記は候補順位の学習が次のプロセスへ持ち越されたという行動上の証拠。ユーザー辞書 `users/probe/atok20u1.dic` は150,784byteで、各組の再起動前後で同じSHA-256を維持した。kill試験後の再起動では `atokrh.bin`／`atokch.bin` が変化したため、「全ファイルが保存済み／不変」とはしない。

注意：最初の `persist-kill-1` はDockerのnamespace PID 1がSIGKILLで終了せず、その後通常cleanupまで進んで139になった **無効な異常終了試験**。記録は残したがkill耐性の根拠に含めない。runnerに `--init` を追加してprobeをPID 1から外し、新しい別ストアで `persist-kill-v2-1`／callback試験をやり直した。実際の137と、終了APIへ進まないログを確認した。

今回言えるのは短い1単語の学習が、明示的な終了後だけでなく確定直後のプロセスkillでも残ったことまで。電源断、fsyncによる耐久性、保存write途中の中断、学習辞書全体の構造検査、長時間・大量入力、全設定の保存、複数workerによる同時アクセスは未検証。SIGKILL後に読み込めることは、任意の中断で破損しない保証ではない。

### 再現コマンド・次の焦点

ワークスペース直下で実行する。既存ログを保持したい場合は新しい `--tag` を使用し、学習試験には未使用の `--store` 名を使う（既存ストアを自動初期化しない）。

```sh
sh investigation/probe/build_probe.sh
python3 investigation/probe/run_probe.py convert --keys SPACE,SPACE,SPACE,ENTER --trace-engine --exit-style quick --tag my-cycle
python3 investigation/probe/run_probe.py convert-basic --trace-loader --exit-style normal --tag my-shutdown
python3 investigation/probe/run_probe.py convert-basic --guard-dlclose --exit-style normal --tag my-guard
python3 investigation/probe/run_probe.py convert --keys SPACE,SPACE,ENTER --exit-style quick --store my-learn --tag my-learn-first
python3 investigation/probe/run_probe.py convert --keys SPACE,ENTER --exit-style quick --store my-learn --tag my-learn-restart
python3 investigation/probe/run_probe.py convert --keys SPACE,SPACE,ENTER --abort-at after-keys --store my-kill --tag my-kill-first
python3 investigation/probe/run_probe.py convert --keys SPACE,ENTER --exit-style quick --store my-kill --tag my-kill-restart
```

次は標準lookup経路の状態（offset0x68）とShow経路の表示状態（0x64）の意味・通知経路を追い、正式なABIイベントでコアへ選択を反映できるか確認する。候補currentの変更だけを成功扱いにしない。終了方法は、今回学習を保持できた明示的lifecycle＋worker終了を有力候補としつつ、保存途中の中断・反復・reset・複数sessionと資源使用を追加検証する。IPC／IBus／Fcitx5統合は引き続き後段。

## 追加調査：実際に開いた候補一覧への選択反映（2026-10-03、続報）

ユーザーの方針に従い終了処理の調査は保留し、選択通知に集中した。入力中のIIIMFクラッシュがIIIMF起因かATOK起因かは依然未確定。またユーザーから「通常GUIでは選択文字列と確定文字列がずれた経験はない」「IIIMFからXIMへのフォールバックが影響するか」という情報を受け、最小診断ホストと通常GUIの条件差を優先して比較した。

**今回の重要な訂正：前節で見つけた0x64／0x68の差を、単純な表示フラグのバグと扱ってはいけない。候補データの取得・保持と、実際に選択可能な候補一覧を開くことは別だった。実際に開いた一覧では、既存のキー経路とAUXイベント経路の双方で、コアの選択とcommitが一致する例を確認した。**

### コアへの選択経路を特定

`CAtokAapBasicMng::SetValues`（LE `0x4b830`）はinteger_values[2]の **`0x81001001`** を `SVL_Lookup_SendEvent` に振り分ける。後者（`0x48a44`）の分岐表と命令列を確認し、次を特定した。

- AUX名：`jp.co.justsystem.atokx3.BasicAux`。
- 6個の整数：`[6, 0, 0x81001001, 0, action, ordinal]`。整数・文字列数のヘッダを含むATOK独自payload。
- `ordinal` は **全候補の通算1始まり**（ページ内の番号ではない）。LE内で1を引いてコアへ渡す。
- `action=2`：選択のみ。LEの `CommunicateEngineSC(0x336, index)` を呼び、応答を `AfterFeedKey` へ通してpreedit／候補を更新する。
- `action=1`：選択後にvirtual key `0x31b` を送って確定する。選択はpacket offset `0x100` の16bit indexを使う。

診断ホストの `AUXSELECT<N>`／`AUXCOMMIT<N>` は、公開 `IMAuxDrawCallbackStruct`／`IMInputEvent` を構築し **`if_SendEvent(IM_EventAuxSet)`** から送る。コアの関数を直接呼ばず、ATOK GUIライブラリをロードせず、LE内部のオブジェクトも書き換えない。ただしpayloadの意味は公開IIIMF ABIではなく、今回のATOKバイナリから調べた独自プロトコルである。

`probe/selection-feed-disassembly.txt` では通常数字キーも、候補一覧が開いている場合に `0x336` で選択した後 `0x31b` で確定する経路を持つ。コア側の `EngSelectCand` も `0x336`、`EngSelectCandEx` は `0x338` を使用する（`probe/core-select-disassembly.txt`）。

### 「日本語」の不一致は、開いていない候補一覧を扱っていた条件で発生

初期の追加試験では「日本語」の候補位置が0へ変わっても「にほんご」をcommitした。しかし、語を増やすと以下の差が出た（全て新規ユーザーデータ）。

| 入力と選択 | 結果 |
|---|---|
| `kanji → Space×2 → 数字1` | 「感じ」をcommit |
| `kanji → Space×2 → 数字3` | 「幹事」をcommit |
| `hashi → Space×2 → Up`（keyChar=0xff52） | 候補current=1→0、「橋」をcommit |
| `hashi → Space×3 → Enter` | current=2、「箸」をcommit |
| `kanji → Space×2 → AUXSELECT1/2/3 → Enter` | それぞれ「感じ」「漢字」「幹事」 |
| `hashi → Space×2 → AUXSELECT1/2/3 → Enter` | それぞれ「橋」「端」「箸」 |

「漢字」「箸」ではLEの `CUILookupMng::Show` が実際に呼ばれ、offset0x64が1になる。**追加の表示フラグ介入なしに通常の数字選択が機能する。** 前回の矢印問題についても、一覧が本当に開いている場合のUpは適切なX11 keysymで正常に選択できた。Downは今回希望する次候補移動を確認できておらず、全矢印の対応が完成したという意味ではない。

読み取り専用の診断ログでは、AUXSELECT1時のコア状態が「日本語」ではmode=2/submode=2、「漢字」「箸」ではmode=2/submode=7だった。`SetKohoNoExtMlData`（up2 core `0x29dec8`）は候補位置を変更して `reDispProc` を呼び、`reDispProc`（`0x29d060`）はmode/submodeが2/7のとき `JikohoDsp`、それ以外は別の再表示経路へ進む。候補位置の値だけで、どのモードでも同じ変換文字列更新が起こるわけではない。

「日本語」のSpace連打も2候補を単純に循環するものではなかった。3回Spaceではcore submode=3となり、候補current=0でもpreedit／commitは読み「にほんご」。4回目でsubmode=2に戻り、preedit／commitが「日本語」になる。この条件でlookupのcurrentだけを見て確定文字列を予測することはできない（`core-state-cycle.log`、`nihongo-spaces-4.log` 等）。モードの正式名称は断定せず、観測値として扱う。

### AUX登録で「候補データ」と「表示」の区別を実測

`--aux-identity` はGenericAuxへ最小のidentity message `[5,0,1,0,1]` を送る。LEの `SVL_IAm` がBasicAuxのsessionを登録し、AUX有効の経路へ切り替える。外部GUIを立ち上げず、必要な通知だけを観測した。完全なGUIのversion交渉、機能一覧通知、別session構成は再現していない。

BasicAuxが返す以下のメッセージは、静的な `DRW_Lookup_Show/Hide/SetPage/SetCurrent` と照合した。

| integer_values[2] | 意味 |
|---|---|
| `0x81101001` | lookupを表示 |
| `0x81101002` | lookupを非表示 |
| `0x81101003` | 候補ページデータ。**この通知自体は表示指示ではない** |
| `0x81101004` | 現在の通算ordinal／ページ内ordinalを更新 |

SetPage payloadは43 integers／19 strings。整数[4]は全候補数、[5]は通算現在位置（1始まり）、[6]は当該ページ候補数、[7]はページ内現在位置（1始まり）。strings[0..8]はページ候補、[9..17]はコメント、[18]は省略関連文字列。試験ホストは候補文字列と位置をログに出すだけで、全表示機能を実装していない。

- `probe/identity-nihongo-v2.log`：Space×2で2候補の **SetPageだけ** が来る。lookup-showは来ない。
- `probe/identity-kanji-v2.log`：39候補・9件のSetPage後に **lookup-show** が来る。候補選択後、更新と「感じ」のcommitを取得した。
- 初期の `identity-nihongo.log`／`identity-kanji.log` はビルドエラー後に旧実行ファイルを使ってしまった無効試験。identity比較の根拠は修正・ビルド成功後の `*-v2.log` と後述のregressionログに限定する。

この差は、ユーザーの「GUIで不一致を見たことがない」という情報と整合する。GUI経路では、受け取った候補データを保管することと、選択可能なウィンドウを開くことを区別する。今回の最小ホストが標準IMLの候補データを常に選択可能とみなすと、本来一覧が開いていないモードでも候補選択を送ってしまう。GUIの不具合を再現したと判断するのは早計だった。

`--lookup-bridge` でoffset0x68をIsShowingにORする試験は、まさにこの区別を失わせる。数字からコア `0x336` への通知は出せるが「日本語」のcommit不一致は直らない。`--select-ex` で `0x336→0x338` に置換する試験も直らなかった。両方とも診断用の否定例として保存し、**解決策として採用しない**。

### 実際の一覧に限って、選択・ページまたぎ・確定を確認

`--aux-visible-only` はAUXのshow/hideを独立して記録し、showを受信していない場合とhide後には選択を送らない。範囲外ordinalもホスト側で拒否する。これはsingle-sessionの診断用stateで、本番の複数session管理ではない。

- `visible-kanji-select3.log`：表示中の通算ordinal3へ選択、current通知も3、Enterで「幹事」。
- `visible-kanji-select10.log`：通算ordinal10を送ると第2ページへ移り、ページ内ordinal1が「完二」。Enterも「完二」。ページ内番号1と通算番号10を混同しない。
- `visible-kanji-toggle.log`：3→1→2の選択を繰り返し、最後に「漢字」を確定。
- `visible-kanji-commit3.log`：action1で「幹事」を選択・確定。hide後の追加選択は拒否。
- `visible-kanji-range.log`：ordinal999を拒否し、元の「漢字」を確定。
- `visible-nihongo-reject.log`：SetPageは来るがshowがないため選択を拒否。その後のEnterは表示中preeditどおり「にほんご」。無理に「日本語」をcommitさせない。

`probe/check_selection.py` に12件の新規データ回帰試験を追加し、**12/12成功**。この回帰試験は表示フラグbridge、operation置換、engine traceを使用しない。終了は前項の `_Exit` 経路を試験補助として使うだけで、終了問題の再調査はしていない。`probe/regression-*.log` に結果を保存した。

### XIMとの関係と現時点の判断

今回の一覧・確定の差は、XIMを起動せず、同じLE／同じcoreで、候補数・モードとBasicAux登録条件の違いだけで観測された。したがって **今回の診断ホストの現象を説明するためにXIMへのフォールバックを仮定する必要はない**。一方、ユーザーの実際のアプリでどの経路が選ばれているかは記録していないので、XIMの影響が一般に無いとも断定しない。

同梱ソースにも `iiimxcf/htt_xbe/src/main.cpp` の「IIIMX XIM Server」など、XIMフロントエンドがある。「XIM経由」というだけで、独立した別ATOKコアへ切り替わったことやIIIMFサーバーを使わなくなったことを意味するとは限らない。経路差を実証するには実アプリの使用モジュール、XMODIFIERS等、接続先・AUX通知を比較する必要がある。今回はGUI通常動作の故障や、入力中クラッシュの原因について結論を出していない。

### 更新した方針と再現方法

コアへの選択反映は、**実際に開いた候補一覧＋既存のAUX選択イベント** の条件では成立する。新ホストは候補キャッシュ／表示／現在位置を別管理し、候補文字列をホストで勝手にcommitしない。標準IMLのみの最小経路を唯一の正解とせず、GUIライブラリに依存しない小さなATOK AUXアダプターを有力な互換経路とする。

```sh
sh investigation/probe/build_probe.sh
python3 investigation/probe/run_probe.py convert --word kanji --keys SPACE,SPACE,3 --exit-style quick --tag my-kanji-number3
python3 investigation/probe/run_probe.py convert --word kanji --keys SPACE,SPACE,AUXSELECT10,ENTER --aux-identity --aux-visible-only --exit-style quick --tag my-aux-page2
python3 investigation/probe/run_probe.py convert --keys SPACE,SPACE,AUXSELECT1,ENTER --aux-identity --aux-visible-only --exit-style quick --tag my-cache-only
python3 investigation/probe/check_selection.py
```

残る選択関連の焦点は、完全なAUX交渉の最小要件、cancel/reset/focus変更時の一覧状態、候補属性・省略／同音語、ページ移動キー、学習後の候補順位、複数session間の状態分離。今回の12例だけで全語・全操作の完成とはしない。終了と入力中クラッシュは別課題として保留する。

## 追加調査：取消し・focus復帰・ページ移動・同一session反復（2026-10-03、続報）

終了・クラッシュはユーザー指示どおり保留し、候補操作の状態遷移を検証した。既存の隔離環境、最小BasicAux登録、表示／候補データの分離、`SendEvent` 経由の通知を引き続き使用する。内部表示フラグの変更やoperation置換は使用していない。

### 取消しは成立するが、ResetSCは空実装

- `probe/lookup-escape-trace.log`：Escape（keyCode=27、keyChar=0xff1b）はAAJ `0x11b` に翻訳される。候補一覧を開いた状態から送ると、preeditが空になり、lookup-hideが来る。次のEnterはcommitではなく `IMM_KEYPRESS` としてホストへ返却された。今回のスタイルでは **Escが変換全体を取消す**。
- `probe/lookup-escape-newword.log`／`regression-aux-escape-newword.log`：取消し後の古いAUXSELECT3を拒否し、同じsessionで `hashi` を新しく入力・変換して「箸」を確定できた。
- 一方 `probe/reset-sc-disassembly.txt` の `CAtokSessionMng::ResetSC`（LE `0x38280`）は、単にEAXを0にしてreturnする7byteの関数。**コアへのreset操作はない。**
- `lookup-reset-confirm.log`／`regression-aux-reset-noop.log` でも、ResetSCの返り値はNULL、候補一覧は表示中のまま。その後のAUXSELECT3とEnterで、reset前の変換に対する「幹事」をcommitした。前の調査でNULLを取得したのは「文字列がなく、変換が消えた」証拠ではなかった。

新ホストでResetSC=NULLを成功した取消しと解釈してUIだけ消すと、見えないコアの変換状態が残る。試験で確認できたEsc取消しと、汎用フロントエンドのreset要求の意味（未確定文字列を捨てるのか返すのか）は区別して設計する。今回LEのResetSC実装は変更していない。

### focus喪失は一覧を閉じるが、変換状態は復帰する

`probe/lookup-refocus.log`／`regression-aux-refocus.log`：

1. `kanji → Space×2` で一覧を表示。
2. `UnsetSCFocus` を呼ぶとAUX lookup-hideが来る。非表示中のAUXSELECT3はホストが拒否する。
3. `SetSCFocus` で39候補のページデータとlookup-showが再通知され、同じ一覧が復帰する。
4. 復帰後のAUXSELECT3／Enterが「幹事」をcommitする。

したがって、今回のfocus喪失は「変換を取消す」操作ではない。UIは非表示にしつつ、再focus時のページデータ・現在位置・showを処理する必要がある。`regression-aux-page-hidden.log` では非表示中のページ移動も拒否し、復帰後のページ移動を受け付けた。複数session間のfocus切替はまだ未検証で、単一sessionの往復結果に限定する。

### 明示的なAUX前後移動・ページ移動を確認

`SVL_Lookup_SendEvent` の分岐表を引き続き調べ、次のactionを実測と照合した。payloadは前節と同じ `[6,0,0x81001001,0,action,0]`。対象は表示中の一覧だけとする。

| action | 操作 | LEのvirtual key | `kanji` 初回一覧での実測 |
|---|---|---|---|
| 4 | 次候補 | `0x308` | 通算ordinal2→3、commit「幹事」 |
| 5 | 前候補 | `0x309` | ordinal2→1、commit「感じ」 |
| 6 | 次ページ | `0x33e` | ordinal10／ページ内1へ移り、数字1で「完二」 |
| 7 | 前ページ | `0x33f` | 第2ページからordinal1へ戻り、数字1で「感じ」 |

診断トークンは `AUXNEXT`、`AUXPREV`、`AUXPAGEDOWN`、`AUXPAGEUP`。通常の `IM_EventAuxSet` で送信し、core直接呼び出しはしていない。

- `lookup-page-wrap.log`／`regression-aux-page-wrap.log`：最初のページから前ページへ移ると、最終ページ（通算ordinal37、3候補）へ折り返す。そこから次ページでordinal1へ戻る。
- `lookup-last-page.log`／`regression-aux-last-page.log`：最終ページの通算ordinal39を選択・確定し、「観じ」を取得した。最終ページは9件ではないため、候補数を固定せずpayloadのpage_countを使う。
- 初期の `lookup-aux-next.log`／`lookup-aux-prev.log`／`lookup-aux-pageup.log`／`lookup-aux-pagedown.log` はトークン名の前後割当を仮置きした試験。実測で逆方向と分かったため修正した。正しい割当の根拠は **`*-v2.log` とregressionログ**。古いログは調査経過として保持する。

生のPageDown（keyCode=34、keyChar=0xff56）、PageUp（33／0xff55）も送ったが、今回のATOKスタイルでは候補ページ移動にならなかった。`lookup-page-down.log` は後続数字1で「漢」だけ、`lookup-page-up.log` は「二」だけをcommitした。数字1はその時点の候補ページの1番を選ぶ操作として一律に扱えない。既定スタイルの特殊キー機能割当を尊重し、フロントエンドの候補UIでページ移動したい場合は、確認できたAUX action6/7を使うのが現在の有力な経路。全アプリのPageUp/PageDownを無条件に置き換える方針ではない。

### 学習による候補順変更を含む同一session反復

`probe/lookup-repeat.log`／`regression-aux-repeat-learn.log` は同じsessionで次を実施した。

```text
kanji → 候補3を確定「幹事」
hashi → 候補3を確定「箸」
kanji → 候補1を確定「幹事」
```

初期の `kanji` の候補1は「感じ」だったが、学習後の候補1は「幹事」。一覧を再び開くたびに最新の候補データを使う必要があり、「ordinal1＝感じ」のような固定対応は成立しない。各確定後にhideを受け、次の変換でSetPage／showを再取得できた。

さらに **`probe/check_repeated_selection.py`** を追加し、`kanji`／`hashi` を交互に20回、同じsessionで変換・候補3を確定した。各回の現在のAUXページから選択対象文字列を取得し、commitと比較する（期待文字列を固定しない）。**20/20一致**。`probe/regression-repeat20.log` に全文を保存した。

観測したcommitは「幹事、箸、漢字、端、感じ、橋、…」と学習に応じて変わった。20回の一致は、単なる固定語列の再現ではなく、更新された候補ページとコア確定の対応を確認した結果。ただし長時間安定性、メモリ増加、複数session・並行アクセスの検査ではない。

### 回帰試験と現時点の設計上の要件

`probe/check_selection.py` を12→**24例**へ拡張し、全例成功。追加した試験はEsc取消しと未消費Enter返却、取消し後の再入力、ResetSCのno-op検出、focus往復、学習後の再変換、前後候補移動、前後ページ・折り返し、最終ページ、非表示中のページ操作拒否。ResetSCの試験がPASSなのは、空実装という観測を回帰チェックできたためであり、reset機能の完成を意味しない。

```sh
sh investigation/probe/build_probe.sh
python3 investigation/probe/check_selection.py
python3 investigation/probe/check_repeated_selection.py
python3 investigation/probe/run_probe.py convert --word kanji --keys SPACE,SPACE,UNFOCUS,AUXPAGEDOWN,FOCUS,AUXPAGEDOWN,1 --aux-identity --aux-visible-only --exit-style quick --tag my-refocus-page
```

新ホストに必要な状態管理は、少なくとも (a) 変換中のpreedit、(b) 候補キャッシュと通算／ページ内位置、(c) 一覧の表示状態、(d) focus、を分離すること。hideは取消し・focus喪失・確定のどれでも来るので、hideだけをコアresetと扱わない。選択・ページ移動の拒否条件と、学習後のキャッシュ更新も必要。

次の候補操作関連の課題は、最小AUX交渉の要件を固定すること、複数sessionへの状態分離、候補属性／同音語・省略関連payload、汎用フロントエンドreset要求への意味の対応付け。今回の診断cacheは引き続きsingle-session用で、本番アダプターとして完成してはいない。終了・入力中クラッシュは調査対象に戻していない。

## 追加調査：AUX登録とversion交渉の最小要件（2026-10-03、続報）

候補操作で必要だったBasicAux登録を、GenericAux登録、AUX一覧通知、version／機能flag交渉から切り分けた。終了・クラッシュの調査は保留のまま。隔離した新規ユーザーデータで、公開 `IM_EventAuxSet`／`IM_EventAuxGet` を使用した。

**今回の範囲での最小条件は、既存のfocus／TriggerOnに加え、BasicAuxのidentityを現在のsessionから送ること。AUX一覧通知とversion／flag交渉を省略しても、一覧表示、選択、ページ移動、確定は成立した。** ただし、通常GUI全機能や別versionの製品について不要と断定したものではない。

### 3種類のメッセージは役割が違う

送信先名は全て `jp.co.justsystem.atokx3.GenericAux`、aux_index=0とした。

| 操作 | イベント／integer payload | 設定するもの |
|---|---|---|
| BasicAux identity | AuxSet `[5,0,1,0,1]` | AUX有効化、desktopのAUX slot1に現在のsessionを登録、BasicAux開始 |
| GenericAux identity | AuxSet `[5,0,1,0,0]` | AUX有効化、slot0のsession登録。**slot1は登録しない** |
| AUX一覧通知（2件） | AuxSet `[7,2,2,0,2,0x11006,0x11006]`＋GenericAux/BasicAuxのUTF16文字列 | slot0/1の一覧version・domain名。session登録はしない |
| 交渉要求 | AuxGet `[7,0,0xff200000,42,0,0x11006,flag]`、文字列なし | 要求元sessionへ既に登録済みのAUX slotにversion／flagを記録、応答を返す |

各ヘッダの先頭はinteger数、2番目はstring数。identityの最後の値はAUX slot indexで、versionではない。slot1を指定したidentityをGenericAuxへ送る構造であり、「BasicAux宛てに何か送れば登録できる」という意味ではない。

静的根拠は `probe/aux-generic-identity-disassembly.txt`、`aux-negotiate-disassembly.txt`、`aux-version-disassembly.txt`、`aux-routing-disassembly.txt`。

- `SVL_IAm`（LE `0x4764c`）はsession／desktopを確認し、`SetEnableAtokAux`、指定slotの `SetSession`、`Start(slot)` を呼ぶ。BasicAux slot1ではdestroy状態の解除も行う。version情報を登録条件として読まない。
- `SVL_PutAuxList`（`0x47550`）は件数（最大32）を読み、先頭から各slotのversion／domain名を設定する。今回の2件リストはGenericAuxとBasicAuxだけを扱い、通常GUIの全AUXカタログを再現していない。
- `CAtokAapMng::Draw`（`0x43184`）はAUX有効状態と、対象slotに登録されたsessionの有無を確認する。今回の通常lookup通知に必要なのはこの登録で、確認した分岐では交渉version／flagを表示の条件にしていない。強制通知用引数による別分岐もあり、全AUX通知に同じ条件が必須とは断定しない。
- version setterは値0を保存せずreturn0、非0値を保存する。flag setterは0も保存する。この実装だけから「version値0が許可された互換version」と解釈してはいけない。

### 交渉はGetValues応答で、応答と状態更新を区別する

`GRQ_Negotiate` はinteger数7／string数0とpayloadヘッダ7／0を確認する。`GetValues` はcommand `0xff200000` をこの処理に振り分ける。診断ホストは `IMInputEvent.auxget.fromaux` に要求を置き、`if_SendEvent` 後にLEが設定した **`auxget.toaux` を読み、sessionのiml_delete前にログへ写す**。非同期AUX drawと同一視しない。

実測応答は次だった。

```text
integers: [7,2,0xff300000,42,0,0x11006,1]
strings:  server host name, user name
```

42は要求で指定した相関用の値で、応答へコピーされる。server側versionは0x11006、flagは1で固定して構築される。要求flagを0にしても同じ応答だった。**応答flag1は、クライアントflagとの積集合を計算した結果ではない。** bit0のGUI機能上の意味は未確定で、今回は生の0／1として比較しただけ。応答成功を「全機能の互換性を確認済み」と扱わない。

`GRP_Negotiate` はdesktopの32個のAUX slotを走査し、`GetSession()==要求元session` のものだけに `SetVersion_Negotiate` と `SetFuncFlag` を呼ぶ。一覧に名前があるだけの未登録slotには保存しない。**未登録でも応答は作る**ため、応答を受け取った事実だけではBasicAuxの交渉済みを保証しない。

この違いを、元setterを変更せず呼び通す診断traceで確認した。

| 送信順 | 保存先slot数 | 候補操作 |
|---|---:|---|
| negotiate1だけ | 0 | BasicAux表示通知なし |
| negotiate1→basic | 0（交渉した時点） | BasicAux登録後は候補操作可能だが、交渉metadataは保存されていない |
| basic→negotiate0/1 | 1 | version／flagをBasicAuxへ保存、候補操作可能 |
| generic→negotiate1 | 1 | GenericAuxにだけ保存。BasicAux表示通知なし |
| generic→basic→negotiate1 | 2 | 両方のslotに保存、候補操作可能 |
| list→negotiate1→basic | 0（交渉した時点） | 一覧通知はsession登録の代わりにならない |

したがって、候補だけの最小アダプターはBasicAux登録のみで成立するが、交渉結果も保持したい場合は **登録→交渉** の順にする。これは確認できたLEの状態更新順であり、通常GUIの実際の送信順を採取した結果ではない。

### 省略・順序比較14例の結果

`probe/check_aux_handshake.py` を追加。各例で新規データを使い、`kanji → Space×2 → AUXPAGEDOWN → 数字1` を送り、候補通知、metadata setterの呼出し数、commitを比較した。

- BasicAux登録あり：次ページの通算ordinal10へ移動し、ページ内1の「完二」をcommit。
- BasicAux登録なし：AUX showが届かないのでページ移動をホストが拒否。通常数字経路で「感じ」をcommit。これは変換不能ではなく、BasicAux経路が成立していない対照例。
- `basic` 単独、`basic,negotiate0/1`、`list,basic`、一覧・交渉の順を変えた組合せ、GenericAuxのみ等、**14/14例が期待した通知／保存／確定と一致**。
- 既存の選択・状態遷移回帰24/24、同一session反復20/20も再実行して一致を確認した。

主な結果は `probe/regression-handshake-*.log`。metadata traceは `--trace-engine` 時のみ出力し、setterの挙動は変更しない。既存のbridge／operation remapは使っていない。

注意：初期の `handshake-list.log`、`handshake-list-basic.log`、`handshake-list-basic-negotiate1.log` では一覧commandを誤って3としたため、domain文字列がcommitされた。GenericAuxの一覧commandは **2**（3は別機能）。この3つは無効な一覧交渉試験として保持し、一覧通知の根拠には使わない。修正・再ビルド後の `handshake-v2-*`、`handshake-meta-*`、`regression-handshake-*` を採用する。

### 再現と残る範囲

```sh
sh investigation/probe/build_probe.sh
python3 investigation/probe/check_aux_handshake.py
python3 investigation/probe/run_probe.py convert --word kanji --keys SPACE,SPACE,AUXPAGEDOWN,1 --aux-handshake list,basic,negotiate1 --aux-visible-only --trace-engine --exit-style quick --tag my-handshake
```

`--aux-handshake` は指定順に `basic,generic,list,negotiate0,negotiate1` を送る診断オプション。`--aux-identity` は従来どおりBasicAux identityのみ。今回の比較はfocus→TriggerOn後、文字入力前の同一sessionで実施した。入力途中でのAUXの後付け、別session上のGUI AUX所有、desktop間の分離、全version間互換、flag bitの意味、全AUX機能は未検証。

現在の結論は「通常GUIを丸ごとロードしなくても、候補操作に必要な最小登録を公開イベントで再現できる」。ただし独自payloadの境界検証、sessionごとの候補／表示状態、resetの意味付け等は本番ホストに必要。LEの各SetValuesは入力長を一律に厳格検証するわけではないため、将来のアダプターでは今回の固定長を安易に可変入力へ一般化しない。次はこの最小条件を前提に、AUX所有sessionと入力sessionの分離を調べる余地がある。終了・クラッシュは引き続き保留。

## CによるローカルAUXアダプター試作（2026-10-03）

ユーザーの承認を受け、調査コード内にあったAUX処理をCモジュールとして分離した。**`investigation/host/atok_adapter.c`／`.h`** が独立した状態管理・イベント変換部分で、既存32bit診断ホストから利用する。まだ単独workerやIPCサービスではなく、IBus/Fcitx5接続も含まない。製品LE/coreは変更せず、終了・入力中クラッシュの調査も再開していない。

### 実装した境界

- 入力sessionごとに caller-owned `atok_adapter` を持ち、focus、候補表示、通算／ページ内位置、候補文字列、preeditを分離する。モジュール自体にglobalなUI状態はない。
- 候補／preeditのUTF16文字列をコピーして所有する。LEのinstruction領域を `iml_delete` した後も参照可能。ページ置換は全候補を検証・コピーできた後に行う。
- `IMM_PREEDIT_DRAW` の `chg_first/chg_length` に従う差分適用でpreedit全体を復元する。`IMM_PREEDIT_DONE` はpreeditを空にする。
- BasicAuxのshow/hide、ページ43 integers／19 strings、current通知について固定長と範囲を検証する。候補最大9件、1文字列最大32768 UTF16単位、総候補数65535を試作の上限とした。別形式は推測せずエラー。
- 最小identityと選択／前後候補／ページ移動の `IM_EventAuxSet` を構築する。選択にはfocus・show・ページ取得・有効ordinalを要求する。
- **LEが返した `IMM_COMMIT` だけ** を出力callbackへ渡す。未消費キーも別のcallback種別で返す。候補文字列からcommitを生成しない。

要求オブジェクトは自身のinteger配列／aux構造体へのポインタを持つため、構築後に移動・コピーせず、同期 `SendEvent` 終了まで保持する。commit/key callbackのoperandは呼出し中だけ有効な借用値で、将来IPCへ非同期送信するならcallback内でコピーする必要がある。モジュールは信頼済みのローカルABIオブジェクトを受け取り、不正ポインタを含む外部wireデータを直接解析するものではない。

診断ホスト `probe/le_probe.c` はsessionポインタごとのadapterを登録するよう変更し、strict AUX要求・commit／未消費キー出力を新モジュールへ接続した。focus設定はLEのfocus呼出しより先にadapterへ伝える。session破棄後にadapterが所有する文字列を解放し登録を外す。診断registryは最大16slot・同期処理で、並行server実装ではない。非strictオプションには過去の診断用イベント経路を残してあるが、本モジュールの正式なlookup APIは非表示選択を許可しない。

### 単体試験

`host/test_adapter.c`／`test_adapter.sh` を追加し、32bit実行とnative ASan/UBSan実行の双方で成功した。

- 元の候補bufferを書き換えてもcacheが保持されること。
- 2つのadapterの候補／preedit／出力先が混ざらないこと。
- データ取得だけでは表示／選択可能にならないこと。
- focus喪失で非表示になるが変換cacheは保持され、focus復帰だけでは勝手に表示されないこと。
- header不一致、候補数超過、範囲外ordinal、不正preedit差分を拒否すること。
- 失敗したページ更新で既存cacheを部分的に上書きしないこと。
- 選択要求ではcommitが出ず、実際のcommit命令だけが出力されること。

sanitizerの検査対象は新しい純Cアダプターであり、ATOK製品コードや全ホストの安全性を保証する結果ではない。feedback／候補属性／コメント／省略文字列はまだ保存・描画していない。

### 実LEの2入力sessionで状態分離を確認

`convert-two` シナリオと **`probe/check_two_sessions.py`** を追加。1desktop上に2つの実LE sessionを作り、次を確認した（新規ユーザーデータ）。

1. Aで `kanji` の候補3を選択し「幹事」を未確定で保持、その後unfocus。
2. Bをfocus・TriggerOnし、BasicAuxをBへ登録。`hashi` の候補3を選択して「箸」を未確定で保持。
3. Aのcacheは非表示・39候補・ordinal3・preedit「幹事」。Bは表示中・9候補・ordinal3・preedit「箸」。
4. Bをunfocusし、AへfocusとBasicAux再登録。Aの一覧とpreeditが復帰し、Enterで **Aから「幹事」** をcommit。
5. Bへ戻しBasicAux再登録。Bの一覧とpreeditが復帰し、Enterで **Bから「箸」** をcommit。
6. 最後は両方のpreeditが空で、候補は非表示。

出力callbackへ渡したsessionポインタを `commit_session` として記録し、どちらのcommitかも検証した。**実LEの2session試験成功**。全文は `probe/regression-adapter-two.log`（探索時の結果は `adapter-two.log`）。

これは **shared desktop上のBasicAux所有先をfocus切替時に明示的に再登録した条件** の結果。独立した第3のAUX所有sessionから別入力sessionへ自動routingできること、複数desktopや並行アクセスの安全性を確立したものではない。汎用的なAUX所有session分離には引き続き検証の余地がある。

### 既存回帰と次の段階

新モジュールをリンクした状態で、選択・状態遷移 **24/24**、AUX登録・交渉 **14/14**、同一sessionの学習込み反復 **20/20** を再実行して成功。表示フラグbridge／operation remapは使用していない。保存済み `regression-*.log` は今回の実行結果に更新した。

```sh
sh investigation/host/test_adapter.sh
sh investigation/probe/build_probe.sh
python3 investigation/probe/check_selection.py
python3 investigation/probe/check_aux_handshake.py
python3 investigation/probe/check_repeated_selection.py
python3 investigation/probe/check_two_sessions.py
```

利用方法と制約は `host/README.md`。次に進めるなら、今回のmodule境界を維持し、LE初期化／呼出し部分を診断ログから分けたworkerと、小さなローカルIPCを作る。IPCはUTF16／UTF8の扱い、session ID、focus、候補page/current/show、commit、未消費キー、エラーを明示し、LE callbackの借用ポインタを外へ出さない設計が必要。reset要求の意味付け、候補属性、追加AUX通知、長時間運用は未完成。終了・入力中クラッシュは別課題として保留する。

## ATOK X3 Fcitx Connector：独立worker＋IPC試作（2026-10-03）

Kubuntu/Fcitx5を最終対象とする `atok-x3-fcitx-connector/` リポジトリを作成し、製品資産とソース／証跡を分離した。初期コミットは `2242ef8`。ATOKバイナリ、辞書、ユーザーデータ、配布アーカイブ、同梱IIIMFソース／ヘッダは一切収録していない。ビルド時はリポジトリ外の資産を明示的に参照する。

その上で診断ホストから、**診断interposition・internal ATOK呼出しを含まない32bit C worker** を独立させた。実装は `src/host/le_host.c`（LE初期化・session）、`local_fop.c`（local POSIX backend）、`src/worker/main.c`（dispatch）、`src/ipc/wire.c`（長さ付きframing）。既存AUXアダプターをそのまま利用する。

Unix domain socketで64bit Pythonクライアントと接続した。wireはbig-endian u32と長さ付きUTF16BEだけで、ABI構造体／pointerは渡さない。session作成／破棄、focus、キー、候補選択／ページ移動、状態取得を受け、実LE commit・未消費キー・session別snapshot・error・completionを返す。単一接続・同期処理、最大16session。focus移動時は旧sessionをunfocusし、BasicAux所有を新sessionへ登録する。TriggerOnは初回だけ。候補cacheからcommitを生成しない。

frame長は16〜1048576、versionは1のみ。各要求payloadは固定長検証後にLEへ渡す。親directoryは同UID所有かつprivate、SO_PEERCREDで同UID確認。既存socket pathは上書きしない。partial frame／長さ超過／version不一致は切断。file backendはsandboxではなく、現時点では**従来同様のfresh store隔離コンテナのみで実LEを検証**。実ユーザー設定／辞書への接続は未対応。

### 検証結果

- adapterとframingの単体試験：32bitとnative ASan/UBSan、双方PASS。framingはcoalesced frames、EOF／truncation、長さ境界、生成した1000種類の長さも検査。
- IPC越しの選択・状態遷移：**23/23 PASS**。既存24例からRESET no-op試験だけ除外し、未定義のreset APIは作らなかった。
- 同一sessionの学習込み候補／確定比較：**20/20 PASS**。
- 実LEの2session：Aに「幹事」、Bに「箸」を未確定保持し、focus往復で復帰、**それぞれ正しいsessionへcommit**。
- Esc後の選択拒否とEnter forwarding、`nihongo`の非表示cache拒否、session破棄／再作成、16session上限：PASS。
- oversized／短いframe／version不一致／partial header／partial payload：**5種類とも切断・exit=10**。
- 従来probeの24例・交渉14例・反復20回・2sessionも再実行して成功。

Up試験の最初のIPCクライアントはkeysymをkeyCodeへ入れていたため不一致となった。元probeと同じ **IIIMF keyCode=0x26／keyChar=0xff52** へ修正して一致した。Fcitx5からの汎用キー変換はまだ実装していない。これは製品側の障害を示す結果ではない。

仕様と再現手順はリポジトリの `docs/ipc-v1.md`／`README.md`。request/reply全文と状態／commitのtranscript、worker出力、試験集計は `docs/evidence/ipc-prototype/` に保存し、SHA256一覧を付けた。旧176ログと初期報告の本文は維持し、リポジトリ側のREPORTにもこの節を追記する。

次の段階は実環境のuser/config mappingとキー変換を設計し、64bit C++ Fcitx5 addonへ接続すること。IPCはまだ未安定、候補属性／status／reset／再接続／supervision／非同期frontendは未完成。長時間安定性・Kubuntu上の入力は未検証。明示的lifecycle後の `_Exit` は従来試験方式を継続しただけで、終了・入力中crashの修正ではなく、両調査は引き続き保留。

### GUI環境への移動・セッション引き継ぎ

現環境にWaylandがないとのユーザー申告を受け、Kubuntu側の新環境・新セッションで再開するため `atok-x3-fcitx-connector/docs/HANDOFF.md` を整備した。GUIなしでもworker／IPC／キー変換の単体開発は継続でき、addonのビルドにもGUIは不要。ただしFcitx5開発ライブラリは必要で、実入力・候補UI・focus・toolkit連携の確認には稼働中Fcitx5とGUI、Wayland固有経路の確認には実Wayland sessionが必要。ここではGUI設定変更やaddon実装を追加していない。

引き継ぎ文書には現状、検証結果、外部tree構造、環境依存（multilib、既存Docker image、host UID=1000）、再現手順、キー／文字列／状態の設計上の注意、次の作業、保留事項、新セッションへ貼る開始文を記載した。**IPC追加分と引き継ぎ文書は未コミット**であり、HEAD `2242ef8` のcloneだけでは移動できない。未追跡ファイルを含むworking treeとGit metadataを移すか、利用者が確認して追加コミットしてから移す。製品資産は引き続き別保管し、生成物は再ビルドする。

## Docker中心の新環境での再検証（2026-10-05）

実HEADは `893efa9`、開始時の未追跡ファイルは前の依頼で作成した `AGENTS.md`。
ホストはUbuntu 26.04.1 LTS / Linux x86_64、UID=1000、Docker Engine 29.8.2。
ホストに `/lib32` と `/usr/lib32` はなく、既存の試験用イメージもなかったため、
ホストへ依存を導入せず `tools/docker/Dockerfile` で32bit開発・実行環境を構築した。
GCC 12.2.0、Python 3.11.17、multilib、make、Git、Docker CLIをイメージ内に導入。
製品資産はbuild contextに入れず、イメージにも同梱しない。

`tools/docker/check.sh` は同じ絶対パスを共有する開発コンテナから既存runnerを実行する。
runnerに試験イメージ選択とコンテナ内32bitライブラリ利用の設定を追加し、
従来のホストライブラリmount方式も既定として保持した。
開発controllerはホストDocker socketを利用するためsandboxではないが、
実LE試験コンテナにはsocketを渡さず、network無効・製品読取専用・fresh storeを維持した。
runtimeはリポジトリ外の既存コピーへbase＋up2 core/deを準備した。

最初は全回帰試験成功後、Git不足で監査のみ失敗した。
Git追加後、native PIE ASan単体試験が断続的に終了139となり、同一バイナリでも
成功・失敗が混在した。非PIE版adapterは100回連続成功したため、単体試験の
sanitizer版のみ `-fno-pie -no-pie` に変更し、ASan/UBSanを維持した。
根本原因は未確定であり、製品／workerの障害と判断していない。

最終的に `make test probe worker check-ipc check-probe` とworking-tree監査を
コンテナ内で実行し終了コード0。adapter／wireの32bitとnative ASan/UBSanがPASS、
IPC選択23/23、学習込み反復20/20、2sessionの保持と正しいcommit先、
不正frame5種類の切断・exit=10、16session上限等を再確認した。
probeも選択24/24、AUX交渉14/14、反復20/20、2sessionがPASS。
その後native非PIE adapter／wire sanitizer版を各100回連続実行し、双方100/100 PASS。

今回のログ・transcript・イメージ情報・パッケージ版・SHA256は
`docs/evidence/docker-revalidation-2026-10-05/` に新規保存した。旧証跡は上書きしない。
再現手順は `docs/docker-testing.md`。ホストへのパッケージ導入、実ユーザーデータ接続、
GUI設定変更、Fcitx5／Wayland実入力検証は行っていない。
終了処理・入力中クラッシュの調査は引き続き保留。

## Fcitx5対象API・Dockerビルド・非同期IPC・単一context試作（2026-10-05）

利用者の依頼で、既存のDocker回帰対応と証跡を `4a1f523` に先にコミットした。
作成者情報がホストで未設定だったため、利用者の承認に基づき直前コミットと同じ
名前・メールをそのgit commitだけに指定した。global Git設定は変更していない。

ホストFcitx5は未導入でAPT候補は5.1.19-1、接続sessionはTTY。
Ubuntu 26.04の別Docker開発imageへFcitx5とcore/config/utils開発パッケージ5.1.19-1、
G++ 15.2.0、CMake 4.2.3を導入。対象ヘッダはC++20を使用する。
ホストへのパッケージ導入、Fcitx/KWin/IME設定変更は行っていない。
上流5.1.19のengine、input context、text、instance、loader APIを確認し、
新規 `src/fcitx5/`、CMake target、addon／入力メソッド定義を実装した。

IPC clientはnonblocking socketをFcitxイベントループへ登録し、1要求ずつDONEまで処理。
待機queue上限256、I/O callback budget 64KiB、connect／transaction deadline 3秒。
frame分割／結合、request ID、ERROR/DONE、UTF16文字列とcaret境界を検査する。
workerの10秒read timeoutは無入力にも作用するため、session存在中のidle時に
2秒間隔でSTATEを送る。worker／製品コードは変更していない。
切断時はqueueとUIを無効化し、DONE不明の要求の自動replay・再接続は行わない。

単一contextをworker sessionへ対応させ、focus、限定キー、panel preedit、LE commit、
未消費キーを接続。入力文字列はUTF16からUTF8へ、caretはUTF8 byte offsetへ変換。
Fcitx coreがunfocus時にclient preeditを自動commitし得るため、inline preeditは空にし、
入力パネル側だけにpreeditを表示する。commitはLE命令だけから出す。
元キーはacceptした後、LEのFORWARDで一度だけ返す。release／未対応キーも先行要求の
後へ並べる。修飾bit互換性は未検証なので修飾付きキー等はworkerへ渡さない。
弱いcontext参照とsession IDでcontext破棄後の遅延出力を拒否する。
第二contextはpass-through。frontend resetは未対応なので接続を停止する。

製品なしのCTestは通常版2/2、非PIE ASan/UBSan版2/2がPASS。
模擬workerの遅延中もイベントループtimerが動き、fragmentation/coalescing、
ID・session不一致、ERROR/DONE不整合、oversize、途中EOF、commit後DONE前のEOF、
timeout、queue上限、UTF16 surrogate／caret、private directory／socket mode検査を確認。
模擬frontendではpreedit／commit／元キー転送／第二context拒否／unfocus非確定／
reset時停止／破棄後遅延COMMITを確認。別suiteでSharedLibrary loader、factory、
入力メソッド定義を読み込めることを確認した。

初期の実LE接続ではEsc後のpreedit文字列は空だったが、空文字列から作ったFcitx Textの
pieceが残り `Text::empty()` がfalseとなって試験clientのassertが失敗した。
これは新規connectorのUI表現の問題で、空snapshotにはdefault Textを使って修正した。
製品のクラッシュと判断していない。試験用Instanceを同一processで複数作る場合の
CLI parser状態も `optind=0` で初期化し、addon全無効の条件を維持した。

その後、従来のfresh store隔離を維持した別コンテナ間で、実LE workerへの接続がPASS。
試験用Fcitx Instanceと模擬frontendからengine APIを直接呼び、`kanji`→Space×2の
preedit「漢字」と実LE commitの一致、`hashi`→Esc取消し、Enter FORWARD一度、
12秒無入力後の再入力、context破棄を確認。client終了0、worker終了0。
通常のアプリfrontendからの実入力やKubuntuの実GUI成功を確認した結果ではない。

既存CLI回帰も再実行し `make test probe worker check-ipc check-probe` と監査がPASS。
新規証跡は `docs/evidence/fcitx5-prototype-2026-10-05/`、手順と制限は
`docs/fcitx5-prototype.md`。旧証跡は上書きしていない。
今回のFcitx5実装はまだ未コミット。候補UI、複数context、キー範囲拡大、汎用reset、
focus境界の完全な順序保証、再接続・監視、実ホームへの接続は未完成。
終了処理・入力中クラッシュの調査は引き続き保留する。

## 実機試験用fresh store起動と通常設定の退避・復元手順（2026-10-05）

利用者がホストにFcitx5 5.1.19とQt/GTK frontendを導入し、KDE Wayland上の
daemon稼働を診断で確認した。`fcitx5-remote -l` は存在しないオプションだったため、
今後の手順では `-q`／`-m` を使用する。Qt built-in Wayland IMが選ばれる環境であり、
診断の環境変数警告だけを理由に全体設定を変更しない。

今回 `tools/gui/prepare.sh`、`worker.sh`／`worker.py`、`fcitx.sh` と
`docs/gui-trial.md` を追加。通常daemonを利用者が停止してからprivateな試験directoryへ
通常Fcitx設定を退避コピーし、元設定には書き込まない。一時profileとaddonを別配置する。
復旧は試験daemon／workerの停止と通常daemonの再起動。厳密な設定復元が必要な場合は
現在設定も別途退避し、試験前の有無とsymlinkを確認してからコピーする手順を記載した。
backupを自動で上書き復元しない。KWin・autostart・全体環境は変更しない。

workerはtrusted Docker controllerからsingle-use containerで起動する。network無効、
read-only rootfs、製品mount読取専用、UID=1000、fresh tmpfs、private socketと既存の
peer UID検査を維持。workerへ試験directory全体を渡さず `ipc/` だけを渡すため、
backupされた通常設定にはアクセスできない。最大30分、Ctrl+C／SIGTERMで今回の
固有container名だけを停止し、storeを破棄する。自動再起動・replayはしない。

Docker内で通常設定のある／ないfixtureを使い、private backupと元設定不変を確認。
GUIなしの配布版Fcitxで一時profile・addon検索pathを検証し、実LEへのheadless接続で
漢字確定・Esc・Enter一度だけの転送・12秒待機後入力・通常終了を確認。
使用済みdirectoryでのworker再起動も拒否する。GUI試験はnative Wayland window上の
Qt Fcitx plugin／DBus経路から始め、XWaylandとKWin protocol経路は別試験と明記した。

ホストの実設定変更、daemon停止、GUI試験はエージェント側では実施していない。
終了処理・入力中クラッシュの原因調査は引き続き保留。変更は未コミット。
追加で接続前のSIGTERM停止と時間上限停止もDocker内でPASS。
証跡は `docs/evidence/gui-trial-2026-10-05/`。既存証跡は上書きしていない。

## 実GUI初回試験の切り分け（2026-10-05）

利用者の初回試験では試験Fcitxのログに `Could not locate library libdbus.so`,
`libwayland.so`, `libxcb.so`, `libclassicui.so` 等が出ていた。原因は
`FCITX_ADDON_DIRS` がデフォルトのシステムlibrary pathを置き換え、試験addon directory
だけを検索していたこと。atokx3自体はロードされたが、通常frontend/UI addonが欠落するため
trayがUSのまま・preeditが出ない結果と整合する。worker containerも後の確認で停止済み。

`tools/gui/fcitx.sh` を修正し、`/usr/lib/*/fcitx5` のシステムaddon directoriesを
試験addonの後ろに含める。Docker headless検証でatokx3とclassicuiがloadでき、
`libdbus.so`を探索できること、profile/backup検査・実LE worker input lifecycleがPASS。
隔離containerにはsession busがないためdbus接続自体はこの試験の合格条件にしていない。
Kubuntu実機での再試験は未実施。ユーザーに現在の試験Fcitxをそのforeground端末で停止し、
古いsingle-use trialを使わず新しいdirectoryで再実行するよう依頼。

ユーザー提供の今回のtrial (`/tmp/opencode/atok-gui-rJesZ8jZ`) のlogを直接確認。
再試験ではシステムaddon群（wayland, xcb, dbus, dbusfrontend, classicui等）と
atokx3が正常にロード済み。したがって前項のaddon search path問題は修正済み。
しかし `12:58:58` に `engine.cpp:33 ATOK isolated prototype disabled: frontend reset is not implemented`
が記録され、その後worker socket/containerもなく、KEYはFcitxへ届かない状態だった。
profileのtrial copyは `DefaultIM=atokx3`。backup側profileはDefault/keyboard-usで、通常設定は別。
Fcitx logのWayland診断値はnative protocol `0`、QT_IM_MODULE空だが、これはFcitx daemon自身の
環境値であり、対象Qt processのIM module選択を証明しない。実アプリ名・起動環境は未採取。

入力途中に別Konsoleへfocusを移してfcitx5-remoteを実行すると、frontend resetが起きて
試作を無効化した可能性が高い（タイミングは一致するが確定ではない）。手順の誤りを修正し、
アプリ起動前に `fcitx5-remote -s atokx3` と `-o` を済ませ、composition中はfocusを
動かさない順に `docs/gui-trial.md` を更新した。次回はfresh trialが必要。

利用者依頼により `tools/gui/start-trial.sh` を追加。fresh profile/backup作成、worker起動、
試験Fcitx起動、atokx3 load確認、D-Bus readiness、IM選択／有効化を1コマンドで行い、
アプリ起動前の待機状態へ入る。既存Fcitx daemonがあれば拒否し、Ctrl+Cで試験processだけを
停止する。app起動自体はユーザーが別terminalで行う。`worker.sh`もexecでDocker controllerへ
置き換わりsignalを渡しやすくした。Docker内のfixture/lifecycle検証は継続PASS。

## Kubuntu実GUIでの初回変換成功（2026-10-05）

利用者より「変換できました」と報告。実機のGUI入力を初めて確認したとのこと。
現時点でアプリ名、Wayland/XWayland経路、入力シーケンス、確定結果、ログは未採取のため、
この報告だけから対応範囲をQt/GTKや全frontendへ一般化しない。試験ログはtrial directoryに
保持されるが、ユーザー設定backupや製品データは共有・収録しない。

追加報告: KDE Wayland上のKateで `kanji` → Space → Space → Enterにより「漢字」を確認。
Kate終了後にFcitxも終了したとのこと。実機変換成功は記録するが、終了理由・終了code・
crashの有無は未調査。現試験runnerはworker終了時に一時Fcitxも停止する設計で、最後の
context破棄後はSTATE heartbeatが止まりworkerがwire timeoutする可能性がある。観測だけから
製品／Fcitxのcrashとは判断しない。終了処理・crash調査は明示的な再開指示まで保留。

## UI接続・製品ツール対応の静的調査（2026-10-05）

利用者依頼で、実装を変更せず対応表を `docs/ui-mapping-investigation.md` に作成した。
HEADは `4a1f523a1839b1991260088715f8625e67675244`。既存の未コミット変更を保持した。
Fcitx5 5.1.19のCandidateList／PageableCandidateList／CandidateWord、InputPanel、
status／Action、設定APIをMCP取得した上流ヘッダで確認し、現adapter・IPCと照合した。
基本候補表示・クリック・ページ操作は既存wireから橋渡しする案が成立するが、
現在pageだけを取得するためLE駆動のpage実装と古いUI操作の拒否が必要。

外部製品clientのELF／依存／importをnetwork無効のread-only Docker内で静的確認。
PropertyAuxとDicUTAuxは32bit GTK2/X11＋libiiimp／libiiimcfに依存し、AUX Get/Setを
作るimportと、設定保存／辞書操作のAUX応答処理の名前を持つ。GUI自体を再利用できる余地と、
IIIMF通信互換を用意する必要は分けて考える。単なる起動で現workerへ接続できるという証拠はない。
BasicAuxにも製品側lookup UIがあり、「候補描画はすべてIIIMF担当」という仮説は修正が必要。
製品GUI・toolの実行、ホスト設定変更、実ユーザーデータ接続、終了／crash調査は行っていない。

## 設定GUIのQt6再実装と依存解消の工数調査（2026-10-05）

利用者依頼により `docs/qt6-settings-feasibility.md` を作成。静的調査のみ。
LE側Propertyは11組のGRP/GRQ、Commonは20組、DicUTは44組のhandlerを確認。
製品Property詳細helpは51 HTML（dindex名32件）で、6系統のシート・style／キー／roman editor等を含む。
既存逆アセンブルのGetProperty／SaveProperty／FinishSavePropertyを照合し、
設定取得・保存とは別にengineへの反映、key／roman更新、property変更通知が存在すると確認した。
応答のfield仕様、enum、実際の保存・反映成功は動的検証していない。

Qt6＋typed IPC＋32bit LE adapterで旧GTK2／IIIMF client通信を不要にする案は有望。
ただしLEを使う限りIIIMF ABIは残り、外部参照IMLの除去とABIそのものの除去は別課題。
現workerの1接続制限により設定GUIには仲介／protocol拡張が必要。
概算は基本設定MVP27〜54人日、主要設定60〜110人日、広い設定互換90〜180人日（累計）。
辞書GUIは追加60〜130人日。仕様未確定のため確約ではなく、最初の1項目実証5〜10人日で
再見積りする案を記載した。製品実行・コード変更・実データ接続・保留課題調査は行っていない。

## Fcitx候補一覧・クリック・ページ操作の実装（2026-10-05）

利用者承認により `src/fcitx5/engine.cpp/.h` にLE駆動のCandidateList／PageableCandidateListを追加。
表示はSNAPSHOTのvisibleに従い、クリックはLOOKUP action=1と通算ordinal、次／前pageは
action=6/7を送る。既存worker／IPCは変更せず、確定はLEのCOMMITだけを使用する。
ページ端のUI操作は無効化し、任意pageジャンプ・PageUp/PageDown割当・注釈は未対応。
処理待ち・古い表示世代・別context・破棄済みengine/contextのcallbackを拒否する。

Dockerの通常／ASan/UBSan suiteを実行し、一覧・部分末尾page・cursor／label、
クリック時の要求／確定順序、hide後cache非表示、preedit保持、連打・古いUIの拒否を確認。
初回の追加試験はEventLoopを複数回execしてStale file handleで失敗したため、
試験を単一event loop内の段階実行へ修正。製品終了／crash調査ではない。
fresh store実LE＋headless Fcitxで次→前→次pageを操作し、2page目の候補クリック相当から
「完二」を一度だけcommit、候補一覧hideを確認。基本変換／Esc／Enter／12秒idle回帰もPASS。
候補ウィンドウの実描画とマウスクリックは未確認。利用者向け手順を `docs/gui-trial.md` に追加。
ホストの設定・daemon操作、実データ接続、保留中の終了／crash調査は行っていない。

最終版で通常／sanitizer suiteとGUI準備・worker lifecycle回帰を再実行してPASS。
ログを新規 `docs/evidence/fcitx5-candidates-2026-10-05/` へ保存し、以前の保存証跡は上書きしない。

## 利用者による実GUI候補操作の確認（2026-10-05）

候補UI実装後、利用者から「候補ウィンドウ表示、スペースでのカーソル移動、
次のページへの遷移、クリックを確認できました」と報告を受けた。
上記4項目を実GUIでの利用者確認として記録する。今回の報告にはアプリ名・起動方法・
入力経路の再提示、クリック後の確定文字列、前ページ操作・Escの結果、ログは含まれない。

## 利用者再開指示によるGUI trial crash調査（2026-10-05）

### 確認した直接証拠

`coredumpctl`にホスト `/usr/bin/fcitx5`（Fcitx 5.1.19-1、build-id
`285dc18e13bbc65eaf8c850da1be41fbe3aa98e3`）のSIGSEGVが2件あった。
17:27:15 JST / PID 10550 / boot `dbe20bce…`、21:01:22 JST / PID 11580 /
boot `af44d431…`。両方のGDB backtrace先頭は同じ:

```text
fcitx::InputContext::frontendName() const
fcitx5/libxim.so
fcitx::Instance::postEvent(fcitx::Event&) const
fcitx::UserInterfaceManager::flush()
Fcitx event loop
```

2件目のfault PCは`frontendName()+14`の`mov 0x10(%rax),%rcx`。
不正なInputContext/vtable等を参照した形に見えるが、どこで生じたかはcoreだけで特定できない。
2つのcoreはいずれも別single-use GUI trialの`/tmp/opencode/atok-gui-…/addon/atokx3.so`
がmappingされていた。active stackにatok addon自体のframeはない。

### Docker workerとの関係

21:01:22 JSTのcoreと同じ秒に、名前`atok-gui-4871b1677adf47b2a4e93a4ede1a22e2`の
worker container taskも終了。17:27の別trialでも同じstackのcoreと同秒にworker taskが終了した。
`start-trial.sh`はFcitx／workerのどちらかが終わると残る側を停止し、`worker.py`はその際に
名前付きDocker containerをstopする。このため「FcitxとATOK起動scriptが同時終了」は、
Docker内ATOKのcrashを意味せず、FcitxのSIGSEGVを検知してwrapperがworkerを停止した結果と
整合する。少なくともFcitx本体がSIGSEGVした事実は確定。

ただしtrial directory（`/tmp`）はその後のrebootで消え、containerは`--rm`で削除済み。
そのためworkerの最終exit code／末尾logを回収できず、同時終了の因果順序を独立には確定できない。
kernel logにOOM killやworker segfaultを示す記録は見つからなかった。

### 結論と未確定点

- クラッシュしたprocessは隔離container内のATOK workerではなく、ホストのFcitx5 daemon。
- 失敗箇所はFcitx5のUI flush→XIM frontend→InputContext frontendNameで、同一署名を2回確認。
- addonは両coreでmappingされていたが、直接のfault frameではない。addonがFcitx状態を壊したか、
  Fcitx/XIM固有のlifetime bugか、別の要因かは断定できない。IIIMF／ATOKの責任とは断定しない。
- 既存trial logsはrebootで消失し、debug symbolsもなく、再現時の最後の操作・app/toolkit経路も未採取。
- 従ってcrash発生箇所とwrapperによる連鎖終了までは解明、根本原因と修正は未決着。

調査参照: `docs/evidence/fcitx5-crash-2026-10-05/README.md`。
従来のKate Wayland試験と同一条件とは断定せず、全frontend対応や長時間安定性に一般化しない。

追加報告で、候補クリック後に文書へ確定するところまで確認済みとの回答を得た。
候補表示・Spaceでのカーソル移動・次ページ遷移・クリック確定の実GUI確認が成立した。
確定文字列、重複の有無、前ページ操作、Esc、入力経路の詳細は引き続き未採取。

## 機能別拡充1: Backspace（2026-10-05）

公開SunIM.hのIM_VK_BACK_SPACE=8と既存診断経路を確認し、FcitxのBackSpaceを
IIIMF (8, 0xff08, 0)へ変換。通常／ASan/UBSan suiteとfresh store実LE試験をPASS。
実LEで`a`のpreeditをBackspaceで削除し、文書へのFORWARDやCOMMITが増えないことを確認。
GUI手順に追加。実機Backspaceは未確認。既存のreset／単一context制限は維持。

## 機能別拡充2: 矢印・ページキー・modifier（2026-10-05）

SunIM.hでキー／modifier定義を確認し、Left/Right/Down、PageUp/Down、Home/End、Delete、
F6〜F10、Shift=1/Ctrl=2/Meta=4/Alt=8への明示変換を追加。Caps/NumLockはsymbolに反映済みとし、
wire modifierには含めない。Super/Hyper/AltGr等の未確認bitはpass-through。
modifierとuppercase symbol、Ctrl+CのLE FORWARDによる元キー返却を模擬suiteで確認。
候補表示中のUp/DownとPageUp/Downは既存LOOKUP action=5/4/7/6へ対応する。
raw Down送信だけでは今回の候補cursorが動かなかったため、候補UI操作として明示的に橋渡しした。
通常／ASan/UBSan suiteとfresh store実LEのUp/Down往復・PageDown/UpをPASS。
全modifier・追加キーの実LE機能を網羅した結果ではない。実機操作は未確認。

## 機能別拡充3: 文節強調・移動・伸縮（2026-10-05）

preeditの公開IMText feedbackからdecorationをUTF16単位ごとにowned copyし、
差分置換で前後の属性も保持する。IPCをv2へ更新し、Fcitxでreverse→HighLight、
underline→Underlineへ変換。surrogate途中の属性境界は拒否。RGB／annotationは未対応。
文節伸縮自体は既存のキー送信とLEの差分応答を使う。UI側で文節を分割・確定しない。
実LEで`watashihanihongowonyuuryokushimasu`の複数文節と強調を確認。
Shift+Rightで注目を「わたしは」から「日本語を」へ移動、Shift+Leftで戻し、
Rightで「わたしはに」へ区切りを伸ばし、Leftで戻し、Space再変換とLE確定を確認した。
製品helpの標準style表も照合し、Shift左右の移動を伸縮と混同しないよう試験を修正した。
通常／ASan/UBSan suite、32bit adapter／wire、CLI回帰、fresh store実LEをPASS。
実GUIの文節操作は未確認。インラインは引き続き空。workerとaddonは同時再ビルドが必要。

## 機能別拡充4: 候補コメント（2026-10-05）

現BasicAux 19文字列形式の9+iを候補iのコメントとしてowned copyし、候補本文と同時に
transactionalに置換する。IPC v3で同数のコメントを送信し、Fcitx CandidateWord::commentに
設定する。空コメントは非表示、注釈はcommitへ含めない。末尾情報／辞典popupは対象外。
合計payloadが1MiBのwire上限を超える場合、送信bufferへ書き込む前にfail-closedする。
模擬suiteで非BMP文字を含むコメント表示、本文のみのLE確定、adapterで借用値のcopyと
不正コメントによるpage更新の拒否を検証。実LEのfresh store「kanji」は空コメントのため、
非空コメントを実LEから取得／実GUIで表示したという確認ではない。
最終版で通常／ASan/UBSan suite、adapter／wire／CLI回帰、実LEを再検証する。

### 利用者による実GUI確認（追記）

利用者から、同音語の意味・用例表示を含む候補コメント機能が実GUIで一通り動作したとの確認。
これは上記headless試験とは別の実GUI確認である。アプリ名、Wayland/XWayland/toolkit経路、
操作詳細は未採取のため、全経路・全アプリでの互換を意味しない。

### 利用者提案「対象」での同音語用例実証

`taishou`のpageコメントは空だったが、製品helpの
`at04_useful/pr_jmed_homonym_on.html`／`pr_jmed_homonym_auto.html`にEnd表示の説明があり、
標準styleのEndをfresh storeで送信するとBasicAux `0x88100003`の別通知を得た。
今回の形式は11整数／9文字列（3組の単語・意味・用例）、続いて`0x88100001`のshow。
pageコメントの9+iと同音語用例の別通知は別物であることを確認した。
adapterで同音語組をowned copy、意味と用例を改行で結合し、show中だけ完全一致する
候補本文の注釈へ対応付ける。hide／focus離脱で非表示、新pageでcacheを破棄する。
pageコメントより優先し、該当しない候補はpageコメントへ戻す。現在1〜9組の形式に限定。
実LE headlessで「対象」「対照」「対称」の非空意味・用例、Shift+Endで非表示、
Endで再表示、クリックで「対象」本文だけのCOMMITを確認。実GUI成功とは扱わない。
模擬／ASan/UBSan、32bit adapter／wire、CLI回帰も最終版でPASS。
証跡は `docs/evidence/fcitx5-keyboard-comments-2026-10-05/`。

## Inline preedit最小opt-in実験（2026-10-05）

既定動作（panel preedit、client preedit空）を維持し、試験Fcitx processに限って
`ATOK_FCITX_INLINE_PREEDIT=1`で表示先をclient preeditへ切り替える選択肢を追加した。
preedit文字列・caret・現在のreverse／underline feedbackを同じ`fcitx::Text`として渡し、
panel preeditは空にする。候補一覧は引き続きFcitx input panelに設定する。
`tools/gui/fcitx.sh`は未指定を0とし、指定値を0/1に検証して起動ログへ記録する。
ホスト設定は変更しない。

headless Fcitx模擬contextでpanel／inline両モードの表示先排他、UTF8 cursor、feedback、
LE commit／forward順序を確認。deactivate時にclient preeditが消え、合成commitが増えないことも確認。
`sh -n`、Docker通常suite・ASan/UBSan suite（`tools/docker/check-fcitx5.sh`）PASS。
実GUI／native Wayland／XWayland／Qt／GTKの動作は未確認。headless InputContextはtoolkit frontendの
commit-on-unfocus動作を再現しないため、この試験結果はfocus離脱安全性を保証しない。

利用者による次の手動確認は `docs/gui-trial.md` のInline opt-in trial手順を使用する。
入力中に別windowへfocusを移す試験はまだ行わない。reset意味付け、取消し／focus lifecycleは未解決。

### 利用者のQt6 Kate実GUI確認とfocus離脱時のtrial終了（追記）

利用者から、Qt6 Kateでinline preeditが正しく表示されたとの確認を得た。アプリは確認できたが、
Wayland/XWayland等のfrontend経路は個別に記録されていない。

focusを外した時刻のtrial証跡 `/tmp/opencode/atok-gui-9WckxKph/` を確認:

- `fcitx.log` 22:25:35.356に `frontend reset is not implemented; no synthetic cancel or commit`。
- 続いてworker containerのtaskが同秒に終了。`controller.log` は `Worker exited: 0` と記録。
- Fcitxの同じlogにSignal No.15（SIGTERM）のstackと、続くaddon／frontendの通常unloadがある。
- この時刻以降のFcitx SIGSEGV coreは`coredumpctl`にない。

`start-trial.sh`はworker process終了後に終了し、cleanupで残ったFcitxへSIGTERMを送る。
したがって今回の「focusを外すとFcitxが落ちる」はFcitxのcrashではなく、frontend resetを
未対応としてconnection abort→worker正常終了→supervisorがFcitxを停止、という保守的な試験設計の
連鎖動作と整合する。どのfrontend event順でresetが要求されたか、resetを安全に扱う実装方法は未解決。
coreがないこととSIGTERMの明示ログから、前回のSIGSEGV事例とは別の現象と判断する。

## Inline lifecycle対応表と隔離実験（2026-10-05）

利用者指示でFcitx 5.1.19とQt frontend 5.1.13（導入package版を照合）の上流タグを調査。
対応表・根拠・Kate操作手順を `docs/inline-lifecycle-investigation.md` に記載した。
Fcitx coreとQt側の自動commitの両方がDontCommitを除外することを確認した。
Qt commit/resetは同じDBus resetを送るため、reset理由をaddonへ通知されたeventだけから
取消し／focus整理へ対応付けることはできない。reset停止処理は維持した。

Docker通常／ASan/UBSan headlessでplain client preeditのcore自動commit、DontCommitでの抑止、
ClientUnfocusCommitによるclient委譲、reset→focusOutとfocusOut→resetのイベント差を実証。
既存inline/panel模擬回帰、fresh store実LE CLI回帰（Esc／focus往復／ResetSC no-op等）もPASS。
これらは実Qt GUIの動作や安全なreset代替実装の完成を意味しない。
`ATOK_FCITX_TRACE_LIFECYCLE=1`でcallbackのfrontend・event・focus・busy等を記録する
限定ログを追加（入力本文は記録しない）。実GUI操作は利用者待ち。
証跡は `docs/evidence/inline-lifecycle-2026-10-05/`。既存証跡は上書きしない。

### 利用者のKate focus操作とtrace確認

利用者は入力中／候補表示中ともfocus移動で未確定表示が消え、trial daemonとFcitxが終了すると報告。
確定後のfocus移動でも終了し、確定済み文字は残った。
22:39〜22:41の4つのfresh trial（yk7amsFW、TIcRjYbW、pnWZHT9B、y3FRI1nd）の
fcitx.log/controller.logを読み取り確認した。操作番号と各trialの対応は未採取。
全てfrontend=dbus、ClientUnfocusCommit=1、busy=0で、focus=1のresetが
deactivate/FocusOutより先に到達。最初のresetでfail-closedし、続くresetはactive=0、
その後deactivateはfocus=0。最初のpreeditBytesは6、0、9、0だった。
全trialでworker exit=0、Fcitx Signal No.15で、未対応resetによる連鎖停止を確認。
表示が空でもresetが来て停止するため、空preedit時のresetも常用化前の修正対象。
未確定表示消去は確認できたが、停止によりLE状態も失われるので安全な取消し／復帰の実証ではない。

## Reset段階1: idle時の空LE状態確認（2026-10-05）

作業順の承認を受け、active・CREATE完了・要求待ち無しのresetに限りSTATEを送って検査する処理を追加。
同sessionのSNAPSHOTでpreedit空かつ候補visible=falseを確認し、成功DONEまで受けて接続を維持する。
snapshot無し、非空preedit、表示中候補、想定外出力は停止。reset確認中の重複resetは同じSTATE確認へ集約。
KEY等は既存transaction queueでSTATEの後に直列化する。待機中reset、inactive resetは停止を維持。
この変更はLEへreset／Escを送らず、取消し成功を合成しない。

Docker通常／ASan/UBSanで空状態確認後の再入力、非空状態拒否、snapshot無し拒否、重複reset集約をPASS。
初回試験はtest context destructorがloop終了後にDESTROYをenqueueしてStale file handleを発生させた。
試験の破棄順をengine先行に修正。次のsanitizer試験は拒否snapshotで切断した際にmockのDONE送信と競合したため、
mock replyを1回の送信にまとめた。最終版で両suiteをPASS。製品のクラッシュ修正とは扱わない。
未確定reset／内部Escの検証、処理待ちresetの対応は後続段階。GUI確認は利用者待ち。

### 空resetの利用者GUI確認

利用者から、確定後focusを外しても停止せず、同じ入力欄へ戻って再入力・確定できたと報告。
未確定resetの取消し対応が完成したという確認ではない。

## Reset段階2の前提実験: 内部Esc（2026-10-05）

`tests/ipc/check_internal_escape.py`を追加しmake check-ipcへ組み込んだ。
既存worker隔離runnerで各ケースfresh store、network無効、製品mount read-onlyを維持。
空／未完ローマ字／かな読み／一回変換／候補表示／複数文節の6ケースを検査した。
未確定ありの5ケースではEsc (27,0xff1b,0)でCOMMITもFORWARDも無し、STATEでpreedit空・候補非表示。
空状態ではEscがFORWARDされ、取消し後2回目のEscも全ケースでFORWARDされた。
全ケースでその後hashiを入力・変換し、LE preeditに一致する「橋」を一度だけ確定した。

最初のrunnerはMakefileのrecipe字下げ誤りで開始前に失敗。tabに修正後Docker CLI全回帰PASS。
空／反復EscのFORWARD期待値を回帰assertとして固定した。
結論は試験style・このLE版に限る。学習／モード／全設定の副作用が無いことは保証しない。
内部Escをアプリへ転送せず、重複resetで二度送らず、LE結果を確認してから取消し完了とする必要がある。
addonの未確定reset停止は今回変更していない。次は内部操作識別と確認後再入力の模擬試験を伴う実装。

## Reset段階2: 内部取消し実装と隔離確認（2026-10-05）

利用者指示で実装から隔離確認まで実施。idle時STATEで未確定がある場合だけ内部Escを1回送信。
成功条件は取消しSNAPSHOTでpreedit空・候補非表示＋成功DONE。内部COMMIT/FORWARDはアプリへ流さず停止。
重複resetは集約し、focus離脱のFOCUS=0を内部取消し完了後へ延期する。
先行要求ありreset、完了前の新キー／activateは停止を維持し、自動replayしない。

通常／ASan/UBSan模擬で取消し成功、内部FORWARD/COMMIT拒否、非空／snapshot欠落拒否をPASS。
`--real-reset`試験とDocker runner `--reset`を追加し、fresh store実LE＋headless Fcitxで
読み・変換・候補・複数文節の4ケースから重複reset→focus離脱→取消し→focus復帰→再入力・確定をPASS。
既存CLI全回帰、実LE候補・文節・用例headless回帰もPASS。GUI操作／ホスト設定変更はしていない。
証跡 `docs/evidence/reset-cancel-2026-10-05/`。次は利用者のKateケース1/2再確認。

### 利用者による未確定resetの実GUI確認

利用者から、focusを外すと未確定文字が消去され、復帰後に再入力→確定できることを確認したとの報告。
直前のKate手動確認の続報として記録する。個々の入力中／候補表示中ケースの内訳、操作時刻、
frontend経路、ログの再提示はないため、全ケース／全frontendや即時復帰の安全性には一般化しない。
処理待ちreset・取消し完了前の入力／activateの制限は引き続き残る。

## Reset段階3: 処理待ち・即時復帰の制限解除（2026-10-05）

利用者の再開指示を受けて実装・隔離確認を実施。HEAD開始時は938d91d、作業ツリーはクリーン。
先行要求はDONEまで読み切り、client-local世代で旧COMMIT/FORWARD/SNAPSHOTとlocal key配信を遮断。
内部tag付きFOCUS=1→STATE→必要ならEscで取消しを確認し、同contextへの即時activateを受け付ける。
確認中の新キーは最大256件保持、取消し完了後にfocus同期して直列送信。reset／focus離脱／destroyで
旧待機入力を破棄する。内部COMMIT/FORWARD、非focus snapshot、不正結果、通信異常は停止・再送なし。
wire変更、ホスト設定変更、実ユーザーデータ接続、製品資産の追加はしていない。

模擬9競合ケース（CREATE/KEY、旧COMMIT/FORWARD、重複reset、確認中新キー、focus再離脱、
先行FOCUS=0、release／未対応キー、LOOKUP、heartbeat STATE）を通常／ASan/UBSanでPASS。
確認中destroy、queue上限、既存取消し異常試験と追加の非focus拒否もPASS。
fresh store実LE headless6ケースで即時focus復帰→確認中再入力→旧読みが混ざらずLE確定をPASS。
処理待ちKEY群と旧Enter COMMIT待ちも含む。CLI全回帰、従来実LE候補・文節・用例回帰もPASS。

初回headlessは従来engineTestがreset abortによるsocket切断に依存していたため、mock.waitが待ち続け、
timeout後のtest context破棄でStale file handleとなった。testのengine先行破棄とsocket close後のmock.waitへ
修正後PASS。既存Fcitx SIGSEGVの原因特定／修正とは扱わない。初回失敗ログも保存。

意味上の注意: reset前の遅延確定は破棄する。LE側で既に起きたKEY処理や学習を巻き戻すものではない。
単一contextとinline opt-inは維持し、即時復帰のKate実GUI確認は利用者待ち。
最新手順 `docs/inline-lifecycle-investigation.md`、証跡 `docs/evidence/reset-race-2026-10-05/`。

### 段階3の利用者GUI確認

最新手順の案内後、利用者から「Qt6 Kateでいけました」と成功報告を受けた。
処理待ちreset・即時focus復帰・取消し中の新入力への対応の実GUI確認として記録。
個別case内訳、操作時刻、frontendログは未採取で、全frontendや全競合条件へ一般化しない。
利用者の指示により、実装・隔離試験証跡・この成功報告をコミットする。
## PropertyAux単体起動・設定UIソースの区別（2026-10-05）

利用者の依頼でmain `c1d4281`から `investigate/propertyaux-startup` を作成。
実装は変更せず、設定GUIの単体起動をnetwork無効・read-only製品mount・非root・
fresh tmpfs・コンテナ内Xvfbで調査した。実ホーム、実辞書、ホストGUI／Fcitxには未接続。

Debian 13のi386 GTK2/Pangoと旧libpangox互換library、同梱IIIMF client/protocol libraryを
コンテナ内だけで揃えると、PropertyAuxの依存解決は成功。無引数実行でも
「ATOK プロパティ」Xウィンドウを生成し、約7秒待機した。ただし200×200で
`IsUnMapped`、IIIMF Unix socket不在・TCP9010拒否。製品configと試験passwdを追加しても
同じ結果。**プロセス起動は確認、設定画面の表示・操作・Get/Save/Finishは未確認**。

前の会話の「IIIMFに設定画面の枠がある」という説明を訂正。同梱のiiim-propertiesは
IM/status/言語切替等の共通設定、property_window.cは別エンジンの画面、sampleja4は
AUX登録と外部起動のサンプルであり、ATOK設定を自動描画する共通schemaの証拠ではない。
製品PropertyAuxのUIソースは手元のtreeでは未発見。ソースにある共通AUX通信・起動機構を
参考に、旧GUIの接続／登録／Launchを観測する方針が、再実装前の次の調査になる。

依存取得はDocker buildに限定。ホストpackage／設定、製品資産は変更なし。
バイナリ書換え・逆アセンブル、終了／入力中crashの追加調査は行っていない。
無効試験と訂正を含む詳細は `docs/evidence/propertyaux-startup-2026-10-05/README.md`。

## 旧iiimdの隔離起動・Property AUX接続（2026-10-05）

利用者の続行指示で同じ調査branchを継続。コンテナ内にserverのi386依存を追加し、
up2 iiimd/utils、本体LE、既存up2 core/de runtime overlayを使って `-user -nodaemon -d`
で起動した。network無効、read-only製品mount、UID1000、fresh HOME/store、Xvfbのみ。
既存製品ACL/authは未変更。ホストFcitx／GUI、実ホーム／辞書には接続していない。

**iiimd起動、ATOK LEロード、per-user Unix socketのlisten/accept、PropertyAuxの
接続承認とdesktop/session作成を確認。** GenericAuxからPropertyAux slot4の開始と
GETVALUES/REPLY（交渉command 0xff200000）まで通信したが、Property windowは
200×200・IsUnMappedのまま。設定取得・保存成功ではなく、接続だけで表示されない結果。

atokx3auxdを追加すると6種AUXの `--version` 検査と、BasicAuxをdomain名argv[0]で
自動起動した。追加後10秒でもProperty/Basicの名前付きwindowは非表示。
別freshコンテナでPropertyAuxのargv[0]をdomain名に変えても同じ結果。
次は通常IIIMF入力clientからのプロパティ起動操作とLaunch通知の観測を優先する。

各最終試験で36filesの新規storeが生成されたがコンテナ終了時に破棄。Save/Finish、
GUI操作、入力注入、バイナリ書換え・逆アセンブル、終了／入力中crash調査は行っていない。
詳細・限定した証跡は `docs/evidence/propertyaux-server-2026-10-05/`。

## 旧X11 client・ATOKパレットから設定画面表示成功（2026-10-05）

利用者の指摘を受け、カーネル差を主な障害と仮定せず、同じ現代ホストの隔離コンテナへ
同梱32bit iiim-xbe/xiiimpを追加。Xvfbと64bit xtermをXIM経路で接続した。
製品aux.soがauxdを `-s7` 付きで起動し、BasicAuxのパレット描画まで進んだ。

**Ctrl+F12、および別fresh試験のATOKパレットmenu→プロパティ（環境設定）から、
製品PropertyAuxを通常起動して設定画面の描画に成功。** 「ATOK プロパティ」は
720×583・IsViewable。6タブ、設定tree／controls、OK・キャンセル等を描画画像で確認。
VMや古いUbuntuを用意せず、旧ユーザー空間とX11環境で観測対象を動かせた。
前段の「単体起動では非表示」はその条件での結果として維持し、今回の成功と区別する。

2回目はhoverでmenu buttonと確認しmenu表示まで。3回目は実際に見えたproperty項目を
mnemonic rで選択して成功。表示確認後にwindowを移動して撮影、強制mapはしていない。
保存／設定変更は行っておらず、設定key/value・Save/Finishの仕様はまだ未確定。
初回の短い文字入力は不鮮明なpreedit等のため正しい変換成功とせず、設定起動と分離。

network無効、read-only製品mount、非root、fresh store。ホストFcitx／Wayland／実ユーザー
データには未接続。実装変更・逆アセンブル・終了／入力中crashの調査なし。
次は旧GUIの初回取得通信を公開IIIMPソースと比較して仕様化できる。
詳細は `docs/evidence/propertyaux-x11-2026-10-05/`。raw traceとGUI画像は外部一時領域のみ。

## fresh storeで入力方法radioをコンテナ再起動越しに確認（2026-10-06）

network無効、read-only製品mount、UID1000、Xvfbの隔離Dockerを4回起動。
他の実験storeを使わない専用の `investigation/connector-stores/
property-method-restart-20261006/` を作り、LEのuser storeだけを同じ場所へbind mountした。
各containerのiiimd、xbe、X11 clientとPropertyAuxは毎回終了・再作成し、同一storeを
引き継いだ。

1. store初回作成後、PropertyAuxの初期選択「ローマ字入力」を確認。
2. 「カナ入力」を選択しOK。PropertyAuxが閉じた後、コンテナを終了。
3. 同じstoreで新しいコンテナを起動しPropertyAuxを開くと、初期選択が
   **「カナ入力」**。radio設定がコンテナ終了を越えて保存された。
4. 同じstore上で「ローマ字入力」を選びOK。さらに別コンテナから開き直し、
   初期選択が**「ローマ字入力」**であることを確認。検証storeを元の表示値へ復元した。

よって「設定変更→保存→プロセス／コンテナ再起動→再取得→元値への復元」は画面上で実証。
まだradio項目のPropertyAux内部key／enum値をpayload上で特定しておらず、IIIMF keyCode／
keyCharを使ったカナ入力の文字挙動も未実証。raw traceにはAUX設定payloadがありうるため
一時領域 `/tmp/opencode/propertyaux-investigation/` に限り、repoへはコピーしていない。
専用storeはrepo外に残し、実ホーム・実ユーザーデータには接続していない。

## 画面・設定schemaの一括復元へ方針変更（2026-10-06）

利用者の指示で、項目ごとのGUI操作やAPI probe実装より、定義tableの探索を優先。
同梱IIIMFソースには対応UIソースが見つからず、製品treeにも外部UI resourceは未発見。
PropertyAuxのELF dynamic symbolをread-onlyで確認し、54個の `*_MainGtkTable` と
11個の末尾 `ProfItem` の表を確認（suffix違い `g_DrmSearchProfItem2` も別に存在）。
既存逆アセンブルから、描画table／設定table／画面Get・Set bindingを結合する解析起点を
特定した。実ソースの発見、schema全体の抽出、公開APIによる設定値のテキスト取得はまだ。
追加解析の対象・優先順位・欲しいCSV/JSON仕様を
`docs/propertyaux-schema-analysis-request-2026-10-06.md` に整理した。
製品原本・既存証跡は変更せず、製品実行や広範な追加逆アセンブルは行っていない。

## schema解析結果を受けたQt6実装計画（2026-10-06）

後続 `docs/propertyaux-schema-analysis-2026-10-06.md` により、12設定table・238行
（終端行含む）、54描画table・2009行、基本ページbindingの静的復元が報告された。
前節の「schema全体の抽出はまだ」はその時点の記録。特殊codec・他ページbinding・
default対・新clientでの動的往復には未確定が残る。

利用者との方針修正により、項目別API／手書き画面でなく、抽出schemaを正規化して
Qt6共通widgetからフォームを生成する計画を `docs/qt6-schema-settings-plan.md` に作成。
純正LE AUXの保存・Finishを再利用し、LE ABIは32bit worker内に残す。
汎用設定一覧を先行させ、全画面のcontrol結合や旧配置の完全復元を開始条件にしない。
APIでのテキスト往復実証→汎用worker protocol→Qt単独試験→addon仲介統合の工程を定義。
本追記は計画策定のみ。コード実装・追加実LE試験・Qt起動・ホスト変更は行っていない。

## schema正規化・Property CLI probe準備（2026-10-06、実装途中）

計画を `eb28e59` にコミット後、`tools/settings/` に正規化処理と既知ELF hash限定の
直接抽出器を追加。Docker内で54描画table・2009行を再生成した。
ProfItem CSV経由は207個のsection/key付き項目＋31個のexcluded行。
直接抽出では `g_DrmSearchProfItem2` も拾い12表241行。
解析側CSV抽出器の名前filterがこの3行を除外するため、報告の238行とは差がある。
全項目static-only・書込み不可。合成fixtureの単体試験5件はDocker内でPASS。
製品由来の生成JSONは `/tmp/opencode/propertyaux-investigation/` に限定。

既存LE probeにProperty登録とGet／Save／Finish／再Getの診断mode、専用fresh storeで
再起動・復元するcheckerを追加した。ただし本追記時点では32bit開発imageの依存取得中で、
probeのコンパイル・実LEテキスト往復は未検証。P1完了とは扱わない。
初回Docker buildは120秒timeoutで停止し、timeoutなしのbackground buildとして再開。
依存取得は開発imageのみで、製品実行試験はnetwork無効を維持する。
worker protocol／Qt画面はまだ追加していない。ホストpackage・設定・実データ変更なし。

## Property CLI／workerテキスト往復成功（2026-10-06）

32bit開発imageのビルド完了後、公開LE AUX Get／Save／Finish／GetをCLIから実行。
専用fresh store `property-d9cac75b3d5f` で初期「Ｒ漢」→変更「カナ漢」→別コンテナ
再起動「カナ漢」→復元「Ｒ漢」→さらに再起動「Ｒ漢」を全てテキストで確認した。
Get応答は7整数＋3文字列、Save／Finishは6整数・文字列なし、status[4]=1,[5]=0。
最初のcontroller実行はDocker socketのgroup指定不足で126、製品を実行していない。
既存controllerと同じsocket GIDのgroup-addを指定し成功。peer UID等は緩めていない。

workerに汎用READ(group)／APPLY(revision,changes)を追加。外部policyで許可した項目に
限定、現在s16 codec-2 enumのみ。項目ごとのAPIはない。変更なしのwire値は保存しない。
revision・再Get競合・型／index／enum・重複・余剰を検査し、保存開始後の失敗では
状態不明としてREAD必須。未確定入力中のApplyは拒否。raw AUX／Clear操作は未公開。

専用fresh store `settings-a05b2fb67a5e` の実32bit workerでも保存→再起動→復元→再起動が
PASS。不正index・範囲外値・stale revisionの負試験もPASS。
既存adapter／wire単体（32bit＋native sanitizer）と新settings合成backendのnative
ASan/UBSan、schema合成試験5件がPASS。実入力挙動・全context反映・原子性は別判定。
証跡の原本は `tools/probe/property-d9cac75b3d5f-*.log` と `build/ipc/settings-a05b2fb67a5e-*.log`。
Qt6試験用imageを準備中。Fcitx管理socket仲介は本追記時点では未実装。

## Qt6フォーム／addon管理socketの最小縦切り（2026-10-06）

P0〜P4の入力方法enumによる縦切りを実装・隔離検証した。
`tools/settings/qt_settings.py`（Qt6/PyQt6、製品library非依存）はschemaから共通comboを生成。
original／draft／保存結果を分離し、通信はQThreadで直列化。未知labelは保持し、
未検証／未取得項目は読取専用。aliasされたsection/keyは自動結合・policy書込みを拒否。
直接抽出の241行は209件＋excluded32件、重複wire keyは3組6行。codec内訳はschema仕様参照。
bool／整数／text／bit bindingや全table配置の再現は未実装、工程5以降へ残す。

addonにsame-UID private管理socketを追加。既存workerの唯一のAsyncClientへtypes8/9を
仲介し、入力要求と直列化。第二worker／第二worker接続なし。管理要求中のキーは消費拒否。
未確定入力中Applyはworkerで拒否し、この期待されるsettings errorではaddonを無効化しない。
切断時は保存要求を再送せず、明示Readでのみ管理peerを再接続する。

Qt offscreen合成試験がPASS。専用fresh store `qt-settings-de9870dc1ec0` で単独workerへの
Qtフォーム編集→Apply→復元→別worker再起動Get一致を確認した。
headless addon仲介でREAD→未確定入力中Apply拒否→取消し→変更Apply→復元Apply→focus往復→
「漢字」変換・同じcontextへのLE commitがPASS。
さらにQt→管理socket→addon→単一workerの実経路でも変更・復元後に同workerで「漢字」を確定。
fresh store `qt-settings-1fb47a986456` と別worker再起動Getで復元値一致を確認した。

再現runner `tools/docker/check-settings.sh` を追加し、全経路を再実行してPASS。
最終runnerのschema/policyは外部 `connector-settings/check-P646yhv9/`、
ログは `build/docker/settings-check-20261006-retry.log`。
限定抜粋は `docs/evidence/settings-schema-2026-10-06/`。失敗した初回CMake path違い等も
同READMEに記載し、証跡・cacheを削除せず修正した。
既存workerの23選択例と2session／20反復／不正frame回帰もPASS。
ホストpackage・通常Fcitx・実HOME・実データの変更なし。工程5の展開や実GUI試験は未実施。

追記: 最終合成試験はschema8件／Qt4件、settings backendのnative ASan/UBSanがPASS。
既知ELF hash以外を拒否する抽出器と共通validatorを採用。schema／policyの配布や
製品版同一性の署名認証を実装したものではない。実機へ持ち込む際は試験文書の制限を維持する。

追加負試験込みで統合runnerを再実行し全経路PASS。
最終ログ `build/docker/settings-check-20261006-final.log`、生成物
`investigation/connector-settings/check-XVcjQZm9/`。全named試験storeの成功往復は元値へ復元済み。

## FcitxメニューからQt6独立設定窓を起動（2026-10-06）

利用者との相談で、Fcitx設定UIへの埋込みではなく、Fcitx側のATOKメニューから独立窓を
開く方式を採用。`Engine` に `atokx3-settings` action（「ATOK設定（隔離試験）」）を追加した。
既存管理brokerが有効で、絶対パスのlauncher／schema／Pythonが利用可能な場合だけ登録する。
入力session初期化前、通信中、取得済みsnapshotに未確定入力／候補表示がある場合は起動を拒否。
引数vectorで起動し、schemaパスの空白／セミコロンをshell構文として解釈しない。

`tools/settings/launch_fcitx.py` は同UID・private socketとlockを検査し、同じ管理socketに
対する通常の二重起動を防ぐ。Qt子プロセスだけcompose／XIM無効環境で起動する。
起動先は既存 `qt_settings.py --manager-socket`。workerの追加起動・直接接続・STOPは行わない。
`tools/gui/fcitx.sh` は `ATOK_SETTINGS_SCHEMA` 指定時にtrial内の管理socketとlauncherを設定。
対応するpolicyは従来どおりworkerへ渡す。通常Fcitx／実ホーム／ユーザーデータは変更していない。

`sh tools/docker/check-fcitx5.sh` が通常版・ASan/UBSan版ともCTest 2/2 PASS。
追加action試験で登録／status areaへの配置／初期化前・通信中・未確定入力中の拒否／
未確定状態解消後の起動／管理socketのみのliteral引数を確認した。
launcherの製品非依存試験4件（lock競合・再開、private権限、symlink拒否、引数・子環境）がPASS。
テスト初回はevent loop終了後に模擬contextの破棄が要求をenqueueし `Stale file handle` で失敗。
テストの寿命順序を修正し、engineをcontextより先に破棄してPASS。
製品の終了処理／入力中クラッシュ調査を再開したものではなく、それらの修正はしていない。

Docker設定統合runnerもPASS。外部生成物 `connector-settings/check-FsQmpT4I/`。
単独Qt store `qt-settings-93f3c8c8b12c`、broker経由Qt store `qt-settings-22570c142d11` で
変更・元値復元・再起動Get一致を再確認し、同workerのheadless contextで「漢字」を確定した。
この統合試験はメニューactionからQtを実起動するend-to-end試験ではなく、action起動と
既存Qt/broker/worker経路を別々に確認したもの。最終actionの未確定guardは上のCTestで検証。
実GUIのメニュー表示・窓起動・focus復帰、Wayland／XWaylandは未検証。
専用fresh-store手順、共有してほしい値／log、通常環境の復元先を `docs/qt6-settings-trial.md` に追記。

最終コードでも設定統合runnerを再実行し全経路PASS。ログ
`build/docker/settings-menu-check-20261006.log`、外部生成物 `connector-settings/check-xa1iZHX3/`。
単独Qt store `qt-settings-1dc020ca1324`、broker経由Qt store `qt-settings-bac782b2f460` は元値へ復元済み。

## 設定trialの生成先選択を自動化（2026-10-06）

利用者が絶対パスに直した設定試験文書を保持し、`check-XXXXXXXX` の手動置換を不要にした。
`tools/gui/start-settings-trial.sh [--prepare-only]` を追加。直近の成功記録から同一directoryの
schema／policyを選び、既存の環境変数より優先して専用trialへ渡す。
`--prepare-only` は通常Fcitx稼働中でも使用可能で、GUI／trial daemonを起動しない。
引数なし実行は通常Fcitx稼働中なら拒否し、PythonのPyQt6 importを事前確認する。
ホストpackage導入・通常Fcitxの停止／置換は自動化しない。実GUI起動は利用者の手動操作。

Docker統合試験がすべて成功した後にだけ `connector-settings/last-successful.json` を原子的に更新。
`tools/settings/trial_assets.py` は生成directory名とschema／policyのSHA256を記録・検査する。
途中失敗した新しいdirectoryを更新時刻だけで選ばず、未記録／不足／改変／path逸脱を拒否。
使用可能な記録またはビルド成果物がない場合は統合Docker試験で準備し直す。
旧生成directory・既存証跡は削除しない。ソース変更後の明示再検証は従来のcheck-settingsを使う。

製品非依存Docker試験5件がPASS（成功組選択、改変・不足、途中失敗時の旧記録保持、
path逸脱／symlink、wrapperの準備専用動作・自動準備成功／失敗伝播）。shell構文検査もPASS。
実資産のDocker統合runnerを再実行しPASS、外部生成物は `connector-settings/check-xdchy49L/`。
ログは `build/docker/settings-auto-check-20261006.log`。
外部treeとrepositoryを読取専用mountしたDockerでも実生成物の `--prepare-only` 選択がPASS。
実ホストのGUI／通常Fcitx／実ユーザーデータは変更していない。

## mainのfocus/reset対応上へのrebase（2026-10-06）

利用者から設定窓へのfocus移動でtrialが停止し、mainで対応済みとの報告・rebase指示を受けた。
開始HEAD `21984a3`、対象はローカルmain `b784317`。origin/mainはfetch時点で `c1d4281` のため、
origin/mainだけではなくローカルmainのreset対応2コミットを含む先端へrebaseした。
main自体は変更していない。設定ブランチのrebase後HEADは `b1abca1`。

未コミットの設定導線・自動準備スクリプト・利用者の絶対パス文書編集は一時stash後に復元。
退避stash `4046ceef84d76e29ddd5a3b44e028b7d35a2d77b` は安全用に残した。
REPORTの両系統追記、mainのinline preedit／reset barrier／epochによる旧出力隔離と設定brokerを保持して競合解消。
管理要求はreset確認中に拒否し、epoch付きで既存入力queueへ送る。管理要求中のキー拒否はreset待機入力より優先。
設定窓起動actionもreset確認中は拒否。remoteへのforce pushはしていない。

`tools/docker/check-fcitx5.sh` の通常・ASan/UBSan CTestがPASS。
main由来のidle取消し8ケース、処理待ちreset／即時focus復帰9ケース、queue上限、
inline/panel入力、旧contextへの遅延出力遮断に加え、設定actionとlauncher／生成先選択試験もPASS。
ログ `build/docker/settings-rebase-fcitx5-20261006.log`。実GUIは自動操作していない。

最終コードのDocker設定統合runnerもPASS。外部生成物 `connector-settings/check-6WwF4AUZ/` を
成功記録へ更新し、Qt/broker/workerの設定変更・元値復元と「漢字」確定を再確認した。
さらに `check-fcitx5-real.sh --reset` の実LE headless6ケースで、reset／focus離脱／即時復帰／
再入力後の「橋」確定がPASS。ログは `build/docker/settings-rebase-integration-20261006.log` と
`build/docker/settings-rebase-reset-20261006.log`。新規GUI trialでの設定窓往復は利用者確認待ち。

## 利用者の設定窓・保存保持確認とカナ漢入力の未解決挙動（2026-10-06）

利用者が実GUIで設定画面表示、入力方法の切替・保存、設定窓の再表示後も設定が保持されることを確認。
trial／workerの再起動後の保持を確認した報告ではない。アプリ・frontend経路・版・logは未採取。
「カナ漢」へ変更して入力すると全角英字になったとの報告あり。実機は英語配列で、
英字入力とかな漢字変換の切替専用キーがなく、利用者による現時点の追加切り分けは困難。

現在の `src/fcitx5/keymap.cpp` は英字キーを英字keyCharとして送り、Kana／英数／全角半角の
専用キー対応や英語配列でのカナ入力割当は実装していない。
ただし全角英字になる原因がキー対応・LEの現在の入力モード・設定反映のいずれかは未確定。
英語配列だけを原因と断定せず、保存・再読込の成功とカナ実入力の成功を分けて記録する。
入力モード切替のLEキーイベントを隔離CLIで調べれば、実機の専用キーなしでも切り分けは可能。
本報告ではキー割当変更や実ホームへの接続は行っていない。

追加報告: カナ漢から「Ｒ漢」に戻しても全角英字入力が継続した。
入力方法enumを元に戻すだけで元の入力動作に復旧するとは言えない。
LEの現在の英字／かな漢字入力モード、既存入力sessionへの反映、設定値の再読込結果を
分けて確認する必要がある。Ｒ漢へ戻した後のRead値と、新規fresh trialでの挙動は未採取。
先の「当面Ｒ漢へ戻す」という案内は、この状態の復旧手順としては不十分だった。

追加の切り分け報告: 現在の試行では「カナ漢」へ変更してApply→Readしても設定値が「Ｒ漢」のまま。
設定窓の開閉後もローマ字入力は継続して可能。今回の試行は保存成功と扱わず、
先の全角英字入力の報告とは分ける。Apply直後のstatus／送信有無／error codeは未採取。
コード上はSave→Finish後の再Get一致を成功条件にし、不一致ならE_UNCERTAINを返す。
明示Readは画面上部のエラー表示を同期完了表示で置き換えるため、Read前のApply結果の採取が必要。
既存trialログには設定要求・結果の十分な記録がなく、今回の原因は未特定。
本確認はコードと既存ログの読取りのみで、稼働中trialの接続／設定変更や実装変更はしていない。

### 利用者による操作訂正と再確認（2026-10-06）

利用者より、Applyを押すつもりでRead/Resyncを押していたと訂正があった。
正しくApplyを押せば設定変更できることを再確認。「設定値がＲ漢のまま」という直前の報告は
未送信draftの再読込みによるもので、保存処理の不具合の根拠にはしない。
さらにカナ漢へ変更すると全角英数入力になり、Ｒ漢へ戻すとローマ字入力が再び可能になることを確認。
先の「Ｒ漢へ戻しても全角英字が継続」という報告より、この最新の再確認を現在の動作として採用する。
カナ漢の実入力は未解決で、LEの入力モードとカナ用keymapの原因切り分けはまだ行っていない。
文書の現状要約を訂正し、時系列の旧報告は残した。実装変更・再ビルド・trial操作はしていない。

### かなキー生成とFcitx/XKB再利用の調査（2026-10-06）

外部IIIMFソースの`iiimgcf/IIIMGdkEventKey.c`と
`iiimxcf/xiiimp.so/iiimp/KeyMap.c`に通常／Shift用かな対応表を確認。
英字のkeyCodeを保持し、keyCharを半角カナへ変えるクライアント側処理がある。
旧方式はHTT_GENERATES_KANAKEYとフロントエンドのカナ生成モードを使用し、
LEの「カナ漢」設定だけで自動的に有効になるとは限らない。
製品ソース／表はリポジトリへコピーしていない。

新規tmpfs・network無効・製品mount読取専用の実LE診断
`tests/ipc/check_kana_keychar.py`で、カナ漢のAキーについてASCII keyCharなら「ａ」、
半角カナkeyCharなら「ち」を確認。濁点を含む「かんじ」→「漢字」の変換・確定もPASS。
Ｒ漢へ復元してfocus往復後、ローマ字から「かんじ」の読みと変換・確定を確認。
ログは`build/docker/kana-keychar-20261006-final.log`。
先行2回の診断は復元後候補を「漢字」と固定したassertで失敗したが、再試行では
読みが正常で候補が「感じ」になったことを確認し、読みと実際のpreedit／commit一致で検証した。
これはworkerへの直接送信試験であり、Fcitxのかな入力実装／GUI成功ではない。

利用者提案を受けFcitx5 5.1.19上流`src/lib/fcitx/instance.cpp`を確認。
入力メソッド別layoutをXKBで変換し、結果をsetRawKeyで設定する既存機構がある。
connectorが使用するrawKeyは配列変換後、origKeyは変換前のキー。
ホストの`/usr/share/X11/xkb/symbols/jp`には`kana`配列があり、A位置はkana_CHI。
したがって物理キー→かなの対応表はXKBを再利用する方針が有力。
ただし現在のconnectorのmapKeyはかなkeysym未対応で、設定連動だけでは動かない。
かなkeysym→LE keyChar／keyCodeのABI変換と、Ｒ漢／カナ漢に合わせた配列選択が別途必要。
利用者の配列カスタマイズ先は通常Fcitx独自のかな表ではなくXKB symbols設定になる。
ユーザー定義配列の探索・登録、Wayland/XWaylandでのhardware keycode供給と動作は未検証。
今回のFcitx/XKB調査で実装や実機設定は変更していない。

### 標準XKBかな配列の実装（2026-10-06）

利用者依頼により、カナ漢／Ｒ漢に連動するキー経路とATOK ABI変換を追加。
Fcitx入力グループのsetGroupは配列だけでも入力メソッド再切替を通知するため、
focus/reset経路への介入やprofileの変更を避け、connector内に標準XKB `jp(kana)`を読み込む。
物理キー→かな表は持たず、XKBを使用。IIIMFソース／表のコピーはしていない。
ユーザー定義配列は利用者の指定により今回は設定・検証しない。

`src/fcitx5/kana_layout.*`でXKB hardware keycodeとShiftからかなkeysymを取得。
X11 JIS X0201かな領域を半角カナUnicodeへ変換し、同じ物理位置の標準jp(106)から
IIIMF keyCodeを決める。濁点位置はAT(512)。Ctrl/Alt/Meta等のshortcutはかなにしない。
protocol decoderはverified section/keyの設定値を識別し、Engineは成功DONE後に配列を更新。
policy有効時の初期READでも保存値を同期し、管理同期中のキーは従来同様拒否。
不確定保存、初期値同期失敗、かな配列不足、カナ漢でhardware keycode無しの場合は
入力接続を停止し、値／配列を推測して続行しない。Ｒ漢では元のfrontendキー経路に戻る。
ビルド依存libxkbcommon-devとxkb-dataは開発Dockerに追加し、ホストpackageは変更していない。

通常・ASan/UBSanの模擬試験で、保存値Ｒ漢／カナ漢それぞれの初回キーを確認。
通常kana、Shift小書き、単一levelキーのShift、濁点、shortcut、Spaceを確認。
新規tmpfs実LE＋headless addonでApply→物理T/Y/D/[→「かんじ」→「漢字」変換・確定、
Ｒ漢へのApply復元→ローマ字入力・変換・確定をPASS。
Docker設定統合suite（worker保存／再起動、Qtフォーム、broker、Qt管理後の入力）もPASS。
最新成功schema/policy生成先は外部`connector-settings/check-A156NN2O`に記録。
証跡は`docs/evidence/kana-xkb-2026-10-06/`。先行試行ログはbuild/dockerに残し上書きしていない。
稼働中trialは操作していない。新実装のGUI確認は利用者に依頼し、経路別結果は未採取。

### 標準かな配列の利用者実機確認（2026-10-06）

利用者より「かな動きました。切り分け済んだ」と成功報告。
新実装のかな入力は実機確認済みとするが、各操作の結果、Ｒ漢復帰、アプリ名、
native Wayland／XWaylandの別は今回の報告では個別に採取していない。
利用者は後でかな配列をカスタマイズする予定。現在はconnectorがjp(kana)を固定選択するため、
Fcitx側に別配列を登録するだけでは反映されず、選択対応が別途必要と案内した。
今回の対応は文書更新のみ。追加実装・実機設定変更・trial操作はしていない。

### Fcitx標準設定へのカスタムかな配列導線（2026-10-06）

利用者依頼により、ATOK製品設定用Qt窓ではなくFcitx側のconnector設定として実装。
addon／inputmethodのConfigurableを有効にし、EngineのgetConfig/setConfig/reloadConfigを追加。
`KanaKeymap`はカスタムcomplete XKB keymapの絶対パス（空欄は標準jp(kana)）。
Fcitx標準設定の`conf/atokx3.conf`へ保存し、入力グループ／システムXKBは変更しない。
ATOKの設定成功DONE／初期Readから得るカナ漢の間だけこの配列を使用し、Ｒ漢は元の経路。
カナ配列の設定からATOK本体の入力方法を変更する処理は追加していない。

独自のincludeベース雛形`data/kana-custom.xkb`と、利用者用の作成script
`tools/gui/create-kana-keymap.sh`を追加。既存ファイル／symlinkの上書きを拒否。
製品IIIMFソース／配列表はコピーしていない。雛形のみauditの個別許可へ追加し、
既存のbinary／製品資産・UTF8検査は維持。
custom keymapはregular file、最大1 MiB、NULなし、単一group、標準evdev keycodesを検証。
不正設定は保存・適用しない。未確定入力／通信／reset中も配列変更は拒否。
保存済み配列の読込失敗時はカナ漢入力を停止し、黙って標準へ戻さない。
GUI内の即時エラーダイアログは未実装で、拒否理由はログ、保存値は設定再表示で確認する。

通常／ASan/UBSanの回帰と設定保存・reload・新Engine復元、標準への復帰、
カスタム／標準×Ｒ漢／カナ漢の初回キー連動、不正／巨大／NUL／FIFO／複数group拒否をPASS。
実LE headlessのFcitx設定APIでA→かのcustom配列を保存し、ATOKカナ漢へのApply後に「か」を確認。
入力途中の配列変更拒否、かな読み「かんじ」→「漢字」確定、標準配列復元、Ｒ漢のローマ字継続もPASS。
Qt管理・worker再起動／保持・brokerを含む設定統合suiteもPASS。
最新成功schema/policyは外部`connector-settings/check-Otllhouc`。
証跡は`docs/evidence/fcitx-kana-config-2026-10-06/`。
試験は専用Fcitx config directoryを新規作成し、呼出し元の設定を読書きしない。
実機設定ツールの表示／適用とnative Wayland／XWaylandの別は利用者確認待ち。
今回も稼働中trial・実ホーム設定・ホストpackageは操作せず、version変更・commit／pushも行っていない。

### 単独symbolsファイルの読込対応（2026-10-06）

利用者よりFcitx設定画面の表示成功、絶対パスの配列指定後も保存値が空欄になると報告。
最新trial `atok-gui-rVwkt5BZ/fcitx.log`に、symbolsだけをkeymapへcompileできないエラーと
configuration rejectedを確認。保存先障害ではなく、loaderがcomplete keymapのみ対応していたため。
利用者の指定は絶対パスであり、相対パス拒否が原因ではない。
拒否理由をFcitx設定GUIに表示せず旧値を維持する点も既知の導線上の不足。

利用者依頼により単一のxkb_symbols定義を検出し、標準evdev keycodes、complete types／
compatibility、基本PCキーをメモリ内で組み合わせてcompileする処理を追加。
セクションはそのまま使用し、複数symbols定義は拒否。complete keymapの既存対応と安全検査は維持。
外部ファイルの変更・コピー・システム登録は行わない。
USのTLDE位置はJISではモードキーなので、そこへかなを割り当てた場合はIIIMF grave keyCode(192)を使う。
物理キー→かな表を追加したわけではなく、割当は引き続きXKB定義から取得する。

利用者の`/home/khiyowa/.xkb/symbols/us`を読取り専用でDockerへmountし、compile成功と
A=U+FF81、TLDE=U+FF9E、BKSL=U+FF9Bを確認。ファイル内容はrepoへコピーしていない。
通常／ASan/UBSan、symbols形式の保存・reload・新Engine復元、複数定義拒否をPASS。
模擬symbols定義の実LE headless試験で「か」＋TLDE濁点→「が」、BKSL→「ろ」、
「かんじ」→「漢字」変換・確定、Ｒ漢への復元後のローマ字入力を確認。
新addonの実GUI保存・再表示は利用者確認待ち。証跡は`docs/evidence/kana-symbols-2026-10-06/`。
稼働中trial・実機設定・利用者ファイルは変更せず、先行試行ログも残した。

### 利用者指定USかな配列の全段更新と拡張文字対応（2026-10-06）

利用者の実機ファイル編集の明示承認に基づき`~/.xkb/symbols/us`を編集。
最初に問題の4キーとAC12/BKSL aliasの衝突を訂正し、バックアップを作成。
その後全47キーの通常／Shift指定が提示されたため、再度バックアップして全段を更新。
Shift+]は利用者の追加訂正どおり長音「ー」。jp(kana)継承を外し、全47キーを明示した。
全段更新前のバックアップは`us.backup-20261006-124022-303329`。
Windows側106／kbdusの調査ではkbdusのsourceとDLLにかな表がなかったため、
今回の配置は推測したWindows互換ではなく利用者の明示指定を正とする。
利用者ファイル／Windows sourceやDLLはrepoへコピーしていない。

隔離実LEで、全角ひらがなの直接keyCharはFORWARDされる一方、全角カタカナで送ると
ヮ→ゎ、ヰ→ゐ、ヱ→ゑとなり、ヵも受け取れることを確認。
connectorはU3041〜U3096を全角カタカナへ変換して送信し、全角カタカナ／ASCII記号も
選択したXKB配列から送るよう拡張。graveとasciitildeはLE自身が｀／〜へ処理する。
Fcitxで独自に文字をcommitする処理は追加していない。

編集後の実ファイルを読取り専用Docker mountして47キー×2levelの94割当を取得し、
利用者の4段の通常／Shift指定（Shift+]訂正を含む）と全件一致を確認。
通常／ASan/UBSan回帰、隔離実LEの特殊文字読み／commit、headless addonからの
Shift F/V/BKSL/T→「ゎゐゑヵ」読み／commit、通常かな変換とＲ漢復帰をPASS。
証跡は`docs/evidence/kana-full-layout-2026-10-06/`。
既存Fcitxへの再適用や稼働中trialは操作していない。addon変更があるため新規trialが必要。
実GUIでの新配列全段確認は利用者に依頼。commit／push／version変更はしていない。

### カスタムUSかな配列の実機成功とサンプル収録（2026-10-06）

利用者より全段更新後に「動いた」と成功報告。新配列と拡張文字対応の実機動作を確認済みとする。
個別キー全件のGUI結果・アプリ名・frontend経路の内訳は今回も未採取。
利用者の明示許可により、実機配列の割当を`data/kana-us-mac.xkb`へサンプルとして収録。
名称は「USキーボードのMacかな配列互換ファイル」。コメントと表示名以外の47キーの割当は
実機ファイルと一致する。Windows版は提供せず、必要な利用者が独自配列を作成する方針。
Windows source/DLL、製品バイナリ・辞書・設定、他の利用者データは収録しない。
サンプル94割当の回帰試験と利用手順を追加。既存の設定統合・かな入力対応も利用者依頼でcommit対象とする。
version変更・tag・pushはこの依頼の範囲に含めない。

### Qt6設定試作の除去と回帰確認（2026-10-08）

利用者の選択に基づき、`feature/propertyaux-gtk2-runtime`でQt6設定画面と専用の設定API／brokerを除去した（`6d4221e`）。`main`の`0e049b0`は変更していない。後続コミットに混在するXKBかな配列対応とinline preeditを残すため、履歴から元コミットを抜かず、除去・調整コミットで対応した。過去の証跡とschema抽出・正規化ツールは保持。

Qt設定APIによるATOK入力モードの自動取得・連動もなくなるため、暫定的にFcitx側の`KanaMode`でかな配列の使用を指定する。これはATOK本体のローマ字／かな設定を変更する機能ではなく、両者を一致させる必要がある。純正PropertyAuxとの連携は未実装。

親エージェントが外部資産パスを指定して`tools/docker/check.sh`を実行し、32bit worker/probeビルド、adapter／wire通常・sanitizer、fresh storeの実LE IPC・選択23/23・内部Esc6ケース、probe選択24/24・AUX交渉14/14・反復20/20・2session試験、資産混入検査の成功を確認した。依存取得はDocker build内だけで行い、実LE試験の既存隔離条件を維持した。

既存`atok-x3-fcitx5:26.04`イメージ内で`tools/docker/run-fcitx5.sh`も再実行し、通常・ASan/UBSanのCTest各2/2、Qt設定除去検査、schema8件、かなテンプレート2件を確認した。ログは`build/docker/check.log`と`build/fcitx5/check.log`。かなの新しい手動指定経路を実LEと組み合わせた入力およびホスト実GUIは今回未検証。ホストの入力設定・実ホーム・製品原本は変更していない。

## 追加調査：PropertyAux最小GTK2ランタイム予備調査（2026-10-08）

`main` の `0e049b0` を起点とする `feature/propertyaux-gtk2-runtime` で、既存の隔離Dockerイメージを用いて PropertyAux のローダー依存を調査した。既存イメージ内の libc `2.41-12+deb13u4`、GTK2 `2.24.33-7` と pangox 補助を用い、`/lib/ld-linux.so.2 --list` で依存解決を確認した。`jsgtkext.so` は間接ロードされるため、依存列挙に含める必要がある。

これは予備調査であり、今回の GUI は起動していない。IIIMCF bridge と最小配布ランタイムは未完成。ホスト環境への変更、実ユーザーデータの利用、保存操作は行っていない。詳細と再現条件は [`../propertyaux-gtk2-runtime-investigation-2026-10-08.md`](../propertyaux-gtk2-runtime-investigation-2026-10-08.md) を参照。

## worker起動失敗のログ確認（2026-10-14）

最新の `/tmp/opencode/atok-gui-GjHSP7D5/worker.log` と直前の `atok-gui-Mjjcft1e/worker.log` は、ともに `No such image: atok-propertyaux-runtime:trixie` を記録。最新の `controller.log` の `Worker not ready` はその結果である。`docker image ls` でも指定タグは存在しない。worker本体が実行される前に、`--pull=never` のDocker起動が失敗している。必要なイメージのビルド手順は `docs/propertyaux-runtime.md` にある。今回はログとイメージ一覧のみ確認し、イメージ作成、worker再起動、ホスト設定変更は行っていない。再試験には新規trialが必要。

## PropertyAux手動試験の起動前提と未表示の確認（2026-10-14）

利用者のaux.sock欠落報告を確認。`atok-gui-VSgTrWl8`はFcitx停止・worker exit=0の終了済みtrialだった。続く`atok-gui-6HZx7FHs`では稼働中ログを確認したが、trial側と`build/fcitx5/atokx3.so`の双方に`ATOK_AUX_SOCKET`文字列がなく、旧版アドオンだった。Docker再ビルド後の`atok-gui-P8XmNTS9`ではPropertyAuxのsocket検査を通過し、次にbridge成果物3点の不足を確認。製品資産は存在しており、利用者へ`make propertyaux check-propertyaux`の隔離ビルドを案内した。

その後、利用者から実行できるが画面が出ないと報告。同trialの`propertyaux.log`は空で、Dockerのプロセス一覧では製品PropertyAuxが生存しpoll待機。読み取り専用の`/proc`確認でGTK2とbridgeのlibiiimcf.so.3／libiiimp.so.1がロードされ、launcherのpipe fdも存在することを確認した。IIIMCF初期化・bridge通信ログはまだ観測できず、GUI表示成功とは扱わない。未表示の原因は未確定。ホストの設定変更、プロセス停止、製品保存操作、終了・クラッシュ調査は行っていない。

利用者の`xwininfo`で、窓`0x120001e`（ATOK プロパティ）が200×200、`Map State: IsUnMapped`であると確認。背面の表示済み窓ではなく、生成された未表示窓である。bridge成果物にはAPI診断文字列も存在し、ログは引き続き空。既存の静的逆アセンブルでは通信初期化に`iiimcf_initialize`呼出しがあるが、実行位置は確認できていない。`/proc/11901/syscall`の読取りは権限で拒否されたため、それ以上の実行位置確認や権限の緩和は行わなかった。窓の強制mapは行っていない。

### investigation同期後の既存証跡の再確認

利用者から外部`investigation`の同期漏れと起動経路の解析済みとの訂正があり、新規逆アセンブルの委譲を中止。同期済み`production-propertyaux-20261014-3/README.md`、`result.json`、`gui-argv-env.json`を再確認した。この試験はrepo-built shim／workerとAuxServiceを用い、legacy image `atok-propertyaux-x11-investigation:20261005`内のXvfbで720×534・IsViewable、GUI local session 1→worker session 42への29要求、style 05/06の実LE返信と各DONE=0を確認済み。post-GUI入力とSTOP DONEは未確認で部分成功に留まる。

今回の手動試験は別image `atok-propertyaux-runtime:trixie`とホストXWaylandを用いる。成功記録はXDGの各ディレクトリを明示し、外部GUI起動scriptを使っており、現行Python launcherと実行条件が同一ではない。成功記録の存在を踏まえ、起動経路そのものを未解析とするのではなく、既知の成功条件と現行runtime／launcherの差分を調査対象とする。image差やXDG差を未表示原因と断定はしない。今回の再確認は記録の読取りとcoderの読み取り専用レビューのみで、追加GUI試験・製品操作・実装変更は行っていない。

### ホストXWayland向け起動準備の追加

利用者のホスト実起動を目指す指示に基づき、親が起動計画のREDテストを追加しDocker内で失敗を確認、coderへ実装を委譲した。`tools/gui/propertyaux.py`でcontainerローカルのHOME/XDG各ディレクトリをumask077で作成し、runtime dirを0700に設定。設定GUI自身のIME接続待ちを切り分けるため、GUI containerだけに`GTK_IM_MODULE=gtk-im-context-simple`と`XMODIFIERS=@im=none`を指定。製品exec前に`PAUX_RUNTIME phase=prepared`／`phase=exec`をstderrへ記録する。Xauthority内容は記録せず、LD_PRELOADは従来どおり製品だけに設定し、argv0とpipe launcherを維持。欠落したsocket／成果物の起動前エラー説明も改善した。

Docker内の起動計画4件PASS。親が実際の準備用shell部分を製品exec／preloadなしで実行し、HOME/XDG各ディレクトリの0700、両ログマーカー、Xauthorityデータを出さないことを確認した。ホスト設定・稼働trial・製品原本は変更せず、実GUIは起動していない。未表示原因の確定やGUI成功とは扱わず、新しいtrialでの利用者手動確認が必要。Python起動手順のみの変更で製品／bridge再ビルドは不要。

### nC6K9koIの未表示と起動トレース準備

利用者の再試行`atok-gui-nC6K9koI`でも未表示との報告。ログには`PAUX_RUNTIME phase=prepared`と`phase=exec`があり、XDG／GTKの新設定が適用されている。一方、IIIMCF初期化ログはない。環境準備のみでは表示に至らず、製品exec後の待機箇所は未特定。

親がopt-in起動トレースのREDテストを書きDocker内で失敗確認、coderへ実装を委譲。`--trace-startup`と別診断image `atok-propertyaux-runtime:trixie-diagnostic`を追加した。起動する自分の子プロセスだけをstraceで追跡し、read/write/送受信系はraw形式でバッファ内容をdecodeしない。Xauthorityや通信payloadを記録せず、ホストpackage導入・SYS_PTRACE追加・seccomp解除などの権限緩和はしない。coderがDocker内のimage build、計画5件PASS、同じUID1000／network none／rootRO／cap-drop ALL／no-new-privileges条件で製品なし`/bin/true`のtrace成功を確認した。make test全体は外部IIIMFパス未指定で停止し、全suite成功とは扱わない。稼働中GUIやtrialの再実行はせず、診断付きの新規trial起動は利用者の手動確認待ち。

### LYfafdRsの初回GUI接続の観測

診断試行`atok-gui-LYfafdRs/propertyaux.log`では`/ipc/aux.sock`へのconnectが成功し、20byte送信、4＋16＋4byteの応答2組の受信後にsocketを閉じている。その後GTKのevent loopで待つ。payloadはdecodeしていない。初期化ログがないことから初期化自体が未実行とした先行推測は訂正する。socket接続と通信は観測できた。

coderの読み取り専用レビューと親のソース確認で、通常worker clientはEngine::activate時に初めてconnectし、AsyncClient::enqueueは未接続時false、AuxServiceのGUI CREATEは同clientのenqueueを使用することを確認。CREATEをdispatchできない場合のGUI ERROR／DONEはそれぞれ4byte payloadであり、観測サイズと整合する。ただしサイズだけから応答codeを断定しない。Fcitxログに入力contextの操作記録はなく、worker.logは空。既知の成功proxyは先に入力sessionを作っていたため、次の手動確認はfresh trialで通常ATOK入力・確定を先に行い、その後GUIを起動する順序とする。現時点で未接続が実際の拒否原因だと確定はせず、設定保存・製品終了調査・稼働trial変更も行っていない。

### vxi1wr1sの通信前進と診断フラグ漏れの訂正

`atok-gui-vxi1wr1s/fcitx.log`でLE空状態のreset確認を観測。GUI traceはaux.sockへ接続し、最初の20byte要求に対し応答1組を受信してsocketを維持、その後20byteヘッダ＋40bytepayload要求を送信し、4bytepayloadの応答2組を受けてGUIが終了したことを示す。応答payloadは解読せず、具体的codeは未確認。先行試行と異なり、通常worker未接続だけで後続要求の拒否を説明することはできない。製品終了原因の解析には進まず、起動プロトコルの応答確認を次の対象とする。

shim.c冒頭でfprintf全体が`ATOK_IPC_DIAG=1`にgateされていることを確認した。diagnostic起動のDocker argvにはその指定が漏れており、ログなしを初期化未実行と判断した説明を訂正。親がtrace時のみ同envを渡すREDテストを追加してFAIL確認し、coderが起動計画・文書を修正してDocker計画5件PASS。通常起動には診断フラグを追加せず、トレースもpayload非decodeの条件を維持。既存試行は変更・再利用せず、新規trialでのprotocol metadata採取を利用者へ案内する。

### Yebca9UFのworker不正要求応答と古い成果物

`atok-gui-Yebca9UF`では通常入力clientのCREATE／FOCUS／KEY／STATEが成功し、GUI local session 1に対応するworker session 2のCREATEも成功した。最初の`0xff200000`（ni7/ns0）のAUX_GETはFcitx側で検査を通過しworkerへ送信されたが、workerからerrorcode=1が返り、GUI側にもERROR／DONE code=1が届いた。したがって今回は通常worker未接続やGUI socket権限ではなく、workerの要求処理で拒否されている。

`build/worker/atok-worker`はmtime 2026-10-06 15:37、SHA256 `cd2b2463b246b87974049a4df4d10abc0a29225e56f701f671a31715bd5af8aa`だった。coderがGit履歴を確認し、W_AUX_GETは10月14日のHEADで追加、旧来の未知requestはcode1を返すこと、runnerはこのbuild/workerをreadonly mountして実行することを確認した。アドオン／bridgeの再ビルド案内にworkerを含めなかった更新漏れが有力。バイナリ内容は解析せず断定は保留。稼働trialのworkerを上書きせず、利用者がGUI／trialを止めた後にDocker内でworkerとbridgeを同時再ビルドする手順を案内する。

### worker／bridgeの差し替え前ビルド

利用者からDockerビルド・検証はエージェントが実行し、実機コマンドは複数行ペーストを避けるとの指示。Yebca9UFのworker containerがなお稼働しているため、実行中build/worker／propertyauxを上書きせず、`build/host-ready-VvoZIUp0`へ生成した。既存bookworm image、network無効、UID1000、cap-drop ALL、no-new-privileges、repoと外部IIIMFソースreadonly mountで、container一時ディレクトリに開発ソースを複製し、出力のみstagingへ保存した。製品資産の複製・実行は行わない。

`make worker propertyaux check-propertyaux`成功。計画5件、style05/06のUTF16往復とSAVE拒否、shim ABI／mock worker、誤request ID拒否、readonly FOP検査がPASS。稼働workerは旧版のまま保持し、利用者がtrialを手動停止してから通常buildパスへ差し替える。ホストGUI確認は未実施。

利用者の停止報告後、docker psが空であることを確認し、stagingのworker／bridgeを通常`build/worker`／`build/propertyaux`へ差し替えた。旧成果物は同stagingの`previous-worker`／`previous-propertyaux`へ退避し、削除していない。新worker SHA256は`db73cb0a6e4697e97a7973b1af6e6eef4356c237c0a7eb3f852ac82a843f27be`。差し替え後の通常buildパスをreadonly Docker mountして計画5件、style query、shim ABI、誤ID拒否を再確認しPASS。製品実行・ホストGUI起動・入力設定変更は行わず、新規trialの利用者確認待ち。

### ホストXWaylandのPropertyAux表示成功

更新済みworker／bridgeを使用するfresh trial `atok-gui-MCxOrDYz`で、利用者が「画面出た」と報告。trixie診断runtimeからホストXWayland上での製品PropertyAux表示を利用者が確認した。ログも初回`0xff200000`、設定読取り`0x04200003`、style05/06、`0xff200006`に対する実LE返信とDONE=0を示している。旧workerでは初回AUX_GETがcode1、更新後は同要求がcode0となり、workerの更新漏れが今回の主因だったと判断する。

今回の確認は製品設定画面の表示と読取りまで。設定保存・変更、native Waylandへの製品GUI対応、GUI終了後の入力確定と正常停止、通常ユーザーデータへの接続成功とは扱わない。利用者はこの時点の変更をコミットし、その後mainの旧設定導線を参考にFcitx右クリックメニューから起動できるよう依頼した。

### チェックポイントとFcitxメニュー導線の追加

表示成功までの起動・診断・文書変更を`2910e7c`にコミット。利用者変更の`AGENTS.md`削除はコミットに含めず維持した。以後はmainの旧SimpleAction／startProcess導線のみ参考に、feature branchのままPropertyAux起動を実装した。Qt設定画面・SettingsBroker・旧設定APIは復活させていない。

親が先にPythonの起動排他・ログ分離・owner identity・GUI-only停止とC++のメニュー登録／引数渡しのREDテストを追加し、Dockerで失敗を確認してcoderへ実装を委譲した。新しいaction `atokx3-propertyaux`は「ATOKプロパティ（閲覧）」を表示し、隔離opt-in・AuxService・信頼した起動パス・Xauthorityなどの前提を満たす場合に登録。入力contextのstatus areaへ追加する。クリック時は初期化済みidle入力sessionのみ許可し、Python／launcher／trial／DISPLAY／Xauthority／owner PIDを引数配列で直接起動する。ホスト入力設定の書換え・shellへのユーザー値展開は行わない。

メニュー起動は`propertyaux-menu/launch-*`のprivate出力先と0600の非symlink lockを使い、同時起動を拒否、GUIプロセス終了後は新しい出力先で再起動できる。FcitxのUID/starttime identityを監視し、owner終了・GUIhelper中断時に止めるのは当該GUIコンテナのみ。従来の手動single-use marker、製品readonly mount、fresh tmpfs、network none、UID／peer／socket検査、保存拒否を維持。実画面を閉じた後の再起動はまだ利用者未確認で、mock上のGUI終了後再起動との区別を文書に記載した。

Docker内でPython計画5件・メニュー7件、通常／ASan/UBSanのCTest各4/4（新menu mock、既存入力・reset・AuxService・loaderを含む）PASS。廃止設定API検査もPASS。checkpointに追加した診断Dockerfileの監査例外漏れを発見し、親REDテスト3件を作成、coderがファイル名の個別許可だけを追加してPASS。他Dockerfile名の禁止とbinary拒否を維持し、working-tree資産監査もPASS。

新しいアドオンとIPC libraryは`build/menu-ready-tZ4Ebajo`で隔離ビルドし、稼働worker containerがないことを確認後に通常build/fcitx5へ差し替えた。旧成果物は同staging内`previous-build-fcitx5`に保存した。システムへのinstall・製品GUI起動・稼働trial操作は行っていない。メニュー表示／クリック起動は新規trialで利用者によるホストXWayland確認が必要。メニュー追加分はこの追記時点で未コミット。

### メニュー反復起動とキャンセル後の入力復帰の実機確認

利用者が「入力→プロパティ表示→キャンセルボタン→プロパティ表示→キャンセルボタン→入力」を実機で試せたと報告。Fcitxメニュー経由の表示、キャンセル後の再表示、および2回目のキャンセル後の入力再開を利用者確認済みとする。今回のtrial ID・入力文字列・確定文字列・終了コードは追加採取していないため、GUI後の確定文字列一致、STOP/DONE正常停止、保存／設定変更、native Wayland製品GUI対応の証明には拡張しない。既知の実行経路はホストXWayland。利用者の依頼によりメニュー追加分もコミットする。
