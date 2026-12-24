#pragma once
// Which board this sketch is built for. The two sketch folders are the same
// code; only this file is different.
//   ROLE_SOUND  : 4 mics, insect AI, mosquito/housefly detector, RX8130 clock,
//                 screen, sounds5.csv on SD, Bluetooth name PLANT-SOUND
//   ROLE_SENSOR : SCD40, soil probe (A0), RX8130 clock, screen, log.csv on SD,
//                 Bluetooth name PLANT-SENSOR
#define ROLE_SOUND  1
#define ROLE_SENSOR 2

#ifndef BOARD_ROLE
#define BOARD_ROLE ROLE_SENSOR
#endif

// 1 = the display is mounted upside down (the case, v25). Turns the picture and the
// touch by 180 degrees together. 0 = as it was before.
#ifndef SCREEN_UPSIDE_DOWN
#define SCREEN_UPSIDE_DOWN 1
#endif

#define HAS_SOUND   (BOARD_ROLE == ROLE_SOUND)
#define HAS_SENSORS (BOARD_ROLE == ROLE_SENSOR)
