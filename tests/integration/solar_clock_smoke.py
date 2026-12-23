#!/usr/bin/env python3
"""X11 / real renderer: compare both visible clock icons to their exact source frames."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

from PIL import Image

src = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(src / "tools"))
from run_portal_restart_smoke import await_log, checkpoint, send


def run(args, root):
    atlas = src / "assets/atlases/blocks_main.atlas.json"
    atlas_png = Image.open(src / "assets/texture/texture_atlas.png").convert("RGB")
    rects = json.loads(atlas.read_text())["sprites"]
    templates = []
    area = [(x, y) for y in range(5, 11) for x in range(4, 12)]
    for i in range(9):
        r = rects[f"oc_solar_clock_{i}"]
        templates.append([atlas_png.getpixel((r["x"] + x, r["y"] + y)) for x, y in area])

    assets = root / "assets"
    assets.mkdir()
    for a in (src / "assets").iterdir():
        if a.name != "vulkan_shaders":
            (assets / a.name).symlink_to(a)
    if args.backend == "vulkan":
        compiled = args.binary.parent / "assets/vulkan_shaders"
        assert compiled.is_dir(), compiled
        (assets / "vulkan_shaders").symlink_to(compiled)
    subprocess.run([args.fixture, root / "worlds/autotest", args.dimension], cwd=src, check=True)
    (root / "options.txt").write_text(
        "render_distance=2\nvertical_distance=2\nmeshlet_renderer=0\nminimap_enabled=0\ngui_scale=3\naudio_volume=0\n")
    env = dict(os.environ, OPTICRAFT_RENDERER=args.backend, OPTICRAFT_TEST_OPEN_WORLD="autotest",
               OPTICRAFT_CMDFILE=str(root / "commands.txt"), OPTICRAFT_EXIT_REQUEST=str(root / "exit.flag"),
               OPTICRAFT_VULKAN_ALLOW_SOFTWARE="1", ALSOFT_DRIVERS="null")
    env.pop("OPTICRAFT_AUTOSTART", None)
    if args.backend == "opengl":
        env.update(OPTICRAFT_ASYNC_GL_PRESENT="0", OPTICRAFT_EXPERIMENTAL_SIMULATION_THREAD="0")
    log = root / "game.log"
    with log.open("w") as out, subprocess.Popen([args.binary], cwd=root, env=env, stdout=out,
                                                 stderr=subprocess.STDOUT) as proc:
        try:
            await_log(proc, log, "Primary renderer: " + {"opengl": "OpenGL", "vulkan": "Vulkan"}[args.backend])
            await_log(proc, log, "[FPSCOUNTER]", timeout=190)
            tree = subprocess.check_output(["xwininfo", "-root", "-tree"], text=True)
            window = next(line.split()[0] for line in tree.splitlines() if '"OptiCraft"' in line)

            def command(line, ack):
                before = len(log.read_text(errors="replace"))
                send(root, [line])
                end = time.monotonic() + 40
                while time.monotonic() < end and proc.poll() is None:
                    if ack in log.read_text(errors="replace")[before:]:
                        return
                    time.sleep(.08)
                raise RuntimeError((line, log.read_text(errors="replace")[-900:]))

            def classify(image, offhand):
                w, h = image.size
                scale = min(3, max(1, min(w // 320, h // 240)))
                x0 = (w - 182 * scale) // 2 + (3 - (25 if offhand else 0)) * scale
                y0 = h - 19 * scale
                actual = [image.getpixel((x0 + x * scale + scale // 2,
                                          y0 + y * scale + scale // 2)) for x, y in area]
                return sorted((sum(abs(a-b) for p,q in zip(actual, template) for a,b in zip(p,q)),
                               i) for i,template in enumerate(templates))[0]

            for phase in range(8):
                ticks = phase * 3000
                command(f"time set {ticks}", "Time is now ")
                expected = phase if args.dimension == "superflat" else 8
                path = root / f"phase-{phase}.png"
                end = time.monotonic() + 22
                while time.monotonic() < end and proc.poll() is None:
                    subprocess.run(["import", "-window", window, str(path)], check=True, timeout=10)
                    im = Image.open(path).convert("RGB")
                    slots = [classify(im, side) for side in [False, True]]
                    if all(index == expected and err < 1100 for err, index in slots):
                        print(f"{args.backend} {args.dimension} {ticks}: hotbar and offhand match frame {expected}, errors {slots}",flush=True)
                        break
                    time.sleep(.45)
                else:
                    raise AssertionError((ticks,expected,slots,log.read_text(errors="replace")[-1100:]))
            (root / "exit.flag").touch()
            assert proc.wait(timeout=100)==0
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
    assert "Close world: checkpoint confirmed" in log.read_text(errors="replace")
    saved = (checkpoint(root) / "inventory.txt").read_text()
    assert re.search(r"^h 0 1180 1$",saved,re.M) and re.search(r"^ui_return 6 1180 1 ",saved,re.M)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("binary",type=lambda p: Path(p).resolve())
    p.add_argument("fixture",type=lambda p: Path(p).resolve())
    p.add_argument("--backend",choices=("opengl","vulkan"),required=True)
    p.add_argument("--dimension",choices=("superflat","nether","end"),default="superflat")
    p.add_argument("--output",type=Path)
    args=p.parse_args()
    root=args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="oc-clock84-"))
    root.mkdir(parents=True, exist_ok=True)
    print(root,flush=True)
    run(args,root)
