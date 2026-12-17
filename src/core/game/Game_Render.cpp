#include "utils/profiling/Profiler.h"
#include "core/game/Game.h"
#include "world/blocks/Sign_Visual.h"
#include "mobs/Animal_Lead_Mesh.h"

#include "mobs/Effect_Particles.h"
#include "rendering/Torch_Particles.h"
#include "utils/configs/Config_Camera.h"
#include "utils/configs/Config_Capture.h"
#include "utils/configs/Config_Effects.h"
#include "utils/configs/Config_Items.h"
#include "utils/configs/Config_Mobs.h"
#include "utils/configs/Config_Player.h"
#include "utils/configs/Config_Render.h"
#include "utils/configs/Config_Window.h"
#include "utils/configs/Config_World.h"
#include "utils/text/Localization.h"
#include "world/decoration/Armor_Stand_Mesh.h"
#include "world/decoration/Item_Frame_Mesh.h"
#include "world/logic/Copper_Wire_Visual.h"
#include "world/structures/Beacon_Mesh.h"
#include "world/transport/Rail_Cart_Mesh.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <glm/gtc/matrix_transform.hpp>
#include <optional>
#include <string_view>
#include <utility>
#if defined(__linux__)
#include <unistd.h>
#endif

// F3 diagnostics: reading /proc every frame is unnecessary at high FPS.
static float process_rss_mib() {
#if defined(__linux__)
    static auto last_sample = std::chrono::steady_clock::time_point{};
    static float last_mib = -1.0f;
    const auto now = std::chrono::steady_clock::now();
    if (last_sample != std::chrono::steady_clock::time_point{} &&
        now - last_sample < std::chrono::seconds(1)) return last_mib;
    last_sample = now;
    std::ifstream statm("/proc/self/statm");
    unsigned long total_pages = 0, resident_pages = 0;
    if (statm >> total_pages >> resident_pages) {
        const long page_size = sysconf(_SC_PAGESIZE);
        if (page_size > 0) last_mib = static_cast<float>(
            static_cast<double>(resident_pages) * static_cast<double>(page_size) / (1024.0 * 1024.0));
    }
    return last_mib;
#else
    return -1.0f;
#endif
}


bool Game::is_camera_underwater(const glm::vec3& eye) const {
    if (!m_chunk_manager_ptr) return false;
    const Block_Types block = m_chunk_manager_ptr->get_block_world(
        static_cast<int>(std::floor(eye.x)),
        static_cast<int>(std::floor(eye.y)),
        static_cast<int>(std::floor(eye.z))
    );
    return get_block_props(block).state == Block_State::Liquid;
}

