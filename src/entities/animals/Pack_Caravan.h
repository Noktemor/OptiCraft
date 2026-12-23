#pragma once

#include <glm/glm.hpp>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>

namespace Pack_Caravan {
    inline constexpr std::size_t max_members=6;
    inline constexpr int default_limit=4;
    inline constexpr int clamp_limit(int n) noexcept {
        return n<2?2:n>int(max_members)?int(max_members):n;
    }
    inline constexpr std::size_t trail_capacity=32;
    inline constexpr float join_distance=7.f;
    inline constexpr float break_distance=14.f;
    inline constexpr float admit_spacing=2.6f;
    inline constexpr float rest_spacing=2.3f;
    inline constexpr float breadcrumb_spacing=.75f;
    inline constexpr float reach_distance=.45f;
    inline constexpr float max_sample_step=3.f;

    // Runtime only. A caller must disconnect or reset a link when sample()
    // refuses; for no-resource, unloaded, blocked or invalid world positions,
    // the authoritative caravan owner handles the transition, not this policy.
    class Trail {
        std::array<glm::vec3,trail_capacity> route_{};
        glm::vec3 last_observed_{0.f};
        glm::vec3 last_breadcrumb_{0.f};
        std::size_t head_=0,size_=0;
        bool sampled_=false,following_=false;

        static bool finite(glm::vec3 v) noexcept {
            return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);
        }
        static float distance(glm::vec3 a,glm::vec3 b) noexcept {
            return glm::length(a-b);
        }
        glm::vec3 at(std::size_t i) const noexcept {
            return route_[(head_+i)%trail_capacity];
        }
        void append(glm::vec3 point) noexcept {
            route_[(head_+size_)%trail_capacity]=last_breadcrumb_=point;
            ++size_;
        }

    public:
        void clear() noexcept {
            head_=size_=0;
            sampled_=following_=false;
            last_breadcrumb_=last_observed_=glm::vec3(0.f);
        }
        [[nodiscard]] std::size_t size() const noexcept {return size_;}

        [[nodiscard]] bool sample(glm::vec3 predecessor) noexcept {
            if(!finite(predecessor))return false;
            if(!sampled_){
                append(predecessor);
                last_observed_=predecessor;
                sampled_=true;
                return true;
            }
            const float step=distance(predecessor,last_observed_);
            if(!std::isfinite(step)||step>max_sample_step)return false;

            // Preserve a substantial bend that happened between cadence
            // samples. Ignore tiny observational jitter in either leg.
            const glm::vec3 approach=last_observed_-last_breadcrumb_;
            const glm::vec3 departed=predecessor-last_observed_;
            const float traveled=glm::length(approach);
            const bool corner=traveled>=.45f&&step>=.10f&&
                glm::dot(approach,departed)<=.55f*traveled*step;
            const auto anchor=corner?last_observed_:last_breadcrumb_;
            const bool new_point=distance(predecessor,anchor)>=breadcrumb_spacing;
            const std::size_t needed=std::size_t(corner)+std::size_t(new_point);
            if(needed>trail_capacity-size_)return false;
            if(corner)append(last_observed_);
            if(new_point)append(predecessor);
            last_observed_=predecessor;
            return true;
        }

        [[nodiscard]] std::optional<glm::vec3> target(glm::vec3 follower,glm::vec3 predecessor) noexcept {
            if(!sampled_||!finite(follower)||!finite(predecessor)||
               !(distance(predecessor,last_observed_)<=max_sample_step))return std::nullopt;

            // Reach is strictly FIFO. A later waypoint across a hairpin or a
            // parallel corridor cannot retire an earlier one.
            while(size_&&distance(follower,at(0))<=reach_distance){
                head_=(head_+1)%trail_capacity;
                --size_;
            }

            const glm::vec3 first=size_?at(0):predecessor;
            const float first_leg=distance(follower,first);
            if(!std::isfinite(first_leg))return std::nullopt;
            float remaining=first_leg;
            for(std::size_t i=1;i<size_;++i)remaining+=distance(at(i-1),at(i));
            if(size_)remaining+=distance(at(size_-1),predecessor);
            if(!std::isfinite(remaining))return std::nullopt;

            // Hysteresis avoids stop/start at rest. Measure the remaining
            // route rather than straight-line range across corners.
            if(remaining<=(following_?rest_spacing:admit_spacing)){
                following_=false;
                return std::nullopt;
            }
            following_=true;
            const float travel=remaining-rest_spacing;
            if(travel>=first_leg)return first;
            // Do not overshoot spacing when moving along the final approach.
            if(first_leg<=0.f)return std::nullopt;
            return follower+(first-follower)*(travel/first_leg);
        }
    };
}
