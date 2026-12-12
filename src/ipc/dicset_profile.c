#include "dicset_profile.h"
#include <linux/limits.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define PROFILE_LIMIT (1024u * 1024u)
#define PROFILE_ENTRY_LIMIT 4096u
#define PROFILE_SECTION_LIMIT 128u
typedef struct entry { char *section, *key, *value; int quoted; struct entry *next; } entry;
typedef struct section_name { char *name; struct section_name *next; } section_name;
struct dicset_profile { entry *head; section_name *sections; size_t entries, section_count; };

static int valid_utf8(const unsigned char *s, size_t n)
{
    for (size_t i=0;i<n;) {
        unsigned c=s[i++]; if (!c) return 0;
        if (c<0x80) continue;
        unsigned need; uint32_t cp;
        if ((c&0xe0)==0xc0) { need=1; cp=c&31; if(cp<2)return 0; }
        else if ((c&0xf0)==0xe0) { need=2; cp=c&15; }
        else if ((c&0xf8)==0xf0) { need=3; cp=c&7; }
        else return 0;
        if (n-i<need) return 0;
        for(unsigned j=0;j<need;j++){unsigned d=s[i++];if((d&0xc0)!=0x80)return 0;cp=(cp<<6)|(d&63);}
        if ((need==2 && cp<0x800)||(need==3 && cp<0x10000)||cp>0x10ffff||(cp>=0xd800&&cp<=0xdfff))return 0;
    }
    return 1;
}
static char *copy(const char *s,size_t n)
{ char *p=malloc(n+1); if(p){memcpy(p,s,n);p[n]=0;} return p; }
static int canonical_suffix(const char *s,const char *prefix)
{
    size_t p=strlen(prefix),n=strlen(s);if(n<=p||memcmp(s,prefix,p))return 0;
    const unsigned char*q=(const unsigned char*)s+p;size_t r=n-p;
    return r==3&&q[0]==0xef&&q[1]==0xbc&&q[2]>=0x90&&q[2]<=0x99;
}
int dicset_profile_edict_key(const char *key)
{
    const char *prefix=NULL;
    if(!strncmp(key,"日本語辞書",strlen("日本語辞書")))prefix="日本語辞書";
    else if(!strncmp(key,"英語辞書",strlen("英語辞書")))prefix="英語辞書";
    if(!prefix)return 0;
    const unsigned char *s=(const unsigned char *)key+strlen(prefix);
    size_t n=strlen((const char *)s);
    if(!n||n%3)return 0;
    for(size_t i=0;i<n;i+=3)
        if(s[i]!=0xef||s[i+1]!=0xbc||s[i+2]<0x90||s[i+2]>0x99||
           (i==0&&s[i+2]==0x90))return 0;
    return 1;
}
static int target_key(const char *section,size_t sn,const char *key,size_t kn)
{
    char *s=copy(section,sn),*k=copy(key,kn);if(!s||!k){free(s);free(k);return 0;}
    int yes=canonical_suffix(s,"辞書セット")&&
        (canonical_suffix(k,"システム辞書")||!strcmp(k,"辞書セット名称")||!strcmp(k,"ユーザー辞書"));free(s);free(k);return yes;
}
static void clear(dicset_profile *p)
{ entry *e=p->head;while(e){entry *n=e->next;free(e->section);free(e->key);free(e->value);free(e);e=n;}section_name *s=p->sections;while(s){section_name*n=s->next;free(s->name);free(s);s=n;}free(p); }
static int add_section(dicset_profile *p,const char *s,size_t n)
{ if(p->section_count>=PROFILE_SECTION_LIMIT)return -1;for(section_name*x=p->sections;x;x=x->next)if(strlen(x->name)==n&&!memcmp(x->name,s,n))return -1;section_name*x=calloc(1,sizeof(*x));if(!x)return -1;x->name=copy(s,n);if(!x->name){free(x);return -1;}x->next=p->sections;p->sections=x;++p->section_count;return 0; }
static int add(dicset_profile *p,const char *section,size_t sn,const char *key,size_t kn,const char *value,size_t vn,int quoted)
{
    if(p->entries>=PROFILE_ENTRY_LIMIT)return -1;
    for(entry *e=p->head;e;e=e->next) if(strlen(e->section)==sn&&!memcmp(e->section,section,sn)&&strlen(e->key)==kn&&!memcmp(e->key,key,kn))return -1;
    entry *e=calloc(1,sizeof(*e));if(!e)return -1;
    e->section=copy(section,sn);e->key=copy(key,kn);e->value=copy(value,vn);e->quoted=quoted;
    if(!e->section||!e->key||!e->value){free(e->section);free(e->key);free(e->value);free(e);return -1;}
    e->next=p->head;p->head=e;++p->entries;return 0;
}
dicset_profile *dicset_profile_parse(const char *buf,size_t bytes)
{
    if(!buf||bytes>PROFILE_LIMIT||!valid_utf8((const unsigned char*)buf,bytes))return NULL;
    dicset_profile *p=calloc(1,sizeof(*p));if(!p)return NULL;
    char *section=NULL;size_t sn=0,pos=0;
    while(pos<bytes){size_t end=pos;while(end<bytes&&buf[end]!='\n')end++;size_t n=end-pos;if(n&&buf[pos+n-1]=='\r')n--;
        const char *line=buf+pos;pos=end<bytes?end+1:end;
        if(!n)continue;
        if(line[0]=='#'||line[0]==';')continue;
        if(line[0]=='['){if(n<3||line[n-1]!=']'||memchr(line+1,']',n-2)||memchr(line+1,'[',n-2)||add_section(p,line+1,n-2)<0)goto bad;
            free(section);sn=n-2;section=copy(line+1,sn);if(!section)goto bad;continue;}
        const char *eq=memchr(line,'=',n);if(!eq||!section||eq==line)goto bad;
        size_t kn=(size_t)(eq-line),vn=n-kn-1;const char *v=eq+1;
        if(memchr(line,'[',kn)||memchr(line,']',kn))goto bad;
        char *key_for_validation=copy(line,kn);
        if(!key_for_validation)goto bad;
        int known=target_key(section,sn,line,kn);
        free(key_for_validation);
        if(known&&memchr(v,'\\',vn))goto bad;
        int quoted=0;
        if(vn&&v[0]=='"'){
            if(vn<2||v[vn-1]!='"')goto bad;
            if(known&&memchr(v+1,'"',vn-2))goto bad;
            if(known&&kn==strlen("ユーザー辞書")&&!memcmp(line,"ユーザー辞書",kn))goto bad;
            v++;vn-=2;quoted=1;
        } else if(known&&memchr(v,'"',vn))goto bad;
        if(add(p,section,sn,line,kn,v,vn,quoted)<0)goto bad;
    }
    free(section);return p;
bad: free(section);clear(p);return NULL;
}
void dicset_profile_free(dicset_profile *p){if(p)clear(p);}
int dicset_profile_lookup(const dicset_profile *p,const char *section,const char *key,const char **out)
{
    if(!p||!section||!key||!out)return -1;
    if(!canonical_suffix(section,"辞書セット")||
       (!canonical_suffix(key,"システム辞書")&&strcmp(key,"辞書セット名称")))return -1;
    for(entry *e=p->head;e;e=e->next)if(!strcmp(e->section,section)&&!strcmp(e->key,key)){if(!*e->value)return 1;*out=e->value;return 0;}
    return 1;
}
int dicset_profile_candidate_key_alphabet(const dicset_profile *p)
{
    if(!p)return 0;
    const char *value=NULL;
    for(const entry *e=p->head;e;e=e->next)
        if(!strcmp(e->section,"入力・変換")&&!strcmp(e->key,"候補選択キー")) {
            value=e->value;break;
        }
    return value&&!strcmp(value,"英字");
}
static int safe_userdic_value(const char *value)
{
    if(!value||value[0]!='1'||value[1]!=',')return 0;
    const unsigned char *name=(const unsigned char *)value+2;
    size_t n=strlen((const char *)name);
    if(!n||n>NAME_MAX||name[0]=='.'||n<5||memcmp(name+n-4,".dic",4))return 0;
    for(size_t i=0;i<n;++i){unsigned char c=name[i];
        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='.'||c=='_'||c=='-'))return 0;
    }
    return 1;
}
int dicset_profile_userdic_value(const dicset_profile *p,const char *section,
                                 const char *actual,const char **out)
{
    if(!actual||strcmp(actual,"1,"))return 1;
    if(!out)return -1;
    if(!section||!canonical_suffix(section,"辞書セット"))return 1;
    if(!p)return -1;
    const char *value=NULL;
    for(entry *e=p->head;e;e=e->next)if(!strcmp(e->section,section)&&!strcmp(e->key,"ユーザー辞書")){
        value=e->value;break;
    }
    if(!value)return 1;
    if(!safe_userdic_value(value)||value[0]!='1'||value[1]!=',')return -1;
    *out=value;
    return 0;
}
/* Read back one verified codec-3 bitmask item as the exact ASCII bit string the
 * profile store holds. Only empirically confirmed pairs are recognized; other
 * pairs are unknown, never an excuse to invent a default. The nineteen entries
 * can appear together in one bulk Get, so the caller must keep all of them. */
