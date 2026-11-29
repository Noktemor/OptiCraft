# OptiCraft 0.13.1 — Tick & Physics

> Отчёт этапа разработки выпуска 0.13.2. Замеры на ограниченном тестовом стенде (Mesa llvmpipe / EGL; программная реализация графического устройства); аппаратные результаты выделяются отдельно. Исходная маркировка этапа и журналы сохранены.

## Сделано

- `src/core/game/Tick.h/.cpp`: fixed-step 20 TPS (50 ms), double accumulator, 250 ms wall-time clamp, maximum four due steps per outer iteration and 45 ms catch-up budget between whole ticks. Overdue steps are discarded to avoid spiral of death; `dropped_ticks` counts scheduled excess, not wall time beyond the clamp.
- Input → Physics → Pre → Simulate → Post; FIFO typed events delivered at phase boundaries. `emit_after(N, event)` uses integer tick deadlines. At most 4096 events dispatched per tick; remaining events stay queued. World reset clears pending events and aborts remaining phases of the current tick.
- Game actions, movement, horse physics, portal travel, day/night, weather, hunger, block entities, fluids, fire, mobs, villages, crops, saplings and item physics use fixed-step simulation. Rendering, UI, camera/visual updates and streaming retain their own timing. Player physics has three collision substeps per world tick.
- World commands (except clock controls), block break/drop notifications, potion impacts, player damage and copper interact/place/trigger notifications go through the event bus. Copper logic steps every two world ticks; discovery every 20 ticks.
- One player melee action per attacker per tick, shared player deadline across normal mobs and villages. Hostile, horse and knight cooldowns use integer counters. Other scripted bosses use integer attack/phase counters; Sun strikes use authored times rounded up to ticks; Moon casts every 54 active ticks. Per-boss damage is limited to a single successful hit per update. Separate attackers can strike in the same world tick.
- Physics batches for pigs, cows, sheep, hostile mobs, and dropped items; hostile line-of-sight also parallelized. Shared world mutation, inventory, entity creation/deletion, and damage commit stay on the simulation thread. Navigation submissions synchronized; chunk lookup cache invalidated by manager identity and epoch. Worker pool has up to two additional threads plus caller, depending on hardware. No GL/Vulkan API calls from physics jobs.
- Vulkan checks free frame slot before preparing render work; main loop yields briefly if no frame was submitted. Existing GPU worldgen/meshing scheduler retained.

## Протестировано

- Final Release build: GCC/CMake/Ninja, both render backends compiled and linked, exit 0.
- Standalone `test_tick_scheduler.cpp`: 60, 1000, 2000, 5000, 10000, 18400 synthetic iterations per second all yield exactly 20 ticks; zero-time loops do not advance time. Lag, invalid input, phase ordering, delayed events, event overflow retention, reset, boss tick strike positions, and parallel/serial equality passed. 100000 synthetic bodies over 20 steps: ~10 ms total in this container (simple integration, no voxel collisions; not a mob benchmark).
- `test_copper_logic.py`: wire, wall, door, observer, piston, sticky piston, chunk boundary, assets — pass.
- `test_boss_choreography.cpp` and `test_celestial_boss_rules.cpp`: pass.
- Intermediate runtime with same tick scheduler and parallel entity integration: Xvfb/Mesa software Vulkan, 65 s, summon 50 pigs + 50 cows + 50 zombies successful. 167 world ticks logged, steady gameplay windows approximately 17.5–21.8 TPS after loading, initially slower during loading and renderer stalls. Process stopped by test timeout (124); no crash observed in that window. Final integer boss timer and hostile sight changes were compiled; runtime result is from preceding build.

Run standalone test from project root:

```sh
g++ -std=c++20 -O2 -pthread -Isrc src/core/game/Tick.cpp tools/tests/test_tick_scheduler.cpp -o /tmp/opticraft_tick_test
/tmp/opticraft_tick_test
```

`OPTICRAFT_TICK_TELEMETRY=1` prints TPS/target/total/dropped/pending to stdout. Default behavior is enabled without environment variables.

## Осталось

- Hardware tests on Intel UHD/RTX 4060 Laptop; stress profiling of actual mob/block collision and nav queues. No guarantee of 20 TPS under unlimited load: individual ticks are not preemptible and long synchronous tasks can exceed the budget.
- Independent falling placed-block (sand/gravel) entity system does not exist in this version; physics batches currently cover existing dropped blocks/items and mobs. Horses, bosses and village simulation remain serial. No complete entity interpolation yet.
- Event migration covers key gameplay boundaries, not every internal block mutation or inventory/UI action. Existing fixed-step timers in noncombat systems may still be expressed in seconds internally. Not a full deterministic replay system.
