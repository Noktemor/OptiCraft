#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/crafting/Recipe_Knowledge.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs=std::filesystem;
using namespace Recipe_Knowledge;

int main(){
    const auto folder=fs::temp_directory_path()/("oc-recipe-knowledge-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(folder));
    struct Cleanup { fs::path path; ~Cleanup(){std::error_code ec;fs::remove_all(path,ec);} } cleanup{folder};
    const auto path=folder/filename;
    auto put=[&](const std::string& bytes){std::ofstream file(path,std::ios::binary);file<<bytes;assert(file);};
    Ledger ledger;
    assert(ledger.open(path)&&ledger.available()&&!ledger.dirty()&&ledger.count()==0);
    assert(!fs::exists(path));
    assert(ledger.learn("z_sigil")&&ledger.learn("a.planks-1"));
    assert(!ledger.learn("a.planks-1")&&ledger.known("z_sigil")&&ledger.dirty());
    assert(!ledger.learn("a planks")&&!ledger.learn("../x")&&!ledger.learn(std::string(max_key_bytes+1,'x')));
    std::ostringstream snapshot; ledger.write(snapshot);
    const auto prefix=std::string(header)+'\n';
    assert(snapshot.str()==prefix+"a.planks-1\nz_sigil\n");
    ledger.snapshot_written();
    assert(!ledger.dirty()&&ledger.count()==2);
    put(snapshot.str());
    assert(ledger.open(path,[](auto key){return key=="z_sigil"||key=="a.planks-1";}));
    assert(!ledger.dirty()&&ledger.count()==2&&ledger.known("a.planks-1"));
    assert(!ledger.open(path,[](auto key){return key=="z_sigil";}));
    for(const auto& bad : {std::string{},std::string("OPTICRAFT_RECIPE_KNOWLEDGE 2\nx\n"),
                           prefix+"a\na\n",prefix+"a",prefix+"\n",prefix+"a/b\n",
                           prefix+std::string(max_key_bytes+1,'x')+'\n',
                           std::string(max_file_bytes+1,'x')}){
        put(bad);
        assert(!ledger.open(path)&&!ledger.available()&&ledger.count()==0&&!ledger.dirty());
        assert(!ledger.known("a")&&!ledger.learn("a"));
        std::ostringstream guarded; ledger.write(guarded);
        assert(!guarded&&guarded.str().empty());
        std::ifstream file(path,std::ios::binary);
        assert(std::string((std::istreambuf_iterator<char>(file)),{})==bad);
    }
    put(std::string(header)+"\r\na\r\n");
    assert(ledger.open(path)&&ledger.known("a"));
    ledger.reset();
    for(std::size_t i=0;i<max_entries;i++)assert(ledger.learn("recipe_"+std::to_string(i)));
    assert(!ledger.learn("overflow")&&ledger.count()==max_entries);
    std::ostringstream full; ledger.write(full);
    put(full.str());
    assert(ledger.open(path)&&ledger.count()==max_entries);
    put(full.str()+"overflow\n");
    assert(!ledger.open(path));
    assert(!ledger.open(folder));
    assert(ledger.open(folder/"other-world"/filename)&&!ledger.known("recipe_1")&&!ledger.dirty());
}
