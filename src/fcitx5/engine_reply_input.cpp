#include "engine.h"
#include "engine_internal_helpers.h"
#include <fcitx/inputpanel.h>
#include <algorithm>
#include <chrono>

namespace atok {
using namespace detail_internal;

void Engine::handlePredictionReply(const Request &q,const Reply &r) {
        if (q.epoch!=epoch_ || q.session!=session_ || !active_ || resetChecking_ || !context_.get() ||
            !context_.get()->hasFocus() || prediction_.inputGeneration!=dictionaryAvailability_.inputGeneration) return;
        auto poison=[this]() {
            prediction_.poisoned=true; prediction_.visible=false; ++candidateGeneration_;
            if(auto *ctx=context_.get()) { ctx->inputPanel().setCandidateList(nullptr); ctx->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel); }
        };
        if (r.type==Snapshot) {
            if (r.session!=q.session || prediction_.snapshotSeen || prediction_.poisoned ||
                !sameSnapshotIdentity(prediction_.expectedSnapshot,r.state)) { poison(); return; }
            prediction_.snapshotSeen=true; prediction_.snapshot=r.state;
            latestSnapshot_=r.state; latestSnapshotValid_=true;
            return;
        }
        if (r.session!=q.session || r.type==Commit || r.type==Forward || r.type==Error || (r.type==Done && r.code)) {
            // E_STATE(3) and E_ENGINE(5) are transient: this one-shot display
            // is discarded, but the next input may query again. E_REQUEST(1)
            // and session-level failures remain permanently disabled so an
            // unsupported worker is not retried on every keystroke.
            if((r.type==Error && r.code!=3 && r.code!=5) || (r.type==Done && r.code==1)) prediction_.disabled=true;
            poison();
            if(r.type==Done) clearPrediction();
            return;
        }
        if (r.type==PredictionReply) {
            if (prediction_.replySeen || prediction_.poisoned || !r.request) { poison(); return; }
            prediction_.replySeen=true; prediction_.requestId=r.request;
            prediction_.revisionHi=r.prediction.revisionHi; prediction_.revisionLo=r.prediction.revisionLo;
            if (r.prediction.visible) { prediction_.candidates=r.prediction.candidates; prediction_.cursor=r.prediction.cursor; prediction_.kind=r.prediction.kind; }
            return;
        }
        if (r.type==Done) {
            if (prediction_.poisoned || !prediction_.snapshotSeen || !prediction_.replySeen || !r.request || r.request!=prediction_.requestId ||
                r.code!=0 || !latestSnapshotValid_ || prediction_.inputGeneration!=dictionaryAvailability_.inputGeneration ||
                !context_.get() || !context_.get()->hasFocus() || !sameSnapshotIdentity(prediction_.snapshot,latestSnapshot_)) { clearPrediction(); return; }
            const bool ordinaryFeedback=std::all_of(prediction_.snapshot.feedback.begin(),prediction_.snapshot.feedback.end(),
                [](uint32_t f){ return f==2; });
            const bool correctionFeedback=measuredCorrectionFeedback(prediction_.snapshot.feedback);
            // The worker's schema-2 kind is authoritative only after reply.
            // Never let a correction-state response masquerade as ordinary
            // abbreviation (or vice versa); all transaction/snapshot guards
            // above remain mandatory for both kinds.
            const bool kindMatches=(prediction_.kind==1 && ordinaryFeedback) ||
                                   (prediction_.kind==2 && correctionFeedback);
            if (prediction_.candidates.empty() || prediction_.cursor>prediction_.candidates.size() ||
                (prediction_.cursor==0 && prediction_.candidates.size()!=1) ||
                !kindMatches) { clearPrediction(); return; }
            prediction_.visible=true; candidatesVisible_=false; ++candidateGeneration_;
            const auto gen=candidateGeneration_; std::weak_ptr<int> life=candidateLifetime_;
            auto state=prediction_.snapshot; state.visible=true; state.total=prediction_.candidates.size(); state.ordinal=0; state.pageStart=0; state.pageOrdinal=prediction_.cursor;
            state.candidates=prediction_.candidates; state.pageOrdinal=prediction_.cursor; state.comments.assign(state.candidates.size(),Text{}); state.detailFlags.clear();
            context_.get()->inputPanel().setCandidateList(std::make_unique<LookupList>(state,
                [this,life,gen](uint32_t,uint32_t ordinal){ if(life.lock()) lookup(gen,8,ordinal); },context_,false,true));
            context_.get()->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
            return;
        }
        if(r.type!=Done) poison();
        return;
}

