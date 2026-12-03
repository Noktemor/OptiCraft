#include "world/generation/Structure_Placement.h"

#include "world/generation/River_Network.h"
#include "world/generation/Village_Layout.h"
#include "world/structures/Dungeon_Regions.h"
#include "world/structures/Mine_Regions.h"
#include "world/structures/Temple_Regions.h"
#include "world/structures/Ocean_Regions.h"
#include "world/structures/Fortress_Regions.h"

#include <algorithm>
#include <atomic>
#include <climits>
#include <cmath>

namespace {

constexpr size_t kMaxCachedCells = 4096;
constexpr int kRingRadius = 10;      // проверка ровности: центр и 8 точек на радиусе
constexpr int kMaxRelief = 3;        // максимальный перепад высот в проверке, блоков
constexpr double kVillageChance = 0.6;   // шанс, что в ячейке есть деревня

std::atomic<uint64_t> g_next_placement_id{1};

uint64_t splitmix(uint64_t v) {
    v += 0x9E3779B97F4A7C15ULL;
    v = (v ^ (v >> 30)) * 0xBF58476D1CE4E5B9ULL;
    v = (v ^ (v >> 27)) * 0x94D049BB133111EBULL;
    return v ^ (v >> 31);
}

int floordiv(int a, int b) {
    return a >= 0 ? a / b : -static_cast<int>((-static_cast<int64_t>(a) + b - 1) / b);
}

// Равномерное число в [0, 1) из хэша.
double unit(uint64_t h) {
    return static_cast<double>(h >> 11) * (1.0 / 9007199254740992.0);
}

uint64_t hash3(uint32_t seed, int a, int b, uint64_t salt) {
    uint64_t h = splitmix(seed ^ salt);
    h = splitmix(h ^ static_cast<uint64_t>(static_cast<uint32_t>(a)));
    h = splitmix(h ^ static_cast<uint64_t>(static_cast<uint32_t>(b)) << 1);
    return h;
}

inline int64_t cell_key(int cx, int cz) {
    return static_cast<int64_t>((static_cast<uint64_t>(static_cast<uint32_t>(cx)) << 32) | static_cast<uint32_t>(cz));
}

struct Last_Cell {
    uint64_t owner = 0;
    int64_t key = 0;
    std::optional<Village_Site> site;
    bool valid = false;
};
thread_local Last_Cell t_last_cell;

} // namespace

Structure_Placement::Structure_Placement(uint32_t seed, Height_Fn height,
                                         const River_Network* rivers, int sea_level)
    : m_id(g_next_placement_id.fetch_add(1)), m_seed(seed), m_sea_level(sea_level),
      m_height(std::move(height)), m_rivers(rivers) {}

Structure_Placement::~Structure_Placement() = default;

void Structure_Placement::clear_cache() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_cells.clear();
    m_plans.clear();
    m_dungeons.clear();
    m_mines.clear();
    m_temples.clear();
    m_oceans.clear();
    m_fortresses.clear();
    t_last_cell.valid = false;
}

