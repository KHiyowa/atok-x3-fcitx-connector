/* Extra lifetime regressions for the optional detail window.
 *
 * The parent --lifetime trial covers the basic kind0 retention/replacement
 * order.  These modes separately exercise candidate Lookup (which must not
 * hide), deactivate/reset close boundaries, and a stale reply that arrives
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
static Bytes selectedDetailState(bool shown)
{
    auto b = integers({1, shown ? 1u : 0u, shown ? 1u : 0u,
                       shown ? 1u : 0u, shown ? 1u : 0u,
                       shown ? 1u : 0u, 0, shown ? 1u : 0u});
    asciiText(b, shown ? "a" : "");
    if (shown) asciiText(b, "a");
    put(b, shown ? 1 : 0);
    if (shown) put(b, 0);
    if (shown) asciiText(b, "ordinary-short-comment");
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
    if (std::getenv("ATOK_TEST_DETAIL_CRASH")) return 0;
    int fd = open(std::getenv("ATOK_TEST_DETAIL_CAPTURE"), O_WRONLY|O_APPEND|O_CLOEXEC);
    if (fd < 0) return 2;
    char data[4096];
    for (;;) {
        auto n = read(STDIN_FILENO, data, sizeof(data));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        if (write(fd, data, n) != n) { close(fd); return 3; }
    }
    close(fd);
    return 0;
}
static std::string readCapture(const std::string &path)
{
    std::ifstream input(path,std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(input)),{});
}
int main(int argc, char **argv)
{
    if (std::getenv("ATOK_TEST_DETAIL_CAPTURE")) return helperCapture();
    const std::string mode = argc > 1 ? argv[1] : "";
    const bool lookupMode = mode == "--lookup";
    const bool closeMode = mode == "--close";
    const bool focusMode = mode == "--focus";
    const bool raceMode = mode == "--race";
    const bool emptyMode = mode == "--empty";
    check(lookupMode || closeMode || focusMode || raceMode || emptyMode, "unknown lifetime mode");
    try {
        Mock mock([lookupMode,closeMode,focusMode,raceMode,emptyMode](int fd) {
            bool shown = false;
            unsigned keyCount = 0, lookupCount = 0;
            for (;;) {
                unsigned char first[4];
                auto n = recv(fd, first, 4, MSG_PEEK);
                if (!n) break;
                if (n < 0 && errno == EINTR) continue;
                check(n > 0, "mock read");
                auto q = readFrame(fd);
                auto type = u32(q.data()+8);
                if (type == Key) {
                    ++keyCount;
                    auto code = u32(q.data()+20);
                    if (code == 10) {
                        Bytes commit; asciiText(commit, "a");
                        writeBytes(fd, response(q, Commit, commit)); shown = false;
                    } else shown = true;
                } else if (type == Lookup) {
                    ++lookupCount;
                } else if (type == State) {
                    // The reset barrier asks for an empty LE state.
                    if (focusMode) shown = false;
                }
                if (type == GetDetail) {
                    uint32_t kind = 1;
                    std::string body;
                    if (lookupMode) {
                        if (keyCount == 1 && lookupCount >= 1) kind = 0;
                        else body = keyCount == 1 ? "detail-old" : "detail-new";
                    } else if (closeMode || focusMode) {
                        if (keyCount == 1) body = "detail-old";
                        else if (keyCount == 2) { usleep(1000000); body = "detail-late"; }
                        else body = "detail-other";
                    } else if (raceMode) {
                        if (keyCount == 2) { usleep(500000); body = "detail-stale"; }
                        else if (keyCount == 3) body = "detail-current";
                        else body = "detail-old";
                    } else if (emptyMode) {
                        if (keyCount == 2) {
                            // Close the candidate UI inside the GetDetail
                            // transaction, then send a late valid reply.
                            writeBytes(fd, response(q, Snapshot, emptyVisibleState()));
                            body = "detail-late";
                        } else body = "detail-old";
                    }
                    auto b = integers({1, kind, kind});
                    asciiText(b, kind ? "a" : ""); asciiText(b, "");
                    asciiText(b, kind ? body : "");
                    writeBytes(fd, response(q, DetailReply, b), true);
                    writeBytes(fd, responseSession(q, Snapshot, 99, selectedDetailState(false)));
                }
                if (type != Destroy) writeBytes(fd, response(q, Snapshot, selectedDetailState(shown)));
                writeBytes(fd, response(q, Done, integers({0})));
            }
        });
        std::string capture = mock.directory + "/capture.bin";
        int file = open(capture.c_str(), O_CREAT|O_EXCL|O_WRONLY, 0600);
        check(file >= 0, "capture open"); close(file);
        char executable[4096];
        auto size = readlink("/proc/self/exe", executable, sizeof(executable)-1);
        check(size > 0, "resolve fixture executable"); executable[size] = 0;
        setenv("ATOK_FCITX_SOCKET", mock.path.c_str(), 1);
        setenv("ATOK_FCITX_ALLOW_ISOLATED", "1", 1);
        setenv("ATOK_FCITX_DETAIL_HELPER", executable, 1);
        std::string configHome=mock.directory+"/config";
        std::filesystem::create_directory(configHome);
        setenv("FCITX_CONFIG_HOME",configHome.c_str(),1);
        setenv("ATOK_TEST_DETAIL_CAPTURE", capture.c_str(), 1);
        {
            char arg0[]="atok-detail-lifetime", arg1[]="--disable=all";
            char *args[]={arg0,arg1}; optind=0;
            fcitx::Instance instance(2,args); instance.initialize();
            TestContext ic(instance.inputContextManager()); ic.focusIn();
            Engine engine(&instance);
            fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
            fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
            engine.activate(entry,activation);
            int stage=0; uint64_t ready=0;
            std::string displayedFrames, framesAfterHide;
            auto timer=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,
                fcitx::now(CLOCK_MONOTONIC)+10000,0,
                [&](fcitx::EventSourceTime *event,uint64_t now) {
                    const std::string bytes=readCapture(capture);
                    if (stage==2 && raceMode && now-ready >= 20000) {
                        // The old GetDetail reply is still delayed at the mock.
                        fcitx::KeyEvent next(&ic,fcitx::Key(FcitxKey_c));
                        engine.keyEvent(entry,next); check(next.accepted(),"race newer key");
                        stage=3; ready=now;
                    }
                    if (stage==2 && (closeMode || focusMode) && now-ready >= 30000) {
                        // Close while the mock still holds the GetDetail reply.
                        // Deactivate/reset must hide immediately and invalidate
                        // that request before it can be displayed.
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
                        } else if (stage==1 && bytes.find("detail-old")!=std::string::npos) {
                            displayedFrames=bytes;
                            if (lookupMode) {
                                auto list=ic.inputPanel().candidateList();
                                check(list && list->size()>0,"candidate list available for lookup");
                                fcitx::KeyEvent nav(&ic,fcitx::Key(FcitxKey_Up));
                                engine.keyEvent(entry,nav); check(nav.accepted(),"candidate lookup accepted");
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
                            if (lookupMode) {
                                check(bytes==displayedFrames,"lookup with empty detail must retain body and window");
                                fcitx::KeyEvent next(&ic,fcitx::Key(FcitxKey_b));
                                engine.keyEvent(entry,next); check(next.accepted(),"lookup replacement key");
                                stage=3; ready=now;
                            } else if (emptyMode) {
                                stage=3; ready=now;
                            }
                        } else if (stage==3) {
                            const uint64_t settle=(closeMode || focusMode) ? 1200000 :
                                (raceMode ? 800000 : 300000);
                            if (now-ready < settle) {
                                event->setTime(now+10000);event->setOneShot();return true;
                            }
                            if (lookupMode) {
                                check(bytes.find("detail-new")!=std::string::npos,"valid lookup update not displayed");
                                check(bytes.find("hide",displayedFrames.size())==std::string::npos,
                                    "lookup update must not hide retained window");
                                fcitx::KeyEvent enter(&ic,fcitx::Key(FcitxKey_Return));
                                engine.keyEvent(entry,enter); stage=4; ready=now;
                            } else if (raceMode) {
                                check(bytes.find("detail-stale")==std::string::npos,
                                    "stale reply overwrote the newer retained body");
                                check(bytes.find("detail-current")!=std::string::npos,
                                    "newest valid reply was not displayed");
                                check(bytes.find("hide",displayedFrames.size())==std::string::npos,
                                    "candidate race must not hide the window");
                                fcitx::KeyEvent enter(&ic,fcitx::Key(FcitxKey_Return));
                                engine.keyEvent(entry,enter); stage=4; ready=now;
                            } else {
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
                        } else if (stage==4 && ic.commits.size()==1) {
                            check(ic.commits[0]=="a","only genuine commit reaches application");
                            const auto hide=bytes.find("hide",displayedFrames.size());
                            check(hide!=std::string::npos,"commit must hide the detail window");
                            instance.eventLoop().exit(); return true;
                        }
                    }
                    event->setTime(now+10000); event->setOneShot(); return true;
                });
            run(instance.eventLoop(),5000000);
            check(stage==4 || closeMode || focusMode || emptyMode,"detail lifetime mode incomplete");
        }
        unsetenv("ATOK_TEST_DETAIL_CAPTURE"); unsetenv("ATOK_TEST_DETAIL_CRASH");
        unsetenv("ATOK_FCITX_DETAIL_HELPER"); unsetenv("ATOK_FCITX_SOCKET");
        unsetenv("ATOK_FCITX_ALLOW_ISOLATED"); unsetenv("FCITX_CONFIG_HOME");
        mock.wait(); unlink(capture.c_str());
        std::cout << "PASS detail lifetime " << mode << '\n';
        return 0;
    } catch(const std::exception &e) {
        std::cerr << e.what() << '\n'; return 1;
    }
}
