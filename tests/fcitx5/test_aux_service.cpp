#include "aux_service.h"
#include <fcitx-utils/event.h>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <vector>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

using namespace atok;
namespace {
void check(bool ok,const char *why) { if (!ok) throw std::runtime_error(why); }
int connectGui(const std::string &path) {
    int fd=socket(AF_UNIX,SOCK_STREAM|SOCK_NONBLOCK|SOCK_CLOEXEC,0); check(fd>=0,"GUI socket");
    sockaddr_un a{}; a.sun_family=AF_UNIX; std::strcpy(a.sun_path,path.c_str());
    int rc=connect(fd,reinterpret_cast<sockaddr *>(&a),sizeof(a)); check(rc==0 || errno==EINPROGRESS,"GUI connect"); return fd;
}
Bytes frame(uint32_t type,uint32_t id,uint32_t sid,const Bytes &payload={}) { return encode({type,sid,payload},id); }
Bytes auxGetPayload(uint32_t command,uint32_t index=4,uint32_t ni=0,uint32_t ns=0) {
    if (!ni) ni=command==0xff200000 ? 7 : command==0xff200001 ? 5 : 5;
    if (!ns && command==0x04200003) ns=3;
    if (!ns && command==0xff200001) ns=3;
    Bytes out=integers({index,ni,ns});
    std::vector<uint32_t> values(ni,0); values[0]=ni; if (ni>1) values[1]=ns; values[2]=command;
    for (auto v:values) put(out,v);
    for (uint32_t i=0;i<ns;++i) {
        if (command==0xff200001) {
            const std::vector<uint16_t> help[]={ {0x65e5,0x672c}, {}, {0xD83D,0xDE00} };
            const auto &units=help[i]; put(out,uint32_t(units.size()));
            for (auto c:units) { out.push_back(c>>8); out.push_back(c); }
            continue;
        }
        const std::string_view value=i==0 ? "synthetic" : i==1 ? "fixture" : "opaque";
        put(out,uint32_t(value.size()));
        for (unsigned char c:value) { out.push_back(0); out.push_back(c); }
    }
    return out;
}
void writeAll(int fd,const Bytes &b) {
    size_t off=0; while (off<b.size()) { auto n=send(fd,b.data()+off,b.size()-off,MSG_NOSIGNAL); if(n<0&&errno==EINTR)continue; check(n>0,"GUI send"); off+=n; }
}
struct TempDir {
    char name[64]="/tmp/opencode/aux-service-XXXXXX"; std::string path;
    TempDir() { auto *p=mkdtemp(name); check(p,"mkdtemp"); path=p; check(chmod(path.c_str(),0700)==0,"chmod temp"); }
    ~TempDir() { rmdir(path.c_str()); }
};
}
void missingSaveReplyTest(bool includeNoop=false,bool noopOnly=false,bool nativeMode=false,bool styleFinish=false) {
    TempDir dir;
    fcitx::EventLoop loop;
    std::vector<Request> worker;
    std::vector<bool> outcomes;
    AuxService service(loop,[&](Request q) { worker.push_back(std::move(q)); return true; },
        [] { return std::optional<AuxService::Binding>{{11,1}}; },[] { return 42u; },{},!nativeMode,
        [&](bool ok) { outcomes.push_back(ok); },nativeMode);
    const auto path=dir.path+"/aux.sock";
    check(service.start(path),"save reply fixture endpoint");
    int gui=connectGui(path);
    writeAll(gui,frame(Create,1,1));
    Bytes saved=integers({4,5,3,5,3,0x04200004,17,1});
    for (const std::vector<uint16_t> &units : {std::vector<uint16_t>{0x5165,0x529b,0x30fb,0x5909,0x63db},
                                              std::vector<uint16_t>{0x6f22,0x5b57,0x5165,0x529b,0x30e2,0x30fc,0x30c9},
                                              std::vector<uint16_t>{0x30ab,0x30ca,0x6f22}}) {
        put(saved,uint32_t(units.size()));
        for (auto unit:units) { saved.push_back(unit>>8); saved.push_back(unit); }
    }
    Bytes noop=integers({4,5,1,5,1,0x04200004,31,0});
    put(noop,3);for (uint16_t c : {uint16_t('F'),uint16_t('I'),uint16_t('X')}) { noop.push_back(c>>8);noop.push_back(c); }
    if(noopOnly)saved=noop;
    if(styleFinish) {
        noop=integers({4,4,1,4,1,0x0420000b,0});
        put(noop,3);for(uint16_t c:{uint16_t('F'),uint16_t('I'),uint16_t('X')}){noop.push_back(c>>8);noop.push_back(c);}
    }
    Bytes received; std::vector<Reply> replies;
    size_t handled=0; unsigned phase=0,ticks=0,noopRequests=0;
    const uint32_t finishId=includeNoop?4u:3u;
    const uint32_t saveType=nativeMode?NativeAuxSave:AuxSave;
    auto timer=loop.addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+1000,1000,
        [&](fcitx::EventSourceTime *source,uint64_t) {
            check(++ticks<1000,"save reply fixture timeout");
            while (handled<worker.size()) {
                auto q=worker[handled++];
                Reply done{}; done.type=Done; done.session=q.session;
                if (q.type==CreateGui) service.onReply(q,done);
                else if (q.type==saveType) {
                    check(service.savePending(),"input must be gated from Save enqueue, before worker acknowledgement");
                    if (u32(q.payload.data()+20)==0x04200004) {
                        if(u32(q.payload.data()+8)==1){
                            check(u32(q.payload.data()+28)==0,"no-op must remain a zero-pair worker request");++noopRequests;
                        }
                        Reply actual{}; actual.type=AuxReply; actual.session=q.session;
                        actual.opaqueBytes=integers({4,6,0,6,0,0x04300004,u32(q.payload.data()+24),1,0});
                        service.onReply(q,actual); service.onReply(q,done);
                    } else if(styleFinish && u32(q.payload.data()+20)==0x0420000b) {
                        ++noopRequests;
                        Reply actual{};actual.type=AuxReply;actual.session=q.session;
                        actual.opaqueBytes=integers({4,6,0,6,0,0x0430000b,0,1,0});
                        service.onReply(q,actual);service.onReply(q,done);
                        check(outcomes.empty()&&service.savePending(),"style Finish must not complete an outstanding property Save transaction");
                    } else {
                        // No real LE Finish reply: DONE=0 is not a valid save acknowledgement.
                        if(includeNoop){
                            Reply actual{};actual.type=AuxReply;actual.session=q.session;
                            actual.opaqueBytes=integers({4,6,0,6,0,0x0430000a,0,1,0});
                            service.onReply(q,actual);
                        }
                        service.onReply(q,done);
                        check(outcomes==std::vector<bool>{includeNoop},"Finish requires real acknowledgement after the complete save sequence");
                        phase=3;
                    }
                } else if (q.type==Destroy) service.onReply(q,done);
                else check(false,"unexpected save reply fixture operation");
            }
            uint8_t buffer[4096];
            for (;;) {
                auto n=recv(gui,buffer,sizeof(buffer),0);
                if (n<0 && (errno==EAGAIN || errno==EWOULDBLOCK)) break;
                if (n<=0) break;
                received.insert(received.end(),buffer,buffer+n);
            }
            while (received.size()>=4) {
                auto n=u32(received.data()); if (received.size()<size_t(n)+4) break;
                replies.push_back(decode(Bytes(received.begin(),received.begin()+n+4)));
                received.erase(received.begin(),received.begin()+n+4);
            }
            if (phase==0 && !replies.empty()) { writeAll(gui,frame(saveType,2,1,saved)); phase=1; }
            if (phase==1 && replies.size()>=3) {
                check(outcomes.empty(),"Save alone must not confirm final input mode");
                if(includeNoop){writeAll(gui,frame(saveType,3,1,noop));phase=4;}
                else {writeAll(gui,frame(saveType,3,1,integers({4,4,0,4,0,0x0420000a,0})));phase=2;}
            }
            if(phase==4 && replies.size()>=5){
                check(noopRequests==(noopOnly?2u:1u),"no-op must be forwarded to the worker, not rejected or synthesized");
                bool reply=false,done=false;
                for(const auto &r:replies)if(r.request==3){check(r.type!=Error,"valid no-op Save must not be rejected");reply|=r.type==AuxReply;done|=r.type==Done&&r.code==0;}
                check(reply&&done,"no-op needs actual worker reply and successful DONE");
                check(outcomes.empty()&&service.savePending(),"no-op must preserve the pending transaction until Finish");
                writeAll(gui,frame(saveType,finishId,1,integers({4,4,0,4,0,0x0420000a,0})));phase=2;
            }
            if (phase==3 && std::any_of(replies.begin(),replies.end(),[&](const Reply &r) { return r.request==finishId && r.type==Done; })) {
                for (const auto &r:replies)
                    if (r.request==finishId && r.type==Done) check(includeNoop?r.code==0:r.code!=0,"GUI Finish result must match the worker acknowledgement");
                loop.exit();
            }
            source->setNextInterval(1000); source->setOneShot(); return true;
        });
    check(loop.exec(),"save reply fixture event loop");
    close(gui);
    std::cout<<"PASS Save/Finish requires actual LE AUX reply and successful DONE\n";
}
int main() {
    try {
        missingSaveReplyTest();
        missingSaveReplyTest(true);missingSaveReplyTest(true,true);
        missingSaveReplyTest(true,false,true);
        missingSaveReplyTest(true,false,true,true);
        TempDir dir; const auto sock=dir.path+"/aux.sock";
        std::vector<Request> worker; std::optional<Request> heldAux; bool holdNextAux=false;
        fcitx::EventLoop loop;
        AuxService *servicePtr=nullptr;
        unsigned bindingReads=0;
        AuxService service(loop,[&](Request q) { worker.push_back(std::move(q)); return true; },
            [&] { ++bindingReads; return std::optional<AuxService::Binding>{{11,9}}; }, [] { return 42u; });
        servicePtr=&service;
        check(!service.start(dir.path+"/missing/aux.sock"),"reject missing path parent");
        std::string marker=dir.path+"/existing"; int markerFd=open(marker.c_str(),O_CREAT|O_WRONLY|O_CLOEXEC,0600); check(markerFd>=0,"marker"); close(markerFd);
        check(!service.start(marker),"reject existing path"); struct stat st{}; check(lstat(marker.c_str(),&st)==0&&S_ISREG(st.st_mode),"existing path preserved"); unlink(marker.c_str());
        const auto loose=dir.path+"/loose"; check(mkdir(loose.c_str(),0755)==0,"make loose parent");
        check(!service.start(loose+"/aux.sock"),"reject non-private parent mode"); check(rmdir(loose.c_str())==0,"remove loose parent");
        check(service.start(sock),"start private service");
        int gui=connectGui(sock); Bytes received; std::vector<Reply> replies;
        auto send=[&](uint32_t t,uint32_t id,uint32_t sid,const Bytes &p=Bytes{}) { writeAll(gui,frame(t,id,sid,p)); };
        send(Create,1,1); // Worker GUI context allocated dynamically, never fixed to input sid.

        size_t repliedWorker=0; unsigned phase=0; bool done=false; unsigned ticks=0;
        auto timer=loop.addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+1000,1000,
            [&](fcitx::EventSourceTime *t,uint64_t) {
                ++ticks;
                uint8_t b[8192]; for (;;) { auto n=recv(gui,b,sizeof(b),0); if(n<0&&(errno==EAGAIN||errno==EWOULDBLOCK))break; if(n<0&&errno==EINTR)continue; if(n<=0)break; received.insert(received.end(),b,b+n); }
                while(received.size()>=4) { auto n=u32(received.data()); if(received.size()<size_t(n)+4)break; Bytes f(received.begin(),received.begin()+n+4); received.erase(received.begin(),received.begin()+n+4); replies.push_back(decode(f)); }
                while(repliedWorker<worker.size()) {
                    const auto q=worker[repliedWorker++];
                    if(q.type==Create) {
                        check(q.session==42,"GUI context uses allocator ID");
                        Reply snapshot{}; snapshot.type=Snapshot; snapshot.request=1; snapshot.session=q.session;
                        check(!servicePtr->onReply(q,snapshot),"worker snapshot remains outside GUI");
                        Reply d{}; d.type=Done; d.session=q.session;
                        check(servicePtr->onReply(q,d),"GUI CREATE completion routed");
                    } else if(q.type==AuxGet) {
                        if (holdNextAux) { holdNextAux=false; heldAux=q; continue; }
                        Bytes p=integers({4,0,0}); Reply a{}; a.type=AuxReply; a.session=q.session; a.opaqueBytes=p;
                        check(servicePtr->onReply(q,a),"AUX_REPLY routed");
                        Reply d{}; d.type=Done; d.session=q.session; check(servicePtr->onReply(q,d),"AUX DONE routed");
                    } else if(q.type==Destroy) {
                        Reply d{}; d.type=Done; d.session=q.session; check(servicePtr->onReply(q,d),"GUI destroy completion routed");
                    } else check(false,"unexpected worker request");
                }
                if(phase==0 && !replies.empty()) {
                    check(replies.back().type==Done&&replies.back().session==1,"CREATE reply only DONE");
                    send(Create,2,2); send(Focus,3,1,integers({1})); send(Focus,4,2,integers({1})); phase=1;
                }
                if(phase==1 && replies.size()>=4) {
                    check(worker.size()==1,"input binding/focus must not enqueue worker request");
                    check(bindingReads==1,"sid=2 CREATE must not query input binding");
                    service.invalidateBinding(); // Input focus/reset must not close the independent GUI context.
                    send(AuxGet,5,1,auxGetPayload(0xff200000));
                    send(AuxGet,6,2,auxGetPayload(0xff200006));
                    send(AuxGet,7,1,auxGetPayload(0xff200001)); // production HelpInfo arity
                    send(AuxGet,8,2,auxGetPayload(0x04200003)); // synthetic AAP metadata fixture
                    send(AuxGet,9,1,auxGetPayload(0xff200004));
                    send(AuxGet,10,2,auxGetPayload(0xff200007));
                    send(AuxGet,11,1,auxGetPayload(0xff200009));
                    send(AuxGet,12,2,auxGetPayload(0xff200012));
                    send(AuxGet,13,1,auxGetPayload(0xff200013));
                    send(AuxGet,14,2,auxGetPayload(0x04200004)); // Save must remain denied
                    send(AuxGet,15,2,auxGetPayload(0x12345678)); // unknown command
                    send(AuxGet,16,2,auxGetPayload(0xff200006,5)); // wrong schema index
                    send(AuxGet,17,1,auxGetPayload(0xff200001,4,4,0)); // wrong per-command arity
                    send(AuxGet,18,2,integers({4,5,0,5,0,0xff200006})); // truncated integer array/count mismatch
                    send(Key,19,2,integers({65,97,0}));
                    send(AuxGet,30,1,auxGetPayload(0x04200005,4,4,1));
                    send(AuxGet,31,2,auxGetPayload(0x04200006,4,4,1)); phase=2;
                }
                if(phase==2 && replies.size()>=38) {
                    check(worker.size()==12,"all allowed read-only AUX commands reach worker; rejected commands do not");
                    for (size_t i=1;i<worker.size();++i) {
                        check(worker[i].session==42u,"AUX requests from sid=1 and sid=2 share GUI worker context, not input binding");
                        check(worker[i].epoch==0u,"GUI AUX requests do not carry input binding epoch");
                    }
                    auto findReply=[&](uint32_t id) -> const Reply & { for (const auto &r:replies) if (r.request==id) return r; throw std::runtime_error("missing GUI reply"); };
                    const auto &auxGui=findReply(5), &auxInput=findReply(6), &help=findReply(7), &aap=findReply(8);
                    check(auxGui.type==AuxReply&&auxGui.session==1&&auxGui.opaqueBytes==integers({4,0,0}),"GUI AUX reply is request/session mapped");
                    check(auxInput.type==AuxReply&&auxInput.session==2,"GUI-alias AUX reply maps local GUI session");
                    check(help.type==AuxReply&&help.session==1&&aap.type==AuxReply&&aap.session==2,
                           "HelpInfo and AAP metadata are accepted and mapped to the requesting GUI context");
                    for (uint32_t id=9;id<=13;++id) check(findReply(id).type==AuxReply,"all worker read-only commands accepted");
                    for (uint32_t id=14;id<=19;++id) check(findReply(id).type==Error,"Save/unknown/index/arity/count/KEY rejected GUI-locally");
                    check(findReply(30).type==AuxReply && findReply(31).type==AuxReply,"key and romanization reads accepted");
                    send(Destroy,20,2); send(Destroy,21,1); phase=3;
                }
                if(phase==3 && worker.size()>=13) {
                    check(worker.size()==13&&worker[12].type==Destroy&&worker[12].session==42,"only GUI worker context destroyed");
                    for(const auto &q:worker) check(q.type!=Stop&&!(q.type==Destroy&&q.session==11),"no STOP/input DESTROY");
                    send(Create,22,1); phase=4;
                }
                if(phase==4 && std::any_of(replies.begin(),replies.end(),[](const Reply &r) { return r.request==22; })) {
                    holdNextAux=true; send(AuxGet,23,1,auxGetPayload(0xff200006)); phase=5;
                }
                if(phase==5 && heldAux) {
                    close(gui); gui=connectGui(sock); send(Focus,24,2,integers({1})); phase=6;
                }
                if(phase==6 && std::any_of(replies.begin(),replies.end(),[](const Reply &r) { return r.request==24; })) {
                    Reply a{}; a.type=AuxReply; a.session=heldAux->session; a.opaqueBytes=integers({0xff200006,0,0});
                    check(servicePtr->onReply(*heldAux,a),"late AUX reply consumed");
                    Reply d{}; d.type=Done; d.session=heldAux->session;
                    check(servicePtr->onReply(*heldAux,d),"late AUX DONE consumed");
                    check(std::none_of(replies.begin(),replies.end(),[](const Reply &r) { return r.request==23; }),"stale GUI generation receives no reply");
                    for(const auto &q:worker) check(q.type!=Stop&&!(q.type==Destroy&&q.session==11),"peer cleanup never stops/destroys input context");
                    done=true; loop.exit(); return true;
                }
                if(ticks>2000) { std::cerr<<"timeout phase="<<phase<<" replies="<<replies.size()<<" worker="<<worker.size()<<" held="<<bool(heldAux)<<"\n"; loop.exit(); }
                t->setNextInterval(1000); t->setOneShot(); return true;
            });
        check(loop.exec(),"event loop");
        close(gui); service.close();
        check(done,"AUX service integration timed out");
        check((lstat(sock.c_str(),&st)<0&&errno==ENOENT),"service socket cleaned");
        std::cout << "PASS AuxService routing, read-only policy, GUI/input lifecycle, event-loop framing\n";
        return 0;
    } catch(const std::exception &e) { std::cerr << "FAIL AuxService: " << e.what() << '\n'; return 1; }
}
