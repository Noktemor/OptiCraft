#!/usr/bin/env python3
"""Draw the three original food icons into reserved blank 16px atlas cells."""
import json
from pathlib import Path
from PIL import Image, ImageDraw

root = Path(__file__).resolve().parents[2]
atlas = root / "assets/texture/texture_atlas.png"
manifest = root / "assets/atlases/blocks_main.atlas.json"
image = Image.open(atlas).convert("RGBA")
data = json.loads(manifest.read_text())
kind = ("wooden_bowl", "forest_stew", "fish_chowder")

for i, name in enumerate(kind):
    key = "oc_" + name
    x, y = 832 + 16 * i, 272
    box = (x, y, x + 16, y + 16)
    assert x + 16 <= image.width and y + 16 <= image.height
    for other, sprite in data["sprites"].items():
        if other == key:
            assert sprite == {"x": x, "y": y, "w": 16, "h": 16}
            continue
        a, b, w, h = map(sprite.get, ("x", "y", "w", "h"))
        assert not (x < a + w and x + 16 > a and y < b + h and y + 16 > b), other
    if key not in data["sprites"]:
        assert not image.crop(box).getchannel("A").getbbox()
    tile = Image.new("RGBA", (16, 16))
    pen = ImageDraw.Draw(tile)
    rim, light, shade, border = "#b97439", "#db9e59", "#623e2a", "#362326"
    pen.polygon([(1,7),(3,5),(12,5),(14,7),(14,10),(12,13),(10,14),(5,14),(3,13),(1,10)], fill=border)
    pen.polygon([(2,8),(13,8),(13,10),(11,13),(4,13),(2,10)], fill=shade)
    pen.polygon([(2,8),(13,8),(13,9),(11,11),(4,11),(2,9)], fill=rim)
    pen.line([(3,7),(4,6),(11,6),(12,7)], fill=light)
    pen.rectangle((4,7,11,8), fill="#48302b")
    if i:
        pen.polygon([(3,7),(5,6),(10,6),(12,7),(11,9),(4,9)], fill=("#9b5f41" if i == 1 else "#d4b689"))
        pen.line([(4,9),(11,9)], fill=("#c88450" if i == 1 else "#f5dba5"))
        for px, py, color in ([(5,7,"#f0a85b"),(7,8,"#e4c188"),(9,7,"#547856"),
                               (10,8,"#f0a85b")] if i == 1 else
                              [(5,7,"#f2d9b3"),(6,7,"#76aea5"),(7,7,"#76aea5"),
                               (8,8,"#799f6e"),(10,7,"#f3dda6")]):
            pen.point((px,py),fill=color)
        for px, py in ((6,3),(7,2),(10,4),(11,3)):
            pen.point((px,py),fill="#c3babc")
    pen.line([(4,11),(9,11)],fill="#a56837")
    pen.point((4,12),fill="#ab7546")
    pen.point((11,12),fill="#805333")
    data["sprites"][key] = {"x": x, "y": y, "w": 16, "h": 16}
    image.paste(tile,(x,y))
image.save(atlas, optimize=True)
manifest.write_text(json.dumps(data,ensure_ascii=False,indent=2)+"\n")
