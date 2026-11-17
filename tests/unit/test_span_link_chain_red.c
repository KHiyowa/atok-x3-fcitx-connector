/* A second hop must use the last verified linked body, then restore root. */
#define SPAN_LINK_LEASE_FIXTURE_ONLY
#include "test_span_link_lease_red.c"

static int fixture_select_linked_path(host_correction_capture *c)
{
    int i=1-root_slot;
    atok_adapter *a=&S->ui;
    if(i<0||i>=a->electronic_count)return 0;
    a->electronic_selected=i;
    span_link_hop_clear(c);
    if(correction_copy(&c->link_hop.path,&a->electronic_paths[i])<0||
       correction_copy(&c->link_hop.heading,&a->electronic_heading)<0||
       correction_copy(&c->link_hop.body,&a->electronic_body)<0) return 0;
    c->link_hop.metadata_revision=a->electronic_metadata_revision;
    c->link_hop.body_revision=a->electronic_body_revision;
    c->link_hop.output_sequence=S->output_sequence;
    c->link_hop.depth=1;c->link_hop.valid=1;
    return 1;
}

static int chain_root_source_two_hops(void)
{
    host_correction_capture proof={0},c={0};
    host_span_link_lease lease={0};
    int ok=published_root(&proof,&lease);
    bodies[1]=text("linked <a href=\"word\">next</a>");
    IMText w=word(),p=path0();
    ok=ok&&host_span_link_lease_capture(S,&lease,&c)==0;
    event_mode=5;expected_seq=301;
    ok=ok&&host_span_link_search(S,&c,301,&w,&p,0)==HOST_SPAN_LINK_EXACT;
    ok=ok&&c.link_hop.valid&&c.link_hop.depth==1&&
       correction_same(&c.link_hop.path,&c.original_path)&&
       correction_same(&S->ui.electronic_paths[S->ui.electronic_selected],
                       &c.original_path);
    unsigned before=events;
    expected_seq=302;
    host_span_link_result rc=host_span_link_search_next(S,&c,302,&w,0);
    ok=ok&&rc==HOST_SPAN_LINK_EXACT&&events==before+1;
    unsigned selects_before=select_calls,prepares_before=prepare_calls;
    prep_mode=0;expected_seq=303;
    ok=ok&&host_span_link_restore_root(S,&c,303,0)==HOST_SPAN_LINK_EXACT&&
       select_calls==selects_before&&prepare_calls==prepares_before+1&&
       host_span_link_lease_revalidate(S,&lease)==0&&!bad_frame;
    if(!ok)fprintf(stderr,"RED root source chain rc=%d events=%u select=%u/%u prepare=%u/%u\n",
                    rc,events,select_calls,selects_before,
                    prepare_calls,prepares_before);
    host_correction_clear(&c);host_span_link_invalidate(S);
    host_span_link_lease_clear(&lease);done(&proof);
    return !ok;
}

static int chain_root_source_rejects_drift(int mode)
{
    host_correction_capture proof={0},c={0};
    host_span_link_lease lease={0};
    int ok=published_root(&proof,&lease);
    bodies[1]=text(mode==1?"no matching anchor":"linked <a href=\"word\">next</a>");
    IMText w=word(),p=path0();
    ok=ok&&host_span_link_lease_capture(S,&lease,&c)==0;
    event_mode=5;expected_seq=311;
    ok=ok&&host_span_link_search(S,&c,311,&w,&p,0)==HOST_SPAN_LINK_EXACT;
    if(ok&&mode==0) {
        S->ui.electronic_heading=text("a");
        S->ui.electronic_body=bodies[root_slot];
    } else if(ok&&mode==2) {
        S->ui.electronic_raw_enabled[S->ui.electronic_selected]=0;
    }
    unsigned before=events;expected_seq=312;
    host_span_link_result rc=host_span_link_search_next(S,&c,312,&w,0);
    ok=ok&&rc==HOST_SPAN_LINK_ERROR&&events==before&&c.active;
    if(!ok)fprintf(stderr,"RED root source drift mode=%d rc=%d\n",mode,rc);
    host_correction_clear(&c);host_span_link_invalidate(S);
    host_span_link_lease_clear(&lease);done(&proof);
    return !ok;
}

