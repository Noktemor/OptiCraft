#include "world/fluids/Waterlogged.h"
#include "world/blocks/Block_Shapes.h"
#include "utils/configs/Config_World.h"
#include "utils/profiling/Profiler.h"
#include "world/fluids/Fluid_Simulator.h"
#include "world/fluids/Sponge.h"

#include "world/chunks/Chunk_Manager.h"

#include <algorithm>
#include <chrono>

namespace {
    // Четыре горизонтальных направления (порядок как у Direction.Plane.HORIZONTAL).
    constexpr glm::ivec3 k_horizontal[4] = {{0, 0, -1}, {1, 0, 0}, {0, 0, 1}, {-1, 0, 0}};
    constexpr int k_opposite[4] = {2, 3, 0, 1};
    constexpr glm::ivec3 k_down{0, -1, 0};
    constexpr glm::ivec3 k_up{0, 1, 0};
    constexpr int k_far = 1000;   // "обрыва не нашли"

    struct Cell {
        Block_Types type = Block_Types::Air;
        uint8_t meta = 0;
        bool loaded = false;
    };

    // Чанк, из которого читали последним. Соседние клетки почти всегда лежат в одном чанке, поэтому
    // повторный поиск в хеш-таблице чанков не нужен. Кэш сбрасывается на входе в update/notify_changed:
    // между кадрами чанк мог быть выгружен или заменён.
    struct Last_Chunk {
        const Chunk_Manager* owner = nullptr;
        glm::ivec3 key{0};
        Chunk* chunk = nullptr;
        bool valid = false;
    };
    Last_Chunk g_last_chunk;
    void reset_chunk_cache() { g_last_chunk.valid = false; }

    // Клетка мира; за пределами загруженных чанков и высот мира loaded = false.
    Cell read_cell(Chunk_Manager& chunks, const glm::ivec3& p) {
        Cell cell;
        if (p.y < Config::world_min_y || p.y > Config::world_max_y) return cell;
        const glm::ivec3 c = chunks.get_chunk_coords_for_world(p.x, p.y, p.z);
        Chunk* chunk;
        if (g_last_chunk.valid && g_last_chunk.owner == &chunks && g_last_chunk.key == c) {
            chunk = g_last_chunk.chunk;
        } else {
            chunk = chunks.get_chunk(c.x, c.y, c.z);
            g_last_chunk = {&chunks, c, chunk, true};
        }
        if (!chunk) return cell;
        const int lx = p.x - c.x * Config::chunk_size;
        const int ly = p.y - c.y * Config::chunk_height;
        const int lz = p.z - c.z * Config::chunk_size;
        cell.type = chunk->get_block(lx, ly, lz);
        cell.meta = chunk->get_meta(lx, ly, lz);
        cell.loaded = true;
        return cell;
    }

    bool is_liquid(Block_Types type) { return get_block_props(type).state == Block_State::Liquid; }
    bool logged(const Cell& c){return c.loaded&&Waterlogged::wet(get_block_props(c.type).shape,c.meta);}

    // The full half seals its vertical face; a stair can also seal
    // a lateral face in the remaining half.
    bool source_open(Chunk_Manager& chunks,const Cell& c,glm::ivec3 p,glm::ivec3 dir){
        if(!logged(c))return true;
        const auto shape=get_block_props(c.type).shape;
        if(!Half_Block::supported(shape))return true;
        const bool upper=Half_Block::upper(c.meta);
        if(dir.y!=0)return upper ? dir.y<0 : dir.y>0;
        if(shape==Block_Shape::Slab)return true;
        const auto forward=k_horizontal[c.meta&3u];
        const auto a=read_cell(chunks,p+forward),b=read_cell(chunks,p-forward);
        const auto meta=stairs_effective_meta(c.meta,a.loaded&&get_block_props(a.type).shape==Block_Shape::Stairs,a.meta,
            b.loaded&&get_block_props(b.type).shape==Block_Shape::Stairs,b.meta);
        Shape_Box boxes[16];const auto n=shape_boxes(shape,meta,boxes);
        int closed=0;
        for(int i=0;i<n;++i){
            const auto& box=boxes[i];if(upper ? box.hi.y>.5f : box.lo.y<.5f)continue;
            if((dir.x>0&&box.hi.x==1.f)||(dir.x<0&&box.lo.x==0.f)||
               (dir.z>0&&box.hi.z==1.f)||(dir.z<0&&box.lo.z==0.f))++closed;
        }
        return closed<2;
    }

