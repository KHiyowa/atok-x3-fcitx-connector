/* Synthetic DRT header only: no product header or dictionary bytes. */
#define _GNU_SOURCE
#include "electronic_title.h"
#include <assert.h>
#include <string.h>
#include <stdlib.h>

static void reset(unsigned char *h)
{
    memset(h,0,128);memcpy(h,"DRT\0",4);memcpy(h+8,"ATOK",4);
    /* Synthetic CP932 title: TEST + hiragana A. */
    memcpy(h+64,"TEST\x82\xa0",6);
}
int main(void)
{
    unsigned char h[128];atok_text title={0};reset(h);
    assert(atok_electronic_title_decode(h,sizeof(h),&title)==1);
    assert(title.length==5&&title.data[0]=='T'&&title.data[4]==0x3042);
    free(title.data);title=(atok_text){0};
    assert(atok_electronic_title_decode(h,127,&title)==0&&!title.data);
    h[0]='X';assert(atok_electronic_title_decode(h,128,&title)==0&&!title.data);
    reset(h);h[8]='X';assert(atok_electronic_title_decode(h,128,&title)==0&&!title.data);
    reset(h);memset(h+64,'A',64);assert(atok_electronic_title_decode(h,128,&title)==0&&!title.data);
    reset(h);h[64]=0;assert(atok_electronic_title_decode(h,128,&title)==0&&!title.data);
    reset(h);h[64]=0x82;h[65]=0;assert(atok_electronic_title_decode(h,128,&title)==0&&!title.data);
    reset(h);h[64]='\n';assert(atok_electronic_title_decode(h,128,&title)==0&&!title.data);
    /* The reader must not open arbitrary paths or manufacture a label. */
    UTFCHAR forbidden[]={'/','e','t','c','/','p','a','s','s','w','d'};
    atok_text path={forbidden,sizeof(forbidden)/sizeof(forbidden[0])};
    assert(atok_electronic_title_read(&path,&title)==0&&!title.data);
    return 0;
}
