#pragma once
#include "PlantBle.h"      // the BLE1507 library with two changes, see PlantBle.h

// Keep the tested service/address so existing Android subscriptions still match.
static BLE1507* telemetryBle = nullptr;
static bool telemetryReady = false;
static volatile bool telemetryRestart = false;
// Is a phone really there? The app turns notifications on again every 2 s; each
// time the library calls telemetryNotifyChanged(). A phone that keeps the radio
// link but stopped listening (app closed, frozen, link left open) goes silent,
// so the board drops the link, shows "not connected" and can be found again.
// Apps that never repeat it (nRF Connect, a browser) are not judged this way.
#define BT_BEAT_TIMEOUT_MS 8000UL
#define BT_FAIL_LOST       3        // sends that failed in a row = link is dead
static volatile uint32_t telemetryBeatAt = 0;
static volatile uint16_t telemetryBeats = 0;      // heartbeats seen on this link
static volatile bool telemetryWasOn = false;
static uint8_t telemetryFails = 0;
static uint32_t telemetryDropAt = 0, telemetryAdvertiseAt = 0;
static bool telemetryReleased = false;            // the board gave this link up
static uint32_t telemetryLastSend = 0, telemetryLastError = 0;
#define BT_SLOT_MS 40UL                           // one packet per slot
static uint32_t telemetryInterval = BT_SLOT_MS;
static uint8_t telemetryRow = 0;
static uint32_t telemetrySequence = 0;
// Bluetooth start-up retries. The BLE1507 (nRF52) sometimes times out while
// starting (NRF_ERROR_TIMEOUT), usually when the 3.3 V supply dips. After a
// failure the Spresense SDK cleans up and holds the module in reset, so
// beginPeripheral() can simply be called again (checked in the SDK source).
#define BT_MAX_ATTEMPTS 6
#define BT_RETRY_MS     5000UL
static uint8_t telemetryAttempts = 0;
static uint32_t telemetryRetryAt = 0;
// One snapshot = up to 20 short lines. "role=" says which board sent it, so the
// phone can keep the two boards apart. "audio=" must stay last: the dashboard
// treats it as the end of a reading.
#define TELEMETRY_ROWS 20
static char telemetryLines[TELEMETRY_ROWS][21];
static uint8_t telemetryRowCount = 0;   // lines in the current snapshot

// The phone sets the clock: "t=YYYYMMDDhhmmss", local time, sent on a whole second.
// Runs in the Bluetooth task, so it only stores the text; updateRtc() does the work.
static char clockFromPhone[15];
static volatile uint32_t clockFromPhoneAt = 0;
static volatile bool clockFromPhoneNew = false;
static void telemetryWritten(struct ble_gatt_char_s* c) {
  if (clockFromPhoneNew || c->value.length != 16 || !c->value.data) return;
  const char* d = (const char*)c->value.data;
  if (d[0] != 't' || d[1] != '=') return;
  for (int i = 0; i < 14; ++i) {
    if (d[2 + i] < '0' || d[2 + i] > '9') return;
    clockFromPhone[i] = d[2 + i];
  }
  clockFromPhone[14] = 0;
  clockFromPhoneAt = millis();
  clockFromPhoneNew = true;
}

