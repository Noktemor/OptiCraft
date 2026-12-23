// V6 uses RidgeNoise for materials in a CPU-prepared column. Never use this pass
// to certify full GPU regions or to replace CPU-owned caves, rivers or decorations.
uint ridgeMix(uint h){
    h=(h^(h>>16u))*0x7feb352du;h=(h^(h>>15u))*0x846ca68bu;return h^(h>>16u);
}
const float ridgeC=0.816496580927726f;
const vec3 ridgeGrad[32]=vec3[32](
vec3(1,1,0),vec3(-1,1,0),vec3(1,-1,0),vec3(-1,-1,0),vec3(1,0,1),vec3(-1,0,1),vec3(1,0,-1),vec3(-1,0,-1),vec3(0,1,1),vec3(0,-1,1),vec3(0,1,-1),vec3(0,-1,-1),vec3(1,1,0),vec3(-1,1,0),vec3(1,-1,0),vec3(-1,-1,0),vec3(1,0,1),vec3(-1,0,1),vec3(1,0,-1),vec3(-1,0,-1),vec3(0,1,1),vec3(0,-1,1),vec3(0,1,-1),vec3(0,-1,-1),vec3(ridgeC,ridgeC,ridgeC),vec3(ridgeC,ridgeC,-ridgeC),vec3(ridgeC,-ridgeC,ridgeC),vec3(ridgeC,-ridgeC,-ridgeC),vec3(-ridgeC,ridgeC,ridgeC),vec3(-ridgeC,ridgeC,-ridgeC),vec3(-ridgeC,-ridgeC,ridgeC),vec3(-ridgeC,-ridgeC,-ridgeC));
float ridgeDot(uint h,float x,float y,float z){
    vec3 g=ridgeGrad[ridgeMix(h)>>27];precise float v=(g.x*x+g.y*y)+g.z*z;return v;
}
float ridgeFade(float x){precise float f=x*x*x*(x*(x*6.f-15.f)+10.f);return f;}
float ridgeBlend(float x,float y,float t){precise float f=x+t*(y-x);return f;}
float ridgeRow(uint x0,uint x1,uint yz,float dx,float yy,float zz,float u){
    return ridgeBlend(ridgeDot(x0^yz,dx,yy,zz),ridgeDot(x1^yz,dx-1.f,yy,zz),u);
}
float ridgeContent(ivec3 pos,float freq,vec3 bias,uint seed){
    precise vec3 p=vec3(pos)*freq+bias;
    precise float a=.8f*p.x-.6f*p.z,r=.6f*p.x+.8f*p.z;
    precise float b=.8f*p.y-.6f*r,c=.6f*p.y+.8f*r;
    ivec3 cell=ivec3(floor(vec3(a,b,c)));
    precise float dx=a-float(cell.x),dy=b-float(cell.y),dz=c-float(cell.z);
    precise float u=ridgeFade(dx),v=ridgeFade(dy),w=ridgeFade(dz);
    uint hx=uint(cell.x)*0x9e3779b1u,hy=uint(cell.y)*0x85ebca77u,hz=uint(cell.z)*0xc2b2ae3du;
    uint x1=hx+0x9e3779b1u,y1=hy+0x85ebca77u,z1=hz+0xc2b2ae3du;
    precise float f=ridgeBlend(
      ridgeBlend(ridgeRow(hx,x1,hy^hz^seed,dx,dy,dz,u),ridgeRow(hx,x1,y1^hz^seed,dx,dy-1.f,dz,u),v),
      ridgeBlend(ridgeRow(hx,x1,hy^z1^seed,dx,dy,dz-1.f,u),ridgeRow(hx,x1,y1^z1^seed,dx,dy-1.f,dz-1.f,u),v),w);
    precise float value=(1.32f*f)*.5f+.5f;return value;
}
uint ridgeMaterial(ivec3 p,int depth,uint biome,uint iy,uint ids[10]){
    uint seed=uint(chunk_y[9]);
    int i=12+int(iy)*8;
    float coal=intBitsToFloat(chunk_y[i]),cu=intBitsToFloat(chunk_y[i+1]),fe=intBitsToFloat(chunk_y[i+2]);
    float lap=intBitsToFloat(chunk_y[i+3]),gold=intBitsToFloat(chunk_y[i+(biome==uint(chunk_y[11])?5:4)]);
    float dia=intBitsToFloat(chunk_y[i+6]),rare=intBitsToFloat(chunk_y[i+7]);
    bool moss=(biome==uint(chunk_y[10])&&depth<90);
    float v=(fe<2.f||gold<2.f||dia<2.f||rare<2.f||moss)?ridgeContent(p,.11f,vec3(0),seed):.5f;
    // Guard tiny decision-boundary intervals against nonconforming implementations:
    // zero asks the CPU for that voxel, and is never interpreted as a material ID.
    const float guard=.000002f;
    if(abs(v-rare)<=guard || abs(v-dia)<=guard || abs((1.f-v)-gold)<=guard)return 0u;
    if(v>rare)return ids[2];if(v>dia)return ids[3];if(1.f-v>gold)return ids[4];
    if(cu<2.f){float n=ridgeContent(p,.13f,vec3(31.7f,-4.2f,9.9f),seed);if(abs(n-cu)<=guard)return 0u;if(n>cu)return ids[5];}
    if(lap<2.f){float n=ridgeContent(p,.13f,vec3(43.1f,-12.3f,7.4f),seed);if(abs(n-lap)<=guard)return 0u;if(n>lap)return ids[6];}
    if(coal<2.f){float n=ridgeContent(p,.13f,vec3(-17.3f,12.6f,5.1f),seed);if(abs(n-coal)<=guard)return 0u;if(n>coal)return ids[7];}
    if(abs(v-fe)<=guard || (moss&&abs(v-.68855f)<=guard))return 0u;
    if(v>fe)return ids[8];return moss&&v>.68855f?ids[9]:ids[depth>=250?1:0];
}
