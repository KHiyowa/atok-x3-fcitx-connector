# IPC（現行v3、試作・未安定）

ファイル名は旧版から維持。v2はpreedit decoration、v3は候補コメントを追加した非互換変更。
workerとクライアントを同時に再ビルドし、新規trialを使用する。旧版への自動fallbackはない。
2026-10-16にインストール済み設定role用のtype 15 `CREATE_NATIVE_GUI` を追加した。
2026-10-19にインストール済み辞書role用のtype 16 `CREATE_NATIVE_DICUT` を追加した。
version fieldは3のままで、旧typeの意味は変更しない追加だが、worker／クライアントの
同時再ビルドと新しいrole対応が前提になる。

2026-10-20に任意機能の同音語詳細読取りtype 17／応答107を追加した。
既存snapshot形式は不変で、この要求を送らないクライアントへ107は送信しない。
旧workerは17をE_REQUESTで拒否する。新Fcitx側は詳細表示だけを無効化し、通常入力を継続する。

2026-10-21に電子辞典の狭い検索type 19／応答108を追加した。旧workerは19をE_REQUESTで拒否する。

1つのUnix domain stream socket接続、1つの32bit worker、同時最大16入力session。
64bitクライアントと32bit workerの間でABI構造体やpointerは渡さない。
変更可能な試作仕様であり、既存Fcitx5 addonとの互換仕様ではない。

## framing

### 2026-10-30 追加: 窓操作通知（snapshot schema 3）

snapshotの既存本文・コメントに続く拡張を、次の形式に更新する。
framingのversionは3のまま。workerとアドオン、CLIクライアントを同時に更新する。

```text
schema:u32=3, flagCount:u32, detailFlags[flagCount]:u32,
actionCount:u32,
actions[actionCount]: {
  sequence_hi:u32, sequence_lo:u32,
  family:u32, kind:u32, origin:u32, selectedDictionaryId:text
}
```

- `flagCount`とフラグの意味はschema 2から不変。`actionCount`は最大32。
- sequenceはsession内で非ゼロ・単調増加。1バッチ内も昇順。上限超過時はバッチ全体を破棄する。
- family: `1=同音語用例`、`2=電子辞典`。kind: `1=表示`、`2=送り`、`3=非表示`。
- origin: `1=利用者KEY`、`2=内部取得等`、`3=生成・focus等のライフサイクル`。
- `selectedDictionaryId`は対応が判明した`electronic:0`〜`electronic:9`、または空文字。
  製品辞典のパスは送らない。選択のヒントであり、本文取得の認可には使わない。
- 操作は状態キャッシュではなく当該要求の通知。STATEで再送しない。
  FEは成功したKEYのDONE後に、session・世代・sequenceを照合してorigin 1だけを適用する。
  失敗・取消・古い要求の操作や、内部の辞典走査が生む表示／送り／非表示をUI操作として使わない。
- 送りは統合ビューアの同音語用例・電子辞典タブ内だけを1つ進め、解説タブは巡回しない。LEへ追加の送り要求は送らない。解説・用例・辞典の通知に基づき対応するタブを選ぶ。通知がなければキー名から表示を切り替えない。
  非表示は用例・辞典のscopeを対象とし、独立した解説scopeを保持する。
- 新クライアントはschema 1/2も受理するが、通知のない旧workerに対する固定End横取りは行わない。
  旧クライアントがschema 3を読めるという互換性は保証しない。

### 2026-10-28 追加: 省入力・校正候補集合 (schema 2)

- `QUERY_PREDICTION=23`: `schema:u32=2` のみ。通常入力roleが既存cacheを観察する。schema 1は拒否する。
- `PREDICTION_REPLY=112` のpayloadは、次の順序で厳密に並ぶ（全fieldはu32 big-endian、`candidate`は既存text形式）。

  ```text
  schema:u32=2, revision_hi:u32, revision_lo:u32,
  visible:u32, count:u32, cursor:u32, kind:u32, candidate[count]:text
  ```

  `kind=0` は非表示、`kind=1` は省入力・通常候補、`kind=2` は「選択:」校正候補。kindはFE側gate用metadataであり、校正候補は通常候補のfeedback判定を流用しない。非表示時はrevision/visible/count/cursor/kindがすべて0で候補なし。表示時はrevision非zero、count 1..8、候補はすべて非空、cursorは0..count（LE位置の1-based値、0は未選択）。単一候補もcandidate[0]を必ず含み、複数候補と同じくcount=1で表す。要求・応答・SNAPSHOT・DONEの一体性を確認する。
- 表示対象はfocused、候補pageなし、preedit非空で、確認済みSETDATA集合。全候補・cursor・kind・revisionを一体で広告する。
- `SELECT_PREDICTION=24`: `schema=2, revision_hi, revision_lo, index:u32`（候補集合内0-based）。広告revisionとsnapshot一致、通常role、未消費、index<countをLE呼出し前に検査する。広告は呼出し前に一度消費する。任意文字列/AUX値は禁止。旧schema 1は拒否。
- 選択は固定BasicAux event=index+1へ渡す。範囲外eventでもLEが現cursorを確定するため範囲検査は必須。成功はLE由来COMMITが選択候補と完全一致する単一のみ。失敗・FORWARD・不一致・複数出力は拒否し、候補を失効する。FEは省入力／校正それぞれ適切なfeedback gateを適用し、FE側で候補を直接確定しない。
- 選択中の出力は一時保留し、同sessionの厳密UTF-16 COMMITが1件だけで、広告済み候補全文と一致し、内部呼出しも成功した場合だけ、そのLE由来の出力を送信する。確定なし・不一致・二重確定・FORWARD・別session出力では外部へ送らずE_ENGINEとし、古い予測を失効させる。
- FEはquery応答のrequest／session／入力世代・SNAPSHOT全項目・DONE成功が一致するまで表示しない。同一状態の定期STATEでは表示だけを保持し、広告を更新しない。旧workerのE_REQUESTでは予測表示だけを無効にし、通常入力を継続する。

### 2026-10-28 追加: 校正解説の固定read-only query (schema 1)

ATOK Homeの校正解説（ExplainView）は、KEY transactionのdispatch中にだけ
`0x87100003`(SetData) → `0x87100001`(Show) ／ `0x87100002`(hide) のBasicAux frameとして
同期配送される。workerのadapterはこれをowned cacheへatomicに取り込み、
専用の固定queryだけがそのcacheを読み出す。**queryはLEを呼ばず、AUXイベントもCOMMIT／FORWARDも生成しない。**

- `QUERY_EXPLAIN=25`: payloadは `schema:u32=1` の4 bytesのみ。通常入力role専用で、
  GUI／native GUI／DicUT／native DicUT roleは`E_STATE`。任意の語・AUX index／event・
  ordinal・revision・session外の指定は受け取らない。payload長4以外、schema≠1は`E_REQUEST`。
- `EXPLAIN_REPLY=113`: 要求25への応答として**ちょうど1回**、既存の全存続session SNAPSHOTと
  DONEより前に送る。request ID／session IDは通常どおり要求をechoする。25以外の要求や
  非要求時に113を送ることはない（unsolicited禁止は従来どおり）。
  旧FEは25を送らないため、新workerが113をunsolicited送信することはない。

  ```text
  schema:u32=1, revision_hi:u32, revision_lo:u32, visible:u32, count:u32,
  preedit:text,
  entries[count]: { type:u32, text:text, flags:text }
  ```

  - `text`は既存の `unit_count:u32` + UTF16BE code unit列（NUL終端なし）。
  - `preedit`は当該sessionの現在preedit全文の正確なecho。
  - `visible=0` は `revision_hi=revision_lo=0, count=0` でentriesなし。cacheが空、
    hide済み、未観測、または内部不整合を空状態へ丸めた場合を含む。113自体は正常応答であり、
    「解説なし」をエラーにしない。
  - `visible=1` は focused かつ `revision(u64)!=0, count=1..16`。`revision`はadapterが0を飛ばして単調増加
    させる世代で、FEはこの値だけを表示更新の根拠にする（予測23／112のvisibleやtextで代用しない）。
  - `type`は観測済みの `0`(本文／注記)、`2`(題名)、`3`(例示)、`4`(括弧コメント)だけを許可する。
    それ以外の型を含むcacheはworkerが空状態へ丸め、部分送信しない。
  - `flags`は`text`と**同じUTF-16 unit長**で、各unitは`U+0030`('0')／`U+0031`('1')のみ。
    '1'の連続区間が訂正注目span（例：`拝読いただきたい`）を表す。flagsを本文として解釈しない。
  - 本文は厳密なUTF-16（NULなし、unpaired surrogateなし）。1 entry 4096 units、本文合計
    16384 units、entries 16件、113 payload全体は`WIRE_MAX-16`以内を送信前に検査する。
    これらは**connectorの安全上限**であり、製品仕様の上限ではない。

cacheの由来と寿命（adapter、`src/host/atok_adapter.c`）:

```text
0x87100003 SetData : ni=5+n, ns=2n, ints=[ni, ns, 0x87100003, 0, n, type_0..type_{n-1}]
                     strings[2i]=本文UTF-16, strings[2i+1]=同長flag列
0x87100001 Show    : ni=4, ns=0, ints=[4, 0, 0x87100001, 0]
0x87100002 hide    : ni=4, ns=0, ints=[4, 0, 0x87100002, 0]
```

- SetDataは全entryをstagingで検証してから一度に差し替える（部分適用なし）。SetDataはShowではない。
- Showは直前のSetDataが確立したcacheだけを開く。hide／clear後のShow単独では復活しない。
- hideは冪等で、毎回revisionを進める。focus off・IMM_COMMIT・IMM_PREEDIT_DONE・session destroyでも失効する。
  preedit編集は製品側のclear契機が未観測のため、connectorは失効させない（推測で消さない）。
- malformedな0x87（envelope不一致、型allowlist外、flag長不一致、'0'/'1'以外、本文不正、
  n>16、上限超過）は**全entryを失効させ、adapterは0（unrelated）を返す**。-1にして
  LE hostをfatal終了させない。通常入力・既存の予測／同音語／電子辞典cacheは変更しない。
- `n=0` のSetDataは明示的な空置換として受理する（製品での観測はなく、connector側の仕様）。
  `ns=2n`・`ni=5+n`・`type allowlist`・`flags`同長の検査はn>0と同じ厳格さで行う。

FE実装契約（2026-10-28実装）:

1. 25はKEY pressのDONE後、active・focused・非busy・client生存時だけ1回送る。timer／pollingで
   連投しない。request IDは既存の相関規則を再利用する。
