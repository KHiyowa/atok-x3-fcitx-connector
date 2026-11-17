#ifndef ATOK_WIRE_H
#define ATOK_WIRE_H
#include <stdint.h>
#include <stddef.h>
#define WIRE_VERSION 3u
#define WIRE_MAX 1048576u
enum { W_CREATE=1, W_FOCUS, W_KEY, W_LOOKUP, W_DESTROY, W_STATE, W_STOP,
        W_AUX_GET=8, W_AUX_SAVE=9, W_CREATE_GUI=10, W_NATIVE_SAVE=11,
        W_CREATE_DICUT=12, W_DICUT_INITIAL=13, W_DICUT_SET=14, W_CREATE_NATIVE_GUI=15,
        W_CREATE_NATIVE_DICUT=16,
        W_SNAPSHOT=101, W_COMMIT, W_FORWARD, W_ERROR, W_DONE,
       W_AUX_REPLY=106, W_DETAIL_REPLY=107, W_GET_DETAIL=17, W_ENSURE_DETAIL=18,
       W_QUERY_DICTIONARIES=19, W_DICTIONARIES_REPLY=108,
       W_QUERY_DICTIONARY_AVAILABILITY=20, W_SEARCH_DICTIONARY=21,
       W_DICTIONARY_SEARCH_REPLY=109, W_QUERY_CURRENT_SPAN=22,
         W_CURRENT_SPAN_REPLY=110, W_AUDIO_CHUNK=111,
        W_QUERY_PREDICTION=23, W_SELECT_PREDICTION=24,
        W_PREDICTION_REPLY=112,
        W_QUERY_EXPLAIN=25, W_EXPLAIN_REPLY=113,
        W_QUERY_CURRENT_SPAN_CACHE=26, W_CURRENT_SPAN_CACHE_REPLY=114,
         W_INPUT_QUARANTINED=115,
         W_QUERY_SPAN_LINK=27, W_SPAN_LINK_REPLY=116 };
enum { E_REQUEST=1, E_SESSION, E_STATE, E_LIMIT, E_ENGINE };
typedef struct {
    uint32_t type, request, session, length;
    unsigned char *data;
} wire_message;
uint32_t wire_u32(const unsigned char *);
void wire_put(unsigned char *, uint32_t);
/* read: 1 complete, 0 clean EOF, -1 malformed/partial/I/O/allocation failure. */
int wire_read(int fd, wire_message *);
int wire_send(int fd, uint32_t type, uint32_t request, uint32_t session,
              const void *data, uint32_t length);
void wire_free(wire_message *);
#endif
