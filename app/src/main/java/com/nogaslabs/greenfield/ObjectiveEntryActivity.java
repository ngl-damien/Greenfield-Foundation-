package com.nogaslabs.greenfield;

import android.app.AlertDialog;
import android.app.NativeActivity;
import android.text.InputFilter;
import android.text.InputType;
import android.view.WindowManager;
import android.widget.EditText;
import android.widget.Toast;

/** A small native-activity dialog for submitting the player's own work report. */
public final class ObjectiveEntryActivity extends NativeActivity {
    // NativeActivity loads libngl_native with dlopen for android_main, but that
    // does not register the library with this Java ClassLoader for JNI methods.
    // Load the same library through the VM as well so nativeSubmitObjectiveReport
    // resolves to the exported JNI symbol in main.cpp.
    static {
        System.loadLibrary("ngl_native");
    }

    public void openObjectiveReport(
            long stateHandle,
            String questId,
            String objectiveId,
            String title,
            String acceptanceCriteria) {
        runOnUiThread(() -> {
            final EditText editor = new EditText(this);
            editor.setInputType(InputType.TYPE_CLASS_TEXT
                    | InputType.TYPE_TEXT_FLAG_MULTI_LINE
                    | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES
                    | InputType.TYPE_TEXT_FLAG_AUTO_CORRECT);
            editor.setMinLines(4);
            editor.setMaxLines(8);
            editor.setGravity(android.view.Gravity.TOP);
            editor.setFilters(new InputFilter[] { new InputFilter.LengthFilter(4096) });
            editor.setHint("Describe the work you actually performed.");

            final AlertDialog dialog = new AlertDialog.Builder(this)
                    .setTitle("Submit work report")
                    .setMessage(title + "\n\n" + acceptanceCriteria
                            + "\n\nThis retains your report as unverified history. "
                            + "It does not complete the objective or award XP.")
                    .setView(editor)
                    .setNegativeButton("Cancel", (ignored, which) -> { })
                    .setPositiveButton("Retain report", null)
                    .create();
            dialog.setOnShowListener(ignored -> {
                dialog.getWindow().setSoftInputMode(
                        WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_VISIBLE);
                editor.requestFocus();
                dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(view -> {
                    final String report = editor.getText().toString();
                    if (isBlankReport(report)) {
                        editor.setError("Enter the work you actually performed.");
                        return;
                    }
                    nativeSubmitObjectiveReport(
                            stateHandle, questId, objectiveId, report);
                    dialog.dismiss();
                });
            });
            dialog.show();
        });
    }

    private static boolean isBlankReport(String report) {
        for (int offset = 0; offset < report.length();) {
            int codePoint = report.codePointAt(offset);
            if (!Character.isWhitespace(codePoint) && !Character.isSpaceChar(codePoint)) {
                return false;
            }
            offset += Character.charCount(codePoint);
        }
        return true;
    }

    private static native void nativeSubmitObjectiveReport(
            long stateHandle, String questId, String objectiveId, String report);
}
