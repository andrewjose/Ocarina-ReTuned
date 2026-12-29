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
        LogExport.launched(this);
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
        } catch (Exception ignored) { }
    }

    /** Copies this app's logs to Download/ReTuned so testers can share them without adb. */
    static final class LogExport {
        static final int HEAD = 256 * 1024, TAIL = 1024 * 1024, KEEP = 12;
        static final int KEY_FIRST = 150, KEY_LAST = 250, KEY_WIDTH = 2048, SEAM = 4096;
        static final int LOGCAT_LINES = 4000, LOGCAT_BYTES = 1024 * 1024, LOGCAT_MILLIS = 5000;
        private static final String PREFIX = "ReTuned-log-", FOLDER = "Download/ReTuned/", STAMP = "log_export_stamp";
        // One-off results and failures; per-draw and per-pipeline trace lines are left to the full log.
        private static final String[] KEYS = {"RETUNED_", "TRIAEVUM_VULKAN_DEVICE", "TRIAEVUM_NRI_GPL_CAPABILITY",
            "TRIAEVUM_NRI_GPL_ABI", "TRIAEVUM_NRI_PIPELINE_LIBRARIES", "TRIAEVUM_NRI_PIPELINE_CREATE_FAILED",
            "TRIAEVUM_PIPELINE_PREPARE_THREADS", "TRIAEVUM_SHADER_PREPARATION", "TRIAEVUM_NATIVE_PROGRAM_PREPARATION",
            "TRIAEVUM_INITIAL_PREPARATION", "TRIAEVUM_HYBRID_PREPARATION", "TRIAEVUM_PASS_ARTIFACT_MISS",
            "TRIAEVUM_PREPARATION_TASK_FAILED"};
        private static android.net.Uri background;

        interface Body { void write(java.io.OutputStream output) throws java.io.IOException; }

        /** The first and last matching lines of one log, so a long session cannot push startup results out. */
        static final class KeyLines {
            private final ArrayList<String> first = new ArrayList<>();
            private final ArrayDeque<String> last = new ArrayDeque<>();
            long total;
            static boolean matches(String line) {
                for (String key : KEYS) if (line.startsWith(key)) return true;
                return false;
            }
            void line(byte[] bytes, int length) {
                // Every key starts with one of these letters; skip decoding the other lines.
                if (length == 0 || (bytes[0] != 'R' && bytes[0] != 'T')) return;
                if (bytes[length - 1] == '\r') length--;
                String text = new String(bytes, 0, length, java.nio.charset.StandardCharsets.UTF_8);
                if (!matches(text)) return;
                total++;
                if (first.size() < KEY_FIRST) { first.add(text); return; }
                last.addLast(text);
                if (last.size() > KEY_LAST) last.removeFirst();
            }
            void writeTo(java.io.OutputStream output) throws java.io.IOException {
                if (total == 0) { text(output, "none\n"); return; }
                for (String line : first) text(output, line + "\n");
                long omitted = total - first.size() - last.size();
                if (omitted > 0) text(output, "[... " + omitted + " matching lines omitted; see the full log ...]\n");
                for (String line : last) text(output, line + "\n");
            }
        }

        /** The start and end of one log, read in a single pass and kept as bytes. */
        static final class Excerpt {
            private final java.io.ByteArrayOutputStream head = new java.io.ByteArrayOutputStream();
            private final int headLimit, tailLimit;
            private byte[] ring;
            private long tailTotal;
            long total;
            String error;
            Excerpt(int headLimit, int tailLimit) { this.headLimit = headLimit; this.tailLimit = tailLimit; }

            /** Reads at most {@code limit} bytes, so a log that is still growing cannot hold the export open. */
            static Excerpt scan(java.io.InputStream input, long limit, int headLimit, int tailLimit, KeyLines keys) {
                Excerpt result = new Excerpt(headLimit, tailLimit);
                byte[] block = new byte[16384], line = new byte[KEY_WIDTH];
                int lineLength = 0;
                try {
                    while (result.total < limit) {
                        int count = input.read(block, 0, (int) Math.min(block.length, limit - result.total));
                        if (count <= 0) break;
                        result.add(block, count);
                        if (keys == null) continue;
                        for (int i = 0; i < count; i++) {
                            if (block[i] == '\n') { keys.line(line, lineLength); lineLength = 0; }
                            else if (lineLength < KEY_WIDTH) line[lineLength++] = block[i];
                        }
                    }
                } catch (java.io.IOException failure) { result.error = failure.toString(); }
                if (keys != null) keys.line(line, lineLength);
                return result;
            }
            private void add(byte[] block, int count) {
                total += count;
                int kept = Math.min(count, headLimit - head.size());
                head.write(block, 0, kept);
                if (kept == count) return;
                if (ring == null) ring = new byte[tailLimit];
                for (int i = kept; i < count;) {
                    int at = (int) (tailTotal % tailLimit), run = Math.min(count - i, tailLimit - at);
                    System.arraycopy(block, i, ring, at, run);
                    tailTotal += run; i += run;
                }
            }
            boolean cut() { return tailTotal > tailLimit; }
            void writeTo(java.io.OutputStream output) throws java.io.IOException {
                byte[] start = head.toByteArray();
                if (!cut()) {
                    output.write(start);
                    if (ring != null) output.write(ring, 0, (int) tailTotal);
                } else {
                    // Cut on line ends where one is near, so both pieces start and stop on whole lines.
                    int headEnd = start.length;
                    for (int i = start.length; i > Math.max(0, start.length - SEAM); i--)
                        if (start[i - 1] == '\n') { headEnd = i; break; }
                    int origin = (int) (tailTotal % tailLimit), skip = 0;
                    for (int i = 0; i < Math.min(SEAM, tailLimit); i++)
                        if (ring[(origin + i) % tailLimit] == '\n') { skip = i + 1; break; }
                    long omitted = start.length - headEnd + (tailTotal - tailLimit) + skip;
                    output.write(start, 0, headEnd);
                    text(output, (headEnd > 0 && start[headEnd - 1] != '\n' ? "\n" : "") + "[... " + omitted
                        + " bytes omitted here; the complete file stays in the app's logs folder ...]\n");
                    int from = (origin + skip) % tailLimit, length = tailLimit - skip;
                    int run = Math.min(length, tailLimit - from);
                    output.write(ring, from, run);
                    output.write(ring, 0, length - run);
                }
                if (error != null) text(output, "\n[reading stopped: " + error + "]\n");
            }
        }

        static void text(java.io.OutputStream output, String value) throws java.io.IOException {
            output.write(value.getBytes(java.nio.charset.StandardCharsets.UTF_8));
        }
        /** Copies until the source ends, fails or was closed by a timeout; only write failures propagate. */
        static long pump(java.io.InputStream input, java.io.OutputStream output, long limit) throws java.io.IOException {
            byte[] block = new byte[16384];
            long total = 0;
            while (total < limit) {
                int count;
                try { count = input.read(block, 0, (int) Math.min(block.length, limit - total)); }
                catch (java.io.IOException closed) { break; }
                if (count <= 0) break;
                output.write(block, 0, count);
                total += count;
            }
            return total;
        }
        /** Identifies the set-aside logs, so a launch that has nothing new does not use up a slot. */
        static String stamp(java.io.File logs, String failure) {
            StringBuilder value = new StringBuilder();
            for (String name : new String[] {"native-stderr", "native-stdout"}) {
                java.io.File file = new java.io.File(logs, name + "-previous.log");
                value.append(file.lastModified()).append(':').append(file.length()).append(',');
            }
            return value.append(failure == null ? 0 : failure.hashCode()).toString();
        }

        static void launched(Application app) {
            try {
                // The native host truncates these files when the game starts, so set the last session aside first.
                java.io.File logs = new java.io.File(app.getExternalFilesDir(null), "logs");
                for (String name : new String[] {"native-stderr", "native-stdout"}) {
                    java.io.File file = new java.io.File(logs, name + ".log");
                    if (file.isFile()) file.renameTo(new java.io.File(logs, name + "-previous.log"));
                }
                android.content.SharedPreferences p = prefs(app);
                String session = "\nPrevious session driver: " + p.getString("active_driver", "not captured")
                    + "\nPrevious session Vulkan: " + p.getString("runtime_vulkan", "not captured");
                // Wait for onCreate to record how the previous session ended, so the report includes it.
                start(app, "app launch (native logs are from the previous session)" + session, "-previous.log", 500, false);
                app.registerActivityLifecycleCallbacks(new ActivityLifecycleCallbacks() {
                    private int visible;
                    @Override public void onActivityStarted(Activity activity) { visible++; }
                    @Override public void onActivityStopped(Activity activity) {
                        // A finishing game ends its process; the next launch exports that session.
                        if (--visible > 0 || activity.isFinishing() || activity.isChangingConfigurations()) return;
                        // Let the render thread write its counters before reading them.
                        start(app, "app sent to background", ".log", 1500, true);
                    }
                    @Override public void onActivityCreated(Activity activity, android.os.Bundle state) { }
                    @Override public void onActivityResumed(Activity activity) { }
                    @Override public void onActivityPaused(Activity activity) { }
                    @Override public void onActivitySaveInstanceState(Activity activity, android.os.Bundle state) { }
                    @Override public void onActivityDestroyed(Activity activity) { }
                });
            } catch (Throwable error) { android.util.Log.w("ReTunedLog", "Log export unavailable", error); }
        }
        private static void start(Context c, String reason, String suffix, long delay, boolean background) {
            try {
                new Thread(() -> {
                    try { Thread.sleep(delay); export(c, reason, suffix, background); }
                    catch (Throwable error) { android.util.Log.w("ReTunedLog", "Log export failed", error); }
                }, "retuned-log").start();
            } catch (Throwable error) { android.util.Log.w("ReTunedLog", "Log export failed", error); }
        }
        private static synchronized void export(Context c, String reason, String suffix, boolean replace) throws Exception {
            java.io.File logs = new java.io.File(c.getExternalFilesDir(null), "logs");
            // Background exports always carry new lines; a launch often has the same previous session again.
            String stamp = replace ? null : stamp(logs, prefs(c).getString("failure", ""));
            if (stamp != null && stamp.equals(prefs(c).getString(STAMP, null))) return;
            String[] names = {"native-stderr" + suffix, "native-stdout" + suffix};
            String[] written = new String[names.length];
            KeyLines[] keys = new KeyLines[names.length];
            Excerpt[] parts = new Excerpt[names.length];
            for (int i = 0; i < names.length; i++) {
                java.io.File file = new java.io.File(logs, names[i]);
                if (!file.isFile()) continue;
                long length = file.length();
                written[i] = "Last written: " + new Date(file.lastModified()) + "; " + length + " bytes\n";
                keys[i] = new KeyLines();
                try (java.io.FileInputStream input = new java.io.FileInputStream(file)) {
                    parts[i] = Excerpt.scan(input, length, HEAD, TAIL, keys[i]);
                } catch (java.io.IOException error) { written[i] += "unavailable: " + error + '\n'; }
            }
            String header = "Ocarina ReTuned log\nCreated at: " + reason
                + "\nAndroid: " + Build.VERSION.RELEASE + "; build: " + Build.DISPLAY
                + "\nMay contain file paths. Nothing is uploaded automatically.\n\n" + report(c) + "\n";
            Body body = output -> {
                text(output, header);
                text(output, "\n===== KEY LINES (first " + KEY_FIRST + " and last " + KEY_LAST + " per log) =====\n");
                for (int i = 0; i < names.length; i++) {
                    text(output, "--- " + names[i] + " ---\n");
                    if (keys[i] == null) text(output, "not captured\n"); else keys[i].writeTo(output);
                }
                for (int i = 0; i < names.length; i++) {
                    text(output, "\n===== " + names[i] + " =====\n" + (written[i] == null ? "not captured\n" : written[i]));
                    if (parts[i] != null) parts[i].writeTo(output);
                }
                text(output, "\n===== logcat =====\n");
                logcat(output);
            };
            String name = PREFIX + new java.text.SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US).format(new Date()) + ".txt";
            try {
                android.net.Uri saved = publish(c, name, body);
                // Later background exports contain the earlier ones; keep one per session.
                if (replace) {
                    android.net.Uri old = background;
                    background = saved;
                    if (old != null) c.getContentResolver().delete(old, null, null);
                }
                prune(c);
            } catch (Exception error) {
                android.util.Log.w("ReTunedLog", "Downloads unavailable; using app storage", error);
                logs.mkdirs();
                try (java.io.OutputStream output = new java.io.BufferedOutputStream(
                        new java.io.FileOutputStream(new java.io.File(logs, name)))) { body.write(output); }
                String[] kept = logs.list((directory, file) -> file.startsWith(PREFIX));
                if (kept != null) {
                    Arrays.sort(kept);
                    for (int i = 0; i < kept.length - KEEP; i++) new java.io.File(logs, kept[i]).delete();
                }
            }
            if (stamp != null) prefs(c).edit().putString(STAMP, stamp).apply();
        }
        // Without READ_LOGS, Android returns only lines written by this app's own user ID.
        private static void logcat(java.io.OutputStream output) throws java.io.IOException {
            java.lang.Process started;
            try {
                started = new ProcessBuilder("logcat", "-d", "-v", "threadtime", "-t", String.valueOf(LOGCAT_LINES))
                    .redirectErrorStream(true).start();
            } catch (java.io.IOException | RuntimeException error) { text(output, "unavailable: " + error + "\n"); return; }
            java.lang.Process process = started;
            boolean[] stopped = {false};
            // A stuck logcat must not keep the pending Downloads entry open.
            Thread timeout = new Thread(() -> {
                try { Thread.sleep(LOGCAT_MILLIS); stopped[0] = true; process.destroy(); }
                catch (InterruptedException finished) { }
            }, "retuned-logcat-timeout");
            timeout.setDaemon(true);
            timeout.start();
            try { pump(process.getInputStream(), output, LOGCAT_BYTES); }
            finally { timeout.interrupt(); process.destroy(); }
            if (stopped[0]) text(output, "\n[logcat stopped after " + LOGCAT_MILLIS / 1000 + " s]\n");
        }
        private static android.net.Uri publish(Context c, String name, Body body) throws java.io.IOException {
            ContentResolver resolver = c.getContentResolver();
            ContentValues values = new ContentValues();
            values.put(android.provider.MediaStore.Downloads.DISPLAY_NAME, name);
            values.put(android.provider.MediaStore.Downloads.MIME_TYPE, "text/plain");
            values.put(android.provider.MediaStore.Downloads.RELATIVE_PATH, FOLDER);
            values.put(android.provider.MediaStore.Downloads.IS_PENDING, 1);
            android.net.Uri uri = resolver.insert(android.provider.MediaStore.Downloads.EXTERNAL_CONTENT_URI, values);
            if (uri == null) throw new java.io.IOException("Downloads rejected the log");
            try {
                java.io.OutputStream raw = resolver.openOutputStream(uri);
                if (raw == null) throw new java.io.IOException("Downloads did not open the log");
                try (java.io.OutputStream output = new java.io.BufferedOutputStream(raw, 65536)) { body.write(output); }
                values.clear();
                values.put(android.provider.MediaStore.Downloads.IS_PENDING, 0);
                resolver.update(uri, values, null, null);
                return uri;
            } catch (java.io.IOException | RuntimeException error) {
                try { resolver.delete(uri, null, null); } catch (RuntimeException ignored) { }
                throw error;
            }
        }
        private static void prune(Context c) {
            android.net.Uri files = android.provider.MediaStore.Downloads.EXTERNAL_CONTENT_URI;
            try (android.database.Cursor rows = c.getContentResolver().query(files, new String[] {android.provider.MediaStore.Downloads._ID},
                    "owner_package_name=? AND relative_path=? AND _display_name LIKE ?",
                    new String[] {c.getPackageName(), FOLDER, PREFIX + "%"}, "_display_name DESC")) {
                if (rows == null || !rows.moveToPosition(KEEP - 1)) return;
                while (rows.moveToNext()) c.getContentResolver().delete(ContentUris.withAppendedId(files, rows.getLong(0)), null, null);
            } catch (RuntimeException error) { android.util.Log.w("ReTunedLog", "Could not remove older logs", error); }
        }
    }
}
