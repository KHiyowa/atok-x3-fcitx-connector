# ATOK X3 staging／installer調査（Fcitx登録前）

> Historical investigation: sections and saved logs below describe the earlier source snapshot,
> including its then-existing Qt settings/broker. They are not evidence those components exist or
> work on current main. The current-main port is recorded at the end and in
> `docs/evidence/REPORT.md`.

調査ブランチ: `investigation/installer-staging`（開始点 `b784317`）

対象: 元インストーラ・更新の静的調査、専用ステージ試作、fresh storeの隔離動作確認。

**ホストへの配置・パッケージ導入・Fcitx登録は実施していない。**

## 結論

元のセットアップスクリプトや`dpkg`/`rpm`更新を使わずに、ATOK LEと必要なATOKランタイムを
専用prefixへ配置すれば、既存の隔離workerは動作する。試作 `tools/package/stage_runtime.py` は
製品バイナリを含む外部tree、検証済みの外部schema/policy、ビルド済みconnectorから、以下を新しい空のstageへコピーする。

```text
<stage>/usr/lib/iiim/le/atokx3/atokx3.so
<stage>/etc/opt/atokx3/*
<stage>/opt/atokx3/lib/server/*
<stage>/opt/atokx3/share/**
<stage>/usr/lib/fcitx5/atokx3.so
<stage>/usr/share/fcitx5/{addon,inputmethod}/atokx3.conf
<stage>/usr/share/atokx3/kana-us-mac.xkb
<stage>/usr/lib/atokx3/tools/**
<stage>/usr/share/atokx3/settings/{schema.json,policy.bin}
```

ATOKのserver `.so`だけでは足りない。LE module、設定ファイル、system dictionary等の`share`
データも必要である。辞書／設定を含む全`share`を現段階では残す（runtime依存を特定した縮小は未実施）。
`bin`・`sbin`・vendor installer・help文書・IIIMF本体はstageへ含めない。

更新tarの実行・`/`への展開は行わず、許可リストの`atokx3core.so`と`atokx3de.so`だけを
stage内へ重ねる。提供されたbaseとupdateのこの2ファイルはSHA-256が同一で、今回のartifactでは
byte差分なし。これはそのファイルペアに限る結論で、更新全体が無変更という意味ではない。
updater tarには追加helpとclient AUX実行ファイルも含まれるが、今回のLE hostで使わないためstageしない。

実際のホストへ配置するpublisher、rollback／uninstall、依存ライブラリ導入、権限設定、ライセンス確認、
system Fcitx登録は未実装。stage toolは**インストーラではなく**、既存destinationを拒否する検証用prototype。
symlink sentinel試験もstage隔離の確認であり、実ホスト `/opt/run` を触るインストール試験ではない。

## 1. 既存インストーラ／更新の確認

実行せず、スクリプトと外部媒体のpackage/archive metadata・file listingのみを確認した。

- Debian本体の`setupatok_deb.sh`はrootを要求し、既存IIIMF/ATOK init scriptをstop/remove、
  `dpkg --get-selections`からIIIMF群を列挙し、`dpkg -P --force-depends`で削除可能。
  その後IIIMF packagesを`dpkg -i --force-depends`し、GTK2 module cacheを再生成してからATOKを導入。
- Debian版ATOK packageのDependsにも`iiimf-client-lib`と`iiimf-protocol-lib`を宣言。
  ただしdata-only extractならpackage managerの依存解決／postinstは実行されず、今回のworkerは動く。
- updaterのDebian scriptはIIIMF server/GTK packageをdpkg install後、ATOK update tarを`tar ... -C /`。
  tar版scriptもIIIMF tarballをrootへ展開し、最後にATOK update tarを`/`へ展開する。
- ATOK update tar file listは`./opt/atokx3/...`配下（server libraries、client AUX tools、help文書等）。
  `/opt/run` memberもsymlink/hardlink entryも見つからなかった。媒体と展開済みscriptを全文検索しても
  `/opt/run` literalは見つからず、**申告された元インストーラの`/opt/run`破損条件そのものは再現・特定できていない**。
  `/opt/run`がsymlinkであるホストへvendor script/packageを実行する根拠にはならず、引き続き禁止。
- 本体ATOK Debian data payloadにはLE `.so`、`/etc/opt/atokx3`、多数のserver `.so`、辞書等がある。
  control archiveは`control`, `md5sums`, `conffiles`のみ（maintainer scriptなし）。
- Debian package metadataのIIIMF version文字列は現行dpkgのversion構文に合わず、`dpkg-deb -f`が失敗する。
  これもvendor package managerの実適用を選ばない理由の一つ。data extraction/listingは成功した。

主要artifact:

