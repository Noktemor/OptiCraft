//
// Created by noktemor on 11.02.2026.
//

#ifndef OPTICRAFT_GAME_H
#define OPTICRAFT_GAME_H

#define GLFW_INCLUDE_NONE

#include "utils/configs/Config_Render.h"
#include "utils/configs/Config_World.h"
#include "world/chunks/Visual_Render_Distance.h"
#include "world/survey/Survey_Map.h"
#include "core/app/Window.h"
#include "core/game/Presented_Frame_Input.h"
#include "world/logic/Logic_Manager.h"
#include "physics/Fire_Simulation.h"
#include "physics/Tnt_Queue.h"
#include "physics/Falling_Blocks.h"
#include "world/portals/Portal_Link_Registry.h"
#include <cstdint>
#include <deque>
#include <atomic>
#include <chrono>
#include <string>
#include <string_view>
#include "input/Input_Manager.h"
#include "entities/player/Camera.h"
#include "rendering/Renderer.h"
#include "rendering/vulkan/streaming/VulkanGameChunkFeed.h"
#include "rendering/vulkan/streaming/VulkanFeedLifecycleInbox.h"
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
#include "rendering/vulkan/core/VulkanGameMirror.h"
#include "rendering/vulkan/core/VulkanGraphicsWorldExecutor.h"
#endif
#include "rendering/capture/Isometric_Capture.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/blocks/Block_Interaction.h"
#include "world/blocks/Deferred_Break_Effects.h"
#include "world/blocks/Container_Session.h"
#include "entities/player/Player.h"
#include "hud/Hud.h"
#include "hud/Minimap_Gpu_Inbox.h"
#include <memory>
#include <vector>
#include <unordered_map>
#include <optional>
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "world/storage/World_Checkpoint.h"
#include "world/storage/Diagnostic_Wal.h"
#include "entities/player/Inventory.h"
#include "world/blocks/Block_Interaction.h"
#include "core/game/Day_Night_Cycle.h"
#include "core/game/Weather_Cycle.h"
#include "world/logic/Cauldron_Rain.h"
#include "core/game/Tick.h"
#include "core/game/Simulation_Tps_Window.h"
#include "core/game/Simulation_Worker.h"
#include "core/game/Simulation_Backend_Policy.h"
#include "core/game/Dimension_Transition.h"
#include "core/game/Game_Frame_Exchange.h"
#include "core/game/Game_Ui_Frame.h"
#include "core/game/Frontend_Panel_State.h"
#include "core/game/Chat_Presentation_Exchange.h"
#include "core/game/Game_Entity_Frame_Exchange.h"
#include "entities/effects/Lingering_Potion_Cloud.h"
#include "core/game/Game_World_Frame_Exchange.h"
#include "core/game/Game_Render_Frame_Exchange.h"
#include "world/logic/Copper_Wire_Frame_State.h"
#include "core/game/Simulation_Command_Inbox.h"
#include "core/game/Gameplay_Input_Inbox.h"
#include "core/game/Gameplay_Step_View.h"
#include "core/game/Expedition_Journal.h"
#include "core/game/Crypt_Expeditions.h"
#include "world/fishing/Fishing_Line.h"
#include "world/combat/Shield_Guard.h"
#include "world/progression/Advancement_Ledger.h"
#include "world/transport/Rail_Carts.h"
#include "world/transport/Row_Boats.h"
#include "world/decoration/Armor_Stands.h"
#include "world/decoration/Item_Frames.h"
#include "input/Simulation_Ui_Action_Inbox.h"
#include "input/Anvil_Name_Input.h"
#include "audio/WorldAudio.h"
#include "mobs/Mobs_Update.h"
#include "mobs/village/Village_System.h"
#include "entities/player/Player_Model.h"
#include "world/crafting/Crop_Manager.h"
#include "world/crafting/Sapling_Manager.h"
#include "entities/items/Dropped_Item.h"

class Application;

