# fcitx5 SIGSEGV 調査（2026-10-28）

実施内容は既存のsystemd-coredumpと利用者journalの読み取り、および
GDBによるbacktrace・レジスタ・逆アセンブルの確認のみ。
core dump本体、生のjournal行、製品資産、ユーザーデータはGitへ収録しない。

この文書は原因解析の記録であり、コード修正は含まない。
修正は開発環境で行い、RED試験と隔離GUI検証を経て別commitで扱う。

## 結論

クラッシュはfcitx5本体や`libxim.so`の不具合ではなく、
ATOK addon側の**InputContext use-after-free**である。

`Engine::destroyContext()`が破棄中のInputContextに対して
`updateUserInterface(InputPanel)`を予約するため、fcitx5の遅延UI flushが
解放済みポインタを参照する。`libxim.so`は`InputContextFlushUI`の
watcherとして最初に`ic->frontendName()`を呼ぶため、backtrace上は
libximが落ちたように見える。死んだInputContextのfrontendは
`wayland`であり、XIMクライアントではない。

## 直接証拠

ホスト`/usr/bin/fcitx5`（Fcitx 5.1.19-1、build-id
`285dc18e13bbc65eaf8c850da1be41fbe3aa98e3`）のSIGSEGV 4件。
すべて同一のbacktraceで、faulting threadのstackにaddonのframeはない。

| JST | PID | boot ID prefix | 直前の`lifecycle destroy` |
|---|---:|---|---|
| 2026-10-28 23:16:37 | 7304 | `99a688c7` | 23:16:36.690 `tracked=1 frontend=wayland` |
| 2026-10-28 23:22:25 | 9264 | `99a688c7` | 23:22:24.560 `tracked=1 frontend=wayland` |
| 2026-10-28 23:24:08 | 10532 | `99a688c7` | 23:24:08.037 `tracked=1 frontend=wayland` |
| 2026-10-28 23:27:44 | 1960 | `9f27dfc4` | 23:27:44.482 `tracked=1 frontend=wayland` |

共通backtrace:

```text
#0  <heap address>                       n/a
#1  fcitx::InputContext::frontendName()  libFcitx5Core.so.7
#2  <watcher>                            libxim.so
#3  fcitx::Instance::postEvent           libFcitx5Core.so.7
#4  fcitx::UserInterfaceManager::flush   libFcitx5Core.so.7
#5  <deferred UI update>                 libFcitx5Core.so.7
#6  Fcitx event loop
```

PID 1960のcoreでのGDB確認:

```text
rdi (InputContext*) = 0x5ccde5e79e90   heap
vptr                = 0x5ccde5e06f00   heap（libFcitx5Coreのvtableではない）
vtable slot 0x10    = 0x5ccde5936500   heap（実行不可）
rip                 = 0x5ccde5936500
```

`frontendName()`の逆アセンブル:

```asm
mov (%rdi),%rax
mov 0x10(%rax),%rcx
call *%rcx
```

InputContextのメモリは解放後に別用途で再利用されており、vtableが
壊れている。PID 7304では壊れたvirtual callが返したポインタを
`strlen`が読んで落ちており、同じuse-after-freeである。

## 発生機序

fcitx5 5.1.19の`InputContext::destroy()`はイベントを同期dispatchする。
`Instance::postEvent`のフェーズ順は次のとおり。

```text
ReservedFirst → PreInputMethod → InputMethod → PostInputMethod → ReservedLast
```

1. `ReservedFirst`でcoreの`UserInterfaceManager::expire(ic)`が実行される
2. その後にaddonの`InputContextDestroyed` watcher（`PreInputMethod`）が実行される
3. `Engine::destroyContext()`が`clearPrediction()`を呼ぶ
4. `clearPrediction()`が`ic->updateUserInterface(InputPanel)`を予約する
   （`src/fcitx5/engine.cpp:1273`）
5. この時点では`destroyed_`がまだfalseのためイベントが受理される
6. dispatch終了後、InputContextはdeleteされメモリ解放
7. 遅延flushが`updateList_`から解放済みポインタを取り出す
8. `libxim.so`のwatcherが`ic->frontendName()`を呼びSIGSEGV

`UserInterfaceManager`は`InputContext*`を所有せず、`expire`も
`ReservedFirst`でしか走らない。destroy中にUI更新を再予約すると
期限切れにできない。`Engine::destroyContext()`の
「destroy中はUI workを予約しない」というコメント
（`src/fcitx5/engine.cpp:1727`）に、その上の`clearPrediction()`が
違反している状態である。

## 導入時期

`clearPrediction()`内のUI更新は`473b915`（2026-10-27）で追加された。
同種の誤りは2026-10-05時点の`destroyContext()`にもあり、
当時は`clearPanel()`が同じ`updateUserInterface()`を呼んでいた。
2026-10-05のcrash証跡と今回のcoreは同じbacktraceであり、
同一設計ミスの再発として扱う。

最新commit `f9b0e59`はdocs追加のみで、クラッシュとは無関係。
クラッシュしたbuildは手動診断レポート時点の`573faa4`。

## 修正方針（開発環境で実施予定）

- destroy経路では、InputContextをunwatchした後にUI非依存の予測状態破棄を行う
- または`clearPrediction()`にUI更新を行わないdestroy専用variantを用意する
- `clearPanel()`を含め、破棄中・破棄後のInputContextへ
  `updateUserInterface()`を予約しないことをテストで固定する
- `InputContextDestroyed`後にUI更新がqueueされないRED試験を追加し、
  DockerのC32と隔離Xvfb GUIでdestroyを再現して確認する

## 範囲と未確定

- 4件のcoreはすべて同一backtraceで、destroyの直後に発生したことを確認した
- 死んだInputContextのfrontendは`wayland`。XIM固有の問題ではない
- `libxim.so`は最初に`frontendName()`を呼ぶwatcherであり、原因ではない
- fcitx5 5.1.19のInputContext寿命設計自体が脆弱ではあるが、
  今回の期限切れ登録はaddon側の契約違反として扱う
- 修正後の再発防止・隔離GUI確認は未実施
- 2026-10-05の証跡と同一原因と判断するが、当時のbinaryの再現試験はしていない
