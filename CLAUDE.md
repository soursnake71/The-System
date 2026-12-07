# Notes for Claude

## Every Omega app and plugin
- **Faceplates are always straight.** Whenever a faceplate / panel photo is sideways, rotated, tilted or shot at an
  angle (keystoned), fix it without being asked: find the housing's four edges (fit a line to each side of the
  outline, intersect them), perspective-warp it to a true rectangle cropped to the housing, and map every hotspot,
  LED, display and knob position through the same homography (see `warp()` in `tom/app.js` and
  `Faceplate::warp` in `plugins/tom/TomEditor.h`). Check the result by eye before shipping it.
- The user's phone is a Samsung Galaxy S23: nothing scrolls (see the TOM rule below, it applies to every app).

## Sequential Tom (`tom/`, `plugins/tom/`, the `tom` Android flavor)
- Every build is delivered as the full package: **APK, VST3 (Windows / Linux; no Mac, the user doesn't want it), Windows installer, source code**.
  `.github/workflows/tom-release.yml` builds them all and attaches them to the `tom-latest` release, together with
  `Sequential-Tom-source.zip` and `Sequential-Tom-package.zip` (all of them in one). After a change, wait for that run and send
  the user the package (or all four parts), never just one of them.
- The user's phone is a Samsung Galaxy S23 (screen 2340 x 1080, CSS 780 x 360 landscape / 360 x 780 portrait, DPR 3).
  Rule: **no scrolling**. Every view of the app has to fit that screen in both orientations; what doesn't fit goes on
  numbered pages, never into a scrolling area. Test at 780 x 360 and 360 x 780 before delivering.
- No ROM data in the repo: the TOM plays only cartridges and samples the user imports.
- The C++ engine (`plugins/tom/TomEngine.h`) must render the same as `tom/worklet.js`: run
  `node tom/tools/compare.mjs <build>/tom_test <cart.bin | --fixture> <dir>` after touching either.
