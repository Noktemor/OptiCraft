#include "world/enchanting/Silk_Mining.h"
#include "world/storage/Silk_Text.h"
#include "entities/effects/Tipped_Arrow_Rules.h"
#include "world/storage/Coffer_Payload.h"
#include "mobs/Mob_Hit_Zone.h"
#include "core/game/Tick.h"
#include "entities/hostile/Hostile_Extras.h"
#include "utils/configs/Config_Effects.h"
#include "utils/configs/Config_Items.h"
#include "utils/configs/Config_Mobs.h"
#include "utils/configs/Config_World.h"
#include "entities/items/Dropped_Item.h"
#include "physics/Liquid_Physics.h"
#include "entities/player/Item_Stack_Transfer.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/blocks/Block_Types.h"
#include "world/blocks/Block_Shapes.h"
#include "world/logic/Copper_Button.h"
#include "world/crafting/Crop_Manager.h"
#include "world/crafting/Cocoa_Pods.h"
#include "math/Math_Helpers.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <iomanip>
#include <istream>
#include <ostream>
#include <locale>
#include <stdexcept>
#include "entities/items/Dropped_Item_Merge.h"

namespace {
    constexpr float k_half = Config::dropped_item_size * 0.5f;
    // Размеры именно КАРТИНКИ (хитбокс — Config::dropped_item_size): в Minecraft предмет на земле
    // тоже нарисован крупнее своей коллизии.
    constexpr float k_render_cube = 0.30f;
    constexpr float k_render_sprite = 0.45f;
    constexpr float k_collect_duration = 0.15f;
    constexpr float k_merge_interval = 0.25f;

    // Куб рисуется только для «настоящих» блоков; предметы и крестообразную флору (цветы, трава)
    // показываем плоским спрайтом — так же, как это делает Minecraft.
    bool draws_as_sprite(const Block_Properties& props) {
        return props.is_item || props.mesh_style == Block_Mesh_Style::XStyle;
    }

    glm::vec3 rotate_y(const glm::vec3& v, float cos_yaw, float sin_yaw) {
        return glm::vec3(v.x * cos_yaw + v.z * sin_yaw, v.y, -v.x * sin_yaw + v.z * cos_yaw);
    }

    void emit_quad(std::vector<Chunk_Vertex>& out,
                   const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& p2, const glm::vec3& p3,
                   const glm::vec3& normal, const glm::vec4& uv, float light) {
        // uv = (u_min, v_min, u_max, v_max): p0 — левый низ спрайта, p2 — правый верх.
        const Chunk_Vertex v0{p0.x, p0.y, p0.z, uv.x, uv.y, normal.x, normal.y, normal.z, light};
        const Chunk_Vertex v1{p1.x, p1.y, p1.z, uv.z, uv.y, normal.x, normal.y, normal.z, light};
        const Chunk_Vertex v2{p2.x, p2.y, p2.z, uv.z, uv.w, normal.x, normal.y, normal.z, light};
        const Chunk_Vertex v3{p3.x, p3.y, p3.z, uv.x, uv.w, normal.x, normal.y, normal.z, light};
        out.push_back(v0); out.push_back(v1); out.push_back(v2);
        out.push_back(v0); out.push_back(v2); out.push_back(v3);
    }
}

Item_Stack roll_block_drop(Block_Types block, std::mt19937& rng) {
        if(Cocoa_Pods::pod(block))return {Block_Types::Cocoa_Beans,Cocoa_Pods::beans(block)};
    const Block_Properties& props = get_block_props(block);
    if (props.drop_id == 0 || props.drop_count <= 0) return {};

    if (props.drop_chance < 1.0f) {
        std::uniform_real_distribution<float> chance(0.0f, 1.0f);
        if (chance(rng) >= props.drop_chance) return {};
    }

    const Block_Types dropped = props.drop_id < 0 ? block : static_cast<Block_Types>(props.drop_id);
    if (dropped == Block_Types::Air) return {};
    int count = props.drop_count;
    if (props.drop_count_max > props.drop_count) {
        std::uniform_int_distribution<int> amount(props.drop_count, props.drop_count_max);
        count = amount(rng);
    }
    return Item_Stack{dropped, count};
}

Dropped_Item_Manager::Dropped_Item_Manager()
    : m_rng(std::random_device{}()) {
}

void Dropped_Item_Manager::spawn(const Item_Stack& stack, const glm::vec3& position,
                                 const glm::vec3& velocity, float pickup_delay) {
    if (stack.is_empty()) return;

    std::uniform_real_distribution<float> phase_dist(0.0f, 6.2831853f);

    Dropped_Item item;
    item.stack = stack;
    item.position = position;
    item.velocity = velocity;
    item.pickup_delay = pickup_delay;
    m_items.push_back(std::move(item));
    m_items.back().phase = phase_dist(m_rng);
}

bool Dropped_Item_Manager::prepare_stack_batch(std::span<const Item_Stack> stacks,const glm::vec3& p,
                                               const glm::vec3& v,float delay,std::function<void()>& commit){
    try {
        auto prepared=std::make_shared<std::vector<Dropped_Item>>();
        prepared->reserve(stacks.size());
        std::uniform_real_distribution<float> phase(0.f,6.2831853f);
        for(const auto& stack:stacks)if(!stack.is_empty()){
            Dropped_Item item;
            item.stack=stack;item.position=p;item.velocity=v;item.pickup_delay=delay;item.phase=phase(m_rng);
            prepared->push_back(std::move(item));
        }
        m_items.reserve(m_items.size()+prepared->size());
        commit=[this,prepared=std::move(prepared)]{
            for(auto& d:*prepared)m_items.push_back(std::move(d));
            prepared->clear();
        };
        return true;
    }catch(const std::bad_alloc&){return false;}
}

void Dropped_Item_Manager::spawn_block_drops(const glm::ivec3& block_pos, Block_Types block,
                                             const std::vector<Item_Stack>& container_contents) {
    std::uniform_real_distribution<float> offset(-0.2f, 0.2f);
    std::uniform_real_distribution<float> speed(-1.6f, 1.6f);

    // Центр блока, чуть ниже середины: хитбокс предмета целиком внутри клетки сломанного блока.
    const glm::vec3 center(static_cast<float>(block_pos.x) + 0.5f,
                           static_cast<float>(block_pos.y) + 0.5f - k_half,
                           static_cast<float>(block_pos.z) + 0.5f);

    auto pop = [&](const Item_Stack& stack) {
        if (stack.is_empty()) return;
        spawn(stack,
              center + glm::vec3(offset(m_rng), 0.0f, offset(m_rng)),
              glm::vec3(speed(m_rng), 3.5f, speed(m_rng)));
    };

    pop(roll_block_drop(block, m_rng));
    for (const Item_Stack& stack : container_contents) {
        pop(stack);
    }
}

