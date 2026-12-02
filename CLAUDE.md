# Notes for Claude

## TOM 420 (`tom/`, `plugins/tom/`, the `tom` Android flavor)
- Every build is delivered as the full package: **APK, VST3 (Windows / Mac / Linux), Windows installer, source code**.
  `.github/workflows/tom-release.yml` builds them all and attaches them to the `tom-latest` release, together with
  `TOM-420-source.zip` and `TOM-420-package.zip` (all of them in one). After a change, wait for that run and send
  the user the package (or all four parts), never just one of them.
- No ROM data in the repo: the TOM plays only cartridges and samples the user imports.
- The C++ engine (`plugins/tom/TomEngine.h`) must render the same as `tom/worklet.js`: run
  `node tom/tools/compare.mjs <build>/tom_test <cart.bin | --fixture> <dir>` after touching either.
