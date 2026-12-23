"""Verify the Stage 136 data delta against the exact Stage 135 source ZIP."""
import json
from pathlib import Path
import sys
from zipfile import ZipFile

with ZipFile(sys.argv[1]) as z:
    old = json.loads(z.read("OptiCraft/assets/recipe.json"))
new = json.loads((Path(__file__).resolve().parents[2] / "assets/recipe.json").read_bytes())
a = {r["name"]: r for r in old["recipes"]}
b = {r["name"]: r for r in new["recipes"]}
old_indices = {name: i for i, name in enumerate(a)}
tools = (
    *(f"{material}_{tool}" for material in ("wooden", "stone", "iron", "diamond")
      for tool in ("axe", "hoe", "spear")),
    "iron_rapier", "diamond_rapier",
)
aliases = {f"{base}_mirrored" for base in tools}
traps = {f"generated_{metal}_trapdoor" for metal in ("iron", "gold", "copper")}
updated = traps | {"hunter_bench", "brew_empty_flask"}
removed = aliases | {"white_dye_from_oxeye"}
assert len(a) == len(old["recipes"]) == 691
assert len(b) == len(new["recipes"]) == 676
assert list(b) == [name for name in a if name not in removed]
assert old["tags"] == new["tags"]
assert set(a) - set(b) == removed
assert {name for name in b if a[name] != b[name]} == updated
assert all(a[name]["output"] == b[name]["output"] for name in updated)

def predicate(row):
    return {k: v for k, v in row.items() if k not in ("name", "output")}

for base in tools:
    alias = base + "_mirrored"
    q = predicate(a[base])
    assert old_indices[base] < old_indices[alias] and q["type"] == "shaped"
    mirrored = [row[::-1] for row in q["pattern"]]
    assert mirrored != q["pattern"]
    assert predicate(a[alias]) == dict(q, pattern=mirrored)
    assert a[base]["output"] == a[alias]["output"]

for loser, winner in (
    *((name, name.replace("_trapdoor", "_bars")) for name in sorted(traps)),
    ("hunter_bench", "fletching_table"),
    ("white_dye_from_oxeye", "dye_from_oxeye_daisy"),
):
    assert predicate(a[loser]) == predicate(a[winner]) and old_indices[winner] < old_indices[loser]

assert old_indices["infusion_vessels"] < old_indices["brew_empty_flask"]
assert predicate(a["infusion_vessels"]) == {
    "type": "shapeless", "ingredients": [{"item": "Glass", "count": 3}],
}
assert predicate(a["brew_empty_flask"]) == {
    "type": "shaped", "pattern": ["g g", " g "], "key": {"g": "Glass"},
}
for name in traps:
    assert predicate(b[name]) == dict(predicate(a[name]), pattern=["II", "II"])
assert predicate(b["hunter_bench"]) == dict(
    predicate(a["hunter_bench"]),
    ingredients=a["hunter_bench"]["ingredients"] + [{"item": "Leather", "count": 1}],
)
assert predicate(b["brew_empty_flask"]) == {
    "type": "shaped", "pattern": ["gsg", " g "], "key": {"g": "Glass", "s": "Stick"},
}
print("PASS strict 691→676 data delta: only five inputs, 14 proven exact mirror aliases and one dead dye row.")
