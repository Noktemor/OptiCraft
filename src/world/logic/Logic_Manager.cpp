#include "world/blocks/Glazed_Tiles.h"
#include "world/blocks/Cake_Rules.h"
#include "world/crafting/Cocoa_Pods.h"
#include "world/transport/Detector_Rail.h"
#include "utils/configs/Config_World.h"
#include "utils/profiling/Profiler.h"
#include "world/logic/Logic_Manager.h"
#include "world/crafting/Farming_Rules.h"
#include "world/logic/Cauldron_Logic.h"
#include "world/logic/Copper_Button.h"
#include "world/logic/Lectern.h"
#include "world/logic/Book_Shelf.h"
#include "world/logic/Copper_Gates.h"
#include "world/logic/Copper_Tripwire.h"
#include "world/blocks/Record_Player.h"
#include "world/logic/Copper_Resonator.h"
#include "world/logic/Memory_Lantern.h"
#include "world/logic/Signal_Target.h"
#include "world/logic/Echo_Sensor.h"
#include "world/logic/Copper_Assembler.h"
#ifndef OPTICRAFT_LOGIC_CORE_ONLY
#include "world/chunks/Chunk_Manager.h"
#endif
#include "world/blocks/Block_Entity.h"
#include "world/logic/Copper_Meter.h"
#include "world/logic/Copper_Automation.h"
#include "world/logic/Copper_Wire_Topology.h"
#include <bitset>
#include <memory>
#include <new>
#include <algorithm>
#include <limits>
#include <queue>
#include <sstream>
#include <string>
#include <utility>

static_assert(Config::chunk_size==Copper_Resident_Node_Index::k_chunk_edge);
static_assert(Config::chunk_height==Copper_Resident_Node_Index::k_chunk_edge);

