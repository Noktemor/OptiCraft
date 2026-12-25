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
static Horse_Save::Record saved(Mobs_Update& mobs,std::string_view name){
    std::ostringstream out;mobs.save_pets(out);ck(bool(out),"save owned");
    std::istringstream input(out.str());std::optional<Horse_Save::Record> found;
    ck(Owned_Animal_Save::read_all(input,[](const auto&){},[&](const auto& r){if(r.custom_name==name)found=r;}),"read owned");
    ck(bool(found),"named equine");return *found;
}
static void click(Mobs_Update& mobs,Chunk_Manager& w,Dropped_Item_Manager& drops,Inventory& inv,const Horse_Save::Record& h){
    for(auto offset:{glm::vec3(0,0,2.2f),glm::vec3(2.2f,0,0),glm::vec3(0,0,-2.2f),glm::vec3(-2.2f,0,0)}){
        for(float height:{.82f,1.32f,.45f,.27f}){
            const auto eye=h.position+offset+glm::vec3(0,height,0),ray=glm::normalize(-offset);
            if(mobs.aim(eye,ray,3.f)<0)continue;
            const auto label=mobs.target_name_label();if(!label||label->text!=h.custom_name)continue;
            Mob_Interact_Input in;in.eye=eye;in.look_dir=ray;in.block_targets_entity=true;in.right_click=true;in.survival=true;
            in.inventory=&inv;in.player.alive=true;in.player.position=h.position+offset;in.world=&w;in.blocked=[](const glm::vec3&){return false;};
            in.held_stack=inv.get_selected_stack();in.held_block=in.held_stack.type;
            auto result=mobs.interact(in,drops);ck(result.cancel_block_actions,"feed owns RMB");return;
        }
    }
    throw std::runtime_error("could not aim at "+h.custom_name);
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
    using namespace Animal_Lead;
    State escrow{Mode::Held,true,{}};
    ck(!release(escrow,[]{return false;})&&escrow.mode==Mode::Held&&escrow.paid,"failed reservation retains one paid lead");
    ck(release(escrow,[]{return true;})&&!escrow,"retry publishes once");

    // Every existing owned equine format must coexist with an attached lead.
    for(unsigned kind=0;kind<3;++kind)for(bool dead:{false,true})for(bool fence:{false,true}){
        Horse_Save::Record h;h.position={8.5f,8.f,8.5f};h.hp=dead?0.f:10.f;h.pending_death=dead;
        h.donkey=kind==1;h.mule=kind==2;h.custom_name="codec";
        if(kind==0)h.armor=Horse_Barding::iron;
        else h.cargo.resize(15);
        h.leash={fence?Mode::Fence:Mode::Held,true,fence?glm::ivec3(12,8,8):glm::ivec3(0)};
        std::ostringstream o;Horse_Save::write(o,h);ck(bool(o),"combined codec write");
        Horse_Save::Record r;std::istringstream in(o.str());ck(Horse_Save::read(in,r)&&r.kind()==h.kind()&&
            r.pending_death==dead&&r.leash.mode==h.leash.mode&&r.leash.anchor==h.leash.anchor&&r.leash.paid&&r.armor==h.armor&&r.cargo.size()==h.cargo.size(),"combined codec reload");
    }
    Horse_Save::Record h;h.position={8.5f,8.f,8.5f};h.hp=16;h.custom_name="Lead equine";
    auto seed_owned=[&](Mobs_Update& mobs,const Horse_Save::Record& record){
        std::ostringstream o;o<<Pet_Save::magic<<'\n';Horse_Save::write(o,record);ck(bool(o),"seed owned");
        std::istringstream in(o.str());ck(mobs.load_pets(in),"load owned");
    };
    auto count=[&](Dropped_Item_Manager& drops){
        int n=0;for(const auto& item:drops.get_items())if(item.stack.type==Animal_Lead::item)n+=item.stack.count;return n;
    };
    const auto set=[&](glm::ivec3 q,B t){if(w.get_block_world(q.x,q.y,q.z)!=t)ck(w.set_block_world(q.x,q.y,q.z,t),"fixture block");};
    for(int x=4;x<=22;++x)for(int z=4;z<=22;++z){set({x,7,z},B::Stone);set({x,8,z},B::Air);set({x,9,z},B::Air);}
    const glm::ivec3 post{14,8,8};set(post,B::Nether_Brick_Fence);
    auto player=Mob_Player_View{};player.position={8.5f,8.f,12.5f};player.overworld=false;player.alive=true;player.survival=true;player.spawn_radius=4;
    auto clear=[](glm::vec3){return false;};
    for(unsigned kind=0;kind<3;++kind){
        h.donkey=kind==1;h.mule=kind==2;
        Mobs_Update mobs;mobs.set_hostiles_enabled(false);seed_owned(mobs,h);
        Inventory inv;inv.set_mode(Game_Mode::Survival);auto* hand=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);Dropped_Item_Manager drops;
        *hand={Animal_Lead::item,2};click(mobs,w,drops,inv,h);
        auto r=saved(mobs,h.custom_name);ck(r.leash.mode==Mode::Held&&r.leash.paid&&hand->count==1&&mobs.has_held_leads(),"one actual lead consumed");
        std::vector<Animal_Lead::Visual> visuals;mobs.append_leads(player.position,{0,0,-1},w,visuals);ck(visuals.size()==1&&visuals[0].animal.y>h.position.y+.85f,"equine neck visual");
        ck(mobs.use_lead_post(post)&&!mobs.has_held_leads(),"actual fence anchor");
        r=saved(mobs,h.custom_name);ck(r.leash.mode==Mode::Fence&&r.leash.anchor==post,"persisted fence anchor");
        auto portal=mobs.take_portal_companions(h.position);ck(portal.horses.empty(),"anchored horse stays in source dimension");
        const auto start=r.position;
        auto drive=[&](int n){for(int i=0;i<n;++i){mobs.update_tick(.05f,player,w,drops);mobs.update_frame(.05f,player,clear,w,&drops);}};
        drive(65);r=saved(mobs,h.custom_name);ck(r.position.x>start.x+.5f,"actual horse walks toward post");
        set(post,B::Air);drive(2);ck(!saved(mobs,h.custom_name).leash&&count(drops)==1,"broken fence refunds exactly once");
        drive(4);ck(count(drops)==1,"no duplicate refund");set(post,B::Nether_Brick_Fence);
        std::cout<<"PASS kind "<<kind<<" held, neck visual, tether motion, dimension fence exclusion and one return\n";
    }
    // Wild rows own exactly the same paid lead; dead rows return the item
    // without constructing a replacement horse.
    namespace W=Wild_Mob_Save;
    for(bool dead:{false,true}){
        W::Record r;r.group=W::Group::Horse;r.kind=0;r.position=h.position;r.hp=dead?0.f:16.f;r.custom_name="Wild lead";
        r.leash={Mode::Held,true,{}};ck(W::valid(r),"wild lead record valid");
        std::ostringstream o;o<<W::magic<<'\n';W::write(o,r);std::istringstream in(o.str());
        Mobs_Update mobs;mobs.set_hostiles_enabled(false);mobs.load_wild(in);Dropped_Item_Manager drops;
        mobs.update_tick(.05f,player,w,drops);
        std::ostringstream after;mobs.save_wild(after);std::istringstream in2(after.str());W::Store store;store.load(in2);
        unsigned n=0;store.each([&](const auto& row){if(row.custom_name=="Wild lead"){++n;ck(row.leash.mode==Mode::Held,"wild lease persisted");}});
        ck(n==unsigned(!dead)&&count(drops)==int(dead),"wild owner restored or item refunded once");
        mobs.update_tick(.05f,player,w,drops);ck(count(drops)==int(dead),"no duplicate wild death refund");
    }
    {
        // Held tamed owner crosses by the existing companion transaction;
        // the individual paid rope remains attached to that same owner.
        Horse_Save::Record traveling=h;
        traveling.donkey=traveling.mule=false;traveling.leash={Mode::Held,true,{}};
        Mobs_Update mobs;seed_owned(mobs,traveling);
        auto batch=mobs.take_portal_companions(traveling.position);
        ck(batch.horses.size()==1,"held tamed companion admitted");
        const auto landing=traveling.position+glm::vec3(8.f,0.f,6.f);
        ck(mobs.place_portal_companions(batch,landing,w)&&batch.empty(),"held companion placed safely");
        const auto after=saved(mobs,traveling.custom_name);
        ck(after.leash.mode==Mode::Held&&after.leash.paid&&glm::distance(after.position,traveling.position)>3.f,"same lead after portal relocation");
        std::cout<<"PASS held equine crosses with original paid lead\n";
    }
    h.donkey=h.mule=false;h.hp=0;h.pending_death=true;h.leash={Mode::Held,true,{}};
    Mobs_Update dead;seed_owned(dead,h);ck(saved(dead,h.custom_name).pending_death,"lead-only death owner restored");
    Dropped_Item_Manager drops;dead.update_tick(.05f,player,w,drops);ck(count(drops)==1,"dead owned lead refunded");
    dead.update_tick(.05f,player,w,drops);ck(count(drops)==1,"dead owned no duplicate");
    std::cout<<"PASS equine lead save, movement, refund, death escrow and wild owner\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
