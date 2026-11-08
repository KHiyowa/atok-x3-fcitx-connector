// Dictionary-independent synthetic definitions. No product text/assets.
#include "detail_model.h"
#include <cassert>
#include <string>
#include <vector>
using namespace atok::detail;

int main()
{
    std::vector<MarkupResource> first={
        {1,0x0a,0,"<EXT0A color='#1267ab' font-size=36pt font-weight=600 />",{}},
        {1,0x30,0,"<EXT30 font-style=italic text-decoration=underline vertical-align=super />",{}},
        {2,3,0,"<I3 text-indent=5 />",{}},
        {4,0,0,"",{}}};
    const auto body="<CONTENTS><EXT0A>large synthetic character</EXT0A> normal "
        "<EXT30>raised text</EXT30><I3>indented</I3></CONTENTS>";
    auto rendered=renderMarkup(body,first);
    assert(!rendered.unsupported);
    assert(rendered.html.find("#1267ab")!=std::string::npos);
    assert(rendered.html.find("36pt")!=std::string::npos);
    assert(rendered.html.find("600")!=std::string::npos);
    assert(rendered.html.find("italic")!=std::string::npos);
    assert(rendered.html.find("underline")!=std::string::npos);
    assert(rendered.html.find("super")!=std::string::npos);
    assert(rendered.html.find("40px")!=std::string::npos); // Native DLU: 5 * 8 pixels.
    assert(rendered.html.find("unsupported:")==std::string::npos);
    auto second=first;
    second[0].text="<EXT0A color=green font-size=11pt />";
    auto changed=renderMarkup(body,second);
    assert(changed.html!=rendered.html);
    assert(changed.html.find("36pt")==std::string::npos);
    assert(changed.html.find("11pt")!=std::string::npos);
    // An empty definition is a legitimate miss: do not guess by EXT number.
    auto plain=renderMarkup("<EXT01>plain</EXT01>",{{1,1,0,"",{}}});
    assert(!plain.unsupported);
    assert(plain.html.find("font-weight")==std::string::npos);
    assert(plain.html.find("<strong>")==std::string::npos);
    auto untrusted=first;
    untrusted[0].text="<EXT0A color='red; background-image:url(file:///secret)' "
        "font-family='evil\" onclick=\"bad' font-size=999999999 />";
    auto safe=renderMarkup("<EXT0A>readable</EXT0A>",untrusted);
    assert(safe.unsupported);
    assert(safe.html.find("file://")==std::string::npos);
    assert(safe.html.find("onclick=")==std::string::npos);
    assert(safe.html.find("readable")!=std::string::npos);
    auto mismatch=first;mismatch[0].text="<EXT0B color=red />";
    auto wrong=renderMarkup("<EXT0A>wrong identity</EXT0A>",mismatch);
    assert(wrong.unsupported);
    assert(wrong.html.find("color: red")==std::string::npos);
    // BASE and EXT00 are separate rawdic keys, but native style index zero
    // renders using BASE rather than inventing a visual meaning for EXT00.
    auto base=renderMarkup("<EXT00>zero</EXT00>",{
        {4,0,0,"<BASE color=blue />",{}},
        {1,0,0,"<EXT00 color=red />",{}}});
    assert(base.html.find("blue")!=std::string::npos);
    assert(base.html.find("color:red")==std::string::npos);
    assert(!base.unsupported);
    // Native dictionary definitions may end with '>', not XML-style '/>'.
    // Exercise BASE and hexadecimal EXT identities without product content.
    auto openDefinitions=renderMarkup("<EXT0A>synthetic text</EXT0A>",{
        {4,0,0,"<BASE font-size=\"19\">",{}},
        {1,10,0,"<EXT0A color=\"green\" font-size=\"13\">",{}}});
    assert(!openDefinitions.unsupported);
    assert(openDefinitions.html.find("19px")!=std::string::npos);
    assert(openDefinitions.html.find("13px")!=std::string::npos);
    assert(openDefinitions.html.find("green")!=std::string::npos);
    for(unsigned level=1;level<=3;++level) {
        const auto tag="I"+std::to_string(level);
        auto indentDefinition=renderMarkup("<"+tag+">indented</"+tag+">",{
            {2,level,0,"<"+tag+" text-indent=\"7\">",{}}});
        assert(!indentDefinition.unsupported);
        assert(indentDefinition.html.find("56px")!=std::string::npos);
    }
    for(const auto &definition:{"<BASE font-size=\"999\">","<BASE unknown=\"x\">"}) {
        auto rejected=renderMarkup("readable",{{4,0,0,definition,{}}});
        assert(rejected.unsupported);
        assert(rejected.html.find("[unsupported: BASE]")!=std::string::npos);
        assert(rejected.html.find("readable")!=std::string::npos);
    }
    for(const auto &definition:{"<BASE font-size=\"19>",
                               "<BASE font-size=\"19\" / unknown=\"x\">"}) {
        auto malformed=renderMarkup("readable",{{4,0,0,definition,{}}});
        assert(malformed.unsupported);
    }
    auto unicode=renderMarkup("<EXT0A>Unicode font family</EXT0A>",{
        {1,10,0,"<EXT0A font-family='合成書体' font-size=12pt />",{}}});
    assert(!unicode.unsupported);
    assert(unicode.html.find("合成書体")!=std::string::npos);
    assert(unicode.html.find("12pt")!=std::string::npos);
    auto wrongIndent=renderMarkup("<I3>must not borrow I1 definition</I3>",{
        {2,3,0,"<I1 text-indent=7 />",{}}});
    assert(wrongIndent.unsupported);
    assert(wrongIndent.html.find("7em")==std::string::npos);
    assert(wrongIndent.html.find("[unsupported:")!=std::string::npos);
    auto unknown=renderMarkup("<FUTURE>body</FUTURE>",first);
    assert(unknown.unsupported&&unknown.html.find("[unsupported: FUTURE]")!=std::string::npos);
    const std::vector<unsigned char> gif={'G','I','F','8','9','a'};
    auto protectedImage=renderMarkup("<IMG source=99 copycontrol=\"true\" />",{{3,99,1,"",gif}});
    assert(!protectedImage.unsupported&&protectedImage.images.size()==1);
    assert(protectedImage.images[0].copyRestricted);
    auto ordinaryImage=renderMarkup("<IMG source=99 copycontrol=\"false\" />",{{3,99,1,"",gif}});
    assert(!ordinaryImage.unsupported&&!ordinaryImage.images[0].copyRestricted);
    auto signedImage=renderMarkup("<IMG source=-17 />",{{3,static_cast<std::uint32_t>(-17),1,"",gif}});
    assert(!signedImage.unsupported&&signedImage.images.size()==1);
    auto uncertainCopy=renderMarkup("<IMG source=99 copycontrol=\"MAYBE\" />",{{3,99,1,"",gif}});
    assert(uncertainCopy.unsupported&&uncertainCopy.html.find("[unsupported:")!=std::string::npos);
    // Synthetic horizontal images with dictionary-style display hints.
    for(const auto &hints:{"color=\"false\"", "turn=\"true\"",
                            "color=\"false\" turn=\"true\""}) {
        auto image=renderMarkup(std::string("<IMG source=99 fold=\"false\" ")+hints+
                                " subst=\"fallback\" />",{{3,99,1,"",gif}});
        assert(!image.unsupported&&image.images.size()==1);
        assert(image.html.find("[unsupported:")==std::string::npos);
    }
    for(const auto &value:{"TRUE","MAYBE",""}) {
        for(const auto &name:{"turn","color"}) {
            auto invalid=renderMarkup(std::string("<IMG source=99 ")+name+"=\""+value+
                                      "\" subst=\"fallback\" />",{{3,99,1,"",gif}});
            assert(invalid.unsupported&&invalid.images.empty());
            assert(invalid.html.find("fallback")!=std::string::npos);
        }
    }
    auto missingHintImage=renderMarkup("<IMG source=99 color=\"false\" turn=\"true\" />",{});
    assert(missingHintImage.unsupported&&missingHintImage.images.empty());
    auto protectedHintImage=renderMarkup("<IMG source=99 color=\"false\" turn=\"true\" copycontrol=\"true\" />",
                                        {{3,99,1,"",gif}});
    assert(!protectedHintImage.unsupported&&protectedHintImage.images.size()==1&&
           protectedHintImage.images[0].copyRestricted);
    // Exact false/true hints are both acceptable in the supplied horizontal
    // layout; the source image is rendered without a rotation transform.
    for(const auto &hints:{"turn=\"false\" color=\"true\"",
                            "turn=\"false\" color=\"false\"",
                            "turn=\"true\" color=\"true\"",
                            "turn=\"true\" color=\"false\""}) {
        auto exact=renderMarkup(std::string("<IMG source=99 fold=\"false\" ")+hints+
                                " subst=\"fallback\" />",{{3,99,1,"",gif}});
        assert(!exact.unsupported&&exact.images.size()==1);
        assert(exact.html.find("atok-image:1")!=std::string::npos);
    }
    auto blockHintImage=renderMarkup("<IMG source=99 color=\"false\" turn=\"true\" subst=\"fallback\" />",
                                     {{3,99,1,"",gif}});
    assert(!blockHintImage.unsupported&&blockHintImage.images.size()==1);
    assert(blockHintImage.html.find("<div><img src=\"atok-image:1\"")!=std::string::npos);
    auto unknownHintImage=renderMarkup("<IMG source=99 color=\"false\" turn=\"true\" bogus=\"1\" />",
                                       {{3,99,1,"",gif}});
    assert(unknownHintImage.unsupported&&unknownHintImage.images.empty());
    auto badDataHintImage=renderMarkup("<IMG source=99 color=\"false\" turn=\"true\" subst=\"fallback\" />",
                                       {{3,99,1,"",{'G','I','F','8'}}});
    assert(badDataHintImage.unsupported&&badDataHintImage.images.empty());
    auto uncertainHintCopy=renderMarkup("<IMG source=99 color=\"false\" turn=\"true\" copycontrol=\"MAYBE\" />",
                                        {{3,99,1,"",gif}});
    assert(uncertainHintCopy.unsupported&&uncertainHintCopy.images.size()==1&&
           uncertainHintCopy.images[0].copyRestricted);
    auto sound=renderMarkup("<SOUND source=17 subst=\"音声\" />",{
        {3,17,17,"",{0xff,0xf3,0x80,0x00}}});
    assert(!sound.unsupported&&sound.html.find("音声")!=std::string::npos);
    assert(sound.html.find("autoplay")==std::string::npos);
    assert(sound.html.find("file:")==std::string::npos);
    auto invalidTable=renderMarkup("<TABLE><TR><TD colspan=999>keep text</TD></TR></TABLE>");
    assert(invalidTable.unsupported&&invalidTable.html.find("keep text")!=std::string::npos);
    assert(invalidTable.html.find("colspan=")==std::string::npos);
    assert(invalidTable.html.find("[unsupported:")!=std::string::npos);
    auto orphanCell=renderMarkup("<TD>orphan text</TD>");
    assert(orphanCell.unsupported&&orphanCell.html.find("orphan text")!=std::string::npos);
    return 0;
}
