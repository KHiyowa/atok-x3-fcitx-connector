#define main input_rejection_existing_main
#include "test_client.cpp"
#undef main

namespace {
Bytes visibleCandidateState() {
    auto b=integers({1,1,1,1,1,1,0,1});
    auto preedit=text({'a'}); b.insert(b.end(),preedit.begin(),preedit.end());
    auto candidate=text({'A'}); b.insert(b.end(),candidate.begin(),candidate.end());
    put(b,1); put(b,2); put(b,0); // feedback, feedback value, one empty comment
    return b;
}
Bytes predictionSnapshot(bool composed) {
    auto b=integers({1,0,0,0,0,0,0,composed?1u:0u});
    auto preedit=text(composed?std::initializer_list<uint16_t>{'a'}:std::initializer_list<uint16_t>{});
    b.insert(b.end(),preedit.begin(),preedit.end());
    put(b,composed?1:0); if(composed) put(b,2);
    return b;
}
Bytes predictionReply() {
    auto b=integers({2,0,42,1,1,0,1});
    auto candidate=text({'X'}); b.insert(b.end(),candidate.begin(),candidate.end());
    return b;
}
}

int main(int argc,char **argv)
{
    const std::string mode=argc>1?argv[1]:"key";
    const bool lookup=mode=="lookup-3" || mode=="lookup-5" || mode=="lookup-unexpected";
    const bool prediction=mode=="select-1" || mode=="select-3" || mode=="select-5" || mode=="select-unexpected";
    const bool unexpected=mode=="key-5" || mode=="lookup-unexpected" || mode=="select-unexpected";
    check(mode=="key" || mode=="key-5" || lookup || prediction,"unknown input rejection variant");
    const uint32_t rejectionCode=mode=="lookup-3" ? 3 : mode=="lookup-5" ? 5 :
        mode=="select-1" ? 1 : mode=="select-3" ? 3 :
        mode=="select-5" ? 5 : unexpected ? (lookup?1:prediction?2:5) : 3;
    try {
        allowPredictionRequests=true;
        Mock mock([=](int fd) {
            auto q=readFrame(fd);
            check(u32(q.data()+8)==Create,"input rejection CREATE");
            writeBytes(fd,response(q,Done,integers({0})));
            q=readFrame(fd);
            check(u32(q.data()+8)==Focus,"input rejection FOCUS");
            writeBytes(fd,response(q,Snapshot,state()));
            writeBytes(fd,response(q,Done,integers({0})));
            unsigned keyCount=0;
            bool lookupRejected=false,selectRejected=false;
            for (;;) {
                uint8_t peek;
                const auto available=recv(fd,&peek,1,MSG_PEEK);
                if(available<=0) break;
                q=readFrame(fd);
                const auto type=u32(q.data()+8);
                if(type==Key) {
                    ++keyCount;
                    if (keyCount==1 && !lookup && !prediction) {
                        check(u32(q.data()+24)=='a',"first key reaches worker once");
                        writeBytes(fd,response(q,Error,integers({rejectionCode})));
                        writeBytes(fd,response(q,Done,integers({rejectionCode})));
                        continue;
                    }
                    if (keyCount==1 && lookup) {
                        check(u32(q.data()+24)=='a',"lookup fixture key reaches worker");
                        writeBytes(fd,response(q,Snapshot,visibleCandidateState()));
                        writeBytes(fd,response(q,Done,integers({0})));
                        continue;
                    }
                    if (keyCount==1 && prediction) {
                        check(u32(q.data()+24)=='a',"prediction fixture key reaches worker");
                        writeBytes(fd,response(q,Snapshot,predictionSnapshot(true)));
                        writeBytes(fd,response(q,Done,integers({0})));
                        continue;
                    }
                    check(u32(q.data()+24)=='b',"next key reaches worker without replaying rejected key");
                    writeBytes(fd,response(q,Forward,integers({'B','b',0})));
                    writeBytes(fd,response(q,Snapshot,state()));
                    writeBytes(fd,response(q,Done,integers({0})));
                    continue;
                }
                if(type==Lookup) {
                    check(lookup && !lookupRejected && q.size()==28 &&
                          (u32(q.data()+20)==1 || u32(q.data()+20)==2 ||
                           (u32(q.data()+20)>=4 && u32(q.data()+20)<=7)),
                          "only the expected LOOKUP reaches rejection");
                    lookupRejected=true;
                    writeBytes(fd,response(q,Error,integers({rejectionCode})));
                    writeBytes(fd,response(q,Done,integers({rejectionCode})));
                    continue;
                }
                if(type==QueryPrediction) {
                    if(!prediction) {
                        writeBytes(fd,response(q,Error,integers({1})));
                        writeBytes(fd,response(q,Done,integers({1})));
                        continue;
                    }
                    check(prediction && q.size()==24 && u32(q.data()+20)==2,
                          "prediction query has fixed schema");
                    if(keyCount>1) {
                        writeBytes(fd,response(q,Error,integers({1})));
                        writeBytes(fd,response(q,Done,integers({1})));
                        continue;
                    }
                    writeBytes(fd,response(q,PredictionReply,predictionReply()));
                    writeBytes(fd,response(q,Snapshot,predictionSnapshot(true)));
                    writeBytes(fd,response(q,Done,integers({0})));
                    continue;
                }
                if(type==SelectPrediction) {
                    check(prediction && !selectRejected && q.size()==36,
                          "only the expected SELECT_PREDICTION reaches rejection");
                    selectRejected=true;
                    writeBytes(fd,response(q,Error,integers({rejectionCode})));
                    writeBytes(fd,response(q,Done,integers({rejectionCode})));
                    continue;
                }
                if(type==QueryDictionaryAvailability || type==AuxGet) {
                    writeBytes(fd,response(q,Error,integers({1})));
                    writeBytes(fd,response(q,Done,integers({1})));
                    continue;
                }
                check(type==State || type==Destroy,"unexpected input rejection request");
                if(type==Destroy) { writeBytes(fd,response(q,Done,integers({0}))); break; }
                writeBytes(fd,response(q,Snapshot,state()));
                writeBytes(fd,response(q,Done,integers({0})));
            }
            if(unexpected) check(keyCount==1,"unexpected rejection must not enqueue another KEY");
            else check(keyCount>=2,"post-rejection key must reach worker");
            if(lookup) check(lookupRejected,"LOOKUP rejection was not exercised");
            if(prediction) check(selectRejected,"prediction-selection rejection was not exercised");
        });
        setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
        setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
        setenv("FCITX_CONFIG_HOME",(mock.directory+"/config").c_str(),1);
        unsetenv("ATOK_FCITX_DETAIL_HELPER");
        {
            char arg0[]="atok-input-rejection",arg1[]="--disable=all";
            char *args[]={arg0,arg1}; optind=0;
            fcitx::Instance instance(2,args); instance.initialize();
            TestContext ic(instance.inputContextManager()); ic.focusIn();
            Engine engine(&instance);
            fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
            fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
            engine.activate(entry,activation);
            unsigned stage=0;
            auto timer=instance.eventLoop().addTimeEvent(
                CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+1000,0,
                [&](fcitx::EventSourceTime *t,uint64_t) {
                    if(!engine.busy()) {
                        if(stage==0) {
                            fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_a),false,100);
                            engine.keyEvent(entry,key);
                            check(key.accepted(),"initial input is accepted");
                            ++stage;
                        } else if(stage==1 && (lookup || prediction)) {
                            auto list=ic.inputPanel().candidateList();
                            if(list && !list->empty()) {
                                list->candidate(0).select(&ic);
                                ++stage;
                            } else if(prediction) {
                                // Prediction candidates arrive asynchronously after KEY DONE.
                                t->setNextInterval(1000); t->setOneShot(); return true;
                            } else throw std::runtime_error("LOOKUP fixture did not expose a candidate");
                        } else if(stage==1) {
                            if(lookup || prediction)
                                throw std::runtime_error("candidate-producing operation did not finish");
                            if(!unexpected) {
                                check(ic.commits.empty() && ic.forwards.empty(),
                                      "rejected operation has no commit or application fallback");
                                fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_b),false,101);
                                engine.keyEvent(entry,key);
                                check(key.accepted(),"ordinary input continues after allowed rejection");
                                stage=3;
                            } else {
                                check(!ic.inputPanel().candidateList(),
                                      "unexpected rejection invalidates candidate UI");
                                fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_b),false,101);
                                engine.keyEvent(entry,key);
                                check(!key.accepted(),"unexpected KEY rejection preserves fatal boundary");
                                check(ic.commits.empty() && ic.forwards.empty(),
                                      "unexpected rejection neither commits nor forwards to the application");
                                instance.eventLoop().exit();
                                t->setNextInterval(1000); t->setOneShot(); return true;
                            }
                        } else if(stage==2) {
                            if(!unexpected) {
                                check(ic.commits.empty() && ic.forwards.empty(),
                                      "rejected selection has no commit or application fallback");
                                fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_b),false,101);
                                engine.keyEvent(entry,key);
                                check(key.accepted(),"ordinary input continues after selection rejection");
                                stage=3;
                            } else {
                                check(!ic.inputPanel().candidateList(),
                                      "unexpected rejection invalidates candidate UI");
                                fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_b),false,101);
                                engine.keyEvent(entry,key);
                                check(!key.accepted(),"unexpected selection rejection preserves fatal boundary");
                                check(ic.commits.empty() && ic.forwards.empty(),
                                      "unexpected selection rejection neither commits nor forwards");
                                instance.eventLoop().exit();
                                t->setNextInterval(1000); t->setOneShot(); return true;
                            }
                        } else if(stage==3) {
                            check(ic.commits.empty(),"no fabricated commit on rejection");
                            check(ic.forwards.size()==1 &&
                                  ic.forwards[0].sym()==FcitxKey_b &&
                                  ic.releases==std::vector<bool>({false}),
                                  "next key forwarded exactly once with correct identity");
                            instance.eventLoop().exit();
                        }
                    }
                    t->setNextInterval(1000); t->setOneShot(); return true;
                });
            run(instance.eventLoop(),3000000);
        }
        mock.wait();
        return 0;
    } catch(const std::exception &e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
