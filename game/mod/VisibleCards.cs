using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using BazaarGameClient.Domain.Models.Cards;
using BazaarGameClient.Domain.Tooltips;
using BazaarGameShared.Domain.Cards.Interfaces;
using BazaarGameShared.Domain.Core.Types;
using BazaarGameShared.Domain.Values;
using Newtonsoft.Json;
using TheBazaar;
using TheBazaar.Tooltips;
using TheBazaar.Utilities;
using UnityEngine;

namespace BazzarSpectate
{
    internal static class VisibleCards
    {
        private static readonly Regex Markup = new Regex("<[^<>]{1,180}>", RegexOptions.Compiled);
        private static readonly Regex Number = new Regex(@"[+-]?\d+(?:[.,]\d+)?%?", RegexOptions.Compiled);
        private static readonly double CounterToMilliseconds = CounterScale();
        private static readonly ConditionalWeakTable<Card, CachedPreview> CachedPreviews = new ConditionalWeakTable<Card, CachedPreview>();

        [DllImport("kernel32.dll")]
        private static extern bool QueryPerformanceCounter(out long counter);

        [DllImport("kernel32.dll")]
        private static extern bool QueryPerformanceFrequency(out long frequency);

        [Serializable]
        internal sealed class Snapshot
        {
            public long frame;
            public Entry[] cards;
        }

        [Serializable]
        internal sealed class Entry
        {
            public string id, name, details;
            public int tier;
            public float[] rect;
            [JsonProperty(NullValueHandling = NullValueHandling.Ignore)]
            public string subtitle;
            [JsonProperty(NullValueHandling = NullValueHandling.Ignore)]
            public UpgradeRow[] upgrades;
            [JsonProperty(NullValueHandling = NullValueHandling.Ignore)]
            public EnchantRow[] enchantments;
            [JsonProperty(NullValueHandling = NullValueHandling.Ignore)]
            public string[] types, heroes;
            [JsonProperty(NullValueHandling = NullValueHandling.Ignore)]
            public string size, cooldown;
        }

        [Serializable]
        internal sealed class UpgradeRow
        {
            public string before, after;
            public int[] tiers;
            public string[] values;
        }

        [Serializable]
        internal sealed class EnchantRow
        {
            public string name, effect;
            [JsonProperty(DefaultValueHandling = DefaultValueHandling.Ignore)]
            public bool current;
        }

        private sealed class CachedPreview
        {
            public ETier tier;
            public EEnchantmentType? enchantment;
            public int attributesHash;
            public UpgradeRow[] rows;
            public EnchantRow[] enchantments;
            public string[] types, heroes;
            public string size;
        }

        private sealed class TierText
        {
            public int tier;
            public string[] lines;
            public string cooldown;
        }

        internal static Snapshot Read()
        {
            // Unity's Mono stopwatch has a process-local epoch. Window capture and
            // the Qt player use the Windows performance counter's shared epoch.
            QueryPerformanceCounter(out long counter);
            long stamp = (long)(counter * CounterToMilliseconds);
            var camera = Camera.main;
            var result = new List<Entry>();
            if (camera == null || Screen.width < 1 || Screen.height < 1)
                return new Snapshot { frame = stamp, cards = result.ToArray() };
            int previewWork = 2;
            int previewBytes = 9500;
            foreach (var view in UnityEngine.Object.FindObjectsByType<ItemController>(FindObjectsSortMode.None))
            {
                if (!view.isActiveAndEnabled || !view.IsCardVisible || !view.BoxCollider ||
                    view.CardData == null ||
                    (camera.cullingMask & (1 << view.gameObject.layer)) == 0) continue;
                var bounds = ScreenBounds(view.BoxCollider, camera);
                if (bounds.width <= .003f || bounds.height <= .006f) continue;
                var tooltip = view.CurrentTooltipData as CardTooltipData ??
                    CardTooltipData.CreateCardTooltipData(view.CardData);
                if (tooltip == null || tooltip.CardInstance == null) continue;
                string title = Plain(tooltip.GetTitle(), 100);
                if (title.Length == 0) continue;
                string subtitle = Plain(tooltip.CardTemplate.Localization?.Title?.Text, 100);
                var preview = ReadPreview(tooltip, ref previewWork);
                var rows = preview?.rows;
                var enchantments = preview?.enchantments;
                if (rows != null || enchantments != null)
                {
                    int bytes = Encoding.UTF8.GetByteCount(JsonConvert.SerializeObject(new { rows, enchantments })) + 16;
                    if (bytes > previewBytes) { rows = null; enchantments = null; }
                    else previewBytes -= bytes;
                }
                result.Add(new Entry
                {
                    id = view.CardData.TemplateId.ToString("N") + "_" + view.GetInstanceID(),
                    name = title,
                    details = Plain(string.Join("\n", ReadEffects(tooltip)), 500),
                    tier = Mathf.Clamp((int)view.CardData.Tier, 0, 5),
                    rect = new[] { bounds.x, bounds.y, bounds.width, bounds.height },
                    subtitle = subtitle.Length > 0 && title != subtitle ? subtitle : null,
                    upgrades = rows,
                    enchantments = enchantments,
                    types = preview?.types,
                    heroes = preview?.heroes,
                    size = preview?.size,
                    cooldown = ReadCooldown(tooltip)
                });
                if (result.Count >= 28) break;
            }
            return new Snapshot { frame = stamp, cards = result.ToArray() };
        }