2. 113は要求したrequest／sessionのreply列の先頭でだけ受理する。113欠落、`W_ERROR`、
   DONE非0、113の重複、未知型、余剰byte、trailing dataは**解説機能だけ**を閉じる
   （接続abortや入力停止にしない）。再送（replay）はしない。
3. 表示前に、要求時と完了時のpreedit・caret・feedback・focused・epoch／世代を照合する。
   不一致、DONE成功前、別session、preedit echo不一致は破棄し、直前の表示状態を勝手に変えない。
4. `visible=0`はhide、`visible=1`はrevision比較のうえで表示更新。同一revisionの再受信はno-op。
   `type`→見出し／本文／例示／注記のスタイル対応と、`flags`の'1'runをUTF-16 unit境界で
   下線化する処理はFEの責務。surrogate pairを分断しない。FEがATOK markupや電子辞典targetを
   捏造してはならない。
5. 113のentryをCOMMIT候補・予測候補・電子辞典の本文として流用しない。workerはcacheから
   COMMIT／FORWARDを生成せず、FEも113を根拠に文字列を確定しない。解説表示のON/OFF・遅延は
   LEの0x87発送自体が決めるため、FEの同音語用例settingsを流用しない。
6. 旧workerは25を`E_REQUEST`で拒否する。FEは解説だけを無効化して通常入力を継続する。

### 校正対象spanの電子辞典cache参照（26／114、schema 1/2）

- `QUERY_CURRENT_SPAN_CACHE=26` の通常要求はschema 2の8 bytes（capability bit 0）で、通常入力role専用。
  schema 1（4 bytes）は従来形式としてworkerで扱い、schema 2 payloadは4 bytes
  (`schema=2`, flags既定値0)、または8 bytes
  (`schema=2, capability_flags:u32`)。bit 0は入力隔離通知115を受け取るopt-inで、
  他bitは`E_REQUEST`。4-byte形式およびflags=0は115にopt-inしない。
  schema 2要求は校正spanの通常機能であり、115通知のcapability opt-inとは独立している。
  transaction後も入力状態を証明できない場合は、4-byte flags=0を含め常に対象sessionを隔離する。
  bit 0をopt-inした8-byte要求の場合だけ、115(reason=1)をERROR/DONEより先に通知する。114は送らない。
  入力復元を検証できた局所失敗は`E_STATE`で後続KEYを許可し、隔離しない。別sessionは継続する。
  ただし、`E_STATE`というerror codeだけから隔離の有無や復元可否を判定することはできない。
  115を受け取らないclientは、別の状態根拠なしに「隔離されていない」と推測してはならない。
  output sticky自体は結果を失敗させるが、入力未証明を隠さないよう独立検証する。
  直前の成功したKEY transaction内に、電子辞典metadata・本文・SHOWの全てが有効形式で
  到着した場合だけ1回使用できる。同じsessionの読み取り専用GET_DETAIL／QUERY_EXPLAIN／STATEは
  grantを保持する。有効形式の26要求自身も保持対象だが、schema／payload形状不正の26は
  他の不正要求と同様にgrantを失効させる。その他の要求（この3種と有効な26以外）、
  別session、preedit変更／DONE／COMMIT、focus離脱、hide、cache revision／選択辞典の変更で
  失効する。検索・選択・ensure・AUX再送は行わない。
- 対象はfocused、候補一覧なし、page/ordinal/totalが0、preeditが2 UTF-16 unit以上で、
  先頭に1 unit以上のreverse feedbackがあり、その直後から末尾までunderline feedbackが続く形。
  feedback境界とUTF-16 surrogate
  pairを検査し、辞典通知のlookup prefixがpreedit先頭に一致することを要求する。
- 未接続のhost captureは、prefixが空の場合に限り、非空headingがreverse span内のpreedit先頭に一致することを代わりに要求する。schema1の114は従来どおり非空prefixを要求する。
- 現在選択中のraw-enabled辞典1件だけを返す。公開IDは設定順のpath identityへ結び付け、
  LEのraw selected indexをそのまま公開IDにしない。表示名が空の場合は固定read-only DRT header
  の正式name fieldを復元する。
- `CURRENT_SPAN_CACHE_REPLY=114`: `schema:u32=1, title:text, count:u32=1,
  id:text, name:text, body:text, resource_count:u32, resources[]`。titleはreverse feedback範囲の
  preedit echo、IDは `electronic:N`。問い合わせはcacheの読み取りのみで、LE／辞書状態を変更しない。
- schema 2 transactionは複数辞典の選択・復元とowned result、本文が参照する既知資源の収集を扱い、worker dispatchに接続済み。
  表示用IDは`span-only:N`名前空間で、通常q19/link用`electronic:N`およびpublished identityとは別物。
  内部resultは表示用IDとowned path bindingを保持するが、製品path・原文をwireへ出さない。
  `span-only:N`はその応答内の表示位置を表すだけで、取得対象集合が変われば同じpathでも番号が変わり得る。
  初回spanでも設定順、未設定は決定的path順で取得する。capture時は重複pathをdedupし、その後transactionの
  provider set gateで曖昧なpath解決を拒否する。link要求へ表示用IDを渡しても
   q19 identityとして認可されない。既存schema1の114 rendererはこのresultを拒否する。
   現行FEはtype 26をschema 2で要求しschema 2の114 rendererを使う。schema1の単一entry・資源取得経路は維持する。
  schema1形式の`resource_count=0`では未取得と資源なしを区別できないため、schema2では資源状態を明示する。
- **schema2 114 renderer契約（FE接続済み）**: 専用rendererは
  `schema=2, title:text, selected_index:u32, entry_count:u32, entries[]` を出力する。
  各entryは `id:text, name:text, body:text, resource_state:u32,
  resource_count:u32, omitted_count:u32, resources[]` の順。IDは応答内位置の
  `span-only:0..9`。resource stateは`NOT_FETCHED=0`、`COMPLETE=1`、`PARTIAL=2`。
  `NOT_FETCHED`はcount/omittedとも0、`COMPLETE`は少なくとも1 itemかつomitted=0、
  `PARTIAL`はomitted>0を表す。`resource_count`は後続item数と一致する。
  `selected_index`は捕捉時の選択pathとowned entry pathの一致で決める。対応がない／曖昧なら
  renderer向けresultを成功扱いにせず、raw LE slotやselected indexから推測しない。
  IDの位置・一意性、非空の厳密UTF-16 title/name/body、owned path binding、
  resource blobと音声宣言/stagingの対応、`selected_index < entry_count`、payload容量と`WIRE_MAX-16`
  を全て事前検査する。拒否時はpayloadを部分出力せず、出力長も更新しない。
  owned pathは内部bindingに限り、wireには含めない。schema1 rendererと通常の114経路は不変。
  `NOT_FETCHED`は資源未取得を示し、空資源の確認済み状態とは区別する。
- 辞典資源は本文に現れる既知の埋め込み参照を、既存の固定rawdic read-only経路で取得する。
  type 4 BASE key 0を毎回のAUX要求に含め、現在選択中の辞典pathだけを認可する。1要求はBASEを
  含め最大8 key（BASE以外は最大7 key）。decode LIMIT時はkey単位へ分割して再試行する。
  AUX発行回数上限64は一entry／一batchではなく、transaction内の全entry・画像・音声で共有する。
  画像・音声を含む各entryのresource blob予算は96 KiBで、entry間では借用しない。
  音声dataは宣言blobと別stagingに保持し、1 item最大4 MiB、transaction合計最大8 MiB。
  これらの上限超過、decode LIMITの単独key、未対応形式・空データ・本文との形式不一致は
  当該entryのomittedへ計上し、`PARTIAL`として他entryを維持する。BASEを含むAUX応答の破損、
  scope／状態検証失敗、入力identity変化、COMMIT/FORWARD観測などtransaction全体の異常では114を出さない。
  各resource itemはschema 2の108/109と同形式。画像type3は非空dataの対応形式のみinlineにし、
  音声type3 format16/17は空dataの宣言だけを114に載せる。
  scopeはQUERY_CURRENT_SPAN_CACHE処理中だけ有効で、既存の通常辞典要求の認可は維持する。
- 送信順序は、全114 payloadのrender検証完了後、宣言対象の音声を`AUDIO_CHUNK=111`ですべて送信し、
  全送信成功後に114を送る。途中の111 transport失敗では`E_ENGINE`扱いとし、部分111がすでに
  届いていても114は送らない。FEはDONE(error)等で未完了assemblyを破棄し、表示へattachしない。
- `span-only:N`は応答内の表示・音声相関専用IDであり、辞典リンク／検索sourceの認可には使わない。
  q19の`electronic:N` identity認可とリンク経路は変更しない。schema 2のFE decoderと校正span表示は
  通常経路で利用する。
- schema／payload形状不正は`E_REQUEST`、role・freshness・状態不整合は`E_STATE`。
  旧workerはtype 26を`E_REQUEST`で拒否する。type 26を送らないclientに114は送らない。
- 識別済み電子辞典本文通知のmalformed／欠落は辞典本文・見出し・prefix cacheだけを失効し、
  callbackをhandledとして通常入力を続ける。辞典cache-only queryのgrantは成立しない。
  未知命令、callback構造破損、必須入力通知の失敗は従来どおりfatal境界を維持する。

### 校正対象語からの辞典リンク参照（27／116、schema 1/2、root lease）

- `QUERY_SPAN_LINK=27` は表示検索21とは別type。要求payloadは
  `schema:u32=1, origin_request:u32, root_source_index:u32, word_units:u32, word_utf16be[]`。
  `origin_request`は起点となったtype 22または26のrequest ID。type 27自体は新しい通常wire request IDを使い、
  envelope IDと起点IDを混同しない。
- schema 1はtype 22／26 rootからの一段参照を表す。type 22 rootではsource index 0を指定する。
  `root_source_index` 0..9はq26の応答内の
  source表示位置であり、選択sourceに限定されず非選択sourceも指定できる。これは辞典の認可情報でもpathでもない。
  数値以外のsource namespace、`span-only:N`など別source種別はこのcodecでは表現しない。
  schema 1 rootでの要求は旧形式互換であり、復元失敗等の入力未証明時も隔離せず`E_STATE`で局所拒否する。
  この場合、以降の通常入力継続を保証しない。schema 1による連鎖は未対応。
