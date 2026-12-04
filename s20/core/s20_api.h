/* The S20: the contract between the machine core (S20.h, freestanding C++) and its hosts
 * (the WebAssembly build used by the Android app, and the JUCE VST3 / standalone).
 * Plain C so both sides (and wasm exports) use the same names. Behaviour: s20/SPEC.md.
 *
 * Threading: everything runs on one thread in the core's view. The plugin calls process() on the audio thread and
 * must forward UI events to it through a lock-free queue (key/knob/disk events are applied at the start of process()).
 * The wasm build runs the whole core inside the AudioWorklet; the page posts events to it and reads panel state back. */
#ifndef S20_API_H
#define S20_API_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

/* ---- front panel keys ---- */
enum {
  S20K_BANK1 = 0,           /* banks 1..16 = 0..15 */
  S20K_REC = 16, S20K_ERASE, S20K_HOLD, S20K_STOP, S20K_ALLSTOP, S20K_REVERSE, S20K_SEQ, S20K_EDIT, S20K_TAP,
  S20K_COARSE, S20K_MINUS, S20K_PLUS, S20K_UP, S20K_DOWN, S20K_LEFT, S20K_RIGHT,
  S20K_COUNT                /* = 32 */
};
enum { S20_KNOB_MAIN_VOLUME = 0, S20_KNOB_REC_LEVEL = 1 };

/* ---- panel state, read by the host every frame (cheap) ----
 * display[i]: 7-segment bits for digit i (0 = leftmost): bit0 a(top) 1 b(upper right) 2 c(lower right) 3 d(bottom)
 *             4 e(lower left) 5 f(upper left) 6 g(middle) 7 decimal point (lower right of that digit).
 *             Blinking is already applied by the core (the host just draws what it gets).
 * leds: bit layout below; also already blink-applied. Level meter = the row LEDs while sampling. */
enum {
  S20L_BANK1 = 0,                 /* bits 0..15 bank LEDs (amber) */
  S20L_REC = 16, S20L_SEQ = 17, S20L_EDIT = 18,
  S20L_COL_TRIM = 19,             /* bits 19..25 column LEDs TRIM LOOP PITCH LEVEL PROG MIDI DISK */
  S20L_ROW1 = 26,                 /* bits 26..30 row LEDs, row 1 (top) .. row 5 (bottom) */
  S20L_DRIVE = 31                 /* floppy activity LED (host draws it near the drive slot) */
};
typedef struct {
  uint8_t  display[4];
  uint32_t leds;
  uint32_t serial;     /* increments whenever anything in this struct changed */
} S20Panel;

/* ---- machine lifetime ----
 * simm_mb: 0, 4 or 16. Memory for the whole machine (sample RAM, floppy buffer, sequencer, state) comes from the host:
 * s20_memory_needed() bytes, 16-byte aligned. */
size_t   s20_memory_needed(int simm_mb);
void*    s20_create(void* arena, size_t bytes, int simm_mb, double host_rate);   /* returns the machine (inside arena) */
void     s20_power(void* m, int on);           /* on = boot sequence of SPEC 2 (RAM cleared); off = silent, dark */
void     s20_set_host_rate(void* m, double host_rate);

/* ---- realtime ----
 * in_l/in_r may be NULL (no input). frames any size; the core keeps its own 32 kHz clock. */
void     s20_process(void* m, const float* in_l, const float* in_r, float* out_l, float* out_r, int frames);
void     s20_key(void* m, int key, int down);
void     s20_knob(void* m, int knob, float value01);
void     s20_midi_in(void* m, const uint8_t* bytes, int n);    /* one or more complete messages (running status ok) */
int      s20_midi_out(void* m, uint8_t* buf, int max);         /* drains bytes to send; returns count */
void     s20_panel(void* m, S20Panel* out);

/* ---- floppy drive ----
 * The core owns one drive buffer. The host keeps the user's "disk box" (files) and copies a disk image in on insert
 * and out again whenever s20_disk_dirty() says the core has written to it.
 * An image is a raw floppy dump in the Akai geometry: 2DD = 819,200 bytes (80 tracks x 2 sides x 5 sectors x 1024 B),
 * 2HD = 1,638,400 bytes (x 10 sectors). The S20 formats its disks with the Akai S1000-style volume layout (S20Disk.h),
 * so S900/S950 (2DD), S1000/S1100 and S2800/S3000/S3200 library .img files load directly. An all-zero image is an
 * unformatted blank. Returns 0 ok, <0 = not a disk image (wrong size). */
int      s20_disk_insert(void* m, const uint8_t* image, size_t len, int write_protected);
void     s20_disk_eject(void* m);
int      s20_disk_present(void* m);
int      s20_disk_dirty(void* m);                                  /* 1 once after each completed write */
const uint8_t* s20_disk_image(void* m, size_t* len);               /* current image bytes (valid until next call) */
void     s20_set_fast_disk(void* m, int fast);

/* Host helper (not a panel feature): put a PCM sample on the inserted disk as a single-sample file "S n"
 * (16-bit; rate kept if 32000/16000/8000, otherwise resampled to 32000; stereo kept). name: up to 12 chars.
 * Returns the file number (>0) or <0 (no disk / full / protected). */
int      s20_disk_put_sample(void* m, const float* left, const float* right_or_null, int frames, double rate, const char* name);

/* ---- state (plugin project state / "keep memory") ----
 * A snapshot holds RAM (samples + parameters + globals + sequence), not the floppy. size first, then write. */
size_t   s20_snapshot_size(void* m);
size_t   s20_snapshot_save(void* m, uint8_t* out, size_t max);
int      s20_snapshot_load(void* m, const uint8_t* data, size_t len);  /* 0 ok */

#ifdef __cplusplus
}
#endif
#endif
