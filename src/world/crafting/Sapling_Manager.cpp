#include "world/crafting/Soil_Blocks.h"
#include "world/crafting/Sapling_Manager.h"
#include "world/crafting/Crop_Manager.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/Tree_Generator.h"
#include "math/Fast_Rng.h"
#include "utils/logging/Logger.h"
#include <algorithm>
#include <limits>
#include <cmath>
#include <sstream>

namespace {
    constexpr float k_ticks_per_second = 20.0f;
    constexpr float k_retry_ticks = 100.0f;   // 5 секунд до новой попытки, если место занято

    // Длительность роста в тиках (20 тиков = 1 секунда) для маленькой / средней / большой ели.
    constexpr float k_single_min = 600.0f,  k_single_max = 1200.0f;
    constexpr float k_medium_min = 800.0f,  k_medium_max = 1900.0f;
    constexpr float k_large_min  = 2500.0f, k_large_max  = 4200.0f;

    // Блоки, которые дерево может занять без разрушения: воздух, трава/цветы (не твёрдые),
    // листва других деревьев. Жидкость, камень, брёвна и т.п. — место занято.
    bool free_for_tree(Block_Types block) {
        switch (block) {
            case Block_Types::Air:
            case Block_Types::Oak_Leaf:
            case Block_Types::Birch_Leaves:
            case Block_Types::Spruce_Leaves:
            case Block_Types::Jungle_Leaves:
            case Block_Types::Acacia_Leaves:
            case Block_Types::Slimewood_Leaves:
            case Block_Types::Beech_Leaves:
            case Block_Types::Redwood_Leaves:
            case Block_Types::Mangrove_Leaves:
            case Block_Types::Willow_Leaves:
            case Block_Types::Skywood_Leaves:
            case Block_Types::Glowwood_Leaves:
            case Block_Types::Baobab_Leaves:
            case Block_Types::Palm_Leaves:
            case Block_Types::Cherry_Leaves:
            case Block_Types::Aspen_Leaves:
                return true;
            default:
                break;
        }
        const Block_Properties& props = get_block_props(block);
        return !props.is_solid && props.state != Block_State::Liquid;
    }

    // Все чанки, которые покрывает коробка [lo, hi] в мировых координатах, загружены.
    bool box_loaded(const Chunk_Manager& chunk_manager, const glm::ivec3& lo, const glm::ivec3& hi) {
        const glm::ivec3 c_lo = chunk_manager.get_chunk_coords_for_world(lo.x, lo.y, lo.z);
        const glm::ivec3 c_hi = chunk_manager.get_chunk_coords_for_world(hi.x, hi.y, hi.z);
        for (int cy = c_lo.y; cy <= c_hi.y; ++cy)
            for (int cz = c_lo.z; cz <= c_hi.z; ++cz)
                for (int cx = c_lo.x; cx <= c_hi.x; ++cx)
                    if (!chunk_manager.is_chunk_loaded(cx, cy, cz)) return false;
        return true;
    }
}

namespace {
    Tree_Type tree_of(Block_Types sapling) {
        switch (sapling) {
            case Block_Types::Oak_Sapling:       return Tree_Type::Oak;
            case Block_Types::Birch_Sapling:     return Tree_Type::Birch;
            case Block_Types::Jungle_Sapling:    return Tree_Type::Jungle;
            case Block_Types::Acacia_Sapling:    return Tree_Type::Acacia;
            case Block_Types::Slimewood_Sapling: return Tree_Type::Slimewood;
            case Block_Types::Beech_Sapling:     return Tree_Type::Beech;
            case Block_Types::Redwood_Sapling:   return Tree_Type::Redwood;
            case Block_Types::Mangrove_Sapling:  return Tree_Type::Mangrove;
            case Block_Types::Willow_Sapling:    return Tree_Type::Willow;
            case Block_Types::Skywood_Sapling:   return Tree_Type::Skywood;
            case Block_Types::Glowwood_Sapling:  return Tree_Type::Glowwood;
            case Block_Types::Baobab_Sapling:    return Tree_Type::Baobab;
            case Block_Types::Palm_Sapling:      return Tree_Type::Palm;
            case Block_Types::Cherry_Sapling:    return Tree_Type::Cherry;
            case Block_Types::Aspen_Sapling:     return Tree_Type::Aspen;
            default:                             return Tree_Type::Spruce;
        }
    }
}

