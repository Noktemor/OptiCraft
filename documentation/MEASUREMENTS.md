# Результаты тестов OptiCraft

25 декабря 2026 г. · OptiCraft 1.0.0-rc1 · Ubuntu 26.04.1 LTS · Intel Core i5-13420H · GCC 15.2.0 · Release, LTO выключена.

Vulkan запускался с одним ICD на прогон.

- **Intel(R) Graphics (RPL-P)** (Intel open-source Mesa driver, Mesa 26.2.4-1ubuntu1~26.04.1) — CTest, всего 324. Прошли 321, завершились ошибкой 1, не запустились 2. Общее время 28.39 с.
- **NVIDIA GeForce RTX 4060 Laptop GPU** (NVIDIA, 595.112.07) — CTest, всего 324. Прошли 321, завершились ошибкой 1, не запустились 2. Общее время 39.52 с.

## Аппаратные тесты Vulkan

| Тест | Intel | NVIDIA |
|---|---:|---:|
| `far_segmented_upload` | Прошёл, 0.026 с | Прошёл, 0.211 с |
| `gpu_mesh_geometry` | Прошёл, 5.793 с | Прошёл, 18.150 с |
| `gpu_ridge_division` | Прошёл, 0.082 с | Прошёл, 0.379 с |
| `gpu_ridge_height` | Ошибка, 0.212 с | Ошибка, 0.243 с |
| `gpu_ridge_height_exact` | Прошёл, 0.488 с | Прошёл, 0.426 с |
| `gpu_ridge_height_strict` | Прошёл, 0.493 с | Прошёл, 0.173 с |
| `rift_observatory_vulkan` | Прошёл, 0.527 с | Прошёл, 0.726 с |

## Остальные тесты CTest

