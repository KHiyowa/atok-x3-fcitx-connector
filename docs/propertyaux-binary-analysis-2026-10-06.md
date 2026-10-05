# PropertyAux／atokx3config.so バイナリ解析レポート: 設定画面の通信様式と境界仕様

調査日: 2026-10-06。対象は設定GUIとその通信境界。前段: `qt6-settings-feasibility.md`、
`evidence/propertyaux-server-2026-10-05/`、`evidence/propertyaux-x11-2026-10-05/`。

**解析はすべて静的解析による**。製品プロセスの実行、設定の実際のGet/Save通信、
実際のstore／実際のユーザーデータへの接続は行っていない。製品バイナリはread-onlyで参照し、
リポジトリへコピー・stage・commitしていない。生成した逆アセンブル中間成果物は
リポジトリ外の `investigation/probe/propertyaux-binary-analysis-2026-10-06/` に
保存した（§11）。

## 1. 結論

`qt6-settings-feasibility.md` が「最大の不確実性」と呼んだ項目キー・command ID・
保存／反映手順の骨格が、静的解析で大きく前進した。

- AAP（ATOK proprietary AUX Protocol）の**command ID体系が復元できた**。
  Property系の全11 commandが `0x4200001〜0x420000C`（応答は `+0x100000` の
  `0x430000N`）として、client・LE両側で一致して確認できた（§5）。
- **negotiation の実体**が判明した。`0xff200000` 要求への応答は
  整数7個＋UTF16文字列2個（server hostname・username＋version `0x11006`＋
  feature flag）で、AUX毎のversion／機能交渉である（§6）。
- **Get→Save→Finish→反映→通知の手続きがLE側関数名レベルで確定**した。
  Saveはconfig libraryのProfile APIへ、Finishはengine通信・キー／ローマ字設定再読込・
  辞書set更新・BasicAuxへの `DRW_Com_ChangeProperty`／`DRW_Com_ChangeKeyBind`
  通知へ接続している（§7・§9）。
- 設定の保存先は `ATOKCONFDIR` 配下の `atokx3.aen`（Windows由来のINI互換Profile機構）
  であり、**単純ファイル編集ではない**ことの構造的理由（NSIO layered I/O・engine
  への即時反映・desktop単位状態）が特定できた（§8）。

一方で、**各設定項目のキー名・列挙値・既定値の一覧は本解析では特定していない**。
Property応答の「7整数＋2*N+1文字列」の中身（項目キー表）はLEが読む `.aen`
プロファイル側のデータであり、静的には概要しか把握できない。ここは前段と同じ判断で、
隔離storeでの動的観測ゲートに残す。

## 2. 解析対象と方法

| 対象 | path（`investigation/` 基準） | 役割 |
|---|---|---|
| PropertyAux | `root/opt/atokx3/lib/client/xaux/PropertyAux` | 設定GUI本体（ELF32/i386） |
| auxd | `root/opt/atokx3/lib/client/atokx3auxd` | AUX起動仲介daemon |
| atokx3aux.so | `root/usr/lib/iiim/le/atokx3/atokx3aux.so` | iiimd向けaux登録モジュール |
| LE | `root/usr/lib/iiim/le/atokx3/atokx3.so` | AAP server（`CAtokAap*`） |
| atokx3config.so | `root/opt/atokx3/lib/server/atokx3config.so` | config library |
| IIIMF公開ソース | `source/trunk/`（同梱 r3104） | wire定義・client API照合 |

- macOS標準の `llvm-nm`／`llvm-objdump`（ELF32対応）と、自前のPython read-only
  ELF parserでシンボル・再配置・セクション内容を参照した。
  MCP web-and-file はドキュメント解析向けのため本用途には不向きと判断。
- 同梱IIIMPソース `lib/iiimp/data/im-aux-value.c`・`include/iiimp/iiimp-opcode.h`・
  `include/iiimcf.h` と、バイナリ内のimport／constを照合してwire構造を確定。
- 証拠の強弱を明記する: **「静的確認」＝バイナリまたはソースで実物を見た**。
  **「未確定」＝静的推定、または動的観測が必要**。

