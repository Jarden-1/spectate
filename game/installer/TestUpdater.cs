using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Net;
using System.Security.Cryptography;
using System.Text.RegularExpressions;
using System.Windows.Forms;

namespace BazzarSpectate.Installer
{
    internal static class TestUpdater
    {
        private const string Product = "Bazzar Spectate 测试版更新";
        private const string Manifest = "manifest.txt";
        private const string VersionFile = "test-version.txt";
        private static readonly Regex VersionPattern = new Regex(@"\A\d+\.\d+\.\d+-dev\.\d+\z");
        private static readonly Regex HashPattern = new Regex(@"\A[0-9a-f]{64}\z");
        private static readonly Regex SegmentPattern = new Regex(@"\A[A-Za-z0-9_. -]+\z");

        [STAThread]
        private static void Main(string[] args)
        {
            Application.EnableVisualStyles();
            try
            {
                string loader = AppDomain.CurrentDomain.BaseDirectory;
                string target = Path.Combine(loader, "plugins", "BazzarSpectate");
                bool automated = args.Length == 2 && args[0] == "--apply-source";
                if (args.Length != 0 && !automated)
                    throw new InvalidOperationException("更新启动参数无效。");

                string sourceFile = Path.Combine(loader, "BazzarSpectate.update-source.txt");
                string current = File.Exists(Path.Combine(target, VersionFile))
                    ? File.ReadAllText(Path.Combine(target, VersionFile)).Trim() : "旧版";
                string source = automated ? args[1] : SelectSource(sourceFile, current);
                if (string.IsNullOrWhiteSpace(source)) return;

                using (var operation = new System.Threading.Mutex(false, "Local\\BazzarSpectateUpdate"))
                {
                    try
                    {
                        if (!operation.WaitOne(0))
                            throw new InvalidOperationException("另一个更新已在进行。");
                    }
                    catch (System.Threading.AbandonedMutexException) { }
                    try
                    {
                        WaitForGameExit(automated);
                        bool changed = Update(target, OpenSource(source), current);
                        if (!automated)
                        {
                            File.WriteAllText(sourceFile, source.Trim());
                            MessageBox.Show(changed ? "已更新。现在可以启动游戏。" : "当前已经是此测试渠道的版本。",
                                Product, MessageBoxButtons.OK, MessageBoxIcon.Information);
                        }
                    }
                    finally { operation.ReleaseMutex(); }
                }
            }
            catch (OperationCanceledException) { }
            catch (Exception error)
            {
                if (args.Length == 0)
                    MessageBox.Show(error.Message, Product, MessageBoxButtons.OK, MessageBoxIcon.Error);
                Environment.ExitCode = 1;
            }
        }

        private static string SelectSource(string config, string current)
        {
            using (var dialog = new Form
            {
                Text = Product, Width = 570, Height = 175, StartPosition = FormStartPosition.CenterScreen,
                FormBorderStyle = FormBorderStyle.FixedDialog, MaximizeBox = false, MinimizeBox = false
            })
            {
                var input = new TextBox { Left = 16, Top = 54, Width = 520,
                    Text = File.Exists(config) ? File.ReadAllText(config).Trim() : "" };
                var label = new Label { Left = 16, Top = 14, Width = 520, Height = 34,
                    Text = "当前版本  " + current + "\r\n测试渠道地址（HTTPS 或本地测试目录）" };
                var apply = new Button { Left = 336, Top = 89, Width = 112, Height = 28,
                    Text = "检查并更新", DialogResult = DialogResult.OK };
                var cancel = new Button { Left = 456, Top = 89, Width = 80, Height = 28,
                    Text = "取消", DialogResult = DialogResult.Cancel };
                dialog.Controls.AddRange(new Control[] { label, input, apply, cancel });
                dialog.AcceptButton = apply;
                dialog.CancelButton = cancel;
                return dialog.ShowDialog() == DialogResult.OK ? input.Text.Trim() : null;
            }
        }

        private static void WaitForGameExit(bool automated)
        {
            while (GameRunning())
            {
                if (automated) throw new InvalidOperationException("游戏仍在运行。");
                if (MessageBox.Show("请先退出《The Bazaar》，再点重试。", Product,
                        MessageBoxButtons.RetryCancel, MessageBoxIcon.Information) != DialogResult.Retry)
                    throw new OperationCanceledException();
            }
        }

