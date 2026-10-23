#include "detail_model.h"
#include <cassert>
#include <string>
using namespace atok::detail;
int main()
{
    for(const auto &size:{"18px","18","18pt"}) {
        auto r=renderMarkup("<EXT0A>synthetic</EXT0A>",{
            {1,10,0,std::string("<EXT0A font-size=\"")+size+"\" />",{}}});
        assert(!r.unsupported);
        const std::string unit=std::string(size)=="18pt"?"pt":"px";
        assert(r.html.find("font-size:18"+unit)!=std::string::npos);
    }
    auto inherited=renderMarkup("<EXT02>inherit</EXT02>",{
        {4,0,0,"<BASE font-size=24 color=blue font-style=italic />",{}},
        {1,2,0,"<EXT02 font-size=\"\" color=\"\" font-style=\"\" font-weight=\"\" />",{}}});
    assert(!inherited.unsupported);
    assert(inherited.html.find("24px")!=std::string::npos);
    assert(inherited.html.find("font-style:italic")!=std::string::npos);
    assert(inherited.html.find("font-style:normal")==std::string::npos);
    for(const auto &baseSize:{"24","24px","24pt"}) {
        for(const auto &extSize:{"18","18px","18pt"}) {
            auto units=renderMarkup("<EXT01>unit inheritance</EXT01>",{
                {4,0,0,std::string("<BASE font-size=")+baseSize+" />",{}},
                {1,1,0,std::string("<EXT01 font-size=")+extSize+" />",{}}});
            const bool points=std::string(baseSize)=="24pt"||std::string(extSize)=="18pt";
            assert(!units.unsupported);
            assert(units.html.find(std::string("font-size:18")+(points?"pt":"px"))!=std::string::npos);
        }
        auto vertical=renderMarkup("<EXT01>vertical precedence</EXT01>",{
            {4,0,0,std::string("<BASE font-size=")+baseSize+" />",{}},
            {1,1,0,"<EXT01 font-size=40pt vertical-align=sub />",{}}});
        assert(!vertical.unsupported);
        assert(vertical.html.find(std::string("font-size:12")+(std::string(baseSize)=="24pt"?"pt":"px"))!=std::string::npos);
    }
    auto weight=renderMarkup("<EXT0A>weight</EXT0A>",{
        {1,10,0,"<EXT0A font-weight=650 />",{}}});
    assert(!weight.unsupported&&weight.html.find("650")!=std::string::npos);
    for(const auto &align:{"super","sub"}) {
        auto raised=renderMarkup("<EXT04>raised</EXT04>",{
            {4,0,0,"<BASE font-size=24 />",{}},
            {1,4,0,std::string("<EXT04 vertical-align=")+align+" />",{}}});
        assert(!raised.unsupported);
        assert(raised.html.find("font-size:12px")!=std::string::npos);
    }
    // Keep debugging diagnostics and local size bounds, not native's permissive
    // parsing of arbitrary suffixes or unknown attributes.
    for(const auto &definition:{"<EXT0A font-size=18garbage />",
                               "<EXT0A font-size=999999999 />",
                               "<EXT0A unknown=\"\" />",
                               "<EXT0A color='red; background-image:url(file:///secret)' />"}) {
        auto bad=renderMarkup("<EXT0A>readable</EXT0A>",{{1,10,0,definition,{}}});
        assert(bad.unsupported);
        assert(bad.html.find("file://")==std::string::npos);
        assert(bad.html.find("readable")!=std::string::npos);
    }
}
