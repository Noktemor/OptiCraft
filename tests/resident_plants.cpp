#include "world/crafting/Crop_Manager.h"
#include "world/crafting/Sapling_Manager.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/Tree_Generator.h"
#include <chrono>
#include <iostream>
#include <sstream>
#include <iomanip>
#include <cmath>
#include <algorithm>
#include <cstdlib>
// Minimal block registry and deterministic tree plan; the managers themselves are real.
Block_Registry::Block_Registry() = default;
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types t) const{static const Block_Properties air{}, solid=[] {Block_Properties p{};p.is_solid=true;return p;}();return t==Block_Types::Air||Crop_Manager::is_crop_block(t)?air:solid;}
void Tree_Generator::place_tree(Tree_Type,int x,int y,int z,Block_Setter s,Fast_Rng&,uint64_t){s(x,y+1,z,Block_Types::Spruce_Log);s(x,y+2,z,Block_Types::Spruce_Leaves);}
void Tree_Generator::place_spruce_medium(int x,int y,int z,Block_Setter s,Fast_Rng& r){place_tree(Tree_Type::Spruce,x,y,z,s,r);}
void Tree_Generator::place_spruce_large(int x,int y,int z,Block_Setter s,Fast_Rng& r){place_tree(Tree_Type::Spruce,x,y,z,s,r);}
int passed=0,total=0;
void check(bool b,const char* name){++total;passed+=b;std::cout<<(b?"PASS ":"FAIL ")<<name<<'\n';}
float crop_progress(const Crop_Manager& c,int x,int y,int z){std::istringstream in(c.serialize());std::string line;while(std::getline(in,line)){std::istringstream row(line);int a,b,d,k;float p,t;if(row>>a>>b>>d>>k>>p>>t && a==x&&b==y&&d==z)return p;}return -1;}
float sap_progress(const Sapling_Manager& c,int x,int y,int z){std::istringstream in(c.serialize());int a,b,d,k,s;float p,t;while(in>>a>>b>>d>>k>>p>>t>>s)if(a==x&&b==y&&d==z)return p;return -1;}
std::string sap_line(int x,int y,int z,int size=1,float progress=0,float total=600){std::ostringstream o;o<<x<<' '<<y<<' '<<z<<' '<<size<<' '<<progress<<' '<<total<<' '<<int(Block_Types::Spruce_Sapling)<<'\n';return o.str();}
void plant_fixture(Chunk_Manager& w,glm::ivec3 p,Block_Types t,Block_Types soil){w.blocks[p]=t;w.blocks[p-glm::ivec3(0,1,0)]=soil;}
int main(){
    unsetenv("OPTICRAFT_CROP_SPEED");
    Chunk_Manager w;std::vector<glm::ivec3> changed;
    Crop_Manager c;Sapling_Manager s;
    w.loaded.insert({-1,0,-1});w.loaded.insert({0,0,0});
    plant_fixture(w,{-1,2,-1},Block_Types::Wheat_Crop_0,Block_Types::Farmland);
    plant_fixture(w,{100,2,100},Block_Types::Wheat_Crop_0,Block_Types::Farmland);
    plant_fixture(w,{1,2,1},Block_Types::Spruce_Sapling,Block_Types::Dirt);
    plant_fixture(w,{101,2,101},Block_Types::Spruce_Sapling,Block_Types::Dirt);
    c.deserialize("-1 2 -1 0 0 200\n100 2 100 0 12 200\nF -1 1 -1 0 100 0\nF 100 1 100 0 100 0\nM 2 2 2 1\nM 102 2 102 1\n");
    w.blocks[{2,2,2}]=w.blocks[{102,2,102}]=Block_Types::Composter;w.meta[{2,2,2}]=w.meta[{102,2,102}]=7;
    s.deserialize(sap_line(1,2,1)+sap_line(101,2,101,1,40));
    c.update(1,w,changed);s.update(.05f,w,changed);
    check(crop_progress(c,-1,2,-1)==1,"negative chunk crop progresses");
    check(crop_progress(c,100,2,100)==12,"sleeping crop retains progress");
    check(sap_progress(s,1,2,1)==1,"resident sapling progresses");
    check(sap_progress(s,101,2,101)==40,"sleeping sapling retains progress");
    check(w.meta[{2,2,2}]==8 && w.meta[{102,2,102}]==7,"composter residency");
    w.loaded.insert({3,0,3});c.update(1,w,changed);s.update(.05f,w,changed);
    check(crop_progress(c,100,2,100)==13 && sap_progress(s,101,2,101)==41,"resume on load");
    check(w.meta[{102,2,102}]==8,"sleeping composter resumes");
    w.loaded.erase({3,0,3});c.update(1,w,changed);s.update(.05f,w,changed);
    check(crop_progress(c,100,2,100)==13 && sap_progress(s,101,2,101)==41,"pause on eviction");
    Crop_Manager c2;c2.deserialize(c.serialize());Sapling_Manager s2;s2.deserialize(s.serialize());
    check(crop_progress(c2,100,2,100)==13 && sap_progress(s2,101,2,101)==41,"save/load round trip");
    c2.remove({100,2,100});s2.remove({101,2,101});w.loaded.insert({3,0,3});c2.update(1,w,changed);s2.update(.05f,w,changed);
    check(crop_progress(c2,100,2,100)==-1&&sap_progress(s2,101,2,101)==-1,"removed sleeping entries stay removed");
    // Four chunks are needed for this 2x2 group; anchor alone is insufficient.
    Chunk_Manager g;Sapling_Manager gs;gs.deserialize(sap_line(31,2,31,2));
    for(int x=31;x<=32;++x)for(int z=31;z<=32;++z)plant_fixture(g,{x,2,z},Block_Types::Spruce_Sapling,Block_Types::Dirt);
    g.loaded.insert({0,0,0});gs.update(.05f,g,changed);check(sap_progress(gs,31,2,31)==0,"cross-chunk group waits");
    g.loaded.insert({1,0,0});g.loaded.insert({0,0,1});g.loaded.insert({1,0,1});gs.update(.05f,g,changed);check(sap_progress(gs,31,2,31)==1,"cross-chunk group resumes");
    gs.remove({32,2,32});gs.update(.05f,g,changed);check(gs.size()==3,"group split updates index");
    Chunk_Manager boundary;Sapling_Manager bs;boundary.loaded.insert({0,1,0});plant_fixture(boundary,{1,32,1},Block_Types::Spruce_Sapling,Block_Types::Dirt);bs.deserialize(sap_line(1,32,1));bs.update(.05f,boundary,changed);
    check(bs.size()==1 && boundary.unloaded_reads==0 && boundary.blocks[{1,32,1}]==Block_Types::Spruce_Sapling,"sapling waits for support chunk");
    boundary.loaded.insert({0,0,0});bs.update(.05f,boundary,changed);check(sap_progress(bs,1,32,1)==1,"support reload resumes growth");
    Sapling_Manager grow;grow.deserialize(sap_line(4,2,4,1,599));plant_fixture(w,{4,2,4},Block_Types::Spruce_Sapling,Block_Types::Dirt);grow.update(.05f,w,changed);
    check(grow.size()==0&&w.blocks[{4,2,4}]==Block_Types::Spruce_Log,"tree growth removes index entry");
    c.clear();s.clear();c.update(1,w,changed);s.update(.05f,w,changed);check(c.size()==0&&s.size()==0,"clear resets index");
    // Runtime additions (not just deserialization) and the bucket-first branch.
    Chunk_Manager runtime;Crop_Manager rc;Sapling_Manager rs;
    for(int i=-5;i<=5;++i)runtime.loaded.insert({i,0,0});
    plant_fixture(runtime,{3,2,1},Block_Types::Wheat_Crop_0,Block_Types::Farmland);rc.plant({3,2,1},Crop_Kind::Wheat);
    runtime.blocks[{4,2,1}]=Block_Types::Composter;runtime.meta[{4,2,1}]=7;
    rc.use_composter({4,2,1},Block_Types::Wheat,runtime);
    for(int x=7;x<9;++x)for(int z=7;z<9;++z){plant_fixture(runtime,{x,2,z},Block_Types::Spruce_Sapling,Block_Types::Dirt);rs.plant({x,2,z},Block_Types::Spruce_Sapling);}
    rc.update(1,runtime,changed);rs.update(.05f,runtime,changed);
    check(crop_progress(rc,3,2,1)==1,"runtime crop insertion");
    check(runtime.meta[{4,2,1}]==8,"runtime composter insertion");
    check(rs.size()==4&&sap_progress(rs,7,2,7)==1,"runtime group formation");
    // Typical all-active workload, no sleeping records. Check overhead independently.
    Chunk_Manager local;local.loaded.insert({0,0,0});std::ostringstream lc,ls;
    for(int i=0;i<256;++i){int x=i%16,z=i/16;plant_fixture(local,{x,2,z},Block_Types::Wheat_Crop_0,Block_Types::Farmland);plant_fixture(local,{x,5,z},Block_Types::Spruce_Sapling,Block_Types::Dirt);lc<<x<<" 2 "<<z<<" 0 0 300\nF "<<x<<" 1 "<<z<<" 0 100 0\n";ls<<sap_line(x,5,z);}
    c.deserialize(lc.str());s.deserialize(ls.str());std::vector<double> local_times;
    for(int i=0;i<101;++i){auto t=std::chrono::steady_clock::now();c.update(.05f,local,changed);s.update(.05f,local,changed);double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t).count();if(i)local_times.push_back(us);}
    std::sort(local_times.begin(),local_times.end());std::cout<<std::fixed<<std::setprecision(6)<<"BENCH_LOCAL active_per_type=256 median_us="<<local_times[50]<<" p95_us="<<local_times[94]<<'\n';
    // Scale test: exact same active plants; far-away persistent records do not tick.
    constexpr int n=50000;std::ostringstream crops,saplings;
    Chunk_Manager perf;perf.loaded.insert({0,0,0});
    for(int i=0;i<16;++i){plant_fixture(perf,{i,2,1},Block_Types::Wheat_Crop_0,Block_Types::Farmland);plant_fixture(perf,{i,2,3},Block_Types::Spruce_Sapling,Block_Types::Dirt);crops<<i<<" 2 1 0 0 300\nF "<<i<<" 1 1 0 100 0\n";saplings<<sap_line(i,2,3);}
    for(int i=0;i<n;++i){int x=1024+(i%500)*32,z=1024+(i/500)*32;crops<<x<<" 2 "<<z<<" 0 0 300\nF "<<x<<" 1 "<<z<<" 0 100 0\n";saplings<<sap_line(x,2,z);}
    c.deserialize(crops.str());s.deserialize(saplings.str());
    std::vector<double> times;size_t work=0;
    for(int i=0;i<21;++i){perf.probes=perf.visits=0;auto t=std::chrono::steady_clock::now();c.update(.05f,perf,changed);s.update(.05f,perf,changed);auto dt=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();if(i)times.push_back(dt);work=perf.probes+perf.visits;}
    std::sort(times.begin(),times.end());std::cout<<std::fixed<<std::setprecision(6)<<"BENCH stored_per_type="<<n+16<<" active_per_type=16 median_ms="<<times[times.size()/2]<<" p95_ms="<<times[18]<<" residency_work="<<work<<'\n';
    check(work<500,"resident work independent of distant records");
    check(c.size()==n+16 && s.size()==n+16,"all stored records retained");
    check(crop_progress(c,1024,2,1024)==0&&sap_progress(s,1024,2,1024)==0,"distant timers unchanged under load");
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed==total?0:1;
}
