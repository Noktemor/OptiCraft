#include "world/storage/Atomic_File.h"
#include "world/logic/Book_Shelf.h"
#include "entities/items/Item_Name.h"
#include "world/storage/Coffer_Payload.h"
#include "mobs/Spawner_Rules.h"
#include "world/blocks/Block_Entity_Store.h"
#include "world/blocks/Entity_Snapshot_Ranks.h"
#include "world/storage/Silk_Text.h"
#include "world/enchanting/Enchant_Catalog.h"
#include "world/blocks/Record_Player.h"
#include <cmath>
#include "world/blocks/Record_Player.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <limits>
#include <iomanip>
#include <charconv>
#include <locale>
#include <type_traits>
#include <string_view>
#include <cstring>
#include <array>
#if defined(__linux__)
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include "world/blocks/Block_Types.h"
#include "world/crafting/Infusion.h"
#include "world/crafting/Furnace.h"
#include "utils/text/Json.h"
#include "utils/logging/Logger.h"

namespace {
    // Only the parked autosave work-tree writer uses this formatter.
    // The classic locale and precision match the original ostringstream.
    // It does not change item validation, order or the JSON file format.
    struct Fast_Entity_Json {
        std::string bytes;
        bool valid=true;
        explicit operator bool()const noexcept{return valid;}
        Fast_Entity_Json& operator<<(std::string_view v){bytes.append(v);return *this;}
        Fast_Entity_Json& operator<<(char c){bytes.push_back(c);return *this;}
        template<class T> requires(std::is_integral_v<T>&&!std::is_same_v<T,char>&&!std::is_same_v<T,bool>)
        Fast_Entity_Json& operator<<(T n){
            char text[32];const auto r=std::to_chars(text,text+sizeof(text),n);
            if(r.ec!=std::errc{})valid=false;else bytes.append(text,r.ptr);
            return *this;
        }
        Fast_Entity_Json& operator<<(float n){
            char text[64];const auto r=std::to_chars(text,text+sizeof(text),double(n),std::chars_format::general,
                std::numeric_limits<float>::max_digits10);
            if(r.ec!=std::errc{})valid=false;else bytes.append(text,r.ptr);
            return *this;
        }
        void hex(std::string_view data){
            constexpr char digits[]="0123456789abcdef";
            if(data.size()>(bytes.max_size()-bytes.size())/2){valid=false;return;}
            const size_t pos=bytes.size();bytes.resize(pos+2*data.size());
            char* dest=bytes.data()+pos;
            for(unsigned char c:data){*dest++=digits[c>>4];*dest++=digits[c&15];}
        }
    };
    // The JSON is already materialized by the exact fast formatter. Large
    // unchanged sidecars previously spilled the stream's 64KiB scratch and
    // overwrote the working file even when every byte matched. No hash,
    // timestamp or cached mutable state can certify equality here.
    bool same_large_parked_entity_file(const std::filesystem::path& path,std::string_view bytes){
        static const bool enabled=[]{
            const char* v=std::getenv("OPTICRAFT_AUTOSAVE_ENTITY_LARGE_COMPARE");
            const char* small=std::getenv("OPTICRAFT_AUTOSAVE_SMALL_FILES");return (!v||v[0]!='0')&&(!small||small[0]!='0');
        }();
        // Bounded by ordinary sidecar capture budget; enormous data still
        // takes the existing one-pass replacement path.
        if(!enabled||bytes.size()<=Deferred_Small_File::capacity||bytes.size()>2*1024*1024)return false;
        std::array<char,32*1024> buffer;
#if defined(__linux__)
        int fd;
        do{fd=::open(path.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);}while(fd<0&&errno==EINTR);
        if(fd<0)return false;
        struct Close{int fd;~Close(){::close(fd);}} close{fd};
        struct stat st{};int rc;
        do{rc=::fstat(fd,&st);}while(rc<0&&errno==EINTR);
        if(rc||!S_ISREG(st.st_mode)||st.st_size<0||uintmax_t(st.st_size)!=bytes.size())return false;
        for(size_t off=0;off<bytes.size();){
            const size_t requested=std::min(buffer.size(),bytes.size()-off);ssize_t got;
            do{got=::read(fd,buffer.data(),requested);}while(got<0&&errno==EINTR);
            if(got<=0||std::memcmp(buffer.data(),bytes.data()+off,size_t(got))!=0)return false;
            off+=size_t(got);
        }
        char tail;ssize_t got;do{got=::read(fd,&tail,1);}while(got<0&&errno==EINTR);
        return got==0;
#else
        std::error_code ec;
        if(!std::filesystem::is_regular_file(std::filesystem::symlink_status(path,ec))||ec)return false;
        if(std::filesystem::file_size(path,ec)!=bytes.size()||ec)return false;
        std::ifstream in(path,std::ios::binary);if(!in)return false;
        for(size_t off=0;off<bytes.size();){
            const auto n=std::min(buffer.size(),bytes.size()-off);
            if(!in.read(buffer.data(),std::streamsize(n))||std::memcmp(buffer.data(),bytes.data()+off,n)!=0)return false;
            off+=n;
        }
        return in.peek()==std::char_traits<char>::eof()&&in.eof()&&!in.bad();
#endif
    }
    std::string escape_json_string(const std::string& value) {
        std::string out;
        out.reserve(value.size());
        for (char c : value) {
            if (c == '"' || c == '\\') out += '\\';
            out += c;
        }
        return out;
    }