namespace {

// +X, -X, +Y, -Y, +Z, -Z — как грани в Block_Face.
const glm::ivec3 kDirs[6] = {
    {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}
};

// Очерёдность соседей Java, не индексы граней и не порядок позиций в карте.
constexpr glm::ivec3 k_neighbor_change_order[6]={
    {-1,0,0},{1,0,0},{0,-1,0},{0,1,0},{0,0,-1},{0,0,1}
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
constexpr uint8_t kRepeaterLocked = 0x40u; // only on repeaters, never part of the output direction
constexpr int k_lamp_delay_ticks = 4;
constexpr bool copper_repeater(Block_Types t){
    return t==Block_Types::Repeater||t==Block_Types::Repeater_On;
}
constexpr bool copper_lamp(Block_Types t){
    return t==Block_Types::Copper_Lamp||t==Block_Types::Copper_Lamp_On;
}
constexpr bool sound_receiver(Block_Types t){
    return t==Block_Types::Copper_Resonator||t==Block_Types::Bell;
}
constexpr Block_Types direct_receiver_family(Block_Types t){
    if(copper_lamp(t))return Block_Types::Copper_Lamp;
    if(Memory_Lantern::is(t))return Block_Types::Memory_Lantern;
    if(sound_receiver(t)||t==Block_Types::Copper_Dropper||t==Block_Types::Copper_Dispenser||
       t==Block_Types::Copper_Assembler)return t;
    return Block_Types::Air;
}
constexpr uint8_t k_detector_recheck_ticks=20;

// Деревянные кнопки держат сигнал 30 тиков; каменные — 20.
// Основано на поведении Java Edition. Остальные материалы с формой Button
// считаются деревянными, кроме отдельной кнопки из булыжника (id 408).
int button_duration(Block_Types type) {
    return Copper_Button::wooden(type)?Logic_Manager::k_wood_button_ticks:Logic_Manager::k_button_ticks;
}

// The cell is a source even without a tracked active node or timer.
bool active_source(Block_Types t) {
    return t==Block_Types::Copper_Cell||t==Block_Types::Record_Player||t==Block_Types::Signal_Chest||Logic_Manager::is_node(t);
}

// Сигнал, который узел n выдаёт в соседнюю клетку c.
int emit(Block_Types type, uint8_t meta, glm::ivec3 n, glm::ivec3 c) {
    if(Pressure_Plate::is(type))return Pressure_Plate::stored(meta);
    switch (type) {
        case Block_Types::Copper_Cell: case Block_Types::Detector_Rail_On: return 15;
        case Block_Types::Lightning_Rod:return (meta&Block_Meta::active_bit)?15:0;
        case Block_Types::Lectern:return (meta&Lectern::pulse)?15:0;
        case Block_Types::Record_Player:return (meta&Record_Player::playing_bit)?15:0;
        case Block_Types::Signal_Chest:return (meta&Block_Meta::active_bit)?std::max(1,int(meta>>4u)):0;
        case Block_Types::Echo_Sensor:return Echo_Sensor::output(meta);
        case Block_Types::Tuned_Echo:
            return c==n+facing_offset(meta)?0:Echo_Sensor::tuned_output(meta);
        case Block_Types::Tension_Hook:return (meta&Copper_Tripwire::powered_bit)?15:0;
        case Block_Types::Copper_Daylight: case Block_Types::Signal_Target: return meta&15u;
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
    // Optical transparency is independent of electrical conduction.
    if(t==Block_Types::Slime_Block)return true;
    const auto& p=get_block_props(t);
    return t!=Block_Types::Signal_Chest && !Memory_Lantern::is(t) && !Echo_Sensor::sensor(t) && Logic_Manager::is_support(t) && p.is_opaque && p.shape==Block_Shape::None;
}
int strong_emit(Block_Types t,uint8_t m,glm::ivec3 n,glm::ivec3 c) {
    const int value=emit(t,m,n,c);
    if (!value) return 0;
    if (t==Block_Types::Copper_Cell)return 0; // Java 26.4: source output is direct, not strong relay.
    // Both echo devices strongly power only the supporting block, while
    // retaining their directional weak emissions and analog output.
    if(t==Block_Types::Lectern||t==Block_Types::Detector_Rail_On||t==Block_Types::Signal_Chest||Pressure_Plate::is(t)||Echo_Sensor::sensor(t))
        return c==n+glm::ivec3(0,-1,0)?value:0;
    if (t==Block_Types::Signal_Clamp) return c==n+glm::ivec3(0,1,0)?value:0;
    if(t==Block_Types::Tension_Hook)return c==n-Copper_Tripwire::direction(m)?value:0;
    if (t==Block_Types::Lightning_Rod || t==Block_Types::Lever_On || t==Block_Types::Button_Pressed ||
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
    const std::map<Copper_Logic_Key,int>* wire_read_only=nullptr;
    Logic_Manager::Signal_Chest_View signal_chests{};
    const glm::ivec3* ignored_signal_source=nullptr;
    Block_Types type(glm::ivec3 p) const {
        if(moving_destinations && !moving_destinations->empty() &&
           moving_destinations->count(key_of(p)))return Block_Types::Air;
        if(world.resident_type)return world.resident_type(p.x,p.y,p.z);
        return world.loaded(p.x,p.y,p.z)?world.type(p.x,p.y,p.z):Block_Types::Air;
    }
    uint8_t stored_meta(glm::ivec3 p) const {
        if(moving_destinations && !moving_destinations->empty() &&
           moving_destinations->count(key_of(p)))return 0;
        if(world.resident_meta)return world.resident_meta(p.x,p.y,p.z);
        return world.loaded(p.x,p.y,p.z)?world.meta(p.x,p.y,p.z):0;
    }
    uint8_t meta(glm::ivec3 p) const {
        const auto m=stored_meta(p);
        if(!signal_chests.cells.empty()&&(!ignored_signal_source||p!=*ignored_signal_source)){
            for(const auto& at:signal_chests.cells)
                if(at==p&&type(p)==Block_Types::Signal_Chest)
                    return static_cast<uint8_t>((m&7u)|Block_Meta::active_bit|(signal_chests.strength<<4u));
        }
        return m;
    }
    int wire_level(glm::ivec3 p) const {
        const auto& levels=wire_read_only?*wire_read_only:wire_power;
        auto it=levels.find(key_of(p));return it==levels.end()?0:it->second;
    }
    bool floor_connection(glm::ivec3 n,glm::ivec3 v) const {
        const auto q=n+v;const auto t=type(q);const auto qm=meta(q);
        const auto read=[&](glm::ivec3 p){return type(p);};
        bool connected=Logic_Manager::is_wire(t)&&wire_linked(n,0,q,qm,read);
        // Single step above or below; wall/floor rules remain intact.
        for(int dy:{1,-1}){
            const auto candidate=q+glm::ivec3(0,dy,0);
            if(Logic_Manager::is_wire(type(candidate))&&wire_linked(n,0,candidate,meta(candidate),read))
                connected=true;
        }
        if(t==Block_Types::Repeater||t==Block_Types::Repeater_On||t==Block_Types::Copper_Meter){
            const auto out=facing_offset(qm);return v==out||v==-out;
        }
        if(t==Block_Types::Observer)return v==Copper_Automation::direction(qm);
        return connected||Copper_Wire_Topology::floor_source(t);
    }
    // Isolated floor wire can be a powered dot or a powered cross. A dot
    // still powers its support; only output across horizontal sides differs.
    bool wire_points(glm::ivec3 n,glm::ivec3 c) const {
        const auto raw=meta(n);const auto m=raw&7u;const auto d=c-n;
        if(c==Logic_Manager::support_of(n,Block_Types::Copper_Wire,m))return true;
        if(m!=0u)return (m<=2u?d.x==0:d.z==0)||
            (Logic_Manager::is_wire(type(c))&&wire_linked(n,m,c,meta(c),[&](glm::ivec3 q){return type(q);}));
        if(d.y!=0)return false;
        bool x=false,z=false,point=false;
        for(const auto& v:kDirs)if(!v.y&&floor_connection(n,v)){
            x|=v.x!=0;z|=v.z!=0;point|=d==v;
        }
        if(!x&&!z)return (raw&Copper_Wire_Topology::dot_bit)==0u;
        return x&&z?point:(d.x!=0&&x)||(d.z!=0&&z);
    }
    int block_power(glm::ivec3 s,bool strong_only) const {
        int best=0;
        for(const auto& d:kDirs){
            const auto n=s+d;const auto t=type(n);
            if(Logic_Manager::is_wire(t)){
                if(!strong_only&&wire_points(n,s))best=std::max(best,wire_level(n));
            }else if(active_source(t))best=std::max(best,strong_emit(t,meta(n),n,s));
            if(best==15)break;
        }
        return best;
    }
    int source_power(glm::ivec3 s) const {return block_power(s,true);}
    int wire_seed(glm::ivec3 p) const {
        int seed=0;
        for(const auto& d:kDirs){
            const auto n=p+d;
            const auto t=type(n);
            if(t==Block_Types::Air||Logic_Manager::is_wire(t))continue;
            if(active_source(t)){
                seed=std::max(seed,emit(t,meta(n),n,p));
                if(seed==15)return seed;
            }
            if(conductor(t)){
                seed=std::max(seed,source_power(n));
                if(seed==15)return seed;
            }
        }
        return seed;
    }
    int neighbor_power(glm::ivec3 n,glm::ivec3 c) const {
        const auto t=type(n);
        if(Logic_Manager::is_wire(t))return wire_points(n,c)?wire_level(n):0;
        int signal=active_source(t)?emit(t,meta(n),n,c):0;
        // Пассивный полный блок отдаёт полученный сигнал механизмам, но
        // не передаёт его другому пассивному полному блоку. В противном
        // случае провод на соседней опоре через два каменных блока питает
        // опору своего факела, создавая ложное самопитание и мигание.
        // При этом настоящий вход факела (провод непосредственно на его
        // опоре) и сильное питание провода через source_power() сохраняются.
        if(signal<15&&conductor(t)) {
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
// Placement, sampling and the end of a pulse must agree on exactly
// which properties are visible (including hopper lock and wire power).
uint32_t observer_input(const Sim& sim,glm::ivec3 look){
    const auto watched=sim.type(look);
    uint8_t meta=sim.stored_meta(look);
    if(watched==Block_Types::Hopper)
        meta=uint8_t((meta&~Block_Meta::active_bit)|(sim.full_power(look)>0?Block_Meta::active_bit:0u));
    return (uint32_t(watched)<<8u)|meta|
        (Logic_Manager::is_wire(watched)?uint32_t(sim.wire_level(look))<<24u:0u);
}
template<class Echo_Event>
uint8_t meter_next_meta(const Sim& sim,glm::ivec3 p,Echo_Event&& echo_event){
    const auto& world=sim.world;
    const auto meta=sim.meta(p);const auto out=facing_offset(meta);
    const auto rear=p-out;const glm::ivec3 side{-out.z,0,out.x};
    // Соседний контейнер (включая пустой) важнее электрического входа.
    // Сквозь один полный блок читаем дальний, если задний вход не равен 15.
    // Незагруженные и движущиеся клетки Sim возвращает как воздух.
    const auto read_container=[&](glm::ivec3 q,Block_Types type)->std::optional<int>{
        if(type==Block_Types::Scribe_Shelf)return Book_Shelf::signal(sim.meta(q));
        if(type==Block_Types::Lectern)return Lectern::signal(sim.meta(q));
        if(type==Block_Types::Cake)return 2*std::max(0,int(Cake_Rules::slices)-int(sim.meta(q)));
        if(type==Block_Types::End_Portal_Frame_Filled)return 15;
        if(type==Block_Types::End_Portal_Frame)return 0;
        if(Memory_Lantern::is(type))return Memory_Lantern::analog(type);
        if(type==Block_Types::Composter)return Farming_Rules::composter_level(sim.meta(q));
        if(type==Cauldron_Logic::block)return Cauldron_Logic::analog(sim.meta(q));
        if(Echo_Sensor::sensor(type)){
            const auto m=sim.meta(q);
            const bool playing=type==Block_Types::Echo_Sensor?Echo_Sensor::active_state(m):bool(m&Echo_Sensor::tuned_active);
            return playing?echo_event(key_of(q),m):0;
        }
        if(Detector_Rail::detector(type))
            return Detector_Rail::cargo(type,sim.meta(q));
        return world.container_signal&&type!=Block_Types::Air
            ? world.container_signal(q) : std::nullopt;
    };
    const auto rear_type=sim.type(rear);
    int input=0;
    if(const auto direct=read_container(rear,rear_type)){
        input=std::clamp(*direct,0,15);
    }else{
        input=sim.repeater_input(rear,p);
        if(input<15&&conductor(rear_type)){
            const auto far=rear-out;
            const auto far_type=sim.type(far);
            if(const auto through=read_container(far,far_type)){
                input=std::clamp(*through,0,15);
            }else if(far_type==Block_Types::Air&&world.item_frame_signal&&
                     world.loaded(far.x,far.y,far.z)&&
                     (!sim.moving_destinations||!sim.moving_destinations->count(key_of(far)))){
                if(const auto frame=world.item_frame_signal(rear,-out))
                    input=std::clamp(*frame,0,8);
            }
        }
    }
    const auto side_input=[&](glm::ivec3 q){const auto t=sim.type(q);
        if(t==Block_Types::Copper_Cell)return 15;
        return Logic_Manager::is_wire(t)?sim.wire_level(q):
        (t==Block_Types::Repeater_On||t==Block_Types::Copper_Meter||t==Block_Types::Observer)?emit(t,sim.meta(q),q,p):0;};
    const int flank=std::max(side_input(p+side),side_input(p-side));
    return static_cast<uint8_t>((meta&15u)|(Copper_Meter::compare(input,flank,(meta&Copper_Meter::subtract_bit)!=0)<<4u));
}
bool repeater_locked_at(const Sim& sim,glm::ivec3 p,glm::ivec3 out) {
    const glm::ivec3 side{-out.z,0,out.x};
    for(const auto q:{p+side,p-side}){
        const auto t=sim.type(q);
        if((t==Block_Types::Repeater_On||t==Block_Types::Copper_Meter)&&emit(t,sim.meta(q),q,p)>0)
            return true;
    }
    return false;
}


bool capture_wire_source(Block_Types t,uint8_t meta){
    if(t==Block_Types::Signal_Target||t==Block_Types::Copper_Daylight)return (meta&15u)!=0;
    if(t==Block_Types::Record_Player)return (meta&Record_Player::playing_bit)!=0;
    return t==Block_Types::Copper_Cell||t==Block_Types::Lever_On||t==Block_Types::Button_Pressed||
        ((meta&Block_Meta::active_bit)!=0&&(t==Block_Types::Signal_Chest||get_block_props(t).shape==Block_Shape::Button));
}

// Одна геометрия связей для основного расчёта и короткого фронта.
template<bool Ordered,bool Reverse=false,class Visitor>
void visit_wire_neighbors(const Sim& sim,glm::ivec3 p,uint8_t meta,const Visitor& visit){
    if constexpr(Ordered)for(const auto& d:k_neighbor_change_order)visit(p+d);
    else for(const auto& d:kDirs)visit(p+d);
    if((meta&7u)!=0u)return;
    const glm::ivec3 up(0,1,0);
    const bool open_above=!Copper_Wire_Topology::full_conductor(sim.type(p+up));
    const bool floor_support=Reverse?Copper_Wire_Topology::step_support(sim.type(p-up)):
        Copper_Wire_Topology::full_conductor(sim.type(p-up));
    if(open_above||floor_support)for(const auto& d:Copper_Wire_Topology::cardinal){
        const auto neighbor=sim.type(p+d);
        if(open_above&&(Reverse?Copper_Wire_Topology::full_conductor(neighbor):Copper_Wire_Topology::step_support(neighbor)))visit(p+d+up);
        if(floor_support&&!Copper_Wire_Topology::full_conductor(neighbor))visit(p+d-up);
    }
}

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
        case Block_Types::Memory_Lantern: case Block_Types::Memory_Lantern_On:
        case Block_Types::Copper_Dispenser: case Block_Types::Copper_Dropper: case Block_Types::Copper_Assembler: case Block_Types::Copper_Daylight:
        case Block_Types::Detector_Rail: case Block_Types::Detector_Rail_On:
        case Block_Types::Powered_Rail: case Block_Types::Powered_Rail_On:
        case Block_Types::Activator_Rail: case Block_Types::Activator_Rail_On:
        case Block_Types::Copper_Meter:
        case Block_Types::Lightning_Rod:
        case Block_Types::Lectern:
        case Block_Types::Bell:
        case Block_Types::Copper_Resonator: case Block_Types::Tension_Hook: case Block_Types::Signal_Target: case Block_Types::Echo_Sensor: case Block_Types::Tuned_Echo:
            return true;
        default: {
            const auto shape=get_block_props(type).shape;
            return shape==Block_Shape::Button||shape==Block_Shape::PressurePlate;
        }
    }
}

bool Logic_Manager::is_interactable(Block_Types t) {
    switch (t) {
        case Block_Types::Lever: case Block_Types::Lever_On:
        case Block_Types::Button: case Block_Types::Button_Pressed:
        case Block_Types::Repeater: case Block_Types::Repeater_On:
        case Block_Types::Copper_Daylight:
        case Block_Types::Copper_Meter:
        case Block_Types::Bell:
        case Block_Types::Copper_Resonator:
            return true;
        default: return get_block_props(t).shape == Block_Shape::Button;
    }
}

bool Logic_Manager::is_attached(Block_Types type) {
    switch (type) {
        case Block_Types::Lightning_Rod:
        case Block_Types::Tension_Hook:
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
        type == Block_Types::Observer || type==Block_Types::Signal_Target || Echo_Sensor::sensor(type) || Memory_Lantern::is(type)) return true;
    return !is_node(type) && get_block_props(type).is_solid;
}

Block_Types Logic_Manager::item_of(Block_Types type) {
    switch (type) {
        case Block_Types::Lever_On:         return Block_Types::Lever;
        case Block_Types::Button_Pressed:   return Block_Types::Button;
        case Block_Types::Signal_Clamp_Off: return Block_Types::Signal_Clamp;
        case Block_Types::Repeater_On:      return Block_Types::Repeater;
        case Block_Types::Detector_Rail_On: return Block_Types::Detector_Rail;
        case Block_Types::Powered_Rail_On: return Block_Types::Powered_Rail;
        case Block_Types::Activator_Rail_On: return Block_Types::Activator_Rail;
        case Block_Types::Memory_Lantern_On: return Block_Types::Memory_Lantern;
        default:                            return type;
    }
}

glm::ivec3 Logic_Manager::support_of(glm::ivec3 pos, Block_Types type, uint8_t meta) {
    if(type==Block_Types::Tension_Hook)return pos-Copper_Tripwire::direction(meta);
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
    if(type==Block_Types::Tension_Hook){
        const auto offset=place-clicked;
        if(offset.y||std::abs(offset.x)+std::abs(offset.z)!=1||
           !is_support(world.type(clicked.x,clicked.y,clicked.z)))return false;
        out_meta=static_cast<uint8_t>(offset.x?(offset.x>0?1:3):(offset.z>0?2:0));
        return true;
    }
    if(Copper_Automation::actuator(type)){out_meta=repeater_facing&7u;return true;}
    if(type==Block_Types::Copper_Daylight||type==Block_Types::Memory_Lantern||
       type==Block_Types::Echo_Sensor||type==Block_Types::Signal_Target||sound_receiver(type)){
        out_meta=0;return true;
    }
    if(type==Block_Types::Lectern){out_meta=repeater_facing&3u;return true;}
    if(type==Block_Types::Tuned_Echo){out_meta=(repeater_facing+2u)&Echo_Sensor::tuned_direction;return true;}
    if(Pressure_Plate::is(type)){
        if(clicked!=place+glm::ivec3(0,-1,0)||!is_support(world.type(clicked.x,clicked.y,clicked.z)))return false;
        out_meta=0u;return true;
    }
    if(Detector_Rail::detector(type)||Powered_Rail::inductive(type)){
        if(clicked!=place+glm::ivec3(0,-1,0)||!is_support(world.type(clicked.x,clicked.y,clicked.z)))return false;
        out_meta=repeater_facing&1u;return true;
    }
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
                out_meta = uint8_t(i|(type==Block_Types::Lightning_Rod?16u:0u));
                return true;
            }
        }
    }
    return false;
}

bool Logic_Manager::has_support_for(const World_Access& world, glm::ivec3 pos, Block_Types type, uint8_t meta) {
    // Only mounted components need a supporting neighbor. Full-cube mechanisms such
    // as pistons, observers and lamps must not break when the block below is removed.
    if (!Pressure_Plate::is(type) && !Detector_Rail::detector(type) && !Powered_Rail::inductive(type) &&
        !is_wire(type) && !is_attached(type) &&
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

// Индексы таймеров — только производные данные. В файл записываются исходные
// карты и их последовательности; формат OC_COPPER менять не требуется.
void Logic_Manager::set_button_pulse(const Copper_Logic_Key& key,int duration) {
    m_pulses[key]={duration,m_event_sequence++};
    m_button_pulse_index.insert(key);
}
void Logic_Manager::clear_button_pulse(const Copper_Logic_Key& key) {
    m_pulses.erase(key);
    m_button_pulse_index.erase(key);
}
void Logic_Manager::schedule_actuator_tick(const Copper_Logic_Key& key,Block_Types type){
    auto [it,inserted]=m_actuators.try_emplace(key,Actuator_Pending{type,Copper_Automation::delay,m_actuator_sequence});
    if(!inserted)return;
    try {m_actuator_tick_index.insert(key);++m_actuator_sequence;}
    catch(...) {m_actuators.erase(it);throw;}
}
void Logic_Manager::clear_actuator_tick(const Copper_Logic_Key& key){
    m_actuators.erase(key);
    m_actuator_tick_index.erase(key);
}

void Logic_Manager::set_observer_pulse(const Copper_Logic_Key& key,int duration) {
    m_observer_pulse[key]={duration,m_event_sequence++};
    m_observer_pulse_index.insert(key);
}
void Logic_Manager::clear_observer_pulse(const Copper_Logic_Key& key) {
    m_observer_pulse.erase(key);
    m_observer_pulse_index.erase(key);
}

// --- Действия игрока --------------------------------------------------------------------------

std::optional<glm::ivec3> Logic_Manager::redirect_lightning(const World_Access& world,
    glm::ivec3 impact,const std::function<bool(glm::ivec3)>& open_sky){
    // Only a storm strike performs this query. No per-frame block scan.
    std::optional<glm::ivec3> best;
    int distance=128*128+1;
    for(const auto& k:m_nodes){
        const auto p=pos_of(k);
        const auto dx=int64_t(p.x)-impact.x,dy=int64_t(p.y)-impact.y,dz=int64_t(p.z)-impact.z;
        if(std::abs(dx)>128||std::abs(dy)>128||std::abs(dz)>128)continue;
        const int d=int(dx*dx+dy*dy+dz*dz);
        if(d>=distance||!world.loaded(p.x,p.y,p.z)||world.type(p.x,p.y,p.z)!=Block_Types::Lightning_Rod||
           m_piston_moving_destinations.count(k)||!open_sky(p+glm::ivec3(0,1,0)))continue;
        best=p;distance=d;
    }
    if(best){
        const auto p=*best;
        const auto meta=world.meta(p.x,p.y,p.z);
        // Strike precedes the first decrement, keep eight powered samples.
        m_presence_recheck.insert_or_assign(key_of(p),9);
        if(!(meta&Block_Meta::active_bit))
            write_block(world,p,Block_Types::Lightning_Rod,uint8_t(meta|Block_Meta::active_bit));
    }
    return best;
}

bool Logic_Manager::hit_signal_target(const World_Access& world,glm::ivec3 p,uint8_t strength,bool arrow){
    if(strength<1||strength>15||!world.loaded(p.x,p.y,p.z)||
       world.type(p.x,p.y,p.z)!=Block_Types::Signal_Target)return false;
    const auto k=key_of(p);
    if(world.meta(p.x,p.y,p.z)&15u)return false;
    track(p);
    m_presence_recheck.insert_or_assign(k,arrow?Signal_Target::arrow_ticks:Signal_Target::other_ticks);
    write_block(world,p,Block_Types::Signal_Target,strength);
    return true;
}

void Logic_Manager::notify_impact_vibration(const World_Access& world,glm::vec3 origin){
    queue_echo_vibration(world,origin,Echo_Sensor::impact_frequency);
}

void Logic_Manager::notify_step_vibration(const World_Access& world,glm::vec3 feet){
    queue_echo_vibration(world,feet,Echo_Sensor::step_frequency);
}

void Logic_Manager::notify_landing_vibration(const World_Access& world,glm::vec3 feet){
    queue_echo_vibration(world,feet,Echo_Sensor::land_frequency);
}

void Logic_Manager::emit_resonator_note(const World_Access& world,glm::ivec3 p,uint8_t meta){
    if(world.play_resonator)world.play_resonator(p,Copper_Resonator::pitch(meta));
    if(has_echo_sensors())try{
        queue_echo_vibration(world,glm::vec3(p.x+.5f,p.y+.5f,p.z+.5f),Echo_Sensor::note_frequency);
    }catch(const std::bad_alloc&){}
}

void Logic_Manager::notify_blast_vibration(const World_Access& world,glm::ivec3 p){
    if(!has_echo_sensors())return;
    queue_echo_vibration(world,glm::vec3(p.x+.5f,p.y+.5f,p.z+.5f),Echo_Sensor::blast_frequency);
}

void Logic_Manager::notify_gate_vibration(const World_Access& world,glm::ivec3 p,bool opened){
    if(!has_echo_sensors())return;
    queue_echo_vibration(world,glm::vec3(p.x+.5f,p.y+.5f,p.z+.5f),
                         opened?Echo_Sensor::open_frequency:Echo_Sensor::close_frequency);
}

void Logic_Manager::notify_block_vibration(const World_Access& world,glm::ivec3 p,Block_Types material,bool placed){
    using namespace Echo_Sensor;
    if(wool(material))return;
    queue_echo_vibration(world,glm::vec3(p.x+.5f,p.y+.5f,p.z+.5f),placed?place_frequency:break_frequency);
}

uint8_t Logic_Manager::echo_event(const Copper_Logic_Key& key,uint8_t meta) const{
    const auto it=m_echo_extended_events.find(key);
    return it!=m_echo_extended_events.end()?it->second:
           (meta&Echo_Sensor::footstep_bit)?Echo_Sensor::step_frequency:Echo_Sensor::impact_frequency;
}

void Logic_Manager::queue_echo_vibration(const World_Access& world,glm::vec3 origin,uint8_t event,bool relay){
    if(!std::isfinite(origin.x)||!std::isfinite(origin.y)||!std::isfinite(origin.z)||
       std::abs(origin.x)>100000000.f||std::abs(origin.y)>100000000.f||std::abs(origin.z)>100000000.f)return;
    using namespace Echo_Sensor;
    if((event==step_frequency||event==land_frequency)&&!relay){
        const int x=int(std::floor(origin.x)),z=int(std::floor(origin.z));
        const int y=event==land_frequency?int(std::floor(origin.y+.001f))-1:int(std::floor(origin.y-.05f));
        if(!world.loaded(x,y,z)||dampens_contact(world.type(x,y,z)))return;
        // A 1/16-block carpet can be in the feet cell, especially when a
        // landing's floor sample is the full block beneath the carpet.
        const auto feet=int(std::floor(origin.y));
        if(feet!=y&&origin.y-feet<=.125f&&world.loaded(x,feet,z)&&
           carpet(world.type(x,feet,z)))return;
    }
    const auto low=Copper_Resident_Node_Index::chunk_of({
        int(std::floor(origin.x-tuned_radius)),int(std::floor(origin.y-tuned_radius)),int(std::floor(origin.z-tuned_radius))});
    const auto high=Copper_Resident_Node_Index::chunk_of({
        int(std::floor(origin.x+tuned_radius)),int(std::floor(origin.y+tuned_radius)),int(std::floor(origin.z+tuned_radius))});
    std::vector<Copper_Logic_Key> candidates;
    m_echo_index.gather([&](auto take){
        for(int x=low[0];x<=high[0];++x)for(int y=low[1];y<=high[1];++y)for(int z=low[2];z<=high[2];++z)
            take(Copper_Logic_Key{x,y,z});
    },[&](const auto& k){
        return world.loaded(k[0],k[1],k[2])&&sensor(world.type(k[0],k[1],k[2]));
    },candidates);
    const Sim powered{world,{},&m_piston_moving_destinations,&m_wire_power,active_signal_chests()};
    for(const auto& k:candidates){
        const auto p=pos_of(k);
        const auto type=world.type(p.x,p.y,p.z);
        const auto m=world.meta(p.x,p.y,p.z);
        const bool tuned=type==Block_Types::Tuned_Echo;
        const bool occupied=tuned?m_presence_recheck.count(k)!=0:(m&phase_mask)!=0;
        const auto before=m_fresh_echo.find(k);
        const bool competing=occupied && before!=m_fresh_echo.end() && before->second.type==type &&
            (tuned?!(m&tuned_active):(m&phase_mask)==pending);
        if(occupied&&!competing)continue;
        const float reach=tuned?tuned_radius:radius;
        const glm::vec3 center{p.x+.5f,p.y+.5f,p.z+.5f};
        const glm::vec3 d{origin.x-center.x,origin.y-center.y,origin.z-center.z};
        const float sq=d.x*d.x+d.y*d.y+d.z*d.z;
        if(sq>reach*reach)continue;
        if(tuned){
            const auto input=p+facing_offset(m);
            if(!world.loaded(input.x,input.y,input.z))continue;
            const int channel=powered.neighbor_power(input,p);
            if(channel&&channel!=event)continue;
        }
        if(!unblocked(origin,center,[&](glm::ivec3 q)->std::optional<Block_Types>{
            if(!world.loaded(q.x,q.y,q.z))return {};
            return world.type(q.x,q.y,q.z);
        }))continue;
        const float dist=std::sqrt(sq);
        if(competing&&!preferred(dist,event,before->second.distance,before->second.event))continue;
        m_fresh_echo.insert_or_assign(k,Echo_Candidate{type,dist,event});
        m_presence_recheck.insert_or_assign(k,delay(dist));
        if(event!=impact_frequency&&event!=step_frequency)m_echo_extended_events.insert_or_assign(k,event);
        else m_echo_extended_events.erase(k);
        const auto bits=event==step_frequency?footstep_bit:0u;
        const auto amp=level(origin,p,reach);
        write_block(world,p,type,tuned?uint8_t((m&tuned_direction)|(amp<<2u)|bits):
                                      uint8_t(pending|amp|bits));
    }
}

bool Logic_Manager::interact(const World_Access& world, glm::ivec3 pos) {
    const Block_Types type = world.type(pos.x, pos.y, pos.z);
    const uint8_t meta = world.meta(pos.x, pos.y, pos.z);
    switch (type) {
        case Block_Types::Copper_Wire: {
            if((meta&7u)!=0u||!world.loaded(pos.x,pos.y,pos.z))return false;
            const Sim topology{world,{}};
            for(const auto& d:Copper_Wire_Topology::cardinal){
                const auto neighbor=pos+d;
                for(int dy:{-1,0,1})
                    if(neighbor.y+dy>=Config::world_min_y&&neighbor.y+dy<=Config::world_max_y&&
                       !world.loaded(neighbor.x,neighbor.y+dy,neighbor.z))return false;
                if(topology.floor_connection(pos,d))return false;
            }
            write_block(world,pos,type,uint8_t(meta^Copper_Wire_Topology::dot_bit));
            track(pos);
            return true;
        }
        case Block_Types::Lever:
        case Block_Types::Lever_On: {
            const auto next=type==Block_Types::Lever?Block_Types::Lever_On:Block_Types::Lever;
            write_block(world,pos,next,meta);
            track(pos);
            if(m_owner_input_edit)refresh_owner_wire_component(world,pos,Previous_Block{type,meta});
            return true;
        }
        case Block_Types::Button:
            write_block(world, pos, Block_Types::Button_Pressed, meta);
            set_button_pulse(key_of(pos),button_duration(type));
            track(pos);
            return true;
        case Block_Types::Button_Pressed:
            return true;   // уже нажата — ничего не меняем
        case Block_Types::Bell:
            emit_resonator_note(world,pos,12);
            return true;
        case Block_Types::Copper_Resonator:{
            const uint8_t next=Copper_Resonator::tune(meta);
            write_block(world,pos,type,next);
            track(pos);
            const auto above=pos+glm::ivec3(0,1,0);
            if(world.loaded(above.x,above.y,above.z)&&world.type(above.x,above.y,above.z)==Block_Types::Air)
                emit_resonator_note(world,pos,next);
            return true;
        }
        case Block_Types::Copper_Daylight: {
            const bool inverse=(meta&Copper_Automation::inverted)==0;
            // A manual toggle samples immediately, even between the regular
            // 20-tick samples. Publish the mode and power together so wires
            // never see the preceding mode's power on the new setting.
            const int power=world.daylight_signal?world.daylight_signal(pos,inverse):(inverse?15:0);
            const auto next=static_cast<uint8_t>((inverse?Copper_Automation::inverted:0)|std::clamp(power,0,15));
            write_block(world,pos,type,next);
            track(pos);
            try {
                queue_echo_vibration(world,glm::vec3(pos.x+.5f,pos.y+.5f,pos.z+.5f),Echo_Sensor::block_change_frequency);
            } catch(const std::bad_alloc&) {} // successful interaction must not be repeated
            return true;
        }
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
                set_button_pulse(key_of(pos),button_duration(type));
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
    notify_edited_block(pos,Block_Types::Copper_Wire,0,{},false);
}

namespace {
bool quiet_direct_mismatch(const Sim& sim,glm::ivec3 p,Block_Types t,uint8_t meta);
}
bool Logic_Manager::apply_command_edit(const World_Access& world,glm::ivec3 pos,Block_Types type,
                                       const std::function<bool()>& commit,Command_Edit_Phase phase){
    const Input_Edit_Scope input_scope(m_owner_input_edit,phase==Command_Edit_Phase::Owner_Input);
    const auto edited_key=key_of(pos);
    std::optional<Previous_Block> before;
    if(copper_repeater(type)&&pos.y>=Config::world_min_y&&pos.y<=Config::world_max_y&&
       world.loaded(pos.x,pos.y,pos.z))
        before=Previous_Block{world.type(pos.x,pos.y,pos.z),world.meta(pos.x,pos.y,pos.z)};
    std::optional<Previous_Block> wire_before;
    if((type==Block_Types::Air||type==Block_Types::Copper_Cell||type==Block_Types::Lever||
        type==Block_Types::Lever_On||copper_repeater(type))&&near_cached_wire(pos)&&
       world.loaded(pos.x,pos.y,pos.z))
        wire_before=Previous_Block{world.type(pos.x,pos.y,pos.z),world.meta(pos.x,pos.y,pos.z)};
    const auto edit_start=m_event_sequence;
    struct CommandTargetScope {
        std::optional<Copper_Logic_Key>& target;std::optional<Copper_Logic_Key> before;
        CommandTargetScope(std::optional<Copper_Logic_Key>& t,Copper_Logic_Key k):target(t),before(t){target=k;}
        ~CommandTargetScope(){target=before;}
    } command_scope(m_command_edit_target,edited_key);
    // An input edited by a tick function cannot retroactively alter an
    // already-due comparator. Keep the first sample across a command batch.
    struct Sample {Copper_Logic_Key key;uint64_t sequence;uint8_t meta;};
    std::array<Sample,4> samples{};
    size_t count=0;
    if(!m_meter_pending.empty()){
        const Sim view{world,{},&m_piston_moving_destinations,&m_wire_power,active_signal_chests()};
        for(const auto& d:Copper_Wire_Topology::cardinal){
            const auto p=pos+d;
            const auto k=key_of(p);
            const auto it=m_meter_pending.find(k);
            if(it==m_meter_pending.end()||it->second.remaining!=1||it->second.command_sample>=0||
               view.type(p)!=Block_Types::Copper_Meter||facing_offset(view.meta(p))==-d)continue;
            samples[count++]={k,it->second.sequence,meter_next_meta(view,p,
                [&](auto key,uint8_t m){return echo_event(key,m);})};
        }
    }
    if(!commit())return false;
    for(size_t i=0;i<count;++i){
        const auto& s=samples[i];
        const auto it=m_meter_pending.find(s.key);
        if(it!=m_meter_pending.end()&&it->second.sequence==s.sequence)
            it->second.command_sample=s.meta;
    }
    // Command insertion/configuration of an off repeater is locally quiet.
    // A real queued deadline remains keyed by the repeaters' position;
    // only retire stale NC belonging to an older receiver if no new local
    // notification was emitted during this commit.
    if(before&&world.loaded(pos.x,pos.y,pos.z)&&world.type(pos.x,pos.y,pos.z)==type&&
       (before->first!=type||before->second!=world.meta(pos.x,pos.y,pos.z))&&
       !m_pending.count(edited_key)&&!m_parked_repeater_ticks.count(edited_key)){
        const Sim view{world,{},&m_piston_moving_destinations,&m_wire_power,active_signal_chests()};
        bool new_local=!quiet_direct_mismatch(view,pos,type,view.meta(pos)); // other admission paths unchanged
        if(const auto it=m_neighbor_delivery_chunks.find(Copper_Resident_Node_Index::chunk_of(edited_key));
           it!=m_neighbor_delivery_chunks.end())
            for(const auto i:it->second){
                const auto& row=m_neighbor_deliveries[i];
                if(!row.consumed&&row.target==edited_key&&row.sequence>=edit_start){new_local=true;break;}
            }
        if(!new_local)discard_neighbor_samples(edited_key);
    }
    // Forced ON with an empty rear and a demonstrably independent idle
    // front dust produces its own real feedback. Java admits that falling
    // deadline in the command phase, before its next world clock tick.
    // The native solver publishes the wire rise on its usual pass; do not
    // forge an instantaneous level or make assumptions about a network.
    if(before&&type==Block_Types::Repeater_On&&world.loaded(pos.x,pos.y,pos.z)&&
       world.type(pos.x,pos.y,pos.z)==type&&
       (before->first!=type||before->second!=world.meta(pos.x,pos.y,pos.z))&&
       !m_pending.count(edited_key)&&!m_parked_repeater_ticks.count(edited_key)){
        const Sim now{world,{},&m_piston_moving_destinations,&m_wire_power,active_signal_chests()};
        const auto meta=now.meta(pos);
        const auto d=facing_offset(meta);
        const glm::ivec3 up{0,1,0},side{-d.z,0,d.x};
        const auto front=pos+d,rear=pos-d;
        using B=Block_Types;
        const auto settled=[&](glm::ivec3 q){
            return world.loaded(q.x,q.y,q.z)&&!m_piston_reserved.count(key_of(q))&&
                   !m_piston_moving_destinations.count(key_of(q));
        };
        const auto inert=[&](glm::ivec3 q){
            if(!settled(q))return false;
            const auto b=now.type(q);
            return b==B::Air||b==B::Stone;
        };
        bool proved=settled(pos)&&settled(rear)&&settled(front)&&
            settled(pos-up)&&settled(front-up)&&now.type(pos-up)==B::Stone&&
            now.type(front-up)==B::Stone&&now.type(rear)==B::Air&&
            now.type(front)==B::Copper_Wire&&!(now.meta(front)&7u)&&now.wire_level(front)==0&&
            emit(before->first,before->second,pos,front)==0&&emit(type,meta,pos,front)==15&&
            inert(pos+side)&&inert(pos-side)&&!repeater_locked_at(now,pos,d);
        if(proved){
            for(const auto offset:kDirs){
                const auto q=front+offset;
                if(q!=pos&&!inert(q)){proved=false;break;}
            }
        }
        if(proved)for(const auto offset:Copper_Wire_Topology::cardinal){
            // Require the complete local shape neighbourhood resident and
            // the repeater's front the sole actual wire/component link.
            for(int dy:{-1,0,1})if(!settled(front+offset+glm::ivec3(0,dy,0)))proved=false;
            if(now.floor_connection(front,offset)!=(offset==-d))proved=false;
        }
        if(proved){
            // wire_seed() reads strong emissions around conducting adjacent
            // stone. Require that exact second ring, including below the
            // supporting block; an unloaded/moving cell is not proved zero.
            for(const auto offset:kDirs){
                const auto q=front+offset;
                const auto old=q==pos?before->first:now.type(q);
                if(!conductor(old)&&!conductor(now.type(q)))continue;
                for(const auto delta:kDirs)if(!settled(q+delta))proved=false;
            }
        }
        if(proved){
            // Reconstruct the complete pre-command local seed, including
            // any strong power through an inert neighbouring stone.
            World_Access previous=world;
            previous.type=[&](int x,int y,int z){return glm::ivec3(x,y,z)==pos?before->first:world.type(x,y,z);};
            previous.meta=[&](int x,int y,int z){return glm::ivec3(x,y,z)==pos?before->second:world.meta(x,y,z);};
            if(world.resident_type)previous.resident_type=[&](int x,int y,int z){
                return glm::ivec3(x,y,z)==pos?before->first:world.resident_type(x,y,z);};
            if(world.resident_meta)previous.resident_meta=[&](int x,int y,int z){
                return glm::ivec3(x,y,z)==pos?before->second:world.resident_meta(x,y,z);};
            const Sim prior{previous,{},&m_piston_moving_destinations,&m_wire_power,active_signal_chests()};
            proved=prior.wire_seed(front)==0&&now.wire_seed(front)==15;
        }
        if(proved)m_pending.emplace(edited_key,Pending{2*repeater_delay(meta),B::Repeater,-2,m_event_sequence++});
    }
    // setblock updates the newly placed observer after notifying its
    // neighbors. Player placement and chunk discovery do not use this path.
    if(type==Block_Types::Observer){
        const auto key=key_of(pos);
        if(m_observed_state.count(key)&&!m_observer_pulse.count(key)&&
           m_observer_wakes.try_emplace(key,m_event_sequence).second)++m_event_sequence;
    }
    if(wire_before)refresh_owner_wire_component(world,pos,*wire_before);
    return true;
}

void Logic_Manager::notify_block_changed(glm::ivec3 pos, Block_Types t, uint8_t m) {
    revise_direct_receiver(nullptr,pos,t,{});
    notify_edited_block(pos,t,m,{});
}

namespace {
bool wire_topology_edit(Block_Types t,uint8_t meta,std::optional<Logic_Manager::Previous_Block> previous){
    const auto is_directional=[](Block_Types type){
        return Logic_Manager::is_wire(type)||copper_repeater(type)||type==Block_Types::Copper_Meter||type==Block_Types::Observer;
    };
    const auto relevant=[&](Block_Types type){
        return is_directional(type)||Copper_Wire_Topology::floor_source(type);
    };
    bool local=true;
    if(previous){
        const auto [old,old_meta]=*previous;
        if(old==t){
            if(old_meta==meta)return false;
            // The dot/cross preference alone is local; orientation changes
            // can connect a previously isolated neighbouring wire.
            if(!is_directional(t)||!((meta^old_meta)&7u))local=false;
        }else if(!relevant(old)&&!relevant(t)&&
                Copper_Wire_Topology::step_support(old)==Copper_Wire_Topology::step_support(t)&&
                Copper_Wire_Topology::full_conductor(old)==Copper_Wire_Topology::full_conductor(t))local=false;
    }
    return local;
}
bool dot_normalization_candidate(Block_Types t,uint8_t meta,
                                 std::optional<Logic_Manager::Previous_Block> previous){
    return wire_topology_edit(t,meta,previous)||
           (Logic_Manager::is_wire(t)&&(meta&Copper_Wire_Topology::dot_bit)&&
            (!previous||previous->first!=t||previous->second!=meta));
}
}
namespace {
bool held_direct_repeater(const Sim& sim,glm::ivec3 p,uint8_t meta){
    const auto rear=p-facing_offset(meta);
    if(!sim.world.loaded(rear.x,rear.y,rear.z))return false;
    const auto t=sim.type(rear);
    return (t==Block_Types::Copper_Cell||t==Block_Types::Lever_On)&&sim.repeater_input(rear,p)==15;
}
bool quiet_direct_mismatch(const Sim& sim,glm::ivec3 p,Block_Types t,uint8_t meta){
    using B=Block_Types;
    if(t==B::Repeater)return held_direct_repeater(sim,p,meta);
    if(t!=B::Repeater_On)return false;
    const auto rear=p-facing_offset(meta);
    if(!sim.world.loaded(rear.x,rear.y,rear.z)||sim.type(rear)!=B::Air)return false;
    // Forced ON with empty rear and inert surrounds is the opposite
    // verified quiescent command state. Do not apply this to wire feedback
    // or any other electrical/moving/unloaded neighbour.
    for(const auto d:kDirs){
        const auto q=p+d;
        if(!sim.world.loaded(q.x,q.y,q.z))return false;
        const auto b=sim.type(q);
        if(b!=B::Air&&b!=B::Stone)return false;
        if(sim.moving_destinations&&sim.moving_destinations->count(key_of(q)))return false;
    }
    return true;
}
bool changed_edit(Block_Types t,uint8_t meta,std::optional<Logic_Manager::Previous_Block> previous){
    return previous&&(previous->first!=t||previous->second!=meta);
}
bool direct_input_transition(Block_Types t,uint8_t meta,std::optional<Logic_Manager::Previous_Block> previous){
    if(!previous||(previous->first==t&&previous->second==meta))return false;
    const auto old=previous->first;
    // Actual emit semantics are evaluated separately for each rear receiver.
    // A wire requires a network solution; do not predict it from raw meta.
    return !Logic_Manager::is_wire(old)&&!Logic_Manager::is_wire(t)&&
           (active_source(old)||active_source(t));
}
}
void Logic_Manager::admit_native_repeater_placement(const World_Access& world,glm::ivec3 p,Block_Types t,
                                                     std::optional<Previous_Block> previous){
    if(!previous||copper_repeater(previous->first))return;
    admit_repeater_installation(world,p,t);
}

void Logic_Manager::admit_repeater_installation(const World_Access& world,glm::ivec3 p,Block_Types t){
    if(m_internal_world_write||!copper_repeater(t)||!world.loaded(p.x,p.y,p.z)||
       world.type(p.x,p.y,p.z)!=t)return;
    const auto k=key_of(p);
    if(m_command_edit_target==k||m_pending.count(k)||m_parked_repeater_ticks.count(k)||
       m_neighbor_wakes.count(k))return;
    const Sim sim{world,{},&m_piston_moving_destinations,&m_wire_power,active_signal_chests()};
    const auto meta=sim.meta(p);
    if(!quiet_direct_mismatch(sim,p,t,meta))return;
    const auto rear=p-facing_offset(meta);
    // Actual native placement gets a local admission; command setblock
    // deliberately does not. Use the existing adjacent-sample queue.
    record_neighbor_sample(key_of(rear),k,-1);
}

void Logic_Manager::schedule_owner_direct_repeater(const World_Access& world,glm::ivec3 source,
                                                    Block_Types t,uint8_t source_meta,std::optional<Previous_Block> previous){
    if(!m_owner_input_edit||m_internal_world_write||m_diode_nodes.empty()||
       !changed_edit(t,source_meta,previous)||
       !world.loaded(source.x,source.y,source.z)||m_piston_reserved.count(key_of(source)))return;
    const Sim sim{world,{},&m_piston_moving_destinations,&m_wire_power,active_signal_chests()};
    if(sim.type(source)!=t||sim.meta(source)!=source_meta)return;
    using B=Block_Types;
    for(const auto d:k_neighbor_change_order){
        const auto p=source+d;const auto k=key_of(p);
        if(m_cosmetic_wire_receiver==k||!m_diode_nodes.count(k)||
           !world.loaded(p.x,p.y,p.z)||m_piston_reserved.count(k))continue;
        const auto receiver=sim.type(p);
        if(!copper_repeater(receiver))continue;
        const auto meta=sim.meta(p);const auto facing=facing_offset(meta);
        const auto rear=p-facing;
        if(facing==d){
            if(!direct_input_transition(t,source_meta,previous))continue;
            const auto [old_type,old_meta]=*previous;
            const auto old_emit=emit(old_type,old_meta,source,p),new_emit=emit(t,source_meta,source,p);
            if(!((old_emit==0&&new_emit==15)||(old_emit==15&&new_emit==0)))continue;
            // Passive cells can relay unrelated power. A binary direct edge
            // is proven only if the low endpoint is not such a conductor.
            if(old_emit==0&&conductor(old_type))continue;
            if(new_emit==0&&conductor(t))continue;
            if(sim.repeater_input(source,p)!=new_emit)continue;
        }else{
            // A genuine adjacent NC can awaken a command-placed quiet off
            // repeater at a held direct input. Do not infer an edge from
            // a periodic poll or an unresolved wire/indirect source.
            if(!m_neighbor_wakes.count(k)||
               !quiet_direct_mismatch(sim,p,receiver,meta))continue;
            if(!world.loaded(p.x,p.y-1,p.z)||!has_support_for(world,p,receiver,meta))continue;
        }
        const glm::ivec3 side{-facing.z,0,facing.x};
        // Side-lock arbitration and incomplete/moving cells keep the
        // original NC path. Do not advance a possibly contested receiver.
        const auto settled_flank=[&](glm::ivec3 q){
            if(!world.loaded(q.x,q.y,q.z)||m_piston_reserved.count(key_of(q)))return false;
            const auto b=sim.type(q);
            return (!(copper_repeater(b)||b==B::Copper_Meter))||facing_offset(sim.meta(q))!=p-q;
        };
        if(!settled_flank(p+side)||!settled_flank(p-side))continue;
        const auto forward=p+facing;
        if(!world.loaded(forward.x,forward.y,forward.z))continue;
        // The front is used only to determine diode priority. The verified
        // exception is a reserved piston BASE, not its moving payload:
        // it remains a known non-diode and must not delay a brief fall.
        const auto ft=sim.type(forward);
        if(m_piston_reserved.count(key_of(forward))&&
           (m_piston_moving_destinations.count(key_of(forward))||
            (ft!=B::Piston&&ft!=B::Sticky_Piston)))continue;
        const bool feeds=(copper_repeater(ft)||ft==B::Copper_Meter)&&facing_offset(sim.meta(forward))!=-facing;
        if(m_pending.count(k)||m_parked_repeater_ticks.count(k)||repeater_locked_at(sim,p,facing))continue;
        const auto desired=sim.repeater_input(rear,p)>0?B::Repeater_On:B::Repeater;
        if(desired==receiver)continue;
        // Owner Input edit occurs before this owner's logical tick. Admit its deadline
        // now; the existing regular countdown ages it on that very step.
        // Do not shorten/replace an already admitted deadline.
        m_pending.emplace(k,Pending{2*repeater_delay(meta),desired,
                          feeds?-3:(receiver==B::Repeater_On?-2:-1),m_event_sequence++});
    }
}

void Logic_Manager::normalize_wire_dot_on_edit(const World_Access& world,glm::ivec3 pos,Block_Types t,
                                                uint8_t meta,std::optional<Previous_Block> previous) {
    if(m_internal_world_write||!world.write||m_nodes.empty())return;
    const bool local=wire_topology_edit(t,meta,previous);
    if(!local&&!(is_wire(t)&&(meta&Copper_Wire_Topology::dot_bit)))return;
    const Sim topology{world,{},&m_piston_moving_destinations};
    auto promote=[&](glm::ivec3 q){
        // New placements are registered above; restored tracked nodes use
        // the same index. No chunk reads for absent circuit positions.
        if(!m_nodes.contains(key_of(q)))return;
        if(!world.loaded(q.x,q.y,q.z)||topology.type(q)!=Block_Types::Copper_Wire)return;
        const auto raw=topology.meta(q);
        if((raw&7u)||!(raw&Copper_Wire_Topology::dot_bit))return;
        bool connected=false;
        for(const auto d:Copper_Wire_Topology::cardinal)connected|=topology.floor_connection(q,d);
        if(!connected)return;
        // Only accept the actual persisted mutation. Atomic journal writes
        // can refuse a still-owned cell, so do not emit false notifications.
        const auto normalized=uint8_t(raw&~Copper_Wire_Topology::dot_bit);
        const bool guard=m_internal_world_write;
        m_internal_world_write=true;
        try {world.write(q.x,q.y,q.z,Block_Types::Copper_Wire,normalized);}
        catch(...){m_internal_world_write=guard;throw;}
        m_internal_world_write=guard;
        if(world.type(q.x,q.y,q.z)!=Block_Types::Copper_Wire||
           world.meta(q.x,q.y,q.z)!=normalized)return;
        // The command's own placement gives its front wire a connected
        // shape. Clearing the dormant dot preference at zero wire level is
        // bookkeeping, not a redstone input change back into that receiver.
        // Preserve actual later power transitions and every other recipient.
        const bool quiet_echo=t==Block_Types::Repeater&&
            (m_command_edit_target==key_of(pos)||m_player_repeater_edit_target==key_of(pos))&&
            q==pos+facing_offset(meta)&&world.type(pos.x,pos.y,pos.z)==Block_Types::Repeater&&
            wire_signal(q).value_or(0)==0;
        struct CosmeticScope {
            std::optional<Copper_Logic_Key>& target;std::optional<Copper_Logic_Key> previous;
            CosmeticScope(std::optional<Copper_Logic_Key>& slot,bool mute,Copper_Logic_Key k):target(slot),previous(slot){
                if(mute)target=k;
            }
            ~CosmeticScope(){target=previous;}
        } cosmetic_scope(m_cosmetic_wire_receiver,quiet_echo,key_of(pos));
        notify_block_changed(q,Block_Types::Copper_Wire,normalized,world,Previous_Block{Block_Types::Copper_Wire,raw});
        m_changed.push_back(q);
    };
    promote(pos);
    if(!local)return;
    const glm::ivec3 up{0,1,0};
    promote(pos-up);promote(pos+up);
    for(const auto d:Copper_Wire_Topology::cardinal)
        for(int dy:{-1,0,1})promote(pos+d+glm::ivec3(0,dy,0));
}

void Logic_Manager::notify_block_changed(glm::ivec3 pos, Block_Types t, uint8_t m, const World_Access& world,
                                         std::optional<Previous_Block> previous) {
    revise_direct_receiver(&world,pos,t,previous);
    notify_edited_block(pos,t,m,[&](glm::ivec3 target,Block_Types expected,glm::ivec3 source,int& sample){
        return capture_mechanism_input(world,target,expected,source,sample);
    },true,capture_wire_source(t,m)?&world:nullptr);
    if(!m_internal_world_write&&capture_wire_source(t,m))
        capture_source_wire_edges(world,pos,t,m,previous);
    admit_native_repeater_placement(world,pos,t,previous);
    schedule_owner_direct_repeater(world,pos,t,m,previous);
    normalize_wire_dot_on_edit(world,pos,t,m,previous);
}

bool Logic_Manager::capture_mechanism_input(const World_Access& world,glm::ivec3 p,Block_Types expected,glm::ivec3 source,int& sample) const {
    if(!world.loaded(p.x,p.y,p.z)||world.type(p.x,p.y,p.z)!=expected||
       m_piston_moving_destinations.count(key_of(p)))return false;
    // Берём только доказанный положительный QC. Уровни проводов между
    // правками ещё не решены, поэтому старые значения не доказывают фронт.
    const Sim edit{world,{},&m_piston_moving_destinations,nullptr,active_signal_chests()};
    // A passive conductor can be sampled before the wire solver only if
    // no unresolved wire can feed it, or a known source already powers it.
    if(sample<0&&conductor(edit.type(source))&&!is_wire(edit.type(source))){
        const int level=edit.neighbor_power(source,p);
        if(level>0||std::ranges::none_of(kDirs,[&](auto d){return is_wire(edit.type(source+d));}))
            sample=level;
    }
    return edit.mechanism_power(p,0);
}

template<class Sample>
void Logic_Manager::deliver_wire_level_change(glm::ivec3 p,uint8_t meta,uint8_t level,
                                              uint8_t connections,const Sample& sample){
    notify_change_internal(p,Block_Types::Copper_Wire,meta,level,connections);
    // Same ordered secondary NC as the regular solver; an intermediate
    // cell need not be a conductor. Only registered receivers get rows.
    for(const auto& direction:k_neighbor_change_order){
        const auto center=p+direction;
        const auto source=key_of(center);
        for(const auto& side:k_neighbor_change_order){
            const auto target=key_of(center+side);
            if(!m_mechanism_snapshots.count(target)&&!m_diode_nodes.count(target))continue;
            const uint64_t sequence=m_event_sequence++;
            append_neighbor_delivery({source,target,sequence,static_cast<int8_t>(sample(center,center+side))});
            if(m_neighbor_wakes.insert(target).second)
                m_neighbor_wake_order.emplace(target,sequence);
        }
    }
}

bool Logic_Manager::near_cached_wire(glm::ivec3 source) const{
    if(m_wire_power.empty())return false;
    for(const auto d:kDirs){
        const auto q=source+d;
        if(m_wire_power.count(key_of(q)))return true;
        for(const auto step:kDirs)if(m_wire_power.count(key_of(q+step)))return true;
    }
    return false;
}

void Logic_Manager::refresh_owner_wire_component(const World_Access& world,glm::ivec3 source,Previous_Block before){
    // Only actual known source edits before the regular step. The legacy
    // edge-capture wave still owns transient active mechanism inputs.
    if(!m_owner_input_edit||m_internal_world_write||!near_cached_wire(source))return;
    using B=Block_Types;
    // A local edit has no world writes in this solve. Repeated ring,
    // topology and seed reads use a fixed short-lived cache, never a
    // world-sized persistent index. Collisions just re-read the cell.
    struct Probe {Copper_Logic_Key key;B type;uint8_t meta,flags;};
    std::array<Probe,512> probes;
    std::bitset<512> occupied;
    const auto probe=[&](int x,int y,int z)->Probe&{
        const uint32_t hash=uint32_t(x)*73856093u^uint32_t(y)*19349663u^uint32_t(z)*83492791u;
        const size_t slot=hash&(probes.size()-1);
        auto& hit=probes[slot];const Copper_Logic_Key key{x,y,z};
        if(!occupied.test(slot)||hit.key!=key){occupied.set(slot);hit.key=key;hit.flags=0;}
        return hit;
    };
    const auto present=[&](Probe& hit,int x,int y,int z){
        if(!(hit.flags&1u))hit.flags|=world.loaded(x,y,z)?3u:1u;
        return bool(hit.flags&2u);
    };
    World_Access reads;
    reads.loaded=[&](int x,int y,int z){auto& hit=probe(x,y,z);return present(hit,x,y,z);};
    reads.resident_type=[&](int x,int y,int z){
        auto& hit=probe(x,y,z);
        if(!(hit.flags&4u)){
            hit.type=world.resident_type?world.resident_type(x,y,z):
                     present(hit,x,y,z)?world.type(x,y,z):B::Air;
            hit.flags|=4u;
        }
        return hit.type;
    };
    reads.resident_meta=[&](int x,int y,int z){
        auto& hit=probe(x,y,z);
        if(!(hit.flags&8u)){
            hit.meta=world.resident_meta?world.resident_meta(x,y,z):
                     present(hit,x,y,z)?world.meta(x,y,z):0;
            hit.flags|=8u;
        }
        return hit.meta;
    };
    const auto settled=[&](glm::ivec3 q){
        return reads.loaded(q.x,q.y,q.z)&&!m_piston_reserved.count(key_of(q))&&
               !m_piston_moving_destinations.count(key_of(q));
    };
    if(!settled(source))return;
    const Sim sim{reads,{},&m_piston_moving_destinations,&m_wire_power,active_signal_chests()};
    const auto old_t=before.first,new_t=sim.type(source);
    const auto old_m=before.second,new_m=sim.meta(source);
    const auto supported=[](B t){return t==B::Air||t==B::Copper_Cell||t==B::Lever||t==B::Lever_On||copper_repeater(t);};
    if(!supported(old_t)||!supported(new_t)||(old_t==new_t&&old_m==new_m))return;

    // No partial components, dynamic topology, untracked wire or unknown
    // cells. Fixed storage and a hard cap; never enumerate all world nodes.
    constexpr size_t limit=16;
    struct Cell{glm::ivec3 p;int old_level,level;uint8_t connections;};
    std::array<Cell,limit> cells;size_t count=0;
    const glm::ivec3 up{0,1,0};
    bool good=true;
    const auto index=[&](glm::ivec3 p){
        for(size_t i=0;i<count;++i)if(cells[i].p==p)return i;
        return limit;
    };
    const auto add=[&](glm::ivec3 p){
        if(!settled(p)){good=false;return;}
        if(!is_wire(sim.type(p)))return;
        if(index(p)!=limit)return;
        const auto found=m_wire_power.find(key_of(p));
        if(count==limit||found==m_wire_power.end()||!m_nodes.count(key_of(p))||
           (sim.meta(p)&7u)||!settled(p-up)||!Copper_Wire_Topology::full_conductor(sim.type(p-up))){
            good=false;return;
        }
        cells[count++]={p,found->second,0,0};
    };
    for(const auto d:kDirs){
        const auto q=source+d;
        if(!settled(q))return;
        if(emit(old_t,old_m,source,q)!=emit(new_t,new_m,source,q))add(q);
        if(conductor(sim.type(q))&&strong_emit(old_t,old_m,source,q)!=strong_emit(new_t,new_m,source,q))
            for(const auto dd:kDirs)add(q+dd);
    }
    // Cell insertion/removal may alter step links. These shapes are not
    // covered by this settled floor path, even if another seed is nearby.
    const bool unchanged_lever_mount=(old_t==B::Lever||old_t==B::Lever_On)&&
        (new_t==B::Lever||new_t==B::Lever_On)&&
        support_of(source,old_t,old_m)==support_of(source,new_t,new_m);
    if(!unchanged_lever_mount)
        for(const auto d:Copper_Wire_Topology::cardinal)for(int dy:{-1,1}){
            const auto q=source+d+glm::ivec3(0,dy,0);
            if(!settled(q)||is_wire(sim.type(q)))return;
        }
    if(!good||!count)return;
    // Admission requires the complete floor component(s) and every cell
    // whose level/connection/sample will be read by this update.
    for(size_t i=0;good&&i<count;++i){
        const auto p=cells[i].p;
        for(const auto d:kDirs){
            const auto q=p+d;
            if(!settled(q)){good=false;break;}
            if(d.y&&is_wire(sim.type(q))){good=false;break;}
            if(!d.y)add(q);
            if(!good)break;
            for(const auto dd:kDirs){
                const auto n=q+dd;
                if(!settled(n)){good=false;break;}
                const auto t=sim.type(n);
                const auto shape=get_block_props(t).shape;
                if(t==B::Dynamite||shape==Block_Shape::Door||Copper_Gates::single(shape)||
                   m_mechanism_snapshots.count(key_of(n))||m_observed_state.count(key_of(n))||
                   t==B::Observer||direct_receiver_family(t)!=B::Air||
                   t==B::Piston||t==B::Sticky_Piston||Copper_Automation::actuator(t)){good=false;break;}
                if(copper_repeater(t)&&n!=source){
                    const auto rear=n-facing_offset(sim.meta(n));
                    // A directly or indirectly wire-fed repeater already
                    // has a dedicated captured-front path. Do not duplicate
                    // it or change its event ordering in this bounded pass.
                    if(rear==p||(rear==q&&conductor(sim.type(q))&&sim.wire_points(p,q))){good=false;break;}
                }
            }
            // Also check the directly reached device itself.
            const auto t=sim.type(q);const auto shape=get_block_props(t).shape;
            if(t==B::Dynamite||shape==Block_Shape::Door||Copper_Gates::single(shape)||
               m_mechanism_snapshots.count(key_of(q))||m_observed_state.count(key_of(q))||t==B::Observer||
               t==B::Piston||t==B::Sticky_Piston||direct_receiver_family(t)!=B::Air||Copper_Automation::actuator(t)||
               (copper_repeater(t)&&q!=source&&q-facing_offset(sim.meta(q))==p))good=false;
        }
        for(const auto d:Copper_Wire_Topology::cardinal)for(int dy:{-1,1}){
            const auto q=p+d+glm::ivec3(0,dy,0);
            if(!settled(q)||is_wire(sim.type(q)))good=false;
        }
    }
    if(!good)return;
    // A true seed uses the same emitter/support power arithmetic as the
    // ordinary solver, including other sources. Attenuating a complete
    // small graph cannot leak an approximation across its boundary.
    for(size_t i=0;i<count;++i){
        auto& c=cells[i];c.level=sim.wire_seed(c.p);
        for(unsigned d=0;d<6;++d)if(sim.wire_points(c.p,c.p+k_neighbor_change_order[d]))c.connections|=uint8_t(1u<<d);
    }
    for(int level=15;level>1;--level)for(size_t i=0;i<count;++i){
        const auto c=cells[i];if(c.level!=level)continue;
        for(const auto d:Copper_Wire_Topology::cardinal){
            const auto j=index(c.p+d);
            if(j!=limit&&cells[j].level<level-1)cells[j].level=level-1;
        }
    }
    bool changed=false;
    for(size_t i=0;i<count;++i)if(cells[i].level!=cells[i].old_level){
        changed=true;m_wire_power.find(key_of(cells[i].p))->second=cells[i].level;
    }
    if(!changed)return;
    m_wire_certificate.reset();
    // Publish the full component before delivering NC. The next regular
    // solver sees its actual new baseline and cannot double-deliver it.
    for(int strength=15;strength>=1;--strength)for(size_t i=0;i<count;++i){
        const auto c=cells[i];
        if(c.old_level==c.level||std::max(c.old_level,c.level)!=strength)continue;
        deliver_wire_level_change(c.p,sim.meta(c.p),uint8_t(c.level),c.connections,
            [&](glm::ivec3 a,glm::ivec3 b){return sim.neighbor_power(a,b);});
    }
}

void Logic_Manager::capture_source_wire_edges(const World_Access& world,glm::ivec3 source,Block_Types t,uint8_t m,
                                              std::optional<Previous_Block> previous){
    const auto [old_type,old_meta]=previous.value_or(Previous_Block{Block_Types::Air,0});
    const bool reconstruct_before=previous?!capture_wire_source(old_type,old_meta):t==Block_Types::Copper_Cell;
    const Sim raw{world,{},&m_piston_moving_destinations,nullptr,active_signal_chests()};
    if(raw.type(source)!=t)return;
    // Только локальная волна от одного источника. Переход
    // стоит единицу мощности, поэтому за пределы 15 клеток не идём.
    // Уровни основного решателя не публикуем и не перечитываем.
    struct Hop {glm::ivec3 p;uint8_t level;};
    std::vector<Hop> frontier;
    // Fifteen hops cannot leave the local 32³ index. For small walks
    // scanning existing hops is cheaper than clearing or allocating a table.
    struct Wave_Visits {
        glm::ivec3 origin;
        std::optional<std::bitset<32768>> seen;
        std::optional<size_t> index(glm::ivec3 p) const {
            const auto x=int64_t(p.x)-origin.x+16;
            const auto y=int64_t(p.y)-origin.y+16;
            const auto z=int64_t(p.z)-origin.z+16;
            if(x<0||x>31||y<0||y>31||z<0||z>31)return std::nullopt;
            return size_t(x+(z<<5)+(y<<10));
        }
        bool contains(glm::ivec3 p,const std::vector<Hop>& hops) const {
            if(seen)if(const auto i=index(p))return (*seen)[*i];
            return std::ranges::any_of(hops,[&](const Hop& cell){return cell.p==p;});
        }
        void push(glm::ivec3 p,uint8_t level,std::vector<Hop>& hops){
            if(!seen&&hops.size()==16){
                seen.emplace();
                for(const auto& cell:hops)if(const auto i=index(cell.p))(*seen)[*i]=true;
            }
            if(seen)if(const auto i=index(p))(*seen)[*i]=true;
            hops.push_back({p,level});
        }
    };
    Wave_Visits visits{source,{}};
    std::map<Copper_Logic_Key,Block_Types> reached_gates;
    const auto capture_consumer=[&](glm::ivec3 p,Block_Types live){
        if(live==Block_Types::Air||is_wire(live))return;
        if(live==Block_Types::Dynamite){m_pending_ignitions.insert(key_of(p));return;}
        const auto shape=get_block_props(live).shape;
        if(shape==Block_Shape::Door){
            const glm::ivec3 up{0,1,0};
            if(raw.meta(p)&8u)p=p-up;
            if(raw.type(p)!=live||raw.type(p+up)!=live||(raw.meta(p)&8u)||!(raw.meta(p+up)&8u))return;
        }else if(!Copper_Gates::single(shape))return;
        reached_gates.try_emplace(key_of(p),live);
    };
    // Одна амплитуда источника на всех питаемых гранях, не обязательно 15.
    const auto seed=[&](glm::ivec3 p,int level){
        if(level<=0)return;
        const auto target=raw.type(p);
        capture_consumer(p,target);
        if(is_wire(target)&&m_nodes.count(key_of(p))&&!visits.contains(p,frontier))
            visits.push(p,static_cast<uint8_t>(level),frontier);
    };
    for(const auto& d:k_neighbor_change_order){
        const auto p=source+d;
        seed(p,emit(t,m,source,p));
    }
    // A switch strongly powers its attachment block. Seed all its outgoing
    // wires at the original level before BFS, even across a chunk boundary.
    // Weakly powered solids never enter this path.
    const auto support=support_of(source,t,m);
    const int strong=strong_emit(t,m,source,support);
    const bool relay=strong>0&&conductor(raw.type(support));
    if(relay)for(const auto& d:k_neighbor_change_order)
        seed(support+d,strong);
    if(frontier.empty()&&!relay&&reached_gates.empty())return;

    // The source edit does not mutate blocks while replaying a bounded wave.
    // Cache repeated topology reads locally; never retain this across edits.
    struct Probe { Copper_Logic_Key key; Block_Types type; uint8_t meta,flags,seed; };
    std::array<Probe,512> probes;
    std::bitset<512> occupied;
    constexpr size_t large_count=2048;
    std::unique_ptr<Probe[]> large;
    std::bitset<large_count> large_occupied;
    bool tried_large=false;
    const auto probe_hash=[](int x,int y,int z){
        return uint32_t(x)*73856093u^uint32_t(y)*19349663u^uint32_t(z)*83492791u;
    };
    const auto probe=[&](int x,int y,int z)->Probe&{
        const uint32_t hash=probe_hash(x,y,z);
        const Copper_Logic_Key key{x,y,z};
        if(large){
            const size_t slot=hash&(large_count-1);
            auto& hit=large[slot];
            if(!large_occupied.test(slot)||hit.key!=key){
                large_occupied.set(slot);hit.key=key;hit.flags=0;
            }
            return hit;
        }
        const size_t slot=hash&(probes.size()-1);
        auto& hit=probes[slot];
        if(!occupied.test(slot)||hit.key!=key){occupied.set(slot);hit.key=key;hit.flags=0;}
        return hit;
    };
    const auto densify_probes=[&]{
        if(tried_large||frontier.size()<=128)return;
        tried_large=true;
        try{large=std::make_unique_for_overwrite<Probe[]>(large_count);}
        catch(const std::bad_alloc&){return;} // Memoization is optional.
        for(size_t i=0;i<probes.size();++i)if(occupied.test(i)){
            const Probe& old=probes[i];
            auto& fresh=probe(old.key[0],old.key[1],old.key[2]);
            if(old.flags&4u)fresh.type=old.type;
            if(old.flags&8u)fresh.meta=old.meta;
            if(old.flags&16u)fresh.seed=old.seed;
            fresh.flags=old.flags;
        }
    };
    const auto present=[&](Probe& hit,int x,int y,int z){
        if(!(hit.flags&1u))hit.flags|=world.loaded(x,y,z)?3u:1u;
        return bool(hit.flags&2u);
    };
    World_Access reads;
    reads.loaded=[&](int x,int y,int z){auto& hit=probe(x,y,z);return present(hit,x,y,z);};
    reads.resident_type=[&](int x,int y,int z){
        auto& hit=probe(x,y,z);
        if(!(hit.flags&4u)){
            hit.type=world.resident_type?world.resident_type(x,y,z):
                present(hit,x,y,z)?world.type(x,y,z):Block_Types::Air;
            hit.flags|=4u;
        }
        return hit.type;
    };
    reads.resident_meta=[&](int x,int y,int z){
        auto& hit=probe(x,y,z);
        if(!(hit.flags&8u)){
            hit.meta=world.resident_meta?world.resident_meta(x,y,z):
                present(hit,x,y,z)?world.meta(x,y,z):0;
            hit.flags|=8u;
        }
        return hit.meta;
    };
    const Sim edit{reads,{},&m_piston_moving_destinations,nullptr,active_signal_chests()};
    const auto type=[&](glm::ivec3 p){return edit.type(p);};
    const auto wire=[&](glm::ivec3 p){return is_wire(type(p))&&m_nodes.count(key_of(p));};
    std::optional<World_Access> without_source;
    constexpr uint16_t unassigned=std::numeric_limits<uint16_t>::max();
    constexpr size_t component_slots=4096;
    struct Component_Slot {
        Copper_Logic_Key key{};
        uint16_t vertex=std::numeric_limits<uint16_t>::max();
        uint8_t power=0;
    };
    std::vector<Component_Slot> component_index;
    const auto component_slot=[&](const Copper_Logic_Key& k){
        size_t slot=probe_hash(k[0],k[1],k[2])&(component_slots-1);
        while(component_index[slot].vertex!=unassigned&&component_index[slot].key!=k)
            slot=(slot+1)&(component_slots-1);
        return slot;
    };
    bool component_attempted=false;
    std::map<std::pair<Copper_Logic_Key,int>,bool> before_power_cache;
    const auto prepare_before=[&]{
        if(!without_source){
            without_source.emplace();
            without_source->resident_type=[&](int x,int y,int z){
                return glm::ivec3(x,y,z)==source?old_type:reads.resident_type(x,y,z);
            };
            without_source->resident_meta=[&](int x,int y,int z){
                return glm::ivec3(x,y,z)==source?old_meta:reads.resident_meta(x,y,z);
            };
            without_source->loaded=reads.loaded;
        }
    };
    // Digital devices require a previous zero. An observer also detects
    // analog changes between two nonzero strengths.
    const auto known_below_before=[&](glm::ivec3 terminal,glm::ivec3 target,int threshold=1){
        // Перед вторым фронтом восстанавливаем состояние источника до
        // правки и проверяем реальное питание. В частности, другой источник
        // той же линии может удерживать сигнал на конечном проводе.
        densify_probes();
        prepare_before();
        const Sim before{*without_source,{},&m_piston_moving_destinations,nullptr,
                             active_signal_chests(),&source};
        const auto read=[&](glm::ivec3 p){return before.type(p);};
        const auto missing=[&](glm::ivec3 p){
            return p.y>=Config::world_min_y&&p.y<=Config::world_max_y&&!reads.loaded(p.x,p.y,p.z);
        };
        if(!before.wire_points(terminal,target)){
            // Не принимаем незагруженную геометрию за отключённую ветвь.
            for(const auto& d:kDirs)if(missing(terminal+d))return false;
            return true;
        }
        const auto terminal_key=key_of(terminal);
        if(const auto saved=before_power_cache.find({terminal_key,threshold});saved!=before_power_cache.end())return saved->second;
        if(!component_index.empty()){
            const auto& found=component_index[component_slot(terminal_key)];
            if(found.vertex!=unassigned)return found.power<threshold;
        }
        const auto inspect=[&](glm::ivec3 q,int allowable_seed)->std::pair<int,bool>{
            auto& cached=probe(q.x,q.y,q.z);
            const int seed=(cached.flags&16u)?cached.seed:before.wire_seed(q);
            // Nested reads can evict the direct-mapped entry. Reacquire
            // the key before publishing a derived value.
            auto& seeded=probe(q.x,q.y,q.z);
            seeded.seed=static_cast<uint8_t>(seed);
            seeded.flags|=16u;
            if(seed>allowable_seed)return {seed,true};
            bool complete;
            if(seeded.flags&32u)complete=(seeded.flags&64u)!=0;
            else{
                complete=true;
                for(const auto& d:kDirs){
                    const auto n=q+d;
                    if(missing(n)){complete=false;break;}
                    if(conductor(read(n))){
                        for(const auto& side:kDirs)if(missing(n+side)){complete=false;break;}
                        if(!complete)break;
                    }
                }
                auto& verified=probe(q.x,q.y,q.z);
                verified.flags|=complete?96u:32u;
            }
            return {seed,complete};
        };
        // Solve a fully known component once. Inbound edges are the
        // transpose of the backward reachability walk: propagation yields
        // the exact maximum old seed minus edge distance at each terminal.
        // Unknown boundaries keep the original per-terminal proof.
        if(large&&!component_attempted){
            component_attempted=true;
            constexpr size_t component_limit=2048;
            constexpr uint16_t no_edge=std::numeric_limits<uint16_t>::max();
            struct Incoming { uint16_t from,next; };
            struct Vertex {
                glm::ivec3 pos;
                uint8_t power;
                uint16_t inbound=no_edge;
            };
            const auto component=[&]{
                component_index.resize(component_slots);
                component_index[component_slot(terminal_key)]={terminal_key,0,0};
                std::vector<Vertex> verts{{terminal,0}};
                std::vector<Incoming> edges;
                verts.reserve(std::min(component_limit,frontier.size()*2));
                edges.reserve(verts.capacity()*4);
                std::array<std::vector<uint16_t>,16> power_fronts;
                for(size_t i=0;i<verts.size();++i){
                    const auto q=verts[i].pos;
                    const auto [seed,complete]=inspect(q,15);
                    if(!complete)return false;
                    verts[i].power=static_cast<uint8_t>(seed);
                    if(seed>0)power_fronts[seed].push_back(static_cast<uint16_t>(i));
                    bool safe=true;
                    const auto meta=before.meta(q);
                    visit_wire_neighbors<false,true>(before,q,meta,[&](glm::ivec3 n){
                        if(!safe)return;
                        if(missing(n)){safe=false;return;}
                        const auto k=key_of(n);
                        if(!is_wire(read(n))||!m_nodes.count(k)||
                           !wire_linked(q,meta,n,before.meta(n),read))return;
                        auto& slot=component_index[component_slot(k)];
                        if(slot.vertex==unassigned){
                            if(verts.size()>=component_limit){safe=false;return;}
                            slot={k,static_cast<uint16_t>(verts.size()),0};
                            verts.push_back({n,0});
                        }
                        if(edges.size()==no_edge){safe=false;return;}
                        auto& vertex=verts[slot.vertex];
                        edges.push_back({static_cast<uint16_t>(i),vertex.inbound});
                        vertex.inbound=static_cast<uint16_t>(edges.size()-1);
                    });
                    if(!safe)return false;
                }
                for(int power=15;power>1;--power){
                    const auto next=static_cast<uint8_t>(power-1);
                    for(const auto i:power_fronts[power]){
                        if(verts[i].power!=power)continue;
                        for(auto edge=verts[i].inbound;edge!=no_edge;edge=edges[edge].next){
                            const auto n=edges[edge].from;
                            if(verts[n].power<next){verts[n].power=next;power_fronts[next].push_back(n);}
                        }
                    }
                }
                for(auto& slot:component_index)
                    if(slot.vertex!=unassigned)slot.power=verts[slot.vertex].power;
                return true;
            };
            if(component())return component_index[component_slot(terminal_key)].power<threshold;
            std::vector<Component_Slot>().swap(component_index);
        }
        const auto check=[&](){
            Wave_Visits checked{terminal,{}};
            std::vector<Hop> search{{terminal,15}};
            for(size_t i=0;i<search.size();++i){
                const auto [q,remaining]=search[i];
                const int limit=15-remaining+threshold-1;
                const auto [seed,complete]=inspect(q,limit);
                if(seed>limit)return false;
                if(!complete)return false;
                if(remaining<=threshold)continue;
                bool unknown=false;
                const auto meta=before.meta(q);
                visit_wire_neighbors<false,true>(before,q,meta,[&](glm::ivec3 n){
                    if(missing(n)){unknown=true;return;}
                    const auto k=key_of(n);
                    if(checked.contains(n,search)||!is_wire(read(n))||!m_nodes.count(k)||
                       !wire_linked(q,meta,n,before.meta(n),read))return;
                    checked.push(n,static_cast<uint8_t>(remaining-1),search);
                });
                if(unknown)return false;
            }
            return true;
        };
        const bool off=check();
        before_power_cache.emplace(std::pair{terminal_key,threshold},off);
        return off;
    };
    std::map<Copper_Logic_Key,bool> before_conductor_cache;
    const auto conductor_off_before=[&](glm::ivec3 solid){
        const auto key=key_of(solid);
        if(const auto it=before_conductor_cache.find(key);it!=before_conductor_cache.end())return it->second;
        bool quiet=true;
        {
            prepare_before();
            const Sim before{*without_source,{},&m_piston_moving_destinations,nullptr,
                             active_signal_chests(),&source};
            for(const auto& d:kDirs){
                const auto q=solid+d;
                if(q.y>=Config::world_min_y&&q.y<=Config::world_max_y&&!reads.loaded(q.x,q.y,q.z)){
                    quiet=false;break;
                }
                const auto b=before.type(q);
                if((is_wire(b)&&before.wire_points(q,solid)&&!known_below_before(q,solid))||
                   (active_source(b)&&strong_emit(b,before.meta(q),q,solid)>0)){
                    quiet=false;break;
                }
            }
        }
        before_conductor_cache.emplace(key,quiet);
        return quiet;
    };
    struct Rise {
        Copper_Logic_Key source,target;
        uint8_t level;
        bool repeater;
    };
    std::vector<Rise> rises;
    std::set<std::pair<Copper_Logic_Key,Copper_Logic_Key>> relayed_devices;
    std::set<Copper_Logic_Key> scheduled_receivers;
    const auto capture_rear=[&](glm::ivec3 incoming,glm::ivec3 repeater,uint8_t level){
        const auto key=key_of(repeater);
        if(!m_diode_nodes.count(key)||type(repeater)!=Block_Types::Repeater||
           scheduled_receivers.count(key))return;
        const auto out=facing_offset(edit.meta(repeater));
        if(repeater-out!=incoming||repeater_locked_at(edit,repeater,out))return;
        scheduled_receivers.insert(key);
        rises.push_back({key_of(incoming),key,level,true});
    };
    // Preserve the edit sequence when a wire reaches a piston before the
    // steady-state solver. Execution still samples the live world.
    const auto piston_input=[&](Block_Types live,glm::ivec3 p,glm::ivec3 from){
        return (live==Block_Types::Piston||live==Block_Types::Sticky_Piston)&&
               p+Copper_Automation::direction(edit.meta(p))!=from;
    };
    const auto needs_fall=[&](const Mechanism_Snapshot& old,unsigned face,const Copper_Logic_Key& key){
        if(!reconstruct_before)return false;
        if(Copper_Automation::actuator(old.type))
            return (old.actuator_faces&(1u<<face))!=0;
        return (Memory_Lantern::is(old.type)||sound_receiver(old.type))&&
               (old.neighbors[face]>0||m_neighbor_wakes.count(key));
    };
    // A passive relay ends here. Never recurse into another solid. Chest
    // support already samples repeaters on both opening and closing.
    const auto relay_to_devices=[&](glm::ivec3 target,uint8_t level,bool chest_support){
        const auto target_key=key_of(target);
        if(!chest_support&&!m_diode_nodes.empty())for(const auto& horizontal:Copper_Wire_Topology::cardinal)
            capture_rear(target,target+horizontal,level);
        for(unsigned d=0;d<6;++d){
            const auto device=target+k_neighbor_change_order[d];
            const auto device_key=key_of(device);
            capture_consumer(device,type(device));
            const auto entry=m_mechanism_snapshots.find(device_key);
            if(entry==m_mechanism_snapshots.end())continue;
            const auto live=type(device);
            const auto remembered=entry->second.type;
            const bool responds=copper_lamp(remembered)?copper_lamp(live):
                Memory_Lantern::is(remembered)?Memory_Lantern::is(live):
                live==remembered&&(Copper_Automation::actuator(live)||live==Block_Types::Bell||piston_input(live,device,target));
            if(!responds||!relayed_devices.emplace(target_key,device_key).second)continue;
            if(needs_fall(entry->second,d,device_key)&&conductor_off_before(target))
                record_neighbor_sample(target_key,device_key,0);
            rises.push_back({target_key,device_key,level,false});
        }
    };
    if(relay)relay_to_devices(support,static_cast<uint8_t>(strong),t==Block_Types::Signal_Chest);
    for(size_t i=0;i<frontier.size();++i){
        const auto [p,level]=frontier[i];
        const auto meta=edit.meta(p);
        for(unsigned face=0;face<6;++face){
            const auto target=p+k_neighbor_change_order[face];
            const auto target_key=key_of(target);
            // Observers read the wire's state, including sides to which
            // the wire emits no power. A transient rise can disappear
            // before the steady solver ever sees a difference.
            if(!m_observed_state.empty()&&type(target)==Block_Types::Observer){
                const auto it=m_observed_state.find(target_key);
                if(it!=m_observed_state.end()&&it->second.watched==key_of(p)&&
                   !m_observer_wakes.count(target_key)){
                    const auto old=it->second.value>>24u;
                    if(level>old||(reconstruct_before&&old>0&&
                       known_below_before(p,support_of(p,Block_Types::Copper_Wire,meta),level))){
                        m_observer_wakes.emplace(target_key,m_event_sequence);
                        ++m_event_sequence;
                    }
                }
            }
            const auto snapshot=m_mechanism_snapshots.find(target_key);
            if(snapshot==m_mechanism_snapshots.end()){
                if(!m_diode_nodes.empty()&&m_diode_nodes.count(target_key)&&type(target)==Block_Types::Repeater){
                    if(edit.wire_points(p,target))capture_rear(p,target,level);
                    continue;
                }
                const auto coupled=type(target);
                if(coupled!=Block_Types::Air&&!is_wire(coupled)){
                    const auto shape=get_block_props(coupled).shape;
                    if(coupled==Block_Types::Dynamite||Copper_Gates::single(shape)||shape==Block_Shape::Door){
                        if(edit.wire_points(p,target))capture_consumer(target,coupled);
                        continue;
                    }
                }
                if(!conductor(coupled)||active_source(coupled)||!edit.wire_points(p,target))continue;
                relay_to_devices(target,level,false);
                continue;
            }
            const auto remembered=snapshot->second.type;
            const auto live=type(target);
            const bool receiver=copper_lamp(remembered)?copper_lamp(live):
                Memory_Lantern::is(remembered)?Memory_Lantern::is(live):
                live==remembered&&(Copper_Automation::actuator(live)||sound_receiver(live)||piston_input(live,target,p));
            if(!receiver||!edit.wire_points(p,target))continue;
            // В порядке NC направление от провода к приёмнику обратное
            // индексу kDirs от приёмника к тому же проводу.
            if(needs_fall(snapshot->second,face,target_key)&&known_below_before(p,target))
                record_neighbor_sample(key_of(p),target_key,0);
            rises.push_back({key_of(p),target_key,level,false});
        }
        if(level<=1)continue;
        visit_wire_neighbors<true>(edit,p,meta,[&](glm::ivec3 q){

            if(visits.contains(q,frontier)||!wire(q)||!wire_linked(p,meta,q,edit.meta(q),type))return;
            visits.push(q,static_cast<uint8_t>(level-1),frontier);
        });
    } 
    // A single wave may touch multiple faces or both halves. Check all
    // inputs in the world before the edit once per gate to distinguish
    // a second pulse from an extra source on an already powered gate.
    const auto gate_off_before=[&](glm::ivec3 p){
        prepare_before();
        const Sim prior{*without_source,{},&m_piston_moving_destinations,nullptr,
                        active_signal_chests(),&source};
        for(auto d:kDirs){
            const auto q=p+d;
            if(q.y>=Config::world_min_y&&q.y<=Config::world_max_y&&!reads.loaded(q.x,q.y,q.z))return false;
            const auto b=prior.type(q);
            if(is_wire(b)){
                if(!known_below_before(q,p))return false;
            }else if((active_source(b)&&emit(b,prior.meta(q),q,p)>0)||
                     (conductor(b)&&!conductor_off_before(q)))return false;
        }
        return true;
    };
    for(const auto& [k,live]:reached_gates){
        const auto p=pos_of(k);
        auto [it,fresh]=m_gate_rises.try_emplace(k,Gate_Input{live});
        if(it->second.type!=live){it->second=Gate_Input{live};continue;}
        if(!reconstruct_before||(fresh&&!(edit.meta(p)&Copper_Gates::power_bit)))continue;
        if(gate_off_before(p)&&(get_block_props(live).shape!=Block_Shape::Door||
           gate_off_before(p+glm::ivec3(0,1,0))))
            it->second.remaining+=fresh?1:2;
    }
    // Reconstruct the previous physical input state on every proven-off face
    // before publishing any new rise. Otherwise interleaving this wave's rise
    // with another face's old fall masks a genuine global low between pulses.
    for(const auto& edge:rises)
        record_neighbor_sample(edge.source,edge.target,edge.level,false,edge.repeater);
}

void Logic_Manager::notify_edited_block(glm::ivec3 pos, Block_Types source_type, uint8_t source_meta,
                                      const Input_At_Edit& qc,bool known_type,const World_Access* edit_world) {
    // Реальная правка публикует узел независимо от фонового поиска.
    // Постоянные источники и уведомления без снимка не тикают сами.
    if(!m_internal_world_write){
        if(known_type&&is_node(source_type))register_node(key_of(pos));
        if(known_type&&(copper_repeater(source_type)||source_type==Block_Types::Copper_Meter))
            m_diode_nodes.insert(key_of(pos));
        if(Echo_Sensor::sensor(source_type))m_echo_index.insert(key_of(pos));
        if(source_type==Block_Types::Copper_Cell||source_type==Block_Types::Record_Player){
            for(const auto& d:kDirs)m_direct_consumer_rechecks.insert(key_of(pos+d));
        }else{
            const auto shape=get_block_props(source_type).shape;
            if(source_type==Block_Types::Dynamite||Copper_Gates::single(shape))m_direct_consumer_rechecks.insert(key_of(pos));
            else if(shape==Block_Shape::Door)m_direct_consumer_rechecks.insert({pos.x,pos.y-((source_meta&8u)?1:0),pos.z});
        }
    }
    notify_change_internal(pos, source_type, source_meta, -1, 0, qc, edit_world);
}

void Logic_Manager::park_repeater_tick(const Copper_Logic_Key& key){
    const auto it=m_pending.find(key);
    if(it==m_pending.end()||!copper_repeater(it->second.target))return;
    m_parked_repeater_index.insert(key);
    m_parked_repeater_ticks.insert(m_pending.extract(it));
}

void Logic_Manager::park_pre_tick_repeater_input(const World_Access& world,glm::ivec3 p,
                                                    uint8_t before_meta){
    const auto k=key_of(p);
    if(m_parked_repeater_ticks.count(k)||m_pending.count(k)||!m_neighbor_wakes.count(k)||
       !world.loaded(p.x,p.y,p.z)||m_piston_moving_destinations.count(k))return;
    const auto rows=m_neighbor_delivery_chunks.find(Copper_Resident_Node_Index::chunk_of(k));
    if(rows==m_neighbor_delivery_chunks.end())return;
    const auto out=facing_offset(before_meta);
    const auto rear=key_of(p-out);
    const Neighbor_Delivery* input=nullptr;
    for(const auto i:rows->second){
        const auto& e=m_neighbor_deliveries[i];
        if(!e.consumed&&e.target==k&&e.source==rear&&e.direct_sample>0){input=&e;break;}
    }
    if(!input)return;
    const Sim edit{world,{},&m_piston_moving_destinations,nullptr,active_signal_chests()};
    if(!input->repeater_front){
        const glm::ivec3 side{-out.z,0,out.x};
        for(const auto q:{p+side,p-side})if(!world.loaded(q.x,q.y,q.z))return;
        if(repeater_locked_at(edit,p,out))return;
    }
    const auto forward=p+out;
    const auto t=edit.type(forward);
    const bool feeds=(copper_repeater(t)||t==Block_Types::Copper_Meter)&&facing_offset(edit.meta(forward))!=-out;
    // The next step is the edit's own tick, not one tick after it.
    // Reuse the ordered NC sequence after retiring the old receiver's rows.
    const Pending timer{2*repeater_delay(before_meta)+1,Block_Types::Repeater_On,feeds?-3:-1,input->sequence};
    m_parked_repeater_index.insert(k);
    try{m_parked_repeater_ticks.emplace(k,timer);}
    catch(...){m_parked_repeater_index.erase(k);throw;}
    discard_neighbor_samples(k);
}

void Logic_Manager::park_meter_tick(const Copper_Logic_Key& k){
    const auto due=m_meter_pending.find(k);
    if(due==m_meter_pending.end())return;
    m_parked_meter_index.insert(k);
    due->second.command_sample=-1;
    m_parked_meter_ticks.insert(m_meter_pending.extract(due));
}

void Logic_Manager::queue_pre_tick_meter(const World_Access& world,glm::ivec3 p,glm::ivec3 out,
                                         std::optional<uint64_t> earlier_sequence,int remaining){
    const auto k=key_of(p);
    if(m_parked_meter_ticks.count(k)||m_meter_pending.count(k))return;
    const Sim sim{world,{},&m_piston_moving_destinations,&m_wire_power,active_signal_chests()};
    const auto front=p+out;
    const auto t=sim.type(front);
    const bool feeds=(copper_repeater(t)||t==Block_Types::Copper_Meter)&&facing_offset(sim.meta(front))!=-out;
    // До фазы диодов текущий шаг ещё уменьшит счётчик; после неё — нет.
    const Pending timer{remaining,Block_Types::Copper_Meter,feeds?-1:0,earlier_sequence.value_or(m_event_sequence)};
    m_parked_meter_index.insert(k);
    try{m_parked_meter_ticks.emplace(k,timer);}
    catch(...){m_parked_meter_index.erase(k);throw;}
    if(!earlier_sequence)++m_event_sequence;
}

void Logic_Manager::open_signal_chest(const World_Access& world,std::optional<glm::ivec3> pos,
                                      std::optional<glm::ivec3> partner,unsigned viewers){
    const auto is_chest=[&](glm::ivec3 p){
        return world.loaded(p.x,p.y,p.z)&&world.type(p.x,p.y,p.z)==Block_Types::Signal_Chest;
    };
    std::array<glm::ivec3,2> next{};
    uint8_t count=0;
    if(viewers&&pos&&is_chest(*pos)){
        next[count++]=*pos;
        if(partner&&*partner!=*pos&&is_chest(*partner))next[count++]=*partner;
    }
    const uint8_t level=count?uint8_t(std::min(viewers,15u)):0;
    const auto previous_level=m_signal_chest_level;
    const auto before=m_signal_chests;
    const auto before_count=m_signal_chest_count;
    const auto had=[&](glm::ivec3 p){
        return std::find(before.begin(),before.begin()+before_count,p)!=before.begin()+before_count;
    };
    const auto has=[&](glm::ivec3 p){
        return std::find(next.begin(),next.begin()+count,p)!=next.begin()+count;
    };
    if(level==previous_level&&count==before_count&&std::all_of(next.begin(),next.begin()+count,had))return;
    m_signal_chests=next;
    m_signal_chest_count=count;
    m_signal_chest_level=level;
    // Сертификат провода не отражает состояние открытого интерфейса.
    m_wire_certificate.reset();
    const auto signal=[&](glm::ivec3 p,bool powered){
        if(!is_chest(p))return;
        const auto raw=world.meta(p.x,p.y,p.z);
        const auto on=static_cast<uint8_t>((raw&7u)|Block_Meta::active_bit|(level<<4u));
        const auto m=powered?on:raw;
        for(const auto& d:kDirs)m_direct_consumer_rechecks.insert(key_of(p+d));
        notify_change_internal(p,Block_Types::Signal_Chest,m,-1,0,
            [&](glm::ivec3 target,Block_Types expected,glm::ivec3 source,int& sample){return capture_mechanism_input(world,target,expected,source,sample);},
            &world,false); // Открытие не меняет видимое наблюдателю состояние блока.
        if(!m_diode_nodes.empty()){
            const glm::ivec3 support=p+glm::ivec3(0,-1,0);
            const Sim edit{world,{},&m_piston_moving_destinations,&m_wire_power,active_signal_chests()};
            if(conductor(edit.type(support)))for(const auto side:Copper_Wire_Topology::cardinal){
                const auto receiver=support+side;
                const auto key=key_of(receiver);
                if(!m_diode_nodes.count(key)||!copper_repeater(edit.type(receiver)))continue;
                const auto direction=facing_offset(edit.meta(receiver));
                if(receiver-direction!=support)continue;
                const int sample=edit.repeater_input(support,receiver);
                const bool front=powered&&sample>0&&!repeater_locked_at(edit,receiver,direction);
                // Передаём измеренный фронт с одной опоры, не изменение блока.
                record_neighbor_sample(key_of(support),key,sample,false,front);
            }
        }
        if(powered&&(!had(p)||level>previous_level)){
            const auto old=had(p)?uint8_t((raw&7u)|Block_Meta::active_bit|(previous_level<<4u)):raw;
            capture_source_wire_edges(world,p,Block_Types::Signal_Chest,on,Previous_Block{Block_Types::Signal_Chest,old});
        }
    };
    for(uint8_t i=0;i<before_count;++i)if(!has(before[i]))signal(before[i],false);
    for(uint8_t i=0;i<count;++i)if(!had(next[i])||level!=previous_level)signal(next[i],true);
}

void Logic_Manager::notify_chest_signal(const World_Access& world,glm::ivec3 chest){
    queue_container_meters(world,chest,3,m_wire_power);
}

void Logic_Manager::notify_chest_signal_between_ticks(const World_Access& world,glm::ivec3 chest){
    // The frame UI commits after the previous game tick, before the next
    // tick begins. There are two future diode passes, not the remaining
    // current pass plus two future passes used by in-tick owners.
    queue_container_meters(world,chest,2,m_wire_power);
}

Logic_Manager::Tripwire_Cut_Batch Logic_Manager::find_tripwire_cut(const World_Access& world,glm::ivec3 cut,uint8_t previous_meta) const{
    using namespace Copper_Tripwire;
    Tripwire_Cut_Batch batch;
    if(!(previous_meta&attached_bit))return batch;
    const auto read=[&](glm::ivec3 p)->std::optional<Cell>{
        if(!world.loaded(p.x,p.y,p.z))return std::nullopt;
        if(p==cut)return Cell{Kind::Line,previous_meta};
        const auto t=world.type(p.x,p.y,p.z);
        return Cell{t==Block_Types::Tension_Hook?Kind::Hook:
                    t==Block_Types::Tension_Thread?Kind::Line:Kind::Other,world.meta(p.x,p.y,p.z)};
    };
    const auto supported=[&](glm::ivec3 hook,uint8_t meta){
        const auto s=hook-direction(meta);
        return world.loaded(s.x,s.y,s.z)&&is_support(world.type(s.x,s.y,s.z));
    };
    for(const auto dir:{glm::ivec3(1,0,0),glm::ivec3(0,0,1)}){
        if(!(previous_meta&(dir.x?1u:2u)))continue;
        for(unsigned distance=1;distance<=max_string_cells;++distance){
            const auto start=at(cut,dir,-int(distance));
            const auto cell=read(start);
            if(!cell||cell->kind==Kind::Other)break;
            if(cell->kind==Kind::Line)continue;
            if(direction(cell->meta)!=dir||!(cell->meta&attached_bit)||!supported(start,cell->meta))break;
            const auto link=find(start,cell->meta,read);
            if(link.state!=Match::Attached||link.string_cells<distance)break;
            const auto far=read(link.far);
            if(!far||!(far->meta&attached_bit)||!supported(link.far,far->meta))break;
            batch.pulses[batch.count++]={key_of(start),uint8_t(cell->meta&facing_mask),m_logic_tick+sample_period};
            batch.pulses[batch.count++]={key_of(link.far),uint8_t(far->meta&facing_mask),m_logic_tick+sample_period};
            break;
        }
    }
    return batch;
}

void Logic_Manager::publish_tripwire_cuts(std::span<const Tripwire_Cut_Pulse> cuts){
    if(cuts.empty())return;
    m_tripwire_cut_pulses.reserve(m_tripwire_cut_pulses.size()+cuts.size());
    for(const auto& pulse:cuts){
        const auto at=std::lower_bound(m_tripwire_cut_pulses.begin(),m_tripwire_cut_pulses.end(),pulse.hook,
             [](const Tripwire_Cut_Pulse& p,const Copper_Logic_Key& k){return p.hook<k;});
        if(at!=m_tripwire_cut_pulses.end()&&at->hook==pulse.hook)*at=pulse;
        else m_tripwire_cut_pulses.insert(at,pulse);
    }
}

void Logic_Manager::notify_tripwire_cut(const World_Access& world,glm::ivec3 cut,uint8_t previous_meta){
    const auto found=find_tripwire_cut(world,cut,previous_meta);
    publish_tripwire_cuts({found.pulses.data(),found.count});
}

void Logic_Manager::queue_container_meters(const World_Access& world,glm::ivec3 source,int remaining,
                                       const std::map<Copper_Logic_Key,int>& wire_power){
    if(!world.container_signal)return;
    const Sim sim{world,{},&m_piston_moving_destinations,&wire_power,active_signal_chests()};
    const auto source_type=sim.type(source);
    if(!shared_chest_block(source_type)&&!Copper_Automation::actuator(source_type)&&
       source_type!=Block_Types::Hopper&&source_type!=Block_Types::Furnace&&
       source_type!=Block_Types::Alchemy_Station&&source_type!=Block_Types::Record_Player)return;
    // Проверяем только четыре соседних направления, максимум один сплошной блок.
    // Если сигнал вернётся к исходному до тика, первый срок не отменяется.
    for(const auto dir:{glm::ivec3{1,0,0},glm::ivec3{-1,0,0},glm::ivec3{0,0,1},glm::ivec3{0,0,-1}}){
        auto p=source+dir;
        if(conductor(sim.type(p))&&sim.type(p)!=Block_Types::Copper_Meter)p+=dir;
        if(sim.type(p)!=Block_Types::Copper_Meter)continue;
        const auto meta=sim.meta(p);
        if(facing_offset(meta)!=dir)continue;
        const auto k=key_of(p);
        if(m_parked_meter_ticks.count(k)||m_meter_pending.count(k))continue;
        if(meter_next_meta(sim,p,[&](auto key,uint8_t m){return echo_event(key,m);})!=meta)
            queue_pre_tick_meter(world,p,dir,std::nullopt,remaining);
    }
}

void Logic_Manager::park_pre_tick_meter_input(const World_Access& world,glm::ivec3 p,uint8_t meta){
    const auto k=key_of(p);
    const bool woke=m_neighbor_wakes.count(k)!=0;
    const bool analog=world.container_signal&&m_settled_meters.count(k);
    if(m_parked_meter_ticks.count(k)||(!woke&&!analog)||
       !world.loaded(p.x,p.y,p.z)||m_piston_moving_destinations.count(k))return;
    const auto out=facing_offset(meta);
    const auto back=p-out;
    const Sim edit{world,{},&m_piston_moving_destinations,&m_wire_power,active_signal_chests()};
    const glm::ivec3 side{-out.z,0,out.x};
    for(const auto q:{p+side,p-side}){
        if(!world.loaded(q.x,q.y,q.z)||edit.neighbor_power(q,p)>0)return;
    }
    std::optional<uint64_t> earlier_direct;
    if(woke&&edit.type(back)==Block_Types::Copper_Cell&&Copper_Meter::output(meta)!=15){
        const auto rows=m_neighbor_delivery_chunks.find(Copper_Resident_Node_Index::chunk_of(k));
        if(rows!=m_neighbor_delivery_chunks.end())for(size_t i:rows->second){
            const auto& event=m_neighbor_deliveries[i];
            if(event.consumed||event.target!=k||event.source!=key_of(back)||event.direct_sample!=15)continue;
            earlier_direct=event.sequence;
            break;
        }
    }
    if(!earlier_direct){
        if(!analog)return;
        const auto type=edit.type(back);
        if(type==Block_Types::Air)return;
        auto current=world.container_signal(back);
        if(!current&&conductor(type)&&edit.repeater_input(back,p)<15){
            const auto far=back-out;
            if(edit.type(far)!=Block_Types::Air)current=world.container_signal(far);
        }
        // Only a comparator that was sampled in sync is evidence of a new
        // inventory input, rather than a meter just placed at a held source.
        if(!current||std::clamp(*current,0,15)==Copper_Meter::output(meta))return;
    }
    queue_pre_tick_meter(world,p,out,earlier_direct);
    discard_neighbor_samples(k);
}

void Logic_Manager::revise_direct_receiver(const World_Access* world,glm::ivec3 p,Block_Types t,
                                          std::optional<Previous_Block> previous){
    if(m_internal_world_write)return;
    // Start watching immediately on a real placement. Discovery of an
    // existing chunk still takes a quiet baseline during the normal step.
    if(t==Block_Types::Observer&&world&&world->loaded(p.x,p.y,p.z)){
        const auto key=key_of(p);
        const auto watched=p+Copper_Automation::direction(world->meta(p.x,p.y,p.z));
        const auto old=m_observed_state.find(key);
        if(old==m_observed_state.end()||old->second.watched!=key_of(watched)||
           (previous&&previous->first!=Block_Types::Observer)){
            m_observer_wakes.erase(key);
            m_observed_state.erase(key);
            if(world->loaded(watched.x,watched.y,watched.z)){
                const Sim view{*world,{},&m_piston_moving_destinations,&m_wire_power,active_signal_chests()};
                const auto value=observer_input(view,watched);
                m_observed_state.emplace(key,Observer_Snapshot{key_of(watched),value});
            }
        }
    }else if(t!=Block_Types::Observer&&(!previous||previous->first==Block_Types::Observer)){
        const auto key=key_of(p);
        m_observer_wakes.erase(key);
        m_observed_state.erase(key);
        clear_observer_pulse(key);
    }
    if(!m_gate_rises.empty()){
        for(const auto q:{p,p-glm::ivec3{0,1,0}}){
            const auto it=m_gate_rises.find(key_of(q));
            if(it==m_gate_rises.end()||(q!=p&&get_block_props(it->second.type).shape!=Block_Shape::Door))continue;
            if(it->second.type!=t||(previous&&previous->first!=t))m_gate_rises.erase(it);
        }
    }
    if(!m_pending_ignitions.empty()&&(t!=Block_Types::Dynamite||(previous&&previous->first!=t)))
        m_pending_ignitions.erase(key_of(p));
    if(t!=Block_Types::Signal_Chest)for(uint8_t i=0;i<m_signal_chest_count;++i)
        if(p==m_signal_chests[i]){
            m_signal_chests[i]=m_signal_chests[--m_signal_chest_count];
            m_wire_certificate.reset();
            break;
        }
    if(previous&&previous->first==Block_Types::Copper_Meter&&t!=Block_Types::Copper_Meter){
        park_meter_tick(key_of(p));
        if(world)park_pre_tick_meter_input(*world,p,previous->second);
        m_settled_meters.erase(key_of(p));
    }else if(t==Block_Types::Copper_Meter&&previous&&previous->first!=t)
        m_settled_meters.erase(key_of(p));
    if(previous&&copper_repeater(previous->first)&&!copper_repeater(t)){
        park_repeater_tick(key_of(p));
        if(world&&previous->first==Block_Types::Repeater)
            park_pre_tick_repeater_input(*world,p,previous->second);
    }
    const auto after=direct_receiver_family(t);
    const auto before=previous?direct_receiver_family(previous->first):Block_Types::Air;
    if(previous&&before==Block_Types::Air&&after==Block_Types::Air)return;
    const auto key=key_of(p);
    const auto found=m_mechanism_snapshots.find(key);
    const auto found_type=found==m_mechanism_snapshots.end()?Block_Types::Air:found->second.type;
    const auto stored=direct_receiver_family(found_type);
    const bool prime_actuator=Copper_Automation::actuator(t)&&world&&
        (found==m_mechanism_snapshots.end()||found->second.type!=t||(previous&&previous->first!=t));
    if(!prime_actuator&&after==stored&&(!previous||before==after))return;
    const bool replacing_with_receiver=previous&&after!=Block_Types::Air&&before!=after;
    if(stored!=Block_Types::Air||(before!=Block_Types::Air&&before!=after)||
       (replacing_with_receiver&&m_neighbor_wakes.count(key))){
        // Ряд доставки относится к старому блоку в клетке. Убираем его
        // сразу, чтобы последующая установка в том же тике не приняла фронт.
        discard_neighbor_samples(key);
        if(stored!=Block_Types::Air)m_mechanism_snapshots.erase(key);
        if(stored==Block_Types::Copper_Lamp||before==Block_Types::Copper_Lamp){
            const auto deadline=m_pending.find(key);
            if(deadline!=m_pending.end()&&deadline->second.target==Block_Types::Copper_Lamp)m_pending.erase(deadline);
        }
    }
    if(prime_actuator&&world->loaded(p.x,p.y,p.z)){
        // В отличие от лампы, исполнительный механизм не принимает уже удерживаемый
        // сигнал за фронт установки. Создаём снимок, но не назначаем действие.
        // Ранее назначенный тик того же типа по этой клетке не отменяется.
        const Sim edit{*world,{},&m_piston_moving_destinations,&m_wire_power,active_signal_chests()};
        Mechanism_Snapshot snapshot;
        snapshot.type=t;snapshot.facing=edit.meta(p)&7u;snapshot.actuator_faces=64;
        for(size_t i=0;i<6;++i){
            const auto q=p+kDirs[i];
            const auto level=edit.neighbor_power(q,p);
            snapshot.direct=std::max(snapshot.direct,level);
            if(level>0)snapshot.actuator_faces|=static_cast<uint8_t>(1u<<i);
            if(world->loaded(q.x,q.y,q.z))
                snapshot.neighbors[i]=(uint64_t(1)<<63)|(uint64_t(edit.type(q))<<16)|
                    (uint64_t(edit.meta(q))<<8)|uint64_t(edit.wire_level(q));
        }
        if(Copper_Automation::actuator(found_type)&&found_type!=t)
            discard_neighbor_samples(key);
        m_mechanism_snapshots.insert_or_assign(key,snapshot);
        return;
    }
    if(after==Block_Types::Air||!world||!world->loaded(p.x,p.y,p.z))return;
    // Сразу создаём адрес приёмника, не ожидая первого опроса.
    // Первая положительная выборка тоже проходит через журнал, а не
    // зажигает блок во время callback. Не используем старый уровень провода.
    Mechanism_Snapshot snap;
    snap.type=after;
    m_mechanism_snapshots.insert_or_assign(key,snap);
    const Sim edit{*world,{},&m_piston_moving_destinations,nullptr,active_signal_chests()};
    for(const auto& d:k_neighbor_change_order){
        const auto source=p+d;
        const auto level=edit.neighbor_power(source,p);
        if(level>0)record_neighbor_sample(key_of(source),key,level);
    }
}

void Logic_Manager::discard_neighbor_samples(const Copper_Logic_Key& key){
    const auto rows=m_neighbor_delivery_chunks.find(Copper_Resident_Node_Index::chunk_of(key));
    if(rows!=m_neighbor_delivery_chunks.end())for(const auto i:rows->second)
        if(m_neighbor_deliveries[i].target==key)mark_neighbor_delivery_consumed(i);
    // Все строки уже сняты. Не оставляем отложенную очистку, которая
    // заблокировала бы сохранение между правкой и тиком.
    m_neighbor_wakes.erase(key);
    m_neighbor_wake_order.erase(key);
    m_neighbor_cleanup_targets.erase(key);
}
 
void Logic_Manager::record_neighbor_sample(const Copper_Logic_Key& source,const Copper_Logic_Key& key,int value,bool qc,bool repeater_front){
    // Prepare allocating index nodes before appending the delivery. A failed
    // direction can be retried without duplicating an already delivered row.
    decltype(m_neighbor_wakes) wakes;
    decltype(m_neighbor_wake_order) order;
    const uint64_t seq=m_event_sequence;
    if(!m_neighbor_wakes.count(key))wakes.insert(key);
    if(!m_neighbor_wake_order.count(key))order.emplace(key,seq);
    append_neighbor_delivery({source,key,seq,static_cast<int8_t>(value),qc,repeater_front});
    ++m_event_sequence;
    m_neighbor_wakes.merge(wakes);
    m_neighbor_wake_order.merge(order);
}

void Logic_Manager::append_neighbor_delivery(Neighbor_Delivery delivery) {
    const auto chunk=Copper_Resident_Node_Index::chunk_of(delivery.target);
    const size_t index=m_neighbor_deliveries.size();
    m_neighbor_deliveries.push_back(std::move(delivery));
    try {m_neighbor_delivery_chunks[chunk].push_back(index);}
    catch(...) {m_neighbor_deliveries.pop_back();throw;}
}

void Logic_Manager::clear_neighbor_wake(const Copper_Logic_Key& key) {
    // Reserve the cleanup record before removing the live wake.
    if(m_neighbor_wake_order.count(key))m_neighbor_cleanup_targets.insert(key);
    m_neighbor_wakes.erase(key);
    m_neighbor_wake_order.erase(key);
}

void Logic_Manager::rebuild_neighbor_delivery_index() {
    m_neighbor_delivery_chunks.clear();
    for(size_t i=0;i<m_neighbor_deliveries.size();++i)
        if(!m_neighbor_deliveries[i].consumed)
            m_neighbor_delivery_chunks[Copper_Resident_Node_Index::chunk_of(
                m_neighbor_deliveries[i].target)].push_back(i);
}

void Logic_Manager::mark_neighbor_delivery_consumed(size_t index) {
    auto& row=m_neighbor_deliveries[index];
    if(row.consumed)return;
    row.consumed=true;
    ++m_neighbor_delivery_tombstones;
    if(m_nc_compaction_active && row.compacted_position!=std::numeric_limits<size_t>::max()){
        // This row was already copied into the next generation. The original
        // can still be consumed later, before the generation is published.
        auto& copy=m_nc_compaction_entries[row.compacted_position];
        if(!copy.consumed){copy.consumed=true;++m_nc_compaction_tombstones;}
    }
}

void Logic_Manager::advance_neighbor_compaction() {
    // Free at most 64 retired chunk-index nodes per tick. Destruction of a
    // huge old std::map must not become a second O(world) frame spike.
    for(size_t i=0;i<64&&!m_nc_retired_chunks.empty();++i)
        m_nc_retired_chunks.erase(m_nc_retired_chunks.begin());
    if(!m_nc_compaction_active){
        if(m_neighbor_delivery_tombstones<=1024 ||
           m_neighbor_delivery_tombstones<m_neighbor_deliveries.size()/2)return;
        // The scratch vector is retained and reused, avoiding a fresh large
        // allocation on the next compaction cycle.
        m_nc_compaction_entries.clear();
        m_nc_compaction_chunks.clear();
        m_nc_compaction_cursor=0;
        m_nc_compaction_tombstones=0;
        m_nc_compaction_active=true;
    }
    constexpr size_t k_max_rows_per_tick=512;
    size_t visits=0;
    while(visits++<k_max_rows_per_tick &&
          m_nc_compaction_cursor<m_neighbor_deliveries.size()){
        const size_t original_index=m_nc_compaction_cursor;
        ++m_nc_compaction_scanned_last_step;
        auto& row=m_neighbor_deliveries[original_index];
        if(row.consumed){++m_nc_compaction_cursor;continue;}
        const size_t staged_index=m_nc_compaction_entries.size();
        m_nc_compaction_entries.push_back(row);
        m_nc_compaction_entries.back().compacted_position=std::numeric_limits<size_t>::max();
        const auto chunk=Copper_Resident_Node_Index::chunk_of(row.target);
        try {m_nc_compaction_chunks[chunk].push_back(staged_index);}
        catch(...) {m_nc_compaction_entries.pop_back();throw;}
        row.compacted_position=staged_index;
        ++m_nc_compaction_cursor;
    }
    if(m_nc_compaction_cursor!=m_neighbor_deliveries.size())return;
    // Commit only at the end of a complete tick: neither piston block events
    // nor diode delivery iterators can hold physical journal indices now.
    m_neighbor_deliveries.swap(m_nc_compaction_entries);
    m_neighbor_delivery_chunks.swap(m_nc_compaction_chunks);
    m_neighbor_delivery_tombstones=m_nc_compaction_tombstones;
    m_nc_compaction_active=false;
    // Keep the retired index alive and reclaim it gradually. There can only
    // be one retired map, so don't begin a second compaction until it drains.
    m_nc_retired_chunks.swap(m_nc_compaction_chunks);
}

void Logic_Manager::compact_consumed_deliveries() {
    // Logical consumption happens this tick; persistence must never contain
    // deliveries which have already reached an active mechanism.
    // For isolated edits, keep the old direct path: one small recipient must
    // not allocate an additional per-chunk batch index just to mark one NC.
    if(m_neighbor_cleanup_targets.size()<8){
        for(const auto& target:m_neighbor_cleanup_targets){
            const auto chunk=Copper_Resident_Node_Index::chunk_of(target);
            const auto by_chunk=m_neighbor_delivery_chunks.find(chunk);
            if(by_chunk==m_neighbor_delivery_chunks.end())continue;
            const auto first=m_neighbor_wake_order.find(target);
            for(size_t i:by_chunk->second){
                ++m_nc_cleanup_scanned_last_step;
                const auto& e=m_neighbor_deliveries[i];
                if(e.consumed||e.target!=target)continue;
                if(first==m_neighbor_wake_order.end()||e.sequence<first->second)
                    mark_neighbor_delivery_consumed(i);
            }
        }
        m_neighbor_cleanup_targets.clear();
    }else{
        // Group recipients by chunk before scanning the NC journal. Multiple
        // recipients in the same resident chunk used to rescan the SAME indexed
        // vector once per recipient (O(recipients * deliveries)). This becomes
        // quadratic for dense repeater/observer arrays. Each journal offset is
        // now visited at most once per chunk; the sorted recipient list preserves
        // exact per-target cancellation semantics and the original FIFO sequence.
        std::map<Copper_Logic_Key,std::vector<Copper_Logic_Key>> cleanup_by_chunk;
        for(const auto& target:m_neighbor_cleanup_targets)
            cleanup_by_chunk[Copper_Resident_Node_Index::chunk_of(target)].push_back(target);
        for(const auto& [chunk,recipients]:cleanup_by_chunk) {
            const auto by_chunk=m_neighbor_delivery_chunks.find(chunk);
            if(by_chunk==m_neighbor_delivery_chunks.end())continue;
            // Recipients are sorted because m_neighbor_cleanup_targets is a set.
            for(size_t i:by_chunk->second) {
                ++m_nc_cleanup_scanned_last_step;
                const auto& e=m_neighbor_deliveries[i];
                if(e.consumed||!std::binary_search(recipients.begin(),recipients.end(),e.target))continue;
                const auto first=m_neighbor_wake_order.find(e.target);
                if(first==m_neighbor_wake_order.end()||e.sequence<first->second)
                    mark_neighbor_delivery_consumed(i);
            }
        }
        m_neighbor_cleanup_targets.clear();
    }
    // Never abandon an earlier retired generation while it is still needed.
    // The worst-case work of a complete vector/map rewrite is spread across
    // many ticks, without changing the order of live journal entries.
    if(!m_nc_retired_chunks.empty()&&!m_nc_compaction_active){
        for(size_t i=0;i<64&&!m_nc_retired_chunks.empty();++i)
            m_nc_retired_chunks.erase(m_nc_retired_chunks.begin());
        return;
    }
    advance_neighbor_compaction();
}

void Logic_Manager::notify_change_internal(glm::ivec3 pos, Block_Types source_type, uint8_t source_meta,
                                           int wire_level, uint8_t wire_connections,
                                           const Input_At_Edit& qc,const World_Access* edit_world,bool observe) {
    if(m_internal_world_write ||
       (m_mechanism_snapshots.empty()&&m_observed_state.empty()&&m_diode_nodes.empty()))return;
    for(unsigned direction=0;direction<6;++direction)
        notify_change_direction(pos,source_type,source_meta,wire_level,wire_connections,direction,qc,edit_world,observe);
}

void Logic_Manager::notify_change_direction(glm::ivec3 pos, Block_Types source_type,
        uint8_t source_meta,int wire_level,uint8_t wire_connections,unsigned direction,const Input_At_Edit& qc,const World_Access* edit_world,bool observe) {
    const auto source=key_of(pos);
    const auto& d=k_neighbor_change_order[direction];
    const auto key=key_of(pos+d);
    if(m_cosmetic_wire_receiver==key&&source_type==Block_Types::Copper_Wire&&wire_level<0)return;
    decltype(m_observer_wakes) observers;
    const auto observer=m_observed_state.find(key);
    if(observe&&observer!=m_observed_state.end()&&observer->second.watched==source&&
       !m_observer_wakes.count(key))observers.emplace(key,m_event_sequence);
    const auto mechanism=m_mechanism_snapshots.find(key);
    if(mechanism!=m_mechanism_snapshots.end()||m_diode_nodes.count(key)){
        int sample=-1;
        if(is_wire(source_type) && wire_level>=0)
            sample=(wire_connections&(1u<<direction))?wire_level:0;
        else if(!is_wire(source_type)&&(!conductor(source_type)||source_type==Block_Types::Copper_Cell||source_type==Block_Types::Record_Player||source_type==Block_Types::Signal_Target||Echo_Sensor::sensor(source_type)))
            sample=emit(source_type,source_meta,pos,pos+d);
        const bool captured_qc=qc&&mechanism!=m_mechanism_snapshots.end()&&
            (Copper_Automation::actuator(mechanism->second.type)||
             mechanism->second.type==Block_Types::Piston||mechanism->second.type==Block_Types::Sticky_Piston)&&qc(pos+d,mechanism->second.type,pos,sample);
        bool repeater_front=false;
        if(sample>0&&edit_world&&m_diode_nodes.count(key)){
            const auto target=pos+d;
            const Sim edit{*edit_world,{},&m_piston_moving_destinations,nullptr,active_signal_chests()};
            if(edit.type(target)==Block_Types::Repeater){
                const auto out=facing_offset(edit.meta(target));
                if(target-out==pos){
                    if(repeater_locked_at(edit,target,out))sample=0;
                    else repeater_front=true;
                }
            }
        }
        record_neighbor_sample(source,key,sample,captured_qc,repeater_front);
    }
    if(!observers.empty())observers.begin()->second=m_event_sequence++;
    m_observer_wakes.merge(observers);
}

bool Logic_Manager::resume_piston_effects() noexcept {
    if(!m_piston_effects)return true;
    auto& j=*m_piston_effects;
    try {
        while(j.edit<j.edits.size()){
            const auto& e=j.edits[j.edit];
            // Occupancy is committed atomically, but a travelling payload is not
            // yet an installed power source. A raw positive NC here would start
            // a neighbouring repeater before Sim::type exposes the landed block.
            const bool moving=is_moving_piston_block(e.pos);
            while(j.direction<6){
                notify_change_direction(e.pos,moving?Block_Types::Air:e.type,moving?0:e.meta,
                                        -1,0,static_cast<unsigned>(j.direction));
                ++j.direction;
            }
            j.direction=0;++j.edit;
        }
        while(j.relocation<j.relocated_sources.size()){
            const auto src=j.relocated_sources[j.relocation];
            const auto dst=src+j.motion;
            for(const auto& p:{src,dst}){
                const auto k=key_of(p);m_relocated.insert(k);
                clear_neighbor_wake(k);
                m_diode_nodes.erase(k);
                m_pending.erase(k);m_presence_recheck.erase(k);clear_button_pulse(k);m_observed_state.erase(k);m_observer_wakes.erase(k);
                clear_observer_pulse(k);clear_actuator_tick(k);m_meter_pending.erase(k);m_settled_meters.erase(k);
                m_mechanism_snapshots.erase(k);m_retry_pistons.erase(k);m_short_retractions.erase(k);
            }
            m_retrack.push_back(dst);
            ++j.relocation;
        }
        m_piston_effects.reset();return true;
    }catch(const std::bad_alloc&){return false;}
}

bool Logic_Manager::flush_piston_effects() noexcept {
    if(!resume_piston_effects())return false;
    try {
        for(const auto& p:m_retrack)track(p);
        if(!m_neighbor_cleanup_targets.empty())compact_consumed_deliveries();
        m_retrack.clear();return true;
    }catch(const std::bad_alloc&){return false;}
}

void Logic_Manager::register_node(const Copper_Logic_Key& key) {
    if(m_nodes.insert(key).second){
        try {m_resident_node_index.insert(key);}
        catch(...) {m_nodes.erase(key);throw;}
        ++m_node_registration_generation;
    }
}

void Logic_Manager::gather_resident_nodes(const World_Access& world,
                                          std::vector<Copper_Logic_Key>& result) const {
    if(world.for_each_loaded_chunk){
        m_resident_node_index.gather(
            [&](const auto& visit) {
                world.for_each_loaded_chunk([&](glm::ivec3 chunk){visit(key_of(chunk));});
            },
            [&](const Copper_Logic_Key& key){return world.loaded(key[0],key[1],key[2]);},result);
    }else{
        result.clear();
        for(const auto& key:m_nodes)
            if(world.loaded(key[0],key[1],key[2]))result.push_back(key);
    }
}

void Logic_Manager::track(glm::ivec3 pos) {
    register_node(key_of(pos));
}

bool Logic_Manager::eligible_player_repeater_input(const World_Access& world,glm::ivec3 pos,uint8_t meta) const{
    const auto k=key_of(pos);
    if(m_internal_world_write||m_command_edit_target==k||m_pending.count(k)||m_parked_repeater_ticks.count(k))return false;
    const auto settled=[&](glm::ivec3 p){
        return world.loaded(p.x,p.y,p.z)&&!m_piston_reserved.count(key_of(p))&&
               !m_piston_moving_destinations.count(key_of(p));
    };
    const Sim sim{world,{},&m_piston_moving_destinations,&m_wire_power,active_signal_chests()};
    const auto out=facing_offset(meta),rear=pos-out;
    const glm::ivec3 side{-out.z,0,out.x};
    return settled(pos)&&settled(rear)&&settled(pos+out)&&settled(pos+side)&&settled(pos-side)&&
           settled(pos-glm::ivec3(0,1,0))&&has_support_for(world,pos,Block_Types::Repeater,meta)&&
           held_direct_repeater(sim,pos,meta);
}

bool Logic_Manager::apply_player_repeater_edit(const World_Access& world,glm::ivec3 p,uint8_t meta,
                                               const std::function<bool()>& commit){
    // Only the exact real item transaction can identify its own local
    // geometry echo. Never rewrite a previously scheduled event.
    const auto k=key_of(p);
    const auto d=facing_offset(meta),front=p+d;
    bool quiet_dot=eligible_player_repeater_input(world,p,meta)&&world.type(p.x,p.y,p.z)==Block_Types::Air;
    const auto settled=[&](glm::ivec3 q){
        return world.loaded(q.x,q.y,q.z)&&!m_piston_reserved.count(key_of(q))&&
               !m_piston_moving_destinations.count(key_of(q));
    };
    const Sim sim{world,{},&m_piston_moving_destinations,&m_wire_power,active_signal_chests()};
    if(quiet_dot){
        const auto raw=sim.meta(front);
        quiet_dot=sim.type(front)==Block_Types::Copper_Wire&&!(raw&7u)&&
            (raw&Copper_Wire_Topology::dot_bit)&&sim.wire_level(front)==0;
    }
    if(quiet_dot)for(const auto offset:kDirs){
        const auto q=front+offset;
        if(!settled(q)){quiet_dot=false;break;}
        const auto t=sim.type(q);
        if(t!=Block_Types::Air&&t!=Block_Types::Stone){quiet_dot=false;break;}
        if(conductor(t))for(const auto delta:kDirs)if(!settled(q+delta))quiet_dot=false;
    }
    if(quiet_dot)for(const auto offset:Copper_Wire_Topology::cardinal){
        for(int dy:{-1,0,1})if(!settled(front+offset+glm::ivec3(0,dy,0)))quiet_dot=false;
        if(sim.floor_connection(front,offset))quiet_dot=false;
    }
    if(quiet_dot)quiet_dot=sim.wire_seed(front)==0;
    struct PhysicalScope {
        std::optional<Copper_Logic_Key>& target;std::optional<Copper_Logic_Key> previous;
        PhysicalScope(std::optional<Copper_Logic_Key>& t,std::optional<Copper_Logic_Key> k):target(t),previous(t){target=k;}
        ~PhysicalScope(){target=previous;}
    } scope(m_player_repeater_edit_target,quiet_dot?std::optional<Copper_Logic_Key>{k}:std::nullopt);
    // The strong block commit contract remains unchanged; no work after
    // commit can throw here. A deferred notification loses this transient
    // scope and takes the preexisting ordinary admission path.
    return commit();
}

void Logic_Manager::track_player_placement(const World_Access& world,glm::ivec3 pos){
    track(pos);
    if(!world.loaded(pos.x,pos.y,pos.z))return;
    // Transactional player placement uses the single-cell pair journal;
    // its block-change callback has no previous block. Copper_Placed
    // is emitted only after a successful item/block commit and delivered
    // before the logic step. In a settled direct-input installation,
    // Java's item placement queues one NORMAL-priority block tick,
    // independently of the repeater's configured delay. The upcoming
    // step is that first future tick. Do not emit power in this callback.
    const auto t=world.type(pos.x,pos.y,pos.z);
    if(t!=Block_Types::Repeater)return;
    const auto k=key_of(pos);
    if(eligible_player_repeater_input(world,pos,world.meta(pos.x,pos.y,pos.z))){
        // Placement's deadline is NORMAL even if it faces another
        // diode. The ordinary due-event code rechecks the real lock,
        // current orientation, and current input before executing.
        m_pending.emplace(k,Pending{1,Block_Types::Repeater_On,0,m_event_sequence++});
        return;
    }
    // Unknown or indirect geometries retain the previous native path.
    admit_repeater_installation(world,pos,t);
}

bool Logic_Manager::arrival_candidate(Block_Types type) {
    const auto shape=get_block_props(type).shape;
    return is_node(type)||type==Block_Types::Dynamite||shape==Block_Shape::Door||Copper_Gates::single(shape);
}

void Logic_Manager::discover_resident_block(glm::ivec3 p,Block_Types type,uint8_t meta) {
    const auto shape=get_block_props(type).shape;
    if(type==Block_Types::Dynamite||Copper_Gates::single(shape))m_direct_consumer_rechecks.insert(key_of(p));
    else if(shape==Block_Shape::Door)
        m_direct_consumer_rechecks.insert(key_of(p-glm::ivec3(0,(meta&8u)?1:0,0)));
    if(!is_node(type))return;
    const auto k=key_of(p);
    register_node(k);
    // A saved button remains pressed only for its outstanding pulse.
    // Re-admission after a journal retry must not reset an existing timer.
    if((type==Block_Types::Button_Pressed||
        (shape==Block_Shape::Button&&(meta&Block_Meta::active_bit)!=0u))&&!m_pulses.count(k))
        set_button_pulse(k,button_duration(type));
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
                if(t==Cauldron_Logic::block&&world.observe_cauldron)world.observe_cauldron({x,y,z});
                if(arrival_candidate(t))discover_resident_block({x,y,z},t,world.meta(x,y,z));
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

std::set<Copper_Logic_Key> Logic_Manager::advance_piston_motions(
        const World_Access& world,Landed_Piston_Cells& landed_cells,
        std::vector<Copper_Logic_Key>& observer_landings){
    m_just_landed_observers.clear();
    std::set<Copper_Logic_Key> finishing_loaded_extensions;
    const auto release=[this](const Piston_Motion_State& state){
        for(const auto& cell:state.reserved)m_piston_reserved.erase(cell);
        for(size_t i=0;i+1<state.sources.size();++i)
            m_piston_moving_destinations.erase(key_of(state.sources[i].pos+state.direction));
    };
    for(auto it=m_piston_motions.begin();it!=m_piston_motions.end();){
        // Live and restored moves must use the same clock. Keep the whole
        // reservation until every affected chunk is available again.
        bool ready=true;
        for(const auto& cell:it->second.reserved){
            const auto p=pos_of(cell);
            if(!world.loaded(p.x,p.y,p.z)){ready=false;break;}
        }
        if(!ready){m_restored_motions.insert(it->first);++it;continue;}
        if(m_restored_motions.count(it->first)){
            const auto& state=it->second;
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
        // Неактивный наблюдатель замечает новое место по окончании хода.
        // Активный теряет старый импульс в пути и не запускает новый от
        // самого перемещения. Здесь важен meta источника, а не очищенный meta
        // конечного блока: он сохраняется вместе с незавершённым ходом.
        for(size_t i=0;i+1<state.sources.size();++i){
            const auto& source=state.sources[i];
            if(source.type==Block_Types::Observer&&!(source.meta&Block_Meta::active_bit))
                m_just_landed_observers.insert(key_of(source.pos+state.direction));
            if(source.type==Block_Types::Copper_Cell)
                for(const auto& d:kDirs)m_direct_consumer_rechecks.insert(key_of(source.pos+state.direction+d));
            else if(source.type==Block_Types::Dynamite)
                m_direct_consumer_rechecks.insert(key_of(source.pos+state.direction));
        }
        // Java block events see moving-piston destinations until the end of
        // the landing tick. This engine commits final cells at motion start;
        // keep an intra-tick foreign-piston barrier without holding the owner
        // back from its normal (potentially short) retraction.
        for(const auto& source:state.sources){
            const auto target=key_of(source.pos+state.direction);
            landed_cells.emplace(target,it->first);
            if(!m_observed_state.empty())observer_landings.push_back(target);
        }
        release(state);
        it=m_piston_motions.erase(it);
    }
    return finishing_loaded_extensions;
}

// Collect the complete move before writing. The 12-block rule counts the entire
// connected load, not each branch. No read of an unloaded cell may generate terrain.
bool Logic_Manager::piston_set(const World_Access& world, glm::ivec3 pos,
                               Block_Types type, uint8_t meta, bool extend, bool& busy,
                               const Landed_Piston_Cells& landed_cells,bool drop_load) {
    busy=false;
    if(m_piston_effects){busy=true;return false;}
    const auto dir=Copper_Automation::direction(meta);
    const auto front=pos+dir;
    auto loaded=[&](glm::ivec3 p){return world.loaded(p.x,p.y,p.z);};
    auto read=[&](glm::ivec3 p){return world.type(p.x,p.y,p.z);};
    auto metadata=[&](glm::ivec3 p){return world.meta(p.x,p.y,p.z);};
    auto reserved=[&](glm::ivec3 p){
        const auto k=key_of(p);
        if(m_piston_reserved.count(k))return true;
        const auto landed=landed_cells.find(k);
        return landed!=landed_cells.end()&&landed->second!=key_of(pos);
    };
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
        return Cocoa_Pods::pod(t)||t==Block_Types::Torch||t==Block_Types::Tension_Thread||Pressure_Plate::is(t)||is_wire(t)||is_attached(t)||t==Block_Types::Repeater||
               t==Block_Types::Repeater_On||t==Block_Types::Copper_Meter;
    };
    auto movable=[&](Block_Types t,uint8_t m){
        const auto& p=get_block_props(t);
        const bool rail=Detector_Rail::track(t);
        if(t==Block_Types::Air||t==Block_Types::Obsidian||t==Block_Types::Piston_Head||
           t==Block_Types::Nether_Portal||t==Block_Types::End_Portal||t==Block_Types::End_Portal_Frame||
           t==Block_Types::End_Portal_Frame_Filled||p.unbreakable()||(!rail&&!p.is_solid)||p.state==Block_State::Liquid||
           p.shape==Block_Shape::Door||p.shape==Block_Shape::Bed||
           block_entity_type_for(t)!=Block_Entity_Type::None)return false;
        if(t==Block_Types::Piston||t==Block_Types::Sticky_Piston)return !(m&Block_Meta::active_bit);
        return rail||!is_node(t)||t==Block_Types::Observer||t==Block_Types::Copper_Resonator||
               t==Block_Types::Copper_Lamp||t==Block_Types::Copper_Lamp_On||
               t==Block_Types::Signal_Target||Memory_Lantern::is(t);
    };
    const auto sticky_material=[](Block_Types t){
        return t==Block_Types::Slime_Block||t==Block_Types::Amber_Resin;
    };
    auto add=[&](glm::ivec3 p,bool adhesive,Block_Types parent=Block_Types::Air,bool pull_root=false){
        if(p==pos)return adhesive;
        if(p.y<Config::world_min_y||p.y>Config::world_max_y)return adhesive;
        // A missing branch is unknown, not an immovable block. Retrying
        // preserves the loaded portion and the piston head as a single unit.
        if(!loaded(p)){busy=true;return false;}
        const auto t=read(p);
        // По прямой материалы могут толкать друг друга. Граница двух
        // разных липких материалов не расширяет груз через боковую грань.
        if(adhesive&&(Glazed_Tiles::push_only(t)||(sticky_material(t)&&t!=parent)))return true;
        // Glazed tiles can be pushed along a translation path, including by
        // another moving block, but cannot be the direct load of retraction.
        if(pull_root&&Glazed_Tiles::push_only(t))return false;
        if(reserved(p)){
            // An adhesive neighbor only matters if it actually contains a
            // movable block; the translation path always needs exclusive access.
            if(!adhesive||movable(t,metadata(p))){busy=true;return false;}
        }
        if(!extend&&p==front)return true; // own head will be removed
        if(t==Block_Types::Air)return true;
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
        possible=add(target,false,Block_Types::Air,true);
    }
    for(size_t i=0;possible&&i<count;++i){
        const auto p=load[i].pos;
        possible=add(p+motion,false);
        if(sticky_material(load[i].type)){
            // Порядок поиска липких соседей соответствует обходу ветвей
            // поршня в Java: -Y, +Y, -Z, +Z, -X, +X. Для уведомлений
            // об успешном толчке список перемещений обходится обратно.
            constexpr glm::ivec3 slime_scan[6] = {
                {0,-1,0}, {0,1,0}, {0,0,-1},
                {0,0,1}, {-1,0,0}, {1,0,0}
            };
            for(const auto& d:slime_scan)if(possible)possible=add(p+d,true,load[i].type);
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
    for(size_t i=0;i<count;++i){
        const auto& source=load[i];
        // В атомарной конечной записи уже нет старого импульса. Иначе он
        // просачивается в соседние NC сразу и на один тик после приземления.
        const uint8_t landed_meta=source.type==Block_Types::Observer
            ? uint8_t(source.meta&~Block_Meta::active_bit)
            : source.type==Block_Types::Signal_Target ? uint8_t(source.meta&~15u) : source.meta;
        put(source.pos+motion,source.type,landed_meta);
    }
    put(pos,type,extend?uint8_t(meta|Block_Meta::active_bit):uint8_t(meta&~Block_Meta::active_bit));
    std::array<bool,12> stay{};
    stay.fill(true);
    for(size_t i=0;i<count;++i){
        if(!Detector_Rail::track(load[i].type))continue;
        const auto destination=load[i].pos+motion;
        const auto below=destination+glm::ivec3(0,-1,0);
        const auto support=std::find_if(edits.begin(),edits.end(),[&](const auto& e){return e.pos==below;});
        Block_Types final_support=Block_Types::Air;
        if(support!=edits.end())final_support=support->type;
        else if(below.y>=Config::world_min_y&&below.y<=Config::world_max_y){
            if(!loaded(below)||reserved(below)){busy=true;return false;}
            final_support=read(below);
        }
        // Check the final transaction, including a platform that moves with
        // the track. Unsupported track drops once with the same batch.
        if(!is_support(final_support)){
            stay[i]=false;
            destroyed.push_back({destination,load[i].type,load[i].meta});
            put(destination,Block_Types::Air,0);
        }
    }
    std::vector<Tripwire_Cut_Pulse> piston_cuts;
    try{
        using namespace Copper_Tripwire;
        const auto final_at=[&](glm::ivec3 q)->std::pair<Block_Types,uint8_t>{
            const auto e=std::find_if(edits.begin(),edits.end(),[&](const auto& e){return e.pos==q;});
            return e!=edits.end()?std::pair{e->type,e->meta}:std::pair{read(q),metadata(q)};
        };
        const auto supports_hook=[](Block_Types type){
            return type!=Block_Types::Piston_Head&&is_support(type);
        };
        // Сдвинутая опора не считается перерезанной нитью. Сам крюк
        // выпадает в той же транзакции, не посылая сигнал дальней стороне.
        const size_t original_edits=edits.size();
        for(size_t i=0;i<original_edits;++i){
            const auto e=edits[i];
            if(supports_hook(e.type)||!supports_hook(read(e.pos)))continue;
            for(const auto& d:kDirs){
                const auto hp=e.pos+d;
                if(!loaded(hp)||read(hp)!=Block_Types::Tension_Hook)continue;
                const auto [kind,hm]=final_at(hp);
                if(kind!=Block_Types::Tension_Hook||hp-Copper_Tripwire::direction(hm)!=e.pos)continue;
                put(hp,Block_Types::Air,0);
                destroyed.push_back({hp,kind,hm});
            }
        }
        const auto valid_hook=[&](const auto& cut){
            const auto hp=pos_of(cut.hook);
            const auto [kind,hm]=final_at(hp);
            return kind==Block_Types::Tension_Hook&&(hm&facing_mask)==cut.facing&&
                   supports_hook(final_at(hp-Copper_Tripwire::direction(hm)).first);
        };
        for(const auto& e:destroyed){
            if(e.type!=Block_Types::Tension_Thread)continue;
            const auto cut=find_tripwire_cut(world,e.pos,e.meta);
            for(size_t i=0;i<cut.count;i+=2){
                auto first=cut.pulses[i],last=cut.pulses[i+1];
                if(!valid_hook(first)||!valid_hook(last))continue;
                // Метаданные крюков уже видны в этом тике после толчка.
                --first.last_tick;--last.last_tick;
                for(const auto& pulse:{first,last}){
                    const auto hp=pos_of(pulse.hook);
                    put(hp,Block_Types::Tension_Hook,hook_state(final_at(hp).second,true,true));
                    for(const auto& d:kDirs){
                        const auto lp=hp+d;
                        if(!loaded(lp))continue;
                        const auto [kind,lm]=final_at(lp);
                        if(kind==Block_Types::Copper_Lamp)put(lp,Block_Types::Copper_Lamp_On,lm);
                    }
                    piston_cuts.push_back(pulse);
                }
            }
        }
        if(!piston_cuts.empty())m_tripwire_cut_pulses.reserve(m_tripwire_cut_pulses.size()+piston_cuts.size());
    }catch(const std::bad_alloc&){busy=true;return false;}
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
    std::function<void()> commit_rail_carts;
    bool rail_rider_staged=false;
    if(world.piston_rail_carts){
        std::array<glm::ivec3,12> rails{};
        size_t moved_rails=0;
        for(size_t i=0;i<count;++i)if(stay[i]&&Detector_Rail::track(load[i].type))
            rails[moved_rails++]=load[i].pos;
        if(moved_rails&&!world.piston_rail_carts(edits,{rails.data(),moved_rails},motion,rail_rider_staged,commit_rail_carts)){
            busy=true;return false;
        }
    }
    std::function<void()> commit_drops;
    // Reserve the item vector before entity staging captures its element pointers.
    if(world.prepare_piston_drops&&!destroyed.empty()&&
       !world.prepare_piston_drops(destroyed,commit_drops)){busy=true;return false;}
    std::function<void()> commit_entities;
    if(world.piston_entities){
        std::vector<Piston_Entities::Moving_Cell> moving;moving.reserve(count+1);
        for(size_t i=0;i<count;++i)if(stay[i]&&!Detector_Rail::track(load[i].type))
            moving.push_back({load[i].pos,load[i].type==Block_Types::Slime_Block,
                              load[i].type==Block_Types::Amber_Resin});
        if(extend)moving.push_back({pos,false}); // head extends from base into front
        if(!moving.empty()&&!world.piston_entities(edits,moving,motion,rail_rider_staged,commit_entities))return false;
    } else if(world.piston_clearance&&!world.piston_clearance(edits,motion))return false;
    // Перемещение блока — событие даже при совпадении конечного типа и meta
    // со старым блоком (например, линия из одинакового камня). Одиночный writer
    // раньше пропускал такие NC, а пакетный путь — нет. Сначала записываем все
    // клетки с подавлением обратного callback, затем одинаково публикуем
    // обновления переноса для обоих путей. Другие обновления мира не затрагиваем.
    // Allocate motion bookkeeping before the world commits. Transfer nodes into
    // the live indices without allocation only after the writer accepts the batch.
    decltype(m_piston_motions) staged_motion;
    decltype(m_piston_reserved) staged_reserved;
    decltype(m_piston_moving_destinations) staged_destinations;
    Piston_Effects effects;
    try {
        effects.edits=edits;
        effects.motion=motion;
        for(size_t i=0;i<count;++i)if(is_node(load[i].type))effects.relocated_sources.push_back(load[i].pos);
        m_retrack.reserve(m_retrack.size()+effects.relocated_sources.size());
        const size_t needed=m_changed.size()+edits.size();
        if (needed>m_changed.capacity())
            m_changed.reserve(std::max(needed,m_changed.capacity()+m_changed.capacity()/2));
        Piston_Motion_State state{motion,extend,k_piston_motion_ticks,{}, {}};
        for(size_t i=0;i<count;++i)if(stay[i])state.sources.push_back(load[i]);
        state.sources.push_back({extend?pos:front,Block_Types::Piston_Head,uint8_t(meta&7u)});
        state.reserved.reserve(edits.size());
        for (const auto& e:edits) {
            const auto k=key_of(e.pos);
            state.reserved.push_back(k); staged_reserved.insert(k);
        }
        for(size_t i=0;i<count;++i)if(stay[i])staged_destinations.insert(key_of(load[i].pos+motion));
        staged_motion.emplace(key_of(pos),std::move(state));
    } catch (const std::bad_alloc&) { busy=true; return false; }
    const bool previous=m_internal_world_write;
    bool accepted=true;
    if (world.write_batch) {
        // The transactional writer suppresses only its own piston NC. It may
        // also resume an earlier furniture journal, whose NC must be delivered.
        accepted=world.write_batch(edits);
    } else {
        // Legacy single-cell adapter for isolated/custom worlds only.
        m_internal_world_write=true;
        try {
            for(const auto& e:edits)world.write(e.pos.x,e.pos.y,e.pos.z,e.type,e.meta);
        }catch(...){m_internal_world_write=previous;throw;}
        m_internal_world_write=previous;
    }
    if (!accepted) { busy=true; return false; }
    m_piston_motions.merge(staged_motion);
    m_piston_reserved.merge(staged_reserved);
    m_piston_moving_destinations.merge(staged_destinations);
    publish_tripwire_cuts(piston_cuts);
    m_piston_effects.emplace(std::move(effects));
    for(const auto& e:edits)m_changed.push_back(e.pos);
    // These commits hold live entity pointers and therefore must run in this
    // call, before any recoverable allocating NC work. Game callbacks are
    // prepared to be non-allocating. Legacy adapters retain their old contract.
    if(commit_entities)commit_entities();
    if(commit_rail_carts)commit_rail_carts();
    if(commit_drops)commit_drops();
    else if(world.piston_drop)for(const auto& e:destroyed)world.piston_drop(e);
    (void)resume_piston_effects();
    return true;
}

// The snapshot contains only CPU simulation state. Wire levels and render caches
// are derived from the resident blocks again, not trusted from the file.
void Logic_Manager::save(std::ostream& out) const {
    if(m_piston_effects||!m_retrack.empty()||!m_neighbor_cleanup_targets.empty()){
        out.setstate(std::ios::failbit);return;
    }
    auto key=[&](const Copper_Logic_Key& k){out<<k[0]<<' '<<k[1]<<' '<<k[2];};
    auto prefix=[&](char tag,const Copper_Logic_Key& k){out<<tag<<' ';key(k);};
    // The old representation remains byte-identical without a lamp timer.
    const bool has_lamp=std::ranges::any_of(m_pending,[](const auto& entry){
        return entry.second.target==Block_Types::Copper_Lamp;
    });
    const bool has_long_presence=std::ranges::any_of(m_presence_recheck,[](const auto& entry){
        return entry.second>k_detector_recheck_ticks;
    });
    const bool has_tuned_timer=std::ranges::any_of(m_presence_recheck,[](const auto& entry){
        return Echo_Sensor::tuned_timer_valid(entry.second);
    });
    const bool has_landing_event=std::ranges::any_of(m_echo_extended_events,[](const auto& entry){
        return entry.second==Echo_Sensor::land_frequency;
    });
    const bool has_gate_event=std::ranges::any_of(m_echo_extended_events,[](const auto& entry){
        return entry.second==Echo_Sensor::open_frequency||entry.second==Echo_Sensor::close_frequency;
    });
    const bool has_blast_event=std::ranges::any_of(m_echo_extended_events,[](const auto& entry){
        return entry.second==Echo_Sensor::blast_frequency;
    });
    const bool has_resonator_snapshot=std::ranges::any_of(m_mechanism_snapshots,[](const auto& entry){
        return entry.second.type==Block_Types::Copper_Resonator;
    });
    const bool has_actuator_faces=std::ranges::any_of(m_mechanism_snapshots,[](const auto& entry){
        return entry.second.actuator_faces!=0;
    });
    const bool has_actuator_qc=std::ranges::any_of(m_neighbor_deliveries,[](const auto& e){
        return !e.consumed&&e.actuator_qc;
    });
    const bool has_lamp_snapshot=std::ranges::any_of(m_mechanism_snapshots,[](const auto& entry){
        return copper_lamp(entry.second.type);
    });
    const bool has_unoccupied_actuator_key=std::ranges::any_of(m_actuators,[&](const auto& entry){
        return !m_nodes.count(entry.first);
    });
    const bool has_pre_tick_repeater=std::ranges::any_of(m_parked_repeater_ticks,
        [](const auto& entry){return entry.second.remaining>8;});
    const bool has_repeater_front=std::ranges::any_of(m_neighbor_deliveries,
        [](const auto& e){return !e.consumed&&e.repeater_front;});
    const auto active_cut=[&](const auto& p){return p.last_tick>m_logic_tick&&m_nodes.contains(p.hook);};
    const bool ordered_wakes=!m_observer_wakes.empty()||std::ranges::any_of(m_mechanism_snapshots,
        [](const auto& entry){return entry.second.type==Block_Types::Bell;});
    const bool gate_sequence=std::ranges::any_of(m_gate_rises,[](const auto& g){return g.second.remaining>1;});
    const bool command_meter=std::ranges::any_of(m_meter_pending,[](const auto& e){return e.second.command_sample>=0;});
    const int version=command_meter?30:gate_sequence?29:(!m_pending_ignitions.empty()||!m_gate_rises.empty())?28:ordered_wakes?27:std::ranges::any_of(m_tripwire_cut_pulses,active_cut)?26:
        !m_parked_meter_ticks.empty()?25:has_repeater_front?24:has_pre_tick_repeater?23:!m_parked_repeater_ticks.empty()?22:has_unoccupied_actuator_key?21:has_lamp_snapshot?20:has_actuator_qc?19:has_actuator_faces?18:has_resonator_snapshot?17:
        has_blast_event?16:has_gate_event?15:has_landing_event?14:!m_echo_extended_events.empty()?13:
        has_tuned_timer?12:has_long_presence?11:!m_presence_recheck.empty()?10:has_lamp?9:8;
    out<<"OC_COPPER "<<version<<' '<<m_event_sequence<<' '<<m_daylight_phase<<' '<<m_logic_tick<<'\n';
    for(const auto& [k,g]:m_gate_rises){
        prefix('G',k);out<<' '<<unsigned(g.type)<<'\n';
        // One line per additional edge bounds replay by the input size.
        for(size_t i=1;i<g.remaining;++i){prefix('g',k);out<<'\n';}
    }
    for(const auto& k:m_pending_ignitions){prefix('F',k);out<<'\n';}
    for(const auto& k:m_nodes){prefix('N',k);out<<'\n';}
    // Индекс спящих и выгруженных диодов нужен для повторных NC после загрузки.
    for(const auto& k:m_diode_nodes){prefix('I',k);out<<'\n';}
    // Сохраняем ненулевую мощность для сравнения с первым пересчётом после загрузки.
    // Эти значения не подменяют решение сети: оно всегда выполняется из блоков.
    for(const auto& [k,level]:m_wire_power)if(level>0){prefix('L',k);out<<' '<<level<<'\n';}
    auto pending=[&](char tag,const auto& map){for(const auto& [k,e]:map){prefix(tag,k);out<<' '<<e.remaining<<' '<<unsigned(e.target)<<' '<<e.priority<<' '<<e.sequence<<'\n';}};
    pending('D',m_pending);pending('M',m_meter_pending);pending('J',m_parked_repeater_ticks);pending('K',m_parked_meter_ticks);
    if(command_meter)for(const auto& [k,e]:m_meter_pending)if(e.command_sample>=0){
        prefix('H',k);out<<' '<<e.command_sample<<'\n';
    }
    for(const auto& [k,left]:m_presence_recheck){prefix('Y',k);out<<' '<<unsigned(left)<<'\n';}
    for(const auto& [k,kind]:m_echo_extended_events){prefix('Z',k);out<<' '<<unsigned(kind)<<'\n';}
    // Сохраняем порядок назначения кнопок: одинаковые сроки исполняются FIFO.
    for(const auto& [k,pulse]:m_pulses){prefix('B',k);out<<' '<<pulse.remaining<<' '<<pulse.sequence<<'\n';}
    // Наблюдатель участвует в общей очереди scheduled ticks с приоритетом 0.
    for(const auto& [k,pulse]:m_observer_pulse){
        prefix('O',k);out<<' '<<pulse.remaining<<' '<<pulse.sequence<<'\n';
    }
    // Record order carries FIFO across saves, including legacy A rows.
    std::vector<std::pair<uint64_t,Copper_Logic_Key>> actuator_order;
    for(const auto& [k,e]:m_actuators)actuator_order.emplace_back(e.sequence,k);
    std::sort(actuator_order.begin(),actuator_order.end());
    for(const auto& [seq,k]:actuator_order){
        const auto& e=m_actuators.at(k);
        prefix('A',k);out<<' '<<unsigned(e.type)<<' '<<e.remaining<<'\n';
    }
    auto keys=[&](char tag,const auto& set){for(const auto& k:set){prefix(tag,k);out<<'\n';}};
    keys('C',m_powered_doors);
    for(const auto& k:m_neighbor_wakes){prefix('W',k);out<<' '<<m_neighbor_wake_order.at(k)<<'\n';}
    for(const auto& e:m_neighbor_deliveries)if(!e.consumed){
        prefix('E',e.target);out<<' ';key(e.source);out<<' '<<e.sequence<<' '<<int(e.direct_sample);
        if(version>=19)out<<' '<<int(e.actuator_qc);
        if(version>=24)out<<' '<<int(e.repeater_front);
        out<<'\n';
    }
    for(const auto& [k,ticks]:m_torch_off_history){
        prefix('T',k);
        const auto it=m_torch_burn_until.find(k);
        const uint64_t until=it==m_torch_burn_until.end()?0u:it->second;
        out<<' '<<until<<' '<<ticks.size();
        for(uint64_t tick:ticks)out<<' '<<tick;
        out<<'\n';
    }
    for(const auto& [k,seq]:m_observer_wakes){prefix('V',k);out<<' '<<seq<<'\n';}
    keys('R',m_retry_pistons);keys('X',m_short_retractions);
    for(const auto& [k,e]:m_observed_state){prefix('Q',k);out<<' ';key(e.watched);out<<' '<<e.value<<'\n';}
    for(const auto& [k,e]:m_mechanism_snapshots){prefix('S',k);out<<' '<<unsigned(e.type)<<' '<<unsigned(e.facing)<<' '<<e.direct;
        for(auto n:e.neighbors)out<<' '<<n;
        if(version>=18&&Copper_Automation::actuator(e.type))
            out<<' '<<unsigned(e.actuator_faces);
        out<<'\n';}
    for(const auto& [k,e]:m_piston_motions){prefix('P',k);out<<' ';key(key_of(e.direction));out<<' '<<int(e.extending)<<' '<<e.remaining<<' '<<e.sources.size();
        for(const auto& b:e.sources){out<<' ';key(key_of(b.pos));out<<' '<<unsigned(b.type)<<' '<<unsigned(b.meta);}
        out<<' '<<e.reserved.size();for(const auto& c:e.reserved){out<<' ';key(c);}out<<'\n';}
    for(const auto& p:m_tripwire_cut_pulses)if(active_cut(p)){
        prefix('U',p.hook);
        out<<' '<<unsigned(p.facing)<<' '<<p.last_tick-m_logic_tick<<'\n';
    }
    out<<"END\n";
}

bool Logic_Manager::load(std::istream& in) {
    Logic_Manager next;
    std::string line,magic;unsigned version=0;
    auto done=[](std::istringstream& s){s>>std::ws;return s.eof();};
    if(!std::getline(in,line))return false;
    std::istringstream header(line);
    if(!(header>>magic>>version>>next.m_event_sequence>>next.m_daylight_phase)||magic!="OC_COPPER"||
       (version<1||version>30)||next.m_event_sequence>std::numeric_limits<uint64_t>::max()/2)return false;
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
        if(tag!='N'&&tag!='C'&&tag!='F'&&tag!='G'&&tag!='g'&&!(version>=21&&tag=='A')&&!(version>=22&&tag=='J')&&!(version>=25&&tag=='K')&&!next.m_nodes.count(k))return false;
        switch(tag){
        case 'g':{
            auto it=next.m_gate_rises.find(k);
            if(version<29||it==next.m_gate_rises.end())return false;
            ++it->second.remaining;
            break;
        }
        case 'G':{
            Block_Types t;
            if(version<28||!read_type(s,t)||k[1]<Config::world_min_y||k[1]>Config::world_max_y)return false;
            const auto shape=get_block_props(t).shape;
            if((!Copper_Gates::single(shape)&&shape!=Block_Shape::Door)||
               (shape==Block_Shape::Door&&k[1]==Config::world_max_y)||
               !next.m_gate_rises.emplace(k,Gate_Input{t}).second)return false;
            break;
        }
        case 'F':
            if(version<28||k[1]<Config::world_min_y||k[1]>Config::world_max_y||
               !next.m_pending_ignitions.insert(k).second)return false;
            break;
        case 'N': if(!next.m_nodes.insert(k).second)return false;break;
        case 'U':{
            unsigned facing=0,left=0;
            if(version<26||!(s>>facing>>left)||facing>Copper_Tripwire::facing_mask||
               left<1||left>Copper_Tripwire::sample_period||
               (!next.m_tripwire_cut_pulses.empty()&&!(next.m_tripwire_cut_pulses.back().hook<k)))return false;
            next.m_tripwire_cut_pulses.push_back({k,uint8_t(facing),next.m_logic_tick+left});
            break;
        }
        case 'I': if(version<6||!next.m_diode_nodes.insert(k).second)return false;break;
        case 'L': {
            int level=0;
            if(version<6||!(s>>level)||level<1||level>15||
               !next.m_wire_power.emplace(k,level).second)return false;
            break;
        }
        case 'Y':{
            unsigned left=0;
            if(version<10||!(s>>left)||left<1||
               (left>(version>=11?Echo_Sensor::active_ticks:k_detector_recheck_ticks)&&
                !(version>=12&&Echo_Sensor::tuned_timer_valid(left)))||
               !next.m_presence_recheck.emplace(k,uint8_t(left)).second)return false;
            break;
        }
        case 'Z':{
            unsigned category=0;
            if(version<13||!(s>>category)||
               (category!=Echo_Sensor::break_frequency&&category!=Echo_Sensor::place_frequency&&
                !(version>=14&&category==Echo_Sensor::land_frequency)&&
                !(version>=15&&(category==Echo_Sensor::open_frequency||category==Echo_Sensor::close_frequency))&&
                !(version>=16&&category==Echo_Sensor::blast_frequency))||
               !next.m_presence_recheck.count(k)||!next.m_echo_extended_events.emplace(k,uint8_t(category)).second)return false;
            break;}
        case 'K':{
            Pending e;
            if(version<25||!(s>>e.remaining)||!read_type(s,e.target)||!(s>>e.priority>>e.sequence)||
               e.target!=Block_Types::Copper_Meter||e.remaining<1||e.remaining>3||
               e.priority< -1||e.priority>0||e.sequence>=next.m_event_sequence||
               !sequences.insert(e.sequence).second||!next.m_parked_meter_ticks.emplace(k,e).second)return false;
            break;}
        case 'H':{
            auto it=next.m_meter_pending.find(k);int sample;
            if(version<30||it==next.m_meter_pending.end()||it->second.remaining!=1||
               it->second.command_sample>=0||!(s>>sample)||sample<0||sample>255)return false;
            it->second.command_sample=sample;
            break;
        }
        case 'D':case 'M':case 'J':{
            Pending e;if(!(s>>e.remaining)||!read_type(s,e.target)||!(s>>e.priority>>e.sequence))return false;
            const bool repeater=e.target==Block_Types::Repeater||e.target==Block_Types::Repeater_On;
            const bool clamp=e.target==Block_Types::Signal_Clamp||e.target==Block_Types::Signal_Clamp_Off;
            const bool lamp=e.target==Block_Types::Copper_Lamp;
            if((tag=='J'&&(version<22||!repeater))||e.remaining<1||e.remaining>(tag=='M'||clamp?2:lamp?k_lamp_delay_ticks:tag=='J'&&version>=23?9:8)||e.priority< -3||e.priority>0||
               (tag=='M'?e.target!=Block_Types::Copper_Meter:!repeater&&!clamp&&!(version>=9&&lamp&&e.priority==0))||
               e.sequence>=next.m_event_sequence||!sequences.insert(e.sequence).second)return false;
            auto& map=tag=='J'?next.m_parked_repeater_ticks:tag=='M'?next.m_meter_pending:next.m_pending;if(!map.emplace(k,e).second)return false;break;}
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
        case 'A':{Actuator_Pending e{};e.sequence=next.m_actuator_sequence++;if(!read_type(s,e.type)||!(s>>e.remaining)||!Copper_Automation::actuator(e.type)||e.remaining<1||e.remaining>Copper_Automation::delay||!next.m_actuators.emplace(k,e).second)return false;break;}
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
            if(version>=19){
                int qc=0;if(!(s>>qc)||qc<0||qc>1)return false;
                e.actuator_qc=qc!=0;
            }
            if(version>=24){
                int front=0;if(!(s>>front)||front<0||front>1||
                    (front&&(e.actuator_qc||e.direct_sample<=0||!next.m_diode_nodes.count(k))))return false;
                e.repeater_front=front!=0;
            }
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
        case 'V':{
            uint64_t seq;
            if(version>=27){
                if(!(s>>seq)||seq>=next.m_event_sequence||!sequences.insert(seq).second)return false;
            }else seq=next.m_event_sequence++;
            if(!next.m_observer_wakes.emplace(k,seq).second)return false;
            break;}
        case 'R':if(!next.m_retry_pistons.insert(k).second)return false;break;
        case 'X':if(!next.m_short_retractions.insert(k).second)return false;break;
        case 'Q':{Observer_Snapshot e;if(!read_key(s,e.watched)||!(s>>e.value))return false;
            int64_t distance=0;for(int i=0;i<3;++i)distance+=std::abs(int64_t(e.watched[i])-k[i]);const bool adjacent=distance==1;
            // Check adjacency with widened arithmetic before accepting arbitrary coordinates.
            if(!adjacent||!next.m_observed_state.emplace(k,e).second)return false;
            break;}
        case 'S':{Mechanism_Snapshot e;unsigned facing;
            if(!read_type(s,e.type)||!(s>>facing>>e.direct)||
               (!piston(e.type)&&!Copper_Automation::actuator(e.type)&&!Memory_Lantern::is(e.type)&&
                !(version>=17&&e.type==Block_Types::Copper_Resonator)&&!(version>=27&&e.type==Block_Types::Bell)&&
                !(version>=20&&e.type==Block_Types::Copper_Lamp))||
               facing>7||e.direct<0||e.direct>15)return false;
            e.facing=static_cast<uint8_t>(facing);for(auto& n:e.neighbors)if(!(s>>n))return false;
            if((Memory_Lantern::is(e.type)||sound_receiver(e.type)||copper_lamp(e.type))&&(facing!=0||
                 *std::max_element(e.neighbors.begin(),e.neighbors.end())!=unsigned(e.direct)))return false;
            if(version>=18&&Copper_Automation::actuator(e.type)){
                unsigned faces=0;
                if(!(s>>faces)||faces>127||(faces!=0&&
                   (!(faces&64u)||bool(faces&63u)!=(e.direct>0))))return false;
                e.actuator_faces=static_cast<uint8_t>(faces);
            }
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
    next.m_resident_node_index.rebuild(next.m_nodes);
    next.rebuild_neighbor_delivery_index();
    for(const auto& [key,_]:next.m_pulses)next.m_button_pulse_index.insert(key);
    for(const auto& [key,_]:next.m_observer_pulse)next.m_observer_pulse_index.insert(key);
    for(const auto& [key,_]:next.m_actuators)next.m_actuator_tick_index.insert(key);
    for(const auto& [key,_]:next.m_parked_repeater_ticks){
        const auto active=next.m_pending.find(key);
        if(active!=next.m_pending.end()&&copper_repeater(active->second.target))return false;
        next.m_parked_repeater_index.insert(key);
    }
    for(const auto& [key,parked]:next.m_parked_meter_ticks){
        if(const auto active=next.m_meter_pending.find(key);active!=next.m_meter_pending.end()){
            const auto& later=active->second;
            // Legacy v25 could admit a second comparator timer after a
            // hopper notification had already parked one. Only the exact
            // redundant two-tick shape is recoverable: the live owner
            // would retain K, including its older FIFO sequence.
            // Sequence collisions with W/E and duplicate rows have already
            // been rejected above. Do not repair other versions or samples.
            if(version!=25||parked.target!=Block_Types::Copper_Meter||
               later.target!=parked.target||parked.remaining!=2||
               later.remaining!=parked.remaining||later.priority!=parked.priority||
               parked.sequence>=later.sequence||parked.command_sample>=0||
               later.command_sample>=0)return false;
            next.m_meter_pending.erase(active);
        }
        next.m_parked_meter_index.insert(key);
    }
    *this=std::move(next);return true;
}

void Logic_Manager::step(const World_Access& world) {
    struct StepScope {bool& flag;bool previous;explicit StepScope(bool& f):flag(f),previous(f){flag=false;}
                      ~StepScope(){flag=previous;}} scope(m_owner_input_edit);
    // A committed movement must finish its NC journal before a new copper tick.
    if(!flush_piston_effects())return;
    m_nc_compaction_scanned_last_step=0;
    m_nc_cleanup_scanned_last_step=0;
    m_wire_solves_last_step=0;
    ++m_logic_tick;
    m_fresh_echo.clear();
    if(!m_tripwire_cut_pulses.empty())
        std::erase_if(m_tripwire_cut_pulses,[&](const auto& pulse){return pulse.last_tick<m_logic_tick;});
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
    Landed_Piston_Cells landed_cells;
    std::vector<Copper_Logic_Key> observer_landings;
    const auto finishing_loaded_extensions=advance_piston_motions(world,landed_cells,observer_landings);
    m_relocated.clear();m_retrack.clear();
    Sim sim{world, std::move(m_wire_power), &m_piston_moving_destinations,nullptr,active_signal_chests()};
    // При исключении не публикуем сертификат для перемещённой локальной карты.
    auto wire_certificate=std::move(m_wire_certificate);
    m_wire_certificate.reset();
    // Snapshot of resident nodes for this tick. Reuses the same coordinate
    // order as m_nodes, so scheduled ticks, NC and piston order are unchanged.
    std::vector<Copper_Logic_Key> resident_nodes;
    gather_resident_nodes(world,resident_nodes);
    const auto node_generation_at_snapshot=m_node_registration_generation;
    std::vector<Copper_Logic_Key> rail_induction;
    std::vector<Pressure_Plate::Probe> pressure_probes;
    std::vector<Copper_Logic_Key> tension_hooks,memory_lanterns,resonators,lamps;
    bool saw_observer=false,saw_daylight=false,saw_actuator=false,saw_diode=false;
    std::map<Copper_Logic_Key,uint8_t> echo_relays;
    const auto echo_ready=[&](glm::ivec3 p){
        return !world.echo_delivery_ready||world.echo_delivery_ready(p);
    };
    const auto schedule_echo_relays=[&](glm::ivec3 p,uint8_t event){
        for(const auto& d:kDirs){
            const auto q=p+d;
            if(sim.type(q)==Block_Types::Echo_Crystal)echo_relays.try_emplace(key_of(q),event);
        }
    };

    // 1. Забыть узлы, которых больше нет (сломаны), и их таймеры. Непрогруженные — не трогаем.
    for (const auto& key : resident_nodes) {
        auto it=m_nodes.find(key);
        if(it==m_nodes.end())continue;
        const glm::ivec3 p = pos_of(*it);
        // Retain BUD/observer snapshots and wakes while their owner is not resident.
        if (!world.loaded(p.x, p.y, p.z)) continue;
        const auto t=world.type(p.x,p.y,p.z);
        saw_observer|=t==Block_Types::Observer;
        saw_daylight|=t==Block_Types::Copper_Daylight;
        saw_actuator|=Copper_Automation::actuator(t);
        saw_diode|=t==Block_Types::Copper_Meter||t==Block_Types::Repeater||t==Block_Types::Repeater_On||
            t==Block_Types::Signal_Clamp||t==Block_Types::Signal_Clamp_Off;
        if(Powered_Rail::inductive(t)&&!m_piston_moving_destinations.count(key))rail_induction.push_back(key);
        if(!m_piston_moving_destinations.count(key)){
            if(Memory_Lantern::is(t))memory_lanterns.push_back(key);
            else if(sound_receiver(t))resonators.push_back(key);
            else if(copper_lamp(t))lamps.push_back(key);
        }
        if(!Echo_Sensor::sensor(t)&&has_echo_sensors())m_echo_index.erase(key);
        if(!m_echo_extended_events.empty()&&(!Echo_Sensor::sensor(t)||!m_presence_recheck.count(key)))
            m_echo_extended_events.erase(key);
        if(t==Block_Types::Lectern){
            const auto meta=sim.meta(p);
            if(!(meta&Lectern::pulse))m_presence_recheck.erase(key);
            else{
                auto [timer,start]=m_presence_recheck.try_emplace(key,2);
                if(!start&&(timer->second>2||--timer->second==0)){
                    m_presence_recheck.erase(timer);
                    write_block(world,p,t,uint8_t(meta&~Lectern::pulse));
                }
            }
        }else if(t==Block_Types::Tuned_Echo){
            using namespace Echo_Sensor;
            m_echo_index.insert(key);
            const uint8_t m=world.meta(p.x,p.y,p.z);
            auto timer=m_presence_recheck.find(key);
            if(timer==m_presence_recheck.end()){
                if(m&~tuned_direction)write_block(world,p,t,m&tuned_direction);
            }else{
                const auto stage=timer->second;
                const bool valid=(stage<=16&&(m&tuned_power)&&!(m&tuned_active))||
                                 (tuned_timer_valid(stage)&&bool(m&tuned_active)==(stage<tuned_rest_base));
                if(!valid){m_presence_recheck.erase(timer);m_echo_extended_events.erase(key);write_block(world,p,t,m&tuned_direction);}
                else if(stage==1&&!echo_ready(p)){
                    // Keep the arrival owned by this cell; 1 is a valid
                    // pending save value, so no new save format is needed.
                }else if(--timer->second==0){
                    timer->second=tuned_active_base+tuned_active_ticks;
                    write_block(world,p,t,uint8_t(m|tuned_active));
                    schedule_echo_relays(p,echo_event(key,m));
                }else if(timer->second==tuned_active_base){
                    timer->second=tuned_rest_base+rest_ticks;
                    m_echo_extended_events.erase(key);
                    write_block(world,p,t,m&tuned_direction);
                }else if(timer->second==tuned_rest_base)m_presence_recheck.erase(timer);
            }
        }else if(t==Block_Types::Echo_Sensor){
            m_echo_index.insert(key);
            const uint8_t m=world.meta(p.x,p.y,p.z);
            const auto found=m_presence_recheck.find(key);
            if(!(m&Echo_Sensor::phase_mask)||found==m_presence_recheck.end()){
                if(found!=m_presence_recheck.end())m_presence_recheck.erase(found);
                m_echo_extended_events.erase(key);
                if(m)write_block(world,p,t,0);
            }else if(((m&Echo_Sensor::phase_mask)!=Echo_Sensor::pending||
                       found->second!=1||echo_ready(p))&&--found->second==0){
                const auto phase=m&Echo_Sensor::phase_mask;
                if(phase==Echo_Sensor::pending){
                    found->second=Echo_Sensor::active_ticks;
                    write_block(world,p,t,uint8_t(Echo_Sensor::active|(m&(15u|Echo_Sensor::footstep_bit))));
                    schedule_echo_relays(p,echo_event(key,m));
                }else if(phase==Echo_Sensor::active){
                    found->second=Echo_Sensor::rest_ticks;
                    m_echo_extended_events.erase(key);
                    write_block(world,p,t,Echo_Sensor::rest);
                }else{
                    m_presence_recheck.erase(found);
                    write_block(world,p,t,0);
                }
            }
        }else if(t==Block_Types::Lightning_Rod){
            const auto m=sim.meta(p);
            const auto timer=m_presence_recheck.find(key);
            if(!(m&Block_Meta::active_bit)||timer==m_presence_recheck.end()||--timer->second==0){
                m_presence_recheck.erase(key);
                if(m&Block_Meta::active_bit)write_block(world,p,t,uint8_t(m&~Block_Meta::active_bit));
            }
        }else if(t==Block_Types::Signal_Target){
            const auto found=m_presence_recheck.find(key);
            if(found==m_presence_recheck.end()||!(world.meta(p.x,p.y,p.z)&15u)||--found->second==0){
                if(found!=m_presence_recheck.end())m_presence_recheck.erase(found);
                if(world.meta(p.x,p.y,p.z)&15u)write_block(world,p,t,0);
            }
        }else if(Detector_Rail::detector(t)&&!m_piston_moving_destinations.count(key)){
            // The detector closes immediately. An active contact is sampled
            // again after 20 ticks; moving/unloaded cart cells cannot be read.
            auto timer=m_presence_recheck.find(key);
            if(t==Block_Types::Detector_Rail&&timer!=m_presence_recheck.end()){
                m_presence_recheck.erase(timer);timer=m_presence_recheck.end();
            }
            if(timer==m_presence_recheck.end()||--timer->second==0){
                const auto cargo=world.detector_cart_signal?world.detector_cart_signal(p):std::nullopt;
                if(cargo)m_presence_recheck[key]=k_detector_recheck_ticks;
                else m_presence_recheck.erase(key);
                const auto next=cargo?Block_Types::Detector_Rail_On:Block_Types::Detector_Rail;
                const auto previous=world.meta(p.x,p.y,p.z);
                const auto sampled=Detector_Rail::with_cargo(previous,unsigned(std::clamp(cargo.value_or(0),0,15)));
                if(t!=next||previous!=sampled)write_block(world,p,next,sampled);
            }
        }else if(Pressure_Plate::is(t)&&!m_piston_moving_destinations.count(key)){
            auto timer=m_presence_recheck.find(key);
            if(!Pressure_Plate::stored(world.meta(p.x,p.y,p.z))&&timer!=m_presence_recheck.end()){
                m_presence_recheck.erase(timer);timer=m_presence_recheck.end();
            }
            if(timer==m_presence_recheck.end()||--timer->second==0)
                pressure_probes.push_back({p,Pressure_Plate::kind(t)});
        }else if(t==Block_Types::Tension_Hook&&!m_piston_moving_destinations.count(key)){
            tension_hooks.push_back(key);
        }else if(!Detector_Rail::detector(t)&&!Pressure_Plate::is(t))m_presence_recheck.erase(key);
        if(t!=Block_Types::Copper_Meter){
            if(!m_meter_pending.empty())park_meter_tick(key);
            if(!m_settled_meters.empty())m_settled_meters.erase(key);
        }
        if (!is_node(t)) {
            park_repeater_tick(*it);
            m_pending.erase(*it);
            m_diode_nodes.erase(*it);
            m_torch_off_history.erase(*it);m_torch_burn_until.erase(*it);
            clear_button_pulse(*it);
            m_observed_state.erase(*it);m_observer_wakes.erase(*it);
            clear_observer_pulse(*it);
            m_mechanism_snapshots.erase(*it);m_retry_pistons.erase(*it);m_short_retractions.erase(*it);clear_neighbor_wake(*it);
            m_resident_node_index.erase(*it);
            m_nodes.erase(it);
        } else {
            if(t!=Block_Types::Signal_Clamp && t!=Block_Types::Signal_Clamp_Off){
                m_torch_off_history.erase(*it);m_torch_burn_until.erase(*it);
            }
            if(t!=Block_Types::Observer){m_observed_state.erase(*it);m_observer_wakes.erase(*it);clear_observer_pulse(*it);}
            if(t!=Block_Types::Piston&&t!=Block_Types::Sticky_Piston&&!Copper_Automation::actuator(t)&&
               t!=Block_Types::Repeater&&t!=Block_Types::Repeater_On&&
               t!=Block_Types::Copper_Meter&&t!=Block_Types::Signal_Clamp&&t!=Block_Types::Signal_Clamp_Off&&
               !sound_receiver(t)&&!Memory_Lantern::is(t)&&!copper_lamp(t)){
                m_mechanism_snapshots.erase(*it);m_retry_pistons.erase(*it);m_short_retractions.erase(*it);clear_neighbor_wake(*it);
            }
        }
    }

    // Публикуем резонанс после обхода таймеров, чтобы соседний датчик не
    // тратил первый тик задержки сразу из-за сортировки координат.
    for(const auto& [k,event]:echo_relays){
        const auto p=pos_of(k);
        queue_echo_vibration(world,glm::vec3(p.x+.5f,p.y+.5f,p.z+.5f),event,true);
    }

    struct Tension_Sample {Copper_Logic_Key start;glm::ivec3 end;unsigned count;};
    std::vector<Tension_Sample> tension_samples;
    if(!tension_hooks.empty()){
        using namespace Copper_Tripwire;
        const auto read=[&](glm::ivec3 p)->std::optional<Cell>{
            if(!world.loaded(p.x,p.y,p.z))return std::nullopt;
            const auto t=sim.type(p);
            return Cell{t==Block_Types::Tension_Hook?Kind::Hook:
                        t==Block_Types::Tension_Thread?Kind::Line:Kind::Other,sim.meta(p)};
        };
        const auto change_thread=[&](glm::ivec3 q,unsigned axis,bool attach){
            if(sim.type(q)!=Block_Types::Tension_Thread)return false;
            const uint8_t meta=sim.meta(q);
            const auto mask=uint8_t(attach?(meta|axis)&3u:(meta&~axis)&3u);
            const auto next=uint8_t((meta&~(attached_bit|3u))|mask|(mask?attached_bit:0u));
            if(next!=meta)write_block(world,q,Block_Types::Tension_Thread,next);
            return true;
        };
        for(const auto& k:tension_hooks){
            const auto p=pos_of(k);const auto meta=sim.meta(p);
            if(!m_tripwire_cut_pulses.empty()){
                const auto it=std::lower_bound(m_tripwire_cut_pulses.begin(),m_tripwire_cut_pulses.end(),k,
                    [](const Tripwire_Cut_Pulse& pulse,const Copper_Logic_Key& key){return pulse.hook<key;});
                if(it!=m_tripwire_cut_pulses.end()&&it->hook==k&&(meta&facing_mask)==it->facing){
                    const auto boost=hook_state(meta,true,true);
                    if(boost!=meta)write_block(world,p,Block_Types::Tension_Hook,boost);
                    continue;
                }
            }
            const auto link=find(p,meta,read);
            if(link.state==Match::Unloaded)continue;
            const auto step=direction(meta);
            const unsigned axis=step.x?1u:2u;
            if(link.state==Match::Broken){
                m_presence_recheck.erase(k);
                if(meta&attached_bit){
                    write_block(world,p,Block_Types::Tension_Hook,hook_state(meta,false,false));
                    for(unsigned j=1;j<=max_string_cells;++j)
                        if(!change_thread(Copper_Tripwire::at(p,step,int(j)),axis,false))break;
                }
                continue;
            }
            if(!(k<key_of(link.far)))continue; // одна проверка на связь
            const uint8_t distant=sim.meta(link.far);
            const bool was_powered=(meta&powered_bit)!=0u;
            const auto first=hook_state(meta,true,was_powered),last=hook_state(distant,true,was_powered);
            if(first!=meta)write_block(world,p,Block_Types::Tension_Hook,first);
            if(last!=distant)write_block(world,link.far,Block_Types::Tension_Hook,last);
            const auto timer=m_presence_recheck.find(k);
            const bool sample=timer==m_presence_recheck.end()||--timer->second==0;
            if(sample)tension_samples.push_back({k,link.far,link.string_cells});
            for(unsigned j=1;j<=link.string_cells;++j){
                const auto q=Copper_Tripwire::at(p,step,int(j));
                if(!(meta&attached_bit)||!(distant&attached_bit))change_thread(q,axis,true);
                if(sample)pressure_probes.push_back({q,Pressure_Plate::Kind::Everything,true});
            }
        }
        if(!tension_samples.empty()){
            std::sort(pressure_probes.begin(),pressure_probes.end(),[](const auto& a,const auto& b){
                return key_of(a.cell)<key_of(b.cell);});
            const auto same=[](const auto& a,const auto& b){return a.cell==b.cell;};
            pressure_probes.erase(std::unique(pressure_probes.begin(),pressure_probes.end(),same),pressure_probes.end());
        }
    }

    if(!pressure_probes.empty()){
        std::vector<uint8_t> samples(pressure_probes.size());
        if(world.pressure_signals)world.pressure_signals(pressure_probes,samples);
        for(size_t i=0;i<pressure_probes.size();++i){
            const auto& probe=pressure_probes[i];
            const auto p=probe.cell;
            const auto type=sim.type(p);
            if(!Pressure_Plate::is(type))continue;
            const auto old=sim.meta(p);
            const auto meta=Pressure_Plate::apply(old,samples[i]);
            const auto k=key_of(p);
            if(samples[i])m_presence_recheck[k]=uint8_t(Pressure_Plate::interval(probe.kind));
            else m_presence_recheck.erase(k);
            if(old!=meta)write_block(world,p,type,meta);
        }
        for(const auto& scan:tension_samples){
            const auto start=pos_of(scan.start);
            const auto step=Copper_Tripwire::direction(sim.meta(start));
            bool signal=false;
            for(unsigned i=1;i<=scan.count&&!signal;++i){
                const auto q=Copper_Tripwire::at(start,step,int(i));
                const auto it=std::lower_bound(pressure_probes.begin(),pressure_probes.end(),key_of(q),
                    [](const auto& probe,const auto& k){return key_of(probe.cell)<k;});
                signal=it!=pressure_probes.end()&&it->cell==q&&samples[size_t(it-pressure_probes.begin())]!=0;
            }
            if(signal)m_presence_recheck[scan.start]=Copper_Tripwire::sample_period;
            else m_presence_recheck.erase(scan.start);
            for(const auto p:{start,scan.end}){
                const auto old=sim.meta(p);
                const auto meta=Copper_Tripwire::hook_state(old,true,signal);
                if(old!=meta)write_block(world,p,Block_Types::Tension_Hook,meta);
            }
        }
    }
    // Discard removed non-nodes before the remaining simulation phases.
    std::erase_if(resident_nodes,[&](const auto& key){return !m_nodes.contains(key);});

    // 2. Сигнал проводов по состоянию на начало тика: от источников, затем на −1 по проводам.
    // Signal attenuation is bounded to 15. Propagate high-to-low with 16 buckets
    // rather than repeatedly sweeping every wire until no changes remain.
    std::vector<std::pair<Copper_Logic_Key,uint8_t>> previous_levels;
    auto solve_wires=[&]{
    const bool can_verify=world.wire_world_scope&&world.wire_resident_version&&world.wire_chunk_version&&
        m_piston_motions.empty()&&m_piston_moving_destinations.empty()&&!m_piston_effects&&
        m_node_registration_generation==node_generation_at_snapshot;
    const uint64_t resident_version=can_verify?world.wire_resident_version():0;
    const bool same_scope=can_verify&&wire_certificate&&wire_certificate->scope==world.wire_world_scope&&
        wire_certificate->residents==resident_version&&wire_certificate->node_generation==node_generation_at_snapshot;
    if(same_scope&&std::ranges::all_of(wire_certificate->chunks,[&](const auto& entry){
           return world.wire_chunk_version(pos_of(entry.first))==entry.second;
       }))return;
    if(!same_scope)wire_certificate.reset();
    ++m_wire_solves_last_step;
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
    for (const Copper_Logic_Key& k : resident_nodes) {
        const glm::ivec3 p = pos_of(k);
        if (!world.loaded(p.x, p.y, p.z) || !is_wire(world.type(p.x, p.y, p.z))) continue;
        const int seed=sim.wire_seed(p);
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
    // При одинаковой мощности соседние ветви будят устройства в порядке NC.
    // Тихий проход по-прежнему использует индексы граней: ему нужен только уровень.
    for (int level=15;level>=(Track?1:2);--level) {
        for (const glm::ivec3& p : power_buckets[level]) {
            const auto source_it=sim.wire_power.find(key_of(p));
            if (source_it==sim.wire_power.end() || source_it->second!=level) continue;
            if constexpr (Track)wire_front_order[level].push_back(key_of(p));
            if(level==1)continue; // Сигнал нулевой мощности дальше не передаётся.
            const auto meta=sim.meta(p);
            auto spread=[&](glm::ivec3 n){
                auto it=sim.wire_power.find(key_of(n));
                if(it==sim.wire_power.end() || it->second>=level-1) return;
                if(!wire_linked(p,meta,n,sim.meta(n),[&](glm::ivec3 q){return sim.type(q);})) return;
                it->second=level-1;
                if(level>2 || Track)power_buckets[level-1].push_back(n);
            };
            visit_wire_neighbors<Track>(sim,p,meta,spread);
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
        auto deliver_wire_change=[&](const Wire_Transition& transition){
            const auto p=pos_of(transition.key);
            // При выгрузке источника не создаём виртуальный фронт.
            // При удалении загруженного провода передаём его последний спад.
            if(!world.loaded(p.x,p.y,p.z))return;
            uint8_t connections=0;
            for(unsigned i=0;i<6;++i)
                if(sim.wire_points(p,p+k_neighbor_change_order[i]))connections|=static_cast<uint8_t>(1u<<i);
            deliver_wire_level_change(p,sim.meta(p),transition.new_level,connections,
                [&](glm::ivec3 a,glm::ivec3 b){return sim.neighbor_power(a,b);});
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
            visit_wire_neighbors<true>(sim,p,sim.meta(p),follow);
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
    if(can_verify&&world.wire_resident_version()==resident_version&&
       m_node_registration_generation==node_generation_at_snapshot){
        if(!same_scope){
            std::set<Copper_Logic_Key> dependencies,registered_chunks;
            // Любая зарегистрированная клетка может стать проводом. Его
            // сильный источник и опоры ступеней лежат не дальше двух блоков.
            for(const auto& k:resident_nodes)registered_chunks.insert(Copper_Resident_Node_Index::chunk_of(k));
            for(const auto& c:registered_chunks)
                for(int dx=-1;dx<=1;++dx)for(int dy=-1;dy<=1;++dy)for(int dz=-1;dz<=1;++dz)
                    dependencies.insert({c[0]+dx,c[1]+dy,c[2]+dz});
            auto& saved=wire_certificate.emplace();
            saved.scope=world.wire_world_scope;
            saved.residents=resident_version;
            saved.node_generation=node_generation_at_snapshot;
            saved.chunks.reserve(dependencies.size());
            for(const auto& k:dependencies)saved.chunks.emplace_back(k,0);
        }
        for(auto& [k,version]:wire_certificate->chunks)version=world.wire_chunk_version(pos_of(k));
    }else wire_certificate.reset();
    };
    const auto apply_lantern_signal=[&](glm::ivec3 p,Block_Types t,bool powered){
        const auto m=sim.meta(p);
        const auto next=Memory_Lantern::sample(t,m,powered);
        if(next.type!=t||next.meta!=m)write_block(world,p,next.type,next.meta);
    };
    const auto apply_resonator_signal=[&](glm::ivec3 p,bool powered){
        const auto old=sim.meta(p);
        if(powered==bool(old&Copper_Resonator::latched))return;
        const auto next=static_cast<uint8_t>(powered?(old|Copper_Resonator::latched):(old&~Copper_Resonator::latched));
        const auto device=sim.type(p);
        write_block(world,p,device,next);
        if(device==Block_Types::Bell){if(powered)emit_resonator_note(world,p,12);return;}
        const auto above=p+glm::ivec3(0,1,0);
        if(powered&&world.loaded(above.x,above.y,above.z)&&sim.type(above)==Block_Types::Air)
            emit_resonator_note(world,p,next);
    };
    // Journal positions follow global sequence even after compaction.
    // Snapshot indices, never iterators: a callback can append new rows.
    const auto ordered_rows=[&](const auto& chunks){
        std::vector<size_t> rows;
        for(const auto& c:chunks){
            const auto journal=m_neighbor_delivery_chunks.find(c);
            if(journal==m_neighbor_delivery_chunks.end())continue;
            for(size_t i:journal->second){
                const auto& e=m_neighbor_deliveries[i];
                if(!e.consumed&&e.direct_sample>=0)rows.push_back(i);
            }
        }
        if(chunks.size()>1)std::sort(rows.begin(),rows.end());
        return rows;
    };
    // Воспроизводим прямые фронты из общего NC-журнала. Шесть входов
    // агрегируются до применения спада: один отпущенный источник
    // не сбрасывает устройство, пока второй удерживает питание.
    if((!memory_lanterns.empty()||!resonators.empty())&&!m_neighbor_wakes.empty()){
        std::set<Copper_Logic_Key> direct_chunks;
        for(const auto* devices:{&memory_lanterns,&resonators})
            for(const auto& k:*devices)if(m_neighbor_wakes.count(k))
                direct_chunks.insert(Copper_Resident_Node_Index::chunk_of(k));
        for(size_t row:ordered_rows(direct_chunks)){
            const auto delivery=m_neighbor_deliveries[row];
            if(delivery.consumed||delivery.direct_sample<0)continue;
            const bool lantern=std::binary_search(memory_lanterns.begin(),memory_lanterns.end(),delivery.target);
            const bool note=!lantern&&std::binary_search(resonators.begin(),resonators.end(),delivery.target);
            if(!lantern&&!note)continue;
            auto snapshot=m_mechanism_snapshots.find(delivery.target);
            if(snapshot==m_mechanism_snapshots.end())continue;
            const auto p=pos_of(delivery.target);const auto t=sim.type(p);
            if(lantern?(!Memory_Lantern::is(snapshot->second.type)||!Memory_Lantern::is(t)):
                       (snapshot->second.type!=t||!sound_receiver(t)))continue;
            for(size_t face=0;face<6;++face)if(key_of(p+kDirs[face])==delivery.source){
                auto& state=snapshot->second;
                state.neighbors[face]=static_cast<unsigned>(delivery.direct_sample);
                state.direct=int(*std::max_element(state.neighbors.begin(),state.neighbors.end()));
                if(lantern)apply_lantern_signal(p,t,state.direct>0);
                else apply_resonator_signal(p,state.direct>0);
                break;
            }
        }
    }
    const auto power_snapshot=[&](glm::ivec3 p,Block_Types t){
        Mechanism_Snapshot snapshot;
        snapshot.type=t;
        for(size_t face=0;face<6;++face){
            const auto power=sim.neighbor_power(p+kDirs[face],p);
            snapshot.neighbors[face]=static_cast<unsigned>(power);
            snapshot.direct=std::max(snapshot.direct,power);
        }
        return snapshot;
    };
    const auto refresh_lantern=[&](glm::ivec3 p){
        const auto t=sim.type(p);
        if(!Memory_Lantern::is(t))return;
        const auto k=key_of(p);
        const auto snapshot=power_snapshot(p,Block_Types::Memory_Lantern);
        const bool powered=snapshot.direct>0;
        clear_neighbor_wake(k);
        if(!powered&&(sim.meta(p)&Memory_Lantern::input_bit)){
            // Выгрузка источника не равна заднему фронту. Не сбрасываем
            // защёлку, если прямой сосед или вход его проводника неизвестен.
            const auto unknown=[&](glm::ivec3 q){
                return q.y>=Config::world_min_y&&q.y<=Config::world_max_y&&!world.loaded(q.x,q.y,q.z);
            };
            for(const auto& d:kDirs){
                const auto q=p+d;
                if(unknown(q))return;
                if(conductor(sim.type(q)))for(const auto& side:kDirs)if(unknown(q+side))return;
            }
        }
        m_mechanism_snapshots.insert_or_assign(k,snapshot);
        apply_lantern_signal(p,t,powered);
    };
    const auto solve_and_refresh_lanterns=[&]{
        solve_wires();
        for(const auto& k:memory_lanterns)refresh_lantern(pos_of(k));
    };
    const auto refresh_lanterns_near=[&](glm::ivec3 p){
        if(memory_lanterns.empty())return;
        // Приёмник читает прямой вход и сигнал через одну опору.
        for(int x=-2;x<=2;++x)for(int y=-2;y<=2;++y)for(int z=-2;z<=2;++z){
            const int radius=std::abs(x)+std::abs(y)+std::abs(z);
            if(radius<1||radius>2)continue;
            const auto q=p+glm::ivec3(x,y,z);
            if(std::binary_search(memory_lanterns.begin(),memory_lanterns.end(),key_of(q)))
                refresh_lantern(q);
        }
    };
    solve_and_refresh_lanterns();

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
    // Пустая фаза пропускается только на подтверждённо неизменившемся
    // мире. Если после классификации была правка, публикация чанка или
    // движение поршня, сохраняем прежний полный обход.
    const auto unchanged_classification=[&]{
        return m_wire_solves_last_step==0&&wire_certificate&&
            world.wire_world_scope&&world.wire_resident_version&&world.wire_chunk_version&&
            wire_certificate->scope==world.wire_world_scope&&
            wire_certificate->residents==world.wire_resident_version()&&
            node_generation_at_snapshot==m_node_registration_generation&&
            m_piston_motions.empty()&&m_piston_moving_destinations.empty()&&!m_piston_effects&&
            std::ranges::all_of(wire_certificate->chunks,[&](const auto& entry){
                return world.wire_chunk_version(pos_of(entry.first))==entry.second;
            });
    };
    const bool sample_daylight=(m_daylight_phase++%20u)==0u;
    if(sample_daylight&&world.daylight_signal&&(saw_daylight||!unchanged_classification()))
        for(const auto& k:resident_nodes){
        const auto p=pos_of(k);if(sim.type(p)!=Block_Types::Copper_Daylight)continue;
        const auto meta=sim.meta(p);
        const auto next=static_cast<uint8_t>((meta&Copper_Automation::inverted)|
            std::clamp(world.daylight_signal(p,(meta&Copper_Automation::inverted)!=0),0,15));
        if(next==meta)continue;
        write_block(world,p,Block_Types::Copper_Daylight,next);
        if(near_wire(p,2))solve_and_refresh_lanterns();
        else refresh_lanterns_near(p);
    }
    const auto before_scheduled_outputs=m_changed.size();
    // Timers are advanced once. Due diode/meter events are ordered by the
    // priority captured at scheduling and then by insertion sequence. Re-read
    // inputs at execution: an earlier event may invalidate a later one.
    const auto meter_next=[&](glm::ivec3 p){
        return meter_next_meta(sim,p,[&](auto key,uint8_t m){return echo_event(key,m);});
    };
    const auto repeater_locked=[&](glm::ivec3 p,glm::ivec3 out){
        return repeater_locked_at(sim,p,out);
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
        if(t==Block_Types::Copper_Lamp_On)
            return Diode_Intent{sim.full_power(p)>0?t:Block_Types::Copper_Lamp,k_lamp_delay_ticks,false};
        if(t!=Block_Types::Repeater&&t!=Block_Types::Repeater_On)return std::nullopt;
        const auto out=facing_offset(meta);
        if(repeater_locked(p,out))return Diode_Intent{t,2*repeater_delay(meta),true};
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
        // A parked comparator deadline already owns this coordinate.
        if(t==Block_Types::Copper_Meter&&m_parked_meter_ticks.count(k))return;
        if(!timers.count(k))timers.emplace(k,Pending{delay,desired,priority_of(p,t),m_event_sequence++});
    };
    std::set<Copper_Logic_Key> discovered_repeaters;
    auto schedule_if_needed=[&](glm::ivec3 p){
        const auto t=sim.type(p);const auto meta=sim.meta(p);
        const auto k=key_of(p);
        // Atomic piston transfer deliberately masks the travelling source
        // (#206). Its actual rear landing is a local admission this tick,
        // not a generic poll. The restored motion publishes the same proof.
        const bool landed_rear=copper_repeater(t)&&landed_cells.count(key_of(p-facing_offset(meta)));
        if(copper_repeater(t)&&!m_neighbor_wakes.count(k)&&!discovered_repeaters.count(k)&&
           !landed_rear&&quiet_direct_mismatch(sim,p,t,meta))return;
        if(t==Block_Types::Copper_Meter){
            if(meter_next(p)!=meta){m_settled_meters.erase(key_of(p));schedule(p,t,t,2);}
            else m_settled_meters.insert(key_of(p));
            return;
        }
        if(t==Block_Types::Signal_Clamp_Off){
            const auto burn=m_torch_burn_until.find(key_of(p));
            if(burn!=m_torch_burn_until.end()&&burn->second>m_logic_tick){
                const auto remaining=burn->second-m_logic_tick;
                // The 160-tick recovery is itself a scheduled reevaluation,
                // not 160 ticks plus a fresh normal torch delay. At the
                // deadline the usual input check still decides whether to light.
                if(remaining<=k_clamp_delay_ticks)
                    schedule(p,t,Block_Types::Signal_Clamp,int(remaining));
                return;
            }
        }
        const auto intent=diode_intent(p,t,meta);
        if(intent&&!intent->locked&&intent->desired!=t)schedule(p,t,intent->desired,intent->delay);
    };
    // Фронты лампы из NC видны до исполнения очереди тиков. Новый
    // таймер спада ставится только после прохода старых таймеров.
    std::vector<Copper_Logic_Key> new_lamp_deadlines;
    std::set<Copper_Logic_Key> seen_lamp_falls;
    const auto replay_lamp_inputs=[&]{
        if(lamps.empty()||m_neighbor_wake_order.empty())return;
        const uint64_t stop_sequence=m_event_sequence;
        std::set<Copper_Logic_Key> lamp_chunks;
        for(const auto& k:lamps)if(m_neighbor_wakes.count(k))
            lamp_chunks.insert(Copper_Resident_Node_Index::chunk_of(k));
        for(size_t row:ordered_rows(lamp_chunks)){
            const auto event=m_neighbor_deliveries[row];
            if(event.consumed||event.sequence>=stop_sequence||event.direct_sample<0||
               !std::binary_search(lamps.begin(),lamps.end(),event.target))continue;
            const auto wake=m_neighbor_wake_order.find(event.target);
            if(wake==m_neighbor_wake_order.end()||event.sequence<wake->second)continue;
            auto previous=m_mechanism_snapshots.find(event.target);
            if(previous==m_mechanism_snapshots.end()||!copper_lamp(previous->second.type)||
               m_relocated.count(event.target))continue;
            const auto p=pos_of(event.target);
            const auto t=sim.type(p);
            if(!copper_lamp(t))continue;
            auto& state=previous->second;
            for(size_t i=0;i<6;++i)if(key_of(p+kDirs[i])==event.source){
                state.neighbors[i]=static_cast<unsigned>(event.direct_sample);
                state.direct=int(*std::max_element(state.neighbors.begin(),state.neighbors.end()));
                if(state.direct>0&&t==Block_Types::Copper_Lamp)
                    write_block(world,p,Block_Types::Copper_Lamp_On,sim.meta(p));
                else if(state.direct==0&&t==Block_Types::Copper_Lamp_On&&
                        !m_pending.count(event.target)&&seen_lamp_falls.insert(event.target).second)
                    new_lamp_deadlines.push_back(event.target);
                break;
            }
        }
        for(const auto& k:lamps){
            const auto wake=m_neighbor_wake_order.find(k);
            if(wake!=m_neighbor_wake_order.end()&&wake->second<stop_sequence)clear_neighbor_wake(k);
        }
    };
    // Прямой обход только резидентных таймеров. При малом числе записей
    // оставляем простой отсортированный обход карты: так нет лишних аллокаций
    // и перечисления загруженных чанков для обычных маленьких схем.
    auto resident_timers=[&](const auto& timers,const Copper_Resident_Node_Index& index){
        std::vector<Copper_Logic_Key> keys;
        if(world.for_each_loaded_chunk && timers.size()>64){
            index.gather(
                [&](const auto& visit){world.for_each_loaded_chunk(
                    [&](glm::ivec3 chunk){visit(key_of(chunk));});},
                [&](const Copper_Logic_Key& k){return world.loaded(k[0],k[1],k[2]);},
                keys);
        }else{
            for(const auto& [k,pulse]:timers)
                if(world.loaded(k[0],k[1],k[2]))keys.push_back(k);
        }
        return keys;
    };
    if(!m_parked_repeater_ticks.empty())
        for(const auto& k:resident_timers(m_parked_repeater_ticks,m_parked_repeater_index)){
            const auto it=m_parked_repeater_ticks.find(k);
            const auto p=pos_of(k);
            if(copper_repeater(sim.type(p))){
                // Resume before diode timers advance this tick. A previous
                // timer for a different block cannot own the returning diode.
                register_node(k);
                m_pending.erase(k);
                m_pending.insert(m_parked_repeater_ticks.extract(it));
            }else if(--it->second.remaining==0)m_parked_repeater_ticks.erase(it);
            else continue;
            m_parked_repeater_index.erase(k);
        }
    if(!m_parked_meter_ticks.empty())
        for(const auto& k:resident_timers(m_parked_meter_ticks,m_parked_meter_index)){
            const auto it=m_parked_meter_ticks.find(k);
            if(sim.type(pos_of(k))==Block_Types::Copper_Meter){
                register_node(k);
                const auto resident=std::lower_bound(resident_nodes.begin(),resident_nodes.end(),k);
                if(resident==resident_nodes.end()||*resident!=k)resident_nodes.insert(resident,k);
                m_meter_pending.erase(k);
                // A pre-tick record may still start at three.
                // The ordinary M format still stores a two-tick deadline.
                m_meter_pending.insert(m_parked_meter_ticks.extract(it));
            }else if(--it->second.remaining==0)m_parked_meter_ticks.erase(it);
            else continue;
            m_parked_meter_index.erase(k);
        }
    replay_lamp_inputs();
    struct Due { Copper_Logic_Key key; Pending event; bool meter; };
    std::vector<Due> due;
    std::vector<Copper_Logic_Key> diodes;
    // Rebuild from resident blocks. m_nodes is coordinate-sorted, but the
    // scheduled-tick sequence must follow incoming NC notifications instead.
    // Индекс выгруженного диода нельзя забывать: изменения соседнего провода
    // продолжают поступать, пока сам приёмник ещё не загружен.
    const bool skip_diode_scan=!saw_diode&&m_pending.empty()&&m_meter_pending.empty()&&
        (m_diode_nodes.empty()||resident_nodes.empty())&&unchanged_classification();
    if(!skip_diode_scan)for(const auto& k:resident_nodes){
        const auto p=pos_of(k);
        if(!world.loaded(p.x,p.y,p.z))continue;
        const auto t=sim.type(p);
        if(!is_repeater(t))park_repeater_tick(k);
        const bool lamp=t==Block_Types::Copper_Lamp_On;
        if(!is_repeater(t)&&!is_clamp(t)&&!lamp)m_pending.erase(k);
        if(t==Block_Types::Copper_Meter||is_repeater(t)||is_clamp(t)){
            diodes.push_back(k);
            if(is_repeater(t)&&!m_diode_nodes.count(k))discovered_repeaters.insert(k);
            m_diode_nodes.insert(k);
        }else{
            m_diode_nodes.erase(k);
            // A lamp timer is a normal priority-zero event, but the lamp
            // is not a diode: it does not capture electrical input fronts.
            if(lamp&&m_pending.count(k))diodes.push_back(k);
        }
    }
    // Avoid re-sorting every diode if only a few received NC updates.
    // Cost is O(D + W log W), not O(D log D), where W is the number of
    // notified diodes. Quiet ticks retain the original linear scan.
    if(!m_neighbor_wake_order.empty()){
        std::vector<std::pair<uint64_t,Copper_Logic_Key>> first;
        // Диоды уже отсортированы и проверены на резидентность. Перебор
        // глобальной карты W заставлял каждый тик сканировать все спящие NC.
        for(const auto& k:diodes){
            const auto wake=m_neighbor_wake_order.find(k);
            if(wake!=m_neighbor_wake_order.end()&&m_neighbor_wakes.count(k))
                first.emplace_back(wake->second,k);
        }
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
        if(!intent||(intent->locked&&!delivery.repeater_front))return false;
        schedule(p,Block_Types::Repeater,Block_Types::Repeater_On,intent->delay);
        return true;
    };
    std::set<Copper_Logic_Key> scheduled_from_nc;
    if(world.for_each_loaded_chunk && m_neighbor_deliveries.size()>128) {
        // A dormant notification is not scheduled until its target is resident.
        // Preserve the original global sequence order even when the chunk
        // enumeration is unordered or repeats a chunk.
        std::vector<size_t> ready;
        world.for_each_loaded_chunk([&](glm::ivec3 c){
            const auto it=m_neighbor_delivery_chunks.find(key_of(c));
            if(it==m_neighbor_delivery_chunks.end())return;
            for(size_t i:it->second)
                if(!m_neighbor_deliveries[i].consumed &&
                   m_neighbor_deliveries[i].direct_sample>0)ready.push_back(i);
        });
        std::sort(ready.begin(),ready.end());
        ready.erase(std::unique(ready.begin(),ready.end()),ready.end());
        for(size_t i:ready){
            const auto& e=m_neighbor_deliveries[i];
            if(schedule_captured_front(e))scheduled_from_nc.insert(e.target);
        }
    }else for(const auto& delivery:m_neighbor_deliveries)
        if(!delivery.consumed && schedule_captured_front(delivery))
            scheduled_from_nc.insert(delivery.target);
    for(const auto& k:diodes){
        const auto p=pos_of(k);const auto t=sim.type(p);
        const bool meter=t==Block_Types::Copper_Meter;
        auto& timers=meter?m_meter_pending:m_pending;
        auto it=timers.find(k);
        if(it!=timers.end()){
            const auto target=it->second.target;
            if(!meter&&((is_repeater(t)&&!is_repeater(target))||(is_clamp(t)&&!is_clamp(target))||
                         (t==Block_Types::Copper_Lamp_On&&target!=Block_Types::Copper_Lamp))){
                timers.erase(it);schedule_if_needed(p);
            }else if(scheduled_from_nc.count(k)){
                // Только что назначенный тик не уменьшается в том же проходе.
            }else if(--it->second.remaining<=0){due.push_back({k,it->second,meter});timers.erase(it);}
        }else schedule_if_needed(p);
        // A diode consumes this NC in its scheduling phase. BUD/actuator
        // wakes remain for their later mechanism phase in the same tick.
        clear_neighbor_wake(k);
    }
    struct Button_Release {
        glm::ivec3 pos;
        Block_Types target;
        uint8_t meta;
        uint64_t sequence;
    };
    std::vector<Button_Release> releases;
    // Фиксируем все запланированные отпускания до исполнения любого
    // события; активные ключи идут в том же порядке std::map, что и раньше.
    for(const auto& k:resident_timers(m_pulses,m_button_pulse_index)){
        auto it=m_pulses.find(k);
        if(it==m_pulses.end())continue;
        const glm::ivec3 p=pos_of(k);
        const Block_Types t=sim.type(p);
        const uint8_t meta=sim.meta(p);
        const bool basic=t==Block_Types::Button_Pressed;
        const bool variant=get_block_props(t).shape==Block_Shape::Button&&
                           (meta&Block_Meta::active_bit)!=0u;
        if(!basic&&!variant){clear_button_pulse(k);continue;}
        if(it->second.remaining>1){--it->second.remaining;continue;}
        if(Copper_Button::wooden(t)&&world.button_has_arrow&&world.button_has_arrow(p)){
            // Сохранение порядка: повторная проверка занимает новое место
            // в общей очереди назначенных событий.
            set_button_pulse(k,k_wood_button_ticks);
        }else{
            releases.push_back({p,basic?Block_Types::Button:t,
                                basic?meta:static_cast<uint8_t>(meta&~Block_Meta::active_bit),
                                it->second.sequence});
            clear_button_pulse(k);
        }
    }
    struct Observer_Transition {
        glm::ivec3 pos;
        bool rise;
        uint64_t sequence;
    };
    std::vector<Observer_Transition> observer_due;
    // Аналогично: не тратим время на сотни тысяч наблюдателей в выгруженных
    // областях. Очередность назначенных тиков остаётся по sequence.
    for(const auto& k:resident_timers(m_observer_pulse,m_observer_pulse_index)){
        auto it=m_observer_pulse.find(k);
        if(it==m_observer_pulse.end())continue;
        const auto p=pos_of(k);
        if(sim.type(p)!=Block_Types::Observer){clear_observer_pulse(k);continue;}
        if(--it->second.remaining<=0){
            observer_due.push_back({p,(sim.meta(p)&Block_Meta::active_bit)==0u,
                                    it->second.sequence});
            clear_observer_pulse(k);
        }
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
        if(wires_dirty){solve_and_refresh_lanterns();wires_dirty=false;}
        if(scheduled_event.kind==Scheduled_Kind::Observer){
            const auto& edge=observer_due[scheduled_event.index];
            const auto meta=sim.meta(edge.pos);
            if(sim.type(edge.pos)!=Block_Types::Observer)continue;
            const auto next=static_cast<uint8_t>(edge.rise
                ?(meta|Block_Meta::active_bit):(meta&~Block_Meta::active_bit));
            // Каждое переключение — самостоятельное событие, видимое
            // соседним диодам и проводам до следующего scheduled tick.
            if(next!=meta){
                if(!edge.rise){
                    // Changes received while HIGH are ignored. Rearm at
                    // this precise point in the FIFO, before our own output
                    // changes. Later feedback in this tick is a fresh edge.
                    const auto key=key_of(edge.pos);
                    m_observer_wakes.erase(key);
                    const auto look=edge.pos+Copper_Automation::direction(meta);
                    if(world.loaded(look.x,look.y,look.z))
                        m_observed_state.insert_or_assign(key,Observer_Snapshot{key_of(look),observer_input(sim,look)});
                }
                write_block(world,edge.pos,Block_Types::Observer,next);
                if(near_wire(edge.pos,2)){solve_and_refresh_lanterns();wires_dirty=false;}
                else refresh_lanterns_near(edge.pos);
            }
            if(edge.rise){
                // Спад через два игровых тика отсчитывается от включения.
                set_observer_pulse(key_of(edge.pos),2);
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
                solve_and_refresh_lanterns();wires_dirty=false;
            }else refresh_lanterns_near(release.pos);
            continue;
        }
        const auto& d=due[scheduled_event.index];
        const auto p=pos_of(d.key);const auto t=sim.type(p);const auto meta=sim.meta(p);
        bool changed=false;
        if(d.meter){
            if(t!=Block_Types::Copper_Meter)continue;
            const int captured=d.event.command_sample;
            const bool frozen=captured>=0&&(captured&15)==(meta&15);
            const auto next=frozen?uint8_t(captured):meter_next(p);
            if(next!=meta){write_block(world,p,t,next);changed=true;}
            // Even an unchanged deadline may be followed by a new input.
            if(frozen&&next==meta)schedule_if_needed(p);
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
        if(changed&&t!=Block_Types::Copper_Lamp_On){
            if(near_wire(p,2))wires_dirty=true;
            else refresh_lanterns_near(p);
        }
    }
    if(wires_dirty)solve_and_refresh_lanterns();
    if(!rail_induction.empty()){
        // Multi-source traversal: each reachable loaded rail enters the
        // queue once, never exceeding the allowed distance from a supply.
        constexpr glm::ivec3 up{0,1,0};
        constexpr uint8_t inactive=255u;
        std::vector<uint8_t> distance(rail_induction.size(),inactive);
        std::vector<size_t> queue;
        queue.reserve(rail_induction.size());
        for(size_t i=0;i<rail_induction.size();++i)
            if(sim.full_power(pos_of(rail_induction[i]))>0){distance[i]=0;queue.push_back(i);}
        const auto adjacent=[&](glm::ivec3 p,glm::ivec3 dir,unsigned axis)->std::optional<glm::ivec3>{
            const bool activator=Activator_Rail::is(sim.type(p));
            for(int dy:{0,1,-1}){
                const auto q=p+dir+glm::ivec3(0,dy,0);
                const auto t=sim.type(q);
                if(!Powered_Rail::inductive(t)||Activator_Rail::is(t)!=activator||
                   Powered_Rail::axis(sim.meta(q))!=axis)continue;
                if(dy&&get_block_props(sim.type((dy>0?p:q)+up)).is_solid)continue;
                return q;
            }
            return std::nullopt;
        };
        for(size_t head=0;head<queue.size();++head){
            const auto i=queue[head];
            if(distance[i]>=Powered_Rail::max_hops)continue;
            const auto p=pos_of(rail_induction[i]);
            const auto axis=Powered_Rail::axis(sim.meta(p));
            const glm::ivec3 dir=axis?glm::ivec3(1,0,0):glm::ivec3(0,0,1);
            for(const auto d:{dir,-dir}){
                const auto q=adjacent(p,d,axis);
                if(!q||adjacent(*q,-d,axis)!=p)continue; // do not bridge overlapping tracks
                const auto k=key_of(*q);
                const auto it=std::lower_bound(rail_induction.begin(),rail_induction.end(),k);
                if(it==rail_induction.end()||*it!=k)continue;
                const auto j=static_cast<size_t>(it-rail_induction.begin());
                if(distance[j]==inactive){distance[j]=distance[i]+1;queue.push_back(j);}
            }
        }
        for(size_t i=0;i<rail_induction.size();++i){
            const auto p=pos_of(rail_induction[i]);
            const auto before=sim.type(p);
            if(!Powered_Rail::inductive(before))continue;
            const auto t=Powered_Rail::with_power(before,distance[i]!=inactive);
            if(t!=before)write_block(world,p,t,sim.meta(p));
        }
    }
    // Repeater locking is part of the block state, even when its output
    // does not change. Publish after due diode transitions and before the
    // observer snapshots, so a side lock/unlock is visible without a fake pulse.
    for(const auto& k:diodes){
        const auto p=pos_of(k);const auto t=sim.type(p);
        if(!is_repeater(t))continue;
        const auto meta=sim.meta(p);
        const auto next=uint8_t((meta&~kRepeaterLocked)|
            (repeater_locked(p,facing_offset(meta))?kRepeaterLocked:0u));
        if(next!=meta)write_block(world,p,t,next);
    }
    // Include consumers next to a conductive block, not just next to a wire.
    std::set<Copper_Logic_Key> tnt_candidates;
    std::set<Copper_Logic_Key> door_candidates=m_powered_doors;
    auto consumer=[&](glm::ivec3 p,Block_Types t){
        if(t==Block_Types::Air||is_wire(t))return;
        if(t==Block_Types::Dynamite)tnt_candidates.insert(key_of(p));
        const auto shape=get_block_props(t).shape;
        if(shape==Block_Shape::Door)door_candidates.insert(key_of(p-glm::ivec3(0,(sim.meta(p)&8u)?1:0,0)));
        else if(Copper_Gates::single(shape))door_candidates.insert(key_of(p));
    };
    for(const auto& k:m_direct_consumer_rechecks){
        const auto p=pos_of(k);
        if(world.loaded(p.x,p.y,p.z))consumer(p,sim.type(p));
    }
    m_direct_consumer_rechecks.clear();
    for (const Copper_Logic_Key& k : resident_nodes) {
        const glm::ivec3 p = pos_of(k);
        if (!world.loaded(p.x, p.y, p.z)) continue;
        for (const glm::ivec3& d : kDirs) {
            const glm::ivec3 c = p + d;
            const auto t=sim.type(c);
            if(t==Block_Types::Air||is_wire(t))continue;
            consumer(c,t);
            if(conductor(t)&&sim.block_power(c,false)>0)
                for(const auto& v:kDirs)consumer(c+v,sim.type(c+v));
        }
    }
    std::set<Copper_Logic_Key> gate_pulses;
    for(auto it=m_gate_rises.begin();it!=m_gate_rises.end();){
        const auto p=pos_of(it->first);
        const bool pair=get_block_props(it->second.type).shape==Block_Shape::Door;
        if(!world.loaded(p.x,p.y,p.z)||(pair&&!world.loaded(p.x,p.y+1,p.z))){++it;continue;}
        const auto upper=p+glm::ivec3(0,1,0);
        if(sim.type(p)!=it->second.type||(pair&&(sim.type(upper)!=it->second.type||
           (sim.meta(p)&8u)||!(sim.meta(upper)&8u)))){
            it=m_gate_rises.erase(it);continue;
        }
        gate_pulses.insert(it->first);
        door_candidates.insert(it->first);
        ++it;
    }
    const auto update_single_gate=[&](const Copper_Logic_Key& k,std::optional<bool> force){
        const auto p=pos_of(k);
        if(!world.loaded(p.x,p.y,p.z))return;
        const auto t=sim.type(p);
        if(!Copper_Gates::single(get_block_props(t).shape))return;
        const bool powered=force?*force:sim.full_power(p)>0;
        const auto meta=sim.meta(p);
        const auto next=Copper_Gates::update(meta,powered);
        if(powered)m_powered_doors.insert(k);
        if(next!=meta){
            write_block(world,p,t,next);
            if(((next^meta)&Copper_Gates::open_bit)&&world.meta(p.x,p.y,p.z)==next)
                try{notify_gate_vibration(world,p,(next&Copper_Gates::open_bit)!=0);}catch(const std::bad_alloc&){}
        }
        // Если снятие питания не записалось, повторим даже без источника.
        if(!powered&&world.meta(p.x,p.y,p.z)==next)m_powered_doors.erase(k);
    };
    const auto update_door_pair=[&](const Copper_Logic_Key& key,std::optional<bool> force) {
        const glm::ivec3 bottom=pos_of(key);
        const glm::ivec3 upper=bottom+glm::ivec3(0,1,0);
        if (!world.loaded(bottom.x,bottom.y,bottom.z)) return;
        const Block_Types t=world.type(bottom.x,bottom.y,bottom.z);
        const auto shape=get_block_props(t).shape;
        if(Copper_Gates::single(shape))return;
        if(!world.loaded(upper.x,upper.y,upper.z))return;
        if (shape!=Block_Shape::Door || world.type(upper.x,upper.y,upper.z)!=t) {
            m_powered_doors.erase(key);
            return;
        }
        const uint8_t lower_meta=world.meta(bottom.x,bottom.y,bottom.z);
        const uint8_t upper_meta=world.meta(upper.x,upper.y,upper.z);
        if ((lower_meta&8u)!=0u || (upper_meta&8u)==0u) return;
        const bool powered=force?*force:(sim.full_power(bottom)>0 || sim.full_power(upper)>0);
        const bool tracked=m_powered_doors.count(key)!=0u;
        // Старые снимки хранят защёлку только в наборе C. Переписываем
        // положение полотна исключительно на электрическом фронте.
        const bool was_powered=tracked||bool((lower_meta|upper_meta)&Copper_Gates::power_bit);
        const uint8_t power_bit=powered?Copper_Gates::power_bit:0u;
        const auto next=[&](uint8_t meta) {
            if(powered==was_powered)
                return uint8_t((meta&~Copper_Gates::power_bit)|power_bit);
            constexpr auto mask=Copper_Gates::open_bit|Copper_Gates::power_bit;
            return uint8_t((meta&~mask)|(powered?mask:0u));
        };
        const auto lower_next=next(lower_meta),upper_next=next(upper_meta);
        const bool lower_changed=lower_meta!=lower_next;
        const bool upper_changed=upper_meta!=upper_next;
        if (!lower_changed && !upper_changed) {
            if (powered) m_powered_doors.insert(key);
            else m_powered_doors.erase(key);
            return;
        }
        // Never fall back to two independent writes, even in a custom world.
        if (!world.write_pair) return;
        bool inserted=false;
        try {
            // Reserve bookkeeping before primary writes; no allocations for
            // the changed list or latch are needed after a successful commit.
            const size_t needed=m_changed.size()+size_t(lower_changed)+size_t(upper_changed);
            if (needed>m_changed.capacity())
                m_changed.reserve(std::max(needed,m_changed.capacity()+m_changed.capacity()/2));
            if (powered && !tracked) inserted=m_powered_doors.insert(key).second;
            // Do not suppress the world's change listener here: the pair
            // journal owns NC delivery, including retries after this tick.
            if (!world.write_pair(bottom,upper,t,lower_next,upper_next)) {
                if (inserted) m_powered_doors.erase(key);
                return;
            }
        } catch (const std::bad_alloc&) {
            if (inserted) m_powered_doors.erase(key);
            return;
        }
        if (!powered) m_powered_doors.erase(key);
        if (lower_changed) m_changed.push_back(bottom);
        if (upper_changed) m_changed.push_back(upper);
        if((lower_meta^lower_next)&Copper_Gates::open_bit)
            try{notify_gate_vibration(world,bottom,(lower_next&Copper_Gates::open_bit)!=0);}catch(const std::bad_alloc&){}
    };
    // Do not advance the queue until a write has committed. The final
    // level comes from the live circuit, including any held second source.
    for(const auto& k:gate_pulses){
        const auto p=pos_of(k);
        for(;;){
            auto it=m_gate_rises.find(k);
            if(it==m_gate_rises.end())break;
            const bool high=(it->second.remaining&1u)!=0;
            const auto type=it->second.type;
            if(get_block_props(type).shape==Block_Shape::Door)update_door_pair(k,high);
            else update_single_gate(k,high);
            it=m_gate_rises.find(k);
            if(it==m_gate_rises.end()||it->second.type!=type||
               bool(world.meta(p.x,p.y,p.z)&Copper_Gates::power_bit)!=high)break;
            if(--it->second.remaining==0){m_gate_rises.erase(it);break;}
        }
    }
    for(const auto& k:door_candidates)if(!m_gate_rises.count(k))update_single_gate(k,std::nullopt);
    for(const auto& k:door_candidates)if(!m_gate_rises.count(k))update_door_pair(k,std::nullopt);
    bool output_changed=m_changed.size()!=before_scheduled_outputs;
    // A landing occurs after scheduled observer transitions. Do not force
    // an output: a pending or HIGH observer still coalesces the arrival with
    // the first edge. A rearmed observer can now schedule the next pulse.
    for(const auto& cell:observer_landings)for(const auto& side:k_neighbor_change_order){
        const auto k=key_of(pos_of(cell)+side);
        const auto observer=m_observed_state.find(k);
        if(observer!=m_observed_state.end()&&observer->second.watched==cell&&
           m_observer_wakes.try_emplace(k,m_event_sequence).second)++m_event_sequence;
    }
    // Наблюдатель обнаруживает изменение после исполнения текущих тиков.
    // Запланированный здесь фронт не исполняется до следующего игрового тика;
    // пока импульс ожидает или активен, дубли не добавляются.
    if(saw_observer||!unchanged_classification())for(const auto& k:resident_nodes){
        const auto p=pos_of(k);if(sim.type(p)!=Block_Types::Observer)continue;
        const auto m=sim.meta(p);const auto look=p+Copper_Automation::direction(m);
        if(!world.loaded(look.x,look.y,look.z))continue;
        const auto observed=observer_input(sim,look);
        const Observer_Snapshot next{key_of(look),observed};
        auto [it,inserted]=m_observed_state.try_emplace(k,next);
        const auto arrival=m_observer_wakes.extract(k);
        const bool notified=!arrival.empty();
        const bool modified=!inserted&&it->second.watched==next.watched&&
            (it->second.value!=observed||notified);
        it->second=next;
        if((m&Block_Meta::active_bit) && !m_observer_pulse.count(k)){
            // Восстановление мира с включённым наблюдателем, но без его
            // таймера: выход не должен навсегда застрять на мощности 15.
            set_observer_pulse(k,1);
        }else if((modified || m_just_landed_observers.count(k)) &&
                  !(m&Block_Meta::active_bit) && !m_observer_pulse.count(k)){
            set_observer_pulse(k,2);
            // The scheduled edge inherits the first watched edit, not the
            // iteration order of the loaded chunks.
            if(notified)m_observer_pulse.at(k).sequence=arrival.mapped();
        }
    }
    replay_lamp_inputs();
    for(const auto& k:new_lamp_deadlines){
        const auto p=pos_of(k);
        if(sim.type(p)==Block_Types::Copper_Lamp_On&&!m_relocated.count(k))
            schedule(p,Block_Types::Copper_Lamp_On,Block_Types::Copper_Lamp,k_lamp_delay_ticks);
    }
    // Sample actual immediate neighbor state, not the virtual QC cell's power.
    // A QC-only transition does not wake an already registered mechanism until
    // an adjacent update is observed. Direct input transitions still wake it.
    // Explicit adjacent edit notifications also wake a mechanism even if its
    // sampled state is unchanged. Ordering and intra-tick signal propagation
    // still require a full event scheduler.
    auto mechanism_snapshot = [&](glm::ivec3 p, Block_Types t, uint8_t meta, glm::ivec3 excluded) {
        Mechanism_Snapshot snap;
        const bool actuator=Copper_Automation::actuator(t);
        snap.type=t;snap.facing=meta&7u;
        if(actuator)snap.actuator_faces=64;
        else snap.direct=sim.full_power(p,excluded);
        for(size_t i=0;i<6;++i){
            const auto n=p+kDirs[i];
            if(actuator){
                const auto power=sim.neighbor_power(n,p);
                if(power>0)snap.actuator_faces|=static_cast<uint8_t>(1u<<i);
                snap.direct=std::max(snap.direct,power);
            }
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
        if(notified && m_neighbor_wake_order.erase(k))m_neighbor_cleanup_targets.insert(k);
        const bool changed=notified||inserted||!(it->second==snap);
        it->second=snap;
        return changed;
    };
    // A notification can precede the input that actually triggered the device.
    // Keep the original wake as fallback for polling and incomplete journals.
    std::map<Copper_Logic_Key,uint64_t> activation_order;
    // Process explicitly woken mechanisms before those found only by polling.
    // Unlike std::set iteration this preserves the order in which neighbor
    // updates reached the devices. Idle ticks require no sorting/allocation.
    auto for_each_mechanism_in_wake_order=[&](auto&& fn){
        if(m_neighbor_wake_order.empty()){
            for(const auto& k:resident_nodes)fn(k);
            return;
        }
        std::vector<std::pair<uint64_t,Copper_Logic_Key>> first;
        first.reserve(m_neighbor_wake_order.size());
        // Только потенциально исполняемые узлы. Порядок доставок NC
        // восстанавливается сортировкой по исходному sequence, не по координатам.
        for(const auto& k:resident_nodes){
            const auto wake=m_neighbor_wake_order.find(k);
            if(wake!=m_neighbor_wake_order.end()&&m_nodes.count(k)&&m_neighbor_wakes.count(k))
            {
                const auto edge=activation_order.find(k);
                first.emplace_back(edge==activation_order.end()?wake->second:edge->second,k);
            }
        }
        // Редкий случай: callback из обработки механизмов зарегистрировал
        // новый узел после снимка резидентности. Исходный алгоритм мог
        // обработать его NC в этом же тике; сохраняем такое поведение.
        // На обычных тиках сканировать всю карту спящих W не требуется.
        if(m_node_registration_generation!=node_generation_at_snapshot){
            for(const auto& [k,seq]:m_neighbor_wake_order)
                if(m_nodes.count(k)&&m_neighbor_wakes.count(k)&&
                   !std::binary_search(resident_nodes.begin(),resident_nodes.end(),k))
                    first.emplace_back(seq,k);
        }
        std::sort(first.begin(),first.end());
        std::set<Copper_Logic_Key> prioritized;
        for(const auto& [sequence,k]:first){prioritized.insert(k);fn(k);}
        for(const auto& k:resident_nodes)if(!prioritized.count(k))fn(k);
    };
    // Короткий прямой импульс может закончиться до чтения мира. Журнал
    // восстанавливает только известные входы, не подменяя снимок для QC.
    struct Actuator_Edges {
        uint8_t faces=0;
        bool latched=false, preserve_qc_latch=false, rose=false, unknown=false;
    };
    std::map<Copper_Logic_Key,Actuator_Edges> actuator_edges;
    const bool skip_actuators=!saw_actuator&&m_actuators.empty()&&unchanged_classification();
    if(!m_neighbor_wake_order.empty()){
        std::set<Copper_Logic_Key> input_chunks;
        std::map<Copper_Logic_Key,Copper_Logic_Key> piston_fronts;
        for(const auto& k:resident_nodes){
            if(!m_neighbor_wakes.count(k))continue;
            const auto previous=m_mechanism_snapshots.find(k);
            if(previous==m_mechanism_snapshots.end())continue;
            const auto& snap=previous->second;
            const bool piston=snap.type==Block_Types::Piston||snap.type==Block_Types::Sticky_Piston;
            if(!piston&&(skip_actuators||!snap.actuator_faces))continue;
            const auto p=pos_of(k);
            if(!world.loaded(p.x,p.y,p.z)||sim.type(p)!=previous->second.type||
               (sim.meta(p)&7u)!=previous->second.facing||m_relocated.count(k))continue;
            if(piston){
                if(snap.direct||(sim.meta(p)&Block_Meta::active_bit)||m_retry_pistons.count(k))continue;
                piston_fronts.emplace(k,key_of(p+Copper_Automation::direction(snap.facing)));
                input_chunks.insert(Copper_Resident_Node_Index::chunk_of(k));
                continue;
            }
            const auto faces=static_cast<uint8_t>(previous->second.actuator_faces&63u);
            const bool latched=(sim.meta(p)&Copper_Automation::latched)!=0;
            // Не сбрасываем QC-защёлку от постороннего прямого спада.
            const bool preserve=latched&&(faces==0||sim.mechanism_power(p,0));
            actuator_edges.emplace(k,Actuator_Edges{faces,latched,preserve});
            input_chunks.insert(Copper_Resident_Node_Index::chunk_of(k));
        }
        for(const auto& chunk:input_chunks){
            const auto journal=m_neighbor_delivery_chunks.find(chunk);
            if(journal==m_neighbor_delivery_chunks.end())continue;
            for(size_t index:journal->second){
                const auto& delivery=m_neighbor_deliveries[index];
                if(delivery.consumed)continue;
                const auto wake=m_neighbor_wake_order.find(delivery.target);
                if(wake==m_neighbor_wake_order.end()||delivery.sequence<wake->second)continue;
                const auto piston=piston_fronts.find(delivery.target);
                if(piston!=piston_fronts.end()){
                    if(delivery.actuator_qc||(delivery.direct_sample>0&&delivery.source!=piston->second)){
                        activation_order.emplace(delivery.target,delivery.sequence);
                        piston_fronts.erase(piston);
                    }
                    continue;
                }
                const auto it=actuator_edges.find(delivery.target);
                if(it==actuator_edges.end())continue;
                auto& e=it->second;
                if(e.rose)continue;
                if(delivery.actuator_qc){
                    if(!e.latched){
                        e.rose=true;
                        activation_order.emplace(delivery.target,delivery.sequence);
                    }
                    e.latched=true;
                    e.preserve_qc_latch=true;
                }
                if(e.rose||e.unknown)continue;
                // Следующие образцы не восстанавливают неизвестное состояние
                // проводника в момент доставки. Используем обычный опрос.
                if(delivery.direct_sample<0){e.unknown=true;continue;}
                const auto p=pos_of(delivery.target);
                for(size_t i=0;i<6;++i)if(key_of(p+kDirs[i])==delivery.source){
                    const auto bit=static_cast<uint8_t>(1u<<i);
                    if(delivery.direct_sample>0)e.faces|=bit;
                    else e.faces&=static_cast<uint8_t>(~bit);
                    if(e.faces&&!e.latched){
                        e.latched=true;e.rose=true;
                        activation_order.emplace(delivery.target,delivery.sequence);
                    }
                    else if(!e.faces&&!e.preserve_qc_latch)e.latched=false;
                    break;
                }
            }
        }
    }

    // Срок относится к клетке, даже если в загруженном чанке временно
    // нет устройства. Не исполняем событие в воздухе: по сроку удаляем
    // его, а до срока оно может дождаться устройства прежнего типа.
    std::vector<std::pair<uint64_t,Copper_Logic_Key>> actuator_due;
    if(!m_actuators.empty())for(const auto& k:resident_timers(m_actuators,m_actuator_tick_index)){
        auto it=m_actuators.find(k);
        if(it==m_actuators.end())continue;
        const auto live=sim.type(pos_of(k));
        if(Copper_Automation::actuator(live)&&live!=it->second.type)clear_actuator_tick(k);
        else if(it->second.remaining>1)--it->second.remaining;
        else if(live!=it->second.type)clear_actuator_tick(k);
        else actuator_due.emplace_back(it->second.sequence,k);
    }
    // A later neighbor update must not move a scheduled transfer ahead
    // of an older transfer competing for the same inventory slot.
    std::sort(actuator_due.begin(),actuator_due.end());
    std::set<Copper_Logic_Key> fired;
    for(const auto& [sequence,k]:actuator_due){
        const auto it=m_actuators.find(k);
        if(it==m_actuators.end()||it->second.sequence!=sequence)continue;
        const auto p=pos_of(k);
        if(!world.loaded(p.x,p.y,p.z))continue;
        const auto t=sim.type(p);
        if(t!=it->second.type){clear_actuator_tick(k);continue;}
        fired.insert(k);
        Actuator_Result result{false};
        try {result=world.fire_actuator?world.fire_actuator(p,t,sim.meta(p)):Actuator_Result{true};}
        catch(const std::bad_alloc&) {}
        if(!result.finished)continue;
        clear_actuator_tick(k);
        // The sender's inventory can cross a comparator threshold even
        // when the output was ejected into air.
        for(const auto& pos:{std::optional<glm::ivec3>{p},result.container,result.paired_container})if(pos){
            try {queue_container_meters(world,*pos,2,sim.wire_power);}
            catch(const std::bad_alloc&) {} // Regular sampling remains a fallback.
        }
    }
    if(!skip_actuators)for_each_mechanism_in_wake_order([&](const auto& k){
        const auto p=pos_of(k);if(!world.loaded(p.x,p.y,p.z))return;
        const auto t=sim.type(p);const auto meta=sim.meta(p);
        if(!Copper_Automation::actuator(t))return;
        const bool already_queued=m_actuators.count(k)||fired.count(k);
        const auto snap=mechanism_snapshot(p,t,meta,{0,0,0});
        if(!wake_mechanism(p,snap))return;
        const bool powered=sim.mechanism_power(p,snap.direct);
        const bool latched=(meta&Copper_Automation::latched)!=0;
        const auto early=actuator_edges.find(k);
        if((!already_queued&&early!=actuator_edges.end()&&early->second.rose)||(powered&&!latched))
            schedule_actuator_tick(k,t);
        if(powered!=latched)
            write_block(world,p,t,static_cast<uint8_t>(powered?
                (meta|Copper_Automation::latched):(meta&~Copper_Automation::latched)));
    });
    for(auto it=m_pending_ignitions.begin();it!=m_pending_ignitions.end();){
        const auto p=pos_of(*it);
        if(!world.loaded(p.x,p.y,p.z)){++it;continue;}
        if(sim.type(p)!=Block_Types::Dynamite){it=m_pending_ignitions.erase(it);continue;}
        tnt_candidates.insert(*it);
        ++it;
    }
    for(const auto& k:tnt_candidates){
        const auto p=pos_of(k);
        if((m_pending_ignitions.erase(k)||sim.full_power(p)>0)&&sim.type(p)==Block_Types::Dynamite)
            m_triggered.push_back(p);
    }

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
        } else if(sound_receiver(t)) {
            const auto snapshot=power_snapshot(p,t);
            const bool powered=snapshot.direct>0;
            // Pending direct samples for this receiver were already replayed.
            clear_neighbor_wake(k);
            m_mechanism_snapshots.insert_or_assign(k,snapshot);
            apply_resonator_signal(p,powered);
        } else if (copper_lamp(t)) {
            const auto snapshot=power_snapshot(p,Block_Types::Copper_Lamp);
            m_mechanism_snapshots.insert_or_assign(k,snapshot);
            const bool powered=snapshot.direct>0;
            if(powered&&t==Block_Types::Copper_Lamp)write_block(world,p,Block_Types::Copper_Lamp_On,m);
            else if(!powered&&t==Block_Types::Copper_Lamp_On)
                schedule(p,t,Block_Types::Copper_Lamp,k_lamp_delay_ticks);
            // An already queued deadline remains even after power returns;
            // execution rechecks the current supply before turning off.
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
                    if(piston_set(world,p,t,m,powered,busy,landed_cells,drop_load)){
                        piston_topology_changed=true;
                        if(m_piston_effects){
                            // Primary movement already committed. Do not run a
                            // later cascade on a partially delivered journal.
                            m_wire_power=std::move(sim.wire_power);
                            return;
                        }
                        m_retry_pistons.erase(k);m_short_retractions.erase(k);
                        // Do not wake ourselves on our own head placement/removal.
                        m_mechanism_snapshots[k]=mechanism_snapshot(p,t,sim.meta(p),dir);
                        clear_neighbor_wake(k);
                    }else if(busy||snap.direct>0||active)m_retry_pistons.insert(k);
                    else m_retry_pistons.erase(k);
                }else m_retry_pistons.erase(k);
            }
        // При движении длинной цепи источник может сместиться далеко от
        // основания. Проверяем все реально изменённые клетки, а не только
        // область поршня, и публикуем уровни проводов до следующего event.
        bool wire_affected=false;
        const auto changed_after_piston=m_changed.size();
        for(size_t changed_index=changed_before_piston;
            changed_index<changed_after_piston&&!wire_affected;++changed_index)
            wire_affected=near_wire(m_changed[changed_index],2);
        if(wire_affected)solve_and_refresh_lanterns();
        else if(!memory_lanterns.empty())
            for(size_t i=changed_before_piston;i<changed_after_piston;++i)
                refresh_lanterns_near(m_changed[i]);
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
    if(piston_topology_changed)for(const auto& k:door_candidates)if(!m_gate_rises.count(k)){
        update_single_gate(k,std::nullopt);
        update_door_pair(k,std::nullopt);
    }
    if(!m_retrack.empty()){
        for(const auto& p:m_retrack)track(p);
        // New relocated nodes must participate in the last wire solve.
        gather_resident_nodes(world,resident_nodes);
    }
    // Only actual piston movement can change wire topology here. Lamps and
    // doors are consumers, so do not re-solve the entire network for them.
    // Each piston event already solves the wire network immediately when its
    // block edits can influence a resident wire. A second unconditional solve
    // at the end of the phase repeats the entire network without any new
    // electrical state. Relocated logic nodes are the exception: they are
    // re-registered just above and must participate in a final solve.
    if(piston_topology_changed){
        if(!m_retrack.empty())solve_wires();
        output_changed=true;
    }
    // Hoppers sample the settled block-event state, including the latest
    // wire solve and masks on moving piston cargo. A failed committed
    // piston journal returns above before any inventory transfer.
    if(world.update_hoppers)world.update_hoppers(
        [&](glm::ivec3 p){return sim.full_power(p)>0;},
        // Перенос происходит после обработки диодов. Срок наступит через 2 тика
        // после самого переноса, а не через 2 тика после следующего опроса.
        [&](glm::ivec3 chest){queue_container_meters(world,chest,2,sim.wire_power);});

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
        clear_neighbor_wake(k);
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
    m_wire_certificate=std::move(wire_certificate);
    // Удаляем именно доставленные события. Созданные во время выполнения
    // следующей стадии и оставшиеся для выгруженных чанков сохраняются.
    compact_consumed_deliveries();
    m_retrack.clear();
}

// --- Запись и доступ к миру -------------------------------------------------------------------

void Logic_Manager::write_block(const World_Access& world, glm::ivec3 pos, Block_Types type, uint8_t meta) {
    const Previous_Block old_block{world.type(pos.x,pos.y,pos.z),world.meta(pos.x,pos.y,pos.z)};
    const bool changed=old_block.first!=type||old_block.second!=meta;
    // Двойное NC при синхронном callback Chunk_Manager недопустимо.
    const bool previous=m_internal_world_write;
    m_internal_world_write=true;
    try { world.write(pos.x, pos.y, pos.z, type, meta); }
    catch(...) { m_internal_world_write=previous; throw; }
    m_internal_world_write=previous;
    // Gate writes can fail without an exception at a chunk boundary. Do
    // not publish an observer wake or a change for an uncommitted state.
    if(changed&&Copper_Gates::single(get_block_props(type).shape)&&
       (world.type(pos.x,pos.y,pos.z)!=type||world.meta(pos.x,pos.y,pos.z)!=meta))return;
    if(changed)notify_block_changed(pos,type,meta,world,old_block);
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

// LOGIC_WORLD_ADAPTER_BEGIN
// The production core accepts World_Access and has no concrete world IO.
// The normal game includes this adapter; the native logic fixture links
// the very same simulation translation unit without pulling the world.
#ifndef OPTICRAFT_LOGIC_CORE_ONLY
Logic_Manager::World_Access make_chunk_world(Chunk_Manager& chunks) {
    Logic_Manager::World_Access result{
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
            if(e->type==Block_Entity_Type::Record_Player)return Record_Player::comparator_output(*e);
            if(e->type==Block_Entity_Type::Copper_Assembler)return Copper_Assembler::analog(*e);
            if(e->type==Block_Entity_Type::Infusion_Station)return Copper_Meter::infusion_fullness(*e);
            if(e->type!=Block_Entity_Type::Chest&&e->type!=Block_Entity_Type::Signal_Chest&&e->type!=Block_Entity_Type::Hopper&&e->type!=Block_Entity_Type::Furnace&&e->type!=Block_Entity_Type::Copper_Dispenser&&e->type!=Block_Entity_Type::Copper_Dropper)return std::nullopt;
            const Block_Entity* pair=nullptr;
            if(shared_chest_entity(e->type)&&e->has_pair()){
                const auto q=p+glm::ivec3(e->paired_dx,0,e->paired_dz);const auto qc=chunks.get_chunk_coords_for_world(q.x,q.y,q.z);
                if(chunks.is_chunk_loaded(qc.x,qc.y,qc.z)){auto* a=chunks.get_block_entity(q.x,q.y,q.z);if(a&&a->type==e->type&&a->paired_dx==-e->paired_dx&&a->paired_dz==-e->paired_dz&&block_entity_type_for(chunks.get_block_world(q.x,q.y,q.z))==e->type)pair=a;}
                else return std::nullopt;
            }
            return Copper_Meter::fullness(*e,pair);
        },[&chunks](const std::function<bool(glm::ivec3)>& powered,
                    const std::function<void(glm::ivec3)>& chest_changed){
            chunks.update_hoppers(powered,{},{},chest_changed);
        }};
    result.for_each_loaded_chunk=[&chunks](const std::function<void(glm::ivec3)>& visitor){
        chunks.for_each_loaded_chunk_position(visitor);
    };
    result.echo_delivery_ready=[&chunks](glm::ivec3 p){
        // Java tests the 3x3 simulation columns. OptiCraft streams 32³
        // sections, so use the resident slice at the receiving sensor's Y.
        return Echo_Sensor::adjacent_ready(chunks.get_chunk_coords_for_world(p.x,p.y,p.z),
            [&chunks](int x,int y,int z){return chunks.is_chunk_loaded(x,y,z);});
    };
    result.write_pair=[&chunks](glm::ivec3 a,glm::ivec3 b,Block_Types t,uint8_t ma,uint8_t mb){
        return chunks.set_block_pair_world(a,b,t,ma,mb);
    };
    return result;
}

void Logic_Manager::notify_block_changed(glm::ivec3 pos, Block_Types t, uint8_t m, Chunk_Manager& chunks,
                                         std::optional<Previous_Block> previous) {
    // Формируем функции чтения только для реально отслеживаемой схемы.
    std::optional<World_Access> edit;
    const auto read_at_edit=[&]()->const World_Access&{
        if(!edit){
            edit.emplace();
            edit->type=[&](int x,int y,int z){return chunks.get_block_world(x,y,z);};
            edit->meta=[&](int x,int y,int z){return chunks.get_block_meta_world(x,y,z);};
            edit->write=[&](int x,int y,int z,Block_Types t,uint8_t m){chunks.set_block_world(x,y,z,t,m);};
            edit->loaded=[&](int x,int y,int z){
                if(y<Config::world_min_y||y>Config::world_max_y)return false;
                const auto c=chunks.get_chunk_coords_for_world(x,y,z);
                return chunks.is_chunk_loaded(c.x,c.y,c.z);
            };
            if(previous&&previous->first==Block_Types::Copper_Meter&&t!=Block_Types::Copper_Meter)
                edit->container_signal=make_chunk_world(chunks).container_signal;
        }
        return *edit;
    };
    revise_direct_receiver(!m_internal_world_write&&
                           (t==Block_Types::Observer||direct_receiver_family(t)!=Block_Types::Air||
                            (previous&&((previous->first==Block_Types::Repeater&&!copper_repeater(t))||
                                        (previous->first==Block_Types::Copper_Meter&&t!=Block_Types::Copper_Meter))))?
                           &read_at_edit():nullptr,pos,t,previous);
    notify_edited_block(pos,t,m,[&](glm::ivec3 target,Block_Types expected,glm::ivec3 source,int& sample){
        return capture_mechanism_input(read_at_edit(),target,expected,source,sample);
    },true,(!m_internal_world_write&&!m_diode_nodes.empty()&&capture_wire_source(t,m))?&read_at_edit():nullptr);
    if(!m_internal_world_write&&capture_wire_source(t,m))
        capture_source_wire_edges(read_at_edit(),pos,t,m,previous);
    if(!m_internal_world_write&&copper_repeater(t)&&previous&&!copper_repeater(previous->first))
        admit_native_repeater_placement(read_at_edit(),pos,t,previous);
    if(m_owner_input_edit&&!m_internal_world_write&&!m_diode_nodes.empty()&&changed_edit(t,m,previous)){
        bool nearby=false;
        for(const auto d:k_neighbor_change_order)
            if(m_diode_nodes.count(key_of(pos+d))){nearby=true;break;}
        if(nearby)schedule_owner_direct_repeater(read_at_edit(),pos,t,m,previous);
    }
    if(!m_internal_world_write&&!m_nodes.empty()&&dot_normalization_candidate(t,m,previous)){
        bool tracked=m_nodes.contains(key_of(pos));
        const glm::ivec3 up{0,1,0};
        if(!tracked&&wire_topology_edit(t,m,previous)){
            tracked=m_nodes.contains(key_of(pos-up))||m_nodes.contains(key_of(pos+up));
            for(const auto d:Copper_Wire_Topology::cardinal)
                for(int dy:{-1,0,1})
                    if(!tracked)tracked=m_nodes.contains(key_of(pos+d+glm::ivec3(0,dy,0)));
        }
        if(tracked)normalize_wire_dot_on_edit(read_at_edit(),pos,t,m,previous);
    }
}
#endif // OPTICRAFT_LOGIC_CORE_ONLY
