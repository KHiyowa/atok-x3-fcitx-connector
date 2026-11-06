# 旧architecture（headless試作時代の履歴）

> この文書は文書整理前の `docs/architecture.md` の全文である。初期のheadless試作を前提とした記述であり、現行構成ではない。現行構成は `../architecture.md` を参照する。移動に伴い、リポジトリ内の相対リンクだけを調整し、本文は保存している。

# 実装の境界

予定する構成：

```text
Kubuntu / Fcitx5（64bit C++ addon、単一contextのheadless試作）
             │ ローカルIPC v1（Unix socket、試作）
             ▼
32bit C LE worker（GUIなし試作実装済み）
  ├─ src/host/atok_adapter.c: 候補・preedit・focus・公開AUXイベント
  └─ 外部ATOK X3 LE/core・辞書（別途利用者が用意）
```

独立workerは `src/worker/main.c`、LE呼出しは `src/host/le_host.c` と
`local_fop.c`、framingは `src/ipc/wire.c`。診断ホストも回帰比較用に残す。LE ABIと参照IML実装
は外部IIIMF treeに依存するため、単にadapterをコンパイルしてFcitx5へ登録できる
段階ではない。診断コードのinterposition、ログ、固定試験sequenceを本番へそのまま
持ち込まないこと。

アダプターはsessionごとにcaller-owned objectを持ち、候補／preeditをコピーする。
commitはLE命令からだけ出力し、選択文字列から生成しない。要求構造体は自己参照
pointerを持つので構築後に移動せず、同期SendEvent完了まで保持する。
出力callbackの引数は借用値で、IPCへ渡す場合はcallback内でコピーする。

実LEの2session試験では同一desktopのBasicAux所有を明示的に切り替えている。
汎用的なAUX所有sessionの分離や並行dispatchは未確認。

IPC試験は64bit Python→32bit workerで成功。現在は同期・1接続・最大16session。
`src/fcitx5/` は64bit C++ addon＋nonblocking IPC。DONEまでの直列queue、
限定キー変換、panel preedit、LE commit、元キー返却、障害時の無効化を試作。
実LEに接続したheadless単一contextを検証済み。詳細は `docs/fcitx5-prototype.md`。
候補一覧・クリック確定・ページ送りを追加し、実LEへのheadless接続で確認済み。
実環境user/config mapping、複数context、実GUI候補操作は次段階。
候補コメント／属性、reset意味付け、通常GUI機能の全互換は未実装。
ResetSCはこのLEではno-op。focus喪失／hideを変換取消しと混同しない。
終了・クラッシュ課題は保留中で、実運用の安定性を保証していない。
