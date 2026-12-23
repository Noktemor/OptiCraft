#ifndef OPTICRAFT_STRUCTURE_PLACEMENT_H
#define OPTICRAFT_STRUCTURE_PLACEMENT_H

// Определение центров деревень и кеширование детерминированных планов.
//
//  * Деревни — «пузыри» по Worley/Voronoi: в каждой ячейке kCellSize x kCellSize один
//    джиттер-центр деревни (хэш от seed и ячейки). Территория деревни — круг своего радиуса
//    вокруг центра; при перекрытии выигрывает ближайший центр (F1). Всё зависит только от
//    мировых координат, порядок загрузки чанков ни на что не влияет.
//  * Центр принимается, если он на суше, местность ровная и в радиусе не проходит река.
//  * Деревня выводится из детерминированного Village_Plan, без столба-маркера.
//  * Микрошум (micro_noise) — лёгкая value-noise для структур, которые НЕ привязаны к области
//    (разбросанные объекты). Деревни его не используют.

#include <cstdint>
#include "world/structures/Dungeon_Layout.h"
#include "world/structures/Rift_Shrine.h"
#include "world/structures/Mine_Layout.h"
#include "world/structures/Temple_Layout.h"
#include "world/structures/Ocean_Layout.h"
#include "world/structures/Fortress_Layout.h"
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include "world/generation/Structure_Plan_Cache.h"

class River_Network;
struct Village_Plan;
namespace Bastion_Foundry { struct Plan; }
namespace Rift_Pass_Route { struct Plan; }
struct Dungeon_Plan {
    int x=0,y=0,z=0;
    Dungeon_Layout layout;
};

struct Mine_Plan {
    int x=0,y=0,z=0;
    Mine_Layout layout;
};

struct Temple_Plan {
    int x=0,y=0,z=0;
    Temple_Layout layout;
};

struct Ocean_Plan {
    int x=0,y=0,z=0;
    Ocean_Layout layout;
};

struct Fortress_Plan {int x=0,y=0,z=0;Fortress_Layout layout;};

struct Village_Site {
    int x = 0;
    int z = 0;
    int radius = 0;   // радиус территории-пузыря, блоков
};

class Structure_Placement {
public:
    using Height_Fn = std::function<int(int world_x, int world_z)>;
    using Temple_Kind_Fn = std::function<Temple_Kind(int,int)>;
    using Woodland_Fn = std::function<bool(int,int)>;
    using Snow_Refuges_Fn = std::function<bool()>;
    using Hot_Desert_Fn = std::function<bool(int,int)>;

    static constexpr int kCellSize = 320;     // сторона ячейки, блоков
    static constexpr int kInset = 64;         // центр не ближе к краю ячейки
    static constexpr int kRadiusMin = 60;     // радиус территории деревни, блоков
    static constexpr int kRadiusMax = 120;

    Structure_Placement(uint32_t seed, Height_Fn height, const River_Network* rivers, int sea_level, Temple_Kind_Fn theme={}, Woodland_Fn woodland={}, Snow_Refuges_Fn snow_refuges={}, Hot_Desert_Fn hot_desert={});
    ~Structure_Placement();

    Structure_Placement(const Structure_Placement&) = delete;
    Structure_Placement& operator=(const Structure_Placement&) = delete;

    // Деревня, центр которой лежит в ячейке (cx, cz), если она там есть.
    std::optional<Village_Site> village_in_cell(int cell_x, int cell_z) const;
    // Cheap seeded centre/footprint rejection before touching terrain, river caches
    // or settlement layout. square=true matches Village_Plan's conservative AABB.
    std::optional<Village_Site> village_in_window(int cell_x,int cell_z,int lo_x,int lo_z,
                                                 int hi_x,int hi_z,int padding=0,bool square=false) const;

    // Legacy debug probe for the accepted site (not a world block marker).
    bool village_center_at(int world_x, int world_z) const;
    // Immutable settlement layout; computed once per accepted cell, then shared by workers.
    std::shared_ptr<const Village_Plan> village_plan_in_cell(int cell_x, int cell_z) const;
    // Деревня, чья территория (пузырь) содержит колонку; при перекрытии — ближайший центр (F1).
    std::optional<Village_Site> village_territory_at(int world_x, int world_z) const;

    // Подземелье в региональной ячейке. Планы неизменяемы и общие для потоков.
    std::shared_ptr<const Dungeon_Plan> dungeon_plan_in_cell(int cell_x,int cell_z) const;
    std::optional<Rift_Shrine::Site> rift_shrine_in_cell(int cell_x,int cell_z) const;
    std::shared_ptr<const Mine_Plan> mine_plan_in_cell(int cell_x,int cell_z) const;
    std::shared_ptr<const Temple_Plan> temple_plan_in_cell(int cell_x,int cell_z,bool allow_heathwatch=false) const;
    std::shared_ptr<const Temple_Plan> dry_cistern_plan_in_cell(int cell_x,int cell_z) const;
    std::shared_ptr<const Ocean_Plan> ocean_plan_in_cell(int cell_x,int cell_z,bool allow_survey=false,bool allow_salvage=false) const;

    std::shared_ptr<const Fortress_Plan> fortress_plan_in_cell(int cell_x,int cell_z) const;
    std::shared_ptr<const Bastion_Foundry::Plan> cached_bastion_foundry(int cell_x,int cell_z,
        const std::function<std::shared_ptr<const Bastion_Foundry::Plan>()>& find) const;
    std::shared_ptr<const Rift_Pass_Route::Plan> cached_rift_pass(int cell_x,int cell_z,
        const std::function<std::shared_ptr<const Rift_Pass_Route::Plan>()>& find) const;

    // Микрошум для структур, не привязанных к области: value-noise в [0, 1], масштаб в блоках.
    static double micro_noise(uint32_t seed, int world_x, int world_z, int scale);

    void clear_cache() const;

private:
    uint64_t m_id;
    uint32_t m_seed;
    int m_sea_level;
    Height_Fn m_height;
    const River_Network* m_rivers;
    Temple_Kind_Fn m_temple_kind;
    Woodland_Fn m_woodland;
    Snow_Refuges_Fn m_snow_refuges;
    Hot_Desert_Fn m_hot_desert;

    mutable Structure_Plan_Cache<std::optional<Village_Site>, 4096> m_cells;
    mutable Structure_Plan_Cache<std::shared_ptr<const Village_Plan>, 256> m_plans;
    mutable Structure_Plan_Cache<std::shared_ptr<const Dungeon_Plan>, 96> m_dungeons;
    mutable Structure_Plan_Cache<std::shared_ptr<const Mine_Plan>, 48> m_mines;
    mutable Structure_Plan_Cache<std::optional<Rift_Shrine::Site>, 128> m_rift_shrines;
    mutable Structure_Plan_Cache<std::shared_ptr<const Temple_Plan>, 64> m_temples;
    mutable Structure_Plan_Cache<std::shared_ptr<const Temple_Plan>, 96> m_dry_cisterns;
    mutable Structure_Plan_Cache<std::shared_ptr<const Ocean_Plan>, 64> m_oceans;
    mutable Structure_Plan_Cache<std::shared_ptr<const Fortress_Plan>, 48> m_fortresses;
    mutable Structure_Plan_Cache<std::shared_ptr<const Bastion_Foundry::Plan>, 128> m_foundries;
    mutable Structure_Plan_Cache<std::shared_ptr<const Rift_Pass_Route::Plan>, 128> m_rift_passes;
};

#endif // OPTICRAFT_STRUCTURE_PLACEMENT_H
