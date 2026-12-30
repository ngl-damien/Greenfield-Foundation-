package com.nogaslabs.greenfield;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertTrue;

import android.app.UiAutomation;
import android.content.Context;
import android.accessibilityservice.AccessibilityService;
import android.os.Bundle;
import android.os.SystemClock;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityWindowInfo;

import androidx.test.core.app.ActivityScenario;
import androidx.test.ext.junit.runners.AndroidJUnit4;
import androidx.test.platform.app.InstrumentationRegistry;

import org.junit.Test;
import org.junit.runner.RunWith;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.zip.CRC32;

@RunWith(AndroidJUnit4.class)
public final class NativeWorldLaunchTest {
    private static final String REPORT_TEXT =
            "NGL-RUN12-ANDROID-REPORT-ACCEPTANCE-7F2A";
    private static final String REPORT_SUBJECT =
            "research_dossier|prior_work_review";
    private static final String REPORT_EDITOR_HINT =
            "Describe the work you actually performed.";
    @Test
    public void nativeWorldInitialRenderAndActivityRecreationRemainLive() throws Exception {
        Context context = InstrumentationRegistry.getInstrumentation().getTargetContext();
        context.deleteFile("ngl-world-position.dat");
        File positionFile = new File(context.getFilesDir(), "ngl-world-position.dat");

        try (ActivityScenario<ObjectiveEntryActivity> scenario =
                     ActivityScenario.launch(ObjectiveEntryActivity.class)) {
            waitForPositionFile(positionFile);
            waitForNativeWindowReady(scenario);
            byte[] initialRecord = readFile(positionFile);
            assertValidPositionRecord(initialRecord, "guild_hall");
            assertActivityRemainsLive(scenario, "NativeActivity must remain live after first render");

            scenario.recreate();
            waitForPositionFile(positionFile);
            waitForNativeWindowReady(scenario);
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
        File inboxFile = new File(context.getFilesDir(), "ngl-objective-inbox.dat");
        File chronicleFile = new File(context.getFilesDir(), "ngl-world-chronicle.dat");
        assertFalse("A fresh Android acceptance run must not inherit an objective inbox",
                inboxFile.exists());
        assertFalse("A fresh Android acceptance run must not inherit a Chronicle",
                chronicleFile.exists());

        try (ActivityScenario<ObjectiveEntryActivity> scenario =
                     ActivityScenario.launch(ObjectiveEntryActivity.class)) {
            waitForPositionFile(positionFile);
            byte[] guildHallRecord = readFile(positionFile);
            assertValidPositionRecord(guildHallRecord, "guild_hall");
            assertActivityRemainsLive(scenario, "NativeActivity must be live before movement");
            waitForNativeWindowReady(scenario);

            int[] window = readNativeWindowMetrics(scenario);
            UiAutomation automation = InstrumentationRegistry.getInstrumentation().getUiAutomation();
            assertNotNull("UiAutomation must be available for cross-window touch injection", automation);

            // Guild Hall -> Research Observatory (left): a reachable horizontal move.
            tapMapCard(automation, window, 0, 0);
            waitForPositionLocation(positionFile, "research_observatory");
            byte[] observatoryRecord = readFile(positionFile);
            assertValidPositionRecord(observatoryRecord, "research_observatory");

            // Open the current Research Observatory detail page and submit its first objective report.
            tapMapCard(automation, window, 0, 0);
            SystemClock.sleep(250);
            tapResearchObjectiveReportButton(automation, window);
            assertBlankReportRejected(automation, inboxFile, chronicleFile, "   \n\t  ");
            assertBlankReportRejected(automation, inboxFile, chronicleFile, "\u2003\u00A0");
            assertBlankReportRejected(automation, inboxFile, chronicleFile, "");
            enterAndSubmitReport(automation, REPORT_TEXT);
            waitForObjectiveReportJournals(inboxFile, chronicleFile, REPORT_TEXT);

            // Return to the world map without changing the player's location.
            tapLocationHeader(automation, window);
            SystemClock.sleep(250);
            assertValidPositionRecord(readFile(positionFile), "research_observatory");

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


    private static void tapLocationHeader(UiAutomation automation, int[] window) {
        int unit = Math.max(1, Math.min(window[0] / 360, window[1] / 640));
        injectTap(automation, window[2] + window[0] / 2.0f,
                window[3] + 30 * unit);
    }

    private static void tapResearchObjectiveReportButton(UiAutomation automation, int[] window) {
        int unit = Math.max(1, Math.min(window[0] / 360, window[1] / 640));
        int maxChars = Math.max(12, (window[0] - 24 * unit) / (6 * unit));
        int buttonTop = 116;
        buttonTop += nativeSectionHeight(
                "Literature, hypotheses, experiments, and cross-disciplinary investigation", 3, maxChars);
        buttonTop += nativeSectionHeight(
                "Research leads remain leads until independently checked; experiments preserve negative results and competing explanations.",
                3, maxChars);
        buttonTop += nativeSectionHeight("research_dossier", 1, maxChars);
        buttonTop += nativeSectionHeight("Review prior work", 2, maxChars);
        buttonTop += nativeSectionHeight(
                "Summarize relevant sources, methods, findings, dates, and limitations with resolving references.",
                3, maxChars);
        injectTap(automation, window[2] + window[0] / 2.0f,
                window[3] + (buttonTop + 10) * unit);
    }

    private static int nativeSectionHeight(String value, int maxLines, int maxChars) {
        return 13 + nativeWrapLineCount(value, maxChars, maxLines) * 11 + 5;
    }

    private static int nativeWrapLineCount(String value, int maxChars, int maxLines) {
        String clean = cleanNativeText(value);
        int lineCount = 0;
        String line = "";
        int start = 0;
        while (start < clean.length() && lineCount < maxLines) {
            int end = clean.indexOf(' ', start);
            String word = end < 0 ? clean.substring(start) : clean.substring(start, end);
            if (!line.isEmpty() && line.length() + 1 + word.length() > maxChars) {
                lineCount++;
                line = "";
                if (lineCount >= maxLines) break;
            }
            if (!line.isEmpty()) line += " ";
            line += word.length() > maxChars ? word.substring(0, maxChars) : word;
            if (end < 0) break;
            start = end + 1;
        }
        if (!line.isEmpty() && lineCount < maxLines) lineCount++;
        return lineCount;
    }

    private static String cleanNativeText(String input) {
        StringBuilder result = new StringBuilder();
        boolean lastSpace = true;
        for (int i = 0; i < input.length(); i++) {
            char value = input.charAt(i);
            if (Character.isLetterOrDigit(value)) {
                result.append(Character.toUpperCase(value));
                lastSpace = false;
            } else if (!lastSpace) {
                result.append(' ');
                lastSpace = true;
            }
        }
        while (result.length() > 0 && result.charAt(result.length() - 1) == ' ') {
            result.setLength(result.length() - 1);
        }
        return result.toString();
    }

    private static void assertBlankReportRejected(
            UiAutomation automation, File inboxFile, File chronicleFile, String fixture)
            throws InterruptedException {
        AccessibilityNodeInfo disclosure = waitForAccessibilityTextContaining(
                automation, "does not complete the objective or award XP");
        assertNotNull("The report dialog must disclose that submission does not complete objectives or award XP",
                disclosure);
        disclosure.recycle();

        AccessibilityNodeInfo input = waitForReportEditor(automation);
        assertNotNull("The objective report dialog must expose its uniquely identified report field", input);
        try {
            assertTrue("The report field must be editable", input.isEditable());
            assertTrue("The report field must accept focus before text injection",
                    input.performAction(AccessibilityNodeInfo.ACTION_CLICK));
            Bundle arguments = new Bundle();
            arguments.putCharSequence(
                    AccessibilityNodeInfo.ACTION_ARGUMENT_SET_TEXT_CHARSEQUENCE, fixture);
            assertTrue("The report field must accept the blank-input regression fixture",
                    input.performAction(AccessibilityNodeInfo.ACTION_SET_TEXT, arguments));
            AccessibilityNodeInfo injectedInput = waitForReportEditorValue(automation, fixture);
            assertNotNull("The report field must expose the exact injected fixture after text injection",
                    injectedInput);
            try {
                String observed = reportEditorValue(injectedInput);
                assertEquals("The report field must contain the exact injected fixture; observed="
                                + describeCodePoints(observed)
                                + "; hint=" + describeCodePoints(String.valueOf(injectedInput.getHintText())),
                        fixture, observed);
                assertTrue("The injected fixture must contain whitespace only; observed="
                                + describeCodePoints(observed),
                        isWhitespaceOnly(observed));
            } finally {
                injectedInput.recycle();
            }
        } finally {
            input.recycle();
        }

        if (hasInputMethodWindow(automation)) {
            automation.performGlobalAction(AccessibilityService.GLOBAL_ACTION_BACK);
            SystemClock.sleep(250);
        }
        AccessibilityNodeInfo submit = waitForAccessibilityNode(
                automation, null, "Retain report");
        if (submit == null) {
            submit = waitForAccessibilityNode(automation, null, "android:id/button1");
        }
        assertNotNull("The blank report must still expose its submit action", submit);
        try {
            assertTrue("The blank report action must be clickable for validation",
                    submit.performAction(AccessibilityNodeInfo.ACTION_CLICK));
        } finally {
            submit.recycle();
        }

        AccessibilityNodeInfo retainedInput = waitForReportEditor(automation);
        assertNotNull("A whitespace-only report must leave the dialog open for correction",
                retainedInput);
        try {
            assertNotNull("The report field must expose its validation error", retainedInput.getError());
            assertEquals("The report field must explain how to correct blank input",
                    "Enter the work you actually performed.", retainedInput.getError().toString());
        } finally {
            retainedInput.recycle();
        }
        assertFalse("A whitespace-only report must not create a durable inbox", inboxFile.exists());
        assertFalse("A whitespace-only report must not create a Chronicle", chronicleFile.exists());
    }

    private static AccessibilityNodeInfo waitForReportEditor(UiAutomation automation)
            throws InterruptedException {
        AccessibilityNodeInfo editor = waitForAccessibilityNode(
                automation, "android.widget.EditText", REPORT_EDITOR_HINT);
        if (editor != null) {
            CharSequence hint = editor.getHintText();
            assertNotNull("The report editor must expose its expected accessibility hint", hint);
            assertEquals("The report editor hint must identify the intended input field",
                    REPORT_EDITOR_HINT, hint.toString());
        }
        return editor;
    }

    private static AccessibilityNodeInfo waitForReportEditorValue(
            UiAutomation automation, String expected) throws InterruptedException {
        long deadline = SystemClock.elapsedRealtime() + 3000;
        while (SystemClock.elapsedRealtime() < deadline) {
            AccessibilityNodeInfo editor = waitForReportEditor(automation);
            if (editor != null) {
                if (expected.equals(reportEditorValue(editor))) return editor;
                editor.recycle();
            }
            SystemClock.sleep(100);
        }
        return waitForReportEditor(automation);
    }

    private static String reportEditorValue(AccessibilityNodeInfo editor) {
        CharSequence text = editor.getText();
        CharSequence hint = editor.getHintText();
        if (text == null || (hint != null && hint.length() > 0 && hint.toString().contentEquals(text))) {
            return "";
        }
        return text.toString();
    }

    private static String describeCodePoints(String value) {
        StringBuilder description = new StringBuilder();
        for (int offset = 0; offset < value.length();) {
            int codePoint = value.codePointAt(offset);
            if (description.length() > 0) description.append(' ');
            description.append(String.format(Locale.ROOT, "U+%04X", codePoint));
            offset += Character.charCount(codePoint);
        }
        return description.toString();
    }

    private static boolean isWhitespaceOnly(String value) {
        for (int offset = 0; offset < value.length();) {
            int codePoint = value.codePointAt(offset);
            if (!Character.isWhitespace(codePoint) && !Character.isSpaceChar(codePoint)) {
                return false;
            }
            offset += Character.charCount(codePoint);
        }
        return true;
    }

    private static void enterAndSubmitReport(UiAutomation automation, String report)
            throws InterruptedException {
        AccessibilityNodeInfo input = waitForReportEditor(automation);
        assertNotNull("The objective report dialog must expose its editable report field", input);
        try {
            Bundle arguments = new Bundle();
            arguments.putCharSequence(
                    AccessibilityNodeInfo.ACTION_ARGUMENT_SET_TEXT_CHARSEQUENCE, report);
            assertTrue("The report text must be accepted by the dialog's EditText",
                    input.performAction(AccessibilityNodeInfo.ACTION_SET_TEXT, arguments));
        } finally {
            input.recycle();
        }

        if (hasInputMethodWindow(automation)) {
            automation.performGlobalAction(AccessibilityService.GLOBAL_ACTION_BACK);
            SystemClock.sleep(250);
        }
        AccessibilityNodeInfo submit = waitForAccessibilityNode(
                automation, null, "Retain report");
        if (submit == null) {
            submit = waitForAccessibilityNode(automation, null, "android:id/button1");
        }
        assertNotNull("The objective report dialog must expose its Retain report action after the IME is hidden", submit);
        try {
            assertTrue("The Retain report action must be clickable",
                    submit.performAction(AccessibilityNodeInfo.ACTION_CLICK));
        } finally {
            submit.recycle();
        }
    }

    private static boolean hasInputMethodWindow(UiAutomation automation) {
        List<AccessibilityWindowInfo> windows = automation.getWindows();
        if (windows == null) return false;
        boolean visible = false;
        for (AccessibilityWindowInfo window : windows) {
            if (window.getType() == AccessibilityWindowInfo.TYPE_INPUT_METHOD) visible = true;
            window.recycle();
        }
        return visible;
    }

    private static AccessibilityNodeInfo waitForAccessibilityTextContaining(
            UiAutomation automation, String phrase) throws InterruptedException {
        long deadline = SystemClock.elapsedRealtime() + 10000;
        while (SystemClock.elapsedRealtime() < deadline) {
            List<AccessibilityWindowInfo> windows = automation.getWindows();
            if (windows != null) {
                for (AccessibilityWindowInfo window : windows) {
                    AccessibilityNodeInfo root = window.getRoot();
                    AccessibilityNodeInfo found = root == null
                            ? null : findAccessibilityTextContaining(root, phrase);
                    if (root != null) root.recycle();
                    window.recycle();
                    if (found != null) return found;
                }
            }
            AccessibilityNodeInfo root = automation.getRootInActiveWindow();
            if (root != null) {
                AccessibilityNodeInfo found = findAccessibilityTextContaining(root, phrase);
                root.recycle();
                if (found != null) return found;
            }
            SystemClock.sleep(100);
        }
        return null;
    }

    private static AccessibilityNodeInfo findAccessibilityTextContaining(
            AccessibilityNodeInfo node, String phrase) {
        CharSequence text = node.getText();
        CharSequence description = node.getContentDescription();
        if ((text != null && text.toString().contains(phrase)) ||
                (description != null && description.toString().contains(phrase))) {
            return AccessibilityNodeInfo.obtain(node);
        }
        for (int i = 0; i < node.getChildCount(); i++) {
            AccessibilityNodeInfo child = node.getChild(i);
            if (child == null) continue;
            AccessibilityNodeInfo found = findAccessibilityTextContaining(child, phrase);
            child.recycle();
            if (found != null) return found;
        }
        return null;
    }

    private static AccessibilityNodeInfo waitForAccessibilityNode(
            UiAutomation automation, String className, String text) throws InterruptedException {
        long deadline = SystemClock.elapsedRealtime() + 10000;
        while (SystemClock.elapsedRealtime() < deadline) {
            List<AccessibilityWindowInfo> windows = automation.getWindows();
            if (windows != null) {
                for (AccessibilityWindowInfo window : windows) {
                    AccessibilityNodeInfo root = window.getRoot();
                    AccessibilityNodeInfo found = root == null
                            ? null : findAccessibilityNode(root, className, text);
                    if (root != null) root.recycle();
                    window.recycle();
                    if (found != null) return found;
                }
            }
            AccessibilityNodeInfo root = automation.getRootInActiveWindow();
            if (root != null) {
                AccessibilityNodeInfo found = findAccessibilityNode(root, className, text);
                root.recycle();
                if (found != null) return found;
            }
            SystemClock.sleep(100);
        }
        return null;
    }

    private static AccessibilityNodeInfo findAccessibilityNode(
            AccessibilityNodeInfo node, String className, String text) {
        CharSequence nodeClass = node.getClassName();
        CharSequence nodeText = node.getText();
        CharSequence nodeDescription = node.getContentDescription();
        CharSequence nodeHint = node.getHintText();
        String viewId = node.getViewIdResourceName();
        boolean textMatches = text == null ||
                (nodeText != null && text.contentEquals(nodeText)) ||
                (nodeDescription != null && text.contentEquals(nodeDescription)) ||
                (nodeHint != null && text.contentEquals(nodeHint)) ||
                text.equals(viewId);
        if ((className == null || (nodeClass != null && className.contentEquals(nodeClass))) &&
                textMatches) {
            return AccessibilityNodeInfo.obtain(node);
        }
        for (int i = 0; i < node.getChildCount(); i++) {
            AccessibilityNodeInfo child = node.getChild(i);
            if (child == null) continue;
            AccessibilityNodeInfo found = findAccessibilityNode(child, className, text);
            child.recycle();
            if (found != null) return found;
        }
        return null;
    }

    private static void waitForObjectiveReportJournals(
            File inboxFile, File chronicleFile, String report) throws Exception {
        long deadline = SystemClock.elapsedRealtime() + 10000;
        while (SystemClock.elapsedRealtime() < deadline) {
            if (inboxFile.isFile() && chronicleFile.isFile()) {
                try {
                    assertObjectiveReportJournals(
                            readFile(inboxFile), readFile(chronicleFile), report);
                    return;
                } catch (AssertionError | RuntimeException transientState) {
                    // The native event loop may still be appending the Chronicle and ack records.
                }
            }
            SystemClock.sleep(100);
        }
        assertObjectiveReportJournals(readFile(inboxFile), readFile(chronicleFile), report);
    }

    private static void assertObjectiveReportJournals(
            byte[] inboxBytes, byte[] chronicleBytes, String report) {
        List<JournalRecord> inbox = readJournal(inboxBytes);
        assertEquals("The inbox must contain one pending report and one Chronicle acknowledgement",
                2, inbox.size());
        JournalRecord pending = inbox.get(0);
        JournalRecord acknowledged = inbox.get(1);
        assertEquals("Pending inbox record kind", 7, pending.kind);
        assertEquals("Acknowledgement inbox record kind", 8, acknowledged.kind);
        assertTrue("Pending record ID must carry the pending prefix", pending.eventId.startsWith("p:"));
        assertEquals("Acknowledgement ID must pair with the pending event",
                "a:" + pending.eventId.substring(2), acknowledged.eventId);
        assertEquals("Acknowledgement must reference the exact pending event",
                1, acknowledged.relatedEventIds.size());
        assertEquals(pending.eventId, acknowledged.relatedEventIds.get(0));
        assertEquals(REPORT_SUBJECT, pending.subjectId);
        assertEquals(REPORT_SUBJECT, acknowledged.subjectId);
        assertEquals(report, pending.summary);
        assertEquals("Chronicle acknowledgement recorded.", acknowledged.summary);
        assertEquals("local-device-session", pending.actorId);
        assertEquals("local-device-session", acknowledged.actorId);
        assertEquals("Inbox provenance remains unknown", 4, pending.provenance);
        assertEquals("Acknowledgement provenance remains unknown", 4, acknowledged.provenance);

        List<JournalRecord> chronicle = readJournal(chronicleBytes);
        assertEquals("The Chronicle must retain exactly one objective submission", 1, chronicle.size());
        JournalRecord submitted = chronicle.get(0);
        assertEquals("Objective reports remain proposal submissions, not completion", 0, submitted.kind);
        assertEquals(pending.eventId.substring(2), submitted.eventId);
        assertEquals("prior_work_review", submitted.subjectId);
        assertEquals(report, submitted.summary);
        assertEquals("local-device-session", submitted.actorId);
        assertEquals("Chronicle provenance remains unknown", 4, submitted.provenance);
    }

    private static List<JournalRecord> readJournal(byte[] bytes) {
        byte[] magic = "NGLCHR2\n".getBytes(StandardCharsets.UTF_8);
        assertTrue("Journal must contain a header and at least one record", bytes.length > magic.length);
        for (int i = 0; i < magic.length; i++) {
            assertEquals("Journal magic byte " + i, magic[i], bytes[i]);
        }

        List<JournalRecord> records = new ArrayList<>();
        int offset = magic.length;
        while (offset < bytes.length) {
            int payloadSize = readLittleEndianInt(bytes, offset);
            offset += 4;
            assertTrue("Journal payload size must be bounded", payloadSize > 0 && payloadSize <= 65536);
            assertTrue("Journal frame must be complete", offset + payloadSize + 4 <= bytes.length);

            CRC32 crc = new CRC32();
            crc.update(bytes, offset, payloadSize);
            long storedCrc = readUnsignedLittleEndianInt(bytes, offset + payloadSize);
            assertEquals("Journal frame CRC must match its payload", crc.getValue(), storedCrc);

            ByteBuffer payload = ByteBuffer.wrap(bytes, offset, payloadSize)
                    .slice().order(ByteOrder.LITTLE_ENDIAN);
            assertEquals("Journal record version", 2, payload.getInt());
            int kind = payload.getInt();
            int provenance = payload.getInt();
            String declaredAt = readJournalString(payload, 64);
            String eventId = readJournalString(payload, 128);
            String actorId = readJournalString(payload, 128);
            String subjectId = readJournalString(payload, 256);
            String summary = readJournalString(payload, 4096);
            int relatedCount = payload.getInt();
            assertTrue("Related event count must be bounded", relatedCount >= 0 && relatedCount <= 32);
            List<String> related = new ArrayList<>();
            for (int i = 0; i < relatedCount; i++) related.add(readJournalString(payload, 128));
            int evidenceCount = payload.getInt();
            assertTrue("Evidence reference count must be bounded", evidenceCount >= 0 && evidenceCount <= 32);
            for (int i = 0; i < evidenceCount; i++) readJournalString(payload, 2048);
            assertEquals("Journal payload must be fully consumed", 0, payload.remaining());
            assertTrue("Journal event kind must be known", kind >= 0 && kind <= 8);
            assertTrue("Journal provenance must be known", provenance >= 0 && provenance <= 4);
            records.add(new JournalRecord(kind, provenance, eventId, actorId,
                    subjectId, summary, related, declaredAt));
            offset += payloadSize + 4;
        }
        assertEquals("Journal frames must consume the complete file", bytes.length, offset);
        return records;
    }

    private static String readJournalString(ByteBuffer payload, int maximum) {
        int length = payload.getInt();
        assertTrue("Journal string length must be bounded", length >= 0 &&
                length <= maximum && length <= payload.remaining());
        byte[] value = new byte[length];
        payload.get(value);
        return new String(value, StandardCharsets.UTF_8);
    }

    private static int readLittleEndianInt(byte[] bytes, int offset) {
        return (int) readUnsignedLittleEndianInt(bytes, offset);
    }

    private static long readUnsignedLittleEndianInt(byte[] bytes, int offset) {
        assertTrue("Journal integer must fit in the byte array", offset >= 0 && offset + 4 <= bytes.length);
        return ((long) bytes[offset] & 0xffL) |
                (((long) bytes[offset + 1] & 0xffL) << 8) |
                (((long) bytes[offset + 2] & 0xffL) << 16) |
                (((long) bytes[offset + 3] & 0xffL) << 24);
    }

    private static final class JournalRecord {
        final int kind;
        final int provenance;
        final String eventId;
        final String actorId;
        final String subjectId;
        final String summary;
        final List<String> relatedEventIds;
        final String declaredAt;

        JournalRecord(int kind, int provenance, String eventId, String actorId,
                      String subjectId, String summary, List<String> relatedEventIds,
                      String declaredAt) {
            this.kind = kind;
            this.provenance = provenance;
            this.eventId = eventId;
            this.actorId = actorId;
            this.subjectId = subjectId;
            this.summary = summary;
            this.relatedEventIds = relatedEventIds;
            this.declaredAt = declaredAt;
        }
    }

    private static void waitForNativeWindowReady(
            ActivityScenario<ObjectiveEntryActivity> scenario) throws InterruptedException {
        long deadline = SystemClock.elapsedRealtime() + 10000;
        while (SystemClock.elapsedRealtime() < deadline) {
            final boolean[] ready = {false};
            scenario.onActivity(activity -> {
                View content = activity.findViewById(android.R.id.content);
                View decor = activity.getWindow().getDecorView();
                ready[0] = activity.hasWindowFocus()
                        && content != null
                        && content.isAttachedToWindow()
                        && content.isShown()
                        && content.getWidth() > 0
                        && content.getHeight() > 0
                        && content.getWindowToken() != null
                        && decor.isAttachedToWindow()
                        && decor.isShown()
                        && decor.getWidth() > 0
                        && decor.getHeight() > 0;
            });
            if (ready[0]) {
                CountDownLatch nextFrame = new CountDownLatch(1);
                scenario.onActivity(activity ->
                        activity.getWindow().getDecorView().postOnAnimation(nextFrame::countDown));
                if (nextFrame.await(2, TimeUnit.SECONDS)) {
                    // NativeActivity takes the window surface directly; focus plus a
                    // subsequent UI frame is the public readiness boundary available
                    // to this test without reflecting into framework-private fields.
                    SystemClock.sleep(150);
                    return;
                }
            }
            SystemClock.sleep(50);
        }
        assertTrue("NativeActivity window must be attached, visible, laid out, and focused before input injection",
                false);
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
        File inboxFile = new File(context.getFilesDir(), "ngl-objective-inbox.dat");
        File chronicleFile = new File(context.getFilesDir(), "ngl-world-chronicle.dat");
        assertTrue("The world-position record must still exist after host force-stop, before relaunch",
                positionFile.isFile() && positionFile.length() > 0);
        byte[] preLaunchRecord = readFile(positionFile);
        assertValidPositionRecord(preLaunchRecord, "evidence_archive");
        assertArrayEquals(
                "The exact non-default world-position record must survive process death before startup",
                expectedRecord, preLaunchRecord);

        byte[] inboxBeforeLaunch = readFile(inboxFile);
        byte[] chronicleBeforeLaunch = readFile(chronicleFile);
        assertObjectiveReportJournals(inboxBeforeLaunch, chronicleBeforeLaunch, REPORT_TEXT);

        try (ActivityScenario<ObjectiveEntryActivity> relaunched =
                     ActivityScenario.launch(ObjectiveEntryActivity.class)) {
            waitForPositionFile(positionFile);
            assertActivityRemainsLive(relaunched, "Relaunched NativeActivity must remain live");
            SystemClock.sleep(500);
            byte[] restoredRecord = readFile(positionFile);
            assertValidPositionRecord(restoredRecord, "evidence_archive");
            assertArrayEquals(
                    "Native startup must preserve the moved location after process relaunch",
                    expectedRecord, restoredRecord);
            assertArrayEquals(
                    "Restart replay must not append a duplicate inbox event or acknowledgement",
                    inboxBeforeLaunch, readFile(inboxFile));
            assertArrayEquals(
                    "Restart replay must not duplicate the retained Chronicle submission",
                    chronicleBeforeLaunch, readFile(chronicleFile));
            assertObjectiveReportJournals(readFile(inboxFile), readFile(chronicleFile), REPORT_TEXT);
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