    template<class Output>
    bool write_item_stack(Output& out, size_t slot_index, const Item_Stack& stack,bool* directFirst=nullptr) {
        // Пустые слоты не пишем вовсе — при загрузке всё, что не перечислено явно,
        // остаётся пустым по умолчанию (см. Block_Entity::make), так файл заметно короче.
        if (stack.is_empty()) return true;
        const auto ranks=[&]{
            if constexpr(std::is_same_v<Output,Fast_Entity_Json>){
                static const bool zeroShortcut=[]{const char* v=std::getenv("OPTICRAFT_AUTOSAVE_ENTITY_ZERO_RANKS");return !v||v[0]!='0';}();
                return Block_Entity_Store_Detail::snapshot_ranks(stack,zeroShortcut);
            }else return Enchanting::rank_rows(stack);
        }();
        if(!ranks||((ranks->count||stack.anvil_work||stack.leather_color)&&!World_Transaction::item_codec_detail::valid(stack)))return false;
        const std::string& name = get_block_props(stack.type).name;
        if(directFirst){
            if(!*directFirst)out<<',';
            *directFirst=false;
        }
        out << "{\"slot\":" << slot_index
            << ",\"item\":\"" << escape_json_string(name) << "\""
            << ",\"count\":" << stack.count;
        if(!stack.custom_name.empty())out << ",\"custom_name\":\"" << escape_json_string(sanitize_item_name(stack.custom_name)) << "\"";
        if(stack.anvil_work)out<<",\"anvil_work_v1\":"<<unsigned(stack.anvil_work);
        if(stack.leather_color)out<<",\"leather_color_v1\":"<<stack.leather_color;
        if(stack.survey_id)out<<",\"survey_id\":"<<stack.survey_id;
        if(ranks->count){
            out<<",\"enchantments_v2\":[";
            for(std::size_t i=0;i<ranks->count;++i){
                if(i)out<<',';
                out<<'['<<unsigned(ranks->rows[i].id)<<','<<unsigned(ranks->rows[i].rank)<<']';
            }
            out<<']';
        }
        if(stack.book){out<<",\"player_book\":\"";
            if constexpr(std::is_same_v<Output,Fast_Entity_Json>)out.hex(*stack.book);
            else Silk_Text::write_book_hex(out,stack);
            out<<'"';
        }
        if(stack.coffer){out<<",\"coffer\":\"";
            if constexpr(std::is_same_v<Output,Fast_Entity_Json>)out.hex(*stack.coffer);
            else Coffer_Payload::write_hex(out,stack);
            out<<'"';
        }
        if (stack.damage > 0) out << ",\"damage\":" << stack.damage;
        out << '}';
        if(!directFirst)out<<',';
        return bool(out);
    }
    bool read_rank_list(const Json_Value& value,Enchanting::Rank_List& out) {
        if(!value.is_array()||value.array_value.empty()||value.array_value.size()>Enchanting::rank_capacity)return false;
        const auto u8=[](const Json_Value& v,uint8_t& n){
            const double x=v.number_value;
            if(!v.is_number()||!std::isfinite(x)||x<0||x>255||std::floor(x)!=x)return false;
            n=static_cast<uint8_t>(x);
            return true;
        };
        for(const auto& entry:value.array_value){
            if(!entry.is_array()||entry.array_value.size()!=2)return false;
            auto& row=out.rows[out.count++];
            if(!u8(entry.array_value[0],row.id)||!u8(entry.array_value[1],row.rank))return false;
        }
        return true;
    }
}

