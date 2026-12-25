#pragma once
#include "audio/WorldAudio.h"
#include "entities/hostile/Hostile_Kind.h"
#include <optional>
namespace Whistler_Mimic {
inline constexpr float range=20.f, pitch=1.65f;
inline constexpr float gain=.48f;
inline std::optional<Audio::Sound> voice(Hostile_Kind kind) noexcept {
    using K=Hostile_Kind;using S=Audio::Sound;
    switch(kind){
        case K::Zombie:case K::DuneWorn:return S::Hostile;
        case K::Skeleton:case K::RimeArcher:return S::Skeleton;
        case K::Spider:case K::HeathwatchWeaver:case K::MineSpinner:return S::Spider;
        case K::Witch:return S::Witch;
        case K::Slime:return S::Slime;
        case K::SporeCrawler:return S::SporeCrawler;
        case K::RiftScarab:case K::StoneBorer:return S::RiftScarab;
        default:return {};
    }
}
}
