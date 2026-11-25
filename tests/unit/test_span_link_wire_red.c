/* Span links use a separate request/reply from visible dictionary search. */
#include "wire.h"
#include "span_link_wire.h"
#include <assert.h>
#include <string.h>

int main(void)
{
    assert(W_QUERY_SPAN_LINK == 27);
    assert(W_SPAN_LINK_REPLY == 116);
    assert(W_QUERY_SPAN_LINK != W_SEARCH_DICTIONARY);
    {
        uint16_t word[257];
        unsigned char payload[600], raw[600];
        size_t n = 0;
        span_link_query q;
        memset(word, 0x41, sizeof(word));
        word[0] = 0x4eac;
        assert(span_link_query_encode(26, 0, word, 1, payload, sizeof(payload), &n));
        assert(n == 18);
        assert(span_link_query_decode(payload, n, &q));
        assert(q.origin_request == 26 && q.source_index == 0 && q.word_units == 1);
        assert(q.word_utf16be[0] == 0x4e && q.word_utf16be[1] == 0xac);
        assert(q.chain_count == 1 && q.chain_units[0] == 1 &&
               q.chain_utf16be[0] == q.word_utf16be);
        assert(!span_link_query_encode(26, 10, word, 1, payload, sizeof(payload), &n));
        assert(!span_link_query_encode(26, 0, word, 0, payload, sizeof(payload), &n));
        {
            const uint16_t classification[]={0x5206,0x985e,':',0x5730,0x540d};
            const uint16_t extra_colon[]={0x5206,0x985e,':',0x5730,':',0x540d};
            const uint16_t prefix_only[]={0x5206,0x985e,':'};
            const uint16_t ordinary_colon[]={'a',':','b'};
            assert(span_link_word_valid(classification,5));
            assert(span_link_query_encode(26,0,classification,5,payload,sizeof(payload),&n));
            assert(span_link_query_decode(payload,n,&q));
            assert(q.word_units==5);
            assert(!span_link_word_valid(extra_colon,6));
            assert(!span_link_word_valid(prefix_only,3));
            assert(!span_link_word_valid(ordinary_colon,3));
            assert(!span_link_query_encode(26,0,extra_colon,6,payload,sizeof(payload),&n));
            assert(!span_link_query_encode(26,0,ordinary_colon,3,payload,sizeof(payload),&n));
            wire_put(raw,1);wire_put(raw+4,26);wire_put(raw+8,0);wire_put(raw+12,6);
            for(unsigned i=0;i<6;++i) {
                raw[16+2*i]=(unsigned char)(extra_colon[i]>>8);
                raw[17+2*i]=(unsigned char)extra_colon[i];
            }
            assert(!span_link_query_decode(raw,28,&q));
        }
        n = 123;
        assert(!span_link_query_encode(0, 0, word, 1, payload, sizeof(payload), &n));
        assert(n == 0);
        n = 123;
        assert(!span_link_query_encode(26, 0, word, 1, payload, 17, &n));
        assert(n == 0);
        word[0] = '/';
        assert(!span_link_query_encode(26, 0, word, 1, payload, sizeof(payload), &n));
        word[0] = '*';
        assert(!span_link_query_encode(26, 0, word, 1, payload, sizeof(payload), &n));
        word[0] = 0;
        assert(!span_link_word_valid(word, 1));
        word[0] = 0x1f;
        assert(!span_link_word_valid(word, 1));
        word[0] = 0x20;
        assert(span_link_word_valid(word, 1));
        word[0] = 0x80;
        assert(span_link_word_valid(word, 1));
        word[0] = 0xdc00;
        assert(!span_link_word_valid(word, 1));
        word[0] = 0xd800;
        assert(!span_link_query_encode(26, 0, word, 1, payload, sizeof(payload), &n));
        word[1] = 0xdc00;
        assert(span_link_query_encode(26, 0, word, 256, payload, sizeof(payload), &n));
        assert(span_link_query_decode(payload, n, &q));
        assert(q.word_units == 256 && q.source_index == 0);
        assert(!span_link_query_decode(payload, n - 1, &q));
        assert(!span_link_query_decode(payload, n + 1, &q));
        assert(!span_link_query_encode(26, 0, word, 257, payload, sizeof(payload), &n));

        wire_put(raw,1); wire_put(raw+4,26); wire_put(raw+8,0); wire_put(raw+12,257);
        for (unsigned i=0;i<257;++i) { raw[16+2*i]=0x4e; raw[17+2*i]=0xac; }
        assert(!span_link_query_decode(raw,530,&q));
        wire_put(raw+12,1);
        raw[16]=0; raw[17]=0;
        assert(!span_link_query_decode(raw,18,&q));
        raw[16]=0; raw[17]=0x1f;
        assert(!span_link_query_decode(raw,18,&q));
        raw[16]=0; raw[17]='*';
        assert(!span_link_query_decode(raw,18,&q));
        raw[16]=0xdc; raw[17]=0;
        assert(!span_link_query_decode(raw,18,&q));
        raw[16]=0x4e; raw[17]=0xac;
        wire_put(raw+8,10);
        assert(!span_link_query_decode(raw,18,&q));
        wire_put(raw+8,0);
        wire_put(raw+4,0);
        assert(!span_link_query_decode(raw,18,&q));
        wire_put(raw+4,26);
        wire_put(raw,2);
        assert(!span_link_query_decode(raw,18,&q));
        wire_put(raw,1);
        assert(!span_link_query_decode(raw,19,&q));
    }
    { /* schema 2 chain requests: 2..4 words, exact framing, same word policy */
        uint16_t w1[3]={0x4eac,0x7684,0x3092};
        uint16_t category[]={0x5206,0x985e,':',0x5730,0x540d};
        uint16_t w2[4]={0x5c04,0x3092,0x5c04,0x3092};
        uint16_t w3[2]={0x77,0x6f};
        const uint16_t *ws[4]={w1,w2,w3,w3};
        uint32_t us[4]={3,4,2,2};
        unsigned char payload[4096];
        size_t n=0;
        span_link_query q;
        assert(span_link_query_encode_chain(26,1,us,ws,2,payload,sizeof payload,&n));
        assert(n==16+(4+6)+(4+8));
        assert(span_link_query_decode(payload,n,&q));
        assert(q.origin_request==26&&q.source_index==1&&q.chain_count==2);
        assert(q.word_units==3&&q.word_utf16be==q.chain_utf16be[0]);
        assert(q.chain_units[0]==3&&q.chain_units[1]==4);
        assert(q.chain_utf16be[1][0]==0x5c&&q.chain_utf16be[1][1]==0x04);
        assert(span_link_query_encode_chain(26,1,us,ws,4,payload,sizeof payload,&n));
        assert(n==16+(4+6)+(4+8)+(4+4)+(4+4));
        assert(!span_link_query_encode_chain(26,1,us,ws,5,payload,sizeof payload,&n));
        assert(!span_link_query_encode_chain(26,1,us,ws,1,payload,sizeof payload,&n));
        assert(!span_link_query_encode_chain(26,1,us,ws,0,payload,sizeof payload,&n));
        assert(!span_link_query_encode_chain(0,1,us,ws,2,payload,sizeof payload,&n));
        assert(!span_link_query_encode_chain(26,10,us,ws,2,payload,sizeof payload,&n));
        uint16_t bad[2]={'/',0x61};
        const uint16_t *bs[2]={w1,bad};
        uint32_t bu[2]={3,2};
        assert(!span_link_query_encode_chain(26,1,bu,bs,2,payload,sizeof payload,&n));
        uint32_t zu[2]={3,0};
        assert(!span_link_query_encode_chain(26,1,zu,bs,2,payload,sizeof payload,&n));
        assert(!span_link_query_encode_chain(26,1,us,ws,2,payload,20,&n));
        assert(n==0);
        {
            const uint16_t *classification_chain[2]={w1,category};
            const uint32_t classification_units[2]={3,5};
            assert(span_link_query_encode_chain(26,1,classification_units,
                classification_chain,2,payload,sizeof payload,&n));
            assert(span_link_query_decode(payload,n,&q));
            assert(q.chain_count==2&&q.chain_units[1]==5);
        }

        unsigned char raw[1024];
        memset(raw,0,sizeof raw);
        wire_put(raw,2);wire_put(raw+4,26);wire_put(raw+8,1);wire_put(raw+12,2);
        wire_put(raw+16,3);
        raw[20]=0x4e;raw[21]=0xac;raw[22]=0x76;raw[23]=0x84;raw[24]=0x30;raw[25]=0x92;
        wire_put(raw+26,2);
        raw[30]=0x00;raw[31]=0x77;raw[32]=0x00;raw[33]=0x6f;
        assert(span_link_query_decode(raw,34,&q));
        assert(q.chain_count==2&&q.chain_units[0]==3&&q.chain_units[1]==2);
        assert(q.chain_utf16be[0]==raw+20&&q.chain_utf16be[1]==raw+30);
        assert(q.word_units==3&&q.word_utf16be==raw+20);
        assert(!span_link_query_decode(raw,33,&q));
        assert(!span_link_query_decode(raw,35,&q));
        assert(!span_link_query_decode(raw,19,&q));
        wire_put(raw+12,1);assert(!span_link_query_decode(raw,34,&q));
        wire_put(raw+12,5);assert(!span_link_query_decode(raw,34,&q));
        wire_put(raw+12,2);
        wire_put(raw+16,0);assert(!span_link_query_decode(raw,34,&q));
        wire_put(raw+16,257);assert(!span_link_query_decode(raw,34,&q));
        wire_put(raw+16,3);
        raw[24]=0xdb;raw[25]=0xff;
        assert(!span_link_query_decode(raw,34,&q)); /* truncated surrogate */
        raw[24]=0x30;raw[25]=0x92;
        raw[31]='/';assert(!span_link_query_decode(raw,34,&q)); /* '/' as second-word unit */
        raw[31]=0x77;
        assert(span_link_query_decode(raw,34,&q));
    }
    return 0;
}
