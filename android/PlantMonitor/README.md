# Plant Monitor 2.6 – offline Android app for the Spresense

The same dashboard as the web version (cards, history chart, mic meters, CSV export, and the
on-board insect recognition: one name when the board is sure, or a 「…かもしれません」 list when not),
packed inside an Android app. Bluetooth is handled natively, so it needs no website
and no internet once it's installed.

- Boards: `PLANT-SENSOR` (soil, SCD40) and `PLANT-SOUND` (mics, insect AI), each its own link; service `0x3802`, notify characteristic `0x4A02`. The old one-board firmware (`SPR-PERIPHERAL`) still connects on the sound link.
- Settings (gear button): language 日本語 / English (starts in Japanese), theme Auto / Light / Dark, design Glass (default) / Soft cards / Simple / Colour tiles. Saved on the phone.
- Glass blur needs an up-to-date Android System WebView (Play Store); older ones show plain see-through tiles.
- Phones: Android 7.0 and newer
- Exports: `Downloads/PlantMonitor/` (Android 10+)

## Build and install (first time)

1. **Open:** Android Studio → **File › Open** → pick this `PlantMonitor` folder → **Trust project**.
   The first sync downloads Gradle and the Android build tools, so the **PC** needs internet once.
   If Android Studio offers to upgrade the Android Gradle Plugin, you can skip it.
2. **Phone:** Settings › About phone → tap **Build number** 7 times → back in Settings,
   open **Developer options** → turn on **USB debugging**. Plug the phone into the PC and
   allow the debugging prompt.
3. **Run:** pick your phone in the device list at the top and press the green **Run ▶** button.
   The app installs and opens as "Plant Monitor".
4. **Connect:** close nRF Connect, tap **Connect devices** (the app finds both boards), allow **Nearby devices**
   (Android 12+) or **Location** (Android 11 and older; Location must also be switched on).

## If something goes wrong

- **Build errors:** copy the red text from the **Build** window.
- **App errors:** in Android Studio open **Logcat** and filter for `PlantBle` or `PlantMonitor`.
- **Page errors:** with the phone plugged in, open `chrome://inspect` in Chrome on the PC
  and click **inspect** under Plant Monitor (works in debug builds).

## Version 2.6 (names; no new firmware needed)

- Japanese names: センサー用マイコン and 音声用マイコン.
- Read aloud: a board that is off or silent is announced as 「音声情報は入ってきておりません。」 /
  「センサー情報は入ってきておりません。」.

## Version 2.5 (board clocks; needs firmware v24)

- Each board reports its clock. When it is more than 3 s off, the app sends the phone's date and time
  over Bluetooth, on its own, to both boards. No pairing. The clock tiles show the board's time.
- Older firmware is left alone.

## Version 2.4 (read aloud; no new firmware needed)

- Speaker button (読み上げ / Read aloud) in the banner: reads soil, temperature, humidity, CO2 and the
  insect result in the language of the screen. Tap again to stop.
- Only fresh values are read. A board that is off or silent is named instead.
- Uses the phone's own text-to-speech, offline when the voice is installed. No voice: phone settings,
  search "text-to-speech" / 「テキスト読み上げ」 and install Japanese and English voice data.
- Fixed: the settings gear was partly off the screen on narrow phones.

## Version 2.3 (needs firmware v19)

- Soil, CO2, temperature and humidity appear the moment the board has them (was once a second plus a 0.55 s animation).

## Version 2.2 (needs firmware v18 for the live mic view)

- One shared search for both boards. Android gives apps no results after 5 searches in 30 s; the app
  now counts them and waits instead of saying "not found".
- A board that this phone still holds a link to (it is invisible to searches) is found and connected.
- Disconnect waits for Android to confirm before closing, so the board is really free afterwards.
- Heartbeat every 2 s; the board shows "not connected" and frees itself when it stops.
- Mic levels about 12 times a second, a new insect result at once.
- Reconnects 10 times (was 3), long enough for a board restart. Clear messages for pairing problems.

If a board says "ペアリングエラー": phone Settings › Bluetooth › forget the PLANT board, then connect again.

## Files

| Path | What it is |
|---|---|
| `app/src/main/assets/` | The dashboard (same files as the web version); `insect.js` = insect panel |
| `app/src/main/java/.../MainActivity.java` | WebView, permissions, the bridge between the page and Bluetooth |
| `app/src/main/java/.../BoardScanner.java` | The one shared Bluetooth search, with Android's limit |
| `app/src/main/java/.../BoardConnector.java` | Decides how each board is found; the board list |
| `app/src/main/java/.../BleManager.java` | One board's link: connect, heartbeat, clean close, retries |
| `app/src/main/assets/speech.js` | The sentence that is read aloud, Japanese and English |
| `app/src/main/java/.../Speaker.java` | Text-to-speech, with errors for missing voice / volume 0 |
| `app/src/main/java/.../CsvSaver.java` | Saves exported CSV files |

`app.js` works in both places: inside the app it uses the native bridge
(`window.AndroidBle`), and in Chrome it uses Web Bluetooth. Edit it once and copy it
to both the app's `assets` folder and the GitHub Pages repo.

## Version 1.2 (insect recognition)

- New insect panel: shows the board's result (e.g. 「カメムシ · 97%」) or, when the board is unsure,
  the likely insects (「カメムシ・コガネムシ・カナブン かもしれません」).
- Understands every sound code of the new firmware (incl. カメムシ, テントウムシ, マルハナバチ and the
  greenhouse pests) and still works with older firmware that sends no `maybe=` line.
- Only the files in `assets/` changed; the Java (Bluetooth) code is the same as version 1.1.
