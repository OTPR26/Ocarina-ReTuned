package org.triaevum.android;

import android.app.Activity;
import android.content.*;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.*;
import android.view.*;
import android.widget.*;
import org.json.JSONArray;
import org.json.JSONObject;
import java.io.*;
import java.nio.charset.StandardCharsets;

/** ROM preparation for first launch and the General settings action. */
public class RomSetupActivity extends Activity {
    private static final int PICK_ROM = 206;
    private TextView message;
    private Button choose, update, start, cancel;
    private ProgressBar spinner;
    private TextView progressDetails;
    private JSONObject latestProgress;
    private long requestedAt;
    private final Handler progressClock = new Handler(Looper.getMainLooper());
    private final Runnable updateClock = new Runnable() {
        @Override public void run() {
            if (busy) restoreProgress();
            updateProgressDetails();
            progressClock.removeCallbacks(this);
            if (busy) progressClock.postDelayed(this, 1000);
        }
    };
    private boolean busy, cancelling, registered, starting, ignorePreviousStatus, driverChecked;
    private static final int STARTUP_BACKGROUND = Color.rgb(8, 7, 13);
    private TextView driverStatus;
    private ScrollView preparationPanel;
    private LinearLayout startupMenu, preparationOptions;
    private boolean requiredUpdate, automaticUpdate, pendingAutomaticUpdate, handingOff;
    private final BroadcastReceiver statusReceiver = new BroadcastReceiver() {
        @Override public void onReceive(Context context, Intent intent) {
            try { latestProgress = new JSONObject(intent.getStringExtra("progress")); }
            catch (Exception ignored) { latestProgress = null; }
            showStatus(intent.getStringExtra("stage"), intent.getStringExtra("message"));
        }
    };

    static boolean ready(Context context) {
        File root = context.getExternalFilesDir(null);
        if (root == null) return false;
        try {
            JSONObject profile = new JSONObject(new String(java.nio.file.Files.readAllBytes(new File(root, "native-launch.json").toPath()), StandardCharsets.UTF_8));
            JSONArray args = profile.getJSONArray("arguments");
            File manifest = null, module = null;
            for (int index = 0; index + 1 < args.length(); ++index) {
                if ("--a32-process-manifest".equals(args.getString(index))) manifest = new File(args.getString(index + 1));
                if ("--title-plugin".equals(args.getString(index))) module = new File(args.getString(index + 1));
            }
            if (module == null) module = new File(context.getFilesDir(), "native/triaevum_title_aot.so");
            return manifest != null && manifest.isFile() && module.isFile();
        } catch (Exception error) { return false; }
    }

    private boolean hasLocalInputs() {
        File[] entries = new File(getFilesDir(), "native-data/verified-inputs").listFiles();
        if (entries != null) for (File entry : entries)
            if (entry.getName().matches("[0-9a-f]{64}") && new File(entry, "receipt.json").isFile()) return true;
        return false;
    }

    private boolean preparationRunning() {
        android.app.ActivityManager manager = getSystemService(android.app.ActivityManager.class);
        for (android.app.ActivityManager.RunningServiceInfo service : manager.getRunningServices(Integer.MAX_VALUE))
            if (RomPreparationService.class.getName().equals(service.service.getClassName())) return true;
        return false;
    }

    private String lowMemoryAdvisory() {
        try {
            android.app.ActivityManager manager = getSystemService(android.app.ActivityManager.class);
            if (manager == null) return null;
            android.app.ActivityManager.MemoryInfo info = new android.app.ActivityManager.MemoryInfo();
            manager.getMemoryInfo(info);
            long mib = 1024L * 1024L;
            if (info.totalMem > 0 && info.totalMem < 4608L * mib) {
                double gib = info.totalMem / (1024.0 * 1024.0 * 1024.0);
                return String.format(java.util.Locale.US,
                    "Low memory advisory: this device reports %.1f GB of RAM. On-device setup may be stopped by Android during translation on 4 GB devices. Close other apps before continuing.",
                    gib);
            }
            if (info.availMem > 0 && info.availMem < 1228L * mib) {
                double gib = info.availMem / (1024.0 * 1024.0 * 1024.0);
                return String.format(java.util.Locale.US,
                    "Low memory advisory: only %.1f GB of RAM is currently available. Close background apps before starting setup so Android does not stop preparation.",
                    gib);
            }
        } catch (Exception ignored) { }
        return null;
    }

