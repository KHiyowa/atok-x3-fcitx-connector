#define main native_aux_recovery_existing_main
#include "test_client.cpp"
#undef main
#include <sys/stat.h>
#include <unistd.h>

int main()
{
    char scratch[]="/tmp/opencode/native-aux-recovery-XXXXXX";
    check(mkdtemp(scratch),"native AUX recovery scratch");
    const std::string base=scratch, runtime=base+"/runtime", data=base+"/data";
    check(mkdir(runtime.c_str(),0700)==0 && mkdir(data.c_str(),0700)==0,
          "native AUX recovery private dirs");
    const std::string endpoint=base+"/aux.sock";
    const std::string wrapper=base+"/worker", le=base+"/le";
    { std::ofstream file(wrapper); file << "#!/bin/sh\nexec /usr/bin/python3 \"" << ATOK_TEST_NATIVE_MOCK << "\" \"$@\"\n"; }
    { std::ofstream file(le); file << "synthetic LE placeholder"; }
    check(chmod(wrapper.c_str(),0700)==0,"native AUX recovery executable");
    setenv("FCITX_CONFIG_HOME",(base+"/config").c_str(),1);
    unsetenv("ATOK_FCITX_ALLOW_ISOLATED"); unsetenv("ATOK_FCITX_SOCKET");
    unsetenv("ATOK_IPC_DIAG");
    setenv("ATOK_FCITX_ENABLE_NATIVE","1",1);
    setenv("ATOKX3_NATIVE_WORKER",wrapper.c_str(),1);
    setenv("ATOKX3_LE_MODULE",le.c_str(),1);
    setenv("ATOK_AUX_SOCKET",endpoint.c_str(),1);
    setenv("XDG_RUNTIME_DIR",runtime.c_str(),1);
    setenv("XDG_DATA_HOME",data.c_str(),1);
    setenv("ATOK_TEST_MOCK_EXIT","7",1);
    unsetenv("ATOK_TEST_MOCK_EXIT_DELAY_MS");

    struct stat initial{};
    {
        char arg0[]="atok-native-aux-recovery",arg1[]="--disable=all";
        char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn();
        Engine engine(&instance);
        check(lstat(endpoint.c_str(),&initial)==0 && S_ISSOCK(initial.st_mode),
              "initial AUX endpoint must be a socket");
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,activation);
        fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_a));
        engine.keyEvent(entry,key);
        check(key.accepted(),"native recovery startup key buffered");

        bool observedRemoval=false, recovered=false;
        auto poll=instance.eventLoop().addTimeEvent(
            CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+20000,0,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                struct stat current{};
                const bool exists=lstat(endpoint.c_str(),&current)==0 && S_ISSOCK(current.st_mode);
                if (!exists) observedRemoval=true;
                if (observedRemoval && exists) {
                    // Prove the recreated endpoint accepts a fresh connection,
                    // not merely that a stale pathname happens to exist.
                    const int fd=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0);
                    check(fd>=0,"native AUX recovery client socket");
                    sockaddr_un address{}; address.sun_family=AF_UNIX;
                    check(endpoint.size()<sizeof(address.sun_path),"native AUX recovery socket path length");
                    std::strcpy(address.sun_path,endpoint.c_str());
                    recovered=connect(fd,reinterpret_cast<sockaddr *>(&address),sizeof(address))==0;
                    close(fd);
                    if (recovered) { instance.eventLoop().exit(); return false; }
                }
                timer->setNextInterval(20000); timer->setOneShot(); return true;
            });
        (void)poll;
        auto deadline=instance.eventLoop().addTimeEvent(
            CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+8000000,0,
            [&](fcitx::EventSourceTime *,uint64_t) {
                instance.eventLoop().exit(); return false;
            });
        run(instance.eventLoop(),9000000);
        check(recovered,"native CREATE completion must restore and bind the AUX endpoint");
        check(ic.commits==std::vector<std::string>({"a"}),
              "native AUX recovery fixture committed before worker failure");
    }
    unsetenv("ATOK_TEST_MOCK_EXIT");
    std::filesystem::remove_all(base);
    return 0;
}
