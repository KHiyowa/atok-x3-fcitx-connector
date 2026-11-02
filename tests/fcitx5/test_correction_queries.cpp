/* Correction-tip/explanation query scheduling after a product HIDE.
 *
 * Synthetic IPC only. These fixtures cover the paths where the detail viewer
 * close notification (window action family=2 kind=3) used to discard the same
 * KEY's authenticated snapshot, and where a queued local release made the
 * initial prediction query look "busy" with no later re-evaluation point.
 */
#define main correction_existing_client_main
#include "test_client.cpp"
#undef main

namespace {
Bytes emptyState()
{
    auto b=integers({1,0,0,0,0,0,0,0});
    auto t=text({}); b.insert(b.end(),t.begin(),t.end());
    put(b,0); // feedback count
    return b;
}
Bytes hiddenCorrectionState(bool hide,uint16_t last=0x66)
{
    const uint32_t units=6;
    auto b=integers({1,0,0,0,0,0,0,units});
    auto t=text({0x61,0x62,0x63,0x64,0x65,last}); b.insert(b.end(),t.begin(),t.end());
    put(b,units); // feedback units: leading correction run + underline
    put(b,1);put(b,1);put(b,2);put(b,2);put(b,2);put(b,2);
    // count=0, so no candidate comments.
    if(hide) {
        put(b,3); // window-action snapshot schema
        put(b,0); // detail flags (no candidates)
        put(b,1); // one action
        put(b,0);put(b,1);put(b,2);put(b,3);put(b,1); // seq hi/lo, family=2, kind=3 HIDE, origin=1
        put(b,0); // selected dictionary id (empty)
    }
    return b;
}
Bytes visibleHideState()
{
    auto b=integers({1,1,1,1,1,1,0,1});
    auto t=text({0x61}); b.insert(b.end(),t.begin(),t.end());
    auto c=text({0x61}); b.insert(b.end(),c.begin(),c.end());
    put(b,1);put(b,2); // feedback for one preedit unit
    put(b,0); // one empty comment
    put(b,3);put(b,1);put(b,2); // detail flags: one candidate, bit1
    put(b,1);put(b,0);put(b,2);put(b,2);put(b,3);put(b,1);put(b,0); // HIDE action
    return b;
}
Bytes predictionPayload()
{
    auto b=integers({2,0,42,1,1,0,2}); // schema 2, revision, visible, count=1, cursor=0, kind=2 correction
    auto t=text({uint16_t('X')}); b.insert(b.end(),t.begin(),t.end());
    return b;
}
}

