#define _GNU_SOURCE
#include "le_host.h"
#include "account.h"
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern iml_methods_t _iml_methods;
extern iml_methods_wrapper_t _iml_methods_wrapper;
static iml_methods_t callbacks;
static iml_methods_wrapper_t wrappers;
static iml_if_t interface;
static iml_desktop_t desktop;
static if_methods_t *methods;
static host_session sessions[HOST_SESSIONS];
static uint32_t current_span_scope_id;
static int current_span_feedback_valid(const host_session *s)
{
    if (!s || !s->ui.preedit.length || !s->ui.preedit_feedback) return 0;
    for (size_t i=0;i<s->ui.preedit.length;i++)
        if (s->ui.preedit_feedback[i]!=1) return 0;
    return 1;
}
static atok_output_fn output;
static int opened, desktop_open;

static void fatal(const char *message)
{ fprintf(stderr,"LE host: %s\n",message); _Exit(9); }
static host_session *by_le(iml_session le)
{
    for (int i=0;i<HOST_SESSIONS;++i)
        if (sessions[i].id && &sessions[i].le==le) return &sessions[i];
    fatal("callback for unknown session"); return NULL;
}
iml_inst *iml_execute_iml_wrapper(iml_session_t *le, iml_inst **head)
{
    host_session *s=by_le(le);
    for (iml_inst *p=*head;p;p=p->next) {
        unsigned op=p->opcode & ~IMM_CB_RESULT_REQUIRED;
        void *operand=&p->operand;
        if (atok_adapter_instruction(&s->ui,op,operand)<0) {
            /* Keep crash diagnostics useful without logging candidate text,
             * dictionary names, paths, or any string payload from the LE. */
            if (op==IMM_AUX_DRAW_2 && operand) {
                const IMAuxDrawCallbackStruct *aux=operand;
                const int *values=aux->integer_values;
                const unsigned command=values && aux->count_integer_values>=3 ? (unsigned)values[2] : 0;
                const int declared_ints=values && aux->count_integer_values>=1 ? values[0] : -1;
                const int declared_strings=values && aux->count_integer_values>=2 ? values[1] : -1;
                const char *name_class=!aux->aux_name ? "null" :
                    strcmp(aux->aux_name,"jp.co.justsystem.atokx3.BasicAux")==0 ? "basic" : "other";
                fprintf(stderr,"LE host: adapter rejected AUX_DRAW opcode=%u aux=%s ints=%d strings=%d command=%08x declared_ints=%d declared_strings=%d\n",
                        op,name_class,aux->count_integer_values,aux->count_string_values,command,
                        declared_ints,declared_strings);
            } else {
                fprintf(stderr,"LE host: adapter rejected callback opcode=%u\n",op);
            }
            fatal("unsupported or invalid adapter instruction");
        }
        if (op==IMM_LOOKUP_START) {
            IMLookupStartCallbackStruct *start=operand;
            start->whoIsMaster=IMIsMaster;
            start->CBPreference=start->IMPreference;
        }
        /* Other IML handling remains the supplied reference implementation.
         * No internal ATOK functions or diagnostic interposition are used. */
    }
    return NULL;
}
char *secure_pathname(char *path) { return path; }
static int add_listener(iml_session s,char *name,void *listener,void *value)
{ (void)s; (void)name; (void)listener; (void)value; return 0; }
static int delete_listener(iml_session s,int id) { (void)s; return id; }
static void *get_value(iml_session s,char *name,void *value)
{ (void)s; (void)name; (void)value; return NULL; }
static void set_value(iml_session s,char *name,void *value)
{ (void)s; (void)name; (void)value; }
static IMText *new_cache(int length)
{
    IMText *text=calloc(1,sizeof(*text));
    if (!text) fatal("cache allocation");
    text->encoding=UTF16_CODESET;
    text->text.utf_chars=calloc(length,sizeof(UTFCHAR));
    text->feedback=calloc(length,sizeof(IMFeedbackList));
    if (!text->text.utf_chars || !text->feedback) fatal("cache allocation");
    for (int i=0;i<length;++i) {
        text->feedback[i].feedbacks=calloc(DEFAULTFeedbackSize,sizeof(IMFeedback));
        if (!text->feedback[i].feedbacks) fatal("cache allocation");
    }
    return text;
}
host_session *host_find(uint32_t id)
{
    if (!id) return NULL;
    for (int i=0;i<HOST_SESSIONS;++i) if (sessions[i].id==id) return &sessions[i];
    return NULL;
}
host_session *host_slot(int index)
{ return index>=0 && index<HOST_SESSIONS && sessions[index].id ? &sessions[index] : NULL; }
static void link_sessions(void)
{
    desktop.session_list=NULL; desktop.session_count=0;
    for (int i=HOST_SESSIONS-1;i>=0;--i) if (sessions[i].id) {
        sessions[i].le.next=desktop.session_list;
        desktop.session_list=&sessions[i].le;
        ++desktop.session_count;
    }
}
int host_open(const char *path,atok_output_fn fn)
{
    const char *user_name=host_account_name();
    if (!user_name) { fputs("LE host: cannot resolve worker account\n",stderr); return -1; }
    output=fn;
    void *module=dlopen(path,RTLD_LAZY);
    if (!module) { fprintf(stderr,"dlopen: %s\n",dlerror()); return -1; }
    void (*info)(IMArgList,int)=dlsym(module,"if_GetIfInfo");
    if (!info) return -1;
    IMArg args[]={{IF_VERSION,NULL},{IF_METHOD_TABLE,NULL},{IF_LE_NAME,NULL},
        {IF_SUPPORTED_LOCALES,NULL},{IF_SUPPORTED_OBJECTS,NULL}};
    info(args,5);
    if (!args[0].value || strcmp(args[0].value,"1.2") || !args[1].value) return -1;
    methods=(if_methods_t *)args[1].value;
    callbacks=_iml_methods; wrappers=_iml_methods_wrapper;
    callbacks.iml_add_listener=add_listener; callbacks.iml_delete_listener=delete_listener;
    callbacks.iml_getvalue=get_value; callbacks.iml_setvalue=set_value;
    interface=(iml_if_t){0};
    interface.if_name="atokx3"; interface.if_version=args[0].value;
    interface.locale="ja_JP.UTF-8"; interface.ifpath_name="/usr/lib/iiim/le/atokx3";
    interface.m=&callbacks; interface.m_wrapper=&wrappers; interface.ifm=methods;
    interface.lename=(IMLEName *)args[2].value;
    interface.locale_list=(IMLocale *)args[3].value;
    interface.object_list=(IMObjectDescriptorStruct *)args[4].value;
    interface.dl_module=module;
    interface.nsc_get_function=host_file_function;
    if (!methods->if_OpenIF(&interface)) return -1;
    opened=1;
    desktop=(iml_desktop_t){0}; desktop.If=&interface;
    desktop.user_name=(char *)user_name; desktop.host_name="localhost";
    desktop.display_id="ipc"; desktop.client_group="connector";
    interface.desktop_list=&desktop; interface.desktop_count=1;
    IMArg user[]={{UI_USER_NAME,(char *)user_name},{UI_HOST_NAME,"localhost"},
        {UI_DISPLAY_ID,"ipc"},{UI_PROTOCOL_TYPE,UI_PROTOCOL_TYPE_IIIMP},
        {UI_CLIENT_TYPE,UI_CLIENT_TYPE_UNKNOWN},{UI_OS_NAME,"Linux"},
        {UI_OS_ARCH,"i386"},{UI_OS_VERSION,"prototype"},{UI_CLIENT_GROUP,"connector"}};
    desktop_open=methods->if_OpenDesktop(&desktop,user,9);
    return desktop_open ? 0 : -1;
}
int host_create(uint32_t id)
{
    if (!id || host_find(id)) return -1;
    host_session *s=NULL;
    for (int i=0;i<HOST_SESSIONS;++i) if (!sessions[i].id) { s=&sessions[i]; break; }
    if (!s) return -1;
    *s=(host_session){.id=id};
    atok_adapter_init(&s->ui,output,s);
    s->le.If=&interface; s->le.desktop=&desktop;
    IMArg locale={SC_CLIENT_LOCALE,"ja_JP.UTF-8"};
    if (!methods->if_CreateSC(&s->le,&locale,1)) {
        atok_adapter_destroy(&s->ui); *s=(host_session){0}; return -1;
    }
    link_sessions();
    s->le.status_cache.text=new_cache(DEFAULTStatusCacheSize);
    s->le.PreEditTextInfo.text=new_cache(DEFAULTPreEditTextBufferSize);
    s->le.PreEditTextBufferSize=DEFAULTPreEditTextBufferSize;
    s->le.PreEditAttrBufferSize=DEFAULTPreEditAttrBufferSize;
    return 0;
}
int host_focus(uint32_t id,int focused)
{
    host_session *s=host_find(id);
    if (!s) return -1;
    if (!focused) {
        if (s->ui.focused) {
            atok_adapter_focus(&s->ui,0); methods->if_UnsetSCFocus(&s->le);
        }
    } else {
        if (s->ui.focused) return 0;
        for (int i=0;i<HOST_SESSIONS;++i) if (sessions[i].id && sessions[i].ui.focused)
            host_focus(sessions[i].id,0);
        atok_adapter_focus(&s->ui,1); methods->if_SetSCFocus(&s->le);
        if (!s->triggered) {
            IMArg trigger={SC_TRIGGER_ON_NOTIFY,NULL};
            if (!methods->if_SetSCValues(&s->le,&trigger,1)) fatal("TriggerOn failed");
            s->triggered=1;
        }
        atok_request r; atok_adapter_identity(&r);
        methods->if_SendEvent(&s->le,&r.event);
    }
    callbacks.iml_delete(&s->le);
    return 0;
}
int host_key(uint32_t id,int code,int character,int modifiers)
{
    host_session *s=host_find(id);
    if (!s || !s->ui.focused) return -1;
    IMKeyEventStruct key={code,character,modifiers,0};
    IMInputEvent event={0}; event.keylist.type=IM_EventKeyList;
    event.keylist.n_key=1; event.keylist.keylist=&key;
    methods->if_SendEvent(&s->le,&event); callbacks.iml_delete(&s->le);
    return 0;
}
int host_lookup(uint32_t id,int action,int ordinal)
{
    host_session *s=host_find(id); atok_request r;
    if (!s || atok_adapter_lookup(&s->ui,action,ordinal,&r)<0) return -1;
    methods->if_SendEvent(&s->le,&r.event); callbacks.iml_delete(&s->le);
    return 0;
}
int host_ensure_detail(uint32_t id,uint32_t ordinal)
{
    static unsigned sequence=0;
    host_session *s=host_find(id);
    int values[6]={6,0,(int)0x81001001u,0,0x0e,0};
    int page0=ordinal==0 && current_span_scope_id==id && s && s->ui.focused && !s->ui.visible &&
        s->ui.preedit.length && !s->ui.total && !s->ui.ordinal && !s->ui.page_count &&
        !s->ui.page_ordinal && !s->ui.page_start && current_span_feedback_valid(s);
    if (!s || !s->ui.focused || (!s->ui.visible && !s->ui.preedit.length) || (!page0 && !s->ui.page_count) ||
        (!page0 && (s->ui.page_count<1 || s->ui.page_count>9 || s->ui.total<1 ||
        s->ui.page_ordinal<1 || s->ui.page_ordinal>s->ui.page_count ||
        s->ui.page_start<0 || s->ui.page_start>s->ui.total ||
        s->ui.page_count>s->ui.total-s->ui.page_start ||
        ordinal<1 || ordinal>65535 || s->ui.ordinal!=(int)ordinal ||
        (int)ordinal>s->ui.total || s->ui.page_start+s->ui.page_ordinal!=(int)ordinal)))
        return -1;
    if (!++sequence) sequence=1;
    values[3]=(int)sequence;
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.BasicAux",1,6,values,0,NULL};
    IMInputEvent event={0};
    event.aux.type=IM_EventAuxSet; event.aux.aux=&aux;
    methods->if_SendEvent(&s->le,&event);
    callbacks.iml_delete(&s->le);
    return 0;
}
void host_current_span_scope(uint32_t id,int active)
{
    current_span_scope_id=active?id:0;
}
static int basic_dictionary_session(uint32_t id,uint32_t ordinal,host_session **out,int allow_hidden_conversion)
{
    host_session *s=host_find(id);
    int page0=ordinal==0 && current_span_scope_id==id && s && s->ui.focused && !s->ui.visible &&
        s->ui.preedit.length && !s->ui.total && !s->ui.ordinal && !s->ui.page_count &&
        !s->ui.page_ordinal && !s->ui.page_start && current_span_feedback_valid(s);
    if(page0 && allow_hidden_conversion) { *out=s; return 0; }
    if (!s || !s->ui.focused || (!s->ui.visible && !(allow_hidden_conversion && s->ui.preedit.length)) || s->ui.page_count<1 ||
        s->ui.page_count>9 || s->ui.total<1 || s->ui.page_ordinal<1 ||
        s->ui.page_ordinal>s->ui.page_count || s->ui.page_start<0 ||
        s->ui.page_start>s->ui.total || s->ui.page_count>s->ui.total-s->ui.page_start ||
        ordinal<1 || ordinal>65535 || s->ui.ordinal!=(int)ordinal ||
        (int)ordinal>s->ui.total || s->ui.page_start+s->ui.page_ordinal!=(int)ordinal)
        return -1;
    *out=s; return 0;
}
static int basic_dictionary_event(host_session *s, IMAuxDrawCallbackStruct *aux)
{
    IMInputEvent event={0};
    event.aux.type=IM_EventAuxSet; event.aux.aux=aux;
    methods->if_SendEvent(&s->le,&event);
    callbacks.iml_delete(&s->le);
    return 0;
}
int host_basic_dictionary_prepare(uint32_t id,uint32_t ordinal,uint32_t sequence)
{
    host_session *s;
    if (!sequence || basic_dictionary_session(id,ordinal,&s,1)<0) return -1;
    int values[6]={6,0,(int)0x81001001u,(int)sequence,17,0};
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.BasicAux",1,6,values,0,NULL};
    return basic_dictionary_event(s,&aux);
}
int host_basic_dictionary_select(uint32_t id,uint32_t ordinal,uint32_t sequence,
                                 int dictionary_index,IMText *path)
{
    host_session *s;
    if (!sequence || dictionary_index<0 || !path || path->encoding!=UTF16_CODESET ||
        path->char_length<=0 || !path->text.utf_chars ||
        basic_dictionary_session(id,ordinal,&s,1)<0) return -1;
    int values[5]={5,1,0x8c000002,(int)sequence,dictionary_index};
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.BasicAux",1,5,values,1,path};
    return basic_dictionary_event(s,&aux);
}
int host_basic_dictionary_availability(uint32_t id,uint32_t ordinal,uint32_t sequence,
                                       IMAuxDrawCallbackStruct **reply)
{
    host_session *s;
    if (!sequence || !reply || basic_dictionary_session(id,ordinal,&s,0)<0) return -1;
    int values[5]={5,0,(int)0x81201002u,(int)sequence,-1};
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.BasicAux",1,5,values,0,NULL};
    IMInputEvent event={0};
    event.auxget.type=IM_EventAuxGet; event.auxget.fromaux=&aux; event.auxget.toaux=NULL;
    methods->if_SendEvent(&s->le,&event);
    *reply=event.auxget.toaux;
    return 0;
}
int host_basic_dictionary_search(uint32_t id,uint32_t ordinal,uint32_t sequence,IMText *word)
{
    host_session *s;
    if (!sequence || !word || word->encoding!=UTF16_CODESET ||
        word->char_length<1 || word->char_length>256 || !word->text.utf_chars ||
        basic_dictionary_session(id,ordinal,&s,0)<0) return -1;
    for (unsigned i=0;i<word->char_length;++i) {
        UTFCHAR c=word->text.utf_chars[i];
        if (!c || (c>=0xdc00 && c<=0xdfff)) return -1;
        if (c>=0xd800 && c<=0xdbff) {
            if (++i>=word->char_length || word->text.utf_chars[i]<0xdc00 ||
                word->text.utf_chars[i]>0xdfff) return -1;
        }
    }
    /* Exactly the observed native shape: [5,1,0x8c000003,seq,type=2] plus the
       href word verbatim. No caller-controlled AUX index/event/string. */
    int values[5]={5,1,0x8c000003,(int)sequence,2};
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.BasicAux",1,5,values,1,word};
    return basic_dictionary_event(s,&aux);
}
int host_aux_get(uint32_t id,int index,int integer_count,const int *integers,
                 int string_count,IMText *strings,IMAuxDrawCallbackStruct **reply)
{
    host_session *s=host_find(id);
    if (!s || (index!=1 && index!=4 && index!=5) || integer_count<1 || integer_count>4096 ||
        string_count<0 || string_count>4096 || !integers ||
        (string_count && !strings) || !reply) return -1;
    if (index==1) {
        host_session *authorized=NULL;
        /* Authorize against the current candidate, not the first candidate.
           basic_dictionary_session() still enforces focus and candidate/page integrity; hidden
           conversion is accepted here only for the worker's fixed resource-fetch path. */
        if (basic_dictionary_session(id,(uint32_t)s->ui.ordinal,&authorized,1)<0 || authorized!=s ||
            integer_count<7 || integers[0]!=integer_count || integers[1]!=string_count ||
            (uint32_t)integers[2]!=0x8c200011u || !integers[3] || integers[4]<1 ||
            integers[4]>(4096-5)/2 || integer_count!=5+2*integers[4] ||
            string_count!=1 || !strings || strings[0].encoding!=UTF16_CODESET ||
            strings[0].char_length<1 || strings[0].char_length>32768 ||
            !strings[0].text.utf_chars) return -1;
        unsigned path_length=(unsigned)strings[0].char_length;
        for (unsigned i=0;i<path_length;++i) {
            UTFCHAR c=strings[0].text.utf_chars[i];
            if (!c || (c>=0xdc00 && c<=0xdfff)) return -1;
            if (c>=0xd800 && c<=0xdbff) {
                if (++i>=path_length || strings[0].text.utf_chars[i]<0xdc00 ||
                    strings[0].text.utf_chars[i]>0xdfff) return -1;
            }
        }
        for (int i=0;i<integers[4];++i) {
            uint32_t type=(uint32_t)integers[5+2*i], key=(uint32_t)integers[6+2*i];
            if ((type==1 && key>255) || (type==2 && (key<1 || key>3)) ||
                (type!=1 && type!=2 && type!=3 && type!=4) || (type==4 && key!=0)) return -1;
        }
    }
    IMAuxDrawCallbackStruct aux={index==5 ? "jp.co.justsystem.atokx3.DicUTAux" :
        index==1 ? "jp.co.justsystem.atokx3.BasicAux" : "jp.co.justsystem.atokx3.PropertyAux",index,
        integer_count,(int *)integers,string_count,strings};
    IMInputEvent event={0};
    event.auxget.type=IM_EventAuxGet; event.auxget.fromaux=&aux; event.auxget.toaux=NULL;
    methods->if_SendEvent(&s->le,&event);
    *reply=event.auxget.toaux;
    return 0;
}
int host_aux_set(uint32_t id,int index,int integer_count,const int *integers,
                 int string_count,IMText *strings)
{
    host_session *s=host_find(id);
    if (!s || index!=5 || integer_count<1 || integer_count>4096 ||
        string_count<0 || string_count>4096 || !integers ||
        (string_count && !strings)) return -1;
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.DicUTAux",index,
        integer_count,(int *)integers,string_count,strings};
    IMInputEvent event={0};
    event.aux.type=IM_EventAuxSet; event.aux.aux=&aux;
    methods->if_SendEvent(&s->le,&event);
    callbacks.iml_delete(&s->le);
    return 0;
}
int host_prediction_select(uint32_t id, uint32_t selection)
{
    static uint32_t sequence;
    /* Index + 1 is the only caller-controlled value; the LE would commit its
       current cursor even for an out-of-range event, so reject it here too. */
    if (selection < 1 || selection > 8) return -1;
    if (++sequence==0) ++sequence;
    int values[7]={7,0,(int)0x8a001001u,(int)sequence,0,(int)selection,0};
    host_session *s=host_find(id);
    if(!s)return -1;
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.BasicAux",1,7,values,0,NULL};
    IMInputEvent event={0}; event.aux.type=IM_EventAuxSet;event.aux.aux=&aux;
    methods->if_SendEvent(&s->le,&event); callbacks.iml_delete(&s->le);return 0;
}
void host_aux_get_done(uint32_t id)
{ host_session *s=host_find(id); if (s) callbacks.iml_delete(&s->le); }
int host_destroy(uint32_t id)
{
    host_session *s=host_find(id);
    if (!s) return -1;
    host_focus(id,0);
    if (!methods->if_DestroySC(&s->le)) fatal("DestroySC failed");
    callbacks.iml_delete(&s->le); callbacks.iml_delete2(&s->le);
    atok_adapter_destroy(&s->ui); *s=(host_session){0}; link_sessions();
    return 0;
}
void host_close(void)
{
    for (int i=0;i<HOST_SESSIONS;++i) if (sessions[i].id) host_destroy(sessions[i].id);
    if (desktop_open) methods->if_CloseDesktop(&desktop);
    if (opened) methods->if_CloseIF(&interface);
    /* Caller uses _Exit: deferred destructor investigation, not a fix. */
}
