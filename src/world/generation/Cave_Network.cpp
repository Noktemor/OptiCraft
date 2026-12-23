#include "world/generation/Cave_Stamps_FP32.h"
#include "world/generation/Addressable_Caves.h"
#include "world/generation/Climate_FP32.h"
#include "world/generation/Gpu_Noise_Export.h"
#include "world/generation/Cave_Network.h"
#include "utils/profiling/Mesh_Trace.h"

#include "OpenSimplex2S.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <utility>
#include <vector>

namespace {

// ---- Регионы и сетка ----------------------------------------------------------------------
constexpr int kRegion = 256;          // сторона региона, колонок
constexpr int kMargin = 320;          // запас спавна червей: больше максимального охвата червя
constexpr int kCell = 64;             // сторона ячейки спавна червей
constexpr int kCacheRegions = 24;
constexpr int kGpuStampCacheRegions = 8;     // сколько регионов держим в памяти
constexpr int kFp32Tile=32;
constexpr size_t kFp32CachedTiles=384;
constexpr int64_t xy_key(int x,int z) {
    return std::bit_cast<int64_t>((uint64_t(uint32_t(x))<<32)|uint32_t(z));
}


constexpr int kNetNY = Cave_Network::kNetworkMaxY - Cave_Network::kNetworkMinY + 1;
constexpr int kSealedNY = Cave_Network::kSealedMaxY - Cave_Network::kSealedMinY + 1;

// ---- Черви --------------------------------------------------------------------------------
constexpr int kRoof = 5;              // крыша над обычным ходом
constexpr int kShaftLen = 14;         // первые шаги шахты могут срезать верхний блок
constexpr double kEntranceChance = 0.9;   // доля червей, начинающих шахтой у поверхности
constexpr double kWormsBase = 1.0;
constexpr double kWormsExtra = 1.0;
constexpr double kChamberChance = 0.015;  // зал на шаг после 20 шагов
constexpr double kBranchChance = 0.008;   // ответвление на шаг

// ---- Закрытые пещеры ----------------------------------------------------------------------
// Мелкие закрытые камеры размещаются в ячейках 144x144.
// Дополнительная редкая сетка 384x384 создаёт большие неоднородные пещеры.
constexpr int kSealedCell = 144;
constexpr int kSealedMargin = 64;

uint64_t splitmix(uint64_t v) {
    v += 0x9E3779B97F4A7C15ULL;
    v = (v ^ (v >> 30)) * 0xBF58476D1CE4E5B9ULL;
    v = (v ^ (v >> 27)) * 0x94D049BB133111EBULL;
    return v ^ (v >> 31);
}

int floordiv(int a, int b) {
    return a / b - (a<0 && a%b!=0);
}

struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed) {}
    uint64_t next() { return s = splitmix(s); }
    double uni() { return static_cast<double>(next() >> 11) * (1.0 / 9007199254740992.0); }
    double range(double a, double b) { return a + (b - a) * uni(); }
};

inline size_t net_index(int lx, int y, int lz) {
    return (static_cast<size_t>(y - Cave_Network::kNetworkMinY) * kRegion + lz) * kRegion + lx;
}
inline size_t sealed_index(int lx, int y, int lz) {
    return (static_cast<size_t>(y - Cave_Network::kSealedMinY) * kRegion + lz) * kRegion + lx;
}
inline void set_bit(std::vector<uint64_t>& v, size_t i) { v[i >> 6] |= (1ull << (i & 63)); }
inline bool get_bit(const std::vector<uint64_t>& v, size_t i) { return (v[i >> 6] >> (i & 63)) & 1ull; }

std::atomic<uint64_t> g_next_id{1};

bool v9_point_queries() {
    static const bool on=[]{
        const char* value=std::getenv("OPTICRAFT_WORLDGEN_V9_POINT_CAVES");
        return !value||value[0]!='0';
    }();
    return on;
}
struct Last_Addressed_Column {
    uint64_t owner=0;
    int x=0,z=0;
    std::array<Cave_Kind,Cave_Network::kNetworkMaxY-Cave_Network::kSealedMinY+1> kinds{};
};
thread_local Last_Addressed_Column t_addressed_column;

bool horizontal_bounds(const Gpu_Cave_Dispatch::Stamp& st,int x,int z,float margin){
    return x>=int(std::floor(st.x-margin)) && x<=int(std::ceil(st.x+margin)) &&
           z>=int(std::floor(st.z-margin)) && z<=int(std::ceil(st.z+margin));
}

}  // namespace

// Регион хранит только биты. Поля совпадают по индексу: net/water — сеть, sealed/flood — закрытые.
struct Cave_Network::Region {
    int rx = 0, rz = 0;
    int x0 = 0, z0 = 0;                     // мировой угол региона
    std::vector<uint64_t> net;              // воздух сети
    std::vector<uint64_t> water;            // вода сети (воздух, касающийся воды)
    std::vector<uint64_t> sealed;           // закрытая пещера
    std::vector<uint64_t> flood;            // закрытая пещера, затопленная
    size_t cache_payload_bytes()const noexcept {
        return sizeof(*this)+(net.capacity()+water.capacity()+sealed.capacity()+flood.capacity())*sizeof(uint64_t);
    }
};

struct Cave_Network::Fp32_Bins {
    std::array<std::vector<Gpu_Cave_Dispatch::Stamp>,64> tiles;
    size_t cache_payload_bytes()const noexcept {
        size_t bytes=sizeof(*this);
        for(const auto& v:tiles)bytes+=v.capacity()*sizeof(Gpu_Cave_Dispatch::Stamp);
        return bytes;
    }
};

struct Cave_Network::Fp32_Halo {
    int bx=0,bz=0;
    std::array<std::vector<Gpu_Cave_Dispatch::Stamp>,4> tiles;
    size_t cache_payload_bytes()const noexcept {
        size_t bytes=sizeof(*this);
        for(const auto& v:tiles)bytes+=v.capacity()*sizeof(Gpu_Cave_Dispatch::Stamp);
        return bytes;
    }
};

struct Cave_Network::Fp32_Tile {
    // Both contracts have disjoint Y ranges, so only two planes are needed:
    // one says there is a cavity, the other says that it contains water.
    std::vector<Material_Row> rows;
    size_t cache_payload_bytes()const noexcept {return sizeof(*this)+rows.capacity()*sizeof(Material_Row);}
    Cave_Kind get(int lx,int y,int lz) const {
        if(rows.empty()||y<kSealedMinY||y>kNetworkMaxY)return Cave_Kind::None;
        const auto r=rows[size_t(y-kSealedMinY)*kFp32Tile+lz];
        const uint32_t bit=uint32_t(1)<<unsigned(lx);
        if(!(r.carved&bit))return Cave_Kind::None;
        return y>=kNetworkMinY ? ((r.wet&bit)?Cave_Kind::Water:Cave_Kind::Air)
                               : ((r.wet&bit)?Cave_Kind::Sealed_Flooded:Cave_Kind::Sealed_Dry);
    }
};
namespace {

// Строитель региона. Все координаты, которые видит червь, мировые; в регион пишутся только
// вокселы внутри его границ. Высоты кэшируются по области региона с запасом.
class Builder {
public:
    Builder(const Cave_Network::Height_Fn& height, uint32_t seed,
            OpenSimplexEnv* env, OpenSimplexGradients* grad,
            Cave_Network::Region& region, int sea_level,
            Gpu_Cave_Dispatch::RegionStamps* packet = nullptr)
        : m_height(height), m_seed(seed), m_env(env), m_grad(grad),
          m_region(region), m_sea(sea_level), m_packet(packet)
    {
        m_ax = region.x0 - kMargin;
        m_az = region.z0 - kMargin;
        m_area = kRegion + 2 * kMargin;
        m_hval.assign(static_cast<size_t>(m_area) * m_area, 0);
        m_hset.assign(static_cast<size_t>(m_area) * m_area, 0);
    }

    void build() {
        const size_t net_bits = static_cast<size_t>(kRegion) * kRegion * kNetNY;
        const size_t sealed_bits = static_cast<size_t>(kRegion) * kRegion * kSealedNY;
        if (!m_packet) {
            m_region.net.assign((net_bits + 63) / 64, 0);
            m_region.water.assign((net_bits + 63) / 64, 0);
            m_region.sealed.assign((sealed_bits + 63) / 64, 0);
            m_region.flood.assign((sealed_bits + 63) / 64, 0);
        }
        std::vector<Worm> queue;
        spawn_worms(queue);
        for (size_t i = 0; i < queue.size(); ++i) {
            Worm w = queue[i];
            run_worm(w, queue);
        }
        spawn_sealed();
        spawn_giants();
        if (!m_packet) mark_water();
    }

private:
    struct Worm {
        double x = 0, y = 0, z = 0;
        double yaw = 0, pitch = 0;
        double r = 2.0;
        int life = 100;
        int budget = 3;
        bool shaft = false;
        uint64_t seed = 1;
    };

    double n3(double x, double y, double z) const {
        return noise3_XZBeforeY(m_env, m_grad, x, y, z);
    }

    // Высота с кэшем по области региона. Вне области (редкий путь) — прямой вызов.
    int height(int wx, int wz) {
        const int lx = wx - m_ax, lz = wz - m_az;
        if (lx < 0 || lz < 0 || lx >= m_area || lz >= m_area) return m_height(wx, wz);
        const size_t i = static_cast<size_t>(lz) * m_area + lx;
        if (!m_hset[i]) {
            m_hval[i] = m_height(wx, wz);
            m_hset[i] = 1;
        }
        return m_hval[i];
    }

