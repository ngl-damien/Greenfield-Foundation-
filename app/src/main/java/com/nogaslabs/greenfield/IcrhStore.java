package com.nogaslabs.greenfield;

import android.content.Context;
import android.database.Cursor;
import android.database.SQLException;
import android.database.sqlite.SQLiteDatabase;
import android.database.sqlite.SQLiteOpenHelper;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;
import org.json.JSONTokener;

import java.io.Closeable;
import java.math.BigInteger;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.time.OffsetDateTime;
import java.time.ZoneOffset;
import java.time.format.DateTimeFormatter;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.HashSet;
import java.util.Iterator;
import java.util.List;
import java.util.Set;
import java.util.UUID;

/**
 * App-private durable ICRH event store.
 *
 * This is a local integrity-checked reference store, not an authenticated
 * identity system or privileged-attacker-proof trust anchor.
 */
public final class IcrhStore implements Closeable {
    public static final String DEFAULT_DATABASE = "icrh_events.db";
    public static final int DATABASE_VERSION = 2;

    private static final BigInteger MAX_SAFE_INTEGER = new BigInteger("9007199254740991");
    private static final String FORMAT_VERSION = "icrh-package/1";
    private static final String EVENT_SCHEMA_VERSION = "1";
    private static final Set<String> EVENT_TYPES = Collections.unmodifiableSet(
            new HashSet<>(Arrays.asList(
                    "claim.recorded", "evidence.registered", "decision.recorded",
                    "action.state_changed", "issue.recorded", "note.recorded",
                    "claim.adjudicated", "record.superseded")));
    private static final Set<String> PROVENANCE = Collections.unmodifiableSet(
            new HashSet<>(Arrays.asList(
                    "founder-provided", "verified-by-artifact",
                    "unknown", "external-assertion")));

    private final SQLiteOpenHelper helper;
    private boolean closed;

    public IcrhStore(Context context) {
        this(context, DEFAULT_DATABASE);
    }

    IcrhStore(Context context, String databaseName) {
        helper = new SQLiteOpenHelper(context.getApplicationContext(),
                databaseName, null, DATABASE_VERSION) {
            @Override
            public void onConfigure(SQLiteDatabase db) {
                super.onConfigure(db);
                db.execSQL("PRAGMA synchronous=FULL");
            }

            @Override
            public void onCreate(SQLiteDatabase db) {
                db.execSQL("CREATE TABLE events (" +
                        "sequence INTEGER PRIMARY KEY AUTOINCREMENT," +
                        "event_id TEXT NOT NULL UNIQUE," +
                        "event_json TEXT NOT NULL," +
                        "event_sha256 TEXT NOT NULL)");
                createAppendOnlyGuards(db);
            }

            @Override
            public void onUpgrade(SQLiteDatabase db, int oldVersion, int newVersion) {
                if (oldVersion == 1 && newVersion == 2) {
                    createAppendOnlyGuards(db);
                    return;
                }
                throw new IllegalStateException("Unsupported ICRH database migration "
                        + oldVersion + " -> " + newVersion);
            }
        };
        helper.setWriteAheadLoggingEnabled(true);
        try {
            verifyAll();
        } catch (RuntimeException failure) {
            helper.close();
            closed = true;
            throw failure;
        }
    }

    private static void createAppendOnlyGuards(SQLiteDatabase db) {
        db.execSQL("CREATE TRIGGER IF NOT EXISTS events_no_update " +
                "BEFORE UPDATE ON events BEGIN " +
                "SELECT RAISE(ABORT, 'ICRH event rows are append-only'); END");
        db.execSQL("CREATE TRIGGER IF NOT EXISTS events_no_delete " +
                "BEFORE DELETE ON events BEGIN " +
                "SELECT RAISE(ABORT, 'ICRH event rows are append-only'); END");
    }

    private SQLiteDatabase database() {
        if (closed) throw new IllegalStateException("ICRH store is closed");
        return helper.getWritableDatabase();
    }

