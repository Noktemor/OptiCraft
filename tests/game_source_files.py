"""Исходники фасада для статических проверок связей между подсистемами."""
from pathlib import Path
from zipfile import ZipFile

_GAME_FILES = ("Game.cpp", "Game_Input.cpp", "Game_Settings.cpp", "Game_World.cpp",
               "Game_Panels.cpp", "Game_Frame.cpp", "Game_Ticks.cpp", "Game_Player.cpp",
               "Game_Render.cpp", "Game_Commands.cpp", "Game_Expeditions.cpp",
               "Game_Dimensions.cpp")

def read_game_sources(root: Path, archive: ZipFile | None = None) -> str:
    relative = Path("src/core/game")
    if archive is not None:
        names = set(archive.namelist())
        members = ["OptiCraft/" + (relative / path).as_posix() for path in _GAME_FILES]
        return "\n".join(archive.read(name).decode("utf-8") for name in members if name in names)
    return "\n".join((root / relative / path).read_text(encoding="utf-8")
                     for path in _GAME_FILES if (root / relative / path).is_file())
