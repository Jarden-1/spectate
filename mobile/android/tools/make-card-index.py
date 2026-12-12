"""Build a local preview index from the user's installed card catalog.

Usage: python make-card-index.py CARD_CATALOG_DIRECTORY OUTPUT_JSON
Requires Pillow. The index contains compact visual descriptors and localized
base effects. The input artwork stays in the original local catalog.
"""

import argparse
import base64
import json
import math
import re
from pathlib import Path

from PIL import Image


def signature(image, box):
    raw = image.resize((12, 12), Image.Resampling.BOX, box=box).tobytes()
    result = bytearray()
    for offset in range(3):
        channel = raw[offset::3]
        average = sum(channel) / len(channel)
        norm = math.sqrt(sum((value - average) ** 2 for value in channel))
        result.extend((round(120 * (value - average) / max(norm, 1)) % 256) for value in channel)
    return base64.b64encode(result).decode("ascii")


def signatures(image):
    width, height = image.size
    for fraction_x, fraction_y, offset_x, offset_y in (
        (1.0, 1.0, .50, .50), (.85, .88, .50, .50), (.73, .90, .50, .50),
        (.60, .90, .50, .50), (.47, .90, .50, .50), (.60, .76, .50, .30),
        (.47, .76, .50, .30), (.60, .76, .50, .70), (.47, .76, .50, .70),
        (1.0, .67, .50, .50), (.90, .60, .50, .50), (.52, 1.0, .50, .50),
    ):
        w, h = width * fraction_x, height * fraction_y
        x, y = (width - w) * offset_x, (height - h) * offset_y
        yield signature(image, (x, y, x + w, y + h))


TIERS = ("Bronze", "Silver", "Gold", "Diamond", "Legendary")


def effect_lines(card, keywords):
    for line in card.get("lines") or []:
        if not line.get("available"):
            continue
        chunks = []
        symbols = {"Heal", "Poison", "Burn", "Damage", "Shield", "Regen"}
        for part in line.get("segments") or []:
            values = part.get("tiers") or {}
            if values:
                values = dict.fromkeys(str(values[tier]) for tier in TIERS if tier in values)
                key = part.get("keyword")
                label = keywords.get(key, {}).get("label") if key in symbols else None
                if label and label not in "".join(chunks[-2:]):
                    chunks.append(label)
                chunks.append(" " + " / ".join(values) + " ")
            else:
                chunks.append(part.get("text") or part.get("label") or "")
        text = "".join(chunks).replace("[]", "").strip()
        if text:
            yield text


def local_file(folder, name, pattern):
    if not re.fullmatch(pattern, name):
        raise ValueError(f"Unexpected catalog file name {name!r}")
    path = folder / name
    if path.is_symlink():
        raise ValueError(f"Unexpected symbolic link {name!r}")
    return path


def run(folder, output):
    index = json.loads((folder / "index.json").read_bytes())
    locale = index["text"].get("zh") or index["text"]["en"]
    text = json.loads(local_file(folder, locale, r"text-[a-zA-Z0-9-]+\.json").read_bytes())
    cards = []
    descriptors = {}
    for card_id, card in text["cards"].items():
        artwork = index["cards"].get(card_id)
        name = (card.get("title") or "").strip()
        effects = "\n".join(effect_lines(card, text.get("keywords", {})))
        if not artwork or not name or not effects or card.get("type") not in ("Item", "Skill"):
            continue
        if artwork not in descriptors:
            path = local_file(folder, artwork, r"[0-9a-f]{20,64}\.webp")
            if not path.is_file():
                continue
            with Image.open(path) as image:
                descriptors[artwork] = list(signatures(image.convert("RGB")))
        cards.append({
            "id": card_id.replace("-", ""), "name": name[:100],
            "skill": card["type"] == "Skill",
            "details": ("图鉴基础效果\n" + effects)[:500],
            "samples": descriptors[artwork],
        })
    if not cards:
        raise ValueError("The local catalog contained no usable card data")
    output.write_text(json.dumps(cards, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")
    print(f"Indexed {len(cards)} cards ({sum(card['skill'] for card in cards)} skills)")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("catalog", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    run(args.catalog, args.output)
