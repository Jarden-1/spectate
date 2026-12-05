using System;
using System.Diagnostics;

namespace BazaarSpectate.Installer
{
    internal static class GameProcess
    {
        internal static bool IsRunning()
        {
            var processes = Process.GetProcessesByName("TheBazaar");
            try
            {
                foreach (var process in processes)
                {
                    try
                    {
                        // Windows can still list an exited process whose handle another app holds.
                        if (process.Threads.Count != 0) return true;
                    }
                    catch (InvalidOperationException) { }
                }
                return false;
            }
            finally
            {
                foreach (var process in processes) process.Dispose();
            }
        }
    }
}