bool Dropped_Item_Manager::prepare_player_drops(glm::ivec3 pos, Block_Types block,
    bool harvested, int fortune, const std::vector<Item_Stack>& contents,
    std::function<void()>& commit,bool silk) {
    // The live RNG and item vector are not changed until a successful world edit.
    try {
        auto rng=m_rng;
        std::vector<Dropped_Item> staged;
        staged.reserve(contents.size()+5);
        const glm::vec3 center=glm::vec3(pos)+glm::vec3(.5f,.5f-k_half,.5f);
        std::uniform_real_distribution<float> offset(-.2f,.2f), speed(-1.6f,1.6f), phase(0.f,6.2831853f);
        auto pop=[&](Item_Stack stack, int xp=0) {
            if (stack.is_empty()) return;
            Dropped_Item item;
            item.stack=std::move(stack);
            item.position=center+glm::vec3(offset(rng),0.f,offset(rng));
            item.velocity=glm::vec3(speed(rng),3.5f,speed(rng));
            item.pickup_delay=xp ? .25f : Config::dropped_item_pickup_delay;
            item.phase=phase(rng);
            item.experience=xp;
            staged.push_back(std::move(item));
        };
        using B=Block_Types;
        if(silk&&harvested&&fortune==0&&contents.empty()&&Silk_Mining::tool_for(block)!=Tool_Type::None){
            pop({block,1}); // no ordinary roll, Fortune increment or ore XP
        } else if (Crop_Manager::is_crop_block(block)) {
            const bool mature=Crop_Manager::is_mature(block);
            const auto kind=Crop_Manager::kind_of(block);
            auto roll=[&](int lo,int hi){return std::uniform_int_distribution<int>(lo,hi)(rng);};
            if(const auto seed=Crop_Manager::stem_seed(kind);seed!=B::Air)pop({seed,mature?roll(1,3):1});
            else if(kind==Crop_Kind::Cocoa)pop({B::Cocoa_Beans,Cocoa_Pods::beans(block)});
            else if(kind==Crop_Kind::Nether_Wart)
                pop({B::Nether_Wart,mature?roll(2,4)+roll(0,std::clamp(fortune,0,3)):1});
            else if(kind==Crop_Kind::Beetroot){
                if(mature)pop({B::Beetroot,1});
                pop({B::Beetroot_Seeds,mature?roll(1,4):1});
            }
            else if(kind==Crop_Kind::Carrot||kind==Crop_Kind::Potato)
                pop({kind==Crop_Kind::Carrot?B::Carrot:B::Potato,mature?roll(2,4):1});
            else if(mature){pop({B::Wheat,1});pop({B::Wheat_Seeds,roll(1,3)});}
            else pop({B::Wheat_Seeds,1});
        } else {
            B sapling=B::Air;
            switch(block){
                case B::Oak_Leaf:sapling=B::Oak_Sapling;break;
                case B::Birch_Leaves:sapling=B::Birch_Sapling;break;
                case B::Spruce_Leaves:sapling=B::Spruce_Sapling;break;
                case B::Jungle_Leaves:sapling=B::Jungle_Sapling;break;
                case B::Acacia_Leaves:sapling=B::Acacia_Sapling;break;
                case B::Slimewood_Leaves:sapling=B::Slimewood_Sapling;break;
                default:break;
            }
            if(sapling!=B::Air){
                std::uniform_real_distribution<float> chance(0.f,1.f);
                if(chance(rng)<.05f)pop({sapling,1});
                if(chance(rng)<.02f)pop({B::Stick,1});
                if(block==B::Oak_Leaf&&chance(rng)<.01f)pop({B::Apple,1});
            }
            if(harvested&&block==B::Melon){
                const auto roll=[&](int a,int b){return std::uniform_int_distribution<int>(a,b)(rng);};
                pop({B::Melon_Slice,Gourd_Rules::melon_slices(roll,fortune)});
            }else if(harvested&&block==B::Sea_Lantern){
                const auto roll=[&](int a,int b){return std::uniform_int_distribution<int>(a,b)(rng);};
                const int crystals=roll(2,3)+roll(0,std::clamp(fortune,0,3));
                pop({B::Prismarine_Crystals,std::min(5,crystals)});
            }else if(harvested&&block==B::Glowstone){
                const auto roll=[&](int a,int b){return std::uniform_int_distribution<int>(a,b)(rng);};
                const int base=roll(2,4);
                const int bonus=roll(0,std::clamp(fortune,0,3));
                pop({B::Glowstone_Dust,std::min(4,base+bonus)});
            }else if(harvested&&block==B::Nether_Quartz){
                // One crystal at base. Fortune gives the vanilla ore
                // multiplier: 1 + max(0, uniform[0, level + 1] - 1).
                const auto roll=[&](int a,int b){return std::uniform_int_distribution<int>(a,b)(rng);};
                const int bonus=std::max(0,roll(0,std::clamp(fortune,0,3)+1)-1);
                pop({B::Quartz_Crystal,1+bonus});
                pop({B::Experience_Orb,1},roll(2,5));
            }else if(harvested)pop(roll_block_drop(block,rng));
            for(const auto& stack:contents)pop(stack);
            if(harvested&&(block==B::Lapis_Ore||block==B::Coal_Ore||block==B::Diamond_Ore)){
                if(fortune>0){
                    const int extra=std::uniform_int_distribution<int>(0,fortune)(rng);
                    const auto& ore=get_block_props(block);
                    if(extra>0&&ore.drop_id>0)pop({static_cast<B>(ore.drop_id),extra});
                }
                pop({B::Experience_Orb,1},block==B::Diamond_Ore?5:2);
            }
        }
        reserve_publication(staged.size());
        commit=[this,staged=std::move(staged),rng=std::move(rng),done=false]() mutable {
            if(done)return;
            done=true;
            m_rng=rng;
            for(auto& item:staged)m_items.push_back(std::move(item));
            staged.clear();
        };
        return true;
    } catch(const std::bad_alloc&) {return false;}
}

bool Dropped_Item_Manager::prepare_piston_drops(
    const std::vector<std::pair<glm::ivec3,Block_Types>>& blocks,
    std::function<void()>& commit) {
    try {
        auto rng=m_rng;
        std::vector<Dropped_Item> staged;
        staged.reserve(blocks.size());
        std::uniform_real_distribution<float> offset(-0.2f,0.2f), speed(-1.6f,1.6f), phase(0.f,6.2831853f);
        for(const auto& [pos,type]:blocks){
            auto stack=roll_block_drop(type,rng);
            if(stack.is_empty())continue;
            const glm::vec3 center(float(pos.x)+.5f,float(pos.y)+.5f-k_half,float(pos.z)+.5f);
            const auto prepare=[&](glm::vec3 position,glm::vec3 velocity){
                Dropped_Item item;
                item.stack=std::move(stack);item.position=position;item.velocity=velocity;
                item.pickup_delay=Config::dropped_item_pickup_delay;item.phase=phase(rng);
                staged.push_back(std::move(item));
            };
            prepare(center+glm::vec3(offset(rng),0.f,offset(rng)),glm::vec3(speed(rng),3.5f,speed(rng)));
        }
        // This may move existing item objects. No displacement pointers have
        // been captured yet. Commit is synchronous on the simulation owner.
        reserve_publication(staged.size());
        commit=[this,staged=std::move(staged),rng=std::move(rng),committed=false]() mutable {
            if(committed)return;
            committed=true;
            m_rng=rng;
            for(auto& item:staged)m_items.push_back(std::move(item));
            staged.clear();
        };
        return true;
    }catch(const std::bad_alloc&){return false;}
}

bool Dropped_Item_Manager::prepare_blast_drops(const std::vector<Blast_Loot>& loot,
    glm::vec3 center, float radius, std::function<void()>& commit) {
    try {
        auto rng=m_rng;
        std::vector<Dropped_Item> staged;
        staged.reserve(loot.size());
        std::uniform_real_distribution<float> offset(-.2f,.2f), speed(-1.6f,1.6f), phase(0.f,6.2831853f);
        for (const auto& entry:loot) {
            const glm::vec3 pos=glm::vec3(entry.pos)+glm::vec3(.5f,.5f-k_half,.5f);
            auto pop=[&](Item_Stack stack) {
                if (stack.is_empty()) return;
                Dropped_Item item;
                item.stack=std::move(stack);
                item.position=pos+glm::vec3(offset(rng),0.f,offset(rng));
                item.velocity=glm::vec3(speed(rng),3.5f,speed(rng));
                item.pickup_delay=Config::dropped_item_pickup_delay;
                item.phase=phase(rng);
                staged.push_back(std::move(item));
            };
            if (entry.block!=Block_Types::Air) pop(roll_block_drop(entry.block,rng));
            for (const auto& stack:entry.contents) pop(stack);
        }
        const auto affected=[center,radius](const Dropped_Item_Residency::Key& k){
            const double r=std::abs(double(radius));
            for(int axis=0;axis<3;++axis){
                const double width=axis==1?Config::chunk_height:Config::chunk_size;
                const double low=double(k[axis])*width+(axis==1?k_half:0.f);
                // Include floating-point rounding in the actual position/delta test.
                const double pad=4.0*std::numeric_limits<float>::epsilon()*
                    (std::abs(low)+std::abs(double(center[axis]))+r+width)+1.0;
                if(double(center[axis])+r+pad<low||double(center[axis])-r-pad>low+width)return false;
            }return true;
        };
        if(!m_dormant.prepare_edit_async(affected))return false;
        reserve_publication(staged.size());
        commit=[this,center,radius,affected,staged=std::move(staged),rng=std::move(rng),done=false]() mutable {
            if (done) return;
            done=true;
            m_rng=rng;
            // Only items already present when the blast commits can be hit by it.
            // Collected items and projectiles/XP are not ordinary physical block loot.
            auto destroyed=[&](const Dropped_Item& item) {
                const auto delta=item.position+glm::vec3(0.f,k_half,0.f)-center;
                return !item.collecting && !item.thrown && item.experience==0 &&
                    item.stack.type!=Block_Types::Sun_Halo && glm::dot(delta,delta)<radius*radius;
            };
            std::erase_if(m_items,destroyed);
            m_dormant.erase_prepared(affected,destroyed);
            for (auto& item:staged) m_items.push_back(std::move(item));
            staged.clear();
        };
        return true;
    } catch (const std::bad_alloc&) { return false; }
}

