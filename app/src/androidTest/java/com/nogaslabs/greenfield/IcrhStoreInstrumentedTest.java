package com.nogaslabs.greenfield;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertThrows;
import static org.junit.Assert.assertTrue;

import android.app.Activity;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.database.sqlite.SQLiteDatabase;
import android.database.sqlite.SQLiteException;
import android.os.SystemClock;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.View;

import androidx.test.ext.junit.runners.AndroidJUnit4;
import androidx.test.platform.app.InstrumentationRegistry;

import org.json.JSONArray;
import org.json.JSONObject;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.lang.reflect.Method;
import java.nio.charset.StandardCharsets;
import java.util.UUID;

@RunWith(AndroidJUnit4.class)
public final class IcrhStoreInstrumentedTest {
    private Context context;
    private String databaseName;
    private JSONObject fixture;
    private JSONObject event;
    private String eventJson;

    @Before
    public void setUp() throws Exception {
        context = InstrumentationRegistry.getInstrumentation().getTargetContext();
        databaseName = "icrh-test-" + UUID.randomUUID() + ".db";
        context.deleteDatabase(databaseName);
        fixture = new JSONObject(readAsset("canonical-v1.json"));
        event = fixture.getJSONObject("event");
        eventJson = IcrhStore.canonicalize(event.toString());
    }

    @After
    public void tearDown() {
        context.deleteDatabase(databaseName);
    }

    @Test
    public void nativeStoreReadinessBridgeResolvesThroughApplicationClassLoader() throws Exception {
        Method bridge = GreenfieldActivity.class.getDeclaredMethod(
                "nativeSetStoreReady", boolean.class);
        bridge.setAccessible(true);
        bridge.invoke(null, true);
        bridge.invoke(null, false);
    }

    @Test
    public void canonicalizationMatchesSharedPythonGoldenVector() throws Exception {
        JSONObject expected = fixture.getJSONObject("canonicalization");
        assertEquals(expected.getString("canonical_event_utf8"),
                IcrhStore.canonicalize(event.toString()));
        assertEquals(expected.getString("event_sha256"),
                IcrhStore.sha256(IcrhStore.canonicalize(
                        new JSONObject(expected.getString("canonical_chain_body_utf8")).toString())));

        JSONObject chainBody = new JSONObject(
                expected.getString("canonical_chain_body_utf8"));
        assertEquals(expected.getString("canonical_chain_body_utf8"),
                IcrhStore.canonicalize(chainBody.toString()));

        String packageBody = expected.getString("canonical_package_body_utf8");
        assertEquals(packageBody, IcrhStore.canonicalize(
                new JSONObject(packageBody).toString()));
        assertEquals(expected.getString("package_sha256"),
                IcrhStore.sha256(packageBody));
    }

    @Test
    public void canonicalizerMatchesPortableSafeIntegerUnicodeAndEscapeVectors() throws Exception {
        JSONObject expected = fixture.getJSONObject("canonicalization");
        String bounds = expected.getString("safe_integer_bounds_utf8");
        String unicodeKeys = expected.getString("unicode_key_order_utf8");
        String escaped = expected.getString("escaped_string_utf8");
        assertEquals(bounds, IcrhStore.canonicalize(bounds));
        assertEquals(unicodeKeys, IcrhStore.canonicalize(unicodeKeys));
        assertEquals(escaped, IcrhStore.canonicalize(escaped));
    }

    @Test
    public void canonicalizerRejectsIntegersOutsidePortableSafeRangeAndUnpairedSurrogates() {
        assertThrows(IllegalArgumentException.class,
                () -> IcrhStore.canonicalize("{\"value\":9007199254740992}"));
        assertThrows(IllegalArgumentException.class,
                () -> IcrhStore.canonicalize("{\"value\":-9007199254740992}"));
        String unpairedSurrogate = "{\"value\":\"" + "\\" + "uD800\"}";
        assertThrows(IllegalArgumentException.class,
                () -> IcrhStore.canonicalize(unpairedSurrogate));
    }

