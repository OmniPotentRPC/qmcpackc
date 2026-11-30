# Helium templates

The two templates `examples/session_energy.c` runs.

| File | Role |
| --- | --- |
| `he_system.xml` | `QmcpackParams.systemTemplatePath`: project, particle sets, wavefunction and Hamiltonian of one helium atom, with no `<qmc>` section |
| `he_vmc_section.xml` | `QmcpackParams.sectionTemplatePath`: one VMC section with tokens for the method, the walker count, blocks, steps and the time step |

`he_system.xml` is `examples/molecules/He/he_simple.xml` of
https://github.com/QMCPACK/qmcpack at commit
`1946e2c7f87ef68c007fe9c5a226edfb48406604` (branch `develop`) with two
changes and one addition: the `<qmc>` section is removed, the ion position
`0.0 0.0 0.0` is the token `@RGPOT_POSITIONS@`, and `<random seed="71"/>`
fixes the seed, without which QMCPACK seeds from the clock and no run
repeats. The trial function is one Slater-type
orbital of exponent 2 with a Pade electron-electron Jastrow factor, so no
orbital file is needed.

`he_vmc_section.xml` keeps the parameters of the section removed from that
file (`blocks`, `warmupsteps`, `timestep`) and sets the amount of sampling
with `total_walkers` and `steps` instead of `samples`, so that
`QmcpackParams.walkers`, `blocksPerSection` and `stepsPerBlock` decide it.

QMCPACK is distributed under the University of Illinois/NCSA Open Source
License, Copyright (c) 2003 University of Illinois Board of Trustees; the
system file is redistributed under that license.
