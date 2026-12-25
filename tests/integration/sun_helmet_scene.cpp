#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include <chrono>
#include <thread>
#include "world/generation/World_Generator.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/hostile/Hostile_Mob.h"
#include "entities/items/Dropped_Item.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <map>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr int y=705,cy=22;
static constexpr const char* names[]={"Sun weak zombie","Sun weak skeleton","Sun strong helmet","Sun pumpkin","Sun sheltered","Sun bare"};
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];
    if(argc==3&&std::string(argv[2])=="--native"){
        using namespace std::chrono_literals;
        World_File file(root/"world.json");World_Settings settings;ck(file.load(settings),"fixture settings");
        auto g=std::make_shared<World_Generator>("Classic",settings.seed,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
        Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(file,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_vertical_radius(1);
        auto stop=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,cy,0)&&std::chrono::steady_clock::now()<stop){w.update_player_position(16.5f,y,17.5f);std::this_thread::sleep_for(5ms);}
        auto* chunk=w.get_chunk(0,cy,0);ck(chunk!=nullptr,"native resident");
        Hostile_Context sun;sun.allow_daylight_burning=true;sun.daylight_strength=1.f;sun.player_alive=false;
        for(auto kind:{Hostile_Kind::Zombie,Hostile_Kind::Skeleton}){
            Hostile_Mob mob(kind,"Sun native",{3.5f,y,8.5f},2,false);ck(mob.load_model(),"model");
            const float hp=mob.get_health();Mob_Equipment gear;Item_Stack h{B::Iron_Helmet,1};h.damage=effective_max_durability(h)-2;h.custom_name="Exact native";ck(gear.equip_armor_from(h),"recoverable head");mob.restore_equipment(std::move(gear));
            auto step=[&](int n,uint8_t sky){for(int i=0;i<n;++i){for(int yy=1;yy<=3;++yy)chunk->set_sky_light(3,yy,8,sky);mob.update(.05f,w,sun);}};
            step(21,15);auto& first=mob.equipment()->get(Mob_Equipment_Slot::Helmet);ck(first.damage==effective_max_durability(first)-1&&first.custom_name=="Exact native"&&mob.has_recoverable_armor()&&mob.get_health()==hp&&!mob.daylight_fire(),"first exposure damages head only");
            step(40,0);ck(mob.has_recoverable_armor()&&mob.get_health()==hp&&!mob.daylight_fire(),"dark interval does not wear");
            step(21,15);ck(mob.equipment()->get(Mob_Equipment_Slot::Helmet).is_empty()&&!mob.has_recoverable_armor()&&mob.get_health()==hp&&mob.daylight_fire(),"break pulse absorbed, fire starts");
            step(20,15);ck(mob.get_health()==hp-1.f&&mob.daylight_fire(),"next pulse damages health");
        }
        std::cout<<"PASS exact native zombie/skeleton wear, darkness, break pulse, next damage and recoverable flags.\n";return 0;
    }
    if(argc==3){
        std::ifstream f(root/"wild_mobs.txt"),d(root/"dropped_items.txt");ck(bool(f)&&bool(d),"persistent owners");
        Wild_Mob_Save::Store store;store.load(f);unsigned found=0;
        store.each([&](auto const&r){
            for(unsigned i=0;i<6;++i)if(r.custom_name==names[i]){
                Mob_Equipment gear;ck(Wild_Mob_Save::restore_equipment(r,gear),"stored gear");
                auto const& helm=gear.get(Mob_Equipment_Slot::Helmet);
                std::cout<<r.custom_name<<" hp "<<r.hp<<" helm "<<unsigned(helm.type)<<" damage "<<helm.damage<<" recoverable "<<unsigned(gear.recoverable_armor)<<'\n';
                if(i<2)ck(helm.is_empty()&&!(gear.recoverable_armor&1u)&&r.hp<(i==1?16.f:20.f)&&r.hp>0,"broken item and subsequent fire");
                if(i==2)ck(helm.type==B::Iron_Helmet&&helm.damage>3&&helm.custom_name=="Sun durable"&&r.hp==20&&(gear.recoverable_armor&1u),"wear with protection and provenance");
                if(i==3)ck(helm.type==B::Carved_Pumpkin&&helm.damage==0&&r.hp==20,"nondamageable protection");
                if(i==4)ck(helm.type==B::Iron_Helmet&&helm.damage==3&&r.hp==20,"dark roof control");
                if(i==5)ck(helm.is_empty()&&r.hp<20&&r.hp>0,"bare burns");
                found|=1u<<i;
            }
        });ck(found==63,"all six saved mobs");
        std::string magic;unsigned version,count;
        ck(bool(d>>magic>>version>>count)&&magic=="OC_DROPS"&&version==1,"drops");
        while(count--){Dropped_Item item;ck(Dropped_Item_Codec::read(d,item),"saved drop");ck(item.stack.custom_name!="Sun brittle","broken helmet never drops");}
        std::cout<<"PASS helmet durability, broken gear, bare fire, pumpkin, covered control and no duplication.\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh fixture");
    World_Settings s;s.name="Sun helmet";s.seed=31337;s.dimension="overworld";s.game_mode="creative";s.generation_algorithm=9;s.hydrology_revision=2;s.has_player_position=true;s.player_x=16.5f;s.player_y=y;s.player_z=17.5f;s.day_time=.75f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
        if(cx==0&&cz==0)for(unsigned i=0;i<6;++i){
            const int x=3+4*int(i);
            for(auto q:std::array<glm::ivec2,4>{{{1,0},{-1,0},{0,1},{0,-1}}})
                for(int h=1;h<=2;++h)b.set(x+q.x,h,8+q.y,static_cast<B>(260));
            if(i==4){ // Large opaque cover, no lateral sky value >=12.
                for(int a=x-2;a<=x+2;++a)for(int z=6;z<=10;++z)b.set(a,3,z,B::Stone);
                for(auto q:std::array<glm::ivec2,4>{{{1,0},{-1,0},{0,1},{0,-1}}})
                    for(int h=1;h<=2;++h)b.set(x+q.x,h,8+q.y,B::Stone);
            }
        }
        ck(f.save_chunk(cx,cy,cz,key,b),"platform section");
    }ck(f.flush_chunks(key),"saved platform");
    std::ofstream mobs(root/"wild_mobs.txt");mobs<<Wild_Mob_Save::magic<<'\n';
    for(unsigned i=0;i<6;++i){
        Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Hostile;r.kind=unsigned(i==1?Hostile_Kind::Skeleton:Hostile_Kind::Zombie);r.tier=2;r.hp=i==1?16:20;
        r.position={3.5f+4.f*i,y,8.5f};r.custom_name=names[i];Mob_Equipment gear;
        if(i!=5){
            Item_Stack helm{i==3?B::Carved_Pumpkin:B::Iron_Helmet,1};
            if(i<2){helm.damage=effective_max_durability(helm)-1;helm.custom_name="Sun brittle";}
            else if(i!=3){helm.damage=3;helm.custom_name="Sun durable";}
            gear.set(Mob_Equipment_Slot::Helmet,helm);gear.recoverable_armor=1;
        }
        Wild_Mob_Save::capture_equipment(r,gear);Wild_Mob_Save::write(mobs,r);
    }ck(bool(mobs),"fixture mobs");std::cout<<"PASS seeded six protected/exposed controls.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
