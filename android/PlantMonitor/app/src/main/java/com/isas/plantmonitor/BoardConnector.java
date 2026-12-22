package com.isas.plantmonitor;

import android.annotation.SuppressLint;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.os.Handler;
import android.os.Looper;

import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.Map;

/**
 * Finds and connects the two boards with one shared scan (BoardScanner).
 * Order for each board: a link this phone still holds -> the scan -> one blind attempt to the
 * board's fixed address. Also feeds the board list ("picker").
 * All methods run on the main thread.
 */
@SuppressLint("MissingPermission")
final class BoardConnector implements BoardScanner.Listener {

    interface Listener {
        void onStatus(String board, String state, String code, String message);

        /** held: this phone already has a link to it (so it is not visible to scans). */
        void onListed(String address, String name, Integer rssi, boolean held);

        void onListDone(String code);
    }

    static final long SCAN_MS = 12000, LIST_MS = 10000;
    static final long GATHER_MS = 1500;      // after the first board: wait this long for the other

    private final Map<String, BleManager> managers;
    private final Listener listener;
    private final BoardScanner scanner;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final Map<String, String> wanted = new LinkedHashMap<>();            // board -> picked address or ""
    private final Map<String, BluetoothDevice> found = new LinkedHashMap<>();    // waiting to connect
    private final Map<String, BluetoothDevice> seen = new HashMap<>();           // address -> device
    private boolean listing;

    BoardConnector(BluetoothAdapter adapter, Map<String, BleManager> managers, Listener listener) {
        this.managers = managers;
        this.listener = listener;
        scanner = new BoardScanner(adapter, this);
    }

    /** Find this board and connect. savedAddress: the device the user picked before, or "". */
    void connect(String board, String savedAddress) {
        BleManager m = managers.get(board);
        if (m.isConnected()) return;
        BluetoothDevice held = m.heldDevice();
        if (held != null) {
            m.connectDevice(held);
            return;
        }
        found.remove(board);
        wanted.put(board, savedAddress == null ? "" : savedAddress);
        listener.onStatus(board, "scanning", null, null);
        scanner.start(SCAN_MS);
    }

    /** Connect the device the user tapped in the list. */
    void pick(String board, String address) {
        stopList();
        cancel(board);
        BluetoothDevice d = seen.get(address);
        if (d != null) managers.get(board).connectDevice(d);
        else connect(board, address);            // not in this session's list: look for it
    }

    void reconnect(String board, String savedAddress) {
        BleManager m = managers.get(board);
        if (m.isConnected() || m.isBusy()) return;
        if (m.hasDevice()) m.reconnect(); else connect(board, savedAddress);
    }

    void disconnect(String board) {
        cancel(board);
        managers.get(board).disconnect();
    }

    private void cancel(String board) {
        wanted.remove(board);
        found.remove(board);
        if (wanted.isEmpty() && !listing) scanner.stop();
    }

    void bluetoothOff() {
        wanted.clear();
        found.clear();
        listing = false;
        scanner.stop();
        for (BleManager m : managers.values()) m.bluetoothOff();
    }

    // ---- board list

    void startList() {
        listing = true;
        for (BleManager m : managers.values()) {
            BluetoothDevice d = m.heldDevice();
            if (d == null || m.isConnected()) continue;
            seen.put(d.getAddress(), d);
            listener.onListed(d.getAddress(), d.getName(), null, true);
        }
        scanner.start(LIST_MS);
    }

    void stopList() {
        if (!listing) return;
        listing = false;
        if (wanted.isEmpty()) scanner.stop();
        listener.onListDone(null);
    }

    // ---- scan results

    @Override
    public void onBoardSeen(BluetoothDevice d, String name, int rssi) {
        String addr = d.getAddress();
        boolean ours = false;
        for (BleManager m : managers.values()) ours |= m.matches(addr, name);
        ours |= name != null && name.startsWith("PLANT-");
        if (ours) seen.put(addr, d);
        if (listing && ours) listener.onListed(addr, name, rssi, false);
        for (Map.Entry<String, BleManager> e : managers.entrySet()) {
            String board = e.getKey();
            String picked = wanted.get(board);
            if (picked == null || found.containsValue(d)) continue;
            if (!e.getValue().matches(addr, name) && !addr.equalsIgnoreCase(picked)) continue;
            wanted.remove(board);
            found.put(board, d);
            main.removeCallbacks(connectFound);
            if (wanted.isEmpty()) {
                if (!listing) scanner.stop();
                main.post(connectFound);
            } else {
                main.postDelayed(connectFound, GATHER_MS);
            }
            return;
        }
    }

    private final Runnable connectFound = new Runnable() {
        @Override
        public void run() {
            Map<String, BluetoothDevice> now = new LinkedHashMap<>(found);
            found.clear();
            for (Map.Entry<String, BluetoothDevice> e : now.entrySet()) {
                managers.get(e.getKey()).connectDevice(e.getValue());
            }
        }
    };

    @Override
    public void onScanEnded(int errorCode) {
        Map<String, String> missing = new LinkedHashMap<>(wanted);
        wanted.clear();
        for (String board : missing.keySet()) {
            if (errorCode != 0) {
                listener.onStatus(board, "error", "scanFailed", "Bluetooth scan failed (code " + errorCode + ").");
                continue;
            }
            BleManager m = managers.get(board);
            BluetoothDevice d = m.unseenDevice();
            if (d != null) m.tryUnseen(d);
            else listener.onStatus(board, "error", "notFound", board + " board was not found.");
        }
        if (listing) {
            listing = false;
            listener.onListDone(errorCode != 0 ? "scanFailed" : null);
        }
    }

    @Override
    public void onScanDelayed(long ms) {
        String s = String.valueOf((ms + 999) / 1000);
        for (String board : wanted.keySet()) listener.onStatus(board, "scanning", "scanWait", s);
        if (listing) listener.onListDone("scanWait:" + s);
    }
}
