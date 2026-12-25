#include "entities/player/Inventory.h"
#include "world/decoration/Armor_Stand_Mesh.h"
#include "world/decoration/Armor_Stands.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <iostream>
#include <sstream>
#include <stdexcept>
using B=Block_Types;namespace T=Trophy_Head;
static void ck(bool b,const char* why){if(!b)throw std::runtime_error(why);}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    unsigned faces=0;
    for(auto type:{T::zombie,T::skeleton,B::Carved_Pumpkin}){
        Inventory inv;inv.set_mode(Game_Mode::Survival);inv.set_carried_stack({type,3});
        inv.click_armor_slot(0);ck(inv.get_armor_slot(0).type==type&&inv.get_armor_slot(0).count==1&&inv.get_carried_stack().count==2,"one head from stack");
        inv.click_armor_slot(0);ck(inv.get_armor_slot(0).count==1&&inv.get_carried_stack().count==2,"no merging in head slot");
        inv.click_armor_slot(1);ck(inv.get_armor_slot(1).is_empty()&&inv.get_carried_stack().count==2,"no wrong slot");
        ck(inv.armor_points()==0,"cosmetic no armor points");inv.damage_armor(1000);ck(inv.get_armor_slot(0).type==type&&inv.get_armor_slot(0).damage==0,"no durability consumption");
        Inventory saved;saved.set_mode(Game_Mode::Survival);saved.deserialize(inv.serialize());ck(saved.get_armor_slot(0).type==type&&saved.get_armor_slot(0).count==1,"inventory saved");
        // Empty ordinary slot or dispenser can accept one; occupied slot refuses.
        Inventory equipped;equipped.set_mode(Game_Mode::Survival);Item_Stack stack{type,2};
        ck(equipped.equip_armor_from(stack)&&stack.count==1&&!equipped.equip_armor_from(stack),"single automatic equip");
        Armor_Stands stands;ck(stands.place({0,65,0},0),"stand");Item_Stack head{type,2};
        ck(stands.equip_in_cell({0,66,0},head)&&head.count==1&&!stands.equip_in_cell({0,66,0},head),"stand transaction");
        std::stringstream wire;stands.write(wire);Armor_Stands copy;
        ck(copy.read(wire)&&copy.stands()[0].gear[0].type==type,"stand codec");
        ck(copy.take(0,0,[&](const Item_Stack& s){return s.type==type&&s.count==1;}),"stand removes one");
        for(const auto f:Armor_Stands::directions){
            Armor_Stand_Visual v;v.base={0,65,0};v.forward=f;v.packed_light=172;
            std::vector<Chunk_Vertex> vertices;Armor_Stand_Mesh::append(vertices,v);
            const auto start=vertices.size();vertices.clear();v.gear[0]=type;
            Armor_Stand_Mesh::append(vertices,v);
            ck(vertices.size()==start+36,"six full cube head faces, not generic helmet");
            constexpr int local[6]={Block_Face::pos_z,Block_Face::neg_z,Block_Face::pos_x,Block_Face::neg_x,Block_Face::pos_y,Block_Face::neg_y};
            const auto& props=get_block_props(type);
            for(unsigned i=0;i<6;++i){
                bool rotated=false;const auto uv=props.resolve_face_uv(local[i],0,rotated);
                const auto& a=vertices[start+i*6];const auto& b=vertices[start+i*6+2];
                ck(std::abs(a.u-uv.x)<1.e-6f&&std::abs(a.v-uv.y)<1.e-6f&&std::abs(b.u-uv.z)<1.e-6f&&std::abs(b.v-uv.w)<1.e-6f,"exact original face atlas UV");
                if(i==1)ck(glm::length(glm::vec3(a.nx,a.ny,a.nz)-f)<1.e-6f,"front follows stand orientation");
                ++faces;
            }
        }
    }
    ck(faces==72,"six faces * four directions * three heads");
    std::cout<<"PASS cosmetic player/stand slots, stacks, no damage, save/reload and 72 exact face mappings.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
