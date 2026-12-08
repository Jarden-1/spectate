using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Net;
using System.Net.Cache;
using System.Text;
using System.Windows.Forms;
using static BazaarSpectate.Installer.PluginInstall;

namespace BazaarSpectate.Installer
{
    internal static class TestUpdater
    {
        private const string Product = "Bazaar Spectate 测试版更新";
        private const string DefaultSource = "https://bazaar.zhanghaoyang.cn/test-update";
        private const string LegacyDefaultSource = "https://bazzar.zhanghaoyang.cn/test-update";
        private const string Manifest = "manifest.txt";
        private const string StatusFile = "BazzarSpectate.update-status.txt";

        [STAThread]
        private static void Main(string[] args)
        {
            if (args.Length == 1 && args[0] == "--probe-from-game")
            {
                Probe();
                return;
            }
            Application.EnableVisualStyles();
            // Older companions read the shared status file instead of the probe's stdout.
            bool legacyCheck = args.Length == 1 && args[0] == "--check-from-game";
            bool uninstall = args.Length == 1 && args[0] == "--uninstall-from-game";
            bool fromGame = legacyCheck || uninstall || (args.Length == 1 && args[0] == "--from-game");
            try
            {
                string loader = AppDomain.CurrentDomain.BaseDirectory;
                string target = Path.Combine(loader, "plugins", "BazzarSpectate");
                bool automated = args.Length == 2 && args[0] == "--apply-source";
                if (args.Length != 0 && !automated && !fromGame)
                    throw new InvalidOperationException("更新启动参数无效。");

                string sourceFile = Path.Combine(loader, "BazzarSpectate.update-source.txt");
                using (var operation = new System.Threading.Mutex(false, UpdateMutex))
                {
                    try
                    {
                        if (!operation.WaitOne(0))
                        {
                            if (uninstall)
                                Report("已有安装或更新任务，请完成后再卸载。");
                            else if (fromGame && !legacyCheck)
                                Report("已有更新任务在运行。下载完成后，退出游戏即可应用。");
                            return;
                        }
                    }
                    catch (System.Threading.AbandonedMutexException) { }
                    try
                    {
                        if (uninstall)
                        {
                            UninstallAfterExit(target);
                            return;
                        }
                        if (!legacyCheck) RecoverInterruptedReplace(target);
                        string current = ReadVersion(target);
                        string saved = File.Exists(sourceFile) ? File.ReadAllText(sourceFile).Trim() : "";
                        string source = automated ? args[1] : fromGame
                            ? ResolveSavedSource(saved)
                            : SelectSource(saved, current ?? "旧版");
                        if (string.IsNullOrWhiteSpace(source))
                        {
                            if (fromGame) Report("未设置测试渠道。");
                            return;
                        }
                        var open = OpenSource(source);
                        if (!automated) File.WriteAllText(sourceFile, source.Trim());
                        Report("正在检查测试版…");
                        string result = legacyCheck ? Check(open, current) : Update(target, open, current, automated);
                        Report(result);
                        if (!automated && !fromGame)
                        {
                            MessageBox.Show(result, Product, MessageBoxButtons.OK, MessageBoxIcon.Information);
                        }
                    }
                    finally { operation.ReleaseMutex(); }
                }
            }
            catch (OperationCanceledException) { }
            catch (Exception error)
            {
                if (uninstall) Report("卸载失败：" + error.Message);
                else if (fromGame) Report("更新失败：" + error.Message);
                else if (args.Length == 0)
                    MessageBox.Show(error.Message, Product, MessageBoxButtons.OK, MessageBoxIcon.Error);
                Environment.ExitCode = 1;
            }
        }

        private static void UninstallAfterExit(string target)
        {
            Directory.SetCurrentDirectory(AppDomain.CurrentDomain.BaseDirectory);
            if (!Report("已确认卸载，退出游戏后自动移除观战插件。"))
                throw new IOException("无法写入卸载状态，插件已保留。");
            for (int attempt = 0; ; ++attempt)
            {
                while (InUse(target)) System.Threading.Thread.Sleep(250);
                try { RemoveInstalledPlugin(AppDomain.CurrentDomain.BaseDirectory); }
                catch (Exception error) when (attempt < 8 && IsTemporarilyLocked(error))
                {
                    System.Threading.Thread.Sleep(250);
                    continue;
                }
                Report("观战插件已卸载。");
                return;
            }
        }