std::optional<Village_Site> Structure_Placement::village_in_cell(int cell_x, int cell_z) const {
    const int64_t key = cell_key(cell_x, cell_z);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_cells.find(key);
        if (it != m_cells.end()) return it->second;
    }

    std::optional<Village_Site> result;
    if (unit(hash3(m_seed, cell_x, cell_z, 0xCA11ull)) < kVillageChance) {
        const int span = kCellSize - 2 * kInset;
        const int cx = cell_x * kCellSize + kInset + static_cast<int>(unit(hash3(m_seed, cell_x, cell_z, 0x7001ull)) * span);
        const int cz = cell_z * kCellSize + kInset + static_cast<int>(unit(hash3(m_seed, cell_x, cell_z, 0x7002ull)) * span);
        const int radius = kRadiusMin + static_cast<int>(unit(hash3(m_seed, cell_x, cell_z, 0x7003ull)) * (kRadiusMax - kRadiusMin));

        // Проверка места: суша, ровно, без реки.
        bool ok = true;
        const int centre_h = m_height(cx, cz);
        if (centre_h <= m_sea_level + 2 || centre_h >= 200) ok = false;
        int lo = centre_h, hi = centre_h;
        static constexpr int kRing[8][2] = {{1,0},{-1,0},{0,1},{0,-1},{1,1},{-1,1},{1,-1},{-1,-1}};
        for (int i = 0; ok && i < 8; ++i) {
            const int x = cx + kRing[i][0] * kRingRadius;
            const int z = cz + kRing[i][1] * kRingRadius;
            const int h = m_height(x, z);
            lo = std::min(lo, h);
            hi = std::max(hi, h);
            if (m_rivers && m_rivers->column_at(x, z).river) ok = false;
        }
        if (ok && hi - lo > kMaxRelief) ok = false;
        if (ok && m_rivers && m_rivers->column_at(cx, cz).river) ok = false;

        if (ok) result = Village_Site{cx, cz, radius};
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_cells.size() >= kMaxCachedCells) m_cells.clear();
    m_cells.emplace(key, result);
    return result;
}

std::optional<Village_Site> Structure_Placement::village_territory_at(int world_x, int world_z) const {
    const int cx = floordiv(world_x, kCellSize);
    const int cz = floordiv(world_z, kCellSize);
    std::optional<Village_Site> best;
    int64_t best_d2 = 0;
    // Центр пузыря может лежать в соседней ячейке, поэтому смотрим 3x3 ячейки.
    for (int dz = -1; dz <= 1; ++dz)
        for (int dx = -1; dx <= 1; ++dx) {
            const auto site = village_in_cell(cx + dx, cz + dz);
            if (!site) continue;
            const int64_t ex = site->x - world_x, ez = site->z - world_z;
            const int64_t d2 = ex * ex + ez * ez;
            if (d2 > static_cast<int64_t>(site->radius) * site->radius) continue;
            if (!best || d2 < best_d2) {
                best = site;
                best_d2 = d2;
            }
        }
    return best;
}

double Structure_Placement::micro_noise(uint32_t seed, int world_x, int world_z, int scale) {
    const int gx = floordiv(world_x, scale), gz = floordiv(world_z, scale);
    const double fx = static_cast<double>(world_x - gx * scale) / scale;
    const double fz = static_cast<double>(world_z - gz * scale) / scale;
    const double sx = fx * fx * (3 - 2 * fx);
    const double sz = fz * fz * (3 - 2 * fz);
    auto lattice = [&](int i, int j) { return unit(hash3(seed, i, j, 0x51A7ull)); };
    const double top = lattice(gx, gz) * (1 - sx) + lattice(gx + 1, gz) * sx;
    const double bot = lattice(gx, gz + 1) * (1 - sx) + lattice(gx + 1, gz + 1) * sx;
    return top * (1 - sz) + bot * sz;
}

bool Structure_Placement::village_center_at(int world_x, int world_z) const {
    const int cx = floordiv(world_x, kCellSize);
    const int cz = floordiv(world_z, kCellSize);
    const int64_t key = cell_key(cx, cz);
    if (!t_last_cell.valid || t_last_cell.owner != m_id || t_last_cell.key != key) {
        t_last_cell.owner = m_id;
        t_last_cell.key = key;
        t_last_cell.site = village_in_cell(cx, cz);
        t_last_cell.valid = true;
    }
    const auto& site = t_last_cell.site;
    return site && site->x == world_x && site->z == world_z;
}

