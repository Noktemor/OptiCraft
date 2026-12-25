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
static void put(Inventory& i,size_t slot,Item_Stack item){i.set_carried_stack(std::move(item));i.click_panel_slot(slot);ck(!i.has_carried_stack(),"empty fixture target");}
static void initial(Inventory& i,Block_Entity& a,Block_Entity& b){
    i.set_mode(Game_Mode::Survival);a.paired_dx=1;b.paired_dx=-1;
    a.slots[0]={B::Stone,10};a.slots[1]={B::Stone,12};
    b.slots[0]={B::Stone,40};b.slots[1]={B::Stone,64};
    b.slots[2]={B::Stone,7};b.slots[2].custom_name="Paired name";
    put(i,27,{B::Stone,5});put(i,0,{B::Gold_Ingot,4});put(i,1,{B::Gold_Ingot,8});
}
static void verify(const Inventory& i,const Block_Entity& a,const Block_Entity& b){
    ck(a.slots[0].is_empty()&&a.slots[1].is_empty()&&b.slots[0].is_empty(),"both physical owners debited");
    ck(b.slots[1].type==B::Stone&&b.slots[1].count==64,"full source untouched");
    ck(b.slots[2].count==7&&b.slots[2].custom_name=="Paired name","name preserved");
    ck(a.paired_dx==1&&b.paired_dx==-1,"pair retained");
    ck(i.get_panel_slot(9).type==B::Stone&&i.get_panel_slot(9).count==64&&i.get_hotbar_slot(0).count==3,"precise output/remainder");
    ck(i.get_panel_slot(0).count==4&&i.get_panel_slot(1).count==8&&!i.has_carried_stack(),"slow clicks and cursor");
    std::cout<<"PASS both chest halves, original full64/named7 retained, player64/hotbar3, normal slow clicks\n";
}
static void native(){
    Inventory i;auto a=Block_Entity::make(E::Chest),b=Block_Entity::make(E::Chest);initial(i,a,b);
    Container_Session ui;ui.open(a);
    ck(ui.collect_source(0,i,&b)==&a.slots[0]&&ui.collect_source(a.slots.size(),i,&b)==&b.slots[0],"half identities");
    ui.click_slot(0,i,&b);ck(ui.collect_matching_owned(i,&b)==54&&ui.get_carried().count==64,"exact gather");
    ck(ui.collect_matching_owned(i,&b)==0,"full cursor");
    ui.click_slot(a.slots.size()+b.slots.size()+9,i,&b);ck(ui.close(i),"close");verify(i,a,b);
    // Same core operation for all ordinary storage owners and workbench inputs.
    for(auto kind:{E::Chest,E::Signal_Chest,E::Hopper,E::Copper_Dispenser,E::Copper_Dropper,E::Copper_Assembler,E::Crafting_Table,E::Anchor_Vault,E::Rift_Coffer,E::Pack_Donkey,E::Pack_Llama}){
        Inventory bag;bag.set_mode(Game_Mode::Survival);auto owner=Block_Entity::make(kind);ui.open(owner);
        owner.slots[0]={B::Stone,3};owner.slots[1]={B::Stone,5};put(bag,27,{B::Stone,4});
        if(kind==E::Copper_Assembler)owner.assembler_mask=2;
        ck(!ui.collect_source(Container_Session::k_output_slot,bag),"no output pointer");
        ui.click_slot(owner.slots.size()+27,bag); // pickup from player side
        bool disabled=kind==E::Copper_Assembler;
        ck(ui.collect_matching_owned(bag,&owner)==(disabled?3:8),"storage gather with aliased pair ignored");
        ck(owner.slots[0].is_empty()&&(disabled?owner.slots[1].count==5:owner.slots[1].is_empty()),"owner slots exact");
        ck(ui.close(bag),"return cursor");
    }
    for(auto kind:{E::Furnace,E::Anvil,E::Infusion_Station,E::Enchanting_Table,E::Record_Player,E::Scribe_Shelf}){
        Inventory bag;bag.set_mode(Game_Mode::Survival);auto owner=Block_Entity::make(kind);ui.open(owner);
        if(!owner.slots.empty())owner.slots[0]={B::Stone,5};
        ck(!ui.collect_source(0,bag)&&ui.collect_matching_owned(bag)==0,"specialized owner excluded");
        ck(ui.close(bag),"close special");
    }
    std::cout<<"PASS eleven ordinary owner types, player-side pickup, disabled slot, alias and six special-owner controls\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1];const auto root=fs::path(argv[2]);if(mode=="native"){native();return 0;}
    World_File f(root/"world.json");World_Generator g("Classic",31337,Dimension_Id::Superflat);
    g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    const auto be=root/("block_entities_"+key+".json");const glm::ivec3 p{16,7,13},q{17,7,13};
    if(mode=="verify"){
        Block_Entity_Map map;ck(Block_Entity_Store::load(be,map),"saved chest");ck(map.contains(p)&&map.contains(q),"both owners exist");
        std::ifstream in(root/"inventory.txt");ck(bool(in),"bag save");Inventory i;i.deserialize(std::string((std::istreambuf_iterator<char>(in)),{}));verify(i,map.at(p),map.at(q));return 0;
    }
    ck(mode=="seed"&&fs::create_directories(root),"fresh");
    World_Settings s;s.name="Container Collect";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=16.5f;s.player_y=7;s.player_z=16.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"world");
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
    grid.set(p.x,p.y,p.z,B::Chest);grid.set_meta(p.x,p.y,p.z,Chest_Visual::pair(0,0,true,false));
    grid.set(q.x,q.y,q.z,B::Chest);grid.set_meta(q.x,q.y,q.z,Chest_Visual::pair(0,0,true,true));
    ck(f.save_chunk(0,0,0,key,grid)&&f.flush_chunks(key),"section");
    Inventory i;auto a=Block_Entity::make(E::Chest),b=Block_Entity::make(E::Chest);initial(i,a,b);
    Block_Entity_Map map;map.emplace(p,std::move(a));map.emplace(q,std::move(b));ck(Block_Entity_Store::save(be,map),"owners");
    std::ofstream out(root/"inventory.txt");out<<i.serialize();ck(bool(out),"inventory");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
