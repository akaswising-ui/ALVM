package com.alvmstudio;

import android.app.Activity;
import android.app.IntentService;
import android.content.Intent;
import android.os.Bundle;

public final class TermuxBuildResultService extends IntentService {
    public static final String PREFS = "alvm_termux_build_result";
    public static final String ACTION_BUILD_FINISHED = "com.alvmstudio.action.TERMUX_BUILD_FINISHED";
    public static final String EXTRA_APK_NAME = "alvm_apk_name";

    private static final String EXTRA_RESULT_BUNDLE = "result";
    private static final String EXTRA_STDOUT = "stdout";
    private static final String EXTRA_STDERR = "stderr";
    private static final String EXTRA_EXIT_CODE = "exitCode";
    private static final String EXTRA_TERMUX_ERROR = "err";
    private static final String EXTRA_TERMUX_ERROR_MESSAGE = "errmsg";

    public TermuxBuildResultService() {
        super("ALVM-TermuxBuildResult");
    }

    @Override
    protected void onHandleIntent(Intent intent) {
        if (intent == null) return;

        Bundle result = intent.getBundleExtra(EXTRA_RESULT_BUNDLE);
        String stdout = result == null ? "" : result.getString(EXTRA_STDOUT, "");
        String stderr = result == null ? "" : result.getString(EXTRA_STDERR, "");
        String termuxMessage = result == null
                ? "Termux returned no result bundle."
                : result.getString(EXTRA_TERMUX_ERROR_MESSAGE, "");
        int exitCode = result == null ? -1 : result.getInt(EXTRA_EXIT_CODE, -1);
        int termuxError = result == null ? Activity.RESULT_CANCELED
                : result.getInt(EXTRA_TERMUX_ERROR, Activity.RESULT_OK);

        getSharedPreferences(PREFS, MODE_PRIVATE).edit()
                .putBoolean("result_pending", true)
                .putInt("exit_code", exitCode)
                .putInt("termux_error", termuxError)
                .putString("stdout", limit(stdout, 48000))
                .putString("stderr", limit(stderr, 24000))
                .putString("error_message", limit(termuxMessage, 8000))
                .putString("apk_name", intent.getStringExtra(EXTRA_APK_NAME) == null
                        ? "" : intent.getStringExtra(EXTRA_APK_NAME))
                .apply();

        Intent completed = new Intent(ACTION_BUILD_FINISHED);
        completed.setPackage(getPackageName());
        sendBroadcast(completed);
    }

    private String limit(String value, int maxLength) {
        if (value == null) return "";
        if (value.length() <= maxLength) return value;
        return value.substring(value.length() - maxLength);
    }
}
