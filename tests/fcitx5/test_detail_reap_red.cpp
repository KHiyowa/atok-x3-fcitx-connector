#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <dirent.h>
#include <poll.h>
#include <string>
#include <thread>

#include "../../src/fcitx5/detail_bridge.cpp"

#include <cassert>

namespace {
int termAckFd=-1;

void termExit(int)
{
    const char ack='t';
    if (termAckFd>=0) {
        // The handler cannot recover from a failed ack; record the result so
        // glibc's warn_unused_result does not fail the -Werror build.
        const auto written=write(termAckFd,&ack,1);
        (void)written;
    }
    _exit(0);
}

// Live threads of this process, excluding the "." and ".." directory entries.
int threadCount()
{
    DIR *directory=opendir("/proc/self/task");
    if(!directory) return -1;
    int count=0;
    while(readdir(directory)) ++count;
    closedir(directory);
    return count-2;
}
int openPidfd(pid_t pid)
{
#if defined(SYS_pidfd_open)
    return static_cast<int>(syscall(SYS_pidfd_open,pid,0));
#else
    (void)pid;
    errno=ENOSYS;
    return -1;
#endif
}
pid_t spawnPausedChild()
{
    const pid_t child=fork();
    assert(child>=0);
    if(child==0) {
        signal(SIGTERM,SIG_IGN);
        for(;;) pause();
    }
    return child;
}
int runMultiple()
{
    const pid_t first=spawnPausedChild();
    const int firstPidfd=openPidfd(first);
    const pid_t second=spawnPausedChild();
    const int secondPidfd=openPidfd(second);
    if(firstPidfd<0 || secondPidfd<0) {
        if(firstPidfd>=0) close(firstPidfd);
        if(secondPidfd>=0) close(secondPidfd);
        (void)kill(first,SIGKILL);
        (void)kill(second,SIGKILL);
        int status=0;
        while(waitpid(first,&status,0)<0 && errno==EINTR) {}
        while(waitpid(second,&status,0)<0 && errno==EINTR) {}
        return 77;
    }

    fcitx::EventLoop loop;
    atok::ChildReclaimerSet reclaimers;
    reclaimers.add(loop,firstPidfd);
    reclaimers.add(loop,secondPidfd);
    const bool bothOwned=reclaimers.size()==2;

    bool firstReaped=false,secondReaped=false;
    auto watchdog=loop.addTimeEvent(CLOCK_MONOTONIC,
        fcitx::now(CLOCK_MONOTONIC)+5000000,0,
        [&](fcitx::EventSourceTime *,uint64_t) { loop.exit(); return false; });
    auto probe=loop.addTimeEvent(CLOCK_MONOTONIC,
        fcitx::now(CLOCK_MONOTONIC)+10000,0,
        [&](fcitx::EventSourceTime *event,uint64_t) {
            auto reaped=[&](pid_t child) {
                siginfo_t info{};
                const int result=waitid(P_PID,static_cast<id_t>(child),&info,
                                        WEXITED|WNOHANG|WNOWAIT);
                return result<0 && errno==ECHILD;
            };
            firstReaped=firstReaped||reaped(first);
            secondReaped=secondReaped||reaped(second);
            if(firstReaped && secondReaped) { loop.exit(); return false; }
            event->setNextInterval(10000); event->setOneShot(); return true;
        });
    loop.exec();
    probe.reset(); watchdog.reset();
    const bool bothReaped=firstReaped && secondReaped;
    if(!bothReaped) {
        (void)kill(first,SIGKILL);
        (void)kill(second,SIGKILL);
        int status=0;
        while(waitpid(first,&status,0)<0 && errno==EINTR) {}
        while(waitpid(second,&status,0)<0 && errno==EINTR) {}
    }
    assert(bothOwned && "disabling a second child must not overwrite its predecessor");
    assert(bothReaped && "both independently owned children must be reaped");
    return EXIT_SUCCESS;
}
}

