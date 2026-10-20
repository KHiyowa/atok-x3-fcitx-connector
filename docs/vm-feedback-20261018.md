# VM検証フィードバック／開発環境への引き継ぎ（2026-10-18）

対象: Ubuntu 26.04.1 / Fcitx5 5.1.19、KWin Wayland＋XWayland。
利用者の「再度落ちた」「辞書ウインドウがない」「開発環境で修正する」依頼に対する調査。
この調査ではソース修正・再インストール・Fcitx再起動・入力設定変更を行っていない。

## 結論

1. **今回新しく確認できたのはworker切断であり、SIGSEGVの新しいstack traceは取得できていない。**
   23:38:09にアドオンがworker切断を記録、調査時のFcitx5 PID18392は生存、workerは不在。
   新coreは無い。古いcoreの通知が再ログイン後に大量再表示されているので混同しないこと。
2. **10秒IPC無通信でworkerがEXIT10になる経路を隔離実LEで再現した。**
   ただしFcitx側には2秒heartbeatがある。実GUIの今回の切断原因だとはまだ断定できない。
3. **DicUT（辞書ユーティリティ）はmain由来で実装済みだが、installed/native経路には未統合。**
   メニュー登録がfresh trial向け環境変数に依存し、workerもnative storeでCREATE_DICUTを拒否する。
4. **確認時のGitHub mainには追従済み。** 現HEADはmainの子孫で、単なるmain取り込み忘れではない。
   開発環境の未push変更・別ブランチまで一致するかは、このVMからは不明。

## 1. バージョンと配置

- checkout: `investigation/installer-staging`
- HEAD: `3b33cd0c47ba54114b1218681243e433a965ab50`
  (`feat: install genuine GTK2 settings with native worker integration`)
- main / origin/main: `1ec24b1f2597ba3c3c241a145bca5ee4d4a80d28`
  (`feat: integrate DicUT dictionary utility and XIM input`)
- `git merge-base --is-ancestor main HEAD` → EXIT0。
- `git ls-remote origin refs/heads/main refs/heads/investigation/installer-staging` でも上記2hashを確認。
  fetch/merge/resetは行っていない。
- HEADに加えて、このVMで行った固定probe identity修正が**未コミット**で載っている。
- 再インストール済みworker SHA256:
  `1eae7714eb40c98708087e7d1c8a7c8c07990af57ee8e9d8745175a8f1d39a36`
  (`build/worker/atok-worker` と `/usr/lib/x86_64-linux-gnu/atokx3/atok-worker` 一致確認済み)
- addon SHA256: `3ddb0062832437441cef049e00b11e30825b5cfac0d700e2ef8839728e803848`
  (`/usr/lib/x86_64-linux-gnu/fcitx5/atokx3.so`)
- PID18392のmapsに同addonが載り、`(deleted)` 表記なし。

## 2. 今回の時系列とstack traceの扱い

ユーザーjournalの抜粋（JST）:

```text
23:36:01 PID14288: Fcitx 5.1.19 -- Get Signal No.: 15
23:36:01 PID14288: Unloading addon atokx3
23:36:15 PID18392: ATOK installed settings GUI endpoint ready: /run/user/1000/atokx3/aux.sock
23:36:15 PID18392: Loaded addon atokx3
23:36:41 PropertyAux[18914]: Started
23:37:05 PropertyAux[18924]: Started
23:37:19 PropertyAux[19011]: Started
23:37:29 PID18392: ATOK PropertyAux requires initialized idle input session
23:37:36 PropertyAux[19016]: Started
23:37:51 PropertyAux[19024]: Started
23:37:59 systemd: Kate service resource accounting (CPU 1.158s / wall 1m36s)
23:38:09 PID18392: ATOK isolated prototype disabled: worker disconnected; pending requests discarded
```

- 23:36:01のtraceはログアウト時の**SIGTERM (15)**。SIGSEGVではない。
  `poll → libxcb xcb_wait_for_reply → libclassicui → libxcb → EventLoop` のsignal traceが出ている。
