#define _GNU_SOURCE
#include "../host/le_host.h"
#include "../host/account.h"
#include "../host/native_store.h"
#include "../host/readonly_policy.h"
#include "../host/electronic_title.h"
#include "../ipc/wire.h"
#include "../ipc/aux_wire.h"
#include "../ipc/kana_save_policy.h"
#include "../ipc/dicset_profile.h"
#include "../ipc/native_save_policy.h"
#include "../ipc/rawdic_data.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <fcntl.h>
#include <linux/magic.h>
#include <limits.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

static int peer=-1;
static uint32_t request_id;
static int ipc_diag;
/* Narrow content-private electronic-dictionary diagnostics. A diagnostic
 * bundle compiles the default on; ordinary builds require ATOK_ELECTRONIC_DIAG
 * exactly "1" (or the existing broader ATOK_IPC_DIAG opt-in). */
static int electronic_diag;
static int electronic_diag_enabled(void)
{
#ifdef ATOK_ELECTRONIC_DIAG_DEFAULT
    return 1;
#else
    return ipc_diag || electronic_diag;
#endif
}
static uint32_t diag_type, diag_session;
/* Monotonic lifecycle metadata for ATOK_IPC_DIAG. Never contains input text. */
static uint64_t diag_started_ms;
static uint64_t diag_last_request_ms;
static uint32_t diag_last_type, diag_last_session, diag_last_length;
static uint32_t save_owner;
static int save_unknown;
static int save_expected_mode=-1;
static int allow_kana_save;
static int allow_native_save;
static int allow_dicut_initial_view;
static uint32_t native_save_owner;
static int native_save_pending;
static int native_property_pending;
static int fresh_store_attested;
/* Installed private native store settings capability. Only the explicit argv6
 * `--native-store ... --native-gui` launcher form sets this; no environment
 * variable can grant it. */
static int native_gui_enabled;
/* Installed private native store dictionary capability. Only the explicit
 * `--native-store ... --native-dicut` launcher form sets this; it is disjoint
 * from native_gui_enabled and no environment variable can grant it. */
static int native_dicut_enabled;
enum { ROLE_NORMAL=0, ROLE_PROPERTYAUX=1, ROLE_DICUT=2, ROLE_NATIVE_PROPERTYAUX=3,
       ROLE_NATIVE_DICUT=4 };
static unsigned char gui_role[HOST_SESSIONS];
/* Live settings propagation. After an authorized installed-native-GUI Main
 * Finish (0x0420000a) is acknowledged with the exact canonical 6-integer ACK,
 * the same canonical Finish is replayed internally to the pre-existing
 * ordinary input sessions so they adopt the saved settings in place, without
 * recreating or destroying their contexts. This is worker-internal only: no
 * wire type or client AUX_GET can reach it. */
#define REFRESH_FINISH_TOKEN 0x5eb007u
static int refresh_in_progress;
static int refresh_output_seen;
static int refresh_poison;
/* The narrow detail ensure is a state query, never an input operation.  Any
 * COMMIT/FORWARD callback observed while it runs is suppressed, never relayed
 * to the client, and fails the ensure closed. */
static int ensure_in_progress;
static int ensure_output_seen;
static uint32_t current_span_scope_id;
static int valid_wire_text(const atok_text *t);
static int text_equal(const atok_text *a,const atok_text *b);
static int recover_electronic_title(atok_text *name,const atok_text *path);
static int dictionary_query_in_progress;
static int dictionary_query_output_seen;
/* The prediction selection AUX event can emit a genuine LE commit, but only
 * that exact single candidate commit is authorized for IPC. Stage it until
 * the callback sequence and host result have both been validated. */
