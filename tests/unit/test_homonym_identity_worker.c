/* Synthetic readonly identity export through the real wire path: no LE, product
   data, or user store. The selected candidate text and the group headwords are
   deliberately different, which is what the isolated real LE produces (a single
   kanji candidate against a conjunctive-form headword). Only the LE HomonymID
   columns can pair them. */
#define _GNU_SOURCE
#define main identity_worker_entry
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

static IMText utf(UTFCHAR *data,unsigned n)
{
    IMText t={0};t.encoding=UTF16_CODESET;t.text.utf_chars=data;t.char_length=n;return t;
}
static void show_lookup(atok_adapter *a)
{
    int v[]={4,0,(int)0x81101001u,0};
    IMAuxDrawCallbackStruct s={"jp.co.justsystem.atokx3.BasicAux",1,4,v,0,NULL};
    assert(atok_adapter_instruction(a,IMM_AUX_DRAW_2,&s)==1&&a->visible);
}
static void show_homonym(atok_adapter *a)
{
    int v[]={4,0,(int)0x88100001u,0};
    IMAuxDrawCallbackStruct s={"jp.co.justsystem.atokx3.BasicAux",1,4,v,0,NULL};
    assert(atok_adapter_instruction(a,IMM_AUX_DRAW_2,&s)==1&&a->homonym_visible);
}
/* Nine candidates with their own HomonymID column at ints[10+i]. */
static void feed_page(atok_adapter *a,IMText *strings,UTFCHAR *cands,const unsigned ids[9])
{
    UTFCHAR comment={'c'},suffix={'s'};
    int v[43]={0};
    v[0]=43;v[1]=19;v[2]=(int)0x81101003u;v[3]=0;
    v[4]=10;v[5]=1;v[6]=9;v[7]=1;
    for(int i=0;i<9;++i) {
        strings[i]=utf(&cands[i],1);strings[9+i]=utf(&comment,1);
        v[10+i]=(int)ids[i];
    }
    strings[18]=utf(&suffix,1);
    IMAuxDrawCallbackStruct s={"jp.co.justsystem.atokx3.BasicAux",1,43,v,19,strings};
    assert(atok_adapter_instruction(a,IMM_AUX_DRAW_2,&s)==1);
}
/* Three group entries (headword plus one example line each) with the HomonymID
   column at ints[5+T+i]. lines[1]==0 leaves entry 1 with an empty body. */
