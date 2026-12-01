#ifndef ATOK_FCITX_AUX_REPLY_ENVELOPE_H
#define ATOK_FCITX_AUX_REPLY_ENVELOPE_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

namespace atok {
namespace detail_internal {

// Bounded decoder for the common IMLIM AUX_REPLY envelope.
class AuxReplyEnvelope {
public:
    AuxReplyEnvelope(const uint8_t *data,size_t size,uint32_t expectedVersion)
        : data_(data),size_(size) {
        if (!data_ || size_<12 || readWord(data_)!=expectedVersion) return;
        intCount_=readWord(data_+4);
        stringCount_=readWord(data_+8);
        if (intCount_>4096 || stringCount_>4096 ||
            uint64_t(intCount_)*4>size_-12) return;
        textOffset_=12+size_t(intCount_)*4;
        valid_=true;
    }

    bool header(uint32_t &intCount,uint32_t &stringCount) const {
        if (!valid_) return false;
        intCount=intCount_;
        stringCount=stringCount_;
        return true;
    }

    bool integer(size_t index,uint32_t &out) const {
        if (!valid_ || index>=intCount_) return false;
        const size_t offset=12+index*4;
        if (offset>size_ || size_-offset<4) return false;
        out=readWord(data_+offset);
        return true;
    }

    bool nextText(std::u16string &out,uint32_t maxUnits) {
        if (!valid_ || stringsRead_>=stringCount_ || textOffset_>size_ ||
            size_-textOffset_<4) return false;
        size_t offset=textOffset_;
        const uint32_t units=readWord(data_+offset);
        offset+=4;
        if (units>maxUnits || uint64_t(units)*2>size_-offset) return false;
        std::u16string text;
        text.reserve(units);
        bool expectingLow=false;
        for (uint32_t i=0;i<units;++i) {
            const uint16_t value=uint16_t(data_[offset])<<8|data_[offset+1];
            offset+=2;
            if (!value || (expectingLow ?
                (value<0xdc00 || value>0xdfff) :
                (value>=0xdc00 && value<=0xdfff))) return false;
            expectingLow=value>=0xd800 && value<=0xdbff;
            text.push_back(static_cast<char16_t>(value));
        }
        if (expectingLow) return false;
        out=std::move(text);
        textOffset_=offset;
        ++stringsRead_;
        return true;
    }

    bool atEnd() const {
        return valid_ && stringsRead_==stringCount_ && textOffset_==size_;
    }

private:
    static uint32_t readWord(const uint8_t *data) {
        return uint32_t(data[0])<<24|uint32_t(data[1])<<16|
               uint32_t(data[2])<<8|uint32_t(data[3]);
    }

    const uint8_t *data_=nullptr;
    size_t size_=0;
    uint32_t intCount_=0,stringCount_=0,stringsRead_=0;
    size_t textOffset_=0;
    bool valid_=false;
};

} // namespace detail_internal
} // namespace atok

#endif
