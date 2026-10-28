/* Proofreading explanation (ExplainView 0x87) adapter regression tests.
 *
 * The 0x87 family is optional: it must never emit COMMIT/FORWARD, must never
 * return -1 to the LE host for a malformed payload, and must never leave a
 * partially replaced cache behind. The fixture shapes mirror the observed
 * product frame (ni=5+n, ns=2n, one '0'/'1' flag per UTF-16 unit). */
#include "atok_adapter.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int commits, forwards;
static void output(void *user, atok_output_kind kind, const void *data)
{
    (void)user; (void)data;
    if (kind == ATOK_COMMIT) ++commits;
    else ++forwards;
}
static IMText text(UTFCHAR *s, unsigned n)
{
    IMText t = {0}; t.encoding = UTF16_CODESET; t.text.utf_chars = s; t.char_length = n; return t;
}
static int message(atok_adapter *a, int *v, unsigned ni, IMText *s, unsigned ns)
{
    IMAuxDrawCallbackStruct d = {"jp.co.justsystem.atokx3.BasicAux", 1, ni, v, ns, s};
    return atok_adapter_instruction(a, IMM_AUX_DRAW_2, &d);
}
static void compose(atok_adapter *a)
{
    UTFCHAR reading[] = {0x304b, 0x3093, 0x3058};
    IMText t = text(reading, 3);
    IMPreeditDrawCallbackStruct d = {0}; d.text = &t; d.chg_length = a->preedit.length; d.caret = 3;
    assert(atok_adapter_instruction(a, IMM_PREEDIT_DRAW, &d) == 1);
}
static void focus_on(atok_adapter *a) { atok_adapter_focus(a, 1); }
static void write_fixture(UTFCHAR *title, UTFCHAR *title_flags, UTFCHAR *body,
                          UTFCHAR *body_flags, UTFCHAR *example, UTFCHAR *example_flags)
{
    title[0] = 'T';
    title_flags[0] = '0';
    body[0] = 'A'; body[1] = 'B'; body[2] = 'C'; body[3] = 'D';
    body_flags[0] = '0'; body_flags[1] = '0'; body_flags[2] = '1'; body_flags[3] = '1';
    example[0] = 'E';
    example_flags[0] = '0';
}
static int explain_fixture(atok_adapter *a, int force_type)
{
    UTFCHAR title[1], title_flags[1], body[4], body_flags[4], example[1], example_flags[1];
    write_fixture(title, title_flags, body, body_flags, example, example_flags);
    IMText strings[] = {text(title, 1), text(title_flags, 1), text(body, 4), text(body_flags, 4),
                        text(example, 1), text(example_flags, 1)};
    int values[] = {8, 6, (int)0x87100003u, 0, 3, force_type, 0, 3};
    return message(a, values, 8, strings, 6);
}
static int explain_show(atok_adapter *a)
{
    int show[] = {4, 0, (int)0x87100001u, 0};
    return message(a, show, 4, NULL, 0);
}
static int explain_hide(atok_adapter *a)
{
    int hide[] = {4, 0, (int)0x87100002u, 0};
    return message(a, hide, 4, NULL, 0);
}
static void single_prediction(atok_adapter *a)
{
    UTFCHAR label[] = {'L'}, caption[] = {'C'}, candidate[] = {0x6f22, 0x5b57};
    IMText s[] = {text(label, 1), text(caption, 1), text(candidate, 2)};
    int v[] = {15, 3, (int)0x8a100003u, 0, 0, 1, 0, 0, 60, 158, -1, 0, 1000, 0, 0};
    assert(message(a, v, 15, s, 3) == 1);
    int show[] = {5, 0, (int)0x8a100001u, 0, 0};
    assert(message(a, show, 5, NULL, 0) == 1 && a->prediction_visible);
}
static void check_revoked(atok_adapter *a)
{
    assert(a->explain_count == 0 && !a->explain_visible);
    for (int i = 0; i < ATOK_EXPLAIN_MAX; ++i) {
        assert(a->explain_texts[i].length == 0 && a->explain_texts[i].data == NULL);
        assert(a->explain_flags[i].length == 0 && a->explain_flags[i].data == NULL);
    }
}
/* Every malformed optional SetData must revoke and stay non-fatal: the host
 * maps -1 to a fatal _Exit, so only 0 is acceptable here. */
