#ifdef NDEBUG
#undef NDEBUG
#endif
// Link with the game objects in place of main.cpp, run from the source tree.
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk.h"
#include "world/decoration/Item_Frames.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string_view>

using B=Block_Types;
int main(int argc,char** argv) {
    assert(argc==3 && Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const auto root=std::filesystem::path(argv[1]);
    const auto file=root/"item_frames_superflat.txt";
    if (std::string_view(argv[2])=="verify") {
        Item_Frames frames;
        assert(frames.open(file) && frames.frames().size()==2);
        assert(frames.frames()[0].item.type==B::Wayfarer_Compass && frames.frames()[0].angle==0);
        assert(frames.frames()[1].item.type==B::Wayfarer_Compass && frames.frames()[1].angle==3);
        assert(frames.comparator_signal({6,67,8},{0,0,1})==1);
        assert(frames.comparator_signal({9,67,8},{0,0,1})==4);
        std::cout<<"PASS saved both compasses, original orientation and comparator readings.\n";
        return 0;
    }
    assert(std::string_view(argv[2])=="create");
    std::filesystem::create_directories(root);
    World_Settings s;
    s.name="AutoTest"; s.dimension="superflat"; s.game_mode="survival";
    s.seed=31337; s.generation_algorithm=9; s.hydrology_revision=2; s.day_time=.25;
    s.has_player_position=true; s.player_x=8.f; s.player_y=66.f; s.player_z=12.9f;
    World_File world(root/"world.json"); assert(world.save(s));
    Chunk_Block_Grid room;
    for(int x=0;x<32;++x)
        for(int z=0;z<32;++z)
            for(int y=0;y<16;++y)
                if (!(x>=2 && x<=14 && z>=9 && z<=19 && y>=2 && y<=7))
                    room.set(x,y,z,B::Stone);
    for (int x:{3,12}) room.set(x,2,10,B::Torch);
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    assert(world.save_chunk(0,2,0,g.get_storage_key(),room));
    assert(world.flush_chunks(g.get_storage_key()));
    Item_Frames frames;
    assert(frames.place({6,67,8},2) && frames.display(0,{B::Wayfarer_Compass,1}));
    assert(frames.place({9,67,8},2) && frames.display(1,{B::Wayfarer_Compass,1}) && frames.rotate(1) && frames.rotate(1) && frames.rotate(1));
    std::ofstream os(file);frames.write(os);os.close();assert(os);
    std::cout<<"PASS two wall compasses on opposite sides of spawn, one rotated by 135 degrees.\n";
}
