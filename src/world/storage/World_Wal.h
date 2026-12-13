#pragma once
#include "world/storage/Checkpoint_Integrity.h"
#include "world/storage/Atomic_File.h"
#include <limits>
#include <string_view>
#include <utility>

// First-stage redo WAL. Payloads are opaque, complete logical transactions;
// the caller must encode ALL participants and replay into an isolated world.
// Used by optional diagnostic tracing, not authoritative gameplay recovery. Exclusive world ownership
// must cover the entire lifetime of this object (one writer, no live readers).
// A durable immutable record precedes the atomic publication of the head.
// No replay is exposed until the entire published prefix is verified.
class World_Wal {
public:
    using Digest = Checkpoint_Integrity::Digest;
    using Path = std::filesystem::path;
    static constexpr uint64_t max_payload = 16ull * 1024 * 1024;
    static constexpr uint64_t max_bytes = 64ull * 1024 * 1024;
    static constexpr uint64_t max_batches = 4096;
    enum class Result { Committed, Rejected, Uncertain };
private:
    struct Head {
        Digest base{};
        uint64_t count=0, bytes=0, chain=0;
        bool operator==(const Head&) const = default;
    };
    static constexpr uint64_t head_magic=0x3144484c4157434full; // OCWALHD1
    static constexpr uint64_t record_magic=0x3143524c4157434full; // OCWALRC1
    Path dir_;
    Head head_{};
    bool ready_=false;
    static void put(std::ostream& out,uint64_t n) {
        char b[8]; for(unsigned i=0;i<8;++i) b[i]=static_cast<char>(n>>(i*8));
        out.write(b,8);
    }
    static bool get(std::istream& in,uint64_t& n) {
        unsigned char b[8]; if(!in.read(reinterpret_cast<char*>(b),8)) return false;
        n=0; for(unsigned i=0;i<8;++i) n|=static_cast<uint64_t>(b[i])<<(i*8);
        return true;
    }
    static uint64_t initial(const Digest& base) noexcept {
        Checkpoint_Integrity::Hash h; h.number(head_magic); h.number(base.tree); h.number(base.metadata); return h.value();
    }
    static uint64_t checksum(const Head& h) noexcept {
        Checkpoint_Integrity::Hash hash; for(auto n:{head_magic,h.base.tree,h.base.metadata,h.count,h.bytes,h.chain}) hash.number(n);
        return hash.value();
    }
    static uint64_t record_hash(uint64_t seq,uint64_t prev,std::string_view payload) noexcept {
        Checkpoint_Integrity::Hash h; h.number(record_magic); h.number(seq); h.number(prev); h.number(payload.size()); h.bytes(payload.data(),payload.size()); return h.value();
    }
    static bool regular_size(const Path& p,uint64_t size) {
        std::error_code ec;
        return std::filesystem::is_regular_file(std::filesystem::symlink_status(p,ec)) && !ec && std::filesystem::file_size(p,ec)==size && !ec;
    }
    static bool eof(std::istream& in) { return in.peek()==std::char_traits<char>::eof() && in.eof() && !in.bad(); }
    static bool safe_target(const Path& p) {
        // Only replace ordinary files, never follow a stale .tmp symlink.
        std::error_code ec; const auto st=std::filesystem::symlink_status(p,ec);
        if(st.type()==std::filesystem::file_type::not_found && (!ec || ec==std::errc::no_such_file_or_directory)) return true;
        return !ec && std::filesystem::is_regular_file(st) && std::filesystem::hard_link_count(p,ec)==1 && !ec;
    }
    template<class F> static bool replace(const Path& p,F&& f) {
        auto tmp=p; tmp+=".tmp";
        return safe_target(p) && safe_target(tmp) && Atomic_File::replace(p,std::forward<F>(f));
    }
    static bool write_head(const Path& p,const Head& h) {
        return replace(p,[&](auto& out){for(auto n:{head_magic,h.base.tree,h.base.metadata,h.count,h.bytes,h.chain,checksum(h)}) put(out,n);});
    }
    static std::optional<Head> read_head(const Path& p) {
        if(!regular_size(p,56)) return {};
        std::ifstream in(p,std::ios::binary); Head h; uint64_t magic,check;
        if(!get(in,magic)||magic!=head_magic||!get(in,h.base.tree)||!get(in,h.base.metadata)||!get(in,h.count)||!get(in,h.bytes)||!get(in,h.chain)||!get(in,check)||!eof(in)) return {};
        if(check!=checksum(h)||h.count>max_batches||h.bytes>max_bytes||h.bytes<h.count||(!h.count&&(h.bytes||h.chain!=initial(h.base)))) return {};
        return h;
    }
    static Path record_path(const Path& dir,uint64_t seq) { return dir/("txn-"+std::to_string(seq)+".bin"); }
    static bool scan(const Path& dir,const Head& h,std::vector<std::string>* output) {
        uint64_t prev=initial(h.base), total=0;
        if(output) output->reserve(static_cast<size_t>(h.count));
        for(uint64_t seq=1;seq<=h.count;++seq) {
            const auto path=record_path(dir,seq);
            std::error_code ec;
            if(!std::filesystem::is_regular_file(std::filesystem::symlink_status(path,ec))||ec) return false;
            const auto size=std::filesystem::file_size(path,ec);
            if(ec||size<=40||size>max_payload+40||size-40>h.bytes-total) return false;
            std::ifstream in(path,std::ios::binary); uint64_t magic,s,p,n,check;
            if(!get(in,magic)||magic!=record_magic||!get(in,s)||s!=seq||!get(in,p)||p!=prev||!get(in,n)||n!=size-40) return false;
            std::string payload(static_cast<size_t>(n),'\0');
            if(!in.read(payload.data(),static_cast<std::streamsize>(n))||!get(in,check)||!eof(in)||check!=record_hash(seq,prev,payload)) return false;
            prev=check; total+=n;
            if(output) output->push_back(std::move(payload));
        }
        return total==h.bytes&&prev==h.chain;
    }
public:
    World_Wal()=default;
    World_Wal(const World_Wal&)=delete;
    World_Wal& operator=(const World_Wal&)=delete;
    // Explicit creation only; never silently reset a missing/corrupt head.
    // Parent directory must already exist and be durable.
    bool create(const Path& dir,const Digest& base) noexcept {
        if(ready_) return false;
        try {
            std::error_code ec;
            if(!std::filesystem::is_directory(std::filesystem::symlink_status(dir.parent_path(),ec))||ec) return false;
            if(!std::filesystem::create_directory(dir,ec)||ec||!Durable_File::sync_parent(dir)) return false;
            Head h{base,0,0,initial(base)};
            if(!write_head(dir/"head",h)) return false;
            dir_=dir; head_=h; ready_=true; return true;
        } catch(...) { return false; }
    }
    bool open(const Path& dir,const Digest& base) noexcept {
        if(ready_) return false;
        try {
            std::error_code ec;
            if(!std::filesystem::is_directory(std::filesystem::symlink_status(dir,ec))||ec) return false;
            const auto h=read_head(dir/"head");
            if(!h||h->base!=base||!scan(dir,*h,nullptr)) return false;
            // After an uncertain commit, make the visible publication durable
            // before allowing the next append. Record was synced before head.
            if(!Durable_File::sync(dir/"head")||!Durable_File::sync_parent(dir/"head")||!Durable_File::sync_parent(dir)) return false;
            dir_=dir; head_=*h; ready_=true; return true;
        } catch(...) { return false; }
    }
    void close() noexcept { ready_=false; }
    uint64_t count() const noexcept { return ready_?head_.count:0; }
    Result append(std::string_view payload) noexcept {
        if(!ready_||payload.empty()||payload.size()>max_payload||head_.count>=max_batches||payload.size()>max_bytes-head_.bytes) return Result::Rejected;
        try {
            // A missing or corrupted publication must not be silently repaired
            // from in-memory state. Reopen/recovery is explicit.
            if(read_head(dir_/"head")!=std::optional{head_}) { ready_=false; return Result::Uncertain; }
            const uint64_t seq=head_.count+1, prev=head_.chain, hash=record_hash(seq,prev,payload);
            const auto path=record_path(dir_,seq);
            // An orphan at seq is safe to replace: only the published prefix
            // belongs to the log. Any I/O error requires reopen before retry.
            ready_=false;
            if(!replace(path,[&](auto& out){for(auto n:{record_magic,seq,prev,static_cast<uint64_t>(payload.size())}) put(out,n);out.write(payload.data(),static_cast<std::streamsize>(payload.size()));put(out,hash);})) return Result::Uncertain;
            Head next{head_.base,seq,head_.bytes+payload.size(),hash};
            if(!write_head(dir_/"head",next)) return Result::Uncertain;
            head_=next; ready_=true; return Result::Committed;
        } catch(...) { ready_=false; return Result::Uncertain; }
    }
    std::optional<std::vector<std::string>> read_all() const noexcept {
        if(!ready_) return {};
        try {
            const auto h=read_head(dir_/"head");
            if(h!=std::optional{head_}) return {};
            std::vector<std::string> result;
            if(!scan(dir_,*h,&result)) return {};
            return result;
        } catch(...) { return {}; }
    }
};
