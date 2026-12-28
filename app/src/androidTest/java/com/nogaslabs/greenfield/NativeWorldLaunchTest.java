package com.nogaslabs.greenfield;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertTrue;

import android.content.Context;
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
    private static final String RESTART_PREFS = "ngl-process-restart-acceptance";
    private static final String EXPECTED_POSITION_HEX = "expected-position-hex";

    @Test
    public void nativeWorldInitialRenderAndActivityRecreationRemainLive() throws Exception {
        Context context = InstrumentationRegistry.getInstrumentation().getTargetContext();
        context.deleteFile("ngl-world-position.dat");
        context.getSharedPreferences(RESTART_PREFS, Context.MODE_PRIVATE)
                .edit().remove(EXPECTED_POSITION_HEX).commit();
        File positionFile = new File(context.getFilesDir(), "ngl-world-position.dat");

        try (ActivityScenario<ObjectiveEntryActivity> scenario =
                     ActivityScenario.launch(ObjectiveEntryActivity.class)) {
            waitForPositionFile(positionFile);
            byte[] initialRecord = readFile(positionFile);
            assertValidSpawnRecord(initialRecord);
            assertTrue("Expected position record must be durable for the host restart stage",
                    context.getSharedPreferences(RESTART_PREFS, Context.MODE_PRIVATE)
                            .edit().putString(EXPECTED_POSITION_HEX, toHex(initialRecord)).commit());
            assertActivityRemainsLive(scenario, "NativeActivity must remain live after first render");

            scenario.recreate();
            waitForPositionFile(positionFile);
            assertArrayEquals("Activity recreation must preserve the initial position record",
                    initialRecord, readFile(positionFile));
            assertActivityRemainsLive(scenario, "NativeActivity must remain live after window recreation");
        }
    }

    /**
     * This test is intentionally run in a separate Gradle instrumentation invocation.
     * The workflow force-stops the app after the first test process exits and verifies
     * that no app PID remains before invoking this method. Keeping force-stop outside
     * instrumentation prevents Android from terminating the test runner with its target.
     */
    @Test
    public void nativeWorldPositionSurvivesHostOrchestratedProcessRelaunch() throws Exception {
        Context context = InstrumentationRegistry.getInstrumentation().getTargetContext();
        String expectedHex = context.getSharedPreferences(RESTART_PREFS, Context.MODE_PRIVATE)
                .getString(EXPECTED_POSITION_HEX, null);
        assertNotNull("First instrumentation stage must persist the expected position bytes", expectedHex);
        byte[] expectedRecord = fromHex(expectedHex);
        assertValidSpawnRecord(expectedRecord);

        File positionFile = new File(context.getFilesDir(), "ngl-world-position.dat");
        try (ActivityScenario<ObjectiveEntryActivity> relaunched =
                     ActivityScenario.launch(ObjectiveEntryActivity.class)) {
            waitForPositionFile(positionFile);
            byte[] restoredRecord = readFile(positionFile);
            assertValidSpawnRecord(restoredRecord);
            assertArrayEquals(
                    "The exact validated position record must survive host force-stop and process relaunch",
                    expectedRecord, restoredRecord);
            assertActivityRemainsLive(relaunched, "Relaunched NativeActivity must remain live");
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

    private static String toHex(byte[] bytes) {
        StringBuilder result = new StringBuilder(bytes.length * 2);
        for (byte value : bytes) {
            result.append(String.format(Locale.ROOT, "%02x", value & 0xff));
        }
        return result.toString();
    }

    private static byte[] fromHex(String value) {
        assertEquals("Persisted position hex must contain complete bytes", 0, value.length() % 2);
        byte[] result = new byte[value.length() / 2];
        for (int i = 0; i < result.length; i++) {
            int high = Character.digit(value.charAt(i * 2), 16);
            int low = Character.digit(value.charAt(i * 2 + 1), 16);
            assertTrue("Persisted position hex must be valid", high >= 0 && low >= 0);
            result[i] = (byte) ((high << 4) | low);
        }
        return result;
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