bool Sapling_Manager::is_sapling(Block_Types type) {
    switch (type) {
        case Block_Types::Spruce_Sapling:
        case Block_Types::Oak_Sapling:
        case Block_Types::Birch_Sapling:
        case Block_Types::Jungle_Sapling:
        case Block_Types::Acacia_Sapling:
        case Block_Types::Slimewood_Sapling:
        case Block_Types::Beech_Sapling:
        case Block_Types::Redwood_Sapling:
        case Block_Types::Mangrove_Sapling:
        case Block_Types::Willow_Sapling:
        case Block_Types::Skywood_Sapling:
        case Block_Types::Glowwood_Sapling:
        case Block_Types::Baobab_Sapling:
        case Block_Types::Palm_Sapling:
        case Block_Types::Cherry_Sapling:
        case Block_Types::Aspen_Sapling:
            return true;
        default:
            return false;
    }
}

Sapling_Manager::Sapling_Manager() : m_rng(std::random_device{}()) {}

bool Sapling_Manager::can_grow_on(Block_Types ground) {
    return ground == Block_Types::Grass || ground == Block_Types::Dirt || ground==Soil_Blocks::coarse_dirt || ground==Soil_Blocks::podzol ||
           ground == Block_Types::Mud || ground == Block_Types::Sand ||
           ground == Block_Types::Cloud_Stone || ground == Block_Types::Mossy_Stone;
}

std::vector<glm::ivec3> Sapling_Manager::cells_of(const glm::ivec3& origin, int size) {
    std::vector<glm::ivec3> cells;
    cells.reserve(static_cast<size_t>(size * size));
    for (int dz = 0; dz < size; ++dz)
        for (int dx = 0; dx < size; ++dx)
            cells.emplace_back(origin.x + dx, origin.y, origin.z + dz);
    return cells;
}

bool Sapling_Manager::is_cell(const glm::ivec3& pos, const glm::ivec3& origin, int size) const {
    return pos.y == origin.y &&
           pos.x >= origin.x && pos.x < origin.x + size &&
           pos.z >= origin.z && pos.z < origin.z + size;
}

bool Sapling_Manager::group_loaded(const Chunk_Manager& chunk_manager, const glm::ivec3& origin, int size) const {
    const glm::ivec3 lo = origin;
    const glm::ivec3 hi(origin.x + size - 1, origin.y, origin.z + size - 1);
    return box_loaded(chunk_manager, lo, hi);
}

float Sapling_Manager::roll_total(int size, Block_Types species) {
    // Одиночные деревья других видов растут как маленькая ель.
    if (species != Block_Types::Spruce_Sapling) return std::uniform_real_distribution<float>(k_single_min, k_single_max)(m_rng);
    if (size >= 3) return std::uniform_real_distribution<float>(k_large_min, k_large_max)(m_rng);
    if (size == 2) return std::uniform_real_distribution<float>(k_medium_min, k_medium_max)(m_rng);
    return std::uniform_real_distribution<float>(k_single_min, k_single_max)(m_rng);
}

void Sapling_Manager::make_single(const glm::ivec3& pos, Block_Types species) {
    auto [member, inserted] = m_member_origin.try_emplace(pos, pos);
    if (!inserted) return;
    try {
        auto [group, created] = m_groups.try_emplace(pos);
        Group g;
        g.species = species;
        g.total = roll_total(1, species);
        group->second = g;
    } catch (...) {
        m_member_origin.erase(member);
        throw;
    }
}

