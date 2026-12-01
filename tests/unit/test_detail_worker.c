/* Synthetic readonly export fixture. No LE calls, profile, or product data. */
#define _GNU_SOURCE
#define main detail_worker_entry
#include "../../src/worker/main.c"
#undef main

/* The settings-refresh fallback can recreate ordinary sessions; these fixtures
 * never dispatch that path, but the linker still needs the host symbols. */
int host_create(uint32_t id){(void)id;return -1;}
int host_destroy(uint32_t id){(void)id;return 0;}
#include <assert.h>

static unsigned char captured[1024];
static uint32_t captured_size;
uint32_t wire_u32(const unsigned char *p)
{ return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
void wire_put(unsigned char *p,uint32_t n)
{ p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n; }
int wire_send(int fd,uint32_t type,uint32_t req,uint32_t sid,const void *data,uint32_t n)
{
    (void)fd; assert(type==107 && req==33 && sid==7 && n<=sizeof(captured));
    memcpy(captured,data,n); captured_size=n; return 0;
}
static void expect_none(host_session *s)
{
    captured_size=0; assert(detail_reply(s)==0);
    assert(captured_size==24);
    assert(wire_u32(captured)==1 && wire_u32(captured+4)==0);
    for(unsigned i=8;i<24;i+=4) assert(wire_u32(captured+i)==0);
}
int main(void)
{
    host_session s={0};s.id=7;
    UTFCHAR word[]={'w'}, note[]={'<','x','>','\n','e'};
    atok_adapter *a=&s.ui;
    a->focused=1;a->visible=1;a->homonym_visible=1;
    a->page_count=1;a->total=2;a->ordinal=2;a->page_ordinal=1;a->page_start=1;
    UTFCHAR *candidate_copy=malloc(sizeof(*candidate_copy));assert(candidate_copy);
    *candidate_copy=word[0];a->candidates[0]=(atok_text){candidate_copy,1};
    a->homonym_count=1;a->homonym_words[0]=(atok_text){word,1};
    a->homonym_notes[0]=(atok_text){note,5};
    peer=1;request_id=33;
    assert(detail_reply(&s)==0);
    assert(captured_size==36);
    assert(wire_u32(captured)==1 && wire_u32(captured+4)==1 && wire_u32(captured+8)==2);
    assert(wire_u32(captured+12)==1 && captured[17]=='w');
    assert(wire_u32(captured+18)==0 && wire_u32(captured+22)==5);
    assert(captured[27]=='<' && captured[35]=='e');
    /* A page replacement keeps the visible homonym cache available for an
     * exact matching word when paging back; unrelated words still export none. */
    UTFCHAR other_page_word[]={'q'};
    IMText page_strings[19]={{0}};
    page_strings[0]=(IMText){.encoding=UTF16_CODESET,.text.utf_chars=other_page_word,.char_length=1};
    int page_values[43]={43,19,(int)0x81101003u,0,2,2,1,1};
    IMAuxDrawCallbackStruct page={"jp.co.justsystem.atokx3.BasicAux",1,43,page_values,19,page_strings};
    assert(atok_adapter_instruction(a,IMM_AUX_DRAW_2,&page)==1);
    assert(a->homonym_visible && a->homonym_count==1);
    expect_none(&s);
    page_strings[0]=(IMText){.encoding=UTF16_CODESET,.text.utf_chars=word,.char_length=1};
    page_values[4]=1;page_values[5]=1;page_values[7]=1;
    assert(atok_adapter_instruction(a,IMM_AUX_DRAW_2,&page)==1);
    assert(detail_reply(&s)==0 && wire_u32(captured+4)==1 && wire_u32(captured+8)==1);
    a->total=2;a->ordinal=2;a->page_ordinal=1;a->page_count=1;a->page_start=1;
    a->focused=0;expect_none(&s);a->focused=1;
    a->visible=0;expect_none(&s);a->visible=1;
    a->homonym_visible=0;expect_none(&s);a->homonym_visible=1;
    a->ordinal=1;expect_none(&s);a->ordinal=2; // wrong page
    a->homonym_count=0;expect_none(&s);a->homonym_count=1;
    UTFCHAR other[]={'q'};a->homonym_words[0]=(atok_text){other,1};expect_none(&s);
    a->homonym_words[0]=(atok_text){word,1};
    a->homonym_notes[0]=(atok_text){NULL,0};expect_none(&s);
    a->homonym_notes[0]=(atok_text){note,5};
    /* A hidden cache is not readable merely because its word matches. It must
       follow a successful hidden ensure for this exact candidate snapshot and
       include a fresh homonym notification after the hide-cleared cache. */
    UTFCHAR preedit[]={'p'};
    a->focused=1;a->visible=0;a->homonym_visible=0;
    a->preedit=(atok_text){preedit,1};a->preedit_feedback=calloc(1,sizeof(*a->preedit_feedback));
    assert(a->preedit_feedback);a->homonym_revision=11;
    s.hidden_detail_ensure_valid=1;s.hidden_detail_ensure_ordinal=2;
    s.hidden_detail_ensure_state_hash=detail_state_hash(a);
    s.hidden_detail_ensure_page_revision=a->page_revision;
    s.hidden_detail_ensure_homonym_revision=10;
    s.hidden_detail_homonym_fresh=0;
    expect_none(&s); /* matching but stale same-word cache */
    s.hidden_detail_homonym_fresh=1;
    assert(detail_reply(&s)==0&&wire_u32(captured+4)==1&&wire_u32(captured+8)==2);
    ++a->page_revision;expect_none(&s);--a->page_revision;
    a->preedit.length=0;expect_none(&s);a->preedit.length=1;
    a->focused=0;expect_none(&s);a->focused=1;
    invalidate_hidden_detail_ensure(&s);
    a->preedit=(atok_text){0};a->visible=1;a->homonym_visible=1;
    // Do not turn ordinary page comments into a homonym explanation.
    // Restore the original no-note setup after the hidden freshness cases.
    a->homonym_notes[0]=(atok_text){NULL,0};
    free(a->comments[0].data);
    a->comments[0]=(atok_text){note,5};expect_none(&s);
    puts("PASS readonly selected homonym detail export");
    /* Fixture words/notes are stack-backed; detach them before owned cleanup. */
    for(int i=0;i<9;i++) {
        a->homonym_words[i]=(atok_text){0};
        a->homonym_notes[i]=(atok_text){0};
    }
    a->comments[0]=(atok_text){0};
    atok_adapter_destroy(a);
    return 0;
}
