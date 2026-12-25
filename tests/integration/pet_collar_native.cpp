#include "mobs/Mobs_Update.h"
#include "mobs/Pet_Collar.h"
#include "mobs/Fauna_Egg_Items.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <iostream>
using B=Block_Types;using K=Aquatic::Kind;using namespace std::chrono_literals;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char** argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    for(K k:{K::Dog,K::Wolf}){
        Mob base;ck(base.load(Aquatic::get(k).model)&&base.has_skeleton(),"base model");
        const auto bones=base.model_asset()->get_bones().size();
        const auto indices=base.model_asset()->get_index_count();
        for(unsigned color=0;color<16;++color){
            Mob model;ck(model.load(Pet_Collar::model(k,color))&&model.has_skeleton(),"collar model");
            auto m=model.model_asset();ck(m->get_bones().size()==bones&&m->get_index_count()==indices+180,"base rig and collar mesh");
            const auto& ranges=m->get_primitive_ranges();
            ck(ranges.size()==2&&ranges.back().material_name=="Pet_Collar"&&ranges.back().index_count==180,"separate collar texture material");
            ck(model.has_animation("Idle")==base.has_animation("Idle")&&model.has_animation("Walk")==base.has_animation("Walk"),"unchanged clips");
        }
    }
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"root");
    World_File f(root/"world.json");World_Settings s;s.seed=31337;s.generation_algorithm=9;s.dimension="superflat";ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,6,z,B::Stone);
    ck(f.save_chunk(0,0,0,g->get_storage_key(),c)&&f.flush_chunks(g->get_storage_key()),"floor");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto stop=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<stop){w.update_player_position(12,7,12);std::this_thread::sleep_for(8ms);}ck(w.is_chunk_loaded(0,0,0),"resident");
    Dropped_Item_Manager drops;Mob_Player_View p;p.position={10.5f,7.f,13.f};p.survival=true;p.overworld=false;
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    auto click=[&](Mobs_Update& owner,B item,int count){
        const glm::vec3 dir{0,0,-1};glm::vec3 eye{};bool aimed=false;
        for(float h:{.35f,.55f,.8f,1.f}){eye=p.position+glm::vec3(0,h,0);if(owner.aim(eye,dir,3.5f)>=0){aimed=true;break;}}
        ck(aimed,"aim pet");*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={item,count};
        Mob_Interact_Input in;in.right_click=true;in.block_targets_entity=true;in.survival=true;in.eye=eye;in.look_dir=dir;in.held_block=item;in.held_stack=inv.get_selected_stack();in.inventory=&inv;in.world=&w;in.player=p;in.blocked=[](auto){return false;};
        return owner.interact(in,drops);
    };
    auto load=[&](Mobs_Update& owner,const Pet_Save::Record& r){std::ostringstream o;o<<Pet_Save::magic<<'\n';Pet_Save::write(o,r);ck(bool(o),"pet write");std::istringstream i(o.str());ck(owner.load_pets(i),"pet load");};
    auto saved=[&](Mobs_Update& owner)->std::optional<Pet_Save::Record>{
        std::ostringstream o;owner.save_pets(o);std::istringstream s(o.str());std::string magic,line;std::getline(s,magic);if(!std::getline(s,line))return {};
        Pet_Save::Record q;std::istringstream row(line);ck(Pet_Save::read(row,q),"valid saved pet");return q;
    };
    {Mobs_Update wild;ck(wild.spawn_from_egg(Fauna_Egg_Items::wolf,{10.5f,7.f,10.5f},w),"wild wolf");
     click(wild,B(447),1);ck(inv.get_selected_stack().count==1&&!saved(wild),"wild dye not consumed");
     bool tamed=false;for(int i=0;i<100&&!tamed;++i){auto r=click(wild,B::Bone,1);tamed=r.tamed_animal;}
     ck(tamed&&saved(wild)&&saved(wild)->collar==Pet_Collar::default_color,"successful tame default red collar");
     wild.shutdown();}
    unsigned applied=0;
    for(K k:{K::Dog,K::Wolf}){
        Pet_Save::Record pet;pet.kind=k;pet.position={10.5f,7.f,10.5f};pet.health=Aquatic::get(k).hp;pet.state.tamed=true;pet.custom_name="Named pet";
        Mobs_Update tame;load(tame,pet);
        for(unsigned color=0;color<16;++color){
            const auto dye=B(447+color);
            ck(click(tame,dye,2).cancel_block_actions&&inv.get_selected_stack().count==1,"one dye consumed");
            auto r=saved(tame);ck(r&&r->collar==color&&r->custom_name==pet.custom_name&&r->health==pet.health,"exact saved color");
            ck(click(tame,dye,1).cancel_block_actions&&inv.get_selected_stack().count==1,"same dye not wasted");
            ++applied;
        }
        auto r=saved(tame);ck(r.has_value(),"saved record");
        Mobs_Update reload;load(reload,*r);ck(saved(reload)->collar==15,"reload color");
        reload.shutdown();tame.shutdown();
    }
    ck(drops.get_items().empty(),"no dye or collar duplication");
    std::cout<<"PASS "<<applied<<" real dye operations, wild rejection, tame red default, reload, and 32 skinned models.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