static const struct { const char *key; size_t width; } bitmask_items[]={
    {"句読点モード",4},
    {"スペースキー全角入力",5},
    {"シフトスペースキー全角入力",5},
    {"固定入力確定優先",5},
    {"半角全角候補の自動追加",4},
    {"半角全角カタカナ候補の追加",2},
    {"半角全角英字候補の追加",2},
    {"半角全角数字候補の追加",2},
    {"半角全角記号候補の追加",2},
    {"後変換候補の追加",5},
    {"かな英字置換候補の追加",2},
    {"自動修復ローマ字",3},
    {"自動修復カナ",4},
    {"長音・句読点の自動置換",4},
    {"文語モードでのかな制限",3},
    {"句読点変換文字種",4},
    {"推測変換詳細モード",3},
    {"校正支援助詞連続",4},
    {"校正支援環境依存文字詳細",3},
};
int dicset_profile_bitmask_value(const dicset_profile *p,const char *section,
                                 const char *key,const char **out)
{
    if(!p||!section||!key||!out)return -1;
    if(strcmp(section,"入力・変換"))return 1;
    size_t width=0;
    for(size_t i=0;i<sizeof(bitmask_items)/sizeof(bitmask_items[0]);++i)
        if(!strcmp(key,bitmask_items[i].key)){width=bitmask_items[i].width;break;}
    if(!width)return 1;
    for(const entry *e=p->head;e;e=e->next) {
        if(strcmp(e->section,section)||strcmp(e->key,key))continue;
        const char *v=e->value;size_t n=strlen(v);
        if(n!=width)return -1;
        for(size_t i=0;i<n;++i)if(v[i]!='0'&&v[i]!='1')return -1;
        *out=v;
        return 0;
    }
    return 1;
}
int dicset_profile_prediction_frequency(const dicset_profile *p,
                                        const char *section,const char *key,
                                        const char **out)
{
    if(!p||!section||!key||!out)return -1;
    if(strcmp(section,"入力・変換")||
       strcmp(key,"推測変換候補の表示頻度"))return 1;
    for(const entry *e=p->head;e;e=e->next) {
        if(strcmp(e->section,section)||strcmp(e->key,key))continue;
        const char *v=e->value;
        if(v[0]<'0'||v[0]>'2'||v[1])return -1;
        *out=v;
        return 0;
    }
    return 1;
}
/* The stored threshold is canonical ASCII decimal 0..65535; "0" is valid and
 * means "show the next candidate immediately". A foreign section/key or a
 * missing entry is 1 (keep the LE value), and a malformed stored value is -1
 * without touching *out. Leading zeros, signs, whitespace, and overflow are
 * rejected so the GUI round-trip stays exact. */