class Game {
private:
    std::unique_ptr<Window> m_window_ptr;
    std::unique_ptr<Input_Manager> m_input_ptr;
    std::unique_ptr<Camera> m_camera_ptr;
    std::unique_ptr<Renderer> m_renderer_ptr;
    OptiCraft::Vulkan::VulkanGameChunkFeed m_vulkan_chunk_feed;
    OptiCraft::Vulkan::VulkanFeedLifecycleInbox m_vulkan_feed_lifecycle;
    std::uint64_t m_vulkan_feed_source_generation=0;
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    std::unique_ptr<OptiCraft::Vulkan::VulkanGameMirror> m_vulkan_game_mirror;
    OptiCraft::Vulkan::VulkanGraphicsWorldExecutor m_vulkan_graphics_world;
    // Borrowed only within run(); cleared before its local driver lane dies.
    OptiCraft::Vulkan::VulkanFrameSubmissionWorker* m_vulkan_lifecycle_worker=nullptr;
    void dispatch_vulkan_lifecycle(std::function<void()> operation);
#endif
    World_Checkpoint m_world_checkpoint; // outlives workers and their working storage
    std::chrono::steady_clock::time_point m_autosave_due{};
    uint64_t m_autosave_world_identity=0;
    double m_autosave_pause_seconds=0.; // excluded from tick debt, not from frame telemetry
    bool m_world_event_delivery_failed=false; // frontend lifecycle barrier only
    bool service_world_event_barrier();
    bool m_autosave_capture=false; // frontend-only scoped mode of save_world()
    bool write_checkpoint_payload(); // exclusive parked-world CPU/I/O phase
    void process_autosave();
    Diagnostic_Wal m_diagnostic_wal;
    bool m_diagnostic_wal_enabled=false;
    void record_diagnostic_inventory_edit(std::string_view before,std::string_view after) noexcept;
    Inventory::Exchange_Observer diagnostic_inventory_observer() noexcept {
        if(!m_diagnostic_wal_enabled||m_diagnostic_wal.failed())return nullptr;
        return [](void* context,std::string_view before,std::string_view after) noexcept {
            static_cast<Game*>(context)->record_diagnostic_inventory_edit(before,after);
        };
    }
    std::unique_ptr<Chunk_Manager> m_chunk_manager_ptr;
    std::unique_ptr<Player> m_player_ptr;
    std::unique_ptr<Inventory> m_inventory_ptr;
    int m_inventory_drag_origin=-1;
    // Изометрический снимок мира (F7). Объявлен ПОСЛЕ Chunk_Manager и Renderer, поэтому
    // уничтожается раньше них (держит ссылки на оба и, пока пишется PNG, фоновый поток).
    std::unique_ptr<Isometric_Capture> m_iso_capture_ptr;
    // Свиньи в мире — держится после m_window_ptr по объявлению, поэтому
    // уничтожается ДО разрушения GL-контекста (см. предупреждение о времени
    // жизни в src/mobs/Mob_Model.h — иначе деструктор Mob упадёт на мёртвом контексте).
    Audio::WorldAudio m_audio;
    float m_echo_step=0.f;
    float m_audio_step=0.f,m_audio_ambient_timer=0.f,m_audio_mob_timer=0.f,m_audio_surf_timer=0.f,m_audio_surf=0.f,m_audio_mining_timer=0.f;
    unsigned m_audio_sequence=0,m_audio_mob_sequence=0;
    float m_audio_enclosure=0.f,m_audio_eat_timer=0.f;
    int m_audio_selected=-1;
    std::optional<glm::ivec3> m_active_record;
    bool m_audio_active=false,m_audio_wet=false,m_audio_ground=false,m_audio_pose_valid=false;
    glm::vec3 m_audio_position{0};
    void tick_audio(float dt);
    void reset_audio_world();
    Mobs_Update m_mobs;  // все животные и враги мира; см. mobs/Mobs_Update.h
    Mobs_Update::Portal_Companions m_pending_portal_companions;
    glm::vec3 m_pending_companion_landing{};
    bool m_dimension_reload_incomplete = false;
    Dimension_Transition m_dimension_transition;
    void process_dimension_transition();
    // Frontend-owned lifecycle barrier. Resume is explicit in update_gameplay.
    bool park_simulation_for_lifecycle();
    bool stop_simulation_for_shutdown();
    void pump_simulation_graphics_rendezvous();
    Dimension_Transition::Result perform_dimension_switch(const std::string& requested_name, bool via_portal,
        std::optional<Checkpoint_Integrity::Digest>& source_checkpoint);
    bool recover_dimension_source(const std::string& dir,const std::string& dimension,
        const std::optional<Checkpoint_Integrity::Digest>& source_checkpoint);
    Village_System m_villages; // жители, профессии, торговля, дома, големы
    // Ctrl у лошади: короткий клик — бег, удержание — дрифт. Состояние нужно, чтобы отличить клик от удержания.
    // 3D-модель игрока (мир от первого лица и превью в инвентаре); без файла — плоский силуэт.
    Player_Model m_player_model;
    void draw_inventory_model_preview(const Hud_Panel_Layout& layout,const Game_Frame_View& frame);
    // Импульс от инструмента (ПКМ): время до следующего использования.
    float m_tool_impulse_cooldown = 0.0f;
    void handle_tool_impulse(float delta_time);
    // Рост посевов на грядках (см. Crop_Manager.h); сохраняется в crops.txt рядом с миром.
    std::unique_ptr<Crop_Manager> m_crops_ptr;
    // Рост еловых саженцев в деревья (см. Sapling_Manager.h); сохраняется в saplings.txt рядом с миром.
    std::unique_ptr<Sapling_Manager> m_saplings_ptr;
    // Медная логика (рычаги, кнопки, зажиматели, повторители, провод). Сбрасывается при смене мира.
    Logic_Manager m_logic;
    unsigned m_logic_scan_timer = 0;   // slice cursor; zero starts a new scan
    glm::ivec3 m_logic_scan_center{};
    // Выпавшие предметы (блоки, мясо...). Не держит GL-ресурсов — рисуется через Renderer,
    // поэтому порядок объявления относительно окна не важен.
    std::unique_ptr<Dropped_Item_Manager> m_dropped_items_ptr;
    std::vector<Lingering_Potion::Cloud> m_potion_clouds;
    bool m_potion_clouds_dirty=false;
    std::vector<Chunk_Vertex> m_dropped_items_mesh; // переиспользуемый буфер вершин, чтобы не аллоцировать каждый кадр
    std::vector<Chunk_Vertex> m_copper_wire_visual;
    std::optional<uint64_t> m_copper_visual_tick;
    std::uint64_t m_copper_visual_generation = 0;
    std::shared_ptr<const World_Generator> m_world_generator;
    std::unique_ptr<Block_Interaction> m_block_interaction_ptr;
    // Открытый экран контейнера (сундук/верстак/печь) — см. Block_Interaction::
    // has_container_open_request и update_gameplay(). Живёт целиком в Game, а не в
    // Application-стейте: Application лишь опрашивает is_container_open() и не хранит
    // дублирующего состояния (см. комментарий у State_Playing::handle_input).
    Container_Session m_container_session;
    std::shared_ptr<Block_Entity> m_carrier_cargo;
    Sign_Text::Store m_sign_text;
    std::optional<Sign_Text::Draft> m_sign_edit;
    bool use_sign(glm::vec3 eye,glm::vec3 look);
    std::optional<bool> assemble_guardian(glm::ivec3 head);
    bool use_cauldron_at(glm::ivec3 position,Block_Types item);
    bool use_liquid_bucket(glm::vec3 eye,glm::vec3 look,Block_Types item,float entity_distance);
    bool post_sign_input(Simulation_Ui_Action_Inbox::Kind kind,char32_t cp=0);
    void apply_sign_input(const Simulation_Ui_Action_Inbox::Action&);
    void load_sign_text();
    std::shared_ptr<Block_Entity> m_freight_cargo;
    bool freight_cargo_reachable() const;
    glm::ivec3 m_open_container_pos{};
    bool m_open_world_container=false;
    std::optional<glm::ivec3> m_open_container_peer_pos;
    uint32_t m_enchant_seed = 0x5A19F37Bu;
    // Frontend hit targets are committed only after successful presentation.
    struct Frame_Input_Targets {
        std::shared_ptr<const Minimap_Panel_Input::Display> minimap;
        std::uint64_t minimap_generation=0;
        int minimap_width=0,minimap_height=0;
        std::shared_ptr<const Crypt_Menu> expedition;
        std::uint64_t expedition_generation=0;
        int expedition_width=0,expedition_height=0;
        Game_Panel_Display panel;
        bool pause_menu=false;
        int pause_width=0,pause_height=0;
        std::array<Enchanting::Offer,3> enchant_offers{};
        uint32_t enchant_seed = 0;
        int enchant_tier = 0;
        glm::vec2 enchant_size{};
        int enchant_width=0, enchant_height=0;
        uint64_t enchant_generation = 0;
        uint64_t anvil_token=0, anvil_generation=0;
        int anvil_width=0, anvil_height=0;
    };
    Presented_Frame_Input<Frame_Input_Targets> m_frame_input_targets;
    Block_Entity* m_open_container_paired = nullptr; // вторая половина двойного сундука, если есть
    std::unique_ptr<Hud> m_hud_ptr;
    std::unique_ptr<Application> m_application_ptr;
    World_File m_world_file;
    World_Settings m_world_settings;
    std::string m_world_dir;            // имя папки текущего мира в worlds/
    bool m_loading_world = false;
    // Separate saved positions; old saves without this file retain world.json coordinates.
    std::unordered_map<std::string, glm::vec3> m_dimension_positions;
    Portal_Link_Registry m_portal_links;
    Fire_Simulation m_fire;
    Tnt_Queue m_tnt;
    Falling_Blocks m_falling_blocks;
    Deferred_Break_Effects m_deferred_break_effects;
    bool m_portal_exit_lock = false;
    float m_pending_portal_delay = 0.f;
    std::optional<Portal_Site> m_destination_site_to_validate;
    float m_fire_damage_timer = 0.f;
    bool m_dimension_landing = false; // hold physics until destination chunks are ready
    float m_portal_contact_time = 0.0f;
    float m_portal_cooldown = 0.0f;
    std::string m_pending_portal_type; // linked return portal after a dimension transfer
    glm::ivec3 m_pending_portal_origin{0};
    bool m_pending_portal_along_z = false;
    std::string m_pending_command_portal_type; // /portal build waits for missing chunks
    glm::ivec3 m_pending_command_portal_origin{0};
    bool m_pending_command_portal_along_z = false;
    void load_dimension_positions();
    bool save_dimension_positions() const;
    void remember_touched_nether_portal(const glm::ivec3& portal_cell);
    bool reuse_loaded_portal();
    void load_dimension_fire();
    void tick_portal_travel(float dt);
    bool construct_portal_at(const std::string& type, const glm::ivec3& origin, bool along_z = false);
    std::filesystem::path dimension_data_file(const char* basename) const;
    // Приёмник текстового ввода для экранов (поле имени мира и т.п.); чат имеет приоритет.
    std::string* m_text_target = nullptr;
    Anvil_Name_Input m_anvil_name_input;
    float m_anvil_backspace_timer=0.0f; // frontend only
    size_t m_text_max = 32;
    float m_text_backspace_timer = 0.0f;
    int m_gui_scale_setting = 0;        // 0 = авто
    void load_options();
    void save_options() const;
    void save_options_with_minimap(const std::string& options) const;
    void setup_world_objects(const glm::vec3* saved_position);
    bool load_dimension_pets();
    bool prepare_dimension_pets(const std::string& dimension,Mobs_Update::Prepared_Pets& result);
    bool load_dimension_deferred_breaks(const std::string& dimension,Deferred_Break_Effects& result) const;
    bool load_dimension_potion_clouds(const std::string& dimension,std::vector<Lingering_Potion::Cloud>& result) const;
    bool load_dimension_fuses(const std::string& dimension,Tnt_Queue& result) const;
    bool load_dimension_drops(const std::string& dimension,std::unique_ptr<Dropped_Item_Manager>& result) const;
    void teardown_world();

