#include "mobs/Mobs_Update.h"
#include "mobs/Owned_Animal_Save.h"
#include "mobs/Fauna_Egg_Items.h"
#include "entities/player/Inventory.h"
#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <thread>
#include <stdexcept>
using B=Block_Types;using K=Aquatic::Kind;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Pet_Save::Record pet(K k,float hp,glm::vec3 p={10.5f,7,10.5f},bool seated=true,const char* name="Pet"){
    Pet_Save::Record r;r.kind=k;r.position=p;r.health=hp;r.state.tamed=true;r.state.sitting=seated;r.custom_name=name;return r;
}
static void native(Chunk_Manager&w){
    Dropped_Item_Manager drops;Inventory inv;inv.set_mode(Game_Mode::Survival);
    Mob_Player_View v;v.position={10.5f,7,13};v.survival=true;v.overworld=false;
    auto load=[&](Mobs_Update& owner,const Pet_Save::Record&r){
        std::ostringstream out;out<<Pet_Save::magic<<'\n';Pet_Save::write(out,r);ck(bool(out),"pet write");std::istringstream in(out.str());ck(owner.load_pets(in),"actual owner");
    };
    auto saved=[&](Mobs_Update& owner)->std::optional<Pet_Save::Record>{
        std::ostringstream out;owner.save_pets(out);std::istringstream in(out.str());std::string magic,line;std::getline(in,magic);if(!std::getline(in,line))return {};
        Pet_Save::Record r;std::istringstream row(line);ck(Pet_Save::read(row,r),"exact save");return r;
    };
    auto feed=[&](Mobs_Update& owner,B b){
        glm::vec3 dir(0,0,-1),eye;bool hit=false;
        for(float y:{.35f,.55f,.8f,1.f}){eye=v.position+glm::vec3(0,y,0);if(owner.aim(eye,dir,3.5f)>=0){hit=true;break;}}
        ck(hit,"actual pet aim");*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={b,2};
        Mob_Interact_Input in;in.right_click=true;in.block_targets_entity=true;in.survival=true;in.eye=eye;in.look_dir=dir;in.held_block=b;in.held_stack=inv.get_selected_stack();in.inventory=&inv;in.world=&w;in.player=v;in.blocked=[](auto){return false;};
        return owner.interact(in,drops);
    };
    using P=std::pair<B,int>;
    constexpr std::array<P,13> foods{{{B::Rotten_Flesh,4},{B::Raw_Porkchop,3},{B::Cooked_Porkchop,8},{B::Raw_Beef,3},{B::Cooked_Beef,8},{B::Raw_Chicken,2},{B::Cooked_Chicken,6},{B::Raw_Rabbit,2},{B::Cooked_Rabbit,5},{B::Raw_Mutton,2},{B::Cooked_Mutton,6},{B::Raw_Horse_Meat,3},{B::Cooked_Horse_Meat,8}}};
    for(K k:{K::Dog,K::Wolf})for(auto [b,points]:foods){
        Mobs_Update owner;load(owner,pet(k,1));
        ck(feed(owner,b).cancel_block_actions&&inv.get_selected_stack().count==1,"one meal consumed");
        const auto r=saved(owner);ck(r&&r->health==std::min(Aquatic::get(k).hp,1.f+points)&&r->state.sitting,"exact item-specific health");
        Status_Effects e;ck(e.deserialize(r->effects)&&e.empty(),"no player food affliction on pet");
    }
    {
        Mobs_Update owner;load(owner,pet(K::Wolf,Aquatic::get(K::Wolf).hp));feed(owner,B::Rotten_Flesh);
        ck(inv.get_selected_stack().count==2&&saved(owner)->state.love==0,"full sitting no debit");
    }
    {
        Mobs_Update owner;load(owner,pet(K::Wolf,Aquatic::get(K::Wolf).hp,{10.5f,7,10.5f},false));feed(owner,B::Rotten_Flesh);
        ck(inv.get_selected_stack().count==1&&saved(owner)->state.love==Pets::love_ticks,"full adult breeding food");
    }
    {
        Mobs_Update owner;ck(owner.spawn_from_egg(Fauna_Egg_Items::wolf,{10.5f,7,10.5f},w),"wild wolf");
        ck(!feed(owner,B::Rotten_Flesh).tamed_animal&&inv.get_selected_stack().count==2&&!saved(owner),"wild does not tame with meat");
    }
    {
        Mobs_Update owner;load(owner,pet(K::Cat,3));
        feed(owner,Puffer_Fish::item);ck(inv.get_selected_stack().count==2&&saved(owner)->health==3,"puffer refused");
        ck(feed(owner,B::Raw_Fish).cancel_block_actions&&inv.get_selected_stack().count==1&&saved(owner)->health==5,"safe fish heals two");
    }
    ck(!Aquatic::tame_food(K::Cat,Puffer_Fish::item)&&!Aquatic::breed_food(K::Cat,Puffer_Fish::item)&&!Aquatic::breed_food(K::Ocelot,Puffer_Fish::item)&&Aquatic::breed_food(K::Axolotl,Puffer_Fish::item),"species exclusions");
    ck(drops.get_items().empty(),"no duplicated food or rewards");
    std::cout<<"PASS 26 actual canine meals plus full, breeding, wild, pufferfish and feline healing controls.\n";
}
int main(int argc,char**argv)try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    ck(argc==3,"arguments");const std::string mode=argv[1];const auto root=std::filesystem::path(argv[2]);
    World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    if(mode=="seed"){
        ck(std::filesystem::create_directories(root),"fresh world");
        World_Settings s;s.name="Pet nutrition";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=10.5f;s.player_y=7;s.player_z=13.f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"world");
        Chunk_Block_Grid floor;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)floor.set(x,y,z,B::Stone);
        ck(f.save_chunk(0,0,0,key,floor)&&f.flush_chunks(key),"floor");
        std::ofstream out(root/"pets_superflat.txt");out<<Pet_Save::magic<<'\n';
        Pet_Save::write(out,pet(K::Dog,1,{10.5f,7,10.5f},true,"Rotten dog"));Pet_Save::write(out,pet(K::Wolf,1,{16.5f,7,10.5f},true,"Beef wolf"));Pet_Save::write(out,pet(K::Cat,3,{22.5f,7,10.5f},true,"Fish cat"));ck(bool(out),"owners");
        Inventory bag;bag.set_mode(Game_Mode::Survival);for(auto [i,b]:std::initializer_list<std::pair<int,B>>{{0,B::Rotten_Flesh},{1,B::Cooked_Beef},{2,B::Raw_Fish}})*bag.get_panel_slot_mutable(Inventory::k_panel_hotbar_start+i)={b,2};
        std::ofstream inventory(root/"inventory.txt");inventory<<bag.serialize();ck(bool(inventory),"inventory");
    }else{
        std::ifstream in(root/"pets_superflat.txt");unsigned count=0;
        ck(Owned_Animal_Save::read_all(in,[&](const Pet_Save::Record&r){
            ++count;ck(r.state.tamed&&r.state.sitting,"protected owner state");
            if(r.custom_name=="Rotten dog")ck(r.kind==K::Dog&&r.health==5,"rot flesh +4");
            else if(r.custom_name=="Beef wolf")ck(r.kind==K::Wolf&&r.health==9,"cooked beef +8");
            else if(r.custom_name=="Fish cat")ck(r.kind==K::Cat&&r.health==5,"raw fish +2");
            else ck(false,"unexpected owner");
        },[](const auto&){}),"saved owners");ck(count==3,"three owners retained");
        std::ifstream bagin(root/"inventory.txt");Inventory bag;bag.set_mode(Game_Mode::Survival);bag.deserialize(std::string((std::istreambuf_iterator<char>(bagin)),{}));
        for(auto [i,b]:std::initializer_list<std::pair<int,B>>{{0,B::Rotten_Flesh},{1,B::Cooked_Beef},{2,B::Raw_Fish}}){const auto item=bag.get_panel_slot(Inventory::k_panel_hotbar_start+i);ck(item.type==b&&item.count==1,"one actual item per owner");}
        std::cout<<"PASS three pet health values and exact inventory consumption persisted.\n";return 0;
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(10,7,13);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");native(w);return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
