#pragma once
#include "audio/WorldAudio.h"
#include "world/logic/Echo_Sensor.h"
#include "world/blocks/Bone_Block.h"

namespace Copper_Resonator {
inline constexpr Audio::Sound timbre(Block_Types support,Tool_Type effective_tool){
    using B=Block_Types;
    using S=Audio::Sound;
    // Registry-owned blocks use existing IDs. Ice and Nether Fossil are
    // OptiCraft materials, not aliases for external game's block assets.
    if(support==static_cast<B>(258))return S::Resonator_Bell; // Gold Block
    if(support==static_cast<B>(800))return S::Resonator_Flute; // Packed Clay
    if(support==B::Ice)return S::Resonator_Chime;
    if(Echo_Sensor::wool(support))return S::Resonator_Guitar;
    if(support==B::Nether_Fossil||support==Bone_Block::block)return S::Resonator_Xylophone;
    if(support==B::Sand||support==B::Gravel)return S::Resonator_Snare;
    if(support==static_cast<B>(260))return S::Resonator_Tick; // Glass
    if(effective_tool==Tool_Type::Axe)return S::Resonator_Bass;
    if(effective_tool==Tool_Type::Pickaxe)return S::Resonator_Drum;
    return S::Resonator_Harp;
}
}