- 要求schema 2（同一root起点の連鎖）: payloadは
  `schema:u32=2, origin_request:u32, root_source_index:u32, chain_count:u32(2..4),
  (word_units:u32 1..256, word_utf16be[])*chain_count`。各語はschema 1と同一の文字policyを検査される。
  schema 2の要求処理はworkerに接続済みであり、`chain_count` が0・1・5以上、
  語の欠落・切詰め・余分byte・不正文字をdecode段で拒否しLE操作を行わないこと、hop深さ上限4
  （`HOST_SPAN_LINK_MAX_HOP_DEPTH`）はcodec／host側の実装済み範囲である。
  q22／26 rootを起点にhop iの語をhop i−1の本文anchorとして現LE表示上で検証し、
  116の`word`に最終語をechoして最終ページの情報を返す。中間ページの資源・音声は送らない。
  LE出力を観測した後は、表示を戻す操作を含む追加LE操作を一切行わない。出力が観測されない失敗時に限り、
  安全性を確認できる方法でrootへの復元を試みる。復元が証明できない場合は対象sessionを隔離する。
  FEは隔離sessionへ自動Escapeを送らない。
- 語はUTF-16BEの1〜256コードユニットとし、正しいサロゲートペアに限る。NUL、
  U+0001〜U+001F、U+007F、およびASCII文字 `\ / * ? " < > |` は拒否し、それ以外のユニットは許可する。
  ASCIIコロンは、語頭が完全一致の`分類:`であり、その後に1ユニット以上の文字が続き、
  かつ語中に追加のコロンが含まれない場合にのみ許可する。これにより、本文中に実在する分類リンク
  （例：`分類:地名`）を辿れる。任意の `a:b`、`分類:`、`分類:a:b` は拒否する。
  したがって、U+0020（スペース）、
  U+0080..U+009F、`; & %`等は現実装で許可される。これはhost/visible-word契約と同一との主張ではなく、
  C／C++ codecが共有する明示的なpolicyである。不正surrogate、payloadの切詰め・余分なbyte、
  固定schema以外も拒否する。
- `SPAN_LINK_REPLY=116` はtype 27への応答のみ。payloadは
  `schema:u32(1|2), origin_request:u32, root_source_index:u32, result:u32(0|1), word:text,
  id:text, name:text, body:text[, resource_count:u32, resources[]]`。
  `origin_request`は元のtype 26 IDをechoし、envelope request IDはtype 27要求の相関IDとして独立に照合する。
  type 27のenvelope request IDとorigin IDの一致は拒否する（ID再利用による起点／今回要求の混同防止）。
  source indexとwordも要求echoに一致する。
  miss(result=0)はid/name/bodyが全て空で、hit(result=1)は全て非空、IDは`electronic:0..9`。
  wordは1..256 UTF-16 unitsで、要求と同じ文字policyを適用する。schema 2のresource列は108／109の
  辞典応答と同じkey／format／blob／frame上限検査を受ける（114 schema 2のresource-state／BASE必須条件は
  適用しない）。余分なbyte・切れたfield・不正UTF-16・部分identityは拒否する。
  `root_source_index`は応答内の表示位置であり、認可・辞典選択・pathとして使用しない。
  type 21のwire契約・検索動作は変更しない。
- worker dispatchはq22／q26で公開されたrootから指定source位置への取得に接続済み。
  q22 rootは通知能力を持つsessionに限ってpublishし、q22要求4-byte schema 1は従来互換として
  局所`E_STATE`で拒否し、隔離・復元を行わない。
  FEはviewerからのページ適用ack（表示identity、page token、revision、対象語）を照合し、
  ack済みの可視ページだけをtype 27のsourceとして受け付ける。連鎖はroot source indexを維持して
  語列をschema 2で再生する（最大4語）。ackのない旧viewerでは一段目とrootページの再クリックまでで、
  連鎖は拒否される。ページ台帳上限は16件で、同一IDタブの置換は旧tokenを退役させる。
  FEは校正span cache queryにschema 2（8 byte、capability flags bit 0）を通常機能として送る。
  4-byte schema 2（flags=0）は通知能力なしであり、q22 rootの公開対象にはならない。
  schema 2の表示・span link連鎖は通常の詳細表示操作に接続される。
  type 27を送らないclientに116は送らない。旧workerはtype 26／27を`E_REQUEST`で拒否する。
   FEは詳細機能だけを失敗扱いとし、通常入力を継続する。失敗後に自動Escapeを送らない。
- 起点rootはq26で公開されたentryであり、type 27の`root_source_index`でq26の応答における表示source位置を指定する。
  q26の表示順indexと取得元sourceは同一であるとは限らず、type 27は公開済みrootとsourceのowned path対応を使う。
  非選択sourceへの参照と、viewer適用を確認した同一root内の連鎖処理は対応済み。リンク先を新たなrootとする連鎖、
  過去ページの再開は未実装。連鎖処理ではlink先の辞典資源を
  出力前にstageし、出力が始まった後は復元を含むLE操作を行わない。
- **同一q26 rootに対する複数回のtype 27（lease基盤、隔離実LEで限定確認）**: q26 schema2の成功によりrootが公開されると、
  workerはそのrootにsession内で1件のleaseを取得する。leaseはwireに現れないworker内部の所有ハンドルであり、
  クライアントはハンドル、nonce、captureを受け取らない。rootごとに所有者は1つで、同じrootに2件目のleaseを
  取得できない。別sessionや旧generation・旧nonceのハンドルは、より新しいrootを失効させたり所有権を
  取り戻したりできない。
  leaseが有効な間は、同じ`origin_request`（q26のrequest ID）に対しsource index・wordを指定するtype 27を
  複数回送れる。各回でsource位置や語を変えてよいが、要求は新しいenvelope request IDを使い、
  q26 IDをenvelopeへ流用しない。
   one-shot rootを前提とした「2回目は必ず`E_STATE`」という旧記述は現契約ではない。失効済み・未取得のlease、
   非anchor語、stale role／入力状態、起点と一致しないoriginは`E_STATE`として拒否する。
- 2026-11-18の隔離実LE試験では、同一q26 rootに対するtype 27を連続2回実行する2試行が成功した。各回116は1件、
  DONE 0、ERRORなし、type27に伴う111なしで、type27後snapshotはq26直後と一致し、続くSPACEも成功した。
  試行L01はsource 2「笛[3]」→source 2「適[3]」、L02はsource 2「笛[3]」→source 1「敵」。
  fresh storeでの隔離CLI実LE結果であり、worker SHA-256は
  `b339ec1d1986b7579e168f208142a97974798cba7573bdaa342fa6bbc49e6442`。
  これは同一q26 rootから2回取得した結果で、二段以上のリンク先を起点にさらにたどる連鎖リンクとは異なる。
  sequence／lease内部値、安全設定の独立測定、type27音声、実LE失敗系、実GUIは未確認。今回store操作差分は記録していない。
  詳細証跡: `/tmp/opencode/spanlink-lease-r5-20261118/evidence/FINDINGS.md` と `r5-summary.json`。
- **schema 2 二語連鎖（R7、実LE一試行）**: `/tmp/opencode/spanlink-chain-r7-20261118/evidence/r7-summary.json`
  を根拠とする。q26 request 15でselected index 0のrootを公開し、非選択source 2を指定したschema 2要求1回に
  「的[4]→的[2]」の2語を含めた。116は1件でschema 2、result=1、最終語「的[2]」、資源7件、DONE 0、
  ERRORなし。q26後と連鎖後のsnapshotは一致し、続くSPACEもDONE 0、115なし、ERRORなしで成功した。
  ただし実LEでの二段以上のリンク先を起点とするchain replayの実証はこの一試行に限る。
  worker SHA-256は `4f1dbdb4d09cbe0fe424cd4a7977b8d30a981c9d4b889213f5a127a3273e3a59`。
  networkなし、rootfs read-only、capability全削除、no-new-privileges、UID/GID 1000、製品runtime読取専用、
  fresh store、実home・GUI不使用はrunner設定記録であり独立測定ではない。store_changed_count=3。
  実GUI、実LE失敗系、type 27音声111は未確認。R6は同一rootへの別々の一段要求2回であり、
  二段連鎖成功ではない。FE page ledgerは対象外。
- 各type 27はLE操作の前にlease全体を再検証する。sessionの生存、publish generation／nonce／所有者の一致、
  rootのowned path対応と、raw有効辞典path集合の重複なし完全一致、publish時のverified metadata／body
  revision、表示hash、入力identity、未使用のKEY grant、output sequenceの不変と非overflow、空prefixの
  正常化規則を確認する。成功した復元の後のみverified revisionを更新する。
  nonceはhostがpublish時に採番する単調カウンターであり、client入力でもwire値でもない。publish時点の世代の
  同一性のみを束縛し、q26のrender／音声／114送信が実際に成功したことまでは証明しない。この点は既存publish
  tokenがcallerの自己申告である制約と同じで、leaseを認証機構として扱わない。
- 同一rootから複数回取得しても、BasicAuxのsequenceを再利用しない。search／restoreで消費したsequenceの
  最大値をrootとcaptureへ引き継ぎ、後続captureはそれより大きい値だけを使う。one-shot captureが
  leaseのsequence履歴を継承する場合も同じで、古いsequenceのcaptureを受理しない。
- 失効条件: 受理されたq26 schema2要求はLE操作の前に旧leaseを解放し旧rootを失効させる。q26失敗・入力未証明の
  隔離経路でも解放する。有効なKEYと`FOCUS=0`はleaseを解放し、DESTROY（session破棄）はlease解放とroot失効の
  両方を行う。outputの観測、output sequenceの変化・overflow、該当rootのgeneration／nonce／所有者の不一致、
  revision・表示・path・prefixのずれでも失効する。古い世代の失効はその世代だけに限定する。
- 現行の一段およびschema 2連鎖取得では、116は検索・必要なroot復元の成功後にだけ送る。LE出力を観測した後は
  復元を含む追加LE操作をせず、116を送らない。出力が観測されない失敗時のみ安全なroot復元を試み、
  復元を証明できなければ対象sessionを隔離する。type 27自体は115通知capabilityを持たないため、
  この隔離は追加通知を伴わない。115通知はschema2 type26のcapability opt-inがあるsessionだけに送る。
  隔離後の正確なEscape KEYによる手動復旧自体にcapability opt-inは不要であり、復旧成功時のreason 2通知だけが
  capabilityに従う。FEが`E_STATE`だけを根拠に自動Escapeを送る動作はない。
- host側のone-shot capture API（`host_span_link_capture_root`）はwireにもworkerのtype 27経路にも公開しない。
  workerはleaseのacquire／revalidate／capture／releaseとローカルなclearだけを使い、既存capture APIを直接呼ばない。
  workerは機能検出のためweak symbolの存在だけを確認する。ハンドルのclearはローカル破棄だけで所有権を
  解放せず、解放にはsession／generation／nonce／所有者が一致するreleaseを使う。host内部でone-shot captureを
  使った場合はrootを消費し、そのcaptureは次のpublishまでだけ有効で、以後のlease再検証は成功しない。
  clientが指定できるのはq26 originのrequest ID、source表示位置、語だけである。
  type 21のwire契約・検索動作は変更しない。
