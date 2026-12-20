package org.triaevum.android;

import android.app.Activity;
import android.content.*;
import android.graphics.Color;
import android.os.Bundle;
import android.view.View;
import android.widget.*;

/** Java-only recovery UI: deliberately does not initialize SDL or the renderer. */
public final class StartupDiagnosticsActivity extends Activity {
    private Button button(String label, Runnable action) {
        Button view = new Button(this);
        view.setText(label);
        InterfaceTypography.button(view, false);
        view.setAllCaps(false);
        view.setTextColor(Color.WHITE);
        int density = Math.round(12 * getResources().getDisplayMetrics().density);
        android.graphics.drawable.GradientDrawable background = new android.graphics.drawable.GradientDrawable();
        background.setCornerRadius(density);
        background.setColor(new android.content.res.ColorStateList(
            new int[][] {{android.R.attr.state_pressed}, {android.R.attr.state_focused}, {}},
            new int[] {Color.rgb(35, 83, 137), Color.rgb(35, 83, 137), Color.rgb(17, 38, 66)}));
        view.setBackground(background);
        view.setPadding(density, density, density, density);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, -2);
        params.topMargin = density;
        view.setLayoutParams(params);
        view.setOnClickListener(v -> action.run());
        return view;
    }
    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.HORIZONTAL);
        root.setBackgroundColor(Color.BLACK);
        int padding = Math.round(24 * getResources().getDisplayMetrics().density);
        root.setPadding(padding, padding, padding, padding);
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN |
            View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
        if (getResources().getConfiguration().screenWidthDp >= 600) {
            ImageView art = new ImageView(this);
            art.setScaleType(ImageView.ScaleType.FIT_CENTER);
            art.setScaleX(.5f); art.setScaleY(.5f);
            try (java.io.InputStream input = getAssets().open("retuned/ocarina-illustration.png")) {
                art.setImageDrawable(android.graphics.drawable.Drawable.createFromStream(input, null));
            } catch (java.io.IOException ignored) { }
            root.addView(art, new LinearLayout.LayoutParams(0, -1, .4f));
        }
        ScrollView scroll = new ScrollView(this);
        root.addView(scroll, new LinearLayout.LayoutParams(0, -1, .6f));
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        scroll.addView(panel);
        TextView title = new TextView(this); title.setText("Ocarina ReTuned");
        title.setTextColor(Color.WHITE); InterfaceTypography.title(title); panel.addView(title);
        StartupDiagnostics.addNotice(this, panel);
        panel.addView(button("Continue to startup", () -> {
            StartupDiagnostics.retry(this);
            startActivity(new Intent(this, TriAevumActivity.class));
            finish();
        }));
        TextView driverStatus = new TextView(this); driverStatus.setText(GraphicsDriver.status(this)); driverStatus.setTextColor(Color.WHITE); InterfaceTypography.body(driverStatus); panel.addView(driverStatus);
        panel.addView(button("Choose custom driver", () -> GraphicsDriver.choose(this)));
        panel.addView(button("Use system driver", () -> {
            GraphicsDriver.useSystem(this);
            driverStatus.setText(GraphicsDriver.status(this));
        }));
        setContentView(root);
    }
    @Override protected void onActivityResult(int request,int result,Intent data) {
        super.onActivityResult(request,result,data);
        if(request==GraphicsDriver.PICK_REQUEST){GraphicsDriver.result(data);recreate();}
    }
}
