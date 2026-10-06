# schema設定・Qt6・addon仲介の限定証跡

入力方法enumの縦切りだけを検証。製品schema／policy／全label一覧／バイナリは収録しない。
`results.log` は実行結果からの限定抜粋。REPORTと `docs/qt6-settings-trial.md` に
境界と再現手順を記載。製品実行はnetwork無効・read-only製品mount・fresh store。

原本:
- `build/docker/settings-check-20261006-retry.log`（統合runner成功）。
- `build/docker/settings-check-20261006-final.log`（追加負試験込みで全経路を再確認）。
- `tools/probe/property-d1a8f7a31c78-*.log`（5実行、全exit=0）。
- `build/ipc/settings-11fb95e71a28-*.log`、`build/ipc/qt-settings-*.log`、`build/ipc/broker-*.log`。
- 外部生成: `investigation/connector-settings/check-P646yhv9/schema.json` と `policy.bin`。
  最終再実行は `investigation/connector-settings/check-XVcjQZm9/`。

版: Debian bookworm worker、Python3.11.2／Qt6.4.2／PyQt6.4.2、
Ubuntu26.04／Fcitx5 5.1.19のheadless context。
Fcitxのkeyboard addon警告は `--disable=all` で自作Engineを直接試すfixtureのもの。
実際のホストFcitx・GUI経路を起動した証跡ではない。

初回統合runnerは既存CMake cacheの `/work` とmount先pathの不一致でビルド前に停止。
cacheは削除せず、ビルド用mount先を `/work` に統一してretryでPASS。
初回Qt実schema試験ではaliasされたsection/keyを全schema重複エラーとして拒否。
既知schemaの3組6行を確認し、表示は許可、書込みは曖昧keyを引き続き拒否する方式へ修正。

後続最終試験でschema合成fixture8件、Qt合成fixture4件がPASS。
実Wayland/XWayland、カナ実入力、任意項目の部分保存独立性、保存原子性、全context反映は未証明。
