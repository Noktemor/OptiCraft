#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "world/decoration/Armor_Stands.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;namespace T=Trophy_Head;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==4&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1],kind=argv[2];const std::filesystem::path root(argv[3]);ck(kind=="zombie"||kind=="skeleton","kind");
    const auto worn=kind=="zombie"?T::zombie:T::skeleton;
    const std::array heads{T::zombie,T::skeleton,B::Carved_Pumpkin};
    const auto path=root/"armor_stands_superflat.txt";
    if(mode=="verify"){
        Armor_Stands stands;ck(stands.open(path)&&stands.stands().size()==3,"three saved displays");
        for(unsigned i=0;i<3;++i)ck(stands.stands()[i].gear[0].type==heads[i],"actual saved stand head");
        std::ifstream in(root/"inventory.txt");ck(bool(in),"inventory");
        Inventory inv;inv.set_mode(Game_Mode::Survival);inv.deserialize(std::string(std::istreambuf_iterator<char>(in),{}));
        ck(inv.get_armor_slot(0).type==worn&&inv.get_armor_slot(0).count==1&&inv.get_armor_slot(0).damage==0,"actual equipped head persisted");
        unsigned n=0;for(size_t i=0;i<inv.get_panel_slot_count();++i){const auto s=inv.get_panel_slot(i);if(s.type==worn)n+=s.count;}
        ck(n==1&&inv.armor_points()==0,"one remainder and no protection");
        std::cout<<"PASS actual equipped head and one stack remainder plus three displays.\n";return 0;
    }
    ck(mode=="seed"&&!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Headwear gallery";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=8.5f;s.player_y=7.f;s.player_z=12.5f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<6;++y)c.set(x,y,z,B::Dirt);c.set(x,6,z,B::Stone);}
    ck(file.save_chunk(0,0,0,g.get_storage_key(),c)&&file.flush_chunks(g.get_storage_key()),"section");
    Armor_Stands stands;ck(stands.open(path),"new store");
    for(unsigned i=0;i<3;++i)ck(stands.place({6+int(i)*2,7,8},2)&&stands.equip(i,0,{heads[i],1}),"display");
    std::ofstream output(path);stands.write(output);ck(bool(output),"store gear");
    Inventory inv;inv.set_mode(Game_Mode::Survival);*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={worn,2};
    std::ofstream bag(root/"inventory.txt");bag<<inv.serialize();ck(bool(bag),"stack of two");
    std::cout<<"PASS three cosmetic displays and stack of two trophies.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
