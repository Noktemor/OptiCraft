#include "world/generation/River_Network.h"
#include "world/generation/River_Lattice_Height_Rows.h"
#include "world/generation/River_Unvisited_Rows.h"
#include "world/generation/River_Seed_Rows.h"
#include "world/generation/River_Basin_Seed_Mask.h"
#include "world/generation/River_Normalize_Anchor_Rect.h"
#include "world/generation/River_Min_Queue.h"
#include "world/generation/River_Small_Min_Queue.h"
#include "utils/profiling/Mesh_Trace.h"
#include "world/generation/River_FP32.h"

#include "OpenSimplex2S.h"

#include <algorithm>
#include <type_traits>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <queue>
#include <utility>
#include <vector>

namespace {

constexpr int kRegion = River_Network::kRegion;
constexpr int kMargin = River_Network::kMargin;
constexpr int kWin = kRegion + 2 * kMargin;     // сторона окна региона, колонок
constexpr int kCoarse = 4;                       // шаг грубой сетки высот
constexpr int kCoarseN = kWin / kCoarse + 1;     // точек грубой сетки на сторону
constexpr int kCacheRegions = 32;

// Сглаживание рельефа перед стеканием воды: убирает микровпадины, на которых вода застревала бы.
constexpr int kSmoothRadius = 2;

// Водосбор (число колонок, стекающих через клетку), с которого начинается река.
constexpr int kRiverArea = 400;
// С этого водосбора река становится шире (захватывает соседей).
constexpr int kWideArea = 1600;
// Глубина озера растёт логарифмически от притока: на каждое удвоение притока (сверх kRiverArea).
constexpr double kLakeDepthPerDoubling = 1.5;

constexpr int kFallMin = 3;                      // перепад уровня воды для водопада
constexpr int kFallReach = 4;                    // радиус поиска нижней клетки русла

inline int floordiv(int a, int b) {
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

inline int64_t region_key(int rx, int rz) {
    return std::bit_cast<int64_t>((uint64_t(uint32_t(rx)) << 32) | uint32_t(rz));
}

constexpr int kNeighborDx[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
constexpr int kNeighborDz[8] = {-1, -1, -1, 0, 0, 1, 1, 1};

// The priority-flood is a monotone shortest-path style process: every newly pushed
// filled height is max(smooth[cell], popped_height), and can never be below the last
// popped height. A radix heap exploits that property and avoids O(log N) heap work for
// each of ~590k cells. It preserves std::pair<double,int> order exactly: numeric height
// first, cell index second (including treating -0.0 and +0.0 as equal, like double ==).
using River_Detail::Index_Bitset_Min_Queue;

class Monotone_Double_Queue {
public:
    explicit Monotone_Double_Queue(const std::vector<double>& values)
        : m_values(values), m_zero(values.size()) {}

    void set_initial_floor(double value) {
        // Seed cells are inserted before the flood begins and their heights are not
        // monotonic in scan order. Start at their minimum to keep the radix invariant.
        m_last = sortable_key(value);
    }

    void reserve(size_t count) {
        // Buckets are re-used on every redistribution. Reserving the top buckets avoids
        // large reallocations for the bulk of entries, while the zero-key set is bit-packed.
        m_buckets[64].reserve(count / 8);
        m_buckets[63].reserve(count / 8);
    }

    bool empty() const { return m_size == 0; }

    void push(int index) {
        const uint64_t key = sortable_key(m_values[static_cast<size_t>(index)]);
        // With a valid priority flood, keys never go below m_last after seeding. Keep
        // a defensive fallback should a future update violate that invariant.
        if (key < m_last) {
            m_last = key;
            redistribute_all();
        }
        push_with_key(index, key);
        ++m_size;
    }

    int pop_min() {
        if (m_zero.empty()) refill_zero();
        const int result = m_zero.pop_min();
        --m_size;
        return result;
    }

private:
    static uint64_t sortable_key(double value) {
        if (value == 0.0) value = 0.0; // coalesce negative zero to match pair<double,int>
        const uint64_t bits = std::bit_cast<uint64_t>(value);
        return (bits & (uint64_t{1} << 63)) ? ~bits : (bits ^ (uint64_t{1} << 63));
    }

    static unsigned bucket_for(uint64_t diff) {
        return std::bit_width(diff); // 0 for equal keys; 1..64 otherwise
    }

    void push_with_key(int index, uint64_t key) {
        const unsigned bucket = bucket_for(key ^ m_last);
        if (bucket == 0) {
            m_zero.push(index);
        } else {
            m_buckets[bucket].push_back(index);
            m_occupied |= uint64_t{1} << (bucket - 1);
        }
    }

    void refill_zero() {
        // Each bit represents one nonempty nonzero radix bucket.
        if (!m_occupied) return;
        const size_t bucket = std::countr_zero(m_occupied) + 1;
        auto& source = m_buckets[bucket];

        uint64_t next = UINT64_MAX;
        for (const int index : source)
            next = std::min(next, sortable_key(m_values[static_cast<size_t>(index)]));
        m_last = next;

        // Lowering the differing radix bit redistributes every element into
        // a strictly smaller bucket, so the source vector stays stable.
        m_occupied &= ~(uint64_t{1} << (bucket - 1));
        for (const int index : source)
            push_with_key(index, sortable_key(m_values[static_cast<size_t>(index)]));
        source.clear();
    }

    void redistribute_all() {
        // Unreachable in normal priority flood. Preserve correctness if a future terrain
        // rule violates monotonicity; this path is not taken by valid terrain inputs.
        std::vector<int> all;
        for (auto& bucket : m_buckets) {
            all.insert(all.end(), bucket.begin(), bucket.end());
            bucket.clear();
        }
        m_occupied = 0;
        while (!m_zero.empty()) all.push_back(m_zero.pop_min());
        for (const int index : all)
            push_with_key(index, sortable_key(m_values[static_cast<size_t>(index)]));
    }

    const std::vector<double>& m_values;
    Index_Bitset_Min_Queue<false> m_zero;
    std::array<std::vector<int>,65> m_buckets;
    uint64_t m_occupied = 0;
    uint64_t m_last = 0;
    size_t m_size = 0;
};
// A 5x5 box filter over integer heights has an integer numerator. For FP32
// rivers in the normal world range, converting it to sum*0.04f is strictly
// increasing (and cannot merge two different numerators). Bucket by numerator
// while keeping the original ascending cell-index tie break, avoid redistributing
// the same entries through the floating-point radix heap.
template<bool CacheWord,class LinkWord=int,class RankWord=int,bool Small=false> class Integral_Flood_Queue {
    static constexpr LinkWord none=LinkWord(-1);
public:
    static constexpr bool small=Small;
    int current_level()const noexcept{return m_level;}
    Integral_Flood_Queue(const std::vector<RankWord>& levels,int range,
                         std::vector<LinkWord>* headStorage=nullptr,std::vector<LinkWord>* nextStorage=nullptr)
        :m_levels(levels),m_head(headStorage?std::move(*headStorage):std::vector<LinkWord>{}),
         m_next(nextStorage?std::move(*nextStorage):std::vector<LinkWord>{}),
         m_pending(size_t(range)+1),m_current(levels.size()),
         m_headStorage(headStorage),m_nextStorage(nextStorage) {
        m_head.assign(size_t(range)+1,none);
        // A node's link is written by push before any bucket can follow it.
        m_next.resize(levels.size());
    }
    ~Integral_Flood_Queue(){
        if(m_headStorage)*m_headStorage=std::move(m_head);
        if(m_nextStorage)*m_nextStorage=std::move(m_next);
    }
    Integral_Flood_Queue(const Integral_Flood_Queue&)=delete;
    Integral_Flood_Queue& operator=(const Integral_Flood_Queue&)=delete;
    void reserve(size_t) {}
    void set_initial_floor(double) {}
    bool empty() const {return m_size==0;}
    void push(int k) { push_with_level(k,m_levels[size_t(k)]); }
    void push_with_level(int k,int key) {
        if(key==m_level) m_current.push(k);
        else {
            LinkWord& head=m_head[size_t(key)];
            if(head==none)m_pending.push(key);
            m_next[size_t(k)]=head;
            head=LinkWord(k);
        }
        ++m_size;
    }
    int pop_min() {
        if(m_current.empty()){
            m_level=m_pending.pop_min();
            for(LinkWord k=m_head[size_t(m_level)];k!=none;k=m_next[size_t(k)])m_current.push(int(k));
            m_head[size_t(m_level)]=none;
        }
        --m_size;
        return m_current.pop_min();
    }
private:
    const std::vector<RankWord>& m_levels;
    std::vector<LinkWord> m_head,m_next;
    using Queue=std::conditional_t<Small,River_Detail::Small_Index_Min_Queue,Index_Bitset_Min_Queue<CacheWord>>;
    Queue m_pending,m_current;
    std::vector<LinkWord>* m_headStorage=nullptr;
    std::vector<LinkWord>* m_nextStorage=nullptr;
    int m_level=0;
    size_t m_size=0;
};

// The drainage solve is regional; its immutable interior descriptor is not
// a 256² block-column raster. A local tile uses the same graph and six-block
// channel halo, including segments crossing its borders.
constexpr int kLatticeHalo=6;
constexpr int kLatticeMin=(kMargin-kLatticeHalo)/kCoarse-2;
constexpr int kLatticeMax=(kMargin+kRegion+kLatticeHalo)/kCoarse+2;
constexpr int kLatticeSide=kLatticeMax-kLatticeMin+1;
static_assert(kLatticeMin>=0 && kLatticeMax<kCoarseN);
struct Lattice_Plan {
    struct Cell {int ground=0, lake=INT32_MIN; int8_t dx=0,dz=0;uint8_t stream=0;};
    std::array<Cell,kLatticeSide*kLatticeSide> cells{};
    int sea=0;
    bool safeHeightRows=false;
    const Cell& at(int x,int z) const {
        return cells[size_t(z-kLatticeMin)*kLatticeSide+x-kLatticeMin];
    }
    int top(int x,int z)const {
        constexpr int step=kCoarse;
        const int ix=x/step,iz=z/step,dx=x%step,dz=z%step;
        const int a=at(ix,iz).ground*(step-dx)+at(ix+1,iz).ground*dx;
        const int b=at(ix,iz+1).ground*(step-dx)+at(ix+1,iz+1).ground*dx;
        return floordiv(a*(step-dz)+b*dz+step*step/2,step*step);
    }
    template<int Width>
    std::array<River_Network::Column,Width*Width> paint(int local_x,int local_z) const {
        static_assert(Width==1||Width==32);
        constexpr int halo=kLatticeHalo,step=kCoarse,paint=Width+2*halo;
        const int ox0=kMargin+local_x-halo,oz0=kMargin+local_z-halo;
        static const bool fastPaint=[]{const char* v=std::getenv("OPTICRAFT_RIVER_FAST_LATTICE_PAINT");return !v||v[0]!='0';}();
        const bool fast=fastPaint&&safeHeightRows;
        const auto groundAt=[&](int x,int z){return at(x,z).ground;};
        if(fast){
            // The original segment iterator is the complete channel source
            // domain. If none of its cells has a stream, the channel grid
            // is empty everywhere, even in the waterfall halo. Lakes are
            // still evaluated against every exact inner ground sample.
            bool streams=false;
            for(int z=oz0/step-2;!streams&&z<=(oz0+paint)/step+2;++z)
                for(int x=ox0/step-2;x<=(ox0+paint)/step+2;++x)
                    if(at(x,z).stream){streams=true;break;}
            if(!streams){
                std::array<int,Width*Width> inner;
                river_lattice_height_rows<Width>(inner,ox0+halo,oz0+halo,groundAt);
                std::array<River_Network::Column,Width*Width> out{};
                for(int z=0;z<Width;++z)for(int x=0;x<Width;++x){
                    const size_t index=z*Width+x;auto& c=out[index];const int ground=inner[index];c.top=ground;
                    if(ground<=sea)continue;
                    const int nx=(ox0+halo+x+step/2)/step,nz=(oz0+halo+z+step/2)/step;
                    const int lake=at(nx,nz).lake;
                    if(lake>=ground){c.river=true;c.lake=true;c.water=lake;c.bed=ground-2;}
                }
                return out;
            }
        }
        std::array<int,paint*paint> heights,channel,low_x;
        channel.fill(INT32_MIN);
        if(fast)river_lattice_height_rows<paint>(heights,ox0,oz0,groundAt);
        else for(int z=0;z<paint;++z)for(int x=0;x<paint;++x)
            heights[z*paint+x]=top(ox0+x,oz0+z);
        unsigned channels=0;
        std::array<bool,paint> channelRows{};
        for(int z=oz0/step-2;z<=(oz0+paint)/step+2;++z)
            for(int x=ox0/step-2;x<=(ox0+paint)/step+2;++x){
                const auto& cell=at(x,z);
                if(!cell.stream)continue;
                const int x0=x*step-ox0,z0=z*step-oz0;
                const int dx=cell.dx*step,dz=cell.dz*step,len2=dx*dx+dz*dz;
                const int dist100=cell.stream==2?156:64;
                for(int zz=std::max(0,std::min(z0,z0+dz)-2);zz<=std::min(paint-1,std::max(z0,z0+dz)+2);++zz)
                    for(int xx=std::max(0,std::min(x0,x0+dx)-2);xx<=std::min(paint-1,std::max(x0,x0+dx)+2);++xx){
                        const int ox=xx-x0,oz=zz-z0,dot=ox*dx+oz*dz;
                        const int ax=dot<0?ox:ox-dx,az=dot<0?oz:oz-dz,cross=ox*dz-oz*dx;
                        if(dot<0||dot>len2){if(100*(ax*ax+az*az)>dist100)continue;}
                        else if(100*cross*cross>dist100*len2)continue;
                        const int index=zz*paint+xx,ground=heights[index];
                        if(ground<=sea)continue;
                        if(channel[index]==INT32_MIN)++channels;
                        channel[index]=ground-1;channelRows[zz]=true;
                    }
            }
        // Only river cells read the local 13x13 low-water neighborhood.
        // Same separable minimum as the full raster: omitted rows are +inf.
        if(channels){
            low_x.fill(INT32_MAX);
            std::array<int,paint> deque{};
            for(int z=0;z<paint;++z){
                if(!channelRows[z])continue;
                auto value=[&](int i){const int v=channel[z*paint+i];return v==INT32_MIN?INT32_MAX:v;};
                int h=0,t=0;
                for(int x=0;x<paint;++x){
                    while(h<t&&deque[h]<x-2*halo)++h;
                    while(h<t&&value(deque[t-1])>=value(x))--t;
                    deque[t++]=x;
                    if(x>=halo)low_x[z*paint+x-halo]=value(deque[h]);
                }
            }
        }
        std::array<River_Network::Column,Width*Width> out{};
        for(int z=halo;z<halo+Width;++z)for(int x=halo;x<halo+Width;++x){
            const int index=z*paint+x,ground=heights[index];
            auto& c=out[(z-halo)*Width+x-halo];c.top=ground;
            if(ground<=sea)continue;
            const int nx=(ox0+x+step/2)/step,nz=(oz0+z+step/2)/step;
            const int lake=at(nx,nz).lake;
            if(lake>=ground){c.river=true;c.lake=true;c.water=lake;c.bed=ground-2;}
            else if(channel[index]!=INT32_MIN){
                c.river=true;c.water=channel[index];c.bed=c.water-2;
                int lowest=INT32_MAX;
                for(int zz=z-halo;zz<=z+halo;++zz)lowest=std::min(lowest,low_x[zz*paint+x]);
                if(c.water-lowest>=kFallMin+1){c.fall=lowest;c.bed=lowest-2;}
            }
        }
        return out;
    }
};
using Lattice_Tile=std::array<River_Network::Column,32*32>;
} // namespace

struct River_Network::Region {
    int x0 = 0;   // мировой X левого края региона
    int z0 = 0;   // мировой Z верхнего края региона
    Gpu_River_Dispatch::CompactPacket compact;
    std::vector<Column> cols;   // kRegion * kRegion, строка за строкой по Z
    // A core proved below sea cannot publish any channel/lake/fall. Its
    // terrain top is represented exactly by the same integer interpolant.
    std::vector<int> dry_anchors;
    std::unique_ptr<const Lattice_Plan> lattice;
    mutable Region_Cache<Lattice_Tile,true> tiles;
    size_t cache_payload_bytes()const noexcept {
        return sizeof(*this)+compact.coarse.capacity()*sizeof(int32_t)+compact.graph.capacity()*sizeof(uint32_t)
            +cols.capacity()*sizeof(Column)+dry_anchors.capacity()*sizeof(int)+(lattice?sizeof(Lattice_Plan):0);
    }
    inline static std::atomic<uint64_t> next_tile_owner{1};
    const uint64_t tile_owner=next_tile_owner.fetch_add(1,std::memory_order_relaxed);
    std::shared_ptr<const Lattice_Tile> get_tile(int tx,int tz,bool create) const {
        const int key=tz*8+tx;
        struct Last {uint64_t owner=0;int key=0;std::weak_ptr<const Lattice_Tile> tile;};
        static thread_local Last last;
        if(last.owner==tile_owner&&last.key==key)
            if(auto value=last.tile.lock())return value;
        auto value=create?tiles.get(key,16,[&]{
            return std::make_shared<Lattice_Tile>(lattice->paint<32>(tx*32,tz*32));
        }):tiles.try_get(key);
        if(value)last={tile_owner,key,value};
        return value;
    }
    std::shared_ptr<const Lattice_Tile> tile(int tx,int tz)const{return get_tile(tx,tz,true);}
    Column point_at(int x,int z)const {
        static const bool adaptive=[]{const char* v=std::getenv("OPTICRAFT_RIVER_ADAPTIVE_POINTS");return !v||v[0]!='0';}();
        if(!adaptive||!lattice)return at(x,z);
        const int tx=x/32,tz=z/32,key=tz*8+tx;
        const int local=(z%32)*32+x%32;
        if(auto cached=get_tile(tx,tz,false))return (*cached)[local];
        Column c{};c.top=lattice->top(kMargin+x,kMargin+z);
        if(c.top<=lattice->sea)return c;
        const int lake=lattice->at((kMargin+x+kCoarse/2)/kCoarse,
                                   (kMargin+z+kCoarse/2)/kCoarse).lake;
        if(lake>=c.top){c.river=true;c.lake=true;c.water=lake;c.bed=c.top-2;return c;}
        // Scattered point queries do not admit a 32x32 tile. Repeated wet
        // points promote the tile after a bounded number of direct paints.
        // The counters are worker-local hints; never authority, no tile pin.
        struct Probe {uint64_t owner=0;uint8_t count=0;};
        static thread_local std::array<Probe,64> probes{};
        auto& probe=probes[size_t(key)];
        if(probe.owner!=tile_owner)probe={tile_owner,0};
        if(probe.count<8)++probe.count;
        if(probe.count>=8){probe.count=0;return (*tile(tx,tz))[local];}
        return lattice->paint<1>(x,z)[0];
    }
    Column at(int x,int z)const {
        if(lattice){
            auto t=tile(x/32,z/32);
            return (*t)[(z%32)*32+x%32];
        }
        if(dry_anchors.empty())return cols[size_t(z)*kRegion+x];
        constexpr int step=kCoarse,core=kRegion/step+1;
        const int ix=x/step,iz=z/step,dx=x%step,dz=z%step,i=iz*core+ix;
        const int a=dry_anchors[i]*(step-dx)+dry_anchors[i+1]*dx;
        const int b=dry_anchors[i+core]*(step-dx)+dry_anchors[i+core+1]*dx;
        Column c{};
        c.top=floordiv(a*(step-dz)+b*dz+step*step/2,step*step);
        return c;
    }
    Column ready_point(int x,int z)const {
        if(!lattice)return at(x,z);
        const auto t=tiles.try_get((z/32)*8+x/32);
        if(t)return (*t)[(z%32)*32+x%32];
        // No tile is admitted by this ready-only probe. Dry and lake
        // points can be resolved without the temporary channel raster.
        Column c{};c.top=lattice->top(kMargin+x,kMargin+z);
        if(c.top<=lattice->sea)return c;
        const int lake=lattice->at((kMargin+x+kCoarse/2)/kCoarse,
                                   (kMargin+z+kCoarse/2)/kCoarse).lake;
        if(lake>=c.top){c.river=true;c.lake=true;c.water=lake;c.bed=c.top-2;return c;}
        return lattice->paint<1>(x,z)[0];
    }
};

namespace {
std::atomic<uint64_t> g_next_river_id{1};

// Последний использованный регион этого потока: соседние колонки почти всегда в одном регионе.
struct Last_Region {
    uint64_t owner = 0;
    int64_t key = 0;
    std::weak_ptr<const River_Network::Region> region;
};
thread_local Last_Region t_last_region;
} // namespace

River_Network::River_Network(uint32_t seed, Height_Fn height, int sea_level)
    : m_seed(seed), m_sea_level(sea_level), m_height(std::move(height)), m_id(g_next_river_id.fetch_add(1)) {
    m_env = initOpenSimplex();
    m_grad = newOpenSimplexGradients(static_cast<OpenSimplexEnv*>(m_env), static_cast<long>(seed ^ 0x5157u));
}

River_Network::~River_Network() {
    freeOpenSimplexGradients(static_cast<OpenSimplexGradients*>(m_grad));
    freeOpenSimplexEnv(static_cast<OpenSimplexEnv*>(m_env));
}

void River_Network::use_fp32_contract(bool enabled){
    if(m_fp32==enabled)return;
    clear_cache();m_id=g_next_river_id.fetch_add(1);m_fp32=enabled;
}

void River_Network::clear_cache() const {
    m_regions.clear();
    m_lattice_anchors.clear();
}

bool River_Network::region_ready_at(int world_x, int world_z) const {
    const int rx = floordiv(world_x, kRegion);
    const int rz = floordiv(world_z, kRegion);
    const uint64_t packed = (static_cast<uint64_t>(static_cast<uint32_t>(rx)) << 32) |
                            static_cast<uint32_t>(rz);
    return m_regions.is_ready(static_cast<int64_t>(packed));
}

bool River_Network::region_missing_for_height_prefetch(int rx,int rz) const {
    return m_regions.probe(region_key(rx,rz))==Region_Cache<Region>::Probe::Missing;
}

bool River_Network::region_ready_for_forecast(int rx,int rz)const{
    return m_regions.probe(region_key(rx,rz))==Region_Cache<Region>::Probe::Ready;
}

size_t River_Network::Anchor_Proof::segment(int wx,int wz,std::span<double> out,bool& copied) const noexcept{
    copied=false;
    if(out.empty())return 0;
    const int64_t dx=int64_t(wx)-x,dz=int64_t(wz)-z;
    if(dx<0||dz<0||dx%4||dz%4||dx/4>=193||dz/4>=193)return out.size();
    const int ix=int(dx/4),iz=int(dz/4),tx=ix/64,tz=iz/16;
    if(const auto& tile=tiles[size_t(tz)*4+tx]){
        const size_t n=std::min(out.size(),size_t(64-ix%64));
        std::copy_n(tile->h.data()+size_t(iz%16)*64+ix%64,n,out.data());copied=true;return n;
    }
    // Keep the old contiguous SIMD request if no later tile is available.
    for(int next=tx+1;next<4;++next)if(tiles[size_t(tz)*4+next])
        return std::min(out.size(),size_t(next*64-ix));
    return out.size();
}
River_Network::Anchor_Proof River_Network::ridge_anchor_proof(int x,int z)const{
    Anchor_Proof out;out.x=x;out.z=z;
    // Generic row functions may be fractional. Never treat a quantized
    // cache entry as an exact reference without the original contract.
    if(m_compact_watershed||!m_fp32||!m_lattice_hydrology||!m_height_rows_integral||x%256||z%64)return out;
    for(int tz=0;tz<13;++tz)for(int tx=0;tx<4;++tx)
        out.tiles[size_t(tz)*4+tx]=m_lattice_anchors.peek_ready(region_key(x/256+tx,z/64+tz));
    return out;
}

void River_Network::prewarm_region_at(int world_x, int world_z) const {
    (void)fetch_region(floordiv(world_x, kRegion), floordiv(world_z, kRegion));
}

std::shared_ptr<const River_Network::Region> River_Network::fetch_region(int rx, int rz) const {
    // Построение идёт без общего замка: см. Region_Cache.
    return m_regions.get(region_key(rx, rz), static_cast<size_t>(kCacheRegions),
                         [&]() { return build_region(rx, rz); });
}

// Гидрология окна региона:
//  1) рельеф (как раньше: грубая сетка + билинейная интерполяция);
//  2) сглаживание рельефа;
//  3) заполнение низин (priority-flood): каждая клетка получает «родителя» — соседа, куда стекает вода;
//     стоки — море и края окна;
//  4) водосбор: сколько колонок стекает через клетку;
//  5) низины, куда стекают реки, заполняются водой до уровня, который растёт с притоком — это озёра;
//  6) реки — клетки с большим водосбором; их уровень воды чуть ниже рельефа, поэтому русло идёт
//     по склону и не режет горы глубже нескольких блоков.
// Region-aligned coarse hydrology; keep a 256-block apron in all directions.
// Floods 193² lattice nodes instead of 768² blocks. Material columns still use
// the full-resolution height profile and channel polylines join node-to-node.
namespace {
struct Ground_Range_Miss {};
// One retained hydrology workspace per worker, rather than a persistent
// allocation for every template representation encountered across worlds.
// A nested build must never replace or borrow the parent's active storage.
struct Lattice_Scratch_Base {
    const void* type=nullptr;
    int kind=0;
    bool busy=false;
    size_t measuredBytes=0;
    virtual ~Lattice_Scratch_Base()=default;
};
thread_local std::unique_ptr<Lattice_Scratch_Base> latticeScratch;
}
std::shared_ptr<River_Network::Region> River_Network::build_lattice_region(int rx,int rz) const {
    static const bool packed=[]{const char* v=std::getenv("OPTICRAFT_RIVER_PACKED_FLOOD");return !v||v[0]!='0';}();
    static const bool compactGround=[]{const char* v=std::getenv("OPTICRAFT_RIVER_INTEGER_GROUND");return !v||v[0]!='0';}();
    const bool integerGround=compactGround&&(!m_height_rows||m_height_rows_integral)&&(!m_height_columns||m_height_columns_integral);
    static const bool normalized=[]{const char* v=std::getenv("OPTICRAFT_RIVER_NORMALIZED_GROUND");return !v||v[0]!='0';}();
    if(m_compact_watershed){
        const bool certified=(!m_height_rows||m_height_rows_integral)&&(!m_height_columns||m_height_columns_integral);
        if(!certified)return build_lattice_region_impl<true,false,false,32>(rx,rz);
        if(normalized&&m_integer_height_bounds){
            try{return build_lattice_region_impl<true,true,true,32>(rx,rz);}
            catch(const Ground_Range_Miss&){if(Mesh_Trace::on())Mesh_Trace::event("org_river_normalized_fallback",rx,rz);}
        }
        return build_lattice_region_impl<true,true,false,32>(rx,rz);
    }
    if(integerGround&&packed&&normalized&&m_integer_height_bounds){
        try{return build_lattice_region_impl<true,true,true>(rx,rz);}
        catch(const Ground_Range_Miss&){
            if(Mesh_Trace::on())Mesh_Trace::event("org_river_normalized_fallback",rx,rz);
        }
    }
    if(integerGround)return packed?build_lattice_region_impl<true,true>(rx,rz):build_lattice_region_impl<false,true>(rx,rz);
    return packed?build_lattice_region_impl<true,false>(rx,rz):build_lattice_region_impl<false,false>(rx,rz);
}
template<bool Packed,bool IntegerGround,bool Normalized,int Margin>
std::shared_ptr<River_Network::Region> River_Network::build_lattice_region_impl(int rx,int rz) const {
    using Clock=std::chrono::steady_clock;
    static const bool phaseTrace=Mesh_Trace::on()&&std::getenv("OPTICRAFT_WORLDGEN_PHASE_TRACE");
    const auto stamp=[](){return phaseTrace?Clock::now():Clock::time_point{};};
    const auto us=[](auto start)->int64_t{return phaseTrace?std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-start).count():0;};
    const auto startTime=stamp();
    constexpr int side=(kRegion+2*Margin)/kCoarse+1, count=side*side, step=kCoarse;
    static_assert(Margin==River_Network::kMargin||Margin==32);
    constexpr int halo=6, paint=kRegion+halo*2;
    using GroundWord=std::conditional_t<Normalized,uint16_t,std::conditional_t<IntegerGround,int32_t,double>>;
    const int groundBase=Normalized?m_integer_height_bounds->first:0;
    int minAnchor=INT32_MAX,maxAnchor=INT32_MIN;
    static const bool fastNormalize=[]{
        const char* v=std::getenv("OPTICRAFT_RIVER_NORMALIZE_RECT");return !v||v[0]!='0';
    }();
    const auto encode=[&](int v)->GroundWord{
        if constexpr(Normalized){
            minAnchor=std::min(minAnchor,v);maxAnchor=std::max(maxAnchor,v);
            // No signed overflow even for a broken externally supplied range.
            // Original sampled extrema are checked before reading this array.
            return uint16_t(uint32_t(v)-uint32_t(groundBase));
        }else return GroundWord(v);
    };
    auto r=std::make_shared<Region>(); r->x0=rx*kRegion;r->z0=rz*kRegion;
    const int wx=r->x0-Margin,wz=r->z0-Margin;
    const auto sample_row=[&](int xx,int zz,std::span<double> row){
        if(m_height_rows && m_height_rows(xx,zz,step,row))return;
        for(size_t i=0;i<row.size();++i)row[i]=m_height(xx+int(i)*step,zz);
    };
    static const bool shared_anchors=Margin==River_Network::kMargin&&[]{
        const char* env=std::getenv("OPTICRAFT_WORLDGEN_ANCHORS");
        return !env||env[0]!='0';
    }();
    constexpr int tw=Margin==River_Network::kMargin?64:8,th=Margin==River_Network::kMargin?16:8;
    static_assert((side-1)%tw==0 && (side-1)%th==0 &&
                  Margin%(tw*step)==0 && kRegion%(tw*step)==0 &&
                  Margin%(th*step)==0 && kRegion%(th*step)==0);
    static const bool intRows=[]{
        const char* v=std::getenv("OPTICRAFT_RIVER_INT_ANCHOR_ROWS");return !v||v[0]!='0';
    }();
    const bool directInt=intRows&&m_height_rows_integral&&bool(m_height_int_rows);
    const auto sample_ground_row=[&](int xx,int zz,std::span<GroundWord> row){
        if constexpr(Normalized){
            std::array<int32_t,side> integers;
            if(directInt&&m_height_int_rows(xx,zz,step,std::span<int32_t>(integers).first(row.size()))){
                if(fastNormalize)River_Detail::normalize_anchor_rect(integers.data(),row.size(),row.data(),
                    row.size(),row.size(),1,groundBase,minAnchor,maxAnchor);
                else for(size_t i=0;i<row.size();++i)row[i]=encode(integers[i]);
            }else{
                std::array<double,side> temp;
                sample_row(xx,zz,std::span<double>(temp).first(row.size()));
                for(size_t i=0;i<row.size();++i)row[i]=encode(int32_t(temp[i]));
            }
        }else if constexpr(IntegerGround){
            if(directInt&&m_height_int_rows(xx,zz,step,row))return;
            std::array<double,side> temp{};
            sample_row(xx,zz,std::span<double>(temp).first(row.size()));
            for(size_t i=0;i<row.size();++i)row[i]=int32_t(temp[i]);
        }else sample_row(xx,zz,row);
    };
    const auto anchorTile=[&](int xx,int zz){
        return m_lattice_anchors.get(region_key(xx/(tw*step),zz/(th*step)),256,[&]{
            auto out=std::make_shared<Anchor_Tile>();
            if(directInt&&m_height_int_rect&&m_height_int_rect(xx,zz,step,tw,th,out->h))return out;
            std::array<double,tw> row{};
            for(int z=0;z<th;++z){
                // Exact signed SIMD height stores or the immutable verified
                // GPU row can fill the final integer tile without a double roundtrip.
                if(directInt&&m_height_int_rows(xx,zz+z*step,step,std::span<int32_t>(out->h).subspan(z*tw,tw)))continue;
                sample_row(xx,zz+z*step,row);
                for(int x=0;x<tw;++x)out->h[z*tw+x]=int32_t(row[x]);
            }
            return out;
        });
    };
    static const bool dry_core=[]{
        const char* v=std::getenv("OPTICRAFT_RIVER_DRY_CORE");
        return !v||v[0]!='0';
    }();
    static const bool fusedCompactDry=Margin!=River_Network::kMargin&&[]{
        const char* v=std::getenv("OPTICRAFT_RIVER_COMPACT_FUSED_DRY");return !v||v[0]!='0';
    }();
    if(dry_core&&!fusedCompactDry){
        // The only writer of river/lake/fall data skips every ground<=sea.
        // Each published top is convex interpolation of these 65² anchors;
        // a dry certificate needs no 256-block apron (not even its samples).
        constexpr int core=kRegion/step+1;
        std::array<int,core*core> local;
        bool allSea=true;
        if(shared_anchors){
            // Preflight the four tiles the full solver would already need.
            // Wet regions stop on first above-sea tile; its samples are cached.
            static_assert(Margin!=River_Network::kMargin||(core-1==tw && tw%th==0));
            for(int dz=0;dz<core-1 && allSea;dz+=th){
                const auto tile=anchorTile(r->x0,r->z0+dz*step);
                if(*std::max_element(tile->h.begin(),tile->h.end())>m_sea_level){allSea=false;break;}
                for(int z=0;z<th;++z)std::copy_n(tile->h.data()+z*tw,tw,local.data()+(dz+z)*core);
            }
            // The interpolation touches the constant terminal row and column
            // exactly as the bulk solver, not an estimated basin boundary.
            if(allSea){
                std::array<double,core-1> terminal{};
                std::array<int32_t,core-1> verified{};
                const bool proof=directInt&&m_height_int_rect&&m_height_int_rect(r->x0+kRegion,r->z0,step,1,core-1,verified);
                const bool batched=!proof&&m_height_columns&&m_height_columns(r->x0+kRegion,r->z0,step,terminal);
                for(int z=0;z<core-1 && allSea;++z){
                    const int h=proof?verified[z]:batched?int(terminal[z]):m_height(r->x0+kRegion,r->z0+z*step);
                    local[z*core+core-1]=h;
                    allSea=h<=m_sea_level;
                }
            }
            if(allSea){
                std::array<double,core> row;
                sample_row(r->x0,r->z0+kRegion,row);
                for(int x=0;x<core;++x){
                    const int h=int(row[x]);local[(core-1)*core+x]=h;
                    allSea=allSea && h<=m_sea_level;
                }
            }
        }else{
            for(int z=0;z<core && allSea;++z){
                std::array<int32_t,core> ir{};
                std::array<double,core> row;
                const bool integers=Margin!=River_Network::kMargin&&directInt&&m_height_int_rows(r->x0,r->z0+z*step,step,ir);
                if(!integers)sample_row(r->x0,r->z0+z*step,row);
                for(int x=0;x<core;++x){
                    const int ground=integers?ir[x]:int(row[x]);
                    if(ground>m_sea_level){allSea=false;break;}
                    local[z*core+x]=ground;
                }
            }
        }
        if(allSea){
            r->dry_anchors.assign(local.begin(),local.end());
            if(phaseTrace)Mesh_Trace::event("org_river_total",rx,rz,us(startTime),1);
            return r;
        }
    }
    static const bool fusedExtrema=[]{const char* v=std::getenv("OPTICRAFT_RIVER_FUSED_EXTREMA");return !v||v[0]!='0';}();
    const auto heightBegin=stamp();
    using ParentWord=std::conditional_t<Packed,int8_t,int>;
    using AreaWord=std::conditional_t<Packed,uint16_t,int>;
    using BasinWord=std::conditional_t<Packed,uint16_t,int>;
    struct Basin{int bottom,spill,inflow=0;};
    struct Scratch: Lattice_Scratch_Base {
        // Integer-certified anchors never need a binary64 ground grid.
        // Keep the filled-field fallback double for other flood modes.
        std::vector<GroundWord> h;
        std::vector<double> filled;
        std::vector<ParentWord> parent;
        std::vector<AreaWord> area,order;
        std::vector<int> rank,lake_level,queue_head,queue_next;
        std::vector<uint16_t> rank16,groundRank16,queue_head16,queue_next16;
        std::vector<Basin> basins;
        std::vector<BasinWord> basin,open;
    };
    static int typeToken; // distinct address for each template specialization
    constexpr int kind=(Packed?4:0)+(IntegerGround?2:0)+(Normalized?1:0);
    static const bool reuseScratch=[]{const char* v=std::getenv("OPTICRAFT_RIVER_SCRATCH_REUSE");return !v||v[0]!='0';}();
    Scratch local;
    Scratch* cached=nullptr;
    if(reuseScratch&&(!latticeScratch||!latticeScratch->busy)){
        if(!latticeScratch||latticeScratch->type!=&typeToken){
            try{
                auto next=std::make_unique<Scratch>();
                next->type=&typeToken;next->kind=kind;
                if(latticeScratch&&phaseTrace)
                    Mesh_Trace::event("org_river_scratch_switch",latticeScratch->kind,kind,latticeScratch->measuredBytes);
                latticeScratch=std::move(next);
            }catch(const std::bad_alloc&){}
        }
        if(latticeScratch&&latticeScratch->type==&typeToken)cached=static_cast<Scratch*>(latticeScratch.get());
    }
    const bool borrowed=cached!=nullptr;
    Scratch& scratch=borrowed?*cached:local;
    struct Scratch_Lease{Scratch* ptr;~Scratch_Lease(){if(ptr)ptr->busy=false;}} lease{cached};
    if(cached)cached->busy=true;
    auto& h=scratch.h;auto& filled=scratch.filled;
    // Every anchor and every reached filled value is written before it is
    // consumed. Reused storage must not introduce a second zeroing pass.
    h.resize(count);
    bool copiedCompactRect=false;
    if constexpr(Margin!=River_Network::kMargin&&IntegerGround){
        std::array<int32_t,count> exact;
        if(directInt&&m_height_int_rect&&m_height_int_rect(wx,wz,step,side,side,exact)){
            if constexpr(Normalized)River_Detail::normalize_anchor_rect(exact.data(),side,h.data(),side,side,side,groundBase,minAnchor,maxAnchor);
            else std::copy(exact.begin(),exact.end(),h.begin());
            copiedCompactRect=true;
        }
    }
    if(copiedCompactRect){}
    else if(shared_anchors){
        // Adjacent watershed windows share two thirds of their sample columns;
        // publish the immutable aligned tiles once across worker threads.
        for(int iz=0;iz<side-1;iz+=th)for(int ix=0;ix<side-1;ix+=tw){
            const int xx=wx+ix*step,zz=wz+iz*step;
            auto tile=anchorTile(xx,zz);
            if constexpr(Normalized)if(fastNormalize){
                River_Detail::normalize_anchor_rect(tile->h.data(),tw,h.data()+iz*side+ix,
                    side,tw,th,groundBase,minAnchor,maxAnchor);
                continue;
            }
            for(int z=0;z<th;++z){
                const int32_t* src=tile->h.data()+z*tw;GroundWord* dst=h.data()+(iz+z)*side+ix;
                if constexpr(Normalized){
                    for(int x=0;x<tw;++x)dst[x]=encode(src[x]);
                }else if(fusedExtrema)for(int x=0;x<tw;++x){
                    const int v=src[x];dst[x]=GroundWord(v);minAnchor=std::min(minAnchor,v);maxAnchor=std::max(maxAnchor,v);
                }else std::copy_n(src,tw,dst);
            }
        }
        // A terminal boundary does not justify constructing a new tile.
        // But adjacent watersheds may already have the exact aligned anchors.
        // Only reuse ready immutable tiles with explicitly identical integer
        // batched callbacks; the generic double callback keeps its old path.
        static const bool reuseTerminals=[]{
            const char* v=std::getenv("OPTICRAFT_RIVER_TERMINAL_REUSE");return !v||v[0]!='0';
        }();
        const bool terminalReuse=reuseTerminals&&(!m_height_rows||m_height_rows_integral)&&
            (!m_height_columns||m_height_columns_integral);
        const int terminalX=wx+(side-1)*step,terminalZ=wz+(side-1)*step;
        const auto readyTile=[&](int x,int z)->std::shared_ptr<const Anchor_Tile>{
            if(!terminalReuse)return {};
            try{return m_lattice_anchors.try_get(region_key(x/(tw*step),z/(th*step)));}
            catch(const std::exception&){return {};}
        };
        constexpr int rowTiles=(side-1)/tw,colTiles=(side-1)/th;
        std::array<std::shared_ptr<const Anchor_Tile>,rowTiles> readyRow{};
        std::array<std::shared_ptr<const Anchor_Tile>,colTiles> readyColumn{};
        size_t rowHits=0,colHits=0;
        if(terminalReuse){
            for(int i=0;i<rowTiles;++i){readyRow[i]=readyTile(wx+i*tw*step,terminalZ);rowHits+=bool(readyRow[i]);}
            for(int i=0;i<colTiles;++i){readyColumn[i]=readyTile(terminalX,wz+i*th*step);colHits+=bool(readyColumn[i]);}
        }
        const auto row=std::span<GroundWord>(h).subspan((side-1)*side,side);
        if(!rowHits)sample_ground_row(wx,terminalZ,row);
        else{
            for(int i=0;i<rowTiles;++i){
                auto part=row.subspan(i*tw,tw);
                if(readyRow[i]){
                    if constexpr(Normalized){
                        if(fastNormalize)River_Detail::normalize_anchor_rect(readyRow[i]->h.data(),tw,part.data(),tw,
                            tw,1,groundBase,minAnchor,maxAnchor);
                        else for(int j=0;j<tw;++j)part[j]=encode(readyRow[i]->h[j]);
                    }else std::copy_n(readyRow[i]->h.data(),tw,part.data());
                }
                else sample_ground_row(wx+i*tw*step,terminalZ,part);
            }
            row.back()=encode(m_height(terminalX,terminalZ));
        }
        std::array<double,side-1> terminal{};
        std::array<int32_t,side-1> verified{};
        const bool proof=directInt&&m_height_int_rect&&m_height_int_rect(terminalX,wz,step,1,side-1,verified);
        if(proof){
            for(int z=0;z<side-1;++z)h[z*side+side-1]=encode(verified[z]);
        }else if(!colHits){
            const bool batched=m_height_columns&&m_height_columns(terminalX,wz,step,terminal);
            for(int z=0;z<side-1;++z)if constexpr(Normalized)h[z*side+side-1]=encode(batched?int(terminal[z]):m_height(terminalX,wz+z*step));
                else h[z*side+side-1]=batched?terminal[z]:m_height(terminalX,wz+z*step);
        }else for(int i=0;i<colTiles;++i){
            const int first=i*th;
            if(readyColumn[i]){
                for(int z=0;z<th;++z)h[(first+z)*side+side-1]=encode(readyColumn[i]->h[z*tw]);
            }else{
                auto part=std::span<double>(terminal).subspan(first,th);
                const bool batched=m_height_columns&&m_height_columns(terminalX,wz+first*step,step,part);
                for(int z=0;z<th;++z)if constexpr(Normalized)h[(first+z)*side+side-1]=encode(batched?int(part[z]):m_height(terminalX,wz+(first+z)*step));
                else h[(first+z)*side+side-1]=batched?part[z]:m_height(terminalX,wz+(first+z)*step);
            }
        }
        if(phaseTrace&&terminalReuse)Mesh_Trace::event("org_river_terminal_reuse",rx,rz,rowHits*tw,colHits*th,rowHits,colHits);
    }else{
        for(int z=0;z<side;++z)sample_ground_row(wx,wz+z*step,std::span<GroundWord>(h).subspan(z*side,side));
    }
    if constexpr(Normalized){
        if(minAnchor<groundBase||maxAnchor>m_integer_height_bounds->second)throw Ground_Range_Miss{};
    }
    const auto groundValue=[&](size_t i){
        if constexpr(Normalized)return groundBase+int(h[i]);
        else return h[i];
    };
    if(dry_core&&fusedCompactDry){
        constexpr int core=kRegion/step+1,offset=Margin/step;
        bool dry=true;
        for(int z=0;z<core&&dry;++z)for(int x=0;x<core;++x)
            if(groundValue((z+offset)*side+x+offset)>m_sea_level){dry=false;break;}
        if(dry){
            r->dry_anchors.resize(core*core);
            for(int z=0;z<core;++z)for(int x=0;x<core;++x)
                r->dry_anchors[z*core+x]=int(groundValue((z+offset)*side+x+offset));
            if(phaseTrace)Mesh_Trace::event("org_river_total",rx,rz,us(startTime),1);
            return r;
        }
    }
    auto top=[&](int x,int z){
        const int ix=x/step,iz=z/step,dx=x%step,dz=z%step, i=iz*side+ix;
        const int a=int(groundValue(i))*(step-dx)+int(groundValue(i+1))*dx;
        const int b=int(groundValue(i+side))*(step-dx)+int(groundValue(i+side+1))*dx;
        return floordiv(a*(step-dz)+b*dz+step*step/2,step*step);
    };
    double minValue=minAnchor,maxValue=maxAnchor;bool exactExtrema=Normalized||(shared_anchors&&fusedExtrema);
    if(exactExtrema&&!Normalized){
        for(int i=0;i<side;++i){
            const double a=groundValue((side-1)*side+i),b=groundValue(i*side+side-1);
            if(!std::isfinite(a)||!std::isfinite(b)){exactExtrema=false;break;}
            minValue=std::min({minValue,a,b});maxValue=std::max({maxValue,a,b});
        }
    }
    if(!exactExtrema){const auto [min,max]=std::minmax_element(h.begin(),h.end());minValue=*min;maxValue=*max;}
    if(maxValue<=m_sea_level){
        r->cols.resize(kRegion*kRegion);
        for(int z=0;z<kRegion;++z)for(int x=0;x<kRegion;++x)r->cols[z*kRegion+x].top=top(Margin+x,Margin+z);
        return r;
    }
    const auto heightsUs=us(heightBegin);const auto floodBegin=stamp();
    auto& parent=scratch.parent;parent.assign(count,ParentWord(-1));
    static_assert(count<=UINT16_MAX);
    // Each area is a count of distinct upstream nodes of this lattice, so
    // its maximum is count. The same bound covers every flood-order index.
    auto& area=scratch.area;auto& order=scratch.order;area.assign(count,AreaWord(1));order.clear();
    constexpr int parentOffset[8]={-side-1,-side,-side+1,-1,1,side-1,side,side+1};
    const auto parentIndex=[&](int i){
        const int d=parent[i];
        if constexpr(Packed)return d<0?d:i+parentOffset[d];
        else return d;
    };
    order.reserve(count);
    const int floor=Normalized?groundBase:int(minValue);
    const bool ranked=maxValue-(Normalized?double(floor):minValue)<=65535;
    static const bool packedRanks=[]{
        const char* v=std::getenv("OPTICRAFT_RIVER_PACKED_RANKS");return !v||v[0]!='0';
    }();
    auto& rank=scratch.rank;auto& rank16=scratch.rank16;
    rank.resize(ranked&&!packedRanks?count:0);
    rank16.resize(ranked&&packedRanks?count:0);
    static const bool visitedMask=[]{const char* v=std::getenv("OPTICRAFT_RIVER_VISITED_MASK");return !v||v[0]!='0';}();
    // A proven integral lattice can use one compact rank for its filled
    // height. No random double-grid loads/stores in discovery; the same
    // ordered queue and D8 tie/discovery order are retained.
    bool integralRankOnly=false;
    std::span<const uint16_t> groundRanks;
    const auto discover=[&]<bool use_rank,bool use_mask,bool cache_parent=false,bool rank_only=false>(auto& flood,auto& levels){
    struct Empty{};
    std::conditional_t<use_mask,River_Unvisited_Rows<side>,Empty> unvisited;
    if constexpr(!use_rank)flood.set_initial_floor(minValue);
    const auto seaRank=int64_t(m_sea_level)-floor;
    const auto atSea=[&](int i){
        if constexpr(rank_only)return groundRanks[i]<=seaRank;
        else return groundValue(i)<=m_sea_level;
    };
    bool seeded=false;
    if constexpr(rank_only&&use_mask&&cache_parent){
        static const bool seedRows=[]{
            const char* v=std::getenv("OPTICRAFT_RIVER_SEED_ROWS");return !v||v[0]!='0';
        }();
        if(seedRows){
            const River_Seed_Rows<side> seeds(groundRanks.data(),seaRank);
            seeds.for_each([&](int x,int z,bool interiorSea){
                const int i=z*side+x;
                parent[i]=-2;
                levels[i]=groundRanks[i];
                if(!interiorSea)flood.push_with_level(i,levels[i]);
            },[&](int z,int w,uint64_t bits){unvisited.discover_word(z,w,bits);});
            seeded=true;
        }
    }
    if(!seeded)for(int z=0;z<side;++z)for(int x=0;x<side;++x){
        int i=z*side+x;
        if(x==0||z==0||x==side-1||z==side-1||atSea(i)){
            parent[i]=-2;
            if constexpr(!rank_only)filled[i]=groundValue(i);
            if constexpr(use_mask)unvisited.discover(x,z);
            if constexpr(rank_only)levels[i]=groundRanks[i];
            else if constexpr(use_rank)levels[i]=int(groundValue(i))-floor;
            if(x>0&&z>0&&x<side-1&&z<side-1&&atSea(i-1)&&atSea(i+1)&&
               atSea(i-side-1)&&atSea(i-side)&&atSea(i-side+1)&&
               atSea(i+side-1)&&atSea(i+side)&&atSea(i+side+1))continue;
            if constexpr(use_rank&&cache_parent)flood.push_with_level(i,levels[i]);
            else flood.push(i);
        }
    }
    while(!flood.empty()){
        int i=flood.pop_min();order.push_back(i);
        const int x=i%side,z=i/side;
        const double parentFilled=cache_parent&&!rank_only?filled[i]:0.;
        const int parentRank=[&]{
            if constexpr(rank_only){
                if constexpr(std::remove_reference_t<decltype(flood)>::small)return flood.current_level();
                else return int(levels[i]);
            }else if constexpr(use_rank&&cache_parent)return int(levels[i]);
            else return 0;
        }();
        const auto visit=[&](int n,int d){
            if constexpr(use_mask)unvisited.discover(x+kNeighborDx[d],z+kNeighborDz[d]);
            else if(parent[n]!=-1)return;
            if constexpr(Packed)parent[n]=int8_t(7-d);else parent[n]=i;
            if constexpr(rank_only){
                const auto value=std::max(int(groundRanks[n]),parentRank);
                levels[n]=value;flood.push_with_level(n,value);
            }else{
                if constexpr(cache_parent)filled[n]=std::max(double(groundValue(n)),parentFilled);
                else filled[n]=std::max(double(groundValue(n)),filled[i]);
                if constexpr(use_rank&&cache_parent){
                    const int value=std::max(int(groundValue(n))-floor,parentRank);
                    levels[n]=value;flood.push_with_level(n,value);
                }else{
                    if constexpr(use_rank)levels[n]=std::max(int(groundValue(n))-floor,int(levels[i]));
                    flood.push(n);
                }
            }
        };
        // Preserve neighbor order while removing checks for inward cells.
        if constexpr(use_mask){
            unsigned pending=unvisited.neighbours(x,z);
            while(pending){
                const int d=std::countr_zero(pending);
                pending&=pending-1;
                visit(i+parentOffset[d],d);
            }
        }else if(x>0&&x<side-1&&z>0&&z<side-1){
            visit(i-side-1,0);visit(i-side,1);visit(i-side+1,2);visit(i-1,3);
            visit(i+1,4);visit(i+side-1,5);visit(i+side,6);visit(i+side+1,7);
        }else{
            for(int d=0;d<8;++d){
                const int xx=x+kNeighborDx[d],zz=z+kNeighborDz[d];
                if(xx>=0&&zz>=0&&xx<side&&zz<side)visit(zz*side+xx,d);
            }
        }
    }
    };
    if(ranked){
        static const bool minWordCache=[]{
            const char* v=std::getenv("OPTICRAFT_RIVER_MINWORD_CACHE");return !v||v[0]!='0';
        }();
        static const bool parentLevelCache=[]{
            const char* v=std::getenv("OPTICRAFT_RIVER_PARENT_LEVEL_CACHE");return !v||v[0]!='0';
        }();
        static const bool packedLinks=[]{
            const char* v=std::getenv("OPTICRAFT_RIVER_PACKED_LINKS");return !v||v[0]!='0';
        }();
        static_assert(count<UINT16_MAX); // 65535 is the empty-list sentinel.
        const auto rankedFlood=[&]<bool cached,class LinkWord,class RankWord>(){
            auto& levels=[&]()->auto&{if constexpr(std::is_same_v<RankWord,uint16_t>)return rank16;else return rank;}();
            auto& heads=[&]()->auto&{if constexpr(std::is_same_v<LinkWord,uint16_t>)return scratch.queue_head16;else return scratch.queue_head;}();
            auto& links=[&]()->auto&{if constexpr(std::is_same_v<LinkWord,uint16_t>)return scratch.queue_next16;else return scratch.queue_next;}();
            Integral_Flood_Queue<cached,LinkWord,RankWord> queue(levels,int(maxValue)-floor,
                borrowed?&heads:nullptr,borrowed?&links:nullptr);
            if(parentLevelCache){
                if(visitedMask)discover.template operator()<true,true,true>(queue,levels);
                else discover.template operator()<true,false,true>(queue,levels);
            }else{
                if(visitedMask)discover.template operator()<true,true>(queue,levels);
                else discover.template operator()<true,false>(queue,levels);
            }
        };
        const auto chooseRank=[&]<bool cached,class LinkWord>(){
            if(packedRanks)rankedFlood.template operator()<cached,LinkWord,uint16_t>();
            else rankedFlood.template operator()<cached,LinkWord,int>();
        };
        static const bool rankOnly=[]{
            const char* v=std::getenv("OPTICRAFT_RIVER_INTEGRAL_RANK_ONLY");return !v||v[0]!='0';
        }();
        // Only the callbacks that explicitly promise the same integer anchor
        // as Height_Fn (or the scalar integer Height_Fn itself) qualify.
        integralRankOnly=rankOnly&&packedRanks&&packedLinks&&minWordCache&&parentLevelCache&&visitedMask&&
            (!m_height_rows||m_height_rows_integral)&&(!m_height_columns||m_height_columns_integral);
        if(integralRankOnly){
            if constexpr(Normalized)groundRanks=std::span<const uint16_t>(h);
            else{
                auto& ground=scratch.groundRank16;ground.resize(count);
                for(int i=0;i<count;++i)ground[i]=uint16_t(int(groundValue(i))-floor);
                groundRanks=ground;
            }
            static const bool smallQueue=[]{
                const char* v=std::getenv("OPTICRAFT_RIVER_SMALL_QUEUE");return !v||v[0]!='0';
            }();
            const auto ranked=[&]<bool Small>(){
                Integral_Flood_Queue<true,uint16_t,uint16_t,Small> queue(rank16,int(maxValue)-floor,
                    borrowed?&scratch.queue_head16:nullptr,borrowed?&scratch.queue_next16:nullptr);
                discover.template operator()<true,true,true,true>(queue,rank16);
            };
            if(smallQueue)ranked.template operator()<true>();
            else ranked.template operator()<false>();
        }else{
            filled.resize(count);
            if(packedLinks){
                if(minWordCache)chooseRank.template operator()<true,uint16_t>();
                else chooseRank.template operator()<false,uint16_t>();
            }else if(minWordCache)chooseRank.template operator()<true,int>();
            else chooseRank.template operator()<false,int>();
        }
    }else{
        filled.resize(count);
        Monotone_Double_Queue queue(filled);
        if(visitedMask)discover.template operator()<false,true>(queue,rank);
        else discover.template operator()<false,false>(queue,rank);
    }
    for(auto q=order.rbegin();q!=order.rend();++q)if(parent[*q]>=0)area[parentIndex(*q)]+=area[*q];
    const auto floodUs=us(floodBegin);const auto basinBegin=stamp();
    constexpr BasinWord noBasin=BasinWord(-1),notDepression=BasinWord(-2);
    static_assert(count<UINT16_MAX-1);
    auto& basins=scratch.basins;auto& basin=scratch.basin;auto& open=scratch.open;
    basins.clear();basin.resize(count);open.clear();
    static const bool classifyBasin=[]{const char* v=std::getenv("OPTICRAFT_RIVER_BASIN_CLASSIFY");return !v||v[0]!='0';}();
    const auto basinIndex=[&](int i){return basin[i]==noBasin||basin[i]==notDepression?-1:int(basin[i]);};
    static const bool sparseInflow=[]{
        const char* v=std::getenv("OPTICRAFT_RIVER_SPARSE_BASIN_INFLOW");return !v||v[0]!='0';
    }();
    // Reverse area reduction is finished; reuse the compact order buffer
    // for basin members. If many cells are depressed, fall back to the
    // original linear gather instead of visiting eight neighbours each.
    order.clear();
    constexpr size_t sparseInflowCap=count/10;
    bool sparseBasin=sparseInflow;
    bool prelisted=false;
    static const bool seedMask=[]{
        const char* v=std::getenv("OPTICRAFT_RIVER_BASIN_SEED_MASK");return !v||v[0]!='0';
    }();
    const auto rememberBasin=[&](size_t i){
        if(!sparseBasin)return;
        if(order.size()==sparseInflowCap){sparseBasin=false;return;}
        order.push_back(AreaWord(i));
    };
    const auto labelBasins=[&]<bool preclassified,bool rank_only=false>(){
        const auto level=[&](int i)->double{
            return rank_only?double(floor+int(rank16[i])):filled[i];
        };
        if constexpr(preclassified){
            // Linear classification instead of re-reading two height grids
            // for every DFS neighbour. Preserve the original comparisons.
            if constexpr(rank_only){
                const auto seaRank=int64_t(m_sea_level)-floor;
                if constexpr(Packed){
                    if(sparseBasin&&seedMask){
                        River_Detail::classify_basin_seeds(groundRanks.data(),rank16.data(),basin.data(),
                            count,seaRank,sparseBasin,rememberBasin);
                        prelisted=sparseBasin;
                    }else for(int i=0;i<count;++i)basin[i]=(groundRanks[i]<=seaRank||rank16[i]<=groundRanks[i])?notDepression:noBasin;
                }else for(int i=0;i<count;++i)basin[i]=(groundRanks[i]<=seaRank||rank16[i]<=groundRanks[i])?notDepression:noBasin;
            }else for(int i=0;i<count;++i)basin[i]=(groundValue(i)<=m_sea_level||filled[i]<=groundValue(i))?notDepression:noBasin;
        }else std::fill(basin.begin(),basin.end(),noBasin);
        // Sparse seeds retain original row-major seed order; dense
        // fallback still scans the full classification.
        const int scanCount=prelisted?int(order.size()):count;
        for(int scan=0;scan<scanCount;++scan){
            const int i=prelisted?int(order[scan]):scan;
            if constexpr(preclassified){if(basin[i]!=noBasin)continue;}
            else if(basin[i]!=noBasin||groundValue(i)<=m_sea_level||level(i)<=groundValue(i))continue;
            const int id=int(basins.size());
            basins.push_back({int(groundValue(i)),int(level(i))});basin[i]=BasinWord(id);open={BasinWord(i)};
            if(!prelisted)rememberBasin(i);
            while(!open.empty()){
                const int k=open.back();open.pop_back();auto& b=basins[id];b.bottom=std::min(b.bottom,int(groundValue(k)));
                const int x=k%side,z=k/side;
                const auto visit=[&](int n){
                    if(basin[n]!=noBasin) return;
                    if constexpr(!preclassified)if(groundValue(n)<=m_sea_level||level(n)<=groundValue(n))return;
                    if(level(n)!=b.spill)return;
                    basin[n]=BasinWord(id);open.push_back(BasinWord(n));if(!prelisted)rememberBasin(n);
                };
                if constexpr(preclassified){
                    if(x>0&&x<side-1&&z>0&&z<side-1){
                        visit(k-side-1);visit(k-side);visit(k-side+1);visit(k-1);
                        visit(k+1);visit(k+side-1);visit(k+side);visit(k+side+1);
                        continue;
                    }
                }
                for(int d=0;d<8;++d){
                    const int xx=x+kNeighborDx[d],zz=z+kNeighborDz[d];
                    if(xx>=0&&zz>=0&&xx<side&&zz<side)visit(zz*side+xx);
                }
            }
        }
    };
    if(integralRankOnly){
        if(classifyBasin)labelBasins.template operator()<true,true>();
        else labelBasins.template operator()<false,true>();
    }else if(classifyBasin)labelBasins.template operator()<true>();
    else labelBasins.template operator()<false>();
    if(sparseBasin){
        // Each non-root has exactly one D8 parent. Inspect its inverse edge
        // from a basin member, counting only children outside that basin.
        // Inflow is bounded integer addition in either traversal direction.
        for(int i:order){
            const auto b=basin[i];const int x=i%side,z=i/side;
            const auto child=[&](int n,int d){
                bool flows;
                if constexpr(Packed)flows=parent[n]==7-d;
                else flows=parent[n]==i;
                if(flows&&basin[n]!=b)basins[b].inflow+=area[n];
            };
            if(x>0&&x<side-1&&z>0&&z<side-1){
                child(i-side-1,0);child(i-side,1);child(i-side+1,2);child(i-1,3);
                child(i+1,4);child(i+side-1,5);child(i+side,6);child(i+side+1,7);
            }else for(int d=0;d<8;++d){
                const int xx=x+kNeighborDx[d],zz=z+kNeighborDz[d];
                if(xx>=0&&zz>=0&&xx<side&&zz<side)child(zz*side+xx,d);
            }
        }
    }else for(int i=0;i<count;++i)if(parent[i]>=0){
        const int b=basinIndex(parentIndex(i));
        if(b>=0&&b!=basinIndex(i))basins[b].inflow+=area[i];
    }
    if(phaseTrace)Mesh_Trace::event("org_river_sparse_basin_inflow",rx,rz,sparseBasin,order.size(),basins.size(),count);
    auto& lake_level=scratch.lake_level;lake_level.assign(basins.size(),INT32_MIN);
    for(size_t i=0;i<basins.size();++i){
        const auto b=basins[i];
        if(b.inflow*step*step>=kRiverArea)
            lake_level[i]=int(std::floor(Worldgen_FP32::riverLakeLevel(float(b.spill),float(b.bottom),b.inflow*step*step)));
    }
    const auto basinUs=us(basinBegin);const auto finalBegin=stamp();
    static const bool demand_tiles=[]{
        const char* value=std::getenv("OPTICRAFT_RIVER_DEMAND_TILES");
        return !value||value[0]!='0';
    }();
    if(demand_tiles){
        auto plan=std::make_unique<Lattice_Plan>();
        plan->sea=m_sea_level;
        // The interpolation numerator is a convex combination scaled by
        // sixteen, plus the original rounding constant. Bound all intermediate
        // signed arithmetic, including floor division of negative values.
        plan->safeHeightRows=minValue>=double(INT32_MIN/16+2)&&
            maxValue<=double((INT32_MAX-16)/16);
        constexpr int originShift=(River_Network::kMargin-Margin)/step;
        static_assert(kLatticeMin-originShift>=0&&kLatticeMax-originShift<side);
        for(int z=kLatticeMin;z<=kLatticeMax;++z)for(int x=kLatticeMin;x<=kLatticeMax;++x){
            const int i=(z-originShift)*side+x-originShift,p=parentIndex(i),b=basinIndex(i);
            auto& cell=plan->cells[size_t(z-kLatticeMin)*kLatticeSide+x-kLatticeMin];
            cell.ground=int(groundValue(i));cell.lake=b>=0?lake_level[b]:INT32_MIN;
            if(p>=0&&groundValue(i)>m_sea_level&&area[i]*step*step>=600){
                cell.dx=int8_t(p%side-(x-originShift));cell.dz=int8_t(p/side-(z-originShift));
                cell.stream=area[i]*step*step>=2400?2:1;
            }
        }
        r->lattice=std::move(plan);
        if(phaseTrace){
            const auto bytes=[](const auto& v){return v.capacity()*sizeof(typename std::decay_t<decltype(v)>::value_type);};
            const size_t scratchBytes=bytes(h)+bytes(filled)+bytes(parent)+bytes(area)+bytes(order)+
                bytes(rank)+bytes(rank16)+bytes(scratch.groundRank16)+bytes(basins)+bytes(basin)+bytes(open)+bytes(lake_level)+
                bytes(scratch.queue_head)+bytes(scratch.queue_next)+bytes(scratch.queue_head16)+bytes(scratch.queue_next16);
            if(borrowed)scratch.measuredBytes=scratchBytes;
            Mesh_Trace::event("org_river_scratch",rx,rz,scratchBytes,borrowed,bytes(scratch.queue_head)+bytes(scratch.queue_next)+bytes(scratch.queue_head16)+bytes(scratch.queue_next16),bytes(rank)+bytes(rank16)+bytes(scratch.groundRank16));
            Mesh_Trace::event("org_river_phase",rx,rz,heightsUs,floodUs,basinUs,us(finalBegin));
            Mesh_Trace::event("org_river_total",rx,rz,us(startTime),0);
        }
        return r;
    }
    r->cols.resize(kRegion*kRegion);
    constexpr int origin=Margin-halo;
    std::vector<int> heights(paint*paint),channel(paint*paint,INT32_MIN);
    for(int z=0;z<paint;++z)for(int x=0;x<paint;++x)heights[z*paint+x]=top(origin+x,origin+z);
    static const bool sparse_min=[]{
        const char* v=std::getenv("OPTICRAFT_RIVER_SPARSE_MIN");
        return !v||v[0]!='0';
    }();
    unsigned channels=0;
    std::array<bool,paint> channelRows{};
    for(int z=origin/step-2;z<=(origin+paint)/step+2;++z)
        for(int x=origin/step-2;x<=(origin+paint)/step+2;++x){
            const int i=z*side+x,p=parentIndex(i);
            if(p<0||groundValue(i)<=m_sea_level||area[i]*step*step<600)continue;
            const int x0=x*step-origin,z0=z*step-origin;
            const int dx=(p%side-x)*step,dz=(p/side-z)*step;
            const int len2=dx*dx+dz*dz, radius=area[i]*step*step>=2400?1:0;
            // Cross-product integer distance. The 0.8-block core covers diagonal
            // joins; wide streams use a radius of just over one block.
            const int dist100=radius?156:64;
            for(int zz=std::max(0,std::min(z0,z0+dz)-2);zz<=std::min(paint-1,std::max(z0,z0+dz)+2);++zz)
                for(int xx=std::max(0,std::min(x0,x0+dx)-2);xx<=std::min(paint-1,std::max(x0,x0+dx)+2);++xx){
                    const int ox=xx-x0,oz=zz-z0, dot=ox*dx+oz*dz;
                    const int ax=dot<0?ox:ox-dx,az=dot<0?oz:oz-dz,cross=ox*dz-oz*dx;
                    if(dot<0||dot>len2){if(100*(ax*ax+az*az)>dist100)continue;}
                    else if(100*cross*cross>dist100*len2)continue;
                    const int index=zz*paint+xx, ground=heights[index];
                    if(ground<=m_sea_level)continue;
                    if(channel[index]==INT32_MIN)++channels;
                    channel[index]=ground-1;
                    channelRows[zz]=true;
                }
        }
    // The coarse path uses a wider reach than V7 adjacent raster corridors.
    // Sliding minima are linear time; dry columns never provide a low target.
    std::array<int,paint> deque{};
    const bool sparse=sparse_min && channels<=5500;
    std::vector<int> low_x(channels?paint*paint:0,INT32_MAX),low(channels&&!sparse?paint*paint:0,INT32_MAX);
    const auto min_lines=[&](const auto& in,auto& out,bool across){
        for(int n=0;n<paint;++n){
            if(across && sparse && !channelRows[n])continue;
            auto index=[&](int i){return across?n*paint+i:i*paint+n;};
            auto value=[&](int i){const int v=in[index(i)];return v==INT32_MIN?INT32_MAX:v;};
            int h=0,t=0;
            for(int i=0;i<paint;++i){
                while(h<t&&deque[h]<i-2*halo)++h;
                while(h<t&&value(deque[t-1])>=value(i))--t;
                deque[t++]=i;
                if(i>=halo)out[index(i-halo)]=value(deque[h]);
            }
        }
    };
    if(channels){min_lines(channel,low_x,true);if(!sparse)min_lines(low_x,low,false);}
    for(int z=halo;z<halo+kRegion;++z)for(int x=halo;x<halo+kRegion;++x){
        const int index=z*paint+x, ground=heights[index];
        auto& c=r->cols[(z-halo)*kRegion+x-halo];c.top=ground;
        if(ground<=m_sea_level)continue;
        const int nx=(origin+x+step/2)/step,nz=(origin+z+step/2)/step;
        const int b=basinIndex(nz*side+nx);
        if(b>=0&&lake_level[b]>=ground){
            c.river=true;c.lake=true;c.water=lake_level[b];c.bed=ground-2;
        }else if(channel[index]!=INT32_MIN){
            c.river=true;c.water=channel[index];c.bed=c.water-2;
            int lowest=sparse?INT32_MAX:low[index];
            // Only channel cells ever query the 13-by-13 minimum. Horizontal
            // strips are unchanged, with omitted empty rows equivalent to +∞.
            if(sparse)for(int zz=z-halo;zz<=z+halo;++zz)lowest=std::min(lowest,low_x[zz*paint+x]);
            if(c.water-lowest>=kFallMin+1){c.fall=lowest;c.bed=lowest-2;}
        }
    }
    return r;
}

void River_Network::use_compact_watershed(bool enabled){
    if(enabled==m_compact_watershed)return;
    m_compact_watershed=enabled;clear_cache();m_id=g_next_river_id.fetch_add(1);
}
void River_Network::use_lattice_hydrology(bool enabled){
    if(enabled==m_lattice_hydrology)return;
    m_lattice_hydrology=enabled; clear_cache(); m_id=g_next_river_id.fetch_add(1);
}

std::shared_ptr<River_Network::Region> River_Network::build_region(int rx, int rz, Gpu_River_Dispatch::Packet* capture) const {

    if(m_lattice_hydrology && !capture)return build_lattice_region(rx,rz);
    auto region = std::make_shared<Region>();
    region->x0 = rx * kRegion;
    region->z0 = rz * kRegion;
    region->cols.assign(static_cast<size_t>(kRegion) * kRegion, Column{});

    const int wx0 = region->x0 - kMargin;
    const int wz0 = region->z0 - kMargin;
    const size_t n_cells = static_cast<size_t>(kWin) * kWin;

    // 1) Грубая сетка высот и билинейная интерполяция в каждую колонку окна.
    std::vector<double> coarse(static_cast<size_t>(kCoarseN) * kCoarseN);
    for (int j = 0; j < kCoarseN; ++j){
        auto row=std::span<double>(coarse).subspan(size_t(j)*kCoarseN,kCoarseN);
        if(m_height_rows && m_height_rows(wx0,wz0+j*kCoarse,kCoarse,row))continue;
        for (int i = 0; i < kCoarseN; ++i)row[i]=m_height(wx0+i*kCoarse,wz0+j*kCoarse);
    }

    // Store the lean GPU upload alongside the ordinary immutable CPU region.
    // This reuses the expensive priority flood and lake solve, even when CPU
    // generation warmed the region first. Diagnostic exports stay uncached.
    using D=Gpu_River_Dispatch;
    static_assert(kRiverArea==400 && kWideArea==1600 && kFallReach==4 && kCoarse==4);
    const auto publish_compact=[&](auto encode){
        if(capture || !D::valid_region(rx,rz) || m_sea_level<-32768 || m_sea_level>32767)return;
        D::CompactPacket packet;
        packet.region_x=rx;packet.region_z=rz;packet.sea=m_sea_level;
        packet.coarse.reserve(D::compact_coarse_cells);packet.graph.reserve(D::compact_cells);
        bool ok=true;
        for(uint32_t z=0;z<D::compact_coarse_width && ok;++z)
            for(uint32_t x=0;x<D::compact_coarse_width;++x){
                double h=coarse[(z+D::compact_coarse_start)*kCoarseN+x+D::compact_coarse_start];
                if(h < -32768||h>32767){ok=false;break;}
                packet.coarse.push_back(static_cast<int32_t>(h));
            }
        for(uint32_t z=0;z<D::compact_width && ok;++z)
            for(uint32_t x=0;x<D::compact_width;++x){
                size_t i=(z+kMargin-D::compact_halo)*kWin+x+kMargin-D::compact_halo;
                uint32_t word;
                if(!encode(i,word)){ok=false;break;}
                packet.graph.push_back(word);
            }
        if(ok && packet.valid())region->compact=std::move(packet);
    };

    // A power-of-two coarse step preserves exact bilinear weights. Integer
    // sample heights combine as a convex interpolation and cannot round up
    // past an integer maximum. Keep interpolation order shared by both paths.
    const auto interpolate=[&](int lx,int row,double tz){
        const int i0=std::min(lx/kCoarse,kCoarseN-2);
        const double tx=static_cast<double>(lx)/kCoarse-i0;
        const size_t a=static_cast<size_t>(row)*kCoarseN+i0;
        const double top=coarse[a]*(1-tx)+coarse[a+1]*tx;
        const double bot=coarse[a+kCoarseN]*(1-tx)+coarse[a+kCoarseN+1]*tx;
        return static_cast<int>(std::floor(top*(1-tz)+bot*tz+0.5));
    };
    if(!capture && std::all_of(coarse.begin(),coarse.end(),[&](double h){return h<=m_sea_level;})){
        // Every cell is a drainage root, never gets a parent and has area=1.
        // No basin or river can form here. Only interior heights are visible
        // to the CPU and the runtime compact graph is all zeros.
        for(int z=0;z<kRegion;++z){
            const int lz=kMargin+z;
            const int row=std::min(lz/kCoarse,kCoarseN-2);
            const double tz=static_cast<double>(lz)/kCoarse-row;
            for(int x=0;x<kRegion;++x)
                region->cols[static_cast<size_t>(z)*kRegion+x].top=interpolate(kMargin+x,row,tz);
        }
        publish_compact([](size_t,uint32_t& word){
            return D::encode_cell(1,false,0,word);
        });
        return region;
    }

    std::vector<int> height(n_cells);
    for(int lz=0;lz<kWin;++lz){
        const int row=std::min(lz/kCoarse,kCoarseN-2);
        const double tz=static_cast<double>(lz)/kCoarse-row;
        for(int lx=0;lx<kWin;++lx)
            height[static_cast<size_t>(lz)*kWin+lx]=interpolate(lx,row,tz);
    }

    // 2) Сглаживание рельефа: box-фильтр, отдельно по X и по Z (разделимый).
    std::vector<double> tmp(n_cells);
    std::vector<double> smooth(n_cells);
    int min_h=0,max_h=0;
    if(m_fp32){
        auto [lo,hi]=std::minmax_element(height.begin(),height.end());
        min_h=*lo;max_h=*hi;
    }
    const bool integral=m_fp32 && min_h>=-32768 && max_h<=32767 && int64_t(max_h)-min_h<=8192;
    std::vector<int> level(integral?n_cells:0);
    // Keep exactly the same left-to-right sum order as the original radius-2 box filter,
    // but use a branch-free interior path. More than 99% of samples are interior, where
    // the old inner loop performed five clamps and five index calculations per cell.
    for (int lz = 0; lz < kWin; ++lz) {
        const size_t row = static_cast<size_t>(lz) * kWin;
        for (int lx = 0; lx < kWin; ++lx) {
            double sum = 0.0;
            if (lx >= kSmoothRadius && lx < kWin - kSmoothRadius) {
                sum += height[row + static_cast<size_t>(lx - 2)];
                sum += height[row + static_cast<size_t>(lx - 1)];
                sum += height[row + static_cast<size_t>(lx)];
                sum += height[row + static_cast<size_t>(lx + 1)];
                sum += height[row + static_cast<size_t>(lx + 2)];
            } else {
                for (int d = -kSmoothRadius; d <= kSmoothRadius; ++d) {
                    const int x = std::clamp(lx + d, 0, kWin - 1);
                    sum += height[row + static_cast<size_t>(x)];
                }
            }
            tmp[row + static_cast<size_t>(lx)] = m_fp32 ? sum : sum / 5.0;
        }
    }
    for (int lz = 0; lz < kWin; ++lz) {
        for (int lx = 0; lx < kWin; ++lx) {
            if(m_fp32){
                float sum=0.f;
                for(int d=-2;d<=2;++d)sum+=float(tmp[size_t(std::clamp(lz+d,0,kWin-1))*kWin+lx]);
                const size_t k=size_t(lz)*kWin+lx;
                smooth[k]=sum*0.04f;
                if(integral)level[k]=int(sum)-25*min_h;
                continue;
            }
            double sum = 0.0;
            if (lz >= kSmoothRadius && lz < kWin - kSmoothRadius) {
                sum += tmp[static_cast<size_t>(lz - 2) * kWin + lx];
                sum += tmp[static_cast<size_t>(lz - 1) * kWin + lx];
                sum += tmp[static_cast<size_t>(lz) * kWin + lx];
                sum += tmp[static_cast<size_t>(lz + 1) * kWin + lx];
                sum += tmp[static_cast<size_t>(lz + 2) * kWin + lx];
            } else {
                for (int d = -kSmoothRadius; d <= kSmoothRadius; ++d) {
                    const int z = std::clamp(lz + d, 0, kWin - 1);
                    sum += tmp[static_cast<size_t>(z) * kWin + lx];
                }
            }
            smooth[static_cast<size_t>(lz) * kWin + lx] = sum / (2 * kSmoothRadius + 1);
        }
    }

    // 3) Заполнение низин. Стоки: море (высота <= уровня моря) и края окна (вода уходит из окна).
    // filled — уровень, до которого поднимается вода в клетке (для не-низин совпадает с рельефом).
    // parent — куда стекает клетка; order — порядок выхода из очереди (потомки после предков).
    std::vector<double> filled(n_cells, 0.0);
    // parent also tracks visitation: -1 = not discovered, -2 = drainage seed/root,
    // >= 0 = parent cell. This removes a separate byte-per-cell array and a memory touch
    // on every neighbour visit while preserving the parent's later accumulation semantics.
    std::vector<int> parent(n_cells, -1);
    std::vector<int> order;
    order.reserve(n_cells);

    const auto flood=[&]<bool use_rank>(auto& queue){
    queue.reserve(n_cells);
    // Initialize the radix lower bound to the minimum seed key. Without this pass,
    // negative terrain cells inserted later in scan order would trigger expensive
    // whole-queue redistributions before the priority flood had even started.
    if constexpr(!use_rank){
    double minimum_seed_height = std::numeric_limits<double>::infinity();
    for (int lz = 0; lz < kWin; ++lz) {
        for (int lx = 0; lx < kWin; ++lx) {
            const size_t k = static_cast<size_t>(lz) * kWin + lx;
            const bool edge = lx == 0 || lz == 0 || lx == kWin - 1 || lz == kWin - 1;
            if (height[k] <= m_sea_level || edge)
                minimum_seed_height = std::min(minimum_seed_height, smooth[k]);
        }
    }
    queue.set_initial_floor(minimum_seed_height);
    }
    for (int lz = 0; lz < kWin; ++lz) {
        for (int lx = 0; lx < kWin; ++lx) {
            const size_t k = static_cast<size_t>(lz) * kWin + lx;
            const bool edge = lx == 0 || lz == 0 || lx == kWin - 1 || lz == kWin - 1;
            if (height[k] <= m_sea_level || edge) {
                parent[k] = -2;
                filled[k] = smooth[k];
                // Every ocean cell is already a drainage root before discovery.
                // An interior root surrounded by eight roots can never discover a child.
                // Its area remains one, and roots have no parent to receive it. Omit
                // only that provable no-op; the queue order among all other cells is intact.
                if(!edge && height[k-1]<=m_sea_level && height[k+1]<=m_sea_level &&
                    height[k-kWin-1]<=m_sea_level && height[k-kWin]<=m_sea_level && height[k-kWin+1]<=m_sea_level &&
                    height[k+kWin-1]<=m_sea_level && height[k+kWin]<=m_sea_level && height[k+kWin+1]<=m_sea_level)continue;
                queue.push(static_cast<int>(k));
            }
        }
    }
    // Flat, fixed-order neighbour discovery avoids eight coordinate-pair calculations
    // and a direction loop for every one of ~590k cells. The order is exactly the same as
    // kNeighborDx/kNeighborDz above, which matters because ties are resolved by cell index.
#define OPTICRAFT_DISCOVER_NEIGHBOR(N) do { \
        const size_t ni = static_cast<size_t>(N); \
        if (parent[ni] == -1) { \
            parent[ni] = c; \
            const double ground = smooth[ni]; \
            filled[ni] = ground < spill ? spill : ground; \
            if constexpr(use_rank) level[ni]=std::max(level[ni],level[size_t(c)]); \
            queue.push(static_cast<int>(ni)); \
        } \
    } while (false)
    while (!queue.empty()) {
        const int c = queue.pop_min();
        order.push_back(c);
        const int cx = c % kWin;
        const bool left = cx != 0;
        const bool right = cx != kWin - 1;
        const bool up = c >= kWin;
        const bool down = c < static_cast<int>(n_cells) - kWin;
        const double spill = filled[static_cast<size_t>(c)];
        // Keep the original neighbour order: NW, N, NE, W, E, SW, S, SE.
        if (up) {
            if (left) OPTICRAFT_DISCOVER_NEIGHBOR(c - kWin - 1);
            OPTICRAFT_DISCOVER_NEIGHBOR(c - kWin);
            if (right) OPTICRAFT_DISCOVER_NEIGHBOR(c - kWin + 1);
        }
        if (left) OPTICRAFT_DISCOVER_NEIGHBOR(c - 1);
        if (right) OPTICRAFT_DISCOVER_NEIGHBOR(c + 1);
        if (down) {
            if (left) OPTICRAFT_DISCOVER_NEIGHBOR(c + kWin - 1);
            OPTICRAFT_DISCOVER_NEIGHBOR(c + kWin);
            if (right) OPTICRAFT_DISCOVER_NEIGHBOR(c + kWin + 1);
        }
    }
#undef OPTICRAFT_DISCOVER_NEIGHBOR
    };
    if(integral){
        Integral_Flood_Queue<false> queue(level,(max_h-min_h)*25);
        flood.template operator()<true>(queue);
    }else{
        Monotone_Double_Queue queue(filled);
        flood.template operator()<false>(queue);
    }

