package com.alvmstudio;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Dialog;
import android.app.ProgressDialog;
import android.app.PendingIntent;
import android.content.Intent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.IntentFilter;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Build;
import android.os.Environment;
import android.os.Handler;
import android.os.Looper;
import android.provider.DocumentsContract;
import android.provider.Settings;
import android.webkit.JavascriptInterface;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceError;
import android.webkit.WebResourceRequest;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.webkit.ValueCallback;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.GridLayout;
import android.widget.EditText;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.LinearLayout;
import android.widget.Toast;

import androidx.documentfile.provider.DocumentFile;
import androidx.webkit.WebViewAssetLoader;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;
import java.util.zip.ZipFile;

public class MainActivity extends Activity {

    private static final int REQUEST_WORKSPACE_TREE = 13;
    private static final int REQUEST_IMPORT_FILE = 14;
    private static final int REQUEST_WEB_FILE_CHOOSER = 15;
    private static final int REQUEST_RUNTIME_UPDATE = 16;
    private static final int REQUEST_EXPORT_AL_PACKAGE = 17;
    private static final int REQUEST_EXPORT_ANDROID_PROJECT = 18;
    private static final int REQUEST_TERMUX_BUILD_TREE = 19;
    private static final int REQUEST_EXPORT_WEBSITE = 20;
    private static final String PREFS = "alvm_workspace";
    private static final String PREF_TREE_URI = "workspace_tree_uri";
    private static final String TERMUX_PREFS = "alvm_termux";
    private static final String PREF_TERMUX_TREE_URI = "termux_build_tree_uri";
    private static final String TERMUX_PACKAGE = "com.termux";
    private static final String TERMUX_PERMISSION = "com.termux.permission.RUN_COMMAND";
    private static final String TERMUX_RUN_COMMAND = "com.termux.RUN_COMMAND";
    private static final String TERMUX_RUN_COMMAND_SERVICE = "com.termux.app.RunCommandService";

    static {
        System.loadLibrary("alvm");
    }

    private WebView webView;
    private WebViewAssetLoader assetLoader;
    private ValueCallback<Uri[]> pendingFileCallback;
    private boolean saveAfterFolderPick = false;
    private boolean openAfterFolderPick = false;
    private CiRuntimeHost ciRuntime;
    private final ExecutorService runtimeUpdateExecutor = Executors.newSingleThreadExecutor();
    private String lastRuntimeUiJson = "";
    private String lastRuntimeVersion = "";

    private DocumentFile workspaceRoot;
    private DocumentFile appFolder;
    private DocumentFile projectsFolder;
    private DocumentFile dataFolder;
    private DocumentFile buildFolder;
    private DocumentFile currentDocument;

    private String currentFileName = "Main.al";
    private String compiledSourceSnapshot = null;
    private String compiledSourceFileName = "";
    private boolean importedRoomArtifact = false;
    private String pendingSource = "";
    private boolean compiled = false;
    private Dialog nativeUiDialog;
    private Game2DView nativeGameView;
    private TextView nativeUiHeading;
    private final Map<String, TextView> nativeUiTextViews = new HashMap<>();
    private final Map<String, Button> nativeUiButtons = new HashMap<>();
    private String nativeUiStructureSignature = "";
    private byte[] pendingAlPackage;
    private String pendingWebsiteHtml;
    private String pendingWebsiteFileName = "website.html";
    private byte[] pendingAndroidProject;
    private boolean buildDirectlyWithTermux = false;
    private DocumentFile pendingTermuxSourceDocument;
    private BroadcastReceiver termuxBuildResultReceiver;
    private boolean termuxBuildReceiverRegistered = false;
    private final Handler gameLoopHandler = new Handler(Looper.getMainLooper());
    private Runnable gameLoopRunnable;
    private String gameLoopCallback = "";
    private int gameLoopFrameRate = 0;
    private boolean gameLoopPaused = false;

    private static native String nativeCompile(String source, String filesDir);
    private static native String nativeDisassemble(String roomPath);

    private String roomPath() {
        return new File(getFilesDir(), "main.room").getAbsolutePath();
    }

    private String sourcePath() {
        return new File(getFilesDir(), "main.al").getAbsolutePath();
    }

    private int dp(float value) {
        return (int) (value * getResources().getDisplayMetrics().density + 0.5f);
    }

    @Override
    public void onCreate(Bundle state) {
        super.onCreate(state);
        ciRuntime = new CiRuntimeHost(this);
        getWindow().setStatusBarColor(Color.rgb(16, 22, 34));
        getWindow().setNavigationBarColor(Color.rgb(9, 13, 21));
        initWorkspaceFolders();
        registerTermuxBuildResultReceiver();

        assetLoader = new WebViewAssetLoader.Builder()
                .addPathHandler("/assets/", new WebViewAssetLoader.AssetsPathHandler(this))
                .build();

        webView = new WebView(this);
        webView.setBackgroundColor(Color.rgb(9, 13, 21));

        WebSettings settings = webView.getSettings();
        settings.setJavaScriptEnabled(true);
        settings.setDomStorageEnabled(true);
        settings.setDatabaseEnabled(true);
        settings.setLoadsImagesAutomatically(true);
        settings.setCacheMode(WebSettings.LOAD_DEFAULT);
        settings.setSupportZoom(false);
        settings.setBuiltInZoomControls(false);
        settings.setDisplayZoomControls(false);
        settings.setMediaPlaybackRequiresUserGesture(true);
        settings.setAllowFileAccess(false);
        settings.setBlockNetworkLoads(true);
        settings.setAllowContentAccess(true);

        webView.addJavascriptInterface(new AndroidBridge(), "Android");
        webView.setWebViewClient(new WebViewClient() {
            @Override
            public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request) {
                Uri uri = request.getUrl();
                boolean localAsset = "https".equalsIgnoreCase(uri.getScheme())
                        && "appassets.androidplatform.net".equalsIgnoreCase(uri.getHost())
                        && uri.getPath() != null && uri.getPath().startsWith("/assets/");
                return !localAsset;
            }

            @Override
            public android.webkit.WebResourceResponse shouldInterceptRequest(
                    WebView view, WebResourceRequest request) {
                return assetLoader.shouldInterceptRequest(request.getUrl());
            }

            @Override
            public void onPageFinished(WebView view, String url) {
                super.onPageFinished(view, url);
                if (url != null && url.startsWith("https://appassets.androidplatform.net/assets/")) installNativeUiHooks();
            }

            @Override
            public void onReceivedError(WebView view, WebResourceRequest request, WebResourceError error) {
                super.onReceivedError(view, request, error);
                if (request.isForMainFrame()) {
                    showOutputInWeb("Cannot load the ALVM Studio interface bundled in this APK.", "ERROR");
                }
            }
        });
        webView.setWebChromeClient(new WebChromeClient() {
            @Override
            public boolean onShowFileChooser(WebView view, ValueCallback<Uri[]> callback,
                                              FileChooserParams params) {
                if (pendingFileCallback != null) pendingFileCallback.onReceiveValue(null);
                pendingFileCallback = callback;
                Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                intent.addCategory(Intent.CATEGORY_OPENABLE);
                intent.setType("*/*");
                intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
                        | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
                try {
                    startActivityForResult(intent, REQUEST_WEB_FILE_CHOOSER);
                    return true;
                } catch (Exception error) {
                    pendingFileCallback = null;
                    return false;
                }
            }
        });

