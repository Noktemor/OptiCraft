#include "utils/configs/Config_World.h"
#include "utils/profiling/Profiler.h"
#include "world/logic/Logic_Manager.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/blocks/Block_Entity.h"
#include "world/logic/Copper_Meter.h"
#include "world/logic/Copper_Automation.h"
#include "world/logic/Copper_Wire_Topology.h"
#include <algorithm>
#include <limits>
#include <queue>
#include <sstream>
#include <string>
#include <utility>

namespace {

// +X, -X, +Y, -Y, +Z, -Z — как грани в Block_Face.
const glm::ivec3 kDirs[6] = {
    {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}
};

Copper_Logic_Key key_of(glm::ivec3 p) { return {p.x, p.y, p.z}; }
glm::ivec3 pos_of(const Copper_Logic_Key& k) { return {k[0], k[1], k[2]}; }

// Смещение выхода повторителя по направлению (Block_Meta::facing_*).
glm::ivec3 facing_offset(uint8_t meta) {
    switch (meta & Block_Meta::direction_mask) {
        case Block_Meta::facing_north: return {0, 0, -1};
        case Block_Meta::facing_east:  return {1, 0, 0};
        case Block_Meta::facing_south: return {0, 0, 1};
        default:                       return {-1, 0, 0};
    }
}

// Задержка повторителя в медно-тиках: биты 2..3 хранят 0..3 → 1..4.
int repeater_delay(uint8_t meta) { return ((meta >> 2) & 3) + 1; }

// Единые правила соединения для плоских, настенных и ступенчатых линий.
template<class Type>
bool wire_linked(glm::ivec3 a, uint8_t am, glm::ivec3 b, uint8_t bm, const Type& type) {
    return Copper_Wire_Topology::connected(a, am, b, bm, type);
}

constexpr uint8_t kAttachMask = 0x07;     // грань крепления (индекс в kDirs)
constexpr uint8_t kDelayMask = 0x0C;      // биты задержки повторителя

// Деревянные кнопки держат сигнал 30 тиков; каменные — 20.
// Основано на поведении Java Edition. Остальные материалы с формой Button
// считаются деревянными, кроме отдельной кнопки из булыжника (id 408).
int button_duration(Block_Types type) {
    if(type==Block_Types::Button || type==Block_Types::Button_Pressed ||
       static_cast<unsigned>(type)==408u)return Logic_Manager::k_button_ticks;
    return get_block_props(type).shape==Block_Shape::Button
        ? Logic_Manager::k_wood_button_ticks : Logic_Manager::k_button_ticks;
}

// Сигнал, который узел n выдаёт в соседнюю клетку c.
int emit(Block_Types type, uint8_t meta, glm::ivec3 n, glm::ivec3 c) {
    switch (type) {
        case Block_Types::Copper_Daylight: return meta&15u;
        case Block_Types::Lever_On:
        case Block_Types::Button_Pressed:
            return 15;
        case Block_Types::Signal_Clamp:
            return c == Logic_Manager::support_of(n, type, meta) ? 0 : 15;
        case Block_Types::Copper_Meter:
            return c == n + facing_offset(meta) ? Copper_Meter::output(meta) : 0;
        case Block_Types::Repeater_On:
            return c == n + facing_offset(meta) ? 15 : 0;
        case Block_Types::Observer:
            return (meta & Block_Meta::active_bit) != 0u && c == n - Copper_Automation::direction(meta) ? 15 : 0;
        default:
            // Wooden/stone/metal button variants use their original id and the active_bit
            // in metadata instead of allocating an extra pressed block type for each wood.
            return get_block_props(type).shape == Block_Shape::Button &&
                   (meta & Block_Meta::active_bit) != 0u ? 15 : 0;
    }
}

// Conductivity is not the same as collision/attachment support. Transparent and
// partial blocks do not relay power. Mechanism casings are handled explicitly.
bool conductor(Block_Types t) {
    const auto& p=get_block_props(t);
    return Logic_Manager::is_support(t) && p.is_opaque && p.shape==Block_Shape::None;
}
int strong_emit(Block_Types t,uint8_t m,glm::ivec3 n,glm::ivec3 c) {
    const int value=emit(t,m,n,c);
    if (!value) return 0;
    if (t==Block_Types::Signal_Clamp) return c==n+glm::ivec3(0,1,0)?value:0;
    if (t==Block_Types::Lever_On || t==Block_Types::Button_Pressed ||
        get_block_props(t).shape==Block_Shape::Button)
        return c==Logic_Manager::support_of(n,t,m)?value:0;
    if (t==Block_Types::Repeater_On || t==Block_Types::Observer || t==Block_Types::Copper_Meter) return value;
    return 0; // daylight output is weak
}

struct Sim {
    const Logic_Manager::World_Access& world;
    std::map<Copper_Logic_Key, int> wire_power;
    // Занятые перемещаемым грузом клетки ведут себя как moving_piston,
    // а не как блок, записанный в конечную позицию заранее.
    const std::set<Copper_Logic_Key>* moving_destinations=nullptr;
    Block_Types type(glm::ivec3 p) const {
        if(moving_destinations && !moving_destinations->empty() &&
           moving_destinations->count(key_of(p)))return Block_Types::Air;
        return world.loaded(p.x,p.y,p.z)?world.type(p.x,p.y,p.z):Block_Types::Air;
    }
    uint8_t meta(glm::ivec3 p) const {
        if(moving_destinations && !moving_destinations->empty() &&
           moving_destinations->count(key_of(p)))return 0;
        return world.loaded(p.x,p.y,p.z)?world.meta(p.x,p.y,p.z):0;
    }
    int wire_level(glm::ivec3 p) const {
        auto it=wire_power.find(key_of(p));return it==wire_power.end()?0:it->second;
    }
    // Floor wire connects along its actual axis (cross if isolated, straight if
    // one connection). Wall wiring retains the original OptiCraft extension.
    bool wire_points(glm::ivec3 n,glm::ivec3 c) const {
        const auto m=meta(n)&7u;const auto d=c-n;
        if(c==Logic_Manager::support_of(n,Block_Types::Copper_Wire,m))return true;
        if(m!=0u)return (m<=2u?d.x==0:d.z==0)||
            (Logic_Manager::is_wire(type(c))&&wire_linked(n,m,c,meta(c),[&](glm::ivec3 q){return type(q);}));
        if(d.y!=0)return false;
        bool x=false,z=false,point=false;
        for(const auto& v:kDirs){
            if(v.y)continue;
            const auto q=n+v;const auto t=type(q);const auto qm=meta(q);
            bool connected=Logic_Manager::is_wire(t)&&
                wire_linked(n,m,q,qm,[&](glm::ivec3 v){return type(v);});
            // Ступень вверх: провод лежит на соседнем полном блоке.
            // Ступень вниз: соседний провод расположен на один блок ниже.
            for(int dy : {1,-1}){
                const auto candidate=q+glm::ivec3(0,dy,0);
                if(Logic_Manager::is_wire(type(candidate)) &&
                   wire_linked(n,m,candidate,meta(candidate),[&](glm::ivec3 v){return type(v);}))
                    connected=true;
            }
            if(t==Block_Types::Repeater||t==Block_Types::Repeater_On||t==Block_Types::Copper_Meter){
                const auto out=facing_offset(qm);connected=(v==out||v==-out);
            }else if(t==Block_Types::Observer)connected=(v==Copper_Automation::direction(qm));
            else if(t==Block_Types::Lever||t==Block_Types::Lever_On||t==Block_Types::Signal_Clamp||t==Block_Types::Signal_Clamp_Off||t==Block_Types::Button||t==Block_Types::Button_Pressed||t==Block_Types::Copper_Daylight||get_block_props(t).shape==Block_Shape::Button)connected=true;
            if(connected){x|=v.x!=0;z|=v.z!=0;point|=d==v;}
        }
        return (!x&&!z)||(x&&z?point:(d.x!=0&&x)||(d.z!=0&&z));
    }
    int block_power(glm::ivec3 s,bool strong_only) const {
        int best=0;
        for(const auto& d:kDirs){
            const auto n=s+d;const auto t=type(n);
            if(Logic_Manager::is_wire(t)){
                if(!strong_only&&wire_points(n,s))best=std::max(best,wire_level(n));
            }else if(Logic_Manager::is_node(t))best=std::max(best,strong_emit(t,meta(n),n,s));
            if(best==15)break;
        }
        return best;
    }
    int source_power(glm::ivec3 s) const {return block_power(s,true);}
    int neighbor_power(glm::ivec3 n,glm::ivec3 c) const {
        const auto t=type(n);
        if(Logic_Manager::is_wire(t))return wire_points(n,c)?wire_level(n):0;
        int signal=Logic_Manager::is_node(t)?emit(t,meta(n),n,c):0;
        // Пассивный полный блок отдаёт полученный сигнал механизмам, но
        // не передаёт его другому пассивному полному блоку. В противном
        // случае провод на соседней опоре через два каменных блока питает
        // опору своего факела, создавая ложное самопитание и мигание.
        // При этом настоящий вход факела (провод непосредственно на его
        // опоре) и сильное питание провода через source_power() сохраняются.
        if(conductor(t)) {
            const Block_Types receiver = type(c);
            if(!conductor(receiver) || Logic_Manager::is_node(receiver))
                signal=std::max(signal,block_power(n,false));
        }
        return signal;
    }
    int full_power(glm::ivec3 c,glm::ivec3 excluded={0,0,0}) const {
        int best=0;
        for(const auto& d:kDirs){if(d==excluded)continue;best=std::max(best,neighbor_power(c+d,c));if(best==15)break;}
        return best;
    }
    // QC electrical condition. Caller gates evaluation on sampled neighbor changes.
    // The virtual cell above has no input below.
    bool mechanism_power(glm::ivec3 p,int direct_power) const {
        const glm::ivec3 up(0,1,0);
        return direct_power>0||full_power(p+up,-up)>0;
    }
    int repeater_input(glm::ivec3 back,glm::ivec3 p) const {
        if(Logic_Manager::is_wire(type(back)))return wire_level(back);
        return neighbor_power(back,p);
    }
};

}  // namespace

// --- Классификация ----------------------------------------------------------------------------

bool Logic_Manager::is_wire(Block_Types type) {
    return type == Block_Types::Copper_Wire;
}

bool Logic_Manager::is_node(Block_Types type) {
    switch (type) {
        case Block_Types::Copper_Wire:
        case Block_Types::Lever:
        case Block_Types::Lever_On:
        case Block_Types::Button:
        case Block_Types::Button_Pressed:
        case Block_Types::Signal_Clamp:
        case Block_Types::Signal_Clamp_Off:
        case Block_Types::Repeater:
        case Block_Types::Repeater_On:
        case Block_Types::Observer:
        case Block_Types::Piston:
        case Block_Types::Sticky_Piston:
        case Block_Types::Copper_Lamp:
        case Block_Types::Copper_Lamp_On:
        case Block_Types::Copper_Dispenser: case Block_Types::Copper_Dropper: case Block_Types::Copper_Daylight:
        case Block_Types::Copper_Meter:
            return true;
        default:
            return get_block_props(type).shape == Block_Shape::Button;
    }
}

bool Logic_Manager::is_interactable(Block_Types t) {
    switch (t) {
        case Block_Types::Lever: case Block_Types::Lever_On:
        case Block_Types::Button: case Block_Types::Button_Pressed:
        case Block_Types::Repeater: case Block_Types::Repeater_On:
        case Block_Types::Copper_Daylight:
        case Block_Types::Copper_Meter:
            return true;
        default: return get_block_props(t).shape == Block_Shape::Button;
    }
}

bool Logic_Manager::is_attached(Block_Types type) {
    switch (type) {
        case Block_Types::Lever:
        case Block_Types::Lever_On:
        case Block_Types::Button:
        case Block_Types::Button_Pressed:
        case Block_Types::Signal_Clamp:
        case Block_Types::Signal_Clamp_Off:
            return true;
        default:
            return get_block_props(type).shape == Block_Shape::Button;
    }
}

bool Logic_Manager::is_support(Block_Types type) {
    if (type == Block_Types::Air) return false;
    if (Copper_Automation::actuator(type)) return true;
    // Mechanism casings are solid supports, unlike wire / small source components.
    if (type == Block_Types::Piston || type == Block_Types::Sticky_Piston ||
        type == Block_Types::Copper_Lamp || type == Block_Types::Copper_Lamp_On ||
        type == Block_Types::Observer) return true;
    return !is_node(type) && get_block_props(type).is_solid;
}

Block_Types Logic_Manager::item_of(Block_Types type) {
    switch (type) {
        case Block_Types::Lever_On:         return Block_Types::Lever;
        case Block_Types::Button_Pressed:   return Block_Types::Button;
        case Block_Types::Signal_Clamp_Off: return Block_Types::Signal_Clamp;
        case Block_Types::Repeater_On:      return Block_Types::Repeater;
        default:                            return type;
    }
}

glm::ivec3 Logic_Manager::support_of(glm::ivec3 pos, Block_Types type, uint8_t meta) {
    if (is_wire(type)) {
        switch (meta & 7u) {
            case 1: return pos + glm::ivec3(1,0,0);
            case 2: return pos + glm::ivec3(-1,0,0);
            case 3: return pos + glm::ivec3(0,0,1);
            case 4: return pos + glm::ivec3(0,0,-1);
            default: return pos + glm::ivec3(0,-1,0); // old worlds: meta=0 = floor
        }
    }
    if (is_attached(type)) return pos + kDirs[std::min<unsigned>(meta & kAttachMask,5u)];
    return pos + glm::ivec3(0, -1, 0);
}