## 3. コンポーネントマップと起動・受け渡し

X11での観測（前段）で確認済みの経路が、バイナリ側で裏付けられた。

```text
LE(atokx3.so / CAtokAap*)
  │ DRW_Launch 通知 event id 0xff100003        ← LE側生成を静的確認
  ▼
atokx3auxd (domain名 jp.co.justsystem.atokx3.auxd)
  │ ADAUX_AUX表: /opt/atokx3/lib/client/xaux + 6 AUX名
  │ fork/exec /opt/atokx3/lib/client/xaux/PropertyAux
  │   argv[0]=jp.co.justsystem.atokx3.PropertyAux
  ▼
PropertyAux（iiimcf clientとして接続・context作成・AUX Get/Set開始）
```

- auxdはPropertyAuxと同一の独自clientフレームワーク（`Jciii_*`／`Jccon`／`Jmmsg`／
  `Jautf`）を使い、IIIMF client importも同一の18関数群。AUX名のtable
  （`adaux_XAuxPathp`）と6種のAUX名、`--version` 検査・参照カウント管理の文字列を
  静的確認。パレットBasicAuxの押下→`execve`観測（前段）と整合する。
- `atokx3aux.so`（DT_NEEDED＝libX11／libcのみ）は `aux_dir`・`aux_info` を
  exportするiiimd向け登録モジュール。aux名のnamespace文字列は
  PropertyAux側にUTF16の固定tableとして埋め込まれていた（§4）。

## 4. AUX namespace（ドメイン名）

PropertyAux .data のUTF16 tableに **9個のaux domain名**を確認（静的確認）。

| idx | domain名 |
|---|---|
| 0 | `jp.co.justsystem.atokx3.Reserve08Aux` |
| 1 | `jp.co.justsystem.atokx3.ClickPaletteAux` |
| 2 | `jp.co.justsystem.atokx3.CharPaletteAux` |
| 3 | `jp.co.justsystem.atokx3.DicUTAux` |
| 4 | `jp.co.justsystem.atokx3.PropertyAux` |
| 5 | `jp.co.justsystem.atokx3.RegWordAux` |
| 6 | `jp.co.justsystem.atokx3.AtokLibAux` |
| 7 | `jp.co.justsystem.atokx3.BasicAux` |
| 8 | `jp.co.justsystem.atokx3.GenericAux` |

idx順序はメモリ配置からの推定（`Jautf_Index2AuxName` のtable先頭候補）。
前段のサーバー観測「Property slot=4」と domain idx 4が一致しており、
aux idx＝IIIMP aux slotとして運用されている可能性が高い（未確定・要動的照合）。

## 5. AAP command ID体系

### 5.1 wireの器

同梱IIIMPソースの `IIIMAuxValue` とバイナリ内のclient呼出しが一致（静的確認）。

```text
opcode 0x60=AUX_SETVALUES / 0x62=AUX_GETVALUES（応答 0x61系ではなく
      0x63=IM_AUX_GETVALUES_REPLY を観測）
fields: im_id, ic_id, class_index, input_method_name(aux domain),
        integer_value[] (card32), string_value[] (UTF16)
```

- **command ID = `class_index`**。LE側 `CAtokAapMng::GetValues` が
  `event→offset 0x8` のclass_indexをband（0xff000000）で各managerへ振り分け、
  manager内で base減算＋jump table dispatch（静的確認）。
- PropertyAuxの内部msg（`Jmmsg`）は (aux_idx, opcode, id, ints, str) を保持し、
  send時に `iiimcf_create_aux_getvalues/setvalues_event` へ渡す。
  同梱libiiimcfの呼出し規約(prototype)は同梱soで拡張されており、
  client側は固定18関数＋vtable経由で間接的に送受信する。往復の正確な引数順は
  静的には断定できない部分が残る（§10）。
- event type分岐で clientが受け取るIIIMCF拡張type `0x80001〜0x80005` を確認
  （`iiimcf_get_event_type` の比較値。名前は未確定・意味推定）。

### 5.2 band map（LE manager dispatch）

