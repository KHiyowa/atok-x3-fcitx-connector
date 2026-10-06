#ifndef ATOK_SETTINGS_H
#define ATOK_SETTINGS_H
#include "../host/property.h"
#define SETTINGS_MAX 64
typedef struct {
    property_text section,key,value,labels[6];
    int32_t numbers[6];
    uint32_t choices;
} settings_item;
typedef struct {
    settings_item items[SETTINGS_MAX];
    uint32_t count,revision,owner;
    int valid;
} settings_state;
typedef int (*settings_backend)(uint32_t,const property_text *,const property_text *,
                               const property_text *,property_text *,int);
int settings_load(settings_state *,const char *);
int settings_read(settings_state *,uint32_t,settings_backend);
/* APPLY payload: revision, count, (item ordinal, signed enum value)*. */
int settings_apply(settings_state *,uint32_t,const unsigned char *,uint32_t,settings_backend);
int settings_text_equal(const property_text *,const property_text *);
#endif
