#include "../../src/detail/detail_message.h"
#include <QCoreApplication>
#include <cassert>

using namespace atok::detail;

static bool accepts(const char *id)
{
    DetailMessage parsed;
    const QJsonObject identity{{"session", 1}, {"contextGeneration", 1},
        {"compositionGeneration", 1}, {"ordinal", 0}, {"dictionaryId", "span-only:0"}};
    const QJsonObject message{{"version", 1}, {"action", "audio-chunk"},
        {"identity", identity}, {"dictionaryId", id}};
    return parseDetailMessage(message, parsed) &&
           parsed.action == MessageAction::AudioChunk &&
           parsed.outerDictionaryId == QString::fromUtf8(id);
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    for (const char *id : {"electronic:0", "electronic:9", "span-only:0", "span-only:9"})
        assert(accepts(id));
    for (const char *id : {"electronic:10", "span-only:10", "span-only:", "span-only:x",
                           "electronic:-1", "electronic:01"})
        assert(!accepts(id));
    return 0;
}
