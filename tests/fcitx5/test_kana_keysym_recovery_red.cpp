#define main kana_recovery_existing_main
#include "test_client.cpp"
#undef main

int main()
{
    try {
        Mock mock([](int fd) {
            auto q=readFrame(fd);
            check(u32(q.data()+8)==Create,"kana recovery CREATE");
            writeBytes(fd,response(q,Done,integers({0})));
            q=readFrame(fd);
            check(u32(q.data()+8)==Focus,"kana recovery FOCUS");
            writeBytes(fd,response(q,Snapshot,state()));
            writeBytes(fd,response(q,Done,integers({0})));
            q=readFrame(fd);
            check(u32(q.data()+8)==AuxGet,"kana mode readback before input");
            check(u32(q.data()+40)==0x04200003,"kana mode readback is read-only");
            writeBytes(fd,inputModeReply(q,true));
            writeBytes(fd,response(q,Done,integers({0})));
            answerDefaultCharacterTypeReadback(fd);
            q=readFrame(fd);
            check(u32(q.data()+8)==Key,"physical key survives keysym-only input");
            check(u32(q.data()+20)=='A' && u32(q.data()+24)==0xff81u,
                  "only physical kana key reaches LE; no ASCII fallback");
            writeBytes(fd,response(q,Done,integers({0})));
            uint8_t probe;
            check(recv(fd,&probe,1,0)==0,"no duplicate kana recovery request");
        });
        setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
        setenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE","1",1);
        setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
        const auto configHome=mock.directory+"/config";
        check(mkdir(configHome.c_str(),0700)==0,"private kana recovery config");
        setenv("FCITX_CONFIG_HOME",configHome.c_str(),1);
        {
            char arg0[]="atok-kana-recovery-test",arg1[]="--disable=all";
            char *args[]={arg0,arg1}; optind=0;
            fcitx::Instance instance(2,args); instance.initialize();
            TestContext ic(instance.inputContextManager());
            Engine engine(&instance); ic.focusIn();
            fcitx::RawConfig config;
            config.setValueByPath("KanaMode","True");
            engine.setConfig(config);
            fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
            fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
            engine.activate(entry,activation);
            unsigned stage=0;
            auto timer=instance.eventLoop().addTimeEvent(
                CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+1000,0,
                [&](fcitx::EventSourceTime *t,uint64_t) {
                    if(!engine.busy()) {
                        if(stage==0) {
                            fcitx::KeyEvent press(&ic,fcitx::Key(FcitxKey_a),false,111);
                            engine.keyEvent(entry,press);
                            check(press.accepted(),"keysym-only press handled locally");
                            fcitx::KeyEvent release(&ic,fcitx::Key(FcitxKey_a),true,112);
                            engine.keyEvent(entry,release);
                            stage=1;
                        } else if(stage==1) {
                            check(ic.forwards.size()==2 &&
                                  ic.releases==std::vector<bool>({false,true}),
                                  "keysym-only press and release both forwarded once");
                            check(ic.forwards[0].sym()==FcitxKey_a &&
                                  ic.forwards[0].code()==0 &&
                                  ic.forwards[1].sym()==FcitxKey_a &&
                                  ic.forwards[1].code()==0,
                                  "raw keysym identity preserved");
                            fcitx::KeyEvent physical(
                                &ic,fcitx::Key(FcitxKey_a,fcitx::KeyStates{},38),false,113);
                            engine.keyEvent(entry,physical);
                            check(physical.accepted(),"physical input remains usable");
                            stage=2;
                        } else {
                            check(ic.commits.empty(),"no fabricated commit during fallback");
                            instance.eventLoop().exit();
                        }
                    }
                    t->setNextInterval(1000); t->setOneShot(); return true;
                });
            run(instance.eventLoop(),2000000);
        }
        mock.wait();
        unsetenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE");
        return 0;
    } catch(const std::exception &e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
