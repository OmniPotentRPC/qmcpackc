/**
 * @file qmcpackc.h
 * @brief C ABI between an rgpot QMCPACK frontend and libqmcpackc.so.
 *
 * QMCPACK engine shim, same role as nwchemc / cpmdc / mopacc / orcac. It
 * exports the minimum potential ABI profile, prefix `qmcpackc`: flat
 * Cap'n Proto messages in both directions, plain C calls in process.
 *
 * The engine is an energy-only oracle. A reply is a `PotentialResult` with
 * `energy`, `energyUncertainty` (one standard error, Flyvbjerg-Petersen
 * blocking), `energySamples` (the effective independent samples),
 * `forcesValid = false` and no forces.
 *
 * Two arms run QMCPACK behind one seam. The process arm starts the
 * configured command once per sampling section. The embedded arm, in a
 * build configured with `-Dwith_qmcpack=true`, calls a QMCPACK linked into
 * the process and keeps the wavefunction and the walkers in memory between
 * calls; the process arm does not. `QmcpackParams.command` selects the arm:
 * empty is the embedded one.
 *
 * A session holds one geometry at a time. A call for the geometry it holds
 * (the same bits in positions, atomic numbers, cell, length unit and
 * orbital key) runs further sections and pools their blocks with the
 * earlier ones, so the reply is cumulative. A call for another geometry
 * starts over.
 *
 * Parameters are an unpacked flat `PotentialConfig` whose union is the
 * `qmcpack` arm, or a bare `QmcpackParams`, from the vendored rgconf schema
 * (`schema/potential.capnp`).
 *
 * A session owns one run directory and is not thread-safe. Distinct
 * sessions of the process arm may run in parallel threads. The embedded arm
 * holds one open system per process.
 */
#pragma once

#include <stddef.h>

/** Version of this C ABI as seen by the rgpot frontend. */
#define RGPOT_QMCPACKC_C_ABI_VERSION 1
/** Numeric ABI generation; matches the shared-library soversion 1. */
#define QMCPACKC_ABI_VERSION 1

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) || defined(_WIN64)
#if defined(RGPOT_QMCPACKC_BUILD)
#define RGPOT_QMCPACKC_API __declspec(dllexport)
#else
#define RGPOT_QMCPACKC_API
#endif
#elif defined(__GNUC__)
#define RGPOT_QMCPACKC_API __attribute__((visibility("default")))
#else
#define RGPOT_QMCPACKC_API
#endif

/** Result of one evaluation; the `<P>Result` of the profile. */
typedef struct QmcpackCResult {
  int ok;            /**< 1 success, 0 failure */
  double energy_h;   /**< pooled weighted mean energy in Hartree */
  char message[512]; /**< empty on success; truncated error otherwise */
} QmcpackCResult;

/** Opaque handle: one configuration, one run directory, one geometry. */
typedef struct QmcpackCSession QmcpackCSession;

/**
 * Statistics of a block series, in the unit of the series
 * (`QmcpackParams.energyUnit`).
 */
typedef struct QmcpackCEstimate {
  double mean;                  /**< weighted mean of LocalEnergy */
  double standard_error;        /**< the value reported as the uncertainty */
  double naive_standard_error;  /**< level 0: blocks taken as independent */
  double local_energy_variance; /**< weighted <E^2> - <E>^2 */
  unsigned long long effective_samples; /**< blocks * (naive / reported)^2 */
  size_t blocks;         /**< blocks in the estimate */
  size_t discarded;      /**< equilibration blocks left out */
  size_t sections;       /**< sections pooled; 1 for a single series */
  size_t plateau_level;  /**< reblocking level of the plateau rule */
  size_t plateau_blocks; /**< blocks at that level */
  int plateau;           /**< 0 when plateau_blocks is below 16 */
} QmcpackCEstimate;

/* ---- Minimum potential ABI profile ---- */

/** Returns QMCPACKC_ABI_VERSION. */
RGPOT_QMCPACKC_API int qmcpackc_abi_version(void);
/** Library version string, "qmcpackc/<semver>". */
RGPOT_QMCPACKC_API const char *qmcpackc_version(void);
/**
 * 1 when this build can run QMCPACK with no further configuration: the
 * embedded arm is built in, or `RGPOT_QMCPACK` names an executable, or
 * `qmcpack` is on `PATH`. A session with an explicit `command` does not
 * depend on it.
 */
RGPOT_QMCPACKC_API int qmcpackc_available(void);
/** Last error of a call made on this thread. Never NULL. */
RGPOT_QMCPACKC_API const char *qmcpackc_last_error(void);
/**
 * Stop the embedded QMCPACK runtime, if this build has one and it was
 * started. Sessions are destroyed first by the caller.
 */
RGPOT_QMCPACKC_API void qmcpackc_finalize(void);

/**
 * Check a `PotentialConfig` with the `qmcpack` arm: decodes it, validates
 * the fields and reads both templates. 0, or -1 with the reason in
 * qmcpackc_last_error(). Holds no state; sessions carry the configuration.
 * A set `common` overlay is refused: no `CommonMethodSpec` field has a
 * faithful lowering into a QMCPACK deck.
 */
RGPOT_QMCPACKC_API int qmcpackc_configure(const void *config_capnp,
                                          size_t config_capnp_size_bytes);

/**
 * Create a session from an unpacked flat `PotentialConfig` (`qmcpack` arm).
 * Reads both templates and creates the run directory under `workDir`. NULL
 * on failure; the reason is in qmcpackc_last_error().
 */