- 非祖先branch `bee3140`ではtype 27を`W_OPEN_DICTIONARY_LINK`として使用していた。今回のtype 27とは
  payload形式が異なり、双方のstrict parserは相手側payloadを拒否する。異なるbranch間でworker/clientを
  混在させないこと。type 21は変更しない。
- 要求中でないtype 116は局所的に破棄し、入力IPC接続は落とさない。reply handlerは
  `spanLinkReplyMatches`でrequest ID、session、origin、source index、wordを必ず照合する。
  codecはoriginが現在のleaseに属するかを証明できないため、worker側で直近に受理したq26 schema2のrootと
  leaseのgeneration／nonce／所有者を照合する。この照合と、上記のLE操作前再検証は別の検査である。

### 2026-10-24 追加: 音声の分割応答

`AUDIO_CHUNK=111`は既存19／21／22の辞典取得に付随する応答で、新しい任意資源要求は公開しない。payloadは `schema:u32=1, dictionary_id:text, resource_key:u32, format:u32, total_bytes:u32, offset:u32, chunk_bytes:u32, data[chunk_bytes]`。formatは16（WAV）／17（MP3）のみ、totalは1〜4194304、chunkは1〜65536。offset0から連続し、欠落・重複・逆順・format／total変更・上限超過は拒否する。受信要求全体の音声合計は最大8MiBとする。通常frame上限1MiBと画像の既存上限は変更しない。

辞典entryの対応するtype3資源はformat16／17・data長0の宣言とし、111をそのentry応答より前に送り、FEは同じrequest／session／辞典ID／keyに結び付けて再構成する。DONE成功・現在の入力identity一致・全chunk完了までは表示しない。失敗・stale・hideでは未完成データを破棄する。データは明示クリック再生用で、自動再生は行わない。

### 2026-10-24 追加: 候補ページのない現在変換語の明示取得

- `QUERY_CURRENT_SPAN=22`: legacy payloadは4-byte `schema:u32=1`。現行要求は8-byte
  `schema:u32=2, capability_flags:u32`（bit 0のみ許可）で、隔離通知能力を明示する。
  通知能力のないsessionにはrootを公開しない。4-byte schema 1は互換受理後、局所`E_STATE`で拒否し、
  sessionを隔離せずLE照会・復元もしない。通常入力の継続は別途保証されない。
  任意の語・AUX index／event・候補番号は受け取らず、既存17〜21の候補page認可とは別操作とする。
- 対象はfocused、lookup非表示、total／ordinal／page_count／page_ordinal／page_startすべて0、preedit非空、全UTF-16単位のfeedbackがreverseのみ（1）の状態。FEはManual／Automatic設定のEndだけで要求し、raw・mixed decoration・不整合・設定無効では発行しない。workerも独立に対象条件を検査する。
- workerが固定BasicAux evt14を発行してLEの現在spanを照会する。COMMIT／FORWARDを抑止し入力状態不変を確認する。今回の要求で得た電子辞典見出しが現在preedit全文と一致し、metadata／body revisionが新しく、session／入力世代が一致した場合だけ返す。dedupは同一状態として以前に検証したcacheのみ再利用でき、それ以外は空応答または局所エラーとし古い本文を出さない。曖昧な複数文節は全文一致を確認できなければ表示しない。
- `CURRENT_SPAN_REPLY=110`: `schema:u32=1, headword:text, entry_count:u32, entries[entry_count]`。entryは108 schema2と同じ `id:text,name:text,body:text,resource_count:u32,resources[]`、上限・検証・辞典順序・読取専用資源取得の規則も同じ。見出しは現在preedit全文の正確なechoであり、候補番号は含めない。本文なしはentry_count=0。通常のSNAPSHOT／DONEを伴う。
- FEは8-byte schema 2／flags bit 0で要求し、要求時のpreedit／feedback／世代と完了時を照合し、DONE成功前・古い応答で表示しない。viewerのidentityは明示的なspan種別とordinal0を使い、候補pageのordinal1以上と混同しない。既存page snapshotの番号や候補を捏造せず、snapshot schema2の候補別flagsへpage0用bitを追加しない。
- これは状態作用を伴う取得であり、GET_DETAILのreadonly cache要求を拡張するものではない。GUI／DicUT roleは拒否する。製品storeや入力状態を変更して検索成功に見せることはしない。

全整数は32bit unsigned big-endian。メッセージは次の順序。

| field | bytes | 意味 |
|---|---:|---|
| length | 4 | **このfieldを除く**frame全体のbytes。16〜1048576 |
| version | 4 | 3のみ |
| type | 4 | 下表 |
| request ID | 4 | 0禁止。clientは未完了IDを再利用しない |
| session ID | 4 | clientが指定する非zero整数。STOPだけ0 |
| payload | length−16 | type依存。余剰bytes不可 |

clientは1要求を送り、DONEまでreplyを読み切ってから次を送る。
workerはIDの履歴・重複を管理しない。各replyは原因request IDをechoする。
callbackが別sessionに通知した場合も、session IDは**通知元**のまま。
fragmentation／複数frameのcoalescingは受信loopで扱う。

## client → worker

| type | 名前 | payload |
|---:|---|---|
| 1 | CREATE | 空。指定IDのsessionを作成、まだ非focus |
| 2 | FOCUS | focused: 0/1 |
| 3 | KEY | keyCode, keyChar, modifiers |
| 4 | LOOKUP | action, global ordinal |
| 5 | DESTROY | 空 |
| 6 | STATE | 空。状態snapshotを要求 |
| 7 | STOP | 空、session=0。reply後に明示的lifecycleを終了 |
| 10 | CREATE_GUI | 空。明示的GUI roleを作成。opt-inとworker起動時のfresh tmpfs attestationが必要 |
| 11 | NATIVE_SAVE | GUI role専用のnative PropertyAux Save/Finish payload転送。別opt-in・fresh attestation・空preeditが必要 |
| 12 | CREATE_DICUT | 空。専用opt-in・fresh tmpfs attestation付きDicUT roleを作成 |
| 13 | DICUT_INITIAL | DicUT roleのindex 5 AUX GetValues中継。名称に反して読み取り専用の保証ではない |
| 14 | DICUT_SET | DicUT roleのindex 5 AUX SetValues中継 |
| 15 | CREATE_NATIVE_GUI | インストール済みnative store設定roleを作成。worker起動時の専用argv指定が必要（下記） |
| 16 | CREATE_NATIVE_DICUT | インストール済みnative store辞書roleを作成。worker起動時の専用argv指定が必要（下記） |
| 17 | GET_DETAIL | 通常role専用、`schema:u32=2`（schema 1も互換受理）。表示中の選択候補に対応する同音語用例cacheを読み取る。LE呼出し・設定書込みなし |
| 18 | ENSURE_DETAIL | 通常role専用、`schema:u32=1, expected_ordinal:u32`。選択一致を検査して固定の用例表示準備イベントを送る。本文取得17とは別の状態操作 |
| 19 | QUERY_DICTIONARIES | 通常role専用、`schema:u32=1/2, expected_ordinal:u32`。選択一致を検査して電子辞典本文を取得。schema2は本文が参照する書式・埋め込み資源も添付 |
| 20 | QUERY_DICTIONARY_AVAILABILITY | 通常role専用、`schema:u32=1, expected_ordinal:u32`。現在pageの電子辞典availabilityを固定BasicAuxで更新し、SNAPSHOT metadataへ反映。本文取得なし |
| 21 | SEARCH_DICTIONARY | 通常role専用、`schema:u32=1/2, expected_ordinal:u32, source_dictionary_id:text, word:text`。viewerの認証済みクリック限定の辞典内検索。応答109。検索語中のASCIIコロンは、語頭が完全一致の`分類:`であり、後続が非空で、語中に追加のコロンがない場合にのみ許可される |
| 22 | QUERY_CURRENT_SPAN | 通常role専用。4-byte `schema:u32=1` はlegacy互換として局所`E_STATE`（隔離なし）。8-byte `schema:u32=2, capability_flags:u32`（bit 0のみ）は通知能力opt-inで候補pageのない現在変換語を取得。応答110 |
| 23 | QUERY_PREDICTION | 通常role専用、`schema:u32=2` のみ。省入力・校正候補集合を既存cacheから広告。schema 1は拒否。応答112 |
| 24 | SELECT_PREDICTION | 通常role専用、`schema:u32=2, revision_hi:u32, revision_lo:u32, index:u32`。広告済み候補集合の明示選択 |
| 25 | QUERY_EXPLAIN | 通常role専用、`schema:u32=1` のみ。adapterが保持する校正解説cacheを読み取る。LE呼出し・AUX送信・COMMIT生成なし |
| 26 | QUERY_CURRENT_SPAN_CACHE | 通常role専用。現行FEはschema 2の8 byte（capability bit 0）で要求。schema 1／2の4 byte形式も互換受理。schema 2は校正対象spanの辞典選択・本文取得・LE表示復元と114 schema 2を伴う。入力未証明時はsessionを隔離し得る |
| 27 | QUERY_SPAN_LINK | 通常role専用、`schema:u32=1/2`。type 26で公開されたrootから指定source位置の辞典リンクを取得。schema 2は同一root起点の最大4語chain。応答116 |

FOCUS=1で以前のsessionをunfocusし、対象をfocus、初回だけTriggerOn、BasicAux
所有を再登録する。同一対象の重複FOCUS=1はno-op。FOCUS=0／hideは取消しではない。

KEYは **IIIMFのkeyCode/keyChar**。keyCodeにX11 keysymをそのまま入れない。
検証済み例：英字 `keyCode='A', keyChar='a'`、Space `(32,32)`、Enter `(10,10)`、
Up `(0x26,0xff52)`、Esc `(27,0xff1b)`。Fcitx/XKBとの汎用変換はまだ未実装。
v1はkeyCode／keyChar／modifiersを0〜65535に制限し、keyCharのsurrogateを拒否。
modifier bit意味や全キーの互換性を確認したわけではない。KEYはfocusが必要。

LOOKUP action: 1=選択＋確定、2=選択、4=次候補、5=前候補、6=次ページ、7=前ページ。
1/2は通算1-based ordinal（1〜現在total）、4〜7はordinal=0。
focus・lookup show・取得済みpageが必要。cacheだけの非表示候補は操作不可。

## worker → client

