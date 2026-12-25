#include "mobs/Animal_Lead.h"
#include "mobs/Wild_Mob_Save.h"
#include "world/crafting/Hay_Bale.h"
#include "entities/items/Dropped_Item.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Owned_Animal_Save.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <iostream>
namespace fs=std::filesystem;using B=Block_Types;using namespace std::chrono_literals;
static void ck(bool v,const char* m){if(!v)throw std::runtime_error(m);}
namespace W=Wild_Mob_Save;using K=Aquatic::Kind;using namespace Animal_Lead;
static Pet_Save::Record pet_saved(Mobs_Update& mobs,std::string_view name){
    std::ostringstream o;mobs.save_pets(o);ck(bool(o),"save pets");
    std::optional<Pet_Save::Record> found;std::istringstream in(o.str());
    ck(Owned_Animal_Save::read_all(in,[&](auto& r){if(r.custom_name==name)found=r;},[](const auto&){}),"read pets");
    ck(bool(found),"named pet");return *found;
}
static W::Record wild_saved(Mobs_Update& mobs,std::string_view name){
    std::ostringstream o;mobs.save_wild(o);ck(bool(o),"save wild");
    W::Store store;std::istringstream in(o.str());store.load(in);std::optional<W::Record> found;
    store.each([&](const auto&r){if(r.custom_name==name)found=r;});ck(bool(found),"named wild");return *found;
}
static void click(Mobs_Update& mobs,Chunk_Manager& w,Dropped_Item_Manager& drops,Inventory& inv,glm::vec3 position,std::string_view name){
    for(auto offset:{glm::vec3(0,0,2.f),glm::vec3(2.f,0,0),glm::vec3(0,0,-2.f),glm::vec3(-2.f,0,0)})
        for(float height:{.4f,.65f,.2f,.8f}){
            const auto eye=position+offset+glm::vec3(0,height,0),ray=glm::normalize(-offset);
            if(mobs.aim(eye,ray,3.f)<0)continue;
            const auto label=mobs.target_name_label();if(!label||label->text!=name)continue;
            Mob_Interact_Input in;in.eye=eye;in.look_dir=ray;in.block_targets_entity=true;in.right_click=true;in.survival=true;
            in.inventory=&inv;in.player.alive=true;in.player.position=position+offset;in.world=&w;in.blocked=[](const glm::vec3&){return false;};
            in.held_stack=inv.get_selected_stack();in.held_block=in.held_stack.type;
            ck(mobs.interact(in,drops).cancel_block_actions,"lead input owns RMB");return;
        }
    throw std::runtime_error("could not aim at "+std::string(name));
}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto path=fs::absolute(argv[1]);ck(!fs::exists(path)&&fs::create_directories(path),"fresh fixture");
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    World_File f(path/"world.json");ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);
    g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(2);
    auto c=w.get_chunk_coords_for_world(8,8,8);auto end=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<end){w.update_player_position(8,8,8);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(c.x,c.y,c.z),"resident world");
    const auto set=[&](glm::ivec3 q,B t){if(w.get_block_world(q.x,q.y,q.z)!=t)ck(w.set_block_world(q.x,q.y,q.z,t),"fixture block");};
    for(int x=4;x<=22;++x)for(int z=4;z<=22;++z){set({x,7,z},B::Stone);set({x,8,z},B::Air);set({x,9,z},B::Air);}
    const glm::ivec3 post{14,8,8};set(post,B::Nether_Brick_Fence);
    const glm::vec3 start{8.5f,8.f,8.5f};Mob_Player_View player;player.position={8.5f,8.f,12.5f};player.alive=true;player.survival=true;player.spawn_radius=16;
    auto count=[](Dropped_Item_Manager& drops){unsigned n=0;for(const auto& d:drops.get_items())if(d.stack.type==Animal_Lead::item)n+=d.stack.count;return n;};
    auto own=[&](Mobs_Update& mobs,Pet_Save::Record r){std::ostringstream o;o<<Pet_Save::magic<<'\n';Pet_Save::write(o,r);ck(bool(o),"pet codec write");std::istringstream i(o.str());ck(mobs.load_pets(i),"pet load");};
    auto wild=[&](Mobs_Update& mobs,W::Record r){std::ostringstream o;o<<W::magic<<'\n';W::write(o,r);ck(bool(o),"wild codec write");std::istringstream i(o.str());mobs.load_wild(i);};
    for(K kind:{K::Cat,K::Dog,K::Wolf,K::Rabbit,K::Ocelot,K::Sporeback}){
        Mobs_Update mobs;mobs.set_hostiles_enabled(false);Dropped_Item_Manager drops;
        const bool owned=Aquatic::tamable(kind);
        if(owned){Pet_Save::Record r;r.kind=kind;r.position=start;r.health=Aquatic::get(kind).hp;r.state.tamed=true;r.state.sitting=true;r.custom_name="Leashed fauna";own(mobs,r);}
        else {W::Record r;r.group=W::Group::Fauna;r.kind=unsigned(kind);r.position=start;r.hp=Aquatic::get(kind).hp;r.custom_name="Leashed fauna";wild(mobs,r);player.overworld=true;mobs.update_tick(.05f,player,w,drops);player.overworld=false;}
        auto lease=[&](){return owned?pet_saved(mobs,"Leashed fauna").leash:wild_saved(mobs,"Leashed fauna").leash;};
        auto pos=[&](){return owned?pet_saved(mobs,"Leashed fauna").position:wild_saved(mobs,"Leashed fauna").position;};
        Inventory inv;inv.set_mode(Game_Mode::Survival);auto* hand=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);*hand={Animal_Lead::item,2};
        click(mobs,w,drops,inv,pos(),"Leashed fauna");
        ck(lease().mode==Mode::Held&&lease().paid&&hand->count==1,"one held lead");
        if(owned)ck(!pet_saved(mobs,"Leashed fauna").state.sitting,"attached pet stands");
        std::vector<Visual> lines;mobs.append_leads(player.position,{0,0,-1},w,lines);ck(lines.size()==1,"one line");
        ck(mobs.use_lead_post(post)&&lease().mode==Mode::Fence&&lease().anchor==post,"fence owner");
        auto before=pos();for(int n=0;n<65;++n)mobs.update_tick(.05f,player,w,drops);
        ck(pos().x>before.x+.5f&&lease().mode==Mode::Fence,"real ground following toward fence");
        if(owned){auto batch=mobs.take_portal_companions(pos());ck(batch.animals.empty(),"fenced pet stays");}
        ck(mobs.release_lead_post(post,drops)==1&&!lease()&&count(drops)==1,"one refund");
        ck(mobs.release_lead_post(post,drops)==0&&count(drops)==1,"no dup");
        std::cout<<"PASS ground fauna kind "<<unsigned(kind)<<" attach/stand/tether/motion/refund\n";
    }
    for(bool dead:{false,true}){
        const auto hp=dead?0.f:8.f;
        Pet_Save::Record r;r.kind=K::Cat;r.position=start;r.health=hp;r.state.tamed=true;r.custom_name="Restored rope";r.leash={Mode::Held,true,{}};
        Mobs_Update mobs;own(mobs,r);ck(pet_saved(mobs,r.custom_name).leash.paid,"pet paid lead restored");
        Dropped_Item_Manager d;mobs.update_tick(.05f,player,w,d);ck(count(d)==unsigned(dead),"owned death one refund");
        mobs.update_tick(.05f,player,w,d);ck(count(d)==unsigned(dead),"owned no duplicates");
        W::Record wr;wr.group=W::Group::Fauna;wr.kind=unsigned(K::Rabbit);wr.position=start;wr.hp=hp;wr.leash={Mode::Held,true,{}};wr.custom_name="Restored wild rope";
        Mobs_Update m;wild(m,wr);player.overworld=true;Dropped_Item_Manager wd;m.update_tick(.05f,player,w,wd);player.overworld=false;
        if(!dead)ck(wild_saved(m,wr.custom_name).leash.paid,"wild restored paid lead");
        ck(count(wd)==unsigned(dead),"wild death one refund");
        m.update_tick(.05f,player,w,wd);ck(count(wd)==unsigned(dead),"wild no duplicates");
    }
    ck(!Aquatic::ground_lead(K::Bat)&&!Aquatic::ground_lead(K::Fish)&&!Aquatic::ground_lead(K::CrestedWhistler),"non-ground excluded");
    std::cout<<"PASS ground fauna ownership, movement, persistence and death escrow\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
