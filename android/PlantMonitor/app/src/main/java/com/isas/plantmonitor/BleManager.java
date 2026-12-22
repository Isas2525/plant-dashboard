package com.isas.plantmonitor;

import android.annotation.SuppressLint;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothGatt;
import android.bluetooth.BluetoothGattCallback;
import android.bluetooth.BluetoothGattCharacteristic;
import android.bluetooth.BluetoothGattDescriptor;
import android.bluetooth.BluetoothGattService;
import android.bluetooth.BluetoothManager;
import android.bluetooth.BluetoothProfile;
import android.bluetooth.BluetoothStatusCodes;
import android.bluetooth.le.BluetoothLeScanner;
import android.bluetooth.le.ScanCallback;
import android.bluetooth.le.ScanRecord;
import android.bluetooth.le.ScanResult;
import android.bluetooth.le.ScanSettings;
import android.content.Context;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;

import java.nio.charset.StandardCharsets;
import java.util.UUID;

/**
 * Finds one Spresense board by its Bluetooth name (PLANT-SOUND or PLANT-SENSOR;
 * the app runs one BleManager per board), connects, and turns on notifications for
 * characteristic 0x4A02 in service 0x3802 (BluetoothMonitor.h). Every notification
 * is one "key=value\n" text line; it is handed to the listener unchanged and the
 * dashboard's protocol.js puts the lines back together into readings.
 *
 * All Listener calls happen on the main thread. Permissions and "Bluetooth is on"
 * are checked by MainActivity before any method here is called.
 */
@SuppressLint("MissingPermission")
final class BleManager {

    interface Listener {
        /** state: scanning | connecting | connected | disconnected | error */
        void onStatus(String state, String message, String name);

        void onData(String text);

        /** Signal strength in dBm, about every 2 s while connected. */
        void onRssi(int rssi);
    }

    /** Name used by the older single-board firmware; the sound manager also accepts it. */
    static final String LEGACY_NAME = "SPR-PERIPHERAL";
    static final UUID SERVICE_UUID = UUID.fromString("00003802-0000-1000-8000-00805f9b34fb");
    static final UUID CHAR_UUID = UUID.fromString("00004a02-0000-1000-8000-00805f9b34fb");
    static final UUID CCCD_UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb");

    private static final String TAG = "PlantBle";
    private static final long SCAN_TIMEOUT_MS = 12000;
    private static final int GATT_ERROR_133 = 133;      // Android's generic "connection failed"
    private static final int MAX_GATT_133_RETRIES = 2;
    private static final long RSSI_INTERVAL_MS = 2000;

    private final Context context;
    private final Listener listener;
    private final String deviceName;   // the one board this manager looks for
    private final boolean acceptLegacy;
    private final String address, addressReversed;   // the board's fixed Bluetooth address
    private final Handler main = new Handler(Looper.getMainLooper());
    private final BluetoothAdapter adapter;

    private BluetoothLeScanner scanner;
    private boolean scanning;
    private BluetoothDevice device;     // remembered for reconnects
    private BluetoothGatt gatt;
    private boolean userClosed;
    private boolean ready;              // notifications are on
    private int gattRetries;

    /**
     * firstAddressByte: the board's fixed address is {firstAddressByte, 84, 06, 14, AB, CD}
     * (BluetoothMonitor.h): 0x20 = sound board (and the old one-board firmware), 0x21 = sensor board.
     */
    BleManager(Context context, Listener listener, String deviceName, boolean acceptLegacy, int firstAddressByte) {
        this.context = context.getApplicationContext();
        this.listener = listener;
        this.deviceName = deviceName;
        this.acceptLegacy = acceptLegacy;
        String b = String.format("%02X", firstAddressByte & 0xFF);
        this.address = b + ":84:06:14:AB:CD";          // as written in the sketch
        this.addressReversed = "CD:AB:14:06:84:" + b;  // as Android usually shows it (LSB first on air)
        BluetoothManager bm = (BluetoothManager) context.getSystemService(Context.BLUETOOTH_SERVICE);
        adapter = bm != null ? bm.getAdapter() : null;
    }

    boolean isSupported() {
        return adapter != null;
    }

    boolean isEnabled() {
        return adapter != null && adapter.isEnabled();
    }

