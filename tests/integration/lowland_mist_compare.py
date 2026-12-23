"""Dawn mist parity and scope guards for the generated GLSL copies."""
import re
from pathlib import Path

root = Path(__file__).resolve().parents[2]
paths = (
    "assets/shaders/terrain_gpu_fragment.glsl",
    "assets/shaders/terrain_gpu_misc_fragment.glsl",
    "assets/vulkan_shaders/dynamic_light.glsl",
)
profiles = []
for name in paths:
    code = (root / name).read_text()
    profiles.append(re.search(
        r"// LOWLAND_MIST_BEGIN.*?// LOWLAND_MIST_END", code, re.S
    ).group())
assert len(set(profiles)) == 1, "GL/Vulkan lowland mist profiles diverged"
profile = profiles[0]
generator = (root / "src/world/generation/World_Generator.h").read_text()
sea = int(re.search(r"int sea_level\(\) \{ return (\d+); \}", generator)[1])
assert float(re.search(r"seaLevel=(\d+(?:\.\d+)?);", profile)[1]) == sea
bounds = re.search(
    r"range<=(\d+\.\d+).*?sky<=(\d+\.\d+).*?sun\.x<=0\.0.*?sun\.y<=0\.0.*?sun\.y>=(\d+\.\d+)",
    profile, re.S,
)
assert bounds and tuple(map(float, bounds.groups())) == (20.0, 0.88, 0.54)
assert "height>=seaLevel+47.0" in profile and "texture(" not in profile and "Noise" not in profile
print(f"PASS lowland profile matches across renderers; sea level {sea}; near, enclosed, ridge, noon and night gates.")
