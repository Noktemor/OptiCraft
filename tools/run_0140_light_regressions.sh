#!/usr/bin/env bash
set -u -o pipefail
cd "$(dirname "$0")/.."
failed=0
for test in run_cooperative_local_light.sh run_resumable_light_bfs.sh run_sliced_sky_columns.sh run_sliced_direct_sky.sh run_resident_sky_edits.sh run_fluid_queue.sh run_fluid_latency.sh run_tick_queue.sh run_tick_latency.sh run_tick_io_isolation.sh run_resident_processing.sh run_resident_plants.sh run_wild_population.sh run_storage_regressions.sh run_region_recovery.sh run_region_spatial_index.sh run_dimension_storage.sh run_world_checkpoint.sh; do
  printf '%-36s ' "$test"
  if timeout 90 "./tools/$test" > "/tmp/opticraft_${test%.sh}.log" 2>&1; then
    grep '^RESULT' "/tmp/opticraft_${test%.sh}.log" | tail -1 || echo PASS
  else
    failed=$((failed+1));echo FAIL;tail -15 "/tmp/opticraft_${test%.sh}.log"
  fi
done
exit "$failed"
