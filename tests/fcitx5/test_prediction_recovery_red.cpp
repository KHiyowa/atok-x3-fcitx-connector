#define main prediction_recovery_existing_main
#include "test_client.cpp"
#undef main

static Bytes recoverySnapshot(bool filled, char value)
{
    auto b=integers({1,0,0,0,0,0,0,filled?1u:0u});
    auto preedit=filled?text({static_cast<unsigned char>(value)}):text({});
    b.insert(b.end(),preedit.begin(),preedit.end());
    put(b,filled?1u:0u);
    if(filled) put(b,2);
    return b;
}

static void runTransientScenarios()
{
    allowPredictionRequests=true;
    Mock mock([](int fd) {
        bool filled=false;
        char preedit='a';
        unsigned inputs=0, queries=0;
        for(;;) {
            unsigned char peek;
            if(recv(fd,&peek,1,MSG_PEEK)==0) break;
            auto r=readFrame(fd);
            auto type=u32(r.data()+8);
            if(type==Destroy || type==Stop) {
                check(queries==3,"prediction retried after transient E_STATE and E_ENGINE");
                writeBytes(fd,response(r,Done,integers({0})));
                break;
            }
            if(type==AuxGet) {
                writeBytes(fd,response(r,Error,integers({1})));
                writeBytes(fd,response(r,Done,integers({1})));
                continue;
            }
            if(type==Key) {
                filled=true;
                preedit=static_cast<char>('a'+(++inputs-1));
            } else if(type==QueryPrediction) {
                ++queries;
                if(queries==1) {
                    writeBytes(fd,response(r,Error,integers({3})));
                    writeBytes(fd,response(r,Done,integers({3})));
                    continue;
                }
                if(queries==2) {
                    writeBytes(fd,response(r,Error,integers({5})));
                    writeBytes(fd,response(r,Done,integers({5})));
                    continue;
                }
                auto payload=integers({2,0,42,1,1,0,1});
                auto candidate=text({'X'});
                payload.insert(payload.end(),candidate.begin(),candidate.end());
                writeBytes(fd,response(r,PredictionReply,payload));
            } else check(type==Create || type==Focus || type==State,
                         "no unexpected request during prediction recovery");
            writeBytes(fd,response(r,Snapshot,recoverySnapshot(filled,preedit)));
            writeBytes(fd,response(r,Done,integers({0})));
        }
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
    setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    unsetenv("ATOK_FCITX_DETAIL_HELPER");
    {
        char a0[]="atok-prediction-recovery-test",a1[]="--disable=all";
        char *args[]={a0,a1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn();
        Engine engine(&instance);
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent in(&ic,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,in);
        unsigned stage=0;
        auto timer=instance.eventLoop().addTimeEvent(
            CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,0,
            [&](fcitx::EventSourceTime *t,uint64_t) {
                if(!engine.busy()) {
                    if(stage<3) {
                        if(stage>0)
                            check(!ic.inputPanel().candidateList(),
                                  "transient failure shows no stale prediction");
                        const auto sym=stage==0?FcitxKey_a:stage==1?FcitxKey_b:FcitxKey_c;
                        fcitx::KeyEvent key(&ic,fcitx::Key(sym),false,123);
                        engine.keyEvent(entry,key);
                        check(key.accepted(),"ordinary input survives transient query failure");
                        ++stage;
                    } else {
                        auto list=ic.inputPanel().candidateList();
                        check(list && list->size()==1 &&
                              list->candidate(0).text().toString()=="X",
                              "prediction returns on next input without focus change");
                        check(ic.commits.empty(),"recovery does not fabricate commits");
                        instance.eventLoop().exit();
                    }
                }
                t->setNextInterval(5000); t->setOneShot(); return true;
            });
        run(instance.eventLoop(),2000000);
    }
    mock.wait();
}

static void runRequestFailureScenario()
{
    allowPredictionRequests=true;
    Mock mock([](int fd) {
        bool filled=false;
        char preedit='a';
        unsigned inputs=0, queries=0;
        for(;;) {
            unsigned char peek;
            if(recv(fd,&peek,1,MSG_PEEK)==0) break;
            auto r=readFrame(fd);
            auto type=u32(r.data()+8);
            if(type==Destroy || type==Stop) {
                check(queries==1,"E_REQUEST disables prediction without retry");
                writeBytes(fd,response(r,Done,integers({0})));
                break;
            }
            if(type==AuxGet) {
                writeBytes(fd,response(r,Error,integers({1})));
                writeBytes(fd,response(r,Done,integers({1})));
                continue;
            }
            if(type==Key) {
                filled=true;
                preedit=static_cast<char>('a'+(++inputs-1));
            } else if(type==QueryPrediction) {
                ++queries;
                writeBytes(fd,response(r,Error,integers({1})));
                writeBytes(fd,response(r,Done,integers({1})));
                continue;
            } else check(type==Create || type==Focus || type==State,
                         "no unexpected request after E_REQUEST disable");
            writeBytes(fd,response(r,Snapshot,recoverySnapshot(filled,preedit)));
            writeBytes(fd,response(r,Done,integers({0})));
        }
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
    setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    unsetenv("ATOK_FCITX_DETAIL_HELPER");
    {
        char a0[]="atok-prediction-request-failure-test",a1[]="--disable=all";
        char *args[]={a0,a1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn();
        Engine engine(&instance);
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent in(&ic,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,in);
        unsigned stage=0;
        auto timer=instance.eventLoop().addTimeEvent(
            CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,0,
            [&](fcitx::EventSourceTime *t,uint64_t) {
                if(!engine.busy()) {
                    if(stage<2) {
                        if(stage>0) {
                            check(!ic.inputPanel().candidateList(),
                                  "E_REQUEST leaves prediction disabled without stale display");
                            fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_b),false,123);
                            engine.keyEvent(entry,key);
                            check(key.accepted(),"ordinary input survives E_REQUEST disable");
                        } else {
                            fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_a),false,123);
                            engine.keyEvent(entry,key);
                            check(key.accepted(),"ordinary input survives E_REQUEST disable");
                        }
                        ++stage;
                    } else {
                        check(!ic.inputPanel().candidateList(),
                              "E_REQUEST does not re-enable prediction");
                        check(ic.commits.empty(),"E_REQUEST disable does not fabricate commits");
                        instance.eventLoop().exit();
                    }
                }
                t->setNextInterval(5000); t->setOneShot(); return true;
            });
        run(instance.eventLoop(),2000000);
    }
    mock.wait();
}

int main()
{
    try {
        runTransientScenarios();
        runRequestFailureScenario();
        return 0;
    } catch(const std::exception &e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
