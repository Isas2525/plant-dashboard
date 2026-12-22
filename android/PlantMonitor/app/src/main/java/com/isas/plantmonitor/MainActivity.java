package com.isas.plantmonitor;

import android.Manifest;
import android.app.Activity;
import android.bluetooth.BluetoothAdapter;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.location.LocationManager;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;
import android.view.WindowManager;
import android.webkit.ConsoleMessage;
import android.webkit.JavascriptInterface;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceRequest;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;

import org.json.JSONException;
import org.json.JSONObject;

/**
 * Shows the dashboard (assets/index.html, the same files as the web version) in a
 * WebView and connects it to the Spresense through native Bluetooth, because
 * Android's WebView has no Web Bluetooth. Everything runs offline.
 *
 * There are two boards, each with its own Bluetooth module: PLANT-SENSOR (soil,
 * SCD40) and PLANT-SOUND (mics, insect AI). The app keeps one link to each.
 *
 * Page -> app : window.AndroidBle.connect() / reconnectBoard(board) / disconnect() / saveCsv(name, text)
 * App -> page : window.__nativeBle({type:"status", board, state, message?, name?})
 *               window.__nativeBle({type:"data", board, text})
 *               window.__nativeBle({type:"rssi", board, value})   signal strength, every ~2 s
 *   board is "sensor" or "sound" ("all" for permission / Bluetooth-off messages).
 */
public class MainActivity extends Activity {

    private static final String TAG = "PlantMonitor";
    private static final String START_URL = "file:///android_asset/index.html";
    private static final int REQ_PERMISSIONS = 1;
    private static final int REQ_ENABLE_BT = 2;

    private WebView web;
    private BleManager bleSensor, bleSound;
    private boolean sensorConnected, soundConnected;
    private boolean pendingConnect;

    /** Forwards one board's Bluetooth events to the page, tagged with the board. */
    private final class BoardLink implements BleManager.Listener {
        final String board;
        BoardLink(String board) { this.board = board; }

        @Override
        public void onStatus(String state, String message, String name) {
            if ("sensor".equals(board)) sensorConnected = "connected".equals(state);
            else soundConnected = "connected".equals(state);
            setKeepScreenOn(sensorConnected || soundConnected);
            sendStatus(board, state, message, name);
        }

        @Override
        public void onData(String text) {
            JSONObject o = new JSONObject();
            try {
                o.put("type", "data");
                o.put("board", board);
                o.put("text", text);
            } catch (JSONException e) {
                Log.w(TAG, "data json", e);
                return;
            }
            sendToPage(o);
        }

        @Override
        public void onRssi(int rssi) {
            JSONObject o = new JSONObject();
            try {
                o.put("type", "rssi");
                o.put("board", board);
                o.put("value", rssi);
            } catch (JSONException e) {
                return;
            }
            sendToPage(o);
        }
    }

    private void disconnectAll() {
        bleSensor.disconnect();
        bleSound.disconnect();
        sensorConnected = soundConnected = false;
    }

