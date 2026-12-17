#include "Opti_Anim_Sweep.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace oa {
namespace {
using XYZ=std::array<double,3>;
XYZ xyz(Vec3 v){return {v.x,v.y,v.z};}
bool finite(Vec3 v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}

// В относительной системе коробка неподвижна. Ближайшая часть поверхности
// меняется только при пересечении плоскости одной из шести граней.
// Квадрат расстояния на каждом участке задаётся параболой, в том числе у углов.
double solve(const XYZ& from,const XYZ& to,const XYZ& low,const XYZ& high,
             double r2,bool exclude_end){
    XYZ d{};
    std::array<double,8> cut{};
    std::size_t count=2;
    cut[1]=1.0;
    for(int i=0;i<3;++i){
        d[i]=to[i]-from[i];
        if(d[i]==0)continue;
        for(double face:{low[i],high[i]}){
            double cross=(face-from[i])/d[i];
            if(cross>0&&cross<1)cut[count++]=cross;
        }
    }
    std::sort(cut.begin(),cut.begin()+count);
    auto distance2=[&](double t){
        double result=0;
        for(int k=0;k<3;++k){
            double p=from[k]+d[k]*t, gap=p-std::clamp(p,low[k],high[k]);
            result+=gap*gap;
        }
        return result;
    };
    for(std::size_t j=0;j+1<count;++j){
        double lo=cut[j],hi=cut[j+1];
        if(distance2(lo)<=r2)return lo;
        if(lo==hi)continue;
        double slope=0,quadratic=0;
        double mid=(lo+hi)*.5;
        for(int k=0;k<3;++k){
            double at_mid=from[k]+mid*d[k];
            double face=std::clamp(at_mid,low[k],high[k]);
            if(at_mid==face)continue;
            slope+=d[k]*(from[k]-face);
            quadratic+=d[k]*d[k];
        }
        double closest=quadratic>0?std::clamp(-slope/quadratic,lo,hi):lo;
        const double nearest=distance2(closest);
        if(nearest>r2)continue;
        if(closest==1.0 && exclude_end && nearest==r2)continue;
        // Ищем первый контакт на участке сближения.
        // Правую границу оставляем внутри допустимого расстояния, включая касание.
        double outside=lo,inside=closest;
        for(int i=0;i<44;++i){
            double t=(outside+inside)*.5;
            if(distance2(t)<=r2)inside=t;
            else outside=t;
        }
        if(!exclude_end||inside<1.0)return inside;
    }
    return -1;
}
}

Sweep_Contact sweep_window(const Animation_Window_Span& window,float dt,
                         std::span<const Probe_Sample> trajectory,float radius,
                         const Translating_Box& target){
    if(!(dt>0)||!std::isfinite(dt)||!std::isfinite(radius)||radius<0||
       !finite(target.min)||!finite(target.max)||!finite(target.translation)||
       trajectory.size()<2||trajectory.size()>64||
       trajectory.front().time!=0.f||trajectory.back().time!=dt||
       !std::isfinite(window.update_begin)||!std::isfinite(window.update_end)||
       window.update_begin<0||window.update_end>dt||window.update_begin>=window.update_end)return {};
    for(std::size_t i=0;i<trajectory.size();++i){
        const auto& s=trajectory[i];
        if(!std::isfinite(s.time)||!finite(s.center)||(i&&s.time<=trajectory[i-1].time))return {};
    }
    auto low=xyz(target.min),high=xyz(target.max),movement=xyz(target.translation);
    for(int k=0;k<3;++k)
        if(low[k]>high[k]||std::fabs(low[k]+movement[k])>std::numeric_limits<float>::max()||
           std::fabs(high[k]+movement[k])>std::numeric_limits<float>::max())return {};

    for(std::size_t j=0;j+1<trajectory.size();++j){
        const auto& a=trajectory[j];const auto& b=trajectory[j+1];
        double begin=std::max(a.time,window.update_begin),end=std::min(b.time,window.update_end);
        if(!(begin<end))continue;
        const auto aa=xyz(a.center),bb=xyz(b.center);
        const double span=double(b.time)-a.time;
        auto relative=[&](double t){
            XYZ out{};
            double alpha=(t-a.time)/span;
            for(int k=0;k<3;++k)out[k]=aa[k]+(bb[k]-aa[k])*alpha-movement[k]*(t/dt);
            return out;
        };
        auto before=relative(begin),after=relative(end);
        double fraction=solve(before,after,low,high,double(radius)*radius,end==window.update_end);
        if(fraction<0)continue;
        double time=begin+(end-begin)*fraction;
        if(time>=window.update_end)continue;
        auto center=relative(time);
        XYZ point{},normal{};
        double n2=0;
        for(int k=0;k<3;++k){
            double surface=std::clamp(center[k],low[k],high[k]);
            normal[k]=center[k]-surface;
            n2+=normal[k]*normal[k];
            point[k]=surface+movement[k]*(time/dt);
        }
        if(n2>0)for(double& n:normal)n/=std::sqrt(n2);
        return {Sweep_Status::Hit,time,{float(point[0]),float(point[1]),float(point[2])},
                {float(normal[0]),float(normal[1]),float(normal[2])},j};
    }
    return {Sweep_Status::Miss};
}
}
