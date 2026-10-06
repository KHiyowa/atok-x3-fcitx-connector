# Fcitx側のかな配列設定

ATOK本体の設定窓とは独立した、connectorのFcitx標準設定。
ATOKの「カナ漢」では選択した配列を使用し、「Ｒ漢」ではfrontendの元のキー経路に戻る。
Fcitx設定からATOKの入力方法を書き換えない。ATOK側のApply成功／初期Readで得た値と連動する。
Fcitx入力グループやシステムのXKBファイルは変更しない。

## 設定場所

新しいaddonとmetadataでFcitxを起動後、Fcitx設定ツールで:

- 入力メソッド一覧の「ATOK X3 Isolated Prototype」を選び、設定ボタンを開く。
- またはアドオン一覧の同アドオンの設定を開く。

「かな用XKBキーマップファイル（空欄は標準）」にXKB symbolsファイル、または完全なkeymapファイルの**絶対パス**を指定する。
空欄なら標準 `jp(kana)`。`~`の展開、相対パス、layout名のみの指定は行わない。
これはFcitxが生成する標準設定画面で、製品設定用のQt独立窓には追加しない。

保存先はFcitxの設定ディレクトリの `conf/atokx3.conf`（key: `KanaKeymap`）。
通常は `~/.config/fcitx5/conf/atokx3.conf`、隔離trialでは `TRIAL/config/conf/atokx3.conf`。
trialの設定は他のtrialへ自動移行しない。配列ファイル自体は任意のユーザー用ディレクトリに保存できる。

## USキーボードのMacかな配列互換サンプル

`data/kana-us-mac.xkb`を同梱する。利用者が提示した配列に基づき、実機動作成功の報告あり。
47キーの通常／Shift計94割当はDockerの回帰試験でも照合する。
Windows版の互換配列は提供しない。必要な利用者は独自のsymbolsファイルを作成する。

repository内で以下を実行して表示される絶対パスを、FcitxのATOK設定へ指定する:

```sh
realpath data/kana-us-mac.xkb
```

配列を編集する場合は、サンプルをユーザー用ディレクトリへ別名でコピーして、そのパスを指定する。
既存の配列ファイルは上書きしない。標準配列へ戻す場合はFcitx設定のパスを空欄にする。
これはかな文字の配置のサンプルで、macOSのキー操作・ショートカット全体の互換を意味しない。

## カスタム配列の作成

すでに `~/.xkb/symbols/us` などへ `xkb_symbols "kana" { ... };` を作成している場合は、
そのファイルの絶対パスを指定するだけでよい。完全なkeymapを別途作る必要はない。
**ファイル内のxkb_symbols定義は一つ**に限定する。そのセクション名は`kana`以外でもよい。
複数セクションからの選択は未対応で、曖昧な場合は拒否する。
keycodes/types/compatibilityと基本PCキーはconnectorが標準XKBから補う。
symbols内のincludeはlibxkbcommonの通常の探索先で解決する。

```text
partial alphanumeric_keys
xkb_symbols "kana" {
    include "jp(kana)"
    key <TLDE> { [ voicedsound, voicedsound ] };
    key <BKSL> { [ kana_RO, kana_RO ] };
};
```

この例ではUSのバッククォート位置を濁点、バックスラッシュ位置を「ろ」にする。
ファイル自体を変更・コピー・システムへ登録する処理は行わない。

新しく完全なkeymap形式の雛形から作る場合は、以下のhelperも引き続き使える。

利用者がrepository内で実行する:

```sh
sh tools/gui/create-kana-keymap.sh
```

既定の作成先は `${XDG_CONFIG_HOME:-$HOME/.config}/fcitx5/atokx3/kana.xkb`。
作成先を変えるなら絶対パスを引数に指定する。既存ファイル／symlinkは上書きしない。
雛形は `data/kana-custom.xkb`。標準かな配列をincludeし、必要なキーだけ上書きする。
システムの `/usr/share/X11/xkb/symbols/jp` は編集しない。

例えば `xkb_symbols` 内のinclude行の後へ、次を追加すると物理Aキーが「か」になる:

```text
replace key <AC01> { [ kana_KA ] };
```

通常／Shiftを分ける例（物理Eキー）:

```text
replace key <AD03> { [ kana_I, kana_i ] };
```

作成したファイルの絶対パスをFcitxのATOK設定へ入力し、適用する。
ファイルを編集した後も同じパスで再度適用し、読み直す。再適用での読込みはDocker試験済み。
設定ツールが未変更値を送信しない場合は、空欄に戻して適用してからパスを指定し直す。

## 対応範囲・エラー

- 単一`xkb_symbols`定義、またはcomplete `xkb_keymap`形式。単一group、標準evdev keycode。
- かなは `kana_*`、`voicedsound`、`semivoicedsound`、`prolongedsound`等のXKB keysym、
  または半角カナUnicode `UFF61`〜`UFF9F`を使う。
  全角ひらがな`U3041`〜`U3096`はLEが受け取れる全角カタカナへ変換して送る。
  半角にない「ゎ・ゐ・ゑ・ヵ」も対応。全角カタカナ`U30A1`〜`U30F6`も指定できる。
  ASCII記号は選択したsymbolsの文字をLEへ送信し、幅の処理はLEが行う
  （grave→「｀」、asciitilde→「〜」を実LEで確認）。
- 通常／Shiftの2levelを使用。Ctrl/Alt/Meta等はかなへ置換しない。
- regular file、最大1 MiB。空ファイル、NUL、不正構文、非標準keycode、複数groupは拒否。
- 変更は入力確定・通信完了・reset完了後に適用する。未確定入力中／通信中は保存しない。
- 不正な設定は保存せず、それまでの有効な配列を維持する。拒否理由はFcitxログに出る。
  設定画面内の即時エラーダイアログは未実装。再表示して保存値を確認する。
- 保存済みファイルが消えた／壊れた状態で起動した場合、標準へ黙って戻さず、カナ漢の入力接続を停止する。
  設定を空欄または修復済みパスに直し、必要ならtrialを起動し直す。

## 実機確認と復元

Docker通常／ASan/UBSan、Fcitx設定の保存・再読込・新Engine復元、実LE headlessでカスタム配列連動を確認済み。
Fcitx設定ツールの実GUI表示・適用は利用者が確認する。

1. 旧trialを既存手順で停止し、`sh tools/gui/start-settings-trial.sh`で新規trialを起動する。
2. まずFcitxのATOK設定を開き、空欄＝標準であることを確認する。
3. 任意で上の雛形を作成し、A→かの行を追加して絶対パスを適用する。
4. 製品設定窓でカナ漢へ変更しApply。入力アプリへ戻り、Aで「か」を確認する。
5. 製品設定窓でＲ漢へ変更しApply。通常のローマ字入力ができることを確認する。
6. 入力を確定し、Fcitxの配列パスを空欄にして適用する。カナ漢ではA→「ち」に戻る。

アプリ名、Wayland／XWaylandの別、Fcitx設定画面の表示・保存値、入力結果、trialのfcitx.logを共有する。
復元は配列パスを空欄にし、製品設定をＲ漢へ戻す。問題時はtrialを停止して既存手順で通常環境を復元する。
