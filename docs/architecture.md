# 実装の境界

予定する構成：

```text
Kubuntu / Fcitx5（64bit C++ addon、未実装）
             │ ローカルIPC（未実装）
             ▼
32bit C LE worker（独立worker化は未実装）
  ├─ src/host/atok_adapter.c: 候補・preedit・focus・公開AUXイベント
  └─ 外部ATOK X3 LE/core・辞書（別途利用者が用意）
```

今動かせる実行形式は `tools/probe/le_probe.c` の診断ホスト。LE ABIと参照IML実装
は外部IIIMF treeに依存するため、単にadapterをコンパイルしてFcitx5へ登録できる
段階ではない。診断コードのinterposition、ログ、固定試験sequenceを本番へそのまま
持ち込まないこと。

アダプターはsessionごとにcaller-owned objectを持ち、候補／preeditをコピーする。
commitはLE命令からだけ出力し、選択文字列から生成しない。要求構造体は自己参照
pointerを持つので構築後に移動せず、同期SendEvent完了まで保持する。
出力callbackの引数は借用値で、IPCへ渡す場合はcallback内でコピーする。

実LEの2session試験では同一desktopのBasicAux所有を明示的に切り替えている。
汎用的なAUX所有sessionの分離や並行dispatchは未確認。

今後：独立worker化→長さ検証付きIPCとsession ID→64bit Fcitx5 addon。
候補コメント／属性、reset意味付け、通常GUI機能の全互換は未実装。
ResetSCはこのLEではno-op。focus喪失／hideを変換取消しと混同しない。
終了・クラッシュ課題は保留中で、実運用の安定性を保証していない。