        private static string[] ReadEffects(CardTooltipData tooltip)
        {
            var active = tooltip.GetActiveAbilityTooltipBlock();
            var lines = new List<string>();
            if (active != null)
            {
                try { foreach (var segment in active) lines.Add(Plain(segment.Text, 500)); }
                finally { active.ReturnTooltipSegments(); }
            }
            var passive = tooltip.GetPassiveTooltipBlock(tooltip.CardInstance).Item1;
            if (passive != null)
            {
                try { lines.Add(Plain(passive.ToString(), 500)); }
                finally { passive.ReturnStringBuilder(); }
            }
            if (lines.Count == 0) lines.Add(Plain(tooltip.GetCardDescription().Item1, 500));
            return string.Join("\n", lines).Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries)
                .Select(line => line.Trim()).Where(line => line.Length > 0).ToArray();
        }

        private static CachedPreview ReadPreview(CardTooltipData source, ref int work)
        {
            var card = source.CardInstance;
            var item = card as ItemCard;
            int attributesHash = card.Attributes == null ? 0 : card.Attributes.Aggregate(0,
                (hash, attribute) => hash ^ ((int)attribute.Key * 397 + attribute.Value));
            if (CachedPreviews.TryGetValue(card, out var cached) && cached.tier == card.Tier &&
                cached.enchantment == item?.Enchantment && cached.attributesHash == attributesHash) return cached;
            if (work <= 0) return null;
            --work;
            var preview = new CachedPreview { tier = card.Tier, enchantment = item?.Enchantment, attributesHash = attributesHash };
            if (source.CardTemplate is IHasTierData tierData) preview.rows = ReadUpgrades(source, tierData);
            if (item != null)
            {
                preview.size = Localize(item.Size.ToString());
                preview.types = item.Tags.Select(tag => Localize(tag.ToString())).Where(tag => tag.Length > 0).Take(6).ToArray();
                preview.heroes = item.Heroes.Select(hero => Localize(hero.ToString())).Where(hero => hero.Length > 0).Take(4).ToArray();
                preview.enchantments = ReadEnchants(item);
            }
            CachedPreviews.Remove(card);
            CachedPreviews.Add(card, preview);
            return preview;
        }

        private static UpgradeRow[] ReadUpgrades(CardTooltipData source, IHasTierData tierData)
        {
            UpgradeRow[] rows = null;
            try
            {
                var card = source.CardInstance;
                var variants = new List<TierText>();
                foreach (var tier in tierData.Tiers.Keys.Where(tier => tier >= source.CardTemplate.StartingTier).OrderBy(tier => tier))
                {
                    var variant = card.CreateCopy();
                    variant.Tier = tier;
                    variant.Template = source.CardTemplate;
                    variant.Attributes = TheBazaar.CardExtensions.BuildAttributeDictionaryForTier(card, source.CardTemplate, tier);
                    var tooltip = new CardTooltipData(variant, source.CardTemplate);
                    variants.Add(new TierText
                    {
                        tier = (int)tier,
                        lines = ReadEffects(tooltip),
                        cooldown = ReadCooldown(tooltip)
                    });
                }
                if (variants.Count > 1) rows = Compare(variants);
            }
            catch (Exception) { /* An unavailable preview must not block the live tooltip. */ }
            return rows;
        }

        private static string ReadCooldown(CardTooltipData tooltip)
        {
            float? cooldown = tooltip.GetCurrentAttributeValue(ECardAttributeType.CooldownMax);
            return cooldown > 0 ? cooldown.Value.ToString("0.##", CultureInfo.InvariantCulture) : null;
        }

        private static EnchantRow[] ReadEnchants(ItemCard item)
        {
            var enchantments = item.GetEnchantments();
            if (enchantments == null || enchantments.Count == 0) return null;
            var rows = new List<EnchantRow>();
            foreach (var pair in enchantments.OrderByDescending(pair => pair.Key == item.Enchantment).ThenBy(pair => pair.Key))
            {
                var enchantment = pair.Value;
                var tooltips = enchantment.Localization?.Tooltips;
                if (tooltips == null || tooltips.Count == 0) continue;
                try
                {
                    var variant = (ItemCard)item.CreateCopy();
                    variant.Enchantment = pair.Key;
                    variant.Attributes = new Dictionary<ECardAttributeType, int>(item.Attributes);
                    if (enchantment.Attributes != null)
                        foreach (var attribute in enchantment.Attributes) variant.Attributes[attribute.Key] = attribute.Value;
                    var context = new TooltipContext(variant, variant.Template, new ValueContext(Data.Run, variant));
                    var effects = new StringBuilder();
                    foreach (var tooltip in tooltips)
                    {
                        if (tooltip?.Content == null) continue;
                        var builder = TooltipBuilder.Create(context, tooltip.Content.GetLocalizedText());
                        if (effects.Length > 0) effects.Append(' ');
                        foreach (var component in builder.Components)
                        {
                            if (component is ITooltipToken token && token.ReferencedAttribute.HasValue &&
                                token.ReferencedAttribute.Value.RequiresConversionToSeconds())
                                effects.Append(TooltipExtensions.MillisecondsToSeconds(token.Resolve().GetValueOrDefault())
                                    .ToString("0.##", CultureInfo.InvariantCulture));
                            else effects.Append(component.Render());
                        }
                    }
                    var effect = Plain(effects.ToString(), 155);
                    if (effect.Length > 0)
                        rows.Add(new EnchantRow { name = Localize(pair.Key.ToString()), effect = effect, current = pair.Key == item.Enchantment });
                }
                catch (Exception) { /* Try the other enchantments if a game's effect cannot be rendered. */ }
            }
            return rows.Count > 0 ? rows.ToArray() : null;
        }

