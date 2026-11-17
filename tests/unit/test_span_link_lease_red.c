/* Root leases must preserve one-shot compatibility and revalidate after LE work. */
#define main span_link_host_existing_main
#include "test_span_link_host.c"
#undef main

static const host_span_link_publish_token lease_token={
    HOST_SPAN_LINK_PUBLISH_TOKEN_MAGIC,0,1,1,1
};

/* Re-arms the current-span grant the same way a fresh key transaction would,
 * so capture_begin/publish can run a second time in the same synthetic state. */
static void arm_grant(void)
{
    atok_adapter *a=&S->ui;
    a->electronic_key_granted=1;
    a->electronic_key_granted_generation=a->electronic_key_generation;
    a->electronic_key_metadata_revision=a->electronic_metadata_revision;
    a->electronic_key_body_revision=a->electronic_body_revision;
    a->electronic_key_selected=a->electronic_selected;
}
static int published_root(host_correction_capture *proof,host_span_link_lease *lease)
{
    setup();
    if(!capture(proof))return 0;
    if(host_span_link_publish_root(S,proof,&lease_token)<0)return 0;
    host_correction_clear(proof);
    return host_span_link_lease_acquire(S,lease)==0 && lease->valid;
}

static int lease_roundtrip(void)
{
    host_correction_capture proof={0},a={0},b={0};
    host_span_link_lease lease={0};
    setup();
    int ok=capture(&proof) &&
        host_span_link_publish_root(S,&proof,&lease_token)==0;
    host_correction_clear(&proof);
    ok=ok && host_span_link_lease_acquire(S,&lease)==0 &&
        host_span_link_lease_capture(S,&lease,&a)==0 && a.active &&
        S->span_link_root.valid;
    IMText w=word(),p=path0();
    event_mode=5;expected_seq=91;
    ok=ok && host_span_link_search(S,&a,91,&w,&p,0)==HOST_SPAN_LINK_EXACT;
    prep_mode=0;expected_seq=92;
    ok=ok && host_span_link_restore_root(S,&a,92,0)==HOST_SPAN_LINK_EXACT &&
        S->ui.electronic_metadata_revision>S->span_link_root.metadata_revision &&
        S->ui.electronic_body_revision>S->span_link_root.body_revision &&
        host_span_link_lease_revalidate(S,&lease)==0 &&
        host_span_link_lease_capture(S,&lease,&b)==0 && b.active;
    S->ui.preedit.data[0]='z';
    ok=ok && host_span_link_lease_revalidate(S,&lease)<0 &&
        !lease.valid && !S->span_link_root.valid;
    if(!ok) fprintf(stderr,"RED lease revalidation after restore\n");
    host_correction_clear(&a);host_correction_clear(&b);
    host_span_link_lease_clear(&lease);
    done(&proof);
    return !ok;
}

static int lease_preserves_oneshot(void)
{
    host_correction_capture proof={0},a={0},b={0};
    host_span_link_lease lease={0};
    setup();
    int ok=capture(&proof) && host_span_link_publish_root(S,&proof,&lease_token)==0;
    host_correction_clear(&proof);
    ok=ok && host_span_link_lease_acquire(S,&lease)==0 &&
       host_span_link_lease_capture(S,&lease,&a)==0 && S->span_link_root.valid &&
       host_span_link_capture_root(S,&b)==0 && !S->span_link_root.valid &&
       host_span_link_lease_revalidate(S,&lease)<0 && !lease.valid;
    if(!ok) fprintf(stderr,"RED lease preserves one-shot\n");
    host_correction_clear(&a);host_correction_clear(&b);
    host_span_link_lease_clear(&lease);
    done(&proof);
    return !ok;
}

static int lease_rejects_output_overflow(void)
{
    host_correction_capture proof={0};
    host_span_link_lease lease={0};
    int ok=published_root(&proof,&lease);
    S->output_sequence_overflow=1;
    ok=ok && host_span_link_lease_revalidate(S,&lease)<0 &&
       !lease.valid && !S->span_link_root.valid;
    host_span_link_invalidate(S);
    host_span_link_lease_clear(&lease);
    done(&proof);
    if(!ok) fprintf(stderr,"RED lease output overflow\n");
    return !ok;
}