| type | 名前 | payload |
|---:|---|---|
| 101 | SNAPSHOT | 下記 |
| 102 | COMMIT | text。**実際のLE commitのみ** |
| 103 | FORWARD | keyCode, keyChar, modifiers |
| 104 | ERROR | error code |
| 105 | DONE | error code。0=成功。reply列の終了 |
| 106 | AUX_REPLY | PropertyAux／DicUT bridgeのAUX Get応答。下記 |
| 107 | DETAIL_REPLY | GET_DETAILだけへの構造化した応答。下記 |
| 108 | DICTIONARIES_REPLY | QUERY_DICTIONARIESだけへの構造化応答。下記 |
| 109 | DICTIONARY_SEARCH_REPLY | SEARCH_DICTIONARYだけへの応答。schema 1／2 |
| 110 | CURRENT_SPAN_REPLY | QUERY_CURRENT_SPANだけへの応答。上記 |
| 111 | AUDIO_CHUNK | 辞典応答に付随する音声の分割転送。上記 |
| 112 | PREDICTION_REPLY | QUERY_PREDICTIONだけへの候補集合応答。schema 2 |
| 113 | EXPLAIN_REPLY | QUERY_EXPLAINだけへの構造化応答。上記schema 1 |
| 114 | CURRENT_SPAN_CACHE_REPLY | QUERY_CURRENT_SPAN_CACHEだけへの応答。schema 1は選択中辞典1件のテキスト、schema 2は校正対象spanの複数辞典entry・資源状態・埋め込み資源・音声宣言を含む。上記 |
| 115 | INPUT_QUARANTINED | schema2 type26の明示capabilityに従う、入力隔離／Escape復旧の個人情報なし通知 |
| 116 | SPAN_LINK_REPLY | QUERY_SPAN_LINKだけへの応答。schema 1／2。上記 |

115 payloadは `schema:u32=1, reason:u32`（reason 1=入力隔離開始、2=Esc復旧成功）。
schema2 type26のflag opt-inがある場合に限り、reason 1は同一要求のERROR/DONEより先に送る。q27で発生した隔離も同じq26 capabilityに従い、q27のERROR/DONEより先に送る。
隔離後のreason 2は、同一sessionからの正確なEsc KEY `(27,0xff1b,0)` による復旧成功通知である。
Escによる復旧処理は通知capabilityを要しないが、reason 2の送信はそのcapabilityを保持するsessionに限る。
任意KEYへの通知や、別sessionの要求への通知は行わない。
quarantineを伴うERROR応答にはsnapshotを続けず、`115→ERROR→DONE`を維持する。
復旧Escが失敗条件を満たさない場合は隔離を維持し、現状では通常の成功応答となるため、
このworker通知だけを根拠にUIで復旧成功と表示してはならない。安全な失敗通知・UI表現は
現行FEはschema 2の8-byte capability bit 0 opt-in queryを送信する。隔離状態はstatus areaに表示し、Escape手動復旧成功通知で更新する。
正確なEsc KEYによる手動復旧は、通知capabilityの有無にかかわらず受け付ける。復旧成功時のreason 2通知のみ、
同一sessionが通知capabilityを保持している場合に送る。復旧してもcapabilityはsession単位で保持し、DESTROY時に消去する。
4-byte schema 2だけを実装した旧workerは通常FEの8-byte q26要求を`E_REQUEST`で拒否する可能性がある。
その場合FEはschema2 q26 featureだけを失敗として通常入力を継続し、4-byte要求へfallbackしない。旧workerでq27が
未対応の場合もq27の辞典リンク機能だけが拒否される。通知は要求IDと非zero source sessionを検証し、request sessionと異なる
source sessionは通知に保持する。厳密な2整数payload以外は通知単体を破棄して
ERROR／SNAPSHOT／DONE処理を継続する。
入力隔離はtype 26の入力未証明またはtype 27の復元未証明で発生し得る。schema 2のcapability flagsは
隔離開始通知115の送信可否だけを制御する。複数辞典selectはschema 2要求で行う。

  schema2 type26 dispatchでは、hostの選択／復元後の可視入力状態が検証できた`SELECT_FAILED`は局所的な`E_STATE`として扱い、隔離せず通常KEYを継続できる。`RESTORE_FAILED`と入力証明済みの組合せは現行host検証経路では到達不能であり、選択path不一致等で証明できない場合は`INPUT_UNPROVEN`としてsessionを隔離する。これはLE内部状態の完全証明ではなく、adapterが観測できる状態の比較である。通常FEはschema 2の8 byte payloadでbit 0をopt-inし、利用者に「ATOK: 入力を保護中 — Escapeで手動復旧」状態をstatus areaへ表示する。実GUIでの表示は未確認。
この節の分類はworker内部の契約であり、クライアントに返る`E_STATE`単独では局所失敗とsession隔離を見分けられない。115通知は8 byte payloadの`capability_flags` bit 0を明示した場合だけ有効であり、schema 2の4 byte形式・flags=0はopt-inしない。q26でこのcapabilityを受け入れたsessionでは、後続type 27の入力未証明隔離にも115(reason=1)を送る。FEはsessionごとに交渉状態を保持し、能力交渉のないq27 noticeを受け入れない。通知状態はsession IDへ結び付け、focus解除では表示だけを外し同一session再focus時に再表示する。別sessionまたは別session由来の通知では状態を変更しない。通常FEは状態表示を保ち、Escapeを自動送信しない。利用者が同じ入力sessionでEscapeを押し、復旧成功reason=2を受信した場合は隔離状態をクリアしてstatus actionを取り除く。出力観測によるtype 27の`E_STATE`は隔離を行わず入力を保持する。

成功時はLE呼出し中のCOMMIT／FORWARDを順序通り送った後、全存続sessionの
SNAPSHOT、最後にDONE。snapshotはトランザクション後の状態で、途中のpreeditや
show/hide遷移全てを送るものではない。STATEでも全sessionのsnapshotを送る。
DESTROYした対象のsnapshotは送らず、成功DONEを受けたclientが状態を消す。
STOPはsnapshotなし。DONEは**終了処理の成功保証ではない**。

text: `unit_count:u32` に続き、その数のUTF16BE code unit（2 bytes/unit）。
NUL終端・BOMなし、最大32768単位。wireはUTF16、サンプルPythonは受信時に
strict decodeし、表示はUnicode。caret等のoffsetもUTF16単位。

SNAPSHOT: 次の8整数、preedit text、`page_count`件のcandidate text。

```text
focused, visible, total, global_ordinal,
page_count, page_ordinal, page_start, caret,
preedit, candidates[page_count], feedback_count, feedback[feedback_count], comments[page_count]
```

page_startは最初の候補の0-based index。候補iの通算ordinalはpage_start+i+1。
page_countは0〜9。hide後にも候補cacheが残り得るが、選択UIを表示してはいけない。
feedback_countはpreeditのUTF16単位数と一致。各feedbackはu32のdecoration bit:
1=reverse（Fcitx HighLight）、2=underline。surrogate pairは同じ属性であること。
preedit差分と属性差分を同時に再構築し、借用pointerをwireへ送らない。
commentsは候補と同順のtext。現BasicAux形式のstring_values[9+i]を対応付ける。
空コメントは表示しない。末尾string_values[18]、RGB属性／annotation、status、
conversion on/off、他AUXは未export。コメントも各32768 UTF16単位以内。
同音語のBasicAux `0x88100003` は可変形式で保持する。整数列は
`[5+2*T, T+Σnᵢ, 0x88100003, 0, T, n₀..nₜ₋₁, ID₀..IDₜ₋₁]`、
文字列列は各項目順に `[単語ᵢ, 行ᵢ₀..行ᵢₙ₋₁]` を連結する。`nᵢ` は0以上で、
項目ごとの行数に固定上限があるとは扱わない。`T=0` は有効なcache clear通知。
hostの保持語数は現在のlocal配列容量9であり、製品側の上限を意味しない。
各語の本文は非空行を順序どおり改行結合し、個々の長さと結合後（改行を含む）は
32768 UTF-16単位以内。同音語の意味＋改行＋用例はGET_DETAIL／別窓専用であり、commentsには載せない。
本来のpage候補注釈は用例の表示状態・別窓の有効無効に関係なく保持し、空注釈を用例で補完しない。
ページ移動中は用例cacheを保持し、GET_DETAILで選択候補との完全一致を検査する。
明示hide、commit、preedit完了、focus離脱、session破棄で用例cacheを破棄する。
識別済みの `0x88100003` 通知でenvelope／文字列shape／上限が不正な場合は、部分適用せず旧用例cacheを失効し、通知をoptional/unrelatedとして扱う（通常入力は継続）。この例外はcallback自体の破損や他の必須入力通知には適用せず、未知の命令・session等のfail-fast検査も維持する。`ATOK_HOMONYM_DIAG=1` の場合だけ、本文・候補語・入力を含まない固定reasonの診断をstderrへ出す。
現形式の「taishou」で実証した対応で、任意辞典popup／全AUXの互換ではない。
合計SNAPSHOTがframe上限を超える場合はworkerをfail-closedし、bufferへ書き込まない。

2026-10-21追加: 現workerはcommentsの後へ構造化metadataの末尾拡張を付ける。
先頭の8整数は従来どおりで、**先頭のfocusedをschema番号として読み替えない**。

```text
schema:u32=2, flag_count:u32=page_count, detail_flags[flag_count]:u32
```

bit0は候補別HomonymIDが非zero（同音語用例あり）。BasicAux ints[10+i]から作り、符号・全体のints[9]では判定しない。
現状はbit0以外を予約0とし、count不一致・未知schema／bit・切れた拡張を拒否する。
拡張なしの旧形式は新clientで受理し、metadataなしとして扱う。旧clientは新拡張を拒否するため、
**addon／worker／CLIは同じ版へ更新する**。wire frame version 3は変更していない。
候補textと元のcommentsは変えず、Fcitx表示時にだけ用例あり候補のcomment末尾へ `▶`（U+25B6）を付ける。
電子辞典の有無はこのbitに含めず、今回のmetadataでは未取得。電子辞典マークは `＞`（U+FF1E）とし、両方ある場合は `▶＞` の順とするが、電子辞典接続・bit追加は次段仕様として記録し今回は実装しない。

