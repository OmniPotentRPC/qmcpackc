#!/bin/bash
#SBATCH --job-name=qmcpackc-embedded-session
#SBATCH --partition=genoa
#SBATCH --nodes=1
#SBATCH --ntasks-per-node=1
#SBATCH --cpus-per-task=32
#SBATCH --time=00:45:00
#SBATCH --output=qmcpackc-embedded-session-%j.out
# Builds the embedded library inside a QMCPACK build, builds qmcpackc
# against it and runs examples/session_energy on the embedded arm.
# Submit from a checkout of this repository: the job clones the commit that
# checkout has. Every build tree lives under $TMPDIR.
set -euo pipefail
module purge
eval "$(eb-local dev --pure 2026 foss/2026.1 HDF5/2.1.1-gompi-2026.1 Boost/1.90.0-GCCcore-15.2.0 libxml2/2.15.1-GCCcore-15.2.0 CMake/3.31.11-GCCcore-15.2.0 Ninja/1.13.2-GCCcore-15.2.0 Meson/1.10.2-GCCcore-15.2.0 CapnProto/1.4.0-GCCcore-15.2.0)"

NP=${SLURM_CPUS_PER_TASK:-32}
CHECKOUT=$(git -C "${SLURM_SUBMIT_DIR:?submit this script with sbatch from a checkout}" rev-parse --show-toplevel)
WORK=$(mktemp -d "${TMPDIR:?TMPDIR is not set}/qmcpackc-embedded-XXXXXX")
echo "work directory: $WORK"

git clone --depth 1 --branch embed/qmcmain-further-sections \
  https://github.com/HaoZeke/qmcpack.git "$WORK/qmcpack"
git clone "$CHECKOUT" "$WORK/qmcpackc"
echo "qmcpack:  $(git -C "$WORK/qmcpack" log --oneline -1)"
echo "qmcpackc: $(git -C "$WORK/qmcpackc" log --oneline -1)"

cmake -S "$WORK/qmcpack" -B "$WORK/qmcpack/build" -GNinja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=mpicc -DCMAKE_CXX_COMPILER=mpicxx \
  -DQMC_MPI=ON -DQMC_COMPLEX=OFF -DBUILD_UNIT_TESTS=OFF \
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -DQMC_EMBED_SOURCE_DIR="$WORK/qmcpackc/embed"
cmake --build "$WORK/qmcpack/build" --target qmcpackc_embed -j 32

# One directory with the header and the library, as -Dqmcpack_embed_dir asks.
EMBED_DIR=$WORK/embed-dir
mkdir -p "$EMBED_DIR"
ln -s "$WORK/qmcpackc/embed/qmcpackc_embed.h" "$EMBED_DIR/qmcpackc_embed.h"
ln -s "$WORK/qmcpack/build/lib/libqmcpackc_embed.so" "$EMBED_DIR/libqmcpackc_embed.so"

meson setup "$WORK/qmcpackc/build" "$WORK/qmcpackc" \
  -Dwith_qmcpack=true -Dqmcpack_embed_dir="$EMBED_DIR" \
  -Dwith_examples=true -Dwith_tests=false -Dschema_sync=disabled
meson compile -C "$WORK/qmcpackc/build" -j "$NP"

# No command after the two templates: the embedded arm. The run directory
# of the session is created under TMPDIR.
RUN=$WORK/run
mkdir -p "$RUN"
cd "$RUN"
export OMP_NUM_THREADS=$NP
TMPDIR=$RUN "$WORK/qmcpackc/build/session_energy" \
  "$WORK/qmcpackc/examples/he/he_system.xml" \
  "$WORK/qmcpackc/examples/he/he_vmc_section.xml" 2>&1 | tee "$RUN/session_energy.log"
echo "EMBEDDED_SESSION_DONE"