void Engine::handleInputReply(const Request &q,const Reply &r) {
    if (auxService_ && auxService_->onReply(q,r)) return;
    if (q.internal && r.request && r.request==cancelledInsertRequest_) {
        if (r.type==Done) cancelledInsertRequest_=0;
        return;
    }
    if (q.inputModeQuery && r.type==AuxReply) {
        if (q.epoch!=epoch_ || resetChecking_ || !active_ || q.session!=session_) return;
        if (modeReplySeen_) { client_.abort("duplicate input mode AUX reply"); return; }
        modeReplyBytes_=r.opaqueBytes; modeReplySeen_=true; return;
    }
    if (q.characterTypeQuery && r.type==AuxReply) {
        if (q.epoch!=epoch_ || resetChecking_ || !active_ || q.session!=session_) return;
        if (characterTypeReplySeen_) { client_.abort("duplicate character type AUX reply"); return; }
        characterTypeReplyBytes_=r.opaqueBytes; characterTypeReplySeen_=true; return;
    }
    if (r.type==AuxReply) { client_.abort("unexpected AUX reply outside a routed GUI request"); return; }
    if (r.type==Done && r.code) {
        if (detailInsert_.pending && q.internal) { cancelDetailInsert("internal_request_error"); return; }
        bool expectedOptionalRejection=false;
        if (!q.internal && q.session==session_ && r.session==q.session) {
            if (q.type==Key && r.code==3 && q.payload.size()==12 && !keys_.empty() &&
                keys_.front().wire==std::array<uint32_t,3>{
                    u32(q.payload.data()),u32(q.payload.data()+4),u32(q.payload.data()+8)}) {
                // E_STATE rejects this press; never replay it into the application.
                keys_.pop_front();
                expectedOptionalRejection=true;
            } else if (q.type==Lookup && (r.code==3 || r.code==5) &&
                       q.payload.size()==8 && (u32(q.payload.data())==1 ||
                         u32(q.payload.data())==2 || (u32(q.payload.data())>=4 && u32(q.payload.data())<=7))) {
                expectedOptionalRejection=true;
            } else if (q.type==SelectPrediction && (r.code==1 || r.code==3 || r.code==5) &&
                       q.payload.size()==16 && u32(q.payload.data())==2 &&
                       (u32(q.payload.data()+4) || u32(q.payload.data()+8))) {
                expectedOptionalRejection=true;
            }
        }
        if (expectedOptionalRejection) {
            keyActionSnapshotPending_=false;
            keyActionSnapshot_.windowActions.clear();
            keyActionPreviousSnapshotValid_=false;
            keyActionHideQuerySnapshotValid_=false;
            explainQueryPending_=false;
            if (explainDisplayed_) closeExplainPane("worker_rejected_request");
            clearPrediction();
            hideDetail(DetailReason::WorkerFailure);
            return;
        }
        if (q.type==Key) { keyActionSnapshotPending_=false; keyActionSnapshot_.windowActions.clear(); keyActionHideQuerySnapshotValid_=false; }
        client_.abort("worker rejected request");
        return;
    }
    if (!session_ || r.session!=session_) return; // A destroyed context must never receive late output.
    if (r.type==Snapshot && q.type!=QueryExplain && explainDisplayed_ &&
        (!r.state.focused || !sameSnapshotIdentity(explainExpectedSnapshot_,r.state))) {
        explainQueryPending_=false;
        closeExplainPane("snapshot_changed");
    }
    if (r.type==Snapshot) compositionActive_=!r.state.preedit.utf8.empty() || r.state.visible;
    if(r.type==Snapshot && q.type==Key && r.session==q.session && q.epoch==epoch_ && q.session==session_) {
        if (latestSnapshotValid_) {
            keyActionPreviousSnapshot_=latestSnapshot_;
            keyActionPreviousSnapshotValid_=true;
        } else if (keyActionSnapshot_.focused && keyActionSnapshotSession_==q.session &&
                   keyActionSnapshotEpoch_==q.epoch) {
            // A preceding hidden/empty KEY snapshot is intentionally not kept
            // as latestSnapshot_ by the close path. It is still the relevant
            // comparison point for this next KEY's candidate identity.
            keyActionPreviousSnapshot_=keyActionSnapshot_;
            keyActionPreviousSnapshotValid_=true;
        } else {
            keyActionPreviousSnapshotValid_=false;
        }
        keyActionSnapshot_=r.state; keyActionSnapshotPending_=true;
        keyActionSnapshotSession_=q.session; keyActionSnapshotEpoch_=q.epoch;
    }
    auto *ic=context_.get();
    if (r.type==Snapshot && r.session==session_ && q.epoch==epoch_ && !resetChecking_ && active_) {
        const bool retainedHiddenHeartbeat=detailDisplay_.displayed && detailDisplay_.snapshotValid &&
            !detailDisplay_.snapshot.visible && !r.state.visible &&
            sameDisplayedDetailIdentity(detailDisplay_.snapshot,r.state,detailDisplay_.currentSpan);
        // Hidden heartbeat snapshots normally close the window when conversion
        // identity changes. Only the exact hidden identity captured at display
        // time is retained. A visible snapshot with an empty candidate list is
        // the same user-visible closed state as visible=0 (the protocol permits
        // it). Ordinary visible snapshots keep the retained body until a new
        // valid detail replaces it; kind=0 does not close it.
        if (!r.state.visible || r.state.candidates.empty()) {
            const bool hiddenConversion=!r.state.visible && !r.state.preedit.utf8.empty() &&
                coherentDetailCandidate(r.state,true);
            // A completed conversion can have no candidate page at all. Keep
            // only an authenticated, focused all-current span snapshot for the
            // subsequent explicit End span query. A displayed span survives only
            // the exact identity check above; all other cases close/invalidate.
            const bool hiddenCurrentSpan=!r.state.visible &&
                (coherentCurrentSpan(r.state) || coherentCorrectionSpan(r.state));
            if (retainedHiddenHeartbeat) {
                if(q.type==State) traceDetail("retain",DetailReason::HiddenHeartbeat);
                latestSnapshot_=r.state;
                latestSnapshotValid_=true;
            } else {
                hideDetail(DetailReason::SnapshotHidden);
                if (hiddenConversion || hiddenCurrentSpan) { latestSnapshot_=r.state; latestSnapshotValid_=true; }
            }
        }
        else if (!r.state.focused) hideDetail(DetailReason::SnapshotUnfocused);
    }
    if (q.internal && q.type==Focus) {
        if (r.type!=Snapshot && r.type!=Done) {
            if (detailInsert_.pending) cancelDetailInsert("focus_reply",r.type==Done?0:r.request);
            else client_.abort("unexpected output during reset focus barrier");
        }
        return;
    }
    if (q.internal && resetChecking_ && (q.type==State || (resetCancel_ && q.type==Key))) {
        // Quarantine notices are advisory, including for an internal exact
        // Escape used to cancel reset state.
        if (r.type==InputQuarantined) {
            if (detailInsert_.pending) cancelDetailInsert("quarantined",r.request);
            return;
        }
        if (r.type==Snapshot) {
            if (resetSawState_ || !r.state.focused) {
                if (detailInsert_.pending) cancelDetailInsert("state_gate",r.type==Done?0:r.request);
                else client_.abort("reset requires one focused LE snapshot");
                return;
            }
            resetSawState_=true;
            resetEmpty_=r.state.preedit.utf8.empty() && !r.state.visible;
            if (detailInsert_.pending) {
                const bool identityMatches=q.session==detailInsert_.session &&
                    session_==detailInsert_.session &&
                    epoch_==detailInsert_.epoch && focusGeneration_==detailInsert_.focusGeneration &&
                    detailDisplay_.contextGeneration==detailInsert_.contextGeneration &&
                    detailDisplay_.generation==detailInsert_.compositionGeneration &&
                    detailDisplay_.ordinal==detailInsert_.ordinal &&
                    detailDisplay_.currentSpan==detailInsert_.currentSpan &&
                    detailDisplay_.snapshotValid &&
                    sameSnapshotIdentity(detailInsert_.sourceState,
                        detailInsert_.escapeIssued ? detailDisplay_.snapshot : r.state);
                if (!identityMatches ||
                    (inputQuarantined_ && inputQuarantineSession_==session_)) {
                    cancelDetailInsert("state_identity",r.type==Done?0:r.request);
                    return;
                }
                if (detailInsert_.escapeIssued) {
                    if (!resetEmpty_) {
                        cancelDetailInsert("escape_did_not_clear",r.type==Done?0:r.request);
                        return;
                    }
                    detailInsert_.verifiedState=r.state;
                    detailInsert_.verifiedValid=true;
                } else if (resetEmpty_) {
                    detailInsert_.verifiedState=r.state;
                    detailInsert_.verifiedValid=true;
                }
            }
            if (resetCancel_ && !resetEmpty_) {
                if (detailInsert_.pending)
                    cancelDetailInsert("escape_did_not_clear",r.type==Done?0:r.request);
                return;
            }
            return;
        }
        if (r.type==Done) {
            if (!resetSawState_) {
                if (detailInsert_.pending) cancelDetailInsert("missing_state");
                else client_.abort("reset transaction missing LE snapshot");
                return;
            }
            if (!resetEmpty_) {
                if (detailInsert_.pending && detailInsert_.escapeIssued) {
                    cancelDetailInsert("second_escape_blocked",r.type==Done?0:r.request);
                    return;
                }
                if (resetEscapeAttempts_>=3) {
                    client_.abort("internal Escape did not clear LE composition");
                    return;
                }
                resetCancel_=true; resetSawState_=false;
                if (detailInsert_.pending) detailInsert_.escapeIssued=true;
                ++resetEscapeAttempts_;
                if (!client_.enqueueLifecycleBatch({{Key,session_,integers({27,0xff1b,0}),0,true}})) {
                    if (detailInsert_.pending) cancelDetailInsert("escape_queue_failed");
                    else client_.abort("internal Escape queue failed");
                }
                return;
            }
            resetChecking_=false;
            resetEscapeAttempts_=0;
            clearPanel();
            if (detailInsert_.pending) commitDetailInsert();
            if (handoffCancel_) {
                if (active_) {
                    handoffCancel_=false;
                    client_.enqueueLifecycleBatch({{Focus,session_,integers({1}),epoch_}});
                } else client_.enqueueLifecycleBatch({{Focus,session_,integers({0}),epoch_}});
                return;
            }
            client_.enqueueLifecycleBatch({{Focus,session_,integers({active_ ? 1u : 0u}),epoch_}});
            if (modeReadbackEnabled() && active_ && !modeKnown_ && !modeQueryPending_ &&
                !(auxService_ && auxService_->savePending())) {
                Request q{AuxGet,session_,modeQueryPayload(),epoch_}; q.inputModeQuery=true;
                const bool recoveryReadback=recoveryModeReadbackPending_;
                modeQueryPending_=recoveryReadback
                    ? client_.enqueueAheadRecovery(std::move(q))
                    : client_.enqueue(std::move(q));
                modeQueryEpoch_=modeQueryPending_ ? epoch_ : 0; modeReplySeen_=false; queriedMode_=-1;
                if (modeQueryPending_ && recoveryReadback) {
                    recoveryModeReadbackPending_=false;
                    recoveryCharacterReadbackPending_=true;
                }
                if (!modeQueryPending_) { client_.abort("could not queue post-reset input mode query"); return; }
            } else if (modeReadbackEnabled() && active_ && modeKnown_ && !characterTypeKnown_ &&
                       !characterTypeQueryPending_ && !characterTypeFailed_ &&
                       !(auxService_ && auxService_->savePending())) {
                Request q{AuxGet,session_,characterTypeQueryPayload(),epoch_}; q.characterTypeQuery=true;
                characterTypeQueryPending_=client_.enqueueAhead(std::move(q)); characterTypeQueryEpoch_=characterTypeQueryPending_ ? epoch_ : 0; characterTypeReplySeen_=false; characterTypeReplyBytes_.clear();
                if (!characterTypeQueryPending_) { client_.abort("could not queue post-reset character type query"); return; }
            }
            if (active_) { refreshDetailSettings(); refreshCandidateKeyPolicy(); }
            FCITX_INFO() << "ATOK reset confirmed empty LE state; connection retained; cancelled=" << resetCancel_;
            resetCancel_=false;
            if (modeQueryPending_ || characterTypeQueryPending_ || characterTypeFailed_ || detailSettings_.pending || (auxService_ && auxService_->savePending())) return;
            drainDeferredKeysIfReady();
            return;
        }
        if (detailInsert_.pending) cancelDetailInsert("unexpected_reply",r.type==Done?0:r.request);
        else client_.abort("unexpected output during reset STATE validation");
        return;
    }
    if (q.type==State && r.type==Snapshot && prediction_.visible) {
        if (r.session==session_ && q.session==session_ && q.epoch==epoch_ && active_ && !failed_ &&
            !resetChecking_ && context_.get() && context_.get()->hasFocus() &&
            sameSnapshotIdentity(prediction_.snapshot,r.state)) {
            // Heartbeats may repeat the exact state which authenticated this
            // one-shot prediction. Preserve its panel without refreshing the
            // ticket or issuing another prediction query.
            latestSnapshot_=r.state; latestSnapshotValid_=true;
            return;
        }
        clearPrediction();
    }
    if (r.type==Done) {
        if(q.type==Key) {
            if(explainKeyClosePending_ && q.epoch==epoch_) {
                explainKeyClosePending_=false;
                if(!r.code && keyActionSnapshotPending_ && q.epoch==epoch_ &&
                   sameSnapshotIdentity(explainExpectedSnapshot_,keyActionSnapshot_)) {
                    /* The notification KEY can leave conversion identity
                     * unchanged; keep the independent ExplainView scope alive. */
                } else closeExplainPane("input_changed");
            }
            if(!r.code && keyActionSnapshotPending_ && q.epoch==epoch_ && q.session==session_ &&
               active_ && !resetChecking_ && ic && ic->hasFocus() && keyActionSnapshot_.focused) {
                auto actions=std::move(keyActionSnapshot_.windowActions);
                bool showRequested=false;
                for(const auto &action:actions) {
                    traceDetail("window_action",DetailReason::KeyPress,static_cast<int>(action.kind),action.origin,
                                action.family,action.sequence,detailFetch_.ticket);
                    if(action.origin!=1 || action.sequence<=lastWindowActionSequence_) continue;
                    lastWindowActionSequence_=action.sequence;
                    if(detailSettings_.mode!=DetailMode::Manual && detailSettings_.mode!=DetailMode::Automatic) continue;
                    if(action.kind==3) {
                        // A product HIDE is a detail-window close. It must not
                        // keep the independent explanation feature disabled by
                        // an earlier optional-query failure: the same KEY still
                        // owns one fresh q25 attempt.
                        explainDisabled_=false;
                        // A product HIDE can accompany the first visible
                        // snapshot for a newly selected candidate.  That closes
                        // the old window, but must not discard the authenticated
                        // snapshot needed by the automatic first-display path.
                        // A HIDE for the same conversion identity remains an
                        // explicit close and is never reopened.
                        const bool newCandidate=keyActionPreviousSnapshotValid_ &&
                            coherentDetailCandidate(keyActionSnapshot_,false) &&
                            (!coherentDetailCandidate(keyActionPreviousSnapshot_,true) ||
                             keyActionPreviousSnapshot_.preedit.utf8!=keyActionSnapshot_.preedit.utf8 ||
                             keyActionPreviousSnapshot_.ordinal!=keyActionSnapshot_.ordinal ||
                             snapshotPageKey(keyActionPreviousSnapshot_)!=snapshotPageKey(keyActionSnapshot_));
                        const auto authenticated=keyActionSnapshot_;
                        hideDetail(DetailReason::SnapshotHidden);
                        if(newCandidate) {
                            latestSnapshot_=authenticated; latestSnapshotValid_=true;
                        } else {
                            // The HIDE closes the viewer. The same KEY's snapshot
                            // remains the authority for the independent q23/q25
                            // queries, evaluated after detail handling so this
                            // close cannot auto-reopen the window.
                            keyActionHideQuerySnapshot_=authenticated;
                            keyActionHideQuerySnapshotValid_=true;
                        }
                        continue;
                    }
                    if(action.kind==2) {
                        keyActionHideQuerySnapshotValid_=false;
                        traceDetail("window_next_gate",DetailReason::KeyPress,detailDisplay_.displayed?1:0,
                                    detailDisplay_.snapshotValid?1u:0u,detailDisplay_.ordinal,action.sequence,detailFetch_.ticket);
                        if(detailDisplay_.displayed && detailBridge_ && detailDisplay_.snapshotValid &&
                           sameSnapshotIdentity(detailDisplay_.snapshot,keyActionSnapshot_))
                            detailBridge_->next(session_,detailDisplay_.contextGeneration,detailDisplay_.generation,detailDisplay_.ordinal,detailDisplay_.dictionary,detailDisplay_.currentSpan);
                        continue;
                    }
                    if(action.kind==1) {
                        keyActionHideQuerySnapshotValid_=false;
                        if(detailBridge_ && !detailBridge_->enabled() &&
                           detailBridge_->recoverableFailure()) {
                            const auto now=std::chrono::duration_cast<std::chrono::nanoseconds>(
                                std::chrono::steady_clock::now().time_since_epoch()).count();
                            constexpr uint64_t restartCooldownNs=1000000000ULL;
                            if(lastDetailHelperRestartNs_==0 ||
                               (now>=static_cast<int64_t>(lastDetailHelperRestartNs_) &&
                                uint64_t(now)-lastDetailHelperRestartNs_>=restartCooldownNs)) {
                                lastDetailHelperRestartNs_=static_cast<uint64_t>(now);
                                hideDetail(DetailReason::HelperUnavailable);
                                explainQueryPending_=false;
                                explainDisplayed_=false;
                                explainAppliedRevision_=0;
                                explainAppliedSession_=0;
                                pendingExplain_=ExplainData{};
                                if(ensureDetailBridge()) {
                                    latestSnapshot_=keyActionSnapshot_;
                                    latestSnapshotValid_=true;
                                }
                            }
                        }
                        // A live snapshot already shown by this producer: the
                        // SHOW notification selects its tab instead of being
                        // discarded or re-fetched.
                        if(detailDisplay_.displayed && detailBridge_ && detailBridge_->enabled() &&
                           detailDisplay_.snapshotValid &&
                           sameSnapshotIdentity(detailDisplay_.snapshot,keyActionSnapshot_)) {
                            const auto selected=std::find(detailDisplay_.dictionaryIds.begin(),detailDisplay_.dictionaryIds.end(),
                                                          action.selectedDictionaryId);
                            const auto targetDictionaryId=selected!=detailDisplay_.dictionaryIds.end()
                                ? action.selectedDictionaryId : std::string{};
                            detailBridge_->selectDetail(session_,detailDisplay_.contextGeneration,
                                detailDisplay_.generation,detailDisplay_.ordinal,detailDisplay_.dictionary,
                                detailDisplay_.currentSpan,action.family,targetDictionaryId);
                            continue;
                        }
                        if(detailDisplay_.displayed || !detailBridge_ || !detailBridge_->enabled() ||
                           !(coherentDetailCandidate(keyActionSnapshot_,true) ||
                              (!keyActionSnapshot_.visible && (coherentCurrentSpan(keyActionSnapshot_) ||
                               coherentCorrectionSpan(keyActionSnapshot_))))) continue;
                        if(showRequested) {
                            if(!action.selectedDictionaryId.empty()) detailDisplay_.preferredDictionary=action.selectedDictionaryId;
                            requestDetailSelection(action.family,action.selectedDictionaryId,keyActionSnapshot_);
                            continue;
                        }
                        showRequested=true;
                        detailDisplay_.preferredDictionary=action.selectedDictionaryId;
                        latestSnapshot_=keyActionSnapshot_; latestSnapshotValid_=true;
                        detailFetch_.immediateRequested=true;
                        if(!keyActionSnapshot_.visible && (coherentCurrentSpan(keyActionSnapshot_) ||
                           coherentCorrectionSpan(keyActionSnapshot_))) {
                            const SnapshotData authenticatedSpan=keyActionSnapshot_;
                            clearDetailFetch(); latestSnapshot_=authenticatedSpan; latestSnapshotValid_=true;
                            detailFetch_.currentSpanPending=true; detailFetch_.spanSnapshotSeen=false; detailFetch_.spanReplySeen=false;
                            detailFetch_.spanExpectedPreedit=latestSnapshot_.preedit.utf8;
                            detailFetch_.spanExpectedCaret=latestSnapshot_.cursor;
                            detailFetch_.spanInputGeneration=dictionaryAvailability_.inputGeneration;
                            detailFetch_.ticket=++compositionGeneration_; detailDisplay_.contextGeneration=epoch_;
                            clearSpanLinkLedger();
                            const auto type=coherentCorrectionSpan(latestSnapshot_)?QueryCurrentSpanCache:QueryCurrentSpan;
                            const std::uint32_t spanSchema=
                                type==QueryCurrentSpanCache ? 2u : 1u;
                            Request span{type,session_,type==QueryCurrentSpanCache ?
                                integers({spanSchema,1u}) : integers({2u,1u}),epoch_};
                            span.auxTag=detailFetch_.ticket;
                            if(!client_.enqueue(std::move(span))) clearDetailFetch();
                        } else {
                            if(!detailFetch_.queryPending) scheduleDetailRetry();
                            if(detailFetch_.queryTimer) { detailFetch_.queryTimer->setTime(fcitx::now(CLOCK_MONOTONIC)); detailFetch_.queryTimer->setOneShot(); }
                        }
                        if(detailFetch_.currentSpanPending || detailFetch_.queryPending)
                            requestDetailSelection(action.family,action.selectedDictionaryId,keyActionSnapshot_);
                    }
                }
            }
            keyActionSnapshotPending_=false; keyActionSnapshot_.windowActions.clear();
            keyActionPreviousSnapshotValid_=false;
        }
        // A key accepted just before focus-out can produce a composition only
        // when its serialized reply reaches the client. If focus-out's
        // FOCUS=0 was already queued, re-enter the verified cancellation path
        // here rather than mistaking that barrier for an empty handoff.
        if (q.type==Focus && !active_ && q.payload.size()==4 &&
            u32(q.payload.data())==0 && compositionActive_ && ic &&
            !ic->capabilityFlags().test(fcitx::CapabilityFlag::Preedit) && created_ &&
            !resetChecking_ && client_.alive() && !modeQueryPending_ &&
            !(auxService_ && auxService_->savePending())) {
            handoffCancel_=true; resetChecking_=true; resetEmpty_=false;
            resetCancel_=false; resetSawState_=false;
            resetEscapeAttempts_=0;
            client_.enqueueLifecycleBatch({{Focus,session_,integers({1}),0,true},
                                           {State,session_,{},0,true}});
            return;
        }
        if (q.type==Focus && r.type==Done && !r.code && r.session==q.session &&
            !active_ && !compositionActive_ && q.payload.size()==4 &&
            u32(q.payload.data())==0 && created_ && client_.alive() && !resetChecking_) {
            handoffReady_=true;
            handoffCancel_=false;
            tryResumePendingHandoff();
        }
        if (q.type==Create) {
            created_=true;
            restartAuxAfterRecovery();
            if (active_) refreshCandidateKeyPolicy();
            drainDeferredKeysIfReady();
        }
        if (q.type==Key && !q.internal && !keys_.empty()) keys_.pop_front();
        if (q.inputModeQuery) {
            if (q.epoch!=epoch_ || resetChecking_ || !active_ || !ic || !ic->hasFocus() || q.session!=session_) {
                if (modeQueryEpoch_==q.epoch) { modeQueryPending_=false; modeKnown_=false; modeQueryEpoch_=0; } return;
            }
            if (!modeReplySeen_ || !decodeInputMode(modeReplyBytes_,queriedMode_) ||
                (queriedMode_!=0 && queriedMode_!=1)) { client_.abort("input mode query missing valid LE AUX reply"); return; }
            modeReplyBytes_.clear();
            kanaMode_=queriedMode_==1; modeKnown_=true; modeQueryPending_=false; modeQueryEpoch_=0;
            characterTypeKnown_=false; characterTypeFailed_=false;
            Request character{AuxGet,session_,characterTypeQueryPayload(),epoch_}; character.characterTypeQuery=true;
            const bool recoveryReadback=recoveryCharacterReadbackPending_;
            characterTypeQueryPending_=recoveryReadback
                ? client_.enqueueAheadRecovery(std::move(character))
                : client_.enqueueAhead(std::move(character));
            characterTypeQueryEpoch_=characterTypeQueryPending_ ? epoch_ : 0;
            characterTypeReplySeen_=false; characterTypeReplyBytes_.clear();
            if(characterTypeQueryPending_&&recoveryReadback)
                recoveryCharacterReadbackPending_=false;
            if (!characterTypeQueryPending_) { client_.abort("could not queue character type readback"); return; }
        }
        if (q.characterTypeQuery) {
            if (q.epoch!=epoch_ || resetChecking_ || !active_ || !ic || !ic->hasFocus() || q.session!=session_) {
                if (characterTypeQueryEpoch_==q.epoch) { characterTypeQueryPending_=false; characterTypeQueryEpoch_=0; } return;
            }
            bool alphabet=false;
            if (!characterTypeReplySeen_ || !decodeCharacterType(characterTypeReplyBytes_,1,alphabet)) {
                characterTypeQueryPending_=false; characterTypeQueryEpoch_=0; characterTypeFailed_=true; deferredKeys_.clear();
                client_.abort("character type query missing valid LE AUX reply");
                return;
            }
            characterTypeReplyBytes_.clear(); alphabetCharacterType_=alphabet; characterTypeKnown_=true;
            characterTypeQueryPending_=false; characterTypeQueryEpoch_=0;
            if(recoveryKeyRebasePending_) {
                rebaseQueuedKeysAfterRecovery();
                if(!client_.alive()) return;
            }
        }
        if (q.inputModeQuery || q.characterTypeQuery) drainDeferredKeysIfReady();
        maybeQueryDetail(q);
        // A HIDE notification belongs to the detail window only. Restore the
        // authenticated snapshot after detail handling, before the optional
        // correction/explanation queries, so Home/q23 tooltips are not
        // suppressed by the close. Same-identity HIDE never reaches the
        // detail auto-open path above.
        if (keyActionHideQuerySnapshotValid_) {
            keyActionHideQuerySnapshotValid_=false;
            if (q.epoch==epoch_ && q.session==session_ && active_ && !resetChecking_ &&
                ic && ic->hasFocus() && keyActionHideQuerySnapshot_.focused) {
                latestSnapshot_=keyActionHideQuerySnapshot_;
                latestSnapshotValid_=true;
            }
        }
        maybeQueryPrediction(q);
        maybeQueryExplain(q);
        if (!detailSettings_.attempted && !detailSettings_.pending && !compositionActive_)
            queueDetailSettingsProbe();
        return;
    }
    if (r.type==Forward) {
        if (detailInsert_.pending && q.internal) {
            cancelDetailInsert("internal_forward",r.request);
            return;
        }
        if (q.type!=Key || q.session!=session_ || keys_.empty()) {
            client_.abort("unexpected FORWARD without pending KEY"); return;
        }
        if (keys_.front().forwarded || keys_.front().wire!=r.key) {
            client_.abort("unexpected FORWARD key mismatch"); return;
        }
        auto &key=keys_.front(); key.forwarded=true;
        if (ic && q.epoch==epoch_ && !resetChecking_ && active_ && ic->hasFocus()) forwardRawKey(ic,key.raw,false,key.time);
    } else if (r.type==Commit) {
        if (traceLifecycle_ && (q.epoch!=epoch_ || resetChecking_))
            FCITX_INFO() << "ATOK discarded stale COMMIT session=" << q.session << " epoch=" << q.epoch;
        if (ic && q.epoch==epoch_ && !resetChecking_ && active_ && ic->hasFocus()) {
            clearPrediction(); ic->commitString(r.text.utf8);
            // Commit is a genuine close boundary.  Moving between candidates
            // never reaches here.
            hideDetail(DetailReason::Commit);
        }
    } else if (r.type==Snapshot && q.epoch==epoch_ && !resetChecking_ && ic && active_ && ic->hasFocus() && r.state.focused) {
        if (q.type!=State) {
            latestSnapshot_=r.state; latestSnapshotValid_=true;
            // A schema-1/flagless snapshot rebuilds the candidate list without
            // the electronic marker. Do not let the page dedupe suppress the
            // fresh availability read that restores it.
            if (r.state.detailFlags.empty() && !r.state.candidates.empty())
                dictionaryAvailability_.lastPage.clear();
        }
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
        if (ic->capabilityFlags().test(fcitx::CapabilityFlag::Preedit)) {
            ic->inputPanel().setPreedit(fcitx::Text());
            ic->inputPanel().setClientPreedit(text);
        } else {
            ic->inputPanel().setClientPreedit(fcitx::Text());
            ic->inputPanel().setPreedit(text);
        }
        showCandidates(r.state);
        ic->updatePreedit(); ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
        if(q.type!=State) requestDictionaryAvailability();
    }
}

} // namespace atok