| Тест | Intel | NVIDIA |
|---|---:|---:|
| `addressed_caves` | Прошёл, 0.089 с | Прошёл, 0.097 с |
| `advancement_locales` | Прошёл, 0.005 с | Прошёл, 0.004 с |
| `airfoil_flight` | Прошёл, 0.005 с | Прошёл, 0.004 с |
| `amber_slide` | Прошёл, 0.002 с | Прошёл, 0.002 с |
| `anchor_vault_save` | Прошёл, 0.003 с | Прошёл, 0.004 с |
| `anvil_transaction` | Прошёл, 0.072 с | Прошёл, 0.060 с |
| `anvil_wear_rules` | Прошёл, 0.010 с | Прошёл, 0.002 с |
| `anvil_work_codec` | Прошёл, 0.007 с | Прошёл, 0.006 с |
| `armor_stands` | Прошёл, 0.008 с | Прошёл, 0.004 с |
| `armor_ward_rules` | Прошёл, 0.001 с | Прошёл, 0.002 с |
| `arrival_liquid_masks` | Прошёл, 0.236 с | Прошёл, 0.225 с |
| `arrival_source_masks` | Прошёл, 0.047 с | Прошёл, 0.049 с |
| `bastion_foundry_route` | Прошёл, 0.049 с | Прошёл, 0.043 с |
| `bastion_foundry_world_settings` | Прошёл, 0.005 с | Прошёл, 0.003 с |
| `bat_audio` | Прошёл, 0.004 с | Прошёл, 0.006 с |
| `bat_rules` | Прошёл, 0.005 с | Прошёл, 0.006 с |
| `beacon_arrow` | Прошёл, 0.002 с | Прошёл, 0.003 с |
| `bed_respawn_rules` | Прошёл, 0.002 с | Прошёл, 0.002 с |
| `bed_respawn_world_settings` | Прошёл, 0.003 с | Прошёл, 0.004 с |
| `bird_raid_rules` | Прошёл, 0.004 с | Прошёл, 0.005 с |
| `bird_raid_world_settings` | Прошёл, 0.009 с | Прошёл, 0.017 с |
| `bird_rider_pose` | Прошёл, 0.011 с | Прошёл, 0.015 с |
| `block_grid_opaque_projection` | Прошёл, 2.717 с | Прошёл, 2.339 с |
| `boss_ground_wave` | Прошёл, 0.003 с | Прошёл, 0.007 с |
| `bow_force` | Прошёл, 0.003 с | Прошёл, 0.006 с |
| `brew_batch` | Прошёл, 0.010 с | Прошёл, 0.004 с |
| `bristle_ward` | Прошёл, 0.002 с | Прошёл, 0.002 с |
| `cactus_contact` | Прошёл, 0.001 с | Прошёл, 0.001 с |
| `cactus_rules` | Прошёл, 0.001 с | Прошёл, 0.001 с |
| `cake` | Прошёл, 0.003 с | Прошёл, 0.004 с |
| `carved_pumpkin` | Прошёл, 0.002 с | Прошёл, 0.003 с |
| `cauldron_rain` | Прошёл, 0.008 с | Прошёл, 0.005 с |
| `cave_drips` | Прошёл, 0.008 с | Прошёл, 0.002 с |
| `cave_dust` | Прошёл, 0.008 с | Прошёл, 0.002 с |
| `cave_point_raster` | Прошёл, 0.096 с | Прошёл, 0.094 с |
| `celestial_death` | Прошёл, 0.003 с | Прошёл, 0.004 с |
| `checkpoint_publication_lane` | Прошёл, 0.005 с | Прошёл, 0.005 с |
| `checkpoint_sidecar_capture` | Прошёл, 0.027 с | Прошёл, 0.027 с |
| `chest_lid_geometry` | Прошёл, 0.002 с | Прошёл, 0.014 с |
| `chest_lid_state` | Прошёл, 0.002 с | Прошёл, 0.010 с |
| `chest_visual` | Прошёл, 0.001 с | Прошёл, 0.004 с |
| `chicken_egg` | Прошёл, 0.002 с | Прошёл, 0.003 с |
| `chunk_height_map` | Прошёл, 0.004 с | Прошёл, 0.004 с |
| `chunk_residency_plan` | Прошёл, 0.027 с | Прошёл, 0.032 с |
| `classic_landmarks` | Прошёл, 0.004 с | Прошёл, 0.007 с |
| `cobweb` | Прошёл, 0.019 с | Прошёл, 0.023 с |
| `cocoa_pods` | Прошёл, 0.002 с | Прошёл, 0.002 с |
| `cold_family_rules` | Прошёл, 0.001 с | Прошёл, 0.002 с |
| `cold_family_save` | Прошёл, 0.050 с | Прошёл, 0.056 с |
| `color_recipes` | Прошёл, 0.014 с | Прошёл, 0.015 с |
| `color_workshop` | Прошёл, 0.005 с | Прошёл, 0.008 с |
| `compiled_assets` | Прошёл, 0.082 с | Прошёл, 0.062 с |
| `compound_wild_save` | Прошёл, 0.004 с | Прошёл, 0.003 с |
| `copper_books` | Прошёл, 0.004 с | Прошёл, 0.002 с |
| `copper_door_pair` | Прошёл, 0.004 с | Прошёл, 0.003 с |
| `copper_nc_dense_cleanup` | Прошёл, 0.052 с | Прошёл, 0.054 с |
| `copper_nc_journal` | Прошёл, 0.178 с | Прошёл, 0.173 с |
| `copper_piston_cascade` | Прошёл, 0.054 с | Прошёл, 0.056 с |
| `copper_resident_semantics` | Прошёл, 0.341 с | Прошёл, 0.349 с |
| `copper_wire_shape` | Прошёл, 0.003 с | Прошёл, 0.002 с |
| `crested_whistler` | Прошёл, 0.006 с | Прошёл, 0.007 с |
| `crown_flecks` | Прошёл, 0.010 с | Прошёл, 0.002 с |
| `crypt_expeditions` | Прошёл, 0.017 с | Прошёл, 0.012 с |
| `deferred_small_file` | Прошёл, 0.007 с | Прошёл, 0.004 с |
| `depth_grip` | Прошёл, 0.002 с | Прошёл, 0.003 с |
| `depth_hum` | Прошёл, 0.001 с | Прошёл, 0.002 с |
| `desert_cistern_world_settings` | Прошёл, 0.002 с | Прошёл, 0.004 с |
| `dry_cistern_layout` | Прошёл, 0.022 с | Прошёл, 0.042 с |
| `dune_worn_rules` | Прошёл, 0.003 с | Прошёл, 0.005 с |
| `ember_arrow_status` | Прошёл, 0.002 с | Прошёл, 0.002 с |
| `ember_trail_catalog` | Прошёл, 0.008 с | Прошёл, 0.012 с |
| `enchant_catalog` | Прошёл, 0.006 с | Прошёл, 0.003 с |
| `enchant_rank_codec` | Прошёл, 0.003 с | Прошёл, 0.006 с |
| `enchant_text_codec` | Прошёл, 0.003 с | Прошёл, 0.005 с |
| `expedition_beacon` | Прошёл, 0.003 с | Прошёл, 0.004 с |
| `expedition_journal` | Прошёл, 0.002 с | Прошёл, 0.002 с |
| `fading_trace` | Прошёл, 0.020 с | Прошёл, 0.016 с |
| `falling_blocks_mass` | Прошёл, 0.033 с | Прошёл, 0.033 с |
| `far_canonical_quad` | Прошёл, 0.709 с | Прошёл, 0.739 с |
| `far_cell_owner_map` | Прошёл, 0.113 с | Прошёл, 0.126 с |
| `far_compact_y` | Прошёл, 0.106 с | Прошёл, 0.106 с |
| `far_direct_mask` | Прошёл, 0.467 с | Прошёл, 0.491 с |
| `far_greedy_row_mask` | Прошёл, 0.465 с | Прошёл, 0.490 с |
| `far_loading_receipt` | Прошёл, 0.010 с | Прошёл, 0.010 с |
| `far_lookup_plan` | Прошёл, 0.180 с | Прошёл, 0.183 с |
| `far_material_score` | Прошёл, 0.350 с | Прошёл, 0.343 с |
| `far_mesh_handoff` | Прошёл, 0.003 с | Прошёл, 0.003 с |
| `far_mesh_recall` | Прошёл, 0.003 с | Прошёл, 0.004 с |
| `far_paged_storage` | Прошёл, 0.059 с | Прошёл, 0.053 с |
| `far_projected_refine` | Прошёл, 0.023 с | Прошёл, 0.028 с |
| `far_sampled_grid` | Прошёл, 0.468 с | Прошёл, 0.470 с |
| `far_saved_height_cache` | Прошёл, 0.004 с | Прошёл, 0.003 с |
| `far_terrace_cover` | Прошёл, 0.002 с | Прошёл, 0.002 с |
| `far_turn_history` | Прошёл, 0.041 с | Прошёл, 0.047 с |
| `far_view_refine` | Прошёл, 0.021 с | Прошёл, 0.021 с |
| `far_wall_runs` | Прошёл, 1.161 с | Прошёл, 1.160 с |
| `festival_light` | Прошёл, 0.001 с | Прошёл, 0.001 с |
| `festival_light_visual` | Прошёл, 0.003 с | Прошёл, 0.003 с |
| `first_draw_frustum` | Прошёл, 0.050 с | Прошёл, 0.046 с |
| `fishing_line` | Прошёл, 0.002 с | Прошёл, 0.006 с |
| `fishing_lucky_float` | Прошёл, 0.003 с | Прошёл, 0.006 с |
| `fishing_water_call` | Прошёл, 0.065 с | Прошёл, 0.077 с |
| `fishing_water_call_codec` | Прошёл, 0.008 с | Прошёл, 0.022 с |
| `game_chat` | Прошёл, 0.002 с | Прошёл, 0.006 с |
| `game_owner_clocks` | Прошёл, 0.003 с | Прошёл, 0.006 с |
| `golden_food` | Прошёл, 0.005 с | Прошёл, 0.012 с |
| `golem_assembly` | Прошёл, 0.002 с | Прошёл, 0.003 с |
| `gourd_rules` | Прошёл, 0.005 с | Прошёл, 0.012 с |
| `gpu_mesh_queue_arena_safety` | Прошёл, 0.004 с | Прошёл, 0.007 с |
| `gpu_mesh_transaction_oom` | Прошёл, 0.002 с | Прошёл, 0.002 с |
| `gpu_region_streaming_order` | Прошёл, 0.012 с | Прошёл, 0.014 с |
| `guardian_death_loot` | Прошёл, 0.002 с | Прошёл, 0.003 с |
| `heathwatch_layout` | Прошёл, 0.026 с | Прошёл, 0.045 с |
| `heathwatch_regions` | Прошёл, 0.007 с | Прошёл, 0.008 с |
| `heathwatch_weaver` | Прошёл, 0.003 с | Прошёл, 0.003 с |
| `heathwatch_weaver_save` | Прошёл, 0.009 с | Прошёл, 0.002 с |
| `heraldic_banners` | Прошёл, 0.002 с | Прошёл, 0.003 с |
| `horse_barding_loot` | Прошёл, 0.013 с | Прошёл, 0.013 с |
| `horse_barding_save` | Прошёл, 0.003 с | Прошёл, 0.003 с |
| `instant_potions` | Прошёл, 0.005 с | Прошёл, 0.002 с |
| `item_frames` | Прошёл, 0.012 с | Прошёл, 0.005 с |
| `knight_axe_contact` | Прошёл, 0.253 с | Прошёл, 0.232 с |
| `knight_seal_codec` | Прошёл, 0.002 с | Прошёл, 0.002 с |
| `knight_visual_fit` | Прошёл, 0.001 с | Прошёл, 0.004 с |
| `light_dod` | Прошёл, 0.180 с | Прошёл, 0.181 с |
| `light_height_reduction` | Прошёл, 0.019 с | Прошёл, 0.019 с |
| `light_sky_masks_payload` | Прошёл, 0.010 с | Прошёл, 0.010 с |
| `light_work_state` | Прошёл, 0.006 с | Прошёл, 0.008 с |
| `liquid_bucket` | Прошёл, 0.003 с | Прошёл, 0.003 с |
| `local_block_light_cache` | Прошёл, 0.197 с | Прошёл, 0.194 с |
| `local_light_readiness` | Прошёл, 0.010 с | Прошёл, 0.008 с |
| `marsh_hut_rules_and_save` | Прошёл, 0.020 с | Прошёл, 0.029 с |
| `marsh_hut_world_settings` | Прошёл, 0.003 с | Прошёл, 0.005 с |
| `melee_ember` | Прошёл, 0.003 с | Прошёл, 0.002 с |
| `melee_specialty` | Прошёл, 0.004 с | Прошёл, 0.002 с |
| `mesh_transactions` | Прошёл, 0.017 с | Прошёл, 0.025 с |
| `might_brews` | Прошёл, 0.011 с | Прошёл, 0.002 с |
| `milk_use` | Прошёл, 0.002 с | Прошёл, 0.005 с |
| `mine_spinner_rules` | Прошёл, 0.007 с | Прошёл, 0.003 с |
| `mob_fire_visual` | Прошёл, 0.005 с | Прошёл, 0.003 с |
| `mob_name_tag` | Не запущен: ошибка линковки | Не запущен: ошибка линковки |
| `mob_spatial_owner_phase` | Прошёл, 0.002 с | Прошёл, 0.003 с |
| `moon_blade_contact` | Прошёл, 0.007 с | Прошёл, 0.004 с |
| `mule_breeding` | Прошёл, 0.003 с | Прошёл, 0.004 с |
| `named_stack_readers` | Прошёл, 0.005 с | Прошёл, 0.005 с |
| `nether_waystation` | Прошёл, 0.006 с | Прошёл, 0.006 с |
| `ocean_salvage_layout` | Прошёл, 0.532 с | Прошёл, 0.531 с |
| `ocean_salvage_world_settings` | Прошёл, 0.005 с | Прошёл, 0.005 с |
| `ocean_survey` | Прошёл, 0.047 с | Прошёл, 0.033 с |
| `orgasm_cold_light` | Прошёл, 0.016 с | Прошёл, 0.007 с |
| `orgasm_contact_deadline` | Прошёл, 0.014 с | Прошёл, 0.013 с |
| `orgasm_deferred_interior` | Прошёл, 0.003 с | Прошёл, 0.003 с |
| `orgasm_disk_queue` | Прошёл, 0.014 с | Прошёл, 0.015 с |
| `orgasm_exact_visual` | Прошёл, 0.009 с | Прошёл, 0.013 с |
| `orgasm_far_base_reuse` | Прошёл, 0.037 с | Прошёл, 0.032 с |
| `orgasm_far_base_tree_reuse` | Прошёл, 0.035 с | Прошёл, 0.037 с |
| `orgasm_far_coarse_lead` | Прошёл, 0.007 с | Прошёл, 0.007 с |
| `orgasm_far_empty_mask` | Прошёл, 0.059 с | Прошёл, 0.017 с |
| `orgasm_far_entrance_detail` | Прошёл, 0.037 с | Прошёл, 0.034 с |
| `orgasm_far_material_detail` | Прошёл, 0.025 с | Прошёл, 0.024 с |
| `orgasm_far_recenter_carry` | Прошёл, 0.235 с | Прошёл, 0.208 с |
| `orgasm_far_relief_detail` | Прошёл, 0.027 с | Прошёл, 0.018 с |
| `orgasm_far_river_detail` | Прошёл, 0.025 с | Прошёл, 0.030 с |
| `orgasm_far_saved_lane` | Прошёл, 0.044 с | Прошёл, 0.042 с |
| `orgasm_far_shore_detail` | Прошёл, 0.021 с | Прошёл, 0.018 с |
| `orgasm_far_sky_base_reuse` | Прошёл, 0.006 с | Прошёл, 0.008 с |
| `orgasm_far_tree_crown` | Прошёл, 0.794 с | Прошёл, 0.798 с |
| `orgasm_far_vertical_below` | Прошёл, 0.005 с | Прошёл, 0.004 с |
| `orgasm_far_vertical_below_legacy` | Прошёл, 0.015 с | Прошёл, 0.015 с |
| `orgasm_far_water_depth` | Прошёл, 0.003 с | Прошёл, 0.002 с |
| `orgasm_far_water_depth_legacy` | Прошёл, 0.012 с | Прошёл, 0.012 с |
| `orgasm_far_woodland_detail` | Прошёл, 0.018 с | Прошёл, 0.017 с |
| `orgasm_gpu_plan` | Прошёл, 0.051 с | Прошёл, 0.071 с |
| `orgasm_hardware_report` | Прошёл, 0.052 с | Прошёл, 0.051 с |
| `orgasm_host_memory_sampler` | Прошёл, 0.058 с | Прошёл, 0.061 с |
| `orgasm_legacy_index` | Прошёл, 0.176 с | Прошёл, 0.166 с |
| `orgasm_region_forecast` | Прошёл, 0.004 с | Прошёл, 0.007 с |
| `orgasm_region_probe_gate` | Прошёл, 0.004 с | Прошёл, 0.003 с |
| `orgasm_reprioritize_suffix` | Прошёл, 0.100 с | Прошёл, 0.109 с |
| `orgasm_request_budget` | Прошёл, 0.020 с | Прошёл, 0.027 с |
| `orgasm_resident_memory` | Прошёл, 0.003 с | Прошёл, 0.005 с |
| `orgasm_retention` | Прошёл, 0.004 с | Прошёл, 0.005 с |
| `orgasm_section_fluid_queue` | Прошёл, 0.260 с | Прошёл, 0.256 с |
| `orgasm_structure_cache` | Прошёл, 0.010 с | Прошёл, 0.021 с |
| `orgasm_surface_lane` | Прошёл, 0.512 с | Прошёл, 0.537 с |
| `orgasm_surface_proxy` | Прошёл, 0.046 с | Прошёл, 0.063 с |
| `pack_caravan` | Прошёл, 0.006 с | Прошёл, 0.002 с |
| `pack_donkey_save` | Прошёл, 0.017 с | Прошёл, 0.027 с |
| `pig_boost` | Прошёл, 0.004 с | Прошёл, 0.003 с |
| `pig_ride_rules` | Прошёл, 0.002 с | Прошёл, 0.002 с |
| `pig_saddle_save` | Прошёл, 0.004 с | Прошёл, 0.003 с |
| `player_axis_collision` | Прошёл, 0.004 с | Прошёл, 0.003 с |
| `player_blast_motion` | Прошёл, 0.002 с | Прошёл, 0.005 с |
| `player_burn` | Прошёл, 0.006 с | Прошёл, 0.009 с |
| `player_burn_world_settings` | Прошёл, 0.006 с | Прошёл, 0.009 с |
| `player_frame_status` | Прошёл, 0.064 с | Прошёл, 0.082 с |
| `player_swept_residency` | Прошёл, 0.032 с | Прошёл, 0.036 с |
| `portal_transit` | Прошёл, 0.003 с | Прошёл, 0.006 с |
| `potion_corruption` | Прошёл, 0.007 с | Прошёл, 0.002 с |
| `precipitation_audio` | Прошёл, 0.003 с | Прошёл, 0.002 с |
| `pressure_contact_sampler` | Прошёл, 0.245 с | Прошёл, 0.251 с |
| `rabbit_loot` | Прошёл, 0.017 с | Прошёл, 0.012 с |
| `rail_carts` | Прошёл, 0.006 с | Прошёл, 0.005 с |
| `rain_visual` | Прошёл, 0.004 с | Прошёл, 0.003 с |
| `recipe_knowledge` | Прошёл, 0.006 с | Прошёл, 0.011 с |
| `record_player` | Прошёл, 0.044 с | Прошёл, 0.042 с |
| `reed_rules` | Прошёл, 0.002 с | Прошёл, 0.002 с |
| `reef_pressure_status` | Прошёл, 0.002 с | Прошёл, 0.003 с |
| `region_cache_probe` | Прошёл, 0.003 с | Прошёл, 0.005 с |
| `region_cache_ready_value` | Прошёл, 0.003 с | Прошёл, 0.003 с |
| `region_packed_rle` | Прошёл, 0.234 с | Прошёл, 0.191 с |
| `resonator_timbre` | Прошёл, 0.013 с | Прошёл, 0.019 с |
| `resumable_worldgen_budget` | Прошёл, 0.002 с | Прошёл, 0.003 с |
| `ridge_climate_rows` | Прошёл, 0.076 с | Прошёл, 0.083 с |
| `ridge_height_forecast` | Прошёл, 0.002 с | Прошёл, 0.003 с |
| `ridge_height_mailbox` | Прошёл, 0.003 с | Прошёл, 0.002 с |
| `ridge_height_proof` | Прошёл, 0.003 с | Прошёл, 0.003 с |
| `ridge_int_anchor_rows` | Прошёл, 0.089 с | Прошёл, 0.107 с |
| `ridge_ore_row` | Прошёл, 0.018 с | Прошёл, 0.025 с |
| `ridge_spirv_float_contract` | Прошёл, 0.003 с | Прошёл, 0.003 с |
| `rift_advancement` | Прошёл, 0.065 с | Прошёл, 0.059 с |
| `rift_coffer` | Прошёл, 0.023 с | Прошёл, 0.025 с |
| `rift_equipment_rewards` | Прошёл, 0.056 с | Прошёл, 0.059 с |
| `rift_equipment_settings` | Прошёл, 0.003 с | Прошёл, 0.004 с |
| `rift_lens_guide` | Прошёл, 0.002 с | Прошёл, 0.002 с |
| `rift_observatory` | Прошёл, 0.027 с | Прошёл, 0.024 с |
| `rift_pass_route` | Прошёл, 0.013 с | Прошёл, 0.007 с |
| `rift_pass_world_settings` | Прошёл, 0.003 с | Прошёл, 0.003 с |
| `rift_shrine_layout` | Прошёл, 0.003 с | Прошёл, 0.002 с |
| `rift_shrine_world_settings` | Прошёл, 0.002 с | Прошёл, 0.003 с |
| `rime_archer_rules` | Прошёл, 0.006 с | Прошёл, 0.005 с |
| `river_adaptive_points` | Прошёл, 0.144 с | Прошёл, 0.148 с |
| `river_adaptive_points_reference` | Прошёл, 0.184 с | Прошёл, 0.163 с |
| `river_anchor_proof` | Прошёл, 0.008 с | Прошёл, 0.008 с |
| `river_basin_inflow_oracle` | Прошёл, 1.722 с | Прошёл, 1.723 с |
| `river_basin_seed_mask` | Прошёл, 0.206 с | Прошёл, 0.214 с |
| `river_compact_full_raster` | Прошёл, 0.051 с | Прошёл, 0.043 с |
| `river_compact_watershed` | Прошёл, 0.045 с | Прошёл, 0.047 с |
| `river_demand_tiles` | Прошёл, 0.067 с | Прошёл, 0.062 с |
| `river_demand_tiles_paint_reference` | Прошёл, 0.075 с | Прошёл, 0.067 с |
| `river_dry_column` | Прошёл, 0.288 с | Прошёл, 0.296 с |
| `river_dry_column_reference` | Прошёл, 0.293 с | Прошёл, 0.290 с |
| `river_forecast_ready` | Прошёл, 0.007 с | Прошёл, 0.007 с |
| `river_full_raster_reference` | Прошёл, 0.060 с | Прошёл, 0.065 с |
| `river_lattice_height_rows` | Прошёл, 0.037 с | Прошёл, 0.038 с |
| `river_normalize_rect` | Прошёл, 0.051 с | Прошёл, 0.050 с |
| `river_normalized_ground` | Прошёл, 0.126 с | Прошёл, 0.126 с |
| `river_scratch_modes` | Прошёл, 0.045 с | Прошёл, 0.032 с |
| `river_small_queue` | Прошёл, 0.173 с | Прошёл, 0.169 с |
| `river_unvisited_rows` | Прошёл, 0.148 с | Прошёл, 0.145 с |
| `row_boats` | Прошёл, 0.007 с | Прошёл, 0.004 с |
| `rust_chunk_storage_codec` | Прошёл, 0.298 с | Прошёл, 0.295 с |
| `rust_chunk_storage_units` | Прошёл, 1.380 с | Прошёл, 0.058 с |
| `second_flight_catalog` | Прошёл, 0.006 с | Прошёл, 0.009 с |
| `sheep_grazing` | Прошёл, 0.003 с | Прошёл, 0.001 с |
| `shelf_circle` | Прошёл, 0.001 с | Прошёл, 0.002 с |
| `shelf_purchase` | Прошёл, 0.003 с | Прошёл, 0.002 с |
| `shield_offhand` | Прошёл, 0.004 с | Прошёл, 0.009 с |
| `shore_fireflies` | Прошёл, 0.010 с | Прошёл, 0.002 с |
| `sign_text` | Прошёл, 0.002 с | Прошёл, 0.005 с |
| `skeleton_spider_riding_pose` | Прошёл, 0.015 с | Прошёл, 0.012 с |
| `skeleton_wake` | Не запущен: ошибка линковки | Не запущен: ошибка линковки |
| `slime_landing` | Прошёл, 0.002 с | Прошёл, 0.002 с |
| `snow_aurochs_adult_model` | Прошёл, 0.015 с | Прошёл, 0.015 с |
| `snow_aurochs_calf_model` | Прошёл, 0.009 с | Прошёл, 0.005 с |
| `snow_guardian_climate` | Прошёл, 0.002 с | Прошёл, 0.002 с |
| `snow_guardian_mask` | Прошёл, 0.002 с | Прошёл, 0.002 с |
| `snow_guardian_mask_model` | Прошёл, 0.027 с | Прошёл, 0.029 с |
| `snow_guardian_trail` | Прошёл, 0.002 с | Прошёл, 0.003 с |
| `snow_refuge_layout` | Прошёл, 0.008 с | Прошёл, 0.010 с |
| `snow_refuge_residents` | Прошёл, 0.008 с | Прошёл, 0.011 с |
| `snow_refuge_world_settings` | Прошёл, 0.002 с | Прошёл, 0.002 с |
| `solar_afterimage` | Прошёл, 0.002 с | Прошёл, 0.003 с |
| `solar_clock` | Прошёл, 0.003 с | Прошёл, 0.002 с |
| `spark_repair` | Прошёл, 0.006 с | Прошёл, 0.020 с |
| `specialist_ward_catalog` | Прошёл, 0.010 с | Прошёл, 0.024 с |
| `sponge` | Прошёл, 0.002 с | Прошёл, 0.009 с |
| `sporeback` | Прошёл, 0.007 с | Прошёл, 0.007 с |
| `sporeback_provision` | Прошёл, 0.021 с | Прошёл, 0.021 с |
| `square_chunk_window` | Прошёл, 0.006 с | Прошёл, 0.007 с |
| `stone_borer_break` | Прошёл, 0.004 с | Прошёл, 0.004 с |
| `stone_borer_nests` | Прошёл, 0.010 с | Прошёл, 0.010 с |
| `stone_borer_release` | Прошёл, 0.002 с | Прошёл, 0.002 с |
| `stone_oath` | Прошёл, 0.023 с | Прошёл, 0.045 с |
| `storm_mount_models` | Прошёл, 0.016 с | Прошёл, 0.024 с |
| `storm_raid_rules` | Прошёл, 0.009 с | Прошёл, 0.009 с |
| `storm_raid_state` | Прошёл, 0.006 с | Прошёл, 0.006 с |
| `storm_raid_world_settings` | Прошёл, 0.011 с | Прошёл, 0.017 с |
| `strength_damage` | Прошёл, 0.008 с | Прошёл, 0.002 с |
| `sun_body_contact` | Прошёл, 0.012 с | Прошёл, 0.017 с |
| `sun_hand_contact` | Прошёл, 0.009 с | Прошёл, 0.005 с |
| `survey_enlarge` | Прошёл, 0.028 с | Прошёл, 0.026 с |
| `survey_map` | Прошёл, 0.006 с | Прошёл, 0.010 с |
| `sword_sweep_rules` | Прошёл, 0.003 с | Прошёл, 0.002 с |
| `tamped_path` | Прошёл, 0.003 с | Прошёл, 0.003 с |
| `thunderstorm` | Прошёл, 0.026 с | Прошёл, 0.025 с |
| `tick_latency` | Прошёл, 0.018 с | Прошёл, 0.018 с |
| `tick_queue` | Прошёл, 0.239 с | Прошёл, 0.233 с |
| `tide_tread_catalog` | Прошёл, 0.006 с | Прошёл, 0.019 с |
| `torch_mount` | Прошёл, 0.002 с | Прошёл, 0.002 с |
| `updraft` | Прошёл, 0.002 с | Прошёл, 0.002 с |
| `village_watch_rules_and_save` | Прошёл, 0.024 с | Прошёл, 0.030 с |
| `village_watch_world_settings` | Прошёл, 0.005 с | Прошёл, 0.003 с |
| `villager_curse` | Прошёл, 0.003 с | Прошёл, 0.002 с |
| `visual_material_palette` | Прошёл, 0.003 с | Прошёл, 0.002 с |
| `vulkan_pipeline_cache_header` | Прошёл, 0.002 с | Прошёл, 0.002 с |
| `wall_map_visual` | Прошёл, 0.019 с | Прошёл, 0.007 с |
| `wayfarer_compass` | Прошёл, 0.003 с | Прошёл, 0.002 с |
| `weakness_forms` | Прошёл, 0.007 с | Прошёл, 0.002 с |
| `weakness_potion` | Прошёл, 0.007 с | Прошёл, 0.002 с |
| `web_rider_checkpoint` | Прошёл, 0.005 с | Прошёл, 0.009 с |
| `web_rider_rules` | Прошёл, 0.009 с | Прошёл, 0.017 с |
| `wet_surface` | Прошёл, 0.007 с | Прошёл, 0.003 с |
| `wide_swing_codec` | Прошёл, 0.019 с | Прошёл, 0.040 с |
| `work_snapshot_hints` | Прошёл, 0.024 с | Прошёл, 0.015 с |
| `worldgen_ore_simd` | Прошёл, 0.296 с | Прошёл, 0.287 с |
| `zombie_fire_contact` | Прошёл, 0.007 с | Прошёл, 0.007 с |

