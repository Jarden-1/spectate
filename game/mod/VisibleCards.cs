using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text.RegularExpressions;
using TheBazaar.Tooltips;
using UnityEngine;

namespace BazzarSpectate
{
    internal static class VisibleCards
    {
        private static readonly Regex Markup = new Regex("<[^<>]{1,180}>", RegexOptions.Compiled);
        private static readonly double CounterToMilliseconds = CounterScale();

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
                var active = tooltip.GetActiveAbilityTooltipBlock();
                var passive = tooltip.GetPassiveTooltipBlock(tooltip.CardInstance).Item1;
                var lines = new List<string>();
                if (active != null)
                    foreach (var segment in active) lines.Add(Plain(segment.Text, 500));
                if (passive != null) lines.Add(Plain(passive.ToString(), 500));
                if (lines.Count == 0) lines.Add(Plain(tooltip.GetCardDescription().Item1, 500));
                string title = Plain(tooltip.GetTitle(), 100);
                if (title.Length == 0) continue;
                result.Add(new Entry
                {
                    id = view.CardData.TemplateId.ToString("N") + "_" + view.GetInstanceID(),
                    name = title,
                    details = Plain(string.Join("\n", lines), 500),
                    tier = Mathf.Clamp((int)view.CardData.Tier, 0, 5),
                    rect = new[] { bounds.x, bounds.y, bounds.width, bounds.height }
                });
                if (result.Count >= 28) break;
            }
            return new Snapshot { frame = stamp, cards = result.ToArray() };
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
