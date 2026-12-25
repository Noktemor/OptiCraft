#include "entities/animals/Horse.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using namespace std::chrono_literals;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[1]);ck(std::filesystem::create_directory(root),"fresh root");
    World_File f(root/"world.json");World_Settings st;st.seed=31337;st.generation_algorithm=9;st.dimension="superflat";ck(f.save(st),"settings");
    auto g=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)grid.set(x,6,z,B::Stone);
    ck(f.save_chunk(0,0,0,g->get_storage_key(),grid)&&f.flush_chunks(g->get_storage_key()),"floor");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto until=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<until){w.update_player_position(12,7,12);std::this_thread::sleep_for(8ms);}ck(w.is_chunk_loaded(0,0,0),"resident");
    const auto measure=[&](Equine::Kind kind,uint8_t grade){
        Horse horse("Jump fixture",{12.5f,7.f,12.5f},kind);
        ck(horse.set_jump_grade(grade)&&horse.load_equine_model(),"real graded equine");horse.restore_tamed(Config::horse_max_health,0.f,{},B::Air,B::Air,B::Air);ck(horse.equip_saddle()&&horse.mount(),"saddled mount");
        Horse_Context context;context.player_position=horse.get_position();context.player_alive=true;Horse_Ride_Input drive;drive.controls_active=true;
        const auto tick=[&]{horse.update(.05f,w,context,drive);};
        for(int i=0;i<15;++i)tick();
        const float floor=horse.get_position().y;
        auto jump=[&](int hold){
            drive.jump=true;drive.jump_held=hold>0;tick();drive.jump=false;
            for(int i=1;i<hold;++i)tick();
            if(hold){
                ck(std::abs(horse.get_position().y-floor)<.03f,"no jump before release");
                ck(horse.jump_charge()>.99f,"peak charge");
                drive.jump_held=false;tick();
            }
            float top=horse.get_position().y;
            for(int i=0;i<65;++i){tick();top=std::max(top,horse.get_position().y);}
            ck(std::abs(horse.get_position().y-floor)<.05f&&horse.get_health()==horse.max_health(),"landed without own-jump damage");
            return top-floor;
        };
        const auto tap=jump(0),full=jump(10);
        ck(tap>.8f&&tap<1.4f&&full>2.f&&full<5.4f&&full>tap*2.f,"short and charged heights");
        drive.jump=true;drive.jump_held=true;tick();drive.jump=false;for(int i=0;i<7;++i)tick();
        drive.controls_active=false;drive.jump_held=false;tick();drive.controls_active=true;
        for(int i=0;i<20;++i){tick();ck(std::abs(horse.get_position().y-floor)<.05f,"opening UI cancels charged jump");}
        ck(horse.jump_charge()==0.f,"zero charge after cancel");
        std::cout<<Equine::name(kind)<<" grade "<<unsigned(grade)<<" tap "<<tap<<" full "<<full<<" blocks\n";return full;
    };
    float last=0.f;for(uint8_t grade=1;grade<=5;++grade){const float h=measure(Equine::Kind::Horse,grade);ck(h>last+.25f,"strictly increasing real jump profile");last=h;}
    Horse fall("External fall",{12.5f,17.f,12.5f},Equine::Kind::Horse);
    ck(fall.load_equine_model(),"fall equine");fall.restore_tamed(Config::horse_max_health,0.f,{},B::Air,B::Air,B::Air);
    ck(fall.mount(),"fall mount");Horse_Context ctx;ctx.player_alive=true;ctx.player_position=fall.get_position();Horse_Ride_Input input;input.controls_active=true;
    for(int tick=0;tick<80;++tick)fall.update(.05f,w,ctx,input);
    ck(fall.get_health()<fall.max_health()&&fall.get_health()>0.f,"external fall still damages");
    std::cout<<"External fall health "<<fall.get_health()<<"/"<<fall.max_health()<<"\n";
    std::cout<<"PASS five actual jumping grades and unchanged short taps/cancellation.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
