using System;
using System.IO;
using System.Web.Script.Serialization;
using BazzarSpectate;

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
    }
}
