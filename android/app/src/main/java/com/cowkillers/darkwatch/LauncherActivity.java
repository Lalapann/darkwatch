package com.cowkillers.darkwatch;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;

// The launcher: the game's own screen before the game (PES5-Android's model —
// the Black host has none). The official cover is the background, the buttons
// and dialogs use the cover's moonlight palette, and from here the player
// plays, imports the disc image, or changes the host's options.
//
// The game itself still lives in DarkwatchActivity (the SDL activity): the
// native side calls cardFolderPaths/checkForUpdates/isStartupCheckEnabled/
// setStartupCheckEnabled on it, and its JNI methods stay exactly as they are.
// This screen only starts it, once the game is there.
public class LauncherActivity extends Activity {
    private AlertDialog dialog;  // the one up, at most one at a time
    private boolean resumed;
    private UpdateChecker.Release update;  // a newer release not shown yet
    private final GameImporter importer = new GameImporter(this);
    private boolean importing;  // the file picker or the copy is up: nothing else is asked meanwhile
    private boolean checking;   // a check asked from the options is under way

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.activity_launcher);
        findViewById(R.id.button_play).setOnClickListener(v -> onPlay());
        findViewById(R.id.button_import).setOnClickListener(v -> startImport());
        findViewById(R.id.button_options).setOnClickListener(v -> showOptions());
        // the touch layout the game starts with, once: never overwrites a layout
        // the player already moved around in the in-game editor
        TouchLayout.ensureDefault(this);
        // every launch unless turned off: a newer release is shown once nothing else is asked
        if (UpdateChecker.startupCheck(this)) {
            UpdateChecker.check(this, false, (r, failed) -> {
                if (r == null) return;
                update = r;
                tellOfUpdate();
            });
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        resumed = true;
        refreshStatus();
        tellOfUpdate();
    }

    @Override
    protected void onPause() {
        resumed = false;
        super.onPause();
    }

    // the bars stay hidden: a swipe shows them for a moment, as in the game
    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) hideSystemBars();
    }

    @SuppressWarnings("deprecation")
    private void hideSystemBars() {
        if (Build.VERSION.SDK_INT < 30) {
            // Android 10: the older immersive flags
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                    | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
            return;
        }
        WindowInsetsController c = getWindow().getInsetsController();
        if (c == null) return;
        c.hide(WindowInsets.Type.systemBars());
        c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
    }

    private void refreshStatus() {
        TextView status = findViewById(R.id.launcher_status);
        TextView version = findViewById(R.id.launcher_version);
        File game = GameFolders.findGame(this);
        status.setText(game == null ? R.string.launcher_game_missing : R.string.launcher_game_found);
        version.setText(getString(R.string.launcher_version, UpdateChecker.installedVersion(this)));
    }

    private void onPlay() {
        if (importing) return;
        if (GameFolders.findGame(this) != null) {
            startActivity(new Intent(this, DarkwatchActivity.class));
            return;
        }
        if (!hasStorageAccess()) {
            askAllFilesAccess();
            return;
        }
        dialog = new AlertDialog.Builder(this, R.style.DarkwatchDialog)
                .setTitle(R.string.launcher_no_game_title)
                .setMessage(R.string.launcher_no_game_msg)
                .setPositiveButton(R.string.launcher_import_action, (d, w) -> startImport())
                .setNegativeButton(R.string.launcher_ok, null)
                .show();
    }

    // Android 11 on has all files access, a page of its own in the settings; Android 10 the storage permission, with
    // the legacy storage the manifest asks for
    private static final boolean ALL_FILES_ACCESS = Build.VERSION.SDK_INT >= 30;
    private static final int STORAGE_REQUEST = 0x426C;
    private boolean storageAsked;  // the permission was asked for this run

    private boolean hasStorageAccess() {
        if (ALL_FILES_ACCESS) return Environment.isExternalStorageManager();
        return checkSelfPermission(Manifest.permission.READ_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED
                && checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
    }

    private void askAllFilesAccess() {
        dialog = new AlertDialog.Builder(this, R.style.DarkwatchDialog)
                .setTitle(R.string.launcher_storage_title)
                .setMessage(R.string.launcher_storage_msg)
                .setCancelable(false)
                .setPositiveButton(R.string.launcher_storage_allow, (d, w) -> openAccessSettings())
                .setNegativeButton(R.string.launcher_storage_not_now, null)
                .setNeutralButton(R.string.launcher_import_action, (d, w) -> startImport())
                .setOnDismissListener(d -> tellOfUpdate())
                .show();
    }

    // the app's own page of the access, or the list of every app's where a phone has no such page. Android 10 asks
    // for the storage permission, or opens the app's details once the player has turned it down for good
    private void openAccessSettings() {
        if (!ALL_FILES_ACCESS) {
            boolean ask = !storageAsked || shouldShowRequestPermissionRationale(Manifest.permission.READ_EXTERNAL_STORAGE);
            if (ask) {
                storageAsked = true;
                requestPermissions(new String[] {Manifest.permission.READ_EXTERNAL_STORAGE,
                        Manifest.permission.WRITE_EXTERNAL_STORAGE}, STORAGE_REQUEST);
            } else {
                startActivity(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                        Uri.parse("package:" + getPackageName())));
            }
            return;
        }
        try {
            startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                    Uri.parse("package:" + getPackageName())));
        } catch (ActivityNotFoundException e) {
            try {
                startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
            } catch (ActivityNotFoundException e2) {
                startActivity(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                        Uri.parse("package:" + getPackageName())));
            }
        }
    }

    // the disc image the player picks, copied where the game looks: the Darkwatch folder with all files access, else the
    // app's own assets folder, which needs none — the same contract as native/game_files.cpp
    private void startImport() {
        importing = importer.pick();
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        if (requestCode != GameImporter.REQUEST) {
            super.onActivityResult(requestCode, resultCode, data);
            return;
        }
        Uri uri = resultCode == RESULT_OK && data != null ? data.getData() : null;
        if (uri == null) {
            importing = false;  // the picker was closed
            return;
        }
        File dir = GameFolders.importTarget(this, hasStorageAccess());
        importer.copy(uri, dir, ok -> {
            importing = false;
            refreshStatus();
            if (ok) {
                dialog = new AlertDialog.Builder(this, R.style.DarkwatchDialog)
                        .setTitle(R.string.launcher_imported_title)
                        .setMessage(R.string.launcher_imported_msg)
                        .setPositiveButton(R.string.launcher_play, (d, w) -> onPlay())
                        .setNegativeButton(R.string.launcher_ok, null)
                        .show();
            }
            tellOfUpdate();
        });
    }

    // the newer release, once the launcher is in front with no other dialog up; shown once a run
    private void tellOfUpdate() {
        if (update == null || importing || !resumed || isFinishing() || (dialog != null && dialog.isShowing())) return;
        UpdateChecker.Release r = update;
        update = null;
        String installed = UpdateChecker.installedVersion(this);
        StringBuilder msg = new StringBuilder(r.name + " is available");
        if (!installed.isEmpty()) msg.append(" (you have ").append(installed).append(")");
        msg.append('.');
        if (!r.changes.isEmpty()) msg.append("\n\nWhat's new:\n").append(r.changes);
        msg.append("\n\nInstall it over this one: your settings and saves stay.");
        dialog = new AlertDialog.Builder(this, R.style.DarkwatchDialog)
                .setTitle("Update available")
                .setMessage(msg)
                .setPositiveButton("Download", (d, w) -> open(r.apk != null ? r.apk : r.page))
                .setNeutralButton("Skip this version", (d, w) -> UpdateChecker.skip(this, r.tag))
                .setNegativeButton("Later", null)
                .show();
    }

    private void open(String url) {
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)));
        } catch (ActivityNotFoundException e) {
            // no browser: nothing to open it with
        }
    }

    // CHECK FOR UPDATES, asked from the options: the answer always shows, up to date or offline
    private void checkForUpdates() {
        if (checking) return;
        checking = true;
        Toast.makeText(this, "Checking for updates…", Toast.LENGTH_SHORT).show();
        UpdateChecker.check(this, true, (r, failed) -> {
            checking = false;
            if (r != null) {
                update = r;
                tellOfUpdate();
                return;
            }
            if (isFinishing() || (dialog != null && dialog.isShowing())) return;
            String msg = failed ? "Couldn't reach GitHub. Check your internet connection and try again."
                                : "You have the latest version (" + UpdateChecker.installedVersion(this) + ").";
            dialog = new AlertDialog.Builder(this, R.style.DarkwatchDialog)
                    .setTitle(failed ? "Update check failed" : "No update")
                    .setMessage(msg)
                    .setPositiveButton("OK", null)
                    .show();
        });
    }

    // the host's options, written to darkwatch.toml / layout.toml where the
    // native side reads them; the game's own options stay in the game's menus
    private void showOptions() {
        String[] items = {
            getString(R.string.opt_render_scale),
            getString(R.string.opt_fps_cap),
            getString(R.string.opt_vsync),
            getString(R.string.opt_skip_intros),
            getString(R.string.opt_touch_layout),
            getString(R.string.opt_touch_size),
            getString(R.string.opt_touch_opacity),
            getString(R.string.opt_check_startup),
            getString(R.string.opt_check_now),
            getString(R.string.opt_reset),
        };
        dialog = new AlertDialog.Builder(this, R.style.DarkwatchDialog)
                .setTitle(R.string.launcher_options_title)
                .setItems(items, (d, which) -> {
                    switch (which) {
                        case 0: chooseRenderScale(); break;
                        case 1: chooseFpsCap(); break;
                        case 2: chooseVsync(); break;
                        case 3: chooseSkipIntros(); break;
                        case 4: chooseTouchLayout(); break;
                        case 5: chooseTouchSize(); break;
                        case 6: chooseTouchOpacity(); break;
                        case 7: chooseCheckStartup(); break;
                        case 8: checkForUpdates(); break;
                        case 9: resetDefaults(); break;
                        default: break;
                    }
                })
                .show();
    }

    private void chooseRenderScale() {
        int current = LauncherSettings.renderPercent(this);
        int[] values = {50, 67, 75, 100};
        String[] labels = {
            getString(R.string.opt_render_scale_50),
            getString(R.string.opt_render_scale_67),
            getString(R.string.opt_render_scale_75),
            getString(R.string.opt_render_scale_100),
        };
        int checked = 1;
        for (int i = 0; i < values.length; i++) if (values[i] == current) checked = i;
        dialog = new AlertDialog.Builder(this, R.style.DarkwatchDialog)
                .setTitle(R.string.opt_render_scale)
                .setSingleChoiceItems(labels, checked, (d, which) -> {
                    LauncherSettings.setRenderPercent(this, values[which]);
                    d.dismiss();
                    Toast.makeText(this, R.string.opt_applied, Toast.LENGTH_SHORT).show();
                })
                .setNegativeButton(R.string.launcher_cancel, null)
                .show();
    }

    private void chooseFpsCap() {
        int current = LauncherSettings.fpsCap(this);
        int[] values = {0, 30, 60};
        String[] labels = {
            getString(R.string.opt_fps_unlimited),
            getString(R.string.opt_fps_30),
            getString(R.string.opt_fps_60),
        };
        int checked = 0;
        for (int i = 0; i < values.length; i++) if (values[i] == current) checked = i;
        dialog = new AlertDialog.Builder(this, R.style.DarkwatchDialog)
                .setTitle(R.string.opt_fps_cap)
                .setSingleChoiceItems(labels, checked, (d, which) -> {
                    LauncherSettings.setFpsCap(this, values[which]);
                    d.dismiss();
                    Toast.makeText(this, R.string.opt_applied, Toast.LENGTH_SHORT).show();
                })
                .setNegativeButton(R.string.launcher_cancel, null)
                .show();
    }

    private void chooseVsync() {
        boolean current = LauncherSettings.vsync(this);
        String[] labels = {getString(R.string.opt_on), getString(R.string.opt_off)};
        dialog = new AlertDialog.Builder(this, R.style.DarkwatchDialog)
                .setTitle(R.string.opt_vsync)
                .setSingleChoiceItems(labels, current ? 0 : 1, (d, which) -> {
                    LauncherSettings.setVsync(this, which == 0);
                    d.dismiss();
                    Toast.makeText(this, R.string.opt_applied, Toast.LENGTH_SHORT).show();
                })
                .setNegativeButton(R.string.launcher_cancel, null)
                .show();
    }

    private void chooseSkipIntros() {
        boolean current = LauncherSettings.skipIntros(this);
        String[] labels = {getString(R.string.opt_yes), getString(R.string.opt_no)};
        dialog = new AlertDialog.Builder(this, R.style.DarkwatchDialog)
                .setTitle(R.string.opt_skip_intros)
                .setSingleChoiceItems(labels, current ? 0 : 1, (d, which) -> {
                    LauncherSettings.setSkipIntros(this, which == 0);
                    d.dismiss();
                    Toast.makeText(this, R.string.opt_applied, Toast.LENGTH_SHORT).show();
                })
                .setNegativeButton(R.string.launcher_cancel, null)
                .show();
    }

    private void chooseTouchLayout() {
        String current = TouchLayout.currentPreset(this);
        String[] presets = {TouchLayout.PRESET_DEFAULT, TouchLayout.PRESET_THREE, TouchLayout.PRESET_FOUR};
        String[] labels = {
            getString(R.string.opt_touch_default),
            getString(R.string.opt_touch_three),
            getString(R.string.opt_touch_four),
        };
        int checked = 0;
        for (int i = 0; i < presets.length; i++) if (presets[i].equals(current)) checked = i;
        dialog = new AlertDialog.Builder(this, R.style.DarkwatchDialog)
                .setTitle(R.string.opt_touch_layout)
                .setMessage(R.string.opt_touch_hint)
                .setSingleChoiceItems(labels, checked, (d, which) -> {
                    TouchLayout.setPreset(this, presets[which]);
                    d.dismiss();
                    Toast.makeText(this, R.string.opt_applied, Toast.LENGTH_SHORT).show();
                })
                .setNegativeButton(R.string.launcher_cancel, null)
                .show();
    }

    private void chooseTouchSize() {
        float current = TouchLayout.currentScale(this);
        float[] values = {0.75f, 1.0f, 1.25f};
        String[] labels = {
            getString(R.string.opt_touch_size_75),
            getString(R.string.opt_touch_size_100),
            getString(R.string.opt_touch_size_125),
        };
        int checked = 1;
        for (int i = 0; i < values.length; i++) if (Math.abs(values[i] - current) < 0.01f) checked = i;
        dialog = new AlertDialog.Builder(this, R.style.DarkwatchDialog)
                .setTitle(R.string.opt_touch_size)
                .setSingleChoiceItems(labels, checked, (d, which) -> {
                    TouchLayout.setScale(this, values[which]);
                    d.dismiss();
                    Toast.makeText(this, R.string.opt_applied, Toast.LENGTH_SHORT).show();
                })
                .setNegativeButton(R.string.launcher_cancel, null)
                .show();
    }

    private void chooseTouchOpacity() {
        float current = TouchLayout.currentOpacity(this);
        float[] values = {0.60f, 0.85f, 1.0f};
        String[] labels = {
            getString(R.string.opt_touch_opacity_60),
            getString(R.string.opt_touch_opacity_85),
            getString(R.string.opt_touch_opacity_100),
        };
        int checked = 1;
        for (int i = 0; i < values.length; i++) if (Math.abs(values[i] - current) < 0.01f) checked = i;
        dialog = new AlertDialog.Builder(this, R.style.DarkwatchDialog)
                .setTitle(R.string.opt_touch_opacity)
                .setSingleChoiceItems(labels, checked, (d, which) -> {
                    TouchLayout.setOpacity(this, values[which]);
                    d.dismiss();
                    Toast.makeText(this, R.string.opt_applied, Toast.LENGTH_SHORT).show();
                })
                .setNegativeButton(R.string.launcher_cancel, null)
                .show();
    }

    private void chooseCheckStartup() {
        boolean current = UpdateChecker.startupCheck(this);
        String[] labels = {getString(R.string.opt_yes), getString(R.string.opt_no)};
        dialog = new AlertDialog.Builder(this, R.style.DarkwatchDialog)
                .setTitle(R.string.opt_check_startup)
                .setSingleChoiceItems(labels, current ? 0 : 1, (d, which) -> {
                    UpdateChecker.setStartupCheck(this, which == 0);
                    d.dismiss();
                    Toast.makeText(this, R.string.opt_applied, Toast.LENGTH_SHORT).show();
                })
                .setNegativeButton(R.string.launcher_cancel, null)
                .show();
    }

    private void resetDefaults() {
        LauncherSettings.restoreDefaults(this);
        TouchLayout.restoreDefault(this);
        Toast.makeText(this, R.string.opt_reset_done, Toast.LENGTH_SHORT).show();
    }
}