static void telemetryDisconnected(uint16_t) {
  // Do not invoke BLE operations from the Bluetooth callback.
  telemetryBeats = 0;
  telemetryWasOn = false;
  telemetryRestart = true;
}
// The phone switched notifications on (first time, or as its heartbeat) or off.
static void telemetryNotifyChanged(struct ble_gatt_char_s*) {
  // "On" while it was already on = the app's heartbeat. Off/on by hand is not.
  const bool on = telemetryBle && telemetryBle->is_ble_notify_enabled();
  telemetryBeatAt = millis();
  if (!on) telemetryBeats = 0;
  else if (telemetryWasOn && telemetryBeats < 60000) telemetryBeats++;
  telemetryWasOn = on;
}
static bool telemetryPhoneSilent() {
  // Signed: a heartbeat may arrive (Bluetooth task) between the two clock reads.
  return telemetryBeats >= 1 && (int32_t)(millis() - telemetryBeatAt) > (int32_t)BT_BEAT_TIMEOUT_MS;
}
// True only while a phone is connected, listening and receiving.
static bool telemetryLinked() {
  return telemetryReady && telemetryBle && telemetryBle->is_ble_notify_enabled() && !telemetryReleased &&
         telemetryFails < BT_FAIL_LOST && !telemetryPhoneSilent();
}
// Ends the radio link from this side. The SDK then advertises again by itself.
static void telemetryDrop(const char* why) {
  telemetryDropAt = millis();
  telemetryReleased = true;
  Serial.print("BT: dropping the phone link ("); Serial.print(why); Serial.println(")");
  struct ble_state_s st;
  memset(&st, 0, sizeof(st));
  st.ble_connect_handle = 0;                      // one phone at a time: the first handle
  if (ble_disconnect(&st) != 0) { st.ble_connect_handle = 1; ble_disconnect(&st); }
}
// Bluetooth icon tapped: let go of whatever phone holds the board.
static void bluetoothRelease() {
  if (!telemetryReady || !telemetryBle) return;
  telemetryDrop("icon tapped");                   // also ends a link that never switched readings on
  telemetryAdvertiseAt = millis() + 2000;
}

// One start attempt. Returns true when Bluetooth is up and advertising.
static bool beginBluetooth() {
  // Each board needs its own address and name, or the phone can't tell them apart.
#if HAS_SOUND
  static BT_ADDR address = {{0x20, 0x84, 0x06, 0x14, 0xAB, 0xCD}};
  static char name[BT_NAME_LEN] = "PLANT-SOUND";
#else
  static BT_ADDR address = {{0x21, 0x84, 0x06, 0x14, 0xAB, 0xCD}};
  static char name[BT_NAME_LEN] = "PLANT-SENSOR";
#endif
  telemetryAttempts++;
  telemetryBle = BLE1507::getInstance();
  telemetryBle->setDisconnectCallback(telemetryDisconnected);
  telemetryBle->setNotifyPeripheralCallback(telemetryNotifyChanged);
  telemetryBle->setWritePeripheralCallback(telemetryWritten);
  if (!telemetryBle->beginPeripheral(name, address, 0x3802, 0x4a02)) {
    telemetryRetryAt = millis() + BT_RETRY_MS;
    Serial.print("BT: init failed (attempt ");
    Serial.print(telemetryAttempts);
    Serial.print(" of ");
    Serial.print(BT_MAX_ATTEMPTS);
    Serial.println(telemetryAttempts < BT_MAX_ATTEMPTS ? "), retrying in 5 s"
                                                      : "), giving up; sensor menu keeps running");
    return false;
  }
  telemetryReady = telemetryBle->startAdvertise();
  if (telemetryReady) {
    Serial.print("BT: ready as "); Serial.print(name); Serial.print("; connect and enable notifications");
    if (telemetryAttempts > 1) { Serial.print(" (attempt "); Serial.print(telemetryAttempts); Serial.print(")"); }
    Serial.println();
  } else {
    telemetryRetryAt = millis() + BT_RETRY_MS;
    Serial.println("BT: advertising failed; retrying in 5 s");
  }
  return telemetryReady;
}

static bool bluetoothRetryDue() {
  return !telemetryReady && telemetryAttempts > 0 && telemetryAttempts < BT_MAX_ATTEMPTS &&
         (int32_t)(millis() - telemetryRetryAt) >= 0;
}

// SCD40 state for the dashboard: none / start / warm / ok / stale.
static const char* telemetryScdState() {
  switch (scdState) {
    case SCD_ABSENT:   return "none";    // not found, retrying every 10 s
    case SCD_STOPPING: return "start";   // found, starting measurements
    case SCD_RUNNING:
      if (!readings.scdHasData) return "warm";   // first value takes ~5 s
      return scdFresh() ? "ok" : "stale";
  }
  return "none";
}

