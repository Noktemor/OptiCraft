#ifndef OPTICRAFT_WORLD_GENERATOR_H
#define OPTICRAFT_WORLD_GENERATOR_H
#include "mobs/Village_Watch.h"
#include "world/generation/OpenSimplex_FP32.h"
#include "world/generation/Gpu_Dimension_Data.h"
namespace Worldgen_FP32 {class Dimensions;}
#include "world/generation/Layers_FP32.h"

#include "utils/configs/Config_World.h"
#include "world/blocks/Block_Types.h"
#include "world/dimensions/Dimension.h"
#include "OpenSimplex2S.h"
#include "math/Fast_Rng.h"
#include "world/generation/Cave_Network.h"
#include "world/generation/River_Network.h"
#include "world/generation/Structure_Placement.h"
#include "world/generation/Structure_Silhouette.h"
#include "world/generation/Gpu_Worldgen_Data.h"
#include "world/generation/Gpu_Climate_Data.h"
#include "world/generation/Ridge_Height_Prefetch.h"
#include "world/generation/Gpu_Layer_Data.h"
#include "world/generation/Gpu_Material_Result.h"

#include <array>
#include <memory>
#include <optional>
#include <stop_token>
namespace Chunk_Residency {struct Far_Sky_Frame;struct Far_Settlement_Frame;struct Far_Entrance_Tile;}

#include <cstdint>
#include <random>
#include <string>
#include <vector>

class Chunk;
class Chunk_Block_Grid;
class Generation_Overlay;
class Gpu_Owned_Worldgen_Input;
namespace Gpu_Template_Overlay { class Packet; }
struct Gpu_Owned_Worldgen_Identity;

// Биомы теперь идентифицируются числом, а не строкой. Раньше find_biome/get_surface_block
// сравнивали std::string(b.name) == "Forest" — это конструировало временную строку на каждый
// блок и на каждый из 23 биомов в цикле. Enum убирает и аллокации, и сравнения строк.
enum class Biome_Id : uint8_t {
    Ocean = 0,
    Shallow_Water,
    Beach,
    Plains,
    Forest,
    Birch_Forest,
    Taiga,
    Jungle,
    Savanna,
    Desert,
    Stone_Desert,
    Steppe,
    Tundra,
    Ice_Fields,
    Mountains,
    High_Mountains,
    Plateau,
    Slime,
    Solar,
    Sky,
    Underground,
    Deep_Underground,
    Flooded_Underground,
    // Реалистичные дополнительные наземные и морские экосистемы.
    Temperate_Rainforest,
    Swamp,
    Mangrove_Swamp,
    Cherry_Grove,
    Beech_Forest,
    Aspen_Grove,
    Meadow,
    Shrubland,
    Badlands,
    Cold_Desert,
    Snowy_Taiga,
    Alpine_Meadow,
    Cold_Ocean,
    Warm_Ocean,
    Coral_Reef,
    Mushroom_Fields,
    Count
};

const char* biome_name(Biome_Id id);
// Биом по имени из biome_name(); неизвестное имя → Plains.
Biome_Id biome_from_name(const std::string& name);
// Биомы, которые можно выбрать для мира из одного биома (наземные, без воды и подземных).
const std::vector<Biome_Id>& selectable_single_biomes();

struct World_Sample {
    // Шесть климатических параметров BiomeTree.
    double temperature = 0.0;
    double humidity = 0.0;
    double continentalness = 0.0; // [-1, +1]
    double erosion = 0.0;
    double weirdness = 0.0;
    double depth = 0.0;           // относительно сгенерированной поверхности

    // Сигналы рельефа/связности — это условия, а не измерения BiomeTree.
    double surface_height = 0.0;
    double mountainness = 0.0;
    double cave_density = 0.0;
    double water_connection = 0.0;
    double surface_connection = 0.0;
    double slope = 0.0;           // перепад высоты с соседними колонками, в блоках

    int world_x = 0;
    int world_y = 0;
    int world_z = 0;
    bool near_ocean = false;
    bool sky_anchor_valid = false;
};

class World_Generator {
public:
    struct Prepared_Column; // Immutable shared context for parallel per-chunk filling.
    explicit World_Generator(const std::string& generation_folder = "Classic",
                             uint32_t seed = Config::seed,
                             Dimension_Id dimension = Dimension_Id::Overworld);
    ~World_Generator();