    struct Panel_View {
        Hud_Panel_Layout layout;
        std::vector<Hud_Inventory_Slot> slots;   // параллельно layout.slots
        std::string title;
        std::array<Enchanting::Offer,3> enchant_offers{};
        Anvil::Offer anvil_offer{};
    };
    Panel_View build_inventory_panel() const;
    Panel_View build_container_panel() const;
    Panel_View build_trade_panel() const;
    void load_villagers();
    std::string m_generation_folder;
    // Точка изначального спавна игрока (задаётся один раз в initialize()) — сюда игрок
    // возвращается при смерти в Survival (см. update_gameplay).
    glm::vec3 m_spawn_position{8.0f, 0.0f, 8.0f};
    Game_Mode m_game_mode = Game_Mode::Creative;
    bool m_spectator = false; // Creative без коллизий полёта (F1: третья ступень)
    // Реальное время (20 минут по умолчанию — см. Config), а не игровые тики: пользователь
    // явно попросил именно длительность в реальных минутах, не привязанную к TPS/FPS.
    Day_Night_Cycle m_day_night_cycle;
    Weather_Cycle m_weather;
    Cauldron_Rain::Index m_rain_cauldron_index;
    std::deque<glm::ivec3> m_covered_paths;
    // Ambient с учётом погоды (день × погода); им освещаются все объекты сцены.
    float scene_ambient() const {
        if (m_world_settings.dimension == "nether") return 0.30f;
        if (m_world_settings.dimension == "end") return 0.58f;
        return m_day_night_cycle.get_ambient_intensity() * m_weather.ambient_multiplier();
    }
    static float terrain_ambient(float ambient, float floor) {
        // Preserve ordinary ambient and encode visual-only floor in the existing float.
        return floor>0.f?(floor>.6f?4.f:2.f)+std::clamp(ambient,0.f,1.f):ambient;
    }
    Tick_Scheduler m_tick;  // централизованные тики (см. Tick.h)
    // Время в воздухе для разрушения грядки только при приземлении, а не при ходьбе.
    float m_farming_air_seconds=0.f;

