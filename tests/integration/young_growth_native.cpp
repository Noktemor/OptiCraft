#include "mobs/Mobs_Update.h"
#include "mobs/Pet_Save.h"
#include "mobs/Wild_Mob_Save.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "entities/items/Dropped_Item.h"
#include <chrono>
#include <filesystem>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <thread>
using B=Block_Types;namespace W=Wild_Mob_Save;using K=Aquatic::Kind;using namespace std::chrono_literals;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr auto hot=Inventory::k_panel_hotbar_start;
static const glm::vec3 place{8.5f,8,8.5f};
static W::Record saved(Mobs_Update& mobs){
    std::ostringstream o;mobs.save_wild(o);std::istringstream i(o.str());W::Store store;store.load(i);
    std::optional<W::Record> r;store.each([&](const auto& v){if(v.custom_name=="Growth test")r=v;});
    ck(bool(r),"named juvenile row");return *r;
}
static Pet_Save::Record owned(Mobs_Update& mobs){
    std::ostringstream o;mobs.save_pets(o);std::istringstream i(o.str());std::string tag;ck(bool(i>>tag)&&tag==Pet_Save::magic,"pet format");
    std::string line;std::getline(i,line);while(std::getline(i,line)){std::istringstream one(line);Pet_Save::Record r;if(Pet_Save::read(one,r)&&r.custom_name=="Growth test")return r;}
    throw std::runtime_error("missing owned juvenile");
}
static bool click(Mobs_Update& mobs,Chunk_Manager& w,Dropped_Item_Manager& drops,Inventory& inv,glm::vec3 at){
    for(auto offset:{glm::vec3(0,0,2.f),glm::vec3(2.f,0,0),glm::vec3(0,0,-2.f),glm::vec3(-2.f,0,0)})
    for(float height:{.25f,.42f,.62f,.82f,1.1f}){
        const auto eye=at+offset+glm::vec3(0,height,0),ray=glm::normalize(-offset);
        if(mobs.aim(eye,ray,3.f)<0)continue;
        auto label=mobs.target_name_label();if(!label||label->text!="Growth test")continue;
        Mob_Interact_Input in;in.eye=eye;in.look_dir=ray;in.block_targets_entity=true;in.right_click=true;in.survival=true;
        in.inventory=&inv;in.player.alive=true;in.player.position=at+offset;in.world=&w;in.blocked=[](const glm::vec3&){return false;};
        in.held_stack=inv.get_selected_stack();in.held_block=in.held_stack.type;
        return mobs.interact(in,drops).cancel_block_actions;
    }
    throw std::runtime_error("no actual juvenile aim");
}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    namespace fs=std::filesystem;const auto root=fs::absolute(argv[1]);ck(fs::create_directories(root),"fresh world");
    fs::create_directory_symlink(fs::absolute("assets"),root/"assets");fs::current_path(root);
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    World_File f(root/"world.json");ck(f.save(s),"world");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(1);
    auto until=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<until){w.update_player_position(8,8,8);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(0,0,0),"resident world");
    for(int x=4;x<=13;++x)for(int z=4;z<=13;++z){
        if(w.get_block_world(x,7,z)!=B::Stone)ck(w.set_block_world(x,7,z,B::Stone),"platform");
        for(int y=8;y<=11;++y)if(w.get_block_world(x,y,z)!=B::Air)ck(w.set_block_world(x,y,z,B::Air),"empty volume");
    }
    const std::array<B,6> food={B::Carrot,B::Wheat,B::Wheat,B::Wheat_Seeds,B::Carrot,B::Raw_Beef};
    for(unsigned i=0;i<6;++i){
        Mobs_Update mobs;mobs.set_hostiles_enabled(false);Dropped_Item_Manager drops;
        if(i==5){
            Pet_Save::Record row;row.kind=K::Wolf;row.position=place;row.health=Aquatic::get(K::Wolf).hp;row.state.tamed=true;row.state.baby=Pets::grow_ticks;row.custom_name="Growth test";
            std::ostringstream o;o<<Pet_Save::magic<<'\n';Pet_Save::write(o,row);std::istringstream data(o.str());ck(mobs.load_pets(data),"tamed wolf");
        }else{
            W::Record row;row.group=i==0?W::Group::Pig:i==4?W::Group::Fauna:W::Group::Passive;row.kind=i==4?unsigned(K::Rabbit):i?i-1:0;row.position=place;row.hp=i==0?10.f:i==1?10.f:i==2?8.f:i==3?4.f:5.f;row.custom_name="Growth test";
            if(i==4)row.pet.baby=Pets::grow_ticks;else row.breeding.make_baby();
            std::ostringstream o;o<<W::magic<<'\n';W::write(o,row);std::istringstream data(o.str());mobs.load_wild(data);
        }
        Mob_Player_View view;view.position=place+glm::vec3(0,0,3);view.overworld=true;view.survival=true;view.alive=false;view.spawn_radius=8;mobs.update_tick(.05f,view,w,drops);
        const auto pos=[&](){return i==5?owned(mobs).position:saved(mobs).position;};
        const auto age=[&](){return i==5?float(owned(mobs).state.baby):i==4?float(saved(mobs).pet.baby):saved(mobs).breeding.grow_left;};
        auto before=age();
        Inventory inv;inv.set_mode(Game_Mode::Survival);auto* hand=inv.get_panel_slot_mutable(hot);
        *hand={B::Stone,3};click(mobs,w,drops,inv,pos());ck(age()==before&&hand->count==3,"wrong food refused");
        *hand={food[i],3};for(int k=0;k<2;++k){
            ck(click(mobs,w,drops,inv,pos()),"growth owns click");const float after=age();
            const float expected=i<4?before-std::max(1.f,before*.1f):before-std::max(20.f,std::floor(before/10.f));
            ck(std::abs(after-expected)<.03f&&hand->count==2-k,"exact growth and one food");before=after;
        }
        if(i<4)ck(saved(mobs).breeding.is_baby()&&!saved(mobs).breeding.in_love()&&saved(mobs).breeding.cooldown_left==0,"no premature love or cooldown");
        else {auto state=i==5?owned(mobs).state:saved(mobs).pet;ck(state.baby&&!state.love&&!state.cooldown,"pet no premature love");}
        ck(drops.size()==0,"feeding juvenile does not hand out birth XP");
        std::cout<<"PASS juvenile species "<<i<<" remaining "<<before<<" food consumed two, no love.\n";
    }
    std::cout<<"PASS six juvenile species actual aimed survival feeding and exact saved age.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
