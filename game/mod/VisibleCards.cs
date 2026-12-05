using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading.Tasks;
using BazaarGameClient.Domain.Models.Cards;
using BazaarGameClient.Domain.Tooltips;
using BazaarGameShared.Domain.Cards;
using BazaarGameShared.Domain.Cards.Encounter.Combat;
using BazaarGameShared.Domain.Cards.Interfaces;
using BazaarGameShared.Domain.Cards.Item;
using BazaarGameShared.Domain.Core.Types;
using BazaarGameShared.Domain.Values;
using Newtonsoft.Json;
using TheBazaar;
using TheBazaar.DataManagement.Json;
using TheBazaar.Tooltips;
using TheBazaar.Utilities;
using UnityEngine;

namespace BazzarSpectate
{
    internal static class VisibleCards
    {
        private static readonly Regex Markup = new Regex("<[^<>]{1,180}>", RegexOptions.Compiled);
        private static readonly Regex TooltipTags = new Regex(
            @"^</color>$|^<color=#[0-9a-f]{6}>$|^<sprite\s+name\s*=\s*[""']?[a-z0-9_-]{1,48}[""']?\s*/?>$",
            RegexOptions.Compiled | RegexOptions.IgnoreCase);
        private static readonly double CounterToMilliseconds = CounterScale();
        private static readonly ConditionalWeakTable<Card, CachedPreview> CachedPreviews = new ConditionalWeakTable<Card, CachedPreview>();
        private static readonly ConditionalWeakTable<Card, MonsterCard[]> MonsterLineups = new ConditionalWeakTable<Card, MonsterCard[]>();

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
            public string active, passive, cooldownComparison;
            [JsonProperty(NullValueHandling = NullValueHandling.Ignore)]
            public EnchantRow[] enchantments;
            [JsonProperty(NullValueHandling = NullValueHandling.Ignore)]
            public string[] types, heroes, heroKeys;
            [JsonProperty(NullValueHandling = NullValueHandling.Ignore)]
            public string size, cooldown;
            [JsonProperty(NullValueHandling = NullValueHandling.Ignore)]
            public string kind;
            [JsonProperty(NullValueHandling = NullValueHandling.Ignore)]
            public MonsterCard[] lineup;
            [JsonProperty(NullValueHandling = NullValueHandling.Ignore)]
            public string artId;
            [JsonProperty(DefaultValueHandling = DefaultValueHandling.Ignore)]
            public int level, gold, experience, health;
        }

        [Serializable]
        internal sealed class MonsterCard
        {
            public string name, details, artId;
            public int tier, span;
            [JsonProperty(NullValueHandling = NullValueHandling.Ignore)]
            public string subtitle, active, passive, size, cooldown;
            [JsonProperty(NullValueHandling = NullValueHandling.Ignore)]
            public string[] types, heroes, heroKeys;
            [JsonProperty(DefaultValueHandling = DefaultValueHandling.Ignore)]
            public bool skill;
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
            public List<TierText> variants;
            public EnchantRow[] enchantments;
            public string[] types, heroes, heroKeys;
            public string size;
        }

        private sealed class TierText
        {
            public int tier;
            public Effects effects;
            public string cooldown;
        }

        private sealed class Effects
        {
            public string[] active;
            public string[] passive;
        }