- 23:37:14～15のDrKonqi通知はPID11528・14356および調査用worker等の**以前のcoreの再表示**。
- 23:39のApport表示／アップロードも以前の `.crash` を処理している。新クラッシュ時刻ではない。
- 調査時（23:41以降）の `coredumpctl list` に23:38前後の新coreは無い。
  最新entryは23:19:30のコンテナunit assert（PID17032、SIGABRT）。
- `journalctl -k --since '2026-10-18 23:30:00' --grep='segfault|atok|fcitx|trap|oom'`
  は該当なし。新coreがないことだけでSIGSEGV不発生とは断定しない。

### 保存されている旧SIGSEGV（今回の切断とは区別）

**Fcitx5 PID11528、22:52:02**:

```text
#0 ?? (heap上を実行、SegvReason: executing writable VMA [heap])
#1 fcitx::InputContext::frontendName() const      libFcitx5Core.so.7
#2 ??                                          fcitx5/libxim.so
#3 fcitx::Instance::postEvent(fcitx::Event&) const
#4 fcitx::UserInterfaceManager::flush()
```

`/var/crash/_usr_bin_fcitx5.1000.crash` のDateは22:52:02。ファイルmtimeが23:06であっても、
23:05のworker crashと同時発生と扱ってはいけない。先のREPORTの「同時刻／同時に残っていた」という
記載は、同時発生を立証するものではない（この調査で訂正）。根本原因は未確定。

**旧worker PID14356（23:05）／PID15230（23:10:55、隔離再現）**:

```text
strlen(NULL) ← strdup
← CManager::CManager(char*, NSIO_MNG*, NSIO_FLAG)    atokx3core.so
← ATOKCtxtCreate ← ATOKopen ← CreateSession
← CAtokEngineCoreMng::CreateSC / CSessionMng::CreateSC  atokx3.so
← host_create ← dispatch ← main
```

固定 `probe` identityとpasswd lookupの不整合によるもの。修正・再インストール済み。
現 `/var/crash/...atok-worker.1000.crash` はDate=23:10:55、`/tmp/opencode/repro-worker-crash-20261018`
を指す**旧再現実行**。元の23:05版はこの先行再現時にApport側で置換されており、同じファイルを
元報告の不変証跡と扱わない。PID14356のsystemd coreは残っている。
今回の調査では `.crash`／coreを書換えていない。

## 3. 切断の調査候補（修正は開発環境で）

`src/worker/main.c:699–717`:

- accepted socketへ `SO_RCVTIMEO=10s`, `SO_SNDTIMEO=10s` を設定。
- `src/ipc/wire.c:11–20` はreadのEINTRだけ再試行。EAGAIN/EWOULDBLOCKは-1を返す。
- `wire_read` が-1ならmainはstatus=10、`host_close()` 後 `_Exit(10)`。
- これはsignal crashではなく、coreを残さない終了になり得る。

隔離実LE再現（製品ro・repo ro・network none・UID1000 `vmtester`、tmpfs fresh native store）:

```text
CREATE → DONE成功 → 追加IPCを送らず待機
IPC_DIAG stage=read_end ... result=-1 errno=11
IPC_DIAG stage=disconnect ... result=10 errno=11
after CREATE with no further IPC: exit=10 elapsed=10.41s
```

診断スクリプトはVM一時領域 `/tmp/opencode/account-idle-investigation-20261018.py`。
`build/worker/atok-worker` とscratch installの実LEを使用。実home storeには接続していない。
これは「無通信で落ちる経路」の再現であり、実GUIの23:38:09の原因確定ではない。