    // Состояние жидкости клетки. amount: источник и падающая вода — 8, течение — 8 - level (1..7).
    struct Fluid_State {
        bool empty = true;
        bool source = false;
        bool falling = false;
        int amount = 0;

        bool operator==(const Fluid_State& o) const {
            return empty == o.empty && source == o.source && falling == o.falling && amount == o.amount;
        }
    };

    Fluid_State make_source() { return {false, true, false, 8}; }
    Fluid_State make_flowing(int amount, bool falling) { return {false, false, falling, amount}; }

    Fluid_State state_of(const Cell& cell, Block_Types fluid) {
        if(fluid==Block_Types::Water&&logged(cell))return make_source();
        if (!cell.loaded || Waterlogged::medium(cell.type) != fluid) return {};
        if (cell.meta & Block_Meta::fluid_falling_bit) return make_flowing(8, true);
        const int level = cell.meta & Block_Meta::fluid_level_mask;
        if (level == 0) return make_source();
        return make_flowing(8 - level, false);
    }

    uint8_t encode(const Fluid_State& s) {
        if (s.source) return 0;
        if (s.falling) return Block_Meta::fluid_falling_bit;
        return static_cast<uint8_t>(8 - s.amount);
    }

    // Блок, который жидкость может вытеснить: воздух или мелкая растительность (её смывает).
    bool replaceable(Block_Types type) {
        if (type == Block_Types::Air) return true;
        if (Waterlogged::aquatic(type)) return false; // already contains water
        const Block_Properties& props = get_block_props(type);
        return props.state != Block_State::Liquid && !props.is_solid &&
               props.mesh_style == Block_Mesh_Style::XStyle;
    }

    // "canSpreadTo": в эту клетку можно налить жидкость.
    bool can_spread_to(const Cell& cell) { return cell.loaded && replaceable(cell.type); }

    // "isWaterHole": клетка под клеткой — пропасть для течения (воздух/растение или вода того же вида).
    bool is_hole(const Cell& below, Block_Types fluid) {
        if (!below.loaded) return false;
        return Waterlogged::medium(below.type) == fluid || replaceable(below.type);
    }

    // "canPassThrough": через клетку жидкость может течь горизонтально (источники не пропускают).
    bool pass_through(const Cell& cell, Block_Types fluid) {
        if (!cell.loaded) return false;
        if (Waterlogged::medium(cell.type) == fluid) return !state_of(cell, fluid).source;
        return replaceable(cell.type);
    }

    // "getNewLiquid": какой жидкостью клетка должна стать по своим соседям.
    Fluid_State compute_new_state(Chunk_Manager& chunks, const glm::ivec3& pos, Block_Types fluid,
                                  const Block_Properties& params) {
        int strongest = 0;
        int sources = 0;
        for (const glm::ivec3& d : k_horizontal) {
            const auto neighbor=read_cell(chunks,pos+d);
            if(fluid==Block_Types::Water&&!source_open(chunks,neighbor,pos+d,-d))continue;
            const Fluid_State s = state_of(neighbor, fluid);
            if (s.empty) continue;
            if (s.source) ++sources;
            strongest = std::max(strongest, s.amount);
        }

        if (params.fluid_infinite && sources >= 2) {
            const Cell below = read_cell(chunks, pos + k_down);
            if (below.loaded &&
                (get_block_props(below.type).is_solid || state_of(below, fluid).source)) {
                return make_source();
            }
        }

        const auto above=read_cell(chunks,pos+k_up);
        if (!state_of(above, fluid).empty&&(fluid!=Block_Types::Water||source_open(chunks,above,pos+k_up,k_down)))
            return make_flowing(8, true);

        const int amount = strongest - params.fluid_drop_off;
        if (amount <= 0) return {};
        return make_flowing(amount, false);
    }

