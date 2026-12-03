#include "world/portals/Portal_Ignition.h"
#include <cassert>
#include <map>
#include <tuple>
#include <iostream>
using namespace Portal_Ignition;
using B=Block_Types;
using K=std::tuple<int,int,int>;
static K key(glm::ivec3 p){return {p.x,p.y,p.z};}
int main(){
    assert(is_ignition_item(B::Lighter)&&is_ignition_item(B::Flint_And_Steel)&&!is_ignition_item(B::Stone));
    int scenarios=0;
    for(int y:{-63,0,70,255,510}) for(int x:{-33,31}) for(bool z:{false,true}) for(bool corners:{false,true}) {
        Frame f{{x,y,-32},z}; std::map<K,B> world; std::optional<K> missing;
        auto read=[&](glm::ivec3 p)->std::optional<B>{if(missing==key(p))return {}; auto i=world.find(key(p)); return i==world.end()?B::Air:i->second;};
        for(int yy=0;yy<5;++yy) for(int xx=0;xx<4;++xx) if(rim(xx,yy)&&(corners||!corner(xx,yy)))world[key(f.cell(xx,yy))]=B::Obsidian;
        auto check=[&](std::optional<Frame> a){assert(a&&a->start==f.start&&a->along_z==f.along_z);++scenarios;};
        check(nearby(f.cell(1,1),read));
        check(targeted(f.cell(1,0),f.cell(1,1),read));
        check(targeted(f.cell(0,2),f.cell(1,2),read));
        world[key(f.cell(1,1))]=B::Fire;check(targeted(f.cell(1,0),f.cell(1,1),read));
        world[key(f.cell(2,2))]=B::Stone;assert(!valid(f,read));world.erase(key(f.cell(2,2)));++scenarios;
        missing=key(f.cell(2,3));assert(!valid(f,read));missing.reset();++scenarios;
        world.erase(key(f.cell(3,2)));assert(!valid(f,read));world[key(f.cell(3,2))]=B::Obsidian;++scenarios;
        for(int yy=1;yy<=3;++yy)for(int xx=1;xx<=2;++xx)world[key(f.cell(xx,yy))]=B::Nether_Portal;
        assert(!valid(f,read));++scenarios;
    }
    for(bool corners:{false,true}){
        std::map<K,B> world;glm::ivec3 c(-32,70,31);std::optional<K> missing;
        auto read=[&](glm::ivec3 p)->std::optional<B>{if(missing==key(p))return {};auto i=world.find(key(p));return i==world.end()?B::Air:i->second;};
        for(int z=-2;z<=2;++z)for(int x=-2;x<=2;++x) if((abs(x)==2||abs(z)==2)&&(corners||abs(x)!=2||abs(z)!=2))world[key(c+glm::ivec3(x,0,z))]=B::End_Portal_Frame_Filled;
        assert(end_ready(c,read));++scenarios;
        missing=key(c);assert(!end_ready(c,read));missing.reset();++scenarios;
        world[key(c)]=B::Stone;assert(!end_ready(c,read));world.erase(key(c));++scenarios;
        world[key(c+glm::ivec3(2,0,0))]=B::End_Portal_Frame;assert(!end_ready(c,read));++scenarios;
    }
    std::cout<<"portal ignition: "<<scenarios<<" scenarios PASS\n";
}
