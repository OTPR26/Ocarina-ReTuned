package org.triaevum.android;

import android.app.*;
import android.content.*;
import android.content.pm.*;
import android.os.Build;
import java.util.*;
import android.graphics.Color;
import android.widget.*;

/** Local report containing checkpoints and recognized errors, without raw exception messages. */
public final class StartupDiagnostics extends Application {
    static android.content.SharedPreferences prefs(Context c) { return c.getSharedPreferences("startup-diagnostics", 0); }
    static synchronized void stage(Context c, String stage) { prefs(c).edit().putString("stage", stage).commit(); }
    static void graphics(Context c, int api, int vendor, int driver) {
        String value = ((api >>> 22) & 127) + "." + ((api >>> 12) & 1023) + "." + (api & 4095)
            + ", vendor=0x" + Integer.toHexString(vendor) + ", driver=0x" + Integer.toHexString(driver);
        prefs(c).edit().putString("runtime_vulkan", value).commit();
    }
    static void candidate(Context c, int api, int vendor, int driver) {
        String value = ((api >>> 22) & 127) + "." + ((api >>> 12) & 1023) + "." + (api & 4095)
            + ", vendor=0x" + Integer.toHexString(vendor) + ", driver=0x" + Integer.toHexString(driver);
        String previous = prefs(c).getString("vulkan_candidates", "");
        if (previous.length() < 1024) prefs(c).edit().putString("vulkan_candidates",
            previous.isEmpty() ? value : previous + "\n" + value).commit();
    }
    static synchronized void nativeException(Context c, String message) {
        String detail = StartupReport.nativeException(message);
        nativeStage(c, 14);
        prefs(c).edit().putString("failure", prefs(c).getString("failure", "")
            + "\nNative error: " + detail
            + "\nVulkan candidates:\n" + prefs(c).getString("vulkan_candidates", "not captured")).commit();
    }
    static synchronized void nativeStage(Context c, int code) {
        String[] stages = {"native entry", "loading game module", "game runtime setup", "reading process manifest",
            "loading fonts and UI resources", "allocating guest memory", "guest memory allocated", "creating renderer context",
            "Vulkan instance/device initialization", "Vulkan swapchain/resources", "preparing shaders",
            "starting guest execution", "guest initialization complete", "first frame processing", "native runtime exception",
            "creating Vulkan instance", "creating Vulkan surface", "selecting Vulkan physical device",
            "creating Vulkan logical device", "creating Vulkan pipeline cache", "creating Vulkan command resources"};
        if (code < 0 || code >= stages.length) return;
        String snapshot = "memory unavailable";
        try {
            ActivityManager.MemoryInfo memory = new ActivityManager.MemoryInfo();
            c.getSystemService(ActivityManager.class).getMemoryInfo(memory);
            snapshot = "available MiB=" + memory.availMem / 1048576 + ", system lowMemory=" + memory.lowMemory
                + ", process PSS KiB=" + android.os.Debug.getPss()
                + ", native heap MiB=" + android.os.Debug.getNativeHeapAllocatedSize() / 1048576;
        } catch (RuntimeException ignored) { }
        android.content.SharedPreferences p = prefs(c);
        String[] old = p.getString("native_history", "").split("\n");
        StringBuilder history = new StringBuilder();
        for (int i = Math.max(0, old.length - 11); i < old.length; i++)
            if (!old[i].isEmpty()) history.append(old[i]).append('\n');
        history.append(stages[code]).append(": ").append(snapshot);
        android.content.SharedPreferences.Editor edit = p.edit().putString("stage", stages[code])
            .putString("native_stage", stages[code]).putString("native_history", history.toString());
        if (code == 14) edit.putBoolean("pending", true).putString("failure",
            "Native runtime returned an exception.\nLast native stage: " + p.getString("native_stage", "not captured")
                + "\nLoaded graphics driver: " + p.getString("active_driver", "not captured")
                + "\nRuntime Vulkan: " + p.getString("runtime_vulkan", "not captured")
                + "\nStartup checkpoints:\n" + history);
        edit.commit();
    }
    @Override public void onCreate() {
        super.onCreate();
        // ROM preparation has its own process and must not overwrite game startup evidence.
        if (!getPackageName().equals(Application.getProcessName())) return;
        android.content.SharedPreferences p = prefs(this);
        long previous = p.getLong("session", 0);
        String failure = "";
        if (Build.VERSION.SDK_INT >= 30 && previous > 0) {
            try {
                for (ApplicationExitInfo exit : getSystemService(ActivityManager.class).getHistoricalProcessExitReasons(null, 0, 12)) {
                    if (!getPackageName().equals(exit.getProcessName()) || exit.getTimestamp() < previous) continue;
                    int reason = exit.getReason();
                    if (reason == ApplicationExitInfo.REASON_CRASH || reason == ApplicationExitInfo.REASON_CRASH_NATIVE || reason == ApplicationExitInfo.REASON_ANR || reason == ApplicationExitInfo.REASON_INITIALIZATION_FAILURE || reason == ApplicationExitInfo.REASON_LOW_MEMORY) {
                        failure = "Android exit reason=" + reason + " (" + exitName(reason) + "), status=" + exit.getStatus()
                            + "\nLast stage: " + p.getString("stage", "unknown")
                            + "\nLast sampled exit PSS KiB=" + exit.getPss() + ", RSS KiB=" + exit.getRss()
                            + "; these samples are not peak memory."
                            + "\nLast native stage: " + p.getString("native_stage", "not captured")
                            + "\nLoaded graphics driver: " + p.getString("active_driver", "not captured")
                            + "\nRuntime Vulkan: " + p.getString("runtime_vulkan", "not captured")
                            + "\nVulkan candidates:\n" + p.getString("vulkan_candidates", "not captured")
                            + "\nStartup checkpoints:\n" + p.getString("native_history", "not captured");
                        if (reason == ApplicationExitInfo.REASON_CRASH_NATIVE && Build.VERSION.SDK_INT >= 31) {
                            try { failure += "\n" + NativeCrashReport.read(exit.getTraceInputStream()); }
                            catch (java.io.IOException | RuntimeException ignored) { failure += "\nNative trace unavailable."; }
                        }
                    }
                    break;
                }
            } catch (RuntimeException ignored) { }
        }
        // Keep the structural Java trace recorded by the uncaught handler as well as Android's exit reason.
        if (!failure.isEmpty() && p.getLong("java_session", -1) == previous)
            failure += "\n" + p.getString("java_failure", "");
        android.content.SharedPreferences.Editor edit = p.edit().putLong("session", System.currentTimeMillis())
            .putBoolean("startup_reached", false)
            .remove("active_driver").remove("native_stage").remove("native_history").remove("runtime_vulkan").remove("vulkan_candidates");
        if (!failure.isEmpty()) edit.putString("failure", failure).putBoolean("pending", true);
        String previousFailure = failure.isEmpty() ? p.getString("failure", "") : failure;
        boolean legacyGameplayFailure = previousFailure.contains("Last native stage: first frame processing")
            || previousFailure.contains("Java failure at first frame processing");
        if ((!failure.isEmpty() || p.getBoolean("pending", false)) &&
                !p.getBoolean("startup_reached", false) && !legacyGameplayFailure) {
            edit.putBoolean("recovery_attempted", true);
        }
        edit.commit();
        Thread.UncaughtExceptionHandler previousHandler = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((thread, error) -> {
            try { failure(this, error); }
            catch (Throwable ignored) { }
            if (previousHandler != null) previousHandler.uncaughtException(thread, error);
            else { android.os.Process.killProcess(android.os.Process.myPid()); System.exit(10); }
        });
    }
    private static String exitName(int reason) {
        switch (reason) {
            case ApplicationExitInfo.REASON_CRASH: return "Java crash";
            case ApplicationExitInfo.REASON_CRASH_NATIVE: return "native crash";
            case ApplicationExitInfo.REASON_ANR: return "not responding";
            case ApplicationExitInfo.REASON_INITIALIZATION_FAILURE: return "initialization failure";
            case ApplicationExitInfo.REASON_LOW_MEMORY: return "low memory";
            default: return "other";
        }
    }
    static void failure(Context c, Throwable error) {
        String detail = "Java failure at " + prefs(c).getString("stage", "unknown") + "\n" + StartupReport.exception(error);
        prefs(c).edit().putString("failure", detail).putString("java_failure", detail).putLong("java_session", prefs(c).getLong("session", 0)).putBoolean("pending", true).commit();
    }
    static boolean recover(Activity a) {
        android.content.SharedPreferences p = prefs(a);
        if (!p.getBoolean("pending", false)) return false;
        p.edit().putBoolean("notice", true).commit();
        if (!p.getBoolean("recovery_attempted", false)) {
            retry(a);
            return false;
        }
        a.startActivity(new Intent(a, StartupDiagnosticsActivity.class)); a.finish(); return true;
    }
    static void retry(Context context) {
        prefs(context).edit().putBoolean("pending", false)
            .putBoolean("notice", true).putBoolean("recovery_attempted", true).commit();
    }
    static boolean startupNotice(Context context) {
        android.content.SharedPreferences p = prefs(context);
        p.edit().putBoolean("recovery_attempted", false).putBoolean("startup_reached", true).commit();
        return p.getBoolean("notice", false);
    }
    static void dismissNotice(Context context) {
        prefs(context).edit().putBoolean("notice", false).commit();
    }
    static boolean addNotice(Activity activity, LinearLayout panel) {
        if (!prefs(activity).getBoolean("notice", false) && !prefs(activity).getBoolean("pending", false)) return false;
        TextView notice = new TextView(activity);
        notice.setText("The app closed unexpectedly.");
        notice.setTextColor(Color.rgb(178, 190, 208));
        InterfaceTypography.body(notice);
        panel.addView(notice);
        Button report = new Button(activity);
        report.setText("View error report");
        report.setAllCaps(false);
        report.setTextColor(Color.rgb(111, 168, 255));
        report.setBackgroundColor(Color.TRANSPARENT);
        InterfaceTypography.body(report);
        report.setOnClickListener(view -> showReport(activity));
        panel.addView(report, new LinearLayout.LayoutParams(-2, -2));
        return true;
    }
    static void showReport(Activity activity) {
        String report = report(activity);
        ScrollView scroll = new ScrollView(activity);
        TextView text = new TextView(activity);
        text.setText(report);
        text.setTypeface(android.graphics.Typeface.MONOSPACE);
        text.setTextSize(13);
        text.setTextIsSelectable(true);
        int padding = Math.round(16 * activity.getResources().getDisplayMetrics().density);
        text.setPadding(padding, padding, padding, padding);
        scroll.addView(text);
        new AlertDialog.Builder(activity).setTitle("Error report").setView(scroll)
            .setPositiveButton("Copy report", (dialog, which) -> {
                activity.getSystemService(ClipboardManager.class).setPrimaryClip(ClipData.newPlainText("Startup report", report));
                Toast.makeText(activity, "Report copied", Toast.LENGTH_SHORT).show();
            }).setNegativeButton("Close", null).show();
    }
    static String report(Context c) {
        String version = "unknown";
        try { version = c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionName; } catch (PackageManager.NameNotFoundException ignored) { }
        StringBuilder out = new StringBuilder("Ocarina ReTuned startup report\nApp: ").append(version)
            .append("\nDevice: ").append(Build.MANUFACTURER).append(' ').append(Build.MODEL)
            .append("\nAndroid API: ").append(Build.VERSION.SDK_INT)
            .append("\nABI: ").append(Arrays.toString(Build.SUPPORTED_ABIS));
        ActivityManager.MemoryInfo memory = new ActivityManager.MemoryInfo(); c.getSystemService(ActivityManager.class).getMemoryInfo(memory);
        out.append("\nRAM MiB: ").append(memory.totalMem / 1048576).append("; available MiB: ").append(memory.availMem / 1048576);
        for (FeatureInfo feature : c.getPackageManager().getSystemAvailableFeatures()) {
            if ("android.hardware.vulkan.version".equals(feature.name) || "android.hardware.vulkan.level".equals(feature.name)) out.append('\n').append(feature.name).append(": ").append(feature.version);
        }
        out.append("\nVulkan values are system-advertised capabilities, not a driver test.")
            .append("\nSelected graphics driver: ").append(GraphicsDriver.name(c))
            .append("\nLoaded graphics driver: ").append(prefs(c).getString("active_driver", "not captured"))
            .append("\nROM prepared: ").append(RomSetupActivity.ready(c))
            .append("\nCurrent stage: ").append(prefs(c).getString("stage", "unknown"))
            .append("\nCurrent native stage: ").append(prefs(c).getString("native_stage", "not captured"))
            .append("\nRuntime Vulkan: ").append(prefs(c).getString("runtime_vulkan", "not captured"))
            .append("\nVulkan candidates:\n").append(prefs(c).getString("vulkan_candidates", "not captured"))
            .append("\nPrevious failure: ").append(prefs(c).getString("failure", "No failure captured. Android 10 cannot report prior native exit reasons."));
        appendPreparation(out, c);
        return out.toString();
    }

