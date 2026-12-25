#include "world/blocks/Container_Session.h"
#include "world/blocks/Block_Entity_Store.h"
#include "world/blocks/Chest_Visual.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using E=Block_Entity_Type;namespace fs=std::filesystem;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Item_Stack named(int n){Item_Stack s{B::Stone,n};s.custom_name="Paired drag";return s;}
static void put(Inventory& i,size_t slot,Item_Stack item){i.set_carried_stack(std::move(item));i.click_panel_slot(slot);ck(!i.has_carried_stack(),"empty player slot");}
static void initial(Inventory& i,Block_Entity& a,Block_Entity& b){
    i.set_mode(Game_Mode::Survival);a.paired_dx=1;b.paired_dx=-1;
    a.slots[0]=named(63);b.slots[0]=named(11);b.slots[5]={B::Gold_Ingot,3};
}
static void verify(const Inventory& i,const Block_Entity& a,const Block_Entity& b){
    auto check=[](const Item_Stack& s,int n){ck(s.type==B::Stone&&s.count==n&&s.custom_name=="Paired drag","exact named stack");};
    check(b.slots[1],3);check(a.slots[0],64);check(i.get_panel_slot(0),3);
    check(a.slots[1],1);check(i.get_panel_slot(1),1);check(b.slots[2],1);check(i.get_panel_slot(9),1);
    ck(b.slots[0].is_empty()&&b.slots[5].type==B::Gold_Ingot&&b.slots[5].count==3&&a.paired_dx==1&&b.paired_dx==-1&&!i.has_carried_stack(),"sources, pair and incompatible control");
    std::cout<<"PASS left3+1+3 across pair/bag, right1+1+1, normal single1, exact named items saved\n";
}
static void native(){
    Inventory i;auto a=Block_Entity::make(E::Chest),b=Block_Entity::make(E::Chest);initial(i,a,b);
    Container_Session ui;ui.open(b);ui.click_slot(0,i,&a);
    std::array<size_t,6> l{1,27,54,1,5,999};
    const auto preview=ui.plan_drag(l,i,&a,false);ck(preview.total==7&&preview.at(1)==3&&preview.at(27)==1&&preview.at(54)==3&&ui.get_carried().count==11&&a.slots[0].count==63,"read-only preview");
    ck(ui.distribute_owned(l,i,&a,false)==7&&ui.get_carried().count==4,"left");
    std::array<size_t,4> r{28,55,2,28};ck(ui.distribute_owned(r,i,&a,true)==3&&ui.get_carried().count==1,"right");
    ui.click_slot(54+9,i,&a);ck(ui.close(i),"close");verify(i,a,b);
    for(auto kind:{E::Chest,E::Signal_Chest,E::Hopper,E::Copper_Dispenser,E::Copper_Dropper,E::Copper_Assembler,E::Crafting_Table,E::Anchor_Vault,E::Rift_Coffer,E::Pack_Donkey,E::Pack_Llama}){
        Inventory bag;bag.set_mode(Game_Mode::Survival);auto owner=Block_Entity::make(kind);ui.open(owner);
        if(kind==E::Copper_Assembler)owner.assembler_mask=2;
        put(bag,27,named(5));ui.click_slot(owner.slots.size()+27,bag);
        std::array<size_t,4> order{0,1,owner.slots.size(),0};
        const auto expected=kind==E::Copper_Assembler?4:3;
        ck(ui.distribute_owned(order,bag,&owner,false)==expected,"ordinary owners and alias");
        ck(kind==E::Copper_Assembler?owner.slots[1].is_empty():owner.slots[1].count==1,"disabled remains empty");
        ck(ui.close(bag),"close owner");
    }
    {
        Inventory bag;bag.set_mode(Game_Mode::Survival);auto coffer=Block_Entity::make(E::Rift_Coffer);ui.open(coffer);
        put(bag,0,{B::Rift_Coffer,1});ui.click_slot(coffer.slots.size(),bag);
        ck(!ui.drag_target(0,bag)&&ui.drag_target(coffer.slots.size()+1,bag),"never nest coffer");
        const std::array<size_t,2> order{0,coffer.slots.size()+1};
        ck(ui.distribute_owned(order,bag,nullptr,true)==1&&coffer.slots[0].is_empty()&&bag.get_panel_slot(1).type==B::Rift_Coffer,"coffer player-only");
        ck(ui.close(bag),"close coffer");
    }
    for(auto kind:{E::Furnace,E::Anvil,E::Infusion_Station,E::Enchanting_Table}){
        Inventory bag;bag.set_mode(Game_Mode::Survival);auto owner=Block_Entity::make(kind);ui.open(owner);put(bag,0,named(5));ui.click_slot(owner.slots.size(),bag);
        ck(!ui.drag_target(0,bag)&&!ui.drag_target(owner.slots.size()+1,bag),"specialized menu excluded");
        ck(ui.close(bag),"close special");
    }
    std::cout<<"PASS eleven ordinary owners, disabled assembler, nested coffer blocked, four specialized owner controls and exact preview\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1];const auto root=fs::path(argv[2]);if(mode=="native"){native();return 0;}
    World_File f(root/"world.json");World_Generator g("Classic",31337,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    const auto be=root/("block_entities_"+key+".json");const glm::ivec3 p{16,7,13},q{17,7,13};
    if(mode=="verify"){Block_Entity_Map map;ck(Block_Entity_Store::load(be,map)&&map.contains(p)&&map.contains(q),"paired owners");std::ifstream in(root/"inventory.txt");ck(bool(in),"bag save");Inventory i;i.deserialize(std::string((std::istreambuf_iterator<char>(in)),{}));verify(i,map.at(p),map.at(q));return 0;}
    ck(mode=="seed"&&fs::create_directories(root),"fresh");World_Settings s;s.name="Container Drag";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=16.5f;s.player_y=7;s.player_z=16.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"world");
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
    grid.set(p.x,p.y,p.z,B::Chest);grid.set_meta(p.x,p.y,p.z,Chest_Visual::pair(0,0,true,false));grid.set(q.x,q.y,q.z,B::Chest);grid.set_meta(q.x,q.y,q.z,Chest_Visual::pair(0,0,true,true));ck(f.save_chunk(0,0,0,key,grid)&&f.flush_chunks(key),"section");
    Inventory i;auto a=Block_Entity::make(E::Chest),b=Block_Entity::make(E::Chest);initial(i,a,b);
    Block_Entity_Map map;map.emplace(p,std::move(a));map.emplace(q,std::move(b));ck(Block_Entity_Store::save(be,map),"owners");std::ofstream out(root/"inventory.txt");out<<i.serialize();ck(bool(out),"inventory");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
