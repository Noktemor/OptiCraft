#include "world/blocks/Container_Session.h"
#include "world/blocks/Block_Entity_Store.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/crafting/Craft_Repair.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using E=Block_Entity_Type;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Item_Stack pick(int damage){return {B(92),1,damage};}
static void put(Inventory& i,size_t panel,Item_Stack item){i.set_carried_stack(std::move(item));i.click_panel_slot(panel);ck(!i.has_carried_stack(),"seed slot");}
static void craft(Inventory& i,size_t index,Item_Stack item){i.set_carried_stack(std::move(item));i.click_craft_slot(index);ck(!i.has_carried_stack(),"seed craft");}
static bool repaired(const Item_Stack& s){return s.type==B(92)&&s.count==1&&s.damage==118;}
static void native(){
    {
        Inventory i;i.set_mode(Game_Mode::Survival);craft(i,0,{B::Spruce_Planks,1});craft(i,2,{B::Spruce_Planks,1});put(i,27,{B::Stick,62});put(i,28,{B::Stick,60});
        Recipe_Craft_Notice deny;deny.policy.allowed=[](const void*,const Recipe*)noexcept{return false;};
        ck(!i.craft_output_hotbar(1,deny)&&i.get_craft_slot(0).count==1&&i.get_hotbar_slot(1).count==60,"limited crafting no debit");
        ck(!i.craft_output_hotbar(0)&&i.get_craft_slot(2).count==1&&i.get_hotbar_slot(0).count==62,"insufficient compatible capacity");
        int committed=0;Recipe_Craft_Notice allow;allow.context=&committed;allow.committed=[](void*p,const Recipe*)noexcept{++*static_cast<int*>(p);};
        ck(i.craft_output_hotbar(1,allow)&&i.get_hotbar_slot(1).count==64&&i.get_craft_slot(0).is_empty()&&i.get_craft_slot(2).is_empty()&&committed==1,"exact static recipe and notice");
    }
    {
        Inventory i;i.set_mode(Game_Mode::Survival);craft(i,0,pick(200));craft(i,1,pick(180));put(i,29,{B::Stone,1});
        ck(!i.craft_output_hotbar(2)&&i.get_craft_slot(0).damage==200&&i.get_craft_slot(1).damage==180,"personal incompatible no debit");
        ck(i.craft_output_hotbar(3)&&repaired(i.get_hotbar_slot(3))&&i.get_craft_slot(0).is_empty()&&i.get_craft_slot(1).is_empty()&&!i.has_carried_stack(),"personal transform exact");
    }
    {
        Inventory i;i.set_mode(Game_Mode::Survival);auto e=Block_Entity::make(E::Crafting_Table);Container_Session s;s.open(e);
        e.slots[0]=pick(200);e.slots[3]=pick(180);put(i,29,{B::Stone,1});
        ck(!s.take_crafting_hotbar(i,2)&&e.slots[0].damage==200&&e.slots[3].damage==180,"table incompatible no debit");
        ck(s.take_crafting_hotbar(i,3)&&repaired(i.get_hotbar_slot(3))&&e.slots[0].is_empty()&&e.slots[3].is_empty()&&!s.has_carried(),"table exact transform");
    }
    {
        Inventory i;i.set_mode(Game_Mode::Survival);i.add_xp(Inventory::xp_required_for_level(20));auto e=Block_Entity::make(E::Anvil);Container_Session s;s.open(e);
        e.slots[0]=pick(200);e.slots[1]={B::Iron_Ingot,2};put(i,29,{B::Stone,1});
        const auto o=s.anvil_offer();ck(o.payable(i.xp_level(),false)&&o.donor_count>0,"valid anvil offer");
        const auto stale=s.remember_anvil_display();++e.slots[0].damage;
        ck(!s.take_displayed_anvil_output(i,false,stale,3)&&i.xp_level()==20,"stale offer no debit");--e.slots[0].damage;
        const auto t=s.remember_anvil_display();ck(!s.take_displayed_anvil_output(i,false,t,2)&&i.xp_level()==20&&e.slots[0].damage==200&&e.slots[1].count==2,"anvil incompatible no cost");
        ck(s.take_displayed_anvil_output(i,false,t,3)&&Item_Stack_Transfer::same(i.get_hotbar_slot(3),o.result)&&e.slots[0].is_empty()&&e.slots[1].count==2-o.donor_count&&i.xp_level()==20-o.cost,"anvil exact cost donor output");
        ck(!s.take_displayed_anvil_output(i,false,t,3),"stale reuse no duplicate");
    }
    std::cout<<"PASS exact static/transform policy, compatible capacity, anvil stale/cost/donor and no duplicate.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[2]);const std::string mode=argv[1];if(mode=="native"){native();return 0;}
    const bool personal=mode.ends_with("personal"),anvil=mode.ends_with("anvil");World_File f(root/"world.json");World_Generator g("Classic",31337,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();const auto be=root/("block_entities_"+key+".json");const glm::ivec3 pos{16,7,13};
    if(mode.starts_with("verify")){
        std::ifstream in(root/"inventory.txt");ck(bool(in),"saved inventory");Inventory i;i.deserialize(std::string((std::istreambuf_iterator<char>(in)),{}));
        ck(i.get_hotbar_slot(2).type==B::Stone&&i.get_hotbar_slot(2).count==1,"incompatible target retained");
        if(personal){
            ck(repaired(i.get_hotbar_slot(3))&&i.get_hotbar_slot(0).is_empty()&&i.get_hotbar_slot(1).is_empty(),"personal exact result");
        }else{
            Block_Entity_Map map;ck(Block_Entity_Store::load(be,map),"saved station");auto it=map.find(pos);ck(it!=map.end(),"station owner");const auto& e=it->second;
            if(anvil){
                auto original=Block_Entity::make(E::Anvil);original.slots[0]=pick(200);original.slots[1]={B::Iron_Ingot,2};Container_Session s;s.open(original);const auto o=s.anvil_offer();
                ck(e.slots[0].is_empty()&&e.slots[1].count==2-o.donor_count&&Item_Stack_Transfer::same(i.get_hotbar_slot(3),o.result)&&i.xp_level()==20-o.cost,"anvil exact paid result");
            }else ck(repaired(i.get_hotbar_slot(3))&&e.slots[0].is_empty()&&e.slots[3].is_empty(),"workbench exact result");
        }
        std::cout<<"PASS actual "<<(personal?"personal":anvil?"anvil":"workbench")<<" computed output in requested hotbar and exact payment.\n";return 0;
    }
    ck(mode.starts_with("seed")&&std::filesystem::create_directories(root),"fresh");
    World_Settings s;s.name="Craft hotbar output";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=16.5f;s.player_y=7;s.player_z=16.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"world");
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
    if(!personal)grid.set(pos.x,pos.y,pos.z,anvil?B::Anvil:B::Crafting_Table);
    ck(f.save_chunk(0,0,0,key,grid)&&f.flush_chunks(key),"floor");
    Inventory i;i.set_mode(Game_Mode::Survival);put(i,29,{B::Stone,1});
    if(personal){put(i,27,pick(200));put(i,28,pick(180));}
    else{
        auto e=Block_Entity::make(anvil?E::Anvil:E::Crafting_Table);e.slots[0]=pick(200);
        if(anvil){e.slots[1]={B::Iron_Ingot,2};i.add_xp(Inventory::xp_required_for_level(20));}else e.slots[3]=pick(180);
        Block_Entity_Map map;map.emplace(pos,std::move(e));ck(Block_Entity_Store::save(be,map),"station seed");
    }
    std::ofstream out(root/"inventory.txt");out<<i.serialize();ck(bool(out),"inventory");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