    private static void appendPreparation(StringBuilder out, Context context) {
        try {
            java.io.File file = new java.io.File(context.getFilesDir(), "native-data/setup-activity.json");
            if (file.length() > 65536) return;
            org.json.JSONObject activity = new org.json.JSONObject(new String(
                java.nio.file.Files.readAllBytes(file.toPath()), java.nio.charset.StandardCharsets.UTF_8));
            String stage = activity.optString("stage");
            if (!stage.matches("[a-z]{1,24}")) return;
            out.append("\nPreparation stage: ").append(stage)
                .append("; completed: ").append(activity.optLong("completed", -1))
                .append('/').append(activity.optLong("total", -1))
                .append("; workers: ").append(activity.optInt("workers", 0))
                .append("; available MiB: ").append(activity.optLong("available_bytes", 0) / 1048576)
                .append("; snapshot age seconds: ").append(Math.max(0,
                    System.currentTimeMillis() / 1000 - activity.optLong("updated_at", 0)))
                .append("; no CPU activity warning: ").append(activity.optBoolean("no_cpu_activity_warning"));
            org.json.JSONArray processes = activity.optJSONArray("processes");
            if (processes != null) for (int i = 0; i < Math.min(4, processes.length()); i++) {
                org.json.JSONObject worker = processes.getJSONObject(i);
                out.append("\nCompiler ").append(i + 1).append(": CPU ticks ")
                    .append(worker.optLong("cpu_ticks", -1)).append("; resident MiB ")
                    .append(worker.optLong("resident_bytes", 0) / 1048576);
            }
            if ("error".equals(stage)) appendPreparationLogSummary(out, context);
        } catch (Exception ignored) { }
    }

