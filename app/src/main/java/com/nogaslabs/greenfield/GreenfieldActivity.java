package com.nogaslabs.greenfield;

import android.app.NativeActivity;
import android.os.Bundle;

/** Java platform bridge for the C++ NativeActivity and app-private ICRH store. */
public final class GreenfieldActivity extends NativeActivity {
    static {
        // NativeActivity loads the entry point, but JNI methods on this Java
        // subclass must also be associated with its application class loader.
        System.loadLibrary("ngl_native");
    }

    private IcrhStore store;

    private static native void nativeSetStoreReady(boolean ready);

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        try {
            store = new IcrhStore(this);
            nativeSetStoreReady(true);
        } catch (RuntimeException | LinkageError failure) {
            if (store != null) {
                store.close();
                store = null;
            }
            try {
                nativeSetStoreReady(false);
            } catch (LinkageError ignored) {
                // Native UI may not have completed library initialization.
            }
        }
    }

    /** Called by the native UI after a user selects one of its workspace cards. */
    public boolean recordNavigation(String screen) {
        boolean saved = store != null && store.recordNavigation(screen);
        if (!saved) nativeSetStoreReady(false);
        return saved;
    }

    @Override
    protected void onDestroy() {
        // Let NativeActivity stop its native event thread before closing the
        // SQLite bridge it may still be calling.
        super.onDestroy();
        if (store != null) {
            store.close();
            store = null;
        }
    }
}