    World_Generator(const World_Generator&) = delete;
    World_Generator& operator=(const World_Generator&) = delete;

    void set_generation_folder(const std::string& generation_folder);
    const std::string& get_generation_folder() const { return m_generation_folder; }
    uint32_t get_seed() const { return m_seed; }
    bool autonomous_base_supported(std::span<const int> levels) const noexcept {
        return m_generation_algorithm==4 && (m_dimension->id<Dimension_Id::Count) && !levels.empty() &&
            std::all_of(levels.begin(),levels.end(),[](int y){return y>=Config::world_min_chunk_y&&y<=Config::world_max_chunk_y;});
    }
    bool export_gpu_dimension_tables(Gpu_Dimension_Data& data) const {
        auto climate=std::make_unique<Gpu_Climate_Tables>();
        return export_gpu_climate_tables(*climate)&&data.build(m_noise_environment.get(),m_terrain.gradients.get(),m_caves.gradients.get(),*climate,*m_dimension);
    }
    uint32_t get_generation_algorithm() const noexcept {return m_generation_algorithm;}
    uint32_t ridge_ore_seed() const noexcept {return m_fp32_material.ridgeOreSeed();}
    bool uses_ridge_noise() const noexcept {return m_generation_algorithm==5 || uses_layered_ridge();}
    // Configure before chunk workers start; Game restores this from world.json.
    bool uses_layered_ridge() const noexcept {return m_generation_algorithm>=6;}
    void set_generation_algorithm(uint32_t version);
    void set_hydrology_revision(uint32_t revision);
    uint32_t get_hydrology_revision() const noexcept {return m_hydrology_revision;}
    void set_classic_landmarks(bool enabled);
    void set_jungle_shrine_puzzles(bool enabled) noexcept {m_jungle_shrine_puzzles=enabled;}
    bool jungle_shrine_puzzles_enabled() const noexcept;
    void set_ocean_salvage_halls(bool enabled) noexcept {m_ocean_salvage_halls=enabled;}
    bool ocean_salvage_halls_enabled() const noexcept;
    void set_bastion_foundry(bool enabled) noexcept {m_bastion_foundry=enabled;}
    bool bastion_foundry_enabled() const noexcept;
    std::shared_ptr<const Bastion_Foundry::Plan> bastion_foundry_in_cell(int cell_x,int cell_z) const;
    bool jungle_shrine_clue_at(int x,int y,int z) const;
    void set_stone_borer_nests(bool enabled) noexcept { m_stone_borer_nests=enabled; }
    bool stone_borer_nests_enabled() const noexcept;
    void set_rift_shrines(bool enabled) noexcept { m_rift_shrines=enabled; }
    bool rift_shrines_enabled() const noexcept;
    void set_rift_well_rooms(bool enabled) noexcept {m_rift_well_rooms=enabled;}
    bool rift_well_rooms_enabled() const noexcept {return m_rift_well_rooms&&rift_shrines_enabled();}
    bool rift_well_chest_at(int x,int y,int z) const;
    std::optional<glm::ivec3> locate_rift_shrine(int x,int z) const;
    void set_heathwatch_landmarks(bool enabled);
    bool heathwatch_landmarks_enabled() const noexcept;
    void set_snow_refuges(bool enabled);
    bool snow_refuges_enabled() const noexcept;
    void set_desert_cisterns(bool enabled);
    bool desert_cisterns_enabled() const noexcept;
    void set_mine_broods(bool enabled) noexcept { m_mine_broods=enabled; }
    bool mine_broods_enabled() const noexcept;
    // Candidate anchors only. The gameplay owner checks loaded, unchanged web and approach.
    std::vector<glm::ivec3> nearby_mine_broods(int x,int y,int z,int radius) const;
    std::optional<glm::ivec3> dry_cistern_entrance_in_region(int cx,int cz) const;
    std::vector<glm::ivec3> nearby_snow_refuge_residents(int x,int y,int z,int radius) const;
    // Измерение (а значит и режим рельефа: Noise / Flat / Void, см. Dimension.h).
    Dimension_Id get_dimension_id() const { return m_dimension->id; }
    const Dimension_Info& get_dimension() const { return *m_dimension; }
    void set_dimension(Dimension_Id dimension) { m_dimension = &get_dimension_info(dimension); }
    // Биом для измерений с single_biome (остальные его игнорируют).
    void set_biome(Biome_Id biome) { m_biome = biome; }
    Biome_Id get_biome() const { return m_biome; }
    // Точка появления игрока: для обычного рельефа — сама колонка (x, z) и её высота.
    // Для измерения без земли — ближайший парящий остров к (x, z); x и z при этом меняются.
    // Возвращает Y верхнего блока, на котором стоять (0 — островов не нашлось).
    int find_spawn_surface(int& x, int& z) const;
    // Ключ хранения чанков этого измерения (для Chunk_Manager::set_world_storage).
    std::string get_storage_key() const { return m_dimension->storage_key(m_generation_folder); }
    static constexpr int sea_level() { return 63; }