    private static void appendPreparationLogSummary(StringBuilder out, Context context) {
        try {
            java.io.File log = new java.io.File(context.getFilesDir(), "native-data/setup.log");
            if (!log.isFile() || log.length() == 0) return;
            long length = log.length();
            long start = Math.max(0, length - 4096);
            byte[] buffer = new byte[(int)(length - start)];
            try (java.io.RandomAccessFile raf = new java.io.RandomAccessFile(log, "r")) {
                raf.seek(start);
                raf.readFully(buffer);
            }
            String[] lines = new String(buffer, java.nio.charset.StandardCharsets.UTF_8).split("\n");
            StringBuilder summary = new StringBuilder();
            int kept = 0;
            for (int i = lines.length - 1; i >= 0 && kept < 8; i--) {
                String line = lines[i].trim();
                if (line.isEmpty()) continue;
                String lower = line.toLowerCase(Locale.ROOT);
                if (lower.contains("error") || lower.contains("failed") || lower.contains("undefined")
                        || lower.contains("cannot") || lower.contains("killed") || lower.contains("memory")) {
                    // Redact filesystem paths before adding to diagnostic report.
                    String sanitized = line.replaceAll("/[A-Za-z0-9._/@+-]+", "<path>");
                    if (sanitized.length() > 180) sanitized = sanitized.substring(0, 180) + "…";
                    summary.insert(0, "\n  " + sanitized);
                    kept++;
                }
            }
            if (kept > 0) out.append("\nPreparation log highlights:").append(summary);
        } catch (Exception ignored) { }
    }
}