DETAIL_REPLY: `schema:u32(1), kind:u32, global_ordinal:u32, title:text, dictionary_id:text, body:text`。
現在kindは0（本文なし）か1（同音語用例）だけ。0はordinal=0・3文字列すべて空、1はordinal=1〜65535・
titleとbodyが非空・dictionary_idは空。bodyは**plain text**でありHTMLとして解釈しない。
通常はfocus・候補一覧・同音語用例の表示中だけ、LEが候補別に出すHomonymID（page通知の
`ints[10+i]`）とgroup entryのHomonymID（`ints[5+T+i]`）がちょうど1件一致し、かつそのgroupが
到着時点の現在page generation（`page_revision`）由来である結線から本文を取り出す。
明示的なEndによる詳細要求では、focused・preedit非空・有効page／ordinalが整合する
候補窓非表示中の変換候補も対象にできる。候補IDが0・group内にそのIDが無い・group内に同一IDが
2件以上ある・groupが古いpage由来のいずれかでは結線しない。結線できない場合に限り従来の
用例語全文一致をフォールバックとして用いる。
hideで破棄された古いcacheだけを根拠に表示しない。preedit非空だけでは詳細取得を起動しない。
通常の短い候補コメントを用例として流用しない。要求／応答のrequest IDとsession IDは通常どおり対応する。
成功時は107の後に既存の全存続session SNAPSHOTとDONEを返す。GUI／DicUT roleからの17はE_STATE。
電子辞典本文や任意AUX操作はこの要求では公開しない。Fcitx側は入力世代も照合し、DONE成功前や古い結果で窓を開かない。

2026-10-21追加（2026-10-22検証）: GET_DETAILのpayload schema 2に対し、DETAIL_REPLY schema 2を返す。
形式は `schema:u32(2), kind:u32, global_ordinal:u32, title:text, dictionary_id:text, body:text, group_count:u32, (entry_title:text, entry_body:text)*`。
schema 1の要求と応答は従来の選択1件だけの形式を厳密に保持する。schema 2ではkind 0が空のbase fieldsとcount 0、
kind 1が1〜16件の非空entryをLE cache順で返し、現在の候補page外のentryも含む。選択候補のtitle/bodyは
結線されたgroup entryそのもの（entry見出しと用例本文）であり、送信されたentry列に必ず現れる
（Fcitx側も一致するentryが無いkind 1を拒否する）。全文一致で結線した場合はtitleが選択候補の表示
文字列と一致し、ID結線の場合はLEの見出しが辞書語形（連体形など）であるためtitleが候補の
表示文字列と異なることがある。各textはNULなしの厳密なUTF-16で1 fieldあたり32768単位までとし、
応答全体がframe上限内に収まることを送信前に検査する。非空entryのpointer欠落はinvalidとして部分送信しない。
これはowned同音語cacheの読み取りだけであり、LEの走査・選択、追加I/O、候補変更、comment変更は行わない。
語数上限20はadapter配列のconnector-local safety capacityで製品仕様の上限ではない。正しい0x88100003 envelopeが
20件を超える場合（21件以上）は本文群全体を保持せず、workerはschema 2の`kind=2, ordinal=0, empty texts, count=0`で明示的な抑止を返す。
Fcitxはこの応答で既存の詳細表示を閉じるが、helperや通常入力は停止しない。bridgeも過大な内部groupを切り詰めず、既存表示をhideしてhelperを継続する。
過大だがmalformedなenvelopeは従来どおり拒否し、
worker fail-fast安全検査を維持する。電子辞典のlinkおよびunsupported CONTENTSは
今回変更せず、明示的に据え置く。

ENSURE_DETAIL (18) は状態操作であり、GET_DETAIL (17) のcache読取とは別で、readonly要求ではない。
通常はordinalが現在選択と一致し、focus・候補可視・有効pageが必要。通常roleに限り、
明示Endの非表示変換ではfocused・preedit非空・候補全文を含むpage／ordinal整合を確認して許可する。
preedit非空だけでは許可せず、commit後・stale候補・focus外・不整合pageは引き続き拒否する。
固定のBasicAux SET `0x81001001`、event14、arg0、非zero seqだけをworkerが生成する。
hidden ENSURE成功をsession-localに記録し、現在のpreedit/page/ordinalとsnapshot state hashが一致する間だけ後続hidden要求に使う。
hidden 17はENSURE後にadapterへ届いた新しいhomonym cache更新も要求する。hide時のcache clearを維持し、古い同一表記cacheをENSUREの代替にしない。
clientから任意AUX index／event／文字列は渡せず、GUI／DicUT roleではE_STATE。GET_DETAILのreadonly仕様は変えない。
実行中のCOMMIT／FORWARD callbackは転送せず、入力状態の前後比較に差異があればE_STATEとして用例機能を閉じる。
Fcitxは変換の初回に表示準備を行い、予約した1500ms静止時間の満了後に17で読む。表示後の候補移動では17を待機なしで再発行する。
Manual／Automatic設定時の候補窓非表示Endだけはpress/releaseをLEへ転送せず、18→17を即時要求する。
この場合も新鮮な18後の17応答と同一ordinal／世代確認を必須とし、自動表示や通常キー操作の可視性条件は変えない。
新入力・候補操作・focus離脱・終了でticketを無効にし、古い18の応答で表示を再開しない。

QUERY_DICTIONARIES (19) は`schema=1/2, expected_ordinal`の8-byte payloadを使う。
通常は選択中候補に一致するfocus・visible・有効pageと序数をengine呼出し前に検査する。
Manual／Automatic設定時の明示hidden-Endでは、18の成功markerが現session・同一focused/non-empty preedit・同一page/ordinalに一致するときだけ許可する。
この限定要求では準備／選択／本文・resource取得と復元を行うが、一般のlookup/search/availabilityをhiddenで許可するものではない。
workerが生成する固定BasicAux SETだけで辞典を切り替え、任意AUX payloadは受け取らない。
応答108は`schema:u32=1, ordinal:u32, title:text, count:u32, (id:text,name:text,body:text)*`。
`id`は`electronic:N`形式の不透明識別子で、製品パスを公開しない。各本文はUTF-16上限と
wire frame上限内に収める。本文のない辞典は省略し、辞典なしはcount=0とする。
操作中のCOMMIT/FORWARDは抑止し、候補・preedit/focus状態に差異が生じた場合はE_STATEで失敗する。
この問い合わせを送らないclientには108を送らない。

2026-10-23: 電子辞典の表示順は、検証済みの現在storeの`[辞書引き]`にある日本語・英語各30枠の
数値順を優先する。日本語枠、英語枠の順に照合し、同じbasenameの重複登録は一度だけ扱う。
設定は順序だけに用い、LEが無効とした辞典を有効化しない。basenameと通知pathを一意に照合できない
辞典や未登録辞典は元の通知順で末尾へ追加する。設定が読めない／不正なら通知順へ戻る。
公開IDとリンク検索のpath対応も同じ並べ替えを使い、LE内部の一時的なslot変更から切り離す。

2026-10-22追加のschema2はheaderと各entryのid/name/bodyを維持し、各bodyの直後に
`resource_count:u32, (type:u32,key:u32,format:u32,text:text,byte_length:u32,bytes)*`
を付ける。schema1のwire形式と取得範囲は変更しない。要求schemaと応答schemaは一致する。
typeはEXT定義=1、I1/I2/I3定義=2、埋め込み資源=3、BASE定義=4。keyはtypeとの複合識別子で、
EXTは2桁16進の0..255、Iは1..3、BASEは0、画像／音声はnativeの整数IDの32bitパターンである。
同じkey=0でもtype1/3/4は別の資源。type1/2/4はformat=0と定義文字列、type3は空textとbytesを持つ。
空の定義／資源は正当な未定義応答で、item欠落・相関不一致と区別する。

資源はworkerがコピー済み本文の参照から収集し、認可済みmetadataの全文pathに束縛して取得する。
内部rawdic GETは `[2n+5,1,0x8c200011,seq,n,(type,key)*]` とpath1件、
応答は `[5+4n,ns,0x8c300011,0,n,(type,key,format,segment_count)*]` とpathエコー／各segment／末尾空文字列。
応答seqは要求をechoしないため、path・件数・type/keyの順序と既存IPC transactionで相関を検査する。
一般のraw-AUXやpath選択能力はclientへ公開しない。FOP書込拒否はreply解放まで維持し、入力・候補・注釈の不変も検査する。

type3の各segmentはCMW（15bit/unitのバイト搬送符号）を厳密検査して復号する。
長さは `((u0-0x1000)<<15)+(u1-0x1000)`、unit範囲は0x1000..0x8fff、符号長は
`2+ceil(byte_length*8/15)`、payloadはMSB-first。複数segmentの復号bytesを順に連結する。
破損と資源上限を区別し、上限超過を大きな再割り当てで回避しない。現在のデコード予算128KiB、
collection全体への配賦96KiB、既存wire/frame上限はいずれもconnectorの安全上限であり製品仕様の上限ではない。
予算で資源を添付できない場合も本文は保持し、viewerで代替文字と可視の未対応診断を表示する。

### 辞典内参照（21／109、2026-10-22追加）

`SEARCH_DICTIONARY` (21) は明示クリック用の限定要求で、payloadは
`schema:u32=1/2, expected_ordinal:u32, source_dictionary_id:text, word:text`。
ordinalは1..65535、source IDは前の本文取得または参照で公開された `electronic:N`（N=0..9）。
wordは1..256 UTF-16単位の厳密な文字列とし、NUL、ASCII制御文字、DEL、backslash、colon、slashを拒否する。
英語複合語のASCII空白と末尾空白、末尾U+3000を含めて逐語で送る。外部URLの空白は引き続き拒否する。
256はconnectorの安全上限であり、製品仕様の上限を意味しない。

workerは通常入力session、focus、候補可視、有効page、現在ordinalと取得済み辞典identityを検査する。
固定BasicAux index 1、整数 `[5,1,0x8c000003,nonzero_seq,2]` と語のUTF-16文字列1件だけを生成し、
任意AUX index／command／eventや製品pathは公開しない。通常要求19の再取得は候補見出しへ戻るため、参照の代用には使わない。
検索中のCOMMIT／FORWARDは抑止し、候補・preedit・comments・focus・page等の状態hashが変わった場合は失敗する。
metadata／body両方の新通知と検索語に完全一致する見出しエコーを検査する。

応答 `DICTIONARY_SEARCH_REPLY` (109) は
`schema:u32=1, ordinal:u32, headword:text, id:text, name:text, body:text`。
ヒットは各textが非空。ミスはheadwordだけ非空でid／name／bodyの3項目はすべて空とし、成功した該当なし応答として扱う。
部分的な空項目、不正UTF-16、余剰byteは拒否する。提供辞典はクリック元と異なってよく、通知中にslot順が変わっても全文path照合で公開IDを維持する。
成功応答後のSNAPSHOTとDONE、および要求／応答ID・session照合は既存transactionと同じ。
schema2の109はschema2の108と同じ資源一覧をbodyの直後に持つ。hitでは解決先辞典のpath・本文に束縛し、
missでは3つの空textの後にresource_count=0を必ず付ける。クリック元の資源を解決先へ流用しない。

Fcitxは表示identityと現在の入力世代を検査し、新入力・候補操作・focus離脱・終了後の応答を破棄する。
viewerの描画済みハンドルからの明示操作だけを受け付ける。これは電子辞典の表示状態を変更する限定検索であり、GET_DETAILのowned cache読み取りとは区別する。