`src/fcitx5/engine.cpp:221–225` には2秒heartbeatがあるが、
`created_ && session_ && client_.alive() && !client_.busy()` のときだけSTATEを送る。
context破棄／セッション寿命／GUI開閉／heartbeat停止とsocket受信timeoutの整合性を優先して調べる。
Kateの終了記録と切断ログは約10秒差だが、workerの最後のread時刻がないため因果は未確定。
`Engine::failure` (`engine.cpp:349–356`) はfailed_を立て、以後activateも戻るため、
worker切断だけでATOKが使えなくなる。切断理由ログだけではexit code／signalを区別できない。

開発側で追加取得すべきもの:

1. workerの最後の要求種別・時刻、read errno、host_close前後、waitpidのexit/signal情報。
2. focus離脱／Kate終了／GUI開閉時のheartbeatとsession lifecycle。
3. 無通信10秒以上＋context破棄／再生成を含む長めの回帰試験。
4. 真のSIGSEGVが再現した場合は、その時刻・PID・Build IDを合わせたcore/backtrace。
   旧coreを現在の置換済みworkerだけで解析するとソース／binaryが不一致になる点にも注意。

## 4. 辞書ユーティリティが出ない理由

「辞書ウインドウ」はここではDicUTの登録／一覧GUIとして調査した。

- main `1ec24b1` にDicUTのXIM入力・GUI経路がある。現HEADはその子孫で、
  `src/fcitx5/engine.cpp:136–154,269–276` にメニュー登録／起動コードが残る。
- 登録には `ATOK_FCITX_ALLOW_ISOLATED=1`, `ATOK_DICUT_ALLOW_INITIAL_VIEW=1`,
  `ATOK_AUX_SOCKET`, launcher/session/python、DISPLAY/XAUTHORITY等のfresh trial環境が必要。
- installed settingsの自動検出はPropertyAux用で、このDicUT登録条件を満たすものではない。
- `src/worker/main.c:579` は `host_native_mode()` の場合CREATE_DICUTを明示拒否する。
  DicUT SET側もnativeを拒否しており、単にメニューを出す／環境変数を足すだけでは動かない。
- installerは純正client treeをコピーするので `/opt/atokx3/lib/client/xaux/DicUTAux` 自体はあるが、
  それとconnectorのlauncher・AuxService・native store用DicUT capabilityの統合は別。
- READMEの「辞書ユーティリティはメニューから起動」はfresh trialの説明。
  現HANDOFFにもnative store上のDicUT未対応とある。通常インストールの機能一覧としては紛らわしい。

開発側の対応範囲は「mainをmerge」だけでなく、installed DicUT launcher／metadata、
AuxService routing、native roleと保存policy、store ownershipとprofile読取、
GUI内XIM入力・元アプリへ復帰・再起動後辞書保持を含む統合。
native gateを外すだけの回避はせず、既存fresh roleとの分離・安全検査を維持する。

## 5. 開発環境へ持ち帰るもの

このVMのアカウント修正は未コミット。`git diff` **だけでは未追跡の新規ファイルが含まれない**。

- 既存ファイル変更: `src/host/le_host.c`, `src/worker/main.c`,
  `tests/unit/test_native_gui_scope.c`, `tests/unit/test_native_store.sh`。
- 新規ファイル: `src/host/account.h`, `tests/unit/test_account.c`, `tests/ipc/check_account.py`。
- 文書: `README.md`, `docs/HANDOFF.md`, `docs/evidence/REPORT.md`, 本書。
- 固定probe修正で確認したのは隔離実LEの入力・確定・native GUI role Save/readback。
  実デスクトップの安定性・DicUT統合を保証するものではない。
- `.git`を含むrepo全体か、tracked差分＋上記新規ファイルを明示的に移送する。
  製品バイナリ・辞書・設定・core・実ユーザーデータはrepo／patchへ入れない。
- OS側の71ファイル・manifest `/var/lib/atokx3-fcitx/manifest.json` は再インストール後のまま。
  GTK2/i386依存、`/legacy`、ldconfig設定も先の承認済みinstall状態を保持。

修正優先度: **worker切断時の終了理由とlifecycle → installed DicUT統合 → GUI経路別回帰**。