    // 4) Водосбор: сколько клеток стекает через каждую (сама клетка тоже). Потомки обрабатываются раньше
    // предков: порядок обратный выходу из очереди.
    std::vector<int> area(n_cells, 1);
    for (size_t i = order.size(); i-- > 0;) {
        const int k = order[i];
        if (parent[k] >= 0) area[parent[k]] += area[k];
    }

    // 5) Низины: клетки, где вода поднята выше рельефа (filled > smooth). Связные области с одинаковым
    // уровнем — это одна низина; её уровень заполнения (spill) — общий уровень области.
    std::vector<int> basin(n_cells, -1);
    struct Basin {
        double spill = 0.0;
        double bottom = 1e9;
        long inflow = 0;
    };
    std::vector<Basin> basins;
    basins.reserve(n_cells / 64);
    // Reuse one stack for all components. The former implementation allocated a new
    // vector for every basin and stored every component cell twice (stack + cells).
    std::vector<int> stack;
    stack.reserve(n_cells / 8);
    for (size_t start = 0; start < n_cells; ++start) {
        if (basin[start] != -1) continue;
        if (height[start] <= m_sea_level || filled[start] <= smooth[start] + 0.5) continue;
        const int id = static_cast<int>(basins.size());
        basins.push_back(Basin{filled[start], smooth[start], 0});
        Basin& b = basins.back();
        stack.clear();
        stack.push_back(static_cast<int>(start));
        basin[start] = id;
        while (!stack.empty()) {
            const int c = stack.back();
            stack.pop_back();
            b.bottom = std::min(b.bottom, smooth[c]);
            const int cx = c % kWin;
            const int cz = c / kWin;
            for (int dir = 0; dir < 8; ++dir) {
                const int nx = cx + kNeighborDx[dir];
                const int nz = cz + kNeighborDz[dir];
                if (nx < 0 || nz < 0 || nx >= kWin || nz >= kWin) continue;
                const size_t n = static_cast<size_t>(nz) * kWin + nx;
                if (basin[n] != -1) continue;
                if (height[n] <= m_sea_level || filled[n] <= smooth[n] + 0.5) continue;
                if (std::fabs(filled[n] - b.spill) > 1e-9) continue;
                basin[n] = id;
                stack.push_back(static_cast<int>(n));
            }
        }
    }

