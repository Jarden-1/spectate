using System;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.CompilerServices;
using HarmonyLib;
using TheBazaar.UI;
using TheBazaar.UI.Menu;
using TMPro;
using UnityEngine;
using UnityEngine.UI;

namespace BazzarSpectate
{
    internal sealed class GameMenu : IDisposable
    {
        private sealed class Entry : PoolableUIData { }

        private static readonly Type MenuType = AccessTools.TypeByName("TheBazaar.UI.Menu.NavigationMenuController");
        private static readonly MethodInfo InMainMenu = Method(MenuType, "InMainMenu");
        private static readonly FieldInfo MenuData = AccessTools.Field(MenuType, "_data");
        private static readonly FieldInfo MenuButton = AccessTools.Field(MenuType, "_menuButton");
        private static readonly Type RowType = typeof(SceneSelectOptionContainer);
        private static readonly FieldInfo Label = AccessTools.Field(RowType, "_text");
        private static readonly FieldInfo Icon = AccessTools.Field(RowType, "_icon");
        private static readonly FieldInfo Toggle = AccessTools.Field(RowType, "_toggle");
        private static readonly FieldInfo Selected = AccessTools.Field(RowType, "_isSelected");
        private static readonly FieldInfo OnSelected = AccessTools.Field(RowType, "OnSelected");
        private static readonly MethodInfo RefreshSize = Method(RowType, "UpdateForTextSize");
        private static readonly MethodInfo RefreshSelection = Method(RowType, "HandleSelectedVisualState");
        private static readonly FieldInfo PoolProvider = AccessTools.Field(typeof(PooledScrollRectBase), "DataProvider");
        private static readonly FieldInfo PoolSpacing = AccessTools.Field(typeof(PooledScrollRectBase), "_layoutSpacing");
        private static readonly FieldInfo PoolScroll = AccessTools.Field(typeof(PooledScrollRectBase), "_scrollRect");
        private static readonly PropertyInfo PoolSize = AccessTools.Property(typeof(PooledScrollRectBase), "ElementSize");
        private static readonly ConditionalWeakTable<PooledScrollRectBase, MenuPitch> Pitches =
            new ConditionalWeakTable<PooledScrollRectBase, MenuPitch>();

        private sealed class MenuPitch
        {
            public bool Applied;
            public float Size;
            public float Spacing;
            public float LayoutSpacing;
            public float LastSize;
            public float LastSpacing;
            public float LastLayoutSpacing;
            public Vector2 Offset;
        }

        private readonly Harmony harmony = new Harmony("spectate.bazzar.ingame.menu");
        private readonly Texture2D iconTexture;
        private readonly Sprite icon;
        private readonly Action open;
        private static GameMenu current;

        public GameMenu(Action open)
        {
            this.open = open;
            const int size = 64;
            iconTexture = new Texture2D(size, size, TextureFormat.RGBA32, false);
            var pixels = new Color[size * size];
            var gold = new Color(.95f, .72f, .37f);
            var rim = new Color(.37f, .20f, .12f);
            var iris = new Color(.25f, .56f, .56f);
            for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++)
            {
                float dx = x - (size - 1) / 2f;
                float dy = y - (size - 1) / 2f;
                float edge = Mathf.Abs(dx) / 30 + dy * dy / 716;
                if (edge > 1) continue;
                float circle = dx * dx + dy * dy;
                Color shade = edge > .87f ? Color.Lerp(rim, gold, .48f + dy / 55)
                    : edge > .73f ? Color.Lerp(gold, Color.white, Mathf.Max(0, dy / 54))
                    : circle > 145 ? rim : circle > 38 ? Color.Lerp(iris, gold, Mathf.Clamp01(dy / 23 + .18f))
                    : new Color(.12f, .12f, .10f);
                if ((dx + 4) * (dx + 4) + (dy - 5) * (dy - 5) < 17) shade = new Color(1, .89f, .68f);
                pixels[y * size + x] = shade;
            }
            iconTexture.SetPixels(pixels);
            iconTexture.Apply();
            icon = Sprite.Create(iconTexture, new Rect(0, 0, size, size), new Vector2(.5f, .5f));
        }

