// Numeric markup merging adapted from BazaarPlusPlus CollectionTierTooltipTextMerger.
// Copyright (c) 2026 Xinyu YANG and BazaarPlusPlus Team.
// MIT license: see THIRD-PARTY-NOTICES.md.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.RegularExpressions;

namespace BazaarSpectate
{
    internal static class TierTooltipText
    {
        internal static readonly string[] Colors = { "B46241", "C0C0C0", "FFD700", "00FFFF", "FF4500" };
        internal static readonly string[] Names = { "青铜", "白银", "黄金", "钻石", "传说" };
        private const string Arrow = " <sprite name=Fusion> ";
        private static readonly Regex Parts = new Regex(@"<[^<>]+>|[+-]?\d+(?:[.,]\d+)?%?", RegexOptions.Compiled);

        internal static string Skeleton(string text) => Parts.Replace(text,
            part => part.Value[0] == '<' ? part.Value : "\uE000");

        internal static string MergeCooldown(IReadOnlyList<string> values, IReadOnlyList<int> tiers)
        {
            if (values.Count != tiers.Count || values.Any(string.IsNullOrEmpty) ||
                tiers.Any(tier => tier < 0 || tier >= Colors.Length)) return null;
            var changes = new List<string>();
            for (int i = 0; i < values.Count; ++i)
            {
                if (i == 0 || values[i] != values[i - 1])
                    changes.Add("<color=#" + Colors[tiers[i]] + ">" + values[i] + "</color>");
            }
            return changes.Count > 1 ? string.Join(Arrow, changes) : null;
        }

        internal static string Merge(IReadOnlyList<string> variants, IReadOnlyList<int> tiers, string fallback)
        {
            if (variants.Count < 2 || variants.Count != tiers.Count || tiers.Any(tier => tier < 0 || tier >= Colors.Length))
                return fallback;
            string skeleton = Skeleton(variants[0]);
            if (variants.Any(text => Skeleton(text) != skeleton)) return fallback;
            string[][] values = variants.Select(text => Parts.Matches(text).Cast<Match>()
                .Select(part => part.Value).Where(part => part[0] != '<').ToArray()).ToArray();
            if (values.Any(row => row.Length != values[0].Length)) return fallback;
            int index = 0;
            return Parts.Replace(variants[0], part =>
            {
                if (part.Value[0] == '<') return part.Value;
                int slot = index++;
                var column = values.Select(row => row[slot]).ToArray();
                if (column.All(value => value == column[0])) return column[0];
                bool percent = column.All(value => value.EndsWith("%", StringComparison.Ordinal));
                return string.Join(Arrow, column.Select((value, stage) =>
                    "<color=#" + Colors[tiers[stage]] + ">" + (percent ? value.TrimEnd('%') : value) + "</color>"))
                    + (percent ? "%" : "");
            });
        }
    }
}
