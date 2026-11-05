/* Synthetic strings; integer layout observed in the isolated real LE. */
#include "atok_adapter.h"
#include <assert.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

static IMText text(UTFCHAR *data,unsigned n)
{
    IMText t={0};t.encoding=UTF16_CODESET;t.text.utf_chars=data;t.char_length=n;return t;
}
static void expect(const atok_text *s,const char *expected)
{
    assert(s->length==strlen(expected));
    for(size_t i=0;i<s->length;++i)assert(s->data[i]==(unsigned char)expected[i]);
}
int main(void)
{
    assert(ATOK_HOMONYM_MAX==20);
    atok_adapter a;atok_adapter_init(&a,NULL,NULL);
    UTFCHAR first[]={'A'},second[]={'B'},meaning[]={'m'},example[]={'e'},other[]={'x'};
    IMText strings[]={text(first,1),text(meaning,1),text(example,1),
                      text(second,1),text(other,1),text(NULL,0)};
    int values[]={9,6,(int)0x88100003u,0,2,2,2,0x01960001,0x01960002};
    IMAuxDrawCallbackStruct draw={"jp.co.justsystem.atokx3.BasicAux",1,9,values,6,strings};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==1);
    assert(a.homonym_count==2);
    expect(&a.homonym_words[0],"A");expect(&a.homonym_notes[0],"m\ne");
    expect(&a.homonym_words[1],"B");expect(&a.homonym_notes[1],"x");
    first[0]='z';meaning[0]='z'; /* All strings are owned copies. */
    expect(&a.homonym_words[0],"A");expect(&a.homonym_notes[0],"m\ne");
    strings[5].char_length=32769;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==0);
    assert(a.homonym_count==0);
    strings[5]=text(NULL,0);
    values[5]=-1;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==0);
    values[5]=2;values[6]=3;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==0);
    assert(a.homonym_count==0);
    /* A single word may have zero, one, or more than two lines. */
    UTFCHAR w[]={'W'},line[]={'L'};
    IMText variable[]={text(w,1),text(line,1),text(NULL,0),text(line,1)};
    int one[]={7,4,(int)0x88100003u,0,1,3,(int)0x80010001u};
    draw=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,7,one,4,variable};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==1);
    assert(a.homonym_count==1);expect(&a.homonym_notes[0],"L\nL");
    one[1]=2;one[5]=1;draw.count_string_values=2;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==1);
    expect(&a.homonym_notes[0],"L");
    one[1]=1;one[5]=0;draw.count_string_values=1;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==1);
    expect(&a.homonym_words[0],"W");assert(!a.homonym_notes[0].length);
    /* Cover every supported word count, not just the accidental T=3 case. */
    int many[23]={0};IMText items[27];
    for(int count=1;count<=9;++count) {
        many[0]=5+2*count;many[1]=3*count;many[2]=(int)0x88100003u;many[3]=0;many[4]=count;
        for(int i=0;i<count;++i) {
            many[5+i]=2;many[5+count+i]=(int)0x80010001u+i;
            items[3*i]=text(w,1);items[3*i+1]=text(line,1);items[3*i+2]=text(line,1);
        }
        draw=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,many[0],many,many[1],items};
        assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==1&&a.homonym_count==count);
        expect(&a.homonym_notes[count-1],"L\nL");
    }
    /* Reject truncated/oversized counts before dereferencing any payload. */
    many[5]=INT_MAX;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==0&&a.homonym_count==0);
    many[5]=2;many[4]=INT_MAX;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==0&&a.homonym_count==0);
    many[4]=9;many[0]--;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==0&&a.homonym_count==0);
    many[0]++;items[26].encoding=99;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==0&&a.homonym_count==0);
    /* The joined note has a bound independent of individual line bounds. */
    UTFCHAR *large=calloc(32768,sizeof(*large));assert(large);
    for(size_t i=0;i<32768;++i)large[i]='L';
    one[1]=3;one[5]=2;variable[1]=text(large,32768);variable[2]=text(line,1);
    draw=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,7,one,3,variable};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==0&&a.homonym_count==0);
    free(large);
    /* A real LE notification can contain ten entries; retain the complete group. */
    int ten[25]={25,10,(int)0x88100003u,0,10};
    IMText ten_items[10];
    for(int i=0;i<10;++i) {
        ten[5+i]=0;ten[15+i]=(int)0x80010001u+i;
        ten_items[i]=text(w,1);
    }
    draw=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,25,ten,10,ten_items};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==1);
    assert(a.homonym_count==10);
    expect(&a.homonym_words[9],"W");
    int empty[]={5,0,(int)0x88100003u,0,0};
    draw=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,5,empty,0,NULL};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==1&&!a.homonym_count);
    /* Every entry up to the connector's explicit local bound is retained. */
    int maxints[5+2*ATOK_HOMONYM_MAX];
    IMText maxitems[ATOK_HOMONYM_MAX];
    maxints[0]=5+2*ATOK_HOMONYM_MAX;maxints[1]=ATOK_HOMONYM_MAX;
    maxints[2]=(int)0x88100003u;maxints[3]=0;maxints[4]=ATOK_HOMONYM_MAX;
    for(int i=0;i<ATOK_HOMONYM_MAX;++i) {
        maxints[5+i]=0;maxints[5+ATOK_HOMONYM_MAX+i]=(int)0x80010001u+i;
        maxitems[i]=text(w,1);
    }
    draw=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,maxints[0],maxints,ATOK_HOMONYM_MAX,maxitems};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==1);
    assert(a.homonym_count==ATOK_HOMONYM_MAX&&!a.homonym_suppressed);
    expect(&a.homonym_words[ATOK_HOMONYM_MAX-1],"W");
    /* A malformed envelope revokes the prior group without failing input. */
    int overints[5+2*(ATOK_HOMONYM_MAX+1)];
    IMText overitems[ATOK_HOMONYM_MAX+1];
    overints[0]=5+2*(ATOK_HOMONYM_MAX+1);overints[1]=ATOK_HOMONYM_MAX+1;
    overints[2]=(int)0x88100003u;overints[3]=0;overints[4]=ATOK_HOMONYM_MAX+1;
    for(int i=0;i<=ATOK_HOMONYM_MAX;++i) {
        overints[5+i]=0;overints[5+ATOK_HOMONYM_MAX+1+i]=(int)0x80010001u+i;
        overitems[i]=text(w,1);
    }
    draw=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,overints[0],overints,ATOK_HOMONYM_MAX+1,overitems};
    overints[0]--;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==0);
    assert(a.homonym_count==0&&!a.homonym_suppressed);
    overints[0]++;
    overitems[0].encoding=99;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==0);
    assert(a.homonym_count==0&&!a.homonym_suppressed);
    overitems[0].encoding=UTF16_CODESET;
    /* A structurally valid over-limit notification is handled non-fatally and
     * revokes the complete old group so no stale detail can be exported. */
    a.ordinal=7;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==1);
    assert(a.homonym_count==0&&!a.homonym_visible);
    assert(a.homonym_suppressed&&a.homonym_suppressed_ordinal==7);
    assert(!a.homonym_words[0].data&&!a.homonym_notes[0].data);
    /* The next valid notification recovers the cache and clears suppression. */
    draw=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,25,ten,10,ten_items};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==1);
    assert(a.homonym_count==10&&!a.homonym_suppressed);
    /* Ordinary input after an over-limit notification is unaffected. */
    IMKeyEventStruct key={0};
    assert(atok_adapter_instruction(&a,IMM_KEYPRESS,&key)==1);
    IMText commit=text(w,1);
    assert(atok_adapter_instruction(&a,IMM_COMMIT,&commit)==1&&!a.homonym_count);
    atok_adapter_destroy(&a);
    return 0;
}
