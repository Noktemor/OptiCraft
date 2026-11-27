# Stage 209 — GPU visual residency expansion

## Сделано

- `GpuOwnedReservePolicy` now computes a fixed Vulkan GPU-owned/CPU-mirror
  slot split when attaching a world, using the ordinary CPU render radius.
  It keeps at least one quarter of the shared resident table for CPU mirrors.
  The slot table itself remains unchanged (4096 on the default profile).
- For the default 4096-slot table: ordinary radius 6 reserves 2746 GPU-only
  slots; radius 8 reserves 1930; radius 12 reserves 1024. Previous allocation
  was 1024 slots for all these cases. Slots are 32x32x32, not 32x32 columns.
- Up to 4 accepted GPU-only requests (16 checks) per `load_around` admission
  wave, from 2 accepted (8 checks). The 8-entry CPU-preparation queue, GPU
  execution serialization, global memory budget and GPU meshing constraints
  remain in force.
- F3 now shows exact theoretical demand in the *far* GPU window (minus the CPU
  zone and one-chunk guard), as well as pending GPU generation work. The demand
  is not a promise of actual residency: persisted/empty terrain and changing
  priorities may reduce practical demand.

## Протестировано

- New C++ policy test checks reserved counts, CPU budget invariant, request
  budgets and exact GPU-ring demand against direct per-coordinate enumeration.
- Existing visual-distance and Vulkan world-policy tests pass.
- Stage61/62/63, Stage64/65/67/68, Stage73/74, Stage81/87/89, Stage128 and
  Stage200/202-204 promotion/persistence tests pass with the adjusted admission
  budgets and unchanged no-downgrade / fence / save contracts.

## Осталось

- Shared resident table is still capped at 4096 chunk sections; a visual
  radius of 32-48 may request far more than can fit simultaneously.
- CPU zone size changes during gameplay do not repartition live Vulkan slots;
  the reserve is recalculated on world reattachment (reload/restart).
- No claim of physical RTX 4060/iGPU speedup or complete game build: the test
  environment lacks system OpenGL/GLFW/GLM development dependencies.
- A larger-capacity resident architecture, deferred far-LOD pages, multiple
  generation queues and independent native GPU regional planning remain future
  work and need memory/performance profiling before adoption.
