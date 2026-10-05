# ATOK X3 / IIIMF → Fcitx5 UI対応調査

調査日: 2026-10-05。対象: 外部のATOK X3本体、既存LE試験記録、Fcitx5 **5.1.19**。
実装変更・製品GUI起動・実ユーザーデータ接続は行っていない。
終了処理・クラッシュの調査も行っていない。

後続更新: `docs/fcitx5-prototype.md` に試験process限定のinline preedit opt-inを追加。
headless検証済み、実GUI／frontend lifecycleは未確認。以下の表は本調査時点の実装状況。

## 1. 結論

- **基本候補UIはFcitx5へ橋渡しできる見込みが高い。** 候補表示、現在候補、
  クリック選択、次／前候補、ページ送りの意味は既存adapterとIPCで確認済み。
  Fcitx側はまだpreeditだけを描画し、受信した候補を表示していない。
- ただし「IIIMF標準lookupをそのまま1:1置換」ではない。現在使う候補通知は
  **公開IIIMF AUXの入れ物＋ATOK独自BasicAux payload**。
  ATOK自身のBasicAux実行ファイルにも候補UIがある。IIIMFがすべての描画を担う構成ではない。
- 設定・辞書GUIは製品バイナリとして存在するが、**IIIMFから独立したファイル編集GUIとは
  判断できない**。GTK2/X11とIIIMF clientに依存し、AUXで設定取得／保存・辞書操作の
  応答を扱う証拠がある。現workerのIPCへそのまま接続することはできない。
- 最初の実装候補は「既存IPCによる候補一覧・クリック・ページ送り」。設定／辞書GUIの
  再利用は、別の通信互換性調査として分離するのがよい。

## 2. 証拠の区別

| 区分 | 意味 |
|---|---|
| 実LE確認 | 既存fresh store試験でイベント／結果を観測済み。今回の新規実行ではない |
| コード確認 | 現adapter・wire・addonまたは上流5.1.19ヘッダで確認 |
| 静的確認 | ELF形式、DT_NEEDED、未定義シンボル、文字列、製品ヘルプを今回確認 |
| 設計案 | APIの対応候補。実装済み／GUI検証済みという意味ではない |

利用者報告ではKDE WaylandのKateで `kanji → Space → Space → Enter` から「漢字」を確認。
これは基本変換の成功で、候補クリックや全AUXの互換性を証明しない。

## 3. 入力・候補UIの対応表

