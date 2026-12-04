using UnityEngine;

namespace BazzarSpectate
{
    internal static class PanelArt
    {
        public static Texture2D Plate(Color top, Color bottom, bool highlighted, int cut)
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
                if (edge == 0) color = new Color(.24f, .13f, .045f);
                else if (edge == 1) color = Color.Lerp(new Color(.42f, .25f, .08f), new Color(.92f, .72f, .32f), shade);
                else if (edge == 2) color = highlighted ? new Color(.88f, .61f, .25f) : new Color(.58f, .39f, .18f);
                else if (edge == 3) color = Color.Lerp(color, new Color(.90f, .65f, .28f), shade * .3f);
                pixels[y * size + x] = color;
            }
            texture.SetPixels32(pixels);
            texture.Apply(false, true);
            return texture;
        }
    }
}