static void feed_group(atok_adapter *a,IMText *strings,UTFCHAR *heads,const int *lines,const unsigned ids[3])
{
    UTFCHAR examples[3]={'1','2','3'};
    int v[11]={11,0,(int)0x88100003u,0,3,0,0,0,0,0,0};
    int strings_used=0;
    for(int i=0;i<3;++i) {
        v[5+i]=lines[i];v[8+i]=(int)ids[i];
        strings[strings_used++]=utf(&heads[i],1);
        for(int j=0;j<lines[i];++j)strings[strings_used++]=utf(&examples[i],1);
    }
    v[1]=strings_used;v[0]=5+2*3;
    IMAuxDrawCallbackStruct s={"jp.co.justsystem.atokx3.BasicAux",1,v[0],v,strings_used,strings};
    assert(atok_adapter_instruction(a,IMM_AUX_DRAW_2,&s)==1&&a->homonym_count==3);
}
int main(void)
{
    host_session s={0};s.id=7;atok_adapter *a=&s.ui;
    atok_adapter_focus(a,1);
    UTFCHAR cands[9]={'Z','b','c','d','e','f','g','h','i'};
    UTFCHAR heads[3]={'A','B','C'};
    IMText page_strings[19],group_strings[6];
    unsigned ids_with[9]={0x00ef0001u,0u,0u,0u,0u,0u,0u,0u,0u};
    unsigned ids_none[9]={0u,0u,0u,0u,0u,0u,0u,0u,0u};
    unsigned group_ids[3]={0u,0x00ef0001u,0u};
    int lines[3]={1,1,1};
    show_lookup(a);
    feed_page(a,page_strings,cands,ids_with);
    show_homonym(a);
    feed_group(a,group_strings,heads,lines,group_ids);
    assert(a->candidate_homonym_ids[0]==0x00ef0001u&&a->homonym_ids[1]==0x00ef0001u);
    /* The candidate glyph pairs the group entry through the LE id, so both the
       title and the body come from that entry even though no headword equals
       the candidate. */
    peer=1;request_id=33;
    assert(detail_group_reply(&s)==0);
    assert(wire_u32(captured)==2&&wire_u32(captured+4)==1&&wire_u32(captured+8)==1);
    size_t offset=12;expect_text(&offset,"B");expect_text(&offset,"");expect_text(&offset,"2");
    assert(wire_u32(captured+offset)==3);offset+=4;
    expect_text(&offset,"A");expect_text(&offset,"1");
    expect_text(&offset,"B");expect_text(&offset,"2");
    expect_text(&offset,"C");expect_text(&offset,"3");assert(offset==captured_size);
    /* Legacy schema 1 pairs from the same id. */
    assert(detail_reply(&s)==0&&wire_u32(captured)==1&&wire_u32(captured+4)==1);
    offset=12;expect_text(&offset,"B");expect_text(&offset,"");expect_text(&offset,"2");
    assert(captured_size==(uint32_t)offset);
    /* A candidate the LE marks with no HomonymID exports nothing. */
    feed_page(a,page_strings,cands,ids_none);
    feed_group(a,group_strings,heads,lines,group_ids);
    assert(detail_group_reply(&s)==0&&wire_u32(captured+4)==0&&captured_size==28);
    assert(detail_reply(&s)==0&&wire_u32(captured+4)==0);
    feed_page(a,page_strings,cands,ids_with);
    feed_group(a,group_strings,heads,lines,group_ids);
    /* Two group entries carrying the same id are ambiguous: no body is chosen. */
    unsigned duplicate[3]={0x00ef0001u,0x00ef0001u,0u};
    feed_group(a,group_strings,heads,lines,duplicate);
    assert(detail_group_reply(&s)==0&&wire_u32(captured+4)==0&&captured_size==28);
    /* A page notification is a new generation. The group from the previous one
       must not be paired with it, even though the ids are numerically equal. */
    feed_page(a,page_strings,cands,ids_with);
    assert(detail_group_reply(&s)==0&&wire_u32(captured+4)==0&&captured_size==28);
    assert(detail_reply(&s)==0&&wire_u32(captured+4)==0);
    feed_group(a,group_strings,heads,lines,group_ids);
    /* The paired entry must itself have a body; an empty note exports nothing. */
    int one_empty[3]={1,0,1};
    assert(detail_group_reply(&s)==0&&wire_u32(captured+4)==1);
    feed_group(a,group_strings,heads,one_empty,group_ids);
    assert(detail_group_reply(&s)==0&&wire_u32(captured+4)==0&&captured_size==28);
    assert(detail_reply(&s)==0&&wire_u32(captured+4)==0);
    feed_group(a,group_strings,heads,lines,group_ids);
    /* The LE id wins over a headword that merely looks equal: candidate 'B'
       carries the id of entry 'A', so entry 'A' supplies the body. */
    cands[0]='B';
    unsigned shifted_page[9]={0x00ef0002u,0u,0u,0u,0u,0u,0u,0u,0u};
    unsigned shifted_group[3]={0x00ef0002u,0x00ef0001u,0u};
    feed_page(a,page_strings,cands,shifted_page);
    feed_group(a,group_strings,heads,lines,shifted_group);
    assert(detail_group_reply(&s)==0&&wire_u32(captured+4)==1);
    offset=12;expect_text(&offset,"A");expect_text(&offset,"");expect_text(&offset,"1");
    assert(wire_u32(captured+offset)==3);
    /* Commit revokes the ids with the caches, so the next reply is empty. */
    IMText commit=utf(&cands[0],1);
    assert(atok_adapter_instruction(a,IMM_COMMIT,&commit)==1);
    assert(a->candidate_homonym_ids[0]==0u&&a->homonym_ids[0]==0u);
    assert(detail_group_reply(&s)==0&&wire_u32(captured+4)==0&&captured_size==28);
    atok_adapter_destroy(a);
    return 0;
}