### Метрики Vulkan на Intel(R) Graphics (RPL-P)

- `far_segmented_upload` — Передача 3 000 000 байт совпала побайтово, 25 диапазонов.
- `gpu_mesh_geometry` — 20 вариантов геометрии прошли.
- `gpu_ridge_division` — Проверено 1 048 576 значений  расхождений 0.
- `gpu_ridge_height` — Проверено 477 328 значений  расхождений 1. 20 батчей, отправка и ожидание GPU 0.451–2.740 мс.
- `gpu_ridge_height_exact` — Проверено 477 328 значений  расхождений 0. 20 батчей, отправка и ожидание GPU 0.496–3.543 мс.
- `gpu_ridge_height_strict` — Строгий FP32 активен. 20 батчей, отправка и ожидание GPU 0.375–10.936 мс.
- `rift_observatory_vulkan` — Проверено 3 276 800 вокселей, 12 объектов, 3 seed и 4 планировки.

### Ошибки CTest на Intel(R) Graphics (RPL-P)

- `gpu_ridge_height`
  ```text
  mismatch 6 24 29 137 136
  batch 11 rect=193x193 gpu_submit_wait_ms=1.47026
  batch 12 rect=64x16 gpu_submit_wait_ms=0.473223
  batch 13 rect=64x16 gpu_submit_wait_ms=0.512867
  batch 14 rect=64x16 gpu_submit_wait_ms=0.540993
  batch 15 rect=64x16 gpu_submit_wait_ms=0.450926
  batch 16 rect=81x81 gpu_submit_wait_ms=0.671936
  batch 17 rect=81x81 gpu_submit_wait_ms=0.646154
  batch 18 rect=81x81 gpu_submit_wait_ms=0.685104
  batch 19 rect=81x81 gpu_submit_wait_ms=0.69391
  checks=477328 wrong=1 pending_polls=20 hash=593efb3dcf8eb5af
  ```

