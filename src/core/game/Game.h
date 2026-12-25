#include "rendering/Item_Tint_Range.h"
//
// Created by noktemor on 11.02.2026.
//

#ifndef OPTICRAFT_GAME_H
#define OPTICRAFT_GAME_H
#include <iosfwd>

#define GLFW_INCLUDE_NONE

#include "utils/configs/Config_Render.h"
#include "rendering/Solar_Afterimage.h"
#include "utils/configs/Config_World.h"
#include "world/chunks/Visual_Render_Distance.h"
#include "world/survey/Survey_Map.h"
#include "core/app/Window.h"
#include "core/app/Frame_Clock.h"
#include "core/game/Presented_Frame_Input.h"
#include "world/logic/Logic_Manager.h"
#include "world/logic/Pressure_Contact_Sampler.h"
#include "physics/Fire_Simulation.h"
#include "physics/Tnt_Queue.h"
#include "physics/Falling_Blocks.h"
#include "world/portals/Portal_Link_Registry.h"
#include "world/portals/Portal_Transit.h"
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
#include "world/structures/Beacon_Logic.h"
#include "world/blocks/Block_Interaction.h"
#include "world/blocks/Deferred_Break_Effects.h"
#include "world/blocks/Container_Session.h"
#include "core/game/Game_Book.h"
#include "world/blocks/World_Container_Binding.h"
#include "core/game/Chest_Lid_State.h"
#include "entities/player/Player.h"
#include "hud/Hud.h"
#include "hud/Minimap_Gpu_Inbox.h"
#include <memory>
#include <future>
#include <vector>
#include <unordered_map>
#include <optional>
#include "world/generation/World_Generator.h"
#include "core/game/World_Session.h"
#include "world/storage/Checkpoint_Publication_Lane.h"
#include "rendering/vulkan/streaming/Vulkan_Chunk_Capture.h"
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
#include "core/game/Game_Frame_Exchange.h"
#include "entities/effects/Player_Burn.h"
#include "world/blocks/Bed_Respawn_Rules.h"
#include "core/game/Game_Ui_Frame.h"
#include "core/game/Frontend_Panel_State.h"
#include "core/game/Game_Chat.h"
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
#include "entities/player/Player_Actions.h"
#include "world/progression/Advancement_Ledger.h"
#include "world/crafting/Recipe_Knowledge.h"
#include "world/crafting/Recipe_Discovery_Stock.h"
#include "world/progression/Rift_Advancement.h"
#include "world/transport/Rail_Carts.h"
#include "world/transport/Row_Boats.h"
#include "world/decoration/Armor_Stands.h"
#include "world/decoration/Item_Frames.h"
#include "input/Simulation_Ui_Action_Inbox.h"
#include "input/Anvil_Name_Input.h"
#include "audio/WorldAudio.h"
#include "core/game/World_Ambience.h"
#include "mobs/Mobs_Update.h"
#include "mobs/village/Village_System.h"
#include "entities/player/Player_Model.h"
#include "world/crafting/Crop_Manager.h"
#include "world/crafting/Sapling_Manager.h"
#include "entities/items/Dropped_Item.h"

