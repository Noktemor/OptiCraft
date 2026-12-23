#include "world/chunks/Orgasm_Legacy_Index.h"
#include <cassert>
#include <chrono>
#include <fstream>
#include <iostream>
using Chunk_Residency::Legacy_Index;
int main(int argc,char** argv){
    assert(argc==2);namespace fs=std::filesystem;
    using namespace std::chrono_literals;
    const fs::path parent(argv[1]);fs::create_directories(parent);
    const auto stamp=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root=parent/("run-"+std::to_string(stamp));assert(fs::create_directory(root));
    using P=Legacy_Index::Presence;
    Legacy_Index index;
    const auto wait=[&]{for(int i=0;i<1000&&!index.ready();++i)std::this_thread::sleep_for(1ms);assert(index.ready());};
    index.bind(root/"absent");wait();assert(index.presence({1,2,3})==P::Absent);
    fs::create_directory(root/"old");
    std::ofstream(root/"old"/"c_-3_0_17.bin")<<"old";
    std::ofstream(root/"old"/"c_5_-8_4.bin")<<"old";
    std::ofstream(root/"old"/"not_a_chunk")<<"other";
    std::ofstream(root/"old"/"c_7_8_extra.bin")<<"other";
    std::error_code link_error;fs::create_symlink("missing",root/"old"/"c_9_2_0.bin",link_error);
    const bool make_link=!link_error;
    if(!make_link)std::ofstream(root/"old"/"c_9_2_0.bin")<<"fallback";
    index.bind(root/"old",2);
    for(int i=0;i<1000&&index.presence({5,-8,4})==P::Pending;++i)std::this_thread::sleep_for(1ms);
    assert(index.presence({5,-8,4})==P::Unknown && index.presence({100,0,0})==P::Unknown);
    index.bind(root/"old");wait();
    assert(index.presence({-3,0,17})==P::Present&&index.presence({5,-8,4})==P::Present);
    if(make_link)assert(index.presence({9,2,0})==P::Present);
    assert(index.presence({7,8,0})==P::Absent);
    // Migration deletes files; a stale positive is safe, never a stale absence.
    fs::remove(root/"old"/"c_-3_0_17.bin");assert(index.presence({-3,0,17})==P::Present);
    std::ofstream(root/"invalid")<<"not directory";
    index.bind(root/"invalid");std::this_thread::sleep_for(25ms);assert(index.presence({5,-8,4})==P::Unknown);
    link_error.clear();fs::create_directory_symlink(fs::absolute(root/"old"),root/"linked",link_error);
    if(!link_error){index.bind(root/"linked");std::this_thread::sleep_for(25ms);assert(index.presence({5,-8,4})==P::Unknown);}
    // Import/reopen is a new binding. Old unknown/absence proofs cannot leak.
    index.bind(root/"old");wait();assert(index.presence({-3,0,17})==P::Absent);
    index.bind(root/"old");index.bind(root/"absent");wait();assert(index.presence({5,-8,4})==P::Absent);
    using Clock=std::chrono::steady_clock;
    constexpr int N=16384;
    const auto timed=[&](bool disk){
        const auto start=Clock::now();unsigned hits=0;
        for(int i=0;i<N;++i){
            if(disk)hits+=fs::exists(root/"absent"/("c_"+std::to_string(i)+"_0_0.bin"));
            else hits+=index.presence({i,0,0})!=P::Absent;
        }
        assert(hits==0);
        return std::chrono::duration<double,std::milli>(Clock::now()-start).count();
    };
    (void)timed(true);(void)timed(false); // warm-up
    std::vector<double> original,replacement;
    for(int repeat=0;repeat<5;++repeat){
        double io,indexed;
        if(repeat%2==0){io=timed(true);indexed=timed(false);}
        else{indexed=timed(false);io=timed(true);}
        original.push_back(io);replacement.push_back(indexed);
        std::cout<<"metadata "<<io<<" ms index "<<indexed<<" ms\n";
    }
    std::sort(original.begin(),original.end());std::sort(replacement.begin(),replacement.end());
    std::cout<<"16384 lookups median old="<<original[2]<<" new="<<replacement[2]<<" ms\n";
}
