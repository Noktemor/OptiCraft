#include "world/storage/Checkpoint_Sidecar_Capture.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>
namespace fs=std::filesystem;
using namespace Checkpoint_Sidecar_Capture;
static void write(const fs::path& p,std::string_view s){std::ofstream f(p,std::ios::binary);f.write(s.data(),s.size());assert(f);}
static std::string read(const fs::path& p){std::ifstream f(p,std::ios::binary);assert(f);return {std::istreambuf_iterator<char>(f),{}};}
int main(){
    const auto root=fs::temp_directory_path()/("oc-sidecar-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Clean{fs::path p;~Clean(){std::error_code ec;fs::remove_all(p,ec);}} clean{root};
    const auto work=root/"work",stage=root/"stage";fs::create_directories(work/"chunks");fs::create_directories(work/"empty");
    fs::create_directories(work/"ignore.tmp");
    write(work/"ignore.tmp"/"bad","unpublished");write(work/"temp.tmp","unpublished");
    write(work/"world.json","before");write(work/"empty.txt","");write(work/"chunks"/"Terra.region","pinned by other owner");
    write(work/"chunks"/"side.bin",std::string("a\0b",3));
    Checkpoint_Region_Sources regions;regions.try_emplace("chunks/Terra.region");
    auto snap=capture(work,regions);assert(snap&&snap->files.size()==3&&snap->bytes==9);
    // Precisely mutate, remove and replace source after the read barrier.
    write(work/"world.json","after");fs::remove(work/"chunks"/"side.bin");
    fs::remove_all(work/"empty");write(work/"empty","new file");write(work/"new.txt","later");
    assert(materialize(stage,*snap));
    assert(read(stage/"world.json")=="before"&&read(stage/"chunks"/"side.bin")==std::string("a\0b",3));
    assert(fs::is_directory(stage/"empty")&&fs::is_regular_file(stage/"empty.txt")&&fs::file_size(stage/"empty.txt")==0);
    for(const auto p:{"new.txt","ignore.tmp","temp.tmp","chunks/Terra.region"})assert(!fs::exists(stage/p));
    // Materialize again overwrites only the disposable stage tree.
    write(stage/"stale","old");assert(materialize(stage,*snap)&&!fs::exists(stage/"stale"));
    assert(!capture(work,regions,Limits{1,512,256*1024}));
    assert(!capture(work,regions,Limits{2*1024*1024,1,256*1024}));
    assert(!capture(work,regions,Limits{2*1024*1024,512,1}));
    std::error_code symlinkError;fs::create_symlink(work/"world.json",work/"link",symlinkError);
    if(!symlinkError){assert(!capture(work,regions));fs::remove(work/"link");}
#if defined(__linux__)
    // Descriptor proof: capture bytes from the exact inode whose size was
    // checked, even if its path is atomically replaced before the read.
    write(work/"pinned.txt","one");
    Regular_Read pinned;uintmax_t pinnedSize=0;
    assert(pinned.open(work/"pinned.txt",pinnedSize)&&pinnedSize==3);
    write(work/"replacement.tmp","two");fs::rename(work/"replacement.tmp",work/"pinned.txt");
    std::vector<char> pinnedBytes(pinnedSize);assert(pinned.read_exact(pinnedBytes));
    assert(std::string(pinnedBytes.begin(),pinnedBytes.end())=="one");
    assert(read(work/"pinned.txt")=="two");fs::remove(work/"pinned.txt");
    const auto fifo=work/"fifo";assert(::mkfifo(fifo.c_str(),0600)==0);
    Regular_Read rejectFifo;uintmax_t ignored=0;
    assert(!rejectFifo.open(fifo,ignored)&&!capture(work,regions));fs::remove(fifo);
    write(work/"short.txt","abc");Regular_Read wrong;assert(wrong.open(work/"short.txt",ignored));
    std::vector<char> tooShort(2);assert(!wrong.read_exact(tooShort));fs::remove(work/"short.txt");
#endif
    write(work/"large.bin",std::string(2*1024*1024+1,'x'));assert(!capture(work,regions));
    fs::remove(work/"large.bin");
    // A real OCM3 maximum-size visual cache is bigger than the generic 2 MiB
    // allowance. The separate bounded budget must not admit arbitrary files.
    std::string mapBytes(Minimap_Tile_Bytes::max_bytes,'\0');uint32_t magic=Minimap_Tile_Bytes::magic,count=4096;
    std::memcpy(mapBytes.data(),&magic,4);std::memcpy(mapBytes.data()+8,&count,4);
    const fs::path mapName="waypoints.txt.tiles";write(work/mapName,mapBytes);
    auto withMap=capture(work,regions);
    assert(bool(withMap)==Minimap_Tile_Bytes::checkpoint_enabled());
    if(withMap){assert(materialize(stage,*withMap));assert(read(stage/mapName)==mapBytes);}
    // Skip an externally supplied immutable map even on rollback/legacy cap.
    auto omitted=capture(work,regions,Limits{},&mapName);assert(omitted&&materialize(stage,*omitted)&&!fs::exists(stage/mapName));
    const fs::path positions="dimension_positions.txt";
    write(work/positions,"old positions");
    File positionFile{positions,{'n','e','w'},{}};
    assert(valid_position_override(positionFile));
    assert(!valid_position_override(File{"../dimension_positions.txt",{'x'},{}}));
    assert(!valid_position_override(File{"other.txt",{'x'},{}}));
    assert(!valid_position_override(File{positions,std::vector<char>(position_override_limit+1),{}}));
    auto both=capture(work,regions,Limits{},&mapName,&positions);assert(both);
    both->files.push_back(positionFile);assert(materialize(stage,*both));
    assert(read(stage/positions)=="new"&&read(work/positions)=="old positions"&&!fs::exists(stage/mapName));
    fs::remove(work/positions);
    auto absent=capture(work,regions,Limits{},&mapName,&positions);assert(absent);
    absent->files.push_back(positionFile);assert(materialize(stage,*absent)&&read(stage/positions)=="new");
    fs::path invalid="world.json";assert(!capture(work,regions,Limits{},nullptr,&invalid));
    std::error_code posLinkError;fs::create_symlink(work/"world.json",work/positions,posLinkError);
    if(!posLinkError){assert(!capture(work,regions,Limits{},&mapName,&positions));fs::remove(work/positions);}
    write(work/"fires.txt","old fires");
    std::vector<File> overrides{{"fires.txt",{'n','e','w'},{}},{"bosses_nether.txt",{'b'},{}},{"portal_sites.txt",{}, {}}};
    assert(valid_deferred_sidecars(overrides));
    auto withOverrides=capture(work,regions,Limits{},&mapName,&positions,overrides);assert(withOverrides);
    for(auto& f:overrides)withOverrides->files.push_back(f);
    assert(materialize(stage,*withOverrides)&&read(stage/"fires.txt")=="new"&&read(stage/"bosses_nether.txt")=="b");
    assert(read(work/"fires.txt")=="old fires"&&!fs::exists(work/"bosses_nether.txt"));
    auto invalidOverrides=overrides;invalidOverrides.push_back(overrides.front());assert(!valid_deferred_sidecars(invalidOverrides));
    invalidOverrides={File{"inventory.txt",{'x'}, {}}};assert(!valid_deferred_sidecars(invalidOverrides));
    invalidOverrides={File{"../fires.txt",{'x'}, {}}};assert(!valid_deferred_sidecars(invalidOverrides));
    invalidOverrides={File{"fires.txt",std::vector<char>(deferred_file_limit+1), {}}};assert(!valid_deferred_sidecars(invalidOverrides));
    fs::remove(work/"fires.txt");std::error_code sideLink;fs::create_symlink(work/"world.json",work/"fires.txt",sideLink);
    if(!sideLink){assert(!capture(work,regions,Limits{},&mapName,&positions,overrides));fs::remove(work/"fires.txt");}
    mapBytes[0]^=1;write(work/mapName,mapBytes);assert(!capture(work,regions));fs::remove(work/mapName);
    mapBytes[0]^=1;write(work/"unrelated.tiles",mapBytes);assert(!capture(work,regions));
    std::cout<<"bounded sidecar capture: exact mutation/deletion, empty files/dirs, excluded tmp, pinned regions, stale stage, payload/entry/path limits, symlink/oversize fallback PASS\n";
}
