#ifndef ATOK_CONNECTOR_CONFIG_H
#define ATOK_CONNECTOR_CONFIG_H
#include <fcitx-config/configuration.h>
#include <fcitx-config/option.h>
#include <fcitx-config/enum.h>
#include <fcitx-utils/i18n.h>
#include "conversion_key_policy.h"
namespace atok {
FCITX_CONFIG_ENUM_NAME(ConversionKeyPolicy,
    "AlwaysAtok", "IdleFcitxComposingAtok", "IdleFcitxComposingConsume", "AlwaysFcitx")
struct ConversionKeyPolicyAnnotation : fcitx::EnumAnnotation,
                                       fcitx::ToolTipAnnotation {
    ConversionKeyPolicyAnnotation()
        : fcitx::ToolTipAnnotation("1=常にATOK（既定）、2=未確定なしはFcitx／ありはATOK、3=未確定なしはFcitx／ありは消費、4=常にFcitx。Fcitx選択時はグローバル割当を先に処理し、未処理ならアプリへ渡します。") {}
    bool skipDescription() { return false; }
    bool skipSave() { return false; }
    void dumpDescription(fcitx::RawConfig &config) const {
        fcitx::EnumAnnotation::dumpDescription(config);
        fcitx::ToolTipAnnotation::dumpDescription(config);
        config.setValueByPath("EnumI18n/0", _("常にATOKを優先"));
        config.setValueByPath("EnumI18n/1", _("未確定なしはFcitx／ありはATOK"));
        config.setValueByPath("EnumI18n/2", _("未確定なしはFcitx／ありは消費"));
        config.setValueByPath("EnumI18n/3", _("常にFcitxを優先"));
    }
};
FCITX_CONFIGURATION_CLASS(ConnectorConfig,
    fcitx::OptionWithAnnotation<std::string,fcitx::ToolTipAnnotation> kanaKeymap{
        this,"KanaKeymap","カナ漢入力用XKBキーマップファイル（空欄は標準）", "",
        {}, {}, fcitx::ToolTipAnnotation{"ATOK本体がカナ漢入力モードのときに使用します。単一のxkb_symbols定義、または完全なxkb_keymapファイルの絶対パスを指定してください。空欄または読込み失敗時は標準配列を使用します。変更前に入力を確定してください。"}};
    fcitx::OptionWithAnnotation<ConversionKeyPolicy,ConversionKeyPolicyAnnotation> henkanKeyPolicy{
        this,"HenkanKeyPolicy","変換キー",ConversionKeyPolicy::AlwaysAtok,
        {}, {}, ConversionKeyPolicyAnnotation{}};
    fcitx::OptionWithAnnotation<ConversionKeyPolicy,ConversionKeyPolicyAnnotation> muhenkanKeyPolicy{
        this,"MuhenkanKeyPolicy","無変換キー",ConversionKeyPolicy::AlwaysAtok,
        {}, {}, ConversionKeyPolicyAnnotation{}};
);
}
#endif