        private static void Probe()
        {
            string status;
            try
            {
                string loader = AppDomain.CurrentDomain.BaseDirectory;
                string sourceFile = Path.Combine(loader, "BazzarSpectate.update-source.txt");
                string saved = File.Exists(sourceFile) ? File.ReadAllText(sourceFile).Trim() : "";
                string current = ReadVersion(Path.Combine(loader, "plugins", "BazzarSpectate"));
                status = Check(OpenSource(ResolveSavedSource(saved), 8000), current);
            }
            catch (WebException error) when (error.Status == WebExceptionStatus.Timeout)
            {
                status = "检查更新超时，请重试。";
            }
            catch (Exception error)
            {
                status = "检查更新失败：" + error.Message;
                Environment.ExitCode = 1;
            }
            using (var output = new StreamWriter(Console.OpenStandardOutput(), new UTF8Encoding(false)))
                output.WriteLine(status);
        }

        private static string ResolveSavedSource(string saved)
        {
            return saved.Length == 0 || string.Equals(saved.TrimEnd('/'), LegacyDefaultSource, StringComparison.OrdinalIgnoreCase)
                ? DefaultSource : saved;
        }

        private static string SelectSource(string saved, string current)
        {
            using (var dialog = new Form
            {
                Text = Product, Width = 570, Height = 175, StartPosition = FormStartPosition.CenterScreen,
                FormBorderStyle = FormBorderStyle.FixedDialog, MaximizeBox = false, MinimizeBox = false
            })
            {
                var input = new TextBox { Left = 16, Top = 54, Width = 520,
                    Text = ResolveSavedSource(saved) };
                var label = new Label { Left = 16, Top = 14, Width = 520, Height = 34,
                    Text = "当前版本  " + current + "\r\n测试渠道地址（HTTPS 或本地测试目录）" };
                var apply = new Button { Left = 336, Top = 89, Width = 112, Height = 28,
                    Text = "检查更新", DialogResult = DialogResult.OK };
                var cancel = new Button { Left = 456, Top = 89, Width = 80, Height = 28,
                    Text = "取消", DialogResult = DialogResult.Cancel };
                dialog.Controls.AddRange(new Control[] { label, input, apply, cancel });
                dialog.AcceptButton = apply;
                dialog.CancelButton = cancel;
                return dialog.ShowDialog() == DialogResult.OK ? input.Text.Trim() : null;
            }
        }

        private static bool Report(string message)
        {
            string path = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, StatusFile);
            string pending = path + "." + Process.GetCurrentProcess().Id + ".tmp";
            try
            {
                File.WriteAllText(pending, message);
                if (File.Exists(path)) File.Replace(pending, path, null);
                else File.Move(pending, path);
                return true;
            }
            catch (IOException) { return false; }
            catch (UnauthorizedAccessException) { return false; }
        }

        private static Func<string, Stream> OpenSource(string text, int timeout = 20000)
        {
            text = text.Trim();
            if (Directory.Exists(text))
            {
                string folder = Path.GetFullPath(text);
                return relative => File.OpenRead(Path.Combine(folder, relative));
            }
            Uri address;
            if (!Uri.TryCreate(text.TrimEnd('/') + "/", UriKind.Absolute, out address) ||
                address.Scheme != Uri.UriSchemeHttps || address.UserInfo.Length != 0 ||
                address.Query.Length != 0 || address.Fragment.Length != 0)
                throw new InvalidOperationException("请输入 HTTPS 渠道地址，或选择有效的本地目录。");

            ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12;
            return relative =>
            {
                var request = (HttpWebRequest)WebRequest.Create(new Uri(address, relative));
                request.AllowAutoRedirect = false;
                if (relative == Manifest)
                    request.CachePolicy = new HttpRequestCachePolicy(HttpRequestCacheLevel.Revalidate);
                request.Timeout = timeout;
                request.ReadWriteTimeout = timeout;
                var response = (HttpWebResponse)request.GetResponse();
                if (response.StatusCode == HttpStatusCode.OK) return response.GetResponseStream();
                response.Dispose();
                throw new IOException("更新渠道返回无效响应。");
            };
        }

        private static string UpToDate(string current)
        {
            return "当前已安装 " + current + "，无需更新。";
        }

        private static string OlderChannel(string current, string offered)
        {
            return "当前已安装 " + current + "，测试渠道为 " + offered + "，已保留当前版本。";
        }

        private static StreamReader OpenManifest(Func<string, Stream> open, out string version, out Version offered)
        {
            var buffer = new MemoryStream();
            try
            {
                using (var input = open(Manifest))
                    CopyBounded(input, buffer, 1024 * 1024);
                buffer.Position = 0;
                var reader = new StreamReader(buffer);
                version = reader.ReadLine();
                offered = ParseVersion(version, "更新清单里的版本号无效。");
                return reader;
            }
            catch
            {
                buffer.Dispose();
                throw;
            }
        }

