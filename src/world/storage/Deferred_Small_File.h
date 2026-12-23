#pragma once
#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <vector>
#include <streambuf>
#include <system_error>
#if defined(__linux__)
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

// Only used inside an already parked, private deferred checkpoint scope.
// Serialize once; if the result fits the bounded buffer and is byte-identical
// to the existing regular file, avoid opening/replacing a temp file entirely.
// Larger/seeked output spills once to the original atomic temp path.
namespace Deferred_Small_File {
namespace fs=std::filesystem;
inline constexpr size_t capacity=64*1024;
class Buffer final : public std::streambuf {
    const fs::path& target_;
    fs::path temp_;
    std::array<char,capacity> bytes_;
    std::ofstream spill_;
    bool spilled_=false,parentKnown_=false;
    size_t prefix_=0;
    size_t used() const noexcept {return size_t(pptr()-pbase());}
    bool spill(){
        if(spilled_)return bool(spill_);
        prefix_=used();
        std::error_code ec;
        if(!parentKnown_&&target_.has_parent_path())fs::create_directories(target_.parent_path(),ec);
        if(ec)return false;
        spill_.open(temp_,std::ios::binary|std::ios::trunc);
        if(!spill_)return false;
        if(prefix_&&!spill_.write(bytes_.data(),std::streamsize(prefix_)))return false;
        spilled_=true;setp(nullptr,nullptr);
        return true;
    }
#if defined(__linux__)
    bool same_target_fd(){
        // Compare the opened regular file itself. O_NOFOLLOW rejects a leaf
        // symlink and O_NONBLOCK prevents a foreign FIFO from blocking the
        // parked capture. Still compare every byte and require end of file.
        int fd;
        do{fd=::open(target_.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);}
        while(fd<0&&errno==EINTR);
        if(fd<0)return false;
        struct Close{int fd;~Close(){::close(fd);}} close{fd};
        struct stat st{};
        int status;
        do{status=::fstat(fd,&st);}while(status<0&&errno==EINTR);
        if(status!=0||!S_ISREG(st.st_mode)||st.st_size<0)return false;
        parentKnown_=true;
        if(uintmax_t(st.st_size)!=used())return false;
        std::array<char,4096> read;
        size_t offset=0;
        while(offset<used()){
            const size_t n=std::min(read.size(),used()-offset);
            ssize_t got;
            do{got=::read(fd,read.data(),n);}while(got<0&&errno==EINTR);
            if(got<=0||std::memcmp(read.data(),bytes_.data()+offset,size_t(got))!=0)return false;
            offset+=size_t(got);
        }
        char tail;ssize_t n;
        do{n=::read(fd,&tail,1);}while(n<0&&errno==EINTR);
        return n==0;
    }
    bool write_bounded_fd(){
        const auto size=used();
        std::error_code ec;
        if(!parentKnown_&&target_.has_parent_path())fs::create_directories(target_.parent_path(),ec);
        if(ec)return false;
        // The temporary leaf is disposable and writes are serialized by the
        // parked checkpoint owner. Create exclusively rather than truncating
        // a leftover symlink, hardlink or special file.
        const auto open_temp=[&]{
            int fd;
            do{fd=::open(temp_.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK,0666);}
            while(fd<0&&errno==EINTR);
            return fd;
        };
        int fd=open_temp();
        if(fd<0&&errno==EEXIST){
            int rc;do{rc=::unlink(temp_.c_str());}while(rc<0&&errno==EINTR);
            if(rc<0&&errno!=ENOENT)return false;
            fd=open_temp();
        }
        if(fd<0)return false;
        size_t offset=0;
        bool ok=true;
        while(offset<size){
            ssize_t n;do{n=::write(fd,bytes_.data()+offset,size-offset);}while(n<0&&errno==EINTR);
            if(n<=0){ok=false;break;}
            offset+=size_t(n);
        }
        // On Linux a failed close must not be retried: the descriptor may
        // already have been released. Never publish partial output.
        if(::close(fd)!=0)ok=false;
        if(!ok)return false;
        fs::rename(temp_,target_,ec);
        return !ec; // checkpoint publication supplies durable sync
    }
#endif
    bool same_target(){
#if defined(__linux__)
        static const bool fdCompare=[]{
            const char* v=std::getenv("OPTICRAFT_AUTOSAVE_FD_COMPARE");return !v||v[0]!='0';
        }();
        if(fdCompare)return same_target_fd();
#endif
        std::error_code ec;
        if(!fs::is_regular_file(fs::symlink_status(target_,ec))||ec)return false;
        if(fs::file_size(target_,ec)!=used()||ec)return false;
        std::ifstream in(target_,std::ios::binary);
        if(!in)return false;
        std::array<char,4096> read;
        for(size_t offset=0;offset<used();){
            const auto n=std::min(read.size(),used()-offset);
            if(!in.read(read.data(),std::streamsize(n))||std::memcmp(read.data(),bytes_.data()+offset,n)!=0)return false;
            offset+=n;
        }
        return in.peek()==traits_type::eof()&&in.eof()&&!in.bad();
    }
protected:
    std::streamsize xsputn(const char* data,std::streamsize n) override {
        if(n<=0)return 0;
        if(!spilled_&&n<=epptr()-pptr()){
            std::memcpy(pptr(),data,size_t(n));pbump(int(n));return n;
        }
        return spill()?spill_.rdbuf()->sputn(data,n):0;
    }
    int_type overflow(int_type ch) override {
        if(traits_type::eq_int_type(ch,traits_type::eof()))return traits_type::not_eof(ch);
        return spill()?spill_.rdbuf()->sputc(traits_type::to_char_type(ch)):traits_type::eof();
    }
    int sync() override {return spilled_?spill_.rdbuf()->pubsync():0;}
    pos_type seekoff(off_type off,std::ios_base::seekdir dir,std::ios_base::openmode mode) override {
        if(!spilled_&&dir==std::ios_base::cur&&off==0&&(mode&std::ios_base::out))return pos_type(used());
        return spill()?spill_.rdbuf()->pubseekoff(off,dir,mode):pos_type(off_type(-1));
    }
    pos_type seekpos(pos_type pos,std::ios_base::openmode mode) override {
        return spill()?spill_.rdbuf()->pubseekpos(pos,mode):pos_type(off_type(-1));
    }
public:
    explicit Buffer(const fs::path& target):target_(target),temp_(target){
        temp_+=".tmp";setp(bytes_.data(),bytes_.data()+bytes_.size());
    }
    // Only the explicit background snapshot caller may consume this
    // value instead of writing the working leaf. No spill or second writer.
    bool capture_if_bounded(std::optional<std::vector<char>>& result,size_t limit)noexcept{
        if(spilled_||used()>limit)return false;
        try{result.emplace(bytes_.data(),bytes_.data()+used());return true;}
        catch(...){result.reset();return false;}
    }
    // Result details used only for trace; equality is literal, not hash/time.
    bool finish(bool& unchanged,bool& had_spill,size_t& measured_bytes){
        had_spill=spilled_;
        measured_bytes=spilled_?prefix_:used();
        if(!spilled_&&same_target()){unchanged=true;return true;}
#if defined(__linux__)
        static const bool directWrite=[]{
            const char* v=std::getenv("OPTICRAFT_AUTOSAVE_SMALL_FILE_DIRECT_WRITE");return !v||v[0]!='0';
        }();
        if(!spilled_&&directWrite)return write_bounded_fd();
#endif
        if(!spill())return false;
        spill_.flush();spill_.close();
        if(!spill_)return false;
        std::error_code ec;
        fs::rename(temp_,target_,ec);
        return !ec; // staged snapshot remains responsible for actual durability
    }
};
}
