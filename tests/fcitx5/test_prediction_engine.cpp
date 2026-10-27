#define main prediction_existing_client_main
#include "test_client.cpp"
#undef main

static Bytes predictionState(bool filled,bool second=false)
{
    auto b=integers({1,0,0,0,0,0,0,filled?1u:0u});
    auto t=filled?(second?text({'b'}):text({'a'})):text({}); b.insert(b.end(),t.begin(),t.end());
    put(b,filled?1:0); if(filled) put(b,2); return b;
}
/* Schema 2: schema, revHi, revLo, visible, count, cursor, hasCorrect,
   labelFlags, label0, label1, texts[count]. */
static Bytes predictionPayload(bool shown=true,unsigned count=1)
{
    auto b=integers({2,0,42,shown?1u:0u,shown?count:0u,0,0,shown?3u:0u});
    auto l0=shown?text({'L'}):text({});
    auto l1=shown?text({'C'}):text({});
    b.insert(b.end(),l0.begin(),l0.end()); b.insert(b.end(),l1.begin(),l1.end());
    for(unsigned i=0;i<(shown?count:0u);i++) {
        auto t=text({uint16_t('X'+i)}); b.insert(b.end(),t.begin(),t.end());
    }
    return b;
}
static Bytes predPayloadWith(uint32_t schema,uint32_t visible,uint32_t count,
    uint32_t cursor,uint32_t correct,uint32_t flags,const Bytes &labels,const Bytes &texts)
{
    auto b=integers({schema,0,42,visible,count,cursor,correct,flags});
    b.insert(b.end(),labels.begin(),labels.end()); b.insert(b.end(),texts.begin(),texts.end());
    return b;
}
int main(int argc,char **argv)
{
    const bool stale=argc>1 && std::string(argv[1])=="--stale";
    const bool unfocus=argc>1 && std::string(argv[1])=="--unfocus";
    const bool unsupported=argc>1 && std::string(argv[1])=="--unsupported";
    const bool multi=argc>1 && std::string(argv[1])=="--multi";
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
        /* The decoder must recognize the bounded, schema-2 optional reply and
           reject the retired schema 1 plus every malformed schema-2 form. */
        auto q=encode({State,1,{}},11);
        auto good=decode(response(q,112,predictionPayload(true,2)));
        check(good.type==112 && good.prediction.visible && good.prediction.count==2 &&
              good.prediction.candidates.size()==2 &&
              good.prediction.candidates[0].utf8=="X" && good.prediction.candidates[1].utf8=="Y" &&
              good.prediction.labelFlags==3 && good.prediction.label0.utf8=="L" &&
              good.prediction.label1.utf8=="C" && good.prediction.cursor==0 &&
              good.prediction.hasCorrect==0,"schema-2 multi prediction decoded");
        auto hidden=decode(response(q,112,predictionPayload(false)));
        check(hidden.prediction.visible==false && hidden.prediction.count==0 &&
              hidden.prediction.candidates.empty() && hidden.prediction.labelFlags==0,
              "schema-2 hidden prediction decoded");
        std::vector<Bytes> bad;
        // Retired schema 1 single-text form.
        {
            auto b=integers({1,0,42,1}); auto t=text({'X'}); b.insert(b.end(),t.begin(),t.end()); bad.push_back(b);
        }
        bad.push_back(predPayloadWith(2,1,0,0,0,0,text({}),text({})));
        bad.push_back(predPayloadWith(2,1,9,0,0,0,text({}),text({})));
        bad.push_back(predPayloadWith(2,1,1,2,0,0,text({}),text({'X'})));
        bad.push_back(predPayloadWith(2,1,1,0,2,0,text({}),text({'X'})));
        bad.push_back(predPayloadWith(2,1,1,0,0,4,text({}),text({'X'})));
        // A label is present in the text but its presence flag is clear.
        bad.push_back(predPayloadWith(2,1,1,0,0,0,text({'L'}),text({'X'})));
        // Hidden replies must not smuggle a candidate or label.
        bad.push_back(predPayloadWith(2,0,1,0,0,0,text({}),text({})));
        bad.push_back(predPayloadWith(2,0,0,0,0,1,text({}),text({})));
        // Empty and unpaired-surrogate candidate texts are invalid.
        bad.push_back(predPayloadWith(2,1,1,0,0,0,text({}),text({})));
        bad.push_back(predPayloadWith(2,1,1,0,0,0,text({}),text({0xd800})));
        for(const auto &payload:bad) {
            bool rejected=false;
            try { (void)decode(response(q,112,payload)); } catch(const std::exception &) { rejected=true; }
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
                    // `multi` always advertises the two-candidate set so the
                    // FE click can prove the 1-based ordinal -> 0-based index
                    // conversion below.
                    auto payload=predictionPayload(filled,multi?2:1);
                    if(mode=="--foreign-session") writeBytes(fd,responseSession(r,112,2,payload));
                    else {
                        writeBytes(fd,response(r,112,payload));
                        if(mode=="--duplicate") {
                            writeBytes(fd,response(r,112,payload));
                            writeBytes(fd,response(r,112,payload));
                        }
                    }
                } else if(type==24) {
                    check(!stale&&!unfocus&&!unsupported&&!invalid,"stale or unsupported prediction clicked");
                    const uint32_t want=multi?1u:0u;
                    check(!selected && r.size()==36 && u32(r.data()+20)==2 &&
                          u32(r.data()+24)==0 && u32(r.data()+28)==42 &&
                          u32(r.data()+32)==want,"schema-2 selection carries the 0-based index");
                    selected=true; filled=false; writeBytes(fd,response(r,Commit,text({uint16_t('X'+want)})));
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
                                check(list && list->size()==(multi?2:1),"prediction candidate set shown");
                                check(list->candidate(0).text().toString()=="X","first prediction candidate");
                                if(multi) check(list->candidate(1).text().toString()=="Y","second prediction candidate");
                                check(list->cursorIndex()==-1,"prediction starts unselected");
                                for(int i=0;i<list->size();++i)
                                    check(list->label(i).empty(),"prediction must not advertise an unimplemented numeric shortcut");
                                check(ic.commits.empty(),"display never commits");
                                if(mode=="--heartbeat") { retainUntil=fcitx::now(CLOCK_MONOTONIC)+2300000; stage=4; }
                                else if(stale) { key(FcitxKey_b); list->candidate(0).select(&ic); }
                                else if(unfocus) { ic.focusOut(); engine.deactivate(entry,out); list->candidate(0).select(&ic); }
                                else if(multi) { list->candidate(1).select(&ic); list->candidate(1).select(&ic); }
                                else { list->candidate(0).select(&ic); list->candidate(0).select(&ic); }
                                if(stage!=4) stage=2;
                            }
                        } else if(stage==4 && fcitx::now(CLOCK_MONOTONIC)>=retainUntil) {
                            auto list=ic.inputPanel().candidateList();
                            check(list && list->size()==1 && list->candidate(0).text().toString()=="X","unchanged heartbeat must retain prediction");
                            list->candidate(0).select(&ic); stage=2;
                        } else if(stage==2) {
                            check(ic.commits==(stale||unfocus?std::vector<std::string>{}:
                                  std::vector<std::string>{multi?"Y":"X"}),"only current LE commit delivered once");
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
