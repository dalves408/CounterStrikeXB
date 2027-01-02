package org.counterstrikexb.recomp;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.os.Handler;
import android.system.ErrnoException;
import android.system.Os;
import android.system.OsConstants;

/* In a process of its own: waits for the game's to end, then starts it again. The Xbox game restarts itself for every map. */
public class RestartActivity extends Activity {
    /* Not by /proc: there a player build's processes are hidden, even from each other. */
    private static boolean alive(int pid) {
        try { Os.kill(pid, 0); return true; }
        catch (ErrnoException e) { return e.errno != OsConstants.ESRCH; }
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        final int pid = getIntent().getIntExtra("pid", 0);
        final Handler h = new Handler();
        h.post(new Runnable() {
            private int n;
            public void run() {
                if (pid > 1 && n++ < 240 && alive(pid)) {
                    if (n == 200) android.os.Process.killProcess(pid);      /* it hangs: else the start below would only show it again */
                    h.postDelayed(this, 25);
                    return;
                }
                startActivity(new Intent(RestartActivity.this, GameActivity.class)
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_NO_ANIMATION));
                finish();
                h.postDelayed(new Runnable() { public void run() { System.exit(0); } }, 1000);
            }
        });
    }
}
