#include "entities/animals/Horse.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <deque>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>

using B=Block_Types;
static void require(bool p,const char* message){if(!p)throw std::runtime_error(message);}
static auto pack(Equine::Kind kind,glm::vec3 at){
    auto a=std::make_unique<Horse>("Caravan fixture",at,kind);
    require(a->load_equine_model(),"equine model");
    a->restore_tamed(Config::horse_max_health,90.f,{},B::Air,B::Air,B::Air);
    if(Equine::carries_pack(kind))require(a->attach_pack(),"equine is tamed and takes cargo");
    return a;
}

int main(int argc,char** argv)try{
    using namespace std::chrono_literals;
    require(argc==2,"supply a new disposable directory");
    const std::filesystem::path path=argv[1];
    require(std::filesystem::create_directory(path),"fresh fixture");
    require(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"stock atlases");
    World_File file(path/"world.json");World_Settings settings;settings.name="Caravan motion fixture";
    settings.generation_algorithm=9;settings.seed=12345;
    require(file.save(settings),"save metadata");
    auto gen=std::make_shared<World_Generator>("Classic",12345,Dimension_Id::Overworld);
    gen->set_generation_algorithm(9);
    Chunk_Block_Grid blocks;
    for(int z=0;z<32;++z)for(int x=0;x<32;++x)blocks.set(x,5,z,B::Stone);
    // Tall east-facing barrier; the nearest valid continuation is around the
    // south end via a two-cell corner. There is no legal straight-line route.
    for(int y=6;y<11;++y)for(int z=6;z<=16;++z)blocks.set(14,y,z,B::Stone);
    require(file.save_chunk(0,0,0,gen->get_storage_key(),blocks)&&file.flush_chunks(gen->get_storage_key()),"persist actual terrain");
    Chunk_Manager chunks(1,false);chunks.set_world_generator(gen);chunks.set_world_storage(file,gen->get_storage_key());
    chunks.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    chunks.set_load_radius(1);chunks.set_vertical_radius(1);
    const glm::vec3 start{8.5f,6.f,13.5f},goal{22.5f,6.f,13.5f};
    const auto until=std::chrono::steady_clock::now()+30s;
    while(!chunks.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<until){
        chunks.update_player_position(start.x,start.y,start.z);std::this_thread::sleep_for(8ms);
    }
    require(chunks.is_chunk_loaded(0,0,0)&&chunks.get_block_world(14,8,13)==B::Stone,"live wall");
    auto donkey=pack(Equine::Kind::Donkey,start);
    Horse_Context ctx;ctx.caravan_active=true;ctx.caravan_goal=goal;
    for(int i=0;i<80;++i)donkey->update(.05f,chunks,ctx,{},nullptr);
    require(glm::length(glm::vec2(donkey->get_position().x-start.x,donkey->get_position().z-start.z))<.01f,
            "no nav: no movement through unverified route");
    Mob_Nav::System nav;
    donkey->update(.05f,chunks,ctx,{},&nav);
    require(std::abs(donkey->get_position().x-start.x)<.01f,"pending route does not move by direct estimate");
    bool around=false;float top=0.f;
    for(int i=0;i<440;++i){
        nav.tick(chunks,donkey->get_position());
        donkey->update(.05f,chunks,ctx,{},&nav);
        const auto p=donkey->get_position();
        if(i%40==0)std::clog<<"i="<<i<<" p="<<p.x<<","<<p.y<<","<<p.z<<" speed="<<donkey->get_speed()<<"\n";
        top=std::max(top,donkey->get_speed());
        constexpr float radius=Config::horse_width*.5f-.001f;
        const bool hits_wall=p.x+radius>=14.f&&p.x-radius<15.f&&p.z+radius>=6.f&&p.z-radius<17.f;
        require(!hits_wall,"never entered obstructed horse-width space");
        require(p.y<6.25f,"no bump jumping through tall wall");
        around|=p.z>=17.498f||p.z<=5.5f;
        if(glm::length(p-goal)<.9f)break;
        std::this_thread::sleep_for(4ms);
    }
    std::clog<<"final: "<<donkey->get_position().x<<","<<donkey->get_position().y<<","<<donkey->get_position().z<<" around "<<around<<" top "<<top<<"\n";
    require(around&&glm::length(donkey->get_position()-goal)<1.3f&&top>2.5f&&top<5.46f,
            "calculated route navigated around wall with bounded follow pace");
    ctx.caravan_goal.reset();const auto held=donkey->get_position();
    for(int i=0;i<80;++i)donkey->update(.05f,chunks,ctx,{},&nav);
    require(glm::length(donkey->get_position()-held)<.1f&&donkey->get_speed()<.01f,"waiting brake suppresses idle and owner seeking");
    donkey->on_nearby_threat(held+glm::vec3(-2.f,0.f,0.f),true);
    for(int i=0;i<8;++i)donkey->update(.05f,chunks,ctx,{},nullptr);
    require(glm::length(donkey->get_position()-held)>.3f,"urgent flee is not puppeted by stop intent");

    auto close=pack(Equine::Kind::Donkey,{5.5f,6.f,22.5f});
    Horse_Context close_ctx;close_ctx.caravan_active=true;close_ctx.caravan_goal=glm::vec3(6.06f,6.f,22.5f);
    for(int i=0;i<8;++i)close->update(.05f,chunks,close_ctx,{},&nav);
    require(std::abs(close->get_position().x-6.06f)<.22f,"resident sub-.7 breadcrumb reached; no engine early-stop");
    auto walker=pack(Equine::Kind::Mule,{4.5f,6.f,25.5f});
    Horse_Context walk;walk.caravan_active=true;
    std::deque<glm::vec3> trail;
    float actual_leader=6.5f,last_sample=5.25f,max_gap=0.f;
    trail.push_back({last_sample,6.f,25.5f});
    for(int i=0;i<91;++i){
        actual_leader+=.25f; // real stock 5 blocks/s at 20Hz
        while(actual_leader-last_sample>=.75f){
            last_sample+=.75f;trail.push_back({last_sample,6.f,25.5f});
        }
        while(!trail.empty()&&glm::length(walker->get_position()-trail.front())<=.45f)trail.pop_front();
        walk.caravan_goal=trail.empty()?std::optional<glm::vec3>{}:trail.front();
        nav.tick(chunks,walker->get_position());
        walker->update(.05f,chunks,walk,{},&nav);
        if(i>=15)max_gap=std::max(max_gap,actual_leader-walker->get_position().x);
    }
    require(walker->get_position().x>24.f&&max_gap<4.5f,"sustains stock 5/s at .75m FIFO spacing over 22m");
    std::cout<<"PASS sub-.7 direct breadcrumb, 22m normal-walk stream gap "<<max_gap<<'\n';
    auto lead=pack(Equine::Kind::Mule,{4.5f,6.f,24.5f});
    auto ordinary=pack(Equine::Kind::Horse,{4.5f,6.f,27.5f});
    require(lead->equip_saddle()&&ordinary->equip_saddle()&&lead->mount()&&ordinary->mount(),"actual riding setup");
    Horse_Context capped;capped.caravan_ride_cap=3.9f;
    Horse_Ride_Input ride;ride.throttle=1.f;ride.wish_dir={1.f,0.f,0.f};
    Horse_Context stock;float normal=0.f,capped_max=0.f;
    for(int i=0;i<42;++i){
        ride.sprint_toggle=i==0;ride.handbrake=i>35;
        lead->update(.05f,chunks,capped,ride,nullptr);
        ordinary->update(.05f,chunks,stock,ride,nullptr);
        normal=std::max(normal,ordinary->get_speed());
        capped_max=std::max(capped_max,lead->get_speed());
    }
    require(capped_max>3.5f&&capped_max<3.901f&&normal>7.f,"leader hard norm cap only when enabled including sprint/drift");
    std::cout<<"PASS dormant/pending brake, actual detour at follow cap "<<top
             <<", wait brake, panic escape; lead "<<capped_max<<", ordinary ridden "<<normal<<'\n';
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