        public bool Install()
        {
            var populate = Method(MenuType, "PopulateData");
            var opening = Method(MenuType, "OnMenuSelected");
            var initialized = Method(MenuType, "TryInitializeData");
            var bind = Method(RowType, "SetData");
            var locale = Method(RowType, "OnLocaleChanged");
            var enable = Method(RowType, "OnEnable");
            var select = Method(RowType, "SceneSelected");
            var redraw = Method(typeof(PooledScrollRectBase), "RedrawUI");
            if (populate == null || opening == null || initialized == null || bind == null || locale == null ||
                enable == null || select == null || InMainMenu == null || MenuData == null || Label == null ||
                Icon == null || Toggle == null || Selected == null || OnSelected == null ||
                RefreshSize == null || RefreshSelection == null || redraw == null || PoolProvider == null ||
                PoolSpacing == null || PoolScroll == null || PoolSize == null || MenuButton == null)
                return false;
            current = this;
            harmony.Patch(populate, postfix: Hook(nameof(UpdateEntries)));
            harmony.Patch(opening, prefix: Hook(nameof(UpdateEntries)));
            harmony.Patch(initialized, postfix: Hook(nameof(UpdateEntries)));
            harmony.Patch(bind, postfix: Hook(nameof(Refresh)));
            harmony.Patch(locale, postfix: Hook(nameof(Refresh)));
            harmony.Patch(enable, postfix: Hook(nameof(Refresh)));
            harmony.Patch(select, prefix: Hook(nameof(Select)));
            harmony.Patch(redraw, prefix: new HarmonyMethod(typeof(GameMenu), nameof(FitRows)) { priority = Priority.Last },
                postfix: Hook(nameof(ClearMenuButton)));
            return true;
        }

        public static bool AtMainMenu()
        {
            return InMainMenu != null && (bool)InMainMenu.Invoke(null, null);
        }

        private static MethodInfo Method(Type type, string name)
        {
            return type == null ? null : AccessTools.Method(type, name);
        }

        private static HarmonyMethod Hook(string name)
        {
            return new HarmonyMethod(typeof(GameMenu), name);
        }

        private static void UpdateEntries(object __instance)
        {
            var entries = MenuData.GetValue(__instance) as List<PoolableUIData>;
            if (entries == null || entries.Count == 0) return;
            int index = entries.FindIndex(entry => entry is Entry);
            if (AtMainMenu())
            {
                if (index < 0) entries.Insert(Math.Min(2, entries.Count), new Entry());
            }
            else if (index >= 0) entries.RemoveAt(index);
        }

        private static void Refresh(SceneSelectOptionContainer __instance)
        {
            if (!(__instance.Data is Entry) || current == null) return;
            var label = (TMP_Text)Label.GetValue(__instance);
            label.text = "观战";
            RefreshSize.Invoke(__instance, new object[] { label });
            ((Image)Icon.GetValue(__instance)).sprite = current.icon;
            Selected.SetValue(__instance, false);
            RefreshSelection.Invoke(__instance, null);
        }

