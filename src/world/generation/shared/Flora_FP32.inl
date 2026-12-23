// Shared flora decisions. Preserve production RNG draws, prefilters and IDs.
uvec2 floraMul(uvec2 a,uvec2 b){uint hi,lo;umulExtended(a.x,b.x,hi,lo);return uvec2(lo,hi+a.x*b.y+a.y*b.x);}
uvec2 floraSigned(int x){return uvec2(uint(x),x<0?0xffffffffu:0u);}
uvec2 floraShift(uvec2 a,uint n){return n>=32u?uvec2(a.y>>(n-32u),0u):uvec2((a.x>>n)|(a.y<<(32u-n)),a.y>>n);}
uvec2 floraHash(int x,int z,uint seed,uint salt){
 uvec2 h=uvec2(seed,0u)^floraMul(floraSigned(x),uvec2(0x85ebca87u,0x9e3779b1u))^floraMul(floraSigned(z),uvec2(0x27d4eb4fu,0xc2b2ae3du))^floraMul(uvec2(salt,0u),uvec2(0x9e3779f9u,0x165667b1u));
 h^=floraShift(h,29u);h=floraMul(h,uvec2(0x1ce4e5b9u,0xbf58476du));h.x^=h.y;return h;
}
uint floraMod(uvec2 h,uint n){uint base=((0xffffffffu%n)+1u)%n;return ((h.y%n)*base+h.x%n)%n;}
WG_FLORA_CONST uint F_M_Air=0u;
WG_FLORA_CONST uint F_M_Azure_Bluet=446u;
WG_FLORA_CONST uint F_M_Blue_Orchid=198u;
WG_FLORA_CONST uint F_M_Bog_Grass=197u;
WG_FLORA_CONST uint F_M_Brown_Mushroom=1087u;
WG_FLORA_CONST uint F_M_Dandelion=1089u;
WG_FLORA_CONST uint F_M_Cactus=191u;
WG_FLORA_CONST uint F_M_Carrot_Crop_3=69u;
WG_FLORA_CONST uint F_M_Cattail=189u;
WG_FLORA_CONST uint F_M_Cornflower=440u;
WG_FLORA_CONST uint F_M_Dead_Bush=199u;
WG_FLORA_CONST uint F_M_Dry_Bush=192u;
WG_FLORA_CONST uint F_M_Fern=30u;
WG_FLORA_CONST uint F_M_Flower=31u;
WG_FLORA_CONST uint F_M_Grass=1u;
WG_FLORA_CONST uint F_M_Gravel=13u;
WG_FLORA_CONST uint F_M_Ice=49u;
WG_FLORA_CONST uint F_M_Lilac=444u;
WG_FLORA_CONST uint F_M_Moss=32u;
WG_FLORA_CONST uint F_M_Mushroom=33u;
WG_FLORA_CONST uint F_M_Pumpkin=946u;
WG_FLORA_CONST uint F_M_Melon=947u;
WG_FLORA_CONST uint F_M_Orange_Tulip=441u;
WG_FLORA_CONST uint F_M_Oxeye_Daisy=445u;
WG_FLORA_CONST uint F_M_Pink_Tulip=442u;
WG_FLORA_CONST uint F_M_Red_Sand=12u;
WG_FLORA_CONST uint F_M_Reed=190u;
WG_FLORA_CONST uint F_M_Rose=9u;
WG_FLORA_CONST uint F_M_Sand=4u;
WG_FLORA_CONST uint F_M_Slime_Block=42u;
WG_FLORA_CONST uint F_M_Slime_Grass=41u;
WG_FLORA_CONST uint F_M_Snow_Block=14u;
WG_FLORA_CONST uint F_M_Tall_Grass=10u;
WG_FLORA_CONST uint F_M_Water=7u;
WG_FLORA_CONST uint F_M_White_Tulip=443u;
WG_FLORA_CONST uint F_M_Wild_Farmland=61u;
WG_FLORA_CONST uint F_M_Wildflower=200u;
WG_FLORA_CONST uint F_B_Alpine_Meadow=34u;
WG_FLORA_CONST uint F_B_Aspen_Grove=28u;
WG_FLORA_CONST uint F_B_Badlands=31u;
WG_FLORA_CONST uint F_B_Beach=2u;
WG_FLORA_CONST uint F_B_Beech_Forest=27u;
WG_FLORA_CONST uint F_B_Cherry_Grove=26u;
WG_FLORA_CONST uint F_B_Cold_Desert=32u;
WG_FLORA_CONST uint F_B_Cold_Ocean=35u;
WG_FLORA_CONST uint F_B_Coral_Reef=37u;
WG_FLORA_CONST uint F_B_Count=39u;
WG_FLORA_CONST uint F_B_Desert=9u;
WG_FLORA_CONST uint F_B_Forest=4u;
WG_FLORA_CONST uint F_B_Birch_Forest=5u;
WG_FLORA_CONST uint F_B_High_Mountains=15u;
WG_FLORA_CONST uint F_B_Ice_Fields=13u;
WG_FLORA_CONST uint F_B_Jungle=7u;
WG_FLORA_CONST uint F_B_Mangrove_Swamp=25u;
WG_FLORA_CONST uint F_B_Meadow=29u;
WG_FLORA_CONST uint F_B_Mountains=14u;
WG_FLORA_CONST uint F_B_Mushroom_Fields=38u;
WG_FLORA_CONST uint F_B_Ocean=0u;
WG_FLORA_CONST uint F_B_Plains=3u;
WG_FLORA_CONST uint F_B_Plateau=16u;
WG_FLORA_CONST uint F_B_Savanna=8u;
WG_FLORA_CONST uint F_B_Shallow_Water=1u;
WG_FLORA_CONST uint F_B_Shrubland=30u;
WG_FLORA_CONST uint F_B_Sky=19u;
WG_FLORA_CONST uint F_B_Slime=17u;
WG_FLORA_CONST uint F_B_Snowy_Taiga=33u;
WG_FLORA_CONST uint F_B_Solar=18u;
WG_FLORA_CONST uint F_B_Steppe=11u;
WG_FLORA_CONST uint F_B_Stone_Desert=10u;
WG_FLORA_CONST uint F_B_Swamp=24u;
WG_FLORA_CONST uint F_B_Taiga=6u;
WG_FLORA_CONST uint F_B_Temperate_Rainforest=23u;
WG_FLORA_CONST uint F_B_Tundra=12u;
WG_FLORA_CONST uint F_B_Warm_Ocean=36u;