int dicset_profile_candidate_count(const dicset_profile *p,const char *section,
                                   const char *key,const char **out)
{
    if(!p||!section||!key||!out)return -1;
    if(strcmp(section,"入力・変換")||
       strcmp(key,"次候補表示までの変換回数"))return 1;
    for(const entry *e=p->head;e;e=e->next) {
        if(strcmp(e->section,section)||strcmp(e->key,key))continue;
        const char *v=e->value;size_t n=strlen(v);
        if(!n||n>5||(n>1&&v[0]=='0'))return -1;
        unsigned value=0;
        for(size_t i=0;i<n;++i) {
            if(v[i]<'0'||v[i]>'9')return -1;
            value=value*10u+(unsigned)(v[i]-'0');
        }
        if(value>65535u)return -1;
        *out=v;
        return 0;
    }
    return 1;
}
/* The dictionary asset field is opaque read-only display data, not a path or
 * write authorization. Validate only its serialized field grammar. */
int dicset_profile_edict_value(const dicset_profile *p,const char *key,
                               const char **flag,const char **basename)
{
    if(!p||!key||!flag||!basename||!dicset_profile_edict_key(key))return 1;
    const entry *match=NULL;
    for(const entry *e=p->head;e;e=e->next)
        if(!strcmp(e->section,"辞書引き")&&!strcmp(e->key,key)){match=e;break;}
    if(!match)return 1;
    const char *v=match->value;
    if(!*v){*flag=v;*basename=v;return 0;}
    const char *comma=strchr(v,',');
    if(!comma)return -1;
    size_t flag_length=(size_t)(comma-v);
    if(!((flag_length==2&&!memcmp(v,"ON",2))||
         (flag_length==3&&!memcmp(v,"OFF",3))))return -1;
    if(strlen(comma)<3||comma[1]!='1'||comma[2]!=',')return -1;
    const char *name=comma+3;size_t n=strlen(name);
    if(!n||memchr(name,',',n))return -1;
    for(size_t i=0;i<n;i++)if((unsigned char)name[i]<0x20||(unsigned char)name[i]==0x7f)return -1;
    *flag=v;*basename=name;return 0;
}
static size_t fullwidth_digit(const unsigned char *s,unsigned *value)
{
    if(strlen((const char *)s)<3)return 0;
    if(s[0]!=0xef||s[1]!=0xbc||s[2]<0x90||s[2]>0x99)return 0;
    *value=(unsigned)(s[2]-0x90);
    return 3;
}
int dicset_profile_abbrev_key(const char *key)
{
    static const char prefix[]="システムデータ";
    size_t p=sizeof(prefix)-1;
    if(!key||strncmp(key,prefix,p))return 0;
    const unsigned char *s=(const unsigned char *)key+p;
    unsigned first=0,second=0;
    size_t n=fullwidth_digit(s,&first);
    if(!n)return 0;
    if(!s[n])return first>=1&&first<=9;
    size_t m=fullwidth_digit(s+n,&second);
    if(!m||s[n+m])return 0;
    unsigned number=first*10+second;
    return first>=1&&first<=3&&number>=10&&number<=30;
}
int dicset_profile_abbrev_basename_length(const char *value,size_t *out)
{
    if(!value||!out)return -1;
    const char *c1=strchr(value,',');
    if(!c1)return 1;
    const char *c2=strchr(c1+1,',');
    if(!c2)return 1;
    size_t flag_length=(size_t)(c1-value);
    if(!((flag_length==2&&!memcmp(value,"ON",2))||
         (flag_length==3&&!memcmp(value,"OFF",3)))||
       c2-c1!=2||c1[1]!='1')return 1;
    const char *base=c2+1,*end=strchr(base,',');
    *out=(size_t)((end?end:value+strlen(value))-base);
    return 0;
}
static int abbrev_key_bytes(const char *key,size_t length)
{
    char name[64];
    if(!length||length>=sizeof(name))return 0;
    memcpy(name,key,length);name[length]=0;
    return dicset_profile_abbrev_key(name);
}
int dicset_profile_scan_abbrev(const char *buf,size_t bytes,size_t limit)
{
    if(!buf)return 0;
    static const char section_name[]="省入力データ";
    int in_section=0;
    for(size_t pos=0;pos<bytes;) {
        size_t end=pos;
        while(end<bytes&&buf[end]!='\n')++end;
        size_t n=end-pos;
        if(n&&buf[pos+n-1]=='\r')--n;
        const char *line=buf+pos;
        pos=end<bytes?end+1:end;
        if(!n||line[0]=='#'||line[0]==';')continue;
        if(line[0]=='[') {
            in_section=n==sizeof(section_name)+1&&line[n-1]==']'&&
                !memcmp(line+1,section_name,sizeof(section_name)-1);
            continue;
        }
        if(!in_section)continue;
        const char *eq=memchr(line,'=',n);
        if(!eq||!abbrev_key_bytes(line,(size_t)(eq-line)))continue;
        const char *v=eq+1;size_t vn=n-(size_t)(v-line);
        if(vn>=2&&v[0]=='"'&&v[vn-1]=='"'){++v;vn-=2;}
        const char *c1=memchr(v,',',vn);
        if(!c1)continue;
        size_t left=vn-(size_t)(c1+1-v);
        const char *c2=memchr(c1+1,',',left);
        if(!c2)continue;
        size_t flag_length=(size_t)(c1-v);
        if(!((flag_length==2&&!memcmp(v,"ON",2))||
             (flag_length==3&&!memcmp(v,"OFF",3)))||
           c2-c1!=2||c1[1]!='1')continue;
        const char *base=c2+1;
        size_t remain=vn-(size_t)(base-v);
        const char *c3=memchr(base,',',remain);
        size_t basename_length=c3?(size_t)(c3-base):remain;
        if(basename_length>limit)return 1;
    }
    return 0;
}
static int bounded_field_text(const char *s,size_t n)
{
    for(size_t i=0;i<n;++i) {
        unsigned char c=(unsigned char)s[i];
        if(c<0x20||c==0x7f)return 0;
    }
    return 1;
}
/* Read compatibility for stored values with or without a trailing display
 * label; the Save path remains unchanged. A saved label is exposed only when
 * it passes the bounded display-name checks; a three-field or empty-label
 * value stays canonical ON|OFF,1,<basename>,. */