    int get_height(int world_x, int world_z) const;
    // Может ли декорирование вообще изменить этот чанк. false — ни одна из колонок, чьи декорации
    // попадают в чанк (с нахлёстом), не доходит до его высот: цикл по ним можно пропустить целиком.
    bool may_decorate_chunk(int chunk_x, int chunk_y, int chunk_z) const;
    // Existing finalization stage: apply immutable settlement plans clipped to this chunk.
    void place_villages_in_chunk(Generation_Overlay& chunk) const;
    void place_dungeons_in_chunk(Generation_Overlay& chunk) const;
    void place_rift_shrines_in_chunk(Generation_Overlay& chunk) const;
    void place_mines_in_chunk(Generation_Overlay& chunk) const;
    void place_temples_in_chunk(Generation_Overlay& chunk) const;
    void place_oceans_in_chunk(Generation_Overlay& chunk) const;
    void place_fortresses_in_chunk(Generation_Overlay& chunk) const;
    void place_nether_features_in_chunk(Generation_Overlay& chunk) const;
    void place_giant_mushrooms_in_chunk(Generation_Overlay& chunk) const;
    void place_ice_spires_in_chunk(Generation_Overlay& chunk) const;
    void place_overworld_fossils_in_chunk(Generation_Overlay& chunk) const;
    void place_lily_pads_in_chunk(Generation_Overlay& chunk) const;
    void place_double_flowers_in_chunk(Generation_Overlay& chunk) const;
    void place_double_grass_in_chunk(Generation_Overlay& chunk) const;
    void place_clay_beds_in_chunk(Generation_Overlay& chunk) const;
    void place_sandstone_beds_in_chunk(Generation_Overlay& chunk) const;
    void place_end_chorus_in_chunk(Generation_Overlay& chunk) const;
    void place_end_city_in_chunk(Generation_Overlay& chunk) const;
    bool end_city_chest_at(int x,int y,int z) const;
    void set_village_night_watch(bool enabled) noexcept {m_village_night_watch=enabled;}
    bool village_night_watch_enabled() const noexcept;
    std::optional<Village_Watch::Site> village_watch_street(glm::ivec3 position) const;
    void set_marsh_hut_residents(bool enabled) noexcept {m_marsh_hut_residents=enabled;}
    bool marsh_hut_residents_enabled() const noexcept;
    std::optional<glm::ivec3> nearby_marsh_hut_home(glm::ivec3 position) const;
    void set_rift_pass_routes(bool enabled) noexcept {m_rift_pass_routes=enabled;}
    bool rift_pass_routes_enabled() const noexcept;
    std::shared_ptr<const Rift_Pass_Route::Plan> rift_pass_in_tile(int tx,int tz) const;
    bool rift_pass_cache_at(int x,int y,int z) const;
    void place_rift_pass_routes_in_chunk(Generation_Overlay& overlay) const;
    void place_nether_structures_in_chunk(Generation_Overlay& chunk) const;
    uint32_t rift_chest_kind(int x,int y,int z) const;
    bool nether_chest_at(int x,int y,int z,bool* waystation=nullptr) const;
    std::optional<std::pair<glm::ivec3,bool>> nether_watch_origin(int x,int y,int z) const;
    // Эти запросы не создают чанков и не читают данные GPU/CPU мира.
    [[nodiscard]] std::shared_ptr<const Dungeon_Plan> expedition_dungeon(int cell_x,int cell_z) const;
    bool dungeon_chest_at(int x,int y,int z) const;
    bool mine_chest_at(int x,int y,int z) const;
    std::optional<Temple_Chest_Info> temple_chest_info(int x,int y,int z) const;
    bool temple_chest_at(int x,int y,int z) const { return temple_chest_info(x,y,z).has_value(); }
    bool ocean_chest_at(int x,int y,int z,bool* survey=nullptr,bool* salvage=nullptr) const;
    std::optional<glm::ivec3> ocean_jelly_origin(int x,int y,int z) const;
    std::optional<glm::ivec3> locate_ocean_landmark(int x,int z) const;
    std::optional<glm::ivec3> locate_heathwatch_landmark(int x,int z) const;
    std::vector<glm::ivec3> nearby_heathwatch_spawners(int x,int y,int z,int radius) const;
    bool fortress_chest_at(int x,int y,int z) const;
    std::vector<glm::ivec3> nearby_dungeon_spawners(int x,int z,int radius) const;
    Block_Types get_block(int world_x, int world_y, int world_z) const;
    void decorate_column(Generation_Overlay& chunk, int world_x, int world_z) const;
    bool is_solid(int world_x, int world_y, int world_z) const;

