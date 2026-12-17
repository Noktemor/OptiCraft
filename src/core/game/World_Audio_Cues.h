#ifndef OPTICRAFT_WORLD_AUDIO_CUES_H
#define OPTICRAFT_WORLD_AUDIO_CUES_H

#include "audio/WorldAudio.h"
#include "world/blocks/Block_Types.h"
class Chunk;
class Chunk_Manager;
const Chunk* audio_chunk(const Chunk_Manager& chunks, glm::ivec3 position, glm::ivec3& local);
Audio::Sound audio_material(Block_Types type);
#endif
