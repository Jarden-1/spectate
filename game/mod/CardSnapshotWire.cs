using System;
using System.Text;

namespace BazzarSpectate
{
    internal static class CardSnapshotWire
    {
        public const int MaxCommandBytes = 64 * 1024;
        public const int MaxSnapshotBytes = 62 * 1024;

        public static string Encode(string payload, Func<string, string, string> encodeCommand)
        {
            if (Encoding.UTF8.GetByteCount(payload) > MaxSnapshotBytes) return null;
            string command = encodeCommand("visibleCards", payload);
            return Encoding.UTF8.GetByteCount(command) <= MaxCommandBytes ? command : null;
        }
    }
}
