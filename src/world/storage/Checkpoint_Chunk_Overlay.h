#pragma once
#include "world/storage/Region_File.h"
#include <map>
#include <tuple>
#include <memory>
#include <system_error>

// Captured only by the parked world owner (pending writer under queue lock).
// Immutable after admission. The publication lane applies it to its isolated
// staging tree, never the live working region. Authored block/meta data is
// required; derived sky/light certificates intentionally are not.
class Checkpoint_Chunk_Overlay {
public:
    using Path=std::filesystem::path;
    static constexpr size_t max_entries=256, max_bytes=16u*1024u*1024u;
private:
    using Identity=std::tuple<Path,int,int,int>;
    std::map<Identity,Chunk_Block_Grid> grids_;
    size_t bytes_=0;
    static bool valid_path(const Path& p){
        if(p.empty()||p.is_absolute()||p.has_root_path()||p.extension()!=".region")return false;
        for(const auto& c:p)if(c==".."||c=="."||c.empty())return false;
        auto it=p.begin();
        if(it==p.end()||*it++!="chunks")return false;
        return it!=p.end()&&std::next(it)==p.end();
    }
    static size_t charge(const Chunk_Block_Grid& g)noexcept{
        return sizeof(Chunk_Block_Grid)+g.owned_capacity_bytes()+g.shared_word_capacity().bytes;
    }
public:
    bool add(const Path& path,const Region_File::Key& key,const Chunk_Block_Grid& grid){
        if(!valid_path(path))return false;
        try{
            Identity id{path,key.x,key.y,key.z};
            const auto it=grids_.find(id);
            const size_t old=it==grids_.end()?0:charge(it->second);
            if(it==grids_.end()&&grids_.size()>=max_entries)return false;
            // Reject before allocation if the source itself exceeds the cap.
            if(charge(grid)>max_bytes-(bytes_-old))return false;
            Chunk_Block_Grid copy=grid;
            copy.set_initial_sky_cache({});
            const size_t n=charge(copy);
            if(n>max_bytes-(bytes_-old))return false;
            grids_.insert_or_assign(std::move(id),std::move(copy));
            bytes_=bytes_-old+n;
            return true;
        }catch(...){return false;}
    }
    size_t size()const noexcept{return grids_.size();}
    size_t bytes()const noexcept{return bytes_;}
    bool apply(const Path& stage)const{
        // Any registry references point only inside this disposable stage;
        // clear them before the atomic checkpoint renames its staged files.
        struct Cleanup{
            const Path& p;bool done=false;
            ~Cleanup(){if(!done)try{Region_File::forget_under(p);}catch(...){}}
        } cleanup{stage};
        try{
            auto it=grids_.begin();
            while(it!=grids_.end()){
                const auto& path=std::get<0>(it->first);
                std::vector<Region_File::Key> keys;
                std::vector<const Chunk_Block_Grid*> blocks;
                do{
                    keys.push_back({std::get<1>(it->first),std::get<2>(it->first),std::get<3>(it->first)});
                    blocks.push_back(&it->second);
                    ++it;
                }while(it!=grids_.end()&&std::get<0>(it->first)==path);
                const auto file=stage/path;
                std::error_code ec;
                // Stage is internally owned. Refuse an unexpected symlink,
                // directory or IO error instead of writing through it.
                const auto status=std::filesystem::symlink_status(file,ec);
                if(ec&&ec!=std::errc::no_such_file_or_directory)return false;
                if(!ec&&status.type()!=std::filesystem::file_type::not_found&&!std::filesystem::is_regular_file(status))return false;
                auto region=Region_File::get(file);
                if(!region||!region->write_batch(keys,blocks)||!region->flush())return false;
            }
            Region_File::forget_under(stage);cleanup.done=true;
            return true;
        }catch(...){return false;}
    }
};
