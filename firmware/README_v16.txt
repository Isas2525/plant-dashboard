Plant Monitor v16 - two boards
==============================

Two sketch folders, same code. Only BoardRole.h is different.

  plant_sound/plant_sound.ino   -> board 1 (SOUND)
  plant_sensor/plant_sensor.ino -> board 2 (SENSOR)

Open each .ino in the Arduino IDE and upload it to its board. Before uploading,
check the COM port (Tools > Port) so each sketch goes to the right board.


WHAT GOES ON WHICH BOARD (both boards need a Spresense extension board)
---------------------------------------------------------------------
                         SOUND board (1)          SENSOR board (2)
  4 analog mics          MIC A-D on ext. board    -
  SCD40 (I2C 0x62)       -                        SDA D14, SCL D15, 3.3V
  Soil probe             -                        A0
  RX8130 clock (0x32)    SDA D14, SCL D15         SDA D14, SCL D15
  BLE1507 Bluetooth      yes                      yes
  4.0" TFT + touch       same pins as before      same pins as before
                         (CS D10, DC D8, RST D9, touch CS D7, IRQ D4,
                          MOSI D11, SCK D13, touch T_OUT -> D12)
  microSD card           sounds5.csv + WAVs       log.csv
  Bluetooth name         PLANT-SOUND              PLANT-SENSOR

Arduino settings:
  - Sound board: Tools > Memory = 1024 KB (the mics and the AI need it).
  - Sensor board: the default memory setting is fine.
  - Both: run "Burn Bootloader" once on a new board (same package version on both).


SCREENS
-------
Sound board home:  what the mics hear (big), 4 mic level bars, chips SD / MIC /
                   CLOCK / PHONE. Tap the bottom bar for mic details and the
                   20 s recorder. BACK returns home. The globe switches JP / EN.
Sensor board home: soil, temperature, humidity, CO2 panels (tap one for its
                   graph), chips SD / CO2 / CLOCK / PHONE, and an air summary
                   at the bottom ("空気: 良好" ... "すぐに換気").


PHONE APP
---------
Use Plant Monitor 1.4 (PlantMonitor_android_v1.4.zip). Tap "Connect devices":
the app finds PLANT-SENSOR and PLANT-SOUND and keeps one link to each. If one
board is off, the other still shows, and the status panel says which board is
missing. The older app only looks for the old name and will find neither board.


CLOCKS
------
Each board has its own RX8130. A clock that lost its time is set from the time
the sketch was compiled, so upload both sketches close together to keep the
two SD logs in step. The two clocks can drift apart by a few seconds a month.


SCD40 TEST
----------
The SCD40 now shares nothing with the mics, the AI or the sound board's power.
If it still drops out on the sensor board, the cause is its wiring or its own
power, not the other parts. Send the Serial log (115200) from a failure:
"I2C result 2" = the sensor did not answer (power / sensor),
"I2C result 4" = bus error (wiring / noise).
