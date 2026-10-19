/* Reuse the existing headless context and socket fixture, not a desktop session. */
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
int main(int argc, char **argv)
{
    if (std::getenv("ATOK_TEST_DETAIL_CAPTURE")) return helperCapture();
    const bool unsupported = argc > 1 && std::string(argv[1]) == "--unsupported";
    const bool crash = argc > 1 && std::string(argv[1]) == "--crash";
    const bool stale = argc > 1 && std::string(argv[1]) == "--stale";
    try {
        Mock mock([unsupported,stale](int fd) {
            bool shown = false;
            unsigned inputCount=0;
            for (;;) {
                unsigned char first[4];
                auto n = recv(fd, first, 4, MSG_PEEK);
                if (!n) break;
                if (n < 0 && errno == EINTR) continue;
                check(n > 0, "mock read");
                auto q = readFrame(fd);
                auto type = u32(q.data()+8);
                if (type == Key) {
                    ++inputCount;
                    auto code = u32(q.data()+20);
                    if (code == 10) {
                        Bytes commit; asciiText(commit, "a");
                        writeBytes(fd, response(q, Commit, commit)); shown = false;
                    } else shown = true;
                }
                if (type == GetDetail) {
                    if (stale && inputCount==1) usleep(150000);
                    if (unsupported) {
                        writeBytes(fd, response(q, Error, integers({1})));
                        writeBytes(fd, response(q, Done, integers({1})));
                        continue;
                    }
                    auto b = integers({1, shown ? 1u : 0u, shown ? 1u : 0u});
                    asciiText(b, shown ? "a" : ""); asciiText(b, "");
                    asciiText(b, shown ? (stale ? (inputCount==1 ? "detail-only-old" : "detail-only-new") : "detail-only <not-html>") : "");
                    writeBytes(fd, response(q, DetailReply, b), true);
                    // Successful worker transactions include snapshots for every
                    // live session, not only the requesting ordinary context.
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
        const char *externalHelper=std::getenv("ATOK_TEST_REAL_DETAIL_HELPER");
        setenv("ATOK_FCITX_DETAIL_HELPER", externalHelper ? externalHelper : executable, 1);
        setenv("ATOK_TEST_DETAIL_CAPTURE", capture.c_str(), 1);
        if (crash) setenv("ATOK_TEST_DETAIL_CRASH", "1", 1);
        {
            char arg0[]="atok-detail-test", arg1[]="--disable=all";
            char *args[]={arg0,arg1}; optind=0;
            fcitx::Instance instance(2,args); instance.initialize();
            TestContext ic(instance.inputContextManager()); ic.focusIn();
            Engine engine(&instance);
            fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
            fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
            engine.activate(entry,activation);
            int stage=0; uint64_t ready=0; bool injected=false;
            auto timer=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,
                fcitx::now(CLOCK_MONOTONIC)+10000,0,
                [&](fcitx::EventSourceTime *event,uint64_t now) {
                    if(stale && stage==1 && !injected && now-ready>50000) {
                        fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_b));
                        engine.keyEvent(entry,key);check(key.accepted(),"input while detail pending");
                        injected=true;
                    }
                    if (!engine.busy()) {
                        if (!stage) {
                            fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_a));
                            engine.keyEvent(entry,key); check(key.accepted(),"initial key");
                            stage=1; ready=now;
                        } else if (stage==1) {
                            std::ifstream input(capture,std::ios::binary);
                            std::string bytes((std::istreambuf_iterator<char>(input)),{});
                            if(stale) check(bytes.find("detail-only-old")==std::string::npos,"stale detail reached helper");
                            bool displayed=bytes.find(stale ? "detail-only-new" : "detail-only")!=std::string::npos;
                            if (!unsupported && !crash && !displayed) {
                                check(now-ready<2500000,"no structured detail delivered to helper");
                            } else if (now-ready>100000) {
                                check(ic.commits.empty() && ic.forwards.empty(),"description must not commit or forward");
                                check(ic.inputPanel().candidateList()!=nullptr,"candidates preserved");
                                check(ic.inputPanel().candidateList()->candidate(0).comment().toString()=="ordinary-short-comment",
                                      "existing candidate comment preserved");
                                fcitx::KeyEvent enter(&ic,fcitx::Key(FcitxKey_Return));
                                engine.keyEvent(entry,enter); check(enter.accepted(),"input survives helper/unsupported worker");
                                stage=2;
                            }
                        } else if (stage==2 && ic.commits.size()==1) {
                            check(ic.commits[0]=="a","only genuine commit reaches application");
                            check(ic.forwards.empty(),"no synthetic End/forward");
                            if(!unsupported && !crash) {
                                std::ifstream input(capture,std::ios::binary);
                                std::string bytes((std::istreambuf_iterator<char>(input)),{});
                                if(bytes.rfind("hide")==std::string::npos || bytes.rfind("hide")<=bytes.rfind("detail-only")) {
                                    check(now-ready<3000000,"commit did not hide detail window");
                                    event->setTime(now+10000);event->setOneShot();return true;
                                }
                            }
                            instance.eventLoop().exit(); return true;
                        }
                    }
                    event->setTime(now+10000); event->setOneShot(); return true;
                });
            run(instance.eventLoop(),4000000);
            check(stage==2,"detail lifecycle incomplete");
        }
        unsetenv("ATOK_TEST_DETAIL_CAPTURE"); unsetenv("ATOK_TEST_DETAIL_CRASH");
        unsetenv("ATOK_FCITX_DETAIL_HELPER"); unsetenv("ATOK_FCITX_SOCKET");
        unsetenv("ATOK_FCITX_ALLOW_ISOLATED");
        mock.wait(); unlink(capture.c_str());
        std::cout << "PASS optional detail helper / input isolation\n";
        return 0;
    } catch(const std::exception &e) {
        std::cerr << e.what() << '\n'; return 1;
    }
}