### Метрики Vulkan на NVIDIA GeForce RTX 4060 Laptop GPU

- `far_segmented_upload` — Передача 3 000 000 байт совпала побайтово, 25 диапазонов.
- `gpu_mesh_geometry` — 20 вариантов геометрии прошли.
- `gpu_ridge_division` — Проверено 1 048 576 значений  расхождений 0.
- `gpu_ridge_height` — Проверено 477 328 значений  расхождений 1. 20 батчей, отправка и ожидание GPU 0.038–0.404 мс.
- `gpu_ridge_height_exact` — 20 батчей, отправка и ожидание GPU 0.046–0.426 мс.
- `gpu_ridge_height_strict` — Строгий FP32 недоступен, проверен точный резервный путь. 19 батчей, отправка и ожидание GPU 0.067–0.397 мс.
- `rift_observatory_vulkan` — Проверено 3 276 800 вокселей, 12 объектов, 3 seed и 4 планировки.

### Ошибки CTest на NVIDIA GeForce RTX 4060 Laptop GPU

- `gpu_ridge_height`
  ```text
  mismatch 6 24 29 137 136
  batch 11 rect=193x193 gpu_submit_wait_ms=0.299595
  batch 12 rect=64x16 gpu_submit_wait_ms=0.039709
  batch 13 rect=64x16 gpu_submit_wait_ms=0.038522
  batch 14 rect=64x16 gpu_submit_wait_ms=0.03833
  batch 15 rect=64x16 gpu_submit_wait_ms=0.038345
  batch 16 rect=81x81 gpu_submit_wait_ms=0.097093
  batch 17 rect=81x81 gpu_submit_wait_ms=0.095518
  batch 18 rect=81x81 gpu_submit_wait_ms=0.096057
  batch 19 rect=81x81 gpu_submit_wait_ms=0.095396
  checks=477328 wrong=1 pending_polls=20 hash=593efb3dcf8eb5af
  ```

