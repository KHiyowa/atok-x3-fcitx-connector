#ifndef ATOK_CONVERSION_KEY_POLICY_H
#define ATOK_CONVERSION_KEY_POLICY_H

namespace atok {

enum class ConversionKeyPolicy : int {
    AlwaysAtok = 0,
    IdleFcitxComposingAtok = 1,
    IdleFcitxComposingConsume = 2,
    AlwaysFcitx = 3,
};

enum class ConversionKeyAction {
    Atok,
    Fcitx,
    Consume,
    AlwaysAtokFallback,
};

constexpr ConversionKeyAction conversionKeyAction(ConversionKeyPolicy policy,
                                                   bool compositionActive) {
    switch (policy) {
    case ConversionKeyPolicy::AlwaysAtok:
        return ConversionKeyAction::Atok;
    case ConversionKeyPolicy::IdleFcitxComposingAtok:
        return compositionActive ? ConversionKeyAction::Atok : ConversionKeyAction::Fcitx;
    case ConversionKeyPolicy::IdleFcitxComposingConsume:
        return compositionActive ? ConversionKeyAction::Consume : ConversionKeyAction::Fcitx;
    case ConversionKeyPolicy::AlwaysFcitx:
        return ConversionKeyAction::Fcitx;
    }
    return ConversionKeyAction::AlwaysAtokFallback;
}

} // namespace atok

#endif