    public synchronized String append(String eventJson) {
        JSONObject event = parseObject(eventJson);
        validateEvent(event);
        String canonicalEvent = canonicalize(event);
        if (!canonicalEvent.equals(eventJson)) {
            throw new IllegalArgumentException("Event JSON is not canonical");
        }
        String eventId = event.optString("event_id", "");
        String eventDigest = sha256(canonicalEvent);
        SQLiteDatabase db = database();
        db.beginTransactionNonExclusive();
        try {
            try (Cursor cursor = db.query("events",
                    new String[]{"event_json", "event_sha256"},
                    "event_id=?", new String[]{eventId},
                    null, null, null, "1")) {
                if (cursor.moveToFirst()) {
                    String existingJson = cursor.getString(0);
                    String existingDigest = cursor.getString(1);
                    verifyStoredRow(eventId, existingJson, existingDigest);
                    if (existingJson.equals(canonicalEvent)) {
                        db.setTransactionSuccessful();
                        return "duplicate-no-op";
                    }
                    throw new IllegalStateException(
                            "event_id collision: same ID, different content");
                }
            }
            // ContentValues preserves SQLite's typed binding.
            android.content.ContentValues row = new android.content.ContentValues();
            row.put("event_id", eventId);
            row.put("event_json", canonicalEvent);
            row.put("event_sha256", eventDigest);
            db.insertOrThrow("events", null, row);
            db.setTransactionSuccessful();
            return "appended";
        } catch (SQLException e) {
            throw new IllegalStateException("ICRH SQLite append failed", e);
        } finally {
            db.endTransaction();
        }
    }

    public synchronized List<String> events() {
        SQLiteDatabase db = database();
        List<String> result = new ArrayList<>();
        try (Cursor cursor = db.query("events",
                new String[]{"event_id", "event_json", "event_sha256"},
                null, null, null, null, "sequence ASC")) {
            while (cursor.moveToNext()) {
                String eventId = cursor.getString(0);
                String eventJson = cursor.getString(1);
                String storedDigest = cursor.getString(2);
                verifyStoredRow(eventId, eventJson, storedDigest);
                result.add(eventJson);
            }
        } catch (SQLException e) {
            throw new IllegalStateException("ICRH SQLite read failed", e);
        }
        return result;
    }

    public synchronized int[] ingestPackage(String packageJson) {
        JSONObject packageObject = parseObject(packageJson);
        if (!canonicalize(packageObject).equals(packageJson)) {
            throw new IllegalArgumentException("Package JSON must use canonical ICRH encoding");
        }
        List<String> incoming = verifyPackage(packageObject);
        SQLiteDatabase db = database();
        int added = 0;
        int duplicates = 0;
        db.beginTransactionNonExclusive();
        try {
            // Preflight every ID before inserting anything.
            for (String eventJson : incoming) {
                JSONObject event = parseObject(eventJson);
                String eventId = event.optString("event_id", "");
                try (Cursor cursor = db.query("events",
                        new String[]{"event_json", "event_sha256"},
                        "event_id=?", new String[]{eventId},
                        null, null, null, "1")) {
                    if (cursor.moveToFirst()) {
                        String existingJson = cursor.getString(0);
                        verifyStoredRow(eventId, existingJson, cursor.getString(1));
                        if (!existingJson.equals(eventJson)) {
                            throw new IllegalStateException(
                                    "event_id collision: package not ingested");
                        }
                        duplicates++;
                    }
                }
            }
            for (String eventJson : incoming) {
                JSONObject event = parseObject(eventJson);
                String eventId = event.optString("event_id", "");
                try (Cursor cursor = db.query("events", new String[]{"sequence"},
                        "event_id=?", new String[]{eventId},
                        null, null, null, "1")) {
                    if (cursor.moveToFirst()) continue;
                }
                android.content.ContentValues row = new android.content.ContentValues();
                row.put("event_id", eventId);
                row.put("event_json", eventJson);
                row.put("event_sha256", sha256(eventJson));
                db.insertOrThrow("events", null, row);
                added++;
            }
            db.setTransactionSuccessful();
            return new int[]{added, duplicates};
        } catch (SQLException e) {
            throw new IllegalStateException("ICRH package ingestion failed", e);
        } finally {
            db.endTransaction();
        }
    }

    public synchronized String exportPackage() {
        List<String> storedEvents = events();
        JSONArray chained = new JSONArray();
        String previous = "GENESIS";
        try {
            for (String eventJson : storedEvents) {
                JSONObject event = parseObject(eventJson);
                JSONObject chainBody = new JSONObject();
                chainBody.put("event", event);
                chainBody.put("previous_hash", previous);
                String eventHash = sha256(canonicalize(chainBody));
                JSONObject item = new JSONObject();
                item.put("event", event);
                item.put("previous_hash", previous);
                item.put("event_hash", eventHash);
                chained.put(item);
                previous = eventHash;
            }
            JSONObject body = new JSONObject();
            body.put("format_version", FORMAT_VERSION);
            body.put("created_at", now());
            body.put("event_count", chained.length());
            body.put("events", chained);
            body.put("head_hash", previous);
            String packageHash = sha256(canonicalize(body));
            body.put("package_sha256", packageHash);
            return canonicalize(body);
        } catch (JSONException e) {
            throw new IllegalStateException("Could not export ICRH package", e);
        }
    }