    // Пакетная генерация целого чанка. Главный источник ускорения: все 2D-поля
    // (климат, рельеф, высота поверхности, биом) считаются ОДИН раз на колонку —
    // 32x32 = 1024 раза вместо 32768, а связность пещер — один раз на ячейку 16^3
    // вместо одного раза на воксель. Результат идентичен поблочному get_block.
    void generate_chunk(Chunk_Block_Grid& blocks,
                        int chunk_x, int chunk_y, int chunk_z) const;
    // Генерирует несколько чанков одного X/Z-столбца одним проходом. Общие 2D-данные
    // (климат, высота, наклон, биом и маркер деревни) вычисляются один раз на весь столбец.
    // Входные Chunk* должны принадлежать одной колонке X/Z; чанки могут отсутствовать по Y.
    void generate_chunk_column(const std::vector<Chunk*>& chunks) const;
    // Prepare shared X/Z-only fields once, then generate individual Y levels concurrently.
    std::shared_ptr<Prepared_Column> prepare_chunk_column(
        int chunk_x, int chunk_z, const std::vector<int>& chunk_ys) const;
    // Immutable 32x32 height field already computed for this column. The pointer stays valid
    // while the caller holds the Prepared_Column shared_ptr. nullptr for non-ground/noise worlds.
    // Reuse it for the first skylight pass instead of recalculating OpenSimplex2S for every Y chunk.
    const uint32_t* resolved_gpu_base(const std::shared_ptr<Prepared_Column>& prepared, size_t index) const;
    const int* prepared_terrain_heights(const std::shared_ptr<Prepared_Column>& prepared) const;
    std::optional<std::array<uint32_t,32>> prepared_overlay_cave_mask(
        const std::shared_ptr<Prepared_Column>& prepared,size_t index) const;
    void generate_prepared_chunk(const std::shared_ptr<Prepared_Column>& prepared,
                                 size_t index, Chunk_Block_Grid& output) const;
    // Variant used by the streaming manager: also initialize per-Y metadata while the
    // voxel buffer is already hot, avoiding a second unpack/scan after generation.
    void generate_prepared_chunk(const std::shared_ptr<Prepared_Column>& prepared,
                                 size_t index, Chunk& chunk) const;

