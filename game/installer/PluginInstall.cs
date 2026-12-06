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

        private static string LoaderDirectory(string target) =>
            Path.GetDirectoryName(Path.GetDirectoryName(target));

        // Store the rollback copy outside BepInEx's plugin search path and the disposable staging directory.
        private static string RecoveryPath(string target) =>
            Path.Combine(LoaderDirectory(target), "BazzarSpectate.previous");

        internal static void RemoveInstalledPlugin(string loader)
        {
            loader = Path.GetFullPath(loader).TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar);
            if (!string.Equals(Path.GetFileName(loader), "BepInEx", StringComparison.OrdinalIgnoreCase) ||
                !File.Exists(Path.Combine(loader, "core", "BepInEx.dll")))
                throw new IOException("未找到观战插件所属的 BepInEx 安装。");
            string plugins = Path.Combine(loader, "plugins");
            string target = Path.Combine(plugins, "BazzarSpectate");
            RejectLinkedPath(loader);
            RejectLinkedPath(plugins);
            string removed = Path.Combine(loader, "BazzarSpectate.removed");
            string[] backups = { RecoveryPath(target), FindLegacyBackup(Path.GetDirectoryName(loader), ".sp-"),
                FindLegacyBackup(loader, ".su-") };

            ValidateRemovalTree(target);
            ValidateRemovalTree(removed);
            foreach (string backup in backups) ValidateRemovalTree(backup);
            if (InUse(target)) throw new IOException("游戏或观战仍在运行，请退出后重试。");

            // Retire the rollback copies first so a later update cannot resurrect this install.
            foreach (string backup in backups)
                if (Directory.Exists(backup)) Directory.Delete(backup, true);
            if (Directory.Exists(removed)) Directory.Delete(removed, true);
            if (!Directory.Exists(target)) return;

            if (InUse(target)) throw new IOException("游戏已重新启动，插件已保留，请退出后重试。");
            Directory.Move(target, removed);
            Directory.Delete(removed, true);
        }

        private static void ValidateRemovalTree(string path)
        {
            RejectLinkedPath(path);
            if (Directory.Exists(path))
                foreach (string entry in Directory.EnumerateFileSystemEntries(path)) ValidateRemovalTree(entry);
        }

        private static void RejectLinkedPath(string path)
        {
            if (path == null) return;
            FileAttributes attributes;
            try { attributes = File.GetAttributes(path); }
            catch (FileNotFoundException) { return; }
            catch (DirectoryNotFoundException) { return; }
            if ((attributes & FileAttributes.ReparsePoint) != 0)
                throw new IOException("插件目录包含链接，未执行自动卸载。");
        }

        internal static void RecoverInterruptedReplace(string target)
        {
            if (Directory.Exists(target)) return;

            string backup = RecoveryPath(target);
            if (!Directory.Exists(backup))
            {
                string loader = LoaderDirectory(target);
                backup = FindLegacyBackup(Path.GetDirectoryName(loader), ".sp-");
                string updaterBackup = FindLegacyBackup(loader, ".su-");
                if (backup != null && updaterBackup != null)
                    throw new IOException("找到多个中断的观战安装，请先确认需恢复的版本。");
                backup = backup ?? updaterBackup;
                if (backup == null) return;
            }
            if (InUse(target)) throw new IOException("请先关闭《The Bazaar》和观战，再恢复中断的安装。");
            Directory.Move(backup, target);
        }

        private static string FindLegacyBackup(string directory, string prefix)
        {
            if (!Directory.Exists(directory)) return null;

            string found = null;
            foreach (string work in Directory.EnumerateDirectories(directory, prefix + "*"))
            {
                if (!Regex.IsMatch(Path.GetFileName(work), @"\A" + Regex.Escape(prefix) + @"[a-z0-9]{8}\.[a-z0-9]{3}\z") ||
                    (File.GetAttributes(work) & FileAttributes.ReparsePoint) != 0) continue;
                string backup = Path.Combine(work, "previous");
                if (!Directory.Exists(backup) || (File.GetAttributes(backup) & FileAttributes.ReparsePoint) != 0 ||
                    !File.Exists(Path.Combine(backup, "BazzarSpectate.dll")) ||
                    !TryParseVersion(ReadVersionFile(backup), out _)) continue;
                if (found != null) throw new IOException("找到多个中断的观战安装，请先确认需恢复的版本。");
                found = backup;
            }
            return found;
        }

        internal static void Replace(string target, string staged, Action commit = null)
        {
            string backup = RecoveryPath(target);
            bool hadPrevious = Directory.Exists(target);
            if (Directory.Exists(backup))
            {
                if (!hadPrevious) throw new IOException("请先恢复中断的观战安装。");
                Directory.Move(backup, Path.Combine(Path.GetDirectoryName(staged), "retired"));
            }
            if (hadPrevious) Directory.Move(target, backup);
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
                if (hadPrevious) Directory.Move(backup, target);
                throw;
            }

            // The active directory is complete. If retiring the backup fails, the next replacement can retry.
            if (hadPrevious)
                try { Directory.Move(backup, Path.Combine(Path.GetDirectoryName(staged), "completed-backup")); }
                catch (IOException) { }
                catch (UnauthorizedAccessException) { }
        }
    }
}