#include "core/game/World_Catalog.h"
#include "core/game/Game_Options.h"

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
    World_Session m_world_session; // переживает воркеров, которые пишут в рабочую копию
    bool m_world_event_delivery_failed=false; // барьер жизненного цикла на фронтенде
    bool service_world_event_barrier();
    enum class Save_Mode { Blocking, Background };
    bool save_world_impl(Save_Mode mode);
    bool write_checkpoint_payload(Save_Mode mode); // симуляция припаркована
    void process_autosave();
    Diagnostic_Wal m_diagnostic_wal;
    void record_diagnostic_inventory_edit(std::string_view before,std::string_view after) noexcept;
    Inventory::Exchange_Observer diagnostic_inventory_observer() noexcept {
        if(!m_options.diagnostic_wal_enabled||m_diagnostic_wal.failed())return nullptr;
        return [](void* context,std::string_view before,std::string_view after) noexcept {
            static_cast<Game*>(context)->record_diagnostic_inventory_edit(before,after);
        };
    }
    std::unique_ptr<Chunk_Manager> m_chunk_manager_ptr;
    std::unique_ptr<Player> m_player_ptr;
    std::unique_ptr<Inventory> m_inventory_ptr;
    int m_inventory_drag_origin=-1;
    struct Collect_Click { int slot=-1,width=0,height=0; uint64_t generation=0,ms=0; };
    Collect_Click m_inventory_collect_click;
    struct Pending_Inventory_Drag {
        Simulation_Ui_Action_Inbox::Action origin;
        std::array<size_t,64> order{};
        size_t count=0;
    };
    std::optional<Pending_Inventory_Drag> m_pending_inventory_drag;
    // Frontend-only pointer session. The simulation owns the pending targets.
    int m_frontend_drag_button=-1;
    glm::vec2 m_frontend_drag_cursor{};
    uint64_t m_frontend_drag_generation=0;
    // Изометрический снимок мира (F7). Объявлен ПОСЛЕ Chunk_Manager и Renderer, поэтому
    // уничтожается раньше них (держит ссылки на оба и, пока пишется PNG, фоновый поток).
    std::unique_ptr<Isometric_Capture> m_iso_capture_ptr;
    // Свиньи в мире — держится после m_window_ptr по объявлению, поэтому
    // уничтожается ДО разрушения GL-контекста (см. предупреждение о времени
    // жизни в src/mobs/Mob_Model.h — иначе деструктор Mob упадёт на мёртвом контексте).
    Audio::WorldAudio m_audio;
    float m_echo_step=0.f;
    World_Ambience m_ambience;
    void tick_audio(float dt);
    void reset_audio_world();
    Mobs_Update m_mobs;  // все животные и враги мира; см. mobs/Mobs_Update.h
    Mobs_Update::Portal_Companions m_pending_portal_companions;
    glm::vec3 m_pending_companion_landing{};
    void process_dimension_transition();
    // Frontend-owned lifecycle barrier. Resume is explicit in update_gameplay.
    bool park_simulation_for_lifecycle();
    bool stop_simulation_for_shutdown();
    void pump_simulation_graphics_rendezvous();
    Dimension_Transition::Result perform_dimension_switch(const std::string& requested_name, bool via_portal);
    bool recover_dimension_source();
    Village_System m_villages; // жители, профессии, торговля, дома, големы
    // Ctrl у лошади: короткий клик — бег, удержание — дрифт. Состояние нужно, чтобы отличить клик от удержания.
    // 3D-модель игрока (мир от первого лица и превью в инвентаре); без файла — плоский силуэт.
    Player_Model m_player_model;
    void draw_inventory_model_preview(const Hud_Panel_Layout& layout,const Game_Frame_View& frame);
    // Импульс от инструмента (ПКМ): время до следующего использования.
    // Рост посевов на грядках (см. Crop_Manager.h); сохраняется в crops.txt рядом с миром.
    std::unique_ptr<Crop_Manager> m_crops_ptr;
    // Рост еловых саженцев в деревья (см. Sapling_Manager.h); сохраняется в saplings.txt рядом с миром.
    std::unique_ptr<Sapling_Manager> m_saplings_ptr;
    // Медная логика (рычаги, кнопки, зажиматели, повторители, провод). Сбрасывается при смене мира.
    Logic_Manager m_logic;
    Pressure_Contact_Sampler m_pressure_contacts; // scratch одного владельца симуляции
    unsigned m_logic_scan_timer = 0;   // slice cursor; zero starts a new scan
    glm::ivec3 m_logic_scan_center{};
    // Выпавшие предметы (блоки, мясо...). Не держит GL-ресурсов — рисуется через Renderer,
    // поэтому порядок объявления относительно окна не важен.
    std::unique_ptr<Dropped_Item_Manager> m_dropped_items_ptr;
    std::vector<Lingering_Potion::Cloud> m_potion_clouds;
    bool m_potion_clouds_dirty=false;
    Festival_Light::State m_festival_lights; // simulation owner
    std::vector<Item_Tint_Range> m_item_tints;
    std::vector<Chunk_Vertex> m_dropped_items_mesh; // переиспользуемый буфер вершин, чтобы не аллоцировать каждый кадр
    Rain_Visual::Capture m_rain_sampler; // simulation thread only
    Wet_Surface::Capture m_wet_sampler;
    std::vector<Chunk_Vertex> m_rain_mesh; // graphics thread only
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
    struct Beacon_Draft{unsigned primary=0;Beacon_Logic::Secondary secondary=Beacon_Logic::Secondary::None;int payment=-1;Block_Types expected=Block_Types::Air;uint32_t revision=1;};
    std::optional<Beacon_Draft> m_beacon_draft;
    // One owner's private inventory for this world, independent of dimension.
    Block_Entity m_anchor_vault;
    bool m_anchor_vault_ready=false, m_anchor_vault_dirty=false;
    std::shared_ptr<Block_Entity> m_carrier_cargo;
    std::shared_ptr<Block_Entity> m_pack_cargo;
    bool open_pack_cargo(const std::shared_ptr<Block_Entity>& cargo);
    Sign_Text::Store m_sign_text;
    std::optional<Sign_Text::Draft> m_sign_edit;
    std::optional<Game_Book_Session> m_book_edit;
    bool open_book();
    void use_lectern(glm::ivec3 pos,Block_Entity& entity);
    bool post_book_input(Simulation_Ui_Action_Inbox::Kind,char32_t cp=0,std::string text={});
    void apply_book_input(const Simulation_Ui_Action_Inbox::Action&);
    void capture_book_panel(Game_Panel_Frame&) const;
    bool use_sign(glm::vec3 eye,glm::vec3 look);
    enum class Guardian_Assembly_Result { No_Match, Blocked, Retry, Assembled };
    Guardian_Assembly_Result try_assemble_guardian(glm::ivec3 head,
        std::optional<glm::ivec3> dispenser={});
    std::optional<bool> assemble_guardian(glm::ivec3 head);
    bool use_cauldron_at(glm::ivec3 position,Block_Types item);
    bool use_liquid_bucket(glm::vec3 eye,glm::vec3 look,Block_Types item,float entity_distance);
    bool post_sign_input(Simulation_Ui_Action_Inbox::Kind kind,char32_t cp=0);
    void apply_sign_input(const Simulation_Ui_Action_Inbox::Action&);
    void load_sign_text();
    std::shared_ptr<Block_Entity> m_freight_cargo;
    bool freight_cargo_reachable() const;
    World_Container_Binding m_world_container;
    Chest_Lid_State::Track m_chest_lids;
    void capture_chest_lids(Game_Frame_View&);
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
        bool pause_menu=false,hardcore_death_menu=false;
        int pause_width=0,pause_height=0;
        std::array<Enchanting::Offer,3> enchant_offers{};
        uint32_t enchant_seed = 0, enchant_shelf_mask = 0;
        int enchant_tier = 0;
        glm::vec2 enchant_size{};
        int enchant_width=0, enchant_height=0;
        uint64_t enchant_generation = 0;
        uint64_t anvil_token=0, anvil_generation=0;
        int anvil_width=0, anvil_height=0;
    };
    Presented_Frame_Input<Frame_Input_Targets> m_frame_input_targets;
    std::unique_ptr<Hud> m_hud_ptr;
    std::unique_ptr<Application> m_application_ptr;
    bool m_loading_world = false;
    bool m_loading_handoff_pending = false; // frontend-only first render receipt
    // Separate saved positions; old saves without this file retain world.json coordinates.
    std::unordered_map<std::string, glm::vec3> m_dimension_positions;
    Portal_Link_Registry m_portal_links;
    Fire_Simulation m_fire;
    Tnt_Queue m_tnt;
    Falling_Blocks m_falling_blocks;
    Deferred_Break_Effects m_deferred_break_effects;
    Portal_Transit m_portal_transit;
    float m_fire_damage_timer = 0.f;
    Armor_Wards::Heat_Credit m_fire_ward_credit;
    Bristle_Ward::Gate m_bristle_ward_gate;
    Player_Burn::State m_player_burn;
    void load_dimension_positions();
    void write_dimension_positions(std::ostream& out) const;
    bool save_dimension_positions() const;
    void remember_touched_nether_portal(const glm::ivec3& portal_cell);
    bool reuse_loaded_portal(const Portal_Transit::Arrival& arrival);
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
    Game_Options m_options;
    std::atomic<int> m_active_difficulty{Difficulty_Rules::normal};
    std::atomic<Hardcore_Rules::State> m_hardcore{Hardcore_Rules::State::Normal};
    std::atomic<Hardcore_Rules::Tier> m_hardcore_tier{Hardcore_Rules::Tier::Classic};
    bool m_hardcore_marker_warning=false;
    void load_options();
    void save_options() const;
    void save_options_with_minimap(const std::string& options) const;
    struct Prepared_World_Data {
        std::unique_ptr<Dropped_Item_Manager> drops;
        Deferred_Break_Effects breaks;
        Tnt_Queue fuses;
        std::vector<Lingering_Potion::Cloud> clouds;
        Mobs_Update::Prepared_Pets pets;
        Mobs_Update::Prepared_Bosses bosses;
    };
    std::optional<Prepared_World_Data> prepare_world_data(const World_File& file,const std::string& dimension);
    void activate_world_payload(Prepared_World_Data prepared);
    void setup_world_objects(const glm::vec3* saved_position,Mobs_Update::Prepared_Bosses loaded_bosses);
    void teardown_world();

    struct Panel_View {
        Hud_Panel_Layout layout;
        std::vector<Hud_Inventory_Slot> slots;   // параллельно layout.slots
        std::string title;
        std::array<Enchanting::Offer,3> enchant_offers{};
        Shelf_Circle::Snapshot enchant_shelves{};
        Anvil::Offer anvil_offer{};
        uint64_t beacon_token=0;
    };
    Panel_View build_inventory_panel() const;
    Panel_View build_container_panel() const;
    Panel_View build_trade_panel() const;
    void load_villagers();
    std::string m_generation_folder;
    // Точка изначального спавна игрока (задаётся один раз в initialize()) — сюда игрок
    // возвращается при смерти в Survival (см. update_gameplay).
    glm::vec3 m_spawn_position{8.0f, 0.0f, 8.0f}; // world spawn, not a personal bed
    struct Pending_Bed_Respawn {
        Bed_Respawn::Anchor anchor;
        unsigned remaining=Bed_Respawn::wait_ticks;
        bool explicit_command=false;
    };
    std::optional<Pending_Bed_Respawn> m_pending_bed_respawn;
    unsigned m_death_return_retry_ticks=0;
    void begin_bed_or_spawn_respawn(bool explicit_command);
    bool tick_death_return(); // true while the ordinary simulation actor is still absent
    Bed_Respawn::Result probe_bed_respawn(Bed_Respawn::Anchor) const;
    void start_player_respawn(bool explicit_command);
    void tick_pending_bed_respawn();
    void finish_player_respawn(glm::vec3 position,const char* result,bool explicit_command);
    Game_Mode m_game_mode = Game_Mode::Creative;
    bool m_spectator = false; // Creative без коллизий полёта (F1: третья ступень)
    // Реальное время (20 минут по умолчанию — см. Config), а не игровые тики: пользователь
    // явно попросил именно длительность в реальных минутах, не привязанную к TPS/FPS.
    Day_Night_Cycle m_day_night_cycle;
    Weather_Cycle m_weather;
    std::optional<Thunderstorm::Strike> m_lightning;
    void tick_thunder(float dt);
    Shore_Fireflies::Sampler m_firefly_sampler;
    Cave_Drips::Sampler m_drip_sampler;
    Crown_Flecks::Sampler m_crown_flecks;
    Solar_Afterimage::State m_solar_afterimage;
    glm::vec2 solar_screen_position(glm::vec3 direction) const;
    void tick_solar_afterimage(float dt);
    Cauldron_Rain::Index m_rain_cauldron_index;
    std::deque<glm::ivec3> m_covered_paths;
    // Ambient с учётом погоды (день × погода); им освещаются все объекты сцены.
    float scene_ambient() const {
        if (m_world_session.settings().dimension == "nether") return 0.30f;
        if (m_world_session.settings().dimension == "end") return 0.58f;
        return m_day_night_cycle.get_ambient_intensity() * m_weather.ambient_multiplier();
    }
    static float terrain_ambient(float ambient, float floor) {
        // Preserve ordinary ambient and encode visual-only floor in the existing float.
        return floor>0.f?(floor>.6f?4.f:2.f)+std::clamp(ambient,0.f,1.f):ambient;
    }
    Tick_Scheduler m_tick;  // централизованные тики (см. Tick.h)
    // Время в воздухе для разрушения грядки только при приземлении, а не при ходьбе.
    float m_farming_air_seconds=0.f;
    std::optional<glm::ivec3> m_frost_step_anchor;
    int m_frost_step_level=0;

    // Текущая дальность прорисовки в чанках. Стартует с Config::chunk_load_radius
    // и меняется из меню настроек.
    // Графика (меню настроек, options.txt). Значения по умолчанию совпадают с прежним видом игры.
    void apply_render_distances(); // separate CPU near zone and Vulkan visual GPU window
    void apply_vertical_distance();   // отдаёт эффективную высоту окна менеджеру чанков
    void apply_graphics_settings();   // отдаёт постобработку, виньетку и появление чанков рендереру/HUD

    Minimap m_minimap;
    Survey_Map::Store m_survey_maps;
    struct Chart_Trade_Request {
        std::shared_ptr<const World_Generator> world;
        uint64_t generation=0,trader_id=0,panel_generation=0,trade_token=0;
        int slot=-1;
        bool heathwatch=false,shift=false,cancelled=false;
        std::future<std::optional<glm::ivec3>> result;
    };
    Chart_Trade_Request m_chart_trade_request;
    void begin_chart_trade(int slot,bool shift);
    void poll_chart_trade();
    struct Rift_Lens_Request {
        std::shared_ptr<const World_Generator> world;
        uint64_t generation=0;
        std::future<std::optional<glm::ivec3>> result;
    };
    Rift_Lens_Request m_rift_lens_request;
    void request_rift_lens();
    void poll_rift_lens();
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
    std::vector<Beacon_Beam::Segment> m_beacon_views;
    unsigned m_beacon_effect_mask=0;
    void tick_beacons();
    void load_item_frames();
    void tick_item_frame_support();
    bool use_item_frame(glm::vec3 eye,glm::vec3 look,Block_Types held,bool right,bool left);
    Armor_Stands m_armor_stands;
    void load_armor_stands();
    bool use_armor_stand(glm::vec3 eye,glm::vec3 look,Block_Types held,bool right,bool left);
    Row_Boats m_row_boats;
    size_t m_row_boat_scan=0;
    void load_row_boats();
    void refresh_row_boat_residents(bool allow_boarding);
    bool boat_resident_fits(uint64_t id,glm::vec3 seat,float heading)const;
    bool boat_animal_fits(uint64_t id,glm::vec3 seat,float heading)const;
    bool release_row_boat_resident(size_t index);
    void dismount_row_boat(bool find_exit);
    std::optional<Row_Boats::Cell> boat_cell(glm::ivec3 at) const;
    bool boat_rider_fits(glm::vec3 feet) const;
    bool use_row_boat(glm::vec3 eye,glm::vec3 look,Block_Types held,bool right,bool left);
    Rail_Carts m_rail_carts;
    size_t m_rail_cart_scan=0;
    void refresh_rail_cart_residents(bool allow_boarding);
    bool rail_animal_fits(uint64_t id,glm::vec3 seat,unsigned heading)const;
    bool release_rail_cart_resident(size_t index);
    void dismount_rail_cart(bool find_exit);
    void load_rail_carts();
    bool use_rail_cart(glm::vec3 eye,glm::vec3 look,Block_Types held,bool right,bool left);
    void attachment_arrival_notice(std::vector<glm::ivec3> ladders,std::vector<glm::ivec3> flowers);
    void block_change_tick_notice(glm::ivec3 p,std::optional<Logic_Manager::Previous_Block> previous);
    bool m_crypt_menu=false,m_crypt_atlas=false,m_crypt_confirm=false,m_crypt_menu_error=false;
    std::size_t m_crypt_atlas_entry=1;
    std::uint64_t m_crypt_menu_revision=0;
    std::string m_crypt_menu_feedback;
    enum class Notebook_Tab { None, Recipes, Advancements };
    Notebook_Tab m_notebook_tab=Notebook_Tab::None;
    Advancements::Ledger m_advancements;
    Recipe_Knowledge::Ledger m_recipe_knowledge;
    Recipe_Discovery::Stock m_recipe_discovery_stock{};
    bool m_recipe_discovery_seen=false;
    void learn_inventory_recipes() noexcept;
    bool m_workbench_recipe_book=false;
    glm::ivec3 m_workbench_recipe_anchor{};
    std::uint64_t m_workbench_recipe_chunk_instance=0;
    std::optional<std::uint64_t> workbench_recipe_owner() const;
    void learn_crafted_recipe(const Recipe* recipe) noexcept;
    Recipe_Craft_Policy craft_policy() const noexcept;
    Recipe_Craft_Notice craft_notice() noexcept;
    Rift_Advancement::Glide_Run m_advancement_glide;
    std::vector<std::size_t> m_recipe_matches;
    std::size_t m_recipe_page=0,m_advancement_page=0;
    std::string m_recipe_query;
    void refresh_recipe_matches();
    bool arrange_notebook_recipe();
    void edit_recipe_search(const Simulation_Ui_Action_Inbox::Action& action);
    bool milestone_actor_active() const noexcept;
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
    Simulation_Tps_Window m_simulation_tps; // simulation owner only

    std::atomic_bool m_is_running;
    bool m_is_shutdown{false};
    Frame_Clock m_frame_clock;
    float m_delta_time;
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
    OptiCraft::Vulkan::Vulkan_Chunk_Capture m_vulkan_chunk_capture;
    using Render_Frame_Exchange = Game_Render_Frame_Exchange<Game_Frame_Exchange::Handle,
        World_Frame_Exchange::Handle, Entity_Frame_Exchange::Handle,
        OptiCraft::Vulkan::PreparedChunkExchange::Handle>;
    Render_Frame_Exchange m_render_frame; // graphics acquires only the completed owner step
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
    void apply_inventory_drag(const Simulation_Ui_Action_Inbox::Action& action);
    void apply_container_drag(const Simulation_Ui_Action_Inbox::Action& action);
    void update_frontend_drag(bool container);
    static std::optional<size_t> inventory_drag_index(int id) noexcept;
    void apply_inventory_release(const Simulation_Ui_Action_Inbox::Action& action);
    void apply_container_click(const Simulation_Ui_Action_Inbox::Action& action);
    void apply_container_scroll(const Simulation_Ui_Action_Inbox::Action& action);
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
    void sync_thorn_crown(bool pay_transition=true);
    void tick_player_actions(float dt);
    bool handle_broken_block(Broken_Block_Event& event);
    bool flush_broken_block_effects() noexcept;
    Deferred_Break_Effects::Result check_broken_neighbor(glm::ivec3 origin,int index,bool allow_drops);
    void retry_deferred_break_effects() noexcept;
    void apply_combat_damage(int damage,std::optional<glm::vec3> toward_attacker={},
                             std::optional<Potion_Info> projectile_effect={},
                             Melee_Affliction affliction=Melee_Affliction::None,bool rime_slow=false,bool physical_arrow=false,
                             std::uint64_t body_contact=0,bool axe_strike=false,std::uint64_t pet_source=0);
    Player_Actions m_player_actions;
    bool try_priority_world_action(const Player_Actions::Input&, const Player_Actions::Held&);
    bool try_rift_watch(const Player_Actions::Input&,float entity_distance);
    void sync_rift_watch_victory() noexcept;
    bool try_flask_or_rod(const Player_Actions::Input&, const Player_Actions::Held&);
    bool try_festival_light(const Player_Actions::Input&,const Player_Actions::Held&);
    bool try_world_tool(const Player_Actions::Input&, const Player_Actions::Held&, float entity_distance);
    bool resolve_block_action(const Player_Actions::Input&, const Player_Actions::Held&, float entity_distance);
    bool apply_block_action_effects();
    Block_Types try_portal_action(const Player_Actions::Input&);
    void resolve_actor_action(const Player_Actions::Input&, float entity_distance, bool village_target,
                              bool holding_projectile, bool holding_egg, Block_Types portal_item);
    void publish_block_action_requests();

    // Когда фоновая запись PNG закончилась — сообщает в чат и освобождает снимок.
    void poll_iso_capture_result();
    void log_stats(const std::array<float,3>& player_position, std::size_t chunks_loaded);
    void reload_world(const std::string& generation_folder,Prepared_World_Data prepared);
    // Находится ли ТОЧКА ГЛАЗ игрока внутри жидкости. Проверяется именно камера,
    // а не ноги: стоя по пояс в воде экран синим не заливает.
    bool is_camera_underwater(const glm::vec3& eye) const;
    // Урожай: выпавшие предметы при сборе ростка и исчезновение дикой грядки.
    void handle_crop_harvest(const glm::ivec3& pos, Block_Types crop_block);

    // --- Чат и команды ----------------------------------------------------------
    Game_Chat m_chat;
    Simulation_Worker m_simulation_worker; // must be stopped before world/graphics destruction
    Checkpoint_Publication_Lane m_autosave_capture_lane; // parked CPU capture; separate from publication