static int prediction_select_in_progress, prediction_select_output_bad;
static uint32_t prediction_select_session;
static UTFCHAR prediction_select_commit[32768];
static size_t prediction_select_commit_length;
static UTFCHAR prediction_select_expected[32768];
static size_t prediction_select_expected_length;
static int open_store_root(void)
{
    static const char *parts[]={"var","lib","iiim","le","atokx3"};
    int dir=open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
    if (dir<0) return -1;
    for (size_t i=0;i<sizeof(parts)/sizeof(parts[0]);++i) {
        int next=openat(dir,parts[i],O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
        if (next<0) { close(dir); return -1; }
        struct stat st;
        if (fstat(next,&st)<0 || !S_ISDIR(st.st_mode)) { close(next); close(dir); errno=ENOTDIR; return -1; }
        close(dir); dir=next;
    }
    return dir;
}
static int attest_fresh_store(void)
{
    struct statfs fs; struct stat st;
    int root=open_store_root();
    if (root<0) return 0;
    if (fstat(root,&st)<0 || st.st_uid!=geteuid() || fstatfs(root,&fs)<0 ||
        (unsigned long)fs.f_type!=(unsigned long)TMPFS_MAGIC) { close(root); return 0; }
    int users=openat(root,"users",O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW); int saved=errno; close(root);
    if (users<0) return saved==ENOENT;
    if (fstat(users,&st)<0 || !S_ISDIR(st.st_mode) || st.st_uid!=geteuid() || (st.st_mode&077)) { close(users); return 0; }
    const char *user_name=host_account_name();
    if (!user_name) { close(users); return 0; }
    int probe=openat(users,user_name,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW); saved=errno; close(users);
    if (probe<0) return saved==ENOENT;
    if (fstat(probe,&st)<0 || !S_ISDIR(st.st_mode) || st.st_uid!=geteuid() || (st.st_mode&077)) { close(probe); return 0; }
    int fd=openat(probe,"atokx3.aen",O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    int absent=fd<0 && errno==ENOENT; if (fd>=0) close(fd); close(probe); return absent;
}
static int gui_session(uint32_t id)
{
    for (int i=0;i<HOST_SESSIONS;++i) { host_session *s=host_slot(i); if (s && s->id==id) return gui_role[i]==ROLE_PROPERTYAUX; }
    return 0;
}
static int native_gui_session(uint32_t id)
{
    for (int i=0;i<HOST_SESSIONS;++i) { host_session *s=host_slot(i); if (s && s->id==id) return gui_role[i]==ROLE_NATIVE_PROPERTYAUX; }
    return 0;
}
static int dicut_session(uint32_t id)
{
    for (int i=0;i<HOST_SESSIONS;++i) { host_session *s=host_slot(i); if (s && s->id==id) return gui_role[i]==ROLE_DICUT; }
    return 0;
}
static int native_dicut_session(uint32_t id)
{
    for (int i=0;i<HOST_SESSIONS;++i) { host_session *s=host_slot(i); if (s && s->id==id) return gui_role[i]==ROLE_NATIVE_DICUT; }
    return 0;
}
static int ordinary_session(uint32_t id)
{
    for (int i=0;i<HOST_SESSIONS;++i) {
        host_session *s=host_slot(i);
        if (s && s->id==id) return gui_role[i]==ROLE_NORMAL;
    }
    return 0;
}
static int read_profile_file(int root,dicset_profile **out)
{
    /* root is an already validated private directory fd. Re-check owner/mode for
     * the whole users/<account>/atokx3.aen chain, then race-check the read. */
    struct stat st;
    if (fstat(root,&st)<0 || !S_ISDIR(st.st_mode) || st.st_uid!=geteuid() || (st.st_mode&0022)) return -1;
    int users=openat(root,"users",O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
    if (users<0) return -1;
    if (fstat(users,&st)<0 || !S_ISDIR(st.st_mode) || st.st_uid!=geteuid() || (st.st_mode&077)) { close(users); return -1; }
    const char *user_name=host_account_name();
    if (!user_name) { close(users); return -1; }
    int probe=openat(users,user_name,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW); close(users);
    if (probe<0) return -1;
    if (fstat(probe,&st)<0 || !S_ISDIR(st.st_mode) || st.st_uid!=geteuid() || (st.st_mode&077)) { close(probe); return -1; }
    int fd=openat(probe,"atokx3.aen",O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if (fd<0) { close(probe); return -1; }
    if (fstat(fd,&st)<0 || !S_ISREG(st.st_mode) || st.st_uid!=geteuid() || st.st_nlink!=1 ||
        (st.st_mode&077) || st.st_size<0 || st.st_size>1048576) { close(fd); close(probe); return -1; }
    size_t size=(size_t)st.st_size; char *buf=malloc(size ? size : 1); if (!buf) { close(fd); close(probe); return -1; }
    size_t used=0; while (used<size) { ssize_t n=read(fd,buf+used,size-used); if (n<0 && errno==EINTR) continue; if (n<=0) { free(buf); close(fd); close(probe); return -1; } used+=(size_t)n; }
    struct stat after,pathst; if (fstat(fd,&after)<0 || after.st_dev!=st.st_dev || after.st_ino!=st.st_ino || after.st_size!=st.st_size ||
        after.st_mtim.tv_sec!=st.st_mtim.tv_sec || after.st_mtim.tv_nsec!=st.st_mtim.tv_nsec ||
        after.st_ctim.tv_sec!=st.st_ctim.tv_sec || after.st_ctim.tv_nsec!=st.st_ctim.tv_nsec ||
        fstatat(probe,"atokx3.aen",&pathst,AT_SYMLINK_NOFOLLOW)<0 || pathst.st_dev!=st.st_dev || pathst.st_ino!=st.st_ino ||
        pathst.st_size!=st.st_size || pathst.st_mtim.tv_sec!=st.st_mtim.tv_sec || pathst.st_mtim.tv_nsec!=st.st_mtim.tv_nsec ||
        pathst.st_ctim.tv_sec!=st.st_ctim.tv_sec || pathst.st_ctim.tv_nsec!=st.st_ctim.tv_nsec) { free(buf); close(fd); close(probe); return -1; }
    close(fd); close(probe); *out=dicset_profile_parse(buf,size); free(buf); return *out ? 0 : -1;
}
static int read_profile(dicset_profile **out,int native)
{
    *out=NULL;
    if (native) {
        /* Read the private store the real LE writes, not the legacy path. */
        int root=host_native_store_dup();
        if (root<0) return -1;
        int rc=read_profile_file(root,out);
        close(root); return rc;
    }
    int root=open_store_root();
    if (root<0) return -1;
    struct stat st; struct statfs fs;
    if (fstat(root,&st)<0 || !S_ISDIR(st.st_mode) || st.st_uid!=geteuid() || (st.st_mode&0022) || fstatfs(root,&fs)<0 ||
        (unsigned long)fs.f_type!=(unsigned long)TMPFS_MAGIC) { close(root); return -1; }
    int rc=read_profile_file(root,out);
    close(root); return rc;
}
static char *utf8_from_units(const uint16_t *s,size_t n)
{
    if (n>32768) return NULL;
    char *out=malloc(4*n+1); if (!out) return NULL; size_t k=0;
    for (size_t i=0;i<n;++i) { uint32_t c=s[i]; if (!c) { free(out); return NULL; }
        if (c>=0xd800 && c<=0xdbff) { if (++i>=n || s[i]<0xdc00 || s[i]>0xdfff) { free(out); return NULL; } c=0x10000+((c-0xd800)<<10)+(s[i]-0xdc00); }
        else if (c>=0xdc00 && c<=0xdfff) { free(out); return NULL; }
        if (c<0x80) out[k++]=(char)c;
        else if (c<0x800) { out[k++]=0xc0|(c>>6); out[k++]=0x80|(c&63); }
        else if (c<0x10000) { out[k++]=0xe0|(c>>12); out[k++]=0x80|((c>>6)&63); out[k++]=0x80|(c&63); }
        else { out[k++]=0xf0|(c>>18); out[k++]=0x80|((c>>12)&63); out[k++]=0x80|((c>>6)&63); out[k++]=0x80|(c&63); }
    }
    out[k]=0; return out;
}
static uint16_t *utf8_to_units(const char *s,uint32_t *length)
{
    size_t n=strlen(s); if (n>65536) return NULL;
    uint16_t *out=malloc((n+1)*sizeof(*out)); if (!out) return NULL;
    size_t i=0,u=0;
    while(i<n){
        unsigned char c=(unsigned char)s[i++]; uint32_t cp; unsigned need;
        if(c<0x80){cp=c;need=0;}
        else if((c&0xe0)==0xc0){cp=c&31;need=1;}
        else if((c&0xf0)==0xe0){cp=c&15;need=2;}
        else if((c&0xf8)==0xf0){cp=c&7;need=3;}
        else {free(out);return NULL;}
        for(unsigned j=0;j<need;++j){if(i>=n){free(out);return NULL;}unsigned char d=(unsigned char)s[i++];if((d&0xc0)!=0x80){free(out);return NULL;}cp=(cp<<6)|(d&63);}
        if((need==1&&cp<0x80)||(need==2&&cp<0x800)||(need==3&&cp<0x10000)||cp>0x10ffff||(cp>=0xd800&&cp<=0xdfff)){free(out);return NULL;}
        if(cp<0x10000)out[u++]=(uint16_t)cp;
        else {if(u+2>32768){free(out);return NULL;}cp-=0x10000;out[u++]=(uint16_t)(0xd800+(cp>>10));out[u++]=(uint16_t)(0xdc00+(cp&1023));}
        if(u>32768){free(out);return NULL;}
    }
    if(!u){free(out);return NULL;}
    *length=(uint32_t)u;return out;
}
static int units_name_eq(const aux_value *v,const char *name)
{
    uint32_t n=0;uint16_t *u=utf8_to_units(name,&n);
    if(!u)return 0;
    int equal=n==v->length&&(n==0||(v->units&&!memcmp(v->units,u,(size_t)n*sizeof(uint16_t))));
    free(u);return equal;
}
static int units_same(const aux_value *a,const aux_value *b)
{
    return a->length==b->length&&
        (a->length==0||(a->units&&b->units&&!memcmp(a->units,b->units,(size_t)a->length*sizeof(uint16_t))));
}
static const char *bitmask_key_name(const aux_value *key)
{
    if(units_name_eq(key,"句読点モード"))return "句読点モード";
    if(units_name_eq(key,"スペースキー全角入力"))return "スペースキー全角入力";
    return NULL;
}
/* Overlay the live profile's verified codec-3 bitmask text over the LE reply
 * for the two empirically confirmed items only. The engine's per-context
 * ATOKOPENPARM image is never seeded in this runtime, so LE renders these
 * masks as all-ones regardless of the store; the store is what the engine
 * reloads at restart, so it is the correct answer for the GUI. Only an
 * authorized GUI role may reach this; every other request and every
 * unrecognised key passes through byte-for-byte. */
static int bitmask_get_reply(uint32_t sid,const uint32_t *request,uint32_t ni,uint32_t ns,
                             aux_value *input,uint32_t out_ni,uint32_t out_ns,uint32_t *ints,
                             aux_value *values,unsigned *emitted,uint16_t **allocated)
{
    if(ni!=5||ns<2||request[0]!=5||request[1]!=ns||request[4]!=ns-1)return 0;
    uint32_t keycount=request[4];
    if(!units_name_eq(&input[0],"入力・変換"))return 0;
    int targeted=0;
    for(uint32_t i=0;i<keycount;++i)if(bitmask_key_name(&input[1+i]))targeted=1;
    if(!targeted)return 0;
    /* Correlate the reply against the request before trusting any value: the
     * section, every key name and its order, the token and all counts must
     * match, and the request must not name a key twice. */
    if(out_ni!=7||out_ns!=1+2*keycount||
       ints[0]!=7||ints[1]!=out_ns||ints[2]!=0x04300003u||ints[3]!=request[3]||
       ints[4]!=1||ints[5]!=0||ints[6]!=keycount)return -1;
    if(!units_same(&values[0],&input[0]))return -1;
    for(uint32_t i=0;i<keycount;++i) {
        if(!units_same(&values[2*i+1],&input[1+i]))return -1;
        for(uint32_t j=0;j<i;++j)if(units_same(&input[1+j],&input[1+i]))return -1;
    }
    dicset_profile *profile=NULL;
    if(read_profile(&profile,native_gui_session(sid))<0)return -1;
    *emitted=0;
    int result=1;
    for(uint32_t i=0;i<keycount;++i) {
        const char *name=bitmask_key_name(&input[1+i]);
        if(!name)continue;
        const char *value=NULL;
        int found=dicset_profile_bitmask_value(profile,"入力・変換",name,&value);
        if(found<0){result=-1;break;}
        if(found>0)continue; /* whitelisted but absent: keep the LE value */
        uint32_t length=0;uint16_t *units=utf8_to_units(value,&length);
        if(!units||*emitted>=2){free(units);result=-1;break;}
        values[2*i+2].units=units;
        values[2*i+2].length=length;
        allocated[(*emitted)++]=units;
    }
    dicset_profile_free(profile);
    return result;
}
static int edict_get_reply(uint32_t sid,const uint32_t *request,uint32_t ni,uint32_t ns,
                           aux_value *input,uint32_t out_ni,uint32_t out_ns,uint32_t *ints,
                           aux_value *values,unsigned *emitted,uint16_t **allocated)
{
    *emitted=0;
    if(ni!=5||ns<2||request[0]!=5||request[1]!=ns||request[2]!=0x04200003||
       request[4]!=ns-1||!units_name_eq(&input[0],"辞書引き"))return 0;
    int targeted=0;
    for(uint32_t i=1;i<ns;i++){
        char *key=utf8_from_units(input[i].units,input[i].length);if(!key)return -1;
        if(dicset_profile_edict_key(key))targeted=1;
        free(key);
    }
    if(!targeted)return 0;
    /* Correlate the complete actual reply, including the request token and every
     * key in order. Do not interpret reply values until all names are trusted. */
    if(out_ni!=7||out_ns!=2*ns-1||ints[0]!=7||ints[1]!=out_ns||ints[2]!=0x04300003||
       ints[3]!=request[3]||ints[4]!=1||ints[5]!=0||ints[6]!=ns-1)return -1;
    if(!units_same(&values[0],&input[0]))return -1;
    for(uint32_t i=1;i<ns;i++) {
        if(!units_same(&values[2*i-1],&input[i]))return -1;
        for(uint32_t j=1;j<i;j++)if(units_same(&input[i],&input[j]))return -1;
    }
    dicset_profile *profile=NULL;
    if(read_profile(&profile,native_gui_session(sid))<0)return -1;
    for(uint32_t i=1;i<ns;i++){
        char *key=utf8_from_units(input[i].units,input[i].length);if(!key){dicset_profile_free(profile);return -1;}
        const char *flag=NULL,*base=NULL;
        int recognized=dicset_profile_edict_value(profile,key,&flag,&base);
        if(recognized<0){free(key);dicset_profile_free(profile);return -1;}
        if(!recognized){
            if(!*flag){ values[2*i].units=NULL; values[2*i].length=0; free(key); continue; }
            const char *flag_text=!strncmp(flag,"OFF,",4)?"OFF":"ON";
            size_t wire_size=strlen(flag_text)+strlen(base)+5;
            char *wire=malloc(wire_size);
            if(!wire||*emitted>=ns-1){free(wire);free(key);dicset_profile_free(profile);return -1;}
            int n=snprintf(wire,wire_size,"%s,1,%s,",flag_text,base);
            if(n<0||(size_t)n>=wire_size){free(wire);free(key);dicset_profile_free(profile);return -1;}
            uint32_t length=0;uint16_t *units=utf8_to_units(wire,&length);
            free(wire);
            if(!units){free(key);dicset_profile_free(profile);return -1;}
            values[2*i].units=units;values[2*i].length=length;allocated[(*emitted)++]=units;
        }
        free(key);
    }
    dicset_profile_free(profile);return 0;
}
/* Last live-profile overlay failure kind, set on its failure path so the
 * overlay helpers keep their plain int returns: abbrev_profile (the store file
 * is unreadable or untrusted), abbrev_value (bad saved-value grammar or
 * materialization) or the default abbrev_reply (correlation). Single-threaded
 * worker; each helper resets it on entry. */
static const char *overlay_failure_reason;
/* Optional fixed second field for reason=abbrev_value only. Reset on every
 * abbrev_get_reply entry so a previous rejection cannot leak onto a later
 * call; readonly_end and every other reason must not carry it. */
static const char *overlay_failure_detail;
/* Field count (1..5, saturated) for detail=fieldcount only; 0 when absent.
 * Bounded integer metadata, never value text. Reset on every call. */
static unsigned overlay_failure_field_count;
/* Map the parser's rejection enum to the fixed diagnostic metadata. OK and
 * ARGUMENT are not per-value rejections here, so they stay internal. */
static const char *abbrev_failure_detail(enum dicset_abbrev_failure failure)
{
    switch(failure) {
    case DICSET_ABBREV_FIELDCOUNT: return "fieldcount";
    case DICSET_ABBREV_FLAG: return "flag";
    case DICSET_ABBREV_TYPE: return "type";
    case DICSET_ABBREV_BASENAME_EMPTY: return "basename_empty";
    case DICSET_ABBREV_CONTROL: return "control";
    case DICSET_ABBREV_OK:
    case DICSET_ABBREV_ARGUMENT:
    default: return "internal";
    }
}
/* Read back the live saved 省入力データ system slots in the genuine Ar-reader
 * form. LE's per-context Ar block can carry non-NULL empty path slots, which
 * suppress its INI fallback and render all 30 slots empty; the store is what
 * the engine reloads, so it is the correct GUI answer. Only authorized GUI
 * roles reach this, only the exact section and canonical ３０ keys are
 * considered, and every other key/value in the reply is left untouched. */
static int abbrev_get_reply(uint32_t sid,const uint32_t *request,uint32_t ni,uint32_t ns,
                            aux_value *input,uint32_t out_ni,uint32_t out_ns,uint32_t *ints,
                            aux_value *values,unsigned *emitted,uint16_t **allocated)
{
    overlay_failure_reason="abbrev_reply"; /* correlation failures are the default */
    overlay_failure_detail=NULL;
    overlay_failure_field_count=0;
    *emitted=0;
    if(ni!=5||ns<2||request[0]!=5||request[1]!=ns||request[2]!=0x04200003u||
       request[4]!=ns-1||!units_name_eq(&input[0],"省入力データ"))return 0;
    int targeted=0;
    for(uint32_t i=1;i<ns;i++) {
        char *key=utf8_from_units(input[i].units,input[i].length);
        if(!key)return -1;
        if(dicset_profile_abbrev_key(key))targeted=1;
        free(key);
    }
    if(!targeted)return 0;
    /* Correlate the whole reply before trusting any value; the token is an
     * arbitrary u32 echo and must never be assumed to have a fixed value. */
    if(out_ni!=7||out_ns!=2*ns-1||ints[0]!=7||ints[1]!=out_ns||ints[2]!=0x04300003u||
       ints[3]!=request[3]||ints[4]!=1||ints[5]!=0||ints[6]!=ns-1)return -1;
    if(!units_same(&values[0],&input[0]))return -1;
    for(uint32_t i=1;i<ns;i++) {
        if(!units_same(&values[2*i-1],&input[i]))return -1;
        for(uint32_t j=1;j<i;j++)if(units_same(&input[i],&input[j]))return -1;
    }
    dicset_profile *profile=NULL;
    overlay_failure_reason="abbrev_profile"; /* file-level: unreadable or untrusted */
    if(read_profile(&profile,native_gui_session(sid))<0)return -1;
    overlay_failure_reason="abbrev_value"; /* value-grammar / materialization */
    for(uint32_t i=1;i<ns;i++) {
        char *key=utf8_from_units(input[i].units,input[i].length);
        if(!key){dicset_profile_free(profile);return -1;}
        if(!dicset_profile_abbrev_key(key)){free(key);continue;}
        struct dicset_abbrev_fields saved;
        saved.failure=DICSET_ABBREV_ARGUMENT; /* conservative internal if unset */
        saved.field_count=0;
        int found=dicset_profile_abbrev_value(profile,"省入力データ",key,&saved);
        if(found<0){overlay_failure_detail=abbrev_failure_detail(saved.failure);if(!strcmp(overlay_failure_detail,"fieldcount"))overlay_failure_field_count=saved.field_count;free(key);dicset_profile_free(profile);return -1;}
        if(found==0) {
            if(!saved.flag_length&&!saved.basename_length) {
                /* An explicit empty store value replaces even a stale LE value. */
                values[2*i].units=NULL;values[2*i].length=0;
            } else if(saved.flag_length&&saved.basename_length) {
                const char *flag=saved.flag_length==3?"OFF":"ON";
                size_t wire_size=strlen(flag)+saved.basename_length+5;
                char *wire=malloc(wire_size);
                if(!wire){free(key);dicset_profile_free(profile);overlay_failure_reason="allocation";return -1;}
                if(*emitted>=ns-1){overlay_failure_detail="materialize";free(wire);free(key);dicset_profile_free(profile);return -1;}
                int n=snprintf(wire,wire_size,"%s,1,%.*s,",flag,(int)saved.basename_length,saved.basename);
                if(n<0||(size_t)n>=wire_size){overlay_failure_detail="materialize";free(wire);free(key);dicset_profile_free(profile);return -1;}
                uint32_t length=0;uint16_t *units=utf8_to_units(wire,&length);
                free(wire);
                if(!units){overlay_failure_detail="materialize";free(key);dicset_profile_free(profile);return -1;}
                values[2*i].units=units;values[2*i].length=length;allocated[(*emitted)++]=units;
            } else { overlay_failure_detail="materialize";free(key);dicset_profile_free(profile);return -1; }
        }
        free(key);
    }
    dicset_profile_free(profile);return 0;
}
static int dicset_get_reply(uint32_t sid,const uint32_t *request,uint32_t ni,uint32_t ns,
                            aux_value *input,uint32_t out_ni,uint32_t out_ns,uint32_t *ints,
                            aux_value *values,unsigned *emitted,uint16_t **allocated)
{
    overlay_failure_reason=NULL;
    *emitted=0;
    if (ni!=5 || ns<2 || request[0]!=5 || request[1]!=ns || request[2]!=0x04200003 || request[4]!=ns-1) return 0;
    char *section=utf8_from_units(input[0].units,input[0].length);
    if(!section)return -1;
    dicset_profile *profile=NULL;
    /* A failed read for the abbreviation section is classified there; other
     * sections keep this overlay's default reason. The read itself is
     * unchanged and still fails closed for every section. */
    if(read_profile(&profile,native_gui_session(sid))<0){
        if(units_name_eq(&input[0],"省入力データ"))overlay_failure_reason="abbrev_profile";
        free(section);return -1;
    }
    const char *probe=NULL;
    if(dicset_profile_lookup(profile,section,"辞書セット名称",&probe)<0){free(section);dicset_profile_free(profile);return 0;}
    int targeted=0;
    for(uint32_t i=1;i<ns;i++) {
        char *key=utf8_from_units(input[i].units,input[i].length);
        if(!key){free(section);dicset_profile_free(profile);return -1;}
        if(!strcmp(key,"辞書セット名称")||!strcmp(key,"ユーザー辞書")||
           dicset_profile_lookup(profile,section,key,&probe)>=0)targeted=1;
        free(key);
    }
    if(!targeted){free(section);dicset_profile_free(profile);return 0;}
    if(out_ni!=7||out_ns!=2*ns-1||ints[0]!=7||ints[1]!=out_ns||
       ints[2]!=request[2]+0x00100000||ints[3]!=request[3]||ints[4]!=1||ints[5]!=0||ints[6]!=ns-1) {
        free(section);dicset_profile_free(profile);return -1;
    }
    for(uint32_t i=0;i<out_ns;i++)if(!values[i].units&&values[i].length){free(section);dicset_profile_free(profile);return -1;}
    if(!units_same(&values[0],&input[0])){free(section);dicset_profile_free(profile);return -1;}
    for(uint32_t i=0;i<ns-1;i++) {
        if(!units_same(&values[2*i+1],&input[i+1])){free(section);dicset_profile_free(profile);return -1;}
        for(uint32_t j=0;j<i;j++)if(units_same(&input[i+1],&input[j+1])){free(section);dicset_profile_free(profile);return -1;}
    }
    for (uint32_t i=0;i<ns-1;++i) {
        char *key=utf8_from_units(input[i+1].units,input[i+1].length); const char *value=NULL;
        if (!key) { free(section); dicset_profile_free(profile); return -1; }
        int found=dicset_profile_lookup(profile,section,key,&value);
        if(found>=0&&!strcmp(key,"辞書セット名称")){
            int empty_actual=values[2*i+2].length==0 ||
                (values[2*i+2].length==2&&values[2*i+2].units&&
                 values[2*i+2].units[0]=='"'&&values[2*i+2].units[1]=='"');
            if(empty_actual&&found==0&&value&&*value){
                uint32_t title_length=0;uint16_t *title=utf8_to_units(value,&title_length);
                if(!title){free(key);free(section);dicset_profile_free(profile);return -1;}
                values[2*i+2].units=title;values[2*i+2].length=title_length;allocated[(*emitted)++]=title;
            }
        } else if(!strcmp(key,"ユーザー辞書")) {
            if(values[2*i+2].length==2 && values[2*i+2].units &&
               values[2*i+2].units[0]=='1' && values[2*i+2].units[1]==',') {
                const char *userdic_value=NULL;
                int userdic_found=dicset_profile_userdic_value(profile,section,"1,",&userdic_value);
                if(userdic_found<0) { free(key); free(section); dicset_profile_free(profile); return -1; }
                if(userdic_found==0) {
                    uint32_t userdic_length=0;
                    uint16_t *userdic_units=utf8_to_units(userdic_value,&userdic_length);
                    if(!userdic_units) { free(key); free(section); dicset_profile_free(profile); return -1; }
                    values[2*i+2].units=userdic_units;
                    values[2*i+2].length=userdic_length;
                    allocated[(*emitted)++]=userdic_units;
                }
            }
        } else if(found>=0) {
            if (found==0 && value && *value && !values[2*i+2].length) {
                size_t n=strlen(value); uint16_t *units=malloc((n+1)*sizeof(*units)); if (!units) { free(key); free(section); dicset_profile_free(profile); return -1; }
                size_t u=0;
                for (size_t j=0;j<n;) { unsigned char c=value[j++]; uint32_t cp; unsigned need;
                    if (c<0x80) { cp=c; need=0; } else if ((c&0xe0)==0xc0) { cp=c&31; need=1; } else if ((c&0xf0)==0xe0) { cp=c&15; need=2; } else if ((c&0xf8)==0xf0) { cp=c&7; need=3; } else { free(units); free(key); free(section); dicset_profile_free(profile); return -1; }
                    for (unsigned x=0;x<need;++x) { if (j>=n) { free(units); free(key); free(section); dicset_profile_free(profile); return -1; } unsigned char d=value[j++]; if (!d || (d&0xc0)!=0x80) { free(units); free(key); free(section); dicset_profile_free(profile); return -1; } cp=(cp<<6)|(d&63); }
                    if ((cp<0x80 && need) || (cp<0x800 && need>1) || (cp<0x10000 && need>2) || cp>0x10ffff || (cp>=0xd800 && cp<=0xdfff)) { free(units); free(key); free(section); dicset_profile_free(profile); return -1; }
                    if (cp<0x10000) units[u++]=(uint16_t)cp; else { cp-=0x10000; units[u++]=0xd800+(cp>>10); units[u++]=0xdc00+(cp&1023); }
                }
                values[2*i+2].units=units; values[2*i+2].length=(uint32_t)u;
                allocated[(*emitted)++]=units;
            }
        }
        free(key);
    }
    free(section); dicset_profile_free(profile); (void)sid; return 0;
}
static const char *type_name(uint32_t type)
{
    switch (type) {
    case W_CREATE: return "CREATE"; case W_CREATE_GUI: return "CREATE_GUI"; case W_FOCUS: return "FOCUS";
    case W_KEY: return "KEY"; case W_LOOKUP: return "LOOKUP";
    case W_DESTROY: return "DESTROY"; case W_STATE: return "STATE";
    case W_STOP: return "STOP"; case W_AUX_GET: return "AUX_GET"; case W_AUX_SAVE: return "AUX_SAVE"; case W_NATIVE_SAVE: return "NATIVE_SAVE";
    case W_CREATE_DICUT: return "CREATE_DICUT"; case W_DICUT_INITIAL: return "DICUT_INITIAL"; case W_DICUT_SET: return "DICUT_SET";
    case W_CREATE_NATIVE_GUI: return "CREATE_NATIVE_GUI";
    case W_CREATE_NATIVE_DICUT: return "CREATE_NATIVE_DICUT";
    case W_GET_DETAIL: return "GET_DETAIL";
    case W_ENSURE_DETAIL: return "ENSURE_DETAIL";
    case W_QUERY_DICTIONARIES: return "QUERY_DICTIONARIES";
    case W_SEARCH_DICTIONARY: return "SEARCH_DICTIONARY";
    case W_DICTIONARIES_REPLY: return "DICTIONARIES_REPLY";
    case W_DICTIONARY_SEARCH_REPLY: return "DICTIONARY_SEARCH_REPLY";
    case W_QUERY_PREDICTION: return "QUERY_PREDICTION";
    case W_SELECT_PREDICTION: return "SELECT_PREDICTION";
    case W_PREDICTION_REPLY: return "PREDICTION_REPLY";
    case W_QUERY_EXPLAIN: return "QUERY_EXPLAIN";
    case W_EXPLAIN_REPLY: return "EXPLAIN_REPLY";
    case W_SNAPSHOT: return "SNAPSHOT"; case W_COMMIT: return "COMMIT";
    case W_FORWARD: return "FORWARD"; case W_ERROR: return "ERROR";
    case W_DONE: return "DONE"; case W_AUX_REPLY: return "AUX_REPLY";
    default: return "UNKNOWN";
    }
}
static uint64_t monotonic_ms(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC,&ts)<0) return 0;
    return (uint64_t)ts.tv_sec*1000u+(uint64_t)ts.tv_nsec/1000000u;
}
static void diag(const char *stage, long result)
{
    if (ipc_diag) {
        uint64_t now=monotonic_ms();
        uint64_t uptime=diag_started_ms && now>=diag_started_ms ? now-diag_started_ms : 0;
        uint64_t last=diag_last_request_ms && diag_last_request_ms>=diag_started_ms ?
            diag_last_request_ms-diag_started_ms : 0;
        fprintf(stderr,
            "IPC_DIAG stage=%s at_ms=%llu last_request_ms=%llu idle_ms=%llu "
            "request=%u session=%u type=%s last_type=%s last_session=%u "
            "last_length=%u result=%ld errno=%d\n",
            stage,(unsigned long long)uptime,(unsigned long long)last,
            (unsigned long long)(diag_last_request_ms ? now-diag_last_request_ms : 0),
            request_id,diag_session,type_name(diag_type),type_name(diag_last_type),
            diag_last_session,diag_last_length,result,errno);
        fflush(stderr);
    }
}
static void send_message(uint32_t type,uint32_t session,const void *data,uint32_t n)
{
    int rc=wire_send(peer,type,request_id,session,data,n);
    if (type==W_DONE) diag("done_send",rc);
    if (rc<0) {
        diag("send_error",rc);
        fputs("IPC send failed\n",stderr); _Exit(10);
    }
}
#define AUDIO_MAX_BYTES (4u*1024u*1024u)
#define AUDIO_CHUNK_BYTES 65536u
static inline int send_audio_chunks(uint32_t sid,const char *dictionary_id,uint32_t key,
                             uint32_t format,const unsigned char *data,size_t length)
{
    if(!dictionary_id||!data||!length||length>AUDIO_MAX_BYTES||
       (format!=16&&format!=17))return -1;
    size_t id_length=strlen(dictionary_id);
    if(!id_length||id_length>64)return -1;
    for(size_t i=0;i<id_length;i++)
        if((dictionary_id[i]<'a'||dictionary_id[i]>'z')&&
           (dictionary_id[i]<'A'||dictionary_id[i]>'Z')&&
           (dictionary_id[i]<'0'||dictionary_id[i]>'9')&&dictionary_id[i]!=':'&&dictionary_id[i]!='_'&&dictionary_id[i]!='-')return -1;
    unsigned char payload[8+2*64+20+AUDIO_CHUNK_BYTES];
    size_t base=0;
    wire_put(payload+base,1);base+=4;
    wire_put(payload+base,(uint32_t)id_length);base+=4;
    for(size_t i=0;i<id_length;i++){payload[base++]=0;payload[base++]=(unsigned char)dictionary_id[i];}
    wire_put(payload+base,key);base+=4;
    wire_put(payload+base,format);base+=4;
    wire_put(payload+base,(uint32_t)length);base+=4;
    for(size_t offset=0;offset<length;){
        size_t amount=length-offset;if(amount>AUDIO_CHUNK_BYTES)amount=AUDIO_CHUNK_BYTES;
        wire_put(payload+base,(uint32_t)offset);wire_put(payload+base+4,(uint32_t)amount);
        memcpy(payload+base+8,data+offset,amount);
        if(wire_send(peer,W_AUDIO_CHUNK,request_id,sid,payload,(uint32_t)(base+8+amount))<0)return -1;
        offset+=amount;
    }
    return 0;
}
static size_t put_text(unsigned char *out,const UTFCHAR *data,size_t n)
{
    if (n>32768 || (n && !data)) { fputs("invalid output text\n",stderr); _Exit(9); }
    wire_put(out,(uint32_t)n);
    for (size_t i=0;i<n;++i) { out[4+2*i]=data[i]>>8; out[5+2*i]=data[i]; }
    return 4+2*n;
}
static uint64_t detail_state_hash(const atok_adapter *a)
{
    uint64_t h=1469598103934665603ull;
#define HASH_U32(v) do { uint32_t x_=(uint32_t)(v); for(int i_=0;i_<4;++i_) { h^=(x_>>(8*i_))&0xffu; h*=1099511628211ull; } } while (0)
#define HASH_TEXT(t) do { const atok_text *t_=&(t); HASH_U32(t_->length); \
    for(size_t i_=0;i_<t_->length;++i_) HASH_U32(t_->data[i_]); } while (0)
    HASH_U32(a->focused); HASH_U32(a->visible); HASH_U32(a->total); HASH_U32(a->ordinal);
    HASH_U32(a->page_ordinal); HASH_U32(a->page_count); HASH_U32(a->page_start);
    HASH_U32(a->caret);
    HASH_TEXT(a->preedit);
    for (size_t i=0;i<a->preedit.length;++i) HASH_U32(a->preedit_feedback[i]);
    for (int i=0;i<9;++i) { HASH_TEXT(a->candidates[i]); HASH_TEXT(a->comments[i]); }
#undef HASH_TEXT
#undef HASH_U32
    return h;
}
static void invalidate_hidden_detail_ensure(host_session *s)
{
    if (!s) return;
    s->hidden_detail_ensure_valid=0;
    s->hidden_detail_ensure_ordinal=0;
    s->hidden_detail_ensure_state_hash=0;
    s->hidden_detail_ensure_page_revision=0;
    s->hidden_detail_ensure_homonym_revision=0;
    s->hidden_detail_homonym_fresh=0;
}
static int hidden_detail_ensure_current(const host_session *s,uint32_t ordinal)
{
    const atok_adapter *a=s ? &s->ui : NULL;
    return s && s->hidden_detail_ensure_valid && s->hidden_detail_ensure_ordinal==ordinal &&
        a->focused && !a->visible && a->preedit.length && a->ordinal==(int)ordinal &&
        a->page_count>=1 && a->page_count<=9 && a->page_ordinal>=1 &&
        a->page_ordinal<=a->page_count && a->page_start>=0 && a->page_start<=a->total &&
        a->page_count<=a->total-a->page_start && a->page_start+a->page_ordinal==(int)ordinal &&
        a->page_revision==s->hidden_detail_ensure_page_revision &&
        detail_state_hash(a)==s->hidden_detail_ensure_state_hash;
}
/* Ask the LE for the selected candidate's examples through the fixed BasicAux
 * ensure event.  The adapter snapshot must be unchanged except for the homonym
 * cache itself; any COMMIT/FORWARD is suppressed before it can reach the
 * application and fails this detail-only operation closed. */
static int ensure_detail(host_session *s,uint32_t ordinal)
{
    if (!s || !ordinary_session(s->id) || !s->ui.focused ||
        (!s->ui.visible && !s->ui.preedit.length) ||
        s->ui.ordinal!=(int)ordinal) return -1;
    invalidate_hidden_detail_ensure(s);
    const uint64_t before=detail_state_hash(&s->ui);
    const uint64_t homonym_before=s->ui.homonym_revision;
    const int hidden=!s->ui.visible;
    ensure_in_progress=1; ensure_output_seen=0;
    int rc=host_ensure_detail(s->id,ordinal);
    ensure_in_progress=0;
    if (rc<0 || ensure_output_seen) return -1;
    if (detail_state_hash(&s->ui)!=before) return -1;
    if (hidden) {
        s->hidden_detail_ensure_valid=1;
        s->hidden_detail_ensure_ordinal=ordinal;
        s->hidden_detail_ensure_state_hash=before;
        s->hidden_detail_ensure_page_revision=s->ui.page_revision;
        s->hidden_detail_ensure_homonym_revision=homonym_before;
        s->hidden_detail_homonym_fresh=s->ui.homonym_revision!=homonym_before;
    }
    return 0;
}
/* End-triggered lookup for the focused preedit, not a candidate-page query.
 * The only exposed heading is the exact current preedit; never reuse an old
 * dictionary cache because page-zero refresh revisions are mandatory. */
static int copy_text_value(const atok_text *source,atok_text *copy);
static void build_edict_order(const atok_text *paths,int count,int order[10]);
static int append_raw_resources(uint32_t sid,const atok_text *path,const atok_text *body,
                                unsigned char *payload,size_t *length,size_t *budget,
                                atok_adapter *adapter,uint64_t state_before,
                                size_t *batch_calls,const char *dictionary_id,
                                size_t *audio_total);
static int current_span_reply(host_session *s)
{
    atok_adapter *a=&s->ui;
    int valid=a->focused&&!a->visible&&!a->total&&!a->ordinal&&!a->page_count&&
        !a->page_ordinal&&!a->page_start&&a->preedit.length&&a->preedit_feedback;
    for(size_t i=0;valid&&i<a->preedit.length;i++) if(a->preedit_feedback[i]!=1) valid=0;
    if(!valid||!valid_wire_text(&a->preedit)) return -2;
    atok_text span_headword={0},original={0};
    const int initial_selected=a->electronic_selected;
    if(copy_text_value(&a->preedit,&span_headword)<0)return -1;
    if(initial_selected>=0&&initial_selected<a->electronic_count&&
       atok_adapter_electronic_raw_enabled(a,initial_selected)) {
        const atok_text *initial_path=atok_adapter_electronic_path(a,initial_selected);
        if(initial_path&&copy_text_value(initial_path,&original)<0){free(span_headword.data);return -1;}
    }
    unsigned char *payload=NULL;
    uint64_t before=detail_state_hash(a);
    unsigned mr=a->electronic_metadata_revision,br=a->electronic_body_revision;
    int rc=-1;
    current_span_scope_id=s->id; host_current_span_scope(s->id,1);
    ensure_in_progress=1; ensure_output_seen=0;
    const int ensure_rc=host_ensure_detail(s->id,0);
    ensure_in_progress=0;
    if(ensure_rc<0||ensure_output_seen||detail_state_hash(a)!=before||!a->focused||a->visible||
       a->total||a->ordinal||a->page_count||a->page_ordinal||a->page_start||
       a->electronic_metadata_revision==mr||a->electronic_body_revision==br||
        !text_equal(&a->electronic_heading,&span_headword)) goto done;
    int count=atok_adapter_electronic_count(a),sel=a->electronic_selected;
    if(count<0||count>10||sel<0||sel>=count) goto done;
    atok_text names[10]={{0}},paths[10]={{0}}; int enabled[10]={0};
    for(int i=0;i<count;i++) {
        const atok_text *p=atok_adapter_electronic_path(a,i),*nm=atok_adapter_electronic_name(a,i);
        if(!p||!nm||!valid_wire_text(p)||!valid_wire_text(nm)) goto span_free;
        if(copy_text_value(p,&paths[i])<0||copy_text_value(nm,&names[i])<0) goto span_free;
        enabled[i]=atok_adapter_electronic_raw_enabled(a,i);
        if(enabled[i]&&!names[i].length)(void)recover_electronic_title(&names[i],&paths[i]);
    }
    if(!enabled[sel]||!paths[sel].length) goto span_free;
    if(!original.length&&copy_text_value(&paths[sel],&original)<0)goto span_free;
    { int order[10]; atok_text nn[10],pp[10]; int ee[10];
      build_edict_order(paths,count,order);
      for(int i=0;i<count;i++){nn[i]=names[order[i]];pp[i]=paths[order[i]];ee[i]=enabled[order[i]];}
      for(int i=0;i<count;i++){names[i]=nn[i];paths[i]=pp[i];enabled[i]=ee[i];} }
    payload=malloc(WIRE_MAX-16); if(!payload)goto span_free;
    size_t n=0; wire_put(payload+n,1); n+=4;
    n+=put_text(payload+n,span_headword.data,span_headword.length);
    size_t count_at=n; wire_put(payload+n,0); n+=4; uint32_t emitted=0;
    size_t budget=96u*1024u,raw_calls=0,audio_total=0;
    for(int i=0;i<count;i++) {
        if(!enabled[i]||!names[i].length||!paths[i].length) continue;
        int target=-1; for(int j=0;j<a->electronic_count;j++) if(text_equal(&paths[i],&a->electronic_paths[j])){target=j;break;}
        if(target<0) goto span_payload_fail;
        if(a->electronic_selected!=target) {
            unsigned sm=a->electronic_metadata_revision,sb=a->electronic_body_revision;
            uint32_t seq=(uint32_t)(request_id?request_id:1); IMText pt={.encoding=UTF16_CODESET,.char_length=paths[i].length}; pt.text.utf_chars=paths[i].data;
            dictionary_query_in_progress=1;dictionary_query_output_seen=0;
            int sr=host_basic_dictionary_select(s->id,0,seq,target,&pt); dictionary_query_in_progress=0;
            if(dictionary_query_output_seen||sr<0||detail_state_hash(a)!=before||a->electronic_metadata_revision==sm||a->electronic_body_revision==sb||!text_equal(&a->electronic_heading,&span_headword)||a->electronic_selected<0||a->electronic_selected>=a->electronic_count||!text_equal(&paths[i],&a->electronic_paths[a->electronic_selected])) goto span_payload_fail;
        }
        const atok_text *body=atok_adapter_electronic_body(a);
        if(!body||!body->length||!valid_wire_text(body)||!text_equal(&a->electronic_heading,&span_headword)) goto span_payload_fail;
        char id[32]; int idn=snprintf(id,sizeof id,"electronic:%d",i); UTFCHAR iu[32]; for(int k=0;k<idn;k++)iu[k]=(uint8_t)id[k];
        if(n+4+2*(size_t)idn+4+2*names[i].length+4+2*body->length+4>WIRE_MAX-16)goto span_payload_fail;
        atok_text ident={iu,(size_t)idn}; n+=put_text(payload+n,ident.data,ident.length); n+=put_text(payload+n,names[i].data,names[i].length); n+=put_text(payload+n,body->data,body->length);
        atok_text bodycopy={0}; if(copy_text_value(body,&bodycopy)<0)goto span_payload_fail;
        if(append_raw_resources(s->id,&paths[i],&bodycopy,payload,&n,&budget,a,before,&raw_calls,id,&audio_total)<0){free(bodycopy.data);goto span_payload_fail;} free(bodycopy.data); emitted++;
    }
    { int restore=-1; for(int j=0;j<a->electronic_count;j++)if(text_equal(&original,&a->electronic_paths[j])){restore=j;break;} if(restore<0)goto span_payload_fail;
      int already=a->electronic_selected>=0&&a->electronic_selected<a->electronic_count&&text_equal(&original,&a->electronic_paths[a->electronic_selected]);
       if(!already){uint32_t seq=(uint32_t)(request_id?request_id:1);IMText pt={.encoding=UTF16_CODESET,.char_length=original.length};pt.text.utf_chars=original.data;unsigned sm=a->electronic_metadata_revision,sb=a->electronic_body_revision;dictionary_query_in_progress=1;dictionary_query_output_seen=0;int sr=host_basic_dictionary_select(s->id,0,seq,restore,&pt);dictionary_query_in_progress=0;if(dictionary_query_output_seen||sr<0||detail_state_hash(a)!=before||a->electronic_metadata_revision==sm||a->electronic_body_revision==sb||!text_equal(&a->electronic_heading,&span_headword)||a->electronic_selected<0||a->electronic_selected>=a->electronic_count||!atok_adapter_electronic_raw_enabled(a,a->electronic_selected)||!text_equal(&original,&a->electronic_paths[a->electronic_selected]))goto span_payload_fail;} }
    wire_put(payload+count_at,emitted);
    if(detail_state_hash(a)!=before) goto span_payload_fail;
    send_message(W_CURRENT_SPAN_REPLY,s->id,payload,(uint32_t)n);
    free(payload);rc=0;
    for(int i=0;i<count;i++){free(names[i].data);free(paths[i].data);}goto done;
span_payload_fail:
    free(payload);payload=NULL;
span_free:
    for(int i=0;i<count;i++){free(names[i].data);free(paths[i].data);}
    goto done;
done:
    /* Best-effort restoration is deliberately the final LE operation in the
       scope. Never reselect a slot that is no longer raw-enabled. */
    if(original.length) {
        int index=-1;
        for(int i=0;i<a->electronic_count;i++)
            if(atok_adapter_electronic_raw_enabled(a,i)&&
               text_equal(&original,&a->electronic_paths[i])){index=i;break;}
        int already= a->electronic_selected>=0&&a->electronic_selected<a->electronic_count&&
            text_equal(&original,&a->electronic_paths[a->electronic_selected]);
        if(index>=0&&!already) {
            uint32_t seq=(uint32_t)(request_id?request_id:1);
            IMText pt={.encoding=UTF16_CODESET,.char_length=original.length};
            pt.text.utf_chars=original.data;
            unsigned sm=a->electronic_metadata_revision,sb=a->electronic_body_revision;
            dictionary_query_in_progress=1;dictionary_query_output_seen=0;
            int sr=host_basic_dictionary_select(s->id,0,seq,index,&pt);
            dictionary_query_in_progress=0;
            if(dictionary_query_output_seen||sr<0||detail_state_hash(a)!=before||
               a->electronic_metadata_revision==sm||a->electronic_body_revision==sb||
               !text_equal(&a->electronic_heading,&span_headword)||
               a->electronic_selected!=index||
               !atok_adapter_electronic_raw_enabled(a,index)||
               !text_equal(&original,&a->electronic_paths[index])) {
                rc=-1;free(payload);payload=NULL;
            }
        }
    }
    free(span_headword.data);free(original.data);
    ensure_in_progress=0; current_span_scope_id=0; host_current_span_scope(s->id,0);
    return rc;
}
static uint64_t page_signature(const atok_adapter *a)
{
    uint64_t h=1469598103934665603ull;
    h=(h^(uint32_t)a->page_start)*1099511628211ull;
    h=(h^(uint32_t)a->page_count)*1099511628211ull;
    for(int i=0;i<a->page_count&&i<9;i++) {
        h=(h^(uint32_t)a->candidates[i].length)*1099511628211ull;
        for(size_t j=0;j<a->candidates[i].length;j++) h=(h^a->candidates[i].data[j])*1099511628211ull;
    }
    return h;
}
static int query_availability(host_session *s,uint32_t ordinal)
{
    atok_adapter *a=&s->ui;
    if(!ordinary_session(s->id)||!a->focused||!a->visible||a->page_count<1||a->page_count>9||
       a->ordinal!=(int)ordinal||a->page_ordinal<1||a->page_ordinal>a->page_count||
       a->page_start+a->page_ordinal!=(int)ordinal) return -2;
    uint64_t sig=page_signature(a);
    if(sig!=s->availability_signature || a->page_revision!=s->availability_page_revision) {
        memset(s->availability_valid,0,sizeof(s->availability_valid));
        s->availability_signature=sig;
        s->availability_page_revision=a->page_revision;
    }
    int slot=a->page_ordinal-1;
    if(!s->availability_valid[slot]) {
        uint64_t before=detail_state_hash(a); uint32_t seq=request_id?request_id:1;
        IMAuxDrawCallbackStruct *r=NULL;
        dictionary_query_in_progress=1; dictionary_query_output_seen=0;
        int rc=host_basic_dictionary_availability(s->id,ordinal,seq,&r);
        dictionary_query_in_progress=0;
        int ok=rc==0&&!dictionary_query_output_seen&&detail_state_hash(a)==before&&a->focused&&a->visible&&a->ordinal==(int)ordinal;
        if(!ok||!r||r->count_integer_values<6||!r->integer_values) { memset(s->availability_valid,0,sizeof(s->availability_valid)); if(rc==0)host_aux_get_done(s->id); return -1; }
        const int *v=r->integer_values; int count=v[4];
        if(v[0]!=6+count||v[1]!=0||v[2]!=(int)0x81301006u||v[3]!=(int)seq||count!=a->page_count||count<1||count>9||r->count_integer_values!=6+count||r->count_string_values!=0) {memset(s->availability_valid,0,sizeof(s->availability_valid));host_aux_get_done(s->id);return -1;}
        for(int i=0;i<count;i++) if(v[6+i]!=0&&v[6+i]!=1){memset(s->availability_valid,0,sizeof(s->availability_valid));host_aux_get_done(s->id);return -1;}
        for(int i=0;i<count;i++){s->availability_value[i]=v[6+i];s->availability_valid[i]=1;}
        host_aux_get_done(s->id);
    }
    return s->availability_value[slot];
}
static int valid_wire_text(const atok_text *t)
{
    if (!t || t->length>32768 || (t->length&&!t->data)) return 0;
    for(size_t i=0;i<t->length;i++) {
        uint32_t c=t->data[i];
        if(!c || (c>=0xdc00&&c<=0xdfff) ||
           (c>=0xd800&&c<=0xdbff&&(i+1>=t->length||t->data[i+1]<0xdc00||t->data[i+1]>0xdfff))) return 0;
        if(c>=0xd800&&c<=0xdbff) ++i;
    }
    return 1;
}
static int text_equal(const atok_text *a,const atok_text *b)
{
    return a&&b&&a->length==b->length&&(!a->length||
           (a->data&&b->data&&!memcmp(a->data,b->data,a->length*sizeof(UTFCHAR))));
}
static int copy_text_value(const atok_text *source,atok_text *copy)
{
    if(!copy||!source||!valid_wire_text(source))return -1;
    copy->data=malloc((source->length?source->length:1)*sizeof(UTFCHAR));
    if(!copy->data)return -1;
    copy->length=source->length;
    if(source->length)memcpy(copy->data,source->data,source->length*sizeof(UTFCHAR));
    return 0;
}
/* Explicit-link words are one visible word: ASCII space and controls are
 * rejected, and no path/markup delimiter may cross. U+3000 is data. */
static int valid_search_word(const atok_text *t)
{
    if(!t||t->length<1||t->length>256||!t->data||!valid_wire_text(t)) return 0;
    for(size_t i=0;i<t->length;i++) {
        uint32_t c=t->data[i];
        if(c<0x20||c==0x7f||c=='\\'||c==':'||c=='/') return 0;
    }
    return 1;
}
/* Stable public dictionary ids for explicit link traversal. A successful
 * Query19 records the initial metadata paths (including disabled slots) so a
 * later notification reorder cannot renumber the public electronic:N ids. The
 * candidate hash pins the snapshot to the page it was captured for. */
#define DICTIONARY_IDENTITY_MAX 10
static atok_text dictionary_identity[HOST_SESSIONS][DICTIONARY_IDENTITY_MAX];
static uint64_t dictionary_identity_hash[HOST_SESSIONS];
static int dictionary_identity_count[HOST_SESSIONS];
/* Bit i is set only for ids actually exported by the last successful Query19
 * or resolved by a successful 109 hit. Disabled metadata paths are captured
 * for provider routing but are never clickable sources. */
static uint32_t dictionary_identity_published[HOST_SESSIONS];
static int dictionary_identity_slot(const host_session *s)
{
    if(!s) return -1;
    for(int i=0;i<HOST_SESSIONS;i++) if(host_slot(i)==s) return i;
    return -1;
}
static void dictionary_identity_clear(int slot)
{
    if(slot<0||slot>=HOST_SESSIONS) return;
    for(int i=0;i<DICTIONARY_IDENTITY_MAX;i++) {
        free(dictionary_identity[slot][i].data);
        dictionary_identity[slot][i]=(atok_text){0};
    }
    dictionary_identity_count[slot]=0;
    dictionary_identity_hash[slot]=0;
    dictionary_identity_published[slot]=0;
}
/* A key/lookup invalidates the content authorization for the old candidate,
 * but the already-observed settings-slot ordering remains useful solely to
 * translate a captured private path into its public electronic:N identity.
 * Query19 repopulates publication bits before those IDs can authorize links. */
static void dictionary_identity_unpublish(int slot)
{
    if(slot<0||slot>=HOST_SESSIONS) return;
    dictionary_identity_hash[slot]=0;
    dictionary_identity_published[slot]=0;
}
static void dictionary_identity_capture(int slot,const atok_text *paths,int count,uint64_t hash,
                                        uint32_t published)
{
    if(slot<0||slot>=HOST_SESSIONS) return;
    for(int i=0;i<DICTIONARY_IDENTITY_MAX;i++) {
        free(dictionary_identity[slot][i].data);
        dictionary_identity[slot][i]=(atok_text){0};
    }
    dictionary_identity_count[slot]=count<DICTIONARY_IDENTITY_MAX?count:DICTIONARY_IDENTITY_MAX;
    for(int i=0;i<dictionary_identity_count[slot];i++) {
        if(!paths[i].length||!valid_wire_text(&paths[i])) continue;
        dictionary_identity[slot][i].data=malloc(paths[i].length*sizeof(UTFCHAR));
        if(!dictionary_identity[slot][i].data) { dictionary_identity_clear(slot); return; }
        memcpy(dictionary_identity[slot][i].data,paths[i].data,paths[i].length*sizeof(UTFCHAR));
        dictionary_identity[slot][i].length=paths[i].length;
    }
    dictionary_identity_hash[slot]=hash;
    dictionary_identity_published[slot]=published&((1u<<DICTIONARY_IDENTITY_MAX)-1u);
}
static uint32_t dictionary_identity_published_mask(int slot)
{
    return slot>=0&&slot<HOST_SESSIONS?dictionary_identity_published[slot]:0;
}
static const atok_text *dictionary_identity_path(int slot,int index)
{
    if(slot<0||slot>=HOST_SESSIONS||index<0||index>=dictionary_identity_count[slot]) return NULL;
    return dictionary_identity[slot][index].length?&dictionary_identity[slot][index]:NULL;
}
static int dictionary_identity_index(int slot,const atok_text *path)
{
    if(slot<0||slot>=HOST_SESSIONS) return -1;
    for(int i=0;i<dictionary_identity_count[slot];i++)
        if(dictionary_identity[slot][i].length&&text_equal(&dictionary_identity[slot][i],path)) return i;
    return -1;
}
static int parse_electronic_id(const char *id,int *index)
{
    if(!id||strncmp(id,"electronic:",11)||id[11]<'0'||id[11]>'9'||id[12]) return 0;
    *index=id[11]-'0';
    return 1;
}
static void dictionary_diag_error(const atok_adapter *a,const char *stage,uint32_t emitted)
{
    if(!electronic_diag_enabled()) return;
    /* Categorical failure metadata only: no name, path, body or title text. */
    fprintf(stderr,"dictionary query result=error stage=%s meta=%u body=%u selected=%d count=%d emitted=%u\n",
            stage,a->electronic_metadata_revision,a->electronic_body_revision,
            a->electronic_selected,a->electronic_count,emitted);
}
static int recover_electronic_title(atok_text *name,const atok_text *path)
{
    atok_text recovered={0};
    if(!name||!path||!path->length||!path->data||!valid_wire_text(path)) return 0;
    if(atok_electronic_title_read(path,&recovered)!=1) {
        free(recovered.data);
        return 0;
    }
    if(!recovered.length||!valid_wire_text(&recovered)) {
        free(recovered.data);
        return 0;
    }
    free(name->data);
    *name=recovered;
    return 1;
}
static void dictionary_diag_ok(int count,uint32_t emitted)
{
    if(!electronic_diag_enabled()) return;
    fprintf(stderr,"dictionary query result=ok count=%d emitted=%u\n",count,emitted);
}
/* Discover only the dictionary resource identifiers actually referenced by
 * the copied body. No URL, filename, or arbitrary numeric text is treated as
 * a resource key. */
static int resource_add(rawdic_key *keys,size_t *count,uint32_t type,uint32_t key)
{
    for(size_t i=0;i<*count;i++) if(keys[i].type==type&&keys[i].key==key)return 0;
    if(*count>=(AUX_WIRE_MAX_VALUES-5u)/2u)return -1;
    keys[*count]=(rawdic_key){type,key};++*count;return 0;
}
static int hex_digit(uint16_t c)
{
    if(c>='0'&&c<='9') return c-'0';
    if(c>='a'&&c<='f') return c-'a'+10;
    if(c>='A'&&c<='F') return c-'A'+10;
    return -1;
}
static uint16_t ascii_fold(uint16_t c)
{
    return c>='A'&&c<='Z'?(uint16_t)(c+('a'-'A')):c;
}
static int markup_space(uint16_t c)
{
    return c==' '||c=='\t'||c=='\r'||c=='\n'||c=='\f';
}
static int name_char(uint16_t c)
{
    return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||
           (c>='0'&&c<='9')||c=='_'||c=='-'||c==':';
}
static int word_equal(const atok_text *body,size_t start,size_t length,const char *word)
{
    if(strlen(word)!=length)return 0;
    for(size_t i=0;i<length;i++)if(ascii_fold(body->data[start+i])!=ascii_fold((uint8_t)word[i]))return 0;
    return 1;
}
static size_t markup_tag_end(const atok_text *body,size_t start)
{
    uint16_t quote=0;
    for(size_t i=start;i<body->length;i++) {
        uint16_t c=body->data[i];
        if(quote){if(c==quote)quote=0;continue;}
        if(c=='\''||c=='\"'){quote=c;continue;}
        if(c=='>')return i;
    }
    return body->length;
}
static void parse_resource_attributes(const atok_text *body,size_t pos,size_t end,
                                      int image,uint32_t *found,size_t *found_count)
{
    static const char *const attrs[]={"source","vsource","xsource1","xsource2","xvsource1","xvsource2"};
    while(pos<end) {
        while(pos<end&&markup_space(body->data[pos]))++pos;
        if(pos>=end||body->data[pos]=='/')break;
        if(!name_char(body->data[pos])){++pos;continue;}
        size_t name_start=pos;
        while(pos<end&&name_char(body->data[pos]))++pos;
        size_t name_length=pos-name_start;int ref=-1;
        if(image) {
            for(size_t a=0;a<sizeof(attrs)/sizeof(attrs[0]);a++)
                if(word_equal(body,name_start,name_length,attrs[a])){ref=(int)a;break;}
        } else if(word_equal(body,name_start,name_length,"source"))ref=0;
        while(pos<end&&markup_space(body->data[pos]))++pos;
        if(pos>=end||body->data[pos]!='=')continue;
        ++pos;while(pos<end&&markup_space(body->data[pos]))++pos;
        if(pos>=end)break;
        uint16_t quote=0;
        if(body->data[pos]=='\''||body->data[pos]=='\"')quote=body->data[pos++];
        size_t value_start=pos,value_end=pos;
        if(quote){while(pos<end&&body->data[pos]!=quote)++pos;value_end=pos;if(pos<end)++pos;else ref=-1;}
        else {
            while(pos<end&&!markup_space(body->data[pos])&&body->data[pos]!='/')++pos;
            value_end=pos;
            if(pos<end&&body->data[pos]=='/'){
                size_t tail=pos+1;while(tail<end&&markup_space(body->data[tail]))++tail;
                if(tail!=end)ref=-1;
            }
        }
        if(ref<0||value_start==value_end)continue;
        int negative=0;size_t digits_start=value_start;
        if(value_start<value_end&&body->data[value_start]=='-'){negative=1;++digits_start;}
        uint64_t value=0;int valid=digits_start<value_end;
        for(size_t i=digits_start;i<value_end&&valid;i++){
            uint16_t c=body->data[i];if(c<'0'||c>'9'){valid=0;break;}
            unsigned digit=(unsigned)(c-'0');
            uint64_t limit=negative?UINT64_C(2147483648):UINT32_MAX;
            if(value>(limit-digit)/10u){valid=0;break;}
            value=value*10+digit;
        }
        if(valid&&*found_count<6) {
            if(negative)value=(uint32_t)(-(int64_t)value);
            found[(*found_count)++]=(uint32_t)value;
        }
    }
}
static int collect_resource_keys_split(const atok_text *body,rawdic_key *keys,size_t *count,
                                       rawdic_key *sound_keys,size_t *sound_count)
{
    *count=0;*sound_count=0;if(resource_add(keys,count,4,0)<0)return -1;
    if(!body||!body->data)return body&&body->length?-1:0;
    if(body->length>32768)return -1;
    uint32_t *td_styles=calloc(body->length+1,sizeof(*td_styles));
    if(!td_styles)return -1;
    size_t td_depth=0;
    uint32_t ext_style=0;
    for(size_t i=0;i<body->length;i++){
        if(body->data[i]!='<')continue;
        if(i+3<body->length&&body->data[i+1]=='!'&&body->data[i+2]=='-'&&body->data[i+3]=='-'){
            size_t q=i+4;while(q+2<body->length&&!(body->data[q]=='-'&&body->data[q+1]=='-'&&body->data[q+2]=='>'))++q;
            if(q+2<body->length)i=q+2;else break;
            continue;
        }
        size_t name_start=i+1;int closing=0;
        if(name_start<body->length&&body->data[name_start]=='/'){closing=1;++name_start;}
        if(name_start>=body->length||body->data[name_start]=='!'||body->data[name_start]=='?')continue;
        size_t p=name_start;while(p<body->length&&name_char(body->data[p]))++p;
        if(p==name_start)continue;
        size_t name_length=p-name_start,end=markup_tag_end(body,p);
        if(end==body->length)break;
        int ext_tag=name_length==5&&ascii_fold(body->data[name_start])=='e'&&
            ascii_fold(body->data[name_start+1])=='x'&&ascii_fold(body->data[name_start+2])=='t'&&
            hex_digit(body->data[name_start+3])>=0&&hex_digit(body->data[name_start+4])>=0;
        if(closing) {
            if(word_equal(body,name_start,name_length,"TD")) {
                ext_style=td_depth?td_styles[--td_depth]:0;
            } else if(ext_tag||word_equal(body,name_start,name_length,"CONTENTS"))ext_style=0;
            i=end;continue;
        }
        if(word_equal(body,name_start,name_length,"TD")) {
            if(td_depth>=body->length){free(td_styles);return -1;}
            td_styles[td_depth++]=ext_style;ext_style=0;i=end;continue;
        }
        int image=word_equal(body,name_start,name_length,"IMG");
        if(ext_tag){
            int h=hex_digit(body->data[name_start+3]),l=hex_digit(body->data[name_start+4]);
            uint32_t id=(uint32_t)(h*16+l);
            if(resource_add(keys,count,1,id)<0){free(td_styles);return -1;}
            ext_style|=id;
            if(ext_style&&resource_add(keys,count,1,ext_style)<0){free(td_styles);return -1;}
        } else if(name_length==2&&ascii_fold(body->data[name_start])=='i'&&
                  body->data[name_start+1]>='1'&&body->data[name_start+1]<='3'){
            if(resource_add(keys,count,2,(uint32_t)(body->data[name_start+1]-'0'))<0){free(td_styles);return -1;}
        }
        int sound=word_equal(body,name_start,name_length,"SOUND");
        if(image||sound){
            uint32_t ids[6];size_t id_count=0;
            parse_resource_attributes(body,p,end,image,ids,&id_count);
            for(size_t r=0;r<id_count;r++)
                if(resource_add(sound?sound_keys:keys,sound?sound_count:count,3,ids[r])<0){free(td_styles);return -1;}
        }
        i=end;
    }
    free(td_styles);
    return 0;
}
/* Keep the parser utility's historical combined-key behavior for its unit
 * fixtures; production collection requests SOUND keys through the dedicated
 * channel so they cannot inherit image decode/budget policy. */
static inline int collect_resource_keys(const atok_text *body,rawdic_key *keys,size_t *count)
{
    rawdic_key sound_keys[(AUX_WIRE_MAX_VALUES-5u)/2u];size_t sound_count=0;
    if(collect_resource_keys_split(body,keys,count,sound_keys,&sound_count)<0)return -1;
    for(size_t i=0;i<sound_count;i++)if(resource_add(keys,count,sound_keys[i].type,sound_keys[i].key)<0)return -1;
    return 0;
}
#define RAWDIC_BATCH_KEYS 8u
#define RAWDIC_MAX_BATCH_CALLS 64u
/* A raw reply is borrowed until host_aux_get_done. Decode and copy it entirely
 * inside one readonly/output-suppressed scope, then hand only owned data back. */
static int fetch_raw_resource_batch(uint32_t sid,const atok_text *path,
                                    const rawdic_key *keys,size_t count,
                                    atok_adapter *adapter,uint64_t state_before,
                                    size_t max_bytes,rawdic_result *decoded)
{
    if(!path||!path->data||!path->length||path->length>INT_MAX||
       path->length>SIZE_MAX/sizeof(UTFCHAR)||!keys||!count||
       count>RAWDIC_BATCH_KEYS||count>(AUX_WIRE_MAX_VALUES-5u)/2u||
       count>(INT_MAX-5)/2)return -1;
    memset(decoded,0,sizeof(*decoded));
    int *ints=calloc(5+2*count,sizeof(*ints));if(!ints)return -1;
    ints[0]=(int)(5+2*count);ints[1]=1;ints[2]=(int)0x8c200011u;
    ints[3]=(int)(request_id?request_id:1);ints[4]=(int)count;
    for(size_t i=0;i<count;i++){
        ints[5+2*i]=(int)keys[i].type;ints[6+2*i]=(int)keys[i].key;
    }
    UTFCHAR *path_copy=malloc(path->length*sizeof(*path_copy));
    if(!path_copy){free(ints);return -1;}
    memcpy(path_copy,path->data,path->length*sizeof(*path_copy));
    IMText native_path={.encoding=UTF16_CODESET,.char_length=(int)path->length};
    native_path.text.utf_chars=path_copy;
    IMAuxDrawCallbackStruct *reply=NULL;
    int result=-1,scope=0,called=0;
    if(detail_state_hash(adapter)!=state_before||host_readonly_begin(0x8c200011u)<0)goto done;
    scope=1;called=1;
    dictionary_query_in_progress=1;dictionary_query_output_seen=0;
    if(host_aux_get(sid,1,(int)(5+2*count),ints,1,&native_path,&reply)<0||!reply||
       reply->aux_index!=1||!reply->aux_name||strcmp(reply->aux_name,"jp.co.justsystem.atokx3.BasicAux")||
       !reply->integer_values||reply->count_integer_values<5||reply->count_string_values<0||
       reply->count_string_values>(int)AUX_WIRE_MAX_VALUES||
       (size_t)reply->count_integer_values>5+4*count||!reply->string_values)goto done;
    if(dictionary_query_output_seen||detail_state_hash(adapter)!=state_before)goto done;
    size_t ni=(size_t)reply->count_integer_values,ns=(size_t)reply->count_string_values;
    aux_value *values=calloc(ns?ns:1,sizeof(*values));if(!values)goto done;
    for(size_t i=0;i<ns;i++){
        IMText *t=&reply->string_values[i];
        if(t->encoding!=UTF16_CODESET||
           (t->char_length&&!t->text.utf_chars)){free(values);goto done;}
        values[i].length=(uint32_t)t->char_length;
        values[i].units=(uint16_t *)t->text.utf_chars;
    }
    int dr=rawdic_decode_reply((const uint32_t *)reply->integer_values,ni,values,ns,
        (const uint16_t *)path_copy,path->length,keys,count,max_bytes,decoded);
    free(values);
    if(dr==RAWDIC_LIMIT)result=1;
    else if(dr==0)result=0;
done:
    /* Cleanup itself is part of the transaction: it may emit output or mutate
     * adapter state, so never leave suppression or readonly scope early. */
    if(called)host_aux_get_done(sid);
    if(scope&&host_readonly_end()<0)result=-1;
    if(dictionary_query_output_seen||detail_state_hash(adapter)!=state_before)result=-1;
    dictionary_query_in_progress=0;dictionary_query_output_seen=0;
    if(result<0)rawdic_result_free(decoded);
    free(path_copy);free(ints);return result;
}
static int append_decoded_resource_items(const rawdic_result *decoded,
                                         unsigned char *payload,size_t *length,
                                         size_t *budget,uint32_t *resource_count)
{
    for(size_t i=0;i<decoded->count;i++){
        const rawdic_item *it=&decoded->items[i];
        if(it->text_length>SIZE_MAX/sizeof(uint16_t))return -1;
        size_t consumed=it->text_length*sizeof(uint16_t);
        if(it->data_length>SIZE_MAX-consumed)return -1;
        consumed+=it->data_length;
        if(consumed>*budget){
            if(electronic_diag_enabled())fprintf(stderr,"dictionary resources result=omitted reason=aggregate-budget\n");
            continue;
        }
        if(it->data_length>SIZE_MAX-20||
           it->text_length>(SIZE_MAX-20-it->data_length)/2)return -1;
        size_t needed=20+2*it->text_length+it->data_length;
        if(*length>WIRE_MAX-16||needed>WIRE_MAX-16-*length||
           it->data_length>UINT32_MAX||*resource_count==UINT32_MAX)return -1;
        size_t pos=*length;
        wire_put(payload+pos,it->key.type);pos+=4;
        wire_put(payload+pos,it->key.key);pos+=4;
        wire_put(payload+pos,it->format);pos+=4;
        pos+=put_text(payload+pos,(UTFCHAR *)it->text,it->text_length);
        wire_put(payload+pos,(uint32_t)it->data_length);pos+=4;
        if(it->data_length)memcpy(payload+pos,it->data,it->data_length);
        pos+=it->data_length;*length=pos;*budget-=consumed;++*resource_count;
    }
    return 0;
}
/* Return 1 when the query-wide bounded-call budget is exhausted, 0 on success,
 * and -1 for malformed data or any side effect. Limit hits narrow the requested
 * key set at the same decode cap; a single over-cap key is omitted. */
static int append_raw_resource_range(uint32_t sid,const atok_text *path,
                                     const rawdic_key *keys,size_t count,
                                     unsigned char *payload,size_t *length,
                                     size_t *budget,atok_adapter *adapter,
                                     uint64_t state_before,size_t *batch_calls,
                                     uint32_t *resource_count)
{
    if(*batch_calls>=RAWDIC_MAX_BATCH_CALLS)return 1;
    ++*batch_calls;
    rawdic_result decoded={0};
    int fetched=fetch_raw_resource_batch(sid,path,keys,count,adapter,state_before,128u*1024u,&decoded);
    if(fetched<0)return -1;
    if(fetched==1){
        rawdic_result_free(&decoded);
        if(count==1){
            if(electronic_diag_enabled())fprintf(stderr,"dictionary resources result=omitted reason=decoded-resource-cap\n");
            return 0;
        }
        size_t left=count/2;
        int rc=append_raw_resource_range(sid,path,keys,left,payload,length,budget,
                                         adapter,state_before,batch_calls,resource_count);
        if(rc!=0)return rc;
        return append_raw_resource_range(sid,path,keys+left,count-left,payload,length,
                                         budget,adapter,state_before,batch_calls,resource_count);
    }
    int rc=append_decoded_resource_items(&decoded,payload,length,budget,resource_count);
    rawdic_result_free(&decoded);return rc;
}
static int append_raw_resources(uint32_t sid,const atok_text *path,const atok_text *body,
                                unsigned char *payload,size_t *length,size_t *budget,
                                atok_adapter *adapter,uint64_t state_before,
                                size_t *batch_calls,const char *dictionary_id,
                                size_t *audio_total)
{
    rawdic_key keys[(AUX_WIRE_MAX_VALUES-5u)/2u],sound_keys[(AUX_WIRE_MAX_VALUES-5u)/2u];
    size_t count=0,sound_count=0;
    if(collect_resource_keys_split(body,keys,&count,sound_keys,&sound_count)<0||!count||count>(AUX_WIRE_MAX_VALUES-5)/2)return -1;
    if(*length>WIRE_MAX-16||WIRE_MAX-16-*length<4)return -1;
    size_t count_offset=*length;wire_put(payload+*length,0);*length+=4;
    uint32_t resource_count=0;
    for(size_t start=0;start<count;start+=RAWDIC_BATCH_KEYS){
        size_t batch=count-start;
        if(batch>RAWDIC_BATCH_KEYS)batch=RAWDIC_BATCH_KEYS;
        int rc=append_raw_resource_range(sid,path,keys+start,batch,payload,length,budget,
                                         adapter,state_before,batch_calls,&resource_count);
        if(rc<0)return -1;
        if(rc>0){
            if(electronic_diag_enabled())fprintf(stderr,"dictionary resources result=omitted reason=batch-call-cap\n");
            break;
        }
    }
    for(size_t i=0;i<sound_count;i++){
        int duplicated=0;
        for(size_t j=0;j<count;j++)if(keys[j].type==sound_keys[i].type&&keys[j].key==sound_keys[i].key){duplicated=1;break;}
        if(duplicated||*audio_total>AUDIO_MAX_BYTES*2u-1u)continue;
        rawdic_result audio={0};
        int fetched=fetch_raw_resource_batch(sid,path,&sound_keys[i],1,adapter,state_before,AUDIO_MAX_BYTES,&audio);
        if(fetched<0){rawdic_result_free(&audio);return -1;}
        if(fetched==0&&audio.count==1){
            rawdic_item *item=&audio.items[0];
            if((item->format==16||item->format==17)&&item->data_length&&
               item->data_length<=AUDIO_MAX_BYTES&&item->data_length<=AUDIO_MAX_BYTES*2u-*audio_total&&
               send_audio_chunks(sid,dictionary_id,sound_keys[i].key,item->format,item->data,item->data_length)==0){
                if(*length>WIRE_MAX-16-20){rawdic_result_free(&audio);return -1;}
                size_t pos=*length;
                wire_put(payload+pos,3);pos+=4;wire_put(payload+pos,sound_keys[i].key);pos+=4;
                wire_put(payload+pos,item->format);pos+=4;wire_put(payload+pos,0);pos+=4;
                wire_put(payload+pos,0);pos+=4;*length=pos;++resource_count;*audio_total+=item->data_length;
            }
        }
        rawdic_result_free(&audio);
    }
    wire_put(payload+count_offset,resource_count);
    return 0;
}
/* The saved [辞書引き] numeric slot order is configuration metadata only. It
 * orders the providers the LE actually reports; it never enables or authorizes
 * one. The profile is read through the same private ownership/mode/race-checked
 * reader as the settings readback, from the pinned native store in native mode.
 * A basename that matches more than one LE path is ambiguous and is left in LE
 * order rather than assigned to the wrong provider. */
#define EDICT_PROFILE_SLOTS 30
static int edict_slot_key(char *out,size_t cap,const char *prefix,int slot)
{
    size_t n=strlen(prefix);
    if(slot<1||slot>EDICT_PROFILE_SLOTS||n+7>cap)return -1;
    memcpy(out,prefix,n);
    size_t k=n;
    if(slot>=10){out[k++]=(char)0xef;out[k++]=(char)0xbc;out[k++]=(char)(0x90+slot/10);}
    out[k++]=(char)0xef;out[k++]=(char)0xbc;out[k++]=(char)(0x90+slot%10);
    out[k]=0;return 0;
}
static int edict_path_basename(const atok_text *path,char **out)
{
    *out=NULL;
    if(!path||!path->length||!path->data)return 0;
    size_t start=0;
    for(size_t i=0;i<path->length;i++)if(path->data[i]=='/')start=i+1;
    if(start>=path->length)return 0;
    char *name=utf8_from_units(path->data+start,path->length-start);
    if(!name)return -1;
    *out=name;return 0;
}
static void edict_identity_order(int *order,int count)
{
    for(int i=0;i<count;i++)order[i]=i;
}
static void build_edict_order(const atok_text *paths,int count,int order[10])
{
    edict_identity_order(order,count);
    if(count<=1)return;
    dicset_profile *profile=NULL;
    if(read_profile(&profile,host_native_mode())<0){dicset_profile_free(profile);return;}
    char *base[10]={0};
    for(int i=0;i<count;i++){
        if(edict_path_basename(&paths[i],&base[i])<0){
            for(int j=0;j<count;j++)free(base[j]);
            dicset_profile_free(profile);return;
        }
    }
    const char *slots[EDICT_PROFILE_SLOTS*2];int slot_count=0;
    static const char *prefixes[2]={"日本語辞書","英語辞書"};
    for(int lang=0;lang<2;lang++)for(int slot=1;slot<=EDICT_PROFILE_SLOTS;slot++){
        char key[64];
        if(edict_slot_key(key,sizeof key,prefixes[lang],slot)<0)continue;
        const char *flag=NULL,*name=NULL;
        int found=dicset_profile_edict_value(profile,key,&flag,&name);
        if(found<0){
            for(int i=0;i<count;i++)free(base[i]);
            dicset_profile_free(profile);return;
        }
        if(found>0||!name||!*name)continue;
        int duplicate=0;
        for(int i=0;i<slot_count;i++)if(!strcmp(slots[i],name)){duplicate=1;break;}
        if(!duplicate)slots[slot_count++]=name;
    }
    int used[10]={0},next=0;
    for(int s=0;s<slot_count;s++){
        int match=-1,matches=0;
        for(int i=0;i<count;i++)if(base[i]&&!strcmp(base[i],slots[s])){match=i;matches++;}
        if(matches!=1||used[match])continue;
        order[next++]=match;used[match]=1;
    }
    for(int i=0;i<count;i++)if(!used[i])order[next++]=i;
    if(next!=count)edict_identity_order(order,count);
    for(int i=0;i<count;i++)free(base[i]);
    dicset_profile_free(profile);
}
static int dictionary_reply_version(host_session *s,uint32_t ordinal,uint32_t schema)
{
    if(schema!=1&&schema!=2)return -2;
    atok_adapter *a=&s->ui;
    const int was_visible=a->visible;
    const int hidden_current=!was_visible && hidden_detail_ensure_current(s,ordinal);
    if(!ordinary_session(s->id)||!a->focused||(!was_visible&&!hidden_current)||a->total<=0||
       a->ordinal!=(int)ordinal||a->page_count<=0||a->page_count>9||
       a->page_start<0||a->page_start>a->total||a->page_count>a->total-a->page_start||
       a->page_ordinal<=0||a->page_ordinal>a->page_count||
       a->ordinal!=a->page_start+a->page_ordinal) {
        dictionary_diag_error(a,"guard",0);
        return -2;
    }
    const uint64_t before=detail_state_hash(a);
    const atok_text *chosen_title=&a->candidates[a->page_ordinal-1];
    const char *stage="title";
    if(!valid_wire_text(chosen_title)||!chosen_title->length) {
        dictionary_diag_error(a,stage,0);
        return -1;
    }
    atok_text names[10]={{0}},paths[10]={{0}},original_path={0};
    unsigned char *payload=NULL;
    int failure=-1;
    int detail_restore_needed=0;
    uint32_t emitted=0,emitted_mask=0;
    size_t resource_budget=96u*1024u,raw_batch_calls=0,audio_total=0;
    int count=atok_adapter_electronic_count(a);
    if(count<0||count>10) {
        dictionary_diag_error(a,"count",0);
        return -1;
    }
    /* Initial zero metadata is not a valid no-hit: ask the LE to prepare its
       electronic dictionary view using the fixed public BasicAux operation. */
    {
        uint32_t seq=(uint32_t)(request_id ? request_id : 1);
        unsigned mr=a->electronic_metadata_revision, br=a->electronic_body_revision;
        detail_restore_needed=1;
        stage="prepare";
        dictionary_query_in_progress=1; dictionary_query_output_seen=0;
         int rc=host_basic_dictionary_prepare(s->id,ordinal,seq);
        dictionary_query_in_progress=0;
        if(dictionary_query_output_seen){failure=-2;goto bad;}
        if(rc<0||detail_state_hash(a)!=before||a->focused!=1||a->visible!=was_visible||
           a->ordinal!=(int)ordinal||a->electronic_metadata_revision==mr||
           a->electronic_body_revision==br) goto bad;
        count=atok_adapter_electronic_count(a);
        if(count<0||count>10)goto bad;
    }
    stage="collect";
    int raw_enabled[10]={0};
    for(int i=0;i<count;i++) {
        const atok_text *name=atok_adapter_electronic_name(a,i),*path=atok_adapter_electronic_path(a,i);
        if(!name||!path||!valid_wire_text(name)||!valid_wire_text(path)) goto bad;
        names[i].length=name->length; paths[i].length=path->length;
        names[i].data=malloc((name->length?name->length:1)*sizeof(UTFCHAR));
        paths[i].data=malloc((path->length?path->length:1)*sizeof(UTFCHAR));
        if(!names[i].data||!paths[i].data) goto bad;
        memcpy(names[i].data,name->data,name->length*sizeof(UTFCHAR));
        memcpy(paths[i].data,path->data,path->length*sizeof(UTFCHAR));
        raw_enabled[i]=atok_adapter_electronic_raw_enabled(a,i);
    }
    /* The LE may replace the notification name with an empty string on every
       metadata callback, including the prepare/select callbacks below. Recover
       a missing name from the formal read-only header using the copied path,
       and retain it locally for the whole selection/restoration sequence. A
       failed recovery simply omits that slot; it never manufactures a label. */
    for(int i=0;i<count;i++)
        if(raw_enabled[i]&&!names[i].length&&paths[i].length)
            (void)recover_electronic_title(&names[i],&paths[i]);
    /* Restore only a known, non-empty path. An empty placeholder is not a
       selectable identity and must never be sent back to the LE. */
    int prepared_selected=a->electronic_selected;
    if(prepared_selected>=0&&prepared_selected<count&&raw_enabled[prepared_selected]&&
       paths[prepared_selected].length&&valid_wire_text(&paths[prepared_selected])) {
        original_path.length=paths[prepared_selected].length;
        original_path.data=malloc(original_path.length*sizeof(UTFCHAR));
        if(!original_path.data)goto bad;
        memcpy(original_path.data,paths[prepared_selected].data,original_path.length*sizeof(UTFCHAR));
    }
    /* original_path above must come from the LE metadata order. Only after it is
       captured do we may permute the copied provider arrays into the saved
       [辞書引き] slot order. IDs, emitted_mask and dictionary_identity_capture
       all use that permuted order; LE selection still resolves each path in the
       adapter's current metadata order. */
    {
        int order[10];
        build_edict_order(paths,count,order);
        atok_text name_order[10],path_order[10];int enabled_order[10];
        for(int pos=0;pos<count;pos++){
            int src=order[pos];
            name_order[pos]=names[src];path_order[pos]=paths[src];enabled_order[pos]=raw_enabled[src];
        }
        for(int pos=0;pos<count;pos++){
            names[pos]=name_order[pos];paths[pos]=path_order[pos];raw_enabled[pos]=enabled_order[pos];
        }
    }
    stage="payload";
    payload=malloc(WIRE_MAX-16); if(!payload)goto bad;
    size_t n=0; wire_put(payload+n,schema); n+=4; wire_put(payload+n,ordinal); n+=4;
    const atok_text *title=chosen_title;
    if(!valid_wire_text(title)||n+4+2*title->length+4>WIRE_MAX-16)goto bad;
    n+=put_text(payload+n,title->data,title->length);
    size_t count_offset=n; wire_put(payload+n,0); n+=4;
    for(int i=0;i<count;i++) {
        const atok_text *name=&names[i],*path=&paths[i];
        /* Missing either field means the slot is not displayable. Skip it
           before any selection so an incomplete selected slot cannot supply
           its cached body to another path. The raw LE flag is used here only
           together with a non-empty name and path; recovery never promotes a
           slot the LE marked disabled. */
        if(!name->length||!path->length||!raw_enabled[i]) continue;
        stage="identity";
        int target_index=-1;
        for(int j=0;j<a->electronic_count;j++) if(text_equal(path,&a->electronic_paths[j])) { target_index=j; break; }
        if(target_index<0) goto bad;
        if(a->electronic_selected!=target_index) {
            stage="select";
            uint32_t seq=(uint32_t)(request_id ? request_id : 1);
            IMText text={.encoding=UTF16_CODESET,.char_length=path->length};
            text.text.utf_chars=path->data;
            unsigned mr=a->electronic_metadata_revision, br=a->electronic_body_revision;
            dictionary_query_in_progress=1; dictionary_query_output_seen=0;
             int rc=host_basic_dictionary_select(s->id,ordinal,seq,target_index,&text);
            dictionary_query_in_progress=0;
            if(dictionary_query_output_seen){failure=-2;goto bad;}
            if(detail_state_hash(a)!=before||a->focused!=1||a->visible!=was_visible||a->ordinal!=(int)ordinal) {failure=-2;goto bad;}
            if(rc<0||a->electronic_metadata_revision==mr||
               a->electronic_body_revision==br||a->electronic_selected<0||a->electronic_selected>=a->electronic_count||
               !text_equal(path,&a->electronic_paths[a->electronic_selected])) goto bad;
        } else if(a->electronic_metadata_revision==0||a->electronic_body_revision==0||
                  a->electronic_selected<0||a->electronic_selected>=a->electronic_count||
                  !text_equal(path,&a->electronic_paths[a->electronic_selected])) goto bad;
        stage="body";
        const atok_text *body=atok_adapter_electronic_body(a);
        if(!valid_wire_text(body)||!body->length) goto bad;
        size_t need=12+2*(3+name->length+body->length);
        if(need>WIRE_MAX-16-n) goto bad;
        char id[32]; int idn=snprintf(id,sizeof(id),"electronic:%d",i);
        uint16_t idunits[32]; for(int j=0;j<idn;j++) idunits[j]=(uint8_t)id[j];
        atok_text ident={idunits,(size_t)idn};
        n+=put_text(payload+n,ident.data,ident.length);
        n+=put_text(payload+n,name->data,name->length);
        n+=put_text(payload+n,body->data,body->length);
        if(schema==2) {
            atok_text body_copy={0};
            body_copy.length=body->length;
            body_copy.data=malloc((body->length?body->length:1)*sizeof(UTFCHAR));
            if(!body_copy.data)goto bad;
            memcpy(body_copy.data,body->data,body->length*sizeof(UTFCHAR));
            size_t raw_start=n;
            char audio_id[32];int audio_idn=snprintf(audio_id,sizeof(audio_id),"electronic:%d",i);
            if(audio_idn<=0||(size_t)audio_idn>=sizeof(audio_id)||
               append_raw_resources(s->id,path,&body_copy,payload,&n,&resource_budget,a,before,&raw_batch_calls,audio_id,&audio_total)<0) {
                free(body_copy.data);n=raw_start;goto bad;
            }
            free(body_copy.data);
        }
        emitted_mask|=1u<<i;
        ++emitted;
    }
    if(original_path.length) {
        stage="restore";
        int restore=-1;
        for(int j=0;j<a->electronic_count;j++)
            if(a->electronic_paths[j].length&&text_equal(&original_path,&a->electronic_paths[j])){restore=j;break;}
        /* A formerly known non-empty identity must remain addressable. If it
           disappears after switching, treat the state as stale and fail this
           query rather than silently accepting another slot. */
        if(restore<0)goto bad;
        if(a->electronic_selected!=restore) {
            uint32_t seq=(uint32_t)(request_id?request_id:1);
            IMText text={.encoding=UTF16_CODESET,.char_length=original_path.length};
            text.text.utf_chars=original_path.data;
            unsigned mr=a->electronic_metadata_revision,br=a->electronic_body_revision;
            dictionary_query_in_progress=1;dictionary_query_output_seen=0;
             int rc=host_basic_dictionary_select(s->id,ordinal,seq,restore,&text);
            dictionary_query_in_progress=0;
            if(dictionary_query_output_seen){failure=-2;goto bad;}
            if(detail_state_hash(a)!=before||a->focused!=1||a->visible!=was_visible||a->ordinal!=(int)ordinal) {failure=-2;goto bad;}
            if(rc<0||a->electronic_metadata_revision==mr||
               a->electronic_body_revision==br||a->electronic_selected<0||
               a->electronic_selected>=a->electronic_count||
               !text_equal(&original_path,&a->electronic_paths[a->electronic_selected]))goto bad;
        }
    }
    stage="state";
    if(detail_state_hash(a)!=before||a->focused!=1||a->visible!=was_visible) {failure=-2;goto bad;}
    /* Preparing the electronic dictionary switches the LE out of homonym
       mode. Re-arm the selected candidate's homonyms after copying/restoring
       all dictionary data, so the next selection can refresh its details. */
    stage="ensure";
    if(detail_restore_needed && ensure_detail(s,ordinal)<0) {failure=-2;goto bad;}
    /* The engine interaction is intentionally ephemeral; the IPC exposes only
       copied title/name/body text and never the raw product path. */
    wire_put(payload+count_offset,emitted);
    /* Pin public ids to the initial metadata paths, not the post-restore
       ordering. A later candidate change invalidates them through the hash. */
    dictionary_identity_capture(dictionary_identity_slot(s),paths,count,before,emitted_mask);
    send_message(W_DICTIONARIES_REPLY,s->id,payload,(uint32_t)n);
    dictionary_diag_ok(a->electronic_count,emitted);
    free(payload);
    free(original_path.data);
    for(int i=0;i<count;i++){free(names[i].data);free(paths[i].data);} return 0;
bad:
    if(detail_restore_needed && a->focused && a->visible==was_visible && a->ordinal==(int)ordinal)
        (void)ensure_detail(s,ordinal);
    dictionary_diag_error(a,stage,emitted);
    free(payload);
    free(original_path.data);
    for(int i=0;i<count;i++){free(names[i].data);free(paths[i].data);} return failure;
}
static int dictionary_reply(host_session *s,uint32_t ordinal)
{
    return dictionary_reply_version(s,ordinal,1);
}
/* Explicit internal-link traversal. The LE resolves the word itself; this
 * worker only forwards the fixed BasicAux search shape, proves that the
 * candidate state and both revisions are fresh, and maps the resolving path
 * back to its previously published stable id. It never prepares, selects or
 * ensures a detail on its own, and any COMMIT/FORWARD is suppressed. */
static int dictionary_search_reply_version(host_session *s,uint32_t ordinal,const char *sourceId,const atok_text *word,uint32_t schema)
{
    if(!s) return -2;
    atok_adapter *a=&s->ui;
    if(!ordinary_session(s->id)||!a->focused||!a->visible||a->total<=0||
       a->ordinal!=(int)ordinal||a->page_count<=0||a->page_count>9||
       a->page_start<0||a->page_start>a->total||a->page_count>a->total-a->page_start||
       a->page_ordinal<=0||a->page_ordinal>a->page_count||
       a->ordinal!=a->page_start+a->page_ordinal) return -2;
    if(!valid_search_word(word)) return -2;
    int source_index=-1;
    int slot=dictionary_identity_slot(s);
    if(slot<0||!parse_electronic_id(sourceId,&source_index)) return -2;
    /* Disabled/never-exported metadata paths are routing identities only and
       must not become clickable sources. */
    if(!(dictionary_identity_published_mask(slot)&(1u<<source_index))||
       !dictionary_identity_path(slot,source_index)) return -2;
    const uint64_t before=detail_state_hash(a);
    if(dictionary_identity_hash[slot]!=before) return -2;
    unsigned mr=a->electronic_metadata_revision,br=a->electronic_body_revision;
    uint32_t seq=(uint32_t)(request_id?request_id:1);
    IMText text={.encoding=UTF16_CODESET,.char_length=word->length};
    text.text.utf_chars=word->data;
    dictionary_query_in_progress=1;dictionary_query_output_seen=0;
    int rc=host_basic_dictionary_search(s->id,ordinal,seq,&text);
    dictionary_query_in_progress=0;
    if(dictionary_query_output_seen) return -2;
    if(rc<0) return -1;
    if(detail_state_hash(a)!=before||a->focused!=1||a->visible!=1||a->ordinal!=(int)ordinal) return -2;
    if(a->electronic_metadata_revision==mr||a->electronic_body_revision==br) return -1;
    if(!text_equal(&a->electronic_heading,word)) return -1;
    const atok_text *body=atok_adapter_electronic_body(a);
    if(!body||!valid_wire_text(body)) return -1;
    unsigned resolved_mr=a->electronic_metadata_revision,resolved_br=a->electronic_body_revision;
    atok_text recovered_name={0};
    atok_text copied_name={0},copied_path={0},copied_body={0};
    const atok_text *name=NULL;
    int resolved=-1;
    int resolved_selected=-1;
    const atok_text *resolved_path=NULL;
    if(body->length) {
        int selected=a->electronic_selected;
        if(selected<0||selected>=a->electronic_count) return -1;
        resolved_selected=selected;
        /* A hit may only come from a provider the LE currently reports as raw
           enabled; a cached non-empty name/body must not hide a disabled slot. */
        if(!atok_adapter_electronic_raw_enabled(a,selected)) return -1;
        resolved_path=atok_adapter_electronic_path(a,selected);
        if(!resolved_path||!resolved_path->length||!valid_wire_text(resolved_path)) return -1;
        name=atok_adapter_electronic_name(a,selected);
        if(!name||!name->length) {
            if(recover_electronic_title(&recovered_name,resolved_path)) name=&recovered_name;
        }
        if(!name||!name->length||!valid_wire_text(name)) { free(recovered_name.data); return -1; }
        /* Initial metadata captures every configured path. A resolved path
           outside that set is unknown: fail closed instead of aliasing another
           dictionary's stable id onto it. */
        resolved=dictionary_identity_index(slot,resolved_path);
        if(resolved<0) { free(recovered_name.data); return -1; }
        if(copy_text_value(name,&copied_name)<0||copy_text_value(resolved_path,&copied_path)<0||
           copy_text_value(body,&copied_body)<0) {
            free(recovered_name.data);free(copied_name.data);free(copied_path.data);free(copied_body.data);return -1;
        }
    }
    unsigned char payload[WIRE_MAX-16];
    size_t n=0;
    wire_put(payload+n,schema);n+=4;
    wire_put(payload+n,ordinal);n+=4;
    if(n+4+2*word->length>WIRE_MAX-16){free(recovered_name.data);free(copied_name.data);free(copied_path.data);free(copied_body.data);return -1;}
    n+=put_text(payload+n,word->data,word->length);
    if(body->length) {
        char idbuf[32]; int idn=snprintf(idbuf,sizeof(idbuf),"electronic:%d",resolved);
        if(idn<=0||(size_t)idn>=sizeof(idbuf)) { free(recovered_name.data);free(copied_name.data);free(copied_path.data);free(copied_body.data);return -1; }
        UTFCHAR idunits[32]; for(int i=0;i<idn;i++) idunits[i]=(unsigned char)idbuf[i];
        if(n+4+2*(size_t)idn+4+2*copied_name.length+4+2*copied_body.length>WIRE_MAX-16){
            free(recovered_name.data);free(copied_name.data);free(copied_path.data);free(copied_body.data);return -1;
        }
        n+=put_text(payload+n,idunits,(size_t)idn);
        n+=put_text(payload+n,copied_name.data,copied_name.length);
        n+=put_text(payload+n,copied_body.data,copied_body.length);
    } else {
        n+=put_text(payload+n,NULL,0);
        n+=put_text(payload+n,NULL,0);
        n+=put_text(payload+n,NULL,0);
    }
    if(schema==2) {
        if(!body->length) {
            if(n+4>WIRE_MAX-16){free(recovered_name.data);free(copied_name.data);free(copied_path.data);free(copied_body.data);return -1;}
            wire_put(payload+n,0);n+=4;
        } else {
            size_t resource_budget=96u*1024u,raw_batch_calls=0,audio_total=0;
            char audio_id[32];int audio_idn=snprintf(audio_id,sizeof(audio_id),"electronic:%d",resolved);
            if(audio_idn<=0||(size_t)audio_idn>=sizeof(audio_id)||
               append_raw_resources(s->id,&copied_path,&copied_body,payload,&n,&resource_budget,a,before,&raw_batch_calls,audio_id,&audio_total)<0) {
                free(recovered_name.data);free(copied_name.data);free(copied_path.data);free(copied_body.data);return -1;
            }
            const atok_text *current_body=atok_adapter_electronic_body(a);
            const atok_text *current_path=NULL;
            if(a->electronic_selected>=0&&a->electronic_selected<a->electronic_count)
                current_path=atok_adapter_electronic_path(a,a->electronic_selected);
            if(detail_state_hash(a)!=before||a->focused!=1||a->visible!=1||a->ordinal!=(int)ordinal||
               a->electronic_selected!=resolved_selected||
               a->electronic_metadata_revision!=resolved_mr||a->electronic_body_revision!=resolved_br||
               !text_equal(&a->electronic_heading,word)||!text_equal(current_body,&copied_body)||
               !text_equal(current_path,&copied_path)) {
                free(recovered_name.data);free(copied_name.data);free(copied_path.data);free(copied_body.data);return -2;
            }
        }
    }
    send_message(W_DICTIONARY_SEARCH_REPLY,s->id,payload,(uint32_t)n);
    /* Only a successful hit publishes the resolved provider as a future
       clickable source. A miss leaves prior published ids untouched so old
       body links remain valid after a failed traversal. */
    if(body->length) dictionary_identity_published[slot]|=1u<<resolved;
    free(recovered_name.data);
    free(copied_name.data);free(copied_path.data);free(copied_body.data);
    return 0;
}
static int dictionary_search_reply(host_session *s,uint32_t ordinal,const char *sourceId,const atok_text *word)
{
    return dictionary_search_reply_version(s,ordinal,sourceId,word,1);
}
static int detail_reply(host_session *s)
{
    unsigned char payload[WIRE_MAX-16]; size_t n=0;
    atok_adapter *a=&s->ui;
    const atok_text *title=NULL,*body=NULL;
    uint32_t kind=0, ordinal=0;
    const int hidden_current=!a->visible && hidden_detail_ensure_current(s,(uint32_t)a->ordinal) &&
        s->hidden_detail_homonym_fresh && a->homonym_revision!=s->hidden_detail_ensure_homonym_revision;
    if (a->focused && ((a->visible && a->homonym_visible) || hidden_current) &&
        a->total>0 && a->total<=65535 &&
        a->page_count>0 && a->page_count<=9 && a->page_start>=0 &&
        a->page_start<=a->total && a->page_count<=a->total-a->page_start &&
        a->page_ordinal>0 && a->page_ordinal<=a->page_count &&
        a->ordinal==a->page_start+a->page_ordinal &&
        a->ordinal>0 && a->ordinal<=65535 && a->homonym_count>0 && a->homonym_count<=ATOK_HOMONYM_MAX) {
        const atok_text *candidate=&a->candidates[a->page_ordinal-1];
        if (candidate->data && candidate->length) {
            /* The LE HomonymID columns are the product identity: the page slot
               and the group entry carry the same opaque id. A group headword is
               the dictionary form and is never required to equal the candidate
               glyph. The older exact-word route stays as the fallback. */
            int paired=atok_adapter_homonym_pair(a,a->page_ordinal-1);
            if (paired>=0 && a->homonym_words[paired].data && a->homonym_words[paired].length &&
                a->homonym_notes[paired].data && a->homonym_notes[paired].length) {
                kind=1; ordinal=(uint32_t)a->ordinal;
                title=&a->homonym_words[paired]; body=&a->homonym_notes[paired];
            } else for (int i=0;i<a->homonym_count;i++)
                if (a->homonym_words[i].data && a->homonym_words[i].length==candidate->length &&
                    !memcmp(a->homonym_words[i].data,candidate->data,candidate->length*sizeof(UTFCHAR)) &&
                    a->homonym_notes[i].data && a->homonym_notes[i].length) {
                    kind=1; ordinal=(uint32_t)a->ordinal; title=candidate; body=&a->homonym_notes[i]; break;
                }
        }
    }
    wire_put(payload+n,1); n+=4; wire_put(payload+n,kind); n+=4; wire_put(payload+n,ordinal); n+=4;
    size_t lens[3]={kind?title->length:0,0,kind?body->length:0};
    if (lens[0]>32768 || lens[2]>32768 || 24+2*(lens[0]+lens[2])>WIRE_MAX-16) return -1;
    const atok_text *texts[2]={kind?title:NULL,kind?body:NULL};
    for (unsigned t=0;t<2;t++) if (texts[t]) {
        for (size_t i=0;i<texts[t]->length;i++) {
            uint32_t c=texts[t]->data[i];
            if (!c || (c>=0xdc00 && c<=0xdfff) ||
                (c>=0xd800 && c<=0xdbff &&
                 (i+1>=texts[t]->length || texts[t]->data[i+1]<0xdc00 || texts[t]->data[i+1]>0xdfff))) return -1;
            if (c>=0xd800 && c<=0xdbff) ++i;
        }
    }
    n+=put_text(payload+n,kind?title->data:NULL,lens[0]);
    n+=put_text(payload+n,NULL,0);
    n+=put_text(payload+n,kind?body->data:NULL,lens[2]);
    send_message(W_DETAIL_REPLY,s->id,payload,(uint32_t)n);
    return 0;
}
static int detail_group_reply(host_session *s)
{
    unsigned char payload[WIRE_MAX-16];
    size_t n=0, projected=0;
    atok_adapter *a=&s->ui;
    const atok_text *selected=NULL, *candidate=NULL, *title=NULL;
    uint32_t kind=0, ordinal=0, count=0;
    const int hidden_current=!a->visible && hidden_detail_ensure_current(s,(uint32_t)a->ordinal) &&
        s->hidden_detail_homonym_fresh && a->homonym_revision!=s->hidden_detail_ensure_homonym_revision;
    const int state_current=a->focused &&
        a->total>0 && a->total<=65535 &&
        a->page_count>0 && a->page_count<=9 && a->page_start>=0 && a->page_start<=a->total &&
        a->page_count<=a->total-a->page_start && a->page_ordinal>0 &&
        a->page_ordinal<=a->page_count && a->ordinal==a->page_start+a->page_ordinal &&
        a->ordinal>0 && a->ordinal<=65535;

    /* A valid over-limit group revokes the old cache at the adapter. Reply
     * explicitly so the engine closes a previously displayed detail instead of
     * retaining it as if this candidate simply had no body. This check must
     * precede homonym_visible because over-limit also clears visibility. */
    if (state_current && a->homonym_suppressed && a->homonym_suppressed_ordinal==a->ordinal) {
        wire_put(payload+n,2); n+=4;
        wire_put(payload+n,2); n+=4;
        wire_put(payload+n,0); n+=4;
        n+=put_text(payload+n,NULL,0);
        n+=put_text(payload+n,NULL,0);
        n+=put_text(payload+n,NULL,0);
        wire_put(payload+n,0); n+=4;
        send_message(W_DETAIL_REPLY,s->id,payload,(uint32_t)n);
        return 0;
    }

    if (state_current && ((a->visible && a->homonym_visible) || hidden_current) &&
        a->homonym_count>0 && a->homonym_count<=ATOK_HOMONYM_MAX) {
        candidate=&a->candidates[a->page_ordinal-1];
        if (!candidate->data && candidate->length) return -1;
        if (candidate->data && candidate->length) {
            int paired=atok_adapter_homonym_pair(a,a->page_ordinal-1);
            if (paired>=0 && a->homonym_words[paired].data && a->homonym_words[paired].length &&
                a->homonym_notes[paired].data && a->homonym_notes[paired].length) {
                selected=&a->homonym_notes[paired];
                title=&a->homonym_words[paired];
                kind=1;
                ordinal=(uint32_t)a->ordinal;
            } else for (int i=0; i<a->homonym_count; ++i) {
                const atok_text *word=&a->homonym_words[i];
                const atok_text *note=&a->homonym_notes[i];
                if ((!word->data && word->length) || (!note->data && note->length)) return -1;
                if (word->data && word->length==candidate->length &&
                    !memcmp(word->data,candidate->data,candidate->length*sizeof(UTFCHAR)) &&
                    note->data && note->length) {
                    selected=note;
                    title=candidate;
                    kind=1;
                    ordinal=(uint32_t)a->ordinal;
                    break;
                }
            }
        }
    }

    /* Validate and size every nonempty group member before writing any bytes. */
    projected=12;
    if (kind) {
        if (title->length>32768 || selected->length>32768) return -1;
        projected+=4+2*title->length + 4 + 4+2*selected->length + 4;
        for (int i=0; i<a->homonym_count; ++i) {
            const atok_text *word=&a->homonym_words[i];
            const atok_text *note=&a->homonym_notes[i];
            if ((!word->data && word->length) || (!note->data && note->length)) return -1;
            if (!word->length || !note->length) continue;
            if (word->length>32768 || note->length>32768) return -1;
            const atok_text *texts[2]={word,note};
            for (unsigned t=0; t<2; ++t) {
                for (size_t j=0; j<texts[t]->length; ++j) {
                    uint32_t c=texts[t]->data[j];
                    if (!c || (c>=0xdc00 && c<=0xdfff) ||
                        (c>=0xd800 && c<=0xdbff &&
                         (j+1>=texts[t]->length || texts[t]->data[j+1]<0xdc00 || texts[t]->data[j+1]>0xdfff)))
                        return -1;
                    if (c>=0xd800 && c<=0xdbff) ++j;
                }
            }
            const size_t entry_size=8+2*(word->length+note->length);
            if (projected>WIRE_MAX-16 || entry_size>WIRE_MAX-16-projected) return -1;
            projected+=entry_size;
            ++count;
        }
        if (!count) return -1;
    }
    if (projected>WIRE_MAX-16) return -1;

    wire_put(payload+n,2); n+=4;
    wire_put(payload+n,kind); n+=4;
    wire_put(payload+n,ordinal); n+=4;
    n+=put_text(payload+n,title ? title->data : NULL,title ? title->length : 0);
    n+=put_text(payload+n,NULL,0);
    n+=put_text(payload+n,selected ? selected->data : NULL,selected ? selected->length : 0);
    wire_put(payload+n,count); n+=4;
    for (int i=0; i<(kind ? a->homonym_count : 0); ++i) {
        const atok_text *word=&a->homonym_words[i];
        const atok_text *note=&a->homonym_notes[i];
        if (!word->length || !note->length) continue;
        n+=put_text(payload+n,word->data,word->length);
        n+=put_text(payload+n,note->data,note->length);
    }
    send_message(W_DETAIL_REPLY,s->id,payload,(uint32_t)n);
    return 0;
}
static void output(void *user,atok_output_kind kind,const void *data)
{
    if (peer<0) return; /* Cleanup callbacks are not IPC replies. */
    if(prediction_select_in_progress) {
        host_session *s=user;
        if(!s||s->id!=prediction_select_session||kind!=ATOK_COMMIT||!data||
           prediction_select_commit_length||prediction_select_output_bad) {
            prediction_select_output_bad=1; return;
        }
        const IMText *t=data;
        if(t->encoding!=UTF16_CODESET||t->char_length<=0||t->char_length>32768||
           !t->text.utf_chars) { prediction_select_output_bad=1; return; }
        /* char_length is unsigned; size_t keeps the whole bound and the
             surrogate-skip comparison same-signed (no -Wsign-compare). */
        for(size_t i=0;i<(size_t)t->char_length;i++) {
            uint32_t u=t->text.utf_chars[i];
            if(u>=0xd800&&u<=0xdbff) {
                if(++i>=(size_t)t->char_length||t->text.utf_chars[i]<0xdc00||t->text.utf_chars[i]>0xdfff) {prediction_select_output_bad=1;return;}
            } else if(u>=0xdc00&&u<=0xdfff) {prediction_select_output_bad=1;return;}
        }
        if((size_t)t->char_length!=prediction_select_expected_length||
           memcmp(t->text.utf_chars,prediction_select_expected,prediction_select_expected_length*sizeof(UTFCHAR))) {
            prediction_select_output_bad=1;return;
        }
        prediction_select_commit_length=(size_t)t->char_length;
        memcpy(prediction_select_commit,t->text.utf_chars,prediction_select_commit_length*sizeof(UTFCHAR));
        return;
    }
    if (ensure_in_progress || dictionary_query_in_progress) {
        /* A detail ensure must never become a commit/forward.  Drop the
         * callback here; the dispatch reports E_STATE and the engine keeps the
         * detail feature closed rather than feeding input from a query. */
        if(ensure_in_progress) ensure_output_seen=1;
        if(dictionary_query_in_progress) dictionary_query_output_seen=1;
        return;
    }
    host_session *s=user;
    if (dicut_session(s->id) || native_dicut_session(s->id)) { fputs("unexpected input output from DicUT role\n",stderr); _Exit(9); }
    if (refresh_in_progress) {
        /* The idle live settings reload must never derive application text.
         * Suppress any unexpected output and fail the reload closed rather
         * than change the application or pretend the refresh succeeded. */
        refresh_output_seen=1;
        fprintf(stderr,"IPC unexpected output during settings refresh session=%u kind=%d\n",
                s->id,(int)kind);
        return;
    }
    if (kind==ATOK_COMMIT) {
        const IMText *t=data;
        unsigned char buffer[4+2*32768];
        size_t n=put_text(buffer,t->text.utf_chars,t->char_length);
        send_message(W_COMMIT,s->id,buffer,(uint32_t)n);
    } else {
        const IMKeyEventStruct *k=data;
        unsigned char buffer[12];
        wire_put(buffer,k->keyCode); wire_put(buffer+4,k->keyChar); wire_put(buffer+8,k->modifier);
        send_message(W_FORWARD,s->id,buffer,sizeof(buffer));
    }
}
static void snapshot(host_session *s)
{
    atok_adapter *a=&s->ui;
    size_t action_count=atok_adapter_window_action_count(a);
    size_t required=52+6*a->preedit.length;
    for (int i=0;i<a->page_count;++i)
        required+=8+2*(a->candidates[i].length+atok_adapter_comment(a,i)->length);
    required+=8+4*a->page_count; /* schema 2 per-candidate detail flags */
    /* A stable public id is at most "electronic:9" (12 UTF-16 units),
       irrespective of the private path captured by the adapter. Reserve the
       maximum encoded action before constructing the actual safe id. */
    required+=48*action_count;
    if (required>WIRE_MAX-16) { fputs("snapshot output exceeds wire limit\n",stderr); _Exit(9); }
    unsigned char *buffer=malloc(WIRE_MAX-16);
    if (!buffer) _Exit(9);
    int fields[]={a->focused,a->visible,a->total,a->ordinal,a->page_count,
                  a->page_ordinal,a->page_start,a->caret};
    for (int i=0;i<8;++i) wire_put(buffer+4*i,fields[i]);
    size_t n=32+put_text(buffer+32,a->preedit.data,a->preedit.length);
    for (int i=0;i<a->page_count;++i)
        n+=put_text(buffer+n,a->candidates[i].data,a->candidates[i].length);
    wire_put(buffer+n,a->preedit.length); n+=4;
    for (size_t i=0;i<a->preedit.length;++i) { wire_put(buffer+n,a->preedit_feedback[i]); n+=4; }
    for (int i=0;i<a->page_count;++i) {
        const atok_text *comment=atok_adapter_comment(a,i);
        n+=put_text(buffer+n,comment->data,comment->length);
    }
    /* SNAPSHOT schema 2 trail: structured detail availability, one u32 per
     * candidate.  bit0 is the per-candidate HomonymID != 0 bit; all other
     * bits are reserved zero.  Candidate text and ordinary comments above are
     * transported unchanged. */
    wire_put(buffer+n,3); n+=4;
    wire_put(buffer+n,(uint32_t)a->page_count); n+=4;
    for (int i=0;i<a->page_count;++i) {
        uint32_t flags=(uint32_t)atok_adapter_has_homonym(a,i);
        if(s->availability_valid[i]&&s->availability_value[i]) flags|=2u;
        wire_put(buffer+n,flags); n+=4;
    }
    wire_put(buffer+n,(uint32_t)action_count); n+=4;
    for(size_t i=0;i<action_count;++i) {
        const atok_window_action *action=atok_adapter_window_action_at(a,i);
        wire_put(buffer+n,(uint32_t)(action->sequence>>32));n+=4;
        wire_put(buffer+n,(uint32_t)action->sequence);n+=4;
        wire_put(buffer+n,action->family);n+=4;wire_put(buffer+n,action->kind);n+=4;
        wire_put(buffer+n,action->origin);n+=4;
        int slot=dictionary_identity_slot(s),index=action->selected_dictionary_id.length
            ? dictionary_identity_index(slot,&action->selected_dictionary_id) : -1;
        char stable[32]; size_t idlen=0;
        if(index>=0) {
            int z=snprintf(stable,sizeof(stable),"electronic:%d",index);
            if(z>0 && (size_t)z<sizeof(stable)) idlen=(size_t)z;
        }
        wire_put(buffer+n,(uint32_t)idlen);n+=4;
        for(size_t j=0;j<idlen;++j){buffer[n++]=0;buffer[n++]=(unsigned char)stable[j];}
    }
    send_message(W_SNAPSHOT,s->id,buffer,(uint32_t)n);
    free(buffer);
    /* Action batches are single-request notifications, not heartbeat state. */
    atok_adapter_window_actions_begin(a,3);
}
static void error(uint32_t session,uint32_t code)
{
    unsigned char data[4]; wire_put(data,code); send_message(W_ERROR,session,data,4);
}
static int aux_command_allowed(const uint32_t *v,uint32_t ni,uint32_t ns)
{
    if (ni < 3) return 0;
    uint32_t cmd=v[2];
    if (cmd==0x04200005u || cmd==0x04200006u)
        return readonly_style_query_shape(v,ni,ns);
    /* Complete GetProperty envelope only: the final integer is the request's
     * own key count (ns-1), not an observed product count, token, or section. */
    if (cmd==0x04200003u) return ni==5 && ns>=2 && v[0]==ni && v[1]==ns && v[4]==ns-1;
    if ((cmd&0xffff0000u)==0x01900000u)
        return ((cmd&0xffffu)>=1 && (cmd&0xffffu)<=17) || (cmd&0xffffu)==19;
    if (cmd==0xff200000u) return ni==7 && ns==0 && v[0]==ni && v[1]==ns;
    if (cmd==0xff200001u) return ni==5 && ns==3;
    if (cmd==0xff200004u || cmd==0xff200006u || cmd==0xff200007u ||
        cmd==0xff200009u || cmd==0xff200012u || cmd==0xff200013u)
        return ni>=2 && v[0]==ni && v[1]==ns;
    return 0;
}
static int dicut_family(uint32_t command)
{
    return (command&0xff000000u)==0xff000000u ||
           (command&0xffff0000u)==0x05200000u;
}
/* Replay the canonical PropertyAux Main Finish to every pre-existing ordinary
 * input session. Only ROLE_NORMAL sessions are eligible; GUI (PropertyAux,
 * native settings) and DicUT roles are excluded. The request uses the existing
 * host_aux_get channel and is validated against the exact canonical ACK. Any
 * mismatch or unexpected application output fails closed: the caller poisons
 * further input rather than continue on stale, untrusted context state. */
static int refresh_ordinary_sessions(uint32_t owner)
{
    static const int finish[]={4,0,0x0420000au,(int)REFRESH_FINISH_TOKEN};
    int focused=0;
    refresh_output_seen=0;
    /* The same all-session idle barrier that guards a GUI Save must hold:
     * no context may have pending composition or a shown UI while the live
     * reload runs, so the reload cannot derive application text. */
    for (int i=0;i<HOST_SESSIONS;++i) {
        host_session *item=host_slot(i);
        if (!item) continue;
        if (item->ui.preedit.length || item->ui.visible) return -1;
        if (item->ui.focused && ++focused>1) return -1;
    }
    for (int i=0;i<HOST_SESSIONS;++i) {
        host_session *target=host_slot(i);
        if (!target || target->id==owner || gui_role[i]!=ROLE_NORMAL) continue;
        IMAuxDrawCallbackStruct *reply=NULL;
        /* host_aux_get may internally re-focus a non-last-focused session while
         * it handles the event; adapter focus bits are not changed and the
         * public focus state is left to the client's own FOCUS requests. */
        refresh_in_progress=1;
        int rc=host_aux_get(target->id,4,4,finish,0,NULL,&reply);
        refresh_in_progress=0;
        int ok=rc==0 && reply && reply->count_integer_values==6 && reply->count_string_values==0 &&
               reply->integer_values && reply->integer_values[0]==6 && reply->integer_values[1]==0 &&
               reply->integer_values[2]==0x0430000a && reply->integer_values[3]==(int)REFRESH_FINISH_TOKEN &&
               reply->integer_values[4]==1 && reply->integer_values[5]==0;
        if (rc==0) host_aux_get_done(target->id);
        if (!ok || refresh_output_seen) return -1;
    }
    return 0;
}
/* Fixed-reason AUX_GET engine-failure diagnostics. Exactly one
 * `ATOK detail component=aux_failure event=failed reason=<fixed>` line goes to
 * stderr for an AUX_GET whose result maps to E_ENGINE (result -2), even with
 * ATOK_IPC_DIAG disabled. Reasons name only the failing branch: no path,
 * value, token or errno. The readonly guard close wins over an earlier
 * reason; success, E_STATE (-3) and E_REQUEST (-1) stay silent. `detail` is a
 * fixed second field for reason=abbrev_value only, and `fields` (1..5) a
 * bounded third field for detail=fieldcount only; neither is passed for any
 * other reason. */
static void aux_failure(const char *reason,const char *detail,unsigned fields)
{
    if(detail&&fields)
        fprintf(stderr,"ATOK detail component=aux_failure event=failed reason=%s detail=%s fields=%u\n",reason,detail,fields);
    else if(detail)
        fprintf(stderr,"ATOK detail component=aux_failure event=failed reason=%s detail=%s\n",reason,detail);
    else
        fprintf(stderr,"ATOK detail component=aux_failure event=failed reason=%s\n",reason);
    fflush(stderr);
}
static int aux_get(const wire_message *m, int saving)
{
    uint32_t index=0,ni=0,ns=0; aux_value *input=NULL,*output_values=NULL;
    uint32_t out_ni=0,out_ns=0; IMAuxDrawCallbackStruct *reply=NULL;
    uint32_t *integers=NULL,*out_integers=NULL; IMText *texts=NULL; UTFCHAR **storage=NULL;
    unsigned char *encoded=NULL; size_t encoded_len=0; int result=-1, called=0, attempted=0, guard=0;
    const char *failure_reason=NULL; /* NULL while no engine failure has been classified */
    const char *failure_detail=NULL; /* abbrev_value metadata only; reset per call */
    unsigned failure_fields=0; /* bounded fieldcount metadata; reset per call */
    uint16_t **profile_allocations=NULL; unsigned profile_emitted=0;
    uint16_t *bitmask_allocations[2]={0}; unsigned bitmask_emitted=0;
    uint16_t **edict_allocations=NULL; unsigned edict_emitted=0;
    uint16_t **abbrev_allocations=NULL; unsigned abbrev_emitted=0;
    /* The installed native dictionary route is authorized by its own explicit
     * argv capability and the pinned native store, never by fresh attestation.
     * Its dedicated route is strict: a PropertyAux index/command or an unknown
     * shape is an E_STATE authorization failure, not a request error. */
    const int native_dicut=saving==3 && native_dicut_session(m->session);
    if (native_dicut && (!native_dicut_enabled || !host_native_mode())) { result=-3; goto done; }
    /* Decode strings separately from the integer prefix; all offsets are bounded by codec. */
    if (m->length<12) goto done;
    index=wire_u32(m->data); ni=wire_u32(m->data+4); ns=wire_u32(m->data+8);
    if (saving==3 ? index!=5 : index!=4) { if (native_dicut) result=-3; goto done; }
    if (!ni || ni>AUX_WIRE_MAX_VALUES || ns>AUX_WIRE_MAX_VALUES ||
        ni>(m->length-12)/4) goto done;
    integers=calloc(ni,sizeof(*integers));
    if (!integers) { result=-2; failure_reason="allocation"; goto done; }
    for (uint32_t i=0;i<ni;++i) integers[i]=wire_u32(m->data+12+4*i);
    if (saving==2) {
        if (native_gui_session(m->session)) {
            /* Installed native store settings: creation already required an
             * explicit opt-in launcher, so only the store lock and the
             * separate Save opt-in remain. */
            if (!native_gui_enabled || !host_native_mode() || !allow_native_save) { result=-3; goto done; }
        } else if (host_native_mode() || !allow_native_save || !fresh_store_attested || !gui_session(m->session)) { result=-3; goto done; }
        if (native_save_pending && native_save_owner!=m->session) { result=-3; goto done; }
        if (ni<3 || ((integers[2]==0x0420000a || integers[2]==0x0420000b) &&
            (!native_save_pending || native_save_owner!=m->session)) ||
            (integers[2]==0x0420000a && !native_property_pending) ||
            (integers[2]!=0x04200004 && integers[2]!=0x04200008 && integers[2]!=0x04200009 &&
             integers[2]!=0x0420000a && integers[2]!=0x0420000b)) goto done;
    } else if (saving==3) {
        if (native_dicut) {
            /* Authorization already checked above; require the real DicUT
             * negotiation shape on the pinned native store. */
            if (ni<4 || integers[0]!=ni || integers[1]!=ns || !dicut_family(integers[2])) { result=-3; goto done; }
        } else if (host_native_mode() || !allow_dicut_initial_view || !fresh_store_attested || !dicut_session(m->session) ||
            ni<4 || integers[0]!=ni || integers[1]!=ns || !dicut_family(integers[2])) { result=-3; goto done; }
        } else if (saving) {
        if (host_native_mode()) { result=-3; goto done; }
        const char *opt=getenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE");
        int enabled=allow_kana_save && opt && strcmp(opt,"1")==0;
        if (ni<3) goto done;
        if (save_unknown) { result=-3; goto done; }
        if (integers[2]==0x04200004) {
            if (ni==5 && ns==1) {
                if (save_owner && save_owner!=m->session) { result=-3; goto done; }
                if (integers[0]!=5 || integers[1]!=1 || integers[3]==0 || integers[4]!=0) goto done;
            } else if (save_owner || ni!=5 || ns!=3 || integers[0]!=5 || integers[1]!=3 ||
                integers[3]==0 || integers[4]!=1) goto done;
            if (!enabled) { result=-3; goto done; }
        } else if (integers[2]==0x0420000a) {
            if (!enabled && ni==4 && ns==0 && integers[0]==4 && integers[1]==0 &&
                integers[2]==0x0420000a) { result=-3; goto done; }
            if (!kana_finish_allowed(integers,ni,ns,enabled,1)) goto done;
            if (save_owner!=m->session) { result=-3; goto done; }
        } else goto done;
    } else if (!aux_command_allowed(integers,ni,ns)) goto done;
    if (aux_wire_decode(m->data,m->length,&index,&ni,&input,&ns)<0) goto done;
    if (saving==2) {
        if (!native_save_payload_allowed(index,integers,ni,input,ns)) goto done;
    } else if (saving && integers[2]==0x04200004) {
        const char *opt=getenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE");
        int enabled=allow_kana_save && opt && strcmp(opt,"1")==0;
        if (ns==1 ? !kana_noop_save_allowed(integers,ni,input,ns,enabled) : !kana_save_allowed(integers,ni,input,ns,enabled)) goto done;
    }
    if (readonly_style_query_shape(integers,ni,ns) &&
        !readonly_style_units(input[0].units,input[0].length)) goto done;
    texts=calloc(ns ? ns : 1,sizeof(*texts)); storage=calloc(ns ? ns : 1,sizeof(*storage));
    if (!texts || !storage) { result=-2; failure_reason="allocation"; goto done; }
    for (uint32_t i=0;i<ns;++i) {
        texts[i].encoding=UTF16_CODESET; texts[i].char_length=input[i].length;
        if (input[i].length) {
            storage[i]=malloc((size_t)input[i].length*sizeof(UTFCHAR));
            if (!storage[i]) { result=-2; failure_reason="allocation"; goto done; }
            memcpy(storage[i],input[i].units,(size_t)input[i].length*sizeof(UTFCHAR));
            texts[i].text.utf_chars=storage[i];
        }
    }
    if (!saving && (integers[2]==0x04200003u || readonly_style_query_shape(integers,ni,ns))) {
        if (host_readonly_begin(integers[2])<0) { result=-2; failure_reason="readonly_begin"; goto done; }
        guard=1;
    }
    attempted=1;
    if (host_aux_get(m->session,(int)index,(int)ni,(const int *)integers,(int)ns,texts,&reply)<0) { result=-2; failure_reason="host_get"; goto done; }
    called=1;
    if (!reply || reply->count_integer_values<0 || reply->count_integer_values>4096 ||
        reply->count_string_values<0 || reply->count_string_values>4096 ||
        (reply->count_integer_values && !reply->integer_values) ||
        (reply->count_string_values && !reply->string_values)) { result=-2; failure_reason="reply_shape"; goto done; }
    out_ni=(uint32_t)reply->count_integer_values; out_ns=(uint32_t)reply->count_string_values;
    if (out_ni) {
        out_integers=malloc((size_t)out_ni*sizeof(*out_integers));
        if (!out_integers) { result=-2; failure_reason="allocation"; goto done; }
        for (uint32_t i=0;i<out_ni;++i) out_integers[i]=(uint32_t)reply->integer_values[i];
    }
    if (saving==1) {
        uint32_t command=integers[2];
        int noop=command==0x04200004 && ns==1;
        if ((command==0x04200004 && (out_ni!=6 || out_ns!=0)) ||
            (command==0x0420000a && ((out_ni!=6 && out_ni!=7) || out_ns!=0)) ||
            out_ni<6 || out_integers[0]!=out_ni || out_integers[1]!=out_ns ||
            out_integers[2]!=command+0x00100000u || out_integers[4]!=1 || out_integers[5]!=0 ||
            out_integers[3]!=integers[3]) { result=-2; failure_reason="reply_shape"; goto done; }
        if (command==0x04200004 && !noop) {
            save_owner=m->session;
            save_expected_mode=(input[2].length==3 && input[2].units[0]==0x30ab) ? 1 : 0;
        }
    } else if (saving==2) {
        uint32_t command=integers[2];
        if (out_ni!=6 || out_ns!=0 || out_integers[0]!=6 || out_integers[1]!=0 ||
            out_integers[2]!=command+0x00100000u || out_integers[3]!=integers[3] ||
            out_integers[4]!=1 || out_integers[5]!=0) { result=-2; failure_reason="reply_shape"; goto done; }
    }
    output_values=calloc(out_ns ? out_ns : 1,sizeof(*output_values));
    if (!output_values) { result=-2; failure_reason="allocation"; goto done; }
    for (uint32_t i=0;i<out_ns;++i) {
        IMText *t=&reply->string_values[i];
        if (t->encoding!=UTF16_CODESET || t->char_length>32768 ||
            (t->char_length && !t->text.utf_chars)) { result=-2; failure_reason="reply_text"; goto done; }
        output_values[i].length=(uint32_t)t->char_length;
        output_values[i].units=(uint16_t *)t->text.utf_chars;
    }
    if (!saving && (gui_session(m->session) || native_gui_session(m->session)) && ni==5 && integers[2]==0x04200003) {
        profile_allocations=calloc(ns?ns:1,sizeof(*profile_allocations));
        if (!profile_allocations) { result=-2; failure_reason="allocation"; goto done; }
        if (dicset_get_reply(m->session,integers,ni,ns,input,out_ni,out_ns,out_integers,output_values,&profile_emitted,profile_allocations)<0) { result=-2; failure_reason=overlay_failure_reason?overlay_failure_reason:"dicset_reply"; goto done; }
    }
    if (!saving && (gui_session(m->session) || native_gui_session(m->session)) && ni==5 && integers[2]==0x04200003) {
        if (bitmask_get_reply(m->session,integers,ni,ns,input,out_ni,out_ns,out_integers,output_values,&bitmask_emitted,bitmask_allocations)<0) { result=-2; failure_reason="bitmask_reply"; goto done; }
    }
    if (!saving && (gui_session(m->session) || native_gui_session(m->session)) && ni==5 && integers[2]==0x04200003) {
        edict_allocations=calloc(ns?ns:1,sizeof(*edict_allocations));
        if (!edict_allocations) { result=-2; failure_reason="allocation"; goto done; }
        if (edict_get_reply(m->session,integers,ni,ns,input,out_ni,out_ns,out_integers,output_values,&edict_emitted,edict_allocations)<0) { result=-2; failure_reason="edict_reply"; goto done; }
    }
    if (!saving && (gui_session(m->session) || native_gui_session(m->session)) && ni==5 && integers[2]==0x04200003) {
        abbrev_allocations=calloc(ns?ns:1,sizeof(*abbrev_allocations));
        if (!abbrev_allocations) { result=-2; failure_reason="allocation"; goto done; }
        /* abbrev_get_reply keeps its plain int return; the file-level
         * abbrev_profile / value-level abbrev_value split is carried by the
         * file-scope reason set on its failure path. */
        if (abbrev_get_reply(m->session,integers,ni,ns,input,out_ni,out_ns,out_integers,output_values,&abbrev_emitted,abbrev_allocations)<0) { result=-2; failure_reason=overlay_failure_reason; failure_detail=overlay_failure_detail; failure_fields=overlay_failure_field_count; goto done; }
    }
    if (aux_wire_encode(index,out_integers,out_ni,output_values,out_ns,&encoded,&encoded_len)<0) { result=-2; failure_reason="encode"; goto done; }
    if (profile_emitted && ipc_diag) fprintf(stderr,"IPC_DIAG stage=dicset_profile emitted=%u\n",profile_emitted);
    if (bitmask_emitted && ipc_diag) fprintf(stderr,"IPC_DIAG stage=bitmask_profile emitted=%u\n",bitmask_emitted);
    if (abbrev_emitted && ipc_diag) fprintf(stderr,"IPC_DIAG stage=abbrev_profile emitted=%u\n",abbrev_emitted);
    if (saving==2 && integers[2]==0x0420000a) {
        /* The authorized installed-native-GUI Main Finish was just verified
         * with the exact canonical 6-integer ACK above. Replay it to the
         * pre-existing ordinary input sessions before the external ACK is
         * returned, so already-open contexts adopt the saved settings without
         * recreation. The request/owner gate (native_save_pending) is
         * consumed by clearing it either way; a partial failure is not
         * retried and poisons further input instead of pretending success. */
        if (refresh_ordinary_sessions(m->session)<0) {
            native_save_pending=0; native_property_pending=0; native_save_owner=0;
            refresh_poison=1;
            fprintf(stderr,"IPC settings refresh failed; input blocked\n");
            result=-2; failure_reason="reply_shape"; goto done;
        }
    }
    if (saving==1 && integers[2]==0x0420000a) {
        static uint16_t section_units[]={0x5165,0x529b,0x30fb,0x5909,0x63db};
        static uint16_t key_units[]={0x6f22,0x5b57,0x5165,0x529b,0x30e2,0x30fc,0x30c9};
        uint32_t get[]={5,2,0x04200003,19,1};
        IMText query[2]={{.encoding=UTF16_CODESET,.char_length=5},
                         {.encoding=UTF16_CODESET,.char_length=7}};
        query[0].text.utf_chars=section_units; query[1].text.utf_chars=key_units;
        IMAuxDrawCallbackStruct *readback=NULL;
        host_aux_get_done(m->session); called=0;
        int read_rc=host_aux_get(m->session,4,5,(const int *)get,2,query,&readback);
        int mode=-1, valid=0;
        if (read_rc>=0 && readback && readback->count_integer_values==7 &&
            readback->count_string_values==3 && readback->integer_values && readback->string_values) {
            uint32_t ints[7]; aux_value values[3];
            for (int i=0;i<7;++i) ints[i]=(uint32_t)readback->integer_values[i];
            for (int i=0;i<3;++i) {
                IMText *t=&readback->string_values[i];
                if (t->encoding!=UTF16_CODESET || t->char_length>32768 ||
                    (t->char_length && !t->text.utf_chars)) { failure_reason="reply_text"; break; }
                values[i].length=(uint32_t)t->char_length;
                values[i].units=(uint16_t *)t->text.utf_chars;
                if (i==2 && kana_mode_from_reply(ints,7,values,3,19,&mode)==0 && mode==save_expected_mode)
                    valid=1;
            }
        }
        if (read_rc>=0) host_aux_get_done(m->session);
        if (!valid) { save_unknown=1; result=-2; failure_reason="reply_shape"; goto done; }
        save_owner=0; save_expected_mode=-1;
    }
    if (saving==2) {
        if (integers[2]==0x04200004 || integers[2]==0x04200008 || integers[2]==0x04200009) {
            native_save_pending=1; native_save_owner=m->session;
            if(integers[2]==0x04200004) native_property_pending=1;
        } else if(integers[2]==0x0420000a) {
            native_save_pending=0; native_property_pending=0; native_save_owner=0;
        } else if(integers[2]==0x0420000b && !native_property_pending) {
            native_save_pending=0; native_save_owner=0;
        }
    }
    if (ipc_diag) {
        fprintf(stderr,"IPC_DIAG stage=aux_reply_ints request=%u session=%u cmd=0x%08x ni=%u ns=%u ints=",
                m->request,m->session,integers[2],out_ni,out_ns);
        for (uint32_t i=0;i<out_ni;++i)
            fprintf(stderr,"%s%u",i ? "," : "",out_integers[i]);
        fputc('\n',stderr);
        fflush(stderr);
    }
    result=0;
done:
    if (saving==1 && attempted && result<0) save_unknown=1;
    if (called) host_aux_get_done(m->session);
    for (size_t i=0;i<profile_emitted;++i) free(profile_allocations[i]);
    free(profile_allocations);
    for (size_t i=0;i<2;++i) free(bitmask_allocations[i]);
    for (size_t i=0;i<edict_emitted;++i) free(edict_allocations[i]);
    free(edict_allocations);
    for (size_t i=0;i<abbrev_emitted;++i) free(abbrev_allocations[i]);
    free(abbrev_allocations);
    if (guard && host_readonly_end()<0) { result=-2; failure_reason="readonly_end"; }
    /* result==-2 is exactly the dispatch E_ENGINE mapping; -1/-3 stay silent.
     * readonly_end has already replaced any earlier reason above, and detail
     * follows only the surviving abbrev_value reason. */
    if (result==-2 && failure_reason)
        aux_failure(failure_reason,
                    !strcmp(failure_reason,"abbrev_value")?failure_detail:NULL,
                    !strcmp(failure_reason,"abbrev_value")&&failure_detail&&
                    !strcmp(failure_detail,"fieldcount")?failure_fields:0);
    if (result==0) send_message(W_AUX_REPLY,m->session,encoded,(uint32_t)encoded_len);
    free(encoded); free(out_integers); free(output_values); aux_wire_values_free(input,ns);
    if (storage) { for (uint32_t i=0;i<ns;++i) free(storage[i]); }
    free(storage); free(texts); free(integers);
    return result;
}
static int aux_set_dicut(const wire_message *m)
{
    uint32_t index=0,ni=0,ns=0; aux_value *values=NULL;
    uint32_t *integers=NULL; IMText *texts=NULL; UTFCHAR **storage=NULL;
    int result=-1;
    int native=native_dicut_session(m->session);
    if (native) {
        /* Dedicated native dictionary authorization on the pinned store. A
         * decoded index/shape mismatch is an authorization failure (E_STATE),
         * while malformed framing below stays a request error. */
        if (!native_dicut_enabled || !host_native_mode()) return -3;
    } else if (host_native_mode() || !allow_dicut_initial_view || !fresh_store_attested || !dicut_session(m->session)) return -3;
    if (aux_wire_decode(m->data,m->length,&index,&ni,&values,&ns)<0) return -1;
    if (index!=5 || ni<4) { if (native) result=-3; goto done; }
    integers=calloc(ni,sizeof(*integers));
    if (!integers) { result=-2; goto done; }
    if (m->length<12+4u*ni) { if (native) result=-3; goto done; }
    for (uint32_t i=0;i<ni;i++) integers[i]=wire_u32(m->data+12+4*i);
    if (integers[0]!=ni || integers[1]!=ns || !dicut_family(integers[2])) { if (native) result=-3; goto done; }
    texts=calloc(ns?ns:1,sizeof(*texts)); storage=calloc(ns?ns:1,sizeof(*storage));
    if (!texts || !storage) { result=-2; goto done; }
    for (uint32_t i=0;i<ns;i++) {
        texts[i].encoding=UTF16_CODESET; texts[i].char_length=values[i].length;
        if (values[i].length) {
            storage[i]=malloc((size_t)values[i].length*sizeof(UTFCHAR));
            if (!storage[i]) { result=-2; goto done; }
            memcpy(storage[i],values[i].units,(size_t)values[i].length*sizeof(UTFCHAR));
            texts[i].text.utf_chars=storage[i];
        }
    }
    result=host_aux_set(m->session,5,(int)ni,(const int *)integers,(int)ns,texts)<0 ? -2 : 0;
done:
    if (storage) for (uint32_t i=0;i<ns;i++) free(storage[i]);
    free(storage); free(texts); free(integers); aux_wire_values_free(values,ns);
    return result;
}
/* Wire-level shape of an explicit traversal request. This is validated here
 * as well as in the client encoder; the worker never trusts a payload that
 * could carry an AUX command, index or raw path. */
static int search_request_parse(const unsigned char *p,uint32_t n,uint32_t *ordinal,
                                char *source,size_t source_cap,atok_text *word,
                                UTFCHAR *units,size_t unit_cap)
{
    if(!p||n<8||(wire_u32(p)!=1&&wire_u32(p)!=2)) return -1;
    uint32_t ord=wire_u32(p+4);
    if(ord<1||ord>65535) return -1;
    size_t off=8;
    if(n-off<4) return -1;
    uint32_t sl=wire_u32(p+off);off+=4;
    if(sl!=12||sl+1>source_cap||(size_t)sl*2>n-off) return -1;
    for(uint32_t i=0;i<sl;i++) {
        uint32_t c=((uint32_t)p[off]<<8)|p[off+1];off+=2;
        if(c<0x21||c>0x7e) return -1;
        source[i]=(char)c;
    }
    source[sl]=0;
    int index=0;
    if(!parse_electronic_id(source,&index)) return -1;
    if(n-off<4) return -1;
    uint32_t wl=wire_u32(p+off);off+=4;
    if(wl<1||wl>256||wl>unit_cap||(size_t)wl*2>n-off) return -1;
    for(uint32_t i=0;i<wl;i++) {
        units[i]=(UTFCHAR)(((uint32_t)p[off]<<8)|p[off+1]);off+=2;
    }
    if(off!=n) return -1;
    word->data=units;word->length=wl;
    if(!valid_search_word(word)) return -1;
    *ordinal=ord;
    return 0;
}
static int prediction_displayable(const atok_adapter *a)
{
    if (!(a->focused && !a->visible && a->total==0 && a->ordinal==0 &&
        a->page_count==0 && a->page_ordinal==0 && a->page_start==0 &&
        a->preedit.length>0 && a->prediction_visible && a->prediction_revision!=0 &&
        a->prediction_count>=1 && a->prediction_count<=8 &&
        a->prediction_kind>=1 && a->prediction_kind<=2 &&
        a->prediction_cursor>=0 && a->prediction_cursor<=a->prediction_count)) return 0;
    for(int i=0;i<a->prediction_count;i++) if(!a->prediction_candidates[i].length||!a->prediction_candidates[i].data)return 0;
    return 1;
}
static int prediction_reply(host_session *s)
{
    atok_adapter *a=&s->ui;
    int visible=prediction_displayable(a);
    int count=visible?a->prediction_count:0;
    size_t n=28;
    for(int i=0;i<count;i++) { if(a->prediction_candidates[i].length>32768)return -1; n+=4+2*a->prediction_candidates[i].length; }
    if(n>WIRE_MAX-16)return -1;
    unsigned char *p=malloc(n);
    if(!p)return -1;
    wire_put(p,2); wire_put(p+4,visible?(uint32_t)(a->prediction_revision>>32):0);
    wire_put(p+8,visible?(uint32_t)a->prediction_revision:0); wire_put(p+12,visible?1:0);
    wire_put(p+16,(uint32_t)count); wire_put(p+20,visible?(uint32_t)a->prediction_cursor:0);
    wire_put(p+24,visible?(uint32_t)a->prediction_kind:0);
    size_t off=28; for(int i=0;i<count;i++)off+=put_text(p+off,a->prediction_candidates[i].data,a->prediction_candidates[i].length);
    send_message(W_PREDICTION_REPLY,s->id,p,(uint32_t)off); free(p);
    s->prediction_advertised=visible; s->prediction_consumed=0;
    s->prediction_advertised_revision=visible?a->prediction_revision:0;
    s->prediction_state_hash=detail_state_hash(a);
    return 0;
}
/* Read-only projection of the adapter's owned ExplainView cache. No LE call,
 * no AUX event and no input output happens here: the 0x87 payloads were
 * already decoded synchronously during the preceding KEY dispatch. The
 * request carries only its schema, so a client cannot select entries, words
 * or AUX indices. Anything the adapter wrongly holds is degraded to the empty
 * state instead of being partially transmitted. */
static int explain_reply(host_session *s)
{
    atok_adapter *a=&s->ui;
    if(a->preedit.length>32768 || (a->preedit.length && !a->preedit.data)) return -1;
    int visible=a->focused && a->explain_count>0 && a->explain_visible;
    int count=visible?a->explain_count:0;
    if(count>ATOK_EXPLAIN_MAX || (visible && a->explain_revision==0)) { visible=0; count=0; }
    size_t units=0;
    for(int i=0;visible && i<count;i++) {
        const atok_text *text=&a->explain_texts[i], *flags=&a->explain_flags[i];
        uint32_t type=a->explain_types[i];
        if((type!=0&&type!=2&&type!=3&&type!=4) ||
           !text->length || text->length>ATOK_EXPLAIN_MAX_UNITS || !text->data ||
           flags->length!=text->length || (flags->length&&!flags->data)) { visible=0; count=0; break; }
        for(size_t j=0;visible&&j<flags->length;++j)
            if(flags->data[j]!='0'&&flags->data[j]!='1') visible=0;
        units+=text->length;
        if(units>ATOK_EXPLAIN_TOTAL_UNITS) { visible=0; count=0; break; }
    }
    if(!visible) count=0;
    uint64_t revision=visible?a->explain_revision:0;
    size_t n=24+2*a->preedit.length;
    for(int i=0;i<count;i++) {
        size_t length=a->explain_texts[i].length;
        n+=12+4*length;
        if(n>WIRE_MAX-16) return -1;
    }
    if(n>WIRE_MAX-16) return -1;
    unsigned char *p=malloc(n);
    if(!p) return -1;
    size_t off=0;
    wire_put(p+off,1); off+=4;
    wire_put(p+off,(uint32_t)(revision>>32)); off+=4;
    wire_put(p+off,(uint32_t)revision); off+=4;
    wire_put(p+off,visible?1u:0u); off+=4;
    wire_put(p+off,(uint32_t)count); off+=4;
    off+=put_text(p+off,a->preedit.data,a->preedit.length);
    for(int i=0;i<count;i++) {
        wire_put(p+off,a->explain_types[i]); off+=4;
        off+=put_text(p+off,a->explain_texts[i].data,a->explain_texts[i].length);
        off+=put_text(p+off,a->explain_flags[i].data,a->explain_flags[i].length);
    }
    send_message(W_EXPLAIN_REPLY,s->id,p,(uint32_t)off); free(p);
    return 0;
}
static int dispatch(const wire_message *m)
{
    uint32_t err=0; int stop=0;
    host_session *s=host_find(m->session);
    uint32_t n=m->length;
    const unsigned char *p=m->data;
    diag_type=m->type; diag_session=m->session;
    if(s) atok_adapter_window_actions_begin(&s->ui,m->type==W_KEY?1u:
        (m->type==W_FOCUS||m->type==W_DESTROY?3u:2u));
    diag("dispatch",m->length);
    if (!m->request) err=E_REQUEST;
    else if (m->type==W_STOP) {
        if (m->session || n) err=E_REQUEST;
        else stop=1;
    } else if (m->type==W_CREATE || m->type==W_CREATE_GUI || m->type==W_CREATE_DICUT || m->type==W_CREATE_NATIVE_GUI ||
               m->type==W_CREATE_NATIVE_DICUT) {
        if (!m->session || n) err=E_REQUEST;
        else if (s) err=E_SESSION;
        else if (m->type==W_CREATE_GUI && (host_native_mode() || (!allow_kana_save && !allow_native_save) || !fresh_store_attested)) err=E_STATE;
        else if (m->type==W_CREATE_DICUT && (host_native_mode() || !allow_dicut_initial_view || !fresh_store_attested)) err=E_STATE;
        else if (m->type==W_CREATE_NATIVE_GUI && !(native_gui_enabled && host_native_mode())) err=E_STATE;
        else if (m->type==W_CREATE_NATIVE_DICUT && !(native_dicut_enabled && host_native_mode())) err=E_STATE;
        else {
            int used=0;
            for (int i=0;i<HOST_SESSIONS;++i) if (host_slot(i)) ++used;
            if (used==HOST_SESSIONS) err=E_LIMIT;
            else if (host_create(m->session)<0) err=E_ENGINE;
            else {
                dictionary_identity_clear(dictionary_identity_slot(host_find(m->session)));
                for (int i=0;i<HOST_SESSIONS;++i) { host_session *slot=host_slot(i); if (slot && slot->id==m->session) gui_role[i]=(m->type==W_CREATE_GUI ? ROLE_PROPERTYAUX : m->type==W_CREATE_DICUT ? ROLE_DICUT : m->type==W_CREATE_NATIVE_GUI ? ROLE_NATIVE_PROPERTYAUX : m->type==W_CREATE_NATIVE_DICUT ? ROLE_NATIVE_DICUT : ROLE_NORMAL); }
            }
        }
    } else if (!s) err=E_SESSION;
    else if (native_gui_session(m->session) && m->type!=W_AUX_GET && m->type!=W_NATIVE_SAVE && m->type!=W_DESTROY) err=E_STATE;
    else if (m->type==W_GET_DETAIL && !ordinary_session(m->session)) err=E_STATE;
    else if (m->type==W_ENSURE_DETAIL && !ordinary_session(m->session)) err=E_STATE;
    else if (m->type==W_QUERY_DICTIONARIES && !ordinary_session(m->session)) err=E_STATE;
    else if (m->type==W_QUERY_DICTIONARY_AVAILABILITY && !ordinary_session(m->session)) err=E_STATE;
    else if (m->type==W_SEARCH_DICTIONARY && !ordinary_session(m->session)) err=E_STATE;
    else if (m->type==W_QUERY_CURRENT_SPAN && !ordinary_session(m->session)) err=E_STATE;
    else if ((m->type==W_QUERY_PREDICTION || m->type==W_SELECT_PREDICTION) && !ordinary_session(m->session)) err=E_STATE;
    else if (m->type==W_QUERY_EXPLAIN && !ordinary_session(m->session)) err=E_STATE;
    else if (dicut_session(m->session) && m->type!=W_DICUT_INITIAL && m->type!=W_DICUT_SET && m->type!=W_DESTROY) err=E_STATE;
    else if (native_dicut_session(m->session) && m->type!=W_DICUT_INITIAL && m->type!=W_DICUT_SET && m->type!=W_DESTROY) err=E_STATE;
    else switch (m->type) {
    case W_FOCUS:
        if (n!=4 || wire_u32(p)>1) err=E_REQUEST;
        else if ((invalidate_hidden_detail_ensure(s),host_focus(m->session,(int)wire_u32(p)))<0) err=E_ENGINE;
        else {
            if(!s->ui.focused){atok_adapter_clear_prediction(&s->ui);s->prediction_advertised=0;s->prediction_consumed=1;}
            /* Any session that is no longer focused loses its published id
               snapshot; focus loss/reset invalidates even an identical hash. */
            for(int i=0;i<HOST_SESSIONS;i++) {
                host_session *item=host_slot(i);
                if(item&&!item->ui.focused) dictionary_identity_clear(i);
            }
        }
        break;
    case W_KEY:
        if (n!=12 || wire_u32(p)>0xffff || wire_u32(p+4)>0xffff ||
            (wire_u32(p+4)>=0xd800 && wire_u32(p+4)<=0xdfff) || wire_u32(p+8)>0xffff)
            err=E_REQUEST;
        else if (refresh_poison) err=E_STATE;
        else {
            invalidate_hidden_detail_ensure(s);
            atok_adapter_clear_prediction(&s->ui); s->prediction_advertised=0;
            dictionary_identity_unpublish(dictionary_identity_slot(s));
            if (host_key(m->session,wire_u32(p),wire_u32(p+4),wire_u32(p+8))<0) err=E_STATE;
        }
        break;
    case W_LOOKUP:
        if (n!=8 || wire_u32(p)>7 || wire_u32(p+4)>65535) err=E_REQUEST;
        else if (refresh_poison) err=E_STATE;
        else {
            invalidate_hidden_detail_ensure(s);
            atok_adapter_clear_prediction(&s->ui); s->prediction_advertised=0;
            dictionary_identity_unpublish(dictionary_identity_slot(s));
            if (host_lookup(m->session,wire_u32(p),wire_u32(p+4))<0) err=E_STATE;
        }
        break;
    case W_DESTROY:
        if (n) err=E_REQUEST;
        else {
            atok_adapter_clear_prediction(&s->ui);
            dictionary_identity_clear(dictionary_identity_slot(s));
            if (host_destroy(m->session)<0) err=E_ENGINE;
        }
        break;
    case W_STATE: if (n) err=E_REQUEST; break;
    case W_QUERY_EXPLAIN:
        /* Fixed read-only cache query: exactly schema 1, no client-chosen
         * word, AUX index, ordinal or revision. The reply is sent before the
         * usual all-session SNAPSHOT and DONE so the single in-flight request
         * correlation is unchanged. */
        if (n!=4 || wire_u32(p)!=1) err=E_REQUEST;
        else if (explain_reply(s)<0) err=E_ENGINE;
        break;
    case W_QUERY_PREDICTION:
        if(n!=4||wire_u32(p)!=2) err=E_REQUEST;
        else { if(!prediction_displayable(&s->ui)){s->prediction_advertised=0;s->prediction_consumed=0;}
            if(prediction_reply(s)<0)err=E_ENGINE; }
        break;
    case W_SELECT_PREDICTION:
        if(n!=16||wire_u32(p)!=2) err=E_REQUEST;
        else {
            uint64_t revision=((uint64_t)wire_u32(p+4)<<32)|wire_u32(p+8);
            uint32_t index=wire_u32(p+12);
            int valid=s->prediction_advertised&&!s->prediction_consumed&&revision!=0&&
                revision==s->prediction_advertised_revision&&revision==s->ui.prediction_revision&&
                prediction_displayable(&s->ui)&&index<(uint32_t)s->ui.prediction_count&&detail_state_hash(&s->ui)==s->prediction_state_hash;
            s->prediction_consumed=1; s->prediction_advertised=0;
            if(!valid) { err=E_STATE; break; }
            const atok_text *selected=&s->ui.prediction_candidates[index];
            if(selected->length>32768||!selected->data) {err=E_ENGINE;break;}
            prediction_select_expected_length=selected->length;
            memcpy(prediction_select_expected,selected->data,prediction_select_expected_length*sizeof(UTFCHAR));
            prediction_select_commit_length=0;prediction_select_output_bad=0;
            prediction_select_session=s->id;prediction_select_in_progress=1;
            int select_rc=host_prediction_select(s->id,index+1);
            prediction_select_in_progress=0;
            if(select_rc<0||prediction_select_output_bad||prediction_select_commit_length!=prediction_select_expected_length) {
                atok_adapter_clear_prediction(&s->ui);err=E_ENGINE;break;
            }
            IMText committed={.encoding=UTF16_CODESET,.char_length=(int)prediction_select_commit_length};
            committed.text.utf_chars=prediction_select_commit;
            output(s,ATOK_COMMIT,&committed);
            prediction_select_expected_length=prediction_select_commit_length=0;
        }
        break;
    case W_GET_DETAIL:
        if (n!=4 || (wire_u32(p)!=1 && wire_u32(p)!=2)) err=E_REQUEST;
        else if ((wire_u32(p)==1 ? detail_reply(s) : detail_group_reply(s))<0) err=E_ENGINE;
        break;
    case W_ENSURE_DETAIL:
        if (n!=8 || wire_u32(p)!=1 || wire_u32(p+4)<1 || wire_u32(p+4)>65535) err=E_REQUEST;
        else if (ensure_detail(s,wire_u32(p+4))<0) err=E_STATE;
        break;
    case W_QUERY_DICTIONARIES:
        if(n!=8||(wire_u32(p)!=1&&wire_u32(p)!=2)||wire_u32(p+4)<1||wire_u32(p+4)>65535) err=E_REQUEST;
        else { int rc=wire_u32(p)==1?dictionary_reply(s,wire_u32(p+4)):
                       dictionary_reply_version(s,wire_u32(p+4),2); if(rc<0) err=rc==-2?E_STATE:E_ENGINE;
               if(!s->ui.visible) invalidate_hidden_detail_ensure(s); }
        break;
    case W_QUERY_DICTIONARY_AVAILABILITY:
        if(n!=8||wire_u32(p)!=1||wire_u32(p+4)<1||wire_u32(p+4)>65535) err=E_REQUEST;
        else {int rc=query_availability(s,wire_u32(p+4));if(rc<0)err=rc==-2?E_STATE:E_ENGINE;}
        break;
    case W_SEARCH_DICTIONARY: {
        uint32_t ordinal=0; char source[16]; atok_text word={0}; UTFCHAR units[256];
        uint32_t schema=n>=4?wire_u32(p):0;
        if((schema!=1&&schema!=2)||search_request_parse(p,n,&ordinal,source,sizeof(source),&word,units,256)<0) err=E_REQUEST;
        else { int rc=schema==1?dictionary_search_reply(s,ordinal,source,&word):
                       dictionary_search_reply_version(s,ordinal,source,&word,schema); if(rc<0) err=rc==-2?E_STATE:E_ENGINE; }
        break;
    }
    case W_QUERY_CURRENT_SPAN:
        if (n!=4 || wire_u32(p)!=1) err=E_REQUEST;
        else {
            atok_adapter *a=&s->ui;
            int valid=a->focused && !a->visible && a->total==0 && a->ordinal==0 &&
                a->page_count==0 && a->page_ordinal==0 && a->page_start==0 &&
                a->preedit.length>0 && a->preedit_feedback;
            for (size_t i=0; valid && i<a->preedit.length; ++i)
                if (a->preedit_feedback[i]!=1) valid=0;
            if (!valid) err=E_STATE;
            else if(current_span_reply(s)<0) err=E_STATE;
        }
        break;
    case W_DICUT_INITIAL:
        { int native=native_dicut_session(m->session);
          int busy=0; for(int i=0;i<HOST_SESSIONS;i++){host_session *item=host_slot(i);if(item&&(item->ui.preedit.length||item->ui.visible))busy=1;}
          if (!dicut_session(m->session) && !native) err=E_STATE;
          else if (busy) err=E_STATE;
          else { int rc=aux_get(m,3); if (rc<0) err=rc==-2 ? E_ENGINE : rc==-3 ? E_STATE : E_REQUEST; } }
        break;
    case W_DICUT_SET:
        { int native=native_dicut_session(m->session);
          int busy=0; for(int i=0;i<HOST_SESSIONS;i++){host_session *item=host_slot(i);if(item&&(item->ui.preedit.length||item->ui.visible))busy=1;}
          if (!dicut_session(m->session) && !native) err=E_STATE;
          else if (!native && (!allow_dicut_initial_view || !fresh_store_attested)) err=E_STATE;
          else if (busy) err=E_STATE;
          else { int rc=aux_set_dicut(m); if(rc<0) err=rc==-2 ? E_ENGINE : rc==-3 ? E_STATE : E_REQUEST; } }
        break;
    case W_AUX_GET: case W_AUX_SAVE: case W_NATIVE_SAVE: {
        if (dicut_session(m->session)) { err=E_STATE; break; }
        int saving=m->type==W_AUX_SAVE ? 1 : m->type==W_NATIVE_SAVE ? 2 : 0;
        if (saving) {
            int busy=0;
            for (int i=0;i<HOST_SESSIONS;++i) {
                host_session *item=host_slot(i);
                if (item && (item->ui.preedit.length || item->ui.visible)) busy=1;
            }
            if (busy) { err=E_STATE; break; }
        }
        int rc=aux_get(m,saving);
        if (rc<0) err=rc==-2 ? E_ENGINE : rc==-3 ? E_STATE : E_REQUEST;
        break;
    }
    default: err=E_REQUEST;
    }
    if (err) { diag("request_error",err); error(m->session,err); }
    else if (!stop) {
        /* A focus operation may also change a different session. */
        for (int i=0;i<HOST_SESSIONS;++i) {
            host_session *item=host_slot(i);
            if (item) snapshot(item);
        }
    }
    unsigned char done[4]; wire_put(done,err);
    send_message(W_DONE,m->session,done,4);
    diag("dispatch_result",err);
    return stop;
}
int main(int argc,char **argv)
{
    setvbuf(stderr,NULL,_IONBF,0);
    const char *diag_env=getenv("ATOK_IPC_DIAG");
    ipc_diag=diag_env && strcmp(diag_env,"1")==0;
    const char *electronic_env=getenv("ATOK_ELECTRONIC_DIAG");
    electronic_diag=electronic_env && strcmp(electronic_env,"1")==0;
    diag_started_ms=monotonic_ms();
    const char *save_env=getenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE");
    allow_kana_save=save_env && strcmp(save_env,"1")==0;
    const char *native_env=getenv("ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE");
    allow_native_save=native_env && strcmp(native_env,"1")==0;
    const char *dicut_env=getenv("ATOK_DICUT_ALLOW_INITIAL_VIEW");
    allow_dicut_initial_view=dicut_env && strcmp(dicut_env,"1")==0;
    fresh_store_attested=0;
    int native_gui_arg=0, native_dicut_arg=0;
    if (argc==3) { /* normal fresh-store worker */ }
    else if (argc==5 && !strcmp(argv[3],"--native-store")) { /* native store; GUI/DicUT roles and Save stay denied */ }
    else if (argc==6 && !strcmp(argv[3],"--native-store") && !strcmp(argv[5],"--native-gui")) native_gui_arg=1;
    else if (argc==6 && !strcmp(argv[3],"--native-store") && !strcmp(argv[5],"--native-dicut")) native_dicut_arg=1;
    else if (argc==7 && !strcmp(argv[3],"--native-store") &&
             ((!strcmp(argv[5],"--native-gui") && !strcmp(argv[6],"--native-dicut")) ||
              (!strcmp(argv[5],"--native-dicut") && !strcmp(argv[6],"--native-gui")))) {
        native_gui_arg=1; native_dicut_arg=1;
    } else {
        fprintf(stderr,"usage: %s LE.so /private-directory/worker.sock [--native-store /private/store [--native-gui] [--native-dicut]]\n",argv[0]); return 2;
    }
    if (!host_account_name()) { fputs("Cannot resolve worker account\n",stderr); return 2; }
    if (argc>=5 && host_native_store(argv[4])<0) { perror("private native store"); return 2; }
    native_gui_enabled=native_gui_arg;
    native_dicut_enabled=native_dicut_arg;
    fresh_store_attested=!host_native_mode() && (allow_kana_save || allow_native_save || allow_dicut_initial_view) && attest_fresh_store();
    struct sockaddr_un address={.sun_family=AF_UNIX};
    if (strlen(argv[2])>=sizeof(address.sun_path)) return 2;
    char *parent=strdup(argv[2]);
    if (!parent) return 2;
    char *slash=strrchr(parent,'/');
    if (!slash || slash==parent) { free(parent); return 2; }
    *slash=0;
    struct stat st;
    if (stat(parent,&st)<0 || !S_ISDIR(st.st_mode) || st.st_uid!=geteuid() || (st.st_mode & 077)) {
        fputs("Socket parent must be private (0700) and owned by worker UID\n",stderr); free(parent); return 2;
    }
    free(parent);
    umask(077); strcpy(address.sun_path,argv[2]);
    int listener=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0);
    if (listener<0 || bind(listener,(struct sockaddr *)&address,sizeof(address))<0 || listen(listener,1)<0) {
        perror("socket/bind/listen (existing paths are not removed)"); return 2;
    }
    peer=accept4(listener,NULL,NULL,SOCK_CLOEXEC);
    diag("accept",peer<0 ? -1 : 0);
    if (peer<0) { perror("accept"); unlink(argv[2]); return 2; }
    struct ucred cred; socklen_t size=sizeof(cred);
    if (getsockopt(peer,SOL_SOCKET,SO_PEERCRED,&cred,&size)<0 || cred.uid!=geteuid()) {
        fputs("Wrong peer UID\n",stderr); unlink(argv[2]); return 2;
    }
    struct timeval timeout={.tv_sec=10};
    if (setsockopt(peer,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout))<0 ||
        setsockopt(peer,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout))<0) return 2;
    close(listener);
    if (host_open(argv[1],output)<0) { fputs("LE initialization failed\n",stderr); unlink(argv[2]); _Exit(9); }
    int status=0;
    for (;;) {
        wire_message m;
        errno=0;
        int rc=wire_read(peer,&m);
        int read_errno=errno;
        if (rc!=1) {
            errno=read_errno; /* wire_read preserves timeout/protocol/EOF errno. */
            diag("read_end",rc);
            status=rc<0 ? 10 : 0;
            break;
        }
        request_id=m.request;
        diag_type=m.type; diag_session=m.session;
        diag_last_request_ms=monotonic_ms();
        diag_last_type=m.type; diag_last_session=m.session; diag_last_length=m.length;
        diag("frame_read",m.length);
        int stop=dispatch(&m); wire_free(&m);
        if (stop) break;
    }
    diag("peer_close_begin",status);
    errno=0;
    /* Linux closes the descriptor even when close() reports EINTR. Do not retry:
     * the number may already have been reused by another thread or callback. */
    int close_rc=close(peer);
    int close_errno=errno;
    peer=-1;
    errno=close_errno;
    diag("peer_close_end",close_rc);
    diag("store_close_begin",status);
    for(int i=0;i<HOST_SESSIONS;i++) dictionary_identity_clear(i);
    host_close();
    diag("store_close_end",status);
    errno=0;
    int unlink_rc=unlink(argv[2]);
    int unlink_errno=errno;
    errno=unlink_errno;
    diag("socket_unlink",unlink_rc);
    diag("disconnect",status);
    _Exit(status); /* Explicit lifecycle, deferred ELF/C++ destructor issue. */
}
