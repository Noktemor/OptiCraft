#include "world/blocks/Block_Shapes.h"
#include "world/blocks/Copper_Wire_Shape.h"
#include "world/logic/Copper_Wire_Topology.h"
#include <cassert>
#include <map>

using B=Block_Types;
Block_Registry::Block_Registry(){
    m_properties.resize(1400);
    auto& stone=m_properties[unsigned(B::Stone)];
    stone.is_solid=stone.is_opaque=true;
    m_properties[unsigned(B::Copper_Wire)].shape=Block_Shape::Wire;
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B b)const{return m_properties.at(unsigned(b));}

int main(){
    using K=std::array<int,3>;
    using namespace Copper_Wire_Topology;
    const auto key=[](glm::ivec3 p){return K{p.x,p.y,p.z};};
    std::map<K,std::pair<B,uint8_t>> cells;
    const auto put=[&](glm::ivec3 p,B t,uint8_t m=0){cells[key(p)]={t,m};};
    const auto type=[&](glm::ivec3 p){const auto i=cells.find(key(p));return i==cells.end()?B::Air:i->second.first;};
    const auto metadata=[&](glm::ivec3 p){const auto i=cells.find(key(p));return i==cells.end()?uint8_t(0):i->second.second;};
    const glm::ivec3 p{31,31,31};
    const auto shape=[&](uint8_t m){return Copper_Wire_Shape::decode(wire_shape_meta(m,p,type,metadata));};
    assert(shape(0).arms==15u&&shape(dot_bit).arms==0u);
    for(int i=0;i<4;++i){
        cells.clear();put(p+cardinal[i],B::Copper_Wire);
        const unsigned expected=(i&1)?10u:5u;
        assert(shape(0).arms==expected&&shape(dot_bit).arms==expected);
        put(p+cardinal[(i+1)%4],B::Copper_Wire);
        assert(shape(0).arms==((1u<<i)|(1u<<((i+1)%4))));
    }
    cells.clear();put(p+glm::ivec3(1,0,0),B::Stone);put(p+glm::ivec3(1,1,0),B::Copper_Wire);
    assert(shape(0).arms==10u&&shape(0).rises==2u);
    for(auto t:{B(260),B(784),B(799)}){put(p+cardinal[1],t);assert(shape(0).rises==2u);}
    put(p+glm::ivec3(0,1,0),B::Stone);
    assert(shape(dot_bit).arms==0u&&shape(dot_bit).rises==0u);
    for(auto t:{B::Lectern,B::Lightning_Rod,B::Signal_Target,B::Signal_Chest,B::Record_Player,B::Tension_Hook,B::Echo_Sensor,B::Tuned_Echo}){
        cells.clear();put(p+cardinal[1],t);assert(shape(dot_bit).arms==10u);
    }
    cells.clear();put(p+cardinal[1],B::Repeater,Block_Meta::facing_north);
    assert(shape(dot_bit).arms==0u);
    put(p+cardinal[1],B::Repeater,Block_Meta::facing_east);
    assert(shape(dot_bit).arms==10u);
    put(p+cardinal[1],B::Observer,1);
    assert(shape(dot_bit).arms==10u);
    put(p+cardinal[1],B::Observer,3);
    assert(shape(dot_bit).arms==0u);
    cells.clear();put(p+glm::ivec3(0,1,0),B::Copper_Wire,1);
    assert(shape(1).arms==2u&&shape(1|dot_bit).arms==2u);
    Shape_Box boxes[16];
    for(unsigned mount=0;mount<6;++mount){
        assert(shape_boxes(Block_Shape::Rod,uint8_t(16|mount),boxes)==2);
        assert(boxes[1].lo[mount/2]==((mount&1)?.75f:0.f));
    }
    assert(shape_boxes(Block_Shape::Rod,0,boxes)==1);
    assert(shape_boxes(Block_Shape::Lectern,0,boxes)==3);
    assert(shape_boxes(Block_Shape::Lectern,4,boxes)==4);
}
