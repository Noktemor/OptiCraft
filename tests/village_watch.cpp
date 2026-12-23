#include "mobs/Village_Watch_Save.h"
#include <cassert>
#include <iostream>
#include <limits>

Block_Registry::Block_Registry(){
    m_properties.resize(k_max_block_types);
    for(auto b:{Block_Types::Stone,Block_Types::Dirt,Block_Types::Cactus})m_properties.at(unsigned(b)).is_solid=true;
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types v)const{return get_properties(static_cast<Block_ID>(v));}
const Block_Properties& Block_Registry::get_properties(Block_ID v)const{return m_properties.at(v);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}

int main(){
    using B=Block_Types;
    using namespace Village_Watch;
    for(int d=-2;d<40;++d)for(int spent:{-1,2,5,8,26})for(bool night:{false,true})
      for(float sky:{-1.f,0.f,.45f,.451f,1.f,std::numeric_limits<float>::quiet_NaN()})
        assert(eligible_night(d,spent,night,sky)==(night&&d>=2&&d>spent&&d%3==2&&std::isfinite(sky)&&sky<=.45f));

    unsigned worst=0;
    for(auto edge:{glm::ivec2(1,0),glm::ivec2(-1,0),glm::ivec2(0,1),glm::ivec2(0,-1)}){
        const Site s{{10,70,-10},{10-edge.x*45,-10-edge.y*45},80};
        const auto player=feet(s.street);
        for(int slope:{-1,0,1}){
            const auto ground=[&](glm::ivec3 p){
                const auto d=glm::ivec2(p.x-s.street.x,p.z-s.street.z);
                const auto steps=(d.x*edge.x+d.y*edge.y)/6;
                return s.street.y-1+steps*slope;
            };
            for(int mode=0;mode<5;++mode){
                unsigned samples=0;
                const auto path=approaches(s,player,[&](glm::ivec3 p)->std::optional<B>{
                    ++samples;
                    const auto raw=glm::ivec2(p.x,p.z)-glm::ivec2(s.street.x,s.street.z);
                    const int outward=raw.x*edge.x+raw.y*edge.y;
                    const int base=ground(p);
                    if(outward==8){
                        if(mode==1)return {};
                        if(mode==2)return p.y<=base+3?B::Water:B::Air;
                        if(mode==3)return p.y<=base+8?B::Stone:B::Air;
                    }
                    if(mode==4&&outward>=12&&p.y==base+4)return B::Stone;
                    return p.y<=base?B::Stone:B::Air;
                },[](auto){return true;});
                worst=std::max(worst,samples);assert(samples<=sample_limit);
                if(!mode){
                    assert(path&&distance_sq(feet((*path)[0]),feet((*path)[1]))>=16.f);
                    for(auto p:*path){
                        assert(within(s.street,feet(p),30.f,7.f)&&p.y==ground(p)+1);
                        assert(distance_sq(feet(p),player)>=256.f);
                    }
                }else assert(!path);
            }
        }
    }
    const glm::ivec3 street{122,70,491};
    assert(within(street,feet(street)+glm::vec3(53,22,0),stay_near,22.f));
    assert(!within(street,feet(street)+glm::vec3(53.01f,22,0),stay_near,22.f));
    assert(!within(street,feet(street)+glm::vec3(0,22.01f,0),stay_near,22.f));
    Village_Watch_Save::Snapshot s;
    s.day=2;s.left=391;s.street=street;s.count=2;
    for(unsigned i=0;i<s.count;++i){
        auto& r=s.bodies[i];r.group=Wild_Mob_Save::Group::Hostile;r.tier=2;
        r.kind=0;r.position=feet(street)+glm::vec3(-18-int(i),0,i*5);r.hp=10+i;r.yaw=80+i;
        r.custom_name=i?"Ночной гость":"";
        r.effects="1 0 0 0 0 0";
    }
    const auto encode=[](const auto& snap){
        std::ostringstream out;Village_Watch_Save::write(out,snap);assert(out);return out.str();
    };
    const auto bytes=encode(s);
    Village_Watch_Save::Snapshot parsed;
    std::istringstream in(bytes);
    assert(Village_Watch_Save::read(in,parsed)&&encode(parsed)==bytes);
    for(const auto& wrong:{bytes+"more",bytes.substr(0,bytes.size()-1),
            std::string("OC_VILLAGE_WATCH_1\n2 901 0 70 0 0\n"),
            std::string("OC_VILLAGE_WATCH_1\n2 0 0 0 0 3\n"),
            std::string("OC_VILLAGE_WATCH_1\n5 0 0 0 0 0\ntrailing\n")}){
        std::istringstream bad(wrong);
        assert(!Village_Watch_Save::read(bad,parsed)&&encode(parsed)==bytes);
    }
    auto invalid=s;invalid.bodies[1].position=invalid.bodies[0].position;assert(!Village_Watch_Save::valid(invalid));
    invalid=s;invalid.bodies[0].equip[0]=1;assert(!Village_Watch_Save::valid(invalid));
    invalid=s;invalid.bodies[0].position.x-=100;assert(!Village_Watch_Save::valid(invalid));
    invalid=s;invalid.bodies[0].hp=0;assert(!Village_Watch_Save::valid(invalid));
    invalid=s;invalid.day=3;assert(!Village_Watch_Save::valid(invalid));
    s.street={};s.count=s.left=0;
    std::istringstream cleared(encode(s));
    assert(Village_Watch_Save::read(cleared,parsed)&&parsed.day==2&&!parsed.count&&!parsed.left);
    assert(!eligible_night(2,parsed.day,true,0)&&eligible_night(5,parsed.day,true,0));
    std::cout<<"PASS 2520 clock/claim boundaries, 60 corridor cases, bounded observed samples <= "<<worst
             <<", traced pair and exact remaining time, stale/corrupt/dead states rejected\n";
}