    private final BroadcastReceiver bluetoothState = new BroadcastReceiver() {
        @Override
        public void onReceive(Context c, Intent i) {
            int s = i.getIntExtra(BluetoothAdapter.EXTRA_STATE, BluetoothAdapter.ERROR);
            if (s == BluetoothAdapter.STATE_OFF) {
                disconnectAll();
                sendStatus("all", "error", "Bluetooth was turned off. Turn it on and tap Connect devices.", null);
            }
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        getWindow().setStatusBarColor(0xFF10231D);
        getWindow().setNavigationBarColor(0xFF10231D);

        web = new WebView(this);
        setContentView(web);

        // Debug builds: inspect the page from a PC at chrome://inspect
        if ((getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0) {
            WebView.setWebContentsDebuggingEnabled(true);
        }

        WebSettings s = web.getSettings();
        s.setJavaScriptEnabled(true);
        s.setDomStorageEnabled(true);
        s.setAllowContentAccess(false);
        s.setAllowFileAccess(false);   // bundled assets still load; other files do not

        web.setWebViewClient(new WebViewClient() {
            @Override
            public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request) {
                // The dashboard is self-contained: never navigate away from it.
                return !request.getUrl().toString().startsWith("file:///android_asset/");
            }
        });
        web.setWebChromeClient(new WebChromeClient() {
            @Override
            public boolean onConsoleMessage(ConsoleMessage m) {
                Log.d(TAG, "JS: " + m.message() + " (" + m.sourceId() + ":" + m.lineNumber() + ")");
                return true;
            }
        });

        bleSensor = new BleManager(this, new BoardLink("sensor"), "PLANT-SENSOR", false, 0x21);
        bleSound = new BleManager(this, new BoardLink("sound"), "PLANT-SOUND", true, 0x20);   // also finds the old one-board firmware
        web.addJavascriptInterface(new Bridge(), "AndroidBle");
        web.loadUrl(START_URL);

        registerReceiver(bluetoothState, new IntentFilter(BluetoothAdapter.ACTION_STATE_CHANGED));
    }

    @Override
    protected void onDestroy() {
        unregisterReceiver(bluetoothState);
        disconnectAll();
        web.destroy();
        super.onDestroy();
    }

    // ------------------------------------------------------------------ page -> app

    /** Methods called from JavaScript. They run on a background thread. */
    private final class Bridge {
        @JavascriptInterface
        public void connect() {
            runOnUiThread(new Runnable() {
                @Override
                public void run() {
                    startConnect();
                }
            });
        }

        /** board: "sensor" or "sound". */
        @JavascriptInterface
        public void reconnectBoard(final String board) {
            runOnUiThread(new Runnable() {
                @Override
                public void run() {
                    if (!hasPermissions() || !bleSound.isEnabled()) {
                        sendStatus("all", "error", "Bluetooth is off or its permission was removed. Tap Connect devices.", null);
                        return;
                    }
                    if ("sensor".equals(board)) bleSensor.reconnect();
                    else if ("sound".equals(board)) bleSound.reconnect();
                }
            });
        }

        @JavascriptInterface
        public void disconnect() {
            runOnUiThread(new Runnable() {
                @Override
                public void run() {
                    disconnectAll();
                    setKeepScreenOn(false);
                }
            });
        }

        @JavascriptInterface
        public String saveCsv(String name, String text) {
            return CsvSaver.save(MainActivity.this, name, text);
        }
    }

    // ------------------------------------------------------------------ connect flow

    private void startConnect() {
        if (!bleSound.isSupported()) {
            sendStatus("all", "error", "This phone has no Bluetooth Low Energy.", null);
            return;
        }
        if (!hasPermissions()) {
            pendingConnect = true;
            sendStatus("all", "permission", null, null);
            requestPermissions(neededPermissions(), REQ_PERMISSIONS);
            return;
        }
        if (!bleSound.isEnabled()) {
            pendingConnect = true;
            startActivityForResult(new Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE), REQ_ENABLE_BT);
            return;
        }
        if (Build.VERSION.SDK_INT < 31 && !locationOn()) {
            sendStatus("all", "error", "Turn on Location in quick settings. Android 11 and older need it to find "
                    + "Bluetooth devices (the app does not use your location).", null);
            return;
        }
        bleSensor.scanAndConnect();
        bleSound.scanAndConnect();
    }

    private static String[] neededPermissions() {
        if (Build.VERSION.SDK_INT >= 31) {
            return new String[]{Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT};
        }
        return new String[]{Manifest.permission.ACCESS_FINE_LOCATION};
    }

    private boolean hasPermissions() {
        for (String p : neededPermissions()) {
            if (checkSelfPermission(p) != PackageManager.PERMISSION_GRANTED) return false;
        }
        return true;
    }

    private boolean locationOn() {
        LocationManager lm = (LocationManager) getSystemService(Context.LOCATION_SERVICE);
        if (lm == null) return true;
        if (Build.VERSION.SDK_INT >= 28) return lm.isLocationEnabled();
        return lm.isProviderEnabled(LocationManager.GPS_PROVIDER)
                || lm.isProviderEnabled(LocationManager.NETWORK_PROVIDER);
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        if (requestCode != REQ_PERMISSIONS) return;
        boolean wanted = pendingConnect;
        pendingConnect = false;
        if (hasPermissions()) {
            if (wanted) startConnect();
        } else {
            sendStatus("all", "error", "Bluetooth permission was denied. Open Settings › Apps › Plant Monitor › "
                    + "Permissions, allow Nearby devices (or Location), then tap Connect devices.", null);
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQ_ENABLE_BT) return;
        boolean wanted = pendingConnect;
        pendingConnect = false;
        if (bleSound.isEnabled()) {
            if (wanted) startConnect();
        } else {
            sendStatus("all", "error", "Bluetooth is off. Turn it on and tap Connect devices.", null);
        }
    }

    // ------------------------------------------------------------------ app -> page

    private void sendStatus(String board, String state, String message, String name) {
        if ("error".equals(state) && "all".equals(board)) setKeepScreenOn(false);
        JSONObject o = new JSONObject();
        try {
            o.put("type", "status");
            o.put("board", board);
            o.put("state", state);
            if (message != null) o.put("message", message);
            if (name != null) o.put("name", name);
        } catch (JSONException e) {
            Log.w(TAG, "status json", e);
            return;
        }
        sendToPage(o);
    }

    private void sendToPage(JSONObject event) {
        if (web == null) return;
        web.evaluateJavascript("window.__nativeBle && window.__nativeBle(" + event + ");", null);
    }

    /** Keep the screen on while live so readings keep arriving. */
    private void setKeepScreenOn(boolean on) {
        if (on) getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    }
}
