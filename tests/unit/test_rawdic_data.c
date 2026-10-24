/* Synthetic protocol/byte fixtures only; never copy dictionary assets here. */
#include "rawdic_data.h"
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static aux_value cmw(const unsigned char *bytes,size_t n)
{
    size_t units=2+(n*8+14)/15;
    uint16_t *u=calloc(units,sizeof(*u));assert(u);
    u[0]=(uint16_t)(0x1000+(n>>15));u[1]=(uint16_t)(0x1000+(n&0x7fff));
    for(size_t i=0;i<units-2;++i){
        unsigned v=0;
        for(unsigned b=0;b<15;++b){
            size_t bit=i*15+b;v<<=1;
            if(bit<n*8)v|=(bytes[bit/8]>>(7-bit%8))&1;
        }
        u[i+2]=(uint16_t)(v+0x1000);
    }
    return (aux_value){(uint32_t)units,u};
}
int main(void)
{
    unsigned char source[257];for(size_t i=0;i<sizeof(source);++i)source[i]=(unsigned char)(i*73);
    for(size_t n=0;n<=sizeof(source);++n){
        aux_value segment=cmw(source,n);unsigned char *data=NULL;size_t length=0;
        assert(rawdic_decode_cmw(&segment,1,1024,&data,&length)==0);
        assert(length==n && (!n||!memcmp(data,source,n)));free(data);
        if(n)assert(rawdic_decode_cmw(&segment,1,n-1,&data,&length)==RAWDIC_LIMIT);
        uint16_t original=segment.units[0];segment.units[0]=0x0fff;
        assert(rawdic_decode_cmw(&segment,1,1024,&data,&length)<0);
        segment.units[0]=original;segment.length--;
        assert(rawdic_decode_cmw(&segment,1,1024,&data,&length)<0);
        free(segment.units);
    }
    aux_value segments[2]={cmw(source,31),cmw(source+31,226)};
    unsigned char *data=NULL;size_t length=0;
    assert(rawdic_decode_cmw(segments,2,257,&data,&length)==0);
    assert(length==257&&!memcmp(data,source,257));free(data);
    assert(rawdic_decode_cmw(segments,2,256,&data,&length)==RAWDIC_LIMIT);
    /* Corruption is not an ordinary budget miss, even after a large segment. */
    segments[1].units[0]=0x0fff;
    assert(rawdic_decode_cmw(segments,2,0,&data,&length)<0);
    assert(rawdic_decode_cmw(segments,2,0,&data,&length)!=RAWDIC_LIMIT);
    free(segments[0].units);free(segments[1].units);

    uint16_t path[]={'/','s','y','n','t','h'}, style[]={'s','t','y','l','e'};
    rawdic_key keys[]={{1,0},{3,0},{4,0}};
    uint32_t ints[]={17,5,0x8c300011,0,3,1,0,0,1,3,0,1,1,4,0,0,1};
    aux_value values[]={{6,path},{5,style},{0,NULL},{0,NULL},{0,NULL}};
    const unsigned char magic[]="GIF89a";
    values[2]=cmw(magic,6);
    rawdic_result result={0};
    assert(rawdic_decode_reply(ints,17,values,5,path,6,keys,3,1024,&result)==0);
    assert(result.count==3);
    assert(result.items[0].key.type==1&&result.items[0].key.key==0);
    assert(result.items[0].text_length==5&&!memcmp(result.items[0].text,style,sizeof(style)));
    assert(result.items[1].format==1&&result.items[1].data_length==6);
    assert(!memcmp(result.items[1].data,magic,6));
    assert(result.items[2].key.type==4&&result.items[2].text_length==0);
    rawdic_result_free(&result);
    assert(rawdic_decode_reply(ints,17,values,5,path,6,keys,3,0,&result)==RAWDIC_LIMIT);
    ints[6]=1;assert(rawdic_decode_reply(ints,17,values,5,path,6,keys,3,1024,&result)<0);ints[6]=0;
    path[1]='X';uint16_t expected[]={'/','s','y','n','t','h'};
    assert(rawdic_decode_reply(ints,17,values,5,expected,6,keys,3,1024,&result)<0);path[1]='s';
    ints[3]=1;assert(rawdic_decode_reply(ints,17,values,5,path,6,keys,3,1024,&result)<0);ints[3]=0;
    ints[12]=2;assert(rawdic_decode_reply(ints,17,values,5,path,6,keys,3,1024,&result)<0);ints[12]=1;
    values[4]=(aux_value){1,style};
    assert(rawdic_decode_reply(ints,17,values,5,path,6,keys,3,1024,&result)<0);values[4]=(aux_value){0,NULL};
    assert(rawdic_decode_reply(ints,17,values,5,path,6,keys,2,1024,&result)<0);
    /* Empty resource is a valid miss, unlike an absent/mismatched item. */
    free(values[2].units);values[2]=(aux_value){0,NULL};ints[11]=0;
    assert(rawdic_decode_reply(ints,17,values,5,path,6,keys,3,1024,&result)==0);
    assert(result.items[1].data_length==0);rawdic_result_free(&result);
    return 0;
}
