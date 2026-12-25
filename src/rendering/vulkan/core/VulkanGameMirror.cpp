#include "utils/profiling/Mesh_Trace.h"
#include "rendering/vulkan/core/VulkanGameMirror.h"

#include <glm/gtc/type_ptr.hpp>
#include <stdexcept>
#include <filesystem>
#include <cstdlib>
#include <iostream>
#include <algorithm>
#include <cmath>
#include <string_view>
#include "utils/configs/Config_Render.h"

namespace OptiCraft::Vulkan {

void VulkanGameMirror::initialize(GLFWwindow* window,const Block_Registry& registry,
                                  std::span<const World_Material_Palette::Tile> palette) {
    if (window_ || !window) throw std::logic_error("Vulkan game window invalid");
    window_ = window; // borrowed; Window owns and destroys it after Vulkan shutdown
    try {
        auto gpu = VulkanFrameRuntime::GpuPreference::Auto;
        if (const char* choice=std::getenv("OPTICRAFT_VULKAN_GPU")) {
            std::string_view value(choice);
            constexpr std::string_view whitespace=" \t\r\n\f\v";
            const auto first=value.find_first_not_of(whitespace);
            if (first!=std::string_view::npos) {
                value=value.substr(first,value.find_last_not_of(whitespace)-first+1);
                if (value=="integrated") gpu=VulkanFrameRuntime::GpuPreference::Integrated;
                else if (value=="discrete") gpu=VulkanFrameRuntime::GpuPreference::Discrete;
                else if (value!="auto")
                    std::cerr<<"[Vulkan] Unknown OPTICRAFT_VULKAN_GPU '"<<value<<"', using auto\n";
            }
        }
        const char* validation=std::getenv("OPTICRAFT_VULKAN_VALIDATION");
        runtime_.initialize(window_,gpu,validation && std::string_view(validation)=="1",Config::vsync_enabled);
        // Game's resource directory already contains the full existing atlas.
        // SPIR-V is compiled by CMake at build time into this directory.
        std::filesystem::path shaders = "assets/vulkan_shaders";
#if defined(OPTICRAFT_VULKAN_SHADER_DIR)
        // CLion can launch from the project directory instead of the build
        // directory. Prefer the generated SPIR-V next to the CMake build.
        if (!std::filesystem::exists(shaders / "voxel_count.comp.spv"))
            shaders = OPTICRAFT_VULKAN_SHADER_DIR;
#endif
        VulkanLiveWorldRenderer::Config config;config.materialPalette=palette;
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(runtime_.physicalDevice(),&props);
        config.streaming.maxResident=16384;
        if(const char* slots=std::getenv("OPTICRAFT_VULKAN_MAX_RESIDENT")){
            char* end=nullptr;const auto value=std::strtoul(slots,&end,10);
            if(end!=slots && *end=='\0' && value>=8u && value<=65535u)
                config.streaming.maxResident=uint32_t(value);
        }
        config.streaming.uploadsPerFrame=8;
        config.meshing.batchLimit=16;
        // Diagnostic override; the regular configuration remains 16.
        if(const char* limit=std::getenv("OPTICRAFT_VULKAN_MESH_BATCH_LIMIT")){
            char* end=nullptr;const auto n=std::strtoul(limit,&end,10);
            if(end!=limit&&*end=='\0'&&n>=1&&n<=16)config.meshing.batchLimit=uint32_t(n);
        }
        if(const char* batches=std::getenv("OPTICRAFT_VULKAN_MESH_BATCHES"))
            if(std::string_view(batches)=="1")config.meshing.activeBatches=1;
        if(const char* cache=std::getenv("OPTICRAFT_VULKAN_MESH_CACHE"))
            if(std::string_view(cache)=="0")config.meshing.opaqueCacheRects=0;
        if(const char* bitRows=std::getenv("OPTICRAFT_VULKAN_BIT_ROWS"))
            config.meshing.bitRows=std::string_view(bitRows)=="1";
        if(const char* coarse=std::getenv("OPTICRAFT_VULKAN_COARSE_CACHE"))
            if(std::string_view(coarse)=="0")config.meshing.coarseCache=false;
        if(const char* compact=std::getenv("OPTICRAFT_VULKAN_PLANE_COMPACTION"))
            if(std::string_view(compact)=="0")config.meshing.planeCompaction=false;
        if(const char* fast=std::getenv("OPTICRAFT_VULKAN_FAST_OPAQUE"))
            if(std::string_view(fast)=="0")config.meshing.fastOpaque=false;
        if(const char* mixed=std::getenv("OPTICRAFT_VULKAN_FAST_MIXED"))
            if(std::string_view(mixed)=="0")config.meshing.fastMiscQuads=0;
        config.meshing.workBudget=props.deviceType==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU?16u:32u;
        scene_.initialize(runtime_, registry, shaders,
                          "assets/texture/texture_atlas.png", config);
    } catch (...) {
        shutdown();
        throw;
    }
}

void VulkanGameMirror::beginGameFrame(){
    ui_.clear();items_.clear();rain_.clear();wallMapTiles_.clear();entities_.clear();pointLights_.clear();wet_.params={};chestCount_=0;skyBodies_={};drawWorld_=false;clear_={0.1f,0.1f,0.1f,1.f};
}
void VulkanGameMirror::setWorld(const glm::mat4& gameOpenGlViewProjection,const glm::vec3& sky,const glm::vec3& eye,float ambient,float fogEnd,const glm::vec3& sunDirection,const std::array<float,4>& heldLight,const glm::vec4& waterFog){
    viewProjection_=gameOpenGlViewProjection;drawWorld_=true;clear_={sky.r,sky.g,sky.b,1.f};
    // Preserve the negative, render-only ambient codes emitted by Game_Render.
    worldView_.eyeAmbient={eye.x,eye.y,eye.z,std::clamp(ambient,-5.f,5.f)};
    fogEnd=std::max(1.f,fogEnd);
    worldView_.fogColorStart={sky.r,sky.g,sky.b,fogEnd*0.70f};
    worldView_.fogEnd={fogEnd,sunDirection.x,sunDirection.y,sunDirection.z};
    if(waterFog.w>0.f){
        // Fog start < 0 tags the medium without
        // growing the 128-byte push constants shared by the world pipelines.
        const auto linear=[](float c){return c<=.04045f?c/12.92f:std::pow((c+.055f)/1.055f,2.4f);};
        worldView_.fogColorStart={linear(waterFog.r),linear(waterFog.g),linear(waterFog.b),-1.f};
        worldView_.fogEnd[0]=waterFog.w;
        clear_={worldView_.fogColorStart[0],worldView_.fogColorStart[1],worldView_.fogColorStart[2],1.f};
    }
    worldView_.heldLight=heldLight;
}
void VulkanGameMirror::setSkyBodies(const glm::mat4& gameVp,const glm::vec3& eye,
        const glm::vec3& right,const glm::vec3& up,
        const glm::vec3& sun,const glm::vec3& moon,
        float sunDarkness,float moonDarkness,float moonIllumination,
        float animationTime,float skyBrightness,float cloudiness,float lightning_flash){
    skyBodies_={};
    auto project=[&](const glm::vec3& direction,float radius,std::array<float,4>& screen)->float{
        // Same billboard distance/radius as the working OpenGL sky renderer.
        const glm::vec3 center=eye+direction*400.0f;
        const glm::vec4 clip=gameVp*glm::vec4(center,1.0f);
        if(clip.w<=0.01f)return 0.0f;
        const glm::vec2 p=glm::vec2(clip)/clip.w;
        const glm::vec4 cx=gameVp*glm::vec4(center+right*radius,1.0f);
        const glm::vec4 cy=gameVp*glm::vec4(center+up*radius,1.0f);
        if(cx.w<=0.01f||cy.w<=0.01f)return 0.0f;
        const glm::vec2 dx=glm::vec2(cx)/cx.w-p;
        const glm::vec2 dy=glm::vec2(cy)/cy.w-p;
        // Vulkan window has a positive-height viewport: its Y points down.
        screen={p.x,-p.y,glm::length(dx),glm::length(dy)};
        return glm::clamp((direction.y+0.06f)/0.12f,0.0f,1.0f);
    };
    const float sunVisible=project(sun,28.0f,skyBodies_.sun);
    const float moonVisible=project(moon,20.0f,skyBodies_.moon);
    skyBodies_.phases={sunVisible,glm::clamp(sunDarkness,0.0f,1.0f),
                       moonVisible,glm::clamp(moonIllumination,-1.0f,1.0f)};
    skyBodies_.extra[0]=glm::clamp(moonDarkness,0.0f,1.0f);
    const float flash=std::isfinite(lightning_flash) ? .18f * glm::clamp(lightning_flash,0.f,1.f) : 0.f;
    // The integer flag stays unchanged (daylight above the horizon), and the
    // fractional part carries the bounded flash without widening the ABI.
    skyBodies_.extra[1]=(sun.y>-.28f?1.f:0.f)+flash;
    skyBodies_.extra[2]=glm::clamp(1.0f-skyBrightness,0.0f,1.0f);
    skyBodies_.extra[3]=glm::clamp(cloudiness,0.0f,1.0f);
    skyBodies_.sunDirection={sun.x,sun.y,sun.z,animationTime};
    if(skyBodies_.extra[1]>0.f || skyBodies_.extra[2]>0.f || skyBodies_.extra[3]>0.f){
        const auto inv=glm::inverse(gameVp);
        auto ray=[&](float x,float y){const auto q=inv*glm::vec4(x,-y,0.f,1.f);return glm::vec3(q)-eye*q.w;};
        const auto center=ray(0,0), dx=ray(1,0)-center,dy=ray(0,1)-center;
        skyBodies_.rayCenter={center.x,center.y,center.z,eye.x};
        skyBodies_.rayX={dx.x,dx.y,dx.z,eye.z};skyBodies_.rayY={dy.x,dy.y,dy.z,eye.y};
    }
}
void VulkanGameMirror::setMenuClear(const glm::vec3& color){
    drawWorld_=false;ui_.clear();clear_={color.r,color.g,color.b,1.f};
}
void VulkanGameMirror::present(int framebufferWidth, int framebufferHeight, bool closeRequested) try {
    if (!window_ || closeRequested) return;
    runtime_.setFramebufferSize(framebufferWidth, framebufferHeight);
    VulkanFrameRuntime::Frame frame{};
    if (!runtime_.beginFrame(frame)) return;
    glm::mat4 clip(1.0f);
    clip[1][1] = -1.0f;
    clip[2][2] = 0.5f;
    clip[3][2] = 0.5f;
    const glm::mat4 vp = clip * viewProjection_;
    const float* data = glm::value_ptr(vp);
    const auto frustum = GpuFrustum::fromVulkanViewProjection(data);
    std::copy_n(data,16,worldView_.vp.begin());
    scene_.recordFrame(runtime_, frame, worldView_, frustum,drawWorld_,vignetteStrength_,fxaa_,grain_,skyBodies_,clear_,ui_,items_,entities_,pointLights_,floraDistance_,chunkFade_,rain_,wet_,{chestCells_.data(),chestCount_},wallMapTiles_);
    const auto preceding=runtime_.framesPresented();
    runtime_.endFrame(frame);
    scene_.ridgeHeightSubmitted(runtime_.submissionFence(frame.frameSlot));
    if(Mesh_Trace::on() && drawWorld_ && runtime_.framesPresented()!=preceding)
        Mesh_Trace::event("vk_present",Mesh_Trace::vkFrame.load(std::memory_order_relaxed));
} catch (...) {
    // recordFrame may already have changed the CPU stream/mesh tables, even
    // when no queue submission happened. Never re-enter that scene; Game's
    // fallback destroys the whole backend after the real idle barrier.
    runtime_.markFrameFailed();
    throw;
}

void VulkanGameMirror::detachWorld(bool destroyingStream){
    // Minimap tiles and world-local light resources exist even when the optional
    // GPU-owned world is disabled. Always release those resources at a world
    // boundary. resetIdle()/closeIdle() require completed GPU work.
    runtime_.waitForIdleForTeardown();
    scene_.detachWorldIdle(destroyingStream);
}
void VulkanGameMirror::shutdown() noexcept {
    runtime_.waitForIdleForTeardown();
    scene_.shutdown();
    runtime_.destroyIdle(); // scene destruction submits no new GPU work
    window_ = nullptr;
}

} // namespace OptiCraft::Vulkan