std::shared_ptr<const Village_Plan> Structure_Placement::village_plan_in_cell(int cell_x, int cell_z) const {
    const int64_t key = cell_key(cell_x, cell_z);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        const auto it = m_plans.find(key);
        if (it != m_plans.end()) return it->second;
    }
    const auto site = village_in_cell(cell_x, cell_z);
    if (!site) return nullptr;
    // Compute outside the lock: sampling the height field may be non-trivial.
    auto plan = std::make_shared<const Village_Plan>(make_village_plan(m_seed, *site, m_height));
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        // Bounded cache. An evicted layout can always be rebuilt from seed + cell.
        if (m_plans.size() >= 256) m_plans.clear();
        auto [it, inserted] = m_plans.emplace(key, plan);
        return it->second;
    }
}

std::shared_ptr<const Dungeon_Plan> Structure_Placement::dungeon_plan_in_cell(int cell_x,int cell_z) const {
    const auto key=cell_key(cell_x,cell_z);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if(const auto it=m_dungeons.find(key);it!=m_dungeons.end())return it->second;
    }
    std::shared_ptr<const Dungeon_Plan> plan;
    // Хэш сначала отсекает 58% ячеек; тяжёлый вызов height() не нужен там, где нет подземелья.
    if(int64_t(cell_x)*Dungeon_Regions::cell_size>int64_t(INT32_MIN)+512 &&
       int64_t(cell_z)*Dungeon_Regions::cell_size>int64_t(INT32_MIN)+512 &&
       int64_t(cell_x)*Dungeon_Regions::cell_size<int64_t(INT32_MAX)-512 &&
       int64_t(cell_z)*Dungeon_Regions::cell_size<int64_t(INT32_MAX)-512 &&
       Dungeon_Regions::region_hash(m_seed,cell_x,cell_z,0xD0D07Eull)%100u<42u){
        const auto [x,z]=Dungeon_Regions::centre(m_seed,cell_x,cell_z);
        const int surface=m_height(x,z);
        if(const auto site=Dungeon_Regions::site(m_seed,cell_x,cell_z,surface,m_sea_level)){
            auto mutable_plan=std::make_shared<Dungeon_Plan>();
            mutable_plan->x=site->x;mutable_plan->y=site->y;mutable_plan->z=site->z;
            mutable_plan->layout=make_dungeon_layout(site->layout_seed);
            plan=std::move(mutable_plan);
        }
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    if(m_dungeons.size()>=96)m_dungeons.clear();
    return m_dungeons.emplace(key,std::move(plan)).first->second;
}


std::shared_ptr<const Mine_Plan> Structure_Placement::mine_plan_in_cell(int cell_x,int cell_z) const {
    const int64_t key=cell_key(cell_x,cell_z);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if(const auto it=m_mines.find(key);it!=m_mines.end())return it->second;
    }
    std::shared_ptr<const Mine_Plan> plan;
    // Fast rejection before the costly height query / layout allocation.
    if(Mine_Regions::valid_region(cell_x,cell_z)&&Mine_Regions::candidate(m_seed,cell_x,cell_z)){
        const auto [x,z]=Mine_Regions::centre(m_seed,cell_x,cell_z);
        const int surface=m_height(x,z);
        if(const auto site=Mine_Regions::site(m_seed,cell_x,cell_z,surface,m_sea_level)){
            auto made=std::make_shared<Mine_Plan>();
            made->x=site->x;made->y=site->y;made->z=site->z;
            made->layout=make_mine_layout(site->layout_seed);
            plan=std::move(made);
        }
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    if(m_mines.size()>=48)m_mines.clear();
    return m_mines.emplace(key,std::move(plan)).first->second;
}

