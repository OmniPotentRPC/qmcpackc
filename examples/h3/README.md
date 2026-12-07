# All-Electron aug-cc-pVTZ H + H2 DMC Example

This directory holds the QMCPACK system and section templates used to drive
all-electron `aug-cc-pVTZ` collinear H + H2 diffusion Monte Carlo (DMC)
calculations through `libqmcpackc.so` and `python/qmcpackc_bridge.py`.

## Files

- `h3_system.xml`: batched-driver all-electron Slater–Jastrow system template
  with `@RGPOT_NATOMS@`, `@RGPOT_POSITIONS@`, `@RGPOT_IONIDS@`, and
  `@RGPOT_ORBITAL_FILE@` tokens for geometry-dependent PySCF/convert4qmc HDF5
  orbitals (`@RGPOT_ORBITAL_KEY@`).
- `h3_dmc_section.xml`: production DMC section template preceded by a
  `<!-- @RGPOT_WARMUP_BEGIN@ --> ... <!-- @RGPOT_WARMUP_END@ -->` VMC
  walker-seeding block. On the first call for a geometry the VMC block runs to
  populate walkers; on subsequent pooling calls for the same geometry
  `libqmcpackc.so` strips the warmup block and continues DMC walkers via
  `<mcwalkerset>`.

## Measured Reference

Across 17 collinear geometries (`aug-cc-pVTZ`, 1024 walkers, `timestep=0.01`,
pooled via `libqmcpackc.so` Flyvbjerg–Petersen blocking to saddle uncertainty
`0.82 mHa`), a heteroscedastic Gaussian-process fit recovers an electronic
barrier of `10.08 kcal/mol` (`r_TS = 1.760 bohr`), closely tracking
UCCSD(T)/aug-cc-pVTZ (`9.77 kcal/mol`, `r_TS = 1.759 bohr`) and resolving the
`4.1 kcal/mol` UPBE0 self-interaction underestimation (`5.66 kcal/mol`).

![H + H2 DMC barrier profile](../../docs/figures/h3_dmc_gpridge.png)