## Повторная проверка двух CPU-тестов

Штатные цели CMake завершились ошибками линковки методов `Block_Registry`. Повторные запуски использовали объекты CTest с включёнными проверками `assert`.

| Тест | Intel | NVIDIA |
|---|---:|---:|
| `skeleton_wake`, связан с объектами игры | Прошёл | Прошёл |
| `mob_name_tag`, добавлена делегация `get_properties(Block_ID)` существующей заглушке | Прошёл | Прошёл |

## Rust Chunk_Storage (CPU)

`cargo test --release --locked` — 9 прошли, 0 ошибок, 0 пропусков.

- `allocator::tests::free_and_overlap` — ok.
- `allocator::tests::allocation_and_snapshot` — ok.
- `index::tests::commit_header` — ok.
- `index::tests::ranges` — ok.
- `index::entry_tests::versioned_flags_and_geometry` — ok.
- `metadata_tests::common_container_layout` — ok.
- `file::tests::positional_file_lifecycle` — ok.
- `tests::crc_vectors` — ok.
- `tests::codec_boundaries` — ok.

## Стенд планировщика (CPU)

- `tests/benchmark_orgasm.py` — ошибка сборки: повторные объявления `glm::ivec2` и `glm::ivec3`, в тестовой обвязке отсутствует `exact_visual_far`.