    // GPU-assisted underground materials (legacy GL/Vulkan) or prepared base voxels (Vulkan).
    // Main thread extracts inputs and validates results before publishing build tasks.
    // CPU owns region generation, surface/mantle choices, sky islands, structures, light and saves.
    bool extract_gpu_material_columns(const std::shared_ptr<Prepared_Column>& prepared,
        std::array<Gpu_Material_Column, Config::chunk_size * Config::chunk_size>& out,
        std::vector<int>& chunk_ys, std::vector<size_t>& original_indices,
        int& chunk_x, int& chunk_z) const;
    bool extract_gpu_base_region(const std::shared_ptr<Prepared_Column>& prepared,
        const std::vector<size_t>& indices, std::array<Gpu_Material_Column,1024>& columns,
        Gpu_Base_Region& region) const;
    bool adopt_gpu_base(const std::shared_ptr<Prepared_Column>& prepared,
        const std::vector<size_t>& indices, std::vector<uint32_t>&& materials) const;
    // Exact one-level regional and structure preparation for certified GPU generation.
    // Does not build a CPU Chunk or read back base IDs; light is a separate input.
    // On refusal, output is unchanged. May perform expensive CPU region generation.
    bool prepare_owned_gpu_input(int chunk_x,int chunk_y,int chunk_z,
                                 Gpu_Owned_Worldgen_Input& output,bool fp32Oracle=false,bool preferCpuRegion=false) const;
    // Share regional terrain preparation across up to nine distinct Y levels.
    // All-or-nothing output, in request order; each result is a standalone certified input.
    bool prepare_owned_gpu_column(int chunk_x,int chunk_z,const std::vector<int>& ys,
                                  std::vector<Gpu_Owned_Worldgen_Input>& output,bool fp32Oracle=false,bool preferCpuRegion=false) const;
    bool owned_gpu_identity_current(const Gpu_Owned_Worldgen_Identity& identity) const;
    bool hybrid_gpu_level_supported(int chunk_y) const noexcept;
    // Worker-only village pass: no terrain/base readback. Plan order matches the CPU overlay.
    bool export_gpu_village_overlay(int cx,int cy,int cz,Gpu_Template_Overlay::Packet& out) const;
    bool export_gpu_noise_tables(Gpu_Noise_Tables& out) const;
    bool export_gpu_cave_seed_tables(Gpu_Noise_Tables&,Gpu_Cave_Dispatch::Tables&) const;
    bool export_gpu_river_packet(int rx,int rz,Gpu_River_Dispatch::Packet& out) const;
    std::shared_ptr<const Gpu_River_Dispatch::CompactPacket> gpu_compact_river_region(int rx,int rz,bool ready_only=false) const;
    bool export_gpu_cave_batch(std::span<const Gpu_Cave_Dispatch::Coord> coords,Gpu_Cave_Dispatch::Batch& out) const;
    bool export_gpu_cave_packet(int chunk_x,int chunk_z,Gpu_Cave_Dispatch::Packet& out) const;
    bool export_gpu_climate_tables(Gpu_Climate_Tables& out) const;
    std::shared_ptr<Worldgen_Ridge::Height_Prefetch> ridge_height_prefetch()const noexcept{return m_ridge_height_prefetch;}
    void offer_ridge_height_region(int rx,int rz)const;
    bool ridge_height_region_needed(int rx,int rz)const;
    bool river_region_ready_for_forecast(int rx,int rz)const;
    void verify_ridge_height_candidate()const;
    // Diagnostic CPU reference, not an authoritative publication certificate.
    bool export_gpu_climate_reference(int chunk_x,int chunk_z,
        std::array<Gpu_Climate_Dispatch::Terrain,Gpu_Climate_Dispatch::columns>& out) const;
    // Diagnostic surface/upper mantle reference, independent of river/cave/overlay.
    bool export_gpu_layer_push(int chunk_x,int chunk_z,Gpu_Layer_Dispatch::Push& out) const;
    bool export_gpu_layer_reference(int chunk_x,int chunk_z,
        std::array<Gpu_Layer_Dispatch::Layer,Gpu_Layer_Dispatch::columns>& out) const;
    bool adopt_gpu_materials(const std::shared_ptr<Prepared_Column>& prepared,
                             const std::vector<size_t>& original_indices,
                             std::vector<uint32_t>&& materials,
                             Gpu_Material_Result::Encoding encoding) const;


    // Быстрая проверка "может ли в этом чанке вообще что-то быть": если весь
    // столбец пород лежит ниже чанка, а вода — тем более, чанк гарантированно
    // пустой и его не надо ни генерировать, ни мешить.
    // For a column being generated across multiple Y levels, this conservative ceiling
    // can be computed once and passed to chunk_is_definitely_air. INT_MAX means the
    // large village templates must not be culled by terrain-only estimates.
    int conservative_column_air_ceiling(int chunk_x, int chunk_z) const;
    bool chunk_is_definitely_air(int chunk_x, int chunk_y, int chunk_z,
                                 std::optional<int> cached_air_ceiling = std::nullopt) const;

