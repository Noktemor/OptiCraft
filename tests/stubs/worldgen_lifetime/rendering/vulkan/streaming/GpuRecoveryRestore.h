#pragma once
#include "rendering/vulkan/streaming/GpuRecoveryWords.h"
#include <memory>
struct Region_File {struct Key{int x,y,z;};bool valid=true;bool recovery_snapshot_cached(const Key&)const{return valid;}};
namespace OptiCraft::Vulkan {inline std::unique_ptr<GpuRecoveryWords> readGpuRecoverySnapshot(Region_File& r,const Region_File::Key&){if(!r.valid)return {};return std::make_unique<GpuRecoveryWords>();}}
