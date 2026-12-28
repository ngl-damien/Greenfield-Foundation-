package com.nogaslabs.greenfield;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertTrue;

import android.app.UiAutomation;
import android.content.Context;
import android.os.SystemClock;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.View;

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
    public void nativeWorldInitialRenderAndActivityRecreationRemainLive() throws Exception {
        Context context = InstrumentationRegistry.getInstrumentation().getTargetContext();
        context.deleteFile("ngl-world-position.dat");
        File positionFile = new File(context.getFilesDir(), "ngl-world-position.dat");

        try (ActivityScenario<ObjectiveEntryActivity> scenario =
                     ActivityScenario.launch(ObjectiveEntryActivity.class)) {
            waitForPositionFile(positionFile);
            byte[] initialRecord = readFile(positionFile);
            assertValidPositionRecord(initialRecord, "guild_hall");
            assertActivityRemainsLive(scenario, "NativeActivity must remain live after first render");

            scenario.recreate();
            waitForPositionFile(positionFile);
            assertArrayEquals("Activity recreation must preserve the initial position record",
                    initialRecord, readFile(positionFile));
            assertActivityRemainsLive(scenario, "NativeActivity must remain live after window recreation");
        }
    }

    @Test
    public void nativeWorldNavigationMovesAlongReachablePathsAndRejectsTeleport() throws Exception {
        Context context = InstrumentationRegistry.getInstrumentation().getTargetContext();
        context.deleteFile("ngl-world-position.dat");
        File positionFile = new File(context.getFilesDir(), "ngl-world-position.dat");

        try (ActivityScenario<ObjectiveEntryActivity> scenario =
                     ActivityScenario.launch(ObjectiveEntryActivity.class)) {
            waitForPositionFile(positionFile);
            byte[] guildHallRecord = readFile(positionFile);
            assertValidPositionRecord(guildHallRecord, "guild_hall");
            assertActivityRemainsLive(scenario, "NativeActivity must be live before movement");

            int[] window = readNativeWindowMetrics(scenario);
            UiAutomation automation = InstrumentationRegistry.getInstrumentation().getUiAutomation();
            assertNotNull("UiAutomation must be available for cross-window touch injection", automation);

            // Guild Hall -> Research Observatory (left): a reachable horizontal move.
            tapMapCard(automation, window, 0, 0);
            waitForPositionLocation(positionFile, "research_observatory");
            byte[] observatoryRecord = readFile(positionFile);
            assertValidPositionRecord(observatoryRecord, "research_observatory");

            // Research Observatory -> Guild Hall (right): retrace the same corridor.
            tapMapCard(automation, window, 0, 1);
            waitForPositionLocation(positionFile, "guild_hall");
            byte[] returnedGuildHallRecord = readFile(positionFile);
            assertValidPositionRecord(returnedGuildHallRecord, "guild_hall");

            // Moonshot Field is not adjacent to Guild Hall; a touch must not teleport.
            tapMapCard(automation, window, 2, 2);
            SystemClock.sleep(250);
            assertArrayEquals(
                    "A non-adjacent Moonshot Field tap must leave the persisted Guild Hall position unchanged",
                    returnedGuildHallRecord, readFile(positionFile));
            assertValidPositionRecord(readFile(positionFile), "guild_hall");

            // Guild Hall -> Evidence Archive (down): a second, vertical adjacent move.
            tapMapCard(automation, window, 1, 1);
            waitForPositionLocation(positionFile, "evidence_archive");
            assertValidPositionRecord(readFile(positionFile), "evidence_archive");
            assertActivityRemainsLive(scenario, "NativeActivity must remain live after route traversal");
        }
    }

    private static int[] readNativeWindowMetrics(
            ActivityScenario<ObjectiveEntryActivity> scenario) {
        final int[] window = new int[4];
        scenario.onActivity(activity -> {
            View content = activity.findViewById(android.R.id.content);
            assertNotNull("NativeActivity content view must exist", content);
            int[] origin = new int[2];
            content.getLocationOnScreen(origin);
            window[0] = content.getWidth();
            window[1] = content.getHeight();
            window[2] = origin[0];
            window[3] = origin[1];
        });
        assertTrue("Native window width must be available", window[0] > 0);
        assertTrue("Native window height must be available", window[1] > 0);
        return window;
    }

    private static void tapMapCard(UiAutomation automation, int[] window, int row, int column) {
        assertTrue("Map row must be within the 3-by-3 world", row >= 0 && row < 3);
        assertTrue("Map column must be within the 3-by-3 world", column >= 0 && column < 3);
        int unit = Math.max(1, Math.min(window[0] / 360, window[1] / 640));
        int pad = 8 * unit;
        int top = 98 * unit;
        int footerY = window[1] - 48 * unit;
        int availableHeight = footerY - top - 8 * unit;
        int gap = 6 * unit;
        int cardWidth = (window[0] - 2 * pad - 2 * gap) / 3;
        int cardHeight = (availableHeight - 2 * gap) / 3;
        float screenX = window[2] + pad + column * (cardWidth + gap) + cardWidth / 2.0f;
        float screenY = window[3] + top + row * (cardHeight + gap) + cardHeight / 2.0f;
        injectTap(automation, screenX, screenY);
    }

    /**
     * The host captures the non-default position bytes, force-stops the app, then
     * passes the exact baseline into this second instrumentation invocation.
     */
    @Test
    public void nativeWorldPositionSurvivesHostOrchestratedProcessRelaunch() throws Exception {
        String expectedHex = InstrumentationRegistry.getArguments()
                .getString("expectedPositionHex");
        assertNotNull("Host must pass the exact pre-restart position bytes", expectedHex);
        byte[] expectedRecord = fromHex(expectedHex);
        assertValidPositionRecord(expectedRecord, "evidence_archive");

        Context context = InstrumentationRegistry.getInstrumentation().getTargetContext();
        File positionFile = new File(context.getFilesDir(), "ngl-world-position.dat");
        assertTrue("The world-position record must still exist after host force-stop, before relaunch",
                positionFile.isFile() && positionFile.length() > 0);
        byte[] preLaunchRecord = readFile(positionFile);
        assertValidPositionRecord(preLaunchRecord, "evidence_archive");
        assertArrayEquals(
                "The exact non-default world-position record must survive process death before startup",
                expectedRecord, preLaunchRecord);

        try (ActivityScenario<ObjectiveEntryActivity> relaunched =
                     ActivityScenario.launch(ObjectiveEntryActivity.class)) {
            waitForPositionFile(positionFile);
            byte[] restoredRecord = readFile(positionFile);
            assertValidPositionRecord(restoredRecord, "evidence_archive");
            assertArrayEquals(
                    "Native startup must preserve the moved location after process relaunch",
                    expectedRecord, restoredRecord);
            assertActivityRemainsLive(relaunched, "Relaunched NativeActivity must remain live");
        }
    }

    private static void injectTap(UiAutomation automation, float x, float y) {
        long downTime = SystemClock.uptimeMillis();
        MotionEvent down = MotionEvent.obtain(
                downTime, downTime, MotionEvent.ACTION_DOWN, x, y, 0);
        down.setSource(InputDevice.SOURCE_TOUCHSCREEN);
        try {
            assertTrue("UiAutomation must inject touch-down into the native window",
                    automation.injectInputEvent(down, true));
        } finally {
            down.recycle();
        }

        SystemClock.sleep(80);
        MotionEvent up = MotionEvent.obtain(
                downTime, SystemClock.uptimeMillis(), MotionEvent.ACTION_UP, x, y, 0);
        up.setSource(InputDevice.SOURCE_TOUCHSCREEN);
        try {
            assertTrue("UiAutomation must inject touch-up into the native window",
                    automation.injectInputEvent(up, true));
        } finally {
            up.recycle();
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

    private static void waitForPositionLocation(File positionFile, String expectedLocation)
            throws Exception {
        long deadline = SystemClock.elapsedRealtime() + 10000;
        while (SystemClock.elapsedRealtime() < deadline) {
            if (positionFile.isFile() && positionFile.length() > 0) {
                byte[] current = readFile(positionFile);
                String[] lines = new String(current, StandardCharsets.UTF_8).split("\\n");
                if (lines.length == 3 && expectedLocation.equals(lines[1])) return;
            }
            SystemClock.sleep(100);
        }
        assertValidPositionRecord(readFile(positionFile), expectedLocation);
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

    private static void assertValidPositionRecord(byte[] bytes, String expectedLocationId) {
        String[] lines = new String(bytes, StandardCharsets.UTF_8).split("\\n");
        assertEquals("Position record must contain the version, location, and checksum", 3, lines.length);
        assertEquals("Position record must use the current format", "NGLPOS2", lines[0]);
        assertEquals("Persisted location must match the expected player position",
                expectedLocationId, lines[1]);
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
