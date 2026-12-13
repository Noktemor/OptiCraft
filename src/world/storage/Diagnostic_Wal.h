#pragma once
#include "world/storage/World_Transaction.h"

// Optional developer trace: independent from authoritative checkpoints. Never
// replay these records automatically: uninstrumented gameplay can change the
// inventory between recorded edits. One session per checkpoint/toggle.
class Diagnostic_Wal {
public:
    enum class Status { Written, No_Change, Failed, Stopped };
    static constexpr unsigned max_sessions=256;
    bool active() const noexcept { return active_; }
    bool failed() const noexcept { return failed_; }
    void reset() noexcept { wal_.close(); active_=failed_=false; }
    void stop() noexcept { wal_.close(); active_=false; failed_=true; }
    bool begin(const std::filesystem::path& parent, World_Wal::Digest base) noexcept {
        if(active_||failed_) return false;
        try {
            // Each trace is immutable as a session; never reopen or overwrite
            // evidence from a previous game or checkpoint. Bounded directory scan.
            for(unsigned i=1;i<=max_sessions;++i) {
                auto path=parent/("diagnostic-wal-"+std::to_string(i));
                std::error_code ec;
                const auto st=std::filesystem::symlink_status(path,ec);
                if(st.type()==std::filesystem::file_type::not_found && (!ec||ec==std::errc::no_such_file_or_directory)) {
                    if(wal_.create(path,base)){active_=true;return true;}
                    break;
                }
                if(ec)break;
            }
        }catch(...){}
        stop();return false;
    }
    Status record_inventory(std::string_view before,std::string_view after) noexcept {
        if(!active_)return Status::Stopped;
        if(before.empty()||after.empty()){stop();return Status::Failed;}
        if(before==after)return Status::No_Change;
        try {
            using namespace World_Transaction;
            Batch batch{{{Domain::Player_Inventory,"",0,0,0,0},1,std::string(before),std::string(after)}};
            if(append(wal_,batch)==World_Wal::Result::Committed)return Status::Written;
        }catch(...){}
        stop();return Status::Failed;
    }
private:
    World_Wal wal_;
    bool active_=false,failed_=false;
};