| band（req） | family | 根拠 |
|---|---|---|
| `0xff200000`〜 | Common negotiation・共通操作 | LE `CAtokAapCommonMng` 応答 `0xff300000`〜 と client negotiation観測 |
| `0x4200001`〜`0x420000C` | Property（設定） | LE `CAtokAapPropertyMng::GetValues` base減算 |
| `0x5200000`〜 | DicUT（辞書GUI） | LE `CAtokAapDicUTMng::GetValues` base減算 |
| `0x6200001`〜`0x6200004` | CharPalette | LE `CAtokAapCharPaletteMng` cmp |
| `0x3200001`〜 | RegWord（単語登録） | LE `CAtokAapRegWordMng` cmp |
| `0x80xxxxxx`/`0x811xxxxxx` 他 | Basic（lookup・パレット・sysline等） | LE `CAtokAapBasicMng::GetValues/SetValues` cmp |
| `0xff100003` | DRW_Launch（LE→auxd起動通知） | LE `CAtokAapCommonMng::DRW_Launch` |

- **応答bandは要求band＋`0x100000`** がProperty／Commonで成立
  （例 `0x4200003`→`0x4300003`、`0xff200000`→`0xff300000`）。他bandの
  対応は完全には揃っておらず、family毎の対応表は動的検証で確定する（未確定）。

### 5.3 Property系 11 command（全確定・静的確認）

LE jump table（`CAtokAapPropertyMng::GetValues`）の復元と、client側の
 immediate照合による。client PropertyAuxの `.text` に
 req ID immediates（`0x4200001〜0x4200009`）と reply band immediates
（`0x4300001〜0x4300009`）が実在し、client・server両側で対応が閉じた。

| req id | reply id | handler（LE） | client-side対応 |
|---|---|---|---|
| `0x4200001` | `0x4300001` | GRP_ClearAbbrevHistory | `OnAAPClearAbbrevHistory` |
| `0x4200002` | `0x4300002` | GRP_ClearUserDic | `SendAAPClearUserDic` |
| `0x4200003` | `0x4300003` | GRP_GetProperty | `SendAAPGet*Property`／`OnAAPGet*` |
| `0x4200004` | `0x4300004` | GRP_SaveProperty | `SendAAPSave*Property` |
| `0x4200005` | `0x4300005` | GRP_GetKeyValue | `OnAAPGetKeyValue` |
| `0x4200006` | `0x4300006` | GRP_GetRomaValue | `OnAAPGetRomaValue` |
| — | — | （jump table void、不正index） | — |
| `0x4200008` | `0x4300008` | GRP_SaveKeyValue | `SendAAPSaveKeyValue` |
| `0x4200009` | `0x4300009` | GRP_SaveRomaValue | `SendAAPSaveRomaValue` |
| `0x420000A` | `0x430000A` | GRP_FinishSaveProperty | `SendAAPFinishSaveProperty` |
| `0x420000B` | `0x430000B` | GRP_FinishSaveStyle | `OnAAPFinishSaveStyle` |
| `0x420000C` | `0x430000C` | GRP_ClearModifyHistory | — |

（clientのSend／On対応は名前レベル。Finish／Clear系 immediatesはclient側で
演算生成の可能性が高く、同名関数の存在までを対応として記載。）

DicUT bandは `0x5200001〜0x5200026` のPoll／Start／Interrupt群が確認でき
（reply `0x530000N`）、44機能族の骨格と整合。Basic bandの lookup系は
`0x81101001〜`（Lookup_Show 0x81101001、SetPage 0x81101003、SetCurrent
`0x81101004`）で、`ui-mapping-investigation.md` のIDと完全一致した。

## 6. negotiation payload（`0xff200000`→`0xff300000`）

LE `GRP_Negotiate` 応答構築を静的に読むと（§2注記法）:

```text
intvals[0]=7            ; 後続integer数（前段観測の「7 integers」）
intvals[1]=2            ; 後続string数
intvals[2]=0xff300000   ; reply command ID
intvals[3]=要求からの流用値（状態／echo系）  ; 意味未確定
intvals[4]=0x11006      ; server側version表記（LE versionと対応か・未確定）
intvals[5]=1
intvals[6]=(定数1系)
strvals[0]=server hostname（ASCII→UTF16）
strvals[1]=user name
```

