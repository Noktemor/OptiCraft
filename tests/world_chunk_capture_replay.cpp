#include "rendering/vulkan/streaming/Vulkan_Chunk_Capture.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>

using namespace OptiCraft::Vulkan;

static int32_t dim() { return static_cast<int32_t>(Dimension_Id::Superflat); }
static const Chunk* at(const Chunk_Manager& world,const glm::ivec3& chunk) {
    return world.get_chunk(chunk.x,chunk.y,chunk.z);
}

int main() {
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    Block_Registry::get_instance();
    World_File storage("capture_fixture/world.json");
    World_Settings settings;
    settings.dimension="superflat";
    assert(storage.save(settings));
    Chunk_Manager world(3,false);
    world.set_vertical_radius(1);
    world.set_vulkan_primary(true);
    world.set_world_storage(storage,"superflat_Classic");
    world.set_world_generator(std::make_shared<World_Generator>("Classic",123,Dimension_Id::Superflat));
    std::vector<Renderable_Chunk> residents;
    for (int i=0;i<400;++i) {
        world.update_player_position(8,7,8);
        world.collect_finished_chunks();
        residents=world.get_vulkan_resident_chunks();
        std::erase_if(residents,[&](const auto& resident){
            const auto* chunk=at(world,resident.position);
            return resident.position.y!=0||!chunk||!chunk->has_blocks();
        });
        if (residents.size()>=25) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    std::cout<<"fixture solid regions="<<residents.size()<<'\n';
    assert(residents.size()>=25);
    const auto center=residents.front().position;
    const glm::ivec3 chunk_size{Config::chunk_size,Config::chunk_height,Config::chunk_size};
    const glm::vec3 eye=glm::vec3(center*chunk_size)+glm::vec3(.5f);
    const auto dirty=[] { return Chunk::dirty_event_count(); };
    const auto interactive=[] { return Chunk::interactive_event_count(); };
    Vulkan_Chunk_Capture capture;
    assert(!capture.exchange().acquire());
    assert(capture.needs_refresh(dirty(),interactive()));
    capture.set_capacity(18);
    capture.publish(world,residents,eye,{dim(),91,1,23,41,true});
    const auto previous=capture.exchange().acquire();
    assert(previous && previous->world_identity==91 && previous->simulationTick==23 &&
           previous->feedRevision==41 && previous->chunkSetEpoch==1 && previous->dimension==dim());
    assert(previous->selectionCapacity==18 && previous->chunks.size()==16 && previous->pending==2);
    assert(previous->payloadBytes[0] && previous->payloadBytes[2]);
    assert(previous->get_chunk(center.x,center.y,center.z)); // ближайший чанк в бюджете
    assert(capture.needs_refresh(dirty(),interactive(),Vulkan_Chunk_Capture::Clock::now()+std::chrono::milliseconds(100)));
    capture.publish(world,residents,eye,{dim(),91,1,24,41,false});
    const auto complete=capture.exchange().acquire();
    assert(complete && complete->chunks.size()==18 && complete->pending==0);
    assert(complete->payloadBytes[0]==0 && previous->chunks.size()==16);
    assert(!capture.needs_refresh(dirty(),interactive()));

    capture.set_capacity(1);
    assert(capture.needs_refresh(dirty(),interactive()));
    capture.publish(world,residents,eye,{dim(),91,1,25,42,false});
    const auto narrowed=capture.exchange().acquire();
    assert(narrowed && narrowed->chunks.size()==1 && narrowed->selectionCapacity==1 &&
           narrowed->get_chunk(center.x,center.y,center.z));
    const auto voxel=center*chunk_size+glm::ivec3(1,8,1);
    const auto* old_chunk=narrowed->get_chunk(center.x,center.y,center.z);
    std::vector<uint32_t> before_words,after_words;
    old_chunk->writeUploadBlockWords(before_words);
    assert(world.set_block_world(voxel.x,voxel.y,voxel.z,Block_Types::Obsidian));
    assert(capture.needs_refresh(dirty(),interactive()));
    capture.set_capacity(25);
    capture.publish(world,residents,eye,{dim(),91,1,26,42,false});
    const auto edited=capture.exchange().acquire();
    // С одним старым ключом обычный бюджет 16 не успел бы собрать
    // весь набор. Интерактивная правка открывает расширенный бюджет 32.
    assert(edited && edited->chunks.size()==25 && edited->pending==0 &&
           edited->get_chunk(center.x,center.y,center.z));
    edited->get_chunk(center.x,center.y,center.z)->writeUploadBlockWords(after_words);
    assert(before_words!=after_words);
    std::vector<uint32_t> retained_words;
    old_chunk->writeUploadBlockWords(retained_words);
    assert(retained_words==before_words);

    capture.reset();
    assert(!capture.exchange().acquire() && capture.needs_refresh(dirty(),interactive()));
    capture.publish(world,residents,eye,{dim(),92,2,0,43,false});
    const auto next=capture.exchange().acquire();
    assert(next && next->world_identity==92 && next->chunkSetEpoch==2 && next->selectionCapacity==25 &&
           previous->world_identity==91);
    std::cout<<"PASS: capture budget, paused continuation, capacity, immutable edits, new world generation\n";
}
