using System;
using System.Collections;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using BazaarGameShared.Domain.Core.Types;
using HarmonyLib;
using Newtonsoft.Json;
using TheBazaar;
using TheBazaar.Assets.Scripts.ScriptableObjectsScripts;
using TheBazaar.DataManagement.Json;
using TheBazaar.UI;
using TheBazaar.UI.Tooltips;
using TMPro;
using UnityEngine;
using UnityEngine.AddressableAssets;
using UnityEngine.ResourceManagement.AsyncOperations;
using UnityEngine.ResourceManagement.ResourceLocations;
using UnityEngine.U2D;
using UnityEngine.UI;

namespace BazaarSpectate
{
    internal static class NativeCardArt
    {
        private static readonly Dictionary<string, string> IconKeys = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase)
        {
            ["Ammo"] = "ammo", ["Burn"] = "burn", ["Charge"] = "charge", ["Cooldown"] = "cooldown", ["Coins"] = "coins",
            ["CritChance"] = "crit", ["Damage"] = "damage", ["Flying"] = "flying", ["Freeze"] = "freeze",
            ["Haste"] = "haste", ["Heal"] = "heal", ["Health"] = "heal", ["MaxHPHeart"] = "health",
            ["Multicast"] = "multicast", ["Poison"] = "poison", ["Rage"] = "rage", ["Regen"] = "regen",
            ["Reload"] = "reload", ["Shield"] = "shield", ["Slow"] = "slow", ["Slowness"] = "slow", ["XP"] = "xp"
        };

        private static readonly string[] TierNames = { "Bronze", "Silver", "Gold", "Diamond", "Legendary" };
        private static readonly string[] PreviewKinds = { "SmallCard", "MediumCard", "LargeCard", "Skill", "Encounter" };
        private static readonly string[] ItemFrameSizes = { "Small", "Medium", "Large" };
        private static readonly Dictionary<string, string> RewardArt = new Dictionary<string, string>
        {
            ["Tooltip_Reward_Icon_Coins_TUI"] = "reward-coins",
            ["Tooltip_Reward_Icon_XP_TUI"] = "reward-xp",
            ["Tooltip_Reward_Icon_Chest_TUI"] = "reward-loot",
            ["Tooltip_Reward_BG_01_TUI"] = "reward-slot",
            ["Tooltip_Reward_BG_02_TUI"] = "reward-slot-xp",
            ["Tooltip_Reward_BG_03_TUI"] = "reward-slot-loot",
            ["Tooltip_Reward_Level_BG_TUI"] = "reward-level",
        };
        private static readonly Dictionary<string, string> HeroKeys = new Dictionary<string, string>
        {
            ["DOO"] = "dooley", ["JUL"] = "jules", ["KAR"] = "karnok", ["MAK"] = "mak",
            ["PYG"] = "pygmalien", ["STE"] = "stelle", ["DRA"] = "thedragons", ["VAN"] = "vanessa"
        };
        private static readonly System.Reflection.FieldInfo ClockBackground =
            AccessTools.Field(typeof(TooltipClockController), "ClockBackground");
        private static readonly System.Reflection.MethodInfo TooltipHeroIcon =
            AccessTools.Method(typeof(TooltipHeroIconController), "GetHeroIcon");
        private static readonly System.Reflection.FieldInfo PreviewFrames =
            AccessTools.Field(typeof(CardPreviewBase), "_cardTierFrameSO");

