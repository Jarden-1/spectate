using System;
using System.Collections;
using System.Collections.Generic;
using System.IO;
using HarmonyLib;
using TheBazaar.UI.Tooltips;
using TMPro;
using UnityEngine;
using UnityEngine.U2D;
using UnityEngine.UI;

namespace BazzarSpectate
{
    internal static class NativeCardArt
    {
        private static readonly Dictionary<string, string> IconKeys = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase)
        {
            ["Ammo"] = "ammo", ["Burn"] = "burn", ["Charge"] = "charge", ["Cooldown"] = "cooldown",
            ["CritChance"] = "crit", ["Damage"] = "damage", ["Flying"] = "flying", ["Freeze"] = "freeze",
            ["Haste"] = "haste", ["Heal"] = "heal", ["Health"] = "heal", ["MaxHPHeart"] = "health",
            ["Multicast"] = "multicast", ["Poison"] = "poison", ["Rage"] = "rage", ["Regen"] = "regen",
            ["Reload"] = "reload", ["Shield"] = "shield", ["Slow"] = "slow", ["Slowness"] = "slow"
        };

        private static readonly Dictionary<string, string> HeroKeys = new Dictionary<string, string>
        {
            ["DOO"] = "dooley", ["JUL"] = "jules", ["KAR"] = "karnok", ["MAK"] = "mak",
            ["PYG"] = "pygmalien", ["STE"] = "stelle", ["DRA"] = "thedragons", ["VAN"] = "vanessa"
        };
        private static readonly System.Reflection.FieldInfo ClockBackground =
            AccessTools.Field(typeof(TooltipClockController), "ClockBackground");

        internal static IEnumerator Load(string output, Action<string> warn)
        {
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

            foreach (var hero in HeroKeys)
            {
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

        private static byte[] PreviewPixels(Texture texture, Rect rect)
        {
            float ratio = Mathf.Min(1, 96f / Mathf.Max(rect.width, rect.height));
            int width = Mathf.Max(1, Mathf.RoundToInt(rect.width * ratio));
            int height = Mathf.Max(1, Mathf.RoundToInt(rect.height * ratio));
            var previous = RenderTexture.active;
            var render = RenderTexture.GetTemporary(width, height, 0, RenderTextureFormat.ARGB32);
            Texture2D image = null;
            try
            {
                Graphics.Blit(texture, render, new Vector2(rect.width / texture.width, rect.height / texture.height),
                    new Vector2(rect.x / texture.width, rect.y / texture.height));
                RenderTexture.active = render;
                image = new Texture2D(width, height, TextureFormat.RGBA32, false);
                image.ReadPixels(new Rect(0, 0, width, height), 0, 0, false);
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