        private static string Kind(CardController view)
        {
            if (view is ItemController) return "item";
            if (view is SkillController) return "skill";
            if (view is EncounterController encounter && !encounter.IsHeroPortrait)
                return view.CardData?.Type == ECardType.CombatEncounter ? "monster" : "event";
            return null;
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
            int richBudget = 10500;
            int enchantBudget = 9500;
            foreach (var view in UnityEngine.Object.FindObjectsByType<CardController>(FindObjectsSortMode.None))
            {
                if (!view.isActiveAndEnabled || !view.IsCardVisible || !view.BoxCollider ||
                    view.CardData == null ||
                    (camera.cullingMask & (1 << view.gameObject.layer)) == 0) continue;
                string kind = Kind(view);
                if (kind == null) continue;
                var bounds = ScreenBounds(view.BoxCollider, camera);
                if (bounds.width <= .003f || bounds.height <= .006f) continue;
                var tooltip = view.CurrentTooltipData as CardTooltipData ??
                    CardTooltipData.CreateCardTooltipData(view.CardData);
                if (tooltip == null || tooltip.CardInstance == null) continue;
                string title = Plain(tooltip.GetTitle(), 100);
                if (title.Length == 0) continue;
                string subtitle = Plain(tooltip.CardTemplate.Localization?.Title?.Text, 100);
                var entry = new Entry
                {
                    id = view.CardData.TemplateId.ToString("N") + "_" + view.GetInstanceID(),
                    name = title,
                    tier = Mathf.Clamp((int)view.CardData.Tier, 0, 5),
                    rect = new[] { bounds.x, bounds.y, bounds.width, bounds.height },
                    subtitle = subtitle.Length > 0 && title != subtitle ? subtitle : null,
                    kind = kind
                };
                if (kind == "monster" || kind == "event")
                {
                    ReadEncounter(tooltip, entry);
                    result.Add(entry);
                    if (result.Count >= 28) break;
                    continue;
                }
                var preview = ReadPreview(tooltip, ref previewWork);
                var live = ReadEffects(tooltip);
                var variants = preview?.variants;
                string activeText = Compare(live.active, variants, effect => effect.active);
                string passiveText = Compare(live.passive, variants, effect => effect.passive);
                string cooldown = FormatCooldown(tooltip.GetCurrentAttributeValue(ECardAttributeType.CooldownMax));
                string cooldownComparison = cooldown == null || variants == null ? null : TierTooltipText.MergeCooldown(
                    variants.Select(stage => stage.cooldown).ToArray(), variants.Select(stage => stage.tier).ToArray());
                var enchantments = preview?.enchantments;
                int richBytes = Encoding.UTF8.GetByteCount(activeText ?? "") + Encoding.UTF8.GetByteCount(passiveText ?? "")
                    + Encoding.UTF8.GetByteCount(cooldownComparison ?? "") + 60;
                if (richBytes <= richBudget) richBudget -= richBytes;
                else activeText = passiveText = cooldownComparison = null;
                if (enchantments != null)
                {
                    int bytes = Encoding.UTF8.GetByteCount(JsonConvert.SerializeObject(enchantments)) + 20;
                    if (bytes > enchantBudget) enchantments = null;
                    else enchantBudget -= bytes;
                }
                entry.details = Plain(string.Join("\n", live.active.Concat(live.passive)), 500);
                entry.active = activeText;
                entry.passive = passiveText;
                entry.cooldownComparison = cooldownComparison;
                entry.enchantments = enchantments;
                entry.types = preview?.types;
                entry.heroes = preview?.heroes;
                entry.heroKeys = preview?.heroKeys;
                entry.size = preview?.size;
                entry.cooldown = cooldown;
                result.Add(entry);
                if (result.Count >= 28) break;
            }
            foreach (var skill in UnityEngine.Object.FindObjectsByType<SkillProxyRenderer>(FindObjectsSortMode.None))
            {
                if (result.Count >= 28) break;
                if (!skill.isActiveAndEnabled || skill.Card == null ||
                    (camera.cullingMask & (1 << skill.gameObject.layer)) == 0) continue;
                var box = skill.GetComponentInChildren<BoxCollider>();
                var renderer = skill.GetComponentInChildren<MeshRenderer>();
                Rect bounds = box && box.enabled ? ScreenBounds(box, camera) :
                    renderer && renderer.enabled ? ScreenBounds(renderer.bounds, camera) : default;
                if (bounds.width <= .003f || bounds.height <= .006f) continue;
                var tooltip = skill.TooltipData as CardTooltipData ?? CardTooltipData.CreateCardTooltipData(skill.Card);
                if (tooltip == null) continue;
                var name = Plain(tooltip.GetTitle(), 100);
                if (name.Length == 0) continue;
                var effects = ReadEffects(tooltip);
                var heroKeys = ReadHeroKeys(skill.Card);
                var subtitle = Plain(tooltip.CardTemplate?.Localization?.Title?.Text, 100);
                result.Insert(0, new Entry
                {
                    id = skill.Card.TemplateId.ToString("N") + "_" + skill.GetInstanceID(),
                    name = name, subtitle = subtitle != name && subtitle.Length > 0 ? subtitle : null, kind = "skill",
                    tier = Mathf.Clamp((int)skill.Tier, 0, 5),
                    rect = new[] { bounds.x, bounds.y, bounds.width, bounds.height },
                    active = string.Join("\n", effects.active), passive = string.Join("\n", effects.passive),
                    details = Plain(string.Join("\n", effects.active.Concat(effects.passive)), 500),
                    heroes = heroKeys?.Select(Localize).ToArray(), heroKeys = heroKeys
                });
            }
            return new Snapshot { frame = stamp, cards = result.OrderBy(card =>
                card.kind == "skill" || card.kind == "item" ? 0 : 1).ToArray() };
        }