        internal static IEnumerator Load(string output, Action<string> warn)
        {
            // Transfer the installed game's cursor only through this game's local art session.
            var cursor = Addressables.LoadAssetAsync<UnityEngine.Object>("UI_Cursor_Default");
            try
            {
                yield return cursor;
                if (cursor.Status == AsyncOperationStatus.Succeeded)
                    SavePortrait(cursor.Result, Path.Combine(output, "game-cursor.png"), warn);
            }
            finally { Addressables.Release(cursor); }

            var written = new HashSet<string>();
            var atlases = Resources.FindObjectsOfTypeAll<SpriteAtlas>();
            var spritesByName = new Dictionary<string, Sprite>(StringComparer.OrdinalIgnoreCase);
            foreach (var sprite in Resources.FindObjectsOfTypeAll<Sprite>())
                if (sprite && sprite.name.StartsWith("Icon_Hero_Metal_", StringComparison.OrdinalIgnoreCase))
                    spritesByName[sprite.name] = sprite;
            var heroTextures = new Dictionary<string, Texture2D>(StringComparer.OrdinalIgnoreCase);
            foreach (var texture in Resources.FindObjectsOfTypeAll<Texture2D>())
                if (texture && texture.name.StartsWith("Icon_Hero_Metal_", StringComparison.OrdinalIgnoreCase))
                    heroTextures[texture.name] = texture;

            var heroTooltips = Resources.FindObjectsOfTypeAll<TooltipHeroIconController>();
            foreach (var hero in HeroKeys)
            {
                foreach (var controller in heroTooltips)
                {
                    try
                    {
                        if (Enum.TryParse(hero.Key, out EHero kind) &&
                            TooltipHeroIcon?.Invoke(controller, new object[] { kind }) is Sprite icon && icon)
                            TrySaveSprite(icon, "hero-" + hero.Value);
                    }
                    catch (Exception error) { warn(hero.Value + ": " + error.Message); }
                    if (written.Contains("hero-" + hero.Value)) break;
                }
                string name = "Icon_Hero_Metal_" + hero.Key + "_TUI";
                if (spritesByName.TryGetValue(name, out var loaded))
                    TrySaveSprite(loaded, "hero-" + hero.Value);
                else if (heroTextures.TryGetValue(name, out var texture))
                    TrySave(texture, new Rect(0, 0, texture.width, texture.height), "hero-" + hero.Value);
                else foreach (var atlas in atlases)
                {
                    var sprite = atlas.GetSprite(name);
                    if (!sprite) continue;
                    try { TrySaveSprite(sprite, "hero-" + hero.Value); }
                    finally { UnityEngine.Object.Destroy(sprite); }
                    break;
                }
                yield return null;
            }

            foreach (var clock in Resources.FindObjectsOfTypeAll<TooltipClockController>())
            {
                if (ClockBackground?.GetValue(clock) is Image image && image.sprite)
                    TrySaveSprite(image.sprite, "clock-face");
                if (written.Contains("clock-face")) break;
            }
            var tooltips = Resources.FindObjectsOfTypeAll<CardTooltipController>();
            string[] tierFields = { "bronze", "silver", "gold", "diamond", "legendary" };
            for (int index = 0; index < tierFields.Length; ++index)
            {
                string key = "clock-" + index;
                var frame = AccessTools.Field(typeof(BaseTooltipController), tierFields[index] + "FrameSettings");
                if (frame == null) continue;
                var sprite = AccessTools.Field(frame.FieldType, "clockFrame");
                foreach (var controller in tooltips)
                {
                    object settings = frame.GetValue(controller);
                    if (settings != null && sprite?.GetValue(settings) is Sprite clock && clock)
                        TrySaveSprite(clock, key);
                    if (written.Contains(key)) break;
                }
                yield return null;
            }
            yield return null;

            foreach (var atlas in Resources.FindObjectsOfTypeAll<TMP_SpriteAsset>())
            {
                if (!atlas.spriteSheet || atlas.spriteCharacterTable == null) continue;
                foreach (var character in atlas.spriteCharacterTable)
                {
                    if (character?.glyph == null || string.IsNullOrEmpty(character.name) ||
                        !IconKeys.TryGetValue(character.name, out string key) || written.Contains(key)) continue;
                    var glyph = character.glyph.glyphRect;
                    TrySave(atlas.spriteSheet, new Rect(glyph.x, glyph.y, glyph.width, glyph.height), key);
                    yield return null;
                }
            }

            void TrySaveSprite(Sprite sprite, string key)
            {
                try
                {
                    if (!sprite.packed || sprite.packingRotation == SpritePackingRotation.None)
                        TrySave(sprite.texture, sprite.textureRect, key);
                }
                catch (Exception error) { warn(key + ": " + error.Message); }
            }

            void TrySave(Texture texture, Rect rect, string key)
            {
                try
                {
                    if (rect.width <= 0 || rect.height <= 0 || !Directory.Exists(output)) return;
                    var path = Path.Combine(output, key + ".png");
                    if (File.Exists(path)) { written.Add(key); return; }
                    var png = PreviewPixels(texture, rect);
                    File.WriteAllBytes(path + ".tmp", png);
                    File.Move(path + ".tmp", path);
                    written.Add(key);
                }
                catch (Exception error) { warn(key + ": " + error.Message); }
            }
        }

