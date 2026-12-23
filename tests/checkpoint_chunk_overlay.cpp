#include "world/storage/World_File.h"
#include "world/storage/World_Checkpoint.h"
#include "world/storage/Chunk_IO.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <atomic>
#include <cassert>
#include <chrono>
#include <thread>
#include <iostream>
#include <cerrno>
#include <filesystem>
namespace fs=std::filesystem;
static std::atomic<bool> hold_writer=false, writer_entered=false, fail_publication=false, fail_all=false;
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd){
    if(hold_writer.load()){
        writer_entered=true;
        while(hold_writer.load())std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if(fail_all.load()||fail_publication.exchange(false)){errno=EIO;return -1;}
    return __real_fsync(fd);
}
static Chunk_Block_Grid grid(Block_Types id,uint8_t meta){
    Chunk_Block_Grid g;g.fill(id);g.set_meta(1,2,3,meta);return g;
}
static bool read_saved(const fs::path& root,Region_File::Key key,Block_Types id,uint8_t meta){
    const auto metadata=World_Checkpoint::metadata(root);
    World_File file(metadata);Chunk_Block_Grid g;
    const bool ok=file.load_chunk(key.x,key.y,key.z,"Classic",g)&&g.get(0,0,0)==id&&g.get_meta(1,2,3)==meta;
    Region_File::forget_under(metadata.parent_path());return ok;
}
int main(){
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",false));
    const auto start=std::chrono::steady_clock::now();
    const auto root=fs::current_path()/("overlay-fixture-"+std::to_string(start.time_since_epoch().count()));
    struct Cleanup{fs::path p;~Cleanup(){Region_File::forget_under(p);std::error_code ec;fs::remove_all(p,ec);}} cleanup{root};
    fs::create_directories(root);
    World_File original(root/"world.json");World_Settings settings;
    assert(original.save(settings));
    assert(original.save_chunk(0,0,0,"Classic",grid(Block_Types::Stone,1)));
    assert(original.flush_chunks("Classic"));
    World_Checkpoint cp;assert(cp.open(root));
    World_File work(cp.working()/"world.json");
    const auto region=work.open_region("Classic");
    const auto relative=region->path().lexically_relative(cp.working());
    assert(read_saved(root,{0,0,0},Block_Types::Stone,1));
    Chunk_IO io(16);
    // In-flight writer stage is immutable but the working region may be busy.
    // Capture latest pending data without waiting for the held fsync.
    hold_writer=true;
    assert(io.enqueue_write(region,{0,0,0},grid(Block_Types::Dirt,2)));
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(3);
    while(!writer_entered&&std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    if(!writer_entered){hold_writer=false;return 2;}
    auto overlay=std::make_shared<Checkpoint_Chunk_Overlay>();
    bool captured=io.capture_pending_checkpoint(cp.working(),*overlay);
    bool busy=false,callback=false;
    const auto began=std::chrono::steady_clock::now();
    const bool pinned=work.capture_checkpoint([&](Checkpoint_Region_Sources){callback=true;return true;},&busy);
    const auto elapsed=std::chrono::steady_clock::now()-began;
    hold_writer=false;
    assert(!pinned&&busy&&!callback&&elapsed<std::chrono::milliseconds(100));
    std::cout<<"PASS held region writer yields immediate busy, callback not touched\n";
    assert(captured&&overlay->size()==1);
    // Live latest data supersedes the pending predecessor and adds new region key.
    assert(overlay->add(relative,{0,0,0},grid(Block_Types(260),3)));
    assert(overlay->add(relative,{1,0,0},grid(Block_Types::Stone,4)));
    assert(overlay->size()==2);
    assert(!overlay->add("../escape.region",{0,0,0},grid(Block_Types::Stone,1)));
    assert(io.drain()); // working predecessor durably stored, overlay remains independent
    assert(work.capture_checkpoint([&](Checkpoint_Region_Sources regions){
        return cp.start_background(std::move(regions),{},{},{},[overlay](const fs::path& stage){return overlay->apply(stage);});
    }));
    // Later edit to live working tree is not part of the captured publication.
    assert(work.save_chunk(0,0,0,"Classic",grid(Block_Types::Dirt,5)));
    assert(work.flush_chunks("Classic"));
    assert(cp.wait_background().value_or(false));
    assert(read_saved(root,{0,0,0},Block_Types(260),3));
    assert(read_saved(root,{1,0,0},Block_Types::Stone,4));
    Chunk_Block_Grid actual;
    assert(work.load_chunk(0,0,0,"Classic",actual)&&actual.get_meta(1,2,3)==5);
    // Reject publication without touching the durable previous generation.
    auto bad=std::make_shared<Checkpoint_Chunk_Overlay>();
    assert(bad->add(relative,{0,0,0},grid(Block_Types::Stone,6)));
    assert(work.capture_checkpoint([&](Checkpoint_Region_Sources regions){
        return cp.start_background(std::move(regions),{},{},{},[bad](const fs::path& stage){
            fail_publication=true;return bad->apply(stage);
        });
    }));
    assert(!cp.wait_background().value_or(true));
    assert(read_saved(root,{0,0,0},Block_Types(260),3));
    assert(work.capture_checkpoint([&](Checkpoint_Region_Sources regions){
        return cp.start_background(std::move(regions),{},{},{},[bad](const fs::path& stage){return bad->apply(stage);});
    }));
    assert(cp.wait_background().value_or(false));
    assert(read_saved(root,{0,0,0},Block_Types::Stone,6));
    // A failed mandatory pending stage remains owned by the writer queue.
    // Capture that exact latest revision even after an explicit failed drain.
    fail_all=true;
    assert(io.enqueue_write(region,{9,0,0},grid(Block_Types::Dirt,7)));
    const bool drained=io.drain();
    fail_all=false;
    assert(!drained);
    busy=false;callback=false;
    const bool dirty_pin=work.capture_checkpoint([&](Checkpoint_Region_Sources){callback=true;return true;},&busy);
    assert(!dirty_pin&&busy&&!callback);
    std::cout<<"PASS unflushed failed index defers without owner fsync\n";
    auto failed=std::make_shared<Checkpoint_Chunk_Overlay>();
    assert(io.capture_pending_checkpoint(cp.working(),*failed)&&failed->size()==1);
    // New inactive region absent from the captured base creates only a stage file.
    assert(failed->add("chunks/Hell.region",{1,1,1},grid(Block_Types::Stone,8)));
    assert(work.capture_checkpoint([&](Checkpoint_Region_Sources regions){
        return cp.start_background(std::move(regions),{},{},{},[failed](const fs::path& stage){return failed->apply(stage);});
    }));
    assert(cp.wait_background().value_or(false));
    assert(read_saved(root,{9,0,0},Block_Types::Dirt,7));
    {
        const auto metadata=World_Checkpoint::metadata(root);
        World_File file(metadata);Chunk_Block_Grid g;
        assert(file.load_chunk(1,1,1,"nether_Classic",g)&&g.get_meta(1,2,3)==8);
        Region_File::forget_under(metadata.parent_path());
    }
    assert(!fs::exists(cp.working()/"chunks/Hell.region"));
    assert(io.drain());
    // Bound count; safe immutable data survives replacement at limit.
    Checkpoint_Chunk_Overlay cap;
    for(size_t i=0;i<Checkpoint_Chunk_Overlay::max_entries;++i)
        assert(cap.add(relative,{int(i),0,0},grid(Block_Types::Stone,1)));
    assert(!cap.add(relative,{999,0,0},grid(Block_Types::Dirt,2)));
    assert(cap.add(relative,{0,0,0},grid(Block_Types::Dirt,3)));
    assert(io.drain());
    std::cout<<"PASS pending captured under held writer; live exact supersedure; later edit isolation; failed pending and publish/retry; absent region; bounded size\n";
}
