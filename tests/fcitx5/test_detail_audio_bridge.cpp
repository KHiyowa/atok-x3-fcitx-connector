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
    close(sockets[1]);
}