static int chain_two_hops(void)
{
    host_correction_capture proof={0},c={0};
    host_span_link_lease lease={0};
    int ok=published_root(&proof,&lease);
    /* The fake first result contains an anchor in its own linked body. */
    bodies[1]=text("linked <a href=\"word\">next</a>");
    IMText w=word(),p=path0();
    ok=ok && host_span_link_lease_capture(S,&lease,&c)==0;
    event_mode=5;expected_seq=301;
    ok=ok && host_span_link_search(S,&c,301,&w,&p,0)==HOST_SPAN_LINK_EXACT &&
       is_text(&S->ui.electronic_body,"linked <a href=\"word\">next</a>");
    ok=ok&&fixture_select_linked_path(&c);
    unsigned before=events;
    expected_seq=302;
    ok=ok && host_span_link_search_next(S,&c,302,&w,0)==HOST_SPAN_LINK_EXACT &&
       events==before+1;
    prep_mode=0;expected_seq=303;
    ok=ok && host_span_link_restore_root(S,&c,303,0)==HOST_SPAN_LINK_EXACT &&
       host_span_link_lease_revalidate(S,&lease)==0 &&
       S->span_link_root.valid && !bad_frame;
    if(!ok)fprintf(stderr,"RED chain two hops events=%u\n",events);
    host_correction_clear(&c);host_span_link_invalidate(S);
    host_span_link_lease_clear(&lease);done(&proof);
    return !ok;
}

/* Root raw access may disappear after dispatching to a distinct linked path.
 * Continue only while the owned and allowed root identity remains unique. */
static int chain_next_root_raw_unavailable(void)
{
    host_correction_capture proof={0},c={0};
    host_span_link_lease lease={0};
    int ok=published_root(&proof,&lease);
    bodies[1]=text("linked <a href=\"word\">next</a>");
    IMText w=word(),p=path0();
    ok=ok&&host_span_link_lease_capture(S,&lease,&c)==0;
    event_mode=5;expected_seq=321;
    ok=ok&&host_span_link_search(S,&c,321,&w,&p,0)==HOST_SPAN_LINK_EXACT&&
       fixture_select_linked_path(&c);
    if(ok) S->ui.electronic_raw_enabled[root_slot]=0;
    unsigned before=events;expected_seq=322;
    host_span_link_result rc=host_span_link_search_next(S,&c,322,&w,0);
    ok=ok&&rc==HOST_SPAN_LINK_EXACT&&events==before+1;
    host_correction_clear(&c);host_span_link_invalidate(S);
    host_span_link_lease_clear(&lease);done(&proof);
    if(!ok)fprintf(stderr,"RED chain root raw unavailable rc=%d\n",rc);
    return !ok;
}

static int chain_next_root_identity_rejected(int mode)
{
    host_correction_capture proof={0},c={0};
    host_span_link_lease lease={0};
    int ok=published_root(&proof,&lease);
    bodies[1]=text("linked <a href=\"word\">next</a>");
    IMText w=word(),p=path0();
    ok=ok&&host_span_link_lease_capture(S,&lease,&c)==0;
    event_mode=5;expected_seq=331;
    ok=ok&&host_span_link_search(S,&c,331,&w,&p,0)==HOST_SPAN_LINK_EXACT&&
       fixture_select_linked_path(&c);
    if(ok) {
        if(mode==0) S->ui.electronic_paths[root_slot]=(atok_text){0};
        else if(mode==1) S->ui.electronic_paths[1-root_slot]=text("a");
        else if(mode==2) {
            correction_text_clear(&c.allowed_paths[0]);
            if(correction_copy(&c.allowed_paths[0],&c.allowed_paths[1])<0)ok=0;
        } else if(mode==3) S->ui.electronic_heading=text("drift");
        else if(mode==4) S->ui.electronic_body_revision++;
    }
    unsigned before=events;expected_seq=332;
    host_span_link_result rc=host_span_link_search_next(S,&c,332,&w,0);
    ok=ok&&rc==HOST_SPAN_LINK_ERROR&&events==before;
    host_correction_clear(&c);host_span_link_invalidate(S);
    host_span_link_lease_clear(&lease);done(&proof);
    if(!ok)fprintf(stderr,"RED chain root identity mode=%d rc=%d\n",mode,rc);
    return !ok;
}

