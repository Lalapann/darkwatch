package com.cowkillers.darkwatch;

import android.content.Context;
import android.os.Build;
import android.os.Environment;
import android.os.storage.StorageManager;
import android.os.storage.StorageVolume;

import java.io.File;
import java.util.ArrayList;
import java.util.List;

// Where the game lives, the one source of truth for both activities: the same
// folders native/game_files.cpp looks in, in the same order it does.
//   - the app's own assets folder (needs no permission),
//   - the Darkwatch folder on the phone's storage (all files access),
//   - a Darkwatch folder at the top of each SD card or USB stick.
// A folder "has the game" when it holds default.xbe, or any disc image (.iso),
// exactly as the native side accepts it.
final class GameFolders {
    static final String SHARED = "Darkwatch";

    private GameFolders() {}

    // default.xbe or a disc image in the folder
    static boolean hasGame(File dir) {
        if (new File(dir, "default.xbe").exists()) return true;
        File[] files = dir.listFiles();
        if (files == null) return false;
        for (File f : files)
            if (f.getName().toLowerCase().endsWith(".iso")) return true;
        return false;
    }

    // the app's own assets folder, where an import lands without all files access
    static File ownAssets(Context context) {
        File own = context.getExternalFilesDir(null);
        return own == null ? null : new File(own, "assets");
    }

    // the Darkwatch folder on each SD card or USB stick mounted, as
    // native/game_files.cpp looks in them
    static List<File> cardFolders(Context context) {
        List<File> out = new ArrayList<>();
        if (Build.VERSION.SDK_INT < 30) {
            // Android 10: each card's root above the app's own folder on it,
            // <root>/Android/data/<package>/files
            File[] own = context.getExternalFilesDirs(null);
            for (int i = 1; i < own.length; i++) {
                File root = own[i];
                for (int up = 0; root != null && up < 4; up++) root = root.getParentFile();
                if (root != null) out.add(new File(root, SHARED));
            }
            return out;
        }
        StorageManager sm = context.getSystemService(StorageManager.class);
        if (sm == null) return out;
        for (StorageVolume v : sm.getStorageVolumes()) {
            File root = v.getDirectory();
            if (v.isPrimary() || root == null || !Environment.MEDIA_MOUNTED.equals(v.getState())) continue;
            out.add(new File(root, SHARED));
        }
        return out;
    }

    // the first folder holding the game, in the native side's order: the app's
    // own assets, the shared folder (and its assets), each card's (and its assets)
    static File findGame(Context context) {
        File own = ownAssets(context);
        if (own != null && hasGame(own)) return own;
        File shared = new File(Environment.getExternalStorageDirectory(), SHARED);
        if (hasGame(shared)) return shared;
        if (hasGame(new File(shared, "assets"))) return new File(shared, "assets");
        for (File card : cardFolders(context)) {
            if (hasGame(card)) return card;
            if (hasGame(new File(card, "assets"))) return new File(card, "assets");
        }
        return null;
    }

    // where an import goes: the shared Darkwatch folder with all files access,
    // else the app's own assets folder, which needs none
    static File importTarget(Context context, boolean hasStorageAccess) {
        if (hasStorageAccess) return new File(Environment.getExternalStorageDirectory(), SHARED);
        return ownAssets(context);
    }
}
