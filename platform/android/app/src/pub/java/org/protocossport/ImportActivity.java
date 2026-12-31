package org.protocossport;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.database.Cursor;
import android.graphics.Color;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.DocumentsContract;
import android.graphics.Typeface;
import android.view.Gravity;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/**
 * 공개판 첫 화면: 사용자가 가진 원본 게임(폴더 또는 ZIP)을 골라 앱 전용 저장소(filesDir/game)로 복사한다.
 * 복사한 파일은 해시 목록(assets/manifest.json, 이름·크기·해시만)과 대조한다. 원본 데이터는 APK 에 들어 있지 않다.
 * 데이터가 이미 있으면 곧바로 게임(ProtocossActivity)을 연다. docs/02-porting-plan.md 3.4절.
 */
public class ImportActivity extends Activity {
    private static final int PICK_FOLDER = 1;
    private static final int PICK_ZIP = 2;
    private static final String[] FOLDERS = {"DATA", "GRP", "MAP", "S&W"};
    private static final String[] ROOT_FILES = {"HANGUL.FNT", "ENGLISH.FNT", "PROTOCOS.FNT", "ENDING.EXE"};

    private TextView status;
    private Button folderButton;
    private Button zipButton;
    private final Handler main = new Handler(Looper.getMainLooper());

    static File gameDir(Activity a) {
        return new File(a.getFilesDir(), "game");
    }

