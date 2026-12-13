#include "world/storage/Coffer_Payload.h"
#include "world/blocks/Block_Entity_Store.h"
#include "world/blocks/Record_Player.h"
#include <cmath>
#include "world/blocks/Record_Player.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <limits>
#include <iomanip>
#include "world/blocks/Block_Types.h"
#include "world/crafting/Infusion.h"
#include "world/crafting/Furnace.h"
#include "utils/text/Json.h"
#include "utils/logging/Logger.h"

namespace {
    std::string escape_json_string(const std::string& value) {
        std::string out;
        out.reserve(value.size());
        for (char c : value) {
            if (c == '"' || c == '\\') out += '\\';
            out += c;
        }
        return out;
    }

    void write_item_stack(std::ostringstream& out, size_t slot_index, const Item_Stack& stack) {
        // Пустые слоты не пишем вовсе — при загрузке всё, что не перечислено явно,
        // остаётся пустым по умолчанию (см. Block_Entity::make), так файл заметно короче.
        if (stack.is_empty()) return;
        const std::string& name = get_block_props(stack.type).name;
        out << "{\"slot\":" << slot_index
            << ",\"item\":\"" << escape_json_string(name) << "\""
            << ",\"count\":" << stack.count;
        if(!stack.custom_name.empty())out << ",\"custom_name\":\"" << escape_json_string(sanitize_item_name(stack.custom_name)) << "\"";
        if(stack.survey_id)out<<",\"survey_id\":"<<stack.survey_id;
        if(stack.coffer){out<<",\"coffer\":\"";Coffer_Payload::write_hex(out,stack);out<<'"';}
        if (stack.damage > 0) out << ",\"damage\":" << stack.damage;
        if (stack.enchant_durability) out << ",\"unbreaking\":" << stack.enchant_durability;
        if (stack.enchant_efficiency) out << ",\"efficiency\":" << stack.enchant_efficiency;
        if (stack.enchant_fortune) out << ",\"fortune\":" << stack.enchant_fortune;
        if (stack.enchant_sharpness) out << ",\"sharpness\":" << stack.enchant_sharpness;
        if (stack.enchant_protection) out << ",\"protection\":" << stack.enchant_protection;
        if (stack.enchant_looting) out << ",\"looting\":" << stack.enchant_looting;
        if (stack.enchant_feather_falling) out << ",\"feather_falling\":" << stack.enchant_feather_falling;
        out << "},";
    }
}

namespace Block_Entity_Store {

bool load(const std::filesystem::path& path, Block_Entity_Map& out_entities) {
    out_entities.clear();
    if (!std::filesystem::exists(path)) {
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
                if (!slot_index_value || !item_name_value || !item_name_value->is_string()) continue;

                const size_t slot_index = static_cast<size_t>(json_read_int(*slot_index_value, -1));
                if (slot_index >= entity.slots.size()) continue; // битые/устаревшие данные — молча пропускаем

                const Block_ID id = registry.get_block_id(item_name_value->string_value);
                if (id == 0) continue; // блок с таким именем больше не существует (например, правили blocks.json)

                Item_Stack stack;
                stack.type = static_cast<Block_Types>(id);
                stack.count = count_value ? json_read_int(*count_value, 0) : 0;
                if (const Json_Value* damage_value = slot_entry.find("damage")) {
                    stack.damage = std::max(0, json_read_int(*damage_value, 0));
                }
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
                if(const auto* n=slot_entry.find("custom_name");n&&n->is_string()&&max_stack_for(stack.type)==1)stack.custom_name=sanitize_item_name(n->string_value);
                if(const auto* data=slot_entry.find("coffer");data){
                    if(!data->is_string()||!Coffer_Payload::read_hex(data->string_value,stack))return false;
                }
                if(const auto* m=slot_entry.find("survey_id");m){
                    if(!m->is_number()||m->number_value<1||m->number_value>k_max_survey_ref||
                       std::floor(m->number_value)!=m->number_value)return false;
                    stack.survey_id=uint32_t(m->number_value);
                }
                if(!valid_survey_ref(stack))return false;
                if(entity_type==Block_Entity_Type::Rift_Coffer&&stack.type==Block_Types::Rift_Coffer)return false;
                if(entity_type==Block_Entity_Type::Record_Player&&!Record_Player::valid_disc(stack))return false;
                entity.slots[slot_index] = std::move(stack);
            }
        }

        if (entity_type == Block_Entity_Type::Furnace) {
            Furnace::sanitize_timers(entity);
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
        out_entities[world_pos] = std::move(entity);
    }

    return true;
}

bool save(const std::filesystem::path& path, const Block_Entity_Map& entities) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }

    std::ostringstream out;
    out << std::setprecision(std::numeric_limits<float>::max_digits10);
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
        if (entity.type == Block_Entity_Type::Furnace) {
            out << ",\"burn_left\":" << entity.burn_time_left
                << ",\"burn_total\":" << entity.burn_time_total
                << ",\"cook\":" << entity.cook_progress
                << ",\"furnace_input\":" << static_cast<int>(entity.furnace_input);
        }
        if(entity.type==Block_Entity_Type::Record_Player&&Record_Player::playing(entity))
            out<<",\"record_ticks_left\":"<<entity.record_ticks_left;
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

        std::ostringstream slots_stream;
        for (size_t i = 0; i < entity.slots.size(); ++i) {
            write_item_stack(slots_stream, i, entity.slots[i]);
        }
        std::string slots_text = slots_stream.str();
        if (!slots_text.empty()) slots_text.pop_back(); // хвостовая запятая
        out << slots_text << "]}";
    }
    out << "]}";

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
