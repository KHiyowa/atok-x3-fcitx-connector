/* Exercise saves through the real AuxService, not isolated getter fixtures. */
#define main existing_client_test_main
#include "test_client.cpp"
#undef main

static void saveText(Bytes &out,const std::u16string &s) {
    put(out,s.size());for(auto c:s){out.push_back(c>>8);out.push_back(c);}
}
static Bytes saveState(bool shown,bool dictionaryEnabled=true,uint32_t actionKind=0,uint32_t sequence=0) {
    auto b=integers({1,shown?1u:0u,shown?1u:0u,shown?1u:0u,
        shown?1u:0u,shown?1u:0u,0,shown?1u:0u});
    saveText(b,shown?u"a":u"");if(shown)saveText(b,u"a");
    put(b,shown?1:0);if(shown){put(b,0);saveText(b,u"ordinary-short-comment");}
    put(b,3);put(b,shown?1:0);if(shown)put(b,dictionaryEnabled?3:1);
    put(b,actionKind?1:0);
    if(actionKind){put(b,0);put(b,sequence);put(b,2);put(b,actionKind);put(b,1);saveText(b,u"electronic:0");}
    return b;
}
int main(int argc,char **argv) {
    if(const char *capture=std::getenv("ATOK_SAVE_DETAIL_CAPTURE")) {
        int out=open(capture,O_WRONLY|O_APPEND|O_CLOEXEC);if(out<0)return 2;
        char buffer[8192];ssize_t n;
        while((n=read(STDIN_FILENO,buffer,sizeof(buffer)))>0)
            if(write(out,buffer,n)!=n)return 3;
        close(out);return 0;
    }
    const bool inactive=argc>1&&std::string(argv[1])=="--inactive";
    const bool earlyKey=argc>1&&std::string(argv[1])=="--early-key";
    const bool probeFailure=argc>1&&std::string(argv[1])=="--probe-failure";
    const bool lateDestroy=argc>1&&std::string(argv[1])=="--late-destroy";
    const bool disabledStaleDictionary=argc>1&&std::string(argv[1])=="--disabled-stale-dictionary";
    const bool dictionaryToggle=disabledStaleDictionary||(argc>1&&std::string(argv[1])=="--dictionary-toggle");
    const bool candidateAlphabet=argc>1&&std::string(argv[1])=="--candidate-key-alphabet";
    const bool candidateInvalid=argc>1&&std::string(argv[1])=="--candidate-key-invalid";
    const bool candidateError=argc>1&&std::string(argv[1])=="--candidate-key-error";
    const bool candidateMalformed=argc>1&&std::string(argv[1])=="--candidate-key-malformed";
    const bool overlap=argc>1&&std::string(argv[1])=="--overlapped-native-finish";
    const bool staleMode=argc>1&&std::string(argv[1])=="--stale-mode-done";
    autoCandidateKeyReadback=!(candidateAlphabet||candidateInvalid||candidateError||candidateMalformed);
    try {
        struct PipePair {
            int fd[2]{-1,-1};
            ~PipePair(){for(int &value:fd)if(value>=0)close(value);}
        } saveReady,finishGate,overlapGate,modeSeen,queryHeld,queryRelease;
        check(pipe2(saveReady.fd,O_CLOEXEC|O_NONBLOCK)==0 &&
              pipe2(finishGate.fd,O_CLOEXEC)==0 &&
              pipe2(overlapGate.fd,O_CLOEXEC)==0 &&
              pipe2(modeSeen.fd,O_CLOEXEC|O_NONBLOCK)==0 &&
              pipe2(queryHeld.fd,O_CLOEXEC)==0 &&
              pipe2(queryRelease.fd,O_CLOEXEC)==0,"save synchronization pipes");
        Mock mock([earlyKey,probeFailure,dictionaryToggle,disabledStaleDictionary,candidateAlphabet,candidateInvalid,candidateError,candidateMalformed,
                   overlap,staleMode,&overlapGate,&modeSeen,&queryHeld,&queryRelease](int fd) {
            bool shown=false;std::u16string display=u"する",delay=u"する";
            uint32_t actionSequence=0;
            bool dictionaryEnabled=true;
            bool cachedDictionaryEnabled=true;
            bool readbackOwed=false;
            unsigned saves=0;
            unsigned overlapFinishes=0;
            bool overlapHeld=false;
            unsigned staleModeQueries=0;
            for(;;) {
                unsigned char first[4];auto n=recv(fd,first,4,MSG_PEEK);
                if(n==0)break;
                if(n<0&&errno==EINTR)continue;
                if(n<0&&errno==ECONNRESET&&(overlap||staleMode))break;
                check(n>0,"save fixture receive");
                auto q=readFrame(fd);auto type=u32(q.data()+8),sid=u32(q.data()+16);
                uint32_t windowActionKind=0;
                auto texts=[&]() {
                    size_t off=32+4*u32(q.data()+24);std::vector<std::u16string> out;
                    while(off<q.size()) {
                        auto count=u32(q.data()+off);off+=4;std::u16string s;
                        for(uint32_t i=0;i<count;++i){s.push_back(char16_t(q[off])<<8|q[off+1]);off+=2;}
                        out.push_back(s);
                    }return out;
                };
                if(type==NativeAuxSave) {
                    auto command=u32(q.data()+40),token=u32(q.data()+44);
                    if(overlap && command==0x04200008 && !overlapHeld) {
                        overlapHeld=true;char marker=0;
                        check(read(overlapGate.fd[0],&marker,1)==1,"overlap dispatch barrier");
                    }
                    if(overlap && command==0x0420000b)++overlapFinishes;
                    if(command==0x0420000a){readbackOwed=true;++saves;}
                    if(command==0x04200004) {
                        auto values=texts();check(values.size()==3,"save key shape");
                        if(values[0]==u"辞書引き") {
                            check(values[1]==u"検索","dictionary search save key");
                            dictionaryEnabled=values[2]==u"する";
                        } else if(values[1]==u"同音語用例の表示")display=values[2];
                        else {check(values[1]==u"同音語用例の遅延表示","save delay key");delay=values[2];}
                    }
                    writeBytes(fd,response(q,AuxReply,integers({4,6,0,6,0,command+0x100000,token,1,0})));
                } else if(type==AuxGet) {
                    auto values=texts();check(values.size()>=2,"getter text shape");
                    if(overlap && sid==1 && overlapFinishes==2 && values.size()==2 &&
                       values[1]==u"漢字入力モード") {
                        const char marker='m';
                        check(write(modeSeen.fd[1],&marker,1)==1,"record post-save mode query");
                    }
                    if(staleMode && sid==1 && values.size()==2 && values[1]==u"漢字入力モード") {
                        // The first query belongs to the initial activation. The
                        // second one is queued by the first save's Finish DONE; the
                        // fixture holds it until the frontend has switched focus on
                        // the same input context, so its DONE is answered in a new
                        // epoch while a newer query is already pending.
                        if(++staleModeQueries==2) {
                            const char marker='q';
                            check(write(queryHeld.fd[1],&marker,1)==1,"record held mode query");
                            char release=0;
                            check(read(queryRelease.fd[0],&release,1)==1,"release held mode query");
                        } else if(staleModeQueries>2) {
                            const char marker='m';
                            check(write(modeSeen.fd[1],&marker,1)==1,"record post-switch mode query");
                        }
                    }
                    if(values.size()==2&&values[1]==u"候補選択キー") {
                        check(u32(q.data()+40)==0x04200003&&u32(q.data()+24)==5&&
                              u32(q.data()+28)==2&&u32(q.data()+48)==1,
                              "candidate-key query uses the fixed single-key read-only shape");
                        if(candidateError&&saves) {
                            writeBytes(fd,response(q,Error,integers({3})));
                            writeBytes(fd,response(q,Done,integers({3})));continue;
                        }
                        if(candidateMalformed) {
                            auto malformed=response(q,AuxReply,integers({}));
                            malformed[7]=2; // invalid version, but matching type/request/session
                            writeBytes(fd,malformed);
                            if(type!=Destroy)writeBytes(fd,responseSession(q,Snapshot,1,saveState(shown,dictionaryEnabled)));
                            writeBytes(fd,response(q,Done,integers({0})));continue;
                        }
                        auto aux=integers({4,7,3,7,3,0x04300003,u32(q.data()+44),1,0,1});
                        saveText(aux,u"入力・変換");saveText(aux,u"候補選択キー");
                        const bool alphabet=candidateAlphabet||((candidateInvalid||candidateError)&&!saves);
                        saveText(aux,candidateInvalid&&saves?u"英字X":alphabet?u"英字":u"数字");
                        writeBytes(fd,response(q,AuxReply,aux));
                        if(type!=Destroy)writeBytes(fd,responseSession(q,Snapshot,1,saveState(shown,dictionaryEnabled)));
                        writeBytes(fd,response(q,Done,integers({0})));continue;
                    }
                    if(values.size()==2&&values[1]==u"入力文字種") {
                        auto aux=integers({4,7,3,7,3,0x04300003,u32(q.data()+44),1,0,1});
                        saveText(aux,u"入力・変換");saveText(aux,u"入力文字種");saveText(aux,u"ひらがな");
                        writeBytes(fd,response(q,AuxReply,aux));
                        if(type!=Destroy)writeBytes(fd,responseSession(q,Snapshot,1,saveState(shown,dictionaryEnabled)));
                        writeBytes(fd,response(q,Done,integers({0})));continue;
                    }
                    auto count=values.size()==3?5u:3u;
                    if(count==5) {
                        readbackOwed=false;
                        if(earlyKey&&saves)usleep(200000);
                        if(probeFailure&&saves) {
                            writeBytes(fd,response(q,Error,integers({3})));
                            writeBytes(fd,response(q,Done,integers({3})));continue;
                        }
                    }
                    auto aux=integers({4,7,count,7,count,0x04300003,u32(q.data()+44),1,0,count==5?2u:1u});
                    saveText(aux,u"入力・変換");saveText(aux,values[1]);
                    if(count==3)saveText(aux,u"Ｒ漢");
                    else {saveText(aux,display);saveText(aux,values[2]);saveText(aux,delay);}
                    writeBytes(fd,response(q,AuxReply,aux));
                } else if(type==Key) {
                    if(earlyKey)check(!readbackOwed,"input must not overtake post-save setting readback");
                    auto code=u32(q.data()+20);shown=code!=10;
                    if(shown&&(code==0xff57u||code==0x23u))windowActionKind=1;
                    if(code==10){Bytes commit;saveText(commit,u"a");writeBytes(fd,response(q,Commit,commit));}
                } else if(type==GetDetail) {
                    auto body=integers({2,1,1});saveText(body,u"a");saveText(body,u"");
                    saveText(body,u"save-transition-body");put(body,1);saveText(body,u"a");saveText(body,u"save-transition-body");
                    writeBytes(fd,response(q,DetailReply,body));
                } else if(type==QueryDictionaryAvailability) {
                    // Real LE keeps the previous availability until type20,
                    // even after search=off was saved while input was idle.
                    cachedDictionaryEnabled=dictionaryEnabled;
                } else if(type==QueryDictionaries) {
                    if(dictionaryToggle&&!dictionaryEnabled) {
                        writeBytes(fd,response(q,Error,integers({5})));
                        writeBytes(fd,responseSession(q,Snapshot,1,saveState(shown,false)));
                        writeBytes(fd,response(q,Done,integers({5})));continue;
                    }
                    auto body=integers({2,1});saveText(body,u"a");put(body,dictionaryToggle?1:0);
                    if(dictionaryToggle) {
                        saveText(body,u"electronic:0");saveText(body,u"Dictionary");
                        saveText(body,u"saved-dictionary-body");put(body,0);
                    }
                    writeBytes(fd,response(q,108,body));
                }
                if(type!=Destroy) {
                    writeBytes(fd,responseSession(q,Snapshot,1,saveState(shown,
                        disabledStaleDictionary?cachedDictionaryEnabled:dictionaryEnabled,
                        windowActionKind,windowActionKind?++actionSequence:0)));
                    if(sid!=1)writeBytes(fd,responseSession(q,Snapshot,sid,saveState(false)));
                }
                writeBytes(fd,response(q,Done,integers({0})));
            }
        },25u);
        const auto capture=mock.directory+"/capture",auxPath=mock.directory+"/aux.sock";
        {std::ofstream out(capture);}
        const std::string executable=privateTestHelper();
        check(!executable.empty(),"create private save helper");
        setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
        setenv("ATOK_AUX_SOCKET",auxPath.c_str(),1);setenv("ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE","1",1);
        setenv("ATOK_FCITX_DETAIL_HELPER",executable.c_str(),1);setenv("ATOK_SAVE_DETAIL_CAPTURE",capture.c_str(),1);
        setenv("ATOK_FCITX_TRACE_DETAIL","1",1);
        const auto tracePath=mock.directory+"/engine-diagnostics.log";
        struct TraceCapture {
            int saved;
            explicit TraceCapture(const std::string &path):saved(dup(STDERR_FILENO)) {
                int fd=open(path.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
                check(saved>=0&&fd>=0,"diagnostic capture open");
                check(dup2(fd,STDERR_FILENO)>=0,"diagnostic capture redirect");close(fd);
            }
            ~TraceCapture(){dup2(saved,STDERR_FILENO);close(saved);}
        } traceCapture(tracePath);
        {
            char arg0[]="atok-save-test",arg1[]="--disable=all";char *args[]={arg0,arg1};optind=0;
            fcitx::Instance instance(2,args);instance.initialize();TestContext ic(instance.inputContextManager());ic.focusIn();
            Engine engine(&instance);fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
            auto activate=[&]{fcitx::InputContextEvent e(&ic,fcitx::EventType::InputContextFocusIn);engine.activate(entry,e);};
            activate();
            auto key=[&](fcitx::KeySym sym){fcitx::KeyEvent e(&ic,fcitx::Key(sym));engine.keyEvent(entry,e);check(e.accepted(),"save-transition key accepted");};
            unsigned cycle=0,stage=0,overlapModes=0,staleModes=0;
            bool overlapGuiOk=false,overlapKeyAccepted=false,staleGuiOk=false,staleKeyAccepted=false;
            pid_t child=-1;uint64_t since=0;size_t captureStart=0;
            auto timer=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,0,
                [&](fcitx::EventSourceTime *event,uint64_t now) {
                    if(stage==0&&!engine.busy()) {
                        if(cycle==3){instance.eventLoop().exit();return true;}
                        if(inactive){fcitx::InputContextEvent e(&ic,fcitx::EventType::InputContextFocusOut);engine.deactivate(entry,e);}
                        child=fork();check(child>=0,"save GUI fork");
                        if(child==0) {
                            try {
                                alarm(8);int fd=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0);
                                sockaddr_un address{};address.sun_family=AF_UNIX;std::strcpy(address.sun_path,auxPath.c_str());
                                check(connect(fd,reinterpret_cast<sockaddr *>(&address),sizeof(address))==0,"save GUI connect");
                                uint32_t id=0;
                                auto request=[&](uint32_t type,const Bytes &payload=Bytes{}) {
                                    writeBytes(fd,encode({type,1,payload},++id));
                                    for(;;){auto r=decode(readFrame(fd));check(r.type!=Error,"save GUI request failed");if(r.type==Done){check(!r.code,"save GUI DONE failed");break;}}
                                };
                                request(Create);
                                if(overlap) {
                                    auto save=integers({4,4,2,4,2,0x04200008,17});
                                    saveText(save,u"入力・変換");saveText(save,u"同音語用例の表示");
                                    auto finish=integers({4,4,1,4,1,0x0420000b,0});
                                    saveText(finish,u"同音語用例の表示");
                                    for(const auto &payload:{save,finish,save,finish})
                                        writeBytes(fd,encode({NativeAuxSave,1,payload},++id));
                                    const auto barrier=++id;
                                    writeBytes(fd,encode({Focus,1,integers({1})},barrier));
                                    for(;;) {
                                        auto r=decode(readFrame(fd));
                                        check(r.type!=Error,"overlap dispatch rejected");
                                        if(r.type==Done&&r.request==barrier){check(!r.code,"overlap barrier failed");break;}
                                    }
                                    const char marker='g';
                                    check(write(overlapGate.fd[1],&marker,1)==1,"release overlap saves");
                                    unsigned completed=0;
                                    while(completed<4) {
                                        auto r=decode(readFrame(fd));check(r.type!=Error,"overlap save failed");
                                        if(r.type==Done){check(!r.code,"overlap save Done failed");++completed;}
                                    }
                                    request(Destroy);close(fd);_exit(0);
                                }
                                if(staleMode) {
                                    auto save=integers({4,4,2,4,2,0x04200008,17});
                                    saveText(save,u"入力・変換");saveText(save,u"同音語用例の表示");
                                    auto finish=integers({4,4,1,4,1,0x0420000b,0});
                                    saveText(finish,u"同音語用例の表示");
                                    // First pair: its Finish DONE queues the mode
                                    // readback that the fixture then holds open.
                                    writeBytes(fd,encode({NativeAuxSave,1,save},++id));
                                    writeBytes(fd,encode({NativeAuxSave,1,finish},++id));
                                    char held=0;
                                    check(read(queryHeld.fd[0],&held,1)==1,
                                        "GUI waits for the held mode readback");
                                    // Second pair queues behind that held query.
                                    writeBytes(fd,encode({NativeAuxSave,1,save},++id));
                                    writeBytes(fd,encode({NativeAuxSave,1,finish},++id));
                                    const char ready='r';
                                    check(write(saveReady.fd[1],&ready,1)==1,
                                        "GUI queued the second save pair");
                                    char proceed=0;
                                    check(read(finishGate.fd[0],&proceed,1)==1,
                                        "GUI waits for the focus switch");
                                    unsigned completed=0;
                                    while(completed<4) {
                                        auto r=decode(readFrame(fd));
                                        check(r.type!=Error,"stale epoch save rejected");
                                        if(r.type==Done){check(!r.code,"stale epoch save Done failed");++completed;}
                                    }
                                    request(Destroy);close(fd);_exit(0);
                                }
                                for(auto name:{u"同音語用例の表示",u"同音語用例の遅延表示"}) {
                                    auto b=integers({4,5,3,5,3,0x04200004,17,1});saveText(b,u"入力・変換");saveText(b,name);
                                    saveText(b,name==std::u16string(u"同音語用例の表示")&&
                                        (cycle!=1||(dictionaryToggle&&!disabledStaleDictionary))?u"する":u"しない");
                                    request(NativeAuxSave,b);
                                }
                                if(dictionaryToggle) {
                                    auto b=integers({4,5,3,5,3,0x04200004,18,1});
                                    saveText(b,u"辞書引き");saveText(b,u"検索");
                                    saveText(b,cycle==1?u"しない":u"する");request(NativeAuxSave,b);
                                }
                                request(NativeAuxSave,integers({4,4,0,4,0,0x0420000a,0}));
                                if(lateDestroy)usleep(200000);
                                request(Destroy);close(fd);_exit(0);
                            }catch(const std::exception &e){std::cerr<<e.what()<<'\n';_exit(2);}
                        }
                        stage=1;since=now;
                    } else if(stage==1) {
                        if(staleMode) {
                            // The GUI has queued the second save pair behind the held
                            // readback. Give the AUX relay one loop pass to enqueue it
                            // before the frontend switches focus.
                            char ready=0;
                            if(read(saveReady.fd[0],&ready,1)==1) {
                                stage=13;since=now;
                                event->setTime(now+30000);event->setOneShot();return true;
                            }
                        }
                        int status=0;auto result=waitpid(child,&status,WNOHANG);
                        if(result==child) {
                            if(overlap||staleMode) {
                                // The final assertions below report the cause, so a
                                // failed GUI child must not abort the timer first.
                                if(staleMode)staleGuiOk=WIFEXITED(status)&&WEXITSTATUS(status)==0;
                                else overlapGuiOk=WIFEXITED(status)&&WEXITSTATUS(status)==0;
                                stage=12;since=now;
                                event->setTime(now+5000);event->setOneShot();return true;
                            }
                            check(WIFEXITED(status)&&WEXITSTATUS(status)==0,"GUI save/reopen succeeded");
                            if(inactive)activate();
                            if(earlyKey){captureStart=std::filesystem::file_size(capture);key(FcitxKey_a);stage=3;}
                            else stage=2;
                            since=now;
                        } else check(now-since<9000000,"GUI save must not stall");
                    } else if(stage==2&&!engine.busy()) {
                        captureStart=std::filesystem::file_size(capture);key(FcitxKey_a);stage=3;since=now;
                    } else if(stage==3&&now-since>1800000&&!engine.busy()) {
                        check(ic.inputPanel().candidateList()!=nullptr,"saved mode keeps candidate list");
                        if(candidateAlphabet)check(ic.inputPanel().candidateList()->label(0).toString()=="A",
                            "Finish readback refreshes the visible ordinary candidate label");
                        if(candidateInvalid||candidateError||candidateMalformed) {
                            const auto expected=(candidateInvalid||candidateError) ? "A" : "1";
                            check(ic.inputPanel().candidateList()->label(0).toString()==expected,
                                  "failed readback preserves the known policy; malformed initial readback keeps numeric default");
                        }
                        check(ic.inputPanel().candidateList()->candidate(0).comment().toString()==
                            (disabledStaleDictionary&&cycle==1 ? "ordinary-short-comment" :
                             dictionaryToggle&&cycle==1 ? "ordinary-short-comment ▶" :
                             cycle==1&&!probeFailure ? "ordinary-short-comment ＞" : "ordinary-short-comment ▶＞"),
                            "disabled mode hides only homonym marker; dictionary metadata remains independent");
                        std::ifstream input(capture,std::ios::binary);std::string bytes((std::istreambuf_iterator<char>(input)),{});
                        check(bytes.find("save-transition-body",captureStart)==std::string::npos,"saved manual/disabled mode must not auto-display");
                        if((cycle!=1||(dictionaryToggle&&!disabledStaleDictionary))&&!probeFailure){key(FcitxKey_End);stage=4;since=now;}
                        else {key(FcitxKey_Return);++cycle;stage=0;}
                    } else if(stage==4) {
                        std::ifstream input(capture,std::ios::binary);std::string bytes((std::istreambuf_iterator<char>(input)),{});
                        if(bytes.find("save-transition-body",captureStart)!=std::string::npos){
                            if(dictionaryToggle)check(
                                (bytes.find("saved-dictionary-body",captureStart)!=std::string::npos)==(cycle!=1),
                                "search ON/OFF/ON must restore/remove dictionary tabs without losing homonyms");
                            key(FcitxKey_Return);++cycle;stage=0;
                        }
                        else check(now-since<1500000,"manual End must work after save/reenable");
                    } else if(stage==12) {
                        char marker;
                        while(read(modeSeen.fd[0],&marker,1)==1) {
                            if(staleMode)++staleModes;else ++overlapModes;
                        }
                        if(now-since>1500000) {
                            fcitx::KeyEvent e(&ic,fcitx::Key(FcitxKey_a));
                            try { engine.keyEvent(entry,e);
                                if(staleMode)staleKeyAccepted=e.accepted();else overlapKeyAccepted=e.accepted();
                            }
                            catch(const std::exception &) {}
                            instance.eventLoop().exit();return true;
                        }
                    } else if(stage==13) {
                        // Focus-out then focus-in on the same input context while the
                        // previous epoch's readback is still unanswered. The new
                        // activation queues its own readback, and the held DONE then
                        // arrives before the second Finish completion.
                        ic.focusOut();
                        fcitx::InputContextEvent out(&ic,fcitx::EventType::InputContextFocusOut);
                        engine.deactivate(entry,out);
                        ic.focusIn();
                        activate();
                        const char release='q';
                        check(write(queryRelease.fd[1],&release,1)==1,"release the held mode readback");
                        const char proceed='g';
                        check(write(finishGate.fd[1],&proceed,1)==1,
                              "release the queued saves after the focus switch");
                        stage=1;since=now;
                    }
                    event->setTime(now+5000);event->setOneShot();return true;
                });
            run(instance.eventLoop(),23000000);
            if(overlap) {
                char marker;
                while(read(modeSeen.fd[0],&marker,1)==1)++overlapModes;
                std::ifstream input(tracePath);
                std::string diagnostic((std::istreambuf_iterator<char>(input)),{});
                check(diagnostic.find("duplicate input mode AUX reply")==std::string::npos,
                      "overlapped saves must not abort on duplicate input mode reply");
                check(overlapModes==1,"overlapped saves must issue one post-save mode query");
                check(overlapGuiOk,"overlapped native saves must not disable the save GUI");
                check(overlapKeyAccepted,"input remains available after overlapped saves");
            }
            if(staleMode) {
                char marker;
                while(read(modeSeen.fd[0],&marker,1)==1)++staleModes;
                std::ifstream input(tracePath);
                std::string diagnostic((std::istreambuf_iterator<char>(input)),{});
                const bool duplicateSeen=diagnostic.find("duplicate input mode AUX reply")!=std::string::npos;
                // The fixture is only meaningful if the second Finish completed
                // after the focus switch. Assert that interleaving explicitly so a
                // future change cannot turn this into a trivially passing test.
                bool saveAfterSwitch=false;
                {
                    std::istringstream lines(diagnostic);std::string line;
                    while(std::getline(lines,line))
                        if(line.find("component=settings event=save_callback")!=std::string::npos&&
                           line.find("epoch=2 ")!=std::string::npos)saveAfterSwitch=true;
                }
                std::cout<<"STALE_MODE_DIAG mode_queries="<<staleModes<<" gui_ok="<<staleGuiOk
                         <<" key_accepted="<<staleKeyAccepted<<" duplicate_reply="<<duplicateSeen<<std::endl;
                check(saveAfterSwitch,"the second save Finish must complete after the focus switch");
                if(std::getenv("ATOK_STALE_MODE_DUMP")) {
                    std::istringstream lines(diagnostic);std::string line;
                    while(std::getline(lines,line))
                        if(line.find("component=settings")!=std::string::npos||
                           line.find("lifecycle")!=std::string::npos)std::cout<<line<<'\n';
                }
                check(staleModes==1,
                      "a focus switch during a save must leave one post-save mode query");
                check(!duplicateSeen,
                      "a stale epoch readback DONE must not release the current readback");
                check(staleGuiOk,"the save GUI must survive a focus switch during a save");
                check(staleKeyAccepted,"input remains available after the stale epoch readback");
            }
        }
        mock.wait();
        std::ifstream traceInput(tracePath);
        std::string diagnostics((std::istreambuf_iterator<char>(traceInput)),{});
        for(const char *event:{"save_callback","refresh","probe_queued","probe_done","query_queued","query_done"})
            check(diagnostics.find(std::string("component=settings event=")+event)!=std::string::npos,
                "settings save/probe/readback must emit content-private diagnostic events");
        bool completedStateSeen=false;
        std::istringstream traceLines(diagnostics);std::string line;
        while(std::getline(traceLines,line)) {
            if(line.find("component=settings event=query_done reason=ok")==std::string::npos)continue;
            check(line.find("request=0 ")==std::string::npos,
                "completed settings diagnostics must identify the actual request");
            check(line.find("settings_pending=0 ")!=std::string::npos&&
                  line.find("settings_attempted=1 ")!=std::string::npos&&
                  line.find("detail_ready=1 ")!=std::string::npos,
                "query_done must describe the completed readback state, not its previous pending state");
            completedStateSeen=true;
        }
        check(completedStateSeen,"successful readback completion diagnostics required");
        return 0;
    } catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}
}