/* A pending key grant is an unfinished key transaction.  The one-shot root
 * gate refuses it; a lease must not quietly revalidate around it. */
static int lease_rejects_pending_grant(void)
{
    host_correction_capture proof={0};
    host_span_link_lease lease={0};
    int ok=published_root(&proof,&lease);
    arm_grant();
    ok=ok && host_span_link_lease_revalidate(S,&lease)<0 &&
       !lease.valid && !S->span_link_root.valid;
    host_span_link_invalidate(S);
    host_span_link_lease_clear(&lease);
    done(&proof);
    if(!ok) fprintf(stderr,"RED lease pending key grant\n");
    return !ok;
}

/* A failed lease acquisition must not leave a half-valid lease behind. */
static int lease_acquire_failure_clears(void)
{
    host_correction_capture proof={0};
    host_span_link_lease stale={0};
    setup();
    stale.session_id=S->id;stale.generation=1;stale.valid=1;
    int ok=host_span_link_lease_acquire(S,&stale)<0 && !stale.valid;
    if(!ok) fprintf(stderr,"RED lease acquire failure stale=%d\n",stale.valid);
    done(&proof);
    return !ok;
}

/* Normalized restore (empty prefix -> LE republishes the preedit head) is a
 * proven success in the existing root contract; it must not destroy the root. */
static int lease_after_normalized_restore(void)
{
    host_correction_capture proof={0},a={0};
    host_span_link_lease lease={0};
    int ok=published_root(&proof,&lease);
    IMText w=word(),p=path0();
    ok=ok && host_span_link_lease_capture(S,&lease,&a)==0;
    event_mode=5;expected_seq=111;
    ok=ok && host_span_link_search(S,&a,111,&w,&p,0)==HOST_SPAN_LINK_EXACT;
    prep_mode=1;expected_seq=112;
    ok=ok && host_span_link_restore_root(S,&a,112,0)==HOST_SPAN_LINK_NORMALIZED &&
       is_text(&S->ui.electronic_lookup_prefix,"a") &&
       host_span_link_lease_revalidate(S,&lease)==0 &&
       lease.valid && S->span_link_root.valid;
    if(!ok) fprintf(stderr,"RED lease after normalized restore\n");
    host_correction_clear(&a);
    host_span_link_invalidate(S);
    host_span_link_lease_clear(&lease);
    done(&proof);
    return !ok;
}

/* A prefix that is not a valid normalization is a real drift. */
static int lease_rejects_invalid_prefix_restore(void)
{
    host_correction_capture proof={0},a={0};
    host_span_link_lease lease={0};
    int ok=published_root(&proof,&lease);
    IMText w=word(),p=path0();
    ok=ok && host_span_link_lease_capture(S,&lease,&a)==0;
    event_mode=5;expected_seq=113;
    ok=ok && host_span_link_search(S,&a,113,&w,&p,0)==HOST_SPAN_LINK_EXACT;
    prep_mode=2;expected_seq=114;
    ok=ok && host_span_link_restore_root(S,&a,114,0)==HOST_SPAN_LINK_RESTORE_FAILED &&
       host_span_link_lease_revalidate(S,&lease)<0 &&
       !lease.valid && !S->span_link_root.valid;
    if(!ok) fprintf(stderr,"RED lease invalid prefix restore\n");
    host_correction_clear(&a);
    host_span_link_invalidate(S);
    host_span_link_lease_clear(&lease);
    done(&proof);
    return !ok;
}

