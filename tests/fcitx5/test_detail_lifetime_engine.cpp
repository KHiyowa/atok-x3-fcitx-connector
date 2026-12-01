/* Extra lifetime regressions for the optional detail window.
 *
 * The parent --lifetime trial covers the basic kind0 retention/replacement
 * order.  These modes separately exercise candidate navigation via KEY (which
 * must not hide), deactivate/reset close boundaries, and a stale reply that arrives
 * after a newer key was already sent.  Reuse the headless fixture rather than
 * any desktop session. */
#define main existing_client_test_main
#include "test_client.cpp"
#undef main

static void asciiText(Bytes &out, const std::string &s)
{
    put(out, s.size());
    for (unsigned char c : s) { out.push_back(0); out.push_back(c); }
}
static void utf16Text(Bytes &out,const std::u16string &s)
{
    put(out,s.size());
    for(auto c:s) { out.push_back(c>>8);out.push_back(c); }
}
static Bytes selectedDetailState(bool shown,uint32_t actionSequence=0,uint32_t actionKind=1,
                                 bool includeActionMetadata=false,const std::string &preeditOverride={})
{
    auto b = integers({1, shown ? 1u : 0u, shown ? 1u : 0u,
                       shown ? 1u : 0u, shown ? 1u : 0u,
                       shown ? 1u : 0u, 0, shown ? 1u : 0u});
    asciiText(b, preeditOverride.empty() ? (shown ? "a" : "") : preeditOverride);
    if (shown) asciiText(b, "a");
    put(b, shown ? 1 : 0);
    if (shown) put(b, 0);
    if (shown) asciiText(b, "ordinary-short-comment");
    if(actionSequence||includeActionMetadata) {
        put(b,3);put(b,1);put(b,1);put(b,actionSequence?1u:0u);
        if(actionSequence) {
            put(b,0);put(b,actionSequence);put(b,1);put(b,actionKind);put(b,1);asciiText(b,"");
        }
    }
    return b;
}
static Bytes emptyVisibleState()
{
    // Protocol-valid visible=1,total=0,count=0,ordinal=0: the candidate UI is
    // closed even though the visible bit is set.
    auto b = integers({1, 1, 0, 0, 0, 0, 0, 0});
    asciiText(b, "");
    put(b, 0);
    return b;
}
static int helperCapture()
{
    size_t helperInstance=0;
    if(const char *starts=getenv("ATOK_LIFETIME_RESTART_STARTS")) {
        int out=open(starts,O_WRONLY|O_APPEND|O_CREAT|O_CLOEXEC,0600);
        if(out<0)return 4;
        if(write(out,"S",1)!=1){close(out);return 5;}
        const auto count=lseek(out,0,SEEK_END);
        if(count<0){close(out);return 6;}
        helperInstance=static_cast<size_t>(count);
        close(out);
    }
    if (std::getenv("ATOK_TEST_DETAIL_CRASH")) return 0;
    int fd = open(std::getenv("ATOK_TEST_DETAIL_CAPTURE"), O_WRONLY|O_APPEND|O_CLOEXEC);
    if (fd < 0) return 2;
    int instanceFd=-1;
    if(const char *prefix=getenv("ATOK_LIFETIME_RESTART_INSTANCE_CAPTURE")) {
        const auto path=std::string(prefix)+"-"+std::to_string(helperInstance);
        instanceFd=open(path.c_str(),O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600);
        if(instanceFd<0){close(fd);return 7;}
    }
    char data[4096];
    std::string pending;
    bool sawDetail=false,sawExplain=false;
    for (;;) {
        auto n = read(STDIN_FILENO, data, sizeof(data));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        if (write(fd, data, n) != n ||
            (instanceFd>=0 && write(instanceFd,data,n)!=n)) {
            close(fd);if(instanceFd>=0)close(instanceFd);return 3;
        }
        if(getenv("ATOK_LIFETIME_RESTART_ONCE") ||
           getenv("ATOK_LIFETIME_RESTART_CRASH_TWICE")) {
            pending.append(data,static_cast<size_t>(n));
            while(pending.size()>=4) {
                const auto length=u32(reinterpret_cast<const uint8_t *>(pending.data()));
                if(pending.size()<length+4u)break;
                const auto json=pending.substr(4,length);
                pending.erase(0,length+4u);
                if(json.find("\"action\":\"display\"")!=std::string::npos) {
                    sawDetail|=json.find("\"scope\":\"detail\"")!=std::string::npos;
                    sawExplain|=json.find("\"scope\":\"explain\"")!=std::string::npos;
                    const bool requireExplain=getenv("ATOK_LIFETIME_RESTART_REQUIRE_EXPLAIN")!=nullptr;
                    if(const char *twice=getenv("ATOK_LIFETIME_RESTART_CRASH_TWICE")) {
                        if(helperInstance<=2 && helperInstance &&
                           (!requireExplain || (sawDetail&&sawExplain))) {
                            const auto mark=std::string(twice)+"-"+std::to_string(helperInstance);
                            int marker=open(mark.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
                            if(marker>=0){close(marker);close(fd);if(instanceFd>=0)close(instanceFd);return 0;}
                        }
                    }
                    if(!requireExplain || (sawDetail&&sawExplain)) {
                        if(const char *once=getenv("ATOK_LIFETIME_RESTART_ONCE")) {
                            int marker=open(once,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
                            if(marker>=0){close(marker);close(fd);if(instanceFd>=0)close(instanceFd);return 0;}
                        }
                    }
                }
            }
        }
    }
    close(fd);if(instanceFd>=0)close(instanceFd);
    return 0;
}
static std::string readCapture(const std::string &path)
{
    std::ifstream input(path,std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(input)),{});
}
static size_t countDisplayFrames(const std::string &framed,const std::string &scope)
{
    size_t count=0,offset=0;
    while(framed.size()-offset>=4) {
        const auto length=u32(reinterpret_cast<const uint8_t *>(framed.data()+offset));
        if(!length || length>262144 || framed.size()-offset<size_t(length)+4) break;
        const auto json=framed.substr(offset+4,length);
        offset+=size_t(length)+4;
        if(json.find("\"action\":\"display\"")==std::string::npos ||
           json.find("\"scope\":\""+scope+"\"")==std::string::npos) continue;
        if(scope=="explain") {
            if(json.find("\"format\":\"explain\"")==std::string::npos) continue;
            const auto body=json.find(",\"body\":\"");
            if(body==std::string::npos || body+9>=json.size() || json[body+9]=='"') continue;
        }
        ++count;
    }
    return count;
}
// The native 1.5-second quiet reservation means wall-clock heuristics can no longer
// prove an in-flight GetDetail.  The mock process therefore marks each
// fixture-relevant receipt/reply in its own directory and the harness only
// advances on these observable facts.  A missing marker means the request was
// never routed, never sent, or never received: exactly what these regressions
// must distinguish.
static void writeMockMark(const char *tag)
{
    const char *base=std::getenv("ATOK_LIFETIME_MOCK_MARKS");
    check(base && *base,"lifetime mock marker directory available");
    int fd=open((std::string(base)+"/"+tag).c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
    check(fd>=0,"lifetime mock marker write");
    if (fd>=0) close(fd);
}
static bool mockMarkSeen(const char *tag)
{
    const char *base=std::getenv("ATOK_LIFETIME_MOCK_MARKS");
    check(base && *base,"lifetime mock marker directory available");
    struct stat st{};
    return stat((std::string(base)+"/"+tag).c_str(),&st)==0;
}
int main(int argc, char **argv)
{
    if (std::getenv("ATOK_TEST_DETAIL_CAPTURE")) return helperCapture();
    const std::string mode = argc > 1 ? argv[1] : "";
    const bool navigationMode = mode == "--key-navigation";
    const bool closeMode = mode == "--close";
    const bool focusMode = mode == "--focus";
    const bool raceMode = mode == "--race";
    const bool emptyMode = mode == "--empty";
    const bool closePendingMode = mode == "--close-pending";
    const bool heartbeatMode = mode == "--auto-heartbeat";
    const bool autoMode = mode == "--auto-delay" || heartbeatMode;
    const bool restartMode=mode=="--viewer-restart";
    const bool restartPageMode=mode=="--viewer-restart-page";
    const bool restartCooldownMode=mode=="--viewer-restart-cooldown";
    const bool restartExplainMode=mode=="--viewer-restart-explain";
    const bool restartTest=restartMode||restartPageMode||restartCooldownMode||restartExplainMode;
    check(navigationMode || closeMode || focusMode || raceMode || emptyMode || closePendingMode || autoMode || restartTest,
        "unknown lifetime mode");
    try {
        // The marker directory must exist before the mock process is forked
        // so the child inherits its path through the environment.
        char marksTemplate[]="/tmp/opencode/atok-detail-life-mock-XXXXXX";
        auto *marks=mkdtemp(marksTemplate);
        check(marks,"lifetime mock marker directory");
        const std::string marksPath=marks;
        check(setenv("ATOK_LIFETIME_MOCK_MARKS",marksPath.c_str(),1)==0,"marker env");
        Mock mock([navigationMode,closeMode,focusMode,raceMode,emptyMode,closePendingMode,autoMode,
                   restartMode,restartPageMode,restartCooldownMode,restartExplainMode,restartTest](int fd) {
            bool shown = false;
            unsigned keyCount = 0;
            bool navigationKeySeen = false;
            uint32_t prevType = 0;
            uint32_t actionSequence=0;
            unsigned restartExplainQueryCount=0;
            for (;;) {
                unsigned char first[4];
                auto n = recv(fd, first, 4, MSG_PEEK);
                if (!n) break;
                if (n < 0 && errno == EINTR) continue;
                check(n > 0, "mock read");
                auto q = readFrame(fd);
                auto type = u32(q.data()+8);
                if(type==AuxGet) {
                    check(u32(q.data()+40)==0x04200003&&u32(q.data()+24)==5&&u32(q.data()+28)==3&&
                          u32(q.data()+48)==2,"detail setting getter shape");
                    const auto token=u32(q.data()+44);
                    auto aux=integers({4,7,5,7,5,0x04300003,token,1,0,2});
                    utf16Text(aux,u"入力・変換");
                    utf16Text(aux,u"同音語用例の表示");utf16Text(aux,u"する");
                    utf16Text(aux,u"同音語用例の遅延表示");utf16Text(aux,u"する");
                    writeBytes(fd,response(q,AuxReply,aux));
                    writeBytes(fd,response(q,Snapshot,selectedDetailState(false)));
                    writeBytes(fd,response(q,Done,integers({0})));
                    prevType=type;continue;
                }
                if (type == Key) {
                    ++keyCount;
                    auto code = u32(q.data()+20);
                    if (navigationMode && code==0x26) {
                        check(u32(q.data()+24)==0xff52 && u32(q.data()+28)==0,
                              "candidate Up must be delivered as an unmodified ATOK KEY");
                        navigationKeySeen=true;
                    }
                    if (code == 10) {
                        Bytes commit; asciiText(commit, "a");
                        writeBytes(fd, response(q, Commit, commit)); shown = false;
                    } else shown = true;
                } else if (type == Lookup) {
                    check(!navigationMode,"candidate Up must not be converted to LOOKUP");
                } else if (type == State) {
                    // The reset barrier is always a back-to-back
                    // FOCUS -> STATE pair.  The periodic heartbeat STATE is a
                    // lone frame, so it must not clear the LE candidate UI in
                    // focus mode: the focus boundary only resets on real
                    // resets, and an unrelated heartbeat must never hide the
                    // window later in the flow.
                    if (focusMode && prevType == Focus) shown = false;
                }
                if(type==QueryExplain && restartExplainMode) {
                    ++restartExplainQueryCount;
                    if(!mockMarkSeen("restart-explain-query")) writeMockMark("restart-explain-query");
                    auto explanation=integers({1,0,7,1,2});
                    asciiText(explanation,"a");
                    put(explanation,2);utf16Text(explanation,u"校正題");asciiText(explanation,"000");
                    put(explanation,0);utf16Text(explanation,u"拝読");asciiText(explanation,"01");
                    writeBytes(fd,response(q,ExplainReply,explanation));
                }
                if (type == GetDetail) {
                    if(closePendingMode) writeMockMark("close-pending-first-getdetail");
                    uint32_t kind = 1;
                    std::string body;
                    if(restartMode||restartPageMode||restartCooldownMode||restartExplainMode)
                        body=keyCount<=1?"detail-old":"detail-new";
                    else if (navigationMode) {
                        if (keyCount == 2 && navigationKeySeen) kind = 0;
                        else body = keyCount == 1 ? "detail-old" : "detail-new";
                    } else if (closeMode || focusMode || closePendingMode) {
                        if (keyCount == 1) body = "detail-old";
                        else if (keyCount == 2) {
                            // Answer only after a full held-reply window so
                            // close/focus can be timed against an observable
                            // in-flight request instead of wall-clock hopes.
                            writeMockMark("close-getdetail-2");
                            usleep(800000); body = "detail-late";
                        }
                        else body = "detail-other";
                    } else if (raceMode) {
                        if (keyCount == 2) { writeMockMark("race-getdetail-2"); usleep(300000); body = "detail-stale"; }
                        else if (keyCount == 3) body = "detail-current";
                        else body = "detail-old";
                    } else if (autoMode) {
                        body=keyCount<=2 ? "detail-old" : "detail-new";
                    } else if (emptyMode) {
                        if (keyCount == 2) {
                            // Close the candidate UI inside the GetDetail
                            // transaction, then send a late valid reply.
                            writeBytes(fd, response(q, Snapshot, emptyVisibleState()));
                            // Mark only the actually transmitted close snapshot.
                            writeMockMark("empty-hide-snapshot");
                            body = "detail-late";
                        } else body = "detail-old";
                    }
                    auto b = integers({1, kind, kind});
                    asciiText(b, kind ? "a" : ""); asciiText(b, "");
                    asciiText(b, kind ? body : "");
                    writeBytes(fd, response(q, DetailReply, b), true);
                    writeBytes(fd, responseSession(q, Snapshot, 99, selectedDetailState(false)));
                }
                if (type != Destroy) writeBytes(fd, response(q, Snapshot, selectedDetailState(shown,
                    restartTest && type==Key && shown ? ++actionSequence:0,
                    restartPageMode && keyCount==2 ? 2u : 1u,
                    restartExplainMode && type==QueryExplain,
                    restartExplainMode && type==QueryExplain && restartExplainQueryCount==2 ? "b" : "")));
                writeBytes(fd, response(q, Done, integers({0})));
                if (type == GetDetail && navigationMode && keyCount == 2 && navigationKeySeen)
                    // Mark the full kind=0 navigation transaction (detail reply,
                    // snapshots and DONE) as complete, so the harness can
                    // assert retention after the engine observed the DONE.
                    writeMockMark("key-navigation-kind0-done");
                prevType = type;
            }
        // Initial-display modes span the native 1.5 s reservation (race and
        // close add a held reply), so the shared hang-guard
        // alarm cannot stay at the 5 s default.
        }, 20u);
        std::string capture = mock.directory + "/capture.bin";
        int file = open(capture.c_str(), O_CREAT|O_EXCL|O_WRONLY, 0600);
        check(file >= 0, "capture open"); close(file);
        const std::string executable = privateTestHelper();
        check(!executable.empty(), "create private fixture helper");
        setenv("ATOK_FCITX_SOCKET", mock.path.c_str(), 1);
        setenv("ATOK_FCITX_ALLOW_ISOLATED", "1", 1);
        setenv("ATOK_FCITX_DETAIL_HELPER", executable.c_str(), 1);
        std::string configHome=mock.directory+"/config";
        std::filesystem::create_directory(configHome);
        setenv("FCITX_CONFIG_HOME",configHome.c_str(),1);
        setenv("ATOK_TEST_DETAIL_CAPTURE", capture.c_str(), 1);
        const auto starts=marksPath+"/starts",exited=marksPath+"/exited";
        const auto instanceCaptures=marksPath+"/helper";
        if(restartTest) {
            setenv("ATOK_LIFETIME_RESTART_STARTS",starts.c_str(),1);
            setenv("ATOK_LIFETIME_RESTART_INSTANCE_CAPTURE",instanceCaptures.c_str(),1);
            if(restartCooldownMode) setenv("ATOK_LIFETIME_RESTART_CRASH_TWICE",exited.c_str(),1);
            else setenv("ATOK_LIFETIME_RESTART_ONCE",exited.c_str(),1);
            if(restartExplainMode) setenv("ATOK_LIFETIME_RESTART_REQUIRE_EXPLAIN","1",1);
        }
        {
            char arg0[]="atok-detail-lifetime", arg1[]="--disable=all";
            char *args[]={arg0,arg1}; optind=0;
            fcitx::Instance instance(2,args); instance.initialize();
            TestContext ic(instance.inputContextManager()); ic.focusIn();
            Engine engine(&instance);
            fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
            fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
            engine.activate(entry,activation);
            int stage=0; uint64_t ready=0,restartDeadline=0;
            bool repeatedDuringAutoWait=false;
            std::string newCompositionBaseline;
            std::string displayedFrames, framesAfterHide;
            auto timer=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,
                    fcitx::now(CLOCK_MONOTONIC)+10000,restartTest?1000:0,
                [&](fcitx::EventSourceTime *event,uint64_t now) {
                    const std::string bytes=readCapture(capture);
                    if(restartTest) {
                        if(restartDeadline) check(now<restartDeadline,"viewer restart test exceeded global deadline");
                        if(stage==0 && !engine.busy()) {
                            fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_a));
                            engine.keyEvent(entry,key);check(key.accepted(),"initial restart key");
                            stage=1;ready=now;restartDeadline=now+10000000u;
                        } else if(stage==1) {
                            struct stat st{};
                            const auto firstExit=restartCooldownMode?exited+"-1":exited;
                            if(bytes.find("detail-old")!=std::string::npos && stat(firstExit.c_str(),&st)==0) {
                                check(readCapture(starts)=="S","only initial helper has started");
                                if(restartExplainMode) {
                                    const auto firstHelper=readCapture(instanceCaptures+"-1");
                                    check(countDisplayFrames(firstHelper,"detail")==1 &&
                                          countDisplayFrames(firstHelper,"explain")==1,
                                          "initial shared helper must display detail and explanation");
                                }
                                stage=2;ready=now;
                            } else if(now-ready>=3500000u && restartExplainMode) {
                                check(mockMarkSeen("restart-explain-query"),"same-input explanation query must reach the mock");
                                check(false,"initial shared helper must display both scopes before crashing");
                            } else check(now-ready<3500000u,"initial helper must display before exiting");
                        } else if(stage==2 && now-ready>200000u && !engine.busy()) {
                            fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_b));
                            engine.keyEvent(entry,key);check(key.accepted(),restartPageMode?"PAGE after helper exit":"new SHOW after helper exit");
                            stage=3;ready=now;
                        } else if(stage==3 && restartCooldownMode) {
                            struct stat st{};
                            if(stat((exited+"-2").c_str(),&st)==0) {
                                fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_c));
                                engine.keyEvent(entry,key);check(key.accepted(),"SHOW inside helper restart cooldown");
                                stage=4;ready=now;
                            } else check(now-ready<3500000u,"second crashed helper must exit");
                        } else if(stage==4 && restartCooldownMode) {
                            if(now-ready>200000u) {
                                check(readCapture(starts)=="SS","SHOW within one second must not restart helper");
                                stage=5;ready=now;
                            }
                        } else if(stage==5 && restartCooldownMode) {
                            if(now-ready>1050000u) {
                                fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_d));
                                engine.keyEvent(entry,key);check(key.accepted(),"SHOW after helper restart cooldown");
                                stage=6;ready=now;
                            }
                        } else if(stage==6 && restartCooldownMode) {
                            const auto thirdHelper=readCapture(instanceCaptures+"-3");
                            if(readCapture(starts)=="SSS" && countDisplayFrames(thirdHelper,"detail")==1) {
                                fcitx::KeyEvent enter(&ic,fcitx::Key(FcitxKey_Return));
                                engine.keyEvent(entry,enter);check(enter.accepted(),"commit after cooldown recovery");
                                stage=7;ready=now;
                            } else check(now-ready<3500000u,"SHOW after cooldown must recover crashed helper");
                        } else if(stage==3 && restartExplainMode) {
                            const auto secondHelper=readCapture(instanceCaptures+"-2");
                            if(readCapture(starts)=="SS" && countDisplayFrames(secondHelper,"detail")>=1) {
                                check(countDisplayFrames(secondHelper,"explain")==0,"explanation must await the next input");
                                fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_c));
                                engine.keyEvent(entry,key);check(key.accepted(),"next input re-queries same explanation revision");
                                stage=5;ready=now;
                            } else check(now-ready<3500000u,"new SHOW must recover detail without stale explanation");
                        } else if(stage==5 && restartExplainMode) {
                            const auto secondHelper=readCapture(instanceCaptures+"-2");
                            if(countDisplayFrames(secondHelper,"detail")>=1 &&
                               countDisplayFrames(secondHelper,"explain")==1) {
                                fcitx::KeyEvent enter(&ic,fcitx::Key(FcitxKey_Return));
                                engine.keyEvent(entry,enter);check(enter.accepted(),"commit after explanation re-display");
                                stage=4;ready=now;
                            } else check(now-ready<3500000u,"same explanation revision must re-display in new helper");
                        } else if(stage==3 && restartPageMode) {
                            if(now-ready>250000u) {
                                check(readCapture(starts)=="S","PAGE alone must not restart helper");
                                check(bytes.find("detail-new")==std::string::npos,"PAGE must not display new detail");
                                fcitx::KeyEvent show(&ic,fcitx::Key(FcitxKey_c));
                                engine.keyEvent(entry,show);check(show.accepted(),"SHOW after PAGE-only recovery gate");
                                stage=5;ready=now;
                            } else {
                                check(readCapture(starts)=="S","PAGE must not fork a replacement helper");
                                check(bytes.find("detail-new")==std::string::npos,"PAGE must not display new detail");
                            }
                        } else if(stage==3) {
                            if(countDisplayFrames(readCapture(instanceCaptures+"-2"),"detail")>0) {
                                check(readCapture(starts)=="SS","new SHOW restarts helper exactly once");
                                fcitx::KeyEvent enter(&ic,fcitx::Key(FcitxKey_Return));
                                engine.keyEvent(entry,enter);check(enter.accepted(),"commit after helper recovery");
                                stage=4;ready=now;
                            } else check(now-ready<3500000u,"new SHOW must recover a crashed helper");
                        } else if(stage==5) {
                            if(countDisplayFrames(readCapture(instanceCaptures+"-2"),"detail")>0) {
                                check(readCapture(starts)=="SS","SHOW after PAGE-only failure restarts once");
                                fcitx::KeyEvent enter(&ic,fcitx::Key(FcitxKey_Return));
                                engine.keyEvent(entry,enter);check(enter.accepted(),"commit after PAGE-only recovery");
                                stage=4;ready=now;
                            } else check(now-ready<3500000u,"SHOW after PAGE must recover crashed helper");
                        } else if((stage==4 || stage==7) && !engine.busy() && ic.commits==std::vector<std::string>{"a"}) {
                            check(readCapture(starts)==(restartCooldownMode?"SSS":"SS"),
                                  "ordinary completion must not restart helper");
                            instance.eventLoop().exit();return true;
                        }
                        event->setTime(now+10000);event->setOneShot();return true;
                    }
                    if(autoMode && stage==1 && !repeatedDuringAutoWait && now-ready>=600000) {
                        // Even an accepted operation that leaves the same
                        // candidate selected must restart the quiet interval.
                        fcitx::KeyEvent again(&ic,fcitx::Key(FcitxKey_b));
                        engine.keyEvent(entry,again); check(again.accepted(),"automatic quiet interval restart key");
                        repeatedDuringAutoWait=true; ready=now;
                    }
                    if(autoMode && stage==1 && now-ready<1400000) {
                        check(bytes.find(stage==1 ? "detail-old" : "detail-new")==std::string::npos,
                              "automatic detail displayed before native selection delay");
                    }
                    if (stage==2 && raceMode && mockMarkSeen("race-getdetail-2")) {
                        // Send the superseding input only once the mock has
                        // actually received the resident query and still holds
                        // its reply (300 ms window), so the stale check keeps
                        // covering a real in-flight routed request rather than
                        // a cancelled or not-yet-issued timer.
                        fcitx::KeyEvent next(&ic,fcitx::Key(FcitxKey_c));
                        engine.keyEvent(entry,next); check(next.accepted(),"race newer key");
                        stage=3; ready=now;
                    }
                    if (stage==2 && closePendingMode && now-ready>=30000) {
                        // The quiet reservation is still pending here: no
                        // GetDetail may have been routed yet.  Close must
                        // cancel it cleanly; a leaked issuance would surface
                        // as the mock's held 800 ms late reply.
                        check(!mockMarkSeen("close-getdetail-2"),
                            "timer-pending close observed an already issued GetDetail");
                        fcitx::InputContextEvent out(&ic,fcitx::EventType::InputContextFocusOut);
                        engine.deactivate(entry,out);
                        stage=3; ready=now;
                    }
                    if (stage==2 && (closeMode || focusMode) && mockMarkSeen("close-getdetail-2")) {
                        // Close while the mock still holds the GetDetail reply
                        // for a full 800 ms window.  Deactivate/reset must hide
                        // immediately and invalidate that in-flight request
                        // before its late reply can be displayed.
                        fcitx::InputContextEvent out(&ic,fcitx::EventType::InputContextFocusOut);
                        if (closeMode) engine.deactivate(entry,out);
                        else engine.reset(entry,out);
                        stage=3; ready=now;
                    }
                    if (!engine.busy()) {
                        if (stage==0) {
                            fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_a));
                            engine.keyEvent(entry,key); check(key.accepted(),"initial key");
                            stage=1; ready=now;
                        } else if(stage==1 && closePendingMode) {
                            // Cancel the original first-display reservation,
                            // before any body has been shown.
                            if(now-ready<30000) {
                                event->setTime(now+10000);event->setOneShot();return true;
                            }
                            fcitx::InputContextEvent out(&ic,fcitx::EventType::InputContextFocusOut);
                            engine.deactivate(entry,out); stage=3; ready=now;
                        } else if (stage==1 && bytes.find("detail-old")!=std::string::npos) {
                            displayedFrames=bytes;
                            if (navigationMode) {
                                auto list=ic.inputPanel().candidateList();
                                check(list && list->size()>0,"candidate list available for lookup");
                                fcitx::KeyEvent nav(&ic,fcitx::Key(FcitxKey_Up));
                                engine.keyEvent(entry,nav); check(nav.accepted(),"candidate lookup accepted");
                                stage=2; ready=now;
                            } else if (heartbeatMode) {
                                check(now-ready>=1500000,"heartbeat initial display did not wait native selection delay");
                                stage=6; ready=now;
                            } else if (autoMode) {
                                check(now-ready>=1500000,"initial automatic detail did not wait native selection delay");
                                fcitx::KeyEvent next(&ic,fcitx::Key(FcitxKey_b));
                                engine.keyEvent(entry,next); check(next.accepted(),"automatic replacement key");
                                stage=2; ready=now;
                            } else if (raceMode) {
                                fcitx::KeyEvent next(&ic,fcitx::Key(FcitxKey_b));
                                engine.keyEvent(entry,next); check(next.accepted(),"race first key");
                                stage=2; ready=now;
                            } else {
                                fcitx::KeyEvent next(&ic,fcitx::Key(FcitxKey_b));
                                engine.keyEvent(entry,next); check(next.accepted(),"close boundary key");
                                stage=2; ready=now;
                            }
                        } else if (stage==2) {
                            if (autoMode) {
                                check(bytes.find("hide",displayedFrames.size())==std::string::npos,
                                      "automatic replacement must retain the old window");
                                if(bytes.find("detail-new")!=std::string::npos) {
                                    check(now-ready<500000,"visible detail replacement must not wait for the initial selection delay");
                                    fcitx::KeyEvent enter(&ic,fcitx::Key(FcitxKey_Return));
                                    engine.keyEvent(entry,enter); stage=4; ready=now;
                                } else if(now-ready>=500000) {
                                    check(false,"visible detail replacement was not immediate");
                                }
                            } else if (navigationMode) {
                                if (!mockMarkSeen("key-navigation-kind0-done")) {
                                    // The kind=0 response only means something
                                    // once its whole transaction (reply plus
                                    // DONE) reached the engine.
                                    if (now-ready>2500000) check(false,"KEY navigation kind0 GetDetail never completed its transaction");
                                    check(bytes.find("hide",displayedFrames.size())==std::string::npos,
                                        "KEY navigation must not hide while its closed detail is pending");
                                } else {
                                    check(bytes==displayedFrames,"KEY navigation with empty detail must retain body and window");
                                    fcitx::KeyEvent next(&ic,fcitx::Key(FcitxKey_b));
                                    engine.keyEvent(entry,next); check(next.accepted(),"navigation replacement key");
                                    stage=3; ready=now;
                                }
                            } else if (emptyMode) {
                                // The in-transaction close snapshot is the
                                // boundary every hide assertion depends on:
                                // require the mock to have really sent it while
                                // the GetDetail transaction was open, and the
                                // engine to have really received it (hide)
                                // before later checks run.
                                if (!mockMarkSeen("empty-hide-snapshot") ||
                                    bytes.find("hide",displayedFrames.size())==std::string::npos) {
                                    if (now-ready>2500000) {
                                        check(mockMarkSeen("empty-hide-snapshot"),
                                            "empty close snapshot was never sent inside the GetDetail transaction");
                                        check(bytes.find("hide",displayedFrames.size())!=std::string::npos,
                                            "empty close snapshot never reached the engine");
                                    }
                                } else {
                                    stage=3; ready=now;
                                }
                            }
                        } else if (stage==3) {
                            // Close/focus keep a held 800 ms reply; already
                            // visible replacements and race recovery are prompt.
                            const uint64_t settle=(closeMode || focusMode || closePendingMode ||
                                navigationMode || emptyMode) ? 1800000 : (raceMode ? 2500000 : 300000);
                            if (now-ready < settle) {
                                event->setTime(now+10000);event->setOneShot();return true;
                            }
                            if (navigationMode) {
                                check(mockMarkSeen("key-navigation-kind0-done"),"KEY navigation kind0 GetDetail never confirmed received");
                                check(bytes.find("detail-new")!=std::string::npos,"valid lookup update not displayed");
                                check(bytes.find("hide",displayedFrames.size())==std::string::npos,
                                    "KEY navigation update must not hide retained window");
                                fcitx::KeyEvent enter(&ic,fcitx::Key(FcitxKey_Return));
                                engine.keyEvent(entry,enter); stage=4; ready=now;
                            } else if (raceMode) {
                                check(mockMarkSeen("race-getdetail-2"),"superseded GetDetail never confirmed in flight");
                                check(bytes.find("detail-stale")==std::string::npos,
                                    "stale reply overwrote the newer retained body");
                                check(bytes.find("detail-current")!=std::string::npos,
                                    "newest valid reply was not displayed");
                                check(bytes.find("hide",displayedFrames.size())==std::string::npos,
                                    "candidate race must not hide the window");
                                fcitx::KeyEvent enter(&ic,fcitx::Key(FcitxKey_Return));
                                engine.keyEvent(entry,enter); stage=4; ready=now;
                            } else {
                                if (closeMode || focusMode)
                                    check(mockMarkSeen("close-getdetail-2"),
                                        "close boundary never observed its in-flight GetDetail");
                                if (closePendingMode)
                                    check(!mockMarkSeen("close-pending-first-getdetail") &&
                                          !mockMarkSeen("close-getdetail-2"),
                                        "cancelled pending reservation must not issue any GetDetail");
                                if(closePendingMode) {
                                    check(bytes.find("detail-old")==std::string::npos,
                                        "cancelled first-display reservation displayed late detail");
                                    instance.eventLoop().exit(); return true;
                                }
                                const auto hide=bytes.find("hide",displayedFrames.size());
                                check(hide!=std::string::npos,
                                    emptyMode ? "visible snapshot with empty candidates must hide displayed body" :
                                                "close boundary must hide displayed body");
                                framesAfterHide=bytes.substr(hide);
                                check(bytes.find("detail-late")==std::string::npos,
                                    "late detail reply must not display after close");
                                check(framesAfterHide.find("\"action\":\"display\"")==std::string::npos,
                                    "late detail reply resurrected the closed window");
                                instance.eventLoop().exit(); return true;
                            }
                        } else if (stage==5) {
                            const std::string displayMarker="\"action\":\"display\"";
                            const auto previous=std::count(newCompositionBaseline.begin(),newCompositionBaseline.end(),'{');
                            const auto current=std::count(bytes.begin(),bytes.end(),'{');
                            if(now-ready<1400000) {
                                check(current==previous,"new composition displayed before first-display delay");
                            } else if(now-ready>=1500000 &&
                                      bytes.find(displayMarker,newCompositionBaseline.size())!=std::string::npos) {
                                fcitx::KeyEvent enter(&ic,fcitx::Key(FcitxKey_Return));
                                engine.keyEvent(entry,enter); stage=7; ready=now;
                            } else if(now-ready>=2000000) {
                                check(false,"new composition did not issue a fresh display");
                            }
                        } else if (stage==6 && now-ready>=2200000) {
                            check(bytes==displayedFrames,"unchanged heartbeat must not redisplay the example");
                            fcitx::KeyEvent enter(&ic,fcitx::Key(FcitxKey_Return));
                            engine.keyEvent(entry,enter); stage=4; ready=now;
                        } else if (stage==4 && ic.commits.size()==1) {
                            check(ic.commits[0]=="a","only genuine commit reaches application");
                            const auto hide=bytes.find("hide",displayedFrames.size());
                            // The helper records its pipe asynchronously. The
                            // application's commit callback may arrive first.
                            if(hide==std::string::npos && now-ready<500000) {
                                event->setTime(now+10000); event->setOneShot(); return true;
                            }
                            check(hide!=std::string::npos,"commit must hide the detail window");
                            if(autoMode) {
                                newCompositionBaseline=bytes;
                                fcitx::KeyEvent next(&ic,fcitx::Key(FcitxKey_a));
                                engine.keyEvent(entry,next); check(next.accepted(),"new composition first key");
                                stage=5; ready=now;
                            } else {
                                instance.eventLoop().exit(); return true;
                            }
                        } else if(stage==7 && ic.commits.size()==2) {
                            const auto hide=bytes.find("hide",newCompositionBaseline.size());
                            if(hide==std::string::npos && now-ready<500000) {
                                event->setTime(now+10000); event->setOneShot(); return true;
                            }
                            check(hide!=std::string::npos,"new composition commit must hide detail");
                            instance.eventLoop().exit(); return true;
                        }
                    }
                    event->setTime(now+10000); event->setOneShot(); return true;
                });
            run(instance.eventLoop(),12000000);
            check(stage==4 || stage==6 || stage==7 || closeMode || focusMode || emptyMode || closePendingMode,"detail lifetime mode incomplete");
        }
        unsetenv("ATOK_TEST_DETAIL_CAPTURE"); unsetenv("ATOK_TEST_DETAIL_CRASH");
        unsetenv("ATOK_FCITX_DETAIL_HELPER"); unsetenv("ATOK_FCITX_SOCKET");
        unsetenv("ATOK_FCITX_ALLOW_ISOLATED"); unsetenv("FCITX_CONFIG_HOME");
        unsetenv("ATOK_LIFETIME_RESTART_STARTS");unsetenv("ATOK_LIFETIME_RESTART_ONCE");
        unsetenv("ATOK_LIFETIME_RESTART_CRASH_TWICE");unsetenv("ATOK_LIFETIME_RESTART_REQUIRE_EXPLAIN");
        unsetenv("ATOK_LIFETIME_RESTART_INSTANCE_CAPTURE");
        unsetenv("ATOK_LIFETIME_MOCK_MARKS"); std::filesystem::remove_all(marksPath);
        mock.wait(); unlink(capture.c_str());
        std::cout << "PASS detail lifetime " << mode << '\n';
        return 0;
    } catch(const std::exception &e) {
        std::cerr << e.what() << '\n'; return 1;
    }
}
