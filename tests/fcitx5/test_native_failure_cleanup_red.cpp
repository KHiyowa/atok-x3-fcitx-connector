#define main native_cleanup_existing_main
#include "test_client.cpp"
#undef main
#include <sys/timerfd.h>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    // --unresponsive: the worker closes the connection but survives SIGTERM.
    // Tearing such a worker down must not block the Fcitx event thread.
    const bool unresponsive=argc>1&&std::string(argv[1])=="--unresponsive";
    const bool startupDestroy=argc>1&&std::string(argv[1])=="--startup-destroy";
    const bool startupDeactivate=argc>1&&std::string(argv[1])=="--startup-deactivate";
    const bool startupLifecycle=startupDestroy||startupDeactivate;
    char scratch[]="/tmp/opencode/native-failure-cleanup-XXXXXX";
    check(mkdtemp(scratch),"native cleanup scratch");
    const std::string base=scratch, runtime=base+"/runtime", data=base+"/data";
    struct ScratchCleanup {
        const std::string &path;
        ~ScratchCleanup() { std::filesystem::remove_all(path); }
    } cleanup{base};
    check(mkdir(runtime.c_str(),0700)==0 && mkdir(data.c_str(),0700)==0,
          "native cleanup private dirs");
    const std::string wrapper=base+"/worker", le=base+"/le";
    { std::ofstream file(wrapper); file << "#!/bin/sh\nexec /usr/bin/python3 \"" << ATOK_TEST_NATIVE_MOCK << "\" \"$@\"\n"; }
    { std::ofstream file(le); file << "synthetic LE placeholder"; }
    check(chmod(wrapper.c_str(),0700)==0,"native cleanup executable");
    setenv("FCITX_CONFIG_HOME",(base+"/config").c_str(),1);
    unsetenv("ATOK_FCITX_ALLOW_ISOLATED"); unsetenv("ATOK_FCITX_SOCKET");
    unsetenv("ATOK_IPC_DIAG");
    setenv("ATOK_FCITX_ENABLE_NATIVE","1",1);
    setenv("ATOKX3_NATIVE_WORKER",wrapper.c_str(),1);
    setenv("ATOKX3_LE_MODULE",le.c_str(),1);
    setenv("XDG_RUNTIME_DIR",runtime.c_str(),1);
    setenv("XDG_DATA_HOME",data.c_str(),1);
    setenv("ATOK_TEST_MOCK_KEYS_PATH",(base+"/worker.keys").c_str(),1);
    setenv("ATOK_TEST_MOCK_EXIT",unresponsive?"hang":startupLifecycle?"0":"7",1);
    unsetenv("ATOK_TEST_MOCK_EXIT_DELAY_MS");
    {
        char arg0[]="atok-native-cleanup",arg1[]="--disable=all";
        char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn();
        Engine engine(&instance);
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,activation);
        if (startupLifecycle) {
            fcitx::KeyEvent henkan(&ic,fcitx::Key(FcitxKey_Henkan));
            ic.keyEvent(henkan);
            check(henkan.accepted(),"Henkan is reserved while native startup is pending");
            fcitx::KeyEvent replay(&ic,fcitx::Key(FcitxKey_x));
            ic.keyEvent(replay);
            check(replay.accepted(),"frontend replay is reserved after startup Henkan");
            check(atok::EngineQuarantineTestAccess::conversionBarriers(engine)==2,
                  "startup Henkan and frontend replay each own a barrier");
            if (startupDeactivate) {
                fcitx::InputContextEvent deactivation(
                    &ic,fcitx::EventType::InputContextFocusOut);
                engine.deactivate(entry,deactivation);
                check(atok::EngineQuarantineTestAccess::conversionBarriers(engine)==0,
                      "deactivate during startup retires conversion and frontend replay barriers");
                return 0;
            }
            ic.destroyForTest();
            check(atok::EngineQuarantineTestAccess::conversionBarriers(engine)==0,
                  "destroy during startup retires conversion and frontend replay barriers");
            TestContext replacement(instance.inputContextManager()); replacement.focusIn();
            fcitx::InputContextEvent replacementActivation(
                &replacement,fcitx::EventType::InputContextFocusIn);
            engine.activate(entry,replacementActivation);
            fcitx::KeyEvent ordinary(&replacement,fcitx::Key(FcitxKey_a));
            engine.keyEvent(entry,ordinary);
            check(ordinary.accepted(),"ordinary key buffers during replacement startup");
            auto finish=instance.eventLoop().addTimeEvent(
                CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,1,
                [&](fcitx::EventSourceTime *timer,uint64_t) {
                    if (!replacement.commits.empty()) {
                        check(replacement.commits==std::vector<std::string>({"a"}),
                              "replacement receives only its ordinary key, not stale startup keys");
                        instance.eventLoop().exit(); return false;
                    }
                    timer->setNextInterval(5000); timer->setOneShot(); return true;
                });
            run(instance.eventLoop(),3000000);
            check(replacement.commits==std::vector<std::string>({"a"}),
                  "ordinary key reaches the worker after startup context recreation");
            return 0;
        }
        fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_a));
        engine.keyEvent(entry,key);
        check(key.accepted(),"native cleanup startup key buffered");
        // The worker teardown runs on the Fcitx event thread.  A 20ms timerfd
        // heartbeat measures how long that thread stays unavailable to every
        // other input method while the supervisor waits for its child.
        uint64_t lastTick=0,maxGap=0;unsigned ticks=0;
        const int heartbeatFd=timerfd_create(CLOCK_MONOTONIC,TFD_CLOEXEC);
        check(heartbeatFd>=0,"teardown heartbeat timerfd");
        struct itimerspec beat{};
        beat.it_interval.tv_nsec=20000000;beat.it_value.tv_nsec=20000000;
        check(timerfd_settime(heartbeatFd,0,&beat,nullptr)==0,"teardown heartbeat armed");
        auto heartbeat=instance.eventLoop().addIOEvent(heartbeatFd,{fcitx::IOEventFlag::In},
            [&](fcitx::EventSourceIO *,int fd,fcitx::IOEventFlags) {
                uint64_t expired=0;
                if(read(fd,&expired,sizeof expired)!=(ssize_t)sizeof expired)return true;
                const uint64_t now=fcitx::now(CLOCK_MONOTONIC);
                if(lastTick&&now-lastTick>maxGap)maxGap=now-lastTick;
                lastTick=now;++ticks;
                return true;
            });
        unsigned stage=0;uint64_t since=0;bool retained=false;
        auto finish=instance.eventLoop().addTimeEvent(
            CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+1000000,0,
            [&](fcitx::EventSourceTime *event,uint64_t now) {
                check(ic.commits==std::vector<std::string>({"a"}),
                      "native cleanup fixture committed before failure");
                int status=0;
                if(!unresponsive) {
                    // Check while Engine is still alive, not after its destructor.
                    errno=0;
                    check(waitpid(-1,&status,WNOHANG)==-1 && errno==ECHILD,
                          "diagnostics-disabled Engine failure must reap its worker");
                    for(const auto &item:std::filesystem::recursive_directory_iterator(runtime)) {
                        check(!item.is_socket(),"Engine failure must remove its worker socket");
                        check(!item.is_directory() ||
                              !item.path().filename().string().starts_with("generation-"),
                              "Engine failure must remove its worker generation");
                    }
                    instance.eventLoop().exit(); return false;
                }
                if(stage==0) { stage=1; since=now; }
                if(stage==1) {
                    retained=false;
                    for(const auto &item:std::filesystem::recursive_directory_iterator(runtime))
                        if(item.is_socket() ||
                           (item.is_directory() &&
                            item.path().filename().string().starts_with("generation-")))retained=true;
                    if(retained&&now-since<4000000) {
                        event->setTime(now+50000);event->setOneShot();return true;
                    }
                    // Give the heartbeat one more window before judging the gap,
                    // so a stall that ended just before this point is measured.
                    stage=2;since=now;
                    event->setTime(now+150000);event->setOneShot();return true;
                }
                check(!retained,
                      "Engine must reclaim an unresponsive worker without blocking");
                errno=0;
                check(waitpid(-1,&status,WNOHANG)==-1 && errno==ECHILD,
                      "Engine must reap its unresponsive worker");
                std::printf("NATIVE_TEARDOWN_DIAG max_gap_us=%llu heartbeat=%u\n",
                            (unsigned long long)maxGap,ticks);
                std::fflush(stdout);
                check(ticks>=10,"heartbeat must observe the worker teardown window");
                check(maxGap<200000,
                      "worker teardown must not block the Fcitx event thread for 200ms");
                instance.eventLoop().exit(); return false;
            });
        run(instance.eventLoop(),unresponsive?8000000:2000000);
    }
    unsetenv("ATOK_TEST_MOCK_KEYS_PATH");
    std::filesystem::remove_all(base);
    return 0;
}
