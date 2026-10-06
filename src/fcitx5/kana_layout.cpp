#include "kana_layout.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>
#include <cctype>
#include <cstring>
#include <algorithm>
namespace atok {
namespace {
// Inspect top-level keywords only; comments and quoted strings may contain
// braces/keywords. Leave syntax validation to libxkbcommon.
struct FileKind { unsigned symbols=0; bool keymap=false; size_t body=std::string::npos; };
FileKind fileKind(const std::string &data) {
    FileKind result; unsigned depth=0;
    for (size_t i=0;i<data.size();) {
        if (data.compare(i,2,"//")==0 || data[i]=='#') {
            auto end=data.find('\n',i+2); i=end==std::string::npos ? data.size() : end+1;
        } else if (data.compare(i,2,"/*")==0) {
            auto end=data.find("*/",i+2); i=end==std::string::npos ? data.size() : end+2;
        } else if (data[i]=='"') {
            ++i;
            while (i<data.size()) {
                if (data[i]=='\\') { i+=std::min(size_t(2),data.size()-i); continue; }
                if (data[i++]=='"') break;
            }
        } else if (data[i]=='{') {
            if (!depth && result.symbols && result.body==std::string::npos) result.body=i;
            ++depth; ++i;
        } else if (data[i]=='}') { if (depth) --depth; ++i; }
        else if (std::isalpha(static_cast<unsigned char>(data[i])) || data[i]=='_') {
            auto first=i++;
            while (i<data.size() && (std::isalnum(static_cast<unsigned char>(data[i])) || data[i]=='_')) ++i;
            if (!depth) {
                auto word=data.substr(first,i-first);
                if (word=="xkb_symbols") ++result.symbols;
                if (word=="xkb_keymap") result.keymap=true;
            }
        } else ++i;
    }
    return result;
}
}
KanaLayout::KanaLayout() {
    context_=xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (!context_) return;
    xkb_rule_names names{};
    names.rules="evdev"; names.model="pc105"; names.layout="jp";
    names.variant="kana"; names.options="";
    kana_=xkb_keymap_new_from_names(context_,&names,XKB_KEYMAP_COMPILE_NO_FLAGS);
    names.variant="106";
    latin_=xkb_keymap_new_from_names(context_,&names,XKB_KEYMAP_COMPILE_NO_FLAGS);
}
KanaLayout::~KanaLayout() {
    if (kana_) xkb_keymap_unref(kana_);
    if (latin_) xkb_keymap_unref(latin_);
    if (context_) xkb_context_unref(context_);
}
bool KanaLayout::loadFile(const std::string &path,std::string &error) {
    if (path.empty()) {
        error=available() ? "" : "standard XKB layout unavailable";
        return available();
    }
    if (path.front()!='/' || path.find('\0')!=std::string::npos) {
        error="custom XKB keymap requires an absolute path"; return false;
    }
    int fd=open(path.c_str(),O_RDONLY|O_CLOEXEC|O_NONBLOCK);
    if (fd<0) { error="cannot read custom XKB keymap"; return false; }
    struct stat st{};
    if (fstat(fd,&st)<0 || !S_ISREG(st.st_mode) || st.st_size<=0 || st.st_size>1048576) {
        close(fd); error="custom XKB keymap requires a regular file, at most 1 MiB"; return false;
    }
    std::string data;
    char buffer[4096]; bool readError=false;
    for (;;) {
        auto n=read(fd,buffer,sizeof(buffer));
        if (n<0 && errno==EINTR) continue;
        if (n<0) { readError=true; break; }
        if (!n) break;
        data.append(buffer,n);
        if (data.size()>1048576) break;
    }
    close(fd);
    if (readError || data.empty() || data.size()>1048576 || data.find('\0')!=std::string::npos) {
        error="custom XKB keymap must be nonempty text without NUL, at most 1 MiB"; return false;
    }
    if (!context_ || !latin_) { error="standard XKB base layout unavailable"; return false; }
    auto kind=fileKind(data);
    if (!kind.keymap && kind.symbols) {
        if (kind.symbols!=1 || kind.body==std::string::npos) {
            error="symbols file must contain exactly one xkb_symbols section"; return false;
        }
        // Compile a user symbols fragment without installing/copying it or
        // changing include paths. Its named section is used as-is.
        data.insert(kind.body+1,"\ninclude \"pc+inet(evdev)\"\n");
        data="xkb_keymap {\n"
             "xkb_keycodes { include \"evdev+aliases(qwerty)\" };\n"
             "xkb_types { include \"complete\" };\n"
             "xkb_compatibility { include \"complete\" };\n"+data+"\n};\n";
    }
    auto *candidate=xkb_keymap_new_from_string(context_,data.c_str(),XKB_KEYMAP_FORMAT_TEXT_V1,
                                              XKB_KEYMAP_COMPILE_NO_FLAGS);
    if (!candidate) { error="invalid custom XKB keymap"; return false; }
    bool valid=xkb_keymap_num_layouts(candidate)==1 && xkb_keymap_min_keycode(candidate)>=8 &&
        xkb_keymap_max_keycode(candidate)<=65535;
    // Preserve the frontend's evdev/XKB physical-key numbering. Only symbols
    // are customisable, not keycodes; the LE keyCode uses the standard base.
    for (auto code=xkb_keymap_min_keycode(candidate);valid && code<=xkb_keymap_max_keycode(candidate);++code) {
        const char *name=xkb_keymap_key_get_name(candidate,code);
        if (name && xkb_keymap_key_by_name(latin_,name)!=code) valid=false;
    }
    if (!valid) {
        xkb_keymap_unref(candidate); error="custom keymap needs one group and standard evdev keycodes"; return false;
    }
    if (kana_) xkb_keymap_unref(kana_);
    kana_=candidate; error.clear(); return true;
}
std::optional<std::array<uint32_t,3>> KanaLayout::map(const fcitx::Key &key) const {
    auto states=key.states();
    if (states & fcitx::KeyStates{fcitx::KeyState::Ctrl,fcitx::KeyState::Alt,
                                 fcitx::KeyState::Meta,fcitx::KeyState::Super,
                                 fcitx::KeyState::Hyper}) return mapKey(key);
    if (!available() || !key.code()) return mapKey(key);
    const xkb_keysym_t *symbols=nullptr;
    auto level=states.test(fcitx::KeyState::Shift) ? 1u : 0u;
    if (!xkb_keymap_key_get_syms_by_level(kana_,key.code(),0,level,&symbols))
        xkb_keymap_key_get_syms_by_level(kana_,key.code(),0,0,&symbols);
    if (!symbols) return mapKey(key);
    uint32_t character=fcitx::Key::keySymToUnicode(static_cast<fcitx::KeySym>(symbols[0]));
    if (symbols[0]>=0x4a1 && symbols[0]<=0x4df)
        character=0xff61+symbols[0]-0x4a1; // X11 JIS X0201 -> Unicode.
    // The LE recognises fullwidth katakana, but forwards fullwidth hiragana.
    // This also covers archaic/small kana without halfwidth equivalents.
    if (character>=0x3041 && character<=0x3096) character+=0x60;
    if (!((character>=0xff61 && character<=0xff9f) ||
          (character>=0x30a1 && character<=0x30f6) ||
          (character>=0x20 && character<=0x7e))) return mapKey(key);
    if (!xkb_keymap_key_get_syms_by_level(latin_,key.code(),0,0,&symbols)) return {};
    auto base=mapKey(fcitx::Key(static_cast<fcitx::KeySym>(symbols[0]),states,key.code()));
    // On JIS the US grave position is a mode key, but US custom kana layouts
    // often put dakuten there. Preserve a printable IIIMF keyCode for it.
    auto name=xkb_keymap_key_get_name(latin_,key.code());
    if (!base && name && std::strcmp(name,"TLDE")==0)
        base=mapKey(fcitx::Key(FcitxKey_grave,states,key.code()));
    if (!base) return {};
    (*base)[1]=character;
    return base;
}
}
