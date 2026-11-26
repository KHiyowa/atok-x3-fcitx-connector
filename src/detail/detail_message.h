#pragma once

#include "detail_model.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QJsonValue>

#include <cstdint>
#include <vector>

namespace atok::detail {

// Bounded JSON helpers shared by the detail protocol parser and the viewer
// state machine (audio chunks and navigation replies).
constexpr double maxJsonInteger = 9007199254740991.0; // 2^53-1: exact IEEE-754 JSON integer range.
bool integerField(const QJsonObject &object, const char *name, double maximum, double &out);
bool boundedString(const QJsonValue &value, std::size_t maxBytes, std::size_t maxUnits, QString &out);
bool strictBase64(const QString &input, std::vector<unsigned char> &out);
bool parseResources(const QJsonValue &value, std::vector<MarkupResource> &out);

enum class MessageAction {
    Hide,
    StopAudio,
    AudioChunk,
    Next,
    Select,
    Navigation,
    Display
};

struct MessageIdentity {
    std::uint32_t session = 0;
    double contextGeneration = 0;
    double compositionGeneration = 0;
    std::uint32_t ordinal = 0;
    QString dictionaryId;
    QString targetKind = QStringLiteral("candidate");
};

struct ParsedSection {
    QString heading;
    QString body;
};

struct ParsedLine {
    int type = 0;
    QString text;
    QString spans;
};

// One validated `dictionaries` entry. JSON shape, sizes, resource records and
// explain line runs are checked here; HTML generation is left to the viewer's
// prepare phase so the parser never depends on a widget or the current view.
struct ParsedDictionary {
    QString id;
    QString name;
    QString body;
    QString format; // "plain", "atok" or "explain"
    std::vector<MarkupResource> resources;
    bool hasSections = false;
    std::vector<ParsedSection> sections;
    bool hasLines = false;
    std::vector<ParsedLine> lines;
};

// Result of structural validation. Everything needed by the display prepare
// phase is a value; no pointer into the received QJsonObject is retained.
struct DetailMessage {
    MessageAction action = MessageAction::Display;
    MessageIdentity identity;
    bool scoped = false;
    QString scope;

    // display
    QString token;
    QString pageToken;
    double pageRevision = 0;
    bool applyAck = false;
    bool forceSelectIdentity = false;
    bool insertCapability = false;
    QString format;
    QString kind;
    QString heading;
    std::vector<ParsedDictionary> dictionaries;
    bool identityDictionaryFound = false;

    // select
    int family = 0;
    QString targetDictionaryId;

    // audio-chunk
    QString outerDictionaryId;
};

// Validate the common envelope and the action-specific JSON. Returns false on
// any malformed or over-limit input; the caller then rejects the whole frame.
bool parseDetailMessage(const QJsonObject &message, DetailMessage &out);

}
