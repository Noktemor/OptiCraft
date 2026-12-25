#include "world/blocks/Chainmail_Armor.h"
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
    const std::array<int,4> points{2,5,4,1},dur{165,240,225,195};
    const std::array<const char*,4> names{"Кольчужный шлем","Кольчуга","Кольчужные поножи","Кольчужные ботинки"};
    ck(Localization::get().set_language("ru"),"locale");
    Inventory equip;equip.set_mode(Game_Mode::Survival);
    Mob_Equipment gear;
    for(unsigned i=0;i<4;++i){
        B b=B(Chainmail_Armor::first+i);const auto& p=get_block_props(b);
        ck(p.is_item&&p.armor_slot==Armor_Slot(i+1)&&p.armor_points==points[i]&&p.max_durability==dur[i]&&max_stack_for(b)==1,"real armor registry");
        ck(make_hud_slot({b,1}).name==names[i],"localized armor");
        Item_Stack item{b,1};
        ck(equip.equip_armor_from(item)&&item.is_empty(),"player equips through existing inventory path");
        gear.set(Mob_Equipment_Slot(unsigned(Mob_Equipment_Slot::Helmet)+i),{b,1,10});
        ck(Anvil::matches_material(b,B::Iron_Ingot)&&!Anvil::matches_material(b,B::Gold_Ingot),"iron repairs chainmail");
        const auto offer=Anvil::repair_offer({b,1,10},{B::Iron_Ingot,1});ck(offer.result.type==b&&offer.result.damage==0&&offer.donor_count==1,"actual anvil repair");
        ck(Enchanting::supports(Enchanting::Kind::Unbreaking,{b,1}),"unbreaking compatible");
        auto e=Block_Entity::make(Block_Entity_Type::Furnace);e.slots[0]={b,1,10};e.slots[1]={B::Coal,1};
        ck(Furnace::tick(e,10.f,Smelting_Registry::get_instance()).completed&&e.slots[2].type==B(1326)&&e.slots[2].count==1,"one iron nugget from armor");
        for(const auto& r:Recipe_Registry::get_instance().entries())ck(r.output_type!=b,"chainmail not craftable");
    }
    ck(equip.armor_points()==12,"actual 12 armor points");
    Record encoded;encoded.group=Group::Hostile;capture_equipment(encoded,gear);Mob_Equipment decoded;
    ck(restore_equipment(encoded,decoded)&&decoded.slots[2].damage==10&&decoded.slots[5].type==B(1335)&&decoded.recoverable_armor==0,"mob armor roundtrip");
    for(int level=0;level<=3;++level){
        int count=0;
        for(int i=0;i<1000;++i){
            Chainmail_Armor::append_natural_loot(gear,true,level,[&](int lo,int hi){ck(lo==0,"roll range");return hi==999?i:20;},
                [&](Item_Stack s){ck(Chainmail_Armor::is(s.type)&&s.count==1&&s.damage==20,"valid worn single item");++count;});
        }
        ck(count==4*(85+10*level),"exact player-credit probabilities");
    }
    unsigned no=0;
    Chainmail_Armor::append_natural_loot(gear,false,3,[&](int,int){++no;return 0;},[&](Item_Stack){++no;});
    ck(no==0,"environment does not award natural armor");
    auto recovered=gear;recovered.recoverable_armor=15;
    Chainmail_Armor::append_natural_loot(recovered,true,3,[&](int,int){++no;return 0;},[&](Item_Stack){++no;});ck(no==0,"recoverable gear is not rerolled");
    std::array<int,4> spawned{};
    for(int i=0;i<2500;++i){
        Hostile_Mob z(i&1?Hostile_Kind::Zombie:Hostile_Kind::Skeleton,"spawn check",{0,0,0});
        if(const auto* eq=z.equipment())for(unsigned j=0;j<4;++j)
            if(Chainmail_Armor::is(eq->slots[2+j].type))++spawned[j];
    }
    for(auto n:spawned)ck(n>0,"natural equipment appears in every slot");
    std::cout<<"natural spawn pieces "<<spawned[0]<<' '<<spawned[1]<<' '<<spawned[2]<<' '<<spawned[3]<<'\n';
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
                g0.slots[2]={};Item_Stack known{B(1332),1,23};known.custom_name="Dispenser original";
                ck(g0.equip_armor_from(known)&&known.is_empty(),"recoverable test item");
            }
            capture_equipment(r,g0);write(input,r);
        }
        mobs.load_wild(input);
        Mob_Player_View view;view.position={16,240,18};view.overworld=false;view.alive=false;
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
        for(const auto& d:drops.get_items())if(Chainmail_Armor::is(d.stack.type)){
            ck(d.stack.count==1&&d.stack.damage>=0&&d.stack.damage<get_block_props(d.stack.type).max_durability,"valid real loot");
            if(d.stack.custom_name=="Dispenser original"){ck(d.stack.damage==23&&d.stack.type==B(1332),"exact recovered piece");++returned;}
            else ++natural;
        }
        ck(returned==1&&natural>0&&natural<=127,"real player kills, one recovered piece and rare natural pieces");
        std::cout<<"actual player-credit kills "<<N<<" natural chainmail "<<natural<<" recovered "<<returned<<'\n';
        mobs.shutdown();
    }
    glfwDestroyWindow(window);glfwTerminate();
    std::cout<<"PASS chainmail protection, real armor equip/repair/furnace, exact loot odds, natural spawn, actual combat and persistent equipment.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
