# Changelog

All notable changes to qmcpackc are recorded here. The entries are built
with [towncrier](https://towncrier.readthedocs.io/) from the fragments in
`docs/newsfragments/`.

<!-- towncrier release notes start -->

## [0.2.3] - 2026-12-17

### Build System

- Pinned the Cap'n Proto schema wrap to `rgconf` v0.4.0.

## [0.2.2] - 2026-12-08

### Documentation

- Migrated documentation to Org-mode Sphinx and added `robots.txt` and `llms.txt` SEO assets.
- SHA-pinned GitHub Actions workflows and added workflow pin checks.
## [0.2.1] - 2026-12-06

### Documentation

- Added Diátaxis how-to guides for warmup-stripped walker continuation
  (`docs/orgmode/howto/warmup-continuation.org`) and the Python ctypes
  Cap'n Proto bridge (`docs/orgmode/howto/python-bridge.org`), plus a
  walkthrough (`examples/h3/README.md`) and diagnostic figure
  (`docs/figures/h3_dmc_gpridge.png`) for the all-electron aug-cc-pVTZ
  H + H2 diffusion Monte Carlo example.
- Synchronized `meson.build` project version with the tagged release series.

## [0.2.0] - 2026-12-06

### Added

- Warmup-section stripping on walker continuation (`resolveWarmupSection` in
  `src/deck.cpp`): blocks enclosed between `<!-- @RGPOT_WARMUP_BEGIN@ -->` and
  `<!-- @RGPOT_WARMUP_END@ -->` in a section template execute on fresh starts
  (e.g. a short VMC walker-seeding section preceding DMC) and are removed
  automatically whenever a subsequent section continues walkers via
  `<mcwalkerset>`. Unmatched markers return a descriptive deck error rather
  than silently truncating the XML.
- Zero-copy Python `ctypes` Cap'n Proto bridge (`python/qmcpackc_bridge.py`)
  exposing `QmcpackCSession` and `QmcEstimate` directly over `libqmcpackc.so`.
- All-electron aug-cc-pVTZ H + H2 diffusion Monte Carlo example templates
  (`examples/h3/h3_system.xml` and `examples/h3/h3_dmc_section.xml`).
- Unit tests in `tests/test_deck.cpp` verifying warmup retention on fresh runs,
  stripping on walker continuation, and rejection of malformed marker pairs.

## [0.1.0] - 2026-11-30

### Added

- Initial C ABI engine (`libqmcpackc.so`) implementing the 13-symbol minimum
  rgpot potential ABI profile plus cumulative session diagnostics, Flyvbjerg–
  Petersen blocking, White equilibration trimming, and process/embedded arms.
- Seeded repeatability support (`<random seed="..."/>`) with per-section seed
  offsets on fresh runs and warning reporting via `qmcpackc_session_warning()`.
- Helium VMC session example (`examples/session_energy.c`, `examples/he/`).