電子辞典nameがLE通知で空でも、raw enabled=1かつ通知pathが既知systemdic直下の有効な`.drt`なら、workerは固定read-only prefixのheader名を復元して応答できる。復元元はDRT headerの正式name field（offset `0x40`、最大64 CP932 bytes、NUL終端）であり、任意の代替名・総称名は生成しない。固定path外、非ASCII/unsafe basename、symlink、非regular/短いfile、magic不一致、未終端または不正CP932はそのslotを省略する。headerのnameはそのquery内のlocal copyだけに使い、adapter metadata・LE field・wire pathへ書き戻さない。raw disabledまたはpath欠落slotは復元しない。

2026-10-21追記: SNAPSHOT metadata schema 2の`detail_flags` bit1は、現在のfocused/visible
sessionと実際の現在pageに対してだけ有効な電子辞典有無を表す。workerは値をsession単位で
保持し、同一session・同一pageのheartbeatでは再利用する。別session、page通知（候補文字列が
同じでも）、focus/visibility境界、session破棄では流用しない。応答のsequence、整数count、
page count/start、boolean値が完全一致した場合だけ採用する。不正応答はそのsessionのcacheを
無効化し、snapshotに古いbitを出さない。取得はCOMMIT/FORWARDを抑止し、DONEを含む要求完了後に
行う。問い合わせを送らない旧clientには新metadataを送らない。

ERROR codes: 1=request不正、2=session不明／重複、3=状態上禁止、4=session数上限、
5=engine操作失敗。意味的不正はERROR→DONEとし、LEに渡さない。
frame長不正／version不一致／途中EOF／frame開始後のI/O timeoutは切断し、worker exit=10。
adapter/LE callbackの異常はfail-fast（exit=9）。送信失敗もfail-fast（exit=10）。
部分的に送られたreplyがあれば、DONEなしのtransactionは完了していないと扱う。
再送で二重commitしないよう、client側で曖昧なtransactionを自動replayしないこと。

## ローカル接続・lifecycle

socketの親はworker UID所有かつgroup/other権限なし。socketはumask077で作り、
既存pathは勝手にunlinkしない。SO_PEERCREDで同UIDを確認。1接続だけをacceptする。
readはframe開始をtimeoutなしで待ち、完全なframe間の無通信をエラーにしない。一度frameが
始まった後の不完全なheader／payloadはSO_RCVTIMEO（10秒）で打ち切り、writeも各I/O10秒で
打ち切る。clean EOFはexit 0、途中EOF／timeout／malformed frameはexit 10。
`ATOK_IPC_DIAG=1`ではmonotonic時刻、最後に受理したrequestのtype／session／時刻、
read errno、peer／store close、socket unlink、終了statusをpayloadや入力textなしで記録する。
再接続／自動再起動による入力を失わないsupervisionは未実装。
同UIDのpeerを信頼するローカル試作であり、攻撃者対応のsandboxではない。

2026-10-19 VM再ログイン対策: native supervisorは検証済みprivate runtimeの下に
spawnごとに0700 `generation-XXXXXX` を作り、内部の `worker.sock` をargvで渡す。
旧固定socketはlive／staleとも変更せず、native storeの単一writer lockも維持する。
supervisorのcleanupは子のreap後にだけ行い、作成directoryのdev/inodeと最初に観測した
socketのdev/inodeを固定して、同一物だけをanchored unlinkatで削除する。
別socket／directoryへの差替えや未観測socketは保存するため、異常終了時に私有世代directoryが
残ることはあるが、次回spawnは別世代を使い、既存socketの削除で起動を回避しない。

context handoff保留の既定ログは、取消処理で状態が変わる前の
`handoffReady`／`created`／`busy`／`resetChecking`／`compositionActive`／`deferredKeys`／
`modeQueryPending`／`auxSavePending` を出力する（フラグまたは件数のみ、入力textなし）。
診断追加によってhandoff barrierや未完了入力の扱いは変更しない。

LEセッション破棄→desktop→IFを明示的に閉じ、`_Exit`する。
ELF/C++ destructorを回避する従来試験方式の継続で、終了問題の修正ではない。
切断後のcleanup callbackはwireへ送らない。切断時の学習保存の完全性も未保証。

`local_fop.c` はPOSIX file accessをそのまま許す。workerは固定の試験user/desktopを
使用するため、**実ユーザーデータに接続せず、現在は隔離コンテナでのみ検証**する。
RESET、実環境のuser/config mapping、長時間稼働、Fcitx5接続は別段階。

Fcitx addonのresetは既存FOCUS/STATE/KEYで取消し確認するクライアント側処理。
Requestのepoch/internalは64bit client内だけの配信用情報で、wireには含めずIPC v3は変更しない。

## PropertyAux bridge拡張

PropertyAux専用のworker接続は通常IPCとは別socket・別プロトコルを使い、通常の
11-byte IPC handshakeや既存session IDを変更しない。AuxServiceはsession 1/2を
GUIローカルの識別子として扱う。CREATEされたGUI session 1が動的に割り当てられた
worker contextを作成し、GUI session 2は同じcontextへの別名として扱う。
実際のFcitx input contextの識別・focus・寿命は別に管理し、workerへの要求は既存の
直列dispatch queueを通す。応答は要求元GUI sessionへ戻し、AUX以外の入力操作を中継しない。
方向はGUI→workerのAUX_GET=8、worker→GUIのAUX_REPLY=106。payloadは
`index:u32(4), integer_count:u32, string_count:u32, integers[integer_count]:u32,`
続けて各文字列を`unit_count:u32`とUTF-16BE code unit列で表す。文字数上限は
32768 UTF-16単位。workerが返した実LE結果のみをGUIへ返す。

通常のGUI Get要求は既知のclass/shapeとoperation allowlistで検査し、未知shape・変更要求を
拒否する。GUI表示用ローカルprotocolのoperation 5/6はni=4, ns=1を要求する。
このguardは対象FOPの読み取り専用制御であり、filesystem sandboxではない。
通常CREATEとCREATE_GUIのroleは独立しており、session IDからroleを推定しない。
CREATE_GUIは`ATOK_PROPERTYAUX_ALLOW_KANA_SAVE=1`または別opt-inの
`ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1`とworker起動時のtmpfs fresh-store attestationを
両方満たす場合のみ受理する。GUI dicset Get補完は厳密なknown shapeだけを対象とし、
LEの実応答とprofileの安全な読み取りが成立しない場合は全応答を失敗させる。
profile補完は空の既知システム辞書値、空／厳密な`""`の辞書セット名称、
および厳密な`1,`のユーザー辞書値を対象とする。ユーザー辞書は同じsectionのprofile値が
`1,`＋安全なASCII basename（NAME_MAX以下・先頭`.`禁止・末尾`.dic`）の場合のみ補い、
不正profile値は失敗、key欠落は不変とする。先頭`1`は純正formatの固定値で辞書番号ではない。
他の実値・他key・通常roleは保持し、一般profile lookupのallowlistも拡大しない。
PropertyAux bridgeの概要・隔離ビルド手順は [runtime guide](propertyaux-runtime.md)。

`ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY=1` はGTK2 shimの明示opt-inです（従来の
`ATOK_PROPERTYAUX_ALLOW_KANA_SAVE=1` も必要）。このpolicyはnative bulk Save payloadから
known enumの入力・変換「漢字入力モード」だけをworkerへ渡します。baselineで既知の値と
異なるnamed modeのみを保存し、同値または他sectionは実LEへのzero-pair no-op Saveとして
処理します。入力section内の他の変更・未知keyはbounded UTF-16/shape検証後に破棄し、workerへ
転送しません。target section/baseline/enumが不明なら拒否します。opt-inなしの既存strict policyは
変更せず、他項目の変更や省略を引き続き拒否します。成功扱いには実worker Save replyが必要で、
mode-only pathではno-op Saveにもowner-bound Finishを要求します。Fcitx同期はFinish成功後の実LE
readbackに基づきます。これは完全なnative GUI保存互換ではありません。

`ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1` は別の明示opt-inです。専用wire operation 11はfresh
tmpfs attestation済みGUI roleだけで利用でき、入力contextの空preedit barrier、既存の直列worker
queue、実worker replyとDONEを維持します。構造validatorはcommand/整数prefix/count・UTF-16だけを
検査し、`0x04200004`のpair framingに加え、`0x04200008`/`09`はni=4/ns=2、Finish `0x0420000b`
はni=4/ns=1、Main Finish `0x0420000a`はni=4/ns=0だけを許可します。style valuesはpacked payloadの
ままLEへ渡し、個別値・enum・baseline・差分・縮約は検査しません。その他のcommand（特に未知shapeの
Get/`0x04200003`、`0x04200007`）はnative Save operationとして拒否します。

worker/AddServiceは受け取ったnative payloadをLEへ送り、実LE replyの共通6整数ACK shapeとDONEを
観測します。LE handlerのstatusが1/0であっても、全設定値が保存されたことや個別設定の効果を保証
するものではありません。Finish後のFcitx入力方式同期では、漢字入力モードに続いて入力文字種を
read-only GetPropertyで取得します。全角英数／半角英数の場合だけFcitxのカナ配列マッピングを
抑止し、それ以外は漢字入力モードに従います。ATOKのON/OFFや保存設定自体は変更しません。
読取りが不明・欠落・不正の場合に保留キーを推測して配送しません。その他の保存内容readbackは
行いません。純正PropertyAux GUIによる実保存・GUI後入力は未確認です。専用画面試験はfresh store
のみで、実ホームや既存ユーザーデータには接続しません。

## DicUT単体接続拡張（2026-10-15）

`ATOK_DICUT_ALLOW_INITIAL_VIEW=1`とworker起動時のfresh tmpfs attestationにより、
type 12で独立したDicUT roleを作成します。通常入力やPropertyAux Get/Saveのroleとは分離し、
session IDだけから権限を推定しません。DicUT roleは通常の入力操作やtype 8/9/11を流用できません。

type 13/14のpayloadは既存AUX codecと同じ構成で、先頭indexが5です:
`index, integer_count, string_count, integers[], UTF16文字列列`。
count・長さ・UTF-16・integer prefixの整合を検査し、共通FF帯とDicUT帯`0x0520xxxx`を
family単位で中継します。PropertyAuxの`0x0420xxxx`をDicUTとして中継しません。
shimは専用toolのAUX名／indexと起動時START/Launchをindex 5へ拘束します。
両要求とも通常入力の空preedit／非表示barrierを要求し、既存worker queueで直列dispatchします。