// --- Установка --------------------------------------------------------------------------------

bool Logic_Manager::placement(Block_Types type, const World_Access& world, glm::ivec3 place,
                              glm::ivec3 clicked, uint8_t repeater_facing, uint8_t& out_meta) {
    if(Copper_Automation::actuator(type)){out_meta=repeater_facing&7u;return true;}
    if(type==Block_Types::Copper_Daylight){out_meta=0;return true;}
    if (type == Block_Types::Observer || type == Block_Types::Piston ||
        type == Block_Types::Sticky_Piston || type == Block_Types::Copper_Lamp) {
        out_meta = (type == Block_Types::Copper_Lamp) ? 0u :
            static_cast<uint8_t>((type==Block_Types::Observer||type==Block_Types::Piston||type==Block_Types::Sticky_Piston) ? (repeater_facing&7u) : (repeater_facing&Block_Meta::direction_mask));
        return true;
    }
    if (is_wire(type)) {
        const glm::ivec3 d=clicked-place;
        uint8_t mounting=0;
        if (d == glm::ivec3(0,-1,0)) mounting=0; // floor
        else if (d == glm::ivec3(1,0,0)) mounting=1;
        else if (d == glm::ivec3(-1,0,0)) mounting=2;
        else if (d == glm::ivec3(0,0,1)) mounting=3;
        else if (d == glm::ivec3(0,0,-1)) mounting=4;
        else return false;
        if (!is_support(world.type(clicked.x,clicked.y,clicked.z))) return false;
        out_meta=mounting;
        return true;
    }
    if (type == Block_Types::Repeater || type == Block_Types::Copper_Meter) {
        if (!is_support(world.type(place.x, place.y - 1, place.z))) return false;
        out_meta = static_cast<uint8_t>((type==Block_Types::Observer||type==Block_Types::Piston||type==Block_Types::Sticky_Piston) ? (repeater_facing&7u) : (repeater_facing&Block_Meta::direction_mask));
        return true;
    }
    if (is_attached(type)) {
        const glm::ivec3 diff = clicked - place;
        for (uint8_t i = 0; i < 6; ++i) {
            if (kDirs[i] == diff) {
                if (!is_support(world.type(clicked.x, clicked.y, clicked.z))) return false;
                out_meta = i;
                return true;
            }
        }
    }
    return false;
}

bool Logic_Manager::has_support_for(const World_Access& world, glm::ivec3 pos, Block_Types type, uint8_t meta) {
    // Only mounted components need a supporting neighbor. Full-cube mechanisms such
    // as pistons, observers and lamps must not break when the block below is removed.
    if (!is_wire(type) && !is_attached(type) &&
        type != Block_Types::Repeater && type != Block_Types::Repeater_On && type != Block_Types::Copper_Meter) return true;
    const glm::ivec3 s = support_of(pos, type, meta);
    return is_support(world.type(s.x, s.y, s.z));
}

std::vector<glm::ivec3> Logic_Manager::nodes_without_support(const World_Access& world, glm::ivec3 pos) {
    std::vector<glm::ivec3> lost;
    for (const glm::ivec3& d : kDirs) {
        const glm::ivec3 n = pos + d;
        const Block_Types t = world.type(n.x, n.y, n.z);
        if (!is_node(t)) continue;
        if (!has_support_for(world, n, t, world.meta(n.x, n.y, n.z))) lost.push_back(n);
    }
    return lost;
}

// --- Действия игрока --------------------------------------------------------------------------

bool Logic_Manager::interact(const World_Access& world, glm::ivec3 pos) {
    const Block_Types type = world.type(pos.x, pos.y, pos.z);
    const uint8_t meta = world.meta(pos.x, pos.y, pos.z);
    switch (type) {
        case Block_Types::Lever:
            write_block(world, pos, Block_Types::Lever_On, meta);
            track(pos);
            return true;
        case Block_Types::Lever_On:
            write_block(world, pos, Block_Types::Lever, meta);
            track(pos);
            return true;
        case Block_Types::Button:
            write_block(world, pos, Block_Types::Button_Pressed, meta);
            m_pulses[key_of(pos)] = {button_duration(type),m_event_sequence++};
            track(pos);
            return true;
        case Block_Types::Button_Pressed:
            return true;   // уже нажата — ничего не меняем
        case Block_Types::Copper_Daylight:
            write_block(world,pos,type,static_cast<uint8_t>(meta^Copper_Automation::inverted));
            track(pos);return true;
        case Block_Types::Copper_Meter:
            write_block(world,pos,type,static_cast<uint8_t>(meta^Copper_Meter::subtract_bit));
            track(pos);return true;
        case Block_Types::Repeater:
        case Block_Types::Repeater_On: {
            const int next = repeater_delay(meta) % 4 + 1;   // 1 → 2 → 3 → 4 → 1
            const uint8_t new_meta = static_cast<uint8_t>((meta & ~kDelayMask) | (((next - 1) & 3) << 2));
            write_block(world, pos, type, new_meta);
            track(pos);
            return true;
        }
        default:
            if (get_block_props(type).shape == Block_Shape::Button) {
                if ((meta & Block_Meta::active_bit) != 0u) return true;
                write_block(world, pos, type, static_cast<uint8_t>(meta | Block_Meta::active_bit));
                m_pulses[key_of(pos)] = {button_duration(type),m_event_sequence++};
                track(pos);
                return true;
            }
            return false;
    }
}

// --- Симуляция --------------------------------------------------------------------------------

std::optional<int> Logic_Manager::wire_signal(glm::ivec3 pos) const {
    const auto it=m_wire_power.find(key_of(pos));
    return it==m_wire_power.end()?std::nullopt:std::optional<int>{it->second};
}

std::vector<Logic_Manager::Powered_Wire> Logic_Manager::nearby_powered_wires(glm::ivec3 center,int radius,size_t budget) const {
    if(radius<=0||budget==0)return {};
    // The map is ordered by x,y,z. Bound the x slab and retain only the
    // nearest budget entries; geometry size is independent of circuit size.
    using Candidate=std::pair<int64_t,Copper_Logic_Key>;
    std::priority_queue<Candidate> nearest;
    const int64_t r2=int64_t(radius)*radius;
    const int lo=static_cast<int>(std::max<int64_t>(std::numeric_limits<int>::min(),int64_t(center.x)-radius));
    const int64_t hi=int64_t(center.x)+radius;
    auto it=m_wire_power.lower_bound({lo,std::numeric_limits<int>::min(),std::numeric_limits<int>::min()});
    for(;it!=m_wire_power.end()&&it->first[0]<=hi;++it){
        if(it->second<=0)continue;
        const auto& k=it->first;
        const int64_t dx=int64_t(k[0])-center.x,dy=int64_t(k[1])-center.y,dz=int64_t(k[2])-center.z;
        if(dy>radius||dy< -int64_t(radius)||dz>radius||dz< -int64_t(radius))continue;
        // Avoid overflow even for an arbitrary caller radius.
        const int64_t dx2=dx*dx,dy2=dy*dy,dz2=dz*dz;
        if(dx2>r2||dy2>r2-dx2||dz2>r2-dx2-dy2)continue;
        const Candidate c{dx2+dy2+dz2,k};
        if(nearest.size()<budget)nearest.push(c);
        else if(c<nearest.top()){nearest.pop();nearest.push(c);}
    }
    std::vector<Powered_Wire> result;result.reserve(nearest.size());
    while(!nearest.empty()){
        const auto k=nearest.top().second;nearest.pop();
        result.push_back({pos_of(k),m_wire_power.at(k)});
    }
    std::reverse(result.begin(),result.end());return result;
}

void Logic_Manager::notify_block_changed(glm::ivec3 pos) {
    // Внешний вызов без снимка остаётся доступен для загрузки старых миров
    // и событий, не связанных с непосредственной записью блока.
    notify_block_changed(pos, Block_Types::Copper_Wire, 0);
}

void Logic_Manager::notify_block_changed(glm::ivec3 pos, Block_Types source_type, uint8_t source_meta) {
    notify_change_internal(pos, source_type, source_meta, -1, 0);
}

void Logic_Manager::notify_change_internal(glm::ivec3 pos, Block_Types source_type, uint8_t source_meta,
                                           int wire_level, uint8_t wire_connections) {
    if(m_internal_world_write ||
       (m_mechanism_snapshots.empty()&&m_observed_state.empty()&&m_diode_nodes.empty()))return;
    const auto source=key_of(pos);
    // Стандартный обход NC в Java: запад, восток, вниз, вверх, север, юг.
    // Для проводов порядок переориентируется отдельно; это не его замена.
    constexpr glm::ivec3 nc_order[6]={
        {-1,0,0},{1,0,0},{0,-1,0},{0,1,0},{0,0,-1},{0,0,1}
    };
    for(unsigned direction=0;direction<6;++direction){
        const auto& d=nc_order[direction];
        const auto key=key_of(pos+d);
        if(m_mechanism_snapshots.count(key)||m_diode_nodes.count(key)){
            // Прямой выход источника можно зафиксировать без расчёта сети.
            // У проводов и проводящих опор здесь необходим отдельный снимок сети.
            int sample=-1;
            if(is_wire(source_type) && wire_level>=0)
                sample=(wire_connections&(1u<<direction))?wire_level:0;
            else if(!is_wire(source_type)&&!conductor(source_type))
                sample=emit(source_type,source_meta,pos,pos+d);
            const uint64_t seq=m_event_sequence++;
            m_neighbor_deliveries.push_back({source,key,seq,static_cast<int8_t>(sample)});
            if(m_neighbor_wakes.insert(key).second)
                m_neighbor_wake_order.emplace(key,seq);
        }
        const auto observer=m_observed_state.find(key);
        if(observer!=m_observed_state.end()&&observer->second.watched==source)m_observer_wakes.insert(key);
    }
}

void Logic_Manager::track(glm::ivec3 pos) {
    m_nodes.insert(key_of(pos));
}

void Logic_Manager::discover(const World_Access& world, glm::ivec3 center, int radius) {
    discover_slice(world,center,radius,-radius,radius);
}

void Logic_Manager::discover_slice(const World_Access& world, glm::ivec3 center, int radius, int first_y, int last_y) {
    for (int x = center.x - radius; x <= center.x + radius; ++x) {
        for (int y = center.y + std::max(-radius,first_y); y <= center.y + std::min(radius,last_y); ++y) {
            for (int z = center.z - radius; z <= center.z + radius; ++z) {
                if (!world.loaded(x, y, z)) continue;
                const Block_Types t = world.type(x, y, z);
                if(t==Block_Types::Hopper && world.ensure_hopper)world.ensure_hopper({x,y,z});
                if (!is_node(t)) continue;
                const Copper_Logic_Key k{x, y, z};
                m_nodes.insert(k);
                // Кнопка, сохранённая нажатой: таймер заново, иначе она залипнет навсегда.
                if ((t == Block_Types::Button_Pressed ||
                     (get_block_props(t).shape == Block_Shape::Button &&
                      (world.meta(x,y,z) & Block_Meta::active_bit) != 0u)) &&
                    m_pulses.find(k) == m_pulses.end()) {
                    m_pulses[k] = {button_duration(t),m_event_sequence++};
                }
            }
        }
    }
}

void Logic_Manager::update(const World_Access& world, float dt) {
    OC_ZONE("Logic::update");
    m_accumulator += dt;
    int guard = 0;   // не больше 10 тиков за кадр, чтобы не уйти в спираль после паузы
    while (m_accumulator >= k_copper_logic_tick_seconds && guard++ < 10) {
        step(world);
        m_accumulator -= k_copper_logic_tick_seconds;
    }
    if (guard >= 10) m_accumulator = 0.0f;
}

const Logic_Manager::Piston_Motion_State* Logic_Manager::piston_motion(glm::ivec3 base) const {
    const auto it=m_piston_motions.find(key_of(base));
    return it==m_piston_motions.end()?nullptr:&it->second;
}

bool Logic_Manager::is_moving_piston_block(glm::ivec3 pos) const {
    return !m_piston_moving_destinations.empty() &&
           m_piston_moving_destinations.count(key_of(pos))!=0;
}

std::optional<Logic_Manager::Moving_Piston_Block>
Logic_Manager::moving_piston_block(glm::ivec3 pos) const {
    if(!is_moving_piston_block(pos))return std::nullopt;
    // Запрос выполняется вне горячей симуляции. Все исходные данные
    // уже лежат в состоянии движения, поэтому дополнительный кэш не нужен.
    for(const auto& [base,state]:m_piston_motions)
        for(size_t i=0;i+1<state.sources.size();++i){
            const auto& source=state.sources[i];
            if(source.pos+state.direction==pos)
                return Moving_Piston_Block{pos_of(base),source.pos,pos,
                                           source.type,source.meta,state.progress()};
        }
    return std::nullopt;
}

