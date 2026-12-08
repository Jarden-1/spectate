using UnityEngine;

namespace BazaarSpectate
{
    internal static class PanelArt
    {
        public static Texture2D[] ToolbarIcons(Color color)
        {
            var mic = new[] { 8,7, 8,3, 9,2, 11,2, 12,3, 12,8, 11,9, 9,9, 8,7 };
            var baseMic = new[] { 5,7, 5,10, 8,13, 10,13, 10,17, 7,17, -1,-1, 10,17, 13,17,
                -1,-1, 10,13, 12,13, 15,10, 15,7 };
            var cam = new[] { 2,6, 12,6, 12,8, 17,5, 17,14, 12,11, 12,14, 2,14, 2,6 };
            var slash = new[] { 3,3, 17,17 };
            return new[]
            {
                Icon(color, mic, baseMic),
                Icon(color, mic, baseMic, slash),
                Icon(color, cam),
                Icon(color, cam, slash),
                Icon(color, new[] { 3,17, 3,14, 6,12, 10,12, 13,14, 13,17, -1,-1,
                    13,11, 16,12, 18,14, 18,17, -1,-1, 6,7, 6,5, 8,3, 10,4, 11,6, 10,8, 8,9, 6,7,
                    -1,-1, 14,4, 16,5, 16,8, 14,9 }),
                Icon(color, new[] { 3,3, 17,3, 17,13, 8,13, 3,17, 3,3, -1,-1, 6,7, 14,7, -1,-1, 6,10, 11,10 }),
                Icon(color, new[] { 6,3, 14,3, 17,6, 17,14, 14,17, 6,17, 3,14, 3,6, 6,3, -1,-1,
                    8,8, 12,8, 12,12, 8,12, 8,8 }),
                Icon(color, new[] { 7,3, 9,3, 10,1, 12,2, 13,5, 16,5, 18,8, 16,10, 17,13, 15,16,
                    12,15, 10,18, 7,17, 6,14, 3,14, 2,11, 4,9, 3,6, 5,3, 7,3, -1,-1,
                    10,7, 12,8, 12,11, 10,13, 7,11, 7,9, 10,7 }),
                Icon(color, new[] { 5,5, 15,15, -1,-1, 15,5, 5,15 }),
                Icon(color, new[] { 3,16, 9,10, 12,13, 6,19, 3,16, -1,-1,
                    10,9, 13,6, 16,9, 13,12, -1,-1, 16,5, 18,3, -1,-1,
                    13,4, 13,2, -1,-1, 17,7, 19,7 })
            };
        }

        public static Texture2D Disc(Color color)
        {
            const int size = 16;
            var texture = new Texture2D(size, size, TextureFormat.RGBA32, false);
            var pixels = new Color[size * size];
            var center = Vector2.one * ((size - 1) / 2f);
            for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++)
                pixels[y * size + x] = new Color(color.r, color.g, color.b,
                    Mathf.Clamp01(size / 2f - Vector2.Distance(center, new Vector2(x, y))));
            texture.SetPixels(pixels);
            texture.Apply(false, true);
            return texture;
        }

        private static Texture2D Icon(Color color, params int[][] paths)
        {
            const int size = 20;
            var texture = new Texture2D(size, size, TextureFormat.RGBA32, false);
            var pixels = new Color[size * size];
            for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++)
            {
                float distance = 5;
                var point = new Vector2(x, y);
                foreach (var path in paths)
                for (int i = 2; i < path.Length; i += 2)
                {
                    if (path[i] < 0 || path[i - 2] < 0) continue;
                    var start = new Vector2(path[i - 2], path[i - 1]);
                    var delta = new Vector2(path[i], path[i + 1]) - start;
                    float fraction = Mathf.Clamp01(Vector2.Dot(point - start, delta) / delta.sqrMagnitude);
                    distance = Mathf.Min(distance, Vector2.Distance(point, start + delta * fraction));
                }
                pixels[(size - 1 - y) * size + x] = new Color(color.r, color.g, color.b, Mathf.Clamp01(1.45f - distance));
            }
            texture.SetPixels(pixels);
            texture.Apply(false, true);
            return texture;
        }

        public static Texture2D Plate(Color top, Color bottom, bool highlighted, int cut, bool enamel = false)
        {
            const int size = 48;
            var texture = new Texture2D(size, size, TextureFormat.RGBA32, false);
            texture.wrapMode = TextureWrapMode.Clamp;
            var pixels = new Color32[size * size];
            for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++)
            {
                int horizontal = Mathf.Min(x, size - x - 1);
                int vertical = Mathf.Min(y, size - y - 1);
                int corner = horizontal + vertical - cut;
                int edge = Mathf.Min(horizontal, vertical, corner);
                if (edge < 0) continue;
                float shade = y / (size - 1f);
                Color color = Color.Lerp(bottom, top, shade);
                if (edge == 0) color = new Color(.31f, .17f, .07f);
                else if (edge == 1)
                    color = Color.Lerp(new Color(.65f, .38f, .16f), new Color(1, .90f, .65f),
                        Mathf.Max(shade, (1 - shade) * .64f));
                else if (edge == 2)
                    color = highlighted ? new Color(.90f, .64f, .29f) : new Color(.64f, .42f, .19f);
                else if (enamel)
                {
                    if (edge < 5) color = new Color(.047f, .088f, .14f);
                    else if (edge == 5) color = new Color(.27f, .76f, .90f);
                    else if (shade < .48f)
                        color = Color.Lerp(new Color(.23f, .75f, .86f), bottom, Mathf.SmoothStep(0, 1, shade / .48f));
                    else
                        color = Color.Lerp(bottom, top, Mathf.SmoothStep(0, 1, (shade - .48f) / .52f));
                }
                else if (highlighted && edge < 15)
                {
                    float falloff = (15 - edge) / 12f;
                    int grain = ((x * 277 + y * 419 + x * y * 113) ^ (x * 137 + y * 71)) & 31;
                    color = Color.Lerp(color, new Color(.95f, .70f, .35f), (.075f + grain / 255f) * falloff * falloff);
                }
                pixels[y * size + x] = color;
            }
            texture.SetPixels32(pixels);
            texture.Apply(false, true);
            return texture;
        }
    }
}
