// Canonical binary32 CPU/GLSL arithmetic. Generated shader copies must match.
float expNegative(float x) {
    // exp(-x), x>=0. Reduce by 128 and square seven times.
    precise float r=-x/128.0f, term=1.0f, sum=1.0f;
    // On the terrain argument x<18, term 6 and later are less than
    // half an FP32 ULP of the running sum (>0.85); they cannot change it.
    // Keep the original recurrence for callers outside the proved interval.
    int terms=(x>=0.0f && x<=18.0f)?5:16;
    for(int i=1;i<=terms;++i) { term*=r/float(i);sum+=term; }
    for(int i=0;i<7;++i) sum*=sum;
    return sum;
}
float clamp01(float x) {{precise float result=clamp(x,0.0f,1.0f);return result;}}
float normalized(float x) {{precise float result=clamp01(x*0.5f+0.5f);return result;}}
float spread(float x) {
    precise float t=(normalized(x)-0.5f)/(0.14f*1.41421356237f);
    precise float term=t,sum=t;
    // normalized is in [0,1], |t|<=2.526. At i=28 the absolute
    // addend is <2.0e-9*|t| and all following addends shrink.
    // The rounded sum after step 27 has |sum|>0.13*|t| (t!=0),
    // so every remaining addend is below half an FP32 ULP. Same bits.
    for(int i=1;i<=27;++i) {term*=(-t*t)/float(i);sum+=term/float(2*i+1);}
    {precise float result=clamp01(0.5f*(1.0f+1.1283791670955125739f*sum));return result;}
}
float smoothCurve(float a,float b,float x) {
    precise float t=clamp01((x-a)/(b-a));{precise float result=t*t*(3.0f-2.0f*t);return result;}
}
const float knots[9]=WG_FLOAT9(-1.0f,-0.62f,-0.34f,-0.17f,-0.06f,0.10f,0.38f,0.70f,1.0f);
const float elevations[9]=WG_FLOAT9(17.0f,33.0f,50.0f,59.5f,65.0f,71.0f,81.0f,93.0f,107.0f);
float elevation(float c) {
    if(c<=knots[0]) return elevations[0];
    for(int i=1;i<9;++i) if(c<=knots[i])
        {precise float result=elevations[i-1]+(elevations[i]-elevations[i-1])*smoothCurve(knots[i-1],knots[i],c);return result;}
    return elevations[8];
}
float heightAt(Raw r,int low,int high) {
    precise float c=clamp(r.value[2],-1.0f,1.0f), e=normalized(r.value[3]), m=normalized(r.value[7]);
    precise float base=elevation(c), land=smoothCurve(-0.32f,0.02f,c), rugged=1.0f-smoothCurve(0.35f,0.85f,e);
    precise float dist=(base-63.0f)/11.0f;
    precise float shore=0.30f+0.70f*clamp01(1.0f-expNegative(dist*dist));
    precise float hill=(9.0f+rugged*34.0f)*(0.30f+0.70f*land)*shore;
    precise float gate=smoothCurve(0.50f,0.80f,m)*rugged*land*shore;
    precise float detail=(2.5f+rugged*5.5f)*(0.35f+0.65f*land);
    {precise float result=clamp(base+r.value[5]*hill+gate*235.0f+r.value[6]*detail,float(low)+1.0f,float(high));return result;}
}
Terrain reconstruct(Raw here,Raw east,Raw north,int low,int high) {
    Terrain t;
    t.height=heightAt(here,low,high);
    t.slope=max(abs(heightAt(east,low,high)-t.height),abs(heightAt(north,low,high)-t.height));
    t.temperature=spread(here.value[0]);t.humidity=spread(here.value[1]);
    t.continental=clamp(here.value[2],-1.0f,1.0f);t.erosion=normalized(here.value[3]);
    t.weirdness=normalized(here.value[4]);t.mountain=normalized(here.value[7]);
    return t;
}
