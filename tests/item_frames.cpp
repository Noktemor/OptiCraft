#include "world/decoration/Item_Frames.h"
#include <cassert>
#include <sstream>

Block_Registry::Block_Registry(){
    m_properties.resize(1024);
    for(auto b:{Block_Types::Stone,Block_Types::Iron_Helmet,Block_Types::Rift_Coffer,Block_Types::Item_Frame})
        m_properties[unsigned(b)].name="Known";
    m_properties[unsigned(Block_Types::Iron_Helmet)].max_durability=165;
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types t)const{return m_properties.at(unsigned(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}

int main(){
    using B=Block_Types;
    Item_Frames frames;
    assert(frames.place({0,81,0},2)&&!frames.place({0,81,0},2));
    assert(!Item_Frames::face({0,1,0}));
    assert(Item_Frames::face({0,0,1})==2);
    assert(frames.frames()[0].cell()==glm::ivec3(0,81,1));
    assert(frames.comparator_signal({0,81,0},{0,0,1})==0);
    assert(!frames.comparator_signal({0,81,0},{0,0,-1}));
    assert(!frames.comparator_signal({0,81,1},{0,0,1}));
    const glm::vec3 eye{.5f,81.5f,3.0f};
    const auto hit=frames.aim(eye,{0,0,-1},3);
    assert(hit&&hit->index==0&&hit->distance<2.f);
    assert(!frames.aim({.95f,81.5f,3},{0,0,-1},3));
    assert(!frames.aim({.5f,81.5f,-1},{0,0,1},3)); // wall side can never aim
    Item_Stack original{B::Iron_Helmet,1,53};
    original.custom_name="Steel";original.enchant_protection=3;
    assert(frames.display(0,original)&&!frames.display(0,original));
    for(int i=0;i<11;++i){
        assert(frames.comparator_signal({0,81,0},{0,0,1})==(i%8)+1);
        assert(frames.rotate(0));
    }
    assert(frames.frames()[0].angle==3);
    assert(!frames.take(0,[](const auto&){return false;}));
    auto blocked=frames.audit({0,81,0},[](const auto&){return true;},[](const auto&){return false;});
    assert(!blocked&&frames.frames().size()==1&&frames.frames()[0].item.damage==53);
    std::array<Item_Stack,Coffer_Payload::slots> contents{};contents[19]={B::Stone,37};Item_Stack coffer;
    assert(Coffer_Payload::pack(contents,coffer));
    assert(frames.place({2,81,0},1)&&frames.display(1,coffer));
    std::stringstream saved;frames.write(saved);
    Item_Frames restored;assert(saved&&restored.read(saved)&&restored.frames().size()==2);
    const auto& item=restored.frames()[0].item;
    assert(item.damage==53&&item.custom_name=="Steel"&&item.enchant_protection==3&&restored.frames()[0].angle==3);
    assert(Coffer_Payload::equal(restored.frames()[1].item,coffer));
    assert(restored.comparator_signal({0,81,0},{0,0,1})==4);
    assert(restored.comparator_signal({2,81,0},{1,0,0})==1);
    Item_Frames alternate=restored;
    assert(alternate.erase(0)&&alternate.comparator_signal({2,81,0},{1,0,0})==1);
    assert(!alternate.comparator_signal({0,81,0},{0,0,1}));
    assert(alternate.place({-8,81,-2},3)); // index reorder on out-of-order placement
    assert(alternate.comparator_signal({-8,81,-2},{-1,0,0})==0);
    assert(alternate.comparator_signal({2,81,0},{1,0,0})==1);
    assert(restored.take(0,[](const auto& x){return x.type==B::Iron_Helmet;}));
    assert(restored.frames()[0].angle==0&&restored.frames()[0].item.is_empty());
    std::stringstream bad("OPTICRAFT_ITEM_FRAMES 1\n1\n0 81 0 2 8 -\n");
    assert(!restored.read(bad)&&restored.frames().size()==2);
    unsigned published=0;
    const auto count=restored.audit({0,81,0},[](const auto&){return true;},[&](const auto&){++published;return true;});
    assert(published==2&&count==2&&restored.frames().empty());
}