## Аппаратный маршрут ORGASM

Seed 31337, новый мир на tmpfs для каждого запуска, автосохранение каждые 5 с.

### Vulkan / Intel(R) Graphics (RPL-P) / compact indirect · 300 блоков/с · 160 с · радиус 16

- Результат — ошибка. Маршрут подтверждён, код завершения игры 0.
- Пройдено 47640.004 блоков за 9582 шагов. Шагов без резидентной опоры 0, укороченных 54, с превышением скорости 0.
- Кадров с проверкой горизонта 32, с проверкой точного окна 28391. Полное покрытие горизонта подтверждено: да.
- Фактическая скорость — 297.657 блоков/с.
- Скорость в симуляции — 298.321 блоков/с.
- Интервал между шагами, p95 — 51.201 мс.
- Интервал между шагами, p99 — 54.902 мс.
- Задержка публикации GPU-меша, p95 — 22.556 мс.
- GPU-батч мешинга, p95 — 1.538 мс.
- Пиковый RSS процесса — 785.290 МиБ.
- Пиковые аллокации Vulkan движка — 335.290 МиБ.
- Пиковое использование heap по оценке драйвера — 349.770 МиБ.

### Vulkan / Intel(R) Graphics (RPL-P) / compact indirect · 500 блоков/с · 160 с · радиус 16

