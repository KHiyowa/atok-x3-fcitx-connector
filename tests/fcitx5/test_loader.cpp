#include <fcitx/addonloader.h>
#include <fcitx/addonmanager.h>
#include <fcitx/inputmethodengine.h>
#include <fcitx/inputmethodmanager.h>
#include <fcitx/instance.h>
#include <cstdlib>
#include <iostream>

int main() {
    setenv("FCITX_DATA_DIRS",ATOK_TEST_DATA_DIR,1);
    setenv("FCITX_ADDON_DIRS",ATOK_TEST_ADDON_DIR,1);
    unsetenv("ATOK_FCITX_SOCKET"); unsetenv("ATOK_FCITX_ALLOW_ISOLATED");
    char a0[]="atok-loader-test", a1[]="--disable=all", a2[]="--enable=atokx3";
    char *args[]={a0,a1,a2};
    fcitx::StaticAddonRegistry registry;
    fcitx::Instance instance(3,args);
    instance.addonManager().registerDefaultLoader(&registry);
    instance.initialize();
    auto *addon=instance.addonManager().addon("atokx3",true);
    auto *entry=instance.inputMethodManager().entry("atokx3");
    if (!dynamic_cast<fcitx::InputMethodEngine *>(addon) || !addon->getConfig() || !entry || entry->addon()!="atokx3") {
        std::cerr << "FAIL addon factory / input method registration\n"; return 1;
    }
    std::cout << "PASS Fcitx SharedLibrary loader / factory / input method metadata (no worker, no GUI)\n";
}