public:
    void set_audio_volume(float v) { m_audio.setVolume(v); m_ambience.invalidate_pose(); }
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
    using World_Info = World_Catalog::World_Info;
    std::vector<World_Info> list_worlds() const;
    // Создаёт мир в новой папке и сразу загружает. seed_text пустой — случайный сид.
    // dimension — имя измерения (Dimension.h: overworld, superflat, single_biome, ...),
    // biome — имя биома (biome_name) для измерений single_biome*; для остальных игнорируется.
    bool create_world(const std::string& name, const std::string& seed_text, Game_Mode mode,
                      const std::string& generation_folder, const std::string& dimension,
                      const std::string& biome, std::string& error,bool hardcore=false,Hardcore_Rules::Tier hardcore_tier=Hardcore_Rules::Tier::Classic);
    bool load_world(const std::string& dir);
    bool save_world();                 // настройки, позиция игрока, изменённые чанки
    bool close_world_pending_events() const;
    bool close_world();                // сохранить и выгрузить (выход в меню)
    bool delete_world(const std::string& dir);
    bool is_world_loaded() const { return m_chunk_manager_ptr != nullptr; }
    // 0..1: сколько чанков вокруг игрока уже готово — для экрана загрузки.
    float get_world_load_progress() const;
    bool far_horizon_loading_ready() const;
    bool publish_loading_handoff();
    // Пока экран загрузки: принимает готовые чанки и дозапрашивает новые вокруг игрока.
    bool pump_world_loading();
    Minimap& minimap_for_commands();
    bool crypt_command(std::string_view sub,std::string& reply);
    bool expedition_command(std::string_view sub, std::size_t number, std::string& reply);
    bool minimap_item_allowed() const;
    bool minimap_dimension_waypoints(const std::string& dim,std::vector<Minimap::Marker>& out) const;
    const std::string& get_world_name() const { return m_world_session.settings().name; }

    // --- Интерфейс --------------------------------------------------------------
    glm::vec2 get_cursor_position() const;
    glm::ivec2 get_window_size() const;
    float get_scroll_delta() const { return m_input_ptr->get_scroll_delta(); }
    bool is_caret_visible() const;
    bool is_game_window_focused() const { return m_window_ptr->is_focused(); }
    // Экраны без игры за спиной (главное меню и т.д.) сначала очищают кадр.
    void clear_menu_frame();
    bool switch_to_opengl();
    bool initialize_opengl_resources();
    void apply_opengl_options();
    bool park_for_frontend_overlay() { return park_simulation_for_lifecycle(); }
    void render_pause_screen(const Hud_Screen& screen, int hovered,bool hardcore_death=false);
    bool has_presented_pause_screen(bool hardcore_death=false) const;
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
    void inventory_hotbar_swap(int index);
    void inventory_release();
    void inventory_change_page(int direction);
    void on_inventory_closed();
    void on_inventory_opened();
    Frontend_Panel_State::Snapshot frontend_panels() const noexcept { return m_frontend_panels.read(); }
    bool inventory_panel_open() const noexcept {return m_inventory_panel_open.load(std::memory_order_acquire);}
    bool is_container_open() const { return m_container_session.is_open() || m_villages.trade_open() || m_sign_edit.has_value() || m_book_edit.has_value(); }
    void draw_container_overlay(const Game_Frame_View& frame);
    void container_click(bool right);
    void container_release();
    void container_hotbar_swap(int index);
    void container_scroll(float wheel);
    bool handle_anvil_name_input();
    bool handle_sign_input();
    bool handle_book_input();
    void close_container();
    void validate_world_container();
    void detach_world_container();
    bool recover_detached_container_cursor() noexcept;

    // Режим игры (Creative/Survival) — переключается из меню настроек.
    Game_Mode get_game_mode() const { return m_game_mode; }
    std::string get_game_mode_name() const;
    bool is_spectator() const { return m_spectator; }
    Hardcore_Rules::State hardcore_state()const noexcept{return m_hardcore.load(std::memory_order_relaxed);}
    Hardcore_Rules::Tier hardcore_tier()const noexcept{return m_hardcore_tier.load(std::memory_order_relaxed);}
    bool is_hardcore()const noexcept{return Hardcore_Rules::enabled(hardcore_state());}
    bool hardcore_dead()const noexcept{return Hardcore_Rules::dead(hardcore_state());}
    // World owner only: the source transaction already delivered death inventory.
    bool death_return_pending()const noexcept{return m_world_session.settings().death_return_pending;}
    bool hardcore_awaiting_choice()const noexcept{return hardcore_state()==Hardcore_Rules::State::Dead;}
    bool acknowledge_hardcore_observation()noexcept{
        auto expected=Hardcore_Rules::State::Dead;
        return m_hardcore.compare_exchange_strong(expected,Hardcore_Rules::State::Observed,std::memory_order_acq_rel);
    }
    // Выставляет режим: Survival (без полёта), Creative (полёт с коллизиями) или наблюдатель
    // (spectator=true — Creative с полётом сквозь блоки).
    void apply_game_mode(Game_Mode mode, bool spectator);
    void toggle_game_mode();
    // F1: Survival → Creative → наблюдатель → Survival.
    void cycle_game_mode();

    // --- Настройки (меню) ------------------------------------------------------
    unsigned max_entity_cramming()const noexcept{return m_world_session.settings().game_rules.entity_cramming;}
    void set_max_entity_cramming(unsigned n)noexcept{if(World_Game_Rules::valid_cramming(n))m_world_session.settings().game_rules.entity_cramming=n;}
    unsigned random_tick_speed()const noexcept{return m_world_session.settings().game_rules.random_tick_speed;}
    void set_random_tick_speed(unsigned speed)noexcept{if(World_Game_Rules::valid_speed(speed))m_world_session.settings().game_rules.random_tick_speed=speed;}
    bool game_rule(World_Game_Rules::Rule rule)const noexcept{return m_world_session.settings().game_rules.enabled(rule);}
    void set_game_rule(World_Game_Rules::Rule rule,bool enabled)noexcept{
        m_world_session.settings().game_rules.set(rule,enabled);
        if(rule==World_Game_Rules::Rule::Tile_Drops&&m_dropped_items_ptr)m_dropped_items_ptr->set_tile_drops(enabled);
    }
    int get_difficulty() const { return m_active_difficulty.load(std::memory_order_relaxed); }
    void set_difficulty(int value) {m_active_difficulty.store(Hardcore_Rules::difficulty(hardcore_state(),value,hardcore_tier()),std::memory_order_relaxed);}
    // Only the simulation owner calls this; the frontend publishes an atomic option.
    void apply_difficulty_policy(){const bool p=Difficulty_Rules::is_peaceful(get_difficulty());if(m_mobs.peaceful_mode()!=p)m_mobs.set_peaceful_mode(p);}
    int get_render_distance() const { return m_options.render_distance; }
    void set_render_distance(int chunks);
    int get_effective_visual_distance() const;
    int get_cpu_interaction_radius() const;

    // Дальность по высоте: 0 = «Авто» (считается от горизонтальной), иначе полуширина в чанках.
    int get_vertical_distance_setting() const { return m_options.vertical_distance_setting; }
    void set_vertical_distance_setting(int value);
    int get_effective_vertical_distance() const;
    float get_chunk_fade_seconds() const { return m_options.chunk_fade_seconds; }
    void set_chunk_fade_seconds(float seconds);
    int get_aa_mode() const { return m_options.aa_mode; }
    void set_aa_mode(int mode);
    float get_film_grain() const { return m_options.film_grain; }
    void set_film_grain(float value);
    int get_vignette_level() const { return m_options.vignette_level; }
    void set_vignette_level(int level);
    bool get_meshlet_renderer_enabled() const {
        // Renderer can disable the experimental path at runtime after an allocation/capacity
        // failure. Report its actual state so the Options UI and saved value never become stale.
        return m_window_ptr && m_window_ptr->has_opengl() && m_renderer_ptr
            ? m_renderer_ptr->is_meshlet_renderer_enabled() : m_options.meshlet_renderer_enabled;
    }
    int get_gpu_backend_mode() const { return m_options.gpu_backend_mode; }
    bool is_gpu_compatibility_mode() const {
        return m_renderer_ptr && m_renderer_ptr->is_gpu_compatibility_mode();
    }
    void set_gpu_backend_mode(int mode);
    bool is_meshlet_renderer_available() const;
    void set_meshlet_renderer_enabled(bool enabled);
    int get_flora_distance() const { return m_options.flora_distance; }
    void set_flora_distance(int chunks);
    float get_mouse_sensitivity() const { return m_input_ptr->get_mouse_sensitivity(); }
    void set_mouse_sensitivity(float value);
    int get_gui_scale_setting() const { return m_options.gui_scale_setting; }
    void set_gui_scale_setting(int value);
    void cycle_language();   // следующий язык из assets/lang, сохраняется в options.txt
    void save_settings() const { save_options(); }
    bool diagnostic_wal_enabled() const noexcept {return m_options.diagnostic_wal_enabled;}
    bool diagnostic_wal_failed() const noexcept {return m_diagnostic_wal.failed();}
    void set_diagnostic_wal_enabled(bool enabled) noexcept {
        if(m_options.diagnostic_wal_enabled!=enabled)m_diagnostic_wal.reset();
        m_options.diagnostic_wal_enabled=enabled;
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
    void tick_copper_logic(float dt);
    void publish_entity_frame();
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
    bool is_chat_open() const { return m_chat.is_open(); }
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
    std::string_view weather_name()const noexcept{return m_weather.thundering()?"thunder":m_weather.get_weather()==Weather::Rain?"rain":m_weather.get_weather()==Weather::Cloudy?"cloudy":"clear";}
    void set_weather(Weather weather){m_lightning.reset();m_weather.set_weather(weather);}
    bool set_thunderstorm(){
        if(m_world_session.settings().dimension!="overworld")return false;
        m_lightning.reset();m_weather.set_thunder();return true;
    }
    int get_day_time_ticks() const;
    void set_day_time_ticks(int ticks);
    void add_day_time_ticks(int ticks);
    float get_tick_speed() const { return m_tick.speed(); }
    void set_tick_speed(float speed) { m_tick.set_speed(speed); }
    int kill_all_mobs() { return m_mobs.kill_all(m_dropped_items_ptr.get()); }
    void kill_player();
    void goto_spawn() { teleport_player(m_spawn_position); }
    void toggle_fly() { m_player_ptr->toggle_flying(); }
    void set_game_mode(Game_Mode mode);
    // Возвращает, сколько предметов реально влезло в инвентарь (только Survival).
    int give_item(Block_Types type, int count);
    bool enchant_held_item(int level);
    bool set_block_at(int x, int y, int z, Block_Types type, uint8_t meta=0);
    std::optional<Block_Types> inspect_block_at(int x,int y,int z) const;
    uint8_t inspect_block_meta_at(int x,int y,int z) const;
    std::optional<uint8_t> inspect_wire_flat_arms_at(int x,int y,int z) const;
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
    enum class Blast_Source { Other, Stock_Queued, Bed, Mob };
    bool detonate(const glm::ivec3& center, float radius, float max_damage = 14.f,
                  Blast_Source source=Blast_Source::Other);
    const std::string& get_dimension_name() const { return m_world_session.settings().dimension; }
    bool is_portal_build_pending() const { return m_portal_transit.command().has_value(); }
    const std::string& pending_portal_build_type() const { return m_portal_transit.command_type(); }
    int summon_aquatic(Aquatic::Kind kind,int count) { return m_chunk_manager_ptr && m_world_session.settings().dimension=="overworld" ? m_mobs.summon_aquatic(kind,count,get_player_position(),*m_chunk_manager_ptr) : 0; }
    int summon_pigs(int count) { return m_mobs.summon_pigs(count, get_player_position()); }
    int summon_cows(int count) { return m_mobs.summon_cows(count, get_player_position()); }
    int summon_horses(int count) { return m_mobs.summon_horses(count, get_player_position()); }
    int summon_storm_horses(int count) { return m_mobs.summon_horses(count,get_player_position(),Equine::Kind::Storm); }
    int summon_chickens(int count) { return m_mobs.summon_chickens(count,get_player_position()); }
    int summon_sheep(int count) { return m_mobs.summon_sheep(count, get_player_position()); }
    int summon_zombies(int count,bool young=false) { return m_mobs.summon_zombies(count,get_player_position(),young); }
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
