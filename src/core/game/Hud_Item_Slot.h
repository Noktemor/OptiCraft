#ifndef OPTICRAFT_HUD_ITEM_SLOT_H
#define OPTICRAFT_HUD_ITEM_SLOT_H

#include "hud/Hud.h"
struct Item_Stack;
Hud_Inventory_Slot make_hud_slot(const Item_Stack& stack, bool infinite_stack = false);
#endif
