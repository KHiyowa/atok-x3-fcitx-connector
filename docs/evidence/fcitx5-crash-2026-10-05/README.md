# GUI trial crash調査（2026-10-05）

実施内容はユーザー再開指示による既存journalとsystemd-coredumpの読み取りのみ。
core dumpそのもの、Apport crash package、製品資産、ユーザーデータはGitへ収録しない。

## 直接証拠

ホスト `/usr/bin/fcitx5`（Fcitx 5.1.19-1、build-id
`285dc18e13bbc65eaf8c850da1be41fbe3aa98e3`）にSIGSEGVが2件。

| JST | PID | boot ID prefix | trial addon path |
|---|---:|---|---|
| 2026-10-05 17:27:15 | 10550 | `dbe20bce` | `/tmp/opencode/atok-gui-3fmL7wnU/addon/atokx3.so` |
| 2026-10-05 21:01:22 | 11580 | `af44d431` | `/tmp/opencode/atok-gui-f910YL7b/addon/atokx3.so` |

両coreで同じbacktrace:

```text
fcitx::InputContext::frontendName() const
fcitx5/libxim.so
fcitx::Instance::postEvent(fcitx::Event&) const
fcitx::UserInterfaceManager::flush()
Fcitx event loop
```

最新coreのfaultは`frontendName()+14`。対象関数でInputContext先頭からロードした値を
使ったdereferenceに失敗している。寿命切れ／破損の兆候ではあるが、発生源は特定できない。
custom addonはmappingされていたが、faulting threadのstackにaddonのframeはない。

## Docker workerとの時系列

各SIGSEGVと同秒に、対応する`atok-gui-*` worker container taskのdeleteをjournalで確認。
最新はworker container `atok-gui-4871b1677adf47b2a4e93a4ede1a22e2` が20:59:56 JST開始、
21:01:22 JSTに終了。先行trialも17:26:00開始、17:27:15 JSTに終了。

`tools/gui/start-trial.sh`はFcitxまたはworkerの片方が終了すると残る方を停止する。
従ってホストFcitxのcrash後にwrapperがworker containerを止めた動きと整合し、
workerが先に落ちたことを示すexit status／crash痕跡はない。ただしcontainerは`--rm`、
trial logsは`/tmp`にあり、その後のrebootで削除されたため、exit codeやlog末尾は回収不能。

## 範囲と未確定

- Fcitx5 daemonがSIGSEGVしたことと、Docker worker終了がそれに同期していることは確定。
- UI flush内のXIM/InputContext frontendName callまで特定。
- ATOK addonがInputContext lifetimeを壊した可能性、Fcitx/XIM側のlifetime issue、その他の原因は未分離。
- addonのdebug symbols、保存trial log、最後に行ったGUI操作、アプリ／frontend経路がなく、根本原因・修正は未決着。
- この証跡はホストFcitx crashの原因をIIIMF／ATOK製品本体と断定するものではない。
