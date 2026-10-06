# 単独XKB symbolsファイル対応

利用者の絶対パス指定に対し旧loaderがsymbols形式を拒否していたことをtrialログで確認。
完全なkeymapだけでなく、単一の名前付きxkb_symbols定義を標準XKB部品と組み合わせて読む。
複数定義は曖昧なので拒否し、従来の完全keymap形式も維持する。

- `fcitx-tests.log`: 通常／ASan/UBSan、symbols構文、コメント処理、複数定義拒否、設定保存・復元。
- `userfile.log`: 利用者が指定した既存ファイルをDockerへ読取り専用mountしてcompile。
  A=ち、US grave位置=濁点、US backslash位置=ろを確認。ファイル内容は証跡へコピーしない。
- `integration.log`: 模擬symbols配列をFcitx設定APIで指定し、実LEへかなを入力。

実機の配列ファイル・設定・稼働中trialは変更していない。
新addonでのFcitx設定GUIによる保存・再表示は利用者確認待ち。