// Surface complexes use the same bounded immutable-layout cache as deep sites.
std::shared_ptr<const Temple_Plan> Structure_Placement::temple_plan_in_cell(int cell_x,int cell_z) const {
    const int64_t key=cell_key(cell_x,cell_z);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if(const auto it=m_temples.find(key);it!=m_temples.end())return it->second;
    }
    std::shared_ptr<const Temple_Plan> plan;
    if(Temple_Regions::valid_region(cell_x,cell_z)&&Temple_Regions::candidate(m_seed,cell_x,cell_z)){
        const auto [cx,cz]=Temple_Regions::centre(m_seed,cell_x,cell_z);
        const int center_height=m_height(cx,cz);
        if(const auto site=Temple_Regions::site(m_seed,cell_x,cell_z,center_height,m_sea_level)){
            bool valid=true;
            // Buildings should not straddle cliff faces or active river beds.
            int lo=center_height,hi=center_height;
            for(const auto [dx,dz]:{std::pair{16,0},std::pair{-16,0},std::pair{0,16},std::pair{0,-16},
                                   std::pair{16,16},std::pair{-16,16},std::pair{16,-16},std::pair{-16,-16}}){
                const int h=m_height(cx+dx,cz+dz);
                lo=std::min(lo,h);hi=std::max(hi,h);
                if(m_rivers && m_rivers->column_at(cx+dx,cz+dz).river){valid=false;break;}
            }
            if(hi-lo>(site->ruin?7:4))valid=false;
            if(valid && m_rivers && m_rivers->column_at(cx,cz).river)valid=false;
            // Exclude entire village footprints plus a small pedestrian buffer.
            if(valid){
                constexpr int guard=Structure_Placement::kRadiusMax+Temple_Regions::half_extent+12;
                for(int z=floordiv(cz-guard,kCellSize);z<=floordiv(cz+guard,kCellSize)&&valid;++z)
                    for(int x=floordiv(cx-guard,kCellSize);x<=floordiv(cx+guard,kCellSize);++x){
                        const auto village=village_in_cell(x,z);
                        if(!village)continue;
                        const int64_t dx=int64_t(cx)-village->x,dz=int64_t(cz)-village->z;
                        const int64_t sep=village->radius+Temple_Regions::half_extent+12;
                        if(dx*dx+dz*dz<sep*sep){valid=false;break;}
                    }
            }
            if(valid){
                auto made=std::make_shared<Temple_Plan>();
                made->x=site->x;made->y=site->y;made->z=site->z;
                made->layout=make_temple_layout(site->layout_seed,site->ruin);
                plan=std::move(made);
            }
        }
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    if(m_temples.size()>=64)m_temples.clear();
    return m_temples.emplace(key,std::move(plan)).first->second;
}


// Deep-water complexes. Expensive height and river checks happen only for
// candidate hash cells, and the immutable layout is shared by chunk workers.
std::shared_ptr<const Ocean_Plan> Structure_Placement::ocean_plan_in_cell(int cell_x,int cell_z) const {
    const int64_t key=cell_key(cell_x,cell_z);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if(const auto it=m_oceans.find(key);it!=m_oceans.end())return it->second;
    }
    std::shared_ptr<const Ocean_Plan> plan;
    if(Ocean_Regions::valid_region(cell_x,cell_z)&&Ocean_Regions::candidate(m_seed,cell_x,cell_z)){
        const auto [cx,cz]=Ocean_Regions::centre(m_seed,cell_x,cell_z);
        const int seabed=m_height(cx,cz);
        if(const auto site=Ocean_Regions::site(m_seed,cell_x,cell_z,seabed,m_sea_level)){
            bool valid=true;
            int lo=seabed,hi=seabed;
            for(const auto [dx,dz]:{std::pair{18,0},std::pair{-18,0},std::pair{0,18},std::pair{0,-18},
                                   std::pair{18,18},std::pair{-18,18},std::pair{18,-18},std::pair{-18,-18}}){
                const int h=m_height(cx+dx,cz+dz);
                lo=std::min(lo,h);hi=std::max(hi,h);
                if(h>m_sea_level-18 || h<m_sea_level-53){valid=false;break;}
                if(m_rivers && m_rivers->column_at(cx+dx,cz+dz).river){valid=false;break;}
            }
            if(hi-lo>5)valid=false;
            if(valid && m_rivers && m_rivers->column_at(cx,cz).river)valid=false;
            // Ocean candidates are separated from village territory, including
            // rare inland lakes that pass the simple height-only site check.
            if(valid){
                constexpr int guard=Structure_Placement::kRadiusMax+Ocean_Regions::half_extent+16;
                for(int z=floordiv(cz-guard,kCellSize);z<=floordiv(cz+guard,kCellSize)&&valid;++z)
                    for(int x=floordiv(cx-guard,kCellSize);x<=floordiv(cx+guard,kCellSize);++x){
                        const auto village=village_in_cell(x,z);
                        if(!village)continue;
                        const int64_t dx=int64_t(cx)-village->x,dz=int64_t(cz)-village->z;
                        const int64_t sep=village->radius+Ocean_Regions::half_extent+16;
                        if(dx*dx+dz*dz<sep*sep){valid=false;break;}
                    }
            }
            if(valid){
                auto made=std::make_shared<Ocean_Plan>();
                made->x=site->x;made->y=site->y;made->z=site->z;
                made->layout=make_ocean_layout(site->layout_seed,site->ruin);
                plan=std::move(made);
            }
        }
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    if(m_oceans.size()>=64)m_oceans.clear();
    return m_oceans.emplace(key,std::move(plan)).first->second;
}

