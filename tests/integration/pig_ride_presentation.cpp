// Headless production world/renderer-owner fixture. Provide a disposable world directory.
#include "entities/animals/Pig.h"
#include "rendering/Shader.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>

using B=Block_Types;
static void require(bool p,const char* reason){if(!p)throw std::runtime_error(reason);}
int main(int argc,char** argv)try{
    using namespace std::chrono_literals;
    require(argc==2,"disposable world path required");
    const std::filesystem::path dir=argv[1];
    require(std::filesystem::create_directory(dir),"new disposable world only");
    require(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"native atlases");
    World_File file(dir/"world.json");World_Settings settings;settings.name="Pig rider clearance fixture";
    settings.generation_algorithm=9;settings.seed=12345;
    require(file.save(settings),"save world settings");
    auto gen=std::make_shared<World_Generator>("Classic",12345,Dimension_Id::Overworld);
    gen->set_generation_algorithm(9);
    Chunk_Block_Grid blocks;
    for(int z=0;z<32;z++)for(int x=0;x<32;x++)blocks.set(x,5,z,B::Stone);
    for(int z=6;z<=10;z++)for(int x=12;x<=15;x++)blocks.set(x,6,z,B::Stone);
    for(int z=14;z<=18;z++)for(int y=6;y<=9;y++)blocks.set(12,y,z,B::Stone);
    for(int z=22;z<=26;z++)for(int x=12;x<=15;x++)blocks.set(x,8,z,B::Stone);
    require(file.save_chunk(0,0,0,gen->get_storage_key(),blocks)&&file.flush_chunks(gen->get_storage_key()),"persist real floor and fixtures");
    Chunk_Manager chunks(1,false);
    chunks.set_world_generator(gen);chunks.set_world_storage(file,gen->get_storage_key());
    chunks.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    chunks.set_load_radius(1);chunks.set_vertical_radius(1);
    const auto stop=std::chrono::steady_clock::now()+30s;
    while(!chunks.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<stop){
        chunks.update_player_position(8.5f,6.f,8.5f);std::this_thread::sleep_for(8ms);
    }
    require(chunks.is_chunk_loaded(0,0,0)&&chunks.get_block_world(12,8,24)==B::Stone,"fixture is physically resident");
    auto make=[](float z){
        auto p=std::make_unique<Pig>("Guide witness",glm::vec3(8.5f,6.f,z));
        require(p->load_model("assets/mobs/pig.glb"),"base pig model");
        return p;
    };
    auto p=make(8.5f);
    Shader shader; const glm::mat4 identity(1.f);
    auto gl_count=[&](std::size_t n){
        std::size_t draws=0;
        const Mob::GL_Entity_Sink sink=[&](Mob::GL_Draw&& draw){require(draw.model&&draw.motion.id,"GL owner draw");++draws;};
        Mob::Scoped_GL_Entity_Sink scope(sink);
        p->render(shader,identity,identity,1.f);
        require(draws==n,"GL draw count");
    };
    auto vk_count=[&](std::size_t n){
        std::size_t draws=0;
        const Mob::EntitySink sink=[&](OptiCraft::Vulkan::EntityDraw&& draw){require(draw.asset&&draw.motion.id,"Vulkan owner draw");++draws;};
        Mob::ScopedEntitySink scope(sink);
        p->render(shader,identity,identity,1.f);
        require(draws==n,"Vulkan draw count");
    };
    require(!p->saddled(),"ordinary pig unsaddled");gl_count(1);vk_count(1);
    p->set_saddled(true);require(p->saddled(),"saddle state");gl_count(2);vk_count(2);
    p->set_saddled(false);gl_count(1);vk_count(1);p->set_saddled(true);
    const Pig_Ride::Input drive{true,true,{1.f,0.f,0.f}};
    const Pig_Ride::Input idle{true,false,{1.f,0.f,0.f}};
    for(int i=0;i<60;++i)p->update(1.f/60.f,chunks,nullptr,drive);
    require(p->get_position().x>11.3f&&p->get_position().x<11.7f,"3 blocks/s orientation");
    const auto held=p->get_position();
    for(int i=0;i<30;++i)p->update(1.f/60.f,chunks,nullptr,idle);
    require(std::abs(p->get_position().x-held.x)<.0001f,"guide removal stops intentional drive");
    for(int i=0;i<35;++i)p->update(1.f/60.f,chunks,nullptr,drive);
    require(p->get_position().x>12.1f&&p->get_position().y>6.9f,"clear one-block curb stepped");
    gl_count(2);vk_count(2);
    const auto wall=make(16.5f),ceiling=make(24.5f);
    for(auto* other:{wall.get(),ceiling.get()}){
        other->set_saddled(true);
        for(int i=0;i<150;++i)other->update(1.f/60.f,chunks,nullptr,drive);
        require(other->get_position().x<11.71f&&other->get_position().x>11.5f,"wall/low ceiling stop safely");
        require(other->get_position().y<6.1f,"did not step through obstruction");
    }
    std::cout<<"PASS stock Pig body and attached saddle in OpenGL/Vulkan frame captures; 3 blocks/s, stop on guide removal, clear curb, solid wall and low ceiling prevented\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