        private static void ReadEncounter(CardTooltipData tooltip, Entry entry)
        {
            entry.details = Plain(tooltip.GetCardDescription().Item1, 500);
            if (entry.kind != "monster") return;
            entry.artId = tooltip.CardInstance.TemplateId.ToString("N");
            entry.level = Convert.ToInt32(tooltip.GetPVEEncounterLevel());
            if (tooltip.CardTemplate is TCardEncounterCombat combat)
            {
                entry.gold = Convert.ToInt32(combat.RewardCombatGold);
                entry.experience = Convert.ToInt32(combat.RewardCombatXp);
            }
            var player = tooltip.Monster?.Player;
            if (player == null || !Data.IsManagerCreated()) return;
            if (player.Attributes != null && player.Attributes.TryGetValue(EPlayerAttributeType.HealthMax, out var health))
                entry.health = Convert.ToInt32(health);
            if (MonsterLineups.TryGetValue(tooltip.CardInstance, out var known))
            {
                entry.lineup = known;
                return;
            }
            object source = Data.GetStatic();
            if (source is Task<JsonGameDataManager> pending)
                source = pending.Status == TaskStatus.RanToCompletion ? pending.Result : null;
            if (!(source is JsonGameDataManager catalog)) return;

            var lineup = new List<MonsterCard>();
            void Add(TCardInstance instance, bool skill)
            {
                var template = catalog.GetCardById(instance.TemplateId);
                if (template == null) return;
                var face = new MonsterCard
                {
                    name = Plain(template.Localization?.Title?.Text, 100), details = "",
                    artId = instance.TemplateId.ToString("N"), tier = Mathf.Clamp((int)instance.Tier, 0, 5),
                    span = template.Size == ECardSize.Large ? 3 : template.Size == ECardSize.Medium ? 2 : 1, skill = skill
                };
                try
                {
                    var card = Data.GetCard(instance.InstanceId);
                    if (card?.Template == null)
                    {
                        // Match CardPreviewBase: seed starting-tier attributes, then apply the
                        // encounter card's tier and enchantment on a local copy.
                        card = DTOUtils.CreateCard(instance.TemplateId.ToString(), template.Type);
                        card.Template = template;
                        card.Size = template.Size;
                        card.Tags = template.Tags;
                        card.Attributes = instance.Attributes == null ? new Dictionary<ECardAttributeType, int>()
                            : new Dictionary<ECardAttributeType, int>(instance.Attributes);
                        if (template is IHasTierData tierData)
                            foreach (var stage in tierData.Tiers.Where(stage => stage.Key <= template.StartingTier).OrderBy(stage => stage.Key))
                                foreach (var attribute in stage.Value.Attributes) card.Attributes[attribute.Key] = attribute.Value;
                        card.Tier = instance.Tier;
                        var attributes = TheBazaar.CardExtensions.BuildAttributeDictionaryForTier(card, template, instance.Tier);
                        if (card is ItemCard item && template is TCardItem itemTemplate && instance is TCardInstanceItem encounterItem)
                            TheBazaar.CardExtensions.ApplyPreviewEnchantment(itemTemplate, item, attributes, encounterItem.EnchantmentType);
                        card.Attributes = attributes;
                    }
                    var tooltipData = new CardTooltipData(card, template);
                    var translated = Plain(tooltipData.GetTitle(), 100);
                    if (translated.Length > 0 && translated != face.name)
                    {
                        if (face.name.Length > 0) face.subtitle = face.name;
                        face.name = translated;
                    }
                    face.heroKeys = template.Heroes?.Select(hero => hero.ToString()).Take(4).ToArray();
                    face.heroes = face.heroKeys?.Select(Localize).Where(label => label.Length > 0).ToArray();
                    if (!skill)
                    {
                        face.size = Localize(template.Size.ToString());
                        face.types = template.Tags?.Select(tag => Localize(tag.ToString())).Where(label => label.Length > 0).Take(6).ToArray();
                        face.cooldown = FormatCooldown(tooltipData.GetCurrentAttributeValue(ECardAttributeType.CooldownMax));
                    }
                    var effects = ReadEffects(tooltipData);
                    face.active = MonsterEffectBlock(effects.active);
                    face.passive = MonsterEffectBlock(effects.passive);
                    face.details = Plain(string.Join("\n", effects.active.Concat(effects.passive)), 180);
                }
                catch (Exception) { /* The lineup can still display the known card art and tier. */ }
                if (face.name.Length > 0) lineup.Add(face);
            }
            if (player.Hand?.Items != null) foreach (var item in player.Hand.Items.Take(10)) Add(item, false);
            if (player.Skills != null) foreach (var skill in player.Skills.Take(10)) Add(skill, true);
            if (lineup.Count > 0)
            {
                entry.lineup = lineup.ToArray();
                MonsterLineups.Add(tooltip.CardInstance, entry.lineup);
            }
        }

