"""Append the original coral-stitch and violet-shard instantaneous potion art."""
import copy
import json
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[2] / "assets"
ATLAS = ROOT / "texture/texture_atlas.png"
MANIFEST = ROOT / "atlases/blocks_main.atlas.json"
PALETTES = (
    ("#813044", "#cf5964", "#ed8791", "#ffd0aa"),
    ("#332249", "#65367d", "#9a63ba", "#dec2f4"),
)


def icon(family, arrow, tier):
    tile = Image.new("RGBA", (16, 16))
    draw = ImageDraw.Draw(tile)
    dark, middle, bright, shine = PALETTES[family]
    outline = "#272132"
    if arrow:
        draw.polygon([(1,10),(3,9),(6,11),(3,15),(1,15)], fill=outline)
        draw.line([(3,12),(12,3)], fill=outline, width=3)
        draw.line([(3,12),(12,3)], fill="#ac866b")
        draw.polygon([(9,3),(14,1),(14,6),(11,8),(8,5)], fill=outline)
        draw.polygon([(10,3),(13,2),(13,5),(11,7),(9,5)], fill=dark)
        draw.line([(10,4),(13,2),(12,5)], fill=bright)
        draw.line([(1,12),(3,10),(4,12),(2,14)], fill=middle)
        draw.point((12,3), fill=shine)
    else:
        draw.polygon([(6,1),(10,1),(11,3),(10,6),(13,8),(14,12),(11,15),(4,15),(1,13),(1,10),(5,6),(5,3)], fill=outline)
        draw.polygon([(6,5),(9,5),(9,7),(12,9),(13,12),(10,14),(4,14),(2,12),(2,10),(6,7)], fill="#a99dba")
        draw.polygon([(3,11),(6,9),(9,10),(11,9),(13,12),(10,14),(4,14),(2,12)], fill=dark)
        draw.line([(3,11),(6,10),(9,11),(11,10)], fill=middle)
        draw.line([(3,10),(5,8)], fill="#f0dbd4")
        draw.rectangle((6,2,9,4), fill="#926748")
        draw.line((6,2,9,2), fill="#cd9e72")
        if family == 0:
            draw.line((6,12,10,12), fill=bright)
            draw.line((8,10,8,13), fill=shine)
        else:
            draw.polygon([(7,9),(10,10),(8,13),(6,12)], fill=bright)
            draw.point((8,10), fill=shine)
    if tier:
        # Two independent glints remain readable at native atlas resolution.
        draw.line((2,4,2,6), fill=shine)
        draw.line((4,4,4,6), fill=bright)
    return tile


def append_array(path, key, values):
    raw = path.read_text()
    prior = json.loads(raw)[key]
    assert not {v["name"] for v in values} & {v["name"] for v in prior}
    offset = raw.rindex("\n  ]")
    encoded = [json.dumps(v, indent=2).replace("\n", "\n    ") for v in values]
    path.write_text(raw[:offset] + ",\n    " + ",\n    ".join(encoded) + raw[offset:])
    assert json.loads(path.read_text())[key] == prior + values


def main():
    base = Image.open(ATLAS).convert("RGBA")
    packed = base.copy()
    manifest = json.loads(MANIFEST.read_text())
    sprites = manifest["sprites"]
    old = json.loads((ROOT / "blocks.json").read_text())["blocks"]
    assert not any(1268 <= row["id"] <= 1275 for row in old)
    items, recipes, placed = [], [], []
    locale = {"en": {}, "ru": {}}
    for arrow in (False, True):
        template = next(
            row for row in old
            if row["name"] == ("Tipped Arrow of Regeneration" if arrow else "Lingering Regeneration")
        )
        for family, stem in enumerate(("Healing", "Harming")):
            label = (("Стрела исцеления", "Стрела вреда") if arrow
                     else ("Туманное исцеление", "Туманный вред"))[family]
            for tier in range(2):
                item_id = 1268 + 4*arrow + 2*family + tier
                name = ("Tipped Arrow of " if arrow else "Lingering ") + stem + (" II" if tier else "")
                variant = ("arrow" if arrow else "lingering")
                sprite = "oc_instant_" + variant + "_" + stem.lower() + ("_ii" if tier else "")
                assert sprite not in sprites
                x, y = next((x, y)
                            for y in range(base.height-16, -1, -16)
                            for x in range(base.width-16, -1, -16)
                            if not packed.crop((x,y,x+16,y+16)).getchannel("A").getbbox()
                            and not any(x < r["x"]+r["w"] and r["x"] < x+16
                                        and y < r["y"]+r["h"] and r["y"] < y+16 for r in sprites.values()))
                packed.paste(icon(family, arrow, tier), (x,y))
                placed.append((x,y,x+16,y+16))
                sprites[sprite] = dict(x=x,y=y,w=16,h=16)
                new = copy.deepcopy(template)
                new.update(id=item_id, name=name)
                for side in ("top", "side", "bottom"):
                    new["texture"][side] = sprite
                items.append(new)
                lkey = "item." + ("tipped" if arrow else "lingering") + "." + str(item_id)
                locale["en"][lkey] = name
                locale["ru"][lkey] = label + (" II" if tier else "")
                if arrow:
                    recipes.append(dict(name="tipped_arrow_" + stem.lower() + ("_ii" if tier else ""),
                                        type="shaped",pattern=["AAA","APA","AAA"],
                                        key=dict(A="Arrow",P="Lingering "+stem+(" II" if tier else "")),
                                        output=dict(item=name,count=8)))
    packed.save(ATLAS, optimize=True)
    for box in placed:
        packed.paste(base.crop(box), box[:2])
    assert packed.tobytes() == base.tobytes()
    MANIFEST.write_text(json.dumps(manifest, ensure_ascii=False, indent=2)+"\n")
    append_array(ROOT / "blocks.json", "blocks", items)
    append_array(ROOT / "recipe.json", "recipes", recipes)
    for language, values in locale.items():
        path = ROOT / "lang" / (language + ".json")
        raw = path.read_text()
        assert not set(json.loads(raw)) & set(values)
        split = raw.rindex("\n}")
        path.write_text(raw[:split]+",\n"+",\n".join("  "+json.dumps(k)+": "+json.dumps(v,ensure_ascii=False)
                                                    for k,v in values.items())+raw[split:])
    print("New 16×16 texture boxes:", placed)


if __name__ == "__main__":
    main()
