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
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==-1);
    expect(&a.homonym_notes[0],"m\ne");assert(a.homonym_count==2);
    strings[5]=text(NULL,0);
    values[5]=-1;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==-1);
    values[5]=2;values[6]=3;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==-1);
    assert(a.homonym_count==2);expect(&a.homonym_notes[0],"m\ne");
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
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==-1&&a.homonym_count==9);
    many[5]=2;many[4]=INT_MAX;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==-1&&a.homonym_count==9);
    many[4]=9;many[0]--;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==-1&&a.homonym_count==9);
    many[0]++;items[26].encoding=99;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==-1&&a.homonym_count==9);
    expect(&a.homonym_notes[8],"L\nL");
    /* The joined note has a bound independent of individual line bounds. */
    UTFCHAR *large=calloc(32768,sizeof(*large));assert(large);
    for(size_t i=0;i<32768;++i)large[i]='L';
    one[1]=3;one[5]=2;variable[1]=text(large,32768);variable[2]=text(line,1);
    draw=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,7,one,3,variable};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==-1&&a.homonym_count==9);
    expect(&a.homonym_notes[8],"L\nL");free(large);
    int empty[]={5,0,(int)0x88100003u,0,0};
    draw=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,5,empty,0,NULL};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==1&&!a.homonym_count);
    atok_adapter_destroy(&a);
    return 0;
}
