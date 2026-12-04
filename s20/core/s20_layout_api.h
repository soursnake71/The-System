/* The S20: faceplate layout (S20Layout.h) exported as plain C, mainly for the wasm build (the Android app reads the
 * same numbers the JUCE editor compiles in). Each function writes its table into `out` (if not NULL) and returns the
 * number of records. Record layouts (floats):
 *   keys:    key, cx, cy, w, h                                (5 per key)
 *   leds:    bit, cx, cy, r, color (0xRRGGBB as float)        (5 per LED)
 *   display: x, y, w, h, digitX[4], digitY, digitW, digitH, slant   (12, returns 1)
 *   knobs:   knob, cx, cy, r, angMin, angMax, photoAng       (7 per knob)
 *   face:    width, height                                    (2, returns 1) */
#ifndef S20_LAYOUT_API_H
#define S20_LAYOUT_API_H
#ifdef __cplusplus
extern "C" {
#endif
int s20_layout_keys(float* out);
int s20_layout_leds(float* out);
int s20_layout_display(float* out);
int s20_layout_knobs(float* out);
int s20_layout_face(float* out);
#ifdef __cplusplus
}
#endif
#endif
