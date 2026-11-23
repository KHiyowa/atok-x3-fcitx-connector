#include "conversion_key_policy.h"
#include <cstdlib>
#include <iostream>

static void check(bool value, const char *message) {
    if (!value) { std::cerr << message << '\n'; std::exit(1); }
}

int main() {
    using atok::ConversionKeyAction;
    using atok::ConversionKeyPolicy;
    for (bool composing : {false, true}) {
        check(atok::conversionKeyAction(ConversionKeyPolicy::AlwaysAtok, composing) ==
                  ConversionKeyAction::Atok,
              "choice 1 always routes to ATOK");
        check(atok::conversionKeyAction(ConversionKeyPolicy::IdleFcitxComposingAtok, composing) ==
                  (composing ? ConversionKeyAction::Atok : ConversionKeyAction::Fcitx),
              "choice 2 routes empty to Fcitx and composing to ATOK");
        check(atok::conversionKeyAction(ConversionKeyPolicy::IdleFcitxComposingConsume, composing) ==
                  (composing ? ConversionKeyAction::Consume : ConversionKeyAction::Fcitx),
              "choice 3 routes empty to Fcitx and consumes composing");
        check(atok::conversionKeyAction(ConversionKeyPolicy::AlwaysFcitx, composing) ==
                  ConversionKeyAction::Fcitx,
              "choice 4 always routes to Fcitx");
    }
    check(atok::conversionKeyAction(static_cast<ConversionKeyPolicy>(99), false) ==
              ConversionKeyAction::AlwaysAtokFallback,
          "invalid saved values fail closed to choice 1");
}
