#include "core/game/World_Game_Rules.h"
#include "world/crafting/Craft_Repair.h"
#include "world/logic/Copper_Assembler.h"
#include "world/crafting/Recipe_Knowledge.h"
#include "world/crafting/Recipe.h"
#include "world/blocks/Container_Session.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#include <stdexcept>
using B=Block_Types;namespace R=World_Game_Rules;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static const B pick=B(92);
static Item_Stack damaged(int damage){Item_Stack s{pick,1};s.damage=damage;return s;}
static bool repaired(const Item_Stack& s,int damage=118){return s.type==pick&&s.count==1&&s.damage==damage;}
static unsigned owned(const Inventory& inv){unsigned n=0;inv.for_each_owned_stack([&](const Item_Stack&s){if(repaired(s))++n;});return n;}
static void native(const std::filesystem::path&){
    std::array<Item_Stack,9> grid{};grid[0]=damaged(200);grid[8]=damaged(180);
    ck(repaired(*Craft_Repair::plan(grid)),"ordinary durability arithmetic");
    auto enchanted=damaged(150);enchanted.enchant_durability=1;enchanted.enchant_efficiency=3;enchanted.custom_name="Name";enchanted.anvil_work=3;Enchanting::commit_level(enchanted,Enchanting::Kind::Fading_Trace,1);
    grid[0]=enchanted;grid[8]=damaged(200);auto out=Craft_Repair::plan(grid);
    ck(out&&repaired(*out,38)&&!out->enchant_durability&&!out->enchant_efficiency&&out->custom_name.empty()&&!out->anvil_work&&Enchanting::level(*out,Enchanting::Kind::Fading_Trace)==1,"normalized repair and retained curse");
    grid[8].type=B(93);ck(!Craft_Repair::plan(grid),"mismatch");grid[8]=damaged(180);grid[8].count=2;ck(!Craft_Repair::plan(grid),"invalid stack");
    grid[8]=damaged(180);grid[1]={B::Stone,1};ck(!Craft_Repair::plan(grid),"extra ingredient");
    grid={};grid[0]=grid[1]={B::Rift_Airfoil,1};grid[0].damage=10;ck(!Craft_Repair::plan(grid),"dedicated gear excluded");
    const Recipe_Craft_Notice deny{nullptr,nullptr,{nullptr,[](const void*,const Recipe*)noexcept{return false;}}};
    for(bool shift:{false,true}){
        Inventory i;i.set_mode(Game_Mode::Survival);
        for(auto [n,d]:{std::pair<int,int>{0,200},{2,180}}){i.set_carried_stack(damaged(d));i.click_craft_slot(n);}
        ck(repaired(i.peek_craft_output(deny.policy)),"personal dynamic preview");
        if(!shift){i.set_carried_stack({B::Stone,1});i.click_craft_output(deny);ck(i.get_craft_slot(0).damage==200,"blocked cursor no debit");i.set_carried_stack({});}
        if(shift)i.quick_craft_output(deny);else i.click_craft_output(deny);
        ck(i.get_craft_slot(0).is_empty()&&i.get_craft_slot(2).is_empty()&&(shift?owned(i)==1:repaired(i.get_carried_stack())),"exact personal commit");
        Inventory j;j.set_mode(Game_Mode::Survival);
        auto e=Block_Entity::make(Block_Entity_Type::Crafting_Table);e.slots[0]=damaged(200);e.slots[8]=damaged(180);Container_Session ui;ui.open(e);
        ck(repaired(ui.peek_crafting_output(deny.policy)),"table dynamic preview");
        if(shift)ui.quick_move(ui.get_output_slot_index(),j,nullptr,deny);else ui.click_slot(ui.get_output_slot_index(),j,nullptr,false,deny);
        ck(e.slots[0].is_empty()&&e.slots[8].is_empty()&&(shift?owned(j)==1:repaired(ui.get_carried())),"exact table commit");
    }
    auto e=Block_Entity::make(Block_Entity_Type::Copper_Assembler);e.slots[0]=damaged(200);e.slots[8]=damaged(180);
    const auto match=[](auto const&)->const Recipe*{return nullptr;};
    ck(!Copper_Assembler::fire(e,match,[](auto){return false;})&&e.slots[0].damage==200&&e.slots[8].damage==180,"assembler refusal no debit");
    ck(Copper_Assembler::fire(e,match,[](auto results){return results.size()==1&&repaired(results[0]);})&&e.slots[0].is_empty()&&e.slots[8].is_empty(),"assembler exact commit");
    std::cout<<"PASS repair math, normalized enchantment, curse retained, invalid controls, four manual paths and assembler transaction.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");const std::string mode=argv[1];const auto root=std::filesystem::path(argv[2]);
    if(mode=="native"){native(root);return 0;}
    World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    if(mode=="seed"){
        ck(std::filesystem::create_directories(root),"fresh seed");World_Settings s;s.name="Craft repair";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=16.5f;s.player_y=7.f;s.player_z=16.5f;s.game_rules.set(R::Rule::Mob_Spawning,false);ck(f.save(s),"world");
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)b.set(x,y,z,B::Stone);ck(f.save_chunk(0,0,0,key,b)&&f.flush_chunks(key),"floor");
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(16,7,16);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    if(mode=="seed"){
        ck(w.set_block_world(16,7,13,B::Crafting_Table),"table");auto* e=w.get_block_entity(16,7,13);ck(e,"entity");e->slots[0]=damaged(200);e->slots[3]=damaged(180);ck(w.save_all(),"table saved");return 0;
    }
    auto* e=w.get_block_entity(16,7,13);ck(e&&e->slots[0].is_empty()&&e->slots[3].is_empty(),"two damaged inputs consumed");
    std::ifstream inv(root/"inventory.txt");Inventory i;i.set_mode(Game_Mode::Survival);i.deserialize(std::string((std::istreambuf_iterator<char>(inv)),{}));
    ck(owned(i)==1,"one repaired output saved");
    std::cout<<"PASS actual workbench repaired tool and consumed two damaged inputs.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
