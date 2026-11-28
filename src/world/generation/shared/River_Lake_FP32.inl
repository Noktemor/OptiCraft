WG_INLINE float riverLakeLevel(float spill,float bottom,int inflow){
 if(inflow<400)return -1e30f;
 precise float value=float(inflow)/400.0f;
 uint bits=WG_FLOAT_BITS(value);
 int exponent=int((bits>>23u)&255u)-127;
 precise float mantissa=WG_BITS_FLOAT((bits&0x7fffffu)|0x3f800000u);
 precise float t=(mantissa-1.0f)/(mantissa+1.0f),square=t*t,term=t,sum=t;
 for(int i=3;i<=19;i+=2){term*=square;sum+=term/float(i);}
 precise float logarithm=float(exponent)+sum*2.8853900817779268f;
 precise float depth=1.5f*(1.0f+logarithm);
 precise float result=bottom+min(spill-bottom,depth);return result;
}
