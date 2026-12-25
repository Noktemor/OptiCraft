#include "utils/profiling/Mesh_Trace.h"
#include "world/chunks/Orgasm_Far_Sky.h"
#include "world/chunks/Region_Prep_Gate.h"
#include "world/chunks/Orgasm_Far_Entrance_Producer.h"
#include "world/chunks/Orgasm_Far_Settlement.h"
#include "world/structures/Jungle_Shrine_Puzzle.h"
#include "world/structures/End_Ship.h"
#include "world/structures/End_City.h"
#include "world/structures/Nether_Glowstone.h"
#include "world/generation/Flora_FP32.h"
#include "world/generation/Dimensions_FP32.h"
#include "world/generation/Sky_FP32.h"
#include "world/generation/Gpu_Noise_Export.h"
#include "utils/configs/Config_Farming.h"
#include "utils/configs/Config_World.h"
#include "utils/profiling/Profiler.h"
#include "world/generation/World_Generator.h"
#include "world/generation/Ridge_Height_Proof.h"
#include "world/generation/Fixed_Worldgen_Material.h"

#include "world/chunks/Chunk.h"
#include "world/generation/Tree_Generator.h"
#include "world/generation/Generation_Overlay.h"
#include "world/generation/Gpu_Owned_Worldgen_Input.h"
#include "world/generation/OwnedGpuRegionMode.h"
#include "world/generation/Gpu_Climate_Data.h"
#include "world/crafting/Mushroom_Shape.h"
#include "world/crafting/Soil_Blocks.h"
#include "world/generation/Ice_Spire.h"
#include "world/generation/Overworld_Fossil.h"
#include "world/generation/Natural_Lily_Pad.h"
#include "world/generation/Natural_Double_Flower.h"
#include "world/generation/Emerald_Ore_Placement.h"
#include "world/generation/Nether_Magma.h"
#include "world/blocks/Packed_Ice.h"
#include "world/generation/Gpu_Layer_Ids.h"
static_assert(uint32_t(Mushroom_Growth::mycelium)==Worldgen_FP32::Layers::M_Mycelium);
static_assert(uint32_t(Soil_Blocks::coarse_dirt)==Worldgen_FP32::Layers::M_Coarse_Dirt && uint32_t(Soil_Blocks::podzol)==Worldgen_FP32::Layers::M_Podzol);
#include "world/generation/Gpu_Village_Overlay.h"
#include "world/generation/Village_Layout.h"
#include "world/generation/Structure_Pack.h"
#include "world/structures/Dungeon_Regions.h"
#include "world/blocks/Sandstone_Set.h"
#include "world/structures/Mine_Regions.h"
#include "world/structures/Temple_Regions.h"
#include "world/structures/Dry_Cistern.h"
#include "world/structures/Ocean_Regions.h"
#include "world/structures/Fortress_Regions.h"
#include "world/structures/Nether_Structures.h"
#include "world/structures/Bastion_Foundry.h"
#include "world/structures/Rift_Pass_Route.h"
#include "world/structures/Marsh_Hut.h"
#include "utils/logging/Logger.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string_view>
#include <cstring>
#include <limits>
#include <string>
#include <unordered_map>

namespace {
std::atomic<uint32_t> s_epoch_counter{1};

// Деление с округлением вниз (для отрицательных координат).
inline int floordiv_int(int a, int b) {
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}
    // Уровень моря. Вода занимает Y <= 63 везде, где поверхность ниже этого уровня.
    constexpr bool emerald_mountain(Biome_Id b) noexcept {
        return b==Biome_Id::Mountains||b==Biome_Id::High_Mountains||b==Biome_Id::Alpine_Meadow;
    }
    constexpr int kSeaLevel = 63;
    constexpr std::array<uint32_t,10> cpu_material_ids{
            uint32_t(Block_Types::Stone),uint32_t(Block_Types::Deep_Stone),
            uint32_t(Block_Types::Rare_Mineral),uint32_t(Block_Types::Diamond_Ore),
            uint32_t(Block_Types::Gold_Ore),uint32_t(Block_Types::Copper_Ore),
            uint32_t(Block_Types::Lapis_Ore),uint32_t(Block_Types::Coal_Ore),
            uint32_t(Block_Types::Iron_Ore),uint32_t(Block_Types::Mossy_Stone)};
    constexpr auto pending_cpu_ore=Block_Types(Gpu_Base_Region::fallback);

    // Пороговые высоты горных биомов (абсолютные, над Y=0). Суша обычно лежит в 66..100.
    constexpr double kMountainHeight = 118.0;
    constexpr double kHighMountainHeight = 175.0;
    constexpr double kPlateauHeight = 92.0;

    uint64_t hash_position(int x, int z, uint32_t seed, int salt) {
        uint64_t h = static_cast<uint64_t>(seed);
        h ^= static_cast<uint64_t>(static_cast<int64_t>(x)) * 0x9E3779B185EBCA87ull;
        h ^= static_cast<uint64_t>(static_cast<int64_t>(z)) * 0xC2B2AE3D27D4EB4Full;
        h ^= static_cast<uint64_t>(static_cast<int64_t>(salt)) * 0x165667B19E3779F9ull;
        h ^= h >> 29;
        h *= 0xBF58476D1CE4E5B9ull;
        h ^= h >> 32;
        return h;
    }

    constexpr int mushroom_cell=19,mushroom_reach=2;
    struct Mushroom_Site {int x,z;Block_Types species;};
    std::optional<Mushroom_Site> mushroom_site(int gx,int gz,uint32_t seed){
        const uint64_t h=hash_position(gx,gz,seed,0x6d81);
        if(h%100u>=40u)return {};
        return Mushroom_Site{gx*mushroom_cell+4+int((h>>8u)%11u),
                             gz*mushroom_cell+4+int((h>>24u)%11u),
                             ((h>>48u)&1u)?Block_Types::Mushroom:Block_Types::Brown_Mushroom};
    }

    uint64_t hash_position3(int x, int y, int z, uint32_t seed, int salt) {
        uint64_t h = hash_position(x, z, seed, salt);
        h ^= static_cast<uint64_t>(static_cast<int64_t>(y)) * 0xD6E8FEB86659FD93ull;
        h ^= h >> 31;
        h *= 0x94D049BB133111EBull;
        return h ^ (h >> 33);
    }

    // Дешёвый детерминированный "бросок кубика" 0..99 вместо конструирования
    // std::mt19937 (624 слова состояния) на каждый блок поверхности.
    int deterministic_roll(int x, int z, uint32_t seed, int salt, int modulo) {
        return static_cast<int>(hash_position(x, z, seed, salt) % static_cast<uint64_t>(modulo));
    }

    // Размещение деревьев с минимальным расстоянием. Каждый столбец получает
    // детерминированный приоритет из хеша; дерево растёт только там, где приоритет
    // строго выше, чем у всех столбцов в квадрате радиуса `radius`. Так два дерева
    // никогда не окажутся ближе radius+1 блоков друг к другу, и не нужно знать
    // соседние чанки. Приоритет не зависит от биома, поэтому граница биома не
    // даёт дыр: решает только хеш.
    constexpr int kTreeAnchorSalt = 9;

    bool is_tree_anchor(int x, int z, uint32_t seed, int radius) {
        const uint64_t self = hash_position(x, z, seed, kTreeAnchorSalt);
        for (int dz = -radius; dz <= radius; ++dz) {
            for (int dx = -radius; dx <= radius; ++dx) {
                if (dx == 0 && dz == 0) continue;
                if (hash_position(x + dx, z + dz, seed, kTreeAnchorSalt) >= self) return false;
            }
        }
        return true;
    }

    // Редкие деревья (слизовые ивы): мир разбит на ячейки 60x60, в каждой не больше одного
    // кандидата, смещённого от центра ячейки не далее чем на ±5. Кандидаты соседних ячеек
    // отстоят не меньше чем на 60 - 2*5 = 50 блоков, поэтому два дерева ближе 50 не встречаются.
    constexpr int kSparseCell = 60;
    constexpr int kSparseJitter = 5;
    constexpr int kSparseSalt = 0x5C1F;
    constexpr uint64_t kSparseExistPercent = 40;   // какая доля ячеек вообще получает дерево

    bool is_sparse_tree_anchor(int x, int z, uint32_t seed) {
        const int cell_x = static_cast<int>(std::floor(static_cast<double>(x) / kSparseCell));
        const int cell_z = static_cast<int>(std::floor(static_cast<double>(z) / kSparseCell));
        const uint64_t h = hash_position(cell_x, cell_z, seed, kSparseSalt);
        if ((h >> 32) % 100 >= kSparseExistPercent) return false;
        const int span = 2 * kSparseJitter + 1;
        const int jx = static_cast<int>(h % span) - kSparseJitter;
        const int jz = static_cast<int>((h >> 16) % span) - kSparseJitter;
        const int tx = cell_x * kSparseCell + kSparseCell / 2 + jx;
        const int tz = cell_z * kSparseCell + kSparseCell / 2 + jz;
        return x == tx && z == tz;
    }

    // Плотность леса по биому: доля подходящих якорей, где реально растёт дерево. Якоря
    // (is_tree_anchor) и так не ближе radius+1 друг к другу; этот отдельный хеш разреживает
    // их, чтобы между стволами и кронами оставались просветы и по лесу можно было ходить.
    constexpr int kTreeDensitySalt = 0x7DE5;
    bool passes_tree_density(int x, int z, uint32_t seed, int percent) {
        return hash_position(x, z, seed, kTreeDensitySalt) % 100 < static_cast<uint64_t>(percent);
    }

    // Один воспроизводимый якорь на ячейку. Используется морскими рифами, пещерными
    // лесами и небесными островами: структура не зависит от порядка загрузки чанков.
    bool is_grid_anchor(int x, int z, uint32_t seed, int cell, int jitter,
                        int salt, int percent = 100) {
        const int gx = floordiv_int(x, cell);
        const int gz = floordiv_int(z, cell);
        const uint64_t h = hash_position(gx, gz, seed, salt);
        if (static_cast<int>((h >> 40) % 100u) >= percent) return false;
        const int span = jitter * 2 + 1;
        const int tx = gx * cell + cell / 2 + static_cast<int>((h >> 8) % span) - jitter;
        const int tz = gz * cell + cell / 2 + static_cast<int>((h >> 24) % span) - jitter;
        return x == tx && z == tz;
    }

    double interval_distance(double value, double min_value, double max_value) {
        if (value < min_value) return min_value - value;
        if (value > max_value) return value - max_value;
        return 0.0;
    }

    double sq(double v) { return v * v; }

    int floor_div(int value, int divisor) {
        const int q = value / divisor;
        return (value % divisor != 0 && ((value < 0) != (divisor < 0))) ? q - 1 : q;
    }

    const char* const kBiomeNames[] = {
        "Ocean", "Shallow Water", "Beach", "Plains", "Forest", "Birch Forest",
        "Taiga", "Jungle", "Savanna", "Desert", "Stone Desert", "Steppe",
        "Tundra", "Ice Fields", "Mountains", "High Mountains", "Plateau",
        "Slime", "Solar", "Sky", "Underground", "Deep Underground",
        "Flooded Underground", "Temperate Rainforest", "Swamp", "Mangrove Swamp",
        "Cherry Grove", "Beech Forest", "Aspen Grove", "Meadow", "Shrubland",
        "Badlands", "Cold Desert", "Snowy Taiga", "Alpine Meadow", "Cold Ocean",
        "Warm Ocean", "Coral Reef", "Mushroom Fields"
    };
    static_assert(sizeof(kBiomeNames) / sizeof(kBiomeNames[0]) ==
                  static_cast<size_t>(Biome_Id::Count),
                  "Biome name table must cover every Biome_Id");
}

const char* biome_name(Biome_Id id) {
    const auto index = static_cast<size_t>(id);
    return index < static_cast<size_t>(Biome_Id::Count) ? kBiomeNames[index] : "Plains";
}

Biome_Id biome_from_name(const std::string& name) {
    for (size_t i = 0; i < static_cast<size_t>(Biome_Id::Count); ++i) {
        const Biome_Id id = static_cast<Biome_Id>(i);
        if (name == biome_name(id)) return id;
    }
    return Biome_Id::Plains;
}

const std::vector<Biome_Id>& selectable_single_biomes() {
    // Наземные биомы с собственным поверхностным слоем. Океан, пляж, мелководье и болото
    // зависят от высоты над морем, поэтому в «один биом» не выбираются.
    static const std::vector<Biome_Id> list = {
        Biome_Id::Plains, Biome_Id::Forest, Biome_Id::Birch_Forest, Biome_Id::Taiga,
        Biome_Id::Jungle, Biome_Id::Savanna, Biome_Id::Desert, Biome_Id::Stone_Desert,
        Biome_Id::Steppe, Biome_Id::Tundra, Biome_Id::Ice_Fields, Biome_Id::Plateau,
        Biome_Id::Mountains, Biome_Id::High_Mountains,
        Biome_Id::Temperate_Rainforest, Biome_Id::Swamp, Biome_Id::Mangrove_Swamp,
        Biome_Id::Cherry_Grove, Biome_Id::Beech_Forest, Biome_Id::Aspen_Grove,
        Biome_Id::Meadow, Biome_Id::Shrubland, Biome_Id::Badlands,
        Biome_Id::Cold_Desert, Biome_Id::Snowy_Taiga, Biome_Id::Alpine_Meadow,
        Biome_Id::Mushroom_Fields,
    };
    return list;
}

// ---------------------------------------------------------------------------
//  Потоковые кэши
// ---------------------------------------------------------------------------
// Все три кэша — thread_local, поэтому воркеры Chunk_Manager не делят между собой
// ни одной строки памяти и не нуждаются в синхронизации. Каждый кэш прямого
// отображения (direct-mapped): попадание — одно сравнение ключа, промах — пересчёт.
namespace {
    // 32768 колонок на поток: построители рек и пещер обходят окна в сотни блоков и вытесняли
    // из прежних 8192 записей рельеф, нужный генерации чанков.
    constexpr size_t kTerrainCacheBits = 15;
    constexpr size_t kTerrainCacheSize = 1u << kTerrainCacheBits;
    constexpr size_t kTerrainCacheMask = kTerrainCacheSize - 1;

    // Максимальная высота структуры (дерева) над поверхностью: выше неё декорации чанк не затрагивают.
    constexpr int kDecorationMaxHeight = 44;

    constexpr size_t kColumnCacheBits = 13;              // 8192 колонки
    constexpr size_t kColumnCacheSize = 1u << kColumnCacheBits;
    constexpr size_t kColumnCacheMask = kColumnCacheSize - 1;
    constexpr size_t kColumnWays = 4;                    // колонок в одном наборе

    size_t cache_index2(int x, int z, size_t mask) {
        uint64_t h = static_cast<uint64_t>(static_cast<int64_t>(x)) * 0x9E3779B185EBCA87ull ^
                     static_cast<uint64_t>(static_cast<int64_t>(z)) * 0xC2B2AE3D27D4EB4Full;
        h ^= h >> 31;
        return static_cast<size_t>(h) & mask;
    }

}

World_Generator::Noise_Field::Noise_Field(OpenSimplexEnv* env, long seed)
    : environment(env)
    , gradients(newOpenSimplexGradients(env, seed), &freeOpenSimplexGradients)
{}

double World_Generator::Noise_Field::noise2(double x, double z) const {
    if(ridge){
        const auto* p=gradients->perm;
        return oc::noise::RidgeNoise{uint32_t(p[0])|(uint32_t(p[1])<<11u)}.noise2(float(x),float(z));
    }
    return ::noise2(environment, gradients.get(), x, z);
}

double World_Generator::Noise_Field::noise3(double x, double y, double z) const {
    if(ridge){
        const auto* p=gradients->perm;
        return oc::noise::RidgeNoise{uint32_t(p[0])|(uint32_t(p[1])<<11u)}.noise3(float(x),float(y),float(z));
    }
    return ::noise3_XZBeforeY(environment, gradients.get(), x, y, z);
}

bool World_Generator::export_gpu_river_packet(int rx,int rz,Gpu_River_Dispatch::Packet& out) const {
    if(!m_dimension || m_dimension->terrain != Terrain_Mode::Noise || !m_dimension->ground ||
       !m_dimension->rivers || !m_river_network) return false;
    return m_river_network->export_gpu_river_packet(rx,rz,out);
}

std::shared_ptr<const Gpu_River_Dispatch::CompactPacket> World_Generator::gpu_compact_river_region(int rx,int rz,bool ready_only) const {
    if(!m_dimension || m_dimension->terrain != Terrain_Mode::Noise || !m_dimension->ground ||
       !m_dimension->rivers || !m_river_network) return {};
    return ready_only?m_river_network->try_gpu_compact_region(rx,rz):m_river_network->gpu_compact_region(rx,rz);
}

bool World_Generator::export_gpu_cave_batch(std::span<const Gpu_Cave_Dispatch::Coord> coords,Gpu_Cave_Dispatch::Batch& out) const {
    if (!m_dimension || m_dimension->terrain!=Terrain_Mode::Noise || !m_dimension->ground ||
        !m_dimension->caves || !m_cave_network) return false;
    return m_cave_network->export_gpu_cave_batch(coords,out);
}

bool World_Generator::export_gpu_cave_packet(int chunk_x,int chunk_z,Gpu_Cave_Dispatch::Packet& out) const {
    if (!m_dimension || m_dimension->terrain!=Terrain_Mode::Noise || !m_dimension->ground ||
        !m_dimension->caves || !m_cave_network) return false;
    return m_cave_network->export_gpu_cave_packet(chunk_x,chunk_z,out);
}

World_Generator::World_Generator(const std::string& generation_folder, uint32_t seed,
                                 Dimension_Id dimension)
    : m_generation_folder(generation_folder)
    , m_dimension(&get_dimension_info(dimension))
    , m_seed(seed)
    , m_water_level(kSeaLevel)
{
    // Каждый экземпляр получает свою эпоху, чтобы thread_local кэши не отдавали
    // данные предыдущего мира после смены сида или пресета генерации.
    m_cache_epoch = s_epoch_counter.fetch_add(1, std::memory_order_relaxed);

    m_noise_environment.reset(initOpenSimplex());
    if (!m_noise_environment) {
        LOG_ERROR("World_Generator: failed to initialize OpenSimplex2S");
        return;
    }

    m_temperature = Noise_Field(m_noise_environment.get(), derive_seed(seed, 0x01));
    m_humidity = Noise_Field(m_noise_environment.get(), derive_seed(seed, 0x02));
    m_continental = Noise_Field(m_noise_environment.get(), derive_seed(seed, 0x03));
    m_erosion = Noise_Field(m_noise_environment.get(), derive_seed(seed, 0x04));
    m_weirdness = Noise_Field(m_noise_environment.get(), derive_seed(seed, 0x05));
    m_terrain = Noise_Field(m_noise_environment.get(), derive_seed(seed, 0x06));
    m_detail = Noise_Field(m_noise_environment.get(), derive_seed(seed, 0x07));
    m_mountain = Noise_Field(m_noise_environment.get(), derive_seed(seed, 0x08));
    m_caves = Noise_Field(m_noise_environment.get(), derive_seed(seed, 0x09));
    Gpu_Noise_Tables material_tables;
    if (!export_gpu_noise_tables(material_tables) || !m_fp32_material.initialize(material_tables))
        throw std::runtime_error("Cannot initialize shared FP32 worldgen kernel");

    auto climate_tables=std::make_unique<Gpu_Climate_Tables>();
    if(!export_gpu_climate_tables(*climate_tables))throw std::runtime_error("Cannot initialize shared FP32 climate");
    m_fp32_climate=std::make_unique<Worldgen_FP32::Climate>(*climate_tables);
    m_ridge_height_seeds=Worldgen_Ridge::deriveSeeds(climate_tables->permutation);
    Gpu_Noise_Tables terrain_tables,cave_tables;
    if(!export_noise_tables(m_noise_environment.get(),m_terrain.gradients.get(),terrain_tables)||!export_noise_tables(m_noise_environment.get(),m_caves.gradients.get(),cave_tables))throw std::runtime_error("Dimension seed tables");
    m_fp32_dimensions=std::make_unique<Worldgen_FP32::Dimensions>(*m_fp32_climate,terrain_tables,cave_tables);


    m_cave_network = std::make_unique<Cave_Network>(
        seed, [this](int world_x, int world_z) { return get_height(world_x, world_z); }, kSeaLevel);
    m_river_network = std::make_unique<River_Network>(
        seed, [this](int world_x, int world_z) { return get_height(world_x, world_z); }, kSeaLevel);
    m_river_network->set_height_rows([this](int x,int z,int stride,std::span<double> out){
        if(!uses_layered_ridge()||m_dimension->terrain!=Terrain_Mode::Noise||!m_fp32_climate)return false;
        if(m_ridge_height_prefetch&&m_ridge_height_prefetch->copyRow(x,z,stride,out))return true;
        return m_fp32_climate->ridgeHeightRow(x,z,stride,Config::world_min_y,Config::world_max_y,out);
    },true);
    m_river_network->set_height_int_rows([this](int x,int z,int stride,std::span<int32_t> out){
        if(!uses_layered_ridge()||m_dimension->terrain!=Terrain_Mode::Noise||!m_fp32_climate)return false;
        if(m_ridge_height_prefetch&&m_ridge_height_prefetch->copyRowInt(x,z,stride,out))return true;
        return m_fp32_climate->ridgeHeightRowInt(x,z,stride,Config::world_min_y,Config::world_max_y,out);
    });
    m_river_network->set_height_int_rect([this](int x,int z,int stride,int width,int height,std::span<int32_t> out){
        return uses_layered_ridge()&&m_dimension->terrain==Terrain_Mode::Noise&&m_ridge_height_prefetch&&
            m_ridge_height_prefetch->copyRect(x,z,stride,width,height,out);
    });
    // The isolated column kernel is faster, but the complete cold-chunk
    // comparison did not establish an overall gain. Keep it experimental.
    static const bool columnSIMD=[]{const char* v=std::getenv("OPTICRAFT_RIDGE_COLUMN");return v&&v[0]=='1';}();
    if(columnSIMD)m_river_network->set_height_columns([this](int x,int z,int stride,std::span<double> out){
        if(!uses_layered_ridge()||m_dimension->terrain!=Terrain_Mode::Noise||!m_fp32_climate)return false;
        return m_fp32_climate->ridgeHeightColumn(x,z,stride,Config::world_min_y,Config::world_max_y,out);
    },true);
    m_structures = std::make_unique<Structure_Placement>(
        seed, [this](int world_x, int world_z) { return get_height(world_x, world_z); },
        m_river_network.get(), kSeaLevel, [this](int x,int z){
            if(!m_classic_landmarks || m_dimension->id!=Dimension_Id::Overworld) return Temple_Kind::Legacy;
            switch(column_at(x,z).biome){
                case Biome_Id::Jungle: return Temple_Kind::JungleShrine;
                case Biome_Id::Swamp: case Biome_Id::Mangrove_Swamp: return Temple_Kind::MarshHut;
                case Biome_Id::Snowy_Taiga: case Biome_Id::Tundra: return Temple_Kind::SnowShelter;
                case Biome_Id::Forest: case Biome_Id::Birch_Forest: case Biome_Id::Temperate_Rainforest: return Temple_Kind::ForestLodge;
                default: return Temple_Kind::Legacy;
            }
        }, [this](int x,int z){
            switch(column_at(x,z).biome){
                case Biome_Id::Forest: case Biome_Id::Birch_Forest: case Biome_Id::Temperate_Rainforest:
                case Biome_Id::Beech_Forest: case Biome_Id::Aspen_Grove: case Biome_Id::Taiga:
                    return true;
                default:return false;
            }
        }, [this] { return snow_refuges_enabled(); },
           [this](int x,int z){ return column_at(x,z).biome==Biome_Id::Desert; });

    // Parse the immutable archive before chunk worker threads enter worldgen.
    // No I/O happens inside an individual village's placement loop.
    if (m_dimension->villages) (void)Structure_Pack::instance();
}

World_Generator::~World_Generator() = default;

void World_Generator::set_generation_algorithm(uint32_t version){
    const uint32_t next=version>=1u && version<=9u ? version : 1u;
    if(m_generation_algorithm==next)return;
    m_generation_algorithm=next;
    if(next!=9)m_hydrology_revision=1;
    m_cache_epoch=s_epoch_counter.fetch_add(1,std::memory_order_relaxed);
    const bool ridge=uses_ridge_noise();
    for(auto* field:{&m_temperature,&m_humidity,&m_continental,&m_erosion,&m_weirdness,&m_terrain,&m_detail,&m_mountain,&m_caves})
        field->ridge=ridge;
    m_fp32_material.useRidgeNoise(ridge);
    if(m_fp32_dimensions)m_fp32_dimensions->useRidgeNoise(ridge);
    if(m_fp32_climate)m_fp32_climate->useRidgeNoise(ridge);
    m_ridge_height_prefetch.reset();
    static const bool gpuHeight=[]{const char* v=std::getenv("OPTICRAFT_GPU_RIDGE_PREFETCH");return v&&v[0]=='1';}();
    if(gpuHeight&&m_generation_algorithm==9u&&m_dimension->id==Dimension_Id::Overworld&&m_fp32_climate){
        try{m_ridge_height_prefetch=std::make_shared<Worldgen_Ridge::Height_Prefetch>(
            uint64_t(m_cache_epoch)+1,m_ridge_height_seeds,Config::world_min_y,Config::world_max_y,m_hydrology_revision==2?32:256);}
        catch(const std::bad_alloc&){}
    }
    if(m_river_network){
        m_river_network->clear_cache();
        m_river_network->use_fp32_contract(uses_fp32_generation());
        m_river_network->use_lattice_hydrology(m_generation_algorithm>=8);
        m_river_network->use_compact_watershed(m_generation_algorithm==9&&m_hydrology_revision==2);
        if(m_generation_algorithm==9&&m_dimension->terrain==Terrain_Mode::Noise)
            m_river_network->set_integer_height_bounds(Config::world_min_y,Config::world_max_y);
        else m_river_network->set_integer_height_bounds(1,0);
    }
    if(m_cave_network)m_cave_network->use_fp32_contract(uses_fp32_generation(),ridge,m_generation_algorithm);
    if(m_structures)m_structures->clear_cache();
}

void World_Generator::set_hydrology_revision(uint32_t revision){
    const uint32_t next=revision==2&&m_generation_algorithm==9?2u:1u;
    if(m_hydrology_revision==next)return;
    m_hydrology_revision=next;
    m_cache_epoch=s_epoch_counter.fetch_add(1,std::memory_order_relaxed);
    if(m_river_network)m_river_network->use_compact_watershed(next==2);
    // Prefetch tickets carry the same immutable world epoch and exact
    // watershed extent. A different revision cannot reuse an old ticket.
    if(m_ridge_height_prefetch){
        m_ridge_height_prefetch->detach();
        try{m_ridge_height_prefetch=std::make_shared<Worldgen_Ridge::Height_Prefetch>(
            uint64_t(m_cache_epoch)+1,m_ridge_height_seeds,Config::world_min_y,Config::world_max_y,next==2?32:256);}
        catch(const std::bad_alloc&){m_ridge_height_prefetch.reset();}
    }
    if(m_structures)m_structures->clear_cache();
}

bool World_Generator::river_region_ready_for_forecast(int rx,int rz)const{
    // No height sampling, waiting or cache promotion on the world owner.
    return !m_dimension->rivers||!m_river_network||m_river_network->region_ready_for_forecast(rx,rz);
}
bool World_Generator::ridge_height_region_needed(int rx,int rz)const {
    return m_ridge_height_prefetch&&m_river_network&&m_river_network->region_missing_for_height_prefetch(rx,rz);
}
void World_Generator::offer_ridge_height_region(int rx,int rz)const {
    if(m_ridge_height_prefetch)m_ridge_height_prefetch->offerRegion(rx,rz);
}
void World_Generator::verify_ridge_height_candidate()const {
    if(!m_ridge_height_prefetch||!m_fp32_climate)return;
    auto r=m_ridge_height_prefetch->takeVerify();if(!r)return;
    bool exact=false;Worldgen_Ridge::Height_Proof_Stats stats{};
    try{
        const auto& t=r->request;
        if(t.worldEpoch==uint64_t(m_cache_epoch)+1&&t.seeds==m_ridge_height_seeds&&t.width==m_ridge_height_prefetch->side()&&t.height==m_ridge_height_prefetch->side()&&t.step==4&&
           t.minY==Config::world_min_y&&t.maxY==Config::world_max_y){
            const auto retained=m_ridge_height_prefetch->proofSnapshot();
            static const bool reuseAnchors=[]{const char* v=std::getenv("OPTICRAFT_GPU_RIDGE_CPU_ANCHOR_PROOF");return !v||v[0]!='0';}();
            const auto anchors=reuseAnchors&&m_river_network?m_river_network->ridge_anchor_proof(t.x,t.z):River_Network::Anchor_Proof{};
            size_t reusedAnchors=0;
            const auto sample=[&](int wx,int wz,int step,std::span<double> reference){
                for(size_t begin=0;begin<reference.size();){
                    bool copied=false;size_t count=reference.size()-begin;
                    if(reuseAnchors&&m_river_network)count=anchors.segment(wx+int(begin)*step,wz,reference.subspan(begin),copied);
                    if(!count)return false;
                    const int xx=wx+int(begin)*step;
                    auto row=reference.subspan(begin,count);
                    if(copied)reusedAnchors+=count;
                    else if(!m_fp32_climate->ridgeHeightRow(xx,wz,step,t.minY,t.maxY,row)){
                        for(size_t x=0;x<row.size();++x){
                            Worldgen_FP32::Climate::Raw raw{};
                            for(int f:{2,3,5,6,7})raw.value[f]=m_fp32_climate->sampleFieldUncached(f,float(xx+int(x)*step),float(wz));
                            row[x]=std::floor(m_fp32_climate->heightAt(raw,t.minY,t.maxY));
                        }
                    }
                    begin+=count;
                }
                return true;
            };
            exact=Worldgen_Ridge::verifyHeightCandidate(*r,retained,sample,stats);
            stats.recomputed-=std::min(stats.recomputed,reusedAnchors);
            stats.reused+=reusedAnchors;
            if(Mesh_Trace::on())Mesh_Trace::event("org_gpu_ridge_cpu_anchor_proof",t.x,t.z,reusedAnchors,stats.recomputed,exact);
        }
    }catch(...){exact=false;}
    m_ridge_height_prefetch->finishVerify(std::move(*r),exact,stats.reused,stats.recomputed);
}

void World_Generator::set_classic_landmarks(bool enabled) {
    if(m_classic_landmarks==enabled)return;
    m_classic_landmarks=enabled;
    if(m_structures)m_structures->clear_cache();
}

void World_Generator::set_heathwatch_landmarks(bool enabled) {
    if(m_heathwatch_landmarks==enabled)return;
    m_heathwatch_landmarks=enabled;
    if(m_structures)m_structures->clear_cache();
}

void World_Generator::set_snow_refuges(bool enabled) {
    if(m_snow_refuges==enabled)return;
    m_snow_refuges=enabled;
    if(m_structures)m_structures->clear_cache();
}

bool World_Generator::snow_refuges_enabled() const noexcept {
    return m_snow_refuges&&m_classic_landmarks&&m_generation_algorithm==9u&&m_dimension&&
           m_dimension->id==Dimension_Id::Overworld&&m_dimension->ground&&m_dimension->terrain==Terrain_Mode::Noise;
}

void World_Generator::set_desert_cisterns(bool enabled) {
    if(m_desert_cisterns==enabled)return;
    m_desert_cisterns=enabled;
    if(m_structures)m_structures->clear_cache();
}

bool World_Generator::desert_cisterns_enabled() const noexcept {
    return m_desert_cisterns&&m_classic_landmarks&&m_generation_algorithm==9u&&m_dimension&&
           m_dimension->id==Dimension_Id::Overworld&&m_dimension->ground&&m_dimension->terrain==Terrain_Mode::Noise;
}

std::optional<glm::ivec3> World_Generator::dry_cistern_entrance_in_region(int cx,int cz) const {
    if(!desert_cisterns_enabled()||!m_structures)return {};
    if(const auto plan=m_structures->dry_cistern_plan_in_cell(cx,cz)){
        const auto p=Dry_Cistern::entrance;
        return glm::ivec3{plan->x+p.x,plan->y+p.y,plan->z+p.z};
    }
    return {};
}

bool World_Generator::stone_borer_nests_enabled() const noexcept {
    return m_stone_borer_nests&&m_generation_algorithm==9u&&m_dimension&&m_dimension->id==Dimension_Id::Overworld&&
           m_dimension->ground&&m_dimension->terrain==Terrain_Mode::Noise;
}

bool World_Generator::heathwatch_landmarks_enabled() const noexcept {
    return m_heathwatch_landmarks&&m_generation_algorithm==9u&&m_dimension&&m_dimension->id==Dimension_Id::Overworld&&
           m_dimension->ground&&m_dimension->terrain==Terrain_Mode::Noise;
}

bool World_Generator::rift_shrines_enabled() const noexcept {
    return m_rift_shrines&&m_generation_algorithm==9u&&m_dimension&&m_dimension->id==Dimension_Id::Overworld&&
           m_dimension->ground&&m_dimension->terrain==Terrain_Mode::Noise;
}

void World_Generator::set_generation_folder(const std::string& generation_folder) {
    m_generation_folder = generation_folder;
}

double World_Generator::clamp01(double value) { return std::clamp(value, 0.0, 1.0); }

double World_Generator::smoothstep(double edge0, double edge1, double x) {
    const double t = clamp01((x - edge0) / (edge1 - edge0));
    return t * t * (3.0 - 2.0 * t);
}

double World_Generator::normalize_noise(double value) { return clamp01(value * 0.5 + 0.5); }

double World_Generator::split_signed_noise(double value) { return std::clamp(value, -1.0, 1.0); }

// fbm — это среднее нескольких октав шума, поэтому его значения кучкуются у 0.5:
// измеренно 90% колонок суши имеют температуру/влажность в диапазоне 0.29..0.71
// (sigma ~ 0.14). Таблица биомов же рассчитана на весь диапазон 0..1 (пустыня — это
// T=0.9 / H=0.1, ледяные равнины — T=0.05), и такие биомы не выпадали вообще.
// Функция распределения нормального закона превращает «колокол» в почти равномерное
// распределение на [0, 1], так что каждый угол таблицы T/H получает свою долю карты.
double World_Generator::spread_noise(double value) {
    constexpr double kSigma = 0.14;
    return clamp01(0.5 * (1.0 + std::erf((value - 0.5) / (kSigma * 1.41421356237))));
}

uint64_t World_Generator::splitmix64(uint64_t value) {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31);
}

uint32_t World_Generator::derive_seed(uint32_t world_seed, uint64_t salt) {
    return static_cast<uint32_t>(splitmix64(static_cast<uint64_t>(world_seed) ^ salt) ^
                                 (splitmix64(static_cast<uint64_t>(world_seed) ^ salt) >> 32));
}

double World_Generator::fbm2(const Noise_Field& noise, double x, double z,
                             int octaves, double frequency,
                             double lacunarity, double gain) const {
    double sum = 0.0;
    double amplitude = 1.0;
    double amplitude_sum = 0.0;

    for (int i = 0; i < octaves; ++i) {
        sum += noise.noise2(x * frequency, z * frequency) * amplitude;
        amplitude_sum += amplitude;
        frequency *= lacunarity;
        amplitude *= gain;
    }
    return amplitude_sum > 0.0 ? sum / amplitude_sum : 0.0;
}

double World_Generator::fbm3(const Noise_Field& noise, double x, double y, double z,
                             int octaves, double frequency,
                             double lacunarity, double gain) const {
    double sum = 0.0;
    double amplitude = 1.0;
    double amplitude_sum = 0.0;

    for (int i = 0; i < octaves; ++i) {
        sum += noise.noise3(x * frequency, y * frequency, z * frequency) * amplitude;
        amplitude_sum += amplitude;
        frequency *= lacunarity;
        amplitude *= gain;
    }
    return amplitude_sum > 0.0 ? sum / amplitude_sum : 0.0;
}

// ---------------------------------------------------------------------------
//  ГЛАВНОЕ ИСПРАВЛЕНИЕ: непрерывный профиль берега
// ---------------------------------------------------------------------------
// Раньше высота собиралась в три приёма: сначала "естественный" рельеф, потом
// притягивание низкого побережья к уровню моря маской, которая сама зависела от
// уже посчитанной высоты, и наконец жёсткое
//
//     if (C < -0.19) surface = min(surface, 63 - depth);
//
// Последняя строка и резала горы: при C = -0.1899 гора высотой 153 оставалась
// нетронутой, при C = -0.1901 её целиком срезало до 62. Отсюда вертикальная
// стена в 91 блок на расстоянии двух блоков — ровно то, что видно на скриншоте.
//
// Теперь высота — одна непрерывная функция климата. Океан задаётся не обрезанием
// готовой высоты, а сплайном базовой отметки, а горный член умножается на
// непрерывную маску суши. Разрыв стал невозможен по построению.
double World_Generator::continental_elevation(double c) const {
    // Монотонный сплайн "континентальность -> базовая отметка".
    struct Knot { double c; double elevation; };
    static constexpr Knot kKnots[] = {
        {-1.00, kSeaLevel - 46.0},   // глубокий океан
        {-0.62, kSeaLevel - 30.0},   // океан
        {-0.34, kSeaLevel - 13.0},   // шельф
        {-0.17, kSeaLevel -  3.5},   // подводный склон пляжа
        {-0.06, kSeaLevel +  2.0},   // линия прибоя
        { 0.10, kSeaLevel +  8.0},   // прибрежная равнина
        { 0.38, kSeaLevel + 18.0},
        { 0.70, kSeaLevel + 30.0},
        { 1.00, kSeaLevel + 44.0}
    };
    constexpr int kKnotCount = sizeof(kKnots) / sizeof(kKnots[0]);

    if (c <= kKnots[0].c) return kKnots[0].elevation;
    for (int i = 1; i < kKnotCount; ++i) {
        if (c <= kKnots[i].c) {
            // smoothstep между узлами: значение и первая производная непрерывны,
            // поэтому на стыках сегментов не возникает ни ступеньки, ни излома.
            const double t = smoothstep(kKnots[i - 1].c, kKnots[i].c, c);
            return kKnots[i - 1].elevation +
                   (kKnots[i].elevation - kKnots[i - 1].elevation) * t;
        }
    }
    return kKnots[kKnotCount - 1].elevation;
}

double World_Generator::raw_surface_height(int world_x, int world_z,
                                           double continentalness,
                                           double erosion) const {
    return raw_surface_height(world_x, world_z, continentalness, erosion,
                              normalize_noise(fbm2(m_mountain, world_x, world_z, 4, 0.00125, 2.0, 0.5)));
}

double World_Generator::raw_surface_height(int world_x, int world_z,
                                           double continentalness,
                                           double erosion,
                                           double mountain_signal) const {
    const double broad_terrain = fbm2(m_terrain, world_x, world_z, 5, 0.0022, 2.0, 0.5);
    const double detail_terrain = fbm2(m_detail, world_x, world_z, 3, 0.012, 2.0, 0.5);

    const double base = continental_elevation(continentalness);

    // Маска суши: 0 в открытом океане, 1 вглубь материка. Через неё проходит ВЕСЬ
    // рельеф, поэтому горы плавно уходят под воду вместо того, чтобы обрываться.
    const double land = smoothstep(-0.32, 0.02, continentalness);

    // Низкая эрозия = изрезанный рельеф, высокая = сглаженный.
    const double ruggedness = 1.0 - smoothstep(0.35, 0.85, erosion);

    // Гашение рельефа у самой воды: около уровня моря амплитуда падает, из-за чего
    // берег выходит пологим пляжем, а не обрывом. Функция гладкая (гауссиана),
    // так что никакого разрыва не добавляет.
    const double distance_to_waterline = (base - kSeaLevel) / 11.0;
    const double shore_damp = 0.30 + 0.70 * clamp01(
        1.0 - std::exp(-distance_to_waterline * distance_to_waterline));

    const double hill_amplitude = (9.0 + ruggedness * 34.0) *
                                  (0.30 + 0.70 * land) * shore_damp;

    // Горный член тоже умножен на land и на shore_damp — ни один "срез" его больше
    // не трогает, гора просто не успевает вырасти у самой кромки воды.
    const double mountain_gate = smoothstep(0.50, 0.80, mountain_signal) *
                                 ruggedness * land * shore_damp;

    const double detail_amplitude = (2.5 + ruggedness * 5.5) * (0.35 + 0.65 * land);

    const double height = base
                        + broad_terrain * hill_amplitude
                        + mountain_gate * 235.0
                        + detail_terrain * detail_amplitude;

    return std::clamp(height,
                      static_cast<double>(Config::world_min_y + 1),
                      static_cast<double>(Config::world_max_y));
}

// ---------------------------------------------------------------------------
//  Кэш рельефа и колонок
// ---------------------------------------------------------------------------
namespace {
    World_Generator::Terrain_Point* terrain_cache_slot(int x, int z) {
        static thread_local World_Generator::Terrain_Point cache[kTerrainCacheSize];
        return &cache[cache_index2(x, z, kTerrainCacheMask)];
    }
}

World_Generator::Terrain_Point World_Generator::ridge_anchor_point(int x, int z) const {
    Terrain_Point point;point.key_x=x;point.key_z=z;point.valid=true;point.epoch=m_cache_epoch;
    auto& kernel=*m_fp32_climate;Worldgen_FP32::Climate::Raw raw{};
    for(int f : {2,3,5,6,7})raw.value[f]=kernel.sampleField(f,float(x),float(z));
    point.continentalness=glm::clamp(raw.value[2],-1.f,1.f);
    point.erosion=kernel.normalized(raw.value[3]);point.mountainness=kernel.normalized(raw.value[7]);
    point.surface_height=kernel.heightAt(raw,Config::world_min_y,Config::world_max_y);
    return point;
}

World_Generator::Terrain_Point World_Generator::terrain_point(int x, int z) const {
    Terrain_Point* slot = terrain_cache_slot(x, z);
    if (slot->valid && slot->epoch == m_cache_epoch && slot->key_x == x && slot->key_z == z) {
        return *slot;
    }

    Terrain_Point point;
    point.key_x = x;
    point.key_z = z;
    point.valid = true;
    point.epoch = m_cache_epoch;
    if(uses_fp32_generation() && m_fp32_climate){
        if (m_generation_algorithm<7 || x>INT32_MAX-4 || z>INT32_MAX-4) {
            point=ridge_anchor_point(x,z);
        } else {
            // The river pilot grid uses the same block-aligned 4x4 Ridge anchors.
            // Biomes, climate detail, caves and ores retain their algorithms.
            constexpr int step=4;
            const int dx=int(uint32_t(x)&3u),dz=int(uint32_t(z)&3u);
            const int ax=x-dx,az=z-dz;
            struct Node { int x=0,z=0; uint32_t epoch=0; Terrain_Point terrain; };
            static thread_local std::array<Node,4096> anchors{};
            const auto node=[&](int nx,int nz) {
                auto& hit=anchors[cache_index2(nx/step,nz/step,anchors.size()-1)];
                if(hit.epoch!=m_cache_epoch || hit.x!=nx || hit.z!=nz) {
                    hit.x=nx;hit.z=nz;hit.epoch=m_cache_epoch;hit.terrain=ridge_anchor_point(nx,nz);
                }
                return hit.terrain;
            };
            const auto a=node(ax,az);
            if(dx==0 && dz==0) {
                point=a;
            } else {
                const auto b=dx?node(ax+step,az):a;
                const auto c=dz?node(ax,az+step):a;
                const auto d=(dx&&dz)?node(ax+step,az+step):(dx?b:c);
                const double tx=dx*.25,tz=dz*.25;
                const auto interp=[&](double Terrain_Point::*member){
                    const double north=a.*member+(b.*member-a.*member)*tx;
                    const double south=c.*member+(d.*member-c.*member)*tx;
                    return north+(south-north)*tz;
                };
                point.continentalness=interp(&Terrain_Point::continentalness);
                point.erosion=interp(&Terrain_Point::erosion);
                point.mountainness=interp(&Terrain_Point::mountainness);
                point.surface_height=interp(&Terrain_Point::surface_height);
            }
        }
        *slot=point;return point;
    }
    point.continentalness = split_signed_noise(
        fbm2(m_continental, x, z, 5, 0.00022, 2.0, 0.5));
    point.erosion = normalize_noise(fbm2(m_erosion, x, z, 4, 0.0018, 2.0, 0.5));
    point.mountainness = normalize_noise(
        fbm2(m_mountain, x, z, 4, 0.00125, 2.0, 0.5));
    // Сигнал гор уже посчитан выше (mountainness) — второй раз тот же fbm не вычисляем.
    point.surface_height = raw_surface_height(x, z,
                                              point.continentalness,
                                              point.erosion,
                                              point.mountainness);
    *slot = point;
    return point;
}

// Континентальность, эрозия, горность и высота поверхности одной колонки.
// Кэшируется отдельно от полной Column, потому что эти же данные нужны соседним
// колонкам (для наклона) и поиску связности пещер.
namespace {
// Only a worker's current prepared row may use the lazy SIMD sample. A cache
// hit never calls build_column, hence a fully warm row has no climate work.
// Save/restore for any nested generation on the same thread.
struct Prepared_Biome_Row;
thread_local Prepared_Biome_Row* activeBiomeRow=nullptr;
struct Prepared_Biome_Row {
    const World_Generator* owner;int x0,z;
    bool attempted=false,available=false;
    std::array<Worldgen_FP32::Climate::BiomeClimate,32> climate;
    Prepared_Biome_Row* prev;
    Prepared_Biome_Row(const World_Generator* o,int x,int z,bool use):owner(o),x0(x),z(z),prev(activeBiomeRow){activeBiomeRow=use?this:nullptr;}
    ~Prepared_Biome_Row(){activeBiomeRow=prev;}
    const Worldgen_FP32::Climate::BiomeClimate* sample(const World_Generator* g,Worldgen_FP32::Climate& k,int x,int zz){
        const int64_t pos=int64_t(x)-x0;
        if(g!=owner||zz!=z||pos<0||pos>=32)return nullptr;
        if(!attempted){attempted=true;available=k.ridgeBiomeRow(x0,z,climate);}
        return available?&climate[size_t(pos)]:nullptr;
    }
};
}
World_Generator::Column World_Generator::build_column(int world_x, int world_z) const {
    Column column;
    column.key_x = world_x;
    column.key_z = world_z;
    column.valid = true;

    if (!m_noise_environment) return column;

    const Terrain_Point here = terrain_point(world_x, world_z);
    column.continentalness = here.continentalness;
    column.erosion = here.erosion;
    column.mountainness = here.mountainness;
    column.surface_height = here.surface_height;
    column.height = static_cast<int>(std::floor(here.surface_height));

    // Наклон нужен, чтобы песок ложился только на пологий берег, а не на отвесную
    // скалу. Соседние точки рельефа почти всегда уже в кэше — их считает соседняя
    // колонка того же чанка.
    const double east = terrain_point(world_x + 1, world_z).surface_height;
    const double north = terrain_point(world_x, world_z + 1).surface_height;
    column.slope = std::max(std::abs(east - here.surface_height),
                            std::abs(north - here.surface_height));

    if(uses_fp32_generation() && m_fp32_climate){
        auto& kernel=*m_fp32_climate;
        column.slope=glm::max(glm::abs(float(east)-float(here.surface_height)),glm::abs(float(north)-float(here.surface_height)));
        const auto* hint=activeBiomeRow?activeBiomeRow->sample(this,kernel,world_x,world_z):nullptr;
        if(hint){
            column.temperature=hint->temperature;column.humidity=hint->humidity;column.weirdness=hint->weirdness;
        }else{
            column.temperature=kernel.spread(kernel.sampleField(0,float(world_x),float(world_z)));
            column.humidity=kernel.spread(kernel.sampleField(1,float(world_x),float(world_z)));
            column.weirdness=kernel.normalized(kernel.sampleField(4,float(world_x),float(world_z)));
        }
    }else{
    column.temperature = spread_noise(normalize_noise(
        fbm2(m_temperature, world_x, world_z, 4, 0.00055, 2.0, 0.5)));
    column.humidity = spread_noise(normalize_noise(
        fbm2(m_humidity, world_x, world_z, 4, 0.00075, 2.0, 0.5)));
    column.weirdness = normalize_noise(
        fbm2(m_weirdness, world_x, world_z, 3, 0.0009, 2.0, 0.5));

    }

    // Depth — детерминированный сплайн континентальности (не отдельный шум).
    const double c = column.continentalness;
    if (c <= -0.45) {
        column.depth_parameter = -1.0 + smoothstep(-1.0, -0.45, c) * 0.20;
    } else if (c < -0.19) {
        column.depth_parameter = -0.80 + smoothstep(-0.45, -0.19, c) * 0.60;
    } else if (c < 0.30) {
        column.depth_parameter = -0.20 + smoothstep(-0.19, 0.30, c) * 0.35;
    } else if (c < 0.70) {
        column.depth_parameter = 0.15 + smoothstep(0.30, 0.70, c) * 0.45;
    } else {
        column.depth_parameter = 0.60 + smoothstep(0.70, 1.0, c) * 0.40;
    }

    // "Рядом океан" теперь определяется по фактической высоте соседей, а не по
    // 25 дополнительным выборкам шума на каждую колонку.
    column.near_ocean = column.surface_height < kSeaLevel + 6.0 ||
                        column.continentalness < -0.14;

    if(uses_fp32_generation()){
        Worldgen_FP32::Layers policy(m_seed,m_dimension->single_biome,uint32_t(m_biome));
        Gpu_Climate_Dispatch::Terrain t{float(column.surface_height),float(column.slope),float(column.temperature),float(column.humidity),float(column.continentalness),float(column.erosion),float(column.weirdness),float(column.mountainness)};
        column.biome=static_cast<Biome_Id>(policy.classify(t));
    }else column.biome = surface_biome_for_column(column);
    return column;
}

World_Generator::Column World_Generator::column_at(int world_x, int world_z) const {
    // Набор из kColumnWays колонок: декорации (48x48) и сам чанк (32x32) держат в кэше
    // несколько тысяч колонок, а прямое отображение заставляло их вытеснять друг друга.
    // Вытесняется наименее недавно использованная колонка набора.
    static thread_local Column cache[kColumnCacheSize];
    static thread_local uint32_t use_clock = 0;

    const size_t set = cache_index2(world_x, world_z, kColumnCacheMask) & ~(kColumnWays - 1);
    Column* victim = &cache[set];
    for (size_t way = 0; way < kColumnWays; ++way) {
        Column& slot = cache[set + way];
        if (slot.valid && slot.key_x == world_x && slot.key_z == world_z &&
            slot.epoch == m_cache_epoch) {
            slot.stamp = ++use_clock;
            return slot;
        }
        if (slot.stamp < victim->stamp) victim = &slot;
    }

    Column built = build_column(world_x, world_z);
    built.epoch = m_cache_epoch;
    built.stamp = ++use_clock;
    *victim = built;
    return built;
}

// ---------------------------------------------------------------------------
//  Парящие острова
// ---------------------------------------------------------------------------
bool World_Generator::sky_anchor_valid(int anchor_x, int anchor_z) const {
    const double c = split_signed_noise(
        fbm2(m_continental, anchor_x, anchor_z, 5, 0.00022, 2.0, 0.5));
    const double erosion = normalize_noise(
        fbm2(m_erosion, anchor_x, anchor_z, 4, 0.0018, 2.0, 0.5));
    const double mountain_signal = normalize_noise(
        fbm2(m_mountain, anchor_x, anchor_z, 4, 0.00125, 2.0, 0.5));

    const double surface = raw_surface_height(anchor_x, anchor_z, c, erosion, mountain_signal);

    const bool mountain = mountain_signal > 0.75 && erosion > 0.25 && surface > 80.0;
    const bool ocean = c < -0.19;
    return mountain || ocean;
}

bool World_Generator::sky_island_block(int world_x, int world_y, int world_z) const {
    if (world_y < 200 || world_y > Config::world_max_y) return false;
    if(uses_fp32_generation() && m_fp32_climate){
        struct Cached {Worldgen_FP32::Sky::SkyColumn column;int x=0,z=0;uint32_t epoch=0;};
        static thread_local std::array<Cached,4096> cache{};
        auto& entry=cache[cache_index2(world_x,world_z,4095)];
        Worldgen_FP32::Sky kernel(*m_fp32_climate,Config::world_min_y,Config::world_max_y);
        if(entry.epoch!=m_cache_epoch||entry.x!=world_x||entry.z!=world_z){
            entry.column=kernel.skyColumn(world_x,world_z,m_seed,Config::world_max_y,m_dimension->ground);
            entry.x=world_x;entry.z=world_z;entry.epoch=m_cache_epoch;
        }
        return kernel.skySolid(entry.column,world_y);
    }


    constexpr int kCellSize = 384;

    // Кластер островов зависит только от (x, z), поэтому его параметры считаются
    // один раз на ячейку 384x384 и кэшируются — раньше весь этот поиск по 3x3
    // ячейкам с четырьмя FBM в каждой выполнялся на КАЖДЫЙ воксель выше Y=200.
    struct Cluster {
        int key_x = 0, key_z = 0;
        uint32_t epoch = 0;
        bool valid = false;
        bool anchor_valid = false;
        int center_x = 0, center_z = 0, center_y = 0;
        int main_radius = 0;
    };
    static thread_local Cluster cache[512];

    const int cell_x = floor_div(world_x, kCellSize);
    const int cell_z = floor_div(world_z, kCellSize);

    Cluster& slot = cache[cache_index2(cell_x, cell_z, 511)];
    if (!(slot.valid && slot.epoch == m_cache_epoch &&
          slot.key_x == cell_x && slot.key_z == cell_z)) {
        Cluster cluster;
        cluster.key_x = cell_x;
        cluster.key_z = cell_z;
        cluster.epoch = m_cache_epoch;
        cluster.valid = true;

        double best_distance = std::numeric_limits<double>::max();
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dx = -1; dx <= 1; ++dx) {
                const int gx = cell_x + dx;
                const int gz = cell_z + dz;
                const uint64_t h = hash_position(gx, gz, m_seed, 0x51A7);

                const int ox = 48 + static_cast<int>(h & 0xFFu);
                const int oz = 48 + static_cast<int>((h >> 8) & 0xFFu);
                const int cx = gx * kCellSize + ox;
                const int cz = gz * kCellSize + oz;

                const double ddx = static_cast<double>(world_x - cx);
                const double ddz = static_cast<double>(world_z - cz);
                const double distance = ddx * ddx + ddz * ddz;
                if (distance >= best_distance) continue;

                best_distance = distance;
                cluster.center_x = cx;
                cluster.center_z = cz;
                // В мире без земли острова ставятся в каждой ячейке (якорь не нужен), иначе
                // в обычном мире острова редки, а океанские (центр ниже Y=200) вовсе не видны.
                cluster.anchor_valid = !m_dimension->ground || sky_anchor_valid(cx, cz);
                cluster.main_radius = 80 + static_cast<int>((h >> 16) % 96u);

                const double c = split_signed_noise(
                    fbm2(m_continental, cx, cz, 5, 0.00022, 2.0, 0.5));
                const double erosion = normalize_noise(
                    fbm2(m_erosion, cx, cz, 4, 0.0018, 2.0, 0.5));
                const double peak = raw_surface_height(cx, cz, c, erosion);

                if (!m_dimension->ground) {
                    // Низ самого большого острова уходит до центр-66 и до центр-15 для малых;
                    // поднимаем центр так, чтобы нижние блоки не обрезались по границе Y=200.
                    cluster.center_y = 290 + static_cast<int>((h >> 24) % 61u);   // 290..350
                } else if (c < -0.19) {
                    cluster.center_y = kSeaLevel + 70 +
                                       static_cast<int>((h >> 24) % 9u) - 4;
                } else {
                    cluster.center_y = static_cast<int>(std::round(peak)) + 100 +
                                       static_cast<int>((h >> 24) % 51u);
                }
            }
        }
        slot = cluster;
    }

    if (!slot.anchor_valid) return false;

    constexpr double kClusterRadius = 375.0;
    const double anchor_dx = static_cast<double>(world_x - slot.center_x);
    const double anchor_dz = static_cast<double>(world_z - slot.center_z);
    const double main_dist = std::sqrt(anchor_dx * anchor_dx + anchor_dz * anchor_dz);
    if (main_dist > kClusterRadius) return false;

    const double main_radius = static_cast<double>(slot.main_radius);
    if (main_dist <= main_radius) {
        const double n = normalize_noise(
            fbm2(m_detail, world_x + slot.center_x * 0.37,
                 world_z + slot.center_z * 0.61, 2, 0.055, 2.0, 0.5));
        const double r = main_radius * (0.86 + n * 0.20);
        if (main_dist <= r) {
            const double q = main_dist / std::max(1.0, r);
            const double top = slot.center_y + 6.0 * (1.0 - q * q);
            const double bottom = slot.center_y -
                                  (8.0 + 58.0 * std::pow(1.0 - q, 1.55));
            if (world_y >= bottom && world_y <= top) return true;
        }
    }

    for (int i = 0; i < 18; ++i) {
        const uint64_t h = hash_position(
            slot.center_x + i * 17, slot.center_z - i * 31, m_seed, 0xA11CE);
        const double angle = (static_cast<double>(h & 0xFFFFu) / 65535.0) * 6.28318530718;
        const double radial = 95.0 + static_cast<double>((h >> 16) % 255u);
        const double sx = static_cast<double>(slot.center_x) + std::cos(angle) * radial;
        const double sz = static_cast<double>(slot.center_z) + std::sin(angle) * radial;

        const double ddx = world_x - sx;
        const double ddz = world_z - sz;
        const double horizontal = std::sqrt(ddx * ddx + ddz * ddz);
        const double radius = 10.0 + static_cast<double>((h >> 32) % 42u);
        if (horizontal > radius) continue;

        const int sy = slot.center_y + static_cast<int>((h >> 40) % 31u) - 15;
        const double q = horizontal / std::max(1.0, radius);
        const double top = sy + 3.0 * (1.0 - q * q);
        const double bottom = sy - (4.0 + 22.0 * std::pow(1.0 - q, 1.5));
        if (world_y >= bottom && world_y <= top) return true;
    }

    return false;
}

// ---------------------------------------------------------------------------
//  Климатическая классификация биомов
// ---------------------------------------------------------------------------
// Биом поверхности колонки. Вода/пляж определяются ВЫСОТОЙ относительно уровня
// моря, а не континентальностью: раньше вода наливалась при C < -0.11, а рельеф
// притягивался к морю при C < 0.06, из-за чего между ними оставалась сухая
// плоская полка, а сам "Beach" оказывался под водой.
Biome_Id World_Generator::surface_biome_for_column(const Column& column) const {
    if (m_dimension->single_biome) return m_biome;

    const double h = column.surface_height;
    const double t = column.temperature;
    const double wet = column.humidity;
    const double rugged = 1.0 - smoothstep(0.35, 0.85, column.erosion);
    const double relief = column.mountainness;
    const double weird = column.weirdness;

    // Морские зоны задаются глубиной реального дна, а не произвольной точкой климата.
    // Тёплая мелководная вода и достаточно влажный воздух образуют коралловые рифы.
    if (h < kSeaLevel - 16.0) {
        if (t < 0.25) return Biome_Id::Cold_Ocean;
        if (t > 0.64 && wet > 0.57 && h > kSeaLevel - 34.0)
            return Biome_Id::Coral_Reef;
        if (t > 0.62) return Biome_Id::Warm_Ocean;
        return Biome_Id::Ocean;
    }
    if (h < kSeaLevel - 1.0) {
        if (t < 0.25) return Biome_Id::Cold_Ocean;
        if (t > 0.64 && wet > 0.57 && h > kSeaLevel - 34.0)
            return Biome_Id::Coral_Reef;
        if (t > 0.62) return Biome_Id::Warm_Ocean;
        return Biome_Id::Shallow_Water;
    }

    // Берег существует только у воды и только на относительно пологом переходе.
    if (h <= kSeaLevel + 3.0 && column.slope < 2.6) return Biome_Id::Beach;

    // Высокогорье определяется формой рельефа; климат не может превратить гору в равнину.
    if (rugged > 0.40 && h >= kHighMountainHeight) return Biome_Id::High_Mountains;
    if (rugged > 0.40 && h >= kMountainHeight) return Biome_Id::Mountains;
    if (rugged < 0.40 && h >= kPlateauHeight && relief > 0.55)
        return Biome_Id::Plateau;
    if (h >= 103.0 && h < kMountainHeight && relief > 0.52 && t < 0.58)
        return Biome_Id::Alpine_Meadow;

    // Переходные прибрежные низины: болота и мангровые леса требуют реальной сырости,
    // малого уклона и близости к водоёму, а не просто случайной влажной климат-точки.
    const bool lowland = h <= kSeaLevel + 17.0;
    if (lowland && column.near_ocean && column.slope < 1.7 && wet > 0.74) {
        if (t > 0.66) return Biome_Id::Mangrove_Swamp;
        if (t > 0.30 && t < 0.78) return Biome_Id::Swamp;
    }

    // Редкая микология — влажные умеренные острова, удалённые от экстремального климата.
    if (weird > 0.84 && wet > 0.66 && t > 0.30 && t < 0.72)
        return Biome_Id::Mushroom_Fields;

    // Тёплые и влажные тропики: джунгли при максимальной влаге, сезонные саванны суше.
    if (t > 0.72 && wet < 0.30) {
        if (weird > 0.58) return Biome_Id::Badlands;
        return Biome_Id::Desert;
    }
    if (t > 0.78 && wet < 0.43 && weird > 0.48) return Biome_Id::Stone_Desert;
    if (t > 0.67 && wet > 0.78) return Biome_Id::Jungle;
    if (t > 0.66 && wet >= 0.38 && wet <= 0.67) return Biome_Id::Savanna;
    if (t > 0.67 && wet > 0.67) return Biome_Id::Temperate_Rainforest;

    // Холодные экосистемы — отдельные снежные тайги, тундра и каменистые пустыни.
    if (t < 0.12) return Biome_Id::Ice_Fields;
    if (t < 0.24 && wet < 0.40) return Biome_Id::Tundra;
    if (t < 0.32 && wet > 0.48) return Biome_Id::Snowy_Taiga;
    if (t < 0.30 && wet < 0.28) return Biome_Id::Cold_Desert;
    if (t < 0.40 && wet > 0.56) return Biome_Id::Taiga;

    // Умеренные лиственные леса разделены по влажности/температуре; осинники предпочитают
    // более прохладные и светлые участки, буковые леса — влажные предгорья.
    if (t > 0.40 && t < 0.70 && wet > 0.80) return Biome_Id::Temperate_Rainforest;
    if (t > 0.42 && t < 0.72 && wet > 0.54 && wet <= 0.80 && weird > 0.70)
        return Biome_Id::Cherry_Grove;
    if (t > 0.42 && t < 0.68 && wet > 0.59 && h > 78.0 && relief > 0.35)
        return Biome_Id::Beech_Forest;
    if (t > 0.28 && t < 0.47 && wet > 0.34 && wet < 0.70)
        return Biome_Id::Aspen_Grove;
    // Слизовый биом — редкое локальное исключение у влажного побережья. Его проверяем
    // до широкого правила обычного леса, иначе лес перехватывает почти все подходящие точки.
    if (column.height >= kSeaLevel && column.height <= kSeaLevel + 14 &&
        column.continentalness < 0.30 && wet > 0.80 && t >= 0.55 && t <= 0.95 &&
        column.erosion >= 0.35 && column.erosion <= 0.75 && weird > 0.45 && column.near_ocean)
        return Biome_Id::Slime;

    if (wet > 0.73 && t > 0.28 && t < 0.62) return Biome_Id::Forest;

    // Сухие степи и кустарниковые зоны; влажные ровные участки — цветочные луга.
    if (t > 0.58 && wet < 0.39) return Biome_Id::Steppe;
    if (wet < 0.36) return Biome_Id::Shrubland;
    if (wet > 0.60 && column.slope < 1.8) return Biome_Id::Meadow;
    if (wet < 0.51) return Biome_Id::Plains;

    return Biome_Id::Plains;
}

Biome_Id World_Generator::biome_at(int world_x, int world_y, int world_z,
                                   const Column& column, Cave_Kind cave) const {
    // Даже в измерении с single_biome настоящий блок парящего острова остаётся Sky.
    // Проверка стоит до single_biome, чтобы F3 и biome lookup не называли остров Plains.
    if (m_dimension->sky_islands && world_y >= 200 &&
        sky_island_block(world_x, world_y, world_z)) return Biome_Id::Sky;

    if (m_dimension->single_biome) return m_biome;

    if (world_y > 80 && column.mountainness > 0.75 && column.erosion > 0.75)
        return Biome_Id::Solar;

    switch (cave) {
        case Cave_Kind::Sealed_Dry:     return Biome_Id::Deep_Underground;
        case Cave_Kind::Sealed_Flooded: return Biome_Id::Flooded_Underground;
        case Cave_Kind::Water:          return Biome_Id::Flooded_Underground;
        case Cave_Kind::Air:            return Biome_Id::Underground;
        case Cave_Kind::None:           break;
    }

    if (world_y > column.surface_height && world_y <= kSeaLevel) {
        if (column.biome == Biome_Id::Coral_Reef || column.biome == Biome_Id::Warm_Ocean ||
            column.biome == Biome_Id::Cold_Ocean) return column.biome;
        return column.surface_height < kSeaLevel - 16.0
             ? Biome_Id::Ocean : Biome_Id::Shallow_Water;
    }
    return column.biome;
}

// ---------------------------------------------------------------------------
//  Материалы
// ---------------------------------------------------------------------------
Block_Types World_Generator::surface_block_for(int world_x, int world_z,
                                               const Column& column,bool representative) const {
    if(uses_fp32_generation()){
        Worldgen_FP32::Layers policy(m_seed,m_dimension->single_biome,uint32_t(m_biome));
        Gpu_Climate_Dispatch::Terrain t{float(column.surface_height),float(column.slope),float(column.temperature),float(column.humidity),float(column.continentalness),float(column.erosion),float(column.weirdness),float(column.mountainness)};
        return static_cast<Block_Types>(representative?
            policy.soilCoverForSite(policy.surfaceBlockForRoll(t,uint32_t(column.biome),50),uint32_t(column.biome),world_x,world_z):
            policy.surfaceBlock(t,uint32_t(column.biome),world_x,world_z));
    }
    // Дешёвый детерминированный бросок вместо std::mt19937 на каждый блок.
    const int chance = representative?50:deterministic_roll(world_x, world_z, m_seed, 1, 100);
    const double h = column.surface_height;
    const auto cover=[&]{return static_cast<Block_Types>(Worldgen_FP32::Layers(m_seed,false,0).soilCoverForSite(uint32_t(Block_Types::Grass),uint32_t(column.biome),world_x,world_z));};

    // Дно водоёма. Песок у берега, гравий глубже — раньше всё дно было песком
    // независимо от глубины.
    if (h < kSeaLevel - 1.0) {
        if (h >= kSeaLevel - 5.0) return Block_Types::Sand;
        if (h >= kSeaLevel - 14.0) return chance < 70 ? Block_Types::Sand : Block_Types::Gravel;
        if (h >= kSeaLevel - 30.0) return chance < 55 ? Block_Types::Gravel : Block_Types::Stone;
        return chance < 25 ? Block_Types::Gravel : Block_Types::Stone;
    }

    switch (column.biome) {
        case Biome_Id::Beach:
            // Холодный берег — галька/снег, тёплый — песок.
            if (column.temperature < 0.25) return Block_Types::Gravel;
            return chance < 92 ? Block_Types::Sand : Block_Types::Gravel;
        case Biome_Id::Desert:
        case Biome_Id::Cold_Desert:
            return chance < 82 ? Block_Types::Sand : Block_Types::Red_Sand;
        case Biome_Id::Badlands:
            return chance < 82 ? Block_Types::Red_Sand : Block_Types::Stone;
        case Biome_Id::Swamp:
        case Biome_Id::Mangrove_Swamp:
            return Block_Types::Mud;
        case Biome_Id::Stone_Desert:
        case Biome_Id::Mountains:
        case Biome_Id::High_Mountains:
        case Biome_Id::Solar:
            // Снежная шапка на высоких вершинах.
            if (h > 150.0 && column.temperature < 0.55) return Block_Types::Snow_Block;
            return Block_Types::Stone;
        case Biome_Id::Ice_Fields:
            return chance < 65 ? Block_Types::Snow_Block : Block_Types::Ice;
        case Biome_Id::Tundra:
        case Biome_Id::Snowy_Taiga:
            return chance < 75 ? Block_Types::Snow_Block : Block_Types::Grass;
        case Biome_Id::Cold_Ocean:
            return chance < 58 ? Block_Types::Gravel : Block_Types::Stone;
        case Biome_Id::Alpine_Meadow:
        case Biome_Id::Meadow:
        case Biome_Id::Cherry_Grove:
        case Biome_Id::Beech_Forest:
        case Biome_Id::Aspen_Grove:
        case Biome_Id::Temperate_Rainforest:
            return Block_Types::Grass;
        case Biome_Id::Mushroom_Fields:
            return Mushroom_Growth::mycelium;
        case Biome_Id::Steppe:
        case Biome_Id::Savanna:
        case Biome_Id::Shrubland:
            return chance < 35 ? Block_Types::Red_Sand : cover();
        case Biome_Id::Slime:
            return Block_Types::Slime_Block;
        case Biome_Id::Sky:
            return Block_Types::Cloud_Stone;
        default:
            // Крутой склон не зарастает травой.
            if (column.slope > 6.0) return Block_Types::Stone;
            return cover();
    }
}

template<class Material_Column>
Block_Types World_Generator::subsurface_block_for(
    int world_x, int world_y, int world_z, const Material_Column& column,
    const Subsurface_Coordinates* coordinates, double ore_y) const {
    const double below_surface = column.surface_height - static_cast<double>(world_y);

    constexpr double kMantleDepth = 4.0;
    if (((m_generation_algorithm==2 || uses_fp32_generation()) ? column.height-world_y<=4 : below_surface<=kMantleDepth)) {
        // Под песком лежит песок, а не земля — иначе на обрыве пляжа видна
        // неестественная коричневая прослойка.
        switch (column.biome) {
            case Biome_Id::Beach:
            case Biome_Id::Desert:
            case Biome_Id::Cold_Desert:
                return Block_Types::Sand;
            case Biome_Id::Badlands:
                return Block_Types::Red_Sand;
            case Biome_Id::Swamp:
            case Biome_Id::Mangrove_Swamp:
                return Block_Types::Mud;
            case Biome_Id::Ocean:
            case Biome_Id::Shallow_Water:
                return column.surface_height >= kSeaLevel - 14.0
                     ? Block_Types::Sand : Block_Types::Gravel;
            case Biome_Id::Mountains:
            case Biome_Id::High_Mountains:
            case Biome_Id::Plateau:
            case Biome_Id::Alpine_Meadow:
            case Biome_Id::Stone_Desert:
            case Biome_Id::Solar:
                return Block_Types::Stone;
            case Biome_Id::Sky:
                return Block_Types::Cloud_Stone;
            default:
                return Block_Types::Dirt;
        }
    }

    if(m_generation_algorithm==2 || uses_fp32_generation()) {
        if(uses_layered_ridge())return static_cast<Block_Types>(m_fp32_material.layeredRidgeMaterialCpu(
            world_x,world_y,world_z,column.height-world_y,column.biome==Biome_Id::Badlands,
            column.biome==Biome_Id::Forest,cpu_material_ids));
        if(uses_fp32_generation())return static_cast<Block_Types>(m_fp32_material.materialCpu(
            world_x,world_y,world_z,column.height-world_y,uint32_t(column.biome),cpu_material_ids));
        const uint32_t id=Fixed_Worldgen_Material::material(world_x,world_y,world_z,
            column.height-world_y,uint32_t(column.biome),m_seed,cpu_material_ids);
        return static_cast<Block_Types>(id);
    }
    // Шум руды считаем лениво — только ниже мантии (дорогой noise3).
    const double ore = normalize_noise(m_caves.noise3(
        coordinates ? coordinates->ore_x : world_x * 0.11,
        coordinates ? ore_y : world_y * 0.11,
        coordinates ? coordinates->ore_z : world_z * 0.11));
    if (below_surface >= 250.0) {
        if (ore > 0.84) return Block_Types::Rare_Mineral;
        if (ore > 0.76) return Block_Types::Diamond_Ore;
        return Block_Types::Deep_Stone;
    }
    // Уголь и медь — свой шум (другое смещение и частота), чтобы жилы не совпадали с железом.
    const auto vein = [&](double offset_x, double offset_y, double offset_z) {
        return normalize_noise(m_caves.noise3(world_x * 0.13 + offset_x,
                                              world_y * 0.13 + offset_y,
                                              world_z * 0.13 + offset_z));
    };
    if (below_surface >= 90.0) {
        if (ore > 0.915) return Block_Types::Diamond_Ore;
        if (ore > 0.86) return Block_Types::Gold_Ore;
        if (vein(31.7, -4.2, 9.9) > 0.86) return Block_Types::Copper_Ore;
        if (vein(43.1, -12.3, 7.4) > 0.88) return Block_Types::Lapis_Ore;
        if (vein(-17.3, 12.6, 5.1) > 0.80) return Block_Types::Coal_Ore;
        if (ore > 0.74) return Block_Types::Iron_Ore;
        return Block_Types::Stone;
    }
    if (vein(31.7, -4.2, 9.9) > 0.86) return Block_Types::Copper_Ore;
    if (vein(-17.3, 12.6, 5.1) > 0.80) return Block_Types::Coal_Ore;
    if (vein(43.1, -12.3, 7.4) > 0.92) return Block_Types::Lapis_Ore;
    if (ore > 0.82) return Block_Types::Iron_Ore;
    if (ore > 0.70 && column.biome == Biome_Id::Forest) return Block_Types::Mossy_Stone;
    return Block_Types::Stone;
}

Block_Types World_Generator::block_in_column(const Column& column,
                                             int world_x, int world_y,
                                             int world_z) const {
    return block_in_column(column, world_x, world_y, world_z, nullptr, nullptr);
}

template<class Material_Column>
Block_Types World_Generator::block_in_column(const Material_Column& column,
                                             int world_x, int world_y,
                                             int world_z,
                                             const River_Network::Column* river_column,
                                             const Cave_Kind* cave_kind,
                                             const Subsurface_Coordinates* material_coordinates,
                                             double ore_y,
                                             Block_Types gpu_material,
                                             bool defer_cpu_ore) const {
    // Измерение без земли (только острова): ни рельефа, ни воды, ни пещер.
    if (!m_dimension->ground) return Block_Types::Air;

    const int height = column.height;

    // Над поверхностью. Вода наливается ВЕЗДЕ, где пусто и ниже уровня моря.
    if (world_y > height) {
        return world_y <= kSeaLevel ? Block_Types::Water : Block_Types::Air;
    }

    // The V7 river grid uses the same 4x4 anchors but floors each before
    // interpolation and rounds the result. It is at most one block above the
    // analytic terrain floor. River and lake profiles are never set at/below sea.
    // On V8 every accepted channel target is at least sea level, and
    // each river/waterfall bed is target-2 (a lake bed is ground-2).
    // In particular, cave floors don't need to resolve a neighboring watershed
    // just to learn a river cannot excavate that low.
    if (m_dimension->rivers && (m_generation_algorithm<7 || height>=kSeaLevel) &&
        (m_generation_algorithm<8 || world_y>kSeaLevel-2)) {
        River_Kind kind = River_Kind::None;
        if (river_column) {
            // Эквивалент River_Network::kind_at, но профиль X/Z уже вычислен один раз
            // на колонку вокселей, а не запрашивается повторно для каждого Y.
            if (river_column->river && world_y > river_column->bed) {
                if (world_y <= river_column->water) kind = River_Kind::Water;
                else if (world_y <= river_column->top) kind = River_Kind::Air;
            }
        } else {
            kind = m_river_network->kind_at(world_x, world_y, world_z);
        }
        switch (kind) {
            case River_Kind::Air:
                return Block_Types::Air;
            case River_Kind::Water:
                return Block_Types::Water;
            case River_Kind::None:
                break;
        }
    }

    // Пещеры: сеть путей (входы с поверхности и выходы в воду) и закрытые большие пещеры ниже -60.
    // Вырезание и вода решаются в Cave_Network по мировым координатам, поэтому здесь только
    // перевод типа вокселя в блок.
    if (m_dimension->caves) {
        const Cave_Kind kind = cave_kind ? *cave_kind
            : m_generation_algorithm==9 && world_y==height
                ? m_cave_network->kind_at_terrain_top(world_x,world_y,world_z)
                : m_cave_network->kind_at(world_x,world_y,world_z);
        switch (kind) {
            case Cave_Kind::Air:
            case Cave_Kind::Sealed_Dry:
                return Block_Types::Air;
            case Cave_Kind::Water:
            case Cave_Kind::Sealed_Flooded:
                return Block_Types::Water;
            case Cave_Kind::None:
                break;
        }
    }

    if (world_y == height) {
        if constexpr (requires { column.surface_material; }) {
            return column.surface_material;
        } else {
            return surface_block_for(world_x, world_z, column);
        }
    }
    if (gpu_material != Block_Types::Air) return gpu_material;
    if (defer_cpu_ore && height-world_y>4) return pending_cpu_ore;
    return subsurface_block_for(world_x, world_y, world_z, column, material_coordinates,
                                 ore_y);
}

// Legacy versions retain their original End geometry. V4 uses the shared
// FP32 kernel executed by both CPU and Vulkan.
World_Generator::End_Column_Shape World_Generator::end_column_shape(int x, int z) const {
    End_Column_Shape shape;
    if(uses_fp32_generation()){const auto value=m_fp32_dimensions->dimensionEndShape(x,z,m_seed);shape.top=value.top;shape.bottom=value.bottom;shape.pillar_top=value.pillar;shape.island=value.island!=0;shape.rift=value.rift;return shape;}

    constexpr int px[6] = {48, 24, -24, -48, -24, 24};
    constexpr int pz[6] = {0, 42, 42, 0, -42, -42};
    for (int i = 0; i < 6; ++i) {
        const int64_t dx = static_cast<int64_t>(x) - px[i];
        const int64_t dz = static_cast<int64_t>(z) - pz[i];
        if (dx >= -3 && dx <= 3 && dz >= -3 && dz <= 3 && dx * dx + dz * dz <= 9)
            shape.pillar_top = std::max(shape.pillar_top, 84 + (i % 3) * 6);
    }
    const double d = std::hypot(static_cast<double>(x), static_cast<double>(z));
    double radius_factor = 0.0;
    const double jitter = m_terrain.noise2(x * .009, z * .009) * 22.0;
    if (d < 310.0 + jitter) radius_factor = (310.0 + jitter - d) / 310.0;
    // Leave the whole 1000-block ring empty; external islands begin outside it.
    if (d > 1000.0) {
        constexpr int cell = 105;
        const int cx = static_cast<int>(std::floor(static_cast<double>(x) / cell));
        const int cz = static_cast<int>(std::floor(static_cast<double>(z) / cell));
        for (int iz = -1; iz <= 1; ++iz) for (int ix = -1; ix <= 1; ++ix) {
            const uint32_t h = static_cast<uint32_t>(m_seed) ^
                (static_cast<uint32_t>(cx + ix) * 0x9e3779b9u) ^
                (static_cast<uint32_t>(cz + iz) * 0x85ebca6bu);
            const uint32_t a = h ^ (h >> 16);
            if ((a % 100) < 24) continue;
            const int ox = (cx + ix) * cell + cell / 2 + static_cast<int>((a >> 8) % 43) - 21;
            const int oz = (cz + iz) * cell + cell / 2 + static_cast<int>((a >> 17) % 43) - 21;
            const double r = 19.0 + (a % 34);
            const double dx = static_cast<double>(x - ox), dz = static_cast<double>(z - oz);
            const double f = 1.0 - std::sqrt(dx * dx + dz * dz) / r;
            radius_factor = std::max(radius_factor, f);
        }
    }
    if (radius_factor <= 0.0) return shape;
    shape.island = true;
    shape.top = 65.0 + m_detail.noise2(x * .035, z * .035) * 5.0;
    const double thickness = 3.0 + std::min(1.0, radius_factor * 2.0) * 16.0;
    shape.bottom = shape.top - thickness;
    return shape;
}

Block_Types World_Generator::end_column_block(const End_Column_Shape& shape, int y) const {
    if (shape.rift != 0) {
        switch (m_fp32_dimensions->dimensionRiftVoxel(shape.rift,y)) {
            case 4: return Block_Types::Basalt;
            case 6: return Block_Types::End_Stone;
            case 7: return Block_Types::Obsidian;
            case 19: return Block_Types::Glow_Shard;
            case 21: return Block_Types::Chest;
            case 22: return Block_Types::Cloud_Stone;
            case 23: return Block_Types::Crafting_Table;
            case 31: return Block_Types::Air;
            default: break;
        }
    }
    if (y < 24 || y > 112) return Block_Types::Air;
    if (shape.pillar_top >= 0 && y >= 63 && y <= shape.pillar_top)
        return Block_Types::Obsidian;
    if (shape.island && y <= shape.top && y >= shape.bottom)
        return Block_Types::End_Stone;
    return Block_Types::Air;
}

uint32_t World_Generator::rift_chest_kind(int x,int y,int z) const {
    if (m_dimension->terrain != Terrain_Mode::End)return 0;
    if(uses_fp32_generation()&&(y==64||y==71||y==84)){
        const auto code=end_column_shape(x,z).rift;
        if(m_fp32_dimensions->dimensionRiftVoxel(code,y)==21u)
            return m_fp32_dimensions->dimensionRiftKind(code);
    }
    if(y<68||y>94||int64_t(x)<INT32_MIN+4096||int64_t(x)>INT32_MAX-4096||
       int64_t(z)<INT32_MIN+4096||int64_t(z)>INT32_MAX-4096)return 0;
    using namespace End_City;
    const auto center=anchor(m_seed,Dungeon_Regions::floor_div(x,cell),Dungeon_Regions::floor_div(z,cell));
    if(!center)return 0;
    const auto p=local(*center,x,z);
    const auto kind=End_Ship::cache_kind(p.x,p.z);
    if(!kind||!End_Ship::candidate(m_seed,*center))return 0;
    const auto city=validate(*center,[&](int a,int b){return end_city_surface(a,b);});
    if(!city||End_Ship::cache_kind(p.x,y-city->y,p.z)!=kind)return 0;
    const bool yes=End_Ship::validate(*city,[&](int a,int keel,int b){
        const auto col=end_column_shape(a,b);
        return !col.rift&&col.pillar_top<0&&(!col.island||col.top<keel-1);
    });
    return yes?kind:0;
}

// Specialized dimensions run through the same streaming and region storage path,
// but skip Overworld climate, hydrology, village and GPU material preparation.
// Coordinates are absolute: chunk generation is deterministic regardless of load order.
Block_Types World_Generator::dimension_block(int x, int y, int z) const {
    if (m_dimension->terrain == Terrain_Mode::Nether) {
        if(uses_fp32_generation()){const std::array<uint32_t,23> ids{
            uint32_t(Block_Types::Mantle_Stone),uint32_t(Block_Types::Nether_Rock),uint32_t(Block_Types::Nether_Ember),
            uint32_t(Block_Types::Basalt),uint32_t(Block_Types::Lava),uint32_t(Block_Types::End_Stone),
            uint32_t(Block_Types::Obsidian),uint32_t(Block_Types::Bloodroot_Soil),uint32_t(Block_Types::Azure_Spore_Soil),
            uint32_t(Block_Types::Cinder_Ash),uint32_t(Block_Types::Echo_Sand),uint32_t(Block_Types::Scoria),
            uint32_t(Block_Types::Blackglass),uint32_t(Block_Types::Nether_Quartz),uint32_t(Block_Types::Ember_Fungus_Stem),
            uint32_t(Block_Types::Ember_Fungus_Crown),uint32_t(Block_Types::Azure_Fungus_Stem),
            uint32_t(Block_Types::Azure_Fungus_Crown),uint32_t(Block_Types::Glow_Shard),uint32_t(Block_Types::Ancient_Alloy_Ore)};
            return Block_Types(m_fp32_dimensions->dimensionNetherBlock(x,y,z,m_seed,ids));}
        if (y < 0 || y > 512) return Block_Types::Air;
        if (y == 0 || y == 512) return Block_Types::Mantle_Stone;
        // The spawn chamber has an illuminated floor and keeps the first entry safe.
        if (std::abs(x) <= 24 && std::abs(z) <= 24 && y == 59 &&
            (x % 12 == 0 && z % 12 == 0)) return Block_Types::Nether_Ember;
        // Guaranteed starting cavern; avoids loading into solid rock or a lava sea.
        if (std::abs(x) <= 24 && std::abs(z) <= 24 && y >= 60 && y <= 78)
            return Block_Types::Air;
        if (std::abs(x) <= 24 && std::abs(z) <= 24 && y == 59)
            return Block_Types::Nether_Rock;
        const double large = m_terrain.noise3(x * .027, y * .028, z * .027);
        const double detail = m_caves.noise3(x * .075, y * .075, z * .075);
        const double boundary = std::max(0.0, (24.0 - y) / 30.0) +
                                std::max(0.0, (y - 485.0) / 22.0);
        const bool rock = (large * 0.78 + detail * 0.22 + boundary * 0.70) > 0.06;
        if (!rock) return y <= 31 ? Block_Types::Lava : Block_Types::Air;
        const int biome=m_fp32_dimensions->dimensionNetherBiome(x,z,m_seed);
        const uint32_t ore=m_fp32_dimensions->dimensionNetherOre(x,y,z,m_seed);
        if(ore==19u && large*.78+detail*.22+boundary*.70>.20)return Block_Types::Ancient_Alloy_Ore;
        if(ore==13u && large*.78+detail*.22+boundary*.70>.20)return Block_Types::Nether_Quartz;
        if(y<=35 && biome==4)return Block_Types::Scoria;
        if(y<=35 && m_detail.noise2(x*.011,z*.011)>.45)return Block_Types::Basalt;
        if(large*.78+detail*.22+boundary*.70<.21 && y>=32 && y<=440){
            if(biome==1)return Block_Types::Bloodroot_Soil;
            if(biome==2)return Block_Types::Azure_Spore_Soil;
            if(biome==3)return ((x^z)&3)==0?Block_Types::Cinder_Ash:Block_Types::Echo_Sand;
            if(biome==4)return ((x^z)&7)==0?Block_Types::Blackglass:Block_Types::Scoria;
        }
        if(biome==4 && large*.78+detail*.22+boundary*.70<.45)return Block_Types::Scoria;
        return Block_Types::Nether_Rock;
    }
    if (m_dimension->terrain == Terrain_Mode::End) {
        if (y < 24 || y > 112) return Block_Types::Air;
        return end_column_block(end_column_shape(x, z), y);
    }
    return Block_Types::Air;
}

// ---------------------------------------------------------------------------
//  Публичный API
// ---------------------------------------------------------------------------
int World_Generator::find_spawn_surface(int& x, int& z) const {
    if (m_dimension->terrain == Terrain_Mode::Nether) {
        // A cave floor must not be lava or an obstructed fallback height.
        const auto valid = [this](int sx, int sy, int sz) {
            const Block_Types under = dimension_block(sx, sy, sz);
            return under != Block_Types::Air && under != Block_Types::Lava &&
                   dimension_block(sx, sy + 1, sz) == Block_Types::Air &&
                   dimension_block(sx, sy + 2, sz) == Block_Types::Air;
        };
        int y = get_height(x, z);
        if (valid(x, y, z)) return y;
        const int initial_x = x, initial_z = z;
        // Search a few nearby columns before falling back to the guaranteed
        // prepared spawn cavern. This keeps 1:8 portal mapping whenever safe.
        for (int radius = 4; radius <= 24; radius += 4) {
            for (int dz = -radius; dz <= radius; dz += 4)
                for (int dx = -radius; dx <= radius; dx += 4) {
                    if (std::max(std::abs(dx), std::abs(dz)) != radius) continue;
                    const int sx = initial_x + dx, sz = initial_z + dz;
                    const int sy = get_height(sx, sz);
                    if (valid(sx, sy, sz)) { x = sx; z = sz; return sy; }
                }
        }
        x = 8; z = 8;
        return 59; // guaranteed floor in the Nether spawn cavern
    }
    if (m_dimension->terrain == Terrain_Mode::End) {
        int y = get_height(x, z);
        if (y < 24) {
            x = 8; z = 8; y = get_height(x, z);
        }
        return y;
    }
    if (m_dimension->ground) return get_height(x, z);

    // Земли нет: ищем ближайший остров по квадратным кольцам вокруг (x, z), с шагом 8 блоков.
    // Поиск один раз при создании мира, поэтому стоимость (сотни тысяч вызовов острова
    // в худшем случае) не влияет на игру.
    constexpr int kRadius = 256;
    constexpr int kStep = 8;
    const int origin_x = x;
    const int origin_z = z;
    for (int ring = 0; ring <= kRadius; ring += kStep) {
        for (int dz = -ring; dz <= ring; dz += kStep) {
            for (int dx = -ring; dx <= ring; dx += kStep) {
                if (std::max(std::abs(dx), std::abs(dz)) != ring) continue;
                const int cx = origin_x + dx;
                const int cz = origin_z + dz;
                for (int y = 200; y <= Config::world_max_y - 1; ++y) {
                    if (sky_island_block(cx, y, cz) && !sky_island_block(cx, y + 1, cz)) {
                        x = cx;
                        z = cz;
                        return y;
                    }
                }
            }
        }
    }
    // Островов в радиусе 256 нет (редкий сид): возвращаем запасную высоту над (x, z). Здесь
    // игрок упадёт в пустоту, поэтому в таком мире нужна команда /tp к любому острову.
    x = origin_x;
    z = origin_z;
    return 220;
}

int World_Generator::get_height(int world_x, int world_z) const {
    switch (m_dimension->terrain) {
        case Terrain_Mode::Flat: return m_dimension->flat_top_y();
        case Terrain_Mode::Void: return m_dimension->spawn_height - 2; // spawn = height + 2
        case Terrain_Mode::Nether:
            if (std::abs(world_x) <= 24 && std::abs(world_z) <= 24) return 59;
            for (int y = 126; y > 33; --y)
                if (dimension_block(world_x, y, world_z) != Block_Types::Air &&
                    dimension_block(world_x, y + 1, world_z) == Block_Types::Air &&
                    dimension_block(world_x, y + 2, world_z) == Block_Types::Air) return y;
            return 59;
        case Terrain_Mode::End: {
            const End_Column_Shape shape = end_column_shape(world_x, world_z);
            if (!shape.island) return 0;
            // Pillars override island blocks at Y >= 63, exactly as before.
            for (int y = std::min(110, static_cast<int>(std::floor(shape.top))); y > 24; --y)
                if (end_column_block(shape, y) == Block_Types::End_Stone) return y;
            return 0;
        }
        case Terrain_Mode::Noise: break;
    }
    // Построители пещер и рек спрашивают только высоту (десятки тысяч раз): строить для этого полную
    // Column с климатом, наклоном и биомом незачем. Результат тот же: Column::height = floor(surface_height).
    if (!m_noise_environment) return 0;
    return static_cast<int>(std::floor(terrain_point(world_x, world_z).surface_height));
}

Block_Types World_Generator::get_block(int world_x, int world_y, int world_z) const {
    if (world_y < Config::world_min_y || world_y > Config::world_max_y)
        return Block_Types::Air;
    if (m_dimension->terrain == Terrain_Mode::Nether ||
        m_dimension->terrain == Terrain_Mode::End)
        return dimension_block(world_x, world_y, world_z);
    if (world_y == Config::world_min_y)
        return Block_Types::Mantle_Stone;

    switch (m_dimension->terrain) {
        case Terrain_Mode::Flat: return m_dimension->flat_block_at(world_y);
        case Terrain_Mode::Void: return Block_Types::Air;
        case Terrain_Mode::Nether:
        case Terrain_Mode::End: return dimension_block(world_x, world_y, world_z);
        case Terrain_Mode::Noise: break;
    }

    if (world_y >= 200 && m_dimension->sky_islands && sky_island_block(world_x, world_y, world_z)) {
        const bool exposed_top = !sky_island_block(world_x, world_y + 1, world_z);
        return exposed_top ? Block_Types::Grass : Block_Types::Cloud_Stone;
    }

    const auto column=column_at(world_x,world_z);
    const auto base=block_in_column(column,world_x,world_y,world_z);
    if(m_generation_algorithm==9 && Emerald_Ore_Placement::host(base) && emerald_mountain(column.biome) &&
        Emerald_Ore_Placement::at(m_seed,world_x,world_y,world_z))return Emerald_Ore_Placement::ore;
    return base;
}

bool World_Generator::is_solid(int world_x, int world_y, int world_z) const {
    return get_block_props(get_block(world_x, world_y, world_z)).is_solid;
}

World_Sample World_Generator::sample(int world_x, int world_y, int world_z) const {
    const Column column = column_at(world_x, world_z);
    const Cave_Kind cave = m_dimension->caves
        ? m_cave_network->kind_at(world_x, world_y, world_z) : Cave_Kind::None;

    World_Sample s;
    s.world_x = world_x; s.world_y = world_y; s.world_z = world_z;
    s.temperature = column.temperature;
    s.humidity = column.humidity;
    s.continentalness = column.continentalness;
    s.erosion = column.erosion;
    s.weirdness = column.weirdness;
    s.depth = column.depth_parameter;
    s.surface_height = column.surface_height;
    s.mountainness = column.mountainness;
    s.slope = column.slope;
    s.near_ocean = column.near_ocean;
    s.cave_density = cave != Cave_Kind::None ? 1.0 : 0.0;
    s.surface_connection = 0.0;   // связность с поверхностью теперь задана входами сети (см. Cave_Network)
    s.water_connection = cave == Cave_Kind::Water ? 1.0 : 0.0;
    s.sky_anchor_valid = world_y > 200 && sky_island_block(world_x, world_y, world_z);
    return s;
}

World_Sample World_Generator::sample_with_connections(int world_x, int world_y, int world_z,
                                                      double water_connection,
                                                      double surface_connection) const {
    World_Sample s = sample(world_x, world_y, world_z);
    s.water_connection = clamp01(water_connection);
    s.surface_connection = clamp01(surface_connection);
    return s;
}

Biome_Id World_Generator::biome_id(int world_x, int world_y, int world_z) const {
    if (m_dimension->terrain != Terrain_Mode::Noise) return m_biome;
    const Column column = column_at(world_x, world_z);
    const Cave_Kind cave = m_dimension->caves
        ? m_cave_network->kind_at(world_x, world_y, world_z) : Cave_Kind::None;
    return biome_at(world_x, world_y, world_z, column, cave);
}

namespace {
bool visual_surface_representative(int footprint) noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_REPRESENTATIVE_MATERIAL");
        return !v||v[0]!='0';
    }();
    // Random single-block minority materials must not paint entire broad
    // tiles. Pick the natural median roll only for a coarse visual patch;
    // actual one/two-block samples retain the exact source material.
    return enabled&&footprint>=4;
}
}
std::pair<int,Block_Types> World_Generator::surface_visual_sample(int world_x,int world_z,int footprint) const {
    const auto c=column_at(world_x,world_z);
    return {c.height,surface_block_for(world_x,world_z,c,visual_surface_representative(footprint))};
}
std::pair<int,Block_Types> World_Generator::surface_visual_hydro_sample(int world_x,int world_z,int footprint) const {
    const auto c=column_at(world_x,world_z);
    if(c.height>=kSeaLevel&&m_dimension->rivers&&m_river_network){
        const auto river=m_river_network->column_at(world_x,world_z);
        // Match the base generator's upper-column rules: above analytic
        // terrain only the sea is filled, and an untouched solid cap must
        // not be replaced by a fictitious river.
        const int top=std::min(c.height,river.water);
        if(river.river&&top>river.bed&&top>=kSeaLevel&&
           c.height<=std::max(river.top,river.water))
            return {top,Block_Types::Water};
    }
    return {c.height,surface_block_for(world_x,world_z,c,visual_surface_representative(footprint))};
}
std::shared_ptr<const Chunk_Residency::Far_Sky_Frame> World_Generator::surface_visual_sky(
        int center_x,int center_z,int half_columns,std::stop_token stop,std::shared_ptr<const Chunk_Residency::Far_Sky_Frame> previous) const {
    if(!m_dimension->sky_islands||!uses_fp32_generation()||!m_fp32_climate||
       !Chunk_Residency::far_sky_enabled())return {};
    constexpr int chunk=Config::chunk_size,reach=430,lattice=384;
    const int minX=(center_x-half_columns)*chunk,maxX=(center_x+half_columns)*chunk;
    const int minZ=(center_z-half_columns)*chunk,maxZ=(center_z+half_columns)*chunk;
    Worldgen_FP32::Sky::Anchor_Cache memo;
    Worldgen_FP32::Sky kernel(*m_fp32_climate,Config::world_min_y,Config::world_max_y,&memo);
    std::vector<std::array<int,2>> anchors;
    for(int gz=kernel.skyFloorDiv(minZ-reach-lattice,lattice);gz<=kernel.skyFloorDiv(maxZ+reach+lattice,lattice);++gz)
      for(int gx=kernel.skyFloorDiv(minX-reach-lattice,lattice);gx<=kernel.skyFloorDiv(maxX+reach+lattice,lattice);++gx){
        if(stop.stop_requested())return {};
        const auto h=kernel.skyHash(gx,gz,m_seed,0x51a7u);
        const int x=gx*lattice+48+int(h.x&255u),z=gz*lattice+48+int((h.x>>8u)&255u);
        if(x+reach<minX||x-reach>=maxX||z+reach<minZ||z-reach>=maxZ)continue;
        const int y=kernel.skyAnchorHeight(x,z,h,m_dimension->ground);
        if(y>=180&&y<=Config::world_max_y+80)anchors.push_back({x,z});
      }
    const auto sample=[&](int x,int z){
        const auto c=kernel.skyColumn(x,z,m_seed,Config::world_max_y,m_dimension->ground);
        std::array<glm::ivec2,19> ranges{};
        std::copy_n(c.ranges,ranges.size(),ranges.begin());return ranges;
    };
    return Chunk_Residency::build_far_sky(center_x,center_z,half_columns,anchors,sample,stop,std::move(previous));
}
std::shared_ptr<const Chunk_Residency::Far_Settlement_Frame> World_Generator::surface_visual_settlements(
        int center_x,int center_z,int half_columns,std::stop_token stop) const {
    using namespace Chunk_Residency;
    if(!far_settlements_enabled()||!m_structures||!m_dimension->villages||!m_dimension->ground||
       m_dimension->terrain!=Terrain_Mode::Noise||m_dimension->id!=Dimension_Id::Overworld)return {};
    const auto& pack=Structure_Pack::instance();if(!pack.ready())return {};
    constexpr int size=Config::chunk_size,cell=Structure_Placement::kCellSize;
    constexpr int safe=INT32_MAX/size-1024;
    if(std::abs(int64_t(center_x))>safe||std::abs(int64_t(center_z))>safe)return {};
    const int radius=std::min(half_columns,64)*size;
    const int x=center_x*size,z=center_z*size;
    const int minX=x-radius,minZ=z-radius,maxX=x+radius,maxZ=z+radius;
    const int a=far_settlement_floor(x,cell),b=far_settlement_floor(z,cell);
    struct Candidate{int x,z,dist;};std::vector<Candidate> candidates;
    const int reach=Structure_Placement::kRadiusMax+12;
    for(int cz=far_settlement_floor(minZ-reach,cell);cz<=far_settlement_floor(maxZ+reach,cell);++cz)
      for(int cx=far_settlement_floor(minX-reach,cell);cx<=far_settlement_floor(maxX+reach,cell);++cx)
        candidates.push_back({cx,cz,std::max(std::abs(cx-a),std::abs(cz-b))});
    std::stable_sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b){return a.dist<b.dist;});
    Far_Settlement_Builder builder;size_t sites=0;
    for(const auto c:candidates){
        if(stop.stop_requested())return {};
        if(!m_structures->village_in_window(c.x,c.z,minX,minZ,maxX-1,maxZ-1,12,true))continue;
        auto plan=m_structures->village_plan_in_cell(c.x,c.z);if(!plan)continue;
        size_t voxels=0,patches=0;
        for(const auto& inst:plan->buildings){
            const auto* t=inst.custom_template?inst.custom_template.get():pack.get(inst.template_id);
            if(t){voxels+=t->voxels.size();patches+=size_t((t->width+2)/2)*size_t((t->depth+2)/2);}
        }
        // Reject a complete settlement before admission when its conservative
        // upper bound exceeds the remaining budget.
        if(!builder.can_admit(voxels,patches))break;
        ++sites;
        for(const auto& inst:plan->buildings){
            const auto* t=inst.custom_template?inst.custom_template.get():pack.get(inst.template_id);
            if(!t)continue;
            if(!builder.add(*t,inst,minX,minZ,maxX,maxZ,[](Block_Types type){
                const auto& p=get_block_props(type);return p.is_solid&&p.state==Block_State::Solid;
            },stop))return {};
        }
        if(sites>=8)break;
    }
    return builder.finish(sites);
}
std::shared_ptr<const Chunk_Residency::Far_Settlement_Frame> World_Generator::surface_visual_landmarks(
        int center_x,int center_z,int half_columns,const std::shared_ptr<const Chunk_Residency::Far_Settlement_Frame>& base,
        std::stop_token stop) const {
    using namespace Chunk_Residency;
    if(!far_landmarks_enabled()||!m_structures||!m_dimension->ground||m_dimension->terrain!=Terrain_Mode::Noise||
       m_dimension->id!=Dimension_Id::Overworld||half_columns<=0)return base;
    constexpr int size=Config::chunk_size,reach=Temple_Regions::reach,safe=INT32_MAX/size-1024;
    if(std::abs(int64_t(center_x))>safe||std::abs(int64_t(center_z))>safe)return base;
    const int x=center_x*size,z=center_z*size,radius=std::min(half_columns,64)*size;
    const int minX=x-radius,minZ=z-radius,maxX=x+radius,maxZ=z+radius;
    const bool heathwatch=heathwatch_landmarks_enabled(),dry=desert_cisterns_enabled();
    struct Candidate{int cx,cz,distance;bool temple,cistern;};
    std::vector<Candidate> candidates;
    for(int cz=Temple_Regions::floor_div(minZ-reach,Temple_Regions::cell_size);cz<=Temple_Regions::floor_div(maxZ-1+reach,Temple_Regions::cell_size);++cz)
    for(int cx=Temple_Regions::floor_div(minX-reach,Temple_Regions::cell_size);cx<=Temple_Regions::floor_div(maxX-1+reach,Temple_Regions::cell_size);++cx){
        if(stop.stop_requested())return base;
        if(!Temple_Regions::valid_region(cx,cz))continue;
        const bool temple=Temple_Regions::candidate(m_seed,cx,cz)||
          (m_classic_landmarks&&Temple_Regions::extra_candidate(m_seed,cx,cz))||
          (heathwatch&&Temple_Regions::heathwatch_candidate(m_seed,cx,cz));
        const bool cistern=dry&&Temple_Regions::dry_cistern_candidate(m_seed,cx,cz);
        if(!temple&&!cistern)continue;
        const auto [hx,hz]=Temple_Regions::centre(m_seed,cx,cz);
        if(hx+Temple_Regions::half_extent<minX||hx-Temple_Regions::half_extent>=maxX||
           hz+Temple_Regions::half_extent<minZ||hz-Temple_Regions::half_extent>=maxZ)continue;
        candidates.push_back({cx,cz,std::max(std::abs(hx-x),std::abs(hz-z)),temple,cistern});
    }
    std::stable_sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b){return a.distance<b.distance;});
    Far_Settlement_Builder builder;size_t probes=0,sites=0;
    for(const auto& c:candidates){
        if(stop.stop_requested())return base;
        if(probes++>=24||sites>=4)break;
        auto plan=c.temple?m_structures->temple_plan_in_cell(c.cx,c.cz,heathwatch):nullptr;
        if(!plan&&c.cistern)plan=m_structures->dry_cistern_plan_in_cell(c.cx,c.cz);
        if(!plan)continue;
        const auto& layout=plan->layout;
        // Keep whole visible structures within the optional sampling window.
        if(plan->x<minX||plan->z<minZ||int64_t(plan->x)+layout.size_x>maxX||int64_t(plan->z)+layout.size_z>maxZ)continue;
        if(!builder.can_admit(layout.blocks.size(),size_t((layout.size_x+2)/2)*size_t((layout.size_z+2)/2)))break;
        if(builder.add_landmark(*plan,base.get(),minX,minZ,maxX,maxZ,
            std::max(Config::world_min_y,((kSeaLevel-12-32+32)/32)*32),
            std::min(Config::world_max_y,(256/32)*32+31),[](Block_Types type){
                const auto& props=get_block_props(type);return props.is_solid&&props.state==Block_State::Solid;
            },stop))++sites;
    }
    if(stop.stop_requested())return base;
    return merge_far_landmarks(base,builder.finish(sites));
}
std::shared_ptr<const Chunk_Residency::Far_Entrance_Tile> World_Generator::surface_visual_entrances(int cx,int cz,std::stop_token stop) const {
    if(m_generation_algorithm!=9||m_dimension->terrain!=Terrain_Mode::Noise||!m_dimension->ground||!m_dimension->caves)return {};
    return Chunk_Residency::build_far_entrance_tile(cx,cz,m_seed,kSeaLevel,uint16_t(Block_Types::Stone),
        [this](int x,int z){return get_height(x,z);},stop);
}
std::optional<std::array<int,5>> World_Generator::surface_visual_tree(int x,int z,int span) const {
    using namespace Gpu_Tree_Overlay;
    // Representative candidate is the maximum of the very same anchor hash
    // inside a globally aligned sample group. The full species rule still
    // rejects neighbors, so accepted positions are real procedural anchors.
    int bx=x,bz=z;uint64_t best=0;
    for(int dz=0;dz<span;++dz)for(int dx=0;dx<span;++dx){
        const auto h=candidate_hash(x+dx,z+dz,m_seed,9);
        if(h>=best){best=h;bx=x+dx;bz=z+dz;}
    }
    const auto c=column_at(bx,bz);
    if(c.biome==Biome_Id::Mushroom_Fields&&m_dimension->terrain==Terrain_Mode::Noise&&m_dimension->ground&&m_dimension->decorations){
        // At most one real anchor in the existing representative query.
        // Skip all nonfungal representative patches without additional work.
        if(span<=0||span>128||int64_t(x)+span>=INT32_MAX-64||int64_t(z)+span>=INT32_MAX-64||
           x<=INT32_MIN+64||z<=INT32_MIN+64)return {};
        for(int gz=floor_div(z,mushroom_cell);gz<=floor_div(z+span-1,mushroom_cell);++gz)
            for(int gx=floor_div(x,mushroom_cell);gx<=floor_div(x+span-1,mushroom_cell);++gx){
                const auto site=mushroom_site(gx,gz,m_seed);
                if(!site||site->x<x||site->x>=x+span||site->z<z||site->z>=z+span)continue;
                if(auto y=natural_mushroom_height(site->x,site->z,site->species,Config::world_min_y,Config::world_max_y,true))
                    return std::array<int,5>{site->x,*y,site->z,site->species==Block_Types::Mushroom?
                        Mushroom_Growth::far_red:Mushroom_Growth::far_brown,0};
            }
        return {};
    }
    if(c.biome==Biome_Id::Ice_Fields&&m_dimension->terrain==Terrain_Mode::Noise&&m_dimension->ground&&m_dimension->decorations){
        if(span<=0||span>128||int64_t(x)+span>=INT32_MAX-64||int64_t(z)+span>=INT32_MAX-64||
           x<=INT32_MIN+64||z<=INT32_MIN+64)return {};
        for(int gz=floor_div(z,Ice_Spire::spacing);gz<=floor_div(z+span-1,Ice_Spire::spacing);++gz)
            for(int gx=floor_div(x,Ice_Spire::spacing);gx<=floor_div(x+span-1,Ice_Spire::spacing);++gx){
                const auto site=Ice_Spire::anchor(gx,gz,m_seed);
                if(!site||site->x<x||site->x>=x+span||site->z<z||site->z>=z+span)continue;
                if(auto y=natural_ice_spire_height(site->x,site->z,site->variant,Config::world_min_y,Config::world_max_y,true))
                    return std::array<int,5>{site->x,*y,site->z,Ice_Spire::far_kind,site->variant};
            }
        return {};
    }
    if(c.height<kSeaLevel||c.slope>4.0)return {};
    const auto rule=species_rule(uint32_t(c.biome));
    if(rule.species==no_tree)return {};
    const auto surface=surface_block_for(bx,bz,c);
    if(surface==Block_Types::Air||surface==Block_Types::Water||surface==Block_Types::Snow_Block||
       surface==Block_Types::Ice||surface==Block_Types::Slime_Block||surface==Block_Types::Gravel)return {};
    const auto species=fallback_species(bx,bz,m_seed,uint32_t(c.biome));
    if(species==no_tree)return {};
    return std::array<int,5>{bx,c.height,bz,int(species),int(fallback_variant(bx,bz,species,m_seed))};
}
Biome_Id World_Generator::surface_biome_id(int world_x, int world_z) const {
    if (m_dimension->terrain != Terrain_Mode::Noise || m_dimension->single_biome)
        return m_biome;
    return column_at(world_x,world_z).biome;
}

std::optional<Biome_Id> World_Generator::try_biome_id(int world_x, int world_y, int world_z) const {
    if (m_dimension->terrain != Terrain_Mode::Noise) return m_biome;
    Cave_Kind cave = Cave_Kind::None;
    if (m_dimension->caves) {
        const auto ready = m_cave_network->try_kind_at(world_x, world_y, world_z);
        if (!ready) return std::nullopt;
        cave = *ready;
    }
    const Column column = column_at(world_x, world_z);
    return biome_at(world_x, world_y, world_z, column, cave);
}

int World_Generator::get_nether_biome(int world_x,int world_z) const {
    return m_dimension->terrain==Terrain_Mode::Nether
         ? m_fp32_dimensions->dimensionNetherBiome(world_x,world_z,m_seed) : 0;
}
std::string World_Generator::get_biome_name(int world_x, int world_y, int world_z) const {
    if(m_dimension->terrain==Terrain_Mode::Nether){
        static constexpr std::array<const char*,5> names={
            "Ember Barrens","Bloodroot Groves","Azure Sporewoods","Echo Valleys","Obsidian Deltas"
        };
        return names[size_t(get_nether_biome(world_x,world_z))];
    }
    if (m_dimension->terrain != Terrain_Mode::Noise) return m_dimension->display_name;
    const Column column = column_at(world_x, world_z);
    const Cave_Kind cave = m_dimension->caves
        ? m_cave_network->kind_at(world_x, world_y, world_z) : Cave_Kind::None;
    return biome_name(biome_at(world_x, world_y, world_z, column, cave));
}

bool World_Generator::cave_at(int world_x, int world_y, int world_z) const {
    if (m_dimension->terrain != Terrain_Mode::Noise || !m_dimension->caves) return false;
    const Cave_Kind cave = m_cave_network->kind_at(world_x, world_y, world_z);
    return cave != Cave_Kind::None;
}

Fast_Rng World_Generator::make_rng(int world_x, int world_z, int salt) const {
    return Fast_Rng(hash_position(world_x, world_z, m_seed, salt));
}

// ---------------------------------------------------------------------------
//  Пакетная генерация чанка
// ---------------------------------------------------------------------------
// Раньше Chunk::generate_blocks звал get_block 32768 раз, и каждый вызов заново
// считал ВЕСЬ климат колонки (около 30 выборок шума) плюс поиск связности пещер.
// Здесь колонка считается один раз на (x, z) — 1024 раза вместо 32768 — и дальше
// заполнение столбца это просто сравнения целых чисел.
// Нижний слой мира — мантийный камень во всех измерениях (аналог бедрока).
void World_Generator::generate_chunk(Chunk_Block_Grid& blocks,
                                     int chunk_x, int chunk_y, int chunk_z) const {
    Chunk_Block_Grid* output = &blocks;
    generate_chunks(&output, &chunk_y, 1, chunk_x, chunk_z);
}

void World_Generator::generate_chunk_column(const std::vector<Chunk*>& chunks) const {
    OC_ZONE("Gen::generate_chunk_column");
    if (chunks.empty() || !chunks.front()) return;
    const int chunk_x = chunks.front()->get_chunk_x();
    const int chunk_z = chunks.front()->get_chunk_z();

    std::vector<Chunk_Block_Grid*> outputs;
    std::vector<int> chunk_ys;
    outputs.reserve(chunks.size());
    chunk_ys.reserve(chunks.size());
    for (Chunk* chunk : chunks) {
        if (!chunk || chunk->get_chunk_x() != chunk_x || chunk->get_chunk_z() != chunk_z)
            continue;
        outputs.push_back(&chunk->get_blocks_mutable());
        chunk_ys.push_back(chunk->get_chunk_y());
    }
    if (!outputs.empty()) generate_chunks(outputs.data(), chunk_ys.data(), outputs.size(), chunk_x, chunk_z);
}

struct World_Generator::Prepared_Column {
    static constexpr size_t N = static_cast<size_t>(Config::chunk_size);
    static constexpr size_t Layer = N * N;
    static constexpr size_t Voxels = Chunk_Block_Grid::voxel_count;

    int chunk_x = 0;
    int chunk_z = 0;
    std::vector<int> chunk_ys;
    bool need_ground_columns = false;
    bool any_sky_range = false;
    bool need_caves = false;
    Terrain_Mode terrain = Terrain_Mode::Noise;
    struct Nether_Column {
        std::array<uint8_t,Layer> biome{};
        std::array<uint32_t,N> basalt{};
    };
    std::unique_ptr<Nether_Column> nether;
    // Полный климатический профиль нужен только при выборе материала поверхности.
    // Подготовленный столб хранит точную высоту, биом и уже выбранный материал.
    struct Material_Column {
        double surface_height = 0.0;
        int height = 0;
        Biome_Id biome = Biome_Id::Plains;
        Block_Types surface_material = Block_Types::Air;
    };
    static_assert(sizeof(Material_Column)==16);
    std::array<Material_Column, Layer> columns{};
    std::array<uint32_t,N> ridge_badlands{},ridge_forest{};
    std::array<int,N> row_min_height{};
    uint32_t wet_river_rows=0;

    // Unmodified terrain height (not solid_top: that also includes sea level and village markers).
    // These values are identical to get_height(x, z) for Noise terrain and are reused by the
    // initial skylight pass on every chunk Y, including parallel build jobs.
    std::array<int, Layer> terrain_heights{};
    std::array<int, Layer> solid_top{};
    std::array<River_Network::Column, Layer> river_columns{};
    // Legacy ore noise depends on each horizontal axis independently.
    // Integer-material algorithms do not need these coordinates at all.
    std::array<double,N> ore_x{};
    std::array<double,N> ore_z{};
    Subsurface_Coordinates ore_coordinates(size_t x,size_t z) const noexcept {
        return {ore_x[x],ore_z[z]};
    }
    // Две битовые маски строки вместо байта на воксель. Уровни за
    // пределами массива пещер не получают буфер.
    using Cave_Row = Cave_Network::Material_Row;
    static constexpr size_t CaveRows=Config::chunk_height*N;
    static constexpr auto NoCaveRows=std::numeric_limits<size_t>::max();
    std::vector<size_t> cave_offsets;
    std::vector<Cave_Row> caves;
    const Cave_Row* cave_section(size_t section) const noexcept {
        if(cave_offsets.empty() || cave_offsets[section]==NoCaveRows)return nullptr;
        return caves.data()+cave_offsets[section];
    }
    static Cave_Kind cave_material(Cave_Row row,uint32_t bit) noexcept {
        if(!(row.carved&bit))return Cave_Kind::None;
        return row.wet&bit?Cave_Kind::Water:Cave_Kind::Air;
    }
    Cave_Kind cave_at(size_t section,size_t voxel) const noexcept {
        const auto* rows=cave_section(section);
        return rows?cave_material(rows[voxel/N],uint32_t(1)<<(voxel%N)):Cave_Kind::None;
    }
    // FP32 sky islands: one X/Z profile supplies every requested level.
    // Bit 32 is the next voxel above this chunk, used for the grass cap.
    std::vector<uint64_t> sky_masks;
    std::vector<uint32_t> sky_layers;
    int highest_ground=std::numeric_limits<int>::min();
    // Written by validation worker before build jobs are enqueued; read-only thereafter.
    // 0 = CPU fallback for that voxel. No change to chunk serialization format.
    Gpu_Material_Result gpu_materials;
    Gpu_Material_Result gpu_base; // final base IDs; 0xffff is CPU fallback, 0 is air
};

void World_Generator::generate_chunks(Chunk_Block_Grid* const* outputs, const int* chunk_ys,
                                      size_t count, int chunk_x, int chunk_z) const {
    OC_ZONE("Gen::generate_chunks");
    if (!outputs || !chunk_ys || count == 0) return;
    std::vector<int> ys(chunk_ys, chunk_ys + count);
    auto prepared = prepare_chunk_column(chunk_x, chunk_z, ys);
    for (size_t i = 0; i < count; ++i) {
        if (outputs[i]) generate_prepared_chunk(prepared, i, *outputs[i]);
    }
}

std::shared_ptr<World_Generator::Prepared_Column> World_Generator::prepare_chunk_column(
    int chunk_x, int chunk_z, const std::vector<int>& chunk_ys) const {
    using PrepClock=std::chrono::steady_clock;
    static const bool phaseTrace=Mesh_Trace::on()&&std::getenv("OPTICRAFT_WORLDGEN_PHASE_TRACE");
    const auto stamp=[](){return phaseTrace?PrepClock::now():PrepClock::time_point{};};
    const auto us=[](auto start)->int64_t{return phaseTrace?std::chrono::duration_cast<std::chrono::microseconds>(PrepClock::now()-start).count():0;};
    const auto begin=stamp();int64_t landUs=0,riverUs=0,caveUs=0,skyUs=0;
    using Prepared = World_Generator::Prepared_Column;
    constexpr int N = Config::chunk_size;
    constexpr int H = Config::chunk_height;
    constexpr size_t Layer = Prepared::Layer;

    auto prepared = std::make_shared<Prepared>();
    prepared->chunk_x = chunk_x;
    prepared->chunk_z = chunk_z;
    prepared->chunk_ys = chunk_ys;
    prepared->terrain = m_dimension->terrain;
    if (chunk_ys.empty()) return prepared;
    if (m_dimension->terrain == Terrain_Mode::Nether && uses_fp32_generation()) {
        bool needs_biomes=false,needs_basalt=false;
        for(int cy:chunk_ys){
            const int64_t lo=int64_t(cy)*H,hi=lo+H-1;
            needs_biomes |= lo<512 && hi>=1;
            needs_basalt |= lo<=35 && hi>=1;
        }
        if(needs_biomes){
            auto info=std::make_unique<Prepared::Nether_Column>();
            const int x0=chunk_x*N,z0=chunk_z*N;
            for(int z=0;z<N;++z)for(int x=0;x<N;++x){
                const int biome=m_fp32_dimensions->dimensionNetherBiome(x0+x,z0+z,m_seed);
                info->biome[size_t(z)*N+x]=uint8_t(biome);
                if(needs_basalt && biome!=4 && m_fp32_dimensions->dimensionNetherBasalt(x0+x,z0+z))
                    info->basalt[z]|=uint32_t(1)<<x;
            }
            prepared->nether=std::move(info);
        }
    }
    if (m_dimension->terrain != Terrain_Mode::Noise) return prepared;

    const int start_x = chunk_x * N;
    const int start_z = chunk_z * N;
    const int64_t first_requested_y=int64_t(*std::min_element(chunk_ys.begin(),chunk_ys.end()))*H;
    const bool can_request_rivers = m_dimension->rivers && (m_generation_algorithm<8 ||
        std::any_of(chunk_ys.begin(),chunk_ys.end(),[](int cy){
            return int64_t(cy)*H+H-1>kSeaLevel-2;
        }));
    prepared->need_ground_columns = m_dimension->ground;
    for (int cy : chunk_ys) {
        const int y0 = cy * H;
        prepared->any_sky_range |= m_dimension->sky_islands && y0 + H - 1 >= 200;
    }

    if (!prepared->need_ground_columns && !prepared->any_sky_range) return prepared;

    if (prepared->need_ground_columns) {
        const auto landBegin=stamp();
        OC_ZONE("Gen::prepare column surface/climate");
        if(m_generation_algorithm!=2 && !uses_fp32_generation()){
            for(int i=0;i<N;++i){
                prepared->ore_x[i]=(start_x+i)*0.11;
                prepared->ore_z[i]=(start_z+i)*0.11;
            }
        }
        bool rivers_needed=false;
        for (int z = 0; z < N; ++z) {
            static_assert(N==32);
            Prepared_Biome_Row biomeRow(this,start_x,start_z+z,m_generation_algorithm==9);
            int row_low=std::numeric_limits<int>::max();
            for (int x = 0; x < N; ++x) {
                const size_t ci = static_cast<size_t>(z) * N + x;
                const int wx = start_x + x;
                const int wz = start_z + z;
                const auto column=column_at(wx,wz);
                prepared->columns[ci]={column.surface_height,column.height,column.biome,
                    surface_block_for(wx,wz,column)};
                prepared->terrain_heights[ci]=column.height;
                row_low=std::min(row_low,column.height);
                if(column.biome==Biome_Id::Badlands)prepared->ridge_badlands[z]|=uint32_t(1)<<x;
                if(column.biome==Biome_Id::Forest)prepared->ridge_forest[z]|=uint32_t(1)<<x;
                // block_in_column returns above-ground Air/Water before looking
                // at hydrology. Upper island handoff must not build an entire
                // CPU watershed for a profile no requested voxel can consume.
                rivers_needed |= can_request_rivers && first_requested_y<=prepared->columns[ci].height &&
                    (m_generation_algorithm<7 || column.height>=kSeaLevel);
                prepared->solid_top[ci] = std::max(prepared->columns[ci].height, kSeaLevel);
                prepared->highest_ground=std::max(prepared->highest_ground,prepared->solid_top[ci]);
            }
            prepared->row_min_height[z]=row_low;
        }
        landUs=us(landBegin);const auto riverBegin=stamp();
        if (rivers_needed && chunk_can_have_river(chunk_x,chunk_z)) {
            m_river_network->copy_chunk_columns(chunk_x,chunk_z,prepared->river_columns);
            // GPU получает те же пустые профили для неиспользуемых X/Z.
            for(size_t i=0;i<Layer;++i) {
                if(first_requested_y>prepared->terrain_heights[i])prepared->river_columns[i]={};
                if(prepared->river_columns[i].river)prepared->wet_river_rows|=uint32_t(1)<<(i/N);
            }
        }
        riverUs=us(riverBegin);
    }

    // Cache cave membership once per (x,z,y) voxel in the full prepared column, so each
    // parallel build task can read its own slice without touching region/cache locks.
    const auto caveBegin=stamp();
    prepared->need_caves = prepared->need_ground_columns && m_dimension->caves;
    if (prepared->need_caves) {
        OC_ZONE("Gen::prepare cave membership");
        static_assert(N==32 && H==32);
        size_t used=0;
        for(size_t ci=0;ci<chunk_ys.size();++ci){
            const int64_t y=int64_t(chunk_ys[ci])*H;
            if(y>Cave_Network::kNetworkMaxY || y+H-1<Cave_Network::kSealedMinY)continue;
            if(prepared->cave_offsets.empty())prepared->cave_offsets.assign(chunk_ys.size(),Prepared::NoCaveRows);
            prepared->cave_offsets[ci]=used;
            used+=Prepared::CaveRows;
        }
        prepared->caves.resize(used);
        for(size_t ci=0;ci<prepared->cave_offsets.size();++ci){
            const auto start=prepared->cave_offsets[ci];
            if(start!=Prepared::NoCaveRows){
                auto* rows=prepared->caves.data()+start;
                if(used==Prepared::CaveRows)
                    m_cave_network->stamp_material_rows_slice(chunk_x,chunk_z,chunk_ys[ci]*H,rows);
                else m_cave_network->stamp_material_rows(chunk_x,chunk_z,chunk_ys[ci]*H,rows);
            }
        }
    }
    caveUs=us(caveBegin);const auto skyBegin=stamp();
    if(prepared->any_sky_range && uses_fp32_generation() && m_fp32_climate){
        static_assert(H==32);
        prepared->sky_masks.resize(chunk_ys.size()*Layer);
        prepared->sky_layers.resize(chunk_ys.size());
        Worldgen_FP32::Sky::Anchor_Cache anchors;
        Worldgen_FP32::Sky kernel(*m_fp32_climate,Config::world_min_y,Config::world_max_y,&anchors);
        for(int z=0;z<N;++z)for(int x=0;x<N;++x){
            const auto sky=kernel.skyColumn(start_x+x,start_z+z,m_seed,Config::world_max_y,m_dimension->ground);
            for(size_t i=0;i<chunk_ys.size();++i){
                const int bottom=chunk_ys[i]*H;
                if(bottom+H-1<200)continue;
                uint64_t bits=0;
                for(const auto& range:sky.ranges){
                    if(range.x>range.y)break;
                    const int lo=std::max(0,range.x-bottom),hi=std::min(H,range.y-bottom);
                    if(lo<=hi)bits|=((uint64_t{1}<<(hi-lo+1))-1u)<<lo;
                }
                prepared->sky_masks[i*Layer+size_t(z)*N+x]=bits;
                prepared->sky_layers[i]|=uint32_t(bits);
            }
        }
    }
    if(phaseTrace){
        skyUs=us(skyBegin);
        Mesh_Trace::event("org_prepare_phase",chunk_x,chunk_z,chunk_ys.front(),landUs,riverUs,caveUs);
        Mesh_Trace::event("org_prepare_total",chunk_x,chunk_z,chunk_ys.front(),skyUs,us(begin),chunk_ys.size());
    }
    return prepared;
}

bool World_Generator::hybrid_gpu_level_supported(int chunk_y) const noexcept {
    return OwnedGpuRegionMode::cpuPreparedRegion(true,m_generation_algorithm,
        m_dimension->id==Dimension_Id::Overworld && m_dimension->terrain==Terrain_Mode::Noise &&
        m_dimension->ground,m_dimension->sky_islands,std::span<const int>(&chunk_y,1));
}

bool World_Generator::owned_gpu_identity_current(const Gpu_Owned_Worldgen_Identity& id) const {
    return id.world==this && id.epoch==m_cache_epoch && id.seed==m_seed &&
           id.dimension==static_cast<uint32_t>(get_dimension_id()) &&
           id.biome==static_cast<uint32_t>(get_biome()) && id.folder==get_generation_folder();
}

bool World_Generator::prepare_owned_gpu_input(int chunk_x,int chunk_y,int chunk_z,
                                             Gpu_Owned_Worldgen_Input& output,bool fp32Oracle,bool preferCpuRegion) const {
    if(uses_ridge_noise())return false;
    // Use CPU regional preparation only for the V4 ground world: the GPU still
    // performs the full 32^3 voxel material pass. Special dimensions retain
    // their autonomous Vulkan pipelines and exact per-dimension rules.
    const bool hybrid=OwnedGpuRegionMode::cpuPreparedRegion(preferCpuRegion,m_generation_algorithm,
        m_dimension->id==Dimension_Id::Overworld && m_dimension->terrain==Terrain_Mode::Noise &&
            m_dimension->ground,m_dimension->sky_islands,std::span<const int>(&chunk_y,1));
    if(autonomous_base_supported(std::span<const int>(&chunk_y,1)) && !hybrid){
        std::vector<Gpu_Owned_Worldgen_Input> column;
        if(!prepare_owned_gpu_column(chunk_x,chunk_z,{chunk_y},column,fp32Oracle,false))return false;
        output=std::move(column.front());return true;
    }
    if (m_dimension->terrain!=Terrain_Mode::Noise || !m_dimension->ground ||
        !m_noise_environment || !m_caves.gradients ||
        (m_dimension->caves && !m_cave_network) || (m_dimension->rivers && !m_river_network) ||
        (m_dimension->villages && !m_structures) ||
        chunk_y<Config::world_min_chunk_y || chunk_y>Config::world_max_chunk_y) return false;
    // Bound arithmetic before evaluating any regional or decoration coordinates.
    // The extreme coordinate fringe is left to the existing CPU path.
    constexpr int64_t margin=4096;
    const auto safe=[](int c) {
        const int64_t start=int64_t(c)*Config::chunk_size;
        return start>=int64_t(std::numeric_limits<int>::min())+margin &&
               start+Config::chunk_size<=int64_t(std::numeric_limits<int>::max())-margin;
    };
    if(!safe(chunk_x)||!safe(chunk_z))return false;
    Gpu_Owned_Worldgen_Input next;
    next.identity_={this,m_cache_epoch,m_seed,static_cast<uint32_t>(get_dimension_id()),
                    static_cast<uint32_t>(get_biome()),get_generation_folder()};
    next.x_=chunk_x;next.y_=chunk_y;next.z_=chunk_z;
    const auto prepared=prepare_chunk_column(chunk_x,chunk_z,{chunk_y});
    if(!prepared || !prepared->need_ground_columns || prepared->chunk_ys.size()!=1 ||
       prepared->chunk_ys[0]!=chunk_y || prepared->chunk_x!=chunk_x || prepared->chunk_z!=chunk_z) return false;
    // Unlike the legacy material-only selector, this path does not exclude
    // surface/air levels. The GPU completion certificate decides their validity.
    for(size_t p=0;p<next.columns_.size();++p) {
        const auto& column=prepared->columns[p];
        if(!std::isfinite(column.surface_height) ||
           static_cast<uint32_t>(column.biome)>=static_cast<uint32_t>(Biome_Id::Count)) return false;
        next.columns_[p].surface_height=column.surface_height;
        next.columns_[p].biome=static_cast<uint32_t>(column.biome);
    }
    if(!extract_gpu_base_region(prepared,{0},next.columns_,next.region_))return false;
    next.cpuPreparedRegion_=true;
    if(prepared->need_caves && int64_t(chunk_y)*32<=130 && int64_t(chunk_y)*32+31>=-150){
        try {auto packet=std::make_shared<Gpu_Cave_Dispatch::Packet>();
            if(export_gpu_cave_packet(chunk_x,chunk_z,*packet))next.cave_=std::move(packet);
        }catch(const std::exception&){} // optional GPU producer; reference is retained
    }
#ifdef OPTICRAFT_WORLDGEN_PARITY_AUDIT
    if(fp32Oracle && m_generation_algorithm!=2 && m_generation_algorithm!=4){
        Chunk_Block_Grid cpu;
        generate_prepared_chunk(prepared,0,cpu);
        std::array<Block_ID,Gpu_Base_Region::voxels> unpacked{};
        cpu.unpack(unpacked.data());
        next.fp32Oracle_.resize(Gpu_Base_Region::voxels/2);
        for(size_t v=0;v<next.fp32Oracle_.size();++v)
            next.fp32Oracle_[v]=uint32_t(unpacked[v*2]) | (uint32_t(unpacked[v*2+1])<<16u);
    }
#endif
    std::vector<uint32_t> commands;
    std::vector<Gpu_Tree_Overlay::Instance> trees;
    std::vector<Gpu_Tree_Overlay::Selection> selections;
    Generation_Overlay placement(chunk_x,chunk_y,chunk_z,commands,&trees,&selections);
    collect_generation_overlay(*this,placement);
    if(!next.overlay_.prepare_certified_snapshot(0,commands,std::move(trees),std::move(selections)) ||
       !owned_gpu_identity_current(next.identity_))return false;
    output=std::move(next);
    return true;
}

bool World_Generator::prepare_owned_gpu_column(int chunk_x,int chunk_z,const std::vector<int>& ys,
                                              std::vector<Gpu_Owned_Worldgen_Input>& output,bool fp32Oracle,bool preferCpuRegion) const {
    if(uses_ridge_noise())return false;
    const bool hybrid=OwnedGpuRegionMode::cpuPreparedRegion(preferCpuRegion,m_generation_algorithm,
        m_dimension->id==Dimension_Id::Overworld && m_dimension->terrain==Terrain_Mode::Noise &&
            m_dimension->ground,m_dimension->sky_islands,ys);
    if ((!autonomous_base_supported(ys) && (m_dimension->terrain!=Terrain_Mode::Noise || !m_dimension->ground)) ||
        !m_noise_environment || !m_caves.gradients ||
        (m_dimension->caves && !m_cave_network) || (m_dimension->rivers && !m_river_network) ||
        (m_dimension->villages && !m_structures) ||
        ys.empty() || ys.size()>Gpu_Base_Region::levels_reserved) return false;
    // Bound arithmetic before evaluating any regional or decoration coordinates.
    // The extreme coordinate fringe is left to the existing CPU path.
    constexpr int64_t margin=4096;
    const auto safe=[](int c) {
        const int64_t start=int64_t(c)*Config::chunk_size;
        return start>=int64_t(std::numeric_limits<int>::min())+margin &&
               start+Config::chunk_size<=int64_t(std::numeric_limits<int>::max())-margin;
    };
    if(!safe(chunk_x)||!safe(chunk_z))return false;
    for(size_t i=0;i<ys.size();++i)if(ys[i]<Config::world_min_chunk_y || ys[i]>Config::world_max_chunk_y ||
        std::find(ys.begin(),ys.begin()+i,ys[i])!=ys.begin()+i)return false;
    Gpu_Owned_Worldgen_Input next;
    next.identity_={this,m_cache_epoch,m_seed,static_cast<uint32_t>(get_dimension_id()),
                    static_cast<uint32_t>(get_biome()),get_generation_folder()};
    next.x_=chunk_x;next.z_=chunk_z;
    if(autonomous_base_supported(ys) && !hybrid){
        // Metadata only. Regional inputs are produced by VulkanRegionalWorldgen.
        // The conservative height is only a preview bound; never a material input.
        for(auto& c:next.columns_){c.surface_height=Config::world_max_y;c.padding=Gpu_Base_Region::enabled;}
        std::vector<Gpu_Owned_Worldgen_Input> result;result.reserve(ys.size());
        for(int y:ys){
            Gpu_Owned_Worldgen_Input level;level.identity_=next.identity_;level.x_=chunk_x;level.y_=y;level.z_=chunk_z;level.columns_=next.columns_;
            level.region_.reset(1,kSeaLevel,uint16_t(Block_Types::Water),uint16_t(Block_Types::Mantle_Stone));
            std::vector<uint32_t> commands;std::vector<Gpu_Tree_Overlay::Instance> trees;std::vector<Gpu_Tree_Overlay::Selection> selections;
            Generation_Overlay placement(chunk_x,y,chunk_z,commands,&trees,&selections,m_dimension->terrain==Terrain_Mode::Noise);collect_generation_overlay(*this,placement);
            if(!level.overlay_.prepare_certified_snapshot(0,commands,std::move(trees),std::move(selections)))return false;
            result.push_back(std::move(level));
        }
        if(!owned_gpu_identity_current(next.identity_))return false;
        output=std::move(result);return true;
    }
    const auto prepared=prepare_chunk_column(chunk_x,chunk_z,ys);
    if(!prepared || !prepared->need_ground_columns || prepared->chunk_ys!=ys || prepared->chunk_x!=chunk_x || prepared->chunk_z!=chunk_z) return false;
    // Unlike the legacy material-only selector, this path does not exclude
    // surface/air levels. The GPU completion certificate decides their validity.
    for(size_t p=0;p<next.columns_.size();++p) {
        const auto& column=prepared->columns[p];
        if(!std::isfinite(column.surface_height) ||
           static_cast<uint32_t>(column.biome)>=static_cast<uint32_t>(Biome_Id::Count)) return false;
        next.columns_[p].surface_height=column.surface_height;
        next.columns_[p].biome=static_cast<uint32_t>(column.biome);
    }
    std::vector<size_t> indices(ys.size());
    for(size_t i=0;i<ys.size();++i)indices[i]=i;
    Gpu_Base_Region combined;
    if(!extract_gpu_base_region(prepared,indices,next.columns_,combined) ||
       combined.data.size()!=Gpu_Base_Region::words(ys.size()))return false;
    if(prepared->need_caves && std::any_of(ys.begin(),ys.end(),[](int y){return int64_t(y)*32<=130 && int64_t(y)*32+31>=-150;})){
        try {auto packet=std::make_shared<Gpu_Cave_Dispatch::Packet>();
            if(export_gpu_cave_packet(chunk_x,chunk_z,*packet))next.cave_=std::move(packet);
        }catch(const std::exception&){} // optional GPU producer; reference is retained
    }
    std::vector<Gpu_Owned_Worldgen_Input> result;result.reserve(ys.size());
    for(size_t i=0;i<ys.size();++i){
        Gpu_Owned_Worldgen_Input level;
        level.identity_=next.identity_;level.x_=chunk_x;level.y_=ys[i];level.z_=chunk_z;
        level.columns_=next.columns_;level.cave_=next.cave_;
        level.cpuPreparedRegion_=true;
        auto& data=level.region_.data;
        data.reserve(Gpu_Base_Region::words(1));
        data.insert(data.end(),combined.data.begin(),combined.data.begin()+Gpu_Base_Region::cave_offset);
        auto begin=combined.data.begin()+Gpu_Base_Region::cave_offset+i*Gpu_Base_Region::cave_words;
        data.insert(data.end(),begin,begin+Gpu_Base_Region::cave_words);
    #ifdef OPTICRAFT_WORLDGEN_PARITY_AUDIT
    if(fp32Oracle && m_generation_algorithm!=2 && m_generation_algorithm!=4){
            Chunk_Block_Grid cpu;
            generate_prepared_chunk(prepared,i,cpu);
            std::array<Block_ID,Gpu_Base_Region::voxels> unpacked{};
            cpu.unpack(unpacked.data());
            level.fp32Oracle_.resize(Gpu_Base_Region::voxels/2);
            for(size_t v=0;v<level.fp32Oracle_.size();++v)
                level.fp32Oracle_[v]=uint32_t(unpacked[v*2]) | (uint32_t(unpacked[v*2+1])<<16u);
        }
#endif
        std::vector<uint32_t> commands;
        std::vector<Gpu_Tree_Overlay::Instance> trees;
        std::vector<Gpu_Tree_Overlay::Selection> selections;
        Generation_Overlay placement(chunk_x,ys[i],chunk_z,commands,&trees,&selections);
        collect_generation_overlay(*this,placement);
        if(!level.overlay_.prepare_certified_snapshot(0,commands,std::move(trees),std::move(selections)))return false;
        result.push_back(std::move(level));
    }
    if(!owned_gpu_identity_current(next.identity_))return false;
    output=std::move(result);return true;
}

bool World_Generator::extract_gpu_material_columns(
    const std::shared_ptr<Prepared_Column>& prepared,
    std::array<Gpu_Material_Column, Config::chunk_size * Config::chunk_size>& out,
    std::vector<int>& chunk_ys, std::vector<size_t>& original_indices,
    int& chunk_x, int& chunk_z) const {
    if(m_generation_algorithm==5)return false;
    if (!prepared || prepared->terrain != Terrain_Mode::Noise ||
        !prepared->need_ground_columns || prepared->chunk_ys.empty() ||
        prepared->chunk_ys.size() > 9 || !m_caves.gradients) return false;
    // A V6 CPU-only coordinate is not a failing GPU. Reject it before enqueue;
    // a backend refusal in the graphics pump otherwise disables acceleration for the whole world.
    if(uses_layered_ridge() && !Gpu_Fp32_Material::safeOrigin(prepared->chunk_x,prepared->chunk_z))return false;
    for (size_t i = 0; i < out.size(); ++i) {
        out[i].surface_height = prepared->columns[i].surface_height;
        out[i].biome = static_cast<uint32_t>(prepared->columns[i].biome);
    }
    // Bounded compute budget: at most two underground Y levels per column.
    // All other levels use the CPU material generator (GPU result entries = 0).
    int max_height = std::numeric_limits<int>::min();
    for (const auto& column : prepared->columns)
        max_height = std::max(max_height, column.height);
    for (size_t i = 0; i < prepared->chunk_ys.size() && original_indices.size() < 2; ++i) {
        const int cy = prepared->chunk_ys[i];
        if (cy * Config::chunk_height >= max_height - 4 ||
            cy * Config::chunk_height + Config::chunk_height - 1 < Config::world_min_y) continue;
        original_indices.push_back(i);
        chunk_ys.push_back(cy);
    }
    if (chunk_ys.empty()) return false;
    chunk_x = prepared->chunk_x;
    chunk_z = prepared->chunk_z;
    return true;
}

bool World_Generator::extract_gpu_base_region(
    const std::shared_ptr<Prepared_Column>& prepared, const std::vector<size_t>& indices,
    std::array<Gpu_Material_Column,1024>& columns, Gpu_Base_Region& region) const {
    if(uses_ridge_noise())return false;
    if (!prepared || prepared->terrain != Terrain_Mode::Noise || !prepared->need_ground_columns ||
        indices.empty() || indices.size() > Gpu_Material_Result::max_levels) return false;
    std::array<bool, Gpu_Material_Result::max_levels> seen{};
    if (prepared->chunk_ys.size() > seen.size()) return false;
    for (size_t i : indices) {
        if (i >= prepared->chunk_ys.size() || seen[i]) return false;
        seen[i] = true;
    }
    static_assert(static_cast<Block_ID>(Block_Types::Air) == 0);
    static_assert(static_cast<Block_ID>(Block_Types::Count) < Gpu_Base_Region::fallback);
    static_assert(Prepared_Column::Layer == Gpu_Base_Region::columns);
    static_assert(Prepared_Column::Voxels == Gpu_Base_Region::voxels);
    region.reset(indices.size(), kSeaLevel, static_cast<Block_ID>(Block_Types::Water),
                 static_cast<Block_ID>(Block_Types::Mantle_Stone));
    for (size_t p = 0; p < columns.size(); ++p) {
        const auto& c = prepared->columns[p];
        const int wx = prepared->chunk_x * Config::chunk_size + int(p % Config::chunk_size);
        const int wz = prepared->chunk_z * Config::chunk_size + int(p / Config::chunk_size);
        const auto& river = prepared->river_columns[p];
        // Surface and mantle choices are exactly the existing CPU biome policy.
        // At c.height, depth is in [0,1), so this never evaluates ore noise.
        region.profile(p, m_dimension->rivers && river.river, river.bed, river.water, river.top,
            static_cast<Block_ID>(c.surface_material),
            static_cast<Block_ID>(subsurface_block_for(wx, c.height, wz, c)));
        columns[p].padding = Gpu_Base_Region::enabled |
            (m_dimension->sky_islands ? Gpu_Base_Region::sky : 0u);
    }
    if (prepared->need_caves) {
        for (size_t j = 0; j < indices.size(); ++j) {
            const auto* rows=prepared->cave_section(indices[j]);
            if(!rows)continue;
            for(size_t row=0;row<Prepared_Column::CaveRows;++row){
                for(uint32_t bits=rows[row].carved;bits;bits&=bits-1){
                    const auto x=std::countr_zero(bits);
                    const bool wet=rows[row].wet&(uint32_t(1)<<x);
                    region.cave(j,row*Prepared_Column::N+x,wet?2:1);
                }
            }
        }
    }
    return true;
}

bool World_Generator::export_gpu_noise_tables(Gpu_Noise_Tables& out) const {
    return export_noise_tables(m_noise_environment.get(),m_caves.gradients.get(),out);
}

bool World_Generator::export_gpu_cave_seed_tables(Gpu_Noise_Tables& noise,Gpu_Cave_Dispatch::Tables& tables) const {
    return m_cave_network && m_cave_network->export_gpu_noise_tables(noise) && m_cave_network->export_gpu_tables(tables);
}

bool World_Generator::adopt_gpu_materials(
    const std::shared_ptr<Prepared_Column>& prepared,
    const std::vector<size_t>& original_indices,
    std::vector<uint32_t>&& materials, Gpu_Material_Result::Encoding encoding) const {
    if(m_generation_algorithm==5)return false;
    Gpu_Material_Result result;
    if (!prepared || !result.assign(prepared->chunk_ys.size(), original_indices,
                                    std::move(materials), encoding)) return false;
    static_assert(Prepared_Column::Voxels == Gpu_Material_Result::voxels);
#ifdef OPTICRAFT_WORLDGEN_PARITY_AUDIT
    if (!result.all_ids([](Block_ID id) {
        switch (static_cast<Block_Types>(id)) {
            case Block_Types::Air: case Block_Types::Stone: case Block_Types::Deep_Stone:
            case Block_Types::Rare_Mineral: case Block_Types::Diamond_Ore: case Block_Types::Gold_Ore:
            case Block_Types::Copper_Ore: case Block_Types::Lapis_Ore: case Block_Types::Coal_Ore:
            case Block_Types::Iron_Ore: case Block_Types::Mossy_Stone: return true;
            default: return false;
        }
    })) return false;
    // Exhaustive FP32/CPU material parity. A sparse 96-voxel sample is NOT
    // sufficient to certify FP32 threshold decisions. Zero remains the CPU
    // fallback marker; every nonzero GPU material is checked before adoption.
    constexpr size_t V = Prepared_Column::Voxels;
    constexpr size_t N = Config::chunk_size;
    for (size_t ci = 0; m_generation_algorithm!=4 && ci < prepared->chunk_ys.size(); ++ci) {
        if (!result.has_level(ci)) continue;
        for (size_t k = 0; k < V; ++k) {
            const int y = static_cast<int>(k / (N*N));
            const size_t p = k % (N*N);
            const int x = static_cast<int>(p % N);
            const int z = static_cast<int>(p / N);
            const uint32_t gpu = result.at(ci, k);
            if (gpu == 0) continue;
            const auto& column = prepared->columns[p];
            const int wx = prepared->chunk_x * static_cast<int>(N) + x;
            const int wz = prepared->chunk_z * static_cast<int>(N) + z;
            const int wy = prepared->chunk_ys[ci] * Config::chunk_height + y;
            const auto ore=prepared->ore_coordinates(x,z);
            if (wy < Config::world_min_y || wy > Config::world_max_y ||
                wy >= column.height || column.surface_height - wy <= 4.0 ||
                static_cast<Block_ID>(subsurface_block_for(wx, wy, wz, column,
                    &ore, wy * 0.11)) != gpu) return false;
        }
    }
#endif
    prepared->gpu_materials = std::move(result);
    return true;
}

bool World_Generator::adopt_gpu_base(
    const std::shared_ptr<Prepared_Column>& prepared, const std::vector<size_t>& indices,
    std::vector<uint32_t>&& materials) const {
    if(uses_ridge_noise())return false;
    Gpu_Material_Result result;
    if (!prepared || prepared->terrain != Terrain_Mode::Noise || !prepared->need_ground_columns ||
        !result.assign(prepared->chunk_ys.size(), indices, std::move(materials),
                       Gpu_Material_Result::Encoding::Packed16)) return false;
#ifdef OPTICRAFT_WORLDGEN_PARITY_AUDIT
    const auto allowed = [](Block_ID id) {
        switch (static_cast<Block_Types>(id)) {
            case Block_Types::Air: case Block_Types::Water:
            case Block_Types::Stone: case Block_Types::Deep_Stone: case Block_Types::Rare_Mineral:
            case Block_Types::Diamond_Ore: case Block_Types::Gold_Ore: case Block_Types::Copper_Ore:
            case Block_Types::Lapis_Ore: case Block_Types::Coal_Ore: case Block_Types::Iron_Ore:
            case Block_Types::Mossy_Stone: case Block_Types::Sand: case Block_Types::Gravel:
            case Block_Types::Red_Sand: case Block_Types::Mud: case Block_Types::Snow_Block:
            case Block_Types::Ice: case Block_Types::Grass: case Block_Types::Slime_Block: case Mushroom_Growth::mycelium: case Soil_Blocks::coarse_dirt: case Soil_Blocks::podzol:
            case Block_Types::Cloud_Stone: case Block_Types::Dirt: return true;
            default: return false;
        }
    };
#endif
    constexpr size_t V = Prepared_Column::Voxels, N = Config::chunk_size, L = N*N;
    constexpr Block_ID floor_id = static_cast<Block_ID>(Block_Types::Mantle_Stone);
    const auto expected_base = [&](size_t ci, size_t k, int wy) -> Block_ID {
        const size_t p = k % L;
        if (wy > prepared->solid_top[p]) return 0;
        const int wx = prepared->chunk_x * int(N) + int(p % N);
        const int wz = prepared->chunk_z * int(N) + int(p / N);
        const auto cave=prepared->cave_at(ci,k);
        const auto ore=prepared->ore_coordinates(p % N,p / N);
        return static_cast<Block_ID>(block_in_column(prepared->columns[p], wx, wy, wz,
            m_dimension->rivers ? &prepared->river_columns[p] : nullptr,
            prepared->need_caves ? &cave : nullptr,
            &ore, wy * 0.11));
    };
    for (size_t ci : indices) {
        uint32_t* words = result.mutable_level_words(ci);
        const int y0 = prepared->chunk_ys[ci] * Config::chunk_height;
        for (size_t y = 0; y < V / L; ++y) {
            const int wy = y0 + int(y);
            uint32_t* row = words + y * L / 2;
            // Validate deterministic layers exhaustively, including unsampled cells.
            if (wy < Config::world_min_y || wy > Config::world_max_y ||
                wy == Config::world_min_y || (m_dimension->sky_islands && wy >= 200)) {
                const uint32_t id = wy < Config::world_min_y || wy > Config::world_max_y ? 0u :
                    wy == Config::world_min_y ? floor_id : Gpu_Base_Region::fallback;
                const uint32_t pair = id | (id << 16u);
#ifdef OPTICRAFT_WORLDGEN_PARITY_AUDIT
                for (size_t w = 0; w < L/2; ++w) if (row[w] != pair) return false;
#endif
                continue;
            }
            for (size_t w = 0; w < L/2; ++w) {
                uint32_t pair = row[w];
                for (size_t lane = 0; lane < 2; ++lane) {
                    const unsigned shift = unsigned(lane * 16);
                    Block_ID id = Block_ID(pair >> shift);
                    if (id == Gpu_Base_Region::fallback) {
                        id = expected_base(ci, y * L + 2*w + lane, wy);
                        pair = (pair & ~(0xffffu << shift)) | (uint32_t(id) << shift);
                    }
#ifdef OPTICRAFT_WORLDGEN_PARITY_AUDIT
                    if (!allowed(id)) return false;
#endif
                }
                if (pair != row[w]) row[w] = pair;
            }
        }
#ifdef OPTICRAFT_WORLDGEN_PARITY_AUDIT
        // V4 uses the shared material kernel and prepared regional inputs.
        // Legacy algorithms still need exhaustive reconciliation.
        for (size_t k = 0; m_generation_algorithm!=4 && k < V; ++k) {
            const int wy = y0 + int(k / L);
            if (wy <= Config::world_min_y || wy > Config::world_max_y ||
                (m_dimension->sky_islands && wy >= 200)) continue;
            if (result.at(ci, k) != expected_base(ci, k, wy)) return false;
        }
#endif
    }
    prepared->gpu_base = std::move(result);
    return true;
}

const uint32_t* World_Generator::resolved_gpu_base(const std::shared_ptr<Prepared_Column>& prepared, size_t index) const {
    return prepared ? prepared->gpu_base.level_words(index) : nullptr;
}

std::optional<std::array<uint32_t,32>> World_Generator::prepared_overlay_cave_mask(
        const std::shared_ptr<Prepared_Column>& prepared,size_t index) const {
    static const bool enabled=[]{const char* v=std::getenv("OPTICRAFT_WORLDGEN_OVERLAY_CAVE_MASK");return !v||v[0]!='0';}();
    if(!enabled||m_generation_algorithm!=9||!prepared||index>=prepared->chunk_ys.size()||!prepared->need_caves)return {};
    const auto* rows=prepared->cave_section(index);
    if(!rows)return {};
    std::array<uint32_t,32> dry{};
    for(int y=0;y<32;++y)for(int z=0;z<32;++z){
        const auto& row=rows[y*32+z];dry[z]|=row.carved&~row.wet;
    }
    return dry;
}

const int* World_Generator::prepared_terrain_heights(
    const std::shared_ptr<Prepared_Column>& prepared) const {
    if (!prepared || prepared->terrain != Terrain_Mode::Noise || !prepared->need_ground_columns)
        return nullptr;
    return prepared->terrain_heights.data();
}

void World_Generator::generate_prepared_chunk(
    const std::shared_ptr<Prepared_Column>& prepared, size_t index,
    Chunk_Block_Grid& output) const {
    generate_prepared_chunk_impl(prepared, index, output, nullptr);
}

void World_Generator::generate_prepared_chunk(
    const std::shared_ptr<Prepared_Column>& prepared, size_t index,
    Chunk& chunk) const {
    generate_prepared_chunk_impl(prepared, index, chunk.get_blocks_mutable(), &chunk);
}

void World_Generator::generate_prepared_chunk_impl(
    const std::shared_ptr<Prepared_Column>& prepared, size_t index,
    Chunk_Block_Grid& output, Chunk* owner) const {
    OC_ZONE("Gen::generate_prepared_chunk_impl");
    if (!prepared || index >= prepared->chunk_ys.size()) return;
    constexpr int N = Config::chunk_size;
    constexpr int H = Config::chunk_height;
    constexpr size_t Layer = Prepared_Column::Layer;
    constexpr size_t Voxels = Prepared_Column::Voxels;
    const int start_y = prepared->chunk_ys[index] * H;
    const int start_x = prepared->chunk_x * N;
    const int start_z = prepared->chunk_z * N;

    // Each worker owns its scratch buffer. The final packing happens independently per chunk.
    thread_local std::vector<Block_ID> flat;
    flat.resize(Voxels);
    std::fill(flat.begin(), flat.end(), Block_ID{0});
    std::array<int, H> layer_non_air{};
    const auto publish = [&]() {
        // Mantle is part of final base terrain, before palette packing and metadata.
        // Previously it was applied to the grid afterwards, leaving layer counts stale.
        if (prepared->chunk_ys[index] == Config::world_min_chunk_y &&
            m_dimension->terrain != Terrain_Mode::End && m_dimension->terrain != Terrain_Mode::Nether) {
            const int local_y = Config::world_min_y - start_y;
            std::fill_n(flat.data() + static_cast<size_t>(local_y) * Layer, Layer,
                        static_cast<Block_ID>(Block_Types::Mantle_Stone));
            layer_non_air[local_y] = static_cast<int>(Layer);
        }
        output.assign_flat(flat.data());
        if (owner) owner->set_layer_block_counts(layer_non_air);
    };

    if (prepared->terrain == Terrain_Mode::Flat) {
        for (int y = 0; y < H; ++y) {
            const int world_y = start_y + y;
            if (world_y < Config::world_min_y || world_y > Config::world_max_y) continue;
            const Block_Types block = m_dimension->flat_block_at(world_y);
            if (block != Block_Types::Air) {
                std::fill_n(flat.data() + static_cast<size_t>(y) * Layer, Layer,
                            static_cast<Block_ID>(block));
                layer_non_air[y] = static_cast<int>(Layer);
            }
        }
        publish();
        return;
    }
    if (prepared->terrain == Terrain_Mode::End) {
        // Noise, distance and monolith lookup are independent of Y. The old path
        // recalculated them 32 times per X/Z (and also for pure-air chunks).
        if (start_y <= 112 && start_y + H - 1 >= 24) {
            for (int z = 0; z < N; ++z) for (int x = 0; x < N; ++x) {
                const End_Column_Shape shape = end_column_shape(start_x + x, start_z + z);
                for (int y = 0; y < H; ++y) {
                    const int wy = start_y + y;
                    const Block_Types type = end_column_block(shape, wy);
                    if (type == Block_Types::Air) continue;
                    flat[static_cast<size_t>(y) * Layer + z * N + x] = static_cast<Block_ID>(type);
                    ++layer_non_air[y];
                }
            }
        }
        publish();
        return;
    }
    if (prepared->terrain == Terrain_Mode::Nether) {
        const bool fp32=uses_fp32_generation();
        const auto* nether=prepared->nether.get();
        static const bool enable_nether_simd=[]{
            const char* value=std::getenv("OPTICRAFT_WORLDGEN_NETHER_SIMD");
            return !value || value[0]!='0';
        }();
        const bool bulk=enable_nether_simd && uses_ridge_noise() && N==32;
        static constexpr std::array<uint32_t,23> ids={
            uint32_t(Block_Types::Mantle_Stone),uint32_t(Block_Types::Nether_Rock),uint32_t(Block_Types::Nether_Ember),
            uint32_t(Block_Types::Basalt),uint32_t(Block_Types::Lava),uint32_t(Block_Types::End_Stone),
            uint32_t(Block_Types::Obsidian),uint32_t(Block_Types::Bloodroot_Soil),uint32_t(Block_Types::Azure_Spore_Soil),
            uint32_t(Block_Types::Cinder_Ash),uint32_t(Block_Types::Echo_Sand),uint32_t(Block_Types::Scoria),
            uint32_t(Block_Types::Blackglass),uint32_t(Block_Types::Nether_Quartz),uint32_t(Block_Types::Ember_Fungus_Stem),
            uint32_t(Block_Types::Ember_Fungus_Crown),uint32_t(Block_Types::Azure_Fungus_Stem),
            uint32_t(Block_Types::Azure_Fungus_Crown),uint32_t(Block_Types::Glow_Shard),uint32_t(Block_Types::Ancient_Alloy_Ore)};
        for (int y = 0; y < H; ++y) {
            const int wy = start_y + y;
            if (wy < Config::world_min_y || wy > Config::world_max_y) continue;
            if(wy<0||wy>512)continue;
            if(wy==0 || wy==512){
                std::fill_n(flat.data()+size_t(y)*Layer,Layer,Block_ID(Block_Types::Mantle_Stone));
                layer_non_air[y]=int(Layer);
                continue;
            }
            for (int z = 0; z < N; ++z){
              const int wz=start_z+z;std::array<float,N> density;
              const bool fast=bulk && m_fp32_dimensions->netherDensity32(density.data(),start_x,wy,wz);
              const uint32_t basalt=nether?nether->basalt[z]:0;
              for(int x=0;x<N;++x){
                const int wx=start_x+x,biome=nether?nether->biome[size_t(z)*N+x]:0;
                const bool spawn=wx>=-24&&wx<=24&&wz>=-24&&wz<=24&&wy>=59&&wy<=78;
                const Block_Types type=fast&&!spawn
                    ? Block_Types(m_fp32_dimensions->dimensionNetherClassifyKnownBasalt(
                        wx,wy,wz,m_seed,biome,density[x],int((basalt>>x)&1u),ids))
                    : fp32 ? Block_Types(m_fp32_dimensions->dimensionNetherBlockWithBiome(wx,wy,wz,m_seed,biome,ids))
                    : dimension_block(wx,wy,wz);
                if (type == Block_Types::Air) continue;
                flat[static_cast<size_t>(y) * Layer + z * N + x] = static_cast<Block_ID>(type);
                ++layer_non_air[y];
              }
            }
        }
        publish();
        return;
    }
    if (prepared->terrain == Terrain_Mode::Void ||
        (!prepared->need_ground_columns && !prepared->any_sky_range)) {
        publish();
        return;
    }

    const bool sky_range = m_dimension->sky_islands && start_y + H - 1 >= 200;
    const auto* sky = sky_range && !prepared->sky_masks.empty()
        ? prepared->sky_masks.data()+index*Layer : nullptr;
    const uint32_t* const gpu_materials = prepared->gpu_materials.level_words(index);
    const uint32_t* const gpu_base = prepared->gpu_base.level_words(index);
    static const bool enable_pairs=[]{
        const char* v=std::getenv("OPTICRAFT_WORLDGEN_ORE_PAIRS");
        return !v || std::string_view(v)!="0";
    }();
    const auto* cave_section=prepared->cave_section(index);
    const bool pair_ore=enable_pairs && uses_fp32_generation() && !gpu_base && !gpu_materials &&
        m_fp32_material.canPairMaterials();
    const bool ridge_row=enable_pairs && uses_layered_ridge() && !gpu_base &&
        Ridge_Ore_Heights::row32_fast();
    const auto ridge_seed=ridge_row?m_fp32_material.ridgeOreSeed():0u;
    static const bool enable_deep_rows=[]{
        const char* v=std::getenv("OPTICRAFT_WORLDGEN_DEEP_ROWS");
        return !v || v[0]!='0';
    }();
    const bool bulk_ground=enable_deep_rows && ridge_row && prepared->need_ground_columns && !gpu_materials;

    for (int y = 0; y < H; ++y) {
        const int world_y = start_y + y;
        if (world_y < Config::world_min_y || world_y > Config::world_max_y) continue;
        // The final floor is filled by publish(), independently of terrain/noise.
        // Do not decode or calculate the row that would immediately be overwritten.
        if (world_y == Config::world_min_y) continue;
        const bool sky_layer=sky_range && world_y>=200;
        const bool has_sky=sky_layer && (!sky || ((prepared->sky_layers[index]>>y)&1u));
        if(world_y>prepared->highest_ground && !has_sky && !gpu_base)continue;
        const double ore_noise_y = world_y * 0.11;
        Block_ID* const row = flat.data() + static_cast<size_t>(y) * Layer;
        // Sky island layers are CPU-authoritative even if an unsampled GPU ID is valid.
        const bool decoded_base = gpu_base && !(sky_range && world_y >= 200);
        if (decoded_base) {
            const auto decoded = Gpu_Material_Result::decode_base_layer<Layer>(
                gpu_base + static_cast<size_t>(y) * (Layer / 2), row);
            layer_non_air[y] = decoded.non_air;
            if (!decoded.has_fallback) continue;
        }
        for (int z = 0; z < N; ++z) {
            const size_t col_row = static_cast<size_t>(z) * N;
            const auto cave_row=cave_section?cave_section[y*N+z]:Prepared_Column::Cave_Row{};
            // At least five blocks beneath every surface and outside possible
            // river/sky overrides: all non-cave lanes go directly to the ore SIMD.
            // Keep the "carved but wet" lane and layer counts exact.
            if(bulk_ground && !has_sky && world_y+4<prepared->row_min_height[z] &&
               ((prepared->wet_river_rows & (uint32_t(1)<<z))==0u ||
                (m_generation_algorithm>=8 && world_y<=kSeaLevel-2))){
                auto* const dest=row+col_row;
                std::fill_n(dest,N,Block_ID(pending_cpu_ore));
                for(uint32_t bits=cave_row.carved;bits;bits&=bits-1){
                    const auto x=std::countr_zero(bits);
                    dest[x]=Block_ID(cave_row.wet&(uint32_t(1)<<x)?Block_Types::Water:Block_Types::Air);
                }
                layer_non_air[y]+=N-std::popcount(cave_row.carved&~cave_row.wet);
                Ridge_Ore_Heights::layeredRow32(ridge_seed,start_x,world_y,start_z+z,
                    prepared->terrain_heights.data()+col_row,prepared->ridge_badlands[z],
                    prepared->ridge_forest[z],uint16_t(pending_cpu_ore),cpu_material_ids,dest);
                continue;
            }
            // Распаковываем только текущую строку с пещерами. У пустых
            // строк общий нулевой буфер, у горячего чтения простой индекс.
            static constexpr std::array<Cave_Kind,N> empty_caves{};
            std::array<Cave_Kind,N> cave_scratch;
            const Cave_Kind* cave_values=empty_caves.data();
            if(cave_row.carved){
                cave_scratch.fill(Cave_Kind::None);
                for(uint32_t bits=cave_row.carved;bits;bits&=bits-1){
                    const auto x=std::countr_zero(bits);
                    const bool wet=cave_row.wet&(uint32_t(1)<<x);
                    cave_scratch[x]=wet?Cave_Kind::Water:Cave_Kind::Air;
                }
                cave_values=cave_scratch.data();
            }
            for (int x = 0; x < N; ++x) {
                const size_t cidx = col_row + x;
                if (decoded_base) {
                    if (row[cidx] != Gpu_Base_Region::fallback) continue;
                    row[cidx] = 0; // all CPU early exits must leave air, never the marker
                }
                const int world_x = start_x + x;
                const int world_z = start_z + z;
                Block_Types block = Block_Types::Air;
                if (has_sky && (sky ? ((sky[cidx]>>y)&1u) != 0u
                                    : sky_island_block(world_x,world_y,world_z))) {
                    const bool above=sky ? ((sky[cidx]>>(y+1))&1u) != 0u
                                         : sky_island_block(world_x,world_y+1,world_z);
                    block = above ? Block_Types::Cloud_Stone : Block_Types::Grass;
                } else if (!prepared->need_ground_columns) {
                    continue;
                } else if (world_y > prepared->solid_top[cidx]) {
                    continue;
                } else {
                    const Cave_Kind* cave_kind=prepared->need_caves?&cave_values[x]:nullptr;
                    const River_Network::Column* river_column = m_dimension->rivers
                        ? &prepared->river_columns[cidx] : nullptr;
                    // GPU result replaces only the ore/material phase. Rivers, cave masks,
                    // biomes and surface decisions are still resolved by the exact CPU path.
                    const size_t voxel_index = static_cast<size_t>(y) * Layer + cidx;
                    const uint32_t gpu_material = gpu_materials
                        ? Gpu_Material_Result::unpack(gpu_materials, voxel_index) : 0u;
                    const auto ore=prepared->ore_coordinates(x,z);
                    block = block_in_column(prepared->columns[cidx], world_x, world_y, world_z,
                        river_column, cave_kind, &ore, ore_noise_y,
                        static_cast<Block_Types>(gpu_material),pair_ore||ridge_row);
                }
                if (block != Block_Types::Air) {
                    row[cidx] = static_cast<Block_ID>(block);
                    ++layer_non_air[y];
                }
            }
            if(ridge_row){
                static_assert(N==32);
                Ridge_Ore_Heights::layeredRow32(ridge_seed,start_x,world_y,start_z+z,
                    prepared->terrain_heights.data()+col_row,prepared->ridge_badlands[z],
                    prepared->ridge_forest[z],uint16_t(pending_cpu_ore),cpu_material_ids,row+col_row);
            }else if(pair_ore){
                constexpr auto pending=Block_ID(pending_cpu_ore);
                for(int x=0;x<N;++x){
                    const size_t c=col_row+x;
                    if(row[c]!=pending)continue;
                    const auto& first=prepared->columns[c];
                    const int depth=first.height-world_y;
                    if(x+1<N && row[c+1]==pending){
                        const auto& second=prepared->columns[c+1];
                        const auto ids=m_fp32_material.materialCpuPair(start_x+x,world_y,start_z+z,
                            depth,second.height-world_y,uint32_t(first.biome),uint32_t(second.biome),cpu_material_ids);
                        row[c]=Block_ID(ids[0]);
                        row[c+1]=Block_ID(ids[1]);
                        ++x;
                    }else row[c]=Block_ID(m_fp32_material.materialCpu(start_x+x,world_y,start_z+z,
                        depth,uint32_t(first.biome),cpu_material_ids));
                }
            }
        }
    }
    // Current V9 finishes both CPU and GPU material inputs through this
    // common packed-grid path. Only 16 candidate cells of the y=0 section
    // are touched, using the already prepared surface biome; no extra noise.
    static_assert(N%8==0 && H==32);
    if(m_generation_algorithm==9&&start_y==0&&prepared->need_ground_columns){
        for(int z=0;z<N;z+=Emerald_Ore_Placement::spacing)
            for(int x=0;x<N;x+=Emerald_Ore_Placement::spacing){
                const auto p=Emerald_Ore_Placement::candidate(m_seed,
                    Emerald_Ore_Placement::cell(start_x+x),Emerald_Ore_Placement::cell(start_z+z));
                const int lx=p.x-start_x,lz=p.z-start_z;
                if(!emerald_mountain(prepared->columns[size_t(lz)*N+lx].biome))continue;
                auto& b=flat[size_t(p.y)*Layer+size_t(lz)*N+lx];
                if(Emerald_Ore_Placement::host(Block_Types(b)))b=Block_ID(Emerald_Ore_Placement::ore);
            }
    }
    publish();
}

bool World_Generator::chunk_can_have_river(int chunk_x,int chunk_z) const {
    if(m_generation_algorithm<7)return true;
    const int64_t xx=int64_t(chunk_x)*Config::chunk_size,zz=int64_t(chunk_z)*Config::chunk_size;
    if(xx<INT32_MIN||zz<INT32_MIN||xx>INT32_MAX-Config::chunk_size||zz>INT32_MAX-Config::chunk_size)return true;
    const int x0=int(xx),z0=int(zz);
    struct Result {int x=0,z=0;uint32_t epoch=0;bool possible=true;};
    static thread_local std::array<Result,512> last{};
    auto& entry=last[cache_index2(chunk_x,chunk_z,last.size()-1)];
    if(entry.x==chunk_x&&entry.z==chunk_z&&entry.epoch==m_cache_epoch)return entry.possible;
    entry={chunk_x,chunk_z,m_cache_epoch,false};
    // Convex interpolation of integer river anchors cannot exceed their maximum.
    // This is a bound on the river grid, not an estimate from a few chunk corners.
    static const bool rowProof=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_RIVER_ANCHOR_ROW");return !v||v[0]!='0';}();
    if(rowProof&&uses_layered_ridge()&&m_fp32_climate){
        // The usual land case exits on its first exact scalar anchor. A cold
        // submerged column may need all 81: batch uncached aligned anchors
        // with the identical Ridge row kernel. Never discard existing cache
        // hits; a mixed/warm row stays on the scalar cached path.
        if(get_height(x0,z0)>kSeaLevel)return entry.possible=true;
        constexpr int n=Config::chunk_size/4+1;
        std::array<double,n> heights{};
        for(int z=0;z<=Config::chunk_size;z+=4){
            unsigned missing=0;
            for(int k=0;k<n;++k){
                const int x=x0+k*4;
                const auto* slot=terrain_cache_slot(x,z0+z);
                if(slot->valid&&slot->epoch==m_cache_epoch&&slot->key_x==x&&slot->key_z==z0+z){
                    if(int(std::floor(slot->surface_height))>kSeaLevel)return entry.possible=true;
                }else missing|=1u<<k;
            }
            if(!missing)continue;
            if(std::popcount(missing)>=6&&m_fp32_climate->ridgeHeightRow(x0,z0+z,4,Config::world_min_y,Config::world_max_y,heights)){
                for(unsigned bits=missing;bits;bits&=bits-1)if(heights[std::countr_zero(bits)]>kSeaLevel)return entry.possible=true;
            }else for(unsigned bits=missing;bits;bits&=bits-1)
                if(get_height(x0+int(std::countr_zero(bits))*4,z0+z)>kSeaLevel)return entry.possible=true;
        }
        return false;
    }
    for(int z=0;z<=Config::chunk_size;z+=4)
        for(int x=0;x<=Config::chunk_size;x+=4)
            if(get_height(x0+x,z0+z)>kSeaLevel)return entry.possible=true;
    return false;
}

uint8_t World_Generator::generation_region_parts_for_layer(int y)const noexcept{
    static_assert(kRegionPartCaves==1&&kRegionPartRivers==2);
    return Chunk_Residency::region_parts_for_layer(y,Config::chunk_height,Cave_Network::kSealedMinY,
        Cave_Network::kNetworkMaxY,kDecorationMaxHeight,m_generation_algorithm);
}
uint8_t World_Generator::generation_region_missing_parts_at(int chunk_x,int chunk_z,uint8_t requested)const{
    if (!requested || m_dimension->terrain != Terrain_Mode::Noise || !m_dimension->ground) return 0;
    const int world_x = chunk_x * Config::chunk_size;
    const int world_z = chunk_z * Config::chunk_size;
    uint8_t missing = 0;
    if ((requested&kRegionPartCaves) && m_dimension->caves && m_cave_network && !m_cave_network->region_ready_at(world_x, world_z))
        missing |= kRegionPartCaves;
    if ((requested&kRegionPartRivers) && m_dimension->rivers && m_river_network && !m_river_network->region_ready_at(world_x, world_z))
        missing |= kRegionPartRivers;
    return missing;
}
uint8_t World_Generator::generation_region_missing_parts_for_chunk(int chunk_x,int chunk_z,uint8_t requested)const{
    uint8_t missing=generation_region_missing_parts_at(chunk_x,chunk_z,requested);
    if((missing&kRegionPartRivers)&&!chunk_can_have_river(chunk_x,chunk_z))missing&=~kRegionPartRivers;
    return missing;
}

bool World_Generator::generation_region_ready_for_chunk(int chunk_x, int chunk_z) const {
    return generation_region_missing_parts_for_chunk(chunk_x, chunk_z) == 0;
}

void World_Generator::prewarm_generation_region_parts_for_chunk(int chunk_x, int chunk_z,
                                                                 uint8_t parts,bool region_required) const {
    if (m_dimension->terrain != Terrain_Mode::Noise || !m_dimension->ground) return;

    const int world_x = chunk_x * Config::chunk_size;
    const int world_z = chunk_z * Config::chunk_size;
    // Cave and river regions are independent and can be built by separate worker tasks.
    if ((parts & kRegionPartCaves) && m_dimension->caves && m_cave_network)
        m_cave_network->prewarm_region_at(world_x, world_z);
    if ((parts & kRegionPartRivers) && m_dimension->rivers && m_river_network &&
        (region_required||chunk_can_have_river(chunk_x,chunk_z)))
        m_river_network->prewarm_region_at(world_x, world_z);
}

void World_Generator::prewarm_generation_region_for_chunk(int chunk_x, int chunk_z) const {
    prewarm_generation_region_parts_for_chunk(chunk_x, chunk_z,
        static_cast<uint8_t>(kRegionPartCaves | kRegionPartRivers));
}

int World_Generator::conservative_column_air_ceiling(int chunk_x, int chunk_z) const {
    if (m_dimension->terrain != Terrain_Mode::Noise || !m_dimension->ground)
        return std::numeric_limits<int>::max();

    const int start_x = chunk_x * Config::chunk_size;
    const int start_z = chunk_z * Config::chunk_size;
    const int last = Config::chunk_size - 1;
    const int probes[5][2] = {
        {0, 0}, {last, 0}, {0, last}, {last, last},
        {Config::chunk_size / 2, Config::chunk_size / 2}
    };
    int highest = std::numeric_limits<int>::min();
    for (const auto& p : probes)
        highest = std::max(highest, column_at(start_x + p[0], start_z + p[1]).height);

    // Keep the terrain's original conservative bound. Do not add the entire
    // terrain margin again on top of a known village roof: that would create
    // many unnecessary high-Y chunks around each settlement.
    int ceiling = highest + Config::chunk_size + 24;
    if (m_dimension->villages) {
        constexpr int R = Structure_Placement::kRadiusMax + 12;
        for (int cz = floordiv_int(start_z - R, Structure_Placement::kCellSize);
             cz <= floordiv_int(start_z + Config::chunk_size - 1 + R, Structure_Placement::kCellSize); ++cz)
            for (int cx = floordiv_int(start_x - R, Structure_Placement::kCellSize);
                 cx <= floordiv_int(start_x + Config::chunk_size - 1 + R, Structure_Placement::kCellSize); ++cx) {
                const auto site = m_structures->village_in_window(cx,cz,start_x,start_z,
                    start_x+Config::chunk_size-1,start_z+Config::chunk_size-1,12);
                if (!site) continue;
                const int near_x = std::clamp(site->x, start_x, start_x + Config::chunk_size - 1);
                const int near_z = std::clamp(site->z, start_z, start_z + Config::chunk_size - 1);
                const int dx = site->x - near_x, dz = site->z - near_z;
                if (static_cast<int64_t>(dx) * dx + static_cast<int64_t>(dz) * dz <=
                    static_cast<int64_t>(site->radius + 12) * (site->radius + 12))
                    ceiling = std::max(ceiling, get_height(site->x, site->z) + 24);
            }
    }
    return ceiling;
}

bool World_Generator::chunk_is_definitely_air(int chunk_x, int chunk_y, int chunk_z,
                                               std::optional<int> cached_air_ceiling) const {
    const int start_y = chunk_y * Config::chunk_height;
    if (chunk_y == Config::world_min_chunk_y && m_dimension->terrain != Terrain_Mode::Nether) return false;  // mantle
    switch (m_dimension->terrain) {
        case Terrain_Mode::Void: return true;
        case Terrain_Mode::Flat: return start_y > m_dimension->flat_top_y();
        case Terrain_Mode::Nether: return start_y > 512 || start_y + Config::chunk_height - 1 < 0;
        case Terrain_Mode::End: return start_y > 112 || start_y + Config::chunk_height - 1 < 24;
        case Terrain_Mode::Noise: break;
    }
    if (!m_dimension->ground)
        return !(m_dimension->sky_islands && start_y + Config::chunk_height - 1 >= 200);
    if (start_y <= kSeaLevel) return false;
    if (start_y + Config::chunk_height - 1 >= 200) return false;  // sky islands

    const int ceiling = cached_air_ceiling
        ? *cached_air_ceiling : conservative_column_air_ceiling(chunk_x, chunk_z);
    return start_y > ceiling;
}

// Village templates are overlaid in the existing chunk-finalization pass, after
// vegetation and before final palette compaction/heightmap update. A worker may
// modify ONLY its own chunk; plans/templates are immutable across workers.
void World_Generator::place_villages_in_chunk(Generation_Overlay& chunk) const {
    if (!m_dimension->villages || !m_dimension->ground ||
        m_dimension->terrain != Terrain_Mode::Noise) return;
    // Avoid even the pack lookup for the deep/very high chunk stacks.
    const int world_start_y = chunk.get_chunk_y() * Config::chunk_height;
    if (world_start_y > 240 || world_start_y + Config::chunk_height < kSeaLevel - 20) return;
    const auto& pack = Structure_Pack::instance();
    if (!pack.ready()) return; // Corrupt/missing asset: worldgen stays usable.

    constexpr int N = Config::chunk_size;
    constexpr int H = Config::chunk_height;
    const int x0 = chunk.get_chunk_x() * N;
    const int y0 = chunk.get_chunk_y() * H;
    const int z0 = chunk.get_chunk_z() * N;
    const int x1 = x0 + N - 1, y1 = y0 + H - 1, z1 = z0 + N - 1;
    constexpr int reach = Structure_Placement::kRadiusMax + 12;
    // Both nearby and negative-coordinate cells are handled with floor division.
    for (int cz = floordiv_int(z0 - reach, Structure_Placement::kCellSize);
         cz <= floordiv_int(z1 + reach, Structure_Placement::kCellSize); ++cz) {
        for (int cx = floordiv_int(x0 - reach, Structure_Placement::kCellSize);
             cx <= floordiv_int(x1 + reach, Structure_Placement::kCellSize); ++cx) {
            if(!m_structures->village_in_window(cx,cz,x0,z0,x1,z1,12,true))continue;
            auto plan = m_structures->village_plan_in_cell(cx, cz);
            if (!plan || plan->max_x < x0 || plan->min_x > x1 ||
                plan->max_z < z0 || plan->min_z > z1 ||
                plan->max_y < y0 || plan->min_y > y1) continue;

            // Stone road with 3-wide footprint. The GPU ordered template
            // covers all 45 writes per road tile; keep the exact CPU loop
            // when the catalog or instance capacity is unavailable.
            for (const auto& road : plan->roads) {
                if (road.x + 1 < x0 || road.x - 1 > x1 ||
                    road.z + 1 < z0 || road.z - 1 > z1 ||
                    road.y > y1 + 4 || road.y + 4 < y0) continue;
                if (chunk.capture_road(road.x,road.y,road.z)) continue;
                for (int dz = -1; dz <= 1; ++dz) {
                    const int wz = road.z + dz;
                    if (wz < z0 || wz > z1) continue;
                    for (int dx = -1; dx <= 1; ++dx) {
                        const int wx = road.x + dx;
                        if (wx < x0 || wx > x1) continue;
                        for (int dy = 0; dy <= 4; ++dy) {
                            const int wy = road.y + dy;
                            if (wy < y0 || wy > y1 || wy < Config::world_min_y ||
                                wy > Config::world_max_y) continue;
                            chunk.set_block(wx - x0, wy - y0, wz - z0,
                                dy == 0 ? Block_Types::Stone : Block_Types::Air);
                        }
                    }
                }
            }

            // The same loop handles 9x9 houses and the 65x65 fortress template;
            // an instance is clipped, never copied to a neighbouring chunk.
            for (const Structure_Instance& inst : plan->buildings) {
                const Structure_Template* t = inst.custom_template
                    ? inst.custom_template.get() : pack.get(inst.template_id);
                if (!t) continue;
                const int extent = std::max(t->width, t->depth) + 1;
                if (inst.entrance_world_x + extent < x0 ||
                    inst.entrance_world_x - extent > x1 ||
                    inst.entrance_world_z + extent < z0 ||
                    inst.entrance_world_z - extent > z1 ||
                    inst.base_world_y - 8 > y1 ||
                    inst.base_world_y + t->height < y0) continue;
                // Built-in rotated templates retain exact command order and
                // directional metadata on GPU. Custom layouts and unavailable
                // catalogs fall through to the established placement loop.
                if (chunk.capture_structure(inst)) continue;
                for (const Structure_Voxel& voxel : t->voxels) {
                    int x, y, z;
                    Structure_Pack::world_position(*t, inst, voxel, x, y, z);
                    if (x < x0 || x > x1 || y < y0 || y > y1 ||
                        z < z0 || z > z1 || y < Config::world_min_y ||
                        y > Config::world_max_y) continue;
                    const int lx = x - x0, ly = y - y0, lz = z - z0;
                    chunk.set_block(lx, ly, lz, voxel.type);
                    // Meta 0 is significant when a north-facing door is rotated:
                    // rotate low 2 facing bits and keep the upper-door flag.
                    if (voxel.type != Block_Types::Air &&
                        (voxel.meta != 0 || (voxel.flags & 1u))) {
                        const uint8_t meta = (voxel.flags & 1u)
                            ? static_cast<uint8_t>((voxel.meta & ~Block_Meta::direction_mask) |
                                ((voxel.meta + inst.rotation) & Block_Meta::direction_mask))
                            : voxel.meta;
                        chunk.set_meta(lx, ly, lz, meta);
                    }
                }
            }
        }
    }
}

Structure_Silhouette::Column World_Generator::structure_silhouette(int cx,int cz) const {
    Structure_Silhouette::Column out;out.x=cx;out.z=cz;
    if(!m_structures||!m_dimension->ground||
       m_dimension->terrain!=Terrain_Mode::Noise||m_dimension->id!=Dimension_Id::Overworld)return out;
    const int64_t xx=int64_t(cx)*32,zz=int64_t(cz)*32;
    if(xx<INT32_MIN+4096||xx>INT32_MAX-4096||zz<INT32_MIN+4096||zz>INT32_MAX-4096)return out;
    const int x0=int(xx),z0=int(zz),x1=x0+31,z1=z0+31;
    const auto& pack=Structure_Pack::instance();
    constexpr int reach=Structure_Placement::kRadiusMax+12;
    size_t inspected=0;
    if(m_dimension->villages&&pack.ready())
    for(int z=floordiv_int(z0-reach,Structure_Placement::kCellSize);z<=floordiv_int(z1+reach,Structure_Placement::kCellSize);++z)
        for(int x=floordiv_int(x0-reach,Structure_Placement::kCellSize);x<=floordiv_int(x1+reach,Structure_Placement::kCellSize);++x){
            if(!m_structures->village_in_window(x,z,x0,z0,x1,z1,12,true))continue;
            const auto plan=m_structures->village_plan_in_cell(x,z);
            if(!plan||plan->max_x<x0||plan->min_x>x1||plan->max_z<z0||plan->min_z>z1)continue;
            for(const auto& inst:plan->buildings){
                const auto* t=inst.custom_template?inst.custom_template.get():pack.get(inst.template_id);
                if(!t)continue;
                const int extent=std::max(t->width,t->depth)+1;
                if(inst.entrance_world_x+extent<x0||inst.entrance_world_x-extent>x1||
                   inst.entrance_world_z+extent<z0||inst.entrance_world_z-extent>z1)continue;
                // No unbounded scan of a custom template in the optional lane.
                // Reject the entire optional result if its local work exceeds
                // the cap; exact generation follows its normal path.
                if(t->voxels.size()>size_t(32768)-inspected){out.bins={};return out;}
                inspected+=t->voxels.size();
                Structure_Silhouette::accumulate(out,*t,inst,[](Block_Types type){
                    const auto& p=get_block_props(type);return p.is_solid&&p.state==Block_State::Solid;
                },((kSeaLevel-20-32+31)/32)*32,(240/32)*32+31);
            }
        }
    if(!out.empty())out.sources|=1;
    // Same candidate gates, origin and tile-sorted layout used by
    // place_temples_in_chunk. Only the above-surface structure is a distant
    // silhouette; basements, hidden rooms and other underground data stay
    // on the authoritative generation path.
    const bool heathwatch=heathwatch_landmarks_enabled(),dry=desert_cisterns_enabled();
    constexpr int templeReach=Temple_Regions::reach;
    for(int cz=Temple_Regions::floor_div(z0-templeReach,Temple_Regions::cell_size);
        cz<=Temple_Regions::floor_div(z1+templeReach,Temple_Regions::cell_size);++cz)
    for(int cx=Temple_Regions::floor_div(x0-templeReach,Temple_Regions::cell_size);
        cx<=Temple_Regions::floor_div(x1+templeReach,Temple_Regions::cell_size);++cx){
        if(!Temple_Regions::valid_region(cx,cz))continue;
        const bool temple=Temple_Regions::candidate(m_seed,cx,cz)||
            (m_classic_landmarks&&Temple_Regions::extra_candidate(m_seed,cx,cz))||
            (heathwatch&&Temple_Regions::heathwatch_candidate(m_seed,cx,cz));
        const bool cistern=dry&&Temple_Regions::dry_cistern_candidate(m_seed,cx,cz);
        if(!temple&&!cistern)continue;
        const auto [centerX,centerZ]=Temple_Regions::centre(m_seed,cx,cz);
        if(int64_t(centerX)+Temple_Regions::half_extent<x0||int64_t(centerX)-Temple_Regions::half_extent>x1||
            int64_t(centerZ)+Temple_Regions::half_extent<z0||int64_t(centerZ)-Temple_Regions::half_extent>z1)continue;
        auto plan=temple?m_structures->temple_plan_in_cell(cx,cz,heathwatch):nullptr;
        if(!plan&&cistern)plan=m_structures->dry_cistern_plan_in_cell(cx,cz);
        if(!plan)continue;
        const auto& layout=plan->layout;
        if(plan->x>x1||int64_t(plan->x)+layout.size_x-1<x0||
           plan->z>z1||int64_t(plan->z)+layout.size_z-1<z0)continue;
        const int lx0=std::max(0,x0-plan->x),lx1=std::min(layout.size_x-1,x1-plan->x);
        const int lz0=std::max(0,z0-plan->z),lz1=std::min(layout.size_z-1,z1-plan->z);
        for(int tz=lz0/Temple_Layout::tile_size;tz<=lz1/Temple_Layout::tile_size;++tz)
        for(int tx=lx0/Temple_Layout::tile_size;tx<=lx1/Temple_Layout::tile_size;++tx){
            const int tile=tz*Temple_Layout::tile_count+tx;
            const uint32_t first=layout.tile_offsets[size_t(tile)],last=layout.tile_offsets[size_t(tile+1)];
            if(last-first>size_t(32768)-inspected){out.bins={};out.sources=0;return out;}
            inspected+=last-first;
            for(uint32_t i=first;i<last;++i){
                const auto& b=layout.blocks[i];
                if(b.type==Block_Types::Air||b.y<5||b.x<lx0||b.x>lx1||b.z<lz0||b.z>lz1)continue;
                const int y=plan->y+b.y;
                // Exact generator accepts section origins <=256 and
                // excludes sections at or entirely below sea level minus 12.
                if(y<((kSeaLevel-12-32+32)/32)*32||y>(256/32)*32+31)continue;
                const auto& props=get_block_props(b.type);
                if(!props.is_solid||props.state!=Block_State::Solid)continue;
                out.insert(plan->x+b.x-x0,y,plan->z+b.z-z0,uint16_t(b.type));out.sources|=2;
            }
        }
    }
    return out;
}

bool World_Generator::export_gpu_village_overlay(int cx,int cy,int cz,Gpu_Template_Overlay::Packet& out) const {
    uint32_t first,last;
    if(!Gpu_Template_Overlay::y_interval(cy,first,last))return false;
    constexpr int64_t margin=4096;
    const auto safe=[](int c){const int64_t v=int64_t(c)*32;return v>=int64_t(INT32_MIN)+margin&&v+32<=int64_t(INT32_MAX)-margin;};
    if(!safe(cx)||!safe(cz))return false;
    const int y0=cy*32;
    if(!m_dimension->villages || !m_dimension->ground || m_dimension->terrain!=Terrain_Mode::Noise ||
       y0>240 || y0+32<kSeaLevel-20){out={};return true;}
    const auto& pack=Structure_Pack::instance();
    if(!pack.ready()){out={};return true;}
    if(!m_structures)return false;
    constexpr int reach=Structure_Placement::kRadiusMax+12;
    const int x0=cx*32,z0=cz*32;
    std::vector<std::shared_ptr<const Village_Plan>> keep;
    std::vector<const Village_Plan*> plans;
    for(int z=floordiv_int(z0-reach,Structure_Placement::kCellSize);z<=floordiv_int(z0+31+reach,Structure_Placement::kCellSize);++z)
        for(int x=floordiv_int(x0-reach,Structure_Placement::kCellSize);x<=floordiv_int(x0+31+reach,Structure_Placement::kCellSize);++x){
            auto plan=m_structures->village_plan_in_cell(x,z);
            if(plan){plans.push_back(plan.get());keep.push_back(std::move(plan));}
        }
    return Gpu_Template_Overlay::compile_villages(plans,pack,cx,cy,cz,out);
}

// ---------------------------------------------------------------------------
// Подземелья: независимый региональный план, пересекающий границы чанков.
// Каждый поток записывает только собственный чанк; соседний никогда не меняется.
void World_Generator::place_dungeons_in_chunk(Generation_Overlay& chunk) const {
    if (!m_structures || !m_dimension->ground || m_dimension->terrain!=Terrain_Mode::Noise)return;
    constexpr int N=Config::chunk_size,H=Config::chunk_height;
    const int64_t xx=int64_t(chunk.get_chunk_x())*N,zz=int64_t(chunk.get_chunk_z())*N;
    const int y0=chunk.get_chunk_y()*H;
    if(xx<INT32_MIN+256 || zz<INT32_MIN+256 || xx>INT32_MAX-256 || zz>INT32_MAX-256 ||
       y0>126 || y0+H<=12)return;
    const int x0=int(xx),z0=int(zz),x1=x0+N-1,z1=z0+N-1;
    const int y1=y0+H-1;
    constexpr int reach=Dungeon_Regions::reach;
    for(int cz=Dungeon_Regions::floor_div(z0-reach,Dungeon_Regions::cell_size);
        cz<=Dungeon_Regions::floor_div(z1+reach,Dungeon_Regions::cell_size);++cz)
      for(int cx=Dungeon_Regions::floor_div(x0-reach,Dungeon_Regions::cell_size);
          cx<=Dungeon_Regions::floor_div(x1+reach,Dungeon_Regions::cell_size);++cx){
        const auto plan=m_structures->dungeon_plan_in_cell(cx,cz);
        if(!plan)continue;
        if(plan->x>x1 || plan->x+plan->layout.size_x-1<x0 ||
           plan->z>z1 || plan->z+plan->layout.size_z-1<z0 ||
           plan->y>y1 || plan->y+plan->layout.size_y-1<y0)continue;
        for(const Dungeon_Block& b:plan->layout.blocks){
            const int x=plan->x+b.x,y=plan->y+b.y,z=plan->z+b.z;
            if(x>=x0&&x<=x1&&y>=y0&&y<=y1&&z>=z0&&z<=z1)
                chunk.set_block(x-x0,y-y0,z-z0,b.type);
        }
        if(stone_borer_nests_enabled())
            for(unsigned slot=0;slot<plan->layout.stone_borer_nest_count;++slot){
                const auto& b=plan->layout.stone_borer_nests[slot];
                const int x=plan->x+b.x,y=plan->y+b.y,z=plan->z+b.z;
                if(x>=x0&&x<=x1&&y>=y0&&y<=y1&&z>=z0&&z<=z1)
                    chunk.set_block(x-x0,y-y0,z-z0,b.type);
            }
    }
}

std::shared_ptr<const Dungeon_Plan> World_Generator::expedition_dungeon(int cell_x,int cell_z) const {
    if(!m_structures||!m_dimension->ground||m_dimension->terrain!=Terrain_Mode::Noise)return {};
    return m_structures->dungeon_plan_in_cell(cell_x,cell_z);
}

bool World_Generator::dungeon_chest_at(int x,int y,int z) const {
    if(!m_structures || !m_dimension->ground || m_dimension->terrain!=Terrain_Mode::Noise)return false;
    constexpr int reach=Dungeon_Regions::reach;
    for(int cz=Dungeon_Regions::floor_div(z-reach,Dungeon_Regions::cell_size);
        cz<=Dungeon_Regions::floor_div(z+reach,Dungeon_Regions::cell_size);++cz)
      for(int cx=Dungeon_Regions::floor_div(x-reach,Dungeon_Regions::cell_size);
          cx<=Dungeon_Regions::floor_div(x+reach,Dungeon_Regions::cell_size);++cx){
        const auto plan=m_structures->dungeon_plan_in_cell(cx,cz);
        if(!plan||y!=plan->y+1 || x<plan->x || x>=plan->x+plan->layout.size_x ||
           z<plan->z || z>=plan->z+plan->layout.size_z)continue;
        for(const auto& chest:plan->layout.chests)
            if(x==plan->x+chest.x && z==plan->z+chest.z)return true;
    }
    return false;
}

std::vector<glm::ivec3> World_Generator::nearby_dungeon_spawners(int x,int z,int radius) const {
    std::vector<glm::ivec3> out;
    if(!m_structures || !m_dimension->ground || m_dimension->terrain!=Terrain_Mode::Noise)return out;
    const int64_t minx=int64_t(x)-radius-Dungeon_Regions::reach,maxx=int64_t(x)+radius+Dungeon_Regions::reach;
    const int64_t minz=int64_t(z)-radius-Dungeon_Regions::reach,maxz=int64_t(z)+radius+Dungeon_Regions::reach;
    if(minx<INT32_MIN+512 || maxx>INT32_MAX-512 || minz<INT32_MIN+512 || maxz>INT32_MAX-512)return out;
    for(int cz=Dungeon_Regions::floor_div(int(minz),Dungeon_Regions::cell_size);
        cz<=Dungeon_Regions::floor_div(int(maxz),Dungeon_Regions::cell_size);++cz)
      for(int cx=Dungeon_Regions::floor_div(int(minx),Dungeon_Regions::cell_size);
          cx<=Dungeon_Regions::floor_div(int(maxx),Dungeon_Regions::cell_size);++cx){
        const auto plan=m_structures->dungeon_plan_in_cell(cx,cz);
        if(!plan)continue;
        const auto& s=plan->layout.spawner;
        const glm::ivec3 world{plan->x+s.x,plan->y+s.y,plan->z+s.z};
        if(std::abs(int64_t(world.x)-x)<=radius && std::abs(int64_t(world.z)-z)<=radius)
            out.push_back(world);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Abandoned mines: two levels, cross-chunk corridors and sparse chests.
// The same ordered overlay is consumed by CPU and native GPU worldgen.
void World_Generator::place_mines_in_chunk(Generation_Overlay& chunk) const {
    if(!m_structures || !m_dimension->ground || m_dimension->terrain!=Terrain_Mode::Noise)return;
    constexpr int N=Config::chunk_size,H=Config::chunk_height;
    const int64_t xx=int64_t(chunk.get_chunk_x())*N,zz=int64_t(chunk.get_chunk_z())*N;
    const int64_t yy=int64_t(chunk.get_chunk_y())*H;
    if(xx<INT32_MIN+1024 || zz<INT32_MIN+1024 || xx>INT32_MAX-1024 || zz>INT32_MAX-1024 ||
       yy>120 || yy+H<=12)return;
    const int x0=int(xx),z0=int(zz),x1=x0+N-1,z1=z0+N-1;
    const int y0=int(yy),y1=y0+H-1;
    constexpr int reach=Mine_Regions::reach;
    for(int cz=Mine_Regions::floor_div(z0-reach,Mine_Regions::cell_size);
        cz<=Mine_Regions::floor_div(z1+reach,Mine_Regions::cell_size);++cz)
      for(int cx=Mine_Regions::floor_div(x0-reach,Mine_Regions::cell_size);
          cx<=Mine_Regions::floor_div(x1+reach,Mine_Regions::cell_size);++cx){
        if(!Mine_Regions::valid_region(cx,cz)||!Mine_Regions::candidate(m_seed,cx,cz))continue;
        const auto [center_x,center_z]=Mine_Regions::centre(m_seed,cx,cz);
        if(int64_t(center_x)+Mine_Regions::half_extent<x0 ||
           int64_t(center_x)-Mine_Regions::half_extent>x1 ||
           int64_t(center_z)+Mine_Regions::half_extent<z0 ||
           int64_t(center_z)-Mine_Regions::half_extent>z1)continue;
        const auto plan=m_structures->mine_plan_in_cell(cx,cz);
        if(!plan)continue;
        if(plan->x>x1 || plan->x+plan->layout.size_x-1<x0 ||
           plan->z>z1 || plan->z+plan->layout.size_z-1<z0 ||
           plan->y>y1 || plan->y+plan->layout.size_y-1<y0)continue;
        // Pre-binned 16x16 XZ tiles. A chunk overlaps at most 3x3 tiles,
        // so distant galleries never incur a full-plan scan.
        const auto& layout=plan->layout;
        const int lx0=std::max(0,x0-plan->x),lx1=std::min(layout.size_x-1,x1-plan->x);
        const int lz0=std::max(0,z0-plan->z),lz1=std::min(layout.size_z-1,z1-plan->z);
        for(int tz=lz0/Mine_Layout::tile_size;tz<=lz1/Mine_Layout::tile_size;++tz)
          for(int tx=lx0/Mine_Layout::tile_size;tx<=lx1/Mine_Layout::tile_size;++tx){
            const int tile=tz*Mine_Layout::tile_count+tx;
            for(uint32_t i=layout.tile_offsets[std::size_t(tile)];
                i<layout.tile_offsets[std::size_t(tile+1)];++i){
                const Mine_Block& b=layout.blocks[i];
                const int64_t x=int64_t(plan->x)+b.x,y=int64_t(plan->y)+b.y,z=int64_t(plan->z)+b.z;
                if(x>=x0&&x<=x1&&y>=y0&&y<=y1&&z>=z0&&z<=z1)
                    chunk.set_block(int(x)-x0,int(y)-y0,int(z)-z0,b.type);
            }
          }
    }
}

bool World_Generator::mine_broods_enabled() const noexcept {
    return m_mine_broods&&m_classic_landmarks&&m_generation_algorithm==9u&&m_dimension&&
           m_dimension->id==Dimension_Id::Overworld&&m_dimension->ground&&m_dimension->terrain==Terrain_Mode::Noise;
}

std::vector<glm::ivec3> World_Generator::nearby_mine_broods(int x,int y,int z,int radius) const {
    std::vector<glm::ivec3> out;
    if(!mine_broods_enabled()||!m_structures||radius<0||radius>64)return out;
    // Mine_Regions::site clamps origin to [12,105]; this layout places webs
    // at foot level, +2/+11. Avoid any planning well above or below it.
    if(int64_t(y)+radius<14||int64_t(y)-radius>116)return out;
    constexpr int reach=Mine_Regions::reach, cell=Mine_Regions::cell_size;
    const int64_t minx=int64_t(x)-radius-reach,maxx=int64_t(x)+radius+reach;
    const int64_t minz=int64_t(z)-radius-reach,maxz=int64_t(z)+radius+reach;
    if(minx<INT32_MIN+1024||maxx>INT32_MAX-1024||minz<INT32_MIN+1024||maxz>INT32_MAX-1024)return out;
    // Query width at most 265 < cell size 384, hence at most four regions.
    for(int cz=Mine_Regions::floor_div(int(minz),cell);cz<=Mine_Regions::floor_div(int(maxz),cell);++cz)
      for(int cx=Mine_Regions::floor_div(int(minx),cell);cx<=Mine_Regions::floor_div(int(maxx),cell);++cx){
        if(!Mine_Regions::valid_region(cx,cz)||!Mine_Regions::candidate(m_seed,cx,cz))continue;
        const auto [mx,mz]=Mine_Regions::centre(m_seed,cx,cz);
        if(std::abs(int64_t(mx)-x)>radius+Mine_Regions::half_extent||
           std::abs(int64_t(mz)-z)>radius+Mine_Regions::half_extent)continue;
        // Use the same immutable plan adopted by generation, or rebuild once
        // through its bounded cache after opening a saved, already-built mine.
        const auto plan=m_structures->mine_plan_in_cell(cx,cz);
        if(!plan||!plan->layout.brood_web)continue;
        const auto& b=*plan->layout.brood_web;
        const glm::ivec3 at{plan->x+b.x,plan->y+b.y,plan->z+b.z};
        if(std::abs(int64_t(at.x)-x)<=radius&&std::abs(int64_t(at.y)-y)<=radius&&
           std::abs(int64_t(at.z)-z)<=radius)out.push_back(at);
    }
    return out;
}

bool World_Generator::mine_chest_at(int x,int y,int z) const {
    if(!m_structures || !m_dimension->ground || m_dimension->terrain!=Terrain_Mode::Noise)return false;
    const int64_t xx=x,zz=z;
    if(xx<INT32_MIN+1024 || zz<INT32_MIN+1024 || xx>INT32_MAX-1024 || zz>INT32_MAX-1024)return false;
    constexpr int reach=Mine_Regions::reach;
    for(int cz=Mine_Regions::floor_div(z-reach,Mine_Regions::cell_size);
        cz<=Mine_Regions::floor_div(z+reach,Mine_Regions::cell_size);++cz)
      for(int cx=Mine_Regions::floor_div(x-reach,Mine_Regions::cell_size);
          cx<=Mine_Regions::floor_div(x+reach,Mine_Regions::cell_size);++cx){
        const auto plan=m_structures->mine_plan_in_cell(cx,cz);
        if(!plan || y<plan->y || y>=plan->y+plan->layout.size_y ||
           x<plan->x || x>=plan->x+plan->layout.size_x ||
           z<plan->z || z>=plan->z+plan->layout.size_z)continue;
        for(const auto& chest:plan->layout.chests)
            if(x==plan->x+chest.x && y==plan->y+chest.y && z==plan->z+chest.z)return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Surface sanctuaries and ruins: sparse tile-indexed, deterministically
// placed after natural decorations in the shared CPU/native GPU overlay.
void World_Generator::place_temples_in_chunk(Generation_Overlay& chunk) const {
    if(!m_structures || !m_dimension->ground || m_dimension->terrain!=Terrain_Mode::Noise)return;
    constexpr int N=Config::chunk_size,H=Config::chunk_height;
    const int64_t xx=int64_t(chunk.get_chunk_x())*N,zz=int64_t(chunk.get_chunk_z())*N;
    const int64_t yy=int64_t(chunk.get_chunk_y())*H;
    if(xx<INT32_MIN+2048 || zz<INT32_MIN+2048 || xx>INT32_MAX-2048 || zz>INT32_MAX-2048 ||
       yy>256 || yy+H<=kSeaLevel-12)return;
    const int x0=int(xx),z0=int(zz),x1=x0+N-1,z1=z0+N-1;
    const int y0=int(yy),y1=y0+H-1;
    constexpr int reach=Temple_Regions::reach;
    const bool heathwatch=heathwatch_landmarks_enabled();
    const bool dry=desert_cisterns_enabled();
    const bool jungle_puzzle=jungle_shrine_puzzles_enabled();
    const bool named_huts=marsh_hut_residents_enabled();
    for(int cz=Temple_Regions::floor_div(z0-reach,Temple_Regions::cell_size);
        cz<=Temple_Regions::floor_div(z1+reach,Temple_Regions::cell_size);++cz)
      for(int cx=Temple_Regions::floor_div(x0-reach,Temple_Regions::cell_size);
          cx<=Temple_Regions::floor_div(x1+reach,Temple_Regions::cell_size);++cx){
        if(!Temple_Regions::valid_region(cx,cz))continue;
        const bool temple=Temple_Regions::candidate(m_seed,cx,cz) ||
           (m_classic_landmarks && m_dimension->id==Dimension_Id::Overworld &&
            Temple_Regions::extra_candidate(m_seed,cx,cz)) ||
           (heathwatch && Temple_Regions::heathwatch_candidate(m_seed,cx,cz));
        const bool cistern=dry&&Temple_Regions::dry_cistern_candidate(m_seed,cx,cz);
        if(!temple&&!cistern)continue;
        const auto [center_x,center_z]=Temple_Regions::centre(m_seed,cx,cz);
        if(int64_t(center_x)+Temple_Regions::half_extent<x0 ||
           int64_t(center_x)-Temple_Regions::half_extent>x1 ||
           int64_t(center_z)+Temple_Regions::half_extent<z0 ||
           int64_t(center_z)-Temple_Regions::half_extent>z1)continue;
        auto plan=temple?m_structures->temple_plan_in_cell(cx,cz,heathwatch):nullptr;
        if(!plan&&cistern)plan=m_structures->dry_cistern_plan_in_cell(cx,cz);
        if(!plan)continue;
        const auto& layout=plan->layout;
        if(plan->x>x1 || int64_t(plan->x)+layout.size_x-1<x0 ||
           plan->z>z1 || int64_t(plan->z)+layout.size_z-1<z0 ||
           plan->y>y1 || int64_t(plan->y)+layout.size_y-1<y0)continue;
        const int lx0=std::max(0,x0-plan->x),lx1=std::min(layout.size_x-1,x1-plan->x);
        const int lz0=std::max(0,z0-plan->z),lz1=std::min(layout.size_z-1,z1-plan->z);
        for(int tz=lz0/Temple_Layout::tile_size;tz<=lz1/Temple_Layout::tile_size;++tz)
          for(int tx=lx0/Temple_Layout::tile_size;tx<=lx1/Temple_Layout::tile_size;++tx){
            const int tile=tz*Temple_Layout::tile_count+tx;
            for(uint32_t i=layout.tile_offsets[size_t(tile)];i<layout.tile_offsets[size_t(tile+1)];++i){
                const Temple_Block& b=layout.blocks[i];
                const int64_t x=int64_t(plan->x)+b.x,y=int64_t(plan->y)+b.y,z=int64_t(plan->z)+b.z;
                if(x>=x0&&x<=x1&&y>=y0&&y<=y1&&z>=z0&&z<=z1){
                    chunk.set_block(int(x)-x0,int(y)-y0,int(z)-z0,b.type);
                    if(b.meta)chunk.set_meta(int(x)-x0,int(y)-y0,int(z)-z0,b.meta);
                }
            }
          }
        if(named_huts&&layout.kind==Temple_Kind::MarshHut){
            for(const auto p:Marsh_Hut::lamps){
                const int x=plan->x+p.x,y=plan->y+p.y,z=plan->z+p.z;
                if(x<x0||x>x1||z<z0||z>z1)continue;
                if(y-1>=y0&&y-1<=y1)chunk.set_block(x-x0,y-1-y0,z-z0,Block_Types::Mangrove_Planks);
                if(y>=y0&&y<=y1)chunk.set_block(x-x0,y-y0,z-z0,Marsh_Hut::lamp);
            }
        }
        if(jungle_puzzle&&layout.kind==Temple_Kind::JungleShrine){
            for(const auto& w:Jungle_Shrine_Puzzle::cells){
                const int x=plan->x+w.p.x,y=plan->y+w.p.y,z=plan->z+w.p.z;
                if(x<x0||x>x1||y<y0||y>y1||z<z0||z>z1)continue;
                chunk.set_block(x-x0,y-y0,z-z0,w.type);
                if(w.meta)chunk.set_meta(x-x0,y-y0,z-z0,w.meta);
            }
        }
    }
}

bool World_Generator::jungle_shrine_puzzles_enabled() const noexcept {
    return m_jungle_shrine_puzzles&&m_classic_landmarks&&m_generation_algorithm==9u&&m_dimension&&
           m_dimension->id==Dimension_Id::Overworld&&m_dimension->ground&&m_dimension->terrain==Terrain_Mode::Noise;
}

bool World_Generator::jungle_shrine_clue_at(int x,int y,int z) const {
    if(!jungle_shrine_puzzles_enabled()||!m_structures)return false;
    using namespace Temple_Regions;
    constexpr auto clue=Jungle_Shrine_Puzzle::clue;
    const int rx=Temple_Regions::floor_div(x,cell_size),rz=Temple_Regions::floor_div(z,cell_size);
    if(!valid_region(rx,rz)||(!candidate(m_seed,rx,rz)&&!extra_candidate(m_seed,rx,rz)))return false;
    const auto [cx,cz]=centre(m_seed,rx,rz);
    if(x!=cx-half_extent+clue.x||z!=cz-half_extent+clue.z)return false;
    const auto plan=m_structures->temple_plan_in_cell(rx,rz,heathwatch_landmarks_enabled());
    return plan&&plan->layout.kind==Temple_Kind::JungleShrine&&y==plan->y+clue.y;
}

std::optional<Temple_Chest_Info> World_Generator::temple_chest_info(int x,int y,int z) const {
    if(!m_structures || !m_dimension->ground || m_dimension->terrain!=Terrain_Mode::Noise)return std::nullopt;
    const int64_t xx=x,zz=z;
    if(xx<INT32_MIN+2048 || zz<INT32_MIN+2048 || xx>INT32_MAX-2048 || zz>INT32_MAX-2048)return std::nullopt;
    constexpr int reach=Temple_Regions::reach;
    const bool heathwatch=heathwatch_landmarks_enabled();
    const bool dry=desert_cisterns_enabled();
    for(int cz=Temple_Regions::floor_div(z-reach,Temple_Regions::cell_size);
        cz<=Temple_Regions::floor_div(z+reach,Temple_Regions::cell_size);++cz)
      for(int cx=Temple_Regions::floor_div(x-reach,Temple_Regions::cell_size);
          cx<=Temple_Regions::floor_div(x+reach,Temple_Regions::cell_size);++cx){
        if(!Temple_Regions::valid_region(cx,cz))continue;
        const bool temple=Temple_Regions::candidate(m_seed,cx,cz) ||
           (m_classic_landmarks && m_dimension->id==Dimension_Id::Overworld &&
            Temple_Regions::extra_candidate(m_seed,cx,cz)) ||
           (heathwatch && Temple_Regions::heathwatch_candidate(m_seed,cx,cz));
        const bool cistern=dry&&Temple_Regions::dry_cistern_candidate(m_seed,cx,cz);
        if(!temple&&!cistern)continue;
        const auto [center_x,center_z]=Temple_Regions::centre(m_seed,cx,cz);
        if(int64_t(center_x)-Temple_Regions::half_extent>x ||
           int64_t(center_x)+Temple_Regions::half_extent<x ||
           int64_t(center_z)-Temple_Regions::half_extent>z ||
           int64_t(center_z)+Temple_Regions::half_extent<z)continue;
        auto plan=temple?m_structures->temple_plan_in_cell(cx,cz,heathwatch):nullptr;
        if(!plan&&cistern)plan=m_structures->dry_cistern_plan_in_cell(cx,cz);
        if(!plan || y<plan->y || y>=plan->y+plan->layout.size_y ||
           x<plan->x || x>=plan->x+plan->layout.size_x ||
           z<plan->z || z>=plan->z+plan->layout.size_z)continue;
        if(auto chest=temple_chest_lookup(plan->layout,x-plan->x,y-plan->y,z-plan->z))return chest;
    }
    return std::nullopt;
}

void World_Generator::place_rift_shrines_in_chunk(Generation_Overlay& overlay) const {
    if(!rift_shrines_enabled()||!m_structures)return;
    using namespace Rift_Shrine;
    constexpr int n=Config::chunk_size,h=Config::chunk_height;
    const bool lower=rift_well_rooms_enabled();
    const int bottom=lower?lower_min_y:min_y;
    const int64_t xx=int64_t(overlay.get_chunk_x())*n,yy=int64_t(overlay.get_chunk_y())*h,zz=int64_t(overlay.get_chunk_z())*n;
    if(std::abs(xx)>coordinate_limit+2*cell_size||std::abs(zz)>coordinate_limit+2*cell_size||
       yy>180+max_y||yy+h<=kSeaLevel+min_sea_rise+bottom)return;
    const int x0=int(xx),y0=int(yy),z0=int(zz),x1=x0+n-1,y1=y0+h-1,z1=z0+n-1;
    const auto div=[](int v){return Dungeon_Regions::floor_div(v,cell_size);};
    for(int cz=div(z0-max_z);cz<=div(z1-min_z);++cz)
        for(int cx=div(x0-max_x);cx<=div(x1-min_x);++cx){
            const auto at=centre(m_seed,cx,cz);
            if(!at)continue;
            const auto [sx,sz]=*at;
            if(sx+max_x<x0||sx+min_x>x1||sz+max_z<z0||sz+min_z>z1)continue;
            const auto site=m_structures->rift_shrine_in_cell(cx,cz);
            if(!site||site->y+max_y<y0||site->y+bottom>y1)continue;
            for(int z=std::max(min_z,z0-sz);z<=std::min(max_z,z1-sz);++z)
                for(int x=std::max(min_x,x0-sx);x<=std::min(max_x,x1-sx);++x)
                    for(int y=std::max(bottom,y0-site->y);y<=std::min(max_y,y1-site->y);++y)
                        if(const auto b=room_cell(x,y,z,lower)){
                            overlay.set_block(x+sx-x0,y+site->y-y0,z+sz-z0,b->type);
                            if(b->meta||b->type==Block_Types::End_Portal_Frame||b->type==Block_Types::End_Portal_Frame_Filled)
                                overlay.set_meta(x+sx-x0,y+site->y-y0,z+sz-z0,b->meta);
                        }
        }
}

bool World_Generator::rift_well_chest_at(int x,int y,int z) const {
    using namespace Rift_Shrine;
    if(!rift_well_rooms_enabled()||!m_structures||std::abs(int64_t(x))>coordinate_limit||
       std::abs(int64_t(z))>coordinate_limit||y<kSeaLevel+min_sea_rise+lower_cache_y||y>180+lower_cache_y)return false;
    const int rx=Dungeon_Regions::floor_div(x-lower_cache_x,cell_size),
              rz=Dungeon_Regions::floor_div(z-lower_cache_z,cell_size);
    const auto at=centre(m_seed,rx,rz);
    if(!at||x!=at->first+lower_cache_x||z!=at->second+lower_cache_z)return false;
    const auto site=m_structures->rift_shrine_in_cell(rx,rz);
    return site&&y==site->y+lower_cache_y;
}

std::optional<glm::ivec3> World_Generator::locate_rift_shrine(int x,int z) const {
    using namespace Rift_Shrine;
    if(!rift_shrines_enabled()||!m_structures||std::abs(int64_t(x))>coordinate_limit||std::abs(int64_t(z))>coordinate_limit)
        return {};
    struct Candidate {int64_t distance;int cx,cz;};
    std::vector<Candidate> candidates;
    const auto div=[](int v){return Dungeon_Regions::floor_div(v,cell_size);};
    for(int cz=div(z-max_range-entrance_z);cz<=div(z+max_range-entrance_z);++cz)
        for(int cx=div(x-max_range);cx<=div(x+max_range);++cx){
            auto at=centre(m_seed,cx,cz);
            if(!at)continue;
            const int64_t dx=int64_t(at->first)+entrance_x-x,dz=int64_t(at->second)+entrance_z-z;
            const int64_t d=dx*dx+dz*dz;
            if(d<=int64_t(max_range)*max_range)candidates.push_back({d,cx,cz});
        }
    std::stable_sort(candidates.begin(),candidates.end(),[](auto a,auto b){return a.distance<b.distance;});
    for(std::size_t i=0;i<candidates.size()&&i<max_terrain_probes;++i){
        const auto site=m_structures->rift_shrine_in_cell(candidates[i].cx,candidates[i].cz);
        if(site)return glm::ivec3{site->x+entrance_x,site->y+entrance_y,site->z+entrance_z};
    }
    return {};
}

std::optional<glm::ivec3> World_Generator::locate_heathwatch_landmark(int x,int z) const {
    using namespace Temple_Regions;
    constexpr int max_range=6144;
    if(!heathwatch_landmarks_enabled()||!m_structures||
       std::abs(int64_t(x))>10'000'000||std::abs(int64_t(z))>10'000'000)return {};
    struct Candidate {int64_t d;int cx,cz;};
    std::vector<Candidate> candidates;
    for(int cz=Temple_Regions::floor_div(z-max_range,cell_size);cz<=Temple_Regions::floor_div(z+max_range,cell_size);++cz)
      for(int cx=Temple_Regions::floor_div(x-max_range,cell_size);cx<=Temple_Regions::floor_div(x+max_range,cell_size);++cx){
        if(!valid_region(cx,cz)||!heathwatch_candidate(m_seed,cx,cz))continue;
        const auto [px,pz]=centre(m_seed,cx,cz);
        const int64_t dx=int64_t(px)-x,dz=int64_t(pz)-z+heathwatch_entry_z-half_extent;
        const int64_t d=dx*dx+dz*dz;
        if(d<=int64_t(max_range)*max_range)candidates.push_back({d,cx,cz});
    }
    std::stable_sort(candidates.begin(),candidates.end(),[](auto a,auto b){return a.d<b.d;});
    for(const auto& c:candidates){
        const auto plan=m_structures->temple_plan_in_cell(c.cx,c.cz,true);
        if(plan&&plan->layout.kind==Temple_Kind::Heathwatch)
            return glm::ivec3{plan->x+heathwatch_entry_x,plan->y+heathwatch_entry_y,plan->z+heathwatch_entry_z};
    }
    return {};
}

std::vector<glm::ivec3> World_Generator::nearby_heathwatch_spawners(int x,int y,int z,int radius) const {
    using namespace Temple_Regions;
    if(!heathwatch_landmarks_enabled()||!m_structures||radius<0||radius>32||
       y<kSeaLevel-10||y>256||
       int64_t(x)<INT32_MIN+512||int64_t(x)>INT32_MAX-512||
       int64_t(z)<INT32_MIN+512||int64_t(z)>INT32_MAX-512)return {};
    std::vector<glm::ivec3> out;
    const int bound=radius+half_extent;
    for(int cz=Temple_Regions::floor_div(z-bound,cell_size);cz<=Temple_Regions::floor_div(z+bound,cell_size);++cz)
      for(int cx=Temple_Regions::floor_div(x-bound,cell_size);cx<=Temple_Regions::floor_div(x+bound,cell_size);++cx){
        if(!heathwatch_candidate(m_seed,cx,cz))continue;
        const auto [sx,sz]=centre(m_seed,cx,cz);
        if(std::abs(sx-x)>bound||std::abs(sz-z)>bound)continue;
        const auto plan=m_structures->temple_plan_in_cell(cx,cz,true);
        if(!plan||plan->layout.kind!=Temple_Kind::Heathwatch)continue;
        for(const auto& cage:plan->layout.spawners){
            const glm::ivec3 p{plan->x+cage.x,plan->y+cage.y,plan->z+cage.z};
            if(std::abs(p.x-x)<=radius&&std::abs(p.z-z)<=radius&&std::abs(p.y-y)<=12)out.push_back(p);
        }
    }
    return out;
}

bool World_Generator::village_night_watch_enabled() const noexcept {
    return m_village_night_watch&&m_generation_algorithm==9u&&m_dimension&&m_dimension->ground&&m_dimension->villages&&
           m_dimension->id==Dimension_Id::Overworld&&m_dimension->terrain==Terrain_Mode::Noise;
}
std::optional<Village_Watch::Site> World_Generator::village_watch_street(glm::ivec3 p) const {
    if(!village_night_watch_enabled()||!m_structures||!Village_Watch::valid_cell(p)||p.y<kSeaLevel-9)return {};
    const auto site=m_structures->village_territory_at(p.x,p.z);
    if(!site)return {};
    const auto plan=m_structures->village_plan_in_cell(floor_div(site->x,Structure_Placement::kCellSize),
                                                       floor_div(site->z,Structure_Placement::kCellSize));
    if(!plan)return {};
    int best=6*6+1;
    std::optional<Village_Watch::Site> near;
    for(const auto& road:plan->roads){
        const int x=road.x-p.x,z=road.z-p.z,y=road.y+1-p.y;
        if(std::abs(x)>6||std::abs(z)>6||std::abs(y)>2)continue;
        const int tx=road.x-site->x,tz=road.z-site->z;
        if(tx*tx+tz*tz<8*8)continue; // the center is a well, not dry road
        const int score=x*x+z*z+4*y*y;
        if(score>=best)continue;
        best=score;
        near=Village_Watch::Site{{road.x,road.y+1,road.z},{site->x,site->z},site->radius};
        if(!best)break;
    }
    return near;
}

bool World_Generator::marsh_hut_residents_enabled() const noexcept {
    return m_marsh_hut_residents&&m_classic_landmarks&&m_generation_algorithm==9u&&m_dimension&&
           m_dimension->id==Dimension_Id::Overworld&&m_dimension->ground&&m_dimension->terrain==Terrain_Mode::Noise;
}
std::optional<glm::ivec3> World_Generator::nearby_marsh_hut_home(glm::ivec3 p) const {
    using namespace Temple_Regions;
    constexpr int r=Marsh_Hut::discover_radius;
    if(!marsh_hut_residents_enabled()||!m_structures||
       std::abs(int64_t(p.x))>9999800||std::abs(int64_t(p.z))>9999800||
       p.y<kSeaLevel-16||p.y>260)return {};
    for(int rz=Temple_Regions::floor_div(p.z-r,cell_size);rz<=Temple_Regions::floor_div(p.z+r,cell_size);++rz)
      for(int rx=Temple_Regions::floor_div(p.x-r,cell_size);rx<=Temple_Regions::floor_div(p.x+r,cell_size);++rx){
        if(!valid_region(rx,rz)||!extra_candidate(m_seed,rx,rz))continue;
        const auto [cx,cz]=centre(m_seed,rx,rz);
        if(std::abs(cx-p.x)>r||std::abs(cz-p.z)>r)continue;
        const auto plan=m_structures->temple_plan_in_cell(rx,rz);
        if(!plan||plan->layout.kind!=Temple_Kind::MarshHut)continue;
        const auto h=glm::ivec3(plan->x,plan->y,plan->z)+Marsh_Hut::home_offset;
        if(std::abs(p.y-h.y)<=r)return h;
    }
    return {};
}

std::vector<glm::ivec3> World_Generator::nearby_snow_refuge_residents(int x,int y,int z,int radius) const {
    using namespace Temple_Regions;
    if(!snow_refuges_enabled()||!m_structures||radius<0||radius>32||y<kSeaLevel-12||y>256||
       std::abs(int64_t(x))>INT32_MAX-2048||std::abs(int64_t(z))>INT32_MAX-2048)return {};
    const int bound=radius+8;
    for(int cz=Temple_Regions::floor_div(z-bound,cell_size);cz<=Temple_Regions::floor_div(z+bound,cell_size);++cz)
      for(int cx=Temple_Regions::floor_div(x-bound,cell_size);cx<=Temple_Regions::floor_div(x+bound,cell_size);++cx){
        if(!valid_region(cx,cz)||!extra_candidate(m_seed,cx,cz))continue;
        const auto [sx,sz]=centre(m_seed,cx,cz);
        if(std::abs(sx-x)>bound||std::abs(sz-z)>bound)continue;
        const auto plan=m_structures->temple_plan_in_cell(cx,cz);
        if(!plan||!plan->layout.snow_refuge)continue;
        const auto p=glm::ivec3(plan->x+Snow_Refuge::patient_x,plan->y+Snow_Refuge::patient_y,plan->z+Snow_Refuge::patient_z);
        if(std::abs(p.x-x)<=radius&&std::abs(p.z-z)<=radius&&std::abs(p.y-y)<=radius)return {p};
      }
    return {};
}

// ---------------------------------------------------------------------------
//  Декорации
int World_Generator::end_city_surface(int x,int z) const {
    const auto shape=end_column_shape(x,z);
    if(!shape.island||shape.rift||shape.pillar_top>=0)return -1;
    const int y=int(std::floor(shape.top));
    return end_column_block(shape,y-2)==Block_Types::End_Stone?y:-1;
}
void World_Generator::place_end_city_in_chunk(Generation_Overlay& overlay) const {
    if(m_dimension->terrain!=Terrain_Mode::End)return;
    using namespace End_City;
    constexpr int N=Config::chunk_size,H=Config::chunk_height;
    const int64_t xx=int64_t(overlay.get_chunk_x())*N,zz=int64_t(overlay.get_chunk_z())*N,
                  yy=int64_t(overlay.get_chunk_y())*H;
    if(xx<INT32_MIN+4096||zz<INT32_MIN+4096||xx>INT32_MAX-4096||zz>INT32_MAX-4096||
        yy>78+End_Ship::roof||yy+H-1<56-6)return;
    const int x0=int(xx),z0=int(zz),y0=int(yy);
    const auto surface=[&](int x,int z){return end_city_surface(x,z);};
    const auto div=Dungeon_Regions::floor_div;
    // City and ship footprints are confined to the candidate's own cell.
    const auto intersects=[&](const auto& site,int a,int b,int c,int d){
        const auto p=world(site,a,c),q=world(site,b,d);
        return std::max(p.x,q.x)>=x0&&std::min(p.x,q.x)<x0+N&&
               std::max(p.z,q.z)>=z0&&std::min(p.z,q.z)<z0+N;
    };
    for(int cz=div(z0,cell);cz<=div(z0+N-1,cell);++cz)
      for(int cx=div(x0,cell);cx<=div(x0+N-1,cell);++cx){
        const auto center=anchor(m_seed,cx,cz);
        if(!center)continue;
        const bool town=intersects(*center,min_u,max_u,min_v,max_v);
        const bool ship=intersects(*center,End_Ship::min_u,End_Ship::max_u,End_Ship::min_v,End_Ship::max_v)&&
            End_Ship::candidate(m_seed,*center);
        if(!town&&!ship)continue;
        const auto candidate=validate(*center,surface);
        if(!candidate)continue;
        const auto& s=*candidate;
        const int first=std::max(y0-s.y,-6),last=std::min(y0+H-1-s.y,top);
        if(town)for(int v=min_v;v<=max_v;++v)for(int u=min_u;u<=max_u;++u){
            const auto p=world(s,u,v);
            const int lx=p.x-x0,lz=p.z-z0;
            if(lx<0||lx>=N||lz<0||lz>=N)continue;
            for(int y=first;y<=last;++y){
                auto b=voxel(s,u,y,v);
                // Interior air is intentional: remove wild chorus from rooms
                // without clearing the whole surrounding island.
                const bool interior=(std::abs(u)<4&&std::abs(v)<4&&y>=1&&y<=18)||
                    (std::abs(u-12)<3&&std::abs(v-2)<3&&y>=7&&y<=11);
                if(b||interior){
                    const int ly=s.y+y-y0;
                    overlay.set_block(lx,ly,lz,b?b->type:Block_Types::Air);
                    if(b&&b->meta)overlay.set_meta(lx,ly,lz,b->meta);
                }
            }
        }
        if(ship&&y0+H-1>=s.y+End_Ship::keel&&y0<=s.y+End_Ship::roof&&
           End_Ship::validate(s,[&](int a,int keel,int b){
               const auto col=end_column_shape(a,b);
               return !col.rift&&col.pillar_top<0&&(!col.island||col.top<keel-1);
           })){
            for(int v=End_Ship::min_v;v<=End_Ship::max_v;++v)
              for(int u=End_Ship::min_u;u<=End_Ship::max_u;++u){
                const auto p=world(s,u,v);
                if(p.x<x0||p.x>=x0+N||p.z<z0||p.z>=z0+N)continue;
                for(int y=std::max(y0-s.y,End_Ship::keel);y<=std::min(y0+H-1-s.y,End_Ship::roof);++y)
                    if(const auto b=End_Ship::voxel(s,u,y,v)){
                        overlay.set_block(p.x-x0,s.y+y-y0,p.z-z0,b->type);
                        if(b->meta)overlay.set_meta(p.x-x0,s.y+y-y0,p.z-z0,b->meta);
                    }
              }
        }
      }
}
bool World_Generator::end_city_chest_at(int x,int y,int z) const {
    if(m_dimension->terrain!=Terrain_Mode::End||y<63||y>85||
       int64_t(x)<INT32_MIN+4096||int64_t(z)<INT32_MIN+4096||
       int64_t(x)>INT32_MAX-4096||int64_t(z)>INT32_MAX-4096)return false;
    using namespace End_City;
    const auto center=anchor(m_seed,Dungeon_Regions::floor_div(x,cell),Dungeon_Regions::floor_div(z,cell));
    if(!center)return false;
    const auto p=local(*center,x,z);
    const auto b=voxel(*center,p.x,7,p.z);
    if(!b||b->type!=Block_Types::Chest)return false;
    const auto s=validate(*center,[&](int a,int b){return end_city_surface(a,b);});
    return s&&y==s->y+7;
}

bool World_Generator::rift_pass_routes_enabled() const noexcept {
    return m_rift_pass_routes&&m_classic_landmarks&&m_generation_algorithm==9u&&m_dimension&&
           m_dimension->id==Dimension_Id::End&&m_dimension->terrain==Terrain_Mode::End;
}

std::shared_ptr<const Rift_Pass_Route::Plan> World_Generator::rift_pass_in_tile(int tx,int tz) const {
    using namespace Rift_Pass_Route;
    if(!rift_pass_routes_enabled()||!m_structures||!valid_tile(tx,tz))return {};
    return m_structures->cached_rift_pass(tx,tz,[&]()->std::shared_ptr<const Plan>{
        using Pass_Column=Rift_Pass_Route::Column;
        std::map<std::pair<int,int>,Pass_Column> columns;
        const auto column=[&](int x,int z){
            auto [i,fresh]=columns.try_emplace({x,z});
            if(fresh){
                const auto shape=end_column_shape(x,z);
                if(!shape.rift&&shape.pillar_top<0){
                    if(!shape.island)i->second={Pass_Column::Void,0};
                    else {
                        const int y=int(std::floor(shape.top));
                        if(y>=min_y&&y<=max_y-3&&end_column_block(shape,y-1)==Block_Types::End_Stone)
                            i->second={Pass_Column::Ground,y};
                    }
                }
            }
            return i->second;
        };
        // Consult the previous finalization passes, not loaded/edited chunks,
        // and never recursively call the new placement hook. Any existing
        // command, even an old authored air voxel, rejects that point.
        struct Patch {Point key;std::vector<uint32_t> rows;};
        std::vector<Patch> patches;patches.reserve(12);
        const auto clear=[&](Point p){
            const Point c{Dungeon_Regions::floor_div(p[0],Config::chunk_size),
                          Dungeon_Regions::floor_div(p[1],Config::chunk_height),
                          Dungeon_Regions::floor_div(p[2],Config::chunk_size)};
            auto it=std::find_if(patches.begin(),patches.end(),[&](const Patch& v){return v.key==c;});
            if(it==patches.end()){
                patches.push_back(Patch{c,{}});it=std::prev(patches.end());
                Generation_Overlay prior(c[0],c[1],c[2],it->rows);
                place_end_chorus_in_chunk(prior);
                place_end_city_in_chunk(prior);
            }
            const unsigned x=unsigned(p[0]-Config::chunk_size*c[0]),y=unsigned(p[1]-Config::chunk_height*c[1]),
                           z=unsigned(p[2]-Config::chunk_size*c[2]);
            const unsigned block=x|(z<<5u)|(y<<10u);
            return std::none_of(it->rows.begin(),it->rows.end(),[&](uint32_t q){return ((q>>16u)&0x7fffu)==block;});
        };
        auto plan=find(m_seed,tx,tz,column,clear);
        return plan?std::make_shared<const Plan>(std::move(*plan)):nullptr;
    });
}

bool World_Generator::rift_pass_cache_at(int x,int y,int z) const {
    using namespace Rift_Pass_Route;
    if(!rift_pass_routes_enabled()||y<min_y+1||y>max_y-2||
       int64_t(x)<INT32_MIN+4096||int64_t(x)>INT32_MAX-4096||
       int64_t(z)<INT32_MIN+4096||int64_t(z)>INT32_MAX-4096)return false;
    const auto pass=rift_pass_in_tile(tile_for(x),tile_for(z));
    return pass&&pass->cache()==Point{x,y,z};
}

void World_Generator::place_rift_pass_routes_in_chunk(Generation_Overlay& overlay) const {
    using namespace Rift_Pass_Route;
    if(!rift_pass_routes_enabled())return;
    constexpr int n=Config::chunk_size,h=Config::chunk_height;
    const int64_t xx=int64_t(overlay.get_chunk_x())*n,yy=int64_t(overlay.get_chunk_y())*h,
                  zz=int64_t(overlay.get_chunk_z())*n;
    if(xx<INT32_MIN+4096||xx>INT32_MAX-4096||zz<INT32_MIN+4096||zz>INT32_MAX-4096||
       yy>max_y||yy+h-1<min_y)return;
    const int x0=int(xx),y0=int(yy),z0=int(zz);
    for(int tz=tile_for(z0);tz<=tile_for(z0+n-1);++tz)for(int tx=tile_for(x0);tx<=tile_for(x0+n-1);++tx)
        if(const auto pass=rift_pass_in_tile(tx,tz))
            for(const auto& c:pass->cells){
                const int x=c.p[0]-x0,y=c.p[1]-y0,z=c.p[2]-z0;
                if(x<0||x>=n||y<0||y>=h||z<0||z>=n)continue;
                overlay.set_block(x,y,z,c.type);
                if(c.meta)overlay.set_meta(x,y,z,c.meta);
            }
}

// Weathered clay lenses in shallow open water. Sample only sparse anchors;
// both terrain backends use this same deterministic placement stream.
void World_Generator::place_clay_beds_in_chunk(Generation_Overlay& overlay) const {
    if(m_dimension->id!=Dimension_Id::Overworld || !m_dimension->ground ||
       m_dimension->terrain!=Terrain_Mode::Noise)return;
    using B=Block_Types;
    constexpr int N=Config::chunk_size,H=Config::chunk_height;
    constexpr int cell=18,reach=2,lowest=kSeaLevel-6,highest=kSeaLevel+22;
    constexpr B clay=static_cast<B>(800); // existing Packed Clay in the block catalog
    const int64_t xx=int64_t(overlay.get_chunk_x())*N,zz=int64_t(overlay.get_chunk_z())*N;
    const int64_t yy=int64_t(overlay.get_chunk_y())*H;
    if(xx<INT32_MIN+4096||zz<INT32_MIN+4096||xx>INT32_MAX-4096||zz>INT32_MAX-4096||
       yy>highest||yy+H-1<lowest)return;
    const int x0=int(xx),y0=int(yy),z0=int(zz);
    const auto div=Dungeon_Regions::floor_div;
    struct Bed {int y;};
    const auto bed_at=[&](int x,int z)->std::optional<Bed>{
        const int approx=int(std::floor(terrain_point(x,z).surface_height));
        if(approx<lowest||approx>highest+8)return {};
        const auto col=column_at(x,z);
        const auto river=m_dimension->rivers?m_river_network->column_at(x,z):River_Network::Column{};
        const int floor=river.river?std::min(col.height,river.bed):col.height;
        const int water=river.river?std::max(kSeaLevel,river.water):kSeaLevel;
        if(floor<lowest||floor>highest||water-floor<2||water-floor>6)return {};
        const auto at=[&](int y){return block_in_column(col,x,y,z,&river,nullptr);};
        if(at(floor+1)!=B::Water||at(floor+2)!=B::Water)return {};
        const B base=at(floor);
        if(base!=B::Sand&&base!=B::Gravel&&base!=B::Mud&&base!=B::Dirt&&base!=B::Stone&&base!=B::Grass)return {};
        return Bed{floor};
    };
    for(int cz=div(z0-reach,cell);cz<=div(z0+N-1+reach,cell);++cz)
      for(int cx=div(x0-reach,cell);cx<=div(x0+N-1+reach,cell);++cx){
        const uint64_t h=Dungeon_Regions::region_hash(m_seed,cx,cz,0x6d75646c656e73ull);
        if(h%3u==0)continue;
        const int x=cx*cell+3+int((h>>8u)%12u),z=cz*cell+3+int((h>>20u)%12u);
        if(x+reach<x0||z+reach<z0||x-reach>=x0+N||z-reach>=z0+N)continue;
        const auto center=bed_at(x,z);
        if(!center||center->y+1<y0||center->y-1>=y0+H)continue;
        // A flattened lens follows the bank contour and alternates its long axis.
        for(int dz=-reach;dz<=reach;++dz)for(int dx=-reach;dx<=reach;++dx){
            const int along=(h&1u)?dx:dz,across=(h&1u)?dz:dx;
            if(along*along+3*across*across>7)continue;
            const int bx=x+dx,bz=z+dz;
            if(bx<x0||bz<z0||bx>=x0+N||bz>=z0+N)continue;
            const auto bed=(dx==0&&dz==0)?center:bed_at(bx,bz);
            if(!bed||std::abs(bed->y-center->y)>1)continue;
            overlay.set_block(bx-x0,bed->y-y0,bz-z0,clay);
        }
      }
}

// Compact lenses under dry dunes and badlands. Run against the original
// substrate before structures, using one placement stream for CPU and GPU.
void World_Generator::place_sandstone_beds_in_chunk(Generation_Overlay& overlay) const {
    if (!m_dimension->ground || m_dimension->terrain!=Terrain_Mode::Noise ||
        (m_dimension->id!=Dimension_Id::Overworld && m_dimension->id!=Dimension_Id::Single_Biome))
        return;
    using B=Block_Types;
    constexpr int N=Config::chunk_size,H=Config::chunk_height,cell=12,reach=3;
    constexpr int cap_min=kSeaLevel+2, first_depth=2,last_depth=3;
    const int64_t xx=int64_t(overlay.get_chunk_x())*N,zz=int64_t(overlay.get_chunk_z())*N;
    const int64_t yy=int64_t(overlay.get_chunk_y())*H;
    if (xx<INT32_MIN+4096||xx>INT32_MAX-4096||zz<INT32_MIN+4096||zz>INT32_MAX-4096||
        yy+H-1<cap_min-last_depth||yy>Config::world_max_y-first_depth) return;
    const int x0=int(xx),y0=int(yy),z0=int(zz);
    struct Bed {int top; B rock; unsigned depths;};
    const auto bed_at=[&](int x,int z)->std::optional<Bed>{
        const auto col=column_at(x,z);
        if (col.height<cap_min || col.height>Config::world_max_y-1) return {};
        const bool red=col.biome==Biome_Id::Badlands;
        if (!red&&col.biome!=Biome_Id::Desert&&col.biome!=Biome_Id::Cold_Desert) return {};
        const auto river=m_dimension->rivers?m_river_network->column_at(x,z):River_Network::Column{};
        if (river.river) return {};
        const B sand=red?B::Red_Sand:B::Sand;
        const auto at=[&](int depth){return block_in_column(col,x,col.height-depth,z,&river,nullptr);};
        if (at(0)!=sand || at(1)!=sand) return {};
        unsigned depths=0;
        for(int d=first_depth;d<=last_depth;++d) if(at(d)==sand) depths|=1u<<d;
        if (!depths) return {};
        return Bed{col.height,Sandstone_Set::types[red?5u:0u],depths};
    };
    const auto div=Dungeon_Regions::floor_div;
    for(int cz=div(z0-reach,cell);cz<=div(z0+N-1+reach,cell);++cz)
      for(int cx=div(x0-reach,cell);cx<=div(x0+N-1+reach,cell);++cx){
        const uint64_t h=Dungeon_Regions::region_hash(m_seed,cx,cz,0x6c61796572726f63ull);
        if (h%5u>=3u) continue;
        const int x=cx*cell+reach+int((h>>8u)%6u),z=cz*cell+reach+int((h>>20u)%6u);
        if (x+reach<x0||x-reach>=x0+N||z+reach<z0||z-reach>=z0+N) continue;
        const int approx=int(std::floor(terrain_point(x,z).surface_height));
        if (approx<cap_min || approx+2-first_depth<y0 || approx-2-last_depth>=y0+H) continue;
        const auto center=bed_at(x,z);
        if (!center) continue;
        for(int dz=-reach;dz<=reach;++dz) for(int dx=-reach;dx<=reach;++dx){
            const int along=(h&1u)?dx:dz,across=(h&1u)?dz:dx;
            const int ellipse=along*along+2*across*across;
            if (ellipse>9) continue;
            const int bx=x+dx,bz=z+dz;
            if (bx<x0||bx>=x0+N||bz<z0||bz>=z0+N) continue;
            const auto bed=(dx==0&&dz==0)?center:bed_at(bx,bz);
            if (!bed||bed->rock!=center->rock||std::abs(bed->top-center->top)>2) continue;
            for(int depth=first_depth;depth<=(ellipse<=4?last_depth:first_depth);++depth){
                if ((bed->depths&(1u<<depth))==0) continue;
                const int by=bed->top-depth;
                if(by>=y0&&by<y0+H)
                    overlay.set_block(bx-x0,by-y0,bz-z0,bed->rock);
            }
        }
      }
}

// Deterministic chorus groves on unoccupied outer islands. Both generation
// backends replay the same commands; serialized chunks are not redecorated.
void World_Generator::place_end_chorus_in_chunk(Generation_Overlay& overlay) const {
    if(m_dimension->terrain!=Terrain_Mode::End)return;
    constexpr int N=Config::chunk_size,H=Config::chunk_height,cell=12,reach=1;
    const int64_t xx=int64_t(overlay.get_chunk_x())*N;
    const int64_t yy=int64_t(overlay.get_chunk_y())*H;
    const int64_t zz=int64_t(overlay.get_chunk_z())*N;
    if(xx<INT32_MIN+4096||zz<INT32_MIN+4096||xx>INT32_MAX-4096||zz>INT32_MAX-4096||
       yy+H-1<25||yy>119)return;
    const int x0=int(xx),y0=int(yy),z0=int(zz);
    if(std::abs(xx)<690&&std::abs(zz)<690)return;
    const auto div=Nether_Structures::floor_div;
    const auto type=Block_Types::Chorus_Plant;
    for(int cz=div(z0-reach,cell);cz<=div(z0+N-1+reach,cell);++cz)
      for(int cx=div(x0-reach,cell);cx<=div(x0+N-1+reach,cell);++cx){
        const auto h=Nether_Structures::hash(m_seed,cx,cz,0x43484f525553454eull);
        if((h&7u)<3u)continue;
        const int x=cx*cell+2+int((h>>8u)%8u),z=cz*cell+2+int((h>>16u)%8u);
        if(x+reach<x0||z+reach<z0||x-reach>=x0+N||z-reach>=z0+N)continue;
        if(std::hypot(double(x),double(z))<=1002.)continue;
        const auto root=end_column_shape(x,z);
        if(!root.island||root.rift||root.pillar_top>=0)continue;
        const int ground=static_cast<int>(std::floor(root.top));
        if(end_column_block(root,ground)!=Block_Types::End_Stone)continue;
        if(end_column_block(root,ground-2)!=Block_Types::End_Stone)continue;
        const int height=3+int((h>>24u)%4u);
        if(ground+height<y0||ground>=y0+H-1)continue;
        for(int j=1;j<=height;++j)overlay.set_block(x-x0,ground+j-y0,z-z0,type);
        constexpr int dx[4]={1,0,-1,0},dz[4]={0,1,0,-1};
        const unsigned dir=unsigned((h>>31u)&3u);
        const int bx=x+dx[dir],bz=z+dz[dir],by=ground+height-2;
        const auto arm=end_column_shape(bx,bz);
        if(arm.rift||arm.pillar_top>=0)continue;
        if(end_column_block(arm,by)==Block_Types::Air&&end_column_block(arm,by+1)==Block_Types::Air){
            overlay.set_block(bx-x0,by-y0,bz-z0,type);
            overlay.set_block(bx-x0,by+1-y0,bz-z0,type);
        }
      }
}

// ---------------------------------------------------------------------------
bool World_Generator::may_decorate_chunk(int chunk_x, int chunk_y, int chunk_z) const {
    (void)chunk_x;
    (void)chunk_z;
    if (m_dimension->terrain != Terrain_Mode::Noise || !m_dimension->decorations) return false;

    const int chunk_min_y = chunk_y * Config::chunk_height;
    const int chunk_max_y = chunk_min_y + Config::chunk_height - 1;

    // Верхний диапазон нужен не только земле: парящие острова имеют собственные деревья
    // и свисающие лианы. Верхняя граница с запасом покрывает самый высокий остров и крону.
    if (m_dimension->sky_islands && chunk_max_y >= 200 && chunk_min_y <= 650)
        return true;

    // Подземный лес растёт в обычных и в больших закрытых полостях. Проверка диапазона
    // дешёвая; наличие конкретной пещеры проверяется уже только в редком anchor-столбце.
    if (m_dimension->caves && chunk_max_y >= Cave_Network::kSealedMinY &&
        chunk_min_y <= Cave_Network::kNetworkMaxY) return true;

    if (!m_dimension->ground) return false;

    // Океанские растения тянутся от реального дна до уровня моря.
    if (chunk_max_y >= 16 && chunk_min_y <= kSeaLevel) return true;

    // Растительность суши ограничена верхом рельефа и максимальной высотой деревьев.
    constexpr int kConservativeMaxSurface = 400;
    return chunk_max_y >= kSeaLevel &&
           chunk_min_y <= kConservativeMaxSurface + kDecorationMaxHeight;
}

std::optional<int> World_Generator::natural_mushroom_height(int x,int z,Block_Types species,int min_y,int max_y,bool visual) const {
    const int h=int(std::floor(terrain_point(x,z).surface_height));
    if(h<kSeaLevel||h>400||h>=Config::world_max_y-6||h+6<min_y||h+1>max_y)return {};
    const auto c=column_at(x,z);
    if(c.biome!=Biome_Id::Mushroom_Fields||c.height!=h||surface_block_for(x,z,c)!=Mushroom_Growth::mycelium)return {};
    const auto plan=Mushroom_Growth::shape({x,h+1,z},species);
    if(visual){
        // Far sampling must not start regional hydrology or cave generation.
        // Respect available immutable evidence; otherwise the preview is
        // conservative about terrain intersection and provisional about wetness.
        if(m_dimension->rivers&&m_river_network){
            const auto river=m_river_network->try_column_at(x,z);
            if(river&&river->river&&h>river->bed&&(h<=river->water||h<=river->top))return {};
        }
        if(m_dimension->caves&&m_cave_network){
            const auto cave=m_cave_network->try_kind_at(x,h,z);
            if(cave&&*cave!=Cave_Kind::None)return {};
        }
        for(const auto& [p,b]:plan){
            if(p.y<=kSeaLevel||p.y<=get_height(p.x,p.z))return {};
            if(p.y>=200&&m_dimension->sky_islands&&sky_island_block(p.x,p.y,p.z))return {};
        }
    }else{
        if(get_block(x,h,z)!=Mushroom_Growth::mycelium)return {};
        // Full immutable base, including neighboring sections.
        for(const auto& [p,b]:plan)if(get_block(p.x,p.y,p.z)!=Block_Types::Air)return {};
    }
    return h;
}

void World_Generator::place_giant_mushrooms_in_chunk(Generation_Overlay& chunk) const {
    // Sparse stable sites; only their intersecting sections evaluate geometry.
    // The common overlay order writes after ordinary flora in both backends.
    if(m_dimension->terrain!=Terrain_Mode::Noise||!m_dimension->ground||!m_dimension->decorations||
       (m_dimension->single_biome && m_biome!=Biome_Id::Mushroom_Fields))return;
    const int64_t ox=int64_t(chunk.get_chunk_x())*Config::chunk_size,
                  oz=int64_t(chunk.get_chunk_z())*Config::chunk_size,
                  oy=int64_t(chunk.get_chunk_y())*Config::chunk_height;
    const auto safe=[](int64_t v){return v>=int64_t(std::numeric_limits<int>::min())+64 &&
                                      v<=int64_t(std::numeric_limits<int>::max())-64;};
    if(!safe(ox)||!safe(oz)||oy>405||oy+31<kSeaLevel)return;
    const int x0=int(ox),z0=int(oz),y0=int(oy);
    for(int gz=floor_div(z0-mushroom_reach,mushroom_cell);gz<=floor_div(z0+31+mushroom_reach,mushroom_cell);++gz)
        for(int gx=floor_div(x0-mushroom_reach,mushroom_cell);gx<=floor_div(x0+31+mushroom_reach,mushroom_cell);++gx){
            const auto site=mushroom_site(gx,gz,m_seed);
            if(!site)continue;
            const auto [x,z,species]=*site;
            if(x+mushroom_reach<x0||x-mushroom_reach>x0+31||z+mushroom_reach<z0||z-mushroom_reach>z0+31)continue;
            const auto h=natural_mushroom_height(x,z,species,y0,y0+31);
            if(!h)continue;
            for(const auto& [p,b]:Mushroom_Growth::shape({x,*h+1,z},species))
                chunk.set_block(p.x-x0,p.y-y0,p.z-z0,b);
        }
}

std::optional<int> World_Generator::natural_ice_spire_height(int x,int z,uint8_t variant,int min_y,int max_y,bool visual) const {
    const int h=int(std::floor(terrain_point(x,z).surface_height));
    if(h<kSeaLevel||h>400||h+Ice_Spire::height(variant)>Config::world_max_y||
       h+Ice_Spire::height(variant)<min_y||h+1>max_y)return {};
    const auto c=column_at(x,z);
    if(c.biome!=Biome_Id::Ice_Fields||c.height!=h)return {};
    const auto soil=visual?surface_block_for(x,z,c):get_block(x,h,z);
    if(soil!=Block_Types::Snow_Block&&soil!=Block_Types::Ice)return {};
    const auto shape=Ice_Spire::shape({x,h+1,z},variant);
    for(const auto& p:shape){
        if(visual){
            // Never prepare regional river/cave data from a preliminary
            // silhouette. Require unbroken analytic support and clear space.
            const int top=get_height(p.x,p.z);
            if(p.y<=top||p.y<=kSeaLevel)return {};
            if(p.y>=200&&m_dimension->sky_islands&&sky_island_block(p.x,p.y,p.z))return {};
            if(p.y==h+1){
                if(top!=h)return {};
                if(m_dimension->rivers&&m_river_network){
                    const auto river=m_river_network->try_column_at(p.x,p.z);
                    if(river&&river->river&&h>river->bed&&(h<=river->water||h<=river->top))return {};
                }
                if(m_dimension->caves&&m_cave_network){
                    const auto cave=m_cave_network->try_kind_at(p.x,h,p.z);
                    if(cave&&*cave!=Cave_Kind::None)return {};
                }
            }
        }else{
            if(get_block(p.x,p.y,p.z)!=Block_Types::Air)return {};
            if(p.y==h+1&&!get_block_props(get_block(p.x,h,p.z)).is_solid)return {};
        }
    }
    return h;
}

void World_Generator::place_ice_spires_in_chunk(Generation_Overlay& chunk) const {
    if(m_dimension->terrain!=Terrain_Mode::Noise||!m_dimension->ground||!m_dimension->decorations||
       (m_dimension->single_biome&&m_biome!=Biome_Id::Ice_Fields))return;
    const int64_t ox=int64_t(chunk.get_chunk_x())*Config::chunk_size,oz=int64_t(chunk.get_chunk_z())*Config::chunk_size,
                  oy=int64_t(chunk.get_chunk_y())*Config::chunk_height;
    const auto safe=[](int64_t v){return v>=int64_t(INT32_MIN)+64&&v<=int64_t(INT32_MAX)-64;};
    if(!safe(ox)||!safe(oz)||oy>400+Ice_Spire::max_height||oy+31<kSeaLevel)return;
    const int x0=int(ox),z0=int(oz),y0=int(oy),reach=Ice_Spire::reach,cell=Ice_Spire::spacing;
    for(int gz=floor_div(z0-reach,cell);gz<=floor_div(z0+31+reach,cell);++gz)
        for(int gx=floor_div(x0-reach,cell);gx<=floor_div(x0+31+reach,cell);++gx){
            const auto a=Ice_Spire::anchor(gx,gz,m_seed);
            if(!a||a->x+reach<x0||a->x-reach>x0+31||a->z+reach<z0||a->z-reach>z0+31)continue;
            if(auto h=natural_ice_spire_height(a->x,a->z,a->variant,y0,y0+31))
                for(auto p:Ice_Spire::shape({a->x,*h+1,a->z},a->variant))
                    chunk.set_block(p.x-x0,p.y-y0,p.z-z0,Packed_Ice::block);
        }
}

void World_Generator::place_lily_pads_in_chunk(Generation_Overlay& chunk) const {
    // Sparse columns, before the ordinary/native flora and structures. No
    // second water source is created, and the far horizon does not run this.
    if(m_dimension->id!=Dimension_Id::Overworld&&m_dimension->id!=Dimension_Id::Single_Biome)return;
    if(m_dimension->terrain!=Terrain_Mode::Noise||!m_dimension->ground||!m_dimension->decorations)return;
    const auto wetland=[](Biome_Id b){return b==Biome_Id::Swamp||b==Biome_Id::Mangrove_Swamp;};
    if(m_dimension->single_biome&&!wetland(m_biome))return;
    constexpr int low=kSeaLevel-5,high=kSeaLevel+24;
    const int64_t ox=int64_t(chunk.get_chunk_x())*32,oy=int64_t(chunk.get_chunk_y())*32,oz=int64_t(chunk.get_chunk_z())*32;
    const auto safe=[](int64_t v){return v>=int64_t(INT32_MIN)+128&&v<=int64_t(INT32_MAX)-128;};
    if(oy>high||oy+31<kSeaLevel||!safe(ox)||!safe(oz))return;
    const int x0=int(ox),y0=int(oy),z0=int(oz);
    using namespace Natural_Lily_Pad;
    for(int gz=floor_div(z0,spacing);gz<=floor_div(z0+31,spacing);++gz)
        for(int gx=floor_div(x0,spacing);gx<=floor_div(x0+31,spacing);++gx){
            const auto site=anchor(gx,gz,m_seed);if(!site)continue;
            std::array<glm::ivec2,3> locations{};const unsigned n=points(*site,locations);
            for(unsigned i=0;i<n;++i){
                const auto q=locations[i];const int x=q.x,z=q.y;
                if(x<x0||x>=x0+32||z<z0||z>=z0+32)continue;
                const int h=get_height(x,z);
                if(h<low||h>high||std::max(h,kSeaLevel)<y0||
                   (h<kSeaLevel&&kSeaLevel>y0+31))continue;
                const auto c=column_at(x,z);
                bool valid=wetland(c.biome);
                // A coastal swamp's submerged edge is classified as shallow
                // water or beach by the terrain classifier. Only extend a
                // few blocks from an actual wetland, never into deep ocean.
                if(!valid&&!m_dimension->single_biome&&h<=kSeaLevel+1&&
                   (c.biome==Biome_Id::Shallow_Water||c.biome==Biome_Id::Beach)){
                    for(int dist:{4,8})for(auto d:{glm::ivec2(1,0),glm::ivec2(-1,0),glm::ivec2(0,1),glm::ivec2(0,-1)})
                        if(!valid&&wetland(column_at(x+d.x*dist,z+d.y*dist).biome))valid=true;
                }
                if(!valid)continue;
                int floor=h,top=kSeaLevel;
                if(h>=kSeaLevel){
                    if(!m_dimension->rivers||!m_river_network)continue;
                    const auto river=m_river_network->column_at(x,z);
                    if(!river.river||river.fall!=River_Network::kNoFall)continue;
                    floor=std::min(h,river.bed);top=std::min(h,std::max(kSeaLevel,river.water));
                }
                if(top<y0||top>y0+31||top-floor<1||top-floor>5)continue;
                if(get_block(x,top,z)!=Block_Types::Water||get_block(x,top+1,z)!=Block_Types::Air)continue;
                chunk.set_block(x-x0,top-y0,z-z0,Lily_Pad::block);
                chunk.set_meta(x-x0,top-y0,z-z0,0);
            }
        }
}

void World_Generator::place_double_flowers_in_chunk(Generation_Overlay& chunk) const {
    place_double_vegetation_in_chunk(chunk,false);
}

void World_Generator::place_double_grass_in_chunk(Generation_Overlay& chunk) const {
    place_double_vegetation_in_chunk(chunk,true);
}

void World_Generator::place_double_vegetation_in_chunk(Generation_Overlay& chunk,bool grass) const {
    if(m_dimension->id!=Dimension_Id::Overworld&&m_dimension->id!=Dimension_Id::Single_Biome)return;
    if(m_dimension->terrain!=Terrain_Mode::Noise||!m_dimension->ground||!m_dimension->decorations)return;
    const auto species=[grass](Biome_Id b,uint8_t pattern)->Block_Types{
        if(grass){
            switch(b){
                case Biome_Id::Plains:case Biome_Id::Steppe:case Biome_Id::Savanna:
                case Biome_Id::Meadow:case Biome_Id::Alpine_Meadow:case Biome_Id::Shrubland:
                    return Double_Flower::long_grass;
                case Biome_Id::Taiga:case Biome_Id::Snowy_Taiga:case Biome_Id::Jungle:
                case Biome_Id::Temperate_Rainforest:case Biome_Id::Swamp:
                    return Double_Flower::large_fern;
                case Biome_Id::Forest:case Biome_Id::Birch_Forest:case Biome_Id::Beech_Forest:
                case Biome_Id::Aspen_Grove:case Biome_Id::Cherry_Grove:
                    return (pattern&1u)?Double_Flower::long_grass:Double_Flower::large_fern;
                default:return Block_Types::Air;
            }
        }
        if(b==Biome_Id::Plains||b==Biome_Id::Steppe)return Double_Flower::sunflower;
        if(b==Biome_Id::Meadow||b==Biome_Id::Cherry_Grove||b==Biome_Id::Alpine_Meadow)
            return (pattern&1u)?Double_Flower::peony:Double_Flower::sunflower;
        if(b==Biome_Id::Forest||b==Biome_Id::Birch_Forest||b==Biome_Id::Beech_Forest)
            return (pattern&1u)?Double_Flower::rose_bush:Double_Flower::peony;
        return Block_Types::Air;
    };
    if(m_dimension->single_biome&&species(m_biome,0)==Block_Types::Air)return;
    const int64_t ox=int64_t(chunk.get_chunk_x())*32,oy=int64_t(chunk.get_chunk_y())*32,oz=int64_t(chunk.get_chunk_z())*32;
    if(ox<INT32_MIN+128||ox>INT32_MAX-128||oz<INT32_MIN+128||oz>INT32_MAX-128||
       oy>192||oy+31<kSeaLevel)return;
    const int x0=int(ox),y0=int(oy),z0=int(oz);
    Worldgen_FP32::Flora ordinary({});
    using namespace Natural_Double_Flower;
    for(int gz=floor_div(z0,spacing);gz<=floor_div(z0+31,spacing);++gz)
        for(int gx=floor_div(x0,spacing);gx<=floor_div(x0+31,spacing);++gx){
            const auto site=grass?grass_anchor(gx,gz,m_seed):anchor(gx,gz,m_seed);if(!site)continue;
            std::array<glm::ivec2,6> flowerPoints{};unsigned flowerCount=0;
            // Both patterns stay inside their own 16x16 cell. Reserve every
            // flower candidate before emitting grass: no overlay ordering or
            // adjacent section can replace a flower with a mismatched half.
            if(grass)if(const auto flower=anchor(gx,gz,m_seed))
                flowerCount=points(*flower,flowerPoints);
            std::array<glm::ivec2,6> positions{};const auto count=points(*site,positions);
            for(unsigned i=0;i<count;++i){
                const int x=positions[i].x,z=positions[i].y;
                if(x<x0||x>=x0+32||z<z0||z>=z0+32)continue;
                if(grass&&std::find(flowerPoints.begin(),flowerPoints.begin()+flowerCount,positions[i])!=flowerPoints.begin()+flowerCount)continue;
                // Do not replace a regular plant, crop/gourd, tree root or sparse tree.
                auto rng=make_rng(x,z,2);std::uniform_int_distribution<int> roll(0,999);
                if(roll(rng)<90||roll(rng)==0||ordinary.floraGourdSite(x,z,m_seed)!=0u||
                   is_tree_anchor(x,z,m_seed,1)||is_sparse_tree_anchor(x,z,m_seed))continue;
                bool carrot=false;
                for(const auto d:{glm::ivec2(0),glm::ivec2(1,0),glm::ivec2(-1,0),glm::ivec2(0,1),glm::ivec2(0,-1)})
                    if(hash_position(x-d.x,z-d.y,m_seed,77)%1000u<static_cast<uint64_t>(Config::wild_carrot_patch_per_mille_plains)){carrot=true;break;}
                if(carrot)continue;
                if(grass){
                    // Reserve the immediate trunk/low branches footprint.
                    // All regular species have anchor radius >=3. This
                    // rejects cocoa pods on neighbouring jungle trunks
                    // without generating a tree or querying extra columns.
                    bool nearTree=false;
                    for(int dz=-2;dz<=2&&!nearTree;++dz)for(int dx=-2;dx<=2;++dx){
                        if((dx||dz)&&(is_tree_anchor(x+dx,z+dz,m_seed,3)||
                                     is_sparse_tree_anchor(x+dx,z+dz,m_seed))){
                            nearTree=true;break;
                        }
                    }
                    if(nearTree)continue;
                }
                const int h=get_height(x,z);
                if(h<kSeaLevel||h>190||h+2<y0||h+1>y0+31||h+2>Config::world_max_y)continue;
                const auto c=column_at(x,z);const auto type=species(c.biome,site->pattern);
                if(type==Block_Types::Air||!Double_Flower::soil_for(type,get_block(x,h,z))||
                   get_block(x,h+1,z)!=Block_Types::Air||get_block(x,h+2,z)!=Block_Types::Air)continue;
                // Both halves use identical complete-base evidence, even
                // when the visible stem and blossom lie in different sections.
                chunk.set_block(x-x0,h+1-y0,z-z0,type);
                chunk.set_block(x-x0,h+2-y0,z-z0,Double_Flower::other(type));
            }
        }
}

void World_Generator::place_overworld_fossils_in_chunk(Generation_Overlay& chunk) const {
    // A very sparse immutable underground site. Reject common sections without
    // sampling climate, caves or the surface. Never consult live chunk storage.
    using namespace Overworld_Fossil;
    if(m_dimension->id!=Dimension_Id::Overworld&&m_dimension->id!=Dimension_Id::Single_Biome)return;
    if(m_dimension->terrain!=Terrain_Mode::Noise||!m_dimension->ground||!m_dimension->decorations)return;
    const auto eligible=[](Biome_Id b){return b==Biome_Id::Desert||b==Biome_Id::Swamp;};
    if(m_dimension->single_biome&&!eligible(m_biome))return;
    const int64_t ox=int64_t(chunk.get_chunk_x())*32,oy=int64_t(chunk.get_chunk_y())*32,oz=int64_t(chunk.get_chunk_z())*32;
    const auto safe=[](int64_t v){return v>=int64_t(INT32_MIN)+128&&v<=int64_t(INT32_MAX)-128;};
    if(oy>44+height-1||oy+31<24||!safe(ox)||!safe(oz))return;
    const int x0=int(ox),y0=int(oy),z0=int(oz);
    for(int gz=floor_div(z0-reach,spacing);gz<=floor_div(z0+31+reach,spacing);++gz)
        for(int gx=floor_div(x0-reach,spacing);gx<=floor_div(x0+31+reach,spacing);++gx){
            const auto site=anchor(gx,gz,m_seed);
            if(!site)continue;
            const auto r=site->root;
            if(r.x+reach<x0||r.x-reach>x0+31||r.z+reach<z0||r.z-reach>z0+31||
               r.y+height-1<y0||r.y>y0+31)continue;
            if(get_height(r.x,r.z)<r.y+height+10||!eligible(column_at(r.x,r.z).biome))continue;
            const auto cells=shape(*site);
            size_t air=0;
            bool valid=true;
            for(const auto& c:cells){
                const auto p=c.pos;
                if(get_height(p.x,p.z)<p.y+10){valid=false;break;}
                const auto b=get_block(p.x,p.y,p.z);
                if(host(b))continue;
                if(b==Block_Types::Air&&c.type==Bone_Block::block){++air;continue;}
                valid=false;break; // liquids, non-host ores, other materials untouched
            }
            if(!valid||air*5>cells.size())continue;
            for(const auto& c:cells){
                const auto p=c.pos;
                chunk.set_block(p.x-x0,p.y-y0,p.z-z0,c.type);
                chunk.set_meta(p.x-x0,p.y-y0,p.z-z0,c.meta);
            }
        }
}

void World_Generator::decorate_column(Generation_Overlay& chunk, int world_x, int world_z) const {
    if (m_dimension->terrain != Terrain_Mode::Noise || !m_dimension->decorations) return;

    const int chunk_min_y = chunk.get_chunk_y() * Config::chunk_height;
    const int chunk_max_y = chunk_min_y + Config::chunk_height - 1;
    std::optional<bool> village_occupied;
    const auto in_village_territory = [&] {
        if (!m_dimension->villages || !m_structures) return false;
        if (!village_occupied) {
            const auto cached=chunk.village_occupied_at(world_x,world_z,[&](int cx,int cz) {
                constexpr int margin=Config::decoration_overhang;
                const int x0=chunk.get_chunk_x()*Config::chunk_size-margin;
                const int z0=chunk.get_chunk_z()*Config::chunk_size-margin;
                constexpr int extend=Config::chunk_size+2*margin-1;
                return m_structures->village_in_window(cx,cz,x0,z0,x0+extend,z0+extend);
            });
            village_occupied = cached ? *cached : bool(m_structures->village_territory_at(world_x,world_z));
        }
        return *village_occupied;
    };

    // Единственная точка записи ограничивает декорацию текущим чанком. При этом anchor
    // вычисляется в мировых координатах, поэтому соседний чанк получит свою часть дерева,
    // даже если исходный ствол находится за его границей.
    const auto put_if_air = [&](int x, int y, int z, Block_Types type) {
        if (y < chunk_min_y || y > chunk_max_y ||
            y < Config::world_min_y || y > Config::world_max_y) return;
        const int lx = x - chunk.get_chunk_x() * Config::chunk_size;
        const int ly = y - chunk_min_y;
        const int lz = z - chunk.get_chunk_z() * Config::chunk_size;
        if (lx < 0 || lx >= Config::chunk_size || lz < 0 || lz >= Config::chunk_size) return;
        if (get_block(x, y, z) != Block_Types::Air) return;
        chunk.set_block(lx, ly, lz, type);
    };

    // --- Sky Islands: островная древесина, цветущие кроны и корни-лианы снизу. ---
    if (m_dimension->sky_islands && chunk_max_y >= 200 && chunk_min_y <= 650 &&
        is_grid_anchor(world_x, world_z, m_seed, 13, 3, 0x5A71, 62)) {

        // Сканы вертикальной формы островов кэшируются по X/Z на поток: один и тот же
        // столбец декораций вызывается для нескольких Y-чанков, и нет смысла пересчитывать
        // геометрию острова сотни раз при каждом таком вызове.
        struct Sky_Segment_Cache {
            int x = 0, z = 0;
            uint32_t epoch = 0;
            uint8_t count = 0;
            bool valid = false;
            int low[4]{};
            int high[4]{};
        };
        static thread_local std::array<Sky_Segment_Cache, 4096> sky_cache{};
        const size_t cache_index = static_cast<size_t>(hash_position(world_x, world_z, m_seed, 0x5A72)) & 4095u;
        Sky_Segment_Cache& segments = sky_cache[cache_index];
        if (!segments.valid || segments.x != world_x || segments.z != world_z ||
            segments.epoch != m_cache_epoch) {
            segments = {};
            segments.x = world_x; segments.z = world_z;
            segments.epoch = m_cache_epoch; segments.valid = true;
            constexpr int sky_limit=std::min(Config::world_max_y,1024);
            if(uses_fp32_generation() && m_fp32_climate){
                Worldgen_FP32::Sky kernel(*m_fp32_climate,Config::world_min_y,Config::world_max_y);
                const auto sky=kernel.skyColumn(world_x,world_z,m_seed,Config::world_max_y,m_dimension->ground);
                // V4 already emits sorted, merged intervals. Retain the same
                // first four visible segments as the legacy voxel scan.
                for(const auto& range:sky.ranges){
                    if(range.x>range.y || range.x>sky_limit || segments.count>=4)break;
                    const int lo=std::max(range.x,200),hi=std::min(range.y,sky_limit);
                    if(lo>hi)continue;
                    segments.low[segments.count]=lo;
                    segments.high[segments.count++]=hi;
                }
            }else{
                bool inside = false;
                int begin = 0;
                for (int y = 200; y <= sky_limit; ++y) {
                    const bool solid = sky_island_block(world_x, y, world_z);
                    if (solid && !inside) { begin = y; inside = true; }
                    if (!solid && inside) {
                        if (segments.count < 4) {
                            segments.low[segments.count] = begin;
                            segments.high[segments.count] = y - 1;
                            ++segments.count;
                        }
                        inside = false;
                    }
                }
                if (inside && segments.count < 4) {
                    segments.low[segments.count] = begin;
                    segments.high[segments.count] = sky_limit;
                    ++segments.count;
                }
            }
        }

        for (uint8_t i = 0; i < segments.count; ++i) {
            const int island_bottom = segments.low[i];
            const int island_top = segments.high[i];
            if (island_top + 1 <= Config::world_max_y && chunk_max_y >= island_top + 1 &&
                chunk_min_y <= island_top + 16) {
                Fast_Rng sky_rng(hash_position3(world_x, island_top, world_z, m_seed, 0x5A73));
                Tree_Generator::place_tree(Tree_Type::Skywood, world_x, island_top, world_z,
                                           put_if_air, sky_rng, m_seed);
                if ((hash_position(world_x, world_z, m_seed, 0x5A74) % 5u) == 0u)
                    put_if_air(world_x, island_top + 1, world_z, Block_Types::Sky_Flower);
            }

            // Лианы растут именно с нижней границы острова вниз, а не появляются в воздухе.
            if (chunk_min_y <= island_bottom - 1 && chunk_max_y >= island_bottom - 12) {
                const uint64_t vine_hash = hash_position(world_x, world_z, m_seed, 0x5A75);
                if (vine_hash % 100u < 58u) {
                    const int length = 3 + static_cast<int>((vine_hash >> 12) % 10u);
                    for (int j = 1; j <= length; ++j)
                        put_if_air(world_x, island_bottom - j, world_z, Block_Types::Sky_Vine);
                }
            }
        }


    }

    // A glowwood branch reaches at most three horizontal blocks and a cap
    // extends two more; trunk, canopy and dangling leaves never exceed
    // [first,last] in Y. Reject anchors/runs that cannot write this overlay.
    constexpr int glowwoodReach=5;
    const int x0=chunk.get_chunk_x()*Config::chunk_size,z0=chunk.get_chunk_z()*Config::chunk_size;
    const int x1=x0+Config::chunk_size-1,z1=z0+Config::chunk_size-1;
    // --- Подземные биомы: светящиеся деревья занимают почти всю высоту сухой пещеры. ---
    if (m_dimension->ground && m_dimension->caves &&
        world_x>=x0-glowwoodReach && world_x<=x1+glowwoodReach &&
        world_z>=z0-glowwoodReach && world_z<=z1+glowwoodReach &&
        chunk_max_y >= Cave_Network::kSealedMinY && chunk_min_y <= Cave_Network::kNetworkMaxY &&
        is_grid_anchor(world_x, world_z, m_seed, 11, 3, 0xCA7E, 68) &&
        chunk.may_have_dry_cave(world_x,world_z)) {
        constexpr int cave_first_y = Cave_Network::kSealedMinY;
        constexpr int cave_count = Cave_Network::kNetworkMaxY - Cave_Network::kSealedMinY + 1;
        Cave_Kind cave_kinds[cave_count];
        m_cave_network->fill_column_kinds(world_x, world_z, cave_first_y, cave_count, cave_kinds);

        int i = 0;
        while (i < cave_count) {
            const Cave_Kind k = cave_kinds[i];
            if (k != Cave_Kind::Air && k != Cave_Kind::Sealed_Dry) { ++i; continue; }
            const int first = i;
            while (i < cave_count && (cave_kinds[i] == Cave_Kind::Air ||
                                      cave_kinds[i] == Cave_Kind::Sealed_Dry)) ++i;
            const int last = i - 1;
            if(cave_first_y+first>chunk_max_y || cave_first_y+last<chunk_min_y)continue;
            const int floor_y = cave_first_y + first - 1;
            const int ceiling_y = cave_first_y + last + 1;
            if (ceiling_y - floor_y < 10) continue;

            // Дерево закрепляется на реальном твёрдом полу. Если сегмент выходит в воду,
            // провал или соседнюю полость, соответствующий столбец не становится якорем.
            const Block_Properties& floor_props = get_block_props(get_block(world_x, floor_y, world_z));
            if (!floor_props.is_solid) continue;
            Fast_Rng glow_rng(hash_position3(world_x, floor_y, world_z, m_seed, 0xCA7F));
            Tree_Generator::place_glowwood_cave_tree(world_x, world_z, floor_y, ceiling_y,
                                                      put_if_air, glow_rng);
        }
    }

    // Измерение только с островами не имеет суши/океанов. Его декорации уже обработаны.
    if (!m_dimension->ground) return;

    // --- Морское дно: рифовые колонии, ламинарии и морская трава. ---
    // Reef offsets fit [-1,+2] on X and [-1,+1] on Z; kelp is vertical.
    if (world_x>=x0-2 && world_x<=x1+1 && world_z>=z0-1 && world_z<=z1+1 &&
        chunk_max_y >= 16 && chunk_min_y <= kSeaLevel &&
        is_grid_anchor(world_x, world_z, m_seed, 8, 2, 0x0CEA, 70)) {

        const int seabed = static_cast<int>(std::floor(terrain_point(world_x, world_z).surface_height));
        if (seabed < kSeaLevel - 2 && seabed + 1 <= chunk_max_y && seabed + 1 >= chunk_min_y) {
            const Column ocean_column = column_at(world_x, world_z);
            const uint64_t ocean_hash = hash_position(world_x, world_z, m_seed, 0x0CEB);
            const auto put_if_water = [&](int x, int y, int z, Block_Types type) {
                if (y < chunk_min_y || y > chunk_max_y || y < seabed + 1 || y >= kSeaLevel) return;
                const int lx = x - chunk.get_chunk_x() * Config::chunk_size;
                const int ly = y - chunk_min_y;
                const int lz = z - chunk.get_chunk_z() * Config::chunk_size;
                if (lx < 0 || lx >= Config::chunk_size || lz < 0 || lz >= Config::chunk_size) return;
                if (get_block(x, y, z) != Block_Types::Water) return;
                chunk.set_block(lx, ly, lz, type);
            };

            const bool reef = ocean_column.biome == Biome_Id::Coral_Reef;
            const bool shallow = seabed >= kSeaLevel - 14;
            if (reef && seabed >= kSeaLevel - 34) {
                // Коралловый сад: мозговики у дна, ветвистые кораллы, трубчатые колонии,
                // веера на высоте и отдельные актинии. Все блоки проходят проверку воды.
                put_if_water(world_x, seabed + 1, world_z, Block_Types::Coral_Brain);
                constexpr int dx[6] = {1,-1,0,0,1,-1};
                constexpr int dz[6] = {0,0,1,-1,1,-1};
                for (int j = 0; j < 6; ++j) {
                    const int ox = dx[j], oz = dz[j];
                    const Block_Types coral = (j % 3 == 0) ? Block_Types::Coral_Tube
                                           : (j % 3 == 1) ? Block_Types::Coral_Branch
                                                          : Block_Types::Coral_Fan;
                    put_if_water(world_x + ox, seabed + 1, world_z + oz, coral);
                    if (j % 2 == 0) put_if_water(world_x + ox, seabed + 2, world_z + oz, Block_Types::Coral_Fan);
                }
                if ((ocean_hash >> 8) % 3u == 0u)
                    put_if_water(world_x, seabed + 2, world_z, Block_Types::Sea_Anemone);
                if (shallow && ((ocean_hash >> 16) % 3u == 0u))
                    put_if_water(world_x + 2, seabed + 1, world_z, Block_Types::Sea_Grass);
            } else if (ocean_column.biome == Biome_Id::Warm_Ocean || shallow) {
                const int length = 4 + static_cast<int>((ocean_hash >> 20) % 12u);
                for (int j = 1; j <= length; ++j)
                    put_if_water(world_x, seabed + j, world_z, Block_Types::Kelp);
                if ((ocean_hash >> 8) % 4u == 0u)
                    put_if_water(world_x + 1, seabed + 1, world_z, Block_Types::Sea_Grass);
            } else {
                const int length = 5 + static_cast<int>((ocean_hash >> 20) % 10u);
                for (int j = 1; j <= length; ++j)
                    put_if_water(world_x, seabed + j, world_z, Block_Types::Kelp);
            }
        }


    }

    // Дешёвая детерминированная проверка кандидата ДО вычисления даже высоты поверхности.
    // Большинство координат в нахлёсте 48x48 не является ни деревом, ни растением; раньше
    // ради них считались температура, влажность, weirdness и биом. Проверки ниже — только
    // необходимые условия. Лишний кандидат допустим, пропустить настоящую декорацию нельзя.
    // Land foliage later requires sea <= quick_height <= chunk_max_y.
    if(chunk_max_y<kSeaLevel)return;
    auto rng = make_rng(world_x, world_z, 2);
    std::uniform_int_distribution<int> roll(0, 999);
    const int flora_roll = roll(rng);
    Fast_Rng rng_after_flora = rng;
    const int tree_roll_preview = roll(rng_after_flora);
    // Once the sky/cave/reef placement is finished, only trees (including
    // the rare desert palm) can write from outside the overlay footprint.
    // Every regular species requires radius >= 1; the sparse slimewood
    // has its own exact grid. Preserve the RNG and all interior decisions.
    static const bool outer_land_filter=[]{
        const char* v=std::getenv("OPTICRAFT_WORLDGEN_OUTER_LAND_FILTER");
        return !v || v[0]!='0';
    }();
    if(outer_land_filter && (world_x<x0||world_x>x1||world_z<z0||world_z>z1)
       && tree_roll_preview!=0 &&
       !is_tree_anchor(world_x,world_z,m_seed,1) &&
       !is_sparse_tree_anchor(world_x,world_z,m_seed))return;
    Worldgen_FP32::Flora gourd_rules({});
    const uint32_t gourd_site=gourd_rules.floraGourdSite(world_x,world_z,m_seed);

    bool carrot_candidate = false;
    if (flora_roll >= 90) {
        static constexpr int k_dx[5] = {0, 1, -1, 0, 0};
        static constexpr int k_dz[5] = {0, 0, 0, 1, -1};
        for (int i = 0; i < 5 && !carrot_candidate; ++i) {
            const uint64_t h = hash_position(world_x - k_dx[i], world_z - k_dz[i], m_seed, 77);
            if (h % 1000u >= static_cast<uint64_t>(Config::wild_carrot_patch_per_mille_plains)) continue;
            if (i != 0 && ((h >> 12) + static_cast<uint32_t>(i) * 7u) % 100u >= 55u) continue;
            carrot_candidate = true;
        }
    }
    // Радиус 2/3 anchor обязательно проходит проверку радиуса 1; это консервативный
    // фильтр для дуба/берёзы/ели/джунглей/акации без чтения биома.
    bool regular_tree_candidate = false;
    bool sparse_tree_candidate = false;
    if (flora_roll >= 90 && !carrot_candidate && tree_roll_preview != 0) {
        regular_tree_candidate = is_tree_anchor(world_x, world_z, m_seed, 1);
        if (!regular_tree_candidate)
            sparse_tree_candidate = is_sparse_tree_anchor(world_x, world_z, m_seed);
        if (!gourd_site && !regular_tree_candidate && !sparse_tree_candidate) return;
    }

    // Поверхность вычисляется только для реальных кандидатов декораций. terrain_point даёт
    // тот же floor(surface_height), что и Column, но без дополнительных климатических шумов.
    const int quick_height = static_cast<int>(std::floor(terrain_point(world_x, world_z).surface_height));
    if (quick_height < Config::world_min_y + 1 ||
        quick_height > Config::world_max_y - 20 ||
        quick_height + kDecorationMaxHeight < chunk_min_y ||
        quick_height > chunk_max_y ||
        quick_height < kSeaLevel) return;

    const Column column = column_at(world_x, world_z);
    const int terrain_height = column.height;
    const Biome_Id biome = column.biome;
    // At the terrain top, the exact base is either its chosen natural
    // material or Air/Water due to a cave or river. Dirt, herbs and trees
    // make the same candidate decisions from the uncarved material; query
    // the actual mask only before emitting/capturing an eligible placement.
    static const bool defer_surface=[]{
        const char* value=std::getenv("OPTICRAFT_WORLDGEN_LAZY_LAND");
        return !value || value[0]!='0';
    }();
    const bool lazy_surface=defer_surface && m_generation_algorithm>=8;
    const Block_Types surface = lazy_surface ? surface_block_for(world_x,world_z,column)
        : block_in_column(column,world_x,terrain_height,world_z);
    if (surface == Block_Types::Air) return;
    std::optional<bool> intact;
    const auto surface_intact=[&]{
        if(!lazy_surface)return true;
        if(!intact)intact=block_in_column(column,world_x,terrain_height,world_z)==surface;
        return *intact;
    };
    const int anchor_lx=world_x-x0,anchor_lz=world_z-z0;
    const bool anchor_inside=anchor_lx>=0 && anchor_lx<Config::chunk_size &&
        anchor_lz>=0 && anchor_lz<Config::chunk_size;

    if (surface == Block_Types::Water || surface == Block_Types::Snow_Block ||
        surface == Block_Types::Ice || surface == Block_Types::Slime_Block ||
        surface == Block_Types::Gravel)
        return;
    // Песчаные и краснопесчаные поверхности оставляем только пустынным зонам:
    // там ниже появятся кактусы и редкие пальмовые оазисы.
    if ((surface == Block_Types::Sand || surface == Block_Types::Red_Sand) &&
        biome != Biome_Id::Desert && biome != Biome_Id::Cold_Desert &&
        biome != Biome_Id::Badlands) return;

    int flora_frequency = 0;
    Block_Types flora = Block_Types::Tall_Grass;

    switch (biome) {
        case Biome_Id::Jungle:
            flora_frequency = 58; flora = (flora_roll % 3 == 0) ? Block_Types::Fern : Block_Types::Bog_Grass; break;
        case Biome_Id::Temperate_Rainforest:
            flora_frequency = 48; flora = (flora_roll & 1) ? Block_Types::Fern : Block_Types::Moss; break;
        case Biome_Id::Forest:
        case Biome_Id::Beech_Forest:
        case Biome_Id::Birch_Forest:
            flora_frequency = 44;
            if (flora_roll % 3 != 0) flora = Block_Types::Tall_Grass;
            else {
                constexpr Block_Types flowers[] = {
                    Block_Types::Rose, Block_Types::Flower, Block_Types::Orange_Tulip,
                    Block_Types::Pink_Tulip, Block_Types::White_Tulip,
                    Block_Types::Lilac, Block_Types::Oxeye_Daisy, Block_Types::Dandelion
                };
                flora = flowers[(flora_roll / 3) % 8];
            }
            break;
        case Biome_Id::Aspen_Grove:
        case Biome_Id::Taiga:
        case Biome_Id::Snowy_Taiga:
        case Biome_Id::Tundra:
            flora_frequency = 58; flora = Block_Types::Fern; break;
        case Biome_Id::Cherry_Grove:
        case Biome_Id::Meadow:
        case Biome_Id::Alpine_Meadow:
            flora_frequency = 78;
            {
                constexpr Block_Types meadow_flowers[] = {
                    Block_Types::Wildflower, Block_Types::Flower, Block_Types::Cornflower,
                    Block_Types::Pink_Tulip, Block_Types::Lilac, Block_Types::Azure_Bluet,
                    Block_Types::White_Tulip, Block_Types::Orange_Tulip
                };
                flora = meadow_flowers[flora_roll % 8];
            }
            break;
        case Biome_Id::Plains:
        case Biome_Id::Steppe:
        case Biome_Id::Savanna:
            flora_frequency = 90;
            flora = (flora_roll & 1) ? Block_Types::Tall_Grass :
                ((flora_roll % 5 == 0) ? Block_Types::Cornflower :
                    (flora_roll % 7 == 0 ? Block_Types::Dandelion : Block_Types::Wildflower));
            break;
        case Biome_Id::Swamp:
        case Biome_Id::Mangrove_Swamp:
            flora_frequency = 72;
            flora = (flora_roll % 4 == 0) ? Block_Types::Cattail
                   : (flora_roll % 4 == 1) ? Block_Types::Reed
                   : (flora_roll % 4 == 2) ? Block_Types::Brown_Mushroom : Block_Types::Bog_Grass;
            break;
        case Biome_Id::Mushroom_Fields:
            flora_frequency = 70;
            flora = (flora_roll & 1) ? Block_Types::Mushroom
                  : (flora_roll & 2) ? Block_Types::Brown_Mushroom : Block_Types::Blue_Orchid; break;
        case Biome_Id::Desert:
        case Biome_Id::Cold_Desert:
        case Biome_Id::Badlands:
            flora_frequency = 20; flora = Block_Types::Dead_Bush; break;
        case Biome_Id::Shrubland:
            flora_frequency = 24; flora = Block_Types::Dry_Bush; break;
        case Biome_Id::Slime:
            flora_frequency = 55; flora = Block_Types::Slime_Grass; break;
        default: break;
    }

    if(const auto gourd=gourd_rules.floraGourd(gourd_site,uint32_t(biome),uint32_t(surface));gourd!=0u){
        flora=static_cast<Block_Types>(gourd);
        flora_frequency=1000;
    }

    // Дикая морковь: маленькие «грядки» (1-5 растений) на траве умеренных биомов — равнины чаще,
    // леса реже. Грядка (Wild_Farmland) и спелая морковь над ней; когда игрок соберёт урожай,
    // грядка исчезает (см. Game::handle_crop_harvest). Принадлежность колонки «пятну» определяется
    // только хэшем координат центра, поэтому решение одинаково при генерации любого соседнего чанка.
    if (anchor_inside && surface == Block_Types::Grass &&
        (biome == Biome_Id::Plains || biome == Biome_Id::Forest ||
         biome == Biome_Id::Birch_Forest || biome == Biome_Id::Steppe)) {
        static constexpr int k_dx[5] = {0, 1, -1, 0, 0};
        static constexpr int k_dz[5] = {0, 0, 0, 1, -1};
        bool wild_carrot = false;
        for (int i = 0; i < 5 && !wild_carrot; ++i) {
            const int cx = world_x - k_dx[i];
            const int cz = world_z - k_dz[i];
            const uint32_t h = static_cast<uint32_t>(hash_position(cx, cz, m_seed, 77));
            if (h % 1000u >= static_cast<uint32_t>(Config::wild_carrot_patch_per_mille_plains)) continue;
            const Biome_Id center_biome = (i == 0) ? biome : column_at(cx, cz).biome;
            const bool plains_like = center_biome == Biome_Id::Plains || center_biome == Biome_Id::Steppe;
            const bool forest_like = center_biome == Biome_Id::Forest || center_biome == Biome_Id::Birch_Forest;
            if (!plains_like && !forest_like) continue;
            // Лес: из тех же попаданий оставляем примерно треть.
            if (forest_like && (h / 1000u) % 3u != 0u) continue;
            // Соседние клетки пятна занимаются не всегда — форма неровная.
            if (i != 0 && ((h >> 12) + static_cast<uint32_t>(i) * 7u) % 100u >= 55u) continue;
            wild_carrot = true;
        }
        if (wild_carrot) {
            const auto put = [&](int y, Block_Types type) {
                const int lx = world_x - chunk.get_chunk_x() * Config::chunk_size;
                const int ly = y - chunk_min_y;
                const int lz = world_z - chunk.get_chunk_z() * Config::chunk_size;
                if (lx >= 0 && lx < Config::chunk_size && ly >= 0 && ly < Config::chunk_height &&
                    lz >= 0 && lz < Config::chunk_size) chunk.set_block(lx, ly, lz, type);
            };
            // Direct column lookup above its terrain is Air because the
            // anchor is at/above sea level; output coordinates are clipped.
            if(terrain_height+1>=chunk_min_y){
                if(!surface_intact())return;
                put(terrain_height, Block_Types::Wild_Farmland);
                put(terrain_height + 1, Block_Types::Carrot_Crop_3);
            }
            flora_frequency = 0;
        }
    }

    if (anchor_inside && flora_frequency > 0 && flora_roll < flora_frequency) {
        const int y=terrain_height+1,ly=y-chunk_min_y;
        if(ly>=0 && ly<Config::chunk_height && y>=Config::world_min_y && y<=Config::world_max_y){
            if(!surface_intact())return;
            chunk.set_block(anchor_lx,ly,anchor_lz,flora);
        }
    }

    const int tree_roll = roll(rng);
    // Conservative radius-one rejection avoids sending every surface column.
    // The full species-specific anchor, density and variant run on the GPU.
    // If capture is refused (capacity/catalog), retain the legacy CPU path.
    const auto nativeRule=Gpu_Tree_Overlay::species_rule(uint32_t(biome));
    bool nativeTreeHandled=false;
    if(nativeRule.species!=Gpu_Tree_Overlay::no_tree && terrain_height>=kSeaLevel && column.slope<=4.0){
        if(nativeRule.species!=6u && !regular_tree_candidate && !is_tree_anchor(world_x,world_z,m_seed,1))
            nativeTreeHandled=true;
        else if(!in_village_territory()){
            if(!surface_intact())return;
            nativeTreeHandled=chunk.capture_tree_candidate(uint32_t(biome),world_x,terrain_height,world_z,m_seed);
        }else nativeTreeHandled=true;
    }

    // Тип дерева и радиус расстояния до соседей. Радиус = (ширина кроны / 2) + 1,
    // чтобы кроны соседних деревьев не срастались в стену и между стволами
    // оставался проход шириной минимум в блок. Ель самая широкая внизу — ей нужен
    // самый большой отступ.
    bool has_trees = false;
    Tree_Type tree_type = Tree_Type::Oak;
    int anchor_radius = 1;
    // Процент подходящих якорей с деревом (см. passes_tree_density). Меньше — реже лес.
    int tree_density = 100;

    if(!nativeTreeHandled)
    switch (biome) {
        // Обычные биомы: радиус — минимальный шаг между стволами, плотность — доля занятых мест.
        // Лиственный лес: дубы с просветами, кроны не сливаются в стену.
        case Biome_Id::Forest:       has_trees = true; tree_type = Tree_Type::Oak;     anchor_radius = 3; tree_density = 55; break;
        case Biome_Id::Birch_Forest: has_trees = true; tree_type = Tree_Type::Birch;   anchor_radius = 3; tree_density = 40; break;
        case Biome_Id::Aspen_Grove:  has_trees = true; tree_type = Tree_Type::Aspen;   anchor_radius = 4; tree_density = 48; break;
        case Biome_Id::Beech_Forest: has_trees = true; tree_type = Tree_Type::Beech;   anchor_radius = 4; tree_density = 52; break;
        case Biome_Id::Cherry_Grove: has_trees = true; tree_type = Tree_Type::Cherry;  anchor_radius = 4; tree_density = 40; break;
        case Biome_Id::Temperate_Rainforest:
            has_trees = true; tree_type = Tree_Type::Redwood; anchor_radius = 5; tree_density = 35; break;
        case Biome_Id::Taiga:
        case Biome_Id::Snowy_Taiga:
            has_trees = true; tree_type = Tree_Type::Spruce; anchor_radius = 4; tree_density = 60; break;
        case Biome_Id::Jungle:       has_trees = true; tree_type = Tree_Type::Jungle;  anchor_radius = 4; tree_density = 50; break;
        case Biome_Id::Swamp:        has_trees = true; tree_type = Tree_Type::Willow;  anchor_radius = 5; tree_density = 34; break;
        case Biome_Id::Mangrove_Swamp:
            has_trees = true; tree_type = Tree_Type::Mangrove; anchor_radius = 4; tree_density = 58; break;
        case Biome_Id::Savanna:
            has_trees = true;
            tree_type = (hash_position(world_x, world_z, m_seed, 0xBA0B) % 4u == 0u)
                      ? Tree_Type::Baobab : Tree_Type::Acacia;
            anchor_radius = tree_type == Tree_Type::Baobab ? 5 : 4;
            tree_density = 27;
            break;
        // Слизовые ивы редкие: расстояние между ними 50+ блоков.
        case Biome_Id::Slime:        has_trees = true; tree_type = Tree_Type::Slimewood; anchor_radius = 4; break;
        default: break;
    }

    // Дерево не растёт на обрыве — корень должен стоять на пологой земле.
    if (column.slope > 4.0) has_trees = false;

    if (!nativeTreeHandled && terrain_height >= kSeaLevel && has_trees &&
        (tree_type == Tree_Type::Slimewood
            ? is_sparse_tree_anchor(world_x, world_z, m_seed)
            : is_tree_anchor(world_x, world_z, m_seed, anchor_radius) &&
              passes_tree_density(world_x, world_z, m_seed, tree_density)) &&
        (!in_village_territory())) {
        if(!surface_intact())return;
        const auto setter = [&](int x, int y, int z, Block_Types type) {
            // Воксель вне этого чанка не меняется — полный get_block (колонка + шум) для него не нужен.
            const int lx = x - chunk.get_chunk_x() * Config::chunk_size;
            const int ly = y - chunk_min_y;
            const int lz = z - chunk.get_chunk_z() * Config::chunk_size;
            if (lx < 0 || lx >= Config::chunk_size ||
                ly < 0 || ly >= Config::chunk_height ||
                lz < 0 || lz >= Config::chunk_size) return;

            // Структура ставится только в уже пустой воксель, поэтому дерево
            // никогда не перезаписывает рельеф или столб воды.
            if (get_block(x, y, z) != Block_Types::Air) return;
            chunk.set_block(lx, ly, lz, type);
        };
        if(!chunk.capture_tree(tree_type,world_x,terrain_height,world_z,m_seed,
                               [&](int x,int y,int z){return get_block(x,y,z)==Block_Types::Air;},uint32_t(biome),true))
            Tree_Generator::place_tree(tree_type, world_x, terrain_height, world_z, setter, rng, m_seed);
    }

    if (biome == Biome_Id::Desert && tree_roll == 0 &&
        (!in_village_territory())) {
        if(!surface_intact())return;
        const auto setter = [&](int x, int y, int z, Block_Types type) {
            const int lx = x - chunk.get_chunk_x() * Config::chunk_size;
            const int ly = y - chunk_min_y;
            const int lz = z - chunk.get_chunk_z() * Config::chunk_size;
            if (lx >= 0 && lx < Config::chunk_size &&
                ly >= 0 && ly < Config::chunk_height &&
                lz >= 0 && lz < Config::chunk_size)
                chunk.set_block(lx, ly, lz, type);
        };
        if(!chunk.capture_tree(Tree_Type::Palm,world_x,terrain_height,world_z,m_seed,
                               [](int,int,int){return true;},uint32_t(biome)))
            Tree_Generator::place_tree(Tree_Type::Palm, world_x, terrain_height, world_z, setter, rng, m_seed);
    }

    // Засухоустойчивые растения пустынь: кактусы появляются редко и только на песке.
    // Высота детерминирована мировыми координатами, поэтому результат не зависит от
    // порядка загрузки чанков.
    if (anchor_inside && (biome == Biome_Id::Desert || biome == Biome_Id::Cold_Desert ||
         biome == Biome_Id::Badlands) &&
        (surface == Block_Types::Sand || surface == Block_Types::Red_Sand) &&
        hash_position(world_x, world_z, m_seed, 0xCAC7) % 83u == 0u) {
        const int cactus_height = 1 + static_cast<int>(
            hash_position(world_x, world_z, m_seed, 0xCA72) % 3u);
        if(terrain_height+cactus_height<chunk_min_y || !surface_intact())return;
        for (int dy = 1; dy <= cactus_height; ++dy)
            put_if_air(world_x, terrain_height + dy, world_z, Block_Types::Cactus);
    }
}

bool World_Generator::export_gpu_climate_tables(Gpu_Climate_Tables& out) const {
    return Gpu_Climate_Tables::build(m_noise_environment.get(), {
        m_temperature.gradients.get(), m_humidity.gradients.get(), m_continental.gradients.get(),
        m_erosion.gradients.get(), m_weirdness.gradients.get(), m_terrain.gradients.get(),
        m_detail.gradients.get(), m_mountain.gradients.get()}, out);
}

bool World_Generator::export_gpu_climate_reference(int chunk_x,int chunk_z,
    std::array<Gpu_Climate_Dispatch::Terrain,Gpu_Climate_Dispatch::columns>& out) const {
    Gpu_Climate_Dispatch::RawPush p;
    if (!m_noise_environment || !m_dimension || m_dimension->terrain!=Terrain_Mode::Noise ||
        !m_dimension->ground || !Gpu_Climate_Dispatch::make(chunk_x,chunk_z,p)) return false;
    for(int z=0;z<32;++z) for(int x=0;x<32;++x) {
        const auto c=build_column(p.origin_x+x,p.origin_z+z);
        out[z*32+x]={float(c.surface_height),float(c.slope),float(c.temperature),float(c.humidity),float(c.continentalness),
                     float(c.erosion),float(c.weirdness),float(c.mountainness)};
    }
    return true;
}


bool World_Generator::export_gpu_layer_push(int chunk_x,int chunk_z,Gpu_Layer_Dispatch::Push& out) const {
    if(!m_noise_environment || !m_dimension || m_dimension->terrain!=Terrain_Mode::Noise ||
       !m_dimension->ground) return false;
    return Gpu_Layer_Dispatch::make(chunk_x,chunk_z,m_seed,m_dimension->single_biome,
        static_cast<uint32_t>(m_biome),static_cast<uint32_t>(Biome_Id::Count),out);
}

bool World_Generator::export_gpu_layer_reference(int chunk_x,int chunk_z,
    std::array<Gpu_Layer_Dispatch::Layer,Gpu_Layer_Dispatch::columns>& out) const {
    Gpu_Layer_Dispatch::Push p;
    if(!export_gpu_layer_push(chunk_x,chunk_z,p)) return false;
    std::array<Gpu_Layer_Dispatch::Layer,Gpu_Layer_Dispatch::columns> next{};
    for(int z=0;z<32;++z) for(int x=0;x<32;++x) {
        const int wx=p.origin_x+x,wz=p.origin_z+z;
        const auto c=build_column(wx,wz);
        // At floor(height) the subsurface branch is always the upper mantle.
        const auto top=surface_block_for(wx,wz,c);
        const auto mantle=subsurface_block_for(wx,c.height,wz,c);
        next[z*32+x]={float(c.surface_height),static_cast<uint32_t>(c.biome),
            Gpu_Layer_Dispatch::pack(static_cast<Block_ID>(top),static_cast<Block_ID>(mantle))};
    }
    out=next;return true;
}


// The same tile-indexed placement commands are replayed by CPU and by native
// GPU material generation. There is no second, approximate ocean generator.
void World_Generator::place_oceans_in_chunk(Generation_Overlay& chunk) const {
    if(!m_structures || !m_dimension->ground || m_dimension->terrain!=Terrain_Mode::Noise)return;
    constexpr int N=Config::chunk_size,H=Config::chunk_height;
    const int64_t xx=int64_t(chunk.get_chunk_x())*N,zz=int64_t(chunk.get_chunk_z())*N;
    const int64_t yy=int64_t(chunk.get_chunk_y())*H;
    if(xx<INT32_MIN+4096||zz<INT32_MIN+4096||xx>INT32_MAX-4096||zz>INT32_MAX-4096 ||
       yy>kSeaLevel+8 || yy+H<kSeaLevel-60)return;
    const int x0=int(xx),z0=int(zz),x1=x0+N-1,z1=z0+N-1;
    const int y0=int(yy),y1=y0+H-1;
    constexpr int reach=Ocean_Regions::reach;
    const bool extra=m_classic_landmarks&&m_dimension->id==Dimension_Id::Overworld;
    for(int cz=Ocean_Regions::floor_div(z0-reach,Ocean_Regions::cell_size);
        cz<=Ocean_Regions::floor_div(z1+reach,Ocean_Regions::cell_size);++cz)
      for(int cx=Ocean_Regions::floor_div(x0-reach,Ocean_Regions::cell_size);
          cx<=Ocean_Regions::floor_div(x1+reach,Ocean_Regions::cell_size);++cx){
        if(!Ocean_Regions::valid_region(cx,cz)||!(Ocean_Regions::candidate(m_seed,cx,cz)||
             (extra&&Ocean_Regions::survey_candidate(m_seed,cx,cz))))continue;
        const auto [center_x,center_z]=Ocean_Regions::centre(m_seed,cx,cz);
        if(int64_t(center_x)+Ocean_Regions::half_extent<x0 ||
           int64_t(center_x)-Ocean_Regions::half_extent>x1 ||
           int64_t(center_z)+Ocean_Regions::half_extent<z0 ||
           int64_t(center_z)-Ocean_Regions::half_extent>z1)continue;
        if(Ocean_Regions::survey_candidate(m_seed,cx,cz)){
            const auto biome=column_at(center_x,center_z).biome;
            if(biome!=Biome_Id::Ocean&&biome!=Biome_Id::Cold_Ocean&&biome!=Biome_Id::Warm_Ocean&&
               biome!=Biome_Id::Coral_Reef)continue;
        }
        const auto plan=m_structures->ocean_plan_in_cell(cx,cz,extra,ocean_salvage_halls_enabled());
        if(!plan)continue;
        const auto& layout=plan->layout;
        if(plan->x>x1 || int64_t(plan->x)+layout.size_x-1<x0 ||
           plan->z>z1 || int64_t(plan->z)+layout.size_z-1<z0 ||
           plan->y>y1 || int64_t(plan->y)+layout.size_y-1<y0)continue;
        const int lx0=std::max(0,x0-plan->x),lx1=std::min(layout.size_x-1,x1-plan->x);
        const int lz0=std::max(0,z0-plan->z),lz1=std::min(layout.size_z-1,z1-plan->z);
        for(int tz=lz0/Ocean_Layout::tile_size;tz<=lz1/Ocean_Layout::tile_size;++tz)
          for(int tx=lx0/Ocean_Layout::tile_size;tx<=lx1/Ocean_Layout::tile_size;++tx){
            const int tile=tz*Ocean_Layout::tile_count+tx;
            for(uint32_t i=layout.tile_offsets[size_t(tile)];i<layout.tile_offsets[size_t(tile+1)];++i){
                const Ocean_Block& b=layout.blocks[i];
                const int64_t x=int64_t(plan->x)+b.x,y=int64_t(plan->y)+b.y,z=int64_t(plan->z)+b.z;
                if(x>=x0&&x<=x1&&y>=y0&&y<=y1&&z>=z0&&z<=z1)
                    chunk.set_block(int(x)-x0,int(y)-y0,int(z)-z0,b.type);
            }
          }
    }
}

std::optional<glm::ivec3> World_Generator::locate_ocean_landmark(int x,int z) const {
    using namespace Ocean_Regions;
    constexpr int reach_blocks=4096;
    if(!m_structures||m_dimension->id!=Dimension_Id::Overworld||
       m_dimension->terrain!=Terrain_Mode::Noise||!m_dimension->ground||
       std::abs(int64_t(x))>10'000'000||std::abs(int64_t(z))>10'000'000)return {};
    struct Candidate {int64_t d;int cx,cz,x,z;};
    std::vector<Candidate> candidates;
    for(int cz=Ocean_Regions::floor_div(z-reach_blocks,cell_size);cz<=Ocean_Regions::floor_div(z+reach_blocks,cell_size);++cz)
      for(int cx=Ocean_Regions::floor_div(x-reach_blocks,cell_size);cx<=Ocean_Regions::floor_div(x+reach_blocks,cell_size);++cx){
        if(!valid_region(cx,cz)||!candidate(m_seed,cx,cz))continue;
        const auto [wx,wz]=centre(m_seed,cx,cz);
        const int64_t dx=int64_t(wx)-x,dz=int64_t(wz)-z;
        const auto d=dx*dx+dz*dz;
        if(d<=int64_t(reach_blocks)*reach_blocks)candidates.push_back({d,cx,cz,wx,wz});
      }
    std::stable_sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b){return a.d<b.d;});
    for(const auto& site:candidates){
        const auto plan=m_structures->ocean_plan_in_cell(site.cx,site.cz,m_classic_landmarks,ocean_salvage_halls_enabled());
        if(plan&&!plan->layout.survey)return glm::ivec3(site.x,plan->y,site.z);
    }
    return {};
}

std::optional<glm::ivec3> World_Generator::ocean_jelly_origin(int x,int y,int z) const {
    if(!m_structures||m_dimension->id!=Dimension_Id::Overworld||m_dimension->terrain!=Terrain_Mode::Noise||
       y<kSeaLevel-60||y>kSeaLevel+3||int64_t(x)<INT32_MIN+4096||int64_t(x)>INT32_MAX-4096||
       int64_t(z)<INT32_MIN+4096||int64_t(z)>INT32_MAX-4096)return {};
    using namespace Ocean_Regions;
    // Inset of any structure site is larger than the patrol query reach.
    const int cx=Ocean_Regions::floor_div(x,cell_size),cz=Ocean_Regions::floor_div(z,cell_size);
    if(!valid_region(cx,cz)||!candidate(m_seed,cx,cz))return {};
    const auto [a,b]=centre(m_seed,cx,cz);
    if(std::abs(a-x)>52||std::abs(b-z)>52)return {};
    const auto p=m_structures->ocean_plan_in_cell(cx,cz,m_classic_landmarks,ocean_salvage_halls_enabled());
    if(!p||p->layout.survey||std::abs(y-(p->y+6))>30)return {};
    return glm::ivec3(p->x,p->y,p->z);
}

bool World_Generator::ocean_salvage_halls_enabled() const noexcept {
    return m_ocean_salvage_halls&&m_classic_landmarks&&m_generation_algorithm==9u&&m_dimension&&
           m_dimension->id==Dimension_Id::Overworld&&m_dimension->ground&&m_dimension->terrain==Terrain_Mode::Noise;
}

bool World_Generator::ocean_chest_at(int x,int y,int z,bool* survey,bool* salvage) const {
    if(survey)*survey=false;
    if(salvage)*salvage=false;
    if(!m_structures || !m_dimension->ground || m_dimension->terrain!=Terrain_Mode::Noise)return false;
    if(int64_t(x)<INT32_MIN+4096||int64_t(z)<INT32_MIN+4096||
       int64_t(x)>INT32_MAX-4096||int64_t(z)>INT32_MAX-4096)return false;
    if(y<kSeaLevel-60 || y>kSeaLevel+8)return false;
    constexpr int reach=Ocean_Regions::reach;
    const bool extra=m_classic_landmarks&&m_dimension->id==Dimension_Id::Overworld;
    for(int cz=Ocean_Regions::floor_div(z-reach,Ocean_Regions::cell_size);
        cz<=Ocean_Regions::floor_div(z+reach,Ocean_Regions::cell_size);++cz)
      for(int cx=Ocean_Regions::floor_div(x-reach,Ocean_Regions::cell_size);
          cx<=Ocean_Regions::floor_div(x+reach,Ocean_Regions::cell_size);++cx){
        if(!Ocean_Regions::valid_region(cx,cz)||!(Ocean_Regions::candidate(m_seed,cx,cz)||
             (extra&&Ocean_Regions::survey_candidate(m_seed,cx,cz))))continue;
        const auto [center_x,center_z]=Ocean_Regions::centre(m_seed,cx,cz);
        if(int64_t(center_x)-Ocean_Regions::half_extent>x ||
           int64_t(center_x)+Ocean_Regions::half_extent<x ||
           int64_t(center_z)-Ocean_Regions::half_extent>z ||
           int64_t(center_z)+Ocean_Regions::half_extent<z)continue;
        if(Ocean_Regions::survey_candidate(m_seed,cx,cz)){
            const auto biome=column_at(center_x,center_z).biome;
            if(biome!=Biome_Id::Ocean&&biome!=Biome_Id::Cold_Ocean&&biome!=Biome_Id::Warm_Ocean&&
               biome!=Biome_Id::Coral_Reef)continue;
        }
        const auto plan=m_structures->ocean_plan_in_cell(cx,cz,extra,ocean_salvage_halls_enabled());
        if(!plan||y<plan->y||y>=plan->y+plan->layout.size_y ||
           x<plan->x||x>=plan->x+plan->layout.size_x||
           z<plan->z||z>=plan->z+plan->layout.size_z)continue;
        for(const auto& chest:plan->layout.chests)
            if(x==plan->x+chest.x && y==plan->y+chest.y && z==plan->z+chest.z){
                if(survey)*survey=plan->layout.survey;
                if(salvage)*salvage=std::ranges::any_of(plan->layout.salvage_chests,[&](const auto& mark){
                    return mark.x==chest.x&&mark.y==chest.y&&mark.z==chest.z;
                });
                return true;
            }
    }
    return false;
}

void World_Generator::place_fortresses_in_chunk(Generation_Overlay& chunk) const {
    if(!m_structures || !m_dimension->ground || m_dimension->terrain!=Terrain_Mode::Noise)return;
    constexpr int N=Config::chunk_size,H=Config::chunk_height;
    const int64_t xx=int64_t(chunk.get_chunk_x())*N,zz=int64_t(chunk.get_chunk_z())*N;
    const int64_t yy=int64_t(chunk.get_chunk_y())*H;
    if(xx<INT32_MIN+4096||zz<INT32_MIN+4096||xx>INT32_MAX-4096||zz>INT32_MAX-4096 ||
       yy>kSeaLevel+160 || yy+H<kSeaLevel)return;
    const int x0=int(xx),z0=int(zz),x1=x0+N-1,z1=z0+N-1;
    const int y0=int(yy),y1=y0+H-1;
    constexpr int reach=Fortress_Regions::reach;
    for(int cz=Fortress_Regions::floor_div(z0-reach,Fortress_Regions::cell_size);
        cz<=Fortress_Regions::floor_div(z1+reach,Fortress_Regions::cell_size);++cz)
      for(int cx=Fortress_Regions::floor_div(x0-reach,Fortress_Regions::cell_size);
          cx<=Fortress_Regions::floor_div(x1+reach,Fortress_Regions::cell_size);++cx){
        if(!Fortress_Regions::valid_region(cx,cz)||!Fortress_Regions::candidate(m_seed,cx,cz))continue;
        const auto [center_x,center_z]=Fortress_Regions::centre(m_seed,cx,cz);
        if(int64_t(center_x)+Fortress_Regions::half_extent<x0 ||
           int64_t(center_x)-Fortress_Regions::half_extent>x1 ||
           int64_t(center_z)+Fortress_Regions::half_extent<z0 ||
           int64_t(center_z)-Fortress_Regions::half_extent>z1)continue;
        const auto plan=m_structures->fortress_plan_in_cell(cx,cz);
        if(!plan)continue;
        const auto& layout=plan->layout;
        if(plan->x>x1 || int64_t(plan->x)+layout.size_x-1<x0 ||
           plan->z>z1 || int64_t(plan->z)+layout.size_z-1<z0 ||
           plan->y>y1 || int64_t(plan->y)+layout.size_y-1<y0)continue;
        const int lx0=std::max(0,x0-plan->x),lx1=std::min(layout.size_x-1,x1-plan->x);
        const int lz0=std::max(0,z0-plan->z),lz1=std::min(layout.size_z-1,z1-plan->z);
        for(int tz=lz0/Fortress_Layout::tile_size;tz<=lz1/Fortress_Layout::tile_size;++tz)
          for(int tx=lx0/Fortress_Layout::tile_size;tx<=lx1/Fortress_Layout::tile_size;++tx){
            const int tile=tz*Fortress_Layout::tile_count+tx;
            for(uint32_t i=layout.tile_offsets[size_t(tile)];i<layout.tile_offsets[size_t(tile+1)];++i){
                const Fortress_Block& b=layout.blocks[i];
                const int64_t x=int64_t(plan->x)+b.x,y=int64_t(plan->y)+b.y,z=int64_t(plan->z)+b.z;
                if(x>=x0&&x<=x1&&y>=y0&&y<=y1&&z>=z0&&z<=z1)
                    chunk.set_block(int(x)-x0,int(y)-y0,int(z)-z0,b.type);
            }
          }
    }
}

bool World_Generator::fortress_chest_at(int x,int y,int z) const {
    if(!m_structures || !m_dimension->ground || m_dimension->terrain!=Terrain_Mode::Noise)return false;
    if(int64_t(x)<INT32_MIN+4096||int64_t(z)<INT32_MIN+4096||
       int64_t(x)>INT32_MAX-4096||int64_t(z)>INT32_MAX-4096)return false;
    if(y<kSeaLevel || y>kSeaLevel+150)return false;
    constexpr int reach=Fortress_Regions::reach;
    for(int cz=Fortress_Regions::floor_div(z-reach,Fortress_Regions::cell_size);
        cz<=Fortress_Regions::floor_div(z+reach,Fortress_Regions::cell_size);++cz)
      for(int cx=Fortress_Regions::floor_div(x-reach,Fortress_Regions::cell_size);
          cx<=Fortress_Regions::floor_div(x+reach,Fortress_Regions::cell_size);++cx){
        if(!Fortress_Regions::valid_region(cx,cz)||!Fortress_Regions::candidate(m_seed,cx,cz))continue;
        const auto [center_x,center_z]=Fortress_Regions::centre(m_seed,cx,cz);
        if(int64_t(center_x)-Fortress_Regions::half_extent>x ||
           int64_t(center_x)+Fortress_Regions::half_extent<x ||
           int64_t(center_z)-Fortress_Regions::half_extent>z ||
           int64_t(center_z)+Fortress_Regions::half_extent<z)continue;
        const auto plan=m_structures->fortress_plan_in_cell(cx,cz);
        if(!plan||y<plan->y||y>=plan->y+plan->layout.size_y ||
           x<plan->x||x>=plan->x+plan->layout.size_x||
           z<plan->z||z>=plan->z+plan->layout.size_z)continue;
        for(const auto& chest:plan->layout.chests)
            if(x==plan->x+chest.x && y==plan->y+chest.y && z==plan->z+chest.z)return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Nether ecology + underground architecture. Runs in the same deterministic
// overlay stage as all other structures. No worker-local RNG or chunk mutation.
// ---------------------------------------------------------------------------
void World_Generator::place_nether_features_in_chunk(Generation_Overlay& overlay) const {
    if(m_dimension->terrain!=Terrain_Mode::Nether)return;
    constexpr int N=Config::chunk_size,H=Config::chunk_height;
    const int64_t x64=int64_t(overlay.get_chunk_x())*N;
    const int64_t y64=int64_t(overlay.get_chunk_y())*H;
    const int64_t z64=int64_t(overlay.get_chunk_z())*N;
    if(x64<INT32_MIN+4096||z64<INT32_MIN+4096||x64>INT32_MAX-4096||z64>INT32_MAX-4096||
       y64<INT32_MIN+H||y64>INT32_MAX-H)return;
    const int x0=int(x64),z0=int(z64),y0=int(y64);
    // Sparse natural magma is part of the shared ordered decoration plan,
    // before the existing fungi, ceiling deposits and structure commands.
    if(m_generation_algorithm==9)Nether_Magma::emit(m_seed,x0,y0,z0,
        [this](int x,int y,int z){return dimension_block(x,y,z);},
        [&](int x,int y,int z){overlay.set_block(x-x0,y-y0,z-z0,Magma_Block::block);});
    if(y64+H-1<40||y64>218)return;
    // Size-bounded ceiling pockets. Every bordering chunk sees the same
    // candidate and reads procedural base voxels, never neighboring saves.
    {
        using namespace Nether_Glowstone;
        const auto div=Nether_Structures::floor_div;
        const auto air=[&](int x,int y,int z){return dimension_block(x,y,z)==Block_Types::Air;};
        for(int cy=div(y0-scan_hi,cell);cy<=div(y0+H-1,cell);++cy){
            const int first=std::max(min_height,cy*cell+scan_lo),last=std::min(max_height,cy*cell+scan_hi);
            if(last<first||last<y0||first-3>y0+H-1)continue;
            for(int cz=div(z0-reach,cell);cz<=div(z0+N-1+reach,cell);++cz)
              for(int cx=div(x0-reach,cell);cx<=div(x0+N-1+reach,cell);++cx){
                const auto point=site(m_seed,cx,cy,cz);
                const auto [ax,az,h]=point;
                if((h&3u)!=0u||(std::abs(ax)<=42&&std::abs(az)<=42))continue;
                if(ax+reach<x0||ax-reach>=x0+N||az+reach<z0||az-reach>=z0+N)continue;
                for(int y=last;y>=first;--y){
                    const auto cap=dimension_block(ax,y+1,az);
                    if(cap!=Block_Types::Nether_Rock&&cap!=Block_Types::Basalt&&cap!=Block_Types::Scoria)continue;
                    if(!air(ax,y,az)||!air(ax,y-1,az)||!air(ax,y-2,az))continue;
                    hanging({ax,y,az},h,air,[&](int x,int wy,int z){
                        overlay.set_block(x-x0,wy-y0,z-z0,Block_Types::Glowstone);
                    });
                    break;
                }
              }
        }
    }
    constexpr int cell=32,reach=9;
    // Chunk-agnostic anchor scan: neighbouring chunks see exactly the same tree.
    for(int cz=Nether_Structures::floor_div(z0-reach,cell);
            cz<=Nether_Structures::floor_div(z0+N-1+reach,cell);++cz)
      for(int cx=Nether_Structures::floor_div(x0-reach,cell);
              cx<=Nether_Structures::floor_div(x0+N-1+reach,cell);++cx){
        const uint64_t h=Nether_Structures::hash(m_seed,cx,cz,0x4e45544846454154ull);
        const int ax=cx*cell+4+int((h>>6u)%24u);
        const int az=cz*cell+4+int((h>>22u)%24u);
        if(std::abs(int64_t(ax))<=42 && std::abs(int64_t(az))<=42)continue;
        const int biome=m_fp32_dimensions->dimensionNetherBiome(ax,az,m_seed);
        if(biome==0)continue;
        const bool forest=biome==1||biome==2;
        // Require a real accessible rock/soil surface: no floating roots.
        int ground=-1;
        for(int y=188;y>=42;--y){
            const auto type=dimension_block(ax,y,az);
            if(type==Block_Types::Air||type==Block_Types::Lava)continue;
            if(dimension_block(ax,y+1,az)==Block_Types::Air &&
               dimension_block(ax,y+4,az)==Block_Types::Air){ground=y;break;}
        }
        if(ground<0)continue;
        const int height=forest?6+int((h>>37u)%5u):7+int((h>>39u)%8u);
        if(ground+height+4<y0||ground>y0+H-1)continue;
        const auto put=[&](int wx,int wy,int wz,Block_Types type){
            overlay.set_block(wx-x0,wy-y0,wz-z0,type);
        };
        if(forest){
            const auto stem=biome==1?Block_Types::Ember_Fungus_Stem:Block_Types::Azure_Fungus_Stem;
            const auto cap=biome==1?Block_Types::Ember_Fungus_Crown:Block_Types::Azure_Fungus_Crown;
            for(int y=1;y<=height;++y)put(ax,ground+y,az,stem);
            // Layered cap, not a flat Minecraft mushroom silhouette.
            for(int dy=-1;dy<=2;++dy){
                const int radius=dy==2?2:dy==-1?2:3;
                for(int dz=-radius;dz<=radius;++dz)
                  for(int dx=-radius;dx<=radius;++dx){
                    if(dx*dx+dz*dz > radius*radius+2)continue;
                    if(dx==0&&dz==0&&dy<=0)continue;
                    put(ax+dx,ground+height+dy,az+dz,cap);
                  }
            }
            if((h&3u)==0u)put(ax+4,ground+1,az,Block_Types::Glow_Shard);
        }else if(biome==3){
            for(int yy=1;yy<=height;++yy){
                put(ax,ground+yy,az,Block_Types::Nether_Fossil);
                if(yy>=3&&yy<=height-2&&yy%3==0){
                    put(ax+1,ground+yy,az,Block_Types::Nether_Fossil);
                    put(ax-1,ground+yy,az,Block_Types::Nether_Fossil);
                }
            }
            put(ax,ground+height+1,az,Block_Types::Glow_Shard);
        }else if(biome==4){
            for(int yy=1;yy<=height;++yy){
                put(ax,ground+yy,az,Block_Types::Basalt);
                if(yy<height/2){
                    put(ax+1,ground+yy,az,Block_Types::Scoria);
                    put(ax,ground+yy,az+1,Block_Types::Scoria);
                }
            }
            put(ax,ground+height+1,az,Block_Types::Glow_Shard);
        }
    }
}

bool World_Generator::bastion_foundry_enabled() const noexcept {
    return m_bastion_foundry&&m_classic_landmarks&&m_generation_algorithm==9u&&m_dimension&&
           m_dimension->id==Dimension_Id::Nether&&m_dimension->terrain==Terrain_Mode::Nether;
}

std::shared_ptr<const Bastion_Foundry::Plan> World_Generator::bastion_foundry_in_cell(int cell_x,int cell_z) const {
    if(!bastion_foundry_enabled()||!m_structures)return {};
    auto site=Nether_Structures::site(m_seed,cell_x,cell_z);
    if(!site||Nether_Structures::choose_kind(get_nether_biome(site->x,site->z),site->layout_seed)
            !=Nether_Structures::Kind::Bastion)return {};
    return m_structures->cached_bastion_foundry(cell_x,cell_z,[&]()->std::shared_ptr<const Bastion_Foundry::Plan>{
        // Query exactly the existing exterior decoration overlay, not this
        // structure pass, a chunk residency lookup or edited world blocks.
        // The bounded sampled ledge is outside stock bastion writes (x +/-9,
        // abs(z) >=24) and all other sites are in disjoint cells.
        using P=Bastion_Foundry::Point;
        struct Patch {P chunk;std::vector<uint32_t> words;};
        std::vector<Patch> patches;patches.reserve(8);
        const auto read=[&](P q){
            const int x=site->x+q[0],y=site->y+q[1],z=site->z+q[2];
            const P c{Nether_Structures::floor_div(x,Config::chunk_size),
                      Nether_Structures::floor_div(y,Config::chunk_height),
                      Nether_Structures::floor_div(z,Config::chunk_size)};
            auto it=std::find_if(patches.begin(),patches.end(),[&](const auto& patch){return patch.chunk==c;});
            if(it==patches.end()){
                patches.push_back(Patch{c,{}});it=std::prev(patches.end());
                Generation_Overlay layer(c[0],c[1],c[2],it->words);
                place_nether_features_in_chunk(layer);
            }
            const int lx=x-c[0]*Config::chunk_size,ly=y-c[1]*Config::chunk_height,lz=z-c[2]*Config::chunk_size;
            const uint32_t address=uint32_t(lx|(lz<<5)|(ly<<10));
            for(auto i=it->words.rbegin();i!=it->words.rend();++i)
                if((*i>>16u)==address)return static_cast<Block_Types>(*i&0xffffu);
            return dimension_block(x,y,z);
        };
        auto anchor=Bastion_Foundry::find_anchor(read);
        if(!anchor)return {};
        return std::make_shared<const Bastion_Foundry::Plan>(Bastion_Foundry::make_plan(std::move(*anchor)));
    });
}

void World_Generator::place_nether_structures_in_chunk(Generation_Overlay& chunk) const {
    if(m_dimension->terrain!=Terrain_Mode::Nether)return;
    constexpr int N=Config::chunk_size,H=Config::chunk_height;
    const int64_t xx=int64_t(chunk.get_chunk_x())*N,zz=int64_t(chunk.get_chunk_z())*N;
    const int64_t yy=int64_t(chunk.get_chunk_y())*H;
    if(xx<INT32_MIN+4096||zz<INT32_MIN+4096||xx>INT32_MAX-4096||zz>INT32_MAX-4096||
       yy>150||yy+H<55)return;
    const int x0=int(xx),z0=int(zz),x1=x0+N-1,z1=z0+N-1,y0=int(yy),y1=y0+H-1;
    constexpr int reach=Nether_Structures::half_extent;
    for(int cz=Nether_Structures::floor_div(z0-reach,Nether_Structures::cell_size);
            cz<=Nether_Structures::floor_div(z1+reach,Nether_Structures::cell_size);++cz)
      for(int cx=Nether_Structures::floor_div(x0-reach,Nether_Structures::cell_size);
              cx<=Nether_Structures::floor_div(x1+reach,Nether_Structures::cell_size);++cx){
        auto site=Nether_Structures::site(m_seed,cx,cz);
        if(site){
            site->kind=Nether_Structures::choose_kind(m_fp32_dimensions->dimensionNetherBiome(site->x,site->z,m_seed),site->layout_seed);
        }else if(m_classic_landmarks){
            if(const auto base=Nether_Structures::site(m_seed,cx,cz,true);
               base&&base->x+5>=x0&&base->x-5<=x1&&base->z+6>=z0&&base->z-5<=z1)
                site=Nether_Structures::anchor_waystation(*base,[this](int x,int y,int z){return dimension_block(x,y,z);});
        }
        if(!site)continue;
        if(site->x+reach<x0||site->x-reach>x1||site->z+reach<z0||site->z-reach>z1||
           site->y+Nether_Structures::max_height<y0||site->y-4>y1)continue;
        const bool small=site->kind==Nether_Structures::Kind::Waystation;
        const int lx=std::max(x0,site->x-(small?5:reach)),hx=std::min(x1,site->x+(small?5:reach));
        const int lz=std::max(z0,site->z-(small?5:reach)),hz=std::min(z1,site->z+(small?6:reach));
        const int ly=std::max(y0,site->y-4),hy=std::min(y1,site->y+(small?7:Nether_Structures::max_height-1));
        for(int y=ly;y<=hy;++y)for(int z=lz;z<=hz;++z)for(int x=lx;x<=hx;++x)
            if(const auto type=Nether_Structures::block_at(*site,x,y,z))
                chunk.set_block(x-x0,y-y0,z-z0,*type);
        if(site->kind==Nether_Structures::Kind::Bastion&&bastion_foundry_enabled()&&
           site->x+Bastion_Foundry::max_x>=x0&&site->x-Bastion_Foundry::max_x<=x1&&
           site->z+Bastion_Foundry::max_z>=z0&&site->z-Bastion_Foundry::max_z<=z1&&
           site->y+Bastion_Foundry::max_y>=y0&&site->y+Bastion_Foundry::min_y<=y1){
            if(const auto foundry=bastion_foundry_in_cell(cx,cz))
                for(const auto& cell:foundry->cells){
                    const int x=site->x+cell.p[0],y=site->y+cell.p[1],z=site->z+cell.p[2];
                    if(x<x0||x>x1||y<y0||y>y1||z<z0||z>z1)continue;
                    chunk.set_block(x-x0,y-y0,z-z0,cell.type);
                    if(cell.meta)chunk.set_meta(x-x0,y-y0,z-z0,cell.meta);
                }
        }
    }
}

std::optional<std::pair<glm::ivec3,bool>> World_Generator::nether_watch_origin(int x,int y,int z) const {
    if(m_dimension->terrain!=Terrain_Mode::Nether||y<50||y>140||
       int64_t(x)<INT32_MIN+4096||int64_t(z)<INT32_MIN+4096||
       int64_t(x)>INT32_MAX-4096||int64_t(z)>INT32_MAX-4096)return {};
    using namespace Nether_Structures;
    // All eligible posts, including the query margin, stay in the site's cell.
    const auto site=Nether_Structures::site(m_seed,
        Nether_Structures::floor_div(x,cell_size),Nether_Structures::floor_div(z,cell_size));
    if(!site||std::abs(site->x-x)>58||std::abs(site->z-z)>58||std::abs(site->y-y)>26)return {};
    const auto kind=choose_kind(m_fp32_dimensions->dimensionNetherBiome(site->x,site->z,m_seed),site->layout_seed);
    if(kind!=Kind::Citadel&&kind!=Kind::Bastion)return {};
    return std::pair{glm::ivec3(site->x,site->y,site->z),kind==Kind::Bastion};
}

bool World_Generator::nether_chest_at(int x,int y,int z,bool* waystation) const {
    if(waystation)*waystation=false;
    if(m_dimension->terrain!=Terrain_Mode::Nether || y<55 || y>150 ||
       int64_t(x)<INT32_MIN+4096||int64_t(z)<INT32_MIN+4096||
       int64_t(x)>INT32_MAX-4096||int64_t(z)>INT32_MAX-4096)return false;
    constexpr int reach=Nether_Structures::half_extent;
    for(int cz=Nether_Structures::floor_div(z-reach,Nether_Structures::cell_size);
            cz<=Nether_Structures::floor_div(z+reach,Nether_Structures::cell_size);++cz)
      for(int cx=Nether_Structures::floor_div(x-reach,Nether_Structures::cell_size);
              cx<=Nether_Structures::floor_div(x+reach,Nether_Structures::cell_size);++cx){
        auto site=Nether_Structures::site(m_seed,cx,cz);
        if(site){
            site->kind=Nether_Structures::choose_kind(m_fp32_dimensions->dimensionNetherBiome(site->x,site->z,m_seed),site->layout_seed);
        }else if(m_classic_landmarks){
            if(const auto base=Nether_Structures::site(m_seed,cx,cz,true);base&&x==base->x-3&&z==base->z-3)
                site=Nether_Structures::anchor_waystation(*base,[this](int px,int py,int pz){return dimension_block(px,py,pz);});
        }
        if(!site)continue;
        if(Nether_Structures::chest_at(*site,x,y,z)){
            if(waystation)*waystation=site->kind==Nether_Structures::Kind::Waystation;
            return true;
        }
    }
    return false;
}