    public synchronized void verifyAll() {
        events();
    }

    public synchronized boolean recordNavigation(String screen) {
        if (!("FOUNDER_CHAMBER".equals(screen)
                || "EVIDENCE_ARCHIVE".equals(screen)
                || "AI_WORKBENCH".equals(screen))) {
            return false;
        }
        try {
            JSONObject actor = new JSONObject();
            actor.put("id", "android-app");
            actor.put("kind", "application");
            JSONObject payload = new JSONObject();
            payload.put("action", "navigation");
            payload.put("screen", screen);
            JSONObject event = new JSONObject();
            event.put("event_id", UUID.randomUUID().toString());
            event.put("event_type", "note.recorded");
            event.put("schema_version", EVENT_SCHEMA_VERSION);
            event.put("occurred_at", now());
            event.put("actor", actor);
            event.put("provenance", "external-assertion");
            event.put("payload", payload);
            event.put("links", new JSONArray());
            event.put("evidence_refs", new JSONArray());
            append(canonicalize(event));
            return true;
        } catch (JSONException | RuntimeException e) {
            return false;
        }
    }

    @Override
    public synchronized void close() {
        if (!closed) {
            helper.close();
            closed = true;
        }
    }

    private static List<String> verifyPackage(JSONObject packageObject) {
        requireKeys(packageObject, "created_at", "event_count", "events",
                "format_version", "head_hash", "package_sha256");
        if (!FORMAT_VERSION.equals(
                requireString(packageObject.opt("format_version"), "format_version"))) {
            throw new IllegalArgumentException("Unsupported ICRH package format");
        }
        requireTimestamp(requireString(packageObject.opt("created_at"), "created_at"));
        JSONArray items = packageObject.optJSONArray("events");
        if (items == null) throw new IllegalArgumentException("events must be an array");
        Object count = packageObject.opt("event_count");
        if (!(count instanceof Number)
                || !Integer.toString(items.length()).equals(count.toString())) {
            throw new IllegalArgumentException("event_count mismatch");
        }
        JSONObject body = new JSONObject();
        try {
            for (String key : new String[]{"created_at", "event_count", "events",
                    "format_version", "head_hash"}) {
                body.put(key, packageObject.get(key));
            }
        } catch (JSONException e) {
            throw new IllegalArgumentException("Malformed ICRH package", e);
        }
        String expectedPackageHash = requireString(
                packageObject.opt("package_sha256"), "package_sha256");
        if (!sha256(canonicalize(body)).equals(expectedPackageHash)) {
            throw new IllegalArgumentException("Package checksum mismatch");
        }

        String previous = "GENESIS";
        Set<String> ids = new HashSet<>();
        List<String> result = new ArrayList<>();
        for (int i = 0; i < items.length(); i++) {
            JSONObject item = items.optJSONObject(i);
            if (item == null) throw new IllegalArgumentException("Malformed chained event");
            requireKeys(item, "event", "event_hash", "previous_hash");
            JSONObject event = item.optJSONObject("event");
            if (event == null) throw new IllegalArgumentException("Malformed event");
            validateEvent(event);
            String eventJson = canonicalize(event);
            String eventId = event.optString("event_id", "");
            if (!ids.add(eventId)) throw new IllegalArgumentException("Duplicate event_id");
            if (!previous.equals(requireString(
                    item.opt("previous_hash"), "previous_hash"))) {
                throw new IllegalArgumentException("Broken event chain");
            }
            JSONObject chainBody = new JSONObject();
            try {
                chainBody.put("event", event);
                chainBody.put("previous_hash", previous);
            } catch (JSONException e) {
                throw new IllegalArgumentException("Malformed chained event", e);
            }
            String calculated = sha256(canonicalize(chainBody));
            if (!calculated.equals(requireString(item.opt("event_hash"), "event_hash"))) {
                throw new IllegalArgumentException("Event hash mismatch");
            }
            previous = calculated;
            result.add(eventJson);
        }
        if (!previous.equals(requireString(packageObject.opt("head_hash"), "head_hash"))) {
            throw new IllegalArgumentException("head_hash mismatch");
        }
        return result;
    }

    private static void verifyStoredRow(String eventId, String eventJson, String digest) {
        JSONObject event = parseObject(eventJson);
        validateEvent(event);
        if (!eventId.equals(event.optString("event_id"))
                || !canonicalize(event).equals(eventJson)
                || !sha256(eventJson).equals(digest)) {
            throw new IntegrityException("Stored event integrity check failed");
        }
    }

