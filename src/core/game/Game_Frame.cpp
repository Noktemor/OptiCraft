#include "utils/profiling/Profiler.h"
#include "core/game/Game.h"

#include "core/game/Hud_Item_Slot.h"
#include "entities/effects/Status_Effects.h"
#include "entities/player/Milk_Use.h"
#include "rendering/Frustum.h"
#include "physics/Liquid_Physics.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "rendering/Leather_Visual.h"
#include "world/navigation/Wayfarer_Compass.h"
#include "world/navigation/Solar_Clock.h"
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
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <glm/gtc/matrix_transform.hpp>
#include <iterator>
#include <optional>
#include <string_view>
#include <utility>

// Строка для F3: "Effects: Regeneration 1 (7s), Speed 2 (21s)". Пусто, если эффектов нет.
static std::string describe_effects(std::span<const Effect_Slot> effects) {
    if (effects.empty()) return {};
    std::string out = "Effects:";
    bool first = true;
    for (const Effect_Slot& slot : effects) {
        out += first ? " " : ", ";
        first = false;
        out += effect_name(slot.effect);
        out += " " + std::to_string(slot.amplifier + 1);
        out += slot.remaining<0.f?" (equipped)":" ("+std::to_string(static_cast<int>(std::ceil(slot.remaining)))+"s)";
    }
    return out;
}

Player_Visual_Pose Game::current_player_pose() const {
    return {m_player_ptr->get_position(), m_player_ptr->get_eye_height()};
}

Player_Visual_Pose Game::visual_player_pose() const {
    return m_previous_player_pose.interpolate(current_player_pose(), m_tick.alpha());
}

void Game::publish_world_frame(const Gameplay_Step_View& view) {
    if (!m_chunk_manager_ptr || !m_player_ptr) return;
    const uint64_t epoch = m_chunk_manager_ptr->vulkan_resident_epoch();
    const uint64_t tick = m_tick.total_ticks();
    const auto add_solar_light = [this](auto& lights, glm::vec3 eye) {
        if (const auto light = m_mobs.nearest_solar_death_light(eye)) {
            if (lights.size() >= 16) lights.pop_back();
            // Отрицательная интенсивность маркирует единственный временный
            // источник, который не зависит от запечённого света блоков.
            lights.insert(lights.begin(), Chunk_Manager::Visual_Block_Light{{light->center.x, light->center.y, light->center.z, light->radius},
                                           {1.f, .85f, .48f, -light->intensity}});
        }
    };
    if (!view.vulkan) {
        // Capture immutable resident meshes, including those behind the last
        // simulation view. The old frustum is only a streaming/LOD priority hint;
        // the graphics owner can turn the camera without waiting for another tick.
        const auto frame = m_frame_view.acquire();
        if (!frame || view.width <= 0 || view.height <= 0) return;
        const auto eye = Player_Visual_Pose{frame->vector3(frame->visual_feet),frame->visual_eye_height}.eye();
        const float aspect = float(view.width) / float(view.height);
        const Frustum frustum(frame->projection_matrix(aspect) * frame->view_matrix(eye));
        auto residents = std::make_shared<const std::vector<Renderable_Chunk>>(
            m_chunk_manager_ptr->get_renderable_chunks(&frustum, &eye, m_options.flora_distance, frame->player.spectator, true));
        std::vector<Chunk_Manager::Visual_Block_Light> lights;
        add_solar_light(lights, eye);
        m_world_frame.publish(tick, epoch, std::move(residents), std::move(lights),
                              m_renderer_ptr->chunk_cache_revision(),0,m_world_session.generation());
        return;
    }
    const auto feed_revision=m_vulkan_feed_lifecycle.revision();
    const auto previous_world_frame=m_world_frame.acquire();
    // Render may run at thousands of FPS: the light probe is tick-driven,
    // except when a chunk arrives while the simulation is paused.
    if (m_world_frame_last_tick == tick && m_world_resident_epoch == epoch &&
        previous_world_frame && previous_world_frame->vk_feed_revision == feed_revision &&
        m_world_resident_shared &&
        !m_vulkan_chunk_capture.needs_refresh(Chunk::dirty_event_count(),Chunk::interactive_event_count())) return;
    if (epoch != m_world_resident_epoch || !m_world_resident_shared) {
        const auto& source = m_chunk_manager_ptr->get_vulkan_resident_chunks();
        auto values = std::make_shared<std::vector<Renderable_Chunk>>();
        values->reserve(source.size());
        for (const auto& chunk : source) {
            auto value = chunk;
            // Vulkan membership does not need the OpenGL payload.
            value.meshes = nullptr;
            values->push_back(value);
        }
        m_world_resident_shared = std::move(values);
        m_world_resident_epoch = epoch;
    }
    // The light probe uses the logical eye of the same world update. The render
    // may display this for multiple frames without reading Chunk_Manager.
    auto lights = m_chunk_manager_ptr->collect_visual_block_lights(
        current_player_pose().eye(), 16);
    add_solar_light(lights, current_player_pose().eye());
    m_world_frame.publish(tick, epoch, m_world_resident_shared, std::move(lights), 0, feed_revision,m_world_session.generation());
    m_world_frame_last_tick = tick;
    publish_vulkan_chunk_sources(epoch,tick,feed_revision);
}

void Game::publish_vulkan_chunk_sources(uint64_t chunk_epoch,uint64_t tick,uint64_t feed_revision) {
    if (!m_world_resident_shared || !m_chunk_manager_ptr || !m_world_generator) return;
    const int32_t dimension=static_cast<int32_t>(m_world_generator->get_dimension_id());
    m_vulkan_chunk_capture.publish(*m_chunk_manager_ptr,*m_world_resident_shared,current_player_pose().eye(),
        {dimension,m_world_session.generation(),chunk_epoch,tick,feed_revision,std::getenv("OPTICRAFT_FRAME_CSV")!=nullptr});
}