    // Regional cave/hydrology data can take far longer than the per-column voxel fill.
    // Chunk_Manager uses these non-blocking probes to route cold columns through its
    // preparation queue before they enter the latency-sensitive chunk workers.
    static constexpr uint8_t kRegionPartCaves = 1u;
    static constexpr uint8_t kRegionPartRivers = 2u;
    uint8_t generation_region_parts_for_layer(int chunk_y)const noexcept;
    uint8_t generation_region_missing_parts_at(int chunk_x,int chunk_z,uint8_t requested=3)const;
    uint8_t generation_region_missing_parts_for_chunk(int chunk_x, int chunk_z,uint8_t requested=3) const;
    bool generation_region_ready_for_chunk(int chunk_x, int chunk_z) const;
    void prewarm_generation_region_parts_for_chunk(int chunk_x, int chunk_z, uint8_t parts,bool region_required=false) const;
    void prewarm_generation_region_for_chunk(int chunk_x, int chunk_z) const;
    void trace_generation_cache_usage() const {
        if(m_river_network)m_river_network->trace_cache_usage();
        if(m_cave_network)m_cave_network->trace_cache_usage();
    }
    // Only deterministic, unleased cache data; never modifies world state.
    size_t release_unused_generation_regions() const {
        size_t released = 0;
        if (m_cave_network) released += m_cave_network->release_unused_regions();
        if (m_river_network) released += m_river_network->release_unused_regions();
        return released;
    }

    World_Sample sample(int world_x, int world_y, int world_z) const;
    World_Sample sample_with_connections(int world_x, int world_y, int world_z,
                                         double water_connection,
                                         double surface_connection) const;
    std::string get_biome_name(int world_x, int world_y, int world_z) const;
    int get_nether_biome(int world_x,int world_z) const;

    // Биом в точке — тот же, что показывает F3 и что используют спавн мобов.
    Biome_Id biome_id(int world_x, int world_y, int world_z) const;
    // Plant palettes use the surface climate, not cave-region residency.
    Biome_Id surface_biome_id(int world_x, int world_z) const;
    // Uncarved natural surface for render-only distant LOD, no cave/structure generation.
    std::pair<int,Block_Types> surface_visual_sample(int world_x,int world_z,int footprint=1) const;
    // Bounded regional worker query, not an authoritative chunk or cave build.
    // Water returns its surface block Y, rather than the underlying terrain.
    std::pair<int,Block_Types> surface_visual_hydro_sample(int world_x,int world_z,int footprint=1) const;
    std::shared_ptr<const Chunk_Residency::Far_Sky_Frame> surface_visual_sky(int center_x,int center_z,int half_columns,std::stop_token stop={},std::shared_ptr<const Chunk_Residency::Far_Sky_Frame> previous={}) const;
    std::shared_ptr<const Chunk_Residency::Far_Settlement_Frame> surface_visual_settlements(int center_x,int center_z,int half_columns,std::stop_token stop={}) const;
    std::shared_ptr<const Chunk_Residency::Far_Settlement_Frame> surface_visual_landmarks(int center_x,int center_z,int half_columns,
        const std::shared_ptr<const Chunk_Residency::Far_Settlement_Frame>& base,std::stop_token stop={}) const;
    std::optional<std::array<int,5>> surface_visual_tree(int x,int z,int span) const;
    std::shared_ptr<const Chunk_Residency::Far_Entrance_Tile> surface_visual_entrances(int cx,int cz,std::stop_token stop={}) const;
    // Optional approximate distant above-ground structure visual, not a generated block or persistence record.
    Structure_Silhouette::Column structure_silhouette(int cx,int cz) const;
    // Non-blocking variant: empty while required regional cave data is unavailable.
    std::optional<Biome_Id> try_biome_id(int world_x, int world_y, int world_z) const;
    // Ready-only hydrology probe; no synchronous region generation.
    std::optional<bool> try_inland_water(int x,int y,int z) const {
        if(!m_dimension->rivers||!m_river_network)return false;
        auto c=m_river_network->try_column_at(x,z);if(!c)return {};
        return (c->river||c->lake)&&y>c->bed&&y<=c->water;
    }
    bool cave_at(int world_x, int world_y, int world_z) const;

private:
    struct Noise_Field {
        OpenSimplexEnv* environment = nullptr;
        std::unique_ptr<OpenSimplexGradients, decltype(&freeOpenSimplexGradients)> gradients{nullptr, &freeOpenSimplexGradients};