    private static void validateEvent(JSONObject event) {
        requireKeys(event, "actor", "event_id", "event_type", "evidence_refs",
                "links", "occurred_at", "payload", "provenance", "schema_version");
        String id = requireString(event.opt("event_id"), "event_id");
        try {
            if (!UUID.fromString(id).toString().equalsIgnoreCase(id)) {
                throw new IllegalArgumentException("event_id must be a canonical UUID");
            }
        } catch (IllegalArgumentException e) {
            throw new IllegalArgumentException("event_id must be a UUID", e);
        }
        if (!EVENT_TYPES.contains(requireString(event.opt("event_type"), "event_type"))) {
            throw new IllegalArgumentException("Unsupported event_type");
        }
        if (!EVENT_SCHEMA_VERSION.equals(
                requireString(event.opt("schema_version"), "schema_version"))) {
            throw new IllegalArgumentException("Unsupported event schema version");
        }
        if (!PROVENANCE.contains(requireString(event.opt("provenance"), "provenance"))) {
            throw new IllegalArgumentException("Unknown provenance class");
        }
        JSONObject actor = event.optJSONObject("actor");
        if (actor == null) throw new IllegalArgumentException("actor must be an object");
        requireNonBlank(requireString(actor.opt("id"), "actor.id"), "actor.id");
        requireNonBlank(requireString(actor.opt("kind"), "actor.kind"), "actor.kind");
        if (event.optJSONObject("payload") == null) {
            throw new IllegalArgumentException("payload must be an object");
        }
        requireStringArray(event.optJSONArray("links"), "links");
        requireStringArray(event.optJSONArray("evidence_refs"), "evidence_refs");
        requireTimestamp(requireString(event.opt("occurred_at"), "occurred_at"));
        if ("action.state_changed".equals(event.optString("event_type"))) {
            JSONObject payload = event.optJSONObject("payload");
            String state = requireString(payload.opt("state"), "payload.state");
            if (!Arrays.asList("proposed", "authorized", "attempted", "observed",
                    "verified", "failed", "cancelled", "ambiguous").contains(state)) {
                throw new IllegalArgumentException("Invalid action state");
            }
        }
    }

    private static String requireString(Object value, String name) {
        if (!(value instanceof String)) {
            throw new IllegalArgumentException(name + " must be a string");
        }
        return (String) value;
    }

    private static void requireStringArray(JSONArray array, String name) {
        if (array == null) throw new IllegalArgumentException(name + " must be an array");
        for (int i = 0; i < array.length(); i++) {
            Object value = array.opt(i);
            if (!(value instanceof String) || ((String) value).trim().isEmpty()) {
                throw new IllegalArgumentException(name + " must contain nonblank strings");
            }
        }
    }

    private static void requireTimestamp(String value) {
        try {
            OffsetDateTime.parse(value);
        } catch (RuntimeException e) {
            throw new IllegalArgumentException("Timestamp must be ISO-8601 with an offset", e);
        }
    }

    private static void requireNonBlank(String value, String name) {
        if (value == null || value.trim().isEmpty()) {
            throw new IllegalArgumentException(name + " must be nonblank");
        }
    }

    private static List<String> objectKeys(JSONObject object) {
        List<String> keys = new ArrayList<>();
        Iterator<String> iterator = object.keys();
        while (iterator.hasNext()) keys.add(iterator.next());
        return keys;
    }

    private static void requireKeys(JSONObject object, String... expected) {
        Set<String> keys = new HashSet<>();
        for (String key : expected) keys.add(key);
        Set<String> actual = new HashSet<>(objectKeys(object));
        if (!actual.equals(keys)) {
            throw new IllegalArgumentException("Unexpected or missing JSON object fields");
        }
    }

    private static JSONObject parseObject(String json) {
        try {
            JSONTokener tokener = new JSONTokener(json);
            Object value = tokener.nextValue();
            if (!(value instanceof JSONObject) || tokener.nextClean() != 0) {
                throw new IllegalArgumentException("Expected one JSON object");
            }
            return (JSONObject) value;
        } catch (JSONException e) {
            throw new IllegalArgumentException("Malformed JSON object", e);
        }
    }

    static String canonicalize(String json) {
        JSONTokener tokener = new JSONTokener(json);
        try {
            Object value = tokener.nextValue();
            if (tokener.nextClean() != 0) {
                throw new IllegalArgumentException("Trailing JSON content");
            }
            return canonicalize(value);
        } catch (JSONException e) {
            throw new IllegalArgumentException("Malformed JSON", e);
        }
    }

