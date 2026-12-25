#include "core/game/World_Game_Rules.h"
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
struct Test_Policy {
    R::State state;Recipe_Knowledge::Ledger ledger;unsigned commits=0;
    Recipe_Craft_Notice notice(){return {this,[](void* self,const Recipe* recipe)noexcept{
        auto& t=*static_cast<Test_Policy*>(self);++t.commits;try{t.ledger.learn(recipe->name);}catch(...){}
    },{this,[](const void* self,const Recipe* recipe)noexcept{
        const auto& t=*static_cast<const Test_Policy*>(self);
        return !t.state.enabled(R::Rule::Limited_Crafting)||t.ledger.known(recipe->name);
    }}};}
};
static unsigned sticks(const Inventory& inv){unsigned n=0;inv.for_each_owned_stack([&](const Item_Stack& s){if(s.type==B::Stick)n+=s.count;});return n;}
static void native(const std::filesystem::path& root){
    ck(std::filesystem::create_directories(root),"fresh native");
    World_File f(root/"world.json");World_Settings s;
    ck(!s.game_rules.enabled(R::Rule::Limited_Crafting)&&s.game_rules.disabled==0,"default unrestricted");
    ck(s.game_rules.valid(),"valid default");
    for(unsigned mask:{0u,341u,1023u})for(bool limited:{false,true}){
        s.game_rules.disabled=mask;s.game_rules.set(R::Rule::Limited_Crafting,limited);ck(f.save(s),"save");
        World_Settings l;ck(f.load(l)&&l.game_rules.disabled==mask&&l.game_rules.enabled(R::Rule::Limited_Crafting)==limited,"exact independent flag");
    }
    ck(R::parse("doLimitedCrafting")==R::Rule::Limited_Crafting,"name");
    for(bool shift:{false,true}){
        Test_Policy t;t.state.set(R::Rule::Limited_Crafting,true);
        Inventory i;i.set_mode(Game_Mode::Survival);
        for(std::size_t n:{0u,2u}){i.set_carried_stack({B(57),2});i.click_craft_slot(n);}
        const auto guard=t.notice();
        ck(i.peek_craft_output(guard.policy).is_empty(),"unknown personal preview");
        if(shift)i.quick_craft_output(guard);else i.click_craft_output(guard);
        ck(!t.commits&&i.get_craft_slot(0).count==2&&i.get_craft_slot(2).count==2&&sticks(i)==0&&i.get_carried_stack().is_empty(),"no personal debit");
        ck(t.ledger.learn("stick"),"grant known");ck(i.peek_craft_output(guard.policy).type==B::Stick,"known preview");
        if(shift)i.quick_craft_output(guard);else i.click_craft_output(guard);
        ck(t.commits==(shift?2u:1u)&&i.get_craft_slot(0).count==(shift?0:1),"known personal consumed");
        ck(shift?sticks(i)==8:i.get_carried_stack().count==4,"known personal exact output");
    }
    for(bool shift:{false,true}){
        Test_Policy t;t.state.set(R::Rule::Limited_Crafting,true);
        Inventory i;i.set_mode(Game_Mode::Survival);
        auto e=Block_Entity::make(Block_Entity_Type::Crafting_Table);e.slots[0]={B(57),2};e.slots[3]={B(57),2};Container_Session ui;ui.open(e);
        const auto guard=t.notice();
        ck(ui.peek_crafting_output(guard.policy).is_empty(),"unknown table preview");
        if(shift)ui.quick_move(ui.get_output_slot_index(),i,nullptr,guard);else ui.click_slot(ui.get_output_slot_index(),i,nullptr,false,guard);
        ck(!t.commits&&e.slots[0].count==2&&e.slots[3].count==2&&sticks(i)==0&&ui.get_carried().is_empty(),"no table debit");
        t.state.set(R::Rule::Limited_Crafting,false);ck(ui.peek_crafting_output(guard.policy).type==B::Stick,"default unrestricted preview");
        if(shift)ui.quick_move(ui.get_output_slot_index(),i,nullptr,guard);else ui.click_slot(ui.get_output_slot_index(),i,nullptr,false,guard);
        ck(t.commits==(shift?2u:1u)&&e.slots[0].count==(shift?0:1)&&t.ledger.known("stick"),"known by unrestricted craft");
        ck(shift?sticks(i)==8:ui.get_carried().count==4,"exact table output");
    }
    // A dynamic survey-copy operation is distinct from static recipe knowledge.
    Test_Policy t;t.state.set(R::Rule::Limited_Crafting,true);
    Inventory bag;bag.set_mode(Game_Mode::Survival);auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);
    Item_Stack survey{k_filled_survey_map,1};survey.survey_id=38;table.slots[0]=survey;table.slots[1]={k_blank_survey_map,1};Container_Session ui;ui.open(table);
    auto n=t.notice();ck(ui.peek_crafting_output(n.policy).survey_id==38,"dynamic preview unaffected");ui.click_slot(ui.get_output_slot_index(),bag,nullptr,false,n);
    ck(ui.get_carried().survey_id==38&&!t.commits&&table.slots[1].is_empty(),"dynamic exact copy");
    std::cout<<"PASS flag defaults and six exact saves, normal/shift 2x2 and table restriction, dynamic recipe unchanged.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");const std::string mode=argv[1];const auto root=std::filesystem::path(argv[2]);
    if(mode=="native"){native(root);return 0;}
    World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    if(mode=="seed"){
        ck(std::filesystem::create_directories(root),"fresh seed");World_Settings s;s.name="Limited craft";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=16.5f;s.player_y=7.f;s.player_z=16.5f;s.game_rules.set(R::Rule::Mob_Spawning,false);ck(f.save(s),"world");
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)b.set(x,y,z,B::Stone);ck(f.save_chunk(0,0,0,key,b)&&f.flush_chunks(key),"floor");
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(16,7,16);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    if(mode=="seed"){
        ck(w.set_block_world(16,7,13,B::Crafting_Table),"table");auto* e=w.get_block_entity(16,7,13);ck(e,"entity");e->slots[0]={B(57),2};e->slots[3]={B(57),2};ck(w.save_all(),"table saved");return 0;
    }
    const int phase=mode=="verify-blocked"?0:mode=="verify-ordinary"?1:2;
    World_Settings s;ck(f.load(s)&&s.game_rules.enabled(R::Rule::Limited_Crafting)==(phase!=1),"saved rule");
    auto* e=w.get_block_entity(16,7,13);ck(e&&e->slots[0].count==2-phase&&e->slots[3].count==2-phase,"exact table debit");
    std::ifstream inv(root/"inventory.txt");ck(bool(inv),"inventory");std::string text{std::istreambuf_iterator<char>(inv),std::istreambuf_iterator<char>()};Inventory i;i.set_mode(Game_Mode::Survival);i.deserialize(text);ck(sticks(i)==unsigned(phase*4),"exact output persisted");
    Recipe_Knowledge::Ledger ledger;ck(ledger.open(root/Recipe_Knowledge::filename)&&ledger.known("stick")== (phase>0),"knowledge persisted");
    std::cout<<"PASS "<<mode<<" sticks "<<sticks(i)<<" table layers "<<e->slots[0].count<<"\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
