#pragma once

#include "world/blocks/Block_Types.h"
#include <glm/glm.hpp>
#include <optional>

namespace Portal_Ignition {
struct Frame {
    glm::ivec3 start; // outer bottom-left corner
    bool along_z;
    glm::ivec3 cell(int x,int y) const { return start+glm::ivec3(along_z?0:x,y,along_z?x:0); }
};
inline bool is_ignition_item(Block_Types item) {
    return item==Block_Types::Lighter || item==Block_Types::Flint_And_Steel;
}
inline bool corner(int x,int y) { return (x==0||x==3)&&(y==0||y==4); }
inline bool rim(int x,int y) { return x==0||x==3||y==0||y==4; }
// Read returns nullopt for non-resident/out-of-world cells. Never sample worldgen.
template<class Read>
bool valid(const Frame& f,Read&& read) {
    // Cheap mandatory bottom block first, before reading the rest of the frame.
    if(read(f.cell(1,0))!=Block_Types::Obsidian) return false;
    bool needs_ignition=false;
    for(int y=0;y<5;++y) for(int x=0;x<4;++x) {
        if(corner(x,y)||(x==1&&y==0)) continue;
        const auto b=read(f.cell(x,y));
        if(!b) return false;
        if(rim(x,y)) { if(*b!=Block_Types::Obsidian) return false; }
        else {
            if(*b!=Block_Types::Air && *b!=Block_Types::Fire && *b!=Block_Types::Nether_Portal) return false;
            needs_ignition |= *b!=Block_Types::Nether_Portal;
        }
    }
    return needs_ignition;
}
template<class Read>
std::optional<Frame> targeted(glm::ivec3 clicked,glm::ivec3 place,Read&& read) {
    if(read(clicked)!=Block_Types::Obsidian) return {};
    // Prefer the frame whose interior is directly under the clicked face.
    for(int pass=0;pass<2;++pass) for(bool z:{false,true})
        for(int y=0;y<5;++y) for(int x=0;x<4;++x) {
            if(!rim(x,y)) continue;
            Frame f{clicked-glm::ivec3(z?0:x,y,z?x:0),z};
            bool inside=false;
            for(int yy=1;yy<=3;++yy) for(int xx=1;xx<=2;++xx) inside |= f.cell(xx,yy)==place;
            if(inside!=(pass==0)) continue;
            if(valid(f,read)) return f;
        }
    return {};
}
// An automatic igniter points at the opening, not at an obsidian face.
template<class Read>
std::optional<Frame> at_opening(glm::ivec3 place,Read&& read) {
    if(read(place)!=Block_Types::Air)return {};
    for(bool along_z:{false,true})for(int y=1;y<=3;++y)for(int x=1;x<=2;++x){
        const Frame frame{place-glm::ivec3(along_z?0:x,y,along_z?x:0),along_z};
        if(valid(frame,read))return frame;
    }
    return {};
}
template<class Read>
std::optional<Frame> nearby(glm::ivec3 center,Read&& read) {
    for(bool z:{false,true}) for(int dy=-4;dy<=2;++dy)
        for(int dx=-5;dx<=5;++dx) for(int dz=-5;dz<=5;++dz) {
            Frame f{center+glm::ivec3(dx,dy,dz),z};
            if(valid(f,read)) return f;
        }
    return {};
}
// End: 12 mandatory side cells; corner blocks may be omitted. Interior 3x3.
template<class Read>
bool end_ready(glm::ivec3 center,Read&& read) {
    bool needs_ignition=false;
    for(int dz=-2;dz<=2;++dz) for(int dx=-2;dx<=2;++dx) {
        if((dx==-2||dx==2)&&(dz==-2||dz==2)) continue;
        auto b=read(center+glm::ivec3(dx,0,dz));
        if(!b) return false;
        if(dx==-2||dx==2||dz==-2||dz==2) {
            if(*b!=Block_Types::End_Portal_Frame_Filled) return false;
        } else {
            if(*b!=Block_Types::Air && *b!=Block_Types::End_Portal) return false;
            needs_ignition |= *b!=Block_Types::End_Portal;
        }
    }
    return needs_ignition;
}
} // namespace Portal_Ignition