static void telemetryStatusLines(uint8_t& n) {
  if (!sdReady)
    strcpy(telemetryLines[n++], "sd=off\n");          // no card / not writable
  else if (HAS_SENSORS && !recordStarted)
    strcpy(telemetryLines[n++], "sd=wait\n");         // logging starts after warm-up
  else
    snprintf(telemetryLines[n++], 21, "sd=%s\n", logName);
  strcpy(telemetryLines[n++], !rtcClockOk ? "rtc=none\n" : rtcUsingBoard ? "rtc=board\n" : "rtc=rx8130\n");
  snprintf(telemetryLines[n++], 21, "up=%lu\n", (unsigned long)(millis() / 1000UL));
}

// This board's date and time (YYMMDDhhmmss). The app compares it and corrects it.
// Sent early in the snapshot, so it is fresh when it arrives.
static void telemetryClockLine(uint8_t& n) {
  if (rtcClockOk) snprintf(telemetryLines[n++], 21, "clk=%02u%02u%02u%02u%02u%02u\n", rtcYear % 100, rtcMon % 100, rtcDay % 100, rtcH % 100, rtcM % 100, rtcS % 100);
}

static void snapshotBluetooth() {
  uint8_t n = 0;
  snprintf(telemetryLines[n++], 21, "sample=%lu\n", (unsigned long)++telemetrySequence);
#if HAS_SENSORS
  strcpy(telemetryLines[n++], "role=sensor\n");
  telemetryClockLine(n);
  snprintf(telemetryLines[n++], 21, "soil_pct=%.1f\n", (double)readings.soilPct);
  const float volts = readings.soilRaw * SOIL_ADC_FULL_SCALE_V / 1023.0f *
                      SOIL_VOLTAGE_GAIN + SOIL_VOLTAGE_OFFSET;
  snprintf(telemetryLines[n++], 21, "soil_V=%.3f\n", (double)volts);
  snprintf(telemetryLines[n++], 21, "soil_raw=%d\n", readings.soilRaw);
  if (scdFresh()) {
    snprintf(telemetryLines[n++], 21, "temp_C=%.1f\n", (double)readings.tempC);
    snprintf(telemetryLines[n++], 21, "rh_pct=%.1f\n", (double)readings.humidity);
    snprintf(telemetryLines[n++], 21, "co2_ppm=%u\n", (unsigned)readings.co2);
  } else {
    strcpy(telemetryLines[n++], "temp_C=NA\n");
    strcpy(telemetryLines[n++], "rh_pct=NA\n");
    strcpy(telemetryLines[n++], "co2_ppm=NA\n");
  }
  snprintf(telemetryLines[n++], 21, "scd=%s\n", telemetryScdState());
  telemetryStatusLines(n);
  strcpy(telemetryLines[n++], "audio=none\n");   // end of snapshot (this board has no mics)
#else
  strcpy(telemetryLines[n++], "role=sound\n");
  telemetryClockLine(n);
  const bool live = soundRunning && !soundFault && millis() - soundLastData < 1000;
  for (uint8_t ch = 0; ch < 4; ++ch) {
    if (live)
      snprintf(telemetryLines[n++], 21, "mic%c_dBFS=%.1f\n", 'A' + ch, (double)soundDb[ch]);
    else
      snprintf(telemetryLines[n++], 21, "mic%c_dBFS=NA\n", 'A' + ch);
  }
  telemetryStatusLines(n);
  // Sound classifier: insect codes, BI FR HV MA RW (other sounds), "maybe" (see maybe=), or wait / off.
  if (!live) {
    strcpy(telemetryLines[n++], "insect=off\n"); strcpy(telemetryLines[n++], "insect_pct=NA\n");
  } else if (insectLabel < 0) {
    strcpy(telemetryLines[n++], "insect=wait\n"); strcpy(telemetryLines[n++], "insect_pct=NA\n");
  } else {
    snprintf(telemetryLines[n++], 21, "insect=%s\n", insectLabel == 0 && insectMaybeN ? "maybe" : insectCodes[insectLabel]);
    snprintf(telemetryLines[n++], 21, "insect_pct=%d\n", (int)(insectConf * 100 + 0.5f));
  }
  // Likely insects when not sure, e.g. "maybe=KO,AO,TO" (max 3 codes; fits the 20-char line)
  char* mb = telemetryLines[n++];
  int m = snprintf(mb, 21, "maybe=");
  if (insectMaybeN && insectLabel == 0)
    for (int i = 0; i < insectMaybeN; ++i) m += snprintf(mb + m, 21 - m, "%s%s", i ? "," : "", insectCodes[insectMaybe[i]]);
  else m += snprintf(mb + m, 21 - m, "-");
  snprintf(mb + m, 21 - m, "\n");
  snprintf(telemetryLines[n++], 21, "buzz=%s\n", !live ? "off" : buzzShown()==1 ? "MQ" : buzzShown()==2 ? "HF" : "none");
  // "audio" must stay last: the dashboard treats it as the end of a snapshot.
  snprintf(telemetryLines[n++], 21, "audio=%s\n",
           soundFault ? "fault" : soundRecording ? "recording" : live ? "listening" : "off");
#endif
  telemetryRowCount = n;
}

