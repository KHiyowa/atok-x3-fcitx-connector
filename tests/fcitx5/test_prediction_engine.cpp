#define main prediction_existing_client_main
#include "test_client.cpp"
#undef main

static Bytes predictionState(bool filled,bool second=false)
{
    auto b=integers({1,0,0,0,0,0,0,filled?1u:0u});
    auto t=filled?(second?text({'b'}):text({'a'})):text({}); b.insert(b.end(),t.begin(),t.end());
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
    const bool queryOverlap=mode=="--query-overlap" || mode=="--query-overlap-cancel";
    const bool cancelPending=mode=="--release-cancel" || mode=="--query-overlap-cancel";
    const bool releasePending=mode=="--release-pending" || cancelPending || queryOverlap;
    const bool invalid=mode=="--feedback" || mode=="--page" || mode=="--duplicate" || mode=="--nosnapshot" || mode=="--foreign-session";
    try {
        allowPredictionRequests=true;
        int overlapReady[2]={-1,-1},overlapResume[2]={-1,-1};
        if(queryOverlap) {
            check(pipe(overlapReady)==0 && pipe(overlapResume)==0,"overlap synchronization pipes");
            check(fcntl(overlapReady[0],F_SETFL,O_NONBLOCK)==0,"nonblocking overlap observation");
        }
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
            bool filled=false,selected=false,second=false;
            unsigned predictionQueries=0;
            for(;;) {
                unsigned char peek;
                if(recv(fd,&peek,1,MSG_PEEK)==0) break;
                auto r=readFrame(fd); auto type=u32(r.data()+8);
                if(type==Destroy || type==Stop) {
                    if(queryOverlap) check(predictionQueries==(cancelPending?1u:2u),"latest query arrives after stale reply; cancellation never queries again");
                    writeBytes(fd,response(r,Done,integers({0}))); break;
                }
                if(type==AuxGet) { writeBytes(fd,response(r,Error,integers({1}))); writeBytes(fd,response(r,Done,integers({1}))); continue; }
                if(type==Key) {
                    check(u32(r.data()+20)=='A' || u32(r.data()+20)=='B',"no conversion key before prediction");
                    second=u32(r.data()+20)=='B';
                    filled=!second || queryOverlap;
                } else if(type==23) {
                    ++predictionQueries;
                    if(queryOverlap) {
                        check(predictionQueries<=2 && (predictionQueries==1 || (!cancelPending && second)),"only latest input may be queried after overlap");
                        if(predictionQueries==1) {
                            check(write(overlapReady[1],"q",1)==1,"first query observed");
                            char resume;check(read(overlapResume[0],&resume,1)==1,"resume old reply after new press");
                        }
                    } else if(releasePending) check(!cancelPending && predictionQueries==1,
                        "only one current prediction query; none after deactivation");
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
                auto snapshot=predictionState(filled,second);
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
            auto key=[&](fcitx::KeySym sym) {
                fcitx::KeyEvent e(&ic,fcitx::Key(sym),false,123);
                engine.keyEvent(entry,e); check(e.accepted(),"prediction input accepted");
                if(releasePending) {
                    // Release is queued local work, not a second wire KEY.
                    // When the press finishes, draining that work must not
                    // discard prediction lookup for the latest input state.
                    fcitx::KeyEvent release(&ic,fcitx::Key(sym),true,124);
                    engine.keyEvent(entry,release);
                }
            };
            auto timer=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,0,
                [&](fcitx::EventSourceTime *t,uint64_t) {
                    if(queryOverlap && stage==1) {
                        char ready;
                        if(read(overlapReady[0],&ready,1)==1) {
                            key(FcitxKey_b);
                            if(cancelPending) { ic.focusOut(); engine.deactivate(entry,out); }
                            check(write(overlapResume[1],"r",1)==1,"release stale query response");
                            stage=5;
                        }
                    }
                    if(!engine.busy()) {
                        if(stage==0) {
                            key(FcitxKey_a); stage=1;
                            if(cancelPending && !queryOverlap) { ic.focusOut(); engine.deactivate(entry,out); }
                        }
                        else if(stage==1 || stage==5) {
                            auto list=ic.inputPanel().candidateList();
                            if(unsupported || invalid || cancelPending) { check(!list && ic.commits.empty(),"unsupported, cancelled or unauthenticated prediction must not be shown"); stage=3; }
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
        if(queryOverlap) for(int fd:{overlapReady[0],overlapReady[1],overlapResume[0],overlapResume[1]}) close(fd);
        std::cout<<"PASS prediction: pre-conversion display, LE commit, stale-click and compatibility guards\n";
        return 0;
    } catch(const std::exception &e) { std::cerr<<e.what()<<'\n'; return 1; }
}
