/* Integrated synthetic fake-LE fixture for q26 root provenance. */
#define main span_link_host_existing_main
#include "test_span_link_host.c"
#undef main

static const host_span_link_publish_token good_token={
    HOST_SPAN_LINK_PUBLISH_TOKEN_MAGIC,0,1,1,1
};

static int publish_and_capture(host_correction_capture *proof,
                               host_correction_capture *link)
{
    setup();
    if(!capture(proof))return 0;
    if(host_span_link_publish_root(S,proof,&good_token)<0)return 0;
    host_correction_clear(proof);
    sessions[1]=(host_session){.id=8};
    if(host_span_link_capture_root(&sessions[1],&(host_correction_capture){0})==0)
        return 0;
    sessions[1]=(host_session){0};
    return host_span_link_capture_root(S,link)==0;
}
static int token_and_publish_guards(void)
{
    host_correction_capture c={0};
    host_span_link_publish_token bad=good_token;
    setup(); if(!capture(&c))return 1;
    if(host_span_link_publish_root(S,&c,NULL)==0)return 1;
    bad.q26_status=1;
    if(host_span_link_publish_root(S,&c,&bad)==0)return 1;
    bad=good_token;bad.render_succeeded=0;
    if(host_span_link_publish_root(S,&c,&bad)==0)return 1;
    bad=good_token;bad.audio_succeeded=0;
    if(host_span_link_publish_root(S,&c,&bad)==0)return 1;
    bad=good_token;bad.reply_succeeded=0;
    if(host_span_link_publish_root(S,&c,&bad)==0)return 1;
    bad=good_token;bad.magic^=1u;
    if(host_span_link_publish_root(S,&c,&bad)==0)return 1;
    S->ui.electronic_key_active=1;
    if(host_span_link_publish_root(S,&c,&good_token)==0)return 1;
    S->ui.electronic_key_active=0;
    S->ui.electronic_key_granted=1;
    if(host_span_link_publish_root(S,&c,&good_token)==0)return 1;
    S->ui.electronic_key_granted=0;
    if(host_span_link_publish_root(S,&c,&good_token)<0)return 1;
    /* A failed publish explicitly destroys the previous root. */
    bad=good_token;bad.q26_status=1;
    if(host_span_link_publish_root(S,&c,&bad)==0||S->span_link_root.valid)return 1;
    done(&c);

    host_correction_capture proof={0};
    setup();if(!capture(&proof))return 1;
    S->ui.preedit.data[0]='z';
    if(host_span_link_publish_root(S,&proof,&good_token)==0||
       S->span_link_root.valid)return 1;
    done(&proof);
    return 0;
}
static int self_copy_rejected(void)
{
    host_correction_capture c={0};
    setup();if(!capture(&c))return 1;
    int rejected=span_link_capture_copy(&c,&c)<0&&c.active;
    done(&c);
    return !rejected;
}
static int owned_one_shot_then_search_restore(void)
{
    host_correction_capture proof={0},link={0};
    link.original_body.data=malloc(4*sizeof(UTFCHAR));
    assert(link.original_body.data);link.original_body.length=4;
    if(!publish_and_capture(&proof,&link))return 1;
    if(!link.active||!link.link_page_is_root||!link.link_page_generation||
       link.link_page_index!=0||link.original_body.data==NULL)return 1;
    host_correction_capture second={0};
    if(host_span_link_capture_root(S,&second)==0) {
        host_correction_clear(&second);
        return 1;
    }
    if(host_span_link_publish_root(S,&link,&good_token)==0||
       S->span_link_root.valid)return 1;
    IMText w=word(),p=path0();
    event_mode=5;expected_seq=91;
    host_span_link_result searched=host_span_link_search(S,&link,91,&w,&p,0);
    expected_seq=92;prep_mode=1;
    host_span_link_result restored=host_span_link_restore_root(S,&link,92,0);
    int ok=searched==HOST_SPAN_LINK_EXACT&&restored==HOST_SPAN_LINK_NORMALIZED&&
        !link.active&&search_calls==1&&prepare_calls==1;
    done(&link);
    return !ok;
}
static int drift_guard(int which)
{
    host_correction_capture proof={0},link={0};
    setup();if(!capture(&proof))return 1;
    if(host_span_link_publish_root(S,&proof,&good_token)<0)return 1;
    host_correction_clear(&proof);
    switch(which) {
    case 0: S->ui.preedit.data[0]='z';break;
    case 1: S->ui.preedit_feedback[0]=2;break;
    case 2: ++S->ui.caret;break;
    case 3: ++S->ui.electronic_key_generation;break;
    case 4: ++S->ui.electronic_key_selected;break;
    case 5: ++S->ui.electronic_metadata_revision;break;
    case 6: ++S->ui.electronic_body_revision;break;
    case 7: S->ui.visible=1;break;
    case 8: S->ui.electronic_paths[0]=text("/D9");break;
    case 9: S->ui.electronic_heading=text("z");break;
    case 10:S->ui.electronic_body=text("changed");break;
    case 11:S->ui.electronic_lookup_prefix=text("z");break;
    case 12:
        S->ui.electronic_count=3;
        S->ui.electronic_paths[2]=S->ui.electronic_paths[0];
        S->ui.electronic_raw_enabled[2]=1;break;
    case 13:S->output_sequence_overflow=1;break;
    case 14:
        S->span_link_root.snapshot.original_prefix.length=1;
        S->span_link_root.snapshot.original_prefix.data=calloc(1,sizeof(UTFCHAR));
        assert(S->span_link_root.snapshot.original_prefix.data);
        S->span_link_root.snapshot.original_prefix.data[0]='a';
        S->ui.electronic_lookup_prefix=(atok_text){0};break;
    case 15:S->ui.electronic_key_active=1;break;
    case 16:S->ui.electronic_key_granted=1;break;
    case 17:
        S->ui.electronic_count=3;
        S->ui.electronic_paths[2]=text("/D2");
        S->ui.electronic_raw_enabled[2]=1;break;
    case 18:S->span_link_root.snapshot.allowed_count=INT_MAX;break;
    case 19:
        S->span_link_generation=0;
        S->span_link_root.generation=0;break;
    default:assert(0);
    }
    int rejected=host_span_link_capture_root(S,&link)<0&&!S->span_link_root.valid;
    if(which==12) {
        S->ui.electronic_paths[2]=(atok_text){0};
        S->ui.electronic_raw_enabled[2]=0;
    }
    if(which==17) {
        S->ui.electronic_paths[2]=(atok_text){0};
        S->ui.electronic_raw_enabled[2]=0;
    }
    done(&link);
    return !rejected;
}
static int publish_overflow_rejected(void)
{
    host_correction_capture c={0};
    setup();if(!capture(&c))return 1;
    S->output_sequence_overflow=1;
    int rejected=host_span_link_publish_root(S,&c,&good_token)<0&&
        !S->span_link_root.valid;
    S->output_sequence_overflow=0;
    done(&c);
    return !rejected;
}
static int eager_invalidation(int which)
{
    host_correction_capture proof={0},link={0};
    setup();if(!capture(&proof))return 1;
    if(host_span_link_publish_root(S,&proof,&good_token)<0)return 1;
    host_correction_clear(&proof);
    int rc=0;
    if(which==0)rc=host_key(S->id,1,1,0);
    else if(which==1) {
        UTFCHAR *freed[]={paths[0].data,paths[1].data,bodies[0].data,
                          S->ui.electronic_heading.data};
        rc=host_focus(S->id,0);
        for(size_t k=0;k<sizeof freed/sizeof freed[0];k++)
            for(size_t i=0;i<owned_count;i++)if(owned[i]==freed[k]) {
                memmove(&owned[i],&owned[i+1],(owned_count-i-1)*sizeof(owned[0]));
                --owned_count;break;
            }
    }
    else if(which==2)rc=host_lookup(S->id,999,0);
    else host_span_link_invalidate(S);
    int ok=(which==2?rc<0:rc==0)&&!S->span_link_root.valid&&
        host_span_link_capture_root(S,&link)<0;
    done(&link);
    return !ok;
}
static void detach_fixture_owned_fields(void)
{
    atok_adapter *a=&S->ui;
    a->preedit=(atok_text){0};a->preedit_feedback=NULL;
    for(int i=0;i<10;i++) {
        a->electronic_paths[i]=(atok_text){0};
        a->electronic_names[i]=(atok_text){0};
    }
    a->electronic_heading=(atok_text){0};
    a->electronic_body=(atok_text){0};
    a->electronic_lookup_prefix=(atok_text){0};
}
static int destroy_recreate_same_id(void)
{
    host_correction_capture proof={0},link={0};
    setup();if(!capture(&proof))return 1;
    if(host_span_link_publish_root(S,&proof,&good_token)<0)return 1;
    host_correction_clear(&proof);
    S->ui.focused=0;
    detach_fixture_owned_fields();
    if(host_destroy(S->id)<0)return 1;
    for(size_t i=0;i<owned_count;i++)free(owned[i]);
    owned_count=0;
    if(host_create(7)<0)return 1;
    S=host_find(7);
    if(!S||host_span_link_capture_root(S,&link)==0)return 1;
    if(host_destroy(7)<0)return 1;
    return 0;
}
static int nonempty_prefix_search_restore(void)
{
    host_correction_capture proof={0},link={0};
    setup();
    S->ui.electronic_lookup_prefix=text("a");
    if(!capture(&proof))return 1;
    if(host_span_link_publish_root(S,&proof,&good_token)<0)return 1;
    host_correction_clear(&proof);
    if(host_span_link_capture_root(S,&link)<0||
       link.original_prefix.length!=1||link.original_prefix.data[0]!='a')return 1;
    IMText w=word(),p=path0();
    event_mode=16;expected_seq=101;
    host_span_link_result searched=host_span_link_search(S,&link,101,&w,&p,0);
    expected_seq=102;prep_mode=15;
    host_span_link_result restored=host_span_link_restore_root(S,&link,102,0);
    int ok=searched==HOST_SPAN_LINK_EXACT&&restored==HOST_SPAN_LINK_EXACT&&
        !link.active&&search_calls==1&&prepare_calls==1;
    done(&link);
    if(!ok)return 1;

    host_correction_capture failed_proof={0},failed_link={0};
    setup();
    S->ui.electronic_lookup_prefix=text("a");
    if(!capture(&failed_proof))return 1;
    if(host_span_link_publish_root(S,&failed_proof,&good_token)<0)return 1;
    host_correction_clear(&failed_proof);
    if(host_span_link_capture_root(S,&failed_link)<0)return 1;
    w=word();p=path0();event_mode=16;expected_seq=103;
    searched=host_span_link_search(S,&failed_link,103,&w,&p,0);
    expected_seq=104;prep_mode=2;
    restored=host_span_link_restore_root(S,&failed_link,104,0);
    ok=searched==HOST_SPAN_LINK_EXACT&&restored==HOST_SPAN_LINK_RESTORE_FAILED&&
        !failed_link.active&&search_calls==1&&prepare_calls==1;
    done(&failed_link);
    return !ok;
}
int main(void)
{
    if(token_and_publish_guards())return 1;
    if(self_copy_rejected())return 1;
    if(owned_one_shot_then_search_restore())return 1;
    if(publish_overflow_rejected())return 1;
    for(int i=0;i<20;i++)if(drift_guard(i))return 1;
    for(int i=0;i<4;i++)if(eager_invalidation(i))return 1;
    if(destroy_recreate_same_id())return 1;
    if(nonempty_prefix_search_restore())return 1;
    return 0;
}
