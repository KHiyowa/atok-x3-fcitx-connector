#define _GNU_SOURCE
#include "le_host.h"
#include "account.h"
#include "span_link_anchor.h"
#include <limits.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint64_t span_link_root_nonce_counter;
static uint64_t span_link_owner_nonce_counter;

extern iml_methods_t _iml_methods;
extern iml_methods_wrapper_t _iml_methods_wrapper;
static iml_methods_t callbacks;
static iml_methods_wrapper_t wrappers;
static iml_if_t interface;
static iml_desktop_t desktop;
static if_methods_t *methods;
static host_session sessions[HOST_SESSIONS];
static uint32_t current_span_scope_id;
static uint32_t current_span_resource_scope_id;
static UTFCHAR *current_span_resource_path;
static size_t current_span_resource_path_length;
static int current_span_feedback_valid(const host_session *s)
{
    if (!s || !s->ui.preedit.length || !s->ui.preedit_feedback) return 0;
    for (size_t i=0;i<s->ui.preedit.length;i++)
        if (s->ui.preedit_feedback[i]!=1) return 0;
    return 1;
}
static int current_span_cache_feedback_valid(const host_session *s)
{
    if(!s||s->ui.preedit.length<2||!s->ui.preedit_feedback)return 0;
    size_t span=0;
    while(span<s->ui.preedit.length&&s->ui.preedit_feedback[span]==1)++span;
    if(!span||span==s->ui.preedit.length)return 0;
    for(size_t i=span;i<s->ui.preedit.length;++i)
        if(s->ui.preedit_feedback[i]!=2)return 0;
    return 1;
}
static atok_output_fn output;
static int opened, desktop_open;
static void host_output_observed(void *user,atok_output_kind kind,const void *data)
{
    host_session *s=user;
    if(s) {
        if(s->output_sequence==UINT64_MAX)s->output_sequence_overflow=1;
        else ++s->output_sequence;
    }
    if(output)output(user,kind,data);
}

