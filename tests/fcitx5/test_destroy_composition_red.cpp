#define main existing_client_test_main
#include "test_client.cpp"
#undef main

int main(int argc,char **argv)
{
    try {
        const bool activeDestroy=argc>1 && std::string(argv[1])=="--active-destroy";
        for(const char *name:{"ATOK_AUX_SOCKET","ATOK_PROPERTYAUX_ALLOW_KANA_SAVE",
                             "ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE","ATOK_FCITX_ENABLE_NATIVE",
                             "ATOKX3_NATIVE_WORKER","ATOKX3_LE_MODULE","ATOK_FCITX_DETAIL_HELPER"})
            unsetenv(name);
        Mock mock([](int fd) {
            unsigned creates=0;
            for(;;) {
                unsigned char first;
                auto n=recv(fd,&first,1,MSG_PEEK);
                if(n<0 && errno==EINTR)continue;
                if(n==0)break;
                check(n>0,"destroy composition mock read");
                auto q=readFrame(fd);
                const auto type=u32(q.data()+8);
                if(type==Create)++creates;
                if(type==Key && creates==1)
                    writeBytes(fd,response(q,Snapshot,state()));
                if(type==Key && creates==2)
                    check(false,"new idle session must not receive the old composition's conversion key");
                writeBytes(fd,response(q,Done,integers({0})));
            }
        });
        const auto home=mock.directory+"/config";
        std::filesystem::create_directories(home+"/conf");
        { std::ofstream out(home+"/conf/atokx3.conf");out<<"HenkanKeyPolicy=IdleFcitxComposingAtok\n"; }
        setenv("FCITX_CONFIG_HOME",home.c_str(),1);
        setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
        setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
        {
            char arg0[]="atok-destroy-composition",arg1[]="--disable=all";
            char *args[]={arg0,arg1};optind=0;
            fcitx::Instance instance(2,args);instance.initialize();
            TestContext ic(instance.inputContextManager());ic.focusIn();
            Engine engine(&instance);
            fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
            fcitx::InputContextEvent in(&ic,fcitx::EventType::InputContextFocusIn);
            engine.activate(entry,in);
            std::unique_ptr<TestContext> next;
            unsigned stage=0;
            uint64_t candidateGenerationBeforeDestroy=0;
            auto timer=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,
                fcitx::now(CLOCK_MONOTONIC)+200,200,
                [&](fcitx::EventSourceTime *event,uint64_t) {
                    if(!engine.busy()) {
                        if(stage==0) {
                            fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_a));
                            engine.keyEvent(entry,key);check(key.accepted(),"first composition key");
                        } else if(stage==1) {
                            check(!ic.inputPanel().clientPreedit().empty(),"first session owns a composition");
                            if(activeDestroy) {
                                EngineQuarantineTestAccess::primeCandidateKeysForDestroyTest(engine);
                                candidateGenerationBeforeDestroy=EngineQuarantineTestAccess::candidateKeyGeneration(engine);
                                ic.destroyForTest();
                                check(EngineQuarantineTestAccess::candidateKeyGeneration(engine)>candidateGenerationBeforeDestroy,
                                      "destroy invalidates candidate readback generation");
                                check(!EngineQuarantineTestAccess::candidateKeyPending(engine),
                                      "destroy retires candidate readback without queuing a new AUX request");
                                check(!EngineQuarantineTestAccess::candidateKeyAlphabet(engine),
                                      "new context cannot inherit old candidate-key policy");
                                stage=2;
                            } else {
                                ic.focusOut();
                                fcitx::InputContextEvent out(&ic,fcitx::EventType::InputContextFocusOut);
                                engine.deactivate(entry,out);
                            }
                        } else if(stage==2) {
                            if(!activeDestroy) ic.destroyForTest();
                        } else if(stage==3) {
                            next=std::make_unique<TestContext>(instance.inputContextManager());next->focusIn();
                            fcitx::InputContextEvent activation(next.get(),fcitx::EventType::InputContextFocusIn);
                            engine.activate(entry,activation);
                        } else if(stage==4) {
                            fcitx::KeyEvent key(next.get(),fcitx::Key(FcitxKey_Henkan));
                            check(next->keyEvent(key),"conversion trigger reaches the connector");
                        } else if(stage==5) {
                            // The trigger decision runs on the event loop, so by
                            // now it has reached the serialized queue: an idle
                            // session must not have received the old session's
                            // conversion key, and the key must land in the app.
                            check(next->commits.empty(),"destroy must not synthesize a commit");
                            check(next->forwards.size()==1u &&
                                  next->forwards.front().sym()==FcitxKey_Henkan &&
                                  !next->releases.front(),
                                  "the idle conversion key must reach the application once");
                            next->destroyForTest();
                        } else {
                            // The destroy transaction has reached the worker by
                            // now, so closing the connection cannot truncate it.
                            instance.eventLoop().exit();return true;
                        }
                        ++stage;
                    }
                    event->setNextInterval(200);event->setOneShot();return true;
                });
            run(instance.eventLoop());
        }
        mock.wait();return 0;
    } catch(const std::exception &e) {
        std::cerr<<e.what()<<'\n';return 1;
    }
}
