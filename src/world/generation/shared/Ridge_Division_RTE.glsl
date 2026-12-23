// Correctly rounded finite binary32 division from exact mantissa arithmetic.
// The hardware quotient is only a starting estimate; correctness comes from
// comparing the 48-bit integer product, with a restoring-division fallback.
float divRTE(float a,float b){
    uint ab=floatBitsToUint(a),bb=floatBitsToUint(b),sign=(ab^bb)&0x80000000u;
    uint ax=ab&0x7fffffffu,bx=bb&0x7fffffffu;
    if(ax==0u&&bx!=0u&&bx<0x7f800000u)return uintBitsToFloat(sign);
    if(bx==0u||ax>=0x7f800000u||bx>=0x7f800000u)return a/b; // outside finite terrain domain
    int ea=int(ax>>23),eb=int(bx>>23);
    uint ma=ax&0x007fffffu,mb=bx&0x007fffffu;
    if(ea==0){int shift=23-findMSB(ma);ma<<=uint(shift);ea=1-shift;}else ma|=0x00800000u;
    if(eb==0){int shift=23-findMSB(mb);mb<<=uint(shift);eb=1-shift;}else mb|=0x00800000u;
    int exponent=ea-eb;
    if(ma<mb){ma<<=1;--exponent;}
    int biased=exponent+127;
    uint q=0u,rem=0u;
    bool corrected=false;
    precise float approximate=abs(a/b);
    uint bits=floatBitsToUint(approximate);
    int estimated=int((bits>>23)&255u),offset=estimated-biased;
    if(estimated>0&&estimated<255&&biased>0&&biased<255&&offset>=-1&&offset<=1){
        q=(bits&0x007fffffu)|0x00800000u;
        if(offset>0)q<<=uint(offset);else if(offset<0)q>>=uint(-offset);
        uint nh=ma>>9,nl=ma<<23;
        for(int t=0;t<8;++t){
            uint ph,pl;umulExtended(q,mb,ph,pl);
            if(ph>nh||(ph==nh&&pl>nl)){--q;continue;}
            uint low=nl-pl,high=nh-ph-uint(nl<pl);
            if(high!=0u||low>=mb){++q;continue;}
            rem=low;corrected=true;break;
        }
    }
    if(!corrected){
        q=0x00800000u;rem=ma-mb;
        for(int bit=22;bit>=0;--bit){rem<<=1;if(rem>=mb){rem-=mb;q|=1u<<uint(bit);}}
    }
    if(biased<=0){
        int shift=1-biased;
        if(shift>=25)return uintBitsToFloat(sign);
        uint lost=q&((1u<<uint(shift))-1u),halfway=1u<<uint(shift-1);
        q>>=uint(shift);
        if(lost>halfway||(lost==halfway&&(rem!=0u||(q&1u)!=0u)))++q;
        return uintBitsToFloat(sign|q);
    }
    if(rem*2u>mb||(rem*2u==mb&&(q&1u)!=0u))++q;
    if(q==0x01000000u){q>>=1;++biased;}
    if(biased>=255)return uintBitsToFloat(sign|0x7f800000u);
    return uintBitsToFloat(sign|(uint(biased)<<23)|(q&0x007fffffu));
}
