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
#include "worker_dictionary.h"
#include "../ipc/span_link_wire.h"
/* Small worker-inclusion fixtures intentionally replace the LE host.  Keep
 * the new optional route weak there; production links the real definitions. */
extern int span_link_query_decode(const unsigned char *,size_t,
                                  span_link_query *) __attribute__((weak));
extern int host_span_link_capture_root(host_session *,
    host_correction_capture *) __attribute__((weak));
extern int host_span_link_lease_acquire(host_session *,
    host_span_link_lease *) __attribute__((weak));
extern int host_span_link_lease_revalidate(host_session *,
    host_span_link_lease *) __attribute__((weak));
extern int host_span_link_lease_capture(host_session *,
    host_span_link_lease *,host_correction_capture *) __attribute__((weak));
extern int host_span_link_lease_release(host_session *,host_span_link_lease *)
    __attribute__((weak));
extern void host_span_link_lease_clear(host_span_link_lease *)
    __attribute__((weak));
extern int host_type22_capture_begin(host_session *,host_correction_capture *)
    __attribute__((weak));
extern void host_correction_clear(host_correction_capture *)
    __attribute__((weak));
extern int host_span_link_publish_type22_root(host_session *,
    const host_correction_capture *,const host_type22_publish_token *,
    uint32_t,uint32_t,const IMText *,uint32_t) __attribute__((weak));
extern void host_span_link_invalidate(host_session *) __attribute__((weak));
extern host_span_link_result host_span_link_search_entry(host_session *,
    host_correction_capture *,uint32_t,const IMText *,uint32_t,int)
    __attribute__((weak));
extern host_span_link_result host_span_link_search_next(host_session *,
    host_correction_capture *,uint32_t,const IMText *,int)
    __attribute__((weak));
extern host_span_link_result host_span_link_restore_root(host_session *,
    host_correction_capture *,uint32_t,int) __attribute__((weak));
extern host_span_link_result host_span_link_restore_root_ordered(host_session *,
    host_correction_capture *,uint32_t,int) __attribute__((weak));
extern int worker_host_focus(uint32_t,int) __asm__("host_focus")
    __attribute__((weak));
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
static host_span_link_lease worker_span_link_leases[HOST_SESSIONS];

/* Opt-in diagnostics for the schema-2 correction-span -> dictionary-link
 * handoff. Keep these records to fixed labels only: never log text, names,
 * paths, identifiers, or host-provided values. */
static int worker_span_diag_enabled(void)
{
    const char *value=getenv("ATOK_SPAN_DIAG");
    return value&&strcmp(value,"1")==0;
}

static void worker_span_diag(const char *event,const char *reason)
{
    if(worker_span_diag_enabled())
        fprintf(stderr,"ATOK_SPAN_DIAG event=%s reason=%s\n",event,reason);
}
static int dictionary_identity_slot(const host_session *);

static void worker_span_link_lease_release_session(host_session *s,int slot)
{
    if(slot<0||slot>=HOST_SESSIONS)return;
    host_span_link_lease *lease=&worker_span_link_leases[slot];
    __typeof__(host_span_link_lease_release) *volatile release_fn=
        host_span_link_lease_release;
    __typeof__(host_span_link_lease_clear) *volatile clear_fn=
        host_span_link_lease_clear;
    if(lease->valid&&s&&release_fn)(void)release_fn(s,lease);
    if(clear_fn)clear_fn(lease);
    else memset(lease,0,sizeof *lease);
}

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
/* Session ids whose contexts could not be safely rebuilt after settings
 * refresh.  Keep ids rather than host slot indices: host_destroy/create may
 * move a session to another slot. */
static uint32_t refresh_poison_ids[HOST_SESSIONS];
static int refresh_poison_overflow;
/* Focus is an input-safety requirement, not merely UI state.  Remember the
 * pre-rebuild intent by session ID until a recreated context accepts focus. */
static uint32_t refresh_focus_ids[HOST_SESSIONS];
static int refresh_focus_overflow;
static int refresh_focus_pending(uint32_t id)
{
    if (refresh_focus_overflow) return 1;
    for (int i=0;i<HOST_SESSIONS;++i)
        if (id && refresh_focus_ids[i]==id) return 1;
    return 0;
}
static void refresh_focus_set(uint32_t id)
{
    if (!id) { refresh_focus_overflow=1; return; }
    for (int i=0;i<HOST_SESSIONS;++i) if (refresh_focus_ids[i]==id) return;
    for (int i=0;i<HOST_SESSIONS;++i)
        if (!refresh_focus_ids[i]) { refresh_focus_ids[i]=id; return; }
    refresh_focus_overflow=1;
}
static void refresh_focus_clear(uint32_t id)
{
    for (int i=0;i<HOST_SESSIONS;++i)
        if (id && refresh_focus_ids[i]==id) refresh_focus_ids[i]=0;
}
/* A successful focus-in is an explicit transfer of the worker's single
 * active focus. No other session's retained recovery intent may reclaim it. */
static void refresh_focus_clear_all(void)
{
    for (int i=0;i<HOST_SESSIONS;++i) refresh_focus_ids[i]=0;
    refresh_focus_overflow=0;
}
static void refresh_poison_set(uint32_t id)
{
    if (!id) { refresh_poison_overflow=1; return; }
    for (int i=0;i<HOST_SESSIONS;++i)
        if (refresh_poison_ids[i]==id) return;
    for (int i=0;i<HOST_SESSIONS;++i)
        if (!refresh_poison_ids[i]) { refresh_poison_ids[i]=id; return; }
    /* Losing the identity of a failed session must never fail open.  This
     * worker-wide latch is intentionally not cleared by an unrelated create. */
    refresh_poison_overflow=1;
}
static int refresh_poisoned(uint32_t id)
{
    if (refresh_poison_overflow) return 1;
    for (int i=0;i<HOST_SESSIONS;++i)
        if (id && refresh_poison_ids[i]==id) return 1;
    return 0;
}
static void refresh_poison_clear(uint32_t id)
{
    for (int i=0;i<HOST_SESSIONS;++i)
        if (id && refresh_poison_ids[i]==id) refresh_poison_ids[i]=0;
}
/* The narrow detail ensure is a state query, never an input operation.  Any
 * COMMIT/FORWARD callback observed while it runs is suppressed, never relayed
 * to the client, and fails the ensure closed. */
static int ensure_in_progress;
static int ensure_output_seen;
static int valid_wire_text(const atok_text *t);
static int text_equal(const atok_text *a,const atok_text *b);
static int recover_electronic_title(atok_text *name,const atok_text *path);
/* The prediction selection AUX event can emit a genuine LE commit, but only
 * that exact single candidate commit is authorized for IPC. Stage it until
 * the callback sequence and host result have both been validated. */
static int prediction_select_in_progress, prediction_select_output_bad;
static uint32_t prediction_select_session;
static UTFCHAR prediction_select_commit[32768];
static size_t prediction_select_commit_length;
static UTFCHAR prediction_select_expected[32768];
static size_t prediction_select_expected_length;
/* Deliberately dormant unless an explicit fixture/future caller sets a
 * session.  Ordinary query failures never enter this state. */
static uint32_t input_quarantine[HOST_SESSIONS];
static uint32_t input_notice_session[HOST_SESSIONS];
static unsigned char input_notice_capability[HOST_SESSIONS];
static int quarantine_recovery;
static int quarantine_recovery_output;
static void set_notice_capability(uint32_t id,int enabled);
static void worker_test_set_input_quarantine(uint32_t id,int enabled,int notice_capable)
{
    if(enabled) set_notice_capability(id,notice_capable);
    for(int i=0;i<HOST_SESSIONS;i++) if(input_quarantine[i]==id) {
        if(!enabled) input_quarantine[i]=0;
        return;
    }
    if(enabled&&id) for(int i=0;i<HOST_SESSIONS;i++) if(!input_quarantine[i]) {
        input_quarantine[i]=id;
        return;
    }
}
static int input_is_quarantined(uint32_t id)
{ for(int i=0;i<HOST_SESSIONS;i++) if(id&&input_quarantine[i]==id)return 1; return 0; }
static int quarantine_notice_capable(uint32_t id)
{ for(int i=0;i<HOST_SESSIONS;i++) if(id&&input_notice_session[i]==id)return input_notice_capability[i]; return 0; }
static void set_notice_capability(uint32_t id,int enabled)
{
    for(int i=0;i<HOST_SESSIONS;i++) if(input_notice_session[i]==id) {
        if(!enabled) input_notice_session[i]=0;
        input_notice_capability[i]=(unsigned char)(enabled!=0);
        if(!enabled) input_notice_capability[i]=0;
        return;
    }
    if(enabled&&id) for(int i=0;i<HOST_SESSIONS;i++) if(!input_notice_session[i]) {
        input_notice_session[i]=id; input_notice_capability[i]=1; return;
    }
}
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
/* Read the selected store for the create-time safety gate without imposing
 * fresh-store attestation's tmpfs requirement. Missing data is a known-safe
 * first-run state (1); unsafe/unreadable metadata is unknown (-1). */
