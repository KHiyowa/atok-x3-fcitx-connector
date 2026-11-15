/* RED: a nested dictionary operation must not erase output observed by its
 * enclosing transaction or disable suppression before that transaction ends. */
#include "../../src/worker/worker_dictionary.c"
#include <assert.h>

int main(void)
{
    dictionary_query_begin();
    assert(worker_dictionary_query_active());
    worker_dictionary_note_output();
    assert(worker_dictionary_query_output_seen());
    dictionary_query_begin();
    assert(worker_dictionary_query_active());
    assert(worker_dictionary_query_output_seen());
    dictionary_query_end();
    assert(worker_dictionary_query_active());
    assert(worker_dictionary_query_output_seen());
    dictionary_query_end();
    assert(!worker_dictionary_query_active());
    assert(worker_dictionary_query_output_seen());
    dictionary_query_begin();
    assert(!worker_dictionary_query_output_seen());
    dictionary_query_end();
    return 0;
}
