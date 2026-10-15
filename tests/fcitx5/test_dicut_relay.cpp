// Headless relay fixture: the real AuxService and AsyncClient classes, without Engine.
#include "async_client.h"
#include "aux_service.h"
#include <fcitx-utils/event.h>
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <algorithm>
#include <vector>

using namespace atok;

static std::string jsonString(const std::string &value) {
    std::ostringstream out;
    out << '"';
    for (unsigned char c : value) {
        switch (c) {
        case '"': out << "\\\""; break;
        case '\\': out << "\\\\"; break;
        case '\b': out << "\\b"; break;
        case '\f': out << "\\f"; break;
        case '\n': out << "\\n"; break;
        case '\r': out << "\\r"; break;
        case '\t': out << "\\t"; break;
        default: if (c < 0x20) out << "\\u00" << "0123456789abcdef"[c >> 4] << "0123456789abcdef"[c & 15]; else out << c;
        }
    }
    out << '"';
    return out.str();
}

int main(int argc, char **argv) {
    if (argc < 3 || argc > 12 || (argc != 3 && argc < 6)) {
        std::cerr << "usage: test_dicut_relay WORKER_SOCKET AUX_SOCKET [ROMAJI BASELINE_JSON READY_FILE [POST_TRIGGER_FILE POST_JSON [--hold-open]]]\n";
        return 2;
    }
    try {
        fcitx::EventLoop loop;
        bool failed = false;
        constexpr uint32_t normalSession = 100;
        uint32_t nextSession = 101;
        std::vector<Request> normalSteps;
        size_t normalStep = 0;
        bool normalWaiting = false;
        std::vector<SnapshotData> normalStates;
        bool postMode = argc >= 8 && std::string(argv[6]).rfind("--", 0) != 0, baselineDone = false, postStarted = false;
        bool postFocusPending = false;
        bool postCompleted = false, holdOpen = postMode && argc >= 9 && std::string(argv[8]) == "--hold-open";
        bool heartbeatWaiting = false;
        size_t guiPending = 0;
        std::string triggerPath, postPath, romaji;
        std::vector<Request> postSteps;
        size_t postStep = 0;
        std::vector<SnapshotData> postStates;
        std::vector<std::string> commits;
        std::vector<std::string> normalCommits;
        std::vector<SnapshotData> postEvidenceStates;
        std::vector<std::vector<std::string>> postEvidenceCommits;
        std::string baselinePath, readyPath;
        std::string normalFinalize = "cancel";
        bool normalKeepFocus = false;
        AuxService *servicePtr = nullptr;
        AsyncClient client(loop,
            [&](const Request &request, const Reply &reply) {
                    if (request.internal && request.type == State && request.session == normalSession) {
                    if (reply.type == Error) { failed = true; loop.exit(); return; }
                    if (reply.type == Done) heartbeatWaiting = false;
                    return;
                }
                if (request.session == normalSession && !request.auxTag) {
                    if ((reply.type == Snapshot || reply.type == Commit || reply.type == Forward) &&
                        reply.session != normalSession) {
                        std::cerr << "DICUT_RELAY event=ignore_other_owner request_session=" << normalSession
                                  << " reply_session=" << reply.session << " type=" << reply.type << '\n';
                        return;
                    }
                    if (reply.type == Commit) {
                        if (postStarted) commits.push_back(reply.text.utf8);
                        else if (!baselineDone && normalFinalize == "commit" && reply.session == normalSession)
                            normalCommits.push_back(reply.text.utf8);
                        return;
                    }
                    if (reply.type == Snapshot) {
                        if (postStarted) postStates.push_back(reply.state);
                        else normalStates.push_back(reply.state);
                        return;
                    }
                    if (reply.type == Error) {
                        std::cerr << "DICUT_RELAY event=normal_error code=" << reply.code << '\n';
                        failed = true; loop.exit(); return;
                    }
                    if (postStarted && reply.type == Done) {
                        if (postFocusPending) {
                            postFocusPending = false;
                            postStep = 0;
                            if (!client.enqueue(postSteps.front())) { failed = true; loop.exit(); }
                            return;
                        }
                        if (postStep >= postSteps.size()) { failed = true; loop.exit(); return; }
                        postEvidenceStates.push_back(postStates.empty() ? SnapshotData{} : postStates.back());
                        postEvidenceCommits.push_back(commits);
                        if (++postStep < postSteps.size()) {
                            postStates.clear(); commits.clear();
                            if (!client.enqueue(postSteps[postStep])) { failed = true; loop.exit(); }
                            return;
                        }
                        const std::string temporaryPath = postPath + ".tmp";
                        std::ofstream evidence(temporaryPath, std::ios::out | std::ios::trunc);
                        if (!evidence) throw std::runtime_error("cannot write post-conversion evidence");
                        evidence << "{\"session\":" << normalSession
                                 << ",\"source\":\"LE_IMM_COMMIT\",\"snapshot_offset_units\":{\"caret\":\"utf8_bytes\",\"feedback\":\"utf16_code_units\"},\"steps\":[";
                        for (size_t i=0; i<postSteps.size(); ++i) {
                            if (i) evidence << ',';
                            const auto &p=postSteps[i].payload;
                            uint32_t code=u32(p.data()), ch=u32(p.data()+4);
                            uint32_t modifiers=u32(p.data()+8);
                            const auto &s = postEvidenceStates[i];
                            evidence << "{\"step_index\":" << i << ",\"key_code\":" << code
                                     << ",\"key_char\":" << ch << ",\"modifiers\":" << modifiers
                                     << ",\"snapshot\":{\"preedit\":" << jsonString(s.preedit.utf8) << ",\"feedback\":[";
                            for(size_t j=0;j<s.feedback.size();++j){if(j)evidence<<',';evidence<<s.feedback[j];}
                            evidence << "],\"caret\":" << s.cursor << ",\"candidates\":[";
                            for(size_t j=0;j<s.candidates.size();++j){if(j)evidence<<',';evidence<<jsonString(s.candidates[j].utf8);}
                            evidence << "]},\"commits\":[";
                            for(size_t j=0;j<postEvidenceCommits[i].size();++j){if(j)evidence<<',';evidence<<jsonString(postEvidenceCommits[i][j]);}
                            evidence << "]}";
                        }
                        evidence << "]}\n"; evidence.close();
                        if (!evidence || std::rename(temporaryPath.c_str(), postPath.c_str()) != 0)
                            throw std::runtime_error("cannot publish post-conversion evidence atomically");
                        std::cerr << "DICUT_RELAY event=post_conversion_ready session=" << normalSession << '\n';
                        postCompleted = true;
                        if (!holdOpen) loop.exit();
                        return;
                    }
                    if (reply.type != Done || !normalWaiting || normalStep >= normalSteps.size()) {
                        std::cerr << "DICUT_RELAY event=normal_unexpected type=" << reply.type << '\n';
                        failed = true; loop.exit(); return;
                    }
                    normalWaiting = false;
                    ++normalStep;
                    if (normalStep < normalSteps.size()) {
                        normalWaiting = client.enqueue(normalSteps[normalStep]);
                        if (!normalWaiting) { failed = true; loop.exit(); }
                        return;
                    }
                    if (!baselinePath.empty()) {
                        std::ofstream evidence(baselinePath, std::ios::out | std::ios::trunc);
                        if (!evidence) throw std::runtime_error("cannot write normal baseline evidence");
                        evidence << "{\"session\":" << normalSession << ",\"states\":[";
                        for (size_t i = 0; i < normalStates.size(); ++i) {
                            const auto &s = normalStates[i];
                            if (i) evidence << ',';
                            evidence << "{\"preedit\":" << jsonString(s.preedit.utf8)
                                      << ",\"caret\":" << s.cursor << ",\"feedback\":[";
                            for (size_t j = 0; j < s.feedback.size(); ++j) {
                                if (j) evidence << ',';
                                evidence << s.feedback[j];
                            }
                            evidence << "],\"candidates\":[";
                            for (size_t j = 0; j < s.candidates.size(); ++j) {
                                if (j) evidence << ',';
                             evidence << jsonString(s.candidates[j].utf8);
                            }
                            evidence << "]}";
                        }
                        const SnapshotData &last = normalStates.empty() ? SnapshotData{} : normalStates.back();
                        if (!last.preedit.utf8.empty()) throw std::runtime_error("normal baseline ended with nonempty preedit");
                        evidence << "],\"cancelled_preedit\":" << jsonString(last.preedit.utf8)
                                 << ",\"finalize\":" << jsonString(normalFinalize)
                                 << ",\"focused_at_gui_start\":" << (normalKeepFocus ? "true" : "false")
                                 << ",\"commits\":[";
                        for (size_t i=0;i<normalCommits.size();++i) { if(i)evidence<<','; evidence<<jsonString(normalCommits[i]); }
                        evidence << "],\"commit_source\":" << jsonString(normalCommits.empty() ? "" : "LE_IMM_COMMIT") << "}\n";
                        evidence.close();
                        std::ofstream ready(readyPath); ready << "ready\n";
                    baselineDone = true;
                    std::cerr << "DICUT_RELAY event=normal_baseline_ready session=" << normalSession << '\n';
                    }
                    return;
                }
                // Engine consumes lifecycle snapshots before AuxService routing.
                if (reply.type == Snapshot) return;
                bool routed = servicePtr && servicePtr->onReply(request, reply);
                if (routed && reply.type == Done && request.auxTag && guiPending) --guiPending;
                if (!routed) {
                    std::cerr << "DICUT_RELAY event=unrouted worker_request=" << reply.request
                              << " worker_session=" << reply.session << " type=" << reply.type << '\n';
                    failed = true;
                    loop.exit();
                }
            },
            [&](const std::string &reason) {
                std::cerr << "DICUT_RELAY event=worker_failure reason=" << reason << '\n';
                failed = true;
                loop.exit();
            });
        AuxService service(loop,
             [&](Request request) {
                 bool gui = request.auxTag != 0;
                 if (gui) ++guiPending;
                 bool accepted = client.enqueue(std::move(request));
                 if (gui && !accepted) --guiPending;
                 return accepted;
             },
            [] { return std::optional<AuxService::Binding>{}; },
            [&] { return nextSession++; },
            [&](uint64_t tag) { return client.cancelQueuedAux(tag); },
            false, {}, false, true);
        servicePtr = &service;

        if (!client.connect(argv[1])) throw std::runtime_error("connect real worker failed");
        if (!service.start(argv[2])) throw std::runtime_error("start real AuxService failed");
        if (argc >= 6) {
            baselinePath = argv[4]; readyPath = argv[5];
            romaji = argv[3];
            normalSteps.push_back(Request{Create, normalSession, {}});
            normalSteps.push_back(Request{Focus, normalSession, integers({1})});
            for (char c : std::string(argv[3])) {
                if (c < 'a' || c > 'z') throw std::runtime_error("ROMAJI must be lowercase ASCII");
                normalSteps.push_back(Request{Key, normalSession,
                    integers({static_cast<uint32_t>(c - 'a' + 'A'), static_cast<uint32_t>(c), 0})});
            }
            int optionStart = postMode ? (holdOpen ? 9 : 8) : 6;
            for (int i=optionStart;i<argc;++i) {
                const std::string option(argv[i]);
                if (option == "--normal-finalize=cancel") normalFinalize = "cancel";
                else if (option == "--normal-finalize=commit") normalFinalize = "commit";
                else if (option == "--normal-keep-focus") normalKeepFocus = true;
                else throw std::runtime_error("unknown relay option: " + option);
            }
            if (normalFinalize == "commit") {
                normalSteps.push_back(Request{Key, normalSession, integers({32, 32, 0})});
                normalSteps.push_back(Request{Key, normalSession, integers({10, 10, 0})});
            } else {
                normalSteps.push_back(Request{Key, normalSession, integers({32, 32, 0})});
                normalSteps.push_back(Request{Key, normalSession, integers({32, 32, 0})});
                normalSteps.push_back(Request{Key, normalSession, integers({27, 0xff1b, 0})});
            }
            if (!normalKeepFocus) normalSteps.push_back(Request{Focus, normalSession, integers({0})});
            normalWaiting = client.enqueue(normalSteps.front());
            if (!normalWaiting) throw std::runtime_error("enqueue normal baseline failed");
            if (postMode) {
                triggerPath=argv[6]; postPath=argv[7];
                for(char c:romaji) postSteps.push_back(Request{Key,normalSession,integers({static_cast<uint32_t>(c-'a'+'A'),static_cast<uint32_t>(c),0})});
                postSteps.push_back(Request{Key,normalSession,integers({32,32,0})});
                postSteps.push_back(Request{Key,normalSession,integers({0x27,0xff53,1})});
                postSteps.push_back(Request{Key,normalSession,integers({0x25,0xff51,1})});
                postSteps.push_back(Request{Key,normalSession,integers({10,10,0})});
            }
        }
        std::cerr << "DICUT_RELAY event=ready aux_socket=" << argv[2]
                  << " worker_socket=" << argv[1]
                  << " implementation=AuxService+AsyncClient engine=false\n";
        auto timeout = loop.addTimeEvent(CLOCK_MONOTONIC, fcitx::now(CLOCK_MONOTONIC) + 180000000, 0,
            [](fcitx::EventSourceTime *, uint64_t) -> bool {
                std::cerr << "DICUT_RELAY event=timeout\n";
                throw std::runtime_error("relay lifetime timeout");
            });
        (void)timeout;
        decltype(timeout) postTriggerTimer;
        decltype(timeout) heartbeatTimer;
        if (postMode) {
            postTriggerTimer = loop.addTimeEvent(CLOCK_MONOTONIC, fcitx::now(CLOCK_MONOTONIC) + 100000, 0,
                [&](fcitx::EventSourceTime *timer, uint64_t) -> bool {
                    if (baselineDone && !postStarted && std::ifstream(triggerPath).good()) {
                        std::cerr << "DICUT_RELAY event=post_trigger session=" << normalSession << '\n';
                        postStarted=true; postFocusPending=true; postStep=0; postStates.clear(); commits.clear(); postEvidenceStates.clear(); postEvidenceCommits.clear();
                        if (!client.enqueue(Request{Focus, normalSession, integers({1})})) { failed=true; loop.exit(); }
                    }
                    timer->setNextInterval(100000); timer->setOneShot(); return true;
                });
            heartbeatTimer = loop.addTimeEvent(CLOCK_MONOTONIC, fcitx::now(CLOCK_MONOTONIC) + 2000000, 0,
                [&](fcitx::EventSourceTime *timer, uint64_t) -> bool {
                    if (baselineDone && (!postStarted || postCompleted) && !normalWaiting && !guiPending && !heartbeatWaiting) {
                        Request state{State, normalSession, {}};
                        state.internal = true;
                        heartbeatWaiting = client.enqueue(std::move(state));
                        if (heartbeatWaiting) std::cerr << "DICUT_RELAY event=heartbeat session=" << normalSession << '\n';
                        if (!heartbeatWaiting) { failed = true; loop.exit(); }
                    }
                    timer->setNextInterval(2000000); timer->setOneShot(); return true;
                });
        }
        if (!loop.exec()) throw std::runtime_error("relay event loop failed");
        service.close();
        client.close();
        return failed ? 1 : 0;
    } catch (const std::exception &error) {
        std::cerr << "DICUT_RELAY event=fatal reason=" << error.what() << '\n';
        return 1;
    }
}