int main(int argc,char **argv)
{
    const std::string mode=argc>1?argv[1]:"";
    const bool hideDrain=mode=="--hide-drain";
    const bool noRepeat=mode=="--no-repeat";
    const bool hideFocusCancel=mode=="--hide-focus-cancel";
    const bool hideStale=mode=="--hide-stale";
    const bool hideInvalid=mode=="--hide-invalid";
    const bool releaseMode=hideDrain||noRepeat||hideFocusCancel||hideStale||hideInvalid;
    try {
        check(releaseMode,"one correction query scenario required");
        allowPredictionRequests=true;
        int ready[2]={-1,-1},resume[2]={-1,-1};
        if(hideFocusCancel) {
            check(pipe2(ready,O_CLOEXEC|O_NONBLOCK)==0 && pipe2(resume,O_CLOEXEC)==0,
                  "focus cancel handshake");
        }
        unsigned expectedQueries=1u;
        Mock mock([=](int fd) {
            unsigned keyCount=0,predictionQueries=0;
            Bytes current=emptyState();
            for(;;) {
                uint8_t probe;
                auto n=recv(fd,&probe,1,MSG_PEEK);
                check(n>=0,"correction worker peek");
                if(!n) break;
                auto r=readFrame(fd);
                const auto type=u32(r.data()+8);
                if(type==Destroy || type==Stop) {
                    check(predictionQueries==expectedQueries,"exactly one prediction query, never a loop");
                    writeBytes(fd,response(r,Done,integers({0})));
                    break;
                }
                if(type==AuxGet) {
                    writeBytes(fd,response(r,Error,integers({1})));
                    writeBytes(fd,response(r,Done,integers({1})));
                    continue;
                }
                if(type==Key) {
                    ++keyCount;
                    if(keyCount==1) {
                        check(u32(r.data()+20)=='A',"first input key");
                        current=noRepeat?hiddenCorrectionState(false):emptyState();
                    } else if(keyCount==2) {
                        check(u32(r.data()+20)==0x20,"the second key is Space forwarded unchanged");
                        current=hideInvalid?visibleHideState():hiddenCorrectionState(true);
                    } else {
                        check(hideInvalid && keyCount==3,"only the invalid-snapshot scenario needs a third key");
                        current=hiddenCorrectionState(false);
                    }
                    writeBytes(fd,response(r,Snapshot,current));
                    writeBytes(fd,response(r,Done,integers({0})));
                    continue;
                }
                if(type==23) { // QueryPrediction
                    ++predictionQueries;
                    check(predictionQueries<=expectedQueries,"prediction query must not repeat without a new key");
                    check(r.size()==24 && u32(r.data()+20)==2,"prediction query has fixed schema 2");
                    if(hideFocusCancel) {
                        check(write(ready[1],"q",1)==1,"first prediction query observed");
                        char go; check(read(resume[0],&go,1)==1,"resume after focus cancellation");
                    }
                    writeBytes(fd,response(r,112,predictionPayload()));
                    // The stale variant answers with a different preedit than
                    // the KEY snapshot that authenticated the query.
                    writeBytes(fd,response(r,Snapshot,
                        hideStale?hiddenCorrectionState(false,0x7a):hiddenCorrectionState(false)));
                    writeBytes(fd,response(r,Done,integers({0})));
                    continue;
                }
                if(type==24) { // SelectPrediction
                    check(!hideFocusCancel && !hideStale,
                          "no candidate may be selected in a cancelled/stale scenario");
                    check(r.size()==36 && u32(r.data()+20)==2 && u32(r.data()+24)==0 &&
                          u32(r.data()+28)==42 && u32(r.data()+32)==0,
                          "correction selection uses the schema-2 revision and zero-based index");
                    writeBytes(fd,response(r,Commit,text({'X'})));
                    writeBytes(fd,response(r,Done,integers({0})));
                    continue;
                }
                check(type==Create || type==Focus || type==State ||
                      type==QueryExplain || type==QueryDictionaryAvailability,
                      "unexpected request in correction query scenario");
                writeBytes(fd,response(r,Snapshot,current));
                writeBytes(fd,response(r,Done,integers({0})));
            }
        }, 8);
        setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
        unsetenv("ATOK_FCITX_DETAIL_HELPER");
        {
            char a0[]="atok-correction-query-test",a1[]="--disable=all";char *args[]={a0,a1};optind=0;
            fcitx::Instance instance(2,args);instance.initialize();
            TestContext ic(instance.inputContextManager());ic.focusIn();Engine engine(&instance);
            fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
            fcitx::InputContextEvent in(&ic,fcitx::EventType::InputContextFocusIn);
            fcitx::InputContextEvent out(&ic,fcitx::EventType::InputContextFocusOut);
            engine.activate(entry,in);
            auto key=[&](fcitx::KeySym sym) {
                fcitx::KeyEvent press(&ic,fcitx::Key(sym),false,123);
                engine.keyEvent(entry,press);check(press.accepted(),"correction input accepted");
                // The local release stays queued behind the press transaction,
                // matching the user-observed Space cadence.
                fcitx::KeyEvent release(&ic,fcitx::Key(sym),true,124);
                engine.keyEvent(entry,release);
            };
            int stage=0;
            uint64_t start=0,settled=0;
            auto timer=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,0,
                [&](fcitx::EventSourceTime *t,uint64_t now) {
                    if(hideFocusCancel && stage==2) {
                        char readyByte;
                        if(read(ready[0],&readyByte,1)==1) {
                            ic.focusOut();
                            engine.deactivate(entry,out);
                            check(write(resume[1],"r",1)==1,"release the stale prediction reply");
                            stage=6;start=now;
                        }
                    }
                    if(!engine.busy()) {
                        auto list=ic.inputPanel().candidateList();
                        if(stage==0) {
                            key(FcitxKey_a);stage=1;start=now;
                        } else if(stage==1) {
                            if(noRepeat) {
                                if(list) {
                                    check(list->size()==1 && list->candidate(0).text().toString()=="X",
                                          "queued-release prediction displayed");
                                    stage=2;settled=now+500000;
                                } else check(now-start<1000000,"queued-release prediction missing");
                            } else if(hideInvalid) {
                                key(FcitxKey_space);stage=2;start=now;
                            } else {
                                key(FcitxKey_space);stage=2;start=now;
                            }
                        } else if(stage==2) {
                            if(hideInvalid) {
                                check(ic.commits.empty(),"visible HIDE snapshot must not commit or show a tooltip");
                                if(now-start>=300000) { key(FcitxKey_b);stage=5;start=now; }
                            } else if(hideFocusCancel) {
                                check(now-start<1000000,"Space HIDE prediction query missing");
                            } else if(hideStale) {
                                if(now-start>=400000) {
                                    check(!list && ic.commits.empty(),"stale prediction snapshot must not display");
                                    instance.eventLoop().exit();return true;
                                }
                            } else if(list) {
                                check(list->size()==1 && list->candidate(0).text().toString()=="X",
                                      "Space HIDE must not suppress the correction tooltip");
                                stage=3;settled=now+500000;
                            } else check(now-start<1000000,"Space HIDE prediction query missing");
                        } else if(stage==5) {
                            if(list) {
                                check(list->size()==1 && list->candidate(0).text().toString()=="X",
                                      "a later valid key still issues its prediction query");
                                stage=3;settled=now+500000;
                            } else check(now-start<1000000,"later valid prediction query missing");
                        } else if(stage==6) {
                            if(now-start>=300000) {
                                check(!list && ic.commits.empty(),"focus cancellation suppresses the stale prediction");
                                instance.eventLoop().exit();return true;
                            }
                        } else if(stage==3) {
                            if(now>=settled) {
                                check(list && list->size()==1,"prediction stays visible without a new key");
                                if(hideInvalid) {
                                    // The later valid key repeats the ordinary flow;
                                    // select only after its query is displayed.
                                    list->candidate(0).select(&ic);
                                    stage=4;
                                } else {
                                    list->candidate(0).select(&ic);
                                    stage=4;
                                }
                            }
                        } else if(stage==4) {
                            check(ic.commits==std::vector<std::string>{"X"},"selected correction commits once");
                            check(!ic.inputPanel().candidateList(),"prediction closes after commit");
                            instance.eventLoop().exit();return true;
                        }
                    }
                    t->setNextInterval(5000);t->setOneShot();return true;
                });
            run(instance.eventLoop(),3000000);
        }
        mock.wait();
        if(hideFocusCancel) for(int fd:{ready[0],ready[1],resume[0],resume[1]})close(fd);
        std::cout<<"PASS correction query scheduling: "<<mode<<'\n';
        return 0;
    } catch(const std::exception &e) {
        std::cerr<<"FAIL "<<e.what()<<'\n';
        return 1;
    }
}
