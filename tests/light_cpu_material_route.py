#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Production-path contracts; these do not require a graphics driver."""
from pathlib import Path
r=Path(__file__).resolve().parents[1]
read=lambda n:(r/n).read_text()
v=read('src/rendering/vulkan/rendering/VulkanLiveWorldRenderer.cpp')
h=read('src/rendering/vulkan/rendering/VulkanLiveWorldRenderer.h')
c=read('src/world/chunks/Chunk_Manager.cpp')
g=read_game_sources(Path(__file__).resolve().parents[1])
m=read('src/rendering/vulkan/worldgen/VulkanMaterialWorldgen.cpp')
f=read('src/rendering/vulkan/streaming/VulkanGameChunkFeed.cpp')
s=read('src/rendering/vulkan/streaming/VulkanChunkStreamGpu.cpp')
b=read('CMakeLists.txt')
material=m[m.index('bool VulkanMaterialWorldgen::start_overlay('):m.index('bool VulkanMaterialWorldgen::start_overlay_snapshot(')]
checks={
 'retired light pilot removed from game and mirror': all(token not in g+h+read('src/rendering/vulkan/core/VulkanGameMirror.h') for token in ('lightPilotSelected','residentLightPending','residentLightRecordedCores')),
 'retired lighting modules and shader removed': not any((r/'src/rendering/vulkan/lighting'/f).exists() for f in ['VulkanResidentLight.cpp','VulkanResidentLight.h','ResidentLightBatch.h','ResidentLightScheduler.h','ResidentSkylightScheduler.h','SkyRoofPalette.h']) and not (r/'assets/vulkan_shaders/worldgen_light_resident.comp').exists(),
 'no obsolete GPU roof pass or readback': 'roofPalette' not in read('assets/vulkan_shaders/worldgen_overlay.comp') and 'SkyRoofPalette' not in m+s and 'lightFrameSnapshot' not in s,
 'light arrival and batch edits owned by Light_System': 'm_light_system.finish_arrival(' in c and 'Light_System::Pending_Sky_Edit' not in c and 'light_face_nonzero(' not in c,
 'no independent GPU ownership or lighting scheduler in live renderer':all(x not in v+h for x in ('ownedWorld_', 'ResidentLightScheduler', 'VulkanResidentLight', 'recordBlockPreview', 'recordSky(')),
 'legacy environment opt-in removed': 'OPTICRAFT_VULKAN_OWNED_WORLD' not in v,
 'resident-light solver removed from production build': 'VulkanResidentLight.cpp' not in b and 'worldgen_light_resident.comp' not in b,
 'full capacity retained for CPU mirror': 'cpuMirrorCapacity() const {return residentCapacity();}' in h,
 'material accelerator retained': 'std::getenv("OPTICRAFT_GPU_WORLDGEN")' in c and 'try_submit_gpu_column(std::move(gpu_batch), *generator)' in c,
 'graphics worker still pumps material accelerator': 'chunks->pump_vulkan_worldgen(*worldgen)' in g and 'm_chunk_manager_ptr->service_graphics_worldgen()' in g,
 'material overlay rejects requests for GPU light': all(x in material for x in ('!work.sky_input.empty()', 'work.propagate', 'work.propagation_passes', 'return false;')),
 'CPU rejects unexpected overlay light payload': 'accepted=job.batch.overlay->sky_input.empty() && !job.batch.overlay->propagate' in c,
 'CPU builds and initializes lighting after overlay adoption': c.index('adopt_generation_overlay(build_job.overlay_result')<c.index('Light_System::initialize_worker_light(*build_job.chunk'),
 'CPU fallback retained on GPU failure': 'finish_gpu_cpu_fallback()' in c and 'queue_gpu_validation(' in c,
 'CPU light channel preserved with material-only GPU source lease': 'gpuBlockLightOwned' not in f+s+read('src/rendering/vulkan/streaming/VulkanGameChunkFeed.h') and 'chunk->writeUploadLightWords(pkt.lightWords);' in f and 'channel(slot,2,kLightBytes,upload.packet.lightWords' in s,
 'GPU meshing and upload preserved': 'stream_.record(frame.cmd' in v and 'meshing_.selectVoxelFrame' in v and 'meshing_.record' in v,
 'all overlay entrypoints reject lighting at shared implementation': all(x in m[m.index('bool VulkanMaterialWorldgen::start_overlay_impl('):m.index('bool VulkanMaterialWorldgen::poll(')] for x in ('!work.sky_input.empty()', 'work.propagate', 'work.propagation_passes')),
 'no compiled material GPU light solver': all(x not in m+b for x in ('initialize_propagation', 'propagationPipeline_', 'worldgen_light_propagate.comp')),
 'overlay shader no longer computes sky or block seeds': all(x not in read('assets/vulkan_shaders/worldgen_overlay.comp') for x in ('void directSky(', 'void lightSeeds(')),
 'sky-island generation retained': all(x in b for x in ('worldgen_sky_columns.comp','worldgen_sky_apply.comp')),
 'gameplay minimap reset retained': 'minimap_.resetIdle();' in v,
}
for k,ok in checks.items():print(('PASS ' if ok else 'FAIL ')+k)
print(f'RESULT {sum(checks.values())}/{len(checks)}')
raise SystemExit(not all(checks.values()))
