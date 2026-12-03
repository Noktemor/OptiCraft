#include "world/generation/Generation_Overlay.h"
#include "world/generation/Gpu_Overlay_Work.h"
#include <cassert>
#include <cstdint>
#include <iostream>
#include <vector>

// Проверка порядка наложения: CPU и native GPU-сцена должны сохранить
// записи подземелья после собственной стадии декораций.
struct Dungeon_Overlay_Mock {
    bool may_decorate_chunk(int,int,int) const {return false;}
    void decorate_column(Generation_Overlay&,int,int) const {}
    void place_villages_in_chunk(Generation_Overlay&) const {}
    void place_temples_in_chunk(Generation_Overlay&) const {}
    void place_oceans_in_chunk(Generation_Overlay&) const {}
    void place_fortresses_in_chunk(Generation_Overlay&) const {}
    void place_mines_in_chunk(Generation_Overlay& out) const {
        out.set_block(4,10,7,Block_Types::Mine_Rail);
    }
    void place_dungeons_in_chunk(Generation_Overlay& out) const {
        out.set_block(31,3,0,Block_Types::Chest);
        out.set_block(0,3,0,Block_Types::Dungeon_Spawner);
        out.set_block(15,4,15,Block_Types::Air);
    }
};
int main(){
    Dungeon_Overlay_Mock mock;
    for(bool gpu:{false,true}){
        std::vector<uint32_t> ops;
        Generation_Overlay out(0,0,0,ops,nullptr,nullptr,gpu);
        collect_generation_overlay(mock,out);
        assert(ops.size()==(gpu?8192u+4u:4u));
        assert(ops[ops.size()-4]==((uint32_t(3)<<26)|(uint32_t(0)<<21)|(uint32_t(31)<<16)|uint16_t(Block_Types::Chest)));
        assert(ops[ops.size()-3]==((uint32_t(3)<<26)|(uint32_t(0)<<21)|(uint32_t(0)<<16)|uint16_t(Block_Types::Dungeon_Spawner)));
        assert(ops.back()==((uint32_t(10)<<26)|(uint32_t(7)<<21)|(uint32_t(4)<<16)|uint16_t(Block_Types::Mine_Rail)));
        Gpu_Overlay_Work certified;
        assert(certified.prepare_certified_snapshot(0,ops));
        assert(certified.valid_certified_snapshot_input());
    }
    std::cout<<"dungeon native/CPU overlay: ordered commands and GPU certification passed\n";
}