static void correction_text_clear(atok_text *t)
{ free(t->data); t->data=NULL; t->length=0; }
static void span_link_hop_clear(host_correction_capture *c)
{
    if(!c)return;
    correction_text_clear(&c->link_hop.path);
    correction_text_clear(&c->link_hop.heading);
    correction_text_clear(&c->link_hop.body);
    correction_text_clear(&c->link_hop.prefix);
    memset(&c->link_hop,0,sizeof(c->link_hop));
}
static int correction_utf16_valid(const UTFCHAR *p,size_t n)
{
    if(!p||!n)return 0;
    for(size_t i=0;i<n;i++) {
        uint32_t c=p[i];
        if(!c)return 0;
        if(c>=0xd800&&c<=0xdbff) {
            if(++i>=n||p[i]<0xdc00||p[i]>0xdfff)return 0;
        } else if(c>=0xdc00&&c<=0xdfff)return 0;
    }
    return 1;
}
static int correction_copy(atok_text *dst,const atok_text *src)
{
    if(!src||!dst||src->length>SIZE_MAX/sizeof(UTFCHAR)||
       (src->length&&!correction_utf16_valid(src->data,src->length)))return -1;
    if(!src->length){dst->data=NULL;dst->length=0;return 0;}
    dst->data=malloc(src->length*sizeof(UTFCHAR));
    if(!dst->data)return -1;
    memcpy(dst->data,src->data,src->length*sizeof(UTFCHAR)); dst->length=src->length;
    return 0;
}
static uint64_t correction_display_hash(const atok_adapter *a)
{
    uint64_t h=1469598103934665603ULL;
#define MIX(v) do { h^=(uint64_t)(v); h*=1099511628211ULL; } while(0)
    MIX(a->visible); MIX(a->total); MIX(a->ordinal); MIX(a->page_ordinal);
    MIX(a->page_count); MIX(a->page_start);
    for(int i=0;i<9;i++) {
        const atok_text *texts[2]={&a->candidates[i],&a->comments[i]};
        for(int k=0;k<2;k++) {
            const atok_text *t=texts[k];
            MIX(t->length);
            if(t->length>4096||(!t->data&&t->length))return 0;
            for(size_t j=0;j<t->length;j++)MIX(t->data[j]);
        }
    }
#undef MIX
    return h;
}
void host_correction_clear(host_correction_capture *c)
{
    if(!c)return;
    correction_text_clear(&c->original_path); correction_text_clear(&c->original_heading);
    correction_text_clear(&c->original_body); correction_text_clear(&c->original_prefix);
    span_link_hop_clear(c);
    correction_text_clear(&c->preedit);
    for(int i=0;i<HOST_CORRECTION_MAX_DICTS;i++)correction_text_clear(&c->allowed_paths[i]);
    free(c->feedback); c->feedback=NULL; c->feedback_count=0;
    c->allowed_count=0; c->active=0;c->capture_class=0;
    c->capture_output_sequence=0;
    c->link_page_generation=0; c->link_page_index=0; c->link_page_is_root=0;
    c->link_page_nonce=0;c->link_page_owner_nonce=0;
    c->link_page_output_sequence=0;
    c->link_slot_count=0;c->link_source_index=0;
    memset(c->link_slot_allowed,0,sizeof c->link_slot_allowed);
}
static void span_link_root_invalidate(host_session *s)
{
    if(!s)return;
    host_correction_clear(&s->span_link_root.snapshot);
    memset(&s->span_link_root,0,sizeof(s->span_link_root));
    if(span_link_root_nonce_counter!=UINT64_MAX)
        s->span_link_last_nonce=++span_link_root_nonce_counter;
    else s->span_link_last_nonce=0;
}
static void span_link_root_consume(host_session *s)
{
    if(!s)return;
    host_correction_clear(&s->span_link_root.snapshot);
    memset(&s->span_link_root,0,sizeof(s->span_link_root));
}
static int span_link_capture_copy(host_correction_capture *dst,
                                  const host_correction_capture *src)
{
    if(!dst||!src||dst==src||!src->active)return -1;
    host_correction_clear(dst);
    dst->session_id=src->session_id;
    dst->capture_class=src->capture_class;
    dst->capture_output_sequence=src->capture_output_sequence;
    dst->span_link_sequence_high_water=src->span_link_sequence_high_water;
    dst->span_link_sequence_valid=src->span_link_sequence_valid;
    dst->key_generation=src->key_generation; dst->key_selected=src->key_selected;
    dst->metadata_revision=src->metadata_revision; dst->body_revision=src->body_revision;
    dst->selected_at_capture=src->selected_at_capture;
    dst->link_hop.metadata_revision=src->link_hop.metadata_revision;
    dst->link_hop.body_revision=src->link_hop.body_revision;
    dst->link_hop.output_sequence=src->link_hop.output_sequence;
    dst->link_hop.depth=src->link_hop.depth;
    dst->link_hop.valid=src->link_hop.valid;
    dst->allowed_count=src->allowed_count; dst->feedback_count=src->feedback_count;
    dst->caret=src->caret; dst->focused=src->focused; dst->display_hash=src->display_hash;
    dst->link_slot_count=src->link_slot_count;
    dst->link_source_index=src->link_source_index;
    memcpy(dst->link_slot_allowed,src->link_slot_allowed,
           sizeof dst->link_slot_allowed);
    if(src->allowed_count<1||src->allowed_count>HOST_CORRECTION_MAX_DICTS||
       !src->feedback||!src->feedback_count)goto fail;
    if(correction_copy(&dst->original_path,&src->original_path)<0||
       correction_copy(&dst->original_heading,&src->original_heading)<0||
       correction_copy(&dst->original_body,&src->original_body)<0||
       correction_copy(&dst->original_prefix,&src->original_prefix)<0||
       correction_copy(&dst->preedit,&src->preedit)<0)goto fail;
     if(src->link_hop.valid&&
        (correction_copy(&dst->link_hop.path,&src->link_hop.path)<0||
         correction_copy(&dst->link_hop.heading,&src->link_hop.heading)<0||
          correction_copy(&dst->link_hop.body,&src->link_hop.body)<0||
          correction_copy(&dst->link_hop.prefix,&src->link_hop.prefix)<0))goto fail;
    for(int i=0;i<src->allowed_count;i++)
        if(correction_copy(&dst->allowed_paths[i],&src->allowed_paths[i])<0)goto fail;
    if(src->feedback_count>SIZE_MAX/sizeof(*dst->feedback))goto fail;
    dst->feedback=malloc(src->feedback_count*sizeof(*dst->feedback));
    if(!dst->feedback)goto fail;
    memcpy(dst->feedback,src->feedback,src->feedback_count*sizeof(*dst->feedback));
    dst->active=1;
    return 0;
fail:
    host_correction_clear(dst);
    return -1;
}
void host_span_link_invalidate(host_session *s)
{ span_link_root_invalidate(s); }
static int correction_resolve(const atok_adapter *,const atok_text *);
static int correction_same(const atok_text *,const atok_text *);
static int span_link_prefix_restore_ok(const host_correction_capture *,const atok_adapter *);
static int correction_body_valid(const atok_text *);
int host_span_link_publish_root(host_session *s,const host_correction_capture *c,
                                const host_span_link_publish_token *token)
{
    if(!s||!s->id||host_find(s->id)!=s)return -1;
    if(s->span_link_root.valid)span_link_root_invalidate(s);
    if(!token||token->magic!=HOST_SPAN_LINK_PUBLISH_TOKEN_MAGIC||
       token->q26_status!=HOST_SPAN_LINK_Q26_STATUS_OK||
       !token->render_succeeded||!token->audio_succeeded||
        !token->reply_succeeded||!c||!c->active||c->capture_class!=0||
       c->link_page_generation||c->link_page_is_root||c->link_page_index||
       s->output_sequence_overflow||s->ui.electronic_key_active||s->ui.electronic_key_granted||
       host_correction_verify(s,c,0)!=HOST_CORRECTION_EXACT)return -1;
    if(span_link_capture_copy(&s->span_link_root.snapshot,c)<0)return -1;
    if(++s->span_link_generation==0)++s->span_link_generation;
    s->span_link_root.generation=s->span_link_generation;
    s->span_link_root.metadata_revision=s->ui.electronic_metadata_revision;
    s->span_link_root.body_revision=s->ui.electronic_body_revision;
    s->span_link_root.verified_metadata_revision=s->span_link_root.metadata_revision;
    s->span_link_root.verified_body_revision=s->span_link_root.body_revision;
    s->span_link_root.output_sequence=s->output_sequence;
    s->span_link_root.display_hash=correction_display_hash(&s->ui);
    if(!s->span_link_root.display_hash) {
        host_span_link_invalidate(s);
        return -1;
    }
    int root_path=-1;
    for(int i=0;i<s->span_link_root.snapshot.allowed_count;i++)
        if(correction_same(&s->span_link_root.snapshot.allowed_paths[i],
                           &s->span_link_root.snapshot.original_path)) {
            if(root_path>=0) {
                host_span_link_invalidate(s);
                return -1;
            }
            root_path=i;
        }
    if(root_path<0) {
        host_span_link_invalidate(s);
        return -1;
    }
    s->span_link_root.slot_count=1;
    s->span_link_root.slot_allowed[0]=(int8_t)root_path;
    if(span_link_root_nonce_counter==UINT64_MAX) {
        host_span_link_invalidate(s);
        return -1;
    }
    s->span_link_root.nonce=++span_link_root_nonce_counter;
    s->span_link_last_nonce=s->span_link_root.nonce;
    s->span_link_root.valid=1;
    return 0;
}
int host_span_link_publish_type22_root(host_session *s,
        const host_correction_capture *c,const host_type22_publish_token *token,
        uint32_t origin_request,uint32_t root_source_index,
        const IMText *slot_paths,uint32_t slot_count)
{
    if(s&&s->id&&host_find(s->id)==s&&s->span_link_root.valid)
        host_span_link_invalidate(s);
    if(!s||!c||!token||token->magic!=HOST_TYPE22_PUBLISH_TOKEN_MAGIC||
       token->query_status!=HOST_TYPE22_STATUS_OK||!token->render_succeeded||
       !token->reply_succeeded||
       !token->audio_succeeded||
       c->capture_class!=1||!origin_request||!slot_paths||
       !slot_count||slot_count>HOST_CORRECTION_MAX_DICTS||
       root_source_index>=slot_count||c->allowed_count<1||
       slot_count!=(uint32_t)c->allowed_count)return -1;
    int8_t mapping[HOST_CORRECTION_MAX_DICTS];
    memset(mapping,-1,sizeof mapping);
    for(uint32_t i=0;i<slot_count;i++) {
        const IMText *t=&slot_paths[i];
        if(t->encoding!=UTF16_CODESET||t->char_length<1||!t->text.utf_chars||
           !correction_utf16_valid(t->text.utf_chars,(size_t)t->char_length))
            return -1;
        atok_text requested={t->text.utf_chars,(size_t)t->char_length};
        int found=-1;
        for(int j=0;j<c->allowed_count;j++)
            if(correction_same(&requested,&c->allowed_paths[j])) {
                if(found>=0)return -1;
                found=j;
            }
        if(found<0)return -1;
        for(uint32_t j=0;j<i;j++)if(mapping[j]==found)return -1;
        mapping[i]=(int8_t)found;
    }
    if(!correction_same(&c->original_path,
                        &c->allowed_paths[(unsigned)mapping[root_source_index]]))
        return -1;
    host_span_link_publish_token common={
        .magic=HOST_SPAN_LINK_PUBLISH_TOKEN_MAGIC,
        .q26_status=HOST_SPAN_LINK_Q26_STATUS_OK,
        .render_succeeded=token->render_succeeded,
        .audio_succeeded=token->audio_succeeded,
        .reply_succeeded=token->reply_succeeded
    };
    host_correction_capture legacy_view=*c;
    legacy_view.capture_class=0;
    if(host_span_link_publish_root(s,&legacy_view,&common)<0)return -1;
    host_span_link_root *r=&s->span_link_root;
    if(!r->valid||r->generation!=s->span_link_generation) {
        host_span_link_invalidate(s);
        return -1;
    }
    r->origin_request=origin_request;
    r->snapshot.capture_class=1;
    r->source_index=root_source_index;
    r->slot_count=slot_count;
    memcpy(r->slot_allowed,mapping,sizeof mapping);
    return 0;
}
int host_span_link_capture_root(host_session *s,host_correction_capture *c)
{
    if(!s||!c||c->active||!s->id||host_find(s->id)!=s||
       !s->span_link_root.valid)return -1;
    host_span_link_root *root=&s->span_link_root;
    const host_correction_capture *snapshot=&root->snapshot;
    if(!root->generation||s->span_link_generation!=root->generation||
       !snapshot->active||snapshot->allowed_count<1||
       snapshot->allowed_count>HOST_CORRECTION_MAX_DICTS||
       root->slot_count<1||root->slot_count>HOST_CORRECTION_MAX_DICTS||
       (root->slot_count!=1&&
        root->slot_count!=(uint32_t)snapshot->allowed_count)||
       root->source_index>=root->slot_count) {
        host_span_link_invalidate(s);
        return -1;
    }
    int root_slot_path=-1;
    for(uint32_t i=0;i<root->slot_count;i++) {
        int mapped=root->slot_allowed[i];
        if(mapped<0||mapped>=snapshot->allowed_count) {
            span_link_root_invalidate(s);
            return -1;
        }
        for(uint32_t j=0;j<i;j++)if(root->slot_allowed[j]==mapped) {
            span_link_root_invalidate(s);
            return -1;
        }
        if(i==root->source_index)root_slot_path=mapped;
    }
    if(root_slot_path<0||
       !correction_same(&snapshot->allowed_paths[root_slot_path],&snapshot->original_path)) {
        span_link_root_invalidate(s);
        return -1;
    }
    int provider_count=0, provider_match=1;
    for(int i=0;i<s->ui.electronic_count&&i<HOST_CORRECTION_MAX_DICTS;i++) {
        if(!s->ui.electronic_raw_enabled[i])continue;
        const atok_text *path=&s->ui.electronic_paths[i];
        if(!path->data||!path->length){provider_match=0;break;}
        int duplicate=0, found=0;
        for(int j=0;j<i;j++)
            if(s->ui.electronic_raw_enabled[j]&&s->ui.electronic_paths[j].data&&
               path->length==s->ui.electronic_paths[j].length&&
               !memcmp(path->data,s->ui.electronic_paths[j].data,
                       path->length*sizeof(UTFCHAR)))duplicate=1;
        if(duplicate)continue;
        ++provider_count;
        for(int j=0;j<snapshot->allowed_count;j++)
            if(snapshot->allowed_paths[j].data&&path->length==snapshot->allowed_paths[j].length&&
               !memcmp(path->data,snapshot->allowed_paths[j].data,
                       path->length*sizeof(UTFCHAR)))found=1;
        if(!found)provider_match=0;
    }
    if(snapshot->session_id!=s->id||
       s->ui.electronic_key_active||s->ui.electronic_key_granted||
       s->output_sequence_overflow||s->output_sequence!=root->output_sequence||
       !provider_match||provider_count!=snapshot->allowed_count||
       s->ui.electronic_metadata_revision!=root->verified_metadata_revision||
       s->ui.electronic_body_revision!=root->verified_body_revision||
       correction_display_hash(&s->ui)!=root->display_hash||
       host_correction_verify(s,snapshot,0)!=HOST_CORRECTION_EXACT) {
        span_link_root_invalidate(s);
        return -1;
    }
    int resolved=correction_resolve(&s->ui,&snapshot->original_path);
    if(resolved<0||resolved!=s->ui.electronic_selected) {
        span_link_root_invalidate(s);
        return -1;
    }
    if(span_link_capture_copy(c,snapshot)<0) {
        if(s->span_link_root.valid&&s->span_link_root.generation==root->generation&&
           s->span_link_root.nonce==root->nonce)host_span_link_invalidate(s);
        return -1;
    }
    c->span_link_sequence_high_water=root->sequence_high_water;
    c->span_link_sequence_valid=root->sequence_valid;
    c->link_page_generation=root->generation;
    c->link_page_nonce=root->nonce;
    c->link_page_output_sequence=root->output_sequence;
    c->link_page_index=0;
    c->link_page_is_root=1;
    c->link_slot_count=root->slot_count;
    c->link_source_index=root->source_index;
    memcpy(c->link_slot_allowed,root->slot_allowed,
           sizeof c->link_slot_allowed);
    span_link_root_consume(s);
    return 0;
}
void host_span_link_lease_clear(host_span_link_lease *lease)
{ if(lease)memset(lease,0,sizeof(*lease)); }
int host_span_link_lease_release(host_session *s,host_span_link_lease *lease)
{
    if(!s||!lease||!lease->valid)return -1;
    if(s->id!=lease->session_id||host_find(s->id)!=s)return -1;
    if(s->span_link_root.valid&&s->span_link_root.lease_held&&lease->owner_nonce&&
        s->span_link_root.generation==lease->generation&&
        s->span_link_root.nonce==lease->nonce&&
        s->span_link_root.origin_request==lease->origin_request&&
        s->span_link_root.owner_nonce==lease->owner_nonce) {
        s->span_link_root.lease_held=0;
        s->span_link_root.owner_nonce=0;
        host_span_link_lease_clear(lease);
        return 0;
    }
    return -1;
}
int host_span_link_lease_acquire(host_session *s,host_span_link_lease *lease)
{
    if(!lease)return -1;
    if(lease->valid) {
        if(s&&s->id==lease->session_id&&host_find(s->id)==s&&
           s->span_link_root.valid&&s->span_link_root.lease_held&&
            s->span_link_root.generation==lease->generation&&
             s->span_link_root.nonce==lease->nonce&&
             s->span_link_root.origin_request==lease->origin_request&&
             s->span_link_root.owner_nonce==lease->owner_nonce)
            return -1;
        host_span_link_lease_clear(lease);
        return -1;
    }
    if(!s||!s->id||host_find(s->id)!=s||!s->span_link_root.valid||
       !s->span_link_root.generation||!s->span_link_root.nonce||
       s->span_link_root.lease_held){host_span_link_lease_clear(lease);return -1;}
    if(span_link_owner_nonce_counter==UINT64_MAX) {
        host_span_link_lease_clear(lease);
        return -1;
    }
    lease->session_id=s->id;
    lease->origin_request=s->span_link_root.origin_request;
    lease->generation=s->span_link_root.generation;
    lease->nonce=s->span_link_root.nonce;
    lease->owner_nonce=++span_link_owner_nonce_counter;
    lease->valid=1;
    s->span_link_root.owner_nonce=lease->owner_nonce;
    s->span_link_root.lease_held=1;
    if(host_span_link_lease_revalidate(s,lease)<0) {
        host_span_link_lease_clear(lease);
        return -1;
    }
    return 0;
}
int host_span_link_lease_revalidate(host_session *s,host_span_link_lease *lease)
{
    if(!s||!lease||!lease->valid)return -1;
    if(s->id!=lease->session_id||host_find(s->id)!=s)return -1;
    if(!s->span_link_root.valid||
       s->span_link_root.generation!=lease->generation||
       s->span_link_generation!=lease->generation||
       s->span_link_root.nonce!=lease->nonce||
       s->span_link_root.origin_request!=lease->origin_request||!lease->owner_nonce||
       !s->span_link_root.lease_held||
       s->span_link_root.owner_nonce!=lease->owner_nonce) {
        if(s->span_link_root.valid&&s->span_link_root.generation==lease->generation&&
            s->span_link_root.nonce==lease->nonce&&
            s->span_link_root.owner_nonce==lease->owner_nonce)
            host_span_link_invalidate(s);
        host_span_link_lease_clear(lease);
        return -1;
    }
    host_span_link_root *r=&s->span_link_root;
    host_correction_capture *c=&r->snapshot;
    int mapped_path=-1;
    if(!c->active||c->allowed_count<1||c->allowed_count>HOST_CORRECTION_MAX_DICTS||
       r->slot_count<1||r->slot_count>HOST_CORRECTION_MAX_DICTS||
       (r->slot_count!=1&&r->slot_count!=(uint32_t)c->allowed_count)||
       r->source_index>=r->slot_count)goto invalid;
    for(uint32_t i=0;i<r->slot_count;i++) {
        int m=r->slot_allowed[i];
        if(m<0||m>=c->allowed_count)goto invalid;
        for(uint32_t j=0;j<i;j++)if(r->slot_allowed[j]==m)goto invalid;
        if(i==r->source_index)mapped_path=m;
    }
    if(mapped_path<0||!correction_same(&c->allowed_paths[mapped_path],&c->original_path))
        goto invalid;
    int providers=0;
    if(s->ui.electronic_count<1||s->ui.electronic_count>HOST_CORRECTION_MAX_DICTS)
        goto invalid;
    for(int i=0;i<s->ui.electronic_count;i++)if(s->ui.electronic_raw_enabled[i]) {
        const atok_text *p=&s->ui.electronic_paths[i];
        if(!p->data||!p->length)goto invalid;
        int duplicate=0,found=0;
        for(int j=0;j<i;j++)if(s->ui.electronic_raw_enabled[j]&&
            correction_same(&s->ui.electronic_paths[j],p))duplicate=1;
        if(duplicate)continue;
        providers++;
        for(int j=0;j<c->allowed_count;j++)
            if(correction_same(&c->allowed_paths[j],p))found=1;
        if(!found)goto invalid;
    }
    if(providers!=c->allowed_count)goto invalid;
    if(r->verified_metadata_revision!=s->ui.electronic_metadata_revision||
       r->verified_body_revision!=s->ui.electronic_body_revision)goto invalid;
    /* LE operations advance revisions; compare the captured content at the
       current revisions, while retaining every other snapshot identity gate. */
    host_correction_capture check=*c;
    check.metadata_revision=s->ui.electronic_metadata_revision;
    check.body_revision=s->ui.electronic_body_revision;
    if(c->original_prefix.length==0)
        check.original_prefix=s->ui.electronic_lookup_prefix;
    if(s->output_sequence_overflow||s->output_sequence!=r->output_sequence||
       s->ui.electronic_key_active||
       s->ui.electronic_key_granted||!c->active||c->session_id!=s->id||
       host_correction_verify(s,&check,0)!=HOST_CORRECTION_EXACT||
       r->display_hash!=correction_display_hash(&s->ui)||
       !span_link_prefix_restore_ok(c,&s->ui))goto invalid;
    return 0;
invalid:
    host_span_link_invalidate(s);
    host_span_link_lease_clear(lease);
    return -1;
}
int host_span_link_lease_origin_request(host_session *s,host_span_link_lease *lease,
                                        uint32_t *origin_request)
{
    if(!origin_request||host_span_link_lease_revalidate(s,lease)<0)return -1;
    if(lease->origin_request==0)return -1;
    *origin_request=lease->origin_request;
    return 0;
}
int host_span_link_lease_capture(host_session *s,host_span_link_lease *lease,
                                 host_correction_capture *dst)
{
    if(!s||!lease||!dst||dst->active||!lease->valid||
       host_span_link_lease_revalidate(s,lease)<0)return -1;
    if(span_link_capture_copy(dst,&s->span_link_root.snapshot)<0) {
        host_span_link_root *r=&s->span_link_root;
        if(r->valid&&r->lease_held&&r->generation==lease->generation&&r->nonce==lease->nonce&&
           r->owner_nonce==lease->owner_nonce)
            host_span_link_invalidate(s);
        host_span_link_lease_clear(lease);
        return -1;
    }
    dst->span_link_sequence_high_water=s->span_link_root.sequence_high_water;
    dst->span_link_sequence_valid=s->span_link_root.sequence_valid;
    dst->link_page_generation=lease->generation;
    dst->link_page_nonce=lease->nonce;
    dst->link_page_owner_nonce=lease->owner_nonce;
    dst->link_page_output_sequence=s->span_link_root.output_sequence;
    dst->link_page_index=0;
    dst->link_page_is_root=1;
    dst->link_slot_count=s->span_link_root.slot_count;
    dst->link_source_index=s->span_link_root.source_index;
    memcpy(dst->link_slot_allowed,s->span_link_root.slot_allowed,
           sizeof dst->link_slot_allowed);
    return 0;
}
int host_correction_capture_begin(host_session *s,host_correction_capture *c)
{
    if(!s||!c||c->active||!s->id||host_find(s->id)!=s)return -1;
    atok_adapter *a=&s->ui;
    if(!a->focused||a->visible||a->total||a->ordinal||a->page_count||a->page_ordinal||a->page_start||
       a->preedit.length<2||!a->preedit.data||!a->preedit_feedback||a->caret<0||
       (a->electronic_lookup_prefix.length&&!a->electronic_lookup_prefix.data)||
       a->electronic_count<1||a->electronic_count>HOST_CORRECTION_MAX_DICTS||
       a->electronic_selected<0||a->electronic_selected>=a->electronic_count||
       !a->electronic_raw_enabled[a->electronic_selected]||
       !atok_adapter_current_span_cache_fresh(a,0))return -1;
    memset(c,0,sizeof(*c));
    c->session_id=s->id; c->focused=a->focused; c->caret=a->caret;
    c->capture_output_sequence=s->output_sequence;
    c->key_generation=a->electronic_key_generation; c->key_selected=a->electronic_key_selected;
    c->metadata_revision=a->electronic_metadata_revision; c->body_revision=a->electronic_body_revision;
    c->selected_at_capture=a->electronic_selected;
    c->display_hash=correction_display_hash(a);
    if(!c->display_hash)return -1;
    if(correction_copy(&c->original_path,&a->electronic_paths[a->electronic_selected])<0||
       correction_copy(&c->original_heading,&a->electronic_heading)<0||
       correction_copy(&c->original_body,&a->electronic_body)<0||
       correction_copy(&c->original_prefix,&a->electronic_lookup_prefix)<0||
       correction_copy(&c->preedit,&a->preedit)<0)goto fail;
    c->feedback_count=a->preedit.length;
    if(c->feedback_count>SIZE_MAX/sizeof(*c->feedback))goto fail;
    c->feedback=malloc(c->feedback_count*sizeof(*c->feedback)); if(!c->feedback)goto fail;
    memcpy(c->feedback,a->preedit_feedback,c->feedback_count*sizeof(*c->feedback));
    size_t reverse_span=0;
    while(reverse_span<c->feedback_count&&c->feedback[reverse_span]==1u)++reverse_span;
    if(!reverse_span||reverse_span==c->feedback_count)goto fail;
    if(reverse_span<c->preedit.length&&c->preedit.data[reverse_span-1]>=0xd800&&
       c->preedit.data[reverse_span-1]<=0xdbff&&
       c->preedit.data[reverse_span]>=0xdc00&&c->preedit.data[reverse_span]<=0xdfff)goto fail;
    for(size_t i=reverse_span;i<c->feedback_count;i++)if(c->feedback[i]!=2u)goto fail;
     if(c->original_prefix.length>reverse_span||
        (c->original_prefix.length&&memcmp(c->original_prefix.data,c->preedit.data,
               c->original_prefix.length*sizeof(UTFCHAR))))goto fail;
     if(!c->original_prefix.length&&
        (!c->original_heading.length||!c->original_heading.data||
         !c->original_body.length||!c->original_body.data||
         c->original_heading.length>reverse_span||
         memcmp(c->original_heading.data,c->preedit.data,
                c->original_heading.length*sizeof(UTFCHAR))))goto fail;
    for(int i=0;i<a->electronic_count;i++)if(a->electronic_raw_enabled[i]){
        if(a->electronic_paths[i].length&&!a->electronic_paths[i].data)goto fail;
        if(!a->electronic_paths[i].length)goto fail;
        int duplicate=0; for(int j=0;j<c->allowed_count;j++)
            if(c->allowed_paths[j].length==a->electronic_paths[i].length&&
               !memcmp(c->allowed_paths[j].data,a->electronic_paths[i].data,c->allowed_paths[j].length*sizeof(UTFCHAR)))duplicate=1;
        if(!duplicate) {
            if(correction_copy(&c->allowed_paths[c->allowed_count],&a->electronic_paths[i])<0)goto fail;
            c->allowed_count++;
        }
    }
    if(!c->allowed_count||!atok_adapter_current_span_cache_fresh(a,1))goto fail;
    c->active=1; return 0;
fail: host_correction_clear(c); return -1;
}
int host_type22_capture_begin(host_session *s,host_correction_capture *c)
{
    if(!s||!c||c->active||!s->id||host_find(s->id)!=s)return -1;
    atok_adapter *a=&s->ui;
    if(!a->focused||a->visible||a->total||a->ordinal||a->page_count||
       a->page_ordinal||a->page_start||!a->preedit.length||!a->preedit.data||
       !a->preedit_feedback||a->caret<0||
       (size_t)a->caret>a->preedit.length||
       a->electronic_count<1||a->electronic_count>HOST_CORRECTION_MAX_DICTS||
       !a->electronic_metadata_revision||!a->electronic_body_revision||
       a->electronic_selected<0||a->electronic_selected>=a->electronic_count||
       !a->electronic_raw_enabled[a->electronic_selected]||
       !a->electronic_heading.data||!a->electronic_heading.length||
       !a->electronic_body.data||!a->electronic_body.length||
       !correction_utf16_valid(a->preedit.data,a->preedit.length)||
       !correction_utf16_valid(a->electronic_heading.data,a->electronic_heading.length)||
       !correction_body_valid(&a->electronic_body)||
       (a->electronic_lookup_prefix.length&&
        (!a->electronic_lookup_prefix.data||
         !correction_utf16_valid(a->electronic_lookup_prefix.data,
                                 a->electronic_lookup_prefix.length))))
        return -1;
    for(size_t i=0;i<a->preedit.length;i++)
        if(a->preedit_feedback[i]!=1u)return -1;
    if((a->electronic_lookup_prefix.length&&
        (a->electronic_lookup_prefix.length>a->preedit.length||
         memcmp(a->electronic_lookup_prefix.data,a->preedit.data,
                a->electronic_lookup_prefix.length*sizeof(UTFCHAR))))||
       (!a->electronic_lookup_prefix.length&&
        (a->electronic_heading.length>a->preedit.length||
         memcmp(a->electronic_heading.data,a->preedit.data,
                a->electronic_heading.length*sizeof(UTFCHAR))))||
       s->output_sequence_overflow||a->electronic_key_active||
       a->electronic_key_granted)
        return -1;
    memset(c,0,sizeof(*c));
    c->session_id=s->id;c->capture_class=1;c->focused=a->focused;c->caret=a->caret;
    c->capture_output_sequence=s->output_sequence;
    c->key_generation=a->electronic_key_generation;
    c->key_selected=a->electronic_key_selected;
    c->metadata_revision=a->electronic_metadata_revision;
    c->body_revision=a->electronic_body_revision;
    c->selected_at_capture=a->electronic_selected;
    c->display_hash=correction_display_hash(a);
    if(!c->display_hash||
       correction_copy(&c->original_path,&a->electronic_paths[a->electronic_selected])<0||
       correction_copy(&c->original_heading,&a->electronic_heading)<0||
       correction_copy(&c->original_body,&a->electronic_body)<0||
       correction_copy(&c->original_prefix,&a->electronic_lookup_prefix)<0||
       correction_copy(&c->preedit,&a->preedit)<0)goto type22_fail;
    c->feedback_count=a->preedit.length;
    if(c->feedback_count>SIZE_MAX/sizeof(*c->feedback))goto type22_fail;
    c->feedback=malloc(c->feedback_count*sizeof(*c->feedback));
    if(!c->feedback)goto type22_fail;
    memcpy(c->feedback,a->preedit_feedback,c->feedback_count*sizeof(*c->feedback));
    for(int i=0;i<a->electronic_count;i++)if(a->electronic_raw_enabled[i]) {
        if(!a->electronic_paths[i].data||!a->electronic_paths[i].length||
           !correction_utf16_valid(a->electronic_paths[i].data,
                                   a->electronic_paths[i].length))goto type22_fail;
        for(int j=0;j<c->allowed_count;j++)
            if(correction_same(&c->allowed_paths[j],&a->electronic_paths[i]))
                goto type22_fail;
        if(c->allowed_count>=HOST_CORRECTION_MAX_DICTS||
           correction_copy(&c->allowed_paths[c->allowed_count],
                           &a->electronic_paths[i])<0)goto type22_fail;
        c->allowed_count++;
    }
    if(!c->allowed_count||correction_resolve(a,&c->original_path)!=a->electronic_selected)
        goto type22_fail;
    c->active=1;
    return 0;
type22_fail:
    host_correction_clear(c);
    return -1;
}
host_correction_result host_correction_verify(const host_session *s,const host_correction_capture *c,int output_seen)
{
    if(!s||!c||!c->active||s->id!=c->session_id||
       !c->preedit.data||!c->feedback||!c->feedback_count||
       c->preedit.length!=c->feedback_count||!c->original_path.data||
        !c->original_heading.data||!c->original_body.data||
        (c->original_prefix.length&&!c->original_prefix.data))
        return HOST_CORRECTION_ERROR;
    if(host_find(s->id)!=s)return HOST_CORRECTION_ERROR;
    if(output_seen)return HOST_CORRECTION_OUTPUT_SEEN;
    if(s->output_sequence_overflow||
       s->output_sequence!=c->capture_output_sequence)
        return HOST_CORRECTION_OUTPUT_SEEN;
    const atok_adapter *a=&s->ui;
    if(a->focused!=c->focused||a->caret!=c->caret||a->preedit.length!=c->preedit.length||
       !a->preedit.data||memcmp(a->preedit.data,c->preedit.data,c->preedit.length*sizeof(UTFCHAR))||
       !a->preedit_feedback||memcmp(a->preedit_feedback,c->feedback,c->feedback_count*sizeof(uint32_t))||
       a->electronic_key_generation!=c->key_generation||a->electronic_key_selected!=c->key_selected||
        a->electronic_key_active)return HOST_CORRECTION_INPUT_UNPROVEN;
    if(c->capture_class==1) {
        if(c->preedit.length<1)return HOST_CORRECTION_INPUT_UNPROVEN;
        for(size_t i=0;i<c->feedback_count;i++)
            if(c->feedback[i]!=1u)return HOST_CORRECTION_INPUT_UNPROVEN;
    } else if(c->capture_class!=0) return HOST_CORRECTION_ERROR;
    if(a->electronic_metadata_revision<c->metadata_revision||
       a->electronic_body_revision<c->body_revision)
        return HOST_CORRECTION_INPUT_UNPROVEN;
    /* Resolve identity from current metadata, never from the ephemeral LE slot. */
    int selected_path_matches=0;
    if(a->electronic_count>=1&&a->electronic_count<=HOST_CORRECTION_MAX_DICTS&&
       a->electronic_selected>=0&&a->electronic_selected<a->electronic_count&&
       a->electronic_paths[a->electronic_selected].data&&
       a->electronic_paths[a->electronic_selected].length==c->original_path.length&&
       !memcmp(a->electronic_paths[a->electronic_selected].data,c->original_path.data,
               c->original_path.length*sizeof(UTFCHAR))) selected_path_matches=1;
    if(!selected_path_matches)return HOST_CORRECTION_INPUT_UNPROVEN;
    if(a->electronic_count<1||a->electronic_count>HOST_CORRECTION_MAX_DICTS||
       a->electronic_selected<0||a->electronic_selected>=a->electronic_count)
        return HOST_CORRECTION_DETAIL_ONLY;
    if(a->visible||a->total||a->ordinal||a->page_count||a->page_ordinal||a->page_start||
       !a->electronic_raw_enabled[a->electronic_selected])
        return HOST_CORRECTION_DETAIL_ONLY;
    if(correction_display_hash(a)!=c->display_hash)return HOST_CORRECTION_DETAIL_ONLY;
    if(a->electronic_body.length!=c->original_body.length||!a->electronic_body.data||
       memcmp(a->electronic_body.data,c->original_body.data,c->original_body.length*sizeof(UTFCHAR))||
       a->electronic_heading.length!=c->original_heading.length||!a->electronic_heading.data||
       memcmp(a->electronic_heading.data,c->original_heading.data,c->original_heading.length*sizeof(UTFCHAR))||
        a->electronic_lookup_prefix.length!=c->original_prefix.length||
        (c->original_prefix.length&&(!a->electronic_lookup_prefix.data||
         memcmp(a->electronic_lookup_prefix.data,c->original_prefix.data,c->original_prefix.length*sizeof(UTFCHAR)))))
       return HOST_CORRECTION_DETAIL_ONLY;
    return HOST_CORRECTION_EXACT;
}
static int span_link_capture_incarnation_valid(host_session *s,
                                               const host_correction_capture *c)
{
    if(!c->link_page_generation)return 1;
    if(!c->link_page_nonce||s->span_link_generation!=c->link_page_generation||
       s->span_link_last_nonce!=c->link_page_nonce)return 0;
    if(c->link_page_owner_nonce) {
        host_span_link_root *r=&s->span_link_root;
        if(!r->valid||!r->lease_held||r->generation!=c->link_page_generation||
           r->nonce!=c->link_page_nonce||r->owner_nonce!=c->link_page_owner_nonce)
            return 0;
    } else if(s->span_link_root.valid)return 0;
    if(s->output_sequence_overflow||s->output_sequence!=c->link_page_output_sequence) {
        host_span_link_invalidate(s);
        return 0;
    }
    return 1;
}
static int correction_same(const atok_text *a,const atok_text *b)
{
    return a&&b&&a->data&&b->data&&a->length==b->length&&
        !memcmp(a->data,b->data,a->length*sizeof(UTFCHAR));
}
static int correction_input_equal(const host_session *s,const host_correction_capture *c)
{
    const atok_adapter *a=&s->ui;
    return a->focused==c->focused&&a->caret==c->caret&&
        correction_same(&a->preedit,&c->preedit)&&a->preedit_feedback&&
        !memcmp(a->preedit_feedback,c->feedback,c->feedback_count*sizeof(uint32_t))&&
        a->electronic_key_generation==c->key_generation&&
         a->electronic_key_selected==c->key_selected&&!a->electronic_key_active&&
         !a->visible&&!a->total&&!a->ordinal&&!a->page_count&&!a->page_ordinal&&!a->page_start&&
         a->electronic_count>0&&a->electronic_count<=HOST_CORRECTION_MAX_DICTS&&
        a->electronic_selected>=0&&a->electronic_selected<a->electronic_count;
}
static int correction_resolve(const atok_adapter *a,const atok_text *path)
{
    int found=-1;
    if(!path||!path->data||!path->length)return -1;
    for(int i=0;i<a->electronic_count;i++) {
        if(!a->electronic_raw_enabled[i]||!correction_same(&a->electronic_paths[i],path))continue;
        if(found>=0)return -1;
        found=i;
    }
    return found;
}
static int correction_body_valid(const atok_text *body)
{ return body&&correction_utf16_valid(body->data,body->length); }
static int correction_action_only(const atok_adapter *a,size_t mark)
{
    if(a->window_action_overflow||a->window_action_count<mark)return 0;
    for(size_t i=mark;i<a->window_action_count;i++)
        if(a->window_actions[i].family!=2||a->window_actions[i].kind!=1||
           a->window_actions[i].origin!=3)return 0;
    return 1;
}
static int span_link_target_prefix_valid(const host_correction_capture *c,
                                         const atok_text *heading,
                                         const atok_text *prefix)
{
    if(c->capture_class!=1)return 1;
    if(!prefix->length)return 1;
    if(!correction_body_valid(prefix))return 0;
    if(correction_same(prefix,&c->original_prefix))return 1;
    return prefix->length<=heading->length&&heading->data&&
        !memcmp(prefix->data,heading->data,prefix->length*sizeof(UTFCHAR));
}
static int correction_move(host_session *s,host_correction_capture *c,uint32_t seq,
                           const atok_text *path,int restore)
{
    if(!s||!c||!c->active||!seq||host_find(s->id)!=s||s->id!=c->session_id||
       !correction_input_equal(s,c))return -1;
    atok_adapter *a=&s->ui;
    int target=correction_resolve(a,path);
    if(target<0)return -1;
    if(a->electronic_selected==target&&correction_same(&a->electronic_paths[target],path)&&
       (restore||correction_body_valid(&a->electronic_body)))return 0;
    int values[5]={5,1,(int)0x8c000002u,(int)seq,target};
    IMText owned_path={.encoding=UTF16_CODESET,.char_length=(int)path->length};
    owned_path.text.utf_chars=path->data;
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.BasicAux",1,5,values,1,&owned_path};
    IMInputEvent event={0}; event.aux.type=IM_EventAux; event.aux.aux=&aux;
    unsigned old_origin=a->window_action_origin;
    size_t mark=atok_adapter_window_action_mark(a);
    unsigned metadata=a->electronic_metadata_revision,body=a->electronic_body_revision;
    uint64_t generation=a->electronic_key_generation;
    int key_selected=a->electronic_key_selected;
    a->window_action_origin=3;
    methods->if_SendEvent(&s->le,&event);
    callbacks.iml_delete(&s->le);
    int ok=correction_action_only(a,mark)&&correction_input_equal(s,c)&&
        a->electronic_key_generation==generation&&a->electronic_key_selected==key_selected&&
        a->electronic_metadata_revision>metadata&&a->electronic_body_revision>body&&
        a->electronic_selected>=0&&a->electronic_selected<a->electronic_count&&
        a->electronic_raw_enabled[a->electronic_selected]&&
        correction_same(&a->electronic_paths[a->electronic_selected],path)&&
        correction_body_valid(&a->electronic_body);
    if(atok_adapter_window_actions_truncate(a,mark)<0)ok=0;
    a->window_action_origin=old_origin;
    return ok?0:-1;
}
int host_correction_select(host_session *s,host_correction_capture *c,uint32_t seq,const IMText *path)
{
    if(!path||path->encoding!=UTF16_CODESET||path->char_length<=0||!path->text.utf_chars)return -1;
    atok_text requested={path->text.utf_chars,(size_t)path->char_length};
    if(!correction_utf16_valid(requested.data,requested.length))return -1;
    int allowed=-1;
    if(c&&c->active)for(int i=0;i<c->allowed_count;i++)
        if(correction_same(&requested,&c->allowed_paths[i])){allowed=i;break;}
    return allowed>=0?correction_move(s,c,seq,&c->allowed_paths[allowed],0):-1;
}
int host_correction_restore(host_session *s,host_correction_capture *c,uint32_t seq)
{
    if(!c||!c->active)return -1;
    return correction_move(s,c,seq,&c->original_path,1);
}
int host_correction_republish(host_session *s,host_correction_capture *c,
                              uint32_t ordinal,uint32_t seq)
{
    if(!s||!c||!c->active||!seq||host_find(s->id)!=s||
       s->id!=c->session_id||!correction_input_equal(s,c)||
       !c->original_prefix.length||!c->original_prefix.data||
       !correction_body_valid(&c->original_prefix))return -1;
    atok_adapter *a=&s->ui;
    if(a->electronic_selected<0||a->electronic_selected>=a->electronic_count||
       !a->electronic_raw_enabled[a->electronic_selected]||
       !correction_same(&a->electronic_paths[a->electronic_selected],&c->original_path)||
       !correction_same(&a->electronic_heading,&c->original_heading)||
       !correction_same(&a->electronic_body,&c->original_body)||
       a->electronic_metadata_revision==c->metadata_revision||
       a->electronic_body_revision==c->body_revision||
       a->electronic_key_generation!=c->key_generation||
       a->electronic_key_selected!=c->key_selected)return -1;
    unsigned metadata=a->electronic_metadata_revision,body=a->electronic_body_revision;
    size_t mark=atok_adapter_window_action_mark(a);
    unsigned old_origin=a->window_action_origin;
    a->window_action_origin=3;
    int rc=host_basic_dictionary_prepare(s->id,ordinal,seq);
    int ok=rc==0&&correction_input_equal(s,c)&&
       a->electronic_metadata_revision!=metadata&&a->electronic_body_revision!=body&&
       a->electronic_key_generation==c->key_generation&&
       a->electronic_key_selected==c->key_selected&&
       a->electronic_selected>=0&&a->electronic_selected<a->electronic_count&&
       a->electronic_raw_enabled[a->electronic_selected]&&
       correction_same(&a->electronic_paths[a->electronic_selected],&c->original_path)&&
       correction_same(&a->electronic_heading,&c->original_heading)&&
       correction_same(&a->electronic_body,&c->original_body)&&
       a->electronic_lookup_prefix.length>0&&correction_body_valid(&a->electronic_lookup_prefix)&&
       correction_action_only(a,mark);
    if(atok_adapter_window_actions_truncate(a,mark)<0)ok=0;
    a->window_action_origin=old_origin;
    return ok?0:-1;
}
static int span_link_capture_ready_internal(host_session *s,host_correction_capture *c,
                                             uint32_t seq,int restoring,
                                             int allow_unresolved_root)
{
     if(!s||!c||!seq||!c->active||!c->session_id||s->id!=c->session_id||
        host_find(s->id)!=s||!c->original_path.data||!c->original_path.length||
        !c->preedit.data||!c->preedit.length||
        (c->capture_class==0&&c->preedit.length<2)||
        (c->capture_class!=0&&c->capture_class!=1)||!c->feedback||
       c->feedback_count!=c->preedit.length||c->allowed_count<1||
       c->allowed_count>HOST_CORRECTION_MAX_DICTS||
          !correction_input_equal(s,c)||correction_display_hash(&s->ui)!=c->display_hash||
         !span_link_capture_incarnation_valid(s,c))return 0;
    size_t reverse_span=0;
    while(reverse_span<c->feedback_count&&c->feedback[reverse_span]==1u)++reverse_span;
     if(!correction_body_valid(&c->original_heading)||
        !correction_body_valid(&c->original_body)||
        (c->original_prefix.length&&!correction_body_valid(&c->original_prefix)))
         return 0;
     if(c->capture_class==1) {
         if(reverse_span!=c->feedback_count||
            (c->original_prefix.length&&
             (c->original_prefix.length>c->preedit.length||
              memcmp(c->original_prefix.data,c->preedit.data,
                     c->original_prefix.length*sizeof(UTFCHAR))))||
            (!c->original_prefix.length&&
             (c->original_heading.length>c->preedit.length||
              memcmp(c->original_heading.data,c->preedit.data,
                     c->original_heading.length*sizeof(UTFCHAR)))))
             return 0;
     } else {
         if(!reverse_span||reverse_span==c->feedback_count||
            (!c->original_prefix.length&&
             (c->original_heading.length>reverse_span||
              memcmp(c->original_heading.data,c->preedit.data,
                     c->original_heading.length*sizeof(UTFCHAR))))||
            (c->original_prefix.length&&
             (c->original_prefix.length>reverse_span||
              memcmp(c->original_prefix.data,c->preedit.data,
                     c->original_prefix.length*sizeof(UTFCHAR)))))return 0;
         for(size_t i=reverse_span;i<c->feedback_count;i++)
             if(c->feedback[i]!=2u)return 0;
     }
     if(c->capture_class==0&&reverse_span<c->preedit.length&&
       c->preedit.data[reverse_span-1]>=0xd800&&c->preedit.data[reverse_span-1]<=0xdbff&&
       c->preedit.data[reverse_span]>=0xdc00&&c->preedit.data[reverse_span]<=0xdfff)return 0;
    int path_allowed=0,selected_path_allowed=0;
    for(int i=0;i<c->allowed_count;i++)
        if(correction_same(&c->original_path,&c->allowed_paths[i]))path_allowed=1;
    if(s->ui.electronic_selected>=0&&s->ui.electronic_selected<s->ui.electronic_count)
        for(int i=0;i<c->allowed_count;i++)
            if(correction_same(&s->ui.electronic_paths[s->ui.electronic_selected],
                               &c->allowed_paths[i]))selected_path_allowed=1;
      int root_resolved=correction_resolve(&s->ui,&c->original_path);
      if(allow_unresolved_root) {
          int owned=0,allowed=0;
          for(int i=0;i<s->ui.electronic_count;i++)
              if(correction_same(&s->ui.electronic_paths[i],&c->original_path))owned++;
          for(int i=0;i<c->allowed_count;i++)
              if(correction_same(&c->allowed_paths[i],&c->original_path))allowed++;
          if(owned!=1||allowed!=1)return 0;
      }
      if(!path_allowed||
         (!allow_unresolved_root&&root_resolved<0)||
         s->ui.electronic_selected<0||s->ui.electronic_selected>=s->ui.electronic_count||
         !selected_path_allowed||
         (!restoring&&!s->ui.electronic_raw_enabled[s->ui.electronic_selected])||
         (!restoring&&correction_resolve(&s->ui,
              &s->ui.electronic_paths[s->ui.electronic_selected])<0))return 0;
     if(c->link_page_generation&&s->span_link_root.valid&&
        s->span_link_root.generation==c->link_page_generation&&
        s->span_link_root.nonce==c->link_page_nonce&&
        s->span_link_root.sequence_valid&&
        (!c->span_link_sequence_valid||
         c->span_link_sequence_high_water<s->span_link_root.sequence_high_water)) {
         c->span_link_sequence_high_water=s->span_link_root.sequence_high_water;
         c->span_link_sequence_valid=1;
     }
     return 1;
}
static int span_link_capture_ready(host_session *s,host_correction_capture *c,uint32_t seq)
{ return span_link_capture_ready_internal(s,c,seq,0,0); }
static int span_link_sequence_available(const host_correction_capture *c,
                                        uint32_t seq,unsigned reserve)
{
    if(!c||!seq||seq>(uint32_t)INT_MAX||reserve>(unsigned)INT_MAX||
       seq>(uint32_t)INT_MAX-reserve)return 0;
    return !c->span_link_sequence_valid||seq>c->span_link_sequence_high_water;
}
static void span_link_record_sequence(host_session *s,const host_correction_capture *c)
{
    if(!s||!c||!c->link_page_generation||!s->span_link_root.valid||
       s->span_link_root.generation!=c->link_page_generation||
       s->span_link_root.nonce!=c->link_page_nonce||
       !c->link_page_owner_nonce||!s->span_link_root.lease_held||
       s->span_link_root.owner_nonce!=c->link_page_owner_nonce||
       !c->span_link_sequence_valid)return;
    if(!s->span_link_root.sequence_valid||
       c->span_link_sequence_high_water>s->span_link_root.sequence_high_water)
        s->span_link_root.sequence_high_water=c->span_link_sequence_high_water;
    s->span_link_root.sequence_valid=1;
}
static void span_link_record_verified_restore(host_session *s,
                                              const host_correction_capture *c)
{
    if(s&&c&&s->span_link_root.valid&&c->link_page_generation&&
       s->span_link_root.generation==c->link_page_generation&&
       s->span_link_root.nonce==c->link_page_nonce&&
       c->link_page_owner_nonce&&s->span_link_root.lease_held&&
       s->span_link_root.owner_nonce==c->link_page_owner_nonce) {
        s->span_link_root.verified_metadata_revision=s->ui.electronic_metadata_revision;
        s->span_link_root.verified_body_revision=s->ui.electronic_body_revision;
    }
}
static int host_span_link_word_valid(const IMText *word)
{
    if(!word||word->encoding!=UTF16_CODESET||word->char_length<1||
       word->char_length>256||!word->text.utf_chars)return 0;
    size_t n=(size_t)word->char_length;
    if(!correction_utf16_valid(word->text.utf_chars,n))return 0;
    for(size_t i=0;i<n;i++) {
        UTFCHAR ch=word->text.utf_chars[i];
        if(ch<0x20||ch==0x7f||ch=='\\'||
           (ch==':'&&!(i==2&&n>3&&word->text.utf_chars[0]==0x5206&&word->text.utf_chars[1]==0x985e))||
           ch=='/')return 0;
        if(ch>=0xd800&&ch<=0xdbff)i++;
    }
    return 1;
}
static int span_link_path_arg(const IMText *path,const host_correction_capture *c)
{
    if(!path||path->encoding!=UTF16_CODESET||path->char_length<=0||
       !path->text.utf_chars||(size_t)path->char_length!=c->original_path.length||
       !correction_utf16_valid(path->text.utf_chars,(size_t)path->char_length))return 0;
    return c->original_path.data&&
        !memcmp(path->text.utf_chars,c->original_path.data,
                c->original_path.length*sizeof(UTFCHAR));
}
static int span_link_hop_record(host_session *s,host_correction_capture *c,
                                uint32_t depth)
{
    atok_adapter *a=&s->ui;
    int i=a->electronic_selected;
    atok_text p={0},h={0},b={0},prefix={0};
    if(i<0||i>=a->electronic_count||
       correction_copy(&p,&a->electronic_paths[i])<0||
       correction_copy(&h,&a->electronic_heading)<0||
       correction_copy(&b,&a->electronic_body)<0||
       correction_copy(&prefix,&a->electronic_lookup_prefix)<0) {
        correction_text_clear(&p);correction_text_clear(&h);
        correction_text_clear(&b);correction_text_clear(&prefix);
        span_link_hop_clear(c);return -1;
    }
    span_link_hop_clear(c);
    c->link_hop.path=p;c->link_hop.heading=h;c->link_hop.body=b;
    c->link_hop.prefix=prefix;
    c->link_hop.metadata_revision=a->electronic_metadata_revision;
    c->link_hop.body_revision=a->electronic_body_revision;
    c->link_hop.output_sequence=s->output_sequence;
    c->link_hop.depth=depth;c->link_hop.valid=1;
    return 0;
}
host_span_link_result host_span_link_search(host_session *s,host_correction_capture *c,
                                             uint32_t seq,const IMText *word,
                                             const IMText *expected_path,int output_seen)
{
    if(output_seen)return HOST_SPAN_LINK_OUTPUT_SEEN;
    if(!s||!c||host_find(s->id)!=s||!expected_path||
       (c->link_hop.valid&&c->link_hop.depth>=HOST_SPAN_LINK_MAX_HOP_DEPTH)||
       !seq||seq>(uint32_t)INT_MAX-2u||
       !span_link_path_arg(expected_path,c)||
       !host_span_link_word_valid(word))
        return HOST_SPAN_LINK_ERROR;
    if(!span_link_capture_ready(s,c,seq)||
       !span_link_sequence_available(c,seq,2u))
        return HOST_SPAN_LINK_ERROR;
    atok_adapter *a=&s->ui;
    int selected=a->electronic_selected;
    if(!correction_same(&a->electronic_paths[selected],&c->original_path)||
       !correction_same(&a->electronic_heading,&c->original_heading)||
       !correction_same(&a->electronic_body,&c->original_body)||
       span_link_anchor_contains(a->electronic_body.data,a->electronic_body.length,
                                 word->text.utf_chars,(size_t)word->char_length)!=1)
        return HOST_SPAN_LINK_ERROR;
    unsigned metadata=a->electronic_metadata_revision,body=a->electronic_body_revision;
    uint64_t output_before=s->output_sequence;
    if(s->output_sequence_overflow) {
        host_correction_clear(c);
        return HOST_SPAN_LINK_OUTPUT_SEEN;
    }
    size_t mark=atok_adapter_window_action_mark(a);
    unsigned old_origin=a->window_action_origin;
    a->window_action_origin=3;
    int values[5]={5,1,(int)0x8c000003u,(int)seq,2};
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.BasicAux",1,5,values,1,(IMText *)word};
    IMInputEvent event={0};event.aux.type=IM_EventAuxSet;event.aux.aux=&aux;
    methods->if_SendEvent(&s->le,&event);
    callbacks.iml_delete(&s->le);
    c->span_link_sequence_high_water=seq;c->span_link_sequence_valid=1;
    span_link_record_sequence(s,c);
    int action_ok=correction_action_only(a,mark);
    if(atok_adapter_window_actions_truncate(a,mark)<0)action_ok=0;
    a->window_action_origin=old_origin;
    if(s->output_sequence_overflow||s->output_sequence!=output_before) {
        host_correction_clear(c);
        return HOST_SPAN_LINK_OUTPUT_SEEN;
    }
    int ok=action_ok&&span_link_capture_ready(s,c,seq)&&
        a->electronic_selected==selected&&
        correction_same(&a->electronic_paths[selected],&c->original_path)&&
        a->electronic_metadata_revision>metadata&&a->electronic_body_revision>body&&
        correction_same(&a->electronic_heading,&(atok_text){word->text.utf_chars,
                                                               (size_t)word->char_length})&&
        span_link_target_prefix_valid(c,&a->electronic_heading,
                                      &a->electronic_lookup_prefix)&&
        correction_body_valid(&a->electronic_body);
    if(ok) {
        if(span_link_hop_record(s,c,c->link_hop.valid?c->link_hop.depth+1u:1u)<0)
            return HOST_SPAN_LINK_SEARCH_FAILED;
        return HOST_SPAN_LINK_EXACT;
    }
    span_link_hop_clear(c);
    return HOST_SPAN_LINK_SEARCH_FAILED;
}
host_span_link_result host_span_link_search_next(host_session *s,
        host_correction_capture *c,uint32_t seq,const IMText *word,int output_seen)
{
    if(output_seen)return HOST_SPAN_LINK_OUTPUT_SEEN;
    if(!s||!c||host_find(s->id)!=s||!c->active||!c->link_hop.valid)
        return HOST_SPAN_LINK_ERROR;
    if(c->link_hop.depth>=HOST_SPAN_LINK_MAX_HOP_DEPTH)
        return HOST_SPAN_LINK_ERROR;
    if(!seq||seq>(uint32_t)INT_MAX-2u||!host_span_link_word_valid(word)||
       !span_link_capture_ready_internal(s,c,seq,0,1)||
       !span_link_sequence_available(c,seq,2u))
        return HOST_SPAN_LINK_ERROR;
    if(s->output_sequence_overflow) {
        host_correction_clear(c);
        return HOST_SPAN_LINK_OUTPUT_SEEN;
    }
    atok_adapter *a=&s->ui;
    int selected=a->electronic_selected;
    if(selected<0||selected>=a->electronic_count||
       !a->electronic_raw_enabled[selected]||
       correction_resolve(a,&a->electronic_paths[selected])!=selected||
        !correction_same(&a->electronic_paths[selected],&c->link_hop.path)||
        !correction_same(&a->electronic_heading,&c->link_hop.heading)||
        !correction_same(&a->electronic_body,&c->link_hop.body)||
        a->electronic_lookup_prefix.length!=c->link_hop.prefix.length||
        (c->link_hop.prefix.length&&
         (!a->electronic_lookup_prefix.data||!c->link_hop.prefix.data||
          memcmp(a->electronic_lookup_prefix.data,c->link_hop.prefix.data,
                 c->link_hop.prefix.length*sizeof(UTFCHAR))))||
        a->electronic_metadata_revision!=c->link_hop.metadata_revision||
       a->electronic_body_revision!=c->link_hop.body_revision||
       s->output_sequence!=c->link_hop.output_sequence||
       span_link_anchor_contains(c->link_hop.body.data,c->link_hop.body.length,
           word->text.utf_chars,(size_t)word->char_length)!=1)
         return HOST_SPAN_LINK_ERROR;
    /* A root-source hop legitimately keeps the original selected path.  Its
     * identity is established by the owned hop snapshot, fresh revisions,
     * and the anchor check above; independently require a unique live root
     * slot and the captured allowed-path mapping before permitting another
     * hop. */
    if(correction_same(&a->electronic_paths[selected],&c->original_path)) {
        int owned=0,allowed=0;
        for(int i=0;i<a->electronic_count;i++)
            if(correction_same(&a->electronic_paths[i],&c->original_path))owned++;
        for(int i=0;i<c->allowed_count;i++)
            if(correction_same(&c->allowed_paths[i],&c->original_path))allowed++;
        if(owned!=1||allowed!=1||
           c->link_hop.metadata_revision<=c->metadata_revision||
           c->link_hop.body_revision<=c->body_revision)
            return HOST_SPAN_LINK_ERROR;
    }
    unsigned mr=a->electronic_metadata_revision,br=a->electronic_body_revision;
    uint64_t out=s->output_sequence;
    size_t mark=atok_adapter_window_action_mark(a);
    unsigned origin=a->window_action_origin;a->window_action_origin=3;
    int vals[5]={5,1,(int)0x8c000003u,(int)seq,2};
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.BasicAux",1,5,
                                  vals,1,(IMText *)word};
    IMInputEvent ev={0};ev.aux.type=IM_EventAux;ev.aux.aux=&aux;
    methods->if_SendEvent(&s->le,&ev);callbacks.iml_delete(&s->le);
    c->span_link_sequence_high_water=seq;c->span_link_sequence_valid=1;
    span_link_record_sequence(s,c);
    int actions=correction_action_only(a,mark);
    if(atok_adapter_window_actions_truncate(a,mark)<0)actions=0;
    a->window_action_origin=origin;
    if(s->output_sequence_overflow||s->output_sequence!=out) {
        host_correction_clear(c);return HOST_SPAN_LINK_OUTPUT_SEEN;
    }
    int ok=actions&&span_link_capture_ready_internal(s,c,seq,0,1)&&
       a->electronic_selected==selected&&
       correction_same(&a->electronic_paths[selected],&c->link_hop.path)&&
        a->electronic_metadata_revision>mr&&a->electronic_body_revision>br&&
        correction_same(&a->electronic_heading,&(atok_text){
            word->text.utf_chars,(size_t)word->char_length})&&
        span_link_target_prefix_valid(c,&a->electronic_heading,
                                      &a->electronic_lookup_prefix)&&
        correction_body_valid(&a->electronic_body);
    if(!ok){span_link_hop_clear(c);return HOST_SPAN_LINK_SEARCH_FAILED;}
    if(span_link_hop_record(s,c,c->link_hop.depth+1u)<0)
        return HOST_SPAN_LINK_SEARCH_FAILED;
    return HOST_SPAN_LINK_EXACT;
}
host_span_link_result host_span_link_search_entry(host_session *s,
                                                   host_correction_capture *c,
                                                   uint32_t seq,const IMText *word,
                                                   uint32_t source_index,
                                                   int output_seen)
{
    if(output_seen)return HOST_SPAN_LINK_OUTPUT_SEEN;
    if(!s||!c||host_find(s->id)!=s||!c->active||!c->link_page_is_root||
       (c->link_hop.valid&&c->link_hop.depth>=HOST_SPAN_LINK_MAX_HOP_DEPTH)||
       c->link_slot_count<1||c->link_slot_count>HOST_CORRECTION_MAX_DICTS||
       c->link_source_index>=c->link_slot_count||
       source_index>=c->link_slot_count||
       (c->link_slot_count!=1&&c->link_slot_count!=(uint32_t)c->allowed_count)||
        !host_span_link_word_valid(word))
         return HOST_SPAN_LINK_ERROR;
    int root_path=-1,source_path=-1;
    for(uint32_t i=0;i<c->link_slot_count;i++) {
        int mapped=c->link_slot_allowed[i];
        if(mapped<0||mapped>=c->allowed_count)return HOST_SPAN_LINK_ERROR;
        for(uint32_t j=0;j<i;j++)
            if(c->link_slot_allowed[j]==mapped)return HOST_SPAN_LINK_ERROR;
        if(i==c->link_source_index)root_path=mapped;
        if(i==source_index)source_path=mapped;
    }
    if(root_path<0||source_path<0||
       !correction_same(&c->allowed_paths[root_path],&c->original_path))
        return HOST_SPAN_LINK_ERROR;
    if(source_index==c->link_source_index) {
        IMText path={.encoding=UTF16_CODESET,
                     .char_length=(int)c->allowed_paths[source_path].length};
        path.text.utf_chars=c->allowed_paths[source_path].data;
        return host_span_link_search(s,c,seq,word,&path,0);
    }
    if(c->link_slot_count!=(uint32_t)c->allowed_count||
       !seq||seq>(uint32_t)INT_MAX-3u||
       !span_link_capture_ready(s,c,seq)||
       !span_link_sequence_available(c,seq,3u))
        return HOST_SPAN_LINK_ERROR;
    atok_text *source=&c->allowed_paths[source_path];
    int target=correction_resolve(&s->ui,source);
    if(target<0)return HOST_SPAN_LINK_ERROR;
    atok_adapter *a=&s->ui;
    uint64_t output_before=s->output_sequence;
    if(s->output_sequence_overflow) {
        host_correction_clear(c);
        return HOST_SPAN_LINK_OUTPUT_SEEN;
    }
    size_t mark=atok_adapter_window_action_mark(a);
    unsigned old_origin=a->window_action_origin;
    a->window_action_origin=3;
    int select_values[5]={5,1,(int)0x8c000002u,(int)seq,target};
    IMText select_path={.encoding=UTF16_CODESET,
                        .char_length=(int)source->length};
    select_path.text.utf_chars=source->data;
    IMAuxDrawCallbackStruct select_aux={"jp.co.justsystem.atokx3.BasicAux",1,5,
                                         select_values,1,&select_path};
    IMInputEvent select_event={0};
    select_event.aux.type=IM_EventAux;select_event.aux.aux=&select_aux;
    methods->if_SendEvent(&s->le,&select_event);
    callbacks.iml_delete(&s->le);
    c->span_link_sequence_high_water=seq;c->span_link_sequence_valid=1;
    span_link_record_sequence(s,c);
    if(s->output_sequence_overflow||s->output_sequence!=output_before) {
        (void)atok_adapter_window_actions_truncate(a,mark);
        a->window_action_origin=old_origin;
        host_correction_clear(c);
        return HOST_SPAN_LINK_OUTPUT_SEEN;
    }
    int selected_path=correction_resolve(a,source);
    int selected_ok=correction_action_only(a,mark)&&correction_input_equal(s,c)&&
        selected_path>=0&&a->electronic_selected==selected_path&&
        correction_same(&a->electronic_paths[a->electronic_selected],source)&&
        correction_same(&a->electronic_heading,&c->original_heading)&&
        correction_body_valid(&a->electronic_body)&&
        span_link_anchor_contains(a->electronic_body.data,a->electronic_body.length,
            word->text.utf_chars,(size_t)word->char_length)==1;
    if(atok_adapter_window_actions_truncate(a,mark)<0)selected_ok=0;
    a->window_action_origin=old_origin;
    if(!selected_ok){span_link_hop_clear(c);return HOST_SPAN_LINK_SEARCH_FAILED;}
    unsigned metadata=a->electronic_metadata_revision,body=a->electronic_body_revision;
    output_before=s->output_sequence;
    mark=atok_adapter_window_action_mark(a);
    old_origin=a->window_action_origin;
    a->window_action_origin=3;
    uint32_t search_seq=seq+1u;
    int search_values[5]={5,1,(int)0x8c000003u,(int)search_seq,2};
    IMAuxDrawCallbackStruct search_aux={"jp.co.justsystem.atokx3.BasicAux",1,5,
                                         search_values,1,(IMText *)word};
    IMInputEvent search_event={0};
    search_event.aux.type=IM_EventAux;search_event.aux.aux=&search_aux;
    methods->if_SendEvent(&s->le,&search_event);
    callbacks.iml_delete(&s->le);
    c->span_link_sequence_high_water=search_seq;c->span_link_sequence_valid=1;
    span_link_record_sequence(s,c);
    int action_ok=correction_action_only(a,mark);
    if(atok_adapter_window_actions_truncate(a,mark)<0)action_ok=0;
    a->window_action_origin=old_origin;
    if(s->output_sequence_overflow||s->output_sequence!=output_before) {
        host_correction_clear(c);
        return HOST_SPAN_LINK_OUTPUT_SEEN;
    }
    selected_path=correction_resolve(a,source);
    int ok=action_ok&&correction_input_equal(s,c)&&selected_path>=0&&
        a->electronic_selected==selected_path&&
        correction_same(&a->electronic_paths[selected_path],source)&&
        a->electronic_metadata_revision>metadata&&a->electronic_body_revision>body&&
        correction_same(&a->electronic_heading,&(atok_text){
            word->text.utf_chars,(size_t)word->char_length})&&
        correction_body_valid(&a->electronic_body);
    if(!ok){span_link_hop_clear(c);return HOST_SPAN_LINK_SEARCH_FAILED;}
    if(span_link_hop_record(s,c,c->link_hop.valid?c->link_hop.depth+1u:1u)<0)
        return HOST_SPAN_LINK_SEARCH_FAILED;
    return HOST_SPAN_LINK_EXACT;
}
static int span_link_prefix_restore_ok(const host_correction_capture *c,const atok_adapter *a)
{
    const atok_text *cur=&a->electronic_lookup_prefix;
    if(c->capture_class==1)
        return cur->length==c->original_prefix.length&&
            (!cur->length||(cur->data&&c->original_prefix.data&&
             !memcmp(cur->data,c->original_prefix.data,
                     cur->length*sizeof(UTFCHAR))));
    if(cur->length==c->original_prefix.length&&
       (!cur->length||(cur->data&&c->original_prefix.data&&
        !memcmp(cur->data,c->original_prefix.data,cur->length*sizeof(UTFCHAR)))))return 1;
    if(c->original_prefix.length||!cur->length||!cur->data)return 0;
    size_t span=0;
    while(span<c->feedback_count&&c->feedback[span]==1u)++span;
    if(!span||cur->length>span||cur->length>c->preedit.length||
       !correction_utf16_valid(cur->data,cur->length))return 0;
    if(cur->length<c->preedit.length&&
       c->preedit.data[cur->length-1]>=0xd800&&c->preedit.data[cur->length-1]<=0xdbff&&
       c->preedit.data[cur->length]>=0xdc00&&c->preedit.data[cur->length]<=0xdfff)return 0;
    return !memcmp(cur->data,c->preedit.data,cur->length*sizeof(UTFCHAR));
}
static int span_link_provider_set_equal(const host_session *s,
                                        const host_correction_capture *c)
{
    const atok_adapter *a=&s->ui;
    if(a->electronic_count<1||a->electronic_count>HOST_CORRECTION_MAX_DICTS)
        return 0;
    int count=0;
    for(int i=0;i<a->electronic_count;i++) {
        if(!a->electronic_raw_enabled[i])continue;
        const atok_text *p=&a->electronic_paths[i];
        if(!p->data||!p->length)return 0;
        for(int j=0;j<i;j++)
            if(a->electronic_raw_enabled[j]&&correction_same(p,&a->electronic_paths[j]))
                return 0;
        int found=0;
        for(int j=0;j<c->allowed_count;j++)
            if(correction_same(p,&c->allowed_paths[j]))found++;
        if(found!=1)return 0;
        count++;
    }
    return count==c->allowed_count;
}
static host_span_link_result span_link_ordered_prepare(host_session *s,
        host_correction_capture *c,uint32_t seq)
{
    atok_adapter *a=&s->ui;
    size_t mark=atok_adapter_window_action_mark(a);
    unsigned old_origin=a->window_action_origin;
    uint64_t before=s->output_sequence;
    a->window_action_origin=3;
    int values[6]={6,0,(int)0x81001001u,(int)seq,17,0};
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.BasicAux",1,6,values,0,NULL};
    IMInputEvent event={0};event.aux.type=IM_EventAuxSet;event.aux.aux=&aux;
    methods->if_SendEvent(&s->le,&event);
    callbacks.iml_delete(&s->le);
    c->span_link_sequence_high_water=seq;c->span_link_sequence_valid=1;
    span_link_record_sequence(s,c);
    if(s->output_sequence_overflow||s->output_sequence!=before) {
        (void)atok_adapter_window_actions_truncate(a,mark);
        a->window_action_origin=old_origin;
        host_correction_clear(c);
        return HOST_SPAN_LINK_OUTPUT_SEEN;
    }
    int ok=correction_action_only(a,mark)&&correction_input_equal(s,c);
    if(atok_adapter_window_actions_truncate(a,mark)<0)ok=0;
    a->window_action_origin=old_origin;
    if(!ok) {
        host_correction_clear(c);
        return HOST_SPAN_LINK_ERROR;
    }
    int target=correction_resolve(a,&c->original_path);
    if(target<0||!a->electronic_raw_enabled[target]) {
        host_correction_clear(c);
        return HOST_SPAN_LINK_RESTORE_FAILED;
    }
    return HOST_SPAN_LINK_EXACT;
}
host_span_link_result host_span_link_restore_root_ordered(host_session *s,
        host_correction_capture *c,uint32_t seq,int output_seen)
{
    if(output_seen)return HOST_SPAN_LINK_OUTPUT_SEEN;
    /* A link lookup intentionally changes the displayed dictionary cache and
     * may filter the raw-enabled set.  Validate the captured input identity
     * here, but do not require the root display hash/body to still be current. */
     if(!s||!c||!c->active||!c->session_id||s->id!=c->session_id||
        host_find(s->id)!=s||!c->original_path.data||!c->original_path.length||
         !c->preedit.data||!c->preedit.length||
         (c->capture_class==0&&c->preedit.length<2)||
         (c->capture_class!=0&&c->capture_class!=1)||!c->feedback||
        c->feedback_count!=c->preedit.length||c->allowed_count<1||
        c->allowed_count>HOST_CORRECTION_MAX_DICTS||
        !span_link_capture_incarnation_valid(s,c)||
       !correction_input_equal(s,c)||!span_link_sequence_available(c,seq,3u)||
       s->ui.visible||s->ui.total||s->ui.ordinal||s->ui.page_count||
       s->ui.page_ordinal||s->ui.page_start||
       !correction_body_valid(&c->original_heading)||
       !correction_body_valid(&c->original_body)||
       (c->original_prefix.length&&
        !correction_body_valid(&c->original_prefix)))
        return HOST_SPAN_LINK_ERROR;
    atok_adapter *a=&s->ui;
    int root_allowed=0;
    size_t reverse_span=0;
    while(reverse_span<c->feedback_count&&c->feedback[reverse_span]==1u)
        reverse_span++;
     if(c->capture_class==1) {
         if(reverse_span!=c->feedback_count||
            (c->original_prefix.length&&
             (c->original_prefix.length>c->preedit.length||
              memcmp(c->original_prefix.data,c->preedit.data,
                     c->original_prefix.length*sizeof(UTFCHAR))))||
            (!c->original_prefix.length&&
             (!c->original_heading.length||
              c->original_heading.length>c->preedit.length||
              memcmp(c->original_heading.data,c->preedit.data,
                     c->original_heading.length*sizeof(UTFCHAR)))))
             return HOST_SPAN_LINK_ERROR;
     } else {
         if(!reverse_span||reverse_span==c->feedback_count||
            (reverse_span<c->preedit.length&&
             c->preedit.data[reverse_span-1]>=0xd800&&
             c->preedit.data[reverse_span-1]<=0xdbff&&
             c->preedit.data[reverse_span]>=0xdc00&&
             c->preedit.data[reverse_span]<=0xdfff))return HOST_SPAN_LINK_ERROR;
         for(size_t i=reverse_span;i<c->feedback_count;i++)
             if(c->feedback[i]!=2u)return HOST_SPAN_LINK_ERROR;
         if((c->original_prefix.length&&
             (c->original_prefix.length>reverse_span||
              memcmp(c->original_prefix.data,c->preedit.data,
                     c->original_prefix.length*sizeof(UTFCHAR))))||
            (!c->original_prefix.length&&
             (!c->original_heading.length||c->original_heading.length>reverse_span||
              memcmp(c->original_heading.data,c->preedit.data,
                     c->original_heading.length*sizeof(UTFCHAR)))))
             return HOST_SPAN_LINK_ERROR;
     }
    for(int i=0;i<c->allowed_count;i++)
        if(!c->allowed_paths[i].data||!c->allowed_paths[i].length||
           !correction_utf16_valid(c->allowed_paths[i].data,c->allowed_paths[i].length))
            return HOST_SPAN_LINK_ERROR;
        else if(correction_same(&c->allowed_paths[i],&c->original_path))root_allowed=1;
    if(!root_allowed||a->electronic_count<1||
       a->electronic_count>HOST_CORRECTION_MAX_DICTS||
       a->electronic_selected<0||a->electronic_selected>=a->electronic_count)
        return HOST_SPAN_LINK_ERROR;
    const atok_text *selected_path=&a->electronic_paths[a->electronic_selected];
    int selected_allowed=0;
    for(int i=0;i<c->allowed_count;i++)
        if(correction_same(selected_path,&c->allowed_paths[i]))selected_allowed=1;
    if(!selected_allowed)return HOST_SPAN_LINK_ERROR;
    for(int i=0;i<a->electronic_count;i++)if(a->electronic_raw_enabled[i]) {
        const atok_text *provider=&a->electronic_paths[i];
        if(!provider->data||!provider->length||
           !correction_utf16_valid(provider->data,provider->length))
            return HOST_SPAN_LINK_ERROR;
        for(int j=0;j<i;j++)
            if(a->electronic_raw_enabled[j]&&
               correction_same(provider,&a->electronic_paths[j]))
                return HOST_SPAN_LINK_ERROR;
        /* An unselected provider can be temporarily re-enabled by the LE
         * while a link lookup is being unwound.  It is not trusted as an
         * allowed provider here; the exact captured set is required again
         * after ordered restore below. */
    }
    int target=-1;
    for(int i=0;i<a->electronic_count&&i<HOST_CORRECTION_MAX_DICTS;i++)
        if(correction_same(&a->electronic_paths[i],&c->original_path)) {
            if(target>=0)return HOST_SPAN_LINK_ERROR;
            target=i;
        }
    if(target<0)return HOST_SPAN_LINK_ERROR;
    if(!a->electronic_raw_enabled[target]&&a->electronic_selected==target)
        return HOST_SPAN_LINK_ERROR;
    if(s->output_sequence_overflow) {
        host_correction_clear(c);
        return HOST_SPAN_LINK_OUTPUT_SEEN;
    }
    if(!a->electronic_raw_enabled[target]&&a->electronic_selected!=target) {
        host_span_link_result r=span_link_ordered_prepare(s,c,seq);
        if(r!=HOST_SPAN_LINK_EXACT)return r;
        target=correction_resolve(a,&c->original_path);
        if(target<0)return HOST_SPAN_LINK_RESTORE_FAILED;
    }
    int selected=(a->electronic_selected==target&&
                  correction_same(&a->electronic_paths[target],&c->original_path));
    if(!selected) {
        size_t mark=atok_adapter_window_action_mark(a);
        unsigned old_origin=a->window_action_origin;
        uint64_t before=s->output_sequence;
        a->window_action_origin=3;
        int v[5]={5,1,(int)0x8c000002u,(int)(seq+1u),target};
        IMText path={.encoding=UTF16_CODESET,
                     .char_length=(int)c->original_path.length};
        path.text.utf_chars=c->original_path.data;
        IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.BasicAux",1,5,v,1,&path};
        IMInputEvent event={0};event.aux.type=IM_EventAux;event.aux.aux=&aux;
        methods->if_SendEvent(&s->le,&event);
        callbacks.iml_delete(&s->le);
        c->span_link_sequence_high_water=seq+1u;c->span_link_sequence_valid=1;
        span_link_record_sequence(s,c);
        if(s->output_sequence_overflow||s->output_sequence!=before) {
            (void)atok_adapter_window_actions_truncate(a,mark);
            a->window_action_origin=old_origin;
            host_correction_clear(c);
            return HOST_SPAN_LINK_OUTPUT_SEEN;
        }
        int ok=correction_action_only(a,mark)&&correction_input_equal(s,c);
        if(atok_adapter_window_actions_truncate(a,mark)<0)ok=0;
        a->window_action_origin=old_origin;
        target=correction_resolve(a,&c->original_path);
        if(!ok) {
            host_correction_clear(c);
            return HOST_SPAN_LINK_ERROR;
        }
        if(target<0||a->electronic_selected!=target||
           !a->electronic_raw_enabled[target]) {
            host_correction_clear(c);
            return HOST_SPAN_LINK_RESTORE_FAILED;
        }
    }
    host_span_link_result r=span_link_ordered_prepare(s,c,seq+2u);
    if(r!=HOST_SPAN_LINK_EXACT)return r;
    target=correction_resolve(a,&c->original_path);
     if(!span_link_provider_set_equal(s,c)||target<0||
        a->electronic_selected!=target||!a->electronic_raw_enabled[target]||
        !correction_input_equal(s,c)||
        a->electronic_metadata_revision<c->metadata_revision||
        a->electronic_body_revision<c->body_revision||
        (c->capture_class==1&&
         (a->electronic_metadata_revision<=c->metadata_revision||
          a->electronic_body_revision<=c->body_revision))||
        s->output_sequence_overflow||s->output_sequence!=c->capture_output_sequence||
        correction_display_hash(a)!=c->display_hash||
       !correction_same(&a->electronic_heading,&c->original_heading)||
       !correction_same(&a->electronic_body,&c->original_body)||
       !span_link_prefix_restore_ok(c,a)) {
        host_correction_clear(c);
        return HOST_SPAN_LINK_RESTORE_FAILED;
    }
     int normalized=c->capture_class==0&&!c->original_prefix.length&&
         a->electronic_lookup_prefix.length;
    span_link_record_verified_restore(s,c);
    host_correction_clear(c);
    return normalized?HOST_SPAN_LINK_NORMALIZED:HOST_SPAN_LINK_EXACT;
}
host_span_link_result host_span_link_restore_root(host_session *s,host_correction_capture *c,
                                                   uint32_t seq,int output_seen)
{
    if(output_seen)return HOST_SPAN_LINK_OUTPUT_SEEN;
    if(!span_link_capture_ready_internal(s,c,seq,1,0)||
       !span_link_sequence_available(c,seq,1u))
        return HOST_SPAN_LINK_ERROR;
    atok_adapter *a=&s->ui;
    int target=correction_resolve(a,&c->original_path);
    if(target<0)return HOST_SPAN_LINK_ERROR;
    uint64_t output_before=s->output_sequence;
    if(s->output_sequence_overflow) {
        host_correction_clear(c);
        return HOST_SPAN_LINK_OUTPUT_SEEN;
    }
    size_t mark=atok_adapter_window_action_mark(a);
    unsigned old_origin=a->window_action_origin;
    a->window_action_origin=3;
    int selected=0;
    if(a->electronic_selected!=target) {
        int select_values[5]={5,1,(int)0x8c000002u,(int)seq,target};
        IMText path={.encoding=UTF16_CODESET,.char_length=(int)c->original_path.length};
        path.text.utf_chars=c->original_path.data;
        IMAuxDrawCallbackStruct select_aux={"jp.co.justsystem.atokx3.BasicAux",1,5,
                                             select_values,1,&path};
        IMInputEvent select_event={0};
        select_event.aux.type=IM_EventAuxSet;select_event.aux.aux=&select_aux;
        methods->if_SendEvent(&s->le,&select_event);
        callbacks.iml_delete(&s->le);
        c->span_link_sequence_high_water=seq;c->span_link_sequence_valid=1;
        span_link_record_sequence(s,c);
        if(s->output_sequence_overflow||s->output_sequence!=output_before) {
            (void)atok_adapter_window_actions_truncate(a,mark);
            a->window_action_origin=old_origin;
            host_correction_clear(c);
            return HOST_SPAN_LINK_OUTPUT_SEEN;
        }
        selected=correction_action_only(a,mark)&&span_link_capture_ready(s,c,seq)&&
            a->electronic_selected>=0&&a->electronic_selected<a->electronic_count&&
            a->electronic_raw_enabled[a->electronic_selected]&&
            correction_same(&a->electronic_paths[a->electronic_selected],&c->original_path);
    } else selected=1;
    int prepared=0;
    if(selected) {
        int prepare_values[6]={6,0,(int)0x81001001u,(int)(seq+1u),17,0};
        IMAuxDrawCallbackStruct prepare_aux={"jp.co.justsystem.atokx3.BasicAux",1,6,
                                              prepare_values,0,NULL};
        IMInputEvent prepare_event={0};
        prepare_event.aux.type=IM_EventAuxSet;prepare_event.aux.aux=&prepare_aux;
        methods->if_SendEvent(&s->le,&prepare_event);
        callbacks.iml_delete(&s->le);
        c->span_link_sequence_high_water=seq+1u;c->span_link_sequence_valid=1;
        span_link_record_sequence(s,c);
        if(s->output_sequence_overflow||s->output_sequence!=output_before) {
            (void)atok_adapter_window_actions_truncate(a,mark);
            a->window_action_origin=old_origin;
            host_correction_clear(c);
            return HOST_SPAN_LINK_OUTPUT_SEEN;
        }
    prepared=correction_action_only(a,mark)&&span_link_capture_ready(s,c,seq)&&
        a->electronic_selected>=0&&a->electronic_selected<a->electronic_count&&
        a->electronic_raw_enabled[a->electronic_selected]&&
        correction_same(&a->electronic_paths[a->electronic_selected],&c->original_path)&&
        (c->capture_class==0||
         (a->electronic_metadata_revision>c->metadata_revision&&
          a->electronic_body_revision>c->body_revision))&&
        correction_same(&a->electronic_heading,&c->original_heading)&&
            correction_same(&a->electronic_body,&c->original_body)&&
            span_link_prefix_restore_ok(c,a);
    }
    if(atok_adapter_window_actions_truncate(a,mark)<0)prepared=0;
    a->window_action_origin=old_origin;
    if(!prepared) {
        host_correction_clear(c);
        return HOST_SPAN_LINK_RESTORE_FAILED;
    }
    int normalized=c->capture_class==0&&!c->original_prefix.length&&
        a->electronic_lookup_prefix.length;
    span_link_record_verified_restore(s,c);
    host_correction_clear(c);
    return normalized?HOST_SPAN_LINK_NORMALIZED:HOST_SPAN_LINK_EXACT;
}
void host_correction_abort(host_session *s,host_correction_capture *c)
{ (void)s; host_correction_clear(c); }

