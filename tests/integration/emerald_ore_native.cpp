#include <glad/gl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include "world/generation/World_Generator.h"
#include "world/generation/Gpu_Worldgen.h"
#include "world/generation/Emerald_Ore_Placement.h"
#include "world/chunks/Chunk.h"
#include "world/crafting/Recipe.h"
#include "world/crafting/Furnace.h"
#include "world/enchanting/Silk_Mining.h"
#include "world/blocks/Block_Interaction.h"
#include "entities/items/Dropped_Item.h"
#include "core/game/Hud_Item_Slot.h"
#include "utils/text/Localization.h"
#include "rendering/atlas/Atlas_Registry.h"
#ifdef OPTICRAFT_VULKAN_GAME_MIRROR
#include "rendering/vulkan/core/VulkanFrameRuntime.h"
#include "rendering/vulkan/worldgen/VulkanMaterialWorldgen.h"
#endif
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <array>
using B=Block_Types;using namespace Emerald_Ore_Placement;using Clock=std::chrono::steady_clock;
static void ck(bool x,const char* m){if(!x)throw std::runtime_error(m);}
static double ms(Clock::time_point t){return std::chrono::duration<double,std::milli>(Clock::now()-t).count();}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1];ck(mode=="gl"||mode=="vk","GPU mode");
    const auto& p=get_block_props(ore);
    ck(p.is_solid&&p.harvest_tier==3&&p.drop_id==unsigned(B::Emerald),"ore registry");
    ck(get_block_props(block).is_solid&&get_block_props(block).harvest_tier==3,"storage block registry");
    ck(Localization::get().set_language("ru")&&make_hud_slot({ore,1}).name=="Изумрудная руда"&&make_hud_slot({block,1}).name=="Изумрудный блок","locale");
    ck(!Block_Interaction::can_harvest(ore,{B(87),1})&&Block_Interaction::can_harvest(ore,{B(92),1}),"actual harvest tier");
    std::array<Item_Stack,9> grid;grid.fill({B::Emerald,1});
    auto recipe=Recipe_Registry::get_instance().match(grid);ck(recipe&&recipe->output_type==block&&recipe->output_count==1,"compress nine gems");
    grid.fill({});grid[7]={block,1};recipe=Recipe_Registry::get_instance().match(grid);ck(recipe&&recipe->output_type==B::Emerald&&recipe->output_count==9,"decompress exactly");
    auto furnace=Block_Entity::make(Block_Entity_Type::Furnace);furnace.slots[0]={ore,1};furnace.slots[1]={B::Coal,1};
    ck(Furnace::tick(furnace,10.f,Smelting_Registry::get_instance()).completed&&furnace.slots[2].type==B::Emerald&&furnace.slots[2].count==1,"actual smelt");
    Dropped_Item_Manager loot;unsigned maxSeen=0,rolls=0;
    for(int level=0;level<=3;++level)for(int i=0;i<80;++i){
        loot.clear();std::function<void()> commit;
        ck(loot.prepare_player_drops({0,0,0},ore,true,level,{},commit),"loot plan");
        ck(loot.get_items().empty(),"no early publication");commit();commit();
        int gems=0,xp=0;for(const auto& item:loot.get_items()){
            if(item.stack.type==B::Emerald)gems+=item.stack.count;if(item.stack.type==B::Experience_Orb)xp+=item.experience;
        }
        ck(gems>=1&&gems<=1+level&&xp>=3&&xp<=7,"fortune and XP range");maxSeen=std::max(maxSeen,unsigned(gems));++rolls;
    }
    ck(maxSeen==4,"fortune III can produce four");
    Item_Stack silk{B(92),1};silk.enchant_silk_touch=1;ck(Silk_Mining::captures(ore,0,silk,true),"silk supported");
    loot.clear();std::function<void()> commit;ck(loot.prepare_player_drops({0,0,0},ore,true,0,{},commit,true),"silk loot");commit();
    ck(loot.get_items().size()==1&&loot.get_items()[0].stack.type==ore&&loot.get_items()[0].stack.count==1&&loot.get_items()[0].experience==0,"silk retains ore without XP");
    loot.clear();ck(loot.prepare_player_drops({0,0,0},ore,false,0,{},commit),"wrong tool");commit();ck(loot.get_items().empty(),"wrong tool no drop");
    std::cout<<"PASS catalog, two recipes, furnace, harvest tier, "<<rolls<<" real transactional loot rolls, Silk Touch, no wrong-tool drop.\n";
    ck(glfwInit(),"GLFW");glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    if(mode=="vk")glfwWindowHint(GLFW_CLIENT_API,GLFW_NO_API);
    else{glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,4);glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);}
    auto*w=glfwCreateWindow(96,96,"emerald parity",nullptr,nullptr);ck(w,"window");
    if(mode=="gl"){glfwMakeContextCurrent(w);ck(gladLoadGL((GLADloadfunc)glfwGetProcAddress),"glad");}
#ifdef OPTICRAFT_VULKAN_GAME_MIRROR
    OptiCraft::Vulkan::VulkanFrameRuntime vr;if(mode=="vk"){vr.initialize(w);VkPhysicalDeviceProperties props;vkGetPhysicalDeviceProperties(vr.physicalDevice(),&props);std::cout<<"VK="<<props.deviceName<<'\n';}
