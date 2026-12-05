using System;
using BazzarSpectate;

internal static class TierTooltipTextTests
{
    private static void Main()
    {
        var progression = TierTooltipText.Merge(new[] {
            "<sprite name=Rage>20怒火", "<sprite name=Rage>30怒火", "<sprite name=Rage>40怒火", "<sprite name=Rage>50怒火"
        }, new[] { 0, 1, 2, 3 }, "");
        Equal(progression, "<sprite name=Rage><color=#B46241>20</color> <sprite name=Fusion> "
            + "<color=#C0C0C0>30</color> <sprite name=Fusion> <color=#FFD700>40</color> <sprite name=Fusion> <color=#00FFFF>50</color>怒火");
        Equal(TierTooltipText.Merge(new[] { "获得10%暴击，持续2秒", "获得15%暴击，持续2秒" }, new[] { 1, 2 }, ""),
            "获得<color=#C0C0C0>10</color> <sprite name=Fusion> <color=#FFD700>15</color>%暴击，持续2秒");
        Equal(TierTooltipText.Merge(new[] { "造成10伤害", "治疗20" }, new[] { 0, 1 }, "造成8伤害"), "造成8伤害");
        Equal(TierTooltipText.Merge(new[] { "装填1弹药，造成4伤害", "装填2弹药，造成6伤害" }, new[] { 2, 3 }, ""),
            "装填<color=#FFD700>1</color> <sprite name=Fusion> <color=#00FFFF>2</color>弹药，造成<color=#FFD700>4</color> <sprite name=Fusion> <color=#00FFFF>6</color>伤害");
        Equal(TierTooltipText.MergeCooldown(new[] { "3.9", "3.9", "3.9" }, new[] { 1, 2, 3 }), null);
        Equal(TierTooltipText.MergeCooldown(new[] { "5.0", "3.8", "3.8", "3.0" }, new[] { 0, 1, 2, 3 }),
            "<color=#B46241>5.0</color> <sprite name=Fusion> <color=#C0C0C0>3.8</color> <sprite name=Fusion> <color=#00FFFF>3.0</color>");
        Equal(TierTooltipText.MergeCooldown(new[] { "4.0", null, "3.0" }, new[] { 0, 1, 2 }), null);
        Console.WriteLine("Seven tier tooltip comparisons passed.");
    }

    private static void Equal(string actual, string expected)
    {
        if (actual != expected) throw new InvalidOperationException("Expected: " + expected + "\nActual: " + actual);
    }
}