        bool ridge=false;
        Noise_Field() = default;
        Noise_Field(OpenSimplexEnv* env, long seed);
        double noise2(double x, double z) const;
        double noise3(double x, double y, double z) const;
    };

    // Всё, что зависит только от (x, z). Считается один раз и переиспользуется
    // для всех блоков колонки.
public:
    // Рельеф одной колонки: то, что нужно и полной Column, и построителям пещер/рек (им — только высота).
    // Публичный только ради потокового кэша в .cpp.
    struct Terrain_Point {
        int key_x = 0, key_z = 0;
        bool valid = false;
        double continentalness = 0.0;
        double erosion = 0.0;
        double mountainness = 0.0;
        double surface_height = 0.0;
        uint32_t epoch = 0;
    };

private:
    void place_double_vegetation_in_chunk(Generation_Overlay& chunk,bool grass) const;
    struct Subsurface_Coordinates {
        // The same X/Z multiplications are used by every Y in this column. Hoisted into
        // the immutable prepared column to avoid repeating them for every subsurface voxel.
        double ore_x = 0.0;
        double ore_z = 0.0;
    };

    struct Column {
        double temperature = 0.0;
        double humidity = 0.0;
        double continentalness = 0.0;
        double erosion = 0.0;
        double weirdness = 0.0;
        double mountainness = 0.0;
        double depth_parameter = 0.0;
        double surface_height = 0.0;
        double slope = 0.0;
        int    height = 0;            // floor(surface_height)
        Biome_Id biome = Biome_Id::Plains;
        bool   near_ocean = false;
        bool   valid = false;
        uint32_t epoch = 0;
        uint32_t stamp = 0;     // момент последнего использования (LRU в наборе)
        int    key_x = 0, key_z = 0;
    };

    // End island geometry depends on X/Z, not Y. Compute the island profile once
    // for a whole vertical slice instead of redoing noise and sqrt per voxel.
    struct End_Column_Shape {
        bool island = false;
        int pillar_top = -1;
        uint32_t rift = 0;
        double top = 0.0;
        double bottom = 0.0;
    };
    End_Column_Shape end_column_shape(int x, int z) const;
    Block_Types end_column_block(const End_Column_Shape& shape, int y) const;
    int end_city_surface(int x,int z) const;
    Block_Types dimension_block(int world_x, int world_y, int world_z) const;

    // Внутренний путь генерации: outputs и chunk_ys имеют count элементов и относятся к одной X/Z-колонке.
    void generate_chunks(Chunk_Block_Grid* const* outputs, const int* chunk_ys,
                        size_t count, int chunk_x, int chunk_z) const;
    void generate_prepared_chunk_impl(const std::shared_ptr<Prepared_Column>& prepared,
                                      size_t index, Chunk_Block_Grid& output,
                                      Chunk* owner) const;

    std::unique_ptr<OpenSimplexEnv, decltype(&freeOpenSimplexEnv)> m_noise_environment{nullptr, &freeOpenSimplexEnv};
    Noise_Field m_temperature;
    Noise_Field m_humidity;
    Noise_Field m_continental;
    Noise_Field m_erosion;
    Noise_Field m_weirdness;
    Noise_Field m_terrain;
    Noise_Field m_detail;
    Noise_Field m_mountain;
    Worldgen_FP32::Kernel m_fp32_material;
    std::unique_ptr<Worldgen_FP32::Dimensions> m_fp32_dimensions;
    std::unique_ptr<Worldgen_FP32::Climate> m_fp32_climate;
    Worldgen_Ridge::Seeds m_ridge_height_seeds{};
    std::shared_ptr<Worldgen_Ridge::Height_Prefetch> m_ridge_height_prefetch;
    Noise_Field m_caves;                       // шум руды (пещеры теперь в Cave_Network)
    std::unique_ptr<Cave_Network> m_cave_network;
    std::unique_ptr<River_Network> m_river_network;
    std::unique_ptr<Structure_Placement> m_structures;

