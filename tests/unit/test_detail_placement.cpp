// Pure logical-coordinate policy and receiver-side freshness contract.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "placement_policy.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <cassert>
#include <cmath>
#include <limits>

using atok::detail::adjacentPlacement;
using atok::detail::GeometryLease;

int main() {
    const QRectF screen(0,0,1280,720);
    auto right=adjacentPlacement(QRectF(100,200,80,270),screen,QSizeF(560,420));
    assert(right && *right==QPointF(188,200));
    auto left=adjacentPlacement(QRectF(1000,500,80,200),screen,QSizeF(560,420));
    assert(left && *left==QPointF(432,300));
    // Insets (panels), negative logical output origins and fractional edges.
    auto negative=adjacentPlacement(QRectF(-1150.5,50.5,80.25,100),
                                    QRectF(-1280,30,1280,690),QSizeF(560,420));
    assert(negative && *negative==QPointF(-1062,51));
    assert(!adjacentPlacement(QRectF(500,50,400,200),screen,QSizeF(560,420)));
    assert(!adjacentPlacement(QRectF(0,0,0,10),screen,QSizeF(100,100)));
    assert(!adjacentPlacement(QRectF(-1,20,80,200),screen,QSizeF(100,100)));
    assert(!adjacentPlacement(QRectF(100,20,80,200),screen,QSizeF(2000,420)));
    assert(!adjacentPlacement(QRectF(100,20,80,200),screen,QSizeF(100,800)));
    assert(!adjacentPlacement(QRectF(std::numeric_limits<double>::quiet_NaN(),20,80,200),screen,QSizeF(100,100)));
    assert(!adjacentPlacement(QRectF(100,20,80,200),screen,QSizeF(100,100),-1));
    for (int x=0;x<1280;x+=37) for (int y=0;y<720;y+=53) {
        const QRectF candidate(x+0.25,y+0.75,80.5,120.25);
        const auto point=adjacentPlacement(candidate,screen,QSizeF(560,420));
        if (!point) continue;
        const QRectF placed(*point,QSizeF(560,420));
        assert(screen.contains(placed));
        assert(!placed.intersects(candidate));
        assert(placed.left()>=candidate.right()+8 || placed.right()<=candidate.left()-8);
        assert(std::floor(point->x())==point->x() && std::floor(point->y())==point->y());
    }

    GeometryLease lease;
    const QByteArray good=R"({"version":1,"active":true,"windowId":2,"x":100,"y":200,"width":80,"height":270})";
    assert(!lease.geometry(0));
    assert(!lease.windowId(0));
    assert(lease.update(good,100));
    assert(lease.geometry(100)==std::optional<QRectF>(QRectF(100,200,80,270)));
    assert(lease.windowId(100)==std::optional<std::uint32_t>(2));
    assert(lease.geometry(1599));
    assert(!lease.geometry(1600)); // Exactly 1500 ms expires; no sender timestamps.
    assert(!lease.windowId(1600));
    assert(!lease.geometry(99)); // A receiver clock rollback must not revive data.
    assert(lease.update(good,2000));
    assert(lease.update(R"({"version":1,"active":false})",2100));
    assert(!lease.geometry(2100));
    assert(!lease.windowId(2100));
    for (const auto &bad : {
             QByteArray("{}"), QByteArray("not-json"), QByteArray(1025,'x'),
             QByteArray(R"({"version":2,"active":false})"),
             QByteArray(R"({"version":1,"active":false,"body":"private"})"),
             QByteArray(R"({"version":1,"active":true,"windowId":0,"x":1,"y":2,"width":3,"height":4})"),
             QByteArray(R"({"version":1,"active":true,"windowId":1,"x":1,"y":2,"width":0,"height":4})"),
             QByteArray(R"({"version":1,"active":true,"windowId":1,"x":"text","y":2,"width":3,"height":4})"),
             QByteArray(R"({"version":1,"active":true,"windowId":1,"x":1e100,"y":2,"width":3,"height":4})"),
             QByteArray(R"({"version":1,"active":true,"windowId":1,"x":1,"y":2,"width":3,"height":4,"body":"private"})")}) {
        assert(lease.update(good,3000));
        assert(!lease.update(bad,3001));
        assert(!lease.geometry(3001));
    }
    assert(lease.update(good,4000));
    lease.clear();
    assert(!lease.geometry(4000));
    assert(!lease.windowId(4000));
}
