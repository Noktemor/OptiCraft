#include "rendering/vulkan/core/Vulkan_Frame_Telemetry.h"

#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
#include "rendering/vulkan/core/VulkanGameMirror.h"
#include "rendering/vulkan/streaming/VulkanGameChunkFeed.h"
#include "rendering/vulkan/streaming/VulkanPreparedChunkFrame.h"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>

namespace OptiCraft::Vulkan {
void print_frame_window(VulkanGameMirror& mirror, const VulkanGameChunkFeed& feed,
                        const PreparedChunkExchange& prepared_exchange, const Frame_Clock::Stats& stats) {
    const auto& mesh=mirror.meshStats();
    const auto prepared=prepared_exchange.acquire();
    std::cout << "\r[FPSCOUNTER] FPS: " << static_cast<int>(stats.fps)
        << " | VK resident " << mirror.residentCount() << '/' << mirror.residentCapacity()
        << " | prepared " << (prepared?prepared->chunks.size():0) << '/' << (prepared?prepared->selectionCapacity:0)
        << " pending " << (prepared?prepared->pending:0)
        << " | selected " << feed.selectedCount() << " air skip " << feed.remoteAirSkipped()
        << " | upload Q " << mirror.pendingUploads()
        << " | voxel copy/fill/reuse/inline KiB " << (mirror.uploadStats().copiedBytes/1024)
        << '/' << (mirror.uploadStats().filledBytes/1024)
        << '/' << (mirror.uploadStats().reusedBytes/1024)
        << '/' << (mirror.uploadStats().inlineBytes/1024)
        << " | SPAN256 saved KiB " << (mirror.uploadStats().spanBytesSaved/1024)
        << " regions " << mirror.uploadStats().spanPatchedRegions
        << " full " << mirror.uploadStats().spanFullFallbacks
        << " overlay GPU KiB " << (mirror.uploadStats().overlayReusedBytes/1024)
        << " | voxel dense KiB " << (mirror.denseVoxelBytes()/1024)
        << " allocated KiB " << (mirror.voxelAllocatedBytes()/1024)
        << " grows " << mirror.voxelGrowthCount()
        << " shrinks " << mirror.voxelShrinkCount()
        << " migrated KiB " << (mirror.uploadStats().migratedBytes/1024)
        << " admission misses " << mirror.voxelAdmissionMisses()
        << " | meshes ready/nonzero/waiting/old/publish " << mesh.readyMeshes << '/' << mesh.nonemptyMeshes << '/' << mesh.awaitingMeshes << '/' << mesh.outdatedMeshes << '/' << mesh.pendingPublication
        << " | unscheduled " << mesh.unscheduledMeshes
        << " | mesh Q " << mirror.pendingMeshes()
        << " flight " << mirror.inFlightMeshes()
        << " | opaque cache " << mesh.opaqueCacheHits << " / overflow " << mesh.opaqueCacheOverflow
        << " | fast mesh " << mesh.fastJobs << " fallback " << mesh.fastFallbacks
        << " reserve miss " << mesh.fastReservationMisses << " mixed " << mesh.fastMixedJobs << " misc overflow " << mesh.fastMiscOverflow
        << " | Count/Emit errors " << mesh.countEmitErrors << " requeued " << mesh.verificationRetries
        << " | published " << mesh.published << " stale " << mesh.stale
        << " | edit mesh started/published " << mesh.interactiveStarted << '/' << mesh.interactivePublished
        << " | alloc fail " << mesh.allocationFailures << " retry " << mesh.allocationRetries << " | overflow " << mesh.overflow
        << " | mesh GPU " << mirror.lastMeshGpuMs() << " ms"
        << " | GPU total/cull/alpha/hiz " << mirror.gpuTimes()[0] << '/' << mirror.gpuTimes()[1] << '/' << mirror.gpuTimes()[2] << '/' << mirror.gpuTimes()[3] << " ms"
        << " | misc reuse " << mirror.reusedMiscCommands()
        << " | opaque reuse " << mirror.reusedOpaqueCommands()
        << " | CPU update/render " << stats.update_ms << '/' << stats.render_ms << " ms"
        << " | entity draw/single/culled " << mirror.entityStats().drawCalls
        << '/' << mirror.entityStats().unbatchedDrawCalls
        << '/' << mirror.entityStats().culled
        << " | item upload/source B " << mirror.itemStats().uploadBytes
        << '/' << mirror.itemStats().sourceBytes
        << " | budget " << mirror.workBudget();
    const auto memory=mirror.deviceMemoryUsage();
    std::cout << " | GPU alloc total/local/used/budget MiB " << (memory.total()>>20) << '/' << (memory.local()>>20) << '/' << (memory.localUsed()>>20) << '/' << (memory.localBudget()>>20)
        << " (" << (memory.driverBudget?"driver":"heap") << ") #" << memory.allocations;
    std::cout << "      " << std::flush;
}

void write_frame_csv(VulkanGameMirror* mirror, bool world_loaded,
                     const PreparedChunkExchange& prepared_exchange, const Frame_Clock::Stats& stats) {
    // Optional buffered measurements; disabled without an explicit path.
    static std::ofstream frameCsv([]{const char* p=std::getenv("OPTICRAFT_FRAME_CSV");return p?p:"";}());
    if(frameCsv && mirror && world_loaded){
        frameCsv << stats.raw_ms << ',' << stats.update_ms << ',' << stats.render_ms
                 << ',' << mirror->gpuTimes()[0] << ',' << mirror->lastMeshGpuMs()
                 << ',' << mirror->residentCount() << ',' << mirror->pendingUploads()
                 << ',' << mirror->pendingMeshes() << ',' << mirror->inFlightMeshes();
        const auto captured=prepared_exchange.acquire();
        for(size_t i=0;i<3;++i)frameCsv << ',' << (captured?captured->payloadBytes[i]:0);
        static auto lastBoundarySample=std::chrono::steady_clock::time_point{};
        static size_t boundaryBytes=0;
        const auto statsNow=std::chrono::steady_clock::now();
        if(statsNow-lastBoundarySample>=std::chrono::seconds(1)){
            boundaryBytes=mirror->boundaryPayloadBytes();
            lastBoundarySample=statsNow;
        }
        frameCsv << ',' << (captured?captured->chunks.size():0)
                 << ',' << mirror->voxelAllocatedBytes()
                 << ',' << mirror->meshArenaBytes()
                 << ',' << boundaryBytes
                 << ',' << mirror->streamRecordCpuMs()
                 << ',' << mirror->streamUploadLimit() << '\n';
    }
}
}
#endif
