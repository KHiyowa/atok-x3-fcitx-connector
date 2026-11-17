/* Notification-driven detail windows: synthetic IPC only, no product assets. */
#define main existing_client_main
#include "test_client.cpp"
#undef main
#include <sys/mman.h>

namespace {
void ascii(Bytes &b,const std::string &s) {
    put(b,s.size()); for (unsigned char c:s) { b.push_back(0); b.push_back(c); }
}
struct Action { uint32_t sequence,kind,origin; std::string selected; };
Bytes actionState(bool composing,const std::vector<Action> &actions={}) {
    Bytes b=integers({1,composing?1u:0u,composing?1u:0u,composing?1u:0u,
        composing?1u:0u,composing?1u:0u,0,composing?1u:0u});
    ascii(b,composing?"a":""); if (composing) ascii(b,"a");
    put(b,composing?1:0); if (composing) put(b,0);
    if (composing) ascii(b,"ordinary-comment");
    // schema 3 retains schema-2 detail flags, then a bounded action batch.
    put(b,3); put(b,composing?1:0); if (composing) put(b,3);
    put(b,actions.size());
    for (const auto &a:actions) {
        for (auto n:{0u,a.sequence,2u,a.kind,a.origin}) put(b,n);
        ascii(b,a.selected);
    }
    return b;
}
std::vector<std::string> captured(const std::string &path) {
    std::ifstream in(path,std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(in)),{});
    std::vector<std::string> frames; size_t off=0;
    while (off+4<=bytes.size()) {
        uint32_t n=u32(reinterpret_cast<const uint8_t *>(bytes.data()+off));
        if (n>bytes.size()-off-4) break;
        frames.push_back(bytes.substr(off+4,n)); off+=4+n;
    }
    return frames;
}
size_t countAction(const std::vector<std::string> &frames,const std::string &action) {
    return std::count_if(frames.begin(),frames.end(),[&](const auto &s) {
        return s.find("\"action\":\""+action+"\"")!=std::string::npos;
    });
}
int helper() {
    int fd=open(std::getenv("ATOK_WINDOW_ACTION_CAPTURE"),O_WRONLY|O_APPEND|O_CLOEXEC);
    if (fd<0) return 2;
    char b[4096]; ssize_t n;
    while ((n=read(STDIN_FILENO,b,sizeof(b)))>0) if (write(fd,b,n)!=n) { close(fd); return 3; }
    close(fd); return 0;
}
void test(const std::string &mode) {
    const bool noAction=mode=="no-action";
    const bool hideQuery=mode=="hide-query";
    const bool internalOnly=mode=="internal-only";
    const bool stale=mode=="focus-cancel";
    const bool duplicate=mode=="duplicate";
    const bool unsupported=mode=="legacy";
    const bool closeTest=mode=="close";
    const bool disabled=mode=="disabled";
    const bool badDone=mode=="failed-done";
    const bool shared=mode=="shared-explain";
    const bool reselectShow=mode=="reselect-show";
    const bool silentEnd=mode=="silent-end";
    const bool internalShow=mode=="internal-show";
    const bool staleShow=mode=="stale-show";
    const bool selectionMode=reselectShow||silentEnd||internalShow||staleShow;
    const bool autoHide=mode=="auto-hide-new-candidate";
    const bool autoCloseDisplayed=mode=="auto-close-same-displayed";
    const bool autoClosePending=mode=="auto-close-same-pending";
    const bool autoClose=autoCloseDisplayed||autoClosePending;
    const bool autoDelay=autoHide||autoClose;
    const bool openOnly=mode=="open-end" || mode=="open-shift-end" || mode=="open-letter" || mode=="open-ctrl-end";
    check(hideQuery||noAction||internalOnly||stale||duplicate||unsupported||closeTest||disabled||badDone||openOnly||shared||selectionMode||autoHide||autoClose||mode=="cycle",
          "unknown window action scenario");
    int ready[2]={-1,-1},resume[2]={-1,-1};
    if (stale) check(pipe2(ready,O_CLOEXEC|O_NONBLOCK)==0 && pipe2(resume,O_CLOEXEC)==0,"stale action handshake");
    char file[]="/tmp/opencode/atok-window-action-XXXXXX";
    int capture=mkstemp(file); check(capture>=0,"window action capture"); close(capture);
    // The mock runs in a forked process. A private atomic would never be
    // observed here, so the query counter must live in shared memory.
    auto *explainAfterHide=static_cast<unsigned *>(mmap(nullptr,sizeof(unsigned),
        PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0));
    check(explainAfterHide!=MAP_FAILED,"hide query shared counter");
    *explainAfterHide=0;
    Mock mock([&](int fd) {
        bool composing=false; unsigned keyCount=0,detailReads=0; std::vector<Action> previous;
        for (;;) {
            uint8_t probe; auto n=recv(fd,&probe,1,MSG_PEEK); check(n>=0,"action worker peek"); if (!n) break;
            auto q=readFrame(fd); uint32_t type=u32(q.data()+8);
            std::vector<Action> actions;
            if (type==AuxGet) {
                check(u32(q.data()+40)==0x04200003,"action fixture only read-only properties");
                const auto token=u32(q.data()+44);
                {
                    size_t off=52;
                    auto str=[&]() { auto len=u32(q.data()+off); off+=4; std::u16string s;
                        for(uint32_t i=0;i<len;++i){s.push_back(char16_t(q[off])<<8|q[off+1]);off+=2;} return s; };
                    auto section=str(),key=str();
                    auto append=[&](Bytes &b,const std::u16string &s) { put(b,s.size());for(auto c:s){b.push_back(c>>8);b.push_back(c);} };
                    if (key==u"漢字入力モード") writeBytes(fd,inputModeReply(q,false));
                    else if (key==u"入力文字種") {
                        auto b=integers({4,7,3,7,3,0x04300003,token,1,0,1});
                        for (const auto &s:{section,key,std::u16string(u"ひらがな")}) append(b,s);
                        writeBytes(fd,response(q,AuxReply,b));
                    } else {
                        check(key==u"同音語用例の表示" && str()==u"同音語用例の遅延表示","action settings keys");
                        auto b=integers({4,7,5,7,5,0x04300003,token,1,0,2});
                        for (const auto &s:{section,key,std::u16string(disabled?u"しない":u"する"),
                                           std::u16string(u"同音語用例の遅延表示"),std::u16string(autoDelay?u"する":u"しない")}) append(b,s);
                        writeBytes(fd,response(q,AuxReply,b));
                    }
                }
            } else if (type==Key) {
                ++keyCount; composing=!(autoDelay && keyCount==1);
                if (keyCount==2) {
                    const auto expected=mode=="open-letter"?uint32_t('B'):hideQuery?0x24u:0x23u;
                    const auto modifier=mode=="open-shift-end"?1u:mode=="open-letter"||mode=="open-end"||hideQuery?0u:2u;
                    check(u32(q.data()+20)==expected && u32(q.data()+28)==modifier,
                          "display key must reach ATOK unchanged, not be intercepted as fixed End");
                    if(autoHide||hideQuery) actions={{1,3,1,""}};
                    else if (!autoClose && !noAction && !unsupported) actions={{1,1,internalOnly?2u:1u,"electronic:1"}};
                } else if (keyCount==3) {
                    if(reselectShow) actions={{5,1,1,"electronic:1"}};
                    else if(silentEnd) actions={};
                    else if(internalShow) actions={{5,1,2,"electronic:1"}};
                    else if(staleShow) actions={{1,1,1,"electronic:1"}};
                    else actions={{5,(closeTest||autoClose)?3u:2u,1,""}};
                }
                if (stale && keyCount==2) {
                    char c='x'; check(write(ready[1],&c,1)==1,"notify pending user action");
                    check(read(resume[0],&c,1)==1,"release action after focus cancellation");
                }
                if (badDone && keyCount==2) {
                    writeBytes(fd,response(q,Snapshot,actionState(composing,actions)));
                    writeBytes(fd,response(q,Error,integers({5})));
                    writeBytes(fd,response(q,Done,integers({5}))); continue;
                }
            } else if (type==GetDetail || type==EnsureDetail || type==QueryDictionaries) {
                check(!noAction && !internalOnly && !unsupported && !disabled && !badDone && !stale,
                      "no verified user show means no detail acquisition");
                check(keyCount>=2,"manual details must not open before the user notification");
                if (type==GetDetail) {
                    ++detailReads; auto b=integers({2,1,1});ascii(b,"a");ascii(b,"");ascii(b,"homonym-body");
                    put(b,1);ascii(b,"a");ascii(b,"homonym-body");writeBytes(fd,response(q,DetailReply,b));
                } else if (type==QueryDictionaries) {
                    auto b=integers({2,1});ascii(b,"a");put(b,2);
                    for (const auto &id:{"electronic:0","electronic:1"}) {
                        ascii(b,id);ascii(b,id);ascii(b,std::string("body-")+id);put(b,0);
                    }
                    writeBytes(fd,response(q,DictionariesReply,b));
                }
                // Internal retrieval emits the same callbacks. Neither the
                // show nor clear is a user command to reopen/close the viewer.
                actions={{2,3,2,""},{3,1,2,"electronic:0"},{4,2,2,""}};
            } else if (type==QueryExplain && shared) {
                auto b=integers({1,0,1,1,1});ascii(b,"a");put(b,0);ascii(b,"explain-body");ascii(b,"000000000000");
                writeBytes(fd,response(q,ExplainReply,b));
            } else if (type==QueryPrediction || type==QueryExplain) {
                if(hideQuery && keyCount>=2 && type==QueryExplain) __atomic_add_fetch(explainAfterHide,1,__ATOMIC_RELAXED);
                writeBytes(fd,response(q,Error,integers({1})));writeBytes(fd,response(q,Done,integers({1})));continue;
            } else check(type==Create || type==Focus || type==State || type==QueryDictionaryAvailability || type==Destroy,
                         "unexpected request while processing window actions");
            if (duplicate && actions.empty()) actions=previous;
            if (!actions.empty() && actions.front().origin==1) previous=actions;
            if (unsupported) {
                auto old=integers({1,composing?1u:0u,composing?1u:0u,composing?1u:0u,
                    composing?1u:0u,composing?1u:0u,0,composing?1u:0u});
                ascii(old,composing?"a":"");if(composing)ascii(old,"a");put(old,composing?1:0);
                if(composing){put(old,0);ascii(old,"ordinary-comment");}
                writeBytes(fd,response(q,Snapshot,old));
            } else writeBytes(fd,response(q,Snapshot,actionState(composing,actions)));
            writeBytes(fd,response(q,Done,integers({0})));
        }
        check(keyCount>=2,"both initial and assigned display key must reach the worker");
        if (!hideQuery&&!noAction&&!internalOnly&&!stale&&!unsupported&&!disabled&&!badDone&&!autoClosePending) check(detailReads>=1,"verified open must acquire detail");
    // This scenario intentionally observes the full 8-second no-input window;
    // keep the mock's emergency alarm beyond that assertion interval.
    }, autoDelay ? 12 : 5);
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    const std::string privateHelper=privateTestHelper();
    check(!privateHelper.empty(),"create private window-action helper");
    setenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE","1",1);setenv("ATOK_FCITX_DETAIL_HELPER",privateHelper.c_str(),1);
    setenv("ATOK_WINDOW_ACTION_CAPTURE",file,1);
    {
        char a0[]="atok-window-actions",a1[]="--disable=all";char *args[]={a0,a1};optind=0;
        fcitx::Instance instance(2,args);instance.initialize();
        TestContext ic(instance.inputContextManager());ic.focusIn();Engine engine(&instance);
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);engine.activate(entry,activation);
        auto key=[&](fcitx::KeySym sym,fcitx::KeyStates mods=fcitx::KeyStates()) {
            fcitx::KeyEvent e(&ic,fcitx::Key(sym,mods));engine.keyEvent(entry,e);check(e.accepted(),"notification key accepted");
        };
        unsigned stage=0;uint64_t settled=0;bool cancelled=false;unsigned baseSelects=0;
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,1,
            [&](fcitx::EventSourceTime *timer,uint64_t now) {
                if(stale&&!cancelled&&stage==2) {
                    char c;if(read(ready[0],&c,1)==1){ic.focusOut();fcitx::InputContextEvent out(&ic,fcitx::EventType::InputContextFocusOut);
                        engine.deactivate(entry,out);cancelled=true;check(write(resume[1],&c,1)==1,"release obsolete action");}
                }
                if(!engine.busy()) {
                    if(stage==0){key(FcitxKey_a);stage=1;}
                    else if(stage==1){
                        fcitx::KeyStates mods;
                        if(mode=="open-shift-end")mods=fcitx::KeyStates(fcitx::KeyState::Shift);
                        else if(mode!="open-letter"&&mode!="open-end")mods=fcitx::KeyStates(fcitx::KeyState::Ctrl);
                        key(mode=="open-letter"?FcitxKey_b:hideQuery?FcitxKey_Home:FcitxKey_End,hideQuery?fcitx::KeyStates{}:mods);stage=2;
                    } else {
                        auto frames=captured(file);
                        auto detailFrames=frames;
                        detailFrames.erase(std::remove_if(detailFrames.begin(),detailFrames.end(),[](const auto &frame) {
                            return frame.find("\"scope\":\"explain\"")!=std::string::npos;
                        }),detailFrames.end());
                        auto displays=countAction(detailFrames,"display");
                        if(hideQuery) {
                            if(!settled) settled=now;
                            if(now-settled>300000) {
                                check(__atomic_load_n(explainAfterHide,__ATOMIC_RELAXED)>0,"Home HIDE must not suppress explanation query");
                                instance.eventLoop().exit();return true;
                            }
                        } else if(autoClosePending && stage==2) {
                            if(!settled) settled=now;
                            if(now-settled>=200000) { key(FcitxKey_End); stage=3; settled=now; }
                        } else if(autoClosePending && stage==3) {
                            check(displays==0,"same-identity HIDE before the automatic delay must not display");
                            if(now-settled>2200000){instance.eventLoop().exit();return true;}
                        } else if(autoCloseDisplayed && stage==2 && displays>0) {
                            check(displays==1,"automatic detail should display once before same-identity close");
                            key(FcitxKey_End); stage=3; settled=now;
                        } else if(autoCloseDisplayed && stage==3) {
                            check(displays==1 && countAction(detailFrames,"hide")>0,
                                  "same-identity HIDE closes the displayed automatic detail");
                            if(now-settled>2200000){instance.eventLoop().exit();return true;}
                        }
                        if(!autoClose && !hideQuery) {
                        const bool expectOpen=!noAction&&!internalOnly&&!unsupported&&!disabled&&!badDone&&!stale;
                        if(!expectOpen) {
                            check(displays==0 && countAction(frames,"next")==0,"unverified/internal action must not open or cycle");
                            if(!settled)settled=now;
                            if(now-settled>150000){instance.eventLoop().exit();return true;}
                        } else if(displays>0) {
                            if(stage==2) {
                                check(displays==1,"one user show must display once despite internal callbacks");
                                if(shared) {
                                    auto explainFrames=frames;
                                    explainFrames.erase(std::remove_if(explainFrames.begin(),explainFrames.end(),[](const auto &frame) {
                                        return frame.find("\"scope\":\"explain\"")==std::string::npos;
                                    }),explainFrames.end());
                                    check(countAction(explainFrames,"display")==1 && countAction(explainFrames,"hide")==0,
                                          "window command with unchanged input must retain explanation tabs");
                                }
                                if(!autoHide) check(std::any_of(frames.begin(),frames.end(),[](const auto &frame) {
                                    return frame.find("\"action\":\"display\"")!=std::string::npos &&
                                        frame.find("\"dictionaryId\":\"electronic:1\"")!=std::string::npos;
                                }),"initial tab must honor the user notification's selected dictionary, not the internal scan's last slot");
                                if(openOnly||autoHide){instance.eventLoop().exit();return true;}
                                if(selectionMode) {
                                    if(countAction(frames,"select")==0) {
                                        if(!settled) settled=now;
                                        check(now-settled<3000000,"initial SHOW must select its detail tab");
                                        timer->setNextInterval(5000);timer->setOneShot();return true;
                                    }
                                    baseSelects=countAction(frames,"select");
                                }
                                key(FcitxKey_End);stage=3;settled=now;
                            } else if(closeTest) {
                                if(countAction(frames,"hide")>0){instance.eventLoop().exit();return true;}
                            } else if(selectionMode) {
                                const auto selects=countAction(frames,"select");
                                check(displays>=1 && countAction(frames,"next")==0,
                                      "notification select must not replace or traverse the detail snapshot");
                                if(reselectShow) {
                                    if(selects>=baseSelects+1){instance.eventLoop().exit();return true;}
                                    check(now-settled<2000000,"live SHOW must re-select the same detail tab");
                                } else {
                                    check(selects==baseSelects && countAction(frames,"next")==0,
                                          "silent, internal, stale or hidden notifications must not switch tabs");
                                    if(now-settled>250000){instance.eventLoop().exit();return true;}
                                }
                            } else if(countAction(frames,"next")>0) {
                                if(shared) {
                                    auto explainFrames=frames;
                                    explainFrames.erase(std::remove_if(explainFrames.begin(),explainFrames.end(),[](const auto &frame) {
                                        return frame.find("\"scope\":\"explain\"")==std::string::npos;
                                    }),explainFrames.end());
                                    if(countAction(explainFrames,"select")==0) {
                                        check(now-settled<2000000,"explanation display must select its own tab");
                                        timer->setNextInterval(5000);timer->setOneShot();return true;
                                    }
                                }
                                check(countAction(frames,"next")==1,"one action sequence advances exactly once");
                                check(std::any_of(frames.begin(),frames.end(),[](const auto &frame) {
                                    return frame.find("\"action\":\"next\"")!=std::string::npos &&
                                        frame.find("\"dictionaryId\":\"electronic:1\"")!=std::string::npos;
                                }),"next must retain the selected display identity accepted by the shared viewer");
                                if(shared) for(const auto &frame:frames)
                                    check(frame.find("\"scope\":\"explain\"")==std::string::npos ||
                                          frame.find("\"action\":\"hide\"")==std::string::npos,
                                          "cycling must not remove the explanation scope from the unified tab list");
                                if(duplicate && stage==3){key(FcitxKey_End);stage=4;settled=now;}
                                if(now-settled>150000){instance.eventLoop().exit();return true;}
                            }
                        }
                        }
                    }
                }
                timer->setNextInterval(5000);timer->setOneShot();return true;
            });
        run(instance.eventLoop(),8000000);
    }
    unsetenv("ATOK_WINDOW_ACTION_CAPTURE");unsetenv("ATOK_FCITX_DETAIL_HELPER");unsetenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE");
    mock.wait();unlink(file);munmap(explainAfterHide,sizeof(unsigned));if(stale)for(int fd:{ready[0],ready[1],resume[0],resume[1]})close(fd);
    std::cout<<"PASS notification-driven window "<<mode<<'\n';
}
}
int main(int argc,char **argv) {
    if(std::getenv("ATOK_WINDOW_ACTION_CAPTURE"))return helper();
    char home[]="/tmp/opencode/atok-action-config-XXXXXX";
    if(!mkdtemp(home))return 1;
    setenv("FCITX_CONFIG_HOME",home,1);
    try {check(argc==2,"one window action scenario required");test(argv[1]);return 0;}
    catch(const std::exception &e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
}