    std::string m_generation_folder;
    const Dimension_Info* m_dimension;
    uint32_t m_seed;
    bool m_classic_landmarks=false;
    bool m_stone_borer_nests=false;
    bool m_rift_shrines=false;
    bool m_rift_well_rooms=false;
    bool m_jungle_shrine_puzzles=false;
    bool m_ocean_salvage_halls=false;
    bool m_bastion_foundry=false;
    bool m_village_night_watch=false;
    bool m_marsh_hut_residents=false;
    bool m_rift_pass_routes=false;
    bool m_heathwatch_landmarks=false;
    bool m_snow_refuges=false;
    bool m_desert_cisterns=false;
    bool m_mine_broods=false;
    uint32_t m_generation_algorithm=1;
    uint32_t m_hydrology_revision=1;
    bool uses_fp32_generation() const noexcept {return m_generation_algorithm==4 || uses_ridge_noise();}
    int m_water_level;
    Biome_Id m_biome = Biome_Id::Plains;
    // Эпоха кэшей: у каждого нового генератора она своя, поэтому thread_local кэши
    // прошлого мира (другой сид/пресет) автоматически считаются промахом.
    uint32_t m_cache_epoch = 0;

    static double clamp01(double value);
    static double smoothstep(double edge0, double edge1, double x);
    static double normalize_noise(double value);
    static double split_signed_noise(double value);
    static double spread_noise(double value);
    static uint64_t splitmix64(uint64_t value);
    static uint32_t derive_seed(uint32_t world_seed, uint64_t salt);

    double fbm2(const Noise_Field& noise, double x, double z,
                int octaves, double frequency, double lacunarity, double gain) const;
    double fbm3(const Noise_Field& noise, double x, double y, double z,
                int octaves, double frequency, double lacunarity, double gain) const;

    // --- Рельеф ---------------------------------------------------------
    // Высота поверхности как НЕПРЕРЫВНАЯ функция климата. Ни одного ветвления
    // вида "if (C < -0.19) обрезать высоту" — именно такое ветвление и срезало
    // горы вертикальной стеной на границе океана.
    double continental_elevation(double continentalness) const;
    double raw_surface_height(int world_x, int world_z,
                              double continentalness, double erosion) const;
    // То же, но с уже посчитанным сигналом гор (normalize_noise(fbm2(m_mountain, ...))): тот же fbm
    // дважды считать незачем.
    double raw_surface_height(int world_x, int world_z,
                              double continentalness, double erosion, double mountain_signal) const;
    // Рельеф колонки через потоковый кэш (без климата, наклона и биома).
    Terrain_Point terrain_point(int world_x, int world_z) const;
    Terrain_Point ridge_anchor_point(int world_x, int world_z) const;
    bool chunk_can_have_river(int chunk_x,int chunk_z) const;

    Column build_column(int world_x, int world_z) const;
    Column column_at(int world_x, int world_z) const;

    bool sky_island_block(int world_x, int world_y, int world_z) const;
    bool sky_anchor_valid(int anchor_x, int anchor_z) const;

    Biome_Id surface_biome_for_column(const Column& column) const;
    Biome_Id biome_at(int world_x, int world_y, int world_z, const Column& column, Cave_Kind cave) const;

    Fast_Rng make_rng(int world_x, int world_z, int salt = 0) const;
    std::optional<int> natural_ice_spire_height(int x,int z,uint8_t variant,int min_y,int max_y,bool visual=false) const;
    std::optional<int> natural_mushroom_height(int x,int z,Block_Types species,int min_y,int max_y,bool visual=false) const;
    Block_Types surface_block_for(int world_x, int world_z, const Column& column,bool representative=false) const;
    template<class Material_Column>
    Block_Types subsurface_block_for(int world_x, int world_y, int world_z,
                                     const Material_Column& column,
                                     const Subsurface_Coordinates* coordinates = nullptr,
                                     double ore_y = 0.0) const;
    Block_Types block_in_column(const Column& column,
                                int world_x, int world_y, int world_z) const;
    template<class Material_Column>
    Block_Types block_in_column(const Material_Column& column,
                                int world_x, int world_y, int world_z,
                                const River_Network::Column* river_column,
                                const Cave_Kind* cave_kind,
                                const Subsurface_Coordinates* material_coordinates = nullptr,
                                double ore_y = 0.0,
                                Block_Types gpu_material = Block_Types::Air,
                                bool defer_cpu_ore = false) const;
};

#endif // OPTICRAFT_WORLD_GENERATOR_H
