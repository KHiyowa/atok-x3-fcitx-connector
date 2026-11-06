#include "kwin_placement_controller.h"
#include <cassert>
#include <cstring>

using namespace atok::detail;

int main() {
    const std::vector<PlacementScreen> one{{QRectF(0,0,1280,720), QPointF(0,0)}};
    const QSizeF size(560,420);
    PlacementSnapshot snapshot{QRectF(100,200,80,270), 2u, 5};
    auto result=decidePlacement(snapshot,false,0,one,size);
    assert(result.placed && result.local==QPointF(188,200));
    assert(std::strcmp(result.reason,"lease")==0 && result.windowId==2u);

    // The first-map boundary is strict: equal revision is still old.
    result=decidePlacement(snapshot,true,5,one,size);
    assert(!result.placed && result.local==QPointF(12,12));
    assert(std::strcmp(result.reason,"no-lease")==0 && result.windowId==0);
    assert(!decidePlacement(snapshot,true,6,one,size).placed);
    // An accepted heartbeat counts even when geometry is identical.
    assert(decidePlacement(snapshot,true,4,one,size).placed);

    const std::vector<PlacementScreen> two{
        {QRectF(0,0,1280,720), QPointF(0,0)},
        {QRectF(1280,0,1280,720), QPointF(1280,0)}};
    result=decidePlacement(snapshot,false,0,two,size);
    assert(!result.placed && std::strcmp(result.reason,"multiple-screens")==0);
    result=decidePlacement(snapshot,false,0,{},size);
    assert(!result.placed && std::strcmp(result.reason,"multiple-screens")==0);

    PlacementSnapshot wide{QRectF(500,50,400,200), 2u, 1};
    result=decidePlacement(wide,false,0,one,size);
    assert(!result.placed && std::strcmp(result.reason,"no-fit")==0);

    PlacementSnapshot fractional{QRectF(-1150.5,50.5,80.25,100), 2u, 1};
    const std::vector<PlacementScreen> negative{
        {QRectF(-1280,30,1280,690), QPointF(-1280,0)}};
    result=decidePlacement(fractional,false,0,negative,size);
    assert(result.placed && result.local==QPointF(218,51));
    result=decidePlacement(PlacementSnapshot{},false,0,one,size);
    assert(!result.placed && result.local==QPointF(12,12));
    assert(std::strcmp(result.reason,"no-lease")==0 && result.windowId==0);
    PlacementSnapshot expired{std::nullopt, 7u, 9};
    result=decidePlacement(expired,false,0,one,size);
    assert(!result.placed && result.windowId==0);
}