    // Equivalent to walking every basin's neighbour list: every non-root cell has one
    // parent, so each external inflow edge can be counted once in a flat linear pass.
    // This avoids millions of neighbour checks and per-basin cell vectors.
    for (size_t n = 0; n < n_cells; ++n) {
        const int p = parent[n];
        if (p < 0) continue;
        const int parent_basin = basin[static_cast<size_t>(p)];
        if (parent_basin >= 0 && basin[n] != parent_basin)
            basins[static_cast<size_t>(parent_basin)].inflow += area[n];
    }

    // Compute each lake's level once, then paint its component in a cache-friendly pass.
    std::vector<double> basin_lake_level(basins.size(), -1e30);
    for (size_t id = 0; id < basins.size(); ++id) {
        const Basin& b = basins[id];
        if (b.inflow < kRiverArea) continue;
        if(m_fp32){basin_lake_level[id]=Worldgen_FP32::riverLakeLevel(float(b.spill),float(b.bottom),int(b.inflow));continue;}
        const double doublings = std::log2(static_cast<double>(b.inflow) / kRiverArea);
        const double depth = std::min(b.spill - b.bottom, kLakeDepthPerDoubling * (1.0 + doublings));
        basin_lake_level[id] = b.bottom + depth;
    }
    std::vector<uint8_t> lake(n_cells, 0);
    std::vector<int> lake_level(n_cells, 0);
    for (size_t k = 0; k < n_cells; ++k) {
        const int id = basin[k];
        if (id < 0) continue;
        const double level = basin_lake_level[static_cast<size_t>(id)];
        if (level < -1e20 || smooth[k] >= level) continue;
        lake[k] = 1;
        lake_level[k] = static_cast<int>(std::floor(level));
    }

