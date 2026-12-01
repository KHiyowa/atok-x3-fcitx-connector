/* Real Engine/event-loop regression: two independent socket failures must
 * each recover, without replaying input or inheriting abandoned readbacks. */
#define main existing_client_test_main
#include "test_client.cpp"
#undef main

int main()
{
    try {
        autoCandidateKeyReadback=false;
        char directory[]="/tmp/opencode/atok-retry-XXXXXX";
        check(mkdtemp(directory),"retry directory");
        const std::string path=std::string(directory)+"/worker.sock";
        int listener=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0);
        check(listener>=0,"retry listener");
        sockaddr_un address{}; address.sun_family=AF_UNIX;
        std::strcpy(address.sun_path,path.c_str());
        check(bind(listener,reinterpret_cast<sockaddr *>(&address),sizeof address)==0,"retry bind");
        check(chmod(path.c_str(),0600)==0 && listen(listener,4)==0,"retry listen");
        const pid_t child=fork(); check(child>=0,"retry fork");
        if (!child) {
            alarm(12);
            try {
                for (unsigned generation=0;generation<3;++generation) {
                    int fd=accept(listener,nullptr,nullptr); check(fd>=0,"retry accept");
                    for (;;) {
                        unsigned char byte;
                        // The Engine destructor may close while its last frames
                        // sit unread, so a reset is a normal end of connection.
                        if (recv(fd,&byte,1,MSG_PEEK)<=0) break;
                        Bytes q;
                        try { q=readFrame(fd); }
                        catch (const std::exception &) { break; }
                        auto type=u32(q.data()+8);
                        if (type==AuxGet || type==QueryPrediction || type==QueryExplain) {
                            writeBytes(fd,response(q,Error,integers({1})));
                            writeBytes(fd,response(q,Done,integers({1})));
                        } else {
                            if (type==Key) {
                                check(generation==2,"no accepted input may be replayed after failure");
                                writeBytes(fd,response(q,Snapshot,state()));
                            }
                            writeBytes(fd,response(q,Done,integers({0})));
                        }
                    }
                    close(fd);
                }
                _exit(0);
            } catch (const std::exception &e) {
                std::cerr<<"retry mock: "<<e.what()<<'\n'; _exit(1);
            }
        }
        close(listener);
        setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
        setenv("ATOK_FCITX_SOCKET",path.c_str(),1);
        try {
            char arg0[]="atok-retry-test",arg1[]="--disable=all";
            char *args[]={arg0,arg1}; optind=0;
            fcitx::Instance instance(2,args); instance.initialize();
            TestContext ic(instance.inputContextManager()); ic.focusIn();
            Engine engine(&instance);
            fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
            fcitx::InputContextEvent event(&ic,fcitx::EventType::InputContextFocusIn);
            engine.activate(entry,event);
            unsigned stage=0;
            uint32_t oldSession=0;
            auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,
                fcitx::now(CLOCK_MONOTONIC)+5000,0,
                [&](fcitx::EventSourceTime *timer,uint64_t) {
                    if (!engine.busy() && EngineQuarantineTestAccess::createdForRetryTest(engine) &&
                        !EngineQuarantineTestAccess::failedForRetryTest(engine)) {
                        if (stage<2) {
                            check(EngineQuarantineTestAccess::session(engine)!=oldSession,
                                  "every recovery must create a fresh session");
                            if (stage)
                                check(!EngineQuarantineTestAccess::staleReadbacksForRetryTest(engine),
                                      "abandoned readbacks must not gate new input forever");
                            oldSession=EngineQuarantineTestAccess::session(engine);
                            EngineQuarantineTestAccess::primeStaleReadbacksForRetryTest(engine);
                            EngineQuarantineTestAccess::failWorkerForRetryTest(engine);
                            ++stage;
                        } else if (stage==2) {
                            check(!EngineQuarantineTestAccess::staleReadbacksForRetryTest(engine),
                                  "second recovery must also retire abandoned readbacks");
                            fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_a));
                            engine.keyEvent(entry,key);
                            check(key.accepted(),"input accepted after second recovery");
                            ++stage;
                        } else {
                            check(ic.inputPanel().clientPreedit().toString()=="あ😀",
                                  "post-recovery input reaches the new worker");
                            check(ic.commits.empty() && ic.forwards.empty(),"no synthetic input replay");
                            instance.eventLoop().exit();
                        }
                    }
                    timer->setNextInterval(5000); timer->setOneShot(); return true;
                });
            run(instance.eventLoop(),8000000);
        } catch (...) {
            kill(child,SIGKILL); waitpid(child,nullptr,0);
            unlink(path.c_str()); rmdir(directory); throw;
        }
        int status=0; check(waitpid(child,&status,0)==child,"retry mock reap");
        unlink(path.c_str()); rmdir(directory);
        check(WIFEXITED(status) && WEXITSTATUS(status)==0,"retry mock completed");
        std::cout<<"PASS consecutive worker failures and stale-readback retirement\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr<<e.what()<<'\n'; return 1;
    }
}