int main(int argc,char **argv)
{
    const std::string mode=argc>1 ? argv[1] : "ignore";
    if(mode=="unavailable") {
        fcitx::EventLoop loop;
        atok::DetailBridge bridge(loop);
        assert(!atok::pidfdOperationsAvailable());
        assert(atok::safeExecutable("/usr/bin/gnutrue"));
        assert(!bridge.start("/usr/bin/gnutrue",""));
        assert(!bridge.enabled());
        int status=0;
        errno=0;
        assert(waitpid(-1,&status,WNOHANG)==-1 && errno==ECHILD);
        return EXIT_SUCCESS;
    }
    if(mode=="multiple") {
        if(!atok::pidfdOperationsAvailable()) return 77;
        return runMultiple();
    }
    if(mode!="normal" && mode!="term" && mode!="ignore" && mode!="abandon") return EXIT_FAILURE;
    if(!atok::pidfdOperationsAvailable()) return 77;

    int ready[2];
    int ackPipe[2];
    int sockets[2];
    assert(pipe(ready)==0);
    assert(pipe(ackPipe)==0);
    assert(socketpair(AF_UNIX,SOCK_STREAM,0,sockets)==0);
    const pid_t child=fork();
    assert(child>=0);
    if(child==0) {
        close(ready[0]);
        close(ackPipe[0]);
        close(sockets[0]);
        if(mode=="ignore"||mode=="abandon") signal(SIGTERM,SIG_IGN);
        if(mode=="term") {
            termAckFd=ackPipe[1];
            struct sigaction action{};
            action.sa_handler=termExit;
            sigemptyset(&action.sa_mask);
            assert(sigaction(SIGTERM,&action,nullptr)==0);
        }
        const char readyByte='r';
        if(write(ready[1],&readyByte,1)!=1) _exit(2);
        close(ready[1]);
        if(mode=="normal") {
            char input;
            ssize_t count;
            do {
                count=read(sockets[1],&input,1);
            } while(count<0 && errno==EINTR);
            if(count!=0) _exit(3);
            const char ack='n';
            if(write(ackPipe[1],&ack,1)!=1) _exit(4);
            _exit(0);
        }
        for(;;) pause();
    }
    close(ready[1]);
    close(ackPipe[1]);
    close(sockets[1]);
    close(sockets[0]); // Bridge teardown closes its endpoint, producing EOF.
    char readyByte=0;
    assert(read(ready[0],&readyByte,1)==1 && readyByte=='r');
    close(ready[0]);
    // This independent test pidfd remains usable even when the product-side
    // pidfd_open syscall is deliberately disabled by the test build.
    int cleanupPidfd=-1;
    cleanupPidfd=openPidfd(child);
    if(cleanupPidfd<0) {
        (void)kill(child,SIGKILL);
        int status=0;
        while(waitpid(child,&status,0)<0 && errno==EINTR) {}
        return 77;
    }

    // Reclamation is driven by the caller's event loop: no helper thread may
    // outlive the addon that started it.
    const int threadsBefore=threadCount();
    assert(threadsBefore>0);
    fcitx::EventLoop loop;
    auto reclaim=atok::reapLaterFd(loop,openPidfd(child));
    if(!reclaim) {
#if defined(SYS_pidfd_send_signal)
        (void)syscall(SYS_pidfd_send_signal,cleanupPidfd,SIGKILL,nullptr,0);
#endif
        int status=0;
        while(waitpid(child,&status,0)<0 && errno==EINTR) {}
        close(cleanupPidfd);
        return 77;
    }
    const int threadsAfter=threadCount();
    assert(threadsAfter<=threadsBefore &&
           "reapLater must reclaim on the event loop, not on a detached thread");

    if(mode=="abandon") {
        // The bridge is going away: stop observing, signal once, and never
        // block waiting for a child that may be stuck in uninterruptible I/O.
        reclaim.reset();
    }

    bool reaped=false,expectedExit=false,childObservedExited=false;
    const char expectedAck=mode=="normal"?'n':(mode=="term"?'t':'\0');
    auto ackWatch=loop.addIOEvent(ackPipe[0],{fcitx::IOEventFlag::In},
        [&](fcitx::EventSourceIO *,int fd,fcitx::IOEventFlags) {
            char ack=0;
            if(read(fd,&ack,1)==1 && ack==expectedAck) expectedExit=true;
            return true;
        });
    auto watchdog=loop.addTimeEvent(CLOCK_MONOTONIC,
        fcitx::now(CLOCK_MONOTONIC)+5000000,0,
        [&](fcitx::EventSourceTime *,uint64_t) { loop.exit(); return false; });
    auto probe=loop.addTimeEvent(CLOCK_MONOTONIC,
        fcitx::now(CLOCK_MONOTONIC)+10000,0,
        [&](fcitx::EventSourceTime *event,uint64_t) {
            // WNOWAIT observes the terminated child without stealing the wait
            // from the implementation. ECHILD proves the reclaimer reaped it.
            siginfo_t info{};
            const int result=waitid(P_PID,static_cast<id_t>(child),&info,
                                    WEXITED|WNOHANG|WNOWAIT);
            if(result<0 && errno==ECHILD) { reaped=true; loop.exit(); return false; }
            if(result==0 && info.si_pid==child) {
                childObservedExited=true;
                if(mode=="abandon") { loop.exit(); return false; }
            }
            event->setNextInterval(10000); event->setOneShot(); return true;
        });
    loop.exec();
    close(ackPipe[0]);
    ackWatch.reset(); watchdog.reset(); probe.reset();

    if(mode=="abandon") {
        // Abandoning must still end the child, and must not reap it here.
        assert(childObservedExited &&
               "abandoning a reclamation must still terminate the child");
        assert(!reaped &&
               "abandoning a reclamation must not block on waitpid");
    } else {
        if(mode!="ignore") assert(expectedExit &&
                                  "child must exit through the expected EOF/signal stage");
        assert(reaped && "reapLater must reap the child within five seconds");
    }

    if(!reaped) {
        // Timeout-only cleanup. Prefer the independently opened pidfd so a
        // concurrent reap cannot redirect SIGKILL to a reused numeric PID.
        bool needPidFallback=cleanupPidfd<0;
#if defined(SYS_pidfd_send_signal)
        if(cleanupPidfd>=0) {
            long sent;
            do {
                sent=syscall(SYS_pidfd_send_signal,cleanupPidfd,SIGKILL,nullptr,0);
            } while(sent<0 && errno==EINTR);
            needPidFallback=sent<0 && errno!=ESRCH;
        }
#else
        needPidFallback=true;
#endif
        if(needPidFallback) {
            siginfo_t info{};
            int observed;
            do {
                observed=waitid(P_PID,static_cast<id_t>(child),&info,
                                WEXITED|WNOHANG|WNOWAIT);
            } while(observed<0 && errno==EINTR);
            if(observed==0 && info.si_pid==0)
                (void)kill(child,SIGKILL);
        }
        int status=0;
        while(waitpid(child,&status,0)<0 && errno==EINTR) {}
    }
    if(cleanupPidfd>=0) close(cleanupPidfd);
    return EXIT_SUCCESS;
}