    private int dp(float value) { return Math.round(value * getResources().getDisplayMetrics().density); }
    private TextView text(String value, int size, boolean heading) {
        TextView view = new TextView(this); view.setText(value); view.setTextColor(Color.rgb(239, 243, 250));
        if (heading) InterfaceTypography.title(view);
        else if (size >= 20) InterfaceTypography.heading(view);
        else InterfaceTypography.body(view);
        return view;
    }
    private Button button(String label) {
        Button view = new Button(this); view.setText(label); InterfaceTypography.button(view, false); view.setAllCaps(false);
        view.setTextColor(Color.WHITE); view.setMinHeight(dp(44)); view.setMinimumHeight(dp(44)); view.setPadding(dp(16), dp(8), dp(16), dp(8));
        android.content.res.ColorStateList colors = new android.content.res.ColorStateList(
            new int[][] {{android.R.attr.state_pressed}, {android.R.attr.state_focused}, {}},
            new int[] {Color.rgb(35, 83, 137), Color.rgb(35, 83, 137), Color.rgb(17, 38, 66)});
        GradientDrawable shape = new GradientDrawable(); shape.setCornerRadius(dp(12)); shape.setColor(colors);
        view.setBackground(shape); view.setFocusable(true); return view;
    }
    private void add(LinearLayout parent, View view, int top) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, -2); params.topMargin = dp(top); parent.addView(view, params);
    }

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        if (getIntent().getBooleanExtra("graphics-driver-return", false) &&
                StartupDiagnostics.prefs(this).getBoolean("pending", false)) StartupDiagnostics.retry(this);
        if (StartupDiagnostics.recover(this)) return;
        if (!getIntent().getBooleanExtra("reprepare-rom", false) && GameSession.resume(this)) return;
        getWindow().setBackgroundDrawable(new android.graphics.drawable.ColorDrawable(STARTUP_BACKGROUND));
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN |
            View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
        try {
            GraphicsDriver.check(this, GraphicsDriver.read(this), result -> {
                if (isDestroyed() || isFinishing()) return;
                String error = result.getString("error");
                driverChecked = error == null;
                showSetup(state, error);
                if (driverChecked && !handingOff) resumeSetup();
            });
        } catch (Exception error) {
            showSetup(state, "The selected graphics driver is unavailable. Select System driver to recover.");
        }
    }

    private void showSetup(Bundle state, String driverError) {
        StartupDiagnostics.stage(this, "launcher / checking prepared ROM");
        boolean updating = ready(this);
        boolean requested = getIntent().getBooleanExtra("reprepare-rom", false);
        boolean running = preparationRunning();
        if (!requested && !running && GameSession.resume(this)) return;
        String checkError = null;
        if (updating || hasLocalInputs()) {
            try { requiredUpdate = !updating || !PreparationUpdate.current(this); }
            catch (Exception error) { requiredUpdate = true; checkError = "The preparation manifest is incomplete. Install the complete app package and try again."; }
        }
        if (driverChecked && updating && !requested && !running && !requiredUpdate) { launchGame(); return; }
        automaticUpdate = requiredUpdate && !requested;
        pendingAutomaticUpdate = driverChecked && automaticUpdate && !running && state == null && checkError == null && hasLocalInputs();
        ignorePreviousStatus = !running && (requested || requiredUpdate);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(STARTUP_BACKGROUND);
        ImageView art = new ImageView(this);
        art.setScaleType(ImageView.ScaleType.FIT_CENTER);
        try (InputStream input = getAssets().open("retuned/ocarina-illustration.png")) {
            art.setImageDrawable(android.graphics.drawable.Drawable.createFromStream(input, null));
        } catch (IOException ignored) { }
        root.addView(art, new FrameLayout.LayoutParams(1, 1));

        LinearLayout title = new LinearLayout(this);
        title.setOrientation(LinearLayout.VERTICAL);
        title.setGravity(Gravity.END);
        TextView name = text("Ocarina ReTuned", 34, true);
        name.setGravity(Gravity.RIGHT);
        title.addView(name, new LinearLayout.LayoutParams(-1, -2));
        TextView subtitle = text("Ocarina of Time 3D", 18, false);
        subtitle.setTextColor(Color.rgb(125, 171, 242));
        subtitle.setGravity(Gravity.RIGHT);
        title.addView(subtitle, new LinearLayout.LayoutParams(-1, -2));
        FrameLayout.LayoutParams titlePosition = new FrameLayout.LayoutParams(-2, -2, Gravity.TOP | Gravity.RIGHT);
        titlePosition.setMargins(dp(24), dp(20), dp(24), 0);
        root.addView(title, titlePosition);

        startupMenu = new LinearLayout(this);
        startupMenu.setOrientation(LinearLayout.VERTICAL);
        root.addView(startupMenu, new FrameLayout.LayoutParams(1, -2, Gravity.RIGHT | Gravity.BOTTOM));
        Button setup = startupButton("Setup");
        setup.setOnClickListener(view -> showPreparationPanel());
        startupMenu.addView(setup);
        Button settings = startupButton("Settings");
        settings.setOnClickListener(view -> new android.app.AlertDialog.Builder(this)
            .setTitle("Settings").setItems(new String[]{"Manage save files", "Choose custom driver", "Use system driver", "Error report"},
                (dialog, index) -> {
                    if(index == 0) SaveFiles.open(this);
                    else if(index == 1) GraphicsDriver.choose(this);
                    else if(index == 2) { GraphicsDriver.useSystem(this); recreate(); }
                    else StartupDiagnostics.showReport(this);
                }).show());
        startupMenu.addView(settings);
        Button about = startupButton("About");
        about.setOnClickListener(view -> {
            String ver = "";
            try { ver = " v" + getPackageManager().getPackageInfo(getPackageName(), 0).versionName; }
            catch (android.content.pm.PackageManager.NameNotFoundException ignored) { }
            new android.app.AlertDialog.Builder(this)
                .setTitle("Ocarina ReTuned" + ver)
                .setMessage("Ocarina of Time 3D with the ReFramed single-screen HUD.")
                .setNeutralButton("Error report", (dialog, which) -> StartupDiagnostics.showReport(this))
                .setPositiveButton("Done", null).show();
        });
        startupMenu.addView(about);
        TextView version = text("OCARINA RETUNED", 15, false);
        try {
            version.setText("OCARINA RETUNED  -  v" + getPackageManager().getPackageInfo(getPackageName(), 0).versionName);
        } catch (android.content.pm.PackageManager.NameNotFoundException ignored) { }
        version.setTextSize(10);
        version.setTextColor(Color.rgb(153, 161, 176));
        FrameLayout.LayoutParams footer = new FrameLayout.LayoutParams(-2, -2, Gravity.LEFT | Gravity.BOTTOM);
        footer.setMargins(dp(24), 0, 0, dp(14));
        root.addView(version, footer);

        preparationPanel = new ScrollView(this);
        preparationPanel.setFillViewport(true);
        root.addView(preparationPanel, new FrameLayout.LayoutParams(1, 1, Gravity.RIGHT | Gravity.BOTTOM));
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        preparationPanel.addView(panel);
        boolean recoveryNotice = StartupDiagnostics.addNotice(this, panel);
        add(panel, text(updating || requiredUpdate ? "Update game preparation" : "Setup", 22, false), 0);
        message = text("Choose your clean, decrypted Ocarina of Time 3D USA or European ROM (.3ds or .cci). Preparation runs entirely on this device. First-time setup can take some time.", 18, false); add(panel, message, 12);
        if (updating || requiredUpdate) message.setText(hasLocalInputs()
            ? "Apply the latest game fixes using the game inputs already on this device. Your saves, textures, and settings are preserved."
            : "This upgrade needs your ROM once to update the prepared game. Your saves, textures, and settings are preserved.");
        if (checkError != null) message.setText(checkError);
        if (driverError != null) message.setText(driverError);
        driverStatus = message;
        String memoryAdvisory = lowMemoryAdvisory();
        if (memoryAdvisory != null) {
            TextView warning = text(memoryAdvisory, 15, false);
            warning.setTextColor(Color.rgb(255, 214, 130));
            GradientDrawable badge = new GradientDrawable();
            badge.setCornerRadius(dp(10));
            badge.setColor(Color.argb(55, 230, 158, 46));
            badge.setStroke(dp(1), Color.argb(150, 255, 198, 92));
            warning.setBackground(badge);
            warning.setPadding(dp(14), dp(10), dp(14), dp(10));
            add(panel, warning, 12);
        }
        spinner = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal); spinner.setProgressTintList(android.content.res.ColorStateList.valueOf(Color.rgb(111, 168, 255))); spinner.setProgressBackgroundTintList(android.content.res.ColorStateList.valueOf(Color.rgb(28, 44, 66))); spinner.setMax(PreparationProgress.MAX); spinner.setIndeterminate(false); spinner.setMinimumHeight(dp(12)); spinner.setVisibility(View.GONE); add(panel, spinner, 14);
        progressDetails = text("", 17, false); progressDetails.setVisibility(View.GONE); add(panel, progressDetails, 8);
        update = button("Update prepared game");
        update.setVisibility(hasLocalInputs() ? View.VISIBLE : View.GONE);
        update.setOnClickListener(view -> beginUpdate());
        add(panel, update, 18);
        choose = button("Choose ROM"); choose.setOnClickListener(view -> {
            Intent picker = new Intent(Intent.ACTION_OPEN_DOCUMENT).setType("*/*").addCategory(Intent.CATEGORY_OPENABLE);
            picker.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
            try { startActivityForResult(picker, PICK_ROM); }
            catch (ActivityNotFoundException error) { message.setText("No file picker is available on this device."); }
        }); add(panel, choose, 18);
        start = button(updating ? "Back to startup" : "Continue to startup"); start.setVisibility(updating && !requiredUpdate ? View.VISIBLE : View.GONE); start.setOnClickListener(view -> launchGame()); add(panel, start, 12);
        cancel = button("Cancel setup"); cancel.setVisibility(View.GONE); cancel.setOnClickListener(view -> requestCancel()); add(panel, cancel, 12);
        preparationOptions = new LinearLayout(this);
        preparationOptions.setOrientation(LinearLayout.VERTICAL);
        panel.addView(preparationOptions);
        Button saves = button("Manage save files"); saves.setOnClickListener(view -> { if(!busy)SaveFiles.open(this); }); add(preparationOptions, saves, 12);
        add(preparationOptions, text("Your original ROM, saves, and controller settings will not be replaced.", 15, false), 18);
        if (!recoveryNotice) {
            Button diagnostics = button("Error report");
            diagnostics.setOnClickListener(view -> StartupDiagnostics.showReport(this));
            add(preparationOptions, diagnostics, 12);
        }
        Button driver = button("Choose custom driver"); driver.setOnClickListener(view -> { if(!busy)GraphicsDriver.choose(this); }); add(preparationOptions, driver, 12);
        Button system = button("Use system driver");
        system.setOnClickListener(view -> { if(!busy) { GraphicsDriver.useSystem(this); recreate(); } });
        add(preparationOptions, system, 12);
        if (!driverChecked) { choose.setEnabled(false); update.setEnabled(false); start.setVisibility(View.GONE); }
        root.addOnLayoutChangeListener((view, left, top, right, bottom, oldLeft, oldTop, oldRight, oldBottom) -> {
            if (right-left == oldRight-oldLeft && bottom-top == oldBottom-oldTop) return;
            int width = right-left, height = bottom-top;
            int size = Math.round(.375f * Math.min(height*.78f, width*.54f));
            FrameLayout.LayoutParams artwork = new FrameLayout.LayoutParams(size, size);
            artwork.leftMargin = Math.round(width*.30f-size*.5f);
            artwork.topMargin = Math.round(height*.55f-size*.5f);
            art.setLayoutParams(artwork);
            int margin = Math.min(dp(24), Math.round(width*.05f));
            boolean portrait = height > width;
            FrameLayout.LayoutParams menu = new FrameLayout.LayoutParams(
                portrait ? Math.max(dp(180), width - 2 * margin) : Math.round(width*.44f), -2, Gravity.RIGHT | Gravity.BOTTOM);
            menu.setMargins(0, 0, margin, dp(35));
            startupMenu.setLayoutParams(menu);
            int panelWidth = portrait ? Math.max(dp(200), width - 2 * margin) : Math.round(width*.54f);
            FrameLayout.LayoutParams content = new FrameLayout.LayoutParams(panelWidth,
                Math.max(dp(100), height-title.getBottom()-dp(40)), Gravity.RIGHT | Gravity.BOTTOM);
            content.setMargins(0, 0, margin, dp(18));
            preparationPanel.setLayoutParams(content);
        });
        preparationPanel.setVisibility(View.GONE);
        setContentView(root);
        if (requested || requiredUpdate || running || driverError != null) showPreparationPanel();
        else setup.requestFocus();
        StartupDiagnostics.stage(this, "ROM chooser ready");
    }

    private Button startupButton(String label) {
        Button button = new Button(this);
        button.setText(label);
        button.setAllCaps(false);
        InterfaceTypography.button(button, true);
        button.setTextColor(Color.WHITE);
        button.setGravity(Gravity.RIGHT | Gravity.CENTER_VERTICAL);
        button.setPadding(dp(12), 0, dp(12), 0);
        button.setMinimumHeight(dp(44));
        GradientDrawable highlight = new GradientDrawable(GradientDrawable.Orientation.LEFT_RIGHT,
            new int[]{Color.TRANSPARENT, Color.rgb(20, 61, 104)});
        highlight.setCornerRadii(new float[]{0,0,dp(7),dp(7),dp(7),dp(7),0,0});
        android.graphics.drawable.StateListDrawable background = new android.graphics.drawable.StateListDrawable();
        background.addState(new int[]{android.R.attr.state_focused}, highlight);
        background.addState(new int[]{android.R.attr.state_pressed}, highlight);
        background.addState(new int[]{}, new android.graphics.drawable.ColorDrawable(Color.TRANSPARENT));
        button.setBackground(background);
        return button;
    }

    private void showPreparationPanel() {
        startupMenu.setVisibility(View.GONE);
        preparationPanel.setVisibility(View.VISIBLE);
        if (driverChecked) choose.requestFocus();
    }

    private void beginUpdate() {
        ignorePreviousStatus = false; latestProgress = null; starting = true;
        requestedAt = System.currentTimeMillis();
        progressDetails.setVisibility(View.GONE); spinner.setProgress(0);
        showStatus("starting", "Updating from the verified game inputs on this device…");
        startForegroundService(new Intent(this, RomPreparationService.class).putExtra("reuse-inputs", true));
    }
    private boolean canLaunch() {
        if (!ready(this)) return false;
        if (!requiredUpdate) return true;
        try { return PreparationUpdate.current(this); } catch (Exception error) { return false; }
    }
    private void launchGame() {
        if (handingOff) return;
        handingOff = true;
        StartupDiagnostics.stage(this, "reconciling saves before game launch");
        SaveFiles.launch(this);
    }
    private void requestCancel() {
        cancelling = true;
        startService(new Intent(this, RomPreparationService.class).setAction(RomPreparationService.CANCEL));
        message.setText("Cancelling after the current preparation stage..."); cancel.setEnabled(false);
    }
    private void confirmCancel() {
        new android.app.AlertDialog.Builder(this)
            .setTitle("Cancel ROM preparation?")
            .setMessage("Current compilation progress will be lost. Your ROM, saves, and existing prepared game stay unchanged.")
            .setPositiveButton("Cancel setup", (dialog, which) -> requestCancel())
            .setNegativeButton("Keep preparing", null).show();
    }
    private void showStatus(String stage, String value) {
        if (message == null || stage == null) return;
        if (!stage.equals("starting")) starting = false;
        busy = !(stage.equals("complete") || stage.equals("error") || stage.equals("cancelled"));
        if (!busy) cancelling = false;
        if (cancelling && busy) {
            message.setText("Cancelling after the current preparation stage...");
        } else {
            if (value == null || value.isEmpty()) {
                if ("generating".equals(stage)) value = "Generating native game code…";
                else if ("compiling".equals(stage)) value = "Building the native game module…";
                else value = "";
            }
            message.setText(value);
        }
        choose.setEnabled(!busy); cancel.setVisibility(busy ? View.VISIBLE : View.GONE); cancel.setEnabled(!cancelling);
        spinner.setVisibility(busy || stage.equals("complete") ? View.VISIBLE : View.GONE);
        int position = PreparationProgress.position(stage, latestProgress == null ? -1 : latestProgress.optLong("completed", -1),
            latestProgress == null ? -1 : latestProgress.optLong("total", -1));
        if (position >= 0) spinner.setProgress(position);
        updateProgressDetails();
        progressClock.removeCallbacks(updateClock);
        if (busy) progressClock.postDelayed(updateClock, 1000);
        boolean complete = stage.equals("complete") && ready(this);
        start.setVisibility(!busy && canLaunch() ? View.VISIBLE : View.GONE);
        update.setVisibility(!busy && hasLocalInputs() ? View.VISIBLE : View.GONE);
        choose.setVisibility(busy ? View.GONE : View.VISIBLE);
        preparationOptions.setVisibility(busy ? View.GONE : View.VISIBLE);
        choose.setText(complete ? "Prepare ROM again" : "Choose ROM");
        if (complete && canLaunch()) launchGame();
        if (complete && !handingOff) start.requestFocus();
    }
    private void updateProgressDetails() {
        if (progressDetails == null) return;
        long now = System.currentTimeMillis();
        long started = latestProgress == null ? requestedAt : latestProgress.optLong("started_at", now);
        long elapsed = started == 0 ? 0 : Math.max(0, (busy || latestProgress == null ? now : latestProgress.optLong("updated_at", now)) - started);
        int percent = Math.round(100f * spinner.getProgress() / spinner.getMax());
        long completed = latestProgress == null ? -1 : latestProgress.optLong("completed", -1);
        long total = latestProgress == null ? -1 : latestProgress.optLong("total", -1);
        String detail = percent + "%";
        if (total > 0 && completed >= 0) detail += " (" + Math.min(completed, total) + " / " + total + ")";
        detail += "  ·  Elapsed " + PreparationProgress.duration(elapsed);
        if (busy) {
            long stageElapsed = latestProgress == null ? elapsed : Math.max(0, now - latestProgress.optLong("stage_started_at", now));
            long previousDuration = latestProgress == null ? -1 : latestProgress.optLong("previous_duration", -1);
            long remaining = latestProgress == null ? -1 : PreparationProgress.remaining(stageElapsed, completed, total, previousDuration);
            if (remaining >= 0) detail += "\n" + PreparationProgress.estimate(remaining);
            else if (previousDuration > 0 && stageElapsed > previousDuration) detail += "\nTaking longer than previous run…";
            else if (total > 0) detail += "\n" + PreparationProgress.estimate(-1);
            else detail += "\nWorking on this step…";
        }
        progressDetails.setText(detail); progressDetails.setVisibility(View.VISIBLE);
    }

    @Override protected void onActivityResult(int request, int result, Intent intent) {
        super.onActivityResult(request, result, intent);
        if(request==GraphicsDriver.PICK_REQUEST) {
            GraphicsDriver.result(intent);
            if(result==RESULT_OK)recreate();
            else if(driverStatus!=null)driverStatus.setText(GraphicsDriver.status(this));
            return;
        }
        if (request != PICK_ROM || result != RESULT_OK || intent == null || intent.getData() == null) return;
        Uri uri = intent.getData();
        try { getContentResolver().takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION); }
        catch (SecurityException ignored) { }
        ignorePreviousStatus = false;
        latestProgress = null;
        progressDetails.setVisibility(View.GONE);
        spinner.setProgress(0);
        starting = true;
        requestedAt = System.currentTimeMillis();
        showStatus("starting", "Preparing your ROM on this device...");
        startForegroundService(new Intent(this, RomPreparationService.class).putExtra("uri", uri.toString()));
    }
    @Override protected void onResume() {
        super.onResume();
        if(driverChecked)resumeSetup();
    }
    private void resumeSetup() {
        if (message == null || registered) return;
        IntentFilter filter = new IntentFilter(RomPreparationService.STATUS);
        if (Build.VERSION.SDK_INT >= 33) registerReceiver(statusReceiver, filter, Context.RECEIVER_NOT_EXPORTED);
        else registerReceiver(statusReceiver, filter);
        registered = true;
        if (pendingAutomaticUpdate) { pendingAutomaticUpdate = false; beginUpdate(); return; }
        if (ignorePreviousStatus) return;
        restoreProgress();
        progressClock.removeCallbacks(updateClock);
        if (busy) progressClock.postDelayed(updateClock, 1000);
    }
    private void restoreProgress() {
        try {
            JSONObject saved = new JSONObject(new String(java.nio.file.Files.readAllBytes(new File(getFilesDir(), "rom-setup-status.json").toPath()), StandardCharsets.UTF_8));
            if (saved.optLong("started_at", 0) < requestedAt) return;
            latestProgress = saved;
            String stage = saved.getString("stage");
            boolean active = preparationRunning();
            if (!active && !stage.equals("complete") && !stage.equals("error") && !stage.equals("cancelled"))
                showStatus("error", "The previous setup was interrupted. Choose your ROM again to retry; your saves are unchanged.");
            else showStatus(stage, saved.getString("message"));
        } catch (Exception ignored) { }
    }
    @Override protected void onPause() {
        progressClock.removeCallbacks(updateClock);
        if (registered) { unregisterReceiver(statusReceiver); registered = false; }
        super.onPause();
    }
    @Override public void onBackPressed() { if (!driverChecked) super.onBackPressed(); else if (busy) { if (!cancelling) confirmCancel(); } else if (canLaunch()) launchGame(); else if (preparationPanel != null && preparationPanel.getVisibility() == View.VISIBLE) { preparationPanel.setVisibility(View.GONE); startupMenu.setVisibility(View.VISIBLE); startupMenu.getChildAt(0).requestFocus(); } else super.onBackPressed(); }
}
