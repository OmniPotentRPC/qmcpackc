# The `qmcpackc` engine shim

QMCPACK engine shim for rgpot. Same shape as
[nwchemc](https://github.com/OmniPotentRPC/nwchemc),
[cpmdc](https://github.com/OmniPotentRPC/cpmdc),
[mopacc](https://github.com/OmniPotentRPC/mopacc) and
[orcac](https://github.com/OmniPotentRPC/orcac): rgpot dlopens
`libqmcpackc.so`; this tree implements the C ABI shim.

As a C ABI shim, `libqmcpackc` acts as an energy-only oracle. A client (a
Gaussian-process surrogate, a saddle search) asks for the energy of a
geometry from QMCPACK variational or diffusion Monte Carlo (DMC) and gets
back the energy, one standard error and the effective sample count. It
returns no forces: every `PotentialResult` has `forcesValid = false` and
an empty `forces`.

Full energy-oracle documentation lives in
[docs/orgmode](docs/orgmode/index.org). For warmup-stripped DMC
continuation see
[docs/orgmode/howto/warmup-continuation.org](docs/orgmode/howto/warmup-continuation.org),
and for the zero-copy Python ctypes bridge (`python/qmcpackc_bridge.py`) and
all-electron H + H2 DMC walkthrough (`examples/h3/`) see
[docs/orgmode/howto/python-bridge.org](docs/orgmode/howto/python-bridge.org).

## The two arms

One seam (`src/runner.hpp`: open a system, run a section, close) has two
implementations, and `QmcpackParams.command` selects one.

| | process arm | embedded arm |
| --- | --- | --- |
| selected by | a non-empty `command` | an empty `command` |
| build | every build | `-Dwith_qmcpack=true`, against `libqmcpackc_embed.so` ([embed/README.md](embed/README.md)) |
| a section is | one run of the `qmcpack` executable on a complete input | one call into the QMCPACK linked into the process |
| wavefunction between calls | rebuilt by every run | kept in memory |
| walkers between calls | not kept in memory; read back from the previous section's checkpoint files when it wrote them, otherwise new | kept in memory |
| systems per process | one per session | one |

The embedded arm keeps the wavefunction and the walkers in memory between
calls. The process arm does not: each section is a new process that parses
the input and builds the wavefunction again. By default, a section checkpoints through QMCPACK's `checkpoint` attribute at
the end of the run. The process arm then hands `config.h5` to the next section
of the same geometry through QMCPACK's `<mcwalkerset fileroot="..."
version="0 6" collected="yes"/>` element. Without checkpoint files, the next
section starts new walkers.

Results repeat only when the system template carries `<random
seed="..."/>` with a seed of at least 0. Without it QMCPACK seeds from the
clock, so a repeated run and a reopened system give other samples. The
engine runs such a template and reports it in `qmcpackc_session_warning()`
instead of refusing it: a clock seed is a valid sampling choice, and
repeatability is opt-in here as it is in the other engines of the family.
With a seed, a section of the process arm that starts new walkers runs with
the seed plus its index, so that fresh sections of one geometry are
independent samples and still repeatable; a section that reads the walkers
back also reads the generator state and keeps the seed.

The default build (`with_qmcpack=false`) includes the process arm and a stub
of the embedded arm that reports it is missing. It needs no QMCPACK to
build or test.

## What a call does

| Step | Detail |
| --- | --- |
| geometry | positions, species and cell from `ForceInput`, converted from `lengthUnit` to bohr |
| same geometry | positions, atomic numbers, cell, length unit and orbital key equal bit for bit to the geometry the session keeps: the call adds sections to its pool |
| other geometry | the runner is closed and reopened on a new system input; the pool starts empty |
| system input | `systemTemplatePath` with `@RGPOT_POSITIONS@`, `@RGPOT_IONIDS@`, `@RGPOT_NATOMS@`, `@RGPOT_LATTICE@`, `@RGPOT_ORBITAL_KEY@` and `@RGPOT_ORBITAL_FILE@` filled in |
| section | `sectionTemplatePath` with `@RGPOT_METHOD@`, `@RGPOT_WALKERS@`, `@RGPOT_TIMESTEP@`, `@RGPOT_BLOCKS@`, `@RGPOT_STEPS@`, `@RGPOT_TARGET_UNCERTAINTY@` and `@RGPOT_SECTION@` filled in |
| how many sections | without `targetEnergyUncertainty`: one per call. With it: until the pooled standard error has a plateau at or below the target, or the pool reaches `maxBlocks` blocks |
| equilibration | a section that starts new walkers loses its first `equilibrationBlocks` blocks, or with 0 the count the marginal standard error rule picks (at most half the section); a section that continues walkers loses none |
| pool | the kept blocks of every section of the geometry, concatenated in order |
| energy | weighted mean of `LocalEnergy` over the pool, weights `BlockWeight` |
| error | Flyvbjerg-Petersen blocking of the pool: the first reblocking level that no later level exceeds by more than that level's own uncertainty. With fewer than 16 blocks at that level there is no plateau and the largest value of any level is reported |
| samples | pooled blocks times (level 0 error / reported error) squared, rounded, at least 1 |
| failure | a non-zero exit, a signal, missing `scalar.dat`, an unparseable series, or an error inside the embedded QMCPACK returns an error result with the tail of QMCPACK's output. It is never a zero energy, and the session drops the geometry |

`energy` and `energyUncertainty` are cumulative over the calls on one
geometry, and `energySamples` grows with them.

## C ABI

Thirteen symbols from the minimum potential ABI profile come first
(`potentials-schema/PROFILE.md`, loaded by rgpot's
`CppCore/rgpot/abi/ProfileLoader.hpp`); seven more follow.

```c
int qmcpackc_abi_version(void);
const char *qmcpackc_version(void);
int qmcpackc_available(void);
const char *qmcpackc_last_error(void);
void qmcpackc_finalize(void);
int qmcpackc_configure(const void *config_capnp, size_t config_capnp_size_bytes);
QmcpackCSession *qmcpackc_session_create_from_config(
    const void *config_capnp, size_t config_capnp_size_bytes);
int qmcpackc_session_configure(
    QmcpackCSession *session, const void *config_capnp,
    size_t config_capnp_size_bytes);
void qmcpackc_session_destroy(QmcpackCSession *session);
size_t qmcpackc_potential_result_size_for_force_input(
    const void *force_input_capnp, size_t force_input_capnp_size_bytes);
QmcpackCResult qmcpackc_session_calculate_result(
    QmcpackCSession *session, const void *force_input_capnp,
    size_t force_input_capnp_size_bytes, void *potential_result_capnp,
    size_t potential_result_capnp_capacity_bytes,
    size_t *potential_result_capnp_size_bytes);
QmcpackCResult qmcpackc_calculate_result_from_config(
    const void *config_capnp, size_t config_capnp_size_bytes,
    const void *force_input_capnp, size_t force_input_capnp_size_bytes,
    void *potential_result_capnp, size_t potential_result_capnp_capacity_bytes,
    size_t *potential_result_capnp_size_bytes);
int qmcpackc_capabilities_result(
    void *capabilities_capnp, size_t capabilities_capnp_capacity_bytes,
    size_t *capabilities_capnp_size_bytes);
int qmcpackc_c_abi_version(void);
int qmcpackc_has_embedded(void);
QmcpackCSession *qmcpackc_session_create(
    const void *params_capnp, size_t params_capnp_size_bytes);
const char *qmcpackc_session_last_error(const QmcpackCSession *session);
const char *qmcpackc_session_warning(const QmcpackCSession *session);
const char *qmcpackc_session_run_directory(const QmcpackCSession *session);
int qmcpackc_session_last_estimate(
    const QmcpackCSession *session, QmcpackCEstimate *out);
int qmcpackc_estimate_scalar(
    const char *text, size_t length, size_t equilibration_blocks,
    QmcpackCEstimate *out);
```

`QmcpackCResult` is `{int ok; double energy_h; char message[512];}`.

## Parameters and schema

Parameters are unpacked flat Cap'n Proto messages. The root is
`PotentialConfig` with the `qmcpack` arm (`@32`), or a bare
`QmcpackParams` for `qmcpackc_session_create`.

| Field | Default | Meaning |
| --- | --- | --- |
| `command` | empty | argument vector executed directly by the process arm (no shell); `@RGPOT_INPUT@` is the input file name and `@RGPOT_WORKDIR@` the directory of the run. Empty selects the embedded arm |
| `systemTemplatePath` | required | file with the system part of an input and no `<qmc>` element |
| `sectionTemplatePath` | required | file with one `<qmc>` element |
| `method` | `dmc` | `vmc` or `dmc`; fills `@RGPOT_METHOD@` |
| `walkers` | 0 | fills `@RGPOT_WALKERS@` |
| `timeStep` | 0 | fills `@RGPOT_TIMESTEP@`, in 1/hartree |
| `blocksPerSection` | 0 | fills `@RGPOT_BLOCKS@` |
| `stepsPerBlock` | 0 | fills `@RGPOT_STEPS@` |
| `targetEnergyUncertainty` | 0 | pooled standard error to reach, in `energyUnit`; 0 sets no target |
| `maxBlocks` | 0 | most pooled blocks for one geometry; required with a target, at least 16 |
| `equilibrationBlocks` | 0 | blocks discarded from a section that starts new walkers; 0 lets the rule choose |
| `energyUnit` | `hartree` | unit of `LocalEnergy` in the `scalar.dat` |
| `workDir` | empty | parent of the run directory; empty uses the temporary directory |
| `orbitalFileTemplate` | empty | path with `@RGPOT_ORBITAL_KEY@`; fills `@RGPOT_ORBITAL_FILE@` from `ForceInput.orbitalKey` |

A token whose field is 0 or empty is refused when a template contains it, as
is any unrecognized token. The engine never generates orbitals:
the caller prepares one orbital file per key.

The schema is vendored in `schema/potential.capnp` and
`schema/common.capnp` and compiled with the vendored c-capnproto. It is
pinned to **rgconf** v0.4.0 commit `35b72927f5ffda8fdc90ad38f48e8eed983a2675` through
`subprojects/rgconf-schema.wrap`. The schema carries
`PotentialResult.energyUncertainty`, `energySamples` and `forcesValid`,
`Capabilities.energyStochastic`, and `QmcpackParams`. The `schema-sync-*`
tests check the vendored files byte for byte against that commit when it
can be fetched (`-Dschema_sync=auto`, the default; `disabled` skips the
fetch).

The vendored code generator differs from the copy in orcac in one line: a
`Bool` field reads as the wire bit combined via exclusive or (XOR) with its
schema default at every bit position. The unpatched reader compares the masked
byte with the default, which returns true for every default-true field outside
bit 0 of its byte, `PotentialResult.forcesValid` among them.

## Build

```
meson setup build
meson compile -C build
meson test -C build
```

Needs a C11 and a C++17 compiler, meson, ninja and `capnp` (the Cap'n Proto
compiler; the C runtime and code generator are vendored). With Pixi:
`pixi run test`. No QMCPACK is needed: the process arm is tested with a
stand-in executable (`tests/data/qmcpack_stub.py`).

The embedded runner is tested against a test double of the embed
interface:

```
meson setup build-fake -Dwith_qmcpack=true -Dqmcpack_embed_fake=true
meson test -C build-fake
```

The real embedded arm links `libqmcpackc_embed.so`, which is built inside a
QMCPACK build tree; [embed/README.md](embed/README.md) has the steps.

```
meson setup build -Dwith_qmcpack=true -Dqmcpack_embed_dir=/path/to/embed/dir
```

`examples/session_energy.c` is a C host for one helium atom: two calls on
the same geometry, then one with a target uncertainty, printing `energy`,
`energyUncertainty`, `energySamples` and `forcesValid` each time. It is
built unless `-Dwith_examples=false` is set and runs on either arm:

```
./build/session_energy examples/he/he_system.xml \
  examples/he/he_vmc_section.xml qmcpack @RGPOT_INPUT@
```

Without the command after the two templates it uses the embedded arm.
`ci/cluster/embedded_session_zen4.sbatch` builds the embedded library and
runs the example in one Slurm job.

Install header, library and `qmcpackc.pc` (`soversion` 1):

```
meson setup build --prefix "$PWD/prefix"
meson install -C build
export PKG_CONFIG_PATH="$PWD/prefix/lib/pkgconfig:$PWD/prefix/lib64/pkgconfig"
pkg-config --cflags --libs qmcpackc
```

This installs `lib/libqmcpackc.so.1`, `include/qmcpackc/qmcpackc.h`,
`lib/pkgconfig/qmcpackc.pc` and the schema under `share/qmcpackc/schema/`.

## License

Massachusetts Institute of Technology (MIT) license for this wrapper. QMCPACK
itself is licensed under the University of Illinois / National Center for
Supercomputing Applications (NCSA) Open Source License and stays external to
this repository, aside from one reference series in `tests/data` (see
`tests/data/README.md`).
