#pragma once
#include <atomic>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
class Dimension_Transition {
public:
    struct Request { std::string name; bool via_portal=false; };
    enum class Result { Completed, Rejected, Destination_Unsaved, Restored, Fatal };
    bool request(std::string_view name,bool via_portal) noexcept {
        if(pending_) return false;
        try {pending_.emplace(Request{std::string(name),via_portal});published_.store(true,std::memory_order_release);return true;}
        catch (...) {return false;}
    }
    // Cross-owner notification only. request/take/clear still require exclusive
    // world ownership; frontend must park the worker before consuming.
    bool pending() const noexcept { return published_.load(std::memory_order_acquire); }
    void clear() noexcept { pending_.reset(); published_.store(false,std::memory_order_release); }
    std::optional<Request> take() noexcept {auto result=std::move(pending_);clear();return result;}
    // Only a failed construction, before destination publication, can be rolled back.
    template<class Perform,class Recover>
    static Result execute(bool& incomplete,Perform&& perform,Recover&& recover) noexcept {
        try {
            const auto result=std::forward<Perform>(perform)();
            if(!incomplete)return result;
        } catch (...) {if(!incomplete)return Result::Rejected;}
        try {if(std::forward<Recover>(recover)()) {incomplete=false;return Result::Restored;}} catch (...) {}
        return Result::Fatal;
    }
private:
    std::optional<Request> pending_;
    std::atomic<bool> published_{false};
};
