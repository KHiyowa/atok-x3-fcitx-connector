# GUI試験準備ツールのDocker検証

`ATOK_EXTERNAL_DIR=… sh tools/docker/check-gui-trial.sh` の出力を保存。
ホストのGUI・通常設定・session busは試験コンテナへ渡していない。
`check.log` は初回成功、`check-final.log` は停止操作の検証も追加した結果。
backup有無、private directory、元設定不変、一時profile／addon検索、fresh store起動、
headless実LE入力、single-use拒否、SIGTERMと時間上限での停止を確認する。
通常アドオンを無効にしたheadless Instanceのkeyboard-us警告は従来試験と同じ。
実GUI入力成功を示すログではない。個人backup・製品資産は収録しない。