std::set<Copper_Logic_Key> Logic_Manager::advance_piston_motions(const World_Access& world){
    m_just_landed_observers.clear();
    std::set<Copper_Logic_Key> finishing_loaded_extensions;
    const auto release=[this](const Piston_Motion_State& state){
        for(const auto& cell:state.reserved)m_piston_reserved.erase(cell);
        for(size_t i=0;i+1<state.sources.size();++i)
            m_piston_moving_destinations.erase(key_of(state.sources[i].pos+state.direction));
    };
    for(auto it=m_piston_motions.begin();it!=m_piston_motions.end();){
        if(m_restored_motions.count(it->first)){
            const auto& state=it->second;
            bool ready=true;
            for(const auto& cell:state.reserved){const auto p=pos_of(cell);if(!world.loaded(p.x,p.y,p.z)){ready=false;break;}}
            if(!ready){++it;continue;}
            const auto base=pos_of(it->first);const auto t=world.type(base.x,base.y,base.z);
            const auto meta=world.meta(base.x,base.y,base.z);
            const auto facing=state.extending?state.direction:-state.direction;
            bool valid=(t==Block_Types::Piston||t==Block_Types::Sticky_Piston)&&
                Copper_Automation::direction(meta)==facing&&bool(meta&Block_Meta::active_bit)==state.extending;
            // Block edits were already committed in the saved chunks. Never replay a movement.
            if(valid&&state.extending){const auto front=base+facing;
                valid=world.type(front.x,front.y,front.z)==Block_Types::Piston_Head&&
                    (world.meta(front.x,front.y,front.z)&7u)==(meta&7u);}
            m_restored_motions.erase(it->first);
            if(!valid){release(state);it=m_piston_motions.erase(it);continue;}
        }
        if(--it->second.remaining>0){++it;continue;}
        const auto& state=it->second;
        // A short pulse can abandon a block only if this extension actually
        // moved a load. Extending into air then pulling an existing block is
        // a different case. The head is the last descriptor in sources.
        const auto base=pos_of(it->first);
        if(state.extending&&state.sources.size()>1&&world.loaded(base.x,base.y,base.z)&&
           world.type(base.x,base.y,base.z)==Block_Types::Sticky_Piston){
            const auto meta=world.meta(base.x,base.y,base.z);
            const auto front=base+state.direction;
            if((meta&Block_Meta::active_bit)&&Copper_Automation::direction(meta)==state.direction&&
               world.loaded(front.x,front.y,front.z)&&world.type(front.x,front.y,front.z)==Block_Types::Piston_Head&&
               (world.meta(front.x,front.y,front.z)&7u)==(meta&7u))
                finishing_loaded_extensions.insert(it->first);
        }
        // Наблюдатель замечает новую окружающую позицию при завершении
        // перемещения, но не производит электрический выход в полёте.
        for(size_t i=0;i+1<state.sources.size();++i)
            if(state.sources[i].type==Block_Types::Observer)
                m_just_landed_observers.insert(key_of(state.sources[i].pos+state.direction));
        release(state);
        it=m_piston_motions.erase(it);
    }
    return finishing_loaded_extensions;
}

// Collect the complete move before writing. The 12-block rule counts the entire
// connected load, not each branch. No read of an unloaded cell may generate terrain.
bool Logic_Manager::piston_set(const World_Access& world, glm::ivec3 pos,
                               Block_Types type, uint8_t meta, bool extend, bool& busy, bool drop_load) {
    busy=false;
    const auto dir=Copper_Automation::direction(meta);
    const auto front=pos+dir;
    auto loaded=[&](glm::ivec3 p){return world.loaded(p.x,p.y,p.z);};
    auto read=[&](glm::ivec3 p){return world.type(p.x,p.y,p.z);};
    auto metadata=[&](glm::ivec3 p){return world.meta(p.x,p.y,p.z);};
    auto reserved=[&](glm::ivec3 p){return m_piston_reserved.count(key_of(p))!=0;};
    if(reserved(pos)||reserved(front)){busy=true;return false;}
    if(!loaded(front))return false;
    if(!extend && (read(front)!=Block_Types::Piston_Head || (metadata(front)&7u)!=(meta&7u)))return false;
    const auto motion=extend?dir:-dir;
    std::array<Block_Edit,12> load{};
    size_t count=0;
    std::vector<Block_Edit> destroyed;
    // Explicit fragile Copper Logic components. Other block classes retain
    // their existing behavior until their individual destruction rules exist.
    auto fragile=[](Block_Types t){
        return is_wire(t)||is_attached(t)||t==Block_Types::Repeater||
               t==Block_Types::Repeater_On||t==Block_Types::Copper_Meter;
    };
    auto movable=[&](Block_Types t,uint8_t m){
        const auto& p=get_block_props(t);
        if(t==Block_Types::Air||t==Block_Types::Obsidian||t==Block_Types::Piston_Head||
           t==Block_Types::Nether_Portal||t==Block_Types::End_Portal||t==Block_Types::End_Portal_Frame||
           t==Block_Types::End_Portal_Frame_Filled||p.unbreakable()||!p.is_solid||p.state==Block_State::Liquid||
           p.shape==Block_Shape::Door||p.shape==Block_Shape::Bed||
           block_entity_type_for(t)!=Block_Entity_Type::None)return false;
        if(t==Block_Types::Piston||t==Block_Types::Sticky_Piston)return !(m&Block_Meta::active_bit);
        return !is_node(t)||t==Block_Types::Observer||t==Block_Types::Copper_Lamp||t==Block_Types::Copper_Lamp_On;
    };
    auto add=[&](glm::ivec3 p,bool adhesive){
        if(p==pos)return adhesive;
        if(!loaded(p))return false;
        if(reserved(p)){
            // An adhesive neighbor only matters if it actually contains a
            // movable block; the translation path always needs exclusive access.
            if(!adhesive||movable(read(p),metadata(p))){busy=true;return false;}
        }
        if(!extend&&p==front)return true; // own head will be removed
        const auto t=read(p); if(t==Block_Types::Air)return true;
        const auto m=metadata(p);
        // Immovable neighbors do not stick to slime. An immovable block in the
        // actual translation path, however, prevents the entire movement.
        if(fragile(t)){
            if(adhesive)return true; // slime does not attach to fragile components
            if(!extend)return false; // sticky retraction never destroys these
            for(const auto& e:destroyed)if(e.pos==p)return true;
            destroyed.push_back({p,t,m});
            return true; // fragile target terminates this branch, not part of the 12-block load
        }
        if(!movable(t,m))return adhesive;
        for(size_t i=0;i<count;++i)if(load[i].pos==p)return true;
        if(count==load.size())return false;
        load[count++]={p,t,m};return true;
    };
    bool possible=true;
    if(extend)possible=add(front,false);
    else if(type==Block_Types::Sticky_Piston&&!drop_load){
        const auto target=front+dir;
        if(!loaded(target))return false;
        possible=add(target,false);
    }
    for(size_t i=0;possible&&i<count;++i){
        const auto p=load[i].pos;
        possible=add(p+motion,false);
        if(load[i].type==Block_Types::Slime_Block){
            // Порядок поиска липких соседей соответствует обходу ветвей
            // поршня в Java: -Y, +Y, -Z, +Z, -X, +X. Для уведомлений
            // об успешном толчке список перемещений обходится обратно.
            constexpr glm::ivec3 slime_scan[6] = {
                {0,-1,0}, {0,1,0}, {0,0,-1},
                {0,0,1}, {-1,0,0}, {1,0,0}
            };
            for(const auto& d:slime_scan)if(possible)possible=add(p+d,true);
        }
    }
    if(busy)return false;
    if(!possible){if(extend)return false;count=0;} // sticky base still retracts, without its load
    // Write each cell only once, with its final value; no intermediate empty
    // cells become visible to lighting, observers or persistence.
    std::vector<Block_Edit> edits;edits.reserve(26+destroyed.size());
    auto put=[&](glm::ivec3 p,Block_Types t,uint8_t m){
        for(auto& e:edits)if(e.pos==p){e={p,t,m};return;}
        edits.push_back({p,t,m});
    };
    for(const auto& e:destroyed)put(e.pos,Block_Types::Air,0);
    for(size_t i=0;i<count;++i)put(load[i].pos,Block_Types::Air,0);
    put(front,extend?Block_Types::Piston_Head:Block_Types::Air,extend?uint8_t(meta&7u):0u);
    for(size_t i=0;i<count;++i)put(load[i].pos+motion,load[i].type,load[i].meta);
    put(pos,type,extend?uint8_t(meta|Block_Meta::active_bit):uint8_t(meta&~Block_Meta::active_bit));
    for(const auto& e:edits)if(reserved(e.pos)){busy=true;return false;}
    // При толчке сначала публикуем изменения дальних клеток прямой цепочки,
    // затем ближних. При втягивании порядок обратный. Основание всегда
    // последнее: к этому моменту изменения головки и груза уже оформлены.
    // Для боковых ветвей одинаковой глубины сохраняем порядок планировщика;
    // полный порядок PP для разветвлённых slime-схем потребует отдельной проверки.
    const auto depth=[&](const Block_Edit& e)->int64_t{
        return (int64_t(e.pos.x)-pos.x)*dir.x+
               (int64_t(e.pos.y)-pos.y)*dir.y+
               (int64_t(e.pos.z)-pos.z)*dir.z;
    };
    // Публикация толчка должна обходить боковые ветви в обратном порядке
    // их обнаружения. Втягивание оставляет прямой порядок обнаружения.
    // Для прямых цепей глубина по-прежнему задаёт порядок дальний -> ближний.
    if(extend)std::reverse(edits.begin(),edits.end());
    std::stable_sort(edits.begin(),edits.end(),[&](const Block_Edit& a,const Block_Edit& b){
        if(a.pos==pos)return false;
        if(b.pos==pos)return true;
        return extend?depth(a)>depth(b):depth(a)<depth(b);
    });
    std::function<void()> commit_entities;
    if(world.piston_entities){
        std::vector<Piston_Entities::Moving_Cell> moving;moving.reserve(count+1);
        for(size_t i=0;i<count;++i)moving.push_back({load[i].pos,load[i].type==Block_Types::Slime_Block});
        if(extend)moving.push_back({pos,false}); // head extends from base into front
        if(!moving.empty()&&!world.piston_entities(edits,moving,motion,commit_entities))return false;
    } else if(world.piston_clearance&&!world.piston_clearance(edits,motion))return false;
    // Перемещение блока — событие даже при совпадении конечного типа и meta
    // со старым блоком (например, линия из одинакового камня). Одиночный writer
    // раньше пропускал такие NC, а пакетный путь — нет. Сначала записываем все
    // клетки с подавлением обратного callback, затем одинаково публикуем
    // обновления переноса для обоих путей. Другие обновления мира не затрагиваем.
    const bool previous=m_internal_world_write;
    m_internal_world_write=true;
    try {
        if(world.write_batch)world.write_batch(edits);
        else for(const auto& e:edits)world.write(e.pos.x,e.pos.y,e.pos.z,e.type,e.meta);
    }catch(...){m_internal_world_write=previous;throw;}
    m_internal_world_write=previous;
    for(const auto& e:edits){
        m_changed.push_back(e.pos);
        notify_block_changed(e.pos,e.type,e.meta);
    }
    if(commit_entities)commit_entities();
    if(world.piston_drop)for(const auto& e:destroyed)world.piston_drop(e);
    Piston_Motion_State state{motion,extend,k_piston_motion_ticks,{}, {}};
    state.sources.assign(load.begin(),load.begin()+count);
    // The head originates in the base on extension and in the front cell on retraction.
    state.sources.push_back({extend?pos:front,Block_Types::Piston_Head,uint8_t(meta&7u)});
    state.reserved.reserve(edits.size());
    for(const auto& e:edits){
        const auto k=key_of(e.pos);
        state.reserved.push_back(k);m_piston_reserved.insert(k);
    }
    // Груз остаётся электрически неактивным до завершения движения,
    // даже если Chunk_Manager уже хранит его по конечным координатам.
    for(size_t i=0;i<count;++i)
        m_piston_moving_destinations.insert(key_of(load[i].pos+motion));
    m_piston_motions.emplace(key_of(pos),std::move(state));
    // Relocated logic nodes must not execute twice inside this same tick. Clear
    // positional timer state before re-registering them for the following tick.
    for(size_t i=0;i<count;++i){
        if(!is_node(load[i].type))continue;
        const auto dst=load[i].pos+motion;
        for(const auto& p:{load[i].pos,dst}){
            const auto k=key_of(p);m_relocated.insert(k);
            m_diode_nodes.erase(k);
            m_pending.erase(k);m_pulses.erase(k);m_observed_state.erase(k);m_observer_wakes.erase(k);
            m_observer_pulse.erase(k);m_actuators.erase(k);m_meter_pending.erase(k);
            m_mechanism_snapshots.erase(k);m_retry_pistons.erase(k);m_short_retractions.erase(k);m_neighbor_wakes.erase(k);m_neighbor_wake_order.erase(k);
        }
        m_retrack.push_back(dst);
    }
    return true;
}

