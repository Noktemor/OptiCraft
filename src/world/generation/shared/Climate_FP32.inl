// Canonical binary32 CPU/GLSL arithmetic. Generated shader copies must match.
float noise2d(int field,float x,float z) {
#ifdef __cplusplus
    if(ridge_noise_){
        const auto seed=uint32_t(permutation[field*2048])|(uint32_t(permutation[field*2048+1])<<11u);
        return oc::noise::RidgeNoise{seed^(uint32_t(field)*0xb4b82e39u)}.noise2(x,z);
    }
#endif
    precise float s=0.366025403784439f*(x+z);
    precise float xs=x+s, ys=z+s;
    int xb=int(floor(xs)), yb=int(floor(ys));
    precise float xsi=xs-float(xb), ysi=ys-float(yb);
    int a=int(xsi+ysi);
    int index=(a<<2) | (int(xsi-ysi/2.0f+1.0f-float(a)/2.0f)<<3)
                     | (int(ysi-xsi/2.0f+1.0f-float(a)/2.0f)<<4);
    precise float ssi=(xsi+ysi)*-0.211324865405187f;
    precise float xi=xsi+ssi, yi=ysi+ssi, value=0.0f;
    int base=field*2048;
    for(int i=0;i<4;++i) {
        Lattice c=lattice[index+i];
        precise float dx=xi+c.delta.x, dy=yi+c.delta.y;
        precise float attn=2.0f/3.0f-dx*dx-dy*dy;
        if(attn<=0.0f) continue;
        int px=(xb+c.offsets.x)&2047, py=(yb+c.offsets.y)&2047;
        precise vec2 g=vec2(gradients[base+(permutation[base+px]^py)]);
        precise float ext=g.x*dx+g.y*dy;
        attn*=attn; value+=attn*attn*ext;
    }
    return value;
}
const int octaves[8]=WG_INT8(4,4,5,4,3,5,3,4);
const float frequencies[8]=WG_FLOAT8(0.00055f,0.00075f,0.00022f,0.0018f,0.0009f,0.0022f,0.012f,0.00125f);
float sampleField(int field,float x,float z) {
    precise float frequency=frequencies[field], amp=1.0f, sum=0.0f, weight=0.0f;
    for(int i=0;i<octaves[field];++i) {
        sum+=noise2d(field,x*frequency,z*frequency)*amp;
        weight+=amp;frequency*=2.0f;amp*=0.5f;
    }
    precise float result=sum/weight;return result;
}
