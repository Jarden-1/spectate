package spectate.mobile;

import android.Manifest;
import android.content.Context;
import android.content.pm.PackageManager;
import android.media.AudioFormat;
import android.media.AudioRecord;
import android.media.AudioRecordingConfiguration;
import android.media.MediaRecorder;
import android.os.SystemClock;
import android.util.Log;

/** The microphone is acquired only after the user explicitly enables it. */
public final class MicrophoneRecorder {
    private static final String TAG = "SpectateMic";
    // AudioRecord reserves the small negative codes used by read().
    private static final int SILENCED = -100;

    private final AudioRecord record;
    private long nextPolicyCheck;

    private MicrophoneRecorder(AudioRecord record) {
        this.record = record;
    }

    public static MicrophoneRecorder open(Context context, int rate, int channels) {
        if (context.checkSelfPermission(Manifest.permission.RECORD_AUDIO)
                != PackageManager.PERMISSION_GRANTED) return null;
        int channelMask = channels == 1 ? AudioFormat.CHANNEL_IN_MONO : AudioFormat.CHANNEL_IN_STEREO;
        int minimum = AudioRecord.getMinBufferSize(rate, channelMask, AudioFormat.ENCODING_PCM_16BIT);
        if (minimum <= 0) {
            Log.w(TAG, "Unsupported microphone format: " + rate + "Hz / " + channels);
            return null;
        }
        int bytes = Math.max(minimum, rate * channels * 2 / 10);
        for (int source : new int[] {MediaRecorder.AudioSource.VOICE_COMMUNICATION,
                                     MediaRecorder.AudioSource.MIC}) {
            AudioRecord attempt = null;
            boolean opened = false;
            try {
                attempt = new AudioRecord.Builder()
                        .setAudioSource(source)
                        .setAudioFormat(new AudioFormat.Builder()
                                .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                                .setSampleRate(rate).setChannelMask(channelMask).build())
                        .setBufferSizeInBytes(bytes)
                        .build();
                if (attempt.getState() == AudioRecord.STATE_INITIALIZED) {
                    attempt.startRecording();
                    opened = attempt.getRecordingState() == AudioRecord.RECORDSTATE_RECORDING;
                    if (opened) return new MicrophoneRecorder(attempt);
                }
            } catch (RuntimeException error) {
                Log.w(TAG, "Could not start microphone source " + source, error);
            } finally {
                if (!opened && attempt != null) attempt.release();
            }
        }
        return null;
    }

    public int read(short[] samples) {
        try {
            long now = SystemClock.uptimeMillis();
            if (now >= nextPolicyCheck) {
                nextPolicyCheck = now + 250;
                AudioRecordingConfiguration config = record.getActiveRecordingConfiguration();
                if (config != null && config.isClientSilenced()) {
                    Log.w(TAG, "Android has silenced the microphone");
                    return SILENCED;
                }
            }
            return record.read(samples, 0, samples.length, AudioRecord.READ_NON_BLOCKING);
        } catch (RuntimeException error) {
            Log.w(TAG, "Could not read the microphone", error);
            return AudioRecord.ERROR;
        }
    }

    public void close() {
        try {
            record.stop();
        } catch (RuntimeException error) {
            Log.w(TAG, "Could not stop the microphone", error);
        } finally {
            record.release();
        }
    }
}