    publish_compact([&](size_t i,uint32_t& word){
        return D::encode_cell(area[i],lake[i]!=0,lake_level[i],word);
    });

    // 6) Реки: клетки с достаточным водосбором вне озёр. Вода — чуть ниже рельефа, поэтому русло
    // стекает по склону. Вода не поднимается выше рельефа, ниже уровня моря не опускается.
    std::vector<uint8_t> river(n_cells, 0);
    for (size_t k = 0; k < n_cells; ++k) {
        if (height[k] <= m_sea_level || lake[k]) continue;
        if (area[k] < kRiverArea) continue;
        river[k] = 1;
        if (area[k] >= kWideArea) {
            const int cx = static_cast<int>(k) % kWin;
            const int cz = static_cast<int>(k) / kWin;
            for (int dir = 0; dir < 8; ++dir) {
                const int nx = cx + kNeighborDx[dir];
                const int nz = cz + kNeighborDz[dir];
                if (nx < 0 || nz < 0 || nx >= kWin || nz >= kWin) continue;
                const size_t n = static_cast<size_t>(nz) * kWin + nx;
                if (height[n] > m_sea_level && !lake[n]) river[n] = 1;
            }
        }
    }

    std::vector<int> water(n_cells, 0);
    for (size_t k = 0; k < n_cells; ++k) {
        if (lake[k]) {
            water[k] = lake_level[k];
        } else if (river[k]) {
            water[k] = std::max(height[k] - 1, m_sea_level);
        }
    }

