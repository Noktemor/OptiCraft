#pragma once
#include "world/storage/Inventory_Codec.h"

// Debug-only staging for inventory-only actions. The edit must have no effects
// outside the given Inventory, and must not retain addresses of its slots.
// The disabled path is the original operation, with no snapshot/allocation/I/O.
namespace Diagnostic_Inventory_Edit {
template<class Edit>
void apply(Inventory& live,Inventory::Exchange_Observer observer,void* context,Edit&& edit) {
    if(!observer){edit(live);return;}
    static_assert(std::is_nothrow_move_assignable_v<Inventory>);
    std::optional<Inventory> staged;
    try {staged.emplace(live);edit(*staged);}
    catch(...) {
        observer(context,{},{});
        // Nothing changed in live; preserve the original gameplay route.
        edit(live);return;
    }
    const auto before=World_Transaction::Inventory_Codec::capture(live);
    const auto after=World_Transaction::Inventory_Codec::capture(*staged);
    observer(context,before?std::string_view(*before):std::string_view{},
                     after?std::string_view(*after):std::string_view{});
    live=std::move(*staged);
}
}
