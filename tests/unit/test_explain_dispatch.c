/* QUERY_EXPLAIN (25) / EXPLAIN_REPLY (113) worker dispatch regression tests.
 *
 * Read-only projection of the adapter's owned ExplainView cache: exactly one
 * 113 before the usual SNAPSHOT/DONE, ordinary-input role only, no LE call,
 * no COMMIT/FORWARD, strict schema and fail-closed lengths. */
#define ATOK_DETAIL_DISPATCH_MAIN explain_existing_dispatch_main
#include "test_detail_dispatch.c"

static UTFCHAR explain_word[] = {'w'};
static UTFCHAR explain_body[] = {'A', 'B'};
static UTFCHAR explain_flags[] = {'0', '1'};
static uint32_t explain_feedback[] = {2};

static void reset_session(void)
{
    session = (host_session){0};
    session.id = 7;
    session.ui.focused = 1;
    session.ui.preedit = (atok_text){explain_word, 1};
    session.ui.preedit_feedback = explain_feedback;
    session.ui.caret = 1;
    gui_role[0] = ROLE_NORMAL;
    peer = 1; request_id = 61;
    reset();
}
static void ready_explain(void)
{
    reset_session();
    session.ui.explain_visible = 1;
    session.ui.explain_revision = 77;
    session.ui.explain_count = 1;
    session.ui.explain_types[0] = 0;
    session.ui.explain_texts[0] = (atok_text){explain_body, 2};
    session.ui.explain_flags[0] = (atok_text){explain_flags, 2};
}
static void ready_empty(void)
{
    reset_session();
}
static int contains(uint32_t t) { for (unsigned i = 0; i < count; ++i) if (types[i] == t) return 1; return 0; }
static unsigned index_of(uint32_t t) { for (unsigned i = 0; i < count; ++i) if (types[i] == t) return i; return count; }
static void no_input_output(void)
{
    assert(!contains(W_COMMIT) && !contains(W_FORWARD));
}
static void expect_ok_tail(void)
{
    assert(count >= 2);
    assert(types[count - 1] == W_DONE && codes[count - 1] == 0);
    assert(contains(W_SNAPSHOT));
}
static void query(unsigned char *p, uint32_t n)
{
    wire_message q = {W_QUERY_EXPLAIN, 61, 7, n, p};
    reset();
    assert(dispatch(&q) == 0);
}
int main(void)
{
    unsigned char schema1[4] = {0, 0, 0, 1};
    unsigned char schema2[4] = {0, 0, 0, 2};
    unsigned char five[5] = {0, 0, 0, 1, 0};
    unsigned char eight[8] = {0, 0, 0, 1, 0, 0, 0, 0};

    /* 1. A populated cache produces exactly one structured reply, then the
     *    usual SNAPSHOT and DONE, all correlated to the request/session. */
    ready_explain();
    uint64_t ensure_before = (uint64_t)ensure_calls;
    query(schema1, 4);
    assert(count == 3);
    assert(types[0] == W_EXPLAIN_REPLY && requests[0] == 61 && sessions[0] == 7);
    assert(index_of(W_EXPLAIN_REPLY) == 0);
    assert(last_payload_type == W_EXPLAIN_REPLY);
    /* schema, revision hi/lo, visible, count, preedit echo, then entries. */
    assert(last_payload_length == 46);
    assert(wire_u32(last_payload) == 1);
    assert(wire_u32(last_payload + 4) == 0);
    assert(wire_u32(last_payload + 8) == 77);
    assert(wire_u32(last_payload + 12) == 1);
    assert(wire_u32(last_payload + 16) == 1);
    assert(wire_u32(last_payload + 20) == 1 && last_payload[25] == 'w');
    assert(wire_u32(last_payload + 26) == 0);      /* type 0: body */
    assert(wire_u32(last_payload + 30) == 2);      /* body units */
    assert(last_payload[35] == 'A' && last_payload[37] == 'B');
    assert(wire_u32(last_payload + 38) == 2);      /* flag units */
    assert(last_payload[43] == '0' && last_payload[45] == '1');
    expect_ok_tail();
    no_input_output();
    assert((uint64_t)ensure_calls == ensure_before); /* Cache read: no LE call. */

    /* 2. Hidden state is reported as empty without entries. */
    session.ui.explain_visible = 0;
    query(schema1, 4);
    assert(types[0] == W_EXPLAIN_REPLY);
    assert(wire_u32(last_payload) == 1);
    assert(wire_u32(last_payload + 4) == 0 && wire_u32(last_payload + 8) == 0);
    assert(wire_u32(last_payload + 12) == 0 && wire_u32(last_payload + 16) == 0);
    assert(last_payload_length == 26); /* fixed 20 + preedit text */
    expect_ok_tail();
    no_input_output();

    /* 3. An empty cache is a valid reply, not an error. */
    ready_empty();
    query(schema1, 4);
    assert(types[0] == W_EXPLAIN_REPLY && wire_u32(last_payload + 12) == 0 &&
           wire_u32(last_payload + 16) == 0);
    expect_ok_tail();
    no_input_output();

    /* 4. Only the fixed schema 1 payload is accepted. */
    ready_explain();
    query(schema2, 4);
    assert(types[0] == W_ERROR && codes[0] == E_REQUEST && !contains(W_EXPLAIN_REPLY));
    query(five, 5);
    assert(types[0] == W_ERROR && codes[0] == E_REQUEST && !contains(W_EXPLAIN_REPLY));
    query(eight, 8);
    assert(types[0] == W_ERROR && codes[0] == E_REQUEST && !contains(W_EXPLAIN_REPLY));
    query(NULL, 0);
    assert(types[0] == W_ERROR && codes[0] == E_REQUEST && !contains(W_EXPLAIN_REPLY));

    /* 5. Role gate: only the ordinary input role may observe the cache. */
    ready_explain();
    {
        unsigned char probe[4] = {0, 0, 0, 1};
        int roles[] = {ROLE_PROPERTYAUX, ROLE_DICUT, ROLE_NATIVE_PROPERTYAUX, ROLE_NATIVE_DICUT};
        for (unsigned i = 0; i < sizeof(roles) / sizeof(roles[0]); ++i) {
            gui_role[0] = (unsigned char)roles[i];
            reset();
            wire_message q = {W_QUERY_EXPLAIN, 61, 7, 4, probe};
            assert(dispatch(&q) == 0);
            assert(types[0] == W_ERROR && codes[0] == E_STATE);
            assert(!contains(W_EXPLAIN_REPLY));
        }
    }

    /* 6. An inconsistent adapter cache degrades to the empty state instead of
     *    leaking a partial entry or failing the worker. */
    ready_explain();
    session.ui.explain_types[0] = 9;
    query(schema1, 4);
    assert(types[0] == W_EXPLAIN_REPLY && wire_u32(last_payload + 12) == 0 &&
           wire_u32(last_payload + 16) == 0);
    expect_ok_tail();
    ready_explain();
    session.ui.explain_flags[0].length = 1;
    query(schema1, 4);
    assert(wire_u32(last_payload + 12) == 0 && wire_u32(last_payload + 16) == 0);
    expect_ok_tail();
    ready_explain();
    session.ui.explain_count = 17;
    query(schema1, 4);
    assert(wire_u32(last_payload + 12) == 0 && wire_u32(last_payload + 16) == 0);
    expect_ok_tail();
    ready_explain();
    session.ui.explain_revision = 0; /* visible without a generation */
    query(schema1, 4);
    assert(types[0] == W_EXPLAIN_REPLY && wire_u32(last_payload + 12) == 0 &&
           wire_u32(last_payload + 16) == 0);
    expect_ok_tail();
    no_input_output();

    /* 7. Unsolicited prohibition: no other request type produces a 113. */
    ready_explain();
    {
        wire_message state = {W_STATE, 61, 7, 0, NULL};
        reset();
        assert(dispatch(&state) == 0);
        assert(!contains(W_EXPLAIN_REPLY));
        no_input_output();
        unsigned char focus[4] = {0, 0, 0, 1};
        wire_message f = {W_FOCUS, 61, 7, 4, focus};
        reset();
        assert(dispatch(&f) == 0);
        assert(!contains(W_EXPLAIN_REPLY));
        no_input_output();
    }

    puts("PASS explain dispatch: schema 1 read-only query, role gate, fail-closed reply");
    return 0;
}