    // 7) Колонки региона (интерьер), водопады там, где уровень воды резко падает.
    for (int lz = kMargin; lz < kMargin + kRegion; ++lz) {
        for (int lx = kMargin; lx < kMargin + kRegion; ++lx) {
            const size_t idx = static_cast<size_t>(lz) * kWin + lx;
            Column col;
            col.top = height[idx];
            if (river[idx] || lake[idx]) {
                col.river = true;
                col.lake = lake[idx] != 0;
                col.water = water[idx];
                col.bed = std::min(col.top, col.water) - 2;
                if (!col.lake) {
                    int lowest = col.water;
                    for (int dz = -kFallReach; dz <= kFallReach; ++dz) {
                        for (int dx = -kFallReach; dx <= kFallReach; ++dx) {
                            const size_t n = static_cast<size_t>(lz + dz) * kWin + (lx + dx);
                            if (!river[n]) continue;
                            lowest = std::min(lowest, water[n]);
                        }
                    }
                    if (col.water - lowest >= kFallMin) {
                        col.fall = lowest;
                        col.bed = lowest - 2;
                    }
                }
            }
            region->cols[static_cast<size_t>(lz - kMargin) * kRegion + (lx - kMargin)] = col;
        }
    }

    if (capture) {
        capture->region_x=rx; capture->region_z=rz; capture->sea=m_sea_level;
        capture->coarse.assign(coarse.begin(),coarse.end());
        capture->height=std::move(height); capture->smooth=std::move(smooth);
        capture->graph.resize(n_cells);
        for(size_t i=0;i<n_cells;++i) capture->graph[i]={area[i],lake[i],lake_level[i]};
        capture->reference.reserve(region->cols.size());
        for(const auto& c:region->cols) capture->reference.push_back({c.river,c.top,c.water,c.bed,c.fall,c.lake});
    }
    return region;
}