        private static string Localize(string key)
        {
            try { return Plain(new LocalizableText(key).GetLocalizedText(), 40); }
            catch (Exception) { return key; }
        }

        private static UpgradeRow[] Compare(List<TierText> variants)
        {
            var rows = new List<UpgradeRow>();
            int[] tiers = variants.Select(variant => variant.tier).ToArray();
            var cooldowns = variants.Select(variant => variant.cooldown).ToArray();
            if (cooldowns.All(value => value != null) && cooldowns.Distinct().Count() > 1)
                rows.Add(new UpgradeRow { before = "冷却 ", after = " 秒", values = cooldowns, tiers = tiers });

            var keys = variants.SelectMany(variant => variant.lines).Select(EffectKey).Distinct();
            foreach (string key in keys)
            {
                if (rows.Count >= 6) break;
                string[][] matches = variants.Select(variant => variant.lines.Where(line => EffectKey(line) == key).ToArray()).ToArray();
                if (matches.Any(lines => lines.Length > 1)) continue;
                var linesByTier = matches.Select(lines => lines.FirstOrDefault()).ToArray();
                if (linesByTier.Distinct().Count() == 1) continue;
                if (linesByTier.All(line => line != null) && TryMergeNumbers(linesByTier, tiers, out var row))
                {
                    rows.Add(row);
                    continue;
                }
                foreach (string effect in linesByTier.Where(line => line != null).Distinct())
                {
                    if (rows.Count >= 6) break;
                    rows.Add(new UpgradeRow
                    {
                        before = Plain(effect, 125),
                        tiers = tiers.Where((tier, i) => linesByTier[i] == effect).ToArray()
                    });
                }
            }
            return rows.Count > 0 ? rows.ToArray() : null;
        }

        private static string EffectKey(string line) => Number.Replace(line, "#");

        private static bool TryMergeNumbers(string[] lines, int[] tiers, out UpgradeRow row)
        {
            row = null;
            var numbers = lines.Select(line => Number.Matches(line).Cast<Match>().ToArray()).ToArray();
            if (numbers.Any(matches => matches.Length != numbers[0].Length)) return false;
            var changed = Enumerable.Range(0, numbers[0].Length)
                .Where(slot => numbers.Select(matches => matches[slot].Value).Distinct().Count() > 1).ToArray();
            if (changed.Length != 1 || lines[0].Length > 125) return false;
            int index = changed[0];
            var span = numbers[0][index];
            row = new UpgradeRow
            {
                before = lines[0].Substring(0, span.Index),
                after = lines[0].Substring(span.Index + span.Length),
                tiers = tiers,
                values = numbers.Select(matches => matches[index].Value).ToArray()
            };
            return true;
        }

        private static double CounterScale()
        {
            QueryPerformanceFrequency(out long frequency);
            return 1000d / frequency;
        }

        private static Rect ScreenBounds(BoxCollider box, Camera camera)
        {
            var half = box.size * .5f;
            Vector2 min = new Vector2(1, 1), max = Vector2.zero;
            for (int corner = 0; corner < 8; ++corner)
            {
                var local = box.center + new Vector3((corner & 1) == 0 ? -half.x : half.x,
                    (corner & 2) == 0 ? -half.y : half.y, (corner & 4) == 0 ? -half.z : half.z);
                var world = box.transform.TransformPoint(local);
                var point = camera.WorldToScreenPoint(world);
                if (point.z <= camera.nearClipPlane) return default;
                var normalized = new Vector2(point.x / Screen.width, 1 - point.y / Screen.height);
                min = Vector2.Min(min, normalized);
                max = Vector2.Max(max, normalized);
            }
            return Rect.MinMaxRect(Mathf.Clamp01(min.x), Mathf.Clamp01(min.y),
                Mathf.Clamp01(max.x), Mathf.Clamp01(max.y));
        }

        private static string Plain(string text, int limit)
        {
            if (string.IsNullOrEmpty(text)) return "";
            string value = Markup.Replace(text.Replace("<br>", "\n"), "").Trim();
            if (value.Length <= limit) return value;
            int length = char.IsHighSurrogate(value[limit - 1]) ? limit - 1 : limit;
            return value.Substring(0, length);
        }
    }
}
