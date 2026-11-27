#include "world/generation/Gpu_Village_Overlay_Catalog.h"
#include "world/generation/Gpu_Template_Overlay.h"
#include <utility>
namespace Gpu_Village_Overlay_Catalog {
bool build(const Structure_Pack& structures,Pack& output){
    if(!structures.ready())return false;
    Gpu_Template_Overlay::Packet packet;
    for(uint32_t id=0;id<template_count;++id){
        const auto* t=structures.get(static_cast<Structure_Template_Id>(id));
        if(!t)return false;
        uint32_t handle=0;
        if(!packet.add_structure(*t,handle)||handle!=id)return false;
    }
    Pack next;next.words.resize(template_count*3);
    const auto ranges=packet.ranges();
    for(uint32_t i=0;i<template_count;++i){
        const auto& r=ranges[i];
        next.words[3*i+0]={r.lo[0],r.lo[1],r.lo[2],0};
        next.words[3*i+1]={r.hi[0],r.hi[1],r.hi[2],0};
        next.words[3*i+2]={int32_t(r.begin),int32_t(r.end),0,0};
    }
    for(const auto& r:packet.records())
        next.words.push_back({r.x,r.y,r.z,static_cast<int32_t>(r.value)});
    output=std::move(next);return true;
}
}
