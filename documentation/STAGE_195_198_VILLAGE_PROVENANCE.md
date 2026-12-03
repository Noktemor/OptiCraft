# OptiCraft 0.13.1 — Stage 195–198: village source and result provenance

## Сделано

- **Stage 195 — Stream revision validation.** `Gpu_Village_Source_Validity.h` conservatively invalidates an in-flight village probe when a committed voxel upload or a release touches its 3×3×3 halo. In sky-lit dimensions, new/removed upper-column occluders also invalidate the probe. Light-only and LOD-only packets are ignored; a missing stream serial rejects the probe. Signed coordinates are compared in 64-bit arithmetic.
- **Stage 196 — Exact target identity.** A publication identity now includes both the original source ticket and the different private GPU **target ticket**. `VulkanMaterialWorldgen::poll_village_overlay_preview` propagates the source chunk/world epoch to the GPU result. A positive parity certificate cannot be reused for another output buffer.
- **Stage 197 — Typed dependency receipts.** `DependencyReceipt` binds completed work to `{chunk, claim, sourceTicket, worldEpoch, overlayEpoch, targetTicket}` plus a nonzero finished job/fence identifier and resource revision. Plain `true` acknowledgements, an incomplete receipt, mismatched target or duplicated dependency are rejected. This remains an interface for future *real* light/mesh/save completions, not fake automatic receipts.
- **Stage 198 — Lease expiry and world replacement protection.** `OwnedWorldRuntime` checks current GPU source ownership, source generation/seed/dimension, private buffer ticket, target chunk/epoch and 600 stream-frame maximum retention. Failed/stale probes are discarded; old certificates cannot hold VRAM indefinitely. Invalidating a previous certified candidate does not invalidate a separate new GPU batch. Non-current/unowned stream batches are rejected without mutating the stream revision.
- **Tests:** updated the owned-chunk promotion/persistence mock to match the current certificate/stream ABI. Added the separate `VulkanVillageSourceValidity` CTest target and extended transaction tests.

## Протестировано

- Stage 160/161/162/163/164, 171, 174–175, 181: **8/8 Python/GPU regression scripts passed** on Mesa/EGL, including 618 village sites, 86,849 ordered commands and exact CPU comparisons.
- C++ standalone tests: Stage 172, 173, 179, 181, 187, 190, 192 and 195 passed (8/8).
- Stage 61–128 owned-chunk lifecycle mock: promotion, disk persistence, retirement, cancellation, GPU fence, shutdown passed with UBSan.
- New Stage 192/195 tests: ASan/UBSan passed.
- `OwnedWorldRuntime` and `VulkanMaterialWorldgen`: syntax checked with Vulkan/GLM test headers.

## Осталось

- **GPU village publication into the game is still disabled.** Parity, provenance and a retained private GPU buffer are not enough for authority transfer.
- Real `VulkanResidentLight`, neighbouring mesh jobs and `OwnedChunkPersistence` must produce receipts for the **candidate target**, not the unchanged source. The commit callback must be atomic with respect to world authority and persistent storage, with rollback or recovery on failure.
- Verify actual Vulkan compilation, Validation Layers and GPU execution on target devices. The environment does not contain the full system OpenGL/Vulkan development dependencies required to build and launch the complete game.

## Changed files

- `src/world/generation/Gpu_Village_Source_Validity.h`
- `src/world/generation/Gpu_Village_Publication_Transaction.h`
- `src/rendering/vulkan/streaming/OwnedWorldRuntime.h`
- `src/rendering/vulkan/worldgen/VulkanMaterialWorldgen.cpp`
- `tools/tests/test_vulkan_stage195_source_validity.cpp`
- `tools/tests/test_vulkan_stage192_publication_transaction.cpp`
- `tools/tests/test_vulkan_stage61_promotion_commit.py`
- `CMakeLists.txt`
