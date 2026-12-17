#include "world/storage/Region_File.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <tuple>
#ifndef _WIN32
#include <unistd.h>
#include <sys/wait.h>
#include <cerrno>
#endif
#if defined(OPTICRAFT_TEST_WRAP_FSYNC) && !defined(_WIN32)
static int sync_calls=0, crash_on=0, fail_on=0;
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd){++sync_calls;if(sync_calls==fail_on){errno=EIO;return -1;}int r=__real_fsync(fd);if(r==0&&sync_calls==crash_on)_exit(81);return r;}
#endif
namespace fs=std::filesystem;
using Key=Region_File::Key;
using Group=std::tuple<int,int,int>;
struct Page { uint32_t first=0,count=0,crc=0; bool operator==(const Page&)const=default; };
struct Header{uint64_t pos=0,offset=0,gen=0;uint32_t version=0,count=0;std::map<Group,Page> pages;};
template<class T>T read(const char* p){T v;std::memcpy(&v,p,sizeof(v));return v;}
template<class T>void put(char* p,T v){std::memcpy(p,&v,sizeof(v));}
static uint32_t crc(const char* p,size_t n){uint32_t c=~0u;for(size_t i=0;i<n;++i){c^=static_cast<unsigned char>(p[i]);for(int j=0;j<8;++j)c=(c>>1)^((c&1)?0xedb88320u:0);}return ~c;}
static Header header(const fs::path& path){std::ifstream f(path,std::ios::binary);Header h;for(uint64_t pos:{0,256}){std::array<char,64>b{};f.clear();f.seekg(pos);f.read(b.data(),b.size());if(!f||std::memcmp(b.data(),"OPCR",4))continue;auto v=read<uint32_t>(b.data()+4);auto g=v>=2?read<uint64_t>(b.data()+36):0;if(!h.version||g>h.gen){h.pos=pos;h.offset=read<uint64_t>(b.data()+12);h.gen=g;h.version=v;h.count=read<uint32_t>(b.data()+20);}}
if(h.version>=3){f.clear();f.seekg(h.offset);for(uint32_t i=0;i<h.count;++i){std::array<char,24>b{};f.read(b.data(),b.size());if(!f)break;h.pages.emplace(Group{read<int32_t>(b.data()),read<int32_t>(b.data()+4),read<int32_t>(b.data()+8)},Page{read<uint32_t>(b.data()+12),read<uint32_t>(b.data()+16),read<uint32_t>(b.data()+20)});}}return h;}
static void flip(const fs::path& path,uint64_t off){std::fstream f(path,std::ios::binary|std::ios::in|std::ios::out);f.seekg(off);char b{};f.read(&b,1);b^=1;f.seekp(off);f.write(&b,1);}
static int total=0,failed=0;
static void check(bool ok,const char* s){++total;failed+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<s<<'\n';}
static bool match(Region_File& r,Key k,Block_Types b,uint8_t meta){Chunk_Block_Grid g;return r.read(k,g)&&g.get(0,0,0)==b&&g.get_meta(1,2,3)==meta;}
static bool match(const fs::path& p,Key k,Block_Types b,uint8_t meta){Region_File r(p);return match(r,k,b,meta);}
// Independent v2 fixture, including an actual payload checksum and a signed key.
static void legacy(const fs::path& p,Key k){std::array<char,1056>d{};auto* h=d.data();auto* b=h+512;auto* i=h+1024;std::memcpy(h,"OPCR",4);put<uint32_t>(h+4,2);put<uint32_t>(h+8,512);put<uint64_t>(h+12,1024);put<uint32_t>(h+20,1);for(int a:{24,28,32})put<uint32_t>(h+a,32);put<uint64_t>(h+36,1);put<uint16_t>(b,static_cast<uint16_t>(Block_Types::Stone));put<uint16_t>(b+2,static_cast<uint16_t>(Chunk_Block_Grid::voxel_count));put<int32_t>(i,k.x);put<int32_t>(i+4,k.y);put<int32_t>(i+8,k.z);put<uint32_t>(i+12,1);put<uint32_t>(i+16,1);put<uint32_t>(i+20,4);put<uint32_t>(i+24,0x80000004u);put<uint32_t>(i+28,crc(b,4));put<uint32_t>(h+44,crc(i,32));put<uint32_t>(h+48,crc(h,48));std::ofstream f(p,std::ios::binary);f.write(d.data(),d.size());}
// Independent v3 fixture: two pages with old 32-byte entries. The first v4
// commit must rewrite BOTH pages and preserve the old root for rollback.
static void legacy3(const fs::path& p,Key a,Key b){
    std::array<char,2608> d{};auto* h=d.data();auto* root=h+2560;
    std::memcpy(h,"OPCR",4);put<uint32_t>(h+4,3);put<uint32_t>(h+8,512);put<uint64_t>(h+12,2560);put<uint32_t>(h+20,2);for(int pos:{24,28,32})put<uint32_t>(h+pos,32);put<uint64_t>(h+36,1);
    for(int j=0;j<2;++j){const auto k=j?b:a;auto* payload=h+(j+1)*512;auto* entry=h+(j+3)*512;auto* page=root+j*24;
        put<uint16_t>(payload,static_cast<uint16_t>(Block_Types::Stone));put<uint16_t>(payload+2,32768);
        put<int32_t>(entry,k.x);put<int32_t>(entry+4,k.y);put<int32_t>(entry+8,k.z);put<uint32_t>(entry+12,j+1);put<uint32_t>(entry+16,1);put<uint32_t>(entry+20,4);put<uint32_t>(entry+24,0x80000004u);put<uint32_t>(entry+28,crc(payload,4));
        auto floor8=[](int v){return v/8-(v%8<0);};put<int32_t>(page,floor8(k.x));put<int32_t>(page+4,floor8(k.y));put<int32_t>(page+8,floor8(k.z));put<uint32_t>(page+12,j+3);put<uint32_t>(page+16,1);put<uint32_t>(page+20,crc(entry,32));
    }put<uint32_t>(h+44,crc(root,48));put<uint32_t>(h+48,crc(h,48));std::ofstream f(p,std::ios::binary);f.write(d.data(),d.size());
}
static uint64_t index_bytes(const Header& old,const Header& now){if(now.version<3)return uint64_t(now.count)*32;uint64_t bytes=uint64_t(now.count)*24;for(const auto& [k,p]:now.pages){auto it=old.pages.find(k);if(it==old.pages.end()||it->second!=p)bytes+=uint64_t(p.count)*(now.version>=4?56:32);}return bytes;}
int main(){auto root=fs::temp_directory_path()/ ("opticraft-spatial-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));fs::create_directories(root);Chunk_Block_Grid stone,dirt;stone.fill(Block_Types::Stone);stone.set_meta(1,2,3,7);dirt.fill(Block_Types::Dirt);dirt.set_meta(1,2,3,11);Key a{-1,-1,-1},b{-8,-8,-8},c{-9,-9,-9},d{8,8,8},e{0,0,0};auto path=root/"Terra.region";
{Region_File r(path);check(r.write_batch({a,b,c,d,e},{&stone,&stone,&stone,&stone,&stone}),"five chunks across signed page boundaries");}
auto old=header(path);check(old.version==4,"new spatial format v4");check(old.pages.size()==4,"four distinct spatial groups");check(old.pages.contains({-1,-1,-1})&&old.pages.at({-1,-1,-1}).count==2&&old.pages.contains({-2,-2,-2}),"negative coordinates use floor division");
{Region_File r(path);check(r.write(a,dirt),"single chunk updated");check(r.get_chunk_count()==5,"chunk count not page count");}
auto now=header(path);check(now.pages.size()==4&&old.pages.contains({-1,-1,-1})&&now.pages.contains({-1,-1,-1})&&old.pages.at({-1,-1,-1}).first!=now.pages.at({-1,-1,-1}).first,"modified page copy-on-write");bool same=now.pages.size()==4;for(auto k:{Group{-2,-2,-2},Group{0,0,0},Group{1,1,1}})same=same&&old.pages.contains(k)&&now.pages.contains(k)&&old.pages.at(k)==now.pages.at(k);check(same,"unchanged pages retain exact extents and checksums");
{Region_File r(path);check(match(r,a,Block_Types::Dirt,11)&&match(r,b,Block_Types::Stone,7)&&match(r,c,Block_Types::Stone,7)&&match(r,d,Block_Types::Stone,7)&&match(r,e,Block_Types::Stone,7),"all chunks and metadata reopen");check(!r.contains({9,9,9})&&r.confirmed_absent({9,9,9}),"absence inside existing page");check(r.write_batch({b,d},{&dirt,&dirt}),"two pages in one commit");}
check(match(path,b,Block_Types::Dirt,11)&&match(path,d,Block_Types::Dirt,11),"multi-page commit survives reopen");
auto h=header(path);bool v3=h.version>=3&&h.pages.contains({-1,-1,-1});if(v3)flip(path,uint64_t(h.pages.at({-1,-1,-1}).first)*512);check(v3&&match(path,b,Block_Types::Stone,7)&&match(path,d,Block_Types::Stone,7)&&match(path,a,Block_Types::Dirt,11),"corrupt local index rolls back entire commit");
{Region_File r(path);check(r.write(c,dirt),"write after local index recovery");}check(match(path,c,Block_Types::Dirt,11),"new snapshot after recovery");
auto lp=root/"old.region";legacy(lp,a);check(match(lp,a,Block_Types::Stone,0),"independent v2 fixture readable");{Region_File r(lp);check(r.write(b,dirt),"first write upgrades legacy file");}h=header(lp);check(h.version==4&&h.pages.size()==1,"v2 migrated to page index");check(match(lp,a,Block_Types::Stone,0)&&match(lp,b,Block_Types::Dirt,11),"legacy payload preserved on migration");flip(lp,h.pos);check(match(lp,a,Block_Types::Stone,0),"previous v2 revision survives migration header corruption");
auto p3=root/"old3.region";legacy3(p3,a,d);check(match(p3,a,Block_Types::Stone,0)&&match(p3,d,Block_Types::Stone,0),"independent v3 page fixture readable");
{Region_File r(p3);check(r.write(a,dirt),"v3 to v4 COW migration");}auto m3=header(p3);check(m3.version==4&&m3.pages.size()==2,"all v3 pages migrated to v4");check(match(p3,a,Block_Types::Dirt,11)&&match(p3,d,Block_Types::Stone,0),"untouched v3 page retained across migration");flip(p3,m3.pos);check(match(p3,a,Block_Types::Stone,0)&&match(p3,d,Block_Types::Stone,0),"previous v3 root survives failed v4 publication");
auto ext=root/"extreme.region";Key lo{INT32_MIN,INT32_MIN,INT32_MIN},hi{INT32_MAX,INT32_MAX,INT32_MAX};{Region_File r(ext);check(r.write_batch({lo,hi},{&stone,&dirt}),"extreme signed coordinates");}check(match(ext,lo,Block_Types::Stone,7)&&match(ext,hi,Block_Types::Dirt,11),"extreme coordinates roundtrip");
#if defined(OPTICRAFT_TEST_WRAP_FSYNC) && !defined(_WIN32)
auto fault=root/"fault.region";{Region_File r(fault);check(r.write_batch({a,d},{&stone,&stone}),"multi-page crash fixture");}pid_t child=fork();if(child==0){Region_File r(fault);sync_calls=0;crash_on=1;r.write_batch({a,d},{&dirt,&dirt});_exit(82);}int status=0;check(child>0&&waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==81,"crash before root publication");check(match(fault,a,Block_Types::Stone,7)&&match(fault,d,Block_Types::Stone,7),"both old pages after interruption");{Region_File r(fault);sync_calls=0;fail_on=2;bool rejected=!r.write_batch({a,d},{&dirt,&dirt});fail_on=0;check(rejected,"failed alternate header sync reported");check(r.write(a,stone),"retry with newer payload after uncertain header");}check(match(fault,a,Block_Types::Stone,7)&&match(fault,d,Block_Types::Dirt,11),"latest retry survives reopening");
#endif
// Workload: 32 dense spatial pages, 16,384 chunks, then repeated edits to one page.
auto bench=root/"bench.region";std::vector<Key> keys;for(int g=0;g<32;++g)for(int z=0;z<8;++z)for(int y=0;y<8;++y)for(int x=0;x<8;++x)keys.push_back({g*8+x,y,z});std::vector<const Chunk_Block_Grid*> grids(keys.size(),&stone);using clock=std::chrono::steady_clock;{Region_File r(bench);check(r.write_batch(keys,grids),"large index batch");}old=header(bench);std::vector<double> times;uint64_t bytes=0;bool ok=true;{Region_File r(bench);ok=r.contains(keys.front());for(int i=0;i<30;++i){auto start=clock::now();ok=r.write(keys[i],dirt)&&ok;times.push_back(std::chrono::duration<double,std::milli>(clock::now()-start).count());now=header(bench);bytes+=index_bytes(old,now);old=now;}}std::sort(times.begin(),times.end());check(ok,"30 local updates on large index");check(match(bench,keys[29],Block_Types::Dirt,11)&&match(bench,keys.back(),Block_Types::Stone,7),"large index data intact");check(bytes/30<=32768,"local index writes below 32 KiB per commit");std::cout<<"BENCH chunks="<<keys.size()<<" commits=30 mean_index_bytes="<<bytes/30<<" median_ms="<<times[15]<<" p95_ms="<<times[28]<<" file_bytes="<<fs::file_size(bench)<<'\n';
size_t files=0;for(auto& entry:fs::directory_iterator(root))if(entry.path().filename()=="Terra.region")++files;check(files==1,"single physical region file for spatial pages");fs::remove_all(root);std::cout<<"RESULT "<<total-failed<<"/"<<total<<" passed\n";return failed?1:0;}