        setContentView(webView);
        webView.loadUrl("https://appassets.androidplatform.net/assets/index.html");
    }

    private void installNativeUiHooks() {
        String script = "(function(){"
                + "if(window.__alvmNativeHooksInstalled)return;"
                + "window.__alvmNativeHooksInstalled=true;"
                + "window.__alvmShowOutput=function(message,status){"
                + "var area=document.querySelector('.console-output');"
                + "if(area){area.replaceChildren();String(message||'(no output)').split('\n').forEach(function(line){"
                + "var row=document.createElement('div');row.textContent=line||' ';"
                + "if(line.indexOf('✕')===0||line.toLowerCase().indexOf('error')>=0)row.className='error-line';"
                + "else if(line.indexOf('✓')===0)row.className='success-line';"
                + "else if(line.indexOf('AL OUTPUT')===0)row.className='program-output';"
                + "area.appendChild(row);});}"
                + "var badge=document.querySelector('.console-title .status');"
                + "if(badge){badge.textContent=status||'READY';badge.className='status'+(status==='SUCCESS'?' success':((status||'').indexOf('ERROR')>=0?' error':''));}"
                + "};"
                + "document.addEventListener('input',function(event){"
                + "if(event.target&&event.target.matches&&event.target.matches('.editor-area textarea')){Android.markSourceEdited();}},true);"
                + "document.addEventListener('click',function(event){"
                + "var button=event.target&&event.target.closest?event.target.closest('button'):null;"
                + "if(!button)return;"
                + "var sourceNode=document.querySelector('.editor-area textarea');"
                + "var source=sourceNode?sourceNode.value:'';"
                + "var fileNode=document.querySelector('.file-item.active span');"
                + "var fileName=fileNode?fileNode.textContent:'Main.al';"
                + "if(button.closest('.file-actions')){"
                + "var label=(button.innerText||button.textContent||'').toLowerCase();"
                + "if(label.indexOf('save')>=0){event.preventDefault();event.stopImmediatePropagation();"
                + "var saved=Android.saveSource(source,fileName);window.__alvmShowOutput(saved,saved.indexOf('error')>=0?'ERROR':'READY');return;}"
                + "if(label.indexOf('open')>=0){event.preventDefault();event.stopImmediatePropagation();Android.openWorkspace();return;}}"
                + "if(button.classList.contains('side-button')){"
                + "var label=(button.innerText||button.textContent||'').toLowerCase();"
                + "if(label.indexOf('new file')>=0){event.preventDefault();event.stopImmediatePropagation();Android.createNewFile();return;}"
                + "if(label.indexOf('open file')>=0){event.preventDefault();event.stopImmediatePropagation();Android.openWorkspace();return;}}"
                + "},true);"
                + "})();";
        webView.evaluateJavascript(script, null);
    }

    private void showOutputInWeb(String message, String status) {
        if (webView == null) return;
        try {
            JSONObject payload = new JSONObject();
            payload.put("message", message == null ? "" : message);
            payload.put("status", status == null ? "READY" : status);
            webView.evaluateJavascript(
                    "(function(p){if(window.__alvmShowOutput)window.__alvmShowOutput(p.message,p.status);})("
                            + payload.toString() + ");", null);
        } catch (Exception ignored) { }
    }

    private void loadAlIntoWebApp(String source, String name) {
        if (webView == null) return;
        try {
            JSONObject payload = new JSONObject();
            payload.put("source", source);
            payload.put("name", name);
            webView.evaluateJavascript(
                    "(function(p){var input=document.querySelector('input[type=file]');"
                            + "if(!input||!window.DataTransfer||!window.File)return;"
                            + "var transfer=new DataTransfer();"
                            + "transfer.items.add(new File([p.source],p.name,{type:'text/plain'}));"
                            + "input.files=transfer.files;input.dispatchEvent(new Event('change',{bubbles:true}));"
                            + "})((" + payload.toString() + "));", null);
        } catch (Exception error) {
            showOutputInWeb("Could not load file into editor: " + error.getMessage(), "ERROR");
        }
    }

    private String normalizeForNativeAl(String source) {
        // Preserve case-sensitive identifiers exactly as the programmer wrote them.
        // The native parser accepts class/room/Room as program containers and
        // lowercase string as AL's scalar string type.
        return source == null ? "" : source;
    }

    private String compileNative(String source, String fileName) {
        currentFileName = normalizeAlFileName(fileName);
        pendingSource = source;
        saveInternal(source);
        compiled = false;
        compiledSourceSnapshot = null;
        compiledSourceFileName = "";
        importedRoomArtifact = false;
        String result = nativeCompile(normalizeForNativeAl(source), getFilesDir().getAbsolutePath());
        compiled = result != null && result.startsWith("Compiled ");
        if (!compiled) {
            clearNativeProgramUi();
            return "✕ " + result;
        }
        compiledSourceSnapshot = source == null ? "" : source;
        compiledSourceFileName = currentFileName;

        if (initWorkspaceFolders()) {
            saveProjectSourceNow(source);
            saveBuildFile();
        }
        return "✓ AL compilation successful\n" + result
                + (initWorkspaceFolders() ? "\nSaved: Projects/" + currentFileName
                + "\nBytecode: Build/" + buildFileName()
                : "\nChoose FILE MANAGER and allow a folder to save files permanently.");
    }

    private void buildAlPackageFromSource(String source, String appName) {
        try {
            String compileResult = compileNative(source == null ? "" : source, "Main.al");
            if (!compiled) {
                showOutputInWeb(compileResult, "COMPILE ERROR");
                return;
            }

            File roomFile = new File(roomPath());
            if (!roomFile.isFile() || roomFile.length() < 8 || roomFile.length() > 64L * 1024L * 1024L) {
                throw new IllegalStateException("Compiler did not produce a valid-size .room module.");
            }
            byte[] roomBytes = new byte[(int) roomFile.length()];
            try (FileInputStream input = new FileInputStream(roomFile)) {
                int offset = 0;
                while (offset < roomBytes.length) {
                    int count = input.read(roomBytes, offset, roomBytes.length - offset);
                    if (count < 0) throw new IllegalStateException("Truncated .room module.");
                    offset += count;
                }
            }
            if (roomBytes[0] != 'A' || roomBytes[1] != 'L' || roomBytes[2] != 'R' || roomBytes[3] != 'M') {
                throw new IllegalStateException("Compiler output has an invalid .room header.");
            }
            long roomVersion = ((long) roomBytes[4] & 255L)
                    | (((long) roomBytes[5] & 255L) << 8)
                    | (((long) roomBytes[6] & 255L) << 16)
                    | (((long) roomBytes[7] & 255L) << 24);
            if (roomVersion != 10L) {
                throw new IllegalStateException("Expected .room v10, got v" + roomVersion);
            }

            String packageName = appName == null ? "" : appName.trim();
            packageName = packageName.replaceAll("(?i)\\.al$", "");
            if (packageName.isEmpty()) packageName = "ALApp";
            if (packageName.length() > 80) packageName = packageName.substring(0, 80);
            String outputName = packageName.replaceAll("[^A-Za-z0-9._-]", "_");
            if (outputName.isEmpty() || outputName.equals(".") || outputName.equals("..")) outputName = "ALApp";

            JSONObject manifest = new JSONObject();
            manifest.put("format", "ALPK");
            manifest.put("formatVersion", 1);
            manifest.put("name", packageName);
            manifest.put("appVersion", "1.0.0");
            manifest.put("entry", "modules/main.room");
            manifest.put("roomFormat", 10);
            manifest.put("modules", new JSONArray().put("modules/main.room"));
            manifest.put("assets", new JSONArray());
            manifest.put("libraries", new JSONArray());
            manifest.put("dependencies", new JSONArray());

            ByteArrayOutputStream packageBytes = new ByteArrayOutputStream();
            try (ZipOutputStream zip = new ZipOutputStream(packageBytes)) {
                zip.putNextEntry(new ZipEntry("manifest.json"));
                zip.write(manifest.toString(2).getBytes(StandardCharsets.UTF_8));
                zip.closeEntry();
                zip.putNextEntry(new ZipEntry("modules/main.room"));
                zip.write(roomBytes);
                zip.closeEntry();
                zip.finish();
            }
            pendingAlPackage = packageBytes.toByteArray();

            Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
            intent.addCategory(Intent.CATEGORY_OPENABLE);
            intent.setType("application/zip");
            intent.putExtra(Intent.EXTRA_TITLE, outputName + ".AL");
            showOutputInWeb("✓ Compiled and packaged " + packageName + ".AL. Choose where to save it.", "READY");
            startActivityForResult(intent, REQUEST_EXPORT_AL_PACKAGE);
        } catch (Exception error) {
            pendingAlPackage = null;
            showOutputInWeb("✕ .AL package error: " + error.getMessage(), "ERROR");
        }
    }

    private void beginWebsiteExport(String html, String requestedName) {
        if (html == null || html.trim().isEmpty()) {
            showOutputInWeb("✕ Website export failed: the generated HTML is empty.", "ERROR");
            return;
        }
        if (html.length() > 12 * 1024 * 1024) {
            showOutputInWeb("✕ Website export failed: the HTML file is larger than the 12 MB safety limit.", "ERROR");
            return;
        }

        String safeName = requestedName == null ? "website" : requestedName.trim();
        safeName = safeName.replaceAll("[\\\\/:*?\\\"<>|]", "-");
        safeName = safeName.replaceAll("\\.(?i)html?$", "");
        safeName = safeName.replaceAll("[. ]+$", "");
        if (safeName.isEmpty()) safeName = "website";
        if (safeName.length() > 72) safeName = safeName.substring(0, 72);
        pendingWebsiteHtml = html;
        pendingWebsiteFileName = safeName + ".html";

        Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("text/html");
        intent.putExtra(Intent.EXTRA_TITLE, pendingWebsiteFileName);
        try {
            showOutputInWeb("Choose Downloads or another folder to save " + pendingWebsiteFileName + ".", "READY");
            startActivityForResult(intent, REQUEST_EXPORT_WEBSITE);
        } catch (Exception error) {
            pendingWebsiteHtml = null;
            showOutputInWeb("✕ Could not open Android's save dialog: " + error.getMessage(), "ERROR");
        }
    }

    private void clearNativeProgramUi() {
        lastRuntimeUiJson = "{\"title\":\"AL Application\",\"visible\":false,\"elements\":[]}";
        runOnUiThread(() -> {
            stopGameLoop();
            if (nativeUiDialog != null && nativeUiDialog.isShowing()) {
                nativeUiDialog.dismiss();
            }
            nativeUiDialog = null;
        });
    }

    private void hideNativeProgramUi() {
        runOnUiThread(() -> {
            stopGameLoop();
            if (nativeUiDialog != null && nativeUiDialog.isShowing()) {
                nativeUiDialog.dismiss();
            }
            nativeUiDialog = null;
        });
    }

    private String runCiRuntime(String entryName, String eventValue) {
        return runCiRuntime(entryName, eventValue, true);
    }

    private String runCiRuntime(String entryName, String eventValue, boolean renderNativeUi) {
        return runCiRuntime(entryName, eventValue, renderNativeUi, false);
    }

    private String runCiRuntime(String entryName, String eventValue,
                                boolean renderNativeUi, boolean keepExistingNativeUi) {
        if (ciRuntime == null) ciRuntime = new CiRuntimeHost(this);
        JSONObject result = ciRuntime.run(roomPath(), entryName, eventValue);
        lastRuntimeVersion = result.optString("runtimeVersion", lastRuntimeVersion);
        JSONObject ui = result.optJSONObject("ui");
        boolean runtimeOk = result.optBoolean("ok", false);
        lastRuntimeUiJson = !runtimeOk || ui == null
                ? "{\"title\":\"AL Application\",\"visible\":false,\"elements\":[]}"
                : ui.toString();
        if (renderNativeUi && runtimeOk) publishNativeUi();
        else if (!keepExistingNativeUi && renderNativeUi) hideNativeProgramUi();
        else if (!keepExistingNativeUi && !renderNativeUi) hideNativeProgramUi();
        if (!runtimeOk) {
            return "✕ " + result.optString("error", "CI Runtime execution failed.");
        }
        return result.optString("output", "");
    }

    /**
     * A single compile/verify/execute path for Play and Execute .room.
     * Changed editor source is fully compiled before the VM is allowed to run.
     * A successfully imported .room remains runnable until the editor is changed.
     */
    private String executeCurrentProgram(String source, String fileName, boolean showAppUi) {
        String sourceText = source == null ? "" : source;
        if (!importedRoomArtifact) {
            String normalizedName = normalizeAlFileName(fileName);
            File room = new File(roomPath());
            boolean currentArtifact = compiled
                    && room.isFile()
                    && compiledSourceSnapshot != null
                    && normalizedName.equals(compiledSourceFileName)
                    && sourceText.equals(compiledSourceSnapshot);
            if (!currentArtifact) {
                String compileResult = compileNative(sourceText, fileName);
                if (!compiled) return compileResult;
            }
        }
        return executeCompiledRoom(showAppUi);
    }

    /** Both buttons execute the same verified .room through the Rust CI Runtime. */
    private String executeCompiledRoom(boolean showAppUi) {
        File room = new File(roomPath());
        if (!room.isFile() || room.length() < 8) {
            return "✕ No valid compiled .room file is loaded.";
        }
        String output = runCiRuntime("main", "", showAppUi);
        if (output.startsWith("✕ ")) return output;
        return "✓ Program completed in CI Runtime v" + lastRuntimeVersion + ".\n\n"
                + (output.trim().isEmpty()
                ? "(program produced no console output)"
                : "AL OUTPUT  " + output.trim().replace("\n", "\nAL OUTPUT  "));
    }

    private String runNative(String source, String fileName) {
        return executeCurrentProgram(source, fileName, true);
    }

    private String executeNativeRoom(String source, String fileName) {
        return executeCurrentProgram(source, fileName, false);
    }

    private String normalizeAlFileName(String name) {
        if (name == null || name.trim().isEmpty()) return "Main.al";
        String clean = name.trim();
        if (!clean.toLowerCase().endsWith(".al")) clean = clean.replaceFirst("(?i)\\.room$", "") + ".al";
        return clean;
    }

    private String buildFileName() {
        return currentFileName.replaceFirst("(?i)\\.al$", "") + ".room";
    }

    private void saveInternal(String source) {
        try (FileOutputStream output = new FileOutputStream(sourcePath())) {
            output.write(source.getBytes(StandardCharsets.UTF_8));
        } catch (Exception ignored) { }
    }

    // The user chooses the workspace folder once. Access is persisted by Android's Storage Access Framework.
    private void requestWorkspaceFolder() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
                | Intent.FLAG_GRANT_WRITE_URI_PERMISSION
                | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        startActivityForResult(intent, REQUEST_WORKSPACE_TREE);
    }

    private boolean initWorkspaceFolders() {
        SharedPreferences prefs = getSharedPreferences(PREFS, MODE_PRIVATE);
        String savedUri = prefs.getString(PREF_TREE_URI, null);
        if (savedUri == null) return false;
        try {
            Uri uri = Uri.parse(savedUri);
            workspaceRoot = DocumentFile.fromTreeUri(this, uri);
            if (workspaceRoot == null || !workspaceRoot.canRead() || !workspaceRoot.canWrite()) {
                clearWorkspaceReferences();
                return false;
            }
            appFolder = findOrCreateDirectory(workspaceRoot, "ALVM Studio");
            projectsFolder = findOrCreateDirectory(appFolder, "Projects");
            dataFolder = findOrCreateDirectory(appFolder, "Data");
            buildFolder = findOrCreateDirectory(appFolder, "Build");
            if (appFolder == null || projectsFolder == null || dataFolder == null || buildFolder == null) {
                clearWorkspaceReferences();
                return false;
            }
            return true;
        } catch (Exception error) {
            clearWorkspaceReferences();
            return false;
        }
    }

    private void clearWorkspaceReferences() {
        workspaceRoot = null;
        appFolder = null;
        projectsFolder = null;
        dataFolder = null;
        buildFolder = null;
    }

    private DocumentFile findOrCreateBuildDirectory(DocumentFile parent, String name) {
        if (parent == null) return null;
        DocumentFile directory = parent.findFile(name);
        if (directory == null) directory = parent.createDirectory(name);
        return directory != null && directory.isDirectory() ? directory : null;
    }

    private void openFileManager() {
        if (!initWorkspaceFolders()) {
            openAfterFolderPick = true;
            showOutputInWeb("Choose a storage folder. Android will ask you to allow ALVM Studio access.", "READY");
            requestWorkspaceFolder();
            return;
        }

        List<DocumentFile> files = new ArrayList<>();
        List<String> labels = new ArrayList<>();
        addFilesFromFolder(projectsFolder, "Projects", files, labels, ".al");
        addFilesFromFolder(buildFolder, "Build", files, labels, ".room");

        String[] options = new String[files.size()];
        for (int i = 0; i < files.size(); i++) options[i] = labels.get(i);
        AlertDialog.Builder dialog = new AlertDialog.Builder(this)
                .setTitle("ALVM Studio  /  Multi-file Manager")
                .setPositiveButton("SELECT MULTIPLE", (d, which) -> showBulkFileManager())
                .setNeutralButton("IMPORT FILE", (d, which) -> importExternalFile())
                .setNegativeButton("NEW .AL FILE", (d, which) -> createNewFile());
        if (options.length > 0) {
            DocumentFile[] fileArray = files.toArray(new DocumentFile[0]);
            dialog.setItems(options, (d, which) -> showWorkspaceFileActions(fileArray[which]));
        } else {
            dialog.setMessage("Workspace is ready.\n\nProjects  /  multiple .al source files\nBuild  /  .room bytecode\nData  /  workspace.json\n\nCreate, import, rename, open or delete files here.");
        }
        dialog.show();
    }

    private void showWorkspaceFileActions(DocumentFile file) {
        if (file == null || file.getName() == null) return;
        String name = file.getName();
        boolean isAl = name.toLowerCase().endsWith(".al");
        String[] actions = isAl
                ? new String[]{"OPEN IN EDITOR", "RENAME FILE", "DELETE FILE", "CONVERT TO APK"}
                : new String[]{"OPEN BYTECODE", "RENAME FILE", "DELETE FILE"};
        new AlertDialog.Builder(this)
                .setTitle(name)
                .setItems(actions, (dialog, which) -> {
                    if (which == 0) {
                        openWorkspaceFile(file);
                    } else if (which == 1) {
                        renameWorkspaceFile(file);
                    } else if (which == 2) {
                        confirmDeleteWorkspaceFile(file);
                    } else if (which == 3 && isAl) {
                        showApkConversionDialog(file);
                    }
                })
                .setNegativeButton("BACK", (dialog, which) -> openFileManager())
                .show();
    }

    private void showBulkFileManager() {
        if (!initWorkspaceFolders()) return;
        List<DocumentFile> files = new ArrayList<>();
        List<String> labels = new ArrayList<>();
        addFilesFromFolder(projectsFolder, "Projects", files, labels, ".al");
        addFilesFromFolder(buildFolder, "Build", files, labels, ".room");
        if (files.isEmpty()) {
            showOutputInWeb("No workspace files to manage.", "READY");
            return;
        }

        DocumentFile[] fileArray = files.toArray(new DocumentFile[0]);
        String[] options = labels.toArray(new String[0]);
        boolean[] selected = new boolean[options.length];
        new AlertDialog.Builder(this)
                .setTitle("Select multiple files")
                .setMultiChoiceItems(options, selected, (dialog, which, checked) -> selected[which] = checked)
                .setPositiveButton("DELETE SELECTED", (dialog, which) -> {
                    int deleted = 0;
                    int failed = 0;
                    boolean deletedCurrent = false;
                    for (int i = 0; i < fileArray.length; i++) {
                        if (selected[i]) {
                            if (currentDocument != null && currentDocument.getUri().equals(fileArray[i].getUri())) {
                                deletedCurrent = true;
                            }
                            if (fileArray[i].delete()) deleted++;
                            else failed++;
                        }
                    }
                    if (deletedCurrent) {
                        currentDocument = null;
                        currentFileName = "Main.al";
                        compiled = false;
                        compiledSourceSnapshot = null;
                        compiledSourceFileName = "";
                        importedRoomArtifact = false;
                        loadAlIntoWebApp("", currentFileName);
                    }
                    if (failed == 0) {
                        showOutputInWeb("Deleted " + deleted + " selected file(s).", "SUCCESS");
                    } else {
                        showOutputInWeb("Deleted " + deleted + " file(s); could not delete " + failed + ".", "ERROR");
                    }
                })
                .setNeutralButton("DONE", null)
                .show();
    }

    private void renameWorkspaceFile(DocumentFile file) {
        if (file == null || file.getName() == null) return;
        String oldName = file.getName();
        EditText nameInput = new EditText(this);
        nameInput.setSingleLine(true);
        nameInput.setText(oldName);
        nameInput.setSelection(oldName.lastIndexOf('.') > 0 ? oldName.lastIndexOf('.') : oldName.length());
        LinearLayout wrapper = new LinearLayout(this);
        wrapper.setPadding(dp(18), dp(4), dp(18), 0);
        wrapper.addView(nameInput);
        new AlertDialog.Builder(this)
                .setTitle("Rename workspace file")
                .setView(wrapper)
                .setPositiveButton("RENAME", (dialog, which) -> {
                    String requested = nameInput.getText().toString().trim();
                    if (requested.isEmpty() || requested.indexOf('/') >= 0 || requested.indexOf((char) 92) >= 0) {
                        showOutputInWeb("Use a file name without folders or path separators.", "ERROR");
                        return;
                    }
                    boolean alFile = oldName.toLowerCase().endsWith(".al");
                    boolean roomFile = oldName.toLowerCase().endsWith(".room");
                    String extension = alFile ? ".al" : roomFile ? ".room" : "";
                    if (extension.isEmpty()) {
                        showOutputInWeb("Only .al and .room workspace files can be renamed here.", "ERROR");
                        return;
                    }
                    if (!requested.toLowerCase().endsWith(extension)) {
                        int dot = requested.lastIndexOf('.');
                        if (dot > 0) requested = requested.substring(0, dot);
                        requested += extension;
                    }
                    String newName = requested;
                    DocumentFile parent = alFile ? projectsFolder : buildFolder;
                    if (parent == null) {
                        showOutputInWeb("Workspace folder is not available.", "ERROR");
                        return;
                    }
                    DocumentFile existing = parent.findFile(newName);
                    if (existing != null && !oldName.equals(newName)) {
                        showOutputInWeb("A file with that name already exists: " + newName, "ERROR");
                        return;
                    }
                    boolean wasCurrent = currentDocument != null
                            && currentDocument.getUri().equals(file.getUri());
                    if (!file.renameTo(newName)) {
                        showOutputInWeb("Could not rename " + oldName + ".", "ERROR");
                        return;
                    }
                    if (wasCurrent) {
                        currentDocument = parent.findFile(newName);
                        if (alFile) currentFileName = newName;
                        compiled = false;
                        compiledSourceSnapshot = null;
                        compiledSourceFileName = "";
                        importedRoomArtifact = false;
                        writeWorkspaceData();
                    }
                    showOutputInWeb("Renamed " + oldName + " to " + newName + ".", "SUCCESS");
                })
                .setNegativeButton("CANCEL", null)
                .show();
    }

    private void confirmDeleteWorkspaceFile(DocumentFile file) {
        if (file == null || file.getName() == null) return;
        String name = file.getName();
        new AlertDialog.Builder(this)
                .setTitle("Delete " + name + "?")
                .setMessage("This removes the selected file from the ALVM Studio workspace.")
                .setPositiveButton("DELETE", (dialog, which) -> {
                    boolean wasCurrent = currentDocument != null
                            && currentDocument.getUri().equals(file.getUri());
                    if (!file.delete()) {
                        showOutputInWeb("Could not delete " + name + ".", "ERROR");
                        return;
                    }
                    if (wasCurrent) {
                        currentDocument = null;
                        currentFileName = "Main.al";
                        compiled = false;
                        compiledSourceSnapshot = null;
                        compiledSourceFileName = "";
                        importedRoomArtifact = false;
                        loadAlIntoWebApp("", currentFileName);
                    }
                    showOutputInWeb("Deleted " + name + ".", "SUCCESS");
                })
                .setNegativeButton("CANCEL", null)
                .show();
    }

    private void registerTermuxBuildResultReceiver() {
        termuxBuildResultReceiver = new BroadcastReceiver() {
            @Override
            public void onReceive(Context context, Intent intent) {
                consumeTermuxBuildResult();
            }
        };
        IntentFilter filter = new IntentFilter(TermuxBuildResultService.ACTION_BUILD_FINISHED);
        if (Build.VERSION.SDK_INT >= 33) {
            registerReceiver(termuxBuildResultReceiver, filter, Context.RECEIVER_NOT_EXPORTED);
        } else {
            registerReceiver(termuxBuildResultReceiver, filter);
        }
        termuxBuildReceiverRegistered = true;
    }

    private boolean isTermuxInstalled() {
        try {
            getPackageManager().getPackageInfo(TERMUX_PACKAGE, 0);
            return true;
        } catch (Exception ignored) {
            return false;
        }
    }

    private boolean hasTermuxRunPermission() {
        return Build.VERSION.SDK_INT < 23
                || checkSelfPermission(TERMUX_PERMISSION) == android.content.pm.PackageManager.PERMISSION_GRANTED;
    }

    private boolean isTermuxVersionSupported() {
        try {
            String version = getPackageManager().getPackageInfo(TERMUX_PACKAGE, 0).versionName;
            if (version == null) return false;
            String[] parts = version.split("[^0-9]+");
            int major = parts.length > 0 && !parts[0].isEmpty() ? Integer.parseInt(parts[0]) : 0;
            int minor = parts.length > 1 && !parts[1].isEmpty() ? Integer.parseInt(parts[1]) : 0;
            return major > 0 || minor >= 109;
        } catch (Exception error) {
            return false;
        }
    }

    private void showTermuxSetupGuidance(String reason) {
        String message = (reason == null || reason.trim().isEmpty() ? "" : reason + "\n\n")
                + "1. Install the current Termux app from its official F-Droid or GitHub release.\n"
                + "2. Open Termux and run:\n"
                + "termux-setup-storage\n"
                + "Allow Termux shared storage in Android Settings > Apps > Termux > Permissions > Files and media; on Android 11+ enable All files access if required.\n"
                + "mkdir -p ~/.termux\n"
                + "if grep -q '^allow-external-apps=' ~/.termux/termux.properties; then sed -i 's/^allow-external-apps=.*/allow-external-apps=true/' ~/.termux/termux.properties; else echo 'allow-external-apps=true' >> ~/.termux/termux.properties; fi\n"
                + "termux-reload-settings\n\n"
                + "3. Open Android Settings > Apps > ALVM Studio > Permissions > Additional permissions, "
                + "then allow 'Run commands in Termux environment'.\n"
                + "4. Return to ALVM Studio and choose PREPARE TERMUX BUILD TOOLS.\n"
                + "5. If Android kills a long build, set Termux battery usage to Unrestricted / Don't optimise in Android Settings.\n\n"
                + "Security: allow-external-apps lets approved apps run commands inside Termux. Grant ALVM Studio "
                + "the Termux permission only when you trust this installation.";
        new AlertDialog.Builder(this)
                .setTitle("Termux setup required")
                .setMessage(message)
                .setPositiveButton("OPEN TERMUX", (dialog, which) -> {
                    Intent launch = getPackageManager().getLaunchIntentForPackage(TERMUX_PACKAGE);
                    if (launch != null) startActivity(launch);
                    else openTermuxDownloadPage();
                })
                .setNeutralButton("ALVM APP PERMISSIONS", (dialog, which) -> {
                    Intent settings = new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                            Uri.parse("package:" + getPackageName()));
                    startActivity(settings);
                })
                .setNegativeButton("CANCEL", null)
                .show();
    }

    private void openTermuxDownloadPage() {
        try {
            startActivity(new Intent(Intent.ACTION_VIEW,
                    Uri.parse("https://github.com/termux/termux-app/releases")));
        } catch (Exception error) {
            showOutputInWeb("Open the official Termux releases page in your browser.", "READY");
        }
    }

    private boolean ensureTermuxAccess() {
        if (!isTermuxInstalled()) {
            showTermuxSetupGuidance("Termux is not installed.");
            return false;
        }
        if (!isTermuxVersionSupported()) {
            showTermuxSetupGuidance("Termux 0.109 or newer is required for reliable build-result callbacks. Update Termux first.");
            return false;
        }
        if (!hasTermuxRunPermission()) {
            showTermuxSetupGuidance("ALVM Studio has not been granted the Termux Run Command permission.");
            return false;
        }
        return true;
    }

    private void runTermuxToolchainSetup() {
        if (!ensureTermuxAccess()) return;
        try (InputStream input = getAssets().open("alvm-termux-setup.sh")) {
            String script = new String(readAll(input), StandardCharsets.UTF_8);
            Intent command = new Intent(TERMUX_RUN_COMMAND);
            command.setClassName(TERMUX_PACKAGE, TERMUX_RUN_COMMAND_SERVICE);
            command.setAction(TERMUX_RUN_COMMAND);
            command.putExtra("com.termux.RUN_COMMAND_PATH", "$PREFIX/bin/bash");
            command.putExtra("com.termux.RUN_COMMAND_ARGUMENTS", new String[]{"-s"});
            command.putExtra("com.termux.RUN_COMMAND_WORKDIR", "$HOME");
            command.putExtra("com.termux.RUN_COMMAND_BACKGROUND", false);
            command.putExtra("com.termux.RUN_COMMAND_STDIN", script);
            command.putExtra("com.termux.RUN_COMMAND_COMMAND_LABEL", "ALVM Android build tools setup");
            command.putExtra("com.termux.RUN_COMMAND_COMMAND_DESCRIPTION",
                    "Installs the Java and Android SDK packaging toolchain required by ALVM Studio.");
            startService(command);
            showOutputInWeb("✓ Termux setup command sent. Complete the tool installation in the Termux session, then return to ALVM Studio.", "BUILDING");
        } catch (Exception error) {
            showOutputInWeb("✕ Could not start Termux setup: " + error.getMessage(), "ERROR");
        }
    }

    private void startOnDeviceApkBuild(DocumentFile file) {
        if (file == null || file.getName() == null) return;
        if (!ensureTermuxAccess()) return;

        String savedTree = getSharedPreferences(TERMUX_PREFS, MODE_PRIVATE)
                .getString(PREF_TERMUX_TREE_URI, "");
        if (savedTree.isEmpty()) {
            requestTermuxBuildFolder(file);
            return;
        }
        Uri treeUri = Uri.parse(savedTree);
        String sharedPath = primarySharedStoragePath(treeUri);
        DocumentFile selectedRoot = DocumentFile.fromTreeUri(this, treeUri);
        if (sharedPath == null || selectedRoot == null || !selectedRoot.canWrite()) {
            getSharedPreferences(TERMUX_PREFS, MODE_PRIVATE).edit()
                    .remove(PREF_TERMUX_TREE_URI).apply();
            requestTermuxBuildFolder(file);
            return;
        }
        buildDirectlyWithTermux = true;
        exportWorkspaceAndroidProject(file);
    }

    private void requestTermuxBuildFolder(DocumentFile file) {
        pendingTermuxSourceDocument = file;
        Intent picker = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        picker.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
                | Intent.FLAG_GRANT_WRITE_URI_PERMISSION
                | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        try {
            startActivityForResult(picker, REQUEST_TERMUX_BUILD_TREE);
        } catch (Exception error) {
            pendingTermuxSourceDocument = null;
            showOutputInWeb("✕ Could not open the shared-storage folder picker: " + error.getMessage(), "ERROR");
        }
    }

    private String primarySharedStoragePath(Uri treeUri) {
        try {
            if (treeUri == null || !"com.android.externalstorage.documents".equals(treeUri.getAuthority())) {
                return null;
            }
            String documentId = DocumentsContract.getTreeDocumentId(treeUri);
            if (documentId == null || !documentId.startsWith("primary:")) return null;
            String relative = documentId.substring("primary:".length()).replace('\\', '/');
            String[] segments = relative.split("/");
            for (String segment : segments) {
                if ("..".equals(segment) || ".".equals(segment)) return null;
            }
            String root = Environment.getExternalStorageDirectory().getAbsolutePath();
            return relative.isEmpty() ? root : new File(root, relative).getAbsolutePath();
        } catch (Exception error) {
            return null;
        }
    }

    private DocumentFile findOrCreateDirectory(DocumentFile parent, String name) {
        if (parent == null || !parent.isDirectory()) {
            throw new IllegalStateException("The selected output folder is unavailable.");
        }
        DocumentFile child = parent.findFile(name);
        if (child != null && child.isDirectory()) return child;
        if (child != null && !child.delete()) {
            throw new IllegalStateException("Could not replace a file named " + name + ".");
        }
        DocumentFile created = parent.createDirectory(name);
        if (created == null) throw new IllegalStateException("Could not create folder " + name + ".");
        return created;
    }

    private DocumentFile writeTermuxBuildFile(DocumentFile folder, String name,
                                               String mimeType, byte[] bytes) throws Exception {
        DocumentFile existing = folder.findFile(name);
        if (existing != null && !existing.delete()) {
            throw new IllegalStateException("Could not replace " + name + ".");
        }
        DocumentFile created = folder.createFile(mimeType, name);
        if (created == null) throw new IllegalStateException("Could not create " + name + ".");
        try (OutputStream output = getContentResolver().openOutputStream(created.getUri(), "wt")) {
            if (output == null) throw new IllegalStateException("Could not write " + name + ".");
            output.write(bytes);
            output.flush();
        }
        return created;
    }

    private String sha256Hex(byte[] bytes) throws Exception {
        byte[] digest = MessageDigest.getInstance("SHA-256").digest(bytes);
        StringBuilder result = new StringBuilder(digest.length * 2);
        for (byte value : digest) result.append(String.format(java.util.Locale.ROOT, "%02x", value & 0xff));
        return result.toString();
    }

    private String safeBuildName(String value) {
        String result = value == null ? "" : value.replaceFirst("(?i)\\.al$", "")
                .replaceAll("[^A-Za-z0-9._-]", "_");
        if (result.isEmpty() || ".".equals(result) || "..".equals(result)) return "ALVMApp";
        if (result.length() > 64) result = result.substring(0, 64);
        return result;
    }

    private void saveAndroidProjectAndLaunchTermux(byte[] projectBytes, String sourceName, String abi) {
        try {
            String savedTree = getSharedPreferences(TERMUX_PREFS, MODE_PRIVATE)
                    .getString(PREF_TERMUX_TREE_URI, "");
            if (savedTree.isEmpty()) throw new IllegalStateException("Select a shared-storage output folder first.");
            Uri treeUri = Uri.parse(savedTree);
            String sharedPath = primarySharedStoragePath(treeUri);
            if (sharedPath == null) throw new IllegalStateException("The Termux shared-storage folder permission expired. Choose the output folder again.");
            DocumentFile root = DocumentFile.fromTreeUri(this, treeUri);
            if (root == null || !root.canWrite()) throw new IllegalStateException("Cannot write to the selected shared-storage folder.");

            DocumentFile buildFolder = findOrCreateBuildDirectory(root, "ALVMBuild");
            findOrCreateBuildDirectory(buildFolder, "output");
            String baseName = safeBuildName(sourceName);
            String zipName = baseName + "-Android-Project.zip";
            String apkName = baseName + "-debug.apk";

            writeTermuxBuildFile(buildFolder, zipName, "application/zip", projectBytes);

            String buildPath = new File(sharedPath, "ALVMBuild").getAbsolutePath();
            String outputPath = new File(buildPath, "output").getAbsolutePath();
            String zipPath = new File(buildPath, zipName).getAbsolutePath();

            String projectSha256 = sha256Hex(projectBytes);
            startTermuxGradleBuild(zipPath, outputPath, apkName, projectSha256);
            showOutputInWeb("✓ AL source compiled to .room v10 for " + abi
                    + ". Termux is assembling the Android APK. The output will be saved to "
                    + outputPath + "/" + apkName + ".", "BUILDING");
        } catch (Exception error) {
            showOutputInWeb("✕ Could not prepare the on-device APK build: " + error.getMessage(), "BUILD ERROR");
        }
    }

    private void startTermuxGradleBuild(String zipPath, String outputPath,
                                        String apkName, String projectSha256) {
        int requestCode = (int) (System.nanoTime() & 0x7fffffffL);
        Intent resultIntent = new Intent(this, TermuxBuildResultService.class);
        resultIntent.setData(Uri.parse("alvm://termux-build/" + requestCode));
        resultIntent.putExtra(TermuxBuildResultService.EXTRA_APK_NAME, apkName);
        int pendingFlags = PendingIntent.FLAG_ONE_SHOT;
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) pendingFlags |= PendingIntent.FLAG_MUTABLE;
        PendingIntent resultPendingIntent = PendingIntent.getService(
                this, requestCode, resultIntent, pendingFlags);

        try (InputStream input = getAssets().open("alvm-termux-build.sh")) {
            String script = new String(readAll(input), StandardCharsets.UTF_8);
            Intent command = new Intent(TERMUX_RUN_COMMAND);
            command.setClassName(TERMUX_PACKAGE, TERMUX_RUN_COMMAND_SERVICE);
            command.setAction(TERMUX_RUN_COMMAND);
            command.putExtra("com.termux.RUN_COMMAND_PATH", "$PREFIX/bin/bash");
            command.putExtra("com.termux.RUN_COMMAND_ARGUMENTS",
                    new String[]{"-s", zipPath, outputPath, apkName, projectSha256});
            command.putExtra("com.termux.RUN_COMMAND_WORKDIR", "$HOME");
            command.putExtra("com.termux.RUN_COMMAND_BACKGROUND", true);
            command.putExtra("com.termux.RUN_COMMAND_STDIN", script);
            command.putExtra("com.termux.RUN_COMMAND_PENDING_INTENT", resultPendingIntent);
            command.putExtra("com.termux.RUN_COMMAND_COMMAND_LABEL", "Build " + apkName);
            command.putExtra("com.termux.RUN_COMMAND_COMMAND_DESCRIPTION",
                    "Compiles the AL Android Player project with Gradle 8.9 on this phone.");
            startService(command);
        } catch (Exception error) {
            throw new IllegalStateException("Termux could not start the Gradle build. "
                    + "Check Run Command permission and allow-external-apps in Termux. " + error.getMessage(), error);
        }
    }

    private void consumeTermuxBuildResult() {
        android.content.SharedPreferences preferences =
                getSharedPreferences(TermuxBuildResultService.PREFS, MODE_PRIVATE);
        if (!preferences.getBoolean("result_pending", false)) return;

        int exitCode = preferences.getInt("exit_code", -1);
        int termuxError = preferences.getInt("termux_error", Activity.RESULT_CANCELED);
        String stdout = preferences.getString("stdout", "");
        String stderr = preferences.getString("stderr", "");
        String errorMessage = preferences.getString("error_message", "");
        String apkName = preferences.getString("apk_name", "");
        preferences.edit().putBoolean("result_pending", false).apply();

        boolean success = exitCode == 0 && termuxError == Activity.RESULT_OK;
        if (success) {
            String outputPath = "ALVMBuild/output/" + apkName;
            showOutputInWeb("✓ Android APK build completed.\nSaved: " + outputPath
                    + (stdout.isEmpty() ? "" : "\n\n" + stdout), "SUCCESS");
            new AlertDialog.Builder(this)
                    .setTitle("APK build completed")
                    .setMessage("Installable debug APK created.\n\nLocation: "
                            + outputPath + (stderr.isEmpty() ? "" : "\n\nBuild warnings:\n" + stderr))
                    .setPositiveButton("INSTALL APK", (dialog, which) -> installTermuxBuiltApk(apkName))
                    .setNegativeButton("CLOSE", null)
                    .show();
        } else {
            String detail = (errorMessage.isEmpty() ? "" : errorMessage + "\n")
                    + (stderr.isEmpty() ? "" : stderr + "\n")
                    + (stdout.isEmpty() ? "" : stdout);
            if (detail.trim().isEmpty()) detail = "Termux exit code: " + exitCode;
            showOutputInWeb("✕ On-device APK build failed.\n" + detail, "BUILD ERROR");
            new AlertDialog.Builder(this)
                    .setTitle("APK build failed")
                    .setMessage(detail + "\n\nOpen Termux and run PREPARE TERMUX BUILD TOOLS, then retry.")
                    .setPositiveButton("OPEN TERMUX", (dialog, which) -> {
                        Intent launch = getPackageManager().getLaunchIntentForPackage(TERMUX_PACKAGE);
                        if (launch != null) startActivity(launch);
                    })
                    .setNegativeButton("CLOSE", null)
                    .show();
        }
    }

    private void installTermuxBuiltApk(String apkName) {
        try {
            String tree = getSharedPreferences(TERMUX_PREFS, MODE_PRIVATE)
                    .getString(PREF_TERMUX_TREE_URI, "");
            if (tree.isEmpty()) throw new IllegalStateException("Build folder permission is missing. Build the APK again.");
            DocumentFile root = DocumentFile.fromTreeUri(this, Uri.parse(tree));
            DocumentFile build = root == null ? null : root.findFile("ALVMBuild");
            DocumentFile output = build == null ? null : build.findFile("output");
            DocumentFile apk = output == null ? null : output.findFile(apkName);
            if (apk == null || !apk.isFile()) throw new IllegalStateException("The built APK was not found in ALVMBuild/output.");

            if (Build.VERSION.SDK_INT >= 26 && !getPackageManager().canRequestPackageInstalls()) {
                new AlertDialog.Builder(this)
                        .setTitle("Allow APK installation")
                        .setMessage("Android requires permission before ALVM Studio can open an APK installer. Allow 'Install unknown apps' for ALVM Studio, return here, then choose INSTALL APK again.")
                        .setPositiveButton("OPEN SETTINGS", (dialog, which) -> {
                            Intent settings = new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                                    Uri.parse("package:" + getPackageName()));
                            startActivity(settings);
                        })
                        .setNegativeButton("CANCEL", null)
                        .show();
                return;
            }

            Intent install = new Intent(Intent.ACTION_INSTALL_PACKAGE);
            install.setData(apk.getUri());
            install.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            install.putExtra(Intent.EXTRA_RETURN_RESULT, true);
            startActivity(install);
        } catch (Exception error) {
            showOutputInWeb("✕ Could not open APK installer: " + error.getMessage(), "ERROR");
        }
    }

    private void showApkConversionDialog(DocumentFile file) {
        if (file == null || file.getName() == null) return;
        String[] actions = {
                "BUILD APK ON THIS PHONE (TERMUX)",
                "PREPARE TERMUX BUILD TOOLS",
                "EXPORT ANDROID PROJECT ZIP",
                "CANCEL"
        };
        new AlertDialog.Builder(this)
                .setTitle("Build Android application")
                .setMessage("ALVM compiles your .al source into verified .room v10 bytecode. The on-device option uses Termux only for Android packaging with Gradle; the AL source and ALVM compiler remain unchanged. The first setup downloads Java, Android SDK Platform 35 and Gradle. This produces an installable debug APK, not a Play Store release.")
                .setItems(actions, (dialog, which) -> {
                    if (which == 0) startOnDeviceApkBuild(file);
                    else if (which == 1) runTermuxToolchainSetup();
                    else if (which == 2) exportWorkspaceAndroidProject(file);
                })
                .show();
    }

    private void exportWorkspaceAndroidProject(DocumentFile file) {
        if (file == null || file.getName() == null) return;
        File temporaryCompileDirectory = null;
        try {
            String source;
            try (InputStream input = getContentResolver().openInputStream(file.getUri())) {
                if (input == null) throw new IllegalStateException("Cannot read selected AL source file.");
                source = new String(readAll(input), StandardCharsets.UTF_8);
            }
            if (source.getBytes(StandardCharsets.UTF_8).length > 4 * 1024 * 1024) {
                throw new IllegalStateException("AL source exceeds the 4 MiB Android export limit.");
            }

            showOutputInWeb("Compiling " + file.getName() + " for Android export...", "BUILDING");
            temporaryCompileDirectory = new File(getCacheDir(), "al-android-export-" + System.nanoTime());
            if (!temporaryCompileDirectory.mkdirs()) {
                throw new IllegalStateException("Could not create a temporary Android export build folder.");
            }
            String compileResult = nativeCompile(source, temporaryCompileDirectory.getAbsolutePath());
            if (compileResult == null || !compileResult.startsWith("Compiled ")) {
                throw new IllegalStateException(compileResult == null ? "AL compiler returned no result." : compileResult);
            }

            File roomFile = new File(temporaryCompileDirectory, "main.room");
            if (!roomFile.isFile() || roomFile.length() < 8 || roomFile.length() > 64L * 1024L * 1024L) {
                throw new IllegalStateException("Compiler did not produce a valid-size .room module.");
            }
            byte[] roomBytes;
            try (InputStream input = new FileInputStream(roomFile)) {
                roomBytes = readAll(input);
            }
            if (roomBytes.length < 8 || roomBytes[0] != 'A' || roomBytes[1] != 'L'
                    || roomBytes[2] != 'R' || roomBytes[3] != 'M') {
                throw new IllegalStateException("Compiler output has an invalid .room header.");
            }
            long roomVersion = ((long) roomBytes[4] & 255L)
                    | (((long) roomBytes[5] & 255L) << 8)
                    | (((long) roomBytes[6] & 255L) << 16)
                    | (((long) roomBytes[7] & 255L) << 24);
            if (roomVersion != 10L) {
                throw new IllegalStateException("Android Player expects .room v10, compiler produced v" + roomVersion + ".");
            }

            String abi = android.os.Process.is64Bit() ? "arm64-v8a" : "armeabi-v7a";
            byte[] nativeLibraryBytes = readBundledNativeLibrary(abi);
            if (nativeLibraryBytes.length < 4 || nativeLibraryBytes[0] != 0x7f
                    || nativeLibraryBytes[1] != 'E' || nativeLibraryBytes[2] != 'L'
                    || nativeLibraryBytes[3] != 'F') {
                throw new IllegalStateException("Bundled libalvm.so is missing or is not a valid ELF library for " + abi + ".");
            }
            String baseName = file.getName().replaceFirst("(?i)\\.al$", "");
            if (baseName.trim().isEmpty()) baseName = "ALApp";
            String outputName = baseName.replaceAll("[^A-Za-z0-9._-]", "_");
            if (outputName.isEmpty() || outputName.equals(".") || outputName.equals("..")) outputName = "ALApp";
            String packageSuffix = baseName.toLowerCase(java.util.Locale.ROOT)
                    .replaceAll("[^a-z0-9_]", "_");
            if (packageSuffix.isEmpty() || !Character.isLetter(packageSuffix.charAt(0))) {
                packageSuffix = "app_" + packageSuffix.replaceFirst("^_+", "");
            }
            if (packageSuffix.length() > 40) packageSuffix = packageSuffix.substring(0, 40);
            String applicationId = "com.alvm.generated." + packageSuffix;

            ByteArrayOutputStream projectBytes = new ByteArrayOutputStream();
            try (ZipOutputStream zip = new ZipOutputStream(projectBytes)) {
                addAndroidTemplateFile(zip, "android-export-template/settings.gradle",
                        "settings.gradle", outputName, applicationId, abi);
                addAndroidTemplateFile(zip, "android-export-template/build.gradle",
                        "build.gradle", outputName, applicationId, abi);
                addAndroidTemplateFile(zip, "android-export-template/gradle.properties",
                        "gradle.properties", outputName, applicationId, abi);
                addAndroidTemplateFile(zip, "android-export-template/app/build.gradle",
                        "app/build.gradle", outputName, applicationId, abi);
                addAndroidTemplateFile(zip, "android-export-template/app/src/main/AndroidManifest.xml",
                        "app/src/main/AndroidManifest.xml", outputName, applicationId, abi);
                addAndroidTemplateFile(zip, "android-export-template/app/src/main/res/values/strings.xml",
                        "app/src/main/res/values/strings.xml", outputName, applicationId, abi);
                addAndroidTemplateFile(zip, "android-export-template/app/src/main/assets/al-language.json",
                        "app/src/main/assets/al-language.json", outputName, applicationId, abi);
                addAndroidTemplateFile(zip, "android-export-template/app/src/main/java/com/alvmstudio/CiRuntimeHost.java",
                        "app/src/main/java/com/alvmstudio/CiRuntimeHost.java", outputName, applicationId, abi);
                addAndroidTemplateFile(zip, "android-export-template/app/src/main/java/com/alvmplayer/PlayerActivity.java",
                        "app/src/main/java/com/alvmplayer/PlayerActivity.java", outputName, applicationId, abi);
                addAndroidTemplateFile(zip, "android-export-template/README.md",
                        "README.md", outputName, applicationId, abi);
                addAndroidTemplateFile(zip, "android-export-template/workflow-template/build-apk.yml",
                        ".github/workflows/build-apk.yml", outputName, applicationId, abi);

                addAndroidZipEntry(zip, "app/src/main/assets/main.room", roomBytes);
                addAndroidZipEntry(zip, "app/src/main/jniLibs/" + abi + "/libalvm.so", nativeLibraryBytes);
                String sourceName = file.getName().replaceAll("[^A-Za-z0-9._-]", "_");
                addAndroidZipEntry(zip, "AL_Source/" + sourceName, source.getBytes(StandardCharsets.UTF_8));
                zip.finish();
            }

            pendingAndroidProject = projectBytes.toByteArray();
            if (buildDirectlyWithTermux) {
                pendingAndroidProject = null;
                buildDirectlyWithTermux = false;
                saveAndroidProjectAndLaunchTermux(projectBytes.toByteArray(), file.getName(), abi);
                return;
            }
            Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
            intent.addCategory(Intent.CATEGORY_OPENABLE);
            intent.setType("application/zip");
            intent.putExtra(Intent.EXTRA_TITLE, outputName + "-Android-Project.zip");
            showOutputInWeb("✓ AL source compiled to .room v10. Generating standalone Android project for " + abi + "...", "READY");
            startActivityForResult(intent, REQUEST_EXPORT_ANDROID_PROJECT);
        } catch (Exception error) {
            pendingAndroidProject = null;
            buildDirectlyWithTermux = false;
            showOutputInWeb("✕ Android project generation failed: " + error.getMessage(), "BUILD ERROR");
        } finally {
            if (temporaryCompileDirectory != null) {
                File temporaryRoom = new File(temporaryCompileDirectory, "main.room");
                if (temporaryRoom.exists()) temporaryRoom.delete();
                temporaryCompileDirectory.delete();
            }
        }
    }

    private byte[] readBundledNativeLibrary(String abi) throws Exception {
        File extracted = new File(getApplicationInfo().nativeLibraryDir, "libalvm.so");
        if (extracted.isFile() && extracted.length() > 0) {
            try (InputStream input = new FileInputStream(extracted)) {
                return readAll(input);
            }
        }
        String apkEntry = "lib/" + abi + "/libalvm.so";
        try (ZipFile apk = new ZipFile(getPackageCodePath())) {
            ZipEntry entry = apk.getEntry(apkEntry);
            if (entry == null || entry.getSize() <= 0) {
                throw new IllegalStateException("The installed APK does not contain " + apkEntry + ".");
            }
            try (InputStream input = apk.getInputStream(entry)) {
                return readAll(input);
            }
        }
    }

    private void addAndroidTemplateFile(ZipOutputStream zip, String assetPath, String zipPath,
                                        String appName, String applicationId, String abi) throws Exception {
        String template;
        try (InputStream input = getAssets().open(assetPath)) {
            template = new String(readAll(input), StandardCharsets.UTF_8);
        }
        template = template.replace("{{APP_NAME_XML}}", xmlEscape(appName))
                .replace("{{APP_NAME}}", appName)
                .replace("{{APP_ID}}", applicationId)
                .replace("{{ABI}}", abi);
        addAndroidZipEntry(zip, zipPath, template.getBytes(StandardCharsets.UTF_8));
    }

    private String xmlEscape(String value) {
        if (value == null) return "";
        return value.replace("&", "&amp;").replace("<", "&lt;")
                .replace(">", "&gt;").replace("\"", "&quot;").replace("'", "&apos;");
    }

    private void addAndroidZipEntry(ZipOutputStream zip, String name, byte[] bytes) throws Exception {
        zip.putNextEntry(new ZipEntry(name));
        zip.write(bytes);
        zip.closeEntry();
    }

    private void exportWorkspaceAlPackage(DocumentFile file) {
        try {
            String source;
            try (InputStream input = getContentResolver().openInputStream(file.getUri())) {
                if (input == null) throw new IllegalStateException("Cannot read selected AL source file.");
                source = new String(readAll(input), StandardCharsets.UTF_8);
            }
            String fileName = file.getName();
            String appName = fileName.substring(0, fileName.length() - 3);
            buildAlPackageFromSource(source, appName);
        } catch (Exception error) {
            showOutputInWeb("✕ Could not prepare the AL package: " + error.getMessage(), "ERROR");
        }
    }

    private void addFilesFromFolder(DocumentFile folder, String prefix,
                                    List<DocumentFile> files, List<String> labels, String suffix) {
        if (folder == null) return;
        DocumentFile[] found = folder.listFiles();
        List<DocumentFile> sorted = new ArrayList<>();
        Collections.addAll(sorted, found);
        Collections.sort(sorted, Comparator.comparing(
                (DocumentFile item) -> item.getName() == null ? "" : item.getName().toLowerCase()));
        for (DocumentFile file : sorted) {
            String name = file.getName();
            if (file.isFile() && name != null && name.toLowerCase().endsWith(suffix)) {
                files.add(file);
                labels.add(prefix + "  /  " + name);
            }
        }
    }

    private void openWorkspaceFile(DocumentFile file) {
        if (file == null || file.getName() == null) return;
        String name = file.getName();
        try {
            if (name.toLowerCase().endsWith(".al")) {
                String source;
                try (InputStream input = getContentResolver().openInputStream(file.getUri())) {
                    if (input == null) throw new IllegalStateException("Cannot open source file");
                    source = new String(readAll(input), StandardCharsets.UTF_8);
                }
                currentDocument = file;
                currentFileName = name;
                compiled = false;
                compiledSourceSnapshot = null;
                compiledSourceFileName = "";
                importedRoomArtifact = false;
                saveInternal(source);
                loadAlIntoWebApp(source, name);
                writeWorkspaceData();
                showOutputInWeb("Opened source file: " + name, "READY");
            } else if (name.toLowerCase().endsWith(".room")) {
                try (InputStream input = getContentResolver().openInputStream(file.getUri());
                     OutputStream output = new FileOutputStream(roomPath())) {
                    if (input == null) throw new IllegalStateException("Cannot open bytecode file");
                    copy(input, output);
                }
                compiled = true;
                compiledSourceSnapshot = null;
                compiledSourceFileName = "";
                importedRoomArtifact = true;
                showOutputInWeb("Loaded bytecode: " + name + "\nPress Execute .room to run it.", "LOADED");
            } else {
                showOutputInWeb("Unsupported file type: " + name, "ERROR");
            }
        } catch (Exception error) {
            showOutputInWeb("Open error: " + error.getMessage(), "ERROR");
        }
    }

    private void createNewFile() {
        if (!initWorkspaceFolders()) {
            openAfterFolderPick = true;
            requestWorkspaceFolder();
            return;
        }
        EditText nameInput = new EditText(this);
        nameInput.setSingleLine(true);
        nameInput.setText("Main.al");
        nameInput.setSelection(nameInput.getText().length());
        LinearLayout wrapper = new LinearLayout(this);
        wrapper.setPadding(dp(18), dp(4), dp(18), 0);
        wrapper.addView(nameInput);
        new AlertDialog.Builder(this)
                .setTitle("Create AL source file")
                .setMessage("Saved in ALVM Studio/Projects.")
                .setView(wrapper)
                .setPositiveButton("CREATE", (dialog, which) -> {
                    String name = normalizeAlFileName(nameInput.getText().toString());
                    if (name.contains("/") || name.contains("\\\\") || name.equals(".al")) {
                        showOutputInWeb("Use a simple file name.", "ERROR");
                        return;
                    }
                    if (projectsFolder.findFile(name) != null) {
                        showOutputInWeb("File already exists: " + name, "ERROR");
                        return;
                    }
                    DocumentFile created = projectsFolder.createFile("text/plain", name);
                    if (created == null) {
                        showOutputInWeb("Could not create " + name, "ERROR");
                        return;
                    }
                    currentDocument = created;
                    currentFileName = name;
                    compiled = false;
                    compiledSourceSnapshot = null;
                    compiledSourceFileName = "";
                    importedRoomArtifact = false;
                    String source = "class Main {\n    public static void main() {\n        AL.print(42);\n    }\n}\n";
                    saveProjectSourceNow(source);
                    loadAlIntoWebApp(source, name);
                    showOutputInWeb("Created " + name + " in Projects.", "READY");
                })
                .setNegativeButton("CANCEL", null)
                .show();
    }

    private boolean saveProjectSourceNow(String source) {
        if (!initWorkspaceFolders()) return false;
        try {
            if (currentDocument == null || !currentDocument.canWrite()) {
                currentDocument = projectsFolder.findFile(currentFileName);
            }
            if (currentDocument == null) currentDocument = projectsFolder.createFile("text/plain", currentFileName);
            if (currentDocument == null) throw new IllegalStateException("Could not create source file");
            try (OutputStream output = getContentResolver().openOutputStream(currentDocument.getUri(), "wt")) {
                if (output == null) throw new IllegalStateException("Cannot write project file");
                output.write(source.getBytes(StandardCharsets.UTF_8));
            }
            saveInternal(source);
            writeWorkspaceData();
            return true;
        } catch (Exception error) {
            showOutputInWeb("Save error: " + error.getMessage(), "ERROR");
            return false;
        }
    }

    private String saveProjectSource(String source, String name) {
        currentFileName = normalizeAlFileName(name);
        pendingSource = source == null ? "" : source;
        saveInternal(pendingSource);
        if (!initWorkspaceFolders()) {
            saveAfterFolderPick = true;
            runOnUiThread(() -> {
                showOutputInWeb("Choose a workspace folder and allow access to save your project.", "READY");
                requestWorkspaceFolder();
            });
            return "Folder permission required. Choose a folder in the Android picker.";
        }
        return saveProjectSourceNow(pendingSource)
                ? "✓ Saved: ALVM Studio/Projects/" + currentFileName
                : "✕ Could not save the project file.";
    }

    private void saveBuildFile() {
        if (!initWorkspaceFolders()) return;
        DocumentFile existing = buildFolder.findFile(buildFileName());
        if (existing != null) existing.delete();
        DocumentFile outputFile = buildFolder.createFile("application/octet-stream", buildFileName());
        if (outputFile == null) return;
        try (InputStream input = new FileInputStream(roomPath());
             OutputStream output = getContentResolver().openOutputStream(outputFile.getUri(), "wt")) {
            if (output == null) throw new IllegalStateException("Cannot write .room file");
            copy(input, output);
            writeWorkspaceData();
        } catch (Exception error) {
            showOutputInWeb("Bytecode saved locally, but Build export failed: " + error.getMessage(), "ERROR");
        }
    }

    private void writeWorkspaceData() {
        if (dataFolder == null) return;
        try {
            JSONObject state = new JSONObject();
            state.put("app", "ALVM Studio");
            state.put("formatVersion", 1);
            state.put("activeSource", currentFileName);
            state.put("buildFile", buildFileName());
            state.put("savedAtEpochMillis", System.currentTimeMillis());
            DocumentFile metadata = dataFolder.findFile("workspace.json");
            if (metadata == null) metadata = dataFolder.createFile("application/json", "workspace.json");
            if (metadata == null) return;
            try (OutputStream output = getContentResolver().openOutputStream(metadata.getUri(), "wt")) {
                if (output != null) output.write(state.toString(2).getBytes(StandardCharsets.UTF_8));
            }
        } catch (Exception ignored) { }
    }

    private String currentCiRuntimeVersion() {
        JSONObject status = ciRuntime.status();
        String active = status.optString("active_version", "bundled");
        return "bundled".equals(active)
                ? status.optString("bundled_version", "2.1.1") : active;
    }

    private String installedAppVersion() {
        try {
            String value = getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
            return value == null || value.trim().isEmpty() ? "unknown" : value;
        } catch (Exception error) {
            return "unknown";
        }
    }

    private void publishRuntimeVersion() {
        if (webView == null) return;
        try {
            JSONObject payload = new JSONObject();
            payload.put("version", currentCiRuntimeVersion());
            webView.evaluateJavascript(
                    "(function(p){if(window.__alvmSetRuntimeVersion)window.__alvmSetRuntimeVersion(p.version);})("
                            + payload.toString() + ");", null);
        } catch (Exception ignored) { }
    }

    private void showCiRuntimeManager() {
        JSONObject status = ciRuntime.status();
        String active = status.optString("active_version", "bundled");
        if ("bundled".equals(active)) active = status.optString("bundled_version", "2.1.1");
        StringBuilder previous = new StringBuilder();
        JSONArray versions = status.optJSONArray("previous_versions");
        if (versions != null) {
            for (int i = 0; i < versions.length(); i++) {
                if (i > 0) previous.append(", ");
                String version = versions.optString(i);
                previous.append("bundled".equals(version)
                        ? status.optString("bundled_version", "2.1.1") : version);
            }
        }
        String message = "App version: " + installedAppVersion()
                + "\nCI Runtime: " + active
                + "\n.room format: " + status.optInt("room_format", 10)
                + "\nRuntime history: " + (previous.length() == 0 ? "none" : previous);
        String[] actions = {
                "DOWNLOAD LATEST RUNTIME",
                "INSTALL FROM FILE",
                "ROLLBACK",
                "CLOSE"
        };
        new AlertDialog.Builder(this)
                .setTitle("CI Runtime Manager")
                .setMessage(message)
                .setItems(actions, (dialog, which) -> {
                    if (which == 0) downloadLatestCiRuntime();
                    else if (which == 1) requestCiRuntimeUpdate();
                    else if (which == 2) rollbackCiRuntime();
                })
                .show();
    }

    private void downloadLatestCiRuntime() {
        ProgressDialog progress = new ProgressDialog(this);
        progress.setTitle("CI Runtime");
        progress.setMessage("Checking published Runtime versions...");
        progress.setIndeterminate(true);
        progress.setCancelable(false);
        progress.show();

        runtimeUpdateExecutor.execute(() -> {
            File packageFile = null;
            try {
                CiRuntimeUpdater.Release latest = CiRuntimeUpdater.findLatest();
                if (latest == null) {
                    throw new IllegalStateException("No CI Runtime release has been published yet.");
                }
                String installed = currentCiRuntimeVersion();
                if (CiRuntimeUpdater.compareVersions(latest.version, installed) <= 0) {
                    runOnUiThread(() -> {
                        if (!isFinishing()) {
                            progress.dismiss();
                            new AlertDialog.Builder(this)
                                    .setTitle("CI Runtime")
                                    .setMessage("Installed: " + installed + "\nLatest: " + latest.version
                                            + "\n\nNo newer Runtime version is available.")
                                    .setPositiveButton("OK", null)
                                    .show();
                        }
                    });
                    return;
                }

                packageFile = new File(getCacheDir(), "ci-runtime-" + latest.version + ".ciruntime");
                CiRuntimeUpdater.download(latest, packageFile);
                JSONObject result = ciRuntime.installUpdate(packageFile.getAbsolutePath());
                if (!result.optBoolean("ok", false)) {
                    throw new IllegalStateException(result.optString("error", "Runtime installation failed"));
                }
                String activeVersion = result.optString("active_version", latest.version);
                runOnUiThread(() -> {
                    if (!isFinishing()) {
                        progress.dismiss();
                        publishRuntimeVersion();
                        String message = "CI Runtime " + activeVersion + " downloaded and installed.\n"
                                + "The next .room execution will use this version.";
                        showOutputInWeb("✓ " + message, "SUCCESS");
                        new AlertDialog.Builder(this)
                                .setTitle("CI Runtime updated")
                                .setMessage(message)
                                .setPositiveButton("OK", null)
                                .show();
                    }
                });
            } catch (Exception error) {
                String errorMessage = error.getMessage() == null ? "Unknown download error" : error.getMessage();
                runOnUiThread(() -> {
                    if (!isFinishing()) {
                        progress.dismiss();
                        showOutputInWeb("✕ CI Runtime download failed: " + errorMessage, "ERROR");
                        new AlertDialog.Builder(this)
                                .setTitle("CI Runtime download failed")
                                .setMessage(errorMessage)
                                .setPositiveButton("OK", null)
                                .show();
                    }
                });
            } finally {
                if (packageFile != null) packageFile.delete();
            }
        });
    }

    private void requestCiRuntimeUpdate() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
                | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        try {
            startActivityForResult(intent, REQUEST_RUNTIME_UPDATE);
        } catch (Exception error) {
            showOutputInWeb("Could not open the runtime update picker: " + error.getMessage(), "ERROR");
        }
    }

    private void installCiRuntimeUpdate(Uri uri) {
        File packageFile = new File(getCacheDir(), "ci-runtime-update.ciruntime");
        try (InputStream input = getContentResolver().openInputStream(uri);
             OutputStream output = new FileOutputStream(packageFile)) {
            if (input == null) throw new IllegalStateException("Cannot read runtime package");
            copy(input, output);
        } catch (Exception error) {
            showOutputInWeb("Runtime update import failed: " + error.getMessage(), "ERROR");
            return;
        }

        JSONObject result = ciRuntime.installUpdate(packageFile.getAbsolutePath());
        packageFile.delete();
        if (result.optBoolean("ok", false)) {
            lastRuntimeVersion = result.optString("active_version", "");
            publishRuntimeVersion();
            String message = "✓ " + result.optString("message", "CI Runtime updated")
                    + "\nActive version: " + lastRuntimeVersion;
            showOutputInWeb(message, "SUCCESS");
            new AlertDialog.Builder(this)
                    .setTitle("CI Runtime updated")
                    .setMessage(message + "\n\nThe new runtime will be used by the next .room execution.")
                    .setPositiveButton("OK", null)
                    .show();
        } else {
            String message = "✕ Runtime update rejected: " + result.optString("error", "Unknown error");
            showOutputInWeb(message, "ERROR");
            new AlertDialog.Builder(this)
                    .setTitle("Runtime update rejected")
                    .setMessage(message)
                    .setPositiveButton("OK", null)
                    .show();
        }
    }

    private void rollbackCiRuntime() {
        JSONObject result = ciRuntime.rollback();
        if (result.optBoolean("ok", false)) {
            lastRuntimeVersion = result.optString("active_version", "");
            publishRuntimeVersion();
            showOutputInWeb("✓ CI Runtime rolled back to " + lastRuntimeVersion, "SUCCESS");
            new AlertDialog.Builder(this)
                    .setTitle("CI Runtime rollback")
                    .setMessage("Active version: " + lastRuntimeVersion
                            + "\nThe previous runtime will be used by the next .room execution.")
                    .setPositiveButton("OK", null)
                    .show();
        } else {
            String message = "Rollback unavailable: " + result.optString("error", "No previous version");
            showOutputInWeb(message, "ERROR");
        }
    }

    private void importExternalFile() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        startActivityForResult(intent, REQUEST_IMPORT_FILE);
    }

    private void requestWebFileChooser() {
        importExternalFile();
    }

    private byte[] readAll(InputStream input) throws Exception {
        ByteArrayOutputStream output = new ByteArrayOutputStream();
        copy(input, output);
        return output.toByteArray();
    }

    private void copy(InputStream input, OutputStream output) throws Exception {
        byte[] buffer = new byte[8192];
        int count;
        while ((count = input.read(buffer)) != -1) output.write(buffer, 0, count);
    }

    private void showOpenImport(Uri uri) {
        try {
            String name = DocumentsContract.getDocumentId(uri);
            int colon = name.lastIndexOf(':');
            if (colon >= 0) name = name.substring(colon + 1);
            if (name.isEmpty()) name = "Imported.al";
            if (name.toLowerCase().endsWith(".ciruntime")) {
                installCiRuntimeUpdate(uri);
                return;
            }
            if (name.toLowerCase().endsWith(".room")) {
                try (InputStream input = getContentResolver().openInputStream(uri);
                     OutputStream output = new FileOutputStream(roomPath())) {
                    if (input == null) throw new IllegalStateException("Cannot read file");
                    copy(input, output);
                }
                currentFileName = name.replaceFirst("(?i)\\.room$", ".al");
                compiled = true;
                compiledSourceSnapshot = null;
                compiledSourceFileName = "";
                importedRoomArtifact = true;
                showOutputInWeb("Imported bytecode: " + name + "\nPress Execute .room to run it.", "LOADED");
            } else {
                String source;
                try (InputStream input = getContentResolver().openInputStream(uri)) {
                    if (input == null) throw new IllegalStateException("Cannot read file");
                    source = new String(readAll(input), StandardCharsets.UTF_8);
                }
                currentFileName = normalizeAlFileName(name);
                currentDocument = null;
                compiled = false;
                compiledSourceSnapshot = null;
                compiledSourceFileName = "";
                importedRoomArtifact = false;
                saveInternal(source);
                loadAlIntoWebApp(source, currentFileName);
                showOutputInWeb("Imported source file: " + currentFileName, "READY");
            }
        } catch (Exception error) {
            showOutputInWeb("Import error: " + error.getMessage(), "ERROR");
        }
    }

    private void publishNativeUi() {
        final String json = lastRuntimeUiJson;
        if (json == null || json.trim().isEmpty()) return;
        runOnUiThread(() -> showNativeUi(json));
    }

    private String nativeUiStructureSignature(JSONArray elements, boolean visible) {
        StringBuilder signature = new StringBuilder(visible ? "visible" : "hidden");
        for (int index = 0; index < elements.length(); index++) {
            JSONObject item = elements.optJSONObject(index);
            if (item == null) continue;
            signature.append('|')
                    .append(item.optString("kind", "")).append(':')
                    .append(item.optString("id", "")).append(':')
                    .append(item.optString("callback", ""));
        }
        return signature.toString();
    }

    private void refreshNativeUiFrame() {
        final String json = lastRuntimeUiJson;
        if (json == null || json.trim().isEmpty()) return;
        runOnUiThread(() -> {
            try {
                JSONObject root = new JSONObject(json);
                JSONArray elements = root.optJSONArray("elements");
                if (elements == null) elements = new JSONArray();
                boolean visible = root.optBoolean("visible", false);
                String signature = nativeUiStructureSignature(elements, visible);
                if (!visible || nativeUiDialog == null || !nativeUiDialog.isShowing()
                        || !signature.equals(nativeUiStructureSignature)) {
                    showNativeUi(json);
                    return;
                }

                if (nativeUiHeading != null) {
                    nativeUiHeading.setText(root.optString("title", "AL Application"));
                }
                if (nativeGameView != null) nativeGameView.setElements(elements);

                for (int index = 0; index < elements.length(); index++) {
                    JSONObject item = elements.optJSONObject(index);
                    if (item == null) continue;
                    String id = item.optString("id", "");
                    String kind = item.optString("kind", "");
                    if ("text".equals(kind)) {
                        TextView label = nativeUiTextViews.get(id);
                        if (label != null) label.setText(item.optString("text", ""));
                    } else if ("button".equals(kind)) {
                        Button button = nativeUiButtons.get(id);
                        if (button != null) button.setText(item.optString("text", ""));
                    }
                }
            } catch (Exception error) {
                showOutputInWeb("Could not refresh AL game frame: " + error.getMessage(), "ERROR");
            }
        });
    }

    private void showNativeUi(String json) {
        try {
            JSONObject root = new JSONObject(json);
            if (!root.optBoolean("visible", false)) {
                if (nativeUiDialog != null && nativeUiDialog.isShowing()) nativeUiDialog.dismiss();
                nativeUiDialog = null;
                nativeGameView = null;
                nativeUiHeading = null;
                nativeUiTextViews.clear();
                nativeUiButtons.clear();
                nativeUiStructureSignature = "";
                return;
            }
            JSONArray elements = root.optJSONArray("elements");
            if (elements == null) elements = new JSONArray();
            nativeGameView = null;
            nativeUiHeading = null;
            nativeUiTextViews.clear();
            nativeUiButtons.clear();
            nativeUiStructureSignature = nativeUiStructureSignature(elements, true);
            LinearLayout content = new LinearLayout(this);
            content.setOrientation(LinearLayout.VERTICAL);
            content.setPadding(dp(18), dp(16), dp(18), dp(18));
            content.setBackground(roundDrawable(Color.rgb(15, 23, 38), dp(20)));

            GridLayout buttonGrid = new GridLayout(this);
            buttonGrid.setColumnCount(4);
            buttonGrid.setUseDefaultMargins(true);

            TextView heading = new TextView(this);
            nativeUiHeading = heading;
            heading.setText(root.optString("title", "AL Application"));
            heading.setTextColor(Color.WHITE);
            heading.setTextSize(21);
            heading.setTypeface(null, android.graphics.Typeface.BOLD);
            heading.setPadding(0, 0, 0, dp(14));
            content.addView(heading, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

            boolean hasGameCanvas = false;
            for (int index = 0; index < elements.length(); index++) {
                JSONObject item = elements.optJSONObject(index);
                if (item != null) {
                    String kind = item.optString("kind", "");
                    if ("rect".equals(kind) || "circle".equals(kind) || "line".equals(kind)
                            || "drawText".equals(kind) || "sprite".equals(kind)
                            || "touchArea".equals(kind)) {
                        hasGameCanvas = true;
                        break;
                    }
                }
            }
            if (hasGameCanvas) {
                nativeGameView = new Game2DView(this, elements, (callback, id, x, y) -> {
                    try {
                        String result = runCiRuntime(
                                callback, "@touch|" + id + "|" + x + "|" + y, false, true);
                        refreshNativeUiFrame();
                        if (result != null && result.trim().length() > 0) {
                            showOutputInWeb(result, result.toLowerCase().contains("error")
                                    ? "RUNTIME ERROR" : "SUCCESS");
                        }
                    } catch (Exception error) {
                        showOutputInWeb("AL touch event error: " + error.getMessage(), "RUNTIME ERROR");
                    }
                });
                LinearLayout.LayoutParams gameParams = new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT, dp(480));
                gameParams.bottomMargin = dp(12);
                content.addView(nativeGameView, gameParams);
            }

            for (int index = 0; index < elements.length(); index++) {
                JSONObject element = elements.optJSONObject(index);
                if (element == null) continue;
                String kind = element.optString("kind", "");
                String id = element.optString("id", "");
                String text = element.optString("text", "");
                if ("rect".equals(kind) || "circle".equals(kind) || "line".equals(kind)
                        || "drawText".equals(kind) || "sprite".equals(kind)) {
                    continue;
                } else if ("text".equals(kind)) {
                    TextView label = new TextView(this);
                    label.setTag(id);
                    nativeUiTextViews.put(id, label);
                    label.setText(text);
                    label.setTextColor(Color.rgb(235, 241, 251));
                    label.setTextSize(25);
                    label.setGravity(Gravity.CENTER);
                    label.setPadding(dp(8), dp(18), dp(8), dp(18));
                    content.addView(label, new LinearLayout.LayoutParams(
                            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
                } else if ("button".equals(kind)) {
                    String callback = element.optString("callback", "");
                    Button button = new Button(this);
                    button.setText(text);
                    button.setAllCaps(false);
                    button.setTextColor(Color.WHITE);
                    button.setTextSize(18);
                    button.setBackground(roundDrawable(Color.rgb(55, 68, 103), dp(12)));
                    button.setMinHeight(dp(52));
                    button.setPadding(dp(2), dp(2), dp(2), dp(2));
                    button.setIncludeFontPadding(false);
                    GridLayout.LayoutParams params = new GridLayout.LayoutParams(
                            GridLayout.spec(GridLayout.UNDEFINED),
                            GridLayout.spec(GridLayout.UNDEFINED, 1f));
                    params.width = 0;
                    params.height = dp(58);
                    params.setMargins(dp(4), dp(4), dp(4), dp(4));
                    params.setGravity(Gravity.FILL);
                    buttonGrid.addView(button, params);
                    nativeUiButtons.put(id, button);
                    button.setOnClickListener(view -> {
                        try {
                            String result = runCiRuntime(callback, id, false, true);
                            refreshNativeUiFrame();
                            if (result != null && result.trim().length() > 0) {
                                showOutputInWeb(result, result.toLowerCase().contains("error")
                                        ? "RUNTIME ERROR" : "SUCCESS");
                            }
                        } catch (Exception error) {
                            showOutputInWeb("AL UI event error: " + error.getMessage(), "RUNTIME ERROR");
                        }
                    });
                }
            }

            if (buttonGrid.getChildCount() > 0) {
                LinearLayout.LayoutParams gridParams = new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
                gridParams.topMargin = dp(8);
                content.addView(buttonGrid, gridParams);
            }

            ScrollView scroll = new ScrollView(this);
            scroll.setFillViewport(true);
            scroll.addView(content);
            if (nativeUiDialog == null) nativeUiDialog = new Dialog(this);
            nativeUiDialog.setContentView(scroll);
            nativeUiDialog.setCancelable(true);
            nativeUiDialog.setOnDismissListener(dialog -> stopGameLoop());
            if (!nativeUiDialog.isShowing()) nativeUiDialog.show();
            if (nativeUiDialog.getWindow() != null) {
                nativeUiDialog.getWindow().setBackgroundDrawableResource(android.R.color.transparent);
                int screenWidth = getResources().getDisplayMetrics().widthPixels;
                int screenHeight = getResources().getDisplayMetrics().heightPixels;
                int dialogWidth = Math.min(screenWidth - dp(28), dp(430));
                int dialogHeight = Math.min((int) (screenHeight * 0.78f), dp(620));
                nativeUiDialog.getWindow().setLayout(dialogWidth, dialogHeight);
            }
            configureGameLoop(root);
        } catch (Exception error) {
            showOutputInWeb("Could not render AL UI: " + error.getMessage(), "ERROR");
        }
    }


    private void configureGameLoop(JSONObject root) {
        String callback = root.optString("frameCallback", "");
        int fps = root.optInt("frameRate", 0);
        if (callback.trim().isEmpty() || fps < 1 || fps > 60) {
            stopGameLoop();
            return;
        }
        if (callback.equals(gameLoopCallback) && fps == gameLoopFrameRate && gameLoopRunnable != null) {
            return;
        }
        stopGameLoop();
        gameLoopCallback = callback;
        gameLoopFrameRate = fps;
        gameLoopRunnable = new Runnable() {
            @Override
            public void run() {
                if (gameLoopPaused || isFinishing() || nativeUiDialog == null
                        || !nativeUiDialog.isShowing() || !callback.equals(gameLoopCallback)) {
                    return;
                }
                String output = runCiRuntime(callback, "frame", false, true);
                refreshNativeUiFrame();
                if (output != null && output.startsWith("✕")) {
                    showOutputInWeb(output, "RUNTIME ERROR");
                    stopGameLoop();
                    return;
                }
                if (gameLoopRunnable == this && !gameLoopPaused) {
                    gameLoopHandler.postDelayed(this, Math.max(16, 1000 / gameLoopFrameRate));
                }
            }
        };
        if (!gameLoopPaused) {
            gameLoopHandler.postDelayed(gameLoopRunnable, Math.max(16, 1000 / gameLoopFrameRate));
        }
    }

    private void stopGameLoop() {
        if (gameLoopRunnable != null) {
            gameLoopHandler.removeCallbacks(gameLoopRunnable);
        }
        gameLoopRunnable = null;
        gameLoopCallback = "";
        gameLoopFrameRate = 0;
    }

    @Override
    protected void onPause() {
        gameLoopPaused = true;
        if (gameLoopRunnable != null) gameLoopHandler.removeCallbacks(gameLoopRunnable);
        super.onPause();
    }

    @Override
    protected void onResume() {
        super.onResume();
        consumeTermuxBuildResult();
        gameLoopPaused = false;
        if (gameLoopRunnable != null) {
            gameLoopHandler.postDelayed(gameLoopRunnable, Math.max(16, 1000 / Math.max(1, gameLoopFrameRate)));
        }
    }

    private GradientDrawable roundDrawable(int color, int radius) {
        GradientDrawable drawable = new GradientDrawable();
        drawable.setColor(color);
        drawable.setCornerRadius(radius);
        drawable.setStroke(dp(1), Color.rgb(74, 88, 120));
        return drawable;
    }

    private final class AndroidBridge {
        @JavascriptInterface
        public String runSource(String source, String name) {
            try {
                return runNative(source == null ? "" : source, name);
            } catch (Exception error) {
                return "✕ ALVM error: " + error.getMessage();
            }
        }

        @JavascriptInterface
        public String compileSource(String source, String name) {
            try {
                return compileNative(source == null ? "" : source, name);
            } catch (Exception error) {
                return "✕ AL compiler error: " + error.getMessage();
            }
        }

        @JavascriptInterface
        public String executeRoom(String source, String name) {
            return executeNativeRoom(source, name);
        }

        @JavascriptInterface
        public void markSourceEdited() {
            importedRoomArtifact = false;
        }

        @JavascriptInterface
        public String saveSource(String source, String name) {
            return saveProjectSource(source == null ? "" : source, name);
        }

        @JavascriptInterface
        public String getAppVersion() {
            try {
                String version = getPackageManager()
                        .getPackageInfo(getPackageName(), 0).versionName;
                return version == null || version.trim().isEmpty() ? "unknown" : version;
            } catch (Exception error) {
                return "unknown";
            }
        }

        @JavascriptInterface
        public String exportWebsite(String html, String fileName) {
            if (html == null || html.trim().isEmpty()) {
                return "✕ Website HTML is empty.";
            }
            if (html.length() > 12 * 1024 * 1024) {
                return "✕ Website HTML exceeds the 12 MB export limit.";
            }
            final String websiteHtml = html;
            final String websiteName = fileName == null ? "website.html" : fileName;
            runOnUiThread(() -> beginWebsiteExport(websiteHtml, websiteName));
            return "SAVE_DIALOG_OPENING";
        }

        @JavascriptInterface
        public void createAlPackage(String source, String name) {
            String sourceText = source == null ? "" : source;
            String packageName = name == null ? "ALApp" : name;
            runOnUiThread(() -> MainActivity.this.buildAlPackageFromSource(sourceText, packageName));
        }

        @JavascriptInterface
        public void openWorkspace() {
            runOnUiThread(() -> openFileManager());
        }

        @JavascriptInterface
        public void importFile() {
            runOnUiThread(() -> importExternalFile());
        }

        @JavascriptInterface
        public void showCiRuntimeManager() {
            runOnUiThread(() -> MainActivity.this.showCiRuntimeManager());
        }

        @JavascriptInterface
        public String getCiRuntimeVersion() {
            try { return currentCiRuntimeVersion(); }
            catch (Exception error) { return "unknown"; }
        }

        @JavascriptInterface
        public void createNewFile() {
            runOnUiThread(() -> MainActivity.this.createNewFile());
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);

        if (requestCode == REQUEST_TERMUX_BUILD_TREE) {
            DocumentFile sourceFile = pendingTermuxSourceDocument;
            pendingTermuxSourceDocument = null;
            if (resultCode != RESULT_OK || data == null || data.getData() == null || sourceFile == null) {
                showOutputInWeb("On-device APK build cancelled. No folder was selected.", "READY");
                return;
            }
            Uri treeUri = data.getData();
            String sharedPath = primarySharedStoragePath(treeUri);
            if (sharedPath == null) {
                showOutputInWeb("✕ Choose a folder on shared internal storage, such as Internal storage/Download. Cloud providers and removable SD cards cannot be used by Termux.", "ERROR");
                return;
            }
            int flags = data.getFlags() & (Intent.FLAG_GRANT_READ_URI_PERMISSION
                    | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
            try {
                getContentResolver().takePersistableUriPermission(treeUri, flags);
                DocumentFile selected = DocumentFile.fromTreeUri(this, treeUri);
                if (selected == null || !selected.canWrite()) {
                    throw new IllegalStateException("The selected folder is not writable.");
                }
                getSharedPreferences(TERMUX_PREFS, MODE_PRIVATE).edit()
                        .putString(PREF_TERMUX_TREE_URI, treeUri.toString()).apply();
                buildDirectlyWithTermux = true;
                exportWorkspaceAndroidProject(sourceFile);
            } catch (Exception error) {
                showOutputInWeb("✕ Could not save the APK build folder permission: " + error.getMessage(), "ERROR");
            }
            return;
        }


        }

        if (requestCode == REQUEST_EXPORT_ANDROID_PROJECT) {
            byte[] projectBytes = pendingAndroidProject;
            pendingAndroidProject = null;
            if (resultCode != RESULT_OK || data == null || data.getData() == null || projectBytes == null) {
                showOutputInWeb("Android project export cancelled.", "READY");
                return;
            }
            try (OutputStream output = getContentResolver().openOutputStream(data.getData())) {
                if (output == null) throw new IllegalStateException("Android could not open the selected destination.");
                output.write(projectBytes);
                output.flush();
                showOutputInWeb("✓ Standalone Android project ZIP saved. Open it in Android Studio and build the APK.", "SUCCESS");
            } catch (Exception error) {
                showOutputInWeb("✕ Could not save Android project ZIP: " + error.getMessage(), "ERROR");
            }
            return;
        }

        if (requestCode == REQUEST_EXPORT_WEBSITE) {
            String html = pendingWebsiteHtml;
            String fileName = pendingWebsiteFileName;
            pendingWebsiteHtml = null;
            if (resultCode != RESULT_OK || data == null || data.getData() == null || html == null) {
                showOutputInWeb("Website export cancelled. No file was saved.", "READY");
                return;
            }
            try (OutputStream output = getContentResolver().openOutputStream(data.getData(), "wt")) {
                if (output == null) {
                    throw new IllegalStateException("Android could not open the selected destination.");
                }
                output.write(html.getBytes(StandardCharsets.UTF_8));
                output.flush();
                showOutputInWeb("✓ Website exported successfully: " + fileName, "SUCCESS");
                Toast.makeText(MainActivity.this, "Website saved: " + fileName, Toast.LENGTH_LONG).show();
            } catch (Exception error) {
                showOutputInWeb("✕ Could not save website: " + error.getMessage(), "ERROR");
            }
            return;
        }

        if (requestCode == REQUEST_EXPORT_AL_PACKAGE) {
            byte[] packageBytes = pendingAlPackage;
            pendingAlPackage = null;
            if (resultCode != RESULT_OK || data == null || data.getData() == null || packageBytes == null) {
                showOutputInWeb(".AL package export cancelled.", "READY");
                return;
            }
            try (OutputStream output = getContentResolver().openOutputStream(data.getData())) {
                if (output == null) throw new IllegalStateException("Android could not open the selected destination.");
                output.write(packageBytes);
                output.flush();
                showOutputInWeb("✓ .AL application package saved successfully.", "SUCCESS");
            } catch (Exception error) {
                showOutputInWeb("✕ Could not save .AL package: " + error.getMessage(), "ERROR");
            }
            return;
        }

        if (requestCode == REQUEST_RUNTIME_UPDATE) {
            if (resultCode == RESULT_OK && data != null && data.getData() != null) {
                installCiRuntimeUpdate(data.getData());
            } else {
                showOutputInWeb("CI Runtime update cancelled.", "READY");
            }
            return;
        }

        if (requestCode == REQUEST_WEB_FILE_CHOOSER && pendingFileCallback != null) {
            Uri[] result = resultCode == RESULT_OK && data != null && data.getData() != null
                    ? new Uri[]{data.getData()} : null;
            pendingFileCallback.onReceiveValue(result);
            pendingFileCallback = null;
            if (result != null && result.length > 0) showOpenImport(result[0]);
            return;
        }

        if (requestCode == REQUEST_WORKSPACE_TREE) {
            if (resultCode != RESULT_OK || data == null || data.getData() == null) {
                showOutputInWeb("Folder access was not granted. Choose Open again to retry.", "ERROR");
                return;
            }
            Uri treeUri = data.getData();
            int flags = data.getFlags() & (Intent.FLAG_GRANT_READ_URI_PERMISSION
                    | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
            try {
                getContentResolver().takePersistableUriPermission(treeUri, flags);
                getSharedPreferences(PREFS, MODE_PRIVATE).edit()
                        .putString(PREF_TREE_URI, treeUri.toString()).apply();
                currentDocument = null;
                if (!initWorkspaceFolders()) throw new IllegalStateException("Could not create workspace folders");
                showOutputInWeb("Folder permission saved. ALVM Studio/Projects, Build and Data are ready.", "READY");
                if (saveAfterFolderPick) {
                    saveAfterFolderPick = false;
                    saveProjectSourceNow(pendingSource);
                    showOutputInWeb("Saved: ALVM Studio/Projects/" + currentFileName, "READY");
                }
                if (openAfterFolderPick) {
                    openAfterFolderPick = false;
                    openFileManager();
                }
            } catch (Exception error) {
                showOutputInWeb("Folder setup error: " + error.getMessage(), "ERROR");
            }
            return;
        }

        if (resultCode != RESULT_OK || data == null || data.getData() == null) return;
        if (requestCode == REQUEST_IMPORT_FILE) {
            int flags = data.getFlags() & Intent.FLAG_GRANT_READ_URI_PERMISSION;
            try { getContentResolver().takePersistableUriPermission(data.getData(), flags); }
            catch (Exception ignored) { }
            showOpenImport(data.getData());
        }
    }

    @Override
    public void onBackPressed() {
        if (webView != null && webView.canGoBack()) {
            webView.goBack();
            return;
        }
        super.onBackPressed();
    }

    @Override
    protected void onDestroy() {
        gameLoopPaused = true;
        stopGameLoop();
        runtimeUpdateExecutor.shutdownNow();
        if (termuxBuildReceiverRegistered && termuxBuildResultReceiver != null) {
            try { unregisterReceiver(termuxBuildResultReceiver); } catch (Exception ignored) { }
            termuxBuildReceiverRegistered = false;
        }
        if (nativeUiDialog != null) { nativeUiDialog.dismiss(); nativeUiDialog = null; }
        if (webView != null) {
            webView.removeJavascriptInterface("Android");
            webView.destroy();
            webView = null;
        }
        super.onDestroy();
    }
}
