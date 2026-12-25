WG_LAYER_CONST float kSeaLevel=63.0f,kMountainHeight=118.0f,kHighMountainHeight=175.0f,kPlateauHeight=92.0f;
WG_LAYER_CONST uint B_Alpine_Meadow=34u;
WG_LAYER_CONST uint B_Aspen_Grove=28u;
WG_LAYER_CONST uint B_Badlands=31u;
WG_LAYER_CONST uint B_Beach=2u;
WG_LAYER_CONST uint B_Beech_Forest=27u;
WG_LAYER_CONST uint B_Cherry_Grove=26u;
WG_LAYER_CONST uint B_Cold_Desert=32u;
WG_LAYER_CONST uint B_Cold_Ocean=35u;
WG_LAYER_CONST uint B_Coral_Reef=37u;
WG_LAYER_CONST uint B_Count=39u;
WG_LAYER_CONST uint B_Desert=9u;
WG_LAYER_CONST uint B_Forest=4u;
WG_LAYER_CONST uint B_High_Mountains=15u;
WG_LAYER_CONST uint B_Ice_Fields=13u;
WG_LAYER_CONST uint B_Jungle=7u;
WG_LAYER_CONST uint B_Mangrove_Swamp=25u;
WG_LAYER_CONST uint B_Meadow=29u;
WG_LAYER_CONST uint B_Mountains=14u;
WG_LAYER_CONST uint B_Mushroom_Fields=38u;
WG_LAYER_CONST uint B_Ocean=0u;
WG_LAYER_CONST uint B_Plains=3u;
WG_LAYER_CONST uint B_Plateau=16u;
WG_LAYER_CONST uint B_Savanna=8u;
WG_LAYER_CONST uint B_Shallow_Water=1u;
WG_LAYER_CONST uint B_Shrubland=30u;
WG_LAYER_CONST uint B_Sky=19u;
WG_LAYER_CONST uint B_Slime=17u;
WG_LAYER_CONST uint B_Snowy_Taiga=33u;
WG_LAYER_CONST uint B_Solar=18u;
WG_LAYER_CONST uint B_Steppe=11u;
WG_LAYER_CONST uint B_Stone_Desert=10u;
WG_LAYER_CONST uint B_Swamp=24u;
WG_LAYER_CONST uint B_Taiga=6u;
WG_LAYER_CONST uint B_Temperate_Rainforest=23u;
WG_LAYER_CONST uint B_Tundra=12u;
WG_LAYER_CONST uint B_Warm_Ocean=36u;
WG_LAYER_CONST uint M_Cloud_Stone=48u;
WG_LAYER_CONST uint M_Dirt=2u;
WG_LAYER_CONST uint M_Grass=1u;
WG_LAYER_CONST uint M_Mycelium=1287u;
WG_LAYER_CONST uint M_Coarse_Dirt=1289u,M_Podzol=1290u;
WG_LAYER_CONST uint M_Gravel=13u;
WG_LAYER_CONST uint M_Ice=49u;
WG_LAYER_CONST uint M_Mud=46u;
WG_LAYER_CONST uint M_Red_Sand=12u;
WG_LAYER_CONST uint M_Sand=4u;
WG_LAYER_CONST uint M_Slime_Block=42u;
WG_LAYER_CONST uint M_Snow_Block=14u;
WG_LAYER_CONST uint M_Stone=5u;
// lo/hi words, arithmetic modulo 2^64 (same as unsigned CPU hash).
uvec2 multiply64(uvec2 a,uvec2 b) {
    uint hi,lo; umulExtended(a.x,b.x,hi,lo);
    return uvec2(lo,hi+a.x*b.y+a.y*b.x);
}
uvec2 shiftRight29(uvec2 v) { return uvec2((v.x>>29u)|(v.y<<3u),v.y>>29u); }
uvec2 signedWords(int x) { return uvec2(uint(x),x<0 ? 0xffffffffu : 0u); }
int surfaceRoll(int x,int z,uint s) {
    uvec2 h=uvec2(s,0u);
    h^=multiply64(signedWords(x),uvec2(0x85EBCA87u,0x9E3779B1u));
    h^=multiply64(signedWords(z),uvec2(0x27D4EB4Fu,0xC2B2AE3Du));
    h^=uvec2(0x9E3779F9u,0x165667B1u); // salt=1
    h^=shiftRight29(h);
    h=multiply64(h,uvec2(0x1CE4E5B9u,0xBF58476Du));
    h.x^=h.y; // h ^= h >> 32
    return int(((h.y%100u)*96u+h.x%100u)%100u); // 2^32 mod 100 = 96
}
float smoothCurve(float a,float b,float x) {
    precise float t=clamp((x-a)/(b-a),0.0f,1.0f);
    precise float result=t*t*(3.0f-2.0f*t);return result;
}
bool nearOcean(Terrain column) {return column.height<kSeaLevel+6.0f || column.continental < -0.14f;}
uint classify(Terrain column) {
    if (single_biome != 0u) return selected_biome;
    float h = column.height;
    float t = column.temperature;
    float wet = column.humidity;
    float rugged = 1.0f - smoothCurve(0.35f, 0.85f, column.erosion);
    float relief = column.mountain;
    float weird = column.weirdness;
    if (h < kSeaLevel - 16.0f) {
        if (t < 0.25f) return B_Cold_Ocean;
        if (t > 0.64f && wet > 0.57f && h > kSeaLevel - 34.0f)
            return B_Coral_Reef;
        if (t > 0.62f) return B_Warm_Ocean;
        return B_Ocean;
    }
    if (h < kSeaLevel - 1.0f) {
        if (t < 0.25f) return B_Cold_Ocean;
        if (t > 0.64f && wet > 0.57f && h > kSeaLevel - 34.0f)
            return B_Coral_Reef;
        if (t > 0.62f) return B_Warm_Ocean;
        return B_Shallow_Water;
    }
    if (h <= kSeaLevel + 3.0f && column.slope < 2.6f) return B_Beach;
    if (rugged > 0.40f && h >= kHighMountainHeight) return B_High_Mountains;
    if (rugged > 0.40f && h >= kMountainHeight) return B_Mountains;
    if (rugged < 0.40f && h >= kPlateauHeight && relief > 0.55f)
        return B_Plateau;
    if (h >= 103.0f && h < kMountainHeight && relief > 0.52f && t < 0.58f)
        return B_Alpine_Meadow;
    bool lowland = h <= kSeaLevel + 17.0f;
    if (lowland && nearOcean(column) && column.slope < 1.7f && wet > 0.74f) {
        if (t > 0.66f) return B_Mangrove_Swamp;
        if (t > 0.30f && t < 0.78f) return B_Swamp;
    }
    if (weird > 0.84f && wet > 0.66f && t > 0.30f && t < 0.72f)
        return B_Mushroom_Fields;
    if (t > 0.72f && wet < 0.30f) {
        if (weird > 0.58f) return B_Badlands;
        return B_Desert;
    }
    if (t > 0.78f && wet < 0.43f && weird > 0.48f) return B_Stone_Desert;
    if (t > 0.67f && wet > 0.78f) return B_Jungle;
    if (t > 0.66f && wet >= 0.38f && wet <= 0.67f) return B_Savanna;
    if (t > 0.67f && wet > 0.67f) return B_Temperate_Rainforest;
    if (t < 0.12f) return B_Ice_Fields;
    if (t < 0.24f && wet < 0.40f) return B_Tundra;
    if (t < 0.32f && wet > 0.48f) return B_Snowy_Taiga;
    if (t < 0.30f && wet < 0.28f) return B_Cold_Desert;
    if (t < 0.40f && wet > 0.56f) return B_Taiga;
    if (t > 0.40f && t < 0.70f && wet > 0.80f) return B_Temperate_Rainforest;
    if (t > 0.42f && t < 0.72f && wet > 0.54f && wet <= 0.80f && weird > 0.70f)
        return B_Cherry_Grove;
    if (t > 0.42f && t < 0.68f && wet > 0.59f && h > 78.0f && relief > 0.35f)
        return B_Beech_Forest;
    if (t > 0.28f && t < 0.47f && wet > 0.34f && wet < 0.70f)
        return B_Aspen_Grove;
    if (floor(column.height) >= kSeaLevel && floor(column.height) <= kSeaLevel + 14 &&
        column.continental < 0.30f && wet > 0.80f && t >= 0.55f && t <= 0.95f &&
        column.erosion >= 0.35f && column.erosion <= 0.75f && weird > 0.45f && nearOcean(column))
        return B_Slime;
    if (wet > 0.73f && t > 0.28f && t < 0.62f) return B_Forest;
    if (t > 0.58f && wet < 0.39f) return B_Steppe;
    if (wet < 0.36f) return B_Shrubland;
    if (wet > 0.60f && column.slope < 1.8f) return B_Meadow;
    if (wet < 0.51f) return B_Plains;
    return B_Plains;
}
uint surfaceBlockForRoll(Terrain column,uint biome,int chance) {
    float h = column.height;
    if (h < kSeaLevel - 1.0f) {
        if (h >= kSeaLevel - 5.0f) return M_Sand;
        if (h >= kSeaLevel - 14.0f) return chance < 70 ? M_Sand : M_Gravel;
        if (h >= kSeaLevel - 30.0f) return chance < 55 ? M_Gravel : M_Stone;
        return chance < 25 ? M_Gravel : M_Stone;
    }
    switch (biome) {
        case B_Beach:
            if (column.temperature < 0.25f) return M_Gravel;
            return chance < 92 ? M_Sand : M_Gravel;
        case B_Desert:
        case B_Cold_Desert:
            return chance < 82 ? M_Sand : M_Red_Sand;
        case B_Badlands:
            return chance < 82 ? M_Red_Sand : M_Stone;
        case B_Swamp:
        case B_Mangrove_Swamp:
            return M_Mud;
        case B_Stone_Desert:
        case B_Mountains:
        case B_High_Mountains:
        case B_Solar:
            if (h > 150.0f && column.temperature < 0.55f) return M_Snow_Block;
            return M_Stone;
        case B_Ice_Fields:
            return chance < 65 ? M_Snow_Block : M_Ice;
        case B_Tundra:
        case B_Snowy_Taiga:
            return chance < 75 ? M_Snow_Block : M_Grass;
        case B_Cold_Ocean:
            return chance < 58 ? M_Gravel : M_Stone;
        case B_Alpine_Meadow:
        case B_Meadow:
        case B_Cherry_Grove:
        case B_Beech_Forest:
        case B_Aspen_Grove:
        case B_Temperate_Rainforest:
            return M_Grass;
        case B_Mushroom_Fields:
            return M_Mycelium;
        case B_Steppe:
        case B_Savanna:
        case B_Shrubland:
            return chance < 35 ? M_Red_Sand : M_Grass;
        case B_Slime:
            return M_Slime_Block;
        case B_Sky:
            return M_Cloud_Stone;
        default:
            if (column.slope > 6.0f) return M_Stone;
            return M_Grass;
    }
}
uint soilCoverForSite(uint material,uint biome,int world_x,int world_z) {
    if(material!=M_Grass)return material;
    if(biome!=B_Taiga&&biome!=B_Steppe&&biome!=B_Savanna&&biome!=B_Shrubland)return material;
    // Globally aligned eight-block patches, including negative coordinates.
    const int soilRoll=surfaceRoll(world_x&~7,world_z&~7,seed^0x77ab19u);
    if(biome==B_Taiga)return soilRoll<34?M_Podzol:material;
    return soilRoll<30?M_Coarse_Dirt:material;
}
uint surfaceBlock(Terrain column,uint biome,int world_x,int world_z) {
    return soilCoverForSite(surfaceBlockForRoll(column,biome,surfaceRoll(world_x,world_z,seed)),biome,world_x,world_z);
}
uint mantleBlock(Terrain column,uint biome) {
    switch (biome) {
            case B_Beach:
            case B_Desert:
            case B_Cold_Desert:
                return M_Sand;
            case B_Badlands:
                return M_Red_Sand;
            case B_Swamp:
            case B_Mangrove_Swamp:
                return M_Mud;
            case B_Ocean:
            case B_Shallow_Water:
                return column.height >= kSeaLevel - 14.0f
                     ? M_Sand : M_Gravel;
            case B_Mountains:
            case B_High_Mountains:
            case B_Plateau:
            case B_Alpine_Meadow:
            case B_Stone_Desert:
            case B_Solar:
                return M_Stone;
            case B_Sky:
                return M_Cloud_Stone;
            default:
                return M_Dirt;
        }
}