/* Reference: search with a leased capture and output overflow is rejected
 * before any frame, keeps the capture, and the incarnation path already
 * invalidates that session's root. search_next must classify identically. */
static int chain_overflow_search_reference(void)
{
    host_correction_capture proof={0},c={0};
    host_span_link_lease lease={0};
    int ok=published_root(&proof,&lease);
    bodies[1]=text("linked <a href=\"word\">next</a>");
    IMText w=word(),p=path0();
    ok=ok && host_span_link_lease_capture(S,&lease,&c)==0;
    event_mode=5;expected_seq=301;
    ok=ok && host_span_link_search(S,&c,301,&w,&p,0)==HOST_SPAN_LINK_EXACT;
    S->output_sequence_overflow=1;
    unsigned before=events;
    host_span_link_result rc=host_span_link_search(S,&c,302,&w,&p,0);
    ok=ok && rc==HOST_SPAN_LINK_ERROR && c.active &&
       !S->span_link_root.valid && events==before && !bad_frame;
    if(!ok)fprintf(stderr,"RED chain overflow reference rc=%d active=%d root=%d\n",
                   rc,c.active,S->span_link_root.valid);
    host_correction_clear(&c);host_span_link_invalidate(S);
    host_span_link_lease_clear(&lease);done(&proof);
    return !ok;
}

static int chain_overflow_stops(void)
{
    host_correction_capture proof={0},c={0};
    host_span_link_lease lease={0};
    int ok=published_root(&proof,&lease);
    bodies[1]=text("linked <a href=\"word\">next</a>");
    IMText w=word(),p=path0();
    ok=ok && host_span_link_lease_capture(S,&lease,&c)==0;
    event_mode=5;expected_seq=301;
    ok=ok && host_span_link_search(S,&c,301,&w,&p,0)==HOST_SPAN_LINK_EXACT;
    unsigned before=events;
    S->output_sequence_overflow=1;
    expected_seq=302;
    host_span_link_result rc=host_span_link_search_next(S,&c,302,&w,0);
    ok=ok && rc==HOST_SPAN_LINK_ERROR && c.active &&
       !S->span_link_root.valid && events==before && !bad_frame;
    if(!ok)fprintf(stderr,"RED chain overflow rc=%d active=%d root=%d events=%u/%u\n",
                   rc,c.active,S->span_link_root.valid,events,before);
    host_correction_clear(&c);host_span_link_invalidate(S);
    host_span_link_lease_clear(&lease);done(&proof);
    return !ok;
}

/* A stale-incarnation capture with overflow must not destroy the newer root. */
static int chain_stale_overflow_preserves_newer_root(void)
{
    host_correction_capture proof={0},proof2={0},stale={0};
    host_span_link_lease old={0},current={0};
    int ok=published_root(&proof,&old);
    ok=ok && host_span_link_lease_capture(S,&old,&stale)==0;
    arm_grant();
    ok=ok && capture(&proof2) &&
       host_span_link_publish_root(S,&proof2,&lease_token)==0;
    host_correction_clear(&proof2);
    ok=ok && S->span_link_root.valid &&
       host_span_link_lease_acquire(S,&current)==0;
    S->output_sequence_overflow=1;
    unsigned before=events;
    IMText w=word();
    expected_seq=302;
    host_span_link_result rc=host_span_link_search_next(S,&stale,302,&w,0);
    ok=ok && rc==HOST_SPAN_LINK_ERROR && stale.active &&
       S->span_link_root.valid && events==before && !bad_frame;
    if(!ok)fprintf(stderr,"RED chain stale overflow rc=%d active=%d root=%d events=%u/%u\n",
                   rc,stale.active,S->span_link_root.valid,events,before);
    host_correction_clear(&stale);
    host_span_link_invalidate(S);host_span_link_lease_clear(&old);
    host_span_link_lease_clear(&current);done(&proof);
    return !ok;
}