bool River_Network::export_gpu_river_packet(int rx,int rz,Gpu_River_Dispatch::Packet& out) const {
    if(m_lattice_hydrology)return false;
    if(!Gpu_River_Dispatch::valid_region(rx,rz) || m_sea_level < -32768 || m_sea_level > 32767) return false;
    Gpu_River_Dispatch::Packet packet;
    (void)build_region(rx,rz,&packet);
    if(!packet.valid()) return false;
    out=std::move(packet);return true;
}

std::shared_ptr<const Gpu_River_Dispatch::CompactPacket> River_Network::gpu_compact_region(int rx,int rz) const {
    if(m_lattice_hydrology)return {};
    if(!Gpu_River_Dispatch::valid_region(rx,rz)||m_sea_level < -32768||m_sea_level>32767)return {};
    auto region=fetch_region(rx,rz);
    if(region->compact.graph.empty())return {};
    return {region,&region->compact};
}

std::shared_ptr<const Gpu_River_Dispatch::CompactPacket> River_Network::try_gpu_compact_region(int rx,int rz) const {
    if(m_lattice_hydrology)return {};
    if(!Gpu_River_Dispatch::valid_region(rx,rz)||m_sea_level < -32768||m_sea_level>32767)return {};
    auto region=m_regions.try_get(region_key(rx,rz));
    if(!region||region->compact.graph.empty())return {};
    return {region,&region->compact};
}

