#ifdef NDEBUG
#undef NDEBUG
#endif
#include "rendering/Lightning_Bolt_Visual.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <cassert>
#include <iostream>
#include <limits>
int main() {
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    using Lightning_Bolt_Visual::append;
    const glm::vec3 impact{-22.5f,61.01f,17.5f}, eye{-45.f,72.f,29.f}, camera_right{0,0,1};
    std::vector<Chunk_Vertex> full, repeat, narrow, changed, upper;
    append(full,impact,923,1.f,eye,camera_right);
    append(repeat,impact,923,1.f,eye,camera_right);
    append(narrow,impact,923,.5f,eye,camera_right);
    append(changed,impact,924,1.f,eye,camera_right);
    append(upper,impact,923,1.f,impact+glm::vec3(0,55.f,0),camera_right);
    const auto xyz=[](const auto& v){return glm::vec3(v.x,v.y,v.z);};
    const auto center=[&](const auto& v,std::size_t i){return (xyz(v[i])+xyz(v[i+1]))*.5f;};
    for (const auto* v:{&full,&repeat,&narrow,&changed,&upper}) {
        assert(v->size()==Lightning_Bolt_Visual::max_vertices);
        for (const auto& p:*v) {
            assert(Lightning_Bolt_Visual::finite(xyz(p)));
            assert(std::abs(glm::length(glm::vec3(p.nx,p.ny,p.nz))-1.f)<.001f);
            assert(p.light==256.f);
        }
        for (std::size_t i=0;i<v->size();i+=3)
            assert(glm::length(glm::cross(xyz((*v)[i+1])-xyz((*v)[i]),
                                          xyz((*v)[i+2])-xyz((*v)[i])))>1.e-5f);
    }
    assert(glm::length(center(full,0)-impact)<1.e-5f);
    assert(glm::length(center(full,24)-center(full,42))<1.e-5f); // fork attached to spine[4]
    assert(glm::length(center(full,6)-center(changed,6))>.01f);
    for (std::size_t i=0;i<full.size();i+=6) {
        assert(xyz(full[i])==xyz(repeat[i]));
        assert(glm::length(center(full,i)-center(narrow,i))<1.e-5f);
        assert(std::abs(glm::length(xyz(full[i])-xyz(full[i+1]))-
                   2.f*glm::length(xyz(narrow[i])-xyz(narrow[i+1])))<4.e-5f);
    }
    append(full,impact,923,0.f,eye,camera_right);
    append(full,impact,923,std::numeric_limits<float>::quiet_NaN(),eye,camera_right);
    append(full,impact,923,1.f,eye+glm::vec3(500.f),camera_right);
    assert(full.size()==Lightning_Bolt_Visual::max_vertices);
    std::cout << "60 finite emissive vertices; attached fork, stable seeded centerline, single pulse width, rejection and steep view PASS\n";
}