    static boolean hasData(Activity a) {
        return new File(gameDir(a), "HANGUL.FNT").isFile();
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (hasData(this)) {
            startGame();
            return;
        }
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setGravity(Gravity.CENTER);
        layout.setBackgroundColor(Color.rgb(0x1E, 0x22, 0x38));
        int pad = (int) (24 * getResources().getDisplayMetrics().density);
        layout.setPadding(pad, pad, pad, pad);

        TextView title = new TextView(this);
        title.setText(R.string.import_title);
        title.setTextColor(Color.WHITE);
        title.setTextSize(22);
        title.setGravity(Gravity.CENTER);
        layout.addView(title);

        TextView body = new TextView(this);
        body.setText(R.string.import_body);
        body.setTextColor(Color.LTGRAY);
        body.setTextSize(15);
        body.setGravity(Gravity.CENTER);
        body.setPadding(0, pad / 2, 0, pad / 2);
        layout.addView(body);

        folderButton = new Button(this);
        folderButton.setText(R.string.import_folder);
        folderButton.setOnClickListener(v -> startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), PICK_FOLDER));
        layout.addView(folderButton);

        zipButton = new Button(this);
        zipButton.setText(R.string.import_zip);
        zipButton.setOnClickListener(v -> {
            Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            i.addCategory(Intent.CATEGORY_OPENABLE);
            i.setType("application/zip");
            startActivityForResult(i, PICK_ZIP);
        });
        layout.addView(zipButton);

        status = new TextView(this);
        status.setTextColor(Color.LTGRAY);
        status.setGravity(Gravity.CENTER);
        status.setPadding(0, pad / 2, 0, 0);
        layout.addView(status);

        Button licenses = new Button(this);
        licenses.setText(R.string.import_licenses);
        licenses.setOnClickListener(v -> showLicenses());
        layout.addView(licenses);
        setContentView(layout);
    }

    // 라이선스 고지 (assets/NOTICE.txt = data/NOTICE.txt): 이 프로젝트(MIT), SDL3(zlib), ymfm(BSD 3-Clause)
    private void showLicenses() {
        String text;
        try {
            text = readAsset("NOTICE.txt");
        } catch (IOException e) {
            text = e.toString();
        }
        TextView view = new TextView(this);
        view.setText(text);
        view.setTextSize(11);
        view.setTypeface(Typeface.MONOSPACE);
        view.setTextIsSelectable(true);
        int pad = (int) (16 * getResources().getDisplayMetrics().density);
        view.setPadding(pad, pad, pad, pad);
        ScrollView scroll = new ScrollView(this);
        scroll.addView(view);
        new AlertDialog.Builder(this).setTitle(R.string.import_licenses).setView(scroll)
                .setPositiveButton(android.R.string.ok, null).show();
    }

    private void startGame() {
        startActivity(new Intent(this, ProtocossActivity.class));
        finish();
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (result != RESULT_OK || data == null || data.getData() == null) {
            return;
        }
        final Uri uri = data.getData();
        setBusy(true);
        new Thread(() -> {
            File tmp = new File(getFilesDir(), "game.tmp");
            deleteTree(tmp);
            String error;
            try {
                if (request == PICK_FOLDER) {
                    copyTree(uri, tmp);
                } else {
                    copyZip(uri, tmp);
                }
                error = null;
            } catch (Exception e) {
                error = e.getMessage();
            }
            final String copyError = error;
            final List<String> missing = new ArrayList<>();
            final List<String> mismatched = new ArrayList<>();
            if (copyError == null) {
                verify(tmp, missing, mismatched);
            }
            main.post(() -> finishImport(tmp, copyError, missing, mismatched));
        }).start();
    }

    private void finishImport(File tmp, String error, List<String> missing, List<String> mismatched) {
        setBusy(false);
        if (error != null || !missing.isEmpty()) {
            deleteTree(tmp);
            String detail = error != null ? error : getString(R.string.import_missing) + "\n" + join(missing, 8);
            new AlertDialog.Builder(this).setTitle(R.string.import_failed).setMessage(detail)
                    .setPositiveButton(android.R.string.ok, null).show();
            return;
        }
        if (!mismatched.isEmpty()) {
            new AlertDialog.Builder(this).setTitle(R.string.import_unknown_title)
                    .setMessage(getString(R.string.import_unknown_body) + "\n" + join(mismatched, 8))
                    .setPositiveButton(R.string.import_continue, (d, w) -> commit(tmp))
                    .setNegativeButton(android.R.string.cancel, (d, w) -> deleteTree(tmp)).show();
            return;
        }
        commit(tmp);
    }

    private void commit(File tmp) {
        File dir = gameDir(this);
        deleteTree(dir);
        if (!tmp.renameTo(dir)) {
            status.setText(R.string.import_failed);
            return;
        }
        startGame();
    }

    private void setBusy(boolean busy) {
        folderButton.setEnabled(!busy);
        zipButton.setEnabled(!busy);
        status.setText(busy ? getString(R.string.import_copying) : "");
    }

    private void progress(String path) {
        main.post(() -> status.setText(getString(R.string.import_copying) + "\n" + path));
    }

    // ---- 가져올 파일 고르기 (tools/make_data_manifest.py 와 같은 규칙) ----

    /** 원본 폴더 기준 경로를 앱 안의 경로로 바꾼다. 가져오지 않는 파일이면 null. */
    static String target(String rel) {
        String up = rel.replace('\\', '/').toUpperCase(Locale.ROOT);
        for (String f : ROOT_FILES) {
            if (up.equals(f)) return rel;
        }
        int slash = up.indexOf('/');
        if (slash < 0) return null;
        String folder = up.substring(0, slash);
        String name = up.substring(up.lastIndexOf('/') + 1);
        if (folder.equals("ORIDATA")) {
            return up.endsWith(".LST") && up.indexOf('/', slash + 1) < 0 ? "DATA/" + rel.substring(slash + 1) : null;
        }
        for (String f : FOLDERS) {
            if (folder.equals(f)) {
                if (up.endsWith(".BAK") || (f.equals("DATA") && name.startsWith("SAVE"))) return null;
                return rel;
            }
        }
        return null;
    }

    // ---- 폴더 (SAF 트리) ----

    private void copyTree(Uri tree, File out) throws IOException {
        String rootId = DocumentsContract.getTreeDocumentId(tree);
        // 고른 폴더나 그 아래 한두 단계에서 HANGUL.FNT 가 있는 폴더를 찾는다
        String gameId = findGameRoot(tree, rootId, 0);
        if (gameId == null) throw new IOException(getString(R.string.import_not_game));
        Map<String, String> files = new HashMap<>();
        list(tree, gameId, "", files, 0);
        // ORIData 의 .LST 가 DATA 의 같은 이름보다 나중에 덮어쓰도록 정렬한다
        List<String> keys = new ArrayList<>(files.keySet());
        keys.sort((a, b) -> Boolean.compare(a.toUpperCase(Locale.ROOT).startsWith("ORIDATA/"), b.toUpperCase(Locale.ROOT).startsWith("ORIDATA/")));
        for (String rel : keys) {
            String dst = target(rel);
            if (dst == null) continue;
            progress(dst);
            try (InputStream in = getContentResolver().openInputStream(
                    DocumentsContract.buildDocumentUriUsingTree(tree, files.get(rel)))) {
                write(in, new File(out, dst));
            }
        }
    }

    private String findGameRoot(Uri tree, String id, int depth) {
        Map<String, String[]> children = children(tree, id);
        for (Map.Entry<String, String[]> c : children.entrySet()) {
            if (c.getKey().equalsIgnoreCase("HANGUL.FNT")) return id;
        }
        if (depth >= 2) return null;
        for (String[] c : children.values()) {
            if (DocumentsContract.Document.MIME_TYPE_DIR.equals(c[1])) {
                String found = findGameRoot(tree, c[0], depth + 1);
                if (found != null) return found;
            }
        }
        return null;
    }

    private void list(Uri tree, String id, String prefix, Map<String, String> out, int depth) {
        for (Map.Entry<String, String[]> c : children(tree, id).entrySet()) {
            String rel = prefix + c.getKey();
            if (DocumentsContract.Document.MIME_TYPE_DIR.equals(c.getValue()[1])) {
                if (depth < 4) list(tree, c.getValue()[0], rel + "/", out, depth + 1);
            } else {
                out.put(rel, c.getValue()[0]);
            }
        }
    }

    /** 이름 -> {문서 ID, MIME} */
    private Map<String, String[]> children(Uri tree, String id) {
        Map<String, String[]> out = new HashMap<>();
        Uri uri = DocumentsContract.buildChildDocumentsUriUsingTree(tree, id);
        String[] cols = {DocumentsContract.Document.COLUMN_DOCUMENT_ID, DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                DocumentsContract.Document.COLUMN_MIME_TYPE};
        try (Cursor c = getContentResolver().query(uri, cols, null, null, null)) {
            while (c != null && c.moveToNext()) {
                out.put(c.getString(1), new String[]{c.getString(0), c.getString(2)});
            }
        }
        return out;
    }

    // ---- ZIP ----

    private void copyZip(Uri zip, File out) throws IOException {
        // 첫 번째로 훑어 HANGUL.FNT 가 있는 폴더 (접두사) 를 찾는다
        String prefix = null;
        try (ZipInputStream z = new ZipInputStream(getContentResolver().openInputStream(zip))) {
            for (ZipEntry e; (e = z.getNextEntry()) != null; ) {
                String name = e.getName().replace('\\', '/');
                if (!e.isDirectory() && name.toUpperCase(Locale.ROOT).endsWith("HANGUL.FNT")) {
                    prefix = name.substring(0, name.length() - "HANGUL.FNT".length());
                    if (prefix.isEmpty() || prefix.endsWith("/")) break;
                    prefix = null;
                }
            }
        }
        if (prefix == null) throw new IOException(getString(R.string.import_not_game));
        List<String[]> deferred = new ArrayList<>();  // ORIData 는 나중에
        try (ZipInputStream z = new ZipInputStream(getContentResolver().openInputStream(zip))) {
            for (ZipEntry e; (e = z.getNextEntry()) != null; ) {
                String name = e.getName().replace('\\', '/');
                if (e.isDirectory() || !name.startsWith(prefix) || name.contains("..")) continue;
                String rel = name.substring(prefix.length());
                String dst = target(rel);
                if (dst == null) continue;
                progress(dst);
                if (rel.toUpperCase(Locale.ROOT).startsWith("ORIDATA/")) {
                    File f = new File(out.getParentFile(), "oridata.tmp/" + dst);
                    write(z, f);
                    deferred.add(new String[]{f.getPath(), dst});
                } else {
                    write(z, new File(out, dst));
                }
            }
        }
        for (String[] d : deferred) {
            try (InputStream in = new FileInputStream(d[0])) {
                write(in, new File(out, d[1]));
            }
        }
        deleteTree(new File(out.getParentFile(), "oridata.tmp"));
    }

    // ---- 대조 ----

    private void verify(File dir, List<String> missing, List<String> mismatched) {
        try {
            JSONObject manifest = new JSONObject(readAsset("manifest.json"));
            JSONArray files = manifest.getJSONArray("files");
            Map<String, File> present = new HashMap<>();
            index(dir, "", present);
            for (int k = 0; k < files.length(); ++k) {
                JSONObject f = files.getJSONObject(k);
                String path = f.getString("path");
                File file = present.get(path);
                if (file == null) {
                    missing.add(path);
                } else if (!knownEdition(file, f)) {
                    mismatched.add(path);
                }
            }
        } catch (Exception e) {
            mismatched.add("manifest: " + e.getMessage());
        }
    }

    // 기준 판의 크기·해시, 또는 다른 판("alternates", 예: 2023년 수정판의 PROTOCOS.FNT)과 같은가
    private static boolean knownEdition(File file, JSONObject f) throws Exception {
        String hash = null;
        JSONArray alternates = f.optJSONArray("alternates");
        for (int k = -1; alternates != null ? k < alternates.length() : k < 0; ++k) {
            JSONObject e = k < 0 ? f : alternates.getJSONObject(k);
            if (file.length() != e.getLong("size")) continue;
            if (hash == null) hash = sha256(file);
            if (hash.equals(e.getString("sha256"))) return true;
        }
        return false;
    }

    private static void index(File dir, String prefix, Map<String, File> out) {
        File[] list = dir.listFiles();
        if (list == null) return;
        for (File f : list) {
            String rel = prefix + f.getName().toUpperCase(Locale.ROOT);
            if (f.isDirectory()) index(f, rel + "/", out);
            else out.put(rel, f);
        }
    }

    private String readAsset(String name) throws IOException {
        try (InputStream in = getAssets().open(name)) {
            ByteArrayOutputStream b = new ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            for (int n; (n = in.read(buf)) > 0; ) b.write(buf, 0, n);
            return b.toString("UTF-8");
        }
    }

    private static String sha256(File f) throws Exception {
        MessageDigest md = MessageDigest.getInstance("SHA-256");
        try (InputStream in = new FileInputStream(f)) {
            byte[] buf = new byte[65536];
            for (int n; (n = in.read(buf)) > 0; ) md.update(buf, 0, n);
        }
        StringBuilder s = new StringBuilder();
        for (byte b : md.digest()) s.append(String.format(Locale.ROOT, "%02x", b));
        return s.toString();
    }

    // ---- 파일 ----

    private static void write(InputStream in, File f) throws IOException {
        File parent = f.getParentFile();
        if (parent != null && !parent.isDirectory() && !parent.mkdirs()) throw new IOException("mkdir " + parent);
        try (OutputStream out = new FileOutputStream(f)) {
            byte[] buf = new byte[65536];
            for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
        }
    }

    private static void deleteTree(File f) {
        File[] list = f.listFiles();
        if (list != null) for (File c : list) deleteTree(c);
        //noinspection ResultOfMethodCallIgnored
        f.delete();
    }

    private static String join(List<String> items, int max) {
        StringBuilder s = new StringBuilder();
        for (int k = 0; k < items.size() && k < max; ++k) s.append(items.get(k)).append('\n');
        if (items.size() > max) s.append("… (").append(items.size()).append(")");
        return s.toString();
    }
}
