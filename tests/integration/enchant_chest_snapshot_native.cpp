#ifdef NDEBUG
#undef NDEBUG
#endif
#include "rendering/atlas/Atlas_Registry.h"
#include "world/blocks/Block_Entity_Store.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <utility>

namespace fs=std::filesystem;
static std::string read(const fs::path& path){
    std::ifstream in(path,std::ios::binary);assert(in);return {std::istreambuf_iterator<char>(in),{}};
}
int main(int argc,char** argv){
    assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const fs::path path(argv[1]);assert(!fs::exists(path));fs::create_directories(path);
    World_File file(path/"world.json");assert(file.save(World_Settings{}));
    const auto old_path=path/"block_entities_test-old.json";
    const auto bad_path=path/"block_entities_test-bad.json";
    const auto fresh_path=path/"block_entities_test-fresh.json";
    {
        Block_Entity_Map source;
        auto chest=Block_Entity::make(Block_Entity_Type::Chest);
        chest.slots[0]={Block_Types::Stone,17};
        source.emplace(glm::ivec3{1,2,3},std::move(chest));
        assert(Block_Entity_Store::save(old_path,source));
    }
    const auto old=read(old_path);
    auto bad=old;
    const auto cell=bad.find("\"count\":17");assert(cell!=std::string::npos);
    bad.insert(cell,std::string("\"enchantments_v2\":[[30,1]],"));
    {std::ofstream out(bad_path);out<<bad;}
    Chunk_Manager chunks(1,false);
    chunks.set_world_storage(file,"test-old");
    const auto* chest=std::as_const(chunks).get_block_entity(1,2,3);
    assert(chest&&chest->slots[0].count==17);
    chunks.set_world_storage(file,"test-bad");
    assert(!std::as_const(chunks).get_block_entity(1,2,3));
    assert(!chunks.save_all()&&read(bad_path)==bad&&read(old_path)==old);
    chunks.set_world_storage(file,"test-fresh");
    assert(!std::as_const(chunks).get_block_entity(1,2,3));
    assert(read(bad_path)==bad&&!fs::exists(fresh_path));
    assert(chunks.save_all()&&fs::exists(fresh_path));
    const auto dangling=path/"block_entities_test-link.json";
    fs::create_symlink(path/"target-does-not-exist.json",dangling);
    chunks.set_world_storage(file,"test-link");
    assert(!chunks.save_all()&&fs::is_symlink(dangling));
    std::cout<<"PASS unsafe existing container snapshot is never overwritten/leaked; absent preset remains writable\n";
}