    // Текущая дальность прорисовки в чанках. Стартует с Config::chunk_load_radius
    // и меняется из меню настроек.
    int m_difficulty{1};
    int m_render_distance{Config::chunk_load_radius}; // single visible radius; Vulkan CPU ring is bounded automatically
    int m_flora_distance{Config::flora_render_distance_chunks};
    // Графика (меню настроек, options.txt). Значения по умолчанию совпадают с прежним видом игры.
    int m_vertical_distance_setting{0};
    float m_chunk_fade_seconds{Config::chunk_fade_seconds_default};
    int m_aa_mode{0};
    float m_film_grain{0.0f};
    int m_vignette_level{Config::vignette_level_default};
    bool m_meshlet_renderer_enabled{false}; // Experimental per-meshlet GPU culling + MDI path.
    int m_gpu_backend_mode{-1}; // -1 Auto (safe NVIDIA), 0 Fast, 1 Compatibility
    void apply_render_distances(); // separate CPU near zone and Vulkan visual GPU window
    void apply_vertical_distance();   // отдаёт эффективную высоту окна менеджеру чанков
    void apply_graphics_settings();   // отдаёт постобработку, виньетку и появление чанков рендереру/HUD

    float m_fps_update_timer{0.0f};
    int m_fps_frame_count{0};
    float m_current_fps{0.0f};
    Minimap m_minimap;
    Survey_Map::Store m_survey_maps;
    uint32_t m_survey_open=0;
    bool m_survey_dirty=false,m_survey_available=true;
    bool use_survey_map();
    void tick_survey_map();
    Expedition_Journal m_expedition;
    void tick_expedition();
    Crypt_Expeditions::Ledger m_crypts;
    struct Crypt_Search {
        Crypt_Expeditions::Point camp{};
        std::vector<Crypt_Expeditions::Site> cells;
        std::size_t next=0;
        bool survival=false;
    };
    std::optional<Crypt_Search> m_crypt_search;
    void tick_crypt_expedition();
    std::optional<Fishing_Line> m_fishing_line;
    void use_fishing_rod(glm::vec3 eye,int slot);
    void tick_fishing_line();
    bool fill_brewing_flask(glm::vec3 eye,glm::vec3 look);
    bool consume_brew_potion(Block_Types potion,glm::vec3 eye);
    Item_Frames m_item_frames;
    std::vector<glm::ivec3> m_beacon_views;
    unsigned m_beacon_effect_mask=0;
    void tick_beacons();
    void load_item_frames();
    void tick_item_frame_support();
    bool use_item_frame(glm::vec3 eye,glm::vec3 look,Block_Types held,bool right,bool left);
    Armor_Stands m_armor_stands;
    void load_armor_stands();
    bool use_armor_stand(glm::vec3 eye,glm::vec3 look,Block_Types held,bool right,bool left);
    Row_Boats m_row_boats;
    void load_row_boats();
    void dismount_row_boat(bool find_exit);
    std::optional<Row_Boats::Cell> boat_cell(glm::ivec3 at) const;
    bool boat_rider_fits(glm::vec3 feet) const;
    bool use_row_boat(glm::vec3 eye,glm::vec3 look,Block_Types held,bool right,bool left);
    Rail_Carts m_rail_carts;
    void dismount_rail_cart(bool find_exit);
    void load_rail_carts();
    bool use_rail_cart(glm::vec3 eye,glm::vec3 look,Block_Types held,bool right,bool left);
    void block_change_tick_notice(glm::ivec3 p,std::optional<Logic_Manager::Previous_Block> previous);
    bool m_crypt_menu=false,m_crypt_atlas=false,m_crypt_confirm=false,m_crypt_menu_error=false;
    std::size_t m_crypt_atlas_entry=1;
    std::uint64_t m_crypt_menu_revision=0;
    std::string m_crypt_menu_feedback;
    enum class Notebook_Tab { None, Recipes, Advancements };
    Notebook_Tab m_notebook_tab=Notebook_Tab::None;
    Advancements::Ledger m_advancements;
    std::vector<std::size_t> m_recipe_matches;
    std::size_t m_recipe_page=0,m_advancement_page=0;
    std::string m_recipe_query;
    void refresh_recipe_matches();
    bool arrange_notebook_recipe();
    void edit_recipe_search(const Simulation_Ui_Action_Inbox::Action& action);
    void award_advancement(Advancements::Id id) noexcept;
    void close_crypt_menu();
    void apply_crypt_menu(const Simulation_Ui_Action_Inbox::Action& action);
    [[nodiscard]] Crypt_Menu make_crypt_menu() const;
    void capture_crypt_tracker(Game_Frame_View& frame,glm::vec3 feet) const;
    Minimap_Gpu_Inbox m_minimap_gpu_tiles;
    std::vector<Minimap::Marker> m_minimap_entities;
    bool m_show_debug_hud{false};
    // F4 внутри F3: расширенный блок (кадры за секунду, TPS, мобы, чанки, цель прицела).
    bool m_show_debug_extended{false};
    // Окно «последняя полная секунда»: сбор времени кадров и TPS.
    float m_frame_window_min_ms{0.0f};
    float m_frame_window_max_ms{0.0f};
    float m_frame_window_sum_ms{0.0f};
    int m_frame_window_count{0};
    float m_last_frame_min_ms{0.0f};
    float m_last_frame_avg_ms{0.0f};
    float m_last_frame_max_ms{0.0f};
    float m_last_update_cpu_ms{0.0f};
    float m_last_render_cpu_ms{0.0f};
    Simulation_Tps_Window m_simulation_tps; // simulation owner only

