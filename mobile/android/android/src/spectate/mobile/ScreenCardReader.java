package spectate.mobile;

import android.graphics.Bitmap;
import android.graphics.Rect;
import android.util.Log;

import com.google.mlkit.vision.common.InputImage;
import com.google.mlkit.vision.text.Text;
import com.google.mlkit.vision.text.TextRecognition;
import com.google.mlkit.vision.text.TextRecognizer;
import com.google.mlkit.vision.text.chinese.ChineseTextRecognizerOptions;

import java.nio.ByteBuffer;
import java.util.ArrayList;
import java.util.List;

public final class ScreenCardReader {
    private static native void finished(long request, String name, String details, int health);

    private ScreenCardReader() {}

    public static void recognize(long request, byte[] rgba, int width, int height) {
        Bitmap image = null;
        TextRecognizer recognizer = null;
        try {
            image = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
            image.copyPixelsFromBuffer(ByteBuffer.wrap(rgba));
            recognizer = TextRecognition.getClient(new ChineseTextRecognizerOptions.Builder().build());
            final Bitmap bitmap = image;
            final TextRecognizer reader = recognizer;
            reader.process(InputImage.fromBitmap(bitmap, 0)).addOnCompleteListener(task -> {
                try {
                    CardTextParser.Details card = task.isSuccessful() ? parse(task.getResult(), height) : null;
                    if (!task.isSuccessful()) Log.w("SpectateOCR", "Recognition failed", task.getException());
                    if (card == null) finished(request, "", "", 0);
                    else finished(request, card.name, card.text, card.health);
                } finally {
                    bitmap.recycle();
                    reader.close();
                }
            });
        } catch (RuntimeException error) {
            if (image != null) image.recycle();
            if (recognizer != null) recognizer.close();
            Log.w("SpectateOCR", "Could not start recognition", error);
            finished(request, "", "", 0);
        }
    }

    private static CardTextParser.Details parse(Text text, int height) {
        List<CardTextParser.Line> lines = new ArrayList<>();
        for (Text.TextBlock block : text.getTextBlocks()) {
            for (Text.Line line : block.getLines()) {
                Rect bounds = line.getBoundingBox();
                if (bounds != null)
                    lines.add(new CardTextParser.Line(line.getText(), bounds.left, bounds.top, bounds.height()));
            }
        }
        return CardTextParser.parse(lines, height);
    }
}
