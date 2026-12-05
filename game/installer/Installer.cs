using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Security.Cryptography;
using System.Text.RegularExpressions;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Win32;

namespace BazaarSpectate.Installer
{
    internal static class Program
    {
        private const string Product = "Bazaar Spectate";
        private const string LoaderArchive = "BepInEx_win_x64_5.4.23.5.zip";
        private const string LoaderHash = "82F9878551030F54657792C0740D9D51A09500EEAE1FBA21106B0C441E6732C4";

        [STAThread]
        private static void Main(string[] args)
        {
            Application.EnableVisualStyles();
            try
            {
                bool unattended = args.Length == 2 && args[0] == "--install-game";
                if (args.Length != 0 && !unattended) throw new ArgumentException("安装参数无效。");
                string directory = unattended ? args[1] : SelectDirectory(SteamGames().Distinct(StringComparer.OrdinalIgnoreCase).ToArray());
                if (directory == null) return;
                directory = Path.GetFullPath(directory);
                if (!IsGame(directory))
                    throw new InvalidOperationException("所选目录须包含 TheBazaar.exe 和 TheBazaar_Data。");
                Install(directory);
                if (!unattended)
                    MessageBox.Show("安装完成。照常启动游戏，然后在主菜单打开「菜单 → 观战」。",
                                    Product, MessageBoxButtons.OK, MessageBoxIcon.Information);
            }
            catch (Exception error)
            {
                if (args.Length == 0) MessageBox.Show(error.Message, Product, MessageBoxButtons.OK, MessageBoxIcon.Error);
                else Console.Error.WriteLine(error.Message);
                Environment.ExitCode = 1;
            }
        }

        private static void Install(string game)
        {
            string package = AppDomain.CurrentDomain.BaseDirectory;
            string loader = Path.Combine(game, "BepInEx");
            string target = Path.Combine(loader, "plugins", "BazzarSpectate");
            string manifest = Path.Combine(package, "package-manifest.txt");
            if (!File.Exists(manifest)) throw new IOException("请先完整解压安装包。");

            using (var operation = new Mutex(false, PluginInstall.UpdateMutex))
            {
                try
                {
                    if (!operation.WaitOne(0)) throw new IOException("另一个观战安装或更新正在运行。");
                }
                catch (AbandonedMutexException) { }

                if (PluginInstall.InUse(target)) throw new IOException("请先关闭《The Bazaar》和观战，再运行安装程序。");
                string work = Path.Combine(game, ".sp-" + Path.GetRandomFileName());
                string staged = Path.Combine(work, "next");
                string previous = Path.Combine(work, "previous");
                bool committed = false;
                try
                {
                    using (var reader = File.OpenText(manifest))
                    {
                        string version = reader.ReadLine();
                        Version offered = PluginInstall.ParseVersion(version, "安装包版本无效。");
                        PluginInstall.EnsureNotOlder(target, offered);
                        var files = PluginInstall.ReadFiles(reader);
                        if (!files.ContainsKey("media/" + PluginInstall.UpdaterFile) ||
                            !files.ContainsKey("media/spectate-game-bridge.exe"))
                            throw new IOException("完整安装包缺少观战助手或更新器。");
                        PluginInstall.StageLocal(Path.Combine(package, "BazzarSpectate"), staged, version, files);
                    }
                    if (!File.Exists(Path.Combine(loader, "core", "BepInEx.dll"))) InstallLoader(game);
                    Directory.CreateDirectory(Path.GetDirectoryName(target));
                    if (PluginInstall.InUse(target)) throw new IOException("游戏已启动，安装已取消。");
                    string updater = Path.Combine(loader, PluginInstall.UpdaterFile);
                    string nextUpdater = Path.Combine(work, PluginInstall.UpdaterFile);
                    File.Copy(Path.Combine(staged, "media", PluginInstall.UpdaterFile), nextUpdater);
                    PluginInstall.Replace(target, staged, previous, () =>
                    {
                        if (File.Exists(updater)) File.Replace(nextUpdater, updater, null);
                        else File.Move(nextUpdater, updater);
                    });
                    committed = true;
                }
                finally
                {
                    // Retain the previous copy if a second I/O failure interrupted rollback.
                    if ((committed || !Directory.Exists(previous)) && Directory.Exists(work))
                    {
                        try { Directory.Delete(work, true); }
                        catch (IOException) { }
                        catch (UnauthorizedAccessException) { }
                    }
                    operation.ReleaseMutex();
                }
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
