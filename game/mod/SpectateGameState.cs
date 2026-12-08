using Newtonsoft.Json;

namespace BazaarSpectate
{
    internal sealed class SpectateGameState
    {
        private static readonly JsonSerializerSettings ReaderSettings = new JsonSerializerSettings
        {
            NullValueHandling = NullValueHandling.Ignore,
            MetadataPropertyHandling = MetadataPropertyHandling.Ignore
        };

        internal static SpectateGameState Read(string json) =>
            JsonConvert.DeserializeObject<SpectateGameState>(json, ReaderSettings);

        public bool hosting, hostReady, joining, joined, watching, mirror = true, showFps = true, recording, recordSound = true, devicesListed;
        public string status = "", name = "", version = "", micId = "", speakerId = "", cameraId = "";
        public string recordingFolder = "", recorded = "", recordFileType = "mp4", recordResolution = "1080";
        public string sharingResolution = "1440";
        public string sharingFrameRate = "60";
        public string sharingBitrate = "8";
        public float volume = 1, maxGameVolume = 1, roomVoiceVolume = 1.25f;
        public SpectateDevice[] recordResolutions = new SpectateDevice[0], recordFormats = new SpectateDevice[0];
        public SpectateDevice[] shareResolutions = new SpectateDevice[0];
        public SpectateDevice[] shareFrameRates = new SpectateDevice[0];
        public SpectateDevice[] shareBitrates = new SpectateDevice[0];
        public int deviceFailures;
        public int roomLimit = 4;
        public bool recordVoice = true;
        public bool settingsOpen, settingsProtected, updateAvailable;
        public bool laserAvailable;
        public uint companionPid;
        public int[] laserKeys = new[] { 0x12 };
        public string updateMessage = "";
        public SpectateDevice[] mics = new SpectateDevice[0], speakers = new SpectateDevice[0], cameras = new SpectateDevice[0];
    }

    internal sealed class SpectateDevice
    {
        public string id, name;
        public bool missing;
    }
}
