# Test data

## `heg_SJ_dmc.s001.scalar.dat`

A diffusion Monte Carlo series written by QMCPACK for the 14 electron
homogeneous electron gas with a Slater-Jastrow trial function.

| | |
| --- | --- |
| Source repository | https://github.com/QMCPACK/qmcpack |
| Path | `tests/heg/heg_14_gamma/qmc-ref/heg_SJ_dmc.s001.scalar.dat` |
| Commit | `1946e2c7f87ef68c007fe9c5a226edfb48406604` (branch `develop`) |
| SHA-256 of the source file | `2f5c91da97090ab6710d4571e1b878bd38579f0868a980a4c6ea00aa018f7202` |
| Trimming | the header line and the first 32 of 80 data rows, byte for byte |
| SHA-256 of the trimmed file | `962ddf101728c8fe2a6acb36436e607849de2369acfcd31670188fc4e954dd0d` |

The energies are in hartree. QMCPACK is distributed under the University of
Illinois/NCSA Open Source License, Copyright (c) 2003 University of Illinois
Board of Trustees; the file is redistributed under that license.

Reference values, computed from the 32 rows with a script that shares no
code with the library:

| Quantity | Value |
| --- | --- |
| Equilibration blocks the rule chooses | 1 |
| Weighted mean of `LocalEnergy`, rows 1 to 31 | -1.1103968078553303 |
| Standard error, rows 1 to 31 (level 0) | 2.3140567996479366e-4 |
| Weighted mean, all 32 rows | -1.110236123186675 |
| Level 0 standard error, all 32 rows | 2.7573479477129416e-4 |
| Level 2 standard error, all 32 rows (8 blocks) | 3.590063115613686e-4 |

Pooled sections. Section `k` (from 0) is rows 2 to 31 with `k * 1e-5`
hartree added to every `LocalEnergy`; the pool is their concatenation.

| Sections | Blocks | Weighted mean | Standard error | Level | Effective samples |
| --- | --- | --- | --- | --- | --- |
| 1 | 30 | -1.1103536350369216 | 2.350742040928e-4 | 0 | 30 |
| 2 | 60 | -1.1103486350369216 | 1.911141651576e-4 | 1 | 45 |
| 3 | 90 | -1.1103436350369218 | 1.551579668877e-4 | 1 | 67 |
| 4 | 120 | -1.1103386350369218 | 1.459071122243e-4 | 2 | 76 |

## `qmcpack_stub.py`

Stand-in for the `qmcpack` executable in the process-arm tests. It reads a
complete input, checks that it holds one `<qmc>` section, and writes the
series above with the offset of the section named by the `rgpot-section N`
marker in the input. Its modes (`ok`, `fail`, `silent`, `checkpoint`) are
described at the top of the file. `src/embed_fake.cpp` plays the same role
for the embedded arm.
