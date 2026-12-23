#!/usr/bin/env python3
"""Собирает боевой сценарий из тех же объектов Ninja, что и OptiCraft."""
import argparse
import json
import shlex
import shutil
import subprocess
import tempfile
from pathlib import Path

def run(build: Path, source: Path, fixture: str):
    compile_commands = json.loads((build/"compile_commands.json").read_text())
    main_object="CMakeFiles/OptiCraft.dir/main.cpp.o"
    compile_entry=next(item for item in compile_commands if main_object in item["command"])
    compile_args=shlex.split(compile_entry["command"])
    replay_object=build/f"{fixture}.o"
    replay_binary=build/fixture
    compile_args[compile_args.index("-o")+1]=str(replay_object)
    compile_args[compile_args.index("-c")+1]=str(source/"tests"/f"{fixture}.cpp")
    compile_args.append("-UNDEBUG")
    subprocess.run(compile_args,cwd=compile_entry["directory"],check=True)

    # Берём этап линковки, без последующего копирования ассетов.
    # Подменяется только main; ИИ, модель и мир те же, что в игре.
    commands=subprocess.check_output(["ninja","-t","commands","OptiCraft"],cwd=build,text=True)
    link_line=next(line for line in reversed(commands.splitlines()) if " -o OptiCraft " in line)
    link_command=next(part for part in link_line.split(" && ") if " -o OptiCraft " in part)
    link_args=shlex.split(link_command)
    link_args[link_args.index(main_object)]=str(replay_object)
    link_args[link_args.index("-o")+1]=str(replay_binary)
    subprocess.run(link_args,cwd=build,check=True)
    # Менеджер чанков может сохранить тестовую лестницу. Повтор не должен
    # открывать мир предыдущего запуска или создавать worlds/ в исходниках.
    with tempfile.TemporaryDirectory(prefix="opticraft-replay-") as directory:
        run_dir = Path(directory)
        try:
            (run_dir / "assets").symlink_to(source / "assets", target_is_directory=True)
        except OSError:
            shutil.copytree(source / "assets", run_dir / "assets")
        subprocess.run([replay_binary], cwd=run_dir, check=True, timeout=45)

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build",type=Path)
    parser.add_argument("--motion",action="store_true")
    parser.add_argument("--player-actions",action="store_true")
    parser.add_argument("--crown",action="store_true")
    parser.add_argument("--celestial",action="store_true")
    parser.add_argument("--celestial-equipment",action="store_true")
    parser.add_argument("--world-session",action="store_true")
    parser.add_argument("--world-chunk-capture",action="store_true")
    args=parser.parse_args()
    run(args.build.resolve(),Path(__file__).resolve().parents[1],
        "world_chunk_capture_replay" if args.world_chunk_capture else "world_session_replay" if args.world_session else "player_actions_replay" if args.player_actions else "boss_motion_replay" if args.motion else "celestial_equipment_replay" if args.celestial_equipment else "celestial_world_replay" if args.celestial else "thorn_crown_replay" if args.crown else "knight_combat_replay")
