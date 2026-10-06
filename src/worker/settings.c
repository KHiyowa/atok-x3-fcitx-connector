#include "settings.h"
#include "../ipc/wire.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int settings_text_equal(const property_text *a,const property_text *b)
{ return a->length==b->length && !memcmp(a->data,b->data,a->length*2); }
static int read_u32(FILE *f,uint32_t *v)
{ unsigned char b[4]; if (fread(b,1,4,f)!=4) return -1; *v=wire_u32(b); return 0; }
static int read_text(FILE *f,property_text *t)
{
    if (read_u32(f,&t->length)<0 || !t->length || t->length>PROPERTY_TEXT_MAX) return -1;
    for (uint32_t i=0;i<t->length;++i) {
        int a=fgetc(f),b=fgetc(f);
        if (a<0 || b<0) return -1;
        t->data[i]=(a<<8)|b;
        if (!t->data[i]) return -1;
        if (t->data[i]>=0xd800 && t->data[i]<=0xdbff) {
            if (++i>=t->length) return -1;
            a=fgetc(f); b=fgetc(f);
            if (a<0 || b<0) return -1;
            t->data[i]=(a<<8)|b;
            if (t->data[i]<0xdc00 || t->data[i]>0xdfff) return -1;
        } else if (t->data[i]>=0xdc00 && t->data[i]<=0xdfff) return -1;
    }
    return 0;
}
int settings_load(settings_state *s,const char *path)
{
    memset(s,0,sizeof(*s));
    FILE *f=fopen(path,"rb");
    if (!f) return -1;
    uint32_t version;
    int ok=read_u32(f,&version)==0 && version==1 && read_u32(f,&s->count)==0 &&
        s->count && s->count<=SETTINGS_MAX;
    for (uint32_t i=0;ok && i<s->count;++i) {
        settings_item *p=&s->items[i];
        ok=read_text(f,&p->section)==0 && read_text(f,&p->key)==0 &&
            read_u32(f,&p->choices)==0 && p->choices && p->choices<=6;
        for (uint32_t j=0;ok && j<i;++j)
            if (settings_text_equal(&p->section,&s->items[j].section) &&
                settings_text_equal(&p->key,&s->items[j].key)) ok=0;
        for (uint32_t j=0;ok && j<p->choices;++j) {
            uint32_t n=0;
            ok=read_u32(f,&n)==0 && read_text(f,&p->labels[j])==0;
            p->numbers[j]=(int32_t)n;
            if (p->numbers[j]<-32768 || p->numbers[j]>32767) ok=0;
            for (uint32_t k=0;ok && k<j;++k)
                if (p->numbers[k]==p->numbers[j] || settings_text_equal(&p->labels[k],&p->labels[j])) ok=0;
        }
    }
    if (ok) ok=fgetc(f)==EOF && !ferror(f);
    fclose(f);
    if (!ok) { memset(s,0,sizeof(*s)); return -1; }
    return 0;
}
int settings_read(settings_state *s,uint32_t owner,settings_backend backend)
{
    s->valid=0;
    for (uint32_t i=0;i<s->count;++i)
        if (backend(owner,&s->items[i].section,&s->items[i].key,NULL,&s->items[i].value,0)<0)
            return E_ENGINE;
    if (s->revision==UINT32_MAX) return E_STATE;
    ++s->revision; s->owner=owner; s->valid=1;
    return 0;
}
int settings_apply(settings_state *s,uint32_t owner,const unsigned char *p,uint32_t n,settings_backend backend)
{
    if (n<8) return E_REQUEST;
    uint32_t count=wire_u32(p+4);
    if (!count || count>s->count || n!=8+8*count) return E_REQUEST;
    if (!s->valid || s->owner!=owner || wire_u32(p)!=s->revision) return E_STALE;
    unsigned seen[SETTINGS_MAX]={0},choice[SETTINGS_MAX]={0};
    for (uint32_t i=0;i<count;++i) {
        uint32_t index=wire_u32(p+8+8*i);
        int32_t value=(int32_t)wire_u32(p+12+8*i);
        if (index>=s->count || seen[index]) return E_REQUEST;
        settings_item *item=&s->items[index];
        uint32_t j=0;
        for (;j<item->choices && item->numbers[j]!=value;++j) {}
        if (j==item->choices) return E_REQUEST;
        seen[index]=1; choice[index]=j;
    }
    /* Recheck all originals before any Save; unknown/unchanged wire values survive. */
    for (uint32_t i=0;i<s->count;++i) {
        property_text latest={0};
        if (backend(owner,&s->items[i].section,&s->items[i].key,NULL,&latest,0)<0) {
            s->valid=0; return E_ENGINE;
        }
        if (!settings_text_equal(&latest,&s->items[i].value)) { s->valid=0; return E_STALE; }
    }
    s->valid=0; /* Any failure after here requires explicit READ; never auto-replay. */
    for (uint32_t i=0;i<s->count;++i) if (seen[i]) {
        settings_item *item=&s->items[i];
        if (backend(owner,&item->section,&item->key,&item->labels[choice[i]],NULL,0)<0)
            return E_UNCERTAIN;
    }
    if (backend(owner,NULL,NULL,NULL,NULL,1)<0) return E_UNCERTAIN;
    if (settings_read(s,owner,backend)) return E_UNCERTAIN;
    for (uint32_t i=0;i<s->count;++i) if (seen[i] &&
        !settings_text_equal(&s->items[i].value,&s->items[i].labels[choice[i]])) {
        s->valid=0; return E_UNCERTAIN;
    }
    return 0;
}
