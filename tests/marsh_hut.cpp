#include "mobs/Marsh_Hut_Save.h"
#include <cassert>
#include <iostream>
#include <limits>

// The test geometry uses only pure air, water, solid terrain and hut planks.
Block_Registry::Block_Registry(){
    m_properties.resize(k_max_block_types);
    for(const auto b:{Block_Types::Stone,Block_Types::Mangrove_Planks})
        m_properties.at(unsigned(b)).is_solid=true;
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types v)const{return get_properties(static_cast<Block_ID>(v));}
const Block_Properties& Block_Registry::get_properties(Block_ID v)const{return m_properties.at(v);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}

int main(){
    using B=Block_Types;
    using namespace Marsh_Hut_Save;
    const glm::ivec3 h(4899,70,-2365);
    const Key a=key(h),b=key({-4895,72,-2452});
    const auto t=Marsh_Hut::feet(h);
    for(float x:{-6.f,0.f,5.25f,6.f})for(float y:{-4.f,-3.f,-1.75f,0.f,3.f})
      for(float z:{-5.f,-4.75f,4.f,5.75f,7.f,8.f})for(bool dark:{false,true}){
        const bool protects=x>=-5.25f&&x<=5.25f&&
            y>=(dark?-3.25f:-1.75f)&&y<=2.5f&&z>=-4.75f&&z<=(dark?7.75f:5.75f);
        assert(Marsh_Hut::watches(h,t+glm::vec3(x,y,z),dark)==protects);
      }
    auto geometry=[&](glm::ivec3 p)->std::optional<B>{
        p-=h;
        if(p.z==8&&p.y<-3)return B::Stone;
        if(p.z<8){
            const int rise=p.z<5?0:4-p.z;
            if(p.y<rise)return B::Mangrove_Planks;
        }
        return B::Air;
    };
    for(int z=0;z<=8;++z){
        assert(Marsh_Hut::original_access(h,geometry));
        bool absent=false,solid=false,water=false;
        const int y=z<5?0:4-z;
        for(int lane:{0,-1,1}){
            auto fault=[&](glm::ivec3 p,int mode)->std::optional<B>{
                const auto q=p-h;
                if(q.z==z&&(q.y==y||(z==8&&q.y==y+1))&&(q.x==0||q.x==lane||lane==0)){
                    if(mode==0)return {};
                    return mode==1?B::Stone:B::Water;
                }
                return geometry(p);
            };
            absent|=!Marsh_Hut::original_access(h,[&](auto p){return fault(p,0);});
            solid|=!Marsh_Hut::original_access(h,[&](auto p){return fault(p,1);});
            water|=!Marsh_Hut::original_access(h,[&](auto p){return fault(p,2);});
        }
        assert(absent&&solid&&water);
    }
    assert(Marsh_Hut::original_access(h,[&](auto p)->std::optional<B>{
        return p==h+glm::ivec3(0,0,3)?std::nullopt:geometry(p);
    }));
    assert(!Marsh_Hut::original_access(h,[&](auto p)->std::optional<B>{
        return p.z==h.z+8?std::optional<B>(B::Air):geometry(p);
    }));
    for(auto p:Marsh_Hut::lamps)assert(std::abs(p.x-Marsh_Hut::home_offset.x)>1&&p.z==29&&p.y==9);

    Wild_Mob_Save::Record r;
    r.group=Wild_Mob_Save::Group::Hostile;r.kind=witch_kind;r.tier=2;r.position=t+glm::vec3(.25f,0,-.75f);
    r.hp=18.f;r.yaw=47.5f;r.custom_name="Топяница";r.effects="exact payload";
    std::ostringstream live,defeated;
    write_row(live,a,r);write_row(defeated,b,{});assert(live&&defeated);
    const auto header=std::string(magic)+"\n";
    Ledger out;
    std::istringstream ok(header+"2\n"+live.str()+defeated.str());
    assert(read(ok,out)&&out.size()==2&&out.at(a)&&!out.at(b));
    assert(out.at(a)->hp==r.hp&&out.at(a)->yaw==r.yaw&&out.at(a)->position==r.position&&
           out.at(a)->custom_name==r.custom_name&&out.at(a)->effects==r.effects);
    std::ostringstream roundtrip;write_row(roundtrip,a,out.at(a));assert(roundtrip.str()==live.str());
    for(const auto& bad:{std::string("OC_WILD_13\n"),
            header+"2\n"+live.str()+live.str(),header+"99\n"+live.str(),
            header+"1\n"+live.str()+"trailing",header+"1\n"+defeated.str().substr(0,defeated.str().size()-1),
            header+"50000\n",header+"1\n4899 70 -2365 2\n",header+"1\n4899 70 -2365 0 x\n",
            header+"1\n"+std::string(row_limit+1,'x')+"\n",header+"1\n2147483647 70 0 0\n"}){
        std::istringstream invalid(bad);
        assert(!read(invalid,out)&&out.size()==2&&out.at(a)&&!out.at(b));
    }
    r.kind=0;assert(!valid(a,r));
    r.kind=witch_kind;r.position.x+=260;assert(!valid(a,r));
    r.position=t;r.hp=0;assert(!valid(a,r));
    r.hp=18;r.compound_id=1;assert(!valid(a,r));
    assert(!valid_key({0,Config::world_max_y,0}));
    std::cout<<"PASS 240 day/night/retreat boundaries, actual entrance predicates, exact live/tombstone saves, malformed fail-closed\n";
}
