// Pure placement policy and receiver-side geometry lease.
//
// This header is deliberately free of D-Bus and GUI dependencies so it can be
// exercised without a compositor. Coordinates are logical desktop coordinates;
// callers subtract the output origin themselves before applying layer margins.
#pragma once

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace atok::detail {

namespace placement_detail {
constexpr double kMaxCoordinate = 10000000.0;
constexpr qint64 kLeaseMs = 1500;
constexpr int kMaxPayloadBytes = 1024;

inline bool finiteBounded(double value)
{
    return std::isfinite(value) && std::fabs(value) <= kMaxCoordinate;
}

inline bool positiveBounded(double value)
{
    return std::isfinite(value) && value > 0.0 && value <= kMaxCoordinate;
}

inline bool validRect(const QRectF &rect)
{
    return finiteBounded(rect.x()) && finiteBounded(rect.y()) &&
           positiveBounded(rect.width()) && positiveBounded(rect.height());
}

inline bool numberField(const QJsonObject &object, const char *name, double &out)
{
    const auto value=object.value(QLatin1String(name));
    if (!value.isDouble()) return false;
    out=value.toDouble();
    return std::isfinite(out);
}
} // namespace placement_detail

// Return the top-left corner for a viewer placed beside `candidate` inside the
// usable area `bounds`. The right side is preferred; the left side is used only
// when the right side does not fit. If neither side fits, or any input is not a
// bounded positive rectangle, the caller must keep its fixed placement instead
// of overlapping the candidate.
inline std::optional<QPointF> adjacentPlacement(const QRectF &candidate,
                                                const QRectF &bounds,
                                                const QSizeF &viewer,
                                                qreal gap=8)
{
    using namespace placement_detail;
    if (!validRect(candidate) || !validRect(bounds)) return std::nullopt;
    if (!positiveBounded(viewer.width()) || !positiveBounded(viewer.height())) return std::nullopt;
    if (!std::isfinite(gap) || gap < 0.0 || gap > kMaxCoordinate) return std::nullopt;
    // The candidate must be completely inside the same logical work area.
    if (candidate.left() < bounds.left() || candidate.top() < bounds.top() ||
        candidate.right() > bounds.right() || candidate.bottom() > bounds.bottom())
        return std::nullopt;

    const double top=std::ceil(bounds.top());
    const double bottom=std::floor(bounds.bottom()-viewer.height());
    if (top > bottom) return std::nullopt;
    const double y=std::clamp(std::ceil(candidate.top()), top, bottom);

    const double rightX=std::ceil(candidate.right()+gap);
    if (rightX >= bounds.left() && rightX+viewer.width() <= bounds.right())
        return QPointF(rightX, y);
    const double leftX=std::floor(candidate.left()-gap-viewer.width());
    if (leftX >= bounds.left() && leftX+viewer.width() <= bounds.right())
        return QPointF(leftX, y);
    return std::nullopt;
}

// Receiver-owned freshness state. The sender never supplies a timestamp: the
// monotonic receiver clock decides whether a value is still usable. A failed
// parse clears any previous lease so malformed traffic cannot pin a placement.
class GeometryLease {
public:
    bool update(const QByteArray &json, qint64 nowMs)
    {
        using namespace placement_detail;
        if (json.size() > kMaxPayloadBytes) return fail();
        QJsonParseError error{};
        const auto document=QJsonDocument::fromJson(json, &error);
        if (error.error != QJsonParseError::NoError || !document.isObject()) return fail();
        const auto object=document.object();

        const auto version=object.value(QLatin1String("version"));
        if (!version.isDouble() || version.toDouble() != 1.0) return fail();
        const auto active=object.value(QLatin1String("active"));
        if (!active.isBool()) return fail();

        if (!active.toBool()) {
            if (object.size() != 2) return fail();
            clear();
            return true;
        }

        // Exactly the documented keys are accepted. Unknown keys may carry
        // content and are therefore rejected together with the whole update.
        if (object.size() != 7) return fail();
        double windowId=0, x=0, y=0, width=0, height=0;
        if (!numberField(object, "windowId", windowId) ||
            !numberField(object, "x", x) || !numberField(object, "y", y) ||
            !numberField(object, "width", width) || !numberField(object, "height", height))
            return fail();
        if (windowId < 1.0 || windowId > 4294967295.0 || std::floor(windowId) != windowId)
            return fail();
        if (!finiteBounded(x) || !finiteBounded(y) ||
            !positiveBounded(width) || !positiveBounded(height))
            return fail();
        if (nowMs < 0 || (has_ && nowMs < stamp_)) return fail();

        rect_=QRectF(x, y, width, height);
        id_=static_cast<std::uint32_t>(windowId);
        stamp_=nowMs;
        has_=true;
        return true;
    }

    std::optional<QRectF> geometry(qint64 nowMs) const
    {
        if (!fresh(nowMs)) return std::nullopt;
        return rect_;
    }

    // The sender's windowId is only an anonymous per-run correlation number,
    // never a KWin internal id. It is exposed with exactly the same freshness
    // as geometry, so a viewer cannot log a stale id beside a new rectangle.
    std::optional<std::uint32_t> windowId(qint64 nowMs) const
    {
        if (!fresh(nowMs)) return std::nullopt;
        return id_;
    }

    bool active(qint64 nowMs) const { return geometry(nowMs).has_value(); }

    void clear()
    {
        rect_=QRectF();
        id_=0;
        stamp_=0;
        has_=false;
    }

private:
    bool fresh(qint64 nowMs) const
    {
        if (!has_ || nowMs < stamp_) return false;
        return nowMs-stamp_ < placement_detail::kLeaseMs;
    }

    bool fail()
    {
        clear();
        return false;
    }

    QRectF rect_;
    std::uint32_t id_=0;
    qint64 stamp_=0;
    bool has_=false;
};

} // namespace atok::detail