static void fatal(const char *message)
{ fprintf(stderr,"LE host: %s\n",message); _Exit(9); }
static host_session *by_le(iml_session le)
{
    for (int i=0;i<HOST_SESSIONS;++i)
        if (sessions[i].id && &sessions[i].le==le) return &sessions[i];
    fatal("callback for unknown session"); return NULL;
}
iml_inst *iml_execute_iml_wrapper(iml_session_t *le, iml_inst **head)
{
    host_session *s=by_le(le);
    for (iml_inst *p=*head;p;p=p->next) {
        const int result_required=(p->opcode & IMM_CB_RESULT_REQUIRED)!=0;
        unsigned op=p->opcode & ~IMM_CB_RESULT_REQUIRED;
        void *operand=&p->operand;
        int handled=atok_adapter_instruction(&s->ui,op,operand);
        if (handled<0 || (result_required && handled==0)) {
            /* Keep crash diagnostics useful without logging candidate text,
             * dictionary names, paths, or any string payload from the LE. */
            if (op==IMM_AUX_DRAW_2 && operand) {
                const IMAuxDrawCallbackStruct *aux=operand;
                const int *values=aux->integer_values;
                const unsigned command=values && aux->count_integer_values>=3 ? (unsigned)values[2] : 0;
                const int declared_ints=values && aux->count_integer_values>=1 ? values[0] : -1;
                const int declared_strings=values && aux->count_integer_values>=2 ? values[1] : -1;
                const char *name_class=!aux->aux_name ? "null" :
                    strcmp(aux->aux_name,"jp.co.justsystem.atokx3.BasicAux")==0 ? "basic" : "other";
                fprintf(stderr,"LE host: adapter rejected AUX_DRAW opcode=%u aux=%s ints=%d strings=%d command=%08x declared_ints=%d declared_strings=%d\n",
                        op,name_class,aux->count_integer_values,aux->count_string_values,command,
                        declared_ints,declared_strings);
            } else {
                fprintf(stderr,"LE host: adapter rejected callback opcode=%u\n",op);
            }
            fatal("unsupported or invalid adapter instruction");
        }
        if (op==IMM_LOOKUP_START) {
            IMLookupStartCallbackStruct *start=operand;
            start->whoIsMaster=IMIsMaster;
            start->CBPreference=start->IMPreference;
        }
        /* Other IML handling remains the supplied reference implementation.
         * No internal ATOK functions or diagnostic interposition are used. */
    }
    return NULL;
}
char *secure_pathname(char *path) { return path; }
static int add_listener(iml_session s,char *name,void *listener,void *value)
{ (void)s; (void)name; (void)listener; (void)value; return 0; }
static int delete_listener(iml_session s,int id) { (void)s; return id; }
static void *get_value(iml_session s,char *name,void *value)
{ (void)s; (void)name; (void)value; return NULL; }
static void set_value(iml_session s,char *name,void *value)
{ (void)s; (void)name; (void)value; }
static IMText *new_cache(int length)
{
    IMText *text=calloc(1,sizeof(*text));
    if (!text) fatal("cache allocation");
    text->encoding=UTF16_CODESET;
    text->text.utf_chars=calloc(length,sizeof(UTFCHAR));
    text->feedback=calloc(length,sizeof(IMFeedbackList));
    if (!text->text.utf_chars || !text->feedback) fatal("cache allocation");
    for (int i=0;i<length;++i) {
        text->feedback[i].feedbacks=calloc(DEFAULTFeedbackSize,sizeof(IMFeedback));
        if (!text->feedback[i].feedbacks) fatal("cache allocation");
    }
    return text;
}
static void free_cache(IMText *text, int length)
{
    if (!text) return;
    if (text->feedback) {
        for (int i=0;i<length;++i) free(text->feedback[i].feedbacks);
        free(text->feedback);
    }
    free(text->text.utf_chars);
    free(text);
}
host_session *host_find(uint32_t id)
{
    if (!id) return NULL;
    for (int i=0;i<HOST_SESSIONS;++i) if (sessions[i].id==id) return &sessions[i];
    return NULL;
}
host_session *host_slot(int index)
{ return index>=0 && index<HOST_SESSIONS && sessions[index].id ? &sessions[index] : NULL; }
static void link_sessions(void)
{
    desktop.session_list=NULL; desktop.session_count=0;
    for (int i=HOST_SESSIONS-1;i>=0;--i) if (sessions[i].id) {
        sessions[i].le.next=desktop.session_list;
        desktop.session_list=&sessions[i].le;
        ++desktop.session_count;
    }
}
int host_open(const char *path,atok_output_fn fn)
{
    const char *user_name=host_account_name();
    if (!user_name) { fputs("LE host: cannot resolve worker account\n",stderr); return -1; }
    output=fn;
    void *module=dlopen(path,RTLD_LAZY);
    if (!module) { fprintf(stderr,"dlopen: %s\n",dlerror()); return -1; }
    void (*info)(IMArgList,int)=dlsym(module,"if_GetIfInfo");
    if (!info) return -1;
    IMArg args[]={{IF_VERSION,NULL},{IF_METHOD_TABLE,NULL},{IF_LE_NAME,NULL},
        {IF_SUPPORTED_LOCALES,NULL},{IF_SUPPORTED_OBJECTS,NULL}};
    info(args,5);
    if (!args[0].value || strcmp(args[0].value,"1.2") || !args[1].value) return -1;
    methods=(if_methods_t *)args[1].value;
    callbacks=_iml_methods; wrappers=_iml_methods_wrapper;
    callbacks.iml_add_listener=add_listener; callbacks.iml_delete_listener=delete_listener;
    callbacks.iml_getvalue=get_value; callbacks.iml_setvalue=set_value;
    interface=(iml_if_t){0};
    interface.if_name="atokx3"; interface.if_version=args[0].value;
    interface.locale="ja_JP.UTF-8"; interface.ifpath_name="/usr/lib/iiim/le/atokx3";
    interface.m=&callbacks; interface.m_wrapper=&wrappers; interface.ifm=methods;
    interface.lename=(IMLEName *)args[2].value;
    interface.locale_list=(IMLocale *)args[3].value;
    interface.object_list=(IMObjectDescriptorStruct *)args[4].value;
    interface.dl_module=module;
    interface.nsc_get_function=host_file_function;
    if (!methods->if_OpenIF(&interface)) return -1;
    opened=1;
    desktop=(iml_desktop_t){0}; desktop.If=&interface;
    desktop.user_name=(char *)user_name; desktop.host_name="localhost";
    desktop.display_id="ipc"; desktop.client_group="connector";
    interface.desktop_list=&desktop; interface.desktop_count=1;
    IMArg user[]={{UI_USER_NAME,(char *)user_name},{UI_HOST_NAME,"localhost"},
        {UI_DISPLAY_ID,"ipc"},{UI_PROTOCOL_TYPE,UI_PROTOCOL_TYPE_IIIMP},
        {UI_CLIENT_TYPE,UI_CLIENT_TYPE_UNKNOWN},{UI_OS_NAME,"Linux"},
        {UI_OS_ARCH,"i386"},{UI_OS_VERSION,"prototype"},{UI_CLIENT_GROUP,"connector"}};
    desktop_open=methods->if_OpenDesktop(&desktop,user,9);
    return desktop_open ? 0 : -1;
}
int host_create(uint32_t id)
{
    if (!id || host_find(id)) return -1;
    host_session *s=NULL;
    for (int i=0;i<HOST_SESSIONS;++i) if (!sessions[i].id) { s=&sessions[i]; break; }
    if (!s) return -1;
    *s=(host_session){.id=id};
    atok_adapter_init(&s->ui,host_output_observed,s);
    s->le.If=&interface; s->le.desktop=&desktop;
    IMArg locale={SC_CLIENT_LOCALE,"ja_JP.UTF-8"};
    if (!methods->if_CreateSC(&s->le,&locale,1)) {
        atok_adapter_destroy(&s->ui); *s=(host_session){0}; return -1;
    }
    link_sessions();
    s->le.status_cache.text=new_cache(DEFAULTStatusCacheSize);
    s->le.PreEditTextInfo.text=new_cache(DEFAULTPreEditTextBufferSize);
    s->le.PreEditTextBufferSize=DEFAULTPreEditTextBufferSize;
    s->le.PreEditAttrBufferSize=DEFAULTPreEditAttrBufferSize;
    return 0;
}
int host_focus(uint32_t id,int focused)
{
    host_session *s=host_find(id);
    if (!s) return -1;
    if (!focused) {
        host_span_link_invalidate(s);
        if (s->ui.focused) {
            atok_adapter_focus(&s->ui,0); methods->if_UnsetSCFocus(&s->le);
        }
    } else {
        if (s->ui.focused) return 0;
        for (int i=0;i<HOST_SESSIONS;++i) if (sessions[i].id && sessions[i].ui.focused)
            host_focus(sessions[i].id,0);
        atok_adapter_focus(&s->ui,1); methods->if_SetSCFocus(&s->le);
        if (!s->triggered) {
            IMArg trigger={SC_TRIGGER_ON_NOTIFY,NULL};
            if (!methods->if_SetSCValues(&s->le,&trigger,1)) fatal("TriggerOn failed");
            s->triggered=1;
        }
        atok_request r; atok_adapter_identity(&r);
        methods->if_SendEvent(&s->le,&r.event);
    }
    callbacks.iml_delete(&s->le);
    return 0;
}
int host_key(uint32_t id,int code,int character,int modifiers)
{
    host_session *s=host_find(id);
    if (!s || !s->ui.focused) return -1;
    host_span_link_invalidate(s);
    IMKeyEventStruct key={code,character,modifiers,0};
    IMInputEvent event={0}; event.keylist.type=IM_EventKeyList;
    event.keylist.n_key=1; event.keylist.keylist=&key;
    methods->if_SendEvent(&s->le,&event); callbacks.iml_delete(&s->le);
    return 0;
}
int host_lookup(uint32_t id,int action,int ordinal)
{
    host_session *s=host_find(id); atok_request r;
    if (!s) return -1;
    host_span_link_invalidate(s);
    if (atok_adapter_lookup(&s->ui,action,ordinal,&r)<0) return -1;
    methods->if_SendEvent(&s->le,&r.event); callbacks.iml_delete(&s->le);
    return 0;
}
int host_ensure_detail(uint32_t id,uint32_t ordinal)
{
    static unsigned sequence=0;
    host_session *s=host_find(id);
    int values[6]={6,0,(int)0x81001001u,0,0x0e,0};
    int page0=ordinal==0 && current_span_scope_id==id && s && s->ui.focused && !s->ui.visible &&
        s->ui.preedit.length && !s->ui.total && !s->ui.ordinal && !s->ui.page_count &&
        !s->ui.page_ordinal && !s->ui.page_start && current_span_feedback_valid(s);
    if (!s || !s->ui.focused || (!s->ui.visible && !s->ui.preedit.length) || (!page0 && !s->ui.page_count) ||
        (!page0 && (s->ui.page_count<1 || s->ui.page_count>9 || s->ui.total<1 ||
        s->ui.page_ordinal<1 || s->ui.page_ordinal>s->ui.page_count ||
        s->ui.page_start<0 || s->ui.page_start>s->ui.total ||
        s->ui.page_count>s->ui.total-s->ui.page_start ||
        ordinal<1 || ordinal>65535 || s->ui.ordinal!=(int)ordinal ||
        (int)ordinal>s->ui.total || s->ui.page_start+s->ui.page_ordinal!=(int)ordinal)))
        return -1;
    if (!++sequence) sequence=1;
    values[3]=(int)sequence;
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.BasicAux",1,6,values,0,NULL};
    IMInputEvent event={0};
    event.aux.type=IM_EventAuxSet; event.aux.aux=&aux;
    methods->if_SendEvent(&s->le,&event);
    callbacks.iml_delete(&s->le);
    return 0;
}
void host_current_span_scope(uint32_t id,int active)
{
    current_span_scope_id=active?id:0;
}
void host_current_span_resource_scope(uint32_t id,const IMText *path,int active)
{
    free(current_span_resource_path);current_span_resource_path=NULL;
    current_span_resource_path_length=0;current_span_resource_scope_id=0;
    if(!active||!id)return;
    current_span_resource_scope_id=id;
    if(!path||path->encoding!=UTF16_CODESET||path->char_length<1||!path->text.utf_chars)return;
    current_span_resource_path=malloc((size_t)path->char_length*sizeof(UTFCHAR));
    if(!current_span_resource_path)return;
    memcpy(current_span_resource_path,path->text.utf_chars,
           (size_t)path->char_length*sizeof(UTFCHAR));
    current_span_resource_path_length=(size_t)path->char_length;
}
static int basic_dictionary_session(uint32_t id,uint32_t ordinal,host_session **out,int allow_hidden_conversion)
{
    host_session *s=host_find(id);
    int correction_scope=current_span_resource_scope_id==id&&current_span_scope_id==id;
    int page0=ordinal==0 && current_span_scope_id==id && s && s->ui.focused && !s->ui.visible &&
        s->ui.preedit.length && !s->ui.total && !s->ui.ordinal && !s->ui.page_count &&
        !s->ui.page_ordinal && !s->ui.page_start &&
        (current_span_feedback_valid(s)||(correction_scope&&current_span_cache_feedback_valid(s)));
    if(page0 && allow_hidden_conversion) { *out=s; return 0; }
    if (!s || !s->ui.focused || (!s->ui.visible && !(allow_hidden_conversion && s->ui.preedit.length)) || s->ui.page_count<1 ||
        s->ui.page_count>9 || s->ui.total<1 || s->ui.page_ordinal<1 ||
        s->ui.page_ordinal>s->ui.page_count || s->ui.page_start<0 ||
        s->ui.page_start>s->ui.total || s->ui.page_count>s->ui.total-s->ui.page_start ||
        ordinal<1 || ordinal>65535 || s->ui.ordinal!=(int)ordinal ||
        (int)ordinal>s->ui.total || s->ui.page_start+s->ui.page_ordinal!=(int)ordinal)
        return -1;
    *out=s; return 0;
}
static int basic_dictionary_event(host_session *s, IMAuxDrawCallbackStruct *aux)
{
    IMInputEvent event={0};
    event.aux.type=IM_EventAuxSet; event.aux.aux=aux;
    methods->if_SendEvent(&s->le,&event);
    callbacks.iml_delete(&s->le);
    return 0;
}
int host_basic_dictionary_prepare(uint32_t id,uint32_t ordinal,uint32_t sequence)
{
    host_session *s;
    if (!sequence || basic_dictionary_session(id,ordinal,&s,1)<0) return -1;
    int values[6]={6,0,(int)0x81001001u,(int)sequence,17,0};
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.BasicAux",1,6,values,0,NULL};
    return basic_dictionary_event(s,&aux);
}
int host_basic_dictionary_select(uint32_t id,uint32_t ordinal,uint32_t sequence,
                                 int dictionary_index,IMText *path)
{
    host_session *s;
    if (!sequence || dictionary_index<0 || !path || path->encoding!=UTF16_CODESET ||
        path->char_length<=0 || !path->text.utf_chars ||
        basic_dictionary_session(id,ordinal,&s,1)<0) return -1;
    int values[5]={5,1,0x8c000002,(int)sequence,dictionary_index};
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.BasicAux",1,5,values,1,path};
    return basic_dictionary_event(s,&aux);
}
int host_basic_dictionary_availability(uint32_t id,uint32_t ordinal,uint32_t sequence,
                                       IMAuxDrawCallbackStruct **reply)
{
    host_session *s;
    if (!sequence || !reply || basic_dictionary_session(id,ordinal,&s,0)<0) return -1;
    int values[5]={5,0,(int)0x81201002u,(int)sequence,-1};
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.BasicAux",1,5,values,0,NULL};
    IMInputEvent event={0};
    event.auxget.type=IM_EventAuxGet; event.auxget.fromaux=&aux; event.auxget.toaux=NULL;
    methods->if_SendEvent(&s->le,&event);
    *reply=event.auxget.toaux;
    return 0;
}
int host_basic_dictionary_search(uint32_t id,uint32_t ordinal,uint32_t sequence,IMText *word)
{
    host_session *s;
    if (!sequence || !word || word->encoding!=UTF16_CODESET ||
        word->char_length<1 || word->char_length>256 || !word->text.utf_chars ||
        basic_dictionary_session(id,ordinal,&s,0)<0) return -1;
    for (unsigned i=0;i<word->char_length;++i) {
        UTFCHAR c=word->text.utf_chars[i];
        if (!c || (c>=0xdc00 && c<=0xdfff)) return -1;
        if (c>=0xd800 && c<=0xdbff) {
            if (++i>=word->char_length || word->text.utf_chars[i]<0xdc00 ||
                word->text.utf_chars[i]>0xdfff) return -1;
        }
    }
    /* Exactly the observed native shape: [5,1,0x8c000003,seq,type=2] plus the
       href word verbatim. No caller-controlled AUX index/event/string. */
    int values[5]={5,1,0x8c000003,(int)sequence,2};
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.BasicAux",1,5,values,1,word};
    return basic_dictionary_event(s,&aux);
}
int host_aux_get(uint32_t id,int index,int integer_count,const int *integers,
                 int string_count,IMText *strings,IMAuxDrawCallbackStruct **reply)
{
    host_session *s=host_find(id);
    if (!s || (index!=1 && index!=4 && index!=5) || integer_count<1 || integer_count>4096 ||
        string_count<0 || string_count>4096 || !integers ||
        (string_count && !strings) || !reply) return -1;
    if (index==1) {
        host_session *authorized=NULL;
        /* Authorize against the current candidate, not the first candidate.
           basic_dictionary_session() still enforces focus and candidate/page integrity; hidden
           conversion is accepted here only for the worker's fixed resource-fetch path. */
        int correction_scope=current_span_resource_scope_id==id&&current_span_scope_id==id;
        if(current_span_resource_scope_id&&!correction_scope)return -1;
        if (basic_dictionary_session(id,(uint32_t)s->ui.ordinal,&authorized,1)<0 || authorized!=s ||
            integer_count<7 || integers[0]!=integer_count || integers[1]!=string_count ||
            (uint32_t)integers[2]!=0x8c200011u || !integers[3] || integers[4]<1 ||
            integers[4]>(4096-5)/2 || integer_count!=5+2*integers[4] ||
            string_count!=1 || !strings || strings[0].encoding!=UTF16_CODESET ||
             strings[0].char_length<1 || strings[0].char_length>32768 ||
             !strings[0].text.utf_chars) return -1;
        if(correction_scope) {
            int base=0;
            if(s->ui.ordinal!=0||s->ui.electronic_selected<0||
               s->ui.electronic_selected>=s->ui.electronic_count||
               !s->ui.electronic_raw_enabled[s->ui.electronic_selected]||
               s->ui.electronic_paths[s->ui.electronic_selected].length!=current_span_resource_path_length||
               !s->ui.electronic_paths[s->ui.electronic_selected].data||
               memcmp(s->ui.electronic_paths[s->ui.electronic_selected].data,
                      current_span_resource_path,current_span_resource_path_length*sizeof(UTFCHAR))||
               (size_t)strings[0].char_length!=current_span_resource_path_length||
               memcmp(strings[0].text.utf_chars,current_span_resource_path,
                      current_span_resource_path_length*sizeof(UTFCHAR)))return -1;
            for(int i=0;i<integers[4];++i)
                if((uint32_t)integers[5+2*i]==4&&(uint32_t)integers[6+2*i]==0)base=1;
            if(!base)return -1;
        }
        unsigned path_length=(unsigned)strings[0].char_length;
        for (unsigned i=0;i<path_length;++i) {
            UTFCHAR c=strings[0].text.utf_chars[i];
            if (!c || (c>=0xdc00 && c<=0xdfff)) return -1;
            if (c>=0xd800 && c<=0xdbff) {
                if (++i>=path_length || strings[0].text.utf_chars[i]<0xdc00 ||
                    strings[0].text.utf_chars[i]>0xdfff) return -1;
            }
        }
        for (int i=0;i<integers[4];++i) {
            uint32_t type=(uint32_t)integers[5+2*i], key=(uint32_t)integers[6+2*i];
            if ((type==1 && key>255) || (type==2 && (key<1 || key>3)) ||
                (type!=1 && type!=2 && type!=3 && type!=4) || (type==4 && key!=0)) return -1;
        }
    }
    IMAuxDrawCallbackStruct aux={index==5 ? "jp.co.justsystem.atokx3.DicUTAux" :
        index==1 ? "jp.co.justsystem.atokx3.BasicAux" : "jp.co.justsystem.atokx3.PropertyAux",index,
        integer_count,(int *)integers,string_count,strings};
    IMInputEvent event={0};
    event.auxget.type=IM_EventAuxGet; event.auxget.fromaux=&aux; event.auxget.toaux=NULL;
    methods->if_SendEvent(&s->le,&event);
    *reply=event.auxget.toaux;
    return 0;
}
int host_aux_set(uint32_t id,int index,int integer_count,const int *integers,
                 int string_count,IMText *strings)
{
    host_session *s=host_find(id);
    if (!s || index!=5 || integer_count<1 || integer_count>4096 ||
        string_count<0 || string_count>4096 || !integers ||
        (string_count && !strings)) return -1;
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.DicUTAux",index,
        integer_count,(int *)integers,string_count,strings};
    IMInputEvent event={0};
    event.aux.type=IM_EventAuxSet; event.aux.aux=&aux;
    methods->if_SendEvent(&s->le,&event);
    callbacks.iml_delete(&s->le);
    return 0;
}
int host_prediction_select(uint32_t id, uint32_t selection)
{
    if(selection<1||selection>8)return -1;
    static uint32_t sequence;
    if (++sequence==0) ++sequence;
    int values[7]={7,0,(int)0x8a001001u,(int)sequence,0,(int)selection,0};
    host_session *s=host_find(id);
    if(!s)return -1;
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.BasicAux",1,7,values,0,NULL};
    IMInputEvent event={0}; event.aux.type=IM_EventAuxSet;event.aux.aux=&aux;
    methods->if_SendEvent(&s->le,&event); callbacks.iml_delete(&s->le);return 0;
}
void host_aux_get_done(uint32_t id)
{ host_session *s=host_find(id); if (s) callbacks.iml_delete(&s->le); }
int host_destroy(uint32_t id)
{
    host_session *s=host_find(id);
    if (!s) return -1;
    host_span_link_invalidate(s);
    if (s->ui.focused) {
        atok_adapter_focus(&s->ui,0);
        methods->if_UnsetSCFocus(&s->le);
    }
    callbacks.iml_delete(&s->le);
    if (!methods->if_DestroySC(&s->le)) fatal("DestroySC failed");
    callbacks.iml_delete(&s->le); callbacks.iml_delete2(&s->le);
    free_cache(s->le.status_cache.text,DEFAULTStatusCacheSize);
    free_cache(s->le.PreEditTextInfo.text,s->le.PreEditTextBufferSize);
    atok_adapter_destroy(&s->ui); *s=(host_session){0}; link_sessions();
    return 0;
}
void host_close(void)
{
    for (int i=0;i<HOST_SESSIONS;++i) if (sessions[i].id) host_destroy(sessions[i].id);
    if (desktop_open) methods->if_CloseDesktop(&desktop);
    if (opened) methods->if_CloseIF(&interface);
    /* Caller uses _Exit: deferred destructor investigation, not a fix. */
}
