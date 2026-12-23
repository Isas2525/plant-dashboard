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
import android.content.Context;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.util.Log;

import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;
import java.util.Set;
import java.util.UUID;

/**
 * One board's Bluetooth link: connects to a device that BoardConnector found, turns on
 * notifications for characteristic 0x4A02 in service 0x3802 (BluetoothMonitor.h) and hands
 * every packet to the listener unchanged; the dashboard's protocol.js decodes them.
 *
 * While connected it writes the notification switch again every 2 s. That is the heartbeat
 * the board watches: when it stops, the board shows "not connected" and frees the link.
 *
 * All Listener calls happen on the main thread. Permissions and "Bluetooth is on"
 * are checked by MainActivity before any method here is called.
 */
@SuppressLint("MissingPermission")
final class BleManager {

    interface Listener {
        /**
         * state: scanning | connecting | connected | disconnected | error
         * code (may be null): notFound | pairing | noService | scanFailed | scanWait
         */
        void onStatus(String state, String code, String message, String name);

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
    private static final int GATT_ERROR_133 = 133;      // Android's generic "connection failed"
    private static final int MAX_GATT_133_RETRIES = 2;
    private static final long RSSI_INTERVAL_MS = 2000;
    static final long BEAT_INTERVAL_MS = 2000;           // the board gives up after 8 s without one
    static final long CONNECT_TIMEOUT_MS = 12000;        // Android itself waits 30 s
    static final long LAST_TRY_TIMEOUT_MS = 8000;
    static final long SILENCE_MS = 15000;                // both boards send every second
    static final long CLOSE_WAIT_MS = 1500;

    private final Context context;
    private final Listener listener;
    private final String deviceName;   // the one board this manager looks for
    private final boolean acceptLegacy;
    private final String address, addressReversed;   // the board's fixed Bluetooth address
    private final Handler main = new Handler(Looper.getMainLooper());
    private final BluetoothAdapter adapter;

    private final BluetoothManager manager;
    private final boolean fast;         // ask Android for a short connection interval
    private final String otherAddress;  // the other board's fixed address, never ours

    private BluetoothDevice device;     // remembered for reconnects
    private BluetoothGatt gatt;
    private BluetoothGatt closing;      // old link: disconnect sent, waiting for Android to confirm
    private boolean connectWhenClosed;
    private boolean userClosed;
    private boolean ready;              // notifications are on
    private boolean lastTry;            // connecting blind to a board no scan has seen
    private int gattRetries, pairingFails;
    private boolean subscribing;
    private long lastDataAt;
    private BluetoothGattDescriptor beatDescriptor;

    /**
     * firstAddressByte: the board's fixed address is {firstAddressByte, 84, 06, 14, AB, CD}
     * (BluetoothMonitor.h): 0x20 = sound board (and the old one-board firmware), 0x21 = sensor board.
     */
    BleManager(Context context, Listener listener, String deviceName, boolean acceptLegacy, int firstAddressByte, boolean fast) {
        this.context = context.getApplicationContext();
        this.listener = listener;
        this.deviceName = deviceName;
        this.acceptLegacy = acceptLegacy;
        String b = String.format("%02X", firstAddressByte & 0xFF);
        this.fast = fast;
        this.otherAddress = "CD:AB:14:06:84:" + (firstAddressByte == 0x20 ? "21" : "20");
        this.address = b + ":84:06:14:AB:CD";          // as written in the sketch
        this.addressReversed = "CD:AB:14:06:84:" + b;  // as Android usually shows it (LSB first on air)
        manager = (BluetoothManager) context.getSystemService(Context.BLUETOOTH_SERVICE);
        adapter = manager != null ? manager.getAdapter() : null;
    }

    boolean isSupported() {
        return adapter != null;
    }

    boolean isEnabled() {
        return adapter != null && adapter.isEnabled();
    }

    /**
     * Is this device our board? The fixed address decides; the name only counts for other
     * addresses, because Android may still show a cached old name.
     */
    boolean matches(String addr, String name) {
        if (addr != null) {
            if (addr.equalsIgnoreCase(address) || addr.equalsIgnoreCase(addressReversed)) return true;
            if (addr.equalsIgnoreCase(otherAddress)) return false;
        }
        return deviceName.equals(name) || (acceptLegacy && LEGACY_NAME.equals(name));
    }

    /** Our board, when this phone still holds a link to it. It then does not show up in scans. */
    BluetoothDevice heldDevice() {
        if (manager == null) return null;
        for (BluetoothDevice d : manager.getConnectedDevices(BluetoothProfile.GATT)) {
            if (matches(d.getAddress(), d.getName())) return d;
        }
        return null;
    }