        private static string Check(Func<string, Stream> open, string current)
        {
            using (OpenManifest(open, out string version, out Version offered))
            {
                if (current == null) return "available|" + version;
                int order = offered.CompareTo(ParseVersion(current, "已安装的版本号无效。"));
                if (order > 0) return "available|" + version;
                return order < 0 ? OlderChannel(current, version) : UpToDate(current);
            }
        }

        private static string Update(string target, Func<string, Stream> open, string current, bool automated)
        {
            if (!File.Exists(Path.Combine(target, "BazzarSpectate.dll")))
                throw new InvalidOperationException("请先运行一次完整安装包。");

            string version;
            Version offered;
            Dictionary<string, string> files;
            using (var reader = OpenManifest(open, out version, out offered))
            {
                if (current != null)
                {
                    int order = offered.CompareTo(ParseVersion(current, "已安装的版本号无效。"));
                    if (order < 0) return OlderChannel(current, version);
                    if (order == 0 && !automated) return UpToDate(current);
                }
                files = ReadFiles(reader);
            }

            bool matches = version == current;
            if (matches)
                foreach (var file in files)
                    if (!HashMatches(Path.Combine(target, file.Key), file.Value)) { matches = false; break; }
            if (matches) return UpToDate(current);

            string work = Path.Combine(AppDomain.CurrentDomain.BaseDirectory,
                ".su-" + Path.GetRandomFileName());
            string staged = Path.Combine(work, "next");
            Directory.CreateDirectory(staged);
            try
            {
                Report("正在下载并校验 " + version + "…");
                foreach (var file in files)
                {
                    string destination = Path.Combine(staged, file.Key);
                    Directory.CreateDirectory(Path.GetDirectoryName(destination));
                    string installed = Path.Combine(target, file.Key);
                    if (HashMatches(installed, file.Value))
                        File.Copy(installed, destination);
                    else
                        using (var input = open("objects/" + file.Value))
                        using (var output = File.Create(destination))
                            CopyBounded(input, output, 500L * 1024 * 1024);
                    if (!HashMatches(destination, file.Value))
                        throw new IOException("文件校验失败，当前版本已保留。" + Environment.NewLine + file.Key);
                }
                if (File.ReadAllText(Path.Combine(staged, VersionFile)).Trim() != version)
                    throw new IOException("版本文件与清单不一致。");
                return ApplyStagedUpdate(target, staged, version, offered, current, automated);
            }
            finally
            {
                if (Directory.Exists(work))
                {
                    try { Directory.Delete(work, true); }
                    catch (IOException) { }
                    catch (UnauthorizedAccessException) { }
                }
            }
        }

        private static string ApplyStagedUpdate(string target, string staged,
            string version, Version offered, string current, bool automated)
        {
            // Source paths have already been resolved. Release any inherited working-directory lock before moving the plugin.
            Directory.SetCurrentDirectory(AppDomain.CurrentDomain.BaseDirectory);
            for (int attempt = 0; ; ++attempt)
            {
                if (InUse(target))
                {
                    if (automated) throw new IOException("游戏正在运行，未替换文件。");
                    Report(version + " 已下载，退出游戏后自动应用。");
                    while (InUse(target)) System.Threading.Thread.Sleep(250);
                }

                RecoverInterruptedReplace(target);
                string installedVersion = ReadVersion(target);
                if (installedVersion != null)
                {
                    int order = offered.CompareTo(ParseVersion(installedVersion, "已安装的版本号无效。"));
                    if (order < 0) return OlderChannel(installedVersion, version);
                    if (order == 0 && (!automated || installedVersion != current))
                        return UpToDate(installedVersion);
                }

                Report("正在安装 " + version + "…");
                try { Replace(target, staged); }
                catch (Exception error) when (attempt < 8 && Directory.Exists(target) && Directory.Exists(staged) && IsTemporarilyLocked(error))
                {
                    System.Threading.Thread.Sleep(250);
                    continue;
                }
                return "已更新到 " + version + "，下次启动时生效。";
            }
        }

        private static bool IsTemporarilyLocked(Exception error)
        {
            int code = error.HResult & 0xffff;
            return code == 5 || code == 32 || code == 33;
        }

        private static void CopyBounded(Stream input, Stream output, long limit)
        {
            var bytes = new byte[65536];
            long count = 0;
            int read;
            while ((read = input.Read(bytes, 0, bytes.Length)) != 0)
            {
                count += read;
                if (count > limit) throw new IOException("更新文件超出大小限制。");
                output.Write(bytes, 0, read);
            }
        }
    }
}
