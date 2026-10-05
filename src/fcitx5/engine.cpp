#include "engine.h"
#include "keymap.h"
#include <fcitx/inputpanel.h>
#include <fcitx/candidatelist.h>
#include <fcitx-utils/log.h>
#include <cstdlib>
#include <string_view>

namespace atok {
namespace {
using LookupCallback = std::function<void(uint32_t, uint32_t)>;
class LookupWord : public fcitx::CandidateWord {
public:
    LookupWord(const std::string &text, const std::string &comment, uint32_t ordinal, LookupCallback callback,
               fcitx::TrackableObjectReference<fcitx::InputContext> context)
        : CandidateWord(fcitx::Text(text)), ordinal_(ordinal), callback_(std::move(callback)), context_(context) {
        if (!comment.empty()) setComment(fcitx::Text(comment));
    }
    void select(fcitx::InputContext *ic) const override {
        if (ic && context_.get()==ic) callback_(1, ordinal_);
    }
private:
    uint32_t ordinal_;
    LookupCallback callback_;
    fcitx::TrackableObjectReference<fcitx::InputContext> context_;
};
// Only the LE's current page is cached. Never locally paginate or commit it.
class LookupList : public fcitx::CandidateList, public fcitx::PageableCandidateList {
public:
    LookupList(const SnapshotData &state, LookupCallback callback,
               fcitx::TrackableObjectReference<fcitx::InputContext> context)
        : cursor_(int(state.pageOrdinal)-1), previous_(state.pageStart>0),
          next_(state.pageStart+state.candidates.size()<state.total), callback_(std::move(callback)) {
        setPageable(this);
        for (size_t i=0; i<state.candidates.size(); ++i) {
            labels_.emplace_back(std::to_string(i+1));
            words_.push_back(std::make_unique<LookupWord>(state.candidates[i].utf8,state.comments[i].utf8,
                state.pageStart+i+1, callback_, context));
        }
    }
    const fcitx::Text &label(int i) const override { return labels_.at(i); }
    const fcitx::CandidateWord &candidate(int i) const override { return *words_.at(i); }
    int size() const override { return words_.size(); }
    int cursorIndex() const override { return cursor_; }
    fcitx::CandidateLayoutHint layoutHint() const override { return fcitx::CandidateLayoutHint::Vertical; }
    bool hasPrev() const override { return previous_; }
    bool hasNext() const override { return next_; }
    void prev() override { if (previous_) callback_(7, 0); }
    void next() override { if (next_) callback_(6, 0); }
    bool usedNextBefore() const override { return previous_; }
private:
    int cursor_;
    bool previous_, next_;
    LookupCallback callback_;
    std::vector<fcitx::Text> labels_;
    std::vector<std::unique_ptr<LookupWord>> words_;
};
}
Engine::Engine(fcitx::Instance *instance)
    : instance_(instance), client_(instance->eventLoop(),
        [this](const Request &q, const Reply &r) { reply(q, r); },
        [this](const std::string &reason) { failure(reason); }) {
    const char *inlinePreedit = std::getenv("ATOK_FCITX_INLINE_PREEDIT");
    inlinePreedit_ = inlinePreedit && std::string_view(inlinePreedit) == "1";
    const char *trace = std::getenv("ATOK_FCITX_TRACE_LIFECYCLE");
    traceLifecycle_ = trace && std::string_view(trace) == "1";
    FCITX_INFO() << "ATOK isolated prototype inline client preedit "
                 << (inlinePreedit_ ? "enabled" : "disabled");
    destroyWatcher_=instance_->watchEvent(fcitx::EventType::InputContextDestroyed,
        fcitx::EventWatcherPhase::PreInputMethod, [this](fcitx::Event &event) {
            destroyContext(static_cast<fcitx::InputContextEvent &>(event).inputContext());
        });
    heartbeat_=instance_->eventLoop().addTimeEvent(CLOCK_MONOTONIC, fcitx::now(CLOCK_MONOTONIC)+2000000, 0,
        [this](fcitx::EventSourceTime *timer, uint64_t) {
            if (created_ && session_ && client_.alive() && !client_.busy())
                client_.enqueue({State, session_, {}});
            timer->setNextInterval(2000000); timer->setOneShot(); return true;
        });
}
Engine::~Engine() { candidateLifetime_.reset(); client_.close(); }
void Engine::traceLifecycle(const char *name, fcitx::InputContext *ic, fcitx::EventType type) {
    if (!traceLifecycle_ || !ic) return;
    FCITX_INFO() << "ATOK lifecycle " << name << " event=" << static_cast<uint32_t>(type)
                 << " session=" << session_ << " tracked=" << (context_.get()==ic)
                 << " focus=" << ic->hasFocus() << " active=" << active_
                 << " busy=" << client_.busy() << " frontend=" << ic->frontendName()
                 << " clientUnfocusCommit=" << ic->capabilityFlags().test(fcitx::CapabilityFlag::ClientUnfocusCommit)
                 << " preeditBytes=" << ic->inputPanel().clientPreedit().toString().size();
}
void Engine::clearPanel() {
    ++candidateGeneration_; candidatesVisible_=false;
    if (auto *ic=context_.get()) {
        ic->inputPanel().reset(); ic->updatePreedit();
        ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
    }
}
void Engine::showCandidates(const SnapshotData &state) {
    ++candidateGeneration_;
    candidatesVisible_=state.visible && !state.candidates.empty();
    auto *ic=context_.get();
    if (!ic) return;
    if (!candidatesVisible_) {
        ic->inputPanel().setCandidateList(nullptr);
        return;
    }
    auto generation=candidateGeneration_;
    std::weak_ptr<int> lifetime=candidateLifetime_;
    ic->inputPanel().setCandidateList(std::make_unique<LookupList>(state,
        [this, lifetime, generation](uint32_t action, uint32_t ordinal) {
            if (lifetime.lock()) lookup(generation, action, ordinal);
        }, context_));
}
void Engine::lookup(uint64_t generation, uint32_t action, uint32_t ordinal) {
    auto *ic=context_.get();
    if (generation!=candidateGeneration_ || !candidatesVisible_ || !ic || !ic->hasFocus() ||
        !active_ || failed_ || !created_ || !session_ || !client_.alive() || client_.busy()) return;
    // Invalidate this page immediately: duplicate clicks must not queue commits.
    ++candidateGeneration_;
    client_.enqueue({Lookup, session_, integers({action, ordinal})});
}
void Engine::failure(const std::string &reason) {
    resetChecking_=false; resetEmpty_=false;
    resetCancel_=false; resetSawState_=false;
    failed_=true; active_=false; created_=false; keys_.clear(); clearPanel();
    FCITX_ERROR() << "ATOK isolated prototype disabled: " << reason;
}
void Engine::activate(const fcitx::InputMethodEntry &, fcitx::InputContextEvent &event) {
    traceLifecycle("activate",event.inputContext(),event.type());
    if (resetChecking_) { client_.abort("focus returned before reset completed"); return; }
    if (failed_) return;
    auto *ic=event.inputContext();
    if (session_ && context_.get()!=ic) {
        FCITX_WARN() << "ATOK prototype supports only one input context; second context passes through";
        return;
    }
    if (!session_) {
        const char *allow=std::getenv("ATOK_FCITX_ALLOW_ISOLATED");
        const char *path=std::getenv("ATOK_FCITX_SOCKET");
        if (!allow || std::string_view(allow)!="1" || !path) {
            FCITX_WARN() << "ATOK requires explicit isolated-worker opt-in and socket path"; return;
        }
        if (!nextSession_) { client_.abort("session IDs exhausted"); return; }
        context_=ic->watch(); session_=nextSession_++; created_=false;
        if (!client_.alive() && !client_.connect(path)) return;
        if (!client_.enqueue({Create, session_, {}})) return;
    }
    active_=true;
    client_.enqueue({Focus, session_, integers({1})});
}
void Engine::deactivate(const fcitx::InputMethodEntry &, fcitx::InputContextEvent &event) {
    traceLifecycle("deactivate",event.inputContext(),event.type());
    if (context_.get()!=event.inputContext() || !session_) return;
    active_=false; clearPanel();
    // Keep LE focused until the internal cancellation transaction completes.
    if (client_.alive() && !resetChecking_) client_.enqueue({Focus, session_, integers({0})});
}
void Engine::reset(const fcitx::InputMethodEntry &, fcitx::InputContextEvent &event) {
    traceLifecycle("reset",event.inputContext(),event.type());
    if (context_.get()!=event.inputContext() || !session_ || !client_.alive()) return;
    if (resetChecking_) return; // Duplicate reset shares the pending STATE barrier.
    if (!active_ || !created_ || client_.busy()) {
        client_.abort("frontend reset during pending operation is not implemented");
        return;
    }
    resetChecking_=true; resetEmpty_=false;
    resetCancel_=false; resetSawState_=false;
    clearPanel();
    client_.enqueue({State,session_,{}});
}
void Engine::destroyContext(fcitx::InputContext *ic) {
    traceLifecycle("destroy",ic,fcitx::EventType::InputContextDestroyed);
    if (context_.get()!=ic || !session_) return;
    active_=false; created_=false; clearPanel();
    auto old=session_; session_=0; context_.unwatch(); keys_.clear();
    if (client_.alive()) client_.enqueue({Destroy, old, {}});
}
void Engine::keyEvent(const fcitx::InputMethodEntry &, fcitx::KeyEvent &event) {
    if (!active_ || failed_ || context_.get()!=event.inputContext() || !client_.alive()) return;
    if (resetChecking_) { client_.abort("input before reset completed"); return; }
    auto raw=event.rawKey();
    if (!event.isRelease() && candidatesVisible_ &&
        !(raw.states() & ~fcitx::KeyStates(fcitx::KeyState::Repeat)) &&
        (raw.sym()==FcitxKey_Page_Up || raw.sym()==FcitxKey_Page_Down ||
         raw.sym()==FcitxKey_Up || raw.sym()==FcitxKey_Down)) {
        if (raw.sym()==FcitxKey_Up || raw.sym()==FcitxKey_Down) {
            lookup(candidateGeneration_,raw.sym()==FcitxKey_Down ? 4 : 5,0);
            event.filterAndAccept(); return;
        }
        auto list=event.inputContext()->inputPanel().candidateList();
        if (list && list->toPageable()) {
            if (raw.sym()==FcitxKey_Page_Up) list->toPageable()->prev();
            else list->toPageable()->next();
        }
        event.filterAndAccept(); return;
    }
    auto mapped=event.isRelease() ? std::nullopt : mapKey(event.rawKey());
    if (mapped) {
        ++candidateGeneration_;
        keys_.push_back({event.rawKey(), event.time(), *mapped, false});
        if (client_.enqueue({Key, session_, integers({(*mapped)[0], (*mapped)[1], (*mapped)[2]})}))
            event.filterAndAccept();
    } else {
        // Defer even passthrough/release keys behind pending commits. Do not retain KeyEvent.
        auto ref=context_; auto sid=session_; auto raw=event.rawKey();
        auto release=event.isRelease(); auto time=event.time();
        if (client_.enqueueLocal([this, ref, sid, raw, release, time] {
            auto *ic=ref.get();
            if (ic && sid==session_ && active_ && ic->hasFocus()) ic->forwardKey(raw, release, time);
        })) event.filterAndAccept();
    }
}
void Engine::reply(const Request &q, const Reply &r) {
    if (r.type==Done && r.code) { client_.abort("worker rejected request"); return; }
    if (!session_ || r.session!=session_) return; // A destroyed context must never receive late output.
    auto *ic=context_.get();
    if (resetChecking_ && (q.type==State || (resetCancel_ && q.type==Key))) {
        if (r.type==Snapshot) {
            resetSawState_=true;
            resetEmpty_=r.state.preedit.utf8.empty() && !r.state.visible;
            if (resetCancel_ && !resetEmpty_) {
                client_.abort("internal Escape did not clear LE composition");
                return;
            }
            return;
        }
        if (r.type==Done) {
            if (!resetSawState_) { client_.abort("reset transaction missing LE snapshot"); return; }
            if (!resetEmpty_) {
                resetCancel_=true; resetSawState_=false;
                client_.enqueue({Key,session_,integers({27,0xff1b,0})});
                return;
            }
            resetChecking_=false;
            clearPanel();
            if (!active_) client_.enqueue({Focus,session_,integers({0})});
            FCITX_INFO() << "ATOK reset confirmed empty LE state; connection retained; cancelled=" << resetCancel_;
            resetCancel_=false;
            return;
        }
        client_.abort("unexpected output during reset STATE validation");
        return;
    }
    if (r.type==Done) {
        if (q.type==Create) created_=true;
        if (q.type==Key && !keys_.empty()) keys_.pop_front();
        return;
    }
    if (r.type==Forward) {
        if (q.type!=Key || q.session!=session_ || keys_.empty() || keys_.front().forwarded ||
            keys_.front().wire!=r.key) {
            client_.abort("unexpected FORWARD; refusing guessed or duplicate key"); return;
        }
        auto &key=keys_.front(); key.forwarded=true;
        if (ic && active_ && ic->hasFocus()) ic->forwardKey(key.raw, false, key.time);
    } else if (r.type==Commit) {
        if (ic && active_ && ic->hasFocus()) ic->commitString(r.text.utf8);
    } else if (r.type==Snapshot && ic && active_ && ic->hasFocus() && r.state.focused) {
        fcitx::Text text;
        if (!r.state.preedit.utf8.empty()) {
            auto &state=r.state;
            for (size_t first=0;first<state.feedback.size();) {
                size_t end=first+1;
                while (end<state.feedback.size() && state.feedback[end]==state.feedback[first]) ++end;
                fcitx::TextFormatFlags flags(fcitx::TextFormatFlag::DontCommit);
                if (state.feedback[first]&1) flags|=fcitx::TextFormatFlag::HighLight;
                if (state.feedback[first]&2) flags|=fcitx::TextFormatFlag::Underline;
                text.append(state.preedit.utf8.substr(state.preedit.offsets[first],
                    state.preedit.offsets[end]-state.preedit.offsets[first]),flags);
                first=end;
            }
            text.setCursor(r.state.cursor);
        }
        if (inlinePreedit_) {
            ic->inputPanel().setPreedit(fcitx::Text());
            ic->inputPanel().setClientPreedit(text);
        } else {
            ic->inputPanel().setPreedit(text);
            ic->inputPanel().setClientPreedit(fcitx::Text());
        }
        showCandidates(r.state);
        ic->updatePreedit(); ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
    }
}
} // namespace atok