GetValuesというAPI名は副作用なしを意味しません。設定保存や辞書変更に到達し得るため、
これは実home非接続・製品ro・network無効・fresh storeという試験条件下の許可です。
全ファイルI/Oや依存SO内の間接呼出しの安全性を網羅したものではありません。

type 13は実LEのGet返信をAUX_REPLY 106で返し、その後DONE。
type 14のDONEは要求処理の完了であり、辞書編集の効果や後続非同期通知の処理を保証しません。
現在確認できた範囲は真正DicUTAuxのNegotiateおよび初期取得と、隔離Xvfbでの初期表示です。
辞書編集・登録・削除・取込み・合併・検索threadの完走は別途検証が必要です。

## インストール済みnative store設定role（2026-10-16）

type 15 `CREATE_NATIVE_GUI` は、インストール済みのFcitxアドオンが純正GTK2設定GUI用に
native store上のPropertyAux設定contextを作るroleです。通常CREATE／CREATE_GUI／CREATE_DICUT
とは別role（worker内 `ROLE_NATIVE_PROPERTYAUX`）で、session IDから権限を推定しません。
このroleは通常の入力操作・kana Save alias・DicUTを流用できず、AUX_GET(8)／
NATIVE_SAVE(11)／DESTROY以外をE_STATEで拒否します。

この能力は環境変数では有効化できません。worker起動引数が
`LE.so sock --native-store /private/store --native-gui` の6引数形式、または
`--native-gui` と `--native-dicut` を併記した7引数形式のときだけ有効になります。
`--native-gui`を欠く従来5引数 `--native-store /private/store` は従来どおりGUI roleも
native Saveも拒否し、fresh tmpfs attestation付きの通常3引数workerはfresh GUI roleのままです。
type 15は`--native-gui`のcapabilityとpinned native storeの両方がそろう場合のみ受理し、
どちらか欠けるとE_STATEで拒否します。

type 11 `NATIVE_SAVE`のgateはroleごとに分かれます。native GUI roleでは別opt-in
`ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1`とpinned native storeだけで足り、fresh tmpfs
attestationは要求しません。このnative経路はfresh一時storeのattestationを一切再利用せず、
それに依存しません。従来のCREATE_GUI roleのgate（native store時は拒否、
`ATOK_PROPERTYAUX_ALLOW_KANA_SAVE=1`／別opt-inとfresh attestationが必要）と、
通常3引数workerのfresh gateは変更していません。

Profile Get（`0x04200003`）の辞書セット補完は、native GUI roleではpinned native store rootの
dup fd（`host_native_store_dup()`）を使い、実LEが書くprivate storeの
`users/<実効UIDのNSSアカウント名>/atokx3.aen`を読みます。`USER`／`LOGNAME`の値や固定名
`probe`は使わず、fresh一時storeのパスも経由しません。owner／modeの
再確認、O_NOFOLLOWでの階層open、読み取り前後のrace再確認は維持します。

2026-10-22: `0x04200003` のGetは、要求tokenや観測済みkey件数を許可表とせず、
通信形式・サイズを検査したうえでfamily全体をFOP書き込み拒否scope内で実行します。
GetPropertyの5整数・section＋1件以上のkey・整数内の件数と文字列数の一致は必須です。
応答解放までscopeを維持し、書き込み試行があれば成功応答を返しません。
`0x04200005/06` の既存scopeとSave系の別認可は維持します。GetValuesという呼出名だけで
他のnative commandを読み取り扱いにはしません。

辞書セット／電子辞典の読み戻し補正は実際のsection/keyで判定し、tokenはopaqueな
応答照合値として扱います。部分読取・key順序変更にも対応し、補正対象以外は元の応答を
維持します。電子辞典asset名は表示用dataであり、書込先検査を流用しません。
大文字小文字・Unicode・path・任意拡張子を保持し、field構造・Unicode・資源上限と
応答のsection/key/token照合は残します。LE登録metadataからのタイトル復元も固定filenameや
directoryではなくheader内容で判断し、絶対pathのcomponentごとの非symlink openと通常file確認を行います。

## インストール済みnative store辞書role（2026-10-19、PHASE 2 CORE）

type 16 `CREATE_NATIVE_DICUT` は、インストール済みのFcitxアドオンが純正GTK2辞書ユーティリティ
（DicUT）用にnative store上の辞書contextを作るroleです（worker内 `ROLE_NATIVE_DICUT`）。
通常CREATE／CREATE_GUI／CREATE_DICUT／CREATE_NATIVE_GUIとは別roleで、session IDから権限を
推定しません。このroleは通常の入力操作・kana Save alias・PropertyAux Save(11)を流用できず、
type 13/14（DICUT_INITIAL/SET）とDESTROY以外をE_STATEで拒否します。

この能力は環境変数では有効化できません。worker起動引数が
`LE.so sock --native-store /private/store --native-dicut` の6引数形式、または
`--native-gui` と `--native-dicut` を併記した7引数形式（順序不問）のときだけ有効になります。
`--native-dicut`を欠く従来5引数・6引数は従来どおり辞書roleを拒否し、fresh tmpfs attestation付き
通常3引数workerのfresh DicUT roleはtype 12のままです。type 16は`--native-dicut`のcapabilityと
pinned native storeの両方がそろう場合のみ受理し、`ATOK_FCITX_ENABLE_NATIVE=0`または
isolated socket優先時は`atokx3-dicut` actionごと登録されません。

type 13/14のgateはroleごとに分かれます。native辞書roleでは`--native-dicut` capabilityと
pinned native storeだけで足り、fresh tmpfs attestationや `ATOK_DICUT_ALLOW_INITIAL_VIEW` は
要求せず、それらを一切再利用しません。index 5以外・未知shapeはE_STATEとして拒否します。
従来のCREATE_DICUT（fresh）経路のgate（`ATOK_DICUT_ALLOW_INITIAL_VIEW=1`・fresh attestation
必須）と、通常3引数workerのfresh gateは変更していません。

インストール済みendpointは`atokx3-propertyaux`と`atokx3-dicut`の両actionを登録し、辞書roleを
作る際はtype 12ではなくtype 16をworkerへ送ります。辞書actionはstandalone launcherを
`--tool dicut --socket <private endpoint> --owner-pid <PID>`で起動し、設定GUIのsave capabilityを
継承しません。openDicUT()のfresh分岐（`--from-menu --owner-pid`）は不変です。

実LEを使った隔離Docker内のIPC受理／拒否、CTest（normal・ASan）に加え、純正DicUTの
日本語入力・登録・一覧・変換・同じ元アプリへの復帰・新workerでの登録語一覧保持を確認済みです。
この保持確認は新規private storeでの明示的なFcitx／worker再起動によるもので、実home／既存辞書の
互換性や長期安定性の保証ではありません。純正tray右クリック・実Wayland/KWinでの操作は未確認です。

インストール済みアドオンは、`ATOK_FCITX_ENABLE_NATIVE`未設定時に既定pathの現行workerとLEを安全検査
（絶対path・最終symlinkなし・rootまたは本人所有・group/other書込みなし・workerは実行可、LEは読取可）
のうえで検出すればnative起動を自動選択します。明示`=1`は要求、明示`=0`は無効化です。
`ATOK_FCITX_ALLOW_ISOLATED=1`と`ATOK_FCITX_SOCKET`の隔離socketが指定されていれば
そちらを優先します。自動選択はlauncherとinterpreterの安全検査がそろう場合にだけinstalled設定roleを
登録し、launcher単独では登録しません。インストール済み設定GUIのlauncherはアドオンが起動した
AuxServiceのendpoint（private runtime配下の`aux.sock`）へ接続し、private homeとno-session-busで
純正GTK2ツールを起動します。設定保存の成否はこのroleのnative Save replyと実LE DONEに
依存します。使い捨てDockerコンテナ内の隔離検証では、GUIの設定変更・保存・readback・通常入力・
GUI終了後もFcitx生存・uninstall後のprivate store保持まで確認済みです（手順は
`docs/vm-install-test.md`）。ただし全設定項目、native Wayland/KWin・実デスクトップ、既存の実home、
LE再起動後の永続化はこの文書では保証しません。

## installed DicUTのタイトルバー×終了ブリッジ（2026-10-19、GTK側・wire変更なし）

同日続報（`d46009d`）: 画面内「終了」ボタンは `delete-event` を出さないため、直接hideの
観測と、製品自身が正常dispatchしたindex5の名前付きAUX_SETVALUES
`[4,0,0xff000000,0]`（文字列なし）を同じ `gtk_main` invocation内で確認する経路を追加した。
hide前にdestroy監視を接続し、破棄済み窓は拒否する。単なるhide・通知の生成だけ・別command／
不正shape・worker拒否は終了認可にならない。対象が隠れ、他に可視toplevelがなく、最外loopである
条件は維持する。タイトルバーdeleteは単回認可とし、拒否されたdeleteが後の無関係なhideへ
持ち越されないようにする。通知の正常応答に失敗した場合は終了を強制しない。
wire typeやcapabilityの変更はなく、既存installed DicUT opt-in限定である。
最終確認はGTK2回帰39/39・Python単体151/151・隔離実製品の「終了」／タイトルバー×の両strict
受入まで。実KWin/Wayland・XWaylandの手動確認や実home接続を保証しない。
以下はタイトルバー方式を導入した時点の記録。

`ATOK_DICUT_EXIT_ON_CLOSE=1` と `ATOK_AUX_TOOL=DicUTAux` の両方が揃ったinstalled DicUTだけで、
preload shimが公開 `delete-event` のemission hookにより、可視・非transientの
`GTK_WINDOW_TOPLEVEL` が隠され、他に可視トップレベルが無くなった時点で最外 `gtk_main` の終了を
要求します。IPC typeやwireは変更しません。入れ子 `gtk_main`（level≠1）はhook時点で対象外とし、
返った `gtk_main` invocationに属する保留観測はloop scopeでcancelするため、後の無関係なloopを
終わらせません。kill／XDestroyWindow／flock強制解除／exit status捏造は行いません。
lifecycle診断（`PAUX_BRIDGE event=dicut_close_bridge_*`）は `ATOK_IPC_DIAG` 未設定でも既定で
出力し、他のIPC traceは既定で有効化しません。検証は隔離GTK2 fixture 14/14、shim mock契約、
親の独立最終検証（bookwormでの独立再ビルド `libiiimcf.so.3` が `7aebf1f2…` で一致、Python unit
149/149、core CTest normal/ASan各15/15、実製品strict受入は `phase=installed_dicut_pass`・
`unfulfilled=[]`）まで。条件はnetwork none／製品ro／fresh store／private Docker Xvfb+openbox／
test public actionで、物理tray・実KWin/Wayland/XWaylandの手動確認は未実施です。
