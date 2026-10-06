#include "async_client.h"
#include "keymap.h"
#include "engine.h"
#include <fcitx/inputpanel.h>
#include <fcitx/userinterfacemanager.h>
#include <fcitx-utils/event.h>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <iostream>
#include <fstream>
#include <iterator>
#include <sstream>
#include <fcitx-config/iniparser.h>
#include <stdexcept>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace atok;
void check(bool value, const char *message) { if (!value) throw std::runtime_error(message); }
Bytes readFrame(int fd) {
    Bytes data(4); size_t offset=0;
    while (offset<data.size()) {
        auto n=recv(fd, data.data()+offset, data.size()-offset, 0);
        check(n>0, "mock read EOF"); offset+=n;
        if (offset==4 && data.size()==4) { auto length=u32(data.data()); check(length<=MaxFrame, "mock oversize"); data.resize(length+4); }
    }
    return data;
}
void writeBytes(int fd, const Bytes &data, bool fragmented=false) {
    for (size_t offset=0; offset<data.size();) {
        auto n=send(fd, data.data()+offset, fragmented ? 1 : data.size()-offset, MSG_NOSIGNAL);
        check(n>0, "mock send failed"); offset+=n;
    }
}
Bytes response(const Bytes &q, uint32_t type, const Bytes &payload={}) {
    return encode({type, u32(q.data()+16), payload}, u32(q.data()+12));
}
Bytes text(std::initializer_list<uint16_t> units) {
    Bytes data=integers({uint32_t(units.size())});
    for (auto unit : units) { data.push_back(unit>>8); data.push_back(unit); }
    return data;
}
Bytes state(uint32_t caret=1) {
    Bytes data=integers({1,0,0,0,0,0,0,caret});
    auto value=text({0x3042,0xd83d,0xde00}); data.insert(data.end(), value.begin(), value.end());
    auto feedback=integers({3,1,2,2}); data.insert(data.end(),feedback.begin(),feedback.end());
    return data;
}
struct Mock {
    std::string directory, path;
    int listener=-1;
    pid_t child=-1;
    explicit Mock(std::function<void(int)> serve) {
        char temp[]="/tmp/opencode/atok-client-XXXXXX";
        auto *dir=mkdtemp(temp); check(dir, "mkdtemp"); directory=dir; path=directory+"/worker.sock";
        listener=socket(AF_UNIX, SOCK_STREAM|SOCK_CLOEXEC, 0); check(listener>=0, "listen socket");
        sockaddr_un address{}; address.sun_family=AF_UNIX; std::strcpy(address.sun_path,path.c_str());
        check(bind(listener,reinterpret_cast<sockaddr *>(&address),sizeof(address))==0, "bind");
        chmod(path.c_str(),0600); check(listen(listener,1)==0,"listen");
        child=fork(); check(child>=0,"fork");
        if (!child) {
            alarm(5);
            int peer=accept(listener,nullptr,nullptr);
            try { check(peer>=0,"accept"); serve(peer); ::close(peer); _exit(0); }
            catch (const std::exception &e) { std::cerr << "mock: " << e.what() << '\n'; _exit(1); }
        }
        ::close(listener); listener=-1;
    }
    ~Mock() {
        if (child>0) { kill(child,SIGKILL); waitpid(child,nullptr,0); }
        unlink(path.c_str()); rmdir(directory.c_str());
    }
    void wait() { int status=0; check(waitpid(child,&status,0)==child,"waitpid"); child=-1; check(WIFEXITED(status)&&WEXITSTATUS(status)==0,"mock failed"); }
};
void run(fcitx::EventLoop &loop, uint64_t timeout=2000000) {
    auto guard=loop.addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+timeout,0,
        [](fcitx::EventSourceTime *,uint64_t) -> bool { throw std::runtime_error("test hung"); });
    check(loop.exec(),"event loop failed");
}
void macKanaSampleTest() {
    KanaLayout layout; std::string error;
    check(layout.loadFile(ATOK_TEST_MAC_KANA_SAMPLE,error),"Mac-compatible US kana sample compiles");
    struct Row { std::vector<uint32_t> codes; std::u32string normal,shift; };
    const std::vector<Row> rows={
        {{49,10,11,12,13,14,15,16,17,18,19,20,21}, U"｀ぬふあうえおやゆよわほ゜", U"〜ぬふぁぅぇぉゃゅょをほ「"},
        {{24,25,26,27,28,29,30,31,32,33,34,35,51}, U"たていすかんなにらせ゛むへ", U"たてぃすヵんなにらせ」ーゑ"},
        {{38,39,40,41,42,43,44,45,46,47,48}, U"ちとしはきくまのりれけ", U"ちとしゎきくまのりれろ"},
        {{52,53,54,55,56,57,58,59,60,61}, U"つさそひこみもねるめ", U"っさそゐこみも、。・"}
    };
    // Unicode correspondence for JIS X0201, not a physical keyboard map.
    const std::u32string halfwidth=U"。「」、・ヲァィゥェォャュョッーアイウエオカキクケコサシスセソタチツテトナニヌネノハヒフヘホマミムメモヤユヨラリルレロワン゛゜";
    check(halfwidth.size()==63,"halfwidth Unicode correspondence size");
    unsigned count=0;
    for (const auto &row:rows) {
        check(row.codes.size()==row.normal.size() && row.codes.size()==row.shift.size(),"sample row sizes");
        for (unsigned shift=0;shift<2;++shift) {
            const auto &plane=shift ? row.shift : row.normal;
            for (size_t i=0;i<row.codes.size();++i) {
                uint32_t expected=plane[i];
                if (expected==U'｀') expected='`';
                else if (expected==U'〜') expected='~';
                else if (expected>=0x3041 && expected<=0x3096) expected+=0x60;
                auto index=halfwidth.find(expected);
                if (index!=std::u32string::npos) expected=0xff61+index;
                auto mapped=layout.map(fcitx::Key(FcitxKey_a,fcitx::KeyStates(shift),row.codes[i]));
                check(mapped && (*mapped)[1]==expected && (*mapped)[2]==shift,"Mac-compatible sample assignment");
                ++count;
            }
        }
    }
    check(count==94,"all sample key levels checked");
    std::cout << "PASS Mac-compatible US kana sample: all 47 keys / 94 normal-Shift assignments\n";
}
void protocolTests() {
    Bytes q=encode({State,1,{}},1);
    auto decoded=decode(response(q,Snapshot,state()));
    check(decoded.state.preedit.utf8=="あ😀", "UTF16 decode");
    check(decoded.state.cursor==3 && decoded.state.preedit.offsets==std::vector<int>({0,3,-1,7}),"caret mapping");
    check(decoded.state.feedback==std::vector<uint32_t>({1,2,2}),"feedback decode");
    auto badFeedback=state(); badFeedback.back()=1; // Split a surrogate pair's decoration.
    bool feedbackRejected=false;
    try { decode(response(q,Snapshot,badFeedback)); } catch (const std::exception &) { feedbackRejected=true; }
    check(feedbackRejected,"split surrogate feedback must be rejected");
    for (auto bad : {response(q,Snapshot,state(2)), response(q,Commit,text({0xd800})),
                     response(q,Commit,text({0xdc00})), response(q,Commit,text({0})),
                      response(q,Done,integers({8})), response(q,999,{})}) {
        bool rejected=false; try { decode(bad); } catch (const std::exception &) { rejected=true; }
        check(rejected,"bad protocol accepted");
    }
    auto mapped=mapKey(fcitx::Key(FcitxKey_a));
    check(mapped && (*mapped)[0]=='A' && (*mapped)[1]=='a',"letter map");
    check((*mapKey(fcitx::Key(FcitxKey_Up)))[0]==0x26,"IIIMF Up map");
    check(*mapKey(fcitx::Key(FcitxKey_BackSpace))==std::array<uint32_t,3>{8,0xff08,0},"IIIMF Backspace map");
    check(*mapKey(fcitx::Key(FcitxKey_a,fcitx::KeyState::Ctrl))==std::array<uint32_t,3>{65,97,2},"Ctrl translation");
    check(*mapKey(fcitx::Key(FcitxKey_Left,fcitx::KeyState::Ctrl_Shift))==std::array<uint32_t,3>{0x25,0xff51,3},"Shift Ctrl arrow");
    check((*mapKey(fcitx::Key(FcitxKey_Down)))[0]==0x28,"Down translation");
    check((*mapKey(fcitx::Key(FcitxKey_A,fcitx::KeyState::Shift)))[1]=='A',"uppercase symbol");
    check((*mapKey(fcitx::Key(FcitxKey_Right,fcitx::KeyState::Alt)))[2]==8,"Alt translation");
    check((*mapKey(fcitx::Key(FcitxKey_Right,fcitx::KeyState::Meta)))[2]==4,"Meta translation");
    check(!mapKey(fcitx::Key(FcitxKey_a,fcitx::KeyState::Super)),"Super must not be guessed as Meta");
    KanaLayout kana;
    check(kana.available(),"standard XKB kana layout");
    auto kanaKey=[&](fcitx::KeySym sym,uint32_t code,fcitx::KeyStates mods=fcitx::KeyStates{}) {
        auto result=kana.map(fcitx::Key(sym,mods,code));
        check(bool(result),"kana key mapping missing"); return *result;
    };
    check(kanaKey(FcitxKey_a,38)==std::array<uint32_t,3>{65,0xff81,0},"A physical key -> chi");
    check(kanaKey(FcitxKey_t,28)[1]==0xff76,"T -> ka");
    check(kanaKey(FcitxKey_y,29)[1]==0xff9d,"Y -> n");
    check(kanaKey(FcitxKey_bracketleft,34)==std::array<uint32_t,3>{512,0xff9e,0},"US bracket position -> dakuten");
    check(kanaKey(FcitxKey_3,12,fcitx::KeyState::Shift)[1]==0xff67,"Shift 3 -> small a");
    check(kanaKey(FcitxKey_A,38,fcitx::KeyState::Shift)[1]==0xff81,"single-level Shift fallback");
    check(kanaKey(FcitxKey_a,38,fcitx::KeyState::Ctrl)==std::array<uint32_t,3>{65,97,2},"kana Ctrl shortcut unchanged");
    check(kanaKey(FcitxKey_space,65)[1]==32,"kana space unchanged");
    std::cout << "PASS protocol / UTF16 / caret / limited key mapping\n";
}
void normalTest() {
    Mock mock([](int fd) {
        auto q=readFrame(fd); check(u32(q.data()+8)==Create,"CREATE first");
        usleep(70000); // Event-loop timer must run during this delay.
        writeBytes(fd,response(q,Snapshot,state()),true); writeBytes(fd,response(q,Done,integers({0})));
        q=readFrame(fd); check(u32(q.data()+8)==Key,"KEY second");
        auto bytes=response(q,Commit,text({0x6f22,0x5b57}));
        auto forward=response(q,Forward,integers({10,10,0})); bytes.insert(bytes.end(),forward.begin(),forward.end());
        auto done=response(q,Done,integers({0})); bytes.insert(bytes.end(),done.begin(),done.end());
        writeBytes(fd,bytes);
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"unexpected extra request");
    });
    fcitx::EventLoop loop; unsigned ticks=0, done=0; std::vector<uint32_t> events; bool failed=false;
    auto tick=loop.addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,1,
        [&ticks](fcitx::EventSourceTime *t,uint64_t) { ++ticks; t->setNextInterval(5000); t->setOneShot(); return true; });
    AsyncClient client(loop,[&](const Request &,const Reply &r) {
        events.push_back(r.type);
        if (r.type==Commit) check(r.text.utf8=="漢字","commit value");
        if (r.type==Done && ++done==2) loop.exit();
    },[&](const std::string &reason) { std::cerr << "normal failure: " << reason << '\n'; failed=true; loop.exit(); });
    check(client.connect(mock.path),"connect");
    check(client.enqueue({Create,1,{}}),"enqueue CREATE");
    check(client.enqueue({Key,1,integers({10,10,0})}),"enqueue KEY");
    bool local=false;
    check(client.enqueueLocal([&] { local=true; }),"local enqueue");
    run(loop); client.close(); mock.wait();
    if (failed || done!=2 || ticks<5 || !local)
        std::cerr << "normal: failed=" << failed << " done=" << done << " ticks=" << ticks << " local=" << local << '\n';
    check(!failed && done==2 && ticks>=5 && local,"nonblocking / local task order");
    check(events==std::vector<uint32_t>({Snapshot,Done,Commit,Forward,Done}),"reply order");
    std::cout << "PASS delayed / fragmented / coalesced / serialized replies; event loop responsive\n";
}
void failureTest(const std::string &mode) {
    Mock mock([&](int fd) {
        auto q=readFrame(fd);
        if (mode=="timeout") { usleep(150000); return; }
        if (mode=="partial") { writeBytes(fd,Bytes{0,0}); return; }
        if (mode=="commit-eof") { writeBytes(fd,response(q,Commit,text({0x3042}))); return; }
        auto bytes=response(q,Done,integers({0}));
        if (mode=="id") bytes[15]++;
        else if (mode=="session") bytes[19]++;
        else if (mode=="error") bytes=response(q,Done,integers({1}));
        else if (mode=="oversize") bytes=integers({MaxFrame+1});
        writeBytes(fd,bytes);
        // No second request may be replayed or sent after the protocol error.
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"request replayed after failure");
    });
    fcitx::EventLoop loop; unsigned commits=0, done=0, failures=0;
    AsyncClient client(loop,[&](const Request &,const Reply &r) {
        commits+=r.type==Commit; done+=r.type==Done;
    },[&](const std::string &) { ++failures; loop.exit(); },50000);
    check(client.connect(mock.path),"connect");
    client.enqueue({Key,1,integers({10,10,0})}); client.enqueue({State,1,{}});
    run(loop); mock.wait();
    check(failures==1 && !client.alive() && !client.busy() && !done,"failure must discard queue");
    check(commits==(mode=="commit-eof" ? 1u : 0u),"partial commit must not replay");
    std::cout << "PASS fail-closed " << mode << '\n';
}
void queueTest() {
    Mock mock([](int fd) { uint8_t b; while (recv(fd,&b,1,0)>0) {} });
    fcitx::EventLoop loop; unsigned failures=0;
    AsyncClient client(loop,[](const Request &,const Reply &) {},[&](const std::string &) { ++failures; });
    check(client.connect(mock.path),"connect");
    for (int i=0;i<258;++i) client.enqueue({State,1,{}});
    check(!client.alive() && failures==1,"queue must be bounded"); mock.wait();
    std::cout << "PASS bounded queue\n";
}
class TestContext : public fcitx::InputContext {
public:
    std::vector<std::string> commits;
    std::vector<fcitx::Key> forwards;
    std::vector<bool> releases;
    explicit TestContext(fcitx::InputContextManager &manager) : InputContext(manager,"atok-headless-test") { created(); }
    ~TestContext() override { destroy(); }
    const char *frontend() const override { return "atok-test"; }
    void commitStringImpl(const std::string &value) override { commits.push_back(value); }
    void deleteSurroundingTextImpl(int,unsigned) override {}
    void forwardKeyImpl(const fcitx::ForwardKeyEvent &event) override {
        forwards.push_back(event.rawKey()); releases.push_back(event.isRelease());
    }
    void updatePreeditImpl() override {}
};
void coreLifecycleTest() {
    char arg0[]="atok-lifecycle-test", arg1[]="--disable=all"; char *args[]={arg0,arg1};
    optind=0;
    fcitx::Instance instance(2,args); instance.initialize();
    TestContext ic(instance.inputContextManager());
    std::vector<std::string> events;
    auto resetWatcher=instance.watchEvent(fcitx::EventType::InputContextReset,
        fcitx::EventWatcherPhase::PreInputMethod,[&](fcitx::Event &) { events.push_back("reset"); });
    auto outWatcher=instance.watchEvent(fcitx::EventType::InputContextFocusOut,
        fcitx::EventWatcherPhase::PreInputMethod,[&](fcitx::Event &) { events.push_back("out"); });
    ic.focusIn();
    ic.inputPanel().setClientPreedit(fcitx::Text("対照"));
    ic.focusOut();
    check(ic.commits==std::vector<std::string>({"対照"}),"core plain client preedit auto commit");
    ic.focusIn();
    fcitx::Text protectedText;
    protectedText.append("対象",fcitx::TextFormatFlag::DontCommit);
    check(protectedText.toStringForCommit().empty(),"DontCommit excludes entire run");
    ic.inputPanel().setClientPreedit(protectedText);
    ic.reset(); ic.focusOut(); ic.reset();
    check(ic.commits.size()==1,"DontCommit prevents core unfocus commit");
    check(events==std::vector<std::string>({"out","reset","out"}),
          "reset before unfocus delivered; unfocused reset ignored");
    ic.focusIn();
    ic.setCapabilityFlags(fcitx::CapabilityFlag::ClientUnfocusCommit);
    ic.inputPanel().setClientPreedit(fcitx::Text("対象")); ic.focusOut();
    check(ic.commits.size()==1,"ClientUnfocusCommit delegates commit to frontend");
    std::cout << "PASS core lifecycle: plain auto-commit / DontCommit / ClientUnfocusCommit / reset-focus ordering\n";
}
void emptyResetTest(int mode) {
    Mock mock([mode](int fd) {
        for (auto type : {Create,Focus,Focus,State}) {
            auto q=readFrame(fd); check(u32(q.data()+8)==type,"reset STATE request order");
            if (type==State && mode!=2) {
                auto snapshot=mode!=0 ? state() : integers({1,0,0,0,0,0,0,0,0,0});
                auto replies=response(q,Snapshot,snapshot);
                auto done=response(q,Done,integers({0}));
                replies.insert(replies.end(),done.begin(),done.end());
                writeBytes(fd,replies);
            } else {
                writeBytes(fd,response(q,Done,integers({0})));
            }
        }
        if (mode!=0 && mode!=2) {
            auto q=readFrame(fd);
            check(u32(q.data()+8)==Key && u32(q.data()+20)==27,"one internal Escape after STATE");
            Bytes replies;
            if (mode==3) replies=response(q,Forward,integers({27,0xff1b,0}));
            else if (mode==4) replies=response(q,Commit,text({0x3042}));
            auto snapshot=response(q,Snapshot,mode==5 ? state() : integers({1,0,0,0,0,0,0,0,0,0}));
            if (mode==7) snapshot=response(q,Snapshot,integers({0,0,0,0,0,0,0,0,0,0}));
            if (mode!=6) replies.insert(replies.end(),snapshot.begin(),snapshot.end());
            auto done=response(q,Done,integers({0})); replies.insert(replies.end(),done.begin(),done.end());
            writeBytes(fd,replies);
        }
        if (mode==0 || mode==1) {
            auto focus=readFrame(fd); check(u32(focus.data()+8)==Focus,"reset completion focus");
            writeBytes(fd,response(focus,Done,integers({0})));
            auto q=readFrame(fd); check(u32(q.data()+8)==Key,"input must continue after empty reset");
            writeBytes(fd,response(q,Snapshot,state()));
            writeBytes(fd,response(q,Done,integers({0})));
        }
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"extra reset request");
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    {
        char arg0[]="atok-reset-test", arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn();
        Engine engine(&instance);
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent event(&ic,fcitx::EventType::InputContextFocusIn); engine.activate(entry,event);
        int stage=0;
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,1,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (!engine.busy()) {
                    if (stage==0) { engine.reset(entry,event); engine.reset(entry,event); stage=1; }
                    else if (stage==1) {
                        fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_a)); engine.keyEvent(entry,key);
                        check(key.accepted()==(mode==0 || mode==1),"only confirmed empty reset retains connection");
                        stage=2;
                        if (mode!=0 && mode!=1) {
                            check(ic.commits.empty() && ic.forwards.empty(),"internal output must never reach application");
                            instance.eventLoop().exit();
                        }
                    } else {
                        check(ic.inputPanel().preedit().toString()=="あ😀","new composition after empty reset");
                        check(ic.commits.empty(),"reset must not synthesize commit");
                        instance.eventLoop().exit();
                    }
                }
                timer->setNextInterval(5000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop());
    }
    mock.wait();
    std::cout << "PASS reset STATE/internal Escape validation mode=" << mode << "\n";
}
Bytes candidateState(uint32_t start, bool visible);
void resetRaceTest(int mode) {
    Mock mock([mode](int fd) {
        auto done=[&](const Bytes &q) { writeBytes(fd,response(q,Done,integers({0}))); };
        for (auto type:std::vector<uint32_t>{Create,Focus,mode==8 ? State : mode==7 ? Lookup : Key}) {
            auto q=readFrame(fd); check(u32(q.data()+8)==type,"race initial request order");
            if (type==Key || type==Lookup || type==State) {
                usleep(70000);
                Bytes output;
                if (mode!=8) output=response(q,mode==1 ? Forward : Commit,
                    mode==1 ? integers({'A','a',0}) : text({'o','l','d'}));
                auto snapshot=response(q,Snapshot,state()); output.insert(output.end(),snapshot.begin(),snapshot.end());
                auto end=response(q,Done,integers({0})); output.insert(output.end(),end.begin(),end.end());
                writeBytes(fd,output);
            } else {
                if (mode==7 && type==Focus) writeBytes(fd,response(q,Snapshot,candidateState(0,true)));
                done(q);
            }
        }
        if (mode==5) {
            auto q=readFrame(fd); check(u32(q.data()+8)==Focus && u32(q.data()+20)==0,"prior unfocus is drained before reset"); done(q);
        }
        for (auto type:{Focus,State,Key,Focus,Key,Key}) {
            auto q=readFrame(fd); check(u32(q.data()+8)==type,"race barrier / deferred input order");
            if (type==State) writeBytes(fd,response(q,Snapshot,state()));
            if (type==Key) {
                auto code=u32(q.data()+20);
                if (code==27) writeBytes(fd,response(q,Snapshot,integers({1,0,0,0,0,0,0,0,0,0})));
                else if (code=='B') writeBytes(fd,response(q,Snapshot,state()));
                else {
                    check(code==10,"only new-focus keys are delivered after cancellation");
                    writeBytes(fd,response(q,Commit,text({'n','e','w'})));
                }
            }
            done(q);
        }
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"unexpected extra cancellation or stale deferred input");
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    setenv("ATOK_FCITX_INLINE_PREEDIT","1",1);
    {
        char arg0[]="atok-reset-race", arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn(); Engine engine(&instance);
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent in(&ic,fcitx::EventType::InputContextFocusIn), out(&ic,fcitx::EventType::InputContextFocusOut);
        engine.activate(entry,in);
        auto key=[&](fcitx::KeySym sym,bool release=false) {
            fcitx::KeyEvent event(&ic,fcitx::Key(sym),release,123); engine.keyEvent(entry,event);
            check(event.accepted(),"race input must be accepted without shutdown");
        };
        bool started=false;
        auto beginRace=[&] {
            started=true;
            // CREATE/FOCUS are still pending in the key cases. Lookup needs a displayed page.
            if (mode==7) {
                auto list=ic.inputPanel().candidateList(); check(bool(list),"race lookup page");
                list->candidate(0).select(&ic);
            } else if (mode!=8) { key(FcitxKey_a); key(FcitxKey_a,true); }
            if (mode==5) { ic.focusOut(); engine.deactivate(entry,out); }
            engine.reset(entry,in); engine.reset(entry,in);
            if (mode==2) { key(FcitxKey_c); engine.reset(entry,in); } // Later reset invalidates buffered input.
            if (mode!=3) {
                if (mode!=5) { ic.focusOut(); engine.deactivate(entry,out); }
                ic.focusIn(); engine.activate(entry,in); // No wait for old KEY or cancellation.
            }
            if (mode==4) {
                key(FcitxKey_c); ic.focusOut(); engine.deactivate(entry,out);
                ic.focusIn(); engine.activate(entry,in);
            }
            key(FcitxKey_b); key(FcitxKey_Return);
            if (mode==6) { key(FcitxKey_b,true); key(FcitxKey_F1); }
        };
        if (mode!=7 && mode!=8) beginRace();
        bool sawIdle=false;
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,1,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (!started) {
                    if (mode==8) {
                        if (!engine.busy()) sawIdle=true;
                        else if (sawIdle) beginRace(); // Pending periodic heartbeat STATE, not our reset STATE.
                    } else if (!engine.busy()) beginRace();
                }
                if (mode!=6) check(ic.forwards.empty(),"old FORWARD / local release leaked into new focus");
                for (const auto &commit:ic.commits) check(commit=="new","old COMMIT leaked into new focus");
                if (started && !engine.busy()) {
                    check(ic.commits==std::vector<std::string>({"new"}),"new input commits exactly once after barrier");
                    if (mode==6) {
                        check(ic.forwards.size()==2 && ic.forwards[0].sym()==FcitxKey_b &&
                              ic.forwards[1].sym()==FcitxKey_F1 && ic.releases==std::vector<bool>({true,false}),
                              "new-focus release and unmapped key are preserved once");
                    }
                    instance.eventLoop().exit();
                }
                timer->setNextInterval(5000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop(),5000000);
    }
    mock.wait(); unsetenv("ATOK_FCITX_INLINE_PREEDIT");
    std::cout << "PASS pending CREATE/KEY/LOOKUP/STATE reset / immediate refocus / deferred input / stale output mode=" << mode << '\n';
}
void resetQueueLimitTest() {
    Mock mock([](int fd) {
        uint8_t data[4096];
        while (recv(fd,data,sizeof(data),0)>0) {}
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    {
        char arg0[]="atok-reset-limit", arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn(); Engine engine(&instance);
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent in(&ic,fcitx::EventType::InputContextFocusIn); engine.activate(entry,in); engine.reset(entry,in);
        for (int i=0;i<=256;++i) {
            fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_a)); engine.keyEvent(entry,key);
            check(key.accepted()==(i<256),"reset input queue must be bounded and fail closed");
        }
        check(!engine.busy() && ic.commits.empty() && ic.forwards.empty(),"overflow must discard deferred work without output");
    }
    mock.wait(); std::cout << "PASS reset deferred input limit / no replay on overflow\n";
}
void engineTest(bool inlinePreedit) {
    Mock mock([](int fd) {
        for (auto type : {Create,Focus,Key,Key,Key,Key,Focus}) {
            auto q=readFrame(fd); check(u32(q.data()+8)==type,"engine request order");
            if (type==Key && u32(q.data()+20)==10) {
                // First Enter commits, second Enter is forwarded by LE.
                static unsigned enters=0;
                if (!enters++) { usleep(70000); writeBytes(fd,response(q,Commit,text({0x6f22,0x5b57}))); }
                else writeBytes(fd,response(q,Forward,integers({10,10,0})));
            } else if (type==Key && u32(q.data()+20)=='C') {
                writeBytes(fd,response(q,Forward,integers({'C','c',2})));
            } else if (type==Key) writeBytes(fd,response(q,Snapshot,state()));
            writeBytes(fd,response(q,Done,integers({0})));
        }
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"extra engine request");
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    setenv("ATOK_FCITX_INLINE_PREEDIT",inlinePreedit ? "1" : "0",1);
    {
    char arg0[]="atok-test", arg1[]="--disable=all"; char *args[]={arg0,arg1};
    optind=0;
    fcitx::Instance instance(2,args); instance.initialize();
    TestContext ic(instance.inputContextManager()); ic.focusIn(); Engine engine(&instance);
    fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
    fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn); engine.activate(entry,activation);
    TestContext second(instance.inputContextManager());
    fcitx::InputContextEvent secondActivation(&second,fcitx::EventType::InputContextFocusIn); engine.activate(entry,secondActivation);
    fcitx::KeyEvent secondKey(&second,fcitx::Key(FcitxKey_a)); engine.keyEvent(entry,secondKey);
    check(!secondKey.accepted(),"second context must pass through");
    auto key=[&](fcitx::Key raw,bool release=false) {
        fcitx::KeyEvent event(&ic,raw,release,123); engine.keyEvent(entry,event);
        check(event.accepted()&&event.filtered(),"engine must accept deferred key");
    };
    key(fcitx::Key(FcitxKey_a)); key(fcitx::Key(FcitxKey_Return));
    key(fcitx::Key(FcitxKey_c,fcitx::KeyState::Ctrl));
    key(fcitx::Key(FcitxKey_Return),true); key(fcitx::Key(FcitxKey_Return));
    bool sawPreedit=false, deactivated=false;
    auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,1,
        [&](fcitx::EventSourceTime *timer,uint64_t) {
            if (deactivated) { instance.eventLoop().exit(); return true; }
            auto &visiblePreedit = inlinePreedit ? ic.inputPanel().clientPreedit() : ic.inputPanel().preedit();
            if (visiblePreedit.toString()=="あ😀") {
                sawPreedit=true; check(visiblePreedit.cursor()==3,"Fcitx UTF8 cursor");
                check(visiblePreedit.size()==2 &&
                      visiblePreedit.formatAt(0).test(fcitx::TextFormatFlag::HighLight) &&
                      visiblePreedit.formatAt(1).test(fcitx::TextFormatFlag::Underline),"preedit decoration runs");
                check(inlinePreedit ? ic.inputPanel().preedit().empty() : ic.inputPanel().clientPreedit().empty(),
                      "preedit must be displayed in exactly one location");
            }
            if (ic.forwards.size()==3) {
                check(sawPreedit && ic.commits==std::vector<std::string>({"漢字"}),"real commit route");
                check(ic.forwards[0].sym()==FcitxKey_c && ic.forwards[0].states().test(fcitx::KeyState::Ctrl),"shortcut ordering");
                check(ic.releases==std::vector<bool>({false,true,false}),"release/FORWARD no duplicate");
                auto count=ic.commits.size(); ic.focusOut();
                fcitx::InputContextEvent deactivation(&ic,fcitx::EventType::InputContextFocusOut);
                engine.deactivate(entry,deactivation);
                check(ic.commits.size()==count,"unfocus must not synthesize commit");
                check(ic.inputPanel().clientPreedit().empty(),"unfocus must clear client preedit");
                deactivated=true; timer->setNextInterval(20000); timer->setOneShot(); return true;
            }
            timer->setNextInterval(5000); timer->setOneShot(); return true;
        });
    run(instance.eventLoop());
    fcitx::KeyEvent afterReset(&ic,fcitx::Key(FcitxKey_a)); engine.keyEvent(entry,afterReset);
    check(!afterReset.accepted(),"inactive engine must pass through");
    unsetenv("ATOK_FCITX_INLINE_PREEDIT");
    }
    mock.wait();
    std::cout << "PASS headless Fcitx context: " << (inlinePreedit ? "inline" : "panel")
              << " preedit / commit / ordered passthrough / FORWARD / unfocus / reset\n";
}
void lateReplyTest(bool resetPending=false) {
    Mock mock([resetPending](int fd) {
        auto types=resetPending ? std::vector<uint32_t>{Create,Focus,Key,Focus,State,Destroy} :
                                  std::vector<uint32_t>{Create,Focus,Key,Destroy};
        for (auto type : types) {
            auto q=readFrame(fd); check(u32(q.data()+8)==type,"late reply request order");
            if (type==Key) { usleep(70000); writeBytes(fd,response(q,Commit,text({0x3042}))); }
            writeBytes(fd,response(q,Done,integers({0})));
        }
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"extra late reply request");
    });
    setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    {
        char arg0[]="atok-test", arg1[]="--disable=all"; char *args[]={arg0,arg1};
        optind=0;
        fcitx::Instance instance(2,args); instance.initialize(); Engine engine(&instance);
        auto ic=std::make_unique<TestContext>(instance.inputContextManager()); ic->focusIn();
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(ic.get(),fcitx::EventType::InputContextFocusIn); engine.activate(entry,activation);
        fcitx::KeyEvent event(ic.get(),fcitx::Key(FcitxKey_a)); engine.keyEvent(entry,event);
        if (resetPending) engine.reset(entry,activation);
        auto destroy=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+10000,1,
            [&](fcitx::EventSourceTime *,uint64_t) { ic.reset(); return true; });
        auto finish=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+120000,1,
            [&](fcitx::EventSourceTime *,uint64_t) { check(!engine.busy(),"DESTROY must complete"); instance.eventLoop().exit(); return true; });
        run(instance.eventLoop());
    }
    mock.wait(); std::cout << "PASS context destroyed before COMMIT / late output ignored; resetPending=" << resetPending << '\n';
}
Bytes candidateState(uint32_t start=0, bool visible=true) {
    uint32_t count=start ? 3 : 9;
    uint32_t current=start ? 1 : 2;
    Bytes data=integers({1,uint32_t(visible),12,start+current,count,current,start,1});
    auto preedit=text({'a'}); data.insert(data.end(),preedit.begin(),preedit.end());
    for (uint32_t i=0; i<count; ++i) {
        auto value=text({uint16_t('a'+start+i)}); data.insert(data.end(),value.begin(),value.end());
    }
    auto feedback=integers({1,1}); data.insert(data.end(),feedback.begin(),feedback.end());
    for (uint32_t i=0;i<count;++i) {
        auto comment=text({'n','o','t','e',0xd83d,0xde00});
        data.insert(data.end(),comment.begin(),comment.end());
    }
    return data;
}
void candidateTest() {
    Mock mock([](int fd) {
        for (unsigned step=0; step<8; ++step) {
            auto q=readFrame(fd);
            auto type=std::array<uint32_t,8>{Create,Focus,Key,Lookup,Lookup,Lookup,Key,Focus}[step];
            check(u32(q.data()+8)==type,"candidate request order / stale callback sent a request");
            if (type==Lookup) {
                auto action=step==3 ? 6u : step==4 ? 7u : 1u;
                check(u32(q.data()+20)==action && u32(q.data()+24)==(step==5 ? 3u : 0u),
                      "candidate action / global ordinal");
                usleep(20000);
            }
            if (step==5) writeBytes(fd,response(q,Commit,text({'c'})));
            writeBytes(fd,response(q,Snapshot,candidateState(step==3 ? 9 : 0,step<5)));
            writeBytes(fd,response(q,Done,integers({0})));
        }
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"extra candidate request");
    });
    setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    std::shared_ptr<fcitx::CandidateList> retained;
    {
        char arg0[]="atok-test", arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        auto engine=std::make_unique<Engine>(&instance);
        TestContext ic(instance.inputContextManager()), other(instance.inputContextManager()); ic.focusIn();
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
        engine->activate(entry,activation);
        unsigned stage=0;
        std::shared_ptr<fcitx::CandidateList> list, first, last;
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+1000,0,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (!engine->busy()) {
                    if (stage==0) {
                        list=ic.inputPanel().candidateList();
                        check(list && list->size()==9 && list->cursorIndex()==1 && list->label(0).toString()=="1",
                              "candidate rendering / label / cursor");
                        check(list->candidate(0).comment().toString()=="note😀","candidate comment Unicode rendering");
                        check(list->toPageable() && !list->toPageable()->hasPrev() && list->toPageable()->hasNext(),"first page boundaries");
                        list->candidate(0).select(&other); // A different context must never commit.
                        fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_a)); engine->keyEvent(entry,key);
                        list->candidate(0).select(&ic); // Stale and busy.
                    } else if (stage==1) {
                        first=ic.inputPanel().candidateList();
                        list->candidate(0).select(&ic); // Stale, even after DONE.
                        first->toPageable()->prev(); // No page before the first.
                        fcitx::KeyEvent page(&ic,fcitx::Key(FcitxKey_Page_Down)); engine->keyEvent(entry,page);
                        check(page.accepted(),"PageDown must use lookup navigation");
                        first->toPageable()->next(); first->candidate(0).select(&ic); // No duplicates while busy.
                    } else if (stage==2) {
                        last=ic.inputPanel().candidateList();
                        check(last && last->size()==3 && last->cursorIndex()==0 && last->candidate(0).text().toString()=="j" &&
                              last->toPageable()->hasPrev() && !last->toPageable()->hasNext(),"partial last page");
                        first->candidate(0).select(&ic); // Old page must not select a new ordinal.
                        last->toPageable()->next();
                        fcitx::KeyEvent page(&ic,fcitx::Key(FcitxKey_Page_Up)); engine->keyEvent(entry,page);
                    } else if (stage==3) {
                        retained=ic.inputPanel().candidateList();
                        retained->candidate(2).select(&ic); retained->candidate(2).select(&ic);
                        check(ic.commits.empty(),"click must wait for LE COMMIT");
                    } else if (stage==4) {
                        check(ic.commits==std::vector<std::string>{"c"} && !ic.inputPanel().candidateList() &&
                              ic.inputPanel().preedit().toString()=="a","hide must remove cached candidates without clearing preedit");
                        retained->candidate(0).select(&ic); // Hidden page.
                        fcitx::KeyEvent secondKey(&ic,fcitx::Key(FcitxKey_a)); engine->keyEvent(entry,secondKey);
                    } else if (stage==5) {
                        ic.focusOut(); retained->toPageable()->next();
                        fcitx::InputContextEvent deactivation(&ic,fcitx::EventType::InputContextFocusOut);
                        engine->deactivate(entry,deactivation);
                    } else if (stage==6) {
                        engine.reset();
                        retained->candidate(0).select(&ic); retained->toPageable()->next(); // Safe after engine destruction.
                        instance.eventLoop().exit(); return true;
                    }
                    ++stage;
                }
                timer->setNextInterval(1000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop());
    }
    retained->candidate(0).select(nullptr);
    retained->toPageable()->next(); // Both the context and engine have been destroyed.
    mock.wait();
    std::cout << "PASS candidate list / click LE commit / paging / hidden cache / stale, busy, wrong-context and lifetime guards\n";
}
void connectorConfigTest() {
    char temp[]="/tmp/opencode/atok-keymap-XXXXXX";
    const char *dir=mkdtemp(temp); check(dir,"keymap temp directory");
    std::string custom=std::string(dir)+"/custom.xkb";
    std::ifstream input(ATOK_TEST_KANA_TEMPLATE);
    std::string data((std::istreambuf_iterator<char>(input)),{});
    check(!data.empty(),"custom keymap template exists");
    KanaLayout templateLayout; std::string error;
    check(templateLayout.loadFile(ATOK_TEST_KANA_TEMPLATE,error),"template compiles");
    auto insert=data.find("// Example:"); check(insert!=std::string::npos,"template insertion point");
    data.insert(insert,"replace key <AC01> { [ kana_KA ] };\n");
    { std::ofstream out(custom); out << data; }
    KanaLayout layout;
    check(layout.loadFile(custom,error),"custom keymap compiles");
    check((*layout.map(fcitx::Key(FcitxKey_a,fcitx::KeyStates{},38)))[1]==0xff76,"custom A -> ka");
    const std::string fragment=
        "// xkb_keymap { is only a comment\n"
        "// xkb_symbols \"unused\" { }\n"
        "partial alphanumeric_keys xkb_symbols \"kana\" {\n"
        "include \"jp(kana)\"\n"
        "key <AC01> { [ kana_KA, kana_KA ] };\n"
        "key <TLDE> { [ voicedsound, voicedsound ] };\n"
        "key <BKSL> { [ kana_RO, kana_RO ] };\n"
        "};\n";
    { std::ofstream out(custom); out << fragment; }
    check(layout.loadFile(custom,error),"standalone named symbols section compiles");
    check((*layout.map(fcitx::Key(FcitxKey_a,fcitx::KeyStates{},38)))[1]==0xff76,"symbols A -> ka");
    check(*layout.map(fcitx::Key(FcitxKey_grave,fcitx::KeyStates{},49))==
          std::array<uint32_t,3>{192,0xff9e,0},"US grave-position dakuten");
    check((*layout.map(fcitx::Key(FcitxKey_backslash,fcitx::KeyStates{},51)))[1]==0xff9b,"US backslash-position ro");
    auto special=fragment;
    special.insert(special.rfind("};"),
        "key <AC04> { [ kana_HA, U308E ] };\n"
        "key <AB04> { [ kana_HI, U3090 ] };\n"
        "key <BKSL> { [ kana_HE, U3091 ] };\n"
        "key <AD05> { [ kana_KA, U30F5 ] };\n"
        "key <TLDE> { [ grave, asciitilde ] };\n");
    { std::ofstream out(custom); out << special; }
    check(layout.loadFile(custom,error),"extended custom kana symbols compile");
    for (auto [code,character] : {std::pair{41u,0x30eeu}, {55u,0x30f0u}, {51u,0x30f1u}, {28u,0x30f5u}, {49u,0x7eu}}) {
        auto key=layout.map(fcitx::Key(FcitxKey_a,fcitx::KeyState::Shift,code));
        check(key && (*key)[1]==character,"extended Shift kana or tilde wire character");
    }
    check((*layout.map(fcitx::Key(FcitxKey_grave,fcitx::KeyStates{},49)))[1]=='`',"custom grave ASCII for LE width conversion");
    { std::ofstream out(custom); out << fragment; }
    check(layout.loadFile(custom,error),"restore base symbols test");
    check(!layout.loadFile("relative.xkb",error),"reject relative path");
    check(!layout.loadFile(std::string(dir)+"/missing.xkb",error),"reject missing file");
    auto invalid=std::string(dir)+"/invalid.xkb";
    { std::ofstream out(invalid); out << "invalid"; }
    check(!layout.loadFile(invalid,error),"reject invalid syntax");
    { std::ofstream out(invalid,std::ios::binary); out.write("bad\0map",7); }
    check(!layout.loadFile(invalid,error),"reject embedded NUL");
    { std::ofstream out(invalid); out << std::string(1048577,' '); }
    check(!layout.loadFile(invalid,error),"reject oversized keymap");
    auto fifo=std::string(dir)+"/fifo.xkb"; check(mkfifo(fifo.c_str(),0600)==0,"test FIFO");
    check(!layout.loadFile(fifo,error),"reject FIFO without blocking"); unlink(fifo.c_str());
    auto groups=data;
    groups.replace(groups.find("pc+jp(kana)+inet(evdev)"),std::strlen("pc+jp(kana)+inet(evdev)"),"pc+jp(kana)+us:2+inet(evdev)");
    { std::ofstream out(invalid); out << groups; }
    check(!layout.loadFile(invalid,error),"reject multiple layout groups");
    { std::ofstream out(invalid); out << fragment << fragment; }
    check(!layout.loadFile(invalid,error),"reject ambiguous multiple symbols sections");
    { std::ofstream out(invalid); out << "invalid"; }
    check((*layout.map(fcitx::Key(FcitxKey_a,fcitx::KeyStates{},38)))[1]==0xff76,"invalid keymap retains last working layout");
    char arg0[]="atok-config-test",arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
    {
        fcitx::Instance instance(2,args); instance.initialize(); Engine engine(&instance);
        auto current=[&] {
            fcitx::RawConfig raw; engine.getConfig()->save(raw);
            auto node=raw.get("KanaKeymap"); check(bool(node),"Fcitx kana option exported"); return node->value();
        };
        fcitx::RawConfig description; engine.getConfig()->dumpDescription(description);
        std::ostringstream output; check(fcitx::writeAsIni(description,output),"native configuration description");
        check(output.str().find("KanaKeymap")!=std::string::npos &&
              output.str().find("かな用XKB")!=std::string::npos,"native UI label and option exported");
        check(current().empty(),"default standard layout");
        fcitx::RawConfig raw; raw.setValueByPath("KanaKeymap",custom);
        engine.setConfig(raw); check(current()==custom,"Fcitx setConfig");
        engine.reloadConfig(); check(current()==custom,"Fcitx persisted reload");
        {
            Engine restarted(&instance); fcitx::RawConfig saved; restarted.getConfig()->save(saved);
            check(saved.get("KanaKeymap")->value()==custom,"new engine restores Fcitx option");
        }
        raw.setValueByPath("KanaKeymap",invalid); engine.setConfig(raw);
        check(current()==custom,"invalid Fcitx setting not accepted");
        raw.setValueByPath("KanaKeymap",""); engine.setConfig(raw);
        check(current().empty(),"restore standard through Fcitx");
    }
    unlink(custom.c_str()); unlink(invalid.c_str()); rmdir(dir);
    std::cout << "PASS Fcitx native connector config / custom template / validation / save-reload-restart / standard restore\n";
}
void kanaStartupTest(bool kana,bool custom=false) {
    Bytes settings=integers({1,1});
    auto append=[&](const std::u16string &s) {
        put(settings,s.size());
        for (auto c:s) { settings.push_back(c>>8); settings.push_back(c); }
    };
    append(u"入力・変換"); append(u"漢字入力モード"); append(kana ? u"カナ漢" : u"Ｒ漢");
    put(settings,2); put(settings,0); append(u"Ｒ漢"); put(settings,1); append(u"カナ漢");
    auto parsed=decode(response(encode({SettingsRead,1,{}},1),SettingsSnapshot,settings));
    check(parsed.kanaMode && *parsed.kanaMode==kana,"settings input mode decode");
    Mock mock([&](int fd) {
        auto q=readFrame(fd); check(u32(q.data()+8)==Create,"startup CREATE");
        writeBytes(fd,response(q,Done,integers({0})));
        q=readFrame(fd); check(u32(q.data()+8)==SettingsRead,"startup mode READ");
        writeBytes(fd,response(q,SettingsSnapshot,settings)); writeBytes(fd,response(q,Done,integers({0})));
        q=readFrame(fd); check(u32(q.data()+8)==Focus,"startup FOCUS");
        writeBytes(fd,response(q,Done,integers({0})));
        q=readFrame(fd); check(u32(q.data()+8)==Key,"startup physical KEY");
        check(u32(q.data()+20)=='A' && u32(q.data()+24)==(kana ? (custom ? 0xff76u : 0xff81u) : uint32_t('a')),"persisted mode maps first key");
        writeBytes(fd,response(q,Done,integers({0})));
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"startup extra request");
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
    setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    setenv("ATOK_SETTINGS_POLICY","worker-policy-enabled",1);
    char arg0[]="atok-test",arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
    {
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); Engine engine(&instance); ic.focusIn();
        fcitx::RawConfig customConfig;
        if (custom) {
            std::ifstream input(ATOK_TEST_KANA_TEMPLATE);
            std::string data((std::istreambuf_iterator<char>(input)),{});
            data.insert(data.find("// Example:"),"replace key <AC01> { [ kana_KA ] };\n");
            auto path=mock.directory+"/custom.xkb";
            { std::ofstream out(path); out << data; }
            customConfig.setValueByPath("KanaKeymap",path); engine.setConfig(customConfig);
        }
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,activation);
        unsigned stage=0;
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+1000,0,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (!engine.busy() && stage==0) {
                    fcitx::KeyEvent event(&ic,fcitx::Key(FcitxKey_a,fcitx::KeyStates{},38));
                    engine.keyEvent(entry,event); check(event.accepted(),"startup key accepted"); stage=1;
                } else if (!engine.busy() && stage==1) { instance.eventLoop().exit(); return true; }
                timer->setNextInterval(1000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop());
        if (custom) {
            customConfig.setValueByPath("KanaKeymap",""); engine.setConfig(customConfig);
            unlink((mock.directory+"/custom.xkb").c_str());
        }
    }
    unsetenv("ATOK_SETTINGS_POLICY"); mock.wait();
    std::cout << "PASS persisted input mode read before first physical key; kana=" << kana << " custom=" << custom << '\n';
}
void settingsActionTest() {
    Mock mock([](int fd) {
        auto q=readFrame(fd); check(u32(q.data()+8)==Create,"settings action CREATE");
        writeBytes(fd,response(q,Done,integers({0})));
        q=readFrame(fd); check(u32(q.data()+8)==Focus,"settings action FOCUS");
        writeBytes(fd,response(q,Snapshot,state()));
        writeBytes(fd,response(q,Done,integers({0})));
        q=readFrame(fd); check(u32(q.data()+8)==Key,"settings action clear composition");
        writeBytes(fd,response(q,Snapshot,integers({1,0,0,0,0,0,0,0,0,0})));
        writeBytes(fd,response(q,Done,integers({0})));
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"launcher must not send worker requests");
    });
    auto manager=mock.directory+"/settings.sock";
    auto launcher=mock.directory+"/launcher with spaces.sh";
    auto schema=mock.directory+"/schema with spaces;literal.json";
    auto output=mock.directory+"/launched";
    { std::ofstream file(schema); file << "{}"; }
    { std::ofstream file(launcher); file << "printf '%s\\n' \"$@\" > '" << output << "'\n"; }
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    setenv("ATOK_FCITX_SETTINGS_SOCKET",manager.c_str(),1);
    setenv("ATOK_FCITX_SETTINGS_LAUNCHER",launcher.c_str(),1);
    setenv("ATOK_SETTINGS_SCHEMA",schema.c_str(),1); setenv("ATOK_SETTINGS_PYTHON","/bin/sh",1);
    char arg0[]="atok-test", arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
    {
        fcitx::Instance instance(2,args); instance.initialize();
        auto ic=std::make_unique<TestContext>(instance.inputContextManager());
        Engine engine(&instance);
        auto *action=instance.userInterfaceManager().lookupAction("atokx3-settings");
        check(action,"settings action registered");
        action->activate(nullptr);
        check(access(output.c_str(),F_OK)!=0,"uninitialized session must not launch");
        ic->focusIn();
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(ic.get(),fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,activation);
        auto actions=ic->statusArea().actions(fcitx::StatusGroup::InputMethod);
        check(actions.size()==1 && actions.front()==action,"settings action exposed in ATOK status area");
        action->activate(ic.get());
        check(access(output.c_str(),F_OK)!=0,"busy session must not launch");
        unsigned stage=0;
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+1000,0,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (!engine.busy() && stage==0) {
                    action->activate(ic.get());
                    check(access(output.c_str(),F_OK)!=0,"composition must not launch settings");
                    fcitx::KeyEvent key(ic.get(),fcitx::Key(FcitxKey_BackSpace));
                    engine.keyEvent(entry,key); check(key.accepted(),"composition clear key accepted");
                    ++stage;
                } else if (!engine.busy() && stage==1) { action->activate(ic.get()); ++stage; }
                std::ifstream file(output); std::string a,b,c;
                if (std::getline(file,a) && std::getline(file,b) && std::getline(file,c)) {
                    check(a==schema && b=="--manager-socket" && c==manager,"literal launcher argv / management endpoint");
                    std::cout << "PASS settings launcher argument capture\n";
                    instance.eventLoop().exit();
                }
                timer->setNextInterval(1000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop());
    }
    for (auto name : {"ATOK_FCITX_SETTINGS_SOCKET","ATOK_FCITX_SETTINGS_LAUNCHER","ATOK_SETTINGS_SCHEMA","ATOK_SETTINGS_PYTHON"})
        unsetenv(name);
    unlink(launcher.c_str()); unlink(schema.c_str()); unlink(output.c_str());
    mock.wait();
    std::cout << "PASS Fcitx settings action / initialized-idle-composition guards / literal argv / manager-only launch\n";
}
void securityTest() {
    Mock mock([](int) {});
    fcitx::EventLoop loop; unsigned failures=0;
    AsyncClient client(loop,[](const Request &,const Reply &) {},[&](const std::string &) { ++failures; });
    chmod(mock.directory.c_str(),0755);
    check(!client.connect(mock.path) && failures==1,"public socket parent must be rejected");
    SettingsBroker broker(loop,[](uint32_t,const Bytes &) { return false; });
    check(!broker.listen(mock.directory+"/manager.sock"),"public manager parent must be rejected");
    chmod(mock.directory.c_str(),0700); chmod(mock.path.c_str(),0666);
    check(!client.connect(mock.path) && failures==2,"public socket must be rejected");
    check(!client.connect("relative.sock") && failures==3,"relative socket must be rejected");
    check(!broker.listen(mock.path),"existing worker socket must not be removed by broker");
    check(!broker.listen("relative.sock"),"relative manager path must be rejected");
    std::cout << "PASS private-directory / socket-mode / absolute-path validation\n";
}
void realResetTest(const char *socket) {
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",socket,1);
    setenv("ATOK_FCITX_INLINE_PREEDIT","1",1);
    char arg0[]="atok-reset-real", arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
    fcitx::Instance instance(2,args); instance.initialize();
    TestContext ic(instance.inputContextManager()); ic.focusIn(); Engine engine(&instance);
    fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
    fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
    engine.activate(entry,activation);
    auto key=[&](fcitx::KeySym sym) {
        fcitx::KeyEvent event(&ic,fcitx::Key(sym)); engine.keyEvent(entry,event);
        check(event.accepted(),"real reset connection lost");
    };
    auto type=[&](const std::string &word) { for (unsigned char c:word) key(static_cast<fcitx::KeySym>(c)); };
    unsigned stage=0, test=0; std::string expected;
    auto resetAndReturn=[&] {
        engine.reset(entry,activation); engine.reset(entry,activation);
        ic.focusOut();
        fcitx::InputContextEvent out(&ic,fcitx::EventType::InputContextFocusOut);
        engine.deactivate(entry,out);
        ic.focusIn(); engine.activate(entry,activation);
        type("hashi"); key(FcitxKey_space); // Input arrives before STATE/Escape completes.
        stage=4;
    };
    auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+10000,1,
        [&](fcitx::EventSourceTime *timer,uint64_t) {
            if (!engine.busy()) {
                if (stage==0) {
                    type(test==3 ? "watashihanihongowonyuuryokushimasu" : "kanji");
                    if (test>=1) key(FcitxKey_space);
                    if (test>=2) key(FcitxKey_space);
                    stage=1;
                    if (test>=4) {
                        if (test==4) key(FcitxKey_Return); // Pending old COMMIT must not reach new focus.
                        resetAndReturn();
                    }
                } else if (stage==1) {
                    check(!ic.inputPanel().clientPreedit().empty(),"real reset initial inline composition");
                    resetAndReturn();
                } else if (stage==4) {
                    check(ic.commits.size()==test && ic.forwards.empty(),"old output / internal Escape leaked");
                    expected=ic.inputPanel().clientPreedit().toString(); check(!expected.empty(),"reinput after reset");
                    check(expected=="橋" || expected=="箸","old reading must not mix into immediate reinput");
                    key(FcitxKey_Return); stage=5;
                } else {
                    check(ic.commits.size()==test+1 && ic.commits.back()==expected && ic.forwards.empty(),"reinput LE commit once");
                    std::cout << "PASS real inline reset case=" << test << " / duplicate reset / unfocus / refocus / commit=" << expected << '\n';
                    if (++test==6) instance.eventLoop().exit();
                    else stage=0;
                }
            }
            timer->setNextInterval(10000); timer->setOneShot(); return true;
        });
    run(instance.eventLoop());
}
void realTest(const char *socket) {
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",socket,1);
    char arg0[]="atok-test", arg1[]="--disable=all"; char *args[]={arg0,arg1};
    optind=0;
    fcitx::Instance instance(2,args); instance.initialize(); Engine engine(&instance);
    auto ic=std::make_unique<TestContext>(instance.inputContextManager()); ic->focusIn();
    fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
    fcitx::InputContextEvent activation(ic.get(),fcitx::EventType::InputContextFocusIn); engine.activate(entry,activation);
    auto key=[&](fcitx::KeySym sym, fcitx::KeyStates modifiers=fcitx::KeyStates()) {
        fcitx::KeyEvent event(ic.get(),fcitx::Key(sym,modifiers)); engine.keyEvent(entry,event);
        check(event.filtered()&&event.accepted(),"real worker unavailable / key not accepted");
    };
    auto convert=[&](const std::string &word) {
        for (unsigned char c : word) key(static_cast<fcitx::KeySym>(c));
        key(FcitxKey_space); key(FcitxKey_space);
    };
    convert("kanji"); unsigned stage=0; uint64_t idleStart=0; std::string expected; int candidateCursor=0;
    auto highlighted=[&] {
        std::string result;
        const auto &preedit=ic->inputPanel().preedit();
        for (size_t i=0;i<preedit.size();++i)
            if (preedit.formatAt(i).test(fcitx::TextFormatFlag::HighLight)) result+=preedit.stringAt(i);
        return result;
    };
    std::string originalSegment;
    auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+10000,1,
        [&](fcitx::EventSourceTime *timer,uint64_t) {
            if (!engine.busy()) {
                if (stage==0) {
                    expected=ic->inputPanel().preedit().toString(); check(!expected.empty(),"real preedit missing");
                    check(ic->inputPanel().clientPreedit().empty(),"inline preedit must be empty");
                    std::cout << "REAL preedit=" << expected << '\n'; key(FcitxKey_Return); ++stage;
                } else if (stage==1) {
                    check(ic->commits==std::vector<std::string>({expected}),"LE commit must match current preedit");
                    std::cout << "PASS real LE commit through Fcitx context=" << expected << '\n';
                    convert("hashi"); key(FcitxKey_Escape); ++stage;
                } else if (stage==2) {
                    std::cout << "REAL after Esc preedit=" << ic->inputPanel().preedit().toString()
                              << " commits=" << ic->commits.size() << " forwards=" << ic->forwards.size() << '\n';
                    check(ic->inputPanel().preedit().empty() && ic->commits.size()==1,"Esc must cancel without commit");
                    key(FcitxKey_Return); ++stage;
                } else if (stage==3) {
                    check(ic->forwards.size()==1 && ic->forwards[0].sym()==FcitxKey_Return && ic->commits.size()==1,"Enter FORWARD must occur once");
                    std::cout << "PASS real Esc / Enter FORWARD once\n";
                    idleStart=fcitx::now(CLOCK_MONOTONIC); ++stage;
                } else if (stage==4 && fcitx::now(CLOCK_MONOTONIC)-idleStart>=12000000) {
                    key(FcitxKey_a); ++stage;
                } else if (stage==5) {
                    check(!ic->inputPanel().preedit().empty(),"heartbeat failed during idle");
                     std::cout << "PASS real 12-second idle / STATE heartbeat / resumed input\n";
                     key(FcitxKey_BackSpace); stage=50;
                 } else if (stage==50) {
                     check(ic->inputPanel().preedit().empty(),"Backspace must delete the last preedit character");
                     check(ic->forwards.size()==1 && ic->commits.size()==1,"Backspace must not reach the document or commit");
                     std::cout << "PASS real Backspace removes preedit without document deletion\n";
                     key(FcitxKey_Escape); stage=6;
                 } else if (stage==6) {
                     convert("kanji"); ++stage;
                 } else if (stage==7) {
                     auto list=ic->inputPanel().candidateList();
                     check(list && list->size()>0 && list->toPageable() && list->toPageable()->hasNext(),"real candidate first page missing");
                     unsigned comments=0;
                     for (int i=0;i<list->size();++i) {
                         if (!list->candidate(i).comment().toString().empty()) {
                             ++comments;
                             std::cout << "REAL candidate=" << list->candidate(i).text().toString()
                                       << " comment=" << list->candidate(i).comment().toString() << '\n';
                         }
                     }
                     std::cout << "REAL nonempty candidate comments=" << comments << '\n';
                     candidateCursor=list->cursorIndex(); key(FcitxKey_Down); stage=70;
                 } else if (stage==70) {
                     auto list=ic->inputPanel().candidateList();
                     check(list && list->cursorIndex()!=candidateCursor,"Down must move the LE candidate cursor");
                     key(FcitxKey_Up); stage=71;
                 } else if (stage==71) {
                     auto list=ic->inputPanel().candidateList();
                     check(list && list->cursorIndex()==candidateCursor,"Up must restore the LE candidate cursor");
                     std::cout << "PASS real Down / Up candidate cursor and PageDown / PageUp mapping\n";
                     key(FcitxKey_Page_Down); stage=8;
                 } else if (stage==8) {
                     auto list=ic->inputPanel().candidateList();
                     check(list && list->toPageable()->hasPrev(),"real next page missing");
                     key(FcitxKey_Page_Up); ++stage;
                 } else if (stage==9) {
                     auto list=ic->inputPanel().candidateList();
                     check(list && !list->toPageable()->hasPrev() && list->toPageable()->hasNext(),"real previous page did not return");
                     list->toPageable()->next(); ++stage;
                 } else if (stage==10) {
                     auto list=ic->inputPanel().candidateList();
                     check(list && list->size()>0 && list->toPageable()->hasPrev(),"real second page missing");
                     expected=list->candidate(0).text().toString();
                     list->candidate(0).select(ic.get());
                     list->candidate(0).select(ic.get()); // Duplicate selection must be ignored.
                     ++stage;
                 } else if (stage==11) {
                     check(ic->commits.size()==2 && ic->commits.back()==expected,"real page-two click must commit current LE candidate exactly once");
                     check(!ic->inputPanel().candidateList(),"real click must hide candidates");
                     std::cout << "PASS real Fcitx candidate pages next / prev / page-two click commit=" << expected << '\n';
                     convert("watashihanihongowonyuuryokushimasu"); ++stage;
                 } else if (stage==12) {
                     originalSegment=highlighted();
                     std::cout << "REAL selected segment=" << originalSegment << " preedit=" << ic->inputPanel().preedit().toString() << '\n';
                     check(!originalSegment.empty() && ic->inputPanel().preedit().size()>1,"real multi-segment highlighting missing");
                     key(FcitxKey_Right,fcitx::KeyState::Shift); ++stage;
                 } else if (stage==13) {
                     std::cout << "REAL Shift+Right segment=" << highlighted() << '\n';
                     check(highlighted()!=originalSegment && !highlighted().empty(),"Shift+Right must move the selected segment");
                     key(FcitxKey_Left,fcitx::KeyState::Shift); ++stage;
                 } else if (stage==14) {
                     check(highlighted()==originalSegment,"Shift+Left must restore the selected segment");
                     key(FcitxKey_Right); stage=140;
                 } else if (stage==140) {
                     std::cout << "REAL Right extended segment=" << highlighted() << '\n';
                     check(highlighted()==originalSegment+"に","Right must extend the reading boundary by one kana");
                     key(FcitxKey_Left); stage=141;
                 } else if (stage==141) {
                     check(highlighted()==originalSegment,"Left must contract the reading boundary");
                     key(FcitxKey_space); stage=142;
                 } else if (stage==142) {
                     expected=ic->inputPanel().preedit().toString(); key(FcitxKey_Return); stage=15;
                 } else if (stage==15) {
                     check(ic->commits.size()==3 && ic->commits.back()==expected,"segment conversion LE commit");
                     std::cout << "PASS real segment highlight / Shift arrows move / Right extends / Left contracts / LE commit\n";
                     convert("taishou"); ++stage;
                 } else if (stage==16) {
                     auto list=ic->inputPanel().candidateList();
                     check(list && list->size()>0,"taishou candidates missing");
                     for (int i=0;i<list->size();++i)
                         std::cout << "REAL taishou candidate=" << list->candidate(i).text().toString()
                                   << " comment=" << list->candidate(i).comment().toString() << '\n';
                     key(FcitxKey_Up); stage=160;
                 } else if (stage==160) {
                     auto list=ic->inputPanel().candidateList();
                     check(list && list->candidate(list->cursorIndex()).text().toString()=="対象","select taishou target");
                     key(FcitxKey_End); stage=161;
                 } else if (stage==161) {
                     auto list=ic->inputPanel().candidateList();
                     check(list && list->size()>0,"homonym candidate list missing");
                     unsigned explained=0;
                     for (int i=0;i<list->size();++i) {
                         const auto word=list->candidate(i).text().toString();
                         const auto comment=list->candidate(i).comment().toString();
                         if (word=="対象" || word=="対照" || word=="対称") {
                             check(comment.find('\n')!=std::string::npos,"homonym meaning and example missing");
                             ++explained;
                             std::cout << "REAL homonym=" << word << " comment=" << comment << '\n';
                         }
                     }
                     check(explained==3,"taishou homonym explanations missing");
                     key(FcitxKey_End,fcitx::KeyState::Shift); stage=162;
                 } else if (stage==162) {
                     auto list=ic->inputPanel().candidateList();
                     check(list && list->candidate(0).comment().toString().empty(),"Shift+End must hide homonym comments");
                     key(FcitxKey_End); stage=163;
                 } else if (stage==163) {
                     auto list=ic->inputPanel().candidateList();
                     check(list && !list->candidate(0).comment().toString().empty(),"End must reopen homonym comments");
                     list->candidate(0).select(ic.get()); stage=164;
                 } else if (stage==164) {
                     check(ic->commits.size()==4 && ic->commits.back()=="対象","homonym annotation must not enter commit");
                     std::cout << "PASS real taishou End / Shift+End homonym meaning+example and text-only click commit\n";
                     stage=17;
                 } else if (stage==17) {
                     ic.reset(); ++stage;
                 } else if (stage==18) {
                    instance.eventLoop().exit(); return true;
                }
            }
            timer->setNextInterval(10000); timer->setOneShot(); return true;
        });
    auto guard=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+20000000,1,
        [](fcitx::EventSourceTime *,uint64_t) -> bool { throw std::runtime_error("real worker test hung"); });
     check(instance.eventLoop().exec(),"real event loop failed"); check(stage==18,"real test incomplete");
    std::cout << "PASS real context destruction (headless; not GUI verification)\n";
}
void realSettingsTest(const char *workerPath,const char *managerPath) {
    // The worker already has a policy; enable the engine's initial mode read.
    setenv("ATOK_SETTINGS_POLICY","worker-policy-enabled",1);
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
    setenv("ATOK_FCITX_SOCKET",workerPath,1);
    setenv("ATOK_FCITX_SETTINGS_SOCKET",managerPath,1);
    char arg0[]="atok-test", arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
    fcitx::Instance instance(2,args); instance.initialize(); Engine engine(&instance);
    std::string customPath=std::string(managerPath).substr(0,std::string(managerPath).find_last_of('/'))+"/custom.xkb";
    {
        std::ofstream out(customPath);
        out << "partial alphanumeric_keys xkb_symbols \"kana\" {\n"
               "include \"jp(kana)\"\n"
               "key <AC01> { [ kana_KA ] };\n"
               "key <TLDE> { [ voicedsound ] };\n"
               "key <BKSL> { [ kana_RO, U3091 ] };\n"
               "key <AC04> { [ kana_HA, U308E ] };\n"
               "key <AB04> { [ kana_HI, U3090 ] };\n"
               "key <AD05> { [ kana_KA, U30F5 ] };\n};\n";
    }
    auto ic=std::make_unique<TestContext>(instance.inputContextManager()); ic->focusIn();
    fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
    fcitx::InputContextEvent activation(ic.get(),fcitx::EventType::InputContextFocusIn);
    engine.activate(entry,activation);
    int manager=socket(AF_UNIX,SOCK_STREAM|SOCK_NONBLOCK|SOCK_CLOEXEC,0);
    check(manager>=0,"manager socket");
    sockaddr_un address{}; address.sun_family=AF_UNIX;
    check(std::strlen(managerPath)<sizeof(address.sun_path),"manager path");
    std::strcpy(address.sun_path,managerPath);
    check(connect(manager,reinterpret_cast<sockaddr *>(&address),sizeof(address))==0,"manager connect");
    Bytes incoming,lastSettings;
    uint32_t serial=0,revision=0,oldValue=0,newValue=0,code=0;
    bool complete=false; unsigned stage=0;
    auto request=[&](uint32_t type,Bytes payload) {
        complete=false; code=0;
        writeBytes(manager,encode({type,0,std::move(payload)},++serial));
    };
    auto key=[&](fcitx::KeySym sym) {
        fcitx::KeyEvent event(ic.get(),fcitx::Key(sym)); engine.keyEvent(entry,event);
        check(event.filtered()&&event.accepted(),"settings integration key rejected unexpectedly");
    };
    auto physical=[&](fcitx::KeySym sym,uint32_t code,fcitx::KeyStates mods=fcitx::KeyStates{}) {
        fcitx::KeyEvent event(ic.get(),fcitx::Key(sym,mods,code)); engine.keyEvent(entry,event);
        check(event.filtered()&&event.accepted(),"physical kana key rejected");
    };
    auto choices=[&] {
        size_t pos=8;
        auto field=[&] {
            check(pos+4<=lastSettings.size(),"settings text length");
            size_t end=pos+4+2*u32(lastSettings.data()+pos);
            check(end<=lastSettings.size(),"settings text boundary");
            Bytes out(lastSettings.begin()+pos,lastSettings.begin()+end); pos=end; return out;
        };
        revision=u32(lastSettings.data()); check(u32(lastSettings.data()+4)==1,"one-item test policy required");
        field(); field(); auto current=field();
        auto n=u32(lastSettings.data()+pos); pos+=4; check(n==2,"two choices required");
        bool foundOld=false,foundNew=false;
        for (unsigned i=0;i<n;++i) {
            auto number=u32(lastSettings.data()+pos); pos+=4;
            if (field()==current) { oldValue=number; foundOld=true; }
            else { newValue=number; foundNew=true; }
        }
        check(foundOld&&foundNew,"initial value must match enum");
    };
    std::string expected;
    auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,1,
        [&](fcitx::EventSourceTime *timer,uint64_t) {
            uint8_t buffer[4096];
            for (;;) {
                auto n=recv(manager,buffer,sizeof(buffer),0);
                if (n<0 && (errno==EAGAIN || errno==EWOULDBLOCK)) break;
                check(n>0,"manager disconnected"); incoming.insert(incoming.end(),buffer,buffer+n);
            }
            while (incoming.size()>=4 && incoming.size()>=u32(incoming.data())+4) {
                auto length=u32(incoming.data());
                check(length>=16 && length<=MaxFrame,"manager frame");
                Bytes frame(incoming.begin(),incoming.begin()+length+4);
                incoming.erase(incoming.begin(),incoming.begin()+length+4);
                auto r=decode(frame); check(r.request==serial && r.session==0,"manager reply identity");
                if (r.type==SettingsSnapshot) lastSettings=r.payload;
                if (r.type==Error) code=r.code;
                if (r.type==Done) { check(r.code==code,"manager completion"); complete=true; }
            }
            if (stage==0 && !engine.busy()) {
                fcitx::RawConfig raw; raw.setValueByPath("KanaKeymap",customPath); engine.setConfig(raw);
                fcitx::RawConfig saved; engine.getConfig()->save(saved);
                check(saved.get("KanaKeymap")->value()==customPath,"custom Fcitx config accepted before input");
                request(SettingsRead,integers({1})); stage=1;
            }
            else if (stage==1 && complete) {
                check(!code,"manager READ"); choices(); key(FcitxKey_a); stage=2;
            } else if (stage==2 && !engine.busy()) {
                check(!ic->inputPanel().preedit().empty(),"composition before Apply");
                request(SettingsApply,integers({revision,1,0,newValue})); stage=3;
            } else if (stage==3 && complete) {
                check(code==3,"Apply must reject preedit without disabling input");
                key(FcitxKey_Escape); stage=4;
            } else if (stage==4 && !engine.busy()) {
                check(ic->inputPanel().preedit().empty(),"cancel composition");
                request(SettingsRead,integers({1})); stage=5;
            } else if (stage==5 && complete) {
                check(!code,"resync READ"); revision=u32(lastSettings.data());
                request(SettingsApply,integers({revision,1,0,newValue})); stage=6;
            } else if (stage==6 && complete) {
                check(!code,"Apply new enum"); revision=u32(lastSettings.data());
                physical(FcitxKey_a,38); stage=600;
            } else if (stage==600 && !engine.busy()) {
                check(ic->inputPanel().preedit().toString()=="か","custom Fcitx map A -> ka in ATOK kana mode");
                physical(FcitxKey_grave,49); stage=603;
            } else if (stage==603 && !engine.busy()) {
                check(ic->inputPanel().preedit().toString()=="が","symbols US grave-position dakuten in real LE");
                // Changes during composition must not alter the accepted setting.
                fcitx::RawConfig raw; raw.setValueByPath("KanaKeymap",""); engine.setConfig(raw);
                fcitx::RawConfig saved; engine.getConfig()->save(saved);
                check(saved.get("KanaKeymap")->value()==customPath,"reject layout change during composition");
                physical(FcitxKey_Escape,9); stage=601;
            } else if (stage==601 && !engine.busy()) {
                check(ic->inputPanel().preedit().empty(),"cancel custom kana reading");
                physical(FcitxKey_backslash,51); stage=604;
            } else if (stage==604 && !engine.busy()) {
                check(ic->inputPanel().preedit().toString()=="ろ","symbols US backslash-position ro in real LE");
                physical(FcitxKey_Escape,9); stage=605;
            } else if (stage==605 && !engine.busy()) {
                check(ic->inputPanel().preedit().empty(),"cancel ro reading");
                physical(FcitxKey_F,41,fcitx::KeyState::Shift);
                physical(FcitxKey_V,55,fcitx::KeyState::Shift);
                physical(FcitxKey_bar,51,fcitx::KeyState::Shift);
                physical(FcitxKey_T,28,fcitx::KeyState::Shift); stage=606;
            } else if (stage==606 && !engine.busy()) {
                check(ic->inputPanel().preedit().toString()=="ゎゐゑヵ","extended Shift kana via addon and LE");
                physical(FcitxKey_Return,36); stage=607;
            } else if (stage==607 && !engine.busy()) {
                check(ic->commits==std::vector<std::string>{"ゎゐゑヵ"},"extended kana LE commit");
                ic->commits.clear();
                physical(FcitxKey_t,28); physical(FcitxKey_y,29);
                physical(FcitxKey_d,40); physical(FcitxKey_bracketleft,34);
                stage=60;
            } else if (stage==60 && !engine.busy()) {
                check(ic->inputPanel().preedit().toString()=="かんじ","XKB kana mode reading");
                physical(FcitxKey_space,65); physical(FcitxKey_space,65); stage=61;
            } else if (stage==61 && !engine.busy()) {
                check(ic->inputPanel().preedit().toString()=="漢字","XKB kana conversion");
                physical(FcitxKey_Return,36); stage=62;
            } else if (stage==62 && !engine.busy()) {
                check(ic->commits==std::vector<std::string>{"漢字"},"XKB kana commit");
                ic->commits.clear();
                fcitx::RawConfig raw; raw.setValueByPath("KanaKeymap",""); engine.setConfig(raw);
                request(SettingsApply,integers({revision,1,0,oldValue})); stage=7;
            } else if (stage==7 && complete) {
                check(!code,"restore enum");
                ic->focusOut(); fcitx::InputContextEvent e(ic.get(),fcitx::EventType::InputContextFocusOut);
                engine.deactivate(entry,e); ic->focusIn(); engine.activate(entry,activation);
                for (auto sym : {FcitxKey_k,FcitxKey_a,FcitxKey_n,FcitxKey_j,FcitxKey_i,FcitxKey_space,FcitxKey_space}) key(sym);
                stage=8;
            } else if (stage==8 && !engine.busy()) {
                expected=ic->inputPanel().preedit().toString(); check(!expected.empty(),"input after Finish");
                key(FcitxKey_Return); stage=9;
            } else if (stage==9 && !engine.busy()) {
                check(ic->commits==std::vector<std::string>({expected}),"commit routing after settings/focus");
                ic.reset(); stage=10;
            } else if (stage==10 && !engine.busy()) {
                instance.eventLoop().exit(); return true;
            }
            timer->setNextInterval(5000); timer->setOneShot(); return true;
        });
    auto guard=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+15000000,1,
        [](fcitx::EventSourceTime *,uint64_t) -> bool { throw std::runtime_error("settings integration hung"); });
    check(instance.eventLoop().exec() && stage==10,"settings integration incomplete");
    ::close(manager);
    unlink(customPath.c_str());
    std::cout << "PASS real private addon broker READ/APPLY/restore; preedit refusal; focus and input continuation=" << expected << '\n';
}
void realSettingsService(const char *workerPath,const char *managerPath,const char *marker) {
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",workerPath,1);
    setenv("ATOK_FCITX_SETTINGS_SOCKET",managerPath,1);
    char arg0[]="atok-test",arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
    fcitx::Instance instance(2,args); instance.initialize(); Engine engine(&instance);
    auto ic=std::make_unique<TestContext>(instance.inputContextManager()); ic->focusIn();
    fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
    fcitx::InputContextEvent activation(ic.get(),fcitx::EventType::InputContextFocusIn);
    engine.activate(entry,activation);
    unsigned stage=0; std::string expected;
    auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,1,
        [&](fcitx::EventSourceTime *timer,uint64_t) {
            if (!engine.busy()) {
                if (stage==0) {
                    std::ofstream(std::string(marker)+".ready") << "ready\n"; stage=1;
                } else if (stage==1 && access(marker,F_OK)==0) {
                    for (auto sym : {FcitxKey_k,FcitxKey_a,FcitxKey_n,FcitxKey_j,FcitxKey_i,FcitxKey_space,FcitxKey_space}) {
                        fcitx::KeyEvent event(ic.get(),fcitx::Key(sym)); engine.keyEvent(entry,event);
                        check(event.filtered(),"input continuation filtered");
                    }
                    stage=2;
                } else if (stage==2) {
                    expected=ic->inputPanel().preedit().toString(); check(!expected.empty(),"post Qt input");
                    fcitx::KeyEvent event(ic.get(),fcitx::Key(FcitxKey_Return)); engine.keyEvent(entry,event); stage=3;
                } else if (stage==3) {
                    check(ic->commits==std::vector<std::string>({expected}),"post Qt commit"); ic.reset(); stage=4;
                } else if (stage==4) { instance.eventLoop().exit(); return true; }
            }
            timer->setNextInterval(5000); timer->setOneShot(); return true;
        });
    auto guard=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+20000000,1,
        [](fcitx::EventSourceTime *,uint64_t) -> bool { throw std::runtime_error("Qt service deadline"); });
    check(instance.eventLoop().exec() && stage==4,"Qt service incomplete");
    std::cout << "PASS Qt management client then headless addon input continuation=" << expected << '\n';
}
int main(int argc, char **argv) {
    // Never read or write the caller's existing Fcitx configuration in tests.
    if (mkdir("/tmp/opencode",0700)<0 && errno!=EEXIST) {
        std::cerr << "FAIL test temporary root\n"; return 1;
    }
    char home[]="/tmp/opencode/atok-test-config-XXXXXX";
    if (!mkdtemp(home)) { std::cerr << "FAIL test config directory\n"; return 1; }
    setenv("FCITX_CONFIG_HOME",home,1);
    std::cout << std::unitbuf;
    try {
        if (argc==2 && std::string(argv[1])=="--settings-action") { settingsActionTest(); return 0; }
        if (argc==3 && std::string(argv[1])=="--check-kana-file") {
            KanaLayout layout; std::string error;
            check(layout.loadFile(argv[2],error),error.c_str());
            for (auto code : {49u,10u,11u,12u,13u,14u,15u,16u,17u,18u,19u,20u,21u,
                              24u,25u,26u,27u,28u,29u,30u,31u,32u,33u,34u,35u,51u,
                              38u,39u,40u,41u,42u,43u,44u,45u,46u,47u,48u,
                              52u,53u,54u,55u,56u,57u,58u,59u,60u,61u}) {
              for (auto modifier : {0u,1u}) {
                auto mapped=layout.map(fcitx::Key(FcitxKey_a,fcitx::KeyStates(modifier),code));
                check(bool(mapped),"selected physical key cannot be mapped");
                std::cout << "keycode=" << code << " shift=" << modifier << " LE keyCode=" << (*mapped)[0]
                          << " keyChar=U+" << std::hex << (*mapped)[1] << std::dec << '\n';
              }
            }
            std::cout << "PASS custom kana file compiled read-only\n"; return 0;
        }
        if (argc==3 && std::string(argv[1])=="--real") { realTest(argv[2]); return 0; }
        if (argc==3 && std::string(argv[1])=="--real-reset") { realResetTest(argv[2]); return 0; }
        if (argc==4 && std::string(argv[1])=="--real-settings") { realSettingsTest(argv[2],argv[3]); return 0; }
        if (argc==5 && std::string(argv[1])=="--settings-service") { realSettingsService(argv[2],argv[3],argv[4]); return 0; }
        protocolTests(); macKanaSampleTest(); connectorConfigTest(); normalTest(); kanaStartupTest(false); kanaStartupTest(true);
        kanaStartupTest(false,true); kanaStartupTest(true,true);
        for (auto mode : {"id","session","error","oversize","partial","commit-eof","timeout"}) failureTest(mode);
        queueTest(); coreLifecycleTest();
        for (int mode=0;mode<=7;++mode) emptyResetTest(mode);
        for (int mode=0;mode<=8;++mode) resetRaceTest(mode);
        resetQueueLimitTest();
        engineTest(false); engineTest(true); lateReplyTest(); lateReplyTest(true); candidateTest(); securityTest();
        settingsActionTest();
        return 0;
    } catch (const std::exception &e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; }
}
