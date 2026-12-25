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
#include <array>
using B=Block_Types;namespace W=Wild_Mob_Save;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr int y=705,cy=22;
static constexpr std::array<W::Group,5> groups={W::Group::Pig,W::Group::Passive,W::Group::Passive,W::Group::Passive,W::Group::Fauna};
static constexpr std::array<unsigned,5> kinds={0,unsigned(Passive_Kind::Cow),unsigned(Passive_Kind::Sheep),unsigned(Passive_Kind::Chicken),unsigned(Aquatic::Kind::Rabbit)};
static constexpr std::array<float,5> hp={10,10,8,4,5};
static int species(const W::Record&r){
    for(int i=0;i<5;++i)if(r.group==groups[i]&&r.kind==kinds[i])return i;
    return -1;
}
int main(int argc,char** argv)try{
    ck((argc==3||argc==4)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];const std::string mode=argv[2];const bool enabled=mode=="enabled";ck(enabled||mode=="disabled","mode");
    if(argc==4){
        World_Settings loaded;World_File f(root/"world.json");ck(f.load(loaded),"saved world");
        const bool after_toggle=std::string(argv[3])=="--verify-toggle";
        ck(loaded.game_rules.enabled(World_Game_Rules::Rule::Mob_Loot)==(after_toggle?!enabled:enabled),"persisted mobLoot");
        std::ifstream in(root/"wild_mobs.txt");ck(bool(in),"saved wild");
        W::Store store;store.load(in);std::array<unsigned,5> children{},parents{};
        store.each([&](const auto& r){
            int i=species(r);if(i<0)return;
            bool baby=i==4?r.pet.baby>0:r.breeding.is_baby();
            if(baby)++children[i];
            if(r.custom_name.starts_with("Birth parent")){
                ck(i==4?r.pet.cooldown>0&&!r.pet.love:r.breeding.cooldown_left>0&&!r.breeding.in_love(),"parent cooldown after confirmed birth");
                ++parents[i];
            }
        });
        for(int i=0;i<5;++i){std::cout<<"species "<<i<<" parents "<<parents[i]<<" babies "<<children[i]<<'\n';ck(children[i]==1&&parents[i]==2,"exact family");}
        std::ifstream d(root/"dropped_items.txt");std::string magic;unsigned version,count;ck(bool(d>>magic>>version>>count)&&magic=="OC_DROPS"&&version==1,"saved drops");
        unsigned orbs=0,xp=0;
        while(count--){Dropped_Item item;ck(Dropped_Item_Codec::read(d,item),"drop row");
            if(item.stack.type==B::Experience_Orb){ck(item.experience>=1&&item.experience<=7,"birth orb range");++orbs;xp+=item.experience;}
        }
        ck(orbs==(enabled?5u:0u),"one orb per enabled birth, none when disabled");
        std::cout<<"PASS five families, "<<orbs<<" saved orbs, total XP "<<xp<<", parents cooldown.\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh fixture");
    World_Settings s;s.name="Mob loot breeding";s.seed=31337;s.dimension="overworld";s.game_mode="survival";s.game_rules.set(World_Game_Rules::Rule::Mob_Loot,enabled);s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.generation_algorithm=9;s.hydrology_revision=2;s.has_player_position=true;s.player_x=16.5;s.player_y=y;s.player_z=25.5;s.day_time=.25f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
        ck(file.save_chunk(cx,cy,cz,key,b),"platform");
    }ck(file.flush_chunks(key),"platform saved");
    std::ofstream mobs(root/"wild_mobs.txt");mobs<<W::magic<<'\n';
    for(int i=0;i<5;++i)for(int p=0;p<2;++p){
        W::Record r;r.group=groups[i];r.kind=kinds[i];r.hp=hp[i];r.position={3.5f+5.f*i+float(p),y,7.5f};r.custom_name="Birth parent "+std::to_string(i)+" "+std::to_string(p);
        if(i==4)r.pet.love=Pets::love_ticks;else r.breeding.start_love();
        W::write(mobs,r);
    }
    ck(bool(mobs),"parent records");std::cout<<"PASS seeded five pairs ready to breed.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