// Several short lines travel in one packet (up to 20 bytes, the default BLE size).
static int telemetryPack(char* out) {
  int len = 0;
  while (telemetryRow < telemetryRowCount) {
    const int n = strlen(telemetryLines[telemetryRow]);
    if (len + n > 20) break;
    memcpy(out + len, telemetryLines[telemetryRow], n);
    len += n; telemetryRow++;
  }
  out[len] = 0;
  return len;
}

#if HAS_SOUND
// Fast lines, sent between the snapshot packets:
//   m=-40,-52,-61,-35   mic levels in dBFS, every other slot (about 12 times a second)
//   i=KO,91             result, as soon as it changes ("i=?TK+TO+KT,60" = not sure, "i=!MQ,0" = wing beat)
static char telemetryInsectSent[21] = "";
static void telemetryInsectLine(char* out) {
  const bool live = soundRunning && !soundFault && millis() - soundLastData < 1000;
  const int pct = (int)(insectConf * 100 + 0.5f);
  if (!live) strcpy(out, "i=off,0\n");
  else if (insectLabel < 0) strcpy(out, "i=wait,0\n");
  else if (buzzShown()) snprintf(out, 21, "i=!%s,0\n", buzzShown() == 1 ? "MQ" : "HF");
  else if (insectLabel == 0 && insectMaybeN) {
    int m = snprintf(out, 21, "i=?");
    for (int i = 0; i < insectMaybeN; ++i) m += snprintf(out + m, 21 - m, "%s%s", i ? "+" : "", insectCodes[insectMaybe[i]]);
    snprintf(out + m, 21 - m, ",%d\n", pct);
  } else snprintf(out, 21, "i=%s,%d\n", insectCodes[insectLabel], pct);
}
static bool telemetryFast(char* out) {
  static uint8_t turn = 0;
  char now[21];
  telemetryInsectLine(now);
  // compare without the percentage, so only a new result jumps the queue
  const size_t k = strcspn(now, ",");
  if (k != strcspn(telemetryInsectSent, ",") || strncmp(now, telemetryInsectSent, k) != 0) {
    strcpy(telemetryInsectSent, now); strcpy(out, now); return true;
  }
  if (++turn & 1) return false;
  if (!(soundRunning && !soundFault && millis() - soundLastData < 1000)) return false;
  int v[4];
  for (int ch = 0; ch < 4; ++ch) v[ch] = constrain((int)lroundf(soundDb[ch]), -99, 0);
  snprintf(out, 21, "m=%d,%d,%d,%d\n", v[0], v[1], v[2], v[3]);
  return true;
}
#else
// Fast lines from the sensor board, sent as soon as the value changes:
//   s=38.6,405           soil % and ADC value (when it changes)
//   e=772,26.8,42.3      CO2, temperature, humidity: the moment the SCD40 has measured
static uint32_t telemetryEnvSent = 0;
static float telemetrySoilSent = -1;
static bool telemetryFast(char* out) {
  static uint8_t turn = 0;
  if (scdFresh() && scdLastData != telemetryEnvSent) {
    telemetryEnvSent = scdLastData;
    snprintf(out, 21, "e=%u,%.1f,%.1f\n", (unsigned)readings.co2, (double)readings.tempC, (double)readings.humidity);
    return true;
  }
  if (++turn & 1) return false;                  // every other packet stays free for the full reading
  if (readings.soilPct == telemetrySoilSent) return false;
  telemetrySoilSent = readings.soilPct;
  snprintf(out, 21, "s=%.1f,%d\n", (double)readings.soilPct, readings.soilRaw);
  return true;
}
#endif