RGPOT_QMCPACKC_API QmcpackCSession *
qmcpackc_session_create_from_config(const void *config_capnp,
                                    size_t config_capnp_size_bytes);

/**
 * Replace the configuration of a session with a `PotentialConfig`. The
 * geometry held and its pooled blocks are dropped. 0 or -1; -1 changes
 * nothing.
 */
RGPOT_QMCPACKC_API int qmcpackc_session_configure(
    QmcpackCSession *session, const void *config_capnp,
    size_t config_capnp_size_bytes);

/**
 * Destroy a session and remove its run directory (kept when the
 * environment sets `QMCPACKC_KEEP_FILES`). NULL is ignored.
 */
RGPOT_QMCPACKC_API void qmcpackc_session_destroy(QmcpackCSession *session);

/**
 * Bytes a `PotentialResult` needs for this `ForceInput`. 0 when the
 * message is not a usable `ForceInput`.
 */
RGPOT_QMCPACKC_API size_t qmcpackc_potential_result_size_for_force_input(
    const void *force_input_capnp, size_t force_input_capnp_size_bytes);

/**
 * Energy of one `ForceInput`, written as a `PotentialResult`.
 *
 * Positions and box are read in `ForceInput.lengthUnit` and written to the
 * deck in bohr. `energy` and `energyUncertainty` are in
 * `ForceInput.energyUnit`; `energySamples` is a count; `forcesValid` is
 * false and `forces` is empty. Units known: hartree, Ha, Eh, eV, Ry,
 * kJ/mol, kcal/mol; bohr, a0, au, angstrom, A, Ang, nm.
 *
 * Without `targetEnergyUncertainty` the call runs one section. With it the
 * call runs sections until the pooled standard error has a plateau at or
 * below the target or the pool holds `maxBlocks` blocks; a call that finds
 * either already true runs nothing and returns the pooled result.
 *
 * When the capacity is too small the call returns `ok == 0`, writes the
 * required byte count and runs nothing. A run that fails returns `ok == 0`
 * and writes no result; the reason and the tail of QMCPACK's output are in
 * qmcpackc_session_last_error(), and the session drops its geometry.
 */
RGPOT_QMCPACKC_API QmcpackCResult qmcpackc_session_calculate_result(
    QmcpackCSession *session, const void *force_input_capnp,
    size_t force_input_capnp_size_bytes, void *potential_result_capnp,
    size_t potential_result_capnp_capacity_bytes,
    size_t *potential_result_capnp_size_bytes);

/** One-shot: create a session, evaluate one step, destroy the session. */
RGPOT_QMCPACKC_API QmcpackCResult qmcpackc_calculate_result_from_config(
    const void *config_capnp, size_t config_capnp_size_bytes,
    const void *force_input_capnp, size_t force_input_capnp_size_bytes,
    void *potential_result_capnp, size_t potential_result_capnp_capacity_bytes,
    size_t *potential_result_capnp_size_bytes);

/**
 * Write a `Capabilities` message: the energy operation only,
 * `energyStochastic = true`, the `qmcpack` config kind. `*size` always
 * receives the required size; a NULL or short buffer returns -1.
 */
RGPOT_QMCPACKC_API int qmcpackc_capabilities_result(
    void *capabilities_capnp, size_t capabilities_capnp_capacity_bytes,
    size_t *capabilities_capnp_size_bytes);

/* ---- Beyond the profile ---- */

/** Returns RGPOT_QMCPACKC_C_ABI_VERSION. */
RGPOT_QMCPACKC_API int qmcpackc_c_abi_version(void);
/** 1 when this build holds the embedded arm, else 0. */
RGPOT_QMCPACKC_API int qmcpackc_has_embedded(void);

/** Create a session from an unpacked flat `QmcpackParams` message. */
RGPOT_QMCPACKC_API QmcpackCSession *
qmcpackc_session_create(const void *params_capnp,
                        size_t params_capnp_size_bytes);

/** Full text of the last error on this session, with output tails. */
RGPOT_QMCPACKC_API const char *
qmcpackc_session_last_error(const QmcpackCSession *session);
/**
 * A condition of the session that is not an error: empty, or the reason its
 * results do not repeat. A system template without a `<random seed="..."/>`
 * element, or with a negative seed, makes QMCPACK seed from the clock; the
 * session runs and says so here. Never NULL.
 */
RGPOT_QMCPACKC_API const char *
qmcpackc_session_warning(const QmcpackCSession *session);
/** Directory holding the decks and the files of the runs. */
RGPOT_QMCPACKC_API const char *
qmcpackc_session_run_directory(const QmcpackCSession *session);
/**
 * Pooled statistics of the geometry the session holds. 0, or -1 when the
 * session holds no estimate.
 */
RGPOT_QMCPACKC_API int
qmcpackc_session_last_estimate(const QmcpackCSession *session,
                               QmcpackCEstimate *out);

/**
 * Parse the text of a `scalar.dat` by the column names of its `#` header
 * (`LocalEnergy`, `LocalEnergy_sq`, `BlockWeight`) and estimate the energy
 * of that one series. @p equilibration_blocks of 0 chooses the count from
 * the series. 0, or -1 with the reason in qmcpackc_last_error().
 */
RGPOT_QMCPACKC_API int qmcpackc_estimate_scalar(const char *text, size_t length,
                                                size_t equilibration_blocks,
                                                QmcpackCEstimate *out);

#ifdef __cplusplus
}
#endif