/* Several captures from one lease must not reuse BasicAux sequence numbers. */
static int lease_sequence_not_reused(void)
{
    host_correction_capture proof={0},a={0},b={0};
    host_span_link_lease lease={0};
    int ok=published_root(&proof,&lease);
    IMText w=word(),p=path0();
    ok=ok && host_span_link_lease_capture(S,&lease,&a)==0;
    event_mode=5;expected_seq=121;
    ok=ok && host_span_link_search(S,&a,121,&w,&p,0)==HOST_SPAN_LINK_EXACT;
    prep_mode=0;expected_seq=122;
    ok=ok && host_span_link_restore_root(S,&a,122,0)==HOST_SPAN_LINK_EXACT;
    unsigned before_events=events,before_searches=search_calls;
    /* search used 121 and the restore used 122 plus its prepare 123. */
    ok=ok && host_span_link_lease_capture(S,&lease,&b)==0 &&
       b.span_link_sequence_valid && b.span_link_sequence_high_water>=123;
    event_mode=5;expected_seq=124;
    ok=ok && host_span_link_search(S,&b,121,&w,&p,0)==HOST_SPAN_LINK_ERROR &&
       host_span_link_search(S,&b,122,&w,&p,0)==HOST_SPAN_LINK_ERROR &&
       host_span_link_search(S,&b,123,&w,&p,0)==HOST_SPAN_LINK_ERROR &&
       events==before_events && search_calls==before_searches;
    ok=ok && host_span_link_search(S,&b,124,&w,&p,0)==HOST_SPAN_LINK_EXACT &&
       events==before_events+1;
    prep_mode=0;expected_seq=125;
    ok=ok && host_span_link_restore_root(S,&b,125,0)==HOST_SPAN_LINK_EXACT &&
       !bad_frame;
    if(!ok) fprintf(stderr,"RED lease sequence reuse hi=%u valid=%d events=%u/%u\n",
                    b.span_link_sequence_high_water,b.span_link_sequence_valid,
                    events,before_events);
    host_correction_clear(&a);host_correction_clear(&b);
    host_span_link_invalidate(S);
    host_span_link_lease_clear(&lease);
    done(&proof);
    return !ok;
}

/* One-shot consumption after a verified lease restore retains sequence history. */
static int oneshot_inherits_lease_sequence(void)
{
    host_correction_capture proof={0},a={0},b={0};
    host_span_link_lease lease={0};
    int ok=published_root(&proof,&lease);
    IMText w=word(),p=path0();
    ok=ok && host_span_link_lease_capture(S,&lease,&a)==0;
    event_mode=5;expected_seq=201;
    ok=ok && host_span_link_search(S,&a,201,&w,&p,0)==HOST_SPAN_LINK_EXACT;
    prep_mode=0;expected_seq=202;
    ok=ok && host_span_link_restore_root(S,&a,202,0)==HOST_SPAN_LINK_EXACT &&
       host_span_link_capture_root(S,&b)==0 &&
       b.span_link_sequence_valid && b.span_link_sequence_high_water>=203;
    unsigned before=events;
    ok=ok && host_span_link_search(S,&b,201,&w,&p,0)==HOST_SPAN_LINK_ERROR &&
       host_span_link_search(S,&b,202,&w,&p,0)==HOST_SPAN_LINK_ERROR &&
       host_span_link_search(S,&b,203,&w,&p,0)==HOST_SPAN_LINK_ERROR &&
       events==before;
    event_mode=5;expected_seq=204;
    ok=ok && host_span_link_search(S,&b,204,&w,&p,0)==HOST_SPAN_LINK_EXACT &&
       !bad_frame;
    if(!ok)fprintf(stderr,"RED oneshot sequence hi=%u valid=%d\n",
                   b.span_link_sequence_high_water,b.span_link_sequence_valid);
    host_correction_clear(&a);host_correction_clear(&b);
    host_span_link_lease_clear(&lease);done(&proof);
    return !ok;
}