    bool in_region(int wx, int wz) const {
        return wx >= m_region.x0 && wx < m_region.x0 + kRegion &&
               wz >= m_region.z0 && wz < m_region.z0 + kRegion;
    }

    void emit_stamp(double x,double y,double z,double rxz,double ry,uint32_t type) {
        const double r=rxz*(type>=Gpu_Cave_Dispatch::Sealed?1.10:1.0);
        // Stage98 overlap rule, bin all 64 columns in one region simulation.
        const int lo_x=std::max(m_region.x0,static_cast<int>(std::floor(x-r)));
        const int hi_x=std::min(m_region.x0+kRegion-1,static_cast<int>(std::ceil(x+r)));
        const int lo_z=std::max(m_region.z0,static_cast<int>(std::floor(z-r)));
        const int hi_z=std::min(m_region.z0+kRegion-1,static_cast<int>(std::ceil(z+r)));
        if(lo_x>hi_x || lo_z>hi_z) return;
        for(int bz=(lo_z-m_region.z0)/32;bz<=(hi_z-m_region.z0)/32;++bz)
            for(int bx=(lo_x-m_region.x0)/32;bx<=(hi_x-m_region.x0)/32;++bx) {
                auto& bin=m_packet->bins[bz*8+bx];
                if(bin.size()<=Gpu_Cave_Dispatch::max_stamps)
                    bin.push_back({float(x),float(y),float(z),float(rxz),float(ry),type,0,0});
            }
    }

    // Эллипсоид сети. Крыша: обычный ход держит kRoof блоков, шахта может срезать верхний блок.
    void carve_net(double cx, double cy, double cz, double rxz, double ry, bool shaft) {
        if(m_packet) { emit_stamp(cx,cy,cz,rxz,ry,shaft?Gpu_Cave_Dispatch::Shaft:Gpu_Cave_Dispatch::Network); return; }
        const int xa = std::max(m_region.x0, static_cast<int>(std::floor(cx - rxz)));
        const int xb = std::min(m_region.x0 + kRegion - 1, static_cast<int>(std::ceil(cx + rxz)));
        const int za = std::max(m_region.z0, static_cast<int>(std::floor(cz - rxz)));
        const int zb = std::min(m_region.z0 + kRegion - 1, static_cast<int>(std::ceil(cz + rxz)));
        const int ya = std::max(Cave_Network::kNetworkMinY, static_cast<int>(std::floor(cy - ry)));
        const int yb = std::min(Cave_Network::kNetworkMaxY, static_cast<int>(std::ceil(cy + ry)));
        // The same vertical distance is reused for every X/Z cell in the worm's bounds.
        // Cache its square, then hoist dx/dz out of the Y loop; columns outside the X/Z
        // projection of the ellipsoid cannot contain any carved voxel.
        std::array<double, kNetNY> dy_squared;
        for (int y = ya; y <= yb; ++y) {
            const double dy = (y + 0.5 - cy) / ry;
            dy_squared[static_cast<size_t>(y - ya)] = dy * dy;
        }
        constexpr size_t kPlane = static_cast<size_t>(kRegion) * kRegion;
        for (int wz = za; wz <= zb; ++wz) {
            const double dz = (wz + 0.5 - cz) / rxz;
            const double dz2 = dz * dz;
            const size_t row = static_cast<size_t>(wz - m_region.z0) * kRegion;
            for (int wx = xa; wx <= xb; ++wx) {
                const double dx = (wx + 0.5 - cx) / rxz;
                const double dx2 = dx * dx;
                if (dx2 + dz2 > 1.0) continue;
                const int h = height(wx, wz);
                const int limit = shaft ? h : h - kRoof;
                if (ya > limit) continue;
                const size_t base = static_cast<size_t>(ya - Cave_Network::kNetworkMinY) * kPlane +
                    row + static_cast<size_t>(wx - m_region.x0);
                for (int y = ya; y <= yb && y <= limit; ++y) {
                    if (dx2 + dy_squared[static_cast<size_t>(y - ya)] + dz2 > 1.0) continue;
                    set_bit(m_region.net, base + static_cast<size_t>(y - ya) * kPlane);
                }
            }
        }
    }

    void run_worm(Worm w, std::vector<Worm>& queue) {
        Rng rng(w.seed);
        int age = 0;
        while (w.life > 0) {
            const bool shaft = w.shaft && age < kShaftLen;

            const double nr = n3(w.x * 0.03, w.y * 0.03, w.z * 0.03 + 400.0);
            const double rr = w.r * (0.85 + 0.15 * nr);
            carve_net(w.x, w.y, w.z, rr, rr * 0.7, shaft);

            if (age > 20 && !shaft && rng.uni() < kChamberChance) {
                const double R = rng.range(6.0, 12.5);
                carve_net(w.x, w.y, w.z, R, R * 0.6, false);
            }

            w.yaw += 0.10 * n3(w.x * 0.02, w.y * 0.02 + 50.0, w.z * 0.02 + 900.0);
            if (shaft) {
                w.pitch += 0.25 * (-1.25 - w.pitch);
            } else {
                w.pitch += 0.05 * n3(w.x * 0.02 + 300.0, w.y * 0.02, w.z * 0.02 + 20.0);
                w.pitch = std::clamp(w.pitch, -0.4, 0.4);
            }
            const int h = height(static_cast<int>(std::floor(w.x)), static_cast<int>(std::floor(w.z)));
            if (w.y < Cave_Network::kNetworkMinY + 10) w.pitch = std::max(w.pitch, 0.25);
            if (!shaft && w.y > h - 14) w.pitch = std::min(w.pitch, -0.25);

            const double cp = std::cos(w.pitch);
            w.x += cp * std::cos(w.yaw);
            w.y += std::sin(w.pitch);
            w.z += cp * std::sin(w.yaw);
            --w.life;
            ++age;

            if (age > 10 && w.budget > 0 && rng.uni() < kBranchChance) {
                Worm c = w;
                c.yaw += rng.range(-1.6, 1.6);
                c.pitch = rng.range(-0.4, 0.4);
                c.r = w.r * 0.7;
                c.life = std::max(10, w.life / 2);
                c.budget = w.budget - 1;
                c.shaft = false;
                c.seed = rng.next();
                queue.push_back(c);
                w.budget -= 1;
            }
        }
    }

    // Черви спавнятся в мировых ячейках, которые покрывают область региона с запасом.
    // Состав ячейки зависит только от её мировых координат и seed.
    void spawn_worms(std::vector<Worm>& out) {
        const int cz0 = floordiv(m_az, kCell), cz1 = floordiv(m_az + m_area - 1, kCell);
        const int cx0 = floordiv(m_ax, kCell), cx1 = floordiv(m_ax + m_area - 1, kCell);
        for (int cz = cz0; cz <= cz1; ++cz) {
            for (int cx = cx0; cx <= cx1; ++cx) {
                const uint64_t key = static_cast<uint64_t>(static_cast<int64_t>(cx)) * 73856093ULL ^
                                     static_cast<uint64_t>(static_cast<int64_t>(cz)) * 19349663ULL;
                Rng r(splitmix(static_cast<uint64_t>(m_seed) ^ key));
                const double expected = kWormsBase + kWormsExtra;
                int count = static_cast<int>(expected);
                if (r.uni() < expected - count) ++count;
                for (int k = 0; k < count; ++k) {
                    Worm w;
                    w.x = cx * kCell + r.range(0.0, kCell);
                    w.z = cz * kCell + r.range(0.0, kCell);
                    const int h = height(static_cast<int>(std::floor(w.x)), static_cast<int>(std::floor(w.z)));
                    if (r.uni() < kEntranceChance) {
                        w.y = h;
                        w.shaft = true;
                        w.pitch = -1.25;
                    } else {
                        w.y = r.range(Cave_Network::kNetworkMinY + 8, std::max(Cave_Network::kNetworkMinY + 9.0, h - 25.0));
                        w.shaft = false;
                        w.pitch = r.range(-0.3, 0.3);
                    }
                    w.yaw = r.range(0.0, 6.2831853);
                    w.r = r.range(2.1, 4.4);
                    w.life = static_cast<int>(r.range(90.0, 240.0));
                    w.budget = 3;
                    w.seed = r.next();
                    out.push_back(w);
                }
            }
        }
    }