void Dropped_Item_Manager::spawn_from_mob(const glm::vec3& mob_position, const Item_Stack& stack) {
    std::uniform_real_distribution<float> speed(-1.2f, 1.2f);
    spawn(stack,
          mob_position + glm::vec3(0.0f, 0.4f, 0.0f),
          glm::vec3(speed(m_rng), 4.0f, speed(m_rng)));
}

bool Dropped_Item_Manager::prepare_mob_drop(const glm::vec3& position, const Item_Stack& stack,
                                          std::function<void()>& commit) {
    if (stack.is_empty()) return false;
    try {
        auto rng = m_rng;
        std::uniform_real_distribution<float> speed(-1.2f,1.2f), phase(0.f,6.2831853f);
        Dropped_Item item;
        item.stack=stack;
        item.position=position+glm::vec3(0.f,.4f,0.f);
        item.velocity=glm::vec3(speed(rng),4.f,speed(rng));
        item.pickup_delay=Config::dropped_item_pickup_delay;
        item.phase=phase(rng);
        reserve_publication(1);
        commit=[this,item=std::move(item),rng=std::move(rng),done=false]() mutable {
            if(done) return;
            done=true;
            m_rng=rng;
            m_items.push_back(std::move(item));
        };
        return true;
    } catch(const std::bad_alloc&) { return false; }
}

bool Dropped_Item_Manager::prepare_mob_rewards(const glm::vec3& pos,
    std::span<const Item_Stack> loot, int amount, std::function<void()>& commit) {
    commit = {};
    if (amount < 0) return false;
    try {
        auto rng = m_rng;
        std::vector<Dropped_Item> staged;
        const auto orb_count = size_t(amount / 7) + size_t(amount % 7 != 0);
        if (orb_count > staged.max_size() || loot.size() > staged.max_size() - orb_count) return false;
        staged.reserve(loot.size() + orb_count);
        std::uniform_real_distribution<float> speed(-1.2f,1.2f), v(-1.f,1.f), phase(0.f,6.2831853f);
        for (const auto& stack : loot) {
            if (stack.is_empty()) continue;
            Dropped_Item item;
            item.stack = stack;
            item.position = pos + glm::vec3(0.f,.4f,0.f);
            item.velocity = glm::vec3(speed(rng),4.f,speed(rng));
            item.pickup_delay = Config::dropped_item_pickup_delay;
            item.phase = phase(rng);
            staged.push_back(std::move(item));
        }
        while (amount > 0) {
            Dropped_Item item;
            item.stack = {Block_Types::Experience_Orb,1};
            item.experience = std::min(amount,7);
            amount -= item.experience;
            item.position = pos + glm::vec3(v(rng)*.25f,.4f,v(rng)*.25f);
            item.velocity = glm::vec3(v(rng),3.f,v(rng));
            item.pickup_delay = .25f;
            item.phase = phase(rng);
            staged.push_back(std::move(item));
        }
        reserve_publication(staged.size());
        commit = [this, staged=std::move(staged), rng=std::move(rng), done=false]() mutable {
            if (done) return;
            done = true;
            m_rng = rng;
            for (auto& item : staged) m_items.push_back(std::move(item));
        };
        return true;
    } catch (const std::bad_alloc&) { return false; }
      catch (const std::length_error&) { return false; }
}

void Dropped_Item_Manager::spawn_experience(const glm::vec3& pos, int amount) {
    if (amount<=0) return;
    std::function<void()> commit;
    if (prepare_mob_rewards(pos, {}, amount, commit)) commit();
    else throw std::bad_alloc(); // preserve failure signal, never publish a partial XP batch
}

namespace {
    bool persistent_drop(const Dropped_Item& item) noexcept {
        return item.recovery==Arrow_Recovery::Normal&&!item.thrown&&!item.collecting&&!item.shattered&&!item.stack.is_empty();
    }
    bool valid_button_anchor(const Dropped_Item& item) {
        if(!item.button_anchor)return true;
        const auto& a=*item.button_anchor;
        return Arrow_Ammo::arrow(item.stack.type)&&item.stack.count==1&&a.mount<=5&&
            Block_Registry::get_instance().is_known(static_cast<Block_ID>(a.type))&&Copper_Button::wooden(a.type)&&
            a.pos.x>-16000000&&a.pos.x<16000000&&a.pos.z>-16000000&&a.pos.z<16000000&&
            a.pos.y>=Config::world_min_y&&a.pos.y<=Config::world_max_y&&
            glm::all(glm::lessThan(glm::abs(item.position-glm::vec3(a.pos)),glm::vec3(2.f)));
    }
    bool valid_drop(const Dropped_Item& item) {
        const auto& s=item.stack;
        const auto bounded=[](glm::vec3 p){
            return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&
                std::abs(p.x)<1.e9f&&std::abs(p.y)<1.e9f&&std::abs(p.z)<1.e9f;
        };
        return !s.is_empty() && valid_button_anchor(item) && valid_survey_ref(s) && valid_book_payload(s) && valid_anvil_work(s) &&
            Enchanting::valid_registered_ranks(s) && Block_Registry::get_instance().is_known(static_cast<Block_ID>(s.type)) &&
            s.damage>=0 &&
            s.custom_name.size()<=4096 && item.experience>=0 &&
            ((s.type==Block_Types::Experience_Orb)==(item.experience>0)) &&
            bounded(item.position)&&bounded(item.velocity)&&std::isfinite(item.age)&&item.age>=0.f&&
            std::isfinite(item.pickup_delay)&&item.pickup_delay>=0.f&&std::isfinite(item.phase);
    }
}

bool Dropped_Item_Codec::write(std::ostream& out,const Dropped_Item& item){
    if(!persistent_drop(item)||!valid_drop(item))return false;
    out.imbue(std::locale::classic());
    out<<std::setprecision(std::numeric_limits<float>::max_digits10);
    const auto& s=item.stack;
    out<<static_cast<unsigned>(s.type)<<' '<<s.count<<' '<<s.damage<<" 0 0 0 0 0 0 0 ";
    // Avoid std::quoted's temporary formatting buffer (silent OOM on some
    // standard libraries). The output grammar remains exactly the same.
    out.put('"');for(char c:s.custom_name){if(c=='"'||c=='\\')out.put('\\');out.put(c);}out.put('"');
    out<<' '<<item.experience<<' ' 
        <<item.position.x<<' '<<item.position.y<<' '<<item.position.z<<' '
        <<item.velocity.x<<' '<<item.velocity.y<<' '<<item.velocity.z<<' '
        <<item.age<<' '<<item.pickup_delay<<' '<<item.phase<<' '<<int(item.on_ground);
    if(s.type==Block_Types::Rift_Coffer){out<<' ';Coffer_Payload::write_hex(out,s);}
    if(s.survey_id)out<<' '<<s.survey_id;
    if(const auto& a=item.button_anchor)
        out<<" pin "<<a->pos.x<<' '<<a->pos.y<<' '<<a->pos.z<<' '<<static_cast<unsigned>(a->type)<<' '<<unsigned(a->mount);
    Silk_Text::write_suffix(out,s);
    out<<'\n';
    return bool(out);
}

