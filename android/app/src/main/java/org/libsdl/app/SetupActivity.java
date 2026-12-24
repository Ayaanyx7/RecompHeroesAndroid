package org.libsdl.app;

import android.app.Activity;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.DocumentsContract;
import android.provider.Settings;
import android.view.Gravity;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;
import java.io.File;

public class SetupActivity extends Activity {
    private static final int REQ_DIR = 9001;
    private TextView status;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        if (ready()) {
            launchGame();
            return;
        }
        buildUi();
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (ready()) launchGame();
    }

    private boolean ready() {
        if (Build.VERSION.SDK_INT >= 30 && !Environment.isExternalStorageManager()) return false;
        String path = getSharedPreferences("heroes_prefs", MODE_PRIVATE).getString("data_dir", "");
        if (path.isEmpty()) return false;
        File dir = new File(path);
        return dir.canRead() && new File(dir, "sys/main.dol").exists();
    }

    private void buildUi() {
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER);
        root.setPadding(64, 64, 64, 64);

        status = new TextView(this);
        status.setText("Grant storage access, then choose your extracted game folder (containing sys/ and files/).");
        status.setPadding(0, 0, 0, 48);

        Button permBtn = new Button(this);
        permBtn.setText("1. Grant All Files Access");
        permBtn.setOnClickListener(v -> {
            if (Build.VERSION.SDK_INT >= 30) {
                Intent i = new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION);
                i.setData(Uri.parse("package:" + getPackageName()));
                startActivity(i);
            }
        });

        Button pickBtn = new Button(this);
        pickBtn.setText("2. Select Game Folder");
        pickBtn.setOnClickListener(v -> {
            try {
                startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), REQ_DIR);
            } catch (Exception e) {
                Toast.makeText(this, "No folder picker available", Toast.LENGTH_LONG).show();
            }
        });

        root.addView(status);
        if (Build.VERSION.SDK_INT >= 30) root.addView(permBtn);
        root.addView(pickBtn);
        setContentView(root);
    }

    @Override
    protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        if (req != REQ_DIR || res != RESULT_OK || data == null || data.getData() == null) return;

        String path = resolveTreePath(data.getData());
        File dol = new File(path, "sys/main.dol");
        if (path == null || !dol.exists()) {
            status.setText("Invalid folder: could not find sys/main.dol in\n" + path);
            return;
        }
        getSharedPreferences("heroes_prefs", MODE_PRIVATE).edit().putString("data_dir", path).apply();
        launchGame();
    }

    private String resolveTreePath(Uri uri) {
        String docId = DocumentsContract.getTreeDocumentId(uri);
        if (docId.startsWith("raw:")) return docId.substring(4);
        String[] parts = docId.split(":", 2);
        String root = "primary".equalsIgnoreCase(parts[0])
                ? Environment.getExternalStorageDirectory().getAbsolutePath()
                : "/storage/" + parts[0];
        return parts.length > 1 ? root + "/" + parts[1] : root;
    }

    private void launchGame() {
        startActivity(new Intent(this, HeroesActivity.class));
        finish();
    }
}
