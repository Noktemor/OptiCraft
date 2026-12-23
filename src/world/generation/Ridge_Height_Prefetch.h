#pragma once
#include "world/generation/Ridge_Height_Ticket.h"
#include <algorithm>
#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>

namespace Worldgen_Ridge {
// Optional, bounded and epoch-owned. GPU candidates are never returned by
// copyRow until an ordinary CPU worker has compared EVERY integer height.
// No consumer waits for GPU or for a cache lock: a miss uses original CPU.
class Height_Prefetch {
public:
    static constexpr size_t pendingCap=4,candidateCap=2,verifiedCap=4;
    struct Stats {uint64_t offered=0,received=0,verified=0,rejected=0,rows=0,proofReused=0,proofRecomputed=0,canceled=0;};
    using Region=std::pair<int,int>;
    static constexpr size_t forecastCap=12;
    Height_Prefetch(uint64_t epoch,Seeds seeds,int low,int high,int margin=256)
        :epoch_(epoch),seeds_(seeds),low_(low),high_(high),margin_(margin==32?32:256){}
    int margin() const noexcept{return margin_;}
    int side() const noexcept{return (256+2*margin_)/4+1;}
    Height_Prefetch(const Height_Prefetch&)=delete;
    void attach()noexcept{attached_.store(true,std::memory_order_release);}
    void detach(){
        attached_.store(false,std::memory_order_release);
        std::lock_guard lock(mutex_);
        pendingCount_=0;active_.reset();candidates_.clear();validating_.reset();forecastCount_=0;forecastManaged_=false;
        // Verified data remains valid for this exact generator epoch.
    }
    bool attached()const noexcept{return attached_.load(std::memory_order_acquire);}
    bool offerRegion(int rx,int rz){
        if(!attached())return false;
        const int64_t ox=int64_t(rx)*256-margin_,oz=int64_t(rz)*256-margin_;
        if(ox < -100000000||oz < -100000000||ox+256+2*margin_>100000000||oz+256+2*margin_>100000000)return false;
        std::unique_lock lock(mutex_,std::try_to_lock);if(!lock||!attached()||pendingCount_>=pendingCap)return false;
        const auto same=[&](const Height_Ticket& t){return t.x==ox&&t.z==oz;};
        if((active_&&same(*active_))||(validating_&&same(*validating_))||
            std::any_of(pending_.begin(),pending_.begin()+pendingCount_,same)||
            std::any_of(candidates_.begin(),candidates_.end(),[&](const auto& r){return same(r.request);})||
            std::any_of(verified_.begin(),verified_.end(),[&](const auto& r){return same(r->request);}))return false;
        Height_Ticket t{epoch_,++nextRequest_,seeds_,int32_t(ox),int32_t(oz),4,side(),side(),low_,high_};
        if(!t.valid()||!wantedLocked(t))return false;
        pending_[pendingCount_++]=t;
        offered_.fetch_add(1,std::memory_order_relaxed);return true;
    }
    // Atomic latest-course replacement. The active GPU and CPU-validation
    // identities survive until their completion boundary, even when obsolete.
    bool replaceForecast(std::span<const Region> regions){
        if(!attached()||regions.size()>forecastCap)return false;
        std::unique_lock lock(mutex_,std::try_to_lock);if(!lock||!attached())return false;
        std::array<Region,forecastCap> desired{};size_t count=0;
        for(const auto& r:regions){
            const int64_t ox=int64_t(r.first)*256-margin_,oz=int64_t(r.second)*256-margin_;
            if(ox < -100000000||oz < -100000000||ox+256+2*margin_>100000000||oz+256+2*margin_>100000000)continue;
            if(std::find(desired.begin(),desired.begin()+count,r)==desired.begin()+count)desired[count++]=r;
        }
        std::array<Height_Ticket,pendingCap> next{};size_t nextCount=0;
        uint64_t offered=0,retained=0;
        for(size_t i=0;i<count&&nextCount<pendingCap;++i){
            const int ox=desired[i].first*256-margin_,oz=desired[i].second*256-margin_;
            const auto same=[&](const Height_Ticket& t){return t.x==ox&&t.z==oz;};
            if((active_&&same(*active_))||(validating_&&same(*validating_))||
                std::any_of(candidates_.begin(),candidates_.end(),[&](const auto& r){return same(r.request);})||
                std::any_of(verified_.begin(),verified_.end(),[&](const auto& r){return same(r->request);}))continue;
            const auto existing=std::find_if(pending_.begin(),pending_.begin()+pendingCount_,same);
            if(existing!=pending_.begin()+pendingCount_){next[nextCount++]=*existing;++retained;continue;}
            Height_Ticket t{epoch_,++nextRequest_,seeds_,ox,oz,4,side(),side(),low_,high_};
            if(!t.valid())continue;next[nextCount++]=t;++offered;
        }
        const auto dropped=pendingCount_-retained;
        pending_=next;pendingCount_=nextCount;forecast_=desired;forecastCount_=count;forecastManaged_=true;
        const auto prior=candidates_.size();
        std::array<Height_Result,candidateCap> retired{};size_t retiredCount=0;
        for(auto it=candidates_.begin();it!=candidates_.end();){
            if(wantedLocked(it->request)){++it;continue;}
            retired[retiredCount++]=std::move(*it);it=candidates_.erase(it);
        }
        offered_.fetch_add(offered,std::memory_order_relaxed);
        canceled_.fetch_add(dropped+prior-candidates_.size(),std::memory_order_relaxed);
        lock.unlock(); // free obsolete vector storage outside the owner lock
        return true;
    }
    std::optional<Height_Ticket> takeGpu(){
        std::unique_lock lock(mutex_,std::try_to_lock);
        if(!lock||!attached()||active_||!pendingCount_)return {};
        active_=pending_[0];std::move(pending_.begin()+1,pending_.begin()+pendingCount_,pending_.begin());--pendingCount_;return active_;
    }
    // False is lock pressure: caller keeps its result and retries next frame.
    // True consumes (or drops) the result; stale id must not cancel a new job.
    bool submitGpu(Height_Result& result){
        std::unique_lock lock(mutex_,std::try_to_lock);if(!lock)return false;
        if(!attached()||!active_||result.request!=*active_){
            rejected_.fetch_add(1,std::memory_order_relaxed);return true;
        }
        const bool correct=result.heights.size()==size_t(active_->width)*active_->height;
        const bool wanted=wantedLocked(*active_);active_.reset();
        if(!wanted){canceled_.fetch_add(1,std::memory_order_relaxed);return true;}
        if(!correct){rejected_.fetch_add(1,std::memory_order_relaxed);return true;}
        try{
            if(candidates_.size()>=candidateCap)candidates_.pop_front();
            candidates_.push_back(std::move(result));
            received_.fetch_add(1,std::memory_order_relaxed);
        }catch(...){rejected_.fetch_add(1,std::memory_order_relaxed);}
        return true;
    }
    std::optional<Height_Result> takeVerify(){
        std::unique_lock lock(mutex_,std::try_to_lock);
        if(!lock||!attached()||validating_||candidates_.empty())return {};
        auto r=std::move(candidates_.front());candidates_.pop_front();validating_=r.request;
        return r;
    }
    // A bounded immutable proof snapshot. Only fully verified results enter
    // this list. The verifier keeps the lease across concurrent cache eviction.
    std::array<std::shared_ptr<const Height_Result>,verifiedCap> proofSnapshot()const{
        std::array<std::shared_ptr<const Height_Result>,verifiedCap> out{};
        std::unique_lock lock(mutex_,std::try_to_lock);
        if(lock)std::copy(verified_.begin(),verified_.end(),out.begin());
        return out;
    }
    // Called by the background CPU validator only, not by simulation owner.
    void finishVerify(Height_Result result,bool exact,size_t reused=0,size_t recomputed=0){
        const auto ticket=result.request;
        std::shared_ptr<const Height_Result> published;
        if(exact&&ticket.valid()&&result.heights.size()==size_t(ticket.width)*ticket.height)
            try{published=std::make_shared<Height_Result>(std::move(result));}catch(...){}
        std::lock_guard lock(mutex_);
        if(!validating_||*validating_!=ticket)return;
        validating_.reset();
        if(!wantedLocked(ticket)){canceled_.fetch_add(1,std::memory_order_relaxed);return;}
        if(!published||!attached()){rejected_.fetch_add(1,std::memory_order_relaxed);return;}
        try{
            if(verified_.size()>=verifiedCap)verified_.pop_front();
            verified_.push_back(std::move(published));
            verifiedCount_.fetch_add(1,std::memory_order_relaxed);
            proofReused_.fetch_add(reused,std::memory_order_relaxed);proofRecomputed_.fetch_add(recomputed,std::memory_order_relaxed);
        }catch(...){rejected_.fetch_add(1,std::memory_order_relaxed);}
    }
    bool copyRow(int x,int z,int step,std::span<double> out)const{return copyRowTyped(x,z,step,out);}
    bool copyRowInt(int x,int z,int step,std::span<int32_t> out)const{return copyRowTyped(x,z,step,out);}
    // One immutable verified lease covers every row of the requested
    // rectangle; nothing is copied when the complete rectangle is absent.
    bool copyRect(int x,int z,int step,int width,int height,std::span<int32_t> out)const{
        if(step!=4||width<=0||height<=0||width>193||height>193||
           out.size()!=size_t(width)*height)return false;
        std::shared_ptr<const Height_Result> hit;size_t start=0,stride=0;
        {
            std::unique_lock lock(mutex_,std::try_to_lock);if(!lock)return false;
            for(auto it=verified_.rbegin();it!=verified_.rend();++it){
                const auto& t=(*it)->request;
                const int64_t dx=int64_t(x)-t.x,dz=int64_t(z)-t.z;
                if(dx<0||dz<0||dx%4||dz%4||dx/4+width>t.width||dz/4+height>t.height)continue;
                hit=*it;stride=t.width;start=size_t(dz/4)*stride+size_t(dx/4);break;
            }
        }
        if(!hit)return false;
        for(int row=0;row<height;++row)
            std::copy_n(hit->heights.data()+start+size_t(row)*stride,width,out.data()+size_t(row)*width);
        rows_.fetch_add(uint64_t(height),std::memory_order_relaxed);return true;
    }
private:
    template<class Word> bool copyRowTyped(int x,int z,int step,std::span<Word> out)const{
        if(step!=4||out.empty()||out.size()>193)return false;
        std::shared_ptr<const Height_Result> hit;size_t start=0;
        {
            std::unique_lock lock(mutex_,std::try_to_lock);if(!lock)return false;
            for(auto it=verified_.rbegin();it!=verified_.rend();++it){
                const auto& t=(*it)->request;
                const int64_t dx=int64_t(x)-t.x,dz=int64_t(z)-t.z;
                if(dx<0||dz<0||dx%4||dz%4||dx/4+int64_t(out.size())>t.width||dz/4>=t.height)continue;
                hit=*it;start=size_t(dz/4)*t.width+size_t(dx/4);break;
            }
        }
        if(!hit)return false;
        std::copy_n(hit->heights.data()+start,out.size(),out.data());
        rows_.fetch_add(1,std::memory_order_relaxed);return true;
    }
public:
    Stats stats()const noexcept{return {offered_.load(),received_.load(),verifiedCount_.load(),rejected_.load(),rows_.load(),proofReused_.load(),proofRecomputed_.load(),canceled_.load()};}
private:
    bool wantedLocked(const Height_Ticket& t)const noexcept{
        if(!forecastManaged_)return true;
        const Region r{(t.x+margin_)/256,(t.z+margin_)/256};
        return std::find(forecast_.begin(),forecast_.begin()+forecastCount_,r)!=forecast_.begin()+forecastCount_;
    }
    std::array<Region,forecastCap> forecast_{};size_t forecastCount_=0;bool forecastManaged_=false;
    const uint64_t epoch_;const Seeds seeds_;const int low_,high_,margin_;
    std::atomic<bool> attached_{false};
    mutable std::mutex mutex_;
    uint64_t nextRequest_=0;
    std::array<Height_Ticket,pendingCap> pending_{};size_t pendingCount_=0;
    std::optional<Height_Ticket> active_,validating_;
    std::deque<Height_Result> candidates_;
    std::deque<std::shared_ptr<const Height_Result>> verified_;
    std::atomic<uint64_t> offered_{},received_{},verifiedCount_{},rejected_{},proofReused_{},proofRecomputed_{},canceled_{};
    mutable std::atomic<uint64_t> rows_{};
};
}