    std::atomic_bool m_is_running;
    bool m_is_shutdown{false};
    float m_delta_time;
    double m_last_frame_time;
    double m_sim_frame_delta = 0.0;
    Player_Visual_Pose m_previous_player_pose{};
    Game_Frame_Exchange m_frame_view;
    // Simulation-published value snapshots for entity HUD and dropped-item visuals.
    using Entity_Frame_Exchange = Game_Entity_Frame_Exchange<Minimap::Marker,
        Mobs_Update::Boss_Bar_Info, Dropped_Item_Manager::Visual_Snapshot,
        OptiCraft::Vulkan::EntityDraw, Mob_Effect_Source, Copper_Wire_Frame::Wire, Mob::GL_Draw>;
    Entity_Frame_Exchange m_entity_frame;
    // Stable membership + camera-local lights captured by the world owner.
    using World_Frame_Exchange = Game_World_Frame_Exchange<Renderable_Chunk,
        Chunk_Manager::Visual_Block_Light>;
    World_Frame_Exchange m_world_frame;
    // Simulation-owned bounded CPU payload cache; graphics only acquires
    // immutable snapshots. Not part of the OpenGL rendering pipeline.
    OptiCraft::Vulkan::PreparedChunkCache m_prepared_chunk_cache;
    OptiCraft::Vulkan::PreparedChunkExchange m_prepared_chunk_exchange;
    using Render_Frame_Exchange = Game_Render_Frame_Exchange<Game_Frame_Exchange::Handle,
        World_Frame_Exchange::Handle, Entity_Frame_Exchange::Handle,
        OptiCraft::Vulkan::PreparedChunkExchange::Handle>;
    Render_Frame_Exchange m_render_frame; // graphics acquires only the completed owner step
    uint64_t m_world_identity=1; // shared world-lifecycle ticket across all frame channels
    uint64_t m_prepared_last_dirty=UINT64_MAX, m_prepared_last_interactive=UINT64_MAX;
    bool m_prepared_chunk_pending=false;
    // The graphics owner publishes the actual CPU-mirror slot budget, not a
    // second arbitrary streaming radius. The world owner consumes this value.
    std::atomic<size_t> m_prepared_capacity{512};
    size_t m_prepared_selection_capacity=0;
    std::vector<OptiCraft::Vulkan::ChunkKey> m_prepared_selected_keys;
    std::array<int32_t,3> m_prepared_selection_center{};
    int32_t m_prepared_selection_dimension=INT32_MIN;
    uint64_t m_prepared_selection_epoch=UINT64_MAX,m_prepared_selection_dirty=UINT64_MAX;
    std::chrono::steady_clock::time_point m_prepared_last_selection_time{},m_prepared_last_capture_time{};
    World_Frame_Exchange::ResidentHandle m_world_resident_shared;
    uint64_t m_world_resident_epoch = UINT64_MAX;
    uint64_t m_world_frame_last_tick = UINT64_MAX;
    Simulation_Command_Inbox m_simulation_commands;
    void execute_owned_command(const std::string& line);
    void process_tick_controls();
    Gameplay_Input_Inbox m_gameplay_inputs;
    void process_ui_actions(int width,int height);
    bool process_gameplay_frame_commands();
    bool apply_gameplay_frame_commands(const Gameplay_Input_Inbox::Frame& frame);
    void apply_ride_levels(bool jump,bool sprint_toggle);
    Simulation_Ui_Action_Inbox m_ui_actions;
    std::atomic_bool m_inventory_panel_open{false};
    Frontend_Panel_State m_frontend_panels;
    void publish_panel_state() noexcept;
    void post_ui_action(Simulation_Ui_Action_Inbox::Kind kind, bool right = false, int page = 0);
    void apply_inventory_click(const Simulation_Ui_Action_Inbox::Action& action);
    void apply_inventory_release(const Simulation_Ui_Action_Inbox::Action& action);
    void apply_container_click(const Simulation_Ui_Action_Inbox::Action& action);
    bool post_anvil_text(Simulation_Ui_Action_Inbox::Kind kind,char32_t codepoint=0);
    void apply_anvil_text(const Simulation_Ui_Action_Inbox::Action& action);
    void apply_inventory_page(int direction);
    void publish_frame_view(); // exclusive lifecycle path
    void publish_frame_view(const Gameplay_Step_View& view,
                            std::optional<Game_Frame_View::Clock::time_point> step_time = std::nullopt);
    void publish_world_frame(const Gameplay_Step_View& view);
    void commit_render_frame(bool vulkan);
    Gameplay_Step_Request capture_gameplay_step(float delta_time, bool simulation_active, bool player_actions);
    bool advance_gameplay_simulation(Gameplay_Step_Request step);
    bool debug_command_world_ready() const;
    void sample_simulation_telemetry();
    void sync_gameplay_camera();
    std::atomic_bool m_frontend_input_active{false}; // cursor/input gate published by frontend
    const Simulation_Backend_Policy m_simulation_backend_policy;
    bool m_experimental_worker_started=false; // frontend only
    bool m_simulation_worker_unavailable=false; // thread creation failure; frontend only
    bool m_async_vulkan_submission=false; // frontend only
    bool m_in_simulation_step=false; // world owner only; lifecycle access requires parking
    bool simulation_owns_view() const noexcept { return m_in_simulation_step || m_tick.in_tick(); }
    Gameplay_Step_View m_simulation_step_view{}; // simulation owner only
    void publish_vulkan_chunk_sources(uint64_t chunkEpoch,uint64_t tick,uint64_t feedRevision);
    Player_Visual_Pose current_player_pose() const;
    Player_Visual_Pose visual_player_pose() const;
    void reset_player_interpolation();
    // Simulation-only view, latched with the input packet at the Input phase.
    // Frontend camera remains render-owned until all other shared data is split.
    glm::vec3 tick_look_front() const;
    glm::vec3 tick_look_right() const;
    glm::vec3 tick_action_front() const;
    glm::vec3 tick_player_eye() const;
    bool m_tick_player_actions = false;
    void tick_player_physics(float dt);
    void tick_player_actions(float dt);
    bool handle_broken_block(Broken_Block_Event& event);
    bool flush_broken_block_effects() noexcept;
    Deferred_Break_Effects::Result check_broken_neighbor(glm::ivec3 origin,int index,bool allow_drops);
    void retry_deferred_break_effects() noexcept;
    void apply_combat_damage(int damage,std::optional<glm::vec3> toward_attacker={},std::optional<Potion_Info> projectile_effect={});
    Shield_Guard m_shield_guard;
    std::uint64_t m_player_next_attack_tick = 0, m_next_projectile_tick=0;
    float m_bow_charge=0.f, m_drink_progress=0.f;
    int m_use_slot=-1;
    Block_Types m_use_item=Block_Types::Air;
    float m_last_raw_frame_ms{0.0f};

