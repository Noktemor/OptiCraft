#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/items/Dropped_Item.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <map>
using B=Block_Types;namespace W=Wild_Mob_Save;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr int y=705,cy=22;
static const std::array<const char*,4> names={"Vertical pig","Wall chicken","Wall rabbit","Clear cow"};
int main(int argc,char** argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];
    if(argc==3){
        std::ifstream input(root/"wild_mobs.txt");ck(bool(input),"mob save");
        W::Store store;store.load(input);unsigned babies=0,ready=0,cooled=0;
        store.each([&](const auto&r){
            const bool baby=r.group==W::Group::Fauna?r.pet.baby>0:r.breeding.is_baby();
            if(baby){ck(r.group==W::Group::Passive&&r.kind==unsigned(Passive_Kind::Cow),"only clear cow child allowed");++babies;}
            for(unsigned i=0;i<4;++i)if(r.custom_name.starts_with(names[i])){
                const bool love=r.group==W::Group::Fauna?r.pet.love>0:r.breeding.in_love();
                const bool cooldown=r.group==W::Group::Fauna?r.pet.cooldown>0:r.breeding.cooldown_left>0;
                if(i!=3){ck(love&&!cooldown,"obstructed parents still ready");++ready;}
                else {ck(!love&&cooldown,"clear parents cooled");++cooled;}
            }
        });ck(babies==1&&ready==6&&cooled==2,"families and readiness");
        std::ifstream drops(root/"dropped_items.txt");std::string magic;unsigned version,count;ck(bool(drops>>magic>>version>>count)&&magic=="OC_DROPS"&&version==1,"drops save");
        unsigned orbs=0;while(count--){Dropped_Item item;ck(Dropped_Item_Codec::read(drops,item),"drop row");orbs+=item.stack.type==B::Experience_Orb;}ck(orbs==1,"only one actual birth reward");
        std::cout<<"PASS vertical and both wall pairs stay ready; clear pair has one calf and one XP orb.\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh fixture");
    World_Settings s;s.name="Breeding contact";s.seed=31337;s.dimension="overworld";s.game_mode="survival";s.generation_algorithm=9;s.hydrology_revision=2;s.has_player_position=true;s.player_x=27.5f;s.player_y=y;s.player_z=25.5f;s.day_time=.25f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
        if(cx==0&&cz==0){
            for(int x=2;x<=6;++x)for(int z=5;z<=9;++z)b.set(x,4,z,B::Stone);
            for(int x:{12,19})for(int z=0;z<32;++z)for(int h=1;h<=3;++h)b.set(x,h,z,B::Stone);
        }
        ck(file.save_chunk(cx,cy,cz,key,b),"platform");
    }ck(file.flush_chunks(key),"platform saved");
    std::ofstream mobs(root/"wild_mobs.txt");mobs<<W::magic<<'\n';
    for(int i=0;i<4;++i)for(int p=0;p<2;++p){
        W::Record r;r.group=i==0?W::Group::Pig:i==2?W::Group::Fauna:W::Group::Passive;
        r.kind=i==1?unsigned(Passive_Kind::Chicken):i==2?unsigned(Aquatic::Kind::Rabbit):unsigned(Passive_Kind::Cow);
        r.hp=i==0?10:i==1?4:i==2?5:10; r.custom_name=std::string(names[i])+" "+std::to_string(p);
        r.position=i==0?glm::vec3(4.5f,y+4.f*p,7.5f):i==1?glm::vec3(p?13.24f:11.76f,y,7.5f):i==2?glm::vec3(p?20.42f:18.58f,y,7.5f):glm::vec3(25.5f+float(p),y,7.5f);
        if(i==2)r.pet.love=Pets::love_ticks;else r.breeding.start_love();
        W::write(mobs,r);
    }ck(bool(mobs),"parent records");std::cout<<"PASS seeded vertically separated and wall-separated parents.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