    int source_neighbors(Chunk_Manager& chunks, const glm::ivec3& pos, Block_Types fluid) {
        int n = 0;
        for (const glm::ivec3& d : k_horizontal) {
            const auto c=read_cell(chunks,pos+d);
            if(state_of(c,fluid).source&&(fluid!=Block_Types::Water||source_open(chunks,c,pos+d,-d)))++n;
        }
        return n;
    }

    // "getSlopeDistance": число шагов до ближайшего обрыва в этом направлении (k_far — нет).
    int slope_distance(Chunk_Manager& chunks, const glm::ivec3& pos, int distance, int from_dir,
                       Block_Types fluid, const Block_Properties& params) {
        int best = k_far;
        for (int d = 0; d < 4; ++d) {
            if (d == from_dir) continue;
            const glm::ivec3 np = pos + k_horizontal[d];
            if (!pass_through(read_cell(chunks, np), fluid)) continue;
            if (is_hole(read_cell(chunks, np + k_down), fluid)) return distance;
            if (distance < params.fluid_slope_distance) {
                best = std::min(best, slope_distance(chunks, np, distance + 1, k_opposite[d],
                                                     fluid, params));
            }
        }
        return best;
    }

    // Проставляет жидкость в клетку и назначает ей тик (замена сообщает соседям через notify_changed).
    void place(Chunk_Manager& chunks, Fluid_Simulator& sim, const glm::ivec3& pos,
               Block_Types fluid, const Fluid_State& state, const Block_Properties& params) {
        chunks.set_block_world(pos.x, pos.y, pos.z, fluid, encode(state));
        sim.schedule(pos, params.fluid_tick_delay);
    }

    // "spreadToSides": растекание в стороны (только к ближайшим обрывам, если они есть).
    void spread_to_sides(Chunk_Manager& chunks, Fluid_Simulator& sim, const glm::ivec3& pos,
                         const Fluid_State& state, Block_Types fluid, const Block_Properties& params) {
        const int next_amount = state.falling ? 7 : state.amount - params.fluid_drop_off;
        if (next_amount <= 0) return;

        const auto from=read_cell(chunks,pos);
        int best = k_far + 1;
        int chosen[4];
        int chosen_count = 0;
        for (int d = 0; d < 4; ++d) {
            const glm::ivec3 np = pos + k_horizontal[d];
            if(fluid==Block_Types::Water&&!source_open(chunks,from,pos,k_horizontal[d]))continue;
            if (!pass_through(read_cell(chunks, np), fluid)) continue;

            const int distance = is_hole(read_cell(chunks, np + k_down), fluid)
                ? 0
                : slope_distance(chunks, np, 1, k_opposite[d], fluid, params);
            if (distance < best) chosen_count = 0;
            if (distance <= best) {
                chosen[chosen_count++] = d;
                best = distance;
            }
        }

        for (int i = 0; i < chosen_count; ++i) {
            const glm::ivec3 np = pos + k_horizontal[chosen[i]];
            const Cell target = read_cell(chunks, np);
            if (!can_spread_to(target)) continue;
            const Fluid_State fresh = compute_new_state(chunks, np, fluid, params);
            if (fresh.empty) continue;
            place(chunks, sim, np, fluid, fresh, params);
        }
    }

