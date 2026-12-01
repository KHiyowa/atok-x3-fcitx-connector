#include "engine.h"
#include "engine_internal_helpers.h"
#include <algorithm>
#include <cstdio>

namespace atok {
using namespace detail_internal;

void Engine::refreshCandidateKeyPolicy() {
    ++candidateKeys_.generation;
    if (!candidateKeys_.generation) ++candidateKeys_.generation;
    candidateKeys_.pending=false;
    candidateKeys_.replySeen=false;
    candidateKeys_.error=false;
    candidateKeys_.snapshotSeen=false;
    candidateKeys_.snapshot=SnapshotData{};
    candidateKeys_.replyBytes.clear();
    if (!active_ || !session_ || !created_ || resetChecking_ || !client_.alive() ||
        (auxService_ && auxService_->savePending())) return;
    Request q{AuxGet,session_,candidateKeyQueryPayload(candidateKeys_.token),epoch_};
    q.candidateKeyQuery=true;
    q.candidateKeyGeneration=candidateKeys_.generation;
    q.candidateKeyInputGeneration=dictionaryAvailability_.inputGeneration;
    candidateKeys_.inputGeneration=q.candidateKeyInputGeneration;
    candidateKeys_.pending=client_.enqueue(std::move(q));
}

void Engine::handleCandidateKeyReply(const Request &q,const Reply &r) {
    if (!candidateKeyRequestCurrent(candidateKeys_.pending,q.candidateKeyGeneration,
        candidateKeys_.generation,q.session,session_,q.epoch,epoch_,
        active_,resetChecking_,auxService_ && auxService_->savePending())) return;
    if (r.type==AuxReply) {
        if (r.session!=q.session || !r.request || candidateKeys_.replySeen) {
            candidateKeys_.error=true;
            return;
        }
        candidateKeys_.replyBytes=r.opaqueBytes;
        candidateKeys_.replySeen=true;
        return;
    }
    if (r.type==Snapshot) {
        if (r.session!=q.session) return;
        if (candidateKeys_.snapshotSeen) { candidateKeys_.error=true; return; }
        candidateKeys_.snapshotSeen=true;
        candidateKeys_.snapshot=r.state;
        return;
    }
    if (r.type==Error || r.type==Commit || r.type==Forward ||
        (r.type!=Done && r.type!=Snapshot)) candidateKeys_.error=true;
    if (r.type!=Done) return;

    CandidateKeyPolicy policy=CandidateKeyPolicy::Numeric;
    const bool valid=!candidateKeys_.error && !r.code && candidateKeys_.replySeen &&
        decodeCandidateKeyPolicy(candidateKeys_.replyBytes,candidateKeys_.token,policy);
    const bool alphabet=policy==CandidateKeyPolicy::Alphabet;
    const bool changed=valid && candidateKeys_.alphabet!=alphabet;
    const auto snapshot=candidateKeys_.snapshot;
    const bool snapshotSeen=candidateKeys_.snapshotSeen;
    candidateKeys_.pending=false;
    candidateKeys_.replySeen=false;
    candidateKeys_.replyBytes.clear();
    candidateKeys_.error=false;
    if (valid) candidateKeys_.alphabet=alphabet;
    if (candidateKeySnapshotMayRefresh(valid,changed,snapshotSeen,
        q.candidateKeyInputGeneration==dictionaryAvailability_.inputGeneration,snapshot.focused,
        snapshot.visible,!snapshot.candidates.empty(),context_.get()&&context_.get()->hasFocus())) {
        showCandidates(snapshot);
        context_.get()->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
    }
}

void Engine::handleAudioChunkReply(const Request &q,const Reply &r) {
        const bool supported=q.type==QueryDictionaries || q.type==SearchDictionary || q.type==QuerySpanLink ||
            q.type==QueryCurrentSpan || q.type==QueryCurrentSpanCache;
        const bool ticketCurrent=(q.type==SearchDictionary || q.type==QuerySpanLink) ?
            (dictionarySearch_.pending && q.auxTag==dictionarySearch_.ticket && q.epoch==dictionarySearch_.epoch) :
            (q.auxTag==detailFetch_.ticket);
        const bool current=supported && r.session==q.session && q.session==session_ && q.epoch==epoch_ &&
            active_ && !resetChecking_ && ticketCurrent && detailBridge_ && detailBridge_->enabled();
        const bool requestCurrent=!detailFetch_.audioRequestId || detailFetch_.audioRequestId==r.request;
        if (current && r.request && requestCurrent) {
            if (!detailFetch_.audioRequestId) detailFetch_.audioRequestId=r.request;
            const bool appended=detailFetch_.audio.append(r.audioChunk);
            if (traceDetail_) std::fprintf(stderr,"ATOK detail component=audio event=chunk request=%u type=%u session_match=%d epoch_match=%d ticket_match=%d request_match=%d append=%d failed=%d\n",
                r.request,q.type,r.session==q.session,q.epoch==epoch_,ticketCurrent,requestCurrent,appended,detailFetch_.audioFailed);
            if (!appended) { detailFetch_.audioFailed=true; detailFetch_.audio.clear(); }
        } else if (current) { detailFetch_.audioFailed=true; detailFetch_.audio.clear(); }
        return;
}

void Engine::handleCurrentSpanReply(const Request &q,const Reply &r) {
        const bool correction=q.type==QueryCurrentSpanCache;
        if (!detailFetch_.currentSpanPending || !detailBridge_ || !detailBridge_->enabled()) { detailDisplay_.preferredDictionary.clear(); return; }
        if (r.type==Snapshot) {
            if (r.session!=q.session) return;
            const bool current=q.auxTag==detailFetch_.ticket && q.session==session_ && q.epoch==epoch_ &&
                active_ && !failed_ && !resetChecking_ && context_.get() && context_.get()->hasFocus() &&
                dictionaryAvailability_.inputGeneration==detailFetch_.spanInputGeneration &&
                (correction?coherentCorrectionSpan(r.state):coherentCurrentSpan(r.state)) &&
                r.state.preedit.utf8==detailFetch_.spanExpectedPreedit &&
                r.state.cursor==detailFetch_.spanExpectedCaret;
            if (!current) { clearDetailFetch(); detailDisplay_.preferredDictionary.clear(); return; }
            latestSnapshot_=r.state; latestSnapshotValid_=true; detailFetch_.spanSnapshotSeen=true; return;
        }
        const bool current=q.auxTag && q.auxTag==detailFetch_.ticket && q.session==session_ && q.epoch==epoch_ &&
            active_ && !failed_ && !resetChecking_ && context_.get() && context_.get()->hasFocus() &&
            dictionaryAvailability_.inputGeneration==detailFetch_.spanInputGeneration && latestSnapshotValid_ &&
            (correction?coherentCorrectionSpan(latestSnapshot_):coherentCurrentSpan(latestSnapshot_)) &&
            latestSnapshot_.preedit.utf8==detailFetch_.spanExpectedPreedit &&
            latestSnapshot_.cursor==detailFetch_.spanExpectedCaret;
        if (!current) { clearDetailFetch(); detailDisplay_.preferredDictionary.clear(); return; }
        if (r.session!=q.session || r.type==Commit || r.type==Forward || r.type==Error ||
            (r.type==Done && r.code)) { clearDetailFetch(); detailDisplay_.preferredDictionary.clear(); return; }
        if (r.type==(correction?CurrentSpanCacheReply:CurrentSpanReply)) {
            if (detailFetch_.spanReplySeen || !r.request) { clearDetailFetch(); detailDisplay_.preferredDictionary.clear(); return; }
            if (correction && (r.dictionaries.ordinal!=0 ||
                r.dictionaries.title.utf8!=correctionLookupPrefix(latestSnapshot_) ||
                r.dictionaries.entries.empty() ||
                (r.dictionaries.schema==1 && r.dictionaries.entries.size()!=1) ||
                (r.dictionaries.schema==1 && !detailDisplay_.preferredDictionary.empty() &&
                 r.dictionaries.entries.front().id.utf8!=detailDisplay_.preferredDictionary))) {
                clearDetailFetch(); detailDisplay_.preferredDictionary.clear(); return;
            }
            detailFetch_.requestId=r.request; detailFetch_.dictionaries=r.dictionaries; detailFetch_.spanReplySeen=true; return;
        }
        if (r.type==Done) {
            bool attached=true;
            if (!r.code && detailFetch_.spanReplySeen && !detailFetch_.audioFailed &&
                (!detailFetch_.audioRequestId || detailFetch_.audioRequestId==r.request) &&
                !(attached=detailFetch_.audio.attach(detailFetch_.dictionaries.entries))) detailFetch_.audioFailed=true;
            if(traceDetail_) std::fprintf(stderr,"ATOK detail component=audio event=attach request=%u type=%u entries=%zu request_match=%d attach=%d failed=%d\n",
                r.request,q.type,detailFetch_.dictionaries.entries.size(),!detailFetch_.audioRequestId || detailFetch_.audioRequestId==r.request,attached,detailFetch_.audioFailed);
            detailFetch_.audio.clear(); detailFetch_.audioRequestId=0;
            if (detailFetch_.audioFailed) { detailFetch_.audioFailed=false; clearDetailFetch(); detailDisplay_.preferredDictionary.clear(); return; }
            const bool displayable=detailFetch_.spanSnapshotSeen && detailFetch_.spanReplySeen && r.request==detailFetch_.requestId &&
                detailFetch_.dictionaries.ordinal==0 &&
                (correction ? detailFetch_.dictionaries.title.utf8==correctionLookupPrefix(latestSnapshot_)
                            : detailFetch_.dictionaries.title.utf8==detailFetch_.spanExpectedPreedit) &&
                !detailFetch_.dictionaries.entries.empty() &&
                (!correction || detailFetch_.dictionaries.schema==2 ||
                 detailFetch_.dictionaries.entries.size()==1);
            if (displayable) {
                const SnapshotData authenticatedSpan=latestSnapshot_;
                auto selected=std::find_if(detailFetch_.dictionaries.entries.begin(),detailFetch_.dictionaries.entries.end(),
                    [&](const auto &entry){return entry.id.utf8==detailDisplay_.preferredDictionary;});
                const auto schema2Selected=detailFetch_.dictionaries.schema==2
                    ? detailFetch_.dictionaries.selectedIndex : 0u;
                const auto displayDictionary=detailFetch_.dictionaries.schema==2
                    ? detailFetch_.dictionaries.entries[schema2Selected].id.utf8
                    : selected!=detailFetch_.dictionaries.entries.end()
                        ? detailDisplay_.preferredDictionary : detailFetch_.dictionaries.entries.front().id.utf8;
                const auto preferred=detailFetch_.dictionaries.schema==2
                    ? displayDictionary : detailDisplay_.preferredDictionary;
                detailBridge_->display(session_,detailDisplay_.contextGeneration,detailFetch_.ticket,0,
                    detailFetch_.dictionaries.title.utf8,{},detailFetch_.dictionaries.entries,false,{},true,preferred);
                detailDisplay_.displayed=true; detailDisplay_.currentSpan=true; detailDisplay_.generation=detailFetch_.ticket;
                syncDetailAnchor();
                detailDisplay_.snapshot=authenticatedSpan; detailDisplay_.snapshotValid=true;
                lastCursorSample_.clear(); cursorSamples_=0;
                traceCursor("display",context_.get());
                detailDisplay_.ordinal=0; detailDisplay_.dictionary=displayDictionary;
                detailDisplay_.spanLinkOriginRequest=detailFetch_.requestId;
                detailDisplay_.spanLinkRootSourceIndex=correction ? schema2Selected : 0;
                detailDisplay_.spanLinkInputGeneration=detailFetch_.spanInputGeneration;
                detailDisplay_.spanLinkEpoch=epoch_;
                detailDisplay_.spanLinkCorrection=correction;
                retainDisplayedDictionaries(detailFetch_.dictionaries.entries,false);
                detailDisplay_.spanRootTitle=detailFetch_.dictionaries.title.utf8;
                detailDisplay_.spanRootDictionary=displayDictionary;
                detailDisplay_.spanRootEntries=std::move(detailFetch_.dictionaries.entries);
                detailDisplay_.spanRootValid=!detailDisplay_.spanRootEntries.empty();
                detailDisplay_.spanLinkNavigated=false;
                applyDetailSelection();
                detailDisplay_.preferredDictionary.clear();
                clearDetailFetch();
                latestSnapshot_=authenticatedSpan; latestSnapshotValid_=true;
                return;
            }
            clearDetailFetch(); detailDisplay_.preferredDictionary.clear(); return;
        }
        clearDetailFetch(); detailDisplay_.preferredDictionary.clear(); return;
}

void Engine::handleDetailSettingsProbeReply(const Request &q,const Reply &r) {
        if (!detailSettings_.pending || q.detailSettingsGeneration!=detailSettings_.generation ||
            q.session!=session_ || q.epoch!=epoch_ || !active_ || resetChecking_) return;
        if (r.type==Snapshot) {
            // A STATE transaction broadcasts snapshots for every surviving
            // session. Only the queried input session can establish that its
            // state is idle; notifications from other live GUI sessions are
            // unrelated and must not poison this readback.
            if (r.session!=q.session) return;
            if (!context_.get() || !context_.get()->hasFocus()) {
                detailSettings_.probeError=true; return;
            }
            detailSettings_.probeSeen=true;
            detailSettings_.probeIdle=r.state.focused && !r.state.visible &&
                r.state.preedit.utf8.empty();
            compositionActive_=!r.state.preedit.utf8.empty() || r.state.visible;
            return;
        }
        if (r.type==Error || r.type==Commit || r.type==Forward ||
            (r.type==Done && r.code) || (r.type!=Done && r.type!=Snapshot)) {
            detailSettings_.probeError=true;
            if (r.type!=Done) return;
        }
        if (r.type==Done) {
            if (detailSettings_.probeError || !detailSettings_.probeSeen) {
                traceSettings("probe_done", "worker_failed", 0);
                completeDetailReadback(false); return;
            }
            if (!detailSettings_.probeIdle) {
                // An active composition is not a readback opportunity. Keep
                // the setting unknown and retry after a later idle snapshot.
                traceSettings("probe_done", "not_idle", 0);
                detailSettings_.pending=false; detailSettings_.probeSeen=false;
                detailSettings_.probeIdle=false; detailSettings_.probeError=false;
                drainDeferredKeysIfReady(); return;
            }
            if (!context_.get() || !context_.get()->hasFocus()) {
                // Only a real focus loss cancels this readback.  Queued
                // transport work (for example the GUI peer's session cleanup)
                // is not a reason to abandon it: enqueue behind it and keep
                // the deferred input queued until the readback completes.
                traceSettings("probe_done", "focus_lost", 0);
                detailSettings_.pending=false; detailSettings_.probeSeen=false;
                detailSettings_.probeIdle=false; drainDeferredKeysIfReady(); return;
            }
            traceSettings("probe_done", "ok", 0);
            detailSettings_.replySeen=false; detailSettings_.replyBytes.clear();
            detailSettings_.queryError=false; detailSettings_.querySnapshotSeen=false;
            detailSettings_.querySnapshotIdle=false;
            Request query{AuxGet,session_,detailSettingsQueryPayload(),epoch_};
            query.detailSettingsQuery=true;
            query.detailSettingsGeneration=detailSettings_.generation;
            const bool queryQueued=client_.enqueue(std::move(query));
            if (queryQueued) {
                traceSettings("query_queued", "ok", 0);
            } else {
                completeDetailReadback(false);
                traceSettings("query_queued", "enqueue_failed", 0);
            }
            return;
        }
        return;
}

void Engine::handleDetailSettingsQueryReply(const Request &q,const Reply &r) {
        if (!detailSettings_.pending || q.detailSettingsGeneration!=detailSettings_.generation ||
            q.session!=session_ || q.epoch!=epoch_ || !active_ || resetChecking_) return;
        if (r.type==AuxReply) {
            if (r.session!=q.session || !r.request || detailSettings_.replySeen) {
                detailSettings_.queryError=true; return;
            }
            detailSettings_.replyBytes=r.opaqueBytes; detailSettings_.replySeen=true; return;
        }
        if (r.type==Snapshot) {
            // GetProperty likewise fans out state for all live sessions.
            // Ignore other sessions, but require a valid idle snapshot from
            // this request's session before accepting the property values.
            if (r.session!=q.session) return;
            detailSettings_.querySnapshotSeen=true;
            detailSettings_.querySnapshotIdle=r.state.focused && !r.state.visible &&
                r.state.preedit.utf8.empty();
            if (!detailSettings_.querySnapshotIdle) detailSettings_.queryError=true;
            return;
        }
        if (r.type==Error || r.type==Commit || r.type==Forward ||
            (r.type!=Done && r.type!=Snapshot)) detailSettings_.queryError=true;
        if (r.type==Done) {
            const bool current=context_.get() && context_.get()->hasFocus() &&
                !compositionActive_ && !detailSettings_.queryError && !r.code &&
                detailSettings_.replySeen && detailSettings_.querySnapshotSeen &&
                detailSettings_.querySnapshotIdle;
            const char *queryDoneReason="invalid_reply";
            if (current) queryDoneReason="ok";
            else if (r.code) queryDoneReason="worker_failed";
            else if (!detailSettings_.querySnapshotIdle) queryDoneReason="not_idle";
            else if (detailSettings_.queryError) queryDoneReason="invalid_reply";
            completeDetailReadback(current, queryDoneReason, r.request);
            return;
        }
        return;
}

void Engine::handleDictionaryAvailabilityReply(const Request &q,const Reply &r) {
        const bool ticketMatches=dictionaryAvailability_.pending && q.auxTag &&
            q.auxTag==dictionaryAvailability_.serial && q.epoch==dictionaryAvailability_.pendingEpoch &&
            q.session==dictionaryAvailability_.pendingSession;
        if(r.type==Snapshot) {
            if(ticketMatches && r.session==session_ && session_==dictionaryAvailability_.pendingSession &&
               epoch_==dictionaryAvailability_.pendingEpoch && dictionaryAvailability_.inputGeneration==dictionaryAvailability_.pendingInputGeneration &&
               active_ && !resetChecking_ && context_.get() && context_.get()->hasFocus()) {
                if(!r.state.visible || r.state.candidates.empty() || !r.state.focused) {
                    hideDetail(!r.state.focused ? DetailReason::SnapshotUnfocused : DetailReason::SnapshotHidden);
                    return;
                }
                if(r.state.ordinal==dictionaryAvailability_.pendingOrdinal &&
                   snapshotPageKey(r.state)==dictionaryAvailability_.pendingPage) {
                    latestSnapshot_=r.state; latestSnapshotValid_=true;
                    showCandidates(r.state);
                    if(auto *ic=context_.get()) ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
                }
            }
            return;
        }
        if(r.type==Error) {
            if(ticketMatches) {
                dictionaryAvailability_.pending=false;
                if(dictionaryAvailability_.inputGeneration!=dictionaryAvailability_.pendingInputGeneration)
                    dictionaryAvailability_.lastPage.clear();
                dictionaryAvailability_.pendingPage.clear();
            }
            return;
        }
        if(r.type==Done) {
            if(ticketMatches) {
                const auto oldPage=dictionaryAvailability_.pendingPage;
                const bool current=dictionaryAvailability_.pendingInputGeneration==dictionaryAvailability_.inputGeneration &&
                    dictionaryAvailability_.pendingEpoch==epoch_ && dictionaryAvailability_.pendingSession==session_ &&
                    latestSnapshotValid_ && latestSnapshot_.visible && latestSnapshot_.focused &&
                    latestSnapshot_.ordinal==dictionaryAvailability_.pendingOrdinal &&
                    snapshotPageKey(latestSnapshot_)==oldPage;
                dictionaryAvailability_.pending=false;
                dictionaryAvailability_.pendingPage.clear();
                if(!current && dictionaryAvailability_.lastPage==oldPage) dictionaryAvailability_.lastPage.clear();
                // A changed page can have arrived while this read was in flight.
                // Refresh it only when no newer input is awaiting its snapshot.
                if(!current && dictionaryAvailability_.inputGeneration==dictionaryAvailability_.pendingInputGeneration &&
                   latestSnapshotValid_ && client_.alive()) requestDictionaryAvailability();
            }
            return;
        }
        return;
}

void Engine::handleEnsureDetailReply(const Request &q,const Reply &r) {
        if (!detailBridge_ || !detailBridge_->enabled()) { clearDetailFetch(); return; }
        if (r.type==Snapshot) {
            const bool rejectedTransaction=localEnsureReject_.pending &&
                q.auxTag==localEnsureReject_.ticket && q.epoch==localEnsureReject_.epoch &&
                q.session==localEnsureReject_.session;
            if (rejectedTransaction) {
                if (r.session==q.session) {
                    localEnsureReject_=LocalEnsureReject{};
                    failDetailClosed(DetailReason::UnexpectedReply);
                }
                // Snapshots from other surviving sessions are worker
                // broadcasts, not replies from the rejected Ensure session.
                return;
            }
            if (r.session==q.session && q.auxTag && r.request) {
                const bool sameObservation=ensureReplyObservation_.valid &&
                    ensureReplyObservation_.ticket==q.auxTag &&
                    ensureReplyObservation_.epoch==q.epoch &&
                    ensureReplyObservation_.session==q.session;
                if (sameObservation && ensureReplyObservation_.request &&
                    ensureReplyObservation_.request!=r.request) {
                    failDetailClosed(DetailReason::ReplySessionMismatch);
                    return;
                }
                if (!sameObservation)
                    ensureReplyObservation_={true,true,q.auxTag,q.epoch,q.session,r.request};
                else {
                    ensureReplyObservation_.request=r.request;
                    ensureReplyObservation_.snapshotSeen=true;
                }
            }
            // The ensure transaction's own snapshot refreshes the ordinal this
            // request was issued for.  It is not a detail query completion.
            if (r.session==session_ && q.session==session_ && q.epoch==epoch_ && active_ &&
                !resetChecking_ && q.auxTag==detailFetch_.ticket && detailFetch_.ensuring) {
                compositionActive_=!r.state.preedit.utf8.empty() || r.state.visible;
                latestSnapshot_=r.state; latestSnapshotValid_=true;
                detailFetch_.ensureSnapshotSeen=true;
                if (!coherentDetailCandidate(r.state,detailFetch_.immediateRequested) ||
                    r.state.ordinal!=detailFetch_.expectedOrdinal ||
                    snapshotPageKey(r.state)!=detailFetch_.expectedPageKey ||
                    r.state.preedit.utf8!=detailFetch_.expectedPreedit) {
                    hideDetail(DetailReason::SnapshotHidden);
                    return;
                }
                if (!r.state.visible || r.state.candidates.empty()) {
                    if (!detailFetch_.immediateRequested || !coherentDetailCandidate(r.state,true))
                        hideDetail(DetailReason::SnapshotHidden);
                }
                else if (!r.state.focused)
                    hideDetail(DetailReason::SnapshotUnfocused);
            }
            return;
        }
        if (r.session!=q.session) { failDetailClosed(DetailReason::ReplySessionMismatch); return; }
        if (r.type==Commit || r.type==Forward) { failDetailClosed(DetailReason::ReplySideEffect); return; }
        const bool rejectTicket=localEnsureReject_.pending &&
            q.auxTag==localEnsureReject_.ticket && q.epoch==localEnsureReject_.epoch &&
            q.session==localEnsureReject_.session;
        if (rejectTicket) {
            if (r.type==Done && r.request==localEnsureReject_.request &&
                r.code==localEnsureReject_.errorCode && localEnsureReject_.errorCode==3) {
                ensureReplyObservation_=EnsureReplyObservation{};
                localEnsureReject_=LocalEnsureReject{};
                return;
            }
            // Once ERROR 3 has arrived, only its matching DONE is legal.
            // Do not let an unknown or mismatched completion be swallowed.
            localEnsureReject_=LocalEnsureReject{};
            failDetailClosed(DetailReason::UnexpectedReply);
            return;
        }
        if (r.type==Error && r.code==3) {
            const bool observedTransaction=ensureReplyObservation_.valid &&
                q.auxTag==ensureReplyObservation_.ticket &&
                q.epoch==ensureReplyObservation_.epoch &&
                q.session==ensureReplyObservation_.session;
            if (observedTransaction && ensureReplyObservation_.request &&
                ensureReplyObservation_.request!=r.request) {
                failDetailClosed(DetailReason::ReplySessionMismatch);
                return;
            }
            if ((observedTransaction && ensureReplyObservation_.snapshotSeen) ||
                (q.auxTag==detailFetch_.ticket && detailFetch_.ensureSnapshotSeen)) {
                ensureReplyObservation_=EnsureReplyObservation{};
                failDetailClosed(DetailReason::WorkerError);
                return;
            }
            const bool liveTicket=q.auxTag && r.request &&
                q.session==session_ && q.epoch==epoch_ && q.auxTag==detailFetch_.ticket &&
                detailFetch_.ensuring && active_ && !failed_ && !resetChecking_ &&
                context_.get() && context_.get()->hasFocus();
            if (!liveTicket) {
                // A well-formed stale local rejection may be ignored, but a
                // partial transaction cannot be reclassified as transient.
                if (!q.auxTag || !r.request) {
                    failDetailClosed(DetailReason::UnexpectedReply);
                    return;
                }
                localEnsureReject_={true,q.auxTag,q.epoch,q.session,r.code,r.request};
                return;
            }
            localEnsureReject_={true,q.auxTag,q.epoch,q.session,r.code,r.request};
            // E_STATE here means this LE ensure could not run in the current
            // input state. Retire its snapshot and quiet timer, but do not
            // disable the helper or automatically replay the old request.
            hideDetail(DetailReason::SnapshotHidden);
            return;
        }
        if (r.type==Error || (r.type==Done && r.code)) { failDetailClosed(DetailReason::WorkerError); return; }
        if (r.type!=Done) { failDetailClosed(DetailReason::UnexpectedReply); return; }
        if (!q.auxTag || q.auxTag!=detailFetch_.ticket || !detailFetch_.ensuring || q.epoch!=epoch_ ||
            q.session!=session_ || !active_ || resetChecking_ || !context_.get() ||
            !context_.get()->hasFocus()) {
            const auto reason=q.auxTag!=detailFetch_.ticket ? DetailReason::StaleTicket : DetailReason::StaleEpoch;
            traceDetail("stale_discard",reason,-1,0,0,q.auxTag,detailFetch_.ticket);
            if (ensureReplyObservation_.valid &&
                ensureReplyObservation_.ticket==q.auxTag &&
                ensureReplyObservation_.epoch==q.epoch &&
                ensureReplyObservation_.session==q.session)
                ensureReplyObservation_=EnsureReplyObservation{};
            if (q.auxTag==detailFetch_.ticket) clearDetailFetch();
            return;
        }
        if (!detailFetch_.ensureSnapshotSeen || !latestSnapshotValid_ ||
            !coherentDetailCandidate(latestSnapshot_,detailFetch_.immediateRequested) ||
            latestSnapshot_.ordinal!=detailFetch_.expectedOrdinal ||
            snapshotPageKey(latestSnapshot_)!=detailFetch_.expectedPageKey ||
            latestSnapshot_.preedit.utf8!=detailFetch_.expectedPreedit) {
            traceDetail("retain",DetailReason::NoReply,-1,0,0,detailFetch_.ticket,detailFetch_.ticket);
            clearDetailFetch();
            return;
        }
        ensureReplyObservation_=EnsureReplyObservation{};
        detailFetch_.ensureSent=true; detailFetch_.ensuring=false;
        traceDetail("ensure",DetailReason::EnsureComplete,-1,0,detailFetch_.expectedOrdinal,detailFetch_.ticket,detailFetch_.ticket);
        // Release this transaction and let the already armed quiet reservation
        // finish; the reservation's timer hook then reads the read-only cache
        // without a second quiet interval.
        detailFetch_.ticket=0; detailFetch_.expectedOrdinal=0; detailFetch_.ensureSnapshotSeen=false;
        detailFetch_.detail=DetailData{};
        if (!detailFetch_.queryPending) scheduleDetailRetry();
        return;
}

void Engine::handleGetDetailReply(const Request &q,const Reply &r) {
        if (!detailBridge_ || !detailBridge_->enabled()) return;
        // Worker transactions fan out snapshots for all live sessions. Those
        // are unrelated state notifications and must not invalidate the
        // detail-only feature or influence the requesting input context.
        // An authoritative snapshot for our own session can still arrive in
        // the same transaction; treat a closed candidate UI as a boundary and
        // invalidate this request before its late detail reply is evaluated.
        if (r.type==Snapshot) {
            if (r.session==session_ && q.session==session_ && q.epoch==epoch_ && active_ &&
                !resetChecking_ && q.auxTag==detailFetch_.ticket) {
                const bool current=coherentDetailCandidate(r.state,detailFetch_.immediateRequested) &&
                    r.state.ordinal==detailFetch_.expectedOrdinal &&
                    snapshotPageKey(r.state)==detailFetch_.expectedPageKey &&
                    r.state.preedit.utf8==detailFetch_.expectedPreedit;
                if (!r.state.focused) hideDetail(DetailReason::SnapshotUnfocused);
                else if (!current) hideDetail(DetailReason::SnapshotHidden);
                else { latestSnapshot_=r.state; latestSnapshotValid_=true; }
            }
            return;
        }
        if (r.session!=q.session) { failDetailClosed(DetailReason::ReplySessionMismatch); return; }
        if (r.type==Commit || r.type==Forward) { failDetailClosed(DetailReason::ReplySideEffect); return; }
        if (r.type==Error || (r.type==Done && r.code)) { failDetailClosed(DetailReason::WorkerError); return; }
        const int replyKind=r.type==DetailReply ? int(r.detail.kind) : -1;
        const uint32_t replyRequest=r.type==DetailReply ? r.request : 0;
        const uint32_t replyOrdinal=r.type==DetailReply ? r.detail.ordinal : 0;
        if (!q.auxTag || q.auxTag!=detailFetch_.ticket || q.epoch!=epoch_ || q.session!=session_ ||
            !active_ || resetChecking_ || !context_.get() || !context_.get()->hasFocus()) {
            // A reply whose request was invalidated (key press, lookup, close
            // boundary, worker restart) must never display or resurrect a body.
            const auto reason=q.auxTag!=detailFetch_.ticket ? DetailReason::StaleTicket : DetailReason::StaleEpoch;
            traceDetail("stale_discard",reason,replyKind,replyRequest,replyOrdinal,q.auxTag,detailFetch_.ticket);
            return;
        }
        if (r.type==DetailReply) {
            if (detailFetch_.replySeen || r.request==0) { failDetailClosed(DetailReason::DuplicateReply); return; }
            if (r.detail.kind==2) {
                /* The worker explicitly revoked a structurally valid group
                 * above the shared local bound. This is not a protocol or
                 * worker failure: close the old body and keep normal input and
                 * the helper available. Clearing the ticket makes the
                 * transaction's following DONE stale and harmless. */
                hideDetail(DetailReason::HomonymSuppressed);
                return;
            }
            detailFetch_.requestId=r.request; detailFetch_.detail=r.detail; detailFetch_.replySeen=true;
            traceDetail("detail_reply",DetailReason::ReplyReceived,replyKind,replyRequest,replyOrdinal,
                        q.auxTag,detailFetch_.ticket);
            return;
        }
        if (r.type==Done) {
            if (detailFetch_.replySeen && r.request==detailFetch_.requestId && q.epoch==epoch_ && q.auxTag==detailFetch_.ticket) {
                    const bool snapshotCurrent=latestSnapshotValid_ &&
                    coherentDetailCandidate(latestSnapshot_,detailFetch_.immediateRequested) &&
                    latestSnapshot_.ordinal==detailFetch_.expectedOrdinal &&
                    snapshotPageKey(latestSnapshot_)==detailFetch_.expectedPageKey &&
                    latestSnapshot_.preedit.utf8==detailFetch_.expectedPreedit;
                if (snapshotCurrent &&
                    ((detailFetch_.detail.kind==0 && detailFetch_.detail.ordinal==0) ||
                     (detailFetch_.detail.kind==1 && detailFetch_.detail.ordinal==detailFetch_.expectedOrdinal))) {
                    // Best-effort electronic dictionaries are an independent worker
                    // transaction. Older workers may simply return Done without a
                    // dictionary response; the valid homonym body remains displayable.
                    Request dictionaries{QueryDictionaries,session_,integers({2,detailFetch_.expectedOrdinal}),epoch_};
                    dictionaries.auxTag=detailFetch_.ticket;
                    detailFetch_.dictionaryQueryActive=(latestSnapshot_.visible || detailFetch_.immediateRequested) &&
                        client_.enqueue(std::move(dictionaries));
                    traceDictionary("issued",0,detailFetch_.expectedOrdinal,0,0,0,detailFetch_.ticket);
                    if(!detailFetch_.dictionaryQueryActive) traceDictionary("fallback",0,detailFetch_.expectedOrdinal,0,0,0,detailFetch_.ticket);
                    if(!detailFetch_.dictionaryQueryActive && detailFetch_.detail.kind==1) {
                        detailBridge_->display(q.session,detailDisplay_.contextGeneration,detailFetch_.ticket,detailFetch_.detail.ordinal,
                                                detailFetch_.detail.title.utf8,detailFetch_.detail.body.utf8,{},true,detailFetch_.detail.homonyms,false,detailDisplay_.preferredDictionary);
                        detailDisplay_.displayed=true; detailDisplay_.generation=detailFetch_.ticket; detailDisplay_.ordinal=detailFetch_.detail.ordinal;
                        syncDetailAnchor();
                        detailDisplay_.snapshot=latestSnapshot_; detailDisplay_.snapshotValid=true;
                        detailDisplay_.dictionary="homonym";
                        detailDisplay_.preferredDictionary.clear();
                        retainDisplayedDictionaries({},true);
                        applyDetailSelection();
                    }
                    // Keep request identity until the optional dictionary transaction
                    // finishes; stale checks continue to use this ticket.
                    return;
                } else {
                    const auto reason=detailFetch_.detail.kind!=1 ? DetailReason::KindEmpty :
                        (detailFetch_.detail.ordinal!=detailFetch_.expectedOrdinal ? DetailReason::InvalidOrdinal :
                         DetailReason::SnapshotNotCurrent);
                    // No-detail/invalid candidates preserve the retained body.
                    // Before the first display this emits no frame at all.
                    traceDetail("retain",reason,detailFetch_.detail.kind,detailFetch_.requestId,
                                detailFetch_.detail.ordinal,detailFetch_.ticket,detailFetch_.ticket);
                }
            } else {
                traceDetail("retain",DetailReason::NoReply,-1,r.request,0,detailFetch_.ticket,detailFetch_.ticket);
            }
            detailFetch_.ticket=0; detailFetch_.expectedOrdinal=0; detailFetch_.replySeen=false; detailFetch_.detail=DetailData{};
            detailFetch_.immediateRequested=false; return;
        }
        failDetailClosed(DetailReason::UnexpectedReply); return;
}

void Engine::handleQueryDictionariesReply(const Request &q,const Reply &r) {
        if(!detailBridge_ || !detailBridge_->enabled()) {
            if(q.auxTag && q.auxTag==detailFetch_.ticket) detailDisplay_.preferredDictionary.clear();
            return;
        }
        if(r.type==Snapshot) {
            if(r.session==session_ && q.session==session_ && q.epoch==epoch_ && q.auxTag==detailFetch_.ticket) {
                const bool current=coherentDetailCandidate(r.state,detailFetch_.immediateRequested) &&
                    r.state.ordinal==detailFetch_.expectedOrdinal &&
                    snapshotPageKey(r.state)==detailFetch_.expectedPageKey &&
                    r.state.preedit.utf8==detailFetch_.expectedPreedit;
                if(!r.state.focused) hideDetail(DetailReason::SnapshotUnfocused);
                else if(!current) hideDetail(DetailReason::SnapshotHidden);
                else { latestSnapshot_=r.state; latestSnapshotValid_=true; }
            }
            return;
        }
        const bool valid=q.auxTag && q.auxTag==detailFetch_.ticket && q.epoch==epoch_ && q.session==session_ &&
            active_ && !resetChecking_ && context_.get() && context_.get()->hasFocus() &&
            latestSnapshotValid_ && coherentDetailCandidate(latestSnapshot_,detailFetch_.immediateRequested) &&
            latestSnapshot_.ordinal==detailFetch_.expectedOrdinal &&
            snapshotPageKey(latestSnapshot_)==detailFetch_.expectedPageKey &&
            latestSnapshot_.preedit.utf8==detailFetch_.expectedPreedit;
        auto displayPending=[&] {
            if(!valid) return;
            const bool hasDetail=detailFetch_.detail.kind==1 && detailFetch_.detail.ordinal==detailFetch_.expectedOrdinal;
            const bool hasDictionaries=detailFetch_.dictionaryReplySeen && detailFetch_.dictionaries.ordinal==detailFetch_.expectedOrdinal &&
                !detailFetch_.dictionaries.entries.empty();
            if(!hasDetail && !hasDictionaries) return;
            if(hasDictionaries && hasDetail)
                detailBridge_->display(session_,detailDisplay_.contextGeneration,detailFetch_.ticket,detailFetch_.expectedOrdinal,
                    detailFetch_.detail.title.utf8,detailFetch_.detail.body.utf8,detailFetch_.dictionaries.entries,true,detailFetch_.detail.homonyms,false,detailDisplay_.preferredDictionary);
            else if(hasDictionaries) {
                detailBridge_->display(session_,detailDisplay_.contextGeneration,detailFetch_.ticket,detailFetch_.expectedOrdinal,
                    detailFetch_.dictionaries.title.utf8,{},detailFetch_.dictionaries.entries,false,{},false,detailDisplay_.preferredDictionary);
                auto selected=std::find_if(detailFetch_.dictionaries.entries.begin(),detailFetch_.dictionaries.entries.end(),
                    [&](const auto &entry){return entry.id.utf8==detailDisplay_.preferredDictionary;});
                detailDisplay_.dictionary=selected!=detailFetch_.dictionaries.entries.end()
                    ? detailDisplay_.preferredDictionary : detailFetch_.dictionaries.entries.front().id.utf8;
            } else {
                detailBridge_->display(session_,detailDisplay_.contextGeneration,detailFetch_.ticket,detailFetch_.expectedOrdinal,
                    detailFetch_.detail.title.utf8,detailFetch_.detail.body.utf8,{},true,detailFetch_.detail.homonyms);
                detailDisplay_.dictionary="homonym";
            }
            if(hasDetail && hasDictionaries) {
                auto selected=std::find_if(detailFetch_.dictionaries.entries.begin(),detailFetch_.dictionaries.entries.end(),
                    [&](const auto &entry){return entry.id.utf8==detailDisplay_.preferredDictionary;});
                detailDisplay_.dictionary=selected!=detailFetch_.dictionaries.entries.end()
                    ? detailDisplay_.preferredDictionary : "homonym";
            }
            if(hasDictionaries && hasDetail) retainDisplayedDictionaries(detailFetch_.dictionaries.entries,true);
            else if(hasDictionaries) retainDisplayedDictionaries(detailFetch_.dictionaries.entries,false);
            else retainDisplayedDictionaries({},true);
            detailDisplay_.displayed=true; detailDisplay_.generation=detailFetch_.ticket; detailDisplay_.ordinal=detailFetch_.expectedOrdinal;
            detailDisplay_.preferredDictionary.clear();
            syncDetailAnchor();
            detailDisplay_.snapshot=latestSnapshot_; detailDisplay_.snapshotValid=true;
            applyDetailSelection();
            lastCursorSample_.clear(); cursorSamples_=0;
            traceCursor("display",context_.get());
            traceDetail("display",DetailReason::Displayable,detailFetch_.detail.kind,detailFetch_.requestId,
                        detailFetch_.expectedOrdinal,detailFetch_.ticket,detailFetch_.ticket);
            detailFetch_.ticket=0; detailFetch_.expectedOrdinal=0; detailFetch_.replySeen=false; detailFetch_.detail=DetailData{};
            detailFetch_.dictionaries=DictionariesData{}; detailFetch_.dictionaryReplySeen=false; detailFetch_.dictionaryQueryActive=false;
            detailFetch_.immediateRequested=false;
        };
        if(!valid || r.session!=session_) {
            traceDictionary("stale",r.request,detailFetch_.expectedOrdinal,0,
                            detailFetch_.dictionaryReplySeen ? 1 : 0,r.code,detailFetch_.ticket);
            if(q.auxTag && q.auxTag==detailFetch_.ticket) detailDisplay_.preferredDictionary.clear();
            detailFetch_.dictionaryQueryActive=false; return;
        }
        if(r.type==DictionariesReply) {
            if(!detailFetch_.dictionaryReplySeen && r.request) {
                detailFetch_.dictionaryRequestId=r.request; detailFetch_.dictionaries=r.dictionaries; detailFetch_.dictionaryReplySeen=true;
            }
            traceDictionary("reply",r.request,r.dictionaries.ordinal,
                            r.dictionaries.entries.size(),detailFetch_.dictionaryReplySeen ? 1 : 0,0,detailFetch_.ticket);
            return;
        }
        if(r.type==Error) {
            traceDictionary("error",r.request,detailFetch_.expectedOrdinal,0,
                            detailFetch_.dictionaryReplySeen ? 1 : 0,r.code,detailFetch_.ticket);
            detailFetch_.dictionaries=DictionariesData{}; detailFetch_.dictionaryReplySeen=false; return;
        }
        if(r.type==Done) {
            bool attached=true;
            if (!r.code && detailFetch_.dictionaryReplySeen && !detailFetch_.audioFailed &&
                (!detailFetch_.audioRequestId || detailFetch_.audioRequestId==r.request) &&
                !(attached=detailFetch_.audio.attach(detailFetch_.dictionaries.entries))) detailFetch_.audioFailed=true;
            if(traceDetail_) std::fprintf(stderr,"ATOK detail component=audio event=attach request=%u type=%u entries=%zu request_match=%d attach=%d failed=%d\n",
                r.request,q.type,detailFetch_.dictionaries.entries.size(),!detailFetch_.audioRequestId || detailFetch_.audioRequestId==r.request,attached,detailFetch_.audioFailed);
            detailFetch_.audio.clear(); detailFetch_.audioRequestId=0;
            // Missing/unsupported dictionaries are optional; a current homonym
            // result still opens the viewer.
            if(detailFetch_.dictionaryReplySeen && detailFetch_.dictionaryRequestId!=r.request) {
                detailFetch_.dictionaries=DictionariesData{}; detailFetch_.dictionaryReplySeen=false;
            }
            const bool replySeen=detailFetch_.dictionaryReplySeen && detailFetch_.dictionaryRequestId==r.request;
            if (detailFetch_.audioFailed) {
                detailFetch_.audioFailed=false; detailFetch_.dictionaryReplySeen=false; detailFetch_.dictionaries=DictionariesData{};
                detailFetch_.ticket=0; detailFetch_.expectedOrdinal=0; detailFetch_.replySeen=false; detailFetch_.detail=DetailData{};
                detailFetch_.dictionaryQueryActive=false; detailFetch_.immediateRequested=false;
                detailDisplay_.preferredDictionary.clear(); return;
            }
            const bool hasDictionaryEntries=replySeen &&
                detailFetch_.dictionaries.ordinal==detailFetch_.expectedOrdinal &&
                !detailFetch_.dictionaries.entries.empty();
            const size_t dictionaryEntries=replySeen ? detailFetch_.dictionaries.entries.size() : 0;
            // displayPending() consumes the ticket and expected ordinal.
            const uint32_t expectedOrdinal=detailFetch_.expectedOrdinal;
            const uint64_t ticket=detailFetch_.ticket;
            traceDictionary("done",r.request,expectedOrdinal,
                            dictionaryEntries,replySeen ? 1 : 0,r.code,ticket);
            if(!replySeen)
                traceDictionary("reply_missing",r.request,expectedOrdinal,0,0,r.code,ticket);
            const bool displayedBefore=detailDisplay_.displayed;
            displayPending();
            if(!displayedBefore && detailDisplay_.displayed)
                traceDictionary(hasDictionaryEntries ? "display" : "fallback",
                                r.request,expectedOrdinal,
                                hasDictionaryEntries ? dictionaryEntries : 0,
                                replySeen ? 1 : 0,r.code,ticket);
            if(!detailDisplay_.displayed) {
                detailFetch_.ticket=0; detailFetch_.expectedOrdinal=0; detailFetch_.replySeen=false; detailFetch_.detail=DetailData{};
                detailFetch_.dictionaries=DictionariesData{}; detailFetch_.dictionaryQueryActive=false; detailFetch_.immediateRequested=false;
                detailDisplay_.preferredDictionary.clear();
            }
            return;
        }
        return;
}

void Engine::handleSearchDictionaryReply(const Request &q,const Reply &r) {
        if(!detailBridge_ || !detailBridge_->enabled()) { clearDictionarySearch(); return; }
        const bool spanLink=q.type==QuerySpanLink;
        const bool ticketMatches=dictionarySearch_.pending && q.auxTag && q.auxTag==dictionarySearch_.ticket &&
            q.epoch==dictionarySearch_.epoch && q.session==dictionarySearch_.session;
        if(r.type==Snapshot) {
            // Only this transaction's own lifecycle snapshot may close the
            // window; unrelated session snapshots are ignored.
            if(ticketMatches && r.session==session_ && epoch_==dictionarySearch_.epoch && active_ &&
               !resetChecking_ && context_.get() && context_.get()->hasFocus()) {
                 if(spanLink) {
                      if(!(detailDisplay_.spanLinkCorrection ? coherentCorrectionSpan(r.state)
                                                              : coherentCurrentSpan(r.state)) ||
                         !detailDisplay_.snapshotValid ||
                        r.state.preedit.utf8!=detailDisplay_.snapshot.preedit.utf8) {
                         clearSpanLinkLedger();
                         clearDictionarySearch();
                     }
                 } else if(!r.state.visible || r.state.candidates.empty()) hideDetail(DetailReason::SnapshotHidden);
                 else if(!r.state.focused) hideDetail(DetailReason::SnapshotUnfocused);
            }
            return;
        }
        if(!ticketMatches) {
            // A newer input/lookup/hide/focus boundary already dropped this
            // traversal. A late reply is metadata only and never resurrects.
            traceDictionary("nav_stale",r.request,dictionarySearch_.ordinal,0,
                            dictionarySearch_.replySeen?1:0,r.code,0);
            return;
        }
        if(r.type==Commit || r.type==Forward) { failDetailClosed(DetailReason::ReplySideEffect); return; }
        if(r.type==Error) {
            traceDictionary("nav_error",r.request,dictionarySearch_.ordinal,0,
                            dictionarySearch_.replySeen?1:0,r.code,dictionarySearch_.ticket);
            if(spanLink) {
                clearSpanLinkLedger();
            }
            sendNavigationCancel();
            clearDictionarySearch();
            return;
        }
        if((spanLink && r.type==SpanLinkReply) || (!spanLink && r.type==DictionarySearchReply)) {
            if(dictionarySearch_.replySeen || !r.request) {
                if(spanLink) clearSpanLinkLedger();
                clearDictionarySearch(); return;
            }
            if(spanLink) {
                if(!spanLinkReplyMatches(r,q,r.request) ||
                   r.spanLink.originRequest!=dictionarySearch_.spanOriginRequest ||
                   r.spanLink.sourceIndex!=dictionarySearch_.spanRootSourceIndex) {
                     sendNavigationCancel(); clearSpanLinkLedger(); clearDictionarySearch(); return;
                }
                dictionarySearch_.replyOrdinal=0;
                dictionarySearch_.headword=r.spanLink.word;
                dictionarySearch_.entry=r.spanLink.entry;
            } else {
                dictionarySearch_.replyOrdinal=r.dictionarySearch.ordinal;
                dictionarySearch_.headword=r.dictionarySearch.headword;
                dictionarySearch_.entry=r.dictionarySearch.entry;
            }
            dictionarySearch_.requestId=r.request;
            dictionarySearch_.replySeen=true;
            if (detailFetch_.audioRequestId && detailFetch_.audioRequestId!=r.request) detailFetch_.audioFailed=true;
            traceDictionary("nav_reply",r.request,r.dictionarySearch.ordinal,1,1,0,dictionarySearch_.ticket);
            return;
        }
        if(r.type==Done) {
            if (!r.code && dictionarySearch_.replySeen && !detailFetch_.audioFailed &&
                (!detailFetch_.audioRequestId || detailFetch_.audioRequestId==r.request)) {
                std::vector<DictionaryEntry> entries{dictionarySearch_.entry};
                if (!detailFetch_.audio.attach(entries)) detailFetch_.audioFailed=true;
                else if (!entries.empty()) dictionarySearch_.entry=std::move(entries.front());
            }
            detailFetch_.audio.clear(); detailFetch_.audioRequestId=0;
            if (detailFetch_.audioFailed) {
                detailFetch_.audioFailed=false; sendNavigationCancel(); clearDictionarySearch(); return;
            }
            const bool ok=dictionarySearch_.replySeen && r.request==dictionarySearch_.requestId && r.code==0;
            const bool spanSourceCurrent=!spanLink || !dictionarySearch_.requiresApplyAck ||
                std::any_of(detailDisplay_.appliedPages.begin(),detailDisplay_.appliedPages.end(),
                    [&](const auto &page) {
                        return page.applied && page.pageToken==dictionarySearch_.sourcePageToken &&
                            page.revision==dictionarySearch_.sourcePageRevision &&
                            page.originRequest==dictionarySearch_.spanOriginRequest &&
                            page.sourceIndex==dictionarySearch_.spanRootSourceIndex &&
                            page.dictionaryId==dictionarySearch_.sourceId &&
                            page.epoch==dictionarySearch_.epoch;
                    });
            // Re-validate the displayed identity after the worker transaction;
            // input/focus changes during the round trip drop the result.
            const bool current=spanSourceCurrent && session_==dictionarySearch_.session && epoch_==dictionarySearch_.epoch &&
                detailDisplay_.contextGeneration==dictionarySearch_.contextGeneration &&
                detailDisplay_.generation==dictionarySearch_.generation &&
                detailDisplay_.displayed && active_ && !resetChecking_ && context_.get() && context_.get()->hasFocus() &&
                latestSnapshotValid_ && latestSnapshot_.focused &&
                 (spanLink ? (detailDisplay_.currentSpan && detailDisplay_.snapshotValid &&
                               dictionarySearch_.spanLinkInputGeneration==dictionaryAvailability_.inputGeneration &&
                               detailDisplay_.spanLinkInputGeneration==dictionaryAvailability_.inputGeneration &&
                               detailDisplay_.spanLinkEpoch==epoch_ &&
                               (detailDisplay_.spanLinkCorrection ? coherentCorrectionSpan(latestSnapshot_)
                                                                  : coherentCurrentSpan(latestSnapshot_)) &&
                              latestSnapshot_.preedit.utf8==detailDisplay_.snapshot.preedit.utf8 &&
                              latestSnapshot_.cursor==detailDisplay_.snapshot.cursor &&
                              latestSnapshot_.feedback==detailDisplay_.snapshot.feedback) :
                            (latestSnapshot_.visible && latestSnapshot_.ordinal==dictionarySearch_.ordinal));
            if(!ok || !current) {
                traceDictionary("nav_drop",r.request,dictionarySearch_.ordinal,0,ok?1:0,r.code,dictionarySearch_.ticket);
                if(!ok) sendNavigationCancel();
                if(spanLink) clearSpanLinkLedger();
                clearDictionarySearch();
                return;
            }
            const auto &entry=dictionarySearch_.entry;
            const bool miss=entry.id.utf8.empty();
            const bool echo=dictionarySearch_.headword.utf8==dictionarySearch_.word;
            const bool ordinalOk=spanLink || dictionarySearch_.replyOrdinal==dictionarySearch_.ordinal;
            const bool entryOk=miss ? (entry.name.utf8.empty() && entry.body.utf8.empty()) :
                canonicalElectronicDictionaryId(entry.id.utf8);
            if(!echo || !ordinalOk || !entryOk) {
                traceDictionary("nav_invalid",r.request,dictionarySearch_.ordinal,0,1,0,dictionarySearch_.ticket);
                sendNavigationCancel();
                if(spanLink) clearSpanLinkLedger();
                clearDictionarySearch();
                return;
            }
            DetailNavigationResult result;
            result.token=dictionarySearch_.token;
            result.requestToken=dictionarySearch_.requestToken;
            result.session=dictionarySearch_.session;
            result.contextGeneration=dictionarySearch_.contextGeneration;
            result.compositionGeneration=dictionarySearch_.generation;
            result.ordinal=dictionarySearch_.ordinal;
            result.dictionaryId=dictionarySearch_.sourceId;
            result.word=dictionarySearch_.word;
            result.miss=miss;
            if(spanLink && !miss && dictionarySearch_.requiresApplyAck) {
                result.pageToken="span-result-"+std::to_string(dictionarySearch_.session)+"-"+
                    std::to_string(dictionarySearch_.epoch)+"-"+std::to_string(dictionarySearch_.ticket);
                result.revision=dictionarySearch_.ticket;
            }
            if(!miss) { result.id=entry.id.utf8; result.name=entry.name.utf8; result.body=entry.body.utf8; result.resources=entry.resources; }
            const bool sent=detailBridge_->navigationResult(result);
            traceDictionary(miss?"nav_miss":"nav_hit",r.request,dictionarySearch_.ordinal,
                            miss?0:1,1,0,dictionarySearch_.ticket);
            if(spanLink) {
                if(sent && !miss && dictionarySearch_.requiresApplyAck) {
                    DetailDisplayState::AppliedPage page;
                    page.pageToken=result.pageToken; page.displayToken=result.token;
                    page.requestToken=dictionarySearch_.requestToken;
                    page.expectedDictionaryId=entry.id.utf8;
                    page.revision=result.revision;
                    page.epoch=dictionarySearch_.epoch;
                    page.originRequest=dictionarySearch_.spanOriginRequest;
                    page.sourceIndex=dictionarySearch_.spanRootSourceIndex;
                    page.words=dictionarySearch_.chainWords;
                    page.acknowledgedWord=dictionarySearch_.word;
                    auto &pages=detailDisplay_.appliedPages;
                    pages.erase(std::remove_if(pages.begin(),pages.end(),[&](const auto &p) {
                        return p.pageToken==page.pageToken;
                    }),pages.end());
                    if(pages.size()<16) pages.push_back(std::move(page));
                    else clearSpanLinkLedger();
                } else if(!sent || miss) clearSpanLinkLedger();
            } else if(sent && !miss) {
                // The resolved tab becomes selectable for a further traversal;
                // the engine never re-queries by itself.
                detailDisplay_.dictionary=entry.id.utf8;
                if(std::find(detailDisplay_.dictionaryIds.begin(),detailDisplay_.dictionaryIds.end(),entry.id.utf8)==
                   detailDisplay_.dictionaryIds.end())
                    detailDisplay_.dictionaryIds.push_back(entry.id.utf8);
            }
            clearDictionarySearch();
            return;
        }
        return;
}

} // namespace atok
