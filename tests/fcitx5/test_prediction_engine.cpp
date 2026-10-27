#define main prediction_existing_client_main
#include "test_client.cpp"
#undef main

static Bytes predictionState(bool filled)
{
    auto b=integers({1,0,0,0,0,0,0,filled?1u:0u});
    auto t=filled?text({'a'}):text({}); b.insert(b.end(),t.begin(),t.end());
    put(b,filled?1:0); if(filled) put(b,2); return b;
}
static Bytes predictionPayload(bool shown=true)
{
    auto b=integers({1,0,42,shown?1u:0u});
    auto t=shown?text({'X'}):text({}); b.insert(b.end(),t.begin(),t.end()); return b;
}
int main(int argc,char **argv)
{
    const bool stale=argc>1 && std::string(argv[1])=="--stale";
    const bool unfocus=argc>1 && std::string(argv[1])=="--unfocus";
    const bool unsupported=argc>1 && std::string(argv[1])=="--unsupported";
    const std::string mode=argc>1?argv[1]:"";
    const bool invalid=mode=="--feedback" || mode=="--page" || mode=="--duplicate" || mode=="--nosnapshot" || mode=="--foreign-session";
    try {
        allowPredictionRequests=true;
        /* The decoder must recognize bounded, schema-checked optional replies. */
        auto q=encode({State,1,{}},11);
        auto good=decode(response(q,112,predictionPayload()));
        check(good.type==112,"prediction reply decoded");
        for(auto bad:{integers({2,0,42,0,0}),integers({1,0,0,1,1,0x0058}),
                      integers({1,0,42,2,0}),integers({1,0,42,0,1,0x0058})}) {
            bool rejected=false;
            try { (void)decode(response(q,112,bad)); } catch(const std::exception &) { rejected=true; }
            check(rejected,"invalid prediction payload accepted");
        }
        Mock mock([=](int fd) {
            bool filled=false,selected=false;
            for(;;) {
                unsigned char peek;
                if(recv(fd,&peek,1,MSG_PEEK)==0) break;
                auto r=readFrame(fd); auto type=u32(r.data()+8);
                if(type==Destroy || type==Stop) { writeBytes(fd,response(r,Done,integers({0}))); break; }
                if(type==AuxGet) { writeBytes(fd,response(r,Error,integers({1}))); writeBytes(fd,response(r,Done,integers({1}))); continue; }
                if(type==Key) {
                    check(u32(r.data()+20)=='A' || u32(r.data()+20)=='B',"no conversion key before prediction");
                    filled=u32(r.data()+20)=='A';
                } else if(type==23) {
                    check(r.size()==24 && u32(r.data()+20)==1,"query has fixed schema and no arbitrary data");
                    if(unsupported) {
                        writeBytes(fd,response(r,Error,integers({1})));
                        writeBytes(fd,response(r,Done,integers({1}))); continue;
                    }
                    if(mode=="--foreign-session") writeBytes(fd,responseSession(r,112,2,predictionPayload(filled)));
                    else {
                        writeBytes(fd,response(r,112,predictionPayload(filled)));
                        if(mode=="--duplicate") {
                            writeBytes(fd,response(r,112,predictionPayload(filled)));
                            writeBytes(fd,response(r,112,predictionPayload(filled)));
                        }
                    }
                } else if(type==24) {
                    check(!stale&&!unfocus&&!unsupported&&!invalid,"stale or unsupported prediction clicked");
                    check(!selected && r.size()==32 && u32(r.data()+20)==1 &&
                          u32(r.data()+24)==0 && u32(r.data()+28)==42,"fixed revision-only selection");
                    selected=true; filled=false; writeBytes(fd,response(r,Commit,text({'X'})));
                } else check(type==Create || type==Focus || type==State,"unexpected request");
                auto snapshot=predictionState(filled);
                if(type==23 && mode=="--feedback" && filled) snapshot.back()=1;
                if(type==23 && mode=="--page" && filled) snapshot[11]=1; // total changes, preedit/caret unchanged.
                if(type!=23 || mode!="--nosnapshot") writeBytes(fd,response(r,Snapshot,snapshot));
                writeBytes(fd,response(r,Done,integers({0})));
            }
        });
        setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
        unsetenv("ATOK_FCITX_DETAIL_HELPER");
        {
            char a0[]="atok-prediction-test",a1[]="--disable=all"; char *args[]={a0,a1}; optind=0;
            fcitx::Instance instance(2,args); instance.initialize();
            TestContext ic(instance.inputContextManager()); ic.focusIn(); Engine engine(&instance);
            fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
            fcitx::InputContextEvent in(&ic,fcitx::EventType::InputContextFocusIn),out(&ic,fcitx::EventType::InputContextFocusOut);
            engine.activate(entry,in);
            int stage=0;
            uint64_t retainUntil=0;
            auto key=[&](fcitx::KeySym sym) { fcitx::KeyEvent e(&ic,fcitx::Key(sym),false,123); engine.keyEvent(entry,e); check(e.accepted(),"prediction input accepted"); };
            auto timer=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,0,
                [&](fcitx::EventSourceTime *t,uint64_t) {
                    if(!engine.busy()) {
                        if(stage==0) { key(FcitxKey_a); stage=1; }
                        else if(stage==1) {
                            auto list=ic.inputPanel().candidateList();
                            if(unsupported || invalid) { check(!list && ic.commits.empty(),"unsupported or unauthenticated prediction must not be shown"); stage=3; }
                            else {
                                check(list && list->size()==1 && list->candidate(0).text().toString()=="X","Space-before single prediction shown");
                                check(list->cursorIndex()==-1,"prediction starts unselected");
                                check(list->label(0).empty(),"prediction must not advertise an unimplemented numeric shortcut");
                                check(ic.commits.empty(),"display never commits");
                                if(mode=="--heartbeat") { retainUntil=fcitx::now(CLOCK_MONOTONIC)+2300000; stage=4; }
                                else if(stale) { key(FcitxKey_b); list->candidate(0).select(&ic); }
                                else if(unfocus) { ic.focusOut(); engine.deactivate(entry,out); list->candidate(0).select(&ic); }
                                else { list->candidate(0).select(&ic); list->candidate(0).select(&ic); }
                                if(stage!=4) stage=2;
                            }
                        } else if(stage==4 && fcitx::now(CLOCK_MONOTONIC)>=retainUntil) {
                            auto list=ic.inputPanel().candidateList();
                            check(list && list->size()==1 && list->candidate(0).text().toString()=="X","unchanged heartbeat must retain prediction");
                            list->candidate(0).select(&ic); stage=2;
                        } else if(stage==2) {
                            check(ic.commits==(stale||unfocus?std::vector<std::string>{}:std::vector<std::string>{"X"}),"only current LE commit delivered once");
                            check(!ic.inputPanel().candidateList(),"prediction closed on boundary"); stage=3;
                        }
                        if(stage==3) instance.eventLoop().exit();
                    }
                    t->setNextInterval(5000); t->setOneShot(); return true;
                });
            run(instance.eventLoop(),mode=="--heartbeat"?5000000:2000000);
        }
        mock.wait();
        std::cout<<"PASS prediction: pre-conversion display, LE commit, stale-click and compatibility guards\n";
        return 0;
    } catch(const std::exception &e) { std::cerr<<e.what()<<'\n'; return 1; }
}
