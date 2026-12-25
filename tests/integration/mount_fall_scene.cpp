#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/Owned_Animal_Save.h"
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
        std::ifstream m(root/"wild_mobs_superflat.txt"),p(root/"pets_superflat.txt"),d(root/"dropped_items_superflat.txt");
        ck(bool(m)&&bool(p)&&bool(d),"durable owners");
        Wild_Mob_Save::Store store;store.load(m);
        std::map<std::string,float> expected={{"Fall pig dry",4},{"Fall pig slime",10}};
        store.each([&](const auto& r){
            ck(r.custom_name!="Fall pig lethal","lethal pig still saved");
            if(auto it=expected.find(r.custom_name);it!=expected.end()){
                if(r.hp!=it->second)std::cerr<<r.custom_name<<" expected "<<it->second<<" got "<<r.hp<<" y="<<r.position.y<<'\n';
                ck(r.hp==it->second,"exact pig health");expected.erase(it);
            }
        });ck(expected.empty(),"both pigs survived");
        std::map<std::string,float> horses={{"Fall horse dry",6},{"Fall donkey hay",18},{"Fall mule water",20}};
        ck(Owned_Animal_Save::read_all(p,[](const auto&){},[&](const auto&r){
            ck(r.custom_name!="Fall horse lethal"&&r.custom_name!="Fall donkey lethal","dead owned animal still saved");
            if(auto it=horses.find(r.custom_name);it!=horses.end()){
                if(r.hp!=it->second)std::cerr<<r.custom_name<<" expected "<<it->second<<" got "<<r.hp<<" y="<<r.position.y<<'\n';
                ck(r.hp==it->second,"exact equine health");
                if(r.custom_name=="Fall horse dry")ck(r.armor==Horse_Barding::iron,"barding retained");
                horses.erase(it);
            }
        }),"decode owned records");ck(horses.empty(),"all live equines persist");
        std::string magic;unsigned version,count;ck(bool(d>>magic>>version>>count)&&magic=="OC_DROPS"&&version==1,"drop header");
        int saddle=0,barding=0,cargo=0,chest=0;
        while(count--){Dropped_Item i;ck(Dropped_Item_Codec::read(d,i),"drop record");
            if(i.stack.type==B::Trail_Saddle)saddle+=i.stack.count;
            if(i.stack.type==Horse_Barding::diamond)barding+=i.stack.count;
            if(i.stack.type==B::Chest)chest+=i.stack.count;
            if(i.stack.custom_name=="Fall freight")cargo+=i.stack.count;
        }
        ck(saddle==1&&barding==1&&chest==1&&cargo==3,"all equipment/cargo returns exactly once");
        std::cout<<"PASS durable pigs and all equine variants, saddle/barding/chest/freight exactly once.\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Mount landing";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.has_player_position=true;s.player_x=16.5f;s.player_y=7.f;s.player_z=17.5f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);auto key=g.get_storage_key();Chunk_Block_Grid c;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<6;++y)c.set(x,y,z,B::Dirt);c.set(x,6,z,B::Stone);}
    const int xs[]={2,6,10,14,18,22,26,30};
    for(int x:xs){
        for(auto off:std::array<glm::ivec2,4>{{{1,0},{-1,0},{0,1},{0,-1}}})for(int y=7;y<=26;++y)c.set(x+off.x,y,8+off.y,B::Stone);
        c.set(x,27,8,B::Stone);
    }
    c.set(xs[1],6,8,B::Slime_Block);c.set(xs[4],6,8,Hay_Bale::block);
    for(int y=7;y<=10;++y)c.set(xs[5],y,8,B::Water);
    ck(file.save_chunk(0,0,0,key,c)&&file.flush_chunks(key),"save fixture");
    std::ofstream mobs(root/"wild_mobs_superflat.txt");mobs<<Wild_Mob_Save::v11_magic<<'\n';
    const char* pigs[]={"Fall pig dry","Fall pig slime","Fall pig lethal"};
    for(int i=0;i<3;++i){
        Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Pig;r.hp=10;r.position={xs[i]+.5f,i==0?13.f:i==1?17.f:22.f,8.5f};
        r.custom_name=pigs[i];if(i==2)r.pig_saddle=Wild_Mob_Save::Pig_Saddle::Worn;Wild_Mob_Save::write(mobs,r,11);
    }
    ck(bool(mobs),"pig records");mobs.close();
    std::ofstream pets(root/"pets_superflat.txt");pets<<Pet_Save::magic<<'\n';
    const char* names[]={"Fall horse dry","Fall donkey hay","Fall mule water","Fall horse lethal","Fall donkey lethal"};
    for(int i=0;i<5;++i){
        Horse_Save::Record h;h.hp=20;h.position={xs[i+3]+.5f,i>=3?24.f:17.f,8.5f};h.custom_name=names[i];
        if(i==0)h.armor=Horse_Barding::iron;
        if(i==1||i==4)h.donkey=true;
        if(i==2)h.mule=true;
        if(i==3)h.armor=Horse_Barding::diamond;
        if(i==4){h.cargo.resize(Horse_Save::pack_slots);h.cargo[4]={B::Iron_Ingot,3};h.cargo[4].custom_name="Fall freight";}
        Horse_Save::write(pets,h);
    }
    ck(bool(pets),"owned records");
    std::cout<<"PASS fresh eight mount test wells.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