River_Network::Column River_Network::column_at(int world_x, int world_z) const {
    const int rx = floordiv(world_x, kRegion);
    const int rz = floordiv(world_z, kRegion);
    const int64_t key = region_key(rx, rz);
    auto region = t_last_region.owner == m_id && t_last_region.key == key
        ? t_last_region.region.lock() : std::shared_ptr<const Region>{};
    if (!region) {
        static const bool directDry=[]{const char* v=std::getenv("OPTICRAFT_RIVER_DIRECT_DRY_COLUMN");return !v||v[0]!='0';}();
        if(directDry&&m_lattice_hydrology&&world_x>=INT32_MIN+1024&&world_x<=INT32_MAX-1024&&
           world_z>=INT32_MIN+1024&&world_z<=INT32_MAX-1024){
            // A ready snapshot is still cheaper than reevaluating the anchors.
            region=m_regions.try_get(key);
            if(!region){
                // Same four aligned integer heights and nearest-rounded
                // bilinear interpolation as both lattice publication paths.
                // Ground <= sea is never painted with river/lake/fall.
                const int dx=int(uint32_t(world_x)&3u),dz=int(uint32_t(world_z)&3u);
                const int ax=world_x-dx,az=world_z-dz;
                const auto h=[&](int x,int z){return int64_t(m_height(x,z));};
                const int64_t a=h(ax,az)*(4-dx)+(dx?h(ax+4,az)*dx:0);
                const int64_t b=dz?(h(ax,az+4)*(4-dx)+(dx?h(ax+4,az+4)*dx:0)):0;
                const int64_t numerator=a*(4-dz)+b*dz+8;
                const int64_t top=numerator/16-(numerator%16<0);
                if(top<=m_sea_level){Column dry;dry.top=int(top);return dry;}
            }
        }
        if(!region)region = fetch_region(rx, rz);
        t_last_region.owner = m_id;
        t_last_region.key = key;
        t_last_region.region = region;
    }
    const int lx = world_x - region->x0;
    const int lz = world_z - region->z0;
    return region->point_at(lx,lz);
}

