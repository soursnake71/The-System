# Taurus 2000: notes for Claude

## User preferences
- **The phone must never vibrate while a pedal, key or control is held.** The user plays on a
  Samsung Galaxy S23 and asked for this explicitly. A held finger is a long-press to Android, and
  the WebView answers it with haptics. Keep all of these in place, and keep anything new
  (new views, popups, pages) free of long-press haptics too:
  - `android/.../SynthActivity.java`: `web.setHapticFeedbackEnabled(false)`,
    `web.setLongClickable(false)`, `web.setOnLongClickListener(v -> true)`
  - `web/app.js`: a window `contextmenu` listener that calls `preventDefault()`
  - `web/index.html`: `-webkit-touch-callout: none` on `html, body`
