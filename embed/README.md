# The embedded library

`libqmcpackc_embed.so` is QMCPACK behind six C functions
(`qmcpackc_embed.h`). The embedded arm of `libqmcpackc` calls them; nothing
else in this repository includes a QMCPACK header.

| Function | What it does |
| --- | --- |
| `qmcpackc_embed_start` | initializes MPI when the host has not, the communicator and the device manager; sends QMCPACK's log to a file |
| `qmcpackc_embed_open` | builds the particle sets, the wavefunction and the Hamiltonian of a system input that holds no `<qmc>` section |
| `qmcpackc_embed_run_section` | runs one `<qmc>` section, given as XML text, on the open system and names the `scalar.dat` it wrote |
| `qmcpackc_embed_sections_run` | sections run on the open system |
| `qmcpackc_embed_close` | destroys the open system |
| `qmcpackc_embed_stop` | closes the system and releases the communicator |

## Why it needs a fork branch

The files here are compiled inside a QMCPACK build tree, against QMCPACK's
own targets (`qmc`, `qmcdriver`) and with its compile flags. Two things
are missing from QMCPACK `develop` (checked at `1946e2c7f`), and the branch
`embed/qmcmain-further-sections` of https://github.com/HaoZeke/qmcpack
adds them:

- `QMCMain::executeFurtherQMCSection(xmlNodePtr)`. `QMCMain::execute()`
  runs every `<qmc>` section of the input once and returns. The added
  method runs one more section on the objects `execute()` built, so the
  wavefunction is not rebuilt and the walkers continue from the previous
  section. That is what lets one call loop until an error bar is small
  enough.
- The CMake cache variable `QMC_EMBED_SOURCE_DIR`. When set, QMCPACK's
  top-level `CMakeLists.txt` adds that directory as a subdirectory after its
  own libraries, so the targets in `embed/CMakeLists.txt` link them
  directly. QMCPACK installs no library an outside project could link.

## Build

```
git clone -b embed/qmcmain-further-sections https://github.com/HaoZeke/qmcpack
cmake -S qmcpack -B qmcpack/build \
  -DQMC_EMBED_SOURCE_DIR=/path/to/qmcpackc/embed \
  <the options of the QMCPACK build you want: MPI, complex, GPU, ...>
cmake --build qmcpack/build --target qmcpackc_embed qmcpackc_embed_smoke
```

This writes `qmcpack/build/lib/libqmcpackc_embed.so` and
`qmcpack/build/bin/qmcpackc_embed_smoke`. The smoke program opens a system
input and runs one section file several times in one process:

```
qmcpack/build/bin/qmcpackc_embed_smoke system.xml section.xml 3
```

Then point the engine at a directory that holds both the header and the
library, for instance a directory with links to
`qmcpackc/embed/qmcpackc_embed.h` and
`qmcpack/build/lib/libqmcpackc_embed.so`:

```
meson setup build -Dwith_qmcpack=true -Dqmcpack_embed_dir=/path/to/that/directory
meson compile -C build
```

`libqmcpackc.so` records that directory as its run path.

## What the host has to know

- One process holds one open system. QMCPACK keeps its communicator, device
  manager, timers and output streams in globals.
- QMCPACK writes its output files to the current directory. The engine
  switches to the directory of the geometry around every call, under a
  process-wide mutex, and switches back.
- An error QMCPACK throws comes back as a non-zero return with a message.
  An error it reports through `APP_ABORT` ends the process.
- MPI is finalized by `qmcpackc_embed_stop` only when
  `qmcpackc_embed_start` initialized it.

`src/embed_fake.cpp` in the engine implements the same six functions as a
test double (`-Dqmcpack_embed_fake=true`), so the embedded runner is tested
on machines without a QMCPACK build.