namespace {
    // Bound malformed names before allocating their entire input length.
    bool read_drop_name(std::istream& in,std::string& name){
        constexpr size_t max_name=4096;
        in>>std::ws;
        if(in.peek()!='"'){
            return bool(in>>std::setw(static_cast<int>(max_name+1))>>name)&&name.size()<=max_name;
        }
        in.get();name.clear();
        for(;;){
            int c=in.get();
            if(c==std::char_traits<char>::eof())return false;
            if(c=='"')return true;
            if(c=='\\'){c=in.get();if(c==std::char_traits<char>::eof())return false;}
            if(name.size()==max_name)return false;
            name.push_back(static_cast<char>(c));
        }
    }
}

bool Dropped_Item_Codec::read(std::istream& in,Dropped_Item& item){
    // Isolate the complete row first: no formatted token or quoted name can
    // silently continue into a following world drop.
    std::string line;
    if(!std::getline(in>>std::ws,line)||line.size()>Coffer_Payload::hex_limit+8192)return false;
    std::istringstream row(line);row.imbue(std::locale::classic());
    Dropped_Item next;
    auto& s=next.stack;unsigned id=0;int ground=0;
    if(!(row>>id>>s.count>>s.damage>>s.enchant_durability>>s.enchant_efficiency>>s.enchant_fortune
         >>s.enchant_sharpness>>s.enchant_protection>>s.enchant_looting>>s.enchant_feather_falling
         )||!read_drop_name(row,s.custom_name)||
         !(row>>next.experience>>next.position.x>>next.position.y>>next.position.z
         >>next.velocity.x>>next.velocity.y>>next.velocity.z>>next.age>>next.pickup_delay>>next.phase>>ground))return false;
    if(id>std::numeric_limits<Block_ID>::max()||(ground!=0&&ground!=1))return false;
    s.type=static_cast<Block_Types>(id);next.on_ground=ground!=0;
    if(s.type==Block_Types::Rift_Coffer&&!Coffer_Payload::read_token(row,s))return false;
    if(s.type==k_filled_survey_map&&!(row>>s.survey_id))return false;
    if(Arrow_Ammo::arrow(s.type)&&!row.eof()){
        while(Silk_Text::horizontal_space(row.peek()))row.get();
        if(row.peek()=='p'){
            const auto start=row.tellg();
            std::string tag;
            if(!(row>>std::setw(6)>>tag))return false;
            if(tag=="pin"){
                Arrow_Button_Anchor a{};unsigned type=0,mount=0;
                if(!(row>>a.pos.x>>a.pos.y>>a.pos.z>>type>>mount)||
                   type>std::numeric_limits<Block_ID>::max()||mount>5)return false;
                a.type=static_cast<Block_Types>(type);a.mount=static_cast<uint8_t>(mount);
                next.button_anchor=a;
            }else{
                row.clear();row.seekg(start); // not an arrow pin; common suffix parser owns it
            }
        }
    }
    if(!Silk_Text::read_suffix(row,s)||!valid_drop(next))return false;
    item=std::move(next);return true;
}

bool Dropped_Item_Codec::equal(const Dropped_Item& a,const Dropped_Item& b) noexcept {
    const auto& x=a.stack;const auto& y=b.stack;
    return x.type==y.type&&x.survey_id==y.survey_id&&x.count==y.count&&x.damage==y.damage&&x.anvil_work==y.anvil_work&&
        Enchanting::same_ranks(x,y)&&same_book_payload(x,y)&&x.custom_name==y.custom_name&&Coffer_Payload::equal(x,y)&&
        a.experience==b.experience&&a.position==b.position&&a.velocity==b.velocity&&
        a.age==b.age&&a.pickup_delay==b.pickup_delay&&a.phase==b.phase&&a.on_ground==b.on_ground&&
        a.button_anchor==b.button_anchor&&a.recovery==b.recovery;
}

void Dropped_Item_Manager::save(std::ostream& out) const {
    out.imbue(std::locale::classic());
    out<<"OC_DROPS 1 "<<(std::count_if(m_items.begin(),m_items.end(),persistent_drop)+m_dormant.size())<<'\n';
    auto write=[&](const Dropped_Item& item){if(out&&!Dropped_Item_Codec::write(out,item))out.setstate(std::ios::failbit);};
    for(const auto& item:m_items)if(persistent_drop(item))write(item);
    if(!m_dormant.for_each(write))out.setstate(std::ios::failbit);
}

bool Dropped_Item_Manager::load(std::istream& in) {
    try {
        in.imbue(std::locale::classic());
        std::string magic; unsigned version=0; size_t count=0;
        if(!(in>>magic>>version>>count)||magic!="OC_DROPS"||version!=1)return false;
        std::vector<Dropped_Item> loaded;
        for(size_t i=0;i<count;++i){Dropped_Item item;if(!Dropped_Item_Codec::read(in,item))return false;loaded.push_back(std::move(item));}
        in>>std::ws;
        if(in.bad()||!in.eof())return false;
        m_items.swap(loaded);m_dormant.clear();m_thrown_hits.clear();m_pickup_sound=m_xp_sound=false;
        m_time=m_merge_timer=0.f;
        return true;
    } catch(const std::exception&) {return false;}
}

bool Dropped_Item_Manager::load_streaming(std::istream& in,std::FILE* (*scratch_factory)()) {
    try {
        in.imbue(std::locale::classic());
        std::string magic; unsigned version=0; size_t count=0;
        if(!(in>>std::setw(9)>>magic>>version>>count)||magic!="OC_DROPS"||version!=1)return false;
        Dropped_Item_Residency::Store<Dropped_Item,Dropped_Item_Codec> staged(scratch_factory);
        std::vector<Dropped_Item> batch;
        constexpr size_t limit=256;
        batch.reserve(limit);
        std::optional<Dropped_Item_Residency::Key> current;
        auto flush=[&]{
            if(batch.empty())return true;
            if(!staged.import_batch(*current,batch))return false;
            batch.clear();return true;
        };
        for(size_t i=0;i<count;++i){
            Dropped_Item item;
            if(!Dropped_Item_Codec::read(in,item))return false;
            // The old active-array update removes already expired or void drops.
            // Do not park them forever in inaccessible dormant buckets.
            if(item.age>=Config::dropped_item_lifetime||item.position.y<float(Config::world_min_y)-8.f)continue;
            const auto k=Dropped_Item_Residency::key(item.position);
            if(!k)return false;
            if(current!=k){if(!flush())return false;current=k;}
            batch.push_back(std::move(item));
            if(batch.size()==limit&&!flush())return false;
        }
        in>>std::ws;
        if(in.bad()||!in.eof()||!flush())return false;
        m_dormant.replace_with_import(staged);
        std::vector<Dropped_Item>().swap(m_items);
        m_thrown_hits.clear();m_pickup_sound=m_xp_sound=false;
        m_time=m_merge_timer=0.f;
        return true;
    }catch(const std::exception&){return false;}
}

bool Dropped_Item_Manager::collides_at(const glm::vec3& position, const Chunk_Manager& chunk_manager) const {
    constexpr float epsilon = 0.001f;

    const int min_x = static_cast<int>(std::floor(position.x - k_half + epsilon));
    const int max_x = static_cast<int>(std::floor(position.x + k_half - epsilon));
    const int min_y = static_cast<int>(std::floor(position.y + epsilon));
    const int max_y = static_cast<int>(std::floor(position.y + Config::dropped_item_size - epsilon));
    const int min_z = static_cast<int>(std::floor(position.z - k_half + epsilon));
    const int max_z = static_cast<int>(std::floor(position.z + k_half - epsilon));

    for (int y = min_y; y <= max_y; ++y) {
        for (int z = min_z; z <= max_z; ++z) {
            for (int x = min_x; x <= max_x; ++x) {
                if (get_block_props(chunk_manager.get_block_world(x, y, z)).is_solid) {
                    return true;
                }
            }
        }
    }
    return false;
}

const Chunk* Dropped_Item_Manager::resident_chunk_at(const glm::vec3& position, const Chunk_Manager& chunk_manager) const {
    const int wx = static_cast<int>(std::floor(position.x));
    const int wy = static_cast<int>(std::floor(position.y));
    const int wz = static_cast<int>(std::floor(position.z));
    return chunk_manager.get_chunk(
        Math_Helpers::floor_div(wx, Config::chunk_size),
        Math_Helpers::floor_div(wy, Config::chunk_height),
        Math_Helpers::floor_div(wz, Config::chunk_size));
}

