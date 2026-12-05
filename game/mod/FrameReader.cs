using System;
using System.IO;
using System.IO.MemoryMappedFiles;
using System.Threading;
using UnityEngine;

namespace BazzarSpectate
{
    internal sealed class FrameReader : IDisposable
    {
        private readonly string key;
        private MemoryMappedFile map;
        private MemoryMappedViewAccessor view;
        private Mutex mutex;
        private byte[] pixels;
        private uint sequence;
        private float nextAttach;
        public Texture2D Texture { get; private set; }
        public uint Sequence => sequence;
        public long CaptureFrame { get; private set; }

        public void ClearTexture()
        {
            if (Texture != null) UnityEngine.Object.Destroy(Texture);
            Texture = null;
        }

        public FrameReader(string key) { this.key = key; }

        public bool Update()
        {
            if (view == null)
            {
                if (Time.unscaledTime < nextAttach) return false;
                nextAttach = Time.unscaledTime + .25f;
                try
                {
                    mutex = Mutex.OpenExisting(@"Local\BazzarSpectate-lock-" + key);
                    map = MemoryMappedFile.OpenExisting(@"Local\BazzarSpectate-" + key, MemoryMappedFileRights.Read);
                    view = map.CreateViewAccessor(0, 0, MemoryMappedFileAccess.Read);
                }
                catch (WaitHandleCannotBeOpenedException) { Dispose(); return false; }
                catch (FileNotFoundException) { Dispose(); return false; }
            }
            bool locked;
            try { locked = mutex.WaitOne(0); }
            catch (AbandonedMutexException) { locked = true; }
            if (!locked) return false;
            int width;
            int height;
            try
            {
                uint latest = view.ReadUInt32(0);
                if (latest == sequence) return false;
                width = view.ReadInt32(4);
                height = view.ReadInt32(8);
                if (width == 0 && height == 0)
                {
                    sequence = latest;
                    CaptureFrame = 0;
                    ClearTexture();
                    return true;
                }
                if (width <= 0 || width > 2560 || height <= 0 || height > 1440) return false;
                int bytes = width * height * 4;
                if (pixels == null || pixels.Length != bytes) pixels = new byte[bytes];
                if (view.ReadArray(24, pixels, 0, bytes) != bytes) return false;
                CaptureFrame = view.ReadInt64(16);
                sequence = latest;
            }
            finally { mutex.ReleaseMutex(); }
            if (Texture == null || Texture.width != width || Texture.height != height)
            {
                if (Texture != null) UnityEngine.Object.Destroy(Texture);
                Texture = new Texture2D(width, height, TextureFormat.RGBA32, false);
            }
            Texture.LoadRawTextureData(pixels);
            Texture.Apply(false);
            return true;
        }

        public void Dispose()
        {
            ClearTexture();
            if (view != null) view.Dispose();
            if (map != null) map.Dispose();
            if (mutex != null) mutex.Dispose();
            view = null;
            map = null;
            mutex = null;
        }
    }
}
