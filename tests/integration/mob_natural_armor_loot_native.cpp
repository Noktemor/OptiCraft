#include "mobs/Mob_Armor_Loot.h"
#include "world/crafting/Furnace.h"
#include "world/crafting/Recipe.h"
#include "world/enchanting/Anvil.h"
#include "world/enchanting/Enchanting.h"
#include "core/game/Hud_Item_Slot.h"
#include "utils/text/Localization.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "rendering/Renderer.h"
#include <GLFW/glfw3.h>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
namespace fs=std::filesystem;using B=Block_Types;using V=glm::ivec3;using namespace std::chrono_literals;
using namespace Wild_Mob_Save;
static void ck(bool v,const char* m){if(!v)throw std::runtime_error(m);}
static std::optional<Record> find(const Mobs_Update& mobs,std::string_view name){
    std::stringstream out;mobs.save_wild(out);Store store;store.load(out);
    std::optional<Record> r;store.each([&](const auto& v){if(v.custom_name==name)r=v;});return r;
}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto path=fs::absolute(argv[1]);ck(!fs::exists(path)&&fs::create_directories(path),"fresh fixture");
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    const std::array<unsigned,5> bases{102,144,148,152,1332};
    unsigned checked=0;
    for(unsigned base:bases){
        Mob_Equipment g;
        for(unsigned j=0;j<4;++j){B b=B(base+j);ck(get_block_props(b).armor_slot==Armor_Slot(j+1),"real slot");
            Item_Stack s{b,1,10};s.custom_name="Natural armor";s.enchant_protection=1;
            if(base==144)s.leather_color=0x01aacc77;
            g.set(Mob_Equipment_Slot(Mob_Equipment::first_armor+j),s);}
        for(int level=0;level<=3;++level){
            unsigned drops=0;
            for(int i=0;i<1000;++i){
                Mob_Armor_Loot::append(g,true,level,[&](int lo,int hi){ck(lo==0,"roll range");return hi==999?i:20;},
                    [&](Item_Stack s){ck(unsigned(s.type)>=base&&unsigned(s.type)<base+4&&s.count==1&&s.damage==20&&s.enchant_protection==1&&s.custom_name=="Natural armor"&&s.leather_color==(base==144?0x01aacc77u:0u),"exact natural armor metadata");++drops;});
                ++checked;
            }
            ck(drops==4u*unsigned(85+10*level),"exact probabilities");
        }
        unsigned no=0;auto roll=[&](int,int){++no;return 0;};auto accept=[&](Item_Stack){++no;};
        Mob_Armor_Loot::append(g,false,3,roll,accept);g.recoverable_armor=15;
        Mob_Armor_Loot::append(g,true,3,roll,accept);ck(no==0,"no environment or recovered reroll");
    }
    Mob_Equipment gear;
    gear.set(Mob_Equipment_Slot::Helmet,{B::Leather_Helmet,1,10});
    gear.set(Mob_Equipment_Slot::Chestplate,{B::Iron_Chestplate,1,10});
    gear.set(Mob_Equipment_Slot::Leggings,{B::Diamond_Leggings,1,10});
    gear.set(Mob_Equipment_Slot::Boots,{B::Gold_Boots,1,10});
    std::cout<<"PASS "<<checked<<" exact natural armor roll controls.\n";
    ck(glfwInit(),"glfw");glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    auto* window=glfwCreateWindow(64,64,"chainmail combat",nullptr,nullptr);ck(window,"window");
    World_Settings st;st.seed=31337;st.dimension="superflat";st.generation_algorithm=9;st.hydrology_revision=2;
    const World_File file(path/"world.json");ck(file.save(st),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Superflat);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);
    {
        Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(1);
        auto c=w.get_chunk_coords_for_world(16,240,16);auto end=std::chrono::steady_clock::now()+30s;
        while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<end){w.update_player_position(16,240,16);std::this_thread::sleep_for(5ms);}
        ck(w.is_chunk_loaded(c.x,c.y,c.z),"resident");
        for(int x=2;x<=29;++x)for(int z=2;z<=25;++z)if(w.get_block_world(x,239,z)!=B::Stone)ck(w.set_block_world(x,239,z,B::Stone),"floor");
        Dropped_Item_Manager drops;Mobs_Update mobs;mobs.set_hostiles_enabled(true);
        std::stringstream input;input<<magic<<'\n';
        constexpr unsigned N=32;
        for(unsigned i=0;i<N;++i){
            Record r;r.group=Group::Hostile;r.kind=unsigned(Hostile_Kind::Zombie);r.tier=2;r.hp=20;r.position={4.5f+3.f*float(i%8),240.f,4.5f+4.f*float(i/8)};r.custom_name="Chain "+std::to_string(i);
            auto g0=gear;
            if(i==0){
                g0.slots[2]={};Item_Stack known{B::Leather_Helmet,1,23};known.custom_name="Dispenser original";
                ck(g0.equip_armor_from(known)&&known.is_empty(),"recoverable test item");
            }
            capture_equipment(r,g0);write(input,r);
        }
        mobs.load_wild(input);
        Mob_Player_View view;view.position={16,240,18};view.overworld=false;view.alive=false;view.natural_spawning=false;
        for(int i=0;i<30;++i)(void)mobs.update_tick(.05f,view,w,drops);
        for(unsigned i=0;i<N;++i){
            const std::string name="Chain "+std::to_string(i);const auto r=find(mobs,name);ck(r.has_value(),"hostile materialized");
            Mob_Interact_Input click;click.look_dir={0,0,-1};bool aimed=false;
            for(float h:{1.35f,1.0f,1.6f,.6f}){
                click.eye=r->position+glm::vec3(0,h,1.7f);
                const auto hit=mobs.aim(click.eye,click.look_dir,4.f);const auto label=mobs.target_name_label();
                if(hit>=0&&label&&label->text==name){aimed=true;break;}
            }
            ck(aimed,"exact named hostile aim");
            click.left_click=true;click.block_targets_entity=true;click.projectile_damage=250.f;
            click.survival=true;click.world=&w;click.player=view;click.player.alive=true;click.player.position=click.eye;
            click.held_stack={B(95),1};click.held_stack.enchant_looting=3;
            (void)mobs.interact(click,drops);
        }
        int natural=0,returned=0;
        for(const auto& d:drops.get_items())if(get_block_props(d.stack.type).armor_slot>=Armor_Slot::Head&&get_block_props(d.stack.type).armor_slot<=Armor_Slot::Feet){
            ck(d.stack.count==1&&d.stack.damage>=0&&d.stack.damage<get_block_props(d.stack.type).max_durability,"valid real loot");
            if(d.stack.custom_name=="Dispenser original"){ck(d.stack.damage==23&&d.stack.type==B::Leather_Helmet,"exact recovered piece");++returned;}
            else ++natural;
        }
        ck(returned==1&&natural>0&&natural<=127,"real player kills, one recovered piece and rare natural pieces");
        std::cout<<"actual player-credit kills "<<N<<" natural armor "<<natural<<" recovered "<<returned<<'\n';
        mobs.shutdown();
    }
    glfwDestroyWindow(window);glfwTerminate();
    std::cout<<"PASS all armor materials, exact loot odds and actual player-credit combat.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