    // Когда фоновая запись PNG закончилась — сообщает в чат и освобождает снимок.
    void poll_iso_capture_result();
    void log_stats(const std::array<float,3>& player_position, std::size_t chunks_loaded);
    void reload_world(const std::string& generation_folder,std::unique_ptr<Dropped_Item_Manager> destination_drops,
                      Mobs_Update::Prepared_Pets destination_pets);
    // Находится ли ТОЧКА ГЛАЗ игрока внутри жидкости. Проверяется именно камера,
    // а не ноги: стоя по пояс в воде экран синим не заливает.
    bool is_camera_underwater(const glm::vec3& eye) const;
    // Урожай: выпавшие предметы при сборе ростка и исчезновение дикой грядки.
    void handle_crop_harvest(const glm::ivec3& pos, Block_Types crop_block);

    // --- Чат и команды ----------------------------------------------------------
    static constexpr size_t k_chat_input_max = 100;
    bool m_chat_open{false};
    std::string m_chat_input;
    std::vector<std::string> m_chat_history;   // отправленные строки для стрелок вверх/вниз
    int m_chat_history_index{-1};
    std::string m_chat_history_draft;          // то, что печаталось до входа в историю
    Chat_Presentation_Exchange m_chat_presentation;
    float m_backspace_timer{0.0f};
    Simulation_Worker m_simulation_worker; // must be stopped before world/graphics destruction

public:
    void set_audio_volume(float v) { m_audio.setVolume(v); m_audio_pose_valid=false; }
    float audio_volume() const { return m_audio.volume(); }
    bool audio_available() const { return m_audio.available(); }
    Game(int width, int height, const std::string& title);
    ~Game();

    bool initialize();
    void run();
    // Graphics-owner only: attach/detach GPU sinks while rendering is quiescent.
    // World-owner unload/reset must use m_vulkan_feed_lifecycle, not this API.
    // Live chunk snapshots for an attached Vulkan backend; inert until enabled.
    void set_vulkan_chunk_sink(OptiCraft::Vulkan::VulkanGameChunkFeed::UploadSink upload,
        OptiCraft::Vulkan::VulkanGameChunkFeed::EvictSink evict = {},
        OptiCraft::Vulkan::VulkanGameChunkFeed::SnapshotLeaseSink lease = {}) {
        m_vulkan_chunk_feed.setSink(std::move(upload), std::move(evict), std::move(lease));
    }
    void shutdown();

    bool is_key_pressed(int key) const;
    bool is_mouse_button_pressed(int button) const;
    bool is_mouse_button_held(int button) const;

    // --- Миры -------------------------------------------------------------------
    struct World_Info {
        std::string dir;      // имя папки в worlds/
        std::string name;
        std::string detail;   // "name (папка, дата)"
        std::string detail2;  // "Survival, Classic, seed N"
    };
    std::vector<World_Info> list_worlds() const;
    // Создаёт мир в новой папке и сразу загружает. seed_text пустой — случайный сид.
    // dimension — имя измерения (Dimension.h: overworld, superflat, single_biome, ...),
    // biome — имя биома (biome_name) для измерений single_biome*; для остальных игнорируется.
    bool create_world(const std::string& name, const std::string& seed_text, Game_Mode mode,
                      const std::string& generation_folder, const std::string& dimension,
                      const std::string& biome, std::string& error);
    bool load_world(const std::string& dir, std::optional<Checkpoint_Integrity::Digest> expected = std::nullopt);
    bool save_world();                 // настройки, позиция игрока, изменённые чанки
    bool close_world_pending_events() const;
    bool close_world();                // сохранить и выгрузить (выход в меню)
    bool delete_world(const std::string& dir);
    bool is_world_loaded() const { return m_chunk_manager_ptr != nullptr; }
    // 0..1: сколько чанков вокруг игрока уже готово — для экрана загрузки.
    float get_world_load_progress() const;
    // Пока экран загрузки: принимает готовые чанки и дозапрашивает новые вокруг игрока.
    void pump_world_loading();
    Minimap& minimap_for_commands();
    bool crypt_command(std::string_view sub,std::string& reply);
    bool expedition_command(std::string_view sub, std::size_t number, std::string& reply);
    bool minimap_item_allowed() const;
    bool minimap_dimension_waypoints(const std::string& dim,std::vector<Minimap::Marker>& out) const;
    const std::string& get_world_name() const { return m_world_settings.name; }

    // --- Интерфейс --------------------------------------------------------------
    glm::vec2 get_cursor_position() const;
    glm::ivec2 get_window_size() const;
    float get_scroll_delta() const { return m_input_ptr->get_scroll_delta(); }
    bool is_caret_visible() const;
    bool is_game_window_focused() const { return m_window_ptr->is_focused(); }
    // Экраны без игры за спиной (главное меню и т.д.) сначала очищают кадр.
    void clear_menu_frame();
    void switch_to_opengl();
    bool park_for_frontend_overlay() { return park_simulation_for_lifecycle(); }
    void render_pause_screen(const Hud_Screen& screen, int hovered);
    bool has_presented_pause_screen() const;
    void render_hud_screen(const Hud_Screen& screen, int hovered,
                           const std::vector<Hud_World_Entry>* worlds = nullptr,
                           int selected_world = -1, float scroll_px = 0.0f);
    void render_loading_screen(const std::string& title, const std::string& status, float progress);
    Hud& get_hud() { return *m_hud_ptr; }

    // Текстовый ввод (поля экранов): символы приходят из GLFW, Backspace опрашивается здесь.
    void begin_text_input(std::string* target, size_t max_length);
    void end_text_input();
    void update_text_input(float delta_time);

