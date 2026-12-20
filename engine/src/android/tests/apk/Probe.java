package org.aotc.probe;

import android.app.Activity;
import android.os.Bundle;
import android.graphics.Bitmap;
import android.util.Log;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;

public final class Probe extends Activity {
    private static native int run(String apk, String cache, int phase);
    private static native int inspect(Bitmap image);
    private static native int overloaded(int value);
    private static native long overloaded(long value);
    private static native double mixed(double a, double b, double c, double d, double e,
        double f, double g, double h, int i, int j, int k, int l, int m, double n,
        int o, int p, int q, int r, int s, int t, int u, int v, int w, int x, double y);

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        System.loadLibrary("probe");
        String marker = getIntent().getStringExtra("probe_run");
        int phase = getIntent().getIntExtra("phase", 2);
        if (phase == 1) {
            File helper = new File(getCodeCacheDir(), "liblocal.so");
            try (InputStream in = getAssets().open("helper.bin")) {
                Files.copy(in, helper.toPath(), StandardCopyOption.REPLACE_EXISTING);
                if (!helper.setReadOnly()) throw new IOException("cannot mark helper read-only");
            } catch (IOException error) {
                throw new AssertionError(error);
            }
        }
        int result = run(getPackageCodePath(), getCodeCacheDir().getAbsolutePath(), phase);
        if (phase < 2 || result != 42) {
            Log.i("AotcProbe", (phase < 2 && result == phase ? "PASS" : "FAIL")
                    + " phase=" + phase + " run=" + marker);
            finish();
            return;
        }
        Bitmap image = Bitmap.createBitmap(3, 2, Bitmap.Config.ARGB_8888);
        if (inspect(image) != 6 || image.getPixel(0, 0) != 0xff0000ff)
            throw new AssertionError("bitmap bridge mismatch");
        if (overloaded(41) != 42 || overloaded(0x100000000L) != 0x100000002L ||
            mixed(1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25) != 5525) {
            throw new AssertionError("JNI overload or spilled argument mismatch");
        }
        Log.i("AotcProbe", (result == 42 ? "PASS arm64 result=42" : "FAIL result=" + result)
                + " run=" + marker);
        finish();
    }
}
