# Notes for Claude

## TOM 420 (`tom/`, `plugins/tom/`, the `tom` Android flavor)
- Every build is delivered as the full package: **APK, VST3 (Windows / Mac / Linux), Windows installer, source code**.
  `.github/workflows/tom-release.yml` builds them all and attaches them to the `tom-latest` release, together with
  `TOM-420-source.zip` and `TOM-420-package.zip` (all of them in one). After a change, wait for that run and send
  the user the package (or all four parts), never just one of them.
- The user's phone is a Samsung Galaxy S23 (screen 2340 x 1080, CSS 780 x 360 landscape / 360 x 780 portrait, DPR 3).
  Rule: **no scrolling**. Every view of the app has to fit that screen in both orientations; what doesn't fit goes on
  numbered pages, never into a scrolling area. Test at 780 x 360 and 360 x 780 before delivering.
- No ROM data in the repo: the TOM plays only cartridges and samples the user imports.
- The C++ engine (`plugins/tom/TomEngine.h`) must render the same as `tom/worklet.js`: run
  `node tom/tools/compare.mjs <build>/tom_test <cart.bin | --fixture> <dir>` after touching either.
