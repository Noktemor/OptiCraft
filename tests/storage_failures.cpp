#include "world/storage/Chunk_IO.h"
#include "world/storage/World_File.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <chrono>
#include <iterator>
#include <string>
#include <type_traits>
#include <cstring>
namespace fs=std::filesystem;
static int failed=0, total=0;
static void check(bool ok,const char* name){++total;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';failed+=!ok;}
static std::string bytes(const fs::path& p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
template<class IO> static bool commit(IO& io){if constexpr(std::is_same_v<decltype(io.drain()),bool>) return io.drain();else {io.drain();return true;}}
static bool match(const Chunk_Block_Grid& g,Block_Types type,uint8_t meta){return g.get(0,0,0)==type&&g.get_meta(1,2,3)==meta;}
int main(){
    const auto root=fs::temp_directory_path()/ ("opticraft-storage-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);
    const Region_File::Key key{1,2,-3}, key2{2,2,-3}, key3{3,2,-3};
    Chunk_Block_Grid grid;grid.fill(Block_Types::Stone);grid.set_meta(1,2,3,7);
    Chunk_Block_Grid fresh;fresh.fill(Block_Types::Dirt);fresh.set_meta(1,2,3,11);
    {
        const auto parent=root/"blocked";{std::ofstream f(parent);f<<"not a directory";}
        auto r=std::make_shared<Region_File>(parent/"world.region");
        Chunk_IO io(2);
        check(io.enqueue_write(r,key,grid),"accept snapshot");
        check(!commit(io),"drain reports disk failure");
        check(io.has_saved(r,key),"failed write retains saved/pending state");
        std::vector<uint32_t> stages;io.read_batch(r,{key},stages);bool good=stages.size()==1&&stages[0]!=Chunk_IO::kNone;
        check(good&&match(io.stage(stages[0]),Block_Types::Stone,7),"read retained blocks and metadata");if(good)io.release_stage(stages[0]);
        check(io.enqueue_write(r,key2,grid),"accept second snapshot");commit(io);
        check(!io.enqueue_write(r,key3,grid),"bounded backpressure when all write stages failed");commit(io);
        check(io.enqueue_write(r,key,fresh),"coalesce newest revision under backpressure");commit(io);
        io.read_batch(r,{key,key2},stages);
        good=stages.size()==2&&stages[0]!=Chunk_IO::kNone&&stages[1]!=Chunk_IO::kNone;
        check(good&&match(io.stage(stages[0]),Block_Types::Dirt,11)&&match(io.stage(stages[1]),Block_Types::Stone,7),"read reserve works with saturated write pool; latest revision visible");
        for(auto stage:stages)if(stage!=Chunk_IO::kNone)io.release_stage(stage);
        fs::remove(parent);fs::create_directory(parent);
        check(commit(io),"drain succeeds after storage recovery");
        Chunk_Block_Grid loaded;check(r->read(key,loaded)&&match(loaded,Block_Types::Dirt,11),"retry writes latest snapshot after recovery");
        check(r->read(key2,loaded)&&match(loaded,Block_Types::Stone,7),"retry writes second snapshot after recovery");
        check(io.enqueue_write(r,key3,grid)&&commit(io),"write stage reusable after successful commit");
    }
    {
        const auto path=root/"broken.region";{std::ofstream f(path);f<<"irreplaceable damaged data";}fs::create_directory(path.string()+".broken");
        const auto before=bytes(path);Region_File r(path);
        check(!r.write(key,grid),"corrupt region rejects overwrite");check(bytes(path)==before,"corrupt original bytes preserved");
        check(!r.confirmed_absent(key),"corruption is not proof of absence");
    }
    {
        const auto path=root/"normal.region";{Region_File r(path);check(r.write(key,grid)&&r.write(key2,fresh),"normal writes");}
        {Region_File r(path);Chunk_Block_Grid loaded;check(r.read(key,loaded)&&match(loaded,Block_Types::Stone,7)&&r.read(key2,loaded)&&match(loaded,Block_Types::Dirt,11),"normal reopen and metadata roundtrip");}
        // Corrupt first payload sector to point into header. Old parser accepted it.
        auto data=bytes(path);
        // Corrupt every published nonempty index. A single corrupt index is now recoverable.
        for(size_t slot:{size_t(0),size_t(256)}) {
            if(data.size()<slot+64 || std::memcmp(data.data()+slot,"OPCR",4))continue;
            uint64_t offset=0;uint32_t count=0,zero=0;
            std::memcpy(&offset,data.data()+slot+12,8);std::memcpy(&count,data.data()+slot+20,4);
            if(count && offset+16<=data.size())std::memcpy(data.data()+offset+12,&zero,4);
        }
        {std::ofstream f(path,std::ios::binary|std::ios::trunc);f.write(data.data(),data.size());}
        Region_File r(path);check(!r.write(key3,grid),"overlapping/invalid index rejects write");check(bytes(path)==data,"invalid index preserves original bytes");
    }
    {
        const auto path=root/"world.json";World_File file(path);World_Settings old;old.name="original";World_Settings updated=old;updated.name="new";
        check(file.save(old),"normal world metadata save");const auto before=bytes(path);
        fs::create_directory(path.string()+".tmp");
        check(!file.save(updated),"metadata temporary-file failure reported");check(bytes(path)==before,"metadata original survives failed replacement");
        fs::remove(path.string()+".tmp");check(file.save(updated),"metadata replacement after recovery");World_Settings loaded;check(file.load(loaded)&&loaded.name=="new","metadata replacement roundtrip");
    }
    fs::remove_all(root);std::cout<<"RESULT "<<total-failed<<"/"<<total<<" passed\n";return failed?1:0;
}
