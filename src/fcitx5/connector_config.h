#ifndef ATOK_CONNECTOR_CONFIG_H
#define ATOK_CONNECTOR_CONFIG_H
#include <fcitx-config/configuration.h>
#include <fcitx-config/option.h>
namespace atok {
FCITX_CONFIGURATION_CLASS(ConnectorConfig,
    fcitx::OptionWithAnnotation<std::string,fcitx::ToolTipAnnotation> kanaKeymap{
        this,"KanaKeymap","かな用XKBキーマップファイル（空欄は標準）", "",
        {}, {}, fcitx::ToolTipAnnotation{"カナ漢のときだけ使用します。単一のxkb_symbols定義、または完全なxkb_keymapファイルの絶対パスを指定してください。Ｒ漢の入力配列とATOK本体の設定は変更しません。変更前に入力を確定してください。"}};
);
}
#endif