int dicset_profile_abbrev_value(const dicset_profile *p,const char *section,
                                const char *key,struct dicset_abbrev_fields *out)
{
    if(!out)return -1;
    out->failure=DICSET_ABBREV_ARGUMENT;
    out->field_count=0;
    if(!p||!section||!key)return -1;
    out->failure=DICSET_ABBREV_OK;
    if(strcmp(section,"省入力データ")||!dicset_profile_abbrev_key(key))return 1;
    const entry *match=NULL;
    for(const entry *e=p->head;e;e=e->next)
        if(!strcmp(e->section,section)&&!strcmp(e->key,key)){match=e;break;}
    if(!match)return 1;
    const char *v=match->value;
    out->flag=v;out->flag_length=0;out->basename=v;out->basename_length=0;
    out->label=v;out->label_length=0;
    if(*v){
        unsigned field_count=1;
        for(const char *s=v;*s;++s)
            if(*s==','){if(field_count<5)++field_count;else break;}
        out->field_count=field_count;
    }
    if(!*v)return 0;
    const char *c1=strchr(v,',');
    if(!c1){out->failure=DICSET_ABBREV_FIELDCOUNT;return -1;}
    const char *c2=strchr(c1+1,',');
    if(!c2){out->failure=DICSET_ABBREV_FIELDCOUNT;return -1;}
    /* The saved display label is optional on read: three-field values are read
     * with an empty label, four-field values keep it, five or more are capped
     * in `field_count` and rejected below. */
    const char *c3=strchr(c2+1,',');
    if(c3&&strchr(c3+1,',')){out->failure=DICSET_ABBREV_FIELDCOUNT;return -1;}
    size_t flag_length=(size_t)(c1-v);
    if(!((flag_length==2&&!memcmp(v,"ON",2))||
         (flag_length==3&&!memcmp(v,"OFF",3)))){out->failure=DICSET_ABBREV_FLAG;return -1;}
    if(c2-(c1+1)!=1||c1[1]!='1'){out->failure=DICSET_ABBREV_TYPE;return -1;}
    const char *basename=c2+1;
    const char *end=c3?c3:v+strlen(v);
    size_t basename_length=(size_t)(end-basename);
    if(!basename_length){out->failure=DICSET_ABBREV_BASENAME_EMPTY;return -1;}
    if(!bounded_field_text(basename,basename_length)){out->failure=DICSET_ABBREV_CONTROL;return -1;}
    if(basename_length>DICSET_ABBREV_BASENAME_MAX){out->failure=DICSET_ABBREV_BASENAME_LENGTH;return -1;}
    size_t label_length=0;
    if(c3){
        const char *label=c3+1;
        label_length=strlen(label);
        if(label_length>DICSET_ABBREV_LABEL_MAX){out->failure=DICSET_ABBREV_LABEL_LENGTH;return -1;}
        if(!valid_utf8((const unsigned char *)label,label_length)){out->failure=DICSET_ABBREV_CONTROL;return -1;}
        if(!bounded_field_text(label,label_length)){out->failure=DICSET_ABBREV_CONTROL;return -1;}
        out->label=label;out->label_length=label_length;
    }
    /* The genuine Save path joins the four fields in a 512-byte intermediate
     * buffer, so basename + label must stay at or below 505 UTF-8 bytes.
     * Compare by subtraction after the first bound so the sum cannot wrap. */
    if(label_length) {
        if(basename_length>DICSET_ABBREV_SAVE_TEXT_MAX){out->failure=DICSET_ABBREV_COMBINED_LENGTH;return -1;}
        if(label_length>DICSET_ABBREV_SAVE_TEXT_MAX-basename_length){out->failure=DICSET_ABBREV_COMBINED_LENGTH;return -1;}
    }
    out->flag=v;out->flag_length=flag_length;
    out->basename=basename;out->basename_length=basename_length;
    out->failure=DICSET_ABBREV_OK;
    return 0;
}