void Game::render_gameplay(bool show_gameplay_hud, bool render_panels) {
    OC_ZONE("Game::render_gameplay");
    if (m_window_ptr->get_width() <= 0 || m_window_ptr->get_height() <= 0) {
        return;
    }
    // Do not reconstruct mutable player data from a different world/epoch.
    const auto render_frame = m_render_frame.acquire();
    if (!render_frame) return;
    const auto& frame_view = render_frame->game;
    if (!frame_view) return;
    const auto& player_frame = frame_view->player;
    if(render_panels) {
        const auto& ui=frame_view->ui;
        if((ui && (ui->panel || ui->chat.open)) || (frame_view->minimap && frame_view->minimap->panel)) show_gameplay_hud=false;
    }
    // Если включено сглаживание или зерно, мир рисуется в промежуточный буфер; до хотбара (он — поверх
    // постобработки) буфер сворачивается в кадр.
    const bool vulkan = m_window_ptr->is_vulkan();
    const bool scene_is_post_processed = !vulkan && m_renderer_ptr->begin_scene(m_window_ptr->get_width(),
                                                                     m_window_ptr->get_height());

    const auto& env = frame_view->environment;
    glm::vec3 sky_color = env.sky_color;
    const float vkDaylight=env.daylight;
    if(vulkan && env.overworld)sky_color*=glm::mix(0.37f,1.0f,vkDaylight);
    if (!vulkan) m_renderer_ptr->clear_screen(sky_color.r, sky_color.g, sky_color.b);

    const float aspect_ratio = static_cast<float>(m_window_ptr->get_width()) /
                               static_cast<float>(m_window_ptr->get_height());

    // Only rendering uses the interpolated pose. Input rays, physics and streaming
    // continue to use the real tick state. Mouse orientation remains per-frame.
    // Read one immutable frame handle: all pose fields belong to the same tick.
    // Model loading and graphics-resource shutdown still require owner isolation.
    // One immutable revision for all entity-related frame consumers. It remains
    // valid through this frame even if a newer simulation tick is published.
    const auto& entity_frame = render_frame->entities;
    const auto render_now=Game_Frame_View::Clock::now();
    const float entity_alpha=entity_frame?entity_frame->motion_alpha_at(render_now):1.f;
    const Player_Visual_Pose render_pose=frame_view->visual_pose_at(render_now);
    const glm::vec3 player_model_offset=render_pose.feet-frame_view->vector3(frame_view->visual_feet);
    const glm::vec3 camera_position=render_pose.eye();
    // Orientation and projection belong to the frontend, not the tick. Keep
    // the simulation's retained position, but use the latest mouse/viewport
    // state on every presented frame. Action rays still use tick input.
    const glm::vec3 camera_front=m_camera_ptr->get_front(),
                    camera_up=m_camera_ptr->get_up(), camera_right=m_camera_ptr->get_right();
    const auto view=glm::lookAt(camera_position,camera_position+camera_front,camera_up);
    const auto projection=m_camera_ptr->get_projection_matrix(aspect_ratio);
    // Both backends acquire retained world data; OpenGL receives immutable
    // mesh versions and Vulkan receives coordinate-only membership.
    const auto& world_frame = render_frame->world;
    static const std::vector<Renderable_Chunk> empty_world_residents;
    const auto& renderable = world_frame && world_frame->residents
        ? *world_frame->residents : empty_world_residents;
    // The Vulkan feed and all GPU evict callbacks have a single graphics owner.
    // The world-owner only posts invalidations; no feed mutation occurs inside
    // simulation/unload/reload callbacks. Apply reset before a new-world upload.
    const auto feed_revision=OptiCraft::Vulkan::drainVulkanFeedLifecycle(m_vulkan_feed_lifecycle, m_vulkan_chunk_feed);
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    // Only the graphics owner touches VulkanMinimap and resident stream state.
    if(vulkan && m_vulkan_game_mirror) {
        m_minimap_gpu_tiles.service([this](const Minimap_Gpu_Inbox::Key& key,Minimap_Gpu_Inbox::Cells& cells){
            return key.cave ? m_vulkan_game_mirror->minimapCaveTile(key.dimension,key.x,key.z,key.y,cells)
                            : m_vulkan_game_mirror->minimapTile(key.dimension,key.x,key.z,cells);
        });
    }
#endif
    // Real Game -> Vulkan chunk stream. No duplicate frustum query or CPU meshing.
    if (m_vulkan_chunk_feed.active()) {
        const glm::vec3 stream_eye(frame_view->logical_eye[0], frame_view->logical_eye[1], frame_view->logical_eye[2]);
        m_vulkan_chunk_feed.setPriorityCenter({
            static_cast<int32_t>(std::floor(double(stream_eye.x) / Config::chunk_size)),
            static_cast<int32_t>(std::floor(double(stream_eye.y) / Config::chunk_height)),
            static_cast<int32_t>(std::floor(double(stream_eye.z) / Config::chunk_size))});
        size_t packets=4;
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        if(m_vulkan_game_mirror){
            const auto capacity=m_vulkan_game_mirror->cpuMirrorCapacity();
            m_vulkan_chunk_feed.setTrackedBudget(capacity);
            m_vulkan_chunk_capture.set_capacity(capacity);
            if(m_vulkan_game_mirror->pendingUploads()>=32)packets=0;
        }
#endif
        // The graphics owner never dereferences Chunk or Chunk_Manager here.
        // No prepared frame means no upload; next simulation tick will publish.
        const auto& chunk_source=render_frame->prepared;
        if(chunk_source && world_frame &&
           world_frame->vk_feed_revision==feed_revision &&
           chunk_source->feedRevision==feed_revision &&
           chunk_source->worldGeneration==world_frame->world_generation &&
           chunk_source->chunkSetEpoch==world_frame->chunk_set_epoch &&
           chunk_source->worldGeneration==m_vulkan_feed_lifecycle.generation())
            m_vulkan_chunk_feed.acceptPreparedFrame(*chunk_source,env.dimension_id,packets);
    }
    const auto heldBlock=static_cast<Block_Types>(player_frame.selected_block);
    const auto emission=Block_Registry::get_instance().get_properties(heldBlock).light_emission;
    std::array<float,4> heldLight{1.f,0.74f,0.43f,float(std::clamp(emission,0,15))};
    if(heldBlock==Block_Types::Sun_Stone)heldLight={1.f,0.91f,0.70f,heldLight[3]};
    const glm::vec4 objectHeldLight{heldLight[0],heldLight[1],heldLight[2],heldLight[3]};
    // Publish daylight and night vision once; both backends apply the same
    // sky scaling while the block channel stays independent of time.
    const float worldLightAmbient=terrain_ambient(
        env.ambient*(env.overworld?glm::mix(0.32f,1.0f,env.daylight):1.0f),player_frame.night_vision_floor);
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if (m_vulkan_game_mirror) {
        m_vulkan_game_mirror->setWorld(projection * view,sky_color,camera_position,
            worldLightAmbient,
            Visual_Render_Distance::fog_end(env.visual_distance,frame_view->far_clip),
            env.overworld?env.sun_direction:glm::vec3(0.0f),heldLight);
        // Point lights are captured by the world owner, not probed from the
        // Chunk_Manager while Vulkan prepares a frame.
        static const std::vector<Chunk_Manager::Visual_Block_Light> empty_world_lights;
        const auto& nearby = world_frame ? world_frame->local_lights : empty_world_lights;
        std::array<OptiCraft::Vulkan::ScenePointLight,16> localLights{};
        const size_t lightCount=std::min(nearby.size(), localLights.size());
        for(size_t i=0;i<lightCount;++i){
            localLights[i].centerRadius=nearby[i].center_radius;
            localLights[i].colorIntensity=nearby[i].color_intensity;
        }
        m_vulkan_game_mirror->setSceneLights({localLights.data(),lightCount});
        constexpr float strengths[Config::vignette_level_count]={0.0f,0.17f,0.34f,0.55f};
        m_vulkan_game_mirror->setPostSettings(m_options.aa_mode,m_options.film_grain*Config::film_grain_max_amplitude);
        m_vulkan_game_mirror->setVignetteStrength(strengths[std::clamp(m_options.vignette_level,0,Config::vignette_level_count-1)]);
        if(env.overworld){
            m_vulkan_game_mirror->setSkyBodies(projection*view,camera_position,
                camera_right,camera_up,
                env.sun_direction,env.moon_direction,
                env.sun_darkness,env.moon_darkness,
                env.moon_illumination,
                float(frame_view->simulation_tick)*0.05f,
                env.daylight,
                env.cloudiness);
        }
        // Liquids animate even where there are no sun or moon draw calls.
        m_vulkan_game_mirror->setSceneTime(float(frame_view->simulation_tick)*.05f);
        m_vulkan_game_mirror->setFloraDistance(uint32_t(m_options.flora_distance));
        m_vulkan_game_mirror->setChunkFade(m_options.chunk_fade_seconds);
    }
#endif
    m_dropped_items_mesh.clear();
    // The copper overlay is a simulation-owned tick snapshot. No live
    // Logic_Manager or Chunk_Manager access is allowed during rendering.
    const uint64_t copper_tick=entity_frame?entity_frame->simulation_tick:0;
    const uint64_t copper_generation=entity_frame?entity_frame->world_generation:0;
    if(!m_copper_visual_tick || *m_copper_visual_tick!=copper_tick ||
       m_copper_visual_generation!=copper_generation) {
        m_copper_visual_tick=copper_tick;
        m_copper_visual_generation=copper_generation;
        m_copper_wire_visual.clear();
        if(entity_frame) {
            for(const auto& wire:entity_frame->copper_wires)
                Copper_Wire_Visual::append(m_copper_wire_visual,
                    glm::ivec3(wire.cell[0],wire.cell[1],wire.cell[2]),
                    wire.shape_meta,wire.signal);
        }
    }
    m_dropped_items_mesh.insert(m_dropped_items_mesh.end(),m_copper_wire_visual.begin(),m_copper_wire_visual.end());
    for(const auto& board:frame_view->sign_text)Sign_Text::append_ink(m_dropped_items_mesh,board,camera_position);
    for(const auto& line:frame_view->leads)Animal_Lead::append(m_dropped_items_mesh,line);
    for(const auto& cart:frame_view->rail_carts)Rail_Cart_Mesh::append(m_dropped_items_mesh,cart,entity_alpha);
    for(const auto& boat:frame_view->row_boats)Rail_Cart_Mesh::append(m_dropped_items_mesh,boat,entity_alpha,true);
    for(const auto& stand:frame_view->armor_stands)Armor_Stand_Mesh::append(m_dropped_items_mesh,stand);
    for(const auto& frame:frame_view->item_frames)Item_Frame_Mesh::append(m_dropped_items_mesh,frame);
    for(const auto& beacon:frame_view->active_beacons)Beacon_Mesh::append(m_dropped_items_mesh,beacon);
    const float particle_seconds=(float(frame_view->simulation_tick%120000u)+entity_alpha)*.05f;
    for(const auto& torch:frame_view->torch_flames)
        Torch_Particles::append(m_dropped_items_mesh,torch,camera_right,camera_up,particle_seconds);
    Effect_Particles effect_particles(m_dropped_items_mesh,view,float(frame_view->simulation_tick%120000u)*.05f);
    if (!vulkan) {

    if (!env.nether && !env.end) {
        m_renderer_ptr->draw_sky(
            camera_position,
            camera_right,
            camera_up,
            view,
            projection,
            env.sun_direction,
            env.moon_direction,
            env.moon_illumination,
            env.sun_darkness,
            env.moon_darkness,
            float(frame_view->simulation_tick) * 0.05f,
            env.daylight,
            env.cloudiness
        );
    }

    // Мобы рисуются между непрозрачным миром и водой (см. before_liquid в Renderer::render_chunks),
    // чтобы вода закрывала их, когда они под поверхностью.
    const auto draw_mobs = [this, &view, &projection,&effect_particles,&player_frame,&env,&entity_frame,&frame_view,&player_model_offset,&camera_position,&objectHeldLight,worldLightAmbient,entity_alpha]() {
        if (Shader* mob_shader = m_renderer_ptr->get_mob_shader()) {
            if(entity_frame) {
                for(const auto& draw:entity_frame->gl_mob_draws) {
                    Mob::render_gl_draw(draw,*mob_shader,view,projection,worldLightAmbient,nullptr,entity_alpha,camera_position,objectHeldLight);
                }
                for(const auto& emitter:entity_frame->mob_effects)
                    effect_particles.append(emitter.effects,emitter.feet,emitter.height,emitter.radius,emitter.cloud);
            }
            // Тело игрока: видно при взгляде вниз (голова скрыта, см. Player_Model).
            if (player_frame.show_body() && frame_view->player_model) {
                const auto transform=glm::translate(glm::mat4(1.f),player_model_offset)*frame_view->player_model->world.transform;
                Mob::render_gl_draw(frame_view->player_model->world,*mob_shader,view,projection,worldLightAmbient,&transform,1.f,camera_position,objectHeldLight);
            }
        }
    };
    glm::vec4 solar_light(0.f);
    if (world_frame && !world_frame->local_lights.empty()) {
        const auto& light = world_frame->local_lights.front();
        if (light.color_intensity[3] < 0.f)
            solar_light = {light.center_radius[0], light.center_radius[1], light.center_radius[2],
                          -light.color_intensity[3]};
    }
    m_renderer_ptr->render_chunks(renderable, world_frame ? world_frame->gl_cache_revision : 0, view, projection,
                                  worldLightAmbient, player_frame.spectator, draw_mobs,
                                  camera_position, sky_color,
                                  env.overworld?env.sun_direction:glm::vec3(0), true, solar_light);

    // Выпавшие предметы: одна динамическая геометрия на все, тем же атласом, что и блоки.
    if (entity_frame)
        Dropped_Item_Manager::build_visual_mesh(m_dropped_items_mesh, entity_frame->dropped_items,entity_alpha);
    m_renderer_ptr->render_dropped_items(m_dropped_items_mesh,view,projection,
                    worldLightAmbient,camera_position,objectHeldLight);

    } // legacy GL world, entities and dropped-item passes
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if (vulkan&&m_vulkan_game_mirror) {
        // Vulkan reads only completed immutable mob/village poses. The frame
        // collector is simulation-owned; no Mob, Village or Chunk is visited here.
        if(entity_frame) {
            for(const auto& source:entity_frame->mob_draws) {
                auto draw=source;  // retained immutable source survives future publications
                Mob::interpolate_vulkan_draw(draw,entity_alpha);
                draw.pose.options[2]=env.ambient; // current render lighting
                m_vulkan_game_mirror->submitEntity(std::move(draw));
            }
            for(const auto& emitter:entity_frame->mob_effects)
                effect_particles.append(emitter.effects,emitter.feet,emitter.height,emitter.radius,emitter.cloud);
        }
        if(player_frame.show_body() && frame_view->player_model && frame_view->player_model->vulkan_world.asset) {
            auto draw=frame_view->player_model->vulkan_world;
            // Column-major affine transform, matching the GL world translation.
            draw.pose.model[12]+=player_model_offset.x;
            draw.pose.model[13]+=player_model_offset.y;
            draw.pose.model[14]+=player_model_offset.z;
            draw.pose.options[2]=env.ambient;
            m_vulkan_game_mirror->submitEntity(std::move(draw));
        }
        if (entity_frame)
            Dropped_Item_Manager::build_visual_mesh(m_dropped_items_mesh,entity_frame->dropped_items,entity_alpha);
        m_vulkan_game_mirror->submitItems(m_dropped_items_mesh);
    }
#endif

    // Подводный фильтр рисуется ДО виньетки, чтобы затемнение краёв ложилось
    // поверх синевы, а не наоборот.
    if (entity_frame && entity_frame->camera_underwater) {
        m_hud_ptr->draw_underwater_overlay(m_window_ptr->get_width(), m_window_ptr->get_height());
    }

    m_hud_ptr->draw_vignette(m_window_ptr->get_width(), m_window_ptr->get_height());
    if(show_gameplay_hud&&player_frame.alive&&!player_frame.spectator&&player_frame.pumpkin_mask)
        m_hud_ptr->draw_pumpkin_mask(m_window_ptr->get_width(),m_window_ptr->get_height());

    if (show_gameplay_hud && frame_view->target.hit.hit) {
        const auto& hit = frame_view->target.hit;
        if (hit.has_box && get_block_props(hit.block_type).shape==Block_Shape::Door) {
            m_hud_ptr->draw_door_highlight({hit.block_x,hit.block_y,hit.block_z},
                                          hit.door_meta(),hit.door_joined(),view,projection);
        } else if (hit.has_box) {
            m_hud_ptr->draw_box_highlight(hit.box_lo, hit.box_hi, view, projection);
        } else {
            m_hud_ptr->draw_block_highlight(
                glm::ivec3(hit.block_x, hit.block_y, hit.block_z),
                view,
                projection
            );
        }
    }

    if (scene_is_post_processed) m_renderer_ptr->end_scene_and_post();

    if(Player_Model::enabled&&show_gameplay_hud&&player_frame.alive&&!player_frame.spectator&&(player_frame.bow_charge>0.f||player_frame.drink_progress>0.f)){
        const auto item=static_cast<Block_Types>(player_frame.selected_block);
        if(item==static_cast<Block_Types>(player_frame.use_item)&&player_frame.selected_index==player_frame.use_slot)
            m_hud_ptr->draw_item_use(m_window_ptr->get_width(),m_window_ptr->get_height(),m_renderer_ptr->get_texture_atlas(),get_block_props(item).uv_icon,player_frame.bow_charge>0.f,player_frame.bow_charge>0.f?player_frame.bow_charge:player_frame.drink_progress);
    }
    if(show_gameplay_hud&&player_frame.alive&&!player_frame.spectator&&frame_view->guard_progress>0.f)
        m_hud_ptr->draw_raised_shield(m_window_ptr->get_width(),m_window_ptr->get_height(),
            m_renderer_ptr->get_texture_atlas(),get_block_props(Block_Types::Banded_Shield).uv_icon,
            frame_view->guard_offhand,frame_view->guard_progress);
    // Хотбар всегда на экране во время игры (как в Minecraft — виден и на паузе/инвентаре),
    // а не только когда show_gameplay_hud (это относится к прицелу/подсветке блока).
    {
        m_hud_ptr->draw_hotbar(
            m_window_ptr->get_width(),
            m_window_ptr->get_height(),
            m_renderer_ptr->get_texture_atlas(),
            frame_view->hotbar,
            player_frame.selected_index,
            player_frame.survival,
            frame_view->offhand,frame_view->guard_progress
        );
    }

    const auto& minimap=frame_view->minimap;
    if(minimap && minimap->panel) {
        const int w=m_window_ptr->get_width(),h=m_window_ptr->get_height();
        m_hud_ptr->draw_minimap_panel(w,h,*minimap->panel);
        if(render_panels){
            m_frame_input_targets.draft().minimap=std::shared_ptr<const Minimap_Panel_Input::Display>(minimap,&*minimap->panel);
            m_frame_input_targets.draft().minimap_generation=frame_view->minimap_panel_generation;
            m_frame_input_targets.draft().minimap_width=w;m_frame_input_targets.draft().minimap_height=h;
        }
    }
    if (show_gameplay_hud) {
        if(minimap && minimap->map) {
            if(!minimap->labels.empty()) m_hud_ptr->draw_waypoint_labels(m_window_ptr->get_width(),m_window_ptr->get_height(),projection*view,render_pose.feet,minimap->labels);
            m_hud_ptr->draw_minimap(m_window_ptr->get_width(),m_window_ptr->get_height(),*minimap->map);
        }
        if(entity_frame && entity_frame->mob_name_label && frame_view->player.alive){
            const auto& label=*entity_frame->mob_name_label;
            m_hud_ptr->draw_mob_name(m_window_ptr->get_width(),m_window_ptr->get_height(),projection*view,label.anchor,label.text);
        }
        const size_t boss_count = entity_frame ? entity_frame->boss_bars.size() : 0;
        for (size_t i=0; i<boss_count; ++i) {
            const auto& bar=entity_frame->boss_bars[i];
            m_hud_ptr->draw_boss_bar(m_window_ptr->get_width(),m_window_ptr->get_height(),
                                     bar.name,bar.health,bar.max_health,bar.state,static_cast<int>(i));
        }
        if(frame_view->guard_progress>0.f)
            m_hud_ptr->draw_action_progress(m_window_ptr->get_width(),m_window_ptr->get_height(),frame_view->guard_progress,
                glm::vec4(.56f,.81f,.94f,1.f));
        if(frame_view->fishing&& !frame_view->crypt_menu && frame_view->player.alive)
            m_hud_ptr->draw_fishing(m_window_ptr->get_width(),m_window_ptr->get_height(),projection*view,
                frame_view->fishing->bobber,frame_view->fishing->bite_fraction,frame_view->fishing->offhand);
        if(frame_view->crypt_tracker && !(frame_view->ui&&frame_view->ui->debug))
            m_hud_ptr->draw_crypt_tracker(m_window_ptr->get_width(),m_window_ptr->get_height(),*frame_view->crypt_tracker);
        m_hud_ptr->draw_crosshair(m_window_ptr->get_width(), m_window_ptr->get_height(),
                                  frame_view->target.hit.hit);
        m_hud_ptr->draw_effect_status(m_window_ptr->get_width(),m_window_ptr->get_height(),player_frame.effects());
        if(frame_view->target.copper_signal.has_value())
            m_hud_ptr->draw_copper_signal(m_window_ptr->get_width(),m_window_ptr->get_height(),frame_view->target.copper_signal);
        if(player_frame.bow_charge>0.f||player_frame.drink_progress>0.f)m_hud_ptr->draw_action_progress(m_window_ptr->get_width(),m_window_ptr->get_height(),player_frame.bow_charge>0.f?player_frame.bow_charge:player_frame.drink_progress,glm::vec4(.35f,.75f,.95f,1.f));
        // Сердца и ножки — только в Survival (в Creative игрок неуязвим и не голодает).
        if (player_frame.survival) {
            m_hud_ptr->draw_experience(m_window_ptr->get_width(),m_window_ptr->get_height(),
                player_frame.xp_level,player_frame.xp_progress);
            m_hud_ptr->draw_player_status(
                m_window_ptr->get_width(),
                m_window_ptr->get_height(),
                player_frame.health,
                player_frame.max_health,
                player_frame.absorption,
                player_frame.food,
                player_frame.max_food,
                player_frame.air,
                player_frame.max_air
            );
            // Полоска под прицелом: прогресс ломания блока (жёлтая) или поедания (зелёная).
            const float eat_progress = frame_view->target.eat_progress;
            const float break_progress = frame_view->target.break_progress;
            if (eat_progress > 0.0f) {
                m_hud_ptr->draw_action_progress(m_window_ptr->get_width(), m_window_ptr->get_height(),
                                                eat_progress, glm::vec4(0.45f, 0.85f, 0.3f, 0.95f));
            } else if (break_progress > 0.0f) {
                m_hud_ptr->draw_action_progress(m_window_ptr->get_width(), m_window_ptr->get_height(),
                                                break_progress, glm::vec4(1.0f, 0.85f, 0.2f, 0.95f));
            }
        }
    }

    // Чат рисуется поверх хотбара/полосок; лог виден и на паузе (сообщения не пропадают
    // молча), а строка ввода — только пока чат открыт.
    if(frame_view->ui) {
        const auto& chat=frame_view->ui->chat;
        m_hud_ptr->draw_chat_overlay(m_window_ptr->get_width(),m_window_ptr->get_height(),chat.lines,chat.input,chat.open,
            std::fmod(static_cast<float>(glfwGetTime()),1.0f)<0.5f,
            show_gameplay_hud&&player_frame.survival&&player_frame.absorption>0);
    }
    if (frame_view->ui && frame_view->ui->debug) {
        Hud_Debug_Stats stats=*frame_view->ui->debug;
        stats.fps = m_frame_clock.stats().fps;
        stats.frame_time_ms = m_frame_clock.stats().raw_ms;
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        if(is_vulkan_renderer() && m_vulkan_game_mirror){
            stats.vulkan_gpu_world=true;
            stats.frame_time_ms=m_frame_clock.stats().fps>0.0f?1000.0f/m_frame_clock.stats().fps:0.0f;
            stats.gpu_mesh_pending=m_vulkan_game_mirror->pendingMeshes();
            stats.cpu_render_radius=env.cpu_radius;
            stats.visual_render_radius=env.visual_distance;
        }
#endif
        stats.process_rss_mib = process_rss_mib();
        stats.chunks_rendered = m_renderer_ptr->get_last_rendered_chunk_count();
        stats.triangles_rendered = m_renderer_ptr->get_last_rendered_triangle_count();
        stats.sections_rendered = m_renderer_ptr->get_last_rendered_section_count();
        stats.sections_culled = m_renderer_ptr->get_last_culled_section_count();
        stats.sections_occluded = m_renderer_ptr->get_last_occluded_section_count();
        if (stats.extended) {
            stats.frame_min_ms = m_frame_clock.stats().min_ms;
            stats.frame_avg_ms = m_frame_clock.stats().avg_ms;
            stats.frame_max_ms = m_frame_clock.stats().max_ms;
            stats.update_cpu_ms = m_frame_clock.stats().update_ms;
            stats.render_cpu_ms = m_frame_clock.stats().render_ms;
            stats.render_gpu_ms = m_renderer_ptr->get_last_gpu_frame_ms();
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
            if(stats.vulkan_gpu_world && m_vulkan_game_mirror)
                stats.render_gpu_ms=static_cast<float>(m_vulkan_game_mirror->gpuTimes()[0]);
#endif
        }

        m_hud_ptr->draw_debug_overlay(m_window_ptr->get_width(), m_window_ptr->get_height(), stats);
    }

    if(render_panels && frame_view->crypt_menu) {
        const auto size=get_window_size();
        m_hud_ptr->draw_crypt_menu(size.x,size.y,*frame_view->crypt_menu,get_cursor_position(),m_renderer_ptr->get_texture_atlas());
        auto& target=m_frame_input_targets.draft();
        target.expedition=frame_view->crypt_menu;
        target.expedition_generation=frame_view->crypt_menu_generation;
        target.expedition_width=size.x;target.expedition_height=size.y;
    }

    static int frame_counter = 0;
    if (++frame_counter % 60 == 0) {
        log_stats(frame_view->logical_feet,frame_view->chunks_loaded);
    }
    if(render_panels && frame_view->ui && frame_view->ui->panel) {
        if(frame_view->ui->panel->kind==Game_Panel_Frame::Kind::Inventory) draw_inventory_overlay(*frame_view);
        else draw_container_overlay(*frame_view);
    }
    m_hud_ptr->draw_solar_afterimage(m_window_ptr->get_width(), m_window_ptr->get_height(),
                                    env.solar_afterimage);
}

