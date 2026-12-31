package org.counterstrikexb.recomp;

import android.content.Context;
import android.content.Intent;
import android.net.wifi.WifiManager;
import android.os.Bundle;
import android.view.SurfaceHolder;
import android.view.WindowManager;
import org.libsdl.app.SDLActivity;

/* The game's window: SDL's activity running libmain.so (port/src; android.c calls back here). */
public class GameActivity extends SDLActivity {
    private WifiManager.MulticastLock mBroadcasts;
    private WifiManager.WifiLock mFast;

    static native void nativePausing();
    static native void nativeFresh();

    @Override
    protected String[] getLibraries() { return new String[] { "SDL3", "main" }; }

    @Override
    protected void onCreate(Bundle state) {
        WindowManager.LayoutParams lp = getWindow().getAttributes();
        lp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        getWindow().setAttributes(lp);
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if (mBrokenLibraries) return;
        if (mSurface != null) mSurface.setDefaultFocusHighlightEnabled(false);      /* no frame around the picture */
        screenRate(60);
        online(true);
    }

    @Override
    protected org.libsdl.app.SDLSurface createSDLSurface(Context c) {
        org.libsdl.app.SDLSurface s = super.createSDLSurface(c);
        s.getHolder().addCallback(new SurfaceHolder.Callback() {        /* after SDL's own */
            @Override public void surfaceCreated(SurfaceHolder h) { }
            @Override public void surfaceChanged(SurfaceHolder h, int f, int w, int t) { if (!mBrokenLibraries) nativeFresh(); }
            @Override public void surfaceDestroyed(SurfaceHolder h) { }
        });
        return s;
    }

    /* Before SDL hears of it, and before the surface goes. */
    @Override
    protected void onPause() {
        if (!mBrokenLibraries) nativePausing();
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        online(false);
        super.onDestroy();
    }

    /* The game makes 60 pictures a second: a 90 or 120 Hz screen shows each for the same time at 60, on less power. */
    private void screenRate(int hz) {
        android.view.Display d = getWindowManager().getDefaultDisplay();
        android.view.Display.Mode now = d.getMode();
        WindowManager.LayoutParams lp = getWindow().getAttributes();
        for (android.view.Display.Mode m : d.getSupportedModes())
            if (m.getPhysicalWidth() == now.getPhysicalWidth() && m.getPhysicalHeight() == now.getPhysicalHeight()
                && Math.abs(m.getRefreshRate() - hz) < 0.6f)
                lp.preferredDisplayModeId = m.getModeId();
        getWindow().setAttributes(lp);
    }

    /* Wi-Fi drops the broadcasts system link finds matches by, and naps between packets, unless asked not to. */
    private void online(boolean on) {
        try {
            if (mBroadcasts == null) {
                WifiManager w = (WifiManager) getApplicationContext().getSystemService(Context.WIFI_SERVICE);
                mBroadcasts = w.createMulticastLock("counterstrikexb:link");
                mBroadcasts.setReferenceCounted(false);
                mFast = w.createWifiLock(WifiManager.WIFI_MODE_FULL_LOW_LATENCY, "counterstrikexb:link");
                mFast.setReferenceCounted(false);
            }
            if (on) { mBroadcasts.acquire(); mFast.acquire(); }
            else { mBroadcasts.release(); mFast.release(); }
        } catch (RuntimeException e) { android.util.Log.w("counterstrikexb", "Wi-Fi locks: " + e); }
    }

    /* This app again, once this process has ended (it ends itself). */
    void again() {
        startActivity(new Intent(this, RestartActivity.class).putExtra("pid", android.os.Process.myPid())
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_NO_ANIMATION));
    }

    void quit() { runOnUiThread(new Runnable() { public void run() { finishAndRemoveTask(); } }); }

    /* Something the player has to know when nothing can be drawn. */
    void say(final String text) {
        runOnUiThread(new Runnable() { public void run() {
            android.widget.Toast.makeText(GameActivity.this, text, android.widget.Toast.LENGTH_LONG).show(); } });
    }
}
