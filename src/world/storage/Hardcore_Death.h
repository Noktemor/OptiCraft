#pragma once
#include "world/storage/Atomic_File.h"
#include <filesystem>
#include <fstream>
#include <string>
#include <cstdint>
namespace Hardcore_Death {
// Monotonic single-file state deliberately outside the rollbackable gameplay
// checkpoint slots. A death must remain committed if the process stops before
// writing the next snapshot. Called only under this world's session lock.
inline constexpr char filename[]="hardcore_death.v1";
enum class Marker{Absent,Confirmed,Invalid};
inline Marker read(const std::filesystem::path& root,uint32_t seed)noexcept{
    try{
        std::error_code ec;const auto path=root/filename;
        if(!std::filesystem::exists(path,ec))return ec?Marker::Invalid:Marker::Absent;
        if(ec||!std::filesystem::is_regular_file(path,ec)||ec||std::filesystem::file_size(path,ec)>96||ec)return Marker::Invalid;
        std::ifstream in(path);std::string magic;uint64_t actual=0;
        if(!(in>>magic>>actual)||magic!="OC_HARDCORE_DEATH_1"||actual!=seed)return Marker::Invalid;
        in>>std::ws;return in.eof()?Marker::Confirmed:Marker::Invalid;
    }catch(...){return Marker::Invalid;}
}
inline bool commit(const std::filesystem::path& root,uint32_t seed){
    const auto state=read(root,seed);
    if(state==Marker::Confirmed)return true;
    if(state!=Marker::Absent)return false;
    return Atomic_File::replace(root/filename,[&](std::ostream& o){o<<"OC_HARDCORE_DEATH_1 "<<seed<<'\n';},false);
}
}
