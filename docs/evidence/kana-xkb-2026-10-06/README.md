# 標準XKBかな配列の連動試験

- `fcitx-tests.log`: Docker内ビルド・通常／ASan/UBSan・模擬startup保存値読込・回帰試験。
- `real-kana.log`: network無効、製品mount読取専用、新規tmpfsの実LE＋headless addon。
- `settings-suite.log`: Docker設定統合試験全体。新規隔離storeのみ。

設定連動の実LE試験は物理T/Y/D/左角括弧を入力し、読み「かんじ」、変換「漢字」、
確定を確認してからＲ漢へ復元。復元後のローマ字読みからの変換・確定も確認。
実機GUI／native Wayland／XWaylandの入力成功は未確認。
XKB標準配列を使用し、外部IIIMFのソース／対応表をコピーしていない。
