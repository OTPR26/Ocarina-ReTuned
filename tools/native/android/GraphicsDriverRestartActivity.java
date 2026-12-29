package org.triaevum.android;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.AlertDialog;
import android.content.Intent;
import android.graphics.Color;
import android.os.*;
import android.view.Gravity;
import android.widget.*;

/** Wait for SDL's owner to exit before starting a fresh driver session. */
public final class GraphicsDriverRestartActivity extends Activity {
    private final Handler handler = new Handler(Looper.getMainLooper());
    private long deadline;
    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setGravity(Gravity.CENTER);
        layout.setBackgroundColor(Color.rgb(8, 7, 13));
        layout.addView(new ProgressBar(this));
        TextView label = new TextView(this);
        label.setText("Applying graphics driver…");
        label.setTextColor(Color.rgb(239, 243, 250));
        label.setPadding(0, Math.round(16 * getResources().getDisplayMetrics().density), 0, 0);
        layout.addView(label);
        setContentView(layout);
        deadline=SystemClock.uptimeMillis()+10000;
        check();
    }
    private void check() {
        if(isFinishing() || isDestroyed())return;
        int previous=getIntent().getIntExtra("previous-pid",-1);
        boolean running=false;
        java.util.List<ActivityManager.RunningAppProcessInfo> processes=getSystemService(ActivityManager.class).getRunningAppProcesses();
        if(processes!=null)for(ActivityManager.RunningAppProcessInfo process:processes)
            if(process.pid==previous && process.uid==android.os.Process.myUid())running=true;
        if(!running) {
            startActivity(new Intent(this,TriAevumActivity.class).putExtra("graphics-driver-return",true));finish();
        } else if(SystemClock.uptimeMillis()<deadline)handler.postDelayed(this::check,100);
        else new AlertDialog.Builder(this).setMessage("The previous game session has not closed. Close the app before reopening it to apply the driver.")
            .setPositiveButton("OK",(dialog,which)->finish()).show();
    }
    @Override protected void onDestroy() {
        handler.removeCallbacksAndMessages(null);super.onDestroy();
        if(isFinishing())android.os.Process.killProcess(android.os.Process.myPid());
    }
}
