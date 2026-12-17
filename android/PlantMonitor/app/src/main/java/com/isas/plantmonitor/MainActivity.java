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
 * Page -> app : window.AndroidBle.connect() / reconnect() / disconnect() / saveCsv(name, text)
 * App -> page : window.__nativeBle({type:"status", state, message?, name?})
 *               window.__nativeBle({type:"data", text})
 *               window.__nativeBle({type:"rssi", value})   signal strength, every ~2 s
 */
public class MainActivity extends Activity implements BleManager.Listener {

    private static final String TAG = "PlantMonitor";
    private static final String START_URL = "file:///android_asset/index.html";
    private static final int REQ_PERMISSIONS = 1;
    private static final int REQ_ENABLE_BT = 2;

    private WebView web;
    private BleManager ble;
    private boolean pendingConnect;

    private final BroadcastReceiver bluetoothState = new BroadcastReceiver() {
        @Override
        public void onReceive(Context c, Intent i) {
            int s = i.getIntExtra(BluetoothAdapter.EXTRA_STATE, BluetoothAdapter.ERROR);
            if (s == BluetoothAdapter.STATE_OFF) {
                ble.disconnect();
                onStatus("error", "Bluetooth was turned off. Turn it on and tap Connect device.", null);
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

        ble = new BleManager(this, this);
        web.addJavascriptInterface(new Bridge(), "AndroidBle");
        web.loadUrl(START_URL);

        registerReceiver(bluetoothState, new IntentFilter(BluetoothAdapter.ACTION_STATE_CHANGED));
    }

    @Override
    protected void onDestroy() {
        unregisterReceiver(bluetoothState);
        ble.disconnect();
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

        @JavascriptInterface
        public void reconnect() {
            runOnUiThread(new Runnable() {
                @Override
                public void run() {
                    if (!hasPermissions() || !ble.isEnabled()) {
                        onStatus("error", "Bluetooth is off or its permission was removed. Tap Connect device.", null);
                        return;
                    }
                    ble.reconnect();
                }
            });
        }

        @JavascriptInterface
        public void disconnect() {
            runOnUiThread(new Runnable() {
                @Override
                public void run() {
                    ble.disconnect();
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
        if (!ble.isSupported()) {
            onStatus("error", "This phone has no Bluetooth Low Energy.", null);
            return;
        }
        if (!hasPermissions()) {
            pendingConnect = true;
            onStatus("permission", null, null);
            requestPermissions(neededPermissions(), REQ_PERMISSIONS);
            return;
        }
        if (!ble.isEnabled()) {
            pendingConnect = true;
            startActivityForResult(new Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE), REQ_ENABLE_BT);
            return;
        }
        if (Build.VERSION.SDK_INT < 31 && !locationOn()) {
            onStatus("error", "Turn on Location in quick settings. Android 11 and older need it to find "
                    + "Bluetooth devices (the app does not use your location).", null);
            return;
        }
        ble.scanAndConnect();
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
            onStatus("error", "Bluetooth permission was denied. Open Settings › Apps › Plant Monitor › "
                    + "Permissions, allow Nearby devices (or Location), then tap Connect device.", null);
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQ_ENABLE_BT) return;
        boolean wanted = pendingConnect;
        pendingConnect = false;
        if (ble.isEnabled()) {
            if (wanted) startConnect();
        } else {
            onStatus("error", "Bluetooth is off. Turn it on and tap Connect device.", null);
        }
    }

    // ------------------------------------------------------------------ app -> page

    @Override
    public void onStatus(String state, String message, String name) {
        if ("connected".equals(state)) setKeepScreenOn(true);
        else if ("error".equals(state)) setKeepScreenOn(false);
        JSONObject o = new JSONObject();
        try {
            o.put("type", "status");
            o.put("state", state);
            if (message != null) o.put("message", message);
            if (name != null) o.put("name", name);
        } catch (JSONException e) {
            Log.w(TAG, "status json", e);
            return;
        }
        sendToPage(o);
    }

    @Override
    public void onData(String text) {
        JSONObject o = new JSONObject();
        try {
            o.put("type", "data");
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
            o.put("value", rssi);
        } catch (JSONException e) {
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
