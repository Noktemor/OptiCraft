#include "world/progression/Advancement_Ledger.h"
#include <iostream>
#include <sstream>
int main(){
    using namespace Advancements;
    const std::string head="OPTICRAFT_ADVANCEMENTS ";
    const std::string v1=head+"1\n-1 -1 -1 -1 -1 -1 -1 -1 -1 -1 21 \n";
    const std::string v2=head+"2\n-1 -1 -1 -1 -1 -1 -1 -1 -1 -1 21 24 25 \n";
    for(const auto& legacy:{v1,v2}){
        Ledger a;std::istringstream old(legacy);
        if(!a.read(old)||a.day(Id::Rift_Watch)||a.count()!=(legacy==v1?1:3))return 1;
        std::ostringstream copy;a.write(copy);if(copy.str()!=legacy)return 2;
        if(!a.earn(Id::Rift_Watch,28)||a.earn(Id::Rift_Watch,29))return 3;
        std::ostringstream next;a.write(next);Ledger b;std::istringstream in(next.str());
        if(!next.str().starts_with(head+"3\n")||!b.read(in)||b.day(Id::Rift_Watch)!=28||a.count()!=b.count())return 4;
    }
    Ledger c;
    if(c.earn(Id::Rift_Watch,5))return 5;
    for(const auto& bad:{v2+"99",head+"3\n-1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 3\n",head+"4\n",std::string("invalid")}){
        std::istringstream in(bad);if(c.read(in))return 6;
    }
    std::cout<<"PASS v1/v2 byte matches, v3 first earned/reopen with and without expedition, rejects corrupt/new unknown\n";
}
