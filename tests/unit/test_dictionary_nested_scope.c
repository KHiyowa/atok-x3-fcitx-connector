/* Regression coverage for the re-entrant dictionary query scope.
 *
 * Only the outermost begin starts a new query result; an inner begin/end pair
 * must not erase output already observed by its enclosing transaction, and the
 * suppression flag must stay active until the outermost end. The final result
 * remains queryable after that end and is reset only by the next outermost
 * begin. Unbalanced stray ends must never reactivate suppression. */
#include "../../src/worker/worker_dictionary.c"
#include <assert.h>

/* Mirrors a caller that enters a nested dictionary helper, observes output,
 * and then takes its single cleanup label: the inner end must leave the
 * enclosing scope active so the caller can still fail the whole query closed. */
static void cleanup_after_nested_output(void)
{
    dictionary_query_begin();
    assert(worker_dictionary_query_active());
    assert(!worker_dictionary_query_output_seen());
    dictionary_query_begin();
    worker_dictionary_note_output();
    if(1) dictionary_query_end(); /* inner helper cleanup */
    assert(worker_dictionary_query_active());
    assert(worker_dictionary_query_output_seen());
    dictionary_query_end();
    assert(!worker_dictionary_query_active());
    assert(worker_dictionary_query_output_seen());
}

int main(void)
{
    /* An end without a begin must be harmless: no underflow, no activation. */
    dictionary_query_end();
    assert(!worker_dictionary_query_active());

    /* Basic nesting: inner begin keeps the enclosing result, inner end keeps
       the enclosing scope active. */
    dictionary_query_begin();
    assert(worker_dictionary_query_active());
    assert(!worker_dictionary_query_output_seen());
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

    /* A fresh outermost begin is the only place the previous result is reset.
       It also serves as the outer scope for the depth-three case below. */
    dictionary_query_begin();
    assert(worker_dictionary_query_active());
    assert(!worker_dictionary_query_output_seen());

    /* Output first observed at depth three survives the whole unwind. */
    dictionary_query_begin();
    dictionary_query_begin();
    assert(worker_dictionary_query_active());
    worker_dictionary_note_output();
    dictionary_query_end();
    assert(worker_dictionary_query_active());
    assert(worker_dictionary_query_output_seen());
    dictionary_query_end();
    assert(worker_dictionary_query_active());
    assert(worker_dictionary_query_output_seen());
    dictionary_query_end();
    assert(!worker_dictionary_query_active());
    assert(worker_dictionary_query_output_seen());

    cleanup_after_nested_output();

    /* Ordinary consecutive scopes keep their independent results. */
    dictionary_query_begin();
    assert(worker_dictionary_query_active());
    assert(!worker_dictionary_query_output_seen());
    dictionary_query_end();
    assert(!worker_dictionary_query_active());
    assert(!worker_dictionary_query_output_seen());
    dictionary_query_begin();
    worker_dictionary_note_output();
    dictionary_query_end();
    assert(!worker_dictionary_query_active());
    assert(worker_dictionary_query_output_seen());
    dictionary_query_begin();
    assert(worker_dictionary_query_active());
    assert(!worker_dictionary_query_output_seen());
    dictionary_query_end();
    assert(!worker_dictionary_query_active());
    assert(!worker_dictionary_query_output_seen());

    /* Extra ends after a completed scope neither reactivate nor clear it. */
    dictionary_query_begin();
    worker_dictionary_note_output();
    dictionary_query_end();
    dictionary_query_end();
    dictionary_query_end();
    assert(!worker_dictionary_query_active());
    assert(worker_dictionary_query_output_seen());

    /* A begin after unbalanced ends is still an outermost begin, not a nested
       continuation, so it resets the result and activates normally. */
    dictionary_query_begin();
    assert(worker_dictionary_query_active());
    assert(!worker_dictionary_query_output_seen());
    dictionary_query_end();
    assert(!worker_dictionary_query_active());
    assert(!worker_dictionary_query_output_seen());

    puts("PASS dictionary nested query scope depth and balance");
    return 0;
}
