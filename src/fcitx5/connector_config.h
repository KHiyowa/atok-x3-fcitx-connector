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
    fcitx::OptionWithAnnotation<bool,fcitx::ToolTipAnnotation> blockIdleConversionKeys{
        this,"BlockIdleConversionKeys","未確定文字列がないとき、変換・無変換をATOKに渡さない",false,
        {}, {}, fcitx::ToolTipAnnotation{"FcitxのON/OFF設定を尊重します。USキーボード＋外付け変換キー向けです。未確定文字列がある間は変換・無変換を従来どおりATOKへ渡します。"}};
);
}
#endif