    // "spread": сначала вниз; в стороны — если вниз нельзя (или клетка — источник).
    void spread(Chunk_Manager& chunks, Fluid_Simulator& sim, const glm::ivec3& pos,
                const Fluid_State& state, Block_Types fluid, const Block_Properties& params) {
        const glm::ivec3 below_pos = pos + k_down;
        const Cell below = read_cell(chunks, below_pos);
        if (can_spread_to(below)) {
            const Fluid_State below_state = compute_new_state(chunks, below_pos, fluid, params);
            if (!below_state.empty) {
                place(chunks, sim, below_pos, fluid, below_state, params);
                if (source_neighbors(chunks, pos, fluid) >= 3) {
                    spread_to_sides(chunks, sim, pos, state, fluid, params);
                }
                return;
            }
        }
        if (state.source || !is_hole(below, fluid)) {
            spread_to_sides(chunks, sim, pos, state, fluid, params);
        }
    }

    void tick_cell(Chunk_Manager& chunks, Fluid_Simulator& sim, const glm::ivec3& pos,const Cell& cell) {
        if (!cell.loaded || (!is_liquid(Waterlogged::medium(cell.type))&&!logged(cell))) return;

        const Block_Types fluid = logged(cell)?Block_Types::Water:Waterlogged::medium(cell.type);
        const Block_Properties& params = get_block_props(fluid);
        Fluid_State state = state_of(cell, fluid);
        if(cell.type==Lily_Pad::block){
            const auto above=read_cell(chunks,pos+k_up);
            if(above.loaded&&above.type!=Block_Types::Air){
                // A covered leaf cannot remain at a joined waterline.
                if(chunks.set_plant_block_world(pos,Block_Types::Water,Waterlogged::level(cell.meta)))
                    sim.schedule(pos,params.fluid_tick_delay);
                return;
            }
        }


        if (!state.source) {
            const Fluid_State fresh = compute_new_state(chunks, pos, fluid, params);
            if (fresh.empty) {
                chunks.set_block_world(pos.x, pos.y, pos.z, Block_Types::Air);   // течение отступило
                return;
            }
            if (!(fresh == state)) {
                chunks.set_block_world(pos.x, pos.y, pos.z, cell.type, encode(fresh));
                sim.schedule(pos, params.fluid_tick_delay);
                state = fresh;
            }
        }
        spread(chunks, sim, pos, state, fluid, params);
    }
}

void Fluid_Simulator::schedule(const glm::ivec3& position, int delay_ticks) {
    const uint64_t due = m_tick + static_cast<uint64_t>(std::max(1, delay_ticks));
    if (m_queue.schedule(position, due, m_sequence)) ++m_sequence;
}

void Fluid_Simulator::schedule_frost(glm::ivec3 p,int delay_ticks) {
    if(m_frost_queue.schedule(p,m_tick+uint64_t(std::max(1,delay_ticks)),m_sequence))++m_sequence;
}

void Fluid_Simulator::notify_changed(Chunk_Manager& chunks, const glm::ivec3& position) {
    reset_chunk_cache();
    static constexpr glm::ivec3 k_around[7] = {
        {0, 0, 0}, {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}
    };
    bool changedToWater=false;
    for (const glm::ivec3& d : k_around) {
        const glm::ivec3 p = position + d;
        const Cell cell = read_cell(chunks, p);
        if (!cell.loaded) continue;
        if (d==glm::ivec3(0))changedToWater=Waterlogged::medium(cell.type)==Block_Types::Water||logged(cell);
        if (cell.type==Block_Types::Sponge && (changedToWater || d==glm::ivec3(0))){
            schedule(p,1);
        }else if(logged(cell)||Waterlogged::aquatic(cell.type)){
            schedule(p,get_block_props(Block_Types::Water).fluid_tick_delay);
        }else if(is_liquid(cell.type)){
            schedule(p, get_block_props(cell.type).fluid_tick_delay);
        }
    }
}