namespace Block_Entity_Store {

bool load(const std::filesystem::path& path, Block_Entity_Map& out_entities) {
    Block_Entity_Map staged;
    std::error_code status_error;
    if (!std::filesystem::exists(path,status_error)) {
        return false; // новый мир/пресет без единого контейнера — это не ошибка
    }

    Json_Value root;
    try {
        root = parse_json_file(path.string());
    } catch (const std::exception& ex) {
        LOG_ERROR("Block_Entity_Store::load: failed to parse " + path.string() + ": " + ex.what());
        return false;
    }

    const Json_Value* entities = root.find("entities");
    if (!entities || !entities->is_array()) {
        return false;
    }

    const Block_Registry& registry = Block_Registry::get_instance();

    for (const Json_Value& entry : entities->array_value) {
        if (!entry.is_object()) continue;

        const Json_Value* x = entry.find("x");
        const Json_Value* y = entry.find("y");
        const Json_Value* z = entry.find("z");
        const Json_Value* type_name = entry.find("type");
        if (!x || !y || !z || !type_name || !type_name->is_string()) continue;

        const Block_Entity_Type entity_type = block_entity_type_from_name(type_name->string_value);
        if (entity_type == Block_Entity_Type::None) continue;

        Block_Entity entity = Block_Entity::make(entity_type);
        if(entity_type==Block_Entity_Type::Mob_Spawner){
            const auto* egg=entry.find("spawner_egg");const auto* ticks=entry.find("spawner_ticks");
            if(egg&&egg->is_number()&&std::isfinite(egg->number_value)&&egg->number_value>=0&&egg->number_value<=65535&&std::floor(egg->number_value)==egg->number_value){
                const auto candidate=Block_Types(unsigned(egg->number_value));
                if(Spawner_Rules::supports(candidate)){entity.spawner_egg=candidate;entity.spawner_ticks=Spawner_Rules::initial_ticks;
                    if(ticks&&ticks->is_number()&&std::isfinite(ticks->number_value)&&ticks->number_value>=0&&ticks->number_value<=Spawner_Rules::max_success_ticks&&std::floor(ticks->number_value)==ticks->number_value)
                        entity.spawner_ticks=uint16_t(ticks->number_value);
                }
            }
        }
        entity.paired_dx = static_cast<int8_t>(json_read_int(entry.find("paired_dx") ? *entry.find("paired_dx") : Json_Value{}, 0));
        entity.paired_dz = static_cast<int8_t>(json_read_int(entry.find("paired_dz") ? *entry.find("paired_dz") : Json_Value{}, 0));

        entity.burn_time_left = json_read_float(entry.find("burn_left") ? *entry.find("burn_left") : Json_Value{}, 0.0f);
        entity.burn_time_total = json_read_float(entry.find("burn_total") ? *entry.find("burn_total") : Json_Value{}, 0.0f);
        entity.cook_progress = json_read_float(entry.find("cook") ? *entry.find("cook") : Json_Value{}, 0.0f);
        if (entity_type == Block_Entity_Type::Hopper) {
            if (const auto* cooldown = entry.find("hopper_cooldown_ticks"); cooldown && cooldown->is_number()) {
                // Avoid undefined conversion of malformed huge JSON numbers.
                const double v = cooldown->number_value;
                if (std::isfinite(v))
                    entity.hopper_cooldown_ticks = static_cast<uint8_t>(std::clamp(v, 0.0, 8.0));
            }
        }

        const Json_Value* slots = entry.find("slots");
        if (slots && slots->is_array()) {
            for (const Json_Value& slot_entry : slots->array_value) {
                if (!slot_entry.is_object()) continue;
                const Json_Value* slot_index_value = slot_entry.find("slot");
                const Json_Value* item_name_value = slot_entry.find("item");
                const Json_Value* count_value = slot_entry.find("count");
                const auto* new_ranks=slot_entry.find("enchantments_v2");
                const auto* work=slot_entry.find("anvil_work_v1");
                const auto* color=slot_entry.find("leather_color_v1");
                const bool strict_slot=new_ranks||work||color||entity_type==Block_Entity_Type::Lectern||entity_type==Block_Entity_Type::Scribe_Shelf;
                if (!slot_index_value || !item_name_value || !item_name_value->is_string()) {
                    if(strict_slot)return false;
                    continue;
                }
                const auto exact_integer=[](const Json_Value* n,double low,double high){
                    return n&&n->is_number()&&std::isfinite(n->number_value)&&
                           n->number_value>=low&&n->number_value<=high&&std::floor(n->number_value)==n->number_value;
                };
                if(strict_slot&&(!exact_integer(slot_index_value,0,double(entity.slots.size())-1)||
                              !exact_integer(count_value,1,255)))return false;

                const size_t slot_index = static_cast<size_t>(json_read_int(*slot_index_value, -1));
                if (slot_index >= entity.slots.size()) continue; // битые/устаревшие данные — молча пропускаем
                if(!entity.slots[slot_index].is_empty()&&(color||entity.slots[slot_index].leather_color))return false;

                const Block_ID id = registry.get_block_id(item_name_value->string_value);
                if(id==0){
                    if(strict_slot)return false;
                    continue; // a removed item in an old snapshot
                }

                if(const auto* n=slot_entry.find("mending");n){
                    if(!n->is_number()||n->number_value!=1||
                       !count_value||!count_value->is_number()||count_value->number_value!=1)return false;
                    if(const auto* d=slot_entry.find("damage");d){
                        const double v=d->number_value;
                        if(!d->is_number()||!(v>=0&&v<=INT32_MAX)||std::floor(v)!=v)return false;
                    }
                }
                Item_Stack stack;
                stack.type = static_cast<Block_Types>(id);
                stack.count = count_value ? json_read_int(*count_value, 0) : 0;
                if (const Json_Value* damage_value = slot_entry.find("damage")) {
                    if(strict_slot&&!exact_integer(damage_value,0,INT32_MAX))return false;
                    stack.damage = std::max(0, json_read_int(*damage_value, 0));
                }
                const auto* name=slot_entry.find("custom_name");
                if(name&&name->is_string()&&max_stack_for(stack.type)==1)stack.custom_name=sanitize_item_name(name->string_value);
                if(const auto* data=slot_entry.find("coffer");data){
                    if(!data->is_string()||!Coffer_Payload::read_hex(data->string_value,stack))return false;
                }
                if(const auto* m=slot_entry.find("survey_id");m){
                    if(!m->is_number()||m->number_value<1||m->number_value>k_max_survey_ref||
                       std::floor(m->number_value)!=m->number_value)return false;
                    stack.survey_id=uint32_t(m->number_value);
                }

                if(const auto* b=slot_entry.find("player_book");b)
                    if(!b->is_string()||!Silk_Text::read_book_hex(b->string_value,stack))return false;
                if(new_ranks){
                    constexpr const char* old_fields[]{"unbreaking","efficiency","fortune","sharpness","protection",
                        "looting","feather_falling","silk_touch","deep_breath","frost_step","mending","depth_grip",
                        "bow_force","water_call","sweep"};
                    for(const char* key:old_fields)if(slot_entry.find(key))return false;
                    Enchanting::Rank_List pending{};
                    if(!read_rank_list(*new_ranks,pending)||
                       !Enchanting::restore_rank_rows(stack,{pending.rows.data(),pending.count})||
                       !World_Transaction::item_codec_detail::valid(stack))return false;
                }else{
                    // Read-only bridge for prior named fields.
                    auto read_enchant=[&](const char* key,int max){
                        const Json_Value* v=slot_entry.find(key);
                        return v ? std::clamp(json_read_int(*v,0),0,max) : 0;
                    };
                    stack.enchant_durability=read_enchant("unbreaking",3);
                    stack.enchant_efficiency=read_enchant("efficiency",5);
                    stack.enchant_fortune=read_enchant("fortune",3);
                    stack.enchant_sharpness=read_enchant("sharpness",5);
                    stack.enchant_protection=read_enchant("protection",5);
                    stack.enchant_looting=read_enchant("looting",3);
                    stack.enchant_feather_falling=read_enchant("feather_falling",4);
                    if(const auto* silk=slot_entry.find("silk_touch");silk){
                        if(!silk->is_number()||(silk->number_value!=0&&silk->number_value!=1))return false;
                        stack.enchant_silk_touch=static_cast<int>(silk->number_value);
                        if(!valid_silk_touch(stack))return false;
                    }
                    if(const auto* breath=slot_entry.find("deep_breath");breath){
                        const auto level=breath->number_value;
                        if(!breath->is_number()||!(level==1||level==2||level==3))return false;
                        stack.enchant_deep_breath=static_cast<int>(level);
                        if(!valid_deep_breath(stack))return false;
                    }
                    if(const auto* n=slot_entry.find("frost_step");n){
                        if(!n->is_number()||(n->number_value!=1&&n->number_value!=2))return false;
                        stack.enchant_frost_step=static_cast<int>(n->number_value);
                        if(!valid_frost_step(stack))return false;
                    }
                    if(const auto* n=slot_entry.find("mending");n){
                        if(!n->is_number()||n->number_value!=1)return false;
                        stack.enchant_mending=1;
                        if(!valid_mending(stack))return false;
                    }
                    if(const auto* n=slot_entry.find("depth_grip");n){
                        if(!n->is_number()||n->number_value!=1)return false;
                        stack.enchant_depth_grip=1;
                        if(!valid_depth_grip(stack))return false;
                    }
                    if(const auto* n=slot_entry.find("bow_force");n){
                        const auto level=n->number_value;
                        if(!n->is_number()||!(level==1||level==2||level==3||level==4||level==5))return false;
                        stack.enchant_bow_force=static_cast<int>(level);
                        if(!valid_bow_force(stack))return false;
                    }
                    if(const auto* n=slot_entry.find("water_call");n){
                        const auto level=n->number_value;
                        if(!n->is_number()||!(level==1||level==2||level==3))return false;
                        stack.enchant_water_call=static_cast<int>(level);
                        if(!valid_water_call(stack))return false;
                    }
                    if(const auto* n=slot_entry.find("sweep");n){
                        const auto level=n->number_value;
                        if(!n->is_number()||!(level==1||level==2||level==3))return false;
                        stack.enchant_sweep=static_cast<int>(level);
                        if(!valid_sweep(stack))return false;
                    }
                }
                if(work){
                    if(!exact_integer(work,1,max_anvil_work))return false;
                    stack.anvil_work=static_cast<uint8_t>(work->number_value);
                    if(!World_Transaction::item_codec_detail::valid(stack))return false;
                }
                if(color){
                    if(!exact_integer(color,leather_color_flag,leather_color_max))return false;
                    stack.leather_color=static_cast<uint32_t>(color->number_value);
                    if(!World_Transaction::item_codec_detail::valid(stack))return false;
                }
                if(!valid_book_payload(stack)||!valid_survey_ref(stack))return false;
                if(entity_type==Block_Entity_Type::Rift_Coffer&&stack.type==Block_Types::Rift_Coffer)return false;
                if(entity_type==Block_Entity_Type::Record_Player&&!Record_Player::valid_disc(stack))return false;
                if(entity_type==Block_Entity_Type::Lectern&&
                   (!is_player_book(stack.type)||stack.count!=1||!entity.slots[slot_index].is_empty()))return false;
                if(entity_type==Block_Entity_Type::Scribe_Shelf&&
                   (!Book_Shelf::accepts(stack)||stack.count!=1||!entity.slots[slot_index].is_empty()))return false;
                if(name&&name->is_string()&&Item_Name::ordinary_stack(stack))stack.custom_name=sanitize_item_name(name->string_value);
                entity.slots[slot_index] = std::move(stack);
            }
        }

        if (entity_type == Block_Entity_Type::Furnace) {
            Furnace::sanitize_timers(entity);
            if(const auto* xp=entry.find("furnace_xp_hundredths")){
                const double value=xp->number_value;
                if(!xp->is_number()||!std::isfinite(value)||value<0||
                   value>double(UINT32_MAX)||std::floor(value)!=value)return false;
                entity.furnace_xp_hundredths=static_cast<uint32_t>(value);
            }
            const auto& input = entity.slots[Block_Entity_Slots::furnace_input];
            const auto* key = entry.find("furnace_input");
            // Старые снимки не содержат доказательства принадлежности прогресса.
            if (!input.is_empty() && key && key->is_number() &&
                key->number_value == static_cast<double>(input.type)) entity.furnace_input = input.type;
            else entity.cook_progress = 0.f;
        }

        if (entity_type == Block_Entity_Type::Infusion_Station) {
            const auto read_id = [&](const char* key) {
                const auto* v = entry.find(key);
                return v && v->is_number() ? v->number_value : -1.0;
            };
            const auto& a = entity.slots[0];
            const auto& b = entity.slots[1];
            if (!a.is_empty() && !b.is_empty() && Infusion::result(a.type,b.type) != Block_Types::Air &&
                read_id("infusion_input") == static_cast<double>(a.type) &&
                read_id("infusion_reagent") == static_cast<double>(b.type) &&
                std::isfinite(entity.cook_progress) && entity.cook_progress >= 0 && entity.cook_progress < Infusion::seconds) {
                entity.infusion_input = a.type;
                entity.infusion_reagent = b.type;
            } else entity.cook_progress = 0;

            const double charges=read_id("brew_charges");
            if(std::isfinite(charges)&&std::floor(charges)==charges&&charges>=0&&charges<=Infusion::fuel_batches)
                entity.brew_charges=static_cast<uint8_t>(charges);
            const double progress=read_id("brew_progress");
            const auto* inputs=entry.find("brew_inputs");
            const auto plan=Infusion::plan(entity);
            const bool reserved=read_id("brew_reserved")==1.0;
            if(plan.count&&std::isfinite(progress)&&progress>=0&&progress<Infusion::batch_seconds&&
               read_id("brew_reagent")==static_cast<double>(plan.material)){
                // Новый снимок уже оплатил партию, в том числе последней порцией.
                // В прежнем снимке платили в конце; списываем при миграции один раз.
                bool prior_match=inputs&&inputs->is_array()&&inputs->array_value.size()==plan.input.size();
                if(!reserved&&prior_match)for(std::size_t i=0;i<plan.input.size();++i){
                    const auto& v=inputs->array_value[i];
                    if(!v.is_number()||v.number_value!=static_cast<double>(plan.input[i]))prior_match=false;
                }
                if(reserved||(prior_match&&Infusion::can_fuel(entity))){
                    if(!reserved){Infusion::refill_fuel(entity);--entity.brew_charges;}
                    entity.brew_progress=static_cast<float>(progress);
                    entity.brew_inputs=plan.input;entity.brew_reagent=plan.material;
                }
            }
        }

        if(entity_type==Block_Entity_Type::Record_Player){
            if(const auto* slot=entry.find("record_playlist_slot");slot&&slot->is_number()){
                const auto n=slot->number_value;
                if(std::isfinite(n)&&std::floor(n)==n&&n>=0&&n<Block_Entity_Slots::chest)
                    entity.record_playlist_slot=static_cast<int8_t>(n);
            }
        }
        if(entity_type==Block_Entity_Type::Record_Player&&Record_Player::comparator_output(entity)>0){
            if(const auto* remaining=entry.find("record_ticks_left");remaining&&remaining->is_number()){
                const double value=remaining->number_value;
                const auto duration=Record_Player::duration_ticks(unsigned(Record_Player::track(entity.slots[0].type)));
                if(std::isfinite(value)&&std::floor(value)==value&&value>=0&&value<=duration)
                    entity.record_ticks_left=static_cast<uint16_t>(value);
            }
        }

        if(entity_type==Block_Entity_Type::Copper_Assembler){
            if(const auto* mask=entry.find("disabled_slots");mask){
                const double n=mask->number_value;
                if(!mask->is_number()||!std::isfinite(n)||std::floor(n)!=n||n<0||n>511)return false;
                entity.assembler_mask=static_cast<uint16_t>(n);
                // Never discard an item even if an older editor left an invalid mask.
                for(size_t i=0;i<entity.slots.size();++i)
                    if(!entity.slots[i].is_empty())entity.assembler_mask&=uint16_t(~(1u<<i));
            }
        }

        const glm::ivec3 world_pos{
            json_read_int(*x, 0), json_read_int(*y, 0), json_read_int(*z, 0)
        };
        staged[world_pos] = std::move(entity);
    }

    out_entities.swap(staged);
    return true;
}

template<class Output>
static bool serialize_entities(Output& out,const Block_Entity_Map& entities) {
    out << "{\"entities\":[";
    bool first = true;
    for (const auto& [world_pos, entity] : entities) {
        if (entity.type == Block_Entity_Type::None) continue;
        if (!first) out << ",";
        first = false;

        out << "{\"x\":" << world_pos.x << ",\"y\":" << world_pos.y << ",\"z\":" << world_pos.z
            << ",\"type\":\"" << block_entity_type_name(entity.type) << "\""
            << ",\"paired_dx\":" << static_cast<int>(entity.paired_dx)
            << ",\"paired_dz\":" << static_cast<int>(entity.paired_dz);
        if(entity.type==Block_Entity_Type::Mob_Spawner&&Spawner_Rules::supports(entity.spawner_egg))
            out<<",\"spawner_egg\":"<<unsigned(entity.spawner_egg)<<",\"spawner_ticks\":"<<unsigned(entity.spawner_ticks);
        if (entity.type == Block_Entity_Type::Furnace) {
            out << ",\"burn_left\":" << entity.burn_time_left
                << ",\"burn_total\":" << entity.burn_time_total
                << ",\"cook\":" << entity.cook_progress
                << ",\"furnace_input\":" << static_cast<int>(entity.furnace_input);
            if(entity.furnace_xp_hundredths)out<<",\"furnace_xp_hundredths\":"<<entity.furnace_xp_hundredths;
        }
        if(entity.type==Block_Entity_Type::Record_Player&&Record_Player::playing(entity))
            out<<",\"record_ticks_left\":"<<entity.record_ticks_left;
        if(entity.type==Block_Entity_Type::Record_Player&&entity.record_playlist_slot>=0)
            out<<",\"record_playlist_slot\":"<<int(entity.record_playlist_slot);
        if(entity.type==Block_Entity_Type::Copper_Assembler&&entity.assembler_mask)
            out<<",\"disabled_slots\":"<<unsigned(entity.assembler_mask&511u);
        if (entity.type == Block_Entity_Type::Hopper && entity.hopper_cooldown_ticks != 0) {
            out << ",\"hopper_cooldown_ticks\":" << unsigned(entity.hopper_cooldown_ticks);
        }
        if (entity.type == Block_Entity_Type::Infusion_Station) {
            out << ",\"cook\":" << (std::isfinite(entity.cook_progress) ? entity.cook_progress : 0.f)
                << ",\"infusion_input\":" << static_cast<int>(entity.infusion_input)
                << ",\"infusion_reagent\":" << static_cast<int>(entity.infusion_reagent)
                << ",\"brew_progress\":" << (std::isfinite(entity.brew_progress)?entity.brew_progress:0.f)
                << ",\"brew_charges\":" << static_cast<unsigned>(entity.brew_charges)
                << ",\"brew_reserved\":" << (entity.brew_reagent!=Block_Types::Air?1:0)
                << ",\"brew_reagent\":" << static_cast<int>(entity.brew_reagent)
                << ",\"brew_inputs\":[" << static_cast<int>(entity.brew_inputs[0]) << ','
                << static_cast<int>(entity.brew_inputs[1]) << ',' << static_cast<int>(entity.brew_inputs[2]) << ']';
        }
        out
            << ",\"slots\":[";

        if constexpr(std::is_same_v<Output,Fast_Entity_Json>){
            bool firstSlot=true;
            for(size_t i=0;i<entity.slots.size();++i)
                if(!write_item_stack(out,i,entity.slots[i],&firstSlot))return false;
        }else{
            std::ostringstream slots_stream;
            for(size_t i=0;i<entity.slots.size();++i)
                if(!write_item_stack(slots_stream,i,entity.slots[i]))return false;
            std::string slots_text=slots_stream.str();
            if(!slots_text.empty())slots_text.pop_back();
            out<<slots_text;
        }
        out<<"]}";
    }
    out<<"]}";
    return bool(out);
}

bool save(const std::filesystem::path& path, const Block_Entity_Map& entities) {
    static const bool fast=[]{
        const char* v=std::getenv("OPTICRAFT_AUTOSAVE_FAST_BLOCK_ENTITIES");return !v||v[0]!='0';
    }();
    if(fast&&std::locale()==std::locale::classic()&&Atomic_File::deferred_for(path)){
        Fast_Entity_Json json;
        json.bytes.reserve(std::min<size_t>(entities.size(),32768)*128+16);
        if(serialize_entities(json,entities)){
            if(same_large_parked_entity_file(path,json.bytes)){
                Mesh_Trace::event("org_save_entity_large_unchanged",json.bytes.size());
                return true;
            }
            return Atomic_File::replace(path,[&](std::ostream& file){
                file.write(json.bytes.data(),std::streamsize(json.bytes.size()));
            });
        }
        if(json.valid)return false; // rejected item, never publish partial bytes
        // Formatting failure: use the original stream, not a partial snapshot.
    }
    std::ostringstream out;
    out<<std::setprecision(std::numeric_limits<float>::max_digits10);
    if(!serialize_entities(out,entities))return false;
    if(Atomic_File::deferred_for(path)){
        return Atomic_File::replace(path,[&](std::ostream& file){file << out.view();});
    }
    std::error_code ec;
    if(path.has_parent_path())std::filesystem::create_directories(path.parent_path(),ec);
    // Never truncate the live container snapshot before the replacement is ready.
    // This does not make chunk + block-entity saves one transaction, but an
    // interrupted write cannot leave a half-written container JSON in place.
    const auto temp = std::filesystem::path(path.string() + ".tmp");
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        if (!file.is_open()) {
            LOG_ERROR("Block_Entity_Store::save: failed to open " + temp.string() + " for writing");
            return false;
        }
        file << out.str();
        file.flush();
        file.close();
        if (!file) {
            LOG_ERROR("Block_Entity_Store::save: write failed for " + temp.string());
            return false;
        }
    }
    std::error_code rename_error;
    std::filesystem::rename(temp, path, rename_error);
    if (rename_error) {
        LOG_ERROR("Block_Entity_Store::save: rename failed: " + rename_error.message());
        return false;
    }
    return true;
}

} // namespace Block_Entity_Store
