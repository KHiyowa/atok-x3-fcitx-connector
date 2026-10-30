/* Verify candidate-visible Down is sent as an ATOK KEY, not LOOKUP. */
#define main existing_client_main
#include "test_client.cpp"
#undef main

int main() {
    char home[]="/tmp/opencode/atok-down-config-XXXXXX";
    if (!mkdtemp(home)) return 1;
    setenv("FCITX_CONFIG_HOME",home,1);
    try {
        Mock mock([](int fd) {
            for (unsigned step=0;step<7;) {
                auto q=readFrame(fd); auto type=u32(q.data()+8);
                if(type==QueryExplain || type==QueryPrediction) {
                    writeBytes(fd,response(q,Error,integers({1})));
                    writeBytes(fd,response(q,Done,integers({1})));
                    continue;
                }
                if(type==State) {
                    writeBytes(fd,response(q,Snapshot,step<=4?snapshotWithFlags(candidateState(0,true),{0,3,0,0,0,2,0,0,0}):candidateState(0,false)));
                    writeBytes(fd,response(q,Done,integers({0})));
                    continue;
                }
                if(step==0 || step==1) {
                    check(type==(step==0?Create:Focus),"create/focus ordering");
                    writeBytes(fd,response(q,Snapshot,snapshotWithFlags(candidateState(0,true),{0,3,0,0,0,2,0,0,0})));
                } else if(step<=5) {
                    check(type==Key,"Up/Down must reach ATOK as KEY rather than candidate LOOKUP");
                    check(u32(q.data()+20)==(step==2?0x26u:0x28u) && u32(q.data()+24)==(step==2?0xff52u:0xff54u) &&
                          u32(q.data()+28)==(step==4?1u:0u),"arrow key code, symbol and modifier");
                    writeBytes(fd,response(q,Snapshot,step<=3?snapshotWithFlags(candidateState(0,true),{0,3,0,0,0,2,0,0,0}):candidateState(0,false)));
                } else check(type==Focus && u32(q.data()+20)==0,"deactivate focus");
                writeBytes(fd,response(q,Done,integers({0})));
                ++step;
            }
        });
        setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
        {
            char a0[]="atok-down-routing",a1[]="--disable=all";char *args[]={a0,a1};optind=0;
            fcitx::Instance instance(2,args);instance.initialize();
            auto engine=std::make_unique<Engine>(&instance);TestContext ic(instance.inputContextManager());ic.focusIn();
            fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
            fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);engine->activate(entry,activation);
            unsigned stage=0;
            auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+1000,0,
                [&](fcitx::EventSourceTime *timer,uint64_t) {
                    if(!engine->busy()) {
                        if(stage<3 && !ic.inputPanel().candidateList()) {timer->setNextInterval(1000);timer->setOneShot();return true;}
                        if(stage<4) {
                            fcitx::KeyStates mods;if(stage==2)mods=fcitx::KeyStates(fcitx::KeyState::Shift);
                            fcitx::KeyEvent event(&ic,fcitx::Key(stage==0?FcitxKey_Up:FcitxKey_Down,mods));engine->keyEvent(entry,event);
                            check(event.accepted(),"arrow accepted and delivered");
                        } else if(stage==4) {
                            ic.focusOut();fcitx::InputContextEvent out(&ic,fcitx::EventType::InputContextFocusOut);engine->deactivate(entry,out);
                        } else {instance.eventLoop().exit();return true;}
                        ++stage;
                    }
                    timer->setNextInterval(1000);timer->setOneShot();return true;
                });
            run(instance.eventLoop());
        }
        mock.wait();return 0;
    } catch(const std::exception &e) {std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
}
