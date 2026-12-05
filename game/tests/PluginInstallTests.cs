using System;
using System.Collections.Generic;
using System.IO;
using System.Security.Cryptography;
using BazaarSpectate.Installer;

internal static class PluginInstallTests
{
    private static void Main()
    {
        string work = Path.Combine(Path.GetTempPath(), "SpectateInstallTest-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(work);
        try
        {
            string loader = Path.Combine(work, "BepInEx");
            string target = Path.Combine(loader, "plugins", "BazzarSpectate");
            string recovery = Path.Combine(loader, "BazzarSpectate.previous");
            Directory.CreateDirectory(Path.GetDirectoryName(target));
            string stage = Path.Combine(work, "next");
            string payload = Path.Combine(work, "payload");
            Directory.CreateDirectory(payload);
            File.WriteAllText(Path.Combine(payload, PluginInstall.VersionFile), "0.3.0-dev.30");
            File.WriteAllText(Path.Combine(payload, "BazzarSpectate.dll"), "fixture");
            File.WriteAllText(Path.Combine(payload, "obsolete.txt"), "unused");
            var files = new Dictionary<string, string>();
            foreach (string relative in new[] { PluginInstall.VersionFile, "BazzarSpectate.dll" })
            {
                using (var sha = SHA256.Create())
                using (var source = File.OpenRead(Path.Combine(payload, relative)))
                    files.Add(relative, BitConverter.ToString(sha.ComputeHash(source)).Replace("-", ""));
            }

            PluginInstall.StageLocal(payload, stage, "0.3.0-dev.30", files);
            Check(!File.Exists(Path.Combine(stage, "obsolete.txt")), "Unlisted files reached staging");
            PluginInstall.Replace(target, stage);
            Check(PluginInstall.ReadVersion(target) == "0.3.0-dev.30", "First installation failed");
            ExpectFailure(() => PluginInstall.EnsureNotOlder(target, new Version(0, 3, 0, 29)));
            PluginInstall.EnsureNotOlder(target, new Version(0, 3, 0, 30));

            Directory.CreateDirectory(stage);
            File.WriteAllText(Path.Combine(stage, PluginInstall.VersionFile), "0.3.0-dev.31");
            ExpectFailure(() => PluginInstall.Replace(target, stage, () =>
            {
                Check(PluginInstall.ReadVersion(recovery) == "0.3.0-dev.30", "Rollback copy is not in the durable recovery location");
                Check(PluginInstall.ReadVersion(target) == "0.3.0-dev.31", "Replacement is not visible during commit");
                throw new IOException("updater locked");
            }));
            Check(PluginInstall.ReadVersion(target) == "0.3.0-dev.30", "Commit failure did not restore the old installation");
            Check(PluginInstall.ReadVersion(stage) == "0.3.0-dev.31", "Rollback did not return the staged copy");

            File.WriteAllText(Path.Combine(payload, "BazzarSpectate.dll"), "damaged");
            ExpectFailure(() => PluginInstall.StageLocal(payload, Path.Combine(work, "corrupt"), "0.3.0-dev.30", files));
            Check(PluginInstall.ReadVersion(target) == "0.3.0-dev.30", "A bad package touched the installation");
            // Reconstruct the state after a process exits between the two directory renames.
            Directory.Move(target, recovery);
            PluginInstall.RecoverInterruptedReplace(target);
            PluginInstall.RecoverInterruptedReplace(target);
            Check(PluginInstall.ReadVersion(target) == "0.3.0-dev.30", "The interrupted replacement was not recovered");
            Check(File.ReadAllText(Path.Combine(target, "BazzarSpectate.dll")) == "fixture", "Recovery did not restore plugin contents");
            ExpectFailure(() => PluginInstall.EnsureNotOlder(target, new Version(0, 3, 0, 29)));

            // A complete active directory wins if the process exited after promoting the verified stage.
            Directory.Move(target, recovery);
            Directory.Move(stage, target);
            PluginInstall.RecoverInterruptedReplace(target);
            Check(PluginInstall.ReadVersion(target) == "0.3.0-dev.31", "Recovery replaced a complete active installation");
            Check(PluginInstall.ReadVersion(recovery) == "0.3.0-dev.30", "Recovery discarded the previous copy");

            Directory.CreateDirectory(stage);
            File.WriteAllText(Path.Combine(stage, PluginInstall.VersionFile), "0.3.0-dev.32");
            PluginInstall.Replace(target, stage);
            Check(PluginInstall.ReadVersion(target) == "0.3.0-dev.32", "A stale recovery copy blocked the next replacement");
            Console.WriteLine("Installer staging, downgrade guard, rollback and interrupted replacement recovery passed.");
        }
        finally
        {
            Directory.Delete(work, true);
        }
    }

    private static void ExpectFailure(Action action)
    {
        try { action(); }
        catch (IOException) { return; }
        throw new Exception("Expected an I/O failure");
    }

    private static void Check(bool ok, string message)
    {
        if (!ok) throw new Exception(message);
    }
}