- Результат — ошибка. Маршрут подтверждён, код завершения игры 0.
- Пройдено 47640.365 блоков за 9582 шагов. Шагов без резидентной опоры 0, укороченных 3865, с превышением скорости 0.
- Кадров с проверкой горизонта 47, с проверкой точного окна 27330. Полное покрытие горизонта подтверждено: да.
- Фактическая скорость — 297.737 блоков/с.
- Скорость в симуляции — 298.324 блоков/с.
- Интервал между шагами, p95 — 50.426 мс.
- Интервал между шагами, p99 — 52.544 мс.
- Задержка публикации GPU-меша, p95 — 26.490 мс.
- GPU-батч мешинга, p95 — 1.919 мс.
- Пиковый RSS процесса — 732.590 МиБ.
- Пиковые аллокации Vulkan движка — 450.220 МиБ.
- Пиковое использование heap по оценке драйвера — 464.700 МиБ.

### Vulkan / NVIDIA GeForce RTX 4060 Laptop GPU / compact indirect · 300 блоков/с · 160 с · радиус 16

- Результат — ошибка. Маршрут подтверждён, код завершения игры 0.
- Пройдено 47640.004 блоков за 9582 шагов. Шагов без резидентной опоры 0, укороченных 54, с превышением скорости 0.
- Кадров с проверкой горизонта 32, с проверкой точного окна 129067. Полное покрытие горизонта подтверждено: да.
- Фактическая скорость — 297.686 блоков/с.
- Скорость в симуляции — 298.321 блоков/с.
- Интервал между шагами, p95 — 50.882 мс.
- Интервал между шагами, p99 — 54.304 мс.
- Задержка публикации GPU-меша, p95 — 6.478 мс.
- GPU-батч мешинга, p95 — 0.615 мс.
- Пиковый RSS процесса — 1076.800 МиБ.
- Пиковые аллокации Vulkan движка — 447.270 МиБ.
- Пиковое использование heap по оценке драйвера — 405.940 МиБ.