        internal static IEnumerator LoadRequestedPortraits(string output, Action<string> warn)
        {
            var attempted = new HashSet<Guid>();
            var wait = new WaitForSecondsRealtime(.35f);
            string request = Path.Combine(output, "portraits.json");
            DateTime handled = default;
            bool loadedDecorations = false;
            while (Directory.Exists(output))
            {
                yield return wait;
                if (!File.Exists(request) || !Data.IsManagerCreated()) continue;
                object source = Data.GetStatic();
                if (source is Task<JsonGameDataManager> pending)
                    source = pending.Status == TaskStatus.RanToCompletion ? pending.Result : null;
                if (!(source is JsonGameDataManager catalog)) continue;

                string[] keys;
                try
                {
                    var metadata = new FileInfo(request);
                    if (metadata.LastWriteTimeUtc == handled || metadata.Length > 1536) continue;
                    keys = JsonConvert.DeserializeObject<string[]>(File.ReadAllText(request));
                    handled = metadata.LastWriteTimeUtc;
                }
                catch (Exception) { continue; }
                if (keys == null) continue;
                foreach (var key in keys.Take(21))
                {
                    if (!Directory.Exists(output) || attempted.Count >= 240) break;
                    if (!Guid.TryParseExact(key, "N", out var id) || !attempted.Add(id)) continue;
                    var file = Path.Combine(output, "card-" + id.ToString("N") + ".png");
                    if (File.Exists(file)) continue;
                    BazaarGameShared.Domain.Cards.ITCard template;
                    try { template = catalog.GetCardById(id); }
                    catch (Exception) { continue; }
                    if (template == null || string.IsNullOrWhiteSpace(template.ArtKey)) continue;
                    yield return LoadPortrait(template.ArtKey, file, template.Size, template.Type == ECardType.Skill, warn);
                }
                if (!loadedDecorations && Directory.Exists(output))
                {
                    loadedDecorations = true;
                    SaveHealthArt(output, warn);
                    yield return LoadPreviewFrames(output, warn);
                    yield return LoadEncounterExperienceArt(output, warn);
                    yield return LoadRewardArt(output, warn);
                    yield return LoadDefaultCarpet(output, warn);
                }
            }
        }

        private static IEnumerator LoadPreviewFrames(string output, Action<string> warn)
        {
            var loader = Resources.FindObjectsOfTypeAll<AssetLoader>().FirstOrDefault();
            if (!loader) yield break;
            for (int kind = 0; kind < PreviewKinds.Length; ++kind)
            {
                var field = AccessTools.Field(typeof(AssetLoader), PreviewKinds[kind] + "UIAssetRef");
                if (!(field?.GetValue(loader) is AssetReference reference) || !reference.RuntimeKeyIsValid()) continue;
                var preview = Addressables.LoadAssetAsync<GameObject>(reference.RuntimeKey);
                try
                {
                    yield return preview;
                    if (preview.Status != AsyncOperationStatus.Succeeded) continue;
                    var card = preview.Result.GetComponentInChildren<CardPreviewBase>(true);
                    if (!card || !(PreviewFrames?.GetValue(card) is CardTierFrameSO frames)) continue;
                    if (kind == 4)
                    {
                        var interior = PreviewSprite(preview.Result, "EncounterFrame_Interior_TUI");
                        if (interior && !interior.packed)
                            SavePortrait(interior.texture, Path.Combine(output, "encounter-mask.png"), warn);
                    }
                    for (int tier = 0; tier < TierNames.Length; ++tier)
                    {
                        var rarity = frames.GetAssetReferenceByRarity((ETier)tier);
                        if (rarity == null || !rarity.RuntimeKeyIsValid()) continue;
                        var frame = Addressables.LoadAssetAsync<GameObject>(rarity.RuntimeKey);
                        try
                        {
                            yield return frame;
                            if (frame.Status != AsyncOperationStatus.Succeeded) continue;
                            string tag = TierNames[tier];
                            string name = kind == 4 ? "EncounterFrame_" + tag + "_TUI"
                                : $"Card_PreviewFrame_{tag}_{(kind == 3 ? "Skill" : ItemFrameSizes[kind])}_TUI";
                            var face = PreviewSprite(frame.Result, name);
                            if (!face) continue;
                            string key = kind == 4 ? "encounter-frame-" + tier : kind == 3 ? "skill-frame-" + tier
                                : $"item-frame-{kind + 1}-{tier}";
                            SavePortrait(kind >= 3 && !face.packed ? (UnityEngine.Object)face.texture : face,
                                Path.Combine(output, key + ".png"), warn);
                        }
                        finally { Addressables.Release(frame); }
                        yield return null;
                    }
                }
                finally { Addressables.Release(preview); }
            }
            if (!File.Exists(Path.Combine(output, "encounter-mask.png")))
            {
                var mask = Resources.FindObjectsOfTypeAll<Texture2D>()
                    .FirstOrDefault(texture => texture && texture.name == "EncounterFrame_Interior_TUI");
                if (mask) SavePortrait(mask, Path.Combine(output, "encounter-mask.png"), warn);
            }
        }

