#include "world/generation/Structure_Placement.h"

#include "world/generation/River_Network.h"
#include "world/generation/Village_Layout.h"
#include "world/structures/Dungeon_Regions.h"
#include "world/structures/Mine_Regions.h"
#include "world/structures/Temple_Regions.h"
#include "world/structures/Dry_Cistern.h"
#include "world/structures/Ocean_Regions.h"
#include "world/structures/Fortress_Regions.h"

#include <algorithm>
#include <atomic>
#include <climits>
#include <cmath>

namespace {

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

std::optional<Village_Site> seeded_village(uint32_t seed,int cell_x,int cell_z) {
    if(unit(hash3(seed,cell_x,cell_z,0xCA11ull))>=kVillageChance)return {};
    constexpr int span=Structure_Placement::kCellSize-2*Structure_Placement::kInset;
    const int64_t x=int64_t(cell_x)*Structure_Placement::kCellSize+Structure_Placement::kInset+
                     static_cast<int>(unit(hash3(seed,cell_x,cell_z,0x7001ull))*span);
    const int64_t z=int64_t(cell_z)*Structure_Placement::kCellSize+Structure_Placement::kInset+
                     static_cast<int>(unit(hash3(seed,cell_x,cell_z,0x7002ull))*span);
    if(x<INT_MIN+256||x>INT_MAX-256||z<INT_MIN+256||z>INT_MAX-256)return {};
    const int radius=Structure_Placement::kRadiusMin+static_cast<int>(unit(hash3(seed,cell_x,cell_z,0x7003ull))*
                     (Structure_Placement::kRadiusMax-Structure_Placement::kRadiusMin));
    return Village_Site{int(x),int(z),radius};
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
                                         const River_Network* rivers, int sea_level, Temple_Kind_Fn theme, Woodland_Fn woodland, Snow_Refuges_Fn snow_refuges, Hot_Desert_Fn hot_desert)
    : m_id(g_next_placement_id.fetch_add(1)), m_seed(seed), m_sea_level(sea_level),
      m_height(std::move(height)), m_rivers(rivers), m_temple_kind(std::move(theme)), m_woodland(std::move(woodland)), m_snow_refuges(std::move(snow_refuges)), m_hot_desert(std::move(hot_desert)) {}

Structure_Placement::~Structure_Placement() = default;

void Structure_Placement::clear_cache() const {
    m_cells.clear();
    m_plans.clear();
    m_dungeons.clear();
    m_mines.clear();
    m_rift_shrines.clear();
    m_temples.clear();
    m_dry_cisterns.clear();
    m_oceans.clear();
    m_fortresses.clear();
    m_foundries.clear();
    m_rift_passes.clear();
    t_last_cell.valid = false;
}

std::shared_ptr<const Bastion_Foundry::Plan> Structure_Placement::cached_bastion_foundry(int cell_x,int cell_z,
        const std::function<std::shared_ptr<const Bastion_Foundry::Plan>()>& find) const {
    const int64_t key=cell_key(cell_x,cell_z);
    if(const auto value=m_foundries.find(key))return *value;
    // Terrain is immutable. Never hold the structures lock while sampling it;
    // concurrent requests see the same plan and publish a single cached value.
    auto result=find();

    return m_foundries.publish(key,std::move(result));
}

std::shared_ptr<const Rift_Pass_Route::Plan> Structure_Placement::cached_rift_pass(int cell_x,int cell_z,
        const std::function<std::shared_ptr<const Rift_Pass_Route::Plan>()>& find) const {
    const int64_t key=cell_key(cell_x,cell_z);
    if(const auto value=m_rift_passes.find(key))return *value;
    auto result=find(); // No locks or chunk requests while sampling immutable terrain.

    return m_rift_passes.publish(key,std::move(result));
}

std::optional<Village_Site> Structure_Placement::village_in_cell(int cell_x, int cell_z) const {
    const int64_t key = cell_key(cell_x, cell_z);
    if (const auto value=m_cells.find(key)) return *value;

    std::optional<Village_Site> result;
    if (const auto site=seeded_village(m_seed,cell_x,cell_z)) {
        const auto [cx,cz,radius]=*site;
        constexpr int kRing[8][2]={{1,0},{-1,0},{0,1},{0,-1},{1,1},{-1,1},{1,-1},{-1,-1}};
        const int centre_h=m_height(cx,cz);
        bool ok=centre_h>m_sea_level+2 && centre_h<200;
        int lo=centre_h,hi=centre_h;
        // Relief can reject a candidate without initiating an expensive
        // hydrology solve. Testing it first preserves the conjunction.
        for(int i=0;ok && i<8;++i){
            const int h=m_height(cx+kRing[i][0]*kRingRadius,cz+kRing[i][1]*kRingRadius);
            lo=std::min(lo,h);hi=std::max(hi,h);ok=hi-lo<=kMaxRelief;
        }
        if(ok && m_rivers){
            for(int i=0;ok && i<8;++i)
                ok=!m_rivers->column_at(cx+kRing[i][0]*kRingRadius,cz+kRing[i][1]*kRingRadius).river;
            if(ok)ok=!m_rivers->column_at(cx,cz).river;
        }
        if(ok)result=site;
    }

    return m_cells.publish(key,result);
}

std::optional<Village_Site> Structure_Placement::village_in_window(int cx,int cz,int lo_x,int lo_z,
                                                                    int hi_x,int hi_z,int padding,bool square) const {
    const auto site=seeded_village(m_seed,cx,cz);
    if(!site)return {};
    const int64_t dx=int64_t(site->x)-std::clamp(site->x,lo_x,hi_x);
    const int64_t dz=int64_t(site->z)-std::clamp(site->z,lo_z,hi_z);
    const int64_t radius=site->radius+padding;
    if(dx < -radius||dx>radius||dz < -radius||dz>radius||(!square && dx*dx+dz*dz>radius*radius))return {};
    return village_in_cell(cx,cz);
}

std::optional<Village_Site> Structure_Placement::village_territory_at(int world_x, int world_z) const {
    const int cx = floordiv(world_x, kCellSize);
    const int cz = floordiv(world_z, kCellSize);
    std::optional<Village_Site> best;
    int64_t best_d2 = 0;
    // Центр пузыря может лежать в соседней ячейке, поэтому смотрим 3x3 ячейки.
    for (int dz = -1; dz <= 1; ++dz)
        for (int dx = -1; dx <= 1; ++dx) {
            const auto site = village_in_window(cx+dx,cz+dz,world_x,world_z,world_x,world_z);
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
    if (const auto value=m_plans.find(key)) return *value;
    const auto site = village_in_cell(cell_x, cell_z);
    if (!site) return nullptr;
    // Compute outside the lock: sampling the height field may be non-trivial.
    auto plan = std::make_shared<const Village_Plan>(make_village_plan(m_seed, *site, m_height));
    // An evicted layout can always be rebuilt from seed + cell.
    return m_plans.publish(key,std::move(plan));
}

std::shared_ptr<const Dungeon_Plan> Structure_Placement::dungeon_plan_in_cell(int cell_x,int cell_z) const {
    const auto key=cell_key(cell_x,cell_z);
    if(const auto value=m_dungeons.find(key))return *value;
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

    return m_dungeons.publish(key,std::move(plan));
}


std::optional<Rift_Shrine::Site> Structure_Placement::rift_shrine_in_cell(int cx,int cz) const {
    const auto key=cell_key(cx,cz);
    if(const auto value=m_rift_shrines.find(key))return *value;
    auto check=[&]()->std::optional<Rift_Shrine::Site>{
        const auto at=Rift_Shrine::centre(m_seed,cx,cz);
        if(!at)return {};
        const auto [x,z]=*at;
        const int y=m_height(x,z);
        if(y<m_sea_level+Rift_Shrine::min_sea_rise||y>180)return {};
        const int lo_x=x+Rift_Shrine::min_x-3,hi_x=x+Rift_Shrine::max_x+3,
                  lo_z=z+Rift_Shrine::min_z-3,hi_z=z+Rift_Shrine::max_z+3;
        // The sealed hall is below the surface; rising terrain behind it
        // does not obstruct anything. Still reject exposed cliffs/overhangs.
        for(int pz=lo_z;pz<=hi_z;pz+=4)for(int px=lo_x;px<=hi_x;px+=4){
            const int delta=m_height(px,pz)-y;
            if(delta<-3||delta>8)return {};
        }
        // Keep a walkable three-wide approach beyond the authored apron.
        // Inside the apron its explicit floor/air writes level the access.
        for(int pz=z+15;pz<=hi_z;++pz)for(int px=x-2;px<=x+2;++px){
            const bool walkable=std::abs(px-x)<=1&&pz>=z+18;
            if(std::abs(m_height(px,pz)-y)>(walkable?1:2))return {};
        }

        const auto intersects=[&](int sx,int sz,int reach){
            return sx+reach>=lo_x&&sx-reach<=hi_x&&sz+reach>=lo_z&&sz-reach<=hi_z;
        };
        // Conservative seeded XZ exclusion avoids warming distant structure plans.
        for(int vz=floordiv(lo_z-kRadiusMax,kCellSize);vz<=floordiv(hi_z+kRadiusMax,kCellSize);++vz)
            for(int vx=floordiv(lo_x-kRadiusMax,kCellSize);vx<=floordiv(hi_x+kRadiusMax,kCellSize);++vx)
                if(const auto v=seeded_village(m_seed,vx,vz);v&&intersects(v->x,v->z,v->radius))return {};
        constexpr int tr=Temple_Regions::half_extent, ts=Temple_Regions::cell_size;
        for(int tz=floordiv(lo_z-tr,ts);tz<=floordiv(hi_z+tr,ts);++tz)
            for(int tx=floordiv(lo_x-tr,ts);tx<=floordiv(hi_x+tr,ts);++tx){
                const auto [sx,sz]=Temple_Regions::centre(m_seed,tx,tz);
                // Legacy/classic/Heathwatch share this candidate position.
                if(intersects(sx,sz,tr))return {};
            }
        constexpr int dr=Dungeon_Regions::half_extent, ds=Dungeon_Regions::cell_size;
        for(int dz=floordiv(lo_z-dr,ds);dz<=floordiv(hi_z+dr,ds);++dz)
            for(int dx=floordiv(lo_x-dr,ds);dx<=floordiv(hi_x+dr,ds);++dx){
                if(Dungeon_Regions::region_hash(m_seed,dx,dz,0xD0D07Eull)%100u>=42u)continue;
                const auto [sx,sz]=Dungeon_Regions::centre(m_seed,dx,dz);
                if(intersects(sx,sz,dr))return {};
            }
        constexpr int mr=Mine_Regions::half_extent, ms=Mine_Regions::cell_size;
        for(int mz=floordiv(lo_z-mr,ms);mz<=floordiv(hi_z+mr,ms);++mz)
            for(int mx=floordiv(lo_x-mr,ms);mx<=floordiv(hi_x+mr,ms);++mx){
                if(!Mine_Regions::candidate(m_seed,mx,mz))continue;
                const auto [sx,sz]=Mine_Regions::centre(m_seed,mx,mz);
                if(intersects(sx,sz,mr))return {};
            }

        constexpr int fr=Fortress_Regions::half_extent, fs=Fortress_Regions::cell_size;
        for(int fz=floordiv(lo_z-fr,fs);fz<=floordiv(hi_z+fr,fs);++fz)
            for(int fx=floordiv(lo_x-fr,fs);fx<=floordiv(hi_x+fr,fs);++fx){
                if(!Fortress_Regions::valid_region(fx,fz)||!Fortress_Regions::candidate(m_seed,fx,fz))continue;
                const auto [sx,sz]=Fortress_Regions::centre(m_seed,fx,fz);
                if(intersects(sx,sz,fr))return {};
            }

        // Check every footprint column and a three-block buffer; no rivers,
        // lakes, waterfalls, or seashore touching the open approach.
        if(m_rivers)for(int pz=lo_z;pz<=hi_z;++pz)for(int px=lo_x;px<=hi_x;++px){
            const auto water=m_rivers->column_at(px,pz);
            if(water.river||water.lake||water.fall!=River_Network::kNoFall)return {};
        }
        return Rift_Shrine::Site{x,y,z};
    };
    auto result=check();

    return m_rift_shrines.publish(key,std::move(result));
}

std::shared_ptr<const Mine_Plan> Structure_Placement::mine_plan_in_cell(int cell_x,int cell_z) const {
    const int64_t key=cell_key(cell_x,cell_z);
    if(const auto value=m_mines.find(key))return *value;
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

    return m_mines.publish(key,std::move(plan));
}

// Surface complexes use the same bounded immutable-layout cache as deep sites.
std::shared_ptr<const Temple_Plan> Structure_Placement::temple_plan_in_cell(int cell_x,int cell_z,bool allow_heathwatch) const {
    using namespace Temple_Regions;
    const int64_t key=cell_key(cell_x,cell_z);
    if(const auto value=m_temples.find(key)){
        const auto& cached=*value;
        if(allow_heathwatch||!cached||cached->layout.kind!=Temple_Kind::Heathwatch)return cached;
        return {};
    }
    std::shared_ptr<const Temple_Plan> plan;
    if(!valid_region(cell_x,cell_z))return {};
    const bool legacy=candidate(m_seed,cell_x,cell_z);
    const bool extra=!legacy&&m_temple_kind&&extra_candidate(m_seed,cell_x,cell_z);
    const bool heathwatch=!legacy&&!extra&&allow_heathwatch&&m_woodland&&heathwatch_candidate(m_seed,cell_x,cell_z);
    if(!legacy&&!extra&&!heathwatch)return {};
    {
        const auto [cx,cz]=centre(m_seed,cell_x,cell_z);
        const auto kind=heathwatch?Temple_Kind::Heathwatch:legacy?Temple_Kind::Legacy:m_temple_kind(cx,cz);
        const int center_height=(heathwatch?m_woodland(cx,cz):(legacy||kind!=Temple_Kind::Legacy))
                                ?m_height(cx,cz):m_sea_level;
        const auto site=heathwatch?heathwatch_site(m_seed,cell_x,cell_z,center_height,m_sea_level)
                                 :Temple_Regions::site(m_seed,cell_x,cell_z,center_height,m_sea_level,!legacy);
        if(site){
            bool valid=true;
            // Buildings should not straddle cliff faces or active river beds.
            if(heathwatch){
                // A terraced footing permits mild slopes without hanging
                // foundations. At least one exterior gate needs a walkable
                // approach on the newly accepted, less even sites.
                const auto delta=[&](int x,int z){return std::abs(m_height(site->x+x,site->z+z)-center_height);};
                bool flat=true;
                for(int phase=0;phase<4&&valid;++phase)
                    for(int z=heathwatch_min_z+phase;z<=heathwatch_max_z&&valid;z+=4)
                        for(int x=heathwatch_min_x;x<=heathwatch_max_x;++x){
                            const int d=delta(x,z);
                            if(d>4){valid=false;break;}
                            flat=flat&&d<=2;
                        }
                if(valid&&!flat){
                    valid=false;
                    for(int d=-1;d<=1;++d)
                        if(delta(24+d,44)<=1||delta(7,32+d)<=1||delta(41,23+d)<=1){
                            valid=true;break;
                        }
                }
            }else{
                int lo=center_height,hi=center_height;
                const int footprint=legacy?16:7;
                for(const auto [dx,dz]:{std::pair{footprint,0},std::pair{-footprint,0},std::pair{0,footprint},std::pair{0,-footprint},
                                       std::pair{footprint,footprint},std::pair{-footprint,footprint},std::pair{footprint,-footprint},std::pair{-footprint,-footprint}}){
                    const int h=m_height(cx+dx,cz+dz);
                    lo=std::min(lo,h);hi=std::max(hi,h);
                    if(m_rivers && m_rivers->column_at(cx+dx,cz+dz).river){valid=false;break;}
                }
                if(hi-lo>(legacy?(site->ruin?7:4):(kind==Temple_Kind::MarshHut?6:3)))valid=false;
                if(valid && m_rivers && m_rivers->column_at(cx,cz).river)valid=false;
            }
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
            if(valid&&heathwatch&&m_rivers){
                for(int z=heathwatch_min_z;z<=heathwatch_max_z&&valid;++z)
                    for(int x=heathwatch_min_x;x<=heathwatch_max_x;++x){
                        const auto water=m_rivers->column_at(site->x+x,site->z+z);
                        if(water.river||water.lake){valid=false;break;}
                    }
            }
            if(valid){
                auto made=std::make_shared<Temple_Plan>();
                made->x=site->x;made->y=site->y;made->z=site->z;
                bool refuge = kind==Temple_Kind::SnowShelter && m_snow_refuges && m_snow_refuges() &&
                              site->y>=m_sea_level-2 && Snow_Refuge::selected(site->layout_seed);
                if(refuge&&m_rivers){
                    for(int z=Snow_Refuge::min_z;z<=Snow_Refuge::max_z&&refuge;++z)
                        for(int x=Snow_Refuge::min_x;x<=Snow_Refuge::max_x;++x){
                            const auto water=m_rivers->column_at(site->x+x,site->z+z);
                            if(water.river||water.lake){refuge=false;break;}
                        }
                }
                made->layout=make_temple_layout(site->layout_seed,site->ruin,kind,refuge);
                plan=std::move(made);
            }
        }
    }

    return m_temples.publish(key,std::move(plan));
}


// Same origin convention and tile writer as a temple, separate cache so
// negative legacy/woodland probes cannot mask an opted-in desert site.
std::shared_ptr<const Temple_Plan> Structure_Placement::dry_cistern_plan_in_cell(int cx,int cz) const {
    using namespace Dry_Cistern;
    if(!m_hot_desert||!Temple_Regions::valid_region(cx,cz)||
       !Temple_Regions::dry_cistern_candidate(m_seed,cx,cz))return {};
    const auto key=cell_key(cx,cz);
    if(const auto value=m_dry_cisterns.find(key))return *value;
    auto check=[&]()->std::shared_ptr<const Temple_Plan>{
        const auto [x,z]=Temple_Regions::centre(m_seed,cx,cz);
        if(!m_hot_desert(x,z))return {};
        const int h=m_height(x,z);
        if(h<=m_sea_level+6 || h>221)return {};
        const int ox=x-center,oz=z-center;
        // One open approach. Reject a floating or buried outside lip rather
        // than cutting a route beyond the explicit overlay.
        for(int dx=entry_min_x;dx<=entry_max_x;++dx)
            for(int dz=entrance.z;dz<=entrance.z+1;++dz)
                if(std::abs(m_height(ox+dx,oz+dz)-h)>1)return {};
        for(const int dz:{min_z,max_z})for(const int dx:{min_x,max_x})
            if(std::abs(m_height(ox+dx,oz+dz)-h)>3)return {};
        constexpr int guard=kRadiusMax+Temple_Regions::half_extent+12;
        for(int vz=floordiv(z-guard,kCellSize);vz<=floordiv(z+guard,kCellSize);++vz)
            for(int vx=floordiv(x-guard,kCellSize);vx<=floordiv(x+guard,kCellSize);++vx){
                const auto village=village_in_cell(vx,vz);
                if(!village)continue;
                const int sep=village->radius+12;
                if(village->x+sep>=ox+min_x&&village->x-sep<=ox+max_x&&
                   village->z+sep>=oz+min_z&&village->z-sep<=oz+max_z+1)return {};
            }
        // Avoid later fortress overlays and any unusually shallow nearby
        // dungeon/mineshaft. This is only a cheap seeded guard, not new
        // terrain work or a change to any earlier structure's placement.
        const int lx=ox+min_x-1,hx=ox+max_x+1,lz=oz+min_z-1,hz=oz+max_z+1;
        const auto overlaps=[&](int grid,int extent,auto candidate,auto get_centre){
            for(int rz=floordiv(lz-extent,grid);rz<=floordiv(hz+extent,grid);++rz)
                for(int rx=floordiv(lx-extent,grid);rx<=floordiv(hx+extent,grid);++rx){
                    if(!candidate(rx,rz))continue;
                    const auto [sx,sz]=get_centre(m_seed,rx,rz);
                    if(sx+extent>=lx&&sx-extent<=hx&&sz+extent>=lz&&sz-extent<=hz)return true;
                }
            return false;
        };
        if(overlaps(Fortress_Regions::cell_size,Fortress_Regions::half_extent,[&](int rx,int rz){
                return Fortress_Regions::valid_region(rx,rz)&&Fortress_Regions::candidate(m_seed,rx,rz);
            },Fortress_Regions::centre) ||
           overlaps(Mine_Regions::cell_size,Mine_Regions::half_extent,[&](int rx,int rz){
                return Mine_Regions::valid_region(rx,rz)&&Mine_Regions::candidate(m_seed,rx,rz);
            },Mine_Regions::centre) ||
           overlaps(Dungeon_Regions::cell_size,Dungeon_Regions::half_extent,[&](int rx,int rz){
                return Dungeon_Regions::region_hash(m_seed,rx,rz,0xD0D07Eull)%100u<42u;
            },Dungeon_Regions::centre))return {};
        // Scan the compact footprint and one-block perimeter only after
        // cheaper tests, and cache misses as well as accepted sites.
        for(int dz=min_z-1;dz<=max_z+1;++dz)for(int dx=min_x-1;dx<=max_x+1;++dx){
            if(dx>=min_x&&dx<=max_x&&dz>=min_z&&dz<=max_z&&
               std::abs(m_height(ox+dx,oz+dz)-h)>3)return {};
            if(m_rivers){
                const auto c=m_rivers->column_at(ox+dx,oz+dz);
                if(c.river||c.lake||c.fall!=River_Network::kNoFall)return {};
            }
        }
        auto made=std::make_shared<Temple_Plan>();
        made->x=ox;made->y=h-ground_y;made->z=oz;
        const auto seed=uint32_t(Temple_Regions::hash(m_seed,cx,cz,0x4349535445524e01ull));
        made->layout=make_temple_layout(seed,false,Temple_Kind::DryCistern);
        return made;
    };
    auto plan=check();

    return m_dry_cisterns.publish(key,std::move(plan));
}

// Deep-water complexes. Expensive height and river checks happen only for
// candidate hash cells, and the immutable layout is shared by chunk workers.
std::shared_ptr<const Ocean_Plan> Structure_Placement::ocean_plan_in_cell(int cell_x,int cell_z,bool allow_survey,bool allow_salvage) const {
    if(!Ocean_Regions::valid_region(cell_x,cell_z))return {};
    const bool survey=Ocean_Regions::survey_candidate(m_seed,cell_x,cell_z);
    if(survey&&!allow_survey)return {};
    // Valid cells are bounded by multiplication with cell_size. Doubling
    // this limited coordinate is safe and separates the two immutable layouts.
    const int64_t key=cell_key(cell_x*2+int(allow_salvage&&!survey),cell_z);
    if(const auto value=m_oceans.find(key))return *value;
    std::shared_ptr<const Ocean_Plan> plan;
    if(Ocean_Regions::valid_region(cell_x,cell_z)&&(survey||Ocean_Regions::candidate(m_seed,cell_x,cell_z))){
        const auto [cx,cz]=Ocean_Regions::centre(m_seed,cell_x,cell_z);
        const int seabed=m_height(cx,cz);
        if(const auto site=Ocean_Regions::site(m_seed,cell_x,cell_z,seabed,m_sea_level,survey)){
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
                bool salvage=!survey&&allow_salvage&&!site->ruin&&Ocean_Regions::salvage_depth(seabed,m_sea_level,lo,hi);
                if(salvage)for(int dx:{-12,0,12}){
                    const int nz=cz-12;
                    // The new north passages stay within the site's existing
                    // sampling envelope. Shelves and river cuts revert only
                    // the extra rooms; the old plan and marker still exist.
                    if(std::abs(m_height(cx+dx,nz)-seabed)>3||
                       (m_rivers&&m_rivers->column_at(cx+dx,nz).river)){salvage=false;break;}
                }
                made->layout=survey?make_ocean_survey(site->layout_seed):make_ocean_layout(site->layout_seed,site->ruin,salvage);
                plan=std::move(made);
            }
        }
    }

    return m_oceans.publish(key,std::move(plan));
}

std::shared_ptr<const Fortress_Plan> Structure_Placement::fortress_plan_in_cell(int cell_x,int cell_z) const {
 const int64_t key=cell_key(cell_x,cell_z);
 {if(const auto value=m_fortresses.find(key))return *value;}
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

 return m_fortresses.publish(key,std::move(plan));
}