    // Закрытые глубокие пещеры — отдельные большие комплексы. Каждый комплекс состоит
    // из основной камеры и 2–3 примыкающих боковых залов. Это одна изолированная пещера,
    // а не несколько независимых дыр: боковые камеры перекрываются с центральной.
    // Соседние комплексы центрируются в разных ячейках с гарантированным запасом породы.
    void spawn_sealed() {
        const int cz0 = floordiv(m_region.z0 - kSealedMargin, kSealedCell);
        const int cz1 = floordiv(m_region.z0 + kRegion + kSealedMargin, kSealedCell);
        const int cx0 = floordiv(m_region.x0 - kSealedMargin, kSealedCell);
        const int cx1 = floordiv(m_region.x0 + kRegion + kSealedMargin, kSealedCell);
        for (int cz = cz0; cz <= cz1; ++cz) {
            for (int cx = cx0; cx <= cx1; ++cx) {
                const uint64_t key = static_cast<uint64_t>(static_cast<int64_t>(cx)) * 83492791ULL ^
                                     static_cast<uint64_t>(static_cast<int64_t>(cz)) * 2971215073ULL;
                Rng r(splitmix(static_cast<uint64_t>(m_seed) ^ 0x5EA1EDULL ^ key));
                if (r.uni() > 0.76) continue;

                // Фиксированная середина ячейки плюс небольшой джиттер исключают
                // случайное сближение центров камер на границе соседних ячеек.
                const double cxw = cx * kSealedCell + kSealedCell * 0.5 + r.range(-8.0, 8.0);
                const double czw = cz * kSealedCell + kSealedCell * 0.5 + r.range(-8.0, 8.0);
                const double rxz = r.range(29.0, 38.0);
                const double ry = r.range(14.0, 20.0);
                const double cy = r.range(Cave_Network::kSealedMinY + ry + 2,
                                          Cave_Network::kSealedMaxY - ry - 1);
                const bool flood = (cy - ry >= Cave_Network::kFloodFloorY) && r.uni() < 0.55;
                carve_sealed(cxw, cy, czw, rxz, ry, flood);

                // Боковые залы образуют извилистую, но единую полость. Смещение всегда
                // меньше суммы радиусов — поэтому каждый зал соединён с главным объёмом.
                const int satellites = 2 + static_cast<int>(r.next() % 2u);
                for (int i = 0; i < satellites; ++i) {
                    const double angle = r.range(0.0, 6.28318530718);
                    const double sat_rxz = r.range(14.0, 21.0);
                    const double distance = rxz * 0.56 + sat_rxz * 0.28;
                    const double sat_cx = cxw + std::cos(angle) * distance;
                    const double sat_cz = czw + std::sin(angle) * distance;
                    const double sat_ry = ry * r.range(0.62, 0.88);
                    const double sat_cy = std::clamp(cy + r.range(-5.0, 5.0),
                        Cave_Network::kSealedMinY + sat_ry + 2,
                        Cave_Network::kSealedMaxY - sat_ry - 1);
                    carve_sealed(sat_cx, sat_cy, sat_cz, sat_rxz, sat_ry, flood);
                }
            }
        }
    }

    // Meso-scale sealed caverns remain as before; this second, much coarser
    // 384-block lattice creates rare, giant, merged caverns. No per-chunk random
    // state: every region replays the same world-coordinate complexes.
    void spawn_giants() {
        constexpr int cell = 384;
        const int z0 = floordiv(m_region.z0 - cell, cell);
        const int z1 = floordiv(m_region.z0 + kRegion + cell, cell);
        const int x0 = floordiv(m_region.x0 - cell, cell);
        const int x1 = floordiv(m_region.x0 + kRegion + cell, cell);
        for (int cz = z0; cz <= z1; ++cz) {
            for (int cx = x0; cx <= x1; ++cx) {
                const uint64_t key = static_cast<uint64_t>(static_cast<int64_t>(cx)) * 1633421873ULL ^
                    static_cast<uint64_t>(static_cast<int64_t>(cz)) * 357239917ULL;
                Rng r(splitmix(uint64_t(m_seed) ^ 0x6B5E5A9DULL ^ key));
                if (r.uni() > 0.62) continue;
                const double x = cx * cell + 192.0 + r.range(-32.0, 32.0);
                const double z = cz * cell + 192.0 + r.range(-32.0, 32.0);
                const double radius = r.range(80.0, 115.0);
                const double height = r.range(26.0, 36.0);
                const double y = r.range(Cave_Network::kSealedMinY + height + 2.0,
                    Cave_Network::kSealedMaxY - height - 2.0);
                carve_sealed(x, y, z, radius, height, false);
                carve_sealed(x, -72.0, z, 12.0, 20.0, false);
                carve_net(x, -56.0, z, 10.0, 12.0, false);
                const int count = 3 + int(r.next() % 3u);
                for (int i = 0; i < count; ++i) {
                    const double angle = r.range(0.0, 6.28318530718);
                    const double satRadius = r.range(36.0, 68.0);
                    const double distance = radius * 0.62 + satRadius * 0.32;
                    const double satHeight = height * r.range(0.50, 0.91);
                    const double satY = std::clamp(y + r.range(-10.0, 10.0),
                        Cave_Network::kSealedMinY + satHeight + 2.0,
                        Cave_Network::kSealedMaxY - satHeight - 2.0);
                    carve_sealed(x + std::cos(angle) * distance, satY,
                        z + std::sin(angle) * distance, satRadius, satHeight, false);
                }
            }
        }
    }

    // Каждая камера слегка деформирована горизонтальным шумом: вместо идеального
    // эллипсоида получаются карманы, выступы и узкие перешейки. Шум вычисляется раз на
    // колонку X/Z, поэтому форма неровная без дорогого 3D-шума на каждый воксель.
    void carve_sealed(double cx, double cy, double cz, double rxz, double ry, bool flood) {
        if(m_packet) { emit_stamp(cx,cy,cz,rxz,ry,flood?Gpu_Cave_Dispatch::Flooded:Gpu_Cave_Dispatch::Sealed); return; }
        const double warp_margin = 1.10;
        const int xa = std::max(m_region.x0, static_cast<int>(std::floor(cx - rxz * warp_margin)));
        const int xb = std::min(m_region.x0 + kRegion - 1, static_cast<int>(std::ceil(cx + rxz * warp_margin)));
        const int za = std::max(m_region.z0, static_cast<int>(std::floor(cz - rxz * warp_margin)));
        const int zb = std::min(m_region.z0 + kRegion - 1, static_cast<int>(std::ceil(cz + rxz * warp_margin)));
        const int ya = std::max(Cave_Network::kSealedMinY, static_cast<int>(std::floor(cy - ry)));
        const int yb = std::min(Cave_Network::kSealedMaxY, static_cast<int>(std::ceil(cy + ry)));
        std::array<double, kSealedNY> dy_squared;
        for (int y = ya; y <= yb; ++y) {
            const double dy = (y + 0.5 - cy) / ry;
            dy_squared[static_cast<size_t>(y - ya)] = dy * dy;
        }
        constexpr size_t kPlane = static_cast<size_t>(kRegion) * kRegion;
        for (int wz = za; wz <= zb; ++wz) {
            const size_t row = static_cast<size_t>(wz - m_region.z0) * kRegion;
            for (int wx = xa; wx <= xb; ++wx) {
                const double dx = (wx + 0.5 - cx) / rxz;
                const double dz = (wz + 0.5 - cz) / rxz;
                const double horizontal = dx * dx + dz * dz;
                if (horizontal > 1.21) continue;

                const double n = ::noise2(m_env, m_grad, wx * 0.037 + cx * 0.001,
                                           wz * 0.037 + cz * 0.001);
                const double rough_limit = 0.91 + 0.22 * n;
                const double local_vertical = 1.0 + 0.16 * n;
                const size_t base = static_cast<size_t>(ya - Cave_Network::kSealedMinY) * kPlane +
                    row + static_cast<size_t>(wx - m_region.x0);
                for (int y = ya; y <= yb; ++y) {
                    if (horizontal + dy_squared[static_cast<size_t>(y - ya)] /
                                         (local_vertical * local_vertical) > rough_limit) continue;
                    const size_t i = base + static_cast<size_t>(y - ya) * kPlane;
                    set_bit(m_region.sealed, i);
                    if (flood) set_bit(m_region.flood, i);
                }
            }
        }
    }

    // Вода сети: воздух сети ниже уровня моря, который соприкасается с водяной колонкой.
    // Перебираем только единичные биты `net`, вместо проверки каждого вокселя региона
    // (до ~21 млн проверок на регион). Установленные биты идут по возрастанию индекса,
    // то есть порядок обхода [y][z][x] и порядок проверки шести соседей остаются прежними.
    void mark_water() {
        const int ymax = std::min(Cave_Network::kNetworkMaxY, m_sea);
        if (ymax < Cave_Network::kNetworkMinY) return;

        // Заполняем кэш высот для области региона плюс один соседний столбец со всех сторон.
        // После этого все шесть тестов могут читать m_hval напрямую вместо повторных вызовов
        // height(), чьи границы/кэш-проверки повторялись для каждого пещерного вокселя.
        for (int lz = -1; lz <= kRegion; ++lz) {
            const int wz = m_region.z0 + lz;
            for (int lx = -1; lx <= kRegion; ++lx) {
                (void)height(m_region.x0 + lx, wz);
            }
        }

        constexpr size_t kPlane = static_cast<size_t>(kRegion) * kRegion;
        constexpr size_t kRow = static_cast<size_t>(kRegion);
        const size_t cells_to_scan = static_cast<size_t>(ymax - Cave_Network::kNetworkMinY + 1) * kPlane;
        const size_t words_to_scan = cells_to_scan / 64;
        const size_t cached_center = static_cast<size_t>(kMargin) * m_area + kMargin;

        for (size_t wi = 0; wi < words_to_scan; ++wi) {
            uint64_t bits = m_region.net[wi];
            while (bits != 0) {
                const unsigned bit = std::countr_zero(bits);
                bits &= bits - 1;
                const size_t i = wi * 64 + bit;

                const int y = Cave_Network::kNetworkMinY + static_cast<int>(i / kPlane);
                const size_t within_plane = i & (kPlane - 1);
                const int lx = static_cast<int>(within_plane & (kRow - 1));
                const int lz = static_cast<int>(within_plane / kRow);
                const size_t hidx = cached_center + static_cast<size_t>(lz) * m_area + lx;
                const int center_h = m_hval[hidx];

                // Preserve the original short-circuit order: +X, -X, +Y, -Y, +Z, -Z.
                if (y > m_hval[hidx + 1] ||
                    y > m_hval[hidx - 1] ||
                    (y + 1 <= m_sea && y + 1 > center_h) ||
                    (y - 1 <= m_sea && y - 1 > center_h) ||
                    y > m_hval[hidx + m_area] ||
                    y > m_hval[hidx - m_area]) {
                    set_bit(m_region.water, i);
                }
            }
        }
    }

