#include "mobs/Stone_Borer_Release.h"
#include "mobs/Wild_Mob_Save.h"
#include <array>
#include <cassert>
#include <iostream>
#include <optional>
#include <sstream>

Block_Registry::Block_Registry(){m_properties.resize(1024);}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types v)const{return get_properties(static_cast<Block_ID>(v));}
const Block_Properties& Block_Registry::get_properties(Block_ID v)const{return m_properties.at(v);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}

int main(){
    using namespace Stone_Borer_Release;
    using B=Block_Types;
    using S=Cell_Status;
    using V=glm::ivec3;
    const V origin{-32,64,31}; // footprint in one section, support across a Y section boundary
    const V support=origin-V{0,1,0};
    Block_Properties stone{};
    stone.is_solid=true;stone.state=Block_State::Solid;
    stone.mesh_type=Block_Mesh_Type::Solid;stone.shape=Block_Shape::None;
    Block_Properties slab=stone;slab.mesh_type=Block_Mesh_Type::Shaped;slab.shape=Block_Shape::Slab;
    Block_Properties no{};
    auto props=[&](B id)->const Block_Properties&{
        if(id==B::Stone)return stone;
        if(id==B::Cobblestone)return slab; // fixture shape, not an assertion about registry contents
        return no;
    };
    std::array<std::optional<B>,2> cells{B::Air,B::Stone};
    unsigned reads=0;
    auto read=[&](V p){
        ++reads;
        assert(p==origin||p==support); // no fallback scan or speculative chunk access
        return cells[p==origin?0:1];
    };
    assert(check_cell(origin,read,props)==S::Ready&&reads==2);
    reads=0;cells[0]=B::Water;assert(check_cell(origin,read,props)==S::Skip&&reads==1);
    reads=0;cells[0]=B::Stone;assert(check_cell(origin,read,props)==S::Skip&&reads==1);
    reads=0;cells[0].reset();assert(check_cell(origin,read,props)==S::Retry&&reads==1);
    reads=0;cells[0]=B::Air;cells[1].reset();assert(check_cell(origin,read,props)==S::Retry&&reads==2);
    for(auto ground:{B::Air,B::Water,B::Cobblestone}){
        reads=0;cells[1]=ground;
        assert(check_cell(origin,read,props)==S::Skip&&reads==2);
    }
    reads=0;
    assert(check_cell({origin.x,Config::world_min_y,origin.z},read,props)==S::Skip&&reads==0);
    assert(check_cell({origin.x,Config::world_max_y+1,origin.z},read,props)==S::Skip&&reads==0);
    assert(check_cell({-8'000'001,origin.y,origin.z},read,props)==S::Skip&&reads==0);

    using namespace Wild_Mob_Save;
    static_assert(stone_borer_kind_id==15&&heathwatch_weaver_kind_id==14&&retired_guard_kind==13&&dune_worn_kind_id==16&&rime_archer_kind_id==17&&mine_spinner_kind_id==18&&bird_rider_kind_id==19&&storm_rider_kind_id==20&&storm_omen_kind_id==21&&heathwatch_guard_kind_id==23&&hostile_kind_count==24);
    assert(!valid_hostile_kind(13)&&valid_hostile_kind(14)&&valid_hostile_kind(15)&&valid_hostile_kind(16)&&valid_hostile_kind(17)&&valid_hostile_kind(18)&&valid_hostile_kind(19)&&valid_hostile_kind(20)&&!valid_hostile_kind(21)&&!valid_hostile_kind(22)&&valid_hostile_kind(23)&&!valid_hostile_kind(24));
    Record borer;
    borer.group=Group::Hostile;borer.kind=stone_borer_kind_id;borer.tier=2;borer.hp=6.f;
    borer.position=glm::vec3(origin)+glm::vec3(.5f,0.f,.5f);
    Record retired=borer;retired.kind=13;
    for(int format:{9,10}){
        std::stringstream file;
        file<<(format==9?v9_magic:magic)<<'\n';
        write(file,borer,format);write(file,retired,format);
        Store sleeping;
        sleeping.load(file,valid_equipment);
        assert(sleeping.count()==1);
        auto far=borer;far.position+=glm::vec3(512,0,0);
        sleeping.add(far);
        unsigned visited=0;
        assert(sleeping.any_nearby(borer.position,local_radius,[&](const Record& r){
            ++visited;return r.kind==stone_borer_kind_id&&r.position==borer.position;
        }));
        assert(visited==1);
        assert(!sleeping.any_nearby(borer.position+glm::vec3(256,0,0),local_radius,[&](const Record&){
            ++visited;return true;
        }));
        assert(visited==1);
        assert(sleeping.wake(borer.position,1.f,1,[&](const Record& r){
            assert(r.position==borer.position&&r.kind==15&&r.hp==6.f);
            return true;
        })==1);
        assert(!sleeping.any_nearby(borer.position,local_radius,[&](const Record&){return true;}));
    }
    std::cout<<"PASS: exact two-cell resident rock support policy, retry vs skip, hostile ID15 sleep/save/wake, retired13 remains rejected, bounded near-record scan\n";
}
