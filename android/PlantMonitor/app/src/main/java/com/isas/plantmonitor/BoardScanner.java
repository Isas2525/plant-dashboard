package com.isas.plantmonitor;

import android.annotation.SuppressLint;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.le.BluetoothLeScanner;
import android.bluetooth.le.ScanCallback;
import android.bluetooth.le.ScanRecord;
import android.bluetooth.le.ScanResult;
import android.bluetooth.le.ScanSettings;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.util.Log;

import java.util.ArrayDeque;
import java.util.List;

/**
 * The app's only Bluetooth search. Everything that looks for boards (Connect both, the
 * board list) uses this one scan, because Android silently returns nothing when an app
 * starts more than 5 scans in 30 seconds. Starts are counted here and delayed when needed.
 */
@SuppressLint("MissingPermission")
final class BoardScanner {

    interface Listener {
        void onBoardSeen(BluetoothDevice device, String name, int rssi);

        /** The scan ended: time is up (code 0) or Android refused it (code > 0). */
        void onScanEnded(int errorCode);

        /** Android's scan limit is near: the scan starts by itself after this many ms. */
        void onScanDelayed(long ms);
    }

    private static final String TAG = "PlantScan";
    static final int MAX_STARTS = 4;                 // Android allows 5; keep one spare
    static final long WINDOW_MS = 31000;

    private final BluetoothAdapter adapter;
    private final Listener listener;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final ArrayDeque<Long> starts = new ArrayDeque<>();
    private BluetoothLeScanner scanner;
    private boolean running, waiting;
    private long durationMs;

    BoardScanner(BluetoothAdapter adapter, Listener listener) {
        this.adapter = adapter;
        this.listener = listener;
    }

    /** Starts a scan, or lets the running one go on for another durationMs. */
    void start(long durationMs) {
        this.durationMs = durationMs;
        if (running) {                               // already searching: no new start needed
            main.removeCallbacks(timeout);
            main.postDelayed(timeout, durationMs);
            return;
        }
        if (waiting) return;
        long wait = waitMs(starts, SystemClock.elapsedRealtime());
        if (wait > 0) {
            waiting = true;
            listener.onScanDelayed(wait);
            main.postDelayed(begin, wait);
        } else {
            begin.run();
        }
    }

    boolean isActive() {
        return running || waiting;
    }

    void stop() {
        main.removeCallbacks(timeout);
        main.removeCallbacks(begin);
        waiting = false;
        if (!running) return;
        running = false;
        try {
            if (scanner != null && adapter.isEnabled()) scanner.stopScan(callback);
        } catch (RuntimeException e) {               // Bluetooth switched off mid-scan
            Log.w(TAG, "stopScan", e);
        }
    }

    /** How long to wait before the next start is allowed; drops old entries. */
    static long waitMs(ArrayDeque<Long> starts, long now) {
        while (!starts.isEmpty() && now - starts.peekFirst() >= WINDOW_MS) starts.removeFirst();
        return starts.size() < MAX_STARTS ? 0 : WINDOW_MS - (now - starts.peekFirst());
    }

    private final Runnable begin = new Runnable() {
        @Override
        public void run() {
            waiting = false;
            scanner = adapter.isEnabled() ? adapter.getBluetoothLeScanner() : null;
            if (scanner == null) {
                listener.onScanEnded(-1);
                return;
            }
            starts.addLast(SystemClock.elapsedRealtime());
            running = true;
            // No filter: the boards advertise only their name, and some phones drop name filters.
            scanner.startScan(null, new ScanSettings.Builder()
                    .setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build(), callback);
            main.postDelayed(timeout, durationMs);
        }
    };

    private final Runnable timeout = new Runnable() {
        @Override
        public void run() {
            stop();
            listener.onScanEnded(0);
        }
    };

    private final ScanCallback callback = new ScanCallback() {
        @Override
        public void onScanResult(int type, ScanResult r) {
            deliver(r);
        }

        @Override
        public void onBatchScanResults(List<ScanResult> results) {   // some phones batch anyway
            for (ScanResult r : results) deliver(r);
        }

        @Override
        public void onScanFailed(final int errorCode) {
            main.post(new Runnable() {
                @Override
                public void run() {
                    main.removeCallbacks(timeout);
                    running = false;
                    listener.onScanEnded(errorCode > 0 ? errorCode : 99);
                }
            });
        }
    };

    private void deliver(final ScanResult r) {
        main.post(new Runnable() {
            @Override
            public void run() {
                if (!running) return;
                ScanRecord rec = r.getScanRecord();
                String name = rec != null ? rec.getDeviceName() : null;
                if (name == null) name = r.getDevice().getName();
                listener.onBoardSeen(r.getDevice(), name, r.getRssi());
            }
        });
    }
}
