#define main aux_lifetime_existing_main
#include "test_aux_service.cpp"
#undef main

namespace {
void testRequestIdMode(const std::string &mode)
{
    TempDir dir;
    fcitx::EventLoop loop;
    AuxService service(loop,[](Request) {
        throw std::runtime_error("local Focus must not reach the worker");
        return false;
    },[] { return std::optional<AuxService::Binding>{{11,1}}; },[] { return 42u; });
    const auto path=dir.path+"/aux.sock";
    check(service.start(path),"AUX request-ID endpoint");
    int gui=connectGui(path);
    Bytes received;
    std::vector<Reply> replies;
    const bool reconnect=mode=="reconnect";
    const uint32_t acceptedId=mode=="backwards" ? 2u :
        (mode=="wrap-nonzero" || mode=="wrap-zero" ? UINT32_MAX : 1u);
    const uint32_t rejectedId=mode=="wrap-zero" ? 0u : 1u;
    writeAll(gui,frame(Focus,acceptedId,1,integers({0})));
    unsigned ticks=0,reconnectWait=0;
    bool invalidSent=false;
    int stage=0;
    std::string failure;
    auto timer=loop.addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+1000,1000,
        [&](fcitx::EventSourceTime *source,uint64_t) {
            try {
                check(++ticks<2000,"AUX request-ID fixture deadline");
                uint8_t buffer[4096];
                bool closed=false;
                if(gui>=0) {
                    for(;;) {
                        const auto n=recv(gui,buffer,sizeof(buffer),0);
                        if(n<0 && errno==EINTR) continue;
                        if(n<0 && (errno==EAGAIN || errno==EWOULDBLOCK)) break;
                        if(n==0) { closed=true; break; }
                        check(n>0,"AUX peer read");
                        received.insert(received.end(),buffer,buffer+n);
                    }
                }
                while(received.size()>=4) {
                    const auto size=u32(received.data())+4u;
                    if(received.size()<size) break;
                    auto reply=decode(Bytes(received.begin(),received.begin()+size));
                    replies.push_back(std::move(reply));
                    received.erase(received.begin(),received.begin()+size);
                }
                if(reconnect) {
                    if(stage==0 && !replies.empty()) {
                        check(replies.size()==1 && replies[0].type==Done && replies[0].code==0 &&
                              replies[0].request==1,"first peer completes request ID 1");
                        close(gui);gui=-1;stage=1;
                    } else if(stage==1 && ++reconnectWait>=10) {
                        // Let the event loop consume the old peer's EOF before connecting again.
                        gui=connectGui(path);
                        writeAll(gui,frame(Focus,1,1,integers({0})));
                        stage=2;
                    } else if(stage==2 && replies.size()>=2) {
                        check(replies[1].type==Done && replies[1].code==0 &&
                              replies[1].request==1 && replies[1].session==1,
                              "new peer starts a fresh request-ID high-water mark");
                        loop.exit();return true;
                    } else if(stage==2 && closed) {
                        // If an accept callback observed the old peer first, retry after
                        // its EOF has been drained rather than treating that race as success.
                        close(gui);gui=-1;stage=1;reconnectWait=0;
                    }
                } else {
                    if(!invalidSent && !replies.empty()) {
                        check(replies.size()==1 && replies[0].type==Done && replies[0].code==0 &&
                              replies[0].request==acceptedId,
                              "accepted request completes before retry/reversal test");
                        auto retry=frame(Focus,rejectedId ? rejectedId : 1u,1,integers({0}));
                        if(!rejectedId) std::fill(retry.begin()+12,retry.begin()+16,0);
                        writeAll(gui,retry);
                        invalidSent=true;
                    }
                    if(closed) {
                        check(invalidSent,"peer must not close before invalid request");
                        for(std::size_t i=1;i<replies.size();++i)
                            check(replies[i].type!=Done || replies[i].code!=0,
                                  "replayed or wrapped request must never succeed before rejection");
                        loop.exit();return true;
                    }
                }
                source->setNextInterval(1000);source->setOneShot();return true;
            } catch(const std::exception &error) {
                failure=error.what();loop.exit();return true;
            }
        });
    check(loop.exec(),"AUX request-ID event loop");
    if(gui>=0)close(gui);
    if(!failure.empty())throw std::runtime_error(failure);
}
}

int main(int argc,char **argv)
{
    try {
        if(argc==2) {
            const std::string mode=argv[1];
            check(mode=="duplicate" || mode=="backwards" || mode=="wrap-nonzero" ||
                  mode=="wrap-zero" || mode=="reconnect","unknown AUX request-ID mode");
            testRequestIdMode(mode);
            return 0;
        }
        check(argc==1,"usage: test_aux_request_lifetime [mode]");
        TempDir dir;
        fcitx::EventLoop loop;
        AuxService service(loop,[](Request) {
            throw std::runtime_error("local Focus must not reach the worker");
            return false;
        },[] { return std::optional<AuxService::Binding>{{11,1}}; },[] { return 42u; });
        const auto path=dir.path+"/aux.sock";
        check(service.start(path),"long-lived AUX endpoint");
        const int gui=connectGui(path);
        uint32_t sent=0,acknowledged=0;
        unsigned ticks=0;
        Bytes received;
        std::string failure;
        auto timer=loop.addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+1000,1000,
            [&](fcitx::EventSourceTime *source,uint64_t) {
                try {
                    check(++ticks<2000,"long-lived AUX request deadline");
                    uint8_t buffer[4096];
                    for(;;) {
                        const auto n=recv(gui,buffer,sizeof(buffer),0);
                        if(n<0 && errno==EINTR) continue;
                        if(n<0 && (errno==EAGAIN || errno==EWOULDBLOCK)) break;
                        check(n>0,"AUX connection must survive more than 4096 requests");
                        received.insert(received.end(),buffer,buffer+n);
                    }
                    while(received.size()>=4) {
                        const auto size=u32(received.data())+4u;
                        if(received.size()<size) break;
                        auto reply=decode(Bytes(received.begin(),received.begin()+size));
                        check(reply.type==Done && reply.code==0 && reply.session==1 &&
                              reply.request==acknowledged+1,"each AUX request has one matching DONE");
                        ++acknowledged;
                        received.erase(received.begin(),received.begin()+size);
                    }
                    if(acknowledged==4098) { loop.exit();return true; }
                    while(sent<4098 && sent-acknowledged<16) {
                        ++sent;
                        writeAll(gui,frame(Focus,sent,1,integers({0})));
                    }
                    source->setNextInterval(1000);source->setOneShot();return true;
                } catch(const std::exception &error) {
                    failure=error.what();loop.exit();return true;
                }
            });
        check(loop.exec(),"long-lived AUX event loop");
        close(gui);
        if(!failure.empty()) throw std::runtime_error(failure);
        return 0;
    } catch(const std::exception &error) {
        std::cerr<<error.what()<<'\n';
        return 1;
    }
}
