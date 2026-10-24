#include <fcitx-utils/event.h>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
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
    close(sockets[1]);
}
