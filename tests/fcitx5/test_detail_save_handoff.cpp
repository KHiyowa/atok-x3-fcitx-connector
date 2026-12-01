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
    const bool handoffSave=argc>1&&std::string(argv[1])=="--handoff-during-save";
    try {
        struct PipePair {
            int fd[2]{-1,-1};
            ~PipePair(){for(int &value:fd)if(value>=0)close(value);}
        } saveReady,finishGate;
        check(pipe2(saveReady.fd,O_CLOEXEC|O_NONBLOCK)==0 &&
              pipe2(finishGate.fd,O_CLOEXEC)==0,"save handoff synchronization pipes");
        Mock mock([earlyKey,probeFailure,dictionaryToggle,disabledStaleDictionary,handoffSave](int fd) {
            bool shown=false;std::u16string display=u"する",delay=u"する";
            uint32_t actionSequence=0;
            bool dictionaryEnabled=true;
            bool cachedDictionaryEnabled=true;
            bool readbackOwed=false;
            unsigned saves=0;
            bool focusBarrier=false;
            bool finishDone=false;
            for(;;) {
                unsigned char first[4];auto n=recv(fd,first,4,MSG_PEEK);
                if(n==0)break;
                if(n<0&&errno==EINTR)continue;
                check(n>0,"save fixture receive");
                auto q=readFrame(fd);auto type=u32(q.data()+8),sid=u32(q.data()+16);
                uint32_t windowActionKind=0;
                if(handoffSave && type==Focus && sid==1) {
                    if(u32(q.data()+20)==0) focusBarrier=true;
                    else if(focusBarrier) check(finishDone,"handoff must not overtake Finish");
                }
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
                    if(command==0x0420000a)finishDone=true;
                } else if(type==AuxGet) {
                    auto values=texts();check(values.size()>=2,"getter text shape");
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
        char executable[4096];auto length=readlink("/proc/self/exe",executable,sizeof(executable)-1);
        check(length>0,"save helper executable");executable[length]=0;
        setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
        setenv("ATOK_AUX_SOCKET",auxPath.c_str(),1);setenv("ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE","1",1);
        setenv("ATOK_FCITX_DETAIL_HELPER",executable,1);setenv("ATOK_SAVE_DETAIL_CAPTURE",capture.c_str(),1);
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
            TestContext other(instance.inputContextManager());
            Engine engine(&instance);fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
            auto activate=[&]{fcitx::InputContextEvent e(&ic,fcitx::EventType::InputContextFocusIn);engine.activate(entry,e);};
            activate();
            auto key=[&](fcitx::KeySym sym){fcitx::KeyEvent e(handoffSave?&other:&ic,fcitx::Key(sym));engine.keyEvent(entry,e);check(e.accepted(),"save-transition key accepted");};
            unsigned cycle=0,stage=0;pid_t child=-1;uint64_t since=0;size_t captureStart=0;
            auto timer=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,0,
                [&](fcitx::EventSourceTime *event,uint64_t now) {
                    if(stage==0&&!engine.busy()) {
                        if(cycle==(handoffSave?1u:3u)){instance.eventLoop().exit();return true;}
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
                                if(handoffSave) {
                                    const char ready='r';
                                    check(write(saveReady.fd[1],&ready,1)==1,"GUI save ready");
                                    char proceed=0;
                                    check(read(finishGate.fd[0],&proceed,1)==1,"GUI waits for focus barrier");
                                }
                                request(NativeAuxSave,integers({4,4,0,4,0,0x0420000a,0}));
                                if(lateDestroy)usleep(200000);
                                request(Destroy);close(fd);_exit(0);
                            }catch(const std::exception &e){std::cerr<<e.what()<<'\n';_exit(2);}
                        }
                        stage=1;since=now;
                    } else if(stage==1) {
                        if(handoffSave && !other.hasFocus()) {
                            char ready=0;
                            if(read(saveReady.fd[0],&ready,1)==1) {
                                ic.focusOut();
                                fcitx::InputContextEvent out(&ic,fcitx::EventType::InputContextFocusOut);
                                engine.deactivate(entry,out);
                                other.focusIn();
                                fcitx::InputContextEvent in(&other,fcitx::EventType::InputContextFocusIn);
                                engine.activate(entry,in);
                                stage=10;
                            }
                            event->setTime(now+5000);event->setOneShot();return true;
                        }
                        int status=0;auto result=waitpid(child,&status,WNOHANG);
                        if(result==child) {
                            check(WIFEXITED(status)&&WEXITSTATUS(status)==0,"GUI save/reopen succeeded");
                            if(inactive)activate();
                            if(earlyKey){captureStart=std::filesystem::file_size(capture);key(FcitxKey_a);stage=3;}
                            else stage=2;
                            since=now;
                        } else check(now-since<9000000,"GUI save must not stall");
                    } else if(stage==10&&!engine.busy()) {
                        const char proceed='g';
                        check(write(finishGate.fd[1],&proceed,1)==1,"release Finish after Focus(0) DONE");
                        stage=1;
                    } else if(stage==2&&!engine.busy()) {
                        if(handoffSave) {
                            key(FcitxKey_Return);
                            stage=11;since=now;
                            event->setTime(now+5000);event->setOneShot();return true;
                        }
                        captureStart=std::filesystem::file_size(capture);key(FcitxKey_a);stage=3;since=now;
                    } else if(stage==11&&!engine.busy()) {
                        check(ic.commits.empty(),"old context must not receive handoff commit");
                        check(other.commits==std::vector<std::string>{"a"},"saved handoff resumes without another activation");
                        ++cycle;stage=0;
                    } else if(stage==3&&now-since>1800000&&!engine.busy()) {
                        check(ic.inputPanel().candidateList()!=nullptr,"saved mode keeps candidate list");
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
                    }
                    event->setTime(now+5000);event->setOneShot();return true;
                });
            run(instance.eventLoop(),23000000);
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