void Fluid_Simulator::update(Chunk_Manager& chunks, float delta_time) {
    OC_ZONE("Fluid::update");
    reset_chunk_cache();
    if (m_queue.empty() && m_frost_queue.empty()) {
        m_accumulator = 0.0f;   // без работы время не копим: иначе после паузы был бы всплеск тиков
        return;
    }

    m_accumulator = std::min(m_accumulator + delta_time, 0.5f);
    int budget = Config::fluid_max_updates_per_frame;
    int processed = 0;
    // Мягкий бюджет: неделимую операцию над одной клеткой не прерываем.
    // Проверяем срок перед следующей клеткой, а не после пачки из восьми.
    // Первую подошедшую клетку обрабатываем даже при просроченном бюджете.
    using Clock = std::chrono::steady_clock;
    const auto deadline = Clock::now() + std::chrono::milliseconds(2);
    bool exhausted = false;

    while (m_accumulator >= Config::fluid_tick_seconds) {
        m_accumulator -= Config::fluid_tick_seconds;
        ++m_tick;

        // A normal water event already queued for the cell must not thaw it
        // early. Melt events have their own heap and share the fluid budget.
        for(unsigned n=0;n<16&&budget>0&&!m_frost_queue.empty()&&m_frost_queue.next_due()<=m_tick;++n){
            if(processed!=0&&Clock::now()>=deadline){exhausted=true;break;}
            const auto p=m_frost_queue.pop().position;
            const auto c=read_cell(chunks,p);
            if(c.loaded&&c.type==Block_Types::Frost_Sheet)
                if(!chunks.set_block_world(p.x,p.y,p.z,Block_Types::Water,0))schedule_frost(p,1);
            ++processed;--budget;
        }

        while (!m_queue.empty() && m_queue.next_due() <= m_tick && budget > 0) {
            if (processed != 0 && Clock::now() >= deadline) {
                exhausted = true;
                break;
            }
            const auto entry = m_queue.pop();
            const auto current=read_cell(chunks,entry.position);
            if(current.loaded && current.type==Block_Types::Sponge){
                const auto water=Sponge::collect(entry.position,[&](const glm::ivec3& p){
                    const auto cell=read_cell(chunks,p);
                    return cell.loaded&&(Waterlogged::medium(cell.type)==Block_Types::Water||logged(cell));
                });
                if(water.count){
                    // A single journal commits wet sponge and drained cells
                    // together, so a rejected edit never removes free water.
                    try{
                        std::vector<std::pair<glm::ivec3,Block_Types>> writes;
                        std::vector<uint8_t> metadata;
                        writes.reserve(water.count+1);
                        metadata.reserve(water.count+1);
                        for(std::size_t i=0;i<water.count;++i){
                            const auto p=water.cells[i];
                            const auto c=read_cell(chunks,p);
                            const bool preserve=logged(c);
                            writes.emplace_back(p,preserve?c.type:Block_Types::Air);
                            metadata.push_back(preserve?Waterlogged::drain(c.meta):0);
                        }
                        writes.emplace_back(entry.position,Block_Types::Wet_Sponge);
                        metadata.push_back(0);
                        if(!chunks.set_blast_blocks_world(writes,metadata))schedule(entry.position,1);
                    }catch(const std::bad_alloc&){schedule(entry.position,1);}
                }
                // Absorption can do up to 65 writes; charge accordingly.
                budget-=static_cast<int>(water.count);
            }else{
                tick_cell(chunks, *this, entry.position,current);
            }
            ++processed;
            --budget;
        }
        if (budget <= 0 || exhausted) break;   // остаток досчитаем в следующем кадре (сроки просрочены — ничего не теряется)
    }
    if (processed) {
        OC_PLOT("Fluid scheduled cells", m_queue.size());
        OC_PLOT("Fluid processed cells", processed);
    }
}

void Fluid_Simulator::clear() {
    m_queue.clear();
    m_frost_queue.clear();
    m_accumulator = 0.0f;
}