static void malformed_set(atok_adapter *a, int *values, unsigned ni, IMText *strings, unsigned ns)
{
    uint64_t before = a->explain_revision;
    assert(message(a, values, ni, strings, ns) == 0);
    check_revoked(a);
    assert(a->explain_revision > before); /* The previous generation is lost. */
}
int main(void)
{
    atok_adapter a;
    atok_adapter_init(&a, output, NULL);
    focus_on(&a);
    compose(&a);

    /* 1. Observed three-entry shape is decoded into owned cache. SetData is
     *    not Show; every entry keeps type, body and equal-length span mask. */
    UTFCHAR *title = malloc(sizeof(UTFCHAR)), *title_flags = malloc(sizeof(UTFCHAR));
    UTFCHAR *body = malloc(4 * sizeof(UTFCHAR)), *body_flags = malloc(4 * sizeof(UTFCHAR));
    UTFCHAR *example = malloc(sizeof(UTFCHAR)), *example_flags = malloc(sizeof(UTFCHAR));
    assert(title && title_flags && body && body_flags && example && example_flags);
    write_fixture(title, title_flags, body, body_flags, example, example_flags);
    IMText fixture[] = {text(title, 1), text(title_flags, 1), text(body, 4), text(body_flags, 4),
                        text(example, 1), text(example_flags, 1)};
    int set[] = {8, 6, (int)0x87100003u, 0, 3, 2, 0, 3};
    uint64_t revision = a.explain_revision;
    assert(message(&a, set, 8, fixture, 6) == 1);
    assert(a.explain_count == 3 && !a.explain_visible);
    assert(a.explain_types[0] == 2 && a.explain_types[1] == 0 && a.explain_types[2] == 3);
    assert(a.explain_texts[0].length == 1 && a.explain_texts[0].data[0] == 'T');
    assert(a.explain_texts[1].length == 4 && a.explain_texts[1].data[3] == 'D');
    assert(a.explain_flags[1].length == 4 && a.explain_flags[1].data[2] == '1');
    assert(a.explain_texts[2].length == 1 && a.explain_flags[2].data[0] == '0');
    assert(a.explain_revision > revision && a.explain_revision != 0);
    /* The cache owns its copies: caller storage may be reused immediately. */
    title[0] = 'X'; body[0] = 'Z'; body_flags[0] = '1';
    assert(a.explain_texts[0].data[0] == 'T' && a.explain_texts[1].data[0] == 'A' &&
           a.explain_flags[1].data[0] == '0');
    free(title); free(title_flags); free(body); free(body_flags); free(example); free(example_flags);
    assert(commits == 0 && forwards == 0);

    /* 2. Show opens the established cache and advances the revision. */
    revision = a.explain_revision;
    assert(explain_show(&a) == 1 && a.explain_visible);
    assert(a.explain_revision > revision);
    assert(commits == 0);

    /* 3. Hide is idempotent: it clears both entries and visibility and always
     *    advances the revision. */
    revision = a.explain_revision;
    assert(explain_hide(&a) == 1);
    check_revoked(&a);
    assert(a.explain_revision > revision);
    revision = a.explain_revision;
    assert(explain_hide(&a) == 1);
    check_revoked(&a);
    assert(a.explain_revision > revision);

    /* 4. A Show alone never resurrects a revoked cache, and leaves no trace. */
    revision = a.explain_revision;
    assert(explain_show(&a) == 0 && !a.explain_visible && a.explain_count == 0);
    assert(a.explain_revision == revision);

    /* 5. A new SetData replaces the whole set atomically, including the
     *    removal of stale trailing entries. */
    assert(explain_fixture(&a, 2) == 1 && a.explain_count == 3);
    UTFCHAR only[] = {'Q'}, only_flag[] = {'1'};
    IMText one[] = {text(only, 1), text(only_flag, 1)};
    int one_set[] = {6, 2, (int)0x87100003u, 0, 1, 0};
    assert(message(&a, one_set, 6, one, 2) == 1);
    assert(a.explain_count == 1 && !a.explain_visible);
    assert(a.explain_texts[0].length == 1 && a.explain_texts[0].data[0] == 'Q');
    assert(a.explain_texts[1].length == 0 && a.explain_texts[1].data == NULL);
    assert(a.explain_flags[2].length == 0 && a.explain_flags[2].data == NULL);

    /* 6. Malformed envelopes and bodies revoke instead of partially applying,
     *    and unrelated prediction state survives. */
    assert(explain_show(&a) == 1);
    single_prediction(&a);
    assert(a.prediction_text.length == 2 && a.prediction_visible);
    {
        int bad_envelope[] = {6, 2, (int)0x87100003u, 0, 1, 0};
        IMText bad_strings[] = {text(only, 1), text(only_flag, 1)};
        malformed_set(&a, bad_envelope, 6, bad_strings, 5); /* v[1] != ns */
        malformed_set(&a, bad_envelope, 5, bad_strings, 2); /* v[0] != ni */
        assert(a.prediction_text.length == 2); /* Optional 0x87 never touches it. */
        int nonzero_reserved[] = {6, 2, (int)0x87100003u, 1, 1, 0};
        malformed_set(&a, nonzero_reserved, 6, bad_strings, 2);
        int bad_type1[] = {6, 2, (int)0x87100003u, 0, 1, 1};
        malformed_set(&a, bad_type1, 6, bad_strings, 2);
        int bad_type5[] = {6, 2, (int)0x87100003u, 0, 1, 5};
        malformed_set(&a, bad_type5, 6, bad_strings, 2);
        int bad_type_negative[] = {6, 2, (int)0x87100003u, 0, 1, -1};
        malformed_set(&a, bad_type_negative, 6, bad_strings, 2);
        /* Flag/text unit length mismatch: text 4, flags 3. */
        UTFCHAR t4[] = {'A', 'B', 'C', 'D'}, f3[] = {'0', '0', '0'};
        IMText mismatch[] = {text(t4, 4), text(f3, 3)};
        int four[] = {6, 2, (int)0x87100003u, 0, 1, 0};
        malformed_set(&a, four, 6, mismatch, 2);
        /* Non '0'/'1' flag. */
        UTFCHAR f2[] = {'2', '0'};
        IMText bad_flag[] = {text(t4, 4), text(f2, 2)};
        malformed_set(&a, four, 6, bad_flag, 2);
        /* UTF-16 body errors: unpaired surrogate, embedded NUL, empty body. */
        UTFCHAR surrogate[] = {0xd800}, nul[] = {0}, empty[1] = {0};
        UTFCHAR sf[] = {'0'};
        IMText lone_high[] = {text(surrogate, 1), text(sf, 1)};
        malformed_set(&a, four, 6, lone_high, 2);
        IMText with_nul[] = {text(nul, 1), text(sf, 1)};
        malformed_set(&a, four, 6, with_nul, 2);
        IMText empty_body[] = {text(empty, 0), text(sf, 0)};
        malformed_set(&a, four, 6, empty_body, 2);
        /* Low surrogate without a preceding high surrogate. */
        UTFCHAR low[] = {0xdc00};
        IMText lone_low[] = {text(low, 1), text(sf, 1)};
        malformed_set(&a, four, 6, lone_low, 2);
        /* A later entry failing must revoke the earlier valid entry too: no
         * partial replacement is ever observable. */
        UTFCHAR ok_text[] = {'O'}, ok_flag[] = {'0'}, bad_text[] = {'B'}, bad_flag_unit[] = {'x'};
        IMText two_entries[] = {text(ok_text, 1), text(ok_flag, 1),
                                text(bad_text, 1), text(bad_flag_unit, 1)};
        int two[] = {7, 4, (int)0x87100003u, 0, 2, 0, 0};
        malformed_set(&a, two, 7, two_entries, 4);
    }

    /* 7. Bounds: 4096 units per entry and 16384 units in total are enforced;
     *    n=0 is accepted as an explicit empty replacement, n=17 is not. */
    {
        UTFCHAR *big = malloc(4097 * sizeof(UTFCHAR));
        UTFCHAR *big_flags = malloc(4097 * sizeof(UTFCHAR));
        assert(big && big_flags);
        for (int i = 0; i < 4097; ++i) { big[i] = 'a'; big_flags[i] = '0'; }
        IMText too_long[] = {text(big, 4097), text(big_flags, 4097)};
        int one_big[] = {6, 2, (int)0x87100003u, 0, 1, 0};
        malformed_set(&a, one_big, 6, too_long, 2);
        free(big); free(big_flags);
        int empty_set[] = {5, 0, (int)0x87100003u, 0, 0};
        revision = a.explain_revision;
        assert(message(&a, empty_set, 5, NULL, 0) == 1);
        check_revoked(&a);
        assert(a.explain_revision > revision);
        int over_count[] = {22, 34, (int)0x87100003u, 0, 17, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        UTFCHAR fill[17] = {0}, fill_flags[17] = {0};
        IMText fill_strings[34];
        for (int i = 0; i < 17; ++i) { fill[i] = 'a'; fill_flags[i] = '0';
            fill_strings[2 * i] = text(&fill[i], 1); fill_strings[2 * i + 1] = text(&fill_flags[i], 1); }
        malformed_set(&a, over_count, 22, fill_strings, 34);
        /* Total across entries: 16 x 1025 units = 16400 > 16384. */
        UTFCHAR *many = calloc(16 * 1025, sizeof(UTFCHAR));
        UTFCHAR *many_flags = calloc(16 * 1025, sizeof(UTFCHAR));
        IMText many_strings[32];
        int many_ints[22] = {21, 32, (int)0x87100003u, 0, 16};
        assert(many && many_flags);
        for (int i = 0; i < 16 * 1025; ++i) { many[i] = 'm'; many_flags[i] = '0'; }
        for (int i = 0; i < 16; ++i) {
            many_ints[5 + i] = 0;
            many_strings[2 * i] = text(many + i * 1025, 1025);
            many_strings[2 * i + 1] = text(many_flags + i * 1025, 1025);
        }
        malformed_set(&a, many_ints, 21, many_strings, 32);
        free(many); free(many_flags);
    }

    /* 8. Encoder limits at the boundary are accepted (16 x 1024 = 16384). */
    {
        UTFCHAR *many = calloc(16 * 1024, sizeof(UTFCHAR));
        UTFCHAR *many_flags = calloc(16 * 1024, sizeof(UTFCHAR));
        IMText many_strings[32];
        int many_ints[21] = {21, 32, (int)0x87100003u, 0, 16};
        assert(many && many_flags);
        for (int i = 0; i < 16 * 1024; ++i) { many[i] = 'm'; many_flags[i] = '1'; }
        for (int i = 0; i < 16; ++i) {
            many_ints[5 + i] = (i == 15) ? 4 : 0;
            many_strings[2 * i] = text(many + i * 1024, 1024);
            many_strings[2 * i + 1] = text(many_flags + i * 1024, 1024);
        }
        assert(message(&a, many_ints, 21, many_strings, 32) == 1);
        assert(a.explain_count == 16 && !a.explain_visible);
        assert(a.explain_types[15] == 4 && a.explain_texts[15].length == 1024);
        assert(explain_show(&a) == 1 && a.explain_visible);
        free(many); free(many_flags);
    }

    /* 9. ExplainTip chip traffic does not disturb the explanation cache (the
     *    existing prediction revocation side effect is preserved). */
    assert(explain_fixture(&a, 2) == 1);
    assert(explain_show(&a) == 1);
    revision = a.explain_revision;
    {
        UTFCHAR label[] = {0x89e3, 0x8aac}, caption[] = {':'};
        IMText chip[] = {text(label, 2), text(caption, 1)};
        int type4[] = {15, 2, (int)0x8a100003u, 0, 4, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        assert(message(&a, type4, 15, chip, 2) == 0);
    }
    assert(a.explain_count == 3 && a.explain_visible);
    assert(a.explain_revision == revision);
    assert(!a.prediction_visible && !a.prediction_text.length);

    /* 10. Lifecycle: commit, preedit done and focus loss revoke; a preedit
     *     edit is undocumented by the product and intentionally keeps it. */
    assert(explain_fixture(&a, 2) == 1 && explain_show(&a) == 1);
    compose(&a);
    assert(a.explain_count == 3 && a.explain_visible); /* Edit is not a clear. */
    assert(explain_show(&a) == 1);
    UTFCHAR result[] = {'R'}; IMText committed = text(result, 1);
    assert(atok_adapter_instruction(&a, IMM_COMMIT, &committed) == 1);
    assert(commits == 1 && forwards == 0);
    check_revoked(&a);
    assert(explain_show(&a) == 0 && !a.explain_visible);
    assert(explain_fixture(&a, 2) == 1 && explain_show(&a) == 1);
    assert(atok_adapter_instruction(&a, IMM_PREEDIT_DONE, NULL) == 1);
    check_revoked(&a);
    assert(explain_fixture(&a, 2) == 1 && explain_show(&a) == 1);
    atok_adapter_focus(&a, 0);
    check_revoked(&a);
    atok_adapter_focus(&a, 1);
    assert(explain_show(&a) == 0 && !a.explain_visible);
    /* An unfocused SetData is not cached (the LE keeps sending these). */
    atok_adapter_focus(&a, 0);
    assert(explain_fixture(&a, 2) == 0);
    check_revoked(&a);
    atok_adapter_focus(&a, 1);

    /* 11. Revision never becomes zero, even across a wrap of the counter. */
    a.explain_revision = UINT64_MAX;
    assert(explain_hide(&a) == 1);
    assert(a.explain_revision == 1);

    /* 12. Session teardown frees a populated cache (checked under ASan). */
    assert(explain_fixture(&a, 2) == 1 && explain_show(&a) == 1);
    atok_adapter_destroy(&a);
    assert(commits == 1 && forwards == 0);

    puts("PASS explain adapter: owned bounded atomic cache, strict flags, lifecycle, fail-closed");
    return 0;
}
