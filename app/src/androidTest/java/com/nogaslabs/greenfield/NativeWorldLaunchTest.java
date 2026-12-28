package com.nogaslabs.greenfield;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import android.content.Context;
import android.os.SystemClock;

import androidx.test.core.app.ActivityScenario;
import androidx.test.ext.junit.runners.AndroidJUnit4;
import androidx.test.platform.app.InstrumentationRegistry;

import org.junit.Test;
import org.junit.runner.RunWith;

import java.io.File;

@RunWith(AndroidJUnit4.class)
public final class NativeWorldLaunchTest {
    @Test
    public void nativeWorldInitialRenderAndActivityRecreationRemainLive() {
        Context context = InstrumentationRegistry.getInstrumentation().getTargetContext();
        context.deleteFile("ngl-world-position.dat");
        File positionFile = new File(context.getFilesDir(), "ngl-world-position.dat");

        try (ActivityScenario<ObjectiveEntryActivity> scenario =
                     ActivityScenario.launch(ObjectiveEntryActivity.class)) {
            // The native thread creates the initial spawn record and draws the first
            // frame asynchronously after NativeActivity receives its window.
            SystemClock.sleep(1500);
            assertTrue("Native startup should persist the default spawn position",
                    positionFile.isFile() && positionFile.length() > 0);
            scenario.onActivity(activity -> {
                assertFalse("NativeActivity must not be finishing after first render",
                        activity.isFinishing());
                assertTrue("NativeActivity window must remain attached",
                        activity.getWindow().getDecorView().isAttachedToWindow());
            });

            // Recreate the Activity to exercise the native window lifecycle a second time.
            scenario.recreate();
            SystemClock.sleep(750);
            assertTrue("Saved spawn position must survive Activity recreation",
                    positionFile.isFile() && positionFile.length() > 0);
            scenario.onActivity(activity -> {
                assertFalse("NativeActivity must remain live after window recreation",
                        activity.isFinishing());
                assertTrue("Recreated NativeActivity window must be attached",
                        activity.getWindow().getDecorView().isAttachedToWindow());
            });
        }
    }
}