void Sapling_Manager::replace_groups(
    const std::vector<glm::ivec3>& old_origins,
    const std::vector<std::pair<glm::ivec3, Group>>& replacements,
    const std::vector<glm::ivec3>& removed) {
    std::vector<glm::ivec3> inserted;
    inserted.reserve(replacements.size());
    try {
        for (const auto& [origin, g] : replacements)
            if (m_groups.try_emplace(origin).second) inserted.push_back(origin);
    } catch (...) {
        for (const auto& origin : inserted) m_groups.erase(origin);
        throw;
    }
    // All replacement nodes and all existing member keys now exist. No allocation in commit.
    for (const auto& [origin, spec] : replacements) {
        Group g = spec;
        g.total = roll_total(g.size, g.species);
        m_groups.at(origin) = g;
        for (int dz=0; dz<g.size; ++dz) for (int dx=0; dx<g.size; ++dx)
            m_member_origin.at(origin+glm::ivec3(dx,0,dz)) = origin;
    }
    for (const auto& c : removed) m_member_origin.erase(c);
    for (const auto& origin : old_origins)
        if (std::none_of(replacements.begin(), replacements.end(), [&](const auto& v){return v.first==origin;}))
            m_groups.erase(origin);
}

// Ищет квадрат 3x3, затем 2x2 с pos внутри, который целиком состоит из саженцев, чьи группы меньше
// квадрата (одиночные или 2x2 для 3x3). Такой квадрат становится новой группой с новым таймером.
// Группы, которые попали в квадрат, распускаются; их оставшиеся саженцы пробуют сложиться заново.
void Sapling_Manager::form_group_around(const glm::ivec3& pos) {
    auto own = m_member_origin.find(pos);
    if (own == m_member_origin.end() || m_groups.at(own->second).species != Block_Types::Spruce_Sapling) return;

    for (int size : {3, 2}) {
        for (int ox = pos.x - size + 1; ox <= pos.x; ++ox) {
            for (int oz = pos.z - size + 1; oz <= pos.z; ++oz) {
                const glm::ivec3 origin(ox, pos.y, oz);
                const std::vector<glm::ivec3> cells = cells_of(origin, size);

                bool ready = true;
                for (const glm::ivec3& c : cells) {
                    auto mi = m_member_origin.find(c);
                    if (mi == m_member_origin.end() || m_groups.at(mi->second).size >= size ||
                        m_groups.at(mi->second).species != Block_Types::Spruce_Sapling) {
                        ready = false;
                        break;
                    }
                }
                if (!ready) continue;

                // Build the complete local replacement plan before touching either index.
                std::vector<glm::ivec3> old_origins, leftovers;
                for (const auto& c : cells) {
                    const auto old_origin = m_member_origin.at(c);
                    if (std::find(old_origins.begin(),old_origins.end(),old_origin)!=old_origins.end()) continue;
                    old_origins.push_back(old_origin);
                    for (const auto& oc : cells_of(old_origin,m_groups.at(old_origin).size))
                        if (std::find(cells.begin(),cells.end(),oc)==cells.end()) leftovers.push_back(oc);
                }
                std::vector<std::pair<glm::ivec3,Group>> replacements;
                replacements.reserve(1+leftovers.size());
                Group g; g.size=size;
                replacements.emplace_back(origin,g);
                for (const auto& lo : leftovers) replacements.emplace_back(lo,Group{});
                replace_groups(old_origins,replacements,{});
                for (const auto& lo : leftovers) {
                    auto mi=m_member_origin.find(lo);
                    if (mi!=m_member_origin.end() && m_groups.at(mi->second).size==1)
                        form_group_around(lo);
                }
                return;
            }
        }
    }
}