// The snapshot contains only CPU simulation state. Wire levels and render caches
// are derived from the resident blocks again, not trusted from the file.
void Logic_Manager::save(std::ostream& out) const {
    auto key=[&](const Copper_Logic_Key& k){out<<k[0]<<' '<<k[1]<<' '<<k[2];};
    auto prefix=[&](char tag,const Copper_Logic_Key& k){out<<tag<<' ';key(k);};
    out<<"OC_COPPER 8 "<<m_event_sequence<<' '<<m_daylight_phase<<' '<<m_logic_tick<<'\n';
    for(const auto& k:m_nodes){prefix('N',k);out<<'\n';}
    // Индекс спящих и выгруженных диодов нужен для повторных NC после загрузки.
    for(const auto& k:m_diode_nodes){prefix('I',k);out<<'\n';}
    // Сохраняем ненулевую мощность для сравнения с первым пересчётом после загрузки.
    // Эти значения не подменяют решение сети: оно всегда выполняется из блоков.
    for(const auto& [k,level]:m_wire_power)if(level>0){prefix('L',k);out<<' '<<level<<'\n';}
    auto pending=[&](char tag,const auto& map){for(const auto& [k,e]:map){prefix(tag,k);out<<' '<<e.remaining<<' '<<unsigned(e.target)<<' '<<e.priority<<' '<<e.sequence<<'\n';}};
    pending('D',m_pending);pending('M',m_meter_pending);
    // Сохраняем порядок назначения кнопок: одинаковые сроки исполняются FIFO.
    for(const auto& [k,pulse]:m_pulses){prefix('B',k);out<<' '<<pulse.remaining<<' '<<pulse.sequence<<'\n';}
    // Наблюдатель участвует в общей очереди scheduled ticks с приоритетом 0.
    for(const auto& [k,pulse]:m_observer_pulse){
        prefix('O',k);out<<' '<<pulse.remaining<<' '<<pulse.sequence<<'\n';
    }
    for(const auto& [k,e]:m_actuators){prefix('A',k);out<<' '<<unsigned(e.type)<<' '<<e.remaining<<'\n';}
    auto keys=[&](char tag,const auto& set){for(const auto& k:set){prefix(tag,k);out<<'\n';}};
    keys('C',m_powered_doors);
    for(const auto& k:m_neighbor_wakes){prefix('W',k);out<<' '<<m_neighbor_wake_order.at(k)<<'\n';}
    for(const auto& e:m_neighbor_deliveries){prefix('E',e.target);out<<' ';key(e.source);out<<' '<<e.sequence<<' '<<int(e.direct_sample)<<'\n';}
    for(const auto& [k,ticks]:m_torch_off_history){
        prefix('T',k);
        const auto it=m_torch_burn_until.find(k);
        const uint64_t until=it==m_torch_burn_until.end()?0u:it->second;
        out<<' '<<until<<' '<<ticks.size();
        for(uint64_t tick:ticks)out<<' '<<tick;
        out<<'\n';
    }
    keys('V',m_observer_wakes);
    keys('R',m_retry_pistons);keys('X',m_short_retractions);
    for(const auto& [k,e]:m_observed_state){prefix('Q',k);out<<' ';key(e.watched);out<<' '<<e.value<<'\n';}
    for(const auto& [k,e]:m_mechanism_snapshots){prefix('S',k);out<<' '<<unsigned(e.type)<<' '<<unsigned(e.facing)<<' '<<e.direct;
        for(auto n:e.neighbors)out<<' '<<n;
        out<<'\n';}
    for(const auto& [k,e]:m_piston_motions){prefix('P',k);out<<' ';key(key_of(e.direction));out<<' '<<int(e.extending)<<' '<<e.remaining<<' '<<e.sources.size();
        for(const auto& b:e.sources){out<<' ';key(key_of(b.pos));out<<' '<<unsigned(b.type)<<' '<<unsigned(b.meta);}
        out<<' '<<e.reserved.size();for(const auto& c:e.reserved){out<<' ';key(c);}out<<'\n';}
    out<<"END\n";
}

bool Logic_Manager::load(std::istream& in) {
    Logic_Manager next;
    std::string line,magic;unsigned version=0;
    auto done=[](std::istringstream& s){s>>std::ws;return s.eof();};
    if(!std::getline(in,line))return false;
    std::istringstream header(line);
    if(!(header>>magic>>version>>next.m_event_sequence>>next.m_daylight_phase)||magic!="OC_COPPER"||
       (version<1||version>8)||next.m_event_sequence>std::numeric_limits<uint64_t>::max()/2)return false;
    if(version>=4 && !(header>>next.m_logic_tick))return false;
    if(next.m_logic_tick>std::numeric_limits<uint64_t>::max()-1000||!done(header))return false;
    auto read_key=[](std::istringstream& s,Copper_Logic_Key& k){
        if(!(s>>k[0]>>k[1]>>k[2]))return false;
        // Leave arithmetic headroom for neighbor and piston offsets.
        for(int v:k)if(v<std::numeric_limits<int>::min()+64||v>std::numeric_limits<int>::max()-64)return false;
        return k[1]>=Config::world_min_y-1&&k[1]<=Config::world_max_y+1;
    };
    auto read_type=[](std::istringstream& s,Block_Types& t){unsigned id;if(!(s>>id)||id>65535)return false;t=static_cast<Block_Types>(id);return true;};
    auto piston=[](Block_Types t){return t==Block_Types::Piston||t==Block_Types::Sticky_Piston;};
    std::set<uint64_t> sequences;
    bool complete=false;
    while(std::getline(in,line)){
        if(line=="END"){complete=true;break;}
        if(line.size()>8192)return false; // individual record bound, not a world/device limit
        std::istringstream s(line);char tag;Copper_Logic_Key k;
        if(!(s>>tag)||!read_key(s,k))return false;
        if(tag!='N'&&tag!='C'&&!next.m_nodes.count(k))return false;
        switch(tag){
        case 'N': if(!next.m_nodes.insert(k).second)return false;break;
        case 'I': if(version<6||!next.m_diode_nodes.insert(k).second)return false;break;
        case 'L': {
            int level=0;
            if(version<6||!(s>>level)||level<1||level>15||
               !next.m_wire_power.emplace(k,level).second)return false;
            break;
        }
        case 'D':case 'M':{
            Pending e;if(!(s>>e.remaining)||!read_type(s,e.target)||!(s>>e.priority>>e.sequence))return false;
            const bool repeater=e.target==Block_Types::Repeater||e.target==Block_Types::Repeater_On;
            const bool clamp=e.target==Block_Types::Signal_Clamp||e.target==Block_Types::Signal_Clamp_Off;
            if(e.remaining<1||e.remaining>(tag=='M'||clamp?2:8)||e.priority< -3||e.priority>0||
               (tag=='M'?e.target!=Block_Types::Copper_Meter:!repeater&&!clamp)||
               e.sequence>=next.m_event_sequence||!sequences.insert(e.sequence).second)return false;
            auto& map=tag=='M'?next.m_meter_pending:next.m_pending;if(!map.emplace(k,e).second)return false;break;}
        case 'B':{
            Button_Pulse pulse{};
            if(!(s>>pulse.remaining)||pulse.remaining<1||
               pulse.remaining>(version>=7?k_wood_button_ticks:k_button_ticks))return false;
            if(version>=7){
                if(!(s>>pulse.sequence)||pulse.sequence>=next.m_event_sequence||
                   !sequences.insert(pulse.sequence).second)return false;
            }else{
                // Старый формат не сохранял порядок нажатий. При миграции
                // назначаем детерминированный порядок строк из сохранения.
                pulse.sequence=next.m_event_sequence++;
            }
            if(!next.m_pulses.emplace(k,pulse).second)return false;
            break;}
        case 'O':{
            Observer_Pulse pulse{};
            if(!(s>>pulse.remaining)||pulse.remaining<1||pulse.remaining>2)return false;
            if(version>=8){
                if(!(s>>pulse.sequence)||pulse.sequence>=next.m_event_sequence||
                   !sequences.insert(pulse.sequence).second)return false;
            }else{
                // В старых мирах у наблюдателя не было номера назначения.
                // Восстанавливаем порядок строк, не изменяя оставшиеся таймеры.
                pulse.sequence=next.m_event_sequence++;
            }
            if(!next.m_observer_pulse.emplace(k,pulse).second)return false;
            break;}
        case 'A':{Actuator_Pending e;if(!read_type(s,e.type)||!(s>>e.remaining)||!Copper_Automation::actuator(e.type)||e.remaining<1||e.remaining>Copper_Automation::delay||!next.m_actuators.emplace(k,e).second)return false;break;}
        case 'C':if(!next.m_powered_doors.insert(k).second)return false;break;
        case 'W':{
            if(!next.m_neighbor_wakes.insert(k).second)return false;
            uint64_t seq=0;
            if(version>=2){
                if(!(s>>seq)||seq>=next.m_event_sequence||!sequences.insert(seq).second)return false;
            }else seq=next.m_event_sequence++; // legacy snapshot: preserve W-record order
            next.m_neighbor_wake_order.emplace(k,seq);
            break;}
        case 'E':{
            if(version<3)return false;
            Neighbor_Delivery e{};e.target=k;
            if(!read_key(s,e.source)||!(s>>e.sequence)||e.sequence>=next.m_event_sequence)return false;
            if(version>=5){int value=0;if(!(s>>value)||value < -1||value>15)return false;
                e.direct_sample=static_cast<int8_t>(value);}
            int64_t distance=0;
            for(int i=0;i<3;++i)distance+=std::abs(int64_t(e.source[i])-k[i]);
            if(distance!=1)return false;
            // E records are separate from W indexes; a matching W may reuse
            // its first-arrival sequence, but separate deliveries cannot.
            if(!next.m_neighbor_deliveries.empty()&&
               e.sequence<=next.m_neighbor_deliveries.back().sequence)return false;
            next.m_neighbor_deliveries.push_back(e);
            break;}
        case 'T':{
            if(version<4)return false;
            uint64_t until=0,count=0;
            if(!(s>>until>>count)||count>8||until>next.m_logic_tick+160)return false;
            std::vector<uint64_t> history;
            history.reserve(static_cast<size_t>(count));
            for(uint64_t i=0;i<count;++i){
                uint64_t tick=0;
                if(!(s>>tick)||tick>next.m_logic_tick||
                   (next.m_logic_tick-tick)>60||
                   (!history.empty()&&tick<=history.back()))return false;
                history.push_back(tick);
            }
            if(history.empty()&&until==0)return false;
            if(until!=0)next.m_torch_burn_until.emplace(k,until);
            if(!next.m_torch_off_history.emplace(k,std::move(history)).second)return false;
            break;}
        case 'V':if(!next.m_observer_wakes.insert(k).second)return false;break;
        case 'R':if(!next.m_retry_pistons.insert(k).second)return false;break;
        case 'X':if(!next.m_short_retractions.insert(k).second)return false;break;
        case 'Q':{Observer_Snapshot e;if(!read_key(s,e.watched)||!(s>>e.value))return false;
            int64_t distance=0;for(int i=0;i<3;++i)distance+=std::abs(int64_t(e.watched[i])-k[i]);const bool adjacent=distance==1;
            // Check adjacency with widened arithmetic before accepting arbitrary coordinates.
            if(!adjacent||!next.m_observed_state.emplace(k,e).second)return false;
            break;}
        case 'S':{Mechanism_Snapshot e;unsigned facing;
            if(!read_type(s,e.type)||!(s>>facing>>e.direct)||(!piston(e.type)&&!Copper_Automation::actuator(e.type))||facing>7||e.direct<0||e.direct>15)return false;
            e.facing=static_cast<uint8_t>(facing);for(auto& n:e.neighbors)if(!(s>>n))return false;
            if(!next.m_mechanism_snapshots.emplace(k,e).second)return false;
            break;}
        case 'P':{Piston_Motion_State e{};Copper_Logic_Key dir;int extending;unsigned count;
            if(!(s>>dir[0]>>dir[1]>>dir[2]>>extending>>e.remaining>>count)||extending<0||extending>1||e.remaining<1||e.remaining>k_piston_motion_ticks||count<1||count>13)return false;
            e.direction=pos_of(dir);e.extending=extending!=0;bool cardinal=false;for(const auto& d:kDirs)cardinal|=d==e.direction;if(!cardinal)return false;
            for(unsigned i=0;i<count;++i){Block_Edit b{};Copper_Logic_Key p;unsigned meta;
                if(!read_key(s,p)||!read_type(s,b.type)||!(s>>meta)||meta>255||b.type==Block_Types::Air)return false;
                b.pos=pos_of(p);b.meta=static_cast<uint8_t>(meta);e.sources.push_back(b);}
            if(e.sources.back().type!=Block_Types::Piston_Head||!(s>>count)||count<2||count>128)return false;
            for(unsigned i=0;i<count;++i){Copper_Logic_Key p;if(!read_key(s,p)||!next.m_piston_reserved.insert(p).second)return false;e.reserved.push_back(p);}
            const auto base=pos_of(k);const auto front=base+(e.extending?e.direction:-e.direction);
            auto has=[&](glm::ivec3 p){return std::find(e.reserved.begin(),e.reserved.end(),key_of(p))!=e.reserved.end();};
            if(!has(base)||!has(front)||e.sources.back().pos!=(e.extending?base:front))return false;
            for(const auto& b:e.sources)if(!has(b.pos)||!has(b.pos+e.direction))return false;
            // All cells of one motion are local to its base (12 movable blocks).
            for(const auto& p:e.reserved)for(int i=0;i<3;++i)if(std::abs(int64_t(p[i])-k[i])>14)return false;
            if(!next.m_piston_motions.emplace(k,std::move(e)).second)return false;
            next.m_restored_motions.insert(k);break;}
        default:return false;
        }
        if(!done(s))return false;
    }
    if(!complete)return false;
    // После загрузки формируем индекс по уже сохранённым P-записям.
    // Конечная клетка движения не может принадлежать двум движениям сразу.
    for(const auto& [base,state]:next.m_piston_motions)
        for(size_t i=0;i+1<state.sources.size();++i){
            const auto key=key_of(state.sources[i].pos+state.direction);
            if(!next.m_piston_moving_destinations.insert(key).second)return false;
        }
    if(version>=3){
        // First delivery must match the coalesced W index when present.
        std::map<Copper_Logic_Key,uint64_t> first;
        for(const auto& e:next.m_neighbor_deliveries){
            first.try_emplace(e.target,e.sequence);
            if(sequences.count(e.sequence)&&
               (!next.m_neighbor_wake_order.count(e.target)||
                next.m_neighbor_wake_order.at(e.target)!=e.sequence))return false;
            sequences.insert(e.sequence);
        }
        for(const auto& [k,seq]:first)
            if(next.m_neighbor_wake_order.count(k)&&next.m_neighbor_wake_order.at(k)!=seq)return false;
    }
    while(std::getline(in,line))if(line.find_first_not_of(" \t\r")!=std::string::npos)return false;
    if(in.bad())return false;
    *this=std::move(next);return true;
}

