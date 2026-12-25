#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/blocks/Bed_Mechanics.h"
#include "entities/items/Dropped_Item.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool v,const char* m){if(!v)throw std::runtime_error(m);}
static constexpr Bed_Respawn::Anchor original{50,65,50,0};
int main(int argc,char** argv)try{
    ck(argc==4&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1],dim=argv[2];const std::filesystem::path path(argv[3]);
    ck(dim=="nether"||dim=="end"||dim=="overworld","dimension");
    const auto d=dim=="nether"?Dimension_Id::Nether:dim=="end"?Dimension_Id::End:Dimension_Id::Overworld;
    World_Generator g("Classic",31337,d);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    const auto key=g.get_storage_key();World_File file(path/"world.json");
    const B bed=B(420);ck(Bed_Mechanics::is_bed(bed),"bed registered");
    const bool normal=dim=="overworld";
    if(mode=="verify"||mode=="verify_thunder"){
        Chunk_Block_Grid b;World_Settings saved;ck(file.load(saved)&&file.load_chunk(0,0,0,key,b),"durable section and settings");
        if(normal){
            ck(b.get(16,17,14)==bed&&b.get(16,17,13)==bed,"normal pair retained");
            ck(saved.bed_respawn==Bed_Respawn::Anchor{16,17,13,Block_Meta::facing_north}&&saved.day_count>=1,"ordinary sleep anchor and morning");
            if(mode=="verify_thunder")ck(saved.day_count==1,"only accepted sleep advanced the day");
        }else{
            ck(b.get(16,17,14)==B::Air&&b.get(16,17,13)==B::Air,"both source halves consumed");
            ck(b.get(17,17,13)==B::Air,"adjacent ordinary block affected");
            ck(saved.bed_respawn==original&&saved.day_count==0,"old respawn anchor and day count retained");
            std::ifstream in(path/("dropped_items_"+dim+".txt"));ck(bool(in),"dimension drops file");Dropped_Item_Manager drops;ck(drops.load(in),"durable drops");for(const auto& item:drops.get_items())ck(!Bed_Mechanics::is_bed(item.stack.type),"no source bed loot");
        }
        std::cout<<"PASS "<<dim<<" durable bed "<<(normal?"sleep and anchor":"consumed with no bed drop, anchor unchanged")<<"\n";return 0;
    }
    ck(mode=="seed"&&!std::filesystem::exists(path)&&std::filesystem::create_directories(path),"disposable world");
    World_Settings s;s.name="Dimension beds";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension=dim;s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=17.f;s.player_z=16.5f;s.day_time=.78f;s.bed_respawn=original;
    ck(file.save(s),"world");
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=16;++y)b.set(x,y,z,B::Stone);
    b.set(16,17,14,bed);b.set_meta(16,17,14,Block_Meta::facing_north);
    b.set(16,17,13,bed);b.set_meta(16,17,13,Block_Meta::facing_north|Bed_Mechanics::kHead);
    b.set(17,17,13,B::Dirt);
    ck(file.save_chunk(0,0,0,key,b)&&file.flush_chunks(key),"arena");
    std::cout<<"PASS seeded "<<dim<<" with both bed halves and earlier respawn anchor.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