        private static Sprite PreviewSprite(GameObject prefab, string name)
        {
            return prefab.GetComponentsInChildren<Image>(true).Select(image => image.sprite)
                .Concat(prefab.GetComponentsInChildren<SpriteRenderer>(true).Select(renderer => renderer.sprite))
                .FirstOrDefault(sprite => sprite && sprite.name.StartsWith(name, StringComparison.OrdinalIgnoreCase));
        }

        private static IEnumerator LoadDefaultCarpet(string output, Action<string> warn)
        {
            // The built-in blue carpet's mainImageReference, using its addressable GUID.
            const string key = "22ac71d28dc0fa148aaf52e89c0b0672";
            if (!Addressables.ResourceLocators.Any(locator => locator.Locate(key, typeof(Texture2D), out _)))
                yield break;
            var image = Addressables.LoadAssetAsync<Texture2D>(key);
            try
            {
                yield return image;
                if (image.Status == AsyncOperationStatus.Succeeded)
                    SavePortrait(image.Result, Path.Combine(output, "encounter-carpet.png"), warn, maxSize: 1160);
            }
            finally { Addressables.Release(image); }
        }

        private static IEnumerator LoadEncounterExperienceArt(string output, Action<string> warn)
        {
            var loader = Resources.FindObjectsOfTypeAll<AssetLoader>().FirstOrDefault();
            if (!loader) yield break;
            var reference = loader.GetEncounterPortraitTierFrame(ETier.Gold);
            if (reference == null || !reference.RuntimeKeyIsValid()) yield break;
            var frame = Addressables.LoadAssetAsync<GameObject>(reference.RuntimeKey);
            try
            {
                yield return frame;
                if (frame.Status != AsyncOperationStatus.Succeeded) yield break;
                var renderers = frame.Result.GetComponentsInChildren<SpriteRenderer>(true);
                for (int count = 1; count <= 5; ++count)
                {
                    var bar = renderers.FirstOrDefault(renderer => renderer.name == "Bar_" + count);
                    if (bar && bar.sprite)
                        SavePortrait(bar.sprite, Path.Combine(output, "encounter-xp-bar-" + count + ".png"), warn);
                }
                var pip = renderers.FirstOrDefault(renderer => renderer.name == "Pip_01" && renderer.sprite);
                if (pip) SavePortrait(pip.sprite, Path.Combine(output, "encounter-xp-pip.png"), warn);
            }
            finally { Addressables.Release(frame); }
        }

        private static IEnumerator LoadRewardArt(string output, Action<string> warn)
        {
            var atlas = Resources.FindObjectsOfTypeAll<SpriteAtlas>().FirstOrDefault(value => value.name == "Tooltip_TAtlas");
            AsyncOperationHandle<SpriteAtlas> request = default;
            try
            {
                if (!atlas)
                {
                    IResourceLocation location = null;
                    foreach (string key in new[] { "Tooltip_TAtlas", "Assets/TheBazaar/Art/UI/Tooltip/Tooltip_TAtlas.spriteatlas" })
                    {
                        foreach (var locator in Addressables.ResourceLocators)
                            if (locator.Locate(key, typeof(SpriteAtlas), out var matches) && matches.Count > 0)
                            {
                                location = matches[0];
                                break;
                            }
                        if (location != null) break;
                    }
                    if (location != null)
                    {
                        request = Addressables.LoadAssetAsync<SpriteAtlas>(location);
                        yield return request;
                        if (request.Status == AsyncOperationStatus.Succeeded) atlas = request.Result;
                    }
                }
                SaveRewardArt(output, atlas, warn);
            }
            finally { if (request.IsValid()) Addressables.Release(request); }
        }

