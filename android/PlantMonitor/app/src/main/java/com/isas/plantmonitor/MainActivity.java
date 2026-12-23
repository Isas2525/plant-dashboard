package com.isas.plantmonitor;

import android.Manifest;
import android.app.Activity;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothManager;
import android.content.SharedPreferences;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.location.LocationManager;
import android.media.AudioManager;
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

import java.util.LinkedHashMap;
import java.util.Map;

/**
 * Shows the dashboard (assets/index.html, the same files as the web version) in a
 * WebView and connects it to the Spresense through native Bluetooth, because
 * Android's WebView has no Web Bluetooth. Everything runs offline.
 *
 * There are two boards, each with its own Bluetooth module: PLANT-SENSOR (soil,
 * SCD40) and PLANT-SOUND (mics, insect AI). The app keeps one link to each.
 *
 * Page -> app : window.AndroidBle.connect()                    both boards (picked address, else search)
 *               window.AndroidBle.connectBoard(board, address)  one board, the device the user picked
 *               window.AndroidBle.disconnectBoard(board) / disconnect() / reconnectBoard(board)
 *               window.AndroidBle.setClock(board)               send the phone's time to that board
 *               window.AndroidBle.scanBoards() / stopScanBoards()  list nearby plant boards
 *               window.AndroidBle.saveCsv(name, text)
 *               window.AndroidBle.speak(text, "ja" | "en") / stopSpeaking()   read aloud
 * App -> page : window.__nativeBle({type:"status", board, state, code?, message?, name?, address?})
 *               window.__nativeBle({type:"found", address, name, rssi, held})   from scanBoards()
 *               window.__nativeBle({type:"scanDone"})
 *               window.__nativeBle({type:"data", board, text})
 *               window.__nativeBle({type:"rssi", board, value})   signal strength, every ~2 s
 *               window.__nativeBle({type:"speech", state:"start"|"done"|"error", code?})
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
    private Runnable pendingAction;            // runs once Bluetooth is allowed and on
    private SharedPreferences prefs;          // the address the user picked for each board
    private BoardConnector connector;
    private Speaker speaker;

    /** Forwards one board's Bluetooth events to the page, tagged with the board. */
    private final class BoardLink implements BleManager.Listener {
        final String board;
        BoardLink(String board) { this.board = board; }

        @Override
        public void onStatus(String state, String code, String message, String name) {
            if ("sensor".equals(board)) sensorConnected = "connected".equals(state);
            else soundConnected = "connected".equals(state);
            setKeepScreenOn(sensorConnected || soundConnected);
            if ("connected".equals(state)) {
                BleManager m = "sensor".equals(board) ? bleSensor : bleSound;
                sendStatus(board, state, code, message, name, m.address());
            } else {
                sendStatus(board, state, code, message, name, null);
            }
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
        connector.stopList();
        connector.disconnect("sensor");
        connector.disconnect("sound");
        sensorConnected = soundConnected = false;
    }

    private final BroadcastReceiver bluetoothState = new BroadcastReceiver() {
        @Override
        public void onReceive(Context c, Intent i) {
            int s = i.getIntExtra(BluetoothAdapter.EXTRA_STATE, BluetoothAdapter.ERROR);
            if (s == BluetoothAdapter.STATE_OFF) {
                connector.bluetoothOff();
                sensorConnected = soundConnected = false;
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

        bleSensor = new BleManager(this, new BoardLink("sensor"), "PLANT-SENSOR", false, 0x21, false);
        bleSound = new BleManager(this, new BoardLink("sound"), "PLANT-SOUND", true, 0x20, true);   // also finds the old one-board firmware
        Map<String, BleManager> managers = new LinkedHashMap<>();
        managers.put("sensor", bleSensor);
        managers.put("sound", bleSound);
        BluetoothManager bm = (BluetoothManager) getSystemService(Context.BLUETOOTH_SERVICE);
        connector = new BoardConnector(bm != null ? bm.getAdapter() : null, managers, connectorEvents);
        prefs = getSharedPreferences("boards", MODE_PRIVATE);
        setVolumeControlStream(AudioManager.STREAM_MUSIC);   // volume keys change the reading voice
        speaker = new Speaker(this, new Speaker.Listener() {
            @Override
            public void onSpeech(String state, String code) {
                JSONObject o = new JSONObject();
                try {
                    o.put("type", "speech");
                    o.put("state", state);
                    if (code != null) o.put("code", code);
                } catch (JSONException e) {
                    return;
                }
                sendToPage(o);
            }
        });
        speaker.prepare();
        web.addJavascriptInterface(new Bridge(), "AndroidBle");
        web.loadUrl(START_URL);

        registerReceiver(bluetoothState, new IntentFilter(BluetoothAdapter.ACTION_STATE_CHANGED));
    }

    @Override
    protected void onDestroy() {
        unregisterReceiver(bluetoothState);
        speaker.shutdown();
        disconnectAll();
        web.destroy();
        web = null;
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

        /** Connect one board to the device the user picked (and remember it). */
        @JavascriptInterface
        public void connectBoard(final String board, final String address) {
            runOnUiThread(new Runnable() {
                @Override
                public void run() {
                    ensureReady(new Runnable() {
                        @Override
                        public void run() {
                            prefs.edit().putString(board, address).apply();
                            connector.pick(board, address);
                        }
                    });
                }
            });
        }

        @JavascriptInterface
        public void disconnectBoard(final String board) {
            runOnUiThread(new Runnable() {
                @Override
                public void run() {
                    connector.disconnect(board);
                    if ("sensor".equals(board)) sensorConnected = false; else soundConnected = false;
                    setKeepScreenOn(sensorConnected || soundConnected);
                }
            });
        }

        /** The board's clock is off (clk= line): send it this phone's time. */
        @JavascriptInterface
        public void setClock(final String board) {
            runOnUiThread(new Runnable() {
                @Override
                public void run() {
                    ("sensor".equals(board) ? bleSensor : bleSound).setClock();
                }
            });
        }

        /** List nearby plant boards for the picker (results arrive as "found" events). */
        @JavascriptInterface
        public void scanBoards() {
            runOnUiThread(new Runnable() {
                @Override
                public void run() {
                    ensureReady(new Runnable() {
                        @Override
                        public void run() {
                            connector.startList();
                        }
                    });
                }
            });
        }

        @JavascriptInterface
        public void stopScanBoards() {
            runOnUiThread(new Runnable() {
                @Override
                public void run() {
                    connector.stopList();
                }
            });
        }

        /** The address remembered for a board ("" when none). */
        @JavascriptInterface
        public String savedAddress(String board) {
            return prefs.getString(board, "");
        }

        /** board: "sensor" or "sound". */
        @JavascriptInterface
        public void reconnectBoard(final String board) {
            runOnUiThread(new Runnable() {
                @Override
                public void run() {
                    if (!hasPermissions() || !bleSound.isEnabled()) {
                        sendStatus("all", "error", "Bluetooth is off or its permission was removed. Tap Connect.", null);
                        return;
                    }
                    connector.reconnect(board, prefs.getString(board, ""));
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

        /** Read a sentence aloud; lang is "ja" or "en". Progress comes back as "speech" events. */
        @JavascriptInterface
        public void speak(final String text, final String lang) {
            runOnUiThread(new Runnable() {
                @Override
                public void run() {
                    if (web != null) speaker.speak(text, lang);
                }
            });
        }

        @JavascriptInterface
        public void stopSpeaking() {
            runOnUiThread(new Runnable() {
                @Override
                public void run() {
                    speaker.stop();
                }
            });
        }
    }

    // ------------------------------------------------------------------ connect flow

    /** Both boards, with one shared search. */
    private void startConnect() {
        ensureReady(new Runnable() {
            @Override
            public void run() {
                for (String board : new String[]{"sensor", "sound"}) connector.connect(board, prefs.getString(board, ""));
            }
        });
    }

    private final BoardConnector.Listener connectorEvents = new BoardConnector.Listener() {
        @Override
        public void onStatus(String board, String state, String code, String message) {
            sendStatus(board, state, code, message, null, null);
        }

        @Override
        public void onListed(String address, String name, Integer rssi, boolean held) {
            JSONObject o = new JSONObject();
            try {
                o.put("type", "found");
                o.put("address", address);
                if (name != null) o.put("name", name);
                if (rssi != null) o.put("rssi", rssi.intValue());
                if (held) o.put("held", true);
            } catch (JSONException e) {
                return;
            }
            sendToPage(o);
        }

        @Override
        public void onListDone(String code) {
            JSONObject o = new JSONObject();
            try {
                o.put("type", "scanDone");
                if (code != null) o.put("code", code);
            } catch (JSONException e) {
                return;
            }
            sendToPage(o);
        }
    };

    /** Runs action once permission is granted and Bluetooth is on (asks for both if needed). */
    private void ensureReady(Runnable action) {
        if (!bleSound.isSupported()) {
            sendStatus("all", "error", "This phone has no Bluetooth Low Energy.", null);
            return;
        }
        if (!hasPermissions()) {
            pendingAction = action;
            sendStatus("all", "permission", null, null);
            requestPermissions(neededPermissions(), REQ_PERMISSIONS);
            return;
        }
        if (!bleSound.isEnabled()) {
            pendingAction = action;
            startActivityForResult(new Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE), REQ_ENABLE_BT);
            return;
        }
        if (Build.VERSION.SDK_INT < 31 && !locationOn()) {
            sendStatus("all", "error", "Turn on Location in quick settings. Android 11 and older need it to find "
                    + "Bluetooth devices (the app does not use your location).", null);
            return;
        }
        action.run();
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
        Runnable wanted = pendingAction;
        pendingAction = null;
        if (hasPermissions()) {
            if (wanted != null) ensureReady(wanted);
        } else {
            sendStatus("all", "error", "Bluetooth permission was denied. Open Settings › Apps › Plant Monitor › "
                    + "Permissions, allow Nearby devices (or Location), then tap Connect devices.", null);
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQ_ENABLE_BT) return;
        Runnable wanted = pendingAction;
        pendingAction = null;
        if (bleSound.isEnabled()) {
            if (wanted != null) ensureReady(wanted);
        } else {
            sendStatus("all", "error", "Bluetooth is off. Turn it on and tap Connect devices.", null);
        }
    }

    // ------------------------------------------------------------------ app -> page

    private void sendStatus(String board, String state, String message, String name) {
        sendStatus(board, state, null, message, name, null);
    }

    private void sendStatus(String board, String state, String code, String message, String name, String address) {
        if ("error".equals(state) && "all".equals(board)) setKeepScreenOn(false);
        JSONObject o = new JSONObject();
        try {
            o.put("type", "status");
            o.put("board", board);
            o.put("state", state);
            if (code != null) o.put("code", code);
            if (message != null) o.put("message", message);
            if (name != null) o.put("name", name);
            if (address != null) o.put("address", address);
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
