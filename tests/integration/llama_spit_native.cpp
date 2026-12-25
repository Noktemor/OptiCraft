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
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    auto strike=[&](Mobs_Update& owner,glm::vec3 pos,bool credited=true){
        p.position=pos+glm::vec3(0,0,2.5f);const glm::vec3 dir{0,0,-1};glm::vec3 eye{};bool aimed=false;
        for(float h:{.7f,1.1f,1.6f}){eye=p.position+glm::vec3(0,h,0);if(owner.aim(eye,dir,3.f)>=0){aimed=true;break;}}
        ck(aimed,"aim llama");Mob_Interact_Input input;input.left_click=true;input.block_targets_entity=true;input.survival=true;input.eye=eye;input.look_dir=dir;input.uncredited_projectile=!credited;input.world=&w;input.player=p;input.inventory=&inv;owner.interact(input,drops);
    };
    ck(!drops.spawn_thrown({B::Snowball,1},{10,8,10},{1,0,0},true,4.f,false,false,Rime_Archer::Arrow_Mark::None,Arrow_Recovery::Normal,Ember_Arrow::Shot::None,true),"invalid spit damage rejected");
    for(int i=0;i<3;++i)m.update_tick(.05f,p,w,drops);ck(drops.get_items().empty(),"no unprovoked projectile");
    r=llamas(m);strike(m,r[0].position);
    ck(llamas(m)[0].hp<20,"credited hit");
    m.update_tick(.05f,p,w,drops);ck(drops.get_items().size()==1&&drops.get_items()[0].llama_spit&&drops.get_items()[0].projectile_damage==1,"one transient spit");
    auto visual=drops.capture_visual(w);ck(visual.items.size()==1&&visual.items[0].llama_spit,"small spit render snapshot");
    std::ostringstream toss;drops.save(toss);Dropped_Item_Manager restored;std::istringstream stream(toss.str());ck(restored.load(stream)&&restored.get_items().empty(),"spit never persists as item");
    unsigned hits=0;for(int i=0;i<45;++i){
        m.update_tick(.05f,p,w,drops);drops.update(.05f,w,p.position,p.body_height,nullptr);
        for(const auto& e:drops.take_thrown_hits())if(e.llama_spit&&e.entity&&e.hostile&&e.damage==1)++hits;
    }
    ck(hits==1&&drops.get_items().empty(),"exactly one player hit, no dropped snowball");
    // A second fixture spawns a harmless baby; even a credited strike never triggers spit.
    Pet_Save::Record baby;baby.kind=K::Llama;baby.position={15.5f,7,10.5f};baby.health=20;baby.state.tamed=true;baby.state.baby=Pets::grow_ticks;baby.llama_strength=1;
    std::ostringstream own;own<<Pet_Save::magic<<'\n';Pet_Save::write(own,baby);std::istringstream i(own.str());Mobs_Update young;ck(young.load_pets(i),"baby fixture");
    strike(young,baby.position);for(int n=0;n<15;++n)young.update_tick(.05f,p,w,drops);
    ck(drops.get_items().empty(),"juvenile does not spit");
    Mobs_Update blocked_owner;ck(blocked_owner.spawn_from_egg(Fauna_Egg_Items::llama,{15.5f,7,10.5f},w),"adult wall fixture");
    strike(blocked_owner,{15.5f,7,10.5f});
    for(int x=7;x<=24;++x)for(int y=7;y<=9;++y)ck(w.set_block_world(x,y,12,B::Stone),"wall");
    for(int n=0;n<60;++n)blocked_owner.update_tick(.05f,p,w,drops);
    ck(drops.get_items().empty(),"wall blocks pending retaliation");
    std::cout<<"PASS one retaliation projectile, player collision, one damage, smaller visual, wall and juvenile denial, no persistent item\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
