using System;
using System.IO;
using System.Web.Script.Serialization;
using BazaarSpectate;
using Newtonsoft.Json;

internal static class CardSnapshotWireTests
{
    private static void Main(string[] args)
    {
        var json = new JavaScriptSerializer();
        var fixture = json.DeserializeObject(File.ReadAllText(args[0])) as System.Collections.Generic.Dictionary<string, object>;
        string payload = json.Serialize(fixture["snapshot"]);
        string command = CardSnapshotWire.Encode(payload, (action, value) => json.Serialize(new { action, value }));
        if (command == null || !command.Contains("焚毁机器人") || !command.Contains("visibleCards"))
            throw new InvalidOperationException("The shared fixture did not survive encoding.");
        string unicode = new string('中', CardSnapshotWire.MaxSnapshotBytes / 3);
        if (CardSnapshotWire.Encode(unicode, (action, value) => value) == null ||
            CardSnapshotWire.Encode(unicode + "中文", (action, value) => value) != null ||
            CardSnapshotWire.Encode(payload, (action, value) => new string('x', CardSnapshotWire.MaxCommandBytes + 1)) != null)
            throw new InvalidOperationException("The UTF-8 limits did not reject the expected input.");
        Console.WriteLine("Shared card fixture and both UTF-8 byte limits passed.");
        var state = SpectateGameState.Read(json.Serialize(fixture["state"]));
        if (!state.hostReady || state.status != "正在启动游戏共享…" || state.roomLimit != 4 ||
            state.recordVoice || state.recordSound || state.recordFileType != "mkv" || state.laserKeys[1] != 90 ||
            state.mics.Length != 1 || state.mics[0].name != "麦克风" ||
            state.sharingBitrate != "16" || state.shareBitrates.Length != 0 ||
            state.sharingFrameRate != "30" || state.shareFrameRates.Length != 2 ||
            state.shareFrameRates[0].id != "60" || state.shareFrameRates[1].id != "30" ||
            state.sharingResolution != "1080" || state.shareResolutions.Length != 3 ||
            state.shareResolutions[0].id != "1440" || state.shareResolutions[2].id != "720")
            throw new InvalidOperationException("The current state fixture did not survive decoding.");
        var legacy = SpectateGameState.Read(json.Serialize(fixture["legacyState"]));
        if (legacy.hostReady || legacy.status != "房间已关闭" || legacy.roomLimit != 4 ||
            !legacy.recordVoice || !legacy.recordSound || legacy.watching || legacy.recordFileType != "mp4" || legacy.recordResolution != "1080" ||
            legacy.laserKeys[0] != 0x12 || legacy.mics.Length != 0 ||
            legacy.sharingBitrate != "8" || legacy.shareBitrates.Length != 0 ||
            legacy.sharingResolution != "1440" || legacy.shareResolutions.Length != 0 ||
            legacy.sharingFrameRate != "60" || legacy.shareFrameRates.Length != 0)
            throw new InvalidOperationException("Missing or null legacy fields did not retain defaults.");
        var spectator = SpectateGameState.Read("{\"joined\":true,\"watching\":true}");
        if (!spectator.watching)
            throw new InvalidOperationException("The companion's viewer mode was not decoded.");
        try
        {
            SpectateGameState.Read("{ invalid");
            throw new InvalidOperationException("A malformed state snapshot was accepted.");
        }
        catch (JsonException) { }
        Console.WriteLine("Current and legacy companion state, defaults and malformed input passed.");
    }
}