    /** A device to try when no scan has seen the board: paired before, or its fixed address. */
    BluetoothDevice unseenDevice() {
        Set<BluetoothDevice> bonded = adapter.getBondedDevices();
        if (bonded != null) {
            for (BluetoothDevice d : bonded) if (matches(d.getAddress(), d.getName())) return d;
        }
        // The boards use a "random" type address. The older getRemoteDevice() assumes
        // "public" and can never reach them, so this needs Android 13.
        if (Build.VERSION.SDK_INT >= 33) {
            return adapter.getRemoteLeDevice(addressReversed, BluetoothDevice.ADDRESS_TYPE_RANDOM);
        }
        return null;
    }

    boolean isConnected() {
        return ready;
    }

    boolean isBusy() {
        return gatt != null;
    }

    boolean hasDevice() {
        return device != null;
    }

    /** Connect to a device from a scan (or one the phone already holds). */
    void connectDevice(BluetoothDevice d) {
        begin(d, false);
    }

    /** One blind attempt; when it fails the board is reported as "not found". */
    void tryUnseen(BluetoothDevice d) {
        begin(d, true);
    }

    private void begin(BluetoothDevice d, boolean last) {
        userClosed = false;
        gattRetries = 0;
        pairingFails = 0;
        lastTry = last;
        device = d;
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
        lastTry = false;
        connectGatt();
    }

    /** User pressed Disconnect, or the app is closing. */
    void disconnect() {
        userClosed = true;
        connectWhenClosed = false;
        closeGatt();
    }

    /** Bluetooth was switched off: nothing will confirm a disconnect any more. */
    void bluetoothOff() {
        disconnect();
        finishClose();
    }

    // ------------------------------------------------------------------ GATT

    private void connectGatt() {
        if (device == null || userClosed) return;
        closeGatt();
        status("connecting", null, null, null);
        if (closing != null) {          // let the old link end first, or Android mixes them up
            connectWhenClosed = true;
            return;
        }
        openGatt();
    }

    private void openGatt() {
        connectWhenClosed = false;
        if (device == null || userClosed) return;
        subscribing = false;
        gatt = device.connectGatt(context, false, gattCallback, BluetoothDevice.TRANSPORT_LE);
        if (gatt == null) {
            status("disconnected", null, "Could not start the connection.", null);
            return;
        }
        main.postDelayed(connectTimeout, lastTry ? LAST_TRY_TIMEOUT_MS : CONNECT_TIMEOUT_MS);
    }

    private final Runnable connectTimeout = new Runnable() {
        @Override
        public void run() {
            if (gatt != null && !ready) fail(gatt, "No answer from " + deviceName + ".");
        }
    };

    /**
     * Ends the link properly: close() only after Android confirms the disconnect. Closing at
     * once can leave the radio link up, and then the board keeps showing "connected" and no
     * scan can find it.
     */
    private void closeGatt() {
        ready = false;
        beatDescriptor = null;
        main.removeCallbacks(rssiPoll);
        main.removeCallbacks(beat);
        main.removeCallbacks(clockSend);
        main.removeCallbacks(connectTimeout);
        if (gatt == null) return;
        finishClose();                  // at most one old link at a time
        closing = gatt;
        gatt = null;
        closing.disconnect();
        main.postDelayed(closeTimeout, CLOSE_WAIT_MS);
    }

    private final Runnable closeTimeout = new Runnable() {
        @Override
        public void run() {
            finishClose();
        }
    };

    private void finishClose() {
        main.removeCallbacks(closeTimeout);
        if (closing == null) return;
        closing.close();
        closing = null;
        if (connectWhenClosed) openGatt();
    }

    /** Give up on this link; the dashboard decides whether to call reconnect(). */
    private void fail(BluetoothGatt g, String why) {
        Log.w(TAG, why);
        if (g != gatt) return;
        closeGatt();
        reportLost(why);
    }

    private void reportLost(String why) {
        if (userClosed) return;
        if (lastTry) {
            device = null;
            status("error", "notFound", deviceName + " was not found.", null);
        } else {
            status("disconnected", null, why, null);
        }
    }

