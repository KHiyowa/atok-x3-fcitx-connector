/* Synthetic readonly grouped export: no LE, product data, or user store. */
#define _GNU_SOURCE
#define main grouped_worker_entry
#include "../../src/worker/main.c"
#undef main

/* The settings-refresh fallback can recreate ordinary sessions; these fixtures
 * never dispatch that path, but the linker still needs the host symbols. */
int host_create(uint32_t id){(void)id;return -1;}
int host_destroy(uint32_t id){(void)id;return 0;}
#include <assert.h>

static unsigned char captured[4096];static uint32_t captured_size;
uint32_t wire_u32(const unsigned char *p)
{ return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
void wire_put(unsigned char *p,uint32_t n)
{ p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n; }
int wire_send(int fd,uint32_t type,uint32_t req,uint32_t sid,const void *data,uint32_t n)
{
    (void)fd;assert(type==107&&req==33&&sid==7&&n<=sizeof(captured));
    memcpy(captured,data,n);captured_size=n;return 0;
}
static void expect_text(size_t *offset,const char *value)
{
    size_t n=strlen(value);assert(*offset+4+2*n<=captured_size);
    assert(wire_u32(captured+*offset)==n);*offset+=4;
    for(size_t i=0;i<n;++i) { assert(captured[(*offset)++]==0);assert(captured[(*offset)++]==(unsigned char)value[i]); }
}
int main(void)
{
    host_session s={0};s.id=7;atok_adapter *a=&s.ui;
    UTFCHAR selected[]={'B'},first[]={'A'},last[]={'C'},one[]={'1'},two[]={'2'},three[]={'3'};
    a->focused=1;a->visible=1;a->homonym_visible=1;
    a->total=3;a->ordinal=2;a->page_count=1;a->page_start=1;a->page_ordinal=1;
    a->candidates[0]=(atok_text){selected,1};
    a->homonym_count=3;
    a->homonym_words[0]=(atok_text){first,1};a->homonym_notes[0]=(atok_text){one,1};
    a->homonym_words[1]=(atok_text){selected,1};a->homonym_notes[1]=(atok_text){two,1};
    a->homonym_words[2]=(atok_text){last,1};a->homonym_notes[2]=(atok_text){three,1};
    peer=1;request_id=33;
    assert(detail_group_reply(&s)==0);
    assert(wire_u32(captured)==2&&wire_u32(captured+4)==1&&wire_u32(captured+8)==2);
    size_t offset=12;expect_text(&offset,"B");expect_text(&offset,"");expect_text(&offset,"2");
    assert(wire_u32(captured+offset)==3);offset+=4;
    expect_text(&offset,"A");expect_text(&offset,"1");
    expect_text(&offset,"B");expect_text(&offset,"2");
    expect_text(&offset,"C");expect_text(&offset,"3");assert(offset==captured_size);
    /* Off-page members are retained, but an unrelated selected candidate must
       never expose a stale group. The selected-candidate guard is unchanged. */
    UTFCHAR unrelated[]={'Z'};a->candidates[0]=(atok_text){unrelated,1};assert(detail_group_reply(&s)==0);
    assert(captured_size==28&&wire_u32(captured)==2&&wire_u32(captured+4)==0&&wire_u32(captured+24)==0);
    a->candidates[0]=(atok_text){selected,1};a->focused=0;assert(detail_group_reply(&s)==0&&wire_u32(captured+4)==0);
    a->focused=1;
    /* Legacy selected-only schema 1 remains available to old IPC probes. */
    assert(detail_reply(&s)==0&&wire_u32(captured)==1&&captured_size==28);
    UTFCHAR preedit[]={'p'};a->focused=1;a->visible=0;a->homonym_visible=0;
    a->preedit=(atok_text){preedit,1};a->preedit_feedback=calloc(1,sizeof(*a->preedit_feedback));
    assert(a->preedit_feedback);a->homonym_revision=9;
    s.hidden_detail_ensure_valid=1;s.hidden_detail_ensure_ordinal=2;
    s.hidden_detail_ensure_state_hash=detail_state_hash(a);
    s.hidden_detail_ensure_page_revision=a->page_revision;
    s.hidden_detail_ensure_homonym_revision=8;s.hidden_detail_homonym_fresh=0;
    assert(detail_group_reply(&s)==0&&wire_u32(captured+4)==0);
    s.hidden_detail_homonym_fresh=1;
    assert(detail_group_reply(&s)==0&&wire_u32(captured+4)==1&&wire_u32(captured+8)==2);
    ++a->page_revision;assert(detail_group_reply(&s)==0&&wire_u32(captured+4)==0);--a->page_revision;
    invalidate_hidden_detail_ensure(&s);a->visible=1;a->homonym_visible=1;a->preedit=(atok_text){0};
    a->homonym_notes[2]=(atok_text){NULL,1};captured_size=0;
    assert(detail_group_reply(&s)<0&&captured_size==0);
    UTFCHAR invalid[]={0xd800};
    a->homonym_notes[2]=(atok_text){invalid,1};captured_size=0;
    assert(detail_group_reply(&s)<0&&captured_size==0); // validate unselected entries too
    UTFCHAR *huge=malloc(32768*sizeof(*huge));assert(huge);
    for(size_t i=0;i<32768;++i)huge[i]='x';
    a->candidates[0]=(atok_text){huge,32768};a->homonym_count=9;
    for(int i=0;i<9;++i) {
        a->homonym_words[i]=(atok_text){huge,32768};
        a->homonym_notes[i]=(atok_text){huge,32768};
    }
    captured_size=0;assert(detail_group_reply(&s)<0&&captured_size==0);
    free(huge); // an over-limit aggregate must not write/send a partial frame
    /* Ten entries, and every entry up to the explicit connector bound, are
       exported whole in LE order. */
    UTFCHAR chosen[]={'S'},member[]={'W'},entry_note[]={'N'};
    a->focused=1;a->visible=1;a->homonym_visible=1;
    a->total=1;a->ordinal=1;a->page_count=1;a->page_start=0;a->page_ordinal=1;
    a->candidates[0]=(atok_text){chosen,1};
    for(int count=10;count<=ATOK_HOMONYM_MAX;count=ATOK_HOMONYM_MAX) {
        a->homonym_count=count;a->homonym_suppressed=0;
        for(int i=0;i<count;++i) {
            a->homonym_words[i]=i==0?(atok_text){chosen,1}:(atok_text){member,1};
            a->homonym_notes[i]=(atok_text){entry_note,1};
        }
        captured_size=0;assert(detail_group_reply(&s)==0);
        assert(wire_u32(captured)==2&&wire_u32(captured+4)==1&&wire_u32(captured+8)==1);
        size_t grouped_offset=12;
        expect_text(&grouped_offset,"S");expect_text(&grouped_offset,"");expect_text(&grouped_offset,"N");
        assert(wire_u32(captured+grouped_offset)==(uint32_t)count);grouped_offset+=4;
        for(int i=0;i<count;++i) {
            expect_text(&grouped_offset,i==0?"S":"W");expect_text(&grouped_offset,"N");
        }
        assert(grouped_offset==captured_size);
        if(count==ATOK_HOMONYM_MAX)break;
    }
    /* An over-limit group leaves no exportable body. The worker answers with
       an explicit suppressed reply instead of a stale kind=1 selection. */
    a->homonym_count=0;a->homonym_suppressed=1;a->homonym_suppressed_ordinal=a->ordinal;
    captured_size=0;assert(detail_group_reply(&s)==0);
    assert(wire_u32(captured)==2&&wire_u32(captured+4)==2&&wire_u32(captured+8)==0);
    size_t suppressed_offset=12;
    expect_text(&suppressed_offset,"");expect_text(&suppressed_offset,"");
    expect_text(&suppressed_offset,"");assert(wire_u32(captured+suppressed_offset)==0);
    suppressed_offset+=4;assert(suppressed_offset==captured_size&&captured_size==28);
    /* Suppression is bound to the ordinal at notification time; it must not
       clear or suppress a later candidate merely because the marker survived. */
    a->homonym_suppressed_ordinal=0;
    captured_size=0;assert(detail_group_reply(&s)==0);
    assert(wire_u32(captured)==2&&wire_u32(captured+4)==0&&wire_u32(captured+8)==0);
    return 0;
}