/* Chains stop at HOST_SPAN_LINK_MAX_HOP_DEPTH before sending any frame,
 * without consuming the sequence or damaging the capture for restore. */
static int chain_hop_depth_cap(void)
{
    host_correction_capture proof={0},c={0};
    host_span_link_lease lease={0};
    int ok=published_root(&proof,&lease);
    bodies[1]=text("linked <a href=\"word\">next</a>");
    IMText w=word(),p=path0();
    ok=ok && host_span_link_lease_capture(S,&lease,&c)==0;
    event_mode=5;expected_seq=301;
    ok=ok && host_span_link_search(S,&c,301,&w,&p,0)==HOST_SPAN_LINK_EXACT;
    unsigned before=events;
    expected_seq=302;
    c.link_hop.depth=HOST_SPAN_LINK_MAX_HOP_DEPTH;
    host_span_link_result rc=host_span_link_search_next(S,&c,302,&w,0);
    ok=ok && rc==HOST_SPAN_LINK_ERROR && c.active && c.link_hop.valid &&
       c.link_hop.depth==HOST_SPAN_LINK_MAX_HOP_DEPTH && events==before;
    c.link_hop.depth=0xFFFFFFFFu;
    rc=host_span_link_search_next(S,&c,302,&w,0);
    ok=ok && rc==HOST_SPAN_LINK_ERROR && c.active && events==before && !bad_frame;
    prep_mode=0;expected_seq=303;
    ok=ok && host_span_link_restore_root(S,&c,303,0)==HOST_SPAN_LINK_EXACT;
    if(!ok)fprintf(stderr,"RED chain depth cap rc=%d active=%d events=%u/%u\n",
                   rc,c.active,events,before);
    host_correction_clear(&c);host_span_link_invalidate(S);
    host_span_link_lease_clear(&lease);done(&proof);
    return !ok;
}

static int chain_alias_overflow_preserves_owner(void)
{
    host_correction_capture proof={0},c={0};
    host_span_link_lease lease={0};
    int ok=published_root(&proof,&lease);
    bodies[1]=text("linked <a href=\"word\">next</a>");
    IMText w=word(),p=path0();
    ok=ok && host_span_link_lease_capture(S,&lease,&c)==0;
    event_mode=5;expected_seq=301;
    ok=ok && host_span_link_search(S,&c,301,&w,&p,0)==HOST_SPAN_LINK_EXACT;
    host_session alias=*S;
    alias.output_sequence_overflow=1;
    unsigned before=events;
    expected_seq=302;
    host_span_link_result rc=host_span_link_search_next(&alias,&c,302,&w,0);
    ok=ok && rc==HOST_SPAN_LINK_ERROR && c.active &&
       S->span_link_root.valid && events==before;
    if(!ok)fprintf(stderr,"RED chain alias overflow rc=%d active=%d root=%d\n",
                   rc,c.active,S->span_link_root.valid);
    /* On failure, alias may have freed the owner's data: stop before cleanup. */
    if(!ok)return 1;
    host_correction_clear(&c);host_span_link_invalidate(S);
    host_span_link_lease_clear(&lease);done(&proof);
    return 0;
}

int main(void)
{
    int root_failed=chain_root_source_two_hops();
    root_failed|=chain_root_source_rejects_drift(0);
    root_failed|=chain_root_source_rejects_drift(1);
    root_failed|=chain_root_source_rejects_drift(2);
    int failed=chain_two_hops();
    failed|=chain_overflow_search_reference();
    failed|=chain_overflow_stops();
    failed|=chain_stale_overflow_preserves_newer_root();
    failed|=chain_hop_depth_cap();
    failed|=chain_alias_overflow_preserves_owner();
    failed|=chain_next_root_raw_unavailable();
    failed|=chain_next_root_identity_rejected(0);
    failed|=chain_next_root_identity_rejected(1);
    failed|=chain_next_root_identity_rejected(2);
    failed|=chain_next_root_identity_rejected(3);
    failed|=chain_next_root_identity_rejected(4);
    return failed|root_failed;
}
