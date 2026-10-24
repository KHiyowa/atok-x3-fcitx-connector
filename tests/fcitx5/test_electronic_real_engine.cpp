// Optional acceptance: externally started isolated real LE -> real Engine -> helper capture.
// Not registered as an automatic CTest: caller must supply a fresh private worker.
#define main existing_client_test_main
#include "test_client.cpp"
#undef main

static std::string captureFile(const std::string &path) {
    std::ifstream in(path,std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in),{});
}
int main(int argc,char **argv) {
    if(const char *path=std::getenv("ATOK_REAL_DICTIONARY_CAPTURE")) {
        int fd=open(path,O_WRONLY|O_APPEND|O_CLOEXEC);if(fd<0)return 2;
        char buffer[4096];ssize_t n;
        while((n=read(0,buffer,sizeof buffer))>0)if(write(fd,buffer,n)!=n)return 3;
        close(fd);return 0;
    }
    check(argc==3,"supply private worker socket and new capture path");
    int fd=open(argv[2],O_WRONLY|O_CREAT|O_EXCL,0600);check(fd>=0,"new capture file");close(fd);
    char executable[4096];auto n=readlink("/proc/self/exe",executable,sizeof(executable)-1);
    check(n>0,"executable path");executable[n]=0;
    setenv("ATOK_FCITX_SOCKET",argv[1],1);setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
    setenv("ATOK_FCITX_DETAIL_HELPER",executable,1);
    setenv("ATOK_REAL_DICTIONARY_CAPTURE",argv[2],1);
    char arg0[]="atok-real-dictionaries",arg1[]="--disable=all";
    char *args[]={arg0,arg1};optind=0;
    fcitx::Instance instance(2,args);instance.initialize();
    TestContext ic(instance.inputContextManager());ic.focusIn();
    Engine engine(&instance);
    fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
    fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
    engine.activate(entry,activation);
    const std::vector<uint32_t> keys={FcitxKey_t,FcitxKey_s,FcitxKey_u,FcitxKey_space,FcitxKey_space};
    size_t nextKey=0;int stage=0;uint64_t selectedAt=0;unsigned ups=0;
    auto timer=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+10000,0,
        [&](fcitx::EventSourceTime *event,uint64_t now) {
            if(!engine.busy()) {
                if(nextKey<keys.size()) {
                    fcitx::KeyEvent key(&ic,fcitx::Key(static_cast<fcitx::KeySym>(keys[nextKey++])));engine.keyEvent(entry,key);
                    check(key.accepted(),"real dictionary input key accepted");selectedAt=now;
                } else if(stage==0) {
                    const auto list=ic.inputPanel().candidateList();
                    check(bool(list)&&list->cursorIndex()>=0,"real candidate list available");
                    if(list->candidate(list->cursorIndex()).text().toString()!="津") {
                        check(++ups<=9,"find 津 on current page");
                        fcitx::KeyEvent up(&ic,fcitx::Key(FcitxKey_Up));engine.keyEvent(entry,up);selectedAt=now;
                    } else stage=1;
                } else if(stage==1) {
                    auto bytes=captureFile(argv[2]);
                    if(bytes.find("乗換案内")!=std::string::npos&&bytes.find("単漢字情報")!=std::string::npos) {
                        check(now-selectedAt>=1400000,"initial dictionary window obeys native delay");
                        check(ic.commits.empty()&&ic.forwards.empty(),"dictionary query never commits/forwards");
                        const auto list=ic.inputPanel().candidateList();
                        check(list&&list->cursorIndex()>=0&&
                            list->candidate(list->cursorIndex()).comment().toString().find("＞")!=std::string::npos,
                            "real candidate exposes the verified electronic dictionary marker");
                        for(int i=0;i<3;i++) {
                            fcitx::KeyEvent end(&ic,fcitx::Key(FcitxKey_End));engine.keyEvent(entry,end);
                            check(end.accepted(),"End tab cycle consumed");
                            fcitx::KeyEvent release(&ic,fcitx::Key(FcitxKey_End),true);engine.keyEvent(entry,release);
                        }
                        stage=2;
                    }
                } else if(stage==2) {
                    const auto bytes=captureFile(argv[2]);size_t offset=0;int cycles=0;
                    while((offset=bytes.find("\"action\":\"next\"",offset))!=std::string::npos){++cycles;++offset;}
                    if(cycles>=3) {
                        check(ic.commits.empty()&&ic.forwards.empty(),"End changes only tabs");
                        fcitx::KeyEvent enter(&ic,fcitx::Key(FcitxKey_Return));engine.keyEvent(entry,enter);stage=3;
                    }
                } else if(stage==3&&ic.commits.size()==1) {
                    check(ic.commits[0]=="津","only chosen candidate committed");
                    instance.eventLoop().exit();return false;
                }
            }
            event->setTime(now+10000);event->setOneShot();return true;
        });
    run(instance.eventLoop(),20000000);
    std::cout<<"PASS real LE dictionary collection, Engine transport and End tab commands\n";
    return 0;
}
