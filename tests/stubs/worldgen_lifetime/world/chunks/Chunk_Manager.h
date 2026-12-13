#pragma once
#include <atomic>
#include <memory>
#include <vector>
#include <span>
#include <thread>
#include "world/generation/Gpu_Owned_Worldgen_Input.h"
#include "world/generation/OwnedGpuRegionMode.h"
#include "world/chunks/Gpu_Claim_Read_View.h"
struct Position {int x=0,y=0,z=0;bool operator==(const Position&)const=default;};
enum class Dimension_Id {Overworld,Nether};enum class Terrain_Mode{Noise};
struct Dimension {Dimension_Id id=Dimension_Id::Overworld;Terrain_Mode terrain=Terrain_Mode::Noise;bool ground=true,sky_islands=true;};
struct World_Generator {
    Dimension dim;uint32_t algorithm=4;bool emitHybrid=true;mutable std::atomic<int> calls{0}; mutable std::atomic<bool> holdPreparation{false};
    Dimension_Id get_dimension_id()const{return dim.id;}
    const Dimension& get_dimension()const{return dim;}
    uint32_t get_generation_algorithm()const{return algorithm;}
    bool hybrid_gpu_level_supported(int y)const{return OwnedGpuRegionMode::cpuPreparedRegion(true,algorithm,dim.id==Dimension_Id::Overworld,dim.sky_islands,std::span(&y,1));}
    bool owned_gpu_identity_current(int id)const{return id==1;}
    bool prepare_owned_gpu_input(int x,int y,int z,Gpu_Owned_Worldgen_Input& out,bool,bool prefer)const{++calls;while(holdPreparation.load())std::this_thread::yield();out={x,y,z,emitHybrid&&prefer&&hybrid_gpu_level_supported(y)};return true;}
    bool prepare_owned_gpu_column(int x,int z,const std::vector<int>& ys,std::vector<Gpu_Owned_Worldgen_Input>& out,bool strict,bool prefer)const{for(auto y:ys){Gpu_Owned_Worldgen_Input item;prepare_owned_gpu_input(x,y,z,item,strict,prefer);out.push_back(item);}return true;}
};
struct Region_File;
struct Chunk_Manager {
    struct Gpu_Generation_Request{Position position;Dimension_Id dimension;uint64_t claim=0,generation=0;std::shared_ptr<Region_File> recovery_region{};};
    std::shared_ptr<OptiCraft::Gpu_Claim_Read_View> view=std::make_shared<OptiCraft::Gpu_Claim_Read_View>();
    std::vector<uint64_t> canceled;
    std::shared_ptr<const OptiCraft::Gpu_Claim_Read_View> gpu_claim_read_view(){return view;}
    bool defer_gpu_chunk_claim_cancel(Position,uint64_t id,uint64_t){canceled.push_back(id);return true;}
};
