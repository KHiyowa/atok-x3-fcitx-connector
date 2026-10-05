#ifndef ATOK_FCITX_KEYMAP_H
#define ATOK_FCITX_KEYMAP_H
#include <fcitx-utils/key.h>
#include <array>
#include <optional>
namespace atok {
std::optional<std::array<uint32_t, 3>> mapKey(const fcitx::Key &key);
}
#endif