    /** The phone and the board no longer agree on their pairing keys. */
    private void pairingProblem(int st) {
        userClosed = true;
        closeGatt();
        status("error", "pairing", "Pairing with " + deviceName + " failed (status " + st + ").", null);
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
                    if (g != gatt || ready || !CCCD_UUID.equals(d.getUuid())) return;   // ready: a heartbeat
                    if (st == BluetoothGatt.GATT_SUCCESS) {
                        beatDescriptor = d;
                        nowReady(g);
                    } else if (st == 5 || st == 8 || st == 15 || st == 137) {   // authentication / encryption
                        pairingProblem(st);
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
        if (g == closing) {
            if (newState == BluetoothProfile.STATE_DISCONNECTED) finishClose();
            return;
        }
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
            boolean wasReady = ready, wasSubscribing = subscribing;
            closeGatt();
            finishClose();       // already disconnected: nothing to wait for
            if (userClosed) return;
            if (!wasReady && wasSubscribing && ++pairingFails >= 2) {   // thrown out while pairing, twice
                pairingProblem(st);
                return;
            }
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
            reportLost("Link lost (status " + st + ").");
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
            status("error", "noService", "Connected, but the sensor service 0x3802 is missing. "
                    + "Is the Bluetooth sketch running on the board?", null);
            return;
        }
        if (!g.setCharacteristicNotification(ch, true)) {
            fail(g, "Could not enable notifications.");
            return;
        }
        BluetoothGattDescriptor cccd = ch.getDescriptor(CCCD_UUID);
        if (cccd == null) {
            nowReady(g);    // nothing to write; notifications may already flow
            return;
        }
        subscribing = true;
        if (!writeOn(g, cccd)) fail(g, "Could not write the notification setting.");
    }

    private void nowReady(BluetoothGatt g) {
        ready = true;
        lastTry = false;
        gattRetries = 0;
        pairingFails = 0;
        main.removeCallbacks(connectTimeout);
        lastDataAt = SystemClock.elapsedRealtime();
        if (fast) g.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_HIGH);
        status("connected", null, null, deviceName());
        main.removeCallbacks(rssiPoll);
        main.postDelayed(rssiPoll, 300);
        main.removeCallbacks(beat);
        main.postDelayed(beat, BEAT_INTERVAL_MS / 2);    // between two signal readings
    }

    // ------------------------------------------------------------------ heartbeat

    private final Runnable beat = new Runnable() {
        @Override
        public void run() {
            if (!ready || gatt == null) return;
            if (SystemClock.elapsedRealtime() - lastDataAt > SILENCE_MS) {
                fail(gatt, "No data for " + SILENCE_MS / 1000 + " s.");
                return;
            }
            boolean sent = beatDescriptor == null || writeOn(gatt, beatDescriptor);
            main.postDelayed(this, sent ? BEAT_INTERVAL_MS : 300);   // busy: try again soon
        }
    };

    // ------------------------------------------------------------------ board clock

    private int clockTries;

    /** Sends the phone's date and time ("t=20261223105000", local time) to the board. */
    void setClock() {
        clockTries = 5;
        main.removeCallbacks(clockSend);
        scheduleClock();
    }

    /** On a whole second, so the board can use the value as it is. */
    private void scheduleClock() {
        main.postDelayed(clockSend, 1000 - System.currentTimeMillis() % 1000);
    }

    private final Runnable clockSend = new Runnable() {
        @Override
        public void run() {
            if (!ready || gatt == null) return;
            if (!writeClock(gatt) && --clockTries > 0) scheduleClock();     // busy: next second
        }
    };

    /**
     * Written without asking for an answer: older firmware wants pairing for this, and then
     * simply ignores it, while a normal write would make Android start pairing.
     */
    @SuppressWarnings("deprecation")
    private static boolean writeClock(BluetoothGatt g) {
        BluetoothGattService svc = g.getService(SERVICE_UUID);
        BluetoothGattCharacteristic ch = svc != null ? svc.getCharacteristic(CHAR_UUID) : null;
        if (ch == null) return false;
        // + 100 ms: a timer that fires a moment early still gives the new second
        String now = new SimpleDateFormat("yyyyMMddHHmmss", Locale.US).format(new Date(System.currentTimeMillis() + 100));
        byte[] value = ("t=" + now).getBytes(StandardCharsets.US_ASCII);
        if (Build.VERSION.SDK_INT >= 33) {
            return g.writeCharacteristic(ch, value, BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE)
                    == BluetoothStatusCodes.SUCCESS;
        }
        ch.setWriteType(BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE);
        ch.setValue(value);
        return g.writeCharacteristic(ch);
    }

    private static boolean writeOn(BluetoothGatt g, BluetoothGattDescriptor d) {
        if (Build.VERSION.SDK_INT >= 33) {
            return g.writeDescriptor(d, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE)
                    == BluetoothStatusCodes.SUCCESS;
        }
        return writeDescriptorLegacy(g, d);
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
                if (g != gatt) return;
                lastDataAt = SystemClock.elapsedRealtime();
                if (ready) listener.onData(text);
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

    private String deviceName() {
        String n = device != null ? device.getName() : null;
        return n != null ? n : deviceName;
    }

    private void status(String state, String code, String message, String name) {
        listener.onStatus(state, code, message, name);      // always on the main thread already
    }
}
