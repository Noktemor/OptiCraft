# OptiCraft 0.13.1 — Stage 166: Vulkan Village Tile Producer

## Сделано

- `VulkanVillageTileRuntime`: Vulkan storage-buffer ownership (1 MiB atlas),
  descriptor set/pipeline, 4-byte result status, barriers, GPU pack dispatch.
- Persistent 128-tile atlas from native terrain+river GPU buffers, no CPU
  height/hydrology readback.
- `Gpu_Village_Tile_Submissions`: monotonic single-fence epochs, upload
  publication after confirmed fence, bounded LRU, safe slot reuse.
- `VulkanMaterialWorldgen`: automatic init, recording, post-queue submit
  registration, post-fence readback and certificate-based publication.
- Certificate requires source status=0 AND climateAccepted=1024 AND
  riverAccepted=1024. CPU authority is retained on every other result.

## Протестировано

- CMake core tests: 15/15 PASS (including Stage166 submission and recorder).
- Vulkan mock recorder: descriptor bindings, 16-workgroup compute dispatch,
  barriers, 4-byte readback, correct/incorrect fence epochs, failed sources.
- Stage166 coordinator pressure test: 8000 operations.
- Mesa/EGL regressions: Stage157, Stage160, Stage161, Stage162, Stage163,
  Stage164, Stage165 PASS.
- Vulkan physical device/game run: NOT TESTED. Full CMake configure blocked
  by absent system OpenGL headers/libraries.

## Осталось

- Live site/layout sampler, immutable GPU metadata snapshots, real read leases.
- Runtime Vulkan validation layers and iGPU/RTX profiling.
- End-to-end site->layout->overlay integration and world/seed lifecycle reset.