`CAtokAuxInfoDT::SetVersion_Negotiate`／`SetFuncFlag` がdesktop毎のaux info
tableへversion・機能flagを保存しており、**AUX単位のversion／機能交渉**である。
`cmpl $0x1f`（31）のcase分岐から negotiation payloadのbit／機能flagは
最大31区分と推定（未確定）。

## 7. Get／Save／Finish の状態遷移（LE側手続きの実体）

- **Get**: `GRP_GetProperty` は `CAtokConfigMng` をコンストラクトし、
  desktopの `GetAenFilePath`・`GetProfileFromContext`・
  `GetProfiles2(path, path, out, i, out2, NSIO_MNG, flag)` で
  プロファイルを読み、UTF8→UTF16変換後 `CAtokAapMng::SetToAuxValues` で
  **7整数＋2*N+1文字列**の応答を組む（前段の静的推定を関数レベルで確定）。
- **Save**: `GRP_SaveProperty` は要求のUTF16をUTF8へ直し、
  `SetProfiles(... NSIO_MNG, flag)` でプロファイルへ書き、
  `ReadProfileSetting` で読み戻す。応答 `0x4300004`。
- **Finish**: `GRP_FinishSaveProperty` から確認できた反映手順（静的確認）:
  `CommunicateEngineSC`（engine往復・複数回）、`UpdateKeySetting`、
  `UpdateRomanSetting`、`UpdateLookupMagMode`、`ChangeSessionStatus`、
  `DicSetInfoMng::SetSystemDic／SetUserDic／SetDicSetTitle`、
  `Desktop::SetAllPropertyChanged`、`SetHistorySaveMode`、
  `SetEnableDrmSearch`、そして **`CAtokAapBasicMng::DRW_Com_ChangeProperty`／
  `DRW_Com_ChangeKeyBind`**（稼働中UI／frontendへのproperty／keybind
  変更通知）。
- 往復が transaction という証拠はない（前段判断を維持）。Save後Finish前に
  落ちた場合の挙動は未知。`FinishSaveStyle` は別の完了経路（style
  file attrib／list更新）を持つ。

## 8. 設定の保存先・config library

- `ATOKCONFDIR` 環境変数（PropertyAux）→ `atokx3.aen`（config library・
  `GetProfileFromATOKOPENPARM` あり）。保存は `.aen` の Profile（INI互換）構造。
- config library API群: `OpenProfile／GetProfiles／GetProfiles2／SetProfiles／
  ReadProfileSetting／ReadStyleSetting／WritePrivateProfileString／
  GetPrivateProfileInt／CreateProfileBlock／RefreshProfileBlock…`
  ＝ **Windows ATOKからの移植層**（`Imm*`・`CoTaskMemFree` 等のWin移植名が
  文字列として残存）。`ATOK8W.INI`・`ATOK20`・`ATOKSTYLE20` も同様の名残。
- style file: `/opt/atokx3/share/original/atok20.sty`、`atok20n/p.sty`、
  `a20canna.sty／a20msime.sty／a20scimanthy.sty／a20wnn.sty`（他IM形式
  インポート／エクスポート）、dkd path、DRM path。
- **ファイル直編集が足りない構造的理由**が特定できた:
  ① 読み書きはNSIO layered I/O経由でdesktop単位、② Finishでengineへ
  `CommunicateEngineSC` 往復・多数のUpdate〜、③ desktop毎 aux info／
  property-changed通知。**unknown key保存・競合排他・反映の責任は
  設定ファイル編集では担えない**（前段 §3.3 の実証強化）。

## 9. 画面要素の描画構造（Qt6への受け皿）

PropertyAuxはGTK2（DT_NEEDED: libgtk-x11-2.0／libX11／libiiimp.so.1／
libiiimcf.so.3）で、UI組み立てはコード生成（glade等のXMLリソース依存なし）。
未定義GTK APIは348種。特徴的な使用は:

- `GtkNotebook`（set_current_page／prepend_page…）＝6タブ構成の本体
- `GtkTreeView＋ListStore／CellRenderer`（append_column／set_cursor／
  get_selection…）＝項目tree・キー／ローマ字table編集
