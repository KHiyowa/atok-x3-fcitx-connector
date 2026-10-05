#include "keymap.h"
namespace atok {
std::optional<std::array<uint32_t, 3>> mapKey(const fcitx::Key &key) {
    // Modifier ABI has not been verified. Repeat is a frontend marker, not a modifier.
    if (key.states() & ~fcitx::KeyStates(fcitx::KeyState::Repeat)) return {};
    auto sym=key.sym();
    if (sym>=FcitxKey_a && sym<=FcitxKey_z)
        return std::array<uint32_t, 3>{uint32_t(sym-'a'+'A'), uint32_t(sym), 0};
    if (sym>=FcitxKey_0 && sym<=FcitxKey_9)
        return std::array<uint32_t, 3>{uint32_t(sym), uint32_t(sym), 0};
    switch (sym) {
    case FcitxKey_BackSpace: return std::array<uint32_t, 3>{8,0xff08,0};
    case FcitxKey_space: return std::array<uint32_t, 3>{32,32,0};
    case FcitxKey_Return: return std::array<uint32_t, 3>{10,10,0};
    case FcitxKey_Escape: return std::array<uint32_t, 3>{27,0xff1b,0};
    case FcitxKey_Up: return std::array<uint32_t, 3>{0x26,0xff52,0};
    default: return {};
    }
}
} // namespace atok
