using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Security.Cryptography;
using System.Text.RegularExpressions;

namespace BazaarSpectate.Installer
{
    internal static class PluginInstall
    {
        internal const string VersionFile = "test-version.txt";
        internal const string UpdaterFile = "BazzarSpectateUpdater.exe";
        internal const string UpdateMutex = "Local\\BazzarSpectateUpdate";
        private static readonly Regex VersionPattern = new Regex(@"\A\d+\.\d+\.\d+-dev\.\d+\z");
        private static readonly Regex HashPattern = new Regex(@"\A[a-f0-9]{64}\z");
        private static readonly Regex SegmentPattern = new Regex(@"\A[A-Za-z0-9_. -]+\z");

        internal static string ReadVersion(string target)
        {
            string version = ReadVersionFile(target);
            if (version != null) ParseVersion(version, "已安装的版本号无效，请使用新版安装包修复。");
            return version;
        }

        private static string ReadVersionFile(string target)
        {
            string path = Path.Combine(target, VersionFile);
            return File.Exists(path) ? File.ReadAllText(path).Trim() : null;
        }

        private static bool TryParseVersion(string version, out Version parsed)
        {
            parsed = null;
            return version != null && VersionPattern.IsMatch(version) &&
                Version.TryParse(version.Replace("-dev.", "."), out parsed);
        }

        internal static Version ParseVersion(string version, string error)
        {
            if (!TryParseVersion(version, out var parsed))
                throw new IOException(error);
            return parsed;
        }

        internal static void EnsureNotOlder(string target, Version offered)
        {
            string installed = ReadVersionFile(target);
            if (TryParseVersion(installed, out var current) && offered < current)
                throw new IOException("当前已安装 " + installed + "，请使用相同或更新版本的安装包。");
        }

        internal static Dictionary<string, string> ReadFiles(TextReader reader)
        {
            var files = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            string line;
            while ((line = reader.ReadLine()) != null)
            {
                if (line.Length < 66 || line[64] != '\t' || files.Count >= 2000)
                    throw new IOException("文件清单格式无效。");
                string hash = line.Substring(0, 64);
                string relative = line.Substring(65);
                ValidatePath(relative);
                if (!HashPattern.IsMatch(hash) || files.ContainsKey(relative))
                    throw new IOException("文件清单包含无效或重复的文件。");
                files.Add(relative, hash);
            }
            if (!files.ContainsKey("BazzarSpectate.dll") || !files.ContainsKey(VersionFile) ||
                !files.ContainsKey("companion/ratcast.exe") ||
                !files.ContainsKey("companion/plugins/platforms/qwindows.dll"))
                throw new IOException("安装内容缺少启动文件。");
            return files;
        }

        private static void ValidatePath(string relative)
        {
            if (relative == "BazzarSpectate.dll" || relative == VersionFile || relative == "LICENSE") return;
            string[] segments = relative.Split('/');
            if (segments.Length < 2 ||
                (segments[0] != "companion" && segments[0] != "media" && segments[0] != "licenses"))
                throw new IOException("文件清单包含未知文件。");
            foreach (string segment in segments)
            {
                if (!SegmentPattern.IsMatch(segment) || segment.EndsWith(".") || segment.EndsWith(" ") ||
                    Regex.IsMatch(segment, @"\A(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(?:\.|\z)",
                        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant))
                    throw new IOException("文件清单包含无效路径。");
            }
        }

        internal static bool HashMatches(string path, string expected)
        {
            if (!File.Exists(path)) return false;
            using (var sha = SHA256.Create())
            using (var stream = File.OpenRead(path))
            {
                string hash = BitConverter.ToString(sha.ComputeHash(stream)).Replace("-", "");
                return string.Equals(hash, expected, StringComparison.OrdinalIgnoreCase);
            }
        }

        internal static void StageLocal(string payload, string staged, string version,
            Dictionary<string, string> files)
        {
            foreach (var file in files)
            {
                string from = Path.Combine(payload, file.Key);
                string to = Path.Combine(staged, file.Key);
                Directory.CreateDirectory(Path.GetDirectoryName(to));
                File.Copy(from, to);
                if (!HashMatches(to, file.Value))
                    throw new IOException("安装包文件校验失败，请重新解压。" + Environment.NewLine + file.Key);
            }
            if (ReadVersion(staged) != version)
                throw new IOException("安装包里的版本与文件清单不一致。");
        }

        internal static bool InUse(string target)
        {
            if (GameProcess.IsRunning()) return true;
            foreach (string name in new[] { "ratcast", "spectate-game-bridge" })
                foreach (var helper in Process.GetProcessesByName(name))
                    using (helper)
                    {
                        try
                        {
                            if (helper.MainModule.FileName.StartsWith(target + Path.DirectorySeparatorChar,
                                    StringComparison.OrdinalIgnoreCase)) return true;
                        }
                        catch (InvalidOperationException) { }
                        catch (System.ComponentModel.Win32Exception) { }
                    }
            return false;
        }

        internal static void Replace(string target, string staged, string previous, Action commit = null)
        {
            bool hadPrevious = Directory.Exists(target);
            if (hadPrevious) Directory.Move(target, previous);
            bool moved = false;
            try
            {
                Directory.Move(staged, target);
                moved = true;
                commit?.Invoke();
            }
            catch
            {
                if (moved) Directory.Move(target, staged);
                if (hadPrevious) Directory.Move(previous, target);
                throw;
            }
        }
    }
}
