#include <fcitx-utils/event.h>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "../../src/ipc/detail_limits.h"
#define private public
#include "detail_bridge.h"
#undef private
#include "../../src/fcitx5/detail_bridge.cpp"
#include <cassert>

static std::string drain(int fd) {
    std::string out;char bytes[4096];
    for(;;) {
        const auto n=recv(fd,bytes,sizeof bytes,MSG_DONTWAIT);
        if(n<0) { assert(errno==EAGAIN||errno==EWOULDBLOCK);break; }
        assert(n>0);out.append(bytes,n);
    }
    return out;
}
static void feedNavigation(atok::DetailBridge::Impl &impl,const std::string &json) {
    const auto n=static_cast<uint32_t>(json.size());
    std::string frame;
    frame.push_back(static_cast<char>(n>>24));frame.push_back(static_cast<char>(n>>16));
    frame.push_back(static_cast<char>(n>>8));frame.push_back(static_cast<char>(n));
    impl.readPending=frame+json;
    (void)impl.drainFrames();
}
int main() {
    fcitx::EventLoop loop;atok::DetailBridge bridge(loop);
    int sockets[2];assert(socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,sockets)==0);
    bridge.impl_->fd=sockets[0];
    atok::DictionaryEntry entry;
    entry.id.utf8="electronic:0";entry.name.utf8="Source";
    entry.body.utf8="<SOUND source=17 />";
    entry.resources.push_back({3,17,17,{}, {0xff,0xf3,0x80,0}});
    bridge.impl_->display(1,1,1,1,"word","",{entry},false);
    assert(drain(sockets[1]).find("audio-chunk")!=std::string::npos);
    bridge.impl_->stopAudio(1,1,1,1,"electronic:0");
    assert(drain(sockets[1]).find("stop-audio")!=std::string::npos);
    // A stop is not proof the retained page cannot be clicked again.
    bridge.impl_->stopAudio(1,1,1,1,"electronic:0");
    assert(drain(sockets[1]).find("stop-audio")!=std::string::npos);
    atok::DetailNavigationResult result;
    result.token="1";result.requestToken="next";result.word="next";
    result.session=1;result.contextGeneration=1;result.compositionGeneration=1;result.ordinal=1;
    result.dictionaryId="electronic:0";result.id="electronic:1";
    result.name="Text-only destination";result.body="text";
    assert(bridge.impl_->navigationResult(result));drain(sockets[1]);
    // The old source tab still contains audio under the new display identity.
    bridge.impl_->stopAudio(1,1,1,1,"electronic:1");
    assert(drain(sockets[1]).find("stop-audio")!=std::string::npos);
    // A ten-entry group, and the whole explicit connector bound, reach the
    // helper as one homonym tab with one section per LE entry.
    std::vector<atok::HomonymEntry> homonyms;
    for(int i=0;i<ATOK_HOMONYM_MAX;++i) {
        atok::HomonymEntry entry;
        entry.title.utf8="heading-"+std::to_string(i);
        entry.body.utf8="body-"+std::to_string(i);
        homonyms.push_back(entry);
    }
    bridge.impl_->display(1,1,1,1,"word","selected",{},true,homonyms);
    const auto grouped=drain(sockets[1]);
    size_t headings=0,at=0;
    while((at=grouped.find("\"heading\":\"heading-",at))!=std::string::npos) { ++headings;at+=10; }
    assert(headings==ATOK_HOMONYM_MAX);
    // A structurally over-limit group is rejected whole: nothing reaches the
    // helper and the bridge closes instead of publishing a partial group.
    int overSockets[2];
    assert(socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,overSockets)==0);
    {
        fcitx::EventLoop overLoop;atok::DetailBridge over(overLoop);
        over.impl_->fd=overSockets[0];
        over.impl_->display(1,1,1,1,"word","previous",{},true);
        assert(drain(overSockets[1]).find("\"action\":\"display\"")!=std::string::npos);
        homonyms.push_back(homonyms.front());
        over.impl_->display(1,1,2,1,"word","selected",{},true,homonyms);
        assert(over.enabled());
        const auto suppressedFrames=drain(overSockets[1]);
        assert(suppressedFrames.find("\"action\":\"hide\"")!=std::string::npos);
        assert(suppressedFrames.find("\"action\":\"display\"")==std::string::npos);
    }
    close(overSockets[1]);
    {
        fcitx::EventLoop navLoop;atok::DetailBridge nav(navLoop);
        int pair[2];assert(socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,pair)==0);
        nav.impl_->fd=pair[0];
        int handled=0;
        nav.setNavigationHandler([&](const atok::DetailNavigationAction &action) {
            assert(action.ordinal==1);++handled;
        });
        const std::string prefix="{\"action\":\"navigate\",\"identity\":{\"compositionGeneration\":7,"
            "\"contextGeneration\":5,\"dictionaryId\":\"electronic:0\",\"ordinal\":";
        const std::string suffix=",\"session\":1},\"requestToken\":\"nav-1\",\"token\":\"7\","
            "\"version\":1,\"word\":\"target\"}";
        feedNavigation(*nav.impl_,prefix+"0"+suffix);
        assert(nav.enabled()&&handled==0);
        const auto cancelFrame=drain(pair[1]);
        assert(cancelFrame.find("\"action\":\"navigation\"")!=std::string::npos);
        assert(cancelFrame.find("\"cancel\":true")!=std::string::npos);
        assert(cancelFrame.find("\"requestToken\":\"nav-1\"")!=std::string::npos);
        feedNavigation(*nav.impl_,prefix+"1"+suffix);
        assert(nav.enabled()&&handled==1);
        std::string invalid=prefix+"0"+suffix;
        invalid.replace(invalid.find("electronic:0"),12,"electronic:10");
        feedNavigation(*nav.impl_,invalid);
        assert(!nav.enabled());
        close(pair[1]);
    }
    // An out-of-range ordinal stays a schema failure: it must not be mistaken
    // for the current-span ordinal 0.
    {
        fcitx::EventLoop badOrdinalLoop;atok::DetailBridge badOrdinal(badOrdinalLoop);
        int pair[2];assert(socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,pair)==0);
        badOrdinal.impl_->fd=pair[0];
        const std::string json="{\"action\":\"navigate\",\"identity\":{\"compositionGeneration\":7,"
            "\"contextGeneration\":5,\"dictionaryId\":\"electronic:0\",\"ordinal\":65536,"
            "\"session\":1},\"requestToken\":\"nav-2\",\"token\":\"7\",\"version\":1,\"word\":\"target\"}";
        feedNavigation(*badOrdinal.impl_,json);
        assert(!badOrdinal.enabled());
        close(pair[1]);
    }
    close(sockets[1]);
}
