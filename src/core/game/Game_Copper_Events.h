#ifndef OPTICRAFT_GAME_COPPER_EVENTS_H
#define OPTICRAFT_GAME_COPPER_EVENTS_H

#include <glm/vec3.hpp>

// Оба файла должны использовать один тип, иначе подписка шины не увидит событие.
struct Copper_Interact { glm::ivec3 position; };
struct Copper_Placed { glm::ivec3 position; };

#endif
