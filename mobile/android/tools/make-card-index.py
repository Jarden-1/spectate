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
import sqlite3
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont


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


def encounters(folder, index, text, cache):
    """Join the installed game's localized descriptions and static monster decks by ID."""
    def database(path):
        return sqlite3.connect(path.resolve().as_uri() + "?mode=ro&immutable=1", uri=True)
    with database(cache / "translations/zh-CN.bytes") as locale:
        translations = dict(locale.execute("SELECT hash, text FROM translation"))
    with database(cache / "GameData.db") as game:
        monsters = {key: json.loads(data)["Player"] for key, data in game.execute("SELECT Id, Data FROM monsters")}
        for key, raw in game.execute("SELECT Id, Data FROM cards"):
            art = index.get("encounterArt", {}).get(key)
            if not art:
                continue
            entry = json.loads(raw)
            strings = entry.get("Localization") or {}
            name = text.get("names", {}).get(key) or translations.get((strings.get("Title") or {}).get("Key"))
            if not name or "[DEBUG]" in entry.get("InternalName", ""):
                continue
            monster = entry["Type"] == "CombatEncounter"
            details = []
            description = strings.get("Description") or {}
            line = translations.get(description.get("Key")) or description.get("Text")
            if line and "{" not in line:
                details.append(line)
            if monster:
                combat = entry.get("CombatantType") or {}
                player = monsters.get(combat.get("MonsterTemplateId"), {})
                health = player.get("Attributes", {}).get("HealthMax")
                if health:
                    details.append(f"生命值 {health}")
                for label, group in (("物品", player.get("Hand", {}).get("Items")),
                                     ("技能", player.get("Skills"))):
                    names = [text["cards"].get(item["TemplateId"], {}).get("title") for item in group or []]
                    if any(names):
                        details.append(label + "　" + "、".join(filter(None, names)))
            if not details:
                continue
            samples = []
            if art.get("portrait") and art.get("background"):
                def image(part):
                    path = local_file(folder, art[part], r"[0-9a-f]{20,64}\.webp")
                    with Image.open(path) as source:
                        return source.convert("RGBA")
                background = image("background")
                portrait = image("portrait")
                for scale in (1, .8):
                    scene = background.copy()
                    face = portrait.resize(tuple(round(size * scale) for size in portrait.size))
                    scene.alpha_composite(face, ((scene.width - face.width) // 2, scene.height - face.height))
                    samples.extend(list(signatures(scene.convert("RGB")))[:3])
            yield {"id": key.replace("-", ""), "name": name[:100], "kind": "monster" if monster else "event",
                   "skill": False, "details": ("图鉴资料\n" + "\n".join(details))[:500], "samples": samples}


def title_mask(name, font):
    # Compare the complete name, never a prefix or one character.
    mask = Image.new("L", (640, 64))
    ImageDraw.Draw(mask).text((0, 0), name, fill=255, font=font)
    bounds = mask.getbbox()
    if not bounds:
        return ""
    small = mask.crop(bounds).resize((48, 12), Image.Resampling.BOX)
    return base64.b64encode(small.tobytes()).decode("ascii")


def run(folder, output, cache=None, font_path=None):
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
    if cache:
        cards.extend(encounters(folder, index, text, cache))
    if font_path:
        fonts = [ImageFont.truetype(str(font_path), size) for size in (32, 16)]
        for card in cards:
            if 2 <= len(card["name"]) <= 14:
                card["titleMasks"] = [title_mask(card["name"], font) for font in fonts]
    if not cards:
        raise ValueError("The local catalog contained no usable card data")
    output.write_text(json.dumps(cards, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")
    print(f"Indexed {len(cards)} cards ({sum(card['skill'] for card in cards)} skills)")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("catalog", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--game-cache", type=Path, help="Local game cache containing GameData.db and translations")
    parser.add_argument("--title-font", type=Path, help="Local Chinese font for matching visible labels")
    args = parser.parse_args()
    run(args.catalog, args.output, args.game_cache, args.title_font)
