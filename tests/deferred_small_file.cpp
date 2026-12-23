#include "world/storage/Atomic_File.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <string>
#include <string_view>
#if defined(__linux__)
#include <sys/stat.h>
#endif
namespace fs=std::filesystem;
static std::string read(const fs::path& p){std::ifstream f(p,std::ios::binary);assert(f);return {std::istreambuf_iterator<char>(f),{}};}
static bool write(const fs::path& p,std::string_view value){return Atomic_File::replace(p,[&](std::ostream& o){o.write(value.data(),std::streamsize(value.size()));});}
int main(){
    const auto root=fs::temp_directory_path()/("oc-small-file-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Clean{fs::path p;~Clean(){std::error_code ec;fs::remove_all(p,ec);}} clean{root};
    const auto work=root/"work";fs::create_directories(work);const auto file=work/"state.bin";
    assert(write(file,"old"));
    const auto old_time=fs::file_time_type::clock::now()-std::chrono::hours(10);
    fs::last_write_time(file,old_time);
#if defined(__linux__)
    struct stat a{},b{};assert(::stat(file.c_str(),&a)==0);
#endif
    int calls=0;
    {
        Atomic_File::Deferred_Work_Staging scope(work);
        // The fast path must be equivalent to canonical containment, not
        // lexical containment alone; never trust a prior directory identity.
        const auto nested=work/"check";fs::create_directories(nested);
        const auto outside=root/"outside";fs::create_directories(outside);
        assert(Atomic_File::deferred_for(nested/"state"));
        assert(!Atomic_File::deferred_for(nested/"state.tmp"));
        assert(!Atomic_File::deferred_for(outside/"state"));
        assert(Atomic_File::deferred_for(nested/".."/"state"));
        assert(Atomic_File::deferred_for(fs::relative(file,fs::current_path())));
        {
            // Game paths are relative to the process working directory.
            const auto previous=fs::current_path();fs::current_path(root);
            assert(Atomic_File::deferred_for("work/check/state"));
            assert(!Atomic_File::deferred_for("outside/state"));
            assert(!Atomic_File::deferred_for("work/check/state.tmp"));
            fs::current_path(previous);
        }
        assert(Atomic_File::deferred_for(work/"not-yet"/"state"));
        std::error_code link_ec;
        fs::create_directory_symlink(outside,work/"out-link",link_ec);
        if(!link_ec){
            assert(!Atomic_File::deferred_for(work/"out-link"/"state"));
            fs::create_directory_symlink(nested,root/"in-link");
            assert(Atomic_File::deferred_for(root/"in-link"/"state"));
            fs::rename(nested,work/"original");
            fs::create_directory_symlink(outside,nested);
            assert(!Atomic_File::deferred_for(nested/"state"));
            fs::remove(nested);
            fs::rename(work/"original",nested);
            assert(Atomic_File::deferred_for(nested/"state"));
        }
        {Atomic_File::Deferred_Work_Staging disabled(work,false);
         assert(!Atomic_File::deferred_for(file));}
        assert(Atomic_File::deferred_for(file));
        assert(Atomic_File::replace(file,[&](std::ostream& o){++calls;o<<"old";}));
        assert(calls==1&&read(file)=="old"&&fs::last_write_time(file)==old_time);
#if defined(__linux__)
        assert(::stat(file.c_str(),&b)==0&&a.st_ino==b.st_ino);
#endif
        assert(Atomic_File::replace(file,[](std::ostream& o){o<<"old";},false)&&fs::last_write_time(file)!=old_time);
        assert(write(file,std::string("a\0b",3))&&read(file)==std::string("a\0b",3));
        assert(write(file,"")&&read(file).empty());
        assert(write(file,std::string(Deferred_Small_File::capacity+17,'q')));
        assert(read(file)==std::string(Deferred_Small_File::capacity+17,'q'));
        assert(Atomic_File::replace(file,[](std::ostream& o){o<<"abcd";assert(o.tellp()==4);o.seekp(1);o<<"XY";}));
        assert(read(file)=="aXYd");
        assert(!Atomic_File::replace(file,[](std::ostream& o){o<<"bad";o.setstate(std::ios::failbit);})&&read(file)=="aXYd");
        assert(!Atomic_File::replace(file,[](std::ostream& o){o<<"bad";throw std::runtime_error("failed writer");})&&read(file)=="aXYd");
        // Exact compare sees externally replaced bytes, no timestamp/hash cache.
        {std::ofstream other(file,std::ios::binary|std::ios::trunc);other<<"abcd";}
        assert(write(file,"aXYd")&&read(file)=="aXYd");
        const auto external=root/"external";assert(write(external,"link"));
        fs::remove(file);std::error_code ec;fs::create_symlink(external,file,ec);
        if(!ec){assert(write(file,"link")&&read(file)=="link"&&!fs::is_symlink(fs::symlink_status(file))&&read(external)=="link");}
#if defined(__linux__)
        // A foreign FIFO must never block the paused capture: replace the
        // entry atomically rather than opening it as a stream.
        fs::remove(file);assert(::mkfifo(file.c_str(),0600)==0);
        assert(write(file,"fifo-replaced")&&read(file)=="fifo-replaced");
        const char* flag=std::getenv("OPTICRAFT_AUTOSAVE_SMALL_FILE_DIRECT_WRITE");
        if(!flag||flag[0]!='0'){
            // Stale temporary leaves are disposable; never follow or truncate
            // their linked destination in the bounded direct-write path.
            auto temporary=file;temporary+=".tmp";
            fs::remove(temporary);
            fs::create_symlink(external,temporary);
            assert(write(file,"new-bytes")&&read(file)=="new-bytes"&&read(external)=="link");
            fs::create_hard_link(external,temporary);
            assert(write(file,"newer-bytes")&&read(file)=="newer-bytes"&&read(external)=="link");
            assert(::mkfifo(temporary.c_str(),0600)==0);
            assert(write(file,"fifo-temp-replaced")&&read(file)=="fifo-temp-replaced");
            fs::create_directory(temporary);
            assert(!write(file,"must fail")&&read(file)=="fifo-temp-replaced");
            fs::remove(temporary);
        }
#endif
        // Full bounded buffer, a mismatch beyond the first read block, and
        // a same-length external overwrite must all compare actual bytes.
        std::string full(Deferred_Small_File::capacity,'r');
        assert(write(file,full));fs::last_write_time(file,old_time);
        assert(write(file,full)&&fs::last_write_time(file)==old_time);
        auto modified=full;modified[4097]='s';
        {std::ofstream other(file,std::ios::binary|std::ios::trunc);other<<modified;}
        assert(write(file,full)&&read(file)==full);
        // Empty files and newly created directories work.
        assert(write(work/"nested"/"zero","")&&fs::is_regular_file(work/"nested"/"zero"));
        const auto memory=work/"memory.txt";assert(write(memory,"old"));
        std::optional<std::vector<char>> captured;int memoryCalls=0;
        assert(Atomic_File::replace(memory,[&](std::ostream& o){++memoryCalls;o.write("n\0w",3);},true,&captured,64));
        assert(captured&&std::string(captured->begin(),captured->end())==std::string("n\0w",3));
        assert(read(memory)=="old"&&memoryCalls==1);
        assert(Atomic_File::replace(memory,[](std::ostream& o){o<<"fallback";},true,&captured,1));
        assert(!captured&&read(memory)=="fallback");
        assert(Atomic_File::replace(memory,[](std::ostream& o){o<<"abcd";o.seekp(1);o<<"XY";},true,&captured,64));
        assert(!captured&&read(memory)=="aXYd");
    }
    std::optional<std::vector<char>> outsideCapture;
    assert(Atomic_File::replace(work/"memory.txt",[](std::ostream& o){o<<"manual";},true,&outsideCapture,64));
    assert(!outsideCapture&&read(work/"memory.txt")=="manual");
    assert(write(file,"manual"));fs::last_write_time(file,old_time);
    assert(write(file,"manual")&&fs::last_write_time(file)!=old_time);
    std::cout<<"exact unchanged inode/time; binary/empty, bound spill, seek/tell, fail/throw, external mutation/symlink, manual path PASS\n";
}
