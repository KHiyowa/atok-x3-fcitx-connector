/* Synthetic packets in the layouts observed in the isolated real LE.
   Candidate page 0x81101003 keeps a nine slot HomonymID column at ints[10+i].
   Homonym group 0x88100003 keeps a per-entry HomonymID column at ints[5+T+i].
   The two columns are the same opaque u32 identity, so pairing must use them
   instead of comparing display strings. No LE, product data, or user store. */
#include "atok_adapter.h"
#include <assert.h>
#include <string.h>

static IMText utf(UTFCHAR *data,unsigned n)
{
    IMText t={0};t.encoding=UTF16_CODESET;t.text.utf_chars=data;t.char_length=n;return t;
}

/* total=10, ordinal=1, page_count=9, page_ordinal=1: the selected candidate is
   page slot 0 and every page slot carries its own HomonymID. */
static void page_packet(int values[43],const unsigned ids[9])
{
    for(int i=0;i<43;++i)values[i]=0;
    values[0]=43;values[1]=19;values[2]=(int)0x81101003u;values[3]=0;
    values[4]=10;values[5]=1;values[6]=9;values[7]=1;
    for(int i=0;i<9;++i)values[10+i]=(int)ids[i];
}

/* T=4 entries with line counts 2,1,0,1 and HomonymIDs in the trailing column. */
static void group_packet(int values[13],const unsigned ids[4])
{
    values[0]=13;values[1]=8;values[2]=(int)0x88100003u;values[3]=0;values[4]=4;
    values[5]=2;values[6]=1;values[7]=0;values[8]=1;
    for(int i=0;i<4;++i)values[9+i]=(int)ids[i];
}

int main(void)
{
    atok_adapter a;atok_adapter_init(&a,NULL,NULL);
    UTFCHAR words[9]={'a','b','c','d','e','f','g','h','i'};
    UTFCHAR comment={'c'},suffix={'s'},head0={'H'},head1={'I'},head2={'J'},head3={'K'},line={'x'};
    unsigned ids[9]={0x00ef0001u,0x00ef0002u,0x80010001u,0u,0x00ef0009u,0u,0u,0u,0u};
    int values[43];IMText strings[19];
    for(int i=0;i<9;++i) { strings[i]=utf(&words[i],1);strings[9+i]=utf(&comment,1); }
    strings[18]=utf(&suffix,1);
    page_packet(values,ids);
    IMAuxDrawCallbackStruct page={"jp.co.justsystem.atokx3.BasicAux",1,43,values,19,strings};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&page)==1);
    /* Each page slot keeps its own opaque HomonymID, including the sign bit. */
    assert(atok_adapter_candidate_homonym_id(&a,0)==0x00ef0001u);
    assert(atok_adapter_candidate_homonym_id(&a,1)==0x00ef0002u);
    assert(atok_adapter_candidate_homonym_id(&a,2)==0x80010001u);
    assert(atok_adapter_candidate_homonym_id(&a,3)==0u);
    assert(atok_adapter_candidate_homonym_id(&a,8)==0u);
    assert(atok_adapter_candidate_homonym_id(&a,-1)==0u);
    assert(atok_adapter_candidate_homonym_id(&a,9)==0u);
    /* The existing per-candidate marker keeps exactly its current meaning. */
    assert(atok_adapter_has_homonym(&a,0)&&atok_adapter_has_homonym(&a,2)&&
           !atok_adapter_has_homonym(&a,3)&&atok_adapter_has_homonym(&a,4));

    /* The group arrives for this page generation. Its headwords match no
     * candidate string, so a text comparison could never pair them. */
    unsigned gids[4]={0x00ef0001u,0u,0x80010001u,0x00ef0004u};
    IMText gs[8]={utf(&head0,1),utf(&line,1),utf(&line,1),utf(&head1,1),
                  utf(&line,1),utf(&head2,1),utf(&head3,1),utf(&line,1)};
    int gv[13];group_packet(gv,gids);
    IMAuxDrawCallbackStruct group={"jp.co.justsystem.atokx3.BasicAux",1,13,gv,8,gs};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&group)==1);
    assert(a.homonym_count==4);
    assert(atok_adapter_homonym_id(&a,0)==0x00ef0001u);
    assert(atok_adapter_homonym_id(&a,1)==0u);
    assert(atok_adapter_homonym_id(&a,2)==0x80010001u);
    assert(atok_adapter_homonym_id(&a,3)==0x00ef0004u);
    assert(atok_adapter_homonym_id(&a,-1)==0u&&atok_adapter_homonym_id(&a,4)==0u);
    /* Pairing is exact u32 identity: page slot 0 pairs group entry 0 and page
     * slot 2 pairs group entry 2. */
    assert(atok_adapter_homonym_pair(&a,0)==0);
    assert(atok_adapter_homonym_pair(&a,2)==2);
    /* A page id that no group entry carries, and id zero, never pair. */
    assert(atok_adapter_homonym_pair(&a,1)==-1);
    assert(atok_adapter_homonym_pair(&a,3)==-1);
    assert(atok_adapter_homonym_pair(&a,4)==-1);
    assert(atok_adapter_homonym_pair(&a,5)==-1);
    assert(atok_adapter_homonym_pair(&a,-1)==-1&&atok_adapter_homonym_pair(&a,9)==-1);

    /* A page notification is a new generation. The cached group came from the
     * previous one, so it must not pair until the group arrives again. */
    page_packet(values,ids);
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&page)==1);
    assert(atok_adapter_homonym_pair(&a,0)==-1&&atok_adapter_homonym_pair(&a,2)==-1);
    group_packet(gv,gids);
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&group)==1);
    assert(atok_adapter_homonym_pair(&a,0)==0&&atok_adapter_homonym_pair(&a,2)==2);

    /* Two group entries carrying the same id are ambiguous and pair nothing. */
    gids[1]=0x00ef0001u;group_packet(gv,gids);
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&group)==1);
    assert(a.homonym_count==4);
    assert(atok_adapter_homonym_pair(&a,0)==-1);
    gids[1]=0u;

    /* A group whose whole id column is zero is retained for the group list but
     * pairs no candidate. */
    group_packet(gv,(unsigned[4]){0u,0u,0u,0u});
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&group)==1);
    assert(a.homonym_count==4);
    for(int i=0;i<9;++i)assert(atok_adapter_homonym_pair(&a,i)==-1);

    /* Hide and commit revoke the ids together with the caches they belong to. */
    group_packet(gv,gids);
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&group)==1);
    assert(atok_adapter_candidate_homonym_id(&a,0)==0x00ef0001u);
    assert(atok_adapter_homonym_pair(&a,0)==0);
    int hide[]={4,0,(int)0x81101002u,0};
    IMAuxDrawCallbackStruct hidden={"jp.co.justsystem.atokx3.BasicAux",1,4,hide,0,NULL};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&hidden)==1);
    assert(atok_adapter_homonym_pair(&a,0)==-1);
    assert(atok_adapter_candidate_homonym_id(&a,0)==0u&&atok_adapter_homonym_id(&a,0)==0u);
    page_packet(values,ids);
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&page)==1);
    group_packet(gv,gids);
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&group)==1);
    assert(atok_adapter_homonym_pair(&a,0)==0);
    IMText commit=utf(&words[0],1);
    assert(atok_adapter_instruction(&a,IMM_COMMIT,&commit)==1);
    assert(atok_adapter_candidate_homonym_id(&a,0)==0u&&atok_adapter_homonym_id(&a,0)==0u);
    assert(atok_adapter_homonym_pair(&a,0)==-1);
    atok_adapter_destroy(&a);
    return 0;
}
