#include "mobs/village/Village_Bed.h"
#include "mobs/village/Village_System.h"
#include "mobs/navigation/Navigation_System.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/generation/Gpu_Template_Overlay.h"
#include "world/generation/Gpu_Village_Overlay_Catalog.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <set>
using B=Block_Types;using P=glm::ivec3;namespace fs=std::filesystem;using namespace std::chrono_literals;
static void ck(bool ok,const char*m){if(!ok)throw std::runtime_error(m);}
static constexpr P foot{8,705,6},head{8,705,7},extra{11,705,6},extra_head{12,705,6};
static constexpr glm::vec3 player{15.5f,705,15.5f};
static const char* saved="VILLAGE_1 3\nR 1 7.5 705 8.5 0 8 705 6 1 0 0 0 0 600 20 0\nR 2 9.5 705 8.5 0 8 705 7 1 0 0 0 0 600 20 0\nF 1 12\nF 2 12\n";
struct Claims {unsigned residents=0;std::set<std::tuple<int,int,int>> occupied;int food=0;};
static Claims parse(std::string_view text){
    Claims c;std::istringstream in{std::string(text)};std::string line;
    while(std::getline(in,line)){
        if(line.starts_with("R ")){std::istringstream row(line.substr(2));uint64_t id;float x,y,z;unsigned prof;int hx,hy,hz,home;ck(bool(row>>id>>x>>y>>z>>prof>>hx>>hy>>hz>>home),"read resident");if(home)ck(c.occupied.emplace(hx,hy,hz).second,"no duplicate bed owner");++c.residents;}
        else if(line.starts_with("F ")){std::istringstream row(line.substr(2));uint64_t id;int points;ck(bool(row>>id>>points),"food");c.food+=points;}
    }
    return c;
}
static void verify_claims(std::string_view text,int capacity){
    const auto c=parse(text);ck(c.residents==2&&int(c.occupied.size())==capacity&&c.food==24,"exact residents, home capacity and unspent food");
    ck(c.occupied.contains({foot.x,foot.y,foot.z}),"canonical foot claim");
    if(capacity==2)ck(c.occupied.contains({extra.x,extra.y,extra.z}),"second complete bed");
}
static void verify_pack(){
    const auto& pack=Structure_Pack::instance();ck(pack.ready(),"structure pack");
    Gpu_Village_Overlay_Catalog::Pack catalog;ck(Gpu_Village_Overlay_Catalog::build(pack,catalog)&&catalog.ready(),"GPU catalog");
    for(unsigned id=0;id<2;++id){
        const auto* t=pack.get(static_cast<Structure_Template_Id>(id));ck(t,"cottage");
        std::vector<Structure_Voxel> beds;for(auto b:t->voxels)if(Bed_Mechanics::is_bed(b.type))beds.push_back(b);
        ck(beds.size()==2&&(beds[0].flags&1u)&&(beds[1].flags&1u),"two rotating bed halves");
        const auto begin=catalog.words[3*id+2].x,end=catalog.words[3*id+2].y;int packed=0;
        for(int i=begin;i<end;++i){const auto v=catalog.words[Gpu_Village_Overlay_Catalog::template_count*3+i];if(Bed_Mechanics::is_bed(B(uint16_t(v.w)))){
            ck(uint32_t(v.w)&(1u<<24),"GPU rotate flag");++packed;
        }}ck(packed==2,"GPU catalog two halves");
        for(uint8_t r=0;r<4;++r){Structure_Instance inst;inst.rotation=r;P p0,p1;Structure_Pack::world_position(*t,inst,beds[0],p0.x,p0.y,p0.z);Structure_Pack::world_position(*t,inst,beds[1],p1.x,p1.y,p1.z);
            const auto meta=[&](Structure_Voxel b){return uint8_t((b.meta&~3u)|((b.meta+r)&3u));};
            ck(Bed_Mechanics::paired(meta(beds[0]),meta(beds[1]))&&Bed_Mechanics::companion(p0,meta(beds[0]))==p1&&Bed_Mechanics::companion(p1,meta(beds[1]))==p0,"four rotations consistent");
        }
    }
    std::cout<<"PASS both cottage templates, 8 rotations, GPU catalog exact flags\n";
}
struct EdgeWorld {
    bool neighbor=false;
    P get_chunk_coords_for_world(int x,int y,int z)const{return {x/32,y/32,z/32};}
    bool is_chunk_loaded(int x,int,int)const{return x==0||(x==1&&neighbor);}
    B get_block_world(int x,int y,int z)const{return (y==705&&z==8&&(x==31||x==32))?B(420):B::Air;}
    uint8_t get_block_meta_world(int x,int,int)const{return Block_Meta::facing_east|(x==32?8u:0u);}
};
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");verify_pack();
    EdgeWorld edge;ck(Village_Bed::probe(edge,{31,705,8}).status==Village_Bed::Status::Unknown,"unknown boundary");edge.neighbor=true;
    ck(Village_Bed::probe(edge,{32,705,8}).foot==P(31,705,8),"cross boundary canonical foot");
    const std::string mode=argv[1];const auto root=fs::path(argv[2]);const bool verify=mode=="verify";
    if(verify){std::ifstream in(root/"villagers.txt");ck(bool(in),"actual checkpoint");verify_claims(std::string(std::istreambuf_iterator<char>(in),{}),1);std::cout<<"PASS actual one bed one owner, both adults and 24 food preserved\n";return 0;}
    ck(fs::create_directories(root),"fresh");
    World_File file(root/"world.json");World_Settings s;s.name="Village beds";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="creative";s.difficulty=0;s.day_time=.25f;s.has_player_position=true;s.player_x=player.x;s.player_y=player.y;s.player_z=player.z;s.game_rules.set(World_Game_Rules::Rule::Daylight,false);s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(file.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    for(int x=4;x<=14;++x)for(int z=4;z<=14;++z){if(x==4||x==14||z==4||z==14)for(int y=1;y<=2;++y)b.set(x,y,z,B::Stone);b.set(x,3,z,B::Stone);}
    b.set(4,1,8,B(299));b.set(4,2,8,B(299));b.set_meta(4,1,8,1);b.set_meta(4,2,8,9);
    b.set(7,1,12,B::Torch);
    b.set(8,1,6,B(420));b.set(8,1,7,B(420));b.set_meta(8,1,6,2);b.set_meta(8,1,7,10);
    b.set(6,1,6,B(420)); // lone bed
    b.set(10,1,10,B(420));b.set(10,1,11,B(420));b.set_meta(10,1,10,2);b.set_meta(10,1,11,9); // mismatched
    ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"room");
    if(mode=="seed"){std::ofstream out(root/"villagers.txt");out<<saved;ck(bool(out),"residents");return 0;}
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,key);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto deadline=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<deadline){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(8ms);}
    ck(w.is_chunk_loaded(0,22,0),"resident");
    ck(Village_Bed::probe(w,head).foot==foot&&Village_Bed::probe(w,{6,705,6}).status==Village_Bed::Status::Invalid&&Village_Bed::probe(w,{10,705,10}).status==Village_Bed::Status::Invalid,"real pairs");
    const auto advance=[&](Village_System& v,int ticks){Mob_Nav::System nav;for(int n=0;n<ticks;++n)v.tick(.05f,player,false,w,nav,{},[](glm::vec3,float,float){return false;});};
    Village_System v;v.deserialize(saved);advance(v,265);verify_claims(v.serialize(),1);
    ck(w.set_block_pair_world(extra,extra_head,B(420),1,9),"second real bed");
    Village_System two;two.deserialize(saved);advance(two,265);verify_claims(two.serialize(),2);
    ck(w.set_block_world(extra_head.x,extra_head.y,extra_head.z,B::Air),"break second half");
    advance(two,380);verify_claims(two.serialize(),1);
    std::cout<<"PASS one home, two valid beds two claims, broken half revokes, no food spent\n";
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