void Sapling_Manager::release(const glm::ivec3& origin, const std::function<bool(const glm::ivec3&)>& alive) {
    const auto git = m_groups.find(origin);
    if (git == m_groups.end()) return;
    const auto species = git->second.species;
    const auto cells = cells_of(origin,git->second.size);
    std::vector<std::pair<glm::ivec3,Group>> replacements;
    std::vector<glm::ivec3> removed;
    for (const auto& c : cells) {
        if (alive(c)) { Group g; g.species=species; replacements.emplace_back(c,g); }
        else removed.push_back(c);
    }
    replace_groups({origin}, replacements, removed);
    // Regrouping is opportunistic: the split is already consistent even if it fails.
    try {
        for (const auto& [c,g] : replacements) {
            auto mi=m_member_origin.find(c);
            if (mi!=m_member_origin.end() && m_groups.at(mi->second).size==1) form_group_around(c);
        }
    } catch (const std::bad_alloc&) {}

}

void Sapling_Manager::plant(const glm::ivec3& pos, Block_Types sapling) {
    if (m_member_origin.count(pos)) return;
    make_single(pos, sapling);
    try { form_group_around(pos); } catch (const std::bad_alloc&) { /* single/group is valid */ }
}

bool Sapling_Manager::plant_world(const glm::ivec3& pos, Block_Types sapling, Chunk_Manager& world) {
    if (!is_sapling(sapling) || m_member_origin.contains(pos) ||
        pos.y<=Config::world_min_y || pos.y>Config::world_max_y ||
        std::abs(static_cast<long long>(pos.x))>10000000 ||
        std::abs(static_cast<long long>(pos.z))>10000000) return false;
    const auto below=pos-glm::ivec3(0,1,0);
    if (!box_loaded(world,below,pos) || !can_grow_on(world.get_block_world(below.x,below.y,below.z))) return false;
    const auto old=world.get_block_world(pos.x,pos.y,pos.z);
    if (is_sapling(old) || Crop_Manager::is_crop_block(old) ||
        (old!=Block_Types::Air && (get_block_props(old).is_solid || get_block_props(old).state==Block_State::Liquid))) return false;
    const auto rng=m_rng;
    bool added=false;
    try {
        const std::vector<std::pair<glm::ivec3,Block_Types>> writes{{pos,sapling}};
        std::vector<glm::ivec3> changed;
        make_single(pos,sapling);
        added=true;
        if (world.set_structure_blocks_world(writes,changed)) {
            // Group merging is optional and strongly exception-safe. The singleton
            // is already valid; never report failure after the grid commit.
            try { form_group_around(pos); } catch (const std::bad_alloc&) {}
            return true;
        }
    } catch (const std::bad_alloc&) {}
    if (added) { m_groups.erase(pos); m_member_origin.erase(pos); }
    m_rng=rng;
    return false;
}

void Sapling_Manager::remove(const glm::ivec3& pos) {
    auto it = m_member_origin.find(pos);
    if (it == m_member_origin.end()) return;
    const glm::ivec3 origin = it->second;
    release(origin, [&pos](const glm::ivec3& c) { return c != pos; });
}

void Sapling_Manager::clear() {
    m_member_origin.clear();
    m_groups.clear();
}