#endif
    size_t chunks=0,matched=0,found=0,dispatch=0,gpuPositive=0,mountain=0;double fillMs=0;
    {
      Gpu_Worldgen gl;
#ifdef OPTICRAFT_VULKAN_GAME_MIRROR
      std::unique_ptr<OptiCraft::Vulkan::VulkanMaterialWorldgen> vk;if(mode=="vk")vk=std::make_unique<OptiCraft::Vulkan::VulkanMaterialWorldgen>(vr);
#endif
      auto test=[&](World_Generator& g,int cx,int cz,bool allowed,bool requireCandidate){
        auto prep=g.prepare_chunk_column(cx,cz,{0});
        Chunk_Block_Grid cpu;auto t=Clock::now();g.generate_prepared_chunk(prep,0,cpu);fillMs+=ms(t);
        std::array<Block_ID,32768> ref{},other{};cpu.unpack(ref.data());unsigned local=0;
        for(int z=0;z<32;z+=8)for(int x=0;x<32;x+=8){
            const auto p=candidate(g.get_seed(),cell(cx*32+x),cell(cz*32+z));
            const int lx=p.x-cx*32,lz=p.z-cz*32;
            const auto actual=cpu.get(lx,p.y,lz);
            ck(actual==g.get_block(p.x,p.y,p.z),"single-block query equals chunk at candidate");
            if(actual==ore)++local;
        }
        unsigned all=0;for(size_t k=0;k<ref.size();++k)if(ref[k]==unsigned(ore)){
            ++all;ck(at(g.get_seed(),cx*32+int(k%32),int(k/1024),cz*32+int(k/32%32)),"only sparse candidate sites");
        }
        ck(all==local&&all<=16&&(allowed||all==0),"mountain-only bounded ore");
        if(requireCandidate)ck(all>0,"ore actually materialized");found+=all;mountain+=all>0;
        std::array<Gpu_Material_Column,1024> cols{};std::vector<int> ys;std::vector<size_t> indices;int x,z;
        ck(g.extract_gpu_material_columns(prep,cols,ys,indices,x,z)&&ys.size()==1,"GPU material request");
        std::vector<uint32_t> words;double device=0;
        bool started=mode=="gl"?gl.start(g,x,z,cols,ys)
#ifdef OPTICRAFT_VULKAN_GAME_MIRROR
            :vk->start(g,x,z,cols,ys,Gpu_Base_Region{});
#else
            :false;
#endif
        ck(started,"actual GPU dispatch");t=Clock::now();
        auto poll=[&]{if(mode=="gl")return gl.poll(words,device);
#ifdef OPTICRAFT_VULKAN_GAME_MIRROR
            return vk->poll(words,device);
#else
            return false;
#endif
        };
        while(!poll()){ck(ms(t)<20000,"GPU timeout");std::this_thread::yield();}
        unsigned positive=0;for(size_t i=0;i<32768;++i)positive+=mode=="gl"?words.at(i)!=0:uint16_t(words.at(i/2)>>((i&1)*16))!=0;
        ck(positive>1000,"real GPU work");gpuPositive+=positive;++dispatch;
        ck(g.adopt_gpu_materials(prep,indices,std::move(words),mode=="gl"?Gpu_Material_Result::Encoding::Legacy32:Gpu_Material_Result::Encoding::Packed16),"adopt actual material");
        Chunk_Block_Grid accelerated;g.generate_prepared_chunk(prep,0,accelerated);accelerated.unpack(other.data());
        ck(ref==other,"exact final CPU vs GPU blocks");matched+=ref.size();++chunks;
        std::cout<<"section "<<cx<<' '<<cz<<" ore="<<all<<" GPU="<<positive<<'\n';
      };
      for(auto biome:{Biome_Id::Mountains,Biome_Id::High_Mountains,Biome_Id::Alpine_Meadow,Biome_Id::Plains}){
          World_Generator g("Classic",31337,Dimension_Id::Single_Biome);g.set_generation_algorithm(9);g.set_hydrology_revision(2);g.set_biome(biome);
          for(auto [x,z]:{std::pair{0,0},std::pair{-3,2},std::pair{5,-7}})test(g,x,z,biome!=Biome_Id::Plains,biome!=Biome_Id::Plains);
      }
      World_Generator natural("Classic",31337,Dimension_Id::Overworld);natural.set_generation_algorithm(9);natural.set_hydrology_revision(2);
      unsigned sites=0;
      for(int z=-48;z<=48&&sites<2;z+=3)for(int x=-48;x<=48&&sites<2;x+=3){
          int wx=x*32+16,wz=z*32+16,h=natural.get_height(wx,wz);if(h<115)continue;
          auto b=natural.biome_id(wx,h,wz);
          if(b==Biome_Id::Mountains||b==Biome_Id::High_Mountains||b==Biome_Id::Alpine_Meadow){test(natural,x,z,true,true);++sites;}
      }
      ck(sites==2,"real natural mountain sections");ck(found>50&&mountain>=8,"meaningful ore density");
    }
#ifdef OPTICRAFT_VULKAN_GAME_MIRROR
    if(mode=="vk")vr.shutdown();
#endif
    glfwDestroyWindow(w);glfwTerminate();
    std::cout<<"PASS "<<mode<<" chunks="<<chunks<<" exact_voxels="<<matched<<" actual_GPU_dispatches="<<dispatch<<" resolved="<<gpuPositive<<" emerald_ore="<<found<<" CPU_fill_mean_ms="<<fillMs/chunks<<"\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