std::shared_ptr<const Fortress_Plan> Structure_Placement::fortress_plan_in_cell(int cell_x,int cell_z) const {
 const int64_t key=cell_key(cell_x,cell_z);
 {std::lock_guard<std::mutex> lock(m_mutex);if(auto it=m_fortresses.find(key);it!=m_fortresses.end())return it->second;}
 std::shared_ptr<const Fortress_Plan> plan;
 if(Fortress_Regions::valid_region(cell_x,cell_z)&&Fortress_Regions::candidate(m_seed,cell_x,cell_z)){
  const auto [cx,cz]=Fortress_Regions::centre(m_seed,cell_x,cell_z);
  const int ground=m_height(cx,cz);
  if(auto site=Fortress_Regions::site(m_seed,cell_x,cell_z,ground,m_sea_level)){
   bool valid=true;int lo=ground,hi=ground;
   for(const auto [dx,dz]:{std::pair{25,0},std::pair{-25,0},std::pair{0,25},std::pair{0,-25},std::pair{25,25},std::pair{-25,25},std::pair{25,-25},std::pair{-25,-25}}){
    const int h=m_height(cx+dx,cz+dz);lo=std::min(lo,h);hi=std::max(hi,h);
    if(h<m_sea_level+5 || (m_rivers&&m_rivers->column_at(cx+dx,cz+dz).river)){valid=false;break;}
   }
   if(hi-lo>6 || (m_rivers&&m_rivers->column_at(cx,cz).river))valid=false;
   if(valid){
    constexpr int guard=Structure_Placement::kRadiusMax+Fortress_Regions::half_extent+20;
    for(int z=floordiv(cz-guard,kCellSize);z<=floordiv(cz+guard,kCellSize)&&valid;++z)
     for(int x=floordiv(cx-guard,kCellSize);x<=floordiv(cx+guard,kCellSize);++x){
      const auto village=village_in_cell(x,z);if(!village)continue;
      const int64_t dx=int64_t(cx)-village->x,dz=int64_t(cz)-village->z;
      const int64_t sep=village->radius+Fortress_Regions::half_extent+20;
      if(dx*dx+dz*dz<sep*sep){valid=false;break;}
     }
   }
   if(valid){auto made=std::make_shared<Fortress_Plan>();made->x=site->x;made->y=site->y;made->z=site->z;made->layout=make_fortress_layout(site->layout_seed,site->ruined);plan=std::move(made);}
  }
 }
 std::lock_guard<std::mutex> lock(m_mutex);
 if(m_fortresses.size()>=48)m_fortresses.clear();
 return m_fortresses.emplace(key,std::move(plan)).first->second;
}
