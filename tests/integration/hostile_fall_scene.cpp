#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/hostile/Hostile_Mob.h"
#include "entities/items/Dropped_Item.h"
#include "world/crafting/Hay_Bale.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];
    if(argc==3){
        std::ifstream m(root/"wild_mobs_superflat.txt"),d(root/"dropped_items_superflat.txt");
        ck(bool(m)&&bool(d),"durable owners");Wild_Mob_Save::Store store;store.load(m);
        std::map<std::string,float> expected={{"Fall dry",6},{"Fall hay",18},{"Fall water",20},{"Fall feather",9},{"Fall low",20},{"Fall slime",20},{"Fall spider",8}};
        store.each([&](const auto& r){
            ck(r.custom_name!="Fall lethal","lethal mob still saved");
            if(auto it=expected.find(r.custom_name);it!=expected.end()){
                if(r.hp!=it->second){std::cerr<<r.custom_name<<" expected "<<it->second<<" got "<<r.hp<<" y="<<r.position.y<<'\n';}
                ck(r.hp==it->second,"exact health");expected.erase(it);
            }
        });ck(expected.empty(),"all survivors persisted");
        std::string magic;unsigned version,count;ck(bool(d>>magic>>version>>count)&&magic=="OC_DROPS"&&version==1,"drop header");
        unsigned recovered=0;while(count--){Dropped_Item i;ck(Dropped_Item_Codec::read(d,i),"drop record");if(i.stack.custom_name=="Fall helmet")recovered+=i.stack.count;}
        ck(recovered==1,"one exact recoverable helmet");
        std::cout<<"PASS durable dry/hay/water/feather/low/slime/spider health and lethal recoverable gear once.\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Hostile landing";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.has_player_position=true;s.player_x=16.5f;s.player_y=7.f;s.player_z=17.5f;
    World_File file(root/"world.json");ck(file.save(s),"world settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);auto key=g.get_storage_key();Chunk_Block_Grid c;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<6;++y)c.set(x,y,z,B::Dirt);c.set(x,6,z,B::Stone);}
    const int xs[]={2,6,10,14,18,22,27,30};
    const char* names[]={"Fall slime","Fall dry","Fall hay","Fall water","Fall feather","Fall low","Fall lethal","Fall spider"};
    for(int x:xs){
        for(auto d:std::array<glm::ivec2,4>{{{1,0},{-1,0},{0,1},{0,-1}}})for(int y=7;y<=25;++y)c.set(x+d.x,y,8+d.y,B::Stone);
        c.set(x,26,8,B::Stone);
    }
    c.set(xs[0],6,8,B::Slime_Block);c.set(xs[2],6,8,Hay_Bale::block);
    for(int y=7;y<=10;++y)c.set(xs[3],y,8,B::Water);
    ck(file.save_chunk(0,0,0,key,c)&&file.flush_chunks(key),"section");
    std::ofstream mobs(root/"wild_mobs_superflat.txt");mobs<<Wild_Mob_Save::magic<<'\n';
    for(int i=0;i<8;++i){
        Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Hostile;r.kind=unsigned(i==4?Hostile_Kind::Skeleton:i==7?Hostile_Kind::Spider:Hostile_Kind::Zombie);r.tier=2;r.hp=(i==4||i==7)?16:20;
        r.position={xs[i]+.5f,i==5?9.5f:i==6?24.f:i==7?14.f:17.f,8.5f};r.yaw=180;r.custom_name=names[i];
        Mob_Equipment gear;if(i!=7)gear.set(Mob_Equipment_Slot::Helmet,{B::Iron_Helmet,1});
        if(i==4){Item_Stack boots{B::Iron_Boots,1};boots.enchant_feather_falling=4;gear.set(Mob_Equipment_Slot::Boots,boots);}
        if(i==6){Item_Stack helm{B::Iron_Helmet,1};helm.custom_name="Fall helmet";gear.set(Mob_Equipment_Slot::Helmet,helm);gear.recoverable_armor=1;}
        Wild_Mob_Save::capture_equipment(r,gear);Wild_Mob_Save::write(mobs,r);
    }
    ck(bool(mobs),"mob save");std::cout<<"PASS fresh tall test wells.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
