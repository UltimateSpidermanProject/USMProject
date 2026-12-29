// NATIVE: bounded PCM data supplied by the player. No codec plugins.
#pragma once
#include "format/wave_bank.h"
#include <stdexcept>
#include <string_view>
namespace openusm::mods {
inline format::WavePcm read_music(std::string_view bytes) {
    const auto bad=[](){throw std::runtime_error("Se necesita WAV PCM de 16 bits, mono o estéreo");};
    const auto word=[&](std::size_t i){
        return static_cast<unsigned char>(bytes[i]) | (static_cast<unsigned char>(bytes[i+1])<<8);
    };
    const auto dword=[&](std::size_t i){
        return static_cast<std::uint32_t>(word(i)) | (static_cast<std::uint32_t>(word(i+2))<<16);
    };
    if (bytes.size()<44 || bytes.size()>64u*1024*1024 || bytes.substr(0,4)!="RIFF" ||
        dword(4)!=bytes.size()-8 || bytes.substr(8,4)!="WAVE") bad();
    format::WavePcm out;
    std::size_t begin=0,length=0;
    for (std::size_t i=12;i<bytes.size();) {
        if (bytes.size()-i<8) bad();
        const auto tag=bytes.substr(i,4);
        const std::size_t len=dword(i+4);
        i+=8;
        if (len+(len&1)>bytes.size()-i) bad();
        if (tag=="fmt ") {
            if (len<16 || out.channels || word(i)!=1 || word(i+14)!=16) bad();
            out.channels=static_cast<unsigned>(word(i+2));
            out.rate=dword(i+4);
            if ((out.channels!=1 && out.channels!=2) || out.rate<8000 || out.rate>96000 ||
                word(i+12)!=static_cast<int>(out.channels*2) || dword(i+8)!=out.rate*out.channels*2) bad();
        } else if (tag=="data") {
            if (begin) bad();
            begin=i; length=len;
        }
        i+=len+(len&1);
    }
    if (!out.channels || !length || length%(out.channels*2)) bad();
    out.samples.resize(length/2);
    for (std::size_t i=0;i<out.samples.size();++i)
        out.samples[i]=static_cast<std::int16_t>(word(begin+2*i));
    return out;
}
}
