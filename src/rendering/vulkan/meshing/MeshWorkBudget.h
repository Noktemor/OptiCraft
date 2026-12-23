#pragma once
#include <algorithm>
#include <cstdint>
#include <cmath>

namespace OptiCraft::Vulkan {
// Adjust only from completed GPU Count/Emit and full-frame timestamps.
// No CPU wait or FPS guess. A frame pressure cap limits new work, not retirement.
class MeshWorkBudget {
public:
    void reset(uint32_t initial,uint32_t maximum) noexcept {
        maximum_=std::max(1u,maximum);budget_=std::clamp(initial,1u,maximum_);lastMs_=0;fast_=0;framePressure_=slowFrames_=fastFrames_=0;
        transferPressure_=fastTransfers_=0;countCost_=emitCost_=0;
    }
    void sample(double ms,uint32_t work,bool allowGrowth=true) noexcept {
        if(!std::isfinite(ms)||ms<=0.0||!work)return;
        lastMs_=ms;
        // Track Count and Emit separately. A slow observation raises the
        // estimate immediately; a cheap one lowers it gradually. Units are
        // GPU milliseconds per indivisible mesh-work unit.
        auto& estimated=allowGrowth?countCost_:emitCost_;
        const double cost=ms/double(work);
        estimated=estimated<=0.0||cost>estimated?cost:estimated*.8+cost*.2;
        // A single expensive chunk is indivisible, but never grow the batch on a slow sample.
        if(ms>3.5){
            const auto next=uint32_t(std::clamp(double(work)*2.5/ms,1.0,double(maximum_)));
            budget_=std::max(1u,std::min(budget_-1u,next));fast_=0;
        }else if(!allowGrowth || framePressure_){
            // Cheap cached Emit must not inflate the budget of the next Count.
            return;
        }else if(ms<1.5 && work>=budget_*3u/4u){
            if(++fast_>=3){budget_=std::min(maximum_,budget_+std::max(1u,budget_/4u));fast_=0;}
        }else fast_=0;
    }
    void observeFrame(double ms) noexcept {
        if(!std::isfinite(ms)||ms<=0)return;
        if(ms>20.0){
            fastFrames_=0;
            if(++slowFrames_>=2){framePressure_=std::min(2u,framePressure_+1);slowFrames_=0;}
        }else if(ms<13.0){
            slowFrames_=0;
            if(++fastFrames_>=8){if(framePressure_)--framePressure_;fastFrames_=0;}
        }else slowFrames_=fastFrames_=0;
    }
    uint32_t budget() const noexcept {return std::max(1u,budget_>>framePressure_);}
    // The distant overview can be displayed independently of exact meshes.
    // A bounded refinement burst uses the observed device cost rather than
    // the unrelated software/display frame time. Never exceed the same
    // configured allocation/work ceiling; an expensive observation lowers
    // the next burst immediately. Ordinary scheduling is unchanged.
    uint32_t refinementBudget()const noexcept{
        const double cost=std::max(countCost_,emitCost_);
        const uint32_t predicted=cost>0.0?uint32_t(std::clamp(6.0/cost,1.0,double(maximum_))):
            std::min(24u,maximum_);
        return std::max(budget(),predicted);
    }
    double refinementCost()const noexcept{return std::max(countCost_,emitCost_);}

    // Transfer recording has CPU costs (boundary comparisons, staging copies,
    // and slot updates) even on a cheap GPU frame. Slow full batches shrink
    // the next batch immediately; empty frames cannot raise the allowance.
    void observeTransferCpu(double ms,uint32_t uploads) noexcept {
        if(!uploads || !std::isfinite(ms) || ms<0)return;
        if(ms>1.5 && uploads>1){
            transferPressure_=std::min(3u,transferPressure_+1);
            fastTransfers_=0;
        } else if(ms<0.65){
            if(++fastTransfers_>=6){
                if(transferPressure_)--transferPressure_;
                fastTransfers_=0;
            }
        } else fastTransfers_=0;
    }
    uint32_t transferLimit(uint32_t cap) const noexcept {
        return cap?std::max(1u,cap>>std::max(framePressure_,transferPressure_)):0u;
    }
    double lastMs() const noexcept {return lastMs_;}
private:
    uint32_t budget_=16,maximum_=32,fast_=0;
    double lastMs_=0,countCost_=0,emitCost_=0;
    unsigned framePressure_=0,slowFrames_=0,fastFrames_=0;
    unsigned transferPressure_=0,fastTransfers_=0;
};
} // namespace OptiCraft::Vulkan