bool Dropped_Item_Manager::is_chunk_loaded_at(const glm::vec3& position, const Chunk_Manager& chunk_manager) const {
    return resident_chunk_at(position, chunk_manager) != nullptr;
}

void Dropped_Item_Manager::simulate(Dropped_Item& item, float delta_time, const Chunk_Manager& chunk_manager, const Chunk& resident) {
    // A proof is valid only for the exact fixed step and unchanged voxel storage.
    // Chunk instance IDs distinguish unload/reload even when block versions match.
    const bool stationary = delta_time == Tick::SECONDS && item.on_ground && item.velocity == glm::vec3(0.f);
    if (stationary && item.rest_instance != 0 && item.rest_instance == resident.get_instance_id() &&
        item.rest_blocks_version == resident.get_blocks_version()) return;
    item.rest_instance = item.rest_blocks_version = 0;
    const glm::vec3 start = item.position;
    // Оказался внутри твёрдого блока (например, игрок поставил блок прямо на предмет) —
    // выталкиваем вверх, иначе он застрял бы в стене навсегда.
    const bool embedded = collides_at(item.position, chunk_manager);
    if (embedded) {
        for (int i = 0; i < 8 && collides_at(item.position, chunk_manager); ++i) {
            item.position.y += 0.25f;
        }
        item.velocity = glm::vec3(0.0f);
    }

    const Block_Types block_at_center = chunk_manager.get_block_world(
        static_cast<int>(std::floor(item.position.x)),
        static_cast<int>(std::floor(item.position.y + k_half)),
        static_cast<int>(std::floor(item.position.z)));
    const bool in_liquid = get_block_props(block_at_center).state == Block_State::Liquid;

    if (in_liquid) {
        // Ореол быстро всплывает в лаве: его можно подобрать после взрыва рядом с лавой.
        const float rise=block_at_center==Block_Types::Lava&&item.stack.type==Block_Types::Sun_Halo ? 3.f : 1.2f;
        item.velocity.y += (rise - item.velocity.y) * std::min(1.0f, 4.0f * delta_time);
        const float water_drag = std::exp(-3.0f * delta_time);
        item.velocity.x *= water_drag;
        item.velocity.z *= water_drag;
    } else {
        item.velocity.y = std::max(Config::mob_max_fall_speed,
                                   item.velocity.y + Config::mob_gravity * delta_time);
        // Трение: по земле предмет быстро останавливается, в воздухе почти не тормозит.
        const float drag = std::exp(-(item.on_ground ? 10.0f : 0.4f) * delta_time);
        item.velocity.x *= drag;
        item.velocity.z *= drag;
    }
    if (std::abs(item.velocity.x) < 0.01f) item.velocity.x = 0.0f;
    if (std::abs(item.velocity.z) < 0.01f) item.velocity.z = 0.0f;

    // Быстро падающий предмет за один кадр может пролететь несколько блоков и «просочиться»
    // сквозь тонкий пол — двигаем его подшагами не длиннее ~0.2 блока.
    const float max_move = std::max({std::abs(item.velocity.x), std::abs(item.velocity.y),
                                     std::abs(item.velocity.z)}) * delta_time;
    const int steps = std::clamp(static_cast<int>(std::ceil(max_move / 0.2f)), 1, 12);
    const float h = delta_time / static_cast<float>(steps);

    bool touched_ground = false;
    for (int i = 0; i < steps; ++i) {
        glm::vec3 target = item.position;
        target.x += item.velocity.x * h;
        if (collides_at(target, chunk_manager)) item.velocity.x = 0.0f; else item.position.x = target.x;

        target = item.position;
        target.z += item.velocity.z * h;
        if (collides_at(target, chunk_manager)) item.velocity.z = 0.0f; else item.position.z = target.z;

        target = item.position;
        target.y += item.velocity.y * h;
        if (collides_at(target, chunk_manager)) {
            if (item.velocity.y < 0.0f) touched_ground = true;
            item.velocity.y = 0.0f;
        } else {
            item.position.y = target.y;
        }
    }
    item.on_ground = touched_ground;
    if (stationary && !embedded && !in_liquid && touched_ground && item.velocity == glm::vec3(0.f) && item.position == start) {
        // Conservative swept box: include the entire downward gravity step, the
        // center liquid probe and every collision cell, without epsilon shrinking.
        // Never cache a proof involving procedural fallback or a neighbour chunk.
        const glm::vec3 lo = start - glm::vec3(k_half, -Config::mob_gravity * delta_time * delta_time, k_half);
        const glm::vec3 hi = start + glm::vec3(k_half, Config::dropped_item_size, k_half);
        const auto inside = [&](glm::vec3 p) {
            const int x = static_cast<int>(std::floor(p.x));
            const int y = static_cast<int>(std::floor(p.y));
            const int z = static_cast<int>(std::floor(p.z));
            return y >= Config::world_min_y && y <= Config::world_max_y &&
                Math_Helpers::floor_div(x, Config::chunk_size) == resident.get_chunk_x() &&
                Math_Helpers::floor_div(y, Config::chunk_height) == resident.get_chunk_y() &&
                Math_Helpers::floor_div(z, Config::chunk_size) == resident.get_chunk_z();
        };
        if (inside(lo) && inside(hi)) {
            item.rest_instance = resident.get_instance_id();
            item.rest_blocks_version = resident.get_blocks_version();
        }
    }
}

void Dropped_Item_Manager::try_pickup(Dropped_Item& item, const glm::vec3& player_position,
                                      float player_height, Inventory& inventory) {
    if (item.recovery!=Arrow_Recovery::Normal || item.pickup_delay > 0.0f || item.collecting) return;

    const float dx = item.position.x - player_position.x;
    const float dz = item.position.z - player_position.z;
    constexpr float radius = Config::dropped_item_pickup_radius;
    if (dx * dx + dz * dz > radius * radius) return;

    // По вертикали — от чуть ниже ног до чуть выше макушки.
    if (item.position.y + Config::dropped_item_size < player_position.y - 0.4f ||
        item.position.y > player_position.y + player_height + 0.2f) {
        return;
    }

    if (item.experience>0) {
        inventory.collect_experience_orb(item.experience);
        m_xp_sound=true;
        item.collecting=true;
        item.collect_time=0.0f;
        item.collect_from=item.position;
        return;
    }
    const int accepted = inventory.try_add_stack(item.stack);
    if (accepted <= 0) return; // инвентарь полон — предмет остаётся лежать
    m_pickup_sound=true;

    if (accepted >= item.stack.count) {
        item.collecting = true;
        item.collect_time = 0.0f;
        item.collect_from = item.position;
    } else {
        item.stack.count -= accepted; // влезла только часть — остаток лежит дальше
    }
}

void Dropped_Item_Manager::merge_nearby(const Chunk_Manager& chunks) {
    Dropped_Item_Merge::merge(m_items,[&](const glm::vec3& p){return is_chunk_loaded_at(p,chunks);});
}

void Dropped_Item_Manager::reserve_publication(size_t additional) {
    // Геометрический рост, иначе последовательная добыча перевыделяет весь массив на каждый блок.
    if(additional>m_items.max_size()-m_items.size())throw std::bad_alloc{};
    const size_t needed=m_items.size()+additional;
    if(needed<=m_items.capacity())return;
    const size_t cap=m_items.capacity();
    const size_t grown=cap<=m_items.max_size()/2 ? cap*2 : m_items.max_size();
    m_items.reserve(std::max(needed,std::max(size_t(16),grown)));
}