    // --- Окно инвентаря (клавиша E) и контейнеры -----------------------------------
    // Раскладка строится заново на каждый вызов; позиции для клика и для рисования
    // считает один и тот же код (Hud::get_panel_*), поэтому они не расходятся.
    void draw_inventory_overlay(const Game_Frame_View& frame);
    bool request_panel_action(Simulation_Ui_Action_Inbox::Kind kind);
    void apply_panel_frontend_effect();
    void handle_crypt_menu();
    void inventory_click(bool right);
    void inventory_release();
    void inventory_change_page(int direction);
    void on_inventory_closed();
    void on_inventory_opened();
    Frontend_Panel_State::Snapshot frontend_panels() const noexcept { return m_frontend_panels.read(); }
    bool inventory_panel_open() const noexcept {return m_inventory_panel_open.load(std::memory_order_acquire);}
    bool is_container_open() const { return m_container_session.is_open() || m_villages.trade_open() || m_sign_edit.has_value(); }
    void draw_container_overlay(const Game_Frame_View& frame);
    void container_click(bool right);
    bool handle_anvil_name_input();
    bool handle_sign_input();
    void close_container();
    void validate_world_container();
    void detach_world_container();
    bool recover_detached_container_cursor() noexcept;

    // Режим игры (Creative/Survival) — переключается из меню настроек.
    Game_Mode get_game_mode() const { return m_game_mode; }
    std::string get_game_mode_name() const;
    bool is_spectator() const { return m_spectator; }
    // Выставляет режим: Survival (без полёта), Creative (полёт с коллизиями) или наблюдатель
    // (spectator=true — Creative с полётом сквозь блоки).
    void apply_game_mode(Game_Mode mode, bool spectator);
    void toggle_game_mode();
    // F1: Survival → Creative → наблюдатель → Survival.
    void cycle_game_mode();

    // --- Настройки (меню) ------------------------------------------------------
    int get_difficulty() const { return m_difficulty; }
    void set_difficulty(int value) { m_difficulty = value; save_options(); }
    int get_render_distance() const { return m_render_distance; }
    void set_render_distance(int chunks);
    int get_effective_visual_distance() const;
    int get_cpu_interaction_radius() const;

    // Дальность по высоте: 0 = «Авто» (считается от горизонтальной), иначе полуширина в чанках.
    int get_vertical_distance_setting() const { return m_vertical_distance_setting; }
    void set_vertical_distance_setting(int value);
    int get_effective_vertical_distance() const;
    float get_chunk_fade_seconds() const { return m_chunk_fade_seconds; }
    void set_chunk_fade_seconds(float seconds);
    int get_aa_mode() const { return m_aa_mode; }
    void set_aa_mode(int mode);
    float get_film_grain() const { return m_film_grain; }
    void set_film_grain(float value);
    int get_vignette_level() const { return m_vignette_level; }
    void set_vignette_level(int level);
    bool get_meshlet_renderer_enabled() const {
        // Renderer can disable the experimental path at runtime after an allocation/capacity
        // failure. Report its actual state so the Options UI and saved value never become stale.
        return m_renderer_ptr ? m_renderer_ptr->is_meshlet_renderer_enabled() : m_meshlet_renderer_enabled;
    }
    int get_gpu_backend_mode() const { return m_gpu_backend_mode; }
    bool is_gpu_compatibility_mode() const {
        return m_renderer_ptr && m_renderer_ptr->is_gpu_compatibility_mode();
    }
    void set_gpu_backend_mode(int mode);
    bool is_meshlet_renderer_available() const;
    void set_meshlet_renderer_enabled(bool enabled);
    int get_flora_distance() const { return m_flora_distance; }
    void set_flora_distance(int chunks);
    float get_mouse_sensitivity() const { return m_input_ptr->get_mouse_sensitivity(); }
    void set_mouse_sensitivity(float value);
    int get_gui_scale_setting() const { return m_gui_scale_setting; }
    void set_gui_scale_setting(int value);
    void cycle_language();   // следующий язык из assets/lang, сохраняется в options.txt
    void save_settings() const { save_options(); }
    bool diagnostic_wal_enabled() const noexcept {return m_diagnostic_wal_enabled;}
    bool diagnostic_wal_failed() const noexcept {return m_diagnostic_wal.failed();}
    void set_diagnostic_wal_enabled(bool enabled) noexcept {
        if(m_diagnostic_wal_enabled!=enabled)m_diagnostic_wal.reset();
        m_diagnostic_wal_enabled=enabled;
    }

    // --- Изометрический снимок мира (клавиша F7) ----------------------------------------------
    // start — начинает снимок (false, если мира нет или предыдущий снимок ещё пишется);
    // update — шаг на кадр; is_iso_capture_busy — пока идёт загрузка/рендер (мир на паузе).
    bool start_iso_capture();
    void update_iso_capture();
    void cancel_iso_capture();
    bool is_iso_capture_busy() const { return m_iso_capture_ptr && m_iso_capture_ptr->is_busy(); }
    void render_iso_capture_overlay();

    void request_exit();
    void set_gameplay_input_active(bool active);
    void handle_gameplay_input();
    bool minimap_panel_open() const;
    void handle_minimap_panel();
    void apply_minimap_panel(const Simulation_Ui_Action_Inbox::Action& action);
    // simulation_active=false — полная пауза (меню паузы). player_actions=false — мир живёт,
    // но игрок стоит без управления (открыт инвентарь/контейнер/чат): физика, мобы, время идут.
    void register_tick_systems();
    void play_copper_resonator(glm::ivec3 pos,unsigned note);  // регистрирует все системы, которые живут в тиках
    // Помощники для мобов: контекст игрока, проверка места, применение результата к игроку.
    Mob_Player_View mob_view() const;
    Mob_Blocked_Fn mob_blocked_fn() const;
    void apply_mob_result(const Mob_Result& result);
    void submit_playing_input_while_presenting(float delta_time, bool active, bool player_actions);
    void update_gameplay(float delta_time, bool simulation_active, bool player_actions = true);
    void render_gameplay(bool show_gameplay_hud, bool render_panels = false);
    // --- Чат (клавиша T или /) -----------------------------------------------------
    // Открытый чат забирает весь игровой ввод; мир при этом стоит на паузе, как у инвентаря.
    void open_chat(bool with_slash = false);
    void close_chat();
    bool is_chat_open() const { return m_chat_open; }
    void on_text_char(unsigned int codepoint);   // вызывается из GLFW char-callback
    void update_chat(float delta_time);          // таймеры строк + автоповтор Backspace
    void submit_chat_line();
    void chat_history_prev();
    void chat_history_next();
    void chat_autocomplete();                    // Tab
    void push_chat_message(const std::string& text, bool is_error = false);