        private static void FitRows(PooledScrollRectBase __instance)
        {
            object provider = PoolProvider.GetValue(__instance);
            if (!MenuType.IsInstanceOfType(provider)) return;
            var scroll = PoolScroll.GetValue(__instance) as ScrollRect;
            if (scroll == null || !scroll.vertical || scroll.content == null) return;
            var layout = scroll.content.GetComponent<HorizontalOrVerticalLayoutGroup>();
            if (layout == null) return;
            var entries = MenuData.GetValue(provider) as List<PoolableUIData>;
            if (entries == null) return;

            var pitch = Pitches.GetValue(__instance, _ => new MenuPitch());
            var scrollRect = (RectTransform)scroll.transform;
            scrollRect.anchoredPosition -= pitch.Offset;
            pitch.Offset = Vector2.zero;
            float size = (float)PoolSize.GetValue(__instance, null);
            float spacing = (float)PoolSpacing.GetValue(__instance);
            float layoutSpacing = layout.spacing;
            if (!pitch.Applied || !Mathf.Approximately(size, pitch.LastSize))
                pitch.Size = size;
            if (!pitch.Applied || !Mathf.Approximately(spacing, pitch.LastSpacing))
                pitch.Spacing = spacing;
            if (!pitch.Applied || !Mathf.Approximately(layoutSpacing, pitch.LastLayoutSpacing))
                pitch.LayoutSpacing = layoutSpacing;

            bool hasEntry = entries.Count > 1 && entries.Exists(entry => entry is Entry);
            if (!hasEntry && !pitch.Applied) return;
            float shrink = hasEntry ? Mathf.Max(0, pitch.Size + pitch.Spacing) / entries.Count : 0;
            float spacingReduction = Mathf.Min(shrink / 4, Mathf.Max(0, pitch.Spacing));
            pitch.LastSize = Mathf.Max(1, pitch.Size - (shrink - spacingReduction));
            pitch.LastSpacing = pitch.Spacing - spacingReduction;
            pitch.LastLayoutSpacing = pitch.LayoutSpacing - spacingReduction;
            layout.spacing = pitch.LastLayoutSpacing;
            PoolSpacing.SetValue(__instance, pitch.LastSpacing);
            PoolSize.SetValue(__instance, pitch.LastSize, null);
            pitch.Applied = hasEntry;
        }

        private static void ClearMenuButton(PooledScrollRectBase __instance)
        {
            if (!Pitches.TryGetValue(__instance, out var pitch) || !pitch.Applied) return;
            var scroll = (ScrollRect)PoolScroll.GetValue(__instance);
            var scrollRect = (RectTransform)scroll.transform;
            var menuButton = MenuButton.GetValue(PoolProvider.GetValue(__instance)) as Component;
            if (menuButton == null || menuButton.transform.IsChildOf(scrollRect) || scrollRect.parent == null) return;

            LayoutRebuilder.ForceRebuildLayoutImmediate(scroll.content);
            float bottom = float.PositiveInfinity;
            foreach (var row in scroll.content.GetComponentsInChildren<SceneSelectOptionContainer>())
            {
                if (row.Data == null) continue;
                var rect = (RectTransform)row.transform;
                var corners = new Vector3[4];
                rect.GetWorldCorners(corners);
                foreach (var corner in corners)
                    bottom = Mathf.Min(bottom, scrollRect.parent.InverseTransformPoint(corner).y);
            }
            var buttonRect = menuButton.transform as RectTransform;
            if (buttonRect == null || float.IsInfinity(bottom)) return;
            var buttonCorners = new Vector3[4];
            buttonRect.GetWorldCorners(buttonCorners);
            float buttonTop = Mathf.Max(scrollRect.parent.InverseTransformPoint(buttonCorners[1]).y,
                scrollRect.parent.InverseTransformPoint(buttonCorners[2]).y);
            pitch.Offset = Vector2.up * Mathf.Max(0, buttonTop + 8 - bottom);
            scrollRect.anchoredPosition += pitch.Offset;
        }

        private static bool Select(SceneSelectOptionContainer __instance, bool __0)
        {
            if (!(__instance.Data is Entry)) return true;
            if (__0 && current != null && AtMainMenu())
            {
                ((Toggle)Toggle.GetValue(__instance)).SetIsOnWithoutNotify(false);
                ((Action)OnSelected.GetValue(__instance))?.Invoke();
                current.open();
            }
            return false;
        }

        public void Dispose()
        {
            harmony.UnpatchSelf();
            if (current == this) current = null;
            UnityEngine.Object.Destroy(icon);
            UnityEngine.Object.Destroy(iconTexture);
        }
    }
}
