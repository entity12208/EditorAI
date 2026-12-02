#pragma once
// Lossless in-memory PNG encoder, including bounded fixed-Huffman LZ77.
// No platform codec, extra library, or game-thread filesystem operations.
#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace editorai::png {
struct Bits {
    std::vector<uint8_t> bytes;
    uint32_t pending=0;int count=0;
    void put(uint32_t value,int n) {
        pending|=value<<count;count+=n;
        while(count>=8){bytes.push_back(uint8_t(pending));pending>>=8;count-=8;}
    }
    void symbol(int value) {
        unsigned code;int n;
        if(value<=143){code=0x30+value;n=8;}
        else if(value<=255){code=0x190+value-144;n=9;}
        else if(value<=279){code=value-256;n=7;}
        else {code=0xc0+value-280;n=8;}
        unsigned reversed=0;for(int i=0;i<n;++i){reversed=(reversed<<1)|(code&1);code>>=1;}
        put(reversed,n);
    }
    void flush(){if(count)bytes.push_back(uint8_t(pending));pending=0;count=0;}
};
inline std::vector<uint8_t> deflate(std::span<const uint8_t> raw) {
    constexpr int lengthBase[]={3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
    constexpr int lengthExtra[]={0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    constexpr int distanceBase[]={1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    constexpr int distanceExtra[]={0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
    // Each hash has one candidate: O(n), bounded memory even for noisy images.
    std::array<int,65536> previous;previous.fill(-1);
    auto hash=[&](size_t p){return (unsigned(raw[p])*251u*251u+unsigned(raw[p+1])*251u+raw[p+2])&65535u;};
    Bits bits;bits.bytes.reserve(raw.size()/2);bits.put(3,3); // final fixed-Huffman block
    for(size_t pos=0;pos<raw.size();) {
        size_t length=0,distance=0;
        if(pos+2<raw.size()) {
            auto key=hash(pos);int source=previous[key];previous[key]=int(pos);
            if(source>=0&&pos-size_t(source)<=32768) {
                size_t limit=std::min<size_t>(258,raw.size()-pos);
                while(length<limit&&raw[size_t(source)+length]==raw[pos+length])++length;
                distance=pos-size_t(source);
            }
        }
        if(length>=3) {
            int code=0;while(code<28&&length>=size_t(lengthBase[code+1]))++code;
            bits.symbol(257+code);bits.put(unsigned(length-lengthBase[code]),lengthExtra[code]);
            int dc=0;while(dc<29&&distance>=size_t(distanceBase[dc+1]))++dc;
            unsigned reversed=0,value=unsigned(dc);for(int i=0;i<5;++i){reversed=(reversed<<1)|(value&1);value>>=1;}
            bits.put(reversed,5);bits.put(unsigned(distance-distanceBase[dc]),distanceExtra[dc]);
            for(size_t i=1;i<length&&pos+i+2<raw.size();++i)previous[hash(pos+i)]=int(pos+i);
            pos+=length;
        } else bits.symbol(raw[pos++]);
    }
    bits.symbol(256);bits.flush();return std::move(bits.bytes);
}
inline void be32(std::vector<uint8_t>& out, uint32_t value) {
    for (int shift : {24,16,8,0}) out.push_back(static_cast<uint8_t>(value >> shift));
}
inline uint32_t crc(std::span<const uint8_t> data) {
    uint32_t c = 0xffffffffu;
    for (uint8_t b : data) {
        c ^= b;
        for (int bit=0; bit<8; ++bit) c = (c>>1) ^ (0xedb88320u & (0u-(c&1u)));
    }
    return c ^ 0xffffffffu;
}
inline void chunk(std::vector<uint8_t>& out, const char* type, std::span<const uint8_t> bytes) {
    be32(out, static_cast<uint32_t>(bytes.size()));
    size_t start=out.size();
    out.insert(out.end(),type,type+4); out.insert(out.end(),bytes.begin(),bytes.end());
    be32(out,crc(std::span<const uint8_t>(out).subspan(start)));
}
inline std::vector<uint8_t> encode(std::span<const uint8_t> pixels, int width, int height, int channels) {
    if (width<=0 || height<=0 || width>4096 || height>4096 || (channels!=3 && channels!=4)) return {};
    size_t row=static_cast<size_t>(width)*channels;
    if(pixels.size()!=row*height) return {};
    std::vector<uint8_t> raw; raw.reserve((row+1)*height);
    for(int y=0;y<height;++y) {
        raw.push_back(1); // Sub filter keeps smooth game art and gradients compact.
        for(size_t x=0;x<row;++x)raw.push_back(uint8_t(pixels[y*row+x]-(x>=size_t(channels)?pixels[y*row+x-channels]:0)));
    }
    std::vector<uint8_t> z{0x78,0x01};
    uint32_t a=1,b=0;
    for(uint8_t value:raw) { a=(a+value)%65521; b=(b+a)%65521; }
    auto compressed=deflate(raw);
    if(compressed.size()<raw.size())z.insert(z.end(),compressed.begin(),compressed.end());
    else for(size_t pos=0;pos<raw.size();) {
        size_t count=raw.size()-pos; if(count>65535) count=65535;
        uint16_t n=static_cast<uint16_t>(count), inv=static_cast<uint16_t>(~n);
        z.push_back(pos+count==raw.size()?1:0);
        z.push_back(n&255);z.push_back(n>>8);z.push_back(inv&255);z.push_back(inv>>8);
        z.insert(z.end(),raw.begin()+pos,raw.begin()+pos+count);pos+=count;
    }
    be32(z,(b<<16)|a);
    std::vector<uint8_t> out{137,80,78,71,13,10,26,10};
    std::vector<uint8_t> header;
    be32(header,width);be32(header,height);
    header.insert(header.end(),{8,static_cast<uint8_t>(channels==4?6:2),0,0,0});
    chunk(out,"IHDR",header); chunk(out,"IDAT",z); chunk(out,"IEND",{});
    return out;
}
} // namespace editorai::png
