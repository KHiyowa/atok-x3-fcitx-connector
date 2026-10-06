# Fcitxネイティブかな配列設定

- `fcitx-tests.log`: 通常／ASan/UBSanのビルドと回帰、設定descriptionと保存・再起動、
  カスタムXKB読込・不正／巨大／NUL／FIFO／複数group拒否、雛形生成の上書き拒否。
- `integration.log`: Docker設定統合suite、実LE headlessでFcitx設定のA→かを確認。
  製品カナ漢へApply後にカスタム配列が使われ、Ｒ漢へ戻すとローマ字入力が可能。
  入力途中のFcitx配列変更は拒否。かな「かんじ」→「漢字」の変換・確定も確認。

製品設定用Qt窓を変更せず、Fcitx標準Configuration APIを追加した。
試験は専用Fcitx config directory・fresh store、実LEはnetwork無効・製品mount読取専用。
実機Fcitx設定ツールの表示・適用とfrontend経路別の入力は未確認。
コンテナ試験の失敗・再試行ログもbuild/dockerに残している。
