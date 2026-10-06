#ifndef ATOK_KANA_LAYOUT_H
#define ATOK_KANA_LAYOUT_H
#include "keymap.h"
#include <xkbcommon/xkbcommon.h>
namespace atok {
// Physical-key -> kana tables belong to XKB, not the connector.
class KanaLayout {
public:
    KanaLayout();
    ~KanaLayout();
    KanaLayout(const KanaLayout &) = delete;
    KanaLayout &operator=(const KanaLayout &) = delete;
    bool available() const { return kana_ && latin_; }
    bool loadFile(const std::string &path, std::string &error);
    std::optional<std::array<uint32_t,3>> map(const fcitx::Key &) const;
private:
    xkb_context *context_=nullptr;
    xkb_keymap *kana_=nullptr, *latin_=nullptr;
};
}
#endif