bool Sapling_Manager::try_grow(const glm::ivec3& origin, int size, Chunk_Manager& chunk_manager,
                               std::vector<glm::ivec3>& out_changed) {
    // Блок земли под саженцами; дерево стоит на нём, а ствол начинается с уровня саженцев.
    const int base_y = origin.y - 1;
    const int cx = origin.x + (size - 1) / 2;
    const int cz = origin.z + (size - 1) / 2;

    // 1) План дерева без записи в мир.
    std::vector<std::pair<glm::ivec3, Block_Types>> plan;
    const Tree_Generator::Block_Setter collect = [&plan](int x, int y, int z, Block_Types type) {
        plan.emplace_back(glm::ivec3(x, y, z), type);
    };
    const uint64_t variant_seed = static_cast<uint64_t>(m_rng());
    Fast_Rng rng(variant_seed);
    const Block_Types species = chunk_manager.get_block_world(origin.x, origin.y, origin.z);
    if (species != Block_Types::Spruce_Sapling) {
        Tree_Generator::place_tree(tree_of(species), origin.x, base_y, origin.z,
                                   collect, rng, variant_seed);
    } else {
        switch (size) {
            case 1:  Tree_Generator::place_tree(Tree_Type::Spruce, origin.x, base_y, origin.z,
                                                collect, rng, variant_seed); break;
            case 2:  Tree_Generator::place_spruce_medium(cx, base_y, cz, collect, rng); break;
            default: Tree_Generator::place_spruce_large(cx, base_y, cz, collect, rng); break;
        }
    }
    if (plan.empty()) return false;

    // 2) Все чанки коробки дерева должны быть загружены, иначе строить нельзя.
    glm::ivec3 lo(std::numeric_limits<int>::max());
    glm::ivec3 hi(std::numeric_limits<int>::min());
    for (const auto& [p, type] : plan) {
        lo = glm::min(lo, p);
        hi = glm::max(hi, p);
    }
    if (!box_loaded(chunk_manager, lo, hi)) return false;

    // 3) Место: каждый блок плана должен попасть в воздух, траву или листву. Клетки саженцев
    //    не в счёт: они освобождаются под ствол.
    for (const auto& [p, type] : plan) {
        const bool own_cell = is_cell(p, origin, size);
        if (own_cell) continue;
        if (!free_for_tree(chunk_manager.get_block_world(p.x, p.y, p.z))) return false;
    }

    // 4) Ставим одной пакетной записью: сначала очищаем клетки саженцев, потом пишем дерево.
    //    По одной клетке свет пересчитывался бы для каждого блока дерева (тысячи раз) — это и был фриз.
    std::vector<std::pair<glm::ivec3, Block_Types>> writes;
    writes.reserve(size * size + plan.size());
    for (const glm::ivec3& c : cells_of(origin, size)) writes.emplace_back(c, Block_Types::Air);
    for (const auto& [p, type] : plan) writes.emplace_back(p, type);
    if (!chunk_manager.set_structure_blocks_world(writes, out_changed)) return false;
    // No logging/allocation between successful commit and removal of the group.
    return true;
}

bool Sapling_Manager::fertilize(const glm::ivec3& pos,const Chunk_Manager& chunks){
    const auto member=m_member_origin.find(pos);if(member==m_member_origin.end())return false;
    auto it=m_groups.find(member->second);if(it==m_groups.end())return false;auto& g=it->second;
    if(g.progress>=g.total||g.retry>0||!group_loaded(chunks,it->first,g.size))return false;
    for(const auto& cell:cells_of(it->first,g.size)){
        auto c=chunks.get_chunk_coords_for_world(cell.x,cell.y-1,cell.z);
        if(!chunks.is_chunk_loaded(c.x,c.y,c.z)||chunks.get_block_world(cell.x,cell.y,cell.z)!=g.species||!can_grow_on(chunks.get_block_world(cell.x,cell.y-1,cell.z)))return false;
    }
    g.progress=std::min(g.total,g.progress+g.total*.25f);return true;
}

