using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Security.Cryptography;
using System.Text.RegularExpressions;
using System.Windows.Forms;
using Microsoft.Win32;

namespace BazzarSpectate.Installer
{
    internal static class Program
    {
        private const string Product = "Bazzar spectate";
        private const string LoaderArchive = "BepInEx_win_x64_5.4.23.5.zip";
        private const string LoaderHash = "82F9878551030F54657792C0740D9D51A09500EEAE1FBA21106B0C441E6732C4";

        [STAThread]
        private static void Main()
        {
            Application.EnableVisualStyles();
            try
            {
                var payload = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "BazzarSpectate");
                if (!File.Exists(Path.Combine(payload, "BazzarSpectate.dll")) ||
                    !File.Exists(Path.Combine(payload, "media", "spectate-game-bridge.exe")) ||
                    !File.Exists(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "BazzarSpectateUpdater.exe")))
                    throw new InvalidOperationException("请先完整解压安装包。");

                var detected = SteamGames().Distinct(StringComparer.OrdinalIgnoreCase).ToArray();
                string directory = SelectDirectory(detected);
                if (directory == null) return;
                if (!IsGame(directory))
                    throw new InvalidOperationException("所选目录须包含 TheBazaar.exe 和 TheBazaar_Data。");
                if (Process.GetProcessesByName("TheBazaar").Length != 0)
                    throw new InvalidOperationException("请先关闭《The Bazaar》，再运行安装程序。");

                var loader = Path.Combine(directory, "BepInEx", "core", "BepInEx.dll");
                if (!File.Exists(loader))
                    InstallLoader(directory);
                var destination = Path.Combine(directory, "BepInEx", "plugins", "BazzarSpectate");
                CopyDirectory(payload, destination);
                File.Copy(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "BazzarSpectateUpdater.exe"),
                    Path.Combine(directory, "BepInEx", "BazzarSpectateUpdater.exe"), true);
                MessageBox.Show("安装完成。照常启动游戏，然后在主菜单打开「菜单 → 观战」。",
                                Product, MessageBoxButtons.OK, MessageBoxIcon.Information);
            }
            catch (Exception error)
            {
                MessageBox.Show(error.Message, Product, MessageBoxButtons.OK, MessageBoxIcon.Error);
                Environment.ExitCode = 1;
            }
        }

        private static bool IsGame(string path)
        {
            return File.Exists(Path.Combine(path, "TheBazaar.exe")) &&
                   File.Exists(Path.Combine(path, "TheBazaar_Data", "Managed", "TheBazaarRuntime.dll"));
        }

        private static string SelectDirectory(string[] candidates)
        {
            if (candidates.Length == 1)
            {
                DialogResult confirmation = MessageBox.Show(
                    "找到《The Bazaar》\n" + candidates[0] +
                    "\n\n选择「是」安装到此目录，「否」选择另一个目录。",
                    Product, MessageBoxButtons.YesNoCancel, MessageBoxIcon.Question);
                if (confirmation == DialogResult.Yes) return candidates[0];
                if (confirmation == DialogResult.Cancel) return null;
            }

            using (var dialog = new FolderBrowserDialog())
            {
                dialog.Description = "选择包含 TheBazaar.exe 的游戏目录";
                dialog.ShowNewFolderButton = false;
                if (candidates.Length != 0) dialog.SelectedPath = candidates[0];
                return dialog.ShowDialog() == DialogResult.OK ? dialog.SelectedPath : null;
            }
        }

        private static IEnumerable<string> SteamGames()
        {
            var roots = new[]
            {
                Registry.GetValue(@"HKEY_CURRENT_USER\Software\Valve\Steam", "SteamPath", null) as string,
                Registry.GetValue(@"HKEY_LOCAL_MACHINE\SOFTWARE\WOW6432Node\Valve\Steam", "InstallPath", null) as string,
                Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86), "Steam")
            };
            var libraries = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (string root in roots.Where(path => !string.IsNullOrWhiteSpace(path)))
            {
                libraries.Add(root);
                string config = Path.Combine(root, "steamapps", "libraryfolders.vdf");
                if (!File.Exists(config)) continue;
                foreach (Match match in Regex.Matches(File.ReadAllText(config), "\"path\"\\s+\"((?:\\\\.|[^\"\\\\])*)\""))
                    libraries.Add(match.Groups[1].Value.Replace(@"\\", @"\"));
            }
            foreach (string library in libraries)
            {
                string apps = Path.Combine(library, "steamapps");
                string manifest = Path.Combine(apps, "appmanifest_1617400.acf");
                if (!File.Exists(manifest)) continue;
                Match name = Regex.Match(File.ReadAllText(manifest), "\"installdir\"\\s+\"([^\"/\\\\]+)\"");
                if (!name.Success || name.Groups[1].Value == "." || name.Groups[1].Value == "..") continue;
                string candidate = Path.GetFullPath(Path.Combine(apps, "common", name.Groups[1].Value));
                if (IsGame(candidate)) yield return candidate;
            }
        }

        private static void InstallLoader(string directory)
        {
            if (!Directory.Exists(Path.Combine(directory, "MonoBleedingEdge")))
                throw new InvalidOperationException("这版安装包支持 Windows x64 Mono 版《The Bazaar》。");
            string archive = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, LoaderArchive);
            if (!File.Exists(archive))
                throw new InvalidOperationException("这个游戏目录未安装 BepInEx，且安装包缺少加载组件。");
            using (var algorithm = SHA256.Create())
            using (var input = File.OpenRead(archive))
                if (BitConverter.ToString(algorithm.ComputeHash(input)).Replace("-", "") != LoaderHash)
                    throw new InvalidOperationException("BepInEx 安装包校验失败，请重新解压。");

            string temporary = Path.Combine(Path.GetTempPath(), "BazzarSpectate-" + Guid.NewGuid().ToString("N"));
            try
            {
                ZipFile.ExtractToDirectory(archive, temporary);
                foreach (string file in Directory.GetFiles(temporary, "*", SearchOption.AllDirectories))
                {
                    string relative = file.Substring(temporary.Length + 1);
                    if (File.Exists(Path.Combine(directory, relative)))
                        throw new InvalidOperationException("检测到已有加载组件，请选择已正确配置 BepInEx 5 的游戏目录。");
                }
                CopyDirectory(temporary, directory);
            }
            finally
            {
                if (Directory.Exists(temporary)) Directory.Delete(temporary, true);
            }
        }

        private static void CopyDirectory(string source, string destination)
        {
            Directory.CreateDirectory(destination);
            foreach (string file in Directory.GetFiles(source))
                File.Copy(file, Path.Combine(destination, Path.GetFileName(file)), true);
            foreach (string child in Directory.GetDirectories(source))
                CopyDirectory(child, Path.Combine(destination, Path.GetFileName(child)));
        }
    }
}
