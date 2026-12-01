/* Regression test: host-owned IMText caches must be released by host_destroy. */
#include "le_host.c"
#include <assert.h>
#include <string.h>

iml_methods_t _iml_methods;
iml_methods_wrapper_t _iml_methods_wrapper;
void *host_file_function(const char *name) { (void)name; return NULL; }
int host_readonly_begin(uint32_t command) { (void)command; return 0; }
int host_readonly_end(void) { return 0; }

static Bool fake_create(iml_session le, IMArgList args, int count)
{ (void)le; (void)args; (void)count; return True; }
static Bool fake_destroy(iml_session le) { (void)le; return True; }
static void *fake_delete(iml_session le) { (void)le; return NULL; }
static void *fake_delete2(iml_session le) { (void)le; return NULL; }

int main(void)
{
    if_methods_t fake_methods = {0};
    fake_methods.if_CreateSC = fake_create;
    fake_methods.if_DestroySC = fake_destroy;
    methods = &fake_methods;
    callbacks.iml_delete = fake_delete;
    callbacks.iml_delete2 = fake_delete2;
    memset(sessions, 0, sizeof(sessions));

    const int boundary_sizes[] = {511, 512, 513};
    for (size_t i = 0; i < sizeof(boundary_sizes) / sizeof(boundary_sizes[0]); ++i) {
        IMText *cache = new_cache(boundary_sizes[i]);
        assert(cache && cache->feedback);
        free_cache(cache, boundary_sizes[i]);
    }
    for (uint32_t i = 1; i <= 64; ++i) {
        assert(host_create(i) == 0);
        host_session *s = host_find(i);
        assert(s && s->le.status_cache.text && s->le.PreEditTextInfo.text);
        assert(s->le.status_cache.text->feedback);
        assert(s->le.PreEditTextInfo.text->feedback);
        assert(host_destroy(i) == 0);
        assert(host_find(i) == NULL);
    }
    return 0;
}