void Sapling_Manager::update(float delta_time, Chunk_Manager& chunk_manager, std::vector<glm::ivec3>& out_changed) {
    const float ticks = delta_time * k_ticks_per_second;

    // Снимок только резидентных origin: release() и try_grow() меняют m_groups.
    m_groups.resident_positions(chunk_manager, m_active_origins);
    for (const glm::ivec3& origin : m_active_origins) {
        auto git = m_groups.find(origin);
        if (git == m_groups.end()) continue;   // распущена при пересборке соседей
        const int size = git->second.size;

        if (!group_loaded(chunk_manager, origin, size)) continue;   // вне загруженной зоны не растём

        // Саженцы на месте? Если хоть один сломан или заменён — группа распадается.
        const Block_Types species = git->second.species;
        bool intact = true;
        for (const glm::ivec3& c : cells_of(origin, size)) {
            if (chunk_manager.get_block_world(c.x, c.y, c.z) != species) { intact = false; break; }
        }
        if (!intact) {
            release(origin, [&chunk_manager](const glm::ivec3& c) {
                return is_sapling(chunk_manager.get_block_world(c.x, c.y, c.z));
            });
            continue;
        }

        // Нижний чанк может быть выгружен: отсутствие данных не означает воздух.
        const auto support = chunk_manager.get_chunk_coords_for_world(origin.x, origin.y - 1, origin.z);
        if (!chunk_manager.is_chunk_loaded(support.x, support.y, support.z)) continue;
        // Земля под группой ещё на месте? Если нет — саженцы падают.
        if (!can_grow_on(chunk_manager.get_block_world(origin.x, origin.y - 1, origin.z))) {
            try {
                const auto cells=cells_of(origin,size);
                std::vector<std::pair<glm::ivec3,Block_Types>> writes;
                writes.reserve(cells.size());
                for (const auto& c:cells) writes.emplace_back(c,Block_Types::Air);
                if (!chunk_manager.set_structure_blocks_world(writes,out_changed)) continue;
                m_groups.erase(origin);
                for (const auto& c:cells) m_member_origin.erase(c);
            } catch (const std::bad_alloc&) { continue; }
            continue;
        }

        Group& g = git->second;
        if(ticks<=0.f)continue;
        if (g.retry > 0.0f) {
            g.retry -= ticks;
            continue;
        }
        g.progress += ticks;
        if (g.progress < g.total) continue;

        bool grown=false;
        try { grown=try_grow(origin,size,chunk_manager,out_changed); }
        catch (const std::bad_alloc&) { /* plan not committed */ }
        if (grown) {
            // No allocation after commit: erase group and all member keys in place.
            m_groups.erase(origin);
            for(int dz=0;dz<size;++dz) for(int dx=0;dx<size;++dx)
                m_member_origin.erase(origin+glm::ivec3(dx,0,dz));
        } else {
            // Места не хватает — пробуем позже, таймер сохраняем.
            g.retry = k_retry_ticks;
        }
    }
}

std::string Sapling_Manager::serialize() const {
    std::ostringstream out;
    for (const auto& [origin, g] : m_groups) {
        out << origin.x << ' ' << origin.y << ' ' << origin.z << ' ' << g.size << ' '
            << g.progress << ' ' << g.total << ' ' << static_cast<int>(g.species) << '\n';
    }
    return out.str();
}

void Sapling_Manager::deserialize(const std::string& text) {
    decltype(m_groups) groups;
    decltype(m_member_origin) members;
    std::istringstream in(text);
    in.exceptions(std::ios::badbit);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream fields(line);
        fields.exceptions(std::ios::badbit);
        glm::ivec3 origin;
        int size = 1;
        float progress = 0.0f, total = 0.0f;
        if (!(fields >> origin.x >> origin.y >> origin.z >> size >> progress >> total)) continue;
        int species = static_cast<int>(Block_Types::Spruce_Sapling);   // старые файлы — только ели
        fields >> species;
        if (size < 1 || size > 3 || origin.x < -10000000 || origin.x > 10000000-size ||
            origin.z < -10000000 || origin.z > 10000000-size ||
            origin.y < Config::world_min_y || origin.y > Config::world_max_y ||
            !std::isfinite(progress) || !std::isfinite(total)) continue;
        Group g;
        g.size = size;
        g.species = is_sapling(static_cast<Block_Types>(species)) ? static_cast<Block_Types>(species)
                                                                  : Block_Types::Spruce_Sapling;
        if (g.species != Block_Types::Spruce_Sapling) g.size = 1;
        g.progress = std::max(0.0f, progress);
        g.total = std::max(1.0f, total);
        const auto cells = cells_of(origin, g.size);
        if (std::any_of(cells.begin(),cells.end(),[&](const auto& c){return members.contains(c);})) continue;
        groups.try_emplace(origin,g);
        for (const auto& c : cells) members.try_emplace(c,origin);
    }
    m_groups = std::move(groups);
    m_member_origin = std::move(members);
}