- `GtkSpinButton（numeric／wrap）`、`GtkCheckButton／ComboBox／Entry`、
  AccelTable（`CAuxDlg_AccelTable` 等）＝キー割付編集のアクセラレータ
- dialog class一覧（抜粋）: `CInputCnvDlg／CKeyMainDlg／CStyleAddDlg／
  CNewStyleDlg／CStyLoadDlg／CChgNameDlg／CDicGakuDlg／CMeddler*Set／
  CJACSet／CKeyChangeAllDlg／CDrmSearchDlg／CEditDicSetDlg／CAbbrevSet…`
- データ層: `CAuxData`（SetLenStr／PeekWcs＝UTF16ペイロードの可変読み取り）、
  `CAtokPropertyManager／CAtokStyleManager`（ReceiveAAP*応答→画面反映）、
  `g_*ProfItem` table（設定項目定義・UIラベル）

→ 64bit Qt6 Widgets＋Model/View＋`QLocalSocket`（async）への受け皿対応は
  構造的に成立（Notebook→QTabWidget、TreeView→QTreeView+QStandardItemModel、
  SpinButton→QSpinBox、CAuxData→typed schema decoder）。
  UIラベルは `g_csz*`（CP932）として製品内蔵のため、Qt側で日本語文字列を
  再定義する必要がある（転載はしない）。

## 10. 未確定事項と動的検証ゲート

`qt6-settings-feasibility.md` §5の要求項目との対応:

| §5項目 | 本解析の到達点 | 残る穴 |
|---|---|---|
| 1 domain／slot・登録順序 | domain名9個・auxd経路・context構成を確認 | slot割当順序の規約・owner sessionは動的照合 |
| 2 command ID・token・位置／個数 | Property全ID・band map・wire構造を確定 | request tokenの採番規則（Jmmsg_NewSeqNo）・Basic band詳細 |
| 3 内部key・型・enum・既定値 | 保存層（.aen Profile）とUI項目tableの存在を確認 | 項目キー一覧・enum値は動的Get観測が必要 |
| 4 状態遷移 | Get／Save／Finish／通知のLE手続きを確定 | Cancel／rollback・Applyの意味（client分岐の読み切り不足） |
| 5 反映範囲・競合 | Update〜・DRW通知を確認 | 他contextへの反映タイミング・部分失敗 |
| 6 style／key／roman形式 | .sty file名・Import／Export形式を確認 | キー割付・ローマ字tableの内部形式 |
| 7 エラー・復元 | Clear／Finish familyを確認 | error code値域・既定値復元経路 |

次の一手は前段 §7のゲートと同一でよいが、**payloadの追跡対象が
「`0x4200003` GetProperty 応答の項目配列」に絞り込まれた**。隔離fresh storeで
GetProperty を1回発火し、7整数の意味（設定slot数・table位置）と
2*N+1文字列のキー先頭らしきものを取得できれば、§5.3のキー表に記載できる。

## 11. 証跡と境界

- 中間成果物（リポジトリ外・`investigation/probe/propertyaux-binary-analysis-2026-10-06/`）:
  `propertyaux-dis.txt`／`le-text-dis.txt`（両者 .text 逆アセンブル）、
  `cmdids.py`／`resolve_str.py`（抽出script）、
  `propertyaux-strings.txt`／`config-strings.txt`／`le-strings.txt`（strings抜粋）、
  `propertyaux-U.txt`／`propertyaux-T.txt`／`config-U.txt`／`config-T.txt`（シンボル表）、
  `propertyaux-headers.txt`／`config-headers.txt`（dynamic節）、
  `paux-reloc-jautf.txt`（再配置抜粋）。生成コマンドは同directoryの `README.md`。
- 製品バイナリ・設定ファイル・製品文字列の全文は収録・転載していない。
  記載は関数名・ID・命名空間・API signatureレベルに限定した。
- **本レポートで「静的確認」と書いた記述は、製品実行なしのバイナリ／ソース
  読み取りによる**。実際の通信・保存・反映・クラッシュ挙動の実証ではない。