bool Dropped_Item_Manager::spawn_thrown(const Item_Stack& stack, const glm::vec3& position,
                                        const glm::vec3& velocity,bool hostile,float damage,bool automated,bool guardian,
                                        Rime_Archer::Arrow_Mark mark,Arrow_Recovery recovery,Ember_Arrow::Shot ember) {
    if (stack.is_empty()||!std::isfinite(glm::length(velocity))||
        !Rime_Archer::valid_source(mark,hostile,automated,guardian,stack.type==Block_Types::Arrow,stack.count)) return false;
    if(!Ember_Arrow::valid_source(ember,Arrow_Ammo::arrow(stack.type),hostile,automated,guardian,
                                  mark!=Rime_Archer::Arrow_Mark::None,stack.count))return false;
    if(recovery!=Arrow_Recovery::Normal&&
       (recovery!=Arrow_Recovery::No_Item||hostile||automated||guardian||mark!=Rime_Archer::Arrow_Mark::None||
        stack.count!=1||!Item_Stack_Transfer::same(stack,Item_Stack{Block_Types::Arrow,1})))return false;
    if (std::count_if(m_items.begin(),m_items.end(),[](const Dropped_Item& item){
        return item.thrown&&!item.button_anchor&&!item.shattered;
    })>=Config::dropped_projectile_max_count)return false;
    Dropped_Item item;
    item.stack = stack;
    item.position = position;
    item.velocity = velocity;
    item.thrown = true;
    item.hostile_throw=hostile;item.automated_throw=automated;item.guardian_throw=guardian;item.projectile_damage=damage;
    item.arrow_mark=mark;item.recovery=recovery;item.ember=ember;
    item.pickup_delay = std::numeric_limits<float>::max();
    m_items.push_back(item);
    return true;
}

std::vector<Thrown_Hit> Dropped_Item_Manager::take_thrown_hits() {
    std::vector<Thrown_Hit> out;
    out.swap(m_thrown_hits);
    return out;
}

void Dropped_Item_Manager::simulate_thrown(Dropped_Item& item,float dt,const Chunk_Manager& chunks,const Projectile_Trace& mob_hit,const glm::vec3& player,float height){
    if(item.age>=Config::potion_thrown_lifetime){item.shattered=true;return;}
    const auto cell=glm::ivec3(glm::floor(item.position+glm::vec3(0,k_half,0)));
    auto c=chunks.get_chunk_coords_for_world(cell.x,cell.y,cell.z);
    if(chunks.is_chunk_loaded(c.x,c.y,c.z)&&get_block_props(chunks.get_block_world(cell.x,cell.y,cell.z)).state==Block_State::Liquid)item.velocity*=std::exp(-3.f*dt);
    const auto start=item.position,delta=Hostile_Extras::displacement(item.velocity,dt,Config::mob_gravity);
    item.velocity.y+=Config::mob_gravity*dt;
    const float length=glm::length(delta);if(length<1e-6f)return;
    const auto dir=delta/length;const auto steps=Hostile_Extras::segment_steps(delta);
    bool block=false,missing=false;
    std::optional<Arrow_Button_Anchor> button;
    std::optional<Signal_Target::Impact> impact;
    std::optional<glm::vec3> impact_origin;
    const bool find_target=Arrow_Ammo::arrow(item.stack.type)||item.stack.type==Block_Types::Snowball||item.stack.type==Block_Types::Egg;
    const bool find_button=Arrow_Ammo::arrow(item.stack.type)&&!item.hostile_throw&&!item.guardian_throw;
    for(unsigned i=1;i<=steps;++i){const auto next=start+delta*(float(i)/float(steps));
        auto lo=glm::ivec3(glm::floor(next-glm::vec3(k_half,0,k_half))),hi=glm::ivec3(glm::floor(next+glm::vec3(k_half,Config::dropped_item_size,k_half)));
        for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){auto c=chunks.get_chunk_coords_for_world(x,y,z);if(!chunks.is_chunk_loaded(c.x,c.y,c.z))missing=true;}
        if(missing)break;
        if(find_button){
            const auto center=item.position+glm::vec3(0,k_half,0);
            const auto end=next+glm::vec3(0,k_half,0);
            const auto low=glm::ivec3(glm::floor(glm::min(center,end)));
            const auto high=glm::ivec3(glm::floor(glm::max(center,end)));
            float nearest=glm::length(next-item.position);
            for(int y=low.y;y<=high.y;++y)for(int z=low.z;z<=high.z;++z)for(int x=low.x;x<=high.x;++x){
                const auto t=chunks.get_block_world(x,y,z);
                if(!Copper_Button::wooden(t))continue;
                const uint8_t mount=chunks.get_block_meta_world(x,y,z)&7u;
                if(mount>5)continue;
                Shape_Box boxes[16];
                // Проверяем ненажатую форму, чтобы летящая следом стрела
                // могла удержать ту же кнопку после удаления первой.
                if(shape_boxes(Block_Shape::Button,mount,boxes)!=1)continue;
                const glm::vec3 p(x,y,z);
                const float distance=mob_ray_aabb(center,dir,p+boxes[0].lo,p+boxes[0].hi,nearest);
                if(distance>=0.f&&distance<=nearest){
                    nearest=distance;button=Arrow_Button_Anchor{{x,y,z},t,mount};
                }
            }
            if(button){item.position+=dir*nearest;break;}
        }
        if(collides_at(next,chunks)){
            block=true;
            if(find_target){
                const auto center=item.position+glm::vec3(0,k_half,0);
                const float limit=glm::length(next-item.position)+k_half*1.74f;
                float nearest=limit;
                for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){
                    const glm::ivec3 q{x,y,z};
                    const auto t=chunks.get_block_world(x,y,z);
                    if(!get_block_props(t).is_solid)continue;
                    const auto corner=glm::vec3(q);
                    const float dist=mob_ray_aabb(center,dir,corner,corner+glm::vec3(1),nearest);
                    if(dist<0.f||dist>nearest)continue;
                    nearest=dist;
                    impact_origin=center+dir*dist;
                    if(t==Block_Types::Signal_Target)
                        impact=Signal_Target::Impact{q,Signal_Target::strength(*impact_origin-corner)};
                    else impact.reset();
                }
            }
            break;
        }
        item.position=next;
    }
    const float reach=glm::length(item.position-start);
    float hit=-1.f;
    bool player_hit=item.hostile_throw;
    if(reach>0.f){
        if(item.hostile_throw||item.automated_throw)hit=mob_ray_aabb(start,dir,player-glm::vec3(.35f,.15f,.35f),player+glm::vec3(.35f,height,.35f),reach);
        if(item.automated_throw)player_hit=hit>=0.f;
        if((!item.hostile_throw||item.automated_throw)&&mob_hit&&item.stack.type!=Block_Types::Rift_Crystal){
            const float mob=mob_hit(start,dir,reach,item.guardian_throw);
            if(mob>=0.f&&(hit<0.f||mob<hit)){hit=mob;player_hit=false;}
        }
    }
    if(item.ember!=Ember_Arrow::Shot::None){
        // The nearest mob can be hit before the tentative end of the step.
        // Sample only the actual path; water behind that mob cannot douse it.
        const float distance=hit>=0.f&&hit<=reach?hit:reach;
        const unsigned n=Hostile_Extras::segment_steps(dir*distance);
        for(unsigned i=0;i<=n;++i)if(Liquid_Physics::eye_below_mining_waterline(chunks,
            start+dir*(distance*float(i)/float(n))+glm::vec3(0,k_half,0))){
            item.ember=Ember_Arrow::Shot::None;break;
        }
    }
    if(hit>=0.f&&hit<=reach){
        item.position=start+dir*hit;
        Thrown_Hit result{item.position,item.stack.type,player_hit,true,start,dir,
                          item.guardian_throw?hit:reach,item.projectile_damage,item.automated_throw,item.guardian_throw};
        if(Rime_Archer::direct_player_arrow(item.arrow_mark,player_hit,true,item.automated_throw,
                                          item.guardian_throw,item.stack.type==Block_Types::Arrow))
            result.arrow_mark=item.arrow_mark;
        result.recovery=item.recovery;
        if(Ember_Arrow::valid_source(item.ember,Arrow_Ammo::arrow(item.stack.type),
             player_hit,item.automated_throw,item.guardian_throw,
             item.arrow_mark!=Rime_Archer::Arrow_Mark::None,item.stack.count))result.ember=item.ember;
        m_thrown_hits.push_back(result);item.shattered=true;return;
    }
    if(missing){item.shattered=true;return;}
    if(button){
        Thrown_Hit event{item.position,item.stack.type,false,false,start,dir,reach,
            item.projectile_damage,item.automated_throw,false,button};
        event.recovery=item.recovery;
        m_thrown_hits.push_back(event);
        item.button_anchor=button;item.ember=Ember_Arrow::Shot::None;
        // A retained template can press/hold a button, but its manifestation
        // stays a transient projectile, never an inventory item or save row.
        item.thrown=item.recovery==Arrow_Recovery::No_Item;item.on_ground=false;
        item.velocity=dir;item.age=0.f;
        if(!item.thrown)item.pickup_delay=.5f;
        return;
    }
    if(block){
        Thrown_Hit event{item.position,item.stack.type,item.hostile_throw,false,start,dir,reach,
            item.projectile_damage,item.automated_throw,item.guardian_throw,{},impact,impact_origin};
        event.recovery=item.recovery;
        m_thrown_hits.push_back(event);
        item.shattered=true;
    }
}

