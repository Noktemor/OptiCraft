#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/decoration/Armor_Stand_Blast.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Item_Stack gear(){Item_Stack s{B::Iron_Helmet,1};s.damage=13;s.custom_name="Blast casque";s.enchant_protection=2;return s;}
static void verify_drops(const Dropped_Item_Manager& d){
    unsigned gear_count=0,bodies=0;
    for(const auto& x:d.get_items()){
        if(x.stack.type==B::Armor_Display)bodies+=x.stack.count;
        if(x.stack.type==B::Iron_Helmet){gear_count+=x.stack.count;ck(x.stack.damage==13&&x.stack.custom_name=="Blast casque"&&x.stack.enchant_protection==2,"exact dropped gear");}
    }
    ck(gear_count==1&&!bodies,"one owned helmet, no destroyed body");
}
static void native(){
    Armor_Stands a;
    ck(a.place({11,7,8},2)&&a.equip(0,0,gear())&&a.place({8,7,14},1)&&a.place({20,7,8},0),"three stands");
    a.clean();Dropped_Item_Manager d;
    auto selection=Armor_Stand_Blast::select(a,{8.5f,7.5f,8.5f},8.f,[](glm::ivec3 p){return p.z!=11;});
    ck(selection.count==1&&selection.indices[0]==0,"cover and range");
    ck(a.stands().size()==3&&!a.dirty()&&d.get_items().empty(),"read only before commit");
    auto unknown=Armor_Stand_Blast::select(a,{8.5f,7.5f,8.5f},8.f,[](glm::ivec3){return false;});
    ck(!unknown.count,"unknown source/path protected");
    ck(Armor_Stand_Blast::commit(a,selection,d)==1&&a.stands().size()==2&&a.dirty(),"remove only exposed owner");
    verify_drops(d);
    ck(a.stands()[0].cell.z==14&&a.stands()[1].cell.x==20,"remaining owners");
    std::cout<<"PASS source, range, cover, read-only selection, owned gear, removal.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[2]);const std::string mode=argv[1];
    if(mode=="native"){native();return 0;}
    const auto path=root/"armor_stands_superflat.txt";World_File file(root/"world.json");
    World_Generator g("Classic",31337,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    if(mode=="verify"){
        Armor_Stands a;ck(a.open(path)&&a.stands().size()==2,"two surviving stand owners");
        bool shield=false,far=false;
        for(const auto& s:a.stands()){shield|=s.cell.x==8&&s.cell.z==14;far|=s.cell.x==20&&s.cell.z==8;}
        ck(shield&&far,"shielded and distant stands survived");
        Chunk_Block_Grid grid;ck(file.load_chunk(0,0,0,key,grid)&&grid.get(8,7,8)==B::Air,"actual event removed source");
        std::ifstream in(root/"dropped_items_superflat.txt");Dropped_Item_Manager d;ck(in&&d.load(in),"saved drops");
        verify_drops(d);
        std::cout<<"PASS actual dynamite, exposed and protected stands, exact gear persisted.\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh");
    World_Settings s;s.name="Blast armor stands";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.difficulty=0;s.has_player_position=true;s.player_x=16.5f;s.player_y=12;s.player_z=24.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Entity_Drops,false);ck(file.save(s),"world");
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
    grid.set(8,7,8,B::Dynamite);
    for(int x=6;x<=10;++x)for(int y=7;y<=10;++y)grid.set(x,y,11,B::Stone);
    ck(file.save_chunk(0,0,0,key,grid)&&file.flush_chunks(key),"grid");
    Armor_Stands a;ck(a.place({11,7,8},2)&&a.equip(0,0,gear())&&a.place({8,7,14},1)&&a.place({20,7,8},0),"all stands seed");
    std::ofstream out(path);a.write(out);ck(bool(out),"stand save");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