    /** Fresh search for the board, then connect. */
    void scanAndConnect() {
        stopScan();
        closeGatt();
        userClosed = false;
        device = null;
        gattRetries = 0;
        scanner = adapter.getBluetoothLeScanner();
        if (scanner == null) {
            status("error", "Bluetooth is off. Turn it on and tap Connect devices.", null);
            return;
        }
        ScanSettings settings = new ScanSettings.Builder()
                .setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY)
                .build();
        scanning = true;
        status("scanning", null, null);
        // No hardware filter: some phones drop name filters when the name is only in
        // the scan response. Results are checked in isOurBoard() instead.
        scanner.startScan(null, settings, scanCallback);
        main.postDelayed(scanTimeout, SCAN_TIMEOUT_MS);
    }

    /** Connect straight to a board the user picked from the list (no name check). */
    void connectAddress(String addr) {
        stopScan();
        closeGatt();
        userClosed = false;
        gattRetries = 0;
        try {
            device = adapter.getRemoteDevice(addr);
        } catch (IllegalArgumentException e) {
            status("error", "Bad Bluetooth address " + addr, null);
            return;
        }
        connectGatt();
    }

    /** Address of the board on this link (null when none). */
    String address() {
        return device != null ? device.getAddress() : null;
    }

    /** Connect again to the board found last time (used after a dropped link). */
    void reconnect() {
        userClosed = false;
        gattRetries = 0;
        if (device == null) {
            scanAndConnect();
        } else {
            connectGatt();
        }
    }

    /** User pressed Disconnect, or the app is closing. */
    void disconnect() {
        userClosed = true;
        stopScan();
        closeGatt();
    }

    // ------------------------------------------------------------------ scanning

    private final Runnable scanTimeout = new Runnable() {
        @Override
        public void run() {
            if (!scanning) return;
            stopScan();
            status("error", deviceName + " was not found. Check the board is on, close nRF Connect "
                    + "(each board accepts only one connection), then tap Connect devices again.", null);
        }
    };

    private final ScanCallback scanCallback = new ScanCallback() {
        @Override
        public void onScanResult(int callbackType, ScanResult result) {
            if (!scanning || !isOurBoard(result)) return;
            stopScan();
            device = result.getDevice();
            Log.i(TAG, "Found " + device.getAddress() + ", rssi " + result.getRssi());
            main.post(new Runnable() {
                @Override
                public void run() {
                    connectGatt();
                }
            });
        }

        @Override
        public void onScanFailed(int errorCode) {
            scanning = false;
            main.removeCallbacks(scanTimeout);
            status("error", "Bluetooth scan failed (code " + errorCode
                    + "). Turn Bluetooth off and on, then try again.", null);
        }
    };

    /**
     * Both boards use the same service, so the fixed address (or else the name) tells them
     * apart. The address works even when the board's name is not in its advertising
     * packet, or Android still shows a cached old name for that address.
     */
    private boolean isOurBoard(ScanResult r) {
        String addr = r.getDevice().getAddress();
        if (addr != null && (addr.equalsIgnoreCase(address) || addr.equalsIgnoreCase(addressReversed))) return true;
        ScanRecord rec = r.getScanRecord();
        String name = rec != null ? rec.getDeviceName() : null;
        if (name == null) name = r.getDevice().getName();
        if (name == null) return false;
        return deviceName.equals(name) || (acceptLegacy && LEGACY_NAME.equals(name));
    }

    private void stopScan() {
        main.removeCallbacks(scanTimeout);
        if (!scanning) return;
        scanning = false;
        try {
            if (scanner != null && adapter.isEnabled()) scanner.stopScan(scanCallback);
        } catch (RuntimeException e) {   // Bluetooth switched off mid-scan
            Log.w(TAG, "stopScan", e);
        }
    }

    // ------------------------------------------------------------------ GATT

    private void connectGatt() {
        if (device == null || userClosed) return;
        closeGatt();
        status("connecting", null, null);
        gatt = device.connectGatt(context, false, gattCallback, BluetoothDevice.TRANSPORT_LE);
        if (gatt == null) status("disconnected", "Could not start the connection.", null);
    }

    private void closeGatt() {
        ready = false;
        main.removeCallbacks(rssiPoll);
        if (gatt != null) {
            BluetoothGatt g = gatt;
            gatt = null;
            g.disconnect();
            g.close();
        }
    }

    /** Give up on this link; the dashboard decides whether to call reconnect(). */
    private void fail(BluetoothGatt g, String why) {
        Log.w(TAG, why);
        if (g != gatt) return;
        closeGatt();
        if (!userClosed) status("disconnected", why, null);
    }

    private final BluetoothGattCallback gattCallback = new BluetoothGattCallback() {
        @Override
        public void onConnectionStateChange(final BluetoothGatt g, final int st, final int newState) {
            main.post(new Runnable() {
                @Override
                public void run() {
                    handleConnectionState(g, st, newState);
                }
            });
        }

        @Override
        public void onServicesDiscovered(final BluetoothGatt g, final int st) {
            main.post(new Runnable() {
                @Override
                public void run() {
                    handleServices(g, st);
                }
            });
        }

        @Override
        public void onDescriptorWrite(final BluetoothGatt g, final BluetoothGattDescriptor d, final int st) {
            main.post(new Runnable() {
                @Override
                public void run() {
                    if (g != gatt || !CCCD_UUID.equals(d.getUuid())) return;
                    if (st == BluetoothGatt.GATT_SUCCESS) {
                        ready = true;
                        gattRetries = 0;
                        status("connected", null, deviceName());
                        startRssiPolling();
                    } else {
                        fail(g, "Could not turn on notifications (status " + st + ").");
                    }
                }
            });
        }

        @Override
        public void onReadRemoteRssi(final BluetoothGatt g, final int rssi, final int st) {
            if (st != BluetoothGatt.GATT_SUCCESS) return;
            main.post(new Runnable() {
                @Override
                public void run() {
                    if (ready && g == gatt) listener.onRssi(rssi);
                }
            });
        }

        // Android 13+ delivers the value here. Overriding it means the old method below
        // is not used on those phones; the version check there is a second guard so a
        // line can never be delivered twice.
        @Override
        public void onCharacteristicChanged(BluetoothGatt g, BluetoothGattCharacteristic c, byte[] value) {
            deliver(g, c, value);
        }

        @Override
        @SuppressWarnings("deprecation")
        public void onCharacteristicChanged(BluetoothGatt g, BluetoothGattCharacteristic c) {
            if (Build.VERSION.SDK_INT >= 33) return;
            deliver(g, c, c.getValue());
        }
    };

    private void handleConnectionState(final BluetoothGatt g, int st, int newState) {
        if (g != gatt) return;   // callback from a link we already closed
        if (newState == BluetoothProfile.STATE_CONNECTED) {
            if (st != BluetoothGatt.GATT_SUCCESS) {
                fail(g, "Connection error (status " + st + ").");
                return;
            }
            // A short pause before discovery avoids failures on some phones.
            main.postDelayed(new Runnable() {
                @Override
                public void run() {
                    if (g == gatt && !g.discoverServices()) fail(g, "Service discovery could not start.");
                }
            }, 300);
            return;
        }
        if (newState == BluetoothProfile.STATE_DISCONNECTED) {
            boolean wasReady = ready;
            closeGatt();
            if (userClosed) return;
            if (!wasReady && st == GATT_ERROR_133 && gattRetries < MAX_GATT_133_RETRIES) {
                gattRetries++;
                Log.w(TAG, "GATT 133 while connecting, retry " + gattRetries);
                main.postDelayed(new Runnable() {
                    @Override
                    public void run() {
                        connectGatt();
                    }
                }, 600);
                return;
            }
            status("disconnected", "Link lost (status " + st + ").", null);
        }
    }

    private void handleServices(BluetoothGatt g, int st) {
        if (g != gatt) return;
        if (st != BluetoothGatt.GATT_SUCCESS) {
            fail(g, "Service discovery failed (status " + st + ").");
            return;
        }
        BluetoothGattService svc = g.getService(SERVICE_UUID);
        BluetoothGattCharacteristic ch = svc != null ? svc.getCharacteristic(CHAR_UUID) : null;
        if (ch == null) {
            // Not a link problem, so retrying would not help.
            userClosed = true;
            closeGatt();
            status("error", "Connected, but the sensor service 0x3802 is missing. "
                    + "Is the Bluetooth sketch running on the board?", null);
            return;
        }
        if (!g.setCharacteristicNotification(ch, true)) {
            fail(g, "Could not enable notifications.");
            return;
        }
        BluetoothGattDescriptor cccd = ch.getDescriptor(CCCD_UUID);
        if (cccd == null) {
            ready = true;   // nothing to write; notifications may already flow
            status("connected", null, deviceName());
            startRssiPolling();
            return;
        }
        boolean started;
        if (Build.VERSION.SDK_INT >= 33) {
            started = g.writeDescriptor(cccd, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE)
                    == BluetoothStatusCodes.SUCCESS;
        } else {
            started = writeDescriptorLegacy(g, cccd);
        }
        if (!started) fail(g, "Could not write the notification setting.");
    }

    @SuppressWarnings("deprecation")
    private static boolean writeDescriptorLegacy(BluetoothGatt g, BluetoothGattDescriptor d) {
        d.setValue(BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE);
        return g.writeDescriptor(d);
    }

    private void deliver(final BluetoothGatt g, BluetoothGattCharacteristic c, byte[] value) {
        if (value == null || !CHAR_UUID.equals(c.getUuid())) return;
        final String text = new String(value, StandardCharsets.UTF_8);
        main.post(new Runnable() {
            @Override
            public void run() {
                if (ready && g == gatt) listener.onData(text);
            }
        });
    }

    // ------------------------------------------------------------------ signal strength

    private final Runnable rssiPoll = new Runnable() {
        @Override
        public void run() {
            if (!ready || gatt == null) return;
            gatt.readRemoteRssi();
            main.postDelayed(this, RSSI_INTERVAL_MS);
        }
    };

    private void startRssiPolling() {
        main.removeCallbacks(rssiPoll);
        main.post(rssiPoll);
    }

    private String deviceName() {
        String n = device != null ? device.getName() : null;
        return n != null ? n : deviceName;
    }

    private void status(final String state, final String message, final String name) {
        if (Looper.myLooper() == main.getLooper()) {
            listener.onStatus(state, message, name);
        } else {
            main.post(new Runnable() {
                @Override
                public void run() {
                    listener.onStatus(state, message, name);
                }
            });
        }
    }
}
