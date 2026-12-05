using System;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Text;

namespace BazaarSpectate.Installer
{
    internal static class StandalonePackage
    {
        private const uint Magic = 0x315A5053; // SPZ1
        private const int FooterSize = sizeof(uint) + sizeof(long);
        private const long MaxPayload = 256L * 1024 * 1024;

        internal static string Open(string work)
        {
            using (var executable = File.OpenRead(Assembly.GetExecutingAssembly().Location))
            using (var reader = new BinaryReader(executable, Encoding.UTF8, true))
            {
                if (executable.Length < FooterSize) return AppDomain.CurrentDomain.BaseDirectory;
                executable.Seek(-FooterSize, SeekOrigin.End);
                if (reader.ReadUInt32() != Magic) return AppDomain.CurrentDomain.BaseDirectory;
                long remaining = reader.ReadInt64();
                long start = executable.Length - FooterSize - remaining;
                if (remaining <= 0 || remaining > MaxPayload || start < 2)
                    throw new InvalidDataException("安装包不完整，请重新下载。");

                Directory.CreateDirectory(work);
                string archive = Path.Combine(work, "payload.zip");
                executable.Position = start;
                using (var output = File.Create(archive))
                {
                    var buffer = new byte[128 * 1024];
                    while (remaining > 0)
                    {
                        int count = executable.Read(buffer, 0, (int)Math.Min(remaining, buffer.Length));
                        if (count == 0) throw new InvalidDataException("安装包不完整，请重新下载。");
                        output.Write(buffer, 0, count);
                        remaining -= count;
                    }
                }

                string directory = Path.Combine(work, "payload");
                ZipFile.ExtractToDirectory(archive, directory);
                File.Delete(archive);
                return directory;
            }
        }
    }
}
