"""Exercise the real bounded proof-cache publication section, not the storage oracle."""
from pathlib import Path
import os, subprocess, tempfile
root=Path(__file__).resolve().parents[1]
source=(root/'src/world/chunks/Chunk_Manager.cpp').read_text()
a=source.index('    try{\n        // Proof is cache evidence')
end=source.index('}catch(const std::bad_alloc&){return false;}',a)+len('}catch(const std::bad_alloc&){return false;}')
body=source[a:end]
cpp=r'''
#include <array>
#include <cassert>
#include <cstdint>
#include <set>
#include <utility>
#include <iostream>
#include <new>
struct Set {
    std::set<std::pair<int,int>> data;
    bool empty()const{return data.empty();}
    size_t size()const{return data.size();}
    void clear(){data.clear();}
    void erase(int x,int,int z){data.erase({x,z});}
    void insert(int x,int,int z){data.insert({x,z});}
    bool contains(int x,int,int z)const{return data.contains({x,z});}
};
struct Manager {
    uint64_t m_chunk_lookup_identity=1,m_generation_id=1;
    Set m_surface_verified_columns;
    bool publish(int x,int z){
        if(m_surface_verified_columns.contains(x,0,z))return true;
''' + body + r'''
    }
};
int main(){
    Manager m;
    for(int x=0;x<10000;++x){assert(m.publish(x,0));assert(m.m_surface_verified_columns.size()<=8192);}
    assert(m.m_surface_verified_columns.size()==8192);
    for(int x=0;x<1808;++x)assert(!m.m_surface_verified_columns.contains(x,0,0));
    for(int x=1808;x<10000;++x)assert(m.m_surface_verified_columns.contains(x,0,0));
    for(int x=1808;x<2308;++x)m.m_surface_verified_columns.erase(x,0,0);
    for(int x=10000;x<10500;++x)assert(m.publish(x,0));
    assert(m.m_surface_verified_columns.size()==8192&&m.m_surface_verified_columns.contains(10499,0,0));
    // Generation change revokes old world evidence.
    m.m_surface_verified_columns.clear();++m.m_generation_id;
    assert(m.publish(-3,8)&&m.m_surface_verified_columns.size()==1);
    std::cout<<"10500 proof publications, cap8192, single-entry eviction, explicit revocation and generation reset PASS\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    p=Path(d)/'proof.cpp';e=Path(d)/'proof';p.write_text(cpp)
    subprocess.run([os.getenv('CXX','g++'),'-std=c++20','-O2','-UNDEBUG',str(p),'-o',str(e)],check=True)
    subprocess.run([str(e)],check=True,timeout=10)