void Logic_Manager::step(const World_Access& world) {
    ++m_logic_tick;
    // Окно выгорания — 60 игровых тиков; забываем старые выключения.
    for(auto it=m_torch_off_history.begin();it!=m_torch_off_history.end();){
        auto& ticks=it->second;
        std::erase_if(ticks,[this](uint64_t tick){return m_logic_tick-tick>60;});
        const auto burn=m_torch_burn_until.find(it->first);
        if(burn!=m_torch_burn_until.end()&&m_logic_tick>=burn->second)
            m_torch_burn_until.erase(burn);
        if(ticks.empty()&&!m_torch_burn_until.count(it->first))
            it=m_torch_off_history.erase(it);
        else ++it;
    }
    const auto finishing_loaded_extensions=advance_piston_motions(world);
    m_relocated.clear();m_retrack.clear();
    Sim sim{world, std::move(m_wire_power), &m_piston_moving_destinations};

    // 1. Забыть узлы, которых больше нет (сломаны), и их таймеры. Непрогруженные — не трогаем.
    for (auto it = m_nodes.begin(); it != m_nodes.end();) {
        const glm::ivec3 p = pos_of(*it);
        // Retain BUD/observer snapshots and wakes while their owner is not resident.
        if (!world.loaded(p.x, p.y, p.z)) { ++it; continue; }
        const auto t=world.type(p.x,p.y,p.z);
        if (!is_node(t)) {
            m_pending.erase(*it);
            m_diode_nodes.erase(*it);
            m_torch_off_history.erase(*it);m_torch_burn_until.erase(*it);
            m_pulses.erase(*it);
            m_observed_state.erase(*it);m_observer_wakes.erase(*it);
            m_observer_pulse.erase(*it);
            m_actuators.erase(*it);
            m_meter_pending.erase(*it);
            m_mechanism_snapshots.erase(*it);m_retry_pistons.erase(*it);m_short_retractions.erase(*it);m_neighbor_wakes.erase(*it);m_neighbor_wake_order.erase(*it);
            it = m_nodes.erase(it);
        } else {
            if(t!=Block_Types::Signal_Clamp && t!=Block_Types::Signal_Clamp_Off){
                m_torch_off_history.erase(*it);m_torch_burn_until.erase(*it);
            }
            if(t!=Block_Types::Observer){m_observed_state.erase(*it);m_observer_wakes.erase(*it);m_observer_pulse.erase(*it);}
            if(t!=Block_Types::Piston&&t!=Block_Types::Sticky_Piston&&!Copper_Automation::actuator(t)&&
               t!=Block_Types::Repeater&&t!=Block_Types::Repeater_On&&
               t!=Block_Types::Copper_Meter&&t!=Block_Types::Signal_Clamp&&t!=Block_Types::Signal_Clamp_Off){
                m_mechanism_snapshots.erase(*it);m_retry_pistons.erase(*it);m_short_retractions.erase(*it);m_neighbor_wakes.erase(*it);m_neighbor_wake_order.erase(*it);
            }
            ++it;
        }
    }

    // 2. Сигнал проводов по состоянию на начало тика: от источников, затем на −1 по проводам.
    // Signal attenuation is bounded to 15. Propagate high-to-low with 16 buckets
    // rather than repeatedly sweeping every wire until no changes remain.
    std::vector<std::pair<Copper_Logic_Key,uint8_t>> previous_levels;
    auto solve_wires=[&]{
    previous_levels.clear();
    const bool watch_wire_levels=!m_mechanism_snapshots.empty()||
                                 !m_diode_nodes.empty()||!m_observed_state.empty();
    // Без потребителей сигнала сохраняем исходный быстрый полный пересчёт.
    // При наличии подписчиков повторно используем узлы карты и фиксируем фронты.
    if(!watch_wire_levels)sim.wire_power.clear();
    else for(auto& [key,level]:sim.wire_power){
        if(level>0)previous_levels.emplace_back(key,static_cast<uint8_t>(level));
        level=-1;
    }
    // Для тихих сетей компилятор полностью удаляет учёт очередности фронтов.
    // Активный режим хранит фактический порядок обхода каждого уровня.
    std::array<std::vector<Copper_Logic_Key>,16> wire_front_order;
    auto propagate_wires=[&]<bool Track>(){
    std::array<std::vector<glm::ivec3>,16> power_buckets;
    for (const Copper_Logic_Key& k : m_nodes) {
        const glm::ivec3 p = pos_of(k);
        if (!world.loaded(p.x, p.y, p.z) || !is_wire(world.type(p.x, p.y, p.z))) continue;
        int seed = 0;
        for (const glm::ivec3& d : kDirs) {
            const glm::ivec3 n = p + d;
            const Block_Types t = sim.type(n);
            if (is_node(t) && !is_wire(t)) {
                seed = std::max(seed, emit(t, sim.meta(n), n, p));
            }
            if (conductor(t)) seed = std::max(seed, sim.source_power(n));
        }
        sim.wire_power[k] = seed;
        if (seed > 1 || (Track && seed == 1)) power_buckets[seed].push_back(p);
    }
    // Только не посещённые текущим проходом записи остались с маркером -1.
    // Убираем их до распространения: больше никаких ложных проводных узлов.
    if constexpr (Track){
        for(auto it=sim.wire_power.begin();it!=sim.wire_power.end();){
            if(it->second<0)it=sim.wire_power.erase(it);
            else ++it;
        }
    }
    // Порядок распространения фронта остаётся прежним (грани Block_Face).
    // В отличие от NC-уведомлений этот порядок не объявляется эталоном Java.
    for (int level=15;level>=(Track?1:2);--level) {
        for (const glm::ivec3& p : power_buckets[level]) {
            const auto source_it=sim.wire_power.find(key_of(p));
            if (source_it==sim.wire_power.end() || source_it->second!=level) continue;
            if constexpr (Track)wire_front_order[level].push_back(key_of(p));
            if(level==1)continue; // Сигнал нулевой мощности дальше не передаётся.
            auto spread=[&](glm::ivec3 n){
                auto it=sim.wire_power.find(key_of(n));
                if(it==sim.wire_power.end() || it->second>=level-1) return;
                if(!wire_linked(p,sim.meta(p),n,sim.meta(n),[&](glm::ivec3 q){return sim.type(q);})) return;
                it->second=level-1;
                if(level>2 || Track)power_buckets[level-1].push_back(n);
            };
            for(const auto& d:kDirs)spread(p+d);
            // Диагональные чтения нужны только при наличии полноценной опоры.
            // Ступень вверх не проверяем под перекрытием, вниз — без нижней опоры.
            if((sim.meta(p)&7u)==0u){
                const glm::ivec3 up(0,1,0);
                const bool open_above=!Copper_Wire_Topology::full_conductor(sim.type(p+up));
                const bool floor_support=Copper_Wire_Topology::full_conductor(sim.type(p-up));
                if(open_above||floor_support)for(const auto& d:Copper_Wire_Topology::cardinal){
                    const auto neighbor=sim.type(p+d);
                    if(open_above&&Copper_Wire_Topology::full_conductor(neighbor))spread(p+d+up);
                    if(floor_support&&!Copper_Wire_Topology::full_conductor(neighbor))spread(p+d-up);
                }
            }
        }
    }
    };
    if(watch_wire_levels)propagate_wires.template operator()<true>();
    else propagate_wires.template operator()<false>();
    // NC отправляются после расчёта уровней, но не в порядке координат.
    // Более сильный участок фронта должен разбудить свою ветвь раньше дальней:
    // при усилении ориентируемся на новый уровень, при ослаблении — на старый.
    // Это детерминированное приближение порядка распространения; точное
    // поблочное исполнение пыли Java с рекурсивными PP/NC ещё не реализовано.
    if(watch_wire_levels){
        struct Wire_Transition {
            Copper_Logic_Key key;
            uint8_t old_level;
            uint8_t new_level;
        };
        // Спад сигнала по-прежнему сортируется по прежней мощности.
        // Для усиления порядок при одинаковом уровне берём из обхода
        // фронта, а не из отсортированного по координатам контейнера.
        std::array<std::vector<Wire_Transition>,16> falling_by_strength;
        // Новые фронты собираются в отсортированный плотный массив без
        // дополнительных узлов дерева и аллокации на каждый провод.
        std::vector<Wire_Transition> rising_by_key;
        auto old_it=previous_levels.begin();
        auto new_it=sim.wire_power.begin();
        while(old_it!=previous_levels.end()||new_it!=sim.wire_power.end()){
            Copper_Logic_Key key{};
            int old_level=0,new_level=0;
            if(new_it==sim.wire_power.end()||
               (old_it!=previous_levels.end()&&old_it->first<new_it->first)){
                key=old_it->first;old_level=old_it->second;++old_it;
            }else if(old_it==previous_levels.end()||new_it->first<old_it->first){
                key=new_it->first;new_level=new_it->second;++new_it;
            }else{
                key=new_it->first;
                old_level=old_it->second;
                new_level=new_it->second;
                ++old_it;++new_it;
            }
            if(old_level==new_level)continue;
            const Wire_Transition transition{
                key,static_cast<uint8_t>(old_level),static_cast<uint8_t>(new_level)
            };
            if(new_level>old_level)rising_by_key.push_back(transition);
            else falling_by_strength[old_level].push_back(transition);
        }
        constexpr glm::ivec3 nc_directions[6]={
            {-1,0,0},{1,0,0},{0,-1,0},{0,1,0},{0,0,-1},{0,0,1}
        };
        auto deliver_wire_change=[&](const Wire_Transition& transition){
            const auto p=pos_of(transition.key);
            // При выгрузке источника не создаём виртуальный фронт.
            // При удалении загруженного провода передаём его последний спад.
            if(!world.loaded(p.x,p.y,p.z))return;
            uint8_t connections=0;
            for(unsigned i=0;i<6;++i)
                if(sim.wire_points(p,p+nc_directions[i]))connections|=static_cast<uint8_t>(1u<<i);
            notify_change_internal(p,Block_Types::Copper_Wire,sim.meta(p),transition.new_level,connections);
            // Обычная Java рассылает NC вокруг провода, затем вокруг каждой
            // из шести соседних позиций. Промежуточной клетке НЕ обязательно
            // быть проводником: BUD/QC-схемы зависят и от таких уведомлений.
            // Шесть первых NC уже поставлены в очередь выше. Здесь добавляем
            // следующие 36 позиций в порядке W, E, D, U, N, S для обоих циклов.
            // Повторы между направлениями оставляем отдельными событиями.
            for(const auto& direction:nc_directions){
                const auto center=p+direction;
                const auto source=key_of(center);
                for(const auto& side:nc_directions){
                    const auto target=key_of(center+side);
                    // Не создаём десятки записей для воздуха: сохраняем только
                    // подписанные механизмы, включая временно выгруженные.
                    if(!m_mechanism_snapshots.count(target)&&!m_diode_nodes.count(target))continue;
                    // Снимок отражает питание именно промежуточной клетки,
                    // а не исходного провода. Для воздуха это ноль, для
                    // проводящей опоры — её мощность, для диода — его выход.
                    const int power=sim.neighbor_power(center,center+side);
                    const uint64_t sequence=m_event_sequence++;
                    m_neighbor_deliveries.push_back({source,target,sequence,static_cast<int8_t>(power)});
                    if(m_neighbor_wakes.insert(target).second)
                        m_neighbor_wake_order.emplace(target,sequence);
                }
                // Косвенное NC не будит наблюдателя: отслеживаемое состояние
                // здесь не менялось, даже если само уведомление было доставлено.
            }
        };
        // Для спада используем прежнюю мощность и фактическую связность
        // графа. Связанные ветви одного уровня больше не сортируются по XYZ.
        // При смене топологии соседство может отсутствовать — тогда работает
        // детерминированный запасной проход по старой мощности.
        std::vector<Wire_Transition> falling_indexed;
        for(int strength=15;strength>=1;--strength)
            for(const auto& transition:falling_by_strength[strength])
                falling_indexed.push_back(transition);
        std::vector<uint8_t> falling_delivered(falling_indexed.size(),0);
        std::array<std::vector<size_t>,16> falling_front_order;
        std::vector<uint8_t> rising_delivered(rising_by_key.size(),0);
        // Общий вычислитель хеша используется для поиска фронтов по клеткам.
        const auto wire_hash=[](const Copper_Logic_Key& k)->size_t{
            uint64_t h=uint64_t(uint32_t(k[0]))*0x9E3779B185EBCA87ULL;
            h^=uint64_t(uint32_t(k[1]))*0xC2B2AE3D27D4EB4FULL;
            h^=uint64_t(uint32_t(k[2]))*0x165667B19E3779F9ULL;
            h^=h>>33;h*=0xFF51AFD7ED558CCDULL;h^=h>>33;
            return static_cast<size_t>(h);
        };
        constexpr size_t empty_index=std::numeric_limits<size_t>::max();
        struct Transition_Index {
            size_t mask;
            std::vector<size_t> slots;
        };
        auto make_index=[&](const auto& transitions){
            size_t count=1;
            while(count<transitions.size()*2+1)count*=2;
            Transition_Index index{count-1,std::vector<size_t>(count,empty_index)};
            for(size_t i=0;i<transitions.size();++i){
                size_t slot=wire_hash(transitions[i].key)&index.mask;
                while(index.slots[slot]!=empty_index)slot=(slot+1)&index.mask;
                index.slots[slot]=i;
            }
            return index;
        };
        const auto rising_lookup=make_index(rising_by_key);
        const auto falling_lookup=make_index(falling_indexed);
        auto find_transition=[&](const auto& transitions,const Transition_Index& index,
                                 const Copper_Logic_Key& key)->size_t{
            size_t slot=wire_hash(key)&index.mask;
            while(index.slots[slot]!=empty_index &&
                  transitions[index.slots[slot]].key!=key)
                slot=(slot+1)&index.mask;
            return index.slots[slot];
        };
        auto deliver_falling=[&](size_t index){
            if(falling_delivered[index])return;
            const auto& transition=falling_indexed[index];
            falling_delivered[index]=1;
            deliver_wire_change(transition);
            const int next_strength=int(transition.old_level)-1;
            if(next_strength<1)return;
            const glm::ivec3 p=pos_of(transition.key);
            // События исходят из более сильного участка в последовательности
            // направлений связей. Не добавляем отсоединённые/выгруженные ветви.
            auto follow=[&](glm::ivec3 n){
                const auto candidate=find_transition(falling_indexed,falling_lookup,key_of(n));
                if(candidate==empty_index || falling_delivered[candidate] ||
                   falling_indexed[candidate].old_level!=next_strength)return;
                if(!wire_linked(p,sim.meta(p),n,sim.meta(n),[&](glm::ivec3 q){return sim.type(q);}))return;
                falling_front_order[next_strength].push_back(candidate);
            };
            for(const auto& d:kDirs)follow(p+d);
            if((sim.meta(p)&7u)==0u){
                const glm::ivec3 up(0,1,0);
                const bool open_above=!Copper_Wire_Topology::full_conductor(sim.type(p+up));
                const bool floor_support=Copper_Wire_Topology::full_conductor(sim.type(p-up));
                if(open_above||floor_support)for(const auto& d:Copper_Wire_Topology::cardinal){
                    const auto neighbor=sim.type(p+d);
                    if(open_above&&Copper_Wire_Topology::full_conductor(neighbor))follow(p+d+up);
                    if(floor_support&&!Copper_Wire_Topology::full_conductor(neighbor))follow(p+d-up);
                }
            }
        };
        for(int strength=15;strength>=1;--strength){
            // Усиление: фактический порядок нового обхода мощности.
            for(const auto& key:wire_front_order[strength]){
                const size_t index=find_transition(rising_by_key,rising_lookup,key);
                if(index==empty_index||rising_delivered[index])continue;
                deliver_wire_change(rising_by_key[index]);
                rising_delivered[index]=1;
            }
            // Спад: сначала обнаруженные от прежних сильных проводов ветви.
            for(const size_t index:falling_front_order[strength])deliver_falling(index);
            // Изолированные источники и удалённая топология сохраняют
            // прежнюю надёжную очередность по мощности, затем координатам.
            for(const auto& transition:falling_by_strength[strength]){
                const size_t index=find_transition(falling_indexed,falling_lookup,transition.key);
                if(index!=empty_index)deliver_falling(index);
            }
        }
        // Страховка: ни один фронт не теряется, даже если новая топология
        // не добавила провод в очередь распространения.
        for(size_t i=0;i<rising_by_key.size();++i)
            if(!rising_delivered[i])deliver_wire_change(rising_by_key[i]);
    }

    };
    solve_wires();

    // Быстрая локальная проверка: полный пересчёт нужен только тогда,
    // когда переключившийся источник может влиять на отслеживаемый провод.
    // Нулевые уровни тоже учитываются: такой провод может сейчас включиться.
    auto near_wire=[&](glm::ivec3 p,int radius){
        if(sim.wire_power.empty())return false;
        for(int x=-radius;x<=radius;++x)for(int y=-radius;y<=radius;++y)for(int z=-radius;z<=radius;++z)
            if(std::abs(x)+std::abs(y)+std::abs(z)<=radius&&
               sim.wire_power.count(key_of(p+glm::ivec3(x,y,z))))return true;
        return false;
    };
    // Датчики освещённости обновляются раз в 20 игровых тиков. Каждый
    // изменённый выход является отдельным событием: решаем сеть до записи
    // следующего датчика, сохраняя промежуточные NC при 15 -> 0 -> 15.
    const bool sample_daylight=(m_daylight_phase++%20u)==0u;
    if(sample_daylight&&world.daylight_signal)for(const auto& k:m_nodes){
        const auto p=pos_of(k);if(sim.type(p)!=Block_Types::Copper_Daylight)continue;
        const auto meta=sim.meta(p);
        const auto next=static_cast<uint8_t>((meta&Copper_Automation::inverted)|
            std::clamp(world.daylight_signal(p,(meta&Copper_Automation::inverted)!=0),0,15));
        if(next==meta)continue;
        write_block(world,p,Block_Types::Copper_Daylight,next);
        if(near_wire(p,2))solve_wires();
    }
    const auto before_scheduled_outputs=m_changed.size();
    // Timers are advanced once. Due diode/meter events are ordered by the
    // priority captured at scheduling and then by insertion sequence. Re-read
    // inputs at execution: an earlier event may invalidate a later one.
    auto meter_next=[&](glm::ivec3 p){
        const auto meta=sim.meta(p);const auto out=facing_offset(meta);
        const auto rear=p-out;const glm::ivec3 side{-out.z,0,out.x};
        const auto container=world.container_signal?world.container_signal(rear):std::nullopt;
        const int input=container?std::clamp(*container,0,15):sim.repeater_input(rear,p);
        const auto side_input=[&](glm::ivec3 q){const auto t=sim.type(q);return is_wire(t)?sim.wire_level(q):
            (t==Block_Types::Repeater_On||t==Block_Types::Copper_Meter||t==Block_Types::Observer)?emit(t,sim.meta(q),q,p):0;};
        const int flank=std::max(side_input(p+side),side_input(p-side));
        return static_cast<uint8_t>((meta&15u)|(Copper_Meter::compare(input,flank,(meta&Copper_Meter::subtract_bit)!=0)<<4u));
    };
    struct Diode_Intent { Block_Types desired; int delay; bool locked; };
    auto diode_intent=[&](glm::ivec3 p,Block_Types t,uint8_t meta)->std::optional<Diode_Intent>{
        if(t==Block_Types::Signal_Clamp||t==Block_Types::Signal_Clamp_Off){
            const auto it=m_torch_burn_until.find(key_of(p));
            const bool burned=it!=m_torch_burn_until.end() && m_logic_tick<it->second;
            // Факел не считывает собственный выход с опорного блока.
            // Если вход не запитан и выгорания нет, выход непрерывен.
            const bool on=!burned && sim.full_power(support_of(p,t,meta))==0;
            return Diode_Intent{on?Block_Types::Signal_Clamp:Block_Types::Signal_Clamp_Off,k_clamp_delay_ticks,false};
        }
        if(t!=Block_Types::Repeater&&t!=Block_Types::Repeater_On)return std::nullopt;
        const auto out=facing_offset(meta);
        for(const auto& d:kDirs){
            if(d==out||d==-out||d.y!=0)continue;
            const auto q=p+d;const auto qt=sim.type(q);
            if((qt==Block_Types::Repeater_On||qt==Block_Types::Copper_Meter)&&emit(qt,sim.meta(q),q,p)>0)
                return Diode_Intent{t,2*repeater_delay(meta),true};
        }
        return Diode_Intent{sim.repeater_input(p-out,p)>0?Block_Types::Repeater_On:Block_Types::Repeater,2*repeater_delay(meta),false};
    };
    auto is_repeater=[](Block_Types t){return t==Block_Types::Repeater||t==Block_Types::Repeater_On;};
    auto is_clamp=[](Block_Types t){return t==Block_Types::Signal_Clamp||t==Block_Types::Signal_Clamp_Off;};
    auto priority_of=[&](glm::ivec3 p,Block_Types t){
        if(!is_repeater(t)&&t!=Block_Types::Copper_Meter)return 0;
        const auto out=facing_offset(sim.meta(p));const auto q=p+out;const auto qt=sim.type(q);
        const bool feeds_diode=(is_repeater(qt)||qt==Block_Types::Copper_Meter)&&facing_offset(sim.meta(q))!=-out;
        if(t==Block_Types::Copper_Meter)return feeds_diode?-1:0;
        return feeds_diode?-3:(t==Block_Types::Repeater_On?-2:-1);
    };
    auto schedule=[&](glm::ivec3 p,Block_Types t,Block_Types desired,int delay){
        auto& timers=t==Block_Types::Copper_Meter?m_meter_pending:m_pending;
        const auto k=key_of(p);
        if(!timers.count(k))timers.emplace(k,Pending{delay,desired,priority_of(p,t),m_event_sequence++});
    };
    auto schedule_if_needed=[&](glm::ivec3 p){
        const auto t=sim.type(p);const auto meta=sim.meta(p);
        if(t==Block_Types::Copper_Meter){if(meter_next(p)!=meta)schedule(p,t,t,2);return;}
        const auto intent=diode_intent(p,t,meta);
        if(intent&&!intent->locked&&intent->desired!=t)schedule(p,t,intent->desired,intent->delay);
    };
    struct Due { Copper_Logic_Key key; Pending event; bool meter; };
    std::vector<Due> due;
    std::vector<Copper_Logic_Key> diodes;
    // Rebuild from resident blocks. m_nodes is coordinate-sorted, but the
    // scheduled-tick sequence must follow incoming NC notifications instead.
    // Индекс выгруженного диода нельзя забывать: изменения соседнего провода
    // продолжают поступать, пока сам приёмник ещё не загружен.
    for(const auto& k:m_nodes){
        const auto p=pos_of(k);
        if(!world.loaded(p.x,p.y,p.z))continue;
        const auto t=sim.type(p);
        if(t!=Block_Types::Copper_Meter)m_meter_pending.erase(k);
        if(!is_repeater(t)&&!is_clamp(t))m_pending.erase(k);
        if(t==Block_Types::Copper_Meter||is_repeater(t)||is_clamp(t)){
            diodes.push_back(k);
            m_diode_nodes.insert(k);
        }else m_diode_nodes.erase(k);
    }
    // Avoid re-sorting every diode if only a few received NC updates.
    // Cost is O(D + W log W), not O(D log D), where W is the number of
    // notified diodes. Quiet ticks retain the original linear scan.
    if(!m_neighbor_wake_order.empty()){
        std::vector<std::pair<uint64_t,Copper_Logic_Key>> first;
        for(const auto& [k,sequence]:m_neighbor_wake_order)
            if(m_diode_nodes.count(k)&&m_neighbor_wakes.count(k)&&
               world.loaded(k[0],k[1],k[2]))
                first.emplace_back(sequence,k);
        if(!first.empty()){
            std::sort(first.begin(),first.end());
            std::vector<Copper_Logic_Key> ordered;
            ordered.reserve(diodes.size());
            for(const auto& [sequence,k]:first)ordered.push_back(k);
            for(const auto& k:diodes)if(!m_neighbor_wakes.count(k))ordered.push_back(k);
            diodes.swap(ordered);
        }
    }
    // Прямой фронт повторителя может исчезнуть между двумя игровыми тиками.
    // Запоминаем его при доставке NC, независимо от конечного состояния источника.
    auto schedule_captured_front=[&](const Neighbor_Delivery& delivery){
        if(delivery.direct_sample<=0||!m_neighbor_wakes.count(delivery.target) ||
           m_pending.count(delivery.target))return false;
        const auto p=pos_of(delivery.target);
        if(!world.loaded(p.x,p.y,p.z)||sim.type(p)!=Block_Types::Repeater)return false;
        if(delivery.source!=key_of(p-facing_offset(sim.meta(p))))return false;
        const auto intent=diode_intent(p,Block_Types::Repeater,sim.meta(p));
        if(!intent||intent->locked)return false;
        schedule(p,Block_Types::Repeater,Block_Types::Repeater_On,intent->delay);
        return true;
    };
    std::set<Copper_Logic_Key> scheduled_from_nc;
    for(const auto& delivery:m_neighbor_deliveries)
        if(schedule_captured_front(delivery))scheduled_from_nc.insert(delivery.target);
    for(const auto& k:diodes){
        const auto p=pos_of(k);const auto t=sim.type(p);
        const bool meter=t==Block_Types::Copper_Meter;
        auto& timers=meter?m_meter_pending:m_pending;
        auto it=timers.find(k);
        if(it!=timers.end()){
            const auto target=it->second.target;
            if(!meter&&((is_repeater(t)&&!is_repeater(target))||(is_clamp(t)&&!is_clamp(target)))){
                timers.erase(it);schedule_if_needed(p);
            }else if(scheduled_from_nc.count(k)){
                // Только что назначенный тик не уменьшается в том же проходе.
            }else if(--it->second.remaining<=0){due.push_back({k,it->second,meter});timers.erase(it);}
        }else schedule_if_needed(p);
        // A diode consumes this NC in its scheduling phase. BUD/actuator
        // wakes remain for their later mechanism phase in the same tick.
        m_neighbor_wakes.erase(k);
        m_neighbor_wake_order.erase(k);
    }
    struct Button_Release {
        glm::ivec3 pos;
        Block_Types target;
        uint8_t meta;
        uint64_t sequence;
    };
    std::vector<Button_Release> releases;
    // Фиксируем все запланированные отпускания до исполнения любого
    // события. Каждая кнопка получает один тик таймера за игровой шаг.
    for(auto it=m_pulses.begin();it!=m_pulses.end();){
        const glm::ivec3 p=pos_of(it->first);
        if(!world.loaded(p.x,p.y,p.z)){++it;continue;}
        const Block_Types t=sim.type(p);
        const uint8_t meta=sim.meta(p);
        const bool basic=t==Block_Types::Button_Pressed;
        const bool variant=get_block_props(t).shape==Block_Shape::Button&&
                           (meta&Block_Meta::active_bit)!=0u;
        if(!basic&&!variant){it=m_pulses.erase(it);continue;}
        if(--it->second.remaining<=0){
            releases.push_back({p,basic?Block_Types::Button:t,
                                basic?meta:static_cast<uint8_t>(meta&~Block_Meta::active_bit),
                                it->second.sequence});
            it=m_pulses.erase(it);
        }else ++it;
    }
    struct Observer_Transition {
        glm::ivec3 pos;
        bool rise;
        uint64_t sequence;
    };
    std::vector<Observer_Transition> observer_due;
    // Продвигаем таймеры только загруженных наблюдателей. Завершённые
    // переходы исполняются вместе с кнопками и диодами по общему FIFO.
    for(auto it=m_observer_pulse.begin();it!=m_observer_pulse.end();){
        const auto p=pos_of(it->first);
        if(!world.loaded(p.x,p.y,p.z)){++it;continue;}
        if(sim.type(p)!=Block_Types::Observer){it=m_observer_pulse.erase(it);continue;}
        if(--it->second.remaining<=0){
            observer_due.push_back({p,(sim.meta(p)&Block_Meta::active_bit)==0u,
                                    it->second.sequence});
            it=m_observer_pulse.erase(it);
        }else ++it;
    }
    enum class Scheduled_Kind : uint8_t { Diode, Button, Observer };
    struct Scheduled_Output {
        Scheduled_Kind kind;
        size_t index;
        int priority;
        uint64_t sequence;
    };
    std::vector<Scheduled_Output> scheduled;
    scheduled.reserve(due.size()+releases.size()+observer_due.size());
    for(size_t i=0;i<due.size();++i)
        scheduled.push_back({Scheduled_Kind::Diode,i,due[i].event.priority,due[i].event.sequence});
    // Обычный приоритет кнопки равен 0; она не должна обгонять уже
    // назначенный повторитель с более высоким приоритетом (-1/-3).
    for(size_t i=0;i<releases.size();++i)
        scheduled.push_back({Scheduled_Kind::Button,i,0,releases[i].sequence});
    for(size_t i=0;i<observer_due.size();++i)
        scheduled.push_back({Scheduled_Kind::Observer,i,0,observer_due[i].sequence});
    // Все устройства данного прохода имеют одинаковый срок исполнения.
    // Приоритет проверяется раньше FIFO; координаты не влияют на порядок.
    std::sort(scheduled.begin(),scheduled.end(),[](const Scheduled_Output& a,const Scheduled_Output& b){
        if(a.priority!=b.priority)return a.priority<b.priority;
        return a.sequence<b.sequence;
    });
    // Граница между NC, пришедшими до тика, и уведомлениями от выходов
    // выполняемых сейчас назначенных событий. Поздние NC нельзя
    // откладывать до следующего тика или сортировать по координатам.
    const size_t deliveries_before_outputs=m_neighbor_deliveries.size();
    // A diode may feed a wire directly or via a strongly powered support.
    // Avoid repeated whole-network solves for purely direct diode cascades.
    // Dirty wire state is refreshed before another due event can read it.
    bool wires_dirty=false;
    for(const auto& scheduled_event:scheduled){
        // Каждый назначенный тик видит все изменения предыдущего.
        // Иначе переключение диода и следующего наблюдателя может
        // схлопнуться в единственный конечный уровень проводной сети.
        if(wires_dirty){solve_wires();wires_dirty=false;}
        if(scheduled_event.kind==Scheduled_Kind::Observer){
            const auto& edge=observer_due[scheduled_event.index];
            const auto meta=sim.meta(edge.pos);
            if(sim.type(edge.pos)!=Block_Types::Observer)continue;
            const auto next=static_cast<uint8_t>(edge.rise
                ?(meta|Block_Meta::active_bit):(meta&~Block_Meta::active_bit));
            // Каждое переключение — самостоятельное событие, видимое
            // соседним диодам и проводам до следующего scheduled tick.
            if(next!=meta){
                write_block(world,edge.pos,Block_Types::Observer,next);
                if(near_wire(edge.pos,2)){solve_wires();wires_dirty=false;}
            }
            if(edge.rise){
                // Спад через два игровых тика отсчитывается от включения.
                m_observer_pulse[key_of(edge.pos)]={2,m_event_sequence++};
            }
            continue;
        }
        if(scheduled_event.kind==Scheduled_Kind::Button){
            const auto& release=releases[scheduled_event.index];
            // Выпускаем кнопку прямо в общей очереди, а не отдельным
            // заключительным проходом: промежуточное состояние влияет на
            // следующий компаратор, если они срабатывают в одном тике.
            write_block(world,release.pos,release.target,release.meta);
            if(near_wire(release.pos,2)){
                solve_wires();wires_dirty=false;
            }
            continue;
        }
        const auto& d=due[scheduled_event.index];
        const auto p=pos_of(d.key);const auto t=sim.type(p);const auto meta=sim.meta(p);
        bool changed=false;
        if(d.meter){
            if(t!=Block_Types::Copper_Meter)continue;
            const auto next=meter_next(p);
            if(next!=meta){write_block(world,p,t,next);changed=true;}
        }else{
            const auto intent=diode_intent(p,t,meta);
            if(!intent||intent->locked)continue;
            // A scheduled rising edge is retained for minimum pulse width;
            // a falling edge must still be justified when it executes.
            if(t==Block_Types::Repeater&&d.event.target==Block_Types::Repeater_On){
                write_block(world,p,Block_Types::Repeater_On,meta);changed=true;
                if(intent->desired==t)schedule(p,Block_Types::Repeater_On,Block_Types::Repeater,intent->delay);
            }else if(intent->desired!=t&&intent->desired==d.event.target){
                if(t==Block_Types::Signal_Clamp && intent->desired==Block_Types::Signal_Clamp_Off){
                    auto& history=m_torch_off_history[d.key];
                    history.push_back(m_logic_tick);
                    // На восьмом выключении за 60 тиков факел перестаёт мигать:
                    // повторная попытка включения допускается не ранее чем через 160 тиков.
                    if(history.size()>=8)
                        m_torch_burn_until[d.key]=m_logic_tick+160;
                }
                write_block(world,p,intent->desired,meta);changed=true;
            }
        }
        if(changed&&near_wire(p,2))wires_dirty=true;
    }
    if(wires_dirty)solve_wires();
    bool output_changed=m_changed.size()!=before_scheduled_outputs;
    // Наблюдатель обнаруживает изменение после исполнения текущих тиков.
    // Запланированный здесь фронт не исполняется до следующего игрового тика;
    // пока импульс ожидает или активен, дубли не добавляются.
    for(const auto& k:m_nodes){
        const auto p=pos_of(k);if(sim.type(p)!=Block_Types::Observer)continue;
        const auto m=sim.meta(p);const auto look=p+Copper_Automation::direction(m);
        if(!world.loaded(look.x,look.y,look.z))continue;
        const auto watched=sim.type(look);
        const uint32_t observed=(static_cast<uint32_t>(watched)<<8u)|sim.meta(look)|
            (is_wire(watched)?static_cast<uint32_t>(sim.wire_level(look))<<24u:0u);
        const Observer_Snapshot next{key_of(look),observed};
        auto [it,inserted]=m_observed_state.try_emplace(k,next);
        const bool notified=m_observer_wakes.erase(k)!=0;
        const bool modified=!inserted&&it->second.watched==next.watched&&
            (it->second.value!=observed||notified);
        it->second=next;
        if((m&Block_Meta::active_bit) && !m_observer_pulse.count(k)){
            // Восстановление мира с включённым наблюдателем, но без его
            // таймера: выход не должен навсегда застрять на мощности 15.
            m_observer_pulse.emplace(k,Observer_Pulse{1,m_event_sequence++});
        }else if((modified || m_just_landed_observers.count(k)) &&
                  !(m&Block_Meta::active_bit) && !m_observer_pulse.count(k)){
            m_observer_pulse.emplace(k,Observer_Pulse{2,m_event_sequence++});
        }
    }
    // Sample actual immediate neighbor state, not the virtual QC cell's power.
    // A QC-only transition does not wake an already registered mechanism until
    // an adjacent update is observed. Direct input transitions still wake it.
    // Explicit adjacent edit notifications also wake a mechanism even if its
    // sampled state is unchanged. Ordering and intra-tick signal propagation
    // still require a full event scheduler.
    auto mechanism_snapshot = [&](glm::ivec3 p, Block_Types t, uint8_t meta, glm::ivec3 excluded) {
        Mechanism_Snapshot snap;
        snap.type=t;snap.facing=meta&7u;snap.direct=sim.full_power(p,excluded);
        for(size_t i=0;i<6;++i){
            const auto n=p+kDirs[i];
            if(!world.loaded(n.x,n.y,n.z))continue;
            const auto nt=sim.type(n);
            snap.neighbors[i]=(uint64_t(1)<<63)|(uint64_t(nt)<<16)|
                (uint64_t(sim.meta(n))<<8)|uint64_t(sim.wire_level(n));
        }
        return snap;
    };
    auto wake_mechanism = [&](glm::ivec3 p, const Mechanism_Snapshot& snap) {
        const auto k=key_of(p);
        auto [it,inserted]=m_mechanism_snapshots.try_emplace(k,snap);
        const bool notified=m_neighbor_wakes.erase(k)!=0;
        if(notified)m_neighbor_wake_order.erase(k);
        const bool changed=notified||inserted||!(it->second==snap);
        it->second=snap;
        return changed;
    };
    // Process explicitly woken mechanisms before those found only by polling.
    // Unlike std::set iteration this preserves the order in which neighbor
    // updates reached the devices. Idle ticks require no sorting/allocation.
    auto for_each_mechanism_in_wake_order=[&](auto&& fn){
        if(m_neighbor_wake_order.empty()){
            for(const auto& k:m_nodes)fn(k);
            return;
        }
        std::vector<std::pair<uint64_t,Copper_Logic_Key>> first;
        first.reserve(m_neighbor_wake_order.size());
        for(const auto& [k,sequence]:m_neighbor_wake_order)
            if(m_nodes.count(k)&&m_neighbor_wakes.count(k))first.emplace_back(sequence,k);
        std::sort(first.begin(),first.end());
        std::set<Copper_Logic_Key> prioritized;
        for(const auto& [sequence,k]:first){prioritized.insert(k);fn(k);}
        for(const auto& k:m_nodes)if(!prioritized.count(k))fn(k);
    };
    // Device edge detection occurs after scheduled output transitions.
    for_each_mechanism_in_wake_order([&](const auto& k){
        const auto p=pos_of(k);if(!world.loaded(p.x,p.y,p.z))return;
        const auto t=sim.type(p);const auto meta=sim.meta(p);
        if(!Copper_Automation::actuator(t)){m_actuators.erase(k);return;}
        auto pending=m_actuators.find(k);
        const bool waiting=pending!=m_actuators.end();
        if(waiting){
            if(pending->second.type!=t)m_actuators.erase(pending);
            else if(--pending->second.remaining<=0){if(world.fire_actuator)world.fire_actuator(p,t,meta);m_actuators.erase(pending);}
        }
        const auto snap=mechanism_snapshot(p,t,meta,{0,0,0});
        if(!wake_mechanism(p,snap))return;
        const bool powered=sim.mechanism_power(p,snap.direct);
        const bool latched=(meta&Copper_Automation::latched)!=0;
        if(powered&&!latched){
            m_actuators.try_emplace(k,Actuator_Pending{t,Copper_Automation::delay});
            write_block(world,p,t,static_cast<uint8_t>(meta|Copper_Automation::latched));
        }else if(!powered&&latched)write_block(world,p,t,static_cast<uint8_t>(meta&~Copper_Automation::latched));
    });
    if(world.update_hoppers)world.update_hoppers([&](glm::ivec3 p){return sim.full_power(p)>0;});

    // Include consumers next to a conductive block, not just next to a wire.
    std::set<Copper_Logic_Key> tnt_candidates;
    std::set<Copper_Logic_Key> door_candidates=m_powered_doors;
    auto consumer=[&](glm::ivec3 p){
        const auto t=sim.type(p);
        if(t==Block_Types::Dynamite)tnt_candidates.insert(key_of(p));
        if(get_block_props(t).shape==Block_Shape::Door)door_candidates.insert({p.x,p.y-((sim.meta(p)&8u)?1:0),p.z});
    };
    for (const Copper_Logic_Key& k : m_nodes) {
        const glm::ivec3 p = pos_of(k);
        if (!world.loaded(p.x, p.y, p.z)) continue;
        for (const glm::ivec3& d : kDirs) {
            const glm::ivec3 c = p + d;
            consumer(c);
            if(conductor(sim.type(c))&&sim.block_power(c,false)>0)
                for(const auto& v:kDirs)consumer(c+v);
        }
    }
    for(const auto& k:tnt_candidates)if(sim.full_power(pos_of(k))>0)m_triggered.push_back(pos_of(k));

    bool piston_topology_changed=false;
    // В Java поршни используют block events, а не scheduled ticks диодов.
    // Порядок постановки совпадает с порядком полученных NC. Очередь
    // создаётся на текущий игровой тик и не сериализуется.
    std::vector<Copper_Logic_Key> piston_block_events;
    // Ожидающие события проверяются в FIFO-порядке. После исполнения
    // текущего события очередь может пополниться новыми NC от движения.
    // Множество содержит только ещё не исполненные заявки, поэтому поршень,
    // уже проверенный без результата, может получить новый event в этом тике.
    std::set<Copper_Logic_Key> piston_queued;
    const auto queue_piston=[&](const Copper_Logic_Key& k){
        if(piston_queued.insert(k).second)piston_block_events.push_back(k);
    };
    // 7. Mechanisms and powered doors consume the signal calculated this step.
    // No new scheduling pipeline: changes are performed using the existing World_Access.
    for_each_mechanism_in_wake_order([&](const Copper_Logic_Key& k) {
        const glm::ivec3 p = pos_of(k);
        if (!world.loaded(p.x, p.y, p.z)) return;
        const Block_Types t=world.type(p.x,p.y,p.z);
        const uint8_t m=world.meta(p.x,p.y,p.z);
        if (m_relocated.count(k) || m_piston_moving_destinations.count(k)) return;
        if (t==Block_Types::Piston || t==Block_Types::Sticky_Piston) {
            // Поршень ставит событие в очередь блоковых событий.
            // В этой фазе не меняем мир, чтобы остальные устройства
            // закончили текущие обновления до начала движения поршней.
            queue_piston(k);
        } else if (t==Block_Types::Copper_Lamp || t==Block_Types::Copper_Lamp_On) {
            const Block_Types target=sim.full_power(p)>0 ? Block_Types::Copper_Lamp_On : Block_Types::Copper_Lamp;
            if (t!=target) write_block(world,p,target,m);
        }
    });
    // Отдельная FIFO-фаза поршней. Каждый поршень перечитывает состояние
    // непосредственно перед исполнением: предыдущий блоковый event мог
    // занять клетки или изменить питание и тем самым отменить действие.
    // Новые NC, появившиеся после начала Block Events, добавляются в
    // конец активной очереди, а не откладываются до следующего тика.
    // Индекс нужен вместо итератора: расширение vector его инвалидирует.
    size_t next_piston_delivery=m_neighbor_deliveries.size();
    for(size_t piston_index=0;piston_index<piston_block_events.size();++piston_index){
        const Copper_Logic_Key k=piston_block_events[piston_index];
        piston_queued.erase(k);
        const size_t changed_before_piston=m_changed.size();
        const auto p=pos_of(k);
        if(!world.loaded(p.x,p.y,p.z)||m_relocated.count(k))continue;
        const auto t=world.type(p.x,p.y,p.z);
        if(t!=Block_Types::Piston&&t!=Block_Types::Sticky_Piston)continue;
        const auto m=world.meta(p.x,p.y,p.z);
            // Keep the last snapshot and pending neighbor wake intact while
            // the base or its position belongs to an active move.
            if(m_piston_reserved.count(k))continue;
            const bool active=(m&Block_Meta::active_bit)!=0u;
            const auto dir=Copper_Automation::direction(m);
            const auto snap=mechanism_snapshot(p,t,m,dir);
            const bool wake=wake_mechanism(p,snap);
            const glm::ivec3 front=p+dir;
            if(active && world.loaded(front.x,front.y,front.z) &&
               (world.type(front.x,front.y,front.z)!=Block_Types::Piston_Head ||
                (world.meta(front.x,front.y,front.z)&7u)!=(m&7u))) {
                // Recover a base whose own head was removed, even when unpowered.
                write_block(world,p,t,static_cast<uint8_t>(m&~Block_Meta::active_bit));
                m_retry_pistons.erase(k);m_short_retractions.erase(k);
            } else if(wake||m_retry_pistons.count(k)) {
                const bool powered=sim.mechanism_power(p,snap.direct);
                if(powered||!active||t!=Block_Types::Sticky_Piston)m_short_retractions.erase(k);
                if(active!=powered){
                    // With the current tick-sampled motion model, falling
                    // at age 1 or 2 is processed when the reservation ends.
                    // Leave the pushed load in place, but still retract the head.
                    // A QC-only change cannot bypass wake_mechanism().
                    if(active&&!powered&&t==Block_Types::Sticky_Piston&&finishing_loaded_extensions.count(k))
                        m_short_retractions.insert(k);
                    const bool drop_load=active&&!powered&&t==Block_Types::Sticky_Piston&&m_short_retractions.count(k);
                    bool busy=false;
                    if(piston_set(world,p,t,m,powered,busy,drop_load)){
                        piston_topology_changed=true;
                        m_retry_pistons.erase(k);m_short_retractions.erase(k);
                        // Do not wake ourselves on our own head placement/removal.
                        m_mechanism_snapshots[k]=mechanism_snapshot(p,t,sim.meta(p),dir);
                        m_neighbor_wakes.erase(k);m_neighbor_wake_order.erase(k);
                    }else if(busy||snap.direct>0||active)m_retry_pistons.insert(k);
                    else m_retry_pistons.erase(k);
                }else m_retry_pistons.erase(k);
            }
        // При движении длинной цепи источник может сместиться далеко от
        // основания. Проверяем все реально изменённые клетки, а не только
        // область поршня, и публикуем уровни проводов до следующего event.
        bool wire_affected=false;
        for(size_t changed_index=changed_before_piston;
            changed_index<m_changed.size()&&!wire_affected;++changed_index)
            wire_affected=near_wire(m_changed[changed_index],2);
        if(wire_affected)solve_wires();
        // Доставки из этой фазы нельзя терять при последующем NC-проходе.
        for(size_t delivery_index=next_piston_delivery;
            delivery_index<m_neighbor_deliveries.size();++delivery_index){
            const auto& target=m_neighbor_deliveries[delivery_index].target;
            if(!m_nodes.count(target)||m_relocated.count(target)||m_piston_reserved.count(target))continue;
            const auto recipient=pos_of(target);
            if(!world.loaded(recipient.x,recipient.y,recipient.z))continue;
            const auto kind=world.type(recipient.x,recipient.y,recipient.z);
            if(kind==Block_Types::Piston||kind==Block_Types::Sticky_Piston)
                queue_piston(target);
        }
        next_piston_delivery=m_neighbor_deliveries.size();
    }
    for (const Copper_Logic_Key& key : door_candidates) {
        const glm::ivec3 bottom=pos_of(key);
        const glm::ivec3 upper=bottom+glm::ivec3(0,1,0);
        if (!world.loaded(bottom.x,bottom.y,bottom.z) || !world.loaded(upper.x,upper.y,upper.z)) continue;
        const Block_Types t=world.type(bottom.x,bottom.y,bottom.z);
        if (get_block_props(t).shape!=Block_Shape::Door || world.type(upper.x,upper.y,upper.z)!=t) {
            m_powered_doors.erase(key);
            continue;
        }
        const uint8_t lower_meta=world.meta(bottom.x,bottom.y,bottom.z);
        const uint8_t upper_meta=world.meta(upper.x,upper.y,upper.z);
        if ((lower_meta&8u)!=0u || (upper_meta&8u)==0u) continue;
        const bool powered=sim.full_power(bottom)>0 || sim.full_power(upper)>0;
        const bool was_powered=m_powered_doors.count(key)!=0u;
        if (powered) m_powered_doors.insert(key);
        else m_powered_doors.erase(key);
        // Leave manually opened unpowered doors unchanged. Power drop closes powered doors.
        if (!powered && !was_powered) continue;
        const uint8_t open_bit=powered ? 4u : 0u;
        if ((lower_meta&4u)!=open_bit)
            write_block(world,bottom,t,static_cast<uint8_t>((lower_meta&~4u)|open_bit));
        if ((upper_meta&4u)!=open_bit)
            write_block(world,upper,t,static_cast<uint8_t>((upper_meta&~4u)|open_bit));
    }
    for(const auto& p:m_retrack)track(p);
    // Only actual piston movement can change wire topology here. Lamps and
    // doors are consumers, so do not re-solve the entire network for them.
    if(piston_topology_changed){solve_wires();output_changed=true;}
    // Выходы, изменённые в ходе этого тика, уже создали упорядоченные NC.
    // Назначаем следующие тики по порядку их доставки, а не по X/Y/Z:
    // иначе второй уровень каскада меняет очередность конфликтующих устройств.
    std::set<Copper_Logic_Key> scheduled_late;
    for(size_t i=deliveries_before_outputs;i<m_neighbor_deliveries.size();++i){
        const auto& delivery=m_neighbor_deliveries[i];
        const auto& k=delivery.target;
        if(!m_diode_nodes.count(k)||m_relocated.count(k)||!m_neighbor_wakes.count(k))continue;
        const auto p=pos_of(k);
        if(!world.loaded(p.x,p.y,p.z))continue;
        if(!m_pending.count(k)&&!m_meter_pending.count(k)){
            if(!schedule_captured_front(delivery))schedule_if_needed(p);
        }
        scheduled_late.insert(k);
        // Доставка диоду уже состоялась в текущем тике. Для выгруженных
        // механизмов журнал и индекс пробуждения остаются нетронутыми.
        m_neighbor_wakes.erase(k);
        m_neighbor_wake_order.erase(k);
    }
    if(output_changed)for(const auto& k:diodes){
        // Запасной проход нужен для изменения питания без прямого NC
        // (например, при решении сети проводов). Назначенные тики не трогаем.
        if(scheduled_late.count(k)||m_relocated.count(k)||m_pending.count(k)||m_meter_pending.count(k))continue;
        schedule_if_needed(pos_of(k));
    }
    // Transfer ownership of the solved map, not a per-frame copy. Display
    // reflects the most recent solve, not an independent propagation pass.
    m_wire_power=std::move(sim.wire_power);
    // Удаляем именно доставленные события. Созданные во время выполнения
    // следующей стадии и оставшиеся для выгруженных чанков сохраняются.
    std::erase_if(m_neighbor_deliveries,[this](const Neighbor_Delivery& e){
        // Приёмник мог обработать NC, а затем получить новый NC до конца тика.
        // Индекс W в таком случае содержит порядковый номер уже новой доставки.
        // Удаляем старые события отдельно: иначе сохранение смешает два периода
        // ожидания и перестанет проходить проверку первого номера доставки.
        const auto first=m_neighbor_wake_order.find(e.target);
        return first==m_neighbor_wake_order.end() || e.sequence<first->second;
    });
}

