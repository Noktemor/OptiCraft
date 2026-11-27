# OptiCraft 0.13.1 — Stage 199–201: verified village result handoff

## Сделано

### Stage 199 — independent readback proof
- `Gpu_Village_Readback_Proof.h` independently compares **all 24,576 packed 32-bit words** (16,384 block words + 8,192 metadata words) against the finalized CPU oracle. No hashes, truncation, or acceptance of metadata-only mismatches.
- `VulkanMaterialWorldgen` now records a `vkCmdCopyBuffer` of the private village output into a persistent **96 KiB HOST_VISIBLE** staging buffer, after compute/transfer → transfer and transfer → host barriers. `poll_village_overlay_preview` only reads that buffer **after the exact Vulkan fence succeeds**.
- The host proof is bound to the source ticket, distinct target ticket, world epoch and chunk coordinates. A failure, incomplete comparison, stale target or readback exception rejects the GPU result. The source remains unchanged. The normal far-world pipeline does **not** perform this diagnostic readback.
- `OverlaySnapshot` retains a host proof only for a certified private village preview; `OwnedWorldRuntime` requires it before staging publication intent and while retaining that intent.

### Stage 200 — existing CPU promotion bridge
- Added `prepareCertifiedVillageChunk` to reconstruct a CPU `Chunk` from **verified target words** (not from the original GPU source), with zeroed light initially. The regular `Chunk_Manager::prepare_gpu_promotion_lighting` + arrival path will generate skylight, block light, fluid events and dirty mesh state.
- Added `commitCertifiedVillagePromotion` as a **separately invoked** owner-thread path using the **existing** `beginOwnedChunkPromotion` / owned readback / `stream.commitOwnedPromotion` / `manager.commit_gpu_chunk_promotion`. It validates current source claim, exact promotion token, readback quiescence and both source/target proof identities before committing. It does not create a competing ownership or persistence system.
- Automatic invocation of this helper is **not enabled**. The game still uses the original CPU fallback until actual Vulkan promotion, save/reload and failure recovery are validated on physical hardware.

### Stage 201 — dependency ordering and revision fences
- `DependencyReceipt` includes `targetInputRevision`, which must match the candidate's target ticket, in addition to the subsystem's own `outputRevision` and completion job/fence.
- `Gpu_Village_Publication_Transaction` now requires the dependency sequence **lighting → neighbour meshes → persistence**. Mixed target revisions and out-of-order acknowledgements abort the attempt. No dependency is auto-certified or synthesized.
- These gates apply to the separate future GPU-only publication protocol; the Stage 200 CPU promotion helper delegates lighting and storage to the existing authoritative CPU registration path.

## Протестировано
- `test_vulkan_stage199_readback_proof.cpp`: compares all 24,576 words; individually corrupts each word (including the final metadata word), checks missing/stale tickets, coordinates, epoch and incomplete spans. Standalone g++ and ASan/UBSan passed.
- `test_vulkan_stage192_publication_transaction.cpp`: revision mismatch, out-of-order dependencies, duplicate receipts, cancellation, callback failure, extreme coordinates. Standalone C++ passed.
- `test_vulkan_stage61_promotion_commit.py`: actual producer/owner coordinator source with mock Vulkan and CPU world; verified village target reconstruction added, and all existing promotion/persistence/retirement scenarios passed under UBSan.
- Vulkan recorder test `test_vulkan_stage176_overlay_recorder.cpp` compiled and ran with fake Vulkan, PASS.
- Python/Mesa tests Stage 157, 160–165, 171, 174–175 and 177 completed with zero regressions (GPU village chain: 618 sites; ordered commands: 86,849).

## Осталось
- Real target-device Vulkan validation and a full executable game build. This environment lacks system Vulkan/OpenGL/GLM development headers; fake Vulkan and Mesa regressions are not equivalent to running the game on iGPU/RTX hardware.
- Wire the Stage 200 bridge to the live promotion scheduler under explicit ownership/epoch checks; validate cancellation when neighbour voxels or source residency change while a promotion is in flight.
- Verify save/reload on actual worlds, light propagation and neighbour remesh following the normal CPU registration path.
- Native *far GPU-only* publication still requires separate atomic light/meshing/persistence completion and crash recovery; no automatic GPU-only publication is enabled.