| artifact | SHA-256 |
|---|---|
| ATOK base `atokx_20.0-3.0.0_i386.deb` | `22abf9b72976bf6d61c412ee7c36ddb59d35b8cd726910517c750a142300f27e` |
| ATOK update `atokxup-20.0-3.0.0.i386.tar.gz` | `3516bcfe458932a1a654ea86c3608193cb75d5664b090287013a0125ddb6b0ed` |

（hashは外部media照合用。媒体や製品asset自体はrepoへ収録しない。）

## 2. Payload／依存の対応

既存fresh-store workerに必要な実証済みpayload:

| source (outside repo) | staged location | 理由／結果 |
|---|---|---|
| `root/usr/lib/iiim/le/atokx3/atokx3.so` | `usr/lib/iiim/le/atokx3/atokx3.so` | LE entry point。stageからロード成功 |
| `root/opt/atokx3/lib/server/*.so` | `opt/atokx3/lib/server/` | engine/config/dictionary runtime dependencies |
| `update/opt/atokx3/lib/server/atokx3core.so`, `atokx3de.so` | 同名をoverlay | updaterの明示allowlist。提供baseとのhashは同一 |
| `root/opt/atokx3/share/**` | `opt/atokx3/share/` | original設定・system dictionaries等。stageから変換成功 |
| `root/etc/opt/atokx3/**` | `etc/opt/atokx3/` | client/server config。stageから変換成功 |

IIIMF daemon (`iiimd`)、IIIMF package database、GTK2 module registration、init scriptsは不要。
この範囲は現行custom LE workerの実証であり、一般のATOK UI・辞書メンテナンスツールの必要物を
網羅しない。`share`を辞書単位まで最適化する作業は保留。

## 3. Dry-run／symlink安全境界

`stage_runtime.py EXTERNAL_DIR NEW_STAGE_DIR --dry-run`でcopy計画を表示し、通常実行は以下を実装:

- external assets、stageともrepository外。stageは元製品treeと非重複。
- stage destinationは未存在でなければ拒否し、既存データを上書きしない。
- 入力のATOK runtime directory treeにsymlinkがあれば拒否。
- 固定された相対directory/fileだけを新規stageへコピーし、updateはcore/deの2 basenameに限定。
- `/opt/run`、Fcitx設定、ホストpackage databaseに一切アクセスしない。
- stage rootにtext `STAGING-MANIFEST.txt`を書き、最終hashとbase/update provenanceを記録。
- `--dry-run`は入力・pathを検査した後にcopy/overlay先とfile countを表示し、destinationを作らない。

Docker内の`tests/package/check_stage.py`は、dry-run不変更、実DEB data payloadが既存展開treeと一致すること、
update tarにsymlink・`/opt/run` memberがないこと、core/deだけが許可リストにあることを確認。
さらに`simulated-host/opt/run -> sentinel`を作ってstage作成前後のsymlinkとsentinel内容を照合し、
stage作成が既存prefix外のsymlink先を変えないこと、存在済みstage destinationを拒否することを確認した。

このtestは実ホストへの安全なpublishを実証していない。今後のpublisherでは、`/opt`直下のsymlinkと
各componentを`lstat`/`openat(O_NOFOLLOW)`相当で検査し、既存pathを推測でmkdir/copyしない。
package manager ownership・既存ATOK検出・rollback・所有者/permissionsを決めるまではroot install禁止。

## 4. 隔離stageでの動作確認

生成場所 `/tmp/opencode/atok-staging-final`（repo／original product tree外）。54 files、89,992,116 bytes。
ATOK `share`, server `.so`, LE `.so`, configのみ。製品mountはDocker内read-only、network無効、
user storeは毎回fresh tmpfs。stage側payloadから以下を実行した。

- 通常の実LE＋headless Fcitx回帰: commit、Esc、長時間heartbeat、backspace、候補・文節・用例等PASS。
- `--reset`: inline preedit、取消し／focus復帰／即時再入力、6ケースPASS。
- package dataと展開済みbase treeの代表ファイルhash一致、core/de update overlay一致、
  `/opt/run` symlink sentinel保護、既存stage destination拒否PASS。
- 128 MiBの一時tmpfsではstage全体copy中に容量不足。512 MiBへ増やしてtest再実行しPASS。
  これはtest harness容量の調整であり、製品障害ではない。

headless試験であり、ホストinstall、権限・system loader cache、GUI、Wayland、system Fcitx登録は未試験。
GUI成功済みの既存trialと、今回のstage payloadでのGUI成功を混同しない。

## 今回の実行方法

