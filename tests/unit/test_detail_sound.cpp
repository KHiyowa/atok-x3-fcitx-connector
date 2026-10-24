#include "detail_model.h"
#include <cassert>
#include <vector>
using namespace atok::detail;
static void expect_sound(unsigned format,const std::vector<unsigned char> &data,bool valid)
{
    auto r=renderMarkup("<SOUND source=17 />",{{3,17,format,"",data}});
    assert(r.unsupported!=valid);
    if(valid) {
        assert(r.html.find("[音声")!=std::string::npos);
        assert(r.html.find("href=\"atok-sound:1\"")!=std::string::npos);
        assert(r.sounds.size()==1 && r.sounds[0].data==data);
        assert(r.sounds[0].format==(format==17?"MP3":"WAV"));
    } else assert(r.sounds.empty());
    assert(r.html.find("autoplay")==std::string::npos);
    assert(r.html.find("file://")==std::string::npos);
}
int main()
{
    expect_sound(17,{'I','D','3',3,0,0,0,0,0,0,0xff,0xf3,0x80,0},true);
    expect_sound(17,{0xff,0xf3,0x80,0},true);
    // Minimal synthetic PCM RIFF/WAVE: mono, 8kHz, 8bit, two samples.
    const std::vector<unsigned char> wav={
        'R','I','F','F',38,0,0,0,'W','A','V','E',
        'f','m','t',' ',16,0,0,0,1,0,1,0,0x40,0x1f,0,0,
        0x40,0x1f,0,0,1,0,8,0,'d','a','t','a',2,0,0,0,0x80,0x80};
    expect_sound(16,wav,true);
    expect_sound(17,{'I','D','3'},false);
    expect_sound(17,{'I','D','3',3,0,0,0x7f,0x7f,0x7f,0x7f},false);
    expect_sound(17,{'I','D','3',3,0,0x10,0,0,0,0,0xff,0xf3,0x80,0},false);
    expect_sound(17,{'I','D','3',2,0,0x20,0,0,0,0,0xff,0xf3,0x80,0},false);
    expect_sound(17,{0xff,0x33,0,0},false);
    expect_sound(17,{'n','o','t',' ','a','u','d','i','o'},false);
    expect_sound(16,{'R','I','F','F'},false);
    expect_sound(1,wav,false);
    // Reported native markup declares an audio type in addition to source.
    const std::vector<unsigned char> mp3={0xff,0xf3,0x80,0};
    const std::vector<MarkupResource> audio={{3,17,17,"",mp3}};
    auto typed=renderMarkup("<SOUND source=17 type=\"MP3\" />",audio);
    assert(!typed.unsupported&&typed.html.find("[音声")!=std::string::npos);
    assert(typed.html.find("autoplay")==std::string::npos);
    assert(typed.html.find("file://")==std::string::npos);
    auto missing=renderMarkup("<SOUND source=17 type=\"MP3\" />");
    assert(missing.unsupported); // Declaring MP3 cannot invent missing bytes.
    auto badAttribute=renderMarkup("<SOUND source=17 type=\"MP3\" unknown=1 />",audio);
    assert(badAttribute.unsupported);
    auto unknownType=renderMarkup("<SOUND source=17 type=\"unrecognized\" />",audio);
    assert(!unknownType.unsupported); // Native ignores this informational label.
    auto differingLabel=renderMarkup("<SOUND source=17 type=\"MP3\" />",{{3,17,16,"",wav}});
    assert(!differingLabel.unsupported&&differingLabel.html.find("WAV")!=std::string::npos);
    auto invalid=renderMarkup("<SOUND source=17 type=\"MP3\" />",{{3,17,17,"",{'I','D','3'}}});
    assert(invalid.unsupported);
    auto wrongWire=renderMarkup("<SOUND source=17 type=\"MP3\" />",{{3,17,1,"",mp3}});
    assert(wrongWire.unsupported);
    auto maximum=mp3;maximum.resize(4u*1024u*1024u,0);
    expect_sound(17,maximum,true);
    maximum.push_back(0);expect_sound(17,maximum,false);
    auto forged=renderMarkup("<a href=\"atok-sound:1\">forged</a>",audio);
    assert(forged.sounds.empty());
}
