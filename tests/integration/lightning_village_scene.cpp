#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/village/Village_System.h"
#include "entities/hostile/Hostile_Kind.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <chrono>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static bool row_has(const std::string& data,char type,unsigned id){
    std::istringstream in(data);std::string line;while(std::getline(in,line)){std::istringstream row(line);char k;unsigned n;if(row>>k>>n&&k==type&&n==id)return true;}return false;
}
int main(int argc,char**argv)try{
    ck((argc==3||argc==4)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[1]);const auto mode=std::string(argv[2]);constexpr int cy=22,y=705;
    auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    const auto path=root/"villagers.txt";
    World_File file(root/"world.json");
    if(argc==4&&std::string(argv[3])=="--verify"){
        std::ifstream v(path);ck(bool(v),"village persistence");std::string text((std::istreambuf_iterator<char>(v)),{});
        if(mode=="villager"){
            ck(!row_has(text,'R',1)&&row_has(text,'R',2),"source villager consumed, sheltered resident retained");
            std::ifstream in(root/"wild_mobs.txt");ck(bool(in),"witch persisted");Wild_Mob_Save::Store store;store.load(in);unsigned witches=0;
            store.each([&](const auto&r){if(r.group==Wild_Mob_Save::Group::Hostile&&r.kind==unsigned(Hostile_Kind::Witch)&&glm::distance(r.position,glm::vec3(16.5f,y,14.5f))<4.f)++witches;});
            ck(witches==1,"exactly one nearby witch");
        }else{
            std::istringstream in(text);std::string line;bool hit=false,covered=false;
            while(std::getline(in,line)){std::istringstream row(line);char k;int id;glm::vec3 pos,home;float hp;
                if(!(row>>k>>id>>pos.x>>pos.y>>pos.z>>home.x>>home.y>>home.z>>hp)||k!='G')continue;
                if(id==1){
                    if(mode=="shelter"){
                        const auto expected=std::getenv("OPTICRAFT_EXPECT_GOLEM_HP");
                        ck(expected&&pos.x>=20.f&&pos.x<25.f&&pos.z>=11.f&&pos.z<18.f&&hp==float(std::stoi(expected)),"guardian reached roof, no further damage");
                    }
                    else ck(hp==87.f,"open iron guardian hit once, 13 HP");
                    hit=true;
                }
                if(id==2){ck(hp==100.f,"roofed guardian protected");covered=true;}}
            ck(hit&&(mode=="shelter"||covered),"expected guardians persist");
        }
        std::cout<<"PASS durable "<<mode<<" lightning effects.\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Lightning village";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=y;s.player_z=18.5f;
    ck(file.save(s),"world");
    for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
        if(cx==1&&cz==0&&mode=="guardian"){
            for(int x=5;x<=11;++x)for(int z=13;z<=19;++z)b.set(x,5,z,B::Stone);
        }
        if(cx==0&&cz==0){
            if(mode=="villager"){
                for(auto p:std::array<glm::ivec2,8>{{{15,14},{17,14},{16,13},{16,15},{17,16},{19,16},{18,15},{18,17}}})
                    for(int h=1;h<=2;++h)b.set(p.x,h,p.y,B::Stone);
                b.set(18,3,16,B::Stone);
            }else if(mode=="shelter"){
                for(int x=20;x<=24;++x)for(int z=11;z<=17;++z)b.set(x,5,z,B::Stone);
            }
        }
        ck(file.save_chunk(cx,cy,cz,key,b),"platform");
    }
    ck(file.flush_chunks(key),"flush");
    std::ostringstream data;data<<"VILLAGE_1 3\n";
    if(mode=="villager"){
        data<<"R 1 16.5 705 14.5 0 0 0 0 0 0 0 0 0 600 20 0\n";
        data<<"R 2 18.5 705 16.5 0 0 0 0 0 0 0 0 0 600 20 0\n";
    }else{
        data<<"G 1 16.5 705 14.5 16.5 705 14.5 100\n";
        if(mode=="guardian")data<<"G 2 40.5 705 16.5 40.5 705 16.5 100\n";
    }
    {std::ofstream out(path);out<<data.str();ck(bool(out),"village file");}
    if(argc==4){
        ck(std::string(argv[3])=="--native"&&(mode=="villager"||mode=="guardian"),"native test mode");
        Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(file,key);w.set_vertical_radius(1);
        auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(25);
        while(!w.is_chunk_loaded(0,cy,0)&&std::chrono::steady_clock::now()<deadline){w.update_player_position(16.5f,y,18.5f);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
        ck(w.is_chunk_loaded(0,cy,0),"actual resident section");
        if(mode=="guardian"){
            while((!w.is_chunk_loaded(1,cy,0)||!w.precipitation_open_column({16,y+2,14}))&&std::chrono::steady_clock::now()<deadline){
                w.update_player_position(16.5f,y,18.5f);std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            ck(w.is_chunk_loaded(1,cy,0)&&w.precipitation_open_column({16,y+2,14})&&!w.precipitation_open_column({40,y+2,16}),"exact exposed and covered golem columns");
            Village_System villages;villages.deserialize(data.str());
            const auto candidate=villages.lightning_conductor({16.5f,y,18.5f},{40.5f,y+2,16.5f},w);
            ck(candidate&&candidate->kind==Lightning_Attraction::Kind::Golem&&candidate->index==0&&candidate->iron_pieces==4,"select uncovered iron over nearer covered iron");
            ck(villages.hit_lightning_conductor(*candidate)==1&&villages.serialize().find("G 1 16.5 705 14.5 16.5 705 14.5 87 ")!=std::string::npos,"13 HP exact");
            Village_System snow; snow.deserialize("VILLAGE_1 4\nG 3 16.5 705 14.5 16.5 705 14.5 4 \"1 0 0 0 0\" 2\n");
            ck(snow.golem_count()==1&&!snow.lightning_conductor({16.5f,y,18.5f},{16.5f,y,14.5f},w),"snow guardian never conductor");
            std::cout<<"PASS iron golem candidate, 13 HP, roof exclusion, snow exclusion.\n";return 0;
        }
        while(!w.precipitation_open_column({16,y,14})&&std::chrono::steady_clock::now()<deadline){
            w.update_player_position(16.5f,y,18.5f);std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        ck(w.precipitation_open_column({16,y,14})&&!w.precipitation_open_column({18,y,16}),"native exact exposure");
        Village_System villages;villages.deserialize(data.str());
        std::cout<<villages.serialize()<<std::flush;
        const glm::vec3 strike(16.5f,y+1,16.5f);
        unsigned attempts=0;
        auto none=villages.lightning_strike(strike,3,5,w,[&](auto){++attempts;return false;});
        std::cout<<"reject="<<none.transformed<<" attempts="<<attempts<<"\n"<<std::flush;
        ck(none.transformed==0&&attempts==1&&row_has(villages.serialize(),'R',1)&&row_has(villages.serialize(),'R',2),"reject preserves original");
        auto yes=villages.lightning_strike(strike,3,5,w,[&](auto p){ck(p.x==16.5f&&p.z==14.5f,"correct open resident");++attempts;return true;});
        ck(yes.transformed==1&&attempts==2&&!row_has(villages.serialize(),'R',1)&&row_has(villages.serialize(),'R',2),"commit once and covered safe");
        auto repeat=villages.lightning_strike(strike,3,5,w,[&](auto){++attempts;return true;});
        ck(repeat.transformed==0&&attempts==2,"never duplicate");
        std::cout<<"PASS real roof proof, no resident loss on rejected admission, one committed transformation, no repeat.\n";return 0;
    }
    std::cout<<"PASS seeded "<<mode<<" lightning exposure scene.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
