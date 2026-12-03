#include "world/crafting/Crop_Manager.h"
#include "mobs/village/Village_Farming.h"
#include "world/chunks/Chunk_Manager.h"
#include <cassert>
#include <iostream>
#include <sstream>

int main() {
    unsigned checks=0;
    const auto verify=[&](bool value){if(!value){std::cerr<<"Farming check failed #"<<checks+1<<'\n';std::abort();}++checks;};
    const glm::ivec3 farm{5,30,5};
    {
        Chunk_Manager world;
        world.blocks[{5,29,9}]=Block_Types::Water;
        verify(!Crop_Manager::has_water_nearby(world,farm)); // Вода ниже грядки не действует.
        world.blocks[{5,29,9}]=Block_Types::Air;
        world.blocks[{9,30,9}]=Block_Types::Water;
        verify(Crop_Manager::has_water_nearby(world,farm)); // Диагональ 4 на том же уровне.
        world.blocks[{9,30,9}]=Block_Types::Air;
        world.blocks[{10,30,5}]=Block_Types::Water;
        verify(!Crop_Manager::has_water_nearby(world,farm));
        world.blocks[{9,31,5}]=Block_Types::Water;
        verify(Crop_Manager::has_water_nearby(world,farm));
        world.missing.insert({0,0,0});
        verify(!Crop_Manager::has_water_nearby(world,farm));
    }
    {
        Chunk_Manager world;
        Crop_Manager crops;
        auto p=farm+glm::ivec3(0,1,0);
        world.blocks[{5,30,5}]=Block_Types::Farmland;
        world.blocks[{5,31,5}]=Block_Types::Wheat_Crop_0;
        world.light[{5,31,5}]=8;
        crops.plant(p,Crop_Kind::Wheat);
        std::vector<glm::ivec3> changed;
        crops.update(2000.f,world,changed);
        verify(world.get_block_world(p.x,p.y,p.z)==Block_Types::Wheat_Crop_0);
        world.light[{5,31,5}]=9;
        crops.update(2000.f,world,changed);
        verify(world.get_block_world(p.x,p.y,p.z)==Block_Types::Wheat_Crop_3);
        verify(crops.size()==0);
        verify(!Farming_Rules::can_plant(7));
        verify(Farming_Rules::can_plant(8));
        verify(!Farming_Rules::can_grow(8));
        verify(Farming_Rules::can_grow(9));
        verify(Farming_Rules::can_grow(0xf0)); // Ночью под открытым небом сырой sky light.
    }
    {
        Chunk_Manager world;
        Crop_Manager crops;
        world.blocks[{5,30,5}]=Block_Types::Farmland;
        world.blocks[{7,30,6}]=Block_Types::Water;
        crops.register_farmland(farm,false);
        std::vector<glm::ivec3> changed;
        crops.update(.05f,world,changed);
        verify(world.get_block_world(5,30,5)==Block_Types::Farmland_Wet);
        auto text=crops.serialize();
        verify(text.find("F 5 30 5 7 ")!=std::string::npos);
        Crop_Manager restored;restored.deserialize(text);
        world.blocks[{7,30,6}]=Block_Types::Air;
        restored.update(300.f,world,changed);
        verify(world.get_block_world(5,30,5)==Block_Types::Dirt);
    }
    {
        Chunk_Manager world;
        Crop_Manager crops;
        world.blocks[{5,30,5}]=Block_Types::Farmland;
        crops.register_farmland(farm,false);
        std::vector<glm::ivec3> changed;
        crops.update(.05f,world,changed,true);
        verify(world.get_block_world(5,30,5)==Block_Types::Farmland_Wet);
        world.light[{5,31,5}]=0;
        crops.update(300.f,world,changed,true);
        verify(world.get_block_world(5,30,5)==Block_Types::Dirt); // Крыша мешает дождю.
    }
    {
        Chunk_Manager world;
        Crop_Manager crops;
        const glm::ivec3 p{0,28,0};
        world.blocks[{0,28,0}]=Block_Types::Composter;
        world.failWrite=true;
        verify(crops.use_composter(p,Block_Types::Wheat_Seeds,world)==Crop_Manager::Compost_Result::Ignored);
        world.failWrite=false;
        verify(crops.use_composter(p,Block_Types::Wheat_Seeds,world)==Crop_Manager::Compost_Result::Fed);
        verify(world.get_block_meta_world(0,28,0)==1);
        unsigned feeds=0;
        while(world.get_block_meta_world(0,28,0)<7 && feeds++<200)
            verify(crops.use_composter(p,Block_Types::Bread,world)==Crop_Manager::Compost_Result::Fed);
        verify(world.get_block_meta_world(0,28,0)==7);
        const std::string saved=crops.serialize();
        Crop_Manager restored;restored.deserialize(saved);
        std::vector<glm::ivec3> changed;
        restored.update(.5f,world,changed);
        verify(world.get_block_meta_world(0,28,0)==7);
        restored.update(.55f,world,changed);
        verify(world.get_block_meta_world(0,28,0)==8);
        verify(restored.use_composter(p,Block_Types::Air,world)==Crop_Manager::Compost_Result::Collected);
        verify(world.get_block_meta_world(0,28,0)==0);
        verify(restored.use_composter(p,Block_Types::Potato,world)==Crop_Manager::Compost_Result::Fed);
        verify(Farming_Rules::compost_probability(Block_Types::Bone)==0.f);
    }
    {
        Chunk_Manager world;
        Crop_Manager crops;
        world.blocks[{0,30,0}]=Block_Types::Composter;
        world.blocks[{1,30,1}]=Block_Types::Farmland_Wet;
        world.blocks[{1,31,1}]=Block_Types::Potato_Crop_3;
        auto action=Village_Farming::work_once(world,crops,{0,30,0});
        verify(action.has_value()&&!action->planted&&action->kind==Crop_Kind::Potato);
        verify(world.get_block_world(1,31,1)==Block_Types::Potato_Crop_0);
        verify(crops.size()==1);
        world.blocks[{1,31,1}]=Block_Types::Air;
        crops.remove({1,31,1});
        action=Village_Farming::work_once(world,crops,{0,30,0});
        verify(action.has_value()&&action->planted);
    }
    {
        Chunk_Manager world;
        Crop_Manager crops;
        world.blocks[{5,30,5}]=Block_Types::Farmland_Wet;
        world.blocks[{5,31,5}]=Block_Types::Carrot_Crop_2;
        crops.plant({5,31,5},Crop_Kind::Carrot);
        std::vector<glm::ivec3> changed;
        verify(crops.trample(farm,world,changed));
        verify(world.get_block_world(5,30,5)==Block_Types::Dirt);
        verify(world.get_block_world(5,31,5)==Block_Types::Air);
        verify(crops.size()==0);
        verify(changed.size()==2);
    }
    {
        Crop_Manager crops;
        crops.deserialize("1 35 4 2 125 350\n2 35 4 7 2 350\n");
        verify(crops.size()==1);
        const auto text=crops.serialize();
        verify(text.find("1 35 4 2 ")!=std::string::npos);
    }
    std::cout<<checks<<" farming extension checks PASS\n";
}
