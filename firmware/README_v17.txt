Plant Monitor v17 - two boards, design A
========================================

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


SCREENS (design A: soft cards)
------------------------------
Sensor board home: 4 cards (soil, temperature, humidity, CO2). Each shows the
                   value, a status pill (soil: under 30 % = 乾いている,
                   30-70 % = ちょうど良い, over 70 % = 湿りすぎ) and a small trend
                   line. The bottom line says what to do. Tap a card for its graph.
Sound board home:  what the mics hear (big), confidence bar, the last 3 sounds
                   heard with the time, 4 mic level bars, and a record button
                   that opens the recorder screen.
Both: the EN / JP button in the top bar switches language. Icons in the top bar:
      clock (green RX8130, amber board clock), SD (pulses on every save), Bluetooth.

ANIMATIONS
----------
- Values count up / down to each new reading (one card after another).
- A card or button outlines the moment you touch it.
- Status pills and the bottom message fade when their words change.
- SD icon pulses on every log write.
- Sound board: confidence bar and mic bars glide, the name fades in, a new
  sound slides into the "最近聞こえた音" list.
Page changes are instant (about 0.46 s for the whole screen at 8 MHz). This is
the ILI9488's SPI limit: 3 bytes per pixel, so the animations only ever redraw
small areas.

SCREEN SPEED TEST (makes everything faster if your wiring allows it)
--------------------------------------------------------------------
1. On the home screen, hold your finger on the title (top left) for 1.5 s.
2. Read the instructions, tap to start.
3. The screen is drawn at 8, 12, 16, 20, 24 MHz. Each time: tap the LEFT half if
   it looks clean, the RIGHT half if it is garbled (no tap for 10 s = garbled).
4. The fastest clean speed is saved and used at every power-up.
If the screen ever looks wrong after this: hold a finger on the screen while you
power the board up (or press reset). It goes back to 8 MHz.
Do the test on each board; they can end up with different speeds.

MEMORY (sound board)
--------------------
Design A adds about 40 KB of RAM on the sound board (big insect-name font,
animation buffer, number font). Keep Tools > Memory at 1024 KB. In the Serial
Monitor, the line "before always-on mic" shows the free memory; if the screen
shows "マイク: メモリ不足", tell me the numbers in that line.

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