// --- Запись и доступ к миру -------------------------------------------------------------------

void Logic_Manager::write_block(const World_Access& world, glm::ivec3 pos, Block_Types type, uint8_t meta) {
    const bool changed=world.type(pos.x,pos.y,pos.z)!=type||world.meta(pos.x,pos.y,pos.z)!=meta;
    // Двойное NC при синхронном callback Chunk_Manager недопустимо.
    const bool previous=m_internal_world_write;
    m_internal_world_write=true;
    try { world.write(pos.x, pos.y, pos.z, type, meta); }
    catch(...) { m_internal_world_write=previous; throw; }
    m_internal_world_write=previous;
    if(changed)notify_block_changed(pos,type,meta);
    m_changed.push_back(pos);
}

std::vector<glm::ivec3> Logic_Manager::take_changed() {
    std::vector<glm::ivec3> out;
    out.swap(m_changed);
    return out;
}

std::vector<glm::ivec3> Logic_Manager::take_triggered() {
    std::vector<glm::ivec3> out;
    out.swap(m_triggered);
    return out;
}

Logic_Manager::World_Access make_chunk_world(Chunk_Manager& chunks) {
    return Logic_Manager::World_Access{
        [&chunks](int x, int y, int z) { return chunks.get_block_world(x, y, z); },
        [&chunks](int x, int y, int z) { return chunks.get_block_meta_world(x, y, z); },
        [&chunks](int x, int y, int z, Block_Types t, uint8_t m) { chunks.set_block_world(x, y, z, t, m); },
        [&chunks](int x, int y, int z) {
            const auto c=chunks.get_chunk_coords_for_world(x,y,z);
            return y>=Config::world_min_y&&y<=Config::world_max_y&&chunks.is_chunk_loaded(c.x,c.y,c.z);
        },[&chunks](glm::ivec3 p){chunks.ensure_hopper(p);},
        [&chunks](glm::ivec3 p)->std::optional<int>{
            const auto c=chunks.get_chunk_coords_for_world(p.x,p.y,p.z);
            if(!chunks.is_chunk_loaded(c.x,c.y,c.z))return std::nullopt;
            auto* e=chunks.get_block_entity(p.x,p.y,p.z);
            if(!e||block_entity_type_for(chunks.get_block_world(p.x,p.y,p.z))!=e->type)return std::nullopt;
            if(e->type!=Block_Entity_Type::Chest&&e->type!=Block_Entity_Type::Hopper&&e->type!=Block_Entity_Type::Furnace&&e->type!=Block_Entity_Type::Copper_Dispenser&&e->type!=Block_Entity_Type::Copper_Dropper)return std::nullopt;
            const Block_Entity* pair=nullptr;
            if(e->type==Block_Entity_Type::Chest&&e->has_pair()){
                const auto q=p+glm::ivec3(e->paired_dx,0,e->paired_dz);const auto qc=chunks.get_chunk_coords_for_world(q.x,q.y,q.z);
                if(chunks.is_chunk_loaded(qc.x,qc.y,qc.z)){auto* a=chunks.get_block_entity(q.x,q.y,q.z);if(a&&a->type==e->type&&a->paired_dx==-e->paired_dx&&a->paired_dz==-e->paired_dz&&chunks.get_block_world(q.x,q.y,q.z)==Block_Types::Chest)pair=a;}
                else return std::nullopt;
            }
            return Copper_Meter::fullness(*e,pair);
        },[&chunks](const std::function<bool(glm::ivec3)>& powered){chunks.update_hoppers(powered);}};
}