    private static String canonicalize(Object value) {
        if (value == null || value == JSONObject.NULL) return "null";
        if (value instanceof JSONObject) {
            JSONObject object = (JSONObject) value;
            List<String> keys = objectKeys(object);
            keys.sort(IcrhStore::compareCodePoints);
            StringBuilder out = new StringBuilder("{");
            for (int i = 0; i < keys.size(); i++) {
                if (i > 0) out.append(',');
                String key = keys.get(i);
                out.append(quote(key)).append(':').append(canonicalize(object.opt(key)));
            }
            return out.append('}').toString();
        }
        if (value instanceof JSONArray) {
            JSONArray array = (JSONArray) value;
            StringBuilder out = new StringBuilder("[");
            for (int i = 0; i < array.length(); i++) {
                if (i > 0) out.append(',');
                out.append(canonicalize(array.opt(i)));
            }
            return out.append(']').toString();
        }
        if (value instanceof String) return quote((String) value);
        if (value instanceof Boolean) return value.toString();
        if (value instanceof Number) {
            String number = value.toString();
            if (number.indexOf('.') >= 0 || number.indexOf('e') >= 0
                    || number.indexOf('E') >= 0 || "NaN".equals(number)
                    || "Infinity".equals(number) || "-Infinity".equals(number)) {
                throw new IllegalArgumentException(
                        "Floating-point and non-finite numbers are outside native ICRH v1 support");
            }
            try {
                BigInteger integer = new BigInteger(number);
                if (integer.abs().compareTo(MAX_SAFE_INTEGER) > 0) {
                    throw new IllegalArgumentException(
                            "Integer is outside the portable ICRH v1 safe range");
                }
                return integer.toString();
            } catch (NumberFormatException e) {
                throw new IllegalArgumentException("Unsupported JSON integer", e);
            }
        }
        throw new IllegalArgumentException("Unsupported JSON value type");
    }

    private static int compareCodePoints(String left, String right) {
        int i = 0, j = 0;
        while (i < left.length() && j < right.length()) {
            int a = left.codePointAt(i);
            int b = right.codePointAt(j);
            if (a != b) return Integer.compare(a, b);
            i += Character.charCount(a);
            j += Character.charCount(b);
        }
        return Integer.compare(left.length() - i, right.length() - j);
    }

    private static String quote(String value) {
        StringBuilder out = new StringBuilder("\"");
        final char[] hex = "0123456789abcdef".toCharArray();
        for (int i = 0; i < value.length(); i++) {
            char c = value.charAt(i);
            if (Character.isHighSurrogate(c)) {
                if (i + 1 >= value.length()
                        || !Character.isLowSurrogate(value.charAt(i + 1))) {
                    throw new IllegalArgumentException("Unpaired Unicode surrogate");
                }
                out.append(c).append(value.charAt(++i));
                continue;
            }
            if (Character.isLowSurrogate(c)) {
                throw new IllegalArgumentException("Unpaired Unicode surrogate");
            }
            switch (c) {
                case '"': out.append("\\\""); break;
                case '\\': out.append("\\\\"); break;
                case '\b': out.append("\\b"); break;
                case '\f': out.append("\\f"); break;
                case '\n': out.append("\\n"); break;
                case '\r': out.append("\\r"); break;
                case '\t': out.append("\\t"); break;
                default:
                    if (c < 0x20) {
                        out.append("\\u")
                                .append(hex[(c >> 12) & 0xf])
                                .append(hex[(c >> 8) & 0xf])
                                .append(hex[(c >> 4) & 0xf])
                                .append(hex[c & 0xf]);
                    } else {
                        out.append(c);
                    }
            }
        }
        return out.append('"').toString();
    }

    static String sha256(String value) {
        try {
            byte[] digest = MessageDigest.getInstance("SHA-256")
                    .digest(value.getBytes(StandardCharsets.UTF_8));
            StringBuilder out = new StringBuilder(digest.length * 2);
            for (byte b : digest) out.append(String.format("%02x", b & 0xff));
            return out.toString();
        } catch (NoSuchAlgorithmException e) {
            throw new IllegalStateException("SHA-256 unavailable", e);
        }
    }

    private static String now() {
        return DateTimeFormatter.ofPattern("yyyy-MM-dd'T'HH:mm:ss.SSSSSSXXX")
                .format(OffsetDateTime.now(ZoneOffset.UTC));
    }

    public static final class IntegrityException extends IllegalStateException {
        IntegrityException(String message) { super(message); }
    }
}
