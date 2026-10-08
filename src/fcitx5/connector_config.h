#ifndef ATOK_CONNECTOR_CONFIG_H
#define ATOK_CONNECTOR_CONFIG_H
#include <fcitx-config/configuration.h>
#include <fcitx-config/option.h>
namespace atok {
FCITX_CONFIGURATION_CLASS(ConnectorConfig,
    fcitx::Option<bool> kanaMode{this,"KanaMode","Interpret key input with the kana XKB layout",false};
    fcitx::OptionWithAnnotation<std::string,fcitx::ToolTipAnnotation> kanaKeymap{
        this,"KanaKeymap","カナ漢入力用XKBキーマップファイル（空欄は標準）", "",
        {}, {}, fcitx::ToolTipAnnotation{"KanaModeを有効にしたときに使用します。ATOK本体の入力モードと一致させてください。単一のxkb_symbols定義、または完全なxkb_keymapファイルの絶対パスを指定してください。変更前に入力を確定してください。"}};
);
}
#endif
