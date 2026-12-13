package org.jiangc.bc.runtime;

import android.graphics.Rect;
import android.os.Bundle;
import android.widget.RelativeLayout;
import android.view.KeyEvent;
import android.view.MotionEvent;
import org.libsdl.app.TvGamepads;
import org.libsdl.app.SDLActivity;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;

public final class GameActivity extends SDLActivity implements TvGamepads.Session {
    private TvGamepads gamepads;
    private boolean resumed;
    private static native int activePlayers();
    private static native void setHostHold(boolean paused);
    @Override public int participants() { return activePlayers(); }
    @Override public boolean foreground() { return resumed && hasWindowFocus(); }
    @Override public void hold(boolean paused) { setHostHold(paused); }
    @Override
    protected void onPause() {
        resumed = false;
        if (gamepads != null) gamepads.interrupt(-1);
        super.onPause();
    }

    @Override
    protected void onResume() {
        super.onResume();
        resumed = true;
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        return (gamepads != null && gamepads.key(event)) || super.dispatchKeyEvent(event);
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        return (gamepads != null && gamepads.motion(event)) || super.dispatchGenericMotionEvent(event);
    }

    @Override
    public void onWindowFocusChanged(boolean focused) {
        if (!focused && gamepads != null) {
            gamepads.interrupt(-1);
            gamepads.releaseButtons();
        }
        super.onWindowFocusChanged(focused);
    }

    @Override
    protected void onDestroy() {
        if (gamepads != null) gamepads.close();
        super.onDestroy();
    }

    private boolean showingMenu;
    private boolean smallBuffer;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (mLayout == null || mSurface == null) return;
        gamepads = new TvGamepads(this, this);
        applyWallpaper(wallpaperMode(-1));
        mLayout.addOnLayoutChangeListener((view, l, t, r, b, oldL, oldT, oldR, oldB) ->
                resizeSurface(r - l, b - t));
    }

    // Called on the emulation thread by the shared player menu.
    public int screenMode(int requested) {
        android.content.SharedPreferences prefs = getSharedPreferences("display", MODE_PRIVATE);
        if (requested >= 0 && requested <= 3) {
            prefs.edit().putInt("mode", requested).apply();
            runOnUiThread(() -> resizeSurface(mLayout.getWidth(), mLayout.getHeight()));
        }
        return prefs.getInt("mode", 0);
    }

    public int pictureMode(int requested) {
        android.content.SharedPreferences prefs = getSharedPreferences("display", MODE_PRIVATE);
        if (requested >= 0 && requested <= 3) {
            prefs.edit().putInt("picture", requested).apply();
            runOnUiThread(() -> resizeSurface(mLayout.getWidth(), mLayout.getHeight()));
        }
        return prefs.getInt("picture", 0);
    }

    public int wallpaperMode(int requested) {
        android.content.SharedPreferences prefs = getSharedPreferences("display", MODE_PRIVATE);
        if (requested >= 0 && requested <= 3) {
            prefs.edit().putInt("wallpaper", requested).apply();
            runOnUiThread(() -> applyWallpaper(requested));
        }
        return prefs.getInt("wallpaper", 0);
    }

    private void applyWallpaper(int mode) {
        if (mode == 3) {
            mLayout.setBackgroundColor(android.graphics.Color.BLACK);
        } else {
            int image = mode == 1 ? R.drawable.battle_stars : mode == 2 ? R.drawable.battle_symbols : R.drawable.battle_surround;
            android.graphics.drawable.BitmapDrawable background =
                    (android.graphics.drawable.BitmapDrawable) getDrawable(image).mutate();
            background.setGravity(android.view.Gravity.FILL);
            background.setFilterBitmap(true);
            mLayout.setBackground(background);
        }
    }

    // The menu reads a snapshot. Only the UI thread changes player ownership.
    public int controllerSettings(int visible) {
        if (visible >= 0) runOnUiThread(() -> gamepads.showRegistration(visible != 0));
        return gamepads.connectedPlayers();
    }

    public void showSystemMenu(boolean visible) {
        runOnUiThread(() -> {
            if (gamepads != null) gamepads.showMenu(visible);
            showingMenu = visible;
            resizeSurface(mLayout.getWidth(), mLayout.getHeight());
        });
    }

    private void resizeSurface(int width, int height) {
        if (width <= 0 || height <= 0) return;
        int mode = screenMode(-1);
        float aspect = mode == 2 ? 256f / 224 : 4f / 3;
        int screenWidth = mode == 3 ? width :
                Math.min(width, Math.round(height * (mode == 1 ? 1f : 0.83f) * aspect));
        int visible = mode == 3 ? height : Math.round(screenWidth / aspect);
        int full = Math.round(visible * 240f / 224);
        if (showingMenu) {
            screenWidth = Math.min(width, Math.round(height * 16f / 9));
            visible = full = Math.round(screenWidth * 9f / 16);
        }
        RelativeLayout.LayoutParams size = (RelativeLayout.LayoutParams) mSurface.getLayoutParams();
        if (size.width != screenWidth || size.height != full) {
            size.width = screenWidth;
            size.height = full;
            size.addRule(RelativeLayout.CENTER_IN_PARENT);
            mSurface.setLayoutParams(size);
        }
        boolean useSmall = !showingMenu && pictureMode(-1) == 0;
        if (smallBuffer != useSmall) {
            smallBuffer = useSmall;
            if (useSmall) mSurface.getHolder().setFixedSize(256, 240);
            else mSurface.getHolder().setSizeFromLayout();
        }
        int crop = (full - visible) / 2;
        mSurface.setClipBounds(new Rect(0, crop, screenWidth, crop + visible));
    }

    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL3", "main"};
    }

    @Override
    protected String[] getArguments() {
        File root = getFilesDir();
        File game = new File(root, "game.nes");
        String cartridgeId;
        try (InputStream id = getAssets().open("cartridge.id");
             InputStream stream = getAssets().open("game.nes")) {
            cartridgeId = new String(id.readAllBytes(), java.nio.charset.StandardCharsets.US_ASCII);
            Files.copy(stream, game.toPath(), StandardCopyOption.REPLACE_EXISTING);
        } catch (IOException error) {
            throw new IllegalStateException("Cannot prepare the bundled cartridge", error);
        }
        return new String[] {"nes", "-uifont", "battlecity-regular", "-cart", game.getPath(), "-skip_gameinfo", "-inipath", root.getPath(), "-scalemode", "none",
            "-video", "soft", "-nokeepaspect", "-joystick", "-rewind", "-state_directory", new File(root, "states/" + cartridgeId).getPath(),
            "-cfg_directory", new File(root, "cfg").getPath()};
    }
}