        private static void SaveRewardArt(string output, SpriteAtlas atlas, Action<string> warn)
        {
            var keys = new Dictionary<string, string>(RewardArt);
            for (int i = 0; i < TierNames.Length; ++i)
            {
                string tier = TierNames[i];
                keys["Tooltip_" + tier + (i == (int)ETier.Legendary ? "_Frame_Main_TUI" : "_Title_TUI")] =
                    "reward-title-" + i;
                keys["Tooltip_" + tier + "_Frame_Active_TUI"] = "reward-panel-" + i;
                keys["Tooltip_Reward_Level_Frame_" + tier + "_TUI"] = "reward-level-frame-" + i;
            }
            foreach (var sprite in Resources.FindObjectsOfTypeAll<Sprite>())
                if (sprite && keys.TryGetValue(sprite.name, out var key))
                    SavePortrait(sprite, Path.Combine(output, key + ".png"), warn);
            if (!atlas) return;
            foreach (var pair in keys)
            {
                string file = Path.Combine(output, pair.Value + ".png");
                if (File.Exists(file)) continue;
                var sprite = atlas.GetSprite(pair.Key);
                if (!sprite) continue;
                try { SavePortrait(sprite, file, warn); }
                finally { UnityEngine.Object.Destroy(sprite); }
            }
        }