    const Cave_Network::Height_Fn& m_height;
    uint32_t m_seed;
    OpenSimplexEnv* m_env;
    OpenSimplexGradients* m_grad;
    Cave_Network::Region& m_region;
    int m_sea;
    Gpu_Cave_Dispatch::RegionStamps* m_packet;
    int m_ax = 0, m_az = 0, m_area = 0;
    std::vector<int> m_hval;
    std::vector<uint8_t> m_hset;
};

}  // namespace

// ---------------------------------------------------------------------------
//  Cave_Network
// ---------------------------------------------------------------------------
Cave_Network::Cave_Network(uint32_t seed, Height_Fn height, int sea_level)
    : m_id(g_next_id.fetch_add(1, std::memory_order_relaxed))
    , m_seed(seed)
    , m_sea_level(sea_level)
    , m_height(std::move(height))
{
    m_env = initOpenSimplex();
    m_grad = newOpenSimplexGradients(static_cast<OpenSimplexEnv*>(m_env), static_cast<long>(seed));
}

Cave_Network::~Cave_Network() {
    freeOpenSimplexGradients(static_cast<OpenSimplexGradients*>(m_grad));
    freeOpenSimplexEnv(static_cast<OpenSimplexEnv*>(m_env));
}

void Cave_Network::use_fp32_contract(bool enabled,bool ridge,uint32_t terrain_revision){
    if(m_fp32==enabled && m_ridge==ridge && m_terrain_revision==terrain_revision)return;
    clear_cache();m_id=g_next_id.fetch_add(1);m_fp32=enabled;m_ridge=ridge;m_terrain_revision=terrain_revision;
}
bool Cave_Network::export_gpu_noise_tables(Gpu_Noise_Tables& out) const {
    return export_noise_tables(static_cast<OpenSimplexEnv*>(m_env),static_cast<OpenSimplexGradients*>(m_grad),out);
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("no-fast-math", "fp-contract=off")
#endif
void Cave_Network::build_fp32_region(Region& region) const {
    Gpu_Noise_Tables noise;if(!export_gpu_noise_tables(noise))throw std::runtime_error("Cave tables unavailable");
    std::vector<int> heights(896*896,INT32_MIN);
    auto height=[&](int x,int z){int lx=x-(region.x0-320),lz=z-(region.z0-320);
        if(lx<0||lz<0||lx>=896||lz>=896)return m_height(x,z);
        auto& value=heights[lz*896+lx];if(value==INT32_MIN)value=m_height(x,z);return value;};
    Worldgen_FP32::CaveStamps producer(noise,height,region.x0,region.z0,256);producer.useRidgeNoise(m_ridge);producer.generate(m_seed);
    Gpu_Cave_Dispatch::Tables caveTables;if(!export_gpu_tables(caveTables))throw std::runtime_error("Cave 2D tables unavailable");
    auto climateTables=std::make_unique<Gpu_Climate_Tables>();
    for(int i=0;i<2048;++i){climateTables->permutation[i]=caveTables.permutation[i];climateTables->gradient[i]={caveTables.gradient[i].x,caveTables.gradient[i].y,0,0};}
    for(int i=0;i<32;++i){const auto& v=caveTables.lattice[i];climateTables->lattice[i]={v.dx,v.dy,0,0,v.x,v.y,0,0};}
    auto kernel=std::make_unique<Worldgen_FP32::Climate>(*climateTables);
    kernel->useRidgeNoise(m_ridge);
    region.net.assign(size_t(256)*256*kNetNY/64,0);region.water=region.net;
    region.sealed.assign(size_t(256)*256*kSealedNY/64,0);region.flood=region.sealed;
    std::vector<int> water_edges(size_t(kRegion)*kRegion,INT32_MIN);
    for(const auto& stamp:producer.stamps){
        bool sealed=stamp.type>=2;float margin=stamp.rxz*(sealed?1.10f:1.f);
        int xa=std::max(region.x0,int(std::floor(stamp.x-margin))),xb=std::min(region.x0+255,int(std::ceil(stamp.x+margin)));
        int za=std::max(region.z0,int(std::floor(stamp.z-margin))),zb=std::min(region.z0+255,int(std::ceil(stamp.z+margin)));
        int ya=std::max(sealed?-150:-62,int(std::floor(stamp.y-stamp.ry))),yb=std::min(sealed?-63:130,int(std::ceil(stamp.y+stamp.ry)));
        if(xa>xb||za>zb||ya>yb)continue;
        for(int z=za;z<=zb;++z)for(int x=xa;x<=xb;++x){
            float dx=(float(x)+.5f-stamp.x)/stamp.rxz,dz=(float(z)+.5f-stamp.z)/stamp.rxz;
            float dx2=dx*dx,dz2=dz*dz,horizontal=dx2+dz2;if(horizontal>(sealed?1.21f:1.f))continue;
            float rough=1.f,vertical=1.f;int top=yb,center=0;
            if(sealed){float nx=float(x)*.037f+stamp.x*.001f,nz=float(z)*.037f+stamp.z*.001f;
                float n=kernel->noise2d(0,nx,nz);rough=.91f+.22f*n;vertical=1.f+.16f*n;
            }else {
                center=height(x,z);
                top=std::min(top,center-(stamp.type==1?0:5));
            }
            for(int y=ya;y<=top;++y){float dy=(float(y)+.5f-stamp.y)/stamp.ry,dy2=dy*dy;
                float d=sealed?horizontal+dy2/(vertical*vertical):dx2+dy2+dz2;if(d>rough)continue;
                if(sealed){auto index=sealed_index(x-region.x0,y,z-region.z0);set_bit(region.sealed,index);if(stamp.type==3)set_bit(region.flood,index);}
                else{auto index=net_index(x-region.x0,y,z-region.z0);set_bit(region.net,index);
                    if(y<=m_sea_level){
                        // All network stamps stop at or below the terrain. The
                        // vertical neighbour can open a flooded entrance only
                        // at exactly that height and below sea level.
                        int& edge=water_edges[size_t(z-region.z0)*kRegion+x-region.x0];
                        if(edge==INT32_MIN)
                            edge=std::min({height(x+1,z),height(x-1,z),height(x,z+1),height(x,z-1)});
                        if(y>edge || (y==center && y<m_sea_level))set_bit(region.water,index);
                    }
                }
            }
        }
    }
}
std::shared_ptr<const Cave_Network::Fp32_Bins> Cave_Network::fp32_bins(int rx,int rz) const {
    return m_fp32_stamps.get(xy_key(rx,rz),kCacheRegions,[&]{
        auto bins=std::make_shared<Fp32_Bins>();
        const int x0=rx*kRegion,z0=rz*kRegion;
        Gpu_Noise_Tables tables;
        if(!export_gpu_noise_tables(tables))throw std::runtime_error("Cave tables unavailable");
        // World_Generator caches exact terrain points per thread: do not allocate
        // and initialise a second 896x896 height atlas for every cold cave region.
        Worldgen_FP32::CaveStamps producer(tables,m_height,x0,z0,kRegion);
        producer.useRidgeNoise(m_ridge);
        producer.clipUnusedRadiusField(m_ridge && m_terrain_revision==8);
        producer.generate(m_seed);
        for(const auto& st:producer.stamps){
            const float radius=st.rxz*(st.type>=2?1.10f:1.f);
            const int xa=std::max(0,int(std::floor(st.x-radius))-x0),xb=std::min(kRegion-1,int(std::ceil(st.x+radius))-x0);
            const int za=std::max(0,int(std::floor(st.z-radius))-z0),zb=std::min(kRegion-1,int(std::ceil(st.z+radius))-z0);
            for(int tz=za/kFp32Tile;za<=zb && tz<=zb/kFp32Tile;++tz)
                for(int tx=xa/kFp32Tile;xa<=xb && tx<=xb/kFp32Tile;++tx)bins->tiles[size_t(tz*8+tx)].push_back(st);
        }
        return bins;
    });
}

std::vector<Gpu_Cave_Dispatch::Stamp> Cave_Network::addressed_stamps(int tx,int tz) const {
    const int x0=tx*kFp32Tile,z0=tz*kFp32Tile;
    const int rx0=floordiv(tx,8)*kRegion,rz0=floordiv(tz,8)*kRegion;
    static const bool sealed_only=[]{
        const char* value=std::getenv("OPTICRAFT_WORLDGEN_V9_SEALED_ONLY");
        return !value||value[0]!='0';
    }();
    auto finish=[&](Worldgen_FP32::CaveStamps& producer){
        producer.clipDemandTile(x0,z0,kFp32Tile);
        producer.stamps.reserve(128);
        producer.appendSealed(m_seed);
        Addressable_Caves::append(producer.stamps,{x0,z0,kFp32Tile},m_seed,m_height);
        return std::move(producer.stamps);
    };
    if(sealed_only){
        Worldgen_FP32::CaveStamps producer(Worldgen_FP32::CaveStamps::SealedOnly{},rx0,rz0,kRegion);
        return finish(producer);
    }
    Gpu_Noise_Tables tables;
    if(!export_gpu_noise_tables(tables))throw std::runtime_error("Cave tables unavailable");
    Worldgen_FP32::CaveStamps producer(tables,m_height,rx0,rz0,kRegion);
    producer.useRidgeNoise(true);
    return finish(producer);
}

std::shared_ptr<const Cave_Network::Fp32_Halo> Cave_Network::addressed_plan(int tx,int tz) const {
    const auto key=xy_key(tx,tz);
    struct Last {uint64_t owner=0;int64_t key=0;std::weak_ptr<const Fp32_Halo> plan;};
    static thread_local Last last;
    if(last.owner==m_id&&last.key==key)if(auto plan=last.plan.lock())return plan;
    // V8 uses the halo cache for regional stamps; the version change
    // clears it. V9 uses independent tile plans. Neither plan is a mask.
    auto plan=m_fp32_halo.get(key,192,[&]{
        auto result=std::make_shared<Fp32_Halo>();
        result->tiles[0]=addressed_stamps(tx,tz);
        return result;
    });
    last={m_id,key,plan};
    return plan;
}

void Cave_Network::fill_addressed_column(int x,int z,Cave_Kind* out) const {
    const auto plan=addressed_plan(floordiv(x,kFp32Tile),floordiv(z,kFp32Tile));
    const auto* grad=static_cast<const OpenSimplexGradients*>(m_grad);
    const oc::noise::RidgeNoise roughness{uint32_t(grad->perm[0])|(uint32_t(grad->perm[1])<<11u)};
    std::fill_n(out,kNetworkMaxY-kSealedMinY+1,Cave_Kind::None);
    int center=INT32_MIN,edge=INT32_MIN;
    for(const auto& st:plan->tiles[0]){
        const bool sealed=st.type>=2;
        if(!horizontal_bounds(st,x,z,st.rxz*(sealed?1.10f:1.f)))continue;
        const int ya=std::max(sealed?kSealedMinY:kNetworkMinY,int(std::floor(st.y-st.ry)));
        const int yb=std::min(sealed?kSealedMaxY:kNetworkMaxY,int(std::ceil(st.y+st.ry)));
        if(ya>yb)continue;
        const float dx=(float(x)+.5f-st.x)/st.rxz,dz=(float(z)+.5f-st.z)/st.rxz;
        const float dx2=dx*dx,dz2=dz*dz,horizontal=dx2+dz2;
        if(horizontal>(sealed?1.21f:1.f))continue;
        float rough=1.f,vertical=1.f;
        int top=yb;
        if(sealed){
            const float nx=float(x)*.037f+st.x*.001f,nz=float(z)*.037f+st.z*.001f;
            const float n=roughness.noise2(nx,nz);
            rough=.91f+.22f*n;vertical=1.f+.16f*n;
        }else{
            if(center==INT32_MIN)center=m_height(x,z);
            top=std::min(top,center-(st.type==1?0:5));
        }
        for(int y=ya;y<=top;++y){
            const float dy=(float(y)+.5f-st.y)/st.ry,dy2=dy*dy;
            if((sealed?horizontal+dy2/(vertical*vertical):dx2+dy2+dz2)>rough)continue;
            bool wet=sealed&&st.type==3;
            if(!sealed && y<=m_sea_level){
                if(edge==INT32_MIN)edge=std::min({m_height(x+1,z),m_height(x-1,z),m_height(x,z+1),m_height(x,z-1)});
                wet=y>edge||(y==center&&y<m_sea_level);
            }
            auto& dst=out[y-kSealedMinY];
            // The row raster ORs carved and wet; no dry stamp erases water.
            if(wet || dst==Cave_Kind::None)
                dst=sealed?(wet?Cave_Kind::Sealed_Flooded:Cave_Kind::Sealed_Dry)
                          :(wet?Cave_Kind::Water:Cave_Kind::Air);
        }
    }
}

// Exact single-voxel classifier for a cold addressed tile. Avoid building
// 32x32x281 bitmap for a sparse vegetation or structure point query. Both
// halves have disjoint Y ranges; wet is the OR of all covering stamps.
Cave_Kind Cave_Network::addressed_kind_at(int x,int y,int z) const {
    if(y<kSealedMinY||y>kNetworkMaxY)return Cave_Kind::None;
    const bool sealed_y=y<kNetworkMinY;
    const auto plan=addressed_plan(floordiv(x,kFp32Tile),floordiv(z,kFp32Tile));
    const auto* grad=static_cast<const OpenSimplexGradients*>(m_grad);
    const oc::noise::RidgeNoise roughness{uint32_t(grad->perm[0])|(uint32_t(grad->perm[1])<<11u)};
    int center=INT32_MIN,edge=INT32_MIN;
    bool carved=false;
    for(const auto& st:plan->tiles[0]){
        const bool sealed=st.type>=2;
        if(sealed!=sealed_y||!horizontal_bounds(st,x,z,st.rxz*(sealed?1.10f:1.f)))continue;
        if(y<int(std::floor(st.y-st.ry))||y>int(std::ceil(st.y+st.ry)))continue;
        const float dx=(float(x)+.5f-st.x)/st.rxz,dz=(float(z)+.5f-st.z)/st.rxz;
        const float dx2=dx*dx,dz2=dz*dz,horizontal=dx2+dz2;
        if(horizontal>(sealed?1.21f:1.f))continue;
        float rough=1.f,vertical=1.f;
        if(sealed){
            const float nx=float(x)*.037f+st.x*.001f,nz=float(z)*.037f+st.z*.001f;
            const float n=roughness.noise2(nx,nz);
            rough=.91f+.22f*n;vertical=1.f+.16f*n;
        }else{
            if(center==INT32_MIN)center=m_height(x,z);
            if(y>center-(st.type==1?0:5))continue;
        }
        const float dy=(float(y)+.5f-st.y)/st.ry,dy2=dy*dy;
        if((sealed?horizontal+dy2/(vertical*vertical):dx2+dy2+dz2)>rough)continue;
        carved=true;
        bool wet=sealed&&st.type==3;
        if(!sealed&&y<=m_sea_level){
            if(edge==INT32_MIN)edge=std::min({m_height(x+1,z),m_height(x-1,z),m_height(x,z+1),m_height(x,z-1)});
            wet=y>edge||(y==center&&y<m_sea_level);
        }
        if(wet)return sealed?Cave_Kind::Sealed_Flooded:Cave_Kind::Water;
    }
    return carved?(sealed_y?Cave_Kind::Sealed_Dry:Cave_Kind::Air):Cave_Kind::None;
}

Cave_Kind Cave_Network::kind_at_terrain_top(int x,int y,int z) const {
    if(m_terrain_revision!=9 || !v9_point_queries() || y<kNetworkMinY)
        return kind_at(x,y,z);
    if(y>kNetworkMaxY)return Cave_Kind::None;
    const int tx=floordiv(x,kFp32Tile),tz=floordiv(z,kFp32Tile);
    if(const auto tile=fp32_tile(tx,tz,true))return tile->get(uint32_t(x)&31u,y,uint32_t(z)&31u);
    // No underground tube reaches the terrain's top voxel; only entrance
    // (shaft) stamps can touch it. Never rasterize a cold neighbouring tile.
    const auto plan=addressed_plan(tx,tz);
    for(const auto& st:plan->tiles[0]){
        if(st.type!=Gpu_Cave_Dispatch::Shaft || !horizontal_bounds(st,x,z,st.rxz))continue;
        if(y<int(std::floor(st.y-st.ry))||y>int(std::ceil(st.y+st.ry)))continue;
        const float dx=(float(x)+.5f-st.x)/st.rxz,dz=(float(z)+.5f-st.z)/st.rxz;
        const float dx2=dx*dx,dz2=dz*dz;
        if(dx2+dz2>1.f)continue;
        const float dy=(float(y)+.5f-st.y)/st.ry,dy2=dy*dy;
        if(dx2+dy2+dz2>1.f)continue;
        if(y>m_sea_level)return Cave_Kind::Air;
        const int edge=std::min({m_height(x+1,z),m_height(x-1,z),m_height(x,z+1),m_height(x,z-1)});
        return y>edge||y<m_sea_level?Cave_Kind::Water:Cave_Kind::Air;
    }
    return Cave_Kind::None;
}

std::shared_ptr<const Cave_Network::Fp32_Tile> Cave_Network::fp32_tile(int tx,int tz,bool ready_only,bool point_query) const {
    const int64_t key=xy_key(tx,tz);
    struct Last {uint64_t owner=0;int64_t key=0;std::weak_ptr<const Fp32_Tile> tile;};
    static thread_local Last last;
    if(last.owner==m_id&&last.key==key)if(auto hit=last.tile.lock())return hit;
    if(ready_only)return m_fp32_tiles.try_get(key);
    auto item=m_fp32_tiles.get(key,kFp32CachedTiles,[&]{
        auto tile=std::make_shared<Fp32_Tile>();
        const int rx=floordiv(tx,8),rz=floordiv(tz,8);
        const int x0=tx*kFp32Tile,z0=tz*kFp32Tile;
        const int rx0=rx*kRegion,rz0=rz*kRegion;
        static const int demandMode=[]{
            const char* value=std::getenv("OPTICRAFT_WORLDGEN_CAVE_DEMAND");
            return !value?2:(value[0]=='0'?0:(value[0]=='1'?1:2));
        }();
        const bool demand=m_ridge && m_terrain_revision==8 && (demandMode==2 || (demandMode==1&&point_query)) &&
            rx0>=-999200 && rx0<=999200 && rz0>=-999200 && rz0<=999200;
        // One 2x2-section halo plan covers overlapping decoration queries.
        // It is not marked as an already-complete 256² scheduler region.
        // A ready full-region source remains the normal streaming bulk path.
        const int bx=floordiv(tx,2),bz=floordiv(tz,2);
        std::shared_ptr<const Fp32_Bins> box;
        std::shared_ptr<const Fp32_Halo> local;
        std::vector<Gpu_Cave_Dispatch::Stamp> addressed;
        if(m_terrain_revision==9){
            if(v9_point_queries())local=addressed_plan(tx,tz);
            else addressed=addressed_stamps(tx,tz);
        }else if(demand && !(box=m_fp32_stamps.try_get(xy_key(rx,rz)))) {
            // Allow one predictive halo per region. Wider access promotes
            // to the old bulk plan so a streaming route never walks the
            // same worms once for each of the sixteen 2x2 groups.
            local=m_fp32_halo.get(xy_key(rx,rz),64,[&]{
                auto result=std::make_shared<Fp32_Halo>();
                result->bx=bx;result->bz=bz;
                Gpu_Noise_Tables tables;
                if(!export_gpu_noise_tables(tables))throw std::runtime_error("Cave tables unavailable");
                const int gx=bx*2*kFp32Tile,gz=bz*2*kFp32Tile;
                Worldgen_FP32::CaveStamps producer(tables,m_height,rx0,rz0,kRegion);
                producer.useRidgeNoise(true);
                producer.clipUnusedRadiusField(true);
                producer.clipDemandTile(gx,gz,2*kFp32Tile);
                producer.generate(m_seed);
                for(const auto& st:producer.stamps){
                    const float radius=st.rxz*(st.type>=2?1.10f:1.f);
                    const int xa=std::max(0,int(std::floor(st.x-radius))-gx);
                    const int xb=std::min(2*kFp32Tile-1,int(std::ceil(st.x+radius))-gx);
                    const int za=std::max(0,int(std::floor(st.z-radius))-gz);
                    const int zb=std::min(2*kFp32Tile-1,int(std::ceil(st.z+radius))-gz);
                    for(int z=za/kFp32Tile;za<=zb&&z<=zb/kFp32Tile;++z)
                        for(int x=xa/kFp32Tile;xa<=xb&&x<=xb/kFp32Tile;++x)
                            result->tiles[size_t(z*2+x)].push_back(st);
                }
                return result;
            });
            if(local->bx!=bx||local->bz!=bz)box=fp32_bins(rx,rz);
        }else if(!box)box=fp32_bins(rx,rz);
        const auto& stamps=m_terrain_revision==9?(local?local->tiles[0]:addressed):
            (box?box->tiles[size_t((tz-rz*8)*8+tx-rx*8)]:local->tiles[size_t((tz-bz*2)*2+tx-bx*2)]);
        if(stamps.empty())return tile;
        tile->rows.resize(size_t(kNetworkMaxY-kSealedMinY+1)*kFp32Tile);
        raster_fp32_rows(stamps,x0,z0,kSealedMinY,kNetworkMaxY,tile->rows.data());
        return tile;
    });
    last.owner=m_id;last.key=key;last.tile=item;
    return item;
}
void Cave_Network::raster_fp32_rows(std::span<const Gpu_Cave_Dispatch::Stamp> stamps,
                                    int x0,int z0,int lower,int upper,Material_Row* rows) const {
    // Height and 2D roughness are local to this tile. No neighbouring tile
    // or bitmap is needed: the water test reads analytic height with a 1-block halo.
    std::array<int,(kFp32Tile+2)*(kFp32Tile+2)> heights;
    std::array<int,kFp32Tile*kFp32Tile> edges;
    heights.fill(INT32_MIN);edges.fill(INT32_MIN);
    const auto height=[&](int x,int z){
        int& h=heights[size_t(z-z0+1)*(kFp32Tile+2)+x-x0+1];
        if(h==INT32_MIN) h=m_height(x,z);
        return h;
    };
    // A Ridge cave/noise field needs only the same first two permutation
    // words used by Climate::noise2d(); building all 16K gradient entries at
    // every tile would cost more than traversing the sparse stamps.
    const auto* grad=static_cast<const OpenSimplexGradients*>(m_grad);
    const oc::noise::RidgeNoise roughness{uint32_t(grad->perm[0])|(uint32_t(grad->perm[1])<<11u)};
    static const bool spans=[]{
        const char* value=std::getenv("OPTICRAFT_WORLDGEN_SEALED_SPANS");
        return !value || value[0]!='0';
    }();
    for(const auto& st:stamps){
        const bool sealed=st.type>=2;
        const float margin=st.rxz*(sealed?1.10f:1.f);
        const int xa=std::max(x0,int(std::floor(st.x-margin))),xb=std::min(x0+kFp32Tile-1,int(std::ceil(st.x+margin)));
        const int za=std::max(z0,int(std::floor(st.z-margin))),zb=std::min(z0+kFp32Tile-1,int(std::ceil(st.z+margin)));
        const int ya=std::max({lower,sealed?kSealedMinY:kNetworkMinY,int(std::floor(st.y-st.ry))});
        const int yb=std::min({upper,sealed?kSealedMaxY:kNetworkMaxY,int(std::ceil(st.y+st.ry))});
        if(xa>xb||za>zb||ya>yb)continue;
        for(int z=za;z<=zb;++z)for(int x=xa;x<=xb;++x){
            const float dx=(float(x)+.5f-st.x)/st.rxz,dz=(float(z)+.5f-st.z)/st.rxz;
            const float dx2=dx*dx,dz2=dz*dz,horizontal=dx2+dz2;
            if(horizontal>(sealed?1.21f:1.f))continue;
            float rough=1.f,vertical=1.f;
            int top=yb,center=0;
            if(sealed){
                const float nx=float(x)*.037f+st.x*.001f,nz=float(z)*.037f+st.z*.001f;
                const float n=roughness.noise2(nx,nz);
                rough=.91f+.22f*n;vertical=1.f+.16f*n;
            }else {
                center=height(x,z);
                top=std::min(top,center-(st.type==1?0:5));
            }
            const size_t row=size_t(z-z0);
            const uint32_t bit=uint32_t(1)<<(x-x0);
            if(sealed && spans){
                const float v2=vertical*vertical;
                const auto inside=[&](int y){
                    const float dy=(float(y)+.5f-st.y)/st.ry;
                    return !(horizontal+dy*dy/v2>rough);
                };
                const int pivot=std::clamp(int(std::floor(st.y)),ya,top);
                if(!inside(pivot))continue;
                // Approximate endpoints; classify exact boundary voxels
                // with the original FP32 expression. Its value is monotone
                // moving away from the closest half-integer sample.
                const float radius=st.ry*std::sqrt(std::max(0.f,(rough-horizontal)*v2));
                int lo=std::clamp(int(std::ceil(st.y-.5f-radius)),ya,pivot);
                int hi=std::clamp(int(std::floor(st.y-.5f+radius)),pivot,top);
                while(lo>ya && inside(lo-1))--lo;
                while(!inside(lo))++lo;
                while(hi<top && inside(hi+1))++hi;
                while(!inside(hi))--hi;
                auto* dst_rows=rows+size_t(lo-lower)*kFp32Tile+row;
                for(int y=lo;y<=hi;++y,dst_rows+=kFp32Tile){
                    dst_rows->carved|=bit;
                    if(st.type==3)dst_rows->wet|=bit;
                }
                continue;
            }
            for(int y=ya;y<=top;++y){
                const float dy=(float(y)+.5f-st.y)/st.ry,dy2=dy*dy;
                const float d=sealed?horizontal+dy2/(vertical*vertical):dx2+dy2+dz2;
                if(d>rough)continue;
                auto& dst=rows[size_t(y-lower)*kFp32Tile+row];
                dst.carved|=bit;
                if(sealed){if(st.type==3)dst.wet|=bit;}
                else if(y<=m_sea_level){
                    int& edge=edges[row*kFp32Tile+x-x0];
                    if(edge==INT32_MIN)edge=std::min({height(x+1,z),height(x-1,z),height(x,z+1),height(x,z-1)});
                    if(y>edge || (y==center && y<m_sea_level))dst.wet|=bit;
                }
            }
        }
    }
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif

void Cave_Network::clear_cache() const {
    if(t_addressed_column.owner==m_id)t_addressed_column.owner=0;
    m_regions.clear();
    m_gpu_stamps.clear();
    m_fp32_stamps.clear();m_fp32_tiles.clear();m_fp32_halo.clear();
}

bool Cave_Network::region_ready_at(int world_x, int world_z) const {
    if(m_terrain_revision==9)return true; // bounded worker-local preparation
    const int rx = floordiv(world_x, kRegion);
    const int rz = floordiv(world_z, kRegion);
    if(lazy_tiles())return m_fp32_stamps.is_ready(xy_key(rx,rz));
    const uint64_t packed = (static_cast<uint64_t>(static_cast<uint32_t>(rx)) << 32) |
                            static_cast<uint32_t>(rz);
    return m_regions.is_ready(static_cast<int64_t>(packed));
}

void Cave_Network::prewarm_region_at(int world_x, int world_z) const {
    if(m_terrain_revision==9)return;
    if(lazy_tiles())(void)fp32_bins(floordiv(world_x,kRegion),floordiv(world_z,kRegion));
    else (void)fetch_region(floordiv(world_x,kRegion),floordiv(world_z,kRegion));
}

std::shared_ptr<const Cave_Network::Region> Cave_Network::fetch_region(int rx, int rz) const {
    const int64_t key = (static_cast<int64_t>(rx) << 32) ^ static_cast<int64_t>(static_cast<uint32_t>(rz));

    // Построение идёт без общего замка: см. Region_Cache.
    return m_regions.get(key, static_cast<size_t>(kCacheRegions), [&]() {
        auto region = std::make_shared<Region>();
        region->rx = rx;
        region->rz = rz;
        region->x0 = rx * kRegion;
        region->z0 = rz * kRegion;
        if(m_fp32){build_fp32_region(*region);return region;}
        Builder builder(m_height, m_seed, static_cast<OpenSimplexEnv*>(m_env),
                        static_cast<OpenSimplexGradients*>(m_grad), *region, m_sea_level);
        builder.build();
        return region;
    });
}

std::optional<Cave_Kind> Cave_Network::try_kind_at(int world_x, int world_y, int world_z) const {
    const bool in_network = world_y >= kNetworkMinY && world_y <= kNetworkMaxY;
    const bool in_sealed = world_y >= kSealedMinY && world_y <= kSealedMaxY;
    if (!in_network && !in_sealed) return Cave_Kind::None;
    if(lazy_tiles()){
        const auto t=fp32_tile(floordiv(world_x,kFp32Tile),floordiv(world_z,kFp32Tile),true);
        if(!t)return std::nullopt;
        return t->get(uint32_t(world_x)&31u,world_y,uint32_t(world_z)&31u);
    }
    const int rx = floordiv(world_x, kRegion);
    const int rz = floordiv(world_z, kRegion);
    const uint64_t packed = (static_cast<uint64_t>(static_cast<uint32_t>(rx)) << 32) |
                            static_cast<uint32_t>(rz);
    const auto region = m_regions.try_get(static_cast<int64_t>(packed));
    if (!region) return std::nullopt;
    const int lx = world_x - region->x0;
    const int lz = world_z - region->z0;
    if (in_network) {
        const size_t i = net_index(lx, world_y, lz);
        if (get_bit(region->net, i)) return get_bit(region->water, i) ? Cave_Kind::Water : Cave_Kind::Air;
    }
    if (in_sealed) {
        const size_t i = sealed_index(lx, world_y, lz);
        if (get_bit(region->sealed, i)) return get_bit(region->flood, i) ? Cave_Kind::Sealed_Flooded : Cave_Kind::Sealed_Dry;
    }
    return Cave_Kind::None;
}

Cave_Kind Cave_Network::kind_at(int world_x, int world_y, int world_z) const {
    const bool in_network = world_y >= kNetworkMinY && world_y <= kNetworkMaxY;
    const bool in_sealed = world_y >= kSealedMinY && world_y <= kSealedMaxY;
    if (!in_network && !in_sealed) return Cave_Kind::None;
    if(m_terrain_revision==9 && v9_point_queries() && t_addressed_column.owner==m_id &&
       t_addressed_column.x==world_x && t_addressed_column.z==world_z)
        return t_addressed_column.kinds[size_t(world_y-kSealedMinY)];
    if(lazy_tiles()){
        const int tx=floordiv(world_x,kFp32Tile),tz=floordiv(world_z,kFp32Tile);
        static const bool adaptive_points=[]{
            const char* value=std::getenv("OPTICRAFT_WORLDGEN_V9_DIRECT_POINTS");
            return !value||value[0]!='0';
        }();
        if(m_terrain_revision==9&&v9_point_queries()&&adaptive_points){
            if(const auto tile=fp32_tile(tx,tz,true))
                return tile->get(uint32_t(world_x)&31u,world_y,uint32_t(world_z)&31u);
            struct Demand {uint64_t owner=0;int x=0,z=0;unsigned count=0;};
            static thread_local Demand demand;
            if(demand.owner!=m_id||demand.x!=tx||demand.z!=tz)demand={m_id,tx,tz,0};
            // Repeated point demand promotes to the existing complete bitmap.
            // Sparse cross-tile queries do not force full-height rasterization.
            if(++demand.count<256)return addressed_kind_at(world_x,world_y,world_z);
        }
        const auto t=fp32_tile(tx,tz,false,true);
        return t->get(uint32_t(world_x)&31u,world_y,uint32_t(world_z)&31u);
    }

    const int rx = floordiv(world_x, kRegion);
    const int rz = floordiv(world_z, kRegion);

    // Последний регион каждого потока: большинство вызовов идёт внутри одного региона.
    struct Last_Region {
        uint64_t owner = 0;
        int rx = 0, rz = 0;
        std::weak_ptr<const Region> region;
    };
    thread_local Last_Region last;
    auto region = last.owner == m_id && last.rx == rx && last.rz == rz
        ? last.region.lock() : std::shared_ptr<const Region>{};
    if (!region) {
        region = fetch_region(rx, rz);
        last.region = region;
        last.owner = m_id;
        last.rx = rx;
        last.rz = rz;
    }
    const Region& r = *region;
    const int lx = world_x - r.x0;
    const int lz = world_z - r.z0;

    if (in_network) {
        const size_t i = net_index(lx, world_y, lz);
        if (get_bit(r.net, i)) return get_bit(r.water, i) ? Cave_Kind::Water : Cave_Kind::Air;
    }
    if (in_sealed) {
        const size_t i = sealed_index(lx, world_y, lz);
        if (get_bit(r.sealed, i)) return get_bit(r.flood, i) ? Cave_Kind::Sealed_Flooded : Cave_Kind::Sealed_Dry;
    }
    return Cave_Kind::None;
}

void Cave_Network::stamp_chunk_kinds(int chunk_x,int chunk_z,int first_y,Cave_Kind* out) const {
    constexpr int side=32,layer=side*side;
    static_assert(kRegion%side==0);
    const int lo=std::max(first_y,kSealedMinY);
    const int hi=std::min(first_y+side-1,kNetworkMaxY);
    if(lo>hi)return;
    if(lazy_tiles()){
        const auto tile=fp32_tile(chunk_x,chunk_z);
        if(tile->rows.empty())return;
        for(int y=lo;y<=hi;++y)for(int z=0;z<side;++z){
            const auto r=tile->rows[size_t(y-kSealedMinY)*side+z];
            auto* row=out+(y-first_y)*layer+z*side;
            for(uint32_t mask=r.carved;mask;mask&=mask-1){
                const auto x=std::countr_zero(mask);
                const bool wet=(r.wet>>x)&1u;
                row[x]=y>=kNetworkMinY?(wet?Cave_Kind::Water:Cave_Kind::Air)
                                     :(wet?Cave_Kind::Sealed_Flooded:Cave_Kind::Sealed_Dry);
            }
        }
        return;
    }
    const int wx=chunk_x*side,wz=chunk_z*side;
    const auto region=fetch_region(floordiv(wx,kRegion),floordiv(wz,kRegion));
    const int lx=wx-region->x0,lz=wz-region->z0;
    // A 32-voxel row is an aligned half of a single region mask word.
    const unsigned shift=unsigned(lx)&63u;
    for(int y=lo;y<=hi;++y)for(int z=0;z<side;++z){
        uint32_t net=0, water=0, sealed=0, flood=0;
        if(y>=kNetworkMinY && y<=kNetworkMaxY){
            const size_t w=net_index(lx,y,lz+z)>>6;
            net=uint32_t(region->net[w]>>shift);
            if(net)water=uint32_t(region->water[w]>>shift);
        }
        if(y>=kSealedMinY && y<=kSealedMaxY){
            const size_t w=sealed_index(lx,y,lz+z)>>6;
            sealed=uint32_t(region->sealed[w]>>shift)&~net;
            if(sealed)flood=uint32_t(region->flood[w]>>shift);
        }
        auto* row=out+(y-first_y)*layer+z*side;
        for(uint32_t active=net|sealed;active;active&=active-1){
            const unsigned x=std::countr_zero(active);
            const uint32_t bit=uint32_t(1)<<x;
            row[x]=(net&bit)?((water&bit)?Cave_Kind::Water:Cave_Kind::Air)
                            :((flood&bit)?Cave_Kind::Sealed_Flooded:Cave_Kind::Sealed_Dry);
        }
    }
}

void Cave_Network::stamp_material_rows(int chunk_x,int chunk_z,int first_y,Material_Row* rows) const {
    constexpr int side=32;
    static_assert(kRegion%side==0 && sizeof(Material_Row)==8);
    const int lo=std::max(first_y,kSealedMinY);
    const int hi=std::min(first_y+side-1,kNetworkMaxY);
    if(lo>hi)return;
    if(lazy_tiles()){
        const auto tile=fp32_tile(chunk_x,chunk_z);
        if(tile->rows.empty())return;
        const size_t n=size_t(hi-lo+1)*side;
        std::copy_n(tile->rows.data()+size_t(lo-kSealedMinY)*side,n,rows+size_t(lo-first_y)*side);
        return;
    }
    const int wx=chunk_x*side,wz=chunk_z*side;
    const auto region=fetch_region(floordiv(wx,kRegion),floordiv(wz,kRegion));
    const int lx=wx-region->x0,lz=wz-region->z0;
    const unsigned shift=unsigned(lx)&63u;
    for(int y=lo;y<=hi;++y)for(int z=0;z<side;++z){
        uint32_t net=0,water=0,sealed=0,flood=0;
        if(y>=kNetworkMinY && y<=kNetworkMaxY){
            const size_t word=net_index(lx,y,lz+z)>>6;
            net=uint32_t(region->net[word]>>shift);
            if(net)water=uint32_t(region->water[word]>>shift);
        }
        if(y>=kSealedMinY && y<=kSealedMaxY){
            const size_t word=sealed_index(lx,y,lz+z)>>6;
            sealed=uint32_t(region->sealed[word]>>shift)&~net;
            if(sealed)flood=uint32_t(region->flood[word]>>shift);
        }
        rows[(y-first_y)*side+z]={net|sealed,(net&water)|(sealed&flood)};
    }
}

void Cave_Network::stamp_material_rows_slice(int tx,int tz,int first_y,Material_Row* rows) const {
    static const bool slice=[]{
        const char* value=std::getenv("OPTICRAFT_WORLDGEN_V9_CAVE_SLICE");
        return !value||value[0]!='0';
    }();
    if(m_terrain_revision!=9 || !slice){
        stamp_material_rows(tx,tz,first_y,rows);
        return;
    }
    constexpr int side=kFp32Tile;
    const int lo=std::max(first_y,kSealedMinY),hi=std::min(first_y+side-1,kNetworkMaxY);
    if(lo>hi)return;
    auto* output=rows+size_t(lo-first_y)*side;
    if(const auto tile=fp32_tile(tx,tz,true)){
        if(!tile->rows.empty())std::copy_n(tile->rows.data()+size_t(lo-kSealedMinY)*side,size_t(hi-lo+1)*side,output);
        return;
    }
    // Leave the full-tile cache untouched. A single-section request must
    // not pre-carve unused Y bands or publish a partial bitmap as complete.
    const auto plan=addressed_plan(tx,tz);
    raster_fp32_rows(plan->tiles[0],tx*side,tz*side,lo,hi,output);
}

void Cave_Network::fill_column_kinds(int world_x, int world_z, int first_y, int count,
                                     Cave_Kind* out, size_t y_stride) const {
    if (!out || count <= 0 || y_stride == 0) return;

    const int last_y = first_y + count - 1;
    if (last_y < kSealedMinY || first_y > kNetworkMaxY) {
        for (int i = 0; i < count; ++i) out[static_cast<size_t>(i) * y_stride] = Cave_Kind::None;
        return;
    }

    if(lazy_tiles()){
        const int tx=floordiv(world_x,kFp32Tile),tz=floordiv(world_z,kFp32Tile);
        std::shared_ptr<const Fp32_Tile> tile;
        if(m_terrain_revision==9 && v9_point_queries()){
            tile=fp32_tile(tx,tz,true);
            if(!tile){
                auto& last=t_addressed_column;
                if(last.owner!=m_id||last.x!=world_x||last.z!=world_z){
                    last.owner=0;
                    fill_addressed_column(world_x,world_z,last.kinds.data());
                    last.x=world_x;last.z=world_z;last.owner=m_id;
                }
                for(int i=0;i<count;++i){
                    const int y=first_y+i;
                    out[size_t(i)*y_stride]=(y>=kSealedMinY&&y<=kNetworkMaxY)
                        ?last.kinds[size_t(y-kSealedMinY)]:Cave_Kind::None;
                }
                return;
            }
        }else tile=fp32_tile(tx,tz,false,true);
        const int lx=uint32_t(world_x)&31u,lz=uint32_t(world_z)&31u;
        for(int i=0;i<count;++i)out[size_t(i)*y_stride]=tile->get(lx,first_y+i,lz);
        return;
    }

    const int rx = floordiv(world_x, kRegion);
    const int rz = floordiv(world_z, kRegion);
    struct Last_Region {
        uint64_t owner = 0;
        int rx = 0, rz = 0;
        std::weak_ptr<const Region> region;
    };
    thread_local Last_Region last;
    auto region = last.owner == m_id && last.rx == rx && last.rz == rz
        ? last.region.lock() : std::shared_ptr<const Region>{};
    if (!region) {
        region = fetch_region(rx, rz);
        last.region = region;
        last.owner = m_id;
        last.rx = rx;
        last.rz = rz;
    }

    const Region& r = *region;
    const int lx = world_x - r.x0;
    const int lz = world_z - r.z0;
    const size_t xz = static_cast<size_t>(lz) * kRegion + lx;
    const size_t net_xz = xz;
    const size_t sealed_xz = xz;
    const size_t net_y_stride = static_cast<size_t>(kRegion) * kRegion;
    const size_t sealed_y_stride = net_y_stride;

    for (int i = 0; i < count; ++i) {
        const int y = first_y + i;
        Cave_Kind result = Cave_Kind::None;
        if (y >= kNetworkMinY && y <= kNetworkMaxY) {
            const size_t index = static_cast<size_t>(y - kNetworkMinY) * net_y_stride + net_xz;
            const uint64_t bit = uint64_t{1} << (index & 63);
            const uint64_t word = r.net[index >> 6];
            if (word & bit) {
                result = (r.water[index >> 6] & bit) ? Cave_Kind::Water : Cave_Kind::Air;
            }
        }
        if (result == Cave_Kind::None && y >= kSealedMinY && y <= kSealedMaxY) {
            const size_t index = static_cast<size_t>(y - kSealedMinY) * sealed_y_stride + sealed_xz;
            const uint64_t bit = uint64_t{1} << (index & 63);
            const uint64_t word = r.sealed[index >> 6];
            if (word & bit) {
                result = (r.flood[index >> 6] & bit) ? Cave_Kind::Sealed_Flooded : Cave_Kind::Sealed_Dry;
            }
        }
        out[static_cast<size_t>(i) * y_stride] = result;
    }
}



namespace {
int64_t cave_region_key(int rx,int rz) {
    return std::bit_cast<int64_t>((uint64_t(uint32_t(rx))<<32)|uint32_t(rz));
}
}
bool Cave_Network::gpu_stamp_region_ready_at(int world_x,int world_z) const {
    return m_gpu_stamps.is_ready(cave_region_key(floordiv(world_x,kRegion),floordiv(world_z,kRegion)));
}
std::shared_ptr<const Gpu_Cave_Dispatch::RegionStamps> Cave_Network::fetch_gpu_stamps(int rx,int rz) const {
    return m_gpu_stamps.get(cave_region_key(rx,rz),kGpuStampCacheRegions,[&] {
        auto bins=std::make_shared<Gpu_Cave_Dispatch::RegionStamps>();
        Region region;
        region.rx=rx;region.rz=rz;region.x0=rx*kRegion;region.z0=rz*kRegion;
        Builder builder(m_height,m_seed,static_cast<OpenSimplexEnv*>(m_env),
                        static_cast<OpenSimplexGradients*>(m_grad),region,m_sea_level,bins.get());
        builder.build();
        return bins;
    });
}
bool Cave_Network::export_gpu_tables(Gpu_Cave_Dispatch::Tables& out) const {
    if(!m_env || !m_grad) return false;
    auto* env=static_cast<OpenSimplexEnv*>(m_env);
    auto* grad=static_cast<OpenSimplexGradients*>(m_grad);
    if(!env->LOOKUP_2D || !grad->perm || !grad->permGrad2) return false;
    for(size_t i=0;i<2048;++i) {
        const int v=grad->perm[i]; if(v<0 || v>=2048) return false;
        out.permutation[i]=v;
        out.gradient[i]={float(grad->permGrad2[i].dx),float(grad->permGrad2[i].dy),0,0};
    }
    for(size_t i=0;i<32;++i) {
        const auto* c=env->LOOKUP_2D[i];if(!c) return false;
        out.lattice[i]={float(c->dx),float(c->dy),0,0,c->xsv,c->ysv,0,0};
    }
    return true;
}
bool Cave_Network::export_gpu_cave_batch(std::span<const Gpu_Cave_Dispatch::Coord> coords,Gpu_Cave_Dispatch::Batch& out) const {
    if(m_terrain_revision==9)return false; // V9 authoritative CPU masks, like the material hybrid contract.
    using D=Gpu_Cave_Dispatch;
    if(coords.empty() || coords.size()>D::max_columns) return false;
    D::Batch b;
    for(const auto& c:coords) {
        D::Push p;
        if(!D::make(c.x,c.z,m_sea_level,p)) return false;
        for(const auto& prev:b.columns) if(prev.origin_x==p.origin_x && prev.origin_z==p.origin_z) return false;
        b.columns.push_back({p.origin_x,p.origin_z,p.sea,0,0});
    }
    if(!export_gpu_tables(b.tables)) return false;
    b.heights.reserve(coords.size()*D::halo*D::halo);
    for(auto& c:b.columns) {
        const int rx=floordiv(c.origin_x,kRegion),rz=floordiv(c.origin_z,kRegion);
        auto bins=fetch_gpu_stamps(rx,rz);
        const auto& bin=bins->bins[((c.origin_z-rz*kRegion)/32)*8+(c.origin_x-rx*kRegion)/32];
        if(bin.size()>D::max_stamps) return false;
        c.first_stamp=static_cast<uint32_t>(b.stamps.size());c.count=static_cast<uint32_t>(bin.size());
        b.carve_groups=std::max(b.carve_groups,c.count);
        b.stamps.insert(b.stamps.end(),bin.begin(),bin.end());
        for(int z=0;z<D::halo;++z) for(int x=0;x<D::halo;++x)
            b.heights.push_back(m_height(c.origin_x+x-1,c.origin_z+z-1));
    }
    if(!b.valid()) return false;
    out=std::move(b);return true;
}
bool Cave_Network::export_gpu_cave_packet(int chunk_x,int chunk_z,Gpu_Cave_Dispatch::Packet& out) const {
    using D=Gpu_Cave_Dispatch;
    const D::Coord c{chunk_x,chunk_z};D::Batch batch;
    if(!export_gpu_cave_batch(std::span(&c,1),batch)) return false;
    const auto& col=batch.columns[0];D::Packet p;
    p.push={col.origin_x,col.origin_z,col.sea,col.count};p.tables=batch.tables;
    std::copy(batch.heights.begin(),batch.heights.end(),p.heights.begin());
    p.stamps=std::move(batch.stamps);out=std::move(p);return true;
}

void Cave_Network::trace_cache_usage() const {
    if(!Mesh_Trace::on())return;
    const auto trace=[](int kind,const auto& cache){
        const auto u=cache.try_usage();
        Mesh_Trace::event("org_generation_cache",kind,u?u->ready:0,u?u->pending:0,u?u->payload_bytes:0,bool(u),0);
    };
    trace(3,m_regions);trace(4,m_gpu_stamps);trace(5,m_fp32_tiles);trace(6,m_fp32_stamps);trace(7,m_fp32_halo);
}
