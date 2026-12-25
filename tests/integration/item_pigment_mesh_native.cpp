#include "world/decoration/Armor_Stand_Mesh.h"
#include "world/decoration/Item_Frame_Mesh.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/vulkan/entities/VulkanItemPipeline.h"
#include "rendering/vulkan/entities/FarItemVertex.h"
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    std::vector<Chunk_Vertex> mesh;std::vector<Item_Tint_Range> ranges;
    Armor_Stand_Visual stand;stand.base={0,8,0};stand.forward={0,0,-1};stand.packed_light=172;
    stand.gear={B::Leather_Helmet,B::Leather_Chestplate,B::Leather_Leggings,B::Leather_Boots};
    stand.pigments={0x01da2222u,0x01243cf0u,0u,0x01000000u};
    Armor_Stand_Mesh::append(mesh,stand,&ranges);
    ck(ranges.size()==3&&ranges[0].first==252&&ranges[0].count==144&&ranges[1].count==108&&ranges[2].count==72,"only colored gear ranges, fixed wood and ordinary leggings untouched");
    const size_t standEnd=mesh.size();
    Item_Frame_Visual frame;frame.center={0,9,2};frame.item=B::Leather_Helmet;frame.pigment=0x01ae33ebu;frame.item_uv=Leather_Visual::icon(frame.item,frame.pigment);ck(frame.item_uv.has_value(),"snapshot neutral UV");
    Item_Frame_Mesh::append(mesh,frame,&ranges);
    ck(ranges.size()==4&&ranges.back().first==standEnd+6&&ranges.back().count==6,"frame backing unchanged");
    const size_t frameEnd=mesh.size();
    Dropped_Item_Manager::Visual_Snapshot items;Dropped_Item_Manager::Visual_Item drop;
    drop.type=B::Leather_Boots;drop.count=1;drop.position={2,8,2};drop.light=201;drop.pigment=0x01aabbccu;items.items.push_back(drop);
    Dropped_Item_Manager::build_visual_mesh(mesh,items,1.f,&ranges);
    ck(ranges.size()==5&&ranges.back().first==frameEnd&&ranges.back().count==6&&Item_Tint::valid(ranges,mesh.size()),"one exact sprite range, all valid");
    size_t cursor=0;ck(Item_Tint::at(ranges,cursor,0)==0&&Item_Tint::at(ranges,cursor,252)==stand.pigments[0]&&Item_Tint::at(ranges,cursor,frameEnd)==drop.pigment,"monotonic sidecar");
    auto malformed=ranges;malformed[1].first=1;ck(!Item_Tint::valid(malformed,mesh.size()),"reject overlapping ranges");
    using namespace OptiCraft::Vulkan;
    ItemVertex a{},b{};a.pigment=0x01010101u;b.pigment=0x01010201u;
    ck(!ItemQuadIndexPlan<ItemVertex>::equal(a,b),"index compactor cannot weld different pigments");
    b.pigment=a.pigment;ck(ItemQuadIndexPlan<ItemVertex>::equal(a,b),"same pigment compacts normally");
    static_assert(sizeof(Chunk_Vertex)==36&&sizeof(FarItemVertex)==24&&sizeof(ItemVertex)==40);
    std::cout<<"PASS real stand/frame/drop geometry ranges; exact different color admission to index plan; Chunk_Vertex 36, FarItemVertex 24, ItemVertex 40.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
