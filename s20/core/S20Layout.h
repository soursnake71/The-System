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
  {S20K_REC, 150, 419, 50, 25}, {S20K_ERASE, 307, 418, 52, 26}, {S20K_HOLD, 418, 418, 52, 26},
  {S20K_STOP, 528, 418, 52, 26}, {S20K_ALLSTOP, 637, 418, 52, 26}, {S20K_REVERSE, 745, 418, 52, 26},
  {S20K_SEQ, 855, 418, 52, 26}, {S20K_EDIT, 965, 418, 52, 26}, {S20K_TAP, 1097, 411, 96, 50},
  // value / cursor keys
  {S20K_COARSE, 294, 228, 52, 26}, {S20K_MINUS, 370, 228, 52, 26}, {S20K_PLUS, 444, 228, 52, 26},
  {S20K_UP, 367, 281, 52, 26}, {S20K_LEFT, 290, 309, 52, 26}, {S20K_RIGHT, 442, 309, 52, 26}, {S20K_DOWN, 365, 338, 52, 26},
};
constexpr int NUM_KEYS = sizeof(KEYS) / sizeof(KEYS[0]);

constexpr uint32_t AMBER = 0xffb020, GREEN = 0x40ff60, RED = 0xff2020;
static const LedSpot LEDS[] = {
  {0, 146, 493, 6, AMBER}, {1, 281, 493, 6, AMBER}, {2, 416, 492, 6, AMBER}, {3, 549, 492, 6, AMBER},
  {4, 681, 492, 6, AMBER}, {5, 813, 492, 6, AMBER}, {6, 946, 492, 6, AMBER}, {7, 1080, 492, 6, AMBER},
  {8, 138, 600, 6, AMBER}, {9, 275, 600, 6, AMBER}, {10, 411, 599, 6, AMBER}, {11, 548, 598, 6, AMBER},
  {12, 683, 598, 6, AMBER}, {13, 817, 598, 6, AMBER}, {14, 954, 598, 6, AMBER}, {15, 1089, 598, 6, AMBER},
  {S20L_REC, 154, 377, 6, RED}, {S20L_SEQ, 853, 376, 6, GREEN}, {S20L_EDIT, 961, 376, 6, GREEN},
  {S20L_COL_TRIM + 0, 580, 110, 6, GREEN}, {S20L_COL_TRIM + 1, 660, 110, 6, GREEN}, {S20L_COL_TRIM + 2, 740, 110, 6, GREEN},
  {S20L_COL_TRIM + 3, 821, 110, 6, GREEN}, {S20L_COL_TRIM + 4, 901, 110, 6, GREEN}, {S20L_COL_TRIM + 5, 982, 110, 6, GREEN},
  {S20L_COL_TRIM + 6, 1062, 110, 6, GREEN},
  // row LEDs (the LEVEL METER): all five are green LEDs on the photo
  {S20L_ROW1 + 0, 546, 141, 6, GREEN}, {S20L_ROW1 + 1, 546, 179, 6, GREEN}, {S20L_ROW1 + 2, 546, 216, 6, GREEN},
  {S20L_ROW1 + 3, 546, 254, 6, GREEN}, {S20L_ROW1 + 4, 546, 291, 6, GREEN},
};
constexpr int NUM_LEDS = sizeof(LEDS) / sizeof(LEDS[0]);

// display window and the 4 digit cells. Each digit is a slanted cell: digitX = its BOTTOM-left x, the top-left is
// digitX + slant; digitY = top, digitW/H = cell size (segment stroke ~ 0.155 * digitW). The DP (r ~1.9) sits at
// (bottom-right corner) + (4.6, -1.8). Measured on the photo's (unlit, ghosted) segments.
struct DisplayGeom { float x, y, w, h; float digitX[4]; float digitY, digitW, digitH, slant; };
static const DisplayGeom DISPLAY = {260, 101, 228, 75, {287.6f, 337.1f, 386.6f, 436.1f}, 120, 23.5f, 38, 7.5f};

// knobs: cx/cy/r = the knob's TOP FACE (the cap seen from the camera, where the pointer line is): an ellipse r wide and
// KNOB_FACE_RY * r tall. angMin..angMax = travel (radians from straight up, clockwise positive); photoAng = the angle
// of the pointer printed on the photo (the hosts paint the face over and draw the pointer at the live angle). The knob's base / dial centre is about (cx + 1.2r,
// cy + 1.6r) on this photo; touch areas should cover cap and base (radius ~ 2.6r around the cap).
struct KnobSpot { int knob; float cx, cy, r, angMin, angMax, photoAng; };
static const KnobSpot KNOBS[] = {
  {S20_KNOB_MAIN_VOLUME, 156.5f, 118, 17.5f, -2.6f, 2.6f, -1.47f},
  {S20_KNOB_REC_LEVEL, 146, 235.5f, 17, -2.6f, 2.6f, -1.30f},
};
constexpr float KNOB_FACE_RY = 0.86f;
// face colours (light, mid, dark along the top-left -> bottom-right light gradient) and the pointer bar
constexpr uint32_t KNOB_FACE_MAIN[3] = {0xfffbd8, 0xf7eeb4, 0xe2cf8c}, KNOB_FACE_REC[3] = {0xffd2b8, 0xf9ae88, 0xe3804a};
constexpr int NUM_KNOBS = 2;

} // namespace s20
