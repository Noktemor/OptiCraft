#include "entities/player/Inventory.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;namespace fs=std::filesystem;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Item_Stack named(int count){Item_Stack s{B::Stone,count};s.custom_name="Spread me";return s;}
static void put(Inventory& i,size_t slot,Item_Stack item){i.set_carried_stack(std::move(item));i.click_panel_slot(slot);ck(!i.has_carried_stack(),"empty fixture target");}
static void initial(Inventory& i){
    i.set_mode(Game_Mode::Survival);
    put(i,0,named(11));put(i,4,named(63));put(i,5,{B::Gold_Ingot,3});
}
static void verify(const Inventory& i){
    for(auto [idx,n]:std::array<std::pair<size_t,int>,7>{{{1,3},{2,3},{4,64},{9,1},{10,1},{11,1},{12,1}}}){
        const auto s=i.get_panel_slot(idx);
        ck(s.type==B::Stone&&s.count==n&&s.custom_name=="Spread me","exact distributed payload");
    }
    ck(i.get_panel_slot(0).is_empty()&&i.get_panel_slot(5).type==B::Gold_Ingot&&i.get_panel_slot(5).count==3&&!i.has_carried_stack(),"source, incompatible and cursor");
    std::cout<<"PASS left3+1+3, right1+1+1, single1, exact name, full limit and incompatible retained\n";
}
static void native(){
    Inventory i;initial(i);i.click_panel_slot(0);
    const std::array<size_t,6> left{1,4,2,1,5,99};
    const auto preview=i.plan_owned_drag(left,false);ck(preview.total==7&&preview.counts[1]==3&&preview.counts[4]==1&&preview.counts[2]==3&&i.get_carried_stack().count==11&&i.get_panel_slot(1).is_empty(),"read-only exact preview");
    ck(i.distribute_owned(left,false)==7&&i.get_carried_stack().count==4,"left remaining");
    const std::array<size_t,4> right{9,10,11,9};
    ck(i.distribute_owned(right,true)==3&&i.get_carried_stack().count==1,"right no repeat");
    i.click_panel_slot(12);verify(i);
    Inventory saved;saved.deserialize(i.serialize());verify(saved);
    Inventory craft;craft.set_mode(Game_Mode::Survival);craft.set_carried_stack(named(5));
    const std::array<size_t,3> targets{Inventory::k_panel_slot_count,Inventory::k_panel_slot_count+1,27};
    ck(craft.distribute_owned(targets,false)==3&&craft.get_craft_slot(0).count==1&&craft.get_craft_slot(1).count==1&&craft.get_hotbar_slot(0).count==1&&craft.get_carried_stack().count==2,"craft and hotbar equal floor/remainder");
    const std::array<size_t,4> too_many{0,1,2,3};
    ck(craft.distribute_owned(too_many,false)==2&&craft.get_panel_slot(0).count==1&&craft.get_panel_slot(1).count==1&&craft.get_panel_slot(2).is_empty(),"target cap by cursor size");
    craft.set_mode(Game_Mode::Creative);craft.set_carried_stack(named(5));ck(craft.distribute_owned(targets,true)==0,"creative excluded");
    std::cout<<"PASS preview nonmutating, duplicate invalid ignored, craft input/hotbar, low count cap, creative excluded\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=fs::path(argv[2]);const std::string mode=argv[1];if(mode=="native"){native();return 0;}
    if(mode=="verify"){std::ifstream in(root/"inventory.txt");ck(bool(in),"saved inventory");Inventory i;i.deserialize(std::string((std::istreambuf_iterator<char>(in)),{}));verify(i);return 0;}
    ck(mode=="seed"&&fs::create_directories(root),"fresh");
    World_Settings s;s.name="Inventory Drag";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=16.5f;s.player_y=7;s.player_z=16.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);
    World_File f(root/"world.json");ck(f.save(s),"world");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);ck(f.save_chunk(0,0,0,key,grid)&&f.flush_chunks(key),"floor");
    Inventory i;initial(i);std::ofstream out(root/"inventory.txt");out<<i.serialize();ck(bool(out),"inventory");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