        private static string MonsterEffectBlock(string[] lines)
        {
            if (lines.Length == 0) return null;
            var block = string.Join("\n", lines.Take(6));
            return block.Length <= 460 ? block : Plain(block, 460);
        }

        private static Effects ReadEffects(CardTooltipData tooltip)
        {
            var active = tooltip.GetActiveAbilityTooltipBlock();
            string[] activeLines = Array.Empty<string>();
            if (active != null)
            {
                try { activeLines = active.SelectMany(segment => SplitEffect(segment.Text)).Take(8).ToArray(); }
                finally { active.ReturnTooltipSegments(); }
            }
            var passive = tooltip.GetPassiveTooltipBlock(tooltip.CardInstance).Item1;
            string[] passiveLines = Array.Empty<string>();
            if (passive != null)
            {
                try { passiveLines = SplitEffect(passive.ToString()).Take(8).ToArray(); }
                finally { passive.ReturnStringBuilder(); }
            }
            if (activeLines.Length == 0 && passiveLines.Length == 0)
                passiveLines = SplitEffect(tooltip.GetCardDescription().Item1).Take(8).ToArray();
            return new Effects { active = activeLines, passive = passiveLines };
        }

        private static IEnumerable<string> SplitEffect(string text)
        {
            string rich = Markup.Replace((text ?? "").Replace("<br>", "\n"),
                tag => TooltipTags.IsMatch(tag.Value) ? tag.Value : "");
            return rich.Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries)
                .Select(line => line.Length <= 420 ? line.Trim() : Plain(line, 420)).Where(line => line.Length > 0);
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
            if (source.CardTemplate is IHasTierData tierData) preview.variants = ReadUpgrades(source, tierData);
            preview.heroKeys = ReadHeroKeys(card);
            preview.heroes = preview.heroKeys?.Select(Localize).Where(hero => hero.Length > 0).ToArray();
            if (item != null)
            {
                preview.size = Localize(item.Size.ToString());
                preview.types = item.Tags.Select(tag => Localize(tag.ToString())).Where(tag => tag.Length > 0).Take(6).ToArray();
                preview.enchantments = ReadEnchants(item);
            }
            CachedPreviews.Remove(card);
            CachedPreviews.Add(card, preview);
            return preview;
        }

        private static string[] ReadHeroKeys(Card card)
        {
            var heroes = card.Heroes?.Select(hero => hero.ToString()).Take(4).ToArray();
            return card.Type == ECardType.Skill && heroes?.Length != 1 ? null : heroes;
        }

        private static List<TierText> ReadUpgrades(CardTooltipData source, IHasTierData tierData)
        {
            try
            {
                var card = source.CardInstance;
                var variants = new List<TierText>();
                float? currentCooldown = source.GetCurrentAttributeValue(ECardAttributeType.CooldownMax);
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
                        effects = ReadEffects(tooltip),
                        cooldown = FormatCooldown(tier == card.Tier ? currentCooldown : currentCooldown > 0
                            ? source.GetBaseValueFromCardTemplate(ECardAttributeType.CooldownMax, tier, currentCooldown.Value, card.Tier)
                            : null)
                    });
                }
                return variants.Count > 0 ? variants : null;
            }
            catch (Exception) { /* An unavailable preview must not block the live tooltip. */ }
            return null;
        }

        private static string FormatCooldown(float? cooldown) => cooldown > 0 && !float.IsInfinity(cooldown.Value)
            ? cooldown.Value.ToString("F1", CultureInfo.InvariantCulture) : null;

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

        private static string Compare(string[] live, List<TierText> variants, Func<Effects, string[]> section)
        {
            if (variants == null || variants.Count < 2) return string.Join("\n", live);
            var stages = variants.Select(stage => section(stage.effects)).ToArray();
            var keys = live.Concat(stages.SelectMany(lines => lines)).Select(TierTooltipText.Skeleton).Distinct();
            var result = new List<string>();
            foreach (string key in keys)
            {
                var current = live.Where(line => TierTooltipText.Skeleton(line) == key).ToArray();
                var matches = stages.Select(lines => lines.Where(line => TierTooltipText.Skeleton(line) == key).ToArray()).ToArray();
                if (current.Length > 1 || matches.Any(lines => lines.Length > 1))
                {
                    result.AddRange(current);
                    continue;
                }
                var values = matches.Select(lines => lines.FirstOrDefault()).ToArray();
                var tiers = variants.Where((stage, index) => values[index] != null).Select(stage => stage.tier).ToArray();
                var available = values.Where(value => value != null).ToArray();
                string fallback = current.FirstOrDefault() ?? available.FirstOrDefault();
                if (fallback == null) continue;
                string merged = available.Distinct().Skip(1).Any()
                    ? TierTooltipText.Merge(available, tiers, fallback) : fallback;
                if (current.Length == 0 && tiers.Length > 0 && tiers.Length < variants.Count)
                {
                    var labels = tiers.Where(tier => tier >= 0 && tier < TierTooltipText.Names.Length)
                        .Select(tier => "<color=#" + TierTooltipText.Colors[tier] + ">" + TierTooltipText.Names[tier] + "</color>");
                    merged = string.Join(" / ", labels) + "  " + merged;
                }
                result.Add(merged);
            }
            return string.Join("\n", result.Take(9));
        }

        private static double CounterScale()
        {
            QueryPerformanceFrequency(out long frequency);
            return 1000d / frequency;
        }

        private static Rect ScreenBounds(BoxCollider box, Camera camera)
        {
            return ScreenBounds(new Bounds(box.center, box.size), camera, box.transform);
        }

        private static Rect ScreenBounds(Bounds bounds, Camera camera, Transform localTransform = null)
        {
            var half = bounds.extents;
            Vector2 min = new Vector2(1, 1), max = Vector2.zero;
            for (int corner = 0; corner < 8; ++corner)
            {
                var local = bounds.center + new Vector3((corner & 1) == 0 ? -half.x : half.x,
                    (corner & 2) == 0 ? -half.y : half.y, (corner & 4) == 0 ? -half.z : half.z);
                var world = localTransform == null ? local : localTransform.TransformPoint(local);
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
