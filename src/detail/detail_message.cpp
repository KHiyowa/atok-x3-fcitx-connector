#include "detail_message.h"

#include "../ipc/detail_limits.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>

namespace atok::detail {

bool integerField(const QJsonObject &object, const char *name, double maximum, double &out)
{
    const auto value = object.value(QLatin1String(name));
    if (!value.isDouble()) return false;
    out = value.toDouble();
    return std::isfinite(out) && out >= 0 && out <= maximum && std::floor(out) == out;
}

bool boundedString(const QJsonValue &value, std::size_t maxBytes, std::size_t maxUnits, QString &out)
{
    if (!value.isString()) return false;
    out = value.toString();
    return static_cast<std::size_t>(out.toUtf8().size()) <= maxBytes &&
           static_cast<std::size_t>(out.size()) <= maxUnits;
}

bool strictBase64(const QString &input, std::vector<unsigned char> &out)
{
    const auto bytes = input.toLatin1();
    if (bytes.size() % 4 || bytes.size() > 262144) return false;
    auto value = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    out.clear();
    out.reserve(static_cast<std::size_t>(bytes.size() / 4) * 3);
    for (qsizetype i = 0; i < bytes.size(); i += 4) {
        const bool last = i + 4 == bytes.size();
        int a = value(bytes[i]), b = value(bytes[i + 1]);
        int c = bytes[i + 2] == '=' ? -2 : value(bytes[i + 2]);
        int d = bytes[i + 3] == '=' ? -2 : value(bytes[i + 3]);
        if (a < 0 || b < 0 || c == -1 || d == -1 || (!last && (c == -2 || d == -2)) ||
            (c == -2 && d != -2)) return false;
        if (c == -2 && (b & 15)) return false;
        if (d == -2 && c >= 0 && (c & 3)) return false;
        out.push_back(static_cast<unsigned char>((a << 2) | (b >> 4)));
        if (c >= 0) out.push_back(static_cast<unsigned char>((b << 4) | (c >> 2)));
        if (d >= 0) out.push_back(static_cast<unsigned char>((c << 6) | d));
    }
    return true;
}

bool parseResources(const QJsonValue &value, std::vector<MarkupResource> &out)
{
    if (value.isUndefined()) { out.clear(); return true; }
    if (!value.isArray()) return false;
    const auto array = value.toArray();
    if (array.size() > 65536) return false;
    out.clear();
    out.reserve(static_cast<std::size_t>(array.size()));
    std::size_t aggregate = 0;
    for (const auto &entry : array) {
        if (!entry.isObject()) return false;
        const auto object = entry.toObject();
        double type = 0, key = 0, format = 0;
        if (!integerField(object, "type", std::numeric_limits<std::uint32_t>::max(), type) ||
            !integerField(object, "key", std::numeric_limits<std::uint32_t>::max(), key) ||
            !integerField(object, "format", std::numeric_limits<std::uint32_t>::max(), format)) return false;
        QString text, data;
        if (!boundedString(object.value("text"), 4096, 4096, text) ||
            !boundedString(object.value("data"), 262144, 262144, data)) return false;
        MarkupResource resource{static_cast<std::uint32_t>(type), static_cast<std::uint32_t>(key),
                               static_cast<std::uint32_t>(format), text.toUtf8().toStdString(), {}};
        if (resource.type == 1 && (resource.key > 255 || resource.format != 0 || !data.isEmpty())) return false;
        if (resource.type == 2 && (resource.key < 1 || resource.key > 3 || resource.format != 0 || !data.isEmpty())) return false;
        if (resource.type == 4 && (resource.key != 0 || resource.format != 0 || !data.isEmpty())) return false;
        if (resource.type == 3) {
            if (!text.isEmpty()) return false;
            if (resource.format == 0) {
                if (!data.isEmpty()) return false;
            } else if (!strictBase64(data, resource.data)) return false;
        } else if (resource.type != 1 && resource.type != 2 && resource.type != 4) {
            if (!strictBase64(data, resource.data)) return false;
        }
        aggregate += resource.data.size();
        if (aggregate > 262144) return false;
        out.push_back(std::move(resource));
    }
    return true;
}

namespace {

bool validTargetKind(const QString &kind)
{
    return kind == QStringLiteral("candidate") || kind == QStringLiteral("span") ||
           kind == QStringLiteral("explain");
}

bool parseIdentity(const QJsonObject &value, MessageIdentity &identity)
{
    double session = 0, context = 0, generation = 0, ordinal = 0;
    if (!integerField(value, "session", std::numeric_limits<std::uint32_t>::max(), session) ||
        !integerField(value, "contextGeneration", maxJsonInteger, context) ||
        !integerField(value, "compositionGeneration", maxJsonInteger, generation) ||
        !integerField(value, "ordinal", std::numeric_limits<std::uint32_t>::max(), ordinal)) return false;
    identity.session = static_cast<std::uint32_t>(session);
    identity.contextGeneration = context;
    identity.compositionGeneration = generation;
    identity.ordinal = static_cast<std::uint32_t>(ordinal);
    if (!boundedString(value.value("dictionaryId"), 256, 256, identity.dictionaryId)) return false;
    if (value.contains("targetKind")) {
        if (!value.value("targetKind").isString()) return false;
        identity.targetKind = value.value("targetKind").toString();
        if (!validTargetKind(identity.targetKind)) return false;
    }
    return true;
}

bool parseEntry(const QJsonValue &value, const QString &messageFormat, const QString &identityDictionary,
                std::vector<QString> &seenIds, ParsedDictionary &out, bool &identityDictionaryFound)
{
    if (!value.isObject()) return false;
    const auto object = value.toObject();
    out = {};
    out.format = messageFormat == QStringLiteral("explain")
        ? (object.value("id").toString() == QStringLiteral("explain")
               ? QStringLiteral("explain") : QStringLiteral("plain"))
        : messageFormat;
    if (object.contains("format") &&
        (!object.value("format").isString() ||
         ((out.format = object.value("format").toString()) != QStringLiteral("plain") &&
          out.format != QStringLiteral("atok") && out.format != QStringLiteral("explain")))) return false;
    if (!boundedString(object.value("id"), 256, 256, out.id) || out.id.isEmpty() ||
        !boundedString(object.value("name"), 1024, 256, out.name) || out.name.isEmpty() ||
        !boundedString(object.value("body"), 262144, 262144, out.body)) return false;
    if (out.format == QStringLiteral("explain") &&
        (out.id != QStringLiteral("explain") || object.contains("resources") ||
         object.contains("sections"))) return false;
    if (seenIds.end() != std::find(seenIds.begin(), seenIds.end(), out.id)) return false;
    seenIds.push_back(out.id);
    if (out.id == identityDictionary) identityDictionaryFound = true;

    if (!parseResources(object.value("resources"), out.resources)) return false;
    if (object.contains("sections")) {
        if (out.id != QStringLiteral("homonym") || out.format != QStringLiteral("plain") ||
            !object.value("sections").isArray()) return false;
        const auto sections = object.value("sections").toArray();
        if (sections.isEmpty() || sections.size() > ATOK_HOMONYM_MAX) return false;
        std::size_t aggregateBytes = 0;
        out.hasSections = true;
        out.sections.reserve(static_cast<std::size_t>(sections.size()));
        for (const auto &sectionValue : sections) {
            if (!sectionValue.isObject()) return false;
            const auto section = sectionValue.toObject();
            ParsedSection parsed;
            if (!boundedString(section.value("heading"), 4096, 1024, parsed.heading) ||
                parsed.heading.isEmpty() ||
                !boundedString(section.value("body"), 131072, 32768, parsed.body) ||
                parsed.body.isEmpty()) return false;
            aggregateBytes += static_cast<std::size_t>(parsed.heading.toUtf8().size()) +
                static_cast<std::size_t>(parsed.body.toUtf8().size());
            if (aggregateBytes > 262144) return false;
            out.sections.push_back(std::move(parsed));
        }
    }
    if (out.format == QStringLiteral("explain")) {
        if (!object.value("lines").isArray()) return false;
        const auto lines = object.value("lines").toArray();
        if (lines.isEmpty() || lines.size() > 16) return false;
        std::size_t aggregate = 0;
        out.hasLines = true;
        out.lines.reserve(static_cast<std::size_t>(lines.size()));
        for (const auto &lineValue : lines) {
            if (!lineValue.isObject()) return false;
            const auto line = lineValue.toObject();
            double lineType = 0;
            ParsedLine parsed;
            if (!integerField(line, "type", UINT32_MAX, lineType) ||
                (lineType != 0 && lineType != 2 && lineType != 3 && lineType != 4) ||
                !boundedString(line.value("text"), 32768, 4096, parsed.text) || parsed.text.isEmpty() ||
                !boundedString(line.value("spans"), 32768, 4096, parsed.spans) ||
                parsed.spans.size() != parsed.text.size()) return false;
            parsed.type = static_cast<int>(lineType);
            aggregate += static_cast<std::size_t>(parsed.text.toUtf8().size() +
                                                  parsed.spans.toUtf8().size());
            if (aggregate > 262144) return false;
            for (qsizetype unit = 0; unit < parsed.spans.size(); ++unit) {
                const auto flag = parsed.spans[unit];
                if (flag != QLatin1Char('0') && flag != QLatin1Char('1')) return false;
                if (parsed.text[unit].isHighSurrogate() &&
                    (unit + 1 >= parsed.text.size() || !parsed.text[unit + 1].isLowSurrogate())) return false;
                if (parsed.text[unit].isHighSurrogate() &&
                    parsed.spans[unit + 1] != parsed.spans[unit]) return false;
                if (parsed.text[unit].isLowSurrogate() &&
                    (unit == 0 || !parsed.text[unit - 1].isHighSurrogate())) return false;
            }
            out.lines.push_back(std::move(parsed));
        }
    }
    return true;
}

bool parseDisplay(const QJsonObject &message, DetailMessage &out)
{
    const bool currentSpan = out.identity.targetKind == QStringLiteral("span");
    const bool explainPane = out.identity.targetKind == QStringLiteral("explain");
    out.scoped = message.contains("scope");
    if (out.scoped) {
        if (!message.value("scope").isString()) return false;
        out.scope = message.value("scope").toString();
        if ((out.scope != QStringLiteral("detail") && out.scope != QStringLiteral("explain")) ||
            (out.scope == QStringLiteral("explain")) != explainPane) return false;
    }
    if (out.identity.session == 0 ||
        (!currentSpan && !explainPane && out.identity.ordinal == 0) ||
        ((currentSpan || explainPane) && out.identity.ordinal != 0) ||
        out.identity.dictionaryId.isEmpty()) return false;
    if (!message.value("token").isString()) return false;
    out.token = message.value("token").toString();
    if (out.token.isEmpty()) return false;
    if (message.contains("insertCapability")) {
        const auto capability=message.value("insertCapability");
        if (!capability.isDouble() || capability.toDouble()!=1.0) return false;
        out.insertCapability=true;
    }
    if(message.contains("applyAck") || message.contains("pageToken") || message.contains("revision")) {
        double revision=0;
        if(!currentSpan || !message.value("applyAck").isBool() ||
           !message.value("applyAck").toBool() ||
           !boundedString(message.value("pageToken"),1024,1024,out.pageToken) ||
           out.pageToken.isEmpty() || !integerField(message,"revision",maxJsonInteger,revision) ||
           !revision) return false;
        out.pageRevision=revision;
        out.applyAck=true;
    }
    if (!message.value("format").isString()) return false;
    out.format = message.value("format").toString();
    if (out.format != QStringLiteral("plain") && out.format != QStringLiteral("atok") &&
        out.format != QStringLiteral("explain")) return false;
    if (explainPane && (out.identity.ordinal != 0 ||
                        out.identity.dictionaryId != QStringLiteral("explain") ||
                        out.format != QStringLiteral("explain"))) return false;
    if (!explainPane && out.format == QStringLiteral("explain")) return false;
    if (!boundedString(message.value("kind"), 1024, 256, out.kind) ||
        !boundedString(message.value("heading"), 4096, 1024, out.heading)) return false;
    if (!message.value("dictionaries").isArray()) return false;
    const auto dictionaries = message.value("dictionaries").toArray();
    if (dictionaries.isEmpty() || dictionaries.size() > 11) return false;

    std::vector<QString> seenIds;
    out.dictionaries.reserve(static_cast<std::size_t>(dictionaries.size()));
    for (const auto &entry : dictionaries) {
        ParsedDictionary parsed;
        if (!parseEntry(entry, out.format, out.identity.dictionaryId, seenIds, parsed,
                        out.identityDictionaryFound)) return false;
        out.dictionaries.push_back(std::move(parsed));
    }
    return out.identityDictionaryFound;
}

} // namespace

bool parseDetailMessage(const QJsonObject &message, DetailMessage &out)
{
    out = {};
    if (!message.value("action").isString()) return false;
    const auto action = message.value("action").toString();
    if (!message.value("version").isDouble() || message.value("version").toDouble() != 1.0) return false;
    if (!message.value("identity").isObject()) return false;
    if (!parseIdentity(message.value("identity").toObject(), out.identity)) return false;

    if (action == QStringLiteral("hide")) {
        out.action = MessageAction::Hide;
        if (out.identity.ordinal != 0) return false;
        if (message.contains("scope")) {
            if (!message.value("scope").isString()) return false;
            out.scoped = true;
            out.scope = message.value("scope").toString();
            if (out.scope != QStringLiteral("detail") && out.scope != QStringLiteral("explain")) return false;
        }
        return true;
    }
    if (action == QStringLiteral("stop-audio")) {
        out.action = MessageAction::StopAudio;
        return true;
    }
    if (action == QStringLiteral("audio-chunk")) {
        out.action = MessageAction::AudioChunk;
        if (!boundedString(message.value("dictionaryId"), 256, 256, out.outerDictionaryId) ||
             !QRegularExpression(QStringLiteral("^(electronic:[0-9]|span-only:[0-9])$"))
                 .match(out.outerDictionaryId).hasMatch()) return false;
        return true;
    }
    if (action == QStringLiteral("next")) {
        out.action = MessageAction::Next;
        return true;
    }
    if (action == QStringLiteral("select")) {
        out.action = MessageAction::Select;
        if (!message.value("scope").isString()) return false;
        out.scoped = true;
        out.scope = message.value("scope").toString();
        if (out.scope != QStringLiteral("detail") && out.scope != QStringLiteral("explain")) return false;
        if (message.contains("family")) {
            const auto value = message.value("family");
            if (!value.isDouble() || (value.toDouble() != 1.0 && value.toDouble() != 2.0)) return false;
            out.family = static_cast<int>(value.toDouble());
        }
        if (message.contains("targetDictionaryId") &&
            !boundedString(message.value("targetDictionaryId"), 256, 256, out.targetDictionaryId)) return false;
        return true;
    }
    if (action == QStringLiteral("navigation")) {
        out.action = MessageAction::Navigation;
        return true;
    }
    if (action != QStringLiteral("display")) return false;
    out.action = MessageAction::Display;
    if (message.contains("forceSelectIdentity")) {
        if (!message.value("forceSelectIdentity").isBool()) return false;
        out.forceSelectIdentity = message.value("forceSelectIdentity").toBool();
    }
    return parseDisplay(message, out);
}

} // namespace atok::detail