static int kigo_key(const char *key)
{
    return !strcmp(key,"半角記号指定文字")||
           !strcmp(key,"全角記号指定文字")||
           !strcmp(key,"学習記号指定文字");
}
static int kigo_inner_valid(const char *s,size_t n)
{
    if(n>48)return 0;
    for(size_t i=0;i<n;) {
        unsigned char c=(unsigned char)s[i];
        if(c<0x80) {
            if(c!=' '&&!((c>=0x21&&c<=0x2f)||(c>=0x3a&&c<=0x40)||
                         (c>=0x5b&&c<=0x60)||(c>=0x7b&&c<=0x7e)))return 0;
            ++i;continue;
        }
        static const unsigned char halfwidth[][3]={
            {0xef,0xbd,0xa1},{0xef,0xbd,0xa4},{0xef,0xbd,0xa5},
            {0xef,0xbd,0xa2},{0xef,0xbd,0xa3}
        };
        int found=0;
        if(n-i>=3)for(size_t j=0;j<sizeof(halfwidth)/sizeof(halfwidth[0]);++j)
            if(!memcmp(s+i,halfwidth[j],3)){i+=3;found=1;break;}
        if(!found)return 0;
    }
    return 1;
}
int dicset_profile_kigo_value(const dicset_profile *p,const char *section,
                              const char *key,const char **out,int *quoted)
{
    if(!p||!section||!key||!out||!quoted)return -1;
    if(strcmp(section,"入力・変換")||!kigo_key(key))return 1;
    for(const entry *e=p->head;e;e=e->next) {
        if(strcmp(e->section,section)||strcmp(e->key,key))continue;
        size_t n=strlen(e->value);
        if(!e->quoted||!kigo_inner_valid(e->value,n))return -1;
        *out=e->value;*quoted=1;return 0;
    }
    return 1;
}
