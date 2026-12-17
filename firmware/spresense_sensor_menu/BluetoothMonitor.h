#pragma once
#include <BLE1507.h>

// Uses the installed BLE1507 library with the connection-handle fix.
// Keep the tested service/address so existing Android subscriptions still match.
static BLE1507* telemetryBle = nullptr;
static bool telemetryReady = false;
static volatile bool telemetryRestart = false;
static uint32_t telemetryLastSend = 0, telemetryLastError = 0;
static uint32_t telemetryInterval = 100;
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
// One snapshot = 20 short lines. "audio=" must stay last: the dashboard treats
// it as the end of a reading. Lines 11-14 are the board status (added for the
// dashboard's status panel); older dashboards simply ignore them.
#define TELEMETRY_ROWS 20
static char telemetryLines[TELEMETRY_ROWS][21];

static void telemetryDisconnected(uint16_t) {
  // Do not invoke BLE operations from the Bluetooth callback.
  telemetryRestart = true;
}

// One start attempt. Returns true when Bluetooth is up and advertising.
static bool beginBluetooth() {
  static BT_ADDR address = {{0x20, 0x84, 0x06, 0x14, 0xAB, 0xCD}};
  static char name[BT_NAME_LEN] = "SPR-PERIPHERAL";
  telemetryAttempts++;
  telemetryBle = BLE1507::getInstance();
  telemetryBle->setDisconnectCallback(telemetryDisconnected);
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
    Serial.print("BT: ready; connect and enable notifications");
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

static void snapshotBluetooth() {
  snprintf(telemetryLines[0], 21, "sample=%lu\n", (unsigned long)++telemetrySequence);
  snprintf(telemetryLines[1], 21, "soil_pct=%.1f\n", (double)readings.soilPct);
  const float volts = readings.soilRaw * SOIL_ADC_FULL_SCALE_V / 1023.0f *
                      SOIL_VOLTAGE_GAIN + SOIL_VOLTAGE_OFFSET;
  snprintf(telemetryLines[2], 21, "soil_V=%.3f\n", (double)volts);
  snprintf(telemetryLines[3], 21, "soil_raw=%d\n", readings.soilRaw);
  if (scdFresh()) {
    snprintf(telemetryLines[4], 21, "temp_C=%.1f\n", (double)readings.tempC);
    snprintf(telemetryLines[5], 21, "rh_pct=%.1f\n", (double)readings.humidity);
    snprintf(telemetryLines[6], 21, "co2_ppm=%u\n", (unsigned)readings.co2);
  } else {
    strcpy(telemetryLines[4], "temp_C=NA\n");
    strcpy(telemetryLines[5], "rh_pct=NA\n");
    strcpy(telemetryLines[6], "co2_ppm=NA\n");
  }
  const bool live = soundRunning && !soundFault && millis() - soundLastData < 1000;
  for (uint8_t ch = 0; ch < 4; ++ch) {
    if (live)
      snprintf(telemetryLines[7 + ch], 21, "mic%c_dBFS=%.1f\n", 'A' + ch, (double)soundDb[ch]);
    else
      snprintf(telemetryLines[7 + ch], 21, "mic%c_dBFS=NA\n", 'A' + ch);
  }
  // Board status. Each line stays under the 20-byte notification limit.
  snprintf(telemetryLines[11], 21, "scd=%s\n", telemetryScdState());
  if (!sdReady)
    strcpy(telemetryLines[12], "sd=off\n");          // no card / not writable
  else if (!recordStarted)
    strcpy(telemetryLines[12], "sd=wait\n");         // logging starts after warm-up
  else
    snprintf(telemetryLines[12], 21, "sd=%s\n", logName);
  strcpy(telemetryLines[13], !rtcClockOk ? "rtc=none\n" : rtcUsingBoard ? "rtc=board\n" : "rtc=rx8130\n");
  snprintf(telemetryLines[14], 21, "up=%lu\n", (unsigned long)(millis() / 1000UL));
  // Sound classifier: insect codes, BI FR HV MA RW (other sounds), "maybe" (see maybe=), or wait / off.
  if (!live) {
    strcpy(telemetryLines[15], "insect=off\n"); strcpy(telemetryLines[16], "insect_pct=NA\n");
  } else if (insectLabel < 0) {
    strcpy(telemetryLines[15], "insect=wait\n"); strcpy(telemetryLines[16], "insect_pct=NA\n");
  } else {
    snprintf(telemetryLines[15], 21, "insect=%s\n", insectLabel == 0 && insectMaybeN ? "maybe" : insectCodes[insectLabel]);
    snprintf(telemetryLines[16], 21, "insect_pct=%d\n", (int)(insectConf * 100 + 0.5f));
  }
  // Likely insects when not sure, e.g. "maybe=KO,AO,KM" (max 3 codes; fits the 20-char line)
  int m = snprintf(telemetryLines[17], 21, "maybe=");
  if (insectMaybeN && insectLabel == 0)
    for (int i = 0; i < insectMaybeN; ++i) m += snprintf(telemetryLines[17] + m, 21 - m, "%s%s", i ? "," : "", insectCodes[insectMaybe[i]]);
  else m += snprintf(telemetryLines[17] + m, 21 - m, "-");
  snprintf(telemetryLines[17] + m, 21 - m, "\n");
  // "audio" must stay last: the dashboard treats it as the end of a snapshot.
  snprintf(telemetryLines[18], 21, "buzz=%s\n", !live ? "off" : buzzLabel==1 ? "MQ" : buzzLabel==2 ? "HF" : "none");
  snprintf(telemetryLines[19], 21, "audio=%s\n",
           soundFault ? "fault" : soundRecording ? "recording" : live ? "listening" : "off");
}

static void serviceBluetooth() {
  if (!telemetryReady) return;
  if (telemetryRestart) {
    telemetryRestart = false;
    telemetryRow = 0;
    // The SDK may already resume advertising. A failed call is reported only.
    if (!telemetryBle->startAdvertise()) Serial.println("BT: advertising restart not accepted");
  }
  if (!telemetryBle->is_ble_notify_enabled()) {
    telemetryRow = 0;
    return;
  }
  const uint32_t now = millis();
  if (now - telemetryLastSend < telemetryInterval) return;
  telemetryLastSend = now;
  if (telemetryRow == 0) snapshotBluetooth();
  char* line = telemetryLines[telemetryRow];
  // Each notification fits the default 20-byte ATT payload; no MTU request needed.
  if (telemetryBle->writeNotify((uint8_t*)line, strlen(line))) {
    telemetryInterval = 100;
    telemetryRow = (telemetryRow + 1) % TELEMETRY_ROWS;
  } else {
    // Avoid hammering the transport if the link fails.
    telemetryLastSend = now;
    telemetryInterval = 1000;
    if (now - telemetryLastError >= 5000) {
      telemetryLastError = now;
      Serial.println("BT: notification failed; check phone subscription");
    }
  }
}
