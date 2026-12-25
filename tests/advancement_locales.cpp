#include "utils/text/Localization.h"
#include "world/progression/Advancement_Ledger.h"
#include <cassert>
#include <iostream>
#include <string>
#include <string_view>

int main() {
    for(const auto language:{"en","ru"}) {
        assert(Localization::get().set_language(language));
        for(const auto id:Advancements::visible_ids) {
            const auto& entry=Advancements::entries[static_cast<unsigned>(id)];
            for(const auto part:{"title","detail"}) {
                // Same key order as the actual F6 journal builder.
                const auto key="achievement."+std::string(entry.key)+"."+part;
                const auto value=tr(key);
                assert(!value.empty()&&value!=key);
            }
        }
        for(auto legacy:{"achievement.knight_seal.title","achievement.knight_crown.title"})
            assert(tr(legacy)==legacy);
    }
    std::cout<<"PASS "<<Advancements::visible_ids.size()<<" visible achievement titles and details in English and Russian via live localization\n";
}