        private static bool GameRunning()
        {
            var games = Process.GetProcessesByName("TheBazaar");
            foreach (var game in games) game.Dispose();
            return games.Length != 0;
        }

        private static Func<string, Stream> OpenSource(string text)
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
                request.Timeout = 20000;
                request.ReadWriteTimeout = 20000;
                var response = (HttpWebResponse)request.GetResponse();
                if (response.StatusCode == HttpStatusCode.OK) return response.GetResponseStream();
                response.Dispose();
                throw new IOException("更新渠道返回无效响应。");
            };
        }

        private static bool Update(string target, Func<string, Stream> open, string current)
        {
            if (!File.Exists(Path.Combine(target, "BazzarSpectate.dll")))
                throw new InvalidOperationException("请先运行一次完整安装包。");

            string version;
            var files = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            using (var input = open(Manifest))
            using (var buffer = new MemoryStream())
            {
                CopyBounded(input, buffer, 1024 * 1024);
                buffer.Position = 0;
                using (var reader = new StreamReader(buffer))
                {
                    version = reader.ReadLine();
                    if (version == null || !VersionPattern.IsMatch(version))
                        throw new IOException("更新清单里的版本号无效。");
                    string line;
                    while ((line = reader.ReadLine()) != null)
                    {
                        if (line.Length < 66 || line[64] != '\t' || files.Count >= 2000)
                            throw new IOException("更新清单格式无效。");
                        string hash = line.Substring(0, 64);
                        string relative = line.Substring(65);
                        ValidatePath(relative);
                        if (!HashPattern.IsMatch(hash) || files.ContainsKey(relative))
                            throw new IOException("更新清单包含无效或重复的文件。");
                        files.Add(relative, hash);
                    }
                }
            }
            if (!files.ContainsKey("BazzarSpectate.dll") || !files.ContainsKey(VersionFile) ||
                !files.ContainsKey("companion/ratcast.exe") ||
                !files.ContainsKey("companion/plugins/platforms/qwindows.dll"))
                throw new IOException("测试版缺少启动文件。");

            bool matches = version == current;
            if (matches)
                foreach (var file in files)
                    if (!HashMatches(Path.Combine(target, file.Key), file.Value)) { matches = false; break; }
            if (matches) return false;

            string work = Path.Combine(AppDomain.CurrentDomain.BaseDirectory,
                ".spectate-update-" + Guid.NewGuid().ToString("N"));
            string staged = Path.Combine(work, "next");
            string previous = Path.Combine(work, "previous");
            Directory.CreateDirectory(staged);
            try
            {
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
                if (GameRunning())
                    throw new IOException("更新时游戏被重新打开，请关闭后重试。");
                Directory.Move(target, previous);
                try { Directory.Move(staged, target); }
                catch
                {
                    Directory.Move(previous, target);
                    throw;
                }
                return true;
            }
            finally
            {
                if (Directory.Exists(target) && Directory.Exists(work))
                {
                    try { Directory.Delete(work, true); }
                    catch (IOException) { }
                    catch (UnauthorizedAccessException) { }
                }
            }
        }

        private static void ValidatePath(string relative)
        {
            if (relative == "BazzarSpectate.dll" || relative == VersionFile || relative == "LICENSE") return;
            string[] segments = relative.Split('/');
            if (segments.Length < 2 ||
                (segments[0] != "companion" && segments[0] != "media" && segments[0] != "licenses"))
                throw new IOException("更新清单包含未知文件。");
            foreach (string segment in segments)
            {
                if (!SegmentPattern.IsMatch(segment) || segment.EndsWith(".") || segment.EndsWith(" ") ||
                    Regex.IsMatch(segment, @"\A(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(?:\.|\z)",
                        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant))
                    throw new IOException("更新清单包含无效路径。");
            }
        }

        private static bool HashMatches(string path, string expected)
        {
            if (!File.Exists(path)) return false;
            using (var sha = SHA256.Create())
            using (var stream = File.OpenRead(path))
            {
                string hash = BitConverter.ToString(sha.ComputeHash(stream)).Replace("-", "");
                return string.Equals(hash, expected, StringComparison.OrdinalIgnoreCase);
            }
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