static int lease_outstanding_captures_reject_old_sequence(void)
{
    host_correction_capture proof={0},a={0},b={0};
    host_span_link_lease lease={0};
    int ok=published_root(&proof,&lease);
    IMText w=word(),p=path0();
    ok=ok && host_span_link_lease_capture(S,&lease,&a)==0 &&
       host_span_link_lease_capture(S,&lease,&b)==0;
    event_mode=5;expected_seq=211;
    ok=ok && host_span_link_search(S,&a,211,&w,&p,0)==HOST_SPAN_LINK_EXACT;
    prep_mode=0;expected_seq=212;
    ok=ok && host_span_link_restore_root(S,&a,212,0)==HOST_SPAN_LINK_EXACT;
    unsigned before=events;
    ok=ok && host_span_link_search(S,&b,211,&w,&p,0)==HOST_SPAN_LINK_ERROR &&
       events==before;
    event_mode=5;expected_seq=214;
    ok=ok && host_span_link_search(S,&b,214,&w,&p,0)==HOST_SPAN_LINK_EXACT &&
       !bad_frame;
    if(!ok)fprintf(stderr,"RED outstanding captures events=%u before=%u\n",events,before);
    host_correction_clear(&a);host_correction_clear(&b);
    host_span_link_invalidate(S);host_span_link_lease_clear(&lease);done(&proof);
    return !ok;
}

static int lease_same_handle_double_acquire(void)
{
    host_correction_capture proof={0},owned={0};
    host_span_link_lease lease={0};
    int ok=published_root(&proof,&lease);
    int rc=host_span_link_lease_acquire(S,&lease);
    ok=ok && rc<0 && lease.valid && S->span_link_root.valid &&
       host_span_link_lease_capture(S,&lease,&owned)==0;
    if(!ok)fprintf(stderr,"RED same handle acquire rc=%d valid=%d\n",rc,lease.valid);
    host_correction_clear(&owned);host_span_link_invalidate(S);
    host_span_link_lease_clear(&lease);done(&proof);
    return !ok;
}

static int lease_rejects_observed_output(void)
{
    host_correction_capture proof={0};
    host_span_link_lease lease={0};
    int ok=published_root(&proof,&lease);
    host_output_observed(S,ATOK_COMMIT,NULL);
    ok=ok && host_span_link_lease_revalidate(S,&lease)<0 &&
       !lease.valid && !S->span_link_root.valid;
    if(!ok)fprintf(stderr,"RED observed output valid=%d root=%d\n",
                   lease.valid,S->span_link_root.valid);
    host_span_link_invalidate(S);host_span_link_lease_clear(&lease);done(&proof);
    return !ok;
}

static int oneshot_rejects_unattributed_drift(int kind)
{
    host_correction_capture proof={0},a={0},b={0};
    host_span_link_lease lease={0};
    int ok=published_root(&proof,&lease);
    IMText w=word(),p=path0();
    ok=ok && host_span_link_lease_capture(S,&lease,&a)==0;
    event_mode=5;expected_seq=221;
    ok=ok && host_span_link_search(S,&a,221,&w,&p,0)==HOST_SPAN_LINK_EXACT;
    prep_mode=0;expected_seq=222;
    ok=ok && host_span_link_restore_root(S,&a,222,0)==HOST_SPAN_LINK_EXACT;
    if(kind==0)++S->ui.electronic_metadata_revision;
    else if(kind==1)++S->ui.electronic_body_revision;
    else host_output_observed(S,ATOK_COMMIT,NULL);
    ok=ok && host_span_link_capture_root(S,&b)<0 &&
       !S->span_link_root.valid && !b.active && !bad_frame;
    if(!ok)fprintf(stderr,"RED oneshot drift kind=%d\n",kind);
    host_correction_clear(&a);host_correction_clear(&b);
    host_span_link_invalidate(S);host_span_link_lease_clear(&lease);
    done(&proof);return !ok;
}

static int lease_release_allows_new_owner(void)
{
    host_correction_capture proof={0},owned={0};
    host_span_link_lease first={0},second={0};
    int ok=published_root(&proof,&first);
    ok=ok && host_span_link_lease_release(S,&first)==0 && !first.valid &&
       S->span_link_root.valid && !S->span_link_root.lease_held &&
       host_span_link_lease_acquire(S,&second)==0 &&
       host_span_link_lease_capture(S,&second,&owned)==0;
    if(!ok)fprintf(stderr,"RED lease release and reacquire\n");
    host_correction_clear(&owned);host_span_link_invalidate(S);
    host_span_link_lease_clear(&first);host_span_link_lease_clear(&second);
    done(&proof);return !ok;
}