static int read_store_bytes(int native,char **out,size_t *out_size)
{
    if(!out||!out_size)return -1;
    *out=NULL;*out_size=0;
    int root=native?host_native_store_dup():open_store_root();
    if(root<0)return -1;
    struct stat st;
    if(fstat(root,&st)<0||!S_ISDIR(st.st_mode)||st.st_uid!=geteuid()||(st.st_mode&0022)) {
        close(root);return -1;
    }
    int users=openat(root,"users",O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
    int saved=errno;close(root);
    if(users<0)return saved==ENOENT?1:-1;
    if(fstat(users,&st)<0||!S_ISDIR(st.st_mode)||st.st_uid!=geteuid()||(st.st_mode&077)) {
        close(users);return -1;
    }
    const char *account=host_account_name();
    if(!account){close(users);return -1;}
    int probe=openat(users,account,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
    saved=errno;close(users);
    if(probe<0)return saved==ENOENT?1:-1;
    if(fstat(probe,&st)<0||!S_ISDIR(st.st_mode)||st.st_uid!=geteuid()||(st.st_mode&077)) {
        close(probe);return -1;
    }
    int fd=openat(probe,"atokx3.aen",O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    saved=errno;
    if(fd<0){close(probe);return saved==ENOENT?1:-1;}
    if(fstat(fd,&st)<0||!S_ISREG(st.st_mode)||st.st_uid!=geteuid()||st.st_nlink!=1||
       (st.st_mode&077)||st.st_size<0||st.st_size>1048576) {
        close(fd);close(probe);return -1;
    }
    size_t size=(size_t)st.st_size;
    char *buf=malloc(size?size:1);
    if(!buf){close(fd);close(probe);return -1;}
    size_t used=0;
    while(used<size) {
        ssize_t n=read(fd,buf+used,size-used);
        if(n<0&&errno==EINTR)continue;
        if(n<=0){free(buf);close(fd);close(probe);return -1;}
        used+=(size_t)n;
    }
    struct stat after,pathst;
    if(fstat(fd,&after)<0||after.st_dev!=st.st_dev||after.st_ino!=st.st_ino||
       after.st_size!=st.st_size||after.st_mtim.tv_sec!=st.st_mtim.tv_sec||
       after.st_mtim.tv_nsec!=st.st_mtim.tv_nsec||after.st_ctim.tv_sec!=st.st_ctim.tv_sec||
       after.st_ctim.tv_nsec!=st.st_ctim.tv_nsec||
       fstatat(probe,"atokx3.aen",&pathst,AT_SYMLINK_NOFOLLOW)<0||
       pathst.st_dev!=st.st_dev||pathst.st_ino!=st.st_ino||pathst.st_size!=st.st_size||
       pathst.st_mtim.tv_sec!=st.st_mtim.tv_sec||pathst.st_mtim.tv_nsec!=st.st_mtim.tv_nsec||
       pathst.st_ctim.tv_sec!=st.st_ctim.tv_sec||pathst.st_ctim.tv_nsec!=st.st_ctim.tv_nsec) {
        free(buf);close(fd);close(probe);return -1;
    }
    close(fd);close(probe);*out=buf;*out_size=size;return 0;
}
/* 1 means affirmative unsafe detection; malformed or unavailable storage is
 * not treated as dangerous. Never rewrite or quarantine the store here. */
static int store_abbrev_unsafe(int native)
{
    char *bytes=NULL;size_t size=0;
    int rc=read_store_bytes(native,&bytes,&size);
    if(rc==1)return 0;
    if(rc<0) {
        fprintf(stderr,"ATOK detail component=store event=abbrev_scan action=allow_unknown\n");
        fflush(stderr);return 0;
    }
    int unsafe=0;
    dicset_profile *profile=dicset_profile_parse(bytes,size);
    if(profile) {
        static const char *digits[]={"０","１","２","３","４","５","６","７","８","９"};
        for(unsigned slot=1;slot<=30&&!unsafe;++slot) {
            char key[64];
            if(slot<10)snprintf(key,sizeof(key),"システムデータ%s",digits[slot]);
            else snprintf(key,sizeof(key),"システムデータ%s%s",digits[slot/10],digits[slot%10]);
            struct dicset_abbrev_fields fields={0};
            int found=dicset_profile_abbrev_value(profile,"省入力データ",key,&fields);
            if(found==0&&fields.basename_length>DICSET_ABBREV_BASENAME_MAX)unsafe=1;
            if(found<0&&fields.failure==DICSET_ABBREV_BASENAME_LENGTH)unsafe=1;
        }
        dicset_profile_free(profile);
    } else {
        fprintf(stderr,"ATOK detail component=store event=abbrev_scan action=allow_unparsed\n");
        fflush(stderr);
    }
    if(!unsafe)unsafe=dicset_profile_scan_abbrev(bytes,size,DICSET_ABBREV_BASENAME_MAX);
    free(bytes);
    if(unsafe) {
        fprintf(stderr,"ATOK detail component=store event=abbrev_unsafe action=reject limit=%u\n",
                (unsigned)DICSET_ABBREV_BASENAME_MAX);
        fflush(stderr);
    }
    return unsafe;
}
static int checked_host_create(uint32_t id)
{
    if(store_abbrev_unsafe(host_native_mode()))return -2;
    return host_create(id)<0?-1:0;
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
static uint16_t *utf8_to_units_bounded(const char *s,uint32_t *length,size_t maxBytes)
{
    if(!s||!length)return NULL;
    size_t n=strnlen(s,maxBytes+1); if(n>maxBytes)return NULL;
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
static uint16_t *utf8_to_units(const char *s,uint32_t *length)
{
    uint16_t *out=utf8_to_units_bounded(s,length,65536);
    if(out&&*length>32768){free(out);return NULL;}
    return out;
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
/* All verified codec-3 bitmask items can share one bulk Get, so the emitted
 * budget and allocation table must cover every item. */
#define BITMASK_KEY_LIMIT 19
static const char *bitmask_key_name(const aux_value *key)
{
    if(units_name_eq(key,"句読点モード"))return "句読点モード";
    if(units_name_eq(key,"スペースキー全角入力"))return "スペースキー全角入力";
    if(units_name_eq(key,"シフトスペースキー全角入力"))return "シフトスペースキー全角入力";
    if(units_name_eq(key,"固定入力確定優先"))return "固定入力確定優先";
    if(units_name_eq(key,"半角全角候補の自動追加"))return "半角全角候補の自動追加";
    if(units_name_eq(key,"半角全角カタカナ候補の追加"))return "半角全角カタカナ候補の追加";
    if(units_name_eq(key,"半角全角英字候補の追加"))return "半角全角英字候補の追加";
    if(units_name_eq(key,"半角全角数字候補の追加"))return "半角全角数字候補の追加";
    if(units_name_eq(key,"半角全角記号候補の追加"))return "半角全角記号候補の追加";
    if(units_name_eq(key,"後変換候補の追加"))return "後変換候補の追加";
    if(units_name_eq(key,"かな英字置換候補の追加"))return "かな英字置換候補の追加";
    if(units_name_eq(key,"自動修復ローマ字"))return "自動修復ローマ字";
    if(units_name_eq(key,"自動修復カナ"))return "自動修復カナ";
    if(units_name_eq(key,"長音・句読点の自動置換"))return "長音・句読点の自動置換";
    if(units_name_eq(key,"文語モードでのかな制限"))return "文語モードでのかな制限";
    if(units_name_eq(key,"句読点変換文字種"))return "句読点変換文字種";
    if(units_name_eq(key,"推測変換詳細モード"))return "推測変換詳細モード";
    if(units_name_eq(key,"校正支援助詞連続"))return "校正支援助詞連続";
    if(units_name_eq(key,"校正支援環境依存文字詳細"))return "校正支援環境依存文字詳細";
    return NULL;
}
/* Overlay the live profile's verified codec-3 bitmask text over the LE reply
 * for the nineteen empirically confirmed items. The engine's per-context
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
        if(!units||*emitted>=BITMASK_KEY_LIMIT){free(units);result=-1;break;}
        values[2*i+2].units=units;
        values[2*i+2].length=length;
        allocated[(*emitted)++]=units;
    }
    dicset_profile_free(profile);
    return result;
}
static int prediction_frequency_get_reply(uint32_t sid,const uint32_t *request,
                                          uint32_t ni,uint32_t ns,aux_value *input,
                                          uint32_t out_ni,uint32_t out_ns,uint32_t *ints,
                                          aux_value *values,unsigned *emitted,
                                          uint16_t **allocated)
{
    *emitted=0;
    if(ni!=5||ns<2||request[0]!=5||request[1]!=ns||
       request[2]!=0x04200003u||request[4]!=ns-1||
       !units_name_eq(&input[0],"入力・変換"))return 0;
    int targeted=0;
    for(uint32_t i=1;i<ns;++i)
        if(units_name_eq(&input[i],"推測変換候補の表示頻度"))targeted=1;
    if(!targeted)return 0;
    if(out_ni!=7||out_ns!=2*ns-1||ints[0]!=7||ints[1]!=out_ns||
       ints[2]!=0x04300003u||ints[3]!=request[3]||
       ints[4]!=1||ints[5]!=0||ints[6]!=ns-1||
       !units_same(&values[0],&input[0]))return -1;
    for(uint32_t i=1;i<ns;++i) {
        if(!units_same(&values[2*i-1],&input[i]))return -1;
        for(uint32_t j=1;j<i;++j)
            if(units_same(&input[j],&input[i]))return -1;
    }
    dicset_profile *profile=NULL;
    if(read_profile(&profile,native_gui_session(sid))<0)return -1;
    int result=0;
    for(uint32_t i=1;i<ns;++i) {
        if(!units_name_eq(&input[i],"推測変換候補の表示頻度"))continue;
        const char *value=NULL;
        int found=dicset_profile_prediction_frequency(profile,"入力・変換",
                        "推測変換候補の表示頻度",&value);
        if(found<0){result=-1;break;}
        if(found==0) {
            uint32_t length=0;
            uint16_t *units=utf8_to_units(value,&length);
            if(!units){result=-1;break;}
            values[2*i].units=units;values[2*i].length=length;
            allocated[(*emitted)++]=units;
        }
    }
    dicset_profile_free(profile);
    return result;
}
/* The LE image reports 65535 ("unlimited") for the candidate threshold because
 * the per-context ATOKOPENPARM image is not seeded in this runtime. The store
 * is what the engine reloads, so overlay only the exact stored key; an absent
 * entry keeps the LE value. The reply is trusted only after the shape, token,
 * section/key order, and duplicate checks pass. */
static int candidate_count_get_reply(uint32_t sid,const uint32_t *request,
                                     uint32_t ni,uint32_t ns,aux_value *input,
                                     uint32_t out_ni,uint32_t out_ns,uint32_t *ints,
                                     aux_value *values,unsigned *emitted,
                                     uint16_t **allocated)
{
    *emitted=0;
    if(ni!=5||ns<2||request[0]!=5||request[1]!=ns||
       request[2]!=0x04200003u||request[4]!=ns-1||
       !units_name_eq(&input[0],"入力・変換"))return 0;
    int targeted=0;
    for(uint32_t i=1;i<ns;++i)
        if(units_name_eq(&input[i],"次候補表示までの変換回数"))targeted=1;
    if(!targeted)return 0;
    if(out_ni!=7||out_ns!=2*ns-1||ints[0]!=7||ints[1]!=out_ns||
       ints[2]!=0x04300003u||ints[3]!=request[3]||
       ints[4]!=1||ints[5]!=0||ints[6]!=ns-1||
       !units_same(&values[0],&input[0]))return -1;
    for(uint32_t i=1;i<ns;++i) {
        if(!units_same(&values[2*i-1],&input[i]))return -1;
        for(uint32_t j=1;j<i;++j)
            if(units_same(&input[j],&input[i]))return -1;
    }
    dicset_profile *profile=NULL;
    if(read_profile(&profile,native_gui_session(sid))<0)return -1;
    int result=0;
    for(uint32_t i=1;i<ns;++i) {
        if(!units_name_eq(&input[i],"次候補表示までの変換回数"))continue;
        const char *value=NULL;
        int found=dicset_profile_candidate_count(profile,"入力・変換",
                        "次候補表示までの変換回数",&value);
        if(found<0){result=-1;break;}
        if(found==0) {
            uint32_t length=0;
            uint16_t *units=utf8_to_units(value,&length);
            if(!units){result=-1;break;}
            values[2*i].units=units;values[2*i].length=length;
            allocated[(*emitted)++]=units;
        }
    }
    dicset_profile_free(profile);
    return result;
}
static const char *kigo_key_name(const aux_value *key)
{
    if(units_name_eq(key,"半角記号指定文字"))return "半角記号指定文字";
    if(units_name_eq(key,"全角記号指定文字"))return "全角記号指定文字";
    if(units_name_eq(key,"学習記号指定文字"))return "学習記号指定文字";
    return NULL;
}
static int kigo_empty_actual(const aux_value *value)
{
    return value->length==0||(value->length==2&&value->units&&
                              value->units[0]=='"'&&value->units[1]=='"');
}
static int kigo_get_reply(uint32_t sid,const uint32_t *request,uint32_t ni,uint32_t ns,
                          aux_value *input,uint32_t out_ni,uint32_t out_ns,uint32_t *ints,
                          aux_value *values,unsigned *emitted,uint16_t **allocated)
{
    *emitted=0;
    if(ni!=5||ns<2||request[0]!=5||request[1]!=ns||request[2]!=0x04200003u||
       request[4]!=ns-1||!units_name_eq(&input[0],"入力・変換"))return 0;
    int targeted=0;
    for(uint32_t i=0;i<ns-1;++i)if(kigo_key_name(&input[i+1]))targeted=1;
    if(!targeted)return 0;
    if(out_ni!=7||out_ns!=2*ns-1||ints[0]!=7||ints[1]!=out_ns||
       ints[2]!=0x04300003u||ints[3]!=request[3]||ints[4]!=1||ints[5]!=0||
       ints[6]!=ns-1||!units_same(&values[0],&input[0]))return -1;
    for(uint32_t i=0;i<ns-1;++i) {
        if(!units_same(&values[2*i+1],&input[i+1]))return -1;
        for(uint32_t j=0;j<i;++j)if(units_same(&input[i+1],&input[j+1]))return -1;
    }
    int need_profile=0;
    for(uint32_t i=0;i<ns-1;++i)
        if(kigo_key_name(&input[i+1])&&kigo_empty_actual(&values[2*i+2]))need_profile=1;
    if(!need_profile)return 0;
    dicset_profile *profile=NULL;
    if(read_profile(&profile,native_gui_session(sid))<0)return -1;
    int result=0;
    for(uint32_t i=0;i<ns-1;++i) {
        const char *key=kigo_key_name(&input[i+1]);
        if(!key||!kigo_empty_actual(&values[2*i+2]))continue;
        const char *inner=NULL;int quoted=0;
        int found=dicset_profile_kigo_value(profile,"入力・変換",key,&inner,&quoted);
        if(found<0){result=-1;break;}
        if(found>0)continue;
        size_t n=strlen(inner);
        char *wire=malloc(n+3);
        if(!wire){result=-1;break;}
        wire[0]='"';memcpy(wire+1,inner,n);wire[n+1]='"';wire[n+2]=0;
        uint32_t length=0;uint16_t *units=utf8_to_units(wire,&length);free(wire);
        if(!units){result=-1;break;}
        values[2*i+2].units=units;values[2*i+2].length=length;
        allocated[(*emitted)++]=units;
    }
    dicset_profile_free(profile);return result;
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
    case DICSET_ABBREV_LABEL_LENGTH: return "label_length";
    case DICSET_ABBREV_COMBINED_LENGTH: return "combined_length";
    case DICSET_ABBREV_BASENAME_LENGTH: return "basename_length";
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
                /* Defense in depth for the 512-byte Save intermediate buffer.
                 * The value parser already rejects basename+label > 505, but
                 * never form the wire size from an unchecked wrapping sum. */
                if(saved.basename_length>DICSET_ABBREV_BASENAME_MAX) {
                    overlay_failure_detail="basename_length";free(key);dicset_profile_free(profile);return -1;
                }
                if(saved.label_length&&
                   (saved.basename_length>DICSET_ABBREV_SAVE_TEXT_MAX||
                    saved.label_length>DICSET_ABBREV_SAVE_TEXT_MAX-saved.basename_length)) {
                    overlay_failure_detail="combined_length";free(key);dicset_profile_free(profile);return -1;
                }
                const char *flag=saved.flag_length==3?"OFF":"ON";
                size_t wire_size=strlen(flag)+saved.basename_length+saved.label_length+5;
                char *wire=malloc(wire_size);
                if(!wire){free(key);dicset_profile_free(profile);overlay_failure_reason="allocation";return -1;}
                if(*emitted>=ns-1){overlay_failure_detail="materialize";free(wire);free(key);dicset_profile_free(profile);return -1;}
                int n=snprintf(wire,wire_size,"%s,1,%.*s,%.*s",flag,(int)saved.basename_length,saved.basename,(int)saved.label_length,saved.label);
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
                    uint16_t *userdic_units=utf8_to_units_bounded(userdic_value,&userdic_length,3u*32768u);
                    if(!userdic_units) { free(key); free(section); dicset_profile_free(profile); return -1; }
                    values[2*i+2].units=userdic_units;
                    values[2*i+2].length=userdic_length;
                    allocated[(*emitted)++]=userdic_units;
                }
            }
        } else if(found>=0) {
            if (found==0 && value && *value && !values[2*i+2].length) {
                uint32_t u=0;
                uint16_t *units=utf8_to_units_bounded(value,&u,3u*32768u);
                if(!units){free(key);free(section);dicset_profile_free(profile);return -1;}
                values[2*i+2].units=units; values[2*i+2].length=u;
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
    case W_QUERY_CURRENT_SPAN_CACHE: return "QUERY_CURRENT_SPAN_CACHE";
    case W_CURRENT_SPAN_CACHE_REPLY: return "CURRENT_SPAN_CACHE_REPLY";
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
/* Explicit-link words are one visible word: ASCII space and controls are
 * rejected. Only an exact nonempty "分類:" prefix may contain a colon. */
static int valid_search_word(const atok_text *t)
{
    if(!t||t->length<1||t->length>256||!t->data||!valid_wire_text(t)) return 0;
    for(size_t i=0;i<t->length;i++) {
        uint32_t c=t->data[i];
        if(c<0x20||c==0x7f||c=='\\'||
           (c==':'&&!(i==2&&t->length>3&&t->data[0]==0x5206&&t->data[1]==0x985e))||
           c=='/') return 0;
    }
    return 1;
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

/* Thin worker-entry bridges for the dictionary module. These preserve the
 * existing test-visible entry points while all role, permission, readonly and
 * dispatch decisions stay here. */
static int decode_raw_dictionary(const uint32_t *integers,size_t integer_count,
                                 const aux_value *values,size_t string_count,
                                 const uint16_t *path,size_t path_length,
                                 const rawdic_key *keys,size_t key_count,
                                 size_t max_bytes,rawdic_result *decoded)
{
    return rawdic_decode_reply(integers,integer_count,values,string_count,path,
                               path_length,keys,key_count,max_bytes,decoded);
}
static int dictionary_ensure_page0(uint32_t sid,uint32_t ordinal)
{
    ensure_in_progress=1; ensure_output_seen=0;
    int rc=host_ensure_detail(sid,ordinal);
    ensure_in_progress=0;
    return rc<0||ensure_output_seen ? -1 : 0;
}
static uint32_t dictionary_request_id(void)
{
    return request_id;
}
static int dictionary_publish_type22_root(host_session *s,
        const atok_text *slot_paths,const uint32_t *wire_ids,
        uint32_t slot_count,uint32_t selected_slot)
{
    __typeof__(host_type22_capture_begin) *volatile capture_fn=
        host_type22_capture_begin;
    __typeof__(host_span_link_publish_type22_root) *volatile publish_fn=
        host_span_link_publish_type22_root;
    __typeof__(host_span_link_invalidate) *volatile invalidate_fn=
        host_span_link_invalidate;
    __typeof__(host_correction_clear) *volatile clear_capture_fn=
        host_correction_clear;
    if(!quarantine_notice_capable(s?s->id:0)) {
        if(invalidate_fn&&s)invalidate_fn(s);
        return -1;
    }
    if(!s||!slot_paths||!wire_ids||!slot_count||
       slot_count>HOST_CORRECTION_MAX_DICTS||selected_slot>=slot_count||
       !capture_fn||!publish_fn||!invalidate_fn||!clear_capture_fn) return -1;
    host_correction_capture capture={0};
    if(capture_fn(s,&capture)<0) {
        if(clear_capture_fn)clear_capture_fn(&capture);
        else memset(&capture,0,sizeof capture);
        return -1;
    }
    int valid=capture.allowed_count>0&&
        (uint32_t)capture.allowed_count==slot_count&&
        text_equal(&slot_paths[selected_slot],&capture.original_path);
    IMText host_paths[HOST_CORRECTION_MAX_DICTS];
    memset(host_paths,0,sizeof host_paths);
    for(uint32_t i=0;valid&&i<slot_count;i++) {
        int index=-1;
        if(!slot_paths[i].data||!slot_paths[i].length||
           wire_ids[i]!=i||
           wire_ids[i]>=HOST_CORRECTION_MAX_DICTS) { valid=0;break; }
        for(int j=0;j<capture.allowed_count;j++)
            if(text_equal(&slot_paths[i],&capture.allowed_paths[j])) {
                if(index>=0) { valid=0;break; }
                index=j;
            }
        if(index<0) { valid=0;break; }
        for(uint32_t j=0;j<i;j++)
            if(text_equal(&slot_paths[i],&slot_paths[j])) { valid=0;break; }
        host_paths[i].encoding=UTF16_CODESET;
        host_paths[i].char_length=slot_paths[i].length;
        host_paths[i].text.utf_chars=slot_paths[i].data;
    }
    const host_type22_publish_token token={
        HOST_TYPE22_PUBLISH_TOKEN_MAGIC,HOST_TYPE22_STATUS_OK,1,1,1
    };
    uint32_t origin=dictionary_request_id();
    if(valid&&origin&&
       publish_fn(s,&capture,&token,origin,
              selected_slot,host_paths,slot_count)==0) {
        int lease_slot=dictionary_identity_slot(s);
        __typeof__(host_span_link_lease_acquire) *volatile acquire_fn=
            host_span_link_lease_acquire;
        __typeof__(host_span_link_lease_clear) *volatile clear_fn=
            host_span_link_lease_clear;
        if(lease_slot>=0&&lease_slot<HOST_SESSIONS&&acquire_fn&&clear_fn&&
           acquire_fn(s,&worker_span_link_leases[lease_slot])==0) {
            if(clear_capture_fn)clear_capture_fn(&capture);
            else memset(&capture,0,sizeof capture);
            return 0;
        }
        worker_span_link_lease_release_session(s,lease_slot);
        invalidate_fn(s);
    } else {
        /* Publication failure must not leave an older root usable. */
        invalidate_fn(s);
    }
    if(clear_capture_fn)clear_capture_fn(&capture);
    else memset(&capture,0,sizeof capture);
    return -1;
}
#ifdef WORKER_DICTIONARY_TESTING
static worker_dictionary_ops dictionary_ops={
#else
static const worker_dictionary_ops dictionary_ops={
#endif
    ordinary_session,
    hidden_detail_ensure_current,
    detail_state_hash,
    ensure_detail,
    dictionary_ensure_page0,
    valid_wire_text,
    text_equal,
    copy_text_value,
    recover_electronic_title,
    decode_raw_dictionary,
    read_profile,
    utf8_from_units,
    dictionary_request_id,
    electronic_diag_enabled,
    put_text,
    send_message,
    send_audio_chunks,
    dictionary_publish_type22_root
};
/* The provider-order utility only needs profile reading and UTF-8 decoding;
 * keeping a separate table avoids pulling transport/LE hooks into fixtures
 * that exercise ordering alone. */
static const worker_dictionary_ops dictionary_order_ops={
    .read_profile=read_profile,
    .utf8_from_units=utf8_from_units
};
static const worker_dictionary_ops dictionary_availability_ops={
    .ordinary_session=ordinary_session,
    .detail_state_hash=detail_state_hash,
    .request_id=dictionary_request_id
};
static int dictionary_reply_version(host_session *s,uint32_t ordinal,uint32_t schema)
{
    return worker_dictionary_reply_version(s,ordinal,schema,&dictionary_ops);
}
static int dictionary_reply(host_session *s,uint32_t ordinal)
{
    return dictionary_reply_version(s,ordinal,1);
}
static int dictionary_search_reply_version(host_session *s,uint32_t ordinal,
                                           const char *sourceId,const atok_text *word,
                                           uint32_t schema)
{
    return worker_dictionary_search_reply_version(s,ordinal,sourceId,word,schema,
                                                  &dictionary_ops);
}
static int dictionary_search_reply(host_session *s,uint32_t ordinal,
                                   const char *sourceId,const atok_text *word)
{
    return dictionary_search_reply_version(s,ordinal,sourceId,word,1);
}
static int query_availability(host_session *s,uint32_t ordinal)
{
    return worker_dictionary_query_availability(s,ordinal,&dictionary_availability_ops);
}
static int current_span_reply(host_session *s)
{
    return worker_dictionary_current_span_reply(s,&dictionary_ops);
}
/* Type22 keeps its original four-byte schema-1 query.  The optional schema-2
 * form negotiates only the per-session quarantine notice; schema-1 must leave
 * any already-negotiated capability unchanged. */
static int current_span_request_decode(uint32_t session,
                                       const unsigned char *payload,size_t n)
{
    if(!session||!payload)return -1;
    if(n==4&&wire_u32(payload)==1)return 0;
    if(n==8&&wire_u32(payload)==2) {
        uint32_t flags=wire_u32(payload+4);
        if(flags&~1u)return -1;
        set_notice_capability(session,(flags&1u)!=0);
        return 0;
    }
    return -1;
}
static int current_span_cache_reply(host_session *s)
{
    return worker_dictionary_current_span_cache_reply(s,&dictionary_ops);
}
static int correction_span_reply(host_session *s,uint32_t request_flags,
                                 uint32_t origin_request)
{
    host_correction_capture capture={0};
    worker_q26_tx_result result={0};
    unsigned char payload[WIRE_MAX-16];
    size_t payload_length=0;
    /* An accepted schema-2 query supersedes any earlier link root before any
     * validation or LE work.  Every failure below therefore leaves the link
     * unavailable instead of retaining a proof for a different query. */
    worker_span_link_lease_release_session(s,dictionary_identity_slot(s));
    host_span_link_invalidate(s);
    int rc=host_correction_capture_begin(s,&capture);
    if(rc<0) {
        /* A well-formed cache query is one-shot even if capture validation or
         * allocation fails; do not leave a stale KEY grant for a retry. */
        s->ui.electronic_key_granted=0;
        atok_adapter_key_transaction_finish(&s->ui,0);
        return E_STATE;
    }
    rc=worker_dictionary_correction_transaction_collect(s,&capture,request_flags,&dictionary_ops,&result);
    /* The capture must stay alive through render, audio and the 114 send: it
     * is the only proof that the published root matches the delivered 114. */
    if(rc==WORKER_Q26_TX_UNPROVEN) {
        host_correction_abort(s,&capture);
        worker_span_link_lease_release_session(s,dictionary_identity_slot(s));
        worker_test_set_input_quarantine(s->id,1,
            (request_flags&WORKER_Q26_TX_FLAG_QUARANTINE_NOTICE)!=0);
        if(request_flags&WORKER_Q26_TX_FLAG_QUARANTINE_NOTICE) {
            unsigned char notice[8];
            wire_put(notice,1); wire_put(notice+4,1u);
            send_message(W_INPUT_QUARANTINED,s->id,notice,sizeof notice);
        }
        return E_STATE;
    }
    if(rc!=WORKER_Q26_TX_OK) {
        host_correction_abort(s,&capture);
        worker_dictionary_correction_result_free(&result);
        switch(rc) {
        case WORKER_Q26_TX_STALE:
        case WORKER_Q26_TX_OUTPUT_SEEN:
        case WORKER_Q26_TX_SELECT_FAILED:
        case WORKER_Q26_TX_RESTORE_FAILED:
        case WORKER_Q26_TX_DETAIL_ONLY:
        case WORKER_Q26_TX_UNPROVEN:
            return E_STATE;
        default:
            return E_ENGINE;
        }
    }
    if(worker_dictionary_correction_render_schema2(&result,payload,
            sizeof payload,&payload_length)<0) {
        host_correction_abort(s,&capture);
        worker_dictionary_correction_result_free(&result);
        return E_ENGINE;
    }
    if(worker_dictionary_correction_send_audio(s,&result,&dictionary_ops)<0) {
        host_correction_abort(s,&capture);
        worker_dictionary_correction_result_free(&result);
        return E_ENGINE;
    }
    send_message(W_CURRENT_SPAN_CACHE_REPLY,s->id,payload,(uint32_t)payload_length);
    /* The send above returned, so the wire 114 was actually delivered.  This
     * is the single production publish point: the token only repeats the raw
     * results established here, and host_span_link_publish_root re-verifies
     * the still-live capture.  A publish failure must not turn the delivered
     * 114 into a later ERROR; it only leaves the link unavailable. */
    {
        const host_span_link_publish_token token={
            HOST_SPAN_LINK_PUBLISH_TOKEN_MAGIC,
            HOST_SPAN_LINK_Q26_STATUS_OK,
            1, /* schema-2 render returned success */
            1, /* every audio chunk returned success */
            1  /* the 114 send returned */
        };
        if(host_span_link_publish_root(s,&capture,&token)==0) {
            worker_span_diag("q26","root_published");
            s->span_link_root.origin_request=origin_request;
            s->span_link_root.source_index=result.selected_index;
            int mapping_ok=result.entry_count>0&&
                result.entry_count<=HOST_CORRECTION_MAX_DICTS&&
                result.entry_count==(uint32_t)capture.allowed_count&&
                result.selected_index<result.entry_count;
            int8_t mapping[HOST_CORRECTION_MAX_DICTS];
            for(int i=0;i<HOST_CORRECTION_MAX_DICTS;i++)mapping[i]=-1;
            for(uint32_t i=0;mapping_ok&&i<result.entry_count;i++) {
                int found=-1;
                for(int j=0;j<capture.allowed_count;j++)
                    if(text_equal(&result.entries[i].owned_path,
                                  &capture.allowed_paths[j])) {
                        if(found>=0) { mapping_ok=0;break; }
                        found=j;
                    }
                if(found<0)mapping_ok=0;
                for(uint32_t j=0;mapping_ok&&j<i;j++)
                    if(mapping[j]==found)mapping_ok=0;
                if(mapping_ok)mapping[i]=(int8_t)found;
            }
            if(mapping_ok&&
               !text_equal(&result.entries[result.selected_index].owned_path,
                           &capture.original_path))mapping_ok=0;
            if(mapping_ok) {
                s->span_link_root.slot_count=result.entry_count;
                memcpy(s->span_link_root.slot_allowed,mapping,sizeof mapping);
                int lease_slot=dictionary_identity_slot(s);
                __typeof__(host_span_link_lease_acquire) *volatile acquire_fn=
                    host_span_link_lease_acquire;
                __typeof__(host_span_link_lease_revalidate) *volatile revalidate_fn=
                    host_span_link_lease_revalidate;
                __typeof__(host_span_link_lease_capture) *volatile capture_fn=
                    host_span_link_lease_capture;
                __typeof__(host_span_link_lease_release) *volatile release_fn=
                    host_span_link_lease_release;
                __typeof__(host_span_link_lease_clear) *volatile clear_fn=
                    host_span_link_lease_clear;
                if(lease_slot<0) {
                    worker_span_diag("q26","lease_slot_invalid");
                    worker_span_link_lease_release_session(s,lease_slot);
                    host_span_link_invalidate(s);
                } else if(!acquire_fn||!revalidate_fn||!capture_fn||
                          !release_fn||!clear_fn) {
                    worker_span_diag("q26","lease_capability_missing");
                    worker_span_link_lease_release_session(s,lease_slot);
                    host_span_link_invalidate(s);
                } else if(acquire_fn(s,&worker_span_link_leases[lease_slot])<0) {
                    worker_span_diag("q26","lease_acquire_failed");
                    worker_span_link_lease_release_session(s,lease_slot);
                    host_span_link_invalidate(s);
                } else worker_span_diag("q26","link_root_ready");
            } else {
                worker_span_diag("q26","slot_mapping_invalid");
                host_span_link_invalidate(s);
            }
        } else worker_span_diag("q26","root_publish_failed");
    }
    host_correction_abort(s,&capture);
    worker_dictionary_correction_result_free(&result);
    return 0;
}
/* Type 27 is intentionally not routed through the page-oriented type 21
 * handler.  Its source is a display position in the one-shot q26 root, not
 * an electronic:N authority supplied by the client. */
static int span_link_reply(host_session *s,const wire_message *m)
{
    span_link_query q;
    UTFCHAR word_units[256];
    UTFCHAR final_word_units[256];
    host_correction_capture c={0};
    unsigned char payload[WIRE_MAX-16];
    atok_text hit_name={0},hit_body={0},root_path={0};
    unsigned char *resources=NULL;
    worker_q26_tx_audio *staged_audio=NULL;
    uint32_t staged_audio_count=0;
    size_t resources_length=0;
    char id_ascii[32];
    UTFCHAR id_units[32];
    int err=E_STATE, search_ok=0, restore_ok=0, nonroot_source=0;
    const char *diag_reason="unspecified";
    uint64_t input_hash=0;
    if(!s||!m||!ordinary_session(s->id)||!span_link_query_decode||
       !span_link_query_decode(m->data,m->length,&q))
        return E_REQUEST;
    host_span_link_root *published=&s->span_link_root;
    if(q.origin_request==m->request||!published->valid||
       published->origin_request!=q.origin_request||
       published->slot_count<1||
       published->slot_count>HOST_CORRECTION_MAX_DICTS||
       q.source_index>=published->slot_count) {
        worker_span_diag("q27","root_or_request_mismatch");
        return E_STATE;
    }
    {
        int root=-1,source=-1;
        for(uint32_t i=0;i<published->slot_count;i++) {
            int p=published->slot_allowed[i];
            if(p<0||p>=published->snapshot.allowed_count) {
                worker_span_diag("q27","slot_mapping_invalid");
                return E_STATE;
            }
            for(uint32_t j=0;j<i;j++)if(published->slot_allowed[j]==p) {
                worker_span_diag("q27","slot_mapping_duplicate");
                return E_STATE;
            }
            if(i==published->source_index)root=p;
            if(i==q.source_index)source=p;
        }
          if(root<0||source<0||
             !text_equal(&published->snapshot.allowed_paths[root],
                         &published->snapshot.original_path)) {
              worker_span_diag("q27","root_path_mismatch");
              return E_STATE;
          }
         /* Decide whether ordered restoration is required from the
          * published root metadata, before capture can consume the root. */
         nonroot_source=q.source_index!=published->source_index;
     }
    for(uint32_t i=0;i<q.word_units;i++)
        word_units[i]=(UTFCHAR)(((uint16_t)q.word_utf16be[2*i]<<8)|
                                q.word_utf16be[2*i+1]);
    uint32_t final_word_count=q.word_units;
    memcpy(final_word_units,word_units,q.word_units*sizeof(*word_units));
    if(q.chain_count>1) {
        final_word_count=q.chain_units[q.chain_count-1];
        for(uint32_t i=0;i<final_word_count;i++)
            final_word_units[i]=(UTFCHAR)(
                ((uint16_t)q.chain_utf16be[q.chain_count-1][2*i]<<8)|
                q.chain_utf16be[q.chain_count-1][2*i+1]);
    }
    /* These optional host entry points are one capability set.  Check the
     * whole set before capturing/consuming the one-shot root or touching LE. */
    __typeof__(host_span_link_lease_revalidate) *volatile revalidate_fn=
        host_span_link_lease_revalidate;
    __typeof__(host_span_link_lease_capture) *volatile lease_capture_fn=
        host_span_link_lease_capture;
    __typeof__(host_span_link_lease_release) *volatile release_fn=
        host_span_link_lease_release;
    __typeof__(host_span_link_lease_clear) *volatile clear_fn=
        host_span_link_lease_clear;
    __typeof__(host_span_link_capture_root) *volatile legacy_capture_fn=
        host_span_link_capture_root;
    __typeof__(host_span_link_search_entry) *volatile search_fn=
        host_span_link_search_entry;
    __typeof__(host_span_link_search_next) *volatile search_next_fn=
        host_span_link_search_next;
    __typeof__(host_span_link_restore_root) *volatile restore_fn=
        host_span_link_restore_root;
    __typeof__(host_span_link_restore_root_ordered) *volatile ordered_restore_fn=
        host_span_link_restore_root_ordered;
    int lease_slot=dictionary_identity_slot(s);
    if(lease_slot<0) {
        worker_span_diag("q27","lease_slot_invalid");
        return E_STATE;
    }
    if(!legacy_capture_fn||!revalidate_fn||
       !lease_capture_fn||!release_fn||
       !clear_fn||!search_fn||!restore_fn||
       (q.chain_count>1&&!search_next_fn)||
       (nonroot_source&&!ordered_restore_fn)) {
        worker_span_diag("q27","lease_capability_missing");
        return E_STATE;
    }
    host_span_link_lease *lease=&worker_span_link_leases[lease_slot];
    if(!lease->valid||host_span_link_lease_revalidate(s,lease)<0) {
        worker_span_diag("q27","lease_revalidate_failed");
        worker_span_link_lease_release_session(s,lease_slot);
        return E_STATE;
    }
    if(host_span_link_lease_capture(s,lease,&c)<0) {
        worker_span_diag("q27","lease_capture_failed");
        worker_span_link_lease_release_session(s,lease_slot);
        return E_STATE;
    }
    input_hash=detail_state_hash(&s->ui);
    if(q.source_index>=c.link_slot_count||
       c.link_slot_allowed[q.source_index]<0||
       c.link_slot_allowed[q.source_index]>=c.allowed_count) {
        diag_reason="captured_source_invalid";
        goto done;
    }
    if(copy_text_value(&c.allowed_paths[c.link_slot_allowed[q.source_index]],
                       &root_path)<0) {
        diag_reason="source_path_copy_failed";
        goto done;
    }
    /* The captured metadata is checked against the published root below,
     * but must not be the first point at which we classify this request:
     * the optional ordered-restore capability is required before capture. */
    /* Only the selected root entry is available at this stage.  In
     * particular, q.source_index is never interpreted as a path or LE slot. */
    IMText word={.encoding=UTF16_CODESET,.char_length=(int)q.word_units};
    word.text.utf_chars=word_units;
    uint32_t seq=c.span_link_sequence_valid?
        c.span_link_sequence_high_water+1u:1u;
    if(!seq||seq>(uint32_t)INT_MAX-2u) {
        diag_reason="search_sequence_invalid";
        goto done;
    }
    worker_dictionary_query_scope_begin();
    host_span_link_result sr=host_span_link_search_entry(s,&c,seq,&word,
                                                          q.source_index,0);
    if(sr==HOST_SPAN_LINK_EXACT||sr==HOST_SPAN_LINK_NORMALIZED) {
        search_ok=1;
        for(uint32_t i=1;i<q.chain_count;i++) {
            uint32_t hop_seq=c.span_link_sequence_valid?
                c.span_link_sequence_high_water+1u:0u;
            if(!hop_seq||hop_seq>(uint32_t)INT_MAX-2u) {
                diag_reason="chain_sequence_invalid";
                search_ok=0;break;
            }
            UTFCHAR hop_units[256];
            for(uint32_t j=0;j<q.chain_units[i];j++)
                hop_units[j]=(UTFCHAR)(
                    ((uint16_t)q.chain_utf16be[i][2*j]<<8)|
                    q.chain_utf16be[i][2*j+1]);
            IMText hop_word={.encoding=UTF16_CODESET,
                             .char_length=(int)q.chain_units[i]};
            hop_word.text.utf_chars=hop_units;
            host_span_link_result hr=search_next_fn(
                s,&c,hop_seq,&hop_word,0);
            if(hr==HOST_SPAN_LINK_OUTPUT_SEEN) {
                diag_reason="unexpected_output_before_restore";
                search_ok=0;
                break;
            }
            if(hr!=HOST_SPAN_LINK_EXACT) {
                diag_reason="chain_search_failed";
                search_ok=0;
                break;
            }
        }
        if(!search_ok&&worker_dictionary_query_output_seen()) {
            /* The host has already cleared the capture on output. */
        }
    } else if(sr==HOST_SPAN_LINK_OUTPUT_SEEN)
        diag_reason="unexpected_output_before_restore";
    else diag_reason="search_failed";
    if(search_ok) {
        const atok_text *nm=atok_adapter_electronic_name(&s->ui,
                                            s->ui.electronic_selected);
        const atok_text *body=atok_adapter_electronic_body(&s->ui);
        const atok_text *target=atok_adapter_electronic_path(&s->ui,
                                            s->ui.electronic_selected);
        /* q26's schema-2 result deliberately uses span-only ids, so there is
         * no published q19 identity to reuse here. The source position is
         * echoed as a display identifier only; authorization was already
         * performed against the captured owned path above. */
        int index=target&&text_equal(target,&root_path)?
                  (int)q.source_index:-1;
        int entry_reason_set=0;
        int entry_valid=0;
        if(index<0||index>9) {
            diag_reason="identity";
            entry_reason_set=1;
        } else if(!body||!body->length) {
            diag_reason="body";
            entry_reason_set=1;
        } else if(!valid_wire_text(body)) {
            diag_reason="invalid";
            entry_reason_set=1;
        } else if(!nm||!nm->length) {
            /* root_path has already been matched to the verified captured
             * path above. read_title returns owned text, freed at done. */
            if(!dictionary_ops.read_title||
               dictionary_ops.read_title(&hit_name,&root_path)!=1||
               !hit_name.length) {
                diag_reason="name";
                entry_reason_set=1;
            } else if(!valid_wire_text(&hit_name)) {
                diag_reason="invalid";
                entry_reason_set=1;
            }
        } else if(!valid_wire_text(nm)) {
            diag_reason="invalid";
            entry_reason_set=1;
        } else if(copy_text_value(nm,&hit_name)<0) {
            diag_reason="copy";
            entry_reason_set=1;
        }
        if(!entry_reason_set&&copy_text_value(body,&hit_body)<0) {
            diag_reason="copy";
            entry_reason_set=1;
        }
        entry_valid=!entry_reason_set&&hit_name.length&&hit_body.length;
        if(entry_valid) {
            int k=snprintf(id_ascii,sizeof id_ascii,"electronic:%d",index);
            if(k>0&&(size_t)k<sizeof id_ascii) {
                for(int i=0;i<k;i++)id_units[i]=(UTFCHAR)(unsigned char)id_ascii[i];
            } else {
                diag_reason="identity";
                entry_valid=0;
            }
        }
    }
    if(nonroot_source&&search_ok&&hit_name.length&&hit_body.length) {
        int idn=snprintf(id_ascii,sizeof id_ascii,"electronic:%u",q.source_index);
        if(idn>0&&(size_t)idn<sizeof id_ascii&&q.source_index<=9) {
            resources=malloc(WIRE_MAX-16);
            if(!resources||
               worker_dictionary_span_link_resources_stage(s,&root_path,
                    &hit_body,id_ascii,resources,WIRE_MAX-16,
                    &resources_length,&staged_audio,&staged_audio_count,
                    &dictionary_ops)<0) {
                diag_reason="resource_collection_failed";
                free(resources);resources=NULL;resources_length=0;
                worker_dictionary_span_link_audio_free(staged_audio,
                                                        staged_audio_count);
                staged_audio=NULL;staged_audio_count=0;
            }
        } else diag_reason="resource_identity_invalid";
    }
    {
        uint32_t restore_seq=c.span_link_sequence_valid?
            c.span_link_sequence_high_water+1u:seq+1u;
        int output_before_restore=worker_dictionary_query_output_seen();
        /* A staged non-root resource operation that emitted output has
         * crossed the LE-operation boundary: do not issue SELECT/PREPARE.
         * The displayed root is then unproven and the failure path below
         * quarantines only this session. */
         uint32_t restore_limit=nonroot_source?
             (uint32_t)INT_MAX-2u:(uint32_t)INT_MAX-1u;
         if(!((nonroot_source&&output_before_restore))&&
             restore_seq&&restore_seq<=restore_limit) {
             host_span_link_result rr=nonroot_source?
                 host_span_link_restore_root_ordered(s,&c,restore_seq,0):
                 host_span_link_restore_root(s,&c,restore_seq,
                                              output_before_restore);
             restore_ok=rr==HOST_SPAN_LINK_EXACT||
                        rr==HOST_SPAN_LINK_NORMALIZED;
             if(!restore_ok)diag_reason="restore_failed";
         } else if(output_before_restore)
             diag_reason="unexpected_output_before_restore";
         else diag_reason="restore_sequence_invalid";
    }
    int output_seen=worker_dictionary_query_output_seen();
    if(restore_ok&&!output_seen&&!nonroot_source&&search_ok&&
       hit_name.length&&hit_body.length) {
        int idn=snprintf(id_ascii,sizeof id_ascii,"electronic:%u",q.source_index);
         if(idn>0&&(size_t)idn<sizeof id_ascii&&q.source_index<=9) {
             resources=malloc(WIRE_MAX-16);
             if(resources&&worker_dictionary_span_link_resources(s,&root_path,
                     &hit_body,id_ascii,resources,WIRE_MAX-16,
                    &resources_length,&dictionary_ops)==0) {
                /* Root source retains the established post-restore collector. */
            } else {
                diag_reason="resource_collection_failed";
                free(resources);resources=NULL;resources_length=0;
            }
        } else diag_reason="resource_identity_invalid";
    }
    output_seen=output_seen||worker_dictionary_query_output_seen();
    if(detail_state_hash(&s->ui)!=input_hash) {
        worker_dictionary_query_scope_end();
        host_correction_abort(s,&c);
        worker_span_link_lease_release_session(s,lease_slot);
        host_span_link_invalidate(s);
        const int notify=quarantine_notice_capable(s->id);
        worker_test_set_input_quarantine(s->id,1,notify);
        if(notify) {
            unsigned char notice[8];
            wire_put(notice,1); wire_put(notice+4,1u);
            send_message(W_INPUT_QUARANTINED,s->id,notice,sizeof notice);
        }
        diag_reason="input_state_changed";
        err=E_STATE;
        goto done;
    }
    worker_dictionary_query_scope_end();
    if(!restore_ok) {
        /* We cannot establish the displayed root after a failed search or
         * restore. Protect this session only; unrelated sessions remain live. */
        host_correction_abort(s,&c);
        worker_span_link_lease_release_session(s,lease_slot);
        host_span_link_invalidate(s);
        const int notify=quarantine_notice_capable(s->id);
        worker_test_set_input_quarantine(s->id,1,notify);
        if(notify) {
            unsigned char notice[8];
            wire_put(notice,1); wire_put(notice+4,1u);
            send_message(W_INPUT_QUARANTINED,s->id,notice,sizeof notice);
        }
        diag_reason=output_seen?"unexpected_output_before_restore":"restore_failed";
        err=E_STATE;
        goto done;
    }
    if(output_seen) {
        /* Root restoration is already proven. Preserve the session, but do
         * not publish a partial link reply after any unsolicited output. */
        worker_span_link_lease_release_session(s,lease_slot);
        host_span_link_invalidate(s);
        diag_reason="unexpected_output_after_restore";
        err=E_STATE;
        goto done;
    }
    if(!search_ok||!hit_name.length||!hit_body.length||!resources) {
        err=E_STATE;
        goto done;
    }
    if(nonroot_source&&worker_dictionary_span_link_send_audio(s,id_ascii,
           staged_audio,staged_audio_count,&dictionary_ops)<0) {
        diag_reason="audio_send_failed";
        err=E_STATE;
        goto done;
    }
    for(size_t i=0;i<strlen(id_ascii);i++)id_units[i]=(UTFCHAR)(unsigned char)id_ascii[i];
    size_t n=0;
    uint32_t schema=resources_length>4?2u:1u;
    size_t need=16u+4u+2u*final_word_count+
        4u+2u*strlen(id_ascii)+4u+2u*hit_name.length+
        4u+2u*hit_body.length+(schema==2?resources_length:0);
    if(need>sizeof payload) {err=E_ENGINE;goto done;}
    wire_put(payload+n,schema);n+=4;
    wire_put(payload+n,q.origin_request);n+=4;
    wire_put(payload+n,q.source_index);n+=4;
    wire_put(payload+n,hit_body.length?1u:0u);n+=4;
    n+=put_text(payload+n,final_word_units,final_word_count);
    n+=put_text(payload+n,hit_body.length?id_units:NULL,
                hit_body.length?strlen(id_ascii):0);
    n+=put_text(payload+n,hit_body.length?hit_name.data:NULL,
                hit_body.length?hit_name.length:0);
    n+=put_text(payload+n,hit_body.length?hit_body.data:NULL,
                hit_body.length?hit_body.length:0);
    if(schema==2) {
        memcpy(payload+n,resources,resources_length);
        n+=resources_length;
    }
    if(n>sizeof payload) {err=E_ENGINE;goto done;}
    send_message(W_SPAN_LINK_REPLY,s->id,payload,(uint32_t)n);
    err=0;
 done:
    if(err==E_STATE)worker_span_diag("q27",diag_reason);
    free(resources);
    worker_dictionary_span_link_audio_free(staged_audio,staged_audio_count);
    free(root_path.data);
    free(hit_name.data);free(hit_body.data);
    if(c.active)host_correction_abort(s,&c);
    return err;
}
static int parse_electronic_id(const char *id,int *index)
{
    return worker_dictionary_parse_electronic_id(id,index);
}
static int dictionary_identity_slot(const host_session *s)
{
    return worker_dictionary_identity_slot(s);
}
static void dictionary_identity_clear(int slot)
{
    worker_dictionary_identity_clear(slot);
}
static void dictionary_identity_unpublish(int slot)
{
    worker_dictionary_identity_unpublish(slot);
}
static int dictionary_identity_index(int slot,const atok_text *path)
{
    return worker_dictionary_identity_index(slot,path);
}
static __attribute__((unused)) int collect_resource_keys(const atok_text *body,rawdic_key *keys,size_t *count)
{
    return worker_dictionary_collect_resource_keys(body,keys,count);
}
static __attribute__((unused)) void build_edict_order(const atok_text *paths,int count,int order[10])
{
    worker_dictionary_build_edict_order(paths,count,order,&dictionary_order_ops);
}

static void output(void *user,atok_output_kind kind,const void *data)
{
    host_session *s=user;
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
    if(quarantine_recovery) {
        /* A recovery key is not allowed to commit/forward in any session. A
         * callback from another session also invalidates the recovery attempt. */
        quarantine_recovery_output=1;
        return;
    }
    if (ensure_in_progress || worker_dictionary_query_active()) {
        /* A detail ensure must never become a commit/forward.  Drop the
         * callback here; the dispatch reports E_STATE and the engine keeps the
         * detail feature closed rather than feeding input from a query. */
        if(ensure_in_progress) ensure_output_seen=1;
        if(worker_dictionary_query_active()) worker_dictionary_note_output();
        return;
    }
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
    int quarantined=input_is_quarantined(s->id);
    size_t preedit_length=quarantined?0:a->preedit.length;
    int page_count=quarantined?0:a->page_count;
    size_t action_count=quarantined?0:atok_adapter_window_action_count(a);
    size_t required=52+6*preedit_length;
    for (int i=0;i<page_count;++i)
        required+=8+2*(a->candidates[i].length+atok_adapter_comment(a,i)->length);
    required+=8+4*(size_t)page_count; /* schema 2 per-candidate detail flags */
    /* A stable public id is at most "electronic:9" (12 UTF-16 units),
       irrespective of the private path captured by the adapter. Reserve the
       maximum encoded action before constructing the actual safe id. */
    required+=48*action_count;
    if (required>WIRE_MAX-16) { fputs("snapshot output exceeds wire limit\n",stderr); _Exit(9); }
    unsigned char *buffer=malloc(WIRE_MAX-16);
    if (!buffer) _Exit(9);
    int fields[]={a->focused,quarantined?0:a->visible,quarantined?0:a->total,
                  quarantined?0:a->ordinal,page_count,quarantined?0:a->page_ordinal,
                  quarantined?0:a->page_start,quarantined?0:a->caret};
    for (int i=0;i<8;++i) wire_put(buffer+4*i,fields[i]);
    size_t n=32+put_text(buffer+32,a->preedit.data,preedit_length);
    for (int i=0;i<page_count;++i)
        n+=put_text(buffer+n,a->candidates[i].data,a->candidates[i].length);
    wire_put(buffer+n,(uint32_t)preedit_length); n+=4;
    for (size_t i=0;i<preedit_length;++i) { wire_put(buffer+n,a->preedit_feedback[i]); n+=4; }
    for (int i=0;i<page_count;++i) {
        const atok_text *comment=atok_adapter_comment(a,i);
        n+=put_text(buffer+n,comment->data,comment->length);
    }
    /* SNAPSHOT schema 2 trail: structured detail availability, one u32 per
     * candidate.  bit0 is the per-candidate HomonymID != 0 bit; all other
     * bits are reserved zero.  Candidate text and ordinary comments above are
     * transported unchanged. */
    wire_put(buffer+n,3); n+=4;
    wire_put(buffer+n,(uint32_t)page_count); n+=4;
    for (int i=0;i<page_count;++i) {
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
/* A failed live reload leaves ordinary sessions on stale settings. Rebuild
 * the idle ones so the fresh session reloads the saved settings; a busy
 * session keeps its stale settings until its next recreation. Only a
 * session the LE refuses to recreate may poison further input. */
static int rebuild_ordinary_sessions(uint32_t owner)
{
    int failed=0;
    for (int i=0;i<HOST_SESSIONS;++i) {
        host_session *item=host_slot(i);
        if (!item||item->id==owner||gui_role[i]!=ROLE_NORMAL) continue;
        if (item->ui.preedit.length||item->ui.visible) continue;
        atok_adapter_clear_prediction(&item->ui);
        dictionary_identity_clear(i);
        worker_span_link_lease_release_session(item,i);
        host_span_link_invalidate(item);
        uint32_t id=item->id;
        int was_focused=item->ui.focused || refresh_focus_pending(item->id);
        if (was_focused) refresh_focus_set(id);
        if(store_abbrev_unsafe(host_native_mode())) {
            refresh_poison_set(id);failed=1;continue;
        }
        if (host_destroy(id)!=0) {
            refresh_poison_set(id);
            failed=1;
            continue;
        }
        if (checked_host_create(id)!=0) {
            refresh_poison_set(id);
            failed=1;
            continue;
        }
        host_session *fresh=NULL;
        for (int k=0;k<HOST_SESSIONS;++k) {
            host_session *slot=host_slot(k);
            if (slot&&slot->id==id) { fresh=slot; break; }
        }
        if (!fresh) {
            refresh_poison_set(id);
            failed=1;
            continue;
        }
        dictionary_identity_clear(dictionary_identity_slot(fresh));
        for (int k=0;k<HOST_SESSIONS;++k) {
            host_session *slot=host_slot(k);
            if (slot&&slot->id==id) gui_role[k]=ROLE_NORMAL;
        }
        if (was_focused && (!worker_host_focus || worker_host_focus(id,1)!=0)) {
            refresh_focus_set(id);
            refresh_poison_set(id);
            failed=1;
            continue;
        }
        refresh_focus_clear(id);
        refresh_poison_clear(id);
    }
    return failed?-1:0;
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
static int abbrev_save_payload_unsafe(uint32_t index,const uint32_t *integers,
                                     uint32_t ni,const aux_value *texts,uint32_t ns)
{
    if(index!=4||ni<3||integers[2]!=0x04200004u||!texts||ns<3||!(ns&1))return 0;
    char *section=utf8_from_units(texts[0].units,texts[0].length);
    if(!section)return 0;
    int target=!strcmp(section,"省入力データ");free(section);
    if(!target)return 0;
    uint32_t pairs=(ns-1)/2;
    for(uint32_t i=0;i<pairs;++i) {
        char *key=utf8_from_units(texts[1+2*i].units,texts[1+2*i].length);
        if(!key)continue;
        int canonical=dicset_profile_abbrev_key(key);free(key);
        if(!canonical)continue;
        char *value=utf8_from_units(texts[2+2*i].units,texts[2+2*i].length);
        if(!value)continue;
        size_t length=0;
        int parsed=dicset_profile_abbrev_basename_length(value,&length);
        free(value);
        if(parsed==0&&length>DICSET_ABBREV_BASENAME_MAX)return 1;
    }
    return 0;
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
    uint16_t *bitmask_allocations[BITMASK_KEY_LIMIT]={0}; unsigned bitmask_emitted=0;
    uint16_t *prediction_frequency_allocations[1]={0}; unsigned prediction_frequency_emitted=0;
    uint16_t *candidate_count_allocations[1]={0}; unsigned candidate_count_emitted=0;
    uint16_t **kigo_allocations=NULL; unsigned kigo_emitted=0;
    uint16_t **edict_allocations=NULL; unsigned edict_emitted=0;
    uint16_t **abbrev_allocations=NULL; unsigned abbrev_emitted=0;
    dicset_profile *candidate_key_profile=NULL;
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
        if(abbrev_save_payload_unsafe(index,integers,ni,input,ns)) {
            fprintf(stderr,"ATOK detail component=store event=abbrev_unsafe action=save limit=%u\n",
                    (unsigned)DICSET_ABBREV_BASENAME_MAX);
            fflush(stderr);goto done;
        }
    } else if (saving && integers[2]==0x04200004) {
        const char *opt=getenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE");
        int enabled=allow_kana_save && opt && strcmp(opt,"1")==0;
        if (ns==1 ? !kana_noop_save_allowed(integers,ni,input,ns,enabled) : !kana_save_allowed(integers,ni,input,ns,enabled)) goto done;
    }
    if (readonly_style_query_shape(integers,ni,ns) &&
        !readonly_style_units(input[0].units,input[0].length)) goto done;
    /* This one fixed, read-only PropertyAux query is answered from the
     * already validated profile store for ordinary input sessions. It must
     * not enter the synchronous LE host path: a blocked AUX_GET would stop
     * every later KEY on the worker's single event loop. GUI roles, Save,
     * other settings, and shape variants retain their existing LE behavior. */
    if (!saving && ordinary_session(m->session) && index==4 && ni==5 && ns==2 &&
        integers[0]==5 && integers[1]==2 && integers[2]==0x04200003u &&
        integers[4]==1) {
        static const uint16_t section_units[]={0x5165,0x529b,0x30fb,0x5909,0x63db};
        static const uint16_t key_units[]={0x5019,0x88dc,0x9078,0x629e,0x30ad,0x30fc};
        static const uint16_t numeric_units[]={0x6570,0x5b57};
        static const uint16_t alphabet_units[]={0x82f1,0x5b57};
        const aux_value section={(uint32_t)(sizeof(section_units)/sizeof(section_units[0])),
                                 (uint16_t *)section_units};
        const aux_value key={(uint32_t)(sizeof(key_units)/sizeof(key_units[0])),
                             (uint16_t *)key_units};
        if (units_same(&input[0],&section) && units_same(&input[1],&key)) {
            int alphabet=0;
            if (read_profile(&candidate_key_profile,host_native_mode())==0)
                alphabet=dicset_profile_candidate_key_alphabet(candidate_key_profile);
            const uint32_t reply_ints[]={7,3,0x04300003u,integers[3],1,0,1};
            const aux_value reply_texts[]={
                {section.length,(uint16_t *)section_units},
                {key.length,(uint16_t *)key_units},
                {alphabet?(uint32_t)(sizeof(alphabet_units)/sizeof(alphabet_units[0])):
                          (uint32_t)(sizeof(numeric_units)/sizeof(numeric_units[0])),
                 (uint16_t *)(alphabet?alphabet_units:numeric_units)}
            };
            if (aux_wire_encode(index,reply_ints,7,reply_texts,3,&encoded,&encoded_len)<0) {
                result=-2; failure_reason="encode"; goto done;
            }
            result=0; goto done;
        }
    }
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
        if (prediction_frequency_get_reply(m->session,integers,ni,ns,input,out_ni,out_ns,out_integers,output_values,&prediction_frequency_emitted,prediction_frequency_allocations)<0) { result=-2; failure_reason="prediction_frequency_reply"; goto done; }
    }
    if (!saving && (gui_session(m->session) || native_gui_session(m->session)) && ni==5 && integers[2]==0x04200003) {
        if (candidate_count_get_reply(m->session,integers,ni,ns,input,out_ni,out_ns,out_integers,output_values,&candidate_count_emitted,candidate_count_allocations)<0) { result=-2; failure_reason="candidate_count_reply"; goto done; }
    }
    if (!saving && (gui_session(m->session) || native_gui_session(m->session)) && ni==5 && integers[2]==0x04200003) {
        kigo_allocations=calloc(ns?ns:1,sizeof(*kigo_allocations));
        if (!kigo_allocations) { result=-2; failure_reason="allocation"; goto done; }
        if (kigo_get_reply(m->session,integers,ni,ns,input,out_ni,out_ns,out_integers,output_values,&kigo_emitted,kigo_allocations)<0) { result=-2; failure_reason="kigo_reply"; goto done; }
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
         * returned. If live reload fails, rebuild idle sessions to reload the
         * saved settings; busy sessions retain stale settings until recreated.
         * Consume the request/owner gate either way, and poison input only if
         * rebuilding a session fails. */
        if (refresh_ordinary_sessions(m->session)<0) {
            native_save_pending=0; native_property_pending=0; native_save_owner=0;
            if (rebuild_ordinary_sessions(m->session)<0) {
                fprintf(stderr,"IPC settings refresh failed; input blocked\n");
                result=-2; failure_reason="reply_shape"; goto done;
            }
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
    dicset_profile_free(candidate_key_profile);
    if (called) host_aux_get_done(m->session);
    for (size_t i=0;i<profile_emitted;++i) free(profile_allocations[i]);
    free(profile_allocations);
    for (size_t i=0;i<BITMASK_KEY_LIMIT;++i) free(bitmask_allocations[i]);
    for (size_t i=0;i<prediction_frequency_emitted;++i) free(prediction_frequency_allocations[i]);
    for (size_t i=0;i<candidate_count_emitted;++i) free(candidate_count_allocations[i]);
    for (size_t i=0;i<kigo_emitted;++i) free(kigo_allocations[i]);
    free(kigo_allocations);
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
    int preserve_cache_grant=
        (m->type==W_STATE&&n==0) ||
        (m->type==W_QUERY_EXPLAIN&&n==4&&p&&wire_u32(p)==1) ||
        (m->type==W_GET_DETAIL&&n==4&&p&&
            (wire_u32(p)==1||wire_u32(p)==2)) ||
        (m->type==W_QUERY_CURRENT_SPAN_CACHE&&
            ((n==4&&p&&wire_u32(p)==1) ||
             (ordinary_session(m->session)&&
              ((n==4&&p&&wire_u32(p)==2)||
               (n==8&&p&&wire_u32(p)==2&&!(wire_u32(p+4)&~1u))))));
    for(int i=0;i<HOST_SESSIONS;i++) {
        host_session *item=host_slot(i);
        if(item&&item->id!=m->session) atok_adapter_key_transaction_finish(&item->ui,0);
    }
    if(s&&m->type!=W_KEY&&!preserve_cache_grant)
        atok_adapter_key_transaction_finish(&s->ui,0);
    if(s) atok_adapter_window_actions_begin(&s->ui,m->type==W_KEY?1u:
        (m->type==W_FOCUS||m->type==W_DESTROY?3u:2u));
    diag("dispatch",m->length);
    int recovered_now=0;
    int recovered_notice_capable=0;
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
            else {
                int created=checked_host_create(m->session);
                if(created==-2)err=E_STATE;
                else if(created<0)err=E_ENGINE;
            }
            if(!err) {
                /* A successfully created context may retire only this id's
                 * poison; an unrelated fresh session cannot unprotect it. */
                refresh_poison_clear(m->session);
                refresh_focus_clear(m->session);
                dictionary_identity_clear(dictionary_identity_slot(host_find(m->session)));
                for (int i=0;i<HOST_SESSIONS;++i) { host_session *slot=host_slot(i); if (slot && slot->id==m->session) gui_role[i]=(m->type==W_CREATE_GUI ? ROLE_PROPERTYAUX : m->type==W_CREATE_DICUT ? ROLE_DICUT : m->type==W_CREATE_NATIVE_GUI ? ROLE_NATIVE_PROPERTYAUX : m->type==W_CREATE_NATIVE_DICUT ? ROLE_NATIVE_DICUT : ROLE_NORMAL); }
            }
        }
    } else if (!s) err=E_SESSION;
    else if(input_is_quarantined(m->session) &&
            !(m->type==W_STATE||m->type==W_FOCUS||m->type==W_DESTROY||
              m->type==W_KEY||m->type==W_LOOKUP)) {
        atok_adapter_key_transaction_finish(&s->ui,0);
        err=E_STATE;
    }
    else if (native_gui_session(m->session) && m->type!=W_AUX_GET && m->type!=W_NATIVE_SAVE && m->type!=W_DESTROY) err=E_STATE;
    else if (m->type==W_GET_DETAIL && !ordinary_session(m->session)) err=E_STATE;
    else if (m->type==W_ENSURE_DETAIL && !ordinary_session(m->session)) err=E_STATE;
    else if (m->type==W_QUERY_DICTIONARIES && !ordinary_session(m->session)) err=E_STATE;
    else if (m->type==W_QUERY_DICTIONARY_AVAILABILITY && !ordinary_session(m->session)) err=E_STATE;
    else if (m->type==W_SEARCH_DICTIONARY && !ordinary_session(m->session)) err=E_STATE;
    else if (m->type==W_QUERY_CURRENT_SPAN && !ordinary_session(m->session)) err=E_STATE;
    else if ((m->type==W_QUERY_PREDICTION || m->type==W_SELECT_PREDICTION) && !ordinary_session(m->session)) err=E_STATE;
    else if (m->type==W_QUERY_EXPLAIN && !ordinary_session(m->session)) err=E_STATE;
    else if (m->type==W_QUERY_CURRENT_SPAN_CACHE && !ordinary_session(m->session)) err=E_STATE;
    else if (m->type==W_QUERY_SPAN_LINK && !ordinary_session(m->session)) err=E_STATE;
    else if (dicut_session(m->session) && m->type!=W_DICUT_INITIAL && m->type!=W_DICUT_SET && m->type!=W_DESTROY) err=E_STATE;
    else if (native_dicut_session(m->session) && m->type!=W_DICUT_INITIAL && m->type!=W_DICUT_SET && m->type!=W_DESTROY) err=E_STATE;
    else switch (m->type) {
    case W_FOCUS:
        if (n!=4 || wire_u32(p)>1) err=E_REQUEST;
        else if ((invalidate_hidden_detail_ensure(s),host_focus(m->session,(int)wire_u32(p)))<0) err=E_ENGINE;
        else {
            /* A successful explicit focus transition supersedes stale
             * restoration intent. Focus-in transfers the single focus away
             * from all other sessions; failure retains every intent because
             * the host's actual focus is then unknown. */
            if (wire_u32(p)) refresh_focus_clear_all();
            else refresh_focus_clear(m->session);
            if(!wire_u32(p))
                worker_span_link_lease_release_session(s,dictionary_identity_slot(s));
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
        else if ((worker_span_link_lease_release_session(s,dictionary_identity_slot(s)),
                  refresh_poisoned(m->session))) err=E_STATE;
        else if(input_is_quarantined(m->session)) {
            int esc=wire_u32(p)==27&&wire_u32(p+4)==0xff1b&&wire_u32(p+8)==0;
            if(esc) {
                quarantine_recovery=1;
                quarantine_recovery_output=0;
                int ok=host_key(m->session,27,0xff1b,0)>=0&&!quarantine_recovery_output&&
                    s->ui.focused&&!s->ui.visible&&!s->ui.total&&!s->ui.ordinal&&
                    !s->ui.page_count&&!s->ui.page_ordinal&&!s->ui.page_start&&
                    !s->ui.electronic_key_active&&s->ui.electronic_selected<0&&
                    !s->ui.preedit.length&&!s->ui.electronic_heading.length&&
                    !s->ui.electronic_body.length&&!s->ui.electronic_lookup_prefix.length;
                quarantine_recovery=0;
                atok_adapter_key_transaction_finish(&s->ui,0);
                if(ok) {
                    recovered_notice_capable=quarantine_notice_capable(m->session);
                    worker_test_set_input_quarantine(m->session,0,0);
                    recovered_now=1;
                }
                else {
                    /* Discard unverified state and recreate a clean session. */
                    atok_adapter_clear_prediction(&s->ui);
                    dictionary_identity_clear(dictionary_identity_slot(s));
                    worker_span_link_lease_release_session(s,dictionary_identity_slot(s));
                    host_span_link_invalidate(s);
                    int was_focused=s->ui.focused || refresh_focus_pending(m->session);
                    if (was_focused) refresh_focus_set(m->session);
                    int unsafe=store_abbrev_unsafe(host_native_mode());
                    int destroyed=!unsafe&&host_destroy(m->session)==0;
                    int created=0;
                    if(unsafe)err=E_STATE;
                    else if(destroyed) {
                        int create_rc=checked_host_create(m->session);
                        if(create_rc==-2)err=E_STATE;
                        else if(create_rc<0)err=E_ENGINE;
                        else created=1;
                    }
                    if (destroyed && !created && !err) err=E_ENGINE;
                    if(destroyed&&created) {
                        host_session *fresh=host_find(m->session);
                        if(fresh) {
                            dictionary_identity_clear(dictionary_identity_slot(fresh));
                            for(int i=0;i<HOST_SESSIONS;++i) {
                                host_session *slot=host_slot(i);
                                if(slot&&slot->id==m->session)gui_role[i]=ROLE_NORMAL;
                            }
                            /* Recreate may move the session slot. Do not use
                             * the pre-destroy `s`; recover only after restoring
                             * focus on the new session. */
                            if(!was_focused ||
                               (worker_host_focus&&worker_host_focus(m->session,1)==0)) {
                                refresh_focus_clear(m->session);
                                recovered_notice_capable=quarantine_notice_capable(m->session);
                                worker_test_set_input_quarantine(m->session,0,0);
                                recovered_now=1;
                            }
                        }
                    }
                }
            }
            else atok_adapter_key_transaction_finish(&s->ui,0);
        }
        else {
            atok_adapter_key_transaction_begin(&s->ui);
            invalidate_hidden_detail_ensure(s);
            atok_adapter_clear_prediction(&s->ui); s->prediction_advertised=0;
            dictionary_identity_unpublish(dictionary_identity_slot(s));
            if (host_key(m->session,wire_u32(p),wire_u32(p+4),wire_u32(p+8))<0) {
                atok_adapter_key_transaction_finish(&s->ui,0); err=E_STATE;
            } else atok_adapter_key_transaction_finish(&s->ui,1);
        }
        break;
    case W_LOOKUP:
        if (n!=8 || wire_u32(p)>7 || wire_u32(p+4)>65535) err=E_REQUEST;
        else if (refresh_poisoned(m->session)) err=E_STATE;
        else if(input_is_quarantined(m->session)) { /* intentionally swallowed */ }
        else {
            worker_span_link_lease_release_session(s,dictionary_identity_slot(s));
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
            worker_span_link_lease_release_session(s,dictionary_identity_slot(s));
            host_span_link_invalidate(s);
            if (host_destroy(m->session)<0) err=E_ENGINE;
            else {
                refresh_focus_clear(m->session);
                refresh_poison_clear(m->session);
                if (native_save_pending && native_save_owner==m->session) {
                    native_save_pending=0;
                    native_property_pending=0;
                    native_save_owner=0;
                }
                worker_test_set_input_quarantine(m->session,0,0);
                set_notice_capability(m->session,0);
            }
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
    case W_QUERY_CURRENT_SPAN_CACHE:
        if(n==4&&wire_u32(p)==1) {
            if(!atok_adapter_current_span_cache_fresh(&s->ui,0)) err=E_STATE;
            else if(current_span_cache_reply(s)<0) err=E_STATE;
        }
        else if((n==4||n==8)&&wire_u32(p)==2&&
                (n==4||!(wire_u32(p+4)&~1u))) {
            set_notice_capability(s->id,n==8 && (wire_u32(p+4)&1u));
            err=correction_span_reply(s,n==8?wire_u32(p+4):0,m->request);
        }
        else err=E_REQUEST;
        break;
    case W_QUERY_SPAN_LINK:
        err=span_link_reply(s,m);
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
        {
            if(current_span_request_decode(s->id,p,n)<0) {
                err=E_REQUEST;
                break;
            }
            /* A well-formed accepted type22 query supersedes the previous
             * link root even when its state check, collection, or send fails. */
            worker_span_link_lease_release_session(s,
                dictionary_identity_slot(s));
            __typeof__(host_span_link_invalidate) *volatile invalidate_fn=
                host_span_link_invalidate;
            if(invalidate_fn)invalidate_fn(s);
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
    if (!err) {
        if (recovered_now) {
            /* Only the exact recovery KEY may receive this optional reply. */
            if(recovered_notice_capable) {
                unsigned char notice[8]; wire_put(notice,1);
                wire_put(notice+4,2u);
                send_message(W_INPUT_QUARANTINED,m->session,notice,sizeof notice);
            }
        }
        if (!stop) {
            /* A focus operation may also change a different session. */
            for (int i=0;i<HOST_SESSIONS;++i) {
                host_session *item=host_slot(i);
                if (item) snapshot(item);
            }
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