#include "world/logic/Hopper.h"
Dropped_Item_Manager::Hopper_Index Dropped_Item_Manager::hopper_index() const {
    Hopper_Index index;
    for(size_t i=0;i<m_items.size();++i){const auto& item=m_items[i];
        if(item.collecting||item.thrown||item.button_anchor||item.shattered||item.experience>0||item.stack.is_empty())continue;
        const auto p=glm::ivec3(glm::floor(item.position));
        index[{p.x,p.y,p.z}].push_back(i);
    }
    return index;
}
bool Dropped_Item_Manager::collect_hopper(glm::ivec3 p,Block_Entity& entity,const Hopper_Index& index){
    bool moved=false;
    for(int y=p.y;y<=p.y+1;++y){auto it=index.find({p.x,y,p.z});if(it==index.end())continue;
        for(auto i:it->second){auto& item=m_items[i];if(item.shattered||item.collecting||item.thrown||item.button_anchor||item.stack.is_empty())continue;
            if(item.position.y>float(p.y)+1.5f)continue;
            try {
                if(Hopper::insert_stack(item.stack,entity)>0){moved=true;if(item.stack.is_empty())item.shattered=true;}
            } catch(const std::bad_alloc&) {
                // Earlier items may already have been collected. Report that
                // progress to the hopper so its cooldown is still committed.
                return moved;
            }
        }
    }
    return moved;
}

bool Dropped_Item_Manager::refresh_residency(const Chunk_Manager& chunks){
    auto loaded=[&](const Dropped_Item_Residency::Key& k){return chunks.get_chunk(k[0],k[1],k[2])!=nullptr;};
    auto requested=[&](const Dropped_Item_Residency::Key& k){return chunks.is_chunk_load_requested(k[0],k[1],k[2]);};
    const bool ready=refresh_residency_async(chunks.get_loaded_count(),loaded,
        [&](auto&& visitor){chunks.for_each_loaded_chunk_position([&](glm::ivec3 k){visitor({k.x,k.y,k.z});});});
    // Actual loaded chunks take priority; speculative work is bounded to one key.
    if(ready&&!m_dormant.prefetch_one(requested))m_dormant.service_spill(requested);
    return ready;
}

void Dropped_Item_Manager::update(float delta_time,
                                  const Chunk_Manager& chunk_manager,
                                  const glm::vec3& player_position,
                                  float player_height,
                                  Inventory* pickup_inventory,
                                  const Projectile_Trace& mob_hit) {
    m_time += delta_time;
    m_collect_target = player_position + glm::vec3(0.0f, player_height * 0.6f, 0.0f);

    // Stable item storage and read-only world during this phase. Workers never touch inventory,
    // projectile event vectors or the chunk collection. Commit follows in original item order.
    Tick::parallel_for(m_items.size(), 24, [&](std::size_t i) {
        auto& item = m_items[i];
        if(item.shattered)return;
        if (item.collecting) { item.collect_time += delta_time; return; }
        if (item.thrown) return;
        const Chunk* resident = resident_chunk_at(item.position, chunk_manager);
        if (!resident) return;
        item.age += delta_time;
        item.pickup_delay = std::max(0.0f, item.pickup_delay - delta_time);
        if(item.button_anchor){
            const auto a=*item.button_anchor;
            const auto q=chunk_manager.get_chunk_coords_for_world(a.pos.x,a.pos.y,a.pos.z);
            if(!chunk_manager.is_chunk_loaded(q.x,q.y,q.z))return;
            if(chunk_manager.get_block_world(a.pos.x,a.pos.y,a.pos.z)==a.type&&
               (chunk_manager.get_block_meta_world(a.pos.x,a.pos.y,a.pos.z)&7u)==a.mount)return;
            item.button_anchor.reset();item.velocity=glm::vec3(0.f);
        }
        simulate(item, delta_time, chunk_manager, *resident);
    });
    for (auto& item : m_items) {
        if(item.collecting||item.shattered)continue;
        if(!is_chunk_loaded_at(item.position,chunk_manager)){if(item.thrown)item.shattered=true;continue;}
        if (item.thrown) {
            item.age += delta_time;
            if(item.button_anchor){
                const auto& a=*item.button_anchor;
                const auto q=chunk_manager.get_chunk_coords_for_world(a.pos.x,a.pos.y,a.pos.z);
                if(!chunk_manager.is_chunk_loaded(q.x,q.y,q.z)||
                   chunk_manager.get_block_world(a.pos.x,a.pos.y,a.pos.z)!=a.type||
                   (chunk_manager.get_block_meta_world(a.pos.x,a.pos.y,a.pos.z)&7u)!=a.mount)item.shattered=true;
                continue;
            }
            simulate_thrown(item, delta_time, chunk_manager, mob_hit,player_position,player_height);
        } else if (pickup_inventory&&(pickup_inventory->get_mode()==Game_Mode::Survival||item.stack.coffer||is_player_book(item.stack.type))) {
            try_pickup(item, player_position, player_height, *pickup_inventory);
        }
    }

    m_items.erase(std::remove_if(m_items.begin(), m_items.end(),
        [](const Dropped_Item& item) {
            if (item.collecting) return item.collect_time >= k_collect_duration;
            if (item.shattered) return true;
            if (item.age >= Config::dropped_item_lifetime) return true;
            return item.position.y < static_cast<float>(Config::world_min_y) - 8.0f; // упал в пустоту
        }), m_items.end());

    m_merge_timer += delta_time;
    if (m_merge_timer >= k_merge_interval) {
        m_merge_timer = 0.0f;
        merge_nearby(chunk_manager);
    }
}

Dropped_Item_Manager::Visual_Snapshot Dropped_Item_Manager::capture_visual(
    const Chunk_Manager& chunk_manager) const {
    Visual_Snapshot data;
    data.time = m_time;
    data.collect_target = m_collect_target;
    data.items.reserve(std::min(m_items.size(),size_t(512)));
    for (const Dropped_Item& item : m_items) {
        if (item.stack.is_empty() || item.shattered || (!item.collecting && !is_chunk_loaded_at(item.position,chunk_manager))) continue;
        const Block_Properties& props = get_block_props(item.stack.type);
        const bool sprite = draws_as_sprite(props);
        const float render_half = (sprite ? k_render_sprite : k_render_cube) * 0.5f;
        const float t = m_time + item.phase;
        const float bob = (item.thrown||item.button_anchor) ? 0.f : 0.04f + 0.04f * std::sin(t * 2.6f);
        glm::vec3 center = item.position + glm::vec3(0.f, render_half + 0.02f + bob, 0.f);
        if (item.collecting) {
            const float k = std::clamp(item.collect_time / k_collect_duration, 0.0f, 1.0f);
            const glm::vec3 from = item.collect_from + glm::vec3(0.f, render_half, 0.f);
            center = glm::mix(from, m_collect_target, k * k);
        }
        // Query the resident world only on the simulation owner. The prior
        // mesh path queried these exact coordinates for every visible item.
        const float light = static_cast<float>(chunk_manager.get_packed_light_world(
            static_cast<int>(std::floor(center.x)),
            static_cast<int>(std::floor(center.y)),
            static_cast<int>(std::floor(center.z))));
        data.items.push_back({item.stack.type, item.stack.count,
            item.position, item.velocity, item.collect_from,
            item.phase, item.collect_time, light, item.thrown||item.button_anchor.has_value(), item.collecting,
            {item.visual_identity.get(),{center.x,center.y,center.z}},m_time,m_time});
    }
    return data;
}