static int stale_capture_rejected(int reset_session)
{
    host_correction_capture proof={0},proof2={0},stale={0},fresh={0};
    host_span_link_lease old={0},current={0};
    int ok=published_root(&proof,&old);
    uint64_t gen=old.generation,nonce=old.nonce;
    ok=ok && host_span_link_lease_capture(S,&old,&stale)==0;
    if(reset_session) {
        host_span_link_invalidate(S);host_span_link_lease_clear(&old);
        done(&proof);setup();
    } else arm_grant();
    ok=ok && capture(&proof2) &&
       host_span_link_publish_root(S,&proof2,&lease_token)==0;
    host_correction_clear(&proof2);
    ok=ok && S->span_link_root.valid && S->span_link_root.nonce!=nonce &&
       (reset_session ? S->span_link_root.generation==gen :
                        S->span_link_root.generation!=gen) &&
       host_span_link_lease_acquire(S,&current)==0 &&
       host_span_link_lease_capture(S,&current,&fresh)==0;
    unsigned before=events;
    IMText w=word(),p=path0();event_mode=5;expected_seq=1;
    host_span_link_result rc=host_span_link_search(S,&stale,1,&w,&p,0);
    ok=ok && rc==HOST_SPAN_LINK_ERROR && events==before &&
       S->span_link_root.valid && !bad_frame;
    if(!ok)fprintf(stderr,"RED stale capture reset=%d rc=%d events=%u/%u\n",
                   reset_session,rc,events,before);
    host_correction_clear(&stale);host_correction_clear(&fresh);
    host_span_link_invalidate(S);host_span_link_lease_clear(&old);
    host_span_link_lease_clear(&current);
    if(reset_session)done(&proof2);else done(&proof);
    return !ok;
}

static int alias_rejection_preserves_owner(int release)
{
    host_correction_capture proof={0},owned={0};
    host_span_link_lease lease={0},fresh={0};
    int ok=published_root(&proof,&lease);
    host_session alias=*S;
    int rc=release?host_span_link_lease_release(&alias,&lease):
                   host_span_link_lease_revalidate(&alias,&lease);
    int recoverable=(lease.valid&&host_span_link_lease_revalidate(S,&lease)==0)||
                    (!S->span_link_root.lease_held &&
                     host_span_link_lease_acquire(S,&fresh)==0);
    ok=ok && rc<0 && S->span_link_root.valid && recoverable;
    if(lease.valid)ok=ok && host_span_link_lease_capture(S,&lease,&owned)==0;
    if(!ok)fprintf(stderr,"RED alias owner release=%d rc=%d handle=%d held=%d\n",
                   release,rc,lease.valid,S->span_link_root.lease_held);
    host_correction_clear(&owned);host_span_link_invalidate(S);
    host_span_link_lease_clear(&lease);host_span_link_lease_clear(&fresh);
    done(&proof);return !ok;
}

static int invalidated_root_revokes_capture(void)
{
    host_correction_capture proof={0},owned={0};
    host_span_link_lease lease={0};
    int ok=published_root(&proof,&lease) &&
       host_span_link_lease_capture(S,&lease,&owned)==0;
    host_output_observed(S,ATOK_COMMIT,NULL);
    ok=ok && host_span_link_lease_revalidate(S,&lease)<0 &&
       !S->span_link_root.valid;
    unsigned before=events;
    IMText w=word(),p=path0();event_mode=5;expected_seq=231;
    host_span_link_result search=host_span_link_search(S,&owned,231,&w,&p,0);
    host_span_link_result restore=host_span_link_restore_root(S,&owned,232,0);
    ok=ok && search==HOST_SPAN_LINK_ERROR && restore==HOST_SPAN_LINK_ERROR &&
       events==before;
    if(!ok)fprintf(stderr,"RED revoked capture search=%d restore=%d events=%u/%u\n",
                   search,restore,events,before);
    host_correction_clear(&owned);host_span_link_invalidate(S);
    host_span_link_lease_clear(&lease);done(&proof);return !ok;
}

