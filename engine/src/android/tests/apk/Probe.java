package org.aotc.probe;

import android.app.Activity;
import android.os.Bundle;
import android.util.Log;

public final class Probe extends Activity {
    private static native int run(String apk, String cache);

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        System.loadLibrary("probe");
        int result = run(getPackageCodePath(), getCodeCacheDir().getAbsolutePath());
        Log.i("AotcProbe", result == 42 ? "PASS arm64 result=42" : "FAIL result=" + result);
        finish();
    }
}