```sh
ATOK_EXTERNAL_DIR="/absolute/path/to/investigation" sh tools/docker/check-stage.sh
SETTINGS_DIR=$(python3 tools/settings/trial_assets.py resolve "$ATOK_EXTERNAL_DIR")
python3 tools/package/stage_runtime.py "$ATOK_EXTERNAL_DIR" /tmp/opencode/atok-stage-new \
  --addon "$PWD/build/fcitx5/atokx3.so" --settings-assets "$SETTINGS_DIR" --dry-run
python3 tools/package/stage_runtime.py "$ATOK_EXTERNAL_DIR" /tmp/opencode/atok-stage-new \
  --addon "$PWD/build/fcitx5/atokx3.so" --settings-assets "$SETTINGS_DIR"
ATOK_EXTERNAL_DIR="$ATOK_EXTERNAL_DIR" sh tools/docker/check-fcitx5-real.sh --stage /tmp/opencode/atok-stage-new
ATOK_EXTERNAL_DIR="$ATOK_EXTERNAL_DIR" sh tools/docker/check-fcitx5-real.sh --reset --stage /tmp/opencode/atok-stage-new
```

最後の2 runnerはtrusted Docker controllerを使うが、workerへ渡す製品tree/stageはread-only、
network無効、user dataはfresh tmpfs。`stage_runtime.py`自体は製品assetを読むだけで、host installしない。

## 6. システムinstaller prototypeと通常worker経路（2026-10-06追記）

利用者確認の範囲（system-wide配置、profileは自動編集せず、ATOK選択はユーザー操作）に合わせ、次を追加した。

- `tools/package/build-installer-bundle.sh` は既存Docker image内でFcitx addonと32-bit native workerをbuildする。
- `tools/package/install_system.py` は標準でdry-run。元setup scriptやup2 script、dpkg installは実行せず、base DEBを`dpkg-deb -x`でdata-only展開し、up2は許可したcore/deの二つだけを抽出する。
- 配置時は既存ファイル、非directory path component、symlinkを拒否し、専用manifestにfile hashを記録する。更新・uninstallは未実装。失敗時には今回作成したinode一致のファイルと空directoryだけをrollback対象とする。
- Fcitx addonはシステム共有pathへ登録するが、ユーザーのFcitx profileや環境変数、自動起動設定は編集しない。入力方法の選択は各ユーザーが行う。
- addonはFcitxプロセスと同UIDでnative workerを起動し、`$XDG_RUNTIME_DIR/atokx3`のprivate socketを使用する。Qt settings brokerも同directoryで起動し、終了時にworkerを停止する。
- installerのdry-runとapplyは使い捨てrootで検証。`/opt/run` symlink sentinelと既存Fcitxファイルを保持し、再適用とsymlink経由の書込みを拒否した。native 32-bit workerの同UID起動・実LE変換・IPC終了も隔離コンテナでPASS。

**これはまだ実機へ適用可能と保証した完成installerではない。** 次が未確認／未実装である。

- 実機の32-bitローダーおよび全共有ライブラリ依存の事前診断、Qt6/PyQt6依存の導入方法。installerはパッケージを導入しない。
- Kubuntu実機のFcitx ABIとの互換性、system path配置後のaddon loader、Qt GUI、native Wayland/XWayland入力。
- manifestを用いた安全なuninstall、upgrade、既存pathの所有者確認、署名・license/distribution review。
- system install自体は未実行。既存daemon・profile・/optの内容には触れていない。

検証コマンドは`make check-install`、`make check-native-worker`。後者はfresh container storeとread-only product mountを使う。addon CMake回帰もDocker内で2/2 PASS。

### `/var/run`に関する訂正

利用者からの訂正により、既知のvendor installer問題は`/opt/run`ではなく、Ubuntuで通常`/run`へのsymlinkである
`/var/run`をtar展開が置き換えてしまう事象と確認した。従来の`/opt/run` sentinel試験は対象を誤っており、
この不具合に対する保護の証拠にはならない。

今回のinstallerはvendor setup/up2 scriptを実行せず、base DEBの`dpkg-deb -x`を一時scratch内にだけ行う。
実際のbase data DEBとup2 tarを一覧確認したところ、どちらにも`var/run` memberはなかった。さらにstageへコピーするのは
`/opt/atokx3/lib/server`、`/opt/atokx3/share`、`/etc/opt/atokx3`、LE本体、およびFcitx用payloadに限定され、
`/var/run`は最終配置対象に含まれない。`check_stage.py`と`check_install.py`のsentinelも`/var/run -> /run`へ修正した。
したがって今回確認したscript経路ではホストの`/var/run`を上書きしない設計だが、実ホスト適用は依然未実施。

## 5. addon／Qt6設定UI／かな配列の同梱（2026-10-06追記）

利用者確認に基づき、独立addonが2つあるのではなく、以下を一体の「Fcitx addon一式」としてstage対象に追加。

