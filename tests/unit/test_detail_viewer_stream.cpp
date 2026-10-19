#define main detail_viewer_program_main
#include "../../src/detail/viewer.cpp"
#undef main
#include <cassert>

static QByteArray frame(const QByteArray &payload) {
    const auto n=static_cast<std::uint32_t>(payload.size());
    QByteArray out; out.append(char(n>>24)); out.append(char(n>>16)); out.append(char(n>>8)); out.append(char(n)); out+=payload; return out;
}
int main() {
    int count=0;
    FrameReader reader([&](const QJsonObject &o){++count;return o.value("ok").toBool();});
    const auto one=frame("{\"ok\":true}");
    const auto two=frame("{\"ok\":true}");
    assert(reader.feed(one.left(2))); assert(reader.feed(one.mid(2)+two)); assert(count==2);
    assert(reader.finish() && !reader.failed()); // complete-frame EOF exits successfully

    FrameReader oversized([](const QJsonObject &){return true;});
    QByteArray tooLarge; tooLarge.append(char(0)); tooLarge.append(char(4)); tooLarge.append(char(0)); tooLarge.append(char(1));
    assert(!oversized.feed(tooLarge) && oversized.failed());

    FrameReader malformed([](const QJsonObject &){return true;});
    auto badUtf8=frame(QByteArray("{\"x\":\"\xff\"}",9));
    assert(!malformed.feed(badUtf8) && malformed.failed());
    assert(!malformed.feed(one)); // terminal error: no attempt to resynchronize

    FrameReader partial([](const QJsonObject &){return true;});
    assert(partial.feed(one.left(one.size()-1)));
    assert(!partial.finish() && partial.failed()); // partial-frame EOF is failure
    return 0;
}
