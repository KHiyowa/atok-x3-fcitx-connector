#include "keymap.h"
namespace atok {
std::optional<std::array<uint32_t, 3>> mapKey(const fcitx::Key &key) {
    // Explicit SunIM modifier translation; XKB/Fcitx bits are not the IIIMF ABI.
    auto states=key.states();
    auto allowed=fcitx::KeyStates{fcitx::KeyState::Shift,fcitx::KeyState::Ctrl,
        fcitx::KeyState::Alt,fcitx::KeyState::Meta,fcitx::KeyState::CapsLock,
        fcitx::KeyState::NumLock,fcitx::KeyState::Repeat};
    if (states & ~allowed) return {}; // Super/Hyper/AltGr remain frontend-specific.
    uint32_t modifiers=(states.test(fcitx::KeyState::Shift) ? 1u : 0u) |
        (states.test(fcitx::KeyState::Ctrl) ? 2u : 0u) |
        (states.test(fcitx::KeyState::Meta) ? 4u : 0u) |
        (states.test(fcitx::KeyState::Alt) ? 8u : 0u);
    auto mapped=[&](uint32_t code,uint32_t character) {
        return std::optional<std::array<uint32_t,3>>({code,character,modifiers});
    };
    auto sym=key.sym();
    const auto ignored=fcitx::KeyStates{fcitx::KeyState::CapsLock,fcitx::KeyState::NumLock,
                                        fcitx::KeyState::Repeat};
    const auto effective=states & ~ignored;
    if (sym==FcitxKey_Insert || sym==FcitxKey_KP_Insert) {
        if (effective) return {};
        return mapped(155,0);
    }
    if (sym==FcitxKey_KP_Enter) {
        if (effective) return {};
        return mapped(10,0);
    }
    if (sym>=FcitxKey_F2 && sym<=FcitxKey_F5) {
        if (effective) return {};
        return mapped(113u+sym-FcitxKey_F2,0);
    }
    if (sym==FcitxKey_F11 || sym==FcitxKey_F12) {
        if (sym==FcitxKey_F11 && effective!=fcitx::KeyStates{} &&
            effective!=fcitx::KeyStates(fcitx::KeyState::Ctrl)) return {};
        if (sym==FcitxKey_F12 && effective!=fcitx::KeyStates(fcitx::KeyState::Ctrl)) return {};
        return mapped((sym==FcitxKey_F11?122u:123u),0);
    }
    if (sym==FcitxKey_Tab) return mapped(9,0xff09);
    if (sym==FcitxKey_ISO_Left_Tab) return mapped(9,0xfe20);
    if (sym>=FcitxKey_a && sym<=FcitxKey_z)
        return mapped(sym-'a'+'A',sym);
    if (sym>=FcitxKey_A && sym<=FcitxKey_Z) return mapped(sym,sym);
    if (sym>=FcitxKey_0 && sym<=FcitxKey_9)
        return mapped(sym,sym);
    if (sym>=FcitxKey_F6 && sym<=FcitxKey_F10) return mapped(0x75+sym-FcitxKey_F6,sym);
    switch (sym) {
    case FcitxKey_BackSpace: return mapped(8,0xff08);
    case FcitxKey_space: return mapped(32,32);
    case FcitxKey_Return: return mapped(10,10);
    case FcitxKey_Escape: return mapped(27,0xff1b);
    case FcitxKey_Up: return mapped(0x26,0xff52);
    case FcitxKey_Down: return mapped(0x28,0xff54);
    case FcitxKey_Left: return mapped(0x25,0xff51);
    case FcitxKey_Right: return mapped(0x27,0xff53);
    case FcitxKey_Page_Up: return mapped(0x21,0xff55);
    case FcitxKey_Page_Down: return mapped(0x22,0xff56);
    case FcitxKey_Home: return mapped(0x24,0xff50);
    case FcitxKey_End: return mapped(0x23,0xff57);
    case FcitxKey_Delete: return mapped(0x7f,0xffff);
    case FcitxKey_Henkan: return mapped(0x1c,0xff23);
    case FcitxKey_Muhenkan: return mapped(0x1d,0xff22);
    case FcitxKey_at: return mapped(512,'@');
    case FcitxKey_grave: return mapped(192,'`');
    case FcitxKey_asciicircum: return mapped(514,'^');
    case FcitxKey_colon: return mapped(513,':');
    // Printable ASCII symbols use the base key code of their physical key so
    // the LE accepts them independently of the XKB layout. % and ? must not
    // use their ASCII codes (37/63) because the LE forwards those keyCodes.
    case FcitxKey_exclam: return mapped('1','!');
    case FcitxKey_quotedbl: return mapped('2','"');
    case FcitxKey_numbersign: return mapped('3','#');
    case FcitxKey_dollar: return mapped('4','$');
    case FcitxKey_percent: return mapped('5','%');
    case FcitxKey_ampersand: return mapped('6','&');
    case FcitxKey_apostrophe: return mapped(222,'\'');
    case FcitxKey_parenleft: return mapped('8','(');
    case FcitxKey_parenright: return mapped('9',')');
    case FcitxKey_asterisk: return mapped(513,'*');
    case FcitxKey_plus: return mapped(';','+');
    case FcitxKey_less: return mapped(',','<');
    case FcitxKey_equal: return mapped('=','=');
    case FcitxKey_greater: return mapped('.','>');
    case FcitxKey_question: return mapped('/','?');
    case FcitxKey_underscore: return mapped('\\','_');
    case FcitxKey_braceleft: return mapped('[','{');
    case FcitxKey_bar: return mapped('\\','|');
    case FcitxKey_braceright: return mapped(']','}');
    case FcitxKey_asciitilde: return mapped(514,'~');
    // The LE reads shift-JIS 0xA5 as a middle dot; 0x5C is the yen mark.
    case FcitxKey_yen: return mapped(0x5c,0x5c);
    case FcitxKey_minus: case FcitxKey_bracketleft: case FcitxKey_bracketright:
    case FcitxKey_semicolon: case FcitxKey_comma:
    case FcitxKey_period: case FcitxKey_slash: case FcitxKey_backslash:
        return mapped(sym,sym);
    default: return {};
    }
}
} // namespace atok