void Game::publish_frame_view() {
    if (!m_camera_ptr || !m_window_ptr) { m_render_frame.invalidate(); m_frame_view.invalidate(); return; }
    const auto view=Gameplay_Step_View::capture(*m_camera_ptr,*m_window_ptr);
    publish_frame_view(view);
    commit_render_frame(view.vulkan);
}

void Game::publish_frame_view(const Gameplay_Step_View& view,
                              std::optional<Game_Frame_View::Clock::time_point> step_time) {
    if (!m_player_ptr || !m_inventory_ptr) { m_frontend_panels.publish({}); m_frame_view.invalidate(); return; }
    validate_world_container();
    const auto visual = visual_player_pose();
    const auto logical_pose = current_player_pose();
    const auto logical = logical_pose.eye();
    const auto front = Game_Frame_View::vector3(view.look.front);
    Game_Frame_View frame;
    capture_chest_lids(frame);
    frame.visual_feet = {visual.feet.x, visual.feet.y, visual.feet.z};
    frame.visual_eye_height = visual.eye_height;
    frame.logical_eye_height = logical_pose.eye_height;
    // Tie the sampled tick phase to the start of the owner step, not the end
    // of potentially expensive snapshot preparation. Lifecycle/paused frames
    // intentionally have no running interpolation clock.
    if (step_time && m_tick.speed() > 0.0f) {
        frame.visual_sample_time = *step_time;
        frame.visual_remaining_seconds = (1.0 - m_tick.alpha()) * Tick::STEP / m_tick.speed();
    }
    frame.logical_eye = {logical.x, logical.y, logical.z};
    frame.logical_feet = {logical_pose.feet.x, logical_pose.feet.y, logical_pose.feet.z};
    auto& status = frame.player;
    status.alive = m_player_ptr->is_alive();
    const auto& effects = m_player_ptr->effects();
    status.invisible = effects.has(Status_Effect::Invisibility);
    status.flying = m_player_ptr->is_flying();
    status.gliding = m_player_ptr->is_gliding();
    status.survival = m_game_mode == Game_Mode::Survival;
    status.spectator = m_spectator;
    status.health = m_player_ptr->get_health();
    status.max_health = m_player_ptr->get_max_health();
    status.absorption = m_player_ptr->absorption_health();
    status.burn_ticks = status.alive&&status.survival&&!status.spectator?m_player_burn.remaining():0;
    status.pumpkin_mask=m_inventory_ptr->get_armor_slot(0).type==Block_Types::Carved_Pumpkin;
    status.food = m_player_ptr->get_food_level();
    status.max_food = m_player_ptr->get_max_food();
    status.air = m_player_ptr->get_air();
    status.max_air = m_player_ptr->get_max_air();
    status.night_vision_floor = effects.night_vision_floor();
    status.capture_effects(effects.slots(),status.alive&&m_player_ptr->wears_thorn_crown(),
                           status.alive&&m_player_ptr->wears_sun_halo());
    status.xp_level = m_inventory_ptr->xp_level();
    status.xp_progress = m_inventory_ptr->xp_progress();
    status.horse_jump_charge=m_mobs.horse_jump_charge();
    status.selected_block = static_cast<std::uint16_t>(m_inventory_ptr->get_selected_block());
    status.selected_index = m_inventory_ptr->get_selected_index();
    const auto action_pose = m_player_actions.capture_pose();
    status.use_slot = action_pose.use_slot;
    status.use_item = static_cast<std::uint16_t>(action_pose.use_item);
    status.bow_charge = action_pose.bow_charge;
    status.drink_progress = action_pose.drink_fraction;
    frame.front = view.look.front;
    frame.up = view.look.up;
    frame.right = view.look.right;
    frame.fov = view.fov;
    frame.near_clip = view.near_clip;
    frame.far_clip = view.far_clip;
    static_assert(Inventory::k_hotbar_size == std::tuple_size_v<decltype(frame.hotbar)>);
    frame.minimap_allowed = m_minimap.required_item < 0;
    // Use one world-time sample for the HUD and all wall clocks in this snapshot.
    std::optional<glm::vec4> clock_uv;
    const auto solar_clock_uv = [&]() -> glm::vec4 {
        if (!clock_uv) {
            clock_uv = get_block_props(Block_Types::Solar_Clock).uv_icon;
            const auto* dimension = m_world_generator ? &m_world_generator->get_dimension() : nullptr;
            const bool solar = dimension && dimension->has_sky_light && dimension->time_mode == Time_Mode::Cycle;
            const auto* atlas = Atlas_Registry::get_instance().get_atlas("blocks_main");
            const auto* sprite = Solar_Clock::atlas_frames[Solar_Clock::frame(solar, m_day_night_cycle.get_normalized_time())];
            if (atlas && atlas->has_sprite(sprite)) clock_uv = atlas->get_uv_coords(sprite);
        }
        return *clock_uv;
    };
    const auto update_clock = [&](Hud_Inventory_Slot& slot) {
        if (slot.solar_clock) slot.icon_uv = solar_clock_uv();
    };
    // Both carried and mounted compasses use the dimension landing point,
    // never a personal bed. Each atlas frame is resolved at most once.
    const auto dim=m_world_generator?m_world_generator->get_dimension_id():Dimension_Id::Void_Test;
    const bool compass_surface=dim==Dimension_Id::Overworld||dim==Dimension_Id::Flat_Test||
        dim==Dimension_Id::Superflat||dim==Dimension_Id::Single_Biome||dim==Dimension_Id::Single_Islands;
    std::array<std::optional<glm::vec4>,Wayfarer_Compass::frame_count+1> compass_uvs{};
    const auto compass_uv=[&](int needle)->glm::vec4 {
        auto& uv=compass_uvs[needle];
        if(!uv){
            uv=get_block_props(Block_Types::Wayfarer_Compass).uv_icon;
            const auto* atlas=Atlas_Registry::get_instance().get_atlas("blocks_main");
            const auto* sprite=Wayfarer_Compass::atlas_frames[needle];
            if(atlas&&atlas->has_sprite(sprite))uv=atlas->get_uv_coords(sprite);
        }
        return *uv;
    };
    const auto update_compass=[&](Hud_Inventory_Slot& slot){
        if(!slot.wayfarer_compass) return;
        const auto right=Game_Frame_View::vector3(view.look.right);
        const int needle=Wayfarer_Compass::frame(compass_surface,double(m_spawn_position.x)-visual.feet.x,
            double(m_spawn_position.z)-visual.feet.z,right.x,right.z);
        slot.icon_uv=compass_uv(needle);
    };
    frame.offhand=make_hud_slot(m_inventory_ptr->offhand());
    update_compass(frame.offhand);
    update_clock(frame.offhand);
    frame.guard_progress=action_pose.guard_progress;
    frame.guard_offhand=action_pose.guard_offhand;
    if(!frame.offhand.empty&&int(m_inventory_ptr->offhand().type)==m_minimap.required_item)
        frame.minimap_allowed=true;
    for (size_t i=0; i<frame.hotbar.size(); ++i) {
        const auto slot = m_inventory_ptr->get_hotbar_slot(i);
        frame.hotbar[i] = make_hud_slot(slot);
        update_compass(frame.hotbar[i]);
        update_clock(frame.hotbar[i]);
        if (slot.type!=Block_Types::Air && int(slot.type)==m_minimap.required_item &&
            (m_game_mode==Game_Mode::Creative || !slot.is_empty())) frame.minimap_allowed=true;
    }
    // Compose on the world owner; render consumes only owned presentation values.
    if (m_minimap.panel!=Minimap::Panel::None ||
        (m_tick_player_actions && m_minimap.enabled && frame.minimap_allowed)) {
        const auto entity_frame = m_entity_frame.acquire();
        static const std::vector<Minimap::Marker> empty_markers;
        frame.minimap_panel_generation=m_ui_actions.ticket().generation;
        frame.minimap=m_minimap.capture_presentation(visual.feet,front,
            entity_frame ? entity_frame->markers : empty_markers,
            frame.minimap_allowed,m_tick_player_actions);
    }
    if(m_survey_open&&m_tick_player_actions&&m_minimap.panel==Minimap::Panel::None){
        const auto slot=m_inventory_ptr->get_hotbar_slot(size_t(m_inventory_ptr->get_selected_index()));
        if(slot.type==k_filled_survey_map&&slot.survey_id==m_survey_open){
            if(const auto* m=m_survey_maps.find(slot.survey_id)){
                auto present=std::make_shared<Minimap::Presentation>();
                auto& map=present->map.emplace();
                static_assert(Survey_Map::side==Minimap::cells);
                map.pixels=m->colors;
                for(auto& col:map.pixels)if(!col)col=0xc5a16a;
                map.caption=tr(m->zoom?"survey.enlarge_title":"survey.title")+" "+std::to_string(m->span())+" x "+std::to_string(m->span())+" #"+std::to_string(m->id);
                map.coordinates=std::to_string(m->world_origin_x())+", "+std::to_string(m->world_origin_z());
                if(const auto mark=m->landmark_world()){
                    const auto [x,z]=*mark;
                    const bool heathwatch=m->landmark_kind==Survey_Map::Landmark_Kind::Heathwatch;
                    map.caption=tr(heathwatch?"survey.heathwatch_chart":"survey.ocean_chart")+" #"+std::to_string(m->id);
                    map.coordinates="X "+std::to_string(x)+"  Z "+std::to_string(z);
                    const auto gx=float(x)/Survey_Map::world_step-float(m->origin_x);
                    const auto gz=float(z)/Survey_Map::world_step-float(m->origin_z);
                    Minimap::Marker marker;
                    marker.pos={gx,0.f,gz};marker.color=heathwatch?0xc77834:0x47cbd2;marker.symbol=heathwatch?"H":"+";
                    map.markers.push_back(std::move(marker));
                }
                map.enlarged=map.center_large=true;
                map.cursor_delta.reset();
                const glm::vec2 cell=glm::vec2(logical.x,logical.z)/float(m->stride());
                if(m_world_generator&&m->dimension==unsigned(m_world_generator->get_dimension_id())&&
                   m->contains(int(std::floor(cell.x)),int(std::floor(cell.y)))){
                    map.cursor_delta=cell-glm::vec2(m->origin_x,m->origin_z)-float(Survey_Map::side)*.5f;
                    const glm::vec2 f(front.x,front.z);
                    if(glm::length(f)>.001f)map.direction=glm::normalize(f);
                }
                frame.minimap=std::move(present);
            }
        }
    }
    auto& env = frame.environment;
    env.solar_afterimage = m_solar_afterimage.visual();
    env.overworld = m_world_session.settings().dimension == "overworld";
    env.nether = m_world_session.settings().dimension == "nether";
    env.end = m_world_session.settings().dimension == "end";
    env.dimension_id = m_world_generator ? static_cast<int>(m_world_generator->get_dimension_id()) : 0;
    env.sky_color = m_weather.apply_to_sky(m_day_night_cycle.get_sky_color());
    if (env.nether) {
        constexpr std::array<glm::vec3,5> fog={
            glm::vec3(0.115f,0.033f,0.034f), glm::vec3(0.135f,0.025f,0.050f),
            glm::vec3(0.027f,0.102f,0.122f), glm::vec3(0.060f,0.068f,0.091f),
            glm::vec3(0.072f,0.068f,0.080f)};
        const int biome=m_world_generator ? m_world_generator->get_nether_biome(int(logical.x),int(logical.z)) : 0;
        env.sky_color=fog[size_t(std::clamp(biome,0,4))];
    } else if (env.end) env.sky_color=glm::vec3(0.044f,0.033f,0.082f);
    env.ambient=scene_ambient();
    env.daylight=m_day_night_cycle.get_sky_brightness();
    if(m_chunk_manager_ptr&&Liquid_Physics::point_in_water(*m_chunk_manager_ptr,logical)){
        const glm::ivec3 cell(glm::floor(logical));
        const auto packed=m_chunk_manager_ptr->get_packed_light_world(cell.x,cell.y,cell.z);
        const float sky=float(packed>>4)/15.f*glm::mix(.22f,1.f,env.daylight);
        const float local=float(packed&15u)/15.f;
        const glm::vec3 dark(.006f,.016f,.022f), sunlit(.075f,.34f,.42f);
        const glm::vec3 fog=glm::mix(dark,sunlit,std::sqrt(sky))
            +glm::vec3(.035f,.067f,.074f)*local*local;
        env.water_fog={fog,32.f};
    }else if(is_camera_underwater(logical)){
        // Non-water liquids retain the legacy overlay, not the water optics.
        env.water_fog.w=-1.f;
    }
    if(env.overworld&&env.water_fog.w==0.f&&m_weather.thundering()&&m_lightning){
        const float flash=m_lightning->strength();
        if(flash>0.f){
            frame.lightning=Thunderstorm::Visual{m_lightning->impact,m_lightning->request.shape_seed,flash};
            if(m_lightning->sky_visible){
                env.lightning_flash=flash;
                env.sky_color=glm::mix(env.sky_color,glm::vec3(.60f,.66f,.78f),.11f*flash);
            }
        }
    }
    env.sun_direction=m_day_night_cycle.get_sun_direction();
    env.moon_direction=m_day_night_cycle.get_moon_direction();
    env.sun_darkness=m_day_night_cycle.get_sun_darkness();
    env.moon_darkness=m_day_night_cycle.get_moon_darkness();
    env.moon_illumination=m_day_night_cycle.get_moon_illumination();
    env.time=m_day_night_cycle.get_normalized_time();
    env.visual_distance=get_effective_visual_distance();
    env.cpu_radius=Visual_Render_Distance::interactive(env.visual_distance,view.vulkan);
    switch(m_weather.get_weather()) {
        case Weather::Clear: env.cloudiness=.18f; break;
        case Weather::Cloudy: env.cloudiness=.62f; break;
        case Weather::Rain: env.cloudiness=.85f; break;
    }
    const bool rain=m_chunk_manager_ptr&&m_world_generator&&m_weather.get_weather()==Weather::Rain&&
        m_world_generator->get_dimension().has_sky_light&&m_world_generator->get_dimension().terrain!=Terrain_Mode::Void;
    const auto precipitation_floor=[this](int x,int z,int lo,int hi)->std::optional<Rain_Visual::Floor>{
        bool solid=false,snow=false;
        if(const auto floor=m_chunk_manager_ptr->rain_visual_floor(x,z,lo,hi,&solid,&snow))
            return Rain_Visual::Floor{*floor,solid,snow};
        return std::nullopt;
    };
    m_rain_sampler.update(rain,logical,m_world_session.generation(),m_tick.total_ticks(),precipitation_floor,frame.rain_columns);
    const auto receptive_top=[&](int x,int z,int lo,int hi){
        auto floor=precipitation_floor(x,z,lo,hi);
        if(floor&&floor->snow)return std::optional<Rain_Visual::Floor>{};
        if(floor&&floor->solid){
            const auto block=inspect_block_at(x,floor->height-1,z);
            // Luminous materials have their own appearance. A sampled roof
            // still blocks water below it, even if it is itself luminous.
            floor->solid=block&&get_block_props(*block).light_emission==0;
        }
        return floor;
    };
    m_wet_sampler.update(env.overworld&&m_chunk_manager_ptr&&m_world_generator,rain,logical,
                         m_world_session.generation(),m_tick.total_ticks(),receptive_top,frame.wet_surface);
    m_firefly_sampler.update(env.overworld&&m_chunk_manager_ptr&&m_world_generator&&
        m_weather.get_weather()!=Weather::Rain&&env.water_fog.w==0.f,
        Shore_Fireflies::dusk(env.time),logical_pose.eye(),
        m_world_session.generation(),m_tick.total_ticks(),
        [this](glm::ivec3 p){return inspect_block_at(p.x,p.y,p.z);},
        [this](glm::ivec3 p){return unsigned(m_chunk_manager_ptr->get_packed_light_world(p.x,p.y,p.z)>>4);},
        [this](glm::ivec3 p){return m_chunk_manager_ptr->precipitation_open_column(p);},
        [this](glm::ivec3 p){
            const auto id=m_world_generator->try_biome_id(p.x,p.y,p.z);
            return id&&*id!=Biome_Id::Ocean&&*id!=Biome_Id::Cold_Ocean&&*id!=Biome_Id::Warm_Ocean&&
                *id!=Biome_Id::Coral_Reef&&*id!=Biome_Id::Beach;
        },frame.shore_fireflies);
    m_drip_sampler.update(env.overworld&&m_chunk_manager_ptr&&env.water_fog.w==0.f,
        logical_pose.eye(),m_world_session.generation(),m_tick.total_ticks(),
        [this](glm::ivec3 p){return inspect_block_at(p.x,p.y,p.z);},
        [this](glm::ivec3 p){return unsigned(m_chunk_manager_ptr->get_packed_light_world(p.x,p.y,p.z));},
        frame.cave_drips);
    // Give dusk to the shoreline fireflies, not a second layer of highlights.
    const float leaf_daylight=env.daylight*(1.f-Cave_Dust::smooth(.45f,.479f,env.time));
    m_crown_flecks.update(env.overworld&&m_chunk_manager_ptr&&m_world_generator&&
        m_weather.get_weather()!=Weather::Rain&&env.water_fog.w==0.f,
        leaf_daylight,logical_pose.eye(),m_world_session.generation(),m_tick.total_ticks(),
        [this](glm::ivec3 p){return inspect_block_at(p.x,p.y,p.z);},
        [](Block_Types b){return Crown_Flecks::real_leaf(static_cast<Block_ID>(b),get_block_props(b));},
        [this](glm::ivec3 p){return unsigned(m_chunk_manager_ptr->get_packed_light_world(p.x,p.y,p.z)>>4);},
        [this](glm::ivec3 p){return m_chunk_manager_ptr->precipitation_open_column(p);},
        frame.crown_flecks);
    if (m_block_interaction_ptr) {
        auto& target=frame.target;
        target.hit=m_block_interaction_ptr->get_current_hit();
        target.eat_progress=m_block_interaction_ptr->get_eat_progress();
        target.break_progress=m_block_interaction_ptr->get_break_progress();
        const auto& hit=target.hit;
        if(m_chunk_manager_ptr && hit.hit && Logic_Manager::is_wire(hit.block_type)) {
            const glm::ivec3 p{hit.block_x,hit.block_y,hit.block_z};
            const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(p.x,p.y,p.z);
            if(m_chunk_manager_ptr->is_chunk_loaded(c.x,c.y,c.z)&&
               Logic_Manager::is_wire(m_chunk_manager_ptr->get_block_world(p.x,p.y,p.z)))
                target.copper_signal=m_logic.wire_signal(p);
        }
    }
    if constexpr (Player_Model::enabled) {
        const auto light_cell=glm::ivec3(glm::floor(visual.feet+glm::vec3(0,.65f,0)));
        const int packed=m_chunk_manager_ptr?
            int(m_chunk_manager_ptr->get_packed_light_world(light_cell.x,light_cell.y,light_cell.z)):-1;
        frame.player_model=m_player_model.capture_frame(visual.feet,glm::degrees(std::atan2(front.x,front.z)),view.vulkan,packed);
    }
    capture_crypt_tracker(frame,logical_pose.feet);
    if(m_chunk_manager_ptr){
        frame.active_beacons=m_beacon_views;
        frame.torch_flames=m_chunk_manager_ptr->collect_torch_flames(logical_pose.eye());
        if(env.overworld&&env.water_fog.w==0.f){
            Cave_Dust::capture(frame.torch_flames,double(m_tick.total_ticks())*.05,
                [this](glm::ivec3 p){
                    return unsigned(m_chunk_manager_ptr->get_packed_light_world(p.x,p.y,p.z));
                },[this](glm::ivec3 p){
                    const auto block=inspect_block_at(p.x,p.y,p.z);
                    return block&&*block==Block_Types::Air;
                },frame.cave_dust);
        }
        frame.item_frames.reserve(m_item_frames.frames().size());
        std::array<bool,Wall_Map_Visual::max_slots> map_slots{};
        for(const auto& f:m_item_frames.frames()){
            const auto center=f.center();const auto d=center-logical;
            if(glm::dot(d,d)>112.f*112.f)continue;
            const auto p=f.cell();
            if(!f.each_support([&](glm::ivec3 support){const auto cell=support+Item_Frames::normals[f.side];return inspect_block_at(cell.x,cell.y,cell.z).has_value();}))continue;
            const auto light=m_chunk_manager_ptr->get_packed_light_world(p.x,p.y,p.z);
            const auto item = f.item.is_empty() ? Block_Types::Air : f.item.type;
            Item_Frame_Visual mounted{center,glm::vec3(Item_Frames::normals[f.side]),
                item,f.angle,float(light),f.art};
            if(auto neutral=Leather_Visual::icon(item,f.item.leather_color)){
                mounted.item_uv=*neutral;
                mounted.pigment=f.item.leather_color;
            }
            if (item == Block_Types::Solar_Clock) mounted.item_uv = solar_clock_uv();
            if(item==Block_Types::Wayfarer_Compass){
                const int needle=Wayfarer_Compass::mounted_frame(compass_surface,
                    double(m_spawn_position.x)-center.x,double(m_spawn_position.z)-center.z,
                    mounted.normal.x,mounted.normal.z,mounted.angle);
                mounted.item_uv=compass_uv(needle);
            }
            if(item==k_filled_survey_map){
                if(auto tile=m_survey_maps.wall_pixels(f.item.survey_id)){
                    mounted.map_slot=tile->slot;
                    if(!map_slots[tile->slot]){
                        map_slots[tile->slot]=true;
                        frame.wall_map_tiles.push_back(std::move(tile));
                    }
                }
            }
            frame.item_frames.push_back(mounted);
        }
        frame.armor_stands.reserve(m_armor_stands.stands().size());
        for(const auto& s:m_armor_stands.stands()){
            const auto p=s.base();
            const auto d=p-logical;if(glm::dot(d,d)>128.f*128.f)continue;
            const auto q=glm::ivec3(glm::floor(p+glm::vec3(0,1.55f,0)));
            if(!inspect_block_at(q.x,q.y,q.z))continue;
            Armor_Stand_Visual v{p,Armor_Stands::directions[s.facing],
                float(m_chunk_manager_ptr->get_packed_light_world(q.x,q.y,q.z)),{}};
            for(unsigned i=0;i<4;++i){v.gear[i]=s.gear[i].is_empty()?Block_Types::Air:s.gear[i].type;v.pigments[i]=s.gear[i].leather_color;}
            frame.armor_stands.push_back(v);
        }
        m_mobs.append_leads(logical, Game_Frame_View::vector3(view.look.front), *m_chunk_manager_ptr, frame.leads);
        m_mobs.append_horse_barding(logical,*m_chunk_manager_ptr,frame.horse_barding);
        frame.row_boats.reserve(m_row_boats.boats().size());
        for(const auto& b:m_row_boats.boats()){
            const auto p=b.position;
            if(glm::distance(p,logical)>150.f)continue;
            const glm::ivec3 q(glm::floor(p+glm::vec3(0,.5f,0)));
            if(!inspect_block_at(q.x,q.y,q.z))continue;
            const auto light=m_chunk_manager_ptr->get_packed_light_world(q.x,q.y,q.z);
            frame.row_boats.push_back({p,b.forward(),float(light),b.previous,b.heading,b.previous_heading});
        }
        m_sign_text.nearby(glm::ivec3(glm::floor(logical)),22,[&](glm::ivec3 p,const Sign_Text::Lines& lines){
            const auto block=inspect_block_at(p.x,p.y,p.z);
            if(!block)return false;
            const auto shape=get_block_props(*block).shape;
            if(shape!=Block_Shape::Sign&&shape!=Block_Shape::HangingSign)return false;
            const uint8_t meta=m_chunk_manager_ptr->get_block_meta_world(p.x,p.y,p.z);
            const auto b=m_chunk_manager_ptr->get_packed_light_world(p.x,p.y,p.z);
            frame.sign_text.push_back({p,lines,meta,shape==Block_Shape::HangingSign,float(b)});
            return true;
        });
        frame.rail_carts.reserve(m_rail_carts.carts().size());
        for(const auto& c:m_rail_carts.carts()){
            const auto p=c.position();
            if(glm::distance(p,logical)>160.f)continue;
            const glm::ivec3 q(glm::floor(p+glm::vec3(0,.5f,0)));
            if(!inspect_block_at(q.x,q.y,q.z))continue;
            const auto light=m_chunk_manager_ptr->get_packed_light_world(q.x,q.y,q.z);
            frame.rail_carts.push_back({p,c.direction(),static_cast<float>(light),c.previous,0.f,0.f,static_cast<bool>(c.cargo),c.engine,c.fuel_ticks>0,c.hopper,c.blast,c.fuse_ticks&&((c.fuse_ticks/5u)&1u)});
        }
    }
    if(m_fishing_line&&m_chunk_manager_ptr){
        const auto delta=m_fishing_line->position-logical;
        const float distance=glm::length(delta);
        if(distance>.02f&&distance<=Fishing_Line::max_range){
            const auto hit=Raycast::cast(logical,delta/distance,distance,*m_chunk_manager_ptr);
            if(!hit.hit||hit.distance>=distance-.1f){
                const float bite=m_fishing_line->phase==Fishing_Line::Phase::Bite
                    ? float(m_fishing_line->timer)/Fishing_Line::bite_ticks:0.f;
                frame.fishing=Game_Frame_View::Fish_Visual{m_fishing_line->position,bite,m_fishing_line->offhand()};
            }
        }
    }
    if(m_crypt_menu){
        frame.crypt_menu=std::make_shared<const Crypt_Menu>(make_crypt_menu());
        frame.crypt_menu_generation=m_ui_actions.ticket().generation;
    }
    frame.chunks_loaded=m_chunk_manager_ptr?m_chunk_manager_ptr->get_loaded_count():0;
    if(m_chunk_manager_ptr){
        frame.surface_preview=m_chunk_manager_ptr->surface_preview_snapshot();
        frame.far_horizon=m_chunk_manager_ptr->far_horizon_snapshot();
        frame.far_saved=m_chunk_manager_ptr->far_saved_snapshot();
        if(frame.far_horizon){frame.far_clip=std::max(frame.far_clip,Chunk_Residency::far_horizon_projection);frame.far_horizon_window=m_chunk_manager_ptr->far_horizon_window();}
    }
    // Preserve the command-file readiness check without a frontend traversal
    // of live chunks. The extra 27 probes are restricted to debug sessions.
    if (std::getenv("OPTICRAFT_CMDFILE")) frame.command_world_ready=get_world_load_progress()>=1.0f;
    auto chat=m_chat.capture();
    const bool chat_visible=chat.has_value();
    if(m_inventory_panel_open || is_container_open() || chat_visible || m_show_debug_hud) {
        auto ui=std::make_shared<Game_Ui_Frame>();
        if(chat_visible) ui->chat=std::move(*chat);
        if((is_container_open() || m_inventory_panel_open) && !m_workbench_recipe_book) {
            auto& panel=ui->panel.emplace();
            panel.generation=m_ui_actions.ticket().generation;
            panel.inventory_dragging=m_inventory_drag_origin>=0;
            panel.workbench_recipes=workbench_recipe_owner().has_value();
            const bool trade=m_villages.trade_open(), container=m_container_session.is_open();
            panel.kind=m_book_edit?Game_Panel_Frame::Kind::Book:m_sign_edit?Game_Panel_Frame::Kind::Sign:
                trade?Game_Panel_Frame::Kind::Trade:container?Game_Panel_Frame::Kind::Container:Game_Panel_Frame::Kind::Inventory;
            if(m_book_edit){
                capture_book_panel(panel);
            }else if(m_sign_edit){
                panel.title=tr("sign.title");
                panel.layout.size={176.f,111.f};
                for(int row=0;row<4;++row)
                    panel.layout.labels.push_back({(row==m_sign_edit->row?"> ":"  ")+m_sign_edit->lines[row]+
                        (row==m_sign_edit->row?"_":""),{12.f,21.f+13.f*row}});
                panel.layout.labels.push_back({tr("sign.rows"),{8.f,80.f}});
                panel.layout.labels.push_back({tr("sign.save"),{8.f,95.f}});
            }else{
            Panel_View v=trade?build_trade_panel():container?build_container_panel():build_inventory_panel();
            if(trade)panel.trade_token=m_villages.trade_token();
            panel.beacon_token=v.beacon_token;
            panel.layout=std::move(v.layout); panel.slots=std::move(v.slots); panel.title=std::move(v.title);
            auto carried=(!trade && container)?m_container_session.get_carried():m_inventory_ptr->get_carried_stack();
            if(!trade&&!container&&m_pending_inventory_drag&&!carried.is_empty()&&m_pending_inventory_drag->origin.kind==Simulation_Ui_Action_Inbox::Kind::Inventory_Click&&m_pending_inventory_drag->origin.generation==panel.generation){
                const auto& d=*m_pending_inventory_drag;
                const auto plan=m_inventory_ptr->plan_owned_drag({d.order.data(),d.count},d.origin.right);
                for(size_t j=0;j<panel.layout.slots.size();++j){
                    const auto k=inventory_drag_index(panel.layout.slots[j].id);
                    if(!k||!plan.counts[*k])continue;
                    auto item=*k<Inventory::k_panel_slot_count?m_inventory_ptr->get_panel_slot(*k):
                        m_inventory_ptr->get_craft_slot(*k-Inventory::k_panel_slot_count);
                    if(item.is_empty()){item=carried;item.count=0;}
                    item.count+=plan.counts[*k];panel.slots[j]=make_hud_slot(item);
                }
                carried.count-=plan.total;if(carried.count<=0)carried={};
            }
            if(!trade&&container&&m_pending_inventory_drag&&!carried.is_empty()&&m_pending_inventory_drag->origin.kind==Simulation_Ui_Action_Inbox::Kind::Container_Click&&m_pending_inventory_drag->origin.generation==panel.generation){
                const auto& d=*m_pending_inventory_drag;
                const auto plan=m_container_session.plan_drag({d.order.data(),d.count},*m_inventory_ptr,m_world_container.paired(),d.origin.right);
                for(size_t j=0;j<panel.layout.slots.size();++j){
                    const int id=panel.layout.slots[j].id;if(id<0)continue;
                    const int n=plan.at(size_t(id));if(n<=0)continue;
                    if(auto* slot=m_container_session.collect_source(size_t(id),*m_inventory_ptr,m_world_container.paired())){
                        auto item=*slot;if(item.is_empty()){item=carried;item.count=0;}
                        item.count+=n;panel.slots[j]=make_hud_slot(item);
                    }
                }
                carried.count-=plan.total;if(carried.count<=0)carried={};
            }
            if(!carried.is_empty()) panel.carried=make_hud_slot(carried,!trade && !container && m_inventory_ptr->carried_is_infinite());
            for (auto& slot : panel.slots) {
                update_compass(slot);
                update_clock(slot);
            }
            if (panel.carried) {
                update_compass(*panel.carried);
                update_clock(*panel.carried);
            }
            // The matched pixel skin is used in both inventory backends, including
            // the cosmetic-head overlay; the full skinned body renders in world.
            if(!trade && !container) panel.layout.preview_model=false;
            if(!trade && container && m_container_session.get_type()==Block_Entity_Type::Anvil) {
                panel.anvil_can_edit=Anvil::target(m_container_session.get_container_slot(0));
                panel.anvil_editing=m_anvil_name_input.editing(panel.generation);
                const bool creative=m_inventory_ptr->get_mode()==Game_Mode::Creative;
                if(v.anvil_offer.payable(m_inventory_ptr->xp_level(),creative))
                    panel.anvil_token=m_container_session.remember_anvil_display();
            }
            if(!trade&&container&&m_survey_available&&m_world_generator&&
               m_container_session.has_survey_enlarge_pattern()&&workbench_recipe_owner())
                panel.survey_enlarge_token=m_container_session.remember_survey_enlarge(
                    m_survey_maps,unsigned(m_world_generator->get_dimension_id()));
            if(panel.layout.enchant_choices && panel.layout.enchant_table_tier>0) {
                panel.enchant_seed=m_enchant_seed; panel.enchant_offers=v.enchant_offers;
                panel.enchant_shelf_mask=v.enchant_shelves.mask;
                for(size_t i=0;i<3;++i) if(!panel.layout.enchant_enabled[i]) panel.enchant_offers[i].available=false;
            }
            }
        }
        if(m_show_debug_hud) {
            auto& stats=ui->debug.emplace();
            stats.player_position=Game_Frame_View::vector3(frame.logical_feet);
            stats.seed=m_world_session.settings().seed; stats.generation_folder=m_generation_folder;
            stats.chunks_loaded=frame.chunks_loaded; stats.is_flying=status.flying; stats.is_gliding=status.gliding;
            stats.day_night_normalized_time=env.time;
            if(m_world_generator) stats.biome_name=m_world_generator->get_biome_name(
                static_cast<int>(std::floor(stats.player_position.x)),static_cast<int>(std::floor(stats.player_position.y)),static_cast<int>(std::floor(stats.player_position.z)));
            stats.effects_line=describe_effects(status.effects());
            if(m_show_debug_extended) {
                stats.extended=true;
                stats.tps = m_simulation_tps.value();
                stats.tps_target = 20.f*m_tick.speed();
                stats.tick_backlog = m_tick.backlog_ticks();
                stats.tick_dropped = m_tick.dropped_ticks();
                const Mobs_Update::Mob_Debug_Counts counts = m_mobs.debug_counts();
                stats.hostile_count = counts.hostile;
                stats.passive_count = counts.passive;
                if(m_chunk_manager_ptr) {
                    const Chunk_Manager::Chunk_Work_Stats work = m_chunk_manager_ptr->get_work_stats();
                    stats.chunk_mesh_pending = work.mesh_pending;
                    stats.chunk_mesh_requeued = work.mesh_requeued;
                    stats.chunk_loads_requested = work.loads_requested;
                    stats.chunk_generation_jobs_queued = work.generation_jobs_queued;
                    stats.chunk_mesh_jobs_queued = work.mesh_jobs_queued;
                    stats.chunk_columns_backlogged = work.columns_backlogged;
                }
                stats.target_lines=m_mobs.debug_target_lines();
            }
        }
        frame.ui=std::move(ui);
    }
    publish_panel_state();
    frame.simulation_tick = m_tick.total_ticks();
    frame.festival_lights=m_festival_lights.frame();
    frame.world_identity = m_world_session.generation();
    m_frame_view.publish(std::move(frame));
}