static void serviceBluetooth() {
  if (!telemetryReady) return;
  const uint32_t now = millis();
  if (telemetryRestart) {                        // the phone left
    telemetryRestart = false;
    telemetryRow = 0; telemetryFails = 0; telemetryReleased = false; telemetryDropAt = 0;
    Serial.println("BT: phone disconnected; waiting for a phone");
    // The SDK restarts advertising itself. Asking at the same moment could disturb
    // that, so this check comes 2 s later (refused = it is already advertising).
    telemetryAdvertiseAt = now + 2000;
  }
  const bool enabled = telemetryBle->is_ble_notify_enabled();
  if (!enabled) {
    telemetryRow = 0; telemetryFails = 0; telemetryReleased = false; telemetryDropAt = 0;
#if HAS_SOUND
    telemetryInsectSent[0] = 0;
#endif
    if (telemetryAdvertiseAt && (int32_t)(now - telemetryAdvertiseAt) >= 0) {
      telemetryAdvertiseAt = 0;
      Serial.println(telemetryBle->startAdvertise() ? "BT: advertising again" : "BT: already advertising (ok)");
    }
    return;
  }
  telemetryAdvertiseAt = 0;
  if (telemetryReleased) {                       // waiting for the link to end; ask again every 5 s
    if (now - telemetryDropAt >= 5000) telemetryDrop("still open");
    return;
  }
  if (telemetryPhoneSilent()) { telemetryDrop("phone stopped listening"); return; }
  if (telemetryFails >= BT_FAIL_LOST) { telemetryDrop("sending failed"); return; }

  if (now - telemetryLastSend < telemetryInterval) return;
  char packet[24];
  const uint8_t rowBefore = telemetryRow;
  static uint32_t snapshotAt = 0;
  if (!telemetryFast(packet)) {
    if (telemetryRow >= telemetryRowCount) telemetryRow = 0;
    if (telemetryRow == 0) {
      if (now - snapshotAt < 1000) return;       // one full snapshot a second is plenty
      snapshotAt = now;
      snapshotBluetooth();
    }
    if (!telemetryPack(packet)) { telemetryRow = 0; return; }
  }
  telemetryLastSend = now;
  if (telemetryBle->writeNotify((uint8_t*)packet, strlen(packet))) {
    telemetryFails = 0;
    // A slow link makes this call wait. Send less often then, so the microphones,
    // the classifier and the screen keep at least 3/4 of the time.
    const uint32_t took = millis() - now;
    telemetryInterval = constrain(took * 4, BT_SLOT_MS, 250UL);
  } else {
    telemetryRow = rowBefore;                    // send the same lines again
    if (telemetryRow == 0) snapshotAt = 0;
    telemetryFails++;
    telemetryInterval = 1000;                    // do not hammer a failing link
    if (now - telemetryLastError >= 5000) {
      telemetryLastError = now;
      Serial.println("BT: sending to the phone failed");
    }
  }
}
