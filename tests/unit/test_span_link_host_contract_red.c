/* Span-link operations must reject absent captures before sending LE events. */
#include "le_host.h"
#include <assert.h>

int main(void)
{
    host_correction_capture capture = {0};
    host_session session = {0};
    const UTFCHAR word_data[] = {'w','o','r','d'};
    IMText word = {.encoding=UTF16_CODESET,.char_length=4};
    word.text.utf_chars = (UTFCHAR *)word_data;
    assert(host_span_link_search(&session, NULL, 1, &word, NULL, 0) ==
           HOST_SPAN_LINK_ERROR);
    assert(host_span_link_search(&session, &capture, 1, &word, NULL, 0) ==
           HOST_SPAN_LINK_ERROR);
    assert(host_span_link_restore_root(&session, &capture, 1, 0) ==
           HOST_SPAN_LINK_ERROR);
    /* search_next on an unproven session or stale capture must stay inert:
     * no capture clear, no root invalidation, no root nonce consumption. */
    assert(host_span_link_search_next(&session, &capture, 1, &word, 0) ==
           HOST_SPAN_LINK_ERROR);
    session.output_sequence_overflow = 1;
    assert(host_span_link_search_next(&session, &capture, 1, &word, 0) ==
           HOST_SPAN_LINK_ERROR);
    assert(!capture.active && !capture.link_hop.valid && !capture.original_path.data);
    assert(session.span_link_last_nonce == 0 && !session.span_link_root.valid);
    return 0;
}
