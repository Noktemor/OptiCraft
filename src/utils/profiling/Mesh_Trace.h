#pragma once
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <cstdlib>

namespace Mesh_Trace {
inline bool on() noexcept {static const bool enabled=std::getenv("OPTICRAFT_MESH_TRACE")!=nullptr;return enabled;}
inline std::atomic<uint64_t> glFrame{}, vkFrame{};
inline void event(const char* label,int64_t a=0,int64_t b=0,int64_t c=0,int64_t d=0,int64_t e=0,int64_t f=0) noexcept {
    if(!on())return;
    using namespace std::chrono;
    const auto t=duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
    std::fprintf(stderr,"MESHTRACE %lld %s %lld %lld %lld %lld %lld %lld\n",
        (long long)t,label,(long long)a,(long long)b,(long long)c,(long long)d,(long long)e,(long long)f);
}
template<class P>
inline void point(const char* label,const P& p,int64_t a=0,int64_t b=0,int64_t c=0) noexcept{
    event(label,p.x,p.y,p.z,a,b,c);
}
}