        private static void SaveHealthArt(string output, Action<string> warn)
        {
            // The game colors its neutral fill texture in the health-bar material.
            var healthGreen = new Color32(73, 199, 57, 255);
            var pieces = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase)
            {
                ["HealthBar_TUI"] = "health-fill",
                ["HealthBar_End_TUI"] = "health-end",
                ["HealthBar_Gloss_TUI"] = "health-gloss"
            };
            foreach (var sprite in Resources.FindObjectsOfTypeAll<Sprite>())
                if (sprite && pieces.TryGetValue(sprite.name, out var key))
                    SavePortrait(sprite, Path.Combine(output, key + ".png"), warn,
                        tint: key == "health-fill" ? (Color32?)healthGreen : null);
            foreach (var texture in Resources.FindObjectsOfTypeAll<Texture2D>())
                if (texture && pieces.TryGetValue(texture.name, out var key))
                {
                    var file = Path.Combine(output, key + ".png");
                    if (!File.Exists(file)) SavePortrait(texture, file, warn,
                        tint: key == "health-fill" ? (Color32?)healthGreen : null);
                }
        }

        private static IEnumerator LoadPortrait(string artKey, string file, ECardSize size, bool skill, Action<string> warn)
        {
            var asset = Addressables.LoadAssetAsync<UnityEngine.Object>(artKey);
            AsyncOperationHandle<Material> material = default;
            try
            {
                yield return asset;
                if (asset.Status != AsyncOperationStatus.Succeeded) yield break;
                var art = asset.Result;
                Rect? materialUv = null;
                float previewAspect = 0;
                if (art is CardAssetDataSO card && card.cardMaterialReference != null && card.cardMaterialReference.RuntimeKeyIsValid())
                {
                    material = Addressables.LoadAssetAsync<Material>(card.cardMaterialReference.RuntimeKey);
                    yield return material;
                    if (material.Status == AsyncOperationStatus.Succeeded)
                    {
                        var cardMaterial = material.Result;
                        art = cardMaterial.HasProperty("_MainTex") ? cardMaterial.GetTexture("_MainTex") : cardMaterial.mainTexture;
                        if (!skill)
                        {
                            // CardPreviewItem projects the material's UV area across the size-specific card.
                            // Produce that image once so a square texture does not get cropped a second time.
                            previewAspect = size == ECardSize.Large ? 1.5f : size == ECardSize.Medium ? 1f : .5f;
                            if (cardMaterial.HasProperty("_MainTex"))
                            {
                                Vector2 scale = cardMaterial.GetTextureScale("_MainTex");
                                Vector2 offset = cardMaterial.GetTextureOffset("_MainTex");
                                if (scale.x > 0 && scale.y > 0 && offset.x >= 0 && offset.y >= 0 &&
                                    scale.x + offset.x <= 1.001f && scale.y + offset.y <= 1.001f)
                                    materialUv = new Rect(offset, scale);
                            }
                        }
                    }
                }
                else if (art is EncounterAssetDataSO encounter)
                {
                    art = encounter.portraitTextureReference;
                    SavePortrait(encounter.backgroundTextureReference, Path.ChangeExtension(file, null) + "-bg.png", warn);
                }
                // The item material uses texture alpha as an effect mask. The board
                // shows the complete illustration without that shader effect.
                SavePortrait(art, file, warn, opaque: asset.Result is CardAssetDataSO && !skill,
                    round: skill, previewAspect: previewAspect, uv: materialUv);
            }
            finally
            {
                if (material.IsValid()) Addressables.Release(material);
                if (asset.IsValid()) Addressables.Release(asset);
            }
        }

        private static void SavePortrait(UnityEngine.Object art, string file, Action<string> warn, bool opaque = false,
            bool round = false, Color32? tint = null, float previewAspect = 0, Rect? uv = null, int maxSize = 580)
        {
            try
            {
                if (File.Exists(file)) return;
                Texture texture;
                Rect crop;
                if (art is Sprite sprite && (!sprite.packed || sprite.packingRotation == SpritePackingRotation.None))
                {
                    texture = sprite.texture;
                    crop = sprite.textureRect;
                }
                else if (art is Texture pixels)
                {
                    texture = pixels;
                    crop = uv.HasValue ? new Rect(uv.Value.x * pixels.width, uv.Value.y * pixels.height,
                        uv.Value.width * pixels.width, uv.Value.height * pixels.height)
                        : new Rect(0, 0, pixels.width, pixels.height);
                }
                else return;

                if (round)
                {
                    float side = Mathf.Min(crop.width, crop.height);
                    crop = new Rect(crop.center - Vector2.one * (side / 2f), Vector2.one * side);
                }
                var png = PreviewPixels(texture, crop, round ? 144 : maxSize, opaque, round, tint, previewAspect);
                if (!Directory.Exists(Path.GetDirectoryName(file))) return;
                File.WriteAllBytes(file + ".tmp", png);
                File.Move(file + ".tmp", file);
            }
            catch (Exception error) { warn(Path.GetFileName(file) + ": " + error.Message); }
        }

        private static byte[] PreviewPixels(Texture texture, Rect rect, int maxSize = 96, bool opaque = false,
            bool round = false, Color32? tint = null, float previewAspect = 0)
        {
            float projectedWidth = previewAspect > 0 ? rect.height * previewAspect : rect.width;
            float ratio = Mathf.Min(1, (float)maxSize / Mathf.Max(projectedWidth, rect.height));
            int width = Mathf.Max(1, Mathf.RoundToInt(projectedWidth * ratio));
            int height = Mathf.Max(1, Mathf.RoundToInt(rect.height * ratio));
            var previous = RenderTexture.active;
            var render = RenderTexture.GetTemporary(width, height, 0, RenderTextureFormat.ARGB32);
            Texture2D image = null;
            try
            {
                Graphics.Blit(texture, render, new Vector2(rect.width / texture.width, rect.height / texture.height),
                    new Vector2(rect.x / texture.width, rect.y / texture.height));
                RenderTexture.active = render;
                image = new Texture2D(width, height, opaque ? TextureFormat.RGB24 : TextureFormat.RGBA32, false);
                image.ReadPixels(new Rect(0, 0, width, height), 0, 0, false);
                if (tint.HasValue)
                {
                    var color = tint.Value;
                    var pixels = image.GetPixels32();
                    for (int i = 0; i < pixels.Length; ++i)
                    {
                        pixels[i].r = (byte)(pixels[i].r * color.r / 255);
                        pixels[i].g = (byte)(pixels[i].g * color.g / 255);
                        pixels[i].b = (byte)(pixels[i].b * color.b / 255);
                    }
                    image.SetPixels32(pixels);
                }
                if (round)
                {
                    var colors = image.GetPixels32();
                    float radius = width / 2f;
                    for (int y = 0; y < height; ++y)
                    for (int x = 0; x < width; ++x)
                    {
                        float dx = x + .5f - radius;
                        float dy = y + .5f - radius;
                        int position = y * width + x;
                        colors[position].a = (byte)Mathf.RoundToInt(colors[position].a *
                            Mathf.Clamp01(radius - Mathf.Sqrt(dx * dx + dy * dy) + .5f));
                    }
                    image.SetPixels32(colors);
                }
                return image.EncodeToPNG();
            }
            finally
            {
                RenderTexture.active = previous;
                RenderTexture.ReleaseTemporary(render);
                if (image) UnityEngine.Object.Destroy(image);
            }
        }
    }
}