// ============================================================================
//  Изометрический снимок мира (F7)
// ============================================================================
bool Game::start_iso_capture() {
    if (m_window_ptr && m_window_ptr->is_vulkan()) return false; // capture pipeline is GL-only
    if (!park_for_frontend_overlay()) return false;
    if (!m_chunk_manager_ptr || !m_player_ptr || !m_renderer_ptr) return false;
    if (m_iso_capture_ptr) {
        // Предыдущий PNG ещё пишется в фоне — второй снимок параллельно не начинаем.
        if (!m_iso_capture_ptr->is_finished()) {
            push_chat_message(tr("iso.busy"), true);
            return false;
        }
        poll_iso_capture_result();
    }

    int radius = Config::iso_capture_radius_chunks;
    // Отладочный хук: OPTICRAFT_ISO_RADIUS=N — меньший радиус для быстрых проверок.
    if (const char* override_radius = std::getenv("OPTICRAFT_ISO_RADIUS")) {
        const int value = std::atoi(override_radius);
        if (value > 0) radius = value;
    }

    m_iso_capture_ptr = std::make_unique<Isometric_Capture>(*m_chunk_manager_ptr, *m_renderer_ptr);
    if (!m_iso_capture_ptr->start(m_player_ptr->get_position(), radius,
                                  m_day_night_cycle.get_sky_color(),
                                  m_day_night_cycle.get_ambient_intensity())) {
        m_iso_capture_ptr.reset();
        return false;
    }
    return true;
}