- 64-bit `atokx3.so`を`usr/lib/fcitx5/`へ配置。
- `addon/atokx3.conf`と`inputmethod/atokx3.conf`を`usr/share/fcitx5/`へ配置。
- Qt6/PyQt6設定クライアント（launcher、window、schema validator、IPC client）を`usr/lib/atokx3/tools/`へ配置。
- 検証済み外部`schema.json`／`policy.bin`を`usr/share/atokx3/settings/`へ配置。
- `kana-us-mac.xkb`を`usr/share/atokx3/`へ配置。これは独立addonではなく、atokx3 addonの設定が参照するsample。

生成schema/policyは製品由来なのでリポジトリには含めず、`--settings-assets`で外部の
`connector-settings/check-*`を指定する。`last-successful.json`とのhash一致を必須とする。
`--addon`はbuild済みmoduleを指定し、既定は`build/fcitx5/atokx3.so`。dry-runも全sourceとhash記録を検査する。

このbundleはpayloadの配置検証を含み、通常addonからprivate settings socketを作る実装を追加したが、PyQt6依存の導入と実機GUIは未検証。

更新stage `/tmp/opencode/atok-stage-bundle`は64 files、約90 MiB。Docker stage checkで配置物と
schema/policy/addon hash、dry-run、symlink sentinelをPASS。stage runtimeから通常実LE＋headless回帰と
reset 6ケースもPASS。別途既存Fcitx loader testでbuild addonのfactory/metadata loadをPASSし、stage addonは
build moduleと同一hashであることを確認した（stage prefixからのloader実行、およびQt GUI起動は未試験）。
証跡 `docs/evidence/installer-bundle-2026-10-06/`。

## 7. VM導入前の実装（2026-10-06）

利用者の判断で、まずKubuntu VMへ配置・GUI試験を行い、成功後に1.0.0、その後に実機へ導入する。
その前提として、通常workerの実UID名、専用XDG store、起動待ち入力の破棄、安全な撤去を実装した。

- native modeではLEに実UIDのpasswd名を渡す。`probe`のNSS fixtureは従来の隔離試験modeだけに残す。
- file-function APIの旧storeを `$XDG_DATA_HOME/atokx3/le-store`（未指定ならHOME配下の`.local/share`）へ
  振り替える。store/atokx3 namespaceは0700、親directoryをsymlinkなしで開き、同じstoreへの多重起動をlockで拒否。
- directory FDを基点にstoreの親をたどり、親への遡及、symlink、書込み対象のhardlink、store外への書込みを拒否。
  製品treeは読取りだけ。既存ATOK user dataを移行しない。vendor code全体のsandboxではない。
- 起動・初期入力方式読出し中のキーを保持し、reset/deactivate/context破棄で破棄。
  配信前にもepoch/focusを確認する。context破棄後のsession再作成と、native policy overrideの一致も修正。
- installerのdry-runも配置前検査を実行する。format2 manifestにhash/mode/device/inodeを記録し、
  uninstallは変更/置換を事前に検査したうえで配置物だけを削除。専用user dataとprofileは残す。
  ただし `/opt/atokx3/share/systemdic/` 直下の `.dic`/`.drt`/`.dar`/`.dxp`（大小文字問わず）は
  製品による更新・置換を許容し、manifest記載pathに限って削除する。symlink／hardlink／
  非regular fileは拒否し、削除直前に対象の同一性を再検査する。ほかの変更は従来どおり全件停止。
  in-place upgradeは未対応で、停止→撤去→再配置を使う。失敗時rollbackとumask077も試験する。

試験は全てDocker内、network無効・製品mount read-only・新規store。
UID1000/1234の通常ユーザー名による実LE変換と入力方式の保存/再起動復元、symlink/public store拒否、
通常/ASan/UBSanの起動待ち6ケース、従来のadapter/IPC/LE回帰、撤去/再導入を確認する。
実機やVMのGUIはまだ実施していない。手順は `docs/vm-install-test.md`、証跡は
`docs/evidence/vm-install-preparation-2026-10-06/`。

## Current-main port status (2026-10-15)

Current branch port is deliberately limited to installer/stage tooling and related packaging tests;
no old Qt settings/broker payload is staged. Current stage accepts product server/share/config/LE
assets and overlays only updater core/de, then places the current addon metadata and worker artifact.
The product client GTK path is not claimed to work as an installed client.

Synthetic-only Docker tests against `atok-x3-test:bookworm` passed: RED port tests (2), and isolated
installer CLI coverage for dry-run/apply/uninstall, manifest hash/inode checks, refusal after
modification/replacement, injected-copy rollback, symlink refusal, `/var/run` preservation, and
unrelated/user data retention. Tests use disposable `--root` below `/tmp/opencode`; no system-root
install was run. Product-asset stage validation and native worker/store integration remain pending;
this is not a runtime-ready installer. Saved logs and dated outcomes above are historical evidence,
not current-main reruns.
