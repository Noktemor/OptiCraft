#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "core/game/Game_Entity_Frame_Exchange.h"
namespace OptiCraft::Vulkan {
inline constexpr unsigned EntityBones=64;
struct EntityVertex {
    float position[3],normal[3],uv[2];
    int32_t joints[4];float weights[4];
};
static_assert(sizeof(EntityVertex)==64);
struct EntityTexture {uint32_t width=1,height=1;std::vector<uint8_t> rgba{255,255,255,255};};
struct EntityPrimitive {uint32_t first=0,count=0,texture=0;std::string material;};
struct EntityAsset {
    std::vector<EntityVertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<EntityTexture> textures;
    std::vector<EntityPrimitive> primitives;
};
struct alignas(16) EntityPose {
    std::array<float,16> model{};
    std::array<std::array<float,16>,EntityBones> bones{};
    std::array<float,4> options{}; // x skin count, y hurt flash, z ambient, w packed sky/block + 1 (zero: unsampled)
    std::array<float,4> material_tint{1.f,1.f,1.f,1.f}; // per draw, no new material per pigment
};
static_assert(sizeof(EntityPose)==64+64*EntityBones+32);
// CPU-only immutable animation data. The rig is shared by all poses of a model;
// samples contain no live Mob, graphics resource, or previous-frame reference.
struct EntityRigJoint {
    int parent=-1;
    std::array<float,16> root_parent{},inverse_bind{};
};
struct EntityRig {
    std::vector<EntityRigJoint> joints;
    std::vector<int> order;
};
struct EntityJointSample {
    std::array<float,3> translation{},scale{1.f,1.f,1.f};
    std::array<float,4> rotation{1.f,0.f,0.f,0.f}; // w,x,y,z
    bool hidden=false;
    bool operator==(const EntityJointSample&) const = default;
};
struct EntityAnimationSample {
    std::array<float,3> position{};
    float yaw=0.f,roll=0.f,pivot=0.f,scale=1.f,pitch=0.f;
    std::shared_ptr<const EntityRig> rig;
    std::vector<EntityJointSample> joints;
    // Explicit quaternion root for a prop with its own independently captured
    // placement and pose (e.g. a weapon moving from a floor to a hand socket).
    bool quaternion_root=false;
    std::array<float,4> root_rotation{1.f,0.f,0.f,0.f};
};
struct EntityArmorBox { std::array<float,3> center{},size{}; uint16_t type=0; int8_t joint=-1; uint8_t shape=0; uint32_t leather_color=0; };
struct EntityDraw {
    std::shared_ptr<const EntityAsset> asset;EntityPose pose;std::string hiddenMaterial;Entity_Visual_Motion motion;
    std::shared_ptr<const EntityAnimationSample> animation,previous_animation;
    bool interpolate_skeleton=false;
    // Local equipment volumes captured alongside the immutable body pose.
    std::array<EntityArmorBox,12> armor{};
};
}