uvec2 floraMix(uvec2 h){h=floraMul(h^floraShift(h,30u),uvec2(0x1ce4e5b9u,0xbf58476du));h=floraMul(h^floraShift(h,27u),uvec2(0x133111ebu,0x94d049bbu));return h^floraShift(h,31u);}
uint floraRandom(WG_INOUT(uvec2) state){uint lo=state.x+0x7f4a7c15u;state=uvec2(lo,state.y+0x9e3779b9u+uint(lo<state.x));return floraMix(state).y;}
uint floraRoll(WG_INOUT(uvec2) state){uint lo,hi;do{uint value=floraRandom(state);umulExtended(value,1000u,hi,lo);}while(lo<296u);return hi;}
bool floraAnchor(int x,int z,uint seed){uvec2 self=floraHash(x,z,seed,9u);for(int dz=-1;dz<=1;++dz)for(int dx=-1;dx<=1;++dx){if(dx==0&&dz==0)continue;uvec2 other=floraHash(x+dx,z+dz,seed,9u);if(other.y>self.y||(other.y==self.y&&other.x>=self.x))return false;}return true;}
// Use an explicit signed remainder; GLSL negative % is not portable.
int floraDiv(int x,int d){int q=x/d;return q-((x-q*d<0)?1:0);}
bool floraSparse(int x,int z,uint seed){int cx=floraDiv(x,60),cz=floraDiv(z,60);uvec2 h=floraHash(cx,cz,seed,0x5c1fu);return h.y%100u<40u&&x==cx*60+25+int(floraMod(h,11u))&&z==cz*60+25+int(floraMod(floraShift(h,16u),11u));}
// A cluster is keyed by a 16-column cell, not chunk generation order. Each candidate
// uses the same test in CPU fallback and GPU native world generation.
uint floraGourdSite(int x,int z,uint seed){
 int cx=floraDiv(x,16),cz=floraDiv(z,16);
 uvec2 h=floraHash(cx,cz,seed,0x7067u);
 int dx=x-cx*16-3-int(h.x%10u),dz=z-cz*16-3-int((h.x>>8u)%10u);
 bool spot=(dx==0&&dz==0)||(dx==1&&dz==0&&((h.x>>16u)&1u)!=0u)||
           (dx==-1&&dz==1)||(dx==1&&dz==-1&&((h.x>>17u)&1u)!=0u);
 if(!spot)return 0u;
 uint roll=h.y%48u;
 return roll==0u?1u:roll<7u?2u:0u;
}
uint floraGourd(uint site,uint biome,uint surface){
 if(surface!=F_M_Grass)return 0u;
 if(site==2u&&biome==F_B_Jungle)return F_M_Melon;
 if(site==1u&&(biome==F_B_Plains||biome==F_B_Forest||biome==F_B_Birch_Forest||
              biome==F_B_Beech_Forest||biome==F_B_Taiga||biome==F_B_Meadow||
              biome==F_B_Steppe||biome==F_B_Aspen_Grove||biome==F_B_Savanna))return F_M_Pumpkin;
 return 0u;
}
uint floraPlant(uint biome,uint roll){
 uint frequency=0u,flora=0u;
    switch (biome) {
        case F_B_Jungle:
            frequency = 58; flora = (roll % 3 == 0) ? F_M_Fern : F_M_Bog_Grass; break;
        case F_B_Temperate_Rainforest:
            frequency = 48; flora = ((roll & 1u)!=0u) ? F_M_Fern : F_M_Moss; break;
        case F_B_Forest:
        case F_B_Beech_Forest:
        case F_B_Birch_Forest:
            frequency = 44;
            if (roll % 3 != 0) flora = F_M_Tall_Grass;
            else {
                const uint flowers[8]=WG_FLORA_ARRAY(
                    F_M_Rose, F_M_Flower, F_M_Orange_Tulip,
                    F_M_Pink_Tulip, F_M_White_Tulip,
                    F_M_Lilac, F_M_Oxeye_Daisy, F_M_Dandelion);
                flora = flowers[(roll / 3) % 8];
            }
            break;
        case F_B_Aspen_Grove:
        case F_B_Taiga:
        case F_B_Snowy_Taiga:
        case F_B_Tundra:
            frequency = 58; flora = F_M_Fern; break;
        case F_B_Cherry_Grove:
        case F_B_Meadow:
        case F_B_Alpine_Meadow:
            frequency = 78;
            {
                const uint meadow_flowers[8]=WG_FLORA_ARRAY(
                    F_M_Wildflower, F_M_Flower, F_M_Cornflower,
                    F_M_Pink_Tulip, F_M_Lilac, F_M_Azure_Bluet,
                    F_M_White_Tulip, F_M_Orange_Tulip);
                flora = meadow_flowers[roll % 8];
            }
            break;
        case F_B_Plains:
        case F_B_Steppe:
        case F_B_Savanna:
            frequency = 90;
            flora = ((roll & 1u)!=0u) ? F_M_Tall_Grass :
                ((roll % 5 == 0) ? F_M_Cornflower :
                    (roll % 7 == 0 ? F_M_Dandelion : F_M_Wildflower));
            break;
        case F_B_Swamp:
        case F_B_Mangrove_Swamp:
            frequency = 72;
            flora = (roll % 4 == 0) ? F_M_Cattail
                   : (roll % 4 == 1) ? F_M_Reed
                   : (roll % 4 == 2) ? F_M_Brown_Mushroom : F_M_Bog_Grass;
            break;
        case F_B_Mushroom_Fields:
            frequency = 70;
            flora = ((roll & 1u)!=0u) ? F_M_Mushroom
                  : ((roll & 2u)!=0u) ? F_M_Brown_Mushroom : F_M_Blue_Orchid; break;
        case F_B_Desert:
        case F_B_Cold_Desert:
        case F_B_Badlands:
            frequency = 20; flora = F_M_Dead_Bush; break;
        case F_B_Shrubland:
            frequency = 24; flora = F_M_Dry_Bush; break;
        case F_B_Slime:
            frequency = 55; flora = F_M_Slime_Grass; break;
        default: break;
    }

 return roll<frequency?flora:0u;
}
// Height, ordinary plant ID, wild-carrot flag, cactus length.
uvec4 floraRecord(int x,int z,uint seed,int height,uint biome,uint surface,int high){
 uvec4 result=uvec4(uint(height),0u,0u,0u);
 uvec2 random=floraHash(x,z,seed,2u);uint roll=floraRoll(random),treeRoll=floraRoll(random);
 bool carrotCandidate=false;
 if(roll>=90u)for(int i=0;i<5&&!carrotCandidate;++i){int dx=i==1?1:i==2?-1:0,dz=i==3?1:i==4?-1:0;
  uvec2 h=floraHash(x-dx,z-dz,seed,77u);if(floraMod(h,1000u)>=1u)continue;
  uvec2 shifted=floraShift(h,12u);uint lo=shifted.x+uint(i)*7u;shifted.y+=uint(lo<shifted.x);shifted.x=lo;
  if(i!=0&&floraMod(shifted,100u)>=55u)continue;carrotCandidate=true;
 }
 const uint gourdSite=floraGourdSite(x,z,seed);
 if(roll>=90u&&gourdSite==0u&&!carrotCandidate&&treeRoll!=0u&&!floraAnchor(x,z,seed)&&!floraSparse(x,z,seed))return result;
 if(height<63||height>high-20||surface==F_M_Air||surface==F_M_Water||surface==F_M_Snow_Block||surface==F_M_Ice||surface==F_M_Slime_Block||surface==F_M_Gravel)return result;
 if((surface==F_M_Sand||surface==F_M_Red_Sand)&&biome!=F_B_Desert&&biome!=F_B_Cold_Desert&&biome!=F_B_Badlands)return result;
 result.y=floraPlant(biome,roll);
 const uint gourd=floraGourd(gourdSite,biome,surface);
 if(gourd!=0u)result.y=gourd;
 if(surface==F_M_Grass&&(biome==F_B_Plains||biome==F_B_Forest||biome==F_B_Birch_Forest||biome==F_B_Steppe)){
  for(int i=0;i<5;++i){int dx=i==1?1:i==2?-1:0,dz=i==3?1:i==4?-1:0;
   uint h=floraHash(x-dx,z-dz,seed,77u).x;if(h%1000u>=1u)continue;
   uint center=i==0?biome:floraBiome(x-dx,z-dz);
   bool plains=center==F_B_Plains||center==F_B_Steppe,forest=center==F_B_Forest||center==F_B_Birch_Forest;
   if(!plains&&!forest)continue;if(forest&&(h/1000u)%3u!=0u)continue;
   if(i!=0&&((h>>12u)+uint(i)*7u)%100u>=55u)continue;result.z=1u;result.y=0u;break;
  }
 }
 if((biome==F_B_Desert||biome==F_B_Cold_Desert||biome==F_B_Badlands)&&(surface==F_M_Sand||surface==F_M_Red_Sand)&&floraMod(floraHash(x,z,seed,0xcac7u),83u)==0u)
  result.w=1u+floraMod(floraHash(x,z,seed,0xca72u),3u);
 return result;
}