    @Test
    public void canonicalizerRejectsExponentNumbersRatherThanChangingTheirHash() {
        assertThrows(IllegalArgumentException.class,
                () -> IcrhStore.canonicalize("{\"value\":1e-6}"));
        assertThrows(IllegalArgumentException.class,
                () -> IcrhStore.canonicalize("{\"value\":1.25}"));
    }

    @Test
    public void appendRejectsMissingAndUnexpectedEventKeys() throws Exception {
        try (IcrhStore store = new IcrhStore(context, databaseName)) {
            JSONObject extra = new JSONObject(eventJson);
            extra.put("unexpected", true);
            assertThrows(IllegalArgumentException.class,
                    () -> store.append(IcrhStore.canonicalize(extra.toString())));

            JSONObject missing = new JSONObject(eventJson);
            missing.remove("links");
            assertThrows(IllegalArgumentException.class,
                    () -> store.append(IcrhStore.canonicalize(missing.toString())));

            assertEquals(0, store.events().size());
        }
    }

    @Test
    public void appendRejectsNonCanonicalAndTimezoneNaiveEvents() throws Exception {
        try (IcrhStore store = new IcrhStore(context, databaseName)) {
            assertThrows(IllegalArgumentException.class,
                    () -> store.append(eventJson + " "));
            JSONObject naive = new JSONObject(eventJson);
            naive.put("occurred_at", "2026-12-27T00:00:00");
            String invalidTimestamp = IcrhStore.canonicalize(naive.toString());
            assertThrows(IllegalArgumentException.class,
                    () -> store.append(invalidTimestamp));
            assertEquals(0, store.events().size());
        }
    }

    @Test
    public void packageIngestRejectsNonCanonicalJsonEnvelope() throws Exception {
        String canonical = IcrhStore.canonicalize(fixture.getJSONObject("package").toString());
        try (IcrhStore store = new IcrhStore(context, databaseName)) {
            assertThrows(IllegalArgumentException.class,
                    () -> store.ingestPackage(" " + canonical));
            assertEquals(0, store.events().size());
        }
    }

    @Test
    public void packageChecksumFailureIsRejectedBeforeMutation() throws Exception {
        JSONObject corrupted = new JSONObject(fixture.getJSONObject("package").toString());
        corrupted.put("package_sha256", "0000000000000000000000000000000000000000000000000000000000000000");
        try (IcrhStore store = new IcrhStore(context, databaseName)) {
            assertThrows(IllegalArgumentException.class,
                    () -> store.ingestPackage(IcrhStore.canonicalize(corrupted.toString())));
            assertEquals(0, store.events().size());
        }
    }

    @Test
    public void appendIsIdempotentAcrossCloseAndReopen() {
        try (IcrhStore store = new IcrhStore(context, databaseName)) {
            assertEquals("appended", store.append(eventJson));
            assertEquals("duplicate-no-op", store.append(eventJson));
            assertEquals(1, store.events().size());
        }
        try (IcrhStore reopened = new IcrhStore(context, databaseName)) {
            assertEquals(1, reopened.events().size());
            assertEquals(eventJson, reopened.events().get(0));
        }
    }

    @Test
    public void goldenPackageIngestsAndReplaysWithoutDuplicates() throws Exception {
        String packageJson = IcrhStore.canonicalize(
                fixture.getJSONObject("package").toString());
        try (IcrhStore store = new IcrhStore(context, databaseName)) {
            assertArrayEquals(new int[]{1, 0}, store.ingestPackage(packageJson));
            assertArrayEquals(new int[]{0, 1}, store.ingestPackage(packageJson));
            assertArrayEquals(new int[]{0, 1},
                    store.ingestPackage(store.exportPackage()));
            assertEquals(1, store.events().size());
        }
    }

    @Test
    public void packageCollisionIsPreflightedBeforeAnyInsert() throws Exception {
        try (IcrhStore store = new IcrhStore(context, databaseName)) {
            assertEquals("appended", store.append(eventJson));
            JSONObject conflicting = new JSONObject(eventJson);
            conflicting.getJSONObject("payload").put("claim", "Changed claim");
            JSONObject second = new JSONObject(eventJson);
            second.put("event_id", UUID.randomUUID().toString());
            String conflictingPackage = sealPackage(conflicting, second);
            assertThrows(IllegalStateException.class,
                    () -> store.ingestPackage(conflictingPackage));
            assertEquals(1, store.events().size());
        }
    }