| ATOK / IIIMF側 | 現adapter / IPC | Fcitx5側の対応API・方針 | 到達点／残る課題 |
|---|---|---|---|
| `IMM_PREEDIT_DRAW`の差分・caret | 全文へ再構築しSNAPSHOTで送信 | `Text`, `setCursor`, `InputPanel::setPreedit` | 最小実装済み。UTF16単位→UTF8 byte offset変換済み。文節別feedbackは未保持 |
| `IMM_PREEDIT_DONE` | preeditとcaretを空にする | 空のpanel preeditで更新 | 実装済み。候補hideやcommitとは別の意味 |
| inline preedit | 同じ文字列を利用可能 | `InputPanel::setClientPreedit` | 試験process限定opt-in実装・headless確認済み。focus離脱時の自動commitとの整合は未確認 |
| `IMM_COMMIT` | COMMIT | `InputContext::commitString` | 実装済み。候補表示文字列からcommitを合成しない |
| `IMM_KEYPRESS`（未消費キー） | FORWARD | 保存した元イベントを`forwardKey` | 限定キーで実装済み。keysymとIIIMF keyCodeは同一ではない |
| BasicAux `Lookup_Show` / `Lookup_Hide`（`0x81101001/2`） | SNAPSHOTのvisible。hide後も候補cacheは残り得る | `InputPanel::setCandidateList`で付与／除去しUI更新 | 未実装。候補cacheの存在だけで一覧を開かない。hideでpreeditまで消さない |
| BasicAux `Lookup_SetPage`（`0x81101003`） | total, page_start, page_count, candidates | `CandidateList::size/candidate/label` | 未実装。現形式は43 integers／19 strings、最大9候補。全候補を取得しているわけではない |
| BasicAux `Lookup_SetCurrent`（`0x81101004`） | global ordinalとpage ordinal | `CandidateList::cursorIndex` | 未実装。1-based page ordinal→0-based index。表示カーソルもLE応答を正とする |
| 候補クリック・選択確定 | LOOKUP action=1、通算1-based ordinal | `CandidateWord::select(InputContext*)`→非同期要求 | 実LE/IPC確認済み、Fcitxは未実装。index iは`page_start+i+1`。COMMITが届いてから確定 |
| 選択だけ（未確定保持） | LOOKUP action=2 | `CursorModifiableCandidateList`等を必要に応じて実装 | 実LE/IPC確認済み。UIの単なる表示カーソル設定とは区別する |
| 次／前候補 | LOOKUP action=4/5 | `CursorMovableCandidateList::nextCandidate/prevCandidate` | 実LE/IPC確認済み。キー処理からの呼出しはaddon側で別途定義 |
| 次／前ページ | LOOKUP action=6/7 | `PageableCandidateList::next/prev/hasNext/hasPrev` | 実LE/IPC確認済み。LE側のwrap例あり。端のボタン方針と状態反映は設計が必要 |
| 任意ページジャンプ | 現IPCは直接指定なし | `PageableCandidateList::setPage`はoptional | 初期対応から除外可能。取得済みpageだけから全候補を捏造しない |
| 候補ラベル・コメント・末尾情報 | 候補本文だけを保持。残りは未export | `label`, `CandidateWord::setCustomLabel/setComment`, `setAuxUp/Down` | APIの受け皿はあるが意味の追加確認とadapter／wire拡張が必要 |
| 属性・文節強調・feedback | 未保持／未export | `Text`の区間format | 完全な1:1変換は未確認。ATOK属性とFcitx formatの対応調査が必要 |
| 標準`IMM_LOOKUP_*` | STARTのmaster応答のみ。標準lookupの候補をIPCへ出さない | 同じ`CandidateList`へ変換可能な設計 | 現在のBasicAux経路と混在させない。AUX無効経路の兆候はあるが主経路の代替として未検証 |
| status・入力モード・変換ON/OFF | 未export | `subMode`, V2のsubModeLabel/Icon、`StatusArea`＋`Action` | FcitxのIME有効状態とATOK内部モードは別。表示・操作のプロトコル調査が必要 |
| focusとIME切替 | FOCUS、BasicAux所有再登録。初回TriggerOn | `activate/deactivate`＋contextごとの状態 | addonは単一context限定。focus変更と変換取消しは同一ではない |
| frontend reset | RESET要求なし、ResetSCは既存試験でno-op | `InputMethodEngine::reset` | 意味の対応が未解決。現在は接続を停止。hideや画面クリアを取消し成功としない |

Fcitx5はAPIを提供するが、すべてのUI pluginが同じ表示・操作を提供する保証はない。
`CandidateWord::select`はクリック等の選択通知の受け皿で、数字／矢印キーの割当を
宣言するだけで全キー処理が自動完成するものではない。

### ページ方式に関する設計上の注意

`CommonCandidateList`は自分が保持する候補全体のページングに向く。現IPCはLEの現在pageだけを
送るので、単に9候補を追加してもLEの次pageは取得されない。
**LE駆動のCandidateList＋PageableCandidateList**を用意する案が自然。
ページ操作はLOOKUP要求をqueueし、新しいSNAPSHOTが来てから表示を更新する。

クリック時にはcontext、focus、visible、sessionと表示pageの鮮度を再検査する必要がある。
wireにはpage世代番号がないため、古いUI callbackが更新後の同じordinalへ誤って作用しないよう、
少なくともaddon側で表示世代を管理して古いcallbackを拒否する設計が必要。
さらに先行KEYが未完了なら、その後で候補が変わり得るため表示世代だけでは足りない。
初期案はtransaction待機中の候補操作を拒否し、DONE後のsnapshotで再び操作可能にする。
連打・ページ要求の重複を抑え、KEY／LOOKUP／COMMITの既存直列順序を維持する。

## 4. 製品GUI／ツールの対応表

外部資産基準path: `investigation/root/opt/atokx3/`。製品本体はリポジトリへコピーしない。