void River_Network::copy_chunk_columns(int chunk_x,int chunk_z,std::span<Column,32*32> out) const {
    constexpr int side=32;
    static_assert(kRegion%side==0);
    const int wx=chunk_x*side,wz=chunk_z*side;
    const int rx=floordiv(wx,kRegion),rz=floordiv(wz,kRegion);
    const auto region=fetch_region(rx,rz);
    const size_t lx=size_t(wx-region->x0),lz=size_t(wz-region->z0);
    if(region->lattice){
        const auto tile=region->tile(int(lx/side),int(lz/side));
        std::copy(tile->begin(),tile->end(),out.begin());
    }else if(!region->dry_anchors.empty()){
        for(size_t z=0;z<side;++z)for(int x=0;x<side;++x)out[z*side+x]=region->at(lx+x,lz+z);
    }else for(size_t z=0;z<side;++z)
        std::copy_n(region->cols.data()+(lz+z)*kRegion+lx,side,out.data()+z*side);
}

std::optional<River_Network::Column> River_Network::try_column_at(int x,int z) const {
    const int rx=floordiv(x,kRegion),rz=floordiv(z,kRegion);const auto key=region_key(rx,rz);
    const auto region=m_regions.try_get(key);if(!region)return {};
    return region->ready_point(x-region->x0,z-region->z0);
}

River_Kind River_Network::kind_at(int world_x, int world_y, int world_z) const {
    // Near the shore one scalar overlay query used to open the whole watershed,
    // even when this point is dry in the *integer* published lattice. Reuse a
    // hot region; on a cold point evaluate precisely the four contributing
    // heights and the original rounded bilinear expression first.
    static const bool dryPoint=[]{
        const char* value=std::getenv("OPTICRAFT_WORLDGEN_DRY_POINT");
        return !value || value[0]!='0';
    }();
    if(dryPoint && m_lattice_hydrology && world_y<=m_sea_level+1 &&
       world_x>=INT32_MIN+1024 && world_x<=INT32_MAX-1024 &&
       world_z>=INT32_MIN+1024 && world_z<=INT32_MAX-1024) {
        const auto key=region_key(floordiv(world_x,kRegion),floordiv(world_z,kRegion));
        if(t_last_region.owner!=m_id || t_last_region.key!=key || t_last_region.region.expired()) {
            const int dx=int(uint32_t(world_x)&3u),dz=int(uint32_t(world_z)&3u);
            const int ax=world_x-dx,az=world_z-dz;
            const auto h=[&](int x,int z){return int64_t(m_height(x,z));};
            const int64_t a=h(ax,az)*(4-dx)+(dx?h(ax+4,az)*dx:0);
            const int64_t b=dz?(h(ax,az+4)*(4-dx)+(dx?h(ax+4,az+4)*dx:0)):0;
            const int64_t roundedNumerator=a*(4-dz)+b*dz+8;
            if(roundedNumerator<int64_t(m_sea_level+1)*16)return River_Kind::None;
        }
    }
    const Column col = column_at(world_x, world_z);
    if (!col.river || world_y <= col.bed) return River_Kind::None;
    if (world_y <= col.water) return River_Kind::Water;   // вода в том числе над рельефом (озёра)
    if (world_y > col.top) return River_Kind::None;
    return River_Kind::Air;
}

void River_Network::trace_cache_usage() const {
    if(!Mesh_Trace::on())return;
    const auto trace=[](int kind,const auto& cache){
        const auto u=cache.try_usage();
        Mesh_Trace::event("org_generation_cache",kind,u?u->ready:0,u?u->pending:0,u?u->payload_bytes:0,bool(u),0);
    };
    trace(0,m_regions);trace(1,m_lattice_anchors);
    const auto u=Region_Cache<Lattice_Tile,true>::global_usage();
    Mesh_Trace::event("org_generation_cache",2,u.ready,0,u.payload_bytes,1,1);
}