    // --- API для Command_System --------------------------------------------------
    static constexpr int k_biome_search_radius = 3000;
    glm::vec3 get_player_position() const { return m_player_ptr->get_position(); }
    void teleport_player(const glm::vec3& pos);
    // Ищет ближайший биом по имени (частичное совпадение, без учёта регистра, '_' = пробел).
    bool locate_biome(const std::string& name, glm::vec3& out_pos, std::string& out_biome_name);
    // Время суток в тиках Minecraft (0..23999): 0 рассвет, 6000 полдень, 12000 закат, 18000 полночь.
    void set_weather(Weather weather){m_weather.set_weather(weather);}
    int get_day_time_ticks() const;
    void set_day_time_ticks(int ticks);
    void add_day_time_ticks(int ticks);
    float get_tick_speed() const { return m_tick.speed(); }
    void set_tick_speed(float speed) { m_tick.set_speed(speed); }
    int kill_all_mobs() { return m_mobs.kill_all(); }
    void kill_player();
    void goto_spawn() { teleport_player(m_spawn_position); }
    void toggle_fly() { m_player_ptr->toggle_flying(); }
    void set_game_mode(Game_Mode mode);
    // Возвращает, сколько предметов реально влезло в инвентарь (только Survival).
    int give_item(Block_Types type, int count);
    bool enchant_held_item(int level);
    bool set_block_at(int x, int y, int z, Block_Types type);
    std::optional<Block_Types> inspect_block_at(int x,int y,int z) const;
    // Команда /dungeon: ставит зачаток данжа (стены, пол, потолок, проём, сундук) от origin.
    bool build_dungeon(const glm::ivec3& origin, std::uint32_t seed);
    // Debug command: batch-place a two-level abandoned mineshaft.
    bool build_mine(const glm::ivec3& origin, std::uint32_t seed);
    // Debug: materialize a sanctuary or ruined site with persistent chest loot.
    bool build_temple(const glm::ivec3& origin,std::uint32_t seed,bool ruin);
    bool build_ocean(const glm::ivec3& origin,std::uint32_t seed,bool ruin);
    bool build_fortress(const glm::ivec3& origin,std::uint32_t seed,bool ruined);
    // Команда /portal: переносит игрока в другое измерение (имя из Dimension.h). Чанки разных
    // измерений хранятся под разными ключами, поэтому миры не смешиваются.
    bool switch_dimension(const std::string& name, bool via_portal = false);
    // Creative/debug tools; portal interior can also be activated in a player-built obsidian frame.
    bool build_portal(const std::string& type);
    bool ignite_nether_portal();
    bool ignite_targeted_nether_portal(const glm::ivec3& clicked,const glm::ivec3& place);
    bool activate_nether_frame(const glm::ivec3& start,bool along_z);
    bool insert_ender_eye(const glm::ivec3& frame);
    // Взрыв (динамит/кнопка): ломает блоки лучами и бьёт игрока и мобов рядом.
    bool detonate(const glm::ivec3& center, float radius);
    const std::string& get_dimension_name() const { return m_world_settings.dimension; }
    bool is_portal_build_pending() const { return !m_pending_command_portal_type.empty(); }
    const std::string& pending_portal_build_type() const { return m_pending_command_portal_type; }
    int summon_aquatic(Aquatic::Kind kind,int count) { return m_chunk_manager_ptr && m_world_settings.dimension=="overworld" ? m_mobs.summon_aquatic(kind,count,get_player_position(),*m_chunk_manager_ptr) : 0; }
    int summon_pigs(int count) { return m_mobs.summon_pigs(count, get_player_position()); }
    int summon_cows(int count) { return m_mobs.summon_cows(count, get_player_position()); }
    int summon_horses(int count) { return m_mobs.summon_horses(count, get_player_position()); }
    int summon_chickens(int count) { return m_mobs.summon_chickens(count,get_player_position()); }
    int summon_sheep(int count) { return m_mobs.summon_sheep(count, get_player_position()); }
    int summon_zombies(int count) { return m_mobs.summon_zombies(count, get_player_position()); }
    bool summon_boss(Boss_Kind kind) { return m_chunk_manager_ptr && m_mobs.summon_boss(kind, get_player_position(), *m_chunk_manager_ptr); }
    int summon_skeletons(int count) { return m_mobs.summon_skeletons(count, get_player_position()); }
    int summon_enemy(Hostile_Kind kind,int count){return m_mobs.summon_enemy(kind,count,get_player_position());}
    int summon_spiders(int count) { return m_mobs.summon_spiders(count, get_player_position()); }
    // Команда /breed: сразу «влюбляет» всех взрослых животных вида (pig|cow|horse).
    int breed_all(const std::string& species) { return m_mobs.breed_all(species); }
    bool is_riding_horse() const { return m_mobs.is_riding(); }

    int clear_dropped_items();
    // Thread-safe producer-only ingress; no mutable world data is accessed.
    [[nodiscard]] Simulation_Command_Inbox::Post_Result post_simulation_command(std::string_view line,bool control=false) {
        return m_simulation_commands.post(m_simulation_commands.ticket(), line,control);
    }
    void run_command(const std::string& line_without_slash);

    const std::string& get_generation_folder() const { return m_generation_folder; }
    bool is_vulkan_renderer() const;
    bool supports_post_settings() const noexcept;
    bool m_vulkan_post_capable=false;
    Game_Mode get_world_game_mode() const { return m_game_mode; }
};

#endif //OPTICRAFT_GAME_H
