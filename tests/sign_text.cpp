#include "world/blocks/Sign_Text.h"
#include <cassert>
#include <sstream>

int main(){
    using namespace Sign_Text;
    Draft draft{};
    draft.p={-33,79,-64};
    for(char32_t c:U"Тест")if(c)draft.add(c);
    draft.step(1);
    for(char32_t c:U"North 7")if(c)draft.add(c);
    draft.backspace();draft.add(U'8');
    draft.step(1);
    for(int i=0;i<40;++i)draft.add(U'Z');
    assert(Utf8::length(draft.lines[2])==line_limit);
    Store signs;
    assert(signs.set(draft.p,draft.lines)&&signs.dirty());
    std::stringstream ss;
    signs.write(ss);
    Store loaded;
    assert(loaded.read(ss)&&!loaded.dirty());
    assert(*loaded.get(draft.p)==draft.lines);
    int hits=0;
    loaded.nearby({-32,79,-65},3,[&](glm::ivec3 p,const Lines& read){
        ++hits;assert(p==draft.p&&read[0]=="Тест"&&read[1]=="North 8");return true;
    });
    assert(hits==1);
    auto rejected=draft.lines;rejected[0]="not\nvalid";
    assert(!loaded.set(draft.p,rejected)&&*loaded.get(draft.p)==draft.lines);
    std::istringstream bad("OC_SIGN_TEXT 1\n2\n-33 79 -64 \"AIR\" \"\" \"\" \"\"\n-33 79 -64 \"REUSE\" \"\" \"\" \"\"\n");
    assert(!loaded.read(bad)&&*loaded.get(draft.p)==draft.lines);
    loaded.erase(draft.p);assert(!loaded.get(draft.p)&&loaded.dirty());
    assert(loaded.set(draft.p,Lines{})&&!loaded.get(draft.p));
}
