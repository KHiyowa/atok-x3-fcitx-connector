#include "protocol.h"
#include <cassert>
#include <stdexcept>

using namespace atok;

static void text(Bytes &b, std::initializer_list<uint16_t> s)
{
    put(b, s.size());
    for (auto c : s) { b.push_back(c >> 8); b.push_back(c); }
}
static Bytes frame(Bytes payload)
{
    auto b = integers({uint32_t(16 + payload.size()), 3, 107, 42, 7});
    b.insert(b.end(), payload.begin(), payload.end());
    return b;
}
static bool rejects(const Bytes &b)
{
    try { (void)decode(b); return false; }
    catch (const std::exception &) { return true; }
}
int main()
{
    // Optional read-only request 17, response 107; ordinary v3 snapshots stay unchanged.
    auto request = encode({GetDetail, 7, integers({1})}, 42);
    assert(u32(request.data()+8) == 17);
    auto payload = integers({1, 1, 3}); // schema, kind=homonym, selected ordinal
    text(payload, {0x5bfe, 0x8c61}); // synthetic title
    text(payload, {}); // no dictionary ID for homonyms
    text(payload, {'<', 'x', '>', '\n', 0x6587}); // plain text, NOT HTML
    auto r = decode(frame(payload));
    assert(r.type == DetailReply && r.request == 42 && r.session == 7);
    assert(r.detail.kind == 1 && r.detail.ordinal == 3);
    assert(r.detail.title.utf8 == "対象");
    assert(r.detail.dictionaryId.utf8.empty());
    assert(r.detail.body.utf8 == "<x>\n文");
    auto empty = integers({1, 0, 0});
    text(empty, {}); text(empty, {}); text(empty, {});
    assert(decode(frame(empty)).detail.kind == 0);
    auto bad = payload; bad[3] = 2; assert(rejects(frame(bad))); // unsupported schema
    bad = payload; bad[7] = 3; assert(rejects(frame(bad))); // unknown kind
    bad = payload; bad[11] = 0; assert(rejects(frame(bad))); // shown data needs an ordinal
    bad = payload; bad.push_back(0); assert(rejects(frame(bad)));
    bad = empty; bad[11] = 1; assert(rejects(frame(bad))); // none must not carry stale identity
    bad = integers({1, 1, 1, 1}); bad.push_back(0xd8); bad.push_back(0);
    text(bad, {}); text(bad, {}); assert(rejects(frame(bad)));
    assert(rejects(frame(integers({1, 1, 1, 32769}))));
    // Fixed narrow ensure request 18: schema 1 + expected selected ordinal.
    auto ensure = encode({EnsureDetail, 7, integers({1, 3})}, 43);
    assert(ensure.size()==28 && u32(ensure.data()+8)==18 && u32(ensure.data()+24)==3);
    auto ensureRejects=[&](uint32_t session, Bytes payload) {
        try { (void)encode({EnsureDetail, session, payload}, 43); return false; }
        catch (const std::exception &) { return true; }
    };
    assert(ensureRejects(7, integers({1})));
    assert(ensureRejects(7, integers({1, 0})));
    assert(ensureRejects(7, integers({1, 65536})));
    assert(ensureRejects(7, integers({2, 1})));
    assert(ensureRejects(0, integers({1, 1})));
    return 0;
}
