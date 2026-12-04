// Where everything is on the faceplate photo (s20/faceplate.jpg, 1274 x 852 px). Shared by both hosts:
// the JUCE editor includes it; the wasm build exports it (s20_layout_*), so the Android app reads the same numbers.
// Coordinates are photo pixels. Keys: centre + size of the touch area. LEDs: centre + radius. Display: the 4 digit cells.
#pragma once
#include "s20_api.h"

namespace s20 {

constexpr int FACE_W = 1274, FACE_H = 852;

struct KeyRect { int key; float cx, cy, w, h; };
struct LedSpot { int bit; float cx, cy, r; uint32_t color; };   // color 0xRRGGBB when lit

static const KeyRect KEYS[] = {
  // bank keys, row 1 (1..8) and row 2 (9..16)
  {0, 166, 539, 98, 54}, {1, 301, 539, 98, 54}, {2, 436, 539, 98, 54}, {3, 570, 538, 98, 54},
  {4, 705, 538, 98, 54}, {5, 838, 538, 98, 54}, {6, 972, 538, 98, 54}, {7, 1108, 538, 98, 54},
  {8, 158, 647, 98, 54}, {9, 296, 647, 98, 54}, {10, 433, 647, 98, 54}, {11, 570, 647, 98, 54},
  {12, 706, 647, 98, 54}, {13, 843, 647, 98, 54}, {14, 980, 647, 98, 54}, {15, 1116, 647, 98, 54},
  // transport row
  {S20K_REC, 143, 419, 52, 26}, {S20K_ERASE, 307, 418, 52, 26}, {S20K_HOLD, 418, 418, 52, 26},
  {S20K_STOP, 528, 418, 52, 26}, {S20K_ALLSTOP, 637, 418, 52, 26}, {S20K_REVERSE, 745, 418, 52, 26},
  {S20K_SEQ, 855, 418, 52, 26}, {S20K_EDIT, 965, 418, 52, 26}, {S20K_TAP, 1097, 411, 96, 50},
  // value / cursor keys
  {S20K_COARSE, 294, 228, 52, 26}, {S20K_MINUS, 370, 228, 52, 26}, {S20K_PLUS, 444, 228, 52, 26},
  {S20K_UP, 367, 281, 52, 26}, {S20K_LEFT, 290, 309, 52, 26}, {S20K_RIGHT, 442, 309, 52, 26}, {S20K_DOWN, 365, 338, 52, 26},
};
constexpr int NUM_KEYS = sizeof(KEYS) / sizeof(KEYS[0]);

constexpr uint32_t AMBER = 0xffb020, GREEN = 0x40ff60, RED = 0xff2020;
static const LedSpot LEDS[] = {
  {0, 146, 492, 6, AMBER}, {1, 281, 492, 6, AMBER}, {2, 416, 492, 6, AMBER}, {3, 549, 491, 6, AMBER},
  {4, 682, 491, 6, AMBER}, {5, 815, 491, 6, AMBER}, {6, 947, 490, 6, AMBER}, {7, 1080, 490, 6, AMBER},
  {8, 138, 600, 6, AMBER}, {9, 275, 600, 6, AMBER}, {10, 411, 599, 6, AMBER}, {11, 548, 598, 6, AMBER},
  {12, 683, 598, 6, AMBER}, {13, 819, 598, 6, AMBER}, {14, 955, 597, 6, AMBER}, {15, 1090, 597, 6, AMBER},
  {S20L_REC, 153, 377, 6, RED}, {S20L_SEQ, 852, 377, 6, GREEN}, {S20L_EDIT, 962, 376, 6, GREEN},
  {S20L_COL_TRIM + 0, 580, 108, 6, GREEN}, {S20L_COL_TRIM + 1, 658, 108, 6, GREEN}, {S20L_COL_TRIM + 2, 737, 108, 6, GREEN},
  {S20L_COL_TRIM + 3, 817, 108, 6, GREEN}, {S20L_COL_TRIM + 4, 898, 108, 6, GREEN}, {S20L_COL_TRIM + 5, 978, 108, 6, GREEN},
  {S20L_COL_TRIM + 6, 1062, 108, 6, GREEN},
  {S20L_ROW1 + 0, 546, 141, 6, RED}, {S20L_ROW1 + 1, 546, 180, 6, GREEN}, {S20L_ROW1 + 2, 546, 217, 6, GREEN},
  {S20L_ROW1 + 3, 546, 255, 6, GREEN}, {S20L_ROW1 + 4, 546, 292, 6, GREEN},
};
constexpr int NUM_LEDS = sizeof(LEDS) / sizeof(LEDS[0]);

// display window and the 4 digit cells (x of each digit's left edge, shared top/height/width, slant in px)
struct DisplayGeom { float x, y, w, h; float digitX[4]; float digitY, digitW, digitH, slant; };
static const DisplayGeom DISPLAY = {262, 98, 226, 78, {288, 334, 381, 427}, 113, 38, 50, 5};

// knobs: centre, radius of the cap, travel (radians from straight up, min..max)
struct KnobSpot { int knob; float cx, cy, r, angMin, angMax; };
static const KnobSpot KNOBS[] = {
  {S20_KNOB_MAIN_VOLUME, 170, 140, 30, -2.4f, 2.4f},
  {S20_KNOB_REC_LEVEL, 170, 252, 30, -2.4f, 2.4f},
};
constexpr int NUM_KNOBS = 2;

} // namespace s20