### Vulkan / NVIDIA GeForce RTX 4060 Laptop GPU / compact indirect · 500 блоков/с · 160 с · радиус 16

- Результат — ошибка. Маршрут подтверждён, код завершения игры 0.
- Пройдено 47640.365 блоков за 9165 шагов. Шагов без резидентной опоры 0, укороченных 3448, с превышением скорости 0.
- Кадров с проверкой горизонта 47, с проверкой точного окна 116200. Полное покрытие горизонта подтверждено: да.
- Фактическая скорость — 292.587 блоков/с.
- Скорость в симуляции — 311.897 блоков/с.
- Интервал между шагами, p95 — 50.395 мс.
- Интервал между шагами, p99 — 51.733 мс.
- Задержка публикации GPU-меша, p95 — 6.805 мс.
- GPU-батч мешинга, p95 — 0.972 мс.
- Пиковый RSS процесса — 1000.190 МиБ.
- Пиковые аллокации Vulkan движка — 400.320 МиБ.
- Пиковое использование heap по оценке драйвера — 361.810 МиБ.

## Генерация чанков: сверка CPU, OpenGL и Vulkan

Сценарий `chunk_speed_parity full`, алгоритм V6.

- CPU — секций 468, вокселей 15 335 424, контрольная сумма `ec6e56869b1a981a`.
- Intel(R) Graphics (RPL-P) · OpenGL — секций 468, вокселей 15 335 424, GPU-диспетчей 27, вокселей классифицировано на GPU 1 525 778, контрольная сумма `ec6e56869b1a981a`. Дамп побайтово совпал с CPU. Время GPU p95 по 27 батчам — 0.024 мс.
- Intel(R) Graphics (RPL-P) · Vulkan — секций 468, вокселей 15 335 424, GPU-диспетчей 27, вокселей классифицировано на GPU 1 525 778, контрольная сумма `ec6e56869b1a981a`. Дамп побайтово совпал с CPU. Время GPU p95 по 27 батчам — 0.621 мс.
- NVIDIA GeForce RTX 4060 Laptop GPU · OpenGL — секций 468, вокселей 15 335 424, GPU-диспетчей 27, вокселей классифицировано на GPU 1 525 778, контрольная сумма `ec6e56869b1a981a`. Дамп побайтово совпал с CPU. Время GPU p95 по 27 батчам — 0.863 мс.
- NVIDIA GeForce RTX 4060 Laptop GPU · Vulkan — секций 468, вокселей 15 335 424, GPU-диспетчей 27, вокселей классифицировано на GPU 1 525 778, контрольная сумма `ec6e56869b1a981a`. Дамп побайтово совпал с CPU. Время GPU p95 по 27 батчам — 0.042 мс.

## Интеграционные сценарии

- `run_gameplay_native_01531.py` · Intel(R) Graphics (RPL-P) — прошло 7.
- `run_gameplay_native_01532.py` · Intel(R) Graphics (RPL-P) — код завершения 1.
  - `ice_mining_native` — `FAIL fixture write`.
  - Повтор с продолжением после ошибки. Прошли 10, завершились ошибкой 1, не запустились 0.
  - `ice_mining_native` · код 1 · `FAIL fixture write`.
- `run_gameplay_native_01533.py` · Intel(R) Graphics (RPL-P) — код завершения 1.
  - `precipitation_climate_native` — `FAIL same climate dousing`.
  - Повтор с продолжением после ошибки. Прошли 9, завершились ошибкой 1, не запустились 0.
  - `snow_precipitation_native` · код 1 · `FAIL cold precipitation ends on actual roof`.
- `run_gameplay_native_01534.py` · Intel(R) Graphics (RPL-P) — прошло 14.
- `run_gameplay_native_01535.py` · Intel(R) Graphics (RPL-P) — код завершения 1.
  - `flower_pot_native` — `FAIL one plant committed`.
  - Повтор с продолжением после ошибки. Прошли 12, завершились ошибкой 1, не запустились 0.
  - `reed_growth_native` · код 1 · `FAIL fixture write`.
- `run_gameplay_native_01536.py` · Intel(R) Graphics (RPL-P) — прошло 11.
- `run_gameplay_native_01531.py` · NVIDIA GeForce RTX 4060 Laptop GPU — прошло 7.
- `run_gameplay_native_01532.py` · NVIDIA GeForce RTX 4060 Laptop GPU — прошло 11.
- `run_gameplay_native_01533.py` · NVIDIA GeForce RTX 4060 Laptop GPU — прошло 10.
- `run_gameplay_native_01534.py` · NVIDIA GeForce RTX 4060 Laptop GPU — прошло 14.
- `run_gameplay_native_01535.py` · NVIDIA GeForce RTX 4060 Laptop GPU — прошло 13.
- `run_gameplay_native_01536.py` · NVIDIA GeForce RTX 4060 Laptop GPU — прошло 11.
