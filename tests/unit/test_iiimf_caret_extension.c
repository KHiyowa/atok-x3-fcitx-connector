/* Dynamic coverage for the IIIMF caret-extension buffer growth.
   The unpatched SunIMSubr.c frees PreEditTextInfo.text->feedback, then
   reads that freed array while releasing the per-entry feedbacks and
   frees the array a second time once a preedit exceeds the 512-unit
   cache. Built twice: against the original source (expected to trip
   ASan) and against the build-time overlay copy (expected to pass). */
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#ifndef SUNIMSUBR_SOURCE
#define SUNIMSUBR_SOURCE "SunIMSubr.c"
#endif
#include SUNIMSUBR_SOURCE

iml_inst *iml_execute_iml_wrapper(iml_session_t *s, iml_inst **lp)
{ (void)s; (void)lp; return NULL; }
char *secure_pathname(char *name) { return name; }

static iml_methods_t methods;
static iml_if_t iface;

static void *fake_new(iml_session s, int size)
{ (void)s; return calloc(1, (size_t)size); }

static IMText *make_cache(int length)
{
    IMText *t = calloc(1, sizeof *t);
    assert(t);
    t->encoding = UTF16_CODESET;
    t->text.utf_chars = calloc((size_t)length, sizeof *t->text.utf_chars);
    t->feedback = calloc((size_t)length, sizeof *t->feedback);
    assert(t->text.utf_chars && t->feedback);
    for (int i = 0; i < length; ++i) {
        t->feedback[i].feedbacks = calloc(DEFAULTFeedbackSize, sizeof(IMFeedback));
        assert(t->feedback[i].feedbacks);
    }
    return t;
}

static void free_full_cache(IMText *t, int length)
{
    for (int i = 0; i < length; ++i) free(t->feedback[i].feedbacks);
    free(t->feedback);
    free(t->text.utf_chars);
    free(t);
}

int main(void)
{
    static UTFCHAR chars[513];
    static IMFeedbackList feedback[513];
    static IMFeedback decorations[513];
    const int sizes[] = {511, 512, 513};
    methods = (iml_methods_t){0};
    methods.iml_new = fake_new;
    iface = (iml_if_t){0};
    iface.m = &methods;
    for (size_t k = 0; k < sizeof sizes / sizeof sizes[0]; ++k) {
        int size = sizes[k];
        iml_session_t s = {0};
        s.If = &iface;
        s.PreEditTextInfo.text = make_cache(DEFAULTPreEditTextBufferSize);
        s.PreEditTextBufferSize = DEFAULTPreEditTextBufferSize;
        s.PreEditAttrBufferSize = DEFAULTPreEditAttrBufferSize;
        for (int i = 0; i < size; ++i) {
            chars[i] = (UTFCHAR)('a' + (i % 26));
            decorations[i] = (IMFeedback){IM_DECORATION_FEEDBACK, IMUnderline};
            feedback[i] = (IMFeedbackList){1, &decorations[i]};
        }
        IMText current = {0};
        current.encoding = UTF16_CODESET;
        current.char_length = size;
        current.text.utf_chars = chars;
        current.feedback = feedback;
        iml_inst *inst = iml_make_preedit_draw_with_caret_inst(&s, &current, size);
        assert(inst && inst->opcode == IMM_PREEDIT_DRAW);
        /* The real IIIMF releases these slot allocations via iml_delete;
           the fake iml_new uses malloc, so free the payload here. */
        IMPreeditDrawCallbackStruct *cb = (IMPreeditDrawCallbackStruct *)&inst->operand;
        if (cb->text) {
            /* utf_chars and feedback point into the caller-owned arrays. */
            free(cb->text);
        }
        free(inst);
        int expected = size + 1 > DEFAULTPreEditTextBufferSize ?
            size + 1 : DEFAULTPreEditTextBufferSize;
        assert(s.PreEditTextBufferSize == expected);
        assert(s.PreEditTextInfo.text->char_length == size);
        free_full_cache(s.PreEditTextInfo.text, s.PreEditTextBufferSize);
    }
    return 0;
}
