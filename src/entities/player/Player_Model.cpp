#include "entities/player/Player_Model.h"
#include "utils/logging/Logger.h"

#include <filesystem>
#include <algorithm>
#include <glm/gtc/matrix_transform.hpp>

namespace {
    const char* k_model_path = "assets/mobs/player.glb";
}

void Player_Model::ensure_loaded() {
    if (!enabled || m_tried) return;
    m_tried = true;
    if (!std::filesystem::exists(k_model_path)) {
        // Модели нет — это не ошибка: в инвентаре останется плоский силуэт.
        Logger::info(std::string("Player_Model: ") + k_model_path + " not found, using 2D preview");
        return;
    }
    m_loaded = m_mob.load(k_model_path);
    if (!m_loaded) {
        Logger::warning(std::string("Player_Model: failed to load ") + k_model_path);
        return;
    }
    m_mob.set_anthropomorphic(true);
    // Голова (и её дочерние кости) скрыта в виде от первого лица.
    m_mob.set_hidden_bones_matching("head");
    if (m_mob.has_animation("Idle")) m_mob.play_animation("Idle");
}

void Player_Model::sync_armor(const Inventory& inventory) {
    if(!m_loaded)return;
    // The helmet is not drawn on the headless first-person body.
    // Inventory keeps full gameplay state; this owner carries only visual identity.
    for(size_t i=1;i<Inventory::k_armor_count;++i){
        const auto slot=static_cast<Mob_Equipment_Slot>(size_t(Mob_Equipment_Slot::Helmet)+i);
        const auto item=inventory.get_armor_slot(i);
        Item_Stack appearance{};
        if(!item.is_empty()&&get_block_props(item.type).armor_slot==static_cast<Armor_Slot>(size_t(Armor_Slot::Head)+i)){
            appearance.type=item.type;appearance.count=1;appearance.leather_color=item.leather_color;
        }
        const auto& old=m_mob.equipment()->get(slot);
        if(old.type!=appearance.type||old.leather_color!=appearance.leather_color)
            m_mob.equip(slot,appearance);
    }
}

void Player_Model::set_walking(bool walking) {
    m_walking = walking;
    const char* clip = walking ? "Walk" : "Idle";
    if (m_mob.has_animation(clip)) m_mob.play_animation(clip);
}

void Player_Model::update(float delta_time, const glm::vec3& feet, float yaw_degrees, bool moving,float height) {
    if (!m_loaded) return;
    if (moving != m_walking) set_walking(moving);
    m_mob.set_scale(std::clamp(height/1.8f,.5f,1.f));
    m_mob.set_position(feet);
    m_mob.set_yaw_degrees(yaw_degrees);
    m_mob.update(delta_time);
}

Player_Model_Frame Player_Model::capture_pose(const Mob& source,
        const glm::vec3& feet, float yaw, bool vulkan) {
    Player_Model_Frame frame;
    if (!source.is_loaded()) return frame;
    Mob pose=source; // shared asset, independent instance state
    pose.set_position(feet);
    pose.set_yaw_degrees(yaw);
    pose.set_hidden_bones_matching("head");
    // Empty shader has no GL program. Scoped sinks intercept before any GL call.
    const Shader unused;
    const glm::mat4 identity(1.f);
    if(vulkan) {
        const Mob::EntitySink sink=[&](auto&& draw){frame.vulkan_world=std::move(draw);};
        const Mob::ScopedEntitySink capture(sink);
        pose.render(unused,identity,identity,1.f);
    } else {
        const Mob::ScopedEntitySink suspend_vulkan;
        const Mob::GL_Entity_Sink world=[&](auto&& draw){frame.world=std::move(draw);};
        {const Mob::Scoped_GL_Entity_Sink capture(world);pose.render(unused,identity,identity,1.f);}
        pose.set_hidden_bones_matching("");
        pose.set_position(glm::vec3(0.f));
        pose.set_yaw_degrees(0.f);
        const Mob::GL_Entity_Sink preview=[&](auto&& draw){frame.preview=std::move(draw);};
        {const Mob::Scoped_GL_Entity_Sink capture(preview);pose.render(unused,identity,identity,1.f);}
    }
    return frame;
}

std::shared_ptr<const Player_Model_Frame> Player_Model::capture_frame(
        const glm::vec3& feet,float yaw,bool vulkan,int packed_light) const {
    if (!enabled || !m_loaded) return {};
    auto frame=capture_pose(m_mob,feet,yaw,vulkan);
    frame.world.world_light=packed_light;
    frame.vulkan_world.pose.options[3]=float(packed_light+1);
    return std::make_shared<const Player_Model_Frame>(std::move(frame));
}

void Player_Model::render_preview(const Player_Model_Frame& frame,const Shader& shader,
        const glm::mat4& view,const glm::mat4& projection,float ambient,float yaw) {
    const auto transform=glm::rotate(frame.preview.transform,glm::radians(yaw),glm::vec3(0,1,0));
    Mob::render_gl_draw(frame.preview,shader,view,projection,ambient,&transform);
}
