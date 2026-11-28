// Same 32-bit operations and order as Fixed_Worldgen_Material.h.
// No floating-point instructions, signed division only by positive 32.
const uint FIXED_SALT_ORE=0x531f8421u;
const uint FIXED_SALT_COPPER=0xc03375e7u;
const uint FIXED_SALT_LAPIS=0x4b17f33du;
const uint FIXED_SALT_COAL=0x91517de7u;
uint fwMix(uint x) {
    x^=x>>16u;x*=0x7feb352du;x^=x>>15u;x*=0x846ca68bu;
    return x^(x>>16u);
}
uint fwLattice(int x,int y,int z,uint seed,uint salt) {
    uint h=(seed^salt)^uint(x)*0x9e3779b9u
                      ^uint(y)*0x85ebca6bu
                      ^uint(z)*0xc2b2ae35u;
    return fwMix(h)>>16u;
}
int fwFloorDiv32(int x){int q=x/32;return q-(x<0&&(uint(x)&31u)!=0u?1:0);}
uint fwFade(uint r){uint t=r*8u;return (t*t*(768u-2u*t)+32768u)>>16u;}
uint fwLerp(uint a,uint b,uint t){return (a*(256u-t)+b*t+128u)>>8u;}
uint fwNoise3(int x,int y,int z,uint seed,uint salt) {
    int ix=fwFloorDiv32(x),iy=fwFloorDiv32(y),iz=fwFloorDiv32(z);
    uint fx=fwFade((uint(x)&31u));
    uint fy=fwFade((uint(y)&31u));
    uint fz=fwFade((uint(z)&31u));
    uint a=fwLerp(fwLattice(ix,iy,iz,seed,salt),fwLattice(ix+1,iy,iz,seed,salt),fx);
    uint b=fwLerp(fwLattice(ix,iy+1,iz,seed,salt),fwLattice(ix+1,iy+1,iz,seed,salt),fx);
    uint c=fwLerp(fwLattice(ix,iy,iz+1,seed,salt),fwLattice(ix+1,iy,iz+1,seed,salt),fx);
    uint d=fwLerp(fwLattice(ix,iy+1,iz+1,seed,salt),fwLattice(ix+1,iy+1,iz+1,seed,salt),fx);
    return fwLerp(fwLerp(a,b,fy),fwLerp(c,d,fy),fz);
}
uint fwMaterial(int x,int y,int z,int depth,uint biome,uint seed,uint ids[10]) {
    if(depth<=4)return 0u;
    uint ore=fwNoise3(x,y,z,seed,FIXED_SALT_ORE);
    if(depth>=250)return ore>55049u?ids[2]:(ore>49807u?ids[3]:ids[1]);
    if(depth>=90 && ore>59965u)return ids[3];
    if(depth>=90 && ore>56360u)return ids[4];
    if(fwNoise3(x,y,z,seed,FIXED_SALT_COPPER)>56360u)return ids[5];
    if(depth>=90){
        if(fwNoise3(x,y,z,seed,FIXED_SALT_LAPIS)>57671u)return ids[6];
        if(fwNoise3(x,y,z,seed,FIXED_SALT_COAL)>52428u)return ids[7];
        return ore>48496u?ids[8]:ids[0];
    }
    if(fwNoise3(x,y,z,seed,FIXED_SALT_COAL)>52428u)return ids[7];
    if(fwNoise3(x,y,z,seed,FIXED_SALT_LAPIS)>60292u)return ids[6];
    return ore>53739u?ids[8]:(ore>45875u&&biome==4u?ids[9]:ids[0]);
}