void Game::update_iso_capture() {
    if (m_iso_capture_ptr) m_iso_capture_ptr->update();
}

void Game::cancel_iso_capture() {
    if (m_iso_capture_ptr) m_iso_capture_ptr->cancel();
}

void Game::render_iso_capture_overlay() {
    if (!m_iso_capture_ptr) {
        clear_menu_frame();
        return;
    }
    const Isometric_Capture& capture = *m_iso_capture_ptr;
    std::string status;
    switch (capture.get_stage()) {
        case Isometric_Capture::Stage::Planning:   status = tr("iso.stage.planning"); break;
        case Isometric_Capture::Stage::Generating:
            status = tr("iso.stage.generating",
                        {std::to_string(capture.get_chunks_loaded()), std::to_string(capture.get_chunks_total())});
            break;
        case Isometric_Capture::Stage::Lighting:   status = tr("iso.stage.lighting"); break;
        case Isometric_Capture::Stage::Meshing:    status = tr("iso.stage.meshing"); break;
        case Isometric_Capture::Stage::Rendering:
            status = tr("iso.stage.rendering",
                        {std::to_string(capture.get_tiles_done()), std::to_string(capture.get_tiles_total())});
            break;
        case Isometric_Capture::Stage::Saving:
        case Isometric_Capture::Stage::Finished:   status = tr("iso.stage.saving"); break;
    }
    render_loading_screen(tr("iso.title"), status, capture.get_progress());
}

void Game::poll_iso_capture_result() {
    if (!m_iso_capture_ptr || !m_iso_capture_ptr->is_finished()) return;
    if (m_iso_capture_ptr->has_succeeded()) {
        push_chat_message(tr("iso.saved", {m_iso_capture_ptr->get_output_path()}));
    } else if (!m_iso_capture_ptr->was_cancelled()) {
        const std::string& error = m_iso_capture_ptr->get_error();
        push_chat_message(tr("iso.failed", {error.empty() ? m_iso_capture_ptr->get_output_path() : error}), true);
    }
    m_iso_capture_ptr.reset();
    // Отладочный хук (см. State_Playing::update): после автотеста снимка выходим из игры.
    if (std::getenv("OPTICRAFT_ISO_AUTOTEST")) request_exit();
}
