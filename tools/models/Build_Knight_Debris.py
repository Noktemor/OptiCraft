#!/usr/bin/env python3
"""Три цвета воксельных обломков смерти Рыцаря."""
from pathlib import Path
from Build_Boss_Wave import build

if __name__=="__main__":
    build(Path(__file__).resolve().parents[2]/"assets/mobs/knight_debris.glb",
          names=("Iron","Fur","Ember"),
          palettes=(((92,78,93),(172,153,165),(39,35,45)),
                    ((133,115,109),(177,159,150),(68,55,66)),
                    ((169,72,52),(255,155,92),(88,42,47))),
          low=(-.5,-.5,-.5),high=(.5,.5,.5),generator="Build_Knight_Debris.py")