    @Test
    public void ordinarySqlUpdateAndDeleteAreRejected() throws Exception {
        try (IcrhStore store = new IcrhStore(context, databaseName)) {
            store.append(eventJson);
            SQLiteDatabase raw = context.openOrCreateDatabase(
                    databaseName, Context.MODE_PRIVATE, null);
            try {
                ContentValues changed = new ContentValues();
                changed.put("event_json", "{}");
                assertThrows(SQLiteException.class,
                        () -> raw.update("events", changed, null, null));
                assertThrows(SQLiteException.class,
                        () -> raw.delete("events", null, null));
            } finally {
                raw.close();
            }
            assertEquals(1, store.events().size());
        }
    }

    @Test
    public void versionOneDatabaseMigratesAppendOnlyGuards() throws Exception {
        SQLiteDatabase legacy = context.openOrCreateDatabase(
                databaseName, Context.MODE_PRIVATE, null);
        try {
            legacy.execSQL("CREATE TABLE events (" +
                    "sequence INTEGER PRIMARY KEY AUTOINCREMENT," +
                    "event_id TEXT NOT NULL UNIQUE," +
                    "event_json TEXT NOT NULL," +
                    "event_sha256 TEXT NOT NULL)");
            ContentValues row = new ContentValues();
            row.put("event_id", event.getString("event_id"));
            row.put("event_json", eventJson);
            row.put("event_sha256", IcrhStore.sha256(eventJson));
            legacy.insertOrThrow("events", null, row);
            legacy.execSQL("PRAGMA user_version=1");
        } finally {
            legacy.close();
        }
        try (IcrhStore migrated = new IcrhStore(context, databaseName)) {
            assertEquals(1, migrated.events().size());
            SQLiteDatabase raw = context.openOrCreateDatabase(
                    databaseName, Context.MODE_PRIVATE, null);
            try {
                assertThrows(SQLiteException.class,
                        () -> raw.execSQL("DELETE FROM events"));
            } finally {
                raw.close();
            }
        }
    }

    @Test
    public void digestDetectsTamperingAfterDatabaseOwnerDropsGuard() throws Exception {
        try (IcrhStore store = new IcrhStore(context, databaseName)) {
            store.append(eventJson);
        }
        SQLiteDatabase raw = context.openOrCreateDatabase(
                databaseName, Context.MODE_PRIVATE, null);
        try {
            raw.execSQL("DROP TRIGGER events_no_update");
            ContentValues changed = new ContentValues();
            changed.put("event_json", eventJson.replace("Golden vector", "Tampered vector"));
            assertEquals(1, raw.update("events", changed, null, null));
        } finally {
            raw.close();
        }
        assertThrows(IcrhStore.IntegrityException.class,
                () -> new IcrhStore(context, databaseName));
    }

