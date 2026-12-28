package com.nogaslabs.greenfield;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import android.content.Context;
import android.os.ParcelFileDescriptor;
import android.os.SystemClock;

import androidx.test.core.app.ActivityScenario;
import androidx.test.ext.junit.runners.AndroidJUnit4;
import androidx.test.platform.app.InstrumentationRegistry;

import org.junit.Test;
import org.junit.runner.RunWith;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.Locale;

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

    @Test
    public void nativeWorldPositionSurvivesForceStopAndProcessRelaunch() throws Exception {
        Context context = InstrumentationRegistry.getInstrumentation().getTargetContext();
        context.deleteFile("ngl-world-position.dat");
        File positionFile = new File(context.getFilesDir(), "ngl-world-position.dat");
        byte[] beforeRestart;

        try (ActivityScenario<ObjectiveEntryActivity> first =
                     ActivityScenario.launch(ObjectiveEntryActivity.class)) {
            waitForPositionFile(positionFile);
            beforeRestart = readFile(positionFile);
            assertValidSpawnRecord(beforeRestart);
            assertActivityRemainsLive(first, "Initial process must remain live");
        }

        // ActivityScenario.close() closes the Activity but leaves its process available.
        // Force-stop through UiAutomation to exercise a genuine application-process restart.
        String remainingProcess = executeShellCommand(
                "am force-stop " + context.getPackageName()
                        + " && sleep 1 && (pidof " + context.getPackageName() + " || true)").trim();
        assertTrue("Force-stop must terminate the original application process",
                remainingProcess.isEmpty());

        try (ActivityScenario<ObjectiveEntryActivity> relaunched =
                     ActivityScenario.launch(ObjectiveEntryActivity.class)) {
            waitForPositionFile(positionFile);
            byte[] afterRestart = readFile(positionFile);
            assertValidSpawnRecord(afterRestart);
            assertArrayEquals(
                    "The exact validated position record must survive process death and relaunch",
                    beforeRestart, afterRestart);
            assertActivityRemainsLive(relaunched, "Relaunched process must remain live");
        }
    }

    private static void waitForPositionFile(File positionFile) throws InterruptedException {
        long deadline = SystemClock.elapsedRealtime() + 10000;
        while (SystemClock.elapsedRealtime() < deadline) {
            if (positionFile.isFile() && positionFile.length() > 0) return;
            SystemClock.sleep(250);
        }
        assertTrue("Native startup must persist a non-empty world-position record",
                positionFile.isFile() && positionFile.length() > 0);
    }

    private static byte[] readFile(File file) throws IOException {
        ByteArrayOutputStream output = new ByteArrayOutputStream();
        try (FileInputStream input = new FileInputStream(file)) {
            byte[] buffer = new byte[256];
            int count;
            while ((count = input.read(buffer)) != -1) {
                output.write(buffer, 0, count);
            }
        }
        return output.toByteArray();
    }

    private static void assertValidSpawnRecord(byte[] bytes) {
        String[] lines = new String(bytes, StandardCharsets.UTF_8).split("\\n");
        assertEquals("Position record must contain the version, location, and checksum", 3, lines.length);
        assertEquals("Fresh position record must use the current format", "NGLPOS2", lines[0]);
        assertEquals("Fresh position record must identify the default spawn", "guild_hall", lines[1]);
        assertEquals("Position checksum must match the persisted location",
                positionChecksum(lines[1]), lines[2]);
    }

    private static String positionChecksum(String locationId) {
        int value = 0x811c9dc5;
        for (byte raw : locationId.getBytes(StandardCharsets.UTF_8)) {
            value ^= raw & 0xff;
            value *= 0x01000193;
        }
        return String.format(Locale.ROOT, "%08x", value);
    }

    private static String executeShellCommand(String command) throws IOException {
        ParcelFileDescriptor descriptor = InstrumentationRegistry.getInstrumentation()
                .getUiAutomation().executeShellCommand(command);
        ByteArrayOutputStream output = new ByteArrayOutputStream();
        try (ParcelFileDescriptor.AutoCloseInputStream input =
                     new ParcelFileDescriptor.AutoCloseInputStream(descriptor)) {
            byte[] buffer = new byte[256];
            int count;
            while ((count = input.read(buffer)) != -1) {
                output.write(buffer, 0, count);
            }
        }
        return new String(output.toByteArray(), StandardCharsets.UTF_8);
    }

    private static void assertActivityRemainsLive(
            ActivityScenario<ObjectiveEntryActivity> scenario, String message) {
        scenario.onActivity(activity -> {
            assertFalse(message + ": Activity must not be finishing", activity.isFinishing());
            assertTrue(message + ": NativeActivity window must be attached",
                    activity.getWindow().getDecorView().isAttachedToWindow());
        });
    }
}