static int released_lease_copy_is_rejected(void)
{
    host_correction_capture proof={0},owned={0};
    host_span_link_lease lease={0},next={0};
    int ok=published_root(&proof,&lease);
    host_span_link_lease copy=lease;
    ok=ok && host_span_link_lease_release(S,&lease)==0 && !lease.valid &&
       S->span_link_root.valid && !S->span_link_root.lease_held;
    int rc=host_span_link_lease_revalidate(S,&copy);
    ok=ok && rc<0 && host_span_link_lease_capture(S,&copy,&owned)<0 &&
       !owned.active && S->span_link_root.valid;
    copy= (host_span_link_lease){0};
    ok=ok && host_span_link_lease_acquire(S,&next)==0;
    /* Keep a copy of the released owner across acquisition of a new owner. */
    host_span_link_lease stale=next;
    ok=ok && host_span_link_lease_release(S,&next)==0 &&
       host_span_link_lease_acquire(S,&next)==0 &&
       host_span_link_lease_revalidate(S,&stale)<0 &&
       host_span_link_lease_capture(S,&next,&owned)==0;
    if(!ok)fprintf(stderr,"RED released lease copy rc=%d held=%d\n",
                   rc,S->span_link_root.lease_held);
    host_correction_clear(&owned);host_span_link_invalidate(S);
    host_span_link_lease_clear(&lease);host_span_link_lease_clear(&copy);
    host_span_link_lease_clear(&next);host_span_link_lease_clear(&stale);
    done(&proof);return !ok;
}

static int lease_stale_generation_preserves_new_root(void)
{
    host_correction_capture proof={0},proof2={0},fresh_capture={0};
    host_span_link_lease stale={0},fresh={0};
    int ok=published_root(&proof,&stale);
    uint64_t gen1=stale.generation;
    arm_grant();
    ok=ok && capture(&proof2) && host_span_link_publish_root(S,&proof2,&lease_token)==0;
    host_correction_clear(&proof2);
    ok=ok && gen1 && S->span_link_root.valid &&
       S->span_link_root.generation!=gen1 &&
       host_span_link_lease_revalidate(S,&stale)<0 && !stale.valid &&
       S->span_link_root.valid && S->span_link_root.generation!=gen1 &&
       host_span_link_lease_acquire(S,&fresh)==0 &&
       host_span_link_lease_capture(S,&fresh,&fresh_capture)==0 &&
       fresh_capture.link_page_generation==S->span_link_root.generation &&
       fresh_capture.link_page_is_root;
    if(!ok) fprintf(stderr,"RED lease stale generation gen1=%llu gen2=%llu valid=%d\n",
                    (unsigned long long)gen1,
                    (unsigned long long)S->span_link_root.generation,
                    S->span_link_root.valid);
    host_correction_clear(&fresh_capture);
    host_span_link_invalidate(S);
    host_span_link_lease_clear(&stale);host_span_link_lease_clear(&fresh);
    done(&proof);
    return !ok;
}

/* A published root can be reissued with the same generation number after the
 * session state is rebuilt.  A lease must stay bound to the root it was taken
 * on, not to a number pair. */
