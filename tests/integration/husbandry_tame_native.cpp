#include "mobs/Fauna_Spawn_Rules.h"
#include "mobs/Fauna_Egg_Items.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <iostream>
using B=Block_Types;using K=Aquatic::Kind;using namespace std::chrono_literals;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static std::vector<Wild_Mob_Save::Record> llamas(Mobs_Update& m){
    std::ostringstream out;m.save_wild(out);std::istringstream in(out.str());Wild_Mob_Save::Store store;store.load(in);
    std::vector<Wild_Mob_Save::Record> r;store.each([&](const auto&a){if(a.group==Wild_Mob_Save::Group::Fauna&&a.kind==unsigned(K::Llama))r.push_back(a);});return r;
}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    static_assert(unsigned(K::Llama)==16&&unsigned(K::Count)==17);
    ck(Atlas_Registry::get_instance().get_atlas("blocks_main")->has_sprite("oc_llama_egg"),"compiled atlas contains actual llama icon");
    const auto& st=Aquatic::get(K::Llama);
    ck(st.habitat==Aquatic::Habitat::Land&&st.hp==20&&st.height>=2.17f&&Aquatic::supports_lead(K::Llama),"species traits");
    for(unsigned n=0;n<unsigned(Biome_Id::Count);++n){
        const auto b=Biome_Id(n);ck(Fauna::fauna_biome(K::Llama,b)==(b==Biome_Id::Mountains||b==Biome_Id::High_Mountains||b==Biome_Id::Plateau||b==Biome_Id::Savanna),"natural biome restriction");
    }
    ck(Mobs_Update::is_spawn_egg(Fauna_Egg_Items::llama)&&get_block_props(Fauna_Egg_Items::llama).name=="Llama Spawn Egg","actual registry egg");
    Mob model;ck(model.load(st.model)&&model.has_skeleton()&&model.has_animation("Walk")&&model.has_animation("Idle")&&model.has_animation("Run"),"original rig");
    glm::vec3 lo,hi;ck(model.get_local_bounds(lo,hi)&&lo.y>=-.001f&&hi.y<=st.height+.01f,"model fits physical height");
    std::cout<<"llama GLB bounds "<<lo.x<<","<<lo.y<<","<<lo.z<<" .. "<<hi.x<<","<<hi.y<<","<<hi.z<<"\n";
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"root");
    World_File f(root/"world.json");World_Settings s;s.seed=31337;s.generation_algorithm=9;s.dimension="superflat";ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,6,z,B::Stone);
    c.set(20,8,20,B::Stone);
    ck(f.save_chunk(0,0,0,g->get_storage_key(),c)&&f.flush_chunks(g->get_storage_key()),"floor");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto stop=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<stop){w.update_player_position(12,7,12);std::this_thread::sleep_for(8ms);}ck(w.is_chunk_loaded(0,0,0),"resident");
    Mobs_Update m;Dropped_Item_Manager drops;
    ck(m.spawn_from_egg(Fauna_Egg_Items::llama,{10.5f,7.f,10.5f},w),"egg spawn");
    ck(!m.spawn_from_egg(Fauna_Egg_Items::llama,{20.5f,7.f,20.5f},w),"blocked tall volume refuses egg");
    Mob_Player_View p;p.position={10.5f,7.f,13.f};p.survival=true;p.overworld=false;
    auto r=llamas(m);ck(r.size()==1&&r[0].hp==20,"one valid wild owner");
    // Deterministic probability boundaries and consumption rules.
    Llama_Tame::State trial; Pets::State pet; float hp=20;
    ck(trial.step(1.3f,[]{return 0;})==Llama_Tame::Trial::Buck&&trial.temper==5,"zero temper bucks");
    trial.begin();ck(trial.step(1.3f,[]{return 4;})==Llama_Tame::Trial::Tamed,"roll below temper");
    trial.temper=0;ck(Llama_Tame::feed(trial,pet,hp,20,B::Wheat)&&trial.temper==3,"wheat temper");
    hp=8;ck(Llama_Tame::feed(trial,pet,hp,20,Hay_Bale::block)&&hp==18&&trial.temper==9,"hay healing");
    // Strict new save field and no hidden data loss through older writers.
    Wild_Mob_Save::Record wr;wr.group=Wild_Mob_Save::Group::Fauna;wr.kind=unsigned(K::Llama);wr.position={10,7,10};wr.hp=20;wr.llama_temper=42;
    std::ostringstream legacy;Wild_Mob_Save::write(legacy,wr,14);ck(!legacy,"legacy refuses loss of temperament");
    Wild_Mob_Save::Store sleeper;sleeper.add(wr);ck(sleeper.has_llama_temper(),"sleeping count");sleeper.remove_if([](const auto&){return true;});ck(!sleeper.has_llama_temper(),"counter removed");
    wr.kind=unsigned(K::Cat);ck(!Wild_Mob_Save::valid(wr),"temper cannot be attached to another species");
    wr.kind=unsigned(K::Llama);wr.llama_temper=101;ck(!Wild_Mob_Save::valid(wr),"invalid temper rejected");
    pet.tamed=true;pet.baby=4000;hp=20;ck(Llama_Tame::feed(trial,pet,hp,20,Hay_Bale::block)&&pet.baby==2200&&!pet.love,"juvenile growth");
    pet.baby=0;ck(Llama_Tame::feed(trial,pet,hp,20,Hay_Bale::block)&&pet.love==Pets::love_ticks,"adult hay breeding");
    ck(!Llama_Tame::feed(trial,pet,hp,20,Hay_Bale::block),"redundant food conserved");
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    const Mob_Blocked_Fn blocked=[](glm::vec3){return false;};
    auto interact=[&](Mobs_Update& owner,glm::vec3 pos,Block_Types item,int count){
        p.position=pos+glm::vec3(0,0,2.5f);
        glm::vec3 eye{};const glm::vec3 dir{0,0,-1};
        bool aimed=false;
        for(float h:{.7f,1.1f,1.6f}){
            eye=p.position+glm::vec3(0,h,0);
            if(owner.aim(eye,dir,3.f)>=0){aimed=true;break;}
        }
        if(!aimed)std::cerr<<"aim at "<<pos.x<<","<<pos.y<<","<<pos.z<<" from "<<p.position.x<<","<<p.position.y<<","<<p.position.z<<"\n";
        ck(aimed,"aim llama");
        *inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={item,count};
        Mob_Interact_Input in;in.right_click=true;in.block_targets_entity=true;in.survival=true;in.eye=eye;in.look_dir=dir;in.held_block=item;in.held_stack=inv.get_selected_stack();in.inventory=&inv;in.world=&w;in.player=p;in.blocked=blocked;
        return owner.interact(in,drops);
    };
    ck(interact(m,r[0].position,B::Wheat,2).cancel_block_actions&&inv.get_selected_stack().count==1,"one wheat consumed");
    ck(llamas(m)[0].llama_temper==3,"actual persisted temper");
    std::ostringstream saved;m.save_wild(saved);ck(saved.str().starts_with(Wild_Mob_Save::v16_magic),"new save version");
    Mobs_Update reopen;std::istringstream input(saved.str());reopen.load_wild(input);
    p.overworld=true;reopen.update_tick(.05f,p,w,drops);p.overworld=false;r=llamas(reopen);ck(r.size()==1&&r[0].llama_temper==3,"temper survives reload");
    // Repeated real mounts: at most 21 trials from any initial temper.
    unsigned attempts=0,tame_events=0;bool tamed=false;
    for(;attempts<21&&!tamed;++attempts){
        r=llamas(reopen);ck(r.size()==1,"one wild llama");
        auto result=interact(reopen,r[0].position,B::Air,0);ck(result.set_riding&&result.riding,"actual mount");
        p.position=result.player_position;
        const auto seat=p.position;
        for(int tick=0;tick<30;++tick){
            auto t=reopen.update_tick(.05f,p,w,drops);tame_events+=t.tamed_animal;if(t.set_player_position)p.position=t.player_position;
            auto frame=reopen.update_frame(.05f,p,blocked,w,&drops);if(frame.set_player_position)p.position=frame.player_position;
            if(!reopen.is_riding())break;
            ck(glm::distance(p.position,seat)<.01f,"mounted llama does not wander or teleport");
        }
        std::ostringstream owned;reopen.save_pets(owned);
        tamed=llamas(reopen).empty();
        if(tamed){ck(reopen.is_riding(),"successful rider stays mounted");reopen.request_dismount();auto frame=reopen.update_frame(.05f,p,blocked,w,&drops);ck(frame.set_riding&&!frame.riding&&frame.set_player_position,"safe dismount");p.position=frame.player_position;
            Mobs_Update pet_owner;std::istringstream pets(owned.str());ck(pet_owner.load_pets(pets),"tamed persistence");std::ostringstream round;pet_owner.save_pets(round);ck(round.str()==owned.str(),"owned llama exact roundtrip");
        }else ck(!reopen.is_riding()&&llamas(reopen)[0].llama_temper>r[0].llama_temper,"buck increases temper and dismounts");
    }
    ck(tamed&&tame_events==1,"bounded taming and exactly one real tame event");
    std::cout<<"PASS one tame milestone event, real mount trials, wheat/hay feed, temperament save/reload, safe buck/dismount, owned save ("<<attempts<<" mounts)\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
