# Resume: adding カ (mosquito) + ハエ (house fly) to the Spresense sound model

State on 2026-12-17 09:25 (cloud workspace of this chat):
- Data built: edgeai/v6/build_v9.py -> items9.npy / items9.json (21 classes: ... KG, MO, BI ...)
  - Mosquito: HumBug dev.zip set "a" (An. arabiensis, ~510 Hz tone, 1,153 clips) + 2 Freesound clips
  - House fly: 6 Freesound clips merged into FL (shown as ハエ)
  - HumBug false_positive/background clips + 4 kHz low-pass augmentation (avoid "no highs = mosquito")
- Training started but NOT finished (stopped when the session ended):
    DATA=items9 python3 train8.py ds 120 v10          (held-out test)
    DATA=items9 python3 train8.py ds 160 v10 final    (model to ship)
- Board code / app already updated for 21 classes (tft/InsectAI.h IM_FIRST_OTHER 16, log sounds3.csv,
  app insect.js MO/カ). Do NOT flash: tft/InsectModel.h is still the 20-class model, it will not compile.
- Remaining steps: finish training -> export (export9 with items9.json) -> C++ vs Python check ->
  make_benchkit.py (adds 10_カ, 10b_ハエ, 13b_カ+人の声) -> simulator -> package firmware + kit + app.

Last working delivery to use meanwhile: spresense_sensor_menu_v8.zip + ベンチテスト音声_v8.zip + PlantMonitor_android_v1.2.zip