void Game::capture_chest_lids(Game_Frame_View& frame){
    if(!m_chunk_manager_ptr||!m_world_generator)return;
    const auto& chunks=std::as_const(*m_chunk_manager_ptr);
    const auto observe=[&](glm::ivec3 cell)->std::optional<Chest_Lid_State::Key>{
        const auto type=inspect_block_at(cell.x,cell.y,cell.z);
        if(type!=Block_Types::Chest&&type!=Block_Types::Signal_Chest)return {};
        const auto cc=chunks.get_chunk_coords_for_world(cell.x,cell.y,cell.z);
        const auto* chunk=chunks.get_chunk(cc.x,cc.y,cc.z);
        if(!chunk)return {};
        const auto* be=chunks.get_block_entity(cell.x,cell.y,cell.z);
        if(!be||be->type!=(*type==Block_Types::Chest?Block_Entity_Type::Chest:Block_Entity_Type::Signal_Chest))return {};
        return Chest_Lid_State::Key{cell,chunk->get_instance_id(),be,*type,chunks.get_block_meta_world(cell.x,cell.y,cell.z)};
    };
    std::array<Chest_Lid_State::Key,2> targets{};
    size_t n=0;
    if(m_world_container.active()&&m_container_session.is_open()){
        const auto at=m_world_container.anchor();
        const auto* primary=m_container_session.get_entity();
        if(const auto key=observe(at);key&&key->entity==primary){
            targets[n++]=*key;
            const int dx=primary->paired_dx,dz=primary->paired_dz;
            if(std::abs(dx)+std::abs(dz)==1){
                const auto p=at+glm::ivec3(dx,0,dz);
                if(const auto other=observe(p);other&&other->entity==m_world_container.paired()&&other->type==key->type){
                    const auto* paired=static_cast<const Block_Entity*>(other->entity);
                    if(paired->paired_dx==-dx&&paired->paired_dz==-dz)targets[n++]=*other;
                }
            }
        }
    }
    m_chest_lids.advance(m_world_session.generation(),static_cast<int32_t>(m_world_generator->get_dimension_id()),
        m_tick.total_ticks(),targets,n,[&](const auto& key){return observe(key.cell)==key;});
    for(size_t i=0;i<m_chest_lids.count;++i){
        const auto& e=m_chest_lids.entries[i];
        if(e.before==0&&e.now==0)continue;
        auto& pose=frame.chest_lids[frame.chest_lid_count++];
        pose.cell=e.key.cell;pose.type=e.key.type;pose.meta=e.key.meta;
        pose.previous=Chest_Lid_State::eased(e.before);pose.current=Chest_Lid_State::eased(e.now);
        int sky=0,light=0;
        for(size_t f=0;f<Chest_Lid_Visual::direction.size();++f){
            const auto p=pose.cell+Chest_Lid_Visual::direction[f];
            const auto type=inspect_block_at(p.x,p.y,p.z);
            if(!type)continue;
            pose.neighbors[f]={*type,chunks.get_block_meta_world(p.x,p.y,p.z)};
            const auto packed=chunks.get_packed_light_world(p.x,p.y,p.z);
            sky=std::max(sky,packed>>4);
            light=std::max(light,packed&15);
        }
        // The shared object shaders expect packed sky/block light, not a
        // normalized scalar. Sampling uses resident chunks only.
        pose.brightness=float((sky<<4)|light);
    }
}