    @Test
    public void nativeWorkspaceCardTapPersistsThroughJniBridge() throws Exception {
        context.deleteDatabase(IcrhStore.DEFAULT_DATABASE);
        android.app.Instrumentation instrumentation =
                InstrumentationRegistry.getInstrumentation();
        Intent launch = new Intent(context, GreenfieldActivity.class);
        launch.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        Activity activity = instrumentation.startActivitySync(launch);
        android.app.UiAutomation uiAutomation = instrumentation.getUiAutomation();
        try {
            assertNotNull("UiAutomation must be available for cross-UID touch injection", uiAutomation);
            assertTrue(activity instanceof GreenfieldActivity);
            View decor = activity.getWindow().getDecorView();
            int width = decor.getWidth();
            int height = decor.getHeight();
            assertTrue(width > 0 && height > 0);
            int unit = Math.max(1, Math.min(width / 180, height / 320));
            int[] origin = new int[2];
            decor.getLocationOnScreen(origin);
            float x = origin[0] + width / 2.0f;
            // Second workspace card: card top (92 + 78) units, plus half its 68-unit height.
            float y = origin[1] + 204 * unit;

            long downTime = SystemClock.uptimeMillis();
            MotionEvent down = MotionEvent.obtain(downTime, downTime,
                    MotionEvent.ACTION_DOWN, x, y, 0);
            down.setSource(InputDevice.SOURCE_TOUCHSCREEN);
            try {
                assertTrue("UiAutomation should inject the touch-down event",
                        uiAutomation.injectInputEvent(down, true));
            } finally {
                down.recycle();
            }
            long upTime = SystemClock.uptimeMillis();
            MotionEvent up = MotionEvent.obtain(downTime, upTime,
                    MotionEvent.ACTION_UP, x, y, 0);
            up.setSource(InputDevice.SOURCE_TOUCHSCREEN);
            try {
                assertTrue("UiAutomation should inject the touch-up event",
                        uiAutomation.injectInputEvent(up, true));
            } finally {
                up.recycle();
            }

            JSONObject saved = null;
            long deadline = SystemClock.uptimeMillis() + 5000;
            while (SystemClock.uptimeMillis() < deadline && saved == null) {
                SQLiteDatabase raw = context.openOrCreateDatabase(
                        IcrhStore.DEFAULT_DATABASE, Context.MODE_PRIVATE, null);
                try (Cursor cursor = raw.rawQuery(
                        "SELECT event_json FROM events ORDER BY sequence DESC LIMIT 1", null)) {
                    if (cursor.moveToFirst()) saved = new JSONObject(cursor.getString(0));
                } finally {
                    raw.close();
                }
                if (saved == null) SystemClock.sleep(50);
            }
            assertNotNull("Native card tap should append a local ICRH event", saved);
            assertEquals("EVIDENCE_ARCHIVE",
                    saved.getJSONObject("payload").getString("screen"));
            assertEquals("android-app", saved.getJSONObject("actor").getString("id"));
            assertEquals("external-assertion", saved.getString("provenance"));
        } finally {
            instrumentation.runOnMainSync(activity::finish);
            context.deleteDatabase(IcrhStore.DEFAULT_DATABASE);
        }
    }

    @Test
    public void navigationRecordsUseAppActorAndPersist() {
        try (IcrhStore store = new IcrhStore(context, databaseName)) {
            assertTrue(store.recordNavigation("EVIDENCE_ARCHIVE"));
            assertFalse(store.recordNavigation("UNRECOGNIZED_SCREEN"));
            assertEquals(1, store.events().size());
            JSONObject saved = new JSONObject(store.events().get(0));
            assertEquals("android-app", saved.getJSONObject("actor").getString("id"));
            assertEquals("note.recorded", saved.getString("event_type"));
            assertEquals("EVIDENCE_ARCHIVE",
                    saved.getJSONObject("payload").getString("screen"));
        } catch (Exception e) {
            throw new AssertionError(e);
        }
    }

    private String readAsset(String name) throws Exception {
        try (InputStream in = InstrumentationRegistry.getInstrumentation()
                .getContext().getAssets().open(name);
             ByteArrayOutputStream out = new ByteArrayOutputStream()) {
            byte[] buffer = new byte[4096];
            int count;
            while ((count = in.read(buffer)) != -1) out.write(buffer, 0, count);
            return out.toString(StandardCharsets.UTF_8.name());
        }
    }

    private static String sealPackage(JSONObject... events) throws Exception {
        JSONArray chained = new JSONArray();
        String previous = "GENESIS";
        for (JSONObject event : events) {
            JSONObject body = new JSONObject();
            body.put("event", event);
            body.put("previous_hash", previous);
            String hash = IcrhStore.sha256(IcrhStore.canonicalize(body.toString()));
            JSONObject item = new JSONObject();
            item.put("event", event);
            item.put("previous_hash", previous);
            item.put("event_hash", hash);
            chained.put(item);
            previous = hash;
        }
        JSONObject body = new JSONObject();
        body.put("format_version", "icrh-package/1");
        body.put("created_at", "2026-12-27T00:00:02+00:00");
        body.put("event_count", chained.length());
        body.put("events", chained);
        body.put("head_hash", previous);
        String packageHash = IcrhStore.sha256(IcrhStore.canonicalize(body.toString()));
        body.put("package_sha256", packageHash);
        return IcrhStore.canonicalize(body.toString());
    }
}