void Dropped_Item_Manager::build_mesh(std::vector<Chunk_Vertex>& out,
                                      const Chunk_Manager& chunk_manager) const {
    build_visual_mesh(out, capture_visual(chunk_manager));
}

void Dropped_Item_Manager::build_visual_mesh(std::vector<Chunk_Vertex>& out,
                                             const Visual_Snapshot& data, float alpha) {
    // Immutable value snapshot: this function is safe to invoke on the render
    // thread after publication. It must not query blocks or item managers.
    static const glm::vec3 k_copy_offsets[3] = {
        glm::vec3(0.0f), glm::vec3(0.09f, 0.0f, 0.07f), glm::vec3(-0.08f, 0.0f, -0.09f)
    };

    for (const Visual_Item& item : data.items) {
        if (item.type == Block_Types::Air || item.count <= 0) continue;
        const Block_Properties& props = get_block_props(item.type);
        const bool sprite = draws_as_sprite(props);
        const float render_half = (sprite ? k_render_sprite : k_render_cube) * 0.5f;

        const float t = data.time + item.phase;
        const bool interpolate = item.motion.matched && std::isfinite(alpha) && alpha < 1.f;
        const float spin_time = interpolate
            ? item.previous_visual_time+(item.visual_time-item.previous_visual_time)*std::clamp(alpha,0.f,1.f)+item.phase
            : t;
        const float yaw = spin_time * Config::dropped_item_spin_speed;
        const float cos_yaw = std::cos(yaw);
        const float sin_yaw = std::sin(yaw);

        const float bob = item.thrown ? 0.f : 0.04f + 0.04f * std::sin(t * 2.6f);
        glm::vec3 center = item.position + glm::vec3(0.0f, render_half + 0.02f + bob, 0.0f);
        float scale = 1.0f;

        if (item.collecting) {
            const float k = std::clamp(item.collect_time / k_collect_duration, 0.0f, 1.0f);
            const glm::vec3 from = item.collect_from + glm::vec3(0.0f, render_half, 0.0f);
            center = glm::mix(from, data.collect_target, k * k);
            scale = 1.0f - 0.5f * k;
        }
        if (interpolate) {
            const auto offset = item.motion.offset_at(alpha);
            center = center + glm::vec3(offset[0],offset[1],offset[2]);
        }
        const float light = item.light;
        const int copies = item.count <= 1 ? 1 : (item.count <= 16 ? 2 : 3);
        const float h = render_half * scale;

        for (int copy = 0; copy < copies; ++copy) {
            const glm::vec3 c = center + k_copy_offsets[copy];

            if(item.thrown && Arrow_Ammo::arrow(item.type) && glm::length(item.velocity) > .001f) {
                const auto axis = glm::normalize(item.velocity);
                const auto ref = std::abs(axis.y) > .9f ? glm::vec3(1,0,0) : glm::vec3(0,1,0);
                const auto u = glm::normalize(glm::cross(axis, ref));
                const auto v = glm::cross(axis, u);
                for(auto side : {u,v}) {
                    auto right = (axis+side)*.26f, up = (axis-side)*.26f;
                    emit_quad(out,c-right-up,c+right-up,c+right+up,c-right+up,
                              glm::normalize(glm::cross(right,up)),props.uv_top,light);
                }
                continue;
            }
            if (sprite) {
                const glm::vec3 right = rotate_y(glm::vec3(h, 0.0f, 0.0f), cos_yaw, sin_yaw);
                const glm::vec3 up(0.0f, h, 0.0f);
                const glm::vec3 normal = rotate_y(glm::vec3(0.0f, 0.0f, 1.0f), cos_yaw, sin_yaw);
                emit_quad(out, c - right - up, c + right - up, c + right + up, c - right + up,
                          normal, props.uv_top, light);
                continue;
            }
            auto P = [&](float x, float y, float z) {
                return c + rotate_y(glm::vec3(x, y, z) * h, cos_yaw, sin_yaw);
            };
            auto N = [&](float x, float y, float z) {
                return rotate_y(glm::vec3(x, y, z), cos_yaw, sin_yaw);
            };
            const glm::vec4& side = props.uv_side;
            emit_quad(out, P(-1,-1, 1), P( 1,-1, 1), P( 1, 1, 1), P(-1, 1, 1), N(0, 0, 1), side, light);
            emit_quad(out, P( 1,-1,-1), P(-1,-1,-1), P(-1, 1,-1), P( 1, 1,-1), N(0, 0,-1), side, light);
            emit_quad(out, P( 1,-1, 1), P( 1,-1,-1), P( 1, 1,-1), P( 1, 1, 1), N(1, 0, 0), side, light);
            emit_quad(out, P(-1,-1,-1), P(-1,-1, 1), P(-1, 1, 1), P(-1, 1,-1), N(-1, 0, 0), side, light);
            emit_quad(out, P(-1, 1, 1), P( 1, 1, 1), P( 1, 1,-1), P(-1, 1,-1), N(0, 1, 0), props.uv_top, light);
            emit_quad(out, P(-1,-1,-1), P( 1,-1,-1), P( 1,-1, 1), P(-1,-1, 1), N(0,-1, 0), props.uv_bottom, light);
        }
    }
}

void Dropped_Item_Manager::stage_piston_entities(Piston_Entities::Transaction& tx){
    using namespace Piston_Entities;
    for(auto& item:m_items){if(!tx.valid())return;if(item.collecting||item.shattered||item.thrown||item.button_anchor)continue;
        auto* body=&item;
        tx.consider(feet_box(body->position,Config::dropped_item_size*.5f,Config::dropped_item_size),[body](Push p){
            body->position+=p.delta;body->on_ground=false;body->rest_instance=body->rest_blocks_version=0;
            if(p.slime)for(int i=0;i<3;++i)if(p.delta[i]!=0)body->velocity[i]=p.delta[i]>0?20.f:-20.f;
        });
    }
}

namespace {
bool can_hook_drop(const Dropped_Item& i) {
    return !i.stack.is_empty()&&!i.experience&&!i.thrown&&!i.collecting&&!i.shattered&&
           !i.button_anchor&&i.age<Config::dropped_item_lifetime;
}
constexpr glm::vec3 k_hook_center{0.f,k_half,0.f};
}

std::optional<Fishing_Item_Hook::Contact> Dropped_Item_Manager::trace_fishing_item(
    glm::vec3 start,glm::vec3 travel,float cap) const {
    constexpr glm::vec3 half{k_half+.07f};
    const auto end=start+travel*cap;
    const auto lo=glm::min(start,end)-half,hi=glm::max(start,end)+half;
    const Dropped_Item* selected=nullptr;
    float first=cap;
    for(const auto& item:m_items){
        const auto center=item.position+k_hook_center;
        if(glm::any(glm::lessThan(center,lo))||glm::any(glm::greaterThan(center,hi))||!can_hook_drop(item))continue;
        const auto t=Fishing_Item_Hook::entry(start,travel,center-half,center+half,first);
        if(!t||(selected&&*t>=first))continue;
        selected=&item;first=*t;
    }
    if(!selected)return {};
    return Fishing_Item_Hook::Contact{selected->visual_identity.get(),selected->position+k_hook_center,first};
}

std::optional<glm::vec3> Dropped_Item_Manager::hooked_item_center(std::uint64_t id) const {
    if(id)for(const auto& item:m_items)
        if(item.visual_identity.assigned()==id&&can_hook_drop(item))return item.position+k_hook_center;
    return {};
}

bool Dropped_Item_Manager::reel_fishing_item(std::uint64_t id,glm::vec3 eye,float reach) {
    if(id)for(auto& item:m_items)if(item.visual_identity.assigned()==id&&can_hook_drop(item)){
        if(glm::distance(item.position+k_hook_center,eye)>reach)return false;
        item.velocity=Fishing_Item_Hook::reel_velocity(item.position,eye);
        item.on_ground=false;
        item.rest_instance=item.rest_blocks_version=0;
        return true;
    }
    return false;
}