static int lease_rejects_republished_incarnation(void)
{
    host_correction_capture proof={0},proof2={0},owned={0};
    host_span_link_lease stale={0},fresh={0};
    int ok=published_root(&proof,&stale);
    uint64_t gen1=stale.generation;
    host_span_link_invalidate(S);          /* the old root is gone */
    done(&proof);
    setup();
    ok=ok && capture(&proof2) && host_span_link_publish_root(S,&proof2,&lease_token)==0;
    host_correction_clear(&proof2);
    ok=ok && gen1 && S->span_link_root.valid && S->span_link_root.generation==gen1 &&
       host_span_link_lease_revalidate(S,&stale)<0 && !stale.valid &&
       S->span_link_root.valid &&
       host_span_link_lease_acquire(S,&fresh)==0 &&
       host_span_link_lease_capture(S,&fresh,&owned)==0 && owned.active;
    if(!ok) fprintf(stderr,"RED lease republished incarnation gen=%llu valid=%d\n",
                    (unsigned long long)S->span_link_root.generation,
                    S->span_link_root.valid);
    host_correction_clear(&owned);
    host_span_link_invalidate(S);
    host_span_link_lease_clear(&stale);host_span_link_lease_clear(&fresh);
    done(&proof2);
    return !ok;
}

/* One published root supports one lease at a time. */
static int lease_single_owner_per_root(void)
{
    host_correction_capture proof={0},again={0},owned={0};
    host_span_link_lease first={0},second={0};
    int ok=published_root(&proof,&first);
    ok=ok && host_span_link_lease_acquire(S,&second)<0 && !second.valid &&
       first.valid && S->span_link_root.valid &&
       host_span_link_lease_capture(S,&first,&owned)==0 && owned.active;
    host_correction_clear(&owned);
    host_span_link_invalidate(S);
    host_span_link_lease_clear(&first);
    done(&proof);
    setup();
    ok=ok && capture(&again) && host_span_link_publish_root(S,&again,&lease_token)==0 &&
       host_span_link_lease_acquire(S,&second)==0 && second.valid;
    host_correction_clear(&again);
    host_span_link_invalidate(S);
    host_span_link_lease_clear(&second);
    if(!ok) fprintf(stderr,"RED lease single owner\n");
    done(&again);
    return !ok;
}

/* Session identity must be proven before anything is destroyed. */
static int lease_rejects_session_alias(void)
{
    host_correction_capture proof={0},owned={0};
    host_span_link_lease lease={0};
    int ok=published_root(&proof,&lease);
    host_session alias=*S;
    int rejected=host_span_link_lease_revalidate(&alias,&lease);
    /* The alias call must not destroy the registered session's root or its
     * owned snapshot; the one-shot capture proves the buffers are intact. */
    ok=ok && rejected<0 && S->span_link_root.valid &&
       host_span_link_capture_root(S,&owned)==0 && owned.active;
    host_correction_clear(&owned);
    host_span_link_invalidate(S);
    host_span_link_lease_clear(&lease);
    done(&proof);
    if(!ok) fprintf(stderr,"RED lease session alias\n");
    return !ok;
}

#ifdef SPAN_LINK_LEASE_FIXTURE_ONLY
#define main span_link_lease_existing_main
#endif
int main(void)
{
    int failed=lease_roundtrip();
    failed|=lease_preserves_oneshot();
    failed|=lease_rejects_output_overflow();
    failed|=lease_rejects_pending_grant();
    failed|=lease_acquire_failure_clears();
    failed|=lease_after_normalized_restore();
    failed|=lease_rejects_invalid_prefix_restore();
    failed|=lease_sequence_not_reused();
    failed|=oneshot_inherits_lease_sequence();
    failed|=lease_outstanding_captures_reject_old_sequence();
    failed|=lease_same_handle_double_acquire();
    failed|=lease_rejects_observed_output();
    for(int kind=0;kind<3;kind++)failed|=oneshot_rejects_unattributed_drift(kind);
    failed|=lease_release_allows_new_owner();
    failed|=stale_capture_rejected(0);
    failed|=stale_capture_rejected(1);
    failed|=alias_rejection_preserves_owner(0);
    failed|=alias_rejection_preserves_owner(1);
    failed|=invalidated_root_revokes_capture();
    failed|=released_lease_copy_is_rejected();
    failed|=lease_stale_generation_preserves_new_root();
    failed|=lease_rejects_republished_incarnation();
    failed|=lease_single_owner_per_root();
    failed|=lease_rejects_session_alias();
    return failed?1:0;
}
#ifdef SPAN_LINK_LEASE_FIXTURE_ONLY
#undef main
#endif