| コンポーネント | 静的に確認した役割・依存 | Fcitxとの接続案／未確認事項 |
|---|---|---|
| `lib/client/atokx3auxd` | ELF32。X11、libiiimp.so.1、libiiimcf.so.3。IIIMF context／AUX Get/Setを使うimport、各xaux名、AuxdToServer等の文字列 | 既存UIの仲介役である証拠。現在の独自socketとは別。正確な起動引数・接続設定・routingは未調査 |
| `lib/client/xaux/BasicAux` | ELF32 GTK2/X11＋IIIMF。lookup／パレット等のクラス名、AUX処理 | 基本候補はFcitx UIで置換する案。BasicAuxの全機能を候補一覧だけで代替できるわけではない |
| `lib/client/xaux/PropertyAux` | ELF32 GTK2/X11＋IIIMF。設定・スタイル取得、キー／ローマ字、辞書set保存等のAUX応答処理 | 設定GUI自体は存在。既存画面の再利用には通信bridgeや互換層の検討が必要。独立起動・保存の成功は未確認 |
| `lib/client/xaux/DicUTAux` | 同上。辞書検索、登録、削除、作成、poll応答等の名前 | 辞書GUI自体は存在。server側操作と長い応答／pollを調べる必要。既存LOOKUPだけでは扱えない |
| `lib/client/xaux/RegWordAux` | 同上。user情報、辞書set、単語登録等のAUX応答処理 | 単語登録UI。FcitxのActionは起動操作に使えるが、登録本体の代替APIではない |
| `lib/client/xaux/CharPaletteAux`, `ClickPaletteAux` | ELF32の実行ファイルの存在を確認 | 機能名に対応する製品ヘルプあり。今回DT_NEEDED／通信詳細は個別確認していない |
| `bin/atokx3diccvttool`, `atokx3stycvttool` | ELF32。DT_NEEDEDにGTK／X11／IIIMFなし。前者はlibdlを含む | 辞書／スタイル変換tool。DicUTAuxとは別。動的ロード依存や実際の動作は未確認 |

製品ヘルプはプロパティ・辞書ユーティリティの起動をATOKパレット／メニューから案内し、
プロパティにはCtrl+F12も案内している。独立したコマンドライン起動手順は、今回読んだ
起動説明にはなかった。これは直接起動不能の証明ではない。

旧GUIが動く場合もGTK2/X11のため、Wayland session上ではXWaylandが想定経路となる。
今回GUI起動していないので、その動作を確認したという意味ではない。
Fcitx5の`getConfigForInputMethod/setConfigForInputMethod`は設定schemaのAPIであり、
製品GUIや独自AUX通信をそのまま読み込む仕組みではない。

## 5. 推奨する次の作業（実装は今回行わない）

1. **基本候補UI**: visibleに従う一覧、LEの現在候補、クリック確定、次／前page。
   現wireのまま単一contextで始められる。表示世代・非同期操作を含むheadless試験を先に行い、
   利用者がKate Waylandで実表示・クリックを確認する。
2. **キー／表示情報の拡充**: Backspace等の正しいIIIMF mapping、候補注釈・文節feedback。
   transportへ追加する情報の意味を観測してから拡張する。
3. **旧設定／辞書GUIの通信調査**: 起動とAUX登録・交渉、通知宛先、user／desktop対応、
   Get/Set要求・応答、ファイルアクセス先を調べる。再利用か新UIかはこの結果で決める。
   将来の動的試験もfresh store内のみ。実ホーム・ユーザー辞書には接続しない。

複数context・resetも常用化に必須だが、候補UIと同じ変更へ詰め込まない。
終了処理／crashの調査は従来どおり保留。

## 6. 確認先と調査方法

- ローカル実装: `src/host/atok_adapter.c`、`src/host/le_host.c`、
  `src/fcitx5/engine.cpp`、`src/fcitx5/protocol.h`、`docs/ipc-v1.md`。
- 既存実LE証跡: `docs/evidence/REPORT.md` の候補選択・AUX交渉・2session試験、
  `docs/evidence/probe-original.md`、`docs/evidence/host-prototype-original.md`。
- 製品ヘルプ（外部、CP932をdecodeして確認）:
  `doc/help/at09_other/aw_start_tool.html`、`at08_subindex/pr_how.html`、`ut_how.html`。
- `file`でELF形式を確認。既存`atok-x3-fcitx5:resolute` container内の
  `readelf -d`、`readelf --dyn-syms --wide`、`strings`で静的調査。
  network無効、read-only rootfs、外部client資産read-only mount。製品は実行していない。
- Fcitx5上流はMCPのページ取得で以下の5.1.19ヘッダを確認（転載・vendorなし）:
  - https://github.com/fcitx/fcitx5/blob/5.1.19/src/lib/fcitx/candidatelist.h
  - https://github.com/fcitx/fcitx5/blob/5.1.19/src/lib/fcitx/inputpanel.h
  - https://github.com/fcitx/fcitx5/blob/5.1.19/src/lib/fcitx/inputmethodengine.h
  - https://github.com/fcitx/fcitx5/blob/5.1.19/src/lib/fcitx/action.h
  - https://github.com/fcitx/fcitx5/blob/5.1.19/src/lib/fcitx/statusarea.h
  - https://github.com/fcitx/fcitx5/blob/5.1.19/src/lib/fcitx/text.h

全シンボル表・逆アセンブル・製品ヘルプ本文は収録しない。ここでは役割と確認結果だけを要約した。